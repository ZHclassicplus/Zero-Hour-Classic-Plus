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

// FILE: QuickSaves.cpp ///////////////////////////////////////////////////////////////////////////
// 2026-12-01: the replay's quick saves (QuickSaves.h).
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"
#include "Lib/Clock.h"
#include "Zstd/zstd.h"		// Libraries/Source/Compression/Zstd
#include "zhio.h"
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <set>
#include <map>
#include <algorithm>
#include <atomic>
#include <stddef.h>
#include "Common/JobSystem.h"
#include "Common/LogicThread.h"
#include "Common/QuickSaves.h"
#include "Common/XferLoad.h"
#include "Common/XferSave.h"
#include "GameClient/CampaignManager.h"
#include "Common/Team.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/LocalFileSystem.h"
#include "Common/MessageStream.h"
#include "Common/Recorder.h"
#include "Common/RandomValue.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"		// (G27) the script's hold on the controls

/* (G509) A place in a .saves file.  A long is 32 bits in Windows' C library: past 2 GB ftell fails, and not one of the file's saves was found any
	 more - "Nothing to rewind to yet", and a replay without its match's saves.  With a hundred armies (14 MB every thirty seconds) the file is
	 that long after a good hour. */
#if defined(_WIN32)
static Int64 placeIn( FILE *fp ) { return _ftelli64( fp ); }
static Bool goTo( FILE *fp, Int64 place, int from ) { return _fseeki64( fp, place, from ) == 0; }
#else
static Int64 placeIn( FILE *fp ) { return (Int64)ftello( fp ); }
static Bool goTo( FILE *fp, Int64 place, int from ) { return fseeko( fp, (off_t)place, from ) == 0; }
#endif

/** (G509) Whether the drive the replays lie on has room for more saves.  Three hours of a hundred armies are five gigabytes of them; on a full
	* drive the replay itself, the settings and Windows come to harm. */
static const UnsignedInt64 QUICK_SAVES_LEAVE_FREE = (UnsignedInt64)1 << 30;
static Bool driveHasRoom( void )
{
#if defined(_WIN32)
	ULARGE_INTEGER left;
	if( GetDiskFreeSpaceExA( TheRecorder->getReplayDir().str(), &left, NULL, NULL ) && left.QuadPart < QUICK_SAVES_LEAVE_FREE )
		return FALSE;
#endif
	return TRUE;
}

/** (G509) Every how many of the earlier saves goes along over a rewind: they are held in memory until they are written again, so all of them
	* while they are a gigabyte or less, else every second one, every third one, and so on. */
static size_t carriedStep( const std::vector< QuickSaveEntry > &saves, const std::vector< size_t > &which )
{
	UnsignedInt64 bytes = 0;
	for( size_t i = 0; i < which.size(); ++i )
		bytes += saves[ which[ i ] ].packedSize;
	return 1 + (size_t)( bytes >> 30 );
}

//-------------------------------------------------------------------------------------------------
// The file
//-------------------------------------------------------------------------------------------------
static const char QUICK_SAVE_FILE_MAGIC[ 8 ] = { 'Z', 'H', 'Q', 'S', 'A', 'V', 'E', 'S' };
static const UnsignedInt QUICK_SAVE_FILE_VERSION = 1;
static const char QUICK_SAVE_ENTRY_MAGIC[ 4 ] = { 'Q', 'S', 'V', '1' };
/// Zstandard's level for a save: level 3 packs a Mirror Madness save in about 11 ms on two slow cores
static const Int QUICK_SAVE_PACK_LEVEL = 3;

struct QuickSaveFileHeader
{
	char magic[ 8 ];
	UnsignedInt version;
	UnsignedInt exeCRC;						///< the build that made the saves (a save fits only its own build)
	UnsignedInt iniCRC;
	UnsignedInt seed;							///< the match's seed, the logic random stream's base
	UnsignedInt framesPerSecond;	///< logic frames a second
	UnsignedInt saveFrames;				///< frames between two saves
};

struct QuickSaveEntryHeader
{
	char magic[ 4 ];
	UnsignedInt frame;
	UnsignedInt commandOffset;
	GameLogicRandomState random;
	UnsignedInt exact;
	UnsignedInt postedCount;			///< then each: Int checksum, UnsignedInt flag
	UnsignedInt blockCount;				///< then each: a length byte, the name, UnsignedInt size, UnsignedInt hash
	UnsignedInt rawSize;
	UnsignedInt packedSize;				///< then the packed save
	UnsignedInt rawHash;
};

UnsignedInt QuickSaves_hash( const char *bytes, size_t count )
{
	UnsignedInt hash = 2166136261u;
	for( size_t i = 0; i < count; ++i )
	{
		hash ^= (UnsignedByte)bytes[ i ];
		hash *= 16777619u;
	}
	return hash;
}

AsciiString QuickSaves_pathFor( const AsciiString &replayPath )
{
	AsciiString path = replayPath;
	const char *dot = strrchr( path.str(), '.' );
	const char *slash = strrchr( path.str(), '\\' );
	const char *other = strrchr( path.str(), '/' );
	if( other > slash )
		slash = other;
	std::string stem( path.str() );
	if( dot != NULL && ( slash == NULL || dot > slash ) )
		stem.resize( (size_t)( dot - path.str() ) );
	stem += ".saves";
	return AsciiString( stem.c_str() );
}

Bool QuickSaves_blocksOf( const std::vector< char > &save, std::vector< QuickSaveBlock > &out )
{
	out.clear();
	size_t pos = 0;
	while( pos < save.size() )
	{
		const UnsignedByte length = (UnsignedByte)save[ pos ];
		if( pos + 1 + length > save.size() )
			return FALSE;
		QuickSaveBlock block;
		block.name.assign( &save[ pos + 1 ], length );
		pos += 1 + length;
		if( block.name == "SG_EOF" )
			return pos == save.size();
		Int size = 0;
		if( pos + sizeof( size ) > save.size() )
			return FALSE;
		memcpy( &size, &save[ pos ], sizeof( size ) );
		pos += sizeof( size );
		if( size < 0 || pos + (size_t)size > save.size() )
			return FALSE;
		block.size = (UnsignedInt)size;
		block.hash = QuickSaves_hash( size > 0 ? &save[ pos ] : NULL, (size_t)size );
		out.push_back( block );
		pos += (size_t)size;
	}
	return FALSE;
}

/// (G532) the match memory's block; in a save from before the first beta it has another name, of 17 letters too (GameState::findBlockInfoByToken)
static Bool isMatchMemory( const char *name )
{
	return strcasecmp( name, "CHUNK_MatchMemory" ) == 0 || ( strlen( name ) == 17 && _strnicmp( name, "CHUNK_Pe", 8 ) == 0 );
}

Bool QuickSaves_isLogicBlock( const std::string &name )
{
	static const char *const logic[] =
	{
		"CHUNK_Campaign", "CHUNK_TerrainLogic", "CHUNK_TeamFactory", "CHUNK_Players", "CHUNK_GameLogic",
		"CHUNK_WeaponStore", "CHUNK_ScriptEngine", "CHUNK_SidesList", "CHUNK_Partition"
	};
	for( size_t i = 0; i < sizeof( logic ) / sizeof( logic[ 0 ] ); ++i )
		if( strcasecmp( name.c_str(), logic[ i ] ) == 0 )
			return TRUE;
	return isMatchMemory( name.c_str() );
}

/// where each block lies in a save's bytes: its first byte and its size
static Bool blockSpans( const std::vector< char > &save, std::vector< std::pair< std::string, std::pair< size_t, size_t > > > &out )
{
	out.clear();
	size_t pos = 0;
	while( pos < save.size() )
	{
		const UnsignedByte length = (UnsignedByte)save[ pos ];
		if( pos + 1 + length > save.size() )
			return FALSE;
		const std::string name( &save[ pos + 1 ], length );
		pos += 1 + length;
		if( name == "SG_EOF" )
			return pos == save.size();
		Int size = 0;
		if( pos + sizeof( size ) > save.size() )
			return FALSE;
		memcpy( &size, &save[ pos ], sizeof( size ) );
		pos += sizeof( size );
		if( size < 0 || pos + (size_t)size > save.size() )
			return FALSE;
		out.push_back( std::make_pair( name, std::make_pair( pos, (size_t)size ) ) );
		pos += (size_t)size;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
// The writer: packs each save with Zstandard, unpacks it again and compares, then appends its entry
//-------------------------------------------------------------------------------------------------
class QuickSaveWriter
{
public:
	struct Job
	{
		QuickSaveEntryHeader head;
		std::vector< std::pair< Int, Bool > > posted;
		std::vector< char > raw;
		Bool whole;							///< (G20) raw is an entry ready as the file holds it (a save carried over a rewind)
	};
	static QuickSaveWriter &get( void )
	{
		static QuickSaveWriter *writer = new QuickSaveWriter();		// never destroyed: the thread sleeps until the program ends
		return *writer;
	}
	/// a new file at the path, its header written; FALSE when it cannot be made
	Bool open( const AsciiString &path, const QuickSaveFileHeader &header )
	{
		flush();
		std::lock_guard< std::mutex > lock( m_mutex );
		if( m_file != NULL )
			fclose( m_file );
		m_file = zh_fopen( path.str(), "wb" );
		if( m_file == NULL )
			return FALSE;
		if( fwrite( &header, sizeof( header ), 1, m_file ) != 1 || fflush( m_file ) != 0 )
		{
			fclose( m_file );
			m_file = NULL;
			return FALSE;
		}
		m_written = m_packedBytes = m_rawBytes = 0.0;
		m_saves = m_failed = 0;
		m_packTicks = 0;
		return TRUE;
	}
	void add( Job &job )
	{
		std::unique_lock< std::mutex > lock( m_mutex );
		m_jobs.push_back( Job() );
		m_jobs.back().head = job.head;
		m_jobs.back().posted.swap( job.posted );
		m_jobs.back().raw.swap( job.raw );
		m_jobs.back().whole = FALSE;
		m_wake.notify_one();
	}
	/// (2026-12-11; G20) an entry written as it is: a save of the match before a rewind, carried into the new file
	void addWhole( UnsignedInt frame, std::vector< char > &entry )
	{
		std::unique_lock< std::mutex > lock( m_mutex );
		m_jobs.push_back( Job() );
		memset( &m_jobs.back().head, 0, sizeof( m_jobs.back().head ) );
		m_jobs.back().head.frame = frame;
		m_jobs.back().raw.swap( entry );
		m_jobs.back().whole = TRUE;
		m_wake.notify_one();
	}
	void flush( void )
	{
		std::unique_lock< std::mutex > lock( m_mutex );
		m_done.wait( lock, [ this ]() { return m_jobs.empty() && !m_busy; } );
	}
	/// every save written and the file closed
	void close( Int &saves, Int &failed, double &rawBytes, double &packedBytes, double &packMs )
	{
		flush();
		std::lock_guard< std::mutex > lock( m_mutex );
		if( m_file != NULL )
			fclose( m_file );
		m_file = NULL;
		saves = m_saves;
		failed = m_failed;
		rawBytes = m_rawBytes;
		packedBytes = m_packedBytes;
		const double frequency = (double)Clock_Ticks_Per_Second();
		packMs = frequency > 0.0 ? (double)m_packTicks * 1000.0 / frequency : 0.0;
	}
	Bool isOpen( void )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		return m_file != NULL;
	}
	/// the last save's buffer once it is packed, for the next save to be written into: room already made
	/// is written over rather than made and zeroed again (XferSave::openInMemory)
	void takeSpare( std::vector< char > &out )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		out.swap( m_spare );
		m_spare.clear();
	}
	/// a buffer no save is written from, back as the spare if it has more room
	void giveSpare( std::vector< char > &in )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		if( in.capacity() > m_spare.capacity() )
			m_spare.swap( in );
	}

private:
	QuickSaveWriter( void ) : m_file( NULL ), m_busy( FALSE ), m_written( 0.0 ), m_packedBytes( 0.0 ), m_rawBytes( 0.0 ),
		m_saves( 0 ), m_failed( 0 ), m_packTicks( 0 )
	{
		std::thread( [ this ]() { loop(); } ).detach();
	}
	/// the save packed, and checked by unpacking it again; FALSE when it does not come back the same
	static Bool pack( const std::vector< char > &raw, std::vector< char > &packed, std::vector< char > &check )
	{
		if( raw.empty() )
			return FALSE;
		packed.resize( ZSTD_compressBound( raw.size() ) );
		const size_t size = ZSTD_compress( &packed[ 0 ], packed.size(), &raw[ 0 ], raw.size(), QUICK_SAVE_PACK_LEVEL );
		if( ZSTD_isError( size ) )
			return FALSE;
		packed.resize( size );
		check.resize( raw.size() );
		const size_t back = ZSTD_decompress( &check[ 0 ], check.size(), &packed[ 0 ], packed.size() );
		return !ZSTD_isError( back ) && back == raw.size() && memcmp( &check[ 0 ], &raw[ 0 ], raw.size() ) == 0;
	}
	void loop( void )
	{
		JobSystem::placeBesideThePictures( TRUE );		// (G353) a quarter of a second of packing, every thirty seconds
		std::vector< char > packed, check;
		for( ;; )
		{
			Job job;
			{
				std::unique_lock< std::mutex > lock( m_mutex );
				m_wake.wait( lock, [ this ]() { return !m_jobs.empty(); } );
				job.head = m_jobs.front().head;
				job.posted.swap( m_jobs.front().posted );
				job.raw.swap( m_jobs.front().raw );
				job.whole = m_jobs.front().whole;
				m_jobs.pop_front();
				m_busy = TRUE;
			}
			if( job.whole )
			{
				// (G20) a save carried over a rewind: its entry as the old file held it, its replay offset moved already
				Bool ok = FALSE;
				{
					std::lock_guard< std::mutex > lock( m_mutex );
					ok = m_file != NULL && !job.raw.empty() && fwrite( &job.raw[ 0 ], job.raw.size(), 1, m_file ) == 1
						&& fflush( m_file ) == 0;
					if( ok )
					{
						m_written += (double)job.raw.size();
						++m_saves;
					}
					else
						++m_failed;
					m_busy = FALSE;
				}
				DEBUG_LOG(( "QUICK SAVE frame %u carried over: %.2f MB%s\n", job.head.frame, job.raw.size() / 1048576.0,
					ok ? "" : " - FAILED, not written" ));
				m_done.notify_all();
				continue;
			}
			const Int64 start = Clock_Ticks();
			// (G497) a late save asks for some 400 MB here, and what is thrown on this thread would end the game without a word: it goes on without this save
			Bool ok = FALSE;
			std::vector< QuickSaveBlock > blocks;
			try
			{
				ok = pack( job.raw, packed, check ) && QuickSaves_blocksOf( job.raw, blocks );
			}
			catch( ... )
			{
				std::vector< char >().swap( packed );
				std::vector< char >().swap( check );
			}
			const Int64 ticks = Clock_Ticks() - start;
			const size_t rawSize = job.raw.size();		// the buffer goes back for the next save below
			{
				std::lock_guard< std::mutex > lock( m_mutex );
				if( ok && m_file != NULL ) try
				{
					// the entry put together whole first, so it goes down whole or not at all
					std::vector< char > entry;
					QuickSaveEntryHeader head = job.head;
					head.postedCount = (UnsignedInt)job.posted.size();
					head.blockCount = (UnsignedInt)blocks.size();
					head.rawSize = (UnsignedInt)job.raw.size();
					head.packedSize = (UnsignedInt)packed.size();
					head.rawHash = QuickSaves_hash( &job.raw[ 0 ], job.raw.size() );
					append( entry, &head, sizeof( head ) );
					for( size_t i = 0; i < job.posted.size(); ++i )
					{
						const Int value = job.posted[ i ].first;
						const UnsignedInt flag = job.posted[ i ].second ? 1 : 0;
						append( entry, &value, sizeof( value ) );
						append( entry, &flag, sizeof( flag ) );
					}
					for( size_t i = 0; i < blocks.size(); ++i )
					{
						const UnsignedByte length = (UnsignedByte)blocks[ i ].name.size();
						append( entry, &length, sizeof( length ) );
						append( entry, blocks[ i ].name.c_str(), length );
						append( entry, &blocks[ i ].size, sizeof( blocks[ i ].size ) );
						append( entry, &blocks[ i ].hash, sizeof( blocks[ i ].hash ) );
					}
					append( entry, &packed[ 0 ], packed.size() );
					const Int64 from = placeIn( m_file );
					ok = fwrite( &entry[ 0 ], entry.size(), 1, m_file ) == 1 && fflush( m_file ) == 0;
					if( ok )
						m_written += (double)entry.size();
					else
					{
						clearerr( m_file );		// (G509) the next save goes over the piece of this one: behind it no save would be found
						goTo( m_file, from, SEEK_SET );
					}
				}
				catch( ... )
				{
					ok = FALSE;		// no memory for it, and nothing of it written
				}
				else
					ok = FALSE;
				if( ok )
				{
					++m_saves;
					m_rawBytes += (double)job.raw.size();
					m_packedBytes += (double)packed.size();
				}
				else
					++m_failed;
				m_packTicks += ticks;
				m_busy = FALSE;
				if( job.raw.capacity() > m_spare.capacity() )
					m_spare.swap( job.raw );
			}
			const double frequency = (double)Clock_Ticks_Per_Second();
			DEBUG_LOG(( "QUICK SAVE frame %u written: %.2f MB packed to %.2f MB in %.1f ms beside the game%s\n", job.head.frame,
				rawSize / 1048576.0, packed.size() / 1048576.0, frequency > 0.0 ? (double)ticks * 1000.0 / frequency : 0.0,
				ok ? "" : " - FAILED, not written" ));
			m_done.notify_all();
		}
	}
	static void append( std::vector< char > &to, const void *bytes, size_t count )
	{
		if( count == 0 )
			return;
		const size_t at = to.size();
		to.resize( at + count );
		memcpy( &to[ at ], bytes, count );
	}

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::condition_variable m_done;
	std::deque< Job > m_jobs;
	std::vector< char > m_spare;
	FILE *m_file;
	Bool m_busy;
	double m_written;
	double m_packedBytes;
	double m_rawBytes;
	Int m_saves;
	Int m_failed;
	Int64 m_packTicks;
};

//-------------------------------------------------------------------------------------------------
// The replay menus
//-------------------------------------------------------------------------------------------------
void QuickSaves_copyAlong( const AsciiString &fromReplay, const AsciiString &toReplay )
{
	const AsciiString from = QuickSaves_pathFor( fromReplay ), to = QuickSaves_pathFor( toReplay );
	if( TheLocalFileSystem == NULL || !TheLocalFileSystem->doesFileExist( from.str() ) )
		return;
	const Bool copied = TheLocalFileSystem->copyFile( from.str(), to.str(), FALSE );
	DEBUG_LOG(( "QUICK SAVES: '%s' %s '%s'\n", from.str(), copied ? "copied to" : "could NOT be copied to", to.str() ));
}

void QuickSaves_deleteAlong( const AsciiString &replay )
{
	const AsciiString saves = QuickSaves_pathFor( replay );
	if( TheLocalFileSystem == NULL || !TheLocalFileSystem->doesFileExist( saves.str() ) )
		return;
	const Bool deleted = TheLocalFileSystem->deleteFile( saves.str() );
	DEBUG_LOG(( "QUICK SAVES: '%s' %s with its replay\n", saves.str(), deleted ? "deleted" : "could NOT be deleted" ));
}

//-------------------------------------------------------------------------------------------------
// Reading
//-------------------------------------------------------------------------------------------------
/// 2026-12-02: saves of another build are being read - a "51:2" test, or a build on the list below - and the
/// check passes over what this build's newer blocks add at their ends
Bool TheQuickSavesAnyBuildTest = FALSE;

/** 2026-12-02: earlier builds whose saves this build reads as its own.  A build goes on the list only after its
	* saves were jumped through with the "51:2" test and every check matched; what differs is then only what this
	* build's newer blocks add at their ends, which the check passes over, and what a load of the older block works
	* out from the game instead (GameLogic 22: who is beaten already). */
static const UnsignedInt TheCompatibleBuilds[] =
{
	0xB17B09D7,		// rp5j/rp5k/rp5l (2026-12-02): the last round of tests (Skirmish4, Mirror Madness 43)
};

/** (G226, 2026-12-22) From this rules generation on a match's saves are read whatever program and whatever game files made
	* them.  They fitted only their own program and the very same files, so after every update - and after a model somebody added to the
	* game's folder - the rewind points of the matches played before were refused, and such a replay was run through from its start to
	* make new ones: half an hour for a match of 64.  A replay names the rules it was played by and this program keeps to them, and a
	* save's blocks name their versions, older ones being read as what they were; the check at every save still says what differs. */
static const Int READS_SAVES_FROM_GENERATION = 36;

static Bool isCompatibleBuild( UnsignedInt exeCRC )
{
	for( size_t i = 0; i < sizeof( TheCompatibleBuilds ) / sizeof( TheCompatibleBuilds[ 0 ] ); ++i )
		if( TheCompatibleBuilds[ i ] == exeCRC )
			return TRUE;
	return FALSE;
}

Bool QuickSaves_read( const AsciiString &savesPath, std::vector< QuickSaveEntry > &out )
{
	out.clear();
	FILE *fp = zh_fopen( savesPath.str(), "rb" );
	if( fp == NULL )
		return FALSE;
	QuickSaveFileHeader header;
	Bool ok = fread( &header, sizeof( header ), 1, fp ) == 1 && memcmp( header.magic, QUICK_SAVE_FILE_MAGIC, sizeof( header.magic ) ) == 0
		&& header.version == QUICK_SAVE_FILE_VERSION;
	if( !ok )
	{
		DEBUG_LOG(( "QUICK SAVES: '%s' is not a quick saves file this build reads\n", savesPath.str() ));
		fclose( fp );
		return FALSE;
	}
	// 2026-12-02: unattended tests only - "51:2" in ZH_REPLAY_AUTOTEST reads the saves of another build
	// (the same ini), for a build that only adds to the log: a match's own saves are then the truth it is
	// checked against.  Never for watching: a save fits only the build that made it.
	static Int anyBuild = -1;
	extern Bool TheQuickSavesAnyBuildTest;
	TheQuickSavesAnyBuildTest = FALSE;		// this replay's saves decide it, not an earlier replay's
	if( anyBuild < 0 )
	{
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		const char *at = spec != NULL ? strstr( spec, "51:2" ) : NULL;
		anyBuild = at != NULL && ( at == spec || at[ -1 ] == ',' ) && ( at[ 4 ] == 0 || at[ 4 ] == ',' ) ? 1 : 0;
		// (G110e, 2026-12-20) "51:3": the saves are read whatever build and whatever game files made them - a model
		// another engineer added to the game folder changes the ini CRC (GameEngine.cpp checksumModels), and every
		// match saved before it could no longer be jumped through.  The check at each save still tells what differs.
		const char *at3 = spec != NULL ? strstr( spec, "51:3" ) : NULL;
		if( at3 != NULL && ( at3 == spec || at3[ -1 ] == ',' ) && ( at3[ 4 ] == 0 || at3[ 4 ] == ',' ) )
			anyBuild = 2;
	}
	if( header.exeCRC != TheGlobalData->m_exeCRC && isCompatibleBuild( header.exeCRC ) && header.iniCRC == TheGlobalData->m_iniCRC
			&& header.framesPerSecond == (UnsignedInt)LOGICFRAMES_PER_SECOND )
	{
		TheQuickSavesAnyBuildTest = TRUE;
		DEBUG_LOG(( "QUICK SAVES: '%s' was made by an earlier build (exe %08X) whose saves this one (%08X) reads as its own\n",
			savesPath.str(), header.exeCRC, TheGlobalData->m_exeCRC ));
	}
	else if( anyBuild == 1 && header.exeCRC != TheGlobalData->m_exeCRC && header.iniCRC == TheGlobalData->m_iniCRC
			&& header.framesPerSecond == (UnsignedInt)LOGICFRAMES_PER_SECOND )
	{
		TheQuickSavesAnyBuildTest = TRUE;
		DEBUG_LOG(( "QUICK SAVES TEST (51:2): '%s' was made by another build (exe %08X, this one %08X); read anyway\n",
			savesPath.str(), header.exeCRC, TheGlobalData->m_exeCRC ));
	}
	else if( anyBuild == 2 && ( header.exeCRC != TheGlobalData->m_exeCRC || header.iniCRC != TheGlobalData->m_iniCRC )
			&& header.framesPerSecond == (UnsignedInt)LOGICFRAMES_PER_SECOND )
	{
		TheQuickSavesAnyBuildTest = TRUE;
		DEBUG_LOG(( "QUICK SAVES TEST (51:3): '%s' was made by another build or with other game files (exe %08X ini %08X, this one "
			"exe %08X ini %08X); read anyway\n", savesPath.str(), header.exeCRC, header.iniCRC, TheGlobalData->m_exeCRC,
			TheGlobalData->m_iniCRC ));
	}
	else if( ( header.exeCRC != TheGlobalData->m_exeCRC || header.iniCRC != TheGlobalData->m_iniCRC )
			&& header.framesPerSecond == (UnsignedInt)LOGICFRAMES_PER_SECOND
			&& TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= READS_SAVES_FROM_GENERATION )
	{
		TheQuickSavesAnyBuildTest = TRUE;
		DEBUG_LOG(( "QUICK SAVES: '%s' was made by another build or with other game files (exe %08X ini %08X, this one exe %08X ini %08X); "
			"a match of rules generation %d, whose saves are read all the same\n", savesPath.str(), header.exeCRC, header.iniCRC,
			TheGlobalData->m_exeCRC, TheGlobalData->m_iniCRC, TheGameLogic->getRulesGeneration() ));
	}
	else if( header.exeCRC != TheGlobalData->m_exeCRC || header.iniCRC != TheGlobalData->m_iniCRC
			|| header.framesPerSecond != (UnsignedInt)LOGICFRAMES_PER_SECOND )
	{
		DEBUG_LOG(( "QUICK SAVES: '%s' was made by another build (exe %08X ini %08X, this one exe %08X ini %08X)\n", savesPath.str(),
			header.exeCRC, header.iniCRC, TheGlobalData->m_exeCRC, TheGlobalData->m_iniCRC ));
		fclose( fp );
		return FALSE;
	}
	goTo( fp, 0, SEEK_END );
	const Int64 length = placeIn( fp );
	goTo( fp, sizeof( header ), SEEK_SET );
	for( ;; )
	{
		QuickSaveEntryHeader head;
		if( fread( &head, sizeof( head ), 1, fp ) != 1 || memcmp( head.magic, QUICK_SAVE_ENTRY_MAGIC, sizeof( head.magic ) ) != 0 )
			break;
		QuickSaveEntry entry;
		entry.frame = head.frame;
		entry.commandOffset = head.commandOffset;
		entry.random = head.random;
		entry.exact = head.exact != 0;
		entry.rawSize = head.rawSize;
		entry.packedSize = head.packedSize;
		entry.rawHash = head.rawHash;
		Bool whole = head.postedCount < 64 && head.blockCount < 256;
		for( UnsignedInt i = 0; whole && i < head.postedCount; ++i )
		{
			Int value = 0;
			UnsignedInt flag = 0;
			whole = fread( &value, sizeof( value ), 1, fp ) == 1 && fread( &flag, sizeof( flag ), 1, fp ) == 1;
			entry.postedCRCs.push_back( std::make_pair( value, flag != 0 ) );
		}
		for( UnsignedInt i = 0; whole && i < head.blockCount; ++i )
		{
			UnsignedByte nameLength = 0;
			char name[ 256 ];
			QuickSaveBlock block;
			whole = fread( &nameLength, 1, 1, fp ) == 1 && ( nameLength == 0 || fread( name, nameLength, 1, fp ) == 1 )
				&& fread( &block.size, sizeof( block.size ), 1, fp ) == 1 && fread( &block.hash, sizeof( block.hash ), 1, fp ) == 1;
			block.name.assign( name, nameLength );
			entry.blocks.push_back( block );
		}
		entry.packedAt = placeIn( fp );
		if( !whole || entry.packedAt < 0 || entry.packedAt + (Int64)head.packedSize > length )
			break;		// a match that ended in a crash: every whole entry before it stands
		out.push_back( entry );
		goTo( fp, head.packedSize, SEEK_CUR );
	}
	fclose( fp );
	return !out.empty();
}

/// a save's bytes from the .saves file, from plain values only, so the thread beside the game can do it too
static Bool unpackFrom( const char *path, Int64 packedAt, UnsignedInt packedSize, UnsignedInt rawSize, UnsignedInt rawHash,
	std::vector< char > &raw )
{
	raw.clear();
	FILE *fp = zh_fopen( path, "rb" );
	if( fp == NULL )
		return FALSE;
	std::vector< char > packed( packedSize );
	const Bool read = goTo( fp, packedAt, SEEK_SET ) && ( packedSize == 0 || fread( &packed[ 0 ], packedSize, 1, fp ) == 1 );
	fclose( fp );
	if( !read || packedSize == 0 || rawSize == 0 )
		return FALSE;
	raw.resize( rawSize );
	const size_t size = ZSTD_decompress( &raw[ 0 ], raw.size(), &packed[ 0 ], packed.size() );
	if( ZSTD_isError( size ) || size != rawSize || QuickSaves_hash( &raw[ 0 ], raw.size() ) != rawHash )
	{
		raw.clear();
		return FALSE;
	}
	return TRUE;
}

Bool QuickSaves_unpack( const AsciiString &savesPath, const QuickSaveEntry &entry, std::vector< char > &raw )
{
	return unpackFrom( savesPath.str(), entry.packedAt, entry.packedSize, entry.rawSize, entry.rawHash, raw );
}

//-------------------------------------------------------------------------------------------------
// While a replay is watched: the match's save for the next check, unpacked beside the game before the
// replay gets there, so the check on the game's thread only saves the watched game and compares
//-------------------------------------------------------------------------------------------------
class QuickSaveUnpacker
{
public:
	static QuickSaveUnpacker &get( void )
	{
		static QuickSaveUnpacker *unpacker = new QuickSaveUnpacker();		// never destroyed, as the writer
		return *unpacker;
	}
	/// this save unpacked next; a save asked for later takes its place if it is not begun
	void ask( const AsciiString &savesPath, const QuickSaveEntry &entry )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		if( m_asked.frame == entry.frame && m_asked.path == savesPath.str() )
			return;
		m_asked.path = savesPath.str();
		m_asked.frame = entry.frame;
		m_asked.packedAt = entry.packedAt;
		m_asked.packedSize = entry.packedSize;
		m_asked.rawSize = entry.rawSize;
		m_asked.rawHash = entry.rawHash;
		m_asked.waiting = TRUE;
		m_wake.notify_one();
	}
	/// the save of this frame, unpacked: waits while it is still being unpacked; FALSE when it was not asked for
	/// (or could not be read), and the caller unpacks it itself
	Bool take( const AsciiString &savesPath, UnsignedInt frame, std::vector< char > &raw, double &unpackMs )
	{
		const std::string path( savesPath.str() );
		std::unique_lock< std::mutex > lock( m_mutex );
		m_done.wait( lock, [ & ]() { return !( m_asked.waiting && m_asked.frame == frame && m_asked.path == path )
			&& !( m_busy && m_busyFrame == frame && m_busyPath == path ); } );
		if( !m_readyOk || m_readyFrame != frame || m_readyPath != path )
			return FALSE;
		raw.swap( m_ready );
		m_readyOk = FALSE;
		m_readyPath.clear();
		const double frequency = (double)Clock_Ticks_Per_Second();
		unpackMs = frequency > 0.0 ? (double)m_readyTicks * 1000.0 / frequency : 0.0;
		return TRUE;
	}

private:
	struct Asked
	{
		std::string path;
		UnsignedInt frame;
		Int64 packedAt;
		UnsignedInt packedSize;
		UnsignedInt rawSize;
		UnsignedInt rawHash;
		Bool waiting;							///< asked for and not yet begun
	};
	QuickSaveUnpacker( void ) : m_busy( FALSE ), m_busyFrame( 0 ), m_readyOk( FALSE ), m_readyFrame( 0 ), m_readyTicks( 0 )
	{
		m_asked.frame = 0;
		m_asked.packedAt = 0;
		m_asked.packedSize = m_asked.rawSize = m_asked.rawHash = 0;
		m_asked.waiting = FALSE;
		std::thread( [ this ]() { loop(); } ).detach();
	}
	void loop( void )
	{
		std::vector< char > raw;
		for( ;; )
		{
			Asked job;
			{
				std::unique_lock< std::mutex > lock( m_mutex );
				m_wake.wait( lock, [ this ]() { return m_asked.waiting; } );
				job = m_asked;
				m_asked.waiting = FALSE;
				m_busy = TRUE;
				m_busyFrame = job.frame;
				m_busyPath = job.path;
			}
			const Int64 start = Clock_Ticks();
			const Bool ok = unpackFrom( job.path.c_str(), job.packedAt, job.packedSize, job.rawSize, job.rawHash, raw );
			const Int64 ticks = Clock_Ticks() - start;
			{
				std::lock_guard< std::mutex > lock( m_mutex );
				m_busy = FALSE;
				m_busyPath.clear();
				m_ready.swap( raw );		// a save never taken: its room is used for the next
				m_readyOk = ok;
				m_readyFrame = job.frame;
				m_readyPath = job.path;
				m_readyTicks = ticks;
			}
			m_done.notify_all();
		}
	}

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::condition_variable m_done;
	Asked m_asked;
	Bool m_busy;
	UnsignedInt m_busyFrame;
	std::string m_busyPath;
	std::vector< char > m_ready;
	Bool m_readyOk;
	UnsignedInt m_readyFrame;
	std::string m_readyPath;
	Int64 m_readyTicks;
};

//-------------------------------------------------------------------------------------------------
// While a match is played: a save at every dot
//-------------------------------------------------------------------------------------------------
static AsciiString TheQuickSavePath;							///< the .saves file of the match being recorded, "" when none
static Bool TheQuickSaveFileOpen = FALSE;
static UnsignedInt TheQuickSaveNextFrame = QUICK_SAVE_FRAMES;
static Int TheQuickSaveTaken = 0;
static Int TheQuickSaveNotExact = 0;
static double TheQuickSaveTotalMs = 0.0;
static double TheQuickSaveLongestMs = 0.0;
static double TheQuickSaveRawBytes = 0.0;
static Bool TheQuickSaveWarmed = FALSE;		///< (2026-12-02) this match's working room is made: see QuickSaves_update
/// (2026-12-11; G20) the rewind: the frames of this recording's saves, taken or carried over; and the saves of the
/// recording before a rewind, whole, that the next one's file takes first, with where that recording's commands began
/// (an entry's replay offset moves by the difference of the two replays' headers)
static std::vector< UnsignedInt > TheQuickSaveFrames;
static std::vector< std::pair< UnsignedInt, std::vector< char > > > TheCarriedEntries;
static UnsignedInt TheCarriedCommandsStart = 0;

/// the checksums posted and not yet processed, flagged as a playback posts its own: a playback that loads
/// this save posts them again, and each is then set beside the checksum the match recorded
static void collectPostedCRCs( GameMessageList *list, std::vector< std::pair< Int, Bool > > &crcs )
{
	if( list == NULL )
		return;
	for( GameMessage *message = list->getFirstMessage(); message; message = message->next() )
		if( message->getType() == GameMessage::MSG_LOGIC_CRC && message->getArgumentCount() >= 1 )
			crcs.push_back( std::make_pair( message->getArgument( 0 )->integer, (Bool)TRUE ) );
}

void QuickSaves_matchStarted( const AsciiString &replayPath )
{
	QuickSaves_matchEnded();
	TheQuickSavePath = QuickSaves_pathFor( replayPath );
	TheQuickSaveFileOpen = FALSE;
	TheQuickSaveNextFrame = QUICK_SAVE_FRAMES;
	TheQuickSaveTaken = TheQuickSaveNotExact = 0;
	TheQuickSaveTotalMs = TheQuickSaveLongestMs = TheQuickSaveRawBytes = 0.0;
	TheQuickSaveWarmed = FALSE;
	TheQuickSaveFrames.clear();
	TheCarriedEntries.clear();
	// the saves of the match before, under the same name (the last replay), are not this match's: the file is
	// made new at once, empty, and its header goes in with the first save
	FILE *fp = zh_fopen( TheQuickSavePath.str(), "wb" );
	if( fp != NULL )
		fclose( fp );
	DEBUG_LOG(( "QUICK SAVES: recording, a save every %d frames into '%s'\n", (Int)QUICK_SAVE_FRAMES, TheQuickSavePath.str() ));
}

/* (G351) A save is written beside the pictures now (GameState::saveQuickSaveBeside): the main thread waits for the client's part of it
	 only, and the logic thread writes the rest before the next tick.  Until its bytes are all there the save is kept here. */
struct QuickSaveBeside
{
	QuickSaveWriter::Job job;
	std::atomic< Int > done;		///< 0 still being written, 1 written, 2 it failed
	Bool exact;
	double ms;									///< what the main thread waited for it
	std::vector< char > again;	///< a test's: the same save written with the game standing, before it
};
static QuickSaveBeside *TheSaveBeside = NULL;

/// a save's bytes are all there: it is counted, and goes to the writer
static void quickSaveTaken( QuickSaveWriter::Job &job, Bool exact, double ms, const char *how )
{
	const UnsignedInt frame = job.head.frame;
	++TheQuickSaveTaken;
	if( !exact )
		++TheQuickSaveNotExact;
	TheQuickSaveTotalMs += ms;
	if( ms > TheQuickSaveLongestMs )
		TheQuickSaveLongestMs = ms;
	TheQuickSaveRawBytes += (double)job.raw.size();
	TheQuickSaveFrames.push_back( frame );
	DEBUG_LOG(( "QUICK SAVE frame %u taken: %.2f MB in %.1f ms on the game's thread%s%s, the replay at %u bytes\n", frame,
		job.raw.size() / 1048576.0, ms, how, exact ? "" : " (a path search half done: not exact)", job.head.commandOffset ));
	QuickSaveWriter::get().add( job );
}

/** a test only, "900026:1" in ZH_REPLAY_AUTOTEST: the save written beside the pictures against one of the same frame written before it with
	* the game standing still, block by block */
static void checkSaveBeside( const QuickSaveBeside &save )
{
	std::vector< std::pair< std::string, std::pair< size_t, size_t > > > a, b;
	const std::vector< char > &beside = save.job.raw, &standing = save.again;
	std::string differs;
	if( !blockSpans( beside, a ) || !blockSpans( standing, b ) || a.size() != b.size() )
		differs = " the blocks themselves";
	else
		for( size_t i = 0; i < a.size(); ++i )
		{
			const size_t size = MIN( a[ i ].second.second, b[ i ].second.second );
			size_t at = 0;
			while( at < size && beside[ a[ i ].second.first + at ] == standing[ b[ i ].second.first + at ] )
				++at;
			if( at == size && a[ i ].second.second == b[ i ].second.second )
				continue;
			char one[ 160 ];
			snprintf( one, sizeof( one ), " %s (%u and %u bytes, from byte %u on)", a[ i ].first.c_str(), (UnsignedInt)a[ i ].second.second,
				(UnsignedInt)b[ i ].second.second, (UnsignedInt)at );
			differs += one;
		}
	DEBUG_LOG(( "QUICK SAVE BESIDE CHECK frame %u: %u blocks, %.2f MB, %s%s\n", save.job.head.frame, (UnsignedInt)a.size(), beside.size() / 1048576.0,
		differs.empty() ? "every byte as with the game standing still" : "other bytes in", differs.c_str() ));
}

/// the save beside the pictures, if there is one and it is written by now - or, `wait`, once it is
static void collectSaveBeside( Bool wait )
{
	if( TheSaveBeside == NULL )
		return;
	if( wait )
		LogicThread::finishBetweenTicks();
	const Int done = TheSaveBeside->done.load();
	if( done == 0 )
		return;
	QuickSaveBeside *const save = TheSaveBeside;
	TheSaveBeside = NULL;
	if( done == 1 )
	{
		if( !save->again.empty() )
			checkSaveBeside( *save );
		quickSaveTaken( save->job, save->exact, save->ms, ", the rest beside the pictures" );
	}
	else
		DEBUG_LOG(( "QUICK SAVE frame %u could not be taken\n", save->job.head.frame ));
	delete save;
}

void QuickSaves_matchEnded( void )
{
	collectSaveBeside( TRUE );		// (G351)
	if( TheQuickSavePath.isEmpty() )
		return;
	Int saves = 0, failed = 0;
	double rawBytes = 0.0, packedBytes = 0.0, packMs = 0.0;
	if( TheQuickSaveFileOpen )
		QuickSaveWriter::get().close( saves, failed, rawBytes, packedBytes, packMs );
	DEBUG_LOG(( "QUICK SAVES: the match ended at frame %u: %d saves taken (%d not exact), %d written, %d failed; %.1f MB packed to %.1f MB "
		"(%.2f MB a save); on the game's thread %.1f ms a save on average, %.1f ms at most; packing %.1f ms a save beside the game; '%s'\n",
		TheGameLogic ? TheGameLogic->getFrame() : 0, TheQuickSaveTaken, TheQuickSaveNotExact, saves, failed, rawBytes / 1048576.0,
		packedBytes / 1048576.0, saves > 0 ? packedBytes / 1048576.0 / saves : 0.0,
		TheQuickSaveTaken > 0 ? TheQuickSaveTotalMs / TheQuickSaveTaken : 0.0, TheQuickSaveLongestMs, saves > 0 ? packMs / saves : 0.0,
		TheQuickSavePath.str() ));
	TheQuickSavePath.clear();
	TheQuickSaveFileOpen = FALSE;
}

void QuickSaves_continueRecording( const AsciiString &replayPath, UnsignedInt frame )
{
	// (G20) a rewind's earlier saves stay for the new file
	std::vector< std::pair< UnsignedInt, std::vector< char > > > carried;
	carried.swap( TheCarriedEntries );
	QuickSaves_matchStarted( replayPath );
	carried.swap( TheCarriedEntries );
	TheQuickSaveNextFrame = frame;
	TheQuickSaveWarmed = TRUE;		// the save itself makes the room; the replay so far has made the match long ago
	DEBUG_LOG(( "QUICK SAVES: going on from frame %u, the first save at once\n", frame ));
}

static void takeQuickSave( UnsignedInt frame, Bool exact )
{
	if( !TheQuickSaveFileOpen )
	{
		QuickSaveFileHeader header;
		memcpy( header.magic, QUICK_SAVE_FILE_MAGIC, sizeof( header.magic ) );
		header.version = QUICK_SAVE_FILE_VERSION;
		header.exeCRC = TheGlobalData->m_exeCRC;
		header.iniCRC = TheGlobalData->m_iniCRC;
		header.seed = GetGameLogicRandomState().baseSeed;
		header.framesPerSecond = LOGICFRAMES_PER_SECOND;
		header.saveFrames = QUICK_SAVE_FRAMES;
		if( !QuickSaveWriter::get().open( TheQuickSavePath, header ) )
		{
			DEBUG_LOG(( "QUICK SAVES: '%s' cannot be written; no quick saves for this match\n", TheQuickSavePath.str() ));
			TheQuickSavePath.clear();
			return;
		}
		TheQuickSaveFileOpen = TRUE;
		// (G20) after a rewind: the match's earlier saves first, each one's replay offset moved to the new replay's
		if( !TheCarriedEntries.empty() )
		{
			const Int64 shift = (Int64)TheRecorder->getRecordedCommandsStart() - (Int64)TheCarriedCommandsStart;
			for( size_t i = 0; i < TheCarriedEntries.size(); ++i )
			{
				std::vector< char > &entry = TheCarriedEntries[ i ].second;
				if( entry.size() < sizeof( QuickSaveEntryHeader ) )
					continue;
				UnsignedInt offset = 0;
				memcpy( &offset, &entry[ offsetof( QuickSaveEntryHeader, commandOffset ) ], sizeof( offset ) );
				offset = (UnsignedInt)( (Int64)offset + shift );
				memcpy( &entry[ offsetof( QuickSaveEntryHeader, commandOffset ) ], &offset, sizeof( offset ) );
				TheQuickSaveFrames.push_back( TheCarriedEntries[ i ].first );
				QuickSaveWriter::get().addWhole( TheCarriedEntries[ i ].first, entry );
			}
			DEBUG_LOG(( "QUICK SAVES: %u saves of the recording before carried into '%s' (replay offsets moved %d bytes)\n",
				(UnsignedInt)TheCarriedEntries.size(), TheQuickSavePath.str(), (Int)shift ));
			TheCarriedEntries.clear();
		}
	}

	collectSaveBeside( TRUE );
	QuickSaveBeside *const beside = new QuickSaveBeside;
	QuickSaveWriter::Job &job = beside->job;
	memset( &job.head, 0, sizeof( job.head ) );
	memcpy( job.head.magic, QUICK_SAVE_ENTRY_MAGIC, sizeof( job.head.magic ) );
	job.head.frame = frame;
	job.head.commandOffset = TheRecorder->getRecordedBytes();
	job.head.random = GetGameLogicRandomState();
	job.head.exact = exact ? 1 : 0;
	// the command list first, as a rewind point takes them: what it holds reaches the logic first
	collectPostedCRCs( TheCommandList, job.posted );
	collectPostedCRCs( TheMessageStream, job.posted );

	QuickSaveWriter::get().takeSpare( job.raw );
	extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp
	static Int s_check = -1;
	if( s_check < 0 )
		s_check = GameLogic_autoTestCode( 900026, NULL ) ? 1 : 0;
	if( s_check == 1 && !TheGameState->saveQuickSave( beside->again ) )
		beside->again.clear();
	const Int64 start = Clock_Ticks();
	beside->exact = exact;
	TheSaveBeside = beside;
	TheGameState->saveQuickSaveBeside( job.raw, beside->done );
	const double frequency = (double)Clock_Ticks_Per_Second();
	beside->ms = frequency > 0.0 ? (double)( Clock_Ticks() - start ) * 1000.0 / frequency : 0.0;
}

//-------------------------------------------------------------------------------------------------
// While a replay is watched: the check at each save's frame
//-------------------------------------------------------------------------------------------------
static AsciiString TheCheckedReplay;								///< the replay whose saves are read
static AsciiString TheCheckedSavesPath;
static std::vector< QuickSaveEntry > TheCheckedSaves;
/// (G27) a save's frame -> the script's hold on the controls and since which frame, as the watch saw it there
/// (QuickSaves_heldWhenWatched); forgotten with the replay's saves, or when the game ends
static std::map< UnsignedInt, std::pair< Bool, UnsignedInt > > TheWatchedHolds;
static std::set< UnsignedInt > TheCheckedThisPass;		///< the saves' frames checked since the replay last went back
static UnsignedInt TheCheckLastFrame = 0;
static Int TheChecks = 0;
static Int TheCheckMatches = 0;
static Int TheCheckDetailLines = 0;
static Int TheCheckDumps = 0;
static Int TheCheckClientBytes = 0;					///< the client's own numbers that differed and were passed over, this replay							///< the watched game's saves written out when a check differed, a few a replay
static const Int QUICK_SAVE_CHECK_DUMPS = 12;

/// the watched game's save where it differed, beside the match's own, for reading apart afterwards:
/// Save\QuickSaveCheck\<replay>-<frame>-<check>-watched.sav and ...-match.sav (raw, unpacked)
static void dumpCheck( const QuickSaveEntry &entry, const std::vector< char > &now, const std::vector< char > &saved )
{
	if( TheCheckDumps >= QUICK_SAVE_CHECK_DUMPS || TheLocalFileSystem == NULL || TheGameState == NULL )
		return;
	++TheCheckDumps;
	const AsciiString folder = TheGameState->getFilePathInSaveDirectory( AsciiString( "QuickSaveCheck" ) );
	TheLocalFileSystem->createDirectory( TheGameState->getSaveDirectory() );
	TheLocalFileSystem->createDirectory( folder );
	std::string replay( TheCheckedReplay.str() );
	const size_t dot = replay.rfind( '.' );
	if( dot != std::string::npos )
		replay.resize( dot );
	for( Int which = 0; which < 2; ++which )
	{
		AsciiString path;
		path.format( "%s\\%s-%u-%d-%s.sav", folder.str(), replay.c_str(), entry.frame, TheChecks, which == 0 ? "watched" : "match" );
		const std::vector< char > &bytes = which == 0 ? now : saved;
		FILE *fp = zh_fopen( path.str(), "wb" );
		if( fp == NULL )
			continue;
		const Bool written = bytes.empty() || fwrite( &bytes[ 0 ], bytes.size(), 1, fp ) == 1;
		fclose( fp );
		DEBUG_LOG(( "QUICK SAVE CHECK frame %u: %s %s\n", entry.frame, written ? "written out to" : "could NOT be written to", path.str() ));
	}
}

static void logCheckSummary( void )
{
	if( TheChecks > 0 )
		DEBUG_LOG(( "QUICK SAVE CHECK summary for '%s': %d checks, %d matched the match's saves byte for byte in every game-logic block, %d differed\n",
			TheCheckedReplay.str(), TheChecks, TheCheckMatches, TheChecks - TheCheckMatches ));
	TheChecks = TheCheckMatches = 0;
}

/** 2026-12-02/03: a game-logic block of the watched game and the same block of the match's save, compared with the
 * client's own bytes passed over (XferSave.h): the numbers the client handed out (a drawable's, a particle system's), at
 * the same places in both, and the lists the client sizes - a count, then its numbers (the particle systems a body or a
 * bone effect still has: the client ends them, so a match and its replay can keep different numbers of them) - each
 * passed over by its own count in each save, so the two need not be the same size.  The notes are where this game's
 * save put them; the match's save is read alongside, its places moved by the lists before them.  TRUE when every other
 * byte is the same; passedOver counts the notes whose bytes differed.  (A battle of 16 computers: one toxin stream's
 * bone effect still had its smoke in the match and not in the replay at 19800, a GameLogic block 4 bytes longer, and
 * the same-size-only passing over called the whole block different and repaired the replay for nothing.) */
static Bool sameButForClient( const std::vector< char > &now, size_t a, size_t aSize, const std::vector< char > &saved,
	size_t b, size_t bSize, const std::vector< std::pair< UnsignedInt, UnsignedInt > > &noted, Int &passedOver )
{
	std::vector< std::pair< UnsignedInt, UnsignedInt > > notes;
	for( size_t c = 0; c < noted.size(); ++c )
		if( noted[ c ].first >= a && noted[ c ].first < a + aSize )
			notes.push_back( noted[ c ] );
	std::stable_sort( notes.begin(), notes.end(),
		[]( const std::pair< UnsignedInt, UnsignedInt > &x, const std::pair< UnsignedInt, UnsignedInt > &y ) { return x.first < y.first; } );
	const size_t aEnd = a + aSize, bEnd = b + bSize;
	size_t i = a, j = b;		// how far each save is compared
	for( size_t c = 0; c < notes.size(); ++c )
	{
		const size_t at = notes[ c ].first;
		if( at < i )
			continue;		// inside a list already passed over
		// the game's own bytes up to the note, the same in both
		const size_t run = at - i;
		if( j + run > bEnd || memcmp( &now[ i ], &saved[ j ], run ) != 0 )
			return FALSE;
		i += run;
		j += run;
		const UnsignedInt what = notes[ c ].second;
		size_t mine = what, theirs = what;
		if( what & (UnsignedInt)XferSave::CLIENT_LIST )
		{
			const size_t element = what & ~(UnsignedInt)XferSave::CLIENT_LIST;
			if( i + sizeof( UnsignedShort ) > aEnd || j + sizeof( UnsignedShort ) > bEnd )
				return FALSE;
			UnsignedShort countMine = 0, countTheirs = 0;
			memcpy( &countMine, &now[ i ], sizeof( UnsignedShort ) );
			memcpy( &countTheirs, &saved[ j ], sizeof( UnsignedShort ) );
			mine = sizeof( UnsignedShort ) + countMine * element;
			theirs = sizeof( UnsignedShort ) + countTheirs * element;
		}
		if( i + mine > aEnd || j + theirs > bEnd )
			return FALSE;
		if( mine != theirs || memcmp( &now[ i ], &saved[ j ], mine ) != 0 )
			++passedOver;
		i += mine;
		j += theirs;
	}
	return aEnd - i == bEnd - j && memcmp( &now[ i ], &saved[ j ], aEnd - i ) == 0;
}

static Bool sameRandomStream( const QuickSaveEntry &entry );		// (G226) below

static void checkAgainstSave( const QuickSaveEntry &entry )
{
	std::vector< char > now, saved;
	std::vector< std::pair< UnsignedInt, UnsignedInt > > clientBytes;
	const Int64 start = Clock_Ticks();
	if( !TheGameState->saveQuickSave( now, &clientBytes ) )
	{
		DEBUG_LOG(( "QUICK SAVE CHECK frame %u: the watched game could not be saved\n", entry.frame ));
		return;
	}
	const Int64 savedAt = Clock_Ticks();
	double aheadMs = 0.0;
	const Bool ahead = QuickSaveUnpacker::get().take( TheCheckedSavesPath, entry.frame, saved, aheadMs );
	if( !ahead && !QuickSaves_unpack( TheCheckedSavesPath, entry, saved ) )
	{
		DEBUG_LOG(( "QUICK SAVE CHECK frame %u: the match's save could not be read\n", entry.frame ));
		return;
	}
	const Int64 unpackedAt = Clock_Ticks();
	std::vector< std::pair< std::string, std::pair< size_t, size_t > > > mine, theirs;
	if( !blockSpans( now, mine ) || !blockSpans( saved, theirs ) )
	{
		DEBUG_LOG(( "QUICK SAVE CHECK frame %u: a save does not read as blocks\n", entry.frame ));
		return;
	}
	++TheChecks;
	Int logicSame = 0, logicDiffer = 0;
	AsciiString clientSame, clientDiffer, logicList;
	for( size_t i = 0; i < theirs.size(); ++i )
	{
		const std::string &name = theirs[ i ].first;
		size_t j = 0;
		while( j < mine.size() && mine[ j ].first != name )
			++j;
		const Bool logic = QuickSaves_isLogicBlock( name );
		Bool same = FALSE;
		size_t at = 0;
		if( j < mine.size() )
		{
			const size_t a = mine[ j ].second.first;
			size_t aSize = mine[ j ].second.second;
			const size_t b = theirs[ i ].second.first, bSize = theirs[ i ].second.second;
			// 2026-12-02: only in a "51:2" test against another build's saves - a block this build writes in a
			// newer version holds the older one's bytes and then what the newer version adds at its end (GameLogic 21,
			// TerrainLogic 3, Partition 5): the version byte and that end are passed over, the rest compared as ever
			// (the version is the block's first byte, or its second where a device class wraps it: W3DTerrainLogic)
			// (G27/G28) and the script engine's, whose 9 and 10 add the script's hold on the controls at its end
			if( TheQuickSavesAnyBuildTest && logic && aSize > bSize && bSize > 1 && aSize - bSize <= 65536
					&& ( name == "CHUNK_GameLogic" || name == "CHUNK_TerrainLogic" || name == "CHUNK_Partition"
						|| name == "CHUNK_ScriptEngine" ) )
			{
				const size_t versionAt = ( now[ a ] != saved[ b ] ) ? 0 : 1;
				if( (UnsignedByte)now[ a + versionAt ] > (UnsignedByte)saved[ b + versionAt ] )
				{
					now[ a + versionAt ] = saved[ b + versionAt ];
					aSize = bSize;
				}
			}
			same = aSize == bSize && ( aSize == 0 || memcmp( &now[ a ], &saved[ b ], aSize ) == 0 );
			// the client's own bytes in it (its numbers for drawables and particle systems, the lists it sizes) passed over
			if( !same && logic )
			{
				Int passedOver = 0;
				same = sameButForClient( now, a, aSize, saved, b, bSize, clientBytes, passedOver );
				TheCheckClientBytes += passedOver;
			}
			if( !same )
			{
				const size_t shorter = aSize < bSize ? aSize : bSize;
				while( at < shorter && now[ a + at ] == saved[ b + at ] )
					++at;
				if( logic && TheCheckDetailLines < 60 )
				{
					++TheCheckDetailLines;
					char x[ 3 * 16 + 1 ] = "", y[ 3 * 16 + 1 ] = "";
					for( size_t k = 0; k < 16; ++k )
					{
						if( at + k < aSize )
							sprintf( x + 3 * k, "%02X ", (UnsignedByte)now[ a + at + k ] );
						if( at + k < bSize )
							sprintf( y + 3 * k, "%02X ", (UnsignedByte)saved[ b + at + k ] );
					}
					// the differing bytes counted, and where the first runs of them lie, when the sizes agree
					UnsignedInt differing = 0, runs = 0;
					AsciiString where;
					if( aSize == bSize )
					{
						for( size_t k = 0; k < aSize; )
						{
							if( now[ a + k ] == saved[ b + k ] )
							{
								++k;
								continue;
							}
							size_t end = k;
							while( end < aSize && now[ a + end ] != saved[ b + end ] )
								++end;
							differing += (UnsignedInt)( end - k );
							if( ++runs <= 8 )
							{
								AsciiString run;
								run.format( "%s%u+%u", where.isEmpty() ? "" : " ", (UnsignedInt)k, (UnsignedInt)( end - k ) );
								where.concat( run );
							}
							k = end;
						}
					}
					DEBUG_LOG(( "QUICK SAVE CHECK frame %u: block %s differs %u bytes in (%u bytes watched, %u in the match): watched %s/ match %s"
						"- %u bytes differ in %u runs, at %s\n", entry.frame, name.c_str(), (UnsignedInt)at, (UnsignedInt)aSize, (UnsignedInt)bSize,
						x, y, differing, runs, where.isEmpty() ? "-" : where.str() ));
				}
			}
		}
		const AsciiString item( name.c_str() + ( strncmp( name.c_str(), "CHUNK_", 6 ) == 0 ? 6 : 0 ) );
		if( logic )
		{
			if( same )
				++logicSame;
			else
			{
				++logicDiffer;
				if( logicList.isNotEmpty() )
					logicList.concat( ", " );
				logicList.concat( item );
			}
		}
		else
		{
			AsciiString &list = same ? clientSame : clientDiffer;
			if( list.isNotEmpty() )
				list.concat( ", " );
			list.concat( item );
		}
	}
	const double frequency = (double)Clock_Ticks_Per_Second();
	const double ms = frequency > 0.0 ? (double)( Clock_Ticks() - start ) * 1000.0 / frequency : 0.0;
	const double saveMs = frequency > 0.0 ? (double)( savedAt - start ) * 1000.0 / frequency : 0.0;
	const double waitMs = frequency > 0.0 ? (double)( unpackedAt - savedAt ) * 1000.0 / frequency : 0.0;
	AsciiString timing;
	if( ahead )
		timing.format( "the watched game saved in %.1f ms, the match's save unpacked beside the game in %.1f ms (%.1f ms waited for it)",
			saveMs, aheadMs, waitMs );
	else
		timing.format( "the watched game saved in %.1f ms, the match's save unpacked here in %.1f ms", saveMs, waitMs );
	if( logicDiffer == 0 )
		++TheCheckMatches;
	else
	{
		dumpCheck( entry, now, saved );
		// the match's save is the match as it was: a replay that has it as a rewind point loads it in this game's place
		extern Bool InGameUI_replayRepairFromSave( UnsignedInt frame );		// InGameUI.cpp
		InGameUI_replayRepairFromSave( entry.frame );
	}
	DEBUG_LOG(( "QUICK SAVE CHECK frame %u: %s, the random stream %s (%d game-logic blocks the same%s%s); the rest: the same: %s; different: %s; %.1f ms (%s); "
		"%d of %d checks matched so far, %d of the client's own numbers passed over\n",
		entry.frame, logicDiffer == 0 ? "the game logic MATCHES the save made in the match" : "the game logic DIFFERS from the save made in the match",
		sameRandomStream( entry ) ? "too" : "ELSEWHERE",
		logicSame, logicDiffer > 0 ? ", differing: " : "", logicList.str(), clientSame.isEmpty() ? "none" : clientSame.str(),
		clientDiffer.isEmpty() ? "none" : clientDiffer.str(), ms, timing.str(), TheCheckMatches, TheChecks, TheCheckClientBytes ));
}

/** (G226, 2026-12-22) What a replay is held against at a save while somebody watches it: the logic's random stream alone, which
	* stands elsewhere as soon as anything in the match went another way.  The whole comparison above saves the watched game, unpacks the
	* match's and reads both through - a quarter to half a second every 30 s of a match of 64 - and it says "differs" of every block
	* another build laid out otherwise, which then loaded the save over the game each time.  The tests keep it ("51:5": as watched). */
static Bool wholeCheckWanted( void )
{
	static Int s_whole = -1;
	if( s_whole < 0 )
	{
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		s_whole = spec != NULL && spec[ 0 ] != 0 && strstr( spec, "51:5" ) == NULL ? 1 : 0;
	}
	return s_whole != 0;
}

static Bool sameRandomStream( const QuickSaveEntry &entry )
{
	const GameLogicRandomState now = GetGameLogicRandomState();
	return memcmp( &now, &entry.random, sizeof( now ) ) == 0;
}

static void checkStreamAgainstSave( const QuickSaveEntry &entry )
{
	++TheChecks;
	const Bool same = sameRandomStream( entry );
	if( same )
		++TheCheckMatches;
	DEBUG_LOG(( "QUICK SAVE CHECK frame %u: the random stream %s; %d of %d checks matched so far\n", entry.frame,
		same ? "stands where the match's stood" : "stands ELSEWHERE than the match's: the match's save is loaded in this game's place",
		TheCheckMatches, TheChecks ));
	if( !same )
	{
		extern Bool InGameUI_replayRepairFromSave( UnsignedInt frame );		// InGameUI.cpp
		InGameUI_replayRepairFromSave( entry.frame );
	}
}

/// the saves of the replay being watched, read once as it starts
//-------------------------------------------------------------------------------------------------
/** 2026-12-02.  The match's own campaign block, from its first save, into the replay at once.  It holds
	* the Challenge menu's game info (TheChallengeGameInfo), which the match was set up from; a replay sets
	* itself up from the recording instead and keeps that one only as this run of the game last left it -
	* never made, or the menu's or the score screen's - so every check against the match differed in it until
	* a jump loaded one of the match's saves.  It is not the replay's to change: its own game info is the
	* recording's, and the campaign and mission named are the ones the replay is already playing. */
//-------------------------------------------------------------------------------------------------
static void restoreMatchLobby( const QuickSaveEntry &entry )
{
	std::vector< char > raw;
	std::vector< std::pair< std::string, std::pair< size_t, size_t > > > spans;
	if( TheCampaignManager == NULL || !QuickSaves_unpack( TheCheckedSavesPath, entry, raw ) || !blockSpans( raw, spans ) )
		return;
	for( size_t i = 0; i < spans.size(); ++i )
	{
		if( strcasecmp( spans[ i ].first.c_str(), "CHUNK_Campaign" ) != 0 )
			continue;
		try
		{
			XferLoad load;
			load.openFromMemory( "QuickSaveCampaign", &raw[ spans[ i ].second.first ], spans[ i ].second.second );
			load.xferSnapshot( TheCampaignManager );
			load.close();
			DEBUG_LOG(( "QUICK SAVES: the match's campaign block (%u bytes, its Challenge game info with it) taken from its save at frame %u\n",
				(UnsignedInt)spans[ i ].second.second, entry.frame ));
		}
		catch( ... )
		{
			DEBUG_LOG(( "QUICK SAVES: the match's campaign block could not be read from its save at frame %u\n", entry.frame ));
		}
		return;
	}
}

//-------------------------------------------------------------------------------------------------
/** 2026-12-02.  The teams' home heights as the match had them, from the replay's first save into the
	* replay as its game starts (GameLogic::startNewGame, once the map is read and before the first frame).  A
	* team's home has the height of whatever map the terrain held before this one was read (TeamFactory::
	* xferHomeHeights), which the replay, run in another run of the game, does not have: the match's units walked
	* home at one height and the replay's at another - in a Mirror Madness match 159.375 against 109.375 - and the
	* check found it.  Nothing when the replay has no saves this build can use, or its saves are older than the
	* heights: the replay starts as it always did. */
//-------------------------------------------------------------------------------------------------
void QuickSaves_applyMatchHomeHeights( void )
{
	if( TheRecorder == NULL || TheTeamFactory == NULL || TheRecorder->getMode() != RECORDERMODETYPE_PLAYBACK )
		return;
	const AsciiString replay = TheRecorder->getCurrentReplayFilename();
	if( replay.isEmpty() )
		return;
	AsciiString full = TheRecorder->getReplayDir();
	full.concat( replay );
	const AsciiString savesPath = QuickSaves_pathFor( full );
	std::vector< QuickSaveEntry > saves;
	if( !QuickSaves_read( savesPath, saves ) || saves.empty() )
		return;
	std::vector< char > raw;
	std::vector< std::pair< std::string, std::pair< size_t, size_t > > > spans;
	if( !QuickSaves_unpack( savesPath, saves.front(), raw ) || !blockSpans( raw, spans ) )
		return;
	for( size_t i = 0; i < spans.size(); ++i )
	{
		if( !isMatchMemory( spans[ i ].first.c_str() ) )
			continue;
		const unsigned char *block = (const unsigned char *)&raw[ spans[ i ].second.first ];
		const size_t size = spans[ i ].second.second;
		// the block's version, then (5) the count and each team's ID and height
		if( size < 3 || block[ 0 ] < 5 )
		{
			DEBUG_LOG(( "QUICK SAVES: the match's first save (frame %u) has no home heights of its teams\n", saves.front().frame ));
			return;
		}
		UnsignedShort count = 0;
		memcpy( &count, block + 1, sizeof( count ) );
		if( 3 + (size_t)count * 8 > size )
			return;
		Int set = 0, differed = 0, missing = 0;
		for( UnsignedShort k = 0; k < count; ++k )
		{
			UnsignedInt id = 0;
			Real z = 0.0f;
			memcpy( &id, block + 3 + (size_t)k * 8, sizeof( id ) );
			memcpy( &z, block + 7 + (size_t)k * 8, sizeof( z ) );
			TeamPrototype *prototype = TheTeamFactory->findTeamPrototypeByID( id );
			if( prototype == NULL || !prototype->getTemplateInfo()->m_hasHomeLocation )
			{
				++missing;
				continue;
			}
			if( prototype->getTemplateInfo()->m_homeLocation.z != z )
				++differed;
			prototype->friend_setHomeHeight( z );
			++set;
		}
		DEBUG_LOG(( "QUICK SAVES: the home heights of %d teams set as the match had them, from its save at frame %u "
			"(%d of them other in this run of the game%s)\n", set, saves.front().frame, differed,
			missing ? ", and some teams of the match not found" : "" ));
		return;
	}
}

static void readReplaySaves( void )
{
	const AsciiString replay = TheRecorder->getCurrentReplayFilename();
	if( replay.isEmpty() || replay == TheCheckedReplay )
		return;		// the playback has run out, or the saves are read
	{
		logCheckSummary();
		TheCheckedReplay = replay;
		AsciiString full = TheRecorder->getReplayDir();
		full.concat( replay );
		TheCheckedSavesPath = QuickSaves_pathFor( full );
		TheCheckedThisPass.clear();
		TheWatchedHolds.clear();		// (G27)
		TheCheckLastFrame = 0;
		TheCheckDetailLines = 0;
		TheCheckDumps = 0;
		TheCheckClientBytes = 0;
		if( QuickSaves_read( TheCheckedSavesPath, TheCheckedSaves ) )
		{
			DEBUG_LOG(( "QUICK SAVES: '%s' holds %u saves for this replay, frames %u to %u\n", TheCheckedSavesPath.str(),
				(UnsignedInt)TheCheckedSaves.size(), TheCheckedSaves.front().frame, TheCheckedSaves.back().frame ));
			restoreMatchLobby( TheCheckedSaves.front() );
		}
	}
}

static void checkReplayAgainstSaves( void )
{
	readReplaySaves();
	if( TheCheckedSaves.empty() )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( frame < TheCheckLastFrame )
		TheCheckedThisPass.clear();		// the replay went back: its saves are checked again as it passes them
	TheCheckLastFrame = frame;
	for( size_t i = 0; i < TheCheckedSaves.size(); ++i )
	{
		// (G27) the script's hold on the controls as the watch stands on this save's frame, where it is known
		if( TheCheckedSaves[ i ].frame == frame && TheScriptEngine != NULL && TheScriptEngine->isInputHoldKnown() )
			TheWatchedHolds[ frame ] = std::make_pair( TheScriptEngine->isInputHeldByScript(), TheScriptEngine->getInputHeldSinceFrame() );
		if( TheCheckedSaves[ i ].frame != frame || TheCheckedThisPass.count( frame ) > 0 )
			continue;
		TheCheckedThisPass.insert( frame );
		if( wholeCheckWanted() )
			checkAgainstSave( TheCheckedSaves[ i ] );
		else
			checkStreamAgainstSave( TheCheckedSaves[ i ] );
	}
	if( !wholeCheckWanted() )
		return;
	// the next save this pass comes to, unpacked beside the game before the replay gets there
	const QuickSaveEntry *next = NULL;
	for( size_t i = 0; i < TheCheckedSaves.size(); ++i )
		if( TheCheckedSaves[ i ].frame >= frame && TheCheckedThisPass.count( TheCheckedSaves[ i ].frame ) == 0
				&& ( next == NULL || TheCheckedSaves[ i ].frame < next->frame ) )
			next = &TheCheckedSaves[ i ];
	if( next != NULL )
		QuickSaveUnpacker::get().ask( TheCheckedSavesPath, *next );
}

//-------------------------------------------------------------------------------------------------
Bool QuickSaves_heldWhenWatched( UnsignedInt frame, Bool &held, UnsignedInt &since )
{
	std::map< UnsignedInt, std::pair< Bool, UnsignedInt > >::const_iterator it = TheWatchedHolds.find( frame );
	if( it == TheWatchedHolds.end() )
		return FALSE;
	held = it->second.first;
	since = it->second.second;
	return TRUE;
}

/** (G28) When the hold the watched replay is in - taken on 'sinceFrame' - gives the controls back, from the match's
	* own saves after 'afterFrame': the first of them whose script engine holds that hold among the ones that have ended
	* (ScriptEngine.cpp, version 10, read from the block's end).  FALSE when no save says it. */
Bool QuickSaves_holdReleaseAfter( UnsignedInt sinceFrame, UnsignedInt afterFrame, UnsignedInt &releaseFrame )
{
	if( TheCheckedSaves.empty() || TheCheckedSavesPath.isEmpty() )
		return FALSE;
	std::vector< size_t > order;
	for( size_t i = 0; i < TheCheckedSaves.size(); ++i )
		if( TheCheckedSaves[ i ].frame > afterFrame )
			order.push_back( i );
	std::sort( order.begin(), order.end(), []( size_t x, size_t y ) { return TheCheckedSaves[ x ].frame < TheCheckedSaves[ y ].frame; } );
	for( size_t k = 0; k < order.size(); ++k )
	{
		const QuickSaveEntry &entry = TheCheckedSaves[ order[ k ] ];
		std::vector< char > raw;
		std::vector< std::pair< std::string, std::pair< size_t, size_t > > > spans;
		if( !QuickSaves_unpack( TheCheckedSavesPath, entry, raw ) || !blockSpans( raw, spans ) )
			continue;
		for( size_t i = 0; i < spans.size(); ++i )
		{
			if( spans[ i ].first != "CHUNK_ScriptEngine" )
				continue;
			const size_t at = spans[ i ].second.first, size = spans[ i ].second.second;
			if( size < 1 + 8 || (UnsignedByte)raw[ at ] < 10 )
				break;		// a script engine from before version 10 says nothing of it
			UnsignedInt count = 0;
			memcpy( &count, &raw[ at + size - 4 ], 4 );
			if( count > 100000 || 8 + (size_t)count * 8 > size - 1 )
				break;
			const size_t pairs = at + size - 4 - (size_t)count * 8;
			for( UnsignedInt p = 0; p < count; ++p )
			{
				UnsignedInt since = 0, released = 0;
				memcpy( &since, &raw[ pairs + p * 8 ], 4 );
				memcpy( &released, &raw[ pairs + p * 8 + 4 ], 4 );
				if( since == sinceFrame && released > afterFrame )
				{
					releaseFrame = released;
					DEBUG_LOG(( "QUICK SAVES: the hold taken on frame %u gives the controls back on frame %u, says the match's save "
						"of frame %u\n", sinceFrame, released, entry.frame ));
					return TRUE;
				}
			}
			break;
		}
	}
	return FALSE;
}

Bool QuickSaves_forReplay( AsciiString &savesPath, std::vector< QuickSaveEntry > &out )
{
	out.clear();
	if( TheRecorder == NULL || TheGameLogic == NULL || !TheGameLogic->isInReplayGame() )
		return FALSE;
	readReplaySaves();
	savesPath = TheCheckedSavesPath;
	out = TheCheckedSaves;
	return !out.empty();
}

Bool QuickSaves_packed( const AsciiString &savesPath, const QuickSaveEntry &entry, std::vector< char > &packed )
{
	packed.clear();
	if( entry.packedSize == 0 )
		return FALSE;
	FILE *fp = zh_fopen( savesPath.str(), "rb" );
	if( fp == NULL )
		return FALSE;
	packed.resize( entry.packedSize );
	const Bool read = goTo( fp, entry.packedAt, SEEK_SET ) && fread( &packed[ 0 ], entry.packedSize, 1, fp ) == 1;
	fclose( fp );
	if( !read )
		packed.clear();
	return read;
}

Bool QuickSaves_resumeAt( const QuickSaveEntry &entry, Int &filePosition, UnsignedInt &nextFrame )
{
	AsciiString path = TheRecorder->getReplayDir();
	path.concat( TheRecorder->getCurrentReplayFilename() );
	FILE *fp = zh_fopen( path.str(), "rb" );
	if( fp == NULL )
		return FALSE;
	UnsignedInt frame = 0;
	const Bool positioned = fseek( fp, (long)entry.commandOffset, SEEK_SET ) == 0;
	const Bool read = positioned && fread( &frame, sizeof( frame ), 1, fp ) == 1;
	fclose( fp );
	if( !positioned )
		return FALSE;
	filePosition = (Int)entry.commandOffset + ( read ? (Int)sizeof( frame ) : 0 );
	nextFrame = read ? frame : 0xFFFFFFFFu;
	// a command before the save's frame would have run already: the offset is not where this replay's commands meet
	return !read || frame >= entry.frame;
}

//-------------------------------------------------------------------------------------------------
Bool QuickSaves_holdsLogic( void )
{
	if( TheCheckedSaves.empty() || TheGameLogic == NULL || !TheGameLogic->isInReplayGame() )
		return FALSE;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( frame < TheCheckLastFrame || TheCheckedThisPass.count( frame ) > 0 )
		return FALSE;
	for( size_t i = 0; i < TheCheckedSaves.size(); ++i )
		if( TheCheckedSaves[ i ].frame == frame )
			return TRUE;
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/// unattended test only: with "54:1" in ZH_REPLAY_AUTOTEST, a game whose command was taken from its replay (and so is
/// not recorded) takes its quick saves too, into Replays\ClaudeTakenTest.saves: the live saves tried on whatever game a
/// replay reaches, a Challenge too, with a player of its own at the keyboard
static Bool TheQuickSaveTakenTest = FALSE;
static void startTakenCommandTest( void )
{
	static Int wanted = -1;
	if( wanted < 0 )
	{
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		const char *at = spec != NULL ? strstr( spec, "54:" ) : NULL;
		wanted = at != NULL && ( at == spec || at[ -1 ] == ',' ) && at[ 3 ] >= '1' && at[ 3 ] <= '9' ? 1 : 0;
	}
	extern Bool TheReplayCommandTaken;		// InGameUI.cpp
	if( wanted == 0 || TheQuickSaveTakenTest || !TheReplayCommandTaken || TheRecorder->getMode() == RECORDERMODETYPE_RECORD )
		return;
	TheQuickSaveTakenTest = TRUE;
	AsciiString path = TheRecorder->getReplayDir();
	path.concat( "ClaudeTakenTest.rep" );
	QuickSaves_matchStarted( path );
	DEBUG_LOG(( "QUICK SAVE TEST: the game taken command of at frame %u takes its quick saves too, the first at once\n",
		TheGameLogic->getFrame() ));
}

/** a test only, "900027:N" in ZH_REPLAY_AUTOTEST: N saves one after the other with the game standing still, two seconds into the match or
	* after the jump, the thread that saves sampled: where a save's time goes */
static void timeSaves( void )
{
	extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp
	extern void GameEngine_startReplaySampler( void );
	extern void GameEngine_stopReplaySampler( const char *phase );
	static Int s_wanted = -1;
	static UnsignedInt s_from = 0;
	if( s_wanted < 0 )
	{
		std::vector< UnsignedInt > values;
		s_wanted = GameLogic_autoTestCode( 900027, &values ) && !values.empty() ? (Int)values.back() : 0;
	}
	if( s_wanted == 0 )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( frame < s_from || s_from == 0 || frame > s_from + 10 * LOGICFRAMES_PER_SECOND )
		s_from = frame;
	if( frame < s_from + 2 * LOGICFRAMES_PER_SECOND )
		return;
	std::vector< char > scratch;
	TheGameState->saveQuickSave( scratch );
	GameEngine_startReplaySampler();
	const Int64 start = Clock_Ticks();
	for( Int i = 0; i < s_wanted; ++i )
		TheGameState->saveQuickSave( scratch );
	const double ms = (double)( Clock_Ticks() - start ) * 1000.0 / (double)Clock_Ticks_Per_Second();
	GameEngine_stopReplaySampler( "saves" );
	DEBUG_LOG(( "SAVES TIMED frame %u: %d of %.2f MB, %.2f ms each\n", frame, s_wanted, scratch.size() / 1048576.0, ms / s_wanted ));
	s_wanted = 0;
}

void QuickSaves_update( void )
{
	if( TheGameLogic == NULL || TheRecorder == NULL || TheGameState == NULL )
		return;
	if( !TheGameLogic->isInGame() || TheGameLogic->isLoadingMap() || TheGameLogic->isInShellGame() )
	{
		logCheckSummary();
		TheCheckedReplay.clear();
		TheCheckedSaves.clear();
		TheWatchedHolds.clear();		// (G27)
		return;
	}
	timeSaves();
	if( TheGameLogic->isInReplayGame() )
	{
		checkReplayAgainstSaves();
		return;
	}
	startTakenCommandTest();
	collectSaveBeside( FALSE );		// (G351)
	if( TheQuickSavePath.isEmpty() || ( TheRecorder->getMode() != RECORDERMODETYPE_RECORD && !TheQuickSaveTakenTest ) )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	// 2026-12-02: the first save of a run of the game makes its working room - the pieces the helpers
	// write the side-by-side save into, the buffer - and took 42 ms in a Mirror Madness match against 4 for the
	// next one.  One save at the start of the match, thrown away, makes the room there instead, on the match's
	// first frame, where a pause is not seen; the save every 30 seconds then finds it made.  Every recorded
	// match, not only the first of the run: a Mirror Madness match after a skirmish needed a bigger room than the
	// skirmish had made, and its first save took 22.6 ms against 4 to 6 for the rest.
	if( !TheQuickSaveWarmed && frame >= 1 )
	{
		TheQuickSaveWarmed = TRUE;
		std::vector< char > scratch;
		QuickSaveWriter::get().takeSpare( scratch );
		const Int64 start = Clock_Ticks();
		const Bool ok = TheGameState->saveQuickSave( scratch );
		const double frequency = (double)Clock_Ticks_Per_Second();
		DEBUG_LOG(( "QUICK SAVES: the working room made at frame %u by a save thrown away (%.2f MB in %.1f ms%s)\n", frame,
			scratch.size() / 1048576.0, frequency > 0.0 ? (double)( Clock_Ticks() - start ) * 1000.0 / frequency : 0.0,
			ok ? "" : ", it failed" ));
		QuickSaveWriter::get().giveSpare( scratch );
		return;
	}
	if( frame < TheQuickSaveNextFrame )
		return;
	// a path search left half done is worked out again after a load, so a save waits for a frame without one,
	// up to two seconds, and is taken then anyway
	const Bool exact = TheAI == NULL || TheAI->pathfinder() == NULL || !TheAI->pathfinder()->hasSuspendedSearch();
	if( !exact && frame < TheQuickSaveNextFrame + 2 * LOGICFRAMES_PER_SECOND )
		return;
	if( driveHasRoom() )
		takeQuickSave( frame, exact );
	else
		DEBUG_LOG(( "QUICK SAVE frame %u not taken: less than 1 GB left on the drive of '%s'\n", frame, TheQuickSavePath.str() ));
	TheQuickSaveNextFrame = ( frame / QUICK_SAVE_FRAMES + 1 ) * QUICK_SAVE_FRAMES;
}

//-------------------------------------------------------------------------------------------------
// 2026-12-03: the quick save keys (QuickSaves.h).  Alt+S saves into one slot, which the next Alt+S
// replaces; Alt+L loads it the way the load menu does.  Never in a replay, a network game, a cinematic or once
// the match is decided.
//-------------------------------------------------------------------------------------------------
#include "Common/GameEngine.h"
#include "GameClient/GameText.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Shell.h"
#include "GameLogic/ScriptEngine.h"

#include "GameClient/ControlBar.h"
#include "GameClient/View.h"

static const char QUICK_SAVE_FILE[] = "QuickSave.sav";
enum { QUICK_KEY_NONE, QUICK_KEY_SAVE, QUICK_KEY_LOAD, QUICK_KEY_REWIND };
static Int TheQuickKeyAsked = QUICK_KEY_NONE;

void QuickSaves_askKey( Bool save )
{
	TheQuickKeyAsked = save ? QUICK_KEY_SAVE : QUICK_KEY_LOAD;
}

static Bool quickSaveAllowedNow( void )
{
	return TheGameLogic != NULL && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() && !TheGameLogic->isLoadingMap()
		&& !TheGameLogic->isInReplayGame() && !TheGameLogic->isInMultiplayerGame()
		&& TheInGameUI != NULL && TheInGameUI->getInputEnabled()
		&& ( TheScriptEngine == NULL || !TheScriptEngine->isGameEnding() );
}

/** Unattended test only (ZH_REPLAY_AUTOTEST, with "50:S", a recorded match): "56:F" presses Alt+S on frame F, "57:F"
	* Alt+L on frame F (once: the load goes back), "58:F" notes the run won on frame F, as a won Challenge's
	* doVictory does, and names the replay so (Recorder.cpp, runNamingTest).  Nothing of the match is changed by
	* the note; the save and the load are the keys' own. */
static void quickKeysTest( void )
{
	static Int read = 0;
	static UnsignedInt saveAt = 0, loadAt = 0, winAt = 0, rewindAt = 0;
	static Bool saved = FALSE, loaded = FALSE, won = FALSE, rewound = FALSE;
	if( read == 0 )
	{
		read = 1;
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		for( const char *at = spec; at != NULL && *at != 0; )
		{
			char *end = NULL;
			const unsigned long code = strtoul( at, &end, 10 );
			if( end == at )
				break;
			unsigned long value = 0;
			if( *end == ':' )
				value = strtoul( end + 1, &end, 10 );
			if( code == 56 ) saveAt = (UnsignedInt)value;
			else if( code == 57 ) loadAt = (UnsignedInt)value;
			else if( code == 58 ) winAt = (UnsignedInt)value;
			else if( code == 59 ) rewindAt = (UnsignedInt)value;		// (2026-12-11; G20) the Rewind button on frame F, once
			at = strchr( end, ',' );
			if( at != NULL )
				++at;
		}
	}
	if( ( saveAt == 0 && loadAt == 0 && winAt == 0 && rewindAt == 0 ) || TheGameLogic == NULL || !TheGameLogic->isInGame()
			|| TheGameLogic->isInShellGame() || TheGameLogic->isInReplayGame() || TheRecorder == NULL
			|| TheRecorder->getMode() != RECORDERMODETYPE_RECORD )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( saveAt > 0 && !saved && frame >= saveAt )
	{
		saved = TRUE;
		DEBUG_LOG(( "QUICK KEYS TEST: Alt+S on frame %u\n", frame ));
		QuickSaves_askKey( TRUE );
	}
	else if( loadAt > 0 && !loaded && saved && frame >= loadAt )
	{
		loaded = TRUE;
		DEBUG_LOG(( "QUICK KEYS TEST: Alt+L on frame %u\n", frame ));
		QuickSaves_askKey( FALSE );
	}
	else if( rewindAt > 0 && !rewound && frame >= rewindAt )
	{
		rewound = TRUE;
		DEBUG_LOG(( "QUICK KEYS TEST: the Rewind button on frame %u\n", frame ));
		QuickSaves_askRewind();
	}
	else if( winAt > 0 && !won && frame >= winAt && ( loadAt == 0 || loaded ) )
	{
		won = TRUE;
		DEBUG_LOG(( "QUICK KEYS TEST: the run noted won on frame %u\n", frame ));
		TheRecorder->noteRunWin( frame );
	}
}

//-------------------------------------------------------------------------------------------------
/* (2026-12-11; G20) The rewind in a match being played.  The Rewind button takes the player back to the nearest
	 automatic 30-second save point, and he plays on from there at once.  The match's own save at least
	 QUICK_REWIND_MIN_BACK frames back (a press just after a dot goes to the dot before it, and a second press soon after
	 goes on back a dot) is loaded in place, as a replay's jump loads one - the same save, the same load, so the game
	 stands exactly where the match stood on that frame - and recording goes on from there as after a load: a new replay
	 that holds the replay so far up to that frame (Recorder::replaySoFarAt), one more go-back in the run (a Challenge's
	 +10 s), and, first in its saves file, the match's earlier saves, so a later rewind can go further back and the
	 replay opens at once.  The replay recorded so far - the part rewound over with it - is closed first and kept as a
	 match's end keeps it (Keep Every Replay).  The checksums the match had posted and not yet recorded on that frame are
	 posted again, as a live game posts its own, and go into the new replay on that frame as they went into the old one.
	 The camera stays where the player is looking. */
//-------------------------------------------------------------------------------------------------
enum { QUICK_REWIND_MIN_BACK = 3 * LOGICFRAMES_PER_SECOND };

/// a save entry as the file holds it: its header, its posted checksums, its blocks, its packed bytes
static void entryBytes( const QuickSaveEntry &entry, const std::vector< char > &packed, std::vector< char > &out )
{
	QuickSaveEntryHeader head;
	memset( &head, 0, sizeof( head ) );
	memcpy( head.magic, QUICK_SAVE_ENTRY_MAGIC, sizeof( head.magic ) );
	head.frame = entry.frame;
	head.commandOffset = entry.commandOffset;
	head.random = entry.random;
	head.exact = entry.exact ? 1 : 0;
	head.postedCount = (UnsignedInt)entry.postedCRCs.size();
	head.blockCount = (UnsignedInt)entry.blocks.size();
	head.rawSize = entry.rawSize;
	head.packedSize = (UnsignedInt)packed.size();
	head.rawHash = entry.rawHash;
	out.clear();
	out.insert( out.end(), (const char *)&head, (const char *)&head + sizeof( head ) );
	for( size_t i = 0; i < entry.postedCRCs.size(); ++i )
	{
		const Int value = entry.postedCRCs[ i ].first;
		const UnsignedInt flag = entry.postedCRCs[ i ].second ? 1 : 0;
		out.insert( out.end(), (const char *)&value, (const char *)&value + sizeof( value ) );
		out.insert( out.end(), (const char *)&flag, (const char *)&flag + sizeof( flag ) );
	}
	for( size_t i = 0; i < entry.blocks.size(); ++i )
	{
		const UnsignedByte length = (UnsignedByte)entry.blocks[ i ].name.size();
		out.push_back( (char)length );
		out.insert( out.end(), entry.blocks[ i ].name.c_str(), entry.blocks[ i ].name.c_str() + length );
		out.insert( out.end(), (const char *)&entry.blocks[ i ].size, (const char *)&entry.blocks[ i ].size + sizeof( UnsignedInt ) );
		out.insert( out.end(), (const char *)&entry.blocks[ i ].hash, (const char *)&entry.blocks[ i ].hash + sizeof( UnsignedInt ) );
	}
	if( !packed.empty() )
		out.insert( out.end(), packed.begin(), packed.end() );
}

void QuickSaves_askRewind( void )
{
	TheQuickKeyAsked = QUICK_KEY_REWIND;
}

/** (2026-12-11; G20) Take Command and Conquer: in the replay that went on from there the earlier save
	* points were missing.  The watched replay's saves before the frame taken on go into the new replay's file
	* first (takeQuickSave, their replay offsets moved from where the watched replay's commands began to where the new
	* one's do), so its timeline keeps every dot from the start.  Nothing when it has none this build reads. */
void QuickSaves_carryFrom( const AsciiString &replayPath, UnsignedInt beforeFrame, UnsignedInt commandsStart )
{
	TheCarriedEntries.clear();
	const AsciiString savesPath = QuickSaves_pathFor( replayPath );
	std::vector< QuickSaveEntry > saves;
	if( !QuickSaves_read( savesPath, saves ) )
		return;
	std::vector< size_t > order;
	for( size_t i = 0; i < saves.size(); ++i )
		if( saves[ i ].frame > 0 && saves[ i ].frame < beforeFrame )
			order.push_back( i );
	std::sort( order.begin(), order.end(), [ &saves ]( size_t a, size_t b ) { return saves[ a ].frame < saves[ b ].frame; } );
	const size_t step = carriedStep( saves, order );
	for( size_t k = order.empty() ? 0 : ( order.size() - 1 ) % step; k < order.size(); k += step )		// the newest of them always
	{
		const QuickSaveEntry &save = saves[ order[ k ] ];
		std::vector< char > packed;
		if( !QuickSaves_packed( savesPath, save, packed ) )
			continue;
		TheCarriedEntries.push_back( std::make_pair( save.frame, std::vector< char >() ) );
		entryBytes( save, packed, TheCarriedEntries.back().second );
	}
	TheCarriedCommandsStart = commandsStart;
	DEBUG_LOG(( "QUICK SAVES: %u saves of '%s' before frame %u to be carried into the replay that goes on\n",
		(UnsignedInt)TheCarriedEntries.size(), savesPath.str(), beforeFrame ));
}

Bool QuickSaves_rewindable( void )
{
	if( !quickSaveAllowedNow() || TheRecorder == NULL || TheRecorder->getMode() != RECORDERMODETYPE_RECORD || TheQuickSavePath.isEmpty() )
		return FALSE;
	const Int mode = TheGameLogic->getGameMode();
	return mode == GAME_SKIRMISH || mode == GAME_SINGLE_PLAYER;
}

Bool QuickSaves_rewindTarget( UnsignedInt *frame )
{
	if( !QuickSaves_rewindable() )
		return FALSE;
	const UnsignedInt now = TheGameLogic->getFrame();
	Bool found = FALSE;
	UnsignedInt best = 0;
	for( size_t i = 0; i < TheQuickSaveFrames.size(); ++i )
		if( TheQuickSaveFrames[ i ] + QUICK_REWIND_MIN_BACK <= now && ( !found || TheQuickSaveFrames[ i ] > best ) )
		{
			best = TheQuickSaveFrames[ i ];
			found = TRUE;
		}
	if( found && frame != NULL )
		*frame = best;
	return found;
}

Real QuickSaves_saveCycle( void )
{
	if( TheGameLogic == NULL || TheQuickSavePath.isEmpty() )
		return 0.0f;
	const UnsignedInt now = TheGameLogic->getFrame();
	if( now >= TheQuickSaveNextFrame )
		return 1.0f;
	const Real left = (Real)( TheQuickSaveNextFrame - now ) / (Real)QUICK_SAVE_FRAMES;
	return MAX( 0.0f, MIN( 1.0f, 1.0f - left ) );
}

static void rewindSays( const WideChar *text )
{
	if( TheInGameUI )
		TheInGameUI->message( UnicodeString( text ) );
}

static Bool rewindNow( void )
{
	if( !QuickSaves_rewindable() )
	{
		DEBUG_LOG(( "REWIND: asked for where it cannot be made\n" ));
		return FALSE;
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	// every save asked for is in the file, and the file read as a replay's watcher reads it
	collectSaveBeside( TRUE );		// (G351)
	if( TheQuickSaveFileOpen )
		QuickSaveWriter::get().flush();
	std::vector< QuickSaveEntry > saves;
	if( !QuickSaves_read( TheQuickSavePath, saves ) )
	{
		rewindSays( u"Nothing to rewind to yet." );
		return FALSE;
	}
	Int target = -1;
	for( size_t i = 0; i < saves.size(); ++i )
		if( saves[ i ].frame + QUICK_REWIND_MIN_BACK <= now && ( target < 0 || saves[ i ].frame > saves[ target ].frame ) )
			target = (Int)i;
	if( target < 0 )
	{
		rewindSays( u"Nothing to rewind to yet." );
		return FALSE;
	}
	const QuickSaveEntry to = saves[ target ];
	std::vector< char > packed;
	if( !QuickSaves_packed( TheQuickSavePath, to, packed ) )
	{
		DEBUG_LOG(( "REWIND: the save of frame %u could not be read\n", to.frame ));
		return FALSE;
	}
	// the earlier saves, whole, for the new recording's file
	std::vector< std::pair< UnsignedInt, std::vector< char > > > carried;
	std::vector< size_t > order;
	for( size_t i = 0; i < saves.size(); ++i )
		if( saves[ i ].frame < to.frame )
			order.push_back( i );
	std::sort( order.begin(), order.end(), [ &saves ]( size_t a, size_t b ) { return saves[ a ].frame < saves[ b ].frame; } );
	const size_t step = carriedStep( saves, order );
	for( size_t k = order.empty() ? 0 : ( order.size() - 1 ) % step; k < order.size(); k += step )		// the newest of them always
	{
		const QuickSaveEntry &earlier = saves[ order[ k ] ];
		std::vector< char > bytes;
		if( earlier.frame > 0 && QuickSaves_packed( TheQuickSavePath, earlier, bytes ) )
		{
			carried.push_back( std::make_pair( earlier.frame, std::vector< char >() ) );
			entryBytes( earlier, bytes, carried.back().second );
		}
	}
	// the replay as it stood on that frame
	RecorderClass::ReplaySoFar so;
	if( !TheRecorder->replaySoFarAt( to.frame, to.commandOffset, so ) )
		return FALSE;
	const UnsignedInt commandsStart = TheRecorder->getRecordedCommandsStart();
	DEBUG_LOG(( "REWIND on frame %u: back to the match's save of frame %u (%u bytes of commands kept, %u earlier saves carried)\n",
		now, to.frame, (UnsignedInt)so.commands.size(), (UnsignedInt)carried.size() ));

	// the match recorded so far is closed and kept as a match's end keeps it: the part rewound over goes with it
	TheRecorder->stopRecording();

	// the save loaded in place, as a replay's jump loads it; the camera stays where the player is looking
	Coord3D lookingAt;
	TheTacticalView->getPosition( &lookingAt );
	const Real angle = TheTacticalView->getAngle();
	const Real pitch = TheTacticalView->getPitch();
	const Real zoom = TheTacticalView->getZoom();
	const Int framesPerSecond = TheGameEngine->getFramesPerSecondLimit();
	AsciiString path;
	path.format( "%sRewind%u.sav", TheGlobalData->getPath_UserData().str(), to.frame );
	Bool loaded = TheGameState->putQuickSaveCheckpoint( path, packed, to.rawSize );
	if( loaded )
		loaded = TheGameState->loadCheckpoint( path, []() {} );
	TheGameState->deleteCheckpoint( path );
	if( !loaded )
	{
		DEBUG_LOG(( "REWIND: the save of frame %u did not load; back to the menus\n", to.frame ));
		if( TheGameLogic->isInGame() )
			TheGameLogic->clearGameData( FALSE );
		TheGameEngine->reset();
		TheShell->showShell( TRUE );
		return FALSE;
	}
	SetGameLogicRandomState( to.random );
	// (G27) a save from before G27 - carried into this match's file from a watched replay - does not say whether a script
	// held the controls there (an intro); the watch saw it if it passed that frame
	if( TheScriptEngine != NULL && !TheScriptEngine->isInputHoldKnown() )
	{
		Bool held = FALSE;
		UnsignedInt since = 0;
		if( QuickSaves_heldWhenWatched( to.frame, held, since ) )
			TheScriptEngine->restoreInputHold( held, since );
	}
	// the checksums posted and not yet recorded on that frame, posted again as the live game posts its own
	for( size_t i = 0; i < to.postedCRCs.size(); ++i )
	{
		GameMessage *crc = TheMessageStream->appendMessage( GameMessage::MSG_LOGIC_CRC );
		crc->appendIntegerArgument( to.postedCRCs[ i ].first );
		crc->appendBooleanArgument( FALSE );
	}

	// recording goes on from that frame, the earlier saves first in its file
	TheCarriedEntries.swap( carried );
	TheCarriedCommandsStart = commandsStart;
	if( !TheRecorder->continueAfterLoad( so ) )
	{
		TheCarriedEntries.clear();
		DEBUG_LOG(( "REWIND: the game goes on from frame %u unrecorded\n", to.frame ));
	}

	TheTacticalView->lookAt( &lookingAt );
	TheTacticalView->setAngle( angle );
	TheTacticalView->setPitch( pitch );
	TheTacticalView->setZoom( zoom );
	TheTacticalView->forceRedraw();
	TheGameEngine->setFramesPerSecondLimit( framesPerSecond );
	if( TheControlBar )
		TheControlBar->markUIDirty();
	const UnsignedInt seconds = to.frame / LOGICFRAMES_PER_SECOND;
	if( TheInGameUI )
		TheInGameUI->message( UnicodeString( u"Rewound to %u:%02u" ), seconds / 60, seconds % 60 );
	DEBUG_LOG(( "REWIND done: the game stands on frame %u, recorded into '%s'\n", TheGameLogic->getFrame(),
		TheRecorder->getMode() == RECORDERMODETYPE_RECORD ? "the new replay" : "nothing" ));
	return TRUE;
}

void QuickSaves_serviceKeys( void )
{
	quickKeysTest();
	const Int asked = TheQuickKeyAsked;
	TheQuickKeyAsked = QUICK_KEY_NONE;
	if( asked == QUICK_KEY_NONE || TheGameState == NULL )
		return;
	if( !quickSaveAllowedNow() )
	{
		DEBUG_LOG(( "QUICK SAVE KEY: %s asked for where it cannot be made\n", asked == QUICK_KEY_SAVE ? "a save" : "a load" ));
		TheInGameUI->message( TheGameText->fetch( "GUI:QuickSaveNotNow" ) );
		return;
	}
	if( asked == QUICK_KEY_REWIND )
	{
		rewindNow();
		return;
	}
	if( asked == QUICK_KEY_SAVE )
	{
		// its own "game saved" line, and the replay so far beside it while the match is recorded (GameState.cpp)
		const SaveCode code = TheGameState->saveGame( AsciiString( QUICK_SAVE_FILE ), TheGameText->fetch( "GUI:QuickSaveName" ),
			SAVE_FILE_TYPE_NORMAL );
		DEBUG_LOG(( "QUICK SAVE KEY: saved on frame %u (%d)\n", TheGameLogic->getFrame(), (Int)code ));
		return;
	}
	if( !TheGameState->doesSaveGameExist( AsciiString( QUICK_SAVE_FILE ) ) )
	{
		TheInGameUI->message( TheGameText->fetch( "GUI:QuickSaveNone" ) );
		return;
	}
	AvailableGameInfo info;
	info.filename = QUICK_SAVE_FILE;
	info.next = info.prev = NULL;
	TheGameState->getSaveGameInfoFromFile( TheGameState->getFilePathInSaveDirectory( info.filename ), &info.saveGameInfo );
	DEBUG_LOG(( "QUICK SAVE KEY: loading the quick save from frame %u\n", TheGameLogic->getFrame() ));
	// as the load menu's own load does (PopupSaveLoad.cpp, doLoadGame)
	destroyQuitMenu();
	if( TheGameState->loadGame( info ) != SC_OK )
	{
		if( TheGameLogic->isInGame() )
			TheGameLogic->clearGameData( FALSE );
		TheGameEngine->reset();
		TheShell->showShell( TRUE );
	}
}
