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

// SwimRule.h
// When a hero's swimming gear goes on and when it comes off again.  No engine classes in here, so it could be tested by itself.
#pragma once

struct SwimRule
{
	enum { NOTHING = 0, GEAR = 1, PUTTING_ON = 2, TAKING_OFF = 4, DEEP = 8 };

	int  m_gear;			///< how far the gear is on, in logic frames: 0 = nothing ... gearFrames = all of it
	bool m_wanted;		///< he is in the water, or about to be: the gear is wanted
	bool m_deep;			///< too deep to stand: he swims

	SwimRule() : m_gear( 0 ), m_wanted( false ), m_deep( false ) { }

	/** One logic frame.  depth = water over the ground under him (0 on land); ahead = the same where he will be in a moment.
		* The gear is a counter that runs up while it is wanted and down while it is not.  Turned round halfway, it goes on
		* from where it was, in the other direction - as often as it takes. */
	int step( float depth, float ahead, int gearFrames, float putOnDepth, float takeOffDepth, float swimDepth )
	{
		const float water = depth > ahead ? depth : ahead;
		if( water > putOnDepth )
			m_wanted = true;
		else if( water < takeOffDepth )
			m_wanted = false;

		if( m_wanted && m_gear < gearFrames )
			++m_gear;
		else if( !m_wanted && m_gear > 0 )
			--m_gear;

		// a little play, so that a slowly rising tide does not flip him between standing and swimming
		if( depth > swimDepth + 0.25f )
			m_deep = true;
		else if( depth < swimDepth - 0.25f )
			m_deep = false;

		if( m_gear == 0 )
			return NOTHING;
		int show = GEAR;
		if( !m_wanted )
			show |= TAKING_OFF;
		else if( m_gear < gearFrames )
			show |= PUTTING_ON;
		if( m_deep )
			show |= DEEP;
		return show;
	}
};
