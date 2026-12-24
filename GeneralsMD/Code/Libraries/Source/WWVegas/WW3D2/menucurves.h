/*
**	Command & Conquer Generals Zero Hour(tm)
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

/* (G394, 2026-12-23) The menu's animations between their keys.  The set pieces of the menu's map - the airliners, the traffic, the police
	 chase, the people - hold a pose every fifteenth of a second or so, and a 240 Hz picture is one of sixteen between two of them.  On straight
	 lines from pose to pose a car goes round a corner in a polygon and its speed jumps fifteen times a second; seen from the kerb, it shakes.
	 With the menu on the screen (TheMenuCurvesOn) the corner at each key is rounded: from half way to the key before it, or a tenth of a
	 second before it at the most, to as far behind it, the value goes over from the one line into the other on a parabola, its speed changing
	 evenly.  Nothing swings past a stop, a long straight stays one, and no key is missed by more than an eighth of the change of its step.
	 A key further from the last than anything round it moves (a car put back to its start, a cloud of smoke let go) is a cut: the old place
	 holds until the new one's time.  A match reads its animations exactly as before. */

#ifndef MENUCURVES_H
#define MENUCURVES_H

#include <math.h>

extern bool TheMenuCurvesOn;			///< ww3d.cpp; W3DDisplay turns it on while the menu's map is on the screen

#define MENU_CURVE_WIDEST 1.5f		///< frames on either side of a key

/// a way per frame that nothing moves: a cut
inline bool Menu_Curve_Cut( float step, float before, float after )
{
	const float CUT_STEP = 20.0f;		// RAW_ANIM_CUT_STEP's (htree.cpp)
	const float a = fabsf( step ), b = fabsf( before ), c = fabsf( after );
	return a > CUT_STEP && a > 3.0f * ( b > c ? b : c );
}

/// how far to each side of a key between two ways of so many frames its corner is rounded; 0 frames: there is no way on that side
inline float Menu_Curve_Width( float frames_before, float frames_after )
{
	float width = ( frames_before < frames_after ? frames_before : frames_after ) * 0.5f;
	return width > MENU_CURVE_WIDEST ? MENU_CURVE_WIDEST : width;
}

/** How much of the change of speed at a key has to be added to the straight line, `away` frames from that key (times the change per frame):
	* nothing from `width` frames on, a quarter of the width at the key itself. */
inline float Menu_Curve_Bend( float away, float width )
{
	const float in = width - away;
	return in > 0.0f ? in * in / ( 4.0f * width ) : 0.0f;
}

/** One value between two keys, v1 and v2, frames apart, u of the way; v0 frames_before earlier and v3 frames_after later (0 frames: there is
	* none, or what lies there is a cut the file itself marks). */
inline float Menu_Curve_Value( float v0, float v1, float v2, float v3, float frames_before, float frames, float frames_after, float u )
{
	const float here = ( v2 - v1 ) / frames;
	const float before = frames_before > 0.0f ? ( v1 - v0 ) / frames_before : 0.0f;
	const float after = frames_after > 0.0f ? ( v3 - v2 ) / frames_after : 0.0f;
	if( Menu_Curve_Cut( here, before, after ) )
		return v1;
	const float gone = u * frames;
	float value = v1 + here * gone;
	if( frames_before > 0.0f && !Menu_Curve_Cut( before, here, here ) )
		value += ( here - before ) * Menu_Curve_Bend( gone, Menu_Curve_Width( frames_before, frames ) );
	if( frames_after > 0.0f && !Menu_Curve_Cut( after, here, here ) )
		value += ( after - here ) * Menu_Curve_Bend( frames - gone, Menu_Curve_Width( frames, frames_after ) );
	return value;
}

/** The same for a turn: unit quaternions (x, y, z, w), out[4] written.  FALSE: too far from one key to the next for a line through the
	* numbers (60 degrees and more, a wheel) - the caller turns the short way at an even speed, as ever. */
inline bool Menu_Curve_Turn( const float *q0, const float *q1, const float *q2, const float *q3,
	float frames_before, float frames, float frames_after, float u, float *out )
{
	const float FAR_TURN = 0.866f;
	const float dot = q1[ 0 ] * q2[ 0 ] + q1[ 1 ] * q2[ 1 ] + q1[ 2 ] * q2[ 2 ] + q1[ 3 ] * q2[ 3 ];
	if( fabsf( dot ) < FAR_TURN )
		return false;
	const float same2 = dot < 0.0f ? -1.0f : 1.0f, gone = u * frames;
	float here[ 4 ];
	for( int k = 0; k < 4; ++k )
	{
		here[ k ] = ( q2[ k ] * same2 - q1[ k ] ) / frames;
		out[ k ] = q1[ k ] + here[ k ] * gone;
	}
	const float bend1 = frames_before > 0.0f ? Menu_Curve_Bend( gone, Menu_Curve_Width( frames_before, frames ) ) : 0.0f;
	if( bend1 > 0.0f )
	{
		const float dot0 = q0[ 0 ] * q1[ 0 ] + q0[ 1 ] * q1[ 1 ] + q0[ 2 ] * q1[ 2 ] + q0[ 3 ] * q1[ 3 ];
		if( fabsf( dot0 ) >= FAR_TURN )
			for( int k = 0; k < 4; ++k )
				out[ k ] += ( here[ k ] - ( q1[ k ] - ( dot0 < 0.0f ? -q0[ k ] : q0[ k ] ) ) / frames_before ) * bend1;
	}
	const float bend2 = frames_after > 0.0f ? Menu_Curve_Bend( frames - gone, Menu_Curve_Width( frames, frames_after ) ) : 0.0f;
	if( bend2 > 0.0f )
	{
		const float dot3 = ( q2[ 0 ] * q3[ 0 ] + q2[ 1 ] * q3[ 1 ] + q2[ 2 ] * q3[ 2 ] + q2[ 3 ] * q3[ 3 ] ) * same2;
		if( fabsf( dot3 ) >= FAR_TURN )
			for( int k = 0; k < 4; ++k )
				out[ k ] += ( ( ( dot3 < 0.0f ? -q3[ k ] : q3[ k ] ) - q2[ k ] * same2 ) / frames_after - here[ k ] ) * bend2;
	}
	float size = 0.0f;
	for( int k = 0; k < 4; ++k )
		size += out[ k ] * out[ k ];
	if( size < 1e-6f )
		return false;
	size = 1.0f / sqrtf( size );
	for( int k = 0; k < 4; ++k )
		out[ k ] *= size;
	return true;
}

#endif
