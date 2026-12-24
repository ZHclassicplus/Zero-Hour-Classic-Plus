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
// Modified 2026 by Olcay Seygan for Zero Hour Reforged; see the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: CommandStore.cpp /////////////////////////////////////////////////////////////////////////
// Desc:   The CommandButton and CommandSet lists, moved out of ControlBar (LOGIC-THREAD.md phase 2,
//         M2) so the tick finds its buttons and sets without asking the client.
////////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/CommandStore.h"
#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/INI.h"
#include "GameClient/ControlBar.h"

#include <mutex>
#include <string>
#include <unordered_map>

CommandStore *TheCommandStore = NULL;

//-------------------------------------------------------------------------------------------------
struct CommandStore::NameIndex
{
	std::unordered_map< std::string, CommandSet * > sets;
	std::unordered_map< std::string, CommandButton * > buttons;
};

//-------------------------------------------------------------------------------------------------
CommandStore::CommandStore( void ) :
	m_commandButtons( NULL ),
	m_commandSets( NULL ),
	m_index( NULL )
{
}

//-------------------------------------------------------------------------------------------------
/** (G170) the first of a name in the list is the one the walk down the list found */
const CommandStore::NameIndex &CommandStore::index( void )
{
	NameIndex *made = m_index.load( std::memory_order_acquire );
	if( made == NULL )
	{
		static std::mutex s_making;
		std::lock_guard< std::mutex > lock( s_making );
		made = m_index.load( std::memory_order_acquire );
		if( made == NULL )
		{
			made = new NameIndex;
			for( CommandSet *set = m_commandSets; set; set = set->friend_getNext() )
				made->sets.insert( std::make_pair( std::string( set->getName().str() ), set ) );
			for( CommandButton *button = m_commandButtons; button; button = button->friend_getNext() )
				made->buttons.insert( std::make_pair( std::string( button->getName().str() ), button ) );
			m_index.store( made, std::memory_order_release );
		}
	}
	return *made;
}

/** nobody else is asking: the store's lists change while the game or a map loads, or is put away */
void CommandStore::dropIndex( void )
{
	delete m_index.exchange( NULL );
}

//-------------------------------------------------------------------------------------------------
CommandStore::~CommandStore( void )
{
	dropIndex();
	while( m_commandSets )
	{
		CommandSet *set = m_commandSets->friend_getNext();
		m_commandSets->deleteInstance();
		m_commandSets = set;
	}

	while( m_commandButtons )
	{
		CommandButton *button = m_commandButtons->friend_getNext();
		m_commandButtons->deleteInstance();
		m_commandButtons = button;
	}
}

//-------------------------------------------------------------------------------------------------
/** The same files in the same order ControlBar::init read them.  The INI CRC takes them at the end
	of GameEngine::init, not here. */
//-------------------------------------------------------------------------------------------------
void CommandStore::init( void )
{
	INI ini;
	ini.load( AsciiString( "Data\\INI\\Default\\CommandButton.ini" ), INI_LOAD_OVERWRITE, NULL );
	ini.load( AsciiString( "Data\\INI\\CommandButton.ini" ), INI_LOAD_OVERWRITE, NULL );
	ini.load( AsciiString( "Data\\INI\\CommandSet.ini" ), INI_LOAD_OVERWRITE, NULL );

	// the fork's corrections to EA's buttons and sets, edited in place
	ini.load( OwnDataFile( "CommandSet" ), INI_LOAD_MULTIFILE, NULL );

	Int buttons = 0;
	for( const CommandButton *b = m_commandButtons; b; b = b->getNext() )
		++buttons;
	Int sets = 0;
	for( CommandSet *s = m_commandSets; s; s = s->friend_getNext() )
		++sets;
	DEBUG_LOG(( "CommandStore: %d command buttons, %d command sets\n", buttons, sets ));
}

//-------------------------------------------------------------------------------------------------
/** Remove the overrides a map.ini or solo.ini added. */
//-------------------------------------------------------------------------------------------------
void CommandStore::reset( void )
{
	dropIndex();		// (G170)
	CommandSet *set = m_commandSets;
	while( set )
	{
		CommandSet *nextSet = set->friend_getNext();
		Bool possibleAdjustment = ( set == m_commandSets );
		Overridable *stillValid = set->deleteOverrides();
		if( stillValid == NULL && possibleAdjustment )
			m_commandSets = nextSet;
		set = nextSet;
	}

	CommandButton *button = m_commandButtons;
	while( button )
	{
		CommandButton *nextButton = button->friend_getNext();
		Bool possibleAdjustment = ( button == m_commandButtons );
		Overridable *stillValid = button->deleteOverrides();
		if( stillValid == NULL && possibleAdjustment )
			m_commandButtons = nextButton;
		button = nextButton;
	}
}

//-------------------------------------------------------------------------------------------------
/** Find a command button of the given name if present */
//-------------------------------------------------------------------------------------------------
CommandButton *CommandStore::findNonConstCommandButton( const AsciiString& name )
{
	const NameIndex &known = index();		// (G170)
	const std::unordered_map< std::string, CommandButton * >::const_iterator it = known.buttons.find( name.str() );
	if( it == known.buttons.end() )
		return NULL;  // not found
	return const_cast<CommandButton*>((const CommandButton*)it->second->getFinalOverride());
}

//-------------------------------------------------------------------------------------------------
/** Find existing command set by name */
//-------------------------------------------------------------------------------------------------
CommandSet* CommandStore::findNonConstCommandSet( const AsciiString& name )
{
	const NameIndex &known = index();		// (G170)
	const std::unordered_map< std::string, CommandSet * >::const_iterator it = known.sets.find( name.str() );
	return it != known.sets.end() ? it->second : NULL;		// NULL: set not found
}

//-------------------------------------------------------------------------------------------------
const CommandButton *CommandStore::findCommandButton( const AsciiString& name )
{
	CommandButton *btn = findNonConstCommandButton( name );
	if( btn )
		btn = (CommandButton *)btn->friend_getFinalOverride();
	return btn;
}

//-------------------------------------------------------------------------------------------------
const CommandSet *CommandStore::findCommandSet( const AsciiString& name )
{
	CommandSet *set = findNonConstCommandSet( name );
	if( set )
		set = (CommandSet*)set->friend_getFinalOverride();
	return set;
}

//-------------------------------------------------------------------------------------------------
/** Allocate a new command button, assign name, and tie to list */
//-------------------------------------------------------------------------------------------------
CommandButton *CommandStore::newCommandButton( const AsciiString& name )
{
	CommandButton *newButton = newInstance(CommandButton);
	newButton->setName(name);
	newButton->friend_addToList(&m_commandButtons);
	if( NameIndex *made = m_index.load() )
		made->buttons[ name.str() ] = newButton;		// (G170) it heads the list
	return newButton;
}

//-------------------------------------------------------------------------------------------------
CommandButton *CommandStore::newCommandButtonOverride( CommandButton *buttonToOverride )
{
	if (!buttonToOverride) {
		return NULL;
	}

	CommandButton *newOverride = newInstance(CommandButton);
	*newOverride = *buttonToOverride;
	newOverride->markAsOverride();
	buttonToOverride->setNextOverride(newOverride);
	return newOverride;
}

//-------------------------------------------------------------------------------------------------
/** Allocate a new command set, link to list, initialize to default, and return it */
//-------------------------------------------------------------------------------------------------
CommandSet *CommandStore::newCommandSet( const AsciiString& name )
{
	CommandSet* set = newInstance(CommandSet)(name);
	set->friend_addToList(&m_commandSets);
	if( NameIndex *made = m_index.load() )
		made->sets[ name.str() ] = set;		// (G170) it heads the list
	return set;
}

//-------------------------------------------------------------------------------------------------
/** Create an overridden command set. */
//-------------------------------------------------------------------------------------------------
CommandSet *CommandStore::newCommandSetOverride( CommandSet *setToOverride )
{
	if (!setToOverride) {
		return NULL;
	}

	/* Hang the override off the end of the chain.  findNonConstCommandSet hands back the base set (the
		 button lookup hands back the final override), so a set map.ini and solo.ini both edit, or one
		 file edits twice, copied the base, next-override pointer and all, and hung the copy off the
		 base: the chain ran base, second, first, the final override was the first edit and the second
		 never showed. */
	setToOverride = (CommandSet *)setToOverride->friend_getFinalOverride();

	CommandSet* set = newInstance(CommandSet)(setToOverride->getName());

	// it's an override; DON'T add it to the main list.
	// !!! DO NOT DO THIS !!! -- > set->friend_addToList(&m_commandSets); <-- !!! DO NOT DO THIS !!!

	*set = *setToOverride;
	set->markAsOverride();

	setToOverride->setNextOverride(set);

	return set;
}

//-------------------------------------------------------------------------------------------------
/** Parse a command set */
//-------------------------------------------------------------------------------------------------
/*static*/ void CommandStore::parseCommandSetDefinition( INI *ini )
{
	AsciiString name;
	CommandSet *commandSet;

	// read the name
	const char* c = ini->getNextToken();
	name.set( c );

	// find existing item if present
	commandSet = TheCommandStore->findNonConstCommandSet( name );
	if( commandSet == NULL )
	{

		// allocate a new item
		commandSet = TheCommandStore->newCommandSet( name );
		if (ini->getLoadType() == INI_LOAD_CREATE_OVERRIDES) {
			commandSet->markAsOverride();
		}
	}  // end if
	else if( ini->getLoadType() == INI_LOAD_MULTIFILE )
	{
		// a patch file's set replaces the set whole, in place, so every pointer to it stays good
		commandSet->friend_clearCommands();
	}
	else if( ini->getLoadType() != INI_LOAD_CREATE_OVERRIDES )
	{
		//Holy crap, this sucks to debug!!!
		//If you have two different command sets, the previous
		//code would simply allow you to define multiple command set
		//with the same name, and just nuke the old button with the new one.
		//So, I (KM) have added this assert to notify in case of two same-name
		//command set.
		DEBUG_CRASH(( "[LINE: %d in '%s'] Duplicate commandset %s found!", ini->getLineNum(), ini->getFilename().str(), name.str() ));
		throw INI_INVALID_DATA;

		//@todo SUPPORT OVERRIDES -- JM
	} else {
		commandSet = TheCommandStore->newCommandSetOverride(commandSet);
	}

	// sanity
	DEBUG_ASSERTCRASH( commandSet, ("parseCommandSetDefinition: Unable to allocate set '%s'\n", name.str()) );

	// parse the ini definition
	ini->initFromINI( commandSet, commandSet->friend_getFieldParse() );

}  // end parseCommandSetDefinition
