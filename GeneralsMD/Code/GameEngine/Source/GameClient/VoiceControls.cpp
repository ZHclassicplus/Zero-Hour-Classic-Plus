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

// FILE: VoiceControls.cpp ////////////////////////////////////////////////////////////////////////
// 2026-11-29.  See VoiceControls.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "GameClient/VoiceControls.h"

#include "Common/BuildAssistant.h"
#include "Common/EarlyOptions.h"	// findEarlyOptionValue: the switch is read before the engine exists
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Recorder.h"
#include "Common/SpecialPower.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Upgrade.h"
#include "Common/UserPreferences.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Mouse.h"
#include "GameClient/View.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/CommandSetUpgrade.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Module/TransportContain.h"

#include <stdio.h>
#include <string>
#include <map>
#include <mutex>
#include <set>
#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#endif

//-------------------------------------------------------------------------------------------------
// small string helpers
//-------------------------------------------------------------------------------------------------
static std::string trimmed( const std::string& s )
{
	size_t a = 0, b = s.size();
	while( a < b && ( s[ a ] == ' ' || s[ a ] == '\t' || s[ a ] == '\r' || s[ a ] == '\n' ) )
		a++;
	while( b > a && ( s[ b - 1 ] == ' ' || s[ b - 1 ] == '\t' || s[ b - 1 ] == '\r' || s[ b - 1 ] == '\n' ) )
		b--;
	return s.substr( a, b - a );
}

/// "Key = a | b | c" -> key, { a, b, c }; FALSE for a comment or a line without '='
static Bool splitLine( const std::string& line, std::string& key, std::vector<std::string>& fields )
{
	std::string s = trimmed( line );
	if( s.empty() || s[ 0 ] == ';' || s[ 0 ] == '#' )
		return FALSE;
	size_t eq = s.find( '=' );
	if( eq == std::string::npos )
		return FALSE;
	key = trimmed( s.substr( 0, eq ) );
	fields.clear();
	std::string rest = s.substr( eq + 1 );
	size_t start = 0;
	for( ;; )
	{
		size_t bar = rest.find( '|', start );
		std::string field = trimmed( rest.substr( start, bar == std::string::npos ? std::string::npos : bar - start ) );
		fields.push_back( field );
		if( bar == std::string::npos )
			break;
		start = bar + 1;
	}
	return TRUE;
}

/// a value written between a line's bars: no bar or line break in it
static std::string cleanField( const AsciiString& value )
{
	std::string s( value.str() );
	for( size_t i = 0; i < s.size(); i++ )
		if( s[ i ] == '|' || s[ i ] == '\r' || s[ i ] == '\n' )
			s[ i ] = ' ';
	return trimmed( s );
}

static Bool readLines( const AsciiString& path, std::vector<std::string>& lines )
{
	lines.clear();
	FILE *fp = fopen( path.str(), "rb" );
	if( fp == NULL )
		return FALSE;
	std::string text;
	char buf[ 4096 ];
	size_t n;
	while( ( n = fread( buf, 1, sizeof( buf ), fp ) ) > 0 )
		text.append( buf, n );
	fclose( fp );
	size_t start = 0;
	while( start <= text.size() )
	{
		size_t nl = text.find( '\n', start );
		lines.push_back( text.substr( start, nl == std::string::npos ? std::string::npos : nl - start ) );
		if( nl == std::string::npos )
			break;
		start = nl + 1;
	}
	return TRUE;
}

/// written beside and moved over, so the helper never reads half a file
static Bool writeWhole( const AsciiString& path, const std::string& text )
{
	AsciiString temp = path;
	temp.concat( ".new" );
	FILE *fp = fopen( temp.str(), "wb" );
	if( fp == NULL )
		return FALSE;
	const Bool ok = fwrite( text.data(), 1, text.size(), fp ) == text.size();
	fclose( fp );
	if( !ok )
		return FALSE;
#ifdef _WIN32
	return MoveFileExA( temp.str(), path.str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH ) != 0;
#else
	return rename( temp.str(), path.str() ) == 0;
#endif
}

AsciiString VoiceControls_userPath( const char *leaf )
{
	AsciiString path = TheGlobalData ? TheGlobalData->getPath_UserData() : AsciiString::TheEmptyString;
	path.concat( leaf );
	return path;
}

/// lower case, letters, digits, apostrophes and single spaces only
AsciiString VoiceControls_cleanWord( const AsciiString& word )
{
	std::string out;
	const char *s = word.str();
	for( ; *s; s++ )
	{
		char c = *s;
		if( c >= 'A' && c <= 'Z' )
			c = (char)( c - 'A' + 'a' );
		const Bool keep = ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) || c == '\'';
		if( keep )
			out += c;
		else if( !out.empty() && out[ out.size() - 1 ] != ' ' )
			out += ' ';
	}
	return AsciiString( trimmed( out ).c_str() );
}

//=================================================================================================
// The families
//=================================================================================================
static std::vector<VoiceFamily> s_families;
static std::map<std::string, Int> s_familyIndex;
static std::map<const ThingTemplate *, std::pair<Int, Int> > s_memberIndex;
static std::map<const ThingTemplate *, const CommandButton *> s_buildButtonOf;	///< the first button found that builds it
static Bool s_catalogueBuilt = FALSE;

/// a player can build it: the Bio-Hazard Tech in the USA barracks' set is there but never built
static Bool playerCanBuild( const ThingTemplate *t )
{
	if( t == NULL )
		return FALSE;
	const BuildableStatus bs = t->getBuildable();
	return bs != BSTATUS_NO && bs != BSTATUS_ONLY_BY_AI;
}

static Int factionOfSide( const AsciiString& side )
{
	if( side.startsWith( "America" ) )
		return VOICE_USA;
	if( side.startsWith( "China" ) )
		return VOICE_CHINA;
	if( side.startsWith( "GLA" ) )
		return VOICE_GLA;
	return -1;
}

static Int kindOfTemplate( const ThingTemplate *t )
{
	if( t->isKindOf( KINDOF_STRUCTURE ) )
		return VOICE_KIND_BUILDING;
	if( t->isKindOf( KINDOF_AIRCRAFT ) )
		return VOICE_KIND_AIRCRAFT;
	if( t->isKindOf( KINDOF_INFANTRY ) )
		return VOICE_KIND_INFANTRY;
	return VOICE_KIND_VEHICLE;
}

/// the seats a transport has for infantry; 0 for anything else
static Int seatsOfTemplate( const ThingTemplate *t )
{
	if( t->isKindOf( KINDOF_STRUCTURE ) || !t->isKindOf( KINDOF_TRANSPORT ) )
		return 0;
	const ModuleInfo& mi = t->getBehaviorModuleInfo();
	for( Int i = 0; i < mi.getCount(); i++ )
	{
		const AsciiString name = mi.getNthName( i );
		if( name != "TransportContain" && name != "HelixContain" && name != "RiderChangeContain" )
			continue;
		const TransportContainModuleData *data = (const TransportContainModuleData *)mi.getNthData( i );
		if( data == NULL )
			continue;
		const Bool takesInfantry = data->m_allowInsideKindOf.test( KINDOF_INFANTRY ) || !data->m_allowInsideKindOf.any();
		if( takesInfantry && data->m_slotCapacity > 0 )
			return data->m_slotCapacity;
	}
	return 0;
}

static void addUnique( std::vector<const CommandSet *>& sets, const CommandSet *set )
{
	if( set != NULL && std::find( sets.begin(), sets.end(), set ) == sets.end() )
		sets.push_back( set );
}

/// the template's own command set and the ones its upgrades switch to
static void commandSetsOf( const ThingTemplate *t, std::vector<const CommandSet *>& sets )
{
	sets.clear();
	if( TheControlBar == NULL || t == NULL )
		return;
	addUnique( sets, TheControlBar->findCommandSet( t->friend_getCommandSetString() ) );
	const ModuleInfo& mi = t->getBehaviorModuleInfo();
	for( Int i = 0; i < mi.getCount(); i++ )
	{
		if( mi.getNthName( i ) != "CommandSetUpgrade" )
			continue;
		const CommandSetUpgradeModuleData *data = (const CommandSetUpgradeModuleData *)mi.getNthData( i );
		if( data == NULL )
			continue;
		if( data->m_newCommandSet.isNotEmpty() )
			addUnique( sets, TheControlBar->findCommandSet( data->m_newCommandSet ) );
		if( data->m_newCommandSetAlt.isNotEmpty() )
			addUnique( sets, TheControlBar->findCommandSet( data->m_newCommandSetAlt ) );
	}
}

static Bool abilityTypeWanted( GUICommandType type )
{
	switch( type )
	{
		case GUI_COMMAND_DOZER_CONSTRUCT:
		case GUI_COMMAND_UNIT_BUILD:
		case GUI_COMMAND_PLAYER_UPGRADE:
		case GUI_COMMAND_OBJECT_UPGRADE:
		case GUI_COMMAND_SPECIAL_POWER:
		case GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT:
		case GUI_COMMAND_FIRE_WEAPON:
		case GUI_COMMAND_SWITCH_WEAPON:
		case GUI_COMMAND_COMBATDROP:
		case GUI_COMMAND_EVACUATE:
		case GUI_COMMAND_SELL:
		case GUI_COMMAND_TOGGLE_OVERCHARGE:
		case GUI_COMMAND_HACK_INTERNET:
		case GUI_COMMAND_STOP:
		case GUI_COMMAND_GUARD:
		case GUI_COMMAND_GUARD_WITHOUT_PURSUIT:
		case GUI_COMMAND_GUARD_FLYING_UNITS_ONLY:
		case GUI_COMMAND_ATTACK_MOVE:
			return TRUE;
		default:
			return FALSE;
	}
}

AsciiString VoiceControls_buttonKey( const CommandButton *button )
{
	if( button == NULL )
		return AsciiString::TheEmptyString;
	const GUICommandType type = button->getCommandType();
	if( ( type == GUI_COMMAND_UNIT_BUILD || type == GUI_COMMAND_DOZER_CONSTRUCT ) && button->getThingTemplate() )
	{
		const VoiceFamily *family = VoiceControls_familyOf( button->getThingTemplate() );
		AsciiString key( type == GUI_COMMAND_UNIT_BUILD ? "build:" : "construct:" );
		key.concat( family ? family->key : button->getThingTemplate()->getName() );
		return key;
	}
	if( button->getTextLabel().isNotEmpty() )
		return button->getTextLabel();
	return button->getName();
}

struct VoiceWalked
{
	const ThingTemplate *tmpl;
	AsciiString slot;			///< producer's family and the button's place, eg AmericaBarracks#2
};

/// a side's build tree from its command center and first unit, producers before what they make
static void walkSide( const PlayerTemplate *pt, std::vector<VoiceWalked>& out, std::map<const ThingTemplate *, AsciiString>& familyOfTmpl,
											std::map<std::string, std::string>& slotFamily, Bool baseSide, Int faction )
{
	std::vector<VoiceWalked> queue;
	std::set<const ThingTemplate *> seen;
	const ThingTemplate *building = TheThingFactory->findTemplate( pt->getStartingBuilding(), FALSE );
	const ThingTemplate *unit = TheThingFactory->findTemplate( pt->getStartingUnit( 0 ), FALSE );
	if( building )
	{
		VoiceWalked w = { building, AsciiString( "root:building" ) };
		queue.push_back( w );
	}
	if( unit )
	{
		VoiceWalked w = { unit, AsciiString( "root:unit" ) };
		queue.push_back( w );
	}
	for( size_t q = 0; q < queue.size(); q++ )
	{
		const VoiceWalked item = queue[ q ];
		if( seen.count( item.tmpl ) )
			continue;
		seen.insert( item.tmpl );

		// which family: the faction's own at this place, else one of its own with this name
		AsciiString family;
		std::map<const ThingTemplate *, AsciiString>::const_iterator known = familyOfTmpl.find( item.tmpl );
		if( known != familyOfTmpl.end() )
			family = known->second;
		else if( baseSide )
			family = item.tmpl->getName();
		else
		{
			std::map<std::string, std::string>::const_iterator at = slotFamily.find( std::string( item.slot.str() ) );
			if( at != slotFamily.end() )
			{
				const VoiceFamily *f = VoiceControls_family( AsciiString( at->second.c_str() ) );
				if( f && f->kind == kindOfTemplate( item.tmpl ) && f->base &&
						f->base->isKindOf( KINDOF_FS_FAKE ) == item.tmpl->isKindOf( KINDOF_FS_FAKE ) )
					family = at->second.c_str();
			}
			if( family.isEmpty() )
			{
				for( size_t i = 0; i < s_families.size() && family.isEmpty(); i++ )
					if( s_families[ i ].faction == faction && s_families[ i ].base &&
							s_families[ i ].base->getDisplayName() == item.tmpl->getDisplayName() &&
							s_families[ i ].kind == kindOfTemplate( item.tmpl ) )
						family = s_families[ i ].key;
			}
			if( family.isEmpty() )
				family = item.tmpl->getName();
		}
		familyOfTmpl[ item.tmpl ] = family;
		if( baseSide && slotFamily.find( std::string( item.slot.str() ) ) == slotFamily.end() )
			slotFamily[ std::string( item.slot.str() ) ] = std::string( family.str() );

		// into the families now, so a general's later templates can find it by name
		if( s_familyIndex.find( std::string( family.str() ) ) == s_familyIndex.end() )
		{
			VoiceFamily f;
			f.key = family;
			f.faction = faction;
			f.kind = kindOfTemplate( item.tmpl );
			f.base = item.tmpl;
			f.seats = 0;
			f.rider = FALSE;
			f.capturer = FALSE;
			f.capturable = FALSE;
			f.order = (Int)s_families.size();
			s_familyIndex[ std::string( family.str() ) ] = (Int)s_families.size();
			s_families.push_back( f );
		}
		VoiceFamily& f = s_families[ s_familyIndex[ std::string( family.str() ) ] ];
		if( s_memberIndex.find( item.tmpl ) == s_memberIndex.end() )
		{
			VoiceMember m;
			m.tmpl = item.tmpl;
			m.side = pt->getSide();
			m.seats = seatsOfTemplate( item.tmpl );
			s_memberIndex[ item.tmpl ] = std::make_pair( s_familyIndex[ std::string( family.str() ) ], (Int)f.members.size() );
			f.members.push_back( m );
		}
		out.push_back( item );

		std::vector<const CommandSet *> sets;
		commandSetsOf( item.tmpl, sets );
		for( size_t s = 0; s < sets.size(); s++ )
		{
			for( Int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
			{
				const CommandButton *b = sets[ s ]->getCommandButton( i );
				if( b == NULL )
					continue;
				const GUICommandType type = b->getCommandType();
				if( ( type != GUI_COMMAND_UNIT_BUILD && type != GUI_COMMAND_DOZER_CONSTRUCT ) || b->getThingTemplate() == NULL )
					continue;
				if( !playerCanBuild( b->getThingTemplate() ) )
					continue;
				if( s_buildButtonOf.find( b->getThingTemplate() ) == s_buildButtonOf.end() )
					s_buildButtonOf[ b->getThingTemplate() ] = b;
				// the place is the set's and the button's: a GLA worker's real and fake buildings share
				// the button places of two sets
				VoiceWalked child;
				child.tmpl = b->getThingTemplate();
				child.slot.format( "%s#%d#%d", family.str(), (Int)s, i );
				queue.push_back( child );
			}
		}
	}
}

void VoiceControls_buildCatalogue( void )
{
	if( s_catalogueBuilt )
		return;
	if( TheThingFactory == NULL || ThePlayerTemplateStore == NULL || TheControlBar == NULL )
		return;
	s_catalogueBuilt = TRUE;
	s_families.clear();
	s_familyIndex.clear();
	s_memberIndex.clear();
	s_buildButtonOf.clear();

	// the three factions' own sides first, then their generals
	std::vector<const PlayerTemplate *> sides;
	for( Int pass = 0; pass < 2; pass++ )
	{
		for( Int i = 0; i < ThePlayerTemplateStore->getPlayerTemplateCount(); i++ )
		{
			const PlayerTemplate *pt = ThePlayerTemplateStore->getNthPlayerTemplate( i );
			if( pt == NULL || !pt->isPlayableSide() || factionOfSide( pt->getSide() ) < 0 )
				continue;
			const Bool own = pt->getSide() == "America" || pt->getSide() == "China" || pt->getSide() == "GLA";
			if( own == ( pass == 0 ) )
				sides.push_back( pt );
		}
	}

	std::map<const ThingTemplate *, AsciiString> familyOfTmpl;
	std::map<std::string, std::string> slotFamily[ VOICE_FACTION_COUNT ];
	for( size_t s = 0; s < sides.size(); s++ )
	{
		const Int faction = factionOfSide( sides[ s ]->getSide() );
		const Bool own = sides[ s ]->getSide() == "America" || sides[ s ]->getSide() == "China" || sides[ s ]->getSide() == "GLA";
		std::vector<VoiceWalked> walked;
		walkSide( sides[ s ], walked, familyOfTmpl, slotFamily[ faction ], own, faction );
	}

	// the neutral buildings a capture can take: one card per name
	for( const ThingTemplate *t = TheThingFactory->firstTemplate(); t; t = t->friend_getNextTemplate() )
	{
		if( !t->isKindOf( KINDOF_TECH_BUILDING ) || !t->isKindOf( KINDOF_STRUCTURE ) || s_memberIndex.count( t ) )
			continue;
		if( t->getDisplayName().isEmpty() )
			continue;
		Int found = -1;
		for( size_t i = 0; i < s_families.size() && found < 0; i++ )
			if( s_families[ i ].faction == VOICE_TECH && s_families[ i ].base->getDisplayName() == t->getDisplayName() )
				found = (Int)i;
		if( found < 0 )
		{
			VoiceFamily f;
			f.key = t->getName();
			f.faction = VOICE_TECH;
			f.kind = VOICE_KIND_BUILDING;
			f.base = t;
			f.seats = 0;
			f.rider = FALSE;
			f.capturer = FALSE;
			f.capturable = FALSE;
			f.order = (Int)s_families.size();
			found = (Int)s_families.size();
			s_familyIndex[ std::string( f.key.str() ) ] = found;
			s_families.push_back( f );
		}
		VoiceMember m;
		m.tmpl = t;
		m.seats = 0;
		s_memberIndex[ t ] = std::make_pair( found, (Int)s_families[ found ].members.size() );
		s_families[ found ].members.push_back( m );
	}

	// what each family can do, the seats it has, and the seat plan each member fills by
	for( size_t i = 0; i < s_families.size(); i++ )
	{
		VoiceFamily& f = s_families[ i ];
		for( size_t m = 0; m < f.members.size(); m++ )
		{
			VoiceMember& member = f.members[ m ];
			f.seats = max( f.seats, member.seats );
			member.variant = member.tmpl->getName();
			for( size_t k = 0; k < m; k++ )
				if( f.members[ k ].tmpl->getDisplayName() == member.tmpl->getDisplayName() )
				{
					member.variant = f.members[ k ].variant;
					break;
				}
			if( f.kind == VOICE_KIND_INFANTRY && member.tmpl->getRawTransportSlotCount() > 0 )
				f.rider = TRUE;
			if( f.kind == VOICE_KIND_BUILDING && !member.tmpl->isKindOf( KINDOF_IMMUNE_TO_CAPTURE ) &&
					( f.faction != VOICE_TECH || member.tmpl->isKindOf( KINDOF_CAPTURABLE ) ) )
				f.capturable = TRUE;

			std::vector<const CommandSet *> sets;
			commandSetsOf( member.tmpl, sets );
			for( size_t s = 0; s < sets.size(); s++ )
			{
				for( Int b = 0; b < MAX_COMMANDS_PER_SET; b++ )
				{
					const CommandButton *button = sets[ s ]->getCommandButton( b );
					if( button == NULL || !abilityTypeWanted( button->getCommandType() ) )
						continue;
					if( ( button->getCommandType() == GUI_COMMAND_UNIT_BUILD || button->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT ) &&
							!playerCanBuild( button->getThingTemplate() ) )
						continue;
					if( button->getCommandType() == GUI_COMMAND_SPECIAL_POWER && button->getSpecialPowerTemplate() &&
							button->getSpecialPowerTemplate()->getSpecialPowerType() == SPECIAL_INFANTRY_CAPTURE_BUILDING )
						f.capturer = TRUE;
					const AsciiString key = VoiceControls_buttonKey( button );
					Bool have = FALSE;
					for( size_t a = 0; a < f.abilities.size() && !have; a++ )
						have = f.abilities[ a ].key == key;
					if( have )
						continue;
					VoiceAbility ability = { key, button };
					f.abilities.push_back( ability );
				}
			}
		}
	}

	DEBUG_LOG(( "VOICE CONTROLS: %d families from %d sides\n", (Int)s_families.size(), (Int)sides.size() ));
	for( size_t i = 0; i < s_families.size(); i++ )
	{
		const VoiceFamily& f = s_families[ i ];
		AsciiString members;
		for( size_t m = 0; m < f.members.size(); m++ )
		{
			if( m )
				members.concat( ", " );
			members.concat( f.members[ m ].tmpl->getName() );
		}
		DEBUG_LOG(( "VOICE FAMILY %d %s faction %d kind %d seats %d rider %d capturer %d capturable %d abilities %d: %s\n",
								(Int)i, f.key.str(), f.faction, f.kind, f.seats, (Int)f.rider, (Int)f.capturer, (Int)f.capturable,
								(Int)f.abilities.size(), members.str() ));
	}
}

const std::vector<VoiceFamily>& VoiceControls_families( void )
{
	VoiceControls_buildCatalogue();
	return s_families;
}

const VoiceFamily *VoiceControls_family( const AsciiString& key )
{
	std::map<std::string, Int>::const_iterator it = s_familyIndex.find( std::string( key.str() ) );
	return it == s_familyIndex.end() ? NULL : &s_families[ it->second ];
}

const VoiceFamily *VoiceControls_familyOf( const ThingTemplate *tmpl )
{
	if( tmpl == NULL )
		return NULL;
	VoiceControls_buildCatalogue();
	std::map<const ThingTemplate *, std::pair<Int, Int> >::const_iterator it = s_memberIndex.find( tmpl );
	if( it == s_memberIndex.end() )
	{
		// a map's override of a template is the template's own family
		const ThingTemplate *original = (const ThingTemplate *)tmpl->getFinalOverride();
		if( original != tmpl )
			it = s_memberIndex.find( original );
		if( it == s_memberIndex.end() )
			it = s_memberIndex.find( TheThingFactory->findTemplate( tmpl->getName(), FALSE ) );
		if( it == s_memberIndex.end() )
			return NULL;
	}
	return &s_families[ it->second.first ];
}

const VoiceMember *VoiceControls_memberOf( const ThingTemplate *tmpl )
{
	if( tmpl == NULL )
		return NULL;
	VoiceControls_buildCatalogue();
	std::map<const ThingTemplate *, std::pair<Int, Int> >::const_iterator it = s_memberIndex.find( tmpl );
	if( it == s_memberIndex.end() )
		it = s_memberIndex.find( TheThingFactory->findTemplate( tmpl->getName(), FALSE ) );
	if( it == s_memberIndex.end() )
		return NULL;
	return &s_families[ it->second.first ].members[ it->second.second ];
}

const VoiceAbility *VoiceControls_ability( const VoiceFamily *family, const AsciiString& key )
{
	if( family == NULL )
		return NULL;
	for( size_t i = 0; i < family->abilities.size(); i++ )
		if( family->abilities[ i ].key == key )
			return &family->abilities[ i ];
	return NULL;
}

static UnicodeString fakePrefix( void )
{
	UnicodeString prefix;
	prefix.translate( AsciiString( "Fake " ) );
	return prefix;
}

/// a label without the bar's hotkey marker (&Ranger) and without a tech building's tail
/// ("Oil Derrick -- Capture for extra money")
static UnicodeString cleanName( const UnicodeString& text )
{
	UnicodeString clean;
	for( Int i = 0; i < text.getLength(); i++ )
	{
		const WideChar ch = text.getCharAt( i );
		if( ch == (WideChar)'-' && i + 1 < text.getLength() && text.getCharAt( i + 1 ) == (WideChar)'-' && i > 0 )
			break;
		if( ch != (WideChar)'&' )
			clean.concat( ch );
	}
	while( clean.getLength() > 0 && ( clean.getCharAt( clean.getLength() - 1 ) == (WideChar)' ' ||
																		clean.getCharAt( clean.getLength() - 1 ) == (WideChar)'\t' ) )
		clean.removeLastChar();
	return clean;
}

UnicodeString VoiceControls_thingName( const ThingTemplate *t )
{
	if( t == NULL )
		return UnicodeString::TheEmptyString;
	UnicodeString name = cleanName( t->getDisplayName() );
	// no name (the Technical picks its chassis when built), a placeholder (<<ANGRY M0B>>), or a fake that
	// carries the real one's name so the enemy is fooled: the label of the button that builds it
	const Bool fake = t->isKindOf( KINDOF_FS_FAKE );
	if( name.isEmpty() || name.getCharAt( 0 ) == (WideChar)'<' || fake )
	{
		std::map<const ThingTemplate *, const CommandButton *>::const_iterator b = s_buildButtonOf.find( t );
		if( b != s_buildButtonOf.end() && b->second->getTextLabel().isNotEmpty() && TheGameText )
		{
			Bool exists = FALSE;
			const UnicodeString label = TheGameText->fetch( b->second->getTextLabel(), &exists );
			if( exists && !label.isEmpty() )
				name = cleanName( label );
		}
	}
	if( name.isEmpty() )
		name.translate( t->getName() );
	if( fake && !( name.getLength() >= 4 && name.getCharAt( 0 ) == (WideChar)'F' && name.getCharAt( 1 ) == (WideChar)'a' &&
								 name.getCharAt( 2 ) == (WideChar)'k' && name.getCharAt( 3 ) == (WideChar)'e' ) )
	{
		UnicodeString named = fakePrefix();
		named.concat( name );
		name = named;
	}
	return name;
}

UnicodeString VoiceControls_familyName( const VoiceFamily *family )
{
	if( family == NULL || family->base == NULL )
		return UnicodeString::TheEmptyString;
	UnicodeString name = VoiceControls_thingName( family->base );
	if( name.isEmpty() )
		name.translate( family->key );
	return name;
}

UnicodeString VoiceControls_abilityName( const VoiceAbility *ability )
{
	if( ability == NULL || ability->button == NULL )
		return UnicodeString::TheEmptyString;
	const CommandButton *b = ability->button;
	if( ( b->getCommandType() == GUI_COMMAND_UNIT_BUILD || b->getCommandType() == GUI_COMMAND_DOZER_CONSTRUCT ) && b->getThingTemplate() )
	{
		const VoiceFamily *family = VoiceControls_familyOf( b->getThingTemplate() );
		UnicodeString name = family ? VoiceControls_familyName( family ) : VoiceControls_thingName( b->getThingTemplate() );
		if( !name.isEmpty() )
			return name;
	}
	if( b->getTextLabel().isNotEmpty() && TheGameText )
	{
		Bool exists = FALSE;
		UnicodeString text = TheGameText->fetch( b->getTextLabel(), &exists );
		if( exists && !text.isEmpty() )
			return cleanName( text );		// the bar's labels carry a hotkey marker: &Ranger
	}
	UnicodeString name;
	name.translate( b->getName() );
	return name;
}

//=================================================================================================
// The built-in commands
//=================================================================================================
static const char *const theCommandNames[ VOICE_CMD_COUNT ] =
{
	"prepare", "launch", "numbers", "clear", "mount", "drop", "forcefire", "abort", "capture"
};

static const char *const theCommandKeys[ VOICE_CMD_COUNT ] =
{
	"Ctrl+Shift+P", "Ctrl+Shift+S", "Alt+1..9 and a click", "Ctrl+Shift+K", "Ctrl+Shift+W", "Ctrl+Alt+D",
	"Alt", "Ctrl+Shift+Z", "Ctrl+Shift+C"
};

static const char *const theCommandTitles[ VOICE_CMD_COUNT ] =
{
	"Prepare to strike", "Launch", "Strike group numbers", "Clear groups", "Mount", "Drop",
	"Force fire", "Abort", "Capture"
};

static const char *const theCommandHelp[ VOICE_CMD_COUNT ] =
{
	"The planes parked at your airfields are paired into numbered strike groups.",
	"The strike countdown starts; say it again to call the countdown off.",
	"One to nine: that group's target goes where the mouse is.",
	"Every strike group number is emptied.",
	"The selected infantry board the transports, the seats filled as each transport's seat plan says.",
	"The selected Chinooks fly to the mouse and their passengers free-fall there.",
	"Selected Raptors paint the line they fire along.",
	"The strike is off and its planes go home.",
	"Every selected unit that can capture takes a building of its own, by your priorities, nearest first."
};

static const char *const theDefaultWords[ VOICE_CMD_COUNT ] =
{
	"prepare to strike|prepare|get ready|get set|come on|come on come on",
	"launch|launch strike|go|initiate operation|nuke|blast",
	"one|two|three|four|five|six|seven|eight|nine",
	"clear",
	"mount|mount up|get in",
	"drop",
	"force fire",
	"abort",
	"capture|capture building|capture buildings"
};

const char *VoiceControls_commandName( Int command )
{
	return command >= 0 && command < VOICE_CMD_COUNT ? theCommandNames[ command ] : "";
}

const char *VoiceControls_commandKeys( Int command )
{
	return command >= 0 && command < VOICE_CMD_COUNT ? theCommandKeys[ command ] : "";
}

UnicodeString VoiceControls_commandTitle( Int command )
{
	UnicodeString text;
	text.translate( AsciiString( command >= 0 && command < VOICE_CMD_COUNT ? theCommandTitles[ command ] : "" ) );
	return text;
}

UnicodeString VoiceControls_commandHelp( Int command )
{
	UnicodeString text;
	text.translate( AsciiString( command >= 0 && command < VOICE_CMD_COUNT ? theCommandHelp[ command ] : "" ) );
	return text;
}

static Int commandByName( const std::string& name )
{
	for( Int c = 0; c < VOICE_CMD_COUNT; c++ )
		if( name == theCommandNames[ c ] )
			return c;
	return -1;
}

//=================================================================================================
// The settings
//=================================================================================================
static VoiceSettings s_settings;
static Bool s_settingsLoaded = FALSE;
static AsciiString s_profileName( "Default" );
static std::string s_profileText;		///< the active profile as saved or loaded, to tell a change
static Int s_generation = 0;

static void splitWords( const char *list, std::vector<AsciiString>& out )
{
	out.clear();
	std::string s( list );
	size_t start = 0;
	for( ;; )
	{
		size_t bar = s.find( '|', start );
		std::string w = trimmed( s.substr( start, bar == std::string::npos ? std::string::npos : bar - start ) );
		if( !w.empty() )
			out.push_back( AsciiString( w.c_str() ) );
		if( bar == std::string::npos )
			break;
		start = bar + 1;
	}
}

/// The built-in seats, as they were before the menu: a Humvee takes a Pathfinder and Missile Defenders,
/// a Chinook Rangers, the Air Force General's Combat Chinook Missile Defenders
static Bool defaultSeatPlan( const VoiceFamily& family, const VoiceMember& member, VoiceSeatPlan& plan )
{
	if( family.faction != VOICE_USA || member.seats <= 0 || member.variant != member.tmpl->getName() )
		return FALSE;
	const char *name = member.tmpl->getName().str();
	plan.variant = member.variant;
	plan.seats.clear();
	plan.strict = FALSE;
	plan.called = FALSE;
	if( strstr( name, "Humvee" ) )
	{
		plan.called = TRUE;
		plan.seats.push_back( AsciiString( "AmericaInfantryPathfinder" ) );
		while( (Int)plan.seats.size() < member.seats )
			plan.seats.push_back( AsciiString( "AmericaInfantryMissileDefender" ) );
		return TRUE;
	}
	if( strstr( name, "Chinook" ) )
	{
		plan.called = TRUE;
		const char *who = strncmp( name, "AirF_", 5 ) == 0 ? "AmericaInfantryMissileDefender" : "AmericaInfantryRanger";
		while( (Int)plan.seats.size() < member.seats )
			plan.seats.push_back( AsciiString( who ) );
		return TRUE;
	}
	return FALSE;
}

static void parseSettings( const std::vector<std::string>& lines, VoiceSettings& out, AsciiString *profile, Int *generation )
{
	for( Int c = 0; c < VOICE_CMD_COUNT; c++ )
		out.words[ c ].clear();
	out.bindings.clear();
	out.seatPlans.clear();
	for( Int t = 0; t < VOICE_CAPTURE_TIERS; t++ )
		out.capture[ t ].clear();
	out.captureNever.clear();
	out.strikePlanes.clear();
	Bool sawCommand[ VOICE_CMD_COUNT ] = { FALSE };

	std::string key;
	std::vector<std::string> f;
	for( size_t i = 0; i < lines.size(); i++ )
	{
		if( !splitLine( lines[ i ], key, f ) || f.empty() )
			continue;
		if( key == "Profile" && profile )
			*profile = f[ 0 ].c_str();
		else if( key == "Generation" && generation )
			*generation = atoi( f[ 0 ].c_str() );
		else if( key == "Command" )
		{
			const Int c = commandByName( f[ 0 ] );
			if( c < 0 )
				continue;
			sawCommand[ c ] = TRUE;
			for( size_t w = 1; w < f.size(); w++ )
				if( !f[ w ].empty() )
					out.words[ c ].push_back( AsciiString( f[ w ].c_str() ) );
		}
		else if( key == "Word" )
		{
			VoiceBinding b;
			b.id = f[ 0 ].c_str();
			for( size_t w = 1; w < f.size(); w++ )
				if( !f[ w ].empty() )
					b.words.push_back( AsciiString( f[ w ].c_str() ) );
			if( b.id.isNotEmpty() && !b.words.empty() )
				out.bindings.push_back( b );
		}
		else if( key == "Do" && f.size() >= 3 )
		{
			for( size_t b = 0; b < out.bindings.size(); b++ )
			{
				if( out.bindings[ b ].id != f[ 0 ].c_str() )
					continue;
				VoiceAction a;
				a.family = f[ 1 ].c_str();
				a.ability = f[ 2 ].c_str();
				a.count = f.size() >= 4 ? max( 1, atoi( f[ 3 ].c_str() ) ) : 1;
				out.bindings[ b ].actions.push_back( a );
			}
		}
		else if( key == "Seats" && f.size() >= 2 )
		{
			VoiceSeatPlan plan;
			plan.variant = f[ 0 ].c_str();
			plan.called = f[ 1 ].find( "called" ) != std::string::npos;
			plan.strict = f[ 1 ].find( "strict" ) != std::string::npos;
			for( size_t s = 2; s < f.size(); s++ )
				plan.seats.push_back( AsciiString( f[ s ] == "-" ? "" : f[ s ].c_str() ) );
			out.seatPlans.push_back( plan );
		}
		else if( key == "Capture" && f.size() >= 1 )
		{
			std::vector<AsciiString> *list = NULL;
			if( f[ 0 ] == "1" )
				list = &out.capture[ 0 ];
			else if( f[ 0 ] == "2" )
				list = &out.capture[ 1 ];
			else if( f[ 0 ] == "3" )
				list = &out.capture[ 2 ];
			else if( f[ 0 ] == "never" )
				list = &out.captureNever;
			for( size_t s = 1; list && s < f.size(); s++ )
				if( !f[ s ].empty() )
					list->push_back( AsciiString( f[ s ].c_str() ) );
		}
		else if( key == "Strike" )
		{
			for( size_t s = 0; s < f.size(); s++ )
				if( !f[ s ].empty() )
					out.strikePlanes.push_back( AsciiString( f[ s ].c_str() ) );
		}
	}
	// a command the file does not name keeps its own words
	for( Int c = 0; c < VOICE_CMD_COUNT; c++ )
		if( !sawCommand[ c ] )
			splitWords( theDefaultWords[ c ], out.words[ c ] );
	splitWords( theDefaultWords[ VOICE_CMD_NUMBERS ], out.words[ VOICE_CMD_NUMBERS ] );		// the numbers are the numbers
}

static std::string serializeSettings( const VoiceSettings& s )
{
	std::string out;
	char line[ 256 ];
	for( Int c = 0; c < VOICE_CMD_COUNT; c++ )
	{
		out += "Command = ";
		out += theCommandNames[ c ];
		for( size_t w = 0; w < s.words[ c ].size(); w++ )
		{
			out += " | ";
			out += s.words[ c ][ w ].str();
		}
		out += "\r\n";
	}
	for( size_t b = 0; b < s.bindings.size(); b++ )
	{
		const VoiceBinding& binding = s.bindings[ b ];
		out += "Word = ";
		out += binding.id.str();
		for( size_t w = 0; w < binding.words.size(); w++ )
		{
			out += " | ";
			out += binding.words[ w ].str();
		}
		out += "\r\n";
		for( size_t a = 0; a < binding.actions.size(); a++ )
		{
			snprintf( line, sizeof( line ), "Do = %s | %s | %s | %d\r\n", binding.id.str(), binding.actions[ a ].family.str(),
								binding.actions[ a ].ability.str(), binding.actions[ a ].count );
			out += line;
		}
	}
	for( size_t p = 0; p < s.seatPlans.size(); p++ )
	{
		const VoiceSeatPlan& plan = s.seatPlans[ p ];
		out += "Seats = ";
		out += plan.variant.str();
		out += " | ";
		out += plan.called ? ( plan.strict ? "called strict" : "called" ) : ( plan.strict ? "strict" : "-" );
		for( size_t k = 0; k < plan.seats.size(); k++ )
		{
			out += " | ";
			out += plan.seats[ k ].isEmpty() ? "-" : plan.seats[ k ].str();
		}
		out += "\r\n";
	}
	for( Int t = 0; t < VOICE_CAPTURE_TIERS; t++ )
	{
		if( s.capture[ t ].empty() )
			continue;
		snprintf( line, sizeof( line ), "Capture = %d", t + 1 );
		out += line;
		for( size_t k = 0; k < s.capture[ t ].size(); k++ )
		{
			out += " | ";
			out += s.capture[ t ][ k ].str();
		}
		out += "\r\n";
	}
	if( !s.captureNever.empty() )
	{
		out += "Capture = never";
		for( size_t k = 0; k < s.captureNever.size(); k++ )
		{
			out += " | ";
			out += s.captureNever[ k ].str();
		}
		out += "\r\n";
	}
	if( !s.strikePlanes.empty() )
	{
		out += "Strike = ";
		for( size_t k = 0; k < s.strikePlanes.size(); k++ )
		{
			if( k )
				out += " | ";
			out += s.strikePlanes[ k ].str();
		}
		out += "\r\n";
	}
	return out;
}

void VoiceControls_defaults( VoiceSettings& out )
{
	// a Default someone shipped beside the game takes the place of the one built in
	std::vector<std::string> lines;
	if( readLines( AsciiString( "Data\\VoiceControlsDefault.ini" ), lines ) && !lines.empty() )
	{
		parseSettings( lines, out, NULL, NULL );
		return;
	}

	lines.clear();
	parseSettings( lines, out, NULL, NULL );		// every command's own words
	const std::vector<VoiceFamily>& families = VoiceControls_families();
	for( size_t i = 0; i < families.size(); i++ )
	{
		for( size_t m = 0; m < families[ i ].members.size(); m++ )
		{
			VoiceSeatPlan plan;
			if( defaultSeatPlan( families[ i ], families[ i ].members[ m ], plan ) )
				out.seatPlans.push_back( plan );
		}
		if( families[ i ].kind == VOICE_KIND_AIRCRAFT && strstr( families[ i ].key.str(), "JetAurora" ) )
			out.strikePlanes.push_back( families[ i ].key );
	}
}

static void loadSettings( void )
{
	if( s_settingsLoaded )
		return;
	VoiceControls_buildCatalogue();
	s_settingsLoaded = TRUE;
	std::vector<std::string> lines;
	if( readLines( VoiceControls_userPath( "VoiceControls.ini" ), lines ) && !lines.empty() )
	{
		parseSettings( lines, s_settings, &s_profileName, &s_generation );
		// the active profile as it was saved, to tell when the working copy has changed
		VoiceSettings profile;
		if( s_profileName == "Default" )
			VoiceControls_defaults( profile );
		else
		{
			AsciiString path = VoiceControls_userPath( "VoiceProfiles\\" );
			path.concat( s_profileName );
			path.concat( ".ini" );
			std::vector<std::string> profileLines;
			if( readLines( path, profileLines ) )
				parseSettings( profileLines, profile, NULL, NULL );
			else
				profile = s_settings;
		}
		s_profileText = serializeSettings( profile );
	}
	else
	{
		VoiceControls_defaults( s_settings );
		s_profileName = "Default";
		s_profileText = serializeSettings( s_settings );
	}
	DEBUG_LOG(( "VOICE CONTROLS: profile '%s', generation %d, %d word(s) of the player's own\n", s_profileName.str(), s_generation,
							(Int)s_settings.bindings.size() ));
}

VoiceSettings& VoiceControls_settings( void )
{
	loadSettings();
	return s_settings;
}

//-------------------------------------------------------------------------------------------------
// The switch (G467, VoiceControls.h)
//-------------------------------------------------------------------------------------------------
static const char *const VOICE_SWITCH_KEY = "VoiceControls";
static Int s_switchedOn = -1;		///< 1 on, 0 off, -1 not looked up yet

/// the line in Options.ini: 1 yes, 0 no, -1 there is none.  Read without the engine, for WinMain
static Int readSwitch( void )
{
	char value[ 64 ];
	if( !findEarlyOptionValue( VOICE_SWITCH_KEY, value, sizeof( value ) ) )
		return -1;
	return isEarlyOptionYes( value ) ? 1 : 0;
}

static Bool writeSwitch( Bool on )
{
	OptionPreferences pref;
	pref[ AsciiString( VOICE_SWITCH_KEY ) ] = AsciiString( on ? "yes" : "no" );
	return pref.write();
}

/// this player used his voice before there was a switch
static Bool hasVoiceFiles( void )
{
	static const char *const leaves[] = { "VoiceControls.ini", "VoiceTraining.ini" };
	char folder[ MAX_PATH ];
	if( !findUserDataDirectory( folder, sizeof( folder ) ) )
		return FALSE;
	for( size_t i = 0; i < ARRAY_SIZE( leaves ); i++ )
	{
		std::string path( folder );
		path += leaves[ i ];
		FILE *fp = zh_fopen( path.c_str(), "rb" );
		if( fp != NULL )
		{
			fclose( fp );
			return TRUE;
		}
	}
	return FALSE;
}

Bool VoiceControls_switchedOn( void )
{
	if( s_switchedOn < 0 )
	{
		const Int written = readSwitch();
		s_switchedOn = written >= 0 ? written : ( hasVoiceFiles() ? 1 : 0 );
		DEBUG_LOG(( "VOICE CONTROLS: switched %s (%s)\n", s_switchedOn ? "on" : "off",
								written >= 0 ? "Options.ini" : ( s_switchedOn ? "this player has voice settings" : "nobody asked for them yet" ) ));
	}
	return s_switchedOn != 0;
}

/** A VoiceControls.ini or VoiceTraining.ini switches the voice on where Options.ini has no line, and the menu writes one
	* for a player who only orders his capture priorities: so before the first is written the line is. */
static void keepSwitch( void )
{
	static Bool looked = FALSE;
	if( looked )
		return;
	looked = TRUE;
	const Bool on = VoiceControls_switchedOn();
	if( readSwitch() < 0 )
		writeSwitch( on );
}

Bool VoiceControls_save( void )
{
	loadSettings();
	keepSwitch();
	s_generation++;
	std::string text = "; Zero Hour Classic + voice controls.  Written by the game's VOICE CONTROLS menu and read by the voice\r\n"
										 "; helper (the newest VoiceHelper\\VoiceCommands-v*.ps1): change them in the menu, not here.\r\n";
	char line[ 160 ];
	snprintf( line, sizeof( line ), "Profile = %s\r\nGeneration = %d\r\n", s_profileName.str(), s_generation );
	text += line;
	text += serializeSettings( s_settings );
	const Bool ok = writeWhole( VoiceControls_userPath( "VoiceControls.ini" ), text );
	DEBUG_LOG(( "VOICE CONTROLS: saved, profile '%s', generation %d: %s\n", s_profileName.str(), s_generation, ok ? "ok" : "FAILED" ));
	return ok;
}

AsciiString VoiceControls_profileName( void )
{
	loadSettings();
	return s_profileName;
}

Bool VoiceControls_isDefault( void )
{
	loadSettings();
	return s_profileName == "Default" && serializeSettings( s_settings ) == s_profileText;
}

std::vector<AsciiString> VoiceControls_profiles( void )
{
	std::vector<AsciiString> names;
	names.push_back( AsciiString( "Default" ) );
	if( TheFileSystem == NULL )
		return names;
	FilenameList files;
	TheFileSystem->getFileListInDirectory( VoiceControls_userPath( "VoiceProfiles\\" ), AsciiString( "*.ini" ), files, FALSE );
	for( FilenameListIter it = files.begin(); it != files.end(); ++it )
	{
		const char *leaf = (*it).reverseFind( '\\' );
		AsciiString name( leaf ? leaf + 1 : (*it).str() );
		if( name.endsWithNoCase( ".ini" ) )
		{
			std::string n( name.str() );
			name = n.substr( 0, n.size() - 4 ).c_str();
		}
		if( !name.isEmpty() && name.compareNoCase( "Default" ) != 0 )
			names.push_back( name );
	}
	return names;
}

/// a profile's name as a file can carry it: letters, digits, spaces, - and _
static AsciiString cleanProfileName( const AsciiString& name )
{
	std::string out;
	for( const char *s = name.str(); *s; s++ )
	{
		const char c = *s;
		if( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == ' ' || c == '-' || c == '_' )
			out += c;
	}
	out = trimmed( out );
	if( out.size() > 24 )
		out = out.substr( 0, 24 );
	return AsciiString( out.c_str() );
}

Bool VoiceControls_saveProfile( const AsciiString& wanted )
{
	loadSettings();
	const AsciiString name = cleanProfileName( wanted );
	if( name.isEmpty() || name.compareNoCase( "Default" ) == 0 || TheFileSystem == NULL )
		return FALSE;
	TheFileSystem->createDirectory( VoiceControls_userPath( "VoiceProfiles" ) );
	AsciiString path = VoiceControls_userPath( "VoiceProfiles\\" );
	path.concat( name );
	path.concat( ".ini" );
	std::string text = "; A voice controls profile, saved from the game's VOICE CONTROLS menu.\r\n";
	text += serializeSettings( s_settings );
	if( !writeWhole( path, text ) )
		return FALSE;
	s_profileName = name;
	s_profileText = serializeSettings( s_settings );
	return VoiceControls_save();
}

Bool VoiceControls_loadProfile( const AsciiString& name )
{
	loadSettings();
	if( name.compareNoCase( "Default" ) == 0 )
	{
		VoiceControls_resetToDefault();
		return TRUE;
	}
	AsciiString path = VoiceControls_userPath( "VoiceProfiles\\" );
	path.concat( name );
	path.concat( ".ini" );
	std::vector<std::string> lines;
	if( !readLines( path, lines ) )
		return FALSE;
	parseSettings( lines, s_settings, NULL, NULL );
	s_profileName = name;
	s_profileText = serializeSettings( s_settings );
	return VoiceControls_save();
}

void VoiceControls_resetToDefault( void )
{
	loadSettings();
	VoiceControls_defaults( s_settings );
	s_profileName = "Default";
	s_profileText = serializeSettings( s_settings );
	VoiceControls_save();
}

VoiceSeatPlan *VoiceControls_findSeatPlan( const AsciiString& variant )
{
	loadSettings();
	for( size_t i = 0; i < s_settings.seatPlans.size(); i++ )
		if( s_settings.seatPlans[ i ].variant == variant )
			return &s_settings.seatPlans[ i ];
	return NULL;
}

VoiceSeatPlan VoiceControls_seatPlanCopy( const AsciiString& variant )
{
	VoiceSeatPlan *plan = VoiceControls_findSeatPlan( variant );
	if( plan )
		return *plan;
	VoiceSeatPlan made;
	made.variant = variant;
	made.strict = FALSE;
	made.called = FALSE;
	const ThingTemplate *tmpl = TheThingFactory ? TheThingFactory->findTemplate( variant, FALSE ) : NULL;
	const VoiceMember *member = VoiceControls_memberOf( tmpl );
	const VoiceFamily *family = VoiceControls_familyOf( tmpl );
	if( !( member && family && defaultSeatPlan( *family, *member, made ) ) )
	{
		made.variant = variant;
		made.seats.clear();
	}
	if( member )
		while( (Int)made.seats.size() < member->seats )
			made.seats.push_back( AsciiString::TheEmptyString );
	return made;
}

VoiceSeatPlan& VoiceControls_seatPlanFor( const AsciiString& variant )
{
	VoiceSeatPlan *plan = VoiceControls_findSeatPlan( variant );
	if( plan )
		return *plan;
	s_settings.seatPlans.push_back( VoiceControls_seatPlanCopy( variant ) );
	return s_settings.seatPlans.back();
}

static void removeFrom( std::vector<AsciiString>& list, const AsciiString& key )
{
	list.erase( std::remove( list.begin(), list.end(), key ), list.end() );
}

Int VoiceControls_captureTierOf( const AsciiString& familyKey )
{
	loadSettings();
	for( Int t = 0; t < VOICE_CAPTURE_TIERS; t++ )
		if( std::find( s_settings.capture[ t ].begin(), s_settings.capture[ t ].end(), familyKey ) != s_settings.capture[ t ].end() )
			return t;
	if( std::find( s_settings.captureNever.begin(), s_settings.captureNever.end(), familyKey ) != s_settings.captureNever.end() )
		return VOICE_CAPTURE_NEVER;
	return VOICE_CAPTURE_ANY;
}

void VoiceControls_setCaptureTier( const AsciiString& familyKey, Int tier )
{
	loadSettings();
	for( Int t = 0; t < VOICE_CAPTURE_TIERS; t++ )
		removeFrom( s_settings.capture[ t ], familyKey );
	removeFrom( s_settings.captureNever, familyKey );
	if( tier >= 0 && tier < VOICE_CAPTURE_TIERS )
		s_settings.capture[ tier ].push_back( familyKey );
	else if( tier == VOICE_CAPTURE_NEVER )
		s_settings.captureNever.push_back( familyKey );
}

Bool VoiceControls_strikesWith( const AsciiString& familyKey )
{
	loadSettings();
	return std::find( s_settings.strikePlanes.begin(), s_settings.strikePlanes.end(), familyKey ) != s_settings.strikePlanes.end();
}

void VoiceControls_setStrikesWith( const AsciiString& familyKey, Bool on )
{
	loadSettings();
	removeFrom( s_settings.strikePlanes, familyKey );
	if( on )
		s_settings.strikePlanes.push_back( familyKey );
}

VoiceBinding *VoiceControls_binding( const AsciiString& id )
{
	loadSettings();
	for( size_t i = 0; i < s_settings.bindings.size(); i++ )
		if( s_settings.bindings[ i ].id == id )
			return &s_settings.bindings[ i ];
	return NULL;
}

AsciiString VoiceControls_newBindingId( void )
{
	loadSettings();
	for( Int n = 1; ; n++ )
	{
		AsciiString id;
		id.format( "word%d", n );
		if( VoiceControls_binding( id ) == NULL )
			return id;
	}
}

/// TRUE when another command or word already listens for this
Bool VoiceControls_wordTaken( const AsciiString& word, const AsciiString& exceptId )
{
	loadSettings();
	const AsciiString clean = VoiceControls_cleanWord( word );
	for( Int c = 0; c < VOICE_CMD_COUNT; c++ )
	{
		if( exceptId == theCommandNames[ c ] )
			continue;
		for( size_t w = 0; w < s_settings.words[ c ].size(); w++ )
			if( s_settings.words[ c ][ w ] == clean )
				return TRUE;
	}
	for( size_t b = 0; b < s_settings.bindings.size(); b++ )
	{
		if( s_settings.bindings[ b ].id == exceptId )
			continue;
		for( size_t w = 0; w < s_settings.bindings[ b ].words.size(); w++ )
			if( s_settings.bindings[ b ].words[ w ] == clean )
				return TRUE;
	}
	return FALSE;
}

//=================================================================================================
// How the player's voice says them
//=================================================================================================
static std::vector<VoiceTrained> s_training;
static Bool s_trainingLoaded = FALSE;

std::vector<VoiceTrained>& VoiceControls_training( void )
{
	if( !s_trainingLoaded )
	{
		s_trainingLoaded = TRUE;
		std::vector<std::string> lines;
		readLines( VoiceControls_userPath( "VoiceTraining.ini" ), lines );
		std::string key;
		std::vector<std::string> f;
		for( size_t i = 0; i < lines.size(); i++ )
		{
			if( !splitLine( lines[ i ], key, f ) || f.empty() || f[ 0 ].empty() )
				continue;
			VoiceTrained *t = VoiceControls_trained( AsciiString( f[ 0 ].c_str() ), TRUE );
			if( key == "Learned" )
			{
				for( size_t w = 1; w < f.size(); w++ )
					if( !f[ w ].empty() )
						t->learned.push_back( AsciiString( f[ w ].c_str() ) );
			}
			else if( key == "Floor" && f.size() >= 2 )
				t->floor = (Real)atof( f[ 1 ].c_str() );
			else if( key == "Takes" && f.size() >= 2 )
				t->takes = atoi( f[ 1 ].c_str() );
			else if( key == "Recording" && f.size() >= 3 )
			{
				VoiceRecording rec;
				rec.wav = f[ 1 ].c_str();
				rec.target = (Real)atof( f[ 2 ].c_str() );
				for( size_t w = 3; w < f.size(); w++ )
					if( !f[ w ].empty() )
						rec.dictation.push_back( AsciiString( f[ w ].c_str() ) );
				t->recordings.push_back( rec );
			}
		}
	}
	return s_training;
}

Int VoiceControls_recordingCount( const AsciiString& id )
{
	const VoiceTrained *t = VoiceControls_trained( id, FALSE );
	if( t == NULL )
		return 0;
	return max( t->takes, (Int)t->recordings.size() );
}

VoiceTrained *VoiceControls_trained( const AsciiString& id, Bool create )
{
	if( !s_trainingLoaded )
		VoiceControls_training();
	for( size_t i = 0; i < s_training.size(); i++ )
		if( s_training[ i ].id == id )
			return &s_training[ i ];
	if( !create )
		return NULL;
	VoiceTrained t;
	t.id = id;
	t.floor = 0.0f;
	t.takes = 0;
	s_training.push_back( t );
	return &s_training.back();
}

Bool VoiceControls_saveTraining( void )
{
	VoiceControls_training();
	keepSwitch();
	std::string text = "; How YOUR voice says the voice commands, learned in the game's VOICE CONTROLS menu.  It belongs to\r\n"
										 "; this PC's player and goes in no profile.\r\n";
	char line[ 256 ];
	for( size_t i = 0; i < s_training.size(); i++ )
	{
		const VoiceTrained& t = s_training[ i ];
		if( !t.learned.empty() )
		{
			text += "Learned = ";
			text += t.id.str();
			for( size_t w = 0; w < t.learned.size(); w++ )
			{
				text += " | ";
				text += t.learned[ w ].str();
			}
			text += "\r\n";
		}
		if( t.floor > 0.0f )
		{
			snprintf( line, sizeof( line ), "Floor = %s | %.2f\r\n", t.id.str(), t.floor );
			text += line;
		}
		if( t.takes > 0 )
		{
			snprintf( line, sizeof( line ), "Takes = %s | %d\r\n", t.id.str(), t.takes );
			text += line;
		}
		// each kept take: its recording, how sure the recognizer was of the command, what Windows wrote it down as
		for( size_t k = 0; k < t.recordings.size(); k++ )
		{
			const VoiceRecording& rec = t.recordings[ k ];
			text += "Recording = ";
			text += t.id.str();
			text += " | ";
			text += cleanField( rec.wav );
			snprintf( line, sizeof( line ), " | %.2f", rec.target );
			text += line;
			for( size_t w = 0; w < rec.dictation.size() && w < 5; w++ )
			{
				text += " | ";
				text += cleanField( rec.dictation[ w ] );
			}
			text += "\r\n";
		}
	}
	return writeWhole( VoiceControls_userPath( "VoiceTraining.ini" ), text );
}

//=================================================================================================
// In a match
//=================================================================================================
const VoiceSeatPlan *VoiceControls_seatPlanOf( const ThingTemplate *transport )
{
	const VoiceMember *member = VoiceControls_memberOf( transport );
	if( member == NULL )
		return NULL;
	return VoiceControls_findSeatPlan( member->variant );
}

Int VoiceControls_captureTier( const ThingTemplate *building )
{
	const VoiceFamily *family = VoiceControls_familyOf( building );
	if( family == NULL )
		return VOICE_CAPTURE_ANY;
	return VoiceControls_captureTierOf( family->key );
}

Bool VoiceControls_isStrikePlane( const ThingTemplate *plane )
{
	const VoiceFamily *family = VoiceControls_familyOf( plane );
	if( family == NULL )
		return strstr( plane->getName().str(), "JetAurora" ) != NULL;		// what it always was
	return VoiceControls_strikesWith( family->key );
}

//-------------------------------------------------------------------------------------------------
// The player's own words, heard by the helper
//-------------------------------------------------------------------------------------------------
struct PendingWord
{
	UnsignedInt word;
	UnsignedInt generation;
};
static std::vector<PendingWord> s_pendingWords;

void VoiceControls_onHelperMessage( UnsignedInt word, UnsignedInt generation )
{
	if( s_pendingWords.size() < 16 )
	{
		PendingWord w = { word, generation };
		s_pendingWords.push_back( w );
	}
}

static void selectOnlyThese( const std::vector<Object *>& these )
{
	GameMessage *only = TheMessageStream->appendMessage( GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND );
	only->appendBooleanArgument( TRUE );
	for( size_t i = 0; i < these.size(); i++ )
		only->appendObjectIDArgument( these[ i ]->getID() );
}

static void selectionAsShown( void )
{
	std::vector<Object *> everything;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
		if( *it != NULL && (*it)->getObject() != NULL )
			everything.push_back( (*it)->getObject() );
	if( everything.empty() )
		TheMessageStream->appendMessage( GameMessage::MSG_DESTROY_SELECTED_GROUP );
	else
		selectOnlyThese( everything );
}

/// the object's own copy of the button the ability names, NULL when it has none now
static const CommandButton *objectButton( const Object *obj, const AsciiString& key )
{
	if( obj == NULL || TheControlBar == NULL )
		return NULL;
	std::vector<const CommandSet *> sets;
	addUnique( sets, TheControlBar->findCommandSet( obj->getCommandSetString() ) );
	for( size_t s = 0; s < sets.size(); s++ )
		for( Int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
		{
			const CommandButton *b = sets[ s ]->getCommandButton( i );
			if( b && VoiceControls_buttonKey( b ) == key )
				return b;
		}
	return NULL;
}

static Bool usable( const Object *obj )
{
	return obj != NULL && obj->isLocallyControlled() && !obj->isEffectivelyDead() &&
				 !obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) && !obj->testStatus( OBJECT_STATUS_SOLD );
}

/// the family's members the player has selected, each with its own copy of the button
static void selectedOf( const VoiceFamily *family, const AsciiString& key, std::vector<Object *>& objs,
												std::vector<const CommandButton *>& buttons )
{
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
	{
		Object *obj = *it ? (*it)->getObject() : NULL;
		if( !usable( obj ) || VoiceControls_familyOf( obj->getTemplate() ) != family )
			continue;
		const CommandButton *b = objectButton( obj, key );
		if( b == NULL )
			continue;
		objs.push_back( obj );
		buttons.push_back( b );
	}
}

/// every one of the family the player owns that has the button
static void allOf( const VoiceFamily *family, const AsciiString& key, std::vector<Object *>& objs,
									 std::vector<const CommandButton *>& buttons )
{
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( !usable( obj ) || VoiceControls_familyOf( obj->getTemplate() ) != family )
			continue;
		const CommandButton *b = objectButton( obj, key );
		if( b == NULL )
			continue;
		objs.push_back( obj );
		buttons.push_back( b );
	}
}

/// the object or the ground under the mouse, as a click there would find them
static void underMouse( Drawable **draw, Coord3D *where, Bool *onGround )
{
	*draw = NULL;
	*onGround = FALSE;
	if( TheMouse == NULL || TheTacticalView == NULL )
		return;
	const MouseIO *mouse = TheMouse->getMouseStatus();
	ICoord2D pixel = mouse->pos;
	*draw = TheTacticalView->pickDrawable( &pixel, FALSE, (PickType)( PICK_TYPE_SELECTABLE | PICK_TYPE_FORCEATTACKABLE ) );
	*onGround = TheTacticalView->screenToTerrain( &pixel, where );
}

static Bool buildUnits( const VoiceFamily *family, const VoiceAction& action, const CommandButton *anyButton )
{
	std::vector<Object *> factories;
	std::vector<const CommandButton *> buttons;
	selectedOf( family, action.ability, factories, buttons );
	if( factories.empty() )
		allOf( family, action.ability, factories, buttons );
	if( factories.empty() )
		return FALSE;
	std::vector<UnsignedInt> queued;
	for( size_t i = 0; i < factories.size(); i++ )
	{
		ProductionUpdateInterface *pu = factories[ i ]->getProductionUpdateInterface();
		queued.push_back( pu ? pu->getProductionCount() : 99 );
	}
	Bool any = FALSE;
	for( Int n = 0; n < action.count; n++ )
	{
		Int best = -1;
		for( Int i = 0; i < (Int)factories.size(); i++ )
		{
			const ThingTemplate *what = buttons[ i ]->getThingTemplate();
			if( what == NULL || TheBuildAssistant->canMakeUnit( factories[ i ], what ) != CANMAKE_OK || queued[ i ] >= 9 )
				continue;
			if( best < 0 || queued[ i ] < queued[ best ] )
				best = i;
		}
		if( best < 0 )
			break;
		std::vector<Object *> one( 1, factories[ best ] );
		selectOnlyThese( one );
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_QUEUE_UNIT_CREATE );
		msg->appendIntegerArgument( buttons[ best ]->getThingTemplate()->getTemplateID() );
		msg->appendIntegerArgument( PRODUCTIONID_INVALID );
		msg->appendObjectIDArgument( factories[ best ]->getID() );
		queued[ best ]++;
		any = TRUE;
		DEBUG_LOG(( "VOICE WORD: build %s at %s %d\n", buttons[ best ]->getThingTemplate()->getName().str(),
								factories[ best ]->getTemplate()->getName().str(), (Int)factories[ best ]->getID() ));
	}
	return any;
}

static Bool researchUpgrade( const VoiceFamily *family, const VoiceAction& action )
{
	std::vector<Object *> producers;
	std::vector<const CommandButton *> buttons;
	selectedOf( family, action.ability, producers, buttons );
	if( producers.empty() )
		allOf( family, action.ability, producers, buttons );
	Player *player = ThePlayerList->getLocalPlayer();
	Int best = -1;
	UnsignedInt bestCount = 0;
	for( Int i = 0; i < (Int)producers.size(); i++ )
	{
		const UpgradeTemplate *upgrade = buttons[ i ]->getUpgradeTemplate();
		ProductionUpdateInterface *pu = producers[ i ]->getProductionUpdateInterface();
		if( upgrade == NULL || pu == NULL || pu->canQueueUpgrade( upgrade ) != CANMAKE_OK || pu->isUpgradeInQueue( upgrade ) )
			continue;
		if( buttons[ i ]->getCommandType() == GUI_COMMAND_PLAYER_UPGRADE && player && player->hasUpgradeComplete( upgrade ) )
			continue;
		if( buttons[ i ]->getCommandType() == GUI_COMMAND_OBJECT_UPGRADE &&
				( producers[ i ]->hasUpgrade( upgrade ) || !producers[ i ]->affectedByUpgrade( upgrade ) ) )
			continue;
		if( !TheUpgradeCenter->canAffordUpgrade( player, upgrade, FALSE ) )
			continue;
		if( best < 0 || pu->getProductionCount() < bestCount )
		{
			best = i;
			bestCount = pu->getProductionCount();
		}
	}
	if( best < 0 )
		return FALSE;
	std::vector<Object *> one( 1, producers[ best ] );
	selectOnlyThese( one );
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_QUEUE_UPGRADE );
	msg->appendObjectIDArgument( producers[ best ]->getID() );
	msg->appendIntegerArgument( buttons[ best ]->getUpgradeTemplate()->getUpgradeNameKey() );
	DEBUG_LOG(( "VOICE WORD: research %s at %d\n", buttons[ best ]->getUpgradeTemplate()->getUpgradeName().str(),
							(Int)producers[ best ]->getID() ));
	return TRUE;
}

/// an order with a target goes where the mouse is; with nothing valid there the bar's own
/// targeting cursor takes over, as a click on the button gives it
static Bool aimedOrder( const std::vector<Object *>& objs, const std::vector<const CommandButton *>& buttons )
{
	const CommandButton *button = buttons[ 0 ];
	Drawable *target = NULL;
	Coord3D where;
	where.zero();
	Bool onGround = FALSE;
	underMouse( &target, &where, &onGround );
	const UnsignedInt options = button->getOptions();
	const Bool wantsObject = BitTest( options, COMMAND_OPTION_NEED_OBJECT_TARGET );
	const Bool wantsPlace = BitTest( options, NEED_TARGET_POS );
	Drawable *source = objs[ 0 ]->getDrawable();

	Bool objectOk = wantsObject && target != NULL && target->getObject() != NULL && button->isValidObjectTarget( source, target );
	Bool placeOk = !objectOk && wantsPlace && onGround;
	if( !objectOk && !placeOk )
	{
		// nothing to aim at under the mouse: the targeting cursor, when what is selected is all this family
		if( (Int)objs.size() == TheInGameUI->getSelectCount() )
		{
			TheInGameUI->setGUICommand( button );
			DEBUG_LOG(( "VOICE WORD: %s waits for its click\n", button->getName().str() ));
			return TRUE;
		}
		return FALSE;
	}

	selectOnlyThese( objs );
	const GUICommandType type = button->getCommandType();
	const ObjectID targetID = target && target->getObject() ? target->getObject()->getID() : INVALID_ID;
	if( type == GUI_COMMAND_SPECIAL_POWER || type == GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT )
	{
		const SpecialPowerTemplate *power = button->getSpecialPowerTemplate();
		if( power == NULL )
			return FALSE;
		const ObjectID source1 = BitTest( options, OK_FOR_MULTI_SELECT ) ? INVALID_ID : objs[ 0 ]->getID();
		if( objectOk )
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_DO_SPECIAL_POWER_AT_OBJECT );
			msg->appendIntegerArgument( power->getID() );
			msg->appendObjectIDArgument( targetID );
			msg->appendIntegerArgument( options );
			msg->appendObjectIDArgument( source1 );
		}
		else
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_DO_SPECIAL_POWER_AT_LOCATION );
			msg->appendIntegerArgument( power->getID() );
			msg->appendLocationArgument( where );
			msg->appendRealArgument( INVALID_ANGLE );
			msg->appendObjectIDArgument( targetID );
			msg->appendIntegerArgument( options );
			msg->appendObjectIDArgument( source1 );
		}
	}
	else if( type == GUI_COMMAND_FIRE_WEAPON )
	{
		if( objectOk && !BitTest( options, ATTACK_OBJECTS_POSITION ) )
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_DO_WEAPON_AT_OBJECT );
			msg->appendIntegerArgument( button->getWeaponSlot() );
			msg->appendObjectIDArgument( targetID );
			msg->appendIntegerArgument( button->getMaxShotsToFire() );
		}
		else
		{
			if( objectOk )
				where = *target->getObject()->getPosition();
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_DO_WEAPON_AT_LOCATION );
			msg->appendIntegerArgument( button->getWeaponSlot() );
			msg->appendLocationArgument( where );
			msg->appendIntegerArgument( button->getMaxShotsToFire() );
			msg->appendObjectIDArgument( targetID );
		}
	}
	else if( type == GUI_COMMAND_COMBATDROP )
	{
		if( objectOk )
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_COMBATDROP_AT_OBJECT );
			msg->appendObjectIDArgument( targetID );
		}
		else
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_COMBATDROP_AT_LOCATION );
			msg->appendLocationArgument( where );
		}
	}
	else
		return FALSE;
	DEBUG_LOG(( "VOICE WORD: %s by %d unit(s) at the mouse\n", button->getName().str(), (Int)objs.size() ));
	return TRUE;
}

static Bool orderNow( const std::vector<Object *>& objs, const CommandButton *button )
{
	selectOnlyThese( objs );
	switch( button->getCommandType() )
	{
		case GUI_COMMAND_SPECIAL_POWER:
		case GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT:
		{
			if( button->getSpecialPowerTemplate() == NULL )
				return FALSE;
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_DO_SPECIAL_POWER );
			msg->appendIntegerArgument( button->getSpecialPowerTemplate()->getID() );
			msg->appendIntegerArgument( button->getOptions() );
			msg->appendObjectIDArgument( BitTest( button->getOptions(), OK_FOR_MULTI_SELECT ) ? INVALID_ID : objs[ 0 ]->getID() );
			break;
		}
		case GUI_COMMAND_FIRE_WEAPON:
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_DO_WEAPON );
			msg->appendIntegerArgument( button->getWeaponSlot() );
			msg->appendIntegerArgument( button->getMaxShotsToFire() );
			break;
		}
		case GUI_COMMAND_SWITCH_WEAPON:
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_SWITCH_WEAPONS );
			msg->appendIntegerArgument( button->getWeaponSlot() );
			break;
		}
		case GUI_COMMAND_STOP:							TheMessageStream->appendMessage( GameMessage::MSG_DO_STOP ); break;
		case GUI_COMMAND_EVACUATE:					TheMessageStream->appendMessage( GameMessage::MSG_EVACUATE ); break;
		case GUI_COMMAND_SELL:							TheMessageStream->appendMessage( GameMessage::MSG_SELL ); break;
		case GUI_COMMAND_TOGGLE_OVERCHARGE:	TheMessageStream->appendMessage( GameMessage::MSG_TOGGLE_OVERCHARGE ); break;
		case GUI_COMMAND_HACK_INTERNET:			TheMessageStream->appendMessage( GameMessage::MSG_INTERNET_HACK ); break;
		default:
			return FALSE;
	}
	DEBUG_LOG(( "VOICE WORD: %s by %d unit(s)\n", button->getName().str(), (Int)objs.size() ));
	return TRUE;
}

static Bool runAction( const VoiceAction& action )
{
	const VoiceFamily *family = VoiceControls_family( action.family );
	const VoiceAbility *ability = VoiceControls_ability( family, action.ability );
	if( family == NULL || ability == NULL || ability->button == NULL )
	{
		DEBUG_LOG(( "VOICE WORD: no %s / %s\n", action.family.str(), action.ability.str() ));
		return FALSE;
	}
	const GUICommandType type = ability->button->getCommandType();
	if( type == GUI_COMMAND_UNIT_BUILD )
		return buildUnits( family, action, ability->button );
	if( type == GUI_COMMAND_PLAYER_UPGRADE || type == GUI_COMMAND_OBJECT_UPGRADE )
		return researchUpgrade( family, action );

	std::vector<Object *> objs;
	std::vector<const CommandButton *> buttons;
	selectedOf( family, action.ability, objs, buttons );
	// a building's power needs no selecting: the most ready one of them
	if( objs.empty() && family->kind == VOICE_KIND_BUILDING &&
			( type == GUI_COMMAND_SPECIAL_POWER || type == GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT || type == GUI_COMMAND_FIRE_WEAPON ) )
	{
		std::vector<Object *> all;
		std::vector<const CommandButton *> allButtons;
		allOf( family, action.ability, all, allButtons );
		for( size_t i = 0; i < all.size(); i++ )
		{
			const SpecialPowerTemplate *power = allButtons[ i ]->getSpecialPowerTemplate();
			SpecialPowerModuleInterface *module = power ? all[ i ]->getSpecialPowerModule( power ) : NULL;
			if( power && ( module == NULL || !module->isReady() ) )
				continue;
			objs.push_back( all[ i ] );
			buttons.push_back( allButtons[ i ] );
			break;
		}
	}
	if( objs.empty() )
	{
		DEBUG_LOG(( "VOICE WORD: nothing of %s selected for %s\n", action.family.str(), action.ability.str() ));
		return FALSE;
	}

	if( type == GUI_COMMAND_DOZER_CONSTRUCT )
	{
		// building placement goes by the bar: only with the one builder selected
		const ThingTemplate *what = buttons[ 0 ]->getThingTemplate();
		if( what == NULL || TheInGameUI->getSelectCount() != 1 )
			return FALSE;
		TheInGameUI->placeBuildAvailable( what, objs[ 0 ]->getDrawable() );
		return TRUE;
	}
	if( type == GUI_COMMAND_ATTACK_MOVE )
	{
		TheMessageStream->appendMessage( GameMessage::MSG_META_TOGGLE_ATTACKMOVE );
		return TRUE;
	}
	if( type == GUI_COMMAND_GUARD || type == GUI_COMMAND_GUARD_WITHOUT_PURSUIT || type == GUI_COMMAND_GUARD_FLYING_UNITS_ONLY )
	{
		if( (Int)objs.size() != TheInGameUI->getSelectCount() )
			return FALSE;
		TheInGameUI->setGUICommand( buttons[ 0 ] );
		return TRUE;
	}
	if( BitTest( buttons[ 0 ]->getOptions(), COMMAND_OPTION_NEED_TARGET ) || type == GUI_COMMAND_COMBATDROP )
		return aimedOrder( objs, buttons );
	return orderNow( objs, buttons[ 0 ] );
}

void VoiceControls_serve( void )
{
	if( s_pendingWords.empty() )
		return;
	std::vector<PendingWord> words;
	words.swap( s_pendingWords );
	if( TheGameLogic == NULL || !TheGameLogic->isInGame() || TheInGameUI == NULL || TheMessageStream == NULL ||
			ThePlayerList == NULL || ThePlayerList->getLocalPlayer() == NULL ||
			( TheRecorder != NULL && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK ) )
		return;
	loadSettings();
	for( size_t w = 0; w < words.size(); w++ )
	{
		if( words[ w ].word >= s_settings.bindings.size() )
			continue;
		if( words[ w ].generation != 0 && (Int)words[ w ].generation != s_generation )
		{
			DEBUG_LOG(( "VOICE WORD: %u from generation %u, the settings are at %d: ignored\n", words[ w ].word,
									words[ w ].generation, s_generation ));
			continue;
		}
		const VoiceBinding& binding = s_settings.bindings[ words[ w ].word ];
		DEBUG_LOG(( "VOICE WORD: '%s' (%s), %d thing(s) to do\n", binding.words.empty() ? "" : binding.words[ 0 ].str(),
								binding.id.str(), (Int)binding.actions.size() ));
		Bool reselect = FALSE;
		for( size_t a = 0; a < binding.actions.size(); a++ )
		{
			const Bool waitsForClick = TheInGameUI->getGUICommand() != NULL;
			if( runAction( binding.actions[ a ] ) && !waitsForClick && TheInGameUI->getGUICommand() == NULL )
				reselect = TRUE;
		}
		if( reselect )
			selectionAsShown();		// the selection the player is looking at goes straight back
	}
}

//=================================================================================================
// The voice helper starts with the game (2026-11-29).
// It is VoiceHelper\VoiceCommands-vN.ps1 in the game's folder, the newest N there.  Started from here it
// has the game's own rights - the game usually runs as administrator, and Windows lets a program see the
// keys and press them in an administrator's window only if it is one too - so Windows asks nothing.  It
// gets no window, and it closes when this game closes (-GamePid).  It holds Local\ZeroHourReforgedVoiceHelper
// while it listens, which is how a game, or a second helper, sees that one is already there.
//=================================================================================================
static const char *s_helperNote = "";
static UnsignedInt s_helperStartedAt = 0;		///< GetTickCount when started from here; 0 when never

#ifdef _WIN32
static HANDLE s_helperProcess = NULL;				///< (G467) the one started from here, NULL when none was
static Bool s_helperWanted = FALSE;					///< (G470) asked for, and not switched off since
static std::mutex s_helperLock;							///< (G470) over the four above: waitForOldHelper starts one as well
static volatile LONG s_helperWaits = 0;			///< (G470) 1 while waitForOldHelper runs

/// (G467) the one started from here has gone again
static Bool voiceHelperEnded( void )
{
	return s_helperProcess != NULL && WaitForSingleObject( s_helperProcess, 0 ) == WAIT_OBJECT_0;
}

static Bool voiceHelperListens( void )
{
	HANDLE held = OpenMutexA( SYNCHRONIZE, FALSE, "Local\\ZeroHourReforgedVoiceHelper" );
	if( held != NULL )
	{
		CloseHandle( held );
		return TRUE;
	}
	// one started with other rights may refuse to be opened from here: it is there all the same
	return GetLastError() == ERROR_ACCESS_DENIED;
}

/// the newest helper started, whatever listens already; s_helperLock is held
static Bool startNewHelper( void )
{
	// the game's folder: where generals.exe is
	char exe[ MAX_PATH ];
	const DWORD length = GetModuleFileNameA( NULL, exe, MAX_PATH );
	char *slash = ( length > 0 && length < MAX_PATH ) ? strrchr( exe, '\\' ) : NULL;
	if( slash == NULL )
		return FALSE;
	*slash = 0;
	const AsciiString folder( exe );

	// the newest helper in its VoiceHelper folder
	AsciiString pattern;
	pattern.format( "%s\\VoiceHelper\\VoiceCommands-v*.ps1", folder.str() );
	Int newest = -1;
	AsciiString script;
	WIN32_FIND_DATAA found;
	HANDLE search = FindFirstFileA( pattern.str(), &found );
	if( search != INVALID_HANDLE_VALUE )
	{
		do
		{
			// "*.ps1" matches a longer ending too, through the short 8.3 names: only the exact one
			const size_t nameLength = strlen( found.cFileName );
			if( nameLength < 4 || _stricmp( found.cFileName + nameLength - 4, ".ps1" ) != 0 )
				continue;
			const Int version = atoi( found.cFileName + strlen( "VoiceCommands-v" ) );
			if( version > newest )
			{
				newest = version;
				script = found.cFileName;
			}
		} while( FindNextFileA( search, &found ) );
		FindClose( search );
	}
	if( newest < 0 )
	{
		s_helperNote = "there is no VoiceHelper\\VoiceCommands-v*.ps1 beside the game";
		DEBUG_LOG(( "VOICE HELPER: none found as %s\n", pattern.str() ));
		return FALSE;
	}

	// Windows PowerShell by its full path, the 64-bit one even from a 32-bit game (Sysnative)
	AsciiString powershell = "powershell.exe";
	char windows[ MAX_PATH ];
	const UINT windowsLength = GetWindowsDirectoryA( windows, MAX_PATH );
	if( windowsLength > 0 && windowsLength < MAX_PATH )
	{
		AsciiString native, system32;
		native.format( "%s\\Sysnative\\WindowsPowerShell\\v1.0\\powershell.exe", windows );
		system32.format( "%s\\System32\\WindowsPowerShell\\v1.0\\powershell.exe", windows );
		if( GetFileAttributesA( native.str() ) != INVALID_FILE_ATTRIBUTES )
			powershell = native;
		else if( GetFileAttributesA( system32.str() ) != INVALID_FILE_ATTRIBUTES )
			powershell = system32;
	}

	AsciiString command, workFolder;
	command.format( "\"%s\" -NoProfile -ExecutionPolicy Bypass -File \"%s\\VoiceHelper\\%s\" -GameFolder \"%s\" -GamePid %u",
									powershell.str(), folder.str(), script.str(), folder.str(), (UnsignedInt)GetCurrentProcessId() );
	workFolder.format( "%s\\VoiceHelper", folder.str() );
	STARTUPINFOA startup;
	memset( &startup, 0, sizeof( startup ) );
	startup.cb = sizeof( startup );
	PROCESS_INFORMATION process;
	memset( &process, 0, sizeof( process ) );
	std::vector<char> line( command.str(), command.str() + command.getLength() + 1 );	// CreateProcess may write in it
	if( !CreateProcessA( NULL, &line[ 0 ], NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP, NULL,
											 workFolder.str(), &startup, &process ) )
	{
		s_helperNote = "Windows would not start the voice helper (see DebugLogFile.txt)";
		DEBUG_LOG(( "VOICE HELPER: could not start %s (error %u)\n", command.str(), (UnsignedInt)GetLastError() ));
		return FALSE;
	}
	CloseHandle( process.hThread );
	if( s_helperProcess != NULL )
		CloseHandle( s_helperProcess );
	s_helperProcess = process.hProcess;
	s_helperStartedAt = GetTickCount();
	if( s_helperStartedAt == 0 )
		s_helperStartedAt = 1;
	s_helperNote = "";
	DEBUG_LOG(( "VOICE HELPER: started %s (process %u)\n", script.str(), (UnsignedInt)process.dwProcessId ));
	return TRUE;
}

/** (G470) One listens already and it is not ours.  Nearly always it belongs to a game that has just closed - the program that
	* handed a big map over to this one, or the player's last game - and it looks once a second whether that game is still there.
	* So this waits for it to go, two seconds at the most, on a thread of its own, the start of the game does not wait; then ours
	* is started.  One that is still there after that was started by hand or by a second copy of the game, and stays the only one. */
static DWORD WINAPI waitForOldHelper( LPVOID )
{
	const DWORD LONGEST_WAIT = 2000;
	const DWORD begun = GetTickCount();
	while( voiceHelperListens() && GetTickCount() - begun < LONGEST_WAIT )
		Sleep( 50 );
	if( voiceHelperListens() )
	{
		DEBUG_LOG(( "VOICE HELPER: another one goes on listening after %u ms, none started\n", (UnsignedInt)( GetTickCount() - begun ) ));
	}
	else
	{
		DEBUG_LOG(( "VOICE HELPER: the closing game's was gone after %u ms\n", (UnsignedInt)( GetTickCount() - begun ) ));
		std::lock_guard<std::mutex> lock( s_helperLock );
		if( s_helperWanted && ( s_helperProcess == NULL || voiceHelperEnded() ) )		// not switched off or started meanwhile
			startNewHelper();
	}
	InterlockedExchange( &s_helperWaits, 0 );
	return 0;
}
#endif

Bool VoiceControls_startHelper( void )
{
#ifdef _WIN32
	std::lock_guard<std::mutex> lock( s_helperLock );
	s_helperWanted = TRUE;
	if( s_helperProcess != NULL && !voiceHelperEnded() )
		return TRUE;		// ours listens, or is about to
	if( voiceHelperListens() )
	{
		s_helperNote = "";
		if( InterlockedCompareExchange( &s_helperWaits, 1, 0 ) == 0 )
		{
			HANDLE thread = CreateThread( NULL, 0, waitForOldHelper, NULL, 0, NULL );
			if( thread != NULL )
				CloseHandle( thread );
			else
				InterlockedExchange( &s_helperWaits, 0 );
		}
		return TRUE;
	}
	return startNewHelper();
#else
	return FALSE;
#endif
}

/// (G467) switched off: the helper started from here goes now, not only with the game
static void stopHelper( void )
{
#ifdef _WIN32
	std::lock_guard<std::mutex> lock( s_helperLock );
	s_helperWanted = FALSE;
	if( s_helperProcess != NULL )
	{
		TerminateProcess( s_helperProcess, 0 );
		WaitForSingleObject( s_helperProcess, 1000 );		// its Local\ name goes with it, so switching on starts a new one
		CloseHandle( s_helperProcess );
		s_helperProcess = NULL;
		DEBUG_LOG(( "VOICE HELPER: ended, the voice controls were switched off\n" ));
	}
#endif
	s_helperStartedAt = 0;
	s_helperNote = "";
}

Bool VoiceControls_switch( Bool on )
{
	s_switchedOn = on ? 1 : 0;
	const Bool written = writeSwitch( on );
	DEBUG_LOG(( "VOICE CONTROLS: the player switched them %s%s\n", on ? "on" : "off", written ? "" : "; Options.ini could not be written" ));
	if( on )
		VoiceControls_startHelper();
	else
		stopHelper();
	return written;
}

Bool VoiceControls_helperStarting( void )
{
#ifdef _WIN32
	std::lock_guard<std::mutex> lock( s_helperLock );
	return s_helperStartedAt != 0 && GetTickCount() - s_helperStartedAt < 30000 && !voiceHelperEnded();
#else
	return FALSE;
#endif
}

const char *VoiceControls_helperNote( void )
{
#ifdef _WIN32
	std::lock_guard<std::mutex> lock( s_helperLock );
	// (G467) started and gone again: it ends by itself where Windows has no English speech recognition
	if( s_helperNote[ 0 ] == 0 && voiceHelperEnded() )
		return "it closed again.  Windows' English speech recognition may be missing";
#endif
	return s_helperNote;
}
