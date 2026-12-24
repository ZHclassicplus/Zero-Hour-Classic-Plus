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

// FILE: MirrorMadnessBadge.cpp //////////////////////////////////////////////////////////////////
// (2026-12-13 MMB) made from the badge's notes, a text file that came with
// its pictures.  The badge's rendered menu moves and the Mirror Madness
// levels, played over the main menu as those notes say:
//
//	THE FOUR MENU MOVES: full screen 5120 x 1440 picture runs at 30 a second, each with its sound from its frame
//	1.  CHALLENGE in Solo Play (move 1), MIRROR MADNESS in the Challenge (move 2: the panels change while its
//	frames 34-42 cover the whole screen, and its last frame hands over to the levels), Back in Mirror Madness
//	(move 3, from the level up, started on the arrows' next loop frame 1, the panels changing under its frames
//	50-58), Back in the Challenge (move 4).  The menu's own still pictures the badge flies from and lands on
//	(its big Challenge emblem, the Solo Play icon) are not drawn while it is up.  An explosion is a layer of
//	its own over everything, playing to its end after the badge has landed, or fading out over 10 frames when
//	the player clicks on first.
//
//	THE LEVELS: the shield of the level the mouse was last on, its arrows looping over it on one clock (45
//	frames, loop frame 1 the arrows at their longest; "arrows loop.wav" on every loop frame 1, played as a
//	loop of the sound itself so the two never drift).  Up a level: the quarter's opening at once with its
//	sound, its last frame held until the clock's loop frame 1.  Down: on the next loop frame 1 the opening
//	backwards with "quadrant closes.wav", the quarter's arrow gone.
//
//	THE PICTURES: (G448, 2026-12-23) in the game's own folder, Data\MirrorMadnessBadge, each one cut to the box that
//	holds it (MirrorMadnessBadgeCodec.h) and kept as two JPEGs in a small file (MirrorMadnessBadgeSmall.h).  On the
//	PC the renders are made on, a picture whose PNG is newer is made again, by threads below the game's own, so the
//	game's folder is always whole.  A frame not in yet when it is due: the last one stays up.  The sounds are
//	WinMM's wave out, as the strike's countdown is (InGameUI.cpp), at the game's sound effects volume.
//
//	(2026-12-13 G46) The EEVEE renders, "game renders - EEVEE" (by the notes in that folder): every
//	picture is the whole 5120 x 1440 screen, drawn at (0, 0), the levels too.  The menu's own Challenge
//	pictures are the badge's frames now, drawn where the menu draws its own (MirrorMadnessBadge_drawsWindow):
//	the Solo Play icon move 4's last frame, the icon with the mouse on CHALLENGE move 1's first (the menu's glow
//	behind it, the menu's grow from the one to the other), the Challenge's emblem move 1's last.  And the badge
//	leaves with the player: EASY, MEDIUM or HARD flies it off at once (the Challenge exit), a Mirror Madness level
//	flies its shield and arrows off on the arrows' next loop frame 1 (the level's exit), and the game goes on
//	from that moment; once off the screen nothing of it is drawn until the menu is up again.
//
//	(2026-12-18 G78) The independent quarters ("game renders - EEVEE - independent
//	quarters", with notes of its own): the shield and the arrows are pictures of their own.
//	Q3 and Q4 open and close at once with the mouse, each on its own clock: an opening straight away at normal speed
//	with its sound; a closing first takes the quarter's arrow to loop frame 1 the shortest way at 4x (silent), then
//	plays the opening backwards at normal speed with the closing's sound; the mouse coming back turns a quarter round
//	on the spot (the same frames the other way, the matching sound from the matching place), and during the 4x
//	rewind it closes nothing - the arrow loops on from where it is.  Q1 and Q2's
//	arrows loop on the loop sound's clock as before.  The shield is one picture, or three parts (the top and Q4's
//	from the Q4 opening at Q4's frame, Q3's from the Q3 opening at Q3's frame) while both quarters move.  Both
//	quarters' sounds at once: each a little quieter.  Back: the quarters hurried to their ends and every arrow to
//	loop frame 1 at 4x, then move 3 from that level.  A level clicked: no rendered exit - the whole stack, every
//	arrow at its own frame and still moving, flown off at once by the table that came with them ("exit fly-out table.txt":
//	5 % bigger at the top of the lift, frame 8, then down to the bottom right), smooth between its rows.  Without
//	that folder the levels work as before.
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameClient/MirrorMadnessBadge.h"

// the display's side, set by W3DDisplay::init
MMBadgeTexture *(*TheMMBadgeTextureMake)( Int width, Int height ) = NULL;
void (*TheMMBadgeTextureFree)( MMBadgeTexture *texture ) = NULL;
void (*TheMMBadgeTextureSize)( MMBadgeTexture *texture, Int *width, Int *height ) = NULL;
Bool (*TheMMBadgeTextureWrite)( MMBadgeTexture *texture, Int width, Int height, const void *rows, Int pitch ) = NULL;
void (*TheMMBadgeTextureDraw)( MMBadgeTexture *texture, Int width, Int height, Real left, Real top, Real right,
	Real bottom, Real opacity ) = NULL;
void (*TheMMBadgeTextureDrawPart)( MMBadgeTexture *texture, Real sx0, Real sy0, Real sx1, Real sy1, Real left, Real top,
	Real right, Real bottom, Real opacity ) = NULL;		// (G78)

#if defined(_WIN32)

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <math.h>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Common/AudioAffect.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "GameClient/Display.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"

#include <objidl.h>
#include <ocidl.h>
#include <wincodec.h>		// (G448) the JPEGs of the badge's own small pictures

// zlib for the PNGs (built with its Z_PREFIX names, ZLib/zconf.h) and LZ4, last: with Z_PREFIX zconf.h makes 'Byte' a macro, and nothing
// after this may meet that
#include "LZ4/lz4.h"
#ifndef Z_PREFIX
#define Z_PREFIX
#endif
#include "ZLib/zlib.h"
#undef Byte
#include "MirrorMadnessBadgeCodec.h"
#include "MirrorMadnessBadgeSmall.h"

namespace
{

//-------------------------------------------------------------------------------------------------
// What there is
//-------------------------------------------------------------------------------------------------
const Real DESIGN_WIDTH = 5120.0f;		///< the screen everything was made for: every picture is all of it, at (0, 0)
const Real DESIGN_HEIGHT = 1440.0f;
const double FPS = 30.0;
const Int LOOP_FRAMES = 45;
const Int SAMPLE_RATE = 44100;
const Int SAMPLES_PER_FRAME = SAMPLE_RATE / 30;
const Int OPENING_FRAMES = 23;
const Int FADE_FRAMES = 10;
const Int LOOKAHEAD = 12;				///< frames asked for ahead of the one on the screen
const size_t KEEP_BYTES = (size_t)1200 << 20;	///< the unpacked pictures kept, at most (what is wanted now stays anyway);
													///< (G46) the full screen level pictures: the levels' loops all stay in
const Int SLOTS = 224;
const Int URGENT_WORKERS = 2;			///< of the threads, the ones that never make the cache ahead...
const Int WARM_WORKERS = 6;				///< ...and the most that do at once (a PNG unpacking holds about 60 MB)

enum Clip
{
	CLIP_MOVE1, CLIP_MOVE1_BOOM, CLIP_MOVE2, CLIP_MOVE2_BOOM, CLIP_MOVE3_L1, CLIP_MOVE3_L2, CLIP_MOVE3_L3,
	CLIP_MOVE3_BOOM, CLIP_MOVE4, CLIP_SHIELDS, CLIP_Q3_OPENING, CLIP_Q4_OPENING, CLIP_LOOP_Q1, CLIP_LOOP_Q2,
	CLIP_LOOP_Q3, CLIP_LOOP_Q4, CLIP_EXIT_CHALLENGE, CLIP_EXIT_L1, CLIP_EXIT_L2, CLIP_EXIT_L3,
	// (G78) the independent quarters
	CLIP_IQ_SHIELD_L1, CLIP_IQ_SHIELD_Q3, CLIP_IQ_SHIELD_Q4, CLIP_IQ_ARROWS_Q12, CLIP_IQ_ARROW_Q3_OPEN, CLIP_IQ_ARROW_Q3_LOOP,
	CLIP_IQ_ARROW_Q4_OPEN, CLIP_IQ_ARROW_Q4_LOOP, CLIP_COUNT
};

struct ClipInfo
{
	const char *folder;
	Int first;
	Int last;
	Int set;				///< (G78) 0: "game renders - EEVEE", 1: "game renders - EEVEE - independent quarters"
};

const ClipInfo CLIPS[ CLIP_COUNT ] =
{
	{ "move 1 - Solo Play to Challenge - badge", 1, 60 },
	{ "move 1 - explosion", 40, 160 },
	{ "move 2 - Challenge to Mirror Madness - badge", 1, 210 },
	{ "move 2 - explosion", 80, 210 },
	{ "move 3 - Mirror Madness to Challenge - from Level 1 - badge", 1, 113 },
	{ "move 3 - Mirror Madness to Challenge - from Level 2 - badge", 1, 113 },
	{ "move 3 - Mirror Madness to Challenge - from Level 3 - badge", 1, 113 },
	{ "move 3 - explosion - the same for all levels", 96, 216 },
	{ "move 4 - Challenge back to Solo Play - badge", 1, 34 },
	{ "levels - shield stills", 1, 272 },			// only frames 1, 137 and 272 (SHIELD_FRAME)
	{ "levels - Q3 opening - shield and arrow", 114, 136 },
	{ "levels - Q4 opening - shield and arrow", 249, 271 },
	{ "levels - arrow loop Q1", 1, 45 },
	{ "levels - arrow loop Q2", 1, 45 },
	{ "levels - arrow loop Q3", 136, 180 },
	{ "levels - arrow loop Q4", 271, 315 },
	{ "exit - Challenge to Easy Medium Hard - badge", 61, 90 },	// its frame 61 is move 1's 60, the emblem
	{ "exit - Mirror Madness Level 1 - badge", 1, 30 },			// each level's first frame: the level at loop frame 1
	{ "exit - Mirror Madness Level 2 - badge", 136, 165 },
	{ "exit - Mirror Madness Level 3 - badge", 271, 300 },
	{ "shield - Level 1", 1, 1, 1 },						// (G78) Q3 and Q4 closed
	{ "shield - Q3 opening", 114, 136, 1 },				// backwards: Q3 closing; 136 = Level 2
	{ "shield - Q4 opening", 249, 271, 1 },				// with Q3 open; 271 = Level 3
	{ "arrows Q1 Q2 - loop", 1, 45, 1 },					// always on
	{ "arrow Q3 - opening", 114, 136, 1 },
	{ "arrow Q3 - loop", 136, 180, 1 },					// 136 = loop frame 1 = the opening's last
	{ "arrow Q4 - opening", 249, 271, 1 },
	{ "arrow Q4 - loop", 271, 315, 1 },
};
const Int SHIELD_FRAME[ 4 ] = { 0, 1, 137, 272 };		///< a level's shield still

/// (G46) the menu's own Challenge pictures, as the badge's frames at the design's sizes and places
enum { STILL_SOLO, STILL_HOVER, STILL_EMBLEM, STILLS };
struct StillInfo
{
	Int clip;
	Int frame;
};
const StillInfo STILL[ STILLS ] =
{
	{ CLIP_MOVE4, 34 },		// Solo Play's Challenge icon: move 4's last frame
	{ CLIP_MOVE1, 1 },		// the icon with the mouse on CHALLENGE: move 1's first
	{ CLIP_MOVE1, 60 },		// the Challenge's emblem: move 1's last (move 3's last, move 4's start, the Challenge exit's first)
};

enum Sound
{
	SOUND_MOVE1, SOUND_MOVE2, SOUND_MOVE3_L1, SOUND_MOVE3_L2, SOUND_MOVE3_L3, SOUND_MOVE4, SOUND_OPENS, SOUND_CLOSES,
	SOUND_LOOP, SOUND_COUNT
};
const char *const SOUND_FILES[ SOUND_COUNT ] =
{
	"menu moves\\move 1 - Solo Play to Challenge.wav",
	"menu moves\\move 2 - Challenge to Mirror Madness.wav",
	"menu moves\\move 3 - Mirror Madness to Challenge - from Level 1.wav",
	"menu moves\\move 3 - Mirror Madness to Challenge - from Level 2.wav",
	"menu moves\\move 3 - Mirror Madness to Challenge - from Level 3.wav",
	"menu moves\\move 4 - Challenge back to Solo Play.wav",
	"quadrant opens.wav",
	"quadrant closes.wav",
	"arrows loop.wav",
};

/// (G448) the badge's own folder, in the game's: its pictures as small files (MirrorMadnessBadgeSmall.h) and its sounds, all it needs, and what
/// the game goes out with.  The renders' folder is there only on the PC the renders are made on: a picture or a sound that is newer there, or not
/// in the game's folder yet, is made or copied into it, so that a new render shows up at once and the game's folder is always whole
const char *const OWN_ROOT = "Data\\MirrorMadnessBadge\\";
/// (G471) That folder is named by the environment variable ZH_BADGE_RENDERS, or (G478) by the first line of RendersFolder.txt in the badge's own
/// folder.  Empty, which it is everywhere else: only the game's folder is used
const std::string &renderRoot( void )
{
	static const std::string root = []() -> std::string
	{
		const char *named = getenv( "ZH_BADGE_RENDERS" );
		std::string path( named != NULL ? named : "" );
		if( path.empty() )
		{
			FILE *file = fopen( ( std::string( OWN_ROOT ) + "RendersFolder.txt" ).c_str(), "r" );
			char line[ 512 ];
			if( file != NULL && fgets( line, sizeof( line ), file ) != NULL )
				path = line;
			if( file != NULL )
				fclose( file );
			while( !path.empty() && (unsigned char)path[ path.size() - 1 ] <= ' ' )
				path.erase( path.size() - 1 );
		}
		if( !path.empty() && path[ path.size() - 1 ] != '\\' && path[ path.size() - 1 ] != '/' )
			path += '\\';
		return path;
	}();
	return root;
}
const char *const PICTURE_FOLDER = "game renders - EEVEE\\";		// (G46) was "game renders - Cycles 700\\"
const char *const SOUND_FOLDER = "sound v6\\";		// (G47) v5 with the landings 50 % louder
const char *const SOUND_FOLDER_BEFORE = "sound v5\\";	///< where a sound not in v6 is found
const char *const PICTURE_FOLDER_IQ = "game renders - EEVEE - independent quarters\\";	// (G78)

Bool moveIsExit( Int move )
{
	return move == MMB_MOVE_EXIT_CHALLENGE || move == MMB_MOVE_EXIT_LEVEL;
}

Int moveBadgeClip( Int move, Int level )
{
	const Int l = level >= 1 && level <= 3 ? level - 1 : 0;
	switch( move )
	{
		case MMB_MOVE_SOLO_TO_CHALLENGE: return CLIP_MOVE1;
		case MMB_MOVE_CHALLENGE_TO_MIRROR: return CLIP_MOVE2;
		case MMB_MOVE_MIRROR_TO_CHALLENGE: return CLIP_MOVE3_L1 + l;
		case MMB_MOVE_EXIT_CHALLENGE: return CLIP_EXIT_CHALLENGE;
		case MMB_MOVE_EXIT_LEVEL: return CLIP_EXIT_L1 + l;
		default: return CLIP_MOVE4;
	}
}

/// the pictures the move's badge runs, counted from 1 whatever its first frame's number (an exit's starts at 61, 136, 271)
Int moveFrames( Int move, Int level )
{
	const ClipInfo &clip = CLIPS[ moveBadgeClip( move, level ) ];
	return clip.last - clip.first + 1;
}

Int moveBoomClip( Int move )
{
	switch( move )
	{
		case MMB_MOVE_SOLO_TO_CHALLENGE: return CLIP_MOVE1_BOOM;
		case MMB_MOVE_CHALLENGE_TO_MIRROR: return CLIP_MOVE2_BOOM;
		case MMB_MOVE_MIRROR_TO_CHALLENGE: return CLIP_MOVE3_BOOM;
		default: return -1;		// move 4 and the exits have none
	}
}

/// the move's sound; -1 none (the exits have none yet)
Int moveSound( Int move, Int level )
{
	const Int l = level >= 1 && level <= 3 ? level - 1 : 0;
	switch( move )
	{
		case MMB_MOVE_SOLO_TO_CHALLENGE: return SOUND_MOVE1;
		case MMB_MOVE_CHALLENGE_TO_MIRROR: return SOUND_MOVE2;
		case MMB_MOVE_MIRROR_TO_CHALLENGE: return SOUND_MOVE3_L1 + l;
		case MMB_MOVE_CHALLENGE_TO_SOLO: return SOUND_MOVE4;
		default: return -1;
	}
}

/// a quarter's arrow loop picture at loop frame index k (0: loop frame 1)
Int loopClip( Int quarter )
{
	return CLIP_LOOP_Q1 + quarter - 1;
}

Int loopPicture( Int quarter, Int k )
{
	return CLIPS[ loopClip( quarter ) ].first + k;
}

//-------------------------------------------------------------------------------------------------
// The pictures, unpacked by the threads into slots the game asks for
//-------------------------------------------------------------------------------------------------
enum SlotState { SLOT_FREE, SLOT_QUEUED, SLOT_LOADING, SLOT_READY, SLOT_FAILED };

struct Slot
{
	Int clip;
	Int frame;
	Int state;
	Int priority;				///< smaller first
	Int generation;			///< a slot given to another picture, or emptied, gets a new one
	UnsignedInt wanted;		///< the picture of the screen that last asked for it
	MMBadgeCodec::Picture picture;
};

struct WarmJob
{
	Int clip;
	Int frame;
};

/// what the threads share with the game, behind the mutex; made once and never freed, so the threads can
/// never meet it taken down on the way out of the game
struct Shared
{
	std::mutex mutex;
	std::condition_variable work;
	Slot slot[ SLOTS ];
	std::vector< WarmJob > warm;
	size_t warmNext;
	Bool warming;
	size_t readyBytes;
	UnsignedInt serial;
	std::string own[ CLIP_COUNT ];					///< (G448) each clip's folder in the game's
	std::string render[ CLIP_COUNT ];				///< and where its PNGs are; empty: nowhere
	std::atomic< Int > built;
	std::atomic< Int > unwritten;				///< (G448) of those: their small file could not be made or written
	std::atomic< unsigned long long > smallBytes;
	std::atomic< Int > fromCache;
	std::atomic< Int > failed;
	std::atomic< Int > checked;
	std::atomic< Int > busyWorkers;
	Int workers;
	std::atomic< Int > boxWidth[ CLIP_COUNT ];		///< (G46) the biggest box of each clip's pictures met so far
	std::atomic< Int > boxHeight[ CLIP_COUNT ];
	std::atomic< Int > boxGrew;						///< one of them grew since the layers were last sized

	Shared() : warmNext( 0 ), warming( FALSE ), readyBytes( 0 ), serial( 1 ), built( 0 ), unwritten( 0 ), smallBytes( 0 ), fromCache( 0 ), failed( 0 ),
		checked( 0 ), busyWorkers( 0 ), workers( 0 ), boxGrew( 0 )
	{
		for( Int c = 0; c < CLIP_COUNT; ++c )
		{
			boxWidth[ c ] = 0;
			boxHeight[ c ] = 0;
		}
		for( Int i = 0; i < SLOTS; ++i )
		{
			slot[ i ].clip = -1;
			slot[ i ].frame = 0;
			slot[ i ].state = SLOT_FREE;
			slot[ i ].priority = 0;
			slot[ i ].generation = 0;
			slot[ i ].wanted = 0;
		}
	}
};
Shared *s = NULL;

/// (G46) a box of a clip's picture met: the biggest of them kept, for the layers' sizes
void atomicMax( std::atomic< Int > &value, Int candidate, Bool &grew )
{
	Int was = value.load();
	while( candidate > was )
	{
		if( value.compare_exchange_weak( was, candidate ) )
		{
			grew = TRUE;
			return;
		}
	}
}

void noteBox( Int clip, Int width, Int height )
{
	if( clip < 0 || clip >= CLIP_COUNT )
		return;
	Bool grew = FALSE;
	atomicMax( s->boxWidth[ clip ], width, grew );
	atomicMax( s->boxHeight[ clip ], height, grew );
	if( grew )
		s->boxGrew = 1;
}

/// (G448) a clip's folder below one of the two roots
std::string clipFolder( const char *root, Int clip )
{
	return std::string( root ) + ( CLIPS[ clip ].set == 1 ? PICTURE_FOLDER_IQ : PICTURE_FOLDER ) + CLIPS[ clip ].folder;
}

void picturePaths( Int clip, Int frame, std::string &png, std::string &own )
{
	char leaf[ 32 ];
	snprintf( leaf, sizeof( leaf ), "\\frame_%04d", frame );
	own = s->own[ clip ] + leaf + ".mmj";
	if( s->render[ clip ].empty() )
		png.clear();
	else
		png = s->render[ clip ] + leaf + ".png";
}

Bool fileStat( const std::string &path, unsigned long long &bytes, unsigned long long &time )
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	if( !GetFileAttributesExA( path.c_str(), GetFileExInfoStandard, &data ) || ( data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ) )
		return FALSE;
	bytes = ( (unsigned long long)data.nFileSizeHigh << 32 ) | data.nFileSizeLow;
	time = ( (unsigned long long)data.ftLastWriteTime.dwHighDateTime << 32 ) | data.ftLastWriteTime.dwLowDateTime;
	return TRUE;
}

/// a file's bytes, or its first `most` of them
Bool fileRead( const std::string &path, std::vector< unsigned char > &bytes, size_t most = 0 )
{
	FILE *file = fopen( path.c_str(), "rb" );
	if( file == NULL )
		return FALSE;
	_fseeki64( file, 0, SEEK_END );
	long long size = _ftelli64( file );
	_fseeki64( file, 0, SEEK_SET );
	if( size < 0 )
	{
		fclose( file );
		return FALSE;
	}
	if( most > 0 && (unsigned long long)size > most )
		size = (long long)most;
	bytes.resize( (size_t)size );
	const size_t got = size > 0 ? fread( &bytes[ 0 ], 1, (size_t)size, file ) : 0;
	fclose( file );
	return got == (size_t)size;
}

/// written whole beside it and then put in its place, so a half-written file is never read
Bool fileWriteReplacing( const std::string &path, const std::vector< unsigned char > &bytes, Int worker )
{
	char tail[ 24 ];
	snprintf( tail, sizeof( tail ), ".%d.part", worker );
	const std::string part = path + tail;
	FILE *file = fopen( part.c_str(), "wb" );
	if( file == NULL )
		return FALSE;
	const size_t put = bytes.empty() ? 0 : fwrite( &bytes[ 0 ], 1, bytes.size(), file );
	const Bool closed = fclose( file ) == 0;
	if( put != bytes.size() || !closed )
		return FALSE;
	return MoveFileExA( part.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING ) != 0;
}

/** A picture from its own small file, made from the PNG (and that file written) when it is not there or is of an older render.  `keep` FALSE:
	* only make sure the small file is right */
Bool loadPicture( MMBadgeSmall::Library &library, Int clip, Int frame, MMBadgeCodec::Picture &picture, Int worker, Bool keep )
{
	std::string png, own;
	picturePaths( clip, frame, png, own );
	unsigned long long bytes = 0, time = 0;
	const Bool rendered = !png.empty() && fileStat( png, bytes, time );
	std::vector< unsigned char > file;
	MMBadgeSmall::Head head;
	if( fileRead( own, file, keep ? 0 : sizeof( MMBadgeSmall::Head ) ) && MMBadgeSmall::readHead( file, head )
		&& ( !rendered || ( head.sourceBytes == bytes && head.sourceTime == time ) ) && ( !keep || MMBadgeSmall::unpack( library, file, picture ) ) )
	{
		if( keep )
			++s->fromCache;
		else
			++s->checked;
		noteBox( clip, head.width, head.height );
		return TRUE;
	}
	if( !rendered )
	{
		++s->failed;
		return FALSE;
	}
	std::vector< unsigned char > data;
	if( !fileRead( png, data ) || data.empty() )
	{
		++s->failed;
		return FALSE;
	}
	int width = 0, height = 0;
	std::vector< unsigned char > rgba;
	std::string why;
	if( !MMBadgeCodec::decodePng( &data[ 0 ], data.size(), width, height, rgba, why ) )
	{
		++s->failed;
		return FALSE;
	}
	std::vector< unsigned char >().swap( data );
	MMBadgeCodec::Picture made;
	MMBadgeCodec::boxAndPremultiply( rgba, width, height, made );
	std::vector< unsigned char >().swap( rgba );
	noteBox( clip, made.width, made.height );
	std::vector< unsigned char > packed;
	if( MMBadgeSmall::pack( library, made, bytes, time, packed ) && fileWriteReplacing( own, packed, worker ) )
		s->smallBytes += packed.size();
	else
		++s->unwritten;
	++s->built;
	if( keep )
	{
		picture.bgra.swap( made.bgra );
		picture.sourceWidth = made.sourceWidth;
		picture.sourceHeight = made.sourceHeight;
		picture.x = made.x;
		picture.y = made.y;
		picture.width = made.width;
		picture.height = made.height;
	}
	return TRUE;
}

void workerMain( Int index )
{
	MMBadgeSmall::Library library;		// (G448) Windows' JPEG reader, one a thread
	std::unique_lock< std::mutex > lock( s->mutex );
	for( ;; )
	{
		// the picture wanted soonest; one nobody has asked for lately goes back unread
		Slot *best = NULL;
		for( Int i = 0; i < SLOTS; ++i )
		{
			Slot &slot = s->slot[ i ];
			if( slot.state != SLOT_QUEUED )
				continue;
			if( slot.wanted + 3 < s->serial )
			{
				slot.state = SLOT_FREE;
				slot.clip = -1;
				++slot.generation;
				continue;
			}
			if( best == NULL || slot.priority < best->priority )
				best = &slot;
		}
		if( best != NULL )
		{
			best->state = SLOT_LOADING;
			const Int clip = best->clip, frame = best->frame, generation = best->generation;
			++s->busyWorkers;
			lock.unlock();
			MMBadgeCodec::Picture picture;
			const Bool loaded = loadPicture( library, clip, frame, picture, index, TRUE );
			lock.lock();
			--s->busyWorkers;
			if( best->generation == generation && best->state == SLOT_LOADING )
			{
				if( loaded )
				{
					best->picture.bgra.swap( picture.bgra );
					best->picture.sourceWidth = picture.sourceWidth;
					best->picture.sourceHeight = picture.sourceHeight;
					best->picture.x = picture.x;
					best->picture.y = picture.y;
					best->picture.width = picture.width;
					best->picture.height = picture.height;
					best->state = SLOT_READY;
					s->readyBytes += best->picture.bytes();
				}
				else
					best->state = SLOT_FAILED;
			}
			continue;
		}
		if( index >= URGENT_WORKERS && index < URGENT_WORKERS + WARM_WORKERS && s->warming && s->warmNext < s->warm.size() )
		{
			const WarmJob job = s->warm[ s->warmNext++ ];
			++s->busyWorkers;
			lock.unlock();
			MMBadgeCodec::Picture unused;
			loadPicture( library, job.clip, job.frame, unused, index, FALSE );
			lock.lock();
			--s->busyWorkers;
			continue;
		}
		s->work.wait( lock );
	}
}

//-------------------------------------------------------------------------------------------------
// The slots, from the game's side (the mutex held)
//-------------------------------------------------------------------------------------------------
Slot *storeFind( Int clip, Int frame )
{
	for( Int i = 0; i < SLOTS; ++i )
		if( s->slot[ i ].clip == clip && s->slot[ i ].frame == frame && s->slot[ i ].state != SLOT_FREE )
			return &s->slot[ i ];
	return NULL;
}

void slotEmpty( Slot &slot )
{
	if( slot.state == SLOT_READY )
		s->readyBytes -= slot.picture.bytes();
	std::vector< unsigned char >().swap( slot.picture.bgra );
	slot.picture.width = slot.picture.height = 0;
	slot.state = SLOT_FREE;
	slot.clip = -1;
	++slot.generation;
}

/// the picture when it is in; asked for (at that priority) when it is not
const MMBadgeCodec::Picture *storeWant( Int clip, Int frame, Int priority )
{
	if( clip < 0 || clip >= CLIP_COUNT || frame < CLIPS[ clip ].first || frame > CLIPS[ clip ].last )
		return NULL;
	Slot *slot = storeFind( clip, frame );
	if( slot != NULL )
	{
		slot->wanted = s->serial;
		if( slot->state == SLOT_QUEUED && priority < slot->priority )
			slot->priority = priority;
		return slot->state == SLOT_READY ? &slot->picture : NULL;
	}
	// a free slot, else the one not asked for the longest, not one asked for in this picture
	Slot *use = NULL;
	for( Int i = 0; i < SLOTS && use == NULL; ++i )
		if( s->slot[ i ].state == SLOT_FREE )
			use = &s->slot[ i ];
	if( use == NULL )
		for( Int i = 0; i < SLOTS; ++i )
		{
			Slot &other = s->slot[ i ];
			if( other.state == SLOT_LOADING || other.wanted == s->serial )
				continue;
			if( use == NULL || other.wanted < use->wanted )
				use = &other;
		}
	if( use == NULL )
		return NULL;
	slotEmpty( *use );
	use->clip = clip;
	use->frame = frame;
	use->state = SLOT_QUEUED;
	use->priority = priority;
	use->wanted = s->serial;
	s->work.notify_one();
	return NULL;
}

/// the unpacked pictures down to KEEP_BYTES, the ones not asked for the longest first
void storeTrim( void )
{
	while( s->readyBytes > KEEP_BYTES )
	{
		Slot *oldest = NULL;
		for( Int i = 0; i < SLOTS; ++i )
		{
			Slot &slot = s->slot[ i ];
			if( slot.state == SLOT_READY && slot.wanted != s->serial && ( oldest == NULL || slot.wanted < oldest->wanted ) )
				oldest = &slot;
		}
		if( oldest == NULL )
			return;
		slotEmpty( *oldest );
	}
}

void storeClear( void )
{
	for( Int i = 0; i < SLOTS; ++i )
	{
		Slot &slot = s->slot[ i ];
		if( slot.state == SLOT_LOADING )
		{
			++slot.generation;			// what its thread brings is not kept
			slot.state = SLOT_FREE;
			slot.clip = -1;
		}
		else
			slotEmpty( slot );
	}
	s->readyBytes = 0;
}

//-------------------------------------------------------------------------------------------------
// The sounds: WinMM's wave out, one handle for the moves and the arrows' loop, one each for the
// quarters opening and closing
//-------------------------------------------------------------------------------------------------
enum { CHANNEL_MAIN, CHANNEL_OPEN, CHANNEL_CLOSE, CHANNEL_Q3, CHANNEL_Q4, CHANNELS };	// (G78) Q3's and Q4's own

struct SoundData
{
	std::vector< short > samples;		///< stereo, 44100 a second
	Bool ok;
};

struct Queued
{
	WAVEHDR header;
	std::vector< short > samples;
};

struct Channel
{
	HWAVEOUT out;
	Bool failed;
	std::vector< Queued * > queued;
};

struct Audio
{
	SoundData sound[ SOUND_COUNT ];
	Channel channel[ CHANNELS ];
};
Audio *audio = NULL;

Bool soundRead( const std::string &path, SoundData &sound )
{
	std::vector< unsigned char > bytes;
	sound.ok = FALSE;
	if( !fileRead( path, bytes ) || bytes.size() < 12 || memcmp( &bytes[ 0 ], "RIFF", 4 ) != 0 || memcmp( &bytes[ 8 ], "WAVE", 4 ) != 0 )
		return FALSE;
	size_t at = 12;
	Bool formatOk = FALSE;
	while( at + 8 <= bytes.size() )
	{
		unsigned int length = 0;
		memcpy( &length, &bytes[ at + 4 ], 4 );
		const unsigned char *body = &bytes[ at + 8 ];
		if( (size_t)length > bytes.size() - at - 8 )
			length = (unsigned int)( bytes.size() - at - 8 );
		if( memcmp( &bytes[ at ], "fmt ", 4 ) == 0 && length >= 16 )
		{
			unsigned short tag = 0, channels = 0, bits = 0;
			unsigned int rate = 0;
			memcpy( &tag, body, 2 );
			memcpy( &channels, body + 2, 2 );
			memcpy( &rate, body + 4, 4 );
			memcpy( &bits, body + 14, 2 );
			formatOk = tag == 1 && channels == 2 && rate == (unsigned int)SAMPLE_RATE && bits == 16;
		}
		else if( memcmp( &bytes[ at ], "data", 4 ) == 0 && formatOk )
		{
			sound.samples.resize( length / 2 );
			if( !sound.samples.empty() )
				memcpy( &sound.samples[ 0 ], body, sound.samples.size() * 2 );
			sound.ok = !sound.samples.empty();
			return sound.ok;
		}
		at += 8 + (size_t)length + ( length & 1 );
	}
	return FALSE;
}

Bool channelOpen( Channel &channel )
{
	if( channel.out != NULL )
		return TRUE;
	if( channel.failed )
		return FALSE;
	WAVEFORMATEX format;
	memset( &format, 0, sizeof( format ) );
	format.wFormatTag = WAVE_FORMAT_PCM;
	format.nChannels = 2;
	format.nSamplesPerSec = SAMPLE_RATE;
	format.wBitsPerSample = 16;
	format.nBlockAlign = 4;
	format.nAvgBytesPerSec = SAMPLE_RATE * 4;
	if( waveOutOpen( &channel.out, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL ) != MMSYSERR_NOERROR )
	{
		channel.out = NULL;
		channel.failed = TRUE;
		DEBUG_LOG(( "MM BADGE: no wave out for the badge's sounds; it plays without them\n" ));
		return FALSE;
	}
	return TRUE;
}

/// the buffers the device is done with given back
void channelTidy( Channel &channel )
{
	for( size_t i = 0; i < channel.queued.size(); )
	{
		Queued *queued = channel.queued[ i ];
		if( ( queued->header.dwFlags & WHDR_DONE ) == 0 )
		{
			++i;
			continue;
		}
		waveOutUnprepareHeader( channel.out, &queued->header, sizeof( WAVEHDR ) );
		delete queued;
		channel.queued.erase( channel.queued.begin() + i );
	}
}

void channelStop( Channel &channel )
{
	if( channel.out == NULL )
		return;
	waveOutReset( channel.out );
	channelTidy( channel );
}

/** a sound after what the channel is playing; a loop goes round until it is broken.  NULL: not played.
	* (G78) gain: below 1 a little quieter; fromFrame: started that many sample frames in (a quarter turned round) */
Queued *channelQueue( Channel &channel, Int sound, Bool loop, Real gain = 1.0f, long long fromFrame = 0 )
{
	if( audio == NULL || sound < 0 || sound >= SOUND_COUNT || !audio->sound[ sound ].ok || !channelOpen( channel ) )
		return NULL;
	channelTidy( channel );
	Real volume = TheAudio != NULL ? TheAudio->getVolume( AudioAffect_Sound ) : 1.0f;
	if( volume < 0.0f ) volume = 0.0f;
	if( volume > 1.0f ) volume = 1.0f;
	const Int scale = (Int)( volume * gain * 4096.0f + 0.5f );
	const std::vector< short > &from = audio->sound[ sound ].samples;
	const size_t skip = fromFrame > 0 ? (size_t)MIN( (unsigned long long)fromFrame * 2ULL, (unsigned long long)from.size() ) : 0;
	if( skip >= from.size() )
		return NULL;		// nothing of it is left to play
	Queued *queued = new Queued;
	queued->samples.resize( from.size() - skip );
	for( size_t i = 0; i < queued->samples.size(); ++i )
		queued->samples[ i ] = (short)( ( (Int)from[ skip + i ] * scale ) / 4096 );
	memset( &queued->header, 0, sizeof( WAVEHDR ) );
	queued->header.lpData = (LPSTR)&queued->samples[ 0 ];
	queued->header.dwBufferLength = (DWORD)( queued->samples.size() * 2 );
	if( waveOutPrepareHeader( channel.out, &queued->header, sizeof( WAVEHDR ) ) != MMSYSERR_NOERROR )
	{
		delete queued;
		return NULL;
	}
	if( loop )
	{
		// WinMM wants the loop's flags after the header is prepared
		queued->header.dwFlags |= WHDR_BEGINLOOP | WHDR_ENDLOOP;
		queued->header.dwLoops = 0x7FFFFFFF;
	}
	if( waveOutWrite( channel.out, &queued->header, sizeof( WAVEHDR ) ) != MMSYSERR_NOERROR )
	{
		waveOutUnprepareHeader( channel.out, &queued->header, sizeof( WAVEHDR ) );
		delete queued;
		return NULL;
	}
	channel.queued.push_back( queued );
	return queued;
}

/// the samples played since the channel last started from nothing; -1 without a device
long long channelPosition( Channel &channel )
{
	if( channel.out == NULL )
		return -1;
	MMTIME time;
	memset( &time, 0, sizeof( time ) );
	time.wType = TIME_SAMPLES;
	if( waveOutGetPosition( channel.out, &time, sizeof( time ) ) != MMSYSERR_NOERROR )
		return -1;
	if( time.wType == TIME_SAMPLES )
		return (long long)time.u.sample;
	if( time.wType == TIME_BYTES )
		return (long long)time.u.cb / 4;
	return -1;
}

/// (G78) something queued on it still sounds
Bool channelPlaying( Channel &channel )
{
	for( size_t i = 0; i < channel.queued.size(); ++i )
		if( ( channel.queued[ i ]->header.dwFlags & WHDR_DONE ) == 0 )
			return TRUE;
	return FALSE;
}

/// (G78) the channel's own loudness, 0..1 (the arrows' loop sound fading out before move 3)
void channelLoudness( Channel &channel, Real level )
{
	if( channel.out == NULL )
		return;
	if( level < 0.0f ) level = 0.0f;
	if( level > 1.0f ) level = 1.0f;
	const DWORD v = (DWORD)( level * 65535.0f + 0.5f );
	waveOutSetVolume( channel.out, v | ( v << 16 ) );
}

Bool channelHolds( Channel &channel, Queued *queued )
{
	for( size_t i = 0; i < channel.queued.size(); ++i )
		if( channel.queued[ i ] == queued )
			return TRUE;
	return FALSE;
}

void soundPlay( Int which, Int sound )
{
	if( audio == NULL )
		return;
	channelStop( audio->channel[ which ] );
	channelQueue( audio->channel[ which ], sound, FALSE );
}

long long soundLength( Int sound )
{
	return audio != NULL && audio->sound[ sound ].ok ? (long long)audio->sound[ sound ].samples.size() / 2 : 0;
}

//-------------------------------------------------------------------------------------------------
// The layers on the screen, each a texture with the picture it holds
//-------------------------------------------------------------------------------------------------
enum { LAYER_MOVE, LAYER_BOOM, LAYER_BASE, LAYER_Q1, LAYER_Q2, LAYER_Q3, LAYER_Q4, LAYER_BASE2, LAYER_STILL,
	LAYERS = LAYER_STILL + STILLS };	///< (G46) the menu's three Challenge pictures from LAYER_STILL on; (G78) LAYER_BASE2
										///< the shield's Q3 part while Q3 and Q4 move at once

struct Layer
{
	MMBadgeTexture *texture;
	Int clip;					///< what it holds, -1 nothing
	Int frame;
	Int x, y, width, height;
	Int sourceWidth, sourceHeight;
};
Layer layer[ LAYERS ];

void layerForget( Layer &l )
{
	l.clip = -1;
	l.frame = 0;
}

void layerFree( Layer &l )
{
	if( l.texture != NULL && TheMMBadgeTextureFree != NULL )
		TheMMBadgeTextureFree( l.texture );
	l.texture = NULL;
	layerForget( l );
}

/// the layer's texture at least that big; made when the menu comes up, so the first frame of a move does not
/// wait on it (and its Direct3D 11 copy made at once, by a first write)
Bool layerEnsure( Layer &l, Int width, Int height )
{
	Int haveWidth = 0, haveHeight = 0;
	if( l.texture != NULL )
		TheMMBadgeTextureSize( l.texture, &haveWidth, &haveHeight );
	if( l.texture != NULL && haveWidth >= width && haveHeight >= height )
		return TRUE;
	if( l.texture != NULL )
		TheMMBadgeTextureFree( l.texture );
	layerForget( l );
	l.texture = TheMMBadgeTextureMake( MAX( width, haveWidth ), MAX( height, haveHeight ) );
	if( l.texture == NULL )
		return FALSE;
	const unsigned int clear = 0;
	TheMMBadgeTextureWrite( l.texture, 1, 1, &clear, 4 );
	return TRUE;
}

/// the layer made to hold that picture, when it is in (the mutex held); FALSE: it keeps what it had
Bool layerHold( Layer &l, Int clip, Int frame, Int priority )
{
	if( l.clip == clip && l.frame == frame )
	{
		storeWant( clip, frame, priority );		// still wanted, so it stays
		return TRUE;
	}
	const MMBadgeCodec::Picture *picture = storeWant( clip, frame, priority );
	if( picture == NULL )
		return FALSE;
	if( picture->width > 0 && picture->height > 0 )
	{
		if( !layerEnsure( l, picture->width, picture->height ) )
			return FALSE;
		if( !TheMMBadgeTextureWrite( l.texture, picture->width, picture->height, &picture->bgra[ 0 ], picture->width * 4 ) )
		{
			layerForget( l );
			return FALSE;
		}
	}
	l.clip = clip;
	l.frame = frame;
	l.x = picture->x;
	l.y = picture->y;
	l.width = picture->width;
	l.height = picture->height;
	l.sourceWidth = picture->sourceWidth;
	l.sourceHeight = picture->sourceHeight;
	return TRUE;
}

/** (G441) On a screen of another shape than 32:9 the badge keeps its own shape.  The menu puts the middle of each of its
	* pieces where a stretch of the 800x600 it was drawn at would put it, and draws the piece at one scale
	* (GameWindowManagerScript.cpp, keepShapePlace).  The badge does the same: its middle goes where the stretch puts it and
	* the picture is drawn around it at the menu's scale, so it leaves from and lands on the menu's own pictures.  For that the
	* badge's middle in every picture has to be known: measured on the renders (the box of what is solid in them), by the
	* frame, in the pixels of the 5120 x 1440 screen they were made for. */
struct Middle
{
	Int frame;
	Real x, y;
};
const Real EMBLEM_X = 1804.5f, EMBLEM_Y = 724.0f;		///< the Challenge's emblem, the levels' shield
const Middle MOVE1_MIDDLES[] =		///< the Solo Play icon (the mouse on it), a lift, then across to the emblem in 8 frames
{
	{ 1, 3485.0f, 1128.5f }, { 7, 3484.5f, 1125.5f }, { 10, 3475.5f, 1085.0f }, { 13, 3465.0f, 1032.5f }, { 16, 3459.5f, 1006.0f },
	{ 19, 3462.5f, 1002.0f }, { 22, 3465.5f, 1008.0f }, { 23, 3427.0f, 1002.0f }, { 24, 3310.0f, 983.5f }, { 25, 3111.0f, 951.5f },
	{ 26, 2832.0f, 905.0f }, { 27, 2501.0f, 847.5f }, { 28, 2168.5f, 789.0f }, { 29, 1909.0f, 743.0f }, { 30, EMBLEM_X, EMBLEM_Y },
};
const Middle MOVE2_MIDDLES[] =		///< up into the middle of the screen, which it covers in frames 34 to 42, and back turning round
{
	{ 22, EMBLEM_X, EMBLEM_Y }, { 23, 1850.0f, 724.0f }, { 24, 1920.0f, 724.0f }, { 25, 2013.5f, 723.0f }, { 26, 2129.0f, 723.0f },
	{ 27, 2246.5f, 722.0f }, { 28, 2348.0f, 722.0f }, { 29, 2425.0f, 721.0f }, { 30, 2479.0f, 721.0f }, { 31, 2517.0f, 720.0f },
	{ 32, 2541.0f, 720.0f }, { 33, 2555.0f, 720.0f }, { 34, 2560.0f, 720.0f }, { 46, 2560.0f, 720.0f }, { 47, 2550.5f, 720.0f },
	{ 48, 2522.6f, 720.0f }, { 49, 2478.0f, 720.0f }, { 50, 2418.0f, 721.0f }, { 51, 2346.0f, 721.0f }, { 52, 2266.0f, 722.0f },
	{ 53, 2182.0f, 722.0f }, { 54, 2098.0f, 722.0f }, { 55, 2018.0f, 723.0f }, { 56, 1947.0f, 723.0f }, { 57, 1887.0f, 723.0f },
	{ 58, 1842.0f, 724.0f }, { 59, 1814.0f, 724.0f }, { 60, EMBLEM_X, EMBLEM_Y },
};
const Int MOVE3_BEHIND_MOVE2 = 16;		///< move 3 flies up and back as move 2 does, that many frames later
const Middle MOVE4_MIDDLES[] =		///< a hop and back to the Solo Play icon
{
	{ 1, EMBLEM_X, EMBLEM_Y }, { 4, 1811.0f, 715.5f }, { 5, 1826.0f, 695.5f }, { 6, 1843.5f, 671.0f }, { 7, 1858.5f, 650.5f },
	{ 8, 1865.0f, 642.0f }, { 9, 1955.5f, 666.5f }, { 10, 2187.5f, 729.0f }, { 11, 2494.5f, 812.0f }, { 12, 2811.5f, 899.0f },
	{ 13, 3088.0f, 975.5f }, { 14, 3292.5f, 1034.0f }, { 15, 3417.0f, 1072.0f }, { 16, 3473.5f, 1091.0f }, { 17, 3488.5f, 1098.0f },
	{ 19, 3490.0f, 1100.5f }, { 22, 3490.0f, 1113.5f }, { 25, 3490.0f, 1130.0f },
};

/// the row of the table at that frame, a straight line between two rows, the first and the last row outside them
void middleAt( const Middle *rows, Int count, Int frame, Real &x, Real &y )
{
	Int i = 0;
	while( i < count - 1 && rows[ i + 1 ].frame <= frame )
		++i;
	x = rows[ i ].x;
	y = rows[ i ].y;
	if( i < count - 1 && frame > rows[ i ].frame )
	{
		const Real part = (Real)( frame - rows[ i ].frame ) / (Real)( rows[ i + 1 ].frame - rows[ i ].frame );
		x += ( rows[ i + 1 ].x - x ) * part;
		y += ( rows[ i + 1 ].y - y ) * part;
	}
}

struct Fly;
void flyMiddle( Int frame, Real &x, Real &y );		///< the emblem's middle in the exits' table at its frame (1-30)

/// (G441) the badge's middle in that picture; covers: how far it is on its way to covering the screen, 0 to 1
void badgeMiddle( Int clip, Int frame, Real &x, Real &y, Real &covers )
{
	covers = 0.0f;
	x = EMBLEM_X;
	y = EMBLEM_Y;
	switch( clip )
	{
		case CLIP_MOVE1:
			middleAt( MOVE1_MIDDLES, ARRAY_SIZE( MOVE1_MIDDLES ), frame, x, y );
			break;
		case CLIP_MOVE2:
		case CLIP_MOVE3_L1:
		case CLIP_MOVE3_L2:
		case CLIP_MOVE3_L3:
			middleAt( MOVE2_MIDDLES, ARRAY_SIZE( MOVE2_MIDDLES ), clip == CLIP_MOVE2 ? frame : frame - MOVE3_BEHIND_MOVE2, x, y );
			covers = ( x - EMBLEM_X ) / ( 0.5f * DESIGN_WIDTH - EMBLEM_X );
			break;
		case CLIP_MOVE4:
			middleAt( MOVE4_MIDDLES, ARRAY_SIZE( MOVE4_MIDDLES ), frame, x, y );
			break;
		case CLIP_EXIT_CHALLENGE:
			flyMiddle( frame - CLIPS[ CLIP_EXIT_CHALLENGE ].first + 1, x, y );
			break;
		case CLIP_EXIT_L1:
		case CLIP_EXIT_L2:
		case CLIP_EXIT_L3:
			flyMiddle( frame - CLIPS[ clip ].first + 1, x, y );
			break;
		default:
			break;
	}
}

/// (G441) a picture's pixels on this screen: screen = at + scale x ( pixel of the 5120 x 1440 screen - middle )
struct Placing
{
	Bool same;				///< this screen has the pictures' own shape: all of it is all of theirs
	Real scale;
	Real middleX, middleY;
	Real atX, atY;
};

void placingOf( Int clip, Int frame, Placing &p )
{
	const Real width = (Real)TheDisplay->getWidth(), height = (Real)TheDisplay->getHeight();
	const Real across = width / DESIGN_WIDTH, down = height / DESIGN_HEIGHT;
	p.same = fabs( across / down - 1.0f ) < 0.002f;
	Real covers;
	badgeMiddle( clip, frame, p.middleX, p.middleY, covers );
	p.atX = p.middleX * across;
	p.atY = p.middleY * down;
	// the menu's one scale (800x600, the smaller of the two), as a part of what it is on the screen the pictures are for
	const Real menu = MIN( width / 800.0f, height / 600.0f ) / ( DESIGN_HEIGHT / 600.0f );
	const Real most = MAX( menu, MAX( across, down ) );		// a covering picture covers a screen of any shape
	p.scale = menu + ( most - menu ) * covers;
}

/** (G46) where the layer's box goes on this screen: every picture is the whole 5120 x 1440 screen at (0, 0), whatever
	* its own size, and that screen is this one, scaled as the menu is */
void layerScreenBox( const Layer &l, Real &left, Real &top, Real &right, Real &bottom )
{
	Placing p;
	placingOf( l.clip, l.frame, p );
	if( p.same )
	{
		const Real kx = (Real)TheDisplay->getWidth() / (Real)MAX( 1, l.sourceWidth );
		const Real ky = (Real)TheDisplay->getHeight() / (Real)MAX( 1, l.sourceHeight );
		left = (Real)l.x * kx;
		top = (Real)l.y * ky;
		right = (Real)( l.x + l.width ) * kx;
		bottom = (Real)( l.y + l.height ) * ky;
		return;
	}
	const Real ux = DESIGN_WIDTH / (Real)MAX( 1, l.sourceWidth ), uy = DESIGN_HEIGHT / (Real)MAX( 1, l.sourceHeight );
	left = p.atX + p.scale * ( (Real)l.x * ux - p.middleX );
	top = p.atY + p.scale * ( (Real)l.y * uy - p.middleY );
	right = p.atX + p.scale * ( (Real)( l.x + l.width ) * ux - p.middleX );
	bottom = p.atY + p.scale * ( (Real)( l.y + l.height ) * uy - p.middleY );
}

void layerDraw( const Layer &l, Real opacity )
{
	if( l.clip < 0 || l.texture == NULL || l.width <= 0 || l.height <= 0 || opacity <= 0.0f || TheDisplay == NULL )
		return;
	Real left, top, right, bottom;
	layerScreenBox( l, left, top, right, bottom );
	TheMMBadgeTextureDraw( l.texture, l.width, l.height, left, top, right, bottom, opacity );
}

/// (G78) a level's exit flown by its table: a point of the screen the pictures were made for moved there
struct Fly
{
	Real scale;
	Real middleX, middleY;
};
const Real FLY_REST_X = 1805.0f;	///< the badge's middle at rest ("exit fly-out table.txt", the Mirror Madness exits)
const Real FLY_REST_Y = 736.0f;
const Int FLY_FRAMES = 30;
const Real FLY_TABLE[ FLY_FRAMES ][ 3 ] =		///< frame 1-30: scale, middle x, middle y
{
	{ 1.0000f, 1805.0f, 736.0f }, { 1.0133f, 1805.0f, 717.4f }, { 1.0245f, 1805.0f, 701.7f }, { 1.0337f, 1805.0f, 688.9f },
	{ 1.0408f, 1805.0f, 678.9f }, { 1.0459f, 1805.0f, 671.7f }, { 1.0490f, 1805.0f, 667.4f }, { 1.0500f, 1805.0f, 666.0f },
	{ 1.0499f, 1808.1f, 667.8f }, { 1.0497f, 1819.1f, 674.2f }, { 1.0494f, 1839.5f, 685.9f }, { 1.0488f, 1870.0f, 703.5f },
	{ 1.0481f, 1911.2f, 727.2f }, { 1.0471f, 1963.6f, 757.4f }, { 1.0460f, 2027.6f, 794.3f }, { 1.0446f, 2103.7f, 838.1f },
	{ 1.0430f, 2192.0f, 889.1f }, { 1.0412f, 2292.9f, 947.2f }, { 1.0391f, 2406.8f, 1012.9f }, { 1.0368f, 2533.7f, 1086.0f },
	{ 1.0343f, 2674.0f, 1166.9f }, { 1.0315f, 2827.9f, 1255.6f }, { 1.0285f, 2995.6f, 1352.3f }, { 1.0252f, 3177.2f, 1457.0f },
	{ 1.0216f, 3373.0f, 1569.8f }, { 1.0178f, 3583.1f, 1690.9f }, { 1.0138f, 3807.7f, 1820.4f }, { 1.0095f, 4047.0f, 1958.3f },
	{ 1.0049f, 4301.0f, 2104.7f }, { 1.0000f, 4570.0f, 2259.8f },
};

/** (G78) the table at tau frames after its frame 1 (0 = frame 1, 29 = frame 30): a Catmull-Rom curve through its rows,
	* which are samples of one smooth move, so it moves on every picture and not in 30-a-second steps */
void flyAt( double tau, Fly &fly )
{
	if( tau < 0.0 ) tau = 0.0;
	if( tau > (double)( FLY_FRAMES - 1 ) ) tau = (double)( FLY_FRAMES - 1 );
	const Int i = (Int)floor( tau );
	const double u = tau - (double)i;
	Real out[ 3 ];
	for( Int c = 0; c < 3; ++c )
	{
		const Int r0 = MAX( i - 1, 0 ), r1 = i, r2 = MIN( i + 1, FLY_FRAMES - 1 ), r3 = MIN( i + 2, FLY_FRAMES - 1 );
		const double p0 = FLY_TABLE[ r0 ][ c ], p1 = FLY_TABLE[ r1 ][ c ], p2 = FLY_TABLE[ r2 ][ c ], p3 = FLY_TABLE[ r3 ][ c ];
		out[ c ] = (Real)( 0.5 * ( 2.0 * p1 + ( p2 - p0 ) * u + ( 2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3 ) * u * u
			+ ( 3.0 * p1 - p0 - 3.0 * p2 + p3 ) * u * u * u ) );
	}
	fly.scale = out[ 0 ];
	fly.middleX = out[ 1 ];
	fly.middleY = out[ 2 ];
}

/// (G441) where the table has the emblem's middle: it moves with the point the table names, which lies a little lower
void flyMiddleOf( const Fly &fly, Real &x, Real &y )
{
	x = fly.middleX + fly.scale * ( EMBLEM_X - FLY_REST_X );
	y = fly.middleY + fly.scale * ( EMBLEM_Y - FLY_REST_Y );
}

void flyMiddle( Int frame, Real &x, Real &y )
{
	Fly fly;
	flyAt( (double)( frame - 1 ), fly );
	flyMiddleOf( fly, x, y );
}

/// (G78) a point of the picture's own screen (5120 x 1440) on this screen, flown when fly is not NULL
void pictureToScreen( const Layer &l, const Fly *fly, Real x, Real y, Real &sx, Real &sy )
{
	Placing p;
	placingOf( l.clip, l.frame, p );
	if( !p.same )		// (G441)
	{
		Real scale = p.scale;
		if( fly != NULL )
		{
			Real flownX, flownY;
			flyMiddleOf( *fly, flownX, flownY );
			p.atX = flownX * (Real)TheDisplay->getWidth() / DESIGN_WIDTH;
			p.atY = flownY * (Real)TheDisplay->getHeight() / DESIGN_HEIGHT;
			scale *= fly->scale;
		}
		sx = p.atX + scale * ( x * DESIGN_WIDTH / (Real)MAX( 1, l.sourceWidth ) - p.middleX );
		sy = p.atY + scale * ( y * DESIGN_HEIGHT / (Real)MAX( 1, l.sourceHeight ) - p.middleY );
		return;
	}
	if( fly != NULL )
	{
		x = fly->middleX + fly->scale * ( x - FLY_REST_X );
		y = fly->middleY + fly->scale * ( y - FLY_REST_Y );
	}
	sx = x * (Real)TheDisplay->getWidth() / (Real)MAX( 1, l.sourceWidth );
	sy = y * (Real)TheDisplay->getHeight() / (Real)MAX( 1, l.sourceHeight );
}

/** (G78) the part of the layer's picture inside the box x0, y0 - x1, y1 of its own screen, drawn there (flown when fly is
	* not NULL); the whole picture without a box and without fly is layerDraw */
void layerDrawPart( const Layer &l, Real x0, Real y0, Real x1, Real y1, Real opacity, const Fly *fly )
{
	if( l.clip < 0 || l.texture == NULL || l.width <= 0 || l.height <= 0 || opacity <= 0.0f || TheDisplay == NULL
		|| TheMMBadgeTextureDrawPart == NULL )
		return;
	const Real bx0 = MAX( x0, (Real)l.x ), by0 = MAX( y0, (Real)l.y );
	const Real bx1 = MIN( x1, (Real)( l.x + l.width ) ), by1 = MIN( y1, (Real)( l.y + l.height ) );
	if( bx1 <= bx0 || by1 <= by0 )
		return;
	Real left, top, right, bottom;
	pictureToScreen( l, fly, bx0, by0, left, top );
	pictureToScreen( l, fly, bx1, by1, right, bottom );
	TheMMBadgeTextureDrawPart( l.texture, bx0 - (Real)l.x, by0 - (Real)l.y, bx1 - (Real)l.x, by1 - (Real)l.y, left, top, right,
		bottom, opacity );
}

const Real PART_FAR = 100000.0f;

/// (G78) the whole picture, flown when fly is not NULL
void layerDrawFlown( const Layer &l, Real opacity, const Fly *fly )
{
	if( fly == NULL )
		layerDraw( l, opacity );
	else
		layerDrawPart( l, -PART_FAR, -PART_FAR, PART_FAR, PART_FAR, opacity, fly );
}

/** (G46) drawn the way the menu draws a window's picture where it moves or grows it: the window's own place on the
	* screen (from: left, top, right, bottom) taken to that place (to), the picture going with it */
void layerDrawMapped( const Layer &l, const Real from[ 4 ], const Real to[ 4 ] )
{
	if( l.clip < 0 || l.texture == NULL || l.width <= 0 || l.height <= 0 || TheDisplay == NULL || from[ 2 ] <= from[ 0 ]
		|| from[ 3 ] <= from[ 1 ] )
		return;
	Real left, top, right, bottom;
	layerScreenBox( l, left, top, right, bottom );
	const Real sx = ( to[ 2 ] - to[ 0 ] ) / ( from[ 2 ] - from[ 0 ] ), sy = ( to[ 3 ] - to[ 1 ] ) / ( from[ 3 ] - from[ 1 ] );
	TheMMBadgeTextureDraw( l.texture, l.width, l.height, to[ 0 ] + ( left - from[ 0 ] ) * sx, to[ 1 ] + ( top - from[ 1 ] ) * sy,
		to[ 0 ] + ( right - from[ 0 ] ) * sx, to[ 1 ] + ( bottom - from[ 1 ] ) * sy, 1.0f );
}

//-------------------------------------------------------------------------------------------------
// The state
//-------------------------------------------------------------------------------------------------
enum Phase { PHASE_IDLE, PHASE_MOVE, PHASE_LEVELS };
enum Step { STEP_NONE, STEP_OPEN, STEP_HOLD, STEP_WAIT_CLOSE, STEP_CLOSE };

Bool on = FALSE;					///< the pictures are there and the threads run
Bool tried = FALSE;
GameWindow *growMarker = NULL;		///< the menu's big Challenge emblem
GameWindow *trainingSmall = NULL;	///< Solo Play's Challenge icon
GameWindow *trainingMedium = NULL;	///< ...grown under the mouse
GameWindow *soloPanel = NULL;
GameWindow *difficultyPanel = NULL;
GameWindow *mirrorButton = NULL;
GameWindow *mirrorPanel = NULL;

Int phase = PHASE_IDLE;
// the move
Int move = 0;
Int moveLevel = 1;
double moveStart = 0.0;			///< when its frame 1 came up (its sound heard to start)
double moveAsked = 0.0;
Bool moveAnchored = FALSE;
Int moveShown = 0;					///< the frame last drawn
Int moveLate = 0, moveWorst = 0, movePaints = 0;
Int swapReady = 0;
Bool swapGiven = FALSE;
// the explosion
Int boomClip = -1;
double boomStart = 0.0;
double boomFadeFrom = -1.0;
Int nextBoomClip = -1;
// the levels
Int levelShown = 1;
Int levelWanted = 1;
Int step = STEP_NONE;
Int stepQuarter = 0;
double stepStart = 0.0;
Int stepWaitCycle = 0;
Int stepShown = 0;					///< the opening's or closing's frame index last drawn (1-23)
Int levelsLoopShown = 0;			///< (G46b) the arrows' loop frame on the screen, 1-45 (for the shell test)
double loopOrigin = 0.0;			///< the arrows' clock without the sound
Bool loopOnSound = FALSE;			///< the arrows' clock is the loop sound's own place
long long loopStartSample = 0;
Queued *loopQueued = NULL;
Bool move3Asked = FALSE;
Bool move3Queued = FALSE;
Int move3Level = 1;
Int move3WaitCycle = 0;
// (G46) a level clicked: its exit, on the arrows' next loop frame 1 with the shield at that level
Bool exitAsked = FALSE;
Bool exitQueued = FALSE;
Int exitLevel = 1;
Int exitWaitCycle = 0;
// (G46) the menu
Bool menuUp = FALSE;				///< between menuInit and menuLeft: its windows are there to be looked at
Bool gone = FALSE;					///< an exit has flown the badge off: none of the menu's Challenge pictures until it is up again
Bool leaving = FALSE;				///< the menu went while an exit flies: all of it given back when it is off the screen
// leaving the menu
double leaveFrom = -1.0;
// the cache made ahead
double warmStartedAt = 0.0;
Bool warmReported = FALSE;
// (G78) the independent quarters: Q3 and Q4 each on its own clock (their arrows' loops too), Q1 and Q2's arrows on
// the loop sound's clock (or the wall clock once it has let go)
Bool iq = FALSE;					///< the independent quarters' pictures are there: the levels are made of them
enum QuarterState { Q_CLOSED, Q_OPENING, Q_OPEN, Q_REWIND, Q_CLOSING, Q_HELD };
struct Quarter
{
	Int state;
	double x0;			///< OPENING / CLOSING: its place in the opening (0-22, frames) at t0; REWIND: its arrow's in its loop (0-45)
	double t0;
	double to;			///< REWIND: where the arrow goes, 0 or 45 (both loop frame 1)
	double speed;		///< 1, or FAST: its rewind, and everything while it hurries before move 3
	double loopT0;		///< OPEN: when its arrow was on loop frame 1
	Bool thenHold;		///< REWIND: held at loop frame 1 after it (before move 3) instead of closing
};
Quarter quarter[ 5 ];				///< [3] and [4]
const double LAST_X = (double)( OPENING_FRAMES - 1 );	///< the opening's last frame: the arrow at its longest, loop frame 1
const double FAST = 4.0;
const Real QUIETER = 0.7f;			///< both quarters' sounds at once: each a little quieter
Bool q12Rewind = FALSE;				///< Q1 and Q2's arrows hurried to loop frame 1 (before move 3)
double q12X0 = 0.0, q12To = 0.0, q12T0 = 0.0;
Bool hurrying = FALSE;				///< move 3 asked: the quarters and the arrows hurried to their ends first
Bool hurryWant[ 5 ];				///< what each quarter hurries to: open or closed
double mainFadeFrom = -1.0;			///< the arrows' loop sound fading out (move 3 asked)
Bool moveSoundFresh = FALSE;		///< move 3's sound started from nothing: its pictures wait on it as the other moves' do
double hurryFrom = 0.0;				///< when Back was pressed
Bool partsShown = FALSE;			///< the shield drawn in three parts on the last picture (the shell test)
struct QuarterSound { Int quarter; Int sound; double fromFrames; };
QuarterSound soundAsked[ 2 ];
Int soundsAsked = 0;

// the shell test's picture
char testName[ 96 ];
Int testWhat = 0, testValue = 0;
Bool testPending = FALSE, testTaken = FALSE;
double testAsked = 0.0;
Bool boomDrawnNow = FALSE;			///< (G47) the explosion was drawn this picture, under the windows
// (G46) the shell test's series: a picture on each of its frames of a move, one more a second after the last
char seriesName[ 64 ];
Int seriesMove = 0;
Int seriesFrame[ 8 ];
Int seriesCount = 0, seriesNext = 0;
Bool seriesQuit = FALSE;
double seriesAfterAt = -1.0, seriesLastAt = 0.0;

double clockNow( void )
{
	static const std::chrono::steady_clock::time_point origin = std::chrono::steady_clock::now();
	return std::chrono::duration< double >( std::chrono::steady_clock::now() - origin ).count();
}

Bool windowShowing( GameWindow *window )
{
	for( GameWindow *w = window; w != NULL; w = w->winGetParent() )
		if( w->winIsHidden() )
			return FALSE;
	return window != NULL;
}

Int moveFrameNow( double now )
{
	if( !moveAnchored )
	{
		// the picture waits on the sound: frame 1 until it is heard to start (a quarter second at most)
		const long long played = ( move != 3 || moveSoundFresh ) && audio != NULL ? channelPosition( audio->channel[ CHANNEL_MAIN ] ) : -1;
		if( played > 0 )
		{
			moveStart = now - (double)played / (double)SAMPLE_RATE;
			moveAnchored = TRUE;
			DEBUG_LOG(( "MM BADGE: move %d: its sound started %.0f ms after the click\n", move, ( moveStart - moveAsked ) * 1000.0 ));
		}
		else if( now - moveAsked > 0.25 || played < 0 )
		{
			moveStart = now;
			moveAnchored = TRUE;
			DEBUG_LOG(( "MM BADGE: move %d: no sound heard to start; the pictures run on the clock\n", move ));
		}
		else
			return 1;
	}
	return 1 + (Int)floor( ( now - moveStart ) * FPS );
}

/// the arrows' clock: loop frames since loop frame 1 of its first round (negative before it starts)
double loopFramesNow( double now )
{
	if( loopOnSound && audio != NULL )
	{
		const long long played = channelPosition( audio->channel[ CHANNEL_MAIN ] );
		if( played >= 0 )
			return (double)( played - loopStartSample ) / (double)SAMPLES_PER_FRAME;
	}
	return ( now - loopOrigin ) * FPS;
}

void boomFade( double now )
{
	if( boomClip >= 0 && boomFadeFrom < 0.0 )
		boomFadeFrom = now;
	nextBoomClip = -1;
}

//-------------------------------------------------------------------------------------------------
// (G78) The independent quarters
//-------------------------------------------------------------------------------------------------
void quartersReset( void )
{
	for( Int n = 0; n < 5; ++n )
	{
		quarter[ n ].state = Q_CLOSED;
		quarter[ n ].x0 = quarter[ n ].t0 = quarter[ n ].to = quarter[ n ].loopT0 = 0.0;
		quarter[ n ].speed = 1.0;
		quarter[ n ].thenHold = FALSE;
		hurryWant[ n ] = FALSE;
	}
	q12Rewind = FALSE;
	hurrying = FALSE;
	mainFadeFrom = -1.0;
	soundsAsked = 0;
	partsShown = FALSE;
}

/// its place in the opening (OPENING, CLOSING: 0-22 frames, outside while it ends), its arrow's in its loop (REWIND)
double quarterPos( const Quarter &q, double now )
{
	const double d = ( now - q.t0 ) * FPS * q.speed;
	switch( q.state )
	{
		case Q_OPENING: return q.x0 + d;
		case Q_CLOSING: return q.x0 - d;
		case Q_REWIND: return q.to >= q.x0 ? MIN( q.to, q.x0 + d ) : MAX( q.to, q.x0 - d );
		case Q_OPEN: case Q_HELD: return LAST_X;
		default: return 0.0;
	}
}

/// a place in a 45-frame loop, 0 up to 45
double loopPlace( double frames )
{
	double k = fmod( frames, (double)LOOP_FRAMES );
	if( k < 0.0 ) k += (double)LOOP_FRAMES;
	return k;
}

/// the loop frame index (0-44) of a place in the loop
Int loopIndex( double k )
{
	Int i = (Int)floor( k ) % LOOP_FRAMES;
	return i < 0 ? i + LOOP_FRAMES : i;
}

/// the opening's picture index (0-22) at a place in it
Int openingIndex( double x )
{
	const Int j = (Int)floor( x );
	return j < 0 ? 0 : j > OPENING_FRAMES - 1 ? OPENING_FRAMES - 1 : j;
}

/// Q1 and Q2's arrows: their place in the loop
double q12Place( double now )
{
	if( q12Rewind )
	{
		const double d = ( now - q12T0 ) * FPS * FAST;
		return q12To >= q12X0 ? MIN( q12To, q12X0 + d ) : MAX( q12To, q12X0 - d );
	}
	return loopPlace( loopFramesNow( now ) );
}

/// a quarter's sound, played at the end of this update (so two at once can both be quieter)
void quarterSoundAsk( Int n, Bool opens, double fromFrames )
{
	if( hurrying )
		return;		// hurried before move 3: silent
	for( Int i = 0; i < soundsAsked; ++i )
		if( soundAsked[ i ].quarter == n )
		{
			soundAsked[ i ].sound = opens ? SOUND_OPENS : SOUND_CLOSES;
			soundAsked[ i ].fromFrames = fromFrames;
			return;
		}
	if( soundsAsked >= 2 )
		return;
	soundAsked[ soundsAsked ].quarter = n;
	soundAsked[ soundsAsked ].sound = opens ? SOUND_OPENS : SOUND_CLOSES;
	soundAsked[ soundsAsked ].fromFrames = fromFrames < 0.0 ? 0.0 : fromFrames;
	++soundsAsked;
}

void quarterSoundsPlay( void )
{
	if( audio == NULL )
	{
		soundsAsked = 0;
		return;
	}
	for( Int i = 0; i < soundsAsked; ++i )
	{
		const QuarterSound &asked = soundAsked[ i ];
		Channel &mine = audio->channel[ asked.quarter == 3 ? CHANNEL_Q3 : CHANNEL_Q4 ];
		Channel &other = audio->channel[ asked.quarter == 3 ? CHANNEL_Q4 : CHANNEL_Q3 ];
		// both quarters at once: both sounds, each a little quieter
		const Bool both = soundsAsked == 2 || channelPlaying( other );
		channelStop( mine );
		channelQueue( mine, asked.sound, FALSE, both ? QUIETER : 1.0f,
			(long long)floor( asked.fromFrames * (double)SAMPLES_PER_FRAME + 0.5 ) );
	}
	soundsAsked = 0;
}

/** one quarter toward open (want) or closed; a state that ends between two pictures hands over at the moment it ended,
	* so nothing jumps */
void quarterUpdate( Int n, Bool want, double now )
{
	Quarter &q = quarter[ n ];
	for( Int guard = 0; guard < 6; ++guard )
	{
		switch( q.state )
		{
			case Q_CLOSED:
				if( !want )
					return;
				q.state = Q_OPENING;
				q.x0 = 0.0;
				q.t0 = now;
				q.speed = hurrying ? FAST : 1.0;
				quarterSoundAsk( n, TRUE, 0.0 );
				DEBUG_LOG(( "MM BADGE: Q%d opens\n", n ));
				return;
			case Q_OPENING:
			{
				const double x = quarterPos( q, now );
				if( !want )
				{
					// turned round on the spot: the same frames back, the closing's sound from the matching place
					q.state = Q_CLOSING;
					q.x0 = MIN( x, LAST_X );
					q.t0 = now;
					quarterSoundAsk( n, FALSE, LAST_X - q.x0 );
					DEBUG_LOG(( "MM BADGE: Q%d turns round at its opening's frame %d: it closes\n", n, openingIndex( q.x0 ) + 1 ));
					return;
				}
				if( x < LAST_X )
					return;
				// its last frame is the arrow at its longest, loop frame 1: the loop goes on from the moment it got there
				const double at = q.t0 + ( LAST_X - q.x0 ) / ( FPS * q.speed );
				if( hurrying )
				{
					q.state = Q_HELD;
					return;
				}
				q.state = Q_OPEN;
				q.loopT0 = at;
				DEBUG_LOG(( "MM BADGE: Q%d open\n", n ));
				return;
			}
			case Q_OPEN:
			{
				if( want )
					return;
				// closing: first its arrow to loop frame 1 the shortest way, at 4x, silent
				const double k = loopPlace( ( now - q.loopT0 ) * FPS );
				q.state = Q_REWIND;
				q.x0 = k;
				q.to = k < 0.5 * (double)LOOP_FRAMES ? 0.0 : (double)LOOP_FRAMES;
				q.t0 = now;
				q.speed = FAST;
				q.thenHold = FALSE;
				DEBUG_LOG(( "MM BADGE: Q%d closes: its arrow from loop frame %d to 1 first\n", n, loopIndex( k ) + 1 ));
				continue;
			}
			case Q_REWIND:
			{
				const double k = quarterPos( q, now );
				if( want && !q.thenHold )
				{
					// the mouse back during the rewind: nothing closes, the arrow loops on from where
					// it is, at normal speed, no jump
					q.state = Q_OPEN;
					q.loopT0 = now - k / FPS;
					DEBUG_LOG(( "MM BADGE: Q%d stays open: its arrow loops on from loop frame %d\n", n, loopIndex( k ) + 1 ));
					return;
				}
				if( k != q.to )
					return;
				const double at = q.t0 + fabs( q.to - q.x0 ) / ( FPS * q.speed );
				if( q.thenHold )
				{
					q.state = Q_HELD;
					return;
				}
				// then the opening backwards at normal speed with the closing's sound (never faster)
				q.state = Q_CLOSING;
				q.x0 = LAST_X;
				q.t0 = at;
				q.speed = hurrying ? FAST : 1.0;
				quarterSoundAsk( n, FALSE, ( now - at ) * FPS );
				continue;
			}
			case Q_CLOSING:
			{
				const double x = quarterPos( q, now );
				if( want )
				{
					q.state = Q_OPENING;
					q.x0 = MAX( x, 0.0 );
					q.t0 = now;
					quarterSoundAsk( n, TRUE, q.x0 );
					DEBUG_LOG(( "MM BADGE: Q%d turns round at its opening's frame %d: it opens\n", n, openingIndex( q.x0 ) + 1 ));
					return;
				}
				if( x >= 0.0 )
					return;
				q.state = Q_CLOSED;
				DEBUG_LOG(( "MM BADGE: Q%d closed\n", n ));
				return;
			}
			default:
				return;
		}
	}
}

/// both quarters toward the level the mouse was last on, their sounds
void quartersUpdate( double now )
{
	quarterUpdate( 3, levelWanted >= 2, now );
	quarterUpdate( 4, levelWanted >= 3, now );
	quarterSoundsPlay();
}

/// nothing moving: every quarter closed or open (its arrow looping)
Bool quartersStanding( void )
{
	for( Int n = 3; n <= 4; ++n )
		if( quarter[ n ].state != Q_CLOSED && quarter[ n ].state != Q_OPEN )
			return FALSE;
	return TRUE;
}

/// the level the open quarters make
Int quartersLevel( void )
{
	const Bool open3 = quarter[ 3 ].state == Q_OPEN || quarter[ 3 ].state == Q_HELD;
	const Bool open4 = quarter[ 4 ].state == Q_OPEN || quarter[ 4 ].state == Q_HELD;
	return 1 + ( open3 ? 1 : 0 ) + ( open4 && open3 ? 1 : 0 );
}

/// Back: every moving quarter hurried to its end, and every arrow to loop frame 1, at 4x; the loop sound fades
void hurryStart( double now )
{
	hurrying = TRUE;
	hurryFrom = now;
	for( Int n = 3; n <= 4; ++n )
	{
		Quarter &q = quarter[ n ];
		switch( q.state )
		{
			case Q_OPENING:
			case Q_CLOSING:
				q.x0 = quarterPos( q, now );
				q.t0 = now;
				q.speed = FAST;
				break;
			case Q_OPEN:
			{
				const double k = loopPlace( ( now - q.loopT0 ) * FPS );
				q.state = Q_REWIND;
				q.x0 = k;
				q.to = k < 0.5 * (double)LOOP_FRAMES ? 0.0 : (double)LOOP_FRAMES;
				q.t0 = now;
				q.speed = FAST;
				q.thenHold = TRUE;
				break;
			}
			default:
				break;
		}
		hurryWant[ n ] = q.state == Q_OPENING || ( q.state == Q_REWIND && q.thenHold ) || q.state == Q_HELD;
	}
	const double k = q12Place( now );
	q12Rewind = TRUE;
	q12X0 = k;
	q12To = k < 0.5 * (double)LOOP_FRAMES ? 0.0 : (double)LOOP_FRAMES;
	q12T0 = now;
	mainFadeFrom = now;
	soundsAsked = 0;
	DEBUG_LOG(( "MM BADGE: Back: the quarters to their ends and the arrows to loop frame 1 first (Q3 %d, Q4 %d)\n",
		quarter[ 3 ].state, quarter[ 4 ].state ));
}

/// the hurry before move 3 done: every quarter closed or held, Q1 and Q2's arrows on loop frame 1
Bool hurryDone( double now )
{
	for( Int n = 3; n <= 4; ++n )
		if( quarter[ n ].state != Q_CLOSED && quarter[ n ].state != Q_HELD )
			return FALSE;
	return q12Place( now ) == q12To;
}

void beginMove( Int which, Int level, double now )
{
	phase = PHASE_MOVE;
	move = which;
	moveLevel = level;
	moveAsked = now;
	moveAnchored = FALSE;
	moveShown = 0;
	moveLate = moveWorst = movePaints = 0;
	swapReady = 0;
	swapGiven = FALSE;
	step = STEP_NONE;
	stepShown = 0;
	if( boomClip >= 0 )
		boomFade( now );
	nextBoomClip = moveBoomClip( which );
	moveSoundFresh = FALSE;
	layerForget( layer[ LAYER_MOVE ] );
}

void enterLevels( double now )
{
	phase = PHASE_LEVELS;
	levelShown = 1;
	step = STEP_NONE;
	stepShown = 0;
	loopOrigin = moveStart + (double)CLIPS[ CLIP_MOVE2 ].last / FPS;
	move3Asked = FALSE;
	move3Queued = FALSE;
	quartersReset();
	DEBUG_LOG(( "MM BADGE: the levels are up (the arrows' clock %s), the mouse on level %d\n",
		loopOnSound ? "on the loop sound" : "on the wall clock", levelWanted ));
}

void logMoveDone( void )
{
	DEBUG_LOG(( "MM BADGE: move %d (level %d) done: %d pictures of the screen, %d of them with the frame due not in yet "
		"(the worst %d frames behind); pictures made from the PNGs so far %d, read %d, failed %d\n",
		move, moveLevel, movePaints, moveLate, moveWorst, (Int)s->built, (Int)s->fromCache, (Int)s->failed ));
}

void settle( void );

void update( double now )
{
	if( !on )
		return;
	if( audio != NULL )
		for( Int c = 0; c < CHANNELS; ++c )
			if( audio->channel[ c ].out != NULL )
				channelTidy( audio->channel[ c ] );

	if( phase == PHASE_MOVE )
	{
		const Int frame = moveFrameNow( now );
		const ClipInfo &badge = CLIPS[ moveBadgeClip( move, moveLevel ) ];
		if( !swapGiven && ( ( move == 2 && frame >= 34 ) || ( move == 3 && frame >= 50 ) ) )
		{
			swapReady = move;
			swapGiven = TRUE;
			DEBUG_LOG(( "MM BADGE: move %d frame %d covers the screen: the panels change under it\n", move, frame ));
		}
		if( nextBoomClip >= 0 && frame >= CLIPS[ nextBoomClip ].first && moveAnchored )
		{
			boomClip = nextBoomClip;
			boomStart = moveStart;
			boomFadeFrom = -1.0;
			nextBoomClip = -1;
		}
		if( frame > badge.last - badge.first + 1 )
		{
			logMoveDone();
			if( move == MMB_MOVE_CHALLENGE_TO_MIRROR )
				enterLevels( now );
			else if( moveIsExit( move ) )
			{
				// (G46) off the screen: nothing of the badge until the menu is up again
				phase = PHASE_IDLE;
				gone = TRUE;
				layerForget( layer[ LAYER_MOVE ] );
				if( iq )
					DEBUG_LOG(( "MM BADGE: the level's fly-out is off the screen\n" ));
				if( leaving )
					settle();
			}
			else
				phase = PHASE_IDLE;
		}
	}

	if( phase == PHASE_MOVE && iq && move == MMB_MOVE_EXIT_LEVEL )
		quartersUpdate( now );		// (G78) the stack flies off as it moves: the quarters go on toward the level clicked

	if( phase == PHASE_LEVELS && iq )
	{
		// (G78) the independent quarters
		if( move3Asked )
		{
			if( !hurrying )
				hurryStart( now );
			quarterUpdate( 3, hurryWant[ 3 ], now );
			quarterUpdate( 4, hurryWant[ 4 ], now );
			soundsAsked = 0;
			if( mainFadeFrom >= 0.0 && audio != NULL )
				channelLoudness( audio->channel[ CHANNEL_MAIN ], 1.0f - (Real)( ( now - mainFadeFrom ) / 0.12 ) );
			if( hurryDone( now ) )
			{
				// move 3 from the level it is at, every arrow on loop frame 1; its sound from nothing (the loop has faded)
				const Int level = quartersLevel();
				beginMove( MMB_MOVE_MIRROR_TO_CHALLENGE, level, now );
				move3Asked = FALSE;
				move3Queued = FALSE;
				loopOnSound = FALSE;
				loopQueued = NULL;
				Bool sounding = FALSE;
				if( audio != NULL )
				{
					Channel &main = audio->channel[ CHANNEL_MAIN ];
					channelStop( main );
					channelLoudness( main, 1.0f );
					channelStop( audio->channel[ CHANNEL_Q3 ] );
					channelStop( audio->channel[ CHANNEL_Q4 ] );
					sounding = channelQueue( main, moveSound( MMB_MOVE_MIRROR_TO_CHALLENGE, level ), FALSE ) != NULL;
				}
				mainFadeFrom = -1.0;
				moveSoundFresh = sounding;
				if( !sounding )
				{
					moveStart = now;
					moveAnchored = TRUE;
				}
				DEBUG_LOG(( "MM BADGE: move 3 from level %d started (%.0f ms after Back)\n", level, ( now - hurryFrom ) * 1000.0 ));
			}
		}
		else
			quartersUpdate( now );
	}
	else if( phase == PHASE_LEVELS )
	{
		const double frames = loopFramesNow( now );
		const Int whole = (Int)floor( frames );
		const Int cycle = (Int)floor( frames / (double)LOOP_FRAMES );
		const Int inCycle = whole - cycle * LOOP_FRAMES;
		switch( step )
		{
			case STEP_NONE:
				if( exitAsked && levelShown == exitLevel )
				{
					// (G46) the level clicked is up: its exit starts as the arrows' loop next comes round to loop frame 1,
					// the loop let go at the end of this round
					if( !exitQueued )
					{
						exitQueued = TRUE;
						exitWaitCycle = cycle + 1;
						if( loopOnSound && loopQueued != NULL && channelHolds( audio->channel[ CHANNEL_MAIN ], loopQueued ) )
							waveOutBreakLoop( audio->channel[ CHANNEL_MAIN ].out );
						DEBUG_LOG(( "MM BADGE: level %d clicked: its exit at the arrows' next loop frame 1\n", exitLevel ));
					}
					Bool started = FALSE;
					double startedAt = now;
					if( loopOnSound && loopQueued != NULL )
					{
						if( !channelHolds( audio->channel[ CHANNEL_MAIN ], loopQueued ) || ( loopQueued->header.dwFlags & WHDR_DONE ) )
						{
							const long long played = channelPosition( audio->channel[ CHANNEL_MAIN ] );
							const long long round = (long long)LOOP_FRAMES * SAMPLES_PER_FRAME;
							const long long into = played >= loopStartSample ? ( played - loopStartSample ) % round : 0;
							startedAt = now - (double)into / (double)SAMPLE_RATE;
							started = TRUE;
						}
					}
					else if( cycle >= exitWaitCycle )
					{
						startedAt = now - (double)inCycle / FPS;
						started = TRUE;
					}
					if( started )
					{
						beginMove( MMB_MOVE_EXIT_LEVEL, exitLevel, now );
						moveStart = startedAt;
						moveAnchored = TRUE;
						loopOnSound = FALSE;
						loopQueued = NULL;
						exitAsked = FALSE;
						swapReady = MMB_MOVE_EXIT_LEVEL;		// the menu starts the level now (MainMenuUpdate)
						swapGiven = TRUE;
						DEBUG_LOG(( "MM BADGE: the level %d exit started\n", exitLevel ));
					}
					break;
				}
				if( move3Asked )
				{
					if( !move3Queued )
					{
						// move 3 starts as the arrows' loop next comes round to loop frame 1: its sound queued after the
						// loop, and the loop let go at the end of this round, so the two join on the sample
						move3Queued = TRUE;
						move3Level = levelShown;
						move3WaitCycle = cycle + 1;
						if( loopOnSound && loopQueued != NULL && channelHolds( audio->channel[ CHANNEL_MAIN ], loopQueued ) )
						{
							channelQueue( audio->channel[ CHANNEL_MAIN ], moveSound( 3, move3Level ), FALSE );
							waveOutBreakLoop( audio->channel[ CHANNEL_MAIN ].out );
						}
						DEBUG_LOG(( "MM BADGE: Back: move 3 from level %d at the arrows' next loop frame 1\n", move3Level ));
					}
					Bool started = FALSE;
					double startedAt = now;
					if( loopOnSound && loopQueued != NULL )
					{
						if( !channelHolds( audio->channel[ CHANNEL_MAIN ], loopQueued ) || ( loopQueued->header.dwFlags & WHDR_DONE ) )
						{
							// the loop has let go: move 3 began where its last round ended
							const long long played = channelPosition( audio->channel[ CHANNEL_MAIN ] );
							const long long round = (long long)LOOP_FRAMES * SAMPLES_PER_FRAME;
							const long long into = played >= loopStartSample ? ( played - loopStartSample ) % round : 0;
							startedAt = now - (double)into / (double)SAMPLE_RATE;
							started = TRUE;
						}
					}
					else if( cycle >= move3WaitCycle )
					{
						startedAt = now - (double)inCycle / FPS;
						started = TRUE;
					}
					if( started )
					{
						beginMove( 3, move3Level, now );
						moveStart = startedAt;
						moveAnchored = TRUE;
						loopOnSound = FALSE;
						loopQueued = NULL;
						move3Asked = FALSE;
						DEBUG_LOG(( "MM BADGE: move 3 from level %d started\n", move3Level ));
					}
					break;
				}
				if( levelWanted > levelShown )
				{
					step = STEP_OPEN;
					stepQuarter = levelShown + 2;
					stepStart = now;
					stepShown = 0;
					soundPlay( CHANNEL_OPEN, SOUND_OPENS );
					DEBUG_LOG(( "MM BADGE: Q%d opens (level %d to %d)\n", stepQuarter, levelShown, levelShown + 1 ));
				}
				else if( levelWanted < levelShown )
				{
					step = STEP_WAIT_CLOSE;
					stepQuarter = levelShown + 1;
					stepWaitCycle = inCycle == 0 ? cycle : cycle + 1;
				}
				break;
			case STEP_OPEN:
				if( (Int)floor( ( now - stepStart ) * FPS ) >= OPENING_FRAMES - 1 )
				{
					// its last frame is the new arrow at its longest, loop frame 1: held until the clock is there
					step = STEP_HOLD;
					stepWaitCycle = inCycle == 0 ? cycle : cycle + 1;
				}
				break;
			case STEP_HOLD:
				if( cycle >= stepWaitCycle )
				{
					++levelShown;
					step = STEP_NONE;
					DEBUG_LOG(( "MM BADGE: level %d up\n", levelShown ));
				}
				break;
			case STEP_WAIT_CLOSE:
				if( cycle >= stepWaitCycle )
				{
					step = STEP_CLOSE;
					stepStart = now - (double)inCycle / FPS;
					stepShown = 0;
					soundPlay( CHANNEL_CLOSE, SOUND_CLOSES );
					DEBUG_LOG(( "MM BADGE: Q%d closes (level %d to %d)\n", stepQuarter, levelShown, levelShown - 1 ));
				}
				break;
			case STEP_CLOSE:
				if( (Int)floor( ( now - stepStart ) * FPS ) >= OPENING_FRAMES )
				{
					--levelShown;
					step = STEP_NONE;
					DEBUG_LOG(( "MM BADGE: level %d up\n", levelShown ));
				}
				break;
		}
	}

	if( boomClip >= 0 )
	{
		const Int frame = 1 + (Int)floor( ( now - boomStart ) * FPS );
		const Bool faded = boomFadeFrom >= 0.0 && ( now - boomFadeFrom ) * FPS >= (double)FADE_FRAMES;
		if( frame > CLIPS[ boomClip ].last || faded )
		{
			boomClip = -1;
			boomFadeFrom = -1.0;
			layerForget( layer[ LAYER_BOOM ] );
		}
	}
}

/// everything back to nothing on the screen; the pictures and textures given back
void settle( void )
{
	phase = PHASE_IDLE;
	step = STEP_NONE;
	boomClip = -1;
	nextBoomClip = -1;
	boomFadeFrom = -1.0;
	move3Asked = FALSE;
	move3Queued = FALSE;
	loopOnSound = FALSE;
	loopQueued = NULL;
	leaveFrom = -1.0;
	swapReady = 0;
	levelWanted = 1;
	levelShown = 1;
	exitAsked = FALSE;
	exitQueued = FALSE;
	leaving = FALSE;
	quartersReset();		// (G78)
	moveSoundFresh = FALSE;
	if( audio != NULL )
		channelLoudness( audio->channel[ CHANNEL_MAIN ], 1.0f );
	// (G46) the moving layers; the menu's Challenge pictures stay for as long as its windows are drawn (forgetWindow)
	for( Int i = 0; i < LAYER_STILL; ++i )
		layerFree( layer[ i ] );
	if( s != NULL )
	{
		std::lock_guard< std::mutex > lock( s->mutex );
		storeClear();
	}
}

/// the warm list: every picture, in the order a player meets them
void makeWarmList( void )
{
	static const Int ORDER[] = { CLIP_MOVE1, CLIP_MOVE1_BOOM, CLIP_MOVE4, CLIP_EXIT_CHALLENGE, CLIP_MOVE2, CLIP_MOVE2_BOOM,
		CLIP_SHIELDS, CLIP_LOOP_Q1, CLIP_LOOP_Q2, CLIP_LOOP_Q3, CLIP_LOOP_Q4, CLIP_Q3_OPENING, CLIP_Q4_OPENING, CLIP_EXIT_L1,
		CLIP_EXIT_L2, CLIP_EXIT_L3, CLIP_MOVE3_L1, CLIP_MOVE3_L2, CLIP_MOVE3_L3, CLIP_MOVE3_BOOM };
	// (G78) with the independent quarters, their pictures in place of the old levels' and the rendered level exits
	static const Int ORDER_IQ[] = { CLIP_MOVE1, CLIP_MOVE1_BOOM, CLIP_MOVE4, CLIP_EXIT_CHALLENGE, CLIP_MOVE2, CLIP_MOVE2_BOOM,
		CLIP_IQ_SHIELD_L1, CLIP_IQ_ARROWS_Q12, CLIP_IQ_SHIELD_Q3, CLIP_IQ_ARROW_Q3_OPEN, CLIP_IQ_ARROW_Q3_LOOP, CLIP_IQ_SHIELD_Q4,
		CLIP_IQ_ARROW_Q4_OPEN, CLIP_IQ_ARROW_Q4_LOOP, CLIP_MOVE3_L1, CLIP_MOVE3_L2, CLIP_MOVE3_L3, CLIP_MOVE3_BOOM };
	const Int *order = iq ? ORDER_IQ : ORDER;
	const size_t orderCount = iq ? sizeof( ORDER_IQ ) / sizeof( ORDER_IQ[ 0 ] ) : sizeof( ORDER ) / sizeof( ORDER[ 0 ] );
	s->warm.clear();
	for( size_t o = 0; o < orderCount; ++o )
	{
		const Int clip = order[ o ];
		if( clip == CLIP_SHIELDS )
		{
			for( Int level = 1; level <= 3; ++level )
			{
				WarmJob job = { clip, SHIELD_FRAME[ level ] };
				s->warm.push_back( job );
			}
			continue;
		}
		for( Int frame = CLIPS[ clip ].first; frame <= CLIPS[ clip ].last; ++frame )
		{
			WarmJob job = { clip, frame };
			s->warm.push_back( job );
		}
	}
}

/** (G46) each moving layer's texture as big as the biggest picture it shows - what the EEVEE renders held when this was
	* written, or a bigger box the cache has met since - made while nothing moves on it, so no move waits on one */
void layersSized( void )
{
	struct Group
	{
		Int layer;
		Int width, height;
		Int clips[ 12 ];		///< ended by -1
	};
	static const Group GROUPS[] =
	{
		{ LAYER_MOVE, 5120, 1440, { CLIP_MOVE1, CLIP_MOVE2, CLIP_MOVE3_L1, CLIP_MOVE3_L2, CLIP_MOVE3_L3, CLIP_MOVE4, CLIP_EXIT_CHALLENGE,
			CLIP_EXIT_L1, CLIP_EXIT_L2, CLIP_EXIT_L3, -1 } },
		{ LAYER_BOOM, 1840, 1440, { CLIP_MOVE1_BOOM, CLIP_MOVE2_BOOM, CLIP_MOVE3_BOOM, -1 } },
		{ LAYER_BASE, 2340, 1440, { CLIP_SHIELDS, CLIP_Q3_OPENING, CLIP_Q4_OPENING, CLIP_IQ_SHIELD_L1, CLIP_IQ_SHIELD_Q3,
			CLIP_IQ_SHIELD_Q4, -1 } },
		{ LAYER_Q1, 600, 500, { CLIP_LOOP_Q1, CLIP_IQ_ARROWS_Q12, -1 } },
		{ LAYER_Q2, 700, 640, { CLIP_LOOP_Q2, -1 } },
		{ LAYER_Q3, 600, 600, { CLIP_LOOP_Q3, CLIP_IQ_ARROW_Q3_OPEN, CLIP_IQ_ARROW_Q3_LOOP, -1 } },
		{ LAYER_Q4, 1100, 1100, { CLIP_LOOP_Q4, CLIP_IQ_ARROW_Q4_OPEN, CLIP_IQ_ARROW_Q4_LOOP, -1 } },
		{ LAYER_BASE2, 16, 16, { CLIP_IQ_SHIELD_Q3, -1 } },		// (G78) the shield's Q3 part
	};
	for( size_t g = 0; g < sizeof( GROUPS ) / sizeof( GROUPS[ 0 ] ); ++g )
	{
		if( GROUPS[ g ].layer == LAYER_BASE2 && !iq )
			continue;
		Int width = GROUPS[ g ].width, height = GROUPS[ g ].height;
		if( iq && GROUPS[ g ].layer == LAYER_BASE2 )
		{
			width = 2340;
			height = 1440;
		}
		for( Int i = 0; i < 12 && GROUPS[ g ].clips[ i ] >= 0; ++i )
		{
			const Int w = s->boxWidth[ GROUPS[ g ].clips[ i ] ], h = s->boxHeight[ GROUPS[ g ].clips[ i ] ];
			if( w > width ) width = w;
			if( h > height ) height = h;
		}
		layerEnsure( layer[ GROUPS[ g ].layer ], width, height );
	}
}

void logBoxes( void )
{
	for( Int c = 0; c < CLIP_COUNT; ++c )
		DEBUG_LOG(( "MM BADGE: the biggest picture of \"%s\": %d x %d\n", CLIPS[ c ].folder, (Int)s->boxWidth[ c ],
			(Int)s->boxHeight[ c ] ));
}

/// (G445) what a menu with the independent quarters cannot do without
const Int NEEDED[] = { CLIP_MOVE1, CLIP_MOVE1_BOOM, CLIP_MOVE2, CLIP_MOVE2_BOOM, CLIP_MOVE3_L1, CLIP_MOVE3_L2, CLIP_MOVE3_L3, CLIP_MOVE3_BOOM, CLIP_MOVE4,
	CLIP_EXIT_CHALLENGE, CLIP_IQ_SHIELD_L1, CLIP_IQ_SHIELD_Q3, CLIP_IQ_SHIELD_Q4, CLIP_IQ_ARROWS_Q12, CLIP_IQ_ARROW_Q3_OPEN, CLIP_IQ_ARROW_Q3_LOOP,
	CLIP_IQ_ARROW_Q4_OPEN, CLIP_IQ_ARROW_Q4_LOOP };

/// (G448) a clip's first picture is there, as a small file or as a PNG
Bool clipIsIn( const std::string &folder, Int clip, const char *kind )
{
	char leaf[ 40 ];
	snprintf( leaf, sizeof( leaf ), "\\frame_%04d%s", CLIPS[ clip ].first, kind );
	unsigned long long bytes, time;
	return fileStat( folder + leaf, bytes, time );
}

/// (G448) a folder and the ones above it, as far as they are not there
void makeFolder( const std::string &path )
{
	for( size_t at = path.find( '\\' ); at != std::string::npos; at = path.find( '\\', at + 1 ) )
		CreateDirectoryA( path.substr( 0, at ).c_str(), NULL );
	CreateDirectoryA( path.c_str(), NULL );
}

/// (G448) a sound's file in the game's folder, copied into it first when the renders' folder has a newer one
std::string soundFile( Int sound )
{
	static const char *const FOLDERS[] = { SOUND_FOLDER, SOUND_FOLDER_BEFORE };
	unsigned long long bytes, time;
	for( Int f = 0; f < 2; ++f )
	{
		const std::string own = std::string( OWN_ROOT ) + FOLDERS[ f ] + SOUND_FILES[ sound ], render = renderRoot() + FOLDERS[ f ] + SOUND_FILES[ sound ];
		unsigned long long ownBytes = 0, ownTime = 0;
		const Bool here = fileStat( own, ownBytes, ownTime );
		if( !renderRoot().empty() && fileStat( render, bytes, time ) && ( !here || time > ownTime || bytes != ownBytes ) )
		{
			makeFolder( own.substr( 0, own.find_last_of( '\\' ) ) );
			if( !CopyFileA( render.c_str(), own.c_str(), FALSE ) )
				return render;
			return own;
		}
		if( here )
			return own;
	}
	return std::string();
}

Bool start( void )
{
	if( !clipIsIn( clipFolder( OWN_ROOT, CLIP_MOVE1 ), CLIP_MOVE1, ".mmj" ) && !clipIsIn( clipFolder( OWN_ROOT, CLIP_MOVE1 ), CLIP_MOVE1, ".png" )
		&& ( renderRoot().empty() || !clipIsIn( clipFolder( renderRoot().c_str(), CLIP_MOVE1 ), CLIP_MOVE1, ".png" ) ) )
	{
		DEBUG_LOG(( "MM BADGE: no badge pictures found; the menu stays as it was\n" ));
		return FALSE;
	}
	if( TheMMBadgeTextureMake == NULL || TheGlobalData == NULL )
		return FALSE;
	s = new Shared;
	Int nowhere = 0, renders = 0;
	Bool isIn[ CLIP_COUNT ];
	for( Int c = 0; c < CLIP_COUNT; ++c )
	{
		s->own[ c ] = clipFolder( OWN_ROOT, c );
		if( !renderRoot().empty() && clipIsIn( clipFolder( renderRoot().c_str(), c ), c, ".png" ) )
			s->render[ c ] = clipFolder( renderRoot().c_str(), c );
		else if( clipIsIn( s->own[ c ], c, ".png" ) )
			s->render[ c ] = s->own[ c ];
		isIn[ c ] = !s->render[ c ].empty() || clipIsIn( s->own[ c ], c, ".mmj" );
		renders += s->render[ c ].empty() ? 0 : 1;
	}
	// (G78) the independent quarters, when their folder has its pictures
	iq = TRUE;
	for( Int c = CLIP_IQ_SHIELD_L1; c <= CLIP_IQ_ARROW_Q4_LOOP; ++c )
		if( !isIn[ c ] )
			iq = FALSE;
	for( size_t w = 0; w < sizeof( NEEDED ) / sizeof( NEEDED[ 0 ] ); ++w )
		if( !isIn[ NEEDED[ w ] ] )
		{
			++nowhere;
			DEBUG_LOG(( "MM BADGE: MISSING: the pictures of \"%s\"\n", CLIPS[ NEEDED[ w ] ].folder ));
		}
	for( Int c = 0; c < CLIP_COUNT; ++c )
		if( !s->render[ c ].empty() && ( CLIPS[ c ].set == 1 ) == ( iq && c >= CLIP_IQ_SHIELD_L1 ) )
			makeFolder( s->own[ c ] );

	audio = new Audio;
	Int sounds = 0;
	for( Int i = 0; i < SOUND_COUNT; ++i )
	{
		audio->sound[ i ].ok = FALSE;
		const std::string path = soundFile( i );
		if( !path.empty() && soundRead( path, audio->sound[ i ] ) )
			++sounds;
		else
			DEBUG_LOG(( "MM BADGE: MISSING: the sound %s%s is not there or not 44100 Hz 16-bit stereo\n", SOUND_FOLDER, SOUND_FILES[ i ] ));
	}
	for( Int c = 0; c < CHANNELS; ++c )
	{
		audio->channel[ c ].out = NULL;
		audio->channel[ c ].failed = FALSE;
	}
	makeWarmList();
	Int workers = (Int)std::thread::hardware_concurrency() / 2;
	if( workers < URGENT_WORKERS + 1 ) workers = URGENT_WORKERS + 1;
	if( workers > 12 ) workers = 12;
	s->workers = workers;
	for( Int i = 0; i < workers; ++i )
	{
		std::thread thread( workerMain, i );
		// below the game's own threads: the menu's pictures wait for a free core, never the game for them
		SetThreadPriority( (HANDLE)thread.native_handle(), THREAD_PRIORITY_BELOW_NORMAL );
		thread.detach();
	}
	for( Int i = 0; i < LAYERS; ++i )
	{
		layer[ i ].texture = NULL;
		layerForget( layer[ i ] );
	}
	DEBUG_LOG(( "MM BADGE: the badge in %s: %d folders of pictures missing, %d of %d sounds; renders to be newer than they: %d folders%s; %d threads (%u cores)\n",
		OWN_ROOT, nowhere, sounds, (Int)SOUND_COUNT, renders, renders > 0 ? s->render[ CLIP_MOVE1 ].substr( 0, 60 ).c_str() : "", workers,
		std::thread::hardware_concurrency() ));
	DEBUG_LOG(( "MM BADGE: the levels %s\n", iq ? "from the independent quarters (each quarter on its own clock, the table's fly-out)"
		: "as before (no independent quarters' pictures)" ));
	return TRUE;
}

/// what is drawn of the levels now, into their layers, and drawn (the mutex held)
Bool paintLevels( double now, Real opacity )
{
	const double frames = loopFramesNow( now );
	const Int whole = (Int)floor( frames );
	Int k = whole % LOOP_FRAMES;
	if( k < 0 ) k += LOOP_FRAMES;
	levelsLoopShown = k + 1;
	// the base: the shield, or the opening (backwards when closing)
	Int baseClip = CLIP_SHIELDS, baseFrame = SHIELD_FRAME[ levelShown ], arrows = levelShown + 1;
	if( step == STEP_OPEN || step == STEP_HOLD || step == STEP_CLOSE )
	{
		Int j = (Int)floor( ( now - stepStart ) * FPS );
		if( j < 0 ) j = 0;
		if( j > OPENING_FRAMES - 1 || step == STEP_HOLD ) j = OPENING_FRAMES - 1;
		baseClip = stepQuarter == 3 ? CLIP_Q3_OPENING : CLIP_Q4_OPENING;
		baseFrame = step == STEP_CLOSE ? CLIPS[ baseClip ].last - j : CLIPS[ baseClip ].first + j;
		arrows = stepQuarter - 1;
		stepShown = j + 1;
	}
	// all: every layer has the very picture due (for the shell test's pictures)
	Bool all = layerHold( layer[ LAYER_BASE ], baseClip, baseFrame, 0 );
	// the frames ahead: the opening's, the arrows' next round
	if( step == STEP_OPEN || step == STEP_CLOSE )
		for( Int i = 1; i <= LOOKAHEAD; ++i )
		{
			const Int ahead = step == STEP_CLOSE ? baseFrame - i : baseFrame + i;
			storeWant( baseClip, ahead, i );
		}
	for( Int q = 1; q <= 4; ++q )
	{
		Layer &l = layer[ LAYER_Q1 + q - 1 ];
		if( q > arrows )
		{
			layerForget( l );
			continue;
		}
		if( !layerHold( l, loopClip( q ), loopPicture( q, k ), 0 ) )
			all = FALSE;
		for( Int i = 1; i <= LOOKAHEAD; ++i )
			storeWant( loopClip( q ), loopPicture( q, ( k + i ) % LOOP_FRAMES ), i );
	}
	// a level up or down is close by: its first pictures in
	if( step == STEP_NONE )
	{
		if( levelShown < 3 )
		{
			const Int opening = levelShown == 1 ? CLIP_Q3_OPENING : CLIP_Q4_OPENING;
			for( Int i = 0; i < 6; ++i )
				storeWant( opening, CLIPS[ opening ].first + i, 60 + i );
			storeWant( CLIP_SHIELDS, SHIELD_FRAME[ levelShown + 1 ], 66 );
		}
		if( levelShown > 1 )
		{
			const Int closing = levelShown == 2 ? CLIP_Q3_OPENING : CLIP_Q4_OPENING;
			for( Int i = 0; i < 6; ++i )
				storeWant( closing, CLIPS[ closing ].last - i, 60 + i );
			storeWant( CLIP_SHIELDS, SHIELD_FRAME[ levelShown - 1 ], 66 );
		}
		// and Back's move 3, and (G46) this level's exit
		const Int exitClip = moveBadgeClip( MMB_MOVE_EXIT_LEVEL, levelShown );
		for( Int i = 0; i < 6; ++i )
		{
			storeWant( moveBadgeClip( MMB_MOVE_MIRROR_TO_CHALLENGE, levelShown ), 1 + i, 80 + i );
			storeWant( exitClip, CLIPS[ exitClip ].first + i, 86 + i );
		}
	}
	// a move from here asked for: all its first pictures
	if( move3Asked )
		for( Int i = 0; i < LOOKAHEAD; ++i )
			storeWant( moveBadgeClip( MMB_MOVE_MIRROR_TO_CHALLENGE, levelShown ), 1 + i, 30 + i );
	if( exitAsked )
	{
		const Int exitClip = moveBadgeClip( MMB_MOVE_EXIT_LEVEL, exitLevel );
		for( Int i = 0; i < LOOKAHEAD; ++i )
			storeWant( exitClip, CLIPS[ exitClip ].first + i, 30 + i );
	}
	layerDraw( layer[ LAYER_BASE ], opacity );
	for( Int q = 1; q <= arrows && q <= 4; ++q )
		if( layer[ LAYER_Q1 + q - 1 ].clip == loopClip( q ) )
			layerDraw( layer[ LAYER_Q1 + q - 1 ], opacity );
	return all;
}

/// (G78) a few pictures of a clip ahead, from `from` in steps of `step` (-1 backwards), kept inside the clip
void wantAhead( Int clip, Int from, Int step, Int count, Int priority )
{
	for( Int i = 1; i <= count; ++i )
	{
		const Int frame = from + step * i;
		if( frame < CLIPS[ clip ].first || frame > CLIPS[ clip ].last )
			break;
		storeWant( clip, frame, priority + i );
	}
}

/// (G78) a loop's pictures ahead (wrapping)
void wantLoopAhead( Int clip, Int k, Int step, Int count, Int priority )
{
	for( Int i = 1; i <= count; ++i )
	{
		Int j = ( k + step * i ) % LOOP_FRAMES;
		if( j < 0 ) j += LOOP_FRAMES;
		storeWant( clip, CLIPS[ clip ].first + j, priority + i );
	}
}

/** (G78) the levels from the independent quarters, into their layers and drawn (the mutex held); flown by the table
	* when fly is not NULL (a level's exit).  TRUE: every layer has the very picture due */
Bool paintLevelsIQ( double now, Real opacity, const Fly *fly )
{
	// Q1 and Q2's arrows
	const double k12 = q12Place( now );
	const Int k12i = loopIndex( k12 );
	levelsLoopShown = k12i + 1;
	// each quarter: its shield's state (0 closed, 1 moving, 2 open), the shield's frame and its arrow's picture
	Int shield[ 5 ] = { 0, 0, 0, 0, 0 }, shieldFrame[ 5 ] = { 0, 0, 0, 0, 0 };
	Int arrowClip[ 5 ] = { -1, -1, -1, -1, -1 }, arrowFrame[ 5 ] = { 0, 0, 0, 0, 0 };
	for( Int n = 3; n <= 4; ++n )
	{
		const Quarter &q = quarter[ n ];
		const Int openClip = n == 3 ? CLIP_IQ_ARROW_Q3_OPEN : CLIP_IQ_ARROW_Q4_OPEN;
		const Int loopClipN = n == 3 ? CLIP_IQ_ARROW_Q3_LOOP : CLIP_IQ_ARROW_Q4_LOOP;
		const Int first = CLIPS[ openClip ].first;		// the shield's opening has the same frame numbers
		switch( q.state )
		{
			case Q_OPENING:
			case Q_CLOSING:
			{
				const Int j = openingIndex( quarterPos( q, now ) );
				shield[ n ] = 1;
				shieldFrame[ n ] = first + j;
				arrowClip[ n ] = openClip;
				arrowFrame[ n ] = first + j;
				stepShown = j + 1;
				break;
			}
			case Q_OPEN:
			case Q_REWIND:
			case Q_HELD:
			{
				const double k = q.state == Q_OPEN ? loopPlace( ( now - q.loopT0 ) * FPS ) : q.state == Q_REWIND ? quarterPos( q, now )
					: 0.0;
				shield[ n ] = 2;
				shieldFrame[ n ] = first + OPENING_FRAMES - 1;
				arrowClip[ n ] = loopClipN;
				arrowFrame[ n ] = CLIPS[ loopClipN ].first + loopIndex( k );
				break;
			}
			default:
				shieldFrame[ n ] = first;		// closed: the opening's first frame where a part is needed
				break;
		}
	}
	// the shield: one picture for every state on the list, three parts for any other mix (both moving)
	Int baseClip = -1, baseFrame = 0;
	if( shield[ 3 ] == 0 && shield[ 4 ] == 0 )
	{
		baseClip = CLIP_IQ_SHIELD_L1;
		baseFrame = 1;
	}
	else if( shield[ 4 ] == 0 )
	{
		baseClip = CLIP_IQ_SHIELD_Q3;		// Q3 moving or open
		baseFrame = shieldFrame[ 3 ];
	}
	else if( shield[ 3 ] == 2 )
	{
		baseClip = CLIP_IQ_SHIELD_Q4;		// Q4 moving or open, Q3 open
		baseFrame = shieldFrame[ 4 ];
	}
	const Bool parts = baseClip < 0;
	partsShown = parts;
	Bool all;
	if( !parts )
	{
		all = layerHold( layer[ LAYER_BASE ], baseClip, baseFrame, 0 );
		layerForget( layer[ LAYER_BASE2 ] );
	}
	else
	{
		all = layerHold( layer[ LAYER_BASE ], CLIP_IQ_SHIELD_Q4, shieldFrame[ 4 ], 0 );		// the top and Q4's part
		if( !layerHold( layer[ LAYER_BASE2 ], CLIP_IQ_SHIELD_Q3, shieldFrame[ 3 ], 0 ) )		// Q3's part
			all = FALSE;
	}
	if( !layerHold( layer[ LAYER_Q1 ], CLIP_IQ_ARROWS_Q12, CLIPS[ CLIP_IQ_ARROWS_Q12 ].first + k12i, 0 ) )
		all = FALSE;
	layerForget( layer[ LAYER_Q2 ] );
	for( Int n = 3; n <= 4; ++n )
	{
		Layer &l = layer[ n == 3 ? LAYER_Q3 : LAYER_Q4 ];
		if( arrowClip[ n ] < 0 )
		{
			layerForget( l );
			continue;
		}
		if( !layerHold( l, arrowClip[ n ], arrowFrame[ n ], 0 ) )
			all = FALSE;
	}

	// the pictures ahead: Q1 and Q2's loop; each quarter's next frames, and the first ones of what it may do next
	wantLoopAhead( CLIP_IQ_ARROWS_Q12, k12i, q12Rewind && q12To < q12X0 ? -1 : 1, LOOKAHEAD, 0 );
	for( Int n = 3; n <= 4; ++n )
	{
		const Quarter &q = quarter[ n ];
		const Int shieldClip = n == 3 ? CLIP_IQ_SHIELD_Q3 : CLIP_IQ_SHIELD_Q4;
		const Int openClip = n == 3 ? CLIP_IQ_ARROW_Q3_OPEN : CLIP_IQ_ARROW_Q4_OPEN;
		const Int loopClipN = n == 3 ? CLIP_IQ_ARROW_Q3_LOOP : CLIP_IQ_ARROW_Q4_LOOP;
		const Int first = CLIPS[ openClip ].first, last = CLIPS[ openClip ].last;
		switch( q.state )
		{
			case Q_OPENING:
				wantAhead( shieldClip, shieldFrame[ n ], 1, LOOKAHEAD, 0 );
				wantAhead( openClip, arrowFrame[ n ], 1, LOOKAHEAD, 0 );
				break;
			case Q_CLOSING:
				wantAhead( shieldClip, shieldFrame[ n ], -1, LOOKAHEAD, 0 );
				wantAhead( openClip, arrowFrame[ n ], -1, LOOKAHEAD, 0 );
				break;
			case Q_REWIND:
				wantLoopAhead( loopClipN, arrowFrame[ n ] - CLIPS[ loopClipN ].first, q.to < q.x0 ? -1 : 1, LOOKAHEAD, 0 );
				wantAhead( shieldClip, last + 1, -1, 6, 20 );
				wantAhead( openClip, last + 1, -1, 6, 20 );
				break;
			case Q_OPEN:
				wantLoopAhead( loopClipN, arrowFrame[ n ] - CLIPS[ loopClipN ].first, 1, LOOKAHEAD, 0 );
				wantAhead( shieldClip, last + 1, -1, 6, 60 );		// its closing's first pictures
				wantAhead( openClip, last + 1, -1, 6, 60 );
				break;
			case Q_CLOSED:
				wantAhead( shieldClip, first - 1, 1, 6, 60 );		// its opening's first pictures
				wantAhead( openClip, first - 1, 1, 6, 60 );
				break;
			default:
				break;
		}
	}
	if( quarter[ 3 ].state != Q_CLOSED || quarter[ 4 ].state != Q_CLOSED )
		storeWant( CLIP_IQ_SHIELD_L1, 1, 66 );
	// Back's move 3 from the level that is up, close by; all of its first pictures once it is asked for
	if( !fly )
	{
		const Int move3Clip = moveBadgeClip( MMB_MOVE_MIRROR_TO_CHALLENGE, quartersLevel() );
		for( Int i = 0; i < ( move3Asked ? LOOKAHEAD : 6 ); ++i )
			storeWant( move3Clip, 1 + i, ( move3Asked ? 30 : 80 ) + i );
	}

	// drawn: the shield (one picture, or its three parts: the lines the masks draw), then the arrows
	const Real LINE_Y = 736.0f, LINE_X = 1805.0f;
	if( !parts )
		layerDrawFlown( layer[ LAYER_BASE ], opacity, fly );
	else
	{
		const Layer &q3Part = layer[ LAYER_BASE2 ].clip == CLIP_IQ_SHIELD_Q3 ? layer[ LAYER_BASE2 ] : layer[ LAYER_BASE ];
		layerDrawPart( layer[ LAYER_BASE ], -PART_FAR, -PART_FAR, PART_FAR, LINE_Y, opacity, fly );	// top: y < 736
		layerDrawPart( layer[ LAYER_BASE ], LINE_X, LINE_Y, PART_FAR, PART_FAR, opacity, fly );		// Q4: y >= 736, x >= 1805
		layerDrawPart( q3Part, -PART_FAR, LINE_Y, LINE_X, PART_FAR, opacity, fly );					// Q3: y >= 736, x < 1805
	}
	if( layer[ LAYER_Q1 ].clip == CLIP_IQ_ARROWS_Q12 )
		layerDrawFlown( layer[ LAYER_Q1 ], opacity, fly );
	for( Int n = 3; n <= 4; ++n )
	{
		const Layer &l = layer[ n == 3 ? LAYER_Q3 : LAYER_Q4 ];
		if( arrowClip[ n ] >= 0 && ( l.clip == ( n == 3 ? CLIP_IQ_ARROW_Q3_OPEN : CLIP_IQ_ARROW_Q4_OPEN )
			|| l.clip == ( n == 3 ? CLIP_IQ_ARROW_Q3_LOOP : CLIP_IQ_ARROW_Q4_LOOP ) ) )
			layerDrawFlown( l, opacity, fly );
	}
	return all;
}

}	// namespace

//-------------------------------------------------------------------------------------------------
// The menu's side
//-------------------------------------------------------------------------------------------------
void MirrorMadnessBadge_menuInit( GameWindow *parentMainMenu )
{
	if( !tried )
	{
		tried = TRUE;
		on = start();
	}
	struct Named { GameWindow **into; const char *name; };
	const Named NAMED[] =
	{
		{ &growMarker, "MainMenu.wnd:WinGrowMarker" },
		{ &trainingSmall, "MainMenu.wnd:WinFactionTraining" },
		{ &trainingMedium, "MainMenu.wnd:WinFactionTrainingMedium" },
		{ &soloPanel, "MainMenu.wnd:MapBorder" },
		{ &difficultyPanel, "MainMenu.wnd:MapBorder4" },
		{ &mirrorButton, "MainMenu.wnd:ButtonMirrorMadness" },
		{ &mirrorPanel, "MainMenu.wnd:MapBorder7" },
	};
	for( size_t i = 0; i < sizeof( NAMED ) / sizeof( NAMED[ 0 ] ); ++i )
		*NAMED[ i ].into = TheWindowManager != NULL
			? TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString( NAMED[ i ].name ) ) )
			: NULL;
	if( !on )
		return;
	if( audio != NULL )
		for( Int c = 0; c < CHANNELS; ++c )
			channelStop( audio->channel[ c ] );
	settle();
	menuUp = TRUE;
	gone = FALSE;
	leaving = FALSE;
	// (G46) the menu's own Challenge pictures from the badge's frames again (a new render is picked up)
	for( Int i = 0; i < STILLS; ++i )
		layerForget( layer[ LAYER_STILL + i ] );
	// the textures, while the menu is up, as big as the pictures they show
	s->boxGrew = 0;
	layersSized();
	// the cache checked (and made where it is missing or older than its render) while the menu is up
	{
		std::lock_guard< std::mutex > lock( s->mutex );
		s->warmNext = 0;
		s->warming = TRUE;
		s->work.notify_all();
	}
	warmStartedAt = clockNow();
	warmReported = FALSE;
	DEBUG_LOG(( "MM BADGE: the menu is up; pictures so far: %d made, %d checked\n", (Int)s->built, (Int)s->checked ));
}

void MirrorMadnessBadge_menuLeft( void )
{
	if( !on )
		return;
	const double now = clockNow();
	update( now );
	menuUp = FALSE;
	{
		std::lock_guard< std::mutex > lock( s->mutex );
		s->warming = FALSE;
	}
	if( phase == PHASE_MOVE && moveIsExit( move ) )
	{
		// (G46) the badge flies off with the player: its exit plays on to its end over whatever comes next, and then
		// all of it is given back (update)
		leaving = TRUE;
		DEBUG_LOG(( "MM BADGE: the menu goes; the exit flies on to its end; pictures so far: %d made, %d checked\n",
			(Int)s->built, (Int)s->checked ));
		return;
	}
	if( phase != PHASE_IDLE || boomClip >= 0 )
		leaveFrom = now;
	boomFade( now );
	// the arrows' sound ends with its round; a move's sound plays out
	if( loopOnSound && audio != NULL && audio->channel[ CHANNEL_MAIN ].out != NULL )
		waveOutBreakLoop( audio->channel[ CHANNEL_MAIN ].out );
	loopOnSound = FALSE;
	loopQueued = NULL;
	move3Asked = FALSE;
	exitAsked = FALSE;
	if( leaveFrom < 0.0 )
		settle();
	DEBUG_LOG(( "MM BADGE: the menu goes%s; pictures so far: %d made, %d checked\n", leaveFrom >= 0.0 ? " (the badge fades out)" : "",
		(Int)s->built, (Int)s->checked ));
}

Bool MirrorMadnessBadge_startMove( Int which )
{
	if( !on || TheMMBadgeTextureDraw == NULL || which < MMB_MOVE_SOLO_TO_CHALLENGE || which > MMB_MOVE_EXIT_CHALLENGE || !menuUp
		|| gone )
		return FALSE;
	const double now = clockNow();
	update( now );
	if( leaveFrom >= 0.0 )
		settle();
	if( which == MMB_MOVE_MIRROR_TO_CHALLENGE )
	{
		// from the level up, on the arrows' next loop frame 1 (update)
		if( phase != PHASE_LEVELS || move3Asked || exitAsked )
			return FALSE;
		move3Asked = TRUE;
		move3Queued = FALSE;
		boomFade( now );
		return TRUE;
	}
	beginMove( which, 1, now );
	loopOnSound = FALSE;
	loopQueued = NULL;
	Bool sounding = FALSE;
	// (G46) the Challenge exit has no sound: what plays plays out
	if( audio != NULL && moveSound( which, 1 ) >= 0 )
	{
		Channel &main = audio->channel[ CHANNEL_MAIN ];
		channelStop( main );
		sounding = channelQueue( main, moveSound( which, 1 ), FALSE ) != NULL;
		if( which == 2 && sounding )
		{
			// the levels' arrows carry on from move 2's last frame: their loop queued after it, so the two join
			loopQueued = channelQueue( main, SOUND_LOOP, TRUE );
			loopOnSound = loopQueued != NULL;
			loopStartSample = soundLength( SOUND_MOVE2 );
		}
	}
	if( !sounding )
	{
		// nothing to wait on: the pictures run on the clock from now
		moveStart = now;
		moveAnchored = TRUE;
	}
	if( which == 2 )
		levelWanted = 1;
	DEBUG_LOG(( "MM BADGE: move %d starts\n", which ));
	return TRUE;
}

/** (G46) a level clicked: the shield goes on to that level if it is not there yet, and as the arrows next come round to
	* loop frame 1 its exit flies it off - the menu starting the level then (MirrorMadnessBadge_takeSwap) */
Bool MirrorMadnessBadge_startLevelExit( Int level )
{
	if( !on || TheMMBadgeTextureDraw == NULL || level < 1 || level > 3 || !menuUp || gone )
		return FALSE;
	const double now = clockNow();
	update( now );
	if( leaveFrom >= 0.0 || phase != PHASE_LEVELS || move3Asked || exitAsked )
		return FALSE;
	if( iq )
	{
		// (G78) no rendered exit: the whole stack flies off at once by the table, every arrow going on with its own
		// clock - Q1 and Q2's off the loop sound now (it ends with its round), the quarters toward the level clicked
		if( loopOnSound )
		{
			const double frames = loopFramesNow( now );
			loopOrigin = now - frames / FPS;
			loopOnSound = FALSE;
			if( audio != NULL && loopQueued != NULL && channelHolds( audio->channel[ CHANNEL_MAIN ], loopQueued ) )
				waveOutBreakLoop( audio->channel[ CHANNEL_MAIN ].out );
		}
		loopQueued = NULL;
		levelWanted = level;
		beginMove( MMB_MOVE_EXIT_LEVEL, level, now );
		moveStart = now;
		moveAnchored = TRUE;
		swapReady = MMB_MOVE_EXIT_LEVEL;		// the menu starts the level now (MainMenuUpdate)
		swapGiven = TRUE;
		DEBUG_LOG(( "MM BADGE: level %d clicked: the stack flies off at once (Q3 %d, Q4 %d)\n", level, quarter[ 3 ].state,
			quarter[ 4 ].state ));
		return TRUE;
	}
	exitAsked = TRUE;
	exitQueued = FALSE;
	exitLevel = level;
	levelWanted = level;
	boomFade( now );
	DEBUG_LOG(( "MM BADGE: level %d clicked (the shield at level %d)\n", level, levelShown ));
	return TRUE;
}

Bool MirrorMadnessBadge_busy( void )
{
	if( !on )
		return FALSE;
	const double now = clockNow();
	update( now );
	if( move3Asked || exitAsked )
		return TRUE;
	if( phase != PHASE_MOVE )
		return FALSE;
	return !moveAnchored || moveFrameNow( now ) <= moveFrames( move, moveLevel );
}

Int MirrorMadnessBadge_takeSwap( void )
{
	if( !on )
		return 0;
	update( clockNow() );
	const Int which = swapReady;
	swapReady = 0;
	return which;
}

void MirrorMadnessBadge_hoverLevel( Int level )
{
	if( !on || level < 1 || level > 3 || move3Asked || exitAsked )
		return;
	if( phase == PHASE_LEVELS || ( phase == PHASE_MOVE && move == 2 ) )
	{
		if( level != levelWanted )
			DEBUG_LOG(( "MM BADGE: the mouse on level %d\n", level ));
		levelWanted = level;
	}
}

Bool MirrorMadnessBadge_hidesWindow( const GameWindow *window )
{
	if( !on || window == NULL || ( window != growMarker && window != trainingSmall && window != trainingMedium ) )
		return FALSE;
	// (G46) an exit has flown the badge off the screen: none of them until the menu is up again
	if( gone )
		return TRUE;
	if( leaveFrom >= 0.0 )
		return FALSE;
	if( phase == PHASE_MOVE )
	{
		// the badge stands in for all three from its first frame on the screen until its last; after move 2 the
		// levels do for the emblem.  Move 3 and a level's exit come from the levels, which stood in for it already;
		// an exit stands in for all of them until it is off the screen, and then nothing does.
		const Int clip = moveBadgeClip( move, moveLevel );
		if( layer[ LAYER_MOVE ].clip != clip )
			return ( move == MMB_MOVE_MIRROR_TO_CHALLENGE || move == MMB_MOVE_EXIT_LEVEL ) && window == growMarker;
		if( moveIsExit( move ) )
			return TRUE;
		if( !moveAnchored || clockNow() < moveStart + (double)moveFrames( move, moveLevel ) / FPS )
			return TRUE;
		return move == MMB_MOVE_CHALLENGE_TO_MIRROR && window == growMarker;
	}
	return window == growMarker && ( phase == PHASE_LEVELS || move3Asked || exitAsked );
}

Bool MirrorMadnessBadge_quietsWindow( const GameWindow *window )
{
	if( !on || window == NULL || ( window != growMarker && window != trainingSmall && window != trainingMedium ) )
		return FALSE;
	return leaveFrom < 0.0 && ( phase == PHASE_MOVE || move3Asked || exitAsked );
}

/// (G46) which of the menu's Challenge pictures the window shows: -1 none (the emblem window shows a campaign's logo too)
static Int stillFor( GameWindow *window )
{
	if( window == NULL )
		return -1;
	if( window == trainingSmall )
		return STILL_SOLO;
	if( window == trainingMedium )
		return STILL_HOVER;
	if( window == growMarker && trainingMedium != NULL && growMarker->winGetEnabledImage( 0 ) != NULL
		&& growMarker->winGetEnabledImage( 0 ) == trainingMedium->winGetDisabledImage( 0 ) )
		return STILL_EMBLEM;
	return -1;
}

Bool MirrorMadnessBadge_drawsWindowAt( GameWindow *window, Int left, Int top, Int right, Int bottom )
{
	if( !on || TheDisplay == NULL || TheMMBadgeTextureDraw == NULL )
		return FALSE;
	const Int still = stillFor( window );
	if( still < 0 )
		return FALSE;
	const Layer &l = layer[ LAYER_STILL + still ];
	if( l.clip != STILL[ still ].clip || l.frame != STILL[ still ].frame || l.texture == NULL )
		return FALSE;		// not in yet: the window's own picture
	Int x = 0, y = 0, w = 0, h = 0;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &w, &h );
	const Real from[ 4 ] = { (Real)x, (Real)y, (Real)( x + w ), (Real)( y + h ) };
	const Real to[ 4 ] = { (Real)left, (Real)top, (Real)right, (Real)bottom };
	layerDrawMapped( l, from, to );
	return TRUE;
}

Bool MirrorMadnessBadge_drawsWindow( GameWindow *window )
{
	if( !on || window == NULL || ( window != growMarker && window != trainingSmall && window != trainingMedium ) )
		return FALSE;
	Int x = 0, y = 0, w = 0, h = 0;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &w, &h );
	return MirrorMadnessBadge_drawsWindowAt( window, x, y, x + w, y + h );
}

void MirrorMadnessBadge_forgetWindow( const GameWindow *window )
{
	if( window == NULL )
		return;
	GameWindow **const kept[] = { &growMarker, &trainingSmall, &trainingMedium, &soloPanel, &difficultyPanel, &mirrorButton,
		&mirrorPanel };
	for( size_t i = 0; i < sizeof( kept ) / sizeof( kept[ 0 ] ); ++i )
		if( *kept[ i ] == window )
		{
			// its picture, if it has one of the badge's, goes with it (the display is still there: the windows go first)
			const Int still = window == trainingSmall ? STILL_SOLO : window == trainingMedium ? STILL_HOVER
				: window == growMarker ? STILL_EMBLEM : -1;
			if( still >= 0 && on )
				layerFree( layer[ LAYER_STILL + still ] );
			*kept[ i ] = NULL;
		}
}

//-------------------------------------------------------------------------------------------------
// The display's side: every picture of the screen, over the windows
//-------------------------------------------------------------------------------------------------
/** (G47) the landing's smoke is behind the logo, not in front of it.  The explosion is
	* drawn first, under the menu's windows (the Challenge emblem the badge lands as is one of
	* them) and under the badge's own pictures (MirrorMadnessBadge_paint, after the windows) */
void MirrorMadnessBadge_paintBehind( void )
{
	boomDrawnNow = FALSE;
	if( !on || TheDisplay == NULL || TheMMBadgeTextureDraw == NULL )
		return;
	const double now = clockNow();
	update( now );
	Real opacity = 1.0f;
	if( leaveFrom >= 0.0 )
	{
		opacity = 1.0f - (Real)( ( now - leaveFrom ) * FPS / (double)FADE_FRAMES );
		if( opacity <= 0.0f )
			return;		// MirrorMadnessBadge_paint gives it all back
	}
	std::lock_guard< std::mutex > lock( s->mutex );
	++s->serial;		// a new picture of the screen: this one first, then MirrorMadnessBadge_paint
	if( boomClip >= 0 || nextBoomClip >= 0 )
	{
		const Int clip = boomClip >= 0 ? boomClip : nextBoomClip;
		Int frame = boomClip >= 0 ? 1 + (Int)floor( ( now - boomStart ) * FPS ) : CLIPS[ clip ].first;
		if( frame < CLIPS[ clip ].first ) frame = CLIPS[ clip ].first;
		Layer &l = layer[ LAYER_BOOM ];
		for( Int i = boomClip >= 0 ? 1 : 0; i <= LOOKAHEAD; ++i )
			storeWant( clip, frame + i, i + ( boomClip >= 0 ? 0 : 20 ) );
		if( boomClip >= 0 )
		{
			layerHold( l, clip, frame, 0 );
			Real boomOpacity = opacity;
			if( boomFadeFrom >= 0.0 )
				boomOpacity *= 1.0f - (Real)( ( now - boomFadeFrom ) * FPS / (double)FADE_FRAMES );
			if( l.clip == clip && boomOpacity > 0.0f )
			{
				layerDraw( l, boomOpacity );
				boomDrawnNow = TRUE;
			}
		}
	}
}

void MirrorMadnessBadge_paint( void )
{
	if( !on || TheDisplay == NULL || TheMMBadgeTextureDraw == NULL )
		return;
	const double now = clockNow();
	update( now );
	Real opacity = 1.0f;
	if( leaveFrom >= 0.0 )
	{
		opacity = 1.0f - (Real)( ( now - leaveFrom ) * FPS / (double)FADE_FRAMES );
		if( opacity <= 0.0f )
		{
			settle();
			return;
		}
	}
	Bool drewSomething = FALSE;
	Bool levelsWhole = FALSE;
	// (G46) a box bigger than a moving layer's texture met (the cache made from a new render): the layers made to fit
	// while nothing moves on them
	if( s->boxGrew != 0 && phase == PHASE_IDLE && boomClip < 0 && nextBoomClip < 0 && menuUp )
	{
		s->boxGrew = 0;
		layersSized();
	}
	std::unique_lock< std::mutex > lock( s->mutex );
	drewSomething = boomDrawnNow;		// (G47) the explosion, drawn under the windows (MirrorMadnessBadge_paintBehind)

	if( phase == PHASE_MOVE && iq && move == MMB_MOVE_EXIT_LEVEL )
	{
		// (G78) the level's exit: the levels' whole stack as it moves, flown by the table
		const double tau = ( now - moveStart ) * FPS;
		Fly fly;
		flyAt( tau, fly );
		paintLevelsIQ( now, opacity, &fly );
		Int k = 1 + (Int)floor( tau );
		if( k > FLY_FRAMES ) k = FLY_FRAMES;
		if( k < 1 ) k = 1;
		moveShown = k;
		++movePaints;
		drewSomething = TRUE;
	}
	else if( phase == PHASE_MOVE )
	{
		// k: the move's picture counted from 1; frame: its frame's own number in its clip
		const Int clip = moveBadgeClip( move, moveLevel );
		Int k = moveFrameNow( now );
		if( k > moveFrames( move, moveLevel ) ) k = moveFrames( move, moveLevel );
		if( k < 1 ) k = 1;
		const Int frame = CLIPS[ clip ].first + k - 1;
		Layer &l = layer[ LAYER_MOVE ];
		const Bool due = layerHold( l, clip, frame, 0 );
		for( Int i = 1; i <= LOOKAHEAD; ++i )
			storeWant( clip, frame + i, i );
		++movePaints;
		if( !due && moveAnchored )
		{
			++moveLate;
			const Int behind = l.clip == clip ? frame - l.frame : k;
			if( behind > moveWorst ) moveWorst = behind;
		}
		if( l.clip == clip )
		{
			layerDraw( l, opacity );
			moveShown = l.frame;
			drewSomething = TRUE;
		}
		else if( move == MMB_MOVE_MIRROR_TO_CHALLENGE || move == MMB_MOVE_EXIT_LEVEL )
		{
			// the levels stay up until move 3's or the level's exit's first frame is in
			if( iq )
				paintLevelsIQ( now, opacity, NULL );
			else
				paintLevels( now, opacity );
			drewSomething = TRUE;
		}
		// move 2's levels and the moves of the panel it lands on, ahead
		if( move == 2 && iq )
		{
			for( Int i = 0; i < 8; ++i )
				storeWant( CLIP_IQ_ARROWS_Q12, CLIPS[ CLIP_IQ_ARROWS_Q12 ].first + i, 40 + i );
			storeWant( CLIP_IQ_SHIELD_L1, 1, 40 );
		}
		else if( move == 2 )
		{
			for( Int i = 0; i < 8; ++i )
			{
				storeWant( CLIP_LOOP_Q1, CLIPS[ CLIP_LOOP_Q1 ].first + i, 40 + i );
				storeWant( CLIP_LOOP_Q2, CLIPS[ CLIP_LOOP_Q2 ].first + i, 40 + i );
			}
			storeWant( CLIP_SHIELDS, SHIELD_FRAME[ 1 ], 40 );
		}
	}
	else if( phase == PHASE_LEVELS )
	{
		levelsWhole = iq ? paintLevelsIQ( now, opacity, NULL ) : paintLevels( now, opacity );
		drewSomething = TRUE;
	}
	else if( leaveFrom < 0.0 && menuUp && !gone )
	{
		// the panel that is up: the first frames of the moves it can start, ahead of the click
		if( windowShowing( soloPanel ) )
			for( Int i = 0; i < LOOKAHEAD; ++i )
				storeWant( CLIP_MOVE1, 1 + i, 100 + i );
		if( windowShowing( difficultyPanel ) && windowShowing( mirrorButton ) )
			for( Int i = 0; i < LOOKAHEAD; ++i )
			{
				storeWant( CLIP_MOVE2, 1 + i, 100 + i );
				storeWant( CLIP_MOVE4, 1 + i, 100 + i );
				storeWant( CLIP_EXIT_CHALLENGE, CLIPS[ CLIP_EXIT_CHALLENGE ].first + i, 100 + i );
			}
	}

	// (G46) the menu's own Challenge pictures, as the badge's frames, while the menu is up (drawn where the menu draws
	// its own: MirrorMadnessBadge_drawsWindow); once in, their layers keep them without the store
	if( menuUp )
		for( Int i = 0; i < STILLS; ++i )
		{
			Layer &l = layer[ LAYER_STILL + i ];
			if( l.clip != STILL[ i ].clip || l.frame != STILL[ i ].frame )
				layerHold( l, STILL[ i ].clip, STILL[ i ].frame, 0 );
		}

	storeTrim();
	if( s->warming && !warmReported && s->warmNext >= s->warm.size() && s->busyWorkers == 0 )
	{
		warmReported = TRUE;
		DEBUG_LOG(( "MM BADGE: %d of the pictures' small files made (%.0f MB), %d not written\n", (Int)s->built, (double)(unsigned long long)s->smallBytes / 1048576.0, (Int)s->unwritten ));
		DEBUG_LOG(( "MM BADGE: the badge's pictures are up to date %.1f s after the menu came up (made from their PNGs so far %d, "
			"found right %d)\n", now - warmStartedAt, (Int)s->built, (Int)s->checked ));
		logBoxes();
	}
	lock.unlock();
	Bool shot = FALSE;

	// the shell test's pictures
	if( testPending )
	{
		Bool match = FALSE;
		switch( testWhat )
		{
			case MMB_TEST_MOVE:
				match = phase == PHASE_MOVE && layer[ LAYER_MOVE ].clip == moveBadgeClip( move, moveLevel ) && moveShown >= testValue;
				break;
			case MMB_TEST_LEVEL:
				if( iq )
					match = phase == PHASE_LEVELS && !move3Asked && quartersStanding() && quartersLevel() == testValue && levelsWhole;
				else
					match = phase == PHASE_LEVELS && step == STEP_NONE && !move3Asked && levelShown == testValue && levelsWhole;
				break;
			case MMB_TEST_OPENING:
				if( iq )
				{
					// (G78) the quarter opening, on its frame (1-23) or later
					const Int n = testValue / 100;
					match = phase == PHASE_LEVELS && ( n == 3 || n == 4 ) && quarter[ n ].state == Q_OPENING
						&& openingIndex( quarterPos( quarter[ n ], now ) ) + 1 >= testValue % 100;
				}
				else
					match = phase == PHASE_LEVELS && ( step == STEP_OPEN || step == STEP_HOLD ) && stepQuarter == testValue / 100
						&& stepShown >= testValue % 100;
				break;
			case MMB_TEST_CLOSING:
				if( iq )
				{
					// (G78) the quarter closing, that many frames into its closing (1-23) or more
					const Int n = testValue / 100;
					match = phase == PHASE_LEVELS && ( n == 3 || n == 4 ) && quarter[ n ].state == Q_CLOSING
						&& OPENING_FRAMES - openingIndex( quarterPos( quarter[ n ], now ) ) >= testValue % 100;
				}
				else
					match = phase == PHASE_LEVELS && step == STEP_CLOSE && stepQuarter == testValue / 100 && stepShown >= testValue % 100;
				break;
			case MMB_TEST_REWIND:
				match = iq && phase == PHASE_LEVELS && ( testValue == 3 || testValue == 4 ) && quarter[ testValue ].state == Q_REWIND;
				break;
			case MMB_TEST_PARTS:
				match = iq && phase == PHASE_LEVELS && partsShown;
				break;
			case MMB_TEST_QUIET:
				match = !drewSomething;
				break;
			case MMB_TEST_LOOP:
				if( iq )
					match = phase == PHASE_LEVELS && !move3Asked && quartersStanding() && quartersLevel() == testValue / 100
						&& levelsLoopShown == testValue % 100 && levelsWhole;
				else
					match = phase == PHASE_LEVELS && step == STEP_NONE && !move3Asked && !exitAsked && levelShown == testValue / 100
						&& levelsLoopShown == testValue % 100 && levelsWhole;
				break;
		}
		if( match )
		{
			TheDisplay->takeScreenShot();
			shot = TRUE;
			testPending = FALSE;
			testTaken = TRUE;
			DEBUG_LOG(( "MM BADGE TEST: picture '%s' (%.1f s after it was asked): phase %d, move %d frame %d (due %d), level %d, "
				"step %d Q%d frame %d, explosion %d frame %d\n", testName, now - testAsked, phase, move, moveShown,
				phase == PHASE_MOVE ? moveFrameNow( now ) : 0, levelShown, step, stepQuarter, stepShown, boomClip,
				layer[ LAYER_BOOM ].frame ));
			if( iq )
				DEBUG_LOG(( "MM BADGE TEST:   (G78) Q3 %d at %.2f, Q4 %d at %.2f, the shield %s (%d %d / %d %d), arrows Q1Q2 loop frame %d, "
					"Q3 %d %d, Q4 %d %d\n", quarter[ 3 ].state, quarterPos( quarter[ 3 ], now ), quarter[ 4 ].state,
					quarterPos( quarter[ 4 ], now ), partsShown ? "in three parts" : "one picture", layer[ LAYER_BASE ].clip,
					layer[ LAYER_BASE ].frame, layer[ LAYER_BASE2 ].clip, layer[ LAYER_BASE2 ].frame, levelsLoopShown,
					layer[ LAYER_Q3 ].clip, layer[ LAYER_Q3 ].frame, layer[ LAYER_Q4 ].clip, layer[ LAYER_Q4 ].frame ));
		}
	}

	// (G46) the shell test's series: a picture on each of its frames of the move, one more a second after its last, and
	// then the game quits if it was asked to (the menu that asked may have gone by then)
	if( seriesCount > 0 && !testPending && !shot )
	{
		if( seriesNext < seriesCount )
		{
			if( phase == PHASE_MOVE && move == seriesMove && ( ( iq && move == MMB_MOVE_EXIT_LEVEL )
				|| layer[ LAYER_MOVE ].clip == moveBadgeClip( move, moveLevel ) ) && moveShown >= seriesFrame[ seriesNext ] )
			{
				TheDisplay->takeScreenShot();
				DEBUG_LOG(( "MM BADGE TEST: picture '%s frame %d': move %d frame %d on the screen (due %d)%s\n", seriesName,
					seriesFrame[ seriesNext ], move, moveShown, CLIPS[ moveBadgeClip( move, moveLevel ) ].first + moveFrameNow( now ) - 1,
					iq && move == MMB_MOVE_EXIT_LEVEL ? " - the table's fly-out" : "" ));
				++seriesNext;
				seriesLastAt = now;
				if( seriesNext >= seriesCount )
					seriesAfterAt = now + 1.0;
			}
			else if( now - seriesLastAt > 30.0 )
			{
				DEBUG_LOG(( "MM BADGE TEST: the series '%s' stopped at its picture %d of %d (nothing for 30 s)\n", seriesName,
					seriesNext + 1, seriesCount ));
				seriesNext = seriesCount;
				seriesAfterAt = now;
			}
		}
		else if( seriesAfterAt >= 0.0 && now >= seriesAfterAt )
		{
			TheDisplay->takeScreenShot();
			DEBUG_LOG(( "MM BADGE TEST: picture '%s, a second after its last'\n", seriesName ));
			seriesCount = 0;
			seriesAfterAt = -1.0;
			MirrorMadnessBadge_testLog( "the end of the series" );
			if( seriesQuit && TheGameEngine != NULL )
			{
				DEBUG_LOG(( "BADGE TOUR: done; quitting\n" ));
				TheGameEngine->setQuitting( TRUE );
			}
		}
	}
}

void MirrorMadnessBadge_testPicture( const char *name, Int what, Int value )
{
	snprintf( testName, sizeof( testName ), "%s", name != NULL ? name : "" );
	testWhat = what;
	testValue = value;
	testPending = TRUE;
	testTaken = FALSE;
	testAsked = clockNow();
	DEBUG_LOG(( "MM BADGE TEST: waiting to take '%s'\n", testName ));
}

Bool MirrorMadnessBadge_testPictureTaken( void )
{
	return testTaken;
}

/// (G46) the cache made (or the badge off): the shell test goes on
Bool MirrorMadnessBadge_testWarm( void )
{
	return !on || warmReported;
}

/// (G46b) the series asked for has all its pictures
Bool MirrorMadnessBadge_testSeriesDone( void )
{
	return seriesCount == 0;
}

void MirrorMadnessBadge_testSeries( const char *name, Int which, const Int *frames, Int count, Bool quitAfter )
{
	snprintf( seriesName, sizeof( seriesName ), "%s", name != NULL ? name : "" );
	seriesMove = which;
	seriesCount = 0;
	for( Int i = 0; i < count && i < 8; ++i )
		seriesFrame[ seriesCount++ ] = frames[ i ];
	seriesNext = 0;
	seriesQuit = quitAfter;
	seriesAfterAt = -1.0;
	seriesLastAt = clockNow();
	DEBUG_LOG(( "MM BADGE TEST: the series '%s': %d pictures of move %d\n", seriesName, seriesCount, seriesMove ));
	if( !on && quitAfter && TheGameEngine != NULL )
	{
		DEBUG_LOG(( "MM BADGE TEST: the badge is off; quitting\n" ));
		TheGameEngine->setQuitting( TRUE );
	}
}

void MirrorMadnessBadge_testLog( const char *when )
{
	if( !on )
	{
		DEBUG_LOG(( "MM BADGE TEST: %s - the badge is off\n", when ));
		return;
	}
	const double now = clockNow();
	DEBUG_LOG(( "MM BADGE TEST: %s - phase %d, move %d frame %d, level %d (wanted %d), step %d, explosion %d; pictures %d made, "
		"%d checked, %d read, %d failed; %d of %d threads busy\n", when, phase, move,
		phase == PHASE_MOVE ? moveFrameNow( now ) : 0, levelShown, levelWanted, step, boomClip, (Int)s->built, (Int)s->checked,
		(Int)s->fromCache, (Int)s->failed, (Int)s->busyWorkers, s->workers ));
	if( iq )
		DEBUG_LOG(( "MM BADGE TEST:   (G78) the independent quarters: Q3 %d, Q4 %d, the level they make %d\n", quarter[ 3 ].state,
			quarter[ 4 ].state, quartersLevel() ));
}

#else	// not Windows: the menu as it was

void MirrorMadnessBadge_menuInit( GameWindow *parentMainMenu ) {}
void MirrorMadnessBadge_menuLeft( void ) {}
Bool MirrorMadnessBadge_startMove( Int which ) { return FALSE; }
Bool MirrorMadnessBadge_startLevelExit( Int level ) { return FALSE; }
Bool MirrorMadnessBadge_busy( void ) { return FALSE; }
Int MirrorMadnessBadge_takeSwap( void ) { return 0; }
void MirrorMadnessBadge_hoverLevel( Int level ) {}
Bool MirrorMadnessBadge_hidesWindow( const GameWindow *window ) { return FALSE; }
Bool MirrorMadnessBadge_quietsWindow( const GameWindow *window ) { return FALSE; }
Bool MirrorMadnessBadge_drawsWindow( GameWindow *window ) { return FALSE; }
Bool MirrorMadnessBadge_drawsWindowAt( GameWindow *window, Int left, Int top, Int right, Int bottom ) { return FALSE; }
void MirrorMadnessBadge_forgetWindow( const GameWindow *window ) {}
void MirrorMadnessBadge_paint( void ) {}
void MirrorMadnessBadge_paintBehind( void ) {}
void MirrorMadnessBadge_testPicture( const char *name, Int what, Int value ) {}
Bool MirrorMadnessBadge_testPictureTaken( void ) { return TRUE; }
void MirrorMadnessBadge_testSeries( const char *name, Int which, const Int *frames, Int count, Bool quitAfter ) {}
Bool MirrorMadnessBadge_testWarm( void ) { return TRUE; }
Bool MirrorMadnessBadge_testSeriesDone( void ) { return TRUE; }
void MirrorMadnessBadge_testLog( const char *when ) {}

#endif
