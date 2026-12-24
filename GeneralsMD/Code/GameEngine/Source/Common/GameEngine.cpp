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

// GameEngine.cpp /////////////////////////////////////////////////////////////////////////////////
// Implementation of the Game Engine singleton
// Author: Michael S. Booth, April 2001

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#include "zhio.h"
#include "Common/MessageBoxFlags.h"	// MessageBoxWrapper and its flags
#include "Platform/SleepMilliseconds.h"
#include "Platform/ModernWaterBuild.h"
#if !defined(_WIN32)
#include <unistd.h>		// getpid, for the model-checksum cache's scratch file
#endif
#include "Lib/Clock.h"
#include <exception>
#include <thread>		// the picture cap spins its last millisecond on std::this_thread::yield
#include <string>		// (2026-12-19) the engine hand-over's file
#include <vector>

#include "Lib/WideCharFns.h"

#include "Common/ActionManager.h"
#include "Common/AudioAffect.h"
#include "Common/BuildAssistant.h"
#include "Common/CommandStore.h"
#include "Common/CRCDebug.h"
#include "Common/crc.h"
#include "Common/Radar.h"
#include "Common/PlayerTemplate.h"
#include "Common/Team.h"
#include "Common/PlayerList.h"
#include "Common/Player.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/INI.h"
#include "Common/INIException.h"
#include "Common/MatchHistory.h"
#include "Common/MessageStream.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/ArchiveFileSystem.h"
#include "Common/LocalFileSystem.h"
#include "Common/CDManager.h"
#include "Common/GlobalData.h"
#include "Common/OptionsCatalog.h"		// frameRateLimitForLevel, the picture cap's rate
#include "Common/PerfTimer.h"
#include "Common/JobSystem.h"
#include "Common/LogicJobs.h"		// (G54)
#include "Common/SideJobs.h"		// (G233)
#include "Common/LogicThread.h"
#include "GameLogic/TerrainLogic.h"		// -autocamera needs the map extent and the ground height
#include "Common/RandomValue.h"
#include "Common/NameKeyGenerator.h"
#include "Common/ModuleFactory.h"
#include "Common/Debug.h"
#include "Common/GameState.h"
#include "Common/GameStateMap.h"
#include "Common/Science.h"
#include "Common/FunctionLexicon.h"
#include "Common/CommandLine.h"
#include "Common/DamageFX.h"
#include "Common/MultiplayerSettings.h"
#include "Common/Recorder.h"
#include "Common/QuickSaves.h"		// 2026-12-01
#include "Common/SpecialPower.h"
#include "Common/TerrainTypes.h"
#include "Common/Upgrade.h"
#include "Common/UserPreferences.h"
#include "Common/SkirmishPreferences.h"
#include "Common/Xfer.h"
#include "Common/XferCRC.h"
#include "Common/GameLOD.h"
#include "Common/Registry.h"
#include "Common/GameCommon.h"	// FOR THE ALLOW_DEBUG_CHEATS_IN_RELEASE #define

#include "GameLogic/Armor.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"		// the headless run summary reports the match's pathfinder totals
#include "GameLogic/CaveSystem.h"
#include "GameLogic/CrateSystem.h"
#include "GameLogic/Damage.h"
#include "GameLogic/VictoryConditions.h"
#include "GameLogic/ObjectCreationList.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "Common/ControlServer.h"		// -control: the WebSocket that drives the game from outside
#include "GameLogic/RankInfo.h"
#include "GameLogic/ScenarioDrill.h"		// -scenario says at the end how much of the file ran
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/SidesList.h"

#include "GameClient/ChromaKeyboard.h"
#include "GameClient/CinemaDirector.h"
#include "GameClient/Display.h"
#include "GameClient/FXList.h"
#include "GameClient/GameClient.h"
#include "GameClient/HotKey.h"
#include "GameClient/Keyboard.h"
#include "GameClient/Shell.h"
#include "GameClient/GameText.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/Water.h"
#include "GameClient/TerrainRoads.h"
#include "GameClient/MetaEvent.h"
#include "GameClient/MapUtil.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/Drawable.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/ControlBar.h"		// -uidrill works the command bar the way a player does
#include "GameClient/InGameUI.h"		// -resdrill selects a building before it changes the mode
#include "GameClient/ObserverCamera.h"	// -directorscout counts the fights of a headless run
#include "GameLogic/Object.h"

#include "GameNetwork/GameInfo.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/WOLBrowser/WebBrowser.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/NetworkUtil.h"
#include "GameNetwork/GameSpy/GameResultsThread.h"
#include "GameNetwork/Online/OnlineQueues.h"
#include "GameNetwork/GeneralsOnline/OnlineBridge.h"

#include "Common/version.h"

extern void SkirmishLobbyTest_matchUpdate( UnsignedInt frame );		///< (G50) SkirmishGameOptionsMenu.cpp, test 61:9

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

//-------------------------------------------------------------------------------------------------

#ifdef DEBUG_CRC
class DeepCRCSanityCheck : public SubsystemInterface
{
public:
	DeepCRCSanityCheck() {}
	virtual ~DeepCRCSanityCheck() {}

	virtual void init(void) {}
	virtual void reset(void);
	virtual void update(void) {}

protected:
};

DeepCRCSanityCheck *TheDeepCRCSanityCheck = NULL;

void DeepCRCSanityCheck::reset(void)
{
	static Int timesThrough = 0;
	static UnsignedInt lastCRC = 0;

	// EA wrote the whole deep CRC out to CRCAfter<n>Maps.dat in the user data folder here, on every
	// player's machine, for a comparison only this function makes and only against the number.  A
	// folder that refused the write threw out of the shell map's first frame as "Uncaught exception
	// in WinMain"; the number alone is all the check needs.
	UnsignedInt thisCRC = TheGameLogic->getCRC( CRC_RECALC );

	DEBUG_LOG(("DeepCRCSanityCheck: CRC is %X\n", thisCRC));
	DEBUG_ASSERTCRASH(timesThrough == 0 || thisCRC == lastCRC,
		("CRC after reset did not match beginning CRC!\nNetwork games won't work after this.\nOld: 0x%8.8X, New: 0x%8.8X",
		lastCRC, thisCRC));
	lastCRC = thisCRC;

	timesThrough++;
}
#endif // DEBUG_CRC

//-------------------------------------------------------------------------------------------------
/// The GameEngine singleton instance
GameEngine *TheGameEngine = NULL;

//-------------------------------------------------------------------------------------------------
SubsystemInterfaceList* TheSubsystemList = NULL;

//-------------------------------------------------------------------------------------------------
template<class SUBSYSTEM>
void initSubsystem(SUBSYSTEM*& sysref, AsciiString name, SUBSYSTEM* sys, Xfer *pXfer,  const char* path1 = NULL, 
									 const char* path2 = NULL, const char* dirpath = NULL)
{
	sysref = sys;
	TheSubsystemList->initSubsystem(sys, path1, path2, dirpath, pXfer, name);
}

//-------------------------------------------------------------------------------------------------
#if defined(_WIN32)
extern HINSTANCE ApplicationHInstance;  ///< our application instance
extern CComModule _Module;		// ATL's module, for the embedded browser's COM; nothing off Windows uses COM
#endif

//-------------------------------------------------------------------------------------------------
static void updateTGAtoDDS();

//-------------------------------------------------------------------------------------------------
/** (G225) The game's own data files carry the game's own name: Data\\INI\\<what>ClassicPlus.ini.  A data folder from before has them as
	* <what>Reforged.ini and is still read.  Asked of the two file systems themselves: TheFileSystem would make a name key of
	* the file's name (rs1, in init below). */
//-------------------------------------------------------------------------------------------------
AsciiString OwnDataFile( const char *what )
{
	AsciiString path;
	path.format( "Data\\INI\\%sClassicPlus.ini", what );
	if( !TheLocalFileSystem->doesFileExist( path.str() )
			&& ( TheArchiveFileSystem == NULL || !TheArchiveFileSystem->doesFileExist( path.str() ) ) )
		path.format( "Data\\INI\\%sReforged.ini", what );
	return path;
}

/** (G225) The number the first upgrade's name had while the removed army was in the data: with it out, the numbers in between
	* are left free, so a replay's upgrade orders, which name an upgrade by its number, mean what they meant.  Both read from
	* the log of this program with the old data (2026-12-22): "NAME KEYS: the upgrades start at 2483, ... at id 2156". */
static const UnsignedInt UPGRADES_START_AT_NAME_KEY = 2483;
static const UnsignedShort MAP_OBJECTS_START_AT_ID = 2156;		///< the same for the ids of its objects (ThingFactory): the first one after them

//-------------------------------------------------------------------------------------------------
/** A file logic reads that no subsystem loads through the INI checksum, as it resolved on this
	* machine, byte for byte. */
//-------------------------------------------------------------------------------------------------
static void checksumFileContents( XferCRC &xferCRC, const char *path )
{
	File *file = TheFileSystem->openFile( path, File::READ );
	Int fileSize = file->size();
	char *contents = file->readEntireAndClose();
	xferCRC.xferUser( contents, fileSize );
	delete [] contents;
}

//-------------------------------------------------------------------------------------------------
/** What a model's bytes hashed to, and the size and write time of the file they were read out of:
	* the archive the model resolved to, or the loose model itself. */
//-------------------------------------------------------------------------------------------------
struct ModelChecksum
{
	FileInfo source;
	UnsignedInt crc;
};
typedef std::map<std::string, ModelChecksum> ModelChecksumMap;	///< keyed "source|model"

static const char *MODEL_CHECKSUM_CACHE = "ModelChecksums.txt";
static const Int MODEL_CHECKSUM_LINE_LENGTH = 1024;

static AsciiString modelChecksumCachePath( void )
{
	AsciiString path = TheGlobalData->getPath_UserData();
	path.concat( MODEL_CHECKSUM_CACHE );
	return path;
}

static ModelChecksumMap readModelChecksumCache( void )
{
	ModelChecksumMap cache;
	FILE *cacheFile = zh_fopen( modelChecksumCachePath().str(), "r" );
	if (cacheFile == NULL)
		return cache;		// the first start on this machine, or the file was deleted

	char line[MODEL_CHECKSUM_LINE_LENGTH];
	while (fgets( line, sizeof( line ), cacheFile ))
	{
		ModelChecksum entry;
		Int keyOffset = 0;
		if (sscanf( line, "%x %d %d %d %d %n", &entry.crc, &entry.source.sizeHigh, &entry.source.sizeLow,
				&entry.source.timestampHigh, &entry.source.timestampLow, &keyOffset ) != 5)
			continue;		// a torn line from a copy killed mid-write reads again from the model

		std::string key( line + keyOffset );
		key.erase( key.find_last_not_of( "\r\n" ) + 1 );
		cache[key] = entry;
	}
	fclose( cacheFile );
	return cache;
}

/** Written beside and moved over the old one, so a second copy starting at the same moment reads
	* one whole file or the other and never half of each. */
static void writeModelChecksumCache( const ModelChecksumMap &cache )
{
	AsciiString finalPath = modelChecksumCachePath();
	AsciiString scratchPath;
#if defined(_WIN32)
	scratchPath.format( "%s.%u", finalPath.str(), (UnsignedInt)GetCurrentProcessId() );
#else
	scratchPath.format( "%s.%u", finalPath.str(), (UnsignedInt)getpid() );
#endif

	FILE *cacheFile = zh_fopen( scratchPath.str(), "w" );
	if (cacheFile == NULL)
		return;		// a read-only user folder costs the next start a full read, nothing else

	for( ModelChecksumMap::const_iterator it = cache.begin(); it != cache.end(); ++it )
	{
		const ModelChecksum &entry = it->second;
		fprintf( cacheFile, "%08X %d %d %d %d %s\n", entry.crc, entry.source.sizeHigh, entry.source.sizeLow,
			entry.source.timestampHigh, entry.source.timestampLow, it->first.c_str() );
	}
	fclose( cacheFile );
	if (!TheLocalFileSystem->moveFileReplacing( scratchPath.str(), finalPath.str() ))
		TheLocalFileSystem->deleteFile( scratchPath.str() );		// another copy holds it open; its own write will do
}

static Bool isSameFile( const FileInfo &left, const FileInfo &right )
{
	return left.sizeHigh == right.sizeHigh && left.sizeLow == right.sizeLow
		&& left.timestampHigh == right.timestampHigh && left.timestampLow == right.timestampLow;
}

//-------------------------------------------------------------------------------------------------
/** Every model's bones place fire points, turret pivots and dock positions in logic, so a model
	* that differs between two machines splits their match.  Each model's bytes go into the checksum
	* as retail resolves it: a loose model beats every archive, and a later patch archive beats an
	* earlier one, but a model in the fork's Reforged*.big counts as the retail copy it covers.  So
	* the rebuilt models are a download a player may skip or switch off (Options > Detailed Models)
	* and Classic Graphics, which mounts none of them, keeps the same checksum.  That holds because
	* Tools/artpack.py only packs a model that keeps every retail bone where retail has it: what the
	* logic reads of a model is its bones, never its meshes.
	* Reading all of them is about 375 MB, so what a model hashed to is kept in the user folder
	* against the size and write time of the file it came from, and read again only when that file
	* changes. */
//-------------------------------------------------------------------------------------------------
static void checksumModels( XferCRC &xferCRC )
{
	FilenameList models;
	TheFileSystem->getFileListInDirectory( AsciiString( "Art\\W3D\\" ), AsciiString( "*.w3d" ), models, TRUE );

	const ModelChecksumMap cache = readModelChecksumCache();
	ModelChecksumMap current;
	Int modelsRead = 0, modelsCounted = 0;

	for( FilenameListIter it = models.begin(); it != models.end(); ++it )
	{
		AsciiString model = *it;
		model.toLower();

		const Bool loose = TheLocalFileSystem->doesFileExist( model.str() );
		AsciiString source = loose ? model : TheArchiveFileSystem->getRetailArchiveFilenameForFile( model );
		if (source.isEmpty())
			continue;		// only a Reforged archive has it, so a player without one has nothing to hash
		++modelsCounted;

		ModelChecksum entry;
		const Bool sourceKnown = TheLocalFileSystem->getFileInfo( source, &entry.source );

		std::string key( source.str() );
		key.append( "|" );
		key.append( model.str() );

		ModelChecksumMap::const_iterator cached = cache.find( key );
		if (sourceKnown && cached != cache.end() && isSameFile( cached->second.source, entry.source ))
		{
			entry.crc = cached->second.crc;
		}
		else
		{
			File *file = loose ? TheFileSystem->openFile( model.str(), File::READ ) : TheArchiveFileSystem->openRetailFile( model );
			Int fileSize = file->size();
			char *contents = file->readEntireAndClose();
			CRC modelCRC;
			modelCRC.computeCRC( contents, fileSize );
			delete [] contents;
			entry.crc = modelCRC.get();
			++modelsRead;
		}
		if (sourceKnown)
			current[key] = entry;

		xferCRC.xferUser( const_cast<char *>( model.str() ), model.getLength() );
		xferCRC.xferUnsignedInt( &entry.crc );
	}

	if (modelsRead > 0)
		writeModelChecksumCache( current );
	DEBUG_LOG(( "INI CRC covers %d models, %d of them read this start\n", modelsCounted, modelsRead ));
}

Int GameEngine::getFramesPerSecondLimit( void )
{
	return m_maxFPS;
}

//-------------------------------------------------------------------------------------------------
static const UnsignedInt LOGIC_RATE_SAMPLE_MS = 500;

/** A half-second sample is a count of whole frames, so a steady 30Hz reads 28 one sample and 32
		the next, and every countdown dividing by it read 20s, 21s, 19s. The average over the last few
		seconds takes that out, and the shown number only moves once the average has left it by a full
		step, so a rate sitting on x.5 does not flip between two values while a real drop still gets
		through in a second or two.

		Until the window has filled, the average is the plain mean of what it has: the first samples
		after a load run far over the real rate, and letting the first one stand for the whole window
		kept that number on screen for the opening seconds of every match. */
void RateReading::add( Real sample )
{
	const Int WINDOW = 8;								// samples that count once there are enough: about four seconds
	const Real MIN_STEP = 0.75f;				// over half, or an average settling on 20 from above sticks at 21
	const Real STEP_FRACTION = 0.02f;		// the step at high rates, where one frame is less than 1%

	if( samples < WINDOW )
		++samples;
	average += ( sample - average ) / samples;
	const Real step = max( MIN_STEP, shown * STEP_FRACTION );
	if( samples == 1 || fabs( average - shown ) >= step )
		shown = REAL_TO_INT( average + 0.5f );
}

/** A build time on screen is a promise about how long you will wait, and the limit is only the
		rate the logic is asked for.  A match that has sunk to 10 frames a second takes three times as
		long over a 300 frame barracks as the 30 it was asked for, so the countdown says 30s, not 10s.
		Client only: the wall clock is in it, and nothing in GameLogic may decide by it. */
void GameEngine::sampleLogicRate( void )
{
	if( TheGameLogic == NULL || TheGameLogic->isGamePaused() )
	{
		m_logicRateSampleMs = 0;
		return;
	}

	const UnsignedInt nowMs = Clock_Milliseconds();
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( m_logicRateSampleMs == 0 || frame < m_logicRateSampleFrame )
	{
		m_logicRateSampleMs = nowMs;
		m_logicRateSampleFrame = frame;
		return;
	}

	const UnsignedInt elapsedMs = nowMs - m_logicRateSampleMs;
	if( elapsedMs < LOGIC_RATE_SAMPLE_MS )
		return;

	m_measuredLogicFps.add( (frame - m_logicRateSampleFrame) * 1000.0f / elapsedMs );
	m_logicRateSampleMs = nowMs;
	m_logicRateSampleFrame = frame;
}

Int GameEngine::getLogicFramesPerSecond( void )
{
	// a stalled network game has no rate at all, and no countdown can say how long that lasts
	if( m_measuredLogicFps.shown > 0 )
		return m_measuredLogicFps.shown;
	return m_maxFPS > 0 ? m_maxFPS : LOGICFRAMES_PER_SECOND;
}

//-------------------------------------------------------------------------------------------------
GameEngine::GameEngine( void )
{
	// Set the time slice size to 1 ms.
	Clock_Begin_Fine_Resolution();

	// initialize to non garbage values
	m_maxFPS = 0;
	m_logicRateSampleMs = 0;
	m_logicRateSampleFrame = 0;
	m_quitting = FALSE;
	m_isActive = FALSE;

#if defined(_WIN32)
	_Module.Init(NULL, ApplicationHInstance);
#endif
}

//-------------------------------------------------------------------------------------------------
GameEngine::~GameEngine()
{
	//extern std::vector<std::string>	preloadTextureNamesGlobalHack;
	//preloadTextureNamesGlobalHack.clear();

	// Debug.cpp puts an assertion up as a modal dialog only while the game is windowed, because a
	// dialog over a fullscreen device deadlocks. Teardown is neither: the device is on its way out
	// under us, and a dialog raised here hangs the process on exit with nothing on screen. Say we
	// are not windowed and every assertion from here on goes to the log instead.
	extern bool DX8Wrapper_IsWindowed;
	DX8Wrapper_IsWindowed = false;

	// close the control socket before anything it can reach is torn down
	ControlServer_shutdown();

	shutdownChromaKeyboard();

	delete TheMapCache;
	TheMapCache = NULL;

//	delete TheShell;
//	TheShell = NULL;

	TheGameResultsQueue->endThreads();

	LogicThread::finishBetweenTicks();		// nobody may be reading what goes now
	SideJobs::wait();

	// Tear the game world down while every subsystem can still see every other one.
	// shutdownAll deletes in reverse registration order, which kills ThePlayerList and
	// TheRadar before TheTeamFactory and TheGameLogic - and Player::~Player NULLs the
	// owning player of each team prototype on its way out, so TeamFactory's own teardown
	// then walked dead pointers and faulted twice on every exit.  Each fault cost a full
	// dbghelp symbolization of an 80MB pdb: that was the several-second stall on quit.
	// resetAll() is the same call made between games, and PlayerList::reset() clears the
	// teams before the players, so afterwards shutdownAll has an empty world to free.
	TheSubsystemList->resetAll();

	TheSubsystemList->shutdownAll();
	delete TheSubsystemList;
	TheSubsystemList = NULL;

	delete TheNetwork;
	TheNetwork = NULL;

	delete TheCommandList;
	TheCommandList = NULL;

	delete TheNameKeyGenerator;
	TheNameKeyGenerator = NULL;

	delete TheFileSystem;
	TheFileSystem = NULL;

	if (TheGameLODManager)
		delete TheGameLODManager;

	Drawable::killStaticImages();

#if defined(_WIN32)
	_Module.Term();
#endif

	/* After everything that could still fork.  parallel_for never returns with work in flight, so
		 there is nothing to drain here - but a worker parked on the semaphore still has to be told
		 to leave, or the process waits on it at exit. */
	SideJobs::shutdown();		// (G233)
	JobSystem::shutdown();
	LogicThread::shutdown();
	// (G54) the tick's own helpers, after the tick's thread: nothing forks to them any more
	LogicJobs::shutdown();

#ifdef PERF_TIMERS
	PerfGather::termPerfDump();
#endif

	// Restore the previous time slice for Windows.
	Clock_End_Fine_Resolution();
}

void GameEngine::setFramesPerSecondLimit( Int fps )
{
	DEBUG_LOG(("GameEngine::setFramesPerSecondLimit() - setting max fps to %d (TheGlobalData->m_useFpsLimit == %d)\n", fps, TheGlobalData->m_useFpsLimit));
	m_maxFPS = fps;

	// the speed keys change the rate on purpose; the countdowns start again from the next sample
	// rather than taking the average's seconds to walk over
	m_measuredLogicFps.restart();
}

/* -replay <file>: the name the command line asked for, opened after init()'s resetAll().  See
	 the .rep branch in init() for why it cannot be opened where it is parsed. */
static AsciiString thePendingReplayFile;

/* -loadsave <file>: same deferral, same reason. A save game rebuilds the whole world, and doing
	 that before init()'s resetAll() would have resetAll tear it straight back down again. */
static AsciiString thePendingSaveFile;

/* -file <map>: a single player game on that map, queued after init()'s resetAll() as the replay
	 and the save are, so nothing the reset tears down is set up for it beforehand. */
static AsciiString thePendingMapFile;

/** Open the save game -loadsave named, once every subsystem has been reset.
	*
	* This is doLoadGame() in PopupSaveLoad.cpp without the menu: prepare a single player game, load,
	* and fall back to the shell if the load fails. */
static void startPendingSaveGame( void )
{
	AvailableGameInfo gameInfo;
	gameInfo.next = NULL;
	gameInfo.prev = NULL;
	// A leaf name, not a path: everything downstream calls getFilePathInSaveDirectory on it, so a
	// full path here gets the save directory glued in front of it a second time and loadGame then
	// answers SC_FILE_NOT_FOUND for a file that is plainly there.
	gameInfo.filename = thePendingSaveFile;

	/* Ask first. Neither getSaveGameInfoFromFile nor loadGame survives a name that is not there -
		 the first reads out of an xfer that never opened - and a file name typed on a command line is
		 exactly the sort of thing that is not there. Without this the switch faulted on a typo. */
	if (!TheGameState->doesSaveGameExist( thePendingSaveFile ))
	{
		DEBUG_LOG(("-loadsave: '%s' does not exist\n", gameInfo.filename.str()));
		// A run driven entirely from the command line has nobody at the keyboard, so dropping it
		// into the main menu means a process that never ends. Say what went wrong and stop.
		if (TheGlobalData->m_headless)
			TheGameEngine->setQuitting( TRUE );
		else
			TheWritableGlobalData->m_shellMapOn = TRUE;
		return;
	}

	// getSaveGameInfoFromFile opens the name it is handed as-is, so give it the path (the menu's
	// iterateSaveFiles callback does the same).  A broken file throws out of the header read, which
	// the menu's callback catches too; nothing is set up yet, so it ends like a name not there.
	try
	{
		TheGameState->getSaveGameInfoFromFile(
			TheGameState->getFilePathInSaveDirectory( thePendingSaveFile ), &gameInfo.saveGameInfo );
	}
	catch( ... )
	{
		DEBUG_LOG(("-loadsave: '%s' could not be loaded, its header is broken\n", gameInfo.filename.str()));
		if (TheGlobalData->m_headless)
			TheGameEngine->setQuitting( TRUE );
		else
			TheWritableGlobalData->m_shellMapOn = TRUE;
		return;
	}

	// A mission save starts its map afresh with a new game message of its own.  Prepared here as
	// well, loadGame clears that prepared game first, and clearing a game in a run started from the
	// command line quits it.
	if (gameInfo.saveGameInfo.saveFileType != SAVE_FILE_TYPE_MISSION)
		TheGameLogic->prepareNewGame( GAME_SINGLE_PLAYER, DIFFICULTY_NORMAL, 0 );

	if (TheGameState->loadGame( gameInfo ) != SC_OK)
	{
		DEBUG_LOG(("-loadsave: '%s' could not be loaded\n", gameInfo.filename.str()));
		if (TheGameLogic->isInGame())
			TheGameLogic->clearGameData( FALSE );
		if (TheGlobalData->m_headless)
			TheGameEngine->setQuitting( TRUE );
		else
			TheWritableGlobalData->m_shellMapOn = TRUE;
	}
}

/** -----------------------------------------------------------------------------------------------
 * -autoskirmish <n>: build a skirmish slot list from the command line and launch it without going
 * through the menus.  This is reallyDoStart() in SkirmishGameOptionsMenu.cpp minus the GUI: the
 * slots only have to say who is occupied and who is an AI, because GameLogic::startNewGame resolves
 * a -1 faction, colour and start position itself (populateRandomSideAndColor,
 * populateRandomStartPosition).  Meant for unattended runs - eight AI players fighting at whatever
 * frame rate the machine gives, with the local slot watching.
 */
static void startAutoSkirmish( Int numPlayersWanted )
{
	AsciiString mapName = TheGlobalData->m_mapName;
	if (mapName.isEmpty())
	{
		DEBUG_LOG(("-autoskirmish: no -map was given\n"));
		return;
	}

	const MapMetaData *md = TheMapCache->findMap( mapName );
	if (md == NULL)
	{
		DEBUG_LOG(("-autoskirmish: '%s' is not in the map cache\n", mapName.str()));
		return;
	}
	if (!md->m_isMultiplayer)
	{
		DEBUG_LOG(("-autoskirmish: '%s' is not a multiplayer map\n", mapName.str()));
		return;
	}

	Int numPlayers = numPlayersWanted;
	if (numPlayers > md->m_numPlayers)
	{
		DEBUG_LOG(("-autoskirmish: '%s' holds %d players, not %d\n", mapName.str(), md->m_numPlayers, numPlayers));
		numPlayers = md->m_numPlayers;
	}

	if (TheSkirmishGameInfo == NULL)
	{
		TheSkirmishGameInfo = NEW SkirmishGameInfo;
	}
	TheSkirmishGameInfo->init();
	TheSkirmishGameInfo->clearSlotList();
	TheSkirmishGameInfo->reset();
	TheSkirmishGameInfo->enterGame();

	/* Watching costs no seat.  GameLogic::startNewGame always adds a "ReplayObserver" side after
		 the slots, and PlayerList::newGame makes the first human side the local player - so a slot
		 list with nothing but AI in it leaves that observer holding the camera, exactly the way a
		 replay does.  Spending a slot on the observer instead would cost a bot, because the seats (MAX_GAME_SLOTS)
		 and the most start positions a map can have are the same count. */
	/* -side names a faction for a slot instead of letting populateRandomSideAndColor draw one.
		 Resolve every name before a slot list is built, and refuse the whole run on one nobody
		 recognises: falling back to a random draw would still produce a match, still produce numbers,
		 and quietly answer a different question than the one that was asked. */
	Int sideTemplate[ MAX_GAME_SLOTS ];
	for( Int s = 0; s < MAX_GAME_SLOTS; s++ )
	{
		sideTemplate[ s ] = PLAYERTEMPLATE_RANDOM;
		const AsciiString &sideName = TheGlobalData->m_autoSkirmishSide[ s ];
		if (sideName.isEmpty())
			continue;

		const Int templateIndex = ThePlayerTemplateStore->getTemplateNumByName( sideName );
		if (templateIndex < 0)
		{
			DEBUG_LOG(("-side: slot %d asks for '%s', which is not a player template\n",
								 s, sideName.str()));
			return;
		}
		sideTemplate[ s ] = templateIndex;
	}

	/* -takeover leaves the opponents' seats occupied but driverless. SLOT_TAKEOVER is written into
		 the slot list as an opponent, but startNewGame marks it playerIsHuman, so setPlayerType never
		 news an AIPlayer and nothing on that side thinks. A measurement wants that: an AI building and
		 attacking costs more of the frame than whatever is under test, and a different amount every
		 run. */
	const Bool takeover = TheGlobalData->m_autoSkirmishTakeover;

	/* A scenario names map coordinates, so it needs to know which corner each slot starts in.
		 populateRandomStartPosition leaves alone any slot that already has a position in range; the
		 draw stays random without -scenario so that every existing batch plays exactly what it
		 played before. */
	const Bool fixedStartPositions = !TheGlobalData->m_scenarioFile.isEmpty();

	const Bool observing = TheGlobalData->m_autoSkirmishObserver;
	// the name the skirmish menu would have put in the seat: the one saved there, else the machine's
	SkirmishPreferences preferences;
	const UnicodeString localName = preferences.getUserName();
	for( Int i = 0; i < numPlayers; i++ )
	{
		GameSlot slot;
		if (i == 0 && !observing)
		{
			slot.setState( SLOT_PLAYER, localName );
			slot.setName( localName );
		}
		else if (takeover && (TheGlobalData->m_autoSkirmishTakeoverSlot < 0 || TheGlobalData->m_autoSkirmishTakeoverSlot == i))
		{
			slot.setState( SLOT_TAKEOVER );
		}
		else
		{
			// -aidiff2 gives the odd slots a different rung, so a batch can play one against another
			Int state = TheGlobalData->m_autoSkirmishAIState;
			if ((i & 1) && TheGlobalData->m_autoSkirmishAIStateOdd != 0)
				state = TheGlobalData->m_autoSkirmishAIStateOdd;
			slot.setState( (SlotState)state );
			slot.setAIPersonality( TheGlobalData->autoSkirmishPersona( i ) );
			if (TheGlobalData->m_autoSkirmishSeatName[ i ].isNotEmpty())
			{
				UnicodeString seatName;
				seatName.translate( TheGlobalData->m_autoSkirmishSeatName[ i ] );
				slot.setName( seatName );
			}
		}
		slot.setPlayerTemplate( sideTemplate[ i ] );
		slot.setColor( -1 );			// -1 is "random" to populateRandomSideAndColor
		slot.setStartPos( fixedStartPositions ? i : -1 );		// and -1 to populateRandomStartPosition
		/* -teams splits the lobby into allied blocks: with eight players and two teams the first
			 four are team 0 and the rest team 1, the way the lobby numbers them. GameLogic's own
			 alliance pass reads the slot's team number and does the rest. Without it every slot is
			 -1, which is "no team", and everybody fights everybody. */
		Int teamNumber = -1;
		const Int teams = TheGlobalData->m_autoSkirmishTeams;
		if (teams > 1 && numPlayers >= teams)
		{
			const Int perTeam = (numPlayers + teams - 1) / teams;
			teamNumber = i / perTeam;
			if (teamNumber >= teams)
				teamNumber = teams - 1;		// an uneven split puts the remainder on the last team
		}
		if (TheGlobalData->m_autoSkirmishTeam[ i ] != AUTO_SKIRMISH_TEAM_UNSET)
			teamNumber = TheGlobalData->m_autoSkirmishTeam[ i ];
		slot.setTeamNumber( teamNumber );
		slot.setHandicap( TheGlobalData->m_autoSkirmishHandicap[ i ] );
		TheSkirmishGameInfo->setSlot( i, slot );
	}
	TheSkirmishGameInfo->setLocalIP( TheSkirmishGameInfo->getSlot(0)->getIP() );
	TheSkirmishGameInfo->setMap( mapName );
	// set on the game rather than on GameLogic, so the replay's header carries it like a lobby's would
	TheSkirmishGameInfo->setIncomeSharing( TheGlobalData->m_incomeSharing );
	TheSkirmishGameInfo->setTechRespawn( TheGlobalData->m_techRespawn );
	TheSkirmishGameInfo->setSupplyPileLimit( TheGlobalData->m_supplyPileLimit );
	TheSkirmishGameInfo->setSuperweaponRestriction( (UnsignedShort)TheGlobalData->m_superweapons );
	TheSkirmishGameInfo->setTurbo( TheGlobalData->m_turboMatch );
	TheSkirmishGameInfo->setParallelEngine( GameInfo_chooseParallelEngine( TheSkirmishGameInfo ) );
	TheSkirmishGameInfo->setRulesGeneration( GameInfo_chooseRulesGeneration() );	// (G85) today's rules unless -rulesgeneration says
	if (TheGlobalData->m_startingCash > 0)
	{
		Money cash;
		cash.deposit( (UnsignedInt)TheGlobalData->m_startingCash, FALSE );
		TheSkirmishGameInfo->setStartingCash( cash );
	}

	/* -seed makes the whole run repeatable: the seed drives the factions, the colours, the start
		 positions and every logic random draw after them, so the same command line replays the same
		 match. */
	const Int seed = (TheGlobalData->m_fixedSeed >= 0) ? TheGlobalData->m_fixedSeed : Clock_Milliseconds_Coarse();
	TheSkirmishGameInfo->setSeed( seed );
	TheSkirmishGameInfo->startGame( 0 );

	TheWritableGlobalData->m_shellMapOn = FALSE;
	TheWritableGlobalData->m_playIntro = FALSE;

	/* The speed reallyDoStart() passes for the lobby's turbo box, -fps included.  -noFPSLimit
		 deliberately does not appear here - it uncaps the renderer, not the simulation. */
	const Int maxFPS = GameEngine_matchFramesPerSecond( TheSkirmishGameInfo->getTurbo() );

	InitRandom( seed );
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
	msg->appendIntegerArgument( GAME_SKIRMISH );
	msg->appendIntegerArgument( DIFFICULTY_NORMAL );
	msg->appendIntegerArgument( 0 );
	msg->appendIntegerArgument( maxFPS );

	DEBUG_LOG(("-autoskirmish: %d slots on '%s', seed %d, starting cash %u, up to %d fps, %s%s%s\n",
		numPlayers, mapName.str(), seed, TheSkirmishGameInfo->getStartingCash().countMoney(), maxFPS,
		observing ? "every slot AI, watching from the free camera" : "slot 0 is the local player",
		takeover ? ", seats driverless" : "",
		fixedStartPositions ? ", start positions fixed to slot order" : ""));
}

/** -----------------------------------------------------------------------------------------------
 * The same door, for -control's "skirmish" command.  The player count is a parameter rather than
 * the global that -autoskirmish sets, because that global is also what marks a run unattended: a
 * match somebody is driving down a socket has to stay up when it ends, not write its numbers out
 * and quit.
 */
void GameEngine_startSkirmish( Int numPlayers )
{
	startAutoSkirmish( numPlayers );
}

/** =================================================================================================
 * Zero Hour Classic + (2026-12-19): the 30-step engine for the big maps.
 *
 * A skirmish on a map with 32 start spots or more is played by generals30.exe, the same game built to
 * run its logic 30 steps a second (Common/LogicRate.h); everything else stays in generals.exe at 60 -
 * Mirror Madness, Challenge, the missions, the small maps.  The two cannot share a process (the logic's
 * rate is in every number the data was read into), so the menu's engine hands the match over:
 *
 *  1. generals.exe's skirmish menu, at Start, on a big map: the lobby as the replay header carries it
 *     (GameInfoToAsciiString) goes into Save\EngineHandOver.txt, generals30.exe is started with
 *     -handover and that file, and generals.exe closes.
 *  2. generals30.exe starts that match straight away (no intro, no shell map), and plays it.
 *  3. Back at a menu after it, generals30.exe starts generals.exe again (no intro) and closes, so the
 *     menus are always the 60-step game's.
 *
 * A replay goes to the engine that recorded it the same way: a 30-step one's header says " (30 steps)"
 * after its version (version.cpp), and generals.exe hands it over with -replay.  Without generals30.exe
 * beside it, or in a run nobody watches (-autoskirmish, tests), nothing is handed over.
 * ================================================================================================= */
static AsciiString theEngineHandOverFile;			///< -handover <file>: this run was handed its match or replay
static Bool theEngineHandOverStarted = FALSE;	///< ...and it has started, so the next menu hands back
static AsciiString theHandedOverNetGame;			///< (G516) the network match in that file, until init is through
static Bool theHandedOverWasNetwork = FALSE;	///< (G541) it is one: the way back leads into the network's lobby
static UnsignedInt theHandedOverNetIP = 0;		///< ...and this PC's address in it
static Bool theHandedOverMatchIsNext = FALSE;	///< (G525) the match that was handed over is asked for and has not begun to load

static const char *const ENGINE_HANDOVER_MAGIC = "ClassicPlusEngineHandOver 1";
static const char *const ENGINE_60_EXE = "generals.exe";
static const char *const ENGINE_30_EXE = "generals30.exe";

void GameEngine_setEngineHandOverFile( const char *file )
{
	theEngineHandOverFile = file != NULL ? file : "";
}

Bool GameEngine_bigMapPlaysThirtySteps( const MapMetaData *md )
{
	return md != NULL && md->m_isMultiplayer && md->m_numPlayers >= CLASSICPLUS_BIG_MAP_START_SPOTS;
}

/* =================================================================================================
 * -newpctest <what>: a stranger's first minutes with nobody in front of them, on a data folder that is new and empty
 * (ZH_USER_DATA_DIR).  Nothing of it happens without the switch.
 *   menu      the start is a player's own: the intro, the shell map, the main menu.  After twenty seconds there the log says what the
 *             window, the settings and the folders came out as, a picture is taken, and the game closes.
 *   second    as menu, but this program is started once more from there first, as a double click too many does.
 *   handover  goes with -skirmishlobby, -map and "61:3": the room's test presses Start, the big map goes to generals30.exe as a
 *             player's does, and that one, which is given these same words, closes at -maxframes.
 * ================================================================================================= */
static AsciiString theNewPcTest;

void GameEngine_setNewPcTest( const char *what )
{
	theNewPcTest = what != NULL ? what : "";
}

/// a run with nobody to hand anything to: -autoskirmish, -headless, the helper's tests
static Bool engineHandOverUnattended( void )
{
	if( theNewPcTest.compareNoCase( "handover" ) == 0 )
		return FALSE;		// the one test that is about it
	return TheGlobalData->m_headless || TheGlobalData->m_autoSkirmishPlayers > 0 || getenv( "ZH_UNATTENDED" ) != NULL
		|| getenv( "ZH_REPLAY_AUTOTEST" ) != NULL;
}

Bool GameEngine_engineHandOverPossible( void )
{
	return !engineHandOverUnattended();
}

static AsciiString engineHandOverPath( void )
{
	// (G479) Only a saved game or a replay's rewind points made this folder: on a new PC the first big map stayed in the 60-step
	// program, for want of a place to write into
	if( TheLocalFileSystem != NULL && TheGameState != NULL )
		TheLocalFileSystem->createDirectory( TheGameState->getSaveDirectory() );
	AsciiString path = TheGlobalData->getPath_UserData();
	path.concat( "Save\\EngineHandOver.txt" );
	return path;
}

#if defined(_WIN32)
/// a command-line word as CreateProcess wants it: in quotes when it holds a space or is empty
static void appendCommandWord( AsciiString &line, const char *word )
{
	line.concat( ' ' );
	if( word[ 0 ] == 0 || strchr( word, ' ' ) != NULL || strchr( word, '\t' ) != NULL )
	{
		line.concat( '"' );
		line.concat( word );
		line.concat( '"' );
	}
	else
		line.concat( word );
}
#endif

/** Start the other engine, beside this program, with this run's own switches less the ones that named
	what it was to play (-handover, -replay, -file, -loadsave and their files) and with `words` after them.
	FALSE when it is not there or would not start; this run carries on then. */
static Bool launchOtherEngine( const char *exeName, const std::vector< AsciiString > &words )
{
#if defined(_WIN32)
	char self[ MAX_PATH ];
	const DWORD got = GetModuleFileNameA( NULL, self, MAX_PATH );
	if( got == 0 || got >= MAX_PATH )
		return FALSE;
	char *slash = strrchr( self, '\\' );
	if( slash == NULL )
		return FALSE;
	slash[ 1 ] = 0;
	AsciiString folder = self;
	AsciiString exe = folder;
	exe.concat( exeName );
	if( GetFileAttributesA( exe.str() ) == INVALID_FILE_ATTRIBUTES )
	{
		DEBUG_LOG(( "ENGINE HAND-OVER: no %s beside this program; nothing handed over\n", exe.str() ));
		return FALSE;
	}
	AsciiString line;
	line.concat( '"' );
	line.concat( exe );
	line.concat( '"' );
	for( Int i = 1; i < __argc; ++i )
	{
		const char *arg = __argv[ i ];
		if( arg == NULL )
			continue;
		if( strcasecmp( arg, "-handover" ) == 0 || strcasecmp( arg, "-replay" ) == 0 || strcasecmp( arg, "-file" ) == 0
			|| strcasecmp( arg, "-loadsave" ) == 0 || strcasecmp( arg, "-lantest" ) == 0 )
		{
			++i;		// and its file
			continue;
		}
		if( strcasecmp( arg, "-nologo" ) == 0 || strcasecmp( arg, "-noshellmap" ) == 0 || strcasecmp( arg, "-afterhandover" ) == 0
			|| strcasecmp( arg, "-skirmishlobby" ) == 0 || strcasecmp( arg, "-networklobby" ) == 0 )
			continue;		// said again below where they are wanted
		appendCommandWord( line, arg );
	}
	for( size_t w = 0; w < words.size(); ++w )
		appendCommandWord( line, words[ w ].str() );
	// WinMain waits for this run to close before it takes the one-copy lock
	appendCommandWord( line, "-afterhandover" );

	std::vector< char > buffer( line.str(), line.str() + line.getLength() + 1 );
	STARTUPINFOA startup;
	memset( &startup, 0, sizeof( startup ) );
	startup.cb = sizeof( startup );
	PROCESS_INFORMATION process;
	memset( &process, 0, sizeof( process ) );
	if( !CreateProcessA( exe.str(), &buffer[ 0 ], NULL, NULL, FALSE, 0, NULL, folder.str(), &startup, &process ) )
	{
		DEBUG_LOG(( "ENGINE HAND-OVER: %s would not start (Windows error %u)\n", exe.str(), (UnsignedInt)GetLastError() ));
		return FALSE;
	}
	CloseHandle( process.hThread );
	CloseHandle( process.hProcess );
	DEBUG_LOG(( "ENGINE HAND-OVER: started %s\n", line.str() ));
	return TRUE;
#else
	(void)exeName;
	(void)words;
	return FALSE;
#endif
}

Bool GameEngine_handOverSkirmish( const MapMetaData *md )
{
	if( LOGICFRAMES_PER_SECOND == 30 || TheSkirmishGameInfo == NULL || !GameEngine_bigMapPlaysThirtySteps( md )
		|| engineHandOverUnattended() )
		return FALSE;
	const AsciiString path = engineHandOverPath();
	FILE *f = fopen( path.str(), "wb" );
	if( f == NULL )
	{
		DEBUG_LOG(( "ENGINE HAND-OVER: could not write %s; the match plays here\n", path.str() ));
		return FALSE;
	}
	const AsciiString game = GameInfoToAsciiString( TheSkirmishGameInfo );
	fprintf( f, "%s\r\nkind=skirmish\r\ngame=%s\r\n", ENGINE_HANDOVER_MAGIC, game.str() );
	fclose( f );
	std::vector< AsciiString > words;
	words.push_back( "-handover" );
	words.push_back( path );
	words.push_back( "-nologo" );
	words.push_back( "-noshellmap" );
	if( !launchOtherEngine( ENGINE_30_EXE, words ) )
		return FALSE;
	DEBUG_LOG(( "ENGINE HAND-OVER: '%s' has %d start spots: the 30-step engine plays it (%s)\n",
		TheSkirmishGameInfo->getMap().str(), md->m_numPlayers, game.str() ));
	TheGameEngine->setQuitting( TRUE );
	return TRUE;
}

/** (G516) The network room's Start on a big map, on every PC in it: the computers take the seats that are left, if the room asks for them, and the
	* 30-step program is started with the room's options string and this PC's own address.  The programs then wait for each other as they load. */
Bool GameEngine_handOverNetworkGame( LANGameInfo *lan, UnsignedInt localIP )
{
	if( TheGameEngine->getQuitting() )
		return TRUE;		// (G524) the start came twice, and the match has gone over already
	const MapMetaData *md = lan != NULL ? TheMapCache->findMap( lan->getMap() ) : NULL;
	if( LOGICFRAMES_PER_SECOND == 30 || !GameEngine_bigMapPlaysThirtySteps( md ) || engineHandOverUnattended() )
		return FALSE;
	const AsciiString path = engineHandOverPath();
	FILE *f = fopen( path.str(), "wb" );
	if( f == NULL )
	{
		DEBUG_LOG(( "ENGINE HAND-OVER: could not write %s; the match plays here\n", path.str() ));
		return FALSE;
	}
	lan->fillWithComputers( md->m_numPlayers );		// (G531) the host has done it before he sent the start (LANAPI::RequestGameStart); a full map stays as it is
	if( lan->amIHost() )		// (G531) a guest takes the host's engine, which came with the start, whatever switch his own program has
		lan->setParallelEngine( GameInfo_chooseParallelEngine( lan ) );
	const AsciiString game = GameInfoToReplayString( lan );		// whole names: it goes into a file, not into a packet
	fprintf( f, "%s\r\nkind=network\r\nlocalip=%u\r\ngame=%s\r\n", ENGINE_HANDOVER_MAGIC, localIP, game.str() );
	fclose( f );
	std::vector< AsciiString > words;
	words.push_back( "-handover" );
	words.push_back( path );
	words.push_back( "-nologo" );
	words.push_back( "-noshellmap" );
	if( !launchOtherEngine( ENGINE_30_EXE, words ) )
		return FALSE;
	DEBUG_LOG(( "ENGINE HAND-OVER: the network match on '%s' goes to the 30-step engine, %d players (%s)\n", lan->getMap().str(),
		lan->getNumPlayers(), game.str() ));
	TheGameEngine->setQuitting( TRUE );
	return TRUE;
}

Bool GameEngine_handOverReplay( const AsciiString &replayFile, const UnicodeString &recordedVersion )
{
	static const UnicodeString THIRTY( u" (30 steps)" );
	const Int len = recordedVersion.getLength();
	const Bool recordedAtThirty = len >= THIRTY.getLength()
		&& UnicodeString( recordedVersion.str() + len - THIRTY.getLength() ) == THIRTY;
	if( recordedAtThirty == ( LOGICFRAMES_PER_SECOND == 30 ) || engineHandOverUnattended() )
		return FALSE;
	const AsciiString path = engineHandOverPath();
	FILE *f = fopen( path.str(), "wb" );
	if( f == NULL )
		return FALSE;
	fprintf( f, "%s\r\nkind=replay\r\nreplay=%s\r\n", ENGINE_HANDOVER_MAGIC, replayFile.str() );
	fclose( f );
	std::vector< AsciiString > words;
	if( recordedAtThirty )
	{
		words.push_back( "-handover" );
		words.push_back( path );
	}
	words.push_back( "-replay" );
	words.push_back( replayFile );
	words.push_back( "-nologo" );
	words.push_back( "-noshellmap" );
	if( !launchOtherEngine( recordedAtThirty ? ENGINE_30_EXE : ENGINE_60_EXE, words ) )
		return FALSE;
	DEBUG_LOG(( "ENGINE HAND-OVER: '%s' was recorded by the %d-step engine: handed over to it\n",
		replayFile.str(), recordedAtThirty ? 30 : 60 ));
	TheGameEngine->setQuitting( TRUE );
	return TRUE;
}

/// what the other program wrote into the hand-over's file; FALSE when there is none
static Bool readEngineHandOver( AsciiString &kind, AsciiString &game, UnsignedInt &localIP )
{
	FILE *f = fopen( theEngineHandOverFile.str(), "rb" );
	if( f == NULL )
	{
		DEBUG_LOG(( "ENGINE HAND-OVER: no file %s\n", theEngineHandOverFile.str() ));
		return FALSE;
	}
	std::string text;
	char chunk[ 4096 ];
	size_t n;
	while( ( n = fread( chunk, 1, sizeof( chunk ), f ) ) > 0 )
		text.append( chunk, n );
	fclose( f );
	Bool magic = FALSE;
	size_t at = 0;
	while( at < text.size() )
	{
		size_t end = text.find( '\n', at );
		if( end == std::string::npos )
			end = text.size();
		std::string line = text.substr( at, end - at );
		at = end + 1;
		while( !line.empty() && ( line[ line.size() - 1 ] == '\r' ) )
			line.erase( line.size() - 1 );
		if( line == ENGINE_HANDOVER_MAGIC )
			magic = TRUE;
		else if( line.compare( 0, 5, "kind=" ) == 0 )
			kind = line.c_str() + 5;
		else if( line.compare( 0, 5, "game=" ) == 0 )
			game = line.c_str() + 5;
		else if( line.compare( 0, 8, "localip=" ) == 0 )
			localIP = (UnsignedInt)strtoul( line.c_str() + 8, NULL, 10 );
	}
	if( !magic )
		DEBUG_LOG(( "ENGINE HAND-OVER: %s is not a hand-over\n", theEngineHandOverFile.str() ));
	return magic;
}

/// (G524) the map of the skirmish or the network match this run was handed, the way the options string writes it ("userdata\\maps\\..."); empty in any other run
static AsciiString handedOverMapField( void )
{
	AsciiString kind, game;
	UnsignedInt localIP = 0;
	if( theEngineHandOverFile.isEmpty() || !readEngineHandOver( kind, game, localIP ) || ( kind != "skirmish" && kind != "network" ) )
		return AsciiString::TheEmptyString;
	const char *at = strstr( game.str(), ";M=" );		// the options string's field (GameInfo.cpp): two figures, then the map's path
	if( at == NULL )
		return AsciiString::TheEmptyString;
	AsciiString field;
	for( at += 3; *at != 0 && *at != ';'; ++at )
		field.concat( *at );
	if( field.getLength() < 3 )
		return AsciiString::TheEmptyString;
	return GameInfoMapPathFromField( AsciiString( field.str() + 2 ) );
}

/// (G524) ...as this PC finds it
static AsciiString handedOverMap( void )
{
	const AsciiString field = handedOverMapField();
	return field.isEmpty() ? field : TheGameState->portableMapPathToRealMapPath( field );
}

/* (G532) The files of the map that was handed over, read ahead by a thread of their own from the moment the program knows which they are: the map and
	 its ground's picture, 190 MB of a big one, are wanted two seconds later, and the disk stood still until then.  What it reads goes nowhere: Windows
	 has it in its memory by the time the loading asks.  Nothing of the game knows of it, but for a line in the log. */
#if defined(_WIN32)
static char theReadAheadFiles[ 2 ][ MAX_PATH ];
static volatile LONG theReadAheadMegabytes = 0;
static volatile LONG theReadAheadMilliseconds = -1;		///< -1: not through yet

static DWORD WINAPI readAheadThread( LPVOID )
{
	const DWORD BLOCK = 1024 * 1024;
	const DWORD since = ::GetTickCount();
	unsigned long long bytes = 0;
	void *const block = ::VirtualAlloc( NULL, BLOCK, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE );
	for( Int i = 0; i < 2 && block != NULL; ++i )
	{
		const HANDLE file = ::CreateFileA( theReadAheadFiles[ i ], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
			OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL );
		if( file == INVALID_HANDLE_VALUE )
			continue;
		DWORD got = 0;
		while( ::ReadFile( file, block, BLOCK, &got, NULL ) && got > 0 )
			bytes += got;
		::CloseHandle( file );
	}
	if( block != NULL )
		::VirtualFree( block, 0, MEM_RELEASE );
	::InterlockedExchange( &theReadAheadMegabytes, (LONG)( bytes >> 20 ) );
	::InterlockedExchange( &theReadAheadMilliseconds, (LONG)( ::GetTickCount() - since ) );
	return 0;
}
#endif

static void readHandedOverMapAhead( void )
{
#if defined(_WIN32)
	static const char PLAYERS_OWN[] = "userdata\\";
	const AsciiString field = handedOverMapField();
	if( !field.startsWithNoCase( PLAYERS_OWN ) || !field.endsWithNoCase( ".map" ) )
		return;
	AsciiString name = TheGlobalData->getPath_UserData();
	name.concat( field.str() + sizeof( PLAYERS_OWN ) - 1 );
	if( name.getLength() + 12 >= MAX_PATH )
		return;
	strcpy( theReadAheadFiles[ 0 ], name.str() );
	strcpy( theReadAheadFiles[ 1 ], name.str() );
	strcpy( theReadAheadFiles[ 1 ] + name.getLength() - 4, ".ground.dds" );
	const HANDLE thread = ::CreateThread( NULL, 0, readAheadThread, NULL, 0, NULL );
	if( thread == NULL )
		return;
	::SetThreadPriority( thread, THREAD_PRIORITY_BELOW_NORMAL );
	::CloseHandle( thread );
	DEBUG_LOG(( "READ AHEAD: '%s' and its ground's picture, beside the start\n", name.str() ));
#endif
}

/// -handover: the match the 60-step menu handed over, started as its Start button would have
static Bool startHandedOverMatch( void )
{
	AsciiString kind, game;
	UnsignedInt localIP = 0;
	if( !readEngineHandOver( kind, game, localIP ) )
		return FALSE;
	if( kind == "network" )		// (G516) starts behind init's resetAll, as -netgame does
	{
		theHandedOverWasNetwork = TRUE;
		theHandedOverNetGame = game;
		theHandedOverNetIP = localIP;
		TheWritableGlobalData->m_shellMapOn = FALSE;
		TheWritableGlobalData->m_playIntro = FALSE;
		return TRUE;
	}
	if( kind != "skirmish" )
		return kind == "replay";		// -replay, beside -handover, plays it

	if( TheSkirmishGameInfo == NULL )
		TheSkirmishGameInfo = NEW SkirmishGameInfo;
	TheSkirmishGameInfo->init();
	TheSkirmishGameInfo->clearSlotList();
	TheSkirmishGameInfo->reset();
	TheSkirmishGameInfo->enterGame();
	if( !ParseAsciiStringToGameInfo( TheSkirmishGameInfo, game ) )
	{
		DEBUG_LOG(( "ENGINE HAND-OVER: the lobby could not be read back: %s\n", game.str() ));
		return FALSE;
	}
	// the human at the keyboard: the lobby's first human seat, slot 0 in the skirmish menu
	Int local = 0;
	for( Int s = 0; s < MAX_SLOTS; ++s )
	{
		const GameSlot *slot = TheSkirmishGameInfo->getConstSlot( s );
		if( slot != NULL && slot->isHuman() )
		{
			local = s;
			break;
		}
	}
	TheSkirmishGameInfo->setLocalIP( TheSkirmishGameInfo->getSlot( local )->getIP() );
	TheWritableGlobalData->m_mapName = TheSkirmishGameInfo->getMap();
	TheSkirmishGameInfo->startGame( 0 );
	TheWritableGlobalData->m_shellMapOn = FALSE;
	TheWritableGlobalData->m_playIntro = FALSE;

	const MapMetaData *md = TheMapCache->findMap( TheSkirmishGameInfo->getMap() );
	const Bool isSkirmish = md == NULL || md->m_isMultiplayer;
	const Int maxFPS = GameEngine_matchFramesPerSecond( TheSkirmishGameInfo->getTurbo() );
	InitRandom( TheSkirmishGameInfo->getSeed() );
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
	msg->appendIntegerArgument( isSkirmish ? GAME_SKIRMISH : GAME_SINGLE_PLAYER );
	msg->appendIntegerArgument( DIFFICULTY_NORMAL );
	msg->appendIntegerArgument( 0 );
	msg->appendIntegerArgument( maxFPS );
	// (theEngineHandOverStarted is set once the match is under way, by GameEngine::update: a menu shown before
	// it loads must not hand back)
	theHandedOverMatchIsNext = TRUE;
	DEBUG_LOG(( "ENGINE HAND-OVER: '%s' started here at %d steps a second, %d logic frames a second, seed %d\n",
		TheSkirmishGameInfo->getMap().str(), LOGICFRAMES_PER_SECOND, maxFPS, TheSkirmishGameInfo->getSeed() ));
	return TRUE;
}

/** (G525) In a run that was handed a match its loading screen comes first: no main menu is made before it, only to be taken down on the same pass
	* (GameClient::update), and no empty picture is drawn over the loading screen's ground that stands there already (m_breakTheMovie holds the
	* pictures back until the loading screen is made). */
Bool GameEngine_handedOverMatchIsNext( void )
{
	return theHandedOverMatchIsNext && theEngineHandOverFile.isNotEmpty();
}

Bool GameEngine_wasHandedAMatch( void )
{
	return theEngineHandOverFile.isNotEmpty();
}

void GameEngine_handedOverMatchLoads( void )
{
	if( !theHandedOverMatchIsNext )
		return;
	theHandedOverMatchIsNext = FALSE;
	TheWritableGlobalData->m_breakTheMovie = FALSE;
#if defined(_WIN32)
	if( theReadAheadFiles[ 0 ][ 0 ] != 0 )		// (G532)
	{
		if( theReadAheadMilliseconds >= 0 )
			DEBUG_LOG(( "READ AHEAD: %d MB of the map's files in %d ms, there before the match loads\n", (Int)theReadAheadMegabytes, (Int)theReadAheadMilliseconds ));
		else
			DEBUG_LOG(( "READ AHEAD: the map's files are still being read as the match loads: a slow disk\n" ));
	}
#endif
}

void GameEngine_engineHandOverInGame( void )
{
	if( theEngineHandOverFile.isNotEmpty() )
		theEngineHandOverStarted = TRUE;
}

void GameEngine_engineHandOverAtMenu( void )
{
	if( theEngineHandOverFile.isEmpty() || !theEngineHandOverStarted || TheGameEngine->getQuitting() )
		return;
	std::vector< AsciiString > words;
	words.push_back( "-nologo" );
	if( theHandedOverWasNetwork )
		words.push_back( "-networklobby" );		// (G541) as EA's game after a network match (MainMenu.cpp)
	if( launchOtherEngine( LOGICFRAMES_PER_SECOND == 30 ? ENGINE_60_EXE : ENGINE_30_EXE, words ) )
	{
		DEBUG_LOG(( "ENGINE HAND-OVER: the handed-over match is over; back to the other engine's menus%s\n",
			theHandedOverWasNetwork ? ", into the network's lobby" : "" ));
		TheGameEngine->setQuitting( TRUE );
	}
	theEngineHandOverFile.clear();		// once
}

/** -----------------------------------------------------------------------------------------------
 * 2026-12-01: the quick saves' test with nobody in front of it (QuickSaves.h).  ZH_REPLAY_AUTOTEST
 * "50:S", with a replay named on the command line, plays a new match on that replay's map instead of the
 * replay: every seat a hard computer player, the camera free, a fixed seed, for S seconds of game time.  It
 * is recorded like any match, as the last replay (00000000.rep) with its quick saves beside it
 * (00000000.saves); played back afterwards, the replay checks itself against them at every save ("QUICK
 * SAVE CHECK" in the log).  0 when the test was not asked for.
 */
static UnsignedInt quickSaveTestValue( unsigned long wanted, UnsignedInt otherwise );
static UnsignedInt quickSaveTestSeconds( void )
{
	return quickSaveTestValue( 50, 0 );
}

/** 2026-12-03: the self-test battles.  "55:N" with "50:S" plays the match on seed 20261201 + N, so one
 * map gives as many different battles as are wanted; without it (or with -seed) nothing changes. */
static UnsignedInt quickSaveTestValue( unsigned long wanted, UnsignedInt otherwise )
{
	const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
	if (spec == NULL)
		return otherwise;
	UnsignedInt found = otherwise;
	const char *at = spec;
	while (*at)
	{
		char *end = NULL;
		const unsigned long code = strtoul( at, &end, 10 );
		if (end == at)
			break;
		at = end;
		unsigned long value = 0;
		if (*at == ':')
		{
			++at;
			value = strtoul( at, &end, 10 );
			if (end == at)
				break;
			at = end;
		}
		if (code == wanted)
			found = (UnsignedInt)value;
		if (*at != ',')
			break;
		++at;
	}
	return found;
}

/** (G213) 2026-12-22: it looked as if it had crashed.  An undrawn
	* test match ("57:S") stood for minutes on the loading screen's last picture.  It shows a picture every ten seconds now,
	* with a line over it that says what it is and how far along (GameEngine_undrawnTestLine, drawn by InGameUI::postDraw).
	* TRUE on the pass that draws one.  Tests only. */
static UnicodeString theUndrawnTestLine;

Bool GameEngine_undrawnTestShowsPicture( void )
{
	enum { SHOW_EVERY_MS = 10000 };
	static Int s_undrawnTest = -1;
	static UnsignedInt s_shownAt = 0;
	if (s_undrawnTest < 0)
		s_undrawnTest = quickSaveTestValue( 57, 0 ) > 0 ? 1 : 0;
	theUndrawnTestLine.clear();
	if (s_undrawnTest == 0 || !TheGameLogic->isInGame())
		return FALSE;
	const UnsignedInt now = Clock_Milliseconds();
	if (s_shownAt != 0 && now - s_shownAt < SHOW_EVERY_MS)
		return FALSE;
	s_shownAt = now;
	const Int second = (Int)( TheGameLogic->getFrame() / LOGICFRAMES_PER_SECOND );
	const Int last = (Int)( TheGlobalData->m_maxGameFrames > 0 ? TheGlobalData->m_maxGameFrames / LOGICFRAMES_PER_SECOND : 0 );
	theUndrawnTestLine.format( u"A test match of Claude's: %d:%02d of %d:%02d played.  It has not crashed: it runs at full speed, shows one picture every ten seconds and closes by itself.",
		second / 60, second % 60, last / 60, last % 60 );
	return TRUE;
}

const UnicodeString &GameEngine_undrawnTestLine( void )
{
	return theUndrawnTestLine;
}

static Bool startQuickSaveTestMatch( const AsciiString &replayFile, UnsignedInt seconds )
{
	RecorderClass::ReplayHeader header;
	header.forPlayback = FALSE;
	header.filename = replayFile;
	if (!TheRecorder->readReplayHeader( header ))
	{
		DEBUG_LOG(("QUICK SAVE TEST: the replay '%s' could not be read\n", replayFile.str()));
		return FALSE;
	}
	ReplayGameInfo info;
	info.reset();
	info.enterGame();
	if (!ParseAsciiStringToGameInfo( &info, header.gameOptions ))
	{
		DEBUG_LOG(("QUICK SAVE TEST: the replay '%s' names no game\n", replayFile.str()));
		return FALSE;
	}
	const AsciiString map = info.getMap();
	info.endGame();
	info.reset();

	TheWritableGlobalData->m_mapName = map;
	TheWritableGlobalData->m_autoSkirmishObserver = TRUE;
	TheWritableGlobalData->m_autoSkirmishTakeover = FALSE;
	TheWritableGlobalData->m_autoSkirmishAIState = SLOT_BRUTAL_AI;
	TheWritableGlobalData->m_autoSkirmishAIStateOdd = 0;
	if (TheGlobalData->m_fixedSeed < 0)
		TheWritableGlobalData->m_fixedSeed = 20261201 + (Int)quickSaveTestValue( 55, 0 );
	/* (G85) "56:G" plays the match on rules generation G (GameInfo::getRulesGeneration) instead of the current
		 one, so one seed can be played on the rules before a change and after it */
	{
		const UnsignedInt generation = quickSaveTestValue( 56, 0xFFFFFFFFu );
		if (generation != 0xFFFFFFFFu)
			TheWritableGlobalData->m_rulesGenerationMode = (Int)generation;
	}
	TheWritableGlobalData->m_maxGameFrames = (Int)( seconds * LOGICFRAMES_PER_SECOND );
	/* (G200) "57:S" plays the first S seconds undrawn and as fast as the machine goes, a quarter of the time or less: how a match
		 goes - who fights, who builds - under one rules generation and another, without sitting it out */
	{
		const UnsignedInt undrawn = quickSaveTestValue( 57, 0 );
		if (undrawn > 0)
			TheWritableGlobalData->m_noDraw = undrawn * LOGICFRAMES_PER_SECOND;
	}
	/* (G218) "66:N": N computers at most; without it as many as the map has spots, on rules before G218 the first 56 */
	Int seats = (Int)quickSaveTestValue( 66, 0 );
	if (seats <= 0)
		seats = quickSaveTestValue( 56, 0xFFFFFFFFu ) < RULES_GENERATION_G218 ? (Int)SEATS_BEFORE_G218 : (Int)MAX_GAME_SLOTS;
	seats = min( seats, (Int)MAX_GAME_SLOTS );
	TheWritableGlobalData->m_autoSkirmishPlayers = seats;		// the map's own count, if it holds fewer
	DEBUG_LOG(("QUICK SAVE TEST: a new match on '%s', the map of '%s', for %u seconds of game time, seed %d, recorded with its quick saves\n",
		map.str(), replayFile.str(), seconds, TheGlobalData->m_fixedSeed));
	startAutoSkirmish( seats );
	return TheSkirmishGameInfo != NULL && TheSkirmishGameInfo->isGameInProgress();
}

/** 2026-12-03: the skirmish room's test ("61:N", SkirmishGameOptionsMenu.cpp) opens the room on the
 * replay's map instead of playing it: the replay's map for the room, and a start with no file, so the shell
 * comes up and goes straight on to the room (-skirmishlobby's way, Shell::showShell). */
static void openSkirmishLobbyTest( const AsciiString &replayFile )
{
	extern void SkirmishLobbyTest_setMap( const AsciiString &map );
	RecorderClass::ReplayHeader header;
	header.forPlayback = FALSE;
	header.filename = replayFile;
	if (TheRecorder->readReplayHeader( header ))
	{
		ReplayGameInfo info;
		info.reset();
		info.enterGame();
		if (ParseAsciiStringToGameInfo( &info, header.gameOptions ))
			SkirmishLobbyTest_setMap( info.getMap() );
		info.endGame();
		info.reset();
	}
	DEBUG_LOG(("LOBBY TEST: the skirmish room on the map of '%s'\n", replayFile.str()));
	TheWritableGlobalData->m_initialFile.clear();
	TheWritableGlobalData->m_skirmishLobbyOnStart = TRUE;
}

/** (G486) The map a test run names with -map, as this PC finds it: the path as given, else a folder of the player's own maps ("Dead Mans
	* Tide\Dead Mans Tide.map"), which lies elsewhere on every PC - so two PCs can be given the same words.  Empty: it is nowhere. */
AsciiString GameEngine_findTestMap( void )
{
	AsciiString map = TheGlobalData->m_mapName;
	if (map.isEmpty() || TheMapCache->findMap( map ) != NULL)
		return map;
	map = TheMapCache->getUserMapDir();
	map.concat( '\\' );
	map.concat( TheGlobalData->m_mapName );
	return TheMapCache->findMap( map ) != NULL ? map : AsciiString::TheEmptyString;
}

/** -----------------------------------------------------------------------------------------------
 * -netgame <ip>[,<ip>...] -netslot <n>: play a LAN game against those addresses, with the slot
 * list, the map and the seed coming from the command line instead of from the lobby.  Same job as
 * startAutoSkirmish() one level up, and the same restriction: the map has to be a multiplayer map
 * that is already in the cache on every machine, because nothing is transferred.
 *
 * Every copy has to be given the same list in the same order and its own -netslot, and the seed
 * has to match too - the factions, the colours and the start positions are all drawn from it, and
 * two machines that disagree about them desync on the first frame.
 */
static void startAutoNetGame( void )
{
	const AsciiString mapName = GameEngine_findTestMap();
	if (mapName.isEmpty())
	{
		DEBUG_LOG(("-netgame: no -map was given, or '%s' is not here\n", TheGlobalData->m_mapName.str()));
		return;
	}

	const MapMetaData *md = TheMapCache->findMap( mapName );
	if (md == NULL)
	{
		DEBUG_LOG(("-netgame: '%s' is not in the map cache\n", mapName.str()));
		return;
	}
	if (!md->m_isMultiplayer)
	{
		DEBUG_LOG(("-netgame: '%s' is not a multiplayer map\n", mapName.str()));
		return;
	}

	UnsignedInt slotIPs[ MAX_SLOTS ];
	Int numSlots = ResolveHostList( TheGlobalData->m_netGameHosts, slotIPs, MAX_SLOTS );
	if (numSlots < 2)
	{
		DEBUG_LOG(("-netgame: '%s' is not a list of 2 to %d addresses\n",
			TheGlobalData->m_netGameHosts.str(), MAX_SLOTS));
		return;
	}

	const Int numSeats = numSlots + TheGlobalData->m_netGameAISlots;
	if (numSeats > md->m_numPlayers || numSeats > MAX_GAME_SLOTS)		// (G514) the computers may sit beyond the network's eight seats
	{
		DEBUG_LOG(("-netgame: '%s' holds %d players, not %d\n", mapName.str(), md->m_numPlayers, numSeats));
		return;
	}

	/* The seed is what the host would have picked and sent round, so it has to be given here - an
		 unseeded network game is one that disagrees with itself. */
	if (TheGlobalData->m_fixedSeed < 0)
	{
		DEBUG_LOG(("-netgame: needs a -seed, and the same one on every machine\n"));
		return;
	}

	if (TheLAN == NULL)
		TheLAN = NEW LANAPI();

	TheLAN->StartAutomatedGame( mapName, TheGlobalData->m_fixedSeed, slotIPs, numSlots,
		TheGlobalData->m_netGameLocalSlot );
	TheWritableGlobalData->m_netGameStarted = TRUE;
}

/** -----------------------------------------------------------------------------------------------
 * Initialize the game engine by initializing the GameLogic and GameClient.
 */
void GameEngine::init( void ) {} /// @todo: I changed this to take argc & argv so we can parse those after the GDF is loaded.  We need to rethink this immediately as it is a nasty hack
void GameEngine::init( int argc, char *argv[] )
{
	try {
		//create an INI object to use for loading stuff
		INI ini;

#ifdef DEBUG_LOGGING
		if (TheVersion)
		{
			DEBUG_LOG(("================================================================================\n"));
	#if defined _DEBUG
			const char *buildType = "Debug";
	#elif defined _INTERNAL
			const char *buildType = "Internal";
	#else
			const char *buildType = "Release";
	#endif
			DEBUG_LOG(("Generals version %s (%s)\n", TheVersion->getAsciiVersion().str(), buildType));
			DEBUG_LOG(("Build date: %s\n", TheVersion->getAsciiBuildTime().str()));
			DEBUG_LOG(("Build location: %s\n", TheVersion->getAsciiBuildLocation().str()));
			DEBUG_LOG(("Built by: %s\n", TheVersion->getAsciiBuildUser().str()));
			DEBUG_LOG(("================================================================================\n"));
		}
#endif

	#if defined(PERF_TIMERS) || defined(DUMP_PERF_STATS)
		DEBUG_LOG(("Calculating CPU frequency for performance timers.\n"));
		InitPrecisionTimer();
	#endif
	#ifdef PERF_TIMERS
		PerfGather::initPerfDump("AAAPerfStats", PerfGather::PERF_NETTIME);
	#endif




	#ifdef DUMP_PERF_STATS////////////////////////////////////////////////////////////
	__int64 startTime64;//////////////////////////////////////////////////////////////
	__int64 endTime64,freq64;///////////////////////////////////////////////////////////
	GetPrecisionTimerTicksPerSec(&freq64);///////////////////////////////////////////////
	GetPrecisionTimer(&startTime64);////////////////////////////////////////////////////
  char Buf[256];//////////////////////////////////////////////////////////////////////
	#endif//////////////////////////////////////////////////////////////////////////////
		
		m_maxFPS = DEFAULT_MAX_FPS;

		/* THREADING-ROADMAP.md 3.1.  Started before anything can fork and joined in ~GameEngine.
			 Costs one thread per spare core sitting on a semaphore until something uses it. */
		JobSystem::init();

		// LOGIC-THREAD.md phase 1: -logicthread 1 starts the thread the ticks run on.
		LogicThread::init();

		// (G54) and the tick's own helpers, for the work in a tick that splits with the same answer
		LogicJobs::init();

		// (G233) and a second hand for the picture
		SideJobs::init();

		TheSubsystemList = MSGNEW("GameEngineSubsystem") SubsystemInterfaceList;
		
		TheSubsystemList->addSubsystem(this);

		// initialize the random number system
		InitRandom();

		// Create the low-level file system interface
		TheFileSystem = createFileSystem();

		// not part of the subsystem list, because it should normally never be reset!
		TheNameKeyGenerator = MSGNEW("GameEngineSubsystem") NameKeyGenerator;
		TheNameKeyGenerator->init();


    	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheNameKeyGenerator  = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		// not part of the subsystem list, because it should normally never be reset!
		TheCommandList = MSGNEW("GameEngineSubsystem") CommandList;
		TheCommandList->init();

    	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheCommandList  = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		XferCRC xferCRC;
		xferCRC.open("lightCRC");


		initSubsystem(TheLocalFileSystem, "TheLocalFileSystem", createLocalFileSystem(), NULL);

		//Kris: Patch 1.01 - November 17, 2003
		//I was unable to resolve the RTPatch method of deleting a shipped file. English, Chinese, and Korean
		//SKU's shipped with two INIZH.big files. One properly in the Run directory and the other in Run\INI\Data.
		//We need to toast the latter in order for the game to patch properly.
		// (C1: moved here from just after createFileSystem, to go through TheLocalFileSystem; nothing
		// between the two places touched the file, and the archives still mount after it is gone.)
		TheLocalFileSystem->deleteFile( "Data\\INI\\INIZH.big" );


    	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheLocalFileSystem  = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		initSubsystem(TheArchiveFileSystem, "TheArchiveFileSystem", createArchiveFileSystem(), NULL); // this MUST come after TheLocalFileSystem creation

    	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheArchiveFileSystem  = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		// Every INI below comes out of INIZH.big beside the exe.  Started anywhere else, the unzipped
		// package folder being the usual place, the first of them failed to open and the player got
		// EA's "viruses, overheated hardware" box, which names nothing they can act on.
		if (!TheFileSystem->doesFileExist("Data\\INI\\Default\\GameData.ini"))
		{
			const AsciiString currentDirectory = TheLocalFileSystem->getCurrentDirectory();
			const Char *gameDirectory = currentDirectory.str();
			DEBUG_LOG(("GameEngine::init - Data\\INI\\Default\\GameData.ini is in no archive under %s\n", gameDirectory));

			AsciiString message;
			message.format("Zero Hour's game files are not in\n\n%s\n\nThis generals.exe belongs in the folder the installer makes, the one with INIZH.big in it. Start the game from there, or run \"Install Zero Hour Classic +\" first.", gameDirectory);
			MessageBoxWrapper( message.str(), "Zero Hour Classic +", MSGBOX_OK | MSGBOX_TASKMODAL | MSGBOX_ICONERROR );
			_exit(1);
		}

		// The water and most of the ground are the base game's, in its Textures.big and Terrain.big.
		// Without them the game still starts, onto a shell map of magenta water and black hills.
		if (!TheFileSystem->doesFileExist("Art\\Textures\\TWWater01.dds"))
		{
			DEBUG_LOG(("GameEngine::init - Art\\Textures\\TWWater01.dds is in no archive, the base game's are missing\n"));

			MessageBoxWrapper( "The original Generals game files are missing.\n\nZero Hour needs them next to it, in the ZH_Generals folder beside generals.exe, with Textures.big and Terrain.big among them. Run \"Install Zero Hour Classic +\" again: it copies them from your own Generals.", "Zero Hour Classic +", MSGBOX_OK | MSGBOX_TASKMODAL | MSGBOX_ICONERROR );
			_exit(1);
		}

		// The first place the archives can answer it, and before anything builds a path under
		// Data\<language>: GlobalLanguage, GameText, the CommandMap, speech and localized art all ask after this.
		{
			AsciiString registryLanguage = GetRegistryLanguage();
			AsciiString named;
			if (!GetStringFromRegistry( "", "Language", named ))
			{
				const AsciiString shipped = TheFileSystem->zeroHourLanguage();
				if (!shipped.isEmpty())
					registryLanguage = shipped;
			}
			const AsciiString language = TheFileSystem->installedLanguage( registryLanguage );
			if (language.isEmpty())
			{
				DEBUG_LOG(("GameEngine::init - no Data\\<language>\\Language.ini in any archive\n"));

				MessageBoxWrapper( "Zero Hour's language files are missing: no Language.ini was found for any language.\n\nVerify your Zero Hour's files in Steam, then run \"Install Zero Hour Classic +\" again.", "Zero Hour Classic +", MSGBOX_OK | MSGBOX_TASKMODAL | MSGBOX_ICONERROR );
				_exit(1);
			}
			if (language.compareNoCase( registryLanguage ) != 0)
				DEBUG_LOG(("GameEngine::init - Language=%s has no Data\\%s\\Language.ini, using %s\n",
					registryLanguage.str(), registryLanguage.str(), language.str()));
			if (language.compareNoCase( GetRegistryLanguage() ) != 0)
				SetRegistryLanguage( language );
		}

		initSubsystem(TheWritableGlobalData, "TheWritableGlobalData", MSGNEW("GameEngineSubsystem") GlobalData(), &xferCRC, "Data\\INI\\Default\\GameData.ini", "Data\\INI\\GameData.ini");


	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After  TheWritableGlobalData = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////



	#if defined(_DEBUG) || defined(_INTERNAL)
		// If we're in Debug or Internal, load the Debug info as well.
		ini.load( AsciiString( "Data\\INI\\GameDataDebug.ini" ), INI_LOAD_OVERWRITE, NULL );
	#endif
		
		// special-case: parse command-line parameters after loading global data
		parseCommandLine(argc, argv);
		if (theEngineHandOverFile.isNotEmpty())
			readHandedOverMapAhead();		// (G532)

		// doesn't require resets so just create a single instance here.
		TheGameLODManager = MSGNEW("GameEngineSubsystem") GameLODManager;
		TheGameLODManager->init();
		
		// after parsing the command line, we may want to perform dds stuff. Do that here.
		if (TheGlobalData->m_shouldUpdateTGAToDDS) {
			// update any out of date targas here.
			updateTGAtoDDS();
		}

		// read the water settings from INI (must do prior to initing GameClient, apparently)
		ini.load( AsciiString( "Data\\INI\\Default\\Water.ini" ), INI_LOAD_OVERWRITE, &xferCRC );
		ini.load( AsciiString( "Data\\INI\\Water.ini" ), INI_LOAD_OVERWRITE, &xferCRC );
		// Visual material rules have their own parser, shared with the standalone preview.
		// They do not change gameplay state or the legacy map WaterTransparency values.
#if ZH_MODERN_WATER
		loadModernWaterSettings();
#endif
		ini.load( AsciiString( "Data\\INI\\Default\\Weather.ini" ), INI_LOAD_OVERWRITE, &xferCRC );
		ini.load( AsciiString( "Data\\INI\\Weather.ini" ), INI_LOAD_OVERWRITE, &xferCRC );



	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After water INI's = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


#ifdef DEBUG_CRC
		initSubsystem(TheDeepCRCSanityCheck, "TheDeepCRCSanityCheck", MSGNEW("GameEngineSubystem") DeepCRCSanityCheck, NULL, NULL, NULL, NULL);
#endif // DEBUG_CRC
		initSubsystem(TheGameText, "TheGameText", CreateGameTextInterface(), NULL);

	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheGameText = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		initSubsystem(TheScienceStore,"TheScienceStore", MSGNEW("GameEngineSubsystem") ScienceStore(), &xferCRC, "Data\\INI\\Default\\Science.ini", "Data\\INI\\Science.ini");
		// New sciences only: a name EA already defined stops the load
		ini.load( OwnDataFile( "Science" ), INI_LOAD_MULTIFILE, &xferCRC );
		initSubsystem(TheMultiplayerSettings,"TheMultiplayerSettings", MSGNEW("GameEngineSubsystem") MultiplayerSettings(), &xferCRC, "Data\\INI\\Default\\Multiplayer.ini", "Data\\INI\\Multiplayer.ini");
		// The fork's player colours, after EA's eight
		ini.load( OwnDataFile( "Multiplayer" ), INI_LOAD_OVERWRITE, &xferCRC );
		// 2026-12-03: the sixteen so far are what a random seat is dealt from; sixteen more after them
		// for matches past sixteen players (an install without the file keeps sixteen)
		TheMultiplayerSettings->markRandomColors();
		/* (wake1b) Claude, 2026-12-03: outside the data's CRC.  Folded into it (ms1a) the CRC changed, so every
			 replay's saves made before (rp5j/k/l, TheCompatibleBuilds) read as another build's: the replay "Mirror Madness
			 43" lost its saves' team home heights and went out of sync on frame 4001.  These colours are dealt only
			 past sixteen seats, which a network game (eight) never has, and the CRC is the same as before them. */
		/* (rs1) Claude, 2026-12-04: and asked of the two file systems themselves, with no name key made.
			 TheFileSystem->doesFileExist keeps its answer under a name key of the file's name, and a key made here,
			 before the rest of the data is read, put every name key after it one higher.  An upgrade order names
			 its upgrade by its key, so every replay recorded before this file came (2026-12-03) bought the next
			 upgrade along: the replay "Mirror Madness 43" ordered Capture Building on frame 3997, got Composite Armor,
			 which a barracks cannot research, and went out of sync on frame 4001.  The keys are the ones they
			 always were again; where the builds of 2026-12-03 made theirs is kept, for their own replays
			 (Recorder: upgradeKeyFromReplay).  Code new before the upgrades are read must make no name key either. */
		TheUpgradeKeyGap = (Int)TheNameKeyGenerator->peekNextKey();
		{
			const AsciiString coloursIni = OwnDataFile( "MultiplayerColors" );
			if( TheLocalFileSystem->doesFileExist( coloursIni.str() )
					|| ( TheArchiveFileSystem != NULL && TheArchiveFileSystem->doesFileExist( coloursIni.str() ) ) )
				ini.load( coloursIni, INI_LOAD_OVERWRITE, NULL );
		}
		initSubsystem(TheTerrainTypes,"TheTerrainTypes", MSGNEW("GameEngineSubsystem") TerrainTypeCollection(), &xferCRC, "Data\\INI\\Default\\Terrain.ini", "Data\\INI\\Terrain.ini");
		initSubsystem(TheTerrainRoads,"TheTerrainRoads", MSGNEW("GameEngineSubsystem") TerrainRoadCollection(), &xferCRC, "Data\\INI\\Default\\Roads.ini", "Data\\INI\\Roads.ini");
		initSubsystem(TheGlobalLanguageData,"TheGlobalLanguageData",MSGNEW("GameEngineSubsystem") GlobalLanguage, NULL); // must be before the game text
		initSubsystem(TheCDManager,"TheCDManager", CreateCDManager(), NULL);
	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheCDManager = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////
		initSubsystem(TheAudio,"TheAudio", createAudioManager(), NULL);
		// Whether this run can make a sound, in its log: a device handle exists only if the audio manager
		// went on to open one, which it does not do with audio off (-noaudio, -headless, and off Windows a
		// hidden window or -offscreen).
		if (!TheGlobalData->m_audioOn)
			DEBUG_LOG(("TheAudio: audio off, no device opened\n"));
		else
			DEBUG_LOG(("TheAudio: audio on, %s\n", TheAudio->getDevice() == NULL ? "no device (none could be opened), nothing is heard"
				: TheGlobalData->m_wavEndFrame > 0 ? "no output device: the -wav mix runs offline on the logic clock, into the file only"
				: "output device open"));
		//
		// Missing music used to end the process here, with setQuitting and not one word anywhere: the
		// game started, the window appeared for a moment and it closed again.  A player who deleted
		// Music.big to save space got that and no way to find out
		// why.  Music is not a thing the game needs to run - the audio manager already plays nothing
		// when it has nothing - so say so in the log and carry on.
		//
		if (!TheAudio->isMusicAlreadyLoaded())
			DEBUG_LOG(("No music track was found - the game runs without music. Check that Music.big is next to the exe.\n"));

	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheAudio = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		initSubsystem(TheFunctionLexicon,"TheFunctionLexicon", createFunctionLexicon(), NULL);
		initSubsystem(TheModuleFactory,"TheModuleFactory", createModuleFactory(), NULL);
		initSubsystem(TheMessageStream,"TheMessageStream", createMessageStream(), NULL);
		initSubsystem(TheSidesList,"TheSidesList", MSGNEW("GameEngineSubsystem") SidesList(), NULL);
		initSubsystem(TheCaveSystem,"TheCaveSystem", MSGNEW("GameEngineSubsystem") CaveSystem(), NULL);
		initSubsystem(TheRankInfoStore,"TheRankInfoStore", MSGNEW("GameEngineSubsystem") RankInfoStore(), &xferCRC, NULL, "Data\\INI\\Rank.ini");
		initSubsystem(ThePlayerTemplateStore,"ThePlayerTemplateStore", MSGNEW("GameEngineSubsystem") PlayerTemplateStore(), &xferCRC, "Data\\INI\\Default\\PlayerTemplate.ini", "Data\\INI\\PlayerTemplate.ini");
		// The fork's own factions: a new name is added after EA's, an existing one is edited in place
		ini.load( OwnDataFile( "PlayerTemplate" ), INI_LOAD_MULTIFILE, &xferCRC );
		initSubsystem(TheParticleSystemManager,"TheParticleSystemManager", createParticleSystemManager(), NULL);

	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheParticleSystemManager = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////
    
    
		initSubsystem(TheFXListStore,"TheFXListStore", MSGNEW("GameEngineSubsystem") FXListStore(), &xferCRC, "Data\\INI\\Default\\FXList.ini", "Data\\INI\\FXList.ini");
		/* The fork's own detonation light, on top of EA's list.  It is a separate file rather than a
			 loose copy of FXList.ini because a loose copy shadows the whole 190K shipped file: it goes
			 stale against every patch, it cannot be reviewed, and - since it lands in the INI CRC below -
			 it silently refuses every multiplayer join from a machine that does not have the same one. */
		TheFXListStore->setClassicDropsBlocks( TheGlobalData->m_classicGraphics );
		ini.load( OwnDataFile( "FXList" ), INI_LOAD_OVERWRITE, &xferCRC );
		TheFXListStore->setClassicDropsBlocks( FALSE );
		initSubsystem(TheWeaponStore,"TheWeaponStore", MSGNEW("GameEngineSubsystem") WeaponStore(), &xferCRC, NULL, "Data\\INI\\Weapon.ini");
		/* Weapons of the fork's own that BalanceReforged.ini hands out.  It cannot add one, and borrowing
			 one of EA's that nothing fires broke whenever a Weapon.ini left it out (the Paladin found no
			 infantry laser and crashed); a new name here exists whatever Weapon.ini loaded. */
		ini.load( OwnDataFile( "Weapon" ), INI_LOAD_OVERWRITE, &xferCRC );
		/* (G225, 2026-12-22) The army that is not in EA's game is out of the data.  A data folder from before still has its two files, and is read as it was. */
		if( TheLocalFileSystem->doesFileExist( "Data\\INI\\TurkiyeWeaponReforged.ini" ) )
			ini.load( AsciiString( "Data\\INI\\TurkiyeWeaponReforged.ini" ), INI_LOAD_OVERWRITE, &xferCRC );
		initSubsystem(TheObjectCreationListStore,"TheObjectCreationListStore", MSGNEW("GameEngineSubsystem") ObjectCreationListStore(), &xferCRC, "Data\\INI\\Default\\ObjectCreationList.ini", "Data\\INI\\ObjectCreationList.ini");
		/* Lists EA left out or got wrong, before any object names one: a list parsed again is cleared
			 and replaced whole, and a new name is simply added. */
		ini.load( OwnDataFile( "ObjectCreationList" ), INI_LOAD_OVERWRITE, &xferCRC );
		initSubsystem(TheLocomotorStore,"TheLocomotorStore", MSGNEW("GameEngineSubsystem") LocomotorStore(), &xferCRC, NULL, "Data\\INI\\Locomotor.ini");
		initSubsystem(TheSpecialPowerStore,"TheSpecialPowerStore", MSGNEW("GameEngineSubsystem") SpecialPowerStore(), &xferCRC, "Data\\INI\\Default\\SpecialPower.ini", "Data\\INI\\SpecialPower.ini");
		/* Powers edited in place (a scan Frenzy should not give) and the Demolitions General's own
			 Rebel Ambush, before any object names one. */
		ini.load( OwnDataFile( "SpecialPower" ), INI_LOAD_MULTIFILE, &xferCRC );
		initSubsystem(TheDamageFXStore,"TheDamageFXStore", MSGNEW("GameEngineSubsystem") DamageFXStore(), &xferCRC, NULL, "Data\\INI\\DamageFX.ini");
		initSubsystem(TheArmorStore,"TheArmorStore", MSGNEW("GameEngineSubsystem") ArmorStore(), &xferCRC, NULL, "Data\\INI\\Armor.ini");
		initSubsystem(TheBuildAssistant,"TheBuildAssistant", MSGNEW("GameEngineSubsystem") BuildAssistant, NULL);


	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheBuildAssistant = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////



		initSubsystem(TheThingFactory,"TheThingFactory", createThingFactory(), &xferCRC, "Data\\INI\\Default\\Object.ini", NULL, "Data\\INI\\Object");
		/* The fork's balance, written over EA's numbers after every object, weapon and armor exists.
			 MULTIFILE edits a template in place and leaves every field the file does not name as EA
			 wrote it, so the file holds the changes and nothing else; an Armor block still replaces
			 that armor whole.  It is in the INI CRC like the files it edits. */
		ini.load( OwnDataFile( "Balance" ), INI_LOAD_MULTIFILE, &xferCRC );
		/* Mistakes in EA's data for the nine generals, patched the same way: a copy that missed the
			 original's change, a wrong faction's sound, an icon naming an upgrade that does not exist. */
		ini.load( OwnDataFile( "Fixes" ), INI_LOAD_MULTIFILE, &xferCRC );
		if( TheLocalFileSystem->doesFileExist( "Data\\INI\\TurkiyeReforged.ini" ) )		// (G225) see above, beside its weapons
			ini.load( AsciiString( "Data\\INI\\TurkiyeReforged.ini" ), INI_LOAD_MULTIFILE, &xferCRC );
		/* (G225) The names that army's files gave out numbers to, up to here: an upgrade order in a replay names its upgrade by
			 its number (rs1, above), so the numbers are kept free and every replay recorded before still buys what it bought. */
		else
		{
			TheNameKeyGenerator->skipKeysTo( UPGRADES_START_AT_NAME_KEY );
			TheThingFactory->skipTemplateIDsTo( MAP_OBJECTS_START_AT_ID );
		}
		DEBUG_LOG(( "NAME KEYS: the upgrades start at %u, a map's own objects at id %u\n", TheNameKeyGenerator->peekNextKey(),
			(UnsignedInt)TheThingFactory->peekNextTemplateID() ));

	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheThingFactory = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////
    
    
		initSubsystem(TheUpgradeCenter,"TheUpgradeCenter", MSGNEW("GameEngineSubsystem") UpgradeCenter, &xferCRC, "Data\\INI\\Default\\Upgrade.ini", "Data\\INI\\Upgrade.ini");
		// An upgrade parsed again is edited in place, so this file names only what changes
		ini.load( OwnDataFile( "Upgrade" ), INI_LOAD_MULTIFILE, &xferCRC );
		/* Command buttons and sets, which the AI, the scripts and the build checks read: logic's, so
			 before the client and the logic (LOGIC-THREAD.md phase 2, M2).  A button names objects,
			 upgrades and special powers, so after them; the INI CRC takes the files at the end. */
		initSubsystem(TheCommandStore,"TheCommandStore", MSGNEW("GameEngineSubsystem") CommandStore, NULL);
		initSubsystem(TheGameClient,"TheGameClient", createGameClient(), NULL);


	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheGameClient = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////

	
		initSubsystem(TheAI,"TheAI", MSGNEW("GameEngineSubsystem") AI(), &xferCRC,  "Data\\INI\\Default\\AIData.ini", "Data\\INI\\AIData.ini");
		// SideInfo and SkirmishBuildList for the fork's factions: a side named again is edited, a new one added
		ini.load( OwnDataFile( "AIData" ), INI_LOAD_MULTIFILE, &xferCRC );
		initSubsystem(TheGameLogic,"TheGameLogic", createGameLogic(), NULL);
		initSubsystem(TheTeamFactory,"TheTeamFactory", MSGNEW("GameEngineSubsystem") TeamFactory(), NULL);
		initSubsystem(TheCrateSystem,"TheCrateSystem", MSGNEW("GameEngineSubsystem") CrateSystem(), &xferCRC, "Data\\INI\\Default\\Crate.ini", "Data\\INI\\Crate.ini");
		initSubsystem(ThePlayerList,"ThePlayerList", MSGNEW("GameEngineSubsystem") PlayerList(), NULL);
		initSubsystem(TheRecorder,"TheRecorder", createRecorder(), NULL);
		initSubsystem(TheRadar,"TheRadar", createRadar(), NULL);
		initSubsystem(TheVictoryConditions,"TheVictoryConditions", createVictoryConditions(), NULL);



	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheVictoryConditions = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		AsciiString fname;
		fname.format("Data\\%s\\CommandMap.ini", GetRegistryLanguage().str());
		initSubsystem(TheMetaMap,"TheMetaMap", MSGNEW("GameEngineSubsystem") MetaMap(), NULL, fname.str(), NULL);
		TheMetaMap->keepArrowsForCamera();

#if defined(_DEBUG) || defined(_INTERNAL)
		ini.load("Data\\INI\\CommandMapDebug.ini", INI_LOAD_MULTIFILE, NULL);
#endif

#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
		ini.load("Data\\INI\\CommandMapDemo.ini", INI_LOAD_MULTIFILE, NULL);
#endif

		// The player's own keys, which the launcher's Hotkeys page writes beside Options.ini:
		// CommandMap blocks laid over the ones above, and CommandButtonHotKey blocks for the command
		// bar.  Client only and never in the INI CRC, so a key here changes nothing for anyone else in
		// a match.  The file is the player's to edit by hand, and a broken one costs the keys from the
		// broken block on, not the start.  The options menu's Hotkeys page writes it too and reads it
		// again through HotKeyManager::reloadKeys.
		HotKeyManager::loadPlayerKeys();

		initSubsystem(TheActionManager,"TheActionManager", MSGNEW("GameEngineSubsystem") ActionManager(), NULL);
		//initSubsystem((CComObject<WebBrowser> *)TheWebBrowser,"(CComObject<WebBrowser> *)TheWebBrowser", (CComObject<WebBrowser> *)createWebBrowser(), NULL);
		initSubsystem(TheGameStateMap,"TheGameStateMap", MSGNEW("GameEngineSubsystem") GameStateMap, NULL, NULL, NULL );
		initSubsystem(TheGameState,"TheGameState", MSGNEW("GameEngineSubsystem") GameState, NULL, NULL, NULL );

		// Create the interface for sending game results
		// -online rates from OnlineSendReport, so its queue drops EA's results
		initSubsystem(TheGameResultsQueue,"TheGameResultsQueue",
			OnlineIsEnabled() ? OnlineCreateGameResults() : GameResultsInterface::createNewGameResultsInterface(), NULL, NULL, NULL, NULL);


	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheGameResultsQueue = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		// TheCommandStore parses these without the checksum, and the AI builds and hunts from them
		checksumFileContents( xferCRC, "Data\\INI\\Default\\CommandButton.ini" );
		checksumFileContents( xferCRC, "Data\\INI\\CommandButton.ini" );
		checksumFileContents( xferCRC, "Data\\INI\\CommandSet.ini" );
		checksumFileContents( xferCRC, OwnDataFile( "CommandSet" ).str() );
		checksumModels( xferCRC );

		xferCRC.close();
		TheWritableGlobalData->m_iniCRC = xferCRC.getCRC();
		DEBUG_LOG(("INI CRC is 0x%8.8X\n", TheGlobalData->m_iniCRC));

		TheSubsystemList->postProcessLoadAll();

		setFramesPerSecondLimit(TheGlobalData->m_framesPerSecondLimit);

		{
			extern void LoadScreen_showGround( void );		// (G525) a match's or a replay's: they load on the same board
			LoadScreen_showGround();
		}

		TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_musicOn, AudioAffect_Music);
		TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_soundsOn, AudioAffect_Sound);
		TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_sounds3DOn, AudioAffect_Sound3D);
		TheAudio->setOn(TheGlobalData->m_audioOn && TheGlobalData->m_speechOn, AudioAffect_Speech);
			
		// We're not in a network game yet, so set the network singleton to NULL.
		TheNetwork = NULL;

		//Create a default ini file for options if it doesn't already exist.
		//OptionPreferences prefs( TRUE );

		// If we turn m_quitting to FALSE here, then we throw away any requests to quit that
		// took place during loading. :-\ - jkmcd
		// If this really needs to take place, please make sure that pressing cancel on the audio 
		// load music dialog will still cause the game to quit.
		// m_quitting = FALSE;

		// for fingerprinting, we need to ensure the presence of these files


#if !defined(_INTERNAL) && !defined(_DEBUG)
		AsciiString dirName;
    dirName = TheArchiveFileSystem->getArchiveFilenameForFile("generalsbzh.sec");

		const char *missing = NULL;		// (G474) the ending is no longer silent, see below
    if (dirName.compareNoCase("genseczh.big") != 0)
		{
			DEBUG_LOG(("generalsbzh.sec was not found in genseczh.big - it was in '%s'\n", dirName.str()));
			m_quitting = TRUE;
			missing = "gensecZH.big";
		}
		
		dirName = TheArchiveFileSystem->getArchiveFilenameForFile("generalsazh.sec");
		const char *noPath = dirName.reverseFind('\\');
		if (noPath) {
			dirName = noPath + 1;
		}

		if (dirName.compareNoCase("musiczh.big") != 0)
		{
			DEBUG_LOG(("generalsazh.sec was not found in musiczh.big - it was in '%s'\n", dirName.str()));
			m_quitting = TRUE;
			missing = missing ? "gensecZH.big and no MusicZH.big" : "MusicZH.big";
		}

		// (G474) The program used to end here without a word.  No box in a run nobody watches: MessageBoxWrapper sees to that.
		if (missing != NULL)
		{
			AsciiString message;
			message.format( "Zero Hour Classic + cannot start: there is no %s in its folder.\n\nEA's own files belong there. Run \"Install Zero Hour Classic +\" again: it copies them from your own Zero Hour.", missing );
			MessageBoxWrapper( message.str(), "Zero Hour Classic +", MSGBOX_OK | MSGBOX_TASKMODAL | MSGBOX_ICONERROR );
		}
#endif


		// initialize the MapCache
		TheMapCache = MSGNEW("GameEngineSubsystem") MapCache;
		if (!TheMapCache->updateForOneMap( handedOverMap() ))		// (G524)
			TheMapCache->updateCache();


	#ifdef DUMP_PERF_STATS///////////////////////////////////////////////////////////////////////////
	GetPrecisionTimer(&endTime64);//////////////////////////////////////////////////////////////////
	sprintf(Buf,"----------------------------------------------------------------------------After TheMapCache->updateCache = %f seconds \n",((double)(endTime64-startTime64)/(double)(freq64)));
  startTime64 = endTime64;//Reset the clock ////////////////////////////////////////////////////////
	DEBUG_LOG(("%s", Buf));////////////////////////////////////////////////////////////////////////////
	#endif/////////////////////////////////////////////////////////////////////////////////////////////


		if (TheGlobalData->m_buildMapCache)
		{
			// just quit, since the map cache has already updated
			//populateMapListbox(NULL, true, true);
			m_quitting = TRUE;
		}
		
		// load the initial shell screen
		//TheShell->push( AsciiString("Menus/MainMenu.wnd") );
		
		// This allows us to run a map/reply from the command line
		if (TheGlobalData->m_initialFile.isEmpty() == FALSE)
		{
			AsciiString fname = TheGlobalData->m_initialFile;
			fname.toLower();

			if (fname.endsWithNoCase(".map"))
			{
				TheWritableGlobalData->m_shellMapOn = FALSE;
				TheWritableGlobalData->m_playIntro = FALSE;
				thePendingMapFile = TheGlobalData->m_initialFile;
			}
			else if (fname.endsWithNoCase(".rep"))
			{
				/* Playback cannot start here.  init() ends with TheSubsystemList->resetAll(), and
					 RecorderClass::reset() closes the file it is playing back and drops the mode to
					 NONE - after which the queued MSG_NEW_GAME starts a replay game with no command
					 stream behind it and the recorder, seeing mode NONE, starts *recording* that empty
					 game over the replay it was asked to play.  The menu path is unaffected because by
					 then the reset is long past.  So remember the name and open it below.

					 The shell map goes off for the same reason the .map branch turns it off: it is a
					 live game of its own, and a replay that fails to open would otherwise leave the
					 process sitting in it, which from the outside looks exactly like a hung playback. */
				TheWritableGlobalData->m_shellMapOn = FALSE;
				TheWritableGlobalData->m_playIntro = FALSE;
				// 2026-12-01: the quick saves' test plays a new match on the replay's map instead
				const UnsignedInt testSeconds = quickSaveTestSeconds();
				// 2026-12-02: the replay list's test ("60:1") opens the replay menu instead: a start
				// with no file, so the shell comes up as it does for a player (ReplayMenu.cpp, Shell::showShell)
				extern Bool ReplayMenuTest_wanted( void );
				extern Bool SkirmishLobbyTest_wanted( void );
				// 2026-12-03: the shell's picture test ("62:N") comes up on the main menu, its shell map behind it
				extern Bool ShellPictureTest_wanted( void );
				if (ReplayMenuTest_wanted())
					TheWritableGlobalData->m_initialFile.clear();
				else if (ShellPictureTest_wanted())
				{
					TheWritableGlobalData->m_initialFile.clear();
					TheWritableGlobalData->m_shellMapOn = TRUE;
				}
				else if (SkirmishLobbyTest_wanted())
					openSkirmishLobbyTest( fname );
				else if (testSeconds == 0)
				{
					thePendingReplayFile = fname;
					/* (G540) A replay the other program's list handed over is a player's: with its name left here the shell held it for a
						 start from the command line, and at the replay's end this program closed, with no score screen and no way back.
						 The score screen's test (900060:S) plays a replay to that end too. */
					extern UnsignedInt ScoreScreenTest_second( void );
					if (theEngineHandOverFile.isNotEmpty() || ScoreScreenTest_second() > 0)
						TheWritableGlobalData->m_initialFile.clear();
				}
				else if (!startQuickSaveTestMatch( fname, testSeconds ))
				{
					DEBUG_LOG(("QUICK SAVE TEST: the match could not be started; quitting\n"));
					m_quitting = TRUE;
				}
			}
			else if (fname.endsWithNoCase(".sav"))
			{
				TheWritableGlobalData->m_shellMapOn = FALSE;
				TheWritableGlobalData->m_playIntro = FALSE;
				thePendingSaveFile = TheGlobalData->m_initialFile;	// the name as given, not lowercased
			}
		}
		else if (TheGlobalData->m_netGameHosts.isNotEmpty())
		{
			/* Deferred for the same reason the replay is: the network game has to survive the
				 resetAll() that ends init(), and TheRecorder has to be past its reset before the
				 MSG_NEW_GAME that makes it start recording is queued. */
			TheWritableGlobalData->m_shellMapOn = FALSE;
			TheWritableGlobalData->m_playIntro = FALSE;
		}
		else if (TheGlobalData->m_autoSkirmishPlayers > 0)
		{
			startAutoSkirmish( TheGlobalData->m_autoSkirmishPlayers );
		}
		else if (theEngineHandOverFile.isNotEmpty())
		{
			// (2026-12-19) the big map's match the 60-step menu handed over
			if (!startHandedOverMatch())
				theEngineHandOverFile.clear();		// nothing handed over after all: an ordinary run
		}

		//
		if (TheMapCache && TheGlobalData->m_shellMapOn)
		{
			AsciiString lowerName = TheGlobalData->m_shellMapName;
			lowerName.toLower();

			MapCache::const_iterator it = TheMapCache->find(lowerName);
			if (it == TheMapCache->end())
			{
				TheWritableGlobalData->m_shellMapOn = FALSE;
			}
		}

		// (G30, 2026-12-11) the map behind the menus is the shell map scenario with the expanded camera
		// tour, when it is installed and nothing named
		// another one: GameData.ini's is EA's ShellMapMD, and -shellmap names any other.  Asked of the file
		// system, not the map cache: a map lying loose in the game's own Maps folder is in no cache (the
		// shipped maps' cache is the MapCache.ini of the archives, the scan is of the user's folder), and the
		// shell loads it by its name as -file does.  After the cache's check above, which keeps EA's map on.
		if (TheGlobalData->m_shellMapOn && TheGlobalData->m_shellMapName.compareNoCase( "Maps\\ShellMapMD\\ShellMapMD.map" ) == 0)
		{
			// (G393, 2026-12-23) the newest of them that is installed: "Polish" has the new airport, city and sea on the same tour, "CityFirst" a
			// round of its own on it that opens with the chase through the city (G406)
			static const char *const SCENARIOS[] = { "ShellMapScenario CityFirst", "ShellMapScenario Polish", "ShellMapScenario ExpandedCam" };
			Bool found = FALSE;
			for (size_t i = 0; TheFileSystem != NULL && !found && i < sizeof( SCENARIOS ) / sizeof( SCENARIOS[ 0 ] ); ++i)
			{
				AsciiString scenario;
				scenario.format( "Maps\\%s\\%s.map", SCENARIOS[ i ], SCENARIOS[ i ] );
				found = TheFileSystem->doesFileExist( scenario.str() );
				if (found)
					TheWritableGlobalData->m_shellMapName = scenario;
				DEBUG_LOG(( "SHELL MAP: %s%s\n", scenario.str(), found ? "" : " is not installed" ));
			}
		}

		if(!TheGlobalData->m_playIntro)
			TheWritableGlobalData->m_afterIntro = TRUE;

		//initDisabledMasks();
		
	}
	catch (ErrorCode ec)
	{
		/* Every ErrorCode but ERROR_INVALID_D3D used to leave here without a word, and init then ran
			 on to its tail with half its subsystems missing - the first frame faulted on a NULL
			 TheGameLogic and the crash log blamed GameEngine::update() for a failure that happened
			 during startup.  Say which code it was and where it left the engine. */
		DEBUG_LOG(("GameEngine::init - ErrorCode %d escaped initialization (TheGameLogic=%p, TheGameClient=%p)\n",
			(Int)ec, TheGameLogic, TheGameClient));
		if (ec == ERROR_INVALID_D3D)
		{
			RELEASE_CRASHLOCALIZED("ERROR:D3DFailurePrompt", "ERROR:D3DFailureMessage");
		}
		/* Anything else stops here as well.  Running on means running frames against subsystems that
			 were never built, and the access violation that follows names update() instead of the real
			 failure - which is how a bad -map argument came to read as "the game crashed on quit". */
		AsciiString why;
		why.format("GameEngine::init failed with ErrorCode 0x%08x.", (UnsignedInt)ec);
		RELEASE_CRASH((why.str()));
	}
	catch (const INIException &e)
	{
		if (e.mFailureMessage)
			RELEASE_CRASH((e.mFailureMessage));
		else
			RELEASE_CRASH(("Uncaught Exception during initialization."));
	}
	catch (decltype(INI_INVALID_DATA) code)
	{
		// an unnamed enum, so the ErrorCode catch above does not take it
		AsciiString why;
		why.format("GameEngine::init failed with INI error 0x%08x: game data names something that is not there or cannot be used.", (UnsignedInt)code);
		RELEASE_CRASH((why.str()));

	}
	catch (...)
	{
		RELEASE_CRASH(("Uncaught Exception during initialization."));
	}

	if(!TheGlobalData->m_playIntro)
		TheWritableGlobalData->m_afterIntro = TRUE;

	initKindOfMasks();
	initDisabledMasks();
	initDamageTypeFlags();

	TheSubsystemList->resetAll();
	HideControlBar();

	/* Now that every subsystem has been reset, the recorder can be handed the replay and keep
		 it: the file stays open, the mode stays PLAYBACK, and the MSG_NEW_GAME appended here is
		 the one the logic acts on. */
	if (thePendingReplayFile.isNotEmpty())
	{
		if (!TheRecorder->playbackFile( thePendingReplayFile ))
		{
			DEBUG_LOG(("-replay: '%s' could not be played back\n", thePendingReplayFile.str()));
			TheWritableGlobalData->m_shellMapOn = TRUE;
		}
		else if (theEngineHandOverFile.isNotEmpty())
			theHandedOverMatchIsNext = TRUE;		// (G540) as a match that was handed over: no main menu before it, one after its score screen
		thePendingReplayFile.clear();
	}

	/* Same point in the sequence, same reason: the world a save builds has to survive resetAll().
		 The menu path (doLoadGame in PopupSaveLoad.cpp) prepares a single player game first and falls
		 back to the shell if the load fails; do both here. */
	if (thePendingSaveFile.isNotEmpty())
	{
		startPendingSaveGame();
		thePendingSaveFile.clear();
	}

	if (thePendingMapFile.isNotEmpty())
	{
		TheWritableGlobalData->m_pendingFile = thePendingMapFile;
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument( GAME_SINGLE_PLAYER );
		msg->appendIntegerArgument( DIFFICULTY_NORMAL );
		msg->appendIntegerArgument( 0 );
		InitRandom( 0 );
		thePendingMapFile.clear();
	}

	if (TheGlobalData->m_netGameHosts.isNotEmpty() && TheGlobalData->m_initialFile.isEmpty())
	{
		startAutoNetGame();
	}
	if (theHandedOverNetGame.isNotEmpty())		// (G516)
	{
		if (TheLAN == NULL)
			TheLAN = NEW LANAPI();
		theHandedOverMatchIsNext = TheLAN->StartHandedOverGame( theHandedOverNetGame, theHandedOverNetIP );
		if (!theHandedOverMatchIsNext)
			theEngineHandOverFile.clear();		// the menus here, better than nothing
		theHandedOverNetGame.clear();
	}
}  // end init

/** -----------------------------------------------------------------------------------------------
	* Reset all necessary parts of the game engine to be ready to accept new game data 
	*/
void GameEngine::reset( void )
{
	LogicThread::finishBetweenTicks();		// (G129) before any part of the match is taken down
	SideJobs::wait();		// ...and what is made beside a picture that broke off reads the match too

	WindowLayout *background = TheWindowManager->winCreateLayout("Menus/BlankWindow.wnd");
	DEBUG_ASSERTCRASH(background,("We Couldn't Load Menus/BlankWindow.wnd"));
	// NULL when the file could not be read, which with the stock data means its drive has gone
	// (GameDataGone normally ends the game first); the backdrop is cosmetic, so go on without it
	if (background != NULL)
	{
		background->hide(FALSE);
		background->bringForward();
		background->getFirstWindow()->winClearStatus(WIN_STATUS_IMAGE);
	}
	Bool deleteNetwork = false;
	if (TheGameLogic->isInMultiplayerGame())
		deleteNetwork = true;

	// the clear-game tick resets from inside the tick; its sounds and effects have no game to play in
	LogicThread::discardEffects();
	TheSubsystemList->resetAll();
	// and what the objects' teardown asked for, GameLogic resetting last
	LogicThread::discardEffects();

	if (deleteNetwork)
	{
		DEBUG_ASSERTCRASH(TheNetwork, ("Deleting NULL TheNetwork!"));
		if (TheNetwork)
			delete TheNetwork;
		TheNetwork = NULL;
	}
	if(background)
	{
		background->destroyWindows();
		background->deleteInstance();
		background = NULL;
	}
}

/// -----------------------------------------------------------------------------------------------
DECLARE_PERF_TIMER(GameEngine_update)

/** -----------------------------------------------------------------------------------------------
 * Wall-clock pacing for the logic tick: update() may be called at any render rate, but a logic
 * frame is only "due" every 1000/logicFps milliseconds.
 *
 * A render pass longer than one logic frame owes the simulation more than one tick, and the debt
 * has to be payable or game speed silently becomes render speed - at 20fps a 30Hz match runs a
 * third slow. So the accumulator carries up to LOGIC_CATCHUP_MAX_FRAMES frames of debt and the
 * caller drains it in a loop, skipping the client half while it catches up.
 *
 * The cap is what keeps that from spiralling: when the logic frame itself is what blew the budget,
 * paying the debt would just queue more of the same work. Past the cap the surplus is dropped and
 * the match honestly runs slow - which is what the HUD's 'hz' readout reports.
 *
 * Free function (not a member, not static) so test_gameengine can link straight to it.
 */
Int GameEngine_logicCatchupMaxFrames( Int logicFps )
{
	if (logicFps <= 0)
		return 1;
	const Int frames = (Int)(logicFps * LOGIC_CATCHUP_MAX_MS / 1000.0f + 0.5f);
	return frames < 1 ? 1 : frames;
}

/* MSG_NEW_GAME refuses anything outside 1..1000 and falls back to m_framesPerSecondLimit
	 unclamped, so the answer stays inside that.  A FramesPerSecondLimit below retail's 15, or none at
	 all, is normal speed. */
Int GameEngine_matchFramesPerSecond( Bool turbo )
{
	Int fps = TheGlobalData->m_framesPerSecondLimit;
	if (fps < ConvertRetailFrames( 15 ))
		fps = LOGICFRAMES_PER_SECOND;
	if (turbo)
		fps *= 2;
	return fps > 1000 ? 1000 : fps;
}

Int GameEngine_missionFramesPerSecond( Int askedRetailFps, Int matchFps )
{
	if (askedRetailFps <= 0 || askedRetailFps >= RETAIL_LOGICFRAMES_PER_SECOND)
		return matchFps;
	return ConvertRetailFrames( askedRetailFps );
}

Real GameEngine_missionTimeRate( void )
{
	if (TheGameLogic == NULL || !TheGameLogic->isInSinglePlayerGame() || TheGameLogic->isInReplayGame())
		return 1.0f;
	return (Real)TheGameEngine->getFramesPerSecondLimit() / (Real)LOGICFRAMES_PER_SECOND;
}

Bool GameEngine_mayStartAnotherCatchupTick( Int ticksSoFar, Int maxTicks, Real elapsedMsInLoop )
{
	if (ticksSoFar >= maxTicks)
		return FALSE;
	return elapsedMsInLoop < LOGIC_CATCHUP_BUDGET_MS;
}

/* The debt survives on the accumulator and a pass under 16.7 ms earns less than a tick, so frames that
	 fit drain it on their own; only a pass over the line can build it, and that one is still paid. */
Bool GameEngine_catchupTickFitsPicture( Real passSoFarMS, Real lastTickMS )
{
	const Real PICTURE_MS = 16.7f;
	return passSoFarMS >= PICTURE_MS || passSoFarMS + lastTickMS * 1.25f < PICTURE_MS;
}

/* (G89a, 2026-12-19: the game slows down in big fights.)  A 56-AI match ran one tick a picture from the first
	 minute to the last - 46 a second early, 20 to 25 late against the 60 the match asks for - because each picture took
	 the card 40 to 50 ms and the processor sat in the present for 27 to 36 of them, and the two rules above never let a
	 25 ms tick follow a pass that long.  Those rules keep catch-up ticks from holding back the next picture; but while
	 the card is the slower one, the next picture cannot start sooner anyway: the swap chain hands the processor back
	 only when the card has room.  So a catch-up tick that fits in what the card still takes after the processor's own
	 work (its time a frame, less a tenth, less the pass's own work not counting its waits for the card) costs the
	 picture nothing, and the match keeps its speed.  The ticks are the same ticks in the same order, run as the
	 catch-up loop always ran them; only how many a pass runs changes.  "96:0" in a replay profile turns it off. */
Bool GameEngine_catchupTickFitsGpuSlack( Real gpuFrameMS, Real passWorkMS, Real catchupSoFarMS, Real lastTickMS )
{
	if (gpuFrameMS <= 0.0f || lastTickMS <= 0.0f)
		return FALSE;
	return catchupSoFarMS + lastTickMS <= gpuFrameMS * 0.9f - passWorkMS;
}

/* R1, smooth motion: when the last logic tick was due and how long a tick lasts, so the renderer can
	 show models between their last two logic states (W3DSmoothMotion.h).  Read, never written, by the
	 client; nothing here reaches the logic.  Set by noteLogicTickDue after each pass's ticks. */
static Int64 s_lastTickDueTicks = 0;
static Real s_msPerLogicTick = 0.0f;

Real GameEngine_tickFraction( Int64 now, Int64 due, Real msPerTick, Int64 ticksPerSecond )
{
	if (msPerTick <= 0.0f || ticksPerSecond <= 0)
		return 1.0f;
	const Real fraction = (Real)((double)(now - due) * 1000.0 / (double)ticksPerSecond) / msPerTick;
	return fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);
}

/* -recordfps: which of the logic frame's pictures the coming draw is.  The logic loop moves it on once a
	 pass and runs the next frame after the last one (the fast-mode branch in GameEngine::update). */
static Int s_videoPicture = 0;

static Bool isVideoFrame( Int frame )
{
	if (TheGlobalData->m_videoEndFrame <= 0 || TheGameLogic == NULL || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return FALSE;
	return frame >= TheGlobalData->m_videoStartFrame && frame <= TheGlobalData->m_videoEndFrame;
}

/* A pass that draws a recorded picture or runs the tick into the first one: one logic frame a pass
	 (fast mode in planLogicPass), and never a tick beside the draw (planOverlappedTick). */
static Bool isVideoPass( void )
{
	const Int frame = (Int)TheGameLogic->getFrame();
	return isVideoFrame( frame ) || isVideoFrame( frame + 1 );
}

/* -recordfps's pictures of a recorded logic frame.  A network game's clock is the network's, one logic
	 frame a pass or more, and -headless draws no picture to make more of */
static Int videoPicturesOn( Int frame )
{
	if (TheNetwork != NULL || TheGlobalData->m_headless || !isVideoFrame( frame ))
		return 1;
	return TheGlobalData->m_videoPictures;
}

Bool GameEngine_isVideoFrame( void )
{
	return TheGameLogic != NULL && isVideoFrame( (Int)TheGameLogic->getFrame() );
}

Int GameEngine_videoPictures( void )
{
	return TheGameLogic == NULL ? 1 : videoPicturesOn( (Int)TheGameLogic->getFrame() );
}

Bool GameEngine_videoBlends( void )
{
	if (TheGameLogic == NULL)
		return FALSE;
	const Int frame = (Int)TheGameLogic->getFrame();
	return videoPicturesOn( frame ) > 1 || videoPicturesOn( frame + 1 ) > 1;
}

Int GameEngine_videoFramesPerSecond( void )
{
	return TheNetwork != NULL || TheGlobalData->m_headless ? LOGICFRAMES_PER_SECOND
		: LOGICFRAMES_PER_SECOND * TheGlobalData->m_videoPictures;
}

Int GameEngine_videoPicture( void )
{
	// a match that ended between two pictures of a frame leaves the count where it was
	return GameEngine_videoPictures() > 1 ? s_videoPicture : 0;
}

Real GameEngine_pictureFrame( void )
{
	const Int pictures = GameEngine_videoPictures();
	return (Real)TheGameLogic->getFrame() - (Real)(pictures - 1 - GameEngine_videoPicture()) / (Real)pictures;
}

UnsignedInt GameEngine_pictureMilliseconds( void )
{
	const Int64 pictures = GameEngine_videoPictures();
	const Int64 shown = (Int64)TheGameLogic->getFrame() * pictures - (pictures - 1 - GameEngine_videoPicture());
	return shown <= 0 ? 0 : (UnsignedInt)(shown * 1000 / (LOGICFRAMES_PER_SECOND * pictures));
}

Real GameEngine_logicTickFraction( void )
{
	const Int pictures = GameEngine_videoPictures();
	if (pictures > 1)
		return (Real)(GameEngine_videoPicture() + 1) / (Real)pictures;
	return GameEngine_tickFraction( Clock_Ticks(), s_lastTickDueTicks, s_msPerLogicTick, Clock_Ticks_Per_Second() );
}

Bool GameEngine_logicTickPosition( Int64 at, double *position, Real *msPerTick )
{
	if (GameEngine_videoPictures() > 1 || s_msPerLogicTick <= 0.0f || Clock_Ticks_Per_Second() <= 0)
		return FALSE;
	*msPerTick = s_msPerLogicTick;
	*position = (double)(at - s_lastTickDueTicks) * 1000.0 / (double)Clock_Ticks_Per_Second() / (double)s_msPerLogicTick;
	return TRUE;
}

Bool GameEngine_isLogicFrameDue( Real& accumMs, Real elapsedMs, Int logicFps )
{
	if (logicFps <= 0)
		return TRUE;
	const Real msPerLogicFrame = 1000.0f / logicFps;
	const Real maxAccumMs = msPerLogicFrame * GameEngine_logicCatchupMaxFrames(logicFps);
	if (elapsedMs > maxAccumMs)
		elapsedMs = maxAccumMs;
	accumMs += elapsedMs;
	if (accumMs > maxAccumMs)
		accumMs = maxAccumMs;
	if (accumMs < msPerLogicFrame)
		return FALSE;
	accumMs -= msPerLogicFrame;
	return TRUE;
}

/** -----------------------------------------------------------------------------------------------
 * Update the game engine by updating the GameClient and GameLogic singletons.
 * The client runs as fast as possible; TheGameLogic is limited to a fixed wall-clock
 * framerate (m_maxFPS, the game-speed setting), so game speed does not scale with the
 * render framerate.
 */
#ifdef DEBUG_LOGGING
//
// Frame rate watchdog.  A slow logic frame and a slow render both show up to the player as the same
// stutter, and the logic-side slow-frame log cannot tell them apart because it never sees the client
// half of the loop.  So time both halves of every pass and, once a second, say what the rate was and
// where the time went - but only when the rate actually dropped, so a smooth match logs nothing.
//
extern Real TheClientDrawMS;			///< GameClient.cpp: how long the last TheDisplay->DRAW() took
extern Real TheSceneDrawMS;				///< ...of which the 3D world
extern Real TheUIDrawMS;					///< ...and the interface over it
extern Real TheUIPostDrawMS;			///< ...of which the overlays and the HUD strips
extern Real TheWindowRepaintMS;		///< ...and the window system's repaint
extern Real TheParticleUpdateMS;		///< GameClient.cpp: the three places particles cost
extern Real TheParticleFillMS;
extern Real TheTranslucentMS;
extern UnsignedInt TheTranslucentDraws;
extern UnsignedInt TheSortingPolygonsRefused;
extern UnsignedInt TheParticlesPastGroupLimit;
extern Real TheShadowMapMS;
extern Int TheShadowMapCasters;
extern UnsignedInt TheShadowMapDraws;
extern Real ThePostChainMS;
extern Real TheIconDrawMS;
extern UnsignedInt TheSceneDrawCalls;
extern Real TheSortingSortMS;
extern Real TheSortingCopyMS;
extern Real TheSortingDrawMS;
extern UnsignedInt TheSortingEntries;
extern Real TheSceneVisibilityMS;			///< (Multi-Core 14b) the scene's own parts, GameClient.cpp
extern Real TheSceneFrameUpdateMS;
extern Real TheSceneTerrainMS;
extern Real TheSceneObjectsMS;
extern Real TheSceneFlushMS;
extern UnsignedInt TheSceneVisibleObjects;
extern unsigned TheInstancedDraws;				///< (Multi-Core 15) dx8renderer.cpp: the pass's instanced draws,
extern unsigned TheInstancedMeshes;				///< ...the meshes they drew,
extern unsigned TheInstancedFallbacks;			///< ...groups drawn a mesh at a time after all,
extern float TheInstancedGroupMS;				///< ...the grouping, and the instances' matrices on the helpers
extern float TheInstancedProductMS;
extern unsigned SortingRenderer_PacketDraws;	///< (Multi-Core 19) sortingrenderer.cpp: see-through runs drawn from their class's first
extern unsigned SortingRenderer_DeferredBatches;	///< (Multi-Core 23) sortingrenderer.cpp: see-through batches drawn from the helpers' lists,
extern unsigned SortingRenderer_BatchesDrawnHere;	///< ...those big enough drawn here after all,
extern unsigned SortingRenderer_DeferredRunsDrawn;	///< ...the runs the lists drew,
extern unsigned SortingRenderer_DeferredLists;		///< ...and the lists
extern const char * Direct3D11_Deferred_Path( void );	///< (Multi-Core 23) dx11runtime.cpp: where the see-through runs are recorded
extern UnsignedInt TheWalkPlanned;				///< (Multi-Core 29) W3DScene.cpp: the occluded flush's objects planned on the helpers,
extern UnsignedInt TheWalkObjects;				///< ...and the objects it walked
extern unsigned TheMeshCategoryRenders;		///< (2026-11-25) dx8renderer.cpp: the texture categories drawn,
extern unsigned TheMeshTasksSingle;			///< ...their meshes drawn a draw each,
extern unsigned TheMeshTasksSorted;			///< ...handed to the sorting pool,
extern unsigned TheMeshTasksOverride;		///< ...and drawn with a fade or material override
extern unsigned TheRender2DDraws;				///< (2026-11-25) render2d.cpp: the 2D draws
extern unsigned TheTextSentenceRenders;		///< ...render2dsentence.cpp: the sentences among them
extern unsigned TheSingleNoInstancing, TheSingleBlended, TheSingleAlone, TheSingleMeshKind, TheSingleUniquePiece, TheSingleUniqueLight;	///< dx8renderer.cpp
extern unsigned TheOverrideFade, TheOverrideMaterial;
/* (G99d) dx8renderer.cpp: why a flush drew with no instancing (off, Direct3D 9, the sun's depth pass, nothing met twice,
	 after the flush's instanced part: skins, decal meshes, delayed passes), the picture's flushes in order, and the
	 names of the meshes drawn one at a time (the classes as dx8renderer.h's DX8_DRAW_NAMES_*) */
enum { PROFILE_NO_INSTANCING_WHYS = 5, PROFILE_DRAW_FLUSH_SLOTS = 16, PROFILE_DRAW_NAME_CLASSES = 10 };
extern unsigned TheNoInstancingWhy[ PROFILE_NO_INSTANCING_WHYS ];
extern unsigned TheNoInstancingByFlush[ PROFILE_DRAW_FLUSH_SLOTS ], TheInstancedByFlush[ PROFILE_DRAW_FLUSH_SLOTS ], TheSinglesByFlush[ PROFILE_DRAW_FLUSH_SLOTS ];
extern unsigned TheFlushesThisPicture;
extern unsigned TheSkinRunDraws, TheSkinRunMeshes;		// (G99a) dx8renderer.cpp: runs of skins drawn as one
extern bool DX8MeshRenderer_CountNames;
int DX8MeshRenderer_Top_Draw_Names( int name_class, int most, const char **names, unsigned *counts, unsigned *copies, unsigned *total, unsigned *distinct );
void DX8MeshRenderer_Clear_Draw_Names( void );
extern unsigned TheD3D9TransformSets, TheD3D9TransformGets, TheD3D9ViewportSets;	///< dx8wrapper.cpp
extern unsigned TheBatch2DFlushes, TheBatch2DUntextured, TheBatch2DVertices;	///< W3DDisplay.cpp

/* (Multi-Core 14b) 2026-11-23: the gameplay profile's passes, every one of them and the heavy ones
	 (over 25 ms with the wait for the tick), and a line every ten seconds of the match. */
struct ProfilePassSums
{
	Int64 passes;
	double client, render, scene, visibility, frameUpdate, terrain, objects, flush, translucent, ui, rest, logic, ticks,
		drawCalls, visible;
	double instancedDraws, instancedMeshes, instancedFallbacks, instancedGroup, instancedProduct;		// (Multi-Core 15)
	double packetDraws;		// (Multi-Core 19)
	double deferredBatches, batchesHere, deferredRuns, deferredLists;		// (Multi-Core 23)
	double walkPlanned, walkObjects;		// (Multi-Core 29)
	double meshCategories, meshSingle, meshSorted, meshOverride, render2D;		// (2026-11-25)
	double singleNoInstancing, singleBlended, singleAlone, singleMeshKind, singleUniquePiece, singleUniqueLight, overrideFade, overrideMaterial, textSentences;
	double d3d9TransformSets, d3d9TransformGets, d3d9ViewportSets;
	double batch2DFlushes, batch2DUntextured, batch2DVertices;
	double noInstancingWhy[ PROFILE_NO_INSTANCING_WHYS ], flushes;		// (G99d)
	double skinRunDraws, skinRunMeshes;		// (G99a)
	double noInstancingByFlush[ PROFILE_DRAW_FLUSH_SLOTS ], instancedByFlush[ PROFILE_DRAW_FLUSH_SLOTS ], singlesByFlush[ PROFILE_DRAW_FLUSH_SLOTS ];
};
static Bool thePassProfileOn = FALSE;
static ProfilePassSums thePassProfileAll, thePassProfileHeavy, thePassProfileWindow;
static UnsignedInt thePassProfileWindowFrame = 0, thePassProfileWindowMs = 0;
static const Real PROFILE_HEAVY_PASS_MS = 25.0f;

static void addProfilePass( ProfilePassSums &sums, Real clientMS, Real radarMS, Real audioMS, Real logicMS, Int logicTicks )
{
	++sums.passes;
	sums.client += clientMS;
	sums.render += TheClientDrawMS;
	sums.scene += TheSceneDrawMS;
	sums.visibility += TheSceneVisibilityMS;
	sums.frameUpdate += TheSceneFrameUpdateMS;
	sums.terrain += TheSceneTerrainMS;
	sums.objects += TheSceneObjectsMS;
	sums.flush += TheSceneFlushMS;
	sums.translucent += TheTranslucentMS;
	sums.ui += TheUIDrawMS;
	sums.rest += clientMS - TheClientDrawMS - radarMS - audioMS;
	sums.logic += logicMS;
	sums.ticks += logicTicks;
	sums.drawCalls += TheSceneDrawCalls;
	sums.visible += TheSceneVisibleObjects;
	sums.instancedDraws += TheInstancedDraws;
	sums.instancedMeshes += TheInstancedMeshes;
	sums.instancedFallbacks += TheInstancedFallbacks;
	sums.instancedGroup += TheInstancedGroupMS;
	sums.instancedProduct += TheInstancedProductMS;
	sums.packetDraws += SortingRenderer_PacketDraws;
	sums.deferredBatches += SortingRenderer_DeferredBatches;
	sums.batchesHere += SortingRenderer_BatchesDrawnHere;
	sums.deferredRuns += SortingRenderer_DeferredRunsDrawn;
	sums.deferredLists += SortingRenderer_DeferredLists;
	sums.walkPlanned += TheWalkPlanned;
	sums.walkObjects += TheWalkObjects;
	sums.meshCategories += TheMeshCategoryRenders;
	sums.meshSingle += TheMeshTasksSingle;
	sums.meshSorted += TheMeshTasksSorted;
	sums.meshOverride += TheMeshTasksOverride;
	sums.render2D += TheRender2DDraws;
	sums.singleNoInstancing += TheSingleNoInstancing;
	sums.singleBlended += TheSingleBlended;
	sums.singleAlone += TheSingleAlone;
	sums.singleMeshKind += TheSingleMeshKind;
	sums.singleUniquePiece += TheSingleUniquePiece;
	sums.singleUniqueLight += TheSingleUniqueLight;
	sums.overrideFade += TheOverrideFade;
	sums.overrideMaterial += TheOverrideMaterial;
	sums.textSentences += TheTextSentenceRenders;
	sums.d3d9TransformSets += TheD3D9TransformSets;
	sums.d3d9TransformGets += TheD3D9TransformGets;
	sums.d3d9ViewportSets += TheD3D9ViewportSets;
	sums.batch2DFlushes += TheBatch2DFlushes;
	sums.batch2DUntextured += TheBatch2DUntextured;
	sums.batch2DVertices += TheBatch2DVertices;
	for( Int w = 0; w < PROFILE_NO_INSTANCING_WHYS; ++w )		// (G99d)
		sums.noInstancingWhy[ w ] += TheNoInstancingWhy[ w ];
	for( Int f = 0; f < PROFILE_DRAW_FLUSH_SLOTS; ++f )
	{
		sums.noInstancingByFlush[ f ] += TheNoInstancingByFlush[ f ];
		sums.instancedByFlush[ f ] += TheInstancedByFlush[ f ];
		sums.singlesByFlush[ f ] += TheSinglesByFlush[ f ];
	}
	sums.flushes += TheFlushesThisPicture;
	sums.skinRunDraws += TheSkinRunDraws;		// (G99a)
	sums.skinRunMeshes += TheSkinRunMeshes;
}

static void describeProfilePasses( const char *what, const ProfilePassSums &sums, double seconds )
{
	if( sums.passes == 0 )
	{
		DEBUG_LOG(( "%s: no pictures\n", what ));
		return;
	}
	const double n = (double)sums.passes;
	char rate[ 48 ] = "";
	if( seconds > 0.0 )
		snprintf( rate, sizeof( rate ), " in %.0f s (%.1f a second)", seconds, n / seconds );
	DEBUG_LOG(( "%s: %lld pictures%s | the main thread %.2f ms a picture: drawing %.2f (the scene %.2f: which objects are in view %.2f, their frame updates %.2f, terrain %.2f, the objects handed over %.2f, drawn %.2f, of it see-through %.2f; the interface %.2f), the rest of the client %.2f | waiting for or running logic ticks %.2f (%.2f ticks) | %.0f draw calls, %.0f objects in view | instanced: %.0f draws for %.0f meshes (%.2f groups fell back), grouping %.2f ms, the instances' matrices on the helpers %.2f ms | see-through runs drawn from their class's first: %.0f; from the helpers' lists: %.0f runs in %.0f lists, %.2f batches (%.2f drawn here) | the occluded flush's objects planned on the helpers: %.0f of %.0f\n",
		what, (long long)sums.passes, rate, sums.client / n, sums.render / n, sums.scene / n, sums.visibility / n, sums.frameUpdate / n,
		sums.terrain / n, sums.objects / n, sums.flush / n, sums.translucent / n, sums.ui / n, sums.rest / n, sums.logic / n, sums.ticks / n,
		sums.drawCalls / n, sums.visible / n, sums.instancedDraws / n, sums.instancedMeshes / n, sums.instancedFallbacks / n,
		sums.instancedGroup / n, sums.instancedProduct / n, sums.packetDraws / n,
		sums.deferredRuns / n, sums.deferredLists / n, sums.deferredBatches / n, sums.batchesHere / n,
		sums.walkPlanned / n, sums.walkObjects / n ));
	DEBUG_LOG(( "%s, what was drawn: %.0f texture categories, their meshes %.0f a draw each, %.0f to the sorting pool, %.0f with a fade or material override | %.0f 2D draws\n",
		what, sums.meshCategories / n, sums.meshSingle / n, sums.meshSorted / n, sums.meshOverride / n, sums.render2D / n ));
	DEBUG_LOG(( "%s, why a draw each: %.0f in a flush with no instancing, %.0f in a category that blends or keeps the depth, %.0f alone in their category, %.0f meshes an instance cannot be, %.0f the only one of their piece, %.0f lit unlike any other of their piece | overrides: %.0f fades, %.0f material | %.0f of the 2D draws' calls were sentences\n",
		what, sums.singleNoInstancing / n, sums.singleBlended / n, sums.singleAlone / n, sums.singleMeshKind / n, sums.singleUniquePiece / n, sums.singleUniqueLight / n,
		sums.overrideFade / n, sums.overrideMaterial / n, sums.textSentences / n ));
	DEBUG_LOG(( "%s, the Direct3D 9 device behind Direct3D 11: %.0f transforms set, %.0f read back, %.0f viewports set | the display's 2D batches: %.0f drawn, %.0f of them untextured, %.1f quads each\n",
		what, sums.d3d9TransformSets / n, sums.d3d9TransformGets / n, sums.d3d9ViewportSets / n,
		sums.batch2DFlushes / n, sums.batch2DUntextured / n, sums.batch2DFlushes > 0.0 ? sums.batch2DVertices / 4.0 / sums.batch2DFlushes : 0.0 ));
	// (G99d) why the flushes drew with no instancing, and the picture's flushes in order
	DEBUG_LOG(( "%s, no instancing, why: %.0f instancing off, %.0f Direct3D 9, %.0f the sun's depth pass, %.0f nothing met twice in the flush, %.0f after the flush's instanced part (skins, decal meshes, delayed passes) | %.1f mesh flushes a picture | skins drawn in runs: %.1f draws for %.1f meshes\n",
		what, sums.noInstancingWhy[ 0 ] / n, sums.noInstancingWhy[ 1 ] / n, sums.noInstancingWhy[ 2 ] / n, sums.noInstancingWhy[ 3 ] / n, sums.noInstancingWhy[ 4 ] / n,
		sums.flushes / n, sums.skinRunDraws / n, sums.skinRunMeshes / n ));
	char flushText[ 1200 ];
	Int at = 0;
	flushText[ 0 ] = 0;
	for( Int f = 0; f < PROFILE_DRAW_FLUSH_SLOTS && at < (Int)sizeof( flushText ) - 80; ++f )
	{
		if( sums.singlesByFlush[ f ] <= 0.0 && sums.instancedByFlush[ f ] <= 0.0 )
			continue;
		at += snprintf( flushText + at, sizeof( flushText ) - at, " #%d%s: %.0f a draw each (%.0f with no instancing), %.0f instanced;", (int)f,
			f == PROFILE_DRAW_FLUSH_SLOTS - 1 ? " and later" : "", sums.singlesByFlush[ f ] / n, sums.noInstancingByFlush[ f ] / n, sums.instancedByFlush[ f ] / n );
	}
	DEBUG_LOG(( "%s, the mesh flushes in their order:%s\n", what, flushText ));
}

/** (G99d) the names of the meshes drawn one at a time, by why, over the profile's pictures */
static void describeProfileDrawNames( double pictures )
{
	static const char *const classNames[ PROFILE_DRAW_NAME_CLASSES ] = { "with no instancing", "in a category that blends or keeps the depth",
		"alone in their category", "meshes an instance cannot be", "the only one of their piece", "lit unlike any other of their piece",
		"with a fade", "with a material override", "to the sorting pool", "instanced (meshes)" };
	if( pictures <= 0.0 )
		return;
	for( Int c = 0; c < PROFILE_DRAW_NAME_CLASSES; ++c )
	{
		const char *names[ 24 ];
		unsigned counts[ 24 ], copies[ 24 ], total = 0, distinct = 0;
		const int n = DX8MeshRenderer_Top_Draw_Names( c, 24, names, counts, copies, &total, &distinct );
		char text[ 3000 ];
		Int at = 0;
		text[ 0 ] = 0;
		for( int i = 0; i < n && at < (Int)sizeof( text ) - 120; ++i )
			at += snprintf( text + at, sizeof( text ) - at, "%s%s %.1f (%u)", i ? "," : "", names[ i ], counts[ i ] / pictures, copies[ i ] );
		DEBUG_LOG(( "PROFILE DRAW NAMES %s: %.1f a picture, %u names | most (a picture, model copies): %s\n", classNames[ c ], total / pictures, distinct, text ));
	}
}

static void noteProfilePass( Real clientMS, Real radarMS, Real audioMS, Real logicMS, Int logicTicks )
{
	if( !thePassProfileOn )
		return;
	addProfilePass( thePassProfileAll, clientMS, radarMS, audioMS, logicMS, logicTicks );
	if( clientMS + logicMS > PROFILE_HEAVY_PASS_MS )
		addProfilePass( thePassProfileHeavy, clientMS, radarMS, audioMS, logicMS, logicTicks );
	addProfilePass( thePassProfileWindow, clientMS, radarMS, audioMS, logicMS, logicTicks );
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( frame >= thePassProfileWindowFrame + 10 * LOGICFRAMES_PER_SECOND )
	{
		const UnsignedInt nowMs = Clock_Milliseconds();
		char what[ 96 ];
		snprintf( what, sizeof( what ), "PROFILE WINDOW %u:%02u-%u:%02u", thePassProfileWindowFrame / LOGICFRAMES_PER_SECOND / 60,
			( thePassProfileWindowFrame / LOGICFRAMES_PER_SECOND ) % 60, frame / LOGICFRAMES_PER_SECOND / 60, ( frame / LOGICFRAMES_PER_SECOND ) % 60 );
		describeProfilePasses( what, thePassProfileWindow, ( nowMs - thePassProfileWindowMs ) / 1000.0 );
		memset( &thePassProfileWindow, 0, sizeof( thePassProfileWindow ) );
		thePassProfileWindowFrame = frame;
		thePassProfileWindowMs = nowMs;
	}
}

/** Particle cost summed over an unattended run, per drawn frame, for HEADLESS PARTICLECOST. */
struct ParticleCostTotals
{
	Int			m_passes;
	double	m_updateMS;
	double	m_fillMS;
	double	m_flushMS;
	double	m_draws;
	double	m_particles;
	double	m_onScreen;
	double	m_refusedPolygons;
	double	m_pastGroupLimit;
	UnsignedInt	m_peakParticles;
};
static ParticleCostTotals theParticleCost;

#endif

// Outside the DEBUG_LOGGING block above on purpose: the frame-time histogram below is not debug
// instrumentation, it ships, and it needs this.
static Real engineElapsedMS( const Int64 &from, const Int64 &to )
{
	Int64 freq;
	freq = Clock_Ticks_Per_Second();
	if( freq < 1 )
		return 0.0f;
	return (Real)((double)(to - from) * 1000.0 / (double)freq);
}

/** -----------------------------------------------------------------------------------------------
 * Frame time as a distribution, not as an average.
 *
 * A mean is exactly the statistic that hides a stutter: a match that runs at 3ms and hitches to
 * 120ms four times a minute has a beautiful average and is horrible to play.  What a player feels
 * is the tail - so this keeps the tail and throws the mean in as an afterthought.
 *
 * A fixed histogram, because the alternative is keeping every sample: 0.25ms buckets out to 64ms
 * plus one overflow bucket, which is 257 Ints of static storage, no allocation, and one add per
 * frame.  Percentiles come out of the buckets (so they are accurate to a quarter of a millisecond,
 * which is far finer than anything that matters here); the worst frame is kept exactly, because the
 * worst frame is the one that gets complained about.
 */
class FrameTimeHistogram
{
public:
	enum { BUCKET_COUNT = 257, LAST_BUCKET = BUCKET_COUNT - 1 };
	static const Real BUCKET_MS;			// width of one bucket

	void reset( void )
	{
		m_count = 0;
		m_sumMS = 0.0;
		m_worstMS = 0.0f;
		m_worstAtFrame = 0;
		for( Int i = 0; i < BUCKET_COUNT; ++i )
			m_buckets[ i ] = 0;
	}

	void note( Real ms, UnsignedInt logicFrame )
	{
		if( ms < 0.0f )
			return;										// a clock that went backwards is not a frame time

		++m_count;
		m_sumMS += ms;
		if( ms > m_worstMS )
		{
			m_worstMS = ms;
			m_worstAtFrame = logicFrame;
		}

		Int bucket = (Int)(ms / BUCKET_MS);
		if( bucket > LAST_BUCKET )
			bucket = LAST_BUCKET;		// everything past 64ms lands together; it is all "terrible"
		++m_buckets[ bucket ];
	}

	Int count( void ) const { return m_count; }
	Real worstMS( void ) const { return m_worstMS; }
	UnsignedInt worstAtFrame( void ) const { return m_worstAtFrame; }
	Real meanMS( void ) const { return m_count ? (Real)(m_sumMS / m_count) : 0.0f; }

	/** The bucket boundary at or below which `fraction` of the frames fall.  Reported as the top of
		the bucket, so it never claims a frame was faster than it was. */
	Real percentileMS( Real fraction ) const
	{
		if( m_count <= 0 )
			return 0.0f;
		const Int target = (Int)(fraction * m_count);
		Int running = 0;
		for( Int i = 0; i < BUCKET_COUNT; ++i )
		{
			running += m_buckets[ i ];
			if( running > target )
				return (i == LAST_BUCKET) ? m_worstMS : (Real)(i + 1) * BUCKET_MS;
		}
		return m_worstMS;
	}

	/** How many frames took longer than `ms`.  This is the stutter count: pick the budget the
		frame is supposed to fit in and this says how often it did not. */
	Int countOver( Real ms ) const
	{
		Int over = 0;
		const Int firstBad = (Int)(ms / BUCKET_MS) + 1;
		for( Int i = firstBad; i < BUCKET_COUNT; ++i )
			over += m_buckets[ i ];
		return over;
	}

private:
	Int m_buckets[ BUCKET_COUNT ];
	Int m_count;
	double m_sumMS;
	Real m_worstMS;
	UnsignedInt m_worstAtFrame;
};

const Real FrameTimeHistogram::BUCKET_MS = 0.25f;

/* One for the whole loop pass - what the player's eye is on - and one for the logic tick alone,
	 because those are two different stutters with two different fixes: a long render frame drops a
	 picture, a logic tick over its 33ms budget drops the whole simulation behind the wall clock. */
static FrameTimeHistogram theFrameTimes;
static FrameTimeHistogram theLogicTimes;
static Bool theFrameTimesStarted = FALSE;

/* The pass split the way a logic thread would split it (docs/plans/LOGIC-THREAD.md, phase 0).
	 A pass that ran a tick and one that did not are two different frames, and the mixed tail hides
	 which of them is long.  Inside a pass, "render" is what a logic thread could run beside: the scene
	 render and present, W3DDisplay::draw from after the particle update to after End_Render.  "Sync"
	 is the rest of the pass minus the tick: input, the drawable walk, the view update, the particles,
	 audio, radar, UI.  "Overlapped" is what the pass would cost with the tick beside the render,
	 sync + max(render, tick), and for a pass without a tick the pass itself. */
Real TheOverlapWindowMS = 0.0f;			///< W3DDisplay::draw, after the particle update to after End_Render
static Real thePassLogicMS = 0.0f;
static Int thePassLogicTicks = 0;
static FrameTimeHistogram theTickPass, theTickSync, theTickRender, theTickLogic;
static FrameTimeHistogram theRenderPass, theRenderSync, theRenderRender, theOverlapped;
#ifdef DEBUG_LOGGING
/* The sun's depth pass a picture (W3DVolumetricShadowManager::renderShadowMap), for HEADLESS SHADOWMAP:
	 the scene timer holds it and cannot say how much of it, and a crowd's tail is in it. */
static FrameTimeHistogram theShadowPassTimes;
static double theShadowCasterSum = 0.0;
static double theShadowDrawSum = 0.0;
static Real theShadowNotedMS = 0.0f;			///< what this pass's earlier pictures noted, zeroed with the pass's counters
static Int theShadowNotedCasters = 0;
static UnsignedInt theShadowNotedDraws = 0;
#endif
static Int64 thePassStart = 0;			///< execute's pass start, moved on by every extra picture
static Int thePassPictures = 0;			///< the extra pictures this pass presented before its last
// (G89a) the card's time a frame, and the processor's waits for it since the last take (dx11runtime.cpp)
extern float Direct3D11_Recent_Gpu_Frame_Ms();
extern float Direct3D11_Take_Gpu_Wait_Ms();
/// (G89a) catch-up ticks run in the card's time (GameEngine_catchupTickFitsGpuSlack), for the FPS line
static UnsignedInt TheCatchupBesideCardTicks = 0;

void GameEngine_noteFrameTime( Real ms, UnsignedInt logicFrame );

#ifdef DEBUG_LOGGING
/* 2026-12-03: where a stalled picture's time went.  A 13-seat match on Rebirth Valley, and its replay,
	 stop for 100 to 330 ms about every two seconds with the logic idle: no SLOW LOGIC FRAME, the profile puts
	 the time inside the draw but outside the scene and the interface, and the sampler finds nothing there.  The
	 main thread drops a mark at each step of a pass (GameEngine_markPass: here, in GameClient.cpp, W3DDisplay.cpp
	 and Win32GameEngine.cpp) with its own CPU cycles beside the clock.  A picture over SLOW_PICTURE_MS lists every
	 step of a millisecond or more: its wall time and the main thread's cycles in it, and the whole process's
	 cycles over the picture.  A step whose clock ran on while the thread spent no cycles was waiting, or was not
	 let run.  Logging only, and the marks are dropped on the main thread alone. */
enum { PASS_MARKS_MOST = 160 };
static Int64 thePassMarkTicks[ PASS_MARKS_MOST ];
static unsigned long long thePassMarkCycles[ PASS_MARKS_MOST ];
static const char *thePassMarkNames[ PASS_MARKS_MOST ];
static Int thePassMarks = 0;
static Int thePassMarksLost = 0;
static unsigned long long thePassStartCycles = 0;
static unsigned long long thePassStartProcessCycles = 0;

static unsigned long long mainThreadCycles( void )
{
#if defined(_WIN32)
	ULONG64 cycles = 0;
	QueryThreadCycleTime( GetCurrentThread(), &cycles );
	return (unsigned long long)cycles;
#else
	return 0;
#endif
}

static unsigned long long processCycles( void )
{
#if defined(_WIN32)
	ULONG64 cycles = 0;
	QueryProcessCycleTime( GetCurrentProcess(), &cycles );
	return (unsigned long long)cycles;
#else
	return 0;
#endif
}

extern void (*WW3D_PictureMarkHook)( const char *what );		// ww3d.cpp: WW3D's begin marks its steps through it
extern bool WW3D_PictureMarksAll;		// (G450) ww3d.cpp: the scene's own steps and the card's passes too

void GameEngine_markPass( const char *what )
{
	if( LogicThread::t_isLogicThread )
		return;
	if( WW3D_PictureMarkHook == NULL )
		WW3D_PictureMarkHook = GameEngine_markPass;
	if( thePassMarks >= PASS_MARKS_MOST )
	{
		++thePassMarksLost;
		return;
	}
	thePassMarkTicks[ thePassMarks ] = Clock_Ticks();
	thePassMarkCycles[ thePassMarks ] = mainThreadCycles();
	thePassMarkNames[ thePassMarks ] = what;
	++thePassMarks;
}

/* (G450) A test run's, ZH_REPLAY_AUTOTEST "900047:F": six pictures from the game's frame F on, each with every step of the main thread's and
	 every task of the picture's hands, by when it began and ended.  Which of them the picture waits for is seen from that and nothing else. */
static void tracePicture( UnsignedInt logicFrame, Int64 pictureEnd )
{
	static Int s_from = -1, s_left = 6, s_number = 0;
	static Int64 s_began = 0;
	if( s_from < 0 )
	{
		extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
		std::vector<UnsignedInt> values;
		s_from = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900047, &values ) && !values.empty() ? (Int)values.back() : 0;
	}
	if( s_from == 0 || s_left == 0 || (Int)logicFrame < s_from || TheGameLogic == NULL || !TheGameLogic->isInGame() )
		return;
	if( !WW3D_PictureMarksAll )
	{
		WW3D_PictureMarksAll = true;
		SideJobs::setTraced( TRUE );
		s_began = Clock_Ticks();
		return;
	}
	static SideJobs::Traced s_tasks[ 128 ];
	const Int tasks = SideJobs::takeTraced( s_tasks, 128 );
	const double start = (double)engineElapsedMS( s_began, thePassStart );
	++s_number;
	DEBUG_LOG(( "PICTURE TRACE %d: frame %u, %.3f ms\n", s_number, logicFrame, engineElapsedMS( thePassStart, pictureEnd ) ));
	Int64 from = thePassStart;
	for( Int i = 0; i <= thePassMarks; ++i )
	{
		const Int64 to = i < thePassMarks ? thePassMarkTicks[ i ] : pictureEnd;
		DEBUG_LOG(( "PICTURE TRACE %d main %.3f %.3f %s\n", s_number, engineElapsedMS( thePassStart, from ), engineElapsedMS( thePassStart, to ), i < thePassMarks ? thePassMarkNames[ i ] : "end" ));
		from = to;
	}
	for( Int i = 0; i < tasks; ++i )
		DEBUG_LOG(( "PICTURE TRACE %d %s %.3f %.3f %s\n", s_number, s_tasks[ i ].hand < 0 ? "waits" : s_tasks[ i ].hand == 0 ? "second" : "third",
			s_tasks[ i ].began * 1000.0 - start, s_tasks[ i ].ended * 1000.0 - start, s_tasks[ i ].name ));
	if( --s_left == 0 )
	{
		WW3D_PictureMarksAll = false;
		SideJobs::setTraced( FALSE );
	}
}

/* (2026-12-14, G55b) The ordinary picture, step by step.  A late 48-player match draws about 26
	 pictures a second, 38 ms each, while the game step beside the render takes about 25: the other 13 ms are
	 steps outside the tick's window, none of them over SLOW_PICTURE_MS, so none of them ever named.  Every
	 ten seconds of a match the steps of every picture are averaged, a "PICTURE STEPS" line with each step of
	 0.2 ms or more a picture: its wall time and the main thread's cycles in it (a step with no cycles was
	 waiting - for the tick, the card).  Logging only, on the main thread. */
static void notePictureSteps( Real ms, UnsignedInt logicFrame, Int64 pictureEnd, unsigned long long endCycles )
{
	struct StepSum
	{
		const char *from;
		const char *to;
		double ms;
		double mcycles;
		double tickMS;			///< (G258) of it, in the pictures that came with a step of the game
		double longMS;			///< (G261) of it, in the long pictures
		double stepMS;			///< (G323) of it, in the pictures with a step of the client's
	};
	extern volatile Int TheClientStepped;		// GameClient.cpp
	static Int s_stepPictures = 0;
	static double s_stepPictureMS = 0.0;
	const Bool clientStep = TheClientStepped != 0;
	enum { STEP_SUMS_MOST = 128 };
	// (G258) The pictures since whose last one the game had made a step, beside the others: what makes every third picture longer
	// than its neighbours, which is seen as unevenness.
	static UnsignedInt s_lastLogicFrame = 0;
	static Int s_tickPictures = 0;
	static double s_tickPictureMS = 0.0;
	// (G261) and the long ones, a third over the average of the ten seconds before, beside the rest
	static double s_longOver = 13.0;
	static Int s_longPictures = 0;
	static double s_longPictureMS = 0.0;
	static Int s_longWithTick = 0;
	static StepSum s_steps[ STEP_SUMS_MOST ];
	static Int s_stepsUsed = 0;
	static Int s_pictures = 0;
	static double s_pictureMS = 0.0;
	static Int64 s_windowStart = 0;
	if( thePassStartCycles == 0 || TheGameLogic == NULL || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return;

	++s_pictures;
	s_pictureMS += ms;
	const Bool withTick = TheGameLogic->getFrame() != s_lastLogicFrame;
	s_lastLogicFrame = TheGameLogic->getFrame();
	if( withTick )
	{
		++s_tickPictures;
		s_tickPictureMS += ms;
	}
	if( clientStep )
	{
		++s_stepPictures;
		s_stepPictureMS += ms;
	}
	const Bool longOne = ms > s_longOver;
	static double s_forked[ 2 ] = { 0.0, 0.0 }, s_waited[ 2 ] = { 0.0, 0.0 };		// (G322) of the others, of the long ones
	static Bool s_waitsAsked = FALSE;
	if( !s_waitsAsked )
	{
		extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
		std::vector<UnsignedInt> values;
		s_waitsAsked = TRUE;
		if( getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900017, &values ) && !values.empty() && values.back() != 0 )
			JobSystem::setForkWaitsWanted( TRUE );
	}
	double forked = 0.0, waited = 0.0;
	const Bool waitsCounted = JobSystem::takeForkWaits( forked, waited );
	s_forked[ longOne ? 1 : 0 ] += forked;
	s_waited[ longOne ? 1 : 0 ] += waited;
	if( longOne )
	{
		++s_longPictures;
		s_longPictureMS += ms;
		if( withTick )
			++s_longWithTick;
	}
	Int64 fromTicks = thePassStart;
	unsigned long long fromCycles = thePassStartCycles;
	const char *fromName = "start";
	for( Int i = 0; i <= thePassMarks; ++i )
	{
		const Int64 toTicks = i < thePassMarks ? thePassMarkTicks[ i ] : pictureEnd;
		const unsigned long long toCycles = i < thePassMarks ? thePassMarkCycles[ i ] : endCycles;
		const char *toName = i < thePassMarks ? thePassMarkNames[ i ] : "end";
		const double stepMS = toTicks >= fromTicks ? (double)engineElapsedMS( fromTicks, toTicks ) : 0.0;
		const double stepMc = toCycles >= fromCycles ? ( toCycles - fromCycles ) / 1.0e6 : 0.0;
		Int at = 0;
		while( at < s_stepsUsed && !( s_steps[ at ].from == fromName && s_steps[ at ].to == toName ) )
			++at;
		if( at == s_stepsUsed && s_stepsUsed < STEP_SUMS_MOST )
		{
			s_steps[ at ].from = fromName;
			s_steps[ at ].to = toName;
			s_steps[ at ].ms = 0.0;
			s_steps[ at ].mcycles = 0.0;
			s_steps[ at ].tickMS = 0.0;
			s_steps[ at ].longMS = 0.0;
			s_steps[ at ].stepMS = 0.0;
			++s_stepsUsed;
		}
		if( at < s_stepsUsed )
		{
			s_steps[ at ].ms += stepMS;
			s_steps[ at ].mcycles += stepMc;
			if( withTick )
				s_steps[ at ].tickMS += stepMS;
			if( longOne )
				s_steps[ at ].longMS += stepMS;
			if( clientStep )
				s_steps[ at ].stepMS += stepMS;
		}
		fromTicks = toTicks;
		fromCycles = toCycles;
		fromName = toName;
	}

	if( s_windowStart == 0 )
	{
		s_windowStart = pictureEnd;
		return;
	}
	if( engineElapsedMS( s_windowStart, pictureEnd ) < 10000.0f )
		return;

	// the steps by their time, the biggest first
	Int order[ STEP_SUMS_MOST ];
	for( Int i = 0; i < s_stepsUsed; ++i )
		order[ i ] = i;
	for( Int i = 1; i < s_stepsUsed; ++i )
	{
		const Int key = order[ i ];
		Int j = i - 1;
		while( j >= 0 && s_steps[ order[ j ] ].ms < s_steps[ key ].ms )
		{
			order[ j + 1 ] = order[ j ];
			--j;
		}
		order[ j + 1 ] = key;
	}
	char line[ 2048 ];
	Int used = snprintf( line, sizeof( line ), "PICTURE STEPS frame %u: %d pictures, %.1f ms each on average |",
		logicFrame, s_pictures, s_pictures > 0 ? s_pictureMS / s_pictures : 0.0 );
	for( Int k = 0; k < s_stepsUsed && used > 0 && used < (Int)sizeof( line ); ++k )
	{
		const StepSum &step = s_steps[ order[ k ] ];
		const double avgMS = step.ms / s_pictures;
		if( avgMS < 0.03 )
			break;
		used += snprintf( line + used, sizeof( line ) - used, " %s>%s %.2f (%.1f Mc)", step.from, step.to, avgMS, step.mcycles / s_pictures );
	}
	DEBUG_LOG(( "%s\n", line ));
	{	// (G280) and what was made beside them
		char tasks[ 640 ];
		SideJobs::describeTasks( tasks, sizeof( tasks ) );
		if( tasks[ 0 ] != 0 )
			DEBUG_LOG(( "BESIDE THE PICTURES frame %u: %s\n", logicFrame, tasks ));
		extern void LogicThread_takeProcessorCounts( char *logic, Int logicSize, char *main, Int mainSize );
		char logic[ 512 ], mainThread[ 512 ];		// (G287)
		LogicThread_takeProcessorCounts( logic, sizeof( logic ), mainThread, sizeof( mainThread ) );
		DEBUG_LOG(( "PROCESSORS frame %u: the main thread at its pictures' starts on%s | the logic thread at its steps' starts and ends on%s\n", logicFrame, mainThread, logic ));
	}
	// (G258) the steps by what a picture with a step of the game spends on them more than one without; (G261) and what a long
	// picture spends more than the others
	for( Int kind = 0; kind < 3; ++kind )
	{
		const Int these = kind == 0 ? s_tickPictures : kind == 1 ? s_longPictures : s_stepPictures;
		const double theseMS = kind == 0 ? s_tickPictureMS : kind == 1 ? s_longPictureMS : s_stepPictureMS;
		const Int others = s_pictures - these;
		if( these <= 0 || others <= 0 )
			continue;
		double more[ STEP_SUMS_MOST ];
		for( Int i = 0; i < s_stepsUsed; ++i )
		{
			const double of = kind == 0 ? s_steps[ i ].tickMS : kind == 1 ? s_steps[ i ].longMS : s_steps[ i ].stepMS;
			more[ i ] = of / these - ( s_steps[ i ].ms - of ) / others;
		}
		if( kind == 0 )
			used = snprintf( line, sizeof( line ), "PICTURE STEPS frame %u: %d pictures with a step of the game %.1f ms each, %d without %.1f ms; what it adds |",
				logicFrame, these, theseMS / these, others, ( s_pictureMS - theseMS ) / others );
		else if( kind == 2 )
			used = snprintf( line, sizeof( line ), "PICTURE STEPS frame %u: %d pictures with a step of the client's %.1f ms each, %d without %.1f ms; what it adds |",
				logicFrame, these, theseMS / these, others, ( s_pictureMS - theseMS ) / others );
		else
			used = snprintf( line, sizeof( line ), "PICTURE STEPS frame %u: %d pictures over %.1f ms, %.1f ms each, %d of them with a step of the game, the others %.1f ms; what they have more |",
				logicFrame, these, s_longOver, theseMS / these, s_longWithTick, ( s_pictureMS - theseMS ) / others );
		for( Int n = 0; n < s_stepsUsed && used > 0 && used < (Int)sizeof( line ); ++n )
		{
			Int best = -1;
			for( Int i = 0; i < s_stepsUsed; ++i )
				if( more[ i ] >= 0.1 && ( best < 0 || more[ i ] > more[ best ] ) )
					best = i;
			if( best < 0 )
				break;
			used += snprintf( line + used, sizeof( line ) - used, " %s>%s %.2f", s_steps[ best ].from, s_steps[ best ].to, more[ best ] );
			more[ best ] = 0.0;
		}
		DEBUG_LOG(( "%s\n", line ));
	}
	if( waitsCounted && s_longPictures > 0 && s_pictures > s_longPictures )
	{
		const double others = s_pictures - s_longPictures;
		DEBUG_LOG(( "LATE CHUNKS frame %u: a long picture %.2f ms inside the forks, %.2f of it waiting; the others %.2f, %.2f\n", logicFrame,
			s_forked[ 1 ] * 1000.0 / s_longPictures, s_waited[ 1 ] * 1000.0 / s_longPictures, s_forked[ 0 ] * 1000.0 / others, s_waited[ 0 ] * 1000.0 / others ));
		JobSystem::reportForkWaits( s_pictures );
	}
	s_forked[ 0 ] = s_forked[ 1 ] = s_waited[ 0 ] = s_waited[ 1 ] = 0.0;
	s_longOver = 1.33 * s_pictureMS / s_pictures;
	s_longPictures = 0;
	s_longPictureMS = 0.0;
	s_longWithTick = 0;
	s_stepsUsed = 0;
	s_pictures = 0;
	s_pictureMS = 0.0;
	s_tickPictures = 0;
	s_tickPictureMS = 0.0;
	s_stepPictures = 0;
	s_stepPictureMS = 0.0;
	s_windowStart = pictureEnd;
}

/// the picture ending now, if it was slow, then the marks of the next picture start
static void reportPassMarks( Real ms, UnsignedInt logicFrame )
{
	// (G345) A test run tells of every picture that comes three pictures late, not only of the stops: those are the hitches an eye sees.
	static const Real SLOW_PICTURE_MS = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL ? 13.0f : 50.0f;
	const Real STEP_WORTH_NAMING_MS = SLOW_PICTURE_MS < 50.0f ? 0.4f : 1.0f;
	const Int SLOW_PICTURE_LINES_A_SECOND = 4;
	static UnsignedInt s_windowFrame = 0;
	static Int s_linesInWindow = 0;
	static Int s_linesSkipped = 0;
	const Int64 pictureEnd = Clock_Ticks();
	const unsigned long long endCycles = mainThreadCycles();
	/* (G196) Windows adds the process's cycles up over all its threads when asked, a fifth of a millisecond on every picture.  Asked
		 at the end of a slow picture only, so the line of a slow one right after another has them, and the first of a row says 0. */
	const unsigned long long endProcessCycles = ms > SLOW_PICTURE_MS ? processCycles() : 0;
	if( ms > SLOW_PICTURE_MS && thePassStartCycles != 0 && TheGameLogic && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
	{
		if( logicFrame < s_windowFrame || logicFrame >= s_windowFrame + LOGICFRAMES_PER_SECOND )
		{
			s_windowFrame = logicFrame;
			s_linesInWindow = 0;
		}
		if( s_linesInWindow < SLOW_PICTURE_LINES_A_SECOND )
		{
			++s_linesInWindow;
			char line[ 2048 ];
			Int used = snprintf( line, sizeof( line ), "SLOW PICTURE frame %u: %.1f ms, the main thread %.1f Mcycles, the process %.0f Mcycles%s |",
				logicFrame, ms, ( endCycles - thePassStartCycles ) / 1.0e6,
				thePassStartProcessCycles != 0 ? ( endProcessCycles - thePassStartProcessCycles ) / 1.0e6 : 0.0,
				s_linesSkipped > 0 ? " (some before it not logged)" : "" );
			s_linesSkipped = 0;
			Int64 fromTicks = thePassStart;
			unsigned long long fromCycles = thePassStartCycles;
			const char *fromName = "start";
			for( Int i = 0; i <= thePassMarks && used > 0 && used < (Int)sizeof( line ); ++i )
			{
				const Int64 toTicks = i < thePassMarks ? thePassMarkTicks[ i ] : pictureEnd;
				const unsigned long long toCycles = i < thePassMarks ? thePassMarkCycles[ i ] : endCycles;
				const char *toName = i < thePassMarks ? thePassMarkNames[ i ] : "end";
				const Real stepMS = toTicks >= fromTicks ? engineElapsedMS( fromTicks, toTicks ) : 0.0f;
				if( stepMS >= STEP_WORTH_NAMING_MS )
					used += snprintf( line + used, sizeof( line ) - used, " %s>%s %.1f (%.1f Mc)", fromName, toName, stepMS,
						toCycles >= fromCycles ? ( toCycles - fromCycles ) / 1.0e6 : 0.0 );
				fromTicks = toTicks;
				fromCycles = toCycles;
				fromName = toName;
			}
			if( thePassMarksLost > 0 && used > 0 && used < (Int)sizeof( line ) )
				snprintf( line + used, sizeof( line ) - used, " (%d marks past the %d kept)", thePassMarksLost, (Int)PASS_MARKS_MOST );
			DEBUG_LOG(( "%s\n", line ));
#if defined(_WIN32) && defined(_M_X64)
			extern void GameEngine_tellLateStacks( Int64 since, UnsignedInt logicFrame );
			GameEngine_tellLateStacks( thePassStart, logicFrame );
#endif
		}
		else
			++s_linesSkipped;
	}
	notePictureSteps( ms, logicFrame, pictureEnd, endCycles );
	tracePicture( logicFrame, pictureEnd );		// (G450)
	thePassMarks = 0;
	thePassMarksLost = 0;
	thePassStartCycles = endCycles;
	thePassStartProcessCycles = endProcessCycles;
}

#endif
/// (2026-12-03) the logic frame of the last picture, for the sampler's gaps
static volatile UnsignedInt theSamplerFrameHint = 0;

void GameEngine_noteExtraPicture( void )
{
	Int64 now;
	now = Clock_Ticks();
	// the pass's first picture is the one its tick ran beside; a later one ran beside the rest of it
	thePassLogicMS = 0.0f;
	thePassLogicTicks = thePassPictures == 0 ? 1 : 0;
	GameEngine_noteFrameTime( engineElapsedMS( thePassStart, now ), TheGameClient->getFrame() );
	++thePassPictures;
	thePassStart = now;
	(void)Direct3D11_Take_Gpu_Wait_Ms();		// (G89a) the waits counted from the pass's start
	TheOverlapWindowMS = 0.0f;
}

void GameEngine_noteFrameTime( Real ms, UnsignedInt logicFrame )
{
#ifdef DEBUG_LOGGING
	reportPassMarks( ms, logicFrame );
#endif
	theSamplerFrameHint = logicFrame;
	/* The histogram deliberately ignores the opening second of a match, and the opening second of a
		 match is exactly where a player feels the game stutter.  So every long pass gets a line of its
		 own from the first frame onwards, whether or not the histogram has started.  Read it beside
		 SLOW LOGIC FRAME: a long pass with no logic line under it was spent on the client side. */
	const Real SLOW_PASS_MS = 25.0f;
	if( ms > SLOW_PASS_MS && TheGameLogic && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
	{
		/* A crowd over the bar every pass used to write and fflush a line 30 times
			 a second. Once a second is enough to see the pass is still slow. */
		static UnsignedInt s_lastSlowPassLogFrame = 0;
		static Int s_slowPassSkipped = 0;
		if( logicFrame < s_lastSlowPassLogFrame )
		{
			s_lastSlowPassLogFrame = 0;
			s_slowPassSkipped = 0;
		}
		if( logicFrame >= s_lastSlowPassLogFrame + LOGICFRAMES_PER_SECOND )
		{
			if( s_slowPassSkipped )
				DEBUG_LOG(("SLOW PASS frame %d: %.1f ms (%d more since last)\n", logicFrame, ms, s_slowPassSkipped));
			else
				DEBUG_LOG(("SLOW PASS frame %d: %.1f ms\n", logicFrame, ms));
			s_lastSlowPassLogFrame = logicFrame;
			s_slowPassSkipped = 0;
		}
		else
			++s_slowPassSkipped;
	}

	if( !theFrameTimesStarted )
		return;
	theFrameTimes.note( ms, logicFrame );
#ifdef DEBUG_LOGGING
	// the sun's depth pass of this picture alone: an extra picture noted its share of the pass already
	theShadowPassTimes.note( TheShadowMapMS - theShadowNotedMS, logicFrame );
	theShadowCasterSum += TheShadowMapCasters - theShadowNotedCasters;
	theShadowDrawSum += TheShadowMapDraws - theShadowNotedDraws;
	theShadowNotedMS = TheShadowMapMS;
	theShadowNotedCasters = TheShadowMapCasters;
	theShadowNotedDraws = TheShadowMapDraws;
#endif

	const Real render = TheOverlapWindowMS;
	const Real sync = ms - thePassLogicMS - render;
	if( thePassLogicTicks > 0 )
	{
		theTickPass.note( ms, logicFrame );
		theTickSync.note( sync, logicFrame );
		theTickRender.note( render, logicFrame );
		theTickLogic.note( thePassLogicMS, logicFrame );
		theOverlapped.note( sync + ( render > thePassLogicMS ? render : thePassLogicMS ), logicFrame );
	}
	else
	{
		theRenderPass.note( ms, logicFrame );
		theRenderSync.note( sync, logicFrame );
		theRenderRender.note( render, logicFrame );
		theOverlapped.note( ms, logicFrame );
	}
}

/* The world's object count once a logic tick, debris and dying objects included, so a data change
	 that adds objects (more wreckage, more projectiles) is argued with a number.  Read-only, and only
	 in an unattended run that started counting. */
static UnsignedInt theObjectPeak = 0;
static UnsignedInt theObjectPeakFrame = 0;
static double theObjectSum = 0.0;
static Int theObjectTicks = 0;

void GameEngine_noteLogicTime( Real ms, UnsignedInt logicFrame )
{
	if( !theFrameTimesStarted )
		return;
	theLogicTimes.note( ms, logicFrame );

	// (G101) counted every 8th tick: getObjectCount walks every object, 0.3 ms a tick late in a big match,
	// and this is on the main thread between two ticks, so the measuring cost a measured run's pictures
	// what a played game never pays.  The mean is the same; the peak is a sample's.
	static UnsignedInt lastCount = 0;
	if( ( theObjectTicks & 7 ) == 0 )
	{
		lastCount = TheGameLogic ? TheGameLogic->getObjectCount() : 0;
		if( lastCount > theObjectPeak )
		{
			theObjectPeak = lastCount;
			theObjectPeakFrame = logicFrame;
		}
	}
	theObjectSum += lastCount;
	++theObjectTicks;
}

/** Start counting.  Called when an unattended run actually begins, so the map load, the first
	 asset pass and the settling second are not counted as stutters - they are, but they are not the
	 kind anybody can do anything about, and leaving them in buries the ones that matter. */
static void startFrameTimeStats( void )
{
	theFrameTimes.reset();
	theLogicTimes.reset();
	theTickPass.reset(); theTickSync.reset(); theTickRender.reset(); theTickLogic.reset();
	theRenderPass.reset(); theRenderSync.reset(); theRenderRender.reset(); theOverlapped.reset();
	theObjectPeak = 0;
	theObjectPeakFrame = 0;
	theObjectSum = 0.0;
	theObjectTicks = 0;
	theFrameTimesStarted = TRUE;
#ifdef DEBUG_LOGGING
	memset( &theParticleCost, 0, sizeof(theParticleCost) );
	theShadowPassTimes.reset();
	theShadowCasterSum = theShadowDrawSum = 0.0;
#endif
}

static void reportFrameTimeStats( void )
{
	if( theFrameTimes.count() <= 0 )
		return;

	const Real over16 = 100.0f * theFrameTimes.countOver( 16.7f ) / theFrameTimes.count();
	const Real over33 = 100.0f * theFrameTimes.countOver( 33.3f ) / theFrameTimes.count();
	// over 25 ms is a picture that missed a refresh on a vsynced 60 Hz screen, where every frame is a
	// multiple of 16.7 and the 16.7 count catches the on-time ones that ran a fraction long
	DEBUG_LOG(("HEADLESS FRAMETIME: %d frames | mean %.2f p50 %.2f p95 %.2f p99 %.2f p99.9 %.2f worst %.2f ms (frame %d) | over 16.7ms %d (%.2f%%) | over 33.3ms %d (%.2f%%) | over 25.0ms %d\n",
						 theFrameTimes.count(), theFrameTimes.meanMS(),
						 theFrameTimes.percentileMS( 0.50f ), theFrameTimes.percentileMS( 0.95f ),
						 theFrameTimes.percentileMS( 0.99f ), theFrameTimes.percentileMS( 0.999f ),
						 theFrameTimes.worstMS(), theFrameTimes.worstAtFrame(),
						 theFrameTimes.countOver( 16.7f ), over16,
						 theFrameTimes.countOver( 33.3f ), over33,
						 theFrameTimes.countOver( 25.0f )));
	// the same passes split for the logic thread plan: mean/p50/p99/p99.9 of each part
	#define PASS_SPLIT(h) (h).meanMS(), (h).percentileMS( 0.50f ), (h).percentileMS( 0.99f ), (h).percentileMS( 0.999f )
	DEBUG_LOG(("HEADLESS PASSES TICK: %d | pass %.2f/%.2f/%.2f/%.2f | sync %.2f/%.2f/%.2f/%.2f | render %.2f/%.2f/%.2f/%.2f | logic %.2f/%.2f/%.2f/%.2f ms mean/p50/p99/p99.9\n",
						 theTickPass.count(), PASS_SPLIT( theTickPass ), PASS_SPLIT( theTickSync ),
						 PASS_SPLIT( theTickRender ), PASS_SPLIT( theTickLogic )));
	DEBUG_LOG(("HEADLESS PASSES NOTICK: %d | pass %.2f/%.2f/%.2f/%.2f | sync %.2f/%.2f/%.2f/%.2f | render %.2f/%.2f/%.2f/%.2f ms mean/p50/p99/p99.9\n",
						 theRenderPass.count(), PASS_SPLIT( theRenderPass ), PASS_SPLIT( theRenderSync ),
						 PASS_SPLIT( theRenderRender )));
	DEBUG_LOG(("HEADLESS PASSES OVERLAPPED: %d | %.2f/%.2f/%.2f/%.2f ms mean/p50/p99/p99.9, every pass with the tick beside the render\n",
						 theOverlapped.count(), PASS_SPLIT( theOverlapped )));
	#undef PASS_SPLIT
	if (TheGlobalData)
	{
		const char *lodName = "off";
		if (TheGameLODManager && TheGlobalData->isDynamicLODEnabled())
		{
			const DynamicGameLODLevel lod = TheGameLODManager->getDynamicLODLevel();
			if (lod >= DYNAMIC_GAME_LOD_LOW && lod < DYNAMIC_GAME_LOD_COUNT)
				lodName = TheGameLODManager->getDynamicGameLODLevelName(lod);
		}
		DEBUG_LOG(("QUALITY: filter %d aniso %d particles %d (in force %d) msaaLevel %d vsync %d shadows vol %d decal %d trees %d heat %d dynamicLOD %s\n",
							 TheGlobalData->m_textureFilterMode,
							 TheGlobalData->m_anisotropyLevel,
							 TheGlobalData->m_maxParticleCount,
							 TheGlobalData->getEffectiveParticleCap(),
							 TheGlobalData->m_msaaLevel,
							 (Int)TheGlobalData->m_vsync,
							 (Int)TheGlobalData->m_useShadowVolumes,
							 (Int)TheGlobalData->m_useShadowDecals,
							 (Int)TheGlobalData->m_useTrees,
							 (Int)TheGlobalData->m_useHeatEffects,
							 lodName));
	}

#ifdef DEBUG_LOGGING
	if( theShadowPassTimes.count() > 0 )
	{
		DEBUG_LOG(("HEADLESS SHADOWMAP: %d pictures | mean %.2f p50 %.2f p95 %.2f p99 %.2f worst %.2f ms (frame %d) | %.0f casters, %.0f draws a picture\n",
							 theShadowPassTimes.count(), theShadowPassTimes.meanMS(),
							 theShadowPassTimes.percentileMS( 0.50f ), theShadowPassTimes.percentileMS( 0.95f ),
							 theShadowPassTimes.percentileMS( 0.99f ), theShadowPassTimes.worstMS(),
							 theShadowPassTimes.worstAtFrame(),
							 theShadowCasterSum / theShadowPassTimes.count(),
							 theShadowDrawSum / theShadowPassTimes.count()));
	}
	if( theParticleCost.m_passes > 0 )
	{
		const double passes = (double)theParticleCost.m_passes;
		DEBUG_LOG(("HEADLESS PARTICLECOST: per drawn frame | update %.3f fill %.3f translucent flush %.3f ms | %.1f translucent draws | %.0f particles, %.0f on screen, peak %u | not drawn: %.0f polygons refused by the sorting pool, %.0f particles past the per-system limit\n",
							 theParticleCost.m_updateMS / passes, theParticleCost.m_fillMS / passes,
							 theParticleCost.m_flushMS / passes, theParticleCost.m_draws / passes,
							 theParticleCost.m_particles / passes, theParticleCost.m_onScreen / passes,
							 theParticleCost.m_peakParticles,
							 theParticleCost.m_refusedPolygons / passes, theParticleCost.m_pastGroupLimit / passes));
	}
#endif

	if( theLogicTimes.count() > 0 )
	{
		DEBUG_LOG(("HEADLESS LOGICTIME: %d ticks | mean %.2f p50 %.2f p95 %.2f p99 %.2f p99.9 %.2f worst %.2f ms (frame %d) | over 33.3ms %d\n",
							 theLogicTimes.count(), theLogicTimes.meanMS(),
							 theLogicTimes.percentileMS( 0.50f ), theLogicTimes.percentileMS( 0.95f ),
							 theLogicTimes.percentileMS( 0.99f ), theLogicTimes.percentileMS( 0.999f ),
							 theLogicTimes.worstMS(), theLogicTimes.worstAtFrame(),
							 theLogicTimes.countOver( 33.3f )));
	}

	if( theObjectTicks > 0 )
	{
		DEBUG_LOG(("HEADLESS OBJECTS: peak %u (frame %u) | mean %.0f over %d ticks\n",
							 theObjectPeak, theObjectPeakFrame, theObjectSum / theObjectTicks, theObjectTicks));
	}
}

/* (Multi-Core 14) 2026-11-23: the replay's gameplay profile (InGameUI.cpp) counts and reports the same
	 frame times an unattended run does, from its own start to its own end. */
/* (Multi-Core 15b) Where the main thread's time goes, sampled.  Removing 5,400 of 18,000 draws with the
	 instanced draws saved only 0.3 ms of a 25 ms picture, so the draw count is not what the picture's time
	 is made of, and guessing again would waste another round.  So the profile can sample the main thread
	 (the replay profile's step "2:1", InGameUI.cpp): a helper thread, about every millisecond while the
	 profile counts, stops the main thread, reads its registers and walks its stack with the unwind tables
	 of the modules loaded at the start (read here, so the walk takes no lock the stopped thread could
	 hold, and allocates nothing until the thread runs again), then lets it go.  Each sample counts once
	 for every function of the exe on its stack (inclusive), for the exe function it was in or that had
	 called into another module (the first exe frame), and for the module it was in.  The report gives
	 the functions as offsets into the exe ("PROFILE SAMPLE ..."), which the linker's map names.  Only the
	 main thread is stopped, for a few microseconds a sample; nothing reaches the game's logic. */
Bool TheProfileSamplerWanted = FALSE;		///< InGameUI.cpp, the profile's step "2:1"
Bool TheProfileSamplerLogic = FALSE;		///< (2026-11-25) InGameUI.cpp, "2:2" or the autotest's "0:2": the logic thread as well

#if defined(_WIN32) && defined(_M_X64)
#include <tlhelp32.h>
#include <algorithm>
#include <map>
#include <vector>

struct ProfileSamplerModule
{
	ULONG64 Base;
	ULONG64 End;
	const RUNTIME_FUNCTION * Table;
	DWORD Count;
	char Name[ 40 ];
};
static const int PROFILE_SAMPLER_MOST_MODULES = 256;
static const int PROFILE_SAMPLER_MOST_FRAMES = 48;
static ProfileSamplerModule theSamplerModules[ PROFILE_SAMPLER_MOST_MODULES ];
static int theSamplerModuleCount = 0;
static int theSamplerExe = -1;
static HANDLE theSamplerThread = NULL;
static volatile LONG theSamplerStop = 0;
static UnsignedInt theSamplerStartMs = 0, theSamplerEndMs = 0;
/* 2026-12-03: the sampler runs at the highest priority a thread can have, so a gap between its samples far
	 over its millisecond's sleep is a time it was not let run.  The longest go to the report. */
enum { SAMPLER_GAPS_MOST = 48 };
static const Real SAMPLER_GAP_WORTH_NOTING_MS = 20.0f;
static Real theSamplerGapMs[ SAMPLER_GAPS_MOST ];
static UnsignedInt theSamplerGapFrame[ SAMPLER_GAPS_MOST ];
static Int theSamplerGaps = 0;
static Int theSamplerGapsOver = 0;
static Real theSamplerGapLongest = 0.0f;

/* (2026-11-25) a thread the sampler stops: the main thread, and when the test asks ("0:2" after the
	 autotest's own steps, InGameUI.cpp) the logic thread too, each with its own counts and its own report
	 lines (PROFILE SAMPLE ... for the main thread as before, PROFILE LSAMPLE ... for the logic thread). */
struct ProfileSamplerSet
{
	HANDLE Target;
	ULONG_PTR StackLow, StackHigh;
	UnsignedInt Samples, Empty;
	std::map< DWORD, UnsignedInt > Inclusive;		// exe function begin -> samples with it on the stack
	std::map< DWORD, UnsignedInt > FirstExe;		// ...the first exe function from the leaf up
	std::map< DWORD, UnsignedInt > LeafExe;			// ...the leaf, when the leaf is in the exe
	std::map< DWORD, UnsignedInt > LeafAt;			// (G128) ...and the very instruction it stood at
	std::map< unsigned long long, UnsignedInt > Edges;	// (Multi-Core 28) caller << 32 | callee -> samples with that call on the stack
	UnsignedInt LeafModule[ PROFILE_SAMPLER_MOST_MODULES + 1 ];	// the last: no known module
};
static ProfileSamplerSet theSamplerMain = { NULL };
static ProfileSamplerSet theSamplerLogic = { NULL };
extern Bool LogicThread_samplerTarget( unsigned long *threadId, unsigned long long *stackLow, unsigned long long *stackHigh );

static int samplerModuleOf( ULONG64 address )
{
	for( int index = 0; index < theSamplerModuleCount; ++index )
		if( address >= theSamplerModules[ index ].Base && address < theSamplerModules[ index ].End )
			return index;
	return -1;
}

// The module's own table, searched here: RtlLookupFunctionEntry would take the loader's lock.
static const RUNTIME_FUNCTION *samplerFunctionOf( const ProfileSamplerModule &module, ULONG64 address )
{
	if( module.Table == NULL || module.Count == 0 )
		return NULL;
	const DWORD rva = (DWORD)( address - module.Base );
	DWORD low = 0, high = module.Count;
	while( low < high )
	{
		const DWORD middle = ( low + high ) / 2;
		const RUNTIME_FUNCTION &entry = module.Table[ middle ];
		if( rva < entry.BeginAddress )
			high = middle;
		else if( rva >= entry.EndAddress )
			low = middle + 1;
		else
		{
			const RUNTIME_FUNCTION *found = &entry;
			if( found->UnwindData & 1 )		// RUNTIME_FUNCTION_INDIRECTION
				found = (const RUNTIME_FUNCTION *)( module.Base + found->UnwindData - 1 );
			return found;
		}
	}
	return NULL;
}

// The function a piece belongs to: a chained piece's unwind information ends with its parent's entry.
static DWORD samplerFunctionBegin( const ProfileSamplerModule &module, const RUNTIME_FUNCTION *function )
{
	for( int guard = 0; guard < 8; ++guard )
	{
		const BYTE *info = (const BYTE *)( module.Base + function->UnwindData );
		if( ( ( info[ 0 ] >> 3 ) & UNW_FLAG_CHAININFO ) == 0 )
			break;
		const BYTE codes = info[ 2 ];
		function = (const RUNTIME_FUNCTION *)( info + 4 + ( ( codes + 1 ) & ~1 ) * 2 );
	}
	return function->BeginAddress;
}

// The stopped thread's stack, a return address a frame.  No C++ object here: the walk reads a stack
// that may be anything, so a bad read ends the walk instead of the game.
static int samplerWalk( CONTEXT *context, ULONG64 *frames, int most, ULONG_PTR stackLow, ULONG_PTR stackHigh )
{
	int count = 0;
	__try
	{
		while( count < most )
		{
			const ULONG64 rip = context->Rip;
			if( rip == 0 )
				break;
			frames[ count++ ] = rip;
			const int module = samplerModuleOf( rip );
			if( module < 0 )
				break;
			const RUNTIME_FUNCTION *function = samplerFunctionOf( theSamplerModules[ module ], rip );
			if( function != NULL )
			{
				PVOID handlerData = NULL;
				ULONG64 establisher = 0;
				RtlVirtualUnwind( UNW_FLAG_NHANDLER, theSamplerModules[ module ].Base, rip, (PRUNTIME_FUNCTION)function,
					context, &handlerData, &establisher, NULL );
			}
			else
			{
				// a leaf function: its caller's return address is at the top of the stack
				if( context->Rsp < stackLow || context->Rsp + 8 > stackHigh )
					break;
				context->Rip = *(const ULONG64 *)context->Rsp;
				context->Rsp += 8;
			}
			if( context->Rsp < stackLow || context->Rsp >= stackHigh )
				break;
		}
	}
	__except( EXCEPTION_EXECUTE_HANDLER )
	{
	}
	return count;
}

static void samplerCount( ProfileSamplerSet &set, const ULONG64 *frames, int count )
{
	++set.Samples;
	if( count == 0 )
	{
		++set.Empty;
		return;
	}
	const int leafModule = samplerModuleOf( frames[ 0 ] );
	++set.LeafModule[ leafModule < 0 ? PROFILE_SAMPLER_MOST_MODULES : leafModule ];
	if( theSamplerExe < 0 )
		return;
	const ProfileSamplerModule &exe = theSamplerModules[ theSamplerExe ];
	DWORD seen[ PROFILE_SAMPLER_MOST_FRAMES ];
	int seenCount = 0;
	// (Multi-Core 28) the calls on the stack, an exe function and the exe function it called, once a sample: the
	// inclusive counts say how much is under a function, these say under which of its callers
	unsigned long long seenEdges[ PROFILE_SAMPLER_MOST_FRAMES ];
	int seenEdgeCount = 0;
	DWORD callee = 0;
	Bool haveCallee = FALSE;
	Bool firstExe = TRUE;
	for( int frame = 0; frame < count; ++frame )
	{
		if( frames[ frame ] < exe.Base || frames[ frame ] >= exe.End )
			continue;
		// a return address is past its call: one byte back is inside the calling function
		const ULONG64 address = ( frame == 0 ) ? frames[ frame ] : frames[ frame ] - 1;
		const RUNTIME_FUNCTION *function = samplerFunctionOf( exe, address );
		const DWORD begin = ( function != NULL ) ? samplerFunctionBegin( exe, function ) : (DWORD)( address - exe.Base );
		if( haveCallee && callee != begin )
		{
			const unsigned long long edge = ( (unsigned long long)begin << 32 ) | callee;
			Bool edgeAlready = FALSE;
			for( int index = 0; index < seenEdgeCount && !edgeAlready; ++index )
				edgeAlready = seenEdges[ index ] == edge;
			if( !edgeAlready )
			{
				seenEdges[ seenEdgeCount++ ] = edge;
				++set.Edges[ edge ];
			}
		}
		callee = begin;
		haveCallee = TRUE;
		if( frame == 0 )
		{
			++set.LeafExe[ begin ];
			++set.LeafAt[ (DWORD)( address - exe.Base ) ];
		}
		if( firstExe )
		{
			++set.FirstExe[ begin ];
			firstExe = FALSE;
		}
		Bool already = FALSE;
		for( int index = 0; index < seenCount && !already; ++index )
			already = seen[ index ] == begin;
		if( !already )
		{
			seen[ seenCount++ ] = begin;
			++set.Inclusive[ begin ];
		}
	}
}

/* (G374) What the main thread was at in a late picture, one stack after the other: under "900019:3" the sampler keeps each of them, and
	 the picture's line is followed by those that were taken in it (LATE STACK, the exe's functions from the inside out, named by the map). */
enum { LATE_STACKS = 512, LATE_STACK_DEPTH = 12 };
struct LateStack
{
	Int64 at;
	int leafModule;
	int depth;
	DWORD functions[ LATE_STACK_DEPTH ];
};
static LateStack theLateStacks[ LATE_STACKS ];
static volatile LONG theLateStackCount = 0;

static void keepLateStack( const ULONG64 *frames, int count )
{
	if( count == 0 || theSamplerExe < 0 )
		return;
	const ProfileSamplerModule &exe = theSamplerModules[ theSamplerExe ];
	LateStack &stack = theLateStacks[ theLateStackCount % LATE_STACKS ];
	stack.at = Clock_Ticks();
	stack.leafModule = samplerModuleOf( frames[ 0 ] );
	stack.depth = 0;
	for( int frame = 0; frame < count && stack.depth < LATE_STACK_DEPTH; ++frame )
	{
		if( frames[ frame ] < exe.Base || frames[ frame ] >= exe.End )
			continue;
		const ULONG64 address = ( frame == 0 ) ? frames[ frame ] : frames[ frame ] - 1;
		const RUNTIME_FUNCTION *function = samplerFunctionOf( exe, address );
		stack.functions[ stack.depth++ ] = ( function != NULL ) ? samplerFunctionBegin( exe, function ) : (DWORD)( address - exe.Base );
	}
	InterlockedIncrement( &theLateStackCount );
}

extern volatile Int64 TheLogicStepBegan;	// GameLogic.cpp: when the game's step that is running began, 0 between two
static Int theSamplerPictures = 0;				// (G323) "900019:1" only the pictures with a step of the client's, "900019:2" only the others; (G359) 3 only late ones; (G386) 4 the game's own steps

/// the stacks taken since a moment, the same ones together; (G386) under "900019:4" they are the logic thread's, told behind a slow step's line
void GameEngine_tellLateStacks( Int64 since, UnsignedInt logicFrame )
{
	const LONG count = theLateStackCount;
	Bool told[ LATE_STACKS ] = { FALSE };
	Int lines = 0;
	const Int most = theSamplerPictures == 4 ? 24 : 10;
	for( LONG i = count > LATE_STACKS ? count - LATE_STACKS : 0; i < count && lines < most; ++i )
	{
		const LateStack &stack = theLateStacks[ i % LATE_STACKS ];
		if( stack.at < since || told[ i % LATE_STACKS ] )
			continue;
		Int same = 0;
		for( LONG j = i; j < count; ++j )
		{
			const LateStack &other = theLateStacks[ j % LATE_STACKS ];
			if( !told[ j % LATE_STACKS ] && other.leafModule == stack.leafModule && other.depth == stack.depth
					&& memcmp( other.functions, stack.functions, stack.depth * sizeof( DWORD ) ) == 0 )
			{
				told[ j % LATE_STACKS ] = TRUE;
				++same;
			}
		}
		char line[ 512 ];
		Int used = snprintf( line, sizeof( line ), "%s STACK frame %u: %d times, in %s, from %.1f ms on:", theSamplerPictures == 4 ? "STEP" : "LATE", logicFrame, same,
			stack.leafModule >= 0 ? theSamplerModules[ stack.leafModule ].Name : "?", engineElapsedMS( since, stack.at ) );
		for( int k = 0; k < stack.depth && used > 0 && used < (Int)sizeof( line ); ++k )
			used += snprintf( line + used, sizeof( line ) - used, " %08x", stack.functions[ k ] );
		DEBUG_LOG(( "%s\n", line ));
		++lines;
	}
}

/// (G386) TRUE in a test run that wants the slow steps' stacks: GameLogic.cpp asks before it tells them
Bool GameEngine_wantsStepStacks( void )
{
	return theSamplerPictures == 4;
}

extern volatile Int TheClientStepped;		// GameClient.cpp

/// whether this moment is none of those the test asked for
static Bool samplerPasses( const ProfileSamplerSet &set )
{
	const Real LATE_MS = 9.0f;		// twice what a picture takes
	if( theSamplerPictures == 4 )		// (G386)
		return &set != &theSamplerLogic || TheLogicStepBegan == 0;
	if( theSamplerPictures == 3 )
		return engineElapsedMS( thePassStart, Clock_Ticks() ) < LATE_MS;
	return theSamplerPictures != 0 && ( theSamplerPictures == 1 ) != ( TheClientStepped != 0 );
}

static void samplerTake( ProfileSamplerSet &set, ULONG64 *frames )
{
	if( set.Target == NULL || samplerPasses( set ) || SuspendThread( set.Target ) == (DWORD)-1 )
		return;
	CONTEXT context;
	memset( &context, 0, sizeof( context ) );
	context.ContextFlags = CONTEXT_FULL;
	int count = 0;
	if( GetThreadContext( set.Target, &context ) )
		count = samplerWalk( &context, frames, PROFILE_SAMPLER_MOST_FRAMES, set.StackLow, set.StackHigh );
	ResumeThread( set.Target );
	// the thread runs again before anything here allocates
	samplerCount( set, frames, count );
	if( ( theSamplerPictures == 3 && &set == &theSamplerMain ) || ( theSamplerPictures == 4 && &set == &theSamplerLogic ) )
		keepLateStack( frames, count );
}

static DWORD WINAPI samplerMain( LPVOID )
{
	static ULONG64 frames[ PROFILE_SAMPLER_MOST_FRAMES ];
	Int64 last = 0;
	while( InterlockedCompareExchange( &theSamplerStop, 0, 0 ) == 0 )
	{
		Sleep( 1 );
		if( last != 0 )
		{
			const Int64 now = Clock_Ticks();
			const Real gap = engineElapsedMS( last, now );
			if( gap > SAMPLER_GAP_WORTH_NOTING_MS )
			{
				++theSamplerGapsOver;
				if( gap > theSamplerGapLongest )
					theSamplerGapLongest = gap;
				if( theSamplerGaps < SAMPLER_GAPS_MOST )
				{
					theSamplerGapMs[ theSamplerGaps ] = gap;
					theSamplerGapFrame[ theSamplerGaps ] = theSamplerFrameHint;
					++theSamplerGaps;
				}
			}
		}
		samplerTake( theSamplerMain, frames );
		samplerTake( theSamplerLogic, frames );
		last = Clock_Ticks();
	}
	return 0;
}

static void samplerResetSet( ProfileSamplerSet &set )
{
	set.Inclusive.clear();
	set.FirstExe.clear();
	set.LeafExe.clear();
	set.LeafAt.clear();
	set.Edges.clear();
	memset( set.LeafModule, 0, sizeof( set.LeafModule ) );
	set.Samples = set.Empty = 0;
}

static void startProfileSampler( void )
{
	if( theSamplerThread != NULL )
		return;
	theSamplerModuleCount = 0;
	theSamplerExe = -1;
	const ULONG64 exeBase = (ULONG64)GetModuleHandleA( NULL );
	HANDLE snapshot = CreateToolhelp32Snapshot( TH32CS_SNAPMODULE, GetCurrentProcessId() );
	if( snapshot != INVALID_HANDLE_VALUE )
	{
		MODULEENTRY32W entry;
		entry.dwSize = sizeof( entry );
		for( BOOL more = Module32FirstW( snapshot, &entry ); more && theSamplerModuleCount < PROFILE_SAMPLER_MOST_MODULES;
			more = Module32NextW( snapshot, &entry ) )
		{
			ProfileSamplerModule &module = theSamplerModules[ theSamplerModuleCount ];
			module.Base = (ULONG64)entry.modBaseAddr;
			module.End = module.Base + entry.modBaseSize;
			module.Table = NULL;
			module.Count = 0;
			if( WideCharToMultiByte( CP_ACP, 0, entry.szModule, -1, module.Name, sizeof( module.Name ), NULL, NULL ) == 0 )
				strcpy( module.Name, "?" );
			module.Name[ sizeof( module.Name ) - 1 ] = 0;
			const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)module.Base;
			if( dos->e_magic == IMAGE_DOS_SIGNATURE )
			{
				const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)( module.Base + dos->e_lfanew );
				if( nt->Signature == IMAGE_NT_SIGNATURE && nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC
					&& nt->OptionalHeader.NumberOfRvaAndSizes > IMAGE_DIRECTORY_ENTRY_EXCEPTION )
				{
					const IMAGE_DATA_DIRECTORY &table = nt->OptionalHeader.DataDirectory[ IMAGE_DIRECTORY_ENTRY_EXCEPTION ];
					if( table.VirtualAddress != 0 && table.Size >= sizeof( RUNTIME_FUNCTION ) )
					{
						module.Table = (const RUNTIME_FUNCTION *)( module.Base + table.VirtualAddress );
						module.Count = table.Size / sizeof( RUNTIME_FUNCTION );
					}
				}
			}
			if( module.Base == exeBase )
				theSamplerExe = theSamplerModuleCount;
			++theSamplerModuleCount;
		}
		CloseHandle( snapshot );
	}
	ULONG_PTR low = 0, high = 0;
	GetCurrentThreadStackLimits( &low, &high );
	theSamplerMain.StackLow = low;
	theSamplerMain.StackHigh = high;
	theSamplerMain.Target = OpenThread( THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId() );
	if( theSamplerMain.Target == NULL || theSamplerExe < 0 )
	{
		DEBUG_LOG(( "PROFILE SAMPLER: not started (%s)\n", theSamplerMain.Target == NULL ? "the main thread would not open" : "the exe was not among the modules" ));
		if( theSamplerMain.Target != NULL )
			CloseHandle( theSamplerMain.Target );
		theSamplerMain.Target = NULL;
		return;
	}
	samplerResetSet( theSamplerMain );
	samplerResetSet( theSamplerLogic );
	theSamplerLogic.Target = NULL;
	if( TheProfileSamplerLogic )
	{
		unsigned long logicId = 0;
		unsigned long long logicLow = 0, logicHigh = 0;
		if( LogicThread_samplerTarget( &logicId, &logicLow, &logicHigh ) && logicId != GetCurrentThreadId() )
		{
			theSamplerLogic.StackLow = (ULONG_PTR)logicLow;
			theSamplerLogic.StackHigh = (ULONG_PTR)logicHigh;
			theSamplerLogic.Target = OpenThread( THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, logicId );
		}
		DEBUG_LOG(( "PROFILE SAMPLER: the logic thread %s\n", theSamplerLogic.Target != NULL ? "sampled as well" : "not found (the tick runs on the main thread)" ));
	}
	{
		extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
		std::vector<UnsignedInt> values;
		theSamplerPictures = GameLogic_autoTestCode( 900019, &values ) && !values.empty() ? (Int)values.back() : 0;
	}
	theSamplerStop = 0;
	theSamplerGaps = theSamplerGapsOver = 0;
	theSamplerGapLongest = 0.0f;
	theSamplerStartMs = Clock_Milliseconds();
	theSamplerThread = CreateThread( NULL, 0, samplerMain, NULL, 0, NULL );
	if( theSamplerThread != NULL )
		SetThreadPriority( theSamplerThread, THREAD_PRIORITY_TIME_CRITICAL );
	DEBUG_LOG(( "PROFILE SAMPLER: started, %d modules, the exe's base %p\n", theSamplerModuleCount, (void *)exeBase ));
}

static void describeSamplerMap( const char *prefix, const char *what, const std::map< DWORD, UnsignedInt > &counts, int most, UnsignedInt samples )
{
	std::vector< std::pair< UnsignedInt, DWORD > > sorted;
	sorted.reserve( counts.size() );
	for( std::map< DWORD, UnsignedInt >::const_iterator it = counts.begin(); it != counts.end(); ++it )
		sorted.push_back( std::make_pair( it->second, it->first ) );
	std::sort( sorted.begin(), sorted.end() );
	std::reverse( sorted.begin(), sorted.end() );
	const double total = samples > 0 ? (double)samples : 1.0;
	for( int index = 0; index < (int)sorted.size() && index < most; ++index )
		DEBUG_LOG(( "%s %s 0x%08x %u %.2f%%\n", prefix, what, sorted[ index ].second, sorted[ index ].first, 100.0 * sorted[ index ].first / total ));
}

static void reportSamplerSet( const ProfileSamplerSet &set, const char *prefix, const char *threadName, double seconds )
{
	DEBUG_LOG(( "%sS: %u samples of %s in %.0f s (%.0f a second), %u with no stack; the exe's base 0x%llx\n", prefix,
		set.Samples, threadName, seconds, seconds > 0.0 ? set.Samples / seconds : 0.0, set.Empty,
		theSamplerExe >= 0 ? (unsigned long long)theSamplerModules[ theSamplerExe ].Base : 0ULL ));
	for( int index = 0; index <= PROFILE_SAMPLER_MOST_MODULES; ++index )
		if( set.LeafModule[ index ] > 0 )
			DEBUG_LOG(( "%s MODULE %s %u %.2f%%\n", prefix, index < theSamplerModuleCount ? theSamplerModules[ index ].Name : "(unknown)",
				set.LeafModule[ index ], 100.0 * set.LeafModule[ index ] / ( set.Samples > 0 ? set.Samples : 1 ) ));
	describeSamplerMap( prefix, "INCL", set.Inclusive, 250, set.Samples );
	describeSamplerMap( prefix, "FIRST", set.FirstExe, 120, set.Samples );
	describeSamplerMap( prefix, "LEAF", set.LeafExe, 80, set.Samples );
	// (G128) the instructions most samples stood at: a load that waits for the memory shows on the one after it
	describeSamplerMap( prefix, "AT", set.LeafAt, 2500, set.Samples );
	// (Multi-Core 28) the calls, most samples first: caller, callee
	std::vector< std::pair< UnsignedInt, unsigned long long > > sorted;
	sorted.reserve( set.Edges.size() );
	for( std::map< unsigned long long, UnsignedInt >::const_iterator it = set.Edges.begin(); it != set.Edges.end(); ++it )
		sorted.push_back( std::make_pair( it->second, it->first ) );
	std::sort( sorted.begin(), sorted.end() );
	std::reverse( sorted.begin(), sorted.end() );
	const double total = set.Samples > 0 ? (double)set.Samples : 1.0;
	for( int index = 0; index < (int)sorted.size() && index < 2500; ++index )
	{
		if( sorted[ index ].first < 8 )
			break;
		DEBUG_LOG(( "%s EDGE 0x%08x 0x%08x %u %.2f%%\n", prefix, (UnsignedInt)( sorted[ index ].second >> 32 ),
			(UnsignedInt)( sorted[ index ].second & 0xffffffffULL ), sorted[ index ].first, 100.0 * sorted[ index ].first / total ));
	}
}

static void stopProfileSampler( void )
{
	if( theSamplerThread == NULL )
		return;
	InterlockedExchange( &theSamplerStop, 1 );
	WaitForSingleObject( theSamplerThread, 5000 );
	CloseHandle( theSamplerThread );
	theSamplerThread = NULL;
	CloseHandle( theSamplerMain.Target );
	theSamplerMain.Target = NULL;
	if( theSamplerLogic.Target != NULL )
		CloseHandle( theSamplerLogic.Target );
	theSamplerEndMs = Clock_Milliseconds();
	const double seconds = ( theSamplerEndMs - theSamplerStartMs ) / 1000.0;
	{
		char gaps[ 1024 ];
		Int used = 0;
		gaps[ 0 ] = 0;
		for( Int i = 0; i < theSamplerGaps && used >= 0 && used < (Int)sizeof( gaps ); ++i )
			used += snprintf( gaps + used, sizeof( gaps ) - used, "%s%.0f ms at frame %u", i ? ", " : "", theSamplerGapMs[ i ], theSamplerGapFrame[ i ] );
		DEBUG_LOG(( "PROFILE SAMPLER GAPS: %d sleeps over %.0f ms (the longest %.0f ms), the sampler at the highest priority not let run: %s\n",
			theSamplerGapsOver, SAMPLER_GAP_WORTH_NOTING_MS, theSamplerGapLongest, theSamplerGaps ? gaps : "none" ));
	}
	reportSamplerSet( theSamplerMain, "PROFILE SAMPLE", "the main thread", seconds );
	if( theSamplerLogic.Target != NULL )
		reportSamplerSet( theSamplerLogic, "PROFILE LSAMPLE", "the logic thread", seconds );
	theSamplerLogic.Target = NULL;
}
#else
static void startProfileSampler( void ) {}
static void stopProfileSampler( void ) {}
#endif

/** (Multi-Core 31) 2026-11-23: the same sampler over the replay's preparing, a phase at a time (the
	* run-through, then the check), so the main thread's time the replay's own counters leave as "the rest"
	* can be named.  Only for the unattended test (InGameUI.cpp): the sampler stops the main thread about a
	* thousand times a second for a few microseconds, and a player's preparing has no use for the report. */
void GameEngine_startReplaySampler( void )
{
	startProfileSampler();
}

void GameEngine_stopReplaySampler( const char *phase )
{
	DEBUG_LOG(( "PROFILE SAMPLER PHASE %s\n", phase ));
	stopProfileSampler();
	DEBUG_LOG(( "PROFILE SAMPLER PHASE END %s\n", phase ));
}

void GameEngine_startProfileFrameStats( void )
{
	startFrameTimeStats();
#ifdef DEBUG_LOGGING
	memset( &thePassProfileAll, 0, sizeof( thePassProfileAll ) );
	memset( &thePassProfileHeavy, 0, sizeof( thePassProfileHeavy ) );
	memset( &thePassProfileWindow, 0, sizeof( thePassProfileWindow ) );
	thePassProfileWindowFrame = TheGameLogic->getFrame();
	thePassProfileWindowMs = Clock_Milliseconds();
	thePassProfileOn = TRUE;
	DX8MeshRenderer_Clear_Draw_Names();		// (G99d)
	DX8MeshRenderer_CountNames = true;
	{
		char logic[ 8 ], main[ 8 ];		// (G100) the processors counted from here
		LogicThread_takeProcessorCounts( logic, sizeof( logic ), main, sizeof( main ) );
	}
	JobSystem::setForkCostsWanted( TRUE );		// (Multi-Core 24)
	{
		unsigned long long byFork = 0, byHelpers = 0;		// (2026-11-25) counted from here
		JobSystem::takeWakeCounts( byFork, byHelpers );
		unsigned long long alone = 0, waking = 0;
		JobSystem::takeForkPaceCounts( alone, waking );
	}
#endif
	if( TheProfileSamplerWanted )
		startProfileSampler();		// (Multi-Core 15b)
}

void GameEngine_reportProfileFrameStats( void )
{
	reportFrameTimeStats();
	stopProfileSampler();		// (Multi-Core 15b)
#ifdef DEBUG_LOGGING
	thePassProfileOn = FALSE;
	DX8MeshRenderer_CountNames = false;		// (G99d)
	describeProfilePasses( "PROFILE RENDER, every picture", thePassProfileAll, 0.0 );
	describeProfileDrawNames( (double)thePassProfileAll.passes );
	{
		// (G100) where the logic thread's ticks (a count as each starts and one as it ends) and the main thread's
		// pictures (one as each starts) ran: processor:count, against the core table JobSystem logged at the start
		char logic[ 768 ], main[ 768 ];
		LogicThread_takeProcessorCounts( logic, sizeof( logic ), main, sizeof( main ) );
		DEBUG_LOG(( "PROFILE THREADS: the logic thread at its ticks' starts and ends on processors%s\n", logic ));
		DEBUG_LOG(( "PROFILE THREADS: the main thread at its pictures' starts on processors%s\n", main ));
	}
	DEBUG_LOG(( "PROFILE RENDER: %s\n", Direct3D11_Deferred_Path() ));		// (Multi-Core 23)
	char what[ 96 ];
	snprintf( what, sizeof( what ), "PROFILE RENDER, the heavy pictures (over %.0f ms)", PROFILE_HEAVY_PASS_MS );
	describeProfilePasses( what, thePassProfileHeavy, 0.0 );
	// (Multi-Core 24) the forks, a line a job function
	JobSystem::setForkCostsWanted( FALSE );
	unsigned long long forkBase = 0;
#if defined(_WIN32)
	forkBase = (unsigned long long)(size_t)GetModuleHandleA( NULL );
#endif
	JobSystem::reportForkCosts( forkBase, (double)thePassProfileAll.passes );
	{
		// (2026-11-25) who woke the sleeping helpers: the forking thread, or the helpers passing it on
		unsigned long long byFork = 0, byHelpers = 0;
		JobSystem::takeWakeCounts( byFork, byHelpers );
		const double pictures = thePassProfileAll.passes > 0 ? (double)thePassProfileAll.passes : 1.0;
		unsigned long long alone = 0, waking = 0;
		JobSystem::takeForkPaceCounts( alone, waking );
		DEBUG_LOG(( "PROFILE FORK WAKES: %.1f a picture by the forking thread, %.1f by the helpers | forks that woke sleepers %.2f a picture, short forks left to the spinning helpers %.2f\n",
			(double)byFork / pictures, (double)byHelpers / pictures, (double)waking / pictures, (double)alone / pictures ));
	}
#endif
}

/** -----------------------------------------------------------------------------------------------
 * -autocamera <n>: every n seconds, put the camera where the fighting is.
 *
 * A soak run watches from a free camera that never moves, and everything a moving camera drags in
 * behind it - the terrain window scrolling, the shroud, models and textures loading the first time
 * they come on screen - is invisible to a run that stares at one spot.  That is exactly the blind
 * spot a stutter likes to live in, so the measurement has to move the camera itself.
 *
 * "Where the fighting is" is decided the cheapest way that actually works: a coarse grid over the
 * map, one tally pass over every playable player's units, and the cell holding units from the most
 * sides wins.  A cell with two armies in it beats a cell with a bigger single army, which is the
 * difference between watching a battle and watching a base.  One walk of the object lists every n
 * seconds costs nothing next to the logic frame it rides on.
 */
enum { AUTOCAM_GRID = 16 };
static Int s_autoCamUnits[ AUTOCAM_GRID * AUTOCAM_GRID ];
static PlayerMaskType s_autoCamSides[ AUTOCAM_GRID * AUTOCAM_GRID ];

struct AutoCamTally
{
	PlayerMaskType sideBit;
	Real originX, originY, spanX, spanY;
};

static void autoCameraTallyObject( Object *obj, void *userData )
{
	AutoCamTally *t = (AutoCamTally *)userData;
	if( obj == NULL )
		return;
	// Units, not buildings: a base sits still and is not what anyone would look at.
	if( !obj->isKindOf( KINDOF_INFANTRY ) && !obj->isKindOf( KINDOF_VEHICLE ) &&
			!obj->isKindOf( KINDOF_AIRCRAFT ) )
		return;

	const Coord3D *pos = obj->getPosition();
	Int cx = (Int)(( pos->x - t->originX ) / t->spanX * AUTOCAM_GRID);
	Int cy = (Int)(( pos->y - t->originY ) / t->spanY * AUTOCAM_GRID);
	if( cx < 0 ) cx = 0;
	if( cy < 0 ) cy = 0;
	if( cx >= AUTOCAM_GRID ) cx = AUTOCAM_GRID - 1;
	if( cy >= AUTOCAM_GRID ) cy = AUTOCAM_GRID - 1;

	const Int cell = cy * AUTOCAM_GRID + cx;
	++s_autoCamUnits[ cell ];
	s_autoCamSides[ cell ] |= t->sideBit;
}

static Int autoCameraCountBits( const PlayerMaskType &sides )
{
	Int n = 0;
	for( UnsignedInt64 v = PlayerMaskLowBits( sides ); v != 0; v >>= 1 )
		n += (Int)( v & 1 );
	for( UnsignedInt64 v = PlayerMaskHighBits( sides ); v != 0; v >>= 1 )
		n += (Int)( v & 1 );
	return n;
}

/** -----------------------------------------------------------------------------------------------
 * -camera <x> <y>: point the camera at one map position, once, when the match starts.
 *
 * Applied on the first in-game frame rather than at parse time: TheTacticalView does not exist yet
 * while the command line is read, and the map's own starting view is set during load and would win.
 */
static void updateFixedCamera( void )
{
	if( !TheGlobalData->m_cameraLookSet || TheTacticalView == NULL || TheTerrainLogic == NULL )
		return;
	if( !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return;

	Coord3D look;
	look.x = TheGlobalData->m_cameraLook.x;
	look.y = TheGlobalData->m_cameraLook.y;
	look.z = TheTerrainLogic->getGroundHeight( look.x, look.y );
	TheTacticalView->lookAt( &look );

	// held every frame, not set once: the map's own starting view and the shell's reset both land
	// after the first in-game frame and put the camera back on the player's base.
	static Bool logged = FALSE;
	if( !logged )
	{
		logged = TRUE;
		DEBUG_LOG(("CAMERA: holding (%.0f,%.0f)\n", look.x, look.y));
	}
}

/** -----------------------------------------------------------------------------------------------
 * -uidrill <n>: minimise the command bar, put it back, and re-apply its scheme, over and over.
 *
 * The bar drifted up the screen a few pixels at a time and only under a sequence no unattended run
 * performs: a panel that is away when its layout is rebuilt.  Nothing the AI does touches the bar,
 * -scenario gives orders and never opens a menu, and the drift is small enough per rebuild that
 * one cycle by hand looks like nothing.  So the drill does the two halves on alternate ticks - a
 * toggle, then a rebuild once the slide has arrived - and writes where the bar landed each time.
 * A run that holds one pair of numbers for its whole life is a bar that stays put; a run whose
 * numbers walk is the bug.
 */
static void updateUIDrill( void )
{
	if( TheGlobalData->m_uiDrill <= 0 || TheControlBar == NULL || TheGameLogic == NULL )
		return;
	if( !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return;

	// once per logic frame, not once per render frame: the renderer is uncapped and would run the
	// whole cycle several times over on the one frame it is due
	static UnsignedInt lastTickFrame = 0xffffffff;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( frame < (UnsignedInt)TheGlobalData->m_uiDrill || frame == lastTickFrame )
		return;
	if( ( frame % (UnsignedInt)TheGlobalData->m_uiDrill ) != 0 )
		return;
	lastTickFrame = frame;

	static Int tick = 0;
	const Bool toggling = ( ( tick++ & 1 ) == 0 );

	if( toggling )
	{
		TheControlBar->toggleControlBarStage();
	}
	else if( ThePlayerList )
	{
		// what setControlBarSchemeByPlayer reaches: ControlBarScheme::init, which calls layoutPanels
		TheControlBar->setControlBarSchemeByPlayer( ThePlayerList->getLocalPlayer() );
	}

	ControlBar_logPlacement( toggling ? "toggle" : "relayout", (Int)frame );
}

/** -----------------------------------------------------------------------------------------------
 * -resdrill <frame> [w] [h]: change the resolution from inside a running match.
 *
 * The options menu is the only way a player reaches this, and a script cannot open a menu.  What
 * happens after the device resets - the shell thrown away and rebuilt, the command bar built again
 * while the match that owns it is still running - is where it crashed, and the whole sequence lives
 * in OptionsMenu.cpp so that this drill runs the real one rather than a copy of it.
 */
/* The rebuild frees the CommandButton table and builds a new one.  Nothing dereferences the old
	 entries unless the bar is showing a command set, and the bar shows one only while something is
	 selected - so a drill that selects nothing walks straight past the defect this is here to catch.
	 Pick a structure: its command set is the one with production buttons on it. */
static void resDrillSelectObject( Object *obj, void *userData )
{
	Drawable **found = (Drawable **)userData;
	if( *found != NULL || obj == NULL || !obj->isKindOf( KINDOF_STRUCTURE ) )
		return;
	*found = obj->getDrawable();
}

static void updateResDrill( void )
{
	if( TheGlobalData->m_resDrillFrame <= 0 || TheGameLogic == NULL )
		return;
	if( !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return;
	if( TheGameLogic->getFrame() < (UnsignedInt)TheGlobalData->m_resDrillFrame )
		return;

	/* Two stages, two seconds apart.  The first presses Accept, which leaves the "keep this
		 resolution?" box on screen; the second answers it with Cancel, which is DeclineResolution -
		 the mode goes back and the shell and the command bar are built a second time, from inside the
		 box's own handler, over what the first rebuild left.  Answering in the same breath as Accept
		 would be a sequence no player can perform.

		 The wait is on the wall clock and not on logic frames because stage one opens the quit menu,
		 the way a player reaches the options screen in a match, and that menu pauses the game.  A
		 paused single-player game runs no logic at all, so a frame count here would never come due. */
	const UnsignedInt RES_DRILL_DISMISS_DELAY_MS = 2000;

	static Bool applied = FALSE;
	static Bool dismissed = FALSE;
	static UnsignedInt appliedTimeMs = 0;

	if( applied )
	{
		if( dismissed || Clock_Milliseconds() - appliedTimeMs < RES_DRILL_DISMISS_DELAY_MS )
			return;
		dismissed = TRUE;
		ResolutionDrillDismiss( TheGlobalData->m_resDrillKeep );
		return;
	}
	applied = TRUE;
	appliedTimeMs = Clock_Milliseconds();

	if( TheGlobalData->m_headless )
	{
		// a headless run has a 100x100 device it never draws to; resetting it proves nothing
		DEBUG_LOG(("RESDRILL: refused, this run is headless\n"));
		dismissed = TRUE;
		return;
	}

	Drawable *pick = NULL;
	if( ThePlayerList && TheInGameUI )
	{
		Player *local = ThePlayerList->getLocalPlayer();
		if( local )
			local->iterateObjects( resDrillSelectObject, &pick );
		if( pick )
		{
			TheInGameUI->deselectAllDrawables();
			TheInGameUI->selectDrawable( pick );
			DEBUG_LOG(("RESDRILL: selected drawable %d so the bar is showing a command set\n",
				(Int)pick->getID()));
		}
		else
		{
			DEBUG_LOG(("RESDRILL: nothing to select, the bar will be empty\n"));
		}
	}

	ResolutionDrillApply( TheGlobalData->m_resDrillX, TheGlobalData->m_resDrillY );
}

/** -----------------------------------------------------------------------------------------------
 * The two switches that decide whether the game answers the player at all.
 *
 * A paused match runs no logic: production stops, units stand still, the camera keys do nothing.
 * A disabled UI is the other half - WindowXlat hands every mouse and key message to the window
 * system first and only then marks it used, so the menus go on answering clicks while nothing in
 * the game moves.  Together they are the state a player describes as "the interface works but the
 * game does not", and neither of them shows up in any other line of the log.
 *
 * Written down whenever either one moves, because the player who meets this is not the person who
 * can reproduce it on demand with a switch turned on.
 */
static void updateInputWatch( void )
{
	static Int lastInputEnabled = -1;
	static Int lastPaused = -1;

	if( TheInGameUI == NULL || TheGameLogic == NULL )
		return;

	static Int lastShellActive = -1;

	const Int inputEnabled = TheInGameUI->getInputEnabled() ? 1 : 0;
	const Int paused = TheGameLogic->isGamePaused() ? 1 : 0;
	const Int shellActive = ( TheShell != NULL && TheShell->isShellActive() ) ? 1 : 0;

	if( inputEnabled == lastInputEnabled && paused == lastPaused && shellActive == lastShellActive )
		return;

	lastInputEnabled = inputEnabled;
	lastPaused = paused;
	lastShellActive = shellActive;

	DEBUG_LOG(("INPUTWATCH: frame %d, input enabled %d, game paused %d, shell active %d, quit menu %d, in game %d\n",
		TheGameLogic->getFrame(), inputEnabled, paused, shellActive,
		TheInGameUI->isQuitMenuVisible() ? 1 : 0,
		( TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() ) ? 1 : 0));
}

static void updateAutoCamera( void )
{
	if( TheGlobalData->m_autoCameraSeconds <= 0 || TheTacticalView == NULL || TheTerrainLogic == NULL )
		return;
	if( !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return;

	/* This runs once per *render* frame, and the renderer is uncapped - so a plain modulo of the
		 logic frame fires ten times over on the one frame it is due, each time walking every object
		 list in the game.  Remember the frame it last acted on instead. */
	static UnsignedInt lastMoveFrame = 0xffffffff;
	const UnsignedInt frame = TheGameLogic->getFrame();
	const UnsignedInt period = (UnsignedInt)TheGlobalData->m_autoCameraSeconds * LOGICFRAMES_PER_SECOND;
	if( frame == lastMoveFrame || (frame % period) != 0 )
		return;
	lastMoveFrame = frame;

	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	AutoCamTally tally;
	tally.originX = extent.lo.x;
	tally.originY = extent.lo.y;
	tally.spanX = extent.width();
	tally.spanY = extent.height();
	if( tally.spanX <= 1.0f || tally.spanY <= 1.0f )
		return;						// no map to speak of

	for( Int i = 0; i < AUTOCAM_GRID * AUTOCAM_GRID; ++i )
	{
		s_autoCamUnits[ i ] = 0;
		s_autoCamSides[ i ] = 0;
	}

	for( Int p = 0; p < ThePlayerList->getPlayerCount() && p < MAX_PLAYER_COUNT; ++p )
	{
		Player *player = ThePlayerList->getNthPlayer( p );
		if( !player->isPlayableSide() || player->isPlayerObserver() )
			continue;
		tally.sideBit = (PlayerMaskType)1 << p;
		player->iterateObjects( autoCameraTallyObject, &tally );
	}

	/* Contested first, crowded second.  Squaring the number of sides present is enough to make any
		 two-sided cell outrank any one-sided one at realistic army sizes, without a special case. */
	Int bestCell = -1;
	Int bestScore = 0;
	for( Int c = 0; c < AUTOCAM_GRID * AUTOCAM_GRID; ++c )
	{
		if( s_autoCamUnits[ c ] == 0 )
			continue;
		const Int sides = autoCameraCountBits( s_autoCamSides[ c ] );
		const Int score = s_autoCamUnits[ c ] * sides * sides;
		if( score > bestScore )
		{
			bestScore = score;
			bestCell = c;
		}
	}
	if( bestCell < 0 )
		return;						// nobody has a unit anywhere; leave the camera alone

	Coord3D look;
	look.x = tally.originX + ( (bestCell % AUTOCAM_GRID) + 0.5f ) * tally.spanX / AUTOCAM_GRID;
	look.y = tally.originY + ( (bestCell / AUTOCAM_GRID) + 0.5f ) * tally.spanY / AUTOCAM_GRID;
	look.z = TheTerrainLogic->getGroundHeight( look.x, look.y );
	TheTacticalView->lookAt( &look );

	DEBUG_LOG(("AUTOCAMERA: frame %d -> (%.0f,%.0f), %d units from %d sides\n",
						 frame, look.x, look.y,
						 s_autoCamUnits[ bestCell ], autoCameraCountBits( s_autoCamSides[ bestCell ] )));
}

/** -----------------------------------------------------------------------------------------------
 * Why an unattended run is over, or NULL while it is still going.  The string is what the log line
 * says, so the reason and the report of it cannot drift apart.
 *
 * VictoryConditions publishes the end frame for a free-camera observer too, so nothing here
 * re-derives who won.  It has one trap: 'not decided yet' and 'decided on frame 0' are the same
 * stored zero, and the check starts running before a map has finished placing its objects - at
 * which point every player owns nothing and therefore looks eliminated.  Requiring the end frame to
 * be past the first second is what keeps an unpopulated map from reading as an instant draw.
 */
const char *GameEngine_headlessRunResult( UnsignedInt frame, UnsignedInt victoryEndFrame, Int maxGameFrames )
{
	const UnsignedInt SETTLE_FRAMES = LOGICFRAMES_PER_SECOND;
	if (victoryEndFrame > SETTLE_FRAMES)
		return "decided";
	if (maxGameFrames > 0 && frame >= (UnsignedInt)maxGameFrames)
		return "frame limit reached";
	return NULL;
}

extern void AIUpdate_resetMoveTrace( void );	///< -tracemove: forget the unit the last match followed

/** -----------------------------------------------------------------------------------------------
 * -maxframes' own frame.  One engine pass can run several logic frames to catch up with the clock, and
 * the end of an unattended run is only looked at after the pass, so under load a run could end a frame
 * or two past its limit: two copies of a network game stopped on 1801 and 1802 and were compared
 * there, which can only disagree.  So the catch-up stops on the limit's frame, and that frame's CRC is
 * logged the moment the logic finishes it ("HEADLESS CRC AT LIMIT"), whatever happens after.
 *
 * ZH_TEST_FRAME_LIMIT_OVERSHOOT=<n>, a test's switch and never a player's: the run goes on n frames
 * past the limit, so a harness can show that it compares at the limit however far a run went.
 */
static Int frameLimitOvershoot( void )
{
	static Int overshoot = -1;
	if (overshoot < 0)
	{
		const char *value = getenv( "ZH_TEST_FRAME_LIMIT_OVERSHOOT" );
		overshoot = value != NULL ? atoi( value ) : 0;
		if (overshoot < 0)
			overshoot = 0;
	}
	return overshoot;
}

/// TRUE once the logic has finished -maxframes' frame; on that frame itself, its CRC goes to the log
static Bool noteFrameLimit( void )
{
	static Bool logged = FALSE;
	const Int limit = TheGlobalData->m_maxGameFrames;
	if (limit <= 0 || TheGameLogic->getFrame() < (UnsignedInt)limit)
		return FALSE;
	if (!logged && TheGameLogic->getFrame() == (UnsignedInt)limit)
	{
		logged = TRUE;
		DEBUG_LOG(("HEADLESS CRC AT LIMIT: 0x%08X at frame %d\n", TheGameLogic->getCRC( CRC_RECALC ), limit));
	}
	return TRUE;
}

/** -----------------------------------------------------------------------------------------------
 * -headless: decide whether the unattended run is finished, and if it is, write down how it went
 * and quit.  Two ways to finish: the match is decided, or -maxframes ran out.
 */
/** -----------------------------------------------------------------------------------------------
 * -screenshot <n> when there is no match to count frames of: photograph a menu.
 *
 * The unattended block below counts logic frames, and a run sitting in the shell has none - the
 * logic frame counter stays where the last game left it, which for -skirmishlobby is zero, so the
 * request never fires and a layout change to a menu could not be looked at from a script.  Here n
 * counts engine passes instead, which is a duration rather than a frame number: at a vsynced 60Hz
 * 200 is about three seconds, long enough for the shell to build the screen.
 *
 * -autoskirmish runs pass through the shell on their way into the match, so this stands down for
 * them: their n means the frame of the match, not the wait for it.
 *
 * Counting starts when the shell has a screen on its stack.  The passes before that are the intro
 * and the first load, which took 1500 of them here, and a picture taken during them is of nothing.
 */
static void updateShellScreenShot( void )
{
	if (TheGlobalData->m_screenShotFrame <= 0 || TheGlobalData->m_headless ||
			TheGlobalData->m_autoSkirmishPlayers > 0 || TheDisplay == NULL)
		return;
	if (TheGameLogic != NULL && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame())
		return;
	if (TheShell == NULL || TheShell->getScreenCount() <= 0)
		return;

	static UnsignedInt shellPasses = 0;
	static Bool shotTaken = FALSE;
	if (shotTaken)
		return;

	if (++shellPasses >= (UnsignedInt)TheGlobalData->m_screenShotFrame)
	{
		shotTaken = TRUE;
		TheDisplay->takeScreenShot();
		DEBUG_LOG(("-screenshot: asked for one of the shell after %d passes\n", shellPasses));
	}
}

#if defined(_WIN32)
/// -newpctest: what the start of a PC with nothing on it came out as
static void newPcTestReport( void )
{
	extern HWND ApplicationHWnd;
	RECT window = { 0, 0, 0, 0 }, inside = { 0, 0, 0, 0 };
	GetWindowRect( ApplicationHWnd, &window );
	GetClientRect( ApplicationHWnd, &inside );
	MONITORINFO screen;
	memset( &screen, 0, sizeof( screen ) );
	screen.cbSize = sizeof( screen );
	GetMonitorInfoA( MonitorFromWindow( ApplicationHWnd, MONITOR_DEFAULTTONEAREST ), &screen );
	DEBUG_LOG(( "NEW PC TEST: the window %d x %d at %d,%d, %s, its inside %d x %d, on a screen of %d x %d at %d,%d; the game draws %d x %d (%s)%s\n",
		(Int)( window.right - window.left ), (Int)( window.bottom - window.top ), (Int)window.left, (Int)window.top,
		( GetWindowLongA( ApplicationHWnd, GWL_STYLE ) & WS_CAPTION ) == WS_CAPTION ? "with a title bar" : "without a frame",
		(Int)inside.right, (Int)inside.bottom, (Int)( screen.rcMonitor.right - screen.rcMonitor.left ),
		(Int)( screen.rcMonitor.bottom - screen.rcMonitor.top ), (Int)screen.rcMonitor.left, (Int)screen.rcMonitor.top,
		(Int)TheDisplay->getWidth(), (Int)TheDisplay->getHeight(), TheDisplay->getWindowed() ? "a window" : "full screen",
		GetForegroundWindow() == ApplicationHWnd ? "" : ", NOT in front" ));
	Int own = 0, big = 0;
	for( MapCache::const_iterator map = TheMapCache->begin(); map != TheMapCache->end(); ++map )
	{
		own += map->first.startsWithNoCase( TheMapCache->getUserMapDir().str() ) ? 1 : 0;
		big += GameEngine_bigMapPlaysThirtySteps( &map->second ) ? 1 : 0;
	}
	DEBUG_LOG(( "NEW PC TEST: language '%s'; %d maps, %d of them the player's own, %d for the 30-step engine\n",
		GetRegistryLanguage().str(), (Int)TheMapCache->size(), own, big ));

	AsciiString path = TheGlobalData->getPath_UserData();
	DEBUG_LOG(( "NEW PC TEST: the data folder is '%s'\n", path.str() ));
	path.concat( "*" );
	WIN32_FIND_DATAA found;
	HANDLE search = FindFirstFileA( path.str(), &found );
	if( search != INVALID_HANDLE_VALUE )
	{
		do
		{
			const Bool folder = ( found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) != 0;
			if( found.cFileName[ 0 ] != '.' )
				DEBUG_LOG(( "NEW PC TEST:   %s%s %u\n", found.cFileName, folder ? "\\" : "", (UnsignedInt)found.nFileSizeLow ));
		} while( FindNextFileA( search, &found ) );
		FindClose( search );
	}
	path = TheGlobalData->getPath_UserData();
	path.concat( "Options.ini" );
	FILE *options = zh_fopen( path.str(), "r" );
	DEBUG_LOG(( "NEW PC TEST: Options.ini %s\n", options != NULL ? "says:" : "is NOT there" ));
	if( options != NULL )
	{
		char line[ 256 ];
		for( Int n = 0; n < 80 && fgets( line, sizeof( line ), options ) != NULL; ++n )
		{
			line[ strcspn( line, "\r\n" ) ] = 0;
			DEBUG_LOG(( "NEW PC TEST:   %s\n", line ));
		}
		fclose( options );
	}
}

/// -newpctest second: the length of this run's own log, and whether its beginning is still there (a second copy may have emptied it)
static Int newPcTestOwnLog( const char *self, Bool &whole )
{
	AsciiString path = self;
	const char *slash = path.reverseFind( '\\' );
	path = slash != NULL ? AsciiString( std::string( path.str(), slash + 1 ).c_str() ) : AsciiString::TheEmptyString;
	path.concat( LOGICFRAMES_PER_SECOND == 30 ? "DebugLogFile30.txt" : "DebugLogFile.txt" );
	FILE *log = zh_fopen( path.str(), "rb" );
	whole = log != NULL && fgetc( log ) == 'L';		// "Log ... opened"
	Int size = -1;
	if( log != NULL )
	{
		fseek( log, 0, SEEK_END );
		size = (Int)ftell( log );
		fclose( log );
	}
	return size;
}

static void newPcTestUpdate( void )
{
	if( theNewPcTest.isEmpty() || theNewPcTest.compareNoCase( "handover" ) == 0 || TheShell == NULL || TheGameEngine->getQuitting() )
		return;
	extern HWND ApplicationHWnd;
	enum { SECOND_AT_MS = 8000, SECOND_LASTS_MS = 30000, REPORT_AT_MS = 20000, PICTURE_MS = 2000, GIVE_UP_MS = 240000 };
	static UnsignedInt s_began = 0, s_menuAt = 0, s_secondAt = 0, s_reportedAt = 0;
	static HANDLE s_second = NULL;
	static Bool s_secondDone = FALSE;
	static char s_self[ MAX_PATH ] = "";
	static Int s_logBefore = 0;
	const UnsignedInt now = Clock_Milliseconds();
	if( s_began == 0 )
		s_began = now;
	if( s_menuAt == 0 )
	{
		WindowLayout *top = TheShell->isShellActive() ? TheShell->top() : NULL;
		if( top != NULL && top->getFilename().endsWithNoCase( "MainMenu.wnd" ) )
		{
			s_menuAt = now;
			DEBUG_LOG(( "NEW PC TEST: the main menu is up, %.1f s after the engine's first pass\n", ( now - s_began ) / 1000.0 ));
		}
		else if( now - s_began > GIVE_UP_MS )
		{
			DEBUG_LOG(( "NEW PC TEST: NO MAIN MENU in four minutes (%s); closing\n",
				top != NULL ? top->getFilename().str() : "no screen is up" ));
			newPcTestReport();
			TheGameEngine->setQuitting( TRUE );
		}
		return;
	}
	if( theNewPcTest.compareNoCase( "second" ) == 0 && !s_secondDone )
	{
		if( s_second == NULL && now - s_menuAt >= SECOND_AT_MS )
		{
			const DWORD got = GetModuleFileNameA( NULL, s_self, MAX_PATH );
			char line[ MAX_PATH + 4 ];
			snprintf( line, sizeof( line ), "\"%s\"", s_self );
			STARTUPINFOA startup;
			memset( &startup, 0, sizeof( startup ) );
			startup.cb = sizeof( startup );
			PROCESS_INFORMATION process;
			memset( &process, 0, sizeof( process ) );
			Bool whole = FALSE;
			s_logBefore = newPcTestOwnLog( s_self, whole );
			if( got == 0 || got >= MAX_PATH || !CreateProcessA( s_self, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process ) )
			{
				DEBUG_LOG(( "NEW PC TEST: the second copy would not start (Windows error %u)\n", (UnsignedInt)GetLastError() ));
				s_secondDone = TRUE;
				return;
			}
			CloseHandle( process.hThread );
			s_second = process.hProcess;
			s_secondAt = now;
			DEBUG_LOG(( "NEW PC TEST: started once more; this log has %d bytes, its beginning %s\n", s_logBefore, whole ? "is there" : "is GONE already" ));
		}
		else if( s_second != NULL )
		{
			const Bool over = WaitForSingleObject( s_second, 0 ) == WAIT_OBJECT_0;
			if( !over && now - s_secondAt < SECOND_LASTS_MS )
				return;
			if( !over )
				TerminateProcess( s_second, 1 );
			DWORD code = 0;
			GetExitCodeProcess( s_second, &code );
			CloseHandle( s_second );
			s_second = NULL;
			s_secondDone = TRUE;
			Bool whole = FALSE;
			const Int logNow = newPcTestOwnLog( s_self, whole );
			DEBUG_LOG(( "NEW PC TEST: the second copy %s after %.1f s (code %u); this window is %s; this log has %d bytes now, %s\n",
				over ? "closed by itself" : "STAYED OPEN and was ended", ( now - s_secondAt ) / 1000.0, (UnsignedInt)code,
				GetForegroundWindow() == ApplicationHWnd ? "in front" : "NOT in front", logNow,
				whole && logNow >= s_logBefore ? "and is whole" : "and WAS EMPTIED by the second copy" ));
			s_menuAt = now;		// the report counts from here
		}
		return;
	}
	if( s_reportedAt == 0 && now - s_menuAt >= REPORT_AT_MS )
	{
		s_reportedAt = now;
		newPcTestReport();
		TheDisplay->takeScreenShot();
	}
	else if( s_reportedAt != 0 && now - s_reportedAt >= PICTURE_MS )
	{
		DEBUG_LOG(( "NEW PC TEST: done; closing\n" ));
		TheGameEngine->setQuitting( TRUE );
	}
}
#else
static void newPcTestUpdate( void ) {}
#endif

static void updateHeadlessRun( void )
{
	extern UnsignedInt ScoreScreenTest_second( void );		// (G540) that test ends its run itself, behind the score screen
	if (ScoreScreenTest_second() > 0)
		return;

	/* -autoskirmish counts as unattended even when it draws.  THREADING-ROADMAP.md section 0 step 4
		 asks for a heavy scenario under a real renderer, and a run that never ends and never writes
		 its numbers down is not a measurement.  This still cannot fire on a game a person started:
		 reaching here needs -headless, -autoskirmish or -netgame, and none of the three is on a menu.

		 -netgame is on that list for the same reason and one of its own: a network game that draws
		 is the only way to photograph anything that only exists between two machines, and until it
		 was here that run had to be -headless to end by itself, which is to say it could not be
		 photographed at all. */
	const Bool unattended = TheGlobalData->m_headless || TheGlobalData->m_autoSkirmishPlayers > 0 ||
													!TheGlobalData->m_netGameHosts.isEmpty() || TheGlobalData->m_directorRecord ||
													!TheGlobalData->m_lanTest.isEmpty() ||		// (G486)
													theNewPcTest.isNotEmpty();

	/* Except that a run with a control socket open is not unattended at all - somebody is driving
		 it from the other end, and tearing the process down the moment a match is decided takes the
		 socket with it.  Whoever is driving says when it ends, by sending "quit". */
	if (TheGlobalData->m_controlPort > 0)
		return;

	/* -directorrecord films one match.  A replay that runs out, or a match that ends some other way
		 than a decision, goes back to the shell, and the run ends there; the display's teardown
		 finishes the movie. */
	static Bool directorRecordSawMatch = FALSE;
	const Bool scouting = !TheGlobalData->m_directorScoutFile.isEmpty();
	if ((TheGlobalData->m_directorRecord || scouting) && !TheGameEngine->getQuitting())
	{
		const Bool inMatch = TheGameLogic->isInGame() && !TheGameLogic->isInShellGame();
		if (inMatch)
		{
			directorRecordSawMatch = TRUE;
		}
		else if (directorRecordSawMatch)
		{
			DEBUG_LOG(("-directorrecord: the match is over, quitting\n"));
			if (scouting)
				TheObserverCamera.finishScout();
			TheGameEngine->setQuitting( TRUE );
			return;
		}
	}

	if (!unattended || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return;

	static UnsignedInt runStartTime = 0;
	static UnsignedInt runStartFrame = 0;
	static Int peakUnits[ MAX_PLAYER_COUNT ];
	if (runStartTime == 0)
	{
		runStartTime = Clock_Milliseconds();
		runStartFrame = TheGameLogic->getFrame();
		for( Int i = 0; i < MAX_PLAYER_COUNT; ++i )
			peakUnits[ i ] = 0;
		// the shell map and the load did their own pathing; the run's numbers start here
		Pathfinder::resetMatchProfile();
		// and -tracemove with no id picks its unit out of the match, not out of the shell map
		AIUpdate_resetMoveTrace();
		if (TheGlobalData->m_headless && TheGlobalData->m_videoEndFrame > 0)
			DEBUG_LOG(("-video: -headless draws nothing, so there is no video to record\n"));
	}

	const UnsignedInt frame = TheGameLogic->getFrame();

	// -directorrecord's scouting pass: a headless run of the same match counting its fights
	if (scouting)
		TheObserverCamera.scout();

	/* -screenshot <n>: hand the renderer a shot request as the run passes frame n. W3DDisplay only
		 sets a pending flag here and writes the file out of the back buffer on its next draw, so this
		 does something only in a run that is drawing - -autoskirmish without -headless. It is the
		 only way to see what a renderer change did without somebody sitting in front of the machine,
		 which is what half the remaining graphics work needs. The file lands next to the save games
		 as sshotNNN.bmp. */
	static UnsignedInt screenShotRequestedOn = 0;
	if (TheGlobalData->m_screenShotFrame > 0 && screenShotRequestedOn == 0 &&
			frame >= (UnsignedInt)TheGlobalData->m_screenShotFrame)
	{
		screenShotRequestedOn = frame;
		if (TheGlobalData->m_headless)
		{
			DEBUG_LOG(("-screenshot: -headless draws nothing, so there is no picture to save\n"));
		}
		else if (TheDisplay != NULL)
		{
			TheDisplay->takeScreenShot();
			DEBUG_LOG(("-screenshot: asked for one at frame %d\n", frame));
		}
	}

	// (G50) room test 61:9's match: the watcher's list and the standings scrolled, a picture after each step
	SkirmishLobbyTest_matchUpdate( frame );

	/* The frame times start a second in, not at frame 0.  The first counted pass carries the tail
		 of the map load and came out at two full seconds, which then *is* the worst frame of the
		 match and buries the 60ms hitch that somebody could actually do something about. */
	if( !theFrameTimesStarted && frame > runStartFrame + LOGICFRAMES_PER_SECOND
			&& frame > TheGlobalData->m_noDraw + LOGICFRAMES_PER_SECOND )		// -jumpToFrame counts from its first drawn second
		startFrameTimeStats();

	/* The biggest army each side ever fielded, sampled once a second.  The end-of-match counts are
		 cumulative and cannot tell an AI that massed and traded evenly from one that trickled units
		 out and lost them one at a time.  Once a second is one walk of each player's object list per
		 second, which is nothing next to the logic frame it rides on. */
	if ((frame % LOGICFRAMES_PER_SECOND) == 0)
	{
		KindOfMaskType nothing;
		nothing.clear();
		for( Int i = 0; i < ThePlayerList->getPlayerCount() && i < MAX_PLAYER_COUNT; ++i )
		{
			Player *p = ThePlayerList->getNthPlayer( i );
			if (!p->isPlayableSide() || p->isPlayerObserver())
				continue;
			Int units = p->countObjects( MAKE_KINDOF_MASK( KINDOF_INFANTRY ), nothing ) +
									p->countObjects( MAKE_KINDOF_MASK( KINDOF_VEHICLE ), nothing ) +
									p->countObjects( MAKE_KINDOF_MASK( KINDOF_AIRCRAFT ), nothing );
			if (units > peakUnits[ i ])
				peakUnits[ i ] = units;
		}
	}

	/* A -video range that runs up to or past -maxframes keeps the run alive until its last picture is
		 drawn, which happens on the pass after the logic reaches that frame. */
	Int maxGameFrames = TheGlobalData->m_maxGameFrames;
	if (maxGameFrames > 0 && !TheGlobalData->m_headless && !TheGlobalData->m_directorRecord
			&& TheGlobalData->m_videoEndFrame >= maxGameFrames)
		maxGameFrames = TheGlobalData->m_videoEndFrame + 1;
	if (maxGameFrames > 0)
		maxGameFrames += frameLimitOvershoot();		// a test's overshoot: 0 for every real run

	const char *why = GameEngine_headlessRunResult( frame, TheVictoryConditions->getEndFrame(),
																									maxGameFrames );
	if (why == NULL)
		return;

	/* -directorrecord films on past the decision, so the last player's defeat and the winner's banner
		 are in the movie: it used to stop on the frame the last card fell.  Not past the game's own end,
		 though: the multiplayer scripts' end timer clears the match FRAMES_TO_SHOW_WIN_LOSE_MESSAGE (120)
		 frames after it is decided and drops to the shell, which would leave without these lines.  The
		 decision's own CRC is logged on its frame, the one the scouting pass closed on. */
	static UnsignedInt filmDecidedOn = 0;
	const UnsignedInt FILM_PAST_DECISION_FRAMES = ConvertRetailFrames( 105u );
	if (TheGlobalData->m_directorRecord && strcmp( why, "decided" ) == 0)
	{
		if (filmDecidedOn == 0)
		{
			filmDecidedOn = frame;
			DEBUG_LOG(("-directorrecord: decided on frame %d, CRC 0x%08X, filming %u frames more\n", frame,
								 TheGameLogic->getCRC( CRC_RECALC ), FILM_PAST_DECISION_FRAMES));
		}
		if (frame < filmDecidedOn + FILM_PAST_DECISION_FRAMES)
			return;
	}

	const UnsignedInt wallMs = Clock_Milliseconds() - runStartTime;
	const Real logicFps = wallMs ? (Real)(frame - runStartFrame) * 1000.0f / (Real)wallMs : 0.0f;

	DEBUG_LOG(("HEADLESS RESULT: %s on frame %d (%d frames in %.1fs wall, %.0f logic fps, %.1fx real time)\n",
						 why, frame,
						 frame - runStartFrame, wallMs / 1000.0f, logicFps,
						 logicFps / (Real)TheGameEngine->getFramesPerSecondLimit()));
	//
	// Client bookkeeping an unattended run still has to do: nothing draws, so nothing was retiring
	// particle systems and the count climbed all run (see GameClient::update).  Print it, because a
	// number that is supposed to stay flat is only worth anything if somebody would notice it move.
	//
	DEBUG_LOG(("HEADLESS PARTICLES: %d systems, %d particles\n",
						 TheParticleSystemManager ? TheParticleSystemManager->getParticleSystemCount() : -1,
						 TheParticleSystemManager ? TheParticleSystemManager->getParticleCount() : -1));

	/* The state of every object in the world, in one number, at the frame the run stopped.  Every
		 movement change in PATHFINDING-PLAN.md edits GameLogic, and a change that plays beautifully
		 and desyncs multiplayer is a change that has to be found before it ships, not after somebody
		 fails to join.  Record a fixed-seed match, play its replay back, compare this line: same
		 frame and same CRC means the replay took the same path through the logic, which is the same
		 property a second machine in a network game needs.  One walk of the object list, once, at
		 the end of a run nobody is watching.

		 It is deliberately the recalculated CRC and not the cached one - the cached value is only
		 refreshed on frames a network game asks for it, and a skirmish never asks. */
	DEBUG_LOG(("HEADLESS CRC: 0x%08X at frame %d\n", TheGameLogic->getCRC( CRC_RECALC ), frame));

	// What the pathfinder did over the whole match, not just the one frame that ran over budget.
	// A pathing change is argued with these: search count and time say what it cost, `nopath` and
	// `outofcells` say whether it broke anything, `blocked`/`stuck` say whether it actually
	// reduced the traffic jams it was supposed to reduce.
	DEBUG_LOG(("HEADLESS PATHFIND: %s\n", Pathfinder::getMatchProfileReport()));

	/* And under -scenario, how much of the file actually happened.  A scenario whose spawns all
		 failed still plays a match and still writes every number below it, so the run has to say out
		 loud how many orders it managed rather than leaving that to be inferred from the frame time. */
	if (!TheGlobalData->m_scenarioFile.isEmpty())
	{
		DEBUG_LOG(("HEADLESS SCENARIO: %s\n", ScenarioDrill_report()));
		ScenarioDrill_logArrivals();
	}

	/* Stability, which is a different question from speed and is answered by the tail rather than
		 by the average.  These two lines are the ones a stutter complaint is argued with. */
	reportFrameTimeStats();

	/* THREADING-ROADMAP.md 3.1's safety net: "no allocation inside a job" is a rule, and a rule
		 nothing checks is a comment.  allocs must read 0 - anything else means a job took the one
		 global pool lock and serialized the fork it was supposed to spread. */
	DEBUG_LOG(("HEADLESS JOBS: %d worker threads, %d allocations from a job\n",
						 JobSystem::workerCount(), JobSystem::workerAllocationCount()));

	// LOGIC-THREAD.md phase 1: the handoff cost, and the client calls phase 2 has to take off the tick.
	LogicThread::report();

	// THREADING-ROADMAP.md section 0 step 3.  Only a PERF_TIMERS build has anything to say here.
#ifdef PERF_TIMERS
	PerfGather::dumpSummary();
#endif

	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		// The list also carries the civilian and neutral slots and, with -observer, the camera the
		// run is watched from.  None of them plays, so none of them has a result worth a line.
		if (!p->isPlayableSide() || p->isPlayerObserver())
			continue;

		// The lobby seat and its -teams block, so a batch can add a team's result up without guessing
		// which player index came from which slot.  A player no slot built has neither.
		const Int slot = ThePlayerList->getSlotIndex( i );
		const Int team = (slot >= 0 && TheGameInfo) ? TheGameInfo->getConstSlot( slot )->getTeamNumber() : -1;

		ScoreKeeper *score = p->getScoreKeeper();
		DEBUG_LOG(("HEADLESS PLAYER %d '%s': %s | score %d | money %d earned %d spent | units %d built %d lost %d killed peak %d | buildings %d built %d lost | slot %d team %d\n",
							 i, WideCharAsUtf8( p->getPlayerDisplayName().str() ).str(),
							 TheVictoryConditions->hasAchievedVictory(p) ? "WON" :
								 (TheVictoryConditions->hasSinglePlayerBeenDefeated(p) ? "eliminated" : "alive"),
							 score->calculateScore(),
							 score->getTotalMoneyEarned(), score->getTotalMoneySpent(),
							 score->getTotalUnitsBuilt(), score->getTotalUnitsLost(), score->getTotalUnitsDestroyed(),
							 peakUnits[ i ],
							 score->getTotalBuildingsBuilt(), score->getTotalBuildingsLost(),
							 slot, team));
		// the exchange in money, on a line of its own so the PLAYER line's readers keep matching it
		DEBUG_LOG(("HEADLESS VALUE %d: units worth %d lost, %d killed\n", i,
							 score->getUnitValueLost(), score->getUnitValueDestroyed()));
		// the bank as it stands.  Starting money plus earned minus spent is not it: the score keeper's
		// spent counts buildings and upgrades and never a unit, and that sum read a Hard AI ending on
		// under 2,000 as one sitting on 52,000
		DEBUG_LOG(("HEADLESS BANK %d: %d in the bank\n", i, p->getMoney()->countMoney()));
		if (p->isSkirmishAIPlayer())
			p->logAIPersonaSummary();
	}

	/* The score screen's graphs as numbers, for whatever reads a match afterwards (the Bot Cup's
		 overlays): every sample, every player's build order and every event, one line each, the
		 player being the list index the PLAYER lines use.  The display name runs to the line's end. */
	static const char *const MATCH_EVENT_WORDS[ MATCH_EVENT_TYPE_COUNT ] = { "built", "fired", "power", "rank" };
	for( Int i = 0; i < MAX_PLAYER_COUNT; ++i )
	{
		if (!TheMatchHistory.wasSampled( i ))
			continue;
		for( Int sample = 0; sample < TheMatchHistory.getSampleCount(); ++sample )
			DEBUG_LOG(("HEADLESS HISTORY SAMPLE %d %u %d %d %d %d %d %d\n", i, TheMatchHistory.getSampleFrame( sample ),
								 TheMatchHistory.getValue( sample, i, MATCH_SERIES_EARNED ), TheMatchHistory.getValue( sample, i, MATCH_SERIES_BANK ),
								 TheMatchHistory.getValue( sample, i, MATCH_SERIES_ARMY ), TheMatchHistory.getValue( sample, i, MATCH_SERIES_BUILDINGS ),
								 TheMatchHistory.getValue( sample, i, MATCH_SERIES_POWER ), TheMatchHistory.getValue( sample, i, MATCH_SERIES_LOST )));
		const std::vector< MatchBuild > &builds = TheMatchHistory.getBuilds( i );
		for( size_t build = 0; build < builds.size(); ++build )
		{
			AsciiString shown;
			shown.translate( builds[ build ].thing->getDisplayName() );
			DEBUG_LOG(("HEADLESS HISTORY BUILD %d %u %s %s\n", i, builds[ build ].frame, builds[ build ].thing->getName().str(), shown.str()));
		}
	}
	const std::vector< MatchEvent > &events = TheMatchHistory.getEvents();
	for( size_t event = 0; event < events.size(); ++event )
	{
		const MatchEvent &e = events[ event ];
		if (TheMatchHistory.wasSampled( e.player ))
			DEBUG_LOG(("HEADLESS HISTORY EVENT %d %u %s %s %d\n", e.player, e.frame, MATCH_EVENT_WORDS[ e.type ],
								 e.thing ? e.thing->getName().str() : "-", e.rank));
	}

	if (scouting)
		TheObserverCamera.finishScout();

	/* Tear the match down the way the benchmark timer does, so the replay of the run is closed and
		 written rather than left half-flushed by the process going away. */
	if (TheRecorder->getMode() == RECORDERMODETYPE_RECORD)
		TheRecorder->stopRecording();
	/* And without the score screen.  Nobody is sitting in front of an unattended run to read one,
		 and building it crashes the teardown: clearGameData pushes Menus/ScoreScreen.wnd, whose init
		 walks the players and calls TheGameInfo->isSandbox(), and TheGameInfo is gone by then. The
		 crash lands after every HEADLESS line is written, so the numbers of a run were never wrong -
		 the process just died on its way out and handed a script exit code 1 either way. */
	TheGameLogic->clearGameData( FALSE );
	TheGameEngine->setQuitting( TRUE );
}

Bool InGameUI_replayProfileHoldsLogic( void );		// (Multi-Core 18) InGameUI.cpp

/* The pacer's debt, and the pass's plan when planOverlappedTick asked for it in front of the draw. */
static Real s_logicAccumMs = 0.0f;
static Bool s_passPlanned = FALSE;
/* (G521, 2026-12-24) The network's clock as it stood when the pass was planned: when the next tick is due, and how long one lasts.  Kept here, as the
	 tick beside the pictures may end the match and take the network with it. */
static Int64 s_networkNextTickTicks = 0;
static Real s_networkMsPerTick = 0.0f;
static GameEngine::LogicPassPlan s_passPlan;
static Bool s_passWasFast = FALSE;		///< the last pass ran a logic frame a pass (headless, -turbo, fast-forward, -video): no picture cap
static UnsignedInt s_frameBeforeOverlap = 0;
static UnsignedInt s_planTimeMs = 0;		///< when the pacer last spent the time since the one before
static Int64 s_planTimeTicks = 0;				///< the same moment on the fine clock, for smooth motion

/* R1, smooth motion: the blend runs from the moment the pass's last tick was due, the pacer's plan time
	 less the debt it still holds.  Stamped when the ticks finished, as it was, a late-game tick of 2 to
	 12 ms moved the stamp by its own length and the picture jumped back and forth by up to 0.6 of a
	 tick.  A network game holds no debt, so its stamp is the plan time, and its ticks come at the
	 network's rate.  Fast mode runs one tick a pass however long it takes: no tick length to blend over. */
static void noteLogicTickDue( Int logicFps, Bool fastMode, Bool networkPaced )
{
	Real msPerTick = 0.0f;
	if (networkPaced)
	{
		// the frame that just ran may have ended the match and taken the network with it
		const UnsignedInt rate = TheNetwork != NULL ? TheNetwork->getFrameRate() : 0;
		msPerTick = rate > 0 ? 1000.0f / (Real)rate : 0.0f;
	}
	else if (logicFps > 0 && !fastMode)
		msPerTick = 1000.0f / (Real)logicFps;
	s_msPerLogicTick = msPerTick;
	s_lastTickDueTicks = s_planTimeTicks - (Int64)( (double)s_logicAccumMs * (double)Clock_Ticks_Per_Second() / 1000.0 );
	// (G521) the network has its own debt: the plan came up to a picture's length after the tick was due, now more, now less
	if (networkPaced && TheNetwork != NULL && TheNetwork->getFrameDueTicks() != 0)
		s_lastTickDueTicks = TheNetwork->getFrameDueTicks();
}

Bool TheMenuCurtainDown = FALSE;		///< (G407) W3DDisplay.cpp draws the menu's first pictures, and none of them is shown

void GameEngine::planLogicPass( LogicPassPlan &plan )
{
	// Fast-forward modes run a logic frame on every call; otherwise logic ticks at
	// m_maxFPS Hz of wall clock, however fast the client/renderer above is running.
#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
	Bool fastMode = TheGlobalData->m_TiVOFastMode;
#else
	Bool fastMode = TheGlobalData->m_TiVOFastMode && TheGameLogic->isInReplayGame();
#endif
	fastMode = fastMode || TheTacticalView->getTimeMultiplier() > 1 || TheScriptEngine->isTimeFast();

	/* -headless has no picture to pace the tick against and nobody watching it go by, so it runs
		 a logic frame every pass and the match plays out as fast as the machine manages.  Same
		 branch as fast-forward, different reason: this one is not a cheat, it is the whole point
		 of an unattended run. */
	fastMode = fastMode || TheGlobalData->m_headless;

	/* -jumpToFrame n: undrawn and as fast as the machine goes up to frame n, then paced.  EA's loop
		 ran a tick a pass anyway; paced on the wall clock, jumping to minute 24 took 24 minutes. */
	fastMode = fastMode || TheGlobalData->m_noDraw > TheGameLogic->getFrame();

	/* -turbo: the same for a run that draws, unless a network owns the clock.  A -wav recording does
		 not: its mix moves with the logic frames, not the wall clock (updateSoundCapture).  The five seconds before a -screenshot run at the real rate.  Taken straight out of
		 fast-forward, a shot differed from its own repeat on 5.6% of the pixels; settled first, on
		 0.01%, where two paced runs differ on 0.1%. */
	const Int TURBO_SETTLE_FRAMES = 5 * LOGICFRAMES_PER_SECOND;
	const Int turboFrame = (Int)TheGameLogic->getFrame();
	const Bool turboSettling = TheGlobalData->m_screenShotFrame > 0
		&& turboFrame + TURBO_SETTLE_FRAMES >= TheGlobalData->m_screenShotFrame
		&& turboFrame <= TheGlobalData->m_screenShotFrame;
	fastMode = fastMode || ( TheGlobalData->m_turbo && !turboSettling && TheNetwork == NULL );

	/* -video: one logic frame a pass across the range being recorded, so the draw in front of each
		 logic frame is the one picture of it.  Paced by the wall clock, a pass that fell behind would
		 run two logic frames back to back and the video would jump over one. */
	fastMode = fastMode || isVideoPass();

	static UnsignedInt prevLogicTime = Clock_Milliseconds();
	UnsignedInt now = Clock_Milliseconds();
	Real elapsedMs = (Real)(now - prevLogicTime);
	prevLogicTime = now;
	s_planTimeMs = now;
	s_planTimeTicks = Clock_Ticks();

	Bool logicMayRun =
			((TheNetwork == NULL && !TheGameLogic->isGamePaused()) || (TheNetwork && TheNetwork->isFrameDataReady()));
	// (Multi-Core 18) a replay profile's screenshot holds the tick on its frame, like a pause (InGameUI.cpp)
	if (TheNetwork == NULL && InGameUI_replayProfileHoldsLogic())
		logicMayRun = FALSE;
	// 2026-12-01: and a watched replay on a quick save's frame, until it has been checked (QuickSaves.h)
	if (TheNetwork == NULL && QuickSaves_holdsLogic())
		logicMayRun = FALSE;
	// 2026-12-11 (G31): and a match's intro film, until it is over (GameLogic.cpp, startIntroFilm)
	extern Bool GameLogic_introFilmHoldsLogic( void );
	if (TheNetwork == NULL && GameLogic_introFilmHoldsLogic())
		logicMayRun = FALSE;
	// (G407) and the menu's map, until what its opening flight shows has been drawn once, unseen (W3DDisplay.cpp)
	if (TheNetwork == NULL && TheMenuCurtainDown)
		logicMayRun = FALSE;

	Bool logicFrameDue;
	Bool mayCatchUp = FALSE;
	const Bool networkPaced = TheNetwork != NULL && TheNetwork->isPacingLogicFrames();
	if (networkPaced)
	{
		// A network game already has a clock: Network::timeForNewFrame() paces the tick against
		// the negotiated frame rate and only then publishes the frame's commands.  Gating a
		// second time here against m_maxFPS beats two independent clocks against each other -
		// a frame needs both to say yes, so the effective rate settles *below* either one and
		// drifts, which is a systematic multiplayer-only slowdown.  Let the network own it and
		// keep the accumulator clean for when the game drops back to single player.
		//
		// It owns the debt as well.  Each logic frame this machine manages a second is what it
		// reports to the room, and the room runs at the slowest report, so a pass that ran one
		// logic frame per picture made a slow graphics card everybody's frame rate: 60ms of
		// drawing on one of two machines held both at 15 logic frames a second.  This one runs
		// ahead in this machine's own simulation by as many frames as the network has ready
		// and due, and headless is here too, since the network paces it all the same.
		s_logicAccumMs = 0.0f;
		logicFrameDue = TRUE;
		mayCatchUp = TRUE;
		const UnsignedInt rate = TheNetwork->getFrameRate();
		s_networkMsPerTick = rate > 0 ? 1000.0f / (Real)rate : 0.0f;
		s_networkNextTickTicks = TheNetwork->getNextFrameTicks();
	}
	else if (fastMode)
	{
		s_logicAccumMs = 0.0f;
		// -recordfps: a recorded frame is drawn as many times as it has pictures, the logic waiting
		// for the last of them.  A paused game draws its last picture again
		if (logicMayRun)
			s_videoPicture = (s_videoPicture + 1) % GameEngine_videoPictures();
		logicFrameDue = s_videoPicture == 0;
	}
	else
	{
		logicFrameDue = GameEngine_isLogicFrameDue(s_logicAccumMs, elapsedMs, m_maxFPS);
		// Fast mode means exactly one logic frame per call, by its own definition.
		mayCatchUp = (m_maxFPS > 0);
	}

	if (!logicMayRun)
	{
		// A paused game, or one waiting on the network, is not falling behind - it is stopped.
		// Drop the debt so resuming does not open with a catch-up burst.
		s_logicAccumMs = 0.0f;
	}

	plan.fastMode = fastMode;
	plan.mayRun = logicMayRun;
	plan.due = logicFrameDue;
	plan.mayCatchUp = mayCatchUp;
	plan.networkPaced = networkPaced;
}

/* LOGIC-THREAD.md phase 3, step 3b.  The pass that overlaps: the client update up to the draw, then
	 here the message stream and the pacer, which a pass that does not overlap runs after the client
	 update; then the draw's sync point, and the tick goes to the logic thread as the overlap window
	 opens (LogicThread::OverlapWindow).  A network game keeps its own order (phase 5), the network's
	 update between the message stream and the pacer that asks it whether a frame is ready, and the
	 catch-up ticks after the draw stay serialised with both in front of each.  A -video pass stays out:
	 planned here, the pacer moved the -recordfps picture on in front of the draw, and the picture that
	 should have opened the next frame was drawn on the old one, numbered as a picture already taken and
	 dropped: one picture of every recorded frame, half of them at -recordfps 120.  A tick beside the
	 draw would move the frame the picture is numbered by while it is drawn. */
Bool GameEngine::planOverlappedTick( void )
{
	if (!TheGameLogic->isInGame() || TheGameLogic->isInShellGame()
			|| TheGameLogic->isLoadingMap() || isVideoPass())
		return FALSE;
#ifdef DEBUG_CRC
	// VERIFY_CRC's two CRCs stand round the client update, and a tick beside its draw would be inside them
	if (g_verifyClientCRC)
		return FALSE;
#endif

	TheMessageStream->propagateMessages();
	// Alt-F4's instant quit clears the game from inside the message stream, the network with it
	if (!TheGameLogic->isInGame())
		return FALSE;
	if (TheNetwork != NULL)
		TheNetwork->UPDATE();
	planLogicPass( s_passPlan );
	s_passPlanned = TRUE;
	s_frameBeforeOverlap = TheGameLogic->getFrame();
	return s_passPlan.mayRun && s_passPlan.due;
}

/* The pacer's next tick is due once its debt and the time since it last looked make a whole tick:
	 GameEngine_isLogicFrameDue, asked without spending anything. */
Real GameEngine::msUntilNextTickDue( void )
{
	if (!s_passPlanned || s_passPlan.fastMode)
		return 0.0f;
	if (s_passPlan.networkPaced)
		return (Real)( (double)( s_networkNextTickTicks - Clock_Ticks() ) * 1000.0 / (double)Clock_Ticks_Per_Second() );
	if (m_maxFPS <= 0)
		return 0.0f;
	return 1000.0f / m_maxFPS - s_logicAccumMs - (Real)( Clock_Milliseconds() - s_planTimeMs );
}

Bool GameEngine::isPassPacedByClock( void )
{
	/* (G521) A network match has a clock too, and until now it did not count here.  So the main thread stood still beside every one of its ticks, as
		 long as the tick took: with 98 computers at minute four 11 ms, and 17 later on, thirty times a second. */
	return s_passPlanned && !s_passPlan.fastMode && msPerTick() > 0.0f;
}

Real GameEngine::msPerTick( void )
{
	if (s_passPlanned && s_passPlan.networkPaced)
		return s_networkMsPerTick;
	return m_maxFPS > 0 ? 1000.0f / (Real)m_maxFPS : 0.0f;
}

Real GameEngine_msSincePassStart( void )
{
	const Int64 now = Clock_Ticks();
	return engineElapsedMS( thePassStart, now );
}

#ifdef DEBUG_LOGGING
/* (G286) A step of the game that runs behind the picture holds the main thread for all of it: the longest pictures are those.  A line
	 every ten seconds that had one: how many, how old the pass was, how long its step beside the picture had taken, and the debt. */
static void noteStepBehindPicture( Bool behindOneBeside, Real passMS, Real besideMS, Real behindMS )
{
	static UnsignedInt s_told = 0, s_steps = 0, s_alone = 0;
	static double s_pass = 0.0, s_beside = 0.0, s_behind = 0.0, s_debt = 0.0;
	static Real s_longestPass = 0.0f;
	++s_steps;
	if (!behindOneBeside)
		++s_alone;
	s_pass += passMS;
	s_beside += besideMS;
	s_behind += behindMS;
	s_debt += s_logicAccumMs;
	if (passMS > s_longestPass)
		s_longestPass = passMS;
	const UnsignedInt now = Clock_Milliseconds();
	if (now - s_told < 10000)
		return;
	DEBUG_LOG(( "STEPS BEHIND A PICTURE frame %u: %u since the last line, %u of them in a pass with none beside its picture; the pass %.1f ms old (%.1f at most), its step beside the picture %.1f ms, the one behind it %.1f ms, the debt left %.1f ms\n",
		TheGameLogic->getFrame(), s_steps, s_alone, s_pass / s_steps, s_longestPass, s_beside / s_steps, s_behind / s_steps, s_debt / s_steps ));
	s_told = now;
	s_steps = s_alone = 0;
	s_pass = s_beside = s_behind = s_debt = 0.0;
	s_longestPass = 0.0f;
}
#endif

void GameEngine::update( void )
{
	USE_PERF_TIMER(GameEngine_update)
	sampleLogicRate();
	// (2026-12-19) a handed-over match or replay under way: the next menu hands back
	if( theEngineHandOverFile.isNotEmpty() && !theEngineHandOverStarted && TheGameLogic != NULL
		&& TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
		GameEngine_engineHandOverInGame();
	{
#ifdef DEBUG_LOGGING
		static Int fpsFrames = 0;
		static Real fpsClientTotal = 0.0f, fpsClientMax = 0.0f;
		static Real fpsLogicTotal = 0.0f, fpsLogicMax = 0.0f;
		static Int fpsLogicTicks = 0, fpsCatchupPasses = 0, fpsNoTickPasses = 0;
		static Real fpsNoTickClientTotal = 0.0f;
		static UnsignedInt fpsWindowStart = Clock_Milliseconds();
		static Real fpsRadarTotal = 0.0f, fpsAudioTotal = 0.0f, fpsDrawTotal = 0.0f, fpsDrawMax = 0.0f;
		static Real fpsSceneTotal = 0.0f, fpsUITotal = 0.0f, fpsPostTotal = 0.0f, fpsWinTotal = 0.0f;
		static Real fpsShadowTotal = 0.0f, fpsFillTotal = 0.0f, fpsTranslucentTotal = 0.0f;
		static Real fpsPostChainTotal = 0.0f, fpsIconTotal = 0.0f;
		static Real fpsSortTotal = 0.0f, fpsCopyTotal = 0.0f, fpsSortDrawTotal = 0.0f;
		static Int fpsCasterTotal = 0;
		static UnsignedInt fpsShadowDrawTotal = 0, fpsSceneDrawTotal = 0, fpsTranslucentDrawTotal = 0;
		static UnsignedInt fpsSortEntryTotal = 0, fpsOnScreenTotal = 0;
		Int64 tClientStart, tClientEnd, tLogicStart, tLogicEnd, tRadarEnd, tAudioEnd;
		Real clientMS = 0.0f, logicMS = 0.0f, radarMS = 0.0f, audioMS = 0.0f;
		Int logicTicks = 0;
		TheClientDrawMS = TheSceneDrawMS = TheUIDrawMS = TheUIPostDrawMS = TheWindowRepaintMS = 0.0f;
		TheOverlapWindowMS = 0.0f;
		TheParticleUpdateMS = TheParticleFillMS = TheTranslucentMS = 0.0f;
		TheTranslucentDraws = TheSortingPolygonsRefused = TheParticlesPastGroupLimit = 0;
		TheShadowMapMS = ThePostChainMS = TheIconDrawMS = 0.0f;
		TheSortingSortMS = TheSortingCopyMS = TheSortingDrawMS = 0.0f;
		TheSortingEntries = 0;
		TheSceneVisibilityMS = TheSceneFrameUpdateMS = TheSceneTerrainMS = TheSceneObjectsMS = TheSceneFlushMS = 0.0f;	// (Multi-Core 14b)
		TheSceneVisibleObjects = 0;
		TheInstancedDraws = TheInstancedMeshes = TheInstancedFallbacks = 0;		// (Multi-Core 15)
		SortingRenderer_PacketDraws = 0;		// (Multi-Core 19)
		SortingRenderer_DeferredBatches = SortingRenderer_BatchesDrawnHere = 0;		// (Multi-Core 23)
		SortingRenderer_DeferredRunsDrawn = SortingRenderer_DeferredLists = 0;
		TheWalkPlanned = TheWalkObjects = 0;		// (Multi-Core 29)
		TheMeshCategoryRenders = TheMeshTasksSingle = TheMeshTasksSorted = TheMeshTasksOverride = TheRender2DDraws = 0;	// (2026-11-25)
		TheSingleNoInstancing = TheSingleBlended = TheSingleAlone = TheSingleMeshKind = TheSingleUniquePiece = TheSingleUniqueLight = 0;
		TheOverrideFade = TheOverrideMaterial = TheTextSentenceRenders = 0;
		TheD3D9TransformSets = TheD3D9TransformGets = TheD3D9ViewportSets = 0;
		TheBatch2DFlushes = TheBatch2DUntextured = TheBatch2DVertices = 0;
		memset( TheNoInstancingWhy, 0, sizeof( TheNoInstancingWhy ) );		// (G99d)
		memset( TheNoInstancingByFlush, 0, sizeof( TheNoInstancingByFlush ) );
		memset( TheInstancedByFlush, 0, sizeof( TheInstancedByFlush ) );
		memset( TheSinglesByFlush, 0, sizeof( TheSinglesByFlush ) );
		TheFlushesThisPicture = 0;
		TheSkinRunDraws = TheSkinRunMeshes = 0;		// (G99a)
		TheInstancedGroupMS = TheInstancedProductMS = 0.0f;
		TheShadowMapCasters = 0;
		TheShadowMapDraws = TheSceneDrawCalls = 0;
		theShadowNotedMS = 0.0f;
		theShadowNotedCasters = 0;
		theShadowNotedDraws = 0;
		tClientStart = Clock_Ticks();
#endif

		{

			// VERIFY CRC needs to be in this code block.  Please to not pull TheGameLogic->update() inside this block.
			VERIFY_CRC

			TheRadar->UPDATE();
#ifdef DEBUG_LOGGING
			tRadarEnd = Clock_Ticks();
			GameEngine_markPass( "radar" );
#endif

			/// @todo Move audio init, update, etc, into GameClient update

			TheAudio->UPDATE();
#ifdef DEBUG_LOGGING
			tAudioEnd = Clock_Ticks();
			GameEngine_markPass( "audio" );
#endif
			TheGameClient->UPDATE();
#ifdef DEBUG_LOGGING
			GameEngine_markPass( "client" );
#endif
			if (TheGlobalData->m_drawDelayMS > 0)
			{
				// The jitter is the performance counter's low bits: client side, and no random stream
				// either half of the game draws from is touched.
				Int64 now;
				now = Clock_Ticks();
				const Int jitter = TheGlobalData->m_drawDelayJitterMS > 0
					? (Int)( now % ( TheGlobalData->m_drawDelayJitterMS + 1 ) ) : 0;
				sleepMilliseconds( TheGlobalData->m_drawDelayMS + jitter );
			}
			/* A network frame that comes due during a short draw waits for the next pass's sync point, a
				 millisecond away, and runs beside the next render.  One that comes due during a long draw
				 is asked for now: left to the next pass, this pass ran no frame at all, the rate this
				 machine reports fell, and a seat drawing 130 ms took the room from 22 frames a second to 14. */
			if (s_passPlanned && TheNetwork != NULL && !(s_passPlan.mayRun && s_passPlan.due)
					&& Clock_Milliseconds() - s_planTimeMs > 1000u / TheNetwork->getFrameRate())
				s_passPlanned = FALSE;
			// planOverlappedTick ran these two in front of the draw on a pass that may overlap
			if (!s_passPlanned)
				TheMessageStream->propagateMessages();

#ifdef ZH_ONLINE
			OnlineBridge_Tick();
#endif

			if (TheNetwork != NULL && !s_passPlanned)
			{
				TheNetwork->UPDATE();
			}

			TheCDManager->UPDATE();

			// Reads the command bar and the local player, writes a keyboard frame
			// for the Chroma worker to pick up.  Client only, never touches logic.
			updateChromaKeyboard();
#ifdef DEBUG_LOGGING
			GameEngine_markPass( "messages+network" );
#endif
		}
#ifdef DEBUG_LOGGING
		tClientEnd = Clock_Ticks();
		clientMS = engineElapsedMS( tClientStart, tClientEnd );
		radarMS = engineElapsedMS( tClientStart, tRadarEnd );
		audioMS = engineElapsedMS( tRadarEnd, tAudioEnd );
#endif


		// the pacer, asked once a pass: here, or in front of the draw by planOverlappedTick
		LogicPassPlan plan;
		if (s_passPlanned)
			plan = s_passPlan;
		else
			planLogicPass( plan );
		s_passPlanned = FALSE;
		const Bool fastMode = plan.fastMode;
		s_passWasFast = fastMode;
		const Bool networkPaced = plan.networkPaced;
		const Bool mayCatchUp = plan.mayCatchUp;
		// LOGIC-THREAD.md phase 3, step 3b: this pass's first tick ran beside the render and was flushed
		// at the end of the draw
		const Bool overlapped = LogicThread::takeOverlappedTick();

		if (plan.mayRun && plan.due)
		{
#ifdef DEBUG_LOGGING
			tLogicStart = Clock_Ticks();
#endif
			// Pay off the wall clock's debt.  Every pass after the first is a logic frame this call
			// already owes, and it runs without a client pass in front of it: a render frame is what
			// gets dropped so that game speed stays put when the frame rate does not.  Both the loop
			// count and the pacer's own accumulator cap stop at LOGIC_CATCHUP_MAX_FRAMES, so a logic
			// frame that is itself over budget cannot pull the loop into a spiral.
			Int logicTicksThisPass = 0;
			const Int maxTicksThisPass = GameEngine_logicCatchupMaxFrames( m_maxFPS );
			/* Bounded by the clock as well as by the count - see LOGIC_CATCHUP_BUDGET_MS.  Three
				 25ms ticks back to back with no picture in between is the 113ms freeze; one of them
				 plus the render is a dropped frame nobody files a bug about. */
			Int64 tCatchupStart, tCatchupNow;
			tCatchupStart = Clock_Ticks();
			/* The tick beside the render spends the budget like one run here.  Left out, a match behind
				 its clock ran one more tick a pass at 1 than at 0, all of them in series after the picture:
				 3.3 against 2.3 ticks, a frame 3 ms longer on average and 5 ms at p99.9. */
			Real tickBesideRenderMS = 0.0f, waitForTickMS = 0.0f;
			if (overlapped)
				LogicThread::takeOverlapTimes( tickBesideRenderMS, waitForTickMS );
			const UnsignedInt frameBeforeTicks = overlapped ? s_frameBeforeOverlap : TheGameLogic->getFrame();
			Real lastTickMS = tickBesideRenderMS;
			/* (G89a) what the card takes a frame, and what this pass did itself before the loop: its time less its waits
				 for the card (the swap chain's queue, the present) */
			static Int s_catchupBesideCard = -1;
			if (s_catchupBesideCard < 0)
			{
				extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
				std::vector< UnsignedInt > values;
				s_catchupBesideCard = (GameLogic_autoTestCode( 96, &values ) && !values.empty() && values.back() == 0) ? 0 : 1;
			}
			const Real gpuFrameMS = s_catchupBesideCard ? Direct3D11_Recent_Gpu_Frame_Ms() : 0.0f;
			const Real passWorkMS = engineElapsedMS( thePassStart, tCatchupStart ) - Direct3D11_Take_Gpu_Wait_Ms();
			Bool nextTickBesideCard = FALSE;
			for( ;; )
			{
				// TheGameLogic->UPDATE(), on the logic thread at -logicthread 1; the first of an overlapped
				// pass has run already, beside the render
				if (logicTicksThisPass > 0 || !overlapped)
				{
					if (nextTickBesideCard)
						++TheCatchupBesideCardTicks;		// (G89a)
					Int64 tTickStart, tTickEnd;
					tTickStart = Clock_Ticks();
					LogicThread::runTick();
					tTickEnd = Clock_Ticks();
					lastTickMS = engineElapsedMS( tTickStart, tTickEnd );
#ifdef DEBUG_LOGGING
					noteStepBehindPicture( overlapped, engineElapsedMS( thePassStart, tTickStart ), tickBesideRenderMS, lastTickMS );		// (G286)
#endif
				}
				++logicTicksThisPass;

				// -maxframes' frame ends the burst, its CRC logged as it finishes (noteFrameLimit)
				if (noteFrameLimit() && frameLimitOvershoot() == 0)
					break;

				if (!mayCatchUp)
					break;
				/* -video: the recorded frames run one a pass (fast mode in planLogicPass), but a burst that
					 started in front of them ran on into them, over frames nobody drew.  The recording then
					 opened a few frames late and every file after was numbered that much early: a laserlook
					 shot on frame 207 sat in the file for 199.  The burst stops on the first one instead. */
				if (!networkPaced && isVideoFrame( (Int)TheGameLogic->getFrame() ))
					break;
				// (Multi-Core 18) and on a replay profile's screenshot frame
				if (!networkPaced && InGameUI_replayProfileHoldsLogic())
					break;
				// 2026-12-01: and on a quick save's frame, for the check (QuickSaves.h)
				if (!networkPaced && QuickSaves_holdsLogic())
					break;
				tCatchupNow = Clock_Ticks();
				// (G89a) a tick in the time the card still takes after the pass's own work costs the picture nothing
				nextTickBesideCard = !networkPaced && GameEngine_catchupTickFitsGpuSlack( gpuFrameMS, passWorkMS,
																															 engineElapsedMS( tCatchupStart, tCatchupNow ), lastTickMS );
				if (nextTickBesideCard)
				{
					if (logicTicksThisPass >= maxTicksThisPass)
						break;
				}
				else
				{
				if (!GameEngine_mayStartAnotherCatchupTick( logicTicksThisPass, maxTicksThisPass,
																									 tickBesideRenderMS + engineElapsedMS( tCatchupStart, tCatchupNow ) ))
					break;
				/* A match that frames fine and is only a little behind held a frame over 16.7 ms for a tick the
					 next pass could run as well: 43% of the passes on Twilight Flame's minute 20.  A network
					 game runs ahead by what it can, or the room falls to this machine's rate. */
				if (!networkPaced && !GameEngine_catchupTickFitsPicture( engineElapsedMS( thePassStart, tCatchupNow ), lastTickMS ))
					break;
				}
				if (networkPaced)
				{
					/* The frame just run may have ended the match, and clearGameData takes the network
						 down with it. */
					if (TheNetwork == NULL)
						break;
					/* A scripted camera move holds the logic for as many updates as the camera takes to
						 finish (freezeTime in GameLogic::update), and the camera only moves on a client
						 pass.  One update a pass is what every machine used to run against it; running
						 several here would make the count depend on how fast this machine draws. */
					if (TheTacticalView->isTimeFrozen())
						break;
					/* What the frame just posted (its CRC, every frame while DEBUG_CRC is on, or a group
						 selection) is sent the way a client pass would send it, before the next frame
						 runs.  The network stamps it with the current logic frame plus the run-ahead, and
						 a machine running one frame a pass stamps it with the frame after the one that
						 posted it; sent a frame later, this machine's CRC would be compared against the
						 others' on another frame and read as a desync.  Asked last, because it has the
						 side effects: it sends and receives, spends a frame of the network clock, and
						 puts the next frame's commands on the list. */
					TheMessageStream->propagateMessages();
					TheNetwork->UPDATE();
					if (!TheNetwork->isFrameDataReady())
						break;
				}
				// Asked last, because it is the one with a side effect: it spends the debt it reports.
				else if (!GameEngine_isLogicFrameDue(s_logicAccumMs, 0.0f, m_maxFPS))
					break;
			}
			noteLogicTickDue( m_maxFPS, fastMode, networkPaced );
			// a frame held by a scripted freeze keeps showing its last picture, rather than going back
			// half a frame every other pass; smooth motion shows it whole too, since the update may have
			// moved a model (a script's teleport) that the blend and its restore would put back
			if (TheGameLogic->getFrame() == frameBeforeTicks)
			{
				s_videoPicture = GameEngine_videoPictures() - 1;
				s_msPerLogicTick = 0.0f;
			}
#ifdef DEBUG_LOGGING
			tLogicEnd = Clock_Ticks();
			logicMS = engineElapsedMS( tLogicStart, tLogicEnd );
			logicTicks = logicTicksThisPass;
			// One pass can pay off several ticks of debt; charge the histogram per tick, or a
			// catch-up burst reads as one enormous logic frame that never actually happened.  The tick
			// beside the render is charged at its own length, the pass at the wait for it.
			GameEngine_noteLogicTime( ( logicMS + tickBesideRenderMS ) / (Real)logicTicksThisPass, TheGameLogic->getFrame() );
			logicMS += waitForTickMS;
#endif
		}

#ifdef DEBUG_LOGGING
		GameEngine_markPass( "steps behind it" );		// (G286)
#endif

		// (G24) the skirmish room's test of the way back from a match ("61:3", SkirmishGameOptionsMenu.cpp)
		extern void SkirmishLobbyTest_update( void );
		SkirmishLobbyTest_update();
		extern void LanRoomTest_update( void );		// (G486) -lantest
		LanRoomTest_update();
		extern void ScoreScreenTest_update( void );		// (G540) "900060:S"
		ScoreScreenTest_update();
		newPcTestUpdate();		// -newpctest
		updateHeadlessRun();
		updateShellScreenShot();
		updateFixedCamera();
		updateAutoCamera();
		CinemaDirector_update();
		updateUIDrill();
		updateResDrill();
		updateInputWatch();
		// -control: read whatever came down the socket. What it asks for is carried out on the next
		// logic frame, by ControlServer_runCommands, because that is where making an object is safe.
		ControlServer_poll();
		extern Bool CommandXlat_mayCloseNow( void );		// (G500) the window closed in a network match
	{	// (G520) for tests: "900046:S" closes the window S seconds into a network match, as its cross or Alt+F4 does (WinMain.cpp, WM_CLOSE)
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		static const UnsignedInt NEVER = 0xffffffff;
		static UnsignedInt s_closeAt = 0;		// not asked yet
		if (s_closeAt == 0)
		{
			std::vector< UnsignedInt > values;
			s_closeAt = GameLogic_autoTestCode( 900046, &values ) && !values.empty() ? values.back() * LOGICFRAMES_PER_SECOND : NEVER;
		}
		if (TheNetwork != NULL && TheGameLogic->isInGame() && TheGameLogic->getFrame() >= s_closeAt)
		{
			s_closeAt = NEVER;
			DEBUG_LOG(( "TEST: the window is closed at frame %u\n", TheGameLogic->getFrame() ));
			TheMessageStream->appendMessage( GameMessage::MSG_META_DEMO_INSTANT_QUIT );
		}
	}
		if (!m_quitting && CommandXlat_mayCloseNow())
			setQuitting( TRUE );

#ifdef DEBUG_LOGGING
		thePassLogicMS = logicMS;
		// the overlapped tick was charged to the pass's first picture when there were more
		thePassLogicTicks = thePassPictures > 0 && overlapped ? logicTicks - 1 : logicTicks;
		if( logicTicks == 0 )
		{
			fpsNoTickPasses++;
			fpsNoTickClientTotal += clientMS;
		}
		fpsFrames++;
		fpsClientTotal += clientMS;
		fpsRadarTotal += radarMS;
		fpsAudioTotal += audioMS;
		fpsDrawTotal += TheClientDrawMS;
		fpsSceneTotal += TheSceneDrawMS;
		fpsUITotal += TheUIDrawMS;
		fpsPostTotal += TheUIPostDrawMS;
		fpsWinTotal += TheWindowRepaintMS;
		fpsShadowTotal += TheShadowMapMS;
		fpsFillTotal += TheParticleFillMS;
		fpsTranslucentTotal += TheTranslucentMS;
		fpsPostChainTotal += ThePostChainMS;
		fpsIconTotal += TheIconDrawMS;
		fpsCasterTotal += TheShadowMapCasters;
		fpsShadowDrawTotal += TheShadowMapDraws;
		fpsSceneDrawTotal += TheSceneDrawCalls;
		fpsTranslucentDrawTotal += TheTranslucentDraws;
		fpsSortTotal += TheSortingSortMS;
		fpsCopyTotal += TheSortingCopyMS;
		fpsSortDrawTotal += TheSortingDrawMS;
		fpsSortEntryTotal += TheSortingEntries;
		if( TheParticleSystemManager )
			fpsOnScreenTotal += TheParticleSystemManager->getOnScreenParticleCount();
		if( theFrameTimesStarted && TheParticleSystemManager )
		{
			const UnsignedInt particles = TheParticleSystemManager->getParticleCount();
			++theParticleCost.m_passes;
			theParticleCost.m_updateMS += TheParticleUpdateMS;
			theParticleCost.m_fillMS += TheParticleFillMS;
			theParticleCost.m_flushMS += TheTranslucentMS - TheParticleFillMS;
			theParticleCost.m_draws += TheTranslucentDraws;
			theParticleCost.m_refusedPolygons += TheSortingPolygonsRefused;
			theParticleCost.m_pastGroupLimit += TheParticlesPastGroupLimit;
			theParticleCost.m_particles += particles;
			theParticleCost.m_onScreen += TheParticleSystemManager->getOnScreenParticleCount();
			if( particles > theParticleCost.m_peakParticles )
				theParticleCost.m_peakParticles = particles;
		}
		if( TheClientDrawMS > fpsDrawMax ) fpsDrawMax = TheClientDrawMS;
		noteProfilePass( clientMS, radarMS, audioMS, logicMS, logicTicks );		// (Multi-Core 14b)
		fpsLogicTotal += logicMS;
		fpsLogicTicks += logicTicks;
		if( logicTicks > 1 ) fpsCatchupPasses++;
		if( clientMS > fpsClientMax ) fpsClientMax = clientMS;
		if( logicMS > fpsLogicMax ) fpsLogicMax = logicMS;
		{
			const UnsignedInt nowMS = Clock_Milliseconds();
			const UnsignedInt windowMS = nowMS - fpsWindowStart;
			if( windowMS >= 1000 )
			{
				const Real fps = (Real)fpsFrames * 1000.0f / (Real)windowMS;
				// The sun's depth pass every second of a match, fast or slow, so its cost can be read
				// on a machine that never drops under the gate below.  Under -shadowmapreport only.
				if( TheGlobalData->m_shadowMapReport && TheGameLogic && TheGameLogic->isInGame()
					&& !TheGameLogic->isInShellGame() )
				{
					DEBUG_LOG(("SHADOW WINDOW frame %d: cpu %.2f ms, %.0f casters, %.0f draws a picture\n",
									 TheGameLogic->getFrame(), fpsShadowTotal / fpsFrames,
									 (Real)fpsCasterTotal / fpsFrames, (Real)fpsShadowDrawTotal / fpsFrames));
				}
				if( fps < 50.0f && TheGameLogic && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
				{
					// 'hz' is the rate the simulation actually achieved and 'catchup' how many render
					// frames were dropped to hold it there; hz short of m_maxFPS with catchup passes
					// present is the logic side being genuinely over budget, not the pacer.
					DEBUG_LOG(("FPS %.0f over %dms (%d frames, %d hz, %d catchup, %u ticks in the card's time, logic frame %d) | client avg %.1f max %.1f (render avg %.1f max %.1f [scene %.1f, ui %.1f (post %.1f, win %.1f), present %.1f], radar %.1f, audio %.1f, rest %.1f) | logic avg %.1f max %.1f | unaccounted %.1fms | %d passes without a tick, client avg %.1f\n",
										 fps, (Int)windowMS, fpsFrames,
										 (Int)((Real)fpsLogicTicks * 1000.0f / (Real)windowMS + 0.5f), fpsCatchupPasses,
										 TheCatchupBesideCardTicks,
										 TheGameLogic->getFrame(),
										 fpsClientTotal / fpsFrames, fpsClientMax,
										 fpsDrawTotal / fpsFrames, fpsDrawMax,
										 fpsSceneTotal / fpsFrames, fpsUITotal / fpsFrames,
										 fpsPostTotal / fpsFrames,
										 fpsWinTotal / fpsFrames,
										 ( fpsDrawTotal - fpsSceneTotal - fpsUITotal ) / fpsFrames,
										 fpsRadarTotal / fpsFrames, fpsAudioTotal / fpsFrames,
										 ( fpsClientTotal - fpsDrawTotal - fpsRadarTotal - fpsAudioTotal ) / fpsFrames,
										 fpsLogicTotal / fpsFrames, fpsLogicMax,
										 (Real)windowMS - fpsClientTotal - fpsLogicTotal,
										 fpsNoTickPasses, fpsNoTickPasses ? fpsNoTickClientTotal / fpsNoTickPasses : 0.0f));
					DEBUG_LOG(("SCENE SPLIT frame %d: shadow %.1f ms, %d casters, %u shadow draws | fill %.1f translucent %.1f (%u draws) | sort %.1f copy %.1f draw %.1f (%u entries, %u on screen) | icons %.1f | postchain %.1f | scene draws %u\n",
										 TheGameLogic->getFrame(),
										 fpsShadowTotal / fpsFrames, fpsCasterTotal / fpsFrames, fpsShadowDrawTotal / fpsFrames,
										 fpsFillTotal / fpsFrames, fpsTranslucentTotal / fpsFrames,
										 fpsTranslucentDrawTotal / fpsFrames,
										 fpsSortTotal / fpsFrames, fpsCopyTotal / fpsFrames, fpsSortDrawTotal / fpsFrames,
										 fpsSortEntryTotal / fpsFrames, fpsOnScreenTotal / fpsFrames,
										 fpsIconTotal / fpsFrames, fpsPostChainTotal / fpsFrames,
										 fpsSceneDrawTotal / fpsFrames));
				}
				fpsFrames = 0;
				fpsLogicTicks = fpsCatchupPasses = fpsNoTickPasses = 0;
				TheCatchupBesideCardTicks = 0;		// (G89a)
				fpsNoTickClientTotal = 0.0f;
				fpsClientTotal = fpsLogicTotal = 0.0f;
				fpsRadarTotal = fpsAudioTotal = fpsDrawTotal = fpsDrawMax = 0.0f;
				fpsSceneTotal = fpsUITotal = fpsPostTotal = fpsWinTotal = 0.0f;
				fpsShadowTotal = fpsFillTotal = fpsTranslucentTotal = 0.0f;
				fpsPostChainTotal = fpsIconTotal = 0.0f;
				fpsSortTotal = fpsCopyTotal = fpsSortDrawTotal = 0.0f;
				fpsCasterTotal = 0;
				fpsShadowDrawTotal = fpsSceneDrawTotal = fpsTranslucentDrawTotal = 0;
				fpsSortEntryTotal = fpsOnScreenTotal = 0;
				fpsClientMax = fpsLogicMax = 0.0f;
				fpsWindowStart = nowMS;
			}
		}
#endif

	}	// end perfGather

}

// Horrible reference, but we really, really need to know if we are windowed.
extern bool DX8Wrapper_IsWindowed;
#if defined(_WIN32)
extern HWND ApplicationHWnd;
#endif

/* The picture cap (GitHub #149, #153): the rate a pass may present at, 0 for none.  An uncapped
	 picture held a card at 100% and 86 C, and the main menu, which draws next to nothing, ran it
	 hottest.  The FrameRateLimit row holds a match, and (2026-12-17) the shell and its menus
	 too: they held 60 whatever the player picked, and the shell map and the EA intro looked slower
	 than a match (the 144 fps intro skipped 333 of its
	 560 pictures at 60).  Off is uncapped there as in a match.
	 Never under the logic's own rate, so a pass a tick is always there to be had; the pacer runs
	 the ticks on the wall clock and catches up in a pass, and a wait outside it moves none of them.
	 None at all for -noFPSLimit and for a pass that ran a logic frame a pass (-headless, -turbo, a
	 replay's fast-forward, -video): those want every pass they can get. */
static Int renderCapFramesPerSecond( Int logicFps )
{
	if (TheGlobalData->m_noFrameRateCap || TheGlobalData->m_headless || TheGlobalData->m_turbo || s_passWasFast)
		return 0;
	Int fps = frameRateLimitForLevel( TheGlobalData->m_frameRateLimit );
	if (fps > 0 && fps < logicFps)
		fps = logicFps;
	return fps;
}

/* Hold the thread until the tick clock reads `deadline`.  A sleep cannot hit a point in time: Sleep(1)
	 under a 1 ms timer period still ends anywhere up to 2 ms late, a whole eighth of a 144 Hz picture.
	 So the wait sleeps to a millisecond short of it on a high resolution waitable timer (Windows 10
	 1803 on; an older Windows gets the plain one), then yields the thread until the clock gets there. */
#if defined(_WIN32) && !defined(CREATE_WAITABLE_TIMER_HIGH_RESOLUTION)
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

static void waitForTicks( Int64 deadline )
{
	const Int64 perSecond = Clock_Ticks_Per_Second();
	const Int64 sleepTicks = deadline - Clock_Ticks() - perSecond / 1000;
	if (sleepTicks > 0)
	{
#if defined(_WIN32)
		static HANDLE timer = NULL;
		if (timer == NULL)
			timer = CreateWaitableTimerExW( NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS );
		if (timer == NULL)
			timer = CreateWaitableTimerW( NULL, TRUE, NULL );
		LARGE_INTEGER due;
		due.QuadPart = -(LONGLONG)( sleepTicks * 10000000 / perSecond );	// relative, in 100 ns
		SetWaitableTimer( timer, &due, 0, NULL, NULL, FALSE );
		WaitForSingleObject( timer, INFINITE );
#else
		std::this_thread::sleep_for( std::chrono::nanoseconds( sleepTicks * 1000000000 / perSecond ) );
#endif
	}
	while (Clock_Ticks() < deadline)
		std::this_thread::yield();
}

/** Wait out what is left of this picture's share of a second, after the present and before the next
	* pass reads the input.  The next deadline steps on from the last, so a picture that ran late is
	* paid back by the next one's shorter wait; one more than a whole picture late starts the count again. */
static void waitForRenderCap( Int logicFps )
{
	static Int64 s_nextPicture = 0;
	static Int s_loggedCap = -1;
	const Int fps = renderCapFramesPerSecond( logicFps );
	if (fps != s_loggedCap)
	{
		DEBUG_LOG(( "RENDER CAP %d pictures a second%s\n", fps, fps == 0 ? " (none)" : "" ));
		s_loggedCap = fps;
	}
	if (fps <= 0)
	{
		s_nextPicture = 0;
		return;
	}
	const Int64 period = Clock_Ticks_Per_Second() / fps;
	const Int64 now = Clock_Ticks();
	if (s_nextPicture == 0 || now - s_nextPicture > period)
		s_nextPicture = now;
	else if (now < s_nextPicture)
		waitForTicks( s_nextPicture );
	s_nextPicture += period;
}

/** -----------------------------------------------------------------------------------------------
 * The "main loop" of the game engine. It will not return until the game exits.
 */
void GameEngine::execute( void )
{
	UnsignedInt prevLoopTime = Clock_Milliseconds();
#if defined(_DEBUG) || defined(_INTERNAL)
	UnsignedInt startTime = Clock_Milliseconds() / 1000;
#endif

	// pretty basic for now
	while( !m_quitting )
	{
		Real thisFrameMS = 0.0f;		// how long this pass took, for the stutter report at the bottom

		GameDataGoneCheck();		// the game's drive went away under another thread's read: stop here (Debug.h)

		//if (TheGlobalData->m_vTune)
		{
#ifdef PERF_TIMERS
			PerfGather::resetAll();
#endif
		}

		{

#if defined(_DEBUG) || defined(_INTERNAL)
			{
				// enter only if in benchmark mode
				if (TheGlobalData->m_benchmarkTimer > 0)
				{
					UnsignedInt currentTime = Clock_Milliseconds() / 1000;
					if (TheGlobalData->m_benchmarkTimer < currentTime - startTime)
					{
						if (TheGameLogic->isInGame())
						{
							if (TheRecorder->getMode() == RECORDERMODETYPE_RECORD)
							{
								TheRecorder->stopRecording();
							}
							TheGameLogic->clearGameData();
						}
						TheGameEngine->setQuitting(TRUE);
					}
				}
			}
#endif
			
			{
				/* The whole pass, which is what the eye is on: everything between one picture and
					 the next, not just the parts somebody remembered to instrument.  Two
					 QueryPerformanceCounter reads a frame, which is why this is not behind a switch. */
				Int64 tFrameStart, tFrameEnd;
				tFrameStart = Clock_Ticks();
				thePassStart = tFrameStart;
				(void)Direct3D11_Take_Gpu_Wait_Ms();		// (G89a) the waits counted from the pass's start
				thePassPictures = 0;
				try
				{
					// compute a frame
					update();
				}
				catch (const INIException &e)
				{
					// Release CRASH doesn't return, so don't worry about executing additional code.
					if (e.mFailureMessage)
						RELEASE_CRASH((e.mFailureMessage));
					else
						RELEASE_CRASH(("Uncaught Exception in GameEngine::update"));
				}
				catch (...)
				{
					// try to save info off
					try 
					{
						if (TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_RECORD && TheRecorder->isMultiplayer())
							TheRecorder->cleanUpReplayFile();
					}
					catch (...)
					{
					}
					/* A C++ throw carries no exception record, so the report's "Last error" stayed empty
						 and named nothing (crash reports 1194 and 1198).  Say
						 what was thrown; a fault the SEH translator dumped keeps the old reason. */
					char why[ 160 ];
					try
					{
						throw;
					}
					catch (ErrorCode ec)
					{
						snprintf( why, sizeof(why), "Uncaught ErrorCode 0x%08x in GameEngine::update", (UnsignedInt)ec );
					}
					// The INI_* codes are an unnamed enum, so the ErrorCode catch does not take them: a
					// module meeting data it cannot use threw one at a map load (reports 1893-1899).
					catch (decltype(INI_INVALID_DATA) code)
					{
						snprintf( why, sizeof(why), "Uncaught INI error 0x%08x in GameEngine::update: game data names something that is not there or cannot be used", (UnsignedInt)code );
					}
					catch (XferStatus status)
					{
						snprintf( why, sizeof(why), "Uncaught Xfer error %d in GameEngine::update: an object could not be saved or loaded", (Int)status );
					}
					catch (const std::exception &e)
					{
						snprintf( why, sizeof(why), "Uncaught std::exception in GameEngine::update: %s", e.what() );
					}
					catch (...)
					{
						snprintf( why, sizeof(why), "Uncaught Exception in GameEngine::update" );
					}
					RELEASE_CRASH((why));
				}	// catch
				tFrameEnd = Clock_Ticks();
				// from the last picture an earlier part of the pass presented, if it presented any
				thisFrameMS = engineElapsedMS( thePassStart, tFrameEnd );
				GameEngine_noteFrameTime( thisFrameMS,
																	TheGameLogic ? TheGameLogic->getFrame() : 0 );
			}	// perf

			{
				// Game speed stays constant because the logic tick is paced by wall clock inside
				// update(), whatever the picture rate, and AnimateWindowManager::update paces the
				// menus' animations off the wall clock too.  So the only wait in the loop is the
				// picture cap's, outside the pass: the logic thread is idle by now, the overlapped
				// tick having been flushed at the end of the draw.
				waitForRenderCap( m_maxFPS );
				prevLoopTime = Clock_Milliseconds();

		#if defined(_DEBUG) || defined(_INTERNAL)
				// I'm disabling this in internal because many people need alt-tab capability.  If you happen to be
				// doing performance tuning, please just change this on your local system. -MDC
				if (TheTacticalView->getTimeMultiplier()<=1 && !TheScriptEngine->isTimeFast())
					sleepMilliseconds(1); // give everyone else a tiny time slice.
		#endif
			}

		}	// perfgather for execute_loop

#ifdef PERF_TIMERS
		if (!m_quitting && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() && !TheGameLogic->isGamePaused())
		{
			PerfGather::accumulateFrame(thisFrameMS);
			PerfGather::dumpAll(TheGameLogic->getFrame());
			PerfGather::displayGraph(TheGameLogic->getFrame());
			PerfGather::resetAll();
		}
#endif

	}

}

/** -----------------------------------------------------------------------------------------------
	* Factory for the message stream
	*/
MessageStream *GameEngine::createMessageStream( void )
{
	// if you change this update the tools that use the engine systems
	// like GUIEdit, it creates a message stream to run in "test" mode
	return MSGNEW("GameEngineSubsystem") MessageStream;
}

//-------------------------------------------------------------------------------------------------
FileSystem *GameEngine::createFileSystem( void )
{
	return MSGNEW("GameEngineSubsystem") FileSystem;
}

//-------------------------------------------------------------------------------------------------
Bool GameEngine::isMultiplayerSession( void )
{
	return TheRecorder->isMultiplayer();
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
#define CONVERT_EXEC1	"..\\Build\\nvdxt -list buildDDS.txt -dxt5 -full -outdir Art\\Textures > buildDDS.out"

void updateTGAtoDDS()
{
	// Here's the scoop. We're going to traverse through all of the files in the Art\Textures folder
	// and determine if there are any .tga files that are newer than associated .dds files. If there 
	// are, then we will re-run the compression tool on them.
	
	File *fp = TheLocalFileSystem->openFile("buildDDS.txt", File::WRITE | File::CREATE | File::TRUNCATE | File::TEXT);
	if (!fp) {
		return;
	}

	FilenameList files;
	TheLocalFileSystem->getFileListInDirectory("Art\\Textures\\", "", "*.tga", files, TRUE);
	FilenameList::iterator it;
	for (it = files.begin(); it != files.end(); ++it) {
		AsciiString filenameTGA = *it;
		AsciiString filenameDDS = *it;
		FileInfo infoTGA;
		TheLocalFileSystem->getFileInfo(filenameTGA, &infoTGA);

		// skip the water textures, since they need to be NOT compressed
		filenameTGA.toLower();
		if (strstr(filenameTGA.str(), "caust"))
		{
			continue;
		}
		// and the recolored stuff.
		if (strstr(filenameTGA.str(), "zhca"))
		{
			continue;
		}

		// replace tga with dds
		filenameDDS.removeLastChar();	// a
		filenameDDS.removeLastChar();	// g
		filenameDDS.removeLastChar();	// t
		filenameDDS.concat("dds");

		Bool needsToBeUpdated = FALSE;
		FileInfo infoDDS;
		if (TheFileSystem->doesFileExist(filenameDDS.str())) {
			TheFileSystem->getFileInfo(filenameDDS, &infoDDS);
			if (infoTGA.timestampHigh > infoDDS.timestampHigh || 
					(infoTGA.timestampHigh == infoDDS.timestampHigh && 
					 infoTGA.timestampLow > infoDDS.timestampLow)) {
				needsToBeUpdated = TRUE;
			}
		} else {
			needsToBeUpdated = TRUE;
		}

		if (!needsToBeUpdated) {
			continue;
		}

		filenameTGA.concat("\n");
		fp->write(filenameTGA.str(), filenameTGA.getLength());
	}

	fp->close();

	system(CONVERT_EXEC1);
}

//-------------------------------------------------------------------------------------------------
// System things

// If we're using the Wide character version of MessageBox, then there's no additional
// processing necessary. Please note that this is a sleazy way to get this information,
// but pending a better one, this'll have to do.
#if defined(_WIN32)
extern const Bool TheSystemIsUnicode = (((void*) (::MessageBox)) == ((void*) (::MessageBoxW)));
#else
extern const Bool TheSystemIsUnicode = TRUE;		// every text API off Windows takes Unicode (UTF-8)
#endif
