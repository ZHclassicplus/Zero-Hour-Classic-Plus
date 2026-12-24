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

// (2026-12-04) Frosted Glass's sounds (GameClient/GlassSound.h, GameClient/GlassSoundHooks.h).
//
// Button Sounds, as a phone's sound settings.  The library is every .wav in Data\Audio\Sounds\Button Sounds
// that the mixer can play: the seven that come with the style (Bubble, Water drop, Glass tap, Soft pop, Deep
// bubble, Take Command (short) and (long)) and any the player puts there.  Each is an AudioEvent of the game's own
// kind, made here when the folder is read (no INI): the audio manager plays a sound effect from
// <AudioRoot>\<SoundsFolder>\<name>.wav, so to it a library sound is "Button Sounds\<file name>".  Each part of the
// interface (GlassSoundSlot) has its own sound, by the file's name, and can be switched off; one volume, 30 to
// begin with, goes on every glass sound under the game's own Sound Effects volume.  The settings are kept with the
// layout (HudLayout.ini): ButtonSound<Part> = <sound>, ButtonSound<Part>On = yes/no, ButtonSoundVolume = 30.
//
// A part whose sound file is gone plays its own sound, and with no library at all a glass button still answers
// with the game's GUIClick.  Under every other bar style, and outside a match (the main menus and the map behind
// them), nothing here plays and every button sounds as it always did; a preview in the settings always plays.

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "GameClient/GlassSound.h"
#include "GameClient/GlassSoundHooks.h"

#include "Common/AudioEventInfo.h"
#include "Common/AudioEventRTS.h"
#include "Common/FileSystem.h"
#include "Common/file.h"
#include "Common/GameAudio.h"
#include "Common/UserPreferences.h"
#include "GameClient/ControlBar.h"
#include "GameClient/GameWindow.h"
#include "GameLogic/GameLogic.h"

#include <algorithm>
#include <string.h>
#include <vector>

namespace
{

//-------------------------------------------------------------------------------------------------
// The library
//-------------------------------------------------------------------------------------------------

/// the folder, from the game's; the audio manager finds a sound effect under Data\Audio\Sounds, so the files are
/// "Button Sounds\<name>" to it
const char *const LIBRARY_FOLDER = "Data\\Audio\\Sounds\\Button Sounds\\";
const char *const LIBRARY_SOUND_PREFIX = "Button Sounds\\";
/// the AudioEvents made for the library: "ButtonSound:Soft pop"
const char *const LIBRARY_EVENT_PREFIX = "ButtonSound:";
/// larger than this is no button sound, and would crowd the sound cache (4 MB in AudioSettings.ini)
const Int LIBRARY_LARGEST_FILE = 2 * 1024 * 1024;

/// the sounds the style brings, by name and size: one the player put in their place under the same name is his
struct OwnSound
{
	const char *name;
	Int bytes;
};
const OwnSound OWN_SOUNDS[] =
{
	{ "Bubble", 11510 },
	{ "Water drop", 15038 },
	{ "Glass tap", 21212 },
	{ "Soft pop", 6218 },
	{ "Deep bubble", 15038 },
	{ "Take Command (short)", 95300 },
	{ "Take Command (long)", 146456 },
};

struct LibrarySound
{
	AsciiString name;		///< the file's name without ".wav", as the folder has it
	AsciiString event;	///< its AudioEvent
	Bool own;						///< it came with the style
};

std::vector< LibrarySound > theLibrary;
Bool theLibraryRead = FALSE;

UnsignedInt readU16( const unsigned char *at )
{
	return (UnsignedInt)at[ 0 ] | ( (UnsignedInt)at[ 1 ] << 8 );
}

UnsignedInt readU32( const unsigned char *at )
{
	return (UnsignedInt)at[ 0 ] | ( (UnsignedInt)at[ 1 ] << 8 ) | ( (UnsignedInt)at[ 2 ] << 16 ) | ( (UnsignedInt)at[ 3 ] << 24 );
}

/** Whether the mixer can play the file, read as AIL_WAV_info and the sound cache read it: a RIFF WAVE with its
	* chunks inside the file, a format chunk of plain PCM in 8 or 16 bits (AudioFileLoader keeps PCM or IMA ADPCM,
	* and the mixers read 8 or 16-bit samples), or IMA ADPCM, one or two channels, and a data chunk with something
	* in it.  24 or 32 bits, floating point, WAVE_FORMAT_EXTENSIBLE, MP3 in a WAV: not played, so not listed. */
Bool playableWave( const AsciiString &path, Int *bytes )
{
	*bytes = 0;
	File *file = TheFileSystem ? TheFileSystem->openFile( path.str(), File::READ | File::BINARY ) : NULL;
	if( file == NULL )
		return FALSE;
	const Int size = file->size();
	*bytes = size;

	Bool format = FALSE, data = FALSE;
	unsigned char head[ 12 ];
	if( size >= 44 && size <= LIBRARY_LARGEST_FILE && file->read( head, 12 ) == 12
			&& memcmp( head, "RIFF", 4 ) == 0 && memcmp( head + 8, "WAVE", 4 ) == 0 )
	{
		// the mixer walks the chunks to the RIFF's own end and trusts every size it reads
		const UnsignedInt riffEnd = readU32( head + 4 ) + 8;
		if( riffEnd <= (UnsignedInt)size )
		{
			UnsignedInt at = 12;
			while( at + 8 <= riffEnd && !( format && data ) )
			{
				unsigned char chunk[ 8 ];
				if( file->seek( (Int)at, File::START ) != (Int)at || file->read( chunk, 8 ) != 8 )
					break;
				const UnsignedInt chunkBytes = readU32( chunk + 4 );
				if( chunkBytes > riffEnd - at - 8 )
					break;		// past the end: the mixer would read beyond the file
				if( memcmp( chunk, "fmt ", 4 ) == 0 )
				{
					unsigned char fmt[ 16 ];
					if( chunkBytes < 16 || file->read( fmt, 16 ) != 16 )
						break;
					const UnsignedInt tag = readU16( fmt ), channels = readU16( fmt + 2 ), rate = readU32( fmt + 4 );
					const UnsignedInt align = readU16( fmt + 12 ), bits = readU16( fmt + 14 );
					const Bool pcm = tag == 0x0001 && ( bits == 8 || bits == 16 ) && align == channels * ( bits / 8 );
					const Bool adpcm = tag == 0x0011 && bits == 4 && align > 4 * channels;
					format = ( pcm || adpcm ) && channels >= 1 && channels <= 2 && rate >= 4000 && rate <= 192000;
					if( !format )
						break;
				}
				else if( memcmp( chunk, "data", 4 ) == 0 )
					data = chunkBytes > 0;
				at += 8 + chunkBytes + ( chunkBytes & 1 );
			}
		}
	}
	file->close();
	return format && data;
}

/// the library sound's AudioEvent: a sound effect for the interface, as GUIClick is, at full volume - the button
/// sounds' own volume goes on each one as it plays
Bool makeLibraryEvent( const LibrarySound &sound )
{
	if( TheAudio == NULL )
		return FALSE;
	AudioEventInfo *info = TheAudio->findAudioEventInfo( sound.event );
	if( info == NULL )
	{
		info = TheAudio->newAudioEventInfo( sound.event );
		if( info == NULL )
			return FALSE;
		const AudioEventInfo *base = TheAudio->findAudioEventInfo( AsciiString( "DefaultSoundEffect" ) );
		if( base != NULL )
			*info = *base;
	}
	AsciiString file( LIBRARY_SOUND_PREFIX );
	file.concat( sound.name );
	info->m_audioName = sound.event;
	info->m_soundType = AT_SoundEffect;
	info->m_sounds.clear();
	info->m_sounds.push_back( file );
	info->m_soundsMorning.clear();
	info->m_soundsNight.clear();
	info->m_soundsEvening.clear();
	info->m_attackSounds.clear();
	info->m_decaySounds.clear();
	info->m_volume = 1.0f;
	info->m_volumeShift = 0.0f;
	info->m_pitchShiftMin = info->m_pitchShiftMax = 1.0f;
	info->m_delayMin = info->m_delayMax = 0;
	// a quick run of presses is never dropped: the newest plays and, past three, the oldest still sounding stops
	info->m_limit = 3;
	info->m_loopCount = 1;
	info->m_priority = AP_HIGH;
	info->m_type = ST_UI | ST_EVERYONE;
	info->m_control = AC_INTERRUPT;
	return TRUE;
}

Bool libraryNameBefore( const LibrarySound &a, const LibrarySound &b )
{
	return a.name.compareNoCase( b.name ) < 0;
}

void readLibrary( void )
{
	theLibrary.clear();
	// nothing to read with, or to make the sounds in, yet: read it the next time it is wanted
	if( TheFileSystem == NULL || TheAudio == NULL )
		return;
	theLibraryRead = TRUE;

	FilenameList files;
	TheFileSystem->getFileListInDirectory( AsciiString( LIBRARY_FOLDER ), AsciiString( "*.wav" ), files, FALSE );
	for( FilenameListIter it = files.begin(); it != files.end(); ++it )
	{
		const AsciiString &path = *it;
		const char *slash = path.reverseFind( '\\' );
		AsciiString name( slash != NULL ? slash + 1 : path.str() );
		if( name.getLength() <= 4 || !name.endsWithNoCase( ".wav" ) )
			continue;
		for( Int i = 0; i < 4; i++ )
			name.removeLastChar();

		Int bytes = 0;
		if( !playableWave( path, &bytes ) )
		{
			DEBUG_LOG(( "BUTTON SOUNDS: %s is no wave the game can play (8 or 16-bit PCM or IMA ADPCM, mono or stereo); left out\n", path.str() ));
			continue;
		}

		LibrarySound sound;
		sound.name = name;
		sound.event = LIBRARY_EVENT_PREFIX;
		sound.event.concat( name );
		sound.own = FALSE;
		for( Int i = 0; i < (Int)( sizeof( OWN_SOUNDS ) / sizeof( OWN_SOUNDS[ 0 ] ) ); i++ )
			if( name.compareNoCase( OWN_SOUNDS[ i ].name ) == 0 && bytes == OWN_SOUNDS[ i ].bytes )
				sound.own = TRUE;
		if( makeLibraryEvent( sound ) )
			theLibrary.push_back( sound );
	}
	std::sort( theLibrary.begin(), theLibrary.end(), libraryNameBefore );
	DEBUG_LOG(( "BUTTON SOUNDS: %d sounds in %s\n", (Int)theLibrary.size(), LIBRARY_FOLDER ));
}

void ensureLibrary( void )
{
	if( !theLibraryRead )
		readLibrary();
}

Int libraryIndexOf( const AsciiString &name )
{
	for( Int i = 0; i < (Int)theLibrary.size(); i++ )
		if( theLibrary[ i ].name.compareNoCase( name ) == 0 )
			return i;
	return -1;
}

UnicodeString widen( const AsciiString &text )
{
	// the folder's names are in the system's code page: the bytes over 127 as Latin-1, which Western code pages are
	UnicodeString out;
	for( Int i = 0; i < text.getLength(); i++ )
		out.concat( (WideChar)(UnsignedByte)text.getCharAt( i ) );
	return out;
}

//-------------------------------------------------------------------------------------------------
// The settings
//-------------------------------------------------------------------------------------------------

/// each part's own sound, the one it starts with and goes back to when its picked file is gone
const char *const SLOT_DEFAULT[ GLASS_SLOTS ] =
{
	"Soft pop",							// GLASS_SLOT_MINIMAP
	"Soft pop",							// GLASS_SLOT_COMMAND_BAR
	"Soft pop",							// GLASS_SLOT_SELECTION_BAR
	"Soft pop",							// GLASS_SLOT_TALKING_HEAD
	"Deep bubble",					// GLASS_SLOT_BIG_BUTTONS
	"Soft pop",							// GLASS_SLOT_PROMOTION
	"Soft pop",							// GLASS_SLOT_REPLAY_BAR
	"Take Command (short)",	// GLASS_SLOT_TAKE_COMMAND
	"Soft pop",							// GLASS_SLOT_STANDINGS
	"Deep bubble",					// GLASS_SLOT_MENUS
	"Deep bubble",					// GLASS_SLOT_EDIT_MODE
};

/// HudLayout.ini's keys: ButtonSound<key>, ButtonSound<key>On
const char *const SLOT_KEY[ GLASS_SLOTS ] =
{
	"Minimap", "CommandBar", "SelectionBar", "TalkingHead", "BigButtons", "Promotion", "ReplayBar", "TakeCommand",
	"Standings", "Menus", "EditMode",
};

const WideChar *const SLOT_NAME[ GLASS_SLOTS ] =
{
	u"Minimap", u"Command Bar", u"Selection Bar", u"Talking Head", u"Big Buttons", u"General's Promotion", u"Replay Bar",
	u"Take Command", u"Standings", u"Menus", u"Edit Mode",
};

/// low at first: a player can always turn them up
const Int DEFAULT_VOLUME = 30;

struct SoundSettings
{
	AsciiString sound[ GLASS_SLOTS ];		///< the picked sound, by its file's name
	Bool on[ GLASS_SLOTS ];
	Int volume;													///< 0-100
};

SoundSettings theSettings;
SoundSettings theSettingsSaved;
Bool theSettingsMade = FALSE;

void defaultSettings( SoundSettings *settings )
{
	for( Int s = 0; s < GLASS_SLOTS; s++ )
	{
		settings->sound[ s ] = SLOT_DEFAULT[ s ];
		settings->on[ s ] = TRUE;
	}
	settings->volume = DEFAULT_VOLUME;
}

Bool sameSettings( const SoundSettings &a, const SoundSettings &b )
{
	if( a.volume != b.volume )
		return FALSE;
	for( Int s = 0; s < GLASS_SLOTS; s++ )
		if( a.on[ s ] != b.on[ s ] || a.sound[ s ].compare( b.sound[ s ] ) != 0 )
			return FALSE;
	return TRUE;
}

/// the defaults until the layout's file is read (it is by the time the bar wears glass)
void ensureSettings( void )
{
	if( theSettingsMade )
		return;
	theSettingsMade = TRUE;
	defaultSettings( &theSettings );
	theSettingsSaved = theSettings;
}

Int clampVolume( Int percent )
{
	return percent < 0 ? 0 : ( percent > 100 ? 100 : percent );
}

Bool validSlot( Int slot )
{
	return slot >= 0 && slot < GLASS_SLOTS;
}

/// a library sound at the button sounds' volume; with no library, the game's own click
void playLibrarySound( Int index )
{
	ensureSettings();
	if( TheAudio == NULL || theSettings.volume <= 0 )
		return;
	if( index < 0 || index >= (Int)theLibrary.size() )
	{
		AudioEventRTS click( AsciiString( "GUIClick" ) );
		TheAudio->addAudioEvent( &click );
		return;
	}
	AudioEventRTS sound( theLibrary[ index ].event );
	sound.setVolume( (Real)theSettings.volume / 100.0f );
	TheAudio->addAudioEvent( &sound );
}

//-------------------------------------------------------------------------------------------------
// The windows
//-------------------------------------------------------------------------------------------------

/// where a window lives, for its glass sound
enum WindowHome
{
	HOME_NONE = 0,	///< nothing of ours: the window keeps its own sound
	HOME_BAR,				///< a button of the bars': its slot (the piece it is on, the promotion's, the big buttons)
	HOME_OPTIONS,		///< the bar's Options: the menus' sound, once the menu it opens is up
	HOME_MENU,			///< an in-game menu's: the menus' sound, on a press and when the mouse comes onto it
};

/// read off the first name up the window's tree: a window GUIEdit made is "<file>.wnd:<name>", one the code made
/// inside it (a slider's thumb, a list's arrows) has none and goes by its parent's
WindowHome windowHome( GameWindow *window, Int *slot )
{
	*slot = GLASS_SLOT_MENUS;
	AsciiString name;
	for( GameWindow *w = window; w != NULL && name.isEmpty(); w = w->winGetParent() )
	{
		const WinInstanceData *data = w->winGetInstanceData();
		if( data != NULL )
			name = data->m_decoratedNameString;
	}
	if( name.isEmpty() )
		return HOME_NONE;

	// Options opens the in-game menu; the stars open the General's Promotion, ButtonLarge puts every bar down
	if( name.compareNoCase( "ControlBar.wnd:ButtonOptions" ) == 0 )
		return HOME_OPTIONS;
	if( name.compareNoCase( "ControlBar.wnd:ButtonGeneral" ) == 0 || name.compareNoCase( "ControlBar.wnd:ButtonLarge" ) == 0 )
	{
		*slot = GLASS_SLOT_BIG_BUTTONS;
		return HOME_BAR;
	}
	// the bar's other buttons: the piece they are on
	if( name.startsWithNoCase( "ControlBar.wnd:" ) )
	{
		const Int piece = HudGlass_pieceOfWindow( window );
		*slot = piece == HUD_ELEMENT_MINIMAP ? GLASS_SLOT_MINIMAP :
						( piece == HUD_ELEMENT_SELECTION_BAR ? GLASS_SLOT_SELECTION_BAR : GLASS_SLOT_COMMAND_BAR );
		return HOME_BAR;
	}
	// the general's powers beside the selection bar (GenPowersShortcutBarUS/China/GLA.wnd)
	if( name.startsWithNoCase( "GenPowersShortcut" ) )
	{
		*slot = GLASS_SLOT_SELECTION_BAR;
		return HOME_BAR;
	}
	// the General's Promotion: its powers and Done
	if( name.startsWithNoCase( "GeneralsExpPoints.wnd:" ) )
	{
		*slot = GLASS_SLOT_PROMOTION;
		return HOME_BAR;
	}
	// the bar's tooltip has nothing to press
	if( name.startsWithNoCase( "ControlBarPopupDescription.wnd:" ) )
		return HOME_NONE;
	// everything else up in a match is an in-game menu or dialog: the Escape menu and what it opens
	return HOME_MENU;
}

}	// namespace

//-------------------------------------------------------------------------------------------------
Bool GlassSound_isOn( void )
{
	// a match only: the main menus, and the shell map running behind them, keep their own clicks
	if( TheGameLogic == NULL || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return FALSE;
	return HudGlass_isOn();
}

//-------------------------------------------------------------------------------------------------
void GlassSound_play( Int kind )
{
	// the three kinds before Button Sounds: the command bar's, the menus', Take Command's
	switch( kind )
	{
		case GLASS_SOUND_SMALL:					GlassSound_playSlot( GLASS_SLOT_COMMAND_BAR );	break;
		case GLASS_SOUND_BIG:						GlassSound_playSlot( GLASS_SLOT_MENUS );				break;
		case GLASS_SOUND_TAKE_COMMAND:	GlassSound_playSlot( GLASS_SLOT_TAKE_COMMAND );	break;
		default:																																				break;
	}
}

//-------------------------------------------------------------------------------------------------
void GlassSound_playSlot( Int slot )
{
	if( !validSlot( slot ) || TheAudio == NULL || !GlassSound_isOn() )
		return;
	ensureSettings();
	if( !theSettings.on[ slot ] )
		return;
	playLibrarySound( GlassSound_slotSound( slot ) );
}

//-------------------------------------------------------------------------------------------------
const WideChar *GlassSound_slotName( Int slot )
{
	return validSlot( slot ) ? SLOT_NAME[ slot ] : u"";
}

//-------------------------------------------------------------------------------------------------
void GlassSound_libraryRefresh( void )
{
	readLibrary();
}

Int GlassSound_libraryCount( void )
{
	ensureLibrary();
	return (Int)theLibrary.size();
}

UnicodeString GlassSound_libraryName( Int index )
{
	ensureLibrary();
	if( index < 0 || index >= (Int)theLibrary.size() )
		return UnicodeString::TheEmptyString;
	return widen( theLibrary[ index ].name );
}

Bool GlassSound_libraryIsOwn( Int index )
{
	ensureLibrary();
	return index >= 0 && index < (Int)theLibrary.size() && theLibrary[ index ].own;
}

UnicodeString GlassSound_libraryFolder( void )
{
	char here[ _MAX_PATH + 1 ];
	here[ 0 ] = 0;
	if( getcwd( here, _MAX_PATH ) == NULL )
		here[ 0 ] = 0;
	AsciiString path( here );
#ifdef _WIN32
	if( path.isNotEmpty() && !path.endsWith( "\\" ) )
		path.concat( "\\" );
	path.concat( "Data\\Audio\\Sounds\\Button Sounds" );
#else
	if( path.isNotEmpty() && !path.endsWith( "/" ) )
		path.concat( "/" );
	path.concat( "Data/Audio/Sounds/Button Sounds" );
#endif
	return widen( path );
}

void GlassSound_preview( Int index )
{
	ensureLibrary();
	if( index >= 0 && index < (Int)theLibrary.size() )
		playLibrarySound( index );
}

//-------------------------------------------------------------------------------------------------
Bool GlassSound_slotOn( Int slot )
{
	ensureSettings();
	return validSlot( slot ) && theSettings.on[ slot ];
}

void GlassSound_setSlotOn( Int slot, Bool on )
{
	ensureSettings();
	if( validSlot( slot ) )
		theSettings.on[ slot ] = on;
}

Int GlassSound_slotSound( Int slot )
{
	ensureSettings();
	ensureLibrary();
	if( !validSlot( slot ) || theLibrary.empty() )
		return -1;
	Int index = libraryIndexOf( theSettings.sound[ slot ] );
	if( index < 0 )
		index = libraryIndexOf( AsciiString( SLOT_DEFAULT[ slot ] ) );
	return index >= 0 ? index : 0;
}

void GlassSound_setSlotSound( Int slot, Int index )
{
	ensureSettings();
	ensureLibrary();
	if( validSlot( slot ) && index >= 0 && index < (Int)theLibrary.size() )
		theSettings.sound[ slot ] = theLibrary[ index ].name;
}

Int GlassSound_volume( void )
{
	ensureSettings();
	return theSettings.volume;
}

void GlassSound_setVolume( Int percent )
{
	ensureSettings();
	theSettings.volume = clampVolume( percent );
}

void GlassSound_resetSettings( void )
{
	ensureSettings();
	defaultSettings( &theSettings );
}

//-------------------------------------------------------------------------------------------------
void GlassSound_loadSettings( UserPreferences &prefs )
{
	theSettingsMade = TRUE;
	defaultSettings( &theSettings );
	for( Int s = 0; s < GLASS_SLOTS; s++ )
	{
		AsciiString key;
		key.format( "ButtonSound%s", SLOT_KEY[ s ] );
		const AsciiString sound = prefs.getAsciiString( key, AsciiString( SLOT_DEFAULT[ s ] ) );
		if( sound.isNotEmpty() )
			theSettings.sound[ s ] = sound;
		key.format( "ButtonSound%sOn", SLOT_KEY[ s ] );
		theSettings.on[ s ] = prefs.getBool( key, TRUE );
	}
	theSettings.volume = clampVolume( prefs.getInt( AsciiString( "ButtonSoundVolume" ), DEFAULT_VOLUME ) );
	theSettingsSaved = theSettings;
}

void GlassSound_saveSettings( UserPreferences &prefs )
{
	ensureSettings();
	for( Int s = 0; s < GLASS_SLOTS; s++ )
	{
		AsciiString key;
		key.format( "ButtonSound%s", SLOT_KEY[ s ] );
		prefs.setAsciiString( key, theSettings.sound[ s ] );
		key.format( "ButtonSound%sOn", SLOT_KEY[ s ] );
		prefs.setBool( key, theSettings.on[ s ] );
	}
	prefs.setInt( AsciiString( "ButtonSoundVolume" ), theSettings.volume );
	theSettingsSaved = theSettings;
}

void GlassSound_revertSettings( void )
{
	ensureSettings();
	theSettings = theSettingsSaved;
}

Bool GlassSound_settingsDirty( void )
{
	ensureSettings();
	return !sameSettings( theSettings, theSettingsSaved );
}

//-------------------------------------------------------------------------------------------------
Bool GlassSound_window( GameWindow *window, Int why )
{
	if( window == NULL || !GlassSound_isOn() )
		return FALSE;
	Int slot = GLASS_SLOT_MENUS;
	const WindowHome home = windowHome( window, &slot );
	if( home == HOME_NONE )
		return FALSE;
	switch( why )
	{
		case GLASS_SOUND_FOR_HOVER:
			// nothing on mouse over on the bars: only an in-game menu's buttons answer the mouse coming onto them
			if( home != HOME_MENU )
				return FALSE;
			GlassSound_playSlot( GLASS_SLOT_MENUS );
			return TRUE;
		case GLASS_SOUND_FOR_ACTION:
			// the in-game menu Options opened is up, and the game paused under it: the pause stops every sound then
			// sounding and drops every one still on its way, so this one waited for it
			if( home != HOME_OPTIONS )
				return FALSE;
			GlassSound_playSlot( GLASS_SLOT_MENUS );
			return TRUE;
		default:
			// Options' own click is the menus' sound, which waits for the menu (above): nothing now, and no GUIClick
			if( home != HOME_OPTIONS )
				GlassSound_playSlot( home == HOME_MENU ? (Int)GLASS_SLOT_MENUS : slot );
			return TRUE;
	}
}
