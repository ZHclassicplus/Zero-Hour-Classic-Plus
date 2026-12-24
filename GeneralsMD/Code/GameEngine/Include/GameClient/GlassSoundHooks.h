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

// (2026-12-04) Frosted Glass's sounds as the window system asks for them (GameClient/GlassSound.h is
// what everything else calls).  A window's sound is the Button Sounds part (GlassSoundSlot) it belongs to, read off
// the first name up its tree (GUIEdit's "ControlBar.wnd:ButtonOptions"):
//   ControlBar.wnd - the piece it is on (HudGlass_pieceOfWindow): Minimap, Command Bar or Selection Bar; its
//     ButtonGeneral (the stars) and ButtonLarge (every bar down): Big Buttons.  A press only, never the mouse over.
//   the general's powers (GenPowersShortcutBar*.wnd): Selection Bar.  The General's Promotion
//     (GeneralsExpPoints.wnd, its powers and Done): Promotion.  A press only.
//   Options (ControlBar.wnd:ButtonOptions): the Menus' sound, once the in-game menu it opens is up
//     (GLASS_SOUND_FOR_ACTION): opening it pauses a single player game, and the pause stops every sound then
//     sounding and drops every one still on its way.
//   anything else up in a match - the in-game menus (QuitMenu.wnd, OptionsMenu.wnd and what they open,
//     MessageBox.wnd, PopupSaveLoad.wnd, PopupReplay.wnd, Diplomacy.wnd ...): Menus, on a press and when the
//     mouse comes onto one of their buttons.
// Only while the bar wears Frosted Glass and a match is on (GlassSound_isOn); otherwise nothing is played and every
// window keeps its own sound.  A part switched off in Button Sounds is silent: its glass sound still stands in for
// the window's own click.

#pragma once

#ifndef __GLASSSOUNDHOOKS_H_
#define __GLASSSOUNDHOOKS_H_

#include "Lib/BaseType.h"

class GameWindow;

enum GlassSoundWhy
{
	GLASS_SOUND_FOR_PRESS = 0,		///< pressed (a click, or its key)
	GLASS_SOUND_FOR_HOVER,				///< the mouse came onto it
	GLASS_SOUND_FOR_ACTION,				///< its press was just acted on (GBM_SELECTED went out): a sound that waits
																///< for that (Options') plays now; FALSE and nothing for every other window
};

/// TRUE when it played the window's glass sound, which then stands in for the window's own (its GUIClick):
/// the caller plays nothing of its own.  FALSE: no glass sound for it, the window sounds as it always did.
extern Bool GlassSound_window( GameWindow *window, Int why );

#endif // __GLASSSOUNDHOOKS_H_
