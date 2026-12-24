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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: ReplayControls.cpp ///////////////////////////////////////////////////////////////////////
// Author: Bryan Cleveland - December 2001
// Desc: GUI Control box for the playback controls
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include <atomic>
#include <chrono>
#include <cmath>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Recorder.h"
#include "Common/Player.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/GlassPanel.h"
#include "GameClient/GlassSound.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Mouse.h"
#include "GameLogic/GameLogic.h"
#include "GameClient/VideoPlayer.h"	// VideoBuffer: the advance load's screen is handed to the display in one
#include "LZ4/lz4.h"		// that screen's frames (Libraries/Source/Compression)
#include "GlassReplay.h"	// (2026-12-04) Frosted Glass: the glass bar's windows and helpers
#include "Lib/Clock.h"		// (2026-12-05) the glass bar's animations run on the wall clock

//-------------------------------------------------------------------------------------------------
// The replay strip: the time reached and the whole length, pause, five speeds and the timeline,
// drawn by ReplayControl.wnd's parent window itself, standing over the middle of the command bar.
// EA's children in that layout (Slower, Faster, Pause, NextFrame) stay hidden.  Every press goes
// through InGameUI::runSpectatorAction, the path the control socket takes, so a click and a script
// move the replay the same way.  The timeline jumps when the button is let go, not while it is
// dragged: a jump back loads a checkpoint, and a drag would load one for every pixel it crossed.
//-------------------------------------------------------------------------------------------------

/// percent of the rate the game was played at
static const Int REPLAY_SPEEDS[] = { 50, 100, 200, 400, 800 };
static const WideChar *const REPLAY_SPEED_LABELS[] = { u"0.5x", u"1x", u"2x", u"4x", u"8x" };
static const Int REPLAY_SPEED_COUNT = (Int)ARRAY_SIZE( REPLAY_SPEEDS );
/// 2026-11-20: 10 seconds back, 10 seconds on and the player's view first, then the pause
/// button, then the speeds.  2026-11-22: 30 seconds now, from dot to dot.
/// 2026-12-02: and Take Command first, on its own at the left of the row (InGameUI.cpp, takeCommandOfReplay)
static const Int REPLAY_EXTRA_BUTTONS = 4;
static const Int REPLAY_TAKE_BUTTON = 0, REPLAY_BACK_BUTTON = 1, REPLAY_ON_BUTTON = 2, REPLAY_VIEW_BUTTON = 3;
static const Int REPLAY_PAUSE_BUTTON = REPLAY_EXTRA_BUTTONS;
static const Int REPLAY_FIRST_SPEED = REPLAY_PAUSE_BUTTON + 1;
/// 2026-12-03: "Take Command and Conquer" - it is Command & Conquer after all; twice the old button's width, the
/// strip as much wider
static const WideChar *const REPLAY_EXTRA_LABELS[] = { u"Take Command and Conquer", u"-30s", u"+30s", u"Player" };
static const Int REPLAY_EXTRA_WIDTHS[] = { 164, 34, 34, 46 };
static const Int REPLAY_BUTTONS = REPLAY_FIRST_SPEED + REPLAY_SPEED_COUNT;

extern Bool InGameUI_replayPreparing( Real *progress );
extern Bool InGameUI_replayChecking( void );
/// 2026-11-22: the timeline's dots, one every 30 seconds, and the hidden one at the end (0 for none)
extern const std::vector< UnsignedInt > &InGameUI_replayDots( void );
extern UnsignedInt InGameUI_replayEndPoint( void );

/** 2026-11-22: a jump can only go to a dot.  -30s goes to the last dot at least two seconds behind,
	* +30s to the first one at least two seconds ahead, or to the end once past the last dot; a jump of a
	* moment either way is no jump. */
static const Int REPLAY_DOT_STEP_MIN = 2 * LOGICFRAMES_PER_SECOND;

/// the strip in the command bar's own units, ControlBarHudScale() pixels each
enum
{
	STRIP_WIDTH = 642, STRIP_HEIGHT = 40, STRIP_PAD = 5, STRIP_GAP = 4, ROW_HEIGHT = 14,
	PAUSE_WIDTH = 56, SPEED_WIDTH = 30, BUTTON_GAP = 2, TRACK_HEIGHT = 12, FONT_SIZE = 9
};

/// the window's own strings, freed with it
struct ReplayStripText
{
	DisplayString *clock;
	DisplayString *buttons[ REPLAY_BUTTONS ];
};

struct ReplayStripLayout
{
	IRegion2D strip;
	IRegion2D track;
	IRegion2D buttons[ REPLAY_BUTTONS ];
	ICoord2D clock;
	Real unit;
	// (2026-12-04) Frosted Glass: the glass bar's own pieces (buttons[] holds the ones it shares: the logo is
	// Take Command and Conquer, the eye half of the Player pill the player's view, the speeds' five segments)
	Bool glass;
	IRegion2D player;			///< the whole Player pill
	IRegion2D chevron;		///< its arrow: the Player menu
	IRegion2D stats;			///< the Stats pill: the Stats window
	IRegion2D speeds;			///< the whole speeds pill
	IRegion2D gear;				///< the gear: the Options menu
};

/// a press on the timeline not yet let go, and the dot under the pointer (-1 for none)
static Bool TheReplayStripDragging = FALSE;
static Int TheReplayStripDragDot = -1;
/** 2026-11-20: the frame a -10s or +10s press jumps to, -1 for none.  The jump is made when the
	* button is let go, as the timeline's is: made on the press, the load reset the bars under a held
	* button and the release dropped them and put them back.  2026-11-22: a dot's frame now. */
static Int TheReplayStripJumpTo = -1;

/// The strip can be carried by its ground (not a button, not the timeline) anywhere on the screen,
/// and a double click there puts it back over the money readout.  Where it was put is kept in
/// screen pixels and held to the screen, so a resolution change cannot lose it off an edge.
static Bool TheReplayStripMoving = FALSE;
static Bool TheReplayStripPlaced = FALSE;
/// (2026-12-04) the pause button's sound: the pause drops the sounds of the frame it lands in, so the press
/// only notes it and the next picture plays it
static Bool TheReplayPauseSoundPending = FALSE;
static ICoord2D TheReplayStripCorner = { 0, 0 };
static ICoord2D TheReplayStripGrab = { 0, 0 };		///< the pointer less the strip's corner at the press

/** 1x: the rate the game was played at.  A skirmish on its fast setting recorded 60. */
static Int replayNormalFramesPerSecond( void )
{
	const Int recorded = TheRecorder->getPlaybackFramesPerSecond();
	return recorded > 0 ? recorded : LOGICFRAMES_PER_SECOND;
}

/** The speed button lit now, -1 for a speed that is none of them. */
static Int replaySpeedIndex( void )
{
	const Int speed = TheGameEngine->getFramesPerSecondLimit() * 100 / replayNormalFramesPerSecond();
	for( Int each = 0; each < REPLAY_SPEED_COUNT; each++ )
		if( REPLAY_SPEEDS[ each ] == speed )
			return each;
	return -1;
}

/** The replay's length, or the frame reached if the header never had it written. */
static UnsignedInt replayLength( void )
{
	return max( TheRecorder->getPlaybackFrameDuration(), TheGameLogic->getFrame() );
}

static UnicodeString replayClock( UnsignedInt frame )
{
	const Int seconds = (Int)( frame / LOGICFRAMES_PER_SECOND );
	UnicodeString text;
	if( seconds >= 60 * 60 )
		text.format( u"%d:%02d:%02d", seconds / ( 60 * 60 ), seconds / 60 % 60, seconds % 60 );
	else
		text.format( u"%d:%02d", seconds / 60, seconds % 60 );
	return text;
}

//-------------------------------------------------------------------------------------------------
/* (2026-12-04) Frosted Glass: the replay bar of rounds 2-6, drawn when the bar wears Frosted Glass (the
	 pictures: R6 full screen 2, R5 A; the design code lg3.BAR with lg4's gear at the end of the top row).  Its own
	 units, 700 x 58, a unit GlassUnit( screen height ) times the command bar's Edit Mode size, so it stays as wide
	 as the command bar under it.  It stands on the glass crest round the money readout (that crest is the money's
	 box and 7 units of glass), centred on it as the old strip was, and follows it down when the command bar
	 slides; carried by its ground it goes where it is put, and a double click there sends it home, as before. */
//-------------------------------------------------------------------------------------------------
static const Real GB_W = 700.0f, GB_H = 58.0f, GB_RADIUS = 20.0f;
static const Real GB_LOGO[ 5 ] = { 7, 7, 139, 51, 22 };			///< the logo's well: Take Command and Conquer
static const Real GB_CLOCK[ 4 ] = { 150, 7, 262, 31 };
static const Real GB_BACK[ 3 ] = { 286, 19, 11 };						///< circles: x, y, radius
static const Real GB_PAUSE[ 3 ] = { 318, 19, 13 };
static const Real GB_FWD[ 3 ] = { 350, 19, 11 };
static const Real GB_PLAYER[ 5 ] = { 372, 8, 446, 30, 11 };		///< pills: x0, y0, x1, y1, radius
static const Real GB_PLAYER_ARROW = 14;										///< the Player pill's arrow part, at its right
static const Real GB_STATS[ 5 ] = { 452, 8, 504, 30, 11 };
static const Real GB_SPEEDS[ 5 ] = { 510, 8, 664, 30, 11 };
static const Real GB_GEAR[ 3 ] = { 681, 19, 10.5f };
static const Real GB_TRACK[ 3 ] = { 152, 690, 43 };					///< the timeline: from, to, its middle
static const Real GB_CREST_GAP = 7;												///< the glass round the money readout
static const Real GB_LOGO_W = 90.0f, GB_LOGO_H = 35.2f;				///< the logo picture (Glass_ReplayLogo), fitted whole
static const Real GB_LOGO_GLOW = 2.4f;											///< its glow picture's room round it
/// (2026-12-05) Take Command and Conquer's button: under the pointer 6 % bigger, grown over 140 ms
/// and back over 180; held down 4 % under its size at rest and half a unit lower
static const Real GB_TAKE_HOVER_GROWS = 0.06f;
static const Real GB_TAKE_HOVER_IN = 0.14f, GB_TAKE_HOVER_OUT = 0.18f;
static const Real GB_TAKE_HELD_SIZE = 0.96f, GB_TAKE_HELD_DROP = 0.5f;
/// ...its glow at rest and under the pointer: the letters' glow picture as it is; each copy of it in the wider halo round
/// them; the haze the light behind the logo makes in the button's glass; the light its edge catches.  Held down, all of
/// it dims by GB_TAKE_HELD_DIM
static const Real GB_TAKE_GLOW[ 2 ] = { 0.30f, 0.42f };
static const Real GB_TAKE_HALO[ 2 ] = { 0.055f, 0.09f };
static const Real GB_TAKE_HAZE[ 2 ] = { 0.09f, 0.15f };
static const Real GB_TAKE_RIM[ 2 ] = { 0.22f, 0.42f };
static const Real GB_TAKE_HELD_DIM = 0.45f;
static const Real GB_TAKE_LAMP_REACH = 8.0f;									///< how far round the logo that light spreads, units
/// the speeds' lit pill gliding to a speed swings past it by a sixth of the way at most, and never by more than this, units
static const Real GB_PILL_SWING = 5.0f;
/// a glass bar not drawn for this long (hidden, another bar style, a load) starts its animations again at rest
static const UnsignedInt GB_ANIM_GAP_MS = 250;
/// the info bubble over a dot (round 3)
static const Real GB_CARD_W = 206, GB_CARD_ROW = 9.6f;

static Bool replayGlassOn( void )
{
	return TheDisplay != NULL && HudGlass_isOn();
}

static ReplayStripLayout layOutGlassStrip( void )
{
	ReplayStripLayout layout;
	layout.glass = TRUE;
	const Real k = HudLayout_get( HUD_ELEMENT_COMMAND_BAR ).scale;
	layout.unit = GlassUnit( (Real)TheDisplay->getHeight() ) * ( k > 0.0f ? k : 1.0f );
	const Real u = layout.unit;

	GameWindow *money = TheWindowManager->winGetWindowFromId( NULL,
		TheNameKeyGenerator->nameToKey( AsciiString( "ControlBar.wnd:ControlBarProBlockInputMoney" ) ) );
	ICoord2D above = { 0, 0 }, aboveSize = { 0, 0 };
	if( money != NULL )
	{
		money->winGetScreenPosition( &above.x, &above.y );
		money->winGetSize( &aboveSize.x, &aboveSize.y );
	}
	const Int width = REAL_TO_INT_FLOOR( GB_W * u + 0.5f );
	const Int height = REAL_TO_INT_FLOOR( GB_H * u + 0.5f );
	layout.strip.lo.x = above.x + aboveSize.x / 2 - width / 2;
	layout.strip.lo.y = above.y - REAL_TO_INT_FLOOR( GB_CREST_GAP * u + 0.5f ) - height;
	if( TheReplayStripPlaced )
	{
		layout.strip.lo.x = clamp( 0, TheReplayStripCorner.x, (Int)TheDisplay->getWidth() - width );
		layout.strip.lo.y = clamp( 0, TheReplayStripCorner.y, (Int)TheDisplay->getHeight() - height );
	}
	layout.strip.hi.x = layout.strip.lo.x + width;
	layout.strip.hi.y = layout.strip.lo.y + height;

	const Real ox = (Real)layout.strip.lo.x, oy = (Real)layout.strip.lo.y;
	auto box = [ ox, oy, u ]( Real x0, Real y0, Real x1, Real y1 )
	{
		IRegion2D r;
		r.lo.x = REAL_TO_INT_FLOOR( ox + x0 * u );
		r.lo.y = REAL_TO_INT_FLOOR( oy + y0 * u );
		r.hi.x = REAL_TO_INT_CEIL( ox + x1 * u );
		r.hi.y = REAL_TO_INT_CEIL( oy + y1 * u );
		return r;
	};
	auto circle = [ &box ]( const Real *c ) { return box( c[ 0 ] - c[ 2 ], c[ 1 ] - c[ 2 ], c[ 0 ] + c[ 2 ], c[ 1 ] + c[ 2 ] ); };

	layout.buttons[ REPLAY_TAKE_BUTTON ] = box( GB_LOGO[ 0 ], GB_LOGO[ 1 ], GB_LOGO[ 2 ], GB_LOGO[ 3 ] );
	layout.buttons[ REPLAY_BACK_BUTTON ] = circle( GB_BACK );
	layout.buttons[ REPLAY_ON_BUTTON ] = circle( GB_FWD );
	layout.buttons[ REPLAY_VIEW_BUTTON ] = box( GB_PLAYER[ 0 ], GB_PLAYER[ 1 ], GB_PLAYER[ 2 ] - GB_PLAYER_ARROW, GB_PLAYER[ 3 ] );
	layout.buttons[ REPLAY_PAUSE_BUTTON ] = circle( GB_PAUSE );
	const Real segment = ( GB_SPEEDS[ 2 ] - GB_SPEEDS[ 0 ] ) / REPLAY_SPEED_COUNT;
	for( Int each = 0; each < REPLAY_SPEED_COUNT; each++ )
		layout.buttons[ REPLAY_FIRST_SPEED + each ] = box( GB_SPEEDS[ 0 ] + segment * each, GB_SPEEDS[ 1 ],
																											 GB_SPEEDS[ 0 ] + segment * ( each + 1 ), GB_SPEEDS[ 3 ] );
	layout.player = box( GB_PLAYER[ 0 ], GB_PLAYER[ 1 ], GB_PLAYER[ 2 ], GB_PLAYER[ 3 ] );
	layout.chevron = box( GB_PLAYER[ 2 ] - GB_PLAYER_ARROW, GB_PLAYER[ 1 ], GB_PLAYER[ 2 ], GB_PLAYER[ 3 ] );
	layout.stats = box( GB_STATS[ 0 ], GB_STATS[ 1 ], GB_STATS[ 2 ], GB_STATS[ 3 ] );
	layout.speeds = box( GB_SPEEDS[ 0 ], GB_SPEEDS[ 1 ], GB_SPEEDS[ 2 ], GB_SPEEDS[ 3 ] );
	layout.gear = circle( GB_GEAR );
	layout.track = box( GB_TRACK[ 0 ], GB_TRACK[ 2 ] - 2, GB_TRACK[ 1 ], GB_TRACK[ 2 ] + 2 );
	layout.clock.x = REAL_TO_INT_FLOOR( ox + GB_CLOCK[ 0 ] * u );
	layout.clock.y = REAL_TO_INT_FLOOR( oy + GB_CLOCK[ 1 ] * u );
	return layout;
}

/** Centred over the money readout, the middle of the command bar, at the bar's own scale. */
static ReplayStripLayout layOutReplayStrip( void )
{
	if( replayGlassOn() )
		return layOutGlassStrip();
	ReplayStripLayout layout;
	layout.glass = FALSE;
	layout.player = layout.chevron = layout.stats = layout.speeds = layout.gear = IRegion2D();
	layout.unit = ControlBarHudScale();
	const Real u = layout.unit;

	GameWindow *money = TheWindowManager->winGetWindowFromId( NULL,
		TheNameKeyGenerator->nameToKey( AsciiString( "ControlBar.wnd:ControlBarProBlockInputMoney" ) ) );
	ICoord2D above, aboveSize;
	money->winGetScreenPosition( &above.x, &above.y );
	money->winGetSize( &aboveSize.x, &aboveSize.y );

	const Int width = REAL_TO_INT_FLOOR( STRIP_WIDTH * u );
	const Int height = REAL_TO_INT_FLOOR( STRIP_HEIGHT * u );
	const Int pad = REAL_TO_INT_FLOOR( STRIP_PAD * u );
	layout.strip.lo.x = above.x + aboveSize.x / 2 - width / 2;
	layout.strip.lo.y = above.y - REAL_TO_INT_FLOOR( STRIP_GAP * u ) - height;
	if( TheReplayStripPlaced )
	{
		layout.strip.lo.x = clamp( 0, TheReplayStripCorner.x, (Int)TheDisplay->getWidth() - width );
		layout.strip.lo.y = clamp( 0, TheReplayStripCorner.y, (Int)TheDisplay->getHeight() - height );
	}
	layout.strip.hi.x = layout.strip.lo.x + width;
	layout.strip.hi.y = layout.strip.lo.y + height;

	layout.clock.x = layout.strip.lo.x + pad;
	layout.clock.y = layout.strip.lo.y + pad;

	// the buttons right-aligned on the first row, the last speed at the right edge
	const Int rowTop = layout.strip.lo.y + pad;
	Int right = layout.strip.hi.x - pad;
	for( Int each = REPLAY_BUTTONS - 1; each >= 0; each-- )
	{
		IRegion2D &button = layout.buttons[ each ];
		button.hi.x = right;
		const Int buttonWidth = each < REPLAY_EXTRA_BUTTONS ? REPLAY_EXTRA_WIDTHS[ each ] : ( each == REPLAY_PAUSE_BUTTON ? PAUSE_WIDTH : SPEED_WIDTH );
		button.lo.x = right - REAL_TO_INT_FLOOR( buttonWidth * u );
		button.lo.y = rowTop;
		button.hi.y = rowTop + REAL_TO_INT_FLOOR( ROW_HEIGHT * u );
		right = button.lo.x - REAL_TO_INT_FLOOR( BUTTON_GAP * u );
	}

	layout.track.lo.x = layout.strip.lo.x + pad;
	layout.track.hi.x = layout.strip.hi.x - pad;
	layout.track.lo.y = rowTop + REAL_TO_INT_FLOOR( ( ROW_HEIGHT + STRIP_GAP ) * u );
	layout.track.hi.y = layout.track.lo.y + REAL_TO_INT_FLOOR( TRACK_HEIGHT * u );
	return layout;
}

static Bool regionHolds( const IRegion2D &region, Int x, Int y )
{
	return x >= region.lo.x && x < region.hi.x && y >= region.lo.y && y < region.hi.y;
}

/** Where a frame sits on the timeline */
static Int replayTrackX( const ReplayStripLayout &layout, UnsignedInt frame )
{
	const UnsignedInt length = replayLength();
	const Int width = layout.track.hi.x - layout.track.lo.x;
	return layout.track.lo.x + ( length > 0 ? (Int)( (Int64)width * min( frame, length ) / length ) : 0 );
}

/** 2026-11-22: the dot under the pointer, -1 for none.  It reaches a few pixels out from the dot, or
	* half the way to the next one where the dots stand closer than that (a long replay), and a little above
	* and below the timeline. */
static Int replayDotAt( const ReplayStripLayout &layout, Int x, Int y )
{
	const std::vector< UnsignedInt > &dots = InGameUI_replayDots();
	const UnsignedInt length = replayLength();
	if( dots.empty() || length == 0 )
		return -1;
	const Int slack = REAL_TO_INT_FLOOR( 4.0f * layout.unit );
	if( y < layout.track.lo.y - slack || y >= layout.track.hi.y + slack )
		return -1;
	const Int width = layout.track.hi.x - layout.track.lo.x;
	const Int spacing = (Int)( (Int64)width * ( 30 * LOGICFRAMES_PER_SECOND ) / length );
	const Int reach = max( 2, min( REAL_TO_INT_FLOOR( 7.0f * layout.unit ), spacing / 2 ) );
	Int best = -1, bestDistance = 0;
	for( size_t i = 0; i < dots.size(); ++i )
	{
		const Int distance = abs( x - replayTrackX( layout, dots[ i ] ) );
		if( distance <= reach && ( best < 0 || distance < bestDistance ) )
		{
			best = (Int)i;
			bestDistance = distance;
		}
	}
	return best;
}

/** 2026-11-22: the dot -30s or +30s goes to, -1 for none */
static Int replayStepDot( Bool back )
{
	const std::vector< UnsignedInt > &dots = InGameUI_replayDots();
	if( dots.empty() )
		return -1;
	const Int now = (Int)TheGameLogic->getFrame();
	if( back )
	{
		for( size_t i = dots.size(); i-- > 0; )
			if( (Int)dots[ i ] <= now - REPLAY_DOT_STEP_MIN )
				return (Int)dots[ i ];
		// within the first two seconds: back to the start
		return now > (Int)dots.front() ? (Int)dots.front() : -1;
	}
	for( size_t i = 0; i < dots.size(); ++i )
		if( (Int)dots[ i ] >= now + REPLAY_DOT_STEP_MIN )
			return (Int)dots[ i ];
	const UnsignedInt end = InGameUI_replayEndPoint();
	return end != 0 && (Int)end >= now + REPLAY_DOT_STEP_MIN ? (Int)end : -1;
}

void ReplayControl_resetPlace( void )
{
	TheReplayStripMoving = FALSE;
	TheReplayStripPlaced = FALSE;
}

static void jumpToReplayDot( UnsignedInt frame )
{
	TheInGameUI->runSpectatorAction( "replay:dot:" + std::to_string( frame ) );
}

static void endReplayStripDrag( void )
{
	TheReplayStripDragging = FALSE;
	const std::vector< UnsignedInt > &dots = InGameUI_replayDots();
	if( TheReplayStripDragDot >= 0 && TheReplayStripDragDot < (Int)dots.size() )
		jumpToReplayDot( dots[ TheReplayStripDragDot ] );
	TheReplayStripDragDot = -1;
}

static void setReplaySpeed( Int index )
{
	TheInGameUI->runSpectatorAction( "replay:speed:" + std::to_string( REPLAY_SPEEDS[ index ] ) );
}

//-------------------------------------------------------------------------------------------------
/** One speed up or down from the one lit, for the keys.  A speed that is none of the buttons' steps
	* from 1x. */
//-------------------------------------------------------------------------------------------------
void ReplayControlStepSpeed( Int step )
{
	const Int lit = replaySpeedIndex();
	const Int from = lit >= 0 ? lit : 1;
	setReplaySpeed( clamp( 0, from + step, REPLAY_SPEED_COUNT - 1 ) );
}

/** the replay is behind the human player's eyes */
static Bool replayInPlayerView( void )
{
	const Player *watched = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
	return watched != NULL && watched->getPlayerType() == PLAYER_HUMAN;
}


//-------------------------------------------------------------------------------------------------
/* 2026-11-24: the advance load's own screen.  While a replay is run through for its rewind
	 points and then checked, the screen is EA's startup picture brought to life (the city lights'
	 sweep, the emblems' hologram, the EA badge's pulse, made in After Effects), with ADVANCED REPLAY
	 SYSTEM under the logo and a bar under that: as far as the load has come, the percentage and the
	 seconds left inside it, and under it how many of the machine's threads the game keeps busy and how
	 much of the RAM the rewind points hold.  Two files beside the exe:
	   ReplayLoadScreen.anim   the frames, the title and the bar's empty track in them; the startup
	                           picture's format (WinMain.cpp): LZ4, each frame its XOR with the one
	                           before, every frame's fingerprint checked before it is shown
	   ReplayLoadScreen.parts  the bar's fill and the lettering the live words are written in
	 A thread of its own, below the load's threads, builds the frames at their own pace by the clock and
	 puts each picture together (the frame, the fill as far as the load has come, the words the main
	 thread last worked out); the main thread only hands a finished picture to the texture, once, in one
	 upload straight into its Direct3D 11 copy (ls3: a lock had the whole 1024x1024 texture converted and
	 uploaded again, 2.2 ms a picture).  It is drawn as large as the screen's height allows and centred:
	 the picture keeps its own 4:3, never stretched, black beside it on a wide screen.  W3DDisplay paints
	 it last in each of the replay's pictures (one in thirty logic frames while it is prepared), over
	 everything the interface drew, and on its own between them when there is a new picture, so it
	 moves smoothly: at most 30 pictures a second, and those of its own only while they have taken under
	 2% of the load's time.
	 Without the files, or with ones that do not read right, the old black screen with its bar stays.
	 Nothing here is part of the game: no logic, no rewind point is touched. */
//-------------------------------------------------------------------------------------------------
extern double GameState_checkpointBytesInMemory( void );		// GameState.cpp
/// W3DDisplay.cpp sets it: a 32-bit video buffer (createVideoBuffer gives the movies 16 bits outside the intro)
VideoBuffer *(*TheTrueColourVideoBufferMaker)( void ) = NULL;
/// W3DDisplay.cpp sets it: a finished picture straight into that buffer's Direct3D 11 copy; FALSE when it cannot
Bool (*TheTrueColourVideoBufferWrite)( VideoBuffer *buffer, const void *rows, Int pitch, Int width, Int height ) = NULL;

namespace
{

const char *const LOAD_SCREEN_FRAMES = "ReplayLoadScreen.anim";
const char *const LOAD_SCREEN_PARTS = "ReplayLoadScreen.parts";
/// the check takes about this much of the run-through's time (tests of 2026-11-24: 81 s against 104 s)
const double LOAD_CHECK_TO_RUN = 0.78;
/// the bar's share for the run-through: the rest is the check's
const double LOAD_RUN_SHARE = 1.0 / ( 1.0 + LOAD_CHECK_TO_RUN );
/// the screen's own pictures between the replay's, at most this often
const double LOAD_PICTURE_SECONDS = 1.0 / 30.0;
/// the screen's own pictures between the replay's may take at most this share of the load's time
const double LOAD_PICTURE_BUDGET = 0.02;
/// how often the threads and the RAM are measured again
const double LOAD_NUMBERS_SECONDS = 0.5;
/// 2026-11-24 (day 2): the sweep goes round a little faster than every 5 seconds (the loop is 6)
const double LOAD_SWEEP_SECONDS = 4.5;

/* 2026-11-24 (day 2): the mouse lights the map.  The sweep keeps going as it is; where the
	 cursor is, the picture lights up as at its brightest (the city lights, the emblems' hologram, the EA
	 badge's glow: every pixel's brightest over the loop), a soft white light shines up from under the
	 map (more where the land is lighter), and the letters show a glow behind them that is not there
	 otherwise, their own colour mixed with white.  It comes up when the mouse moves, stays while it
	 keeps moving and three seconds after, then fades.  All of it on the frames' thread. */
const float LOAD_LIGHT_RADIUS = 95.0f;			///< picture pixels: the light's reach (its strength falls to a tenth here)
const float LOAD_LIGHT_UNDER = 0.12f;				///< the white from under the map, at its strongest
const float LOAD_LIGHT_GLOW = 0.9f;					///< the letters' glow
const double LOAD_LIGHT_HOLD_SECONDS = 3.0;	///< it stays this long after the mouse stops
const double LOAD_LIGHT_RISE_SECONDS = 0.25;
const double LOAD_LIGHT_FADE_SECONDS = 1.5;
/// the time left eases toward each new estimate over about this long, so it does not jump
const double LOAD_LEFT_EASE_SECONDS = 2.0;

struct LoadGlyph
{
	Int advance256;		///< 1/256 pixels
	Int width;
	std::vector< UnsignedByte > bgra;		///< straight alpha
};

struct LoadFont
{
	Int boxHeight;
	Int pad256;
	std::map< UnsignedInt, LoadGlyph > glyphs;
};

/// The fill and the live words as the main thread last worked them out; the frames' thread puts them
/// into every picture it makes
struct LoadWords
{
	UnsignedInt version;		///< raised each time anything in it changes
	Int fillWidth;				///< pixels of the bar filled
	char bar[ 48 ];				///< inside the bar: "37% (116 S LEFT)"
	char threads[ 32 ];		///< under it on the left: "THREADS 6 / 32"; empty until first measured
	char ram[ 32 ];				///< under it on the right: "RAM 20.8 GB"
	float lightX, lightY;		///< the cursor in the picture's own pixels
	float lightStrength;		///< 0: no light
};

typedef std::chrono::steady_clock LoadClock;

static double loadSecondsBetween( const LoadClock::time_point &from, const LoadClock::time_point &to )
{
	return std::chrono::duration< double >( to - from ).count();
}

/** A frame's fingerprint, as WinMain.cpp's: its 64-bit words, each times its own odd number, summed */
static unsigned long long loadFingerprint( const char *pixels, Int bytes )
{
	const unsigned long long *word = (const unsigned long long *)pixels;
	unsigned long long sum = 0;
	for( Int i = 0; i < bytes / 8; ++i )
		sum += word[ i ] * ( 2ULL * (unsigned long long)i + 1ULL );
	return sum;
}

static Bool loadReadWhole( const char *name, std::vector< char > &data )
{
	FILE *file = fopen( name, "rb" );
	if( file == NULL )
		return FALSE;
	fseek( file, 0, SEEK_END );
	const long size = ftell( file );
	fseek( file, 0, SEEK_SET );
	if( size <= 0 || size > 512L * 1024 * 1024 )
	{
		fclose( file );
		return FALSE;
	}
	data.resize( (size_t)size );
	const size_t got = fread( &data[ 0 ], 1, (size_t)size, file );
	fclose( file );
	return got == (size_t)size;
}

class ReplayLoadScreen
{
public:
	ReplayLoadScreen() : m_state( UNTRIED ), m_stopThread( false ), m_serial( 0 ), m_shownSerial( 0 ), m_fastWrite( TRUE ),
		m_buffer( NULL ), m_havePicture( FALSE ), m_prepared( 0.0f ), m_checking( FALSE ),
		m_runStartedAt( -1.0 ), m_checkStartedAt( -1.0 ), m_runSeconds( -1.0 ), m_left( 0.0 ), m_haveLeft( FALSE ),
		m_leftAt( 0.0 ), m_threads( -1 ), m_ram( 0.0 ), m_numbersAt( -1.0 ), m_lastCpu( 0 ), m_lastWall( 0.0 ),
		m_paints( 0 ), m_paintSeconds( 0.0 ), m_alonePictures( 0 ), m_aloneSeconds( 0.0 ), m_replayPictures( 0 ),
		m_replaySeconds( 0.0 ), m_uploads( 0 ), m_uploadSeconds( 0.0 ), m_lightReady( false ), m_drawX( 0 ), m_drawY( 0 ),
		m_drawW( 1 ), m_drawH( 1 ), m_lastMouseX( -100000 ), m_lastMouseY( -100000 ), m_lastMoveAt( -100.0 ), m_lightAt( 0.0 ),
		m_lightStrength( 0.0f ), m_lightX( 0.0f ), m_lightY( 0.0f ), m_autoTestLight( FALSE )
	{
		memset( &m_words, 0, sizeof( m_words ) );
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		m_autoTestLight = spec != NULL && spec[ 0 ] != 0 && strcmp( spec, "0" ) != 0;
	}

	/** The screen is up for this much done, its files read and its texture made the first time;
		* FALSE when it cannot be, and then the old screen is drawn. */
	Bool show( Real prepared, Bool checking )
	{
		if( !begin() )
			return FALSE;
		m_prepared = prepared;
		m_checking = checking;
		return TRUE;
	}

	/** TRUE while the screen is up: W3DDisplay paints it last in the replay's pictures */
	Bool isUp( void ) const
	{
		return m_state == READY && InGameUI_replayPreparing( NULL );
	}

	/** TRUE when a picture of the screen's own is due: the frames' thread has a new one, a 30th of a
		* second or more after the last, and those pictures have taken under LOAD_PICTURE_BUDGET of the
		* load's time */
	Bool wantsPicture( void ) const
	{
		if( !m_havePicture || m_serial.load() == m_shownSerial || !isUp() )
			return FALSE;
		const LoadClock::time_point now = LoadClock::now();
		if( loadSecondsBetween( m_lastPicture, now ) < LOAD_PICTURE_SECONDS )
			return FALSE;
		return m_aloneSeconds < LOAD_PICTURE_BUDGET * loadSecondsBetween( m_started, now );
	}

	/** Paints the screen as far as the replay has come now */
	void paintNow( void )
	{
		Real prepared = m_prepared;
		if( InGameUI_replayPreparing( &prepared ) )
			m_prepared = prepared;
		m_checking = InGameUI_replayChecking();
		const LoadClock::time_point from = LoadClock::now();
		paint();
		m_paintSeconds += loadSecondsBetween( from, LoadClock::now() );
		++m_paints;
	}

	/** W3DDisplay: a picture of the screen's own took this long, Begin_Render to End_Render */
	void notePicture( double seconds )
	{
		m_aloneSeconds += seconds;
		++m_alonePictures;
		m_lastPicture = LoadClock::now();		// a picture that could not begin waits its turn as well
	}

	/** W3DDisplay: one of the replay's own pictures took this long while the screen covered it */
	void noteReplayPicture( double seconds )
	{
		m_replaySeconds += seconds;
		++m_replayPictures;
	}

	/** The load is over: the thread ends, the memory goes back; the next load starts afresh */
	void end( void )
	{
		if( m_state == UNTRIED )
			return;
		if( m_state == READY )
		{
			const double up = loadSecondsBetween( m_started, LoadClock::now() );
			DEBUG_LOG(( "REPLAY LOAD SCREEN: down after %.1f s; painted %u times (%.0f ms), %u new pictures handed to the texture (%.0f ms, %s), %u of the paints pictures of its own between the replay's (%.0f ms Begin_Render to End_Render, %.2f%% of the time it was up)\n",
				up, m_paints, m_paintSeconds * 1000.0, m_uploads, m_uploadSeconds * 1000.0,
				m_fastWrite ? "straight into its Direct3D 11 copy" : "through its lock", m_alonePictures, m_aloneSeconds * 1000.0,
				up > 0.0 ? 100.0 * m_aloneSeconds / up : 0.0 ));
			DEBUG_LOG(( "REPLAY LOAD SCREEN: the replay's own %u pictures under it took %.0f ms, the battlefield drawn under the screen included\n",
				m_replayPictures, m_replaySeconds * 1000.0 ));
		}
		endThread();
		if( m_buffer )
		{
			m_buffer->free();
			delete m_buffer;
			m_buffer = NULL;
		}
		std::vector< char >().swap( m_data );
		std::vector< char >().swap( m_picture );
		m_state = UNTRIED;
		m_havePicture = FALSE;
		m_runStartedAt = m_checkStartedAt = m_runSeconds = -1.0;
		m_haveLeft = FALSE;
		m_threads = -1;
		m_numbersAt = -1.0;
		m_paints = m_alonePictures = m_replayPictures = m_uploads = 0;
		m_paintSeconds = m_aloneSeconds = m_replaySeconds = m_uploadSeconds = 0.0;
		memset( &m_words, 0, sizeof( m_words ) );
		m_lightReady = false;
		std::vector< UnsignedByte >().swap( m_lit );
		std::vector< UnsignedByte >().swap( m_glow );
		std::vector< UnsignedByte >().swap( m_under );
		m_lastMouseX = m_lastMouseY = -100000;
		m_lastMoveAt = -100.0;
		m_lightStrength = 0.0f;
	}

private:
	enum State { UNTRIED, READY, UNUSABLE };

	/** The files read and checked, the texture made and the thread started, the first time; FALSE for
		* good once anything of it fails (the reason in the log) */
	Bool begin( void )
	{
		if( m_state == READY )
			return TRUE;
		if( m_state == UNUSABLE )
			return FALSE;
		m_state = UNUSABLE;
		const char *why = loadFiles();
		if( why == NULL )
		{
			if( TheTrueColourVideoBufferMaker != NULL )
				m_buffer = TheTrueColourVideoBufferMaker();
			if( m_buffer == NULL || m_buffer->format() != VideoBuffer::TYPE_X8R8G8B8 || !m_buffer->allocate( m_width, m_height ) )
				why = "no 32-bit texture for it";
		}
		if( why != NULL )
		{
			DEBUG_LOG(( "REPLAY LOAD SCREEN: the old one stays: %s\n", why ));
			if( m_buffer )
			{
				m_buffer->free();
				delete m_buffer;
				m_buffer = NULL;
			}
			std::vector< char >().swap( m_data );
			return FALSE;
		}
		m_started = LoadClock::now();
		memset( &m_words, 0, sizeof( m_words ) );
		m_picture.assign( (size_t)m_raw, 0 );
		composePicture( m_picture, m_base, m_words );		// the first, before the thread runs
		m_serial = 1;
		m_shownSerial = 0;
		m_fastWrite = TRUE;
		m_stopThread = false;
		m_thread = std::thread( &ReplayLoadScreen::buildFrames, this );
#if defined(_WIN32)
		// below the load's own threads: the frames wait for a free core, never the load for the frames
		SetThreadPriority( (HANDLE)m_thread.native_handle(), THREAD_PRIORITY_BELOW_NORMAL );
#endif
		m_state = READY;
		DEBUG_LOG(( "REPLAY LOAD SCREEN: up, %u frames of %ux%u at %u/%u a second, drawn as large as the screen's height allows\n",
			m_frames, m_width, m_height, m_fpsNum, m_fpsDen ));
		return TRUE;
	}

	/** NULL when both files are read and right, otherwise what is wrong */
	const char *loadFiles( void )
	{
		if( !loadReadWhole( LOAD_SCREEN_FRAMES, m_data ) )
			return "no ReplayLoadScreen.anim";
		const size_t HEAD = 8 + 6 * sizeof( UnsignedInt );
		if( m_data.size() < HEAD || memcmp( &m_data[ 0 ], "ZHSPLSH3", 8 ) != 0 )
			return "ReplayLoadScreen.anim is not frames this game reads";
		UnsignedInt head[ 6 ];
		memcpy( head, &m_data[ 8 ], sizeof( head ) );
		m_width = head[ 0 ]; m_height = head[ 1 ]; m_frames = head[ 2 ]; m_fpsNum = head[ 3 ]; m_fpsDen = head[ 4 ];
		const UnsignedInt rawBytes = head[ 5 ];
		if( m_width != 800 || m_height != 600 || m_frames < 1 || m_frames > 100000 || m_fpsNum < 1 || m_fpsNum > 240
				|| m_fpsDen < 1 || rawBytes != m_width * m_height * 4
				|| HEAD + (size_t)m_frames * ( sizeof( UnsignedInt ) + sizeof( unsigned long long ) ) > m_data.size() )
			return "ReplayLoadScreen.anim has sizes it cannot have";
		m_raw = (Int)rawBytes;
		m_frameAt.clear(); m_frameBytes.clear(); m_framePrint.clear();
		const size_t printsAt = HEAD + (size_t)m_frames * sizeof( UnsignedInt );
		size_t at = printsAt + (size_t)m_frames * sizeof( unsigned long long );
		const UnsignedInt mostPacked = (UnsignedInt)LZ4_compressBound( m_raw );
		for( UnsignedInt i = 0; i < m_frames; ++i )
		{
			UnsignedInt packed;
			unsigned long long print;
			memcpy( &packed, &m_data[ HEAD + i * sizeof( UnsignedInt ) ], sizeof( packed ) );
			memcpy( &print, &m_data[ printsAt + i * sizeof( unsigned long long ) ], sizeof( print ) );
			if( packed < 1 || packed > mostPacked || at + packed > m_data.size() )
				return "ReplayLoadScreen.anim's frames do not fit in it";
			m_frameAt.push_back( at );
			m_frameBytes.push_back( (Int)packed );
			m_framePrint.push_back( print );
			at += packed;
		}
		if( at != m_data.size() )
			return "ReplayLoadScreen.anim has more in it than its frames";
		m_base.assign( (size_t)m_raw, 0 );
		if( LZ4_decompress_safe( &m_data[ m_frameAt[ 0 ] ], &m_base[ 0 ], m_frameBytes[ 0 ], m_raw ) != m_raw
				|| loadFingerprint( &m_base[ 0 ], m_raw ) != m_framePrint[ 0 ] )
			return "ReplayLoadScreen.anim's first frame is not as it was made";

		std::vector< char > parts;
		if( !loadReadWhole( LOAD_SCREEN_PARTS, parts ) )
			return "no ReplayLoadScreen.parts";
		size_t pos = 0;
		if( !partsTake( parts, pos, 8 ) || memcmp( &parts[ 0 ], "ZHLOADP1", 8 ) != 0 )
			return "ReplayLoadScreen.parts is not parts this game reads";
		Int box[ 4 ];
		if( !partsInts( parts, pos, box, 4 ) )
			return "ReplayLoadScreen.parts ends early";
		m_barX = box[ 0 ]; m_barY = box[ 1 ]; m_barW = box[ 2 ]; m_barH = box[ 3 ];
		if( m_barX < 0 || m_barY < 0 || m_barW < 1 || m_barH < 1 || m_barX + m_barW > (Int)m_width || m_barY + m_barH > (Int)m_height )
			return "ReplayLoadScreen.parts' bar is off the picture";
		const size_t fillBytes = (size_t)m_barW * m_barH * 4;
		if( !partsTake( parts, pos, fillBytes ) )
			return "ReplayLoadScreen.parts ends early";
		m_fill.assign( (UnsignedByte *)&parts[ pos - fillBytes ], (UnsignedByte *)&parts[ pos ] );
		Int fontCount;
		if( !partsInts( parts, pos, &fontCount, 1 ) || fontCount < 2 )
			return "ReplayLoadScreen.parts has too few letterings";
		for( Int f = 0; f < fontCount; ++f )
		{
			Int head3[ 3 ];
			if( !partsInts( parts, pos, head3, 3 ) || head3[ 0 ] < 1 || head3[ 0 ] > 64 || head3[ 2 ] < 1 || head3[ 2 ] > 256 )
				return "ReplayLoadScreen.parts' lettering is not as it should be";
			LoadFont font;
			font.boxHeight = head3[ 0 ];
			font.pad256 = head3[ 1 ];
			for( Int g = 0; g < head3[ 2 ]; ++g )
			{
				Int glyph3[ 3 ];
				if( !partsInts( parts, pos, glyph3, 3 ) || glyph3[ 2 ] < 1 || glyph3[ 2 ] > 128 )
					return "ReplayLoadScreen.parts' letters are not as they should be";
				const size_t bytes = (size_t)glyph3[ 2 ] * font.boxHeight * 4;
				if( !partsTake( parts, pos, bytes ) )
					return "ReplayLoadScreen.parts ends early";
				LoadGlyph &glyph = font.glyphs[ (UnsignedInt)glyph3[ 0 ] ];
				glyph.advance256 = glyph3[ 1 ];
				glyph.width = glyph3[ 2 ];
				glyph.bgra.assign( (UnsignedByte *)&parts[ pos - bytes ], (UnsignedByte *)&parts[ pos ] );
			}
			if( f < 2 )
				m_fonts[ f ] = font;
		}
		if( !partsInts( parts, pos, &m_statsY, 1 ) || m_statsY < 0 || m_statsY + m_fonts[ 1 ].boxHeight > (Int)m_height )
			return "ReplayLoadScreen.parts' line under the bar is off the picture";
		return NULL;
	}

	static Bool partsTake( const std::vector< char > &parts, size_t &pos, size_t bytes )
	{
		if( pos + bytes > parts.size() )
			return FALSE;
		pos += bytes;
		return TRUE;
	}

	static Bool partsInts( const std::vector< char > &parts, size_t &pos, Int *to, Int count )
	{
		if( !partsTake( parts, pos, (size_t)count * 4 ) )
			return FALSE;
		memcpy( to, &parts[ pos - (size_t)count * 4 ], (size_t)count * 4 );
		return TRUE;
	}

	/** The thread: frame after frame at the frames' own pace, each built from the one before and
		* checked against its fingerprint, then the picture put together from it with the fill and the
		* words the main thread last handed over, and handed over in turn.  A frame that is not as it was
		* made keeps the last good one on the screen (its change undone); the fill and the words still move. */
	void buildFrames( void )
	{
		std::vector< char > shown( m_base ), delta( (size_t)m_raw ), picture( (size_t)m_raw );
		UnsignedInt shownFrame = 0;
		long long lastIndex = 0;
		Bool framesGood = TRUE;
		UnsignedInt composedWords;
		{
			std::lock_guard< std::mutex > lock( m_latestMutex );
			composedWords = m_words.version;		// begin() put the first picture together with these
		}
		prepareLight();
		const double loopSeconds = (double)m_frames * m_fpsDen / m_fpsNum;
		const double pace = loopSeconds / LOAD_SWEEP_SECONDS;		// the sweep's round in LOAD_SWEEP_SECONDS
		while( !m_stopThread.load() )
		{
			Bool changed = FALSE;
			const double seconds = loadSecondsBetween( m_started, LoadClock::now() );
			const long long index = (long long)( seconds * pace * (double)m_fpsNum / (double)m_fpsDen );
			if( framesGood && index != lastIndex )
			{
				lastIndex = index;
				const UnsignedInt frame = (UnsignedInt)( index % m_frames );
				if( frame < shownFrame )
				{
					memcpy( &shown[ 0 ], &m_base[ 0 ], (size_t)m_raw );
					shownFrame = 0;
					changed = TRUE;
				}
				while( shownFrame < frame )
				{
					const UnsignedInt next = shownFrame + 1;
					if( LZ4_decompress_safe( &m_data[ m_frameAt[ next ] ], &delta[ 0 ], m_frameBytes[ next ], m_raw ) != m_raw )
					{
						framesGood = FALSE;
						break;
					}
					const unsigned long long *d = (const unsigned long long *)&delta[ 0 ];
					unsigned long long *w = (unsigned long long *)&shown[ 0 ];
					for( Int i = 0; i < m_raw / 8; ++i )
						w[ i ] ^= d[ i ];
					if( loadFingerprint( &shown[ 0 ], m_raw ) != m_framePrint[ next ] )
					{
						for( Int i = 0; i < m_raw / 8; ++i )
							w[ i ] ^= d[ i ];		// back to the last good frame
						framesGood = FALSE;
						break;
					}
					shownFrame = next;
					changed = TRUE;
				}
			}
			LoadWords words;
			{
				std::lock_guard< std::mutex > lock( m_latestMutex );
				words = m_words;
			}
			if( changed || words.version != composedWords )
			{
				composePicture( picture, shown, words );
				composedWords = words.version;
				std::lock_guard< std::mutex > lock( m_latestMutex );
				m_picture.swap( picture );		// the main thread reads it only under the lock
				++m_serial;
			}
			std::this_thread::sleep_for( std::chrono::milliseconds( 3 ) );
		}
	}

	/** One picture: the frame with every pixel opaque (the texture's Direct3D 11 copy reads the fourth
		* byte as alpha), the cursor's light, the fill as far as the load has come, and the words */
	void composePicture( std::vector< char > &picture, const std::vector< char > &frame, const LoadWords &words ) const
	{
		const UnsignedInt *from = (const UnsignedInt *)&frame[ 0 ];
		UnsignedInt *to = (UnsignedInt *)&picture[ 0 ];
		const Int pixels = m_raw / 4;
		for( Int i = 0; i < pixels; ++i )
			to[ i ] = from[ i ] | 0xFF000000u;
		const Bool lit = words.lightStrength > 0.002f && m_lightReady.load();
		if( lit )
			applyCursorLight( picture, frame, words );
		char *rows = &picture[ 0 ];
		const Int pitch = (Int)m_width * 4;
		for( Int y = 0; y < m_barH; ++y )
			for( Int x = 0; x < words.fillWidth && x < m_barW; ++x )
				blendPixel( rows, pitch, m_barX + x, m_barY + y, &m_fill[ ( (size_t)y * m_barW + x ) * 4 ] );
		const LoadWords *light = lit ? &words : NULL;
		if( words.bar[ 0 ] != 0 )
		{
			const Int barWordsW = textWidth( m_fonts[ 0 ], words.bar );
			writeText( rows, pitch, m_fonts[ 0 ], words.bar, m_barX + ( m_barW - barWordsW ) / 2, m_barY + ( m_barH - m_fonts[ 0 ].boxHeight ) / 2, light );
		}
		if( words.threads[ 0 ] != 0 )
			writeText( rows, pitch, m_fonts[ 1 ], words.threads, m_barX - m_fonts[ 1 ].pad256 / 256, m_statsY, light );
		if( words.ram[ 0 ] != 0 )
		{
			const Int ramW = textWidth( m_fonts[ 1 ], words.ram );
			writeText( rows, pitch, m_fonts[ 1 ], words.ram, m_barX + m_barW - ramW + m_fonts[ 1 ].pad256 / 256, m_statsY, light );
		}
	}

	/** The pictures behind the cursor's light, once, from every frame of the loop: each pixel at its
		* brightest; the glow of the letters and bright details (what stands above 120 in brightness,
		* blurred twice, half its own colour and half white); how much of the white from under the map
		* each pixel lets through (a quarter, up to all of it where the land is lightest) */
	void prepareLight( void )
	{
		const size_t pixels = (size_t)m_width * m_height;
		std::vector< char > scan( m_base ), delta( (size_t)m_raw );
		m_lit.assign( (UnsignedByte *)&m_base[ 0 ], (UnsignedByte *)&m_base[ 0 ] + m_raw );
		for( UnsignedInt next = 1; next < m_frames && !m_stopThread.load(); ++next )
		{
			if( LZ4_decompress_safe( &m_data[ m_frameAt[ next ] ], &delta[ 0 ], m_frameBytes[ next ], m_raw ) != m_raw )
				return;		// no light rather than a light from frames that are not as they were made
			const unsigned long long *d = (const unsigned long long *)&delta[ 0 ];
			unsigned long long *w = (unsigned long long *)&scan[ 0 ];
			for( Int i = 0; i < m_raw / 8; ++i )
				w[ i ] ^= d[ i ];
			if( loadFingerprint( &scan[ 0 ], m_raw ) != m_framePrint[ next ] )
				return;
			const UnsignedByte *f = (const UnsignedByte *)&scan[ 0 ];
			for( Int i = 0; i < m_raw; ++i )
				if( f[ i ] > m_lit[ i ] )
					m_lit[ i ] = f[ i ];
		}
		if( m_stopThread.load() )
			return;
		// the letters' glow
		std::vector< float > bright( pixels * 3 ), tight, wide;	// not "small": windows.h (rpcndr.h) defines that as char
		m_under.resize( pixels );
		for( size_t i = 0; i < pixels; ++i )
		{
			const UnsignedByte *l = &m_lit[ i * 4 ];
			const float lum = l[ 0 ] * 0.114f + l[ 1 ] * 0.587f + l[ 2 ] * 0.299f;
			float above = ( lum - 120.0f ) / 135.0f;
			above = above < 0.0f ? 0.0f : ( above > 1.0f ? 1.0f : above );
			for( Int c = 0; c < 3; ++c )
				bright[ i * 3 + c ] = above * l[ c ];
			m_under[ i ] = (UnsignedByte)( ( 0.25f + 0.75f * lum / 255.0f ) * 255.0f + 0.5f );
		}
		tight = bright;
		wide = bright;
		loadBlur( tight, (Int)m_width, (Int)m_height, 2 );		// about a 3 pixel Gaussian
		loadBlur( wide, (Int)m_width, (Int)m_height, 7 );		// about an 8 pixel one
		m_glow.resize( pixels * 3 );
		for( size_t i = 0; i < pixels; ++i )
		{
			float bloom[ 3 ];
			for( Int c = 0; c < 3; ++c )
				bloom[ c ] = tight[ i * 3 + c ] * 1.6f + wide[ i * 3 + c ];
			const float lum = bloom[ 0 ] * 0.114f + bloom[ 1 ] * 0.587f + bloom[ 2 ] * 0.299f;
			for( Int c = 0; c < 3; ++c )
			{
				const float v = 0.55f * bloom[ c ] + 0.45f * lum;
				m_glow[ i * 3 + c ] = (UnsignedByte)( v > 255.0f ? 255.0f : v );
			}
		}
		m_lightReady = true;
	}

	/** Three box blurs of this radius over each of the three colours, across then down: close to a
		* Gaussian.  Edges repeat their last pixel. */
	static void loadBlur( std::vector< float > &plane, Int w, Int h, Int radius )
	{
		std::vector< float > line( (size_t)( w > h ? w : h ) );
		const float scale = 1.0f / ( 2 * radius + 1 );
		for( Int pass = 0; pass < 3; ++pass )
			for( Int c = 0; c < 3; ++c )
			{
				for( Int y = 0; y < h; ++y )
				{
					float sum = 0.0f;
					for( Int k = -radius; k <= radius; ++k )
						sum += plane[ ( (size_t)y * w + ( k < 0 ? 0 : ( k >= w ? w - 1 : k ) ) ) * 3 + c ];
					for( Int x = 0; x < w; ++x )
					{
						line[ x ] = sum * scale;
						const Int out = x - radius < 0 ? 0 : x - radius;
						const Int in = x + radius + 1 >= w ? w - 1 : x + radius + 1;
						sum += plane[ ( (size_t)y * w + in ) * 3 + c ] - plane[ ( (size_t)y * w + out ) * 3 + c ];
					}
					for( Int x = 0; x < w; ++x )
						plane[ ( (size_t)y * w + x ) * 3 + c ] = line[ x ];
				}
				for( Int x = 0; x < w; ++x )
				{
					float sum = 0.0f;
					for( Int k = -radius; k <= radius; ++k )
						sum += plane[ ( (size_t)( k < 0 ? 0 : ( k >= h ? h - 1 : k ) ) * w + x ) * 3 + c ];
					for( Int y = 0; y < h; ++y )
					{
						line[ y ] = sum * scale;
						const Int out = y - radius < 0 ? 0 : y - radius;
						const Int in = y + radius + 1 >= h ? h - 1 : y + radius + 1;
						sum += plane[ ( (size_t)in * w + x ) * 3 + c ] - plane[ ( (size_t)out * w + x ) * 3 + c ];
					}
					for( Int y = 0; y < h; ++y )
						plane[ ( (size_t)y * w + x ) * 3 + c ] = line[ y ];
				}
			}
	}

	/** The cursor's light into the picture (which holds the frame, opaque): the frame at its brightest,
		* the letters' glow and the white from under the map, by how near the cursor each pixel is.  The
		* falloffs are Gaussian and split into across and down, so a pixel costs a few multiplications. */
	void applyCursorLight( std::vector< char > &picture, const std::vector< char > &frame, const LoadWords &words ) const
	{
		const float radius = LOAD_LIGHT_RADIUS;
		const float underRadius = LOAD_LIGHT_RADIUS * 1.25f;		// the white spreads a little wider, softer
		const float reach = underRadius * 1.6f;
		const Int x0 = (Int)( words.lightX - reach ) < 0 ? 0 : (Int)( words.lightX - reach );
		const Int y0 = (Int)( words.lightY - reach ) < 0 ? 0 : (Int)( words.lightY - reach );
		const Int x1 = (Int)( words.lightX + reach ) >= (Int)m_width ? (Int)m_width - 1 : (Int)( words.lightX + reach );
		const Int y1 = (Int)( words.lightY + reach ) >= (Int)m_height ? (Int)m_height - 1 : (Int)( words.lightY + reach );
		if( x1 < x0 || y1 < y0 )
			return;
		const float k = 2.3f / ( radius * radius );
		const float ku = 2.3f / ( underRadius * underRadius );
		std::vector< float > across( (size_t)( x1 - x0 + 1 ) ), acrossUnder( across.size() );
		for( Int x = x0; x <= x1; ++x )
		{
			const float dx = (float)x - words.lightX;
			across[ x - x0 ] = expf( -dx * dx * k );
			acrossUnder[ x - x0 ] = expf( -dx * dx * ku );
		}
		const float white = 255.0f * LOAD_LIGHT_UNDER / 255.0f;
		for( Int y = y0; y <= y1; ++y )
		{
			const float dy = (float)y - words.lightY;
			const float down = expf( -dy * dy * k ) * words.lightStrength;
			const float downUnder = expf( -dy * dy * ku ) * words.lightStrength;
			if( downUnder < 0.002f )
				continue;
			for( Int x = x0; x <= x1; ++x )
			{
				const float w = down * across[ x - x0 ];
				const float wu = downUnder * acrossUnder[ x - x0 ];
				if( wu < 0.002f )
					continue;
				const size_t i = (size_t)y * m_width + x;
				const UnsignedByte *f = (const UnsignedByte *)&frame[ i * 4 ];
				const UnsignedByte *l = &m_lit[ i * 4 ];
				const UnsignedByte *g = &m_glow[ i * 3 ];
				UnsignedByte *o = (UnsignedByte *)&picture[ i * 4 ];
				const float under = wu * white * m_under[ i ];
				for( Int c = 0; c < 3; ++c )
				{
					const float rise = l[ c ] > f[ c ] ? (float)( l[ c ] - f[ c ] ) : 0.0f;
					const float v = f[ c ] + w * ( rise + LOAD_LIGHT_GLOW * g[ c ] ) + under;
					o[ c ] = (UnsignedByte)( v > 255.0f ? 255.0f : v );
				}
			}
		}
	}

	/** The fill and the words as they stand now, handed to the frames' thread when anything in them changed */
	void publishWords( Real share )
	{
		LoadWords words;
		memset( &words, 0, sizeof( words ) );
		words.fillWidth = (Int)( (Real)m_barW * share + 0.5f );
		if( words.fillWidth > m_barW )
			words.fillWidth = m_barW;
		const Int percent = (Int)( share * 100.0f );
		if( m_haveLeft )
		{
			const Int left = (Int)( m_left + 0.5 );
			if( left >= 600 )
				snprintf( words.bar, sizeof( words.bar ), "%d%% (%d:%02d LEFT)", percent, left / 60, left % 60 );
			else
				snprintf( words.bar, sizeof( words.bar ), "%d%% (%d S LEFT)", percent, left );
		}
		else
			snprintf( words.bar, sizeof( words.bar ), "%d%%", percent );
		if( m_threads >= 0 )
			snprintf( words.threads, sizeof( words.threads ), "THREADS %d / %u", m_threads, std::thread::hardware_concurrency() );
		snprintf( words.ram, sizeof( words.ram ), "RAM %.1f GB", m_ram );
		words.lightX = m_lightX;
		words.lightY = m_lightY;
		words.lightStrength = m_lightStrength;
		std::lock_guard< std::mutex > lock( m_latestMutex );
		if( words.fillWidth != m_words.fillWidth || strcmp( words.bar, m_words.bar ) != 0
				|| strcmp( words.threads, m_words.threads ) != 0 || strcmp( words.ram, m_words.ram ) != 0
				|| words.lightX != m_words.lightX || words.lightY != m_words.lightY || words.lightStrength != m_words.lightStrength )
		{
			words.version = m_words.version + 1;
			m_words = words;
		}
	}

	void endThread( void )
	{
		if( m_thread.joinable() )
		{
			m_stopThread = true;
			m_thread.join();
		}
	}

	/** One picture of the screen: the newest picture the frames' thread has finished goes into the
		* texture (once), then it is drawn as large as the screen's height allows, centred, black round it */
	void paint( void )
	{
		const LoadClock::time_point now = LoadClock::now();
		const double seconds = loadSecondsBetween( m_started, now );
		const Real share = m_checking ? (Real)( LOAD_RUN_SHARE + ( 1.0 - LOAD_RUN_SHARE ) * clampTo01( m_prepared ) )
			: (Real)( LOAD_RUN_SHARE * clampTo01( m_prepared ) );
		estimateLeft( seconds );
		measureNumbers( seconds );
		placePicture();
		followCursor( seconds );
		publishWords( share );

		{
			std::lock_guard< std::mutex > lock( m_latestMutex );
			const UnsignedInt serial = m_serial.load();
			if( serial != m_shownSerial )
			{
				const LoadClock::time_point from = LoadClock::now();
				Bool written = FALSE;
				if( m_fastWrite && TheTrueColourVideoBufferWrite != NULL )
					written = TheTrueColourVideoBufferWrite( m_buffer, &m_picture[ 0 ], (Int)m_width * 4, (Int)m_width, (Int)m_height );
				if( !written )
				{
					if( m_fastWrite )
					{
						m_fastWrite = FALSE;
						DEBUG_LOG(( "REPLAY LOAD SCREEN: no direct upload here; the texture is written through its lock\n" ));
					}
					char *texture = (char *)m_buffer->lock();
					if( texture != NULL )
					{
						const Int pitch = (Int)m_buffer->pitch();
						for( UnsignedInt y = 0; y < m_height; ++y )
							memcpy( texture + (size_t)y * pitch, &m_picture[ (size_t)y * m_width * 4 ], (size_t)m_width * 4 );
						m_buffer->unlock();
					}
				}
				m_shownSerial = serial;
				m_uploadSeconds += loadSecondsBetween( from, LoadClock::now() );
				++m_uploads;
			}
		}

		TheDisplay->drawFillRect( 0, 0, (Int)TheDisplay->getWidth(), (Int)TheDisplay->getHeight(), GameMakeColor( 0, 0, 0, 255 ) );
		TheDisplay->drawVideoBuffer( m_buffer, m_drawX, m_drawY, m_drawX + m_drawW, m_drawY + m_drawH );
		m_lastPicture = now;
		m_havePicture = TRUE;
	}

	/** Where the picture goes: as large as fits, its own shape kept, centred */
	void placePicture( void )
	{
		const Int sw = (Int)TheDisplay->getWidth();
		const Int sh = (Int)TheDisplay->getHeight();
		Int dh = sh;
		Int dw = (Int)( (Int64)sh * m_width / m_height );
		if( dw > sw )
		{
			dw = sw;
			dh = (Int)( (Int64)sw * m_height / m_width );
		}
		m_drawX = ( sw - dw ) / 2;
		m_drawY = ( sh - dh ) / 2;
		m_drawW = dw > 0 ? dw : 1;
		m_drawH = dh > 0 ? dh : 1;
	}

	/** The cursor's light: where the cursor is on the picture, and how strong (up in a quarter of a
		* second while the mouse moves, down over a second and a half from three seconds after it stopped).
		* In the automatic test nobody moves the mouse, so the light goes round the map by itself. */
	void followCursor( double seconds )
	{
		const double step = m_lightAt > 0.0 && seconds > m_lightAt ? seconds - m_lightAt : 0.0;
		m_lightAt = seconds;
		Real targetX = m_lightX, targetY = m_lightY;
		Bool moving = FALSE;
		if( m_autoTestLight )
		{
			targetX = (Real)( m_width * ( 0.5 + 0.38 * sin( seconds * 0.45 ) ) );
			targetY = (Real)( m_height * ( 0.5 + 0.33 * sin( seconds * 0.71 + 1.0 ) ) );
			moving = TRUE;
		}
		else if( TheMouse != NULL )
		{
			const MouseIO *mouse = TheMouse->getMouseStatus();
			if( mouse->pos.x != m_lastMouseX || mouse->pos.y != m_lastMouseY )
			{
				if( m_lastMouseX != -100000 )
					m_lastMoveAt = seconds;		// the first look is where it was, not a move
				m_lastMouseX = mouse->pos.x;
				m_lastMouseY = mouse->pos.y;
			}
			targetX = (Real)( mouse->pos.x - m_drawX ) * m_width / m_drawW;
			targetY = (Real)( mouse->pos.y - m_drawY ) * m_height / m_drawH;
			moving = seconds - m_lastMoveAt < LOAD_LIGHT_HOLD_SECONDS;
		}
		m_lightX = targetX;
		m_lightY = targetY;
		if( moving )
			m_lightStrength += (float)( step / LOAD_LIGHT_RISE_SECONDS );
		else
			m_lightStrength -= (float)( step / LOAD_LIGHT_FADE_SECONDS );
		m_lightStrength = m_lightStrength < 0.0f ? 0.0f : ( m_lightStrength > 1.0f ? 1.0f : m_lightStrength );
	}

	static Real clampTo01( Real v ) { return v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v ); }

	/** The seconds left: from how fast this part has gone, with the check counted on as 0.78 of the
		* run-through, eased so it counts down evenly rather than jumping with every busy moment */
	void estimateLeft( double seconds )
	{
		double target = -1.0;
		if( !m_checking )
		{
			if( m_runStartedAt < 0.0 )
				m_runStartedAt = seconds;
			const double elapsed = seconds - m_runStartedAt;
			if( m_prepared > 0.02f && elapsed > 3.0 )
			{
				const double runTotal = elapsed / (double)m_prepared;
				target = ( runTotal - elapsed ) + LOAD_CHECK_TO_RUN * runTotal;
			}
		}
		else
		{
			if( m_checkStartedAt < 0.0 )
			{
				m_checkStartedAt = seconds;
				if( m_runStartedAt >= 0.0 )
					m_runSeconds = seconds - m_runStartedAt;
			}
			const double elapsed = seconds - m_checkStartedAt;
			if( m_prepared > 0.02f && elapsed > 2.0 )
				target = elapsed * ( 1.0 - (double)m_prepared ) / (double)m_prepared;
			else if( m_runSeconds > 0.0 )
				target = LOAD_CHECK_TO_RUN * m_runSeconds - elapsed;
		}
		if( target < 0.0 )
		{
			if( m_haveLeft )
			{
				m_left -= seconds - m_leftAt;
				if( m_left < 0.0 )
					m_left = 0.0;
				m_leftAt = seconds;
			}
			return;
		}
		if( !m_haveLeft )
		{
			m_left = target;
			m_haveLeft = TRUE;
		}
		else
		{
			const double step = seconds - m_leftAt;
			m_left -= step;
			const double pull = step / LOAD_LEFT_EASE_SECONDS;
			m_left += ( target - m_left ) * ( pull > 1.0 ? 1.0 : pull );
			if( m_left < 0.0 )
				m_left = 0.0;
		}
		m_leftAt = seconds;
	}

	/** Twice a second: the threads the game keeps busy (its processor time over the wall's) and what
		* the rewind points take of the RAM */
	void measureNumbers( double seconds )
	{
		if( m_numbersAt >= 0.0 && seconds - m_numbersAt < LOAD_NUMBERS_SECONDS )
			return;
		m_ram = GameState_checkpointBytesInMemory() / 1073741824.0;
#if defined(_WIN32)
		FILETIME created, exited, kernel, user;
		if( GetProcessTimes( GetCurrentProcess(), &created, &exited, &kernel, &user ) )
		{
			const unsigned long long cpu = ( ( (unsigned long long)kernel.dwHighDateTime << 32 ) | kernel.dwLowDateTime )
				+ ( ( (unsigned long long)user.dwHighDateTime << 32 ) | user.dwLowDateTime );		// 100 ns
			if( m_numbersAt >= 0.0 && seconds > m_lastWall )
			{
				const double busy = (double)( cpu - m_lastCpu ) * 1.0e-7 / ( seconds - m_lastWall );
				m_threads = (Int)( busy + 0.5 );
			}
			m_lastCpu = cpu;
			m_lastWall = seconds;
		}
#endif
		m_numbersAt = seconds;
	}

	Int textWidth( const LoadFont &font, const char *text ) const
	{
		Int advance256 = 0;
		for( const char *c = text; *c; ++c )
		{
			std::map< UnsignedInt, LoadGlyph >::const_iterator it = font.glyphs.find( (UnsignedInt)(UnsignedByte)*c );
			if( it != font.glyphs.end() )
				advance256 += it->second.advance256;
		}
		return ( advance256 + 2 * font.pad256 ) / 256;
	}

	/** The words in the lettering, the box's top left corner at x, y, every letter blended in.  With the
		* cursor's light near (`light`), a glow behind each letter first: its own colour mixed with white,
		* spread a few pixels round it, as strong as the light is where it stands. */
	void writeText( char *texture, Int pitch, const LoadFont &font, const char *text, Int x, Int y, const LoadWords *light ) const
	{
		if( light != NULL )
		{
			const float k = 2.3f / ( LOAD_LIGHT_RADIUS * LOAD_LIGHT_RADIUS );
			Int advance256 = 0;
			for( const char *c = text; *c; ++c )
			{
				std::map< UnsignedInt, LoadGlyph >::const_iterator it = font.glyphs.find( (UnsignedInt)(UnsignedByte)*c );
				if( it == font.glyphs.end() )
					continue;
				const LoadGlyph &glyph = it->second;
				const Int gx = x + ( advance256 + 128 ) / 256;
				for( Int row = 0; row < font.boxHeight; ++row )
					for( Int col = 0; col < glyph.width; ++col )
					{
						const UnsignedByte *p = &glyph.bgra[ ( (size_t)row * glyph.width + col ) * 4 ];
						if( p[ 3 ] < 16 )
							continue;
						const float dx = (float)( gx + col ) - light->lightX;
						const float dy = (float)( y + row ) - light->lightY;
						// not "near": windows.h defines that as nothing
						const float closeness = light->lightStrength * expf( -( dx * dx + dy * dy ) * k ) * p[ 3 ] / 255.0f;
						if( closeness < 0.01f )
							continue;
						for( Int oy = -2; oy <= 2; ++oy )
							for( Int ox = -2; ox <= 2; ++ox )
							{
								const float spread = ( 3 - ( ox < 0 ? -ox : ox ) ) * ( 3 - ( oy < 0 ? -oy : oy ) ) / 9.0f;
								const Int px = gx + col + ox;
								const Int py = y + row + oy;
								if( px < 0 || py < 0 || px >= (Int)m_width || py >= (Int)m_height )
									continue;
								UnsignedByte *to = (UnsignedByte *)texture + (size_t)py * pitch + (size_t)px * 4;
								for( Int ch = 0; ch < 3; ++ch )
								{
									const float colour = 0.5f * p[ ch ] + 0.5f * 255.0f;
									const float v = to[ ch ] + closeness * spread * 0.22f * colour;
									to[ ch ] = (UnsignedByte)( v > 255.0f ? 255.0f : v );
								}
							}
					}
				advance256 += glyph.advance256;
			}
		}
		Int advance256 = 0;
		for( const char *c = text; *c; ++c )
		{
			std::map< UnsignedInt, LoadGlyph >::const_iterator it = font.glyphs.find( (UnsignedInt)(UnsignedByte)*c );
			if( it == font.glyphs.end() )
				continue;
			const LoadGlyph &glyph = it->second;
			const Int gx = x + ( advance256 + 128 ) / 256;
			for( Int row = 0; row < font.boxHeight; ++row )
				for( Int col = 0; col < glyph.width; ++col )
					blendPixel( texture, pitch, gx + col, y + row, &glyph.bgra[ ( (size_t)row * glyph.width + col ) * 4 ] );
			advance256 += glyph.advance256;
		}
	}

	void blendPixel( char *texture, Int pitch, Int x, Int y, const UnsignedByte *bgra ) const
	{
		if( x < 0 || y < 0 || x >= (Int)m_width || y >= (Int)m_height || bgra[ 3 ] == 0 )
			return;
		UnsignedByte *to = (UnsignedByte *)texture + (size_t)y * pitch + (size_t)x * 4;
		const UnsignedInt a = bgra[ 3 ];
		for( Int c = 0; c < 3; ++c )
			to[ c ] = (UnsignedByte)( ( to[ c ] * ( 255 - a ) + bgra[ c ] * a + 127 ) / 255 );
	}

	State m_state;
	// the frames
	std::vector< char > m_data, m_base;
	UnsignedInt m_width, m_height, m_frames, m_fpsNum, m_fpsDen;
	Int m_raw;
	std::vector< size_t > m_frameAt;
	std::vector< Int > m_frameBytes;
	std::vector< unsigned long long > m_framePrint;
	// the parts
	Int m_barX, m_barY, m_barW, m_barH, m_statsY;
	std::vector< UnsignedByte > m_fill;
	LoadFont m_fonts[ 2 ];
	// the thread and the frame it last built
	std::thread m_thread;
	std::atomic< bool > m_stopThread;
	std::mutex m_latestMutex;			///< m_picture, m_serial's changes and m_words
	std::vector< char > m_picture;		///< the newest finished picture, 800x600 B8G8R8A8
	std::atomic< UnsignedInt > m_serial;		///< raised with every new picture
	UnsignedInt m_shownSerial;			///< the main thread's: the picture last handed to the texture
	Bool m_fastWrite;							///< FALSE once a direct upload has failed: the lock from then on
	LoadWords m_words;
	LoadClock::time_point m_started, m_lastPicture;
	// the picture
	VideoBuffer *m_buffer;
	Bool m_havePicture;
	Real m_prepared;
	Bool m_checking;
	// the time left
	double m_runStartedAt, m_checkStartedAt, m_runSeconds, m_left;
	Bool m_haveLeft;
	double m_leftAt;
	// the threads and the RAM
	Int m_threads;
	double m_ram, m_numbersAt;
	unsigned long long m_lastCpu;
	double m_lastWall;
	// what it cost, for the log
	UnsignedInt m_paints;
	double m_paintSeconds;
	UnsignedInt m_alonePictures;
	double m_aloneSeconds;
	UnsignedInt m_replayPictures;
	double m_replaySeconds;
	UnsignedInt m_uploads;
	double m_uploadSeconds;
	// the cursor's light: the frames' thread's, made once (prepareLight)
	std::vector< UnsignedByte > m_lit;			///< BGRX, each pixel at its brightest over the loop
	std::vector< UnsignedByte > m_glow;			///< BGR: the letters' and bright details' glow
	std::vector< UnsignedByte > m_under;		///< how much of the white from under the map shows through
	std::atomic< bool > m_lightReady;
	// the cursor: the main thread's
	Int m_drawX, m_drawY, m_drawW, m_drawH;		///< where the picture is on the screen
	Int m_lastMouseX, m_lastMouseY;
	double m_lastMoveAt, m_lightAt;
	float m_lightStrength, m_lightX, m_lightY;
	Bool m_autoTestLight;		///< the automatic test: a light that moves by itself, for its photographs
};

/// made at the first load and never deleted: its thread may still be running as the game closes
static ReplayLoadScreen *TheReplayLoadScreen = NULL;

}	// namespace

/// W3DDisplay.cpp: TRUE while the advance load's screen is up, painted last in the replay's pictures
Bool ReplayLoadScreen_isUp( void )
{
	return TheReplayLoadScreen != NULL && TheReplayLoadScreen->isUp();
}

/// W3DDisplay.cpp: TRUE when the screen wants a picture of its own between the replay's
Bool ReplayLoadScreen_wantsPicture( void )
{
	return TheReplayLoadScreen != NULL && TheReplayLoadScreen->wantsPicture();
}

/// W3DDisplay.cpp: paints the screen, as far as the replay has come
void ReplayLoadScreen_paint( void )
{
	if( TheReplayLoadScreen != NULL )
		TheReplayLoadScreen->paintNow();
}

/// W3DDisplay.cpp: a picture of the screen's own took this long, Begin_Render to End_Render
void ReplayLoadScreen_notePicture( double seconds )
{
	if( TheReplayLoadScreen != NULL )
		TheReplayLoadScreen->notePicture( seconds );
}

/// W3DDisplay.cpp: one of the replay's own pictures took this long while the screen covered it
void ReplayLoadScreen_noteReplayPicture( double seconds )
{
	if( TheReplayLoadScreen != NULL )
		TheReplayLoadScreen->noteReplayPicture( seconds );
}

/// InGameUI.cpp, every update while no replay is prepared: the screen goes, its memory back
void ReplayLoadScreen_loadOver( void )
{
	if( TheReplayLoadScreen != NULL )
		TheReplayLoadScreen->end();
}

//-------------------------------------------------------------------------------------------------
/** The strip draws itself and moves itself onto the command bar every frame: the bar is laid out
	* again on a resolution change, and the strip has to follow it. */
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/* (2026-12-04) Frosted Glass: the glass replay bar's picture (R6 full screen 2).  The slab with its curved
	 edges and the thin gold line round it while the pointer is over it (nothing lights up); the round buttons, the
	 pills and the gear standing on it; the logo's well; what is on, lit (the speed playing, the Stats window open,
	 the gear's menu open, the player's view); then the logo, the clock, the icons and the words, the timeline (the
	 played part lit and glowing, the dots, the knob, the dot under the pointer) and the info bubble over that dot.
	 Keys of the kept writing: 0x07000000 on. */
//-------------------------------------------------------------------------------------------------
static const UnsignedInt GB_KEY = 0x07000000;

static void glassBox( GlassPanel &panel, Real ox, Real oy, Real u, Real x0, Real y0, Real x1, Real y1, Real r )
{
	GlassPanel_addBox( &panel, ox + x0 * u, oy + y0 * u, ox + x1 * u, oy + y1 * u, r * u );
}

static void glassCircle( GlassPanel &panel, Real ox, Real oy, Real u, const Real *c )
{
	GlassPanel_addCircle( &panel, ox + c[ 0 ] * u, oy + c[ 1 ] * u, c[ 2 ] * u );
}

/// the played part's glow (box-shadow 0 0 2.5 units): its two soft ends and the middle stretched between them
static void glassTrackGlow( Real x0, Real x1, Real cy, Real u, UnsignedInt colour )
{
	if( colour == 0 || x1 - x0 < 4.0f * u )
		return;
	const Real top = cy - 6.0f * u, h = 12.0f * u;
	GlassUi_icon( "ReplayGlowL", x0 - 4.0f * u, top, 6.0f * u, h, colour );
	GlassUi_icon( "ReplayGlowR", x1 - 2.0f * u, top, 6.0f * u, h, colour );
	if( x1 - x0 > 4.0f * u )
		GlassUi_icon( "ReplayGlowM", x0 + 2.0f * u, top, x1 - x0 - 4.0f * u, h, colour );
}

/// the bubble over a dot: the half minute from it to the next, and what happened in it
static void drawGlassBubble( const ReplayStripLayout &layout, const GlassUi &ui, Int dot )
{
	const std::vector< UnsignedInt > &dots = InGameUI_replayDots();
	if( dot < 0 || dot >= (Int)dots.size() )
		return;
	const Real u = layout.unit;
	const Real ox = (Real)layout.strip.lo.x, oy = (Real)layout.strip.lo.y;
	const UnsignedInt from = dots[ dot ];
	UnsignedInt to = dot + 1 < (Int)dots.size() ? dots[ dot + 1 ] : InGameUI_replayEndPoint();
	if( to <= from )
		to = max( replayLength(), from );
	GlassReplayEvent events[ 3 ];
	const Int found = GlassReplay_events( from, to, events, 3 );
	const Int lines = found > 0 ? found : 1;
	const Real cardH = 21.0f + GB_CARD_ROW * lines;
	const Real hx = ( (Real)replayTrackX( layout, from ) - ox ) / u;
	Real x0 = hx - GB_CARD_W * 0.5f;
	if( x0 > GB_W - GB_CARD_W - 4 )
		x0 = GB_W - GB_CARD_W - 4;
	if( x0 < 4 )
		x0 = 4;
	// above the bar, or under it when the bar has been carried up to the top of the screen
	Real y0 = -9.0f - cardH, y1 = -9.0f, tip = y1 + 2.4f;
	if( oy + y0 * u < 0.0f )
	{
		y0 = GB_H + 9.0f;
		y1 = y0 + cardH;
		tip = y0 - 2.4f;
	}

	GlassPanel card;
	GlassPanel_init( &card, GLASS_MENU, ui.look );
	card.melt = 6.0f * u;
	glassBox( card, ox, oy, u, x0, y0, x0 + GB_CARD_W, y1, 13 );
	const Real pointer[ 3 ] = { hx, tip, 3.0f };
	glassCircle( card, ox, oy, u, pointer );
	TheDisplay->drawGlass( card );

	// "16:30 -> 17:00" and, at the right, what a press does
	UnicodeString span;
	span.format( u"%s \u2192 %s", replayClock( from ).str(), replayClock( to ).str() );
	GlassUi_text( GB_KEY | 0x40, span, 10, 700, ui.ink, ox + ( x0 + 9 ) * u, oy + ( y0 + 4 ) * u, ( GB_CARD_W - 18 ) * u, 12 * u,
								GLASS_ALIGN_LEFT, ui );
	GlassUi_text( GB_KEY | 0x41, UnicodeString( u"click: jump here" ), 6.6f, 600, ui.sub, ox + ( x0 + 9 ) * u, oy + ( y0 + 4 ) * u,
								( GB_CARD_W - 18 ) * u, 12 * u, GLASS_ALIGN_RIGHT, ui );
	GlassUi_rule( ox + ( x0 + 9 ) * u, oy + ( y0 + 17.5f ) * u, ( GB_CARD_W - 18 ) * u, max( 1.0f, 0.5f * u ),
								( ui.ink & 0x00FFFFFFu ) | ( 56u << 24 ) );
	for( Int i = 0; i < lines; ++i )
	{
		const Real y = y0 + 20 + GB_CARD_ROW * i;
		const Real left = ox + ( x0 + 9 ) * u;
		if( found <= 0 )
		{
			GlassUi_text( GB_KEY | ( 0x48 + i ), UnicodeString( found < 0 ? u"Not seen yet: play past it once" :
										u"Nothing lost, nobody promoted" ), 7.6f, 600, ui.sub, left, oy + y * u, ( GB_CARD_W - 18 ) * u, 9 * u,
										GLASS_ALIGN_LEFT, ui );
			continue;
		}
		const GlassReplayEvent &e = events[ i ];
		GlassUi_icon( e.icon, left, oy + ( y + 1.4f ) * u, 6.2f * u, 6.2f * u, 0xFFFFFFFFu );
		const Real wordsX = left + ( 6.2f + 3.4f ) * u;
		const Int w = GlassUi_text( GB_KEY | ( 0x48 + i ), e.words, 7.6f, 600, ui.ink, wordsX, oy + y * u,
																( GB_CARD_W - 18 - 9.6f ) * u, 9 * u, GLASS_ALIGN_LEFT, ui );
		if( !e.who.isEmpty() )
		{
			UnicodeString who( u"\u00B7 " );
			who.concat( e.who );
			GlassUi_text( GB_KEY | ( 0x50 + i ), who, 7, 500, ui.sub, wordsX + w + 3 * u, oy + y * u,
										ox + ( x0 + GB_CARD_W - 9 ) * u - ( wordsX + w + 3 * u ), 9 * u, GLASS_ALIGN_LEFT, ui );
		}
	}
}

//-------------------------------------------------------------------------------------------------
/* (2026-12-05) Frosted Glass: the bar's two small animations.
	 Take Command and Conquer: a soft white glow behind its letters - the logo's own glow picture, and the same again round
	 two rings of small offsets for a wider halo, white with a touch of the look's glow colour - and a light behind the
	 logo in its button's glass (the alarms' lamp light, GlassPanel_addLight): a little haze in the glass, and the light
	 caught all round its edge.  The glow is drawn after the glass and before the letters, so it is always behind them.
	 Under the pointer the whole button - its glass, the logo, the glow - grows 6 % (eased over 140 ms) and glows more;
	 held down it goes down (4 % under its size at rest, half a unit lower, its glow dimmed) and springs back when let go.
	 A press does what it always did.
	 The speeds' lit pill glides to the speed chosen, by a click or a key: a little past it and back, a damped spring
	 (300-450 ms), squeezed against the end of the speeds' pill rather than out past it.  The speed itself changes at
	 once, as before; only the pill moves, and the words light as it passes under them.
	 Both run on the wall clock (Clock_Milliseconds, timeGetTime), never on the game's frames: they go on while the
	 replay is paused or fast-forwarded, and nothing the game computes reads them.  Drawing only. */
//-------------------------------------------------------------------------------------------------
namespace
{
/// a damped spring, worked out from the moment it was let go rather than stepped, so it takes the same path at any frame
/// rate and goes on smoothly when it is sent somewhere new halfway
struct GlassSpring
{
	Real from;						///< where it was let go...
	Real speed;						///< ...moving this fast, a second
	Real target;					///< where it comes to rest
	UnsignedInt start;		///< when it was let go (Clock_Milliseconds)
	Real zeta;						///< its damping: under 1, so it swings past
	Real omega;						///< how stiff it is, radians a second
};

/// Take Command and Conquer this picture
struct GlassTake
{
	Real scale;						///< its button's size, 1 at rest
	Real drop;						///< ...how much lower, units
	Real hover;						///< 0-1 under the pointer, eased
	Real held;						///< 0-1 held down (springing back it goes a little under 0)
};
}	// namespace

static Bool TheReplayGlassDrawn = FALSE;			///< the glass bar has been drawn...
static UnsignedInt TheReplayGlassClock = 0;		///< ...the wall clock at its last picture
static Real TheReplayTakeHover = 0.0f;				///< 0-1: how far Take Command has grown toward its size under the pointer
static Bool TheReplayTakeHeld = FALSE;				///< pressed (ReplayControlInput) and not let go yet
/// (2026-12-05) Take Command and Conquer works when it is let go, so its going down is seen first:
/// pressed on it, and not let go yet; let go on it, it takes command, let go anywhere else, nothing (as any button)
static Bool TheReplayTakeArmed = FALSE;
static GlassSpring TheReplayTakePress;				///< 0 up, 1 held down
static GlassSpring TheReplayPill;							///< the speeds' lit pill's middle, in the bar's units
static Int TheReplayPillSpeed = -1;						///< the speed it is on or gliding to, -1 none
static Int TheReplayGlassTest = 0;						///< (the test build's pictures) the scene the bar's look is held in, 0 none
static Bool TheReplayGlassTestLogged = FALSE;

/// where a spring is at 'now', and how fast it moves
static Real glassSpringAt( const GlassSpring &s, UnsignedInt now, Real *speed )
{
	const Real t = (Real)( now - s.start ) * 0.001f;
	if( s.omega <= 0.0f || s.zeta <= 0.0f || s.zeta >= 1.0f || t >= 1.5f )
	{
		if( speed != NULL )
			*speed = 0.0f;
		return s.target;
	}
	const Real x0 = s.from - s.target;
	const Real a = s.zeta * s.omega, b = s.omega * sqrtf( 1.0f - s.zeta * s.zeta );
	const Real e = expf( -a * t ), c = cosf( b * t ), n = sinf( b * t );
	if( speed != NULL )
		*speed = e * ( s.speed * c - ( a * s.speed + s.omega * s.omega * x0 ) / b * n );
	return s.target + e * ( x0 * c + ( s.speed + a * x0 ) / b * n );
}

/// a spring let go at 'now' from where it is, as fast as it moves, toward 'target'
static void glassSpringTo( GlassSpring &s, Real target, UnsignedInt now, Real zeta, Real omega )
{
	Real speed = 0.0f;
	const Real at = glassSpringAt( s, now, &speed );
	s.from = at;
	s.speed = speed;
	s.target = target;
	s.start = now;
	s.zeta = zeta;
	s.omega = omega;
}

/// a spring at rest at 'at'
static void glassSpringRest( GlassSpring &s, Real at, UnsignedInt now )
{
	s.from = s.target = at;
	s.speed = 0.0f;
	s.start = now;
	s.zeta = 0.5f;
	s.omega = 20.0f;
}

/// the speeds' lit pill sent to the middle 'goal' from where it is: about the same small swing past it however far it
/// goes (a sixth of the way for the next speed, GB_PILL_SWING units at most), a little slower the further it goes
static void glassPillSend( GlassSpring &s, Real goal, UnsignedInt now )
{
	const Real segment = ( GB_SPEEDS[ 2 ] - GB_SPEEDS[ 0 ] ) / REPLAY_SPEED_COUNT;
	const Real distance = fabsf( goal - glassSpringAt( s, now, NULL ) );
	const Real swing = min( 0.17f, GB_PILL_SWING / max( distance, 1.0f ) );
	const Real ln = logf( swing );
	const Real zeta = -ln / sqrtf( PI * PI + ln * ln );
	const Real steps = clamp( 1.0f, distance / segment, 4.0f );
	glassSpringTo( s, goal, now, zeta, 20.0f - steps );
}

/// 0xAARRGGBB a share of the way from one colour to another, the alpha too
static UnsignedInt glassMix( UnsignedInt from, UnsignedInt to, Real share )
{
	UnsignedInt mixed = 0;
	for( Int shift = 0; shift < 32; shift += 8 )
	{
		const Real a = (Real)( ( from >> shift ) & 0xFFu ), b = (Real)( ( to >> shift ) & 0xFFu );
		mixed |= (UnsignedInt)REAL_TO_INT_FLOOR( a + ( b - a ) * share + 0.5f ) << shift;
	}
	return mixed;
}

/// a colour at this much of full alpha
static UnsignedInt glassAlpha( UnsignedInt colour, Real share )
{
	const Int alpha = REAL_TO_INT_FLOOR( clamp( 0.0f, share, 1.0f ) * 255.0f + 0.5f );
	return ( colour & 0x00FFFFFFu ) | ( (UnsignedInt)alpha << 24 );
}

/// Take Command's glow colour: white with a touch of the look's own glow colour; 0 for the Light look, which glows nowhere
static UnsignedInt glassTakeTint( const GlassUi &ui )
{
	if( ui.glow == 0 )
		return 0;
	return 0xFF000000u | glassMix( 0x00FFFFFFu, ui.glow & 0x00FFFFFFu, 0.3f );
}

/// Take Command and Conquer this picture: grown toward its size under the pointer ('hot'), down while it is held ('down':
/// held, and the pointer on it), sprung back when let go or left; 'seconds' since the last picture.  The test build's
/// pictures hold it as their scene says
static GlassTake glassTakeNow( Bool hot, Bool down, UnsignedInt now, Real seconds )
{
	if( TheReplayGlassTest != 0 )
	{
		// 181 under the pointer, 182 held down, the others at rest
		TheReplayTakeHeld = FALSE;
		TheReplayTakeArmed = FALSE;
		TheReplayTakeHover = ( TheReplayGlassTest == 181 || TheReplayGlassTest == 182 ) ? 1.0f : 0.0f;
		glassSpringRest( TheReplayTakePress, TheReplayGlassTest == 182 ? 1.0f : 0.0f, now );
	}
	else
	{
		// held: down quickly, no swing; let go: back up with a little bounce
		const Real wanted = down ? 1.0f : 0.0f;
		if( wanted != TheReplayTakePress.target )
			glassSpringTo( TheReplayTakePress, wanted, now, down ? 0.9f : 0.5f, down ? 45.0f : 24.0f );
		const Real step = seconds / ( hot ? GB_TAKE_HOVER_IN : GB_TAKE_HOVER_OUT );
		TheReplayTakeHover = hot ? min( 1.0f, TheReplayTakeHover + step ) : max( 0.0f, TheReplayTakeHover - step );
	}
	GlassTake take;
	const Real h = TheReplayTakeHover;
	take.hover = h * h * ( 3.0f - 2.0f * h );
	take.held = glassSpringAt( TheReplayTakePress, now, NULL );
	const Real grown = 1.0f + GB_TAKE_HOVER_GROWS * take.hover;
	take.scale = grown + ( GB_TAKE_HELD_SIZE - grown ) * take.held;
	take.drop = GB_TAKE_HELD_DROP * take.held;
	return take;
}

/// how strongly one part of Take Command's glow shows this picture: at rest, under the pointer, dimmed while held down
static Real glassTakeShare( const Real *atRestAndHot, const GlassTake &take )
{
	const Real share = atRestAndHot[ 0 ] + ( atRestAndHot[ 1 ] - atRestAndHot[ 0 ] ) * take.hover;
	return share * ( 1.0f - GB_TAKE_HELD_DIM * clamp( 0.0f, take.held, 1.0f ) );
}

/// a point of Take Command's button at rest (bar units) where it is this picture: grown or shrunk round its middle
static Real glassTakeX( Real x, const GlassTake &take )
{
	const Real middle = ( GB_LOGO[ 0 ] + GB_LOGO[ 2 ] ) * 0.5f;
	return middle + ( x - middle ) * take.scale;
}

static Real glassTakeY( Real y, const GlassTake &take )
{
	const Real middle = ( GB_LOGO[ 1 ] + GB_LOGO[ 3 ] ) * 0.5f;
	return middle + take.drop + ( y - middle ) * take.scale;
}

/// a picture in a box given in pixels, on whole pixels as GlassUi_icon puts it
static void drawGlassPicture( const Image *image, Real x, Real y, Real w, Real h, UnsignedInt colour )
{
	if( image == NULL || ( colour >> 24 ) == 0 )
		return;
	TheDisplay->drawImage( image, REAL_TO_INT_FLOOR( x + 0.5f ), REAL_TO_INT_FLOOR( y + 0.5f ), REAL_TO_INT_FLOOR( x + w + 0.5f ),
												 REAL_TO_INT_FLOOR( y + h + 0.5f ), (Color)colour );
}

/// Take Command and Conquer's logo: its glow first, so it is behind the letters and never over them, then the letters
static void drawGlassTakeLogo( Real ox, Real oy, Real u, const GlassTake &take, const GlassUi &ui )
{
	const Real logoX = ( GB_LOGO[ 0 ] + GB_LOGO[ 2 ] ) * 0.5f - GB_LOGO_W * 0.5f;
	const Real logoY = ( GB_LOGO[ 1 ] + GB_LOGO[ 3 ] ) * 0.5f - GB_LOGO_H * 0.5f;
	const Real x0 = glassTakeX( logoX, take ), y0 = glassTakeY( logoY, take );
	const Real w = GB_LOGO_W * take.scale, h = GB_LOGO_H * take.scale;
	const UnsignedInt tint = glassTakeTint( ui );
	const Image *glow = tint != 0 ? GlassIcon_get( "ReplayLogoGlow" ) : NULL;
	if( glow != NULL )
	{
		const Real room = GB_LOGO_GLOW * take.scale;
		const Real gx = ox + ( x0 - room ) * u, gy = oy + ( y0 - room ) * u;
		const Real gw = ( w + 2.0f * room ) * u, gh = ( h + 2.0f * room ) * u;
		// the wider halo: the glow picture again round two rings of small offsets, each copy faint
		const UnsignedInt halo = glassAlpha( tint, glassTakeShare( GB_TAKE_HALO, take ) );
		static const Real ringRadius[ 2 ] = { 1.6f, 3.2f };
		static const Int ringCopies[ 2 ] = { 8, 12 };
		for( Int ring = 0; ring < 2; ++ring )
			for( Int k = 0; k < ringCopies[ ring ]; ++k )
			{
				const Real angle = 2.0f * PI * ( (Real)k + 0.5f * ring ) / (Real)ringCopies[ ring ];
				const Real reach = ringRadius[ ring ] * take.scale * u;
				drawGlassPicture( glow, gx + cosf( angle ) * reach, gy + sinf( angle ) * reach, gw, gh, halo );
			}
		// and as it is, close round the letters
		drawGlassPicture( glow, gx, gy, gw, gh, glassAlpha( tint, glassTakeShare( GB_TAKE_GLOW, take ) ) );
	}
	GlassUi_icon( "ReplayLogo", ox + x0 * u, oy + y0 * u, w * u, h * u, 0xFFFFFFFFu );
}

/// the speeds' lit pill this picture, its left and right edges in the bar's units: gliding to the speed playing, or at rest
/// on it ('fresh': the bar starts again, the pill put straight there); FALSE while no speed is lit
static Bool glassPillNow( Int speed, UnsignedInt now, Bool fresh, Real *left, Real *right )
{
	const Real segment = ( GB_SPEEDS[ 2 ] - GB_SPEEDS[ 0 ] ) / REPLAY_SPEED_COUNT;
	const Real half = segment * 0.5f - 1.6f;
	Real middle = 0.0f;
	if( TheReplayGlassTest == 183 || TheReplayGlassTest == 184 )
	{
		// (the test build's pictures) caught at the top of its swing past the speed: 0.5x to 4x (183), 1x to 8x (184), from
		// rest, so the top is half its swing's period on
		GlassSpring caught;
		const Int from = TheReplayGlassTest == 183 ? 0 : 1, to = TheReplayGlassTest == 183 ? 3 : 4;
		glassSpringRest( caught, GB_SPEEDS[ 0 ] + segment * ( from + 0.5f ), 0 );
		glassPillSend( caught, GB_SPEEDS[ 0 ] + segment * ( to + 0.5f ), 0 );
		const Real period = 2.0f * PI / ( caught.omega * sqrtf( 1.0f - caught.zeta * caught.zeta ) );
		middle = glassSpringAt( caught, (UnsignedInt)REAL_TO_INT_FLOOR( 500.0f * period + 0.5f ), NULL );
	}
	else
	{
		if( speed < 0 )
		{
			TheReplayPillSpeed = -1;
			return FALSE;
		}
		const Real goal = GB_SPEEDS[ 0 ] + segment * ( speed + 0.5f );
		if( fresh || TheReplayPillSpeed < 0 )
			glassSpringRest( TheReplayPill, goal, now );
		else if( speed != TheReplayPillSpeed )
			glassPillSend( TheReplayPill, goal, now );
		TheReplayPillSpeed = speed;
		middle = glassSpringAt( TheReplayPill, now, NULL );
	}
	// pressed against an end of the speeds' pill it is squeezed there, not pushed out past it
	*left = max( middle - half, GB_SPEEDS[ 0 ] + 1.6f );
	*right = min( middle + half, GB_SPEEDS[ 2 ] - 1.6f );
	return TRUE;
}

/** (2026-12-05, the test build's unattended pictures: QuitMenu.cpp's HudEditMode_testScene) the glass bar's look held
	* in scenes 180-189, whatever the pointer and the clock do: 180 Take Command and Conquer at rest, 181 under the pointer,
	* 182 held down; 183 the speeds' lit pill caught at the top of its swing gliding from 0.5x to 4x, 184 from 1x to 8x,
	* squeezed against the end.  Any other scene (0) lets the bar follow the pointer again. */
void ReplayControl_testScene( Int scene )
{
	TheReplayGlassTest = ( scene >= 180 && scene <= 189 ) ? scene : 0;
	TheReplayGlassTestLogged = FALSE;
}

static void drawGlassStrip( const ReplayStripLayout &layout, GameWindow *window )
{
	const GlassUi ui = GlassUi_make( layout.unit );
	const Real u = layout.unit;
	const Real ox = (Real)layout.strip.lo.x, oy = (Real)layout.strip.lo.y;
	const MouseIO *pointer = TheMouse->getMouseStatus();
	const Bool over = regionHolds( layout.strip, pointer->pos.x, pointer->pos.y );
	const Bool paused = TheGameLogic->isGamePaused();
	const Int speed = replaySpeedIndex();
	const Bool statsOpen = GlassReplay_isOpen( GLASS_REPLAY_STATS );
	const Bool optionsOpen = GlassReplay_isOpen( GLASS_REPLAY_OPTIONS );
	const Bool playerView = replayInPlayerView();

	// (2026-12-05) the animations' clock, the wall clock: a bar not drawn for a moment starts them again at rest.
	// Take Command and Conquer is under the pointer when the bar's own window is (no window over it there) and the bar is
	// not being carried; held down from its press till the button is let go
	const UnsignedInt now = Clock_Milliseconds();
	const Bool fresh = !TheReplayGlassDrawn || now - TheReplayGlassClock > GB_ANIM_GAP_MS;
	const Real seconds = fresh ? 0.0f : (Real)( now - TheReplayGlassClock ) * 0.001f;
	TheReplayGlassDrawn = TRUE;
	TheReplayGlassClock = now;
	if( fresh )
	{
		TheReplayTakeHover = 0.0f;
		glassSpringRest( TheReplayTakePress, 0.0f, now );
	}
	// let go where the bar heard nothing of it (off its window): drawn up again.  TheReplayTakeArmed is NOT let go here:
	// the client draws before the window manager hears of this frame's mouse (GameEngine: the message stream after
	// TheGameClient->UPDATE), so the letting go on Take Command would be lost; ReplayControlInput's GWM_LEFT_UP only takes
	// command for a press the bar itself grabbed, and the bar's next press starts afresh
	if( TheReplayTakeHeld && pointer->leftState == MBS_Up )
		TheReplayTakeHeld = FALSE;
	const Bool onTake = regionHolds( layout.buttons[ REPLAY_TAKE_BUTTON ], pointer->pos.x, pointer->pos.y );
	const Bool takeHot = !TheReplayStripMoving && !TheReplayStripDragging && onTake
		&& TheWindowManager->getWindowUnderCursor( pointer->pos.x, pointer->pos.y ) == window;
	// (2026-12-05) down while it is held and the pointer is on it: off it, up again, as letting go there does nothing
	const GlassTake take = glassTakeNow( takeHot, TheReplayTakeHeld && onTake, now, seconds );
	if( TheReplayGlassTest != 0 && !TheReplayGlassTestLogged )
	{
		// (the test build's pictures) where the bar and its two pieces are, to cut them out of the picture
		TheReplayGlassTestLogged = TRUE;
		DEBUG_LOG(( "REPLAY BAR TEST: scene %d: the glass bar at %d,%d-%d,%d (unit %.3f px); Take Command %d,%d-%d,%d at %.3f of its size; "
								"the speeds %d,%d-%d,%d\n", TheReplayGlassTest, layout.strip.lo.x, layout.strip.lo.y, layout.strip.hi.x,
								layout.strip.hi.y, u, layout.buttons[ REPLAY_TAKE_BUTTON ].lo.x, layout.buttons[ REPLAY_TAKE_BUTTON ].lo.y,
								layout.buttons[ REPLAY_TAKE_BUTTON ].hi.x, layout.buttons[ REPLAY_TAKE_BUTTON ].hi.y, take.scale,
								layout.speeds.lo.x, layout.speeds.lo.y, layout.speeds.hi.x, layout.speeds.hi.y ));
	}

	// the slab, its edges curved; the thin gold line round it while the pointer is over it
	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_SLAB, ui.look );
	glassBox( slab, ox, oy, u, 0, 0, GB_W, GB_H, GB_RADIUS );
	slab.gold = over && GlassReplay_goldLine();
	TheDisplay->drawGlass( slab );
	// the buttons standing on it
	GlassPanel ctrl;
	GlassPanel_init( &ctrl, GLASS_BUTTON, ui.look );
	glassCircle( ctrl, ox, oy, u, GB_BACK );
	glassCircle( ctrl, ox, oy, u, GB_PAUSE );
	glassCircle( ctrl, ox, oy, u, GB_FWD );
	glassBox( ctrl, ox, oy, u, GB_PLAYER[ 0 ], GB_PLAYER[ 1 ], GB_PLAYER[ 2 ], GB_PLAYER[ 3 ], GB_PLAYER[ 4 ] );
	glassBox( ctrl, ox, oy, u, GB_STATS[ 0 ], GB_STATS[ 1 ], GB_STATS[ 2 ], GB_STATS[ 3 ], GB_STATS[ 4 ] );
	glassBox( ctrl, ox, oy, u, GB_SPEEDS[ 0 ], GB_SPEEDS[ 1 ], GB_SPEEDS[ 2 ], GB_SPEEDS[ 3 ], GB_SPEEDS[ 4 ] );
	if( !optionsOpen )
		glassCircle( ctrl, ox, oy, u, GB_GEAR );
	TheDisplay->drawGlass( ctrl );
	// the logo's well: Take Command and Conquer's button, (2026-12-05) grown or down as it is this picture, and
	// in its glass the light behind the logo - a little haze, and its edge catching the light all round
	GlassPanel well;
	GlassPanel_init( &well, GLASS_WELL, ui.look );
	glassBox( well, ox, oy, u, glassTakeX( GB_LOGO[ 0 ], take ), glassTakeY( GB_LOGO[ 1 ], take ), glassTakeX( GB_LOGO[ 2 ], take ),
						glassTakeY( GB_LOGO[ 3 ], take ), GB_LOGO[ 4 ] * take.scale );
	const UnsignedInt takeTint = glassTakeTint( ui );
	if( takeTint != 0 )
	{
		const Real lampX = ( GB_LOGO[ 0 ] + GB_LOGO[ 2 ] ) * 0.5f - GB_LOGO_W * 0.5f;
		const Real lampY = ( GB_LOGO[ 1 ] + GB_LOGO[ 3 ] ) * 0.5f - GB_LOGO_H * 0.5f;
		GlassPanel_addLight( &well, ox + glassTakeX( lampX, take ) * u, oy + glassTakeY( lampY, take ) * u,
												 ox + glassTakeX( lampX + GB_LOGO_W, take ) * u, oy + glassTakeY( lampY + GB_LOGO_H, take ) * u,
												 GB_TAKE_LAMP_REACH * take.scale * u, takeTint, GB_TAKE_LAMP_REACH * take.scale * u,
												 glassTakeShare( GB_TAKE_HAZE, take ), glassTakeShare( GB_TAKE_RIM, take ) );
	}
	TheDisplay->drawGlass( well );
	// what is on: (2026-12-05) the speed playing, its pill gliding there (glassPillNow)
	GlassPanel on;
	GlassPanel_init( &on, GLASS_ON, ui.look );
	const Real segment = ( GB_SPEEDS[ 2 ] - GB_SPEEDS[ 0 ] ) / REPLAY_SPEED_COUNT;
	const Real inner = ( GB_SPEEDS[ 3 ] - GB_SPEEDS[ 1 ] ) * 0.5f - 1.8f;
	Real pillLeft = 0.0f, pillRight = 0.0f;
	const Bool pill = glassPillNow( speed, now, fresh, &pillLeft, &pillRight );
	if( pill )
		glassBox( on, ox, oy, u, pillLeft, GB_SPEEDS[ 1 ] + 1.8f, pillRight, GB_SPEEDS[ 3 ] - 1.8f, inner );
	if( statsOpen )
		glassBox( on, ox, oy, u, GB_STATS[ 0 ] + 1.6f, GB_STATS[ 1 ] + 1.8f, GB_STATS[ 2 ] - 1.6f, GB_STATS[ 3 ] - 1.8f, inner );
	if( playerView )
		glassBox( on, ox, oy, u, GB_PLAYER[ 0 ] + 1.6f, GB_PLAYER[ 1 ] + 1.8f, GB_PLAYER[ 2 ] - GB_PLAYER_ARROW - 1.0f,
							GB_PLAYER[ 3 ] - 1.8f, inner );
	if( optionsOpen )
		glassCircle( on, ox, oy, u, GB_GEAR );
	if( on.shapes > 0 )
		TheDisplay->drawGlass( on );

	// the logo, white, its glow behind it (2026-12-05: drawGlassTakeLogo)
	drawGlassTakeLogo( ox, oy, u, take, ui );

	// the clock: the time reached, big, and the whole length, smaller, on one baseline
	const UnsignedInt frame = TheGameLogic->getFrame();
	const Real lineBox = 18.0f * 1.21f;
	const Real baseline = oy + ( GB_CLOCK[ 1 ] + ( GB_CLOCK[ 3 ] - GB_CLOCK[ 1 ] - lineBox ) * 0.5f + 18.0f * 0.969f ) * u;
	const Int clockW = GlassUi_textOnBaseline( GB_KEY | 1, replayClock( frame ), 18, 700, ui.ink, ox + GB_CLOCK[ 0 ] * u, baseline, ui );
	UnicodeString lengthText;
	lengthText.format( u"/ %s", replayClock( replayLength() ).str() );
	GlassUi_textOnBaseline( GB_KEY | 2, lengthText, 11, 500, ui.sub, ox + GB_CLOCK[ 0 ] * u + clockW + 3.5f * u, baseline, ui );

	// back 30 seconds, pause or play, on 30 seconds
	GlassUi_iconAt( "ReplayBack30", ox + GB_BACK[ 0 ] * u, oy + GB_BACK[ 1 ] * u, GB_BACK[ 2 ] * 1.55f * u, GB_BACK[ 2 ] * 1.55f * u, ui.ink );
	GlassUi_iconAt( "ReplayOn30", ox + GB_FWD[ 0 ] * u, oy + GB_FWD[ 1 ] * u, GB_FWD[ 2 ] * 1.55f * u, GB_FWD[ 2 ] * 1.55f * u, ui.ink );
	GlassUi_iconAt( paused ? "ReplayPlay" : "ReplayPause", ox + GB_PAUSE[ 0 ] * u, oy + GB_PAUSE[ 1 ] * u,
									GB_PAUSE[ 2 ] * 1.3f * u, GB_PAUSE[ 2 ] * 1.3f * u, ui.ink );

	// the Player pill: the eye and its word, the line, the arrow
	{
		const Real mainW = GB_PLAYER[ 2 ] - GB_PLAYER_ARROW - GB_PLAYER[ 0 ];
		const Int wordW = GlassUi_textWidth( GB_KEY | 3, UnicodeString( u"Player" ), 9.2f, 600, ui );
		const Real total = ( 10.5f + 3.0f ) * u + wordW;
		const Real start = ox + GB_PLAYER[ 0 ] * u + ( mainW * u - total ) * 0.5f;
		const Real cy = oy + ( GB_PLAYER[ 1 ] + GB_PLAYER[ 3 ] ) * 0.5f * u;
		GlassUi_icon( "ReplayEye", start, cy - 3.1f * u, 10.5f * u, 6.2f * u, ui.ink );
		GlassUi_text( GB_KEY | 3, UnicodeString( u"Player" ), 9.2f, 600, ui.ink, start + 13.5f * u, oy + GB_PLAYER[ 1 ] * u, (Real)wordW,
									( GB_PLAYER[ 3 ] - GB_PLAYER[ 1 ] ) * u, GLASS_ALIGN_LEFT, ui );
		GlassUi_rule( ox + ( GB_PLAYER[ 2 ] - GB_PLAYER_ARROW ) * u, oy + ( GB_PLAYER[ 1 ] + 4 ) * u, max( 1.0f, 0.6f * u ),
									( GB_PLAYER[ 3 ] - GB_PLAYER[ 1 ] - 8 ) * u, ( ui.ink & 0x00FFFFFFu ) | ( 89u << 24 ) );
		GlassUi_iconAt( "ReplayChevDown", ox + ( GB_PLAYER[ 2 ] - GB_PLAYER_ARROW + 6.5f ) * u, cy, 7.5f * u, 7.5f * u, ui.ink );
	}
	// the Stats pill
	{
		const Int weight = statsOpen ? 700 : 600;
		const Int wordW = GlassUi_textWidth( GB_KEY | ( 4 + ( statsOpen ? 1 : 0 ) ), UnicodeString( u"Stats" ), 9.2f, weight, ui );
		const Real total = ( 8.5f + 3.0f ) * u + wordW;
		const Real start = ox + GB_STATS[ 0 ] * u + ( ( GB_STATS[ 2 ] - GB_STATS[ 0 ] ) * u - total ) * 0.5f;
		const Real cy = oy + ( GB_STATS[ 1 ] + GB_STATS[ 3 ] ) * 0.5f * u;
		GlassUi_icon( "ReplayStats", start, cy - 4.25f * u, 8.5f * u, 8.5f * u, ui.ink );
		GlassUi_text( GB_KEY | ( 4 + ( statsOpen ? 1 : 0 ) ), UnicodeString( u"Stats" ), 9.2f, weight, ui.ink, start + 11.5f * u,
									oy + GB_STATS[ 1 ] * u, (Real)wordW, ( GB_STATS[ 3 ] - GB_STATS[ 1 ] ) * u, GLASS_ALIGN_LEFT, ui );
	}
	// the speeds, the one playing lit - (2026-12-05) each as much as the gliding pill is under it: at rest the speed
	// playing as before, bold over half
	static const WideChar *const GLASS_SPEED_LABELS[] = { u"0.5\u00D7", u"1\u00D7", u"2\u00D7", u"4\u00D7", u"8\u00D7" };
	for( Int each = 0; each < REPLAY_SPEED_COUNT; each++ )
	{
		Real under = 0.0f;
		if( pill )
		{
			const Real from = GB_SPEEDS[ 0 ] + segment * each + 1.6f, to = GB_SPEEDS[ 0 ] + segment * ( each + 1 ) - 1.6f;
			under = clamp( 0.0f, ( min( to, pillRight ) - max( from, pillLeft ) ) / ( to - from ), 1.0f );
		}
		const Bool lit = under > 0.5f;
		const UnsignedInt ink = under >= 0.999f ? ui.ink : ( under <= 0.001f ? ui.sub : glassMix( ui.sub, ui.ink, under ) );
		GlassUi_text( GB_KEY | ( 0x10 + each * 2 + ( lit ? 1 : 0 ) ), UnicodeString( GLASS_SPEED_LABELS[ each ] ), 9.2f, lit ? 700 : 600,
									ink, ox + ( GB_SPEEDS[ 0 ] + segment * each ) * u, oy + GB_SPEEDS[ 1 ] * u, segment * u,
									( GB_SPEEDS[ 3 ] - GB_SPEEDS[ 1 ] ) * u, GLASS_ALIGN_CENTRE, ui );
	}
	// the gear
	GlassUi_iconAt( "ReplayGear", ox + GB_GEAR[ 0 ] * u, oy + GB_GEAR[ 1 ] * u, GB_GEAR[ 2 ] * 1.25f * u, GB_GEAR[ 2 ] * 1.25f * u, ui.ink );

	// the timeline: the track, the played part lit and glowing, the dots, the knob, the dot under the pointer
	const Real t0 = ox + GB_TRACK[ 0 ] * u, t1 = ox + GB_TRACK[ 1 ] * u, cy = oy + GB_TRACK[ 2 ] * u;
	GlassUi_pill( t0, cy - 2 * u, t1, cy + 2 * u, ui.track );
	const UnsignedInt length = replayLength();
	const Real nx = length > 0 ? (Real)replayTrackX( layout, frame ) : t0;
	if( nx > t0 )
	{
		glassTrackGlow( t0, nx, cy, u, ui.glow );
		GlassUi_pill( t0, cy - 2 * u, nx, cy + 2 * u, ui.accent );
	}
	const std::vector< UnsignedInt > &dots = InGameUI_replayDots();
	const Int hover = TheReplayStripDragging ? TheReplayStripDragDot : replayDotAt( layout, pointer->pos.x, pointer->pos.y );
	if( length > 0 )
		for( size_t i = 0; i < dots.size(); ++i )
		{
			if( (Int)i == hover )
				continue;
			GlassUi_disc( (Real)replayTrackX( layout, dots[ i ] ), cy, 1.15f * u, dots[ i ] <= frame ? ui.dotPlayed : ui.dotAhead );
		}
	GlassUi_knob( nx, cy, 11, ui );
	if( hover >= 0 && hover < (Int)dots.size() && length > 0 )
	{
		const Real hx = (Real)replayTrackX( layout, dots[ hover ] );
		GlassUi_disc( hx, cy, 3.6f * u, 0xFFFFFFFFu );
		GlassUi_disc( hx, cy, 2.3f * u, ui.accent );
		if( GlassReplay_infoBubble() )
			drawGlassBubble( layout, ui, hover );
	}

	// the windows over the bar stand by it; what each player lost and bought is noted for the bubble
	GlassReplay_update( layout.strip, u, layout.player, layout.gear );
	GlassReplay_sample();
}

void ReplayControlDraw( GameWindow *window, WinInstanceData *instData )
{
	// (2026-12-04) the pause button's sound, held over from the press (the pause dropped that frame's)
	if( TheReplayPauseSoundPending )
	{
		TheReplayPauseSoundPending = FALSE;
		GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
	}
	// let go somewhere off the strip, where the window manager does not tell the strip: only a release on a
	// dot jumps
	if( TheReplayStripDragging && TheMouse->getMouseStatus()->leftState == MBS_Up )
	{
		const MouseIO *pointer = TheMouse->getMouseStatus();
		TheReplayStripDragDot = replayDotAt( layOutReplayStrip(), pointer->pos.x, pointer->pos.y );
		endReplayStripDrag();
	}
	if( TheReplayStripJumpTo >= 0 && TheMouse->getMouseStatus()->leftState == MBS_Up )
	{
		const Int to = TheReplayStripJumpTo;
		TheReplayStripJumpTo = -1;
		jumpToReplayDot( (UnsignedInt)to );
	}

	// carried from the pointer itself, so a quick move that leaves the strip behind still takes it
	if( TheReplayStripMoving )
	{
		const MouseIO *pointer = TheMouse->getMouseStatus();
		if( pointer->leftState == MBS_Up )
			TheReplayStripMoving = FALSE;
		else
		{
			// a press that has not moved leaves the strip home, still following the command bar
			const IRegion2D now = layOutReplayStrip().strip;
			const ICoord2D corner = { pointer->pos.x - TheReplayStripGrab.x, pointer->pos.y - TheReplayStripGrab.y };
			if( corner.x != now.lo.x || corner.y != now.lo.y )
			{
				TheReplayStripPlaced = TRUE;
				TheReplayStripCorner = corner;
			}
		}
	}

	const ReplayStripLayout layout = layOutReplayStrip();
	const IRegion2D &strip = layout.strip;
	window->winSetPosition( strip.lo.x, strip.lo.y );

	// 2026-11-20: while the replay is run through to take its rewind points, the screen is a
	// loading screen with a bar
	Real prepared = 0.0f;
	const Bool preparing = InGameUI_replayPreparing( &prepared );
	window->winSetSize( strip.hi.x - strip.lo.x, strip.hi.y - strip.lo.y );

	ReplayStripText *text = (ReplayStripText *)window->winGetUserData();
	if( text == NULL )
	{
		GlassReplay_forgetSamples();
		text = NEW ReplayStripText;
		text->clock = TheDisplayStringManager->newDisplayString();
		for( Int each = 0; each < REPLAY_BUTTONS; each++ )
			text->buttons[ each ] = TheDisplayStringManager->newDisplayString();
		window->winSetUserData( text );
	}
	GameFont *font = TheWindowManager->winFindFont( TheGlobalLanguageData->m_defaultWindowFont.name,
		REAL_TO_INT_FLOOR( FONT_SIZE * layout.unit + 0.5f ), TRUE );

	const Color white = GameMakeColor( 255, 255, 255, 255 );
	const Color shadow = GameMakeColor( 0, 0, 0, 255 );
	const Color edge = GameMakeColor( 150, 150, 150, 200 );
	const Color lit = GameMakeColor( 170, 125, 30, 235 );
	const Color unlit = GameMakeColor( 55, 55, 55, 220 );

	// (2026-12-04) Frosted Glass: the glass bar instead; the windows it opened go when the bar stops wearing it
	static Bool wasGlass = FALSE;
	if( layout.glass )
	{
		wasGlass = TRUE;
		drawGlassStrip( layout, window );
	}
	else if( wasGlass )
	{
		wasGlass = FALSE;
		GlassReplay_shutdown();
	}
	if( !layout.glass )
	{
	TheDisplay->drawFillRect( strip.lo.x, strip.lo.y, strip.hi.x - strip.lo.x, strip.hi.y - strip.lo.y, GameMakeColor( 0, 0, 0, 170 ) );
	TheDisplay->drawOpenRect( strip.lo.x, strip.lo.y, strip.hi.x - strip.lo.x, strip.hi.y - strip.lo.y, 1.0f, edge );

	const UnsignedInt frame = TheGameLogic->getFrame();
	const UnsignedInt length = replayLength();
	UnicodeString clock;
	clock.format( u"%s / %s", replayClock( frame ).str(), replayClock( length ).str() );
	text->clock->setFont( font );
	text->clock->setText( clock );
	text->clock->draw( layout.clock.x, layout.clock.y, white, shadow );

	const Bool paused = TheGameLogic->isGamePaused();
	const Int speed = replaySpeedIndex();
	for( Int each = 0; each < REPLAY_BUTTONS; each++ )
	{
		const IRegion2D &button = layout.buttons[ each ];
		const Bool on = each == REPLAY_PAUSE_BUTTON ? paused :
										( each == REPLAY_VIEW_BUTTON ? replayInPlayerView() :
										( each < REPLAY_EXTRA_BUTTONS ? FALSE : speed == each - REPLAY_FIRST_SPEED ) );
		const Int w = button.hi.x - button.lo.x;
		const Int h = button.hi.y - button.lo.y;
		TheDisplay->drawFillRect( button.lo.x, button.lo.y, w, h, on ? lit : unlit );
		TheDisplay->drawOpenRect( button.lo.x, button.lo.y, w, h, 1.0f, edge );

		DisplayString *label = text->buttons[ each ];
		label->setFont( font );
		label->setText( each == REPLAY_PAUSE_BUTTON ? TheGameText->fetch( paused ? "GUI:ReplayResume" : "GUI:Pause" ) :
										( each < REPLAY_EXTRA_BUTTONS ? UnicodeString( REPLAY_EXTRA_LABELS[ each ] ) : UnicodeString( REPLAY_SPEED_LABELS[ each - REPLAY_FIRST_SPEED ] ) ) );
		Int labelWidth, labelHeight;
		label->getSize( &labelWidth, &labelHeight );
		label->draw( button.lo.x + ( w - labelWidth ) / 2, button.lo.y + ( h - labelHeight ) / 2, white, shadow );
	}

	const IRegion2D &track = layout.track;
	const Int trackWidth = track.hi.x - track.lo.x;
	const Int trackHeight = track.hi.y - track.lo.y;
	TheDisplay->drawFillRect( track.lo.x, track.lo.y, trackWidth, trackHeight, GameMakeColor( 30, 30, 30, 230 ) );
	if( length > 0 )
		TheDisplay->drawFillRect( track.lo.x, track.lo.y, (Int)( (Int64)trackWidth * frame / length ), trackHeight, GameMakeColor( 220, 175, 60, 255 ) );
	TheDisplay->drawOpenRect( track.lo.x, track.lo.y, trackWidth, trackHeight, 1.0f, edge );
	// 2026-11-22: the dots a jump can go to, one every 30 seconds; the one under the pointer, or
	// held, grows and lights up
	const std::vector< UnsignedInt > &dots = InGameUI_replayDots();
	if( !dots.empty() && length > 0 )
	{
		const MouseIO *pointer = TheMouse->getMouseStatus();
		const Int hover = TheReplayStripDragging ? TheReplayStripDragDot : replayDotAt( layout, pointer->pos.x, pointer->pos.y );
		// not "small": windows.h (rpcndr.h) defines that as char
		const Int dotSize = max( 3, REAL_TO_INT_FLOOR( 4.0f * layout.unit ) );
		const Int hoverSize = max( dotSize + 2, REAL_TO_INT_FLOOR( 8.0f * layout.unit ) );
		const Int middle = ( track.lo.y + track.hi.y ) / 2;
		for( size_t i = 0; i < dots.size(); ++i )
		{
			const Bool on = (Int)i == hover;
			const Int size = on ? hoverSize : dotSize;
			const Int cx = replayTrackX( layout, dots[ i ] );
			const Color fill = on ? GameMakeColor( 255, 240, 170, 255 ) :
				( dots[ i ] <= frame ? GameMakeColor( 90, 60, 10, 255 ) : GameMakeColor( 205, 205, 205, 255 ) );
			TheDisplay->drawFillRect( cx - size / 2, middle - size / 2, size, size, fill );
			TheDisplay->drawOpenRect( cx - size / 2, middle - size / 2, size, size, 1.0f, shadow );
		}
	}
	}	// the old strip

	// 2026-11-24: the advance load's own screen, which W3DDisplay paints over everything once
	// the interface is drawn; the old one below when it cannot be shown
	if( preparing )
	{
		if( TheReplayLoadScreen == NULL )
			TheReplayLoadScreen = NEW ReplayLoadScreen;
		if( TheReplayLoadScreen->show( prepared, InGameUI_replayChecking() ) )
			return;
	}
	if( preparing )
	{
		const Int sw = (Int)TheDisplay->getWidth();
		const Int sh = (Int)TheDisplay->getHeight();
		TheDisplay->drawFillRect( 0, 0, sw, sh, GameMakeColor( 0, 0, 0, 255 ) );
		const Int barW = sw / 3;
		const Int barH = REAL_TO_INT_FLOOR( 10 * layout.unit );
		const Int barX = ( sw - barW ) / 2;
		const Int barY = sh / 2;
		TheDisplay->drawFillRect( barX, barY, barW, barH, GameMakeColor( 40, 40, 40, 255 ) );
		TheDisplay->drawFillRect( barX, barY, (Int)( barW * clamp( 0.0f, prepared, 1.0f ) ), barH, GameMakeColor( 220, 175, 60, 255 ) );
		TheDisplay->drawOpenRect( barX, barY, barW, barH, 1.0f, edge );
		UnicodeString words;
		// 2026-11-22: then the check, from every dot to the next
		if( InGameUI_replayChecking() )
			words.format( u"Checking the jumps on the timeline: %d%%", (Int)( 100.0f * clamp( 0.0f, prepared, 1.0f ) ) );
		else
			words.format( u"Preparing the replay for jumping: %d%%", (Int)( 100.0f * clamp( 0.0f, prepared, 1.0f ) ) );
		text->clock->setFont( font );		// (Frosted Glass) the glass bar never set it
		text->clock->setText( words );
		Int ww, wh;
		text->clock->getSize( &ww, &wh );
		text->clock->draw( ( sw - ww ) / 2, barY - wh - barH, white, shadow );
	}
}

//-------------------------------------------------------------------------------------------------
/** Every press on the strip is the strip's, so none becomes a click on the world under it. */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ReplayControlInput( GameWindow *window, UnsignedInt msg,
																			WindowMsgData mData1, WindowMsgData mData2 )
{
	const Int x = (Int)( mData1 & 0xFFFF );
	const Int y = (Int)( mData1 >> 16 );
	switch( msg )
	{
		case GWM_LEFT_DOWN:
		case GWM_LEFT_DOUBLE_CLICK:
		{
			const ReplayStripLayout layout = layOutReplayStrip();
			TheReplayTakeArmed = FALSE;		// (2026-12-05) a new press: only this one can be let go on Take Command
			if( InGameUI_replayPreparing( NULL ) )
				break;		// the replay is being made ready: nothing to press yet
			// (2026-12-04) Frosted Glass: the glass bar's own buttons open its windows; any other press on the
			// bar shuts its menus
			if( layout.glass )
			{
				const Int opens = regionHolds( layout.chevron, x, y ) ? GLASS_REPLAY_PLAYERS :
													( regionHolds( layout.stats, x, y ) ? GLASS_REPLAY_STATS :
													( regionHolds( layout.gear, x, y ) ? GLASS_REPLAY_OPTIONS : -1 ) );
				if( opens >= 0 )
				{
					GlassReplay_toggle( opens );
					GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
					break;
				}
				GlassReplay_closeMenus();
			}
			if( regionHolds( layout.buttons[ REPLAY_BACK_BUTTON ], x, y ) || regionHolds( layout.buttons[ REPLAY_ON_BUTTON ], x, y ) )
			{
				// 2026-11-22: to the dot 30 seconds back or on
				TheReplayStripJumpTo = replayStepDot( regionHolds( layout.buttons[ REPLAY_BACK_BUTTON ], x, y ) );
				GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
				break;
			}
			if( regionHolds( layout.buttons[ REPLAY_VIEW_BUTTON ], x, y ) )
			{
				TheInGameUI->runSpectatorAction( "playerview" );
				GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
				break;
			}
			// 2026-12-02: the game goes on from here as the match, the player's seat the player's own
			if( regionHolds( layout.buttons[ REPLAY_TAKE_BUTTON ], x, y ) )
			{
				TheReplayTakeHeld = layout.glass;		// (2026-12-05) Frosted Glass: drawn down till the button is let go
				// (2026-12-05) it takes command when it is let go on it (GWM_LEFT_UP), not here
				TheReplayTakeArmed = TRUE;
				break;
			}
			// 2026-11-22: the timeline takes a press only on a dot; anywhere else on it the press does nothing
			{
				const Int dot = replayDotAt( layout, x, y );
				if( dot >= 0 )
				{
					TheReplayStripDragging = TRUE;
					TheReplayStripDragDot = dot;
					break;
				}
				if( regionHolds( layout.track, x, y ) )
					break;
			}
			if( regionHolds( layout.buttons[ REPLAY_PAUSE_BUTTON ], x, y ) )
			{
				TheInGameUI->runSpectatorAction( "replay:pause" );
				TheReplayPauseSoundPending = TRUE;		// played by the next picture: the pause drops this frame's sounds
				break;
			}
			for( Int each = REPLAY_FIRST_SPEED; each < REPLAY_BUTTONS; each++ )
				if( regionHolds( layout.buttons[ each ], x, y ) )
				{
					setReplaySpeed( each - REPLAY_FIRST_SPEED );
					GlassSound_playSlot( GLASS_SLOT_REPLAY_BAR );
					return MSG_HANDLED;
				}

			// the strip's ground: a press carries it, a double click sends it home
			if( msg == GWM_LEFT_DOUBLE_CLICK )
			{
				TheReplayStripMoving = FALSE;
				TheReplayStripPlaced = FALSE;
				break;
			}
			TheReplayStripMoving = TRUE;
			TheReplayStripGrab.x = x - layout.strip.lo.x;
			TheReplayStripGrab.y = y - layout.strip.lo.y;
			break;
		}

		case GWM_LEFT_DRAG:
			// held and moved: the dot under the pointer now, or none, which jumps nowhere on release
			if( TheReplayStripDragging )
				TheReplayStripDragDot = replayDotAt( layOutReplayStrip(), x, y );
			break;

		case GWM_LEFT_UP:
			TheReplayTakeHeld = FALSE;
			// (2026-12-05) Take Command and Conquer, pressed and now let go on it, takes command - the
			// press the bar's own (the window manager still has the bar as the window the press grabbed)
			if( TheReplayTakeArmed )
			{
				TheReplayTakeArmed = FALSE;
				if( TheWindowManager->winGetGrabWindow() == window && !InGameUI_replayPreparing( NULL )
						&& regionHolds( layOutReplayStrip().buttons[ REPLAY_TAKE_BUTTON ], x, y ) )
				{
					TheInGameUI->runSpectatorAction( "replay:takecommand" );
					GlassSound_playSlot( GLASS_SLOT_TAKE_COMMAND );
				}
			}
			if( TheReplayStripDragging )
			{
				TheReplayStripDragDot = replayDotAt( layOutReplayStrip(), x, y );
				endReplayStripDrag();
			}
			if( TheReplayStripJumpTo >= 0 )
			{
				const Int to = TheReplayStripJumpTo;
				TheReplayStripJumpTo = -1;
				jumpToReplayDot( (UnsignedInt)to );
			}
			break;

		case GWM_RIGHT_DOWN:
		case GWM_RIGHT_UP:
		case GWM_MIDDLE_DOWN:
		case GWM_MIDDLE_UP:
			break;

		default:
			return MSG_IGNORED;
	}

	return MSG_HANDLED;

}  // end ReplayControlInput

//-------------------------------------------------------------------------------------------------
/** System callback for the control bar parent */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ReplayControlSystem( GameWindow *window, UnsignedInt msg, 
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg ) 
	{

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{

			break;

		}  // end button selected

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{
			// (2026-12-04) Frosted Glass: its windows and what it noted of this replay go with the strip
			GlassReplay_shutdown();
			GlassReplay_forgetSamples();
			ReplayStripText *text = (ReplayStripText *)window->winGetUserData();
			if( text == NULL )
				break;
			TheDisplayStringManager->freeDisplayString( text->clock );
			for( Int each = 0; each < REPLAY_BUTTONS; each++ )
				TheDisplayStringManager->freeDisplayString( text->buttons[ each ] );
			delete text;
			window->winSetUserData( NULL );
			break;
		}

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}  // end switch( msg )

	return MSG_HANDLED;

}  // end ControlBarSystem

