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

// FILE: MirrorMadnessBadge.h ////////////////////////////////////////////////////////////////////
// (2026-12-13 MMB) The Mirror Madness badge in the main menu: the rendered menu moves (Solo Play to
// the Challenge, the Challenge to Mirror Madness and back, back to Solo Play), each with its explosion and its
// sound, and the Mirror Madness levels' shield with its arrows
// going back and forth on one clock.  MirrorMadnessBadge.cpp.
// (2026-12-13 G46) The EEVEE renders: the menu's own Challenge pictures are the badge's frames, drawn where
// the menu draws its own, and the badge flies off with the player when he picks a difficulty or a level (its exits).
// (2026-12-18 G78) The levels' independent quarters: Q3 and Q4
// open and close each on its own clock, at once with the mouse, the shield in three parts while both move; Back hurries
// them to their ends first; a level's exit flies the whole stack off by a table that came with the pictures.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef MIRROR_MADNESS_BADGE_H
#define MIRROR_MADNESS_BADGE_H

#include "Lib/BaseType.h"

class GameWindow;

enum
{
	MMB_MOVE_SOLO_TO_CHALLENGE = 1,		///< CHALLENGE clicked in Solo Play
	MMB_MOVE_CHALLENGE_TO_MIRROR = 2,	///< MIRROR MADNESS clicked in the Challenge's difficulties
	MMB_MOVE_MIRROR_TO_CHALLENGE = 3,	///< Back in the Mirror Madness levels
	MMB_MOVE_CHALLENGE_TO_SOLO = 4,		///< Back in the Challenge's difficulties
	MMB_MOVE_EXIT_CHALLENGE = 5,		///< (G46) EASY, MEDIUM or HARD in the Challenge: the badge flies off at once
	MMB_MOVE_EXIT_LEVEL = 6				///< (G46) a Mirror Madness level: MirrorMadnessBadge_startLevelExit
};

// ---- the main menu's side (MainMenu.cpp) ----
void MirrorMadnessBadge_menuInit( GameWindow *parentMainMenu );	///< the menu (back) up: its windows, a clean start
void MirrorMadnessBadge_menuLeft( void );								///< the menu going: what is up fades out
Bool MirrorMadnessBadge_startMove( Int move );						///< FALSE when the badge cannot play: the menu does as before
/// (G46) a Mirror Madness level clicked: its exit flies the shield off on the arrows' next loop frame 1, and takeSwap
/// gives MMB_MOVE_EXIT_LEVEL once it has started (the level starts then).  FALSE: the menu does as before
Bool MirrorMadnessBadge_startLevelExit( Int level );
Bool MirrorMadnessBadge_busy( void );									///< a move's badge pictures are up or waiting: menu clicks wait
Int MirrorMadnessBadge_takeSwap( void );								///< the move whose covering frames are up now (2 or 3), or a level's exit that has started (6), once; 0 otherwise
void MirrorMadnessBadge_hoverLevel( Int level );					///< the mouse on Mirror Madness level 1, 2 or 3
Bool MirrorMadnessBadge_hidesWindow( const GameWindow *window );	///< the menu's own Challenge pictures the badge stands in for
Bool MirrorMadnessBadge_quietsWindow( const GameWindow *window );	///< ...and whose sounds its own sound stands in for
/// (G46) the badge's frame for one of the menu's Challenge pictures drawn in the window's place (TRUE), instead of its
/// own picture; ...At: where the menu draws that window's picture moved or grown (left, top, right, bottom on the screen)
Bool MirrorMadnessBadge_drawsWindow( GameWindow *window );
Bool MirrorMadnessBadge_drawsWindowAt( GameWindow *window, Int left, Int top, Int right, Int bottom );
void MirrorMadnessBadge_forgetWindow( const GameWindow *window );	///< (G46) a window being destroyed (GameWindowManager::winDestroy)

// ---- the display's side (W3DDisplay.cpp) ----
void MirrorMadnessBadge_paint( void );									///< over the windows, under the mouse, every picture
void MirrorMadnessBadge_paintBehind( void );							///< (G47) the explosion, before the windows: behind the logo

struct MMBadgeTexture;
/// a see-through 32-bit texture at least that big (premultiplied B,G,R,A), NULL when the device cannot have one
extern MMBadgeTexture *(*TheMMBadgeTextureMake)( Int width, Int height );
extern void (*TheMMBadgeTextureFree)( MMBadgeTexture *texture );
extern void (*TheMMBadgeTextureSize)( MMBadgeTexture *texture, Int *width, Int *height );
/// rows into its top left corner
extern Bool (*TheMMBadgeTextureWrite)( MMBadgeTexture *texture, Int width, Int height, const void *rows, Int pitch );
/// its top left width x height over that box of the screen, premultiplied, opacity 0..1
extern void (*TheMMBadgeTextureDraw)( MMBadgeTexture *texture, Int width, Int height, Real left, Real top, Real right,
	Real bottom, Real opacity );
/// (G78) a part of it - the texels sx0, sy0 to sx1, sy1 of the picture written at its top left - over that box of the screen
extern void (*TheMMBadgeTextureDrawPart)( MMBadgeTexture *texture, Real sx0, Real sy0, Real sx1, Real sy1, Real left, Real top,
	Real right, Real bottom, Real opacity );

// ---- the shell's picture test ("62:7", MainMenu.cpp) ----
enum
{
	MMB_TEST_MOVE = 1,			///< value: the move's frame on the screen, at least
	MMB_TEST_LEVEL,				///< value: the level, standing (its arrows going)
	MMB_TEST_OPENING,				///< value: the opening's frame, 1-23
	MMB_TEST_CLOSING,				///< value: the closing's frame, 1-23
	MMB_TEST_QUIET,					///< nothing of the badge on the screen
	MMB_TEST_LOOP,					///< (G46b) value: level x 100 + the arrows' loop frame (1-45), the level standing
	MMB_TEST_REWIND,				///< (G78) value: the quarter (3 or 4) whose arrow hurries to loop frame 1 before it closes
	MMB_TEST_PARTS					///< (G78) the shield drawn in its three parts (Q3 and Q4 moving at once)
};
void MirrorMadnessBadge_testPicture( const char *name, Int what, Int value );
Bool MirrorMadnessBadge_testPictureTaken( void );
/// (G46) a picture as the move `which` shows each of those frames (its clip's own numbers), one more a second after
/// the last; then the game quits if quitAfter - the menu that asked may be gone by then (an exit)
void MirrorMadnessBadge_testSeries( const char *name, Int which, const Int *frames, Int count, Bool quitAfter );
Bool MirrorMadnessBadge_testWarm( void );		///< (G46) the badge's cache is made (or the badge is off)
Bool MirrorMadnessBadge_testSeriesDone( void );	///< (G46b) the series asked for has all its pictures
void MirrorMadnessBadge_testLog( const char *when );

#endif // MIRROR_MADNESS_BADGE_H
