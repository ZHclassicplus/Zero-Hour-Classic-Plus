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

// (2026-12-04) Frosted Glass's sounds.  Made from scratch (free to use), they follow the game's own volume:
//   GLASS_SOUND_SMALL         "Soft pop" (sound 4): the small buttons - the command bar's, the selection
//                             bar's, the minimap's, the small round slide buttons, the replay bar's own
//   GLASS_SOUND_BIG           "Deep bubble" (sound 5): big things - opening an in-game menu, Escape, the mouse
//                             coming onto a button in those menus, Shift+Tab and the General's Promotion stars
//                             button, the big button that puts every bar down
//   GLASS_SOUND_TAKE_COMMAND  the deep bubble with a reverb swelling up before it and a reverb tail after it: the
//                             replay bar's Take Command and Conquer button
// Only while the bar wears Frosted Glass: under the other bar styles every button sounds as it always did.

#pragma once

#ifndef __GLASSSOUND_H_
#define __GLASSSOUND_H_

#include "Lib/BaseType.h"
#include "Common/UnicodeString.h"

enum GlassSoundKind
{
	GLASS_SOUND_SMALL = 0,
	GLASS_SOUND_BIG,
	GLASS_SOUND_TAKE_COMMAND,

	GLASS_SOUNDS
};

/// plays it (nothing when the bar does not wear Frosted Glass)
extern void GlassSound_play( Int kind );
/// the bar wears Frosted Glass, so its buttons sound as glass
extern Bool GlassSound_isOn( void );

//-------------------------------------------------------------------------------------------------
// (2026-12-04) Button Sounds, as a phone's sound settings: a library of sounds - the ones that come
// with the style and any the player adds to its folder - and, for each part of the interface, whether it sounds
// and which sound it plays, under one volume of their own that starts low.  Saved with the layout (HudLayout.ini),
// Save / Revert All Changes like the rest of HUD Edit Mode.
//-------------------------------------------------------------------------------------------------
enum GlassSoundSlot
{
	GLASS_SLOT_MINIMAP = 0,				///< the minimap's buttons and its slide button
	GLASS_SLOT_COMMAND_BAR,				///< the command bar's buttons: cameos, Options, Idle worker, Beacon, Chat, idle units; its slide button
	GLASS_SLOT_SELECTION_BAR,			///< the selection bar's buttons, the general's powers' shortcuts, its slide button
	GLASS_SLOT_TALKING_HEAD,			///< the Talking Head's slide button
	GLASS_SLOT_BIG_BUTTONS,				///< the big button that puts every bar down, the General's stars and Shift+Tab
	GLASS_SLOT_PROMOTION,					///< the General's Promotion window: its powers and Done
	GLASS_SLOT_REPLAY_BAR,				///< the replay bar's buttons, its menus and windows
	GLASS_SLOT_TAKE_COMMAND,			///< the replay bar's Take Command and Conquer
	GLASS_SLOT_STANDINGS,					///< the spectator's WATCH / STANDINGS panel
	GLASS_SLOT_MENUS,							///< the in-game menus: opening them, Escape, the mouse coming onto their buttons
	GLASS_SLOT_EDIT_MODE,					///< HUD Edit Mode's buttons, and the mouse coming onto them

	GLASS_SLOTS
};

/// plays the sound picked for that part of the interface; nothing when its sound is off or the bar is not glass
extern void GlassSound_playSlot( Int slot );
/// "Minimap", "Command Bar" ... as the settings name them
extern const WideChar *GlassSound_slotName( Int slot );

// the library: every .wav file in the sounds folder, sorted by name, the style's own and the player's
extern void GlassSound_libraryRefresh( void );						///< look in the folder again (a list of sounds opening calls it)
extern Int GlassSound_libraryCount( void );
extern UnicodeString GlassSound_libraryName( Int index );			///< the file's name without ".wav": "Soft pop"
extern Bool GlassSound_libraryIsOwn( Int index );						///< it came with the style (FALSE: the player added it)
extern UnicodeString GlassSound_libraryFolder( void );				///< the folder, in full, to show the player where to put his own
extern void GlassSound_preview( Int index );								///< plays it now at the button sounds' volume (a list's row, the slider)

// the settings
extern Bool GlassSound_slotOn( Int slot );
extern void GlassSound_setSlotOn( Int slot, Bool on );
extern Int GlassSound_slotSound( Int slot );								///< index into the library (its default when the picked file is gone)
extern void GlassSound_setSlotSound( Int slot, Int index );
extern Int GlassSound_volume( void );										///< 0-100, under the game's own Sound Effects volume; 30 to begin with
extern void GlassSound_setVolume( Int percent );
extern void GlassSound_resetSettings( void );								///< every part back to its own sound, on, the volume back to 30

// kept with the layout: ControlBar's hudLayoutLoad / HudLayout_save / revert / HudLayout_isDirty call these
class UserPreferences;
extern void GlassSound_loadSettings( UserPreferences &prefs );
extern void GlassSound_saveSettings( UserPreferences &prefs );
extern void GlassSound_revertSettings( void );
extern Bool GlassSound_settingsDirty( void );

#endif // __GLASSSOUND_H_
