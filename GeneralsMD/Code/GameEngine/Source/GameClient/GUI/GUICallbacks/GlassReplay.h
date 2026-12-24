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

// FILE: GlassReplay.h ////////////////////////////////////////////////////////////////////////////
// (2026-12-04) Frosted Glass: the replay bar's glass windows and the helpers the glass replay bar
// (ReplayControls.cpp) draws with.  Everything is in the replay bar's units, 700 x 58 for the bar, a unit
// GlassUnit( screen height ) times the command bar's Edit Mode size: the numbers of the pictures (rounds
// 2-6, design code gen.py, lg.py, lg3.py, lg4.py).  Only while the bar wears Frosted Glass.
//
//   the Player menu     the Player pill's arrow: watch as the observer (the whole map, no fog) or as any player
//   the Stats window    the Stats pill: every player's numbers, live; dragged by its title, its own options
//                       behind its gear
//   the Options menu    the gear: the glass, the Stats window, the sounds, the info bubble, the gold line, the
//                       keys, Edit Mode, back to default; the pages open beside it
//   the info bubble     over the dot under the pointer: what happened in that half minute
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __GLASSREPLAY_H_
#define __GLASSREPLAY_H_

#include "Lib/BaseType.h"
#include "Common/UnicodeString.h"

class GameMessage;

/// the look's colours on this screen, and the unit
struct GlassUi
{
	Int look;										///< GlassLookIndex
	Real unit;									///< pixels in one of the bar's units
	UnsignedInt ink;						///< the writing (0xAARRGGBB)
	UnsignedInt sub;						///< the quieter writing
	UnsignedInt accent;					///< what is lit: the played part of the timeline, a switch that is on
	UnsignedInt glow;						///< the logo's and the timeline's glow, 0 for none (the light look)
	Bool light;									///< pale glass with dark writing
	UnsignedInt textShadow;			///< under the writing (the clear look), 0 for none
	UnsignedInt track;					///< the timeline's empty part
	UnsignedInt dotPlayed;			///< a dot behind the knob
	UnsignedInt dotAhead;				///< a dot ahead of it
};
extern GlassUi GlassUi_make( Real unit );

enum { GLASS_ALIGN_LEFT = 0, GLASS_ALIGN_CENTRE, GLASS_ALIGN_RIGHT };

/// writing kept from frame to frame under 'key' (laid out again only when its words or size change), drawn in the
/// box given in pixels: centred top to bottom, along it as 'align' says.  'size' in units, 'weight' 400-800.  The
/// width it took, in pixels.
extern Int GlassUi_text( UnsignedInt key, const UnicodeString &text, Real size, Int weight, UnsignedInt colour,
												 Real x, Real y, Real w, Real h, Int align, const GlassUi &ui );
/// ...its foot (the baseline) at y, starting at x: for two sizes on one line (the clock)
extern Int GlassUi_textOnBaseline( UnsignedInt key, const UnicodeString &text, Real size, Int weight, UnsignedInt colour,
																	 Real x, Real baseline, const GlassUi &ui );
/// how wide it would be, in pixels
extern Int GlassUi_textWidth( UnsignedInt key, const UnicodeString &text, Real size, Int weight, const GlassUi &ui );
/// a picture of the glass style's own (Glass_<name>) in the box given in pixels, in 'colour' (white: as it is)
extern void GlassUi_icon( const char *name, Real x, Real y, Real w, Real h, UnsignedInt colour );
/// ...centred on a point, 'w' by 'h' pixels
extern void GlassUi_iconAt( const char *name, Real cx, Real cy, Real w, Real h, UnsignedInt colour );
/// a filled circle, a filled pill (its ends round), a hairline, in pixels
extern void GlassUi_disc( Real cx, Real cy, Real r, UnsignedInt colour );
extern void GlassUi_pill( Real x0, Real y0, Real x1, Real y1, UnsignedInt colour );
extern void GlassUi_rule( Real x, Real y, Real w, Real h, UnsignedInt colour );
/// the round 3 switch, 28 x 15 units, its top left corner at x, y pixels
extern void GlassUi_switch( Real x, Real y, Bool on, const GlassUi &ui );
/// the timeline's white knob, 'size' units across, centred on a point
extern void GlassUi_knob( Real cx, Real cy, Real size, const GlassUi &ui );
/// every kept string freed (the replay is over)
extern void GlassUi_forget( void );

/// the bar's own choices, kept in HudLayout.ini (written at once)
extern Bool GlassReplay_infoBubble( void );		///< the glass info bubble over the dot under the pointer
extern Bool GlassReplay_goldLine( void );			///< the thin gold line round the bar when the pointer is over it

/// the windows over the bar
enum
{
	GLASS_REPLAY_PLAYERS = 0,		///< the Player menu
	GLASS_REPLAY_STATS,					///< the Stats window
	GLASS_REPLAY_STATS_OPTIONS,	///< ...and its options
	GLASS_REPLAY_OPTIONS,				///< the gear's Options menu
	GLASS_REPLAY_PAGE,					///< a page of the Options menu, beside it

	GLASS_REPLAY_WINDOWS
};
extern void GlassReplay_toggle( Int which );
extern Bool GlassReplay_isOpen( Int which );
/// the Player menu and the Options menu (with its page) shut
extern void GlassReplay_closeMenus( void );
/** Once a frame, from the bar: where it stands now (pixels) and its unit, so the windows stand by it; the
	* pointer's presses outside every window shut the menus.  'playerPill' and 'gear' are what the Player menu and
	* the Options menu hang from. */
extern void GlassReplay_update( const IRegion2D &bar, Real unit, const IRegion2D &playerPill, const IRegion2D &gear );
/// every window gone (the strip is destroyed, or the bar no longer wears glass)
extern void GlassReplay_shutdown( void );
/// the strip's own place back where it starts (ReplayControls.cpp): the Options menu's "back to default"
extern void ReplayControl_resetPlace( void );
/// (2026-12-05, the test build's pictures) the bar's look held for scenes 180-189 (ReplayControls.cpp), 0 lets go
extern void ReplayControl_testScene( Int scene );

/// what happened in the half minute from 'from' to 'to' (logic frames), for the info bubble: up to 'max' lines,
/// each a picture's name, the words and who; -1 when nothing was seen of it yet
struct GlassReplayEvent
{
	const char *icon;
	UnicodeString words;
	UnicodeString who;
};
extern Int GlassReplay_events( UnsignedInt from, UnsignedInt to, GlassReplayEvent *out, Int max );
/// once a frame, from the bar: what each player has lost and bought so far, kept every few seconds of the replay
extern void GlassReplay_sample( void );
extern void GlassReplay_forgetSamples( void );

/** (for GameLogic::processCommandList, beside logicMessageDispatcher) a player's order, counted for the Stats
	* window's APM.  Only read: nothing in the game changes. */
extern void GlassReplay_countOrder( const GameMessage *msg );

#endif // __GLASSREPLAY_H_
