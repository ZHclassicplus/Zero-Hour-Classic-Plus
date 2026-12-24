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

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "Common/LogicRate.h"	// (G92c) CLASSICPLUS_LOGIC_HZ: the 30-step engine's own log file
#include "zhio.h"

#include "Lib/WideCharFns.h"
#include "Common/Recorder.h"
#include "Common/FileWriteQueue.h"
#include "Common/LocalFileSystem.h"
#include "Common/FileSystem.h"
#include "Common/PlayerList.h"
#include "Common/Player.h"
#include "Common/GlobalData.h"
#include "Common/GameEngine.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Shell.h"
#include "GameClient/GameText.h"

#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/GameMessageParser.h"
#include "GameNetwork/GameSpy/PeerDefs.h"
#include "GameNetwork/NetworkUtil.h"
#include "GameLogic/GameLogic.h"
#include "Common/RandomValue.h"
#include "Common/CRCDebug.h"
#include "Common/version.h"
#include "Common/PlayerTemplate.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameLogic/ScriptEngine.h"
#include "GameNetwork/GameInfo.h"
#include "Common/QuickSaves.h"		// 2026-12-01: the replay's quick saves
#include "Common/NameKeyGenerator.h"	// (rs1) NAMEKEY_INVALID

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

Int REPLAY_CRC_INTERVAL = 100;

const char *replayExtention = ".rep";
const char *lastReplayFileName = "00000000";	// a name the user is unlikely to ever type, but won't cause panic & confusion

static time_t startTime;
static const UnsignedInt startTimeOffset = 6;
static const UnsignedInt endTimeOffset = startTimeOffset + sizeof(time_t);
static const UnsignedInt framesOffset = endTimeOffset + sizeof(time_t);
static const UnsignedInt desyncOffset = framesOffset + sizeof(UnsignedInt);
static const UnsignedInt quitEarlyOffset = desyncOffset + sizeof(Bool);
static const UnsignedInt disconOffset = quitEarlyOffset + sizeof(Bool);

/* The replay being recorded is written by a thread of its own.  It used to be flushed after every
	 command, on the logic's thread: on a busy hard disk Windows holds such a write back for seconds,
	 and the match stood still behind it, as it did behind the debug log's (FileWriteQueue.h).  Every
	 write below goes to this queue instead, in the order the FILE calls made them, so the file comes
	 out byte for byte the same; the writer puts it on disk about once a second.  stopRecording and
	 reset drain it before anything reads or copies the file, and crash paths flush it before _exit.
	 A process killed outright loses the last second of commands. */
static FileWriteQueue theReplayQueue;
/// 2026-12-01: the bytes appended to the replay being recorded, its header included: where the commands of
/// the frame about to run will begin, which each quick save notes (QuickSaves.h)
static UnsignedInt theReplayBytes = 0;

/// 2026-12-03: while set, writeToFile's bytes go here instead of the file being recorded (writeReplaySoFar)
static std::vector<char> *theReplayCapture = NULL;

static void replayAppend(const void *data, size_t length)
{
	if (theReplayCapture != NULL)
	{
		const char *bytes = (const char *)data;
		theReplayCapture->insert(theReplayCapture->end(), bytes, bytes + length);
		return;
	}
	theReplayQueue.write(data, length);
	theReplayBytes += (UnsignedInt)length;
}

template <typename T> static void replayWrite(const T &value)
{
	replayAppend(&value, sizeof(value));
}

/// What WideCharFilePut did on the replay's binary stream: the unit's two bytes, low first.
static void replayWriteWideChar(WideChar c)
{
	const unsigned char unit[2] = { (unsigned char)(c & 0xFF), (unsigned char)((c >> 8) & 0xFF) };
	replayAppend(unit, sizeof(unit));
}

/// WideCharFileWrite and the WideCharFilePut(0) after it.
static void replayWriteWideString(const WideChar *s)
{
	for (; *s != 0; ++s)
		replayWriteWideChar(*s);
	replayWriteWideChar(0);
}

void RecorderClass::logGameStart(AsciiString options)
{
	if (!m_file)
		return;

	time(&startTime);
	theReplayQueue.writeAt(startTimeOffset, &startTime, sizeof(time_t));

#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheNetwork && TheGlobalData->m_saveStats)
	{
		//if (TheLAN)
		{
			unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
			char computerName[MAX_COMPUTERNAME_LENGTH + 1];
			if (!GetComputerName(computerName, &bufSize))
			{
				strcpy(computerName, "unknown");
			}
			AsciiString statsFile = TheGlobalData->m_baseStatsDir;
			TheFileSystem->createDirectory(statsFile);
			statsFile.concat(computerName);
			statsFile.concat(".txt");
			FILE *logFP = zh_fopen(statsFile.str(), "a+");
			if (!logFP)
			{
				// try again locally
				TheWritableGlobalData->m_baseStatsDir = TheGlobalData->getPath_UserData();
				statsFile = TheGlobalData->m_baseStatsDir;
				statsFile.concat(computerName);
				statsFile.concat(".txt");
				logFP = zh_fopen(statsFile.str(), "a+");
			}
			if (logFP)
			{
				struct tm *t2 = localtime(&startTime);
				fprintf(logFP, "\nGame start at %s\tOptions are %s\n", asctime(t2), options.str());
				fclose(logFP);
			}
		}
	}
#endif
}

void RecorderClass::logPlayerDisconnect(UnicodeString player, Int slot)
{
	if (!m_file)
		return;

	DEBUG_ASSERTCRASH((slot >= 0) && (slot < MAX_SLOTS), ("Attempting to disconnect an invalid slot number"));
	if ((slot < 0) || (slot >= (MAX_SLOTS)))
	{
		return;
	}
	// save off discon status
	Bool b = TRUE;
	theReplayQueue.writeAt(disconOffset + slot*sizeof(Bool), &b, sizeof(Bool));

#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheGlobalData->m_saveStats)
	{
		unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
		char computerName[MAX_COMPUTERNAME_LENGTH + 1];
		if (!GetComputerName(computerName, &bufSize))
		{
			strcpy(computerName, "unknown");
		}
		AsciiString statsFile = TheGlobalData->m_baseStatsDir;
		statsFile.concat(computerName);
		statsFile.concat(".txt");
		FILE *logFP = zh_fopen(statsFile.str(), "a+");
		if (logFP)
		{
			time_t t;
			time(&t);
			struct tm *t2 = localtime(&t);
			fprintf(logFP, "\tPlayer %s dropped at %s", WideCharAsUtf8( player.str() ).str(), asctime(t2));
			fclose(logFP);
		}
	}
#endif
}

void RecorderClass::logCRCMismatch( void )
{
	if (!m_file)
		return;

	// save off desync status
	Bool b = TRUE;
	theReplayQueue.writeAt(desyncOffset, &b, sizeof(Bool));

#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheGlobalData->m_saveStats)
	{
		m_wasDesync = TRUE;
		unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
		char computerName[MAX_COMPUTERNAME_LENGTH + 1];
		if (!GetComputerName(computerName, &bufSize))
		{
			strcpy(computerName, "unknown");
		}
		AsciiString statsFile = TheGlobalData->m_baseStatsDir;
		statsFile.concat(computerName);
		statsFile.concat(".txt");
		FILE *logFP = zh_fopen(statsFile.str(), "a+");
		if (logFP)
		{
			time_t t;
			time(&t);
			struct tm *t2 = localtime(&t);
			fprintf(logFP, "\tCRC mismatch at %s", asctime(t2));
			fclose(logFP);
		}
	}
#endif
}

void RecorderClass::logGameEnd( void )
{
	if (!m_file)
		return;

	time_t t;
	time(&t);
	UnsignedInt duration = TheGameLogic->getFrame();
	theReplayQueue.writeAt(endTimeOffset, &t, sizeof(time_t));					// end time
	theReplayQueue.writeAt(framesOffset, &duration, sizeof(UnsignedInt));	// duration
	// 2026-12-03: the run's go-backs (loads, Take Command and Conquer) in EA's "quit early" byte, which nothing
	// ever wrote or read: a replay taken command of again carries them on
	const UnsignedByte goBacks = (UnsignedByte)( m_runGoBacks > 255 ? 255 : m_runGoBacks );	// a byte, not a Bool (bool)
	theReplayQueue.writeAt(quitEarlyOffset, &goBacks, sizeof(goBacks));

#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheNetwork && TheGlobalData->m_saveStats)
	{
		//if (TheLAN)
		{
			unsigned long bufSize = MAX_COMPUTERNAME_LENGTH + 1;
			char computerName[MAX_COMPUTERNAME_LENGTH + 1];
			if (!GetComputerName(computerName, &bufSize))
			{
				strcpy(computerName, "unknown");
			}
			AsciiString statsFile = TheGlobalData->m_baseStatsDir;
			statsFile.concat(computerName);
			statsFile.concat(".txt");
			FILE *logFP = zh_fopen(statsFile.str(), "a+");
			if (logFP)
			{
				struct tm *t2 = localtime(&t);
				duration = t - startTime;
				Int minutes = duration/60;
				Int seconds = duration%60;
				fprintf(logFP, "Game end at   %s(%d:%2.2d elapsed time)\n", asctime(t2), minutes, seconds);
				fclose(logFP);
			}
		}
	}
#endif
}

#ifdef DEBUG_LOGGING
	#if defined(_INTERNAL)
		#define DEBUG_FILE_NAME				"DebugLogFileI.txt"
		#define DEBUG_FILE_NAME_PREV	"DebugLogFilePrevI.txt"
	#elif defined(_DEBUG)
		#define DEBUG_FILE_NAME				"DebugLogFileD.txt"
		#define DEBUG_FILE_NAME_PREV	"DebugLogFilePrevD.txt"
	#else
		#if CLASSICPLUS_LOGIC_HZ == 30	// (G92c) the 30-step engine keeps its own log: the two programs run one after the other at a hand-over, and in one file the second cut the first's away
		#define DEBUG_FILE_NAME				"DebugLogFile30.txt"
		#define DEBUG_FILE_NAME_PREV	"DebugLogFilePrev30.txt"
		#else
		#define DEBUG_FILE_NAME				"DebugLogFile.txt"
		#define DEBUG_FILE_NAME_PREV	"DebugLogFilePrev.txt"
		#endif
	#endif
#endif

void RecorderClass::cleanUpReplayFile( void )
{
	theReplayQueue.flush();		// the copy below may be taken mid-match
#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheGlobalData->m_saveStats)
	{
		char fname[_MAX_PATH+1];
		strlcpy(fname, TheGlobalData->m_baseStatsDir.str(), ARRAY_SIZE(fname));
		strlcat(fname, m_fileName.str(), ARRAY_SIZE(fname));
		DEBUG_LOG(("Saving replay to %s\n", fname));
		AsciiString oldFname;
		oldFname.format("%s%s", getReplayDir().str(), m_fileName.str());
		TheLocalFileSystem->copyFile(oldFname.str(), fname, TRUE);
#ifdef DEBUG_FILE_NAME
		AsciiString debugFname = fname;
		debugFname.removeLastChar();
		debugFname.removeLastChar();
		debugFname.removeLastChar();
		debugFname.concat("txt");
		UnsignedInt fileSize = 0;
		FILE *fp = zh_fopen(DEBUG_FILE_NAME, "rb");
		if (fp)
		{
			fseek(fp, 0, SEEK_END);
			fileSize = ftell(fp);
			fclose(fp);
			fp = NULL;
			DEBUG_LOG(("Log file size was %d\n", fileSize));
		}

		const int MAX_DEBUG_SIZE = 65536;
		if (fileSize <= MAX_DEBUG_SIZE || TheGlobalData->m_saveAllStats)
		{
			DEBUG_LOG(("Using CopyFile to copy %s\n", DEBUG_FILE_NAME));
			TheLocalFileSystem->copyFile(DEBUG_FILE_NAME, debugFname.str(), TRUE);
		}
		else
		{
			DEBUG_LOG(("manual copy of %s\n", DEBUG_FILE_NAME));
			FILE *ifp = zh_fopen(DEBUG_FILE_NAME, "rb");
			FILE *ofp = zh_fopen(debugFname.str(), "wb");
			if (ifp && ofp)
			{
				fseek(ifp, fileSize-MAX_DEBUG_SIZE, SEEK_SET);
				char buf[4096];
				Int len;
				while ( (len=fread(buf, 1, 4096, ifp)) > 0 )
				{
					fwrite(buf, 1, len, ofp);
				}
				fclose(ofp);
				fclose(ifp);
				ifp = NULL;
				ofp = NULL;
			}
			else
			{
				if (ifp) fclose(ifp);
				if (ofp) fclose(ofp);
				ifp = NULL;
				ofp = NULL;
			}
		}
#endif // DEBUG_FILE_NAME
	}
#endif
}

/**
 * The recorder object.
 */
RecorderClass *TheRecorder = NULL;
Int TheUpgradeKeyGap = 0;		// (rs1) Recorder.h

/* (rs1) Claude, 2026-12-04: the INI checksum the builds of 2026-12-03 wrote into their replays - their
	 colours (MultiplayerColorsReforged.ini) were in it, and only theirs - and those builds made the one name
	 key more (GameEngine.cpp), so a replay that carries it holds its upgrade orders one key higher. */
static const UnsignedInt UPGRADE_KEYS_ONE_HIGHER_INI_CRC = 0x8CE383A3;

/// (rs1) an upgrade order's key as the builds of 2026-12-03 numbered it, in this build's numbering
static Int upgradeKeyOneHigherToThis( Int recorded )
{
	if( TheUpgradeKeyGap <= 0 || recorded < TheUpgradeKeyGap )
		return recorded;
	if( recorded == TheUpgradeKeyGap )
		return (Int)NAMEKEY_INVALID;		// the colour file's own key in those builds, no upgrade's
	return recorded - 1;
}

/** (rs1) The commands of a replay those builds recorded, in this build's numbering: the key of every upgrade
	* order (its one whole-number argument, after the producer in a queue order and before it in a cancel) - for a
	* game taken command of, whose new replay is all in this build's numbering.  The format is writeToFile's: the
	* frame, the type, the player, the argument kinds and counts, then the arguments. */
static void upgradeOrdersIntoThisNumbering( std::vector< char > &bytes )
{
	size_t at = 0;
	const size_t size = bytes.size();
	Int moved = 0;
	while( at + sizeof( UnsignedInt ) + sizeof( GameMessage::Type ) + sizeof( Int ) + 1 <= size )
	{
		GameMessage::Type type;
		memcpy( &type, &bytes[ at + sizeof( UnsignedInt ) ], sizeof( type ) );
		size_t p = at + sizeof( UnsignedInt ) + sizeof( GameMessage::Type ) + sizeof( Int );
		const UnsignedByte kinds = (UnsignedByte)bytes[ p++ ];
		if( p + 2 * (size_t)kinds > size )
			break;
		const size_t kindsAt = p;
		p += 2 * (size_t)kinds;
		const Bool upgradeOrder = type == GameMessage::MSG_QUEUE_UPGRADE || type == GameMessage::MSG_CANCEL_UPGRADE;
		Bool keyDone = FALSE;
		Bool bad = FALSE;
		for( UnsignedByte k = 0; k < kinds && !bad; ++k )
		{
			const UnsignedByte kind = (UnsignedByte)bytes[ kindsAt + 2 * k ];
			const UnsignedByte count = (UnsignedByte)bytes[ kindsAt + 2 * k + 1 ];
			size_t each = 0;
			switch( kind )
			{
				case ARGUMENTDATATYPE_INTEGER:			each = sizeof( Int ); break;
				case ARGUMENTDATATYPE_REAL:					each = sizeof( Real ); break;
				case ARGUMENTDATATYPE_BOOLEAN:			each = sizeof( Bool ); break;
				case ARGUMENTDATATYPE_OBJECTID:			each = sizeof( ObjectID ); break;
				case ARGUMENTDATATYPE_DRAWABLEID:		each = sizeof( DrawableID ); break;
				case ARGUMENTDATATYPE_TEAMID:				each = sizeof( UnsignedInt ); break;
				case ARGUMENTDATATYPE_LOCATION:			each = sizeof( Coord3D ); break;
				case ARGUMENTDATATYPE_PIXEL:				each = sizeof( ICoord2D ); break;
				case ARGUMENTDATATYPE_PIXELREGION:	each = sizeof( IRegion2D ); break;
				case ARGUMENTDATATYPE_TIMESTAMP:		each = sizeof( UnsignedInt ); break;
				case ARGUMENTDATATYPE_WIDECHAR:			each = sizeof( WideChar ); break;
				default:														bad = TRUE; break;
			}
			if( bad || p + each * count > size )
			{
				bad = TRUE;
				break;
			}
			if( upgradeOrder && !keyDone && kind == ARGUMENTDATATYPE_INTEGER && count > 0 )
			{
				Int key;
				memcpy( &key, &bytes[ p ], sizeof( key ) );
				const Int ours = upgradeKeyOneHigherToThis( key );
				memcpy( &bytes[ p ], &ours, sizeof( ours ) );
				keyDone = TRUE;
				++moved;
			}
			p += each * count;
		}
		if( bad )
		{
			DEBUG_LOG(( "UPGRADE KEYS: the commands could not be read past byte %u of %u; the rest go on as recorded\n",
				(UnsignedInt)at, (UnsignedInt)size ));
			break;
		}
		at = p;
	}
	DEBUG_LOG(( "UPGRADE KEYS: %d upgrade orders of the replay taken command of put in this build's numbering\n", moved ));
}

/**
 * Constructor
 */
RecorderClass::RecorderClass()
{
	m_originalGameMode = GAME_NONE;
	m_playbackFrameDuration = 0;
	m_playbackStartTime = 0;
	m_playbackFramesPerSecond = 0;
	m_mode = RECORDERMODETYPE_RECORD;
	m_file = NULL;
	m_fileName.clear();
	m_currentFilePosition = 0;
	//Added By Sadullah Nader
	//Initializtion(s) inserted
	m_doingAnalysis = FALSE;
	m_nextFrame = 0;
	m_wasDesync = FALSE;
	//
	// playbackFile allocates this and nothing ever freed it: three replays watched in one sitting
	// left three of them behind.  It was also never set to anything before the first playback, so
	// handleCRCMessage read whatever was on the heap if a CRC arrived first.
	//
	m_crcInfo = NULL;
	// 2026-12-03: the recording's header kept, the run's time and go-backs, the last file written
	m_recLocalIndex = m_recDifficulty = m_recGameMode = m_recRankPoints = m_recMaxFPS = 0;
	m_recCommandsStart = 0;
	m_recChallenge = FALSE;
	m_runWinFrame = 0;
	m_runGoBacks = 0;
	m_playLocalIndex = m_playDifficulty = m_playRankPoints = m_playMaxFPS = 0;
	m_playCommandsStart = 0;
	m_playGoBacks = 0;
	m_playKeysOneHigher = FALSE;

	init(); // just for the heck of it.
}

/**
 * Destructor
 */
RecorderClass::~RecorderClass() {
	delete m_crcInfo;
	m_crcInfo = NULL;
}

/**
 * Initialization
 * The recorder will record by default since every game will be recorded.
 * Obviously a game that is being played back will not be recorded.
 * Since the playback is done through a special interface, that interface
 * will set the recorder mode to RECORDERMODETYPE_PLAYBACK.
 */
void RecorderClass::init() {
	m_originalGameMode = GAME_NONE;
	m_playbackFrameDuration = 0;
	m_playbackStartTime = 0;
	m_playbackFramesPerSecond = 0;
	m_mode = RECORDERMODETYPE_NONE;
	m_file = NULL;
	m_fileName.clear();
	m_currentFilePosition = 0;
	m_gameInfo.clearSlotList();
	m_gameInfo.reset();
	if (TheGlobalData->m_pendingFile.isEmpty())
		m_gameInfo.setMap(TheGlobalData->m_mapName);
	else
		m_gameInfo.setMap(TheGlobalData->m_pendingFile);
	m_gameInfo.setSeed(GetGameLogicRandomSeed());
	m_wasDesync = FALSE;
	m_doingAnalysis = FALSE;
}

/**
 * Reset the recorder to the "initialized state."
 */
void RecorderClass::reset() {
	if (m_mode == RECORDERMODETYPE_RECORD)
		QuickSaves_matchEnded();		// 2026-12-01: every quick save written, the file closed
	theReplayQueue.stop();		// a recording's last commands into its file before it closes
	if (m_file != NULL) {
		fclose(m_file);
		m_file = NULL;
	}
	m_fileName.clear();

	// the playback that owned it is over; playbackFile makes a fresh one for the next
	delete m_crcInfo;
	m_crcInfo = NULL;

	init();
}

/**
 * update
 * Do the update for this frame.
 */
void RecorderClass::update() {
	if (m_mode == RECORDERMODETYPE_RECORD || m_mode == RECORDERMODETYPE_NONE) {
		updateRecord();
	} else if (m_mode == RECORDERMODETYPE_PLAYBACK) {
		updatePlayback();
	}
}

/**
 * Do the update for the next frame of this playback.
 */
void RecorderClass::updatePlayback() {
	cullBadCommands();	// Remove any bad commands that have been inserted by the local user that shouldn't be
											// executed during playback.

	if (m_nextFrame == -1) {
		// This is reached if there are no more commands to be executed.
		return;
	}

	/* 2026-12-02: the recorded commands go to the replay's own game.  The update that takes the replay's
		 MSG_NEW_GAME only prepares the new game (GameLogic::prepareNewGame), which starts on the next update, and
		 its frame is 0 too: the commands recorded for frame 0 were handed to the game before the replay's, on its
		 players.  A match runs them on its own frame 0, after its players are made.  The one every match records
		 there, the neutral player's retaliation switch (posted while the shell's neutral player was still the
		 local one), so stayed off in each replay and on in its match (the quick saves' check found it). */
	if (!m_doingAnalysis && TheGameLogic != NULL && !TheGameLogic->isInReplayGame())
		return;
	UnsignedInt curFrame = TheGameLogic->getFrame();
	if (m_doingAnalysis)
		curFrame = m_nextFrame;

	// While there are commands to be queued up for this frame, do it.
	while (m_nextFrame == curFrame) {
		appendNextCommand();	// append the next command to TheCommandQueue
		readNextFrame();	// Read the next command's frame number for playback.
	}
}


/**
 * Stop the currently running playback. This is probably due either to the user exiting out of the playback or
 * reaching the end of the playback file.
 */
void RecorderClass::stopPlayback() {
	if (m_file != NULL) {
		fclose(m_file);
		m_file = NULL;
	}
	m_fileName.clear();
	// Don't clear the game data if the replay is over - let things continue
//#ifdef DEBUG_CRC
	if (!m_doingAnalysis)
		TheMessageStream->appendMessage(GameMessage::MSG_CLEAR_GAME_DATA);
//#endif
}

//-------------------------------------------------------------------------------------------------
// Generals Challenge replays.
//
// EA cut replays for the Challenge because its maps' scripts speak of <local player>, and a replay
// was watched from an observer's seat.  A Challenge match is a skirmish-shaped game all the same:
// one human slot in TheChallengeGameInfo, a map out of the general's campaign, and the stream
// seeded with a known number.  So it is recorded like a skirmish, with that one slot for a slot
// list, and played back from the seat it was recorded in with the campaign put back to the same
// general and mission, so the scripts find the same local player they found the first time.
//-------------------------------------------------------------------------------------------------
static Bool isChallengeMatchStarting( Int gameMode )
{
	Campaign *campaign = TheCampaignManager ? TheCampaignManager->getCurrentCampaign() : NULL;
	return gameMode == GAME_SINGLE_PLAYER && campaign != NULL && campaign->m_isChallengeCampaign
				 && TheChallengeGameInfo != NULL && TheChallengeGenerals != NULL;
}

/// a general's name fit for a file name: letters, digits, spaces and a few marks, nothing else
static AsciiString challengeGeneralFileName( const GeneralPersona *persona, const char *fallback )
{
	AsciiString raw;
	if( persona != NULL && TheGameText != NULL && persona->getBioName().isNotEmpty() )
	{
		UnicodeString shown = TheGameText->fetch( persona->getBioName() );
		raw.translate( shown );
	}
	if( raw.isEmpty() || strncmp( raw.str(), "MISSING", 7 ) == 0 )
		raw = fallback;

	AsciiString clean;
	Bool lastWasSpace = TRUE;
	for( const char *c = raw.str(); c != NULL && *c != 0; c++ )
	{
		const unsigned char ch = (unsigned char)*c;
		const Bool keep = ( ch < 128 && isalnum( ch ) ) || ch == '-' || ch == '.' || ch == '\'';
		if( keep )
		{
			clean.concat( (char)ch );
			lastWasSpace = FALSE;
		}
		else if( !lastWasSpace )
		{
			clean.concat( ' ' );
			lastWasSpace = TRUE;
		}
	}
	clean.trim();
	if( clean.isEmpty() )
		clean = fallback;
	return clean;
}

// Mirror Madness (2026-11-24): a general's Challenge on one level's mirrored maps is the campaign
// MIRROR_MADNESS_<level>_<his Challenge campaign> (CampaignReforged.ini, ChallengeMenu.cpp)
enum { MIRROR_MADNESS_LEVELS = 3 };
static const char MIRROR_MADNESS_PREFIX[] = "MIRROR_MADNESS_";

/// 1, 2 or 3 for a Mirror Madness campaign, 0 for any other
static Int mirrorMadnessLevelOf( const Campaign *campaign )
{
	if( campaign == NULL || !campaign->m_name.startsWithNoCase( MIRROR_MADNESS_PREFIX ) )
		return 0;
	const Int level = atoi( campaign->m_name.str() + strlen( MIRROR_MADNESS_PREFIX ) );
	return ( level >= 1 && level <= MIRROR_MADNESS_LEVELS ) ? level : 0;
}

/// "General Townes vs General Kwai - Hard", and " (2)" and up when that name is taken; a Mirror
/// Madness match names its level in the difficulty's place, "... - Mirror Madness Level 2"
static AsciiString challengeReplayFileName( GameDifficulty diff, const AsciiString& replayDir, const char *extension )
{
	const GeneralPersona *player = NULL;
	GameSlot *slot = TheChallengeGameInfo->getSlot( 0 );
	const PlayerTemplate *pt = ( slot && ThePlayerTemplateStore ) ? ThePlayerTemplateStore->getNthPlayerTemplate( slot->getPlayerTemplate() ) : NULL;
	if( pt != NULL )
		player = TheChallengeGenerals->getGeneralByTemplateName( pt->getName() );

	const GeneralPersona *opponent = NULL;
	Mission *mission = TheCampaignManager->getCurrentMission();
	if( mission != NULL && mission->m_generalName.isNotEmpty() )
		opponent = TheChallengeGenerals->getGeneralByGeneralName( mission->m_generalName );

	AsciiString level( diff == DIFFICULTY_EASY ? "Easy" : diff == DIFFICULTY_HARD ? "Hard" : "Medium" );
	const Int mirrorMadness = mirrorMadnessLevelOf( TheCampaignManager->getCurrentCampaign() );
	if( mirrorMadness > 0 )
		level.format( "Mirror Madness Level %d", mirrorMadness );
	AsciiString base;
	base.format( "%s vs %s - %s", challengeGeneralFileName( player, "Player" ).str(),
							 challengeGeneralFileName( opponent, mission ? mission->m_generalName.str() : "Opponent" ).str(), level.str() );

	AsciiString name = base;
	for( Int n = 2; n < 1000; n++ )
	{
		AsciiString path;
		path.format( "%s%s%s", replayDir.str(), name.str(), extension );
		FILE *taken = zh_fopen( path.str(), "rb" );
		if( taken == NULL )
			break;
		fclose( taken );
		name.format( "%s (%d)", base.str(), n );
	}
	return name;
}

/// the file name of a map without its folders, lower case, for telling two spellings of one map alike
static AsciiString mapFileOnly( AsciiString map )
{
	const char *slash = map.reverseFind( '\\' );
	const char *other = map.reverseFind( '/' );
	if( other != NULL && ( slash == NULL || other > slash ) )
		slash = other;
	AsciiString file = slash ? AsciiString( slash + 1 ) : map;
	file.toLower();
	return file;
}

/// the mission of a Challenge campaign that plays this map (by its file name), or NULL
static Mission *challengeMissionForMap( Campaign *campaign, const AsciiString& wanted )
{
	if( campaign == NULL || !campaign->m_isChallengeCampaign )
		return NULL;
	for( Campaign::MissionListIt it = campaign->m_missions.begin(); it != campaign->m_missions.end(); ++it )
	{
		if( *it != NULL && mapFileOnly( (*it)->m_mapName ) == wanted )
			return *it;
	}
	return NULL;
}

/** Playback of a Challenge match: put the campaign back to the general who played it and the mission
	* that plays its map, and the difficulty it was played at.  FALSE when the data has no such thing.
	* A map his own Challenge does not play is looked for in his Mirror Madness campaigns, whose maps
	* are all their own. */
static Bool restoreChallengeForPlayback( GameInfo *info, Int difficulty )
{
	if( info == NULL || TheChallengeGenerals == NULL || TheCampaignManager == NULL || ThePlayerTemplateStore == NULL )
		return FALSE;
	GameSlot *slot = info->getSlot( 0 );
	const PlayerTemplate *pt = slot ? ThePlayerTemplateStore->getNthPlayerTemplate( slot->getPlayerTemplate() ) : NULL;
	const GeneralPersona *persona = pt ? TheChallengeGenerals->getGeneralByTemplateName( pt->getName() ) : NULL;
	if( persona == NULL )
		return FALSE;

	const AsciiString wanted = mapFileOnly( info->getMap() );
	AsciiString campaignName = persona->getCampaign();
	Mission *mission = challengeMissionForMap( TheCampaignManager->findCampaign( campaignName ), wanted );
	for( Int level = 1; mission == NULL && level <= MIRROR_MADNESS_LEVELS; ++level )
	{
		campaignName.format( "%s%d_%s", MIRROR_MADNESS_PREFIX, level, persona->getCampaign().str() );
		mission = challengeMissionForMap( TheCampaignManager->findCampaign( campaignName ), wanted );
	}
	if( mission == NULL )
		return FALSE;

	TheCampaignManager->setCampaignAndMission( campaignName, mission->m_name );
	TheCampaignManager->setGameDifficulty( (GameDifficulty)difficulty );
	TheChallengeGenerals->setCurrentPlayerTemplateNum( slot->getPlayerTemplate() );
	if( TheScriptEngine )
		TheScriptEngine->setGlobalDifficulty( (GameDifficulty)difficulty );
	DEBUG_LOG(( "CHALLENGE REPLAY: playback set to campaign %s mission %s difficulty %d\n",
							campaignName.str(), mission->m_name.str(), difficulty ));
	return TRUE;
}

/**
 * Update function for recording a game. Basically all the pertinant logic commands for this frame are written out
 * to a file.
 */
void RecorderClass::updateRecord()
{
	static Int lastFrame = -1;
	GameMessage *msg = TheCommandList->getFirstMessage();
	while (msg != NULL) {
		if (msg->getType() == GameMessage::MSG_NEW_GAME &&
			 // Due to the massive amount of scripts that use <local player> in GC and single player,
			 // replays have been cut for them - so shell, single player, none and replay itself are
			 // all out.  See isRecordableGameMode() in GameLogic.h.
			 ( isRecordableGameMode( msg->getArgument(0)->integer ) || isChallengeMatchStarting( msg->getArgument(0)->integer ) ) ) 
		{
			m_originalGameMode = msg->getArgument(0)->integer;
			DEBUG_LOG(("RecorderClass::updateRecord() - original game is mode %d\n", m_originalGameMode));
			lastFrame = 0;
			GameDifficulty diff = DIFFICULTY_NORMAL;
			if (msg->getArgumentCount() >= 2)
				diff = (GameDifficulty)msg->getArgument(1)->integer;
			Int rankPoints = 0;
			if (msg->getArgumentCount() >= 3)
				rankPoints = msg->getArgument(2)->integer;
			Int maxFPS = 0;
			if (msg->getArgumentCount() >= 4)
				maxFPS = msg->getArgument(3)->integer;

			startRecording(diff, m_originalGameMode, rankPoints, maxFPS);
		} else if (msg->getType() == GameMessage::MSG_CLEAR_GAME_DATA) {
			if (m_file != NULL) {
				lastFrame = -1;
				writeToFile(msg);
				stopRecording();
			}
			m_fileName.clear();
		} else {
			if (m_file != NULL) {
				if ((msg->getType() > GameMessage::MSG_BEGIN_NETWORK_MESSAGES) &&
						(msg->getType() < GameMessage::MSG_END_NETWORK_MESSAGES)) {
					// Only write the important messages to the file.
					writeToFile(msg);
				}
			}
		}
		msg = msg->next();
	}
}

/**
 * Start a new file for recording. This will always overwrite the "LastReplay.rep" file with the new one.
 * So don't call this unless you really mean it.
 */
void RecorderClass::startRecording(GameDifficulty diff, Int originalGameMode, Int rankPoints, Int maxFPS) {
	DEBUG_ASSERTCRASH(m_file == NULL, ("Starting to record game while game is in progress."));

	reset();

	m_mode = RECORDERMODETYPE_RECORD;

	AsciiString filepath = getReplayDir();

	// We have to make sure the replay dir exists. 
	TheFileSystem->createDirectory(filepath);

	// a Challenge match keeps its own file, named for who fought whom and how hard
	const Bool challengeMatch = isChallengeMatchStarting( originalGameMode );
	if( challengeMatch )
		m_fileName = challengeReplayFileName( diff, filepath, getReplayExtention().str() );
	else
		m_fileName = getLastReplayFileName();
	m_fileName.concat(getReplayExtention());
	filepath.concat(m_fileName);
	m_file = zh_fopen(filepath.str(), "wb");
	if (m_file == NULL) {
		DEBUG_ASSERTCRASH(m_file != NULL, ("Failed to create replay file"));
		return;
	}
	theReplayQueue.start(m_file);
	theReplayBytes = 0;
	// 2026-12-01: this match's quick saves, beside its replay
	QuickSaves_matchStarted(filepath);

	// Write the slot list, the map named in full and every name whole: the lobby's 400-byte form is
	// the network's business, and the launcher reads the map's name out of this one.
	AsciiString theSlotList;
	Int localIndex = -1;
	if (TheNetwork)
	{
		if (TheLAN)
		{
			GameInfo *game = TheLAN->GetMyGame();
			DEBUG_ASSERTCRASH(game, ("Starting a LAN game with no LANGameInfo object!"));
			theSlotList = GameInfoToReplayString(game);

			for (Int i=0; i<game->getSlotCount(); ++i)
			{
				if (game->getLocalIP() == game->getSlot(i)->getIP())
				{
					localIndex = i;
					break;
				}
			}
		}
		else
		{
			theSlotList = GameInfoToReplayString(TheGameSpyGame);
			localIndex = TheGameSpyGame->getLocalSlotNum();
		}
	}
	else
	{
    if(TheSkirmishGameInfo)
    {
			// This runs before GameLogic::tryStartNewGame, so a restarted skirmish has to get its
			// pre-random slot setup back here too, or the replay records the first game's draws.
			TheSkirmishGameInfo->handleOriginalSetups();
			TheSkirmishGameInfo->setCRCInterval(REPLAY_CRC_INTERVAL);
      theSlotList = GameInfoToReplayString(TheSkirmishGameInfo);
      DEBUG_LOG(("GameInfo String: %s\n",theSlotList.str()));
			localIndex = 0;
    }
    else if( challengeMatch )
    {
			// the Challenge's one human slot, its map, and the number this start was seeded with.
			// As for a skirmish above: the slot goes back to what it was before the last start drew its
			// colour and start position, because this start draws them again.  A Challenge continued
			// from the load screen came here with the last match's draws still in the slot; the replay
			// recorded them as fixed, the playback then drew nothing, and it was out of step from frame 1.
			TheChallengeGameInfo->handleOriginalSetups();
			TheChallengeGameInfo->setCRCInterval(REPLAY_CRC_INTERVAL);
			TheChallengeGameInfo->setSeed(GetGameLogicRandomSeed());
			if( TheCampaignManager->getCurrentMap().isNotEmpty() )
				TheChallengeGameInfo->setMap(TheCampaignManager->getCurrentMap());
			theSlotList = GameInfoToReplayString(TheChallengeGameInfo);
			DEBUG_LOG(("CHALLENGE REPLAY: recording %s, GameInfo String: %s\n", m_fileName.str(), theSlotList.str()));
			localIndex = 0;
    }
    else
    {
		  // single player.  format the generic (empty) slotlist
			m_gameInfo.setCRCInterval(REPLAY_CRC_INTERVAL);
		  theSlotList = GameInfoToReplayString(&m_gameInfo);
    }
	}
	// 2026-12-03: the header is written by writeReplayHeader, which a recording that goes on from another
	// (Take Command and Conquer, a load) uses too; byte for byte what was written here before
	writeReplayHeader(theSlotList, localIndex, diff, originalGameMode, rankPoints, maxFPS);
	m_recChallenge = challengeMatch;
	m_runWinFrame = 0;
	m_runGoBacks = 0;
}

/**
 * 2026-12-03: the replay's header, from "GENREP" to the frame rate, as startRecording always wrote it.  The
 * header's game is kept (m_rec...) for a save to carry and a recording that goes on to write again.
 */
void RecorderClass::writeReplayHeader(const AsciiString &slotList, Int localIndex, Int diff, Int originalGameMode, Int rankPoints, Int maxFPS)
{
	replayAppend("GENREP", 6);

	//
	// save space for stats to be filled in.
	//
	// **** if this changes, change the LAN code above ****
	//
	time_t t = 0;
	replayWrite(t);	// reserve space for start time
	replayWrite(t);	// reserve space for end time

	UnsignedInt frames = 0;
	replayWrite(frames);	// reserve space for duration in frames

	Bool b = FALSE;
	replayWrite(b);	// reserve space for flag (true if we desync)
	replayWrite(b);	// reserve space for flag (true if we quit early)
	for (Int i=0; i<MAX_SLOTS; ++i)
	{
		replayWrite(b);	// reserve space for flag (true if player i disconnects)
	}

	// Print out the name of the replay.
	//
	// Each code unit as two bytes, low first, as fputwc wrote it on a binary stream under MSVC, so
	// the format is unchanged; readUnicodeString reads it back with WideCharFileGet.  See
	// Lib/WideCharFns.h.
	UnicodeString replayName;
	replayName = TheGameText->fetch("GUI:LastReplay");
	replayWriteWideString(replayName.str());

	// Date and Time
	WallClockTime systemTime;
	getLocalWallClock( &systemTime );
	replayWrite(systemTime);

	// write out version info
	UnicodeString versionString = TheVersion->getUnicodeVersion();
	UnicodeString versionTimeString = TheVersion->getUnicodeBuildTime();
	UnsignedInt versionNumber = TheVersion->getVersionNumber();
	replayWriteWideString(versionString.str());
	replayWriteWideString(versionTimeString.str());
	replayWrite(versionNumber);
	replayAppend(&(TheGlobalData->m_exeCRC), sizeof(UnsignedInt));
	replayAppend(&(TheGlobalData->m_iniCRC), sizeof(UnsignedInt));

	// Number of players
	/*
	Int numPlayers = ThePlayerList->getPlayerCount();
	fwrite(&numPlayers, sizeof(numPlayers), 1, m_file);
	*/

	logGameStart(slotList);
	DEBUG_LOG(("RecorderClass::startRecording - slotList = %s\n", slotList.str()));

	// write slot list (starting spots, color, alliances, etc
	replayAppend(slotList.str(), slotList.getLength() + 1);
	char localIndexText[ 16 ];
	snprintf(localIndexText, sizeof(localIndexText), "%d", localIndex);
	replayAppend(localIndexText, strlen(localIndexText) + 1);	// with its terminator

	/*
	/// @todo fix this to use starting spots and player alliances when those are put in the game.
	for (Int i = 0; i < numPlayers; ++i) {
		Player *player = ThePlayerList->getNthPlayer(i);
		if (player == NULL) {
			continue;
		}
		UnicodeString name = player->getPlayerDisplayName();
		fwprintf(m_file, L"%s", name.str());
		fputwc(0, m_file);
		UnicodeString faction = player->getFaction()->getFactionDisplayName();
		fwprintf(m_file, L"%s", faction.str());
		fputwc(0, m_file);
		Int color = player->getColor()->getAsInt();
		fwrite(&color, sizeof(color), 1, m_file);
		Int team = 0;
		Int startingSpot = 0;
		fwrite(&startingSpot, sizeof(Int), 1, m_file);
		fwrite(&team, sizeof(Int), 1, m_file);
	}
	*/

	// Write the game difficulty.
	replayAppend(&diff, sizeof(Int));

	// Write original game mode
	replayWrite(originalGameMode);

	// Write rank points to add at game start
	replayWrite(rankPoints);

	// Write maxFPS chosen
	replayWrite(maxFPS);

	DEBUG_LOG(("RecorderClass::startRecording() - diff=%d, mode=%d, FPS=%d\n", diff, originalGameMode, maxFPS));

	/*
	// Write the map name.
	fprintf(m_file, "%s", (TheGlobalData->m_mapName).str());
	fputc(0, m_file);
	*/

	/// @todo Need to write game options when there are some to be written.

	m_recGameOptions = slotList;
	m_recLocalIndex = localIndex;
	m_recDifficulty = diff;
	m_recGameMode = originalGameMode;
	m_recRankPoints = rankPoints;
	m_recMaxFPS = maxFPS;
	m_recCommandsStart = theReplayBytes;
}

/// (G27) an unattended test's game taken command of keeps its replay under its own name (stopRecording, InGameUI.cpp)
Bool TheRecorderTestKeepsReplay = FALSE;

/**
 * This will stop the current recording session and close the file. This should always be called at the end of
 * every game.
 */
void RecorderClass::stopRecording() {
	logGameEnd();
	theReplayQueue.stop();		// all of it on disk: cleanUpReplayFile and archiveReplay copy the file
	if (TheNetwork)
	{
		//if (TheLAN)
		{
			if (m_wasDesync)
				cleanUpReplayFile();
			m_wasDesync = FALSE;
		}
	}
	// 2026-12-01: every quick save written and their file closed, before the archive copies it
	QuickSaves_matchEnded();
	if (m_file != NULL) {
		fclose(m_file);
		m_file = NULL;

		// 2026-12-03: a won Challenge run is named with its time, its quick saves with it
		nameRunWithItsTime();
		// 2026-12-11 G18: and with Keep Every Replay off (Options > Interface, ArchiveReplays) no replay of the match is
		// kept: no dated copy, and one in a file of its own becomes the Last Replay - Save Replay on the score screen still
		// keeps it under a name.  (G27) Not a game an unattended test took command of: it keeps its own name, and the
		// player's Last Replay stays his (InGameUI.cpp)
		extern Bool TheRecorderTestKeepsReplay;
		if (!TheGlobalData->m_archiveReplays && !TheRecorderTestKeepsReplay)
			replayNotKept();
		m_lastRecordedFileName = m_fileName;

		if (TheGlobalData->m_archiveReplays)
			archiveReplay(m_fileName);
	}
	m_fileName.clear();
	m_runWinFrame = 0;
}

UnsignedInt RecorderClass::getRecordedBytes( void ) const
{
	return theReplayBytes;
}

/**
 * Copy the replay that was just written to the archive directory, under a timestamped name.
 * Every game overwrites the same LastReplay file, so without this only the most recent one
 * survives unless the player renames it by hand before starting the next match.
 */
void RecorderClass::archiveReplay(const AsciiString& fileName)
{
	WallClockTime st;
	getLocalWallClock(&st);

	AsciiString sourcePath = getReplayDir();
	sourcePath.concat(fileName);

	AsciiString destPath = getReplayArchiveDir();
	TheFileSystem->createDirectory(destPath);

	AsciiString stamp;
	stamp.format("%04d%02d%02d_%02d%02d%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
	destPath.concat(stamp);
	destPath.concat(getReplayExtention());

	if (!TheLocalFileSystem->copyFile(sourcePath.str(), destPath.str(), FALSE))
		DEBUG_LOG(("RecorderClass::archiveReplay - failed to copy %s to %s\n", sourcePath.str(), destPath.str()));
	// 2026-12-01: its quick saves with it, under the same name
	const AsciiString savesFrom = QuickSaves_pathFor(sourcePath), savesTo = QuickSaves_pathFor(destPath);
	FILE *saves = zh_fopen(savesFrom.str(), "rb");
	if (saves != NULL)
	{
		fclose(saves);
		if (!TheLocalFileSystem->copyFile(savesFrom.str(), savesTo.str(), FALSE))
			DEBUG_LOG(("RecorderClass::archiveReplay - failed to copy %s to %s\n", savesFrom.str(), savesTo.str()));
	}
}

/**
 * Write this game message to the record file. This also writes the game message's execution frame.
 */
void RecorderClass::writeToFile(GameMessage * msg) {
	// Write the frame number for this command.
	UnsignedInt frame = TheGameLogic->getFrame();
	replayWrite(frame);

	// Write the command type
	GameMessage::Type type = msg->getType();
	replayWrite(type);

	// Write the player index
	Int playerIndex = msg->getPlayerIndex();
	replayWrite(playerIndex);

#ifdef DEBUG_LOGGING
	AsciiString commandName = msg->getCommandAsAsciiString();
	if (type < GameMessage::MSG_BEGIN_NETWORK_MESSAGES || type > GameMessage::MSG_END_NETWORK_MESSAGES)
	{
		commandName.concat(" (Non-Network message!)");
	}
	else if (type == GameMessage::MSG_BEGIN_NETWORK_MESSAGES)
	{
		AsciiString tmp;
		tmp.format(" (CRC 0x%8.8X)", msg->getArgument(0)->integer);
		commandName.concat(tmp);
	}

	//DEBUG_LOG(("RecorderClass::writeToFile - Adding %s command from player %d to TheCommandList on frame %d\n",
		//commandName.str(), msg->getPlayerIndex(), TheGameLogic->getFrame()));
#endif // DEBUG_LOGGING

	GameMessageParser *parser = newInstance(GameMessageParser)(msg);
	UnsignedByte numTypes = parser->getNumTypes();
	replayWrite(numTypes);

	GameMessageParserArgumentType *argType = parser->getFirstArgumentType();
	while (argType != NULL) {
		UnsignedByte type = (UnsignedByte)(argType->getType());
		replayWrite(type);

		UnsignedByte argTypeCount = (UnsignedByte)(argType->getArgCount());
		replayWrite(argTypeCount);

		argType = argType->getNext();
	}

	const Int numArgs = msg->getArgumentCount();
	for (Int i = 0; i < numArgs; ++i) {
		writeArgument(msg->getArgumentDataType(i), *(msg->getArgument(i)));
	}

	parser->deleteInstance();
	parser = NULL;
}

void RecorderClass::writeArgument(GameMessageArgumentDataType type, const GameMessageArgumentType arg) {
	if (type == ARGUMENTDATATYPE_INTEGER) {
		replayWrite(arg.integer);
	} else if (type == ARGUMENTDATATYPE_REAL) {
		replayWrite(arg.real);
	} else if (type == ARGUMENTDATATYPE_BOOLEAN) {
		replayWrite(arg.boolean);
	} else if (type == ARGUMENTDATATYPE_OBJECTID) {
		replayWrite(arg.objectID);
	} else if (type == ARGUMENTDATATYPE_DRAWABLEID) {
		replayWrite(arg.drawableID);
	} else if (type == ARGUMENTDATATYPE_TEAMID) {
		replayWrite(arg.teamID);
	} else if (type == ARGUMENTDATATYPE_LOCATION) {
		replayWrite(arg.location);
	} else if (type == ARGUMENTDATATYPE_PIXEL) {
		replayWrite(arg.pixel);
	} else if (type == ARGUMENTDATATYPE_PIXELREGION) {
		replayWrite(arg.pixelRegion);
	} else if (type == ARGUMENTDATATYPE_TIMESTAMP) {
		replayWrite(arg.timestamp);
	} else if (type == ARGUMENTDATATYPE_WIDECHAR) {
		replayWrite(arg.wChar);
	}
}

/**
 * Read in a replay header, for (1) populating a replay listbox or (2) starting playback.  In
 * case (2), set FILE *m_file.
 */
Bool RecorderClass::readReplayHeader(ReplayHeader& header)
{
	AsciiString filepath = getReplayDir();
	filepath.concat(header.filename.str());
	m_file = zh_fopen(filepath.str(), "rb");
	if (m_file == NULL)
	{
		DEBUG_LOG(("Can't open %s (%s)\n", filepath.str(), header.filename.str()));
		return FALSE;
	}

	// Read the GENREP header.
	char genrep[7];
	fread(&genrep, sizeof(char), 6, m_file);
	genrep[6] = 0;
	if (strncmp(genrep, "GENREP", 6)) {
		DEBUG_LOG(("RecorderClass::readReplayHeader - replay file did not have GENREP at the start.\n"));
		fclose(m_file);
		m_file = NULL;
		return FALSE;
	}

	// read in some stats
	fread(&header.startTime, sizeof(time_t), 1, m_file);
	fread(&header.endTime, sizeof(time_t), 1, m_file);

	fread(&header.frameDuration, sizeof(UnsignedInt), 1, m_file);

	fread(&header.desyncGame, sizeof(Bool), 1, m_file);
	fread(&header.quitEarly, sizeof(Bool), 1, m_file);
	for (Int i=0; i<MAX_SLOTS; ++i)
	{
		fread(&(header.playerDiscons[i]), sizeof(Bool), 1, m_file);
	}

	// Read the Replay Name.  We don't actually do anything with it.  Oh well.
	header.replayName = readUnicodeString();

	// Read the date and time.  We don't really do anything with this either. Oh well.
	fread(&header.timeVal, sizeof(WallClockTime), 1, m_file);

	// Read in the Version info
	header.versionString = readUnicodeString();
	header.versionTimeString = readUnicodeString();
	fread(&header.versionNumber, sizeof(UnsignedInt), 1, m_file);
	fread(&header.exeCRC, sizeof(UnsignedInt), 1, m_file);
	fread(&header.iniCRC, sizeof(UnsignedInt), 1, m_file);

	// Read in the GameInfo
	header.gameOptions = readAsciiString();
	m_gameInfo.reset();
	m_gameInfo.enterGame();
	DEBUG_LOG(("RecorderClass::readReplayHeader - GameInfo = %s\n", header.gameOptions.str()));
	if (!ParseAsciiStringToGameInfo(&m_gameInfo, header.gameOptions))
	{
		DEBUG_LOG(("RecorderClass::readReplayHeader - replay file did not have a valid GameInfo string.\n"));
		fclose(m_file);
		m_file = NULL;
		return FALSE;
	}
	m_gameInfo.startGame(0);

	AsciiString playerIndex = readAsciiString();
	header.localPlayerIndex = atoi(playerIndex.str());
	if (header.localPlayerIndex < -1 || header.localPlayerIndex >= MAX_GAME_SLOTS)
	{
		DEBUG_LOG(("RecorderClass::readReplayHeader - invalid local slot number.\n"));
		m_gameInfo.endGame();
		m_gameInfo.reset();
		fclose(m_file);
		m_file = NULL;
		return FALSE;
	}
	if (header.localPlayerIndex >= 0)
	{
		Int localIP = m_gameInfo.getSlot(header.localPlayerIndex)->getIP();
		m_gameInfo.setLocalIP(localIP);
	}

	if (!header.forPlayback)
	{
		m_gameInfo.endGame();
		m_gameInfo.reset();
		fclose(m_file);
		m_file = NULL;
	}
	return TRUE;
}

#if defined _DEBUG || defined _INTERNAL
Bool RecorderClass::analyzeReplay( AsciiString filename )
{
	m_doingAnalysis = TRUE;
	return playbackFile(filename);
}

Bool RecorderClass::isAnalysisInProgress( void )
{
	return m_mode == RECORDERMODETYPE_PLAYBACK && m_nextFrame != -1;
}
#endif

AsciiString RecorderClass::getCurrentReplayFilename( void )
{
	if (m_mode == RECORDERMODETYPE_PLAYBACK)
	{
		return m_currentReplayFilename;
	}
	return AsciiString::TheEmptyString;
}

UnsignedInt RecorderClass::getPlaybackFrameDuration( void )
{
	return m_mode == RECORDERMODETYPE_PLAYBACK ? m_playbackFrameDuration : 0;
}

Int RecorderClass::getPlaybackFramesPerSecond( void )
{
	return m_mode == RECORDERMODETYPE_PLAYBACK ? m_playbackFramesPerSecond : 0;
}

CRCInfo::CRCInfo()
{
	m_localPlayer = ~0;
	m_alignment = ALIGN_NONE;
	m_sawCRCMismatch = FALSE;
}

Bool replayMayLackFirstCRC( Int originalGameMode )
{
	return originalGameMode == GAME_LAN || originalGameMode == GAME_INTERNET;
}

void CRCInfo::addCRC(UnsignedInt val)
{
	m_data.push_back(val);
	//DEBUG_LOG(("CRCInfo::addCRC() - crc %8.8X pushes list to %d entries (full=%d)\n", val, m_data.size(), !m_data.empty()));
}

UnsignedInt CRCInfo::readCRC(void)
{
	if (m_data.empty())
	{
		//DEBUG_LOG(("CRCInfo::readCRC() - bailing, full=0, size=%d\n", m_data.size()));
		return 0;
	}

	UnsignedInt val = m_data.front();
	m_data.pop_front();
	//DEBUG_LOG(("CRCInfo::readCRC() - returning %8.8X, full=%d, size=%d\n", val, !m_data.empty(), m_data.size()));
	return val;
}

UnsignedInt CRCInfo::readCRCFor(UnsignedInt recorded)
{
	if (m_alignment == ALIGN_PENDING)
	{
		std::list<UnsignedInt>::const_iterator it = m_data.begin();
		if (it != m_data.end() && *it == recorded)
			m_alignment = ALIGN_FROM_FRAME_0;
		else if (it != m_data.end() && ++it != m_data.end() && *it == recorded)
		{
			m_alignment = ALIGN_FRAME_0_MISSING;
			m_data.pop_front();
		}
		else
			m_alignment = ALIGN_UNDECIDED;
	}
	return readCRC();
}

Bool CRCInfo::hasComputedFor(UnsignedInt recorded) const
{
	if (m_data.empty())
		return FALSE;
	// readCRCFor decides the alignment on the head and the one after it, so while it is pending and the head
	// is not this one, the one after it has to be here too
	if (m_alignment == ALIGN_PENDING && m_data.front() != recorded && m_data.size() < 2)
		return FALSE;
	return TRUE;
}

/**
 * Compare one CRC that came off the replay with the computed one for its frame, and report the first that
 * differs.  2026-12-02: out of handleCRCMessage, which now also calls it for a recorded CRC that had
 * to wait for its computed one (CRCInfo, Recorder.h).
 */
static void compareRecordedCRC(CRCInfo *crcInfo, UnsignedInt recorded)
{
	const Bool aligning = (crcInfo->getAlignment() == CRCInfo::ALIGN_PENDING);
	UnsignedInt playbackCRC = crcInfo->readCRCFor(recorded);
	if (aligning)
	{
		// say which kind of recording this was, so a reader of the log can tell (Recorder.h)
		const CRCInfo::Alignment how = crcInfo->getAlignment();
		DEBUG_LOG(("Replay CRCs: %s\n", how == CRCInfo::ALIGN_FROM_FRAME_0 ? "recorded from frame 0"
			: how == CRCInfo::ALIGN_FRAME_0_MISSING ? "legacy: frame 0 missing"
			: "neither alignment fits the first recorded CRC"));
	}
	//DEBUG_LOG(("RecorderClass::handleCRCMessage() - Comparing CRCs of %8.8X/%8.8X\n", recorded, playbackCRC));
	if (TheGameLogic->getFrame() > 0 && recorded != playbackCRC && !crcInfo->sawCRCMismatch())
	{
		crcInfo->setSawCRCMismatch();

		/* The DEBUG_CRASH below is compiled out of a release build, so a replay that played back a
			 different game than the one that was recorded used to do it in complete silence.  Say so in
			 the log, which release builds do write. */
		DEBUG_LOG(("Replay has gone out of sync on frame %d: recorded %8.8X, played back %8.8X\n",
			TheGameLogic->getFrame(), recorded, playbackCRC));

		//Kris: Patch 1.01 November 10, 2003 (integrated changes from Matt Campbell)
		// Since we don't seem to have any *visible* desyncs when replaying games, but get this warning
		// virtually every replay, the assumption is our CRC checking is faulty.  Since we're at the
		// tail end of patch season, let's just disable the message, and hope the users believe the
		// problem is fixed. -MDC 3/20/2003
		// 2026-12-02: the faulty part was the order the two came in, which no longer matters (Recorder.h)
		//TheInGameUI->message("GUI:CRCMismatch");
		DEBUG_CRASH(("Replay has gone out of sync!  All bets are off!\nRecorded:%8.8X Played back:%8.8X\nFrame:%d",
			recorded, playbackCRC, TheGameLogic->getFrame()));
	}
}

void RecorderClass::handleCRCMessage(UnsignedInt newCRC, Int playerIndex, Bool fromPlayback)
{
	if (fromPlayback)
	{
		//DEBUG_LOG(("RecorderClass::handleCRCMessage() - Adding CRC of %X from %d to m_crcInfo\n", newCRC, playerIndex));
		m_crcInfo->addCRC(newCRC);
		// the recorded ones that came off the replay before this one went round are compared now
		while (m_crcInfo->hasWaitingRecorded() && m_crcInfo->hasComputedFor(m_crcInfo->frontWaitingRecorded()))
			compareRecordedCRC(m_crcInfo, m_crcInfo->takeWaitingRecorded());
		return;
	}

	Int localPlayerIndex = m_crcInfo->getLocalPlayer();
	Bool samePlayer = FALSE;
	/* 2026-12-11 (G20c): a game of one machine - a skirmish, a Challenge - has that machine's CRCs alone in its
		 replay, one each interval, under whichever seat it held when it handed it in: the recorded seat's, the observer's
		 when it only watched, from Take Command and Conquer on the taken seat's.  Every one is this playback's to compare.
		 Held to the recorded seat's name as a network game's are, a replay taken at another seat (a match its recorder
		 watched, or one whose own seat was out) compared none before the take and then the first after it with the
		 playback's frame 0 one: "out of sync" 95 frames after the take, with every save the same.  A network game's
		 replay holds every machine's, and the recorded seat picks out its own as before. */
	if (m_originalGameMode != GAME_LAN && m_originalGameMode != GAME_INTERNET)
		samePlayer = TRUE;
	else
	{
		AsciiString playerName;
		playerName.format("player%d", localPlayerIndex);
		const Player *p = ThePlayerList->getNthPlayer(playerIndex);
		if (!p || (p->getPlayerNameKey() == NAMEKEY(playerName)))
			samePlayer = TRUE;
	}
	if (samePlayer || (localPlayerIndex < 0))
	{
		/* One still waiting when the next comes off the replay had no computed CRC for a whole interval, which
			 no catch-up pass explains (six frames at most): it is compared with what is there, as every recorded
			 CRC used to be, and reported if that differs. */
		while (m_crcInfo->hasWaitingRecorded())
			compareRecordedCRC(m_crcInfo, m_crcInfo->takeWaitingRecorded());
		if (m_crcInfo->hasComputedFor(newCRC))
			compareRecordedCRC(m_crcInfo, newCRC);
		else
			m_crcInfo->addWaitingRecorded(newCRC);
		return;
	}

	//DEBUG_LOG(("RecorderClass::handleCRCMessage() - Skipping CRC of %8.8X from %d (our index is %d)\n", newCRC, playerIndex, localPlayerIndex));
}

/**
 * Return true if this version of the file is the same as our version of the game
 */
Bool RecorderClass::testVersionPlayback(AsciiString filename)
{

	ReplayHeader header;
	header.forPlayback = TRUE;
	header.filename = filename;
	Bool success = readReplayHeader( header );
	if (!success)
	{
		// A header we cannot read used to answer "compatible", and the caller then went straight
		// into playback on a file it had already failed to parse. Warn instead: the prompt is the
		// same one a version difference gets, which is at least true - we do not know what this is.
		return TRUE;
	}
	Bool versionStringDiff = header.versionString != TheVersion->getUnicodeVersion();
	Bool versionTimeStringDiff = header.versionTimeString != TheVersion->getUnicodeBuildTime();
	Bool versionNumberDiff = header.versionNumber != TheVersion->getVersionNumber();
	Bool exeCRCDiff = header.exeCRC != TheGlobalData->m_exeCRC;
	Bool exeDifferent = versionStringDiff || versionTimeStringDiff || versionNumberDiff || exeCRCDiff;
	Bool iniDifferent = header.iniCRC != TheGlobalData->m_iniCRC;

	if(exeDifferent || iniDifferent)
	{
		return TRUE;
	}
	return FALSE;

}

/**
 * Start playback of the file. Return true or false depending on if the file is
 * a valid replay file or not.
 */
Bool RecorderClass::playbackFile(AsciiString filename)
{
	if (!m_doingAnalysis)
	{
		if (TheGameLogic->isInGame())
		{
			TheGameLogic->clearGameData();
		}

		// (2026-12-19) a replay the other engine recorded (30 or 60 steps) is played there: handed over,
		// and this run closes (GameEngine.cpp)
		if (GameEngine_engineHandOverPossible())
		{
			ReplayHeader recorded;
			recorded.forPlayback = FALSE;
			recorded.filename = filename;
			if (readReplayHeader( recorded ) && GameEngine_handOverReplay( filename, recorded.versionString ))
				return FALSE;
		}
	}

	Int difficulty = 0;
	Int rankPoints = 0;
	Int maxFPS = 0;
	if (!openPlayback(filename, difficulty, rankPoints, maxFPS))
		return FALSE;

	if (replayMayLackFirstCRC( m_originalGameMode ))
	{
		m_crcInfo->allowMissingFirstCRC();
	}

	// a Challenge match is played back as the Challenge it was: same general, same mission
	if (m_originalGameMode == GAME_SINGLE_PLAYER && !m_doingAnalysis)
	{
		if (!restoreChallengeForPlayback( &m_gameInfo, difficulty ))
		{
			DEBUG_LOG(("CHALLENGE REPLAY: no campaign and mission found for this recording; playing it back without them\n"));
		}
	}

	m_nextFrame = 0;	// the last playback may have left -1 here, and readNextFrame reads forward from it
	readNextFrame();

	// send a message to the logic for a new game
	if (!m_doingAnalysis)
	{
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(GAME_REPLAY);
		msg->appendIntegerArgument(difficulty);
		msg->appendIntegerArgument(rankPoints);
		if( maxFPS != 0 )
			msg->appendIntegerArgument(maxFPS);
		InitRandom( m_gameInfo.getSeed() );
	}

	return TRUE;
}

RecorderClass::PlaybackCursor RecorderClass::getPlaybackCursor( void )
{
	PlaybackCursor cursor;
	cursor.filePosition = ftell(m_file);
	cursor.nextFrame = m_nextFrame;
	cursor.crcInfo = *m_crcInfo;
	return cursor;
}

/**
 * Pick a replay up again where getPlaybackCursor left it, once an engine reset has closed it.  The
 * header is read the same way playbackFile reads it, for the players the new game is built from.
 */
void RecorderClass::resumePlayback(AsciiString filename, const PlaybackCursor &cursor)
{
	Int difficulty = 0;
	Int rankPoints = 0;
	Int maxFPS = 0;
	openPlayback(filename, difficulty, rankPoints, maxFPS);
	// the checkpoint names its own map, and no new game will come along to use this one up
	TheWritableGlobalData->m_pendingFile.clear();
	// the load starts a game, and a replay's random sides and start positions are drawn off this
	// seed: drawn off any other, the sides come out different and the checkpoint's teams do not fit
	InitRandom( m_gameInfo.getSeed() );
	fseek(m_file, cursor.filePosition, SEEK_SET);
	m_nextFrame = cursor.nextFrame;
	*m_crcInfo = cursor.crcInfo;
}

/**
 * Open a replay and read everything in front of its first command: the header, the difficulty, the
 * original game mode, the rank points and the frame rate the game was played at.
 */
Bool RecorderClass::openPlayback(AsciiString filename, Int &difficulty, Int &rankPoints, Int &maxFPS)
{
	m_mode = RECORDERMODETYPE_PLAYBACK;

	ReplayHeader header;
	header.forPlayback = TRUE;
	header.filename = filename;
	Bool success = readReplayHeader( header );
	if (!success)
	{
		return FALSE;
	}
	m_playbackFrameDuration = header.frameDuration;
	m_playbackStartTime = header.startTime;
	// (rs1) Claude, 2026-12-04: recorded by a build of 2026-12-03, its upgrade orders one name key higher
	m_playKeysOneHigher = header.iniCRC == UPGRADE_KEYS_ONE_HIGHER_INI_CRC;
	if (m_playKeysOneHigher)
		DEBUG_LOG(("UPGRADE KEYS: '%s' was recorded by a build of 2026-12-03: its upgrade orders are read one key lower past key %d\n",
			filename.str(), TheUpgradeKeyGap));
#ifdef DEBUG_LOGGING

	Bool versionStringDiff = header.versionString != TheVersion->getUnicodeVersion();
	Bool versionTimeStringDiff = header.versionTimeString != TheVersion->getUnicodeBuildTime();
	Bool versionNumberDiff = header.versionNumber != TheVersion->getVersionNumber();
	Bool exeCRCDiff = header.exeCRC != TheGlobalData->m_exeCRC;
	Bool exeDifferent = versionStringDiff || versionTimeStringDiff || versionNumberDiff || exeCRCDiff;
	Bool iniDifferent = header.iniCRC != TheGlobalData->m_iniCRC;

	AsciiString debugString;
	AsciiString tempStr;
	if (exeDifferent)
	{
		debugString = "EXE is different:\n";
		if (versionStringDiff)
		{
			tempStr.format("   Version [%s] vs [%s]\n", WideCharAsUtf8( TheVersion->getUnicodeVersion().str() ).str(), WideCharAsUtf8( header.versionString.str() ).str());
			debugString.concat(tempStr);
		}
		if (versionTimeStringDiff)
		{
			tempStr.format("   Build Time [%s] vs [%s]\n", WideCharAsUtf8( TheVersion->getUnicodeBuildTime().str() ).str(), WideCharAsUtf8( header.versionTimeString.str() ).str());
			debugString.concat(tempStr);
		}
		if (versionNumberDiff)
		{
			tempStr.format("   Version Number %8.8X vs %8.8X\n", TheVersion->getVersionNumber(), header.versionNumber);
			debugString.concat(tempStr);
		}
		if (exeCRCDiff)
		{
			tempStr.format("   CRC %8.8X vs %8.8X\n", TheGlobalData->m_exeCRC, header.exeCRC);
			debugString.concat(tempStr);
		}
	}
	if (iniDifferent)
	{
		debugString.concat("INIs are different:\n");
		tempStr.format("   CRC %8.8X vs %8.8X\n", TheGlobalData->m_iniCRC, header.iniCRC);
		debugString.concat(tempStr);
	}
	DEBUG_ASSERTCRASH(!exeDifferent && !iniDifferent, (debugString.str()));
#endif

	TheWritableGlobalData->m_pendingFile = m_gameInfo.getMap();

#ifdef DEBUG_LOGGING
	if (header.localPlayerIndex >= 0)
	{
		DEBUG_LOG(("Local player is %s (slot %d, IP %8.8X)\n",
			WideCharAsUtf8( m_gameInfo.getSlot(header.localPlayerIndex)->getName().str() ).str(), header.localPlayerIndex, m_gameInfo.getSlot(header.localPlayerIndex)->getIP()));
	}
#endif

	delete m_crcInfo;		// a replay started without a reset in between would leak the last one
	m_crcInfo = NEW CRCInfo;
	m_crcInfo->setLocalPlayer(header.localPlayerIndex);
	REPLAY_CRC_INTERVAL = m_gameInfo.getCRCInterval();
	DEBUG_LOG(("Player index is %d, replay CRC interval is %d\n", m_crcInfo->getLocalPlayer(), REPLAY_CRC_INTERVAL));

	fread(&difficulty, sizeof(difficulty), 1, m_file);

	fread(&m_originalGameMode, sizeof(m_originalGameMode), 1, m_file);

	fread(&rankPoints, sizeof(rankPoints), 1, m_file);

	fread(&maxFPS, sizeof(maxFPS), 1, m_file);
	m_playbackFramesPerSecond = maxFPS;

	// 2026-12-03: what Take Command and Conquer writes its new replay's header from, and where the commands
	// begin; the run's go-backs from EA's never-used "quit early" byte (read into a bool by the header, so again here)
	m_playGameOptions = header.gameOptions;
	m_playLocalIndex = header.localPlayerIndex;
	m_playDifficulty = difficulty;
	m_playRankPoints = rankPoints;
	m_playMaxFPS = maxFPS;
	m_playCommandsStart = (UnsignedInt)ftell(m_file);
	{
		UnsignedByte goBacks = 0;
		if (fseek(m_file, (long)quitEarlyOffset, SEEK_SET) == 0 && fread(&goBacks, 1, 1, m_file) == 1)
			m_playGoBacks = goBacks;
		else
			m_playGoBacks = 0;
		fseek(m_file, (long)m_playCommandsStart, SEEK_SET);
	}

	DEBUG_LOG(("RecorderClass::playbackFile() - original game was mode %d\n", m_originalGameMode));

	m_currentReplayFilename = filename;
	return TRUE;
}

/**
 * Read a unicode string from the current file position. The string is assumed to be 0-terminated.
 */
UnicodeString RecorderClass::readUnicodeString() {
	// Was UnsignedShort: VC6's wchar_t was a typedef for it, so L"" initialised it
	// and UnicodeString took it.  wchar_t is its own type now.
	WideChar str[1024] = u"";
	Int index = 0;

	Int c = WideCharFileGet(m_file);
	if (c == EOF) {
		str[index] = 0;
	}
	str[index] = c;

	// Was index < 1024: the body pre-increments and then writes str[index], so the
	// last iteration stored one element past the end of the buffer.
	while (index < 1023 && str[index] != 0) {
		++index;
		Int c = WideCharFileGet(m_file);
		if (c == EOF) {
			str[index] = 0;
			break;
		}
		str[index] = c;
	}
	str[1023] = u'\0';

	UnicodeString retval(str);
	return retval;
}

/**
 * Read an ascii string from the current file position. The string is assumed to be 0-terminated.
 */
AsciiString RecorderClass::readAsciiString() {
	/* (G214, 2026-12-22) The longest of these is the match's seats in the header: 1,006 characters for 56 computer players on
		 Hotstepper v5, and more with names, colours and teams chosen.  At EA's 1,024 the rest of the header was read
		 out of the middle of a longer one, and the recording could be neither played nor rewound. */
	enum { LONGEST_STRING = 16384 };
	char str[LONGEST_STRING];
	str[0] = 0;
	Int index = 0;

	Int c = fgetc(m_file);
	if (c == EOF) {
		str[index] = 0;
	}
	str[index] = c;

	// Was index < 1024: the body pre-increments and then writes str[index], so the
	// last iteration stored one element past the end of the buffer.
	while (index < LONGEST_STRING - 1 && str[index] != 0) {
		++index;
		Int c = fgetc(m_file);
		if (c == EOF) {
			str[index] = 0;
			break;
		}
		str[index] = c;
	}
	str[LONGEST_STRING - 1] = '\0';

	AsciiString retval(str);
	return retval;
}

/**
 * Read the frame number for the next command in the playback file. If the end of the file is reached, the playback
 * is stopped and the next frame is said to be -1.
 */
void RecorderClass::readNextFrame() {
	const UnsignedInt lastFrame = m_nextFrame;
	Int retcode = fread(&m_nextFrame, sizeof(m_nextFrame), 1, m_file);
	//
	// Commands are written in frame order and none after the duration the header is closed with, so a
	// frame behind the last one, or past that end, is a damaged file.  Playback used to wait for that
	// frame, which never comes back or comes after the game is over, and a headless run never ended.
	// A header left at 0 is a game that never closed its file, and has no end to hold the frame to.
	//
	const Bool damaged = retcode == 1 && ( m_nextFrame < lastFrame ||
		( m_playbackFrameDuration != 0 && m_nextFrame > m_playbackFrameDuration ) );
	if (retcode != 1 || damaged) {
		if (damaged)
			DEBUG_LOG(("RecorderClass::readNextFrame - next command on frame %u after one on frame %u, replay ends on frame %u: file is damaged\n",
				m_nextFrame, lastFrame, m_playbackFrameDuration));
		else
			DEBUG_LOG(("RecorderClass::readNextFrame - fread failed on frame %d\n", TheGameLogic->getFrame()));
		m_nextFrame = -1;
		stopPlayback();
	}
}

/**
 * This reads the next command from the replay file and appends it to TheCommandList.
 */
void RecorderClass::appendNextCommand() {
	GameMessage::Type type;
	Int retcode = fread(&type, sizeof(type), 1, m_file);
	if (retcode != 1) {
		DEBUG_LOG(("RecorderClass::appendNextCommand - fread failed on frame %d\n", m_nextFrame/*TheGameLogic->getFrame()*/));
		return;
	}

	GameMessage *msg = newInstance(GameMessage)(type);
	if (type == GameMessage::MSG_BEGIN_NETWORK_MESSAGES || type == GameMessage::MSG_CLEAR_GAME_DATA)
	{
	}
	else
	{
		if (!m_doingAnalysis)
		{
			TheCommandList->appendMessage(msg);
		}
	}

#ifdef DEBUG_LOGGING
	AsciiString commandName = msg->getCommandAsAsciiString();
	if (type < GameMessage::MSG_BEGIN_NETWORK_MESSAGES || type > GameMessage::MSG_END_NETWORK_MESSAGES)
	{
		commandName.concat(" (Non-Network message!)");
	}
	else if (type == GameMessage::MSG_BEGIN_NETWORK_MESSAGES)
	{
		commandName.concat(" (CRC message!)");
	}
#endif // DEBUG_LOGGING

	Int playerIndex = -1;
	fread(&playerIndex, sizeof(playerIndex), 1, m_file);
	msg->friend_setPlayerIndex(playerIndex);

	// don't debug log this if we're debugging sync errors, as it will cause diff problems between a game and it's replay...
#ifdef DEBUG_LOGGING
	Bool logCommand = true;
#ifdef DEBUG_CRC
	if (!m_doingAnalysis)
		logCommand = false;
#endif
	if (logCommand)
	{
		DEBUG_LOG(("RecorderClass::appendNextCommand - Adding %s command from player %d to TheCommandList on frame %d\n",
			commandName.str(), (type == GameMessage::MSG_BEGIN_NETWORK_MESSAGES)?0:msg->getPlayerIndex(), m_nextFrame/*TheGameLogic->getFrame()*/));
	}
#endif

	UnsignedByte numTypes = 0;
	Int totalArgs = 0;
	fread(&numTypes, sizeof(numTypes), 1, m_file);

	GameMessageParser *parser = newInstance(GameMessageParser)();
	for (UnsignedByte i = 0; i < numTypes; ++i) {
		UnsignedByte type = (UnsignedByte)ARGUMENTDATATYPE_UNKNOWN;
		fread(&type, sizeof(type), 1, m_file);
		UnsignedByte numArgs = 0;
		fread(&numArgs, sizeof(numArgs), 1, m_file);
		parser->addArgType((GameMessageArgumentDataType)type, numArgs);
		totalArgs += numArgs;
	}

	GameMessageParserArgumentType *parserArgType = parser->getFirstArgumentType();
	GameMessageArgumentDataType lasttype = ARGUMENTDATATYPE_UNKNOWN;
	Int argsLeftForType = 0;
	if (parserArgType != NULL) {
		lasttype = parserArgType->getType();
		argsLeftForType = parserArgType->getArgCount();
	}
	for (Int j = 0; j < totalArgs; ++j) {
		readArgument(lasttype, msg);

		--argsLeftForType;
		if (argsLeftForType == 0) {
			DEBUG_ASSERTCRASH(parserArgType != NULL, ("parserArgType was NULL when it shouldn't have been."));
			if (parserArgType == NULL) {
				return;
			}

			parserArgType = parserArgType->getNext();
			// parserArgType is allowed to be NULL here, this is the case if there are no more arguments.
			if (parserArgType != NULL) {
				argsLeftForType = parserArgType->getArgCount();
				lasttype = parserArgType->getType();
			}
		}
	}

	if (type == GameMessage::MSG_CLEAR_GAME_DATA || type == GameMessage::MSG_BEGIN_NETWORK_MESSAGES)
	{
		msg->deleteInstance();
		msg = NULL;
	}

	if (m_doingAnalysis)
	{
		msg->deleteInstance();
		msg = NULL;
	}

	parser->deleteInstance();
	parser = NULL;
}

void RecorderClass::readArgument(GameMessageArgumentDataType type, GameMessage *msg) {
	if (type == ARGUMENTDATATYPE_INTEGER) {
		Int theint;
		fread(&theint, sizeof(theint), 1, m_file);
		msg->appendIntegerArgument(theint);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Integer argument: %d (%8.8X)\n", theint, theint));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_REAL) {
		Real thereal;
		fread(&thereal, sizeof(thereal), 1, m_file);
		msg->appendRealArgument(thereal);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Real argument: %g (%8.8X)\n", thereal, *(int *)&thereal));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_BOOLEAN) {
		Bool thebool;
		fread(&thebool, sizeof(thebool), 1, m_file);
		msg->appendBooleanArgument(thebool);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Bool argument: %d\n", thebool));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_OBJECTID) {
		ObjectID theid;
		fread(&theid, sizeof(theid), 1, m_file);
		msg->appendObjectIDArgument(theid);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Object ID argument: %d\n", theid));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_DRAWABLEID) {
		DrawableID theid;
		fread(&theid, sizeof(theid), 1, m_file);
		msg->appendDrawableIDArgument(theid);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Drawable ID argument: %d\n", theid));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_TEAMID) {
		UnsignedInt theid;
		fread(&theid, sizeof(theid), 1, m_file);
		msg->appendTeamIDArgument(theid);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Team ID argument: %d\n", theid));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_LOCATION) {
		Coord3D loc;
		fread(&loc, sizeof(loc), 1, m_file);
		msg->appendLocationArgument(loc);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Coord3D argument: %g %g %g (%8.8X %8.8X %8.8X)\n", loc.x, loc.y, loc.z,
				*(int *)&loc.x, *(int *)&loc.y, *(int *)&loc.z));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_PIXEL) {
		ICoord2D pixel;
		fread(&pixel, sizeof(pixel), 1, m_file);
		msg->appendPixelArgument(pixel);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Pixel argument: %d,%d\n", pixel.x, pixel.y));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_PIXELREGION) {
		IRegion2D reg;
		fread(&reg, sizeof(reg), 1, m_file);
		msg->appendPixelRegionArgument(reg);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Pixel Region argument: %d,%d -> %d,%d\n", reg.lo.x, reg.lo.y, reg.hi.x, reg.hi.y));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_TIMESTAMP) {  // Not to be confused with Terrance Stamp... Kneel before Zod!!!
		UnsignedInt stamp;
		fread(&stamp, sizeof(stamp), 1, m_file);
		msg->appendTimestampArgument(stamp);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("Timestamp argument: %d\n", stamp));
		}
#endif
	} else if (type == ARGUMENTDATATYPE_WIDECHAR) {
		WideChar theid;
		fread(&theid, sizeof(theid), 1, m_file);
		msg->appendWideCharArgument(theid);
#ifdef DEBUG_LOGGING
		if (m_doingAnalysis)
		{
			DEBUG_LOG(("WideChar argument: %d (%lc)\n", theid, theid));
		}
#endif
	}
}

/**
 * This needs to be called for every frame during playback. Basically it prevents the user from inserting.
 */
void RecorderClass::cullBadCommands() {
	if (m_doingAnalysis)
		return;

	GameMessage *msg = TheCommandList->getFirstMessage();
	GameMessage *next = NULL;

	while (msg != NULL) {
		next = msg->next();
		if ((msg->getType() > GameMessage::MSG_BEGIN_NETWORK_MESSAGES) &&
				(msg->getType() < GameMessage::MSG_END_NETWORK_MESSAGES) &&
				(msg->getType() != GameMessage::MSG_LOGIC_CRC)) {

			msg->deleteInstance();
		}

		msg = next;
	}
}

/**
 * returns the directory that holds the replay files.
 */
AsciiString RecorderClass::getReplayDir() 
{
	const char* replayDir = "Replays\\";

	AsciiString tmp = TheGlobalData->getPath_UserData();
	tmp.concat(replayDir);
	return tmp;
}

/**
 * returns the directory that holds the archived replay files.
 */
AsciiString RecorderClass::getReplayArchiveDir()
{
	AsciiString tmp = TheGlobalData->getPath_UserData();
	tmp.concat("ArchivedReplays\\");
	return tmp;
}

/**
 * returns the file extention for the replay files.
 */
AsciiString RecorderClass::getReplayExtention() {
	return AsciiString(replayExtention);
}

/**
 * returns the file name used for the replay file that is recorded to.
 */
AsciiString RecorderClass::getLastReplayFileName() 
{
#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheNetwork && TheGlobalData->m_saveStats)
	{
		GameInfo *game = NULL;
		if (TheLAN)
			game = TheLAN->GetMyGame();
		else if (TheGameSpyInfo)
			game = TheGameSpyGame;
		if (game)
		{
			AsciiString players;
			AsciiString full;
			AsciiString fullPlusNum;
			AsciiString mapName = game->getMap();
			const char *fname = mapName.reverseFind('\\');
			if (fname)
				mapName = fname+1;
			for (Int i=0; i<game->getSlotCount(); ++i)
			{
				GameSlot *slot = game->getSlot(i);
				if (slot && slot->isHuman())
				{
					AsciiString player;
					player.format("%s_", WideCharAsUtf8( slot->getName().str() ).str());
					players.concat(player);
				}
			}
			full.format("%s%s_%d_%d", players.str(), mapName.str(), game->getSeed(), game->getLocalSlotNum());
			AsciiString testString;
			testString.format("%s%s%s", getReplayDir().str(), full.str(), replayExtention);

			FILE *fp;
			fp = zh_fopen(testString.str(), "rb");
			if (fp)
			{
				fclose(fp);
			}
			else
			{
				return full;
			}
			Int test = 1;
			while (test < 20)
			{
				fullPlusNum.format("%s_%d", full.str(), test);
				testString.format("%s%s%s", getReplayDir().str(), fullPlusNum.str(), replayExtention);
				fp = zh_fopen(testString.str(), "rb");
				if (fp)
				{
					fclose(fp);
					++test;
				}
				else
				{
					return fullPlusNum;
				}
			}
			return fullPlusNum;
		}
	}
#endif
	return AsciiString(lastReplayFileName);
}

/**
 * return the current operating mode of TheRecorder.
 */
RecorderModeType RecorderClass::getMode() {
	return m_mode;
}

///< Show or Hide the Replay controls
void RecorderClass::initControls()
{
	NameKeyType parentReplayControlID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayControl.wnd:ParentReplayControl") );
	GameWindow *parentReplayControl = TheWindowManager->winGetWindowFromId( NULL, parentReplayControlID );

	Bool show = (getMode() != RECORDERMODETYPE_PLAYBACK);
	if (parentReplayControl)
	{
		parentReplayControl->winHide(show);	// show the replay control window.
	}
}

///< is this a multiplayer game (record OR playback)?
/** (rs1) Recorder.h.  Only in playback, and only for a replay of the builds of 2026-12-03 (openPlayback). */
Int RecorderClass::upgradeKeyFromReplay( Int recorded ) const
{
	if( m_mode != RECORDERMODETYPE_PLAYBACK || !m_playKeysOneHigher )
		return recorded;
	return upgradeKeyOneHigherToThis( recorded );
}

Bool RecorderClass::isMultiplayer( void )
{

	if (m_mode == RECORDERMODETYPE_PLAYBACK)
	{
		// a recorded Challenge has its one slot filled and is single player all the same, as it
		// was when it was recorded: its CRCs were written the solo way and are checked the solo way
		if (m_originalGameMode == GAME_SINGLE_PLAYER)
			return false;

		GameSlot *slot;
		for (int i=0; i<m_gameInfo.getSlotCount(); ++i)
		{
			slot = m_gameInfo.getSlot(i);
			if (slot && slot->isOccupied())	///< slots default to closed for non-networked games
				return true;
		}
	}
	if (TheGameLogic->getGameMode()==GAME_SINGLE_PLAYER) {
		return false; // single player isn't multiplayer.
	}
	if (TheGameLogic->getGameMode()==GAME_SHELL) {
		return false; // shell isn't multiplayer.
	}
	if (TheNetwork || TheSkirmishGameInfo)
		return true;

	return false;
}

/**
 * Create a new recorder object.
 */
RecorderClass * createRecorder() {
	return NEW RecorderClass;
}

//-------------------------------------------------------------------------------------------------
// 2026-12-03: a Challenge run's time in its replay's name, Take Command and Conquer, and the
// replay kept beside a save so a loaded game goes on being recorded.
//
// A Challenge is won the moment the mission's script takes the controls for its ending (the camera
// turning round the last objective); the VICTORY banner follows a few seconds later
// (ScriptActions::doVictory).  The run's time is that moment, in the game's own frames, so the
// Escape menu's pauses never count and leaving the replay early changes nothing.  Every go-back - a
// save loaded, a Take Command and Conquer - costs 10 seconds: the name shows the time, the go-backs
// and the total, "(Time 12m 34.57s) (Penalty 2 x 10s) (Total 12m 54.57s)".  The game's own quick
// saves every 30 seconds cost nothing.  The go-backs ride in the header's "quit early" byte, which
// EA never wrote, so a replay taken command of again carries them on.
//-------------------------------------------------------------------------------------------------

static const UnsignedInt RUN_PENALTY_FRAMES = 10 * LOGICFRAMES_PER_SECOND;
static const char TAKEN_COMMAND_PREFIX[] = "(Taken Command and Conquer) ";
static const char REPLAY_SO_FAR_MAGIC[ 8 ] = { 'Z', 'H', 'R', 'S', 'O', 'F', 'A', 'R' };
static const UnsignedInt REPLAY_SO_FAR_VERSION = 1;
/// the longest path a replay or its quick saves are given: Windows' 260, less room to spare
static const Int REPLAY_PATH_ROOM = 250;
/// what the run's time and penalty add to a name when it is won: " (Time 1h 02m 03.45s) (Penalty 255 x 10s) (Total ...)"
static const Int RUN_SUFFIX_ROOM = 72;

/// the CRC messages on their way to the logic
static void collectPendingCRCs( GameMessageList *list, std::vector< GameMessage * > &out )
{
	for( GameMessage *msg = list != NULL ? list->getFirstMessage() : NULL; msg != NULL; msg = msg->next() )
		if( msg->getType() == GameMessage::MSG_LOGIC_CRC && msg->getArgumentCount() >= 2 )
			out.push_back( msg );
}

/// unattended test only: "58:F" in ZH_REPLAY_AUTOTEST names any recorded run that is won, as a Challenge's is
static Bool runNamingTest( void )
{
	static Int wanted = -1;
	if( wanted < 0 )
	{
		wanted = 0;
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		for( const char *at = spec; at != NULL && *at != 0; )
		{
			if( strncmp( at, "58:", 3 ) == 0 )
				wanted = 1;
			at = strchr( at, ',' );
			if( at != NULL )
				++at;
		}
	}
	return wanted == 1;
}

AsciiString RecorderClass::formatRunTime( UnsignedInt frames )
{
	const UnsignedInt hundredths = (UnsignedInt)( ( (unsigned long long)frames * 100ULL ) / (unsigned long long)LOGICFRAMES_PER_SECOND );
	const UnsignedInt hours = hundredths / 360000;
	const UnsignedInt minutes = ( hundredths / 6000 ) % 60;
	const UnsignedInt seconds = ( hundredths / 100 ) % 60;
	const UnsignedInt rest = hundredths % 100;
	AsciiString text;
	if( hours > 0 )
		text.format( "%uh %02um %02u.%02us", hours, minutes, seconds, rest );
	else
		text.format( "%um %02u.%02us", minutes, seconds, rest );
	return text;
}

void RecorderClass::noteRunWin( UnsignedInt frame )
{
	if( m_mode != RECORDERMODETYPE_RECORD || m_file == NULL || m_runWinFrame != 0 )
		return;
	if( runNamingTest() )
		m_recChallenge = TRUE;
	m_runWinFrame = frame;
	DEBUG_LOG(( "RUN WON at frame %u (%s) with %u go-backs, recording '%s'%s\n", frame, formatRunTime( frame ).str(), m_runGoBacks,
		m_fileName.str(), m_recChallenge ? "" : " (not a Challenge: its name stays)" ));
}

/// the name, made short enough for its folder: "General " goes from the generals' names first, then the end
static std::string fitReplayName( const std::string &dir, std::string name, Int reserve )
{
	const Int room = REPLAY_PATH_ROOM - (Int)dir.length() - reserve - 6;		// ".saves", the longer of the two
	if( (Int)name.length() <= room )
		return name;
	for( size_t at = name.find( "General " ); at != std::string::npos && (Int)name.length() > room; at = name.find( "General " ) )
		name.erase( at, 8 );
	if( room > 8 && (Int)name.length() > room )
		name.resize( room );
	return name;
}

/// the first free name of "<name>", "<name> (2)", ... in the replay folder, with the extension
static std::string freeReplayName( const std::string &dir, const std::string &name, const std::string &extension )
{
	for( Int n = 1; n < 1000; ++n )
	{
		std::string candidate = name;
		if( n > 1 )
		{
			char number[ 16 ];
			snprintf( number, sizeof( number ), " (%d)", n );
			candidate += number;
		}
		candidate += extension;
		const std::string path = dir + candidate;
		FILE *fp = zh_fopen( path.c_str(), "rb" );
		if( fp == NULL )
			return candidate;
		fclose( fp );
	}
	return name + extension;
}

void RecorderClass::nameRunWithItsTime( void )
{
	if( !m_recChallenge || m_runWinFrame == 0 || m_fileName.isEmpty() )
		return;
	const std::string extension = getReplayExtention().str();
	std::string base = m_fileName.str();
	if( base.length() > extension.length() && base.compare( base.length() - extension.length(), extension.length(), extension ) == 0 )
		base.resize( base.length() - extension.length() );
	if( base == lastReplayFileName )
		base = "Last Replay";
	char suffix[ 128 ];
	if( m_runGoBacks > 0 )
		snprintf( suffix, sizeof( suffix ), " (Time %s) (Penalty %u x 10s) (Total %s)", formatRunTime( m_runWinFrame ).str(), m_runGoBacks,
			formatRunTime( m_runWinFrame + m_runGoBacks * RUN_PENALTY_FRAMES ).str() );
	else
		snprintf( suffix, sizeof( suffix ), " (Time %s)", formatRunTime( m_runWinFrame ).str() );
	const std::string dir = getReplayDir().str();
	const std::string target = freeReplayName( dir, fitReplayName( dir, base, (Int)strlen( suffix ) + 6 ) + suffix, extension );
	const std::string from = dir + m_fileName.str(), to = dir + target;
	if( zh_rename( from.c_str(), to.c_str() ) != 0 )
	{
		DEBUG_LOG(( "RUN WON: '%s' could not be renamed '%s'; it keeps its name\n", from.c_str(), target.c_str() ));
		return;
	}
	// its quick saves with it
	const AsciiString savesFrom = QuickSaves_pathFor( AsciiString( from.c_str() ) ), savesTo = QuickSaves_pathFor( AsciiString( to.c_str() ) );
	FILE *saves = zh_fopen( savesFrom.str(), "rb" );
	if( saves != NULL )
	{
		fclose( saves );
		if( zh_rename( savesFrom.str(), savesTo.str() ) != 0 )
			DEBUG_LOG(( "RUN WON: its quick saves '%s' could not be renamed\n", savesFrom.str() ));
	}
	DEBUG_LOG(( "RUN WON: '%s' is '%s' now\n", m_fileName.str(), target.c_str() ));
	m_fileName = target.c_str();
}

/** 2026-12-11 G18: with Keep Every Replay off, a recording in a file of its own - a Challenge
	* run's, a taken game's - is renamed the Last Replay, its quick saves with it, as a skirmish's is the Last Replay from the
	* start.  The Last Replay it takes the place of is the one the next match would have written over.  A file that cannot be
	* moved keeps its name. */
void RecorderClass::replayNotKept( void )
{
	AsciiString last = getLastReplayFileName();
	last.concat( getReplayExtention() );
	if( m_fileName.isEmpty() || m_fileName.compareNoCase( last ) == 0 || TheLocalFileSystem == NULL )
		return;
	const AsciiString dir = getReplayDir();
	AsciiString from = dir, to = dir;
	from.concat( m_fileName );
	to.concat( last );
	QuickSaves_deleteAlong( to );
	if( TheLocalFileSystem->doesFileExist( to.str() ) && !TheLocalFileSystem->deleteFile( to.str() ) )
	{
		DEBUG_LOG(( "REPLAY NOT KEPT: the Last Replay '%s' could not make room; '%s' keeps its name\n", to.str(), from.str() ));
		return;
	}
	if( zh_rename( from.str(), to.str() ) != 0 )
	{
		DEBUG_LOG(( "REPLAY NOT KEPT: '%s' could not be renamed '%s'; it keeps its name\n", from.str(), to.str() ));
		return;
	}
	const AsciiString savesFrom = QuickSaves_pathFor( from ), savesTo = QuickSaves_pathFor( to );
	if( TheLocalFileSystem->doesFileExist( savesFrom.str() ) && zh_rename( savesFrom.str(), savesTo.str() ) != 0 )
		DEBUG_LOG(( "REPLAY NOT KEPT: its quick saves '%s' could not be renamed\n", savesFrom.str() ));
	DEBUG_LOG(( "REPLAY NOT KEPT: '%s' is the Last Replay now\n", m_fileName.str() ));
	m_fileName = last;
}

Bool RecorderClass::continueRecording( const AsciiString &fileName, const ReplaySoFar &so )
{
	AsciiString dir = getReplayDir();
	TheFileSystem->createDirectory( dir );
	AsciiString path = dir;
	path.concat( fileName );
	FILE *fp = zh_fopen( path.str(), "wb" );
	if( fp == NULL )
	{
		DEBUG_LOG(( "REPLAY GOES ON: '%s' cannot be written; the game goes on unrecorded\n", path.str() ));
		return FALSE;
	}
	m_file = fp;
	m_fileName = fileName;
	m_mode = RECORDERMODETYPE_RECORD;
	m_originalGameMode = so.gameMode;
	theReplayQueue.start( m_file );
	theReplayBytes = 0;
	writeReplayHeader( so.gameOptions, so.localIndex, so.difficulty, so.gameMode, so.rankPoints, so.maxFPS );
	if( !so.commands.empty() )
		replayAppend( &so.commands[ 0 ], so.commands.size() );
	m_recChallenge = so.challenge;
	m_runWinFrame = 0;
	m_runGoBacks = so.goBacks;
	// the first quick save at once, on the frame the game goes on from (QuickSaves.h)
	QuickSaves_continueRecording( path, so.frame );
	DEBUG_LOG(( "REPLAY GOES ON from frame %u into '%s': %u bytes of commands carried, %u go-backs, %s\n", so.frame, fileName.str(),
		(UnsignedInt)so.commands.size(), so.goBacks, so.challenge ? "a Challenge run" : "not a Challenge" ));
	return TRUE;
}

/** Take Command and Conquer (Recorder.h): the commands of every frame run so far are the ones before the file's
	* read position, less the next command's frame number, which is read ahead of its frame. */
Bool RecorderClass::takeCommand() {
	if (m_mode != RECORDERMODETYPE_PLAYBACK)
		return FALSE;
	ReplaySoFar so;
	so.frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	so.goBacks = m_playGoBacks + 1;
	so.challenge = isChallengeMatchStarting( m_originalGameMode );
	so.gameOptions = m_playGameOptions;
	so.localIndex = m_playLocalIndex;
	so.difficulty = m_playDifficulty;
	so.gameMode = m_originalGameMode;
	so.rankPoints = m_playRankPoints;
	so.maxFPS = m_playMaxFPS;
	Bool read = FALSE;
	if (m_file != NULL) {
		// a playback resumed at the end of its commands has read no frame number ahead (QuickSaves_resumeAt)
		const long here = ftell(m_file);
		const long cut = m_nextFrame == (UnsignedInt)-1 ? here : here - (long)sizeof(UnsignedInt);
		if (cut >= (long)m_playCommandsStart && fseek(m_file, (long)m_playCommandsStart, SEEK_SET) == 0) {
			so.commands.resize( (size_t)( cut - (long)m_playCommandsStart ) );
			read = so.commands.empty() || fread(&so.commands[0], so.commands.size(), 1, m_file) == 1;
		}
		fclose(m_file);
		m_file = NULL;
	}
	m_fileName.clear();
	m_nextFrame = -1;
	m_mode = RECORDERMODETYPE_NONE;
	DEBUG_LOG(("RecorderClass::takeCommand - the replay is put away on frame %u, its game goes on\n", so.frame));
	if (!read) {
		DEBUG_LOG(("TAKE COMMAND AND CONQUER: the replay's commands could not be read back; the game goes on unrecorded\n"));
		return FALSE;
	}
	// (rs1) a replay of the builds of 2026-12-03 goes on in this build's numbering, its new replay all in one
	if (m_playKeysOneHigher)
		upgradeOrdersIntoThisNumbering( so.commands );

	// "(Taken Command and Conquer) <the replay's name> <date and time>": its own result and an earlier take's
	// prefix and time left out of the name
	const std::string extension = getReplayExtention().str();
	std::string base = m_currentReplayFilename.str();
	if (base.length() > extension.length() && base.compare(base.length() - extension.length(), extension.length(), extension) == 0)
		base.resize(base.length() - extension.length());
	if (base == lastReplayFileName)
		base = "Last Replay";
	if (base.compare(0, strlen(TAKEN_COMMAND_PREFIX), TAKEN_COMMAND_PREFIX) == 0)
		base.erase(0, strlen(TAKEN_COMMAND_PREFIX));
	const size_t timed = base.find(" (Time ");
	if (timed != std::string::npos)
		base.resize(timed);
	// an earlier take's " YYYY-MM-DD HH.MM.SS"
	if (base.length() > 20) {
		const std::string tail = base.substr(base.length() - 20);
		Bool stamp = tail[0] == ' ' && tail[5] == '-' && tail[8] == '-' && tail[11] == ' ' && tail[14] == '.' && tail[17] == '.';
		for (size_t i = 1; stamp && i < tail.length(); ++i)
			if (i != 5 && i != 8 && i != 11 && i != 14 && i != 17 && !isdigit((unsigned char)tail[i]))
				stamp = FALSE;
		if (stamp)
			base.resize(base.length() - 20);
	}
	WallClockTime now;
	getLocalWallClock(&now);
	char stamp[32];
	snprintf(stamp, sizeof(stamp), " %04d-%02d-%02d %02d.%02d.%02d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
	const std::string dir = getReplayDir().str();
	const std::string name = freeReplayName(dir, TAKEN_COMMAND_PREFIX + fitReplayName(dir, base, RUN_SUFFIX_ROOM + (Int)strlen(TAKEN_COMMAND_PREFIX) + (Int)strlen(stamp)) + stamp, extension);
	// (2026-12-11; G20) the watched replay's saves before this frame go first into the new one's file, so its
	// timeline keeps every dot from the start - only when its commands go on as they lie in the file (not renumbered)
	if (!m_playKeysOneHigher) {
		AsciiString watched = getReplayDir();
		watched.concat(m_currentReplayFilename);
		QuickSaves_carryFrom(watched, so.frame, m_playCommandsStart);
	}
	if (!continueRecording(AsciiString(name.c_str()), so)) {
		m_mode = RECORDERMODETYPE_NONE;
		return FALSE;
	}
	// The CRC the watched game computed on the last frame and has not handed in yet is marked as computed in
	// playback: recorded so, watching the new replay would take it for its own computed one and compare every CRC
	// after it with the one before.  It goes in as the match's own was, on this frame, where the watched replay had
	// its recorded twin; the computed message goes.
	{
		std::vector< GameMessage * > pending;
		collectPendingCRCs( TheCommandList, pending );
		collectPendingCRCs( TheMessageStream, pending );
		for (size_t i = 0; i < pending.size(); ++i) {
			GameMessage *recorded = newInstance( GameMessage )( GameMessage::MSG_LOGIC_CRC );
			recorded->friend_setPlayerIndex( pending[i]->getPlayerIndex() );
			recorded->appendIntegerArgument( pending[i]->getArgument( 0 )->integer );
			recorded->appendBooleanArgument( FALSE );
			writeToFile( recorded );
			recorded->deleteInstance();
			pending[i]->deleteInstance();
		}
		if (!pending.empty())
			DEBUG_LOG(("TAKE COMMAND AND CONQUER: %u CRC(s) still on their way recorded as the match's own\n", (UnsignedInt)pending.size()));
	}
	DEBUG_LOG(("TAKE COMMAND AND CONQUER at frame %u: '%s' goes on as '%s' (%u go-backs)\n", so.frame, m_currentReplayFilename.str(), name.c_str(), so.goBacks));
	return TRUE;
}

AsciiString RecorderClass::replaySoFarPath( const AsciiString &savePath )
{
	AsciiString path = savePath;
	path.concat( ".replay" );
	return path;
}

template <typename T> static Bool soFarWrite( FILE *fp, const T &value ) { return fwrite( &value, sizeof( value ), 1, fp ) == 1; }
template <typename T> static Bool soFarRead( FILE *fp, T &value ) { return fread( &value, sizeof( value ), 1, fp ) == 1; }

/** (2026-12-11; G20) The live rewind (QuickSaves.cpp): what the replay held on the frame of the quick save it goes
	* back to - the commands from past the header up to the save's offset, which is where that frame's own begin - with
	* this recording's game, its run and its go-backs, as a save's replay so far holds them.  The checksums the match had
	* posted and not yet recorded there are not among them: the rewind posts them again from the save, and they go into
	* the replay on that frame, as they did the first time. */
Bool RecorderClass::replaySoFarAt( UnsignedInt frame, UnsignedInt commandOffset, ReplaySoFar &so )
{
	if( m_mode != RECORDERMODETYPE_RECORD || m_file == NULL || m_fileName.isEmpty() || commandOffset < m_recCommandsStart )
		return FALSE;
	theReplayQueue.flush();
	if( commandOffset > theReplayBytes )
		return FALSE;
	AsciiString path = getReplayDir();
	path.concat( m_fileName );
	so.commands.clear();
	Bool read = FALSE;
	FILE *in = zh_fopen( path.str(), "rb" );
	if( in != NULL )
	{
		if( fseek( in, (long)m_recCommandsStart, SEEK_SET ) == 0 )
		{
			so.commands.resize( commandOffset - m_recCommandsStart );
			read = so.commands.empty() || fread( &so.commands[ 0 ], so.commands.size(), 1, in ) == 1;
		}
		fclose( in );
	}
	if( !read )
	{
		DEBUG_LOG(( "REWIND: '%s' could not be read back to byte %u\n", path.str(), commandOffset ));
		return FALSE;
	}
	so.frame = frame;
	so.goBacks = m_runGoBacks;
	so.challenge = m_recChallenge;
	so.gameOptions = m_recGameOptions;
	so.localIndex = m_recLocalIndex;
	so.difficulty = m_recDifficulty;
	so.gameMode = m_recGameMode;
	so.rankPoints = m_recRankPoints;
	so.maxFPS = m_recMaxFPS;
	return TRUE;
}

void RecorderClass::writeReplaySoFar( const AsciiString &savePath )
{
	if( m_mode != RECORDERMODETYPE_RECORD || m_file == NULL || m_fileName.isEmpty() || TheGameLogic == NULL )
		return;
	// everything recorded so far on the disk, and read back from past the header
	theReplayQueue.flush();
	AsciiString path = getReplayDir();
	path.concat( m_fileName );
	std::vector< char > commands;
	FILE *in = zh_fopen( path.str(), "rb" );
	Bool read = FALSE;
	if( in != NULL )
	{
		if( theReplayBytes >= m_recCommandsStart && fseek( in, (long)m_recCommandsStart, SEEK_SET ) == 0 )
		{
			commands.resize( theReplayBytes - m_recCommandsStart );
			read = commands.empty() || fread( &commands[ 0 ], commands.size(), 1, in ) == 1;
		}
		fclose( in );
	}
	// the CRC the game computed on the last frame goes into the replay on this one, after the save: carried so, the
	// replay of the loaded game compares it as the match's did (the load drops it from the message stream)
	if( read )
	{
		std::vector< GameMessage * > pending;
		collectPendingCRCs( TheCommandList, pending );
		collectPendingCRCs( TheMessageStream, pending );
		if( !pending.empty() )
		{
			std::vector< char > captured;
			theReplayCapture = &captured;
			for( size_t i = 0; i < pending.size(); ++i )
				writeToFile( pending[ i ] );
			theReplayCapture = NULL;
			commands.insert( commands.end(), captured.begin(), captured.end() );
		}
	}
	const AsciiString soFarPath = replaySoFarPath( savePath );
	if( !read )
	{
		DEBUG_LOG(( "REPLAY SO FAR: '%s' could not be read back; no replay beside '%s'\n", path.str(), savePath.str() ));
		return;
	}
	FILE *out = zh_fopen( soFarPath.str(), "wb" );
	if( out == NULL )
	{
		DEBUG_LOG(( "REPLAY SO FAR: '%s' cannot be written\n", soFarPath.str() ));
		return;
	}
	const UnsignedInt frame = TheGameLogic->getFrame();
	const UnsignedByte challenge = m_recChallenge ? 1 : 0;
	const UnsignedInt optionsLength = (UnsignedInt)m_recGameOptions.getLength();
	const UnsignedInt commandsLength = (UnsignedInt)commands.size();
	Bool ok = fwrite( REPLAY_SO_FAR_MAGIC, sizeof( REPLAY_SO_FAR_MAGIC ), 1, out ) == 1 && soFarWrite( out, REPLAY_SO_FAR_VERSION )
		&& soFarWrite( out, frame ) && soFarWrite( out, m_runGoBacks ) && soFarWrite( out, challenge )
		&& soFarWrite( out, m_recLocalIndex ) && soFarWrite( out, m_recDifficulty ) && soFarWrite( out, m_recGameMode )
		&& soFarWrite( out, m_recRankPoints ) && soFarWrite( out, m_recMaxFPS )
		&& soFarWrite( out, optionsLength ) && ( optionsLength == 0 || fwrite( m_recGameOptions.str(), optionsLength, 1, out ) == 1 )
		&& soFarWrite( out, commandsLength ) && ( commandsLength == 0 || fwrite( &commands[ 0 ], commandsLength, 1, out ) == 1 );
	ok = ( fclose( out ) == 0 ) && ok;
	DEBUG_LOG(( "REPLAY SO FAR beside '%s': frame %u, %u bytes of commands, %u go-backs%s\n", savePath.str(), frame, commandsLength,
		m_runGoBacks, ok ? "" : " - WRITING FAILED" ));
}

Bool RecorderClass::readReplaySoFar( const AsciiString &savePath, ReplaySoFar &so )
{
	FILE *in = zh_fopen( replaySoFarPath( savePath ).str(), "rb" );
	if( in == NULL )
		return FALSE;
	char magic[ sizeof( REPLAY_SO_FAR_MAGIC ) ];
	UnsignedInt version = 0, optionsLength = 0, commandsLength = 0;
	UnsignedByte challenge = 0;
	Bool ok = fread( magic, sizeof( magic ), 1, in ) == 1 && memcmp( magic, REPLAY_SO_FAR_MAGIC, sizeof( magic ) ) == 0
		&& soFarRead( in, version ) && version == REPLAY_SO_FAR_VERSION
		&& soFarRead( in, so.frame ) && soFarRead( in, so.goBacks ) && soFarRead( in, challenge )
		&& soFarRead( in, so.localIndex ) && soFarRead( in, so.difficulty ) && soFarRead( in, so.gameMode )
		&& soFarRead( in, so.rankPoints ) && soFarRead( in, so.maxFPS ) && soFarRead( in, optionsLength ) && optionsLength < 65536;
	if( ok )
	{
		std::vector< char > options( optionsLength + 1, 0 );
		ok = optionsLength == 0 || fread( &options[ 0 ], optionsLength, 1, in ) == 1;
		so.gameOptions = &options[ 0 ];
	}
	ok = ok && soFarRead( in, commandsLength ) && commandsLength < 512u * 1024u * 1024u;
	if( ok )
	{
		so.commands.resize( commandsLength );
		ok = commandsLength == 0 || fread( &so.commands[ 0 ], commandsLength, 1, in ) == 1;
	}
	fclose( in );
	so.challenge = challenge != 0;
	if( !ok )
		DEBUG_LOG(( "REPLAY SO FAR: '%s' is not one this build reads\n", replaySoFarPath( savePath ).str() ));
	return ok;
}

Bool RecorderClass::continueAfterLoad( const ReplaySoFar &soFar )
{
	if( TheGameLogic == NULL || m_mode == RECORDERMODETYPE_RECORD || m_mode == RECORDERMODETYPE_PLAYBACK )
		return FALSE;
	if( TheGameLogic->getFrame() != soFar.frame )
	{
		DEBUG_LOG(( "REPLAY GOES ON: the save stands on frame %u, its replay so far on %u - not this save's; unrecorded\n",
			TheGameLogic->getFrame(), soFar.frame ));
		return FALSE;
	}
	ReplaySoFar so = soFar;
	so.goBacks = soFar.goBacks + 1;		// the load is a go-back
	AsciiString name;
	if( so.challenge && isChallengeMatchStarting( GAME_SINGLE_PLAYER ) )
		name = challengeReplayFileName( (GameDifficulty)so.difficulty, getReplayDir(), getReplayExtention().str() );
	else
		name = getLastReplayFileName();
	name.concat( getReplayExtention() );
	return continueRecording( name, so );
}
