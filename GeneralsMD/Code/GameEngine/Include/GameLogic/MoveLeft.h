/*
**	Zero Hour Classic +
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
*/
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: MoveLeft.h ///////////////////////////////////////////////////////////////////////////////
// Desc:   What a move made by one of the logic's helpers leaves to the logic thread
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef _MOVELEFT_H_
#define _MOVELEFT_H_

#include "Common/GameType.h"

class Object;
class PartitionData;

/** (G139, rules generation 44) What a move made by one of the logic's helpers leaves to the logic thread: everything that is not
	* the object's own (Object::moveOnHelper; PhysicsBehavior::updateOnHelper; GameLogic::runPhysicsOnHelpers). */
struct MoveLeft
{
	enum
	{
		DONE				= 0x0001,		///< the helper made it; else nothing was touched
		SLEEPS			= 0x0002,		///< and it need not run on the next frame
		DRAWN				= 0x0004,		///< its drawable's ID goes into the queue for after the tick
		DRAWN_ANEW	= 0x0008,		///< with a step of its conditions
		DRIFTED			= 0x0010,		///< how far it stands from where its cells were filled
		REFILED			= 0x0020,		///< the partition's list of what moved
		CONTAINS		= 0x0040,		///< what it carries comes along
		TREES				= 0x0080,		///< trees stand where it goes
		CELL				= 0x0100,		///< another cell of the pathfinder's
		AREAS				= 0x0200,		///< it goes into a trigger area or leaves one
		KILL_ZONE		= 0x0400,		///< it stands in one
		AIRBORNE		= 0x0800,		///< (G163) it counts as flying from now on, or no longer
		// not DONE, and why (for the log)
		NOT_YET			= 0x1000,		///< its first update, or no place at all
		BOUNCES			= 0x2000,
		FALLS				= 0x4000,		///< or is stunned
		LANDS				= 0x8000,		///< or lies still where that is the end of it
		DROVE				= 0x10000,	///< (G163) the step of its driving was made too, DONE or not: not DONE, the rest tells of that step alone
		OTHERS			= CONTAINS | TREES | CELL | AREAS | KILL_ZONE | AIRBORNE,
		TOLD				= DRAWN | DRAWN_ANEW | DRIFTED | REFILED | OTHERS
	};
	Object *object;
	PartitionData *partition;
	UnsignedInt what;
	Real drift;
	DrawableID drawable;
};

/** (G171, rules generation 50) What a unit's steering, worked out by one of the logic's helpers, leaves to the logic thread: what of
	* it concerns others (AIUpdateInterface::steerOnHelper; GameLogic::steerOnHelpers). */
struct SteerLeft
{
	enum
	{
		TRAFFIC	= 0x01,		///< it stands held up: the traffic map gets it
		CLAIM		= 0x02,		///< the second is round to say where it will be
		LAYER		= 0x04,		///< its route goes onto a bridge or off it
		RESCUE	= 0x08,		///< it is stuck and needs others to make way: the rest is the logic thread's
		RESUMED	= 0x10		///< which is at it now
	};
	class AIUpdateInterface *ai;
	UnsignedInt what;
	Int layer;						///< PathfindLayerEnum
};

#endif // _MOVELEFT_H_
