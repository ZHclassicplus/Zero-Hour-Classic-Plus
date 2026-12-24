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

// FILE: GeneralsExpPoints.cpp /////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//                                                                          
//                       Electronic Arts Pacific.                          
//                                                                          
//                       Confidential Information                           
//                Copyright (C) 2002 - All Rights Reserved                  
//                                                                          
//-----------------------------------------------------------------------------
//
//	created:	Oct 2002
//
//	Filename: 	GeneralsExpPoints.cpp
//
//	author:		Chris Huybregts
//	
//	purpose:	File used to populate/update/show/hide the generals exp screen
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------------
// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

//-----------------------------------------------------------------------------
// USER INCLUDES //////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
#include "GameClient/ControlBar.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GameWindow.h"
#include "GameClient/Gadget.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/ControlBar.h"
#include "GameClient/InGameUI.h"
#include "GameClient/GlassPromotion.h"
#include "GameClient/GlassSound.h"
#include "GameClient/GlassSoundHooks.h"
#include "GameClient/GadgetPushButton.h"
#include "Common/AudioEventRTS.h"
#include "Common/GameAudio.h"
#include "Common/MessageStream.h"
#include "Common/MiscAudio.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Recorder.h"
#include "Common/Science.h"
#include "Common/UserPreferences.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"

#include <stdlib.h>
#include <string.h>
#include <vector>
//-----------------------------------------------------------------------------
// DEFINES ////////////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
// (2026-12-11; G19) The powers path.  The powers are picked in advance, and as promotions come they are bought in the
// order picked, without a stop in the middle of the match.  While picking, a click on an icon puts it on the path instead
// of buying it; the path is kept until it is turned off.  The window's Path button turns picking on (it reads Save while
// it is), and a click on a power - bought, to be had now or not yet - puts it at the path's end, the earlier levels it
// needs before it (Paradrop 3 brings 1 and 2), or takes it off again with everything on the path that needs it; Clear
// empties the path, which is what turns it off.  Each general (player template) has his own, kept in PowersPath.ini in the
// user's folder (<template> = <science> <science> ...), so it is there from the next match's first minute on.
// With picking off and the local player's own general live - not watching, not a replay, the game not paused or ending -
// a point to spend buys the first power on the path he has not got (one the scripts hide or disable, or his side can
// never have, is passed over): the same MSG_PURCHASE_SCIENCE a click on its tile sends, so the logic, the network and the
// replay see a player's purchase and nothing else.  Strictly in order: a power still waiting for its rank keeps the point
// until the rank comes.  Asked once, and not again until the logic has had time to answer (PATH_WAIT).
//-------------------------------------------------------------------------------------------------
namespace
{

const char *const POWERS_PATH_FILE = "PowersPath.ini";
enum
{
	PATH_LIMIT = 32,													///< the window holds 23
	GENERAL_LIMIT = 64,												///< a general's purchasable sciences, every level counted
	NAME_LIMIT = 128,
	PATH_WAIT = 3 * LOGICFRAMES_PER_SECOND,		///< a purchase asked for and not seen yet: the logic still has it on the way
};

char thePathGeneral[ NAME_LIMIT ] = { 0 };	///< whose path thePath is: his player template's name ("" none read yet)
ScienceType thePath[ PATH_LIMIT ];
Int thePathCount = 0;
Bool thePathEditing = FALSE;
ScienceType thePathSent = SCIENCE_INVALID;		///< the last power asked for, and the logic frame it was asked on
UnsignedInt thePathSentFrame = 0;

/// the local player, his own general, live, with a promotion window; NULL watching (an observer, a replay) or none
Player *pathPlayer( void )
{
	if( ThePlayerList == NULL || TheControlBar == NULL || TheRecorder == NULL || TheScienceStore == NULL )
		return NULL;
	if( TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK )
		return NULL;
	Player *local = ThePlayerList->getLocalPlayer();
	if( local == NULL || !local->isPlayableSide() )
		return NULL;
	const PlayerTemplate *general = local->getPlayerTemplate();
	if( general == NULL || general->getPurchaseScienceCommandSetRank1().isEmpty()
			|| general->getPurchaseScienceCommandSetRank3().isEmpty() || general->getPurchaseScienceCommandSetRank8().isEmpty() )
		return NULL;
	return local;
}

Int pathPlace( ScienceType science )
{
	for( Int i = 0; i < thePathCount; i++ )
		if( thePath[ i ] == science )
			return i + 1;
	return 0;
}

Bool holds( const ScienceType *list, Int count, ScienceType science )
{
	for( Int i = 0; i < count; i++ )
		if( list[ i ] == science )
			return TRUE;
	return FALSE;
}

/// every science the general's promotion window sells, every level (his three command sets)
Int generalSciences( const Player *player, ScienceType *out, Int limit )
{
	const PlayerTemplate *general = player->getPlayerTemplate();
	const AsciiString sets[ 3 ] = { general->getPurchaseScienceCommandSetRank1(), general->getPurchaseScienceCommandSetRank3(),
																	general->getPurchaseScienceCommandSetRank8() };
	Int count = 0;
	for( Int s = 0; s < 3; s++ )
	{
		const CommandSet *set = TheControlBar->findCommandSet( sets[ s ] );
		if( set == NULL )
			continue;
		for( Int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
		{
			const CommandButton *button = set->getCommandButton( i );
			if( button == NULL || BitTest( button->getOptions(), SCRIPT_ONLY ) )
				continue;
			const ScienceVec &sciences = button->getScienceVec();
			for( size_t k = 0; k < sciences.size(); k++ )
				if( count < limit && !holds( out, count, sciences[ k ] ) )
					out[ count++ ] = sciences[ k ];
		}
	}
	return count;
}

/// the general's path read from the file, the first time he is asked about (a new match's general, another side)
void pathLoad( const Player *player )
{
	const AsciiString name = player->getPlayerTemplate()->getName();
	if( name.isEmpty() || strcmp( name.str(), thePathGeneral ) == 0 )
		return;
	strncpy( thePathGeneral, name.str(), NAME_LIMIT - 1 );
	thePathGeneral[ NAME_LIMIT - 1 ] = 0;
	thePathCount = 0;
	thePathSent = SCIENCE_INVALID;
	UserPreferences prefs;
	prefs.load( POWERS_PATH_FILE );
	AsciiString list = prefs.getAsciiString( name, AsciiString::TheEmptyString );
	AsciiString token;
	while( thePathCount < PATH_LIMIT && list.nextToken( &token, " ,\t" ) )
	{
		const ScienceType science = TheScienceStore->getScienceFromInternalName( token );
		if( science != SCIENCE_INVALID && pathPlace( science ) == 0 )
			thePath[ thePathCount++ ] = science;
	}
}

void pathSave( void )
{
	if( thePathGeneral[ 0 ] == 0 || TheScienceStore == NULL )
		return;
	UserPreferences prefs;
	prefs.load( POWERS_PATH_FILE );
	const AsciiString key( thePathGeneral );
	if( thePathCount == 0 )
		prefs.erase( key );
	else
	{
		AsciiString list;
		for( Int i = 0; i < thePathCount; i++ )
		{
			if( i > 0 )
				list.concat( " " );
			list.concat( TheScienceStore->getInternalNameForScience( thePath[ i ] ) );
		}
		prefs[ key ] = list;
	}
	prefs.write();
}

/// on the path's end, after the earlier levels it needs that the window sells too (not its rank: that comes by itself)
void pathAdd( ScienceType science, const ScienceType *general, Int generals, Int depth )
{
	if( depth > 16 || pathPlace( science ) > 0 || thePathCount >= PATH_LIMIT )
		return;
	const ScienceVec &needs = TheScienceStore->getPrereqSciences( science );
	for( size_t i = 0; i < needs.size(); i++ )
		if( holds( general, generals, needs[ i ] ) )
			pathAdd( needs[ i ], general, generals, depth + 1 );
	if( pathPlace( science ) == 0 && thePathCount < PATH_LIMIT )
		thePath[ thePathCount++ ] = science;
}

void pathRemoveAt( Int index )
{
	for( Int i = index; i + 1 < thePathCount; i++ )
		thePath[ i ] = thePath[ i + 1 ];
	if( index >= 0 && index < thePathCount )
		thePathCount--;
}

/// off the path, and everything on it that needs it (Paradrop 1 takes 2 and 3 with it)
void pathRemove( ScienceType science, const ScienceType *general, Int generals )
{
	pathRemoveAt( pathPlace( science ) - 1 );
	for( Bool again = TRUE; again; )
	{
		again = FALSE;
		for( Int i = 0; i < thePathCount && !again; i++ )
		{
			const ScienceVec &needs = TheScienceStore->getPrereqSciences( thePath[ i ] );
			for( size_t k = 0; k < needs.size(); k++ )
			{
				if( holds( general, generals, needs[ k ] ) && pathPlace( needs[ k ] ) == 0 )
				{
					pathRemoveAt( i );
					again = TRUE;
					break;
				}
			}
		}
	}
}

/// the first power on the path the general has not got and may still get; SCIENCE_INVALID none
ScienceType pathNext( const Player *player )
{
	for( Int i = 0; i < thePathCount; i++ )
	{
		const ScienceType science = thePath[ i ];
		if( player->hasScience( science ) || player->isScienceDisabled( science ) || player->isScienceHidden( science )
				|| TheScienceStore->getSciencePurchaseCost( science ) <= 0
				|| !TheScienceStore->playerHasRootPrereqsForScience( player, science ) )
			continue;
		return science;
	}
	return SCIENCE_INVALID;
}

/// a press on a power's tile, as its own click sounds
void pathPressSound( GameWindow *tile )
{
	if( TheAudio && !GlassSound_window( tile, GLASS_SOUND_FOR_PRESS ) )
	{
		AudioEventRTS buttonClick( "GUIGenShortcutClick" );
		TheAudio->addAudioEvent( &buttonClick );
	}
}

/// a picked tile's power, or SCIENCE_INVALID for anything else
ScienceType tileScience( GameWindow *tile )
{
	const CommandButton *command = tile ? (const CommandButton *)GadgetButtonGetData( tile ) : NULL;
	if( command == NULL || command->getCommandType() != GUI_COMMAND_PURCHASE_SCIENCE || command->getScienceVec().empty() )
		return SCIENCE_INVALID;
	return command->getScienceVec()[ 0 ];
}

}	// namespace

//-------------------------------------------------------------------------------------------------
Bool PowersPath_allowed( void )
{
	Player *player = pathPlayer();
	return player != NULL && TheControlBar->getWatchedPlayer() == player;
}

Bool PowersPath_editing( void )
{
	return thePathEditing;
}

void PowersPath_setEditing( Bool on )
{
	thePathEditing = on && PowersPath_allowed();
}

Int PowersPath_place( ScienceType science )
{
	Player *player = pathPlayer();
	if( player == NULL || science == SCIENCE_INVALID )
		return 0;
	pathLoad( player );
	return pathPlace( science );
}

Bool PowersPath_isNext( ScienceType science )
{
	Player *player = pathPlayer();
	if( player == NULL || science == SCIENCE_INVALID )
		return FALSE;
	pathLoad( player );
	return pathNext( player ) == science;
}

void PowersPath_toggle( ScienceType science )
{
	Player *player = pathPlayer();
	if( player == NULL || science == SCIENCE_INVALID )
		return;
	pathLoad( player );
	ScienceType general[ GENERAL_LIMIT ];
	const Int generals = generalSciences( player, general, GENERAL_LIMIT );
	if( !holds( general, generals, science ) )
		return;
	if( pathPlace( science ) > 0 )
		pathRemove( science, general, generals );
	else
		pathAdd( science, general, generals, 0 );
	thePathSent = SCIENCE_INVALID;
	pathSave();
	if( TheControlBar )
		TheControlBar->markUIDirty();
}

void PowersPath_clear( void )
{
	Player *player = pathPlayer();
	if( player == NULL )
		return;
	pathLoad( player );
	thePathCount = 0;
	thePathSent = SCIENCE_INVALID;
	pathSave();
	if( TheControlBar )
		TheControlBar->markUIDirty();
}

//-------------------------------------------------------------------------------------------------
// (G70) 2026-12-16: the Profile button beside Clear.
// The powers path kept under a name for this general
// (his player template) in PowersPathProfiles.ini in
// the user's folder - "<template>:<name> = <science> <science> ..." in the path's order, the name in UTF-8 - and put back with
// a click (GlassPromotion.cpp's profile menu): the path then is the profile's, saved as the path always is (PowersPath.ini).
// A name keeps to printable characters without '=' (the file's own), at most PATH_PROFILE_NAME_CHARS; PATH_PROFILE_LIMIT
// profiles a general, in the order of their names.
//-------------------------------------------------------------------------------------------------
namespace
{

const char *const PATH_PROFILES_FILE = "PowersPathProfiles.ini";

struct PathProfile
{
	UnicodeString name;
	AsciiString key;
	AsciiString list;		///< its sciences, as the file has them
};
std::vector<PathProfile> theProfiles;
char theProfilesGeneral[ NAME_LIMIT ] = { 0 };		///< whose theProfiles are ("" not read)

/// a name as UTF-8, and back
AsciiString utf8Of( const UnicodeString &text )
{
	AsciiString out;
	for( Int i = 0; i < text.getLength(); i++ )
	{
		const UnsignedInt c = (UnsignedInt)text.getCharAt( i ) & 0xFFFF;
		if( c < 0x80 )
			out.concat( (char)c );
		else if( c < 0x800 )
		{
			out.concat( (char)( 0xC0 | ( c >> 6 ) ) );
			out.concat( (char)( 0x80 | ( c & 0x3F ) ) );
		}
		else
		{
			out.concat( (char)( 0xE0 | ( c >> 12 ) ) );
			out.concat( (char)( 0x80 | ( ( c >> 6 ) & 0x3F ) ) );
			out.concat( (char)( 0x80 | ( c & 0x3F ) ) );
		}
	}
	return out;
}

UnicodeString textOfUtf8( const char *s )
{
	UnicodeString out;
	const unsigned char *p = (const unsigned char *)s;
	while( p && *p )
	{
		UnsignedInt c = *p++;
		if( c >= 0xE0 && p[ 0 ] && p[ 1 ] )
		{
			c = ( ( c & 0x0F ) << 12 ) | ( ( p[ 0 ] & 0x3F ) << 6 ) | ( p[ 1 ] & 0x3F );
			p += 2;
		}
		else if( c >= 0xC0 && p[ 0 ] )
		{
			c = ( ( c & 0x1F ) << 6 ) | ( p[ 0 ] & 0x3F );
			p += 1;
		}
		out.concat( (WideChar)c );
	}
	return out;
}

/// a name as it is kept: printable, no '=', no spaces at its ends or two together, at most PATH_PROFILE_NAME_CHARS
UnicodeString profileNameClean( const UnicodeString &typed )
{
	UnicodeString out;
	Bool space = FALSE;
	for( Int i = 0; i < typed.getLength() && out.getLength() < PATH_PROFILE_NAME_CHARS; i++ )
	{
		const WideChar c = typed.getCharAt( i );
		if( c == u'=' || c < 0x20 || c == 0x7F )
			continue;
		if( c == u' ' || c == u'\t' )
		{
			space = out.getLength() > 0;
			continue;
		}
		if( space && out.getLength() < PATH_PROFILE_NAME_CHARS - 1 )
			out.concat( u' ' );
		space = FALSE;
		out.concat( c );
	}
	return out;
}

/// the general's profiles, read again when he is not the one read last or 'again'
void profilesRead( const Player *player, Bool again )
{
	const AsciiString general = player->getPlayerTemplate()->getName();
	if( !again && strcmp( general.str(), theProfilesGeneral ) == 0 )
		return;
	strncpy( theProfilesGeneral, general.str(), NAME_LIMIT - 1 );
	theProfilesGeneral[ NAME_LIMIT - 1 ] = 0;
	theProfiles.clear();
	UserPreferences prefs;
	prefs.load( PATH_PROFILES_FILE );
	AsciiString prefix( general );
	prefix.concat( ":" );
	for( UserPreferences::const_iterator it = prefs.begin(); it != prefs.end(); ++it )
	{
		if( strncmp( it->first.str(), prefix.str(), prefix.getLength() ) != 0 || it->second.isEmpty() )
			continue;
		PathProfile profile;
		profile.key = it->first;
		profile.list = it->second;
		profile.name = textOfUtf8( it->first.str() + prefix.getLength() );
		if( !profile.name.isEmpty() && (Int)theProfiles.size() < PATH_PROFILE_LIMIT )
			theProfiles.push_back( profile );
	}
}

/// the path as the file writes it
AsciiString pathListText( void )
{
	AsciiString list;
	for( Int i = 0; i < thePathCount; i++ )
	{
		if( i > 0 )
			list.concat( " " );
		list.concat( TheScienceStore->getInternalNameForScience( thePath[ i ] ) );
	}
	return list;
}

Player *profilesPlayer( void )
{
	Player *player = pathPlayer();
	if( player == NULL )
		return NULL;
	pathLoad( player );
	profilesRead( player, FALSE );
	return player;
}

}	// namespace

Int PowersPathProfiles_count( void )
{
	return profilesPlayer() != NULL ? (Int)theProfiles.size() : 0;
}

UnicodeString PowersPathProfiles_name( Int i )
{
	if( profilesPlayer() == NULL || i < 0 || i >= (Int)theProfiles.size() )
		return UnicodeString::TheEmptyString;
	return theProfiles[ i ].name;
}

Bool PowersPathProfiles_isCurrent( Int i )
{
	if( profilesPlayer() == NULL || i < 0 || i >= (Int)theProfiles.size() || thePathCount == 0 )
		return FALSE;
	return theProfiles[ i ].list.compare( pathListText() ) == 0;
}

UnicodeString PowersPathProfiles_general( void )
{
	Player *player = pathPlayer();
	return player != NULL ? player->getPlayerTemplate()->getDisplayName() : UnicodeString::TheEmptyString;
}

Int PowersPathProfiles_save( const UnicodeString &typed )
{
	Player *player = profilesPlayer();
	if( player == NULL )
		return PATH_PROFILE_NOT_NOW;
	const UnicodeString name = profileNameClean( typed );
	if( name.isEmpty() )
		return PATH_PROFILE_NO_NAME;
	if( thePathCount == 0 )
		return PATH_PROFILE_NO_PATH;
	AsciiString key( theProfilesGeneral );
	key.concat( ":" );
	key.concat( utf8Of( name ) );
	Bool there = FALSE;
	for( size_t i = 0; i < theProfiles.size(); i++ )
		if( theProfiles[ i ].key.compare( key ) == 0 )
			there = TRUE;
	if( !there && (Int)theProfiles.size() >= PATH_PROFILE_LIMIT )
		return PATH_PROFILE_FULL;
	UserPreferences prefs;
	prefs.load( PATH_PROFILES_FILE );
	prefs[ key ] = pathListText();
	prefs.write();
	profilesRead( player, TRUE );
	DEBUG_LOG(( "POWERS PATH: profile %s %s (%d powers)\n", key.str(), there ? "saved over" : "saved", thePathCount ));
	return there ? PATH_PROFILE_SAVED_OVER : PATH_PROFILE_SAVED;
}

void PowersPathProfiles_load( Int i )
{
	Player *player = profilesPlayer();
	if( player == NULL || i < 0 || i >= (Int)theProfiles.size() )
		return;
	ScienceType general[ GENERAL_LIMIT ];
	const Int generals = generalSciences( player, general, GENERAL_LIMIT );
	thePathCount = 0;
	AsciiString list = theProfiles[ i ].list, token;
	while( thePathCount < PATH_LIMIT && list.nextToken( &token, " ,\t" ) )
	{
		const ScienceType science = TheScienceStore->getScienceFromInternalName( token );
		if( science != SCIENCE_INVALID && holds( general, generals, science ) && pathPlace( science ) == 0 )
			thePath[ thePathCount++ ] = science;
	}
	thePathSent = SCIENCE_INVALID;
	pathSave();
	if( TheControlBar )
		TheControlBar->markUIDirty();
	DEBUG_LOG(( "POWERS PATH: profile %s put back (%d powers)\n", theProfiles[ i ].key.str(), thePathCount ));
}

void PowersPathProfiles_remove( Int i )
{
	Player *player = profilesPlayer();
	if( player == NULL || i < 0 || i >= (Int)theProfiles.size() )
		return;
	UserPreferences prefs;
	prefs.load( PATH_PROFILES_FILE );
	prefs.erase( theProfiles[ i ].key );
	prefs.write();
	DEBUG_LOG(( "POWERS PATH: profile %s deleted\n", theProfiles[ i ].key.str() ));
	profilesRead( player, TRUE );
}

void PowersPath_update( void )
{
	if( thePathEditing && ( TheControlBar == NULL || !TheControlBar->isPurchaseScienceVisible() || !PowersPath_allowed() ) )
		thePathEditing = FALSE;		// the window shut, or it shows somebody else now
	GlassPromotion_pathButtons();

	// an unattended replay test (ZH_REPLAY_AUTOTEST, InGameUI.cpp) buys nothing of its own, whatever it takes command of
	static const char *const s_test = getenv( "ZH_REPLAY_AUTOTEST" );
	static const Bool s_testRun = s_test != NULL && s_test[ 0 ] != 0 && strcmp( s_test, "0" ) != 0;
	Player *player = pathPlayer();
	if( player == NULL || thePathEditing || s_testRun || TheGameLogic == NULL || TheScriptEngine == NULL || TheMessageStream == NULL )
		return;
	if( !TheGameLogic->isInGame() || TheGameLogic->isGamePaused() || TheScriptEngine->isGameEnding()
			|| player->getSciencePurchasePoints() <= 0 || !player->isPlayerActive() )
		return;
	pathLoad( player );
	const ScienceType next = pathNext( player );
	if( next == SCIENCE_INVALID || !player->isCapableOfPurchasingScience( next ) )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	if( next == thePathSent && now >= thePathSentFrame && now - thePathSentFrame < (UnsignedInt)PATH_WAIT )
		return;
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_PURCHASE_SCIENCE );
	msg->appendIntegerArgument( next );
	thePathSent = next;
	thePathSentFrame = now;
	TheControlBar->markUIDirty();
	UnicodeString name, description;
	if( TheInGameUI && TheScienceStore->getNameAndDescription( next, name, description ) && !name.isEmpty() )
		TheInGameUI->message( UnicodeString( u"Powers path: %ls" ), name.str() );
}

//-------------------------------------------------------------------------------------------------
// (G69) 2026-12-16: a promotion's glow and sound,
// each of them the player's choice.  A promotion
// of the local player's own general, live
// (pathPlayer: not a replay, not watching), seen by his rank going up between two looks a moment apart in the same match:
// the sound a unit makes when it is promoted (MiscAudio UnitPromoted, not placed in the world), and the glow the window
// draws on the new stars while it lasts (GlassPromotion.cpp), each as its Edit Mode window has it.  Only the client's: the
// logic is read, never told.  Edit Mode shows either once as it is turned on, and the points' pulse a moment.
//-------------------------------------------------------------------------------------------------
namespace
{

enum { RANK_UP_GLOW_MS = 2600, PULSE_PREVIEW_MS = 3200 };

const Player *thePromoPlayer = NULL;		///< whose rank thePromoRank is, as last looked at
Int thePromoRank = -1;
UnsignedInt thePromoFrame = 0;					///< the logic frame it was looked at on
UnsignedInt theRankUpAt = 0;						///< ::GetTickCount() when the last promotion's glow began (never 0 then); 0 none
Int theRankUpFrom = -1, theRankUpTo = -1;
UnsignedInt thePulsePreviewAt = 0;

void promotionSound( void )
{
	if( TheAudio == NULL || TheAudio->getMiscAudio() == NULL )
		return;
	AudioEventRTS sound = TheAudio->getMiscAudio()->m_unitPromoted;
	TheAudio->addAudioEvent( &sound );
}

}	// namespace

void Promotions_update( void )
{
	Player *player = pathPlayer();
	if( player == NULL || TheGameLogic == NULL || !TheGameLogic->isInGame() )
	{
		thePromoPlayer = NULL;
		thePromoRank = -1;
		return;
	}
	const Int rank = player->getRankLevel();
	const UnsignedInt frame = TheGameLogic->getFrame();
	// the same general a moment ago: not a new match (its frames start again), a game loaded or the first moments, when a
	// map's scripts hand out the ranks it starts with
	const Bool same = player == thePromoPlayer && thePromoRank >= 0 && frame >= thePromoFrame
		&& frame - thePromoFrame <= (UnsignedInt)( 2 * LOGICFRAMES_PER_SECOND ) && frame > (UnsignedInt)( 3 * LOGICFRAMES_PER_SECOND );
	if( same && rank > thePromoRank )
	{
		if( Promotions_rankUpGlow() )
		{
			theRankUpAt = ::GetTickCount() | 1;
			theRankUpFrom = thePromoRank;
			theRankUpTo = rank;
		}
		if( Promotions_rankUpSound() )
			promotionSound();
		DEBUG_LOG(( "PROMOTIONS: rank %d to %d (glow %d, sound %d)\n", thePromoRank, rank, Promotions_rankUpGlow(), Promotions_rankUpSound() ));
	}
	thePromoPlayer = player;
	thePromoRank = rank;
	thePromoFrame = frame;
}

Bool Promotions_rankUpShown( UnsignedInt *startedMs, Int *fromRank, Int *toRank )
{
	if( theRankUpAt == 0 )
		return FALSE;
	if( ::GetTickCount() - theRankUpAt >= (UnsignedInt)RANK_UP_GLOW_MS )
	{
		theRankUpAt = 0;
		return FALSE;
	}
	if( startedMs )
		*startedMs = theRankUpAt;
	if( fromRank )
		*fromRank = theRankUpFrom;
	if( toRank )
		*toRank = theRankUpTo;
	return TRUE;
}

Bool Promotions_pulsePreview( void )
{
	if( thePulsePreviewAt == 0 )
		return FALSE;
	if( ::GetTickCount() - thePulsePreviewAt >= (UnsignedInt)PULSE_PREVIEW_MS )
	{
		thePulsePreviewAt = 0;
		return FALSE;
	}
	return TRUE;
}

void Promotions_previewRankUp( Bool glow, Bool sound )
{
	if( glow )
	{
		theRankUpAt = ::GetTickCount() | 1;
		theRankUpFrom = theRankUpTo = -1;
	}
	if( sound )
		promotionSound();
}

void Promotions_previewPulse( void )
{
	thePulsePreviewAt = ::GetTickCount() | 1;
}

//-------------------------------------------------------------------------------------------------
WindowMsgHandledType GeneralsExpPointsInput( GameWindow *window, UnsignedInt msg,
																			WindowMsgData mData1, WindowMsgData mData2 )
{

	switch( msg ) 
	{

		// --------------------------------------------------------------------------------------------
		case GWM_MOUSE_ENTERING:
			//Get rid of any building placement mode!
			if( TheInGameUI )
			{
				TheInGameUI->placeBuildAvailable( NULL, NULL );
			}
			// (2026-12-04) Frosted Glass: a layout nobody told the glass about is taken on here at the latest
			if( window && window->winGetParent() == NULL )
				GlassPromotion_isOpen();
			break;

		// (2026-12-11; G19) picking a powers path: a power the window has disabled - bought, or not yet to be had -
		// lets its click through to here, so it is found by where the click is
		case GWM_LEFT_UP:
		{
			// (G70) a click on the window shuts the profiles' menu (its own clicks are its own)
			GlassPromotion_closeProfileMenu();
			if( !PowersPath_editing() )
				break;
			GameWindow *tile = GlassPromotion_tileAt( LOLONGTOSHORT( mData1 ), HILONGTOSHORT( mData1 ) );
			const ScienceType science = tileScience( tile );
			if( science == SCIENCE_INVALID )
				break;
			PowersPath_toggle( science );
			pathPressSound( tile );
			return MSG_HANDLED;
		}
	
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
//			UnsignedByte state = mData2;

			switch( key )
			{

				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{
					// (2026-12-04) Frosted Glass: Escape shutting the promotion is a big thing, the deep
					// bubble.  A key this window takes never reaches CommandXlat's Escape, which sounds the same
					GlassSound_playSlot( GLASS_SLOT_MENUS );
					TheControlBar->hidePurchaseScience();
					return MSG_HANDLED;
					//return MSG_IGNORED;
				}  // end escape

			}  // end switch( key )

			return MSG_HANDLED;

		}  // end char

	}

	return MSG_HANDLED;

}  // end DiplomacyInput



//-----------------------------------------------------------------------------
// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
WindowMsgHandledType GeneralsExpPointsSystem( GameWindow *window, UnsignedInt msg, 
																			 WindowMsgData mData1, WindowMsgData mData2 )
{

	switch( msg ) 
	{
		//---------------------------------------------------------------------------------------------
		case GGM_FOCUS_CHANGE:
		{
			//			Bool focus = (Bool) mData1;
			//if (focus)
				//TheWindowManager->winSetGrabWindow( chatTextEntry );
			break;
		} // end focus change

		//---------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
		{	
			// if we're given the opportunity to take the keyboard focus we must say we don't want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = FALSE;

			return MSG_HANDLED;
		}//case GWM_INPUT_FOCUS:

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			NameKeyType controlID = (NameKeyType)control->winGetWindowId();
			static NameKeyType buttonExitID = NAMEKEY( "GeneralsExpPoints.wnd:ButtonExit" );
			static NameKeyType buttonPathID = NAMEKEY( "GeneralsExpPoints.wnd:ButtonPowersPath" );
			static NameKeyType buttonPathClearID = NAMEKEY( "GeneralsExpPoints.wnd:ButtonPowersPathClear" );
			static NameKeyType buttonPathProfileID = NAMEKEY( "GeneralsExpPoints.wnd:ButtonPowersPathProfile" );
			// (G70) the profiles' menu shuts with anything else pressed in the window; Profile opens it or shuts it
			if( controlID == buttonPathProfileID )
			{
				GlassPromotion_toggleProfileMenu();
				break;
			}
			GlassPromotion_closeProfileMenu();
			// (2026-12-04) Frosted Glass: Done and the tiles are push buttons, which sound through
			// GadgetPushButton (GlassSound_window): nothing more here
			if (controlID == buttonExitID)
			{
				TheControlBar->hidePurchaseScience();
			}
			// (2026-12-11; G19) the powers path: Path starts and ends the picking, Clear empties the path, and
			// while picking a power's click (or its key) puts it on the path or takes it off instead of buying it
			else if( controlID == buttonPathID )
				PowersPath_setEditing( !PowersPath_editing() );
			else if( controlID == buttonPathClearID )
				PowersPath_clear();
			else if( PowersPath_editing() && tileScience( control ) != SCIENCE_INVALID )
				PowersPath_toggle( tileScience( control ) );
			else
				TheControlBar->processContextSensitiveButtonClick( control, (GadgetGameMessage)msg );
			break;

		}  // end button selected

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}  // end switch( msg )

	return MSG_HANDLED;

}  // end GeneralsExpPointsSystem

//-----------------------------------------------------------------------------
// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------

