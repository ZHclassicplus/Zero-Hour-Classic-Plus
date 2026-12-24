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

// (2026-12-04, round 6) The General's Promotion window (GeneralsExpPoints.wnd: the stars button or
// Shift+Tab) in Frosted Glass, as the picture "R6 B - General's Promotion in glass" has it: the window a pane of
// glass, the powers in glass tiles - bought (a green tick), can be bought now (a thin blue edge), not yet (grey,
// with a lock), an empty place (a dark glass tile) - the mouse over a tile drawing the thin gold line round it
// and a glass bubble over the window with the power's name, its cost and what it does, the points left in a
// glass box, Done a glass pill, the rank under it with its stars.  Under every other bar style the window looks
// and works exactly as it always did: the windows keep their own drawing, places and tooltips.

#pragma once

#ifndef __GLASSPROMOTION_H_
#define __GLASSPROMOTION_H_

#include "Lib/BaseType.h"

class GameWindow;

/// the promotion window's windows get the glass drawing; GenExpParent and everything in it.  Call it once the
/// layout is made (ControlBar::init, after the science windows are found); again for a new layout is fine
extern void GlassPromotion_attach( GameWindow *parent );
/// the General's Promotion window is open (the selection bar's stars pill shows lit while it is)
extern Bool GlassPromotion_isOpen( void );
/// (2026-12-05) HUD Edit Mode's place and size were put on the window's windows (ControlBar::placePurchaseScienceForHud):
/// where each stands now is its own place again, the one every other style shows, and the glass lays them out afresh
extern void GlassPromotion_relaid( void );
/// (2026-12-11; G19) the powers path's Path and Clear buttons made in the window (they are not in its layout); call it
/// before ControlBar::placePurchaseScienceForHud first takes the window's pieces down, so HUD Edit Mode sizes them with it
extern void GlassPromotion_makePathButtons( GameWindow *parent );
/// (G19) the powers path's Path and Clear buttons shown and named as the path has them now (every frame,
/// PowersPath_update)
extern void GlassPromotion_pathButtons( void );
/// (G19) the power's tile at a point of the screen, shown, enabled or not; NULL none
extern GameWindow *GlassPromotion_tileAt( Int x, Int y );
/// (G70) the powers path's profiles' menu, beside Clear while picking: the Profile button opens it or shuts it; anything else
/// the window does shuts it
extern void GlassPromotion_toggleProfileMenu( void );
extern void GlassPromotion_closeProfileMenu( void );
extern Bool GlassPromotion_profileMenuOpen( void );

#endif // __GLASSPROMOTION_H_
