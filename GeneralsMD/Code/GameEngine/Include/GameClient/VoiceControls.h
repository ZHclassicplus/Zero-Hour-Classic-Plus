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

// FILE: VoiceControls.h //////////////////////////////////////////////////////////////////////////
// 2026-11-29.  The voice commands' settings, the families of units and buildings the menu
// shows them by, and the words a player adds of his own.
//
// The voice helper (the newest VoiceHelper\VoiceCommands-v*.ps1 beside the game, which starts it) listens while the space bar is held
// and presses the keys of the built-in commands, as it always did.  What it listens for comes from
// VoiceControls.ini in the user data folder, which only the game writes: the built-in commands'
// words, the player's own words and what each does, the seats a transport fills first when told to
// mount, which buildings a capture goes for first, and which planes "prepare to strike" takes.  A
// word of the player's own reaches the game as a window message (WM_APP_VOICE) naming the word, and
// the game does what it stands for (VoiceControls_serve) with the orders a click would give.
//
// Profiles: "Default" is the built-in setup, compiled in (and taken from Data\VoiceControlsDefault.ini
// beside the game when that file is there, so a new default needs no new build); a player saves his
// own under a name in VoiceProfiles\ and can always go back to Default.  How a player's voice says
// the words (VoiceTraining.ini) is his own and goes in no profile.
//
// Nothing here is simulation: every order is a message the player could have clicked, recorded in
// the replay as such.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __VOICECONTROLS_H_
#define __VOICECONTROLS_H_

#include "Common/AsciiString.h"
#include "Common/UnicodeString.h"
#include <vector>

class ThingTemplate;
class CommandButton;

enum VoiceFaction { VOICE_USA = 0, VOICE_CHINA, VOICE_GLA, VOICE_TECH, VOICE_FACTION_COUNT };
enum VoiceKind { VOICE_KIND_INFANTRY = 0, VOICE_KIND_VEHICLE, VOICE_KIND_AIRCRAFT, VOICE_KIND_BUILDING };

/// one button of a family, the same button on every general's version of it
struct VoiceAbility
{
	AsciiString key;							///< the button's TextLabel, or its name when it has none
	const CommandButton *button;	///< the first member's copy of it
};

/// one general's version of a family
struct VoiceMember
{
	const ThingTemplate *tmpl;
	AsciiString side;							///< "America", "AmericaAirForceGeneral" ...
	Int seats;										///< the transport's seats, 0 when it carries nobody
	AsciiString variant;					///< the seat plan this one fills by: the first member of its display name
};

/// a card in the menu: every general's version of one unit or building
struct VoiceFamily
{
	AsciiString key;							///< the faction's own template name, eg AmericaInfantryRanger
	Int faction;									///< VoiceFaction
	Int kind;											///< VoiceKind
	const ThingTemplate *base;
	std::vector<VoiceMember> members;
	std::vector<VoiceAbility> abilities;
	Int seats;										///< the most seats a member has
	Bool rider;										///< infantry that can board a transport
	Bool capturer;								///< can capture buildings
	Bool capturable;							///< a building a capture can take
	Int order;										///< where it stands in its tab
};

/// the built-in commands, in the order the menu lists them
enum VoiceCommandId
{
	VOICE_CMD_PREPARE = 0,
	VOICE_CMD_LAUNCH,
	VOICE_CMD_NUMBERS,
	VOICE_CMD_CLEAR,
	VOICE_CMD_MOUNT,
	VOICE_CMD_DROP,
	VOICE_CMD_FORCEFIRE,
	VOICE_CMD_ABORT,
	VOICE_CMD_CAPTURE,
	VOICE_CMD_COUNT
};

struct VoiceAction
{
	AsciiString family;		///< family key
	AsciiString ability;	///< VoiceAbility key
	Int count;						///< units to build, for a build button
};

/// a word of the player's own and what it does
struct VoiceBinding
{
	AsciiString id;													///< stable name, eg word3
	std::vector<AsciiString> words;					///< the first is the word itself
	std::vector<VoiceAction> actions;
};

/// the seats of one transport, front to back: a family key, or empty for anyone
struct VoiceSeatPlan
{
	AsciiString variant;
	std::vector<AsciiString> seats;
	Bool strict;			///< a marked seat takes only its own kind
	Bool called;			///< comes for infantry told to mount with no transport selected
};

enum { VOICE_CAPTURE_TIERS = 3, VOICE_CAPTURE_ANY = 3, VOICE_CAPTURE_NEVER = 4 };

struct VoiceSettings
{
	std::vector<AsciiString> words[ VOICE_CMD_COUNT ];
	std::vector<VoiceBinding> bindings;
	std::vector<VoiceSeatPlan> seatPlans;
	std::vector<AsciiString> capture[ VOICE_CAPTURE_TIERS ];	///< primary, secondary, tertiary
	std::vector<AsciiString> captureNever;
	std::vector<AsciiString> strikePlanes;										///< aircraft families "prepare to strike" takes
};

/// how this player's voice says one command or word (VoiceTraining.ini)
/// one take the player kept while training (2026-11-29: every recording counts, and training again adds to them)
struct VoiceRecording
{
	AsciiString wav;												///< the take as the helper saved it (VoiceTraining\<id>\<time>.wav)
	Real target;														///< how sure the recognizer was it heard the command itself, 0 if not
	std::vector<AsciiString> dictation;			///< what Windows wrote it down as, best first
};

struct VoiceTrained
{
	AsciiString id;													///< command name or binding id
	std::vector<AsciiString> learned;				///< what the recognizer heard instead
	Real floor;															///< the sureness it fires at, 0 for the helper's own
	Int takes;															///< every take kept, also those from before the recordings were kept
	std::vector<VoiceRecording> recordings;	///< the kept takes, oldest first
};

/// how many takes of a command or word the player has kept
Int VoiceControls_recordingCount( const AsciiString& id );

// the families ------------------------------------------------------------------------------------
void VoiceControls_buildCatalogue( void );
const std::vector<VoiceFamily>& VoiceControls_families( void );
const VoiceFamily *VoiceControls_family( const AsciiString& key );
const VoiceFamily *VoiceControls_familyOf( const ThingTemplate *tmpl );
const VoiceMember *VoiceControls_memberOf( const ThingTemplate *tmpl );
const VoiceAbility *VoiceControls_ability( const VoiceFamily *family, const AsciiString& key );
UnicodeString VoiceControls_familyName( const VoiceFamily *family );
UnicodeString VoiceControls_thingName( const ThingTemplate *t );		///< its name for the menu, cleaned
UnicodeString VoiceControls_abilityName( const VoiceAbility *ability );
AsciiString VoiceControls_buttonKey( const CommandButton *button );

// the settings ------------------------------------------------------------------------------------
const char *VoiceControls_commandName( Int command );			///< "prepare" ...
UnicodeString VoiceControls_commandTitle( Int command );
UnicodeString VoiceControls_commandHelp( Int command );
const char *VoiceControls_commandKeys( Int command );			///< "Ctrl+Shift+P" ...
VoiceSettings& VoiceControls_settings( void );								///< the working copy, loaded the first time
void VoiceControls_defaults( VoiceSettings& out );
Bool VoiceControls_save( void );															///< the working copy to VoiceControls.ini
AsciiString VoiceControls_profileName( void );
Bool VoiceControls_isDefault( void );													///< the working copy is Default, unchanged
std::vector<AsciiString> VoiceControls_profiles( void );
Bool VoiceControls_saveProfile( const AsciiString& name );
Bool VoiceControls_loadProfile( const AsciiString& name );
void VoiceControls_resetToDefault( void );
VoiceSeatPlan *VoiceControls_findSeatPlan( const AsciiString& variant );
VoiceSeatPlan& VoiceControls_seatPlanFor( const AsciiString& variant );	///< made from its default when missing
VoiceSeatPlan VoiceControls_seatPlanCopy( const AsciiString& variant );	///< the same, as a copy, the settings untouched
Int VoiceControls_captureTierOf( const AsciiString& familyKey );			///< 0-2, VOICE_CAPTURE_ANY or VOICE_CAPTURE_NEVER
void VoiceControls_setCaptureTier( const AsciiString& familyKey, Int tier );
Bool VoiceControls_strikesWith( const AsciiString& familyKey );
void VoiceControls_setStrikesWith( const AsciiString& familyKey, Bool on );
VoiceBinding *VoiceControls_binding( const AsciiString& id );
AsciiString VoiceControls_newBindingId( void );
Bool VoiceControls_wordTaken( const AsciiString& word, const AsciiString& exceptId );
AsciiString VoiceControls_cleanWord( const AsciiString& word );
AsciiString VoiceControls_userPath( const char *leaf );

// how the player's voice says them ----------------------------------------------------------------
std::vector<VoiceTrained>& VoiceControls_training( void );
VoiceTrained *VoiceControls_trained( const AsciiString& id, Bool create );
Bool VoiceControls_saveTraining( void );

// in a match ----------------------------------------------------------------------------------------
const VoiceSeatPlan *VoiceControls_seatPlanOf( const ThingTemplate *transport );
Int VoiceControls_captureTier( const ThingTemplate *building );
Bool VoiceControls_isStrikePlane( const ThingTemplate *plane );
void VoiceControls_onHelperMessage( UnsignedInt word, UnsignedInt generation );	///< from the window procedure
void VoiceControls_serve( void );																									///< runs the words heard since

// (G467) The switch: the helper listens to the microphone, so it starts only for a player who has switched voice
// controls on - "VoiceControls = yes" in Options.ini, which the VOICE CONTROLS screen writes.  With no such line it
// is on where the user data folder holds a VoiceControls.ini or a VoiceTraining.ini already, else off.
Bool VoiceControls_switchedOn( void );			///< WinMain asks this before there is an engine
Bool VoiceControls_switch( Bool on );				///< the helper starts, or ends, at once; FALSE when Options.ini could not be written

// The voice helper starts with the game (2026-11-29): the newest VoiceHelper\VoiceCommands-vN.ps1 in the
// game's folder, unless one already listens.  It runs with the game's rights and closes when the game closes.
// (G470) One that listens for a game that is just closing is waited for beside the start, then ours is started.
Bool VoiceControls_startHelper( void );			///< TRUE when one listens or was started just now
Bool VoiceControls_helperStarting( void );	///< started from here in the last 30 seconds
const char *VoiceControls_helperNote( void );	///< why none could be started, else ""

#endif // __VOICECONTROLS_H_
