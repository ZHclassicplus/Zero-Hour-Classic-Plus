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

/* (wake1) The Olympia's wake on the Classic sea.

	 EA's water has no answer to a ship: the Modern water slices her hull at the waterline and moves
	 its own sea around her, and the Classic sea showed nothing.  This draws what the Modern water
	 shows of her, as foam laid on EA's water: the white water at her stem and her bow wave, the foam
	 at her waterline, the V of waves her bow leaves, and the trail behind her, which stays where she
	 left it in the sea and fades over 24 seconds (the Modern water's foam lifetime).  When she stops
	 her wake stops being made; when she sinks or is gone what she left fades out.

	 Render-only and header-only.  The game's logic never reads any of this, no logic random number is
	 used, and the textures are baked from a fixed hash.  Time is the game's own (logic frames and the
	 displayed motion's phase), so a paused game keeps its foam still and a fast game fades it as fast.
	 W3DWater.cpp takes her pose from the displayed model and sends the triangles to the card.

	 (wake2) Claude, 2026-12-04: the sea itself climbs her hull, as the Modern water's does.
	 Her collar (BuildCollar) is the Classic water raised around her - heaped at her stem, lying along her
	 sides, her bow wave's crest standing up - and W3DWater.cpp draws it as the sea is drawn, its texture,
	 colour and see-through edge, just before the sea; the foam lies on it (Builder::At). */
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace WaterClassicWake {

// ---- the look (world units, game seconds)
constexpr float SampleInterval = 0.25f;	// the Modern water's foam history step
constexpr float TrailLife = 24.0f;		// the Modern water's foam lifetime
constexpr float ArmLife = 45.0f;			// how long a stretch of the V of waves is kept
constexpr float ArmReach = 2.6f;			// and how far behind her bow it is seen, in her lengths
constexpr float FoamTile = 96.0f;			// world units the dense foam repeats over
constexpr float LaceTile = 144.0f;		// and the broken foam
constexpr float StreakStretch = 2.5f;	// the trail's foam drawn out along her track
constexpr float DriftWrap = 2880.0f;		// a multiple of both tiles: the drift wraps unseen
constexpr float Lift = 1.5f;					// above the water, as EA's wave tracks lie
constexpr float KelvinTan = 0.3536f;		// tan(19.47 degrees), a ship's wave angle on deep water
constexpr float SpeedRest = 2.0f;			// under this she is standing
constexpr float SpeedFull = 24.0f;			// her wake is whole from here (she sails at 30)
constexpr int MaxOutline = 48;
constexpr int Stations = 32;
constexpr size_t MaxSamples = 200;		// ArmLife at four a second, and room
// (wake2) the sea she pushes up: the Classic water itself heaped at her stem and lying along her sides
constexpr float CollarReach = 85.0f;		// how far out from her waterline the raised water reaches
constexpr int CollarRound = 128;				// points around her
constexpr int CollarRings = 24;				// rings out from her waterline, closer together near her
constexpr float BowHump = 11.0f;				// the water heaped at her stem at full speed (wake2d: higher; wake2c 7)
constexpr float SideRise = 3.5f;				// and lying along her sides (wake2c 2.2)
constexpr float CrestRise = 2.0f;			// her bow wave's crest standing up (wake2g: low and broad, CrestWidth; wake2f 4.5,
												// whose steep back stood up against the sky in a low view as a straight line)
constexpr float CrestWidthRest = 10.0f, CrestWidthFull = 10.0f;	// its breadth (wake2f 4 + 4 sf): its slopes stay under 5 degrees
constexpr float CollarEdge = 0.1f;			// the collar's edge just above the sea, so there it, not the sea, is drawn
constexpr float FoamRide = 1.0f;			// the foam lies this many times the collar's rise above the sea (wake2e 1.33: its
													// band's edge stood off the water as a white line; wake2f halves its triangles instead)

// ---- small vectors
struct Vec2 { float x, y; };
inline Vec2 V2( float x, float y ) { Vec2 v; v.x = x; v.y = y; return v; }
inline Vec2 operator+( Vec2 a, Vec2 b ) { return V2( a.x + b.x, a.y + b.y ); }
inline Vec2 operator-( Vec2 a, Vec2 b ) { return V2( a.x - b.x, a.y - b.y ); }
inline Vec2 operator*( Vec2 a, float s ) { return V2( a.x * s, a.y * s ); }
inline float Dot( Vec2 a, Vec2 b ) { return a.x * b.x + a.y * b.y; }
inline float Length( Vec2 a ) { return std::sqrt( a.x * a.x + a.y * a.y ); }
inline Vec2 LeftOf( Vec2 f ) { return V2( -f.y, f.x ); }
inline float Clamp01( float v ) { return v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v ); }
// Hermite step from e0 to e1 (either order)
inline float Smooth( float e0, float e1, float v ) { const float t = Clamp01( ( v - e0 ) / ( e1 - e0 ) ); return t * t * ( 3.0f - 2.0f * t ); }
inline float Cross( Vec2 o, Vec2 a, Vec2 b ) { return ( a.x - o.x ) * ( b.y - o.y ) - ( a.y - o.y ) * ( b.x - o.x ); }

// ---- her waterline, in her own frame: x towards her bow, y to her left, from her model's origin
struct Outline
{
	int count = 0;
	Vec2 points[ MaxOutline ];		// convex, counter-clockwise
	float bowX = 0.0f, bowY = 0.0f, sternX = 0.0f, sternY = 0.0f;
	float halfBeam = 0.0f, sternHalf = 0.0f;
	float left[ Stations ], right[ Stations ];	// her half beams from her stem (0) to her stern
	bool valid = false;
};

inline float HalfBeamAt( const Outline &o, float x, int side )
{
	const float length = o.bowX - o.sternX;
	if( !( length > 0.0f ) )
		return 0.0f;
	float f = ( o.bowX - x ) / length * float( Stations - 1 );
	f = f < 0.0f ? 0.0f : ( f > float( Stations - 1 ) ? float( Stations - 1 ) : f );
	const int i = (std::min)( int( f ), Stations - 2 );
	const float t = f - float( i );
	const float *beam = side > 0 ? o.left : o.right;
	return beam[ i ] + ( beam[ i + 1 ] - beam[ i ] ) * t;
}

// the stations and ends of a convex outline
inline bool FinishOutline( Outline &o )
{
	o.valid = false;
	if( o.count < 3 )
		return false;
	float minX = 1.0e30f, maxX = -1.0e30f, minY = 1.0e30f, maxY = -1.0e30f;
	for( int i = 0; i < o.count; ++i )
	{
		const Vec2 p = o.points[ i ];
		if( p.x > maxX ) { maxX = p.x; o.bowY = p.y; }
		minX = (std::min)( minX, p.x );
		minY = (std::min)( minY, p.y );
		maxY = (std::max)( maxY, p.y );
	}
	o.bowX = maxX;
	o.sternX = minX;
	const float length = maxX - minX, beam = maxY - minY;
	if( !( length > 40.0f ) || !( length < 4000.0f ) || !( beam > 8.0f ) || !( beam < 2000.0f ) )
		return false;
	o.halfBeam = 0.0f;
	for( int s = 0; s < Stations; ++s )
	{
		// a little inside each end, so an end edge across the line still has its width
		const float x = maxX - length * ( 0.004f + 0.992f * float( s ) / float( Stations - 1 ) );
		float lo = 1.0e30f, hi = -1.0e30f;
		for( int i = 0; i < o.count; ++i )
		{
			const Vec2 a = o.points[ i ], b = o.points[ ( i + 1 ) % o.count ];
			if( ( a.x <= x && b.x >= x ) || ( a.x >= x && b.x <= x ) )
			{
				const float dx = b.x - a.x;
				const float y = std::fabs( dx ) > 1.0e-5f ? a.y + ( b.y - a.y ) * ( x - a.x ) / dx : ( a.y + b.y ) * 0.5f;
				lo = (std::min)( lo, y );
				hi = (std::max)( hi, y );
				if( std::fabs( dx ) <= 1.0e-5f )
				{
					lo = (std::min)( lo, (std::min)( a.y, b.y ) );
					hi = (std::max)( hi, (std::max)( a.y, b.y ) );
				}
			}
		}
		if( !( hi >= lo ) )
		{
			lo = 0.0f;
			hi = 0.0f;
		}
		o.left[ s ] = (std::max)( 0.0f, hi );
		o.right[ s ] = (std::max)( 0.0f, -lo );
		o.halfBeam = (std::max)( o.halfBeam, ( hi - lo ) * 0.5f );
	}
	const int aft = Stations - 2;
	o.sternHalf = ( o.left[ aft ] + o.right[ aft ] ) * 0.5f;
	o.sternY = ( o.left[ aft ] - o.right[ aft ] ) * 0.5f;
	o.valid = o.halfBeam > 4.0f;
	return o.valid;
}

// her waterline from the points where her hull crosses the water: their convex outline
inline bool BuildOutline( std::vector< Vec2 > points, Outline &o )
{
	o = Outline();
	if( points.size() < 3 )
		return false;
	for( size_t i = 0; i < points.size(); ++i )
		if( !std::isfinite( points[ i ].x ) || !std::isfinite( points[ i ].y ) )
			return false;
	std::sort( points.begin(), points.end(), []( Vec2 a, Vec2 b ) { return a.x < b.x || ( a.x == b.x && a.y < b.y ); } );
	std::vector< Vec2 > hull( points.size() * 2 );
	size_t k = 0;
	for( size_t i = 0; i < points.size(); ++i )
	{
		while( k >= 2 && Cross( hull[ k - 2 ], hull[ k - 1 ], points[ i ] ) <= 1.0e-4f )
			--k;
		hull[ k++ ] = points[ i ];
	}
	const size_t lower = k + 1;
	for( size_t i = points.size() - 1; i > 0; --i )
	{
		while( k >= lower && Cross( hull[ k - 2 ], hull[ k - 1 ], points[ i - 1 ] ) <= 1.0e-4f )
			--k;
		hull[ k++ ] = points[ i - 1 ];
	}
	if( k < 4 )
		return false;
	hull.resize( k - 1 );
	// too many corners: drop the one whose loss changes the outline least
	while( hull.size() > (size_t)MaxOutline )
	{
		size_t drop = 0;
		float least = 1.0e30f;
		for( size_t i = 0; i < hull.size(); ++i )
		{
			const float area = std::fabs( Cross( hull[ ( i + hull.size() - 1 ) % hull.size() ], hull[ i ], hull[ ( i + 1 ) % hull.size() ] ) );
			if( area < least )
			{
				least = area;
				drop = i;
			}
		}
		hull.erase( hull.begin() + drop );
	}
	o.count = (int)hull.size();
	for( int i = 0; i < o.count; ++i )
		o.points[ i ] = hull[ i ];
	return FinishOutline( o );
}

// a ship's shape for a model whose hull could not be sliced: her half length and half beam
inline bool FallbackOutline( float halfLength, float halfBeam, Outline &o )
{
	const float L = halfLength, B = halfBeam;
	std::vector< Vec2 > points;
	points.push_back( V2( -L, -0.70f * B ) );
	points.push_back( V2( -0.85f * L, -0.80f * B ) );
	points.push_back( V2( 0.30f * L, -0.80f * B ) );
	points.push_back( V2( 0.70f * L, -0.50f * B ) );
	points.push_back( V2( L, 0.0f ) );
	points.push_back( V2( 0.70f * L, 0.50f * B ) );
	points.push_back( V2( 0.30f * L, 0.80f * B ) );
	points.push_back( V2( -0.85f * L, 0.80f * B ) );
	points.push_back( V2( -L, 0.70f * B ) );
	return BuildOutline( points, o );
}

// ---- where she is now
struct Pose
{
	Vec2 origin;			// her model's origin
	Vec2 forward;			// a unit vector, the way her bow points
	float level;			// the water's height under her
	Outline outline;
};

inline Vec2 ToWorld( const Pose &p, float x, float y ) { return p.origin + p.forward * x + LeftOf( p.forward ) * y; }
inline Vec2 BowPoint( const Pose &p ) { return ToWorld( p, p.outline.bowX, p.outline.bowY ); }
inline Vec2 SternPoint( const Pose &p ) { return ToWorld( p, p.outline.sternX, p.outline.sternY ); }
inline float SpeedFactor( float speed ) { return Smooth( SpeedRest, SpeedFull, speed ); }
// how far her bow wave reaches back along her, and where its crest stands off her side
inline float BowLength( const Outline &o, float sf ) { return ( o.bowX - o.sternX ) * ( 0.16f + 0.26f * sf ); }
inline float CrestOffset( float t, float bowLength, float sf ) { return 2.0f + ( 3.0f + 9.0f * sf ) * std::sqrt( Clamp01( t ) ) + bowLength * 0.22f * sf * std::pow( Clamp01( t ), 1.5f ); }
inline float CrestEnvelope( float t ) { return ( 0.40f + 0.60f * Smooth( 0.0f, 0.12f, t ) ) * ( 1.0f - 0.55f * Smooth( 0.35f, 1.0f, t ) ); }

// ---- what she left behind
struct Sample
{
	double time;
	Vec2 bow, stern, forward;
	float sternHalf;
	float bowPath;			// how far her bow had sailed
	float sternPath;		// and her stern
	float level;
	float strength;			// how much wake she made then, 0..1
	float speedFactor;
	float bowLength;
	bool breakBefore;		// not joined to the sample before it: she jumped (a replay went back, a teleport)
};

// (wake2) her collar's shape in her own coordinates, at her full presence, kept while she sails as she did
struct CollarCache
{
	bool valid = false;
	float sf = -1.0f;
	float key = 0.0f;		// her waterline's, to see it sliced again
	std::vector< Vec2 > local;
	std::vector< float > height;
	// beside other carriers, whose raised water meets hers: where they are and how they sail, from her
	int besides = 0;
	float presence = -1.0f;
	unsigned nearId[ 8 ];
	float nearKey[ 8 ][ 7 ];
};

struct Ship
{
	unsigned id = 0;
	bool seen = false;		// her carrier was read this picture
	bool posed = false;		// pose is hers, the last she was seen in
	Pose pose;
	std::vector< Sample > samples;	// the oldest first
	double lastTime = 0.0;
	bool hasTime = false;
	Vec2 lastOrigin, lastBow, lastStern;
	bool hasPlace = false;
	float speed = 0.0f;			// world units per game second, smoothed
	float presence = 0.0f;	// her bow wave and waterline foam fade in and out with this
	float underWay = 0.0f;	// how much she has been sailing lately: the V fades out when she stops
	float bowPath = 0.0f, sternPath = 0.0f;
	bool pendingBreak = true;
	CollarCache collar;		// (wake2)
};

// One picture: pose is NULL when her carrier is not to be seen (gone, sunk, hidden, under the shroud).
inline void Advance( Ship &ship, const Pose *pose, double now )
{
	if( ship.hasTime && now < ship.lastTime - 0.5 )
	{
		// a replay went back, or a new game: what she left is not there
		ship.samples.clear();
		ship.speed = 0.0f;
		ship.presence = 0.0f;
		ship.underWay = 0.0f;
		ship.bowPath = 0.0f;
		ship.sternPath = 0.0f;
		ship.hasPlace = false;
		ship.posed = false;
		ship.pendingBreak = true;
	}
	else if( ship.hasTime && now < ship.lastTime )
		now = ship.lastTime;	// a picture's motion phase a little behind the last one's: no time has passed
	const double dt = ship.hasTime ? now - ship.lastTime : 0.0;
	if( pose != NULL )
	{
		const Vec2 bow = BowPoint( *pose ), stern = SternPoint( *pose );
		if( ship.hasPlace && dt > 0.0 )
		{
			const float moved = Length( pose->origin - ship.lastOrigin );
			if( moved > (std::max)( 64.0f, float( 150.0 * dt ) ) )
			{
				ship.pendingBreak = true;
				ship.speed = 0.0f;
			}
			else
			{
				ship.bowPath += Length( bow - ship.lastBow );
				ship.sternPath += Length( stern - ship.lastStern );
				const float instant = float( moved / dt );
				ship.speed += ( instant - ship.speed ) * float( 1.0 - std::exp( -dt / 0.35 ) );
			}
		}
		else if( !ship.hasPlace )
			ship.pendingBreak = true;
		ship.pose = *pose;
		ship.posed = true;
		ship.lastOrigin = pose->origin;
		ship.lastBow = bow;
		ship.lastStern = stern;
		ship.hasPlace = true;
	}
	if( dt > 0.0 )
	{
		ship.presence = pose != NULL ? (std::min)( 1.0f, ship.presence + float( dt / 0.8 ) )
			: (std::max)( 0.0f, ship.presence - float( dt / 0.8 ) );
		const float sailing = pose != NULL ? SpeedFactor( ship.speed ) * ship.presence : 0.0f;
		ship.underWay += ( sailing - ship.underWay ) * float( 1.0 - std::exp( -dt / ( sailing > ship.underWay ? 1.0 : 5.0 ) ) );
	}
	if( pose != NULL )
	{
		const bool due = ship.samples.empty() || ship.pendingBreak || now - ship.samples.back().time >= SampleInterval - 1.0e-6;
		if( due && ( ship.samples.empty() || now > ship.samples.back().time || ship.pendingBreak ) )
		{
			Sample s;
			s.time = now;
			s.bow = BowPoint( *pose );
			s.stern = SternPoint( *pose );
			s.forward = pose->forward;
			s.sternHalf = pose->outline.sternHalf;
			s.bowPath = ship.bowPath;
			s.sternPath = ship.sternPath;
			s.level = pose->level;
			s.speedFactor = SpeedFactor( ship.speed );
			s.strength = s.speedFactor * ship.presence;
			s.bowLength = BowLength( pose->outline, s.speedFactor );
			s.breakBefore = ship.pendingBreak;
			ship.pendingBreak = false;
			ship.samples.push_back( s );
		}
	}
	else
		ship.pendingBreak = true;	// when she is seen again she starts a new line
	size_t drop = 0;
	while( drop < ship.samples.size() && now - ship.samples[ drop ].time > ArmLife + 0.5 )
		++drop;
	if( ship.samples.size() - drop > MaxSamples )
		drop = ship.samples.size() - MaxSamples;
	if( drop > 0 )
		ship.samples.erase( ship.samples.begin(), ship.samples.begin() + drop );
	ship.lastTime = now;
	ship.hasTime = true;
	ship.seen = pose != NULL;
}

// nothing of her is left to draw
inline bool Faded( const Ship &ship ) { return !ship.seen && ship.presence <= 0.0f && ( ship.samples.empty() || ( ship.lastTime - ship.samples.back().time > TrailLife && ship.underWay < 0.01f ) ); }

// ---- (wake2) the water she pushes up
inline Vec2 ToLocal( const Pose &p, Vec2 w ) { const Vec2 d = w - p.origin; return V2( Dot( d, p.forward ), Dot( d, LeftOf( p.forward ) ) ); }

// the most the water stands up around her, to know when there is nothing to raise
inline float CollarTop( const Ship &ship )
{
	const float sf = SpeedFactor( ship.speed );
	return ship.presence * ( SideRise * ( 0.15f + 0.85f * sf ) + ( BowHump + CrestRise ) * sf );
}

// how high the water stands above the sea at q (her coordinates), d from her waterline, at her full presence:
// heaped at her stem, lying along her sides more towards her bow and the faster she goes, and her bow wave's
// crest standing up where its foam breaks (BuildLive)
inline float CollarHeightLocal( const Ship &ship, Vec2 q, float d )
{
	const Outline &o = ship.pose.outline;
	const float length = o.bowX - o.sternX;
	if( !( length > 0.0f ) )
		return 0.0f;
	const float sf = SpeedFactor( ship.speed );
	const float out = d > 0.0f ? d : 0.0f;
	if( out > 64.0f )
		return 0.0f;	// under a twentieth there
	const float u = Clamp01( ( q.x - o.sternX ) / length );
	const float sideReach = 6.0f + 6.0f * sf;
	float h = SideRise * ( 0.15f + 0.85f * sf ) * Smooth( 0.08f, 0.50f, u ) * std::exp( -out / sideReach );
	const float bowLength = BowLength( o, sf );
	const float behind = o.bowX - q.x;
	if( sf > 0.001f )
	{
		const float bowReach = 10.0f + 16.0f * sf;
		const float back = behind > 0.0f ? std::exp( -behind / ( 0.30f * bowLength + 1.0f ) ) : 1.0f;
		h += BowHump * sf * back * std::exp( -( out / bowReach ) * ( out / bowReach ) );
		const float t = behind / bowLength;
		if( t > -0.05f && t < 1.25f )
		{
			const int side = q.y >= 0.0f ? 1 : -1;
			const float crest = HalfBeamAt( o, q.x, side ) + CrestOffset( t, bowLength, sf );
			const float across = ( std::fabs( q.y ) - crest ) / ( CrestWidthRest + CrestWidthFull * sf );
			if( across * across < 16.0f )
				h += CrestRise * sf * CrestEnvelope( Clamp01( t ) ) * ( 1.0f - Smooth( 0.95f, 1.25f, t ) ) * std::exp( -across * across );
		}
	}
	const float top = BowHump + 1.0f;	// no more than the sea can heap
	return top * std::tanh( h / top );
}

// one carrier whose water stands up this picture, her waterline's edges ready for the distance from it
struct Raised
{
	Ship *ship;
	float middleX;			// her coordinates: the middle of the box her raised water stays in
	float boxX, boxY;		// and its half sizes
	float quietX;			// behind this (her coordinates) the water stands up by under a hundredth
	float wide;				// her widest half beam
	int count;
	Vec2 a[ MaxOutline ], u[ MaxOutline ];
	float len[ MaxOutline ];
};

// how far q (her coordinates) is from her waterline: out of it positive, in it negative
inline float Distance( const Raised &r, Vec2 q )
{
	// the nearest point of a convex outline to a point outside it lies on an edge the point is outside of
	float inside = -1.0e30f, nearest = 1.0e30f;
	for( int i = 0; i < r.count; ++i )
	{
		const Vec2 d = q - r.a[ i ];
		const float side = d.x * r.u[ i ].y - d.y * r.u[ i ].x;	// outward of a counter-clockwise edge
		inside = (std::max)( inside, side );
		if( side > 0.0f )
		{
			float t = Dot( d, r.u[ i ] );
			t = t < 0.0f ? 0.0f : ( t > r.len[ i ] ? r.len[ i ] : t );
			const Vec2 e = d - r.u[ i ] * t;
			nearest = (std::min)( nearest, Dot( e, e ) );
		}
	}
	return inside > 0.0f ? std::sqrt( nearest ) : inside;
}

// her carriers whose water stands up this picture
inline void Ready( std::vector< Ship > &ships, std::vector< Raised > &raised )
{
	raised.clear();
	for( size_t i = 0; i < ships.size(); ++i )
	{
		Ship &ship = ships[ i ];
		if( !ship.posed || !ship.pose.outline.valid || ship.presence <= 0.0f || CollarTop( ship ) < 0.25f )
			continue;
		const Outline &o = ship.pose.outline;
		Raised r;
		r.ship = &ship;
		r.count = 0;
		float wide = 0.0f;
		for( int k = 0; k < o.count; ++k )
		{
			const Vec2 a = o.points[ k ], e = o.points[ ( k + 1 ) % o.count ] - a;
			wide = (std::max)( wide, std::fabs( a.y ) );
			const float len = Length( e );
			if( !( len > 1.0e-4f ) )
				continue;
			r.a[ r.count ] = a;
			r.u[ r.count ] = e * ( 1.0f / len );
			r.len[ r.count ] = len;
			++r.count;
		}
		if( r.count < 3 )
			continue;
		r.middleX = 0.5f * ( o.bowX + o.sternX );
		r.boxX = 0.5f * ( o.bowX - o.sternX ) + CollarReach;
		r.boxY = wide + CollarReach;
		r.wide = wide;
		{
			// her sides' water starts a twelfth of her length from her stern; the heap at her stem has died to under
			// a hundredth seven of its lengths back, and her bow wave's crest ends a quarter past its length
			const float sf = SpeedFactor( ship.speed ), bowLength = BowLength( o, sf );
			const float back = (std::max)( 1.25f * bowLength, 7.0f * ( 0.30f * bowLength + 1.0f ) );
			r.quietX = (std::min)( o.sternX + 0.08f * ( o.bowX - o.sternX ), o.bowX - back );
		}
		raised.push_back( r );
	}
}

// how high the water stands above the sea at w (the world): the highest any raised carrier puts it
inline float RaisedHeight( const std::vector< Raised > &raised, Vec2 w, const Ship *except = nullptr )
{
	float h = 0.0f;
	for( size_t i = 0; i < raised.size(); ++i )
	{
		const Raised &r = raised[ i ];
		if( r.ship == except )
			continue;
		const Vec2 q = ToLocal( r.ship->pose, w );
		if( std::fabs( q.x - r.middleX ) > r.boxX || std::fabs( q.y ) > r.boxY || q.x < r.quietX )
			continue;
		// past 64 units from her waterline the water lies flat (CollarHeightLocal): her box tells that cheaply
		const Outline &o = r.ship->pose.outline;
		if( (std::max)( std::fabs( q.y ) - r.wide, (std::max)( q.x - o.bowX, o.sternX - q.x ) ) > 64.0f )
			continue;
		h = (std::max)( h, r.ship->presence * CollarHeightLocal( *r.ship, q, Distance( r, q ) ) );
	}
	return h;
}

// her collar: rings around her waterline, from inside it out to CollarReach, the last lying on the sea.
// Where another carrier's collar would meet hers, each stops short of the line between them: two collars
// never lie over each other, so nowhere is the water drawn twice.
struct CollarPoint { float x, y, z; };
struct Collar { std::vector< CollarPoint > points; std::vector< uint16_t > indices; };

constexpr float CollarInside = 3.0f;		// her collar starts this far inside her waterline, in her hull
constexpr float CollarGap = 2.0f;			// and stops this far short of where another's would meet it

// whether two carriers' raised water could meet: the boxes it stays in overlap (separating axes)
inline bool BoxesMeet( const Raised &a, const Raised &b )
{
	const Pose &pa = a.ship->pose, &pb = b.ship->pose;
	const Vec2 axes[ 4 ] = { pa.forward, LeftOf( pa.forward ), pb.forward, LeftOf( pb.forward ) };
	const Vec2 apart = ToWorld( pb, b.middleX, 0.0f ) - ToWorld( pa, a.middleX, 0.0f );
	for( int i = 0; i < 4; ++i )
	{
		const Vec2 n = axes[ i ];
		const float ra = a.boxX * std::fabs( Dot( pa.forward, n ) ) + a.boxY * std::fabs( Dot( LeftOf( pa.forward ), n ) );
		const float rb = b.boxX * std::fabs( Dot( pb.forward, n ) ) + b.boxY * std::fabs( Dot( LeftOf( pb.forward ), n ) );
		if( std::fabs( Dot( apart, n ) ) > ra + rb + CollarGap )
			return false;
	}
	return true;
}

// how far out along base + dir * d (the world) her collar may reach before it is nearer the other's waterline
inline float CollarReachAlong( const Raised &other, Vec2 base, Vec2 dir, float reach )
{
	auto apart = [ & ]( float d ) { return Distance( other, ToLocal( other.ship->pose, base + dir * d ) ) - d - CollarGap; };
	const int Steps = 12;
	float last = -CollarInside;
	if( apart( last ) < 0.0f )
		return last;
	for( int i = 1; i <= Steps; ++i )
	{
		const float d = -CollarInside + ( reach + CollarInside ) * float( i ) / float( Steps );
		if( apart( d ) < 0.0f )
		{
			float lo = last, hi = d;
			for( int k = 0; k < 6; ++k )
			{
				const float mid = 0.5f * ( lo + hi );
				( apart( mid ) < 0.0f ? hi : lo ) = mid;
			}
			return lo;
		}
		last = d;
	}
	return reach;
}

inline float CollarKey( const Outline &o )
{
	float key = float( o.count );
	for( int i = 0; i < o.count; ++i )
		key += o.points[ i ].x * float( i + 1 ) + o.points[ i ].y * float( 2 * i + 3 );
	return key;
}

inline void BuildCollar( const Raised &me, const std::vector< Raised > &raised, Collar &c )
{
	Ship &ship = *me.ship;
	const Pose &p = ship.pose;
	const Outline &o = p.outline;
	const int N = CollarRound, R = CollarRings;
	const Vec2 left = LeftOf( p.forward );
	// the carriers near enough that her collar could meet theirs: their boxes overlap hers
	const Raised *beside[ 8 ];
	int besides = 0;
	for( size_t i = 0; i < raised.size() && besides < 8; ++i )
	{
		const Raised &other = raised[ i ];
		if( other.ship != me.ship && BoxesMeet( me, other ) )
			beside[ besides++ ] = &other;
	}
	CollarCache &cache = ship.collar;
	const float sf = SpeedFactor( ship.speed );
	const float key = CollarKey( o );
	float nearKey[ 8 ][ 7 ];
	for( int k = 0; k < besides; ++k )
	{
		const Ship &other = *beside[ k ]->ship;
		const Vec2 at = ToLocal( p, other.pose.origin );
		nearKey[ k ][ 0 ] = at.x;
		nearKey[ k ][ 1 ] = at.y;
		nearKey[ k ][ 2 ] = Dot( other.pose.forward, p.forward ) * 250.0f;	// a degree is about a unit here
		nearKey[ k ][ 3 ] = Dot( other.pose.forward, left ) * 250.0f;
		nearKey[ k ][ 4 ] = SpeedFactor( other.speed ) * 50.0f;		// a fiftieth is a unit
		nearKey[ k ][ 5 ] = other.presence * 50.0f;
		nearKey[ k ][ 6 ] = CollarKey( other.pose.outline );
	}
	bool kept = cache.valid && std::fabs( cache.sf - sf ) < 0.01f && cache.key == key
		&& cache.local.size() == size_t( N ) * size_t( R + 1 ) && cache.besides == besides
		&& ( besides == 0 || std::fabs( cache.presence - ship.presence ) < 0.01f );
	for( int k = 0; k < besides && kept; ++k )
	{
		kept = cache.nearId[ k ] == beside[ k ]->ship->id && cache.nearKey[ k ][ 6 ] == nearKey[ k ][ 6 ];
		for( int j = 0; j < 6 && kept; ++j )
			kept = std::fabs( cache.nearKey[ k ][ j ] - nearKey[ k ][ j ] ) < 0.5f;
	}
	if( !kept )
	{
		// her waterline, evenly around
		float perimeter = 0.0f;
		for( int i = 0; i < o.count; ++i )
			perimeter += Length( o.points[ ( i + 1 ) % o.count ] - o.points[ i ] );
		cache.valid = false;
		cache.local.clear();
		cache.height.clear();
		if( !( perimeter > 1.0f ) )
			return;
		Vec2 ring[ CollarRound ], normal[ CollarRound ];
		{
			int edge = 0;
			float edgeStart = 0.0f;
			for( int n = 0; n < N; ++n )
			{
				const float at = perimeter * float( n ) / float( N );
				for( ;; )
				{
					const float len = Length( o.points[ ( edge + 1 ) % o.count ] - o.points[ edge ] );
					if( at <= edgeStart + len || edge == o.count - 1 )
					{
						const float t = len > 1.0e-4f ? Clamp01( ( at - edgeStart ) / len ) : 0.0f;
						ring[ n ] = o.points[ edge ] + ( o.points[ ( edge + 1 ) % o.count ] - o.points[ edge ] ) * t;
						break;
					}
					edgeStart += len;
					++edge;
				}
			}
		}
		// outward, smoothed over a few points so her corners fan out instead of folding
		for( int n = 0; n < N; ++n )
		{
			const Vec2 along = ring[ ( n + 3 ) % N ] - ring[ ( n + N - 3 ) % N ];
			const float len = Length( along );
			normal[ n ] = len > 1.0e-4f ? V2( along.y / len, -along.x / len ) : V2( 1.0f, 0.0f );
		}
		// how far out each line of her collar goes: CollarReach, unless another carrier is near
		float reach[ CollarRound ];
		for( int n = 0; n < N; ++n )
		{
			reach[ n ] = CollarReach;
			const Vec2 base = ToWorld( p, ring[ n ].x, ring[ n ].y ), dir = p.forward * normal[ n ].x + left * normal[ n ].y;
			for( int k = 0; k < besides; ++k )
				reach[ n ] = (std::min)( reach[ n ], CollarReachAlong( *beside[ k ], base, dir, reach[ n ] ) );
			reach[ n ] = (std::max)( reach[ n ], 2.0f );
		}
		cache.local.resize( size_t( N ) * size_t( R + 1 ) );
		cache.height.resize( cache.local.size() );
		for( int r = 0; r <= R; ++r )
		{
			const float f = std::pow( float( r ) / float( R ), 1.3f );
			for( int n = 0; n < N; ++n )
			{
				const float d = -CollarInside + ( reach[ n ] + CollarInside ) * f;
				const Vec2 q = ring[ n ] + normal[ n ] * d;
				float h = 0.0f;
				if( r < R )
				{
					// down to the sea at her collar's edge, over its last stretch
					const float fade = (std::min)( 20.0f, 0.35f * ( reach[ n ] + CollarInside ) );
					h = CollarHeightLocal( ship, q, Distance( me, q ) );
					if( besides > 0 )
					{
						h *= ship.presence;	// beside another carrier's raised water, the higher, as it stands now
						h = (std::max)( h, RaisedHeight( raised, ToWorld( p, q.x, q.y ), me.ship ) );
					}
					h *= 1.0f - Smooth( reach[ n ] - fade, reach[ n ], d );
				}
				cache.local[ size_t( r ) * N + n ] = q;
				cache.height[ size_t( r ) * N + n ] = h;
			}
		}
		cache.valid = true;
		cache.sf = sf;
		cache.key = key;
		cache.besides = besides;
		cache.presence = ship.presence;
		for( int k = 0; k < besides; ++k )
		{
			cache.nearId[ k ] = beside[ k ]->ship->id;
			for( int j = 0; j < 7; ++j )
				cache.nearKey[ k ][ j ] = nearKey[ k ][ j ];
		}
	}
	const size_t first = c.points.size();
	if( cache.local.empty() || first + cache.local.size() > 60000 )
		return;
	const float lift = besides > 0 ? 1.0f : ship.presence;	// near another it is in the heights already
	for( size_t k = 0; k < cache.local.size(); ++k )
	{
		const Vec2 w = ToWorld( p, cache.local[ k ].x, cache.local[ k ].y );
		CollarPoint point;
		point.x = w.x;
		point.y = w.y;
		point.z = p.level + CollarEdge + lift * cache.height[ k ];
		c.points.push_back( point );
	}
	for( int r = 0; r < R; ++r )
		for( int n = 0; n < N; ++n )
		{
			const uint16_t a = (uint16_t)( first + r * N + n ), b = (uint16_t)( first + r * N + ( n + 1 ) % N );
			const uint16_t d = (uint16_t)( a + N ), e = (uint16_t)( b + N );
			c.indices.push_back( a ); c.indices.push_back( d ); c.indices.push_back( b );
			c.indices.push_back( b ); c.indices.push_back( d ); c.indices.push_back( e );
		}
}

// ---- the triangles
struct Vertex { float x, y, z; uint32_t diffuse; float u, v; };
struct Mesh { std::vector< Vertex > verts; std::vector< uint16_t > indices; };
enum Layer { LayerShade, LayerLace, LayerFoam, LayerCount };	// drawn in this order
struct Look { float white[ 3 ]; float dark[ 3 ]; };

inline uint32_t Pack( float a, const float rgb[ 3 ] )
{
	const uint32_t A = (uint32_t)( Clamp01( a ) * 255.0f + 0.5f ), R = (uint32_t)( Clamp01( rgb[ 0 ] ) * 255.0f + 0.5f );
	const uint32_t G = (uint32_t)( Clamp01( rgb[ 1 ] ) * 255.0f + 0.5f ), B = (uint32_t)( Clamp01( rgb[ 2 ] ) * 255.0f + 0.5f );
	return ( A << 24 ) | ( R << 16 ) | ( G << 8 ) | B;
}

struct Builder
{
	Mesh *mesh;
	Look look;
	Vec2 drift;
	float z;
	const std::vector< Raised > *raised = nullptr;	// (wake2) the foam lies on the water her carriers push up
	// on it (Refine halves its triangles there, so they follow it)
	float At( Vec2 p ) const { return raised != nullptr ? z + FoamRide * RaisedHeight( *raised, p ) : z; }
	bool Room( const Mesh &m, size_t verts ) const { return m.verts.size() + verts < 60000; }
	void Put( Mesh &m, Vec2 p, float alpha, bool dark, float tile )
	{
		Vertex v;
		v.x = p.x;
		v.y = p.y;
		v.z = At( p );
		v.diffuse = Pack( alpha, dark ? look.dark : look.white );
		v.u = ( p.x + drift.x ) / tile;
		v.v = ( p.y + drift.y ) / tile;
		m.verts.push_back( v );
	}
	void PutUV( Mesh &m, Vec2 p, float alpha, float u, float v )
	{
		Vertex out;
		out.x = p.x;
		out.y = p.y;
		out.z = At( p );
		out.diffuse = Pack( alpha, look.white );
		out.u = u;
		out.v = v;
		m.verts.push_back( out );
	}
	// rows of columns, pushed row by row from first
	static void Strip( Mesh &m, size_t first, int rows, int columns )
	{
		for( int r = 0; r + 1 < rows; ++r )
			for( int c = 0; c + 1 < columns; ++c )
			{
				const uint16_t a = (uint16_t)( first + r * columns + c ), b = (uint16_t)( a + 1 );
				const uint16_t d = (uint16_t)( a + columns ), e = (uint16_t)( d + 1 );
				m.indices.push_back( a ); m.indices.push_back( d ); m.indices.push_back( b );
				m.indices.push_back( b ); m.indices.push_back( d ); m.indices.push_back( e );
			}
	}
};

// her waterline foam, the white water at her stem and her bow wave: they go where she goes
inline void BuildLive( const Ship &ship, Builder &b )
{
	const Pose &p = ship.pose;
	const Outline &o = p.outline;
	const float sf = SpeedFactor( ship.speed );
	const float k = sf * ship.presence, rest = ship.presence;
	const float length = o.bowX - o.sternX;
	Mesh &foam = b.mesh[ LayerFoam ], &shade = b.mesh[ LayerShade ];

	// the foam where her hull meets the water, thickest at her bow
	{
		std::vector< Vec2 > ring;
		for( int i = 0; i < o.count; ++i )
		{
			const Vec2 a = o.points[ i ], c = o.points[ ( i + 1 ) % o.count ];
			const int n = (std::max)( 1, (std::min)( 40, int( Length( c - a ) / 10.0f ) ) );
			for( int j = 0; j < n; ++j )
				ring.push_back( a + ( c - a ) * ( float( j ) / float( n ) ) );
		}
		const int count = (int)ring.size();
		if( count >= 3 && b.Room( foam, ( count + 1 ) * 3 ) )
		{
			const size_t first = foam.verts.size();
			for( int i = 0; i <= count; ++i )
			{
				const Vec2 q = ring[ i % count ], before = ring[ ( i + count - 1 ) % count ], after = ring[ ( i + 1 ) % count ];
				Vec2 along = after - before;
				float len = Length( along );
				if( len < 1.0e-3f ) { along = V2( 1.0f, 0.0f ); len = 1.0f; }
				const Vec2 out = V2( along.y / len, -along.x / len );	// outward of a counter-clockwise outline
				const float bowness = Smooth( o.bowX - 0.45f * length, o.bowX, q.x );
				const float sternness = Smooth( o.sternX + 0.20f * length, o.sternX, q.x );
				const float width = 5.0f + 7.0f * k + bowness * ( 8.0f + 16.0f * k ) + sternness * ( 4.0f + 8.0f * k );
				const float alpha = rest * 0.16f + k * ( 0.30f + 0.55f * bowness + 0.25f * sternness );
				b.Put( foam, ToWorld( p, q.x - out.x * 2.5f, q.y - out.y * 2.5f ), alpha, false, FoamTile );
				b.Put( foam, ToWorld( p, q.x + out.x * width * 0.45f, q.y + out.y * width * 0.45f ), alpha * 0.7f, false, FoamTile );
				b.Put( foam, ToWorld( p, q.x + out.x * width, q.y + out.y * width ), 0.0f, false, FoamTile );
			}
			Builder::Strip( foam, first, count + 1, 3 );
		}
	}

	// the white water heaped up ahead of her stem
	if( k > 0.001f && b.Room( foam, 17 * 3 ) )
	{
		const Vec2 c = V2( o.bowX - 5.0f, o.bowY );
		const float radius = 10.0f + 26.0f * sf;
		const float alpha = k * 0.95f;
		const int segments = 16;
		const size_t first = foam.verts.size();
		for( int i = 0; i <= segments; ++i )
		{
			const float angle = ( -1.0f + 2.0f * float( i ) / float( segments ) ) * 1.92f;	// 110 degrees each way
			const float reach = radius * ( 0.70f + 0.30f * std::cos( angle ) );
			const Vec2 dir = V2( std::cos( angle ), std::sin( angle ) );
			b.Put( foam, ToWorld( p, c.x, c.y ), alpha, false, FoamTile );
			b.Put( foam, ToWorld( p, c.x + dir.x * reach * 0.55f, c.y + dir.y * reach * 0.55f ), alpha * 0.8f, false, FoamTile );
			b.Put( foam, ToWorld( p, c.x + dir.x * reach, c.y + dir.y * reach ), 0.0f, false, FoamTile );
		}
		Builder::Strip( foam, first, segments + 1, 3 );
	}

	// her bow wave: a breaking crest off each side of her bow, churned foam between it and her, and
	// a darker trough outside it.  Past 80% of it the V of waves takes the crest over.
	if( k > 0.001f )
	{
		const float bowLength = BowLength( o, sf );
		const int M = 18;
		for( int side = -1; side <= 1; side += 2 )
		{
			if( !b.Room( foam, ( M + 1 ) * 5 ) || !b.Room( shade, ( M + 1 ) * 3 ) )
				break;
			const size_t firstFoam = foam.verts.size(), firstShade = shade.verts.size();
			for( int j = 0; j <= M; ++j )
			{
				const float t = float( j ) / float( M );
				const float x = o.bowX - t * bowLength;
				const float hull = HalfBeamAt( o, x, side );
				const float offset = CrestOffset( t, bowLength, sf );
				const float crestWidth = 4.0f + 7.0f * t + 5.0f * sf;
				const float crest = k * CrestEnvelope( t ) * ( 1.0f - Smooth( 0.8f, 1.0f, t ) );
				const float churn = k * 0.85f * ( 1.0f - Smooth( 0.15f, 0.95f, t ) );
				const float ys[ 5 ] = { hull - 3.0f, hull + offset * 0.5f, hull + offset - crestWidth * 0.6f, hull + offset, hull + offset + crestWidth };
				const float as[ 5 ] = { churn, churn * 0.8f + crest * 0.2f, crest * 0.85f, crest, 0.0f };
				for( int c = 0; c < 5; ++c )
					b.Put( foam, ToWorld( p, x, float( side ) * ys[ c ] ), as[ c ], false, FoamTile );
				const float trough = crest * 0.45f;
				const float ts[ 3 ] = { hull + offset + crestWidth * 0.3f, hull + offset + crestWidth + 4.0f + 6.0f * sf, hull + offset + crestWidth + 10.0f + 14.0f * sf };
				const float ta[ 3 ] = { 0.0f, trough, 0.0f };
				for( int c = 0; c < 3; ++c )
					b.Put( shade, ToWorld( p, x, float( side ) * ts[ c ] ), ta[ c ], true, FoamTile );
			}
			Builder::Strip( foam, firstFoam, M + 1, 5 );
			Builder::Strip( shade, firstShade, M + 1, 3 );
		}
	}
}

// the trail she leaves: from her stern back, as wide as her stern and widening, its side lines
// and the churned water between them breaking up and fading over TrailLife
inline void BuildTrail( const Ship &ship, double now, Builder &b )
{
	struct Node { Vec2 at, forward; float age, half, strength, path; bool breakBefore; };
	std::vector< Node > nodes;
	if( ship.posed && ship.presence > 0.0f )
	{
		Node n;
		n.at = SternPoint( ship.pose );
		n.forward = ship.pose.forward;
		n.age = 0.0f;
		n.half = ship.pose.outline.sternHalf;
		n.strength = SpeedFactor( ship.speed ) * ship.presence;
		n.path = ship.sternPath;
		n.breakBefore = ship.pendingBreak;
		nodes.push_back( n );
	}
	for( size_t i = ship.samples.size(); i-- > 0; )
	{
		const Sample &s = ship.samples[ i ];
		Node n;
		n.at = s.stern;
		n.forward = s.forward;
		n.age = float( now - s.time );
		n.half = s.sternHalf;
		n.strength = s.strength;
		n.path = s.sternPath;
		n.breakBefore = s.breakBefore;
		nodes.push_back( n );
	}
	const float fractions[ 7 ] = { -1.0f, -0.8f, -0.5f, 0.0f, 0.5f, 0.8f, 1.0f };
	Mesh &lace = b.mesh[ LayerLace ], &foam = b.mesh[ LayerFoam ];
	size_t start = 0;
	while( start < nodes.size() )
	{
		// a run of joined nodes: node j joins j + 1 unless j breaks from the older one
		size_t end = start;
		while( end + 1 < nodes.size() && !nodes[ end ].breakBefore && nodes[ end + 1 ].age <= TrailLife )
			++end;
		const int rows = int( end - start + 1 );
		if( rows >= 2 && b.Room( lace, rows * 7 ) && b.Room( foam, rows * 7 ) )
		{
			const size_t firstLace = lace.verts.size(), firstFoam = foam.verts.size();
			for( size_t j = start; j <= end; ++j )
			{
				const Node &n = nodes[ j ];
				const float age = n.age, life = Clamp01( 1.0f - age / TrailLife ), str = n.strength;
				const float half = n.half * ( 0.95f + 0.30f * ( 1.0f - std::exp( -age / 2.5f ) ) ) + 1.8f * age;
				const Vec2 across = LeftOf( n.forward );
				const float laceSide = str * 0.75f * life * ( 1.0f - 0.6f * Smooth( 3.0f, 18.0f, age ) );
				const float laceMid = str * 0.60f * std::pow( life, 1.2f );
				const float laceCentre = str * 0.80f * std::pow( life, 1.3f );
				const float foamSide = str * 0.55f * std::exp( -age / 3.0f );
				const float foamMid = str * 0.55f * std::exp( -age / 4.0f );
				const float foamCentre = str * 0.85f * std::exp( -age / 5.5f );
				const float laceAlpha[ 7 ] = { 0.0f, laceSide, laceMid, laceCentre, laceMid, laceSide, 0.0f };
				const float foamAlpha[ 7 ] = { 0.0f, foamSide, foamMid, foamCentre, foamMid, foamSide, 0.0f };
				// the foam lies along her track and spreads with the trail: it stays where she left it
				const float along = n.path;
				for( int c = 0; c < 7; ++c )
				{
					const Vec2 at = n.at + across * ( fractions[ c ] * half );
					const float sideways = fractions[ c ] * half;
					b.PutUV( lace, at, laceAlpha[ c ], sideways / LaceTile, along / ( LaceTile * StreakStretch ) );
					b.PutUV( foam, at, foamAlpha[ c ], sideways / FoamTile + 0.37f, along / ( FoamTile * 1.6f ) );
				}
			}
			Builder::Strip( lace, firstLace, rows, 7 );
			Builder::Strip( foam, firstFoam, rows, 7 );
		}
		start = end + 1;
	}
}

// the V of waves her bow leaves: each side's crest goes on from her bow wave's and stands off her
// track by tan 19.47 degrees of the way she has sailed since, with two fainter crests inside it
inline void BuildArms( const Ship &ship, double now, Builder &b )
{
	if( !ship.posed || ship.samples.empty() )
		return;
	const Outline &o = ship.pose.outline;
	Mesh &foam = b.mesh[ LayerFoam ], &lace = b.mesh[ LayerLace ], &shade = b.mesh[ LayerShade ];
	for( int side = -1; side <= 1; side += 2 )
	{
		struct Node { Vec2 at, out; float lateral, alpha, age, spread; bool breakBefore; };
		std::vector< Node > nodes;
		for( size_t i = ship.samples.size(); i-- > 0; )
		{
			const Sample &s = ship.samples[ i ];
			const float age = float( now - s.time );
			const float D = ship.bowPath - s.bowPath;
			if( age > ArmLife || !( s.bowLength > 1.0f ) )
			{
				if( !nodes.empty() )
					nodes.back().breakBefore = true;
				continue;
			}
			if( D < 0.8f * s.bowLength )
				continue;
			Node n;
			const float base = HalfBeamAt( o, o.bowX - s.bowLength, side ) + CrestOffset( 1.0f, s.bowLength, s.speedFactor );
			n.lateral = D < s.bowLength ? HalfBeamAt( o, o.bowX - D, side ) + CrestOffset( D / s.bowLength, s.bowLength, s.speedFactor )
				: base + ( D - s.bowLength ) * KelvinTan;
			n.out = LeftOf( s.forward ) * float( side );
			n.at = s.bow;
			n.age = age;
			n.spread = ( std::max )( 0.0f, D - s.bowLength );
			const float length = o.bowX - o.sternX;
			n.alpha = s.strength * Smooth( 0.0f, 0.6f, ship.underWay ) * CrestEnvelope( 1.0f ) * Smooth( 0.8f * s.bowLength, s.bowLength, D )
				* ( 1.0f - 0.35f * Smooth( s.bowLength, s.bowLength + 0.6f * length, D ) )
				* ( 1.0f - Smooth( 1.1f * length, ArmReach * length, D ) ) * ( 1.0f - Smooth( ArmLife * 0.6f, ArmLife, age ) );
			n.breakBefore = s.breakBefore;
			nodes.push_back( n );
		}
		size_t start = 0;
		while( start < nodes.size() )
		{
			size_t end = start;
			while( end + 1 < nodes.size() && !nodes[ end ].breakBefore )
				++end;
			const int rows = int( end - start + 1 );
			if( rows >= 2 && b.Room( foam, rows * 3 ) && b.Room( lace, rows * 6 ) && b.Room( shade, rows * 3 ) )
			{
				const size_t firstFoam = foam.verts.size(), firstLace = lace.verts.size(), firstShade = shade.verts.size();
				for( size_t j = start; j <= end; ++j )
				{
					const Node &n = nodes[ j ];
					const float w = 5.0f + 0.4f * n.age + 6.0f * Smooth( 0.0f, 300.0f, n.spread );
					// the crest
					b.Put( foam, n.at + n.out * ( n.lateral - w ), 0.0f, false, FoamTile );
					b.Put( foam, n.at + n.out * n.lateral, n.alpha, false, FoamTile );
					b.Put( foam, n.at + n.out * ( n.lateral + w ), 0.0f, false, FoamTile );
					// two fainter crests inside it, coming up as the V opens
					const float gap = 10.0f + 0.06f * n.spread, inner = Smooth( 0.0f, 60.0f, n.spread );
					for( int c = 1; c <= 2; ++c )
					{
						const float at = n.lateral - gap * float( c );
						b.Put( lace, n.at + n.out * ( at - w * 0.8f ), 0.0f, false, LaceTile );
						b.Put( lace, n.at + n.out * at, n.alpha * inner * ( c == 1 ? 0.55f : 0.30f ), false, LaceTile );
						b.Put( lace, n.at + n.out * ( at + w * 0.8f ), 0.0f, false, LaceTile );
					}
					// the trough outside the crest
					b.Put( shade, n.at + n.out * ( n.lateral + w * 0.3f ), 0.0f, true, FoamTile );
					b.Put( shade, n.at + n.out * ( n.lateral + w + 5.0f ), n.alpha * 0.45f, true, FoamTile );
					b.Put( shade, n.at + n.out * ( n.lateral + w * 2.0f + 12.0f ), 0.0f, true, FoamTile );
				}
				Builder::Strip( foam, firstFoam, rows, 3 );
				for( int c = 0; c < 2; ++c )
				{
					// the two inner crests were pushed side by side in each row: three vertices each
					for( int r = 0; r + 1 < rows; ++r )
						for( int v = 0; v < 2; ++v )
						{
							const uint16_t a = (uint16_t)( firstLace + r * 6 + c * 3 + v ), e = (uint16_t)( a + 1 );
							const uint16_t d = (uint16_t)( a + 6 ), f = (uint16_t)( d + 1 );
							lace.indices.push_back( a ); lace.indices.push_back( d ); lace.indices.push_back( e );
							lace.indices.push_back( e ); lace.indices.push_back( d ); lace.indices.push_back( f );
						}
				}
				Builder::Strip( shade, firstShade, rows, 3 );
			}
			start = end + 1;
		}
	}
}

// Everything of one ship.  The water's level is the one she was last seen on.
// (wake2f) Where the foam lies on raised water its triangles are halved, once: they are coarser than the collar's,
// and over the hump at her stem and across her bow wave's crest their middles sank under the water - a hole in the
// foam beside her bow, and her bow wave's band cut along a straight line.  A new corner sits on the water at its own
// place, its colour and texture between its edge's two ends; neighbours share the corner on their common edge.
inline void Refine( const Builder &b, Mesh &m, size_t firstIndex )
{
	if( b.raised == nullptr || m.indices.size() <= firstIndex )
		return;
	std::vector< uint16_t > refined;
	refined.reserve( ( m.indices.size() - firstIndex ) * 2 );
	// the corners made, by their edge: open addressing, twice the edges there can be
	size_t slots = 64;
	while( slots < ( m.indices.size() - firstIndex ) * 2 )
		slots <<= 1;
	std::vector< uint32_t > keys( slots, 0xFFFFFFFFu );
	std::vector< uint16_t > values( slots );
	auto middle = [ & ]( uint16_t i, uint16_t j ) -> int
	{
		const uint32_t key = i < j ? ( uint32_t( i ) << 16 ) | j : ( uint32_t( j ) << 16 ) | i;
		size_t slot = ( key * 2654435761u ) & ( slots - 1 );
		while( keys[ slot ] != 0xFFFFFFFFu )
		{
			if( keys[ slot ] == key )
				return values[ slot ];
			slot = ( slot + 1 ) & ( slots - 1 );
		}
		if( m.verts.size() >= 64000 )
			return -1;
		const Vertex a = m.verts[ i ], c = m.verts[ j ];
		Vertex v;
		v.x = 0.5f * ( a.x + c.x );
		v.y = 0.5f * ( a.y + c.y );
		v.z = b.At( V2( v.x, v.y ) );
		uint32_t mixed = 0;
		for( int shift = 0; shift < 32; shift += 8 )
			mixed |= ( ( ( ( a.diffuse >> shift ) & 0xFFu ) + ( ( c.diffuse >> shift ) & 0xFFu ) + 1u ) / 2u ) << shift;
		v.diffuse = mixed;
		v.u = 0.5f * ( a.u + c.u );
		v.v = 0.5f * ( a.v + c.v );
		m.verts.push_back( v );
		const uint16_t index = (uint16_t)( m.verts.size() - 1 );
		keys[ slot ] = key;
		values[ slot ] = index;
		return index;
	};
	for( size_t t = firstIndex; t + 2 < m.indices.size(); t += 3 )
	{
		const uint16_t i0 = m.indices[ t ], i1 = m.indices[ t + 1 ], i2 = m.indices[ t + 2 ];
		const Vertex &v0 = m.verts[ i0 ], &v1 = m.verts[ i1 ], &v2 = m.verts[ i2 ];
		auto long2 = []( const Vertex &p, const Vertex &q ) { return ( p.x - q.x ) * ( p.x - q.x ) + ( p.y - q.y ) * ( p.y - q.y ) > 64.0f; };
		const bool onRaised = ( v0.z - b.z > 0.05f || v1.z - b.z > 0.05f || v2.z - b.z > 0.05f )
			&& ( long2( v0, v1 ) || long2( v1, v2 ) || long2( v2, v0 ) );
		const int m01 = onRaised ? middle( i0, i1 ) : -1;
		const int m12 = m01 >= 0 ? middle( i1, i2 ) : -1;
		const int m20 = m12 >= 0 ? middle( i2, i0 ) : -1;
		if( m20 < 0 )
		{
			refined.push_back( i0 ); refined.push_back( i1 ); refined.push_back( i2 );
			continue;
		}
		const uint16_t a = (uint16_t)m01, c = (uint16_t)m12, d = (uint16_t)m20;
		refined.push_back( i0 ); refined.push_back( a ); refined.push_back( d );
		refined.push_back( a ); refined.push_back( i1 ); refined.push_back( c );
		refined.push_back( d ); refined.push_back( c ); refined.push_back( i2 );
		refined.push_back( a ); refined.push_back( c ); refined.push_back( d );
	}
	m.indices.resize( firstIndex );
	m.indices.insert( m.indices.end(), refined.begin(), refined.end() );
}

inline void Build( const Ship &ship, double now, const Look &look, Mesh mesh[ LayerCount ], const std::vector< Raised > *raised = nullptr )
{
	Builder b;
	b.mesh = mesh;
	b.look = look;
	b.raised = raised;
	b.drift = V2( float( std::fmod( now * 0.7, (double)DriftWrap ) ), float( std::fmod( now * 0.4, (double)DriftWrap ) ) );
	b.z = ( ship.posed ? ship.pose.level : ( ship.samples.empty() ? 0.0f : ship.samples.back().level ) ) + Lift;
	size_t first[ LayerCount ];
	for( int layer = 0; layer < LayerCount; ++layer )
		first[ layer ] = mesh[ layer ].indices.size();
	BuildTrail( ship, now, b );
	BuildArms( ship, now, b );
	if( ship.posed && ship.presence > 0.0f )
		BuildLive( ship, b );
	if( raised != nullptr )
		for( int layer = 0; layer < LayerCount; ++layer )
			Refine( b, mesh[ layer ], first[ layer ] );
}

// ---- the foam textures: white, the pattern in the alpha, repeating across their edges
inline uint32_t Hash( uint32_t x )
{
	x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
	return x;
}
inline float Hash2( int x, int y, uint32_t seed )
{
	return float( Hash( uint32_t( x ) * 0x9E3779B1U ^ Hash( uint32_t( y ) + seed * 0x85EBCA77U ) ) & 0xFFFFFFu ) / 16777216.0f;
}
inline int Wrap( int i, int p ) { return ( ( i % p ) + p ) % p; }
inline float ValueNoise( float u, float v, int p, uint32_t seed )
{
	const float x = u * float( p ), y = v * float( p );
	const int x0 = (int)std::floor( x ), y0 = (int)std::floor( y );
	const float fx = x - float( x0 ), fy = y - float( y0 );
	const float sx = fx * fx * ( 3.0f - 2.0f * fx ), sy = fy * fy * ( 3.0f - 2.0f * fy );
	const float a = Hash2( Wrap( x0, p ), Wrap( y0, p ), seed ), c = Hash2( Wrap( x0 + 1, p ), Wrap( y0, p ), seed );
	const float d = Hash2( Wrap( x0, p ), Wrap( y0 + 1, p ), seed ), e = Hash2( Wrap( x0 + 1, p ), Wrap( y0 + 1, p ), seed );
	const float bottom = a + ( c - a ) * sx, top = d + ( e - d ) * sx;
	return bottom + ( top - bottom ) * sy;
}
inline float Fbm( float u, float v, int p, int octaves, uint32_t seed )
{
	float sum = 0.0f, amp = 0.5f, norm = 0.0f;
	for( int i = 0; i < octaves; ++i )
	{
		sum += amp * ValueNoise( u, v, p << i, seed + uint32_t( i ) * 101u );
		norm += amp;
		amp *= 0.5f;
	}
	return sum / norm;
}
// the distances to the nearest and second nearest of one point a cell, in cells
inline void Cells( float u, float v, int p, uint32_t seed, float &f1, float &f2 )
{
	const float x = u * float( p ), y = v * float( p );
	const int cx = (int)std::floor( x ), cy = (int)std::floor( y );
	f1 = f2 = 1.0e9f;
	for( int j = -1; j <= 1; ++j )
		for( int i = -1; i <= 1; ++i )
		{
			const int gx = cx + i, gy = cy + j, wx = Wrap( gx, p ), wy = Wrap( gy, p );
			const float px = float( gx ) + 0.1f + 0.8f * Hash2( wx, wy, seed ), py = float( gy ) + 0.1f + 0.8f * Hash2( wx, wy, seed + 7u );
			const float d = std::sqrt( ( px - x ) * ( px - x ) + ( py - y ) * ( py - y ) );
			if( d < f1 ) { f2 = f1; f1 = d; }
			else if( d < f2 ) f2 = d;
		}
}

// bent coordinates, still repeating: the cells stop looking cut from a pattern
inline void Warp( float &u, float &v, int p, float amount, uint32_t seed )
{
	const float du = Fbm( u, v, p, 3, seed ) - 0.5f, dv = Fbm( u, v, p, 3, seed + 17u ) - 0.5f;
	u += du * amount;
	v += dv * amount;
}

// churned white water: bubbles packed together, with holes
inline void BakeFoam( int side, std::vector< float > &alpha )
{
	alpha.assign( size_t( side ) * size_t( side ), 0.0f );
	for( int y = 0; y < side; ++y )
		for( int x = 0; x < side; ++x )
		{
			float u = ( float( x ) + 0.5f ) / float( side ), v = ( float( y ) + 0.5f ) / float( side );
			const float body = Fbm( u, v, 4, 4, 3u );
			Warp( u, v, 3, 0.08f, 71u );
			float f1, f2, g1, g2;
			Cells( u, v, 8, 11u, f1, f2 );
			Cells( u, v, 19, 29u, g1, g2 );
			const float big = 1.0f - Smooth( 0.0f, 0.26f, f2 - f1 );
			const float fineCells = 1.0f - Smooth( 0.0f, 0.20f, g2 - g1 );
			const float holes = Smooth( 0.10f, 0.42f, g1 );
			const float thick = Smooth( 0.28f, 0.62f, body );
			const float a = thick * ( 0.70f + 0.30f * holes ) + big * 0.40f * ( 0.5f + 0.5f * body ) + fineCells * 0.30f * Smooth( 0.20f, 0.50f, body );
			alpha[ size_t( y ) * size_t( side ) + size_t( x ) ] = Clamp01( a );
		}
}

// foam breaking up: thin lines and streaks with open water between
inline void BakeLace( int side, std::vector< float > &alpha )
{
	alpha.assign( size_t( side ) * size_t( side ), 0.0f );
	for( int y = 0; y < side; ++y )
		for( int x = 0; x < side; ++x )
		{
			float u = ( float( x ) + 0.5f ) / float( side ), v = ( float( y ) + 0.5f ) / float( side );
			const float breakup = Smooth( 0.30f, 0.68f, Fbm( u, v, 4, 3, 5u ) );
			const float shine = Fbm( u, v, 8, 2, 9u );
			Warp( u, v, 3, 0.12f, 83u );
			float f1, f2, g1, g2;
			Cells( u, v, 7, 41u, f1, f2 );
			Cells( u, v, 16, 53u, g1, g2 );
			const float lines = 1.0f - Smooth( 0.0f, 0.09f + 0.06f * shine, f2 - f1 );
			const float fine = 1.0f - Smooth( 0.0f, 0.07f, g2 - g1 );
			const float a = lines * ( 0.25f + 0.75f * breakup ) * ( 0.55f + 0.45f * shine ) + fine * 0.45f * breakup + 0.14f * breakup * breakup;
			alpha[ size_t( y ) * size_t( side ) + size_t( x ) ] = Clamp01( a );
		}
}

}	// namespace WaterClassicWake
