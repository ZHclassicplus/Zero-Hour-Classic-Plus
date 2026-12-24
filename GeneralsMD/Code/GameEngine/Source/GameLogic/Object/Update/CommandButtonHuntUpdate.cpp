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
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: CommandButtonHuntUpdate.cpp //////////////////////////////////////////////////////////////////////////
// Author: John Ahlquist, Sept. 2002
// Desc:   Update module to handle "Hunting" using a special power.  If the unit is idle, and the 
// power is not active, it targets a new unit with the power.	 Note that this is an update rather than
// an AI state because many of the special abilities use the ai to perform portions of the special 
// ability.
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/ActionManager.h"
#include "Common/Player.h"
#include "Common/RandomValue.h"
#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/Object.h"
#include "GameLogic/ObjectIter.h"
#include "GameLogic/Module/CommandButtonHuntUpdate.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/CollideModule.h"
#include "GameLogic/Module/SpecialAbilityUpdate.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/ScriptEngine.h"
#include "Platform/MsvcFloatCasts.h"
#include "Lib/Clock.h"	// (G89b) SLOW HUNT
#include "GameNetwork/GameInfo.h"	// (G109) the rules generations

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
CommandButtonHuntUpdateModuleData::CommandButtonHuntUpdateModuleData()
{
	m_scanFrames				= LOGICFRAMES_PER_SECOND;
	m_scanRange					= 9999.0f;
}

//-------------------------------------------------------------------------------------------------
/*static*/ void CommandButtonHuntUpdateModuleData::buildFieldParse(MultiIniFieldParse& p)
{
	ModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] = 
	{
		{ "ScanRate",							INI::parseDurationUnsignedInt,	NULL, offsetof( CommandButtonHuntUpdateModuleData, m_scanFrames ) },
		{ "ScanRange",						INI::parseReal,									NULL, offsetof( CommandButtonHuntUpdateModuleData, m_scanRange ) },
		{ 0, 0, 0, 0 }
	};
	p.add(dataFieldParse);
}

//-------------------------------------------------------------------------------------------------
CommandButtonHuntUpdate::CommandButtonHuntUpdate( Thing *thing, const ModuleData* moduleData ) : 
UpdateModule( thing, moduleData ),
m_commandButton(NULL)
{
	setWakeFrame(getObject(), UPDATE_SLEEP_FOREVER);
	m_commandButtonName = AsciiString::TheEmptyString;
} 

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
CommandButtonHuntUpdate::~CommandButtonHuntUpdate( void )
{

}


//-------------------------------------------------------------------------------------------------
void CommandButtonHuntUpdate::onObjectCreated()
{
	
}

//-------------------------------------------------------------------------------------------------
void CommandButtonHuntUpdate::setCommandButton(const AsciiString& buttonName)
{
	Object *obj = getObject();
	m_commandButtonName = buttonName;	
	m_commandButton = NULL;
	const CommandSet *commandSet = TheCommandStore->findCommandSet( obj->getCommandSetString() );
	if( commandSet )
	{
		for( Int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
		{
			//Get the command button.
			m_commandButton = commandSet->getCommandButton(i);

			if( m_commandButton )
			{
				if( !m_commandButton->getName().isEmpty() )
				{
					if( m_commandButton->getName() == m_commandButtonName )
					{
						break;
					}
				}
			}
			m_commandButton = NULL;
		}
	}
	if (m_commandButton==NULL) {
		return;
	}
	AIUpdateInterface *ai = obj->getAI();
	if (ai==NULL ) return;

	// Stop whatever we're doing.
	ai->aiIdle(CMD_FROM_AI);
	update();
	setWakeFrame(obj, UPDATE_SLEEP_NONE); // wake up.
}

//-------------------------------------------------------------------------------------------------
/** The update callback. */
//-------------------------------------------------------------------------------------------------
UpdateSleepTime CommandButtonHuntUpdate::update()
{	

	Object *obj = getObject();

	AIUpdateInterface *ai = obj->getAI();
	if (ai==NULL || m_commandButton==NULL) return UPDATE_SLEEP_FOREVER;

	if (ai->getLastCommandSource() != CMD_FROM_AI) {
		// If a script or the player (in this case should only be script, but either way)
		// we quit hunting.
		m_commandButton = NULL;
		m_commandButtonName.clear();
		return UPDATE_SLEEP_FOREVER;
	}

	switch( m_commandButton->getCommandType() )
	{
		case GUI_COMMAND_SPECIAL_POWER:
			return huntSpecialPower(ai);
		case GUI_COMMAND_SWITCH_WEAPON:
		case GUI_COMMAND_FIRE_WEAPON:
			return huntWeapon(ai);
		case GUICOMMANDMODE_HIJACK_VEHICLE:
		case GUICOMMANDMODE_CONVERT_TO_CARBOMB:
		case GUICOMMANDMODE_SABOTAGE_BUILDING:
			return huntEnter( ai );
		default:
			return UPDATE_SLEEP_FOREVER;
	}
	return UPDATE_SLEEP_FOREVER;
}

//-------------------------------------------------------------------------------------------------
/** Do a special power weapon. */
//-------------------------------------------------------------------------------------------------
UpdateSleepTime CommandButtonHuntUpdate::huntWeapon(AIUpdateInterface *ai)
{
	Object *obj = getObject();

	if(  ai->isIdle() )
	{
		ai->aiHunt(CMD_FROM_AI);
	}
	WeaponSlotType weaponSlot = m_commandButton->getWeaponSlot();
	// lock it just till the weapon is empty or the attack is "done"
	obj->setWeaponLock( weaponSlot, LOCKED_TEMPORARILY );
	return UPDATE_SLEEP_NONE;
}

//-------------------------------------------------------------------------------------------------
/** Do a special power hunt. */
//-------------------------------------------------------------------------------------------------
UpdateSleepTime CommandButtonHuntUpdate::huntSpecialPower(AIUpdateInterface *ai)
{
	Object *obj = getObject();
	const CommandButtonHuntUpdateModuleData *data = getCommandButtonHuntUpdateModuleData();
	if(  !ai->isIdle() )
	{
		return UPDATE_SLEEP(data->m_scanFrames);
	}
	const SpecialPowerTemplate *spTemplate = m_commandButton->getSpecialPowerTemplate();
	if( spTemplate )
	{
		SpecialAbilityUpdate* spUpdate = obj->findSpecialAbilityUpdate( spTemplate->getSpecialPowerType() );
		if (spUpdate == NULL) return UPDATE_SLEEP_FOREVER;
		if (spUpdate->isActive()) {
			return UPDATE_SLEEP(data->m_scanFrames);
		}
	}
	//Periodic scanning (expensive)
	Object *victim = scanClosestTarget();
	if(victim)
	{
		obj->doCommandButtonAtObject( m_commandButton, victim, CMD_FROM_AI );
	}
	return UPDATE_SLEEP(data->m_scanFrames);
}

//-------------------------------------------------------------------------------------------------
/** Do an enter hunt (sabotage, convert to carbomb, hijack). */
//-------------------------------------------------------------------------------------------------
UpdateSleepTime CommandButtonHuntUpdate::huntEnter( AIUpdateInterface *ai )
{
	Object *obj = getObject();
	const CommandButtonHuntUpdateModuleData *data = getCommandButtonHuntUpdateModuleData();
	if( !ai->isIdle() )
	{
		return UPDATE_SLEEP( data->m_scanFrames );
	}

	//Periodic scanning (expensive)
	Object *victim = scanClosestTarget();
	if( victim )
	{
		obj->doCommandButtonAtObject( m_commandButton, victim, CMD_FROM_AI );
	}
	return UPDATE_SLEEP( data->m_scanFrames );
}

//-------------------------------------------------------------------------------------------------
Object* CommandButtonHuntUpdate::scanClosestTarget(void)
{
	const CommandButtonHuntUpdateModuleData *data = getCommandButtonHuntUpdateModuleData();
	Object *me = getObject();

	PartitionFilterAlive aliveFilter;

	// only consider enemies (unless it's convert to carbomb).
	PartitionFilterRelationship::RelationshipAllowTypes relationship = PartitionFilterRelationship::ALLOW_ENEMIES;
	
	Bool isEnter = FALSE;
	switch( m_commandButton->getCommandType() )
	{
		case GUICOMMANDMODE_CONVERT_TO_CARBOMB:
			relationship = PartitionFilterRelationship::ALLOW_NEUTRAL; //Only neutrals.
			isEnter = TRUE;
			break;
		case GUICOMMANDMODE_HIJACK_VEHICLE:
		case GUICOMMANDMODE_SABOTAGE_BUILDING:
			isEnter = TRUE;
			break;
	}

	PartitionFilterSameMapStatus filterMapStatus(getObject());
	PartitionFilterRelationship	filterTeam(me, relationship );
	PartitionFilterStealthedAndUndetected filterStealthed( me, FALSE );
	
	PartitionFilter *filters[6];		// (G109) room for the buildings-only filter
	filters[0] = &aliveFilter;
	filters[1] = &filterMapStatus;
	filters[2] = &filterStealthed;
	filters[3] = &filterTeam;
	filters[4] = NULL;

	Bool isBlackLotusVehicleHack = FALSE;
	Bool isCaptureBuilding = FALSE;
	Bool isPlaceExplosive = FALSE;
 	const SpecialPowerTemplate *spTemplate = m_commandButton->getSpecialPowerTemplate();
	if( !isEnter )
	{
		if( !spTemplate ) 
			return NULL;  // isn't going to happen.
		isBlackLotusVehicleHack = 	(spTemplate->getSpecialPowerType() == SPECIAL_BLACKLOTUS_DISABLE_VEHICLE_HACK);
		isCaptureBuilding = 	(spTemplate->getSpecialPowerType() == SPECIAL_INFANTRY_CAPTURE_BUILDING);
		if (isCaptureBuilding)
		{
			filters[3] = NULL;  // It's ok (in fact necessary for oil derricks) to capture special buildings.
		}
		// outside the capture test: inside it the power type is always capture, so these never set
		if (spTemplate->getSpecialPowerType() == SPECIAL_TIMED_CHARGES)
			isPlaceExplosive = true;
		if (spTemplate->getSpecialPowerType() == SPECIAL_TANKHUNTER_TNT_ATTACK)
			isPlaceExplosive = true;

		/* (G109) canDoSpecialPowerAtObject turns every target down, before its shroud test or anything else that writes,
			 when the unit does not have the power or the power is not ready yet - so then no target can come out of the scan
			 and nothing it would touch changes: the whole gather of the area (thousands of objects late in a big match,
			 sorted near to far) is skipped.  The same NULL as before, in every rules generation. */
		if( !me->hasSpecialPower( spTemplate->getSpecialPowerType() ) )
			return NULL;
		const SpecialPowerModuleInterface *readyMod = me->getSpecialPowerModule( spTemplate );
		if( readyMod == NULL || readyMod->getPercentReady() < 1.0f )
			return NULL;
	}

	/* (G109, rules generation 20) Only a building can be captured (ActionManager::canCaptureBuilding), but the capture
		 hunt gathered every living object in range - some 3,000 late in a 56-AI match on Hotstepper, a millisecond or more
		 a scan, with nothing to capture in most of them - and asked each one's shroud status on the way (the test that
		 marks a target seen).  It gathers the buildings only now: the same target comes out, the units in range are no
		 longer asked. */
	PartitionFilterAcceptByKindOf filterStructures( MAKE_KINDOF_MASK( KINDOF_STRUCTURE ), KINDOFMASK_NONE );
	const Bool capturesBuildings = isCaptureBuilding ||
		( spTemplate != NULL && spTemplate->getSpecialPowerType() == SPECIAL_BLACKLOTUS_CAPTURE_BUILDING );		// Black Lotus's hack the same
	/* (G115g, rules generation 28) A booby trap goes on a building only (ActionManager::canDoSpecialPowerAtObject), and
		 a Rebel's booby-trap hunt gathered every living enemy in range: some 3,800 late in a 56-AI match on Hotstepper,
		 1-2 ms a scan and about 2,000 such scans in 20 minutes.  It gathers the buildings only now, as the capture hunts. */
	const Bool trapsBuildings = spTemplate != NULL && spTemplate->getSpecialPowerType() == SPECIAL_BOOBY_TRAP &&
		TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G115G;
	if( ( capturesBuildings && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G109 ) || trapsBuildings )
	{
		Int at = 0;
		while( filters[ at ] != NULL )
			++at;
		filters[ at ] = &filterStructures;
		filters[ at + 1 ] = NULL;
	}

#ifdef DEBUG_LOGGING
	// (G89b) a scan of a millisecond or more is logged as SLOW HUNT: who, with what, and what it went through
	Int64 scanStart = Clock_Ticks();
	Int scanCandidates = 0, scanValid = 0, scanMineQueries = 0;
#endif
	ObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( me->getPosition(), data->m_scanRange, 
		FROM_CENTER_2D, filters, ITER_SORTED_NEAR_TO_FAR );
	MemoryPoolObjectHolder hold(iter);
#ifdef DEBUG_LOGGING
	const Int64 scanGathered = Clock_Ticks();
#endif

	Object *bestTarget = NULL;
	Int			effectivePriority=0;
	Int			actualPriority=0;
	const AttackPriorityInfo *info=NULL;
	if (me->getAI()) {
		info = me->getAI()->getAttackInfo();
	}

	SpecialPowerModuleInterface *mod = me->getSpecialPowerModule( spTemplate );
	if( mod )
	{
		for( Object *other = iter->first(); other; other = iter->next() )
		{
#ifdef DEBUG_LOGGING
			++scanCandidates;
#endif
			if (other->isDisabled() && isBlackLotusVehicleHack) {
				// The hack disables the vehicle, so we don't want to do it again.
				continue;
			}	
			if (isCaptureBuilding) {
				if (me->getControllingPlayer() == other->getControllingPlayer()) {
					continue; // no need to capture our own buildings.
				}
				if (me->getRelationship(other) == ALLIES) {
					continue; // It's not polite to capture allies buildings.
				}
			}
			if( TheActionManager->canDoSpecialPowerAtObject( me, other, CMD_FROM_AI, spTemplate, 0 ) )
			{
				/* (G89b, 2026-12-19: a 56-AI match spent 5.8 ms of every other tick in one script action, a team's
					 hunt with a command button: 26.7 s of the 30 s its sequential scripts took.)  A demolition hunter looked
					 for its own mines round every target it could reach - a partition query each, thousands of them a scan
					 late in a big match - before it knew whether the target could beat the best one so far.  The priority
					 is worked out first now and the query asked only of a target that could win: the same target comes out
					 (a target that cannot win changes nothing whether its query finds a mine or not, and the query writes
					 nothing the game keeps).  canDoSpecialPowerAtObject is still asked of every one, in the same order:
					 its shroud test fills the target's shroud status, which marks it seen and keeps or frees its ghost. */
#ifdef DEBUG_LOGGING
				++scanValid;
#endif
				Real distSqr = ThePartitionManager->getDistanceSquared(me, other, FROM_BOUNDINGSPHERE_2D);
				Real dist = sqrt(distSqr);
				Int curPriority = data->m_scanRange - dist;
				if (info) curPriority = info->getPriority(other->getTemplate());
				if (curPriority == 0) 
					continue; // don't attack 0 priority targets.
				Int modifier = floatToIntAsMsvc(dist/TheAI->getAiData()->m_attackPriorityDistanceModifier);
				Int modPriority = curPriority-modifier;
				if (modPriority < 1) 
					modPriority = 1;
				if (modPriority < effectivePriority || (modPriority == effectivePriority && curPriority <= actualPriority))
					continue;	// cannot beat the best so far, mine or no mine
				if (isPlaceExplosive) {
#ifdef DEBUG_LOGGING
					++scanMineQueries;
#endif
					Real range = spTemplate->getViewObjectRange();
					// Don't target things near explosives... It's just not a good idea.
					PartitionFilterSamePlayer filterPlayer( me->getControllingPlayer() );	// Look for our own mines.
					PartitionFilterAcceptByKindOf filterKind(MAKE_KINDOF_MASK(KINDOF_MINE), KINDOFMASK_NONE);
					PartitionFilter *filters[] = { &filterKind, &filterPlayer, NULL };
					Object *mine = ThePartitionManager->getClosestObject( other, range, FROM_BOUNDINGSPHERE_2D, filters );// could be null. this is ok.
					if (mine) {
						continue;
					}
				}
				if (modPriority > effectivePriority) 
				{
					effectivePriority = modPriority;
					actualPriority = curPriority;
					bestTarget = other;
				}
				if (modPriority == effectivePriority && curPriority > actualPriority) 
				{
					effectivePriority = modPriority;
					actualPriority = curPriority;
					bestTarget = other;
				}

			}
		}
	}
	else if( isEnter )
	{
		Bool valid = FALSE;
		for( Object *other = iter->first(); other; other = iter->next() )
		{
			switch( m_commandButton->getCommandType() )
			{
				case GUICOMMANDMODE_HIJACK_VEHICLE:
					valid = TheActionManager->canHijackVehicle( me, other, CMD_FROM_AI );
					break;
				case GUICOMMANDMODE_SABOTAGE_BUILDING:
					valid = TheActionManager->canSabotageBuilding( me, other, CMD_FROM_AI );
					break;
				case GUICOMMANDMODE_CONVERT_TO_CARBOMB:
					valid = TheActionManager->canConvertObjectToCarBomb( me, other, CMD_FROM_AI );
					break;
			}
			if( valid )
			{
				return other;
			}
		}
	}


#ifdef DEBUG_LOGGING
	{
		const Int64 scanEnd = Clock_Ticks();
		const Real ticksPerMS = (Real)Clock_Ticks_Per_Second() / 1000.0f;
		const Real scanMS = ticksPerMS > 0.0f ? (Real)(scanEnd - scanStart) / ticksPerMS : 0.0f;
		if (scanMS >= 1.0f)
			DEBUG_LOG(( "SLOW HUNT frame %u: %s with %s, %.2f ms (gathering %.2f): %d in range, %d it can do, %d mine queries, target %s\n",
				TheGameLogic->getFrame(), me->getTemplate()->getName().str(), m_commandButtonName.str(), scanMS,
				(Real)(scanGathered - scanStart) / ticksPerMS, scanCandidates, scanValid, scanMineQueries,
				bestTarget ? bestTarget->getTemplate()->getName().str() : "none" ));
	}
#endif
	return bestTarget;
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void CommandButtonHuntUpdate::crc( Xfer *xfer )
{

	// extend base class
	UpdateModule::crc( xfer );

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void CommandButtonHuntUpdate::xfer( Xfer *xfer )
{

	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	// command button name
	xfer->xferAsciiString( &m_commandButtonName );

	// command button pointer (on loading only)
	if( xfer->getXferMode() == XFER_LOAD )
	{

		// initialize to no command button
		m_commandButton = NULL;

		// find command button pointer if name is present
		if( m_commandButtonName.isEmpty() == FALSE )
		{
			Object *us = getObject();
			const CommandSet *commandSet = TheCommandStore->findCommandSet( us->getCommandSetString() );
	
			if( commandSet )
			{
				const CommandButton *button;

				for( Int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
				{

					button = commandSet->getCommandButton(i);
					if( button && button->getName() == m_commandButtonName )
					{
					
						m_commandButton = button;
						break;  // exit for, i

					}  // end if

				}  // end for, i

			} // end if, commandSet

		}  // end if, command button name present

	}  // end if, loading

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void CommandButtonHuntUpdate::loadPostProcess( void )
{

	// extend base class
	UpdateModule::loadPostProcess();

}  // end loadPostProcess
