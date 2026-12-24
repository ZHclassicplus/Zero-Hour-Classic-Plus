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

// FILE: GlassReplay.cpp //////////////////////////////////////////////////////////////////////////
// (2026-12-04) Frosted Glass: the replay bar's glass windows (the Player menu, the Stats window and
// its options, the gear's Options menu and its pages), what the info bubble tells, the Stats window's numbers,
// and the helpers the glass replay bar draws with.  See GlassReplay.h.  Nothing here touches the game: it reads
// the players, and every press goes through InGameUI::runSpectatorAction or the HUD's own settings.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "Common/Energy.h"
#include "Common/MessageStream.h"
#include "Common/Money.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Recorder.h"
#include "Common/Science.h"
#include "Common/ScoreKeeper.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlassPanel.h"
#include "GameClient/GlassSound.h"
#include "GameClient/Image.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Mouse.h"
#include "GameClient/ObserverCamera.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"

#include "GlassReplay.h"

namespace
{

//-------------------------------------------------------------------------------------------------
// Colours
//-------------------------------------------------------------------------------------------------
inline UnsignedInt argb( UnsignedInt a, UnsignedInt r, UnsignedInt g, UnsignedInt b )
{
	return ( a << 24 ) | ( r << 16 ) | ( g << 8 ) | b;
}

/// a colour with its alpha times f
inline UnsignedInt faded( UnsignedInt colour, Real f )
{
	const Real a = (Real)( colour >> 24 ) * f;
	const UnsignedInt na = (UnsignedInt)( a < 0.0f ? 0.0f : ( a > 255.0f ? 255.0f : a + 0.5f ) );
	return ( colour & 0x00FFFFFFu ) | ( na << 24 );
}

/// the round 3 presets' colours that GlassPanel.h does not carry: the glow, the timeline's dots
struct LookExtras
{
	UnsignedInt glow;
	Bool light;
	Bool shadow;
	UnsignedInt swatch;		///< the Glass page's swatch
};
const LookExtras theLookExtras[ GLASS_LOOKS ] =
{
	{ argb( 140, 120, 220, 255 ), FALSE, FALSE, argb( 255, 0x1c, 0x35, 0x50 ) },		// Ice
	{ argb( 89, 255, 255, 255 ),  FALSE, FALSE, argb( 255, 0x3a, 0x3c, 0x40 ) },		// Grey
	{ argb( 140, 120, 220, 255 ), FALSE, TRUE,  argb( 255, 0x9f, 0xc4, 0xde ) },		// Clear
	{ argb( 140, 255, 120, 100 ), FALSE, FALSE, argb( 255, 0x7a, 0x1a, 0x1c ) },		// Red
	{ argb( 140, 120, 170, 255 ), FALSE, FALSE, argb( 255, 0x1a, 0x3a, 0x8a ) },		// Blue
	{ 0,                          TRUE,  FALSE, argb( 255, 0xe8, 0xec, 0xef ) },		// Light
};

//-------------------------------------------------------------------------------------------------
// Writing kept from frame to frame
//-------------------------------------------------------------------------------------------------
struct KeptText
{
	DisplayString *string;
	UnicodeString text;
	GameFont *font;
};
std::map< UnsignedInt, KeptText > theTexts;

DisplayString *keptText( UnsignedInt key, const UnicodeString &text, Real size, Int weight, const GlassUi &ui )
{
	if( TheDisplayStringManager == NULL )
		return NULL;
	GameFont *font = GlassFont_get( size * ui.unit, weight );
	std::map< UnsignedInt, KeptText >::iterator it = theTexts.find( key );
	if( it == theTexts.end() )
	{
		KeptText kept;
		kept.string = TheDisplayStringManager->newDisplayString();
		kept.font = NULL;
		if( kept.string == NULL )
			return NULL;
		it = theTexts.insert( std::make_pair( key, kept ) ).first;
	}
	KeptText &kept = it->second;
	if( kept.font != font )
	{
		kept.string->setFont( font );
		kept.font = font;
	}
	if( kept.text.compare( text ) != 0 )
	{
		kept.string->setText( text );
		kept.text = text;
	}
	return kept.string;
}

void drawString( DisplayString *string, Real x, Real y, UnsignedInt colour, const GlassUi &ui )
{
	const Int ix = REAL_TO_INT_FLOOR( x + 0.5f ), iy = REAL_TO_INT_FLOOR( y + 0.5f );
	// with its soft ring when the glass has less of its dark layer
	if( ui.textShadow != 0 )
		GlassText_draw( string, ix, iy, colour, ui.textShadow, 0, 1 );
	else
		GlassText_draw( string, ix, iy, colour );
}

/// Inter's line box: the ascent is this share of it (0.969 em of 1.21)
const Real BASELINE_SHARE = 0.80f;

/// keys of the kept writing: the area in the top byte, the piece under it
enum
{
	KEY_PLAYERS = 0x01000000, KEY_STATS = 0x02000000, KEY_STATS_OPTIONS = 0x03000000, KEY_OPTIONS = 0x04000000,
	KEY_PAGE = 0x05000000, KEY_TRACKED = 0x06000000
};

/// small capitals spread apart as the pictures' section labels are ("WATCH AS", "STYLE"): letter by letter
Int trackedText( UnsignedInt key, const UnicodeString &text, Real size, Int weight, UnsignedInt colour, Real x, Real y, Real h,
								 Real tracking, const GlassUi &ui )
{
	Real at = x;
	const Int length = text.getLength();
	for( Int i = 0; i < length; ++i )
	{
		UnicodeString letter;
		letter.concat( text.getCharAt( i ) );
		// the area (3 bits), the piece (16 bits), the letter (6 bits): below KEY_TRACKED's own bits
		const UnsignedInt letterKey = KEY_TRACKED | ( ( ( key >> 24 ) & 0x7u ) << 22 ) | ( ( key & 0xFFFFu ) << 6 ) | ( (UnsignedInt)i & 0x3Fu );
		DisplayString *string = keptText( letterKey, letter, size, weight, ui );
		if( string == NULL )
			continue;
		Int w = 0, lh = 0;
		string->getSize( &w, &lh );
		if( letter.compare( u" " ) != 0 )
			drawString( string, at, y + ( h - lh ) * 0.5f, colour, ui );
		at += (Real)w + tracking * size * ui.unit;
	}
	return REAL_TO_INT_FLOOR( at - x );
}

//-------------------------------------------------------------------------------------------------
// The bar's own choices
//-------------------------------------------------------------------------------------------------
enum StatsColumn
{
	COL_PLAYER = 0, COL_GENERAL, COL_APM, COL_INCOME, COL_MONEY, COL_ARMY, COL_KILLS, COL_LOST, COL_POWER, COL_RANK,
	STATS_COLUMNS
};
/// the columns the options can turn off (the player's own column always shows)
const Int STATS_TOGGLES = STATS_COLUMNS - 1;
const WideChar *const STATS_HEADS[ STATS_COLUMNS ] =
{
	u"PLAYER", u"GENERAL", u"APM", u"INCOME/MIN", u"MONEY", u"ARMY", u"KILLS", u"LOST", u"POWER", u"RANK"
};
const Real STATS_WIDTHS[ STATS_COLUMNS ] = { 70, 104, 28, 48, 46, 46, 26, 24, 38, 26 };
const Bool STATS_RIGHT[ STATS_COLUMNS ] = { FALSE, FALSE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, FALSE };
/// the options' words for each column that can be turned off, in the order of the columns
const WideChar *const STATS_TOGGLE_WORDS[ STATS_TOGGLES ] =
{
	u"General's name", u"APM (actions a minute)", u"Income per minute", u"Money", u"Army value", u"Kills", u"Units lost",
	u"Power", u"General rank (stars)"
};
enum { SORT_SEAT = 0, SORT_APM, SORT_MONEY, SORT_ARMY, SORTS };
const WideChar *const SORT_WORDS[ SORTS ] = { u"Seat", u"APM", u"Money", u"Army" };
const char *const SORT_KEYS[ SORTS ] = { "Seat", "APM", "Money", "Army" };

Bool theSettingsRead = FALSE;
Bool theInfoBubble = TRUE;
Bool theGoldLine = TRUE;
Bool theStatsPlaced = FALSE;
Real theStatsFx = 0.0f, theStatsFy = 0.0f;		///< the Stats window's corner, shares of the screen
Bool theStatsLocked = FALSE;
Bool theStatsColumn[ STATS_COLUMNS ] = { TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE, TRUE };
Bool theStatsComputers = TRUE;
Bool theStatsOnlyWatched = FALSE;
Int theStatsSort = SORT_SEAT;

void readSettings( void )
{
	if( theSettingsRead )
		return;
	theSettingsRead = TRUE;
	theInfoBubble = HudLayout_readPreference( "ReplayBarInfoBubble", TRUE );
	theGoldLine = HudLayout_readPreference( "ReplayBarGoldLine", TRUE );
	theStatsPlaced = HudLayout_readPreference( "ReplayStatsPlaced", FALSE );
	const AsciiString at = HudLayout_readPreferenceText( "ReplayStatsAt", "0 0" );
	float fx = 0.0f, fy = 0.0f;
	if( sscanf( at.str(), "%f %f", &fx, &fy ) == 2 )
	{
		theStatsFx = fx;
		theStatsFy = fy;
	}
	else
		theStatsPlaced = FALSE;
	theStatsLocked = HudLayout_readPreference( "ReplayStatsLocked", FALSE );
	const AsciiString columns = HudLayout_readPreferenceText( "ReplayStatsColumns", "1111111111" );
	for( Int c = 0; c < STATS_COLUMNS; ++c )
		theStatsColumn[ c ] = c == COL_PLAYER || c >= columns.getLength() || columns.getCharAt( c ) != '0';
	theStatsComputers = HudLayout_readPreference( "ReplayStatsComputers", TRUE );
	theStatsOnlyWatched = HudLayout_readPreference( "ReplayStatsOnlyWatched", FALSE );
	const AsciiString sort = HudLayout_readPreferenceText( "ReplayStatsSort", "Seat" );
	theStatsSort = SORT_SEAT;
	for( Int s = 0; s < SORTS; ++s )
		if( sort.compareNoCase( SORT_KEYS[ s ] ) == 0 )
			theStatsSort = s;
}

void writeColumns( void )
{
	char text[ STATS_COLUMNS + 1 ];
	for( Int c = 0; c < STATS_COLUMNS; ++c )
		text[ c ] = theStatsColumn[ c ] ? '1' : '0';
	text[ STATS_COLUMNS ] = 0;
	HudLayout_writePreferenceText( "ReplayStatsColumns", text );
}

void writeStatsPlace( void )
{
	char text[ 64 ];
	sprintf( text, "%.4f %.4f", theStatsFx, theStatsFy );
	HudLayout_writePreferenceText( "ReplayStatsAt", text );
	HudLayout_writePreference( "ReplayStatsPlaced", theStatsPlaced );
}

/// the look and the bend are the bar's layout's: saved with it at once unless Edit Mode has changes of its own open
void keepLayoutChoice( void )
{
	if( !HudEditMode_isOn() )
		HudLayout_save();
}

//-------------------------------------------------------------------------------------------------
// Players
//-------------------------------------------------------------------------------------------------
/** A lobby seat, player0 onward and not an observer (InGameUI's isObserverSeat): outside a multiplayer
	* match the playable sides stand in. */
Bool isSeat( const Player *player )
{
	if( player == NULL )
		return FALSE;
	if( !TheRecorder->isMultiplayer() )
		return player->isPlayableSide();
	if( player->isPlayerObserver() )
		return FALSE;
	// (G198) the names' keys once: they were written out and looked up for every player on every picture, two thousand times with 64
	static NameKeyType s_seatKeys[ MAX_GAME_SLOTS ];
	static Bool s_seatKeysKnown = FALSE;
	if( !s_seatKeysKnown )
	{
		for( Int slot = 0; slot < MAX_GAME_SLOTS; slot++ )
		{
			AsciiString name;
			name.format( "player%d", slot );
			s_seatKeys[ slot ] = TheNameKeyGenerator->nameToKey( name );
		}
		s_seatKeysKnown = TRUE;
	}
	for( Int slot = 0; slot < MAX_GAME_SLOTS; slot++ )
		if( s_seatKeys[ slot ] == player->getPlayerNameKey() )
			return TRUE;
	return FALSE;
}

void seats( std::vector< Player * > &out )
{
	out.clear();
	if( ThePlayerList == NULL )
		return;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		if( isSeat( player ) )
			out.push_back( player );
	}
}

UnicodeString generalName( const Player *player )
{
	const PlayerTemplate *t = player ? player->getPlayerTemplate() : NULL;
	return t ? t->getDisplayName() : UnicodeString::TheEmptyString;
}

/// "USA", "China", "GLA" from the general's side
UnicodeString sideName( const Player *player )
{
	const PlayerTemplate *t = player ? player->getPlayerTemplate() : NULL;
	if( t == NULL )
		return UnicodeString::TheEmptyString;
	const AsciiString side = t->getSide();
	if( side.startsWithNoCase( "America" ) )
		return UnicodeString( u"USA" );
	if( side.startsWithNoCase( "China" ) || side.startsWithNoCase( "Boss" ) )
		return UnicodeString( u"China" );
	if( side.startsWithNoCase( "GLA" ) )
		return UnicodeString( u"GLA" );
	UnicodeString words;
	words.translate( side );
	return words;
}

UnicodeString playerName( Player *player )
{
	return player ? player->getPlayerDisplayName() : UnicodeString::TheEmptyString;
}

/// "12,450"
UnicodeString grouped( Int value )
{
	char digits[ 32 ];
	sprintf( digits, "%d", value < 0 ? -value : value );
	std::string out;
	const Int n = (Int)strlen( digits );
	for( Int i = 0; i < n; ++i )
	{
		if( i > 0 && ( n - i ) % 3 == 0 )
			out += ',';
		out += digits[ i ];
	}
	UnicodeString words;
	AsciiString ascii( out.c_str() );
	words.translate( ascii );
	if( value < 0 )
	{
		UnicodeString minus( u"\u2212" );
		minus.concat( words );
		return minus;
	}
	return words;
}

UnicodeString money( Int value )
{
	UnicodeString words( u"$" );
	words.concat( grouped( value ) );
	return words;
}

//-------------------------------------------------------------------------------------------------
// APM: the orders each player gave, frame by frame (a frame counted again after a jump back is counted afresh)
//-------------------------------------------------------------------------------------------------
std::map< UnsignedInt, std::vector< UnsignedShort > > theOrders;		///< frame -> orders by player index
UnsignedInt theOrdersFrame = 0xFFFFFFFFu;

Bool isOrder( Int type )
{
	if( type <= GameMessage::MSG_BEGIN_NETWORK_MESSAGES || type >= GameMessage::MSG_END_NETWORK_MESSAGES )
		return FALSE;
	switch( type )
	{
		case GameMessage::MSG_SET_REPLAY_CAMERA:
		case GameMessage::MSG_LOGIC_CRC:
		case GameMessage::MSG_CLEAR_INGAME_POPUP_MESSAGE:
		case GameMessage::MSG_QUEUE_NEXT_ORDER:
		case GameMessage::MSG_SELF_DESTRUCT:
		case GameMessage::MSG_TAKE_COMMAND:
			return FALSE;
		default:
			return TRUE;
	}
}

/// orders a minute from the start to now, -1 when none were counted for anybody
Int apmOf( const Player *player, UnsignedInt now )
{
	if( theOrders.empty() || player == NULL || now == 0 )
		return -1;
	const Int index = (Int)player->getPlayerIndex();
	Int total = 0;
	for( std::map< UnsignedInt, std::vector< UnsignedShort > >::const_iterator it = theOrders.begin();
			 it != theOrders.end() && it->first <= now; ++it )
		if( index >= 0 && index < (Int)it->second.size() )
			total += it->second[ index ];
	const Real minutes = (Real)now / ( LOGICFRAMES_PER_SECOND * 60.0f );
	return minutes > 0.0f ? REAL_TO_INT_FLOOR( total / minutes + 0.5f ) : -1;
}

//-------------------------------------------------------------------------------------------------
// What each player has lost and bought, kept every few seconds of the replay (the info bubble)
//-------------------------------------------------------------------------------------------------
const UnsignedInt SAMPLE_FRAMES = 2 * LOGICFRAMES_PER_SECOND;

struct PlayerSample
{
	Int units;					///< units lost so far
	Int buildings;			///< buildings lost so far
	Bool active;
	std::vector< Bool > owned;	///< the general's powers, in the order theScienceLists keeps them
};
struct Sample
{
	UnsignedInt frame;
	std::vector< PlayerSample > players;		///< by seat, in the order seats() gives
};
std::map< UnsignedInt, Sample > theSamples;		///< by frame / SAMPLE_FRAMES
std::map< const PlayerTemplate *, std::vector< ScienceType > > theScienceLists;

const std::vector< ScienceType > &scienceList( const Player *player )
{
	static const std::vector< ScienceType > none;
	const PlayerTemplate *t = player ? player->getPlayerTemplate() : NULL;
	if( t == NULL || TheControlBar == NULL )
		return none;
	std::map< const PlayerTemplate *, std::vector< ScienceType > >::iterator it = theScienceLists.find( t );
	if( it != theScienceLists.end() )
		return it->second;
	std::vector< ScienceType > &list = theScienceLists[ t ];
	const AsciiString sets[ 3 ] = { t->getPurchaseScienceCommandSetRank1(), t->getPurchaseScienceCommandSetRank3(),
																	t->getPurchaseScienceCommandSetRank8() };
	for( Int s = 0; s < 3; ++s )
	{
		const CommandSet *set = sets[ s ].isEmpty() ? NULL : TheControlBar->findCommandSet( sets[ s ] );
		if( set == NULL )
			continue;
		for( Int i = 0; i < MAX_COMMANDS_PER_SET; ++i )
		{
			const CommandButton *button = set->getCommandButton( i );
			if( button == NULL )
				continue;
			const ScienceVec &sciences = button->getScienceVec();
			for( size_t k = 0; k < sciences.size(); ++k )
				if( std::find( list.begin(), list.end(), sciences[ k ] ) == list.end() )
					list.push_back( sciences[ k ] );
		}
	}
	return list;
}

Bool takeSample( UnsignedInt frame, Sample &out )
{
	std::vector< Player * > players;
	seats( players );
	out.frame = frame;
	out.players.clear();
	for( size_t i = 0; i < players.size(); ++i )
	{
		Player *player = players[ i ];
		PlayerSample s;
		ScoreKeeper *score = player->getScoreKeeper();
		s.units = score ? score->getTotalUnitsLost() : 0;
		s.buildings = score ? score->getTotalBuildingsLost() : 0;
		s.active = player->isPlayerActive();
		const std::vector< ScienceType > &list = scienceList( player );
		s.owned.resize( list.size() );
		for( size_t k = 0; k < list.size(); ++k )
			s.owned[ k ] = player->hasScience( list[ k ] );
		out.players.push_back( s );
	}
	return !out.players.empty();
}

/// the sample at the first step at or after 'frame' (NULL for none)
const Sample *sampleAt( UnsignedInt frame )
{
	std::map< UnsignedInt, Sample >::const_iterator it = theSamples.lower_bound( ( frame + SAMPLE_FRAMES - 1 ) / SAMPLE_FRAMES );
	if( it == theSamples.end() )
		return NULL;
	// no more than a step and a half late: one further on is someone else's half minute
	if( it->second.frame > frame + SAMPLE_FRAMES + SAMPLE_FRAMES / 2 )
		return NULL;
	return &it->second;
}

//-------------------------------------------------------------------------------------------------
// The windows
//-------------------------------------------------------------------------------------------------
enum Page { PAGE_NONE = 0, PAGE_GLASS, PAGE_SOUNDS, PAGE_KEYS, PAGE_SOUND_LIST };

/// the Sounds page's parts of the interface, and the list of sounds one of them opens
const Int PAGE_SLOTS[ 2 ] = { GLASS_SLOT_REPLAY_BAR, GLASS_SLOT_TAKE_COMMAND };
const Real PAGE_SLOT_Y[ 2 ] = { 76, 124 };
Int theListSlot = GLASS_SLOT_REPLAY_BAR;	///< the part the list picks a sound for
Int theListScroll = 0;										///< the list's first row shown
Bool theVolumeDragging = FALSE;						///< the volume's knob held
Real theVolumeX0 = 0.0f, theVolumeX1 = 0.0f;	///< the volume's track, pixels, as the page last drew it
Int theShareDragging = 0;									///< the Glass page's knob held: 1 the Dark layer's, 2 the Frost's;
																					///< (2026-12-05 G10c) 3 the Dark edge's, 4 the Frost edge's
Real theShareX0 = 0.0f, theShareX1 = 0.0f;		///< ...their tracks, pixels, as the page last drew them
const Real LIST_TOP = 32, LIST_ROW = 18, LIST_FOOT = 36;

GameWindow *theWindow[ GLASS_REPLAY_WINDOWS ] = { NULL };
Bool theOpen[ GLASS_REPLAY_WINDOWS ] = { FALSE };
IRegion2D theRect[ GLASS_REPLAY_WINDOWS ];
Int thePage = PAGE_NONE;
Real theUnit = 1.0f;
IRegion2D theBar, thePlayerPill, theGearPlace;
Bool theBarKnown = FALSE;
MouseButtonState thePreviousLeft = MBS_Up;
Bool theStatsDragging = FALSE;
ICoord2D theStatsGrab = { 0, 0 };

/// a place a press does something, found by the window's last picture
struct Spot
{
	IRegion2D rect;
	Int id;
};
std::vector< Spot > theSpots[ GLASS_REPLAY_WINDOWS ];

/// the spots' ids
enum
{
	SPOT_NONE = -1,
	// the Player menu: the observer, then each seat
	SPOT_WATCH_OBSERVER = 0, SPOT_WATCH_PLAYER = 1,			// + the seat's number
	// the Stats window
	SPOT_STATS_TITLE = 100, SPOT_STATS_GEAR, SPOT_STATS_CLOSE,
	// the Stats options
	SPOT_SO_CLOSE = 200, SPOT_SO_COLUMN = 210, SPOT_SO_COMPUTERS = 230, SPOT_SO_ONLY_WATCHED, SPOT_SO_LOCK,
	SPOT_SO_SORT = 240,
	// the Options menu
	SPOT_OPT_GLASS = 300, SPOT_OPT_STATS, SPOT_OPT_SOUNDS, SPOT_OPT_BUBBLE, SPOT_OPT_GOLD, SPOT_OPT_KEYS, SPOT_OPT_MOVE,
	SPOT_OPT_RESET,
	// the pages
	SPOT_PAGE_BACK = 400, SPOT_PAGE_LOOK = 410, SPOT_PAGE_BEND = 420, SPOT_PAGE_VOLUME = 440, SPOT_PAGE_SLOT_ON = 450,
	SPOT_PAGE_SLOT_SOUND = 460, SPOT_PAGE_DARK = 470, SPOT_PAGE_FROST = 471,
	SPOT_PAGE_VOLUME_VALUE = 441, SPOT_PAGE_DARK_VALUE = 472, SPOT_PAGE_FROST_VALUE = 473,		///< (2026-12-04) their percents, typed
	SPOT_PAGE_DARK_EDGE = 474, SPOT_PAGE_FROST_EDGE = 475,		///< (2026-12-05 G10c) the edges' slides
	SPOT_PAGE_DARK_EDGE_VALUE = 476, SPOT_PAGE_FROST_EDGE_VALUE = 477,		///< ...and their percents, typed
	SPOT_PAGE_LIST_ROW = 1000		// + the sound's place in the library
};

Int windowWhich( GameWindow *window )
{
	for( Int w = 0; w < GLASS_REPLAY_WINDOWS; ++w )
		if( theWindow[ w ] == window && window != NULL )
			return w;
	return -1;
}

Bool pointerAt( Int *x, Int *y )
{
	if( TheMouse == NULL )
		return FALSE;
	const MouseIO *io = TheMouse->getMouseStatus();
	if( io == NULL )
		return FALSE;
	*x = io->pos.x;
	*y = io->pos.y;
	return TRUE;
}

Bool holds( const IRegion2D &r, Int x, Int y )
{
	return x >= r.lo.x && x < r.hi.x && y >= r.lo.y && y < r.hi.y;
}

IRegion2D region( Real x0, Real y0, Real x1, Real y1 )
{
	IRegion2D r;
	r.lo.x = REAL_TO_INT_FLOOR( x0 );
	r.lo.y = REAL_TO_INT_FLOOR( y0 );
	r.hi.x = REAL_TO_INT_CEIL( x1 );
	r.hi.y = REAL_TO_INT_CEIL( y1 );
	return r;
}

void addSpot( Int which, Real x0, Real y0, Real x1, Real y1, Int id )
{
	Spot spot;
	spot.rect = region( x0, y0, x1, y1 );
	spot.id = id;
	theSpots[ which ].push_back( spot );
}

/// the spot under the pointer in this window's last picture (the window must be the one the pointer is over)
Int spotUnderPointer( Int which )
{
	Int x = 0, y = 0;
	if( !pointerAt( &x, &y ) || !holds( theRect[ which ], x, y ) )
		return SPOT_NONE;
	for( size_t i = theSpots[ which ].size(); i-- > 0; )
		if( holds( theSpots[ which ][ i ].rect, x, y ) )
			return theSpots[ which ][ i ].id;
	return SPOT_NONE;
}

Bool pointerOver( Int which )
{
	Int x = 0, y = 0;
	return theOpen[ which ] && pointerAt( &x, &y ) && holds( theRect[ which ], x, y );
}

//-------------------------------------------------------------------------------------------------
// Sizes, in units
//-------------------------------------------------------------------------------------------------
const Real PM_W = 208, PM_ROW = 15, PM_TOP = 22, PM_FOOT = 4;
const Real OM_W = 232, OM_H = 254;
const Real PG_W = 268, PG_H = 254;
/// the Glass page is taller than the others (its Dark layer and Frost); its foot stays
/// where theirs is.  (2026-12-05 G10c) two rows taller again for the Dark edge and the Frost edge
const Real PG_H_GLASS = 390;
Real pageHeight( void )
{
	return thePage == PAGE_GLASS ? PG_H_GLASS : PG_H;
}
const Real SO_W = 300, SO_H = 316;
const Real ST_HEAD = 30, ST_ROW = 16.5f, ST_FOOT = 18;

Real playersMenuHeight( Int rows )
{
	return PM_TOP + PM_ROW * rows + PM_FOOT;
}

/// the 64 player build: rows that do not fit above the bar go on in more columns, each 196 units wide
const Real PM_COLUMN = 196;
void playersColumns( Int rows, Int *columns, Int *perColumn )
{
	Real room = ( theUnit > 0.0f ? (Real)theBar.lo.y / theUnit : 0.0f ) - 8 - PM_TOP - PM_FOOT - 6;
	Int fit = (Int)( room / PM_ROW );
	if( fit < 6 )
		fit = 6;
	Int cols = ( rows + fit - 1 ) / fit;
	if( cols < 1 )
		cols = 1;
	*columns = cols;
	*perColumn = ( rows + cols - 1 ) / cols;
}

Real playersMenuWidth( Int columns )
{
	return PM_W + PM_COLUMN * ( columns - 1 );
}

void statsColumns( std::vector< Int > &cols )
{
	cols.clear();
	for( Int c = 0; c < STATS_COLUMNS; ++c )
		if( theStatsColumn[ c ] )
			cols.push_back( c );
}

Real statsWidth( void )
{
	std::vector< Int > cols;
	statsColumns( cols );
	Real w = 22;
	for( size_t i = 0; i < cols.size(); ++i )
		w += STATS_WIDTHS[ cols[ i ] ] + ( cols[ i ] == COL_RANK ? 6 : 2 );
	return ( w + 10 > 300 ? w + 10 : 300 );
}

/// the players the Stats window lists, in its order
void statsPlayers( std::vector< Player * > &out )
{
	seats( out );
	const Player *watched = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
	std::vector< Player * > kept;
	for( size_t i = 0; i < out.size(); ++i )
	{
		Player *p = out[ i ];
		if( !theStatsComputers && p->getPlayerType() == PLAYER_COMPUTER )
			continue;
		if( theStatsOnlyWatched && watched != NULL && p != watched )
			continue;
		kept.push_back( p );
	}
	out.swap( kept );
}

/// the rows that fit on the screen (the 64 player build)
Int statsRowsShown( Int rows )
{
	const Real screen = ( TheDisplay && theUnit > 0.0f ) ? (Real)TheDisplay->getHeight() / theUnit : 864.0f;
	Int fit = (Int)( ( screen - ST_HEAD - 14 - ST_FOOT - 16 ) / ST_ROW );
	if( fit < 4 )
		fit = 4;
	return rows < fit ? rows : fit;
}

Real statsHeight( Int rows )
{
	rows = statsRowsShown( rows );
	return ST_HEAD + 14 + ST_ROW * ( rows > 0 ? rows : 1 ) + ST_FOOT;
}

void clampInto( IRegion2D &r )
{
	if( TheDisplay == NULL )
		return;
	const Int W = TheDisplay->getWidth(), H = TheDisplay->getHeight();
	const Int w = r.hi.x - r.lo.x, h = r.hi.y - r.lo.y;
	Int x = r.lo.x, y = r.lo.y;
	if( x + w > W ) x = W - w;
	if( y + h > H ) y = H - h;
	if( x < 0 ) x = 0;
	if( y < 0 ) y = 0;
	r.lo.x = x;
	r.lo.y = y;
	r.hi.x = x + w;
	r.hi.y = y + h;
}

/// at most 'room' units of writing: cut with an ellipsis when longer (defined with the Stats window)
UnicodeString fitted( UnsignedInt key, const UnicodeString &words, Real size, Int weight, Real room, const GlassUi &ui );

//-------------------------------------------------------------------------------------------------
// Drawing helpers for the windows: units from the window's corner
//-------------------------------------------------------------------------------------------------
struct Frame
{
	Real x, y;		///< the window's corner, pixels
	Real u;				///< a unit, pixels
	Real X( Real units ) const { return x + units * u; }
	Real Y( Real units ) const { return y + units * u; }
	Real L( Real units ) const { return units * u; }
};

void addBox( GlassPanel &panel, const Frame &f, Real x0, Real y0, Real x1, Real y1, Real r )
{
	GlassPanel_addBox( &panel, f.X( x0 ), f.Y( y0 ), f.X( x1 ), f.Y( y1 ), f.L( r ) );
}

void addCircle( GlassPanel &panel, const Frame &f, Real cx, Real cy, Real r )
{
	GlassPanel_addCircle( &panel, f.X( cx ), f.Y( cy ), f.L( r ) );
}

Int text( const Frame &f, UnsignedInt key, const UnicodeString &words, Real size, Int weight, UnsignedInt colour,
					Real x, Real y, Real w, Real h, Int align, const GlassUi &ui )
{
	return GlassUi_text( key, words, size, weight, colour, f.X( x ), f.Y( y ), f.L( w ), f.L( h ), align, ui );
}

/// a section label: small capitals spread apart (the pictures' letter-spacing .14em)
void label( const Frame &f, UnsignedInt key, const UnicodeString &words, Real x, Real y, Real h, const GlassUi &ui, Real size = 6.2f )
{
	trackedText( key, words, size, 700, ui.sub, f.X( x ), f.Y( y ), f.L( h ), 0.14f, ui );
}

/// two sizes on one baseline: the bold title and its quieter tail (the windows' headings)
void heading( const Frame &f, UnsignedInt key, const UnicodeString &title, const UnicodeString &tail, Real size, Real tailSize,
							Real x, Real y, Real h, Real gap, const GlassUi &ui )
{
	// the larger line's box centred in the box: its baseline
	const Real lineBox = size * 1.21f;
	const Real top = y + ( h - lineBox ) * 0.5f;
	const Real baseline = f.Y( top ) + f.L( size ) * 0.969f;
	const Int w = GlassUi_textOnBaseline( key, title, size, 700, ui.ink, f.X( x ), baseline, ui );
	if( !tail.isEmpty() )
		GlassUi_textOnBaseline( key + 1, tail, tailSize, 500, ui.sub, f.X( x ) + w + f.L( gap ), baseline, ui );
}

//-------------------------------------------------------------------------------------------------
// The Player menu (round 2): watch as the observer or as any player
//-------------------------------------------------------------------------------------------------
void watchAs( Player *player )
{
	if( TheInGameUI == NULL )
		return;
	if( player == NULL )
	{
		TheInGameUI->runSpectatorAction( "follow:none" );
		TheInGameUI->runSpectatorAction( "camera:free" );
		if( TheObserverCamera.isFogOn() )
			TheInGameUI->runSpectatorAction( "fog" );
		return;
	}
	TheInGameUI->runSpectatorAction( "follow:" + std::to_string( (Int)player->getPlayerIndex() ) );
	TheInGameUI->runSpectatorAction( "camera:player" );
	if( !TheObserverCamera.isFogOn() )
		TheInGameUI->runSpectatorAction( "fog" );
}

void drawPlayers( const GlassUi &ui )
{
	const Int which = GLASS_REPLAY_PLAYERS;
	std::vector< Player * > players;
	seats( players );
	const Int rows = 1 + (Int)players.size();
	Frame f = { (Real)theRect[ which ].lo.x, (Real)theRect[ which ].lo.y, ui.unit };
	Int columns = 1, perColumn = rows;
	playersColumns( rows, &columns, &perColumn );
	const Real H = playersMenuHeight( perColumn );
	const Real menuW = playersMenuWidth( columns );
	const Int hot = spotUnderPointer( which );
	const Player *watched = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
	Int lit = 0;
	for( size_t i = 0; i < players.size(); ++i )
		if( players[ i ] == watched )
			lit = 1 + (Int)i;

	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_MENU, ui.look );
	addBox( slab, f, 0, 0, menuW, H, 16 );
	slab.gold = GlassReplay_goldLine() && pointerOver( which );
	TheDisplay->drawGlass( slab );
	GlassPanel on, ctrl;
	GlassPanel_init( &on, GLASS_ON, ui.look );
	GlassPanel_init( &ctrl, GLASS_BUTTON, ui.look );
	for( Int i = 0; i < rows; ++i )
	{
		const Real x = PM_COLUMN * ( i / perColumn );
		const Real y = PM_TOP + PM_ROW * ( i % perColumn );
		if( i == lit )
			addBox( on, f, x + 6, y - 1, x + PM_W - 6, y + 13, 7 );
		else if( hot == SPOT_WATCH_OBSERVER + i )
			addBox( ctrl, f, x + 6, y - 1, x + PM_W - 6, y + 13, 7 );
	}
	if( ctrl.shapes > 0 )
		TheDisplay->drawGlass( ctrl );
	if( on.shapes > 0 )
		TheDisplay->drawGlass( on );

	theSpots[ which ].clear();
	label( f, KEY_PLAYERS | 1, UnicodeString( u"WATCH AS" ), 12, 6, 12, ui, 6.6f );
	for( Int i = 0; i < rows; ++i )
	{
		const Real x = PM_COLUMN * ( i / perColumn );
		const Real y = PM_TOP + PM_ROW * ( i % perColumn );
		Player *player = i == 0 ? NULL : players[ i - 1 ];
		addSpot( which, f.X( x + 6 ), f.Y( y - 1 ), f.X( x + PM_W - 6 ), f.Y( y + 13 ), SPOT_WATCH_OBSERVER + i );
		Real nameX = 0;
		if( player == NULL )
		{
			GlassUi_iconAt( "ReplayEye", f.X( x + 16 ), f.Y( y + 6 ), f.L( 8 ), f.L( 8 * 6.2f / 10.5f ), ui.ink );
			nameX = x + 25;
		}
		else
		{
			GlassUi_disc( f.X( x + 15 ), f.Y( y + 6 ), f.L( 3.5f ), argb( 115, 0, 0, 0 ) );
			GlassUi_disc( f.X( x + 15 ), f.Y( y + 6 ), f.L( 3.0f ), 0xFF000000u | ( (UnsignedInt)player->getPlayerColor() & 0x00FFFFFFu ) );
			nameX = x + 23;
		}
		const Bool bold = player == NULL || player->getPlayerType() == PLAYER_HUMAN;
		const UnicodeString right = player == NULL ? UnicodeString( u"whole map, no fog" ) : generalName( player );
		const Int rightW = GlassUi_textWidth( KEY_PLAYERS | ( 0x200 + i ), right, 7.6f, 500, ui );
		// the name has what the general's name leaves of the row, cut short when it needs more
		const Real nameRoom = ( x + PM_W - 12 ) - nameX - (Real)rightW / ui.unit - 6;
		const UnicodeString name = player == NULL ? UnicodeString( u"Observer" ) :
			fitted( KEY_PLAYERS | ( 0x100 + i ), playerName( player ), 8.6f, bold ? 700 : 600, nameRoom > 30 ? nameRoom : 30, ui );
		text( f, KEY_PLAYERS | ( 0x100 + i ), name, 8.6f, bold ? 700 : 600, ui.ink, nameX, y - 1, 120, 14, GLASS_ALIGN_LEFT, ui );
		text( f, KEY_PLAYERS | ( 0x200 + i ), right, 7.6f, 500, ui.sub, nameX, y - 1, x + PM_W - 12 - nameX, 14, GLASS_ALIGN_RIGHT, ui );
		if( i == 0 )
			GlassUi_rule( f.X( 14 ), f.Y( y + 14.4f ), f.L( 180 ), ( f.L( 0.5f ) < 1.0f ? 1.0f : f.L( 0.5f ) ), faded( ui.ink, 0.25f ) );
	}
}

void pressPlayers( Int spot )
{
	if( spot < SPOT_WATCH_OBSERVER || spot >= SPOT_STATS_TITLE )
		return;
	std::vector< Player * > players;
	seats( players );
	const Int i = spot - SPOT_WATCH_OBSERVER;
	if( i > (Int)players.size() )
		return;
	GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
	watchAs( i == 0 ? NULL : players[ i - 1 ] );
	theOpen[ GLASS_REPLAY_PLAYERS ] = FALSE;
}

//-------------------------------------------------------------------------------------------------
// The Stats window (round 3)
//-------------------------------------------------------------------------------------------------
struct StatsRow
{
	Player *player;
	Int apm, income, cash, army, kills, lost, rank, made, used;
	Bool unlimited;
};

void addArmy( Object *obj, void *userData )
{
	StatsRow *row = (StatsRow *)userData;
	if( obj->isEffectivelyDead() || obj->isKindOf( KINDOF_STRUCTURE ) )
		return;
	row->army += obj->getTemplate()->calcCostToBuild( row->player );
}

Int theStatsVersion = 0;		///< raised by every change of the Stats window's options

void gatherStats( std::vector< StatsRow > &rows )
{
	// gathered again a few times a second of the game (every object each player owns is walked for the army)
	static std::vector< StatsRow > kept;
	static UnsignedInt keptFrame = 0xFFFFFFFFu;
	static Int keptVersion = -1;
	static const Player *keptWatched = NULL;
	const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	const Player *watchedNow = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
	if( keptFrame != 0xFFFFFFFFu && frame >= keptFrame && frame < keptFrame + LOGICFRAMES_PER_SECOND / 4
			&& keptVersion == theStatsVersion && keptWatched == watchedNow )
	{
		rows = kept;
		return;
	}
	std::vector< Player * > players;
	statsPlayers( players );
	rows.clear();
	for( size_t i = 0; i < players.size(); ++i )
	{
		Player *player = players[ i ];
		StatsRow row;
		row.player = player;
		ScoreKeeper *score = player->getScoreKeeper();
		row.apm = apmOf( player, frame );
		row.cash = (Int)player->getMoney()->countMoney();
		row.unlimited = player->getMoney()->isUnlimited();
		row.income = frame > 0 && score ? (Int)( (Int64)score->getTotalMoneyEarned() * ( LOGICFRAMES_PER_SECOND * 60 ) / frame ) : 0;
		row.army = 0;
		player->iterateObjects( addArmy, &row );
		row.kills = score ? score->getTotalUnitsDestroyed() + score->getTotalBuildingsDestroyed() : 0;
		row.lost = score ? score->getTotalUnitsLost() + score->getTotalBuildingsLost() : 0;
		row.rank = player->getRankLevel();
		row.made = player->getEnergy()->getProduction();
		row.used = player->getEnergy()->getConsumption();
		rows.push_back( row );
	}
	switch( theStatsSort )
	{
		case SORT_APM:
			std::stable_sort( rows.begin(), rows.end(), []( const StatsRow &a, const StatsRow &b ) { return a.apm > b.apm; } );
			break;
		case SORT_MONEY:
			std::stable_sort( rows.begin(), rows.end(), []( const StatsRow &a, const StatsRow &b ) { return a.cash > b.cash; } );
			break;
		case SORT_ARMY:
			std::stable_sort( rows.begin(), rows.end(), []( const StatsRow &a, const StatsRow &b ) { return a.army > b.army; } );
			break;
		default:
			break;
	}
	kept = rows;
	keptFrame = frame;
	keptVersion = theStatsVersion;
	keptWatched = watchedNow;
}

/// at most 'room' units of writing: cut with an ellipsis when longer
UnicodeString fitted( UnsignedInt key, const UnicodeString &words, Real size, Int weight, Real room, const GlassUi &ui )
{
	key |= 0x8000;		// measured under a key of its own: the kept writing is laid out once
	if( GlassUi_textWidth( key, words, size, weight, ui ) <= room * ui.unit )
		return words;
	UnicodeString cut = words;
	while( cut.getLength() > 1 )
	{
		cut.removeLastChar();
		UnicodeString tried = cut;
		tried.concat( u"\u2026" );
		if( GlassUi_textWidth( key, tried, size, weight, ui ) <= room * ui.unit )
			return tried;
	}
	return cut;
}

void drawStats( const GlassUi &ui )
{
	const Int which = GLASS_REPLAY_STATS;
	std::vector< StatsRow > rows;
	gatherStats( rows );
	std::vector< Int > cols;
	statsColumns( cols );
	const Real W = statsWidth();
	const Real H = statsHeight( (Int)rows.size() );
	Frame f = { (Real)theRect[ which ].lo.x, (Real)theRect[ which ].lo.y, ui.unit };
	const Player *watched = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;

	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_MENU, ui.look );
	addBox( slab, f, 0, 0, W, H, 18 );
	slab.gold = GlassReplay_goldLine() && pointerOver( which );
	TheDisplay->drawGlass( slab );
	GlassPanel ctrl, on;
	GlassPanel_init( &ctrl, GLASS_BUTTON, ui.look );
	GlassPanel_init( &on, GLASS_ON, ui.look );
	addCircle( theOpen[ GLASS_REPLAY_STATS_OPTIONS ] ? on : ctrl, f, W - 46, 14, 9 );
	addCircle( ctrl, f, W - 22, 14, 9 );
	TheDisplay->drawGlass( ctrl );
	if( on.shapes > 0 )
		TheDisplay->drawGlass( on );

	theSpots[ which ].clear();
	addSpot( which, f.X( 0 ), f.Y( 0 ), f.X( W - 58 ), f.Y( 27 ), SPOT_STATS_TITLE );
	addSpot( which, f.X( W - 55 ), f.Y( 5 ), f.X( W - 37 ), f.Y( 23 ), SPOT_STATS_GEAR );
	addSpot( which, f.X( W - 31 ), f.Y( 5 ), f.X( W - 13 ), f.Y( 23 ), SPOT_STATS_CLOSE );

	GlassUi_iconAt( "ReplayGrip", f.X( 12.75f ), f.Y( 14 ), f.L( 5.5f ), f.L( 8.8f ), ui.sub );
	const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	const Int seconds = (Int)( frame / LOGICFRAMES_PER_SECOND );
	UnicodeString tail;
	if( seconds >= 3600 )
		tail.format( u"live at %d:%02d:%02d \u00B7 %s", seconds / 3600, seconds / 60 % 60, seconds % 60, theStatsLocked ? u"locked" : u"drag here to move" );
	else
		tail.format( u"live at %d:%02d \u00B7 %s", seconds / 60, seconds % 60, theStatsLocked ? u"locked" : u"drag here to move" );
	heading( f, KEY_STATS | 1, UnicodeString( u"Stats" ), tail, 12, 7.4f, 20, 4, 20, 6, ui );
	GlassUi_iconAt( "ReplayGear", f.X( W - 46 ), f.Y( 14 ), f.L( 10 ), f.L( 10 ), ui.ink );
	GlassUi_iconAt( "ReplayClose", f.X( W - 22 ), f.Y( 14 ), f.L( 8 ), f.L( 8 ), ui.ink );

	// the column heads
	Real colX[ STATS_COLUMNS ];
	{
		Real x = 22;
		for( size_t i = 0; i < cols.size(); ++i )
		{
			if( cols[ i ] == COL_RANK )
				x += 4;
			colX[ cols[ i ] ] = x;
			x += STATS_WIDTHS[ cols[ i ] ] + 2;
		}
	}
	const Real hy = ST_HEAD;
	for( size_t i = 0; i < cols.size(); ++i )
	{
		const Int c = cols[ i ];
		const Real w = STATS_WIDTHS[ c ];
		const UnicodeString head( STATS_HEADS[ c ] );
		const Int tw = GlassUi_textWidth( KEY_STATS | ( 0x10 + c ), head, 5.6f, 700, ui );
		// letter-spacing .06em: a little room between the letters, as the picture
		const Real spread = 0.06f * 5.6f * ( head.getLength() - 1 );
		const Real start = STATS_RIGHT[ c ] ? colX[ c ] + w - (Real)tw / ui.unit - spread : colX[ c ];
		trackedText( KEY_STATS | ( 0x10 + c ), head, 5.6f, 700, ui.sub, f.X( start ), f.Y( hy ), f.L( 9 ), 0.06f, ui );
	}
	GlassUi_rule( f.X( 10 ), f.Y( hy + 11 ), f.L( W - 20 ), ( f.L( 0.5f ) < 1.0f ? 1.0f : f.L( 0.5f ) ), faded( ui.ink, 0.25f ) );

	const size_t shown = (size_t)statsRowsShown( (Int)rows.size() );
	for( size_t r = 0; r < shown; ++r )
	{
		const StatsRow &row = rows[ r ];
		const Real y = hy + 14 + ST_ROW * r;
		// the player watched, picked out as the picture's first row is
		if( row.player == watched )
			GlassUi_pill( f.X( 6 ), f.Y( y - 1 ), f.X( W - 6 ), f.Y( y + 14.5f ), ui.light ? argb( 26, 0, 0, 0 ) : argb( 18, 255, 255, 255 ) );
		GlassUi_disc( f.X( 15 ), f.Y( y + 7 ), f.L( 3.5f ), argb( 128, 0, 0, 0 ) );
		GlassUi_disc( f.X( 15 ), f.Y( y + 7 ), f.L( 3.0f ), 0xFF000000u | ( (UnsignedInt)row.player->getPlayerColor() & 0x00FFFFFFu ) );
		for( size_t i = 0; i < cols.size(); ++i )
		{
			const Int c = cols[ i ];
			const UnsignedInt key = KEY_STATS | ( ( 0x100 + (UnsignedInt)r * 16 + (UnsignedInt)c ) );
			const Real x = colX[ c ], w = STATS_WIDTHS[ c ];
			UnicodeString words;
			Int weight = 600;
			Real size = 8.2f;
			UnsignedInt colour = ui.ink;
			switch( c )
			{
				case COL_PLAYER:
					words = fitted( key, playerName( row.player ), 8.2f, 700, w, ui );
					weight = 700;
					break;
				case COL_GENERAL:
					words = fitted( key, generalName( row.player ), 7.6f, 500, w, ui );
					weight = 500;
					size = 7.6f;
					colour = ui.sub;
					break;
				case COL_APM:
					if( row.apm < 0 )
					{
						words = UnicodeString( u"\u2014" );
						colour = ui.sub;
					}
					else
						words.format( u"%d", row.apm );
					weight = 700;
					break;
				case COL_INCOME:
					words = money( row.income );
					break;
				case COL_MONEY:
					words = row.unlimited ? UnicodeString( u"Unlimited" ) : money( row.cash );
					break;
				case COL_ARMY:
					words = money( row.army );
					break;
				case COL_KILLS:
					words.format( u"%d", row.kills );
					break;
				case COL_LOST:
					words.format( u"%d", row.lost );
					break;
				case COL_POWER:
					words.format( u"%d/%d", row.used, row.made );
					if( row.used > row.made )
						colour = argb( 255, 255, 107, 107 );
					break;
				case COL_RANK:
				{
					// the general's stars, gold
					for( Int s = 0; s < row.rank && s < 5; ++s )
						GlassUi_iconAt( "ReplayEvPower", f.X( x + 3 + 5.6f * s ), f.Y( y + 7 ), f.L( 5.6f ), f.L( 5.6f ), 0xFFFFFFFFu );
					continue;
				}
			}
			text( f, key, words, size, weight, colour, x, y, w, 14, STATS_RIGHT[ c ] ? GLASS_ALIGN_RIGHT : GLASS_ALIGN_LEFT, ui );
		}
	}
	UnicodeString foot( u"INCOME/MIN: money earned a minute over the match so far \u00B7 ARMY: what his units cost" );
	if( shown < rows.size() )
		foot.format( u"%d more not shown: sort them up, or show only the player you watch", (Int)( rows.size() - shown ) );
	text( f, KEY_STATS | 2, foot, 6.6f, 500, ui.sub, 12, H - 15, W - 24, 10, GLASS_ALIGN_LEFT, ui );
}

void pressStats( Int spot, Int x, Int y )
{
	switch( spot )
	{
		case SPOT_STATS_GEAR:
			GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
			theOpen[ GLASS_REPLAY_STATS_OPTIONS ] = !theOpen[ GLASS_REPLAY_STATS_OPTIONS ];
			break;
		case SPOT_STATS_CLOSE:
			GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
			theOpen[ GLASS_REPLAY_STATS ] = FALSE;
			theOpen[ GLASS_REPLAY_STATS_OPTIONS ] = FALSE;
			break;
		case SPOT_STATS_TITLE:
			if( !theStatsLocked )
			{
				theStatsDragging = TRUE;
				theStatsGrab.x = x - theRect[ GLASS_REPLAY_STATS ].lo.x;
				theStatsGrab.y = y - theRect[ GLASS_REPLAY_STATS ].lo.y;
			}
			break;
		default:
			break;
	}
}

//-------------------------------------------------------------------------------------------------
// The Stats window's options (round 3)
//-------------------------------------------------------------------------------------------------
void drawStatsOptions( const GlassUi &ui )
{
	const Int which = GLASS_REPLAY_STATS_OPTIONS;
	Frame f = { (Real)theRect[ which ].lo.x, (Real)theRect[ which ].lo.y, ui.unit };

	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_MENU, ui.look );
	addBox( slab, f, 0, 0, SO_W, SO_H, 20 );
	slab.gold = GlassReplay_goldLine() && pointerOver( which );
	TheDisplay->drawGlass( slab );
	GlassPanel ctrl, on;
	GlassPanel_init( &ctrl, GLASS_BUTTON, ui.look );
	GlassPanel_init( &on, GLASS_ON, ui.look );
	addCircle( ctrl, f, SO_W - 22, 17, 9 );
	addBox( ctrl, f, 14, 244, SO_W - 14, 262, 9 );
	const Real seg = ( SO_W - 28 ) / SORTS;
	addBox( on, f, 14 + seg * theStatsSort + 1.6f, 245.8f, 14 + seg * ( theStatsSort + 1 ) - 1.6f, 260.2f, 7.4f );
	TheDisplay->drawGlass( ctrl );
	TheDisplay->drawGlass( on );

	theSpots[ which ].clear();
	heading( f, KEY_STATS_OPTIONS | 1, UnicodeString( u"Stats" ), UnicodeString( u"\u00B7 Options" ), 12, 12, 16, 10, 22, 4, ui );
	addSpot( which, f.X( SO_W - 31 ), f.Y( 8 ), f.X( SO_W - 13 ), f.Y( 26 ), SPOT_SO_CLOSE );
	GlassUi_iconAt( "ReplayClose", f.X( SO_W - 22 ), f.Y( 17 ), f.L( 8 ), f.L( 8 ), ui.ink );

	label( f, KEY_STATS_OPTIONS | 2, UnicodeString( u"SHOW IN THE STATS WINDOW" ), 16, 38, 10, ui );
	for( Int t = 0; t < STATS_TOGGLES; ++t )
	{
		const Int column = t + 1;
		const Real cx = t < 5 ? 16 : 158;
		const Real y = 52 + ( t % 5 ) * 21;
		const Bool isOn = theStatsColumn[ column ];
		text( f, KEY_STATS_OPTIONS | ( 0x10 + t ), UnicodeString( STATS_TOGGLE_WORDS[ t ] ), 7.6f, 600, isOn ? ui.ink : ui.sub,
					cx, y, 104, 16, GLASS_ALIGN_LEFT, ui );
		GlassUi_switch( f.X( cx + 106 ), f.Y( y + 1 ), isOn, ui );
		addSpot( which, f.X( cx ), f.Y( y ), f.X( cx + 134 ), f.Y( y + 17 ), SPOT_SO_COLUMN + column );
	}
	label( f, KEY_STATS_OPTIONS | 3, UnicodeString( u"PLAYERS" ), 16, 162, 10, ui );
	const WideChar *const playerWords[ 2 ] = { u"Show computer players", u"Only the player I watch" };
	const Bool playerOn[ 2 ] = { theStatsComputers, theStatsOnlyWatched };
	for( Int i = 0; i < 2; ++i )
	{
		const Real y = 176 + i * 21;
		text( f, KEY_STATS_OPTIONS | ( 0x20 + i ), UnicodeString( playerWords[ i ] ), 8.2f, 600, ui.ink, 16, y, 220, 16, GLASS_ALIGN_LEFT, ui );
		GlassUi_switch( f.X( SO_W - 44 ), f.Y( y + 1 ), playerOn[ i ], ui );
		addSpot( which, f.X( 16 ), f.Y( y ), f.X( SO_W - 14 ), f.Y( y + 17 ), i == 0 ? SPOT_SO_COMPUTERS : SPOT_SO_ONLY_WATCHED );
	}
	label( f, KEY_STATS_OPTIONS | 4, UnicodeString( u"SORT BY" ), 16, 228, 12, ui );
	for( Int s = 0; s < SORTS; ++s )
	{
		const Real x0 = 14 + seg * s;
		text( f, KEY_STATS_OPTIONS | ( 0x30 + s ), UnicodeString( SORT_WORDS[ s ] ), 8.4f, s == theStatsSort ? 700 : 600,
					s == theStatsSort ? ui.ink : ui.sub, x0, 244, seg, 18, GLASS_ALIGN_CENTRE, ui );
		addSpot( which, f.X( x0 ), f.Y( 244 ), f.X( x0 + seg ), f.Y( 262 ), SPOT_SO_SORT + s );
	}
	text( f, KEY_STATS_OPTIONS | 5, UnicodeString( u"Lock it where it is" ), 8.2f, 600, ui.ink, 16, 272, 220, 16, GLASS_ALIGN_LEFT, ui );
	GlassUi_switch( f.X( SO_W - 44 ), f.Y( 273 ), theStatsLocked, ui );
	addSpot( which, f.X( 16 ), f.Y( 272 ), f.X( SO_W - 14 ), f.Y( 289 ), SPOT_SO_LOCK );
	text( f, KEY_STATS_OPTIONS | 6, UnicodeString( u"Opens from the gear on the Stats window. Each line can be turned on or off." ),
				6.8f, 500, ui.sub, 16, 296, SO_W - 32, 12, GLASS_ALIGN_LEFT, ui );
}

void pressStatsOptions( Int spot )
{
	if( spot == SPOT_NONE )
		return;
	GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
	++theStatsVersion;
	if( spot == SPOT_SO_CLOSE )
		theOpen[ GLASS_REPLAY_STATS_OPTIONS ] = FALSE;
	else if( spot > SPOT_SO_COLUMN && spot < SPOT_SO_COLUMN + STATS_COLUMNS )
	{
		const Int c = spot - SPOT_SO_COLUMN;
		theStatsColumn[ c ] = !theStatsColumn[ c ];
		writeColumns();
	}
	else if( spot == SPOT_SO_COMPUTERS )
	{
		theStatsComputers = !theStatsComputers;
		HudLayout_writePreference( "ReplayStatsComputers", theStatsComputers );
	}
	else if( spot == SPOT_SO_ONLY_WATCHED )
	{
		theStatsOnlyWatched = !theStatsOnlyWatched;
		HudLayout_writePreference( "ReplayStatsOnlyWatched", theStatsOnlyWatched );
	}
	else if( spot == SPOT_SO_LOCK )
	{
		theStatsLocked = !theStatsLocked;
		HudLayout_writePreference( "ReplayStatsLocked", theStatsLocked );
	}
	else if( spot >= SPOT_SO_SORT && spot < SPOT_SO_SORT + SORTS )
	{
		theStatsSort = spot - SPOT_SO_SORT;
		HudLayout_writePreferenceText( "ReplayStatsSort", SORT_KEYS[ theStatsSort ] );
	}
}

//-------------------------------------------------------------------------------------------------
// The gear's Options menu (round 4)
//-------------------------------------------------------------------------------------------------
struct MenuRow
{
	const char *glyph;
	const WideChar *words;
	Int spot;
	Int kind;		///< 0 a page (the arrow), 1 a switch, 2 a page with no arrow of its own
};
const MenuRow MENU_ROWS[] =
{
	{ "ReplayMenuGlass", u"Glass", SPOT_OPT_GLASS, 0 },
	{ "ReplayMenuStats", u"Stats window", SPOT_OPT_STATS, 0 },
	{ "ReplayMenuSound", u"Sounds", SPOT_OPT_SOUNDS, 0 },
	{ "ReplayMenuInfo", u"Info bubble on the dots", SPOT_OPT_BUBBLE, 1 },
	{ "ReplayMenuGold", u"Gold line on mouse over", SPOT_OPT_GOLD, 1 },
	{ "ReplayMenuKeys", u"Keys", SPOT_OPT_KEYS, 0 },
	{ "ReplayMenuMove", u"Move or resize the bar", SPOT_OPT_MOVE, 0 },
};
const Int MENU_ROW_COUNT = (Int)( sizeof( MENU_ROWS ) / sizeof( MENU_ROWS[ 0 ] ) );

UnicodeString menuValue( Int spot )
{
	switch( spot )
	{
		case SPOT_OPT_GLASS:
		{
			UnicodeString words;
			const Int look = HudGlass_menuLook();
			AsciiString name( look >= 0 ? GlassLook_name( look ) : "" );
			words.translate( name );
			return words;
		}
		case SPOT_OPT_STATS:
			return UnicodeString( GlassReplay_isOpen( GLASS_REPLAY_STATS ) ? u"Open" : u"" );
		case SPOT_OPT_SOUNDS:
		{
			if( !GlassSound_slotOn( GLASS_SLOT_REPLAY_BAR ) )
				return UnicodeString( u"Off" );
			const Int sound = GlassSound_slotSound( GLASS_SLOT_REPLAY_BAR );
			return sound >= 0 && sound < GlassSound_libraryCount() ? GlassSound_libraryName( sound ) : UnicodeString::TheEmptyString;
		}
		case SPOT_OPT_KEYS:
			return UnicodeString( u"P, \u2212, +" );
		case SPOT_OPT_MOVE:
			return UnicodeString( u"Edit Mode" );
		default:
			return UnicodeString::TheEmptyString;
	}
}

Int pageOf( Int spot )
{
	switch( spot )
	{
		case SPOT_OPT_GLASS: return PAGE_GLASS;
		case SPOT_OPT_SOUNDS: return PAGE_SOUNDS;
		case SPOT_OPT_KEYS: return PAGE_KEYS;
		default: return PAGE_NONE;
	}
}

void drawOptions( const GlassUi &ui )
{
	const Int which = GLASS_REPLAY_OPTIONS;
	Frame f = { (Real)theRect[ which ].lo.x, (Real)theRect[ which ].lo.y, ui.unit };
	const Int hot = spotUnderPointer( which );
	// the bump that points down at the gear, melted into the menu's foot
	const Real gearX = ( ( theGearPlace.lo.x + theGearPlace.hi.x ) * 0.5f - f.x ) / ui.unit;

	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_MENU, ui.look );
	slab.melt = f.L( 6 );
	addBox( slab, f, 0, 0, OM_W, OM_H, 18 );
	if( gearX > 12 && gearX < OM_W - 12 )
		addCircle( slab, f, gearX, OM_H + 2.6f, 3.0f );
	slab.gold = GlassReplay_goldLine() && pointerOver( which );
	TheDisplay->drawGlass( slab );
	GlassPanel ctrl, on;
	GlassPanel_init( &ctrl, GLASS_BUTTON, ui.look );
	GlassPanel_init( &on, GLASS_ON, ui.look );
	for( Int i = 0; i < MENU_ROW_COUNT; ++i )
	{
		const Real y = 30 + 25 * i;
		const Int shownPage = thePage == PAGE_SOUND_LIST ? PAGE_SOUNDS : thePage;
		const Bool opened = shownPage != PAGE_NONE && pageOf( MENU_ROWS[ i ].spot ) == shownPage;
		if( opened )
			addBox( on, f, 6, y - 1, OM_W - 6, y + 22, 9 );
		else if( hot == MENU_ROWS[ i ].spot && MENU_ROWS[ i ].kind != 1 )
			addBox( ctrl, f, 6, y - 1, OM_W - 6, y + 22, 9 );
	}
	if( hot == SPOT_OPT_RESET )
		addBox( ctrl, f, 6, 30 + 25 * MENU_ROW_COUNT + 3, OM_W - 6, 30 + 25 * MENU_ROW_COUNT + 26, 9 );
	if( ctrl.shapes > 0 )
		TheDisplay->drawGlass( ctrl );
	if( on.shapes > 0 )
		TheDisplay->drawGlass( on );

	theSpots[ which ].clear();
	heading( f, KEY_OPTIONS | 1, UnicodeString( u"Replay bar" ), UnicodeString( u"\u00B7 Options" ), 11, 11, 14, 8, 16, 4, ui );
	for( Int i = 0; i < MENU_ROW_COUNT; ++i )
	{
		const MenuRow &row = MENU_ROWS[ i ];
		const Real y = 30 + 25 * i;
		addSpot( which, f.X( 6 ), f.Y( y - 1 ), f.X( OM_W - 6 ), f.Y( y + 22 ), row.spot );
		GlassUi_icon( row.glyph, f.X( 13 ), f.Y( y + 3.5f ), f.L( 14 ), f.L( 14 ), 0xFFFFFFFFu );
		text( f, KEY_OPTIONS | ( 0x10 + i ), UnicodeString( row.words ), 8.6f, 600, ui.ink, 33, y, 150, 21, GLASS_ALIGN_LEFT, ui );
		if( row.kind == 1 )
		{
			const Bool isOn = row.spot == SPOT_OPT_BUBBLE ? GlassReplay_infoBubble() : GlassReplay_goldLine();
			GlassUi_switch( f.X( OM_W - 42 ), f.Y( y + 3 ), isOn, ui );
		}
		else
		{
			GlassUi_iconAt( "ReplayChevRight", f.X( OM_W - 13 - 4 ), f.Y( y + 10.5f ), f.L( 8 ), f.L( 8 ), ui.sub );
			const UnicodeString value = menuValue( row.spot );
			if( !value.isEmpty() )
				text( f, KEY_OPTIONS | ( 0x20 + i ), fitted( KEY_OPTIONS | ( 0x20 + i ), value, 7.8f, 500, OM_W - 13 - 8 - 3 - 150, ui ),
							7.8f, 500, ui.sub, 150, y, OM_W - 13 - 8 - 3 - 150, 21, GLASS_ALIGN_RIGHT, ui );
		}
		if( i == 2 || i == 4 )
			GlassUi_rule( f.X( 30 ), f.Y( y + 23 ), f.L( OM_W - 42 ), ( f.L( 0.5f ) < 1.0f ? 1.0f : f.L( 0.5f ) ), faded( ui.ink, 0.22f ) );
	}
	const Real ry = 30 + 25 * MENU_ROW_COUNT + 4;
	addSpot( which, f.X( 6 ), f.Y( ry - 1 ), f.X( OM_W - 6 ), f.Y( ry + 22 ), SPOT_OPT_RESET );
	text( f, KEY_OPTIONS | 2, UnicodeString( u"Reset the bar to default" ), 8.6f, 600, argb( 255, 255, 107, 107 ), 13, ry, 200, 21,
				GLASS_ALIGN_LEFT, ui );
}

void resetBar( void )
{
	theInfoBubble = TRUE;
	theGoldLine = TRUE;
	HudLayout_writePreference( "ReplayBarInfoBubble", TRUE );
	HudLayout_writePreference( "ReplayBarGoldLine", TRUE );
	theStatsPlaced = FALSE;
	theStatsLocked = FALSE;
	writeStatsPlace();
	HudLayout_writePreference( "ReplayStatsLocked", FALSE );
	for( Int c = 0; c < STATS_COLUMNS; ++c )
		theStatsColumn[ c ] = TRUE;
	writeColumns();
	theStatsComputers = TRUE;
	theStatsOnlyWatched = FALSE;
	HudLayout_writePreference( "ReplayStatsComputers", TRUE );
	HudLayout_writePreference( "ReplayStatsOnlyWatched", FALSE );
	theStatsSort = SORT_SEAT;
	HudLayout_writePreferenceText( "ReplayStatsSort", SORT_KEYS[ SORT_SEAT ] );
	++theStatsVersion;
	ReplayControl_resetPlace();
}

void pressOptions( Int spot )
{
	if( spot == SPOT_NONE )
		return;
	GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
	switch( spot )
	{
		case SPOT_OPT_GLASS:
		case SPOT_OPT_SOUNDS:
		case SPOT_OPT_KEYS:
		{
			const Int page = pageOf( spot );
			thePage = thePage == page ? PAGE_NONE : page;
			theOpen[ GLASS_REPLAY_PAGE ] = thePage != PAGE_NONE;
			break;
		}
		case SPOT_OPT_STATS:
			// the Stats window, with its options beside it
			theOpen[ GLASS_REPLAY_STATS ] = TRUE;
			theOpen[ GLASS_REPLAY_STATS_OPTIONS ] = TRUE;
			GlassReplay_closeMenus();
			break;
		case SPOT_OPT_BUBBLE:
			theInfoBubble = !theInfoBubble;
			HudLayout_writePreference( "ReplayBarInfoBubble", theInfoBubble );
			break;
		case SPOT_OPT_GOLD:
			theGoldLine = !theGoldLine;
			HudLayout_writePreference( "ReplayBarGoldLine", theGoldLine );
			break;
		case SPOT_OPT_MOVE:
			GlassReplay_closeMenus();
			HudEditMode_open();
			break;
		case SPOT_OPT_RESET:
			resetBar();
			break;
		default:
			break;
	}
}

//-------------------------------------------------------------------------------------------------
// The Options menu's pages, beside it (round 4)
//-------------------------------------------------------------------------------------------------
void pageHeading( const Frame &f, Int which, const UnicodeString &title, const GlassUi &ui,
									const UnicodeString &back = UnicodeString( u"Options" ) )
{
	// "< Options" (or "< Sounds") in the lit colour, then the page's own name
	GlassUi_iconAt( "ReplayChevLeft", f.X( 12 + 4.5f ), f.Y( 16 ), f.L( 9 ), f.L( 9 ), ui.accent );
	const Int w = text( f, KEY_PAGE | 1, back, 8.4f, 600, ui.accent, 21, 8, 60, 16, GLASS_ALIGN_LEFT, ui );
	const Real titleX = 21 + (Real)w / ui.unit + 10;
	text( f, KEY_PAGE | 2, fitted( KEY_PAGE | 2, title, 11, 700, PG_W - 12 - titleX, ui ), 11, 700, ui.ink, titleX, 8, PG_W - 12 - titleX, 16,
				GLASS_ALIGN_LEFT, ui );
	addSpot( which, f.X( 6 ), f.Y( 4 ), f.X( 21 ) + w + f.L( 4 ), f.Y( 26 ), SPOT_PAGE_BACK );
}

/// a long folder cut in its middle ("C:\...\Sounds"), its start and its end kept
UnicodeString middleCut( UnsignedInt key, const UnicodeString &words, Real size, Int weight, Real room, const GlassUi &ui )
{
	static UnicodeString keptWords, keptCut;
	static Real keptRoom = -1.0f, keptUnit = -1.0f;
	if( keptRoom == room && keptUnit == ui.unit && keptWords.compare( words ) == 0 )
		return keptCut;
	key |= 0x8000;
	UnicodeString cut = words;
	const Int n = words.getLength();
	if( GlassUi_textWidth( key, words, size, weight, ui ) > room * ui.unit )
	{
		for( Int keep = n - 2; keep > 6; keep -= 2 )
		{
			const Int head = keep / 2, tail = keep - head;
			UnicodeString tried;
			for( Int i = 0; i < head; ++i )
				tried.concat( words.getCharAt( i ) );
			tried.concat( u"\u2026" );
			for( Int i = n - tail; i < n; ++i )
				tried.concat( words.getCharAt( i ) );
			cut = tried;
			if( GlassUi_textWidth( key, tried, size, weight, ui ) <= room * ui.unit )
				break;
		}
	}
	keptWords = words;
	keptCut = cut;
	keptRoom = room;
	keptUnit = ui.unit;
	return cut;
}

Int listRowsShown( void )
{
	return (Int)( ( PG_H - LIST_TOP - LIST_FOOT ) / LIST_ROW );
}

/// (2026-12-04) the pages' percents a click types (HudTyping, ControlBar.h): what each reads and puts in, kept with the
/// bar's layout at once as letting go of its slider keeps it
HudTypingField pageField( Int spot )
{
	const Int id = 0x100000 | spot;		// apart from Edit Mode's own
	if( spot == SPOT_PAGE_DARK_VALUE )
		return HudTyping_number( id, 0, 100, 1, u"%", []() { return HudGlass_darkLayer(); },
														 []( Int v ) { HudGlass_setDarkLayer( v ); keepLayoutChoice(); } );
	if( spot == SPOT_PAGE_FROST_VALUE )
		return HudTyping_number( id, 0, 100, 1, u"%", []() { return HudGlass_frost(); },
														 []( Int v ) { HudGlass_setFrost( v ); keepLayoutChoice(); } );
	if( spot == SPOT_PAGE_DARK_EDGE_VALUE )		// (2026-12-05 G10c)
		return HudTyping_number( id, 0, 100, 1, u"%", []() { return HudGlass_darkEdge(); },
														 []( Int v ) { HudGlass_setDarkEdge( v ); keepLayoutChoice(); } );
	if( spot == SPOT_PAGE_FROST_EDGE_VALUE )
		return HudTyping_number( id, 0, 100, 1, u"%", []() { return HudGlass_frostEdge(); },
														 []( Int v ) { HudGlass_setFrostEdge( v ); keepLayoutChoice(); } );
	return HudTyping_number( id, 0, 100, 1, u"%", []() { return GlassSound_volume(); },
													 []( Int v ) { GlassSound_setVolume( v ); keepLayoutChoice(); GlassSound_preview( GlassSound_slotSound( GLASS_SLOT_REPLAY_BAR ) ); } );
}

/// where a spot was in its window's last picture
Bool spotRect( Int which, Int id, IRegion2D *rect )
{
	for( size_t i = theSpots[ which ].size(); i-- > 0; )
		if( theSpots[ which ][ i ].id == id )
		{
			*rect = theSpots[ which ][ i ].rect;
			return TRUE;
		}
	return FALSE;
}

/// (2026-12-04) a page's percent at the right end of its slider's row (x0..x1 units, the row's middle at cy): its words,
/// lit faintly under the pointer, a click on them typing a new one; while it is typed, a well with the gold line holding what
/// is typed (still picked: on the accent), the caret and the "%" quieter
void typedPercent( const Frame &f, Int which, UnsignedInt key, Int spot, const UnicodeString &shown, Real x0, Real x1, Real cy, Int hot,
									 const GlassUi &ui )
{
	const Real size = 8.2f;
	const Real y0 = cy - 9, y1 = cy + 9;
	if( !HudTyping_isFor( pageField( spot ).id ) )
	{
		if( hot == spot )
		{
			const Int tw = GlassUi_textWidth( key, shown, size, 700, ui );
			GlassPanel pill;
			GlassPanel_init( &pill, GLASS_BUTTON, ui.look );
			GlassPanel_addBox( &pill, f.X( x1 ) - tw - f.L( 6 ), f.Y( y0 ), f.X( x1 ) + f.L( 6 ), f.Y( y1 ), f.L( 9 ) );
			TheDisplay->drawGlass( pill );
		}
		text( f, key, shown, size, 700, ui.ink, x0, cy - 8, x1 - x0, 16, GLASS_ALIGN_RIGHT, ui );
		addSpot( which, f.X( x0 ), f.Y( y0 ), f.X( x1 ) + f.L( 6 ), f.Y( y1 ), spot );
		return;
	}
	const UnicodeString typed = HudTyping_text();
	const UnicodeString suffix( u"%" );
	const Int tw = typed.isEmpty() ? 0 : GlassUi_textWidth( key | 0x1000, typed, size, 700, ui );
	const Int fw = GlassUi_textWidth( key | 0x2000, suffix, size, 700, ui );
	const Real caret = f.L( 0.9f ) < 1.0f ? 1.0f : f.L( 0.9f );
	const Real right = f.X( x1 );
	const Real suffixX = right - fw;
	const Real caretX = suffixX - f.L( 1.5f ) - caret;
	const Real textX = caretX - f.L( 0.8f ) - tw;
	const Real boxLeft = ( textX < f.X( x0 ) ? textX : f.X( x0 ) ) - f.L( 5 );
	GlassPanel well;
	GlassPanel_init( &well, GLASS_WELL, ui.look );
	well.gold = TRUE;
	GlassPanel_addBox( &well, boxLeft, f.Y( y0 ), right + f.L( 6 ), f.Y( y1 ), f.L( 9 ) );
	TheDisplay->drawGlass( well );
	if( HudTyping_isPicked() && tw > 0 )
		GlassUi_pill( textX - f.L( 1 ), f.Y( cy - 6 ), textX + tw + f.L( 1 ), f.Y( cy + 6 ), faded( ui.accent, 0.6f ) );
	if( tw > 0 )
		GlassUi_text( key | 0x1000, typed, size, 700, ui.ink, textX, f.Y( cy - 8 ), (Real)tw, f.L( 16 ), GLASS_ALIGN_LEFT, ui );
	if( HudTyping_caretShown() )
		GlassUi_rule( caretX, f.Y( cy - 5.5f ), caret, f.L( 11 ), ui.ink );
	GlassUi_text( key | 0x2000, suffix, size, 700, ui.sub, suffixX, f.Y( cy - 8 ), (Real)fw, f.L( 16 ), GLASS_ALIGN_LEFT, ui );
	const IRegion2D box = region( boxLeft, f.Y( y0 ), right + f.L( 6 ), f.Y( y1 ) );
	HudTyping_setBox( box );
	addSpot( which, (Real)box.lo.x, (Real)box.lo.y, (Real)box.hi.x, (Real)box.hi.y, spot );
}

void openSoundList( Int slot )
{
	GlassSound_libraryRefresh();
	theListSlot = slot;
	thePage = PAGE_SOUND_LIST;
	// the picked sound in sight
	const Int shown = listRowsShown();
	const Int picked = GlassSound_slotSound( slot );
	theListScroll = picked >= shown ? picked - shown / 2 : 0;
}

void drawPage( const GlassUi &ui )
{
	const Int which = GLASS_REPLAY_PAGE;
	Frame f = { (Real)theRect[ which ].lo.x, (Real)theRect[ which ].lo.y, ui.unit };
	const Int hot = spotUnderPointer( which );

	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_MENU, ui.look );
	addBox( slab, f, 0, 0, PG_W, pageHeight(), 18 );
	slab.gold = GlassReplay_goldLine() && pointerOver( which );
	GlassPanel ctrl, on;
	GlassPanel_init( &ctrl, GLASS_BUTTON, ui.look );
	GlassPanel_init( &on, GLASS_ON, ui.look );
	theSpots[ which ].clear();

	if( thePage == PAGE_GLASS )
	{
		const Int look = HudGlass_menuLook();
		for( Int i = 0; i < GLASS_LOOKS; ++i )
			if( hot == SPOT_PAGE_LOOK + i && i != look )
				addBox( ctrl, f, 6, 45 + 18 * i, PG_W - 6, 62 + 18 * i, 8 );
		addBox( ctrl, f, 14, 180, PG_W - 14, 198, 9 );
		const Real seg = ( PG_W - 28 ) / GLASS_BENDINGS;
		const Int bend = HudGlass_edgeBending();
		addBox( on, f, 14 + seg * bend + 1.6f, 181.8f, 14 + seg * ( bend + 1 ) - 1.6f, 196.2f, 7.4f );
		TheDisplay->drawGlass( slab );
		TheDisplay->drawGlass( ctrl );
		TheDisplay->drawGlass( on );

		pageHeading( f, which, UnicodeString( u"Glass" ), ui );
		label( f, KEY_PAGE | 3, UnicodeString( u"STYLE" ), 14, 32, 10, ui );
		for( Int i = 0; i < GLASS_LOOKS; ++i )
		{
			const Real y = 45 + 18 * i;
			addSpot( which, f.X( 6 ), f.Y( y ), f.X( PG_W - 6 ), f.Y( y + 17 ), SPOT_PAGE_LOOK + i );
			GlassUi_disc( f.X( 18 ), f.Y( y + 8.5f ), f.L( 5.5f ), argb( 90, 255, 255, 255 ) );
			GlassUi_disc( f.X( 18 ), f.Y( y + 8.5f ), f.L( 5.0f ), theLookExtras[ i ].swatch );
			AsciiString name( GlassLook_name( i ) );
			UnicodeString words;
			words.translate( name );
			text( f, KEY_PAGE | ( 0x10 + i ), words, 8.6f, i == look ? 700 : 600, ui.ink, 30, y, 150, 17, GLASS_ALIGN_LEFT, ui );
			if( i == look )
				GlassUi_iconAt( "ReplayCheck", f.X( PG_W - 20 ), f.Y( y + 8.5f ), f.L( 10 ), f.L( 10 ), ui.accent );
		}
		label( f, KEY_PAGE | 4, UnicodeString( u"EDGE BENDING" ), 14, 164, 12, ui );
		for( Int b = 0; b < GLASS_BENDINGS; ++b )
		{
			const Real x0 = 14 + seg * b;
			AsciiString name( GlassLook_bendingName( b ) );
			UnicodeString words;
			words.translate( name );
			text( f, KEY_PAGE | ( 0x20 + b ), words, 8.4f, b == bend ? 700 : 600, b == bend ? ui.ink : ui.sub, x0, 180, seg, 18,
						GLASS_ALIGN_CENTRE, ui );
			addSpot( which, f.X( x0 ), f.Y( 180 ), f.X( x0 + seg ), f.Y( 198 ), SPOT_PAGE_BEND + b );
		}
		// the Dark layer and the Frost, as the Sounds page's volume: "Off" at none.  (2026-12-05 G10c) each with
		// its edge's row under it, 36 apart: Dark layer, Dark edge, Frost, Frost edge - an edge's 0% is right at the glass's
		// edge, so it shows 0%, not Off
		const Real t0 = 16, t1 = 212;
		theShareX0 = f.X( t0 );
		theShareX1 = f.X( t1 );
		static const WideChar *const rowNames[ 4 ] = { u"DARK LAYER", u"DARK EDGE", u"FROST", u"FROST EDGE" };
		static const Int rowSlides[ 4 ] = { SPOT_PAGE_DARK, SPOT_PAGE_DARK_EDGE, SPOT_PAGE_FROST, SPOT_PAGE_FROST_EDGE };
		static const Int rowValues[ 4 ] = { SPOT_PAGE_DARK_VALUE, SPOT_PAGE_DARK_EDGE_VALUE, SPOT_PAGE_FROST_VALUE, SPOT_PAGE_FROST_EDGE_VALUE };
		static const UnsignedInt rowKeys[ 4 ] = { 0x30, 0x34, 0x31, 0x35 };		// its name's; its percent's is 2 on
		for( Int row = 0; row < 4; ++row )
		{
			const Bool edge = row == 1 || row == 3;
			const Int share = row == 0 ? HudGlass_darkLayer() : ( row == 1 ? HudGlass_darkEdge() : ( row == 2 ? HudGlass_frost() : HudGlass_frostEdge() ) );
			const Real ly = 210 + 36 * (Real)row, ty = ly + 20;
			label( f, KEY_PAGE | rowKeys[ row ], UnicodeString( rowNames[ row ] ), 14, ly, 10, ui );
			GlassUi_pill( f.X( t0 ), f.Y( ty - 1.6f ), f.X( t1 ), f.Y( ty + 1.6f ), ui.light ? argb( 51, 14, 17, 21 ) : argb( 56, 255, 255, 255 ) );
			const Real kx = t0 + ( t1 - t0 ) * (Real)share / 100.0f;
			if( kx > t0 + 3.2f )
				GlassUi_pill( f.X( t0 ), f.Y( ty - 1.6f ), f.X( kx ), f.Y( ty + 1.6f ), ui.accent );
			GlassUi_knob( f.X( kx ), f.Y( ty ), 13, ui );
			addSpot( which, f.X( t0 - 8 ), f.Y( ty - 10 ), f.X( t1 + 8 ), f.Y( ty + 10 ), rowSlides[ row ] );
			UnicodeString value;
			if( share <= 0 && !edge )
				value = UnicodeString( u"Off" );
			else
				value.format( u"%d%%", share );
			// (2026-12-04) typed with a click on it
			typedPercent( f, which, KEY_PAGE | ( rowKeys[ row ] + 2 ), rowValues[ row ], value, 220, PG_W - 14, ty, hot, ui );
		}
		text( f, KEY_PAGE | 5, UnicodeString( u"The whole bar wears it; saved with the bar's layout." ), 6.8f, 500, ui.sub, 14, 354, PG_W - 28, 10,
					GLASS_ALIGN_LEFT, ui );
		text( f, KEY_PAGE | 6, UnicodeString( u"The glass never changes when the mouse is over it." ), 6.8f, 500, ui.sub, 14, 366, PG_W - 28, 10,
					GLASS_ALIGN_LEFT, ui );
	}
	else if( thePage == PAGE_SOUNDS )
	{
		// as a phone's sound settings: one volume, and for each part of this bar whether it sounds and
		// which sound, its pill opening the list
		for( Int k = 0; k < 2; ++k )
			addBox( ctrl, f, 14, PAGE_SLOT_Y[ k ] + 20, PG_W - 14, PAGE_SLOT_Y[ k ] + 38, 9 );
		TheDisplay->drawGlass( slab );
		TheDisplay->drawGlass( ctrl );

		pageHeading( f, which, UnicodeString( u"Sounds" ), ui );
		label( f, KEY_PAGE | 3, UnicodeString( u"VOLUME" ), 14, 32, 10, ui );
		const Int volume = GlassSound_volume();
		const Real t0 = 16, t1 = 212, ty = 52;
		GlassUi_pill( f.X( t0 ), f.Y( ty - 1.6f ), f.X( t1 ), f.Y( ty + 1.6f ), ui.light ? argb( 51, 14, 17, 21 ) : argb( 56, 255, 255, 255 ) );
		const Real kx = t0 + ( t1 - t0 ) * (Real)( volume < 0 ? 0 : ( volume > 100 ? 100 : volume ) ) / 100.0f;
		if( kx > t0 + 3.2f )
			GlassUi_pill( f.X( t0 ), f.Y( ty - 1.6f ), f.X( kx ), f.Y( ty + 1.6f ), ui.accent );
		GlassUi_knob( f.X( kx ), f.Y( ty ), 13, ui );
		theVolumeX0 = f.X( t0 );
		theVolumeX1 = f.X( t1 );
		addSpot( which, f.X( t0 - 8 ), f.Y( ty - 10 ), f.X( t1 + 8 ), f.Y( ty + 10 ), SPOT_PAGE_VOLUME );
		UnicodeString percent;
		percent.format( u"%d%%", volume );
		typedPercent( f, which, KEY_PAGE | 4, SPOT_PAGE_VOLUME_VALUE, percent, 220, PG_W - 14, ty, hot, ui );		// (2026-12-04) typed
		text( f, KEY_PAGE | 5, UnicodeString( u"Under the game's own Sound Effects volume" ), 6.6f, 500, ui.sub, 14, 60, PG_W - 28, 10,
					GLASS_ALIGN_LEFT, ui );
		for( Int k = 0; k < 2; ++k )
		{
			const Int slot = PAGE_SLOTS[ k ];
			const Real y0 = PAGE_SLOT_Y[ k ];
			const Bool isOn = GlassSound_slotOn( slot );
			text( f, KEY_PAGE | ( 0x10 + k ), UnicodeString( GlassSound_slotName( slot ) ), 8.6f, 600, ui.ink, 14, y0, 190, 17,
						GLASS_ALIGN_LEFT, ui );
			GlassUi_switch( f.X( PG_W - 14 - 28 ), f.Y( y0 + 1 ), isOn, ui );
			addSpot( which, f.X( PG_W - 14 - 30 ), f.Y( y0 - 1 ), f.X( PG_W - 12 ), f.Y( y0 + 18 ), SPOT_PAGE_SLOT_ON + k );
			// the sound pill: "Sound", the one picked, the arrow to the list
			text( f, KEY_PAGE | ( 0x18 + k ), UnicodeString( u"Sound" ), 7.4f, 500, ui.sub, 22, y0 + 20, 60, 18, GLASS_ALIGN_LEFT, ui );
			const Int sound = GlassSound_slotSound( slot );
			const UnicodeString picked = sound >= 0 && sound < GlassSound_libraryCount() ? GlassSound_libraryName( sound ) :
				UnicodeString( u"\u2014" );
			const Real room = PG_W - 14 - 18 - 64;
			text( f, KEY_PAGE | ( 0x1C + k ), fitted( KEY_PAGE | ( 0x1C + k ), picked, 7.8f, 600, room, ui ), 7.8f, 600,
						isOn ? ui.ink : ui.sub, 64, y0 + 20, room, 18, GLASS_ALIGN_RIGHT, ui );
			GlassUi_iconAt( "ReplayChevRight", f.X( PG_W - 14 - 10 ), f.Y( y0 + 29 ), f.L( 8 ), f.L( 8 ), ui.sub );
			addSpot( which, f.X( 14 ), f.Y( y0 + 20 ), f.X( PG_W - 14 ), f.Y( y0 + 38 ), SPOT_PAGE_SLOT_SOUND + k );
		}
		text( f, KEY_PAGE | 6, UnicodeString( u"Every other part's sound: Edit Mode > Button sounds" ), 6.8f, 500, ui.sub, 14, 174, PG_W - 28,
					11, GLASS_ALIGN_LEFT, ui );
		text( f, KEY_PAGE | 7, UnicodeString( u"Only while the bar wears Frosted Glass." ), 6.8f, 500, ui.sub, 14, 186, PG_W - 28, 11,
					GLASS_ALIGN_LEFT, ui );
	}
	else if( thePage == PAGE_SOUND_LIST )
	{
		const Int count = GlassSound_libraryCount();
		const Int shown = listRowsShown();
		if( theListScroll > count - shown )
			theListScroll = count - shown;
		if( theListScroll < 0 )
			theListScroll = 0;
		const Int picked = GlassSound_slotSound( theListSlot );
		for( Int r = 0; r < shown && theListScroll + r < count; ++r )
			if( hot == SPOT_PAGE_LIST_ROW + theListScroll + r )
				addBox( ctrl, f, 6, LIST_TOP + LIST_ROW * r, PG_W - 6, LIST_TOP + LIST_ROW * r + 17, 8 );
		TheDisplay->drawGlass( slab );
		if( ctrl.shapes > 0 )
			TheDisplay->drawGlass( ctrl );

		pageHeading( f, which, UnicodeString( GlassSound_slotName( theListSlot ) ), ui, UnicodeString( u"Sounds" ) );
		for( Int r = 0; r < shown && theListScroll + r < count; ++r )
		{
			const Int i = theListScroll + r;
			const Real y = LIST_TOP + LIST_ROW * r;
			addSpot( which, f.X( 6 ), f.Y( y ), f.X( PG_W - 6 ), f.Y( y + 17 ), SPOT_PAGE_LIST_ROW + i );
			const Bool isPicked = i == picked;
			const UnsignedInt key = KEY_PAGE | ( 0x100 + (UnsignedInt)r );
			const UnicodeString name = fitted( key, GlassSound_libraryName( i ), 8.6f, isPicked ? 700 : 600, PG_W - 16 - 70, ui );
			const Int w = text( f, key, name, 8.6f, isPicked ? 700 : 600, ui.ink, 16, y, PG_W - 16 - 70, 17, GLASS_ALIGN_LEFT, ui );
			// the player's own sounds, from the folder, marked quietly
			if( !GlassSound_libraryIsOwn( i ) )
				text( f, KEY_PAGE | ( 0x180 + (UnsignedInt)r ), UnicodeString( u"\u00B7 yours" ), 6.6f, 500, ui.sub, 16 + (Real)w / ui.unit + 4, y,
							50, 17, GLASS_ALIGN_LEFT, ui );
			if( isPicked )
				GlassUi_iconAt( "ReplayCheck", f.X( PG_W - 20 ), f.Y( y + 8.5f ), f.L( 10 ), f.L( 10 ), ui.accent );
		}
		// more than fit: a thin bar at the right shows where the list is
		if( count > shown && shown > 0 )
		{
			const Real track = LIST_ROW * shown;
			const Real barH = track * shown / count;
			const Real barY = LIST_TOP + ( track - barH ) * theListScroll / ( count - shown );
			GlassUi_pill( f.X( PG_W - 6 ), f.Y( barY ), f.X( PG_W - 4 ), f.Y( barY + barH ), ui.light ? argb( 64, 0, 0, 0 ) : argb( 64, 255, 255, 255 ) );
		}
		// where the sounds are, and that his own go there too
		UnicodeString folder( u"Folder: " );
		folder.concat( GlassSound_libraryFolder() );
		text( f, KEY_PAGE | 8, middleCut( KEY_PAGE | 8, folder, 6.4f, 500, PG_W - 28, ui ), 6.4f, 500, ui.sub, 14, PG_H - 31, PG_W - 28, 10,
					GLASS_ALIGN_LEFT, ui );
		text( f, KEY_PAGE | 9, UnicodeString( u"Add your own .wav files there" ), 6.4f, 500, ui.sub, 14, PG_H - 20, PG_W - 28, 10,
					GLASS_ALIGN_LEFT, ui );
	}
	else if( thePage == PAGE_KEYS )
	{
		const WideChar *const words[ 3 ] = { u"Pause and play", u"Slower", u"Faster" };
		const WideChar *const keys[ 3 ] = { u"P", u"\u2212", u"+" };
		for( Int i = 0; i < 3; ++i )
		{
			const Real y = 46 + 24 * i;
			addBox( ctrl, f, PG_W - 14 - 22, y + 1, PG_W - 14, y + 19, 6 );
		}
		TheDisplay->drawGlass( slab );
		TheDisplay->drawGlass( ctrl );
		pageHeading( f, which, UnicodeString( u"Keys" ), ui );
		label( f, KEY_PAGE | 3, UnicodeString( u"IN A REPLAY" ), 14, 32, 10, ui );
		for( Int i = 0; i < 3; ++i )
		{
			const Real y = 46 + 24 * i;
			text( f, KEY_PAGE | ( 0x10 + i ), UnicodeString( words[ i ] ), 8.6f, 600, ui.ink, 14, y, 160, 20, GLASS_ALIGN_LEFT, ui );
			text( f, KEY_PAGE | ( 0x20 + i ), UnicodeString( keys[ i ] ), 8.6f, 700, ui.ink, PG_W - 14 - 22, y + 1, 22, 18,
						GLASS_ALIGN_CENTRE, ui );
		}
		text( f, KEY_PAGE | 4, UnicodeString( u"CommandMap.ini can give these keys to something else." ), 6.8f, 500, ui.sub, 14, 124,
					PG_W - 28, 11, GLASS_ALIGN_LEFT, ui );
	}
	else
		TheDisplay->drawGlass( slab );
}

/// the Glass page's knob held (theShareDragging: 1 the Dark layer's, 2 the Frost's) put at a percent; (2026-12-05
/// G10c) 3 the Dark edge's, 4 the Frost edge's
void setShare( Int slide, Int percent )
{
	if( slide == 1 )
		HudGlass_setDarkLayer( percent );
	else if( slide == 2 )
		HudGlass_setFrost( percent );
	else if( slide == 3 )
		HudGlass_setDarkEdge( percent );
	else if( slide == 4 )
		HudGlass_setFrostEdge( percent );
}

void pressPage( Int spot, Int x )
{
	if( spot == SPOT_NONE )
		return;
	if( spot == SPOT_PAGE_BACK )
	{
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
		if( thePage == PAGE_SOUND_LIST )
			thePage = PAGE_SOUNDS;
		else
		{
			thePage = PAGE_NONE;
			theOpen[ GLASS_REPLAY_PAGE ] = FALSE;
		}
	}
	else if( spot >= SPOT_PAGE_LOOK && spot < SPOT_PAGE_LOOK + GLASS_LOOKS )
	{
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
		HudGlass_chooseLook( spot - SPOT_PAGE_LOOK );
		keepLayoutChoice();
	}
	else if( spot >= SPOT_PAGE_BEND && spot < SPOT_PAGE_BEND + GLASS_BENDINGS )
	{
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
		HudGlass_setEdgeBending( spot - SPOT_PAGE_BEND );
		keepLayoutChoice();
	}
	else if( spot == SPOT_PAGE_DARK || spot == SPOT_PAGE_FROST || spot == SPOT_PAGE_DARK_EDGE || spot == SPOT_PAGE_FROST_EDGE )
	{
		// held: GlassReplay_update follows the pointer; let go, kept.  (G10c) the edges' the same
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
		theShareDragging = spot == SPOT_PAGE_DARK ? 1 : ( spot == SPOT_PAGE_FROST ? 2 : ( spot == SPOT_PAGE_DARK_EDGE ? 3 : 4 ) );
		if( theShareX1 > theShareX0 )
		{
			const Real f = ( (Real)x - theShareX0 ) / ( theShareX1 - theShareX0 );
			const Int percent = REAL_TO_INT_FLOOR( ( f < 0.0f ? 0.0f : ( f > 1.0f ? 1.0f : f ) ) * 100.0f + 0.5f );
			setShare( theShareDragging, percent );
		}
	}
	else if( spot == SPOT_PAGE_DARK_VALUE || spot == SPOT_PAGE_FROST_VALUE || spot == SPOT_PAGE_VOLUME_VALUE
					 || spot == SPOT_PAGE_DARK_EDGE_VALUE || spot == SPOT_PAGE_FROST_EDGE_VALUE )
	{
		// (2026-12-04) its box opens over it and the page's window takes the keys; Enter or a press elsewhere puts it in
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
		IRegion2D box;
		if( spotRect( GLASS_REPLAY_PAGE, spot, &box ) )
			HudTyping_begin( pageField( spot ), box, theWindow[ GLASS_REPLAY_PAGE ] );
	}
	else if( spot == SPOT_PAGE_VOLUME )
	{
		// held: GlassReplay_update follows the pointer; let go, the sound plays at the new volume
		theVolumeDragging = TRUE;
		if( theVolumeX1 > theVolumeX0 )
		{
			const Real f = ( (Real)x - theVolumeX0 ) / ( theVolumeX1 - theVolumeX0 );
			GlassSound_setVolume( REAL_TO_INT_FLOOR( ( f < 0.0f ? 0.0f : ( f > 1.0f ? 1.0f : f ) ) * 100.0f + 0.5f ) );
		}
	}
	else if( spot >= SPOT_PAGE_SLOT_ON && spot < SPOT_PAGE_SLOT_ON + 2 )
	{
		const Int slot = PAGE_SLOTS[ spot - SPOT_PAGE_SLOT_ON ];
		GlassSound_setSlotOn( slot, !GlassSound_slotOn( slot ) );
		keepLayoutChoice();
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
	}
	else if( spot >= SPOT_PAGE_SLOT_SOUND && spot < SPOT_PAGE_SLOT_SOUND + 2 )
	{
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
		openSoundList( PAGE_SLOTS[ spot - SPOT_PAGE_SLOT_SOUND ] );
	}
	else if( spot >= SPOT_PAGE_LIST_ROW && spot < SPOT_PAGE_LIST_ROW + GlassSound_libraryCount() )
	{
		// picked, and heard at once (no click over it)
		const Int sound = spot - SPOT_PAGE_LIST_ROW;
		GlassSound_setSlotSound( theListSlot, sound );
		keepLayoutChoice();
		GlassSound_preview( sound );
	}
}

//-------------------------------------------------------------------------------------------------
// The windows' own callbacks
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType glassWindowSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	// (2026-12-04) the keyboard, only while a page's percent is typed in it
	if( msg == GWM_INPUT_FOCUS && mData1 == TRUE && mData2 != 0 )
		*(Bool *)mData2 = HudTyping_isOn();
	if( msg == GWM_DESTROY )
	{
		HudTyping_windowGone( window );
		const Int which = windowWhich( window );
		if( which >= 0 )
		{
			theWindow[ which ] = NULL;
			theSpots[ which ].clear();
		}
	}
	return MSG_HANDLED;
}

void glassWindowDraw( GameWindow *window, WinInstanceData * )
{
	const Int which = windowWhich( window );
	if( which < 0 || !theOpen[ which ] || TheDisplay == NULL || !HudGlass_isOn() )
		return;
	const GlassUi ui = GlassUi_make( theUnit );
	switch( which )
	{
		case GLASS_REPLAY_PLAYERS: drawPlayers( ui ); break;
		case GLASS_REPLAY_STATS: drawStats( ui ); break;
		case GLASS_REPLAY_STATS_OPTIONS: drawStatsOptions( ui ); break;
		case GLASS_REPLAY_OPTIONS: drawOptions( ui ); break;
		case GLASS_REPLAY_PAGE: drawPage( ui ); break;
		default: break;
	}
}

WindowMsgHandledType glassWindowInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	// (2026-12-04) a window of these has the keyboard only while a page's percent is typed: every key is the box's
	if( msg == GWM_CHAR )
	{
		if( !HudTyping_isOn() )
			return MSG_IGNORED;
		HudTyping_key( (UnsignedByte)mData1, (Int)mData2 );
		return MSG_HANDLED;
	}
	const Int which = windowWhich( window );
	if( which < 0 || !theOpen[ which ] )
		return MSG_IGNORED;
	const Int x = (Int)( mData1 & 0xFFFF );
	const Int y = (Int)( mData1 >> 16 );
	switch( msg )
	{
		case GWM_LEFT_DOWN:
		case GWM_LEFT_DOUBLE_CLICK:
		{
			// (2026-12-04) a percent being typed goes in on a press anywhere but on its box
			HudTyping_pressAt( x, y );
			Int spot = SPOT_NONE;
			for( size_t i = theSpots[ which ].size(); i-- > 0; )
				if( holds( theSpots[ which ][ i ].rect, x, y ) )
				{
					spot = theSpots[ which ][ i ].id;
					break;
				}
			switch( which )
			{
				case GLASS_REPLAY_PLAYERS: pressPlayers( spot ); break;
				case GLASS_REPLAY_STATS: pressStats( spot, x, y ); break;
				case GLASS_REPLAY_STATS_OPTIONS: pressStatsOptions( spot ); break;
				case GLASS_REPLAY_OPTIONS: pressOptions( spot ); break;
				case GLASS_REPLAY_PAGE: pressPage( spot, x ); break;
				default: break;
			}
			return MSG_HANDLED;
		}
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			// the list of sounds rolls; anywhere else the wheel is the window's own
			if( which == GLASS_REPLAY_PAGE && thePage == PAGE_SOUND_LIST )
				theListScroll += msg == GWM_WHEEL_UP ? -1 : 1;
			return MSG_HANDLED;
		case GWM_LEFT_UP:
		case GWM_LEFT_DRAG:
		case GWM_RIGHT_DOWN:
		case GWM_RIGHT_UP:
		case GWM_RIGHT_DOUBLE_CLICK:
		case GWM_MIDDLE_DOWN:
		case GWM_MIDDLE_UP:
			// the window's own: nothing under it hears a press on it
			return MSG_HANDLED;
		default:
			return MSG_IGNORED;
	}
}

GameWindow *windowFor( Int which )
{
	if( theWindow[ which ] != NULL || TheWindowManager == NULL )
		return theWindow[ which ];
	WinInstanceData instData;
	instData.init();
	BitSet( instData.m_style, GWS_USER_WINDOW );
	GameWindow *window = TheWindowManager->winCreate( NULL, WIN_STATUS_ENABLED | WIN_STATUS_ABOVE, 0, 0, 16, 16, glassWindowSystem, &instData );
	if( window == NULL )
		return NULL;
	theWindow[ which ] = window;
	window->winSetInputFunc( glassWindowInput );
	window->winSetDrawFunc( glassWindowDraw );
	window->winHide( TRUE );
	return window;
}

/// where each open window stands, from the bar
void placeWindows( void )
{
	const Real u = theUnit;
	const Int W = TheDisplay ? TheDisplay->getWidth() : 0, H = TheDisplay ? TheDisplay->getHeight() : 0;
	// the Player menu, centred on the Player pill, its foot 8 units above the bar
	{
		std::vector< Player * > players;
		seats( players );
		Int columns = 1, perColumn = 1;
		playersColumns( 1 + (Int)players.size(), &columns, &perColumn );
		const Real h = playersMenuHeight( perColumn ) * u, w = playersMenuWidth( columns ) * u;
		const Real cx = ( thePlayerPill.lo.x + thePlayerPill.hi.x ) * 0.5f;
		IRegion2D &r = theRect[ GLASS_REPLAY_PLAYERS ];
		r = region( cx - w * 0.5f, theBar.lo.y - 8 * u - h, cx + w * 0.5f, theBar.lo.y - 8 * u );
		clampInto( r );
	}
	// the Options menu, its right edge the bar's, its foot 14 units above it (and its bump down to the gear)
	{
		IRegion2D &r = theRect[ GLASS_REPLAY_OPTIONS ];
		r = region( theBar.hi.x - OM_W * u, theBar.lo.y - 14 * u - OM_H * u, (Real)theBar.hi.x, theBar.lo.y - 14 * u + 6 * u );
		clampInto( r );
		// beside it, the same foot (a taller page, the Glass page, reaches higher)
		IRegion2D &p = theRect[ GLASS_REPLAY_PAGE ];
		const Real foot = r.lo.y + PG_H * u, top = foot - pageHeight() * u;
		p = region( r.lo.x - 12 * u - PG_W * u, top, r.lo.x - 12 * u, foot );
		if( p.lo.x < 0 )
			p = region( (Real)r.hi.x + 12 * u, top, r.hi.x + 12 * u + PG_W * u, foot );
		clampInto( p );
	}
	// the Stats window: where it was put, or centred over the bar
	{
		std::vector< Player * > players;
		statsPlayers( players );
		const Real w = statsWidth() * u, h = statsHeight( (Int)players.size() ) * u;
		IRegion2D &r = theRect[ GLASS_REPLAY_STATS ];
		if( theStatsPlaced && W > 0 && H > 0 )
			r = region( theStatsFx * W, theStatsFy * H, theStatsFx * W + w, theStatsFy * H + h );
		else
		{
			const Real cx = ( theBar.lo.x + theBar.hi.x ) * 0.5f;
			r = region( cx - w * 0.5f, theBar.lo.y - 12 * u - h, cx + w * 0.5f, theBar.lo.y - 12 * u );
		}
		clampInto( r );
		IRegion2D &o = theRect[ GLASS_REPLAY_STATS_OPTIONS ];
		o = region( r.lo.x - 10 * u - SO_W * u, (Real)r.lo.y, r.lo.x - 10 * u, r.lo.y + SO_H * u );
		if( o.lo.x < 0 )
			o = region( (Real)r.hi.x + 10 * u, (Real)r.lo.y, r.hi.x + 10 * u + SO_W * u, r.lo.y + SO_H * u );
		clampInto( o );
	}
}

}	// namespace

//=================================================================================================
// The helpers
//=================================================================================================
GlassUi GlassUi_make( Real unit )
{
	GlassUi ui;
	const Int look = HudGlass_menuLook();
	ui.look = look >= 0 && look < GLASS_LOOKS ? look : GLASS_LOOK_ICE;
	ui.unit = unit > 0.0f ? unit : 1.0f;
	ui.ink = GlassLook_ink( ui.look );
	ui.sub = GlassLook_subInk( ui.look );
	ui.accent = GlassLook_accent( ui.look );
	const LookExtras &x = theLookExtras[ ui.look ];
	ui.glow = x.glow;
	ui.light = x.light;
	ui.textShadow = x.shadow ? argb( 166, 0, 0, 0 ) : 0;
	ui.track = x.light ? argb( 51, 14, 17, 21 ) : argb( 56, 255, 255, 255 );
	ui.dotPlayed = x.light ? argb( 217, 255, 255, 255 ) : argb( 184, 4, 14, 24 );
	ui.dotAhead = x.light ? argb( 128, 14, 17, 21 ) : argb( 158, 255, 255, 255 );
	return ui;
}

Int GlassUi_text( UnsignedInt key, const UnicodeString &text, Real size, Int weight, UnsignedInt colour,
									Real x, Real y, Real w, Real h, Int align, const GlassUi &ui )
{
	if( text.isEmpty() )
		return 0;
	DisplayString *string = keptText( key, text, size, weight, ui );
	if( string == NULL )
		return 0;
	Int tw = 0, th = 0;
	string->getSize( &tw, &th );
	const Real left = align == GLASS_ALIGN_RIGHT ? x + w - tw : ( align == GLASS_ALIGN_CENTRE ? x + ( w - tw ) * 0.5f : x );
	drawString( string, left, y + ( h - th ) * 0.5f, colour, ui );
	return tw;
}

Int GlassUi_textOnBaseline( UnsignedInt key, const UnicodeString &text, Real size, Int weight, UnsignedInt colour,
														Real x, Real baseline, const GlassUi &ui )
{
	if( text.isEmpty() )
		return 0;
	DisplayString *string = keptText( key, text, size, weight, ui );
	if( string == NULL )
		return 0;
	Int tw = 0, th = 0;
	string->getSize( &tw, &th );
	drawString( string, x, baseline - th * BASELINE_SHARE, colour, ui );
	return tw;
}

Int GlassUi_textWidth( UnsignedInt key, const UnicodeString &text, Real size, Int weight, const GlassUi &ui )
{
	if( text.isEmpty() )
		return 0;
	DisplayString *string = keptText( key, text, size, weight, ui );
	if( string == NULL )
		return 0;
	Int tw = 0, th = 0;
	string->getSize( &tw, &th );
	return tw;
}

void GlassUi_icon( const char *name, Real x, Real y, Real w, Real h, UnsignedInt colour )
{
	const Image *image = GlassIcon_get( name );
	if( image == NULL || TheDisplay == NULL )
		return;
	// a glyph with its soft ring when the glass has less of its dark layer; a knob or a glow as it is
	const Int x0 = REAL_TO_INT_FLOOR( x + 0.5f ), y0 = REAL_TO_INT_FLOOR( y + 0.5f );
	const Int x1 = REAL_TO_INT_FLOOR( x + w + 0.5f ), y1 = REAL_TO_INT_FLOOR( y + h + 0.5f );
	if( GlassIcon_isGlyph( name ) )
		GlassIcon_draw( image, x0, y0, x1, y1, colour );
	else
		TheDisplay->drawImage( image, x0, y0, x1, y1, (Color)colour );
}

void GlassUi_iconAt( const char *name, Real cx, Real cy, Real w, Real h, UnsignedInt colour )
{
	GlassUi_icon( name, cx - w * 0.5f, cy - h * 0.5f, w, h, colour );
}

void GlassUi_disc( Real cx, Real cy, Real r, UnsignedInt colour )
{
	GlassUi_icon( "ReplayDisc", cx - r, cy - r, 2 * r, 2 * r, colour );
}

void GlassUi_pill( Real x0, Real y0, Real x1, Real y1, UnsignedInt colour )
{
	if( TheDisplay == NULL || x1 <= x0 || y1 <= y0 )
		return;
	const Real h = y1 - y0;
	const Real r = h * 0.5f;
	if( x1 - x0 <= h )
	{
		GlassUi_disc( ( x0 + x1 ) * 0.5f, ( y0 + y1 ) * 0.5f, r, colour );
		return;
	}
	// the ends as half discs, the middle a rectangle on whole pixels between them so nothing is drawn twice
	const Int left = REAL_TO_INT_FLOOR( x0 + r + 0.5f ), right = REAL_TO_INT_FLOOR( x1 - r + 0.5f );
	const Int top = REAL_TO_INT_FLOOR( y0 + 0.5f ), bottom = REAL_TO_INT_FLOOR( y1 + 0.5f );
	const Image *capL = GlassIcon_get( "ReplayCapL" ), *capR = GlassIcon_get( "ReplayCapR" );
	if( capL && capR )
	{
		TheDisplay->drawImage( capL, left - REAL_TO_INT_FLOOR( r + 0.5f ), top, left, bottom, (Color)colour );
		TheDisplay->drawImage( capR, right, top, right + REAL_TO_INT_FLOOR( r + 0.5f ), bottom, (Color)colour );
	}
	if( right > left )
		TheDisplay->drawFillRect( left, top, right - left, bottom - top, colour );
}

void GlassUi_rule( Real x, Real y, Real w, Real h, UnsignedInt colour )
{
	if( TheDisplay == NULL )
		return;
	TheDisplay->drawFillRect( REAL_TO_INT_FLOOR( x + 0.5f ), REAL_TO_INT_FLOOR( y + 0.5f ), REAL_TO_INT_FLOOR( w + 0.5f ),
														REAL_TO_INT_FLOOR( h + 0.5f ) < 1 ? 1 : REAL_TO_INT_FLOOR( h + 0.5f ), colour );
}

void GlassUi_switch( Real x, Real y, Bool on, const GlassUi &ui )
{
	const Real u = ui.unit;
	GlassUi_pill( x, y, x + 28 * u, y + 15 * u, on ? ui.accent : ( ui.light ? argb( 41, 0, 0, 0 ) : argb( 41, 255, 255, 255 ) ) );
	GlassUi_knob( x + ( on ? 14.5f : 1.5f ) * u + 6 * u, y + 1.5f * u + 6 * u, 12, ui );
}

void GlassUi_knob( Real cx, Real cy, Real size, const GlassUi &ui )
{
	// the picture is the 11-unit knob in 17 units of room for its shadow
	const Real s = 17.0f / 11.0f * size * ui.unit;
	GlassUi_iconAt( "ReplayKnob", cx, cy, s, s, 0xFFFFFFFFu );
}

void GlassUi_forget( void )
{
	for( std::map< UnsignedInt, KeptText >::iterator it = theTexts.begin(); it != theTexts.end(); ++it )
		if( it->second.string && TheDisplayStringManager )
			TheDisplayStringManager->freeDisplayString( it->second.string );
	theTexts.clear();
}

//=================================================================================================
// The bar's choices and windows
//=================================================================================================
Bool GlassReplay_infoBubble( void )
{
	readSettings();
	return theInfoBubble;
}

Bool GlassReplay_goldLine( void )
{
	readSettings();
	return theGoldLine;
}

void GlassReplay_toggle( Int which )
{
	if( which < 0 || which >= GLASS_REPLAY_WINDOWS )
		return;
	readSettings();
	// a press on the bar shuts the menus, and opens or shuts the window pressed for
	const Bool open = !theOpen[ which ];
	GlassReplay_closeMenus();
	theOpen[ which ] = open;
	if( which == GLASS_REPLAY_STATS && !open )
		theOpen[ GLASS_REPLAY_STATS_OPTIONS ] = FALSE;
	if( open && theWindow[ which ] != NULL )
		theWindow[ which ]->winBringToTop();
}

Bool GlassReplay_isOpen( Int which )
{
	return which >= 0 && which < GLASS_REPLAY_WINDOWS && theOpen[ which ];
}

void GlassReplay_closeMenus( void )
{
	theOpen[ GLASS_REPLAY_PLAYERS ] = FALSE;
	theOpen[ GLASS_REPLAY_OPTIONS ] = FALSE;
	theOpen[ GLASS_REPLAY_PAGE ] = FALSE;
	thePage = PAGE_NONE;
}

void GlassReplay_update( const IRegion2D &bar, Real unit, const IRegion2D &playerPill, const IRegion2D &gear )
{
	readSettings();
	theBar = bar;
	theUnit = unit;
	thePlayerPill = playerPill;
	theGearPlace = gear;
	theBarKnown = TRUE;
	if( !theOpen[ GLASS_REPLAY_STATS ] )
		theOpen[ GLASS_REPLAY_STATS_OPTIONS ] = FALSE;
	if( !theOpen[ GLASS_REPLAY_OPTIONS ] )
	{
		theOpen[ GLASS_REPLAY_PAGE ] = FALSE;
		thePage = PAGE_NONE;
	}

	// the Stats window carried by its title, the pointer itself followed so a quick move cannot lose it
	Int px = 0, py = 0;
	const Bool pointer = pointerAt( &px, &py );
	const MouseIO *io = TheMouse ? TheMouse->getMouseStatus() : NULL;
	const MouseButtonState left = io ? io->leftState : MBS_Up;
	if( theStatsDragging )
	{
		if( left == MBS_Up || !theOpen[ GLASS_REPLAY_STATS ] )
		{
			theStatsDragging = FALSE;
			writeStatsPlace();
		}
		else if( pointer && TheDisplay && TheDisplay->getWidth() > 0 && TheDisplay->getHeight() > 0 )
		{
			theStatsPlaced = TRUE;
			theStatsFx = (Real)( px - theStatsGrab.x ) / TheDisplay->getWidth();
			theStatsFy = (Real)( py - theStatsGrab.y ) / TheDisplay->getHeight();
		}
	}

	if( theShareDragging != 0 )
	{
		if( left == MBS_Up || !theOpen[ GLASS_REPLAY_PAGE ] || thePage != PAGE_GLASS )
		{
			// let go: kept
			theShareDragging = 0;
			keepLayoutChoice();
		}
		else if( pointer && theShareX1 > theShareX0 )
		{
			const Real f = ( (Real)px - theShareX0 ) / ( theShareX1 - theShareX0 );
			const Int percent = REAL_TO_INT_FLOOR( ( f < 0.0f ? 0.0f : ( f > 1.0f ? 1.0f : f ) ) * 100.0f + 0.5f );
			setShare( theShareDragging, percent );		// (G10c) the edges' too
		}
	}

	if( theVolumeDragging )
	{
		if( left == MBS_Up || !theOpen[ GLASS_REPLAY_PAGE ] || thePage != PAGE_SOUNDS )
		{
			// let go: heard at the new volume, and kept
			theVolumeDragging = FALSE;
			GlassSound_preview( GlassSound_slotSound( GLASS_SLOT_REPLAY_BAR ) );
			keepLayoutChoice();
		}
		else if( pointer && theVolumeX1 > theVolumeX0 )
		{
			const Real f = ( (Real)px - theVolumeX0 ) / ( theVolumeX1 - theVolumeX0 );
			GlassSound_setVolume( REAL_TO_INT_FLOOR( ( f < 0.0f ? 0.0f : ( f > 1.0f ? 1.0f : f ) ) * 100.0f + 0.5f ) );
		}
	}

	placeWindows();

	// a press outside every window and the bar shuts the menus
	if( pointer && left != MBS_Up && thePreviousLeft == MBS_Up )
	{
		Bool inside = holds( bar, px, py );
		for( Int w = 0; w < GLASS_REPLAY_WINDOWS && !inside; ++w )
			inside = theOpen[ w ] && holds( theRect[ w ], px, py );
		if( !inside )
			GlassReplay_closeMenus();
	}
	thePreviousLeft = left;

	for( Int w = 0; w < GLASS_REPLAY_WINDOWS; ++w )
	{
		if( !theOpen[ w ] )
		{
			if( theWindow[ w ] && !theWindow[ w ]->winIsHidden() )
				theWindow[ w ]->winHide( TRUE );
			continue;
		}
		GameWindow *window = windowFor( w );
		if( window == NULL )
			continue;
		const IRegion2D &r = theRect[ w ];
		ICoord2D at, size;
		window->winGetPosition( &at.x, &at.y );
		window->winGetSize( &size.x, &size.y );
		if( at.x != r.lo.x || at.y != r.lo.y )
			window->winSetPosition( r.lo.x, r.lo.y );
		if( size.x != r.hi.x - r.lo.x || size.y != r.hi.y - r.lo.y )
			window->winSetSize( r.hi.x - r.lo.x, r.hi.y - r.lo.y );
		if( window->winIsHidden() )
		{
			window->winHide( FALSE );
			window->winBringToTop();
		}
	}
}

void GlassReplay_shutdown( void )
{
	for( Int w = 0; w < GLASS_REPLAY_WINDOWS; ++w )
	{
		theOpen[ w ] = FALSE;
		if( theWindow[ w ] && TheWindowManager )
		{
			GameWindow *window = theWindow[ w ];
			theWindow[ w ] = NULL;
			TheWindowManager->winDestroy( window );
		}
		theSpots[ w ].clear();
	}
	thePage = PAGE_NONE;
	theStatsDragging = FALSE;
	theVolumeDragging = FALSE;
	theShareDragging = 0;
	theBarKnown = FALSE;
	GlassUi_forget();
}

//=================================================================================================
// What happened in a half minute
//=================================================================================================
void GlassReplay_sample( void )
{
	if( TheGameLogic == NULL || ThePlayerList == NULL )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	const UnsignedInt step = frame / SAMPLE_FRAMES;
	std::map< UnsignedInt, Sample >::iterator it = theSamples.find( step );
	// once a step, at the first picture of it (the same numbers every time the replay passes it)
	if( it != theSamples.end() && it->second.frame / SAMPLE_FRAMES == step )
		return;
	Sample sample;
	if( takeSample( frame, sample ) )
		theSamples[ step ] = sample;
}

void GlassReplay_forgetSamples( void )
{
	theSamples.clear();
	theScienceLists.clear();
	theOrders.clear();
	theOrdersFrame = 0xFFFFFFFFu;
}

Int GlassReplay_events( UnsignedInt from, UnsignedInt to, GlassReplayEvent *out, Int max )
{
	const Sample *a = sampleAt( from );
	const Sample *b = sampleAt( to );
	if( a == NULL || b == NULL || a == b || a->players.size() != b->players.size() || max <= 0 )
		return -1;
	std::vector< Player * > players;
	seats( players );
	if( players.size() != a->players.size() )
		return -1;
	Int count = 0;
	// what was lost, and by whom most
	Int units = 0, buildings = 0, most = -1, mostLost = 0;
	for( size_t i = 0; i < players.size(); ++i )
	{
		const Int u = b->players[ i ].units - a->players[ i ].units;
		const Int s = b->players[ i ].buildings - a->players[ i ].buildings;
		units += u > 0 ? u : 0;
		buildings += s > 0 ? s : 0;
		if( u + s > mostLost )
		{
			mostLost = u + s;
			most = (Int)i;
		}
	}
	if( units + buildings > 0 && count < max )
	{
		GlassReplayEvent &e = out[ count++ ];
		e.icon = "ReplayEvLoss";
		if( buildings > 0 && units > 0 )
			e.words.format( u"%d building%s and %d unit%s lost", buildings, buildings == 1 ? u"" : u"s", units, units == 1 ? u"" : u"s" );
		else if( buildings > 0 )
			e.words.format( u"%d building%s lost", buildings, buildings == 1 ? u"" : u"s" );
		else
			e.words.format( u"%d unit%s lost", units, units == 1 ? u"" : u"s" );
		e.who = UnicodeString::TheEmptyString;
		if( most >= 0 && players.size() > 1 )
		{
			e.who = UnicodeString( u"most: " );
			e.who.concat( playerName( players[ most ] ) );
		}
	}
	// the general's powers bought
	for( size_t i = 0; i < players.size() && count < max; ++i )
	{
		const std::vector< ScienceType > &list = scienceList( players[ i ] );
		const PlayerSample &pa = a->players[ i ], &pb = b->players[ i ];
		for( size_t k = 0; k < list.size() && k < pa.owned.size() && k < pb.owned.size() && count < max; ++k )
		{
			if( pa.owned[ k ] || !pb.owned[ k ] )
				continue;
			UnicodeString name, description;
			if( TheScienceStore == NULL || !TheScienceStore->getNameAndDescription( list[ k ], name, description ) || name.isEmpty() )
				continue;
			GlassReplayEvent &e = out[ count++ ];
			e.icon = "ReplayEvPower";
			e.words = name;
			e.words.concat( u" bought" );
			e.who = sideName( players[ i ] );
			if( !e.who.isEmpty() )
				e.who.concat( u", " );
			e.who.concat( playerName( players[ i ] ) );
		}
	}
	// who went out
	for( size_t i = 0; i < players.size() && count < max; ++i )
	{
		if( !a->players[ i ].active || b->players[ i ].active )
			continue;
		GlassReplayEvent &e = out[ count++ ];
		e.icon = "ReplayEvOut";
		e.words = playerName( players[ i ] );
		e.words.concat( u" defeated" );
		e.who = UnicodeString::TheEmptyString;
	}
	return count;
}

void GlassReplay_countOrder( const GameMessage *msg )
{
	if( msg == NULL || TheGameLogic == NULL || !TheGameLogic->isInReplayGame() || !isOrder( (Int)msg->getType() ) )
		return;
	const Int index = msg->getPlayerIndex();
	if( index < 0 || index >= MAX_PLAYER_COUNT )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	std::vector< UnsignedShort > &counts = theOrders[ frame ];
	// the frame's first order this time through: what a run through it before counted is forgotten
	if( frame != theOrdersFrame )
	{
		theOrdersFrame = frame;
		counts.assign( MAX_PLAYER_COUNT, 0 );
	}
	if( (Int)counts.size() < MAX_PLAYER_COUNT )
		counts.resize( MAX_PLAYER_COUNT, 0 );
	if( counts[ index ] < 0xFFFF )
		++counts[ index ];
}
