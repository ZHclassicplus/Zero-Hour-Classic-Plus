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

// (2026-12-04 G4) The windows the in-game Escape menu opens, in Frosted Glass: the Escape menu
// looks like everything else in the glass, and so do the windows that open from it - Options,
// Save / Load and the rest.  So in a match, while the bar wears Frosted Glass, the Options window
// (OptionsMenuClassic.wnd), the Save / Load window (PopupSaveLoad.wnd) and every message box (MessageBox.wnd,
// QuitMessageBox.wnd: Exit, Restart, Surrender, the resolution's question) are drawn as HUD Edit Mode's glass windows
// are: the window a pane of glass, the buttons glass pills (the one that says yes in blue), the tick boxes small glass
// squares that turn blue when ticked, the sliders a thin track with a round white knob, the drop-down lists and the
// boxes to type in wells sunk into the glass, the open lists heavier glass hanging from their field, Options' page
// buttons one well with the open page's pill in blue, the lettering Inter.
//
// Only the drawing changes.  Every window stays the window it was - the same place, the same size, the same callbacks,
// the same values, the same keys - and keeps its own drawing, which it gets back the moment the glass is off (the shell,
// another bar style, the match over).  The glass sounds these windows make are GlassSound's (GlassSoundHooks.h: their
// buttons are an in-game menu's, the Menus sound).

#pragma once

#ifndef __GLASSMENUS_H_
#define __GLASSMENUS_H_

#include "Lib/BaseType.h"

class GameWindow;
class WindowLayout;

/// the in-game menus wear the glass: a match is on (not the shell's map behind the main menu) and the bar wears Frosted
/// Glass - the test the glass sounds use (GlassSound_isOn)
extern Bool GlassMenus_isOn( void );

/// 'root' and every window in it get the glass drawing, each keeping its own for every moment the glass is off; nothing
/// happens unless GlassMenus_isOn().  Dressing the same windows again is fine (a layout kept from an earlier opening).
/// GameWindowManager::gogoMessageBox calls it.
extern void GlassMenus_dress( GameWindow *root );
/// ...every window of a layout (OptionsMenuInit, SaveLoadMenuInit)
extern void GlassMenus_dressLayout( WindowLayout *layout );

/// the test build's unattended pictures: scenes 900 and up of ZH_REPLAY_AUTOTEST "32:N" (InGameUI.cpp sends them here)
enum { GLASS_MENUS_TEST_FIRST = 900, GLASS_MENUS_TEST_LAST = 999 };
extern void GlassMenus_testScene( Int scene );

#endif // __GLASSMENUS_H_
