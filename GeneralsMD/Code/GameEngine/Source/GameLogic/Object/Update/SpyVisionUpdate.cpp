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
// Modified 2025-2026 by Olcay Seygan for Zero Hour Reforged; see the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: SpyVisionUpdate.cpp /////////////////////////////////////////////////////////////////
// Author: Graham Smallwood, September 2002
// Desc:   Special Power will spy on the vision of all enemy players.  
//				Putting a SpecialPower in a behavior takes a big huge amount of code duplication and
//				has no precedent.
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Xfer.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/SpyVisionUpdate.h"
#include "GameNetwork/GameInfo.h"	// (G109f) the rules generations

/* (G109f, rules generation 20) A China Internet Center's spy vision switches every enemy unit on the map in one go - each
	 unit's look is redone for the spying player - and in a 56-AI match on Hotstepper v3 that was a 21-44 ms tick each
	 time it switched on or off: a visible stutter every half minute or so for every Internet Center.  Under rules
	 generation 20 a switch goes on, in player order, a frame at a time: each frame takes whole enemy players until
	 SPY_VISION_LOOKS_A_FRAME of their units have been redone (at least one player a frame), so a frame costs about 3 ms
	 however the armies are spread (G109g: eight players a frame still left a 10 ms frame where the first players had big
	 armies).  A late 56-AI match takes about half a second: the same units, spied by the same player, a few frames apart. */
static const Int SPY_VISION_LOOKS_A_FRAME = 600;

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
SpyVisionUpdate::SpyVisionUpdate( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	m_deactivateFrame = 0;
	setWakeFrame(getObject(), UPDATE_SLEEP_FOREVER);
	m_currentlyActive = FALSE;
	m_resetTimersNextUpdate = FALSE;
	m_disabledUntilFrame = 0;
	m_appliedMask = 0;			// (G109f)
	m_appliedBy = -1;
	m_staggerPending = FALSE;
	m_staggerResumeFrame = 0;
	m_loadedBeforeStagger = FALSE;
}

//-------------------------------------------------------------------------------------------------
Bool SpyVisionUpdate::staggers( void ) const
{
	return TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G109;
}

//-------------------------------------------------------------------------------------------------
void SpyVisionUpdate::wakeForStagger( UnsignedInt resumeFrame )
{
	m_staggerResumeFrame = resumeFrame;
	setWakeFrame( getObject(), UPDATE_SLEEP( 1 ) );
}

//-------------------------------------------------------------------------------------------------
Bool SpyVisionUpdate::stepActivation( Player *spy, Int looks )
{
	const SpyVisionUpdateModuleData *data = getSpyVisionUpdateModuleData();
	if( ThePlayerList == NULL )
		return FALSE;
	Int done = 0;					// (G109g) units redone this step
	Bool anyPlayer = FALSE;	// at least one player a step, however big
	const Int count = ThePlayerList->getPlayerCount();
	if( m_currentlyActive )
	{
		if( spy == NULL )
			return FALSE;
		for( Int i = 0; i < count; ++i )
		{
			Player *player = ThePlayerList->getNthPlayer( i );
			const PlayerMaskType bit = player->getPlayerMask();
			if( ( m_appliedMask & bit ) != 0 || spy->getRelationship( player->getDefaultTeam() ) != ENEMIES )
				continue;
			if( anyPlayer && done >= looks )
				return TRUE;
			Int touched = 0;
			player->setUnitsVisionSpied( TRUE, data->m_spyOnKindof, spy->getPlayerIndex(), &touched );
			m_appliedMask |= bit;
			m_appliedBy = spy->getPlayerIndex();
			done += touched;
			anyPlayer = TRUE;
		}
		return FALSE;
	}
	for( Int i = 0; i < count; ++i )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		const PlayerMaskType bit = player->getPlayerMask();
		if( ( m_appliedMask & bit ) == 0 )
			continue;
		if( anyPlayer && done >= looks )
			return TRUE;
		Int touched = 0;
		player->setUnitsVisionSpied( FALSE, data->m_spyOnKindof, m_appliedBy, &touched );
		m_appliedMask &= ~bit;
		done += touched;
		anyPlayer = TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
SpyVisionUpdate::~SpyVisionUpdate( void )
{
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void SpyVisionUpdate::activateSpyVision( UnsignedInt duration )
{
	UnsignedInt now = TheGameLogic->getFrame();
	if( duration == 0 )
		m_deactivateFrame = UINT_MAX;
	else
		m_deactivateFrame = now + duration;

	doActivationWork( getObject()->getControllingPlayer(), TRUE );

	if( duration == 0 )
		setWakeFrame(getObject(), UPDATE_SLEEP_FOREVER);
	else
		setWakeFrame( getObject(), UPDATE_SLEEP(duration) );
	if( m_staggerPending )		// (G109f) the rest of the switch first
		wakeForStagger( duration == 0 ? UINT_MAX : now + duration );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void SpyVisionUpdate::setDisabledUntilFrame( UnsignedInt frame )
{
	UnsignedInt now = TheGameLogic->getFrame();
	if( frame > now )
	{
		//Turn off the spy vision now since we are disabled
		if( m_currentlyActive )
		{
			doActivationWork( getObject()->getControllingPlayer(), FALSE );
		}

		//When should we wake up?
		m_disabledUntilFrame = frame;

		//Mark it so we can turn it on again on next update.
		m_resetTimersNextUpdate = TRUE;

		//Now sleep until the disabled has expired. If it's expired again when we come back due to another
		//sabotage or something else... we'll do the same thing over again.
		setWakeFrame( getObject(), (UpdateSleepTime)(m_disabledUntilFrame - now) );
		if( m_staggerPending )		// (G109f) the rest of the switch first
			wakeForStagger( m_disabledUntilFrame );
	}
	else
	{
		// Else it is a wakeup message.  Update does the turning on.
		m_disabledUntilFrame = now;
		m_resetTimersNextUpdate = TRUE;
		setWakeFrame(getObject(), UPDATE_SLEEP_NONE);
	}
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void SpyVisionUpdate::onCapture( Player *oldOwner, Player *newOwner ) 
{ 
	if( m_currentlyActive )
	{
		// If on, flick the switch real fast to get everything to update for the new owner
		doActivationWork( oldOwner, FALSE, TRUE );
		doActivationWork( newOwner, TRUE, TRUE );
	}
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void SpyVisionUpdate::onDisabledEdge( Bool nowDisabled )
{
	if( nowDisabled )
		setDisabledUntilFrame(UINT_MAX);
	else
		setDisabledUntilFrame(0);
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
UpdateSleepTime SpyVisionUpdate::update( void )
{
	// (G109f) a switch under way goes on a few players a frame; then the timers' own wake again
	const UnsignedInt nowFrame = TheGameLogic->getFrame();
	if( m_staggerPending )
	{
		m_staggerPending = stepActivation( getObject()->getControllingPlayer(), SPY_VISION_LOOKS_A_FRAME );
		if( m_staggerPending )
			return UPDATE_SLEEP( 1 );
		if( m_staggerResumeFrame == UINT_MAX )
			return UPDATE_SLEEP_FOREVER;
		if( m_staggerResumeFrame > nowFrame )
			return UPDATE_SLEEP( m_staggerResumeFrame - nowFrame );
	}
	const UpdateSleepTime sleep = updateTimers();
	if( m_staggerPending )
	{
		m_staggerResumeFrame = ( sleep >= UPDATE_SLEEP_FOREVER ) ? UINT_MAX : nowFrame + (UnsignedInt)sleep;
		return UPDATE_SLEEP( 1 );
	}
	return sleep;
}

//-------------------------------------------------------------------------------------------------
UpdateSleepTime SpyVisionUpdate::updateTimers( void )
{
	const SpyVisionUpdateModuleData *data = getSpyVisionUpdateModuleData();
	UnsignedInt now = TheGameLogic->getFrame();

	//Once disable has complete and we are waking up from it, then reset the interval so
	//it has to wait before going on again. If it doesn't have an interval, we turn it on
	//immediately, but only for self powered objects. 
	if( m_resetTimersNextUpdate )
	{
		m_resetTimersNextUpdate = FALSE;
		
		if( data->m_selfPowered )
		{
			if( data->m_selfPoweredInterval == 0 )
			{
				//It's an always on self-powered special. So turn it back on now.
				doActivationWork( getObject()->getControllingPlayer(), TRUE );
				return UPDATE_SLEEP( UPDATE_SLEEP_FOREVER );
			}
			else
			{
				//Reset the interval timer via sleeping (so we have to wait a longer time before going on)
				return UPDATE_SLEEP( data->m_selfPoweredInterval );
			}
		}
	}

	if( m_currentlyActive && (m_deactivateFrame <= TheGameLogic->getFrame()) )
	{
		// Turn off SpyVision.
		doActivationWork( getObject()->getControllingPlayer(), FALSE );

		m_deactivateFrame = 0;
	}
	else if( !m_currentlyActive && data->m_selfPowered )
	{
		doActivationWork( getObject()->getControllingPlayer(), TRUE );
		if( data->m_selfPoweredDuration == 0 )
			m_deactivateFrame = UINT_MAX;
		else
			m_deactivateFrame = now + data->m_selfPoweredDuration;
	}

	if( data->m_selfPowered )
	{
		if( m_currentlyActive )
			return UPDATE_SLEEP(data->m_selfPoweredDuration);
		else
			return UPDATE_SLEEP(data->m_selfPoweredInterval);
	}

	return UPDATE_SLEEP_FOREVER;
}

//-------------------------------------------------------------------------------------------------
void SpyVisionUpdate::doActivationWork( Player *playerToSetFor, Bool setting, Bool immediate )
{
	const SpyVisionUpdateModuleData *data = getSpyVisionUpdateModuleData();
	if( playerToSetFor == NULL  ||  ThePlayerList == NULL )
		return;

	// (G109f) rules generation 20: toward the new setting a few players a frame (update), or all at once when asked
	if( staggers() )
	{
		if( setting == m_currentlyActive && !m_staggerPending )
			return;
		m_currentlyActive = setting;
		if( immediate )
		{
			while( stepActivation( playerToSetFor, 1 << 30 ) )
				;
			m_staggerPending = FALSE;
			return;
		}
		m_staggerPending = stepActivation( playerToSetFor, SPY_VISION_LOOKS_A_FRAME );
		return;
	}

	// setVisionSpied is reference counted: switching on twice (a power fired while it is already
	// on) and off once left the enemy spied for good
	if( setting == m_currentlyActive )
		return;

	for (Int i=0; i < ThePlayerList->getPlayerCount(); ++i)
	{
		Player *player = ThePlayerList->getNthPlayer(i);
		if( playerToSetFor->getRelationship(player->getDefaultTeam()) == ENEMIES )
		{
			player->setUnitsVisionSpied( setting, data->m_spyOnKindof, playerToSetFor->getPlayerIndex() );
		}
	}

	m_currentlyActive = setting;
}

//-------------------------------------------------------------------------------------------------
void SpyVisionUpdate::onDelete( void )
{
	// (G109f) every player still spied goes back at once, a switch on or off under way or not
	if( staggers() )
	{
		if( m_appliedMask != 0 )
		{
			m_currentlyActive = FALSE;
			while( stepActivation( NULL, 1 << 30 ) )
				;
		}
		m_staggerPending = FALSE;
		return;
	}
	// If I was left on at the time of death, then turn me off.
	if( m_currentlyActive )
	{
		doActivationWork( getObject()->getControllingPlayer(), FALSE );
	}
} 

// ------------------------------------------------------------------------------------------------
void SpyVisionUpdate::upgradeImplementation()
{
	const SpyVisionUpdateModuleData *data = getSpyVisionUpdateModuleData();
	if( data->m_needsUpgrade && !isAlreadyUpgraded() )
	{
		activateSpyVision(data->m_selfPoweredDuration);// If zero, will turn on permanently.  And it does the wake up setting
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void SpyVisionUpdate::crc( Xfer *xfer )
{

	// extend base class
	UpdateModule::crc( xfer );

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void SpyVisionUpdate::xfer( Xfer *xfer )
{

	// version
	XferVersion currentVersion = 3;		// 3: (G109f) the players spied, and a switch under way
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	// deactivate frame
	xfer->xferUnsignedInt( &m_deactivateFrame );

	xfer->xferBool( &m_currentlyActive );

	if( version >= 2 )
	{
		xfer->xferBool( &m_resetTimersNextUpdate );
		xfer->xferUnsignedInt( &m_disabledUntilFrame );
	}

	if( version >= 3 )
	{
		XferPlayerMask( xfer, &m_appliedMask );
		xfer->xferInt( &m_appliedBy );
		xfer->xferBool( &m_staggerPending );
		xfer->xferUnsignedInt( &m_staggerResumeFrame );
	}
	else if( xfer->getXferMode() == XFER_LOAD )
	{
		m_appliedMask = 0;
		m_appliedBy = -1;
		m_staggerPending = FALSE;
		m_staggerResumeFrame = 0;
		m_loadedBeforeStagger = TRUE;		// who is spied is worked out once the players are back (loadPostProcess)
	}

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void SpyVisionUpdate::loadPostProcess( void )
{

	// extend base class
	UpdateModule::loadPostProcess();

	/* (G109f) a save from before version 3 that has the vision on: EA's switch spied every enemy of the owner at once, so
		 those are the players to unspy when it switches off under rules generation 20 */
	if( m_loadedBeforeStagger )
	{
		m_loadedBeforeStagger = FALSE;
		Player *owner = getObject() ? getObject()->getControllingPlayer() : NULL;
		if( m_currentlyActive && owner != NULL && ThePlayerList != NULL )
		{
			for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
			{
				Player *player = ThePlayerList->getNthPlayer( i );
				if( owner->getRelationship( player->getDefaultTeam() ) == ENEMIES )
					m_appliedMask |= player->getPlayerMask();
			}
			m_appliedBy = owner->getPlayerIndex();
		}
	}

}  // end loadPostProcess
