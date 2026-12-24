/*
**	Zero Hour Classic +
**	Copyright 2026 Criteria, made with Claude (AI by Anthropic)
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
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

// SwimmerUpdate.h
// Lets a hero swim: snorkel, goggles and fins go on by themselves on the way into the water and come off on the way out.
// It looks at the water and says which picture is to be shown, and with any of the gear on he can go, and nothing else: no
// shooting, no knife, no charges, no detonator, no hacking.  In the logic frame the last of it is off, all of that is back.
// Moving in the water is the business of his third locomotor (Surfaces = WATER), staying at the water line that of
// PhysicsBehavior (setSwimDepth).
#pragma once

#include "GameLogic/Module/UpdateModule.h"
#include "GameLogic/Module/SwimRule.h"

class FXList;

//-------------------------------------------------------------------------------------------------
class SwimmerUpdateModuleData : public UpdateModuleData
{
public:
	UnsignedInt		m_gearFrames;			///< as long as the animation XXXSW_ON
	Real					m_putOnDepth;			///< water over the ground: from here on the gear goes on ...
	Real					m_takeOffDepth;		///< ... and from here on it comes off; in between nothing changes
	Real					m_swimDepth;			///< deeper than this he swims, held so far under the water line
	UnsignedInt		m_lookAheadFrames;	///< a running hero starts so much before he gets to the water
	const FXList *m_diveFX;					///< when he throws himself forward into the deep water (may be missing)

	SwimmerUpdateModuleData();
	static void buildFieldParse( MultiIniFieldParse& p );
};

//-------------------------------------------------------------------------------------------------
class SwimmerUpdate : public UpdateModule
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( SwimmerUpdate, "SwimmerUpdate" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( SwimmerUpdate, SwimmerUpdateModuleData )

public:
	SwimmerUpdate( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual void onObjectCreated();
	virtual UpdateSleepTime update();

	/// has he any of his swimming gear on?  FALSE for everybody else, and at the price of one bit
	static Bool hasGearOn( const Object *obj );

protected:
	void show( Int what );					///< the model conditions for what SwimRule says
	void takeHandsOff();						///< the first of it goes on: he lets go of whatever he is at
	void giveHandsBack();						///< the last of it is off: he may do everything again, in this very frame

	SwimRule	m_rule;
	Int				m_shown;						///< what show() was last called with
};
