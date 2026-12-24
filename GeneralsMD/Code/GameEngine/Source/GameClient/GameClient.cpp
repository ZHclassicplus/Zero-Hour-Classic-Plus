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

// FILE: GameClient.cpp ////////////////////////////////////////////////////
// Implementation of GameClient singleton
// Author: Michael S. Booth, March 2001
///////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include <chrono>
#include <algorithm>
#include "Platform/SleepMilliseconds.h"
#include "Lib/Clock.h"
#include "GameClient/GameClient.h"
#include <atomic>
#include "Common/QuickSaves.h"		// 2026-12-01
#if !defined(_WIN32)
#include "cpudetect.h"		// getPreloadMemoryStatus, off Windows
#endif

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "Common/ActionManager.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/PerfTimer.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"		// mm27: mmKwaiColumnShroud reads a team's name
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "Common/GameLOD.h"
#include "GameClient/Anim2D.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/CommandXlat.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Diplomacy.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Drawable.h"
#include "GameClient/DrawGroupInfo.h"
#include "GameClient/Eva.h"
#include "GameClient/PlayerColorScheme.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/GameConsole.h"
#include "GameClient/GraphDraw.h"
#include "GameClient/GUICommandTranslator.h"
#include "GameClient/HeaderTemplate.h"
#include "GameClient/HintSpy.h"
#include "GameClient/HotKey.h"
#include "GameClient/IMEManager.h"
#include "GameClient/InGameUI.h"
#include "GameClient/Keyboard.h"
#include "GameClient/LanguageFilter.h"
#include "GameClient/LookAtXlat.h"
#include "GameClient/MetaEvent.h"
#include "GameClient/Mouse.h"
#include "GameClient/ObserverCamera.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/PlaceEventTranslator.h"
#include "GameClient/RayEffect.h"
#include "GameClient/SelectionXlat.h"
#include "GameClient/Shell.h"
#include "GameClient/Snow.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/TerrainLogic.h"
#include "GameClient/View.h"
#include "GameClient/VideoPlayer.h"
#include "GameClient/WindowXlat.h"
#include "GameLogic/FPUControl.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/GhostObject.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "Common/JobSystem.h"
#include "GameClient/PictureClock.h"
#if defined(_M_X64) || defined(__SSE2__)
#include <xmmintrin.h>
#endif
#include "GameLogic/PolygonTrigger.h"		// mm27: the off-map boxes (mmOffMapBoxUpdate)
#include "Common/MapObject.h"						// mm27: MAP_XY_FACTOR, the same
#include "GameLogic/ScriptEngine.h"		// For TheScriptEngine - jkmcd
#include "GameLogic/VictoryConditions.h"
#include "GameNetwork/GameSpy/StagingRoomGameInfo.h"
#include "GameNetwork/Online/OnlineQueues.h"
#include "GameNetwork/Transport.h"
#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

#define DRAWABLE_HASH_SIZE	8192

/// The GameClient singleton instance
GameClient *TheGameClient = NULL;

#ifdef DEBUG_LOGGING
//
// How long the last TheDisplay->DRAW() took.  The engine's frame rate watchdog reports the client
// half of the loop as one number, and that number is two very different things added together: the
// renderer, and everything the client does around it (the window system, the drawables, the UI).
// Splitting the render out is what says which of the two a slow frame is.
//
Real TheClientDrawMS = 0.0f;
#ifdef DEBUG_LOGGING
extern void GameEngine_markPass( const char *what );		// GameEngine.cpp: (2026-12-03) a step of a slow picture
#endif
//
// And the same question one level down, because the renderer's own time is three very different
// things: the 3D scene, the interface drawn over it, and the window system underneath that.
// W3DDisplay and W3DInGameUI fill these in; the watchdog prints them.
//
Real TheSceneDrawMS = 0.0f;			///< W3DDisplay::drawViews() - the world
Real TheUIDrawMS = 0.0f;				///< TheInGameUI->DRAW() - everything over the world
Real TheUIPostDrawMS = 0.0f;		///< InGameUI::postDraw() - the text lists and the world overlays
Real TheWindowRepaintMS = 0.0f;	///< TheWindowManager->winRepaint() - the control bar and dialogs
//
// Particles cost in three places that have nothing in common: the update that ages and emits them
// once a logic frame, the fill that turns each system into quads, and the translucent flush that
// sorts those quads with every other see-through polygon and draws them.  GameEngine adds these up
// over an unattended run and prints HEADLESS PARTICLECOST.
//
Real TheParticleUpdateMS = 0.0f;			///< ParticleSystemManager::update()
Real TheParticleFillMS = 0.0f;				///< W3DParticleSystemManager::doParticles(), the system loop alone
Real TheTranslucentMS = 0.0f;					///< DoParticles() and SortingRendererClass::Flush() together, fill included
UnsignedInt TheTranslucentDraws = 0;	///< draw calls made by the fill and the flush
UnsignedInt TheSortingPolygonsRefused = 0;	///< polygons the sorting pool had no room for, so never drawn
UnsignedInt TheParticlesPastGroupLimit = 0;	///< on-screen particles doParticles cut at MAX_POINTS_PER_GROUP a system
//
// The scene number above is still four different jobs.  The sun's depth pass draws every caster a
// second time, the post chain runs before the health bars, and the bars themselves walk every
// drawable in view.  A slow second that only says "scene" cannot tell those apart.
//
Real TheShadowMapMS = 0.0f;					///< W3DVolumetricShadowManager::renderShadowMap()
Int TheShadowMapCasters = 0;					///< casters that pass submitted
UnsignedInt TheShadowMapDraws = 0;		///< draw calls that pass made
Real ThePostChainMS = 0.0f;						///< Direct3D11_Finish_Scene(), inside the scene timer
Real TheIconDrawMS = 0.0f;						///< health bars and the other drawable icons
UnsignedInt TheSceneDrawCalls = 0;		///< DX8Wrapper draws from Begin_Render through drawViews
//
// The translucent number is still three jobs that fail for different reasons: sorting every
// see-through polygon, copying the sorted vertices into a dynamic buffer, and handing the runs
// to the device.  The copy is where a buffer lock waits.
//
Real TheSortingSortMS = 0.0f;
Real TheSortingCopyMS = 0.0f;
Real TheSortingDrawMS = 0.0f;
UnsignedInt TheSortingEntries = 0;		///< triangles and quads the flushes sorted
//
// (Multi-Core 14b) 2026-11-23: the scene's own parts, for the gameplay profile's question of which
// of them a helper could take: which objects are in view, their every-frame updates, the terrain, the walk
// that hands each visible object to its renderer, and the flush that draws what was handed over.
//
Real TheSceneVisibilityMS = 0.0f;			///< RTS3DScene::Visibility_Check
Real TheSceneFrameUpdateMS = 0.0f;		///< the update list's On_Frame_Update
Real TheSceneTerrainMS = 0.0f;				///< the terrain's Render
Real TheSceneObjectsMS = 0.0f;				///< the visible objects' renderOneObject walk
Real TheSceneFlushMS = 0.0f;					///< RTS3DScene::Flush: the queued meshes and the sorted ones drawn
UnsignedInt TheSceneVisibleObjects = 0;	///< the visible objects the walk went through
#endif

//-------------------------------------------------------------------------------------------------
/** Fog and shroud hide a drawable from the local player, with one exception: a structure the player
	* has just planned.  It clears no shroud of its own, so a base planned out into fog would otherwise
	* disappear the moment it was placed - it stays drawn, as the silhouette of the finished building,
	* until the builder walks over and the work starts for real. */
//-------------------------------------------------------------------------------------------------
Bool GameClient_hiddenByShroud( ObjectShroudStatus status, Bool ownPlacementSilhouette )
{
	if( ownPlacementSilhouette )
		return FALSE;

	return status >= OBJECTSHROUD_FOGGED;
}

//-------------------------------------------------------------------------------------------------
// Mirror Madness mm26: the sea seen past the map's edge (GameClient.h)
//-------------------------------------------------------------------------------------------------
MMSeaView TheMMSeaView = { 0, 0 };

Bool MMSeaView::contains( Real x, Real y ) const
{
	for( Int i = 0; i < count; ++i )
		if( x >= box[ i ][ 0 ] && x <= box[ i ][ 2 ] && y >= box[ i ][ 1 ] && y <= box[ i ][ 3 ] )
			return TRUE;
	return FALSE;
}

/** A thing past the map's edge is in no cell, and the partition calls it shrouded.  In the sea seen out there it is
	* drawn as the nearest cell inside the edge shows - as the ground under it is (W3DShroud::extendSeaView).  For the
	* picture only: what is asked here changes nothing of the logic's. */
static ObjectShroudStatus mmSeaViewShroud( const Object *object, Int playerIndex, ObjectShroudStatus ss )
{
	if( ss != OBJECTSHROUD_SHROUDED || TheMMSeaView.count == 0 || TheTerrainLogic == NULL || ThePartitionManager == NULL )
		return ss;
	const Coord3D *pos = object->getPosition();
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	if( pos->x >= extent.lo.x && pos->x <= extent.hi.x && pos->y >= extent.lo.y && pos->y <= extent.hi.y )
		return ss;		// on the map: the game's own answer
	if( !TheMMSeaView.contains( pos->x, pos->y ) )
		return ss;
	const Real inset = 1.0f;
	Coord3D at = *pos;
	at.x = at.x < extent.lo.x + inset ? extent.lo.x + inset : ( at.x > extent.hi.x - inset ? extent.hi.x - inset : at.x );
	at.y = at.y < extent.lo.y + inset ? extent.lo.y + inset : ( at.y > extent.hi.y - inset ? extent.hi.y - inset : at.y );
	switch( ThePartitionManager->getShroudStatusForPlayer( playerIndex, &at ) )
	{
		case CELLSHROUD_CLEAR:	return OBJECTSHROUD_CLEAR;
		case CELLSHROUD_FOGGED:	return OBJECTSHROUD_FOGGED;
		default:								return OBJECTSHROUD_SHROUDED;
	}
}

/** Mirror Madness mm27: General Kwai's tank columns (teams "MM Kwai Column <n>", AIUpdate.cpp) roll in from past the
	* map's edge, over the land drawn round his map (MMScenery.txt "show border").  Out there a thing is in no cell and the
	* partition calls it shrouded; one of theirs is drawn as seen.  On the map the game's own answer stands.  For the
	* picture only: what is asked here changes nothing of the logic's. */
static ObjectShroudStatus mmKwaiColumnShroud( const Object *object, ObjectShroudStatus ss )
{
	if( ss != OBJECTSHROUD_SHROUDED || TheTerrainLogic == NULL )
		return ss;
	const Team *team = object->getTeam();
	if( team == NULL || !team->getName().startsWith( "MM Kwai Column " ) )
		return ss;
	const Coord3D *pos = object->getPosition();
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	if( pos->x >= extent.lo.x && pos->x <= extent.hi.x && pos->y >= extent.lo.y && pos->y <= extent.hi.y )
		return ss;
	return OBJECTSHROUD_CLEAR;
}

/** A ship of hers made out there (her groups appear past the edge as they set off, olympia.py "Sail") comes up out of
	* the sea's haze over two seconds instead of standing there all at once.  One that sailed or flew out from the map,
	* drawn clear before, does not. */
static std::set< DrawableID > s_mmSeaViewSeen;
static void mmSeaViewFadeIn( Drawable *draw )
{
	if( s_mmSeaViewSeen.size() > 4096 )
		s_mmSeaViewSeen.clear();
	if( !s_mmSeaViewSeen.insert( draw->getID() ).second )
		return;
	if( draw->getShroudClearFrame() == 0 )
		draw->fadeIn( 2 * LOGICFRAMES_PER_SECOND );
}

void MMSeaView_forget( void )
{
	s_mmSeaViewSeen.clear();
}

//-------------------------------------------------------------------------------------------------
// Mirror Madness mm27: the black box over an off-map corner (GameClient.h)
//-------------------------------------------------------------------------------------------------
MMOffMapBox TheMMOffMapBox;

static const char MM_BOX_PREFIX[] = "MM Off Map Box";
static const Real MM_BOX_HEIGHT = 60.0f;		///< the lid over the ground, unless the name says: over the tallest house there (FarmHouse, 50)
static const Real MM_BOX_STEP = 40.0f;			///< the lid's cells, about
static const Real MM_BOX_FOOT = 20.0f;			///< a wall starts this far under the lowest ground round its corner

Bool MMOffMapBox::covers( Real x, Real y, Real z ) const
{
	for( Int b = 0; b < count; ++b )
	{
		const Box &k = box[ b ];
		if( x < k.x0 || x >= k.x1 || y < k.y0 || y >= k.y1 || !k.inside( x, y ) )
			continue;
		Int i = (Int)floorf( ( x - k.x0 ) / k.stepX );
		Int j = (Int)floorf( ( y - k.y0 ) / k.stepY );
		i = i < 0 ? 0 : ( i >= k.nx ? k.nx - 1 : i );
		j = j < 0 ? 0 : ( j >= k.ny ? k.ny - 1 : j );
		const Int row = k.nx + 1;
		const Real *corner = &k.lid[ j * row + i ];
		Real lid = corner[ 0 ];
		if( corner[ 1 ] > lid )
			lid = corner[ 1 ];
		if( corner[ row ] > lid )
			lid = corner[ row ];
		if( corner[ row + 1 ] > lid )
			lid = corner[ row + 1 ];
		if( z < lid )
			return TRUE;
	}
	return FALSE;
}

// a point of a cut box: x, y, its lid, its foot
struct MMBoxPoint { Real x, y, lid, foot; };

static Real mmBoxSide( const MMOffMapBox::Box &k, const MMBoxPoint &p )
{
	return k.cutX * p.x + k.cutY * p.y - k.cutC;
}

static MMBoxPoint mmBoxCorner( const MMOffMapBox::Box &k, Int i, Int j )
{
	const Int row = k.nx + 1;
	MMBoxPoint p;
	p.x = k.x0 + i * k.stepX;
	p.y = k.y0 + j * k.stepY;
	p.lid = k.lid[ (size_t)j * row + i ];
	p.foot = k.foot[ (size_t)j * row + i ];
	return p;
}

/// where the slant crosses from a to b
static MMBoxPoint mmBoxCrossing( const MMOffMapBox::Box &k, const MMBoxPoint &a, const MMBoxPoint &b )
{
	const Real sa = mmBoxSide( k, a ), sb = mmBoxSide( k, b );
	const Real t = sa == sb ? 0.0f : sa / ( sa - sb );
	MMBoxPoint p;
	p.x = a.x + t * ( b.x - a.x );
	p.y = a.y + t * ( b.y - a.y );
	p.lid = a.lid + t * ( b.lid - a.lid );
	p.foot = a.foot + t * ( b.foot - a.foot );
	return p;
}

/// the lid and the foot between a cut box's corners (exact on its lines: the lid's own edges there)
static MMBoxPoint mmBoxAt( const MMOffMapBox::Box &k, Real x, Real y )
{
	Real fx = ( x - k.x0 ) / k.stepX, fy = ( y - k.y0 ) / k.stepY;
	Int i = (Int)floorf( fx ), j = (Int)floorf( fy );
	i = i < 0 ? 0 : ( i >= k.nx ? k.nx - 1 : i );
	j = j < 0 ? 0 : ( j >= k.ny ? k.ny - 1 : j );
	fx -= i;
	fy -= j;
	const MMBoxPoint a = mmBoxCorner( k, i, j ), b = mmBoxCorner( k, i + 1, j ), c = mmBoxCorner( k, i, j + 1 ), d = mmBoxCorner( k, i + 1, j + 1 );
	MMBoxPoint p;
	p.x = x;
	p.y = y;
	p.lid = ( a.lid * ( 1 - fx ) + b.lid * fx ) * ( 1 - fy ) + ( c.lid * ( 1 - fx ) + d.lid * fx ) * fy;
	p.foot = ( a.foot * ( 1 - fx ) + b.foot * fx ) * ( 1 - fy ) + ( c.foot * ( 1 - fx ) + d.foot * fx ) * fy;
	return p;
}

/// one of a box's edge corners in turn, all the way round from (0, 0) (as W3DScene.cpp walks them)
static void mmBoxEdgeCorner( const MMOffMapBox::Box &k, Int s, Int &i, Int &j )
{
	if( s <= k.nx )
	{	i = s; j = 0; }
	else if( s <= k.nx + k.ny )
	{	i = k.nx; j = s - k.nx; }
	else if( s <= 2 * k.nx + k.ny )
	{	i = k.nx - ( s - k.nx - k.ny ); j = k.ny; }
	else
	{	i = 0; j = k.ny - ( s - 2 * k.nx - k.ny ); }
}

static void mmBoxPushWall( std::vector< Real > &wall, const MMBoxPoint &p )
{
	wall.push_back( p.x );
	wall.push_back( p.y );
	wall.push_back( p.foot );
	wall.push_back( p.lid );
}

/** A cut box (mm30): its lid's cells cut along the slant, and the loop of its walls - its edges inside the slant, and
	* along the slant from where the edge leaves the inside to where it comes back, at each line of the lid's cells it
	* crosses, so the wall's top is the lid's own edge.  FALSE if the slant leaves no box. */
static Bool mmOffMapBoxCut( MMOffMapBox::Box &k )
{
	k.lidTris.clear();
	k.wall.clear();
	for( Int j = 0; j < k.ny; ++j )
		for( Int i = 0; i < k.nx; ++i )
		{
			const MMBoxPoint quad[ 4 ] = { mmBoxCorner( k, i, j ), mmBoxCorner( k, i + 1, j ), mmBoxCorner( k, i + 1, j + 1 ),
																		 mmBoxCorner( k, i, j + 1 ) };
			MMBoxPoint kept[ 8 ];
			Int n = 0;
			for( Int c = 0; c < 4; ++c )
			{
				const MMBoxPoint &a = quad[ c ], &b = quad[ ( c + 1 ) % 4 ];
				const Bool aIn = mmBoxSide( k, a ) <= 0.0f, bIn = mmBoxSide( k, b ) <= 0.0f;
				if( aIn )
					kept[ n++ ] = a;
				if( aIn != bIn )
					kept[ n++ ] = mmBoxCrossing( k, a, b );
			}
			for( Int f = 1; f + 1 < n; ++f )
			{
				const MMBoxPoint *tri[ 3 ] = { &kept[ 0 ], &kept[ f ], &kept[ f + 1 ] };
				for( Int v = 0; v < 3; ++v )
				{
					k.lidTris.push_back( tri[ v ]->x );
					k.lidTris.push_back( tri[ v ]->y );
					k.lidTris.push_back( tri[ v ]->lid );
				}
			}
		}

	const Int around = 2 * ( k.nx + k.ny );
	Int start = -1;
	for( Int s = 0; s < around && start < 0; ++s )
	{
		Int i, j;
		mmBoxEdgeCorner( k, s, i, j );
		if( mmBoxSide( k, mmBoxCorner( k, i, j ) ) <= 0.0f )
			start = s;
	}
	if( start < 0 || k.lidTris.empty() )
		return FALSE;
	Bool in = TRUE;
	MMBoxPoint left, prev;
	for( Int q = 0; q <= around; ++q )
	{
		Int i, j;
		mmBoxEdgeCorner( k, ( start + q ) % around, i, j );
		const MMBoxPoint p = mmBoxCorner( k, i, j );
		const Bool pIn = mmBoxSide( k, p ) <= 0.0f;
		if( q > 0 && in && !pIn )
		{
			left = mmBoxCrossing( k, prev, p );
			mmBoxPushWall( k.wall, left );
			in = FALSE;
		}
		else if( q > 0 && !in && pIn )
		{
			// back inside: along the slant from where the edge left, at each line of the lid's cells
			const MMBoxPoint back = mmBoxCrossing( k, prev, p );
			std::vector< Real > at;
			const Real dx = back.x - left.x, dy = back.y - left.y;
			for( Int line = 0; line <= k.nx && fabs( dx ) > 1.0e-3f; ++line )
			{
				const Real t = ( k.x0 + line * k.stepX - left.x ) / dx;
				if( t > 0.0f && t < 1.0f )
					at.push_back( t );
			}
			for( Int line = 0; line <= k.ny && fabs( dy ) > 1.0e-3f; ++line )
			{
				const Real t = ( k.y0 + line * k.stepY - left.y ) / dy;
				if( t > 0.0f && t < 1.0f )
					at.push_back( t );
			}
			std::sort( at.begin(), at.end() );
			for( size_t a = 0; a < at.size(); ++a )
				mmBoxPushWall( k.wall, mmBoxAt( k, left.x + at[ a ] * dx, left.y + at[ a ] * dy ) );
			mmBoxPushWall( k.wall, back );
			in = TRUE;
		}
		if( in && q < around )
			mmBoxPushWall( k.wall, p );
		prev = p;
	}
	return k.wall.size() >= 12;
}

static Bool s_mmBoxRead = FALSE;
static AsciiString s_mmBoxMap;
static const PolygonTrigger *s_mmBoxPolygons = NULL;

/** The boxes of the map in play, from its "MM Off Map Box" polygons: each the polygon's bounds inside the map, with a lid
	* the height its name gives (60 without) over the highest ground within a lid's cell of each corner - the ground is
	* flat triangles between the map's points, so the lid stands that much over all of it - and walls from under the lowest
	* ground round each corner up to the lid.  None between games. */
static void mmOffMapBoxUpdate( void )
{
	const Bool inGame = TheGameLogic != NULL && TheTerrainLogic != NULL && TheGlobalData != NULL
		&& TheGameLogic->isInGame() && !TheGameLogic->isInShellGame();
	if( !inGame )
	{
		if( TheMMOffMapBox.count > 0 )
		{
			TheMMOffMapBox.count = 0;
			++TheMMOffMapBox.generation;
		}
		s_mmBoxRead = FALSE;
		return;
	}
	const PolygonTrigger *polygons = PolygonTrigger::getFirstPolygonTrigger();
	if( s_mmBoxRead && s_mmBoxMap == TheGlobalData->m_mapName && s_mmBoxPolygons == polygons )
		return;
	s_mmBoxRead = TRUE;
	s_mmBoxMap = TheGlobalData->m_mapName;
	s_mmBoxPolygons = polygons;
	TheMMOffMapBox.count = 0;
	++TheMMOffMapBox.generation;

	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent( &extent );		// the map's largest bounds, whichever is in play
	for( const PolygonTrigger *t = polygons; t != NULL && TheMMOffMapBox.count < MMOffMapBox::MAX_BOXES; t = t->getNext() )
	{
		const AsciiString name = t->getTriggerName();
		if( !name.startsWith( MM_BOX_PREFIX ) || t->getNumPoints() < 3 )
			continue;
		Real height = MM_BOX_HEIGHT;
		const Real asked = (Real)atof( name.str() + strlen( MM_BOX_PREFIX ) );
		if( asked > 0.0f )
			height = asked;
		Real x0 = 1.0e9f, y0 = 1.0e9f, x1 = -1.0e9f, y1 = -1.0e9f;
		for( Int p = 0; p < t->getNumPoints(); ++p )
		{
			const ICoord3D *point = t->getPoint( p );
			x0 = point->x < x0 ? (Real)point->x : x0;
			y0 = point->y < y0 ? (Real)point->y : y0;
			x1 = point->x > x1 ? (Real)point->x : x1;
			y1 = point->y > y1 ? (Real)point->y : y1;
		}
		x0 = x0 < extent.lo.x ? extent.lo.x : x0;
		y0 = y0 < extent.lo.y ? extent.lo.y : y0;
		x1 = x1 > extent.hi.x ? extent.hi.x : x1;
		y1 = y1 > extent.hi.y ? extent.hi.y : y1;
		if( x1 - x0 < MAP_XY_FACTOR || y1 - y0 < MAP_XY_FACTOR )
			continue;

		MMOffMapBox::Box &k = TheMMOffMapBox.box[ TheMMOffMapBox.count ];
		// mm30: one slanted edge cuts it - its inside the side the area's other corners are on
		k.cut = FALSE;
		k.lidTris.clear();
		k.wall.clear();
		for( Int p = 0; p < t->getNumPoints() && !k.cut; ++p )
		{
			const ICoord3D *a = t->getPoint( p ), *b = t->getPoint( ( p + 1 ) % t->getNumPoints() );
			const Real dx = (Real)( b->x - a->x ), dy = (Real)( b->y - a->y );
			if( fabs( dx ) < 1.0f || fabs( dy ) < 1.0f )
				continue;
			const Real len = sqrtf( dx * dx + dy * dy );
			Real ux = dy / len, uy = -dx / len;
			Real c = ux * a->x + uy * a->y;
			Real farthest = 0.0f;		// the corner farthest from the slant shows its inside
			for( Int q = 0; q < t->getNumPoints(); ++q )
			{
				const ICoord3D *o = t->getPoint( q );
				const Real s = ux * o->x + uy * o->y - c;
				farthest = fabs( s ) > fabs( farthest ) ? s : farthest;
			}
			if( farthest > 0.0f )
			{
				ux = -ux;
				uy = -uy;
				c = -c;
			}
			k.cut = TRUE;
			k.cutX = ux;
			k.cutY = uy;
			k.cutC = c;
		}
		k.x0 = x0;
		k.y0 = y0;
		k.x1 = x1;
		k.y1 = y1;
		k.nx = (Int)ceilf( ( x1 - x0 ) / MM_BOX_STEP );
		k.ny = (Int)ceilf( ( y1 - y0 ) / MM_BOX_STEP );
		k.nx = k.nx < 1 ? 1 : ( k.nx > MMOffMapBox::MAX_SIDE ? MMOffMapBox::MAX_SIDE : k.nx );
		k.ny = k.ny < 1 ? 1 : ( k.ny > MMOffMapBox::MAX_SIDE ? MMOffMapBox::MAX_SIDE : k.ny );
		k.stepX = ( x1 - x0 ) / k.nx;
		k.stepY = ( y1 - y0 ) / k.ny;

		// the ground at the map's own points, over the box and a lid's cell round it
		const Int gx0 = (Int)floorf( ( x0 - k.stepX ) / MAP_XY_FACTOR ), gx1 = (Int)ceilf( ( x1 + k.stepX ) / MAP_XY_FACTOR );
		const Int gy0 = (Int)floorf( ( y0 - k.stepY ) / MAP_XY_FACTOR ), gy1 = (Int)ceilf( ( y1 + k.stepY ) / MAP_XY_FACTOR );
		const Int gw = gx1 - gx0 + 1;
		std::vector< Real > ground( (size_t)gw * (size_t)( gy1 - gy0 + 1 ) );
		for( Int gy = gy0; gy <= gy1; ++gy )
			for( Int gx = gx0; gx <= gx1; ++gx )
				ground[ (size_t)( gy - gy0 ) * gw + ( gx - gx0 ) ] = TheTerrainLogic->getGroundHeight( gx * MAP_XY_FACTOR, gy * MAP_XY_FACTOR );

		const Int row = k.nx + 1;
		k.lid.assign( (size_t)row * ( k.ny + 1 ), 0.0f );
		k.foot.assign( (size_t)row * ( k.ny + 1 ), 0.0f );
		Real lowestLid = 1.0e9f, highestLid = -1.0e9f;
		for( Int j = 0; j <= k.ny; ++j )
		{
			const Real cy = y0 + j * k.stepY;
			for( Int i = 0; i <= k.nx; ++i )
			{
				const Real cx = x0 + i * k.stepX;
				// the lid: over the box's own ground within a cell of the corner
				const Int ax = (Int)floorf( ( cx - k.stepX > x0 ? cx - k.stepX : x0 ) / MAP_XY_FACTOR );
				const Int bx = (Int)ceilf( ( cx + k.stepX < x1 ? cx + k.stepX : x1 ) / MAP_XY_FACTOR );
				const Int ay = (Int)floorf( ( cy - k.stepY > y0 ? cy - k.stepY : y0 ) / MAP_XY_FACTOR );
				const Int by = (Int)ceilf( ( cy + k.stepY < y1 ? cy + k.stepY : y1 ) / MAP_XY_FACTOR );
				Real highest = -1.0e9f;
				for( Int gy = ay; gy <= by; ++gy )
					for( Int gx = ax; gx <= bx; ++gx )
					{
						const Real g = ground[ (size_t)( gy - gy0 ) * gw + ( gx - gx0 ) ];
						highest = g > highest ? g : highest;
					}
				// the foot: under the lowest ground within a cell of the corner, in the box or out of it
				const Int fx0 = (Int)floorf( ( cx - k.stepX ) / MAP_XY_FACTOR ), fx1 = (Int)ceilf( ( cx + k.stepX ) / MAP_XY_FACTOR );
				const Int fy0 = (Int)floorf( ( cy - k.stepY ) / MAP_XY_FACTOR ), fy1 = (Int)ceilf( ( cy + k.stepY ) / MAP_XY_FACTOR );
				Real lowest = 1.0e9f;
				for( Int gy = fy0; gy <= fy1; ++gy )
					for( Int gx = fx0; gx <= fx1; ++gx )
					{
						const Real g = ground[ (size_t)( gy - gy0 ) * gw + ( gx - gx0 ) ];
						lowest = g < lowest ? g : lowest;
					}
				k.lid[ (size_t)j * row + i ] = highest + height;
				k.foot[ (size_t)j * row + i ] = lowest - MM_BOX_FOOT;
				lowestLid = highest + height < lowestLid ? highest + height : lowestLid;
				highestLid = highest + height > highestLid ? highest + height : highestLid;
			}
		}
		if( k.cut && !mmOffMapBoxCut( k ) )
		{
			DEBUG_LOG(( "MM OFF MAP BOX: '%s' cut away whole, left out\n", name.str() ));
			continue;
		}
		++TheMMOffMapBox.count;
		DEBUG_LOG(( "MM OFF MAP BOX: '%s' (%.0f,%.0f)-(%.0f,%.0f), %dx%d cells, lid %.0f over the ground (%.0f to %.0f)%s\n",
			name.str(), x0, y0, x1, y1, k.nx, k.ny, height, lowestLid, highestLid, k.cut ? ", cut along a slant" : "" ));
		if( k.cut )
			DEBUG_LOG(( "MM OFF MAP BOX: the slant %.4f x + %.4f y <= %.1f, %d lid triangles, %d wall points\n",
				k.cutX, k.cutY, k.cutC, (Int)( k.lidTris.size() / 9 ), (Int)( k.wall.size() / 4 ) ));
	}
}

/** What stands under the lid of an off-map box is drawn as the shroud hides a thing: not at all, nor its shadow, its
	* marks or its particles.  For the picture only: what is asked here changes nothing of the logic's. */
static ObjectShroudStatus mmOffMapBoxShroud( const Drawable *draw, ObjectShroudStatus ss )
{
	if( TheMMOffMapBox.count == 0 )
		return ss;
	const Coord3D *pos = draw->getPosition();
	return TheMMOffMapBox.covers( pos->x, pos->y, pos->z ) ? OBJECTSHROUD_SHROUDED : ss;
}

/// (G282) what the fog notes of all drawables were last made for (checkShroudStep says why they are kept)
struct FogNotes
{
	UnsignedInt frame = 0;
	UnsignedInt logicFrame = 0;
	UnsignedInt turn = 0;				///< the drawable array's
	UnsignedInt newestID = 0;
	Int playerIndex = -1;
	Bool good = FALSE;
};
static FogNotes s_fogNotes;

//-------------------------------------------------------------------------------------------------
GameClient::GameClient()
{

	// zero our translator list
	for( Int i = 0; i < MAX_CLIENT_TRANSLATORS; i++ )
		m_translators[ i ] = TRANSLATOR_ID_INVALID;
	m_numTranslators = 0;
	m_commandTranslator = NULL;
	
	// Added By Sadullah Nader
	// Initializations missing and needed
	m_drawableTOC.clear();
	//
	m_textBearingDrawableList.clear();

	m_frame = 0;

	m_drawableList = NULL;
	
	m_nextDrawableID = (DrawableID)1;
	TheDrawGroupInfo = new DrawGroupInfo;
}

//std::vector<std::string>	preloadTextureNamesGlobalHack;
//std::vector<std::string>	preloadTextureNamesGlobalHack2;

//-------------------------------------------------------------------------------------------------
GameClient::~GameClient()
{
	delete TheGameConsole;
	TheGameConsole = NULL;

#ifdef PERF_TIMERS
	delete TheGraphDraw;
	TheGraphDraw = NULL;
#endif

	if (TheDrawGroupInfo) 
	{
		delete TheDrawGroupInfo;
		TheDrawGroupInfo = NULL;
	}

	// clear any drawable TOC we might have
	m_drawableTOC.clear();

	//DEBUG_LOG(("Preloaded texture files ------------------------------------------\n"));
	//for (Int oog=0; oog<preloadTextureNamesGlobalHack2.size(); ++oog)
	//{
	//	DEBUG_LOG(("%s\n", preloadTextureNamesGlobalHack2[oog]));
	//}
	//DEBUG_LOG(("------------------------------------------------------------------\n"));
	//for (oog=0; oog<preloadTextureNamesGlobalHack.size(); ++oog)
	//{
	//	DEBUG_LOG(("%s\n", preloadTextureNamesGlobalHack[oog]));
	//}
	//DEBUG_LOG(("End Texture files ------------------------------------------------\n"));
	if(TheCampaignManager)
		delete TheCampaignManager;
	TheCampaignManager = NULL;

	// destroy all Drawables
	Drawable *draw, *nextDraw;
	for( draw = m_drawableList; draw; draw = nextDraw )
	{
		nextDraw = draw->getNextDrawable();
		destroyDrawable( draw );
	}
	m_drawableList = NULL;
	forgetDrawableArray();		// (G102)
	flushDestroyedDrawables();

	// delete the ray effects
	delete TheRayEffects;
	TheRayEffects = NULL;

	// delete the hot key manager
	delete TheHotKeyManager;
	TheHotKeyManager = NULL;

	// destroy the in-game user interface
	delete TheInGameUI;
	TheInGameUI = NULL;

	delete TheChallengeGenerals;
	TheChallengeGenerals = NULL;

	// delete the shell
	delete TheShell;
	TheShell = NULL;

	delete TheIMEManager;
	TheIMEManager = NULL;

	// delete window manager
	delete TheWindowManager;
	TheWindowManager = NULL;

	// delete the font library
	TheFontLibrary->reset();
	delete TheFontLibrary;
	TheFontLibrary = NULL;

	delete TheMouse;
	TheMouse = NULL;

	///@todo :  TheTerrainVisual used to be the first thing destroyed.
	//I had to put in here so that drawables free their track marks before
	//the terrain visual deletes the track laying system. MW

	// destroy the terrain visual representation
	delete TheTerrainVisual;
	TheTerrainVisual = NULL;

	// destroy the display
	delete TheDisplay;
	TheDisplay = NULL;

	delete TheHeaderTemplateManager;
	TheHeaderTemplateManager = NULL;
	
	delete TheLanguageFilter;
	TheLanguageFilter = NULL;

	delete TheVideoPlayer;
	TheVideoPlayer = NULL;

	// destroy all translators
	for( Int i = 0; i < m_numTranslators; i++ )
		TheMessageStream->removeTranslator( m_translators[ i ] );	
	m_numTranslators = 0;
	m_commandTranslator = NULL;

	delete TheAnim2DCollection;
	TheAnim2DCollection = NULL;	

	delete TheMappedImageCollection;
	TheMappedImageCollection = NULL;	
	
	delete TheKeyboard;
	TheKeyboard = NULL;

	delete TheDisplayStringManager;
	TheDisplayStringManager = NULL;

	delete TheEva;
	TheEva = NULL;

	delete TheSnowManager;
	TheSnowManager = NULL;

}  // end ~GameClient

//-------------------------------------------------------------------------------------------------
/** Initialize resources for the game client */
//-------------------------------------------------------------------------------------------------
void GameClient::init( void )
{

	setFrameRate(MSEC_PER_LOGICFRAME_REAL);		// from GameCommon.h... tell W3D what our expected framerate is

	INI ini;
	// Load the DrawGroupInfo here, before the Display Manager is loaded.
	ini.load("Data\\INI\\DrawGroupInfo.ini", INI_LOAD_OVERWRITE, NULL);
	
	// Override the ini values with localized versions:
	if (TheGlobalLanguageData && TheGlobalLanguageData->m_drawGroupInfoFont.name.isNotEmpty())
	{
		TheDrawGroupInfo->m_fontName = TheGlobalLanguageData->m_drawGroupInfoFont.name;
		TheDrawGroupInfo->m_fontSize = TheGlobalLanguageData->m_drawGroupInfoFont.size;
		TheDrawGroupInfo->m_fontIsBold = TheGlobalLanguageData->m_drawGroupInfoFont.bold;
	}

	// create the display string factory
	TheDisplayStringManager = createDisplayStringManager();
	if( TheDisplayStringManager )	{
		TheDisplayStringManager->init();
		TheDisplayStringManager->setName("TheDisplayStringManager");
	}
	
	// create the keyboard
	TheKeyboard = createKeyboard();
	TheKeyboard->init();
	TheKeyboard->setName("TheKeyboard");

	// allocate and load image collection for the GUI and just load the 256x256 ones for now
	UnsignedInt since = Clock_Milliseconds();		// (G533) which part of this takes how long
	TheMappedImageCollection = MSGNEW("GameClientSubsystem") ImageCollection;
	TheMappedImageCollection->load( 512 );
	LogStageClock( "START", "...of it the list of the interface's pictures", since );

	// now that we have all the images loaded ... load any animation definitions from those images
	TheAnim2DCollection = MSGNEW("GameClientSubsystem") Anim2DCollection;
	TheAnim2DCollection->init();
 	TheAnim2DCollection->setName("TheAnim2DCollection");

	// register message translators
	if( TheMessageStream )
	{

		//
		// NOTE: Make sure m_translators[] is large enough to accomodate all the translators you
		// are loading here.  See MAX_CLIENT_TRANSLATORS
		//

		// since we only allocate one of each, don't bother pooling 'em
		// ahead of the window system, so the console owns the key above Tab and every key it types
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") GameConsoleTranslator, 5 );
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") WindowTranslator,     10 );
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") MetaEventTranslator,	20 );
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") HotKeyTranslator,	25 );
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") PlaceEventTranslator,	30 );
		m_translators[ m_numTranslators++ ] = TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") GUICommandTranslator, 40 );
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") SelectionTranslator,	50 );
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") LookAtTranslator,			60 );
		m_translators[ m_numTranslators ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") CommandTranslator,		70 );
		// we keep a pointer to the command translator because it's useful
		m_commandTranslator = (CommandTranslator *)TheMessageStream->findTranslator( m_translators[ m_numTranslators++ ] );
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") HintSpyTranslator,		100 );

		//
		// the client message translator should probably remain as the last reaction of the
		// client before the messages are given to the network for processing.  This
		// lets all systems in the client give events that can be processed by the
		// client message translator
		//
		m_translators[ m_numTranslators++ ] =	TheMessageStream->attachTranslator( MSGNEW("GameClientSubsystem") GameClientMessageDispatcher, 999999999 );

	}  

	// create the font library
	TheFontLibrary = createFontLibrary();
	if( TheFontLibrary )
		TheFontLibrary->init();

	// create the mouse
	TheMouse = createMouse();
	TheMouse->parseIni();
	TheMouse->initCursorResources();
 	TheMouse->setName("TheMouse");

	// instantiate the display
	since = Clock_Milliseconds();
	TheDisplay = createGameDisplay();
	if( TheDisplay ) {
		TheDisplay->init();
 		TheDisplay->setName("TheDisplay");
	}
	LogStageClock( "START", "...of it the display", since );
	{
		extern void LoadScreen_showGround( void );		// (G525) in a run that was handed a match the window is black no longer than this
		LoadScreen_showGround();
	}
	since = Clock_Milliseconds();
	
	TheHeaderTemplateManager = MSGNEW("GameClientSubsystem") HeaderTemplateManager;
	if(TheHeaderTemplateManager){
		TheHeaderTemplateManager->init();
	}

	// create the window manager
	TheWindowManager = createWindowManager();
	if( TheWindowManager )
	{

		TheWindowManager->init();
 		TheWindowManager->setName("TheWindowManager");
//		TheWindowManager->initTestGUI();

	}  // end if

	// create the IME manager
	TheIMEManager = CreateIMEManagerInterface();
	if ( TheIMEManager )
	{
		TheIMEManager->init();
 		TheIMEManager->setName("TheIMEManager");
	}

	// create the shell
	TheShell = MSGNEW("GameClientSubsystem") Shell;
	if( TheShell ) {
		TheShell->init();
 		TheShell->setName("TheShell");
	}

	LogStageClock( "START", "...of it the windows and the menus' frame", since );

	// instantiate the in-game user interface
	since = Clock_Milliseconds();
	TheInGameUI = createInGameUI();
	if( TheInGameUI ) {
		TheInGameUI->init();
 		TheInGameUI->setName("TheInGameUI");
	}
	LogStageClock( "START", "...of it the interface of a match", since );
	since = Clock_Milliseconds();

 	TheChallengeGenerals = createChallengeGenerals();
 	if( TheChallengeGenerals ) {
 		TheChallengeGenerals->init();
 	}

	TheHotKeyManager = MSGNEW("GameClientSubsystem") HotKeyManager;
	if( TheHotKeyManager ) {
		TheHotKeyManager->init();
 		TheHotKeyManager->setName("TheHotKeyManager");
	}

	// instantiate the terrain visual display
	TheTerrainVisual = createTerrainVisual();
	if( TheTerrainVisual ) {
		TheTerrainVisual->init();
 		TheTerrainVisual->setName("TheTerrainVisual");
	}

	// allocate the ray effects manager
	TheRayEffects = MSGNEW("GameClientSubsystem") RayEffectSystem;
	if( TheRayEffects )	{
		TheRayEffects->init();
 		TheRayEffects->setName("TheRayEffects");
	}

	TheMouse->init();	//finish initializing the mouse.

	// set the limits of the mouse now that we've created the display and such
	if( TheMouse )
	{
		TheMouse->setPosition( 0, 0 );
		TheMouse->setMouseLimits();
 		TheMouse->setName("TheMouse");
	}  // end if

	LogStageClock( "START", "...of it the keys, the ground's drawing and the mouse", since );

	// create the video player
	since = Clock_Milliseconds();
	TheVideoPlayer = createVideoPlayer();
	if ( TheVideoPlayer )
	{
		TheVideoPlayer->init();
 		TheVideoPlayer->setName("TheVideoPlayer");
	}

	// create the language filter.
	TheLanguageFilter = createLanguageFilter();
	if (TheLanguageFilter)
	{
		TheLanguageFilter->init();
 		TheLanguageFilter->setName("TheLanguageFilter");
	}

	TheCampaignManager = MSGNEW("GameClientSubsystem") CampaignManager;
	TheCampaignManager->init();

	TheEva = MSGNEW("GameClientSubsystem") Eva;
	TheEva->init();
 	TheEva->setName("TheEva");

	TheDisplayStringManager->postProcessLoad();

	TheSnowManager = createSnowManager();
	if (TheSnowManager)
	{
		TheSnowManager->init();
		TheSnowManager->setName("TheSnowManager");
	}

	LogStageClock( "START", "...of it the films, the missions and the voices", since );

#ifdef PERF_TIMERS
	TheGraphDraw = new GraphDraw;
#endif

	TheGameConsole = new GameConsole;

}  // end init

//-------------------------------------------------------------------------------------------------
/** Reset the game client for a new game */
void GameClient::reset( void )
{
	s_fogNotes.good = FALSE;		// (G282)
	Drawable *draw;
//	m_drawableHash.clear();
//	m_drawableHash.resize(DRAWABLE_HASH_SIZE);

	m_drawableVector.clear();
	m_drawableVector.resize(DRAWABLE_HASH_SIZE, NULL);

	// last frame's health bars belong to the map we are leaving
	m_healthBarPickList.clear();

	// and so does the colour table: it is built out of a roster and a set of alliances that the
	// next map will not have
	invalidatePlayerColorScheme();

	// need to reset the in game UI to clear drawables before they are destroyed
	TheInGameUI->reset();

	// the team keys pressed in the match we are leaving will never land, and the next one counts
	// its frames from zero again (init attaches no translators without a message stream)
	if (TheSelectionTranslator)
		TheSelectionTranslator->forgetPendingSquads();

	// destroy all Drawables.  The clear-game tick resets from inside the tick, where what the tick
	// destroyed before it stays on the list until the sync point; destroying one of those again queued
	// it twice, and the flush below deleted it twice: the "Pure virtual function called" box on
	// leaving a match.
	std::vector<Drawable *> listed;
	for( draw = m_drawableList; draw; draw = draw->getNextDrawable() )
	{
		if( std::find( m_destroyedInTick.begin(), m_destroyedInTick.end(), draw ) == m_destroyedInTick.end() )
			listed.push_back( draw );
	}
	for( size_t i = 0; i < listed.size(); ++i )
		destroyDrawable( listed[ i ] );
	// the clear-game tick resets from inside the tick: what it made before that was never linked
	for( size_t i = 0; i < m_madeInTick.size(); ++i )
	{
		if( std::find( m_destroyedInTick.begin(), m_destroyedInTick.end(), m_madeInTick[ i ] ) == m_destroyedInTick.end() )
			destroyDrawable( m_madeInTick[ i ] );
	}
	m_madeInTick.clear();
	m_drawableList = NULL;
	forgetDrawableArray();		// (G102) before the flush below deletes what the tick left listed
	// the clear-game tick resets from inside the tick, and what it and the ticks before left goes
	// before the scene does
	flushDestroyedDrawables();

	TheDisplay->reset();
	TheTerrainVisual->reset();
	TheRayEffects->reset();
	TheVideoPlayer->reset();
	TheEva->reset();
	if (TheSnowManager)
		TheSnowManager->reset();

	// clear any drawable TOC we might have
	m_drawableTOC.clear();

}  // end reset

/** -----------------------------------------------------------------------------------------------
 * Return a new unique object id.
 */
DrawableID GameClient::allocDrawableID( void )
{
	/// @todo Find unused value in current set
	DrawableID ret = m_nextDrawableID;
	m_nextDrawableID = (DrawableID)((UnsignedInt)m_nextDrawableID + 1);
	return ret;
}

/** -----------------------------------------------------------------------------------------------
 * Given a drawable, register it with the GameClient and give it a unique ID.
 */
void GameClient::registerDrawable( Drawable *draw )
{

	// assign this drawable a unique ID, this will add it to the fast lookup table too
	draw->setID( allocDrawableID() );

	// LOGIC-THREAD.md phase 3: the list and the lookup do not change inside a tick, which the render
	// will run beside.  What a tick makes waits in m_madeInTick (addDrawableToLookupTable put it there)
	// for linkDrawablesOfTick, and only the tick's own lookups find it before that.
	if( Drawable::tickDefersLifetime() )
		return;

	// add the drawable to the master list
	linkDrawable( draw );

}  // end registerDrawable

//-------------------------------------------------------------------------------------------------
/** (G102) The master list and its array change together, only here and in unlinkDrawable: on the main
	* thread, outside a tick (registerDrawable and destroyDrawable defer what a tick does to
	* linkDrawablesOfTick). */
void GameClient::linkDrawable( Drawable *draw )
{
	draw->prependToList( &m_drawableList );
	draw->friend_setClientArrayIndex( (Int)m_drawableArray.size() );
	m_drawableArray.push_back( draw );
}

void GameClient::unlinkDrawable( Drawable *draw )
{
	draw->removeFromList( &m_drawableList );
	const Int index = draw->friend_getClientArrayIndex();
	if( index >= 0 && index < (Int)m_drawableArray.size() && m_drawableArray[ index ] == draw )
	{
		m_drawableArray[ index ] = NULL;
		++m_drawableArrayHoles;
	}
	draw->friend_setClientArrayIndex( -1 );
}

/** The list was let go of whole (reset, shutdown): the array with it.  Whatever is still in it is
	* alive here; the flush that deletes it comes after. */
void GameClient::forgetDrawableArray( void )
{
	for( size_t i = 0; i < m_drawableArray.size(); ++i )
		if( m_drawableArray[ i ] )
			m_drawableArray[ i ]->friend_setClientArrayIndex( -1 );
	m_drawableArray.clear();
	m_drawableArrayHoles = 0;
	++m_drawableArrayTurn;
}

/** The holes closed once they are a quarter of the array, keeping its order: between ticks, outside
	* any walk (the start of GameClient::update). */
void GameClient::compactDrawableArray( void )
{
	if( m_drawableArrayHoles == 0 || m_drawableArrayHoles * 4 < (Int)m_drawableArray.size() )
		return;
	size_t kept = 0;
	for( size_t i = 0; i < m_drawableArray.size(); ++i )
	{
		Drawable *draw = m_drawableArray[ i ];
		if( draw == NULL )
			continue;
		draw->friend_setClientArrayIndex( (Int)kept );
		m_drawableArray[ kept++ ] = draw;
	}
	m_drawableArray.resize( kept );
	m_drawableArrayHoles = 0;
	++m_drawableArrayTurn;
}

/** -----------------------------------------------------------------------------------------------
 * -online, once a client pass.  The relay session gets its keepalive while the lobby has no Transport
 * to pump it, and a match's report goes out on the first pass after the match is decided, without
 * waiting for the score screen a player may never reach.  Here, before prepareOverlap, no tick runs
 * beside it, so reading the victory conditions and the score keepers is safe.
 */
static void updateOnline( void )
{
	if (!OnlineIsEnabled())
		return;
	Transport::keepOnlineRelay();

	static Bool s_reported = FALSE;
	if (!TheGameLogic->isInGame() || TheGameLogic->getGameMode() != GAME_INTERNET
		|| !TheGameSpyGame || !TheGameSpyGame->isGameInProgress())
	{
		s_reported = FALSE;
		return;
	}
	if (!s_reported && TheVictoryConditions && TheVictoryConditions->getEndFrame() > 0)
	{
		s_reported = TRUE;
		TheGameSpyGame->sendOnlineReport( "endframe" );
	}
}

/** -----------------------------------------------------------------------------------------------
 * Redraw all views, update the GUI, play sound effects, etc.
 */
DECLARE_PERF_TIMER(GameClient_update)
DECLARE_PERF_TIMER(GameClient_draw)
//-------------------------------------------------------------------------------------------------
/* 2026-11-24 (day 2): photographs of the startup, for checking the intro and the menu's map
	 without anyone at the screen.  Only when startup-photos.txt is in the game folder at the start: the
	 game reads it and deletes it (so it happens that once), photographs the screen at the seconds it
	 lists (sshot###.bmp in the save folder, the game's own screenshot), notes each time in the log
	 with the camera's height and whether a movie is playing, and quits at QuitAt.  The file's lines:
	   PhotosAt = 2 5 8 14 20 26
	   QuitAt = 30 */
//-------------------------------------------------------------------------------------------------
static void startupPhotos( void )
{
	static Int s_state = 0;		///< 0 not looked yet, 1 photographing, 2 nothing to do
	static double s_at[ 24 ];
	static Int s_count = 0, s_next = 0;
	static double s_quitAt = 0.0;
	static std::chrono::steady_clock::time_point s_start;
	static Int s_lastLoggedSecond = -1;
	if( s_state == 2 )
		return;
	if( s_state == 0 )
	{
		s_state = 2;
		FILE *file = fopen( "startup-photos.txt", "r" );
		if( file == NULL )
			return;
		char line[ 256 ];
		while( fgets( line, sizeof( line ), file ) != NULL )
		{
			if( strncmp( line, "PhotosAt", 8 ) == 0 )
			{
				const char *at = strchr( line, '=' );
				while( at != NULL && s_count < 24 )
				{
					char *end = NULL;
					const double seconds = strtod( at + 1, &end );
					if( end == at + 1 )
						break;
					s_at[ s_count++ ] = seconds;
					at = end;
				}
			}
			else
			{
				Int noSizzle = 0;
				sscanf( line, " QuitAt = %lf", &s_quitAt );
				if( sscanf( line, " NoSizzle = %d", &noSizzle ) == 1 && noSizzle != 0 && TheWritableGlobalData != NULL )
					TheWritableGlobalData->m_playSizzle = FALSE;		// straight from the EA intro to the menu
			}
		}
		fclose( file );
		remove( "startup-photos.txt" );
		s_start = std::chrono::steady_clock::now();
		s_state = 1;
		DEBUG_LOG(( "STARTUP PHOTOS: %d photographs, quitting at %.0f s\n", s_count, s_quitAt ));
	}
	const double seconds = std::chrono::duration< double >( std::chrono::steady_clock::now() - s_start ).count();
	const Real height = TheTacticalView != NULL ? TheTacticalView->getHeightAboveGround() : 0.0f;
	if( (Int)seconds != s_lastLoggedSecond )
	{
		s_lastLoggedSecond = (Int)seconds;
		DEBUG_LOG(( "STARTUP PHOTOS: %d s: camera %.0f over the ground, %s, %s\n", s_lastLoggedSecond, height,
			TheDisplay != NULL && TheDisplay->isMoviePlaying() ? "a movie playing" : "no movie",
			TheGameLogic != NULL && TheGameLogic->isInShellGame() ? "the menu's map" : "not the menu's map" ));
	}
	if( s_next < s_count && seconds >= s_at[ s_next ] && TheDisplay != NULL )
	{
		TheDisplay->takeScreenShot();
		DEBUG_LOG(( "STARTUP PHOTOS: photograph %d at %.1f s\n", s_next + 1, seconds ));
		++s_next;
	}
	if( s_quitAt > 0.0 && seconds >= s_quitAt && TheGameEngine != NULL )
	{
		DEBUG_LOG(( "STARTUP PHOTOS: done, quitting\n" ));
		TheGameEngine->setQuitting( TRUE );
		s_state = 2;
	}
}

// ------------------------------------------------------------------------------------------------
/* (G57) Software prefetches for a walk of the drawable list: the drawable after `next` (its place and its
	 link, which the walk reads when it gets there) and `next`'s object.  `next`'s own lines were asked for
	 one step earlier, so reading its link here does not wait.  Addresses only; a prefetch never faults. */
#if defined(__GNUC__) || defined(__clang__)
	#define GC_PREFETCH(addr) __builtin_prefetch(addr)
#elif defined(_M_X64) || defined(_M_IX86)
	#include <xmmintrin.h>
	#define GC_PREFETCH(addr) _mm_prefetch((const char *)(addr), _MM_HINT_T0)
#else
	#define GC_PREFETCH(addr) ((void)0)
#endif
void GameClient::prefetchDrawable( const Drawable *draw )
{
	if( draw == NULL )
		return;
	GC_PREFETCH( draw );
	GC_PREFETCH( draw->walkPlaceLine() );
	GC_PREFETCH( draw->walkLinkLine() );
}

void GameClient::prefetchPlaceWalk( const Drawable *next )
{
	if( next )
		prefetchDrawable( next->getNextDrawable() );
}

void GameClient::prefetchWalk( const Drawable *next )
{
	if( next == NULL )
		return;
	prefetchDrawable( next->getNextDrawable() );
	const Object *object = next->getObject();
	if( object )
		GC_PREFETCH( object );
}

// ------------------------------------------------------------------------------------------------
/* LOGIC-THREAD.md phase 3: what the draw asks of the shroud, asked in the client's update, on every pass
	 and frozen time included, as the draw asked it.  The update's walk has filled the cache for this player,
	 so this reads it; the draw no longer calls into the partition beside a tick.  (G57) The body of what
	 was a second walk of the list, now called from the update's own walk for each drawable it keeps. */
static std::vector< DrawableID > s_offTheGround;		///< (G282) noted off the ground: on the main thread alone, as every way to the note takes them there

void GameClient::noteShroudForDraw( Drawable *draw, Int localPlayerIndex )
{
	Object *object = draw->getObject();
	Drawable::ObjectForDraw forDraw = draw->getObjectForDraw();
	forDraw.hasObject = object != NULL;
	if( object )
	{
		ObjectShroudStatus shroudForDraw = object->getShroudedStatus( localPlayerIndex );
		if( TheMMSeaView.count > 0 )		// Mirror Madness mm26: as the update's walk above
			shroudForDraw = mmSeaViewShroud( object, localPlayerIndex, shroudForDraw );
		shroudForDraw = mmKwaiColumnShroud( object, shroudForDraw );		// mm27, the same
		shroudForDraw = mmOffMapBoxShroud( draw, shroudForDraw );		// mm27, the same
		draw->setShroudForDraw( shroudForDraw, object->isEffectivelyDead() );
		// and the rest of what the scene asks of it.  (G32) A plan is no longer drawn see-through: it shows
		// EA's scaffold from the moment it is placed (DozerAIUpdate::construct), drawn as EA drew it
		forDraw.awaitingBuilder = FALSE;
		forDraw.empDisabled = object->isDisabledByType( DISABLED_EMP );
		forDraw.outage = object->isKindOf( KINDOF_STRUCTURE )
			&& ( object->isDisabledByType( DISABLED_UNDERPOWERED ) || object->isDisabledByType( DISABLED_SCRIPT_UNDERPOWERED )
				|| object->isDisabledByType( DISABLED_HACKED ) );
		const Player *player = object->getControllingPlayer();
		forDraw.playerIndex = player->getPlayerIndex();
		forDraw.playerColor = clientPlayerColor( player );
		forDraw.safeOcclusionFrame = object->getSafeOcclusionFrame();
		forDraw.layer = object->getLayer();
		if( forDraw.layer != LAYER_GROUND )
		{
			forDraw.layerHeight = TheTerrainLogic->getLayerHeight( draw->getPosition()->x, draw->getPosition()->y, forDraw.layer );
			s_offTheGround.push_back( draw->getID() );
		}
		draw->setObjectForDraw( forDraw );
		return;
	}
	forDraw.awaitingBuilder = FALSE;
	draw->setObjectForDraw( forDraw );
	//Hack for prison camps which contain enemy prisoner drawables: another object holds the shroud
	ObjectShroudStatus status = OBJECTSHROUD_CLEAR;
	const ObjectID shroudObjectID = draw->getDrawableInfo()->m_shroudStatusObjectID;
	if( shroudObjectID != INVALID_ID )
	{
		const Object *shroudObject = TheGameLogic->findObjectByID( shroudObjectID );
		if( shroudObject )
			status = shroudObject->getShroudedStatus( localPlayerIndex );
	}
	draw->setShroudForDraw( status, FALSE );
}

/** (G101) The shroud status the drawable walk asks every drawable's object for, worked out on the job pool
	* first for each object no fog memory hangs off (a unit: no ghost object).  Such an object's answer
	* writes only its own partition data - the cache and whether the player has seen it - and reads the
	* cells, which nothing changes between two ticks; a structure's can take or free a fog snapshot, so it
	* is still asked in the walk.  The walk then finds each answer cached, and the waits on memory for the
	* cells are spread over the pool instead of lined up on the main thread. */
struct ShroudPrepassJob
{
	Int playerIndex;
	Drawable *const *drawables;		///< (G104) the drawable array: the walk's own objects, not the object table's half a million slots
};

static void prepassShroud( Int index, void *context )
{
	const ShroudPrepassJob *job = (const ShroudPrepassJob *)context;
	const Drawable *draw = job->drawables[ index ];
	const Object *object = draw ? draw->getObject() : NULL;
	if( object == NULL )
		return;
	const PartitionData *partition = object->friend_getPartitionData();
	if( partition == NULL || partition->getGhostObject() != NULL )
		return;
	object->getShroudedStatus( job->playerIndex );
}

static const Int SHROUD_PREPASS_SLOTS_PER_CLAIM = 64;

/* (G191) A picture between two ticks notes the shroud and the rest for the render of nine thousand drawables again, one after the
	 other on the main thread: half a millisecond of it.  The note is the drawable's own, so the job pool makes it, but for one whose
	 shroud another object holds, one on a bridge, and one whose fog memory the question could take or let go (as clientWalkSlot). */
static Bool noteShroudStep( Drawable *draw, void *userData )
{
	const Int localPlayerIndex = *(const Int *)userData;
	const Object *object = draw->getObject();
	if( object == NULL )
	{
		if( draw->getDrawableInfo()->m_shroudStatusObjectID != INVALID_ID )
			return FALSE;
	}
	else
	{
		const PartitionData *partition = object->friend_getPartitionData();
		if( partition != NULL && partition->getGhostObject() != NULL && !partition->isShroudedStatusKnown( localPlayerIndex ) )
			return FALSE;
		if( object->getLayer() != LAYER_GROUND )
			return FALSE;
	}
	GameClient::noteShroudForDraw( draw, localPlayerIndex );
	return TRUE;
}

static void noteShroudHere( Drawable *draw, void *userData )
{
	GameClient::noteShroudForDraw( draw, *(const Int *)userData );
}

/* (G282) What the note says comes from the game's own state, and that stands still between two ticks: the pictures there kept
	 writing the same into nine thousand drawables, a sixth of a millisecond each time and two of the helpers'.  The notes stand
	 while the frame, the player who looks, the drawables and the players' colours are the same.  A drawable on a bridge is noted
	 every time (the bridge's height is asked where the drawable is, and that glides), and so are all where Mirror Madness has a
	 say in it by place.  Every 64th time a kept note is made all the same, for the log: none may differ. */
static std::atomic< UnsignedInt > s_fogNotesWrong( 0 );

/// noteShroudStep, and whether it said anything new
static Bool checkShroudStep( Drawable *draw, void *userData )
{
	const Drawable::ObjectForDraw before = draw->getObjectForDraw();
	const ObjectShroudStatus shroudBefore = draw->getShroudForDraw();
	const Bool deadBefore = draw->isObjectDeadForDraw();
	if( !noteShroudStep( draw, userData ) )
		return FALSE;
	const Drawable::ObjectForDraw &now = draw->getObjectForDraw();
	if( shroudBefore != draw->getShroudForDraw() || deadBefore != draw->isObjectDeadForDraw() || before.hasObject != now.hasObject
			|| before.awaitingBuilder != now.awaitingBuilder || before.hasObject && ( before.empDisabled != now.empDisabled || before.outage != now.outage
				|| before.playerIndex != now.playerIndex || before.playerColor != now.playerColor
				|| before.safeOcclusionFrame != now.safeOcclusionFrame || before.layer != now.layer ) )
		s_fogNotesWrong.fetch_add( 1, std::memory_order_relaxed );
	return TRUE;
}

/** (G137) The client's walk over the drawables, on the job pool for all it finds nothing to do for: most of the eleven thousand
	* of a big match, each a wait on memory for the main thread, and the game logic's tick waits for this walk.  A drawable whose
	* shroud stays as it was and whose update has nothing to do (Drawable::needsClientUpdate) gets its shroud for the render here
	* (noteShroudForDraw, which writes the drawable alone); any other is marked and takes the walk's own steps on the main thread:
	* one with a fog memory whose status is to be worked out (that can take or free a snapshot), a dead one or one with EA's grace
	* for the dead, one a map's sea or a bridge concerns, one that comes out of the fog or goes into it. */
struct ClientWalkJob
{
	UnsignedInt frame;
	Int playerIndex;
	const Int *others;				///< the players whose fog memories are kept too
	Int otherCount;
	Drawable *const *drawables;
	UnsignedByte *steps;			///< not 0: the walk's own steps, on the main thread
	Bool tells;								///< (G421)
};

static void clientWalkSlot( Int index, void *context )
{
	const ClientWalkJob *job = (const ClientWalkJob *)context;
	Drawable *draw = job->drawables[ index ];
	job->steps[ index ] = 0;
	if( draw == NULL )
		return;
	job->steps[ index ] = 1;			// why, for the log: CLIENT WALK
	const Object *object = draw->getObject();
	if( object == NULL )
	{
		if( draw->getDrawableInfo()->m_shroudStatusObjectID != INVALID_ID )
			return;		// another object holds its shroud
	}
	else
	{
		const PartitionData *partition = object->friend_getPartitionData();
		const Bool remembered = partition != NULL && partition->getGhostObject() != NULL;
		if( remembered )
		{
			job->steps[ index ] = 2;
			if( !partition->isShroudedStatusKnown( job->playerIndex ) )
				return;
			for( Int p = 0; p < job->otherCount; ++p )
				if( !partition->isShroudedStatusKnown( job->others[ p ] ) )
					return;
		}
		job->steps[ index ] = 5;
		if( object->getLayer() != LAYER_GROUND )
			return;
		job->steps[ index ] = 6;
		ObjectShroudStatus ss = object->getShroudedStatus( job->playerIndex );
		ss = mmKwaiColumnShroud( object, ss );
		/* (G184) the dead as well, two thousand of the three that were left to the main thread late in a big match - wrecks, thrown
			 pieces, the fallen.  EA's grace for them, as stepOfClientWalk has it, is a note on the drawable and nothing else. */
		const Bool dead = object->isEffectivelyDead();
		if( dead && ss < OBJECTSHROUD_FOGGED )
			draw->setShroudClearFrame( job->frame );
		else if( ss >= OBJECTSHROUD_FOGGED && draw->getShroudClearFrame() != 0 )
		{
			const UnsignedInt limit = ( dead ? 5 : 2 ) * LOGICFRAMES_PER_SECOND;
			if( job->frame < limit + draw->getShroudClearFrame() )
				ss = OBJECTSHROUD_CLEAR;
		}
		ss = mmOffMapBoxShroud( draw, ss );
		const Bool ownPlacementSilhouette = Object_isAwaitingBuilder( object->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ),
																																	object->getConstructionPercent() )
			&& object->isLocallyControlled();
		const Bool hidden = GameClient_hiddenByShroud( ss, ownPlacementSilhouette );
		if( hidden != draw->getFullyObscuredByShroud() )
			return;
		// told on every pass while it stays in the fog: a stream's new lines, a wreck's new shadow.  A model puts that
		// on a new shadow itself (W3DModelDraw::isShadowHiddenByShroud), but for a building's, which can go by its fog memory
		job->steps[ index ] = 3;
		if( hidden && ( remembered || !draw->hasOnlyModelDraws() ) && ( !job->tells || !draw->staysObscuredOnPool() ) )
			return;
	}
	job->steps[ index ] = (UnsignedByte)draw->needsClientUpdate();
	if( job->steps[ index ] == Drawable::NEEDS_TINT_STEP )
	{
		draw->stepTints();		// (G184) its own colour, a step on
		job->steps[ index ] = 0;
	}
	if( job->steps[ index ] != 0 )
		return;
	GameClient::noteShroudForDraw( draw, job->playerIndex );
}

/// one drawable's own steps in the client's walk: its shroud, its update, its shroud for the render
void GameClient::stepOfClientWalk( Drawable *draw, Int localPlayerIndex, const Int *nonLocalPlayerIndices, Int numNonLocalPlayers )
{
#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheGlobalData->m_shroudOn)
#else
	if (true)
#endif
	{	//immobile objects need to take snapshots whenever they become fogged
		//so need to refresh their status.  We can't rely on external calls
		//to getShroudStatus() because they are only made for visible on-screen
		//objects.
		Object *object=draw->getObject();
		if (object)
		{
			// keep the other players' view of this object current too, so their fog memory is
			// right the moment you become one of them.  Fog memory is the ghost's snapshot, and
			// only an immobile object has a ghost (PartitionData::attachToObject); asking for a
			// unit kept nothing and cost an observer a status call per player for every unit on
			// the map every pass.  Whoever asks about a unit later works its answer out then.
			const PartitionData *partition = object->friend_getPartitionData();
			if (numNonLocalPlayers > 0 && partition != NULL && partition->getGhostObject() != NULL)
			{
				const Int *playerIndex=nonLocalPlayerIndices;
				for (Int p=0; p<numNonLocalPlayers; p++, playerIndex++)
					object->getShroudedStatus(*playerIndex);
			}
			ObjectShroudStatus ss=object->getShroudedStatus(localPlayerIndex);
			// Mirror Madness mm26: past the map's edge, in the sea seen out there, drawn as the nearest cell
			// inside the edge shows (and a ship of hers made out there comes up out of the haze)
			if (TheMMSeaView.count > 0 && ss == OBJECTSHROUD_SHROUDED)
			{
				const ObjectShroudStatus seen = mmSeaViewShroud(object, localPlayerIndex, ss);
				if (seen == OBJECTSHROUD_CLEAR)
					mmSeaViewFadeIn(draw);
				ss = seen;
			}
			// Mirror Madness mm27: Kwai's columns past the edge, drawn as seen
			ss = mmKwaiColumnShroud(object, ss);
			// EA's grace for the dead below never ran here: nothing recorded when the player last saw
			// a drawable clear, so a shot-down aircraft or a wreck that carried on into the fog was
			// hidden or blew up unseen there. Recorded for the dead only, so the living leave sight
			// at once as they do now.
			if (ss < OBJECTSHROUD_FOGGED && object->isEffectivelyDead())
				draw->setShroudClearFrame(TheGameLogic->getFrame());
			if (ss >= OBJECTSHROUD_FOGGED && draw->getShroudClearFrame()!=0) {
				UnsignedInt limit = 2*LOGICFRAMES_PER_SECOND;
				if (object->isEffectivelyDead()) {
					// extend the time, so we can see the dead plane blow up & crash.
					limit += 3*LOGICFRAMES_PER_SECOND;
				}
				if (TheGameLogic->getFrame() < limit + draw->getShroudClearFrame()) {
					// It's been less than 2 seconds since we could see them clear, so keep showing them.
					ss = OBJECTSHROUD_CLEAR;
				}
			}
			// Mirror Madness mm27: under the lid of an off-map box, not drawn - the grace above or not
			ss = mmOffMapBoxShroud(draw, ss);
			//
			// a structure the local player has planned but not started is drawn wherever it was
			// put, fog or no fog: it reveals nothing (Object_shroudClearingRange gives it no
			// sight at all), so without this it would be invisible to the player who placed it
			// and there would be nothing to click on to cancel it.
			//
			// (G101) the plan test first: it reads the object's own fields, where the player test follows
			// the object's team to its player, a wait on memory for every object on the map each pass
			Bool ownPlacementSilhouette = Object_isAwaitingBuilder( object->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ),
																															 object->getConstructionPercent() )
				&& object->isLocallyControlled();

			draw->setFullyObscuredByShroud( GameClient_hiddenByShroud( ss, ownPlacementSilhouette ) );
		}
	}
	const DrawableID id = draw->getID();
	draw->updateDrawable();
	// (G57) unless the update destroyed it (an expired drawable), its shroud for the render now
	if( findDrawableByID( id ) == draw )
		noteShroudForDraw( draw, localPlayerIndex );
}

extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp

namespace PictureClock
{
	static Int64 s_begun = 0;												///< Clock_Ticks as the picture was begun
	static Int64 s_madeFor = 0;											///< and with what its kind takes longer
	static Kind s_kind = ORDINARY;
	static double s_takes[ KIND_COUNT ] = { 0.0 };	///< the milliseconds from its beginning until it is seen, lately, each kind's
	static UnsignedInt s_seen[ KIND_COUNT ] = { 0 };
	static double s_takesOnAverage = 0.0;
	static UnsignedInt s_seenInAll = 0;

	// a test run's figures
	static double s_wholeMs = 0.0, s_modelMs = 0.0;
	static double s_lastShown = 0.0, s_lastMadeFor = 0.0, s_lastWhole = 0.0, s_lastModel = 0.0;
	static double s_offClock = 0.0, s_offWhole = 0.0, s_offModels = 0.0;
	static UnsignedInt s_offPictures = 0;
#ifdef DEBUG_LOGGING
	/* "900012:N" in a replay's test: the first N pictures written down one by one and put in the log then - each one's kind, when it was
		 begun, the time it was made for, when it was seen, where its models stood and how far behind the ticks, in milliseconds. */
	struct Written { Int kind; double begun, madeFor, seen, models, behind; };
	static std::vector< Written > s_written;
	static Int s_toWrite = -1;
	static double s_behindMs = 0.0;
	static void writeDown( double begun, double madeFor, double seen )
	{
		if( s_toWrite < 0 )
		{
			std::vector< UnsignedInt > values;
			s_toWrite = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900012, &values ) && !values.empty() ? (Int)values.back() : 0;
			s_written.reserve( s_toWrite );
		}
		if( s_toWrite == 0 )
			return;
		const Written w = { (Int)s_kind, begun, madeFor, seen, s_modelMs, s_behindMs };
		s_written.push_back( w );
		if( (Int)s_written.size() < s_toWrite )
			return;
		const double from = s_written[ 0 ].begun, modelsFrom = s_written[ 0 ].models;
		for( size_t i = 0; i < s_written.size(); ++i )
			DEBUG_LOG(( "PICTURE %d kind %d begun %.3f made for %.3f seen %.3f models %.3f behind %.2f\n", (Int)i, s_written[ i ].kind,
				s_written[ i ].begun - from, s_written[ i ].madeFor - from, s_written[ i ].seen - from, s_written[ i ].models - modelsFrom, s_written[ i ].behind ));
		s_written.clear();
		s_toWrite = 0;
	}
#endif

	static double inMilliseconds( Int64 ticks )
	{
		return (double)ticks * 1000.0 / (double)Clock_Ticks_Per_Second();
	}

	void begin( Kind kind )
	{
		const double MOST_MS = 12.0;
		const UnsignedInt FEW = 8;
		s_begun = Clock_Ticks();
		s_kind = kind;
		s_wholeMs = (double)Clock_Milliseconds();
		double longer = s_seen[ kind ] >= FEW ? s_takes[ kind ] - s_takesOnAverage : 0.0;
		longer = longer < -MOST_MS ? -MOST_MS : ( longer > MOST_MS ? MOST_MS : longer );
		const Int64 madeFor = s_begun + (Int64)( longer * (double)Clock_Ticks_Per_Second() / 1000.0 );
		if( madeFor > s_madeFor )
			s_madeFor = madeFor;		// never back
	}

	void shown( void )
	{
		if( s_begun == 0 )
			return;
		const Int64 now = Clock_Ticks();
		const double took = inMilliseconds( now - s_begun );
		const double A_HITCH_MS = 60.0;		// says nothing of the ones after it
		if( took < A_HITCH_MS )
		{
			++s_seen[ s_kind ];
			++s_seenInAll;
			s_takes[ s_kind ] += ( took - s_takes[ s_kind ] ) / (double)( s_seen[ s_kind ] < 8 ? s_seen[ s_kind ] : 8 );
			s_takesOnAverage += ( took - s_takesOnAverage ) / (double)( s_seenInAll < 64 ? s_seenInAll : 64 );
		}
		const double seen = inMilliseconds( now ), made = inMilliseconds( s_madeFor );
#ifdef DEBUG_LOGGING
		writeDown( inMilliseconds( s_begun ), made, seen );
#endif
		const double apart = seen - s_lastShown;
		if( apart < A_HITCH_MS )
		{
			const double clock = made - s_lastMadeFor - apart, whole = s_wholeMs - s_lastWhole - apart, models = s_modelMs - s_lastModel - apart;
			s_offClock += clock * clock;
			s_offWhole += whole * whole;
			s_offModels += models * models;
			++s_offPictures;
		}
		s_lastShown = seen;
		s_lastMadeFor = made;
		s_lastWhole = s_wholeMs;
		s_lastModel = s_modelMs;
		s_begun = 0;
	}

	Int64 ticks( void )
	{
		return s_madeFor != 0 ? s_madeFor : Clock_Ticks();
	}

	double milliseconds( void )
	{
		return inMilliseconds( ticks() );
	}

	void noteModels( double gameMs, double behindMs )
	{
		s_modelMs = gameMs;
#ifdef DEBUG_LOGGING
		s_behindMs = behindMs;
#endif
	}

	void takeEvenness( Real &clock, Real &wholeMilliseconds, Real &models, UnsignedInt &pictures )
	{
		const double n = s_offPictures > 0 ? (double)s_offPictures : 1.0;
		clock = (Real)sqrt( s_offClock / n );
		wholeMilliseconds = (Real)sqrt( s_offWhole / n );
		models = (Real)sqrt( s_offModels / n );
		pictures = s_offPictures;
		s_offClock = s_offWhole = s_offModels = 0.0;
		s_offPictures = 0;
	}
}

/// (G323) 1 in a picture whose client takes a step of its own, the first behind a tick of the game: for the logs
volatile Int TheClientStepped = 0;

void GameClient::update( void )
{
	USE_PERF_TIMER(GameClient_update)
	{	// (G297) the picture of this pass is begun: the first after a step takes longer than the others
		static UnsignedInt s_frameBefore = ~0u;
		static PictureClock::Kind s_kindBefore = PictureClock::ORDINARY;
		s_kindBefore = m_frame != s_frameBefore ? PictureClock::AFTER_A_STEP
			: ( s_kindBefore == PictureClock::AFTER_A_STEP ? PictureClock::AFTER_THAT : PictureClock::ORDINARY );
		PictureClock::begin( s_kindBefore );
		s_frameBefore = m_frame;
	}
	startupPhotos();
	updateOnline();
	// create the FRAME_TICK message
	GameMessage *frameMsg = TheMessageStream->appendMessage( GameMessage::MSG_FRAME_TICK );
	frameMsg->appendTimestampArgument( getFrame() );
	static Bool playSizzle = FALSE;
	// We need to show the movie first.
	if(TheGlobalData->m_playIntro && !TheDisplay->isMoviePlaying())
	{
		if(TheGameLODManager && TheGameLODManager->didMemPass())
			TheDisplay->playLogoMovie("EALogoMovie", 5000, 3000);
		else
			TheDisplay->playLogoMovie("EALogoMovie640", 5000, 3000);
		DEBUG_LOG(("GameClient: the EA logo movie %s\n", TheDisplay->isMoviePlaying() ? "is playing" : "did not start (no stream: video off, or no file)"));
		// Escape gets you out of this one too. The flag is what the key handler asks, and it was
		// only ever raised once the logo had finished playing itself out, so the one movie you see
		// on every single launch was the one you could not skip.
		TheWritableGlobalData->m_allowExitOutOfMovies = TRUE;
		TheWritableGlobalData->m_playIntro = FALSE;
		TheWritableGlobalData->m_afterIntro = TRUE;
		playSizzle = TRUE;
	}

	// (G525) the match that was handed over has not come after all: the menus, as before
	static UnsignedInt s_menuLeftOutAt = 0;
	if( s_menuLeftOutAt != 0 && !GameEngine_handedOverMatchIsNext() )
		s_menuLeftOutAt = 0;
	else if( s_menuLeftOutAt != 0 && Clock_Milliseconds() - s_menuLeftOutAt > 15000 )
	{
		s_menuLeftOutAt = 0;
		DEBUG_LOG(( "ENGINE HAND-OVER: the match has not begun to load after 15 seconds: the menus\n" ));
		GameEngine_handedOverMatchLoads();
		TheShell->showShell();
	}

	//Initial Game Codition.  We must show the movie first and then we can display the shell	
	if(TheGlobalData->m_afterIntro && !TheDisplay->isMoviePlaying())
	{
		if( playSizzle && TheGlobalData->m_playSizzle )
		{
			TheWritableGlobalData->m_allowExitOutOfMovies = TRUE;
			if(TheGameLODManager && TheGameLODManager->didMemPass())
				TheDisplay->playMovie("Sizzle");
			else
				TheDisplay->playMovie("Sizzle640");
			playSizzle = FALSE;
		}
		else
		{
			TheWritableGlobalData->m_breakTheMovie = TRUE;
			TheWritableGlobalData->m_allowExitOutOfMovies = TRUE;

			if(TheGameLODManager && !TheGameLODManager->didMemPass())
			{
				TheWritableGlobalData->m_breakTheMovie = FALSE;

				WindowLayout *legal = TheWindowManager->winCreateLayout("Menus/LegalPage.wnd");
				if(legal)
				{				
					legal->hide(FALSE);
					legal->bringForward();
					Int beginTime = Clock_Milliseconds();
					while(beginTime + 4000 > Clock_Milliseconds() )
					{
						TheWindowManager->update();
						// redraw all views, update the GUI
						TheDisplay->draw();
						sleepMilliseconds( 100 );
					}
					setFPMode();


					legal->destroyWindows();
					legal->deleteInstance();

				}
				TheWritableGlobalData->m_breakTheMovie = TRUE;

				
			}

			if( GameEngine_handedOverMatchIsNext() )
			{
				extern void Shell_startWithoutMenu( void );		// (G525)
				Shell_startWithoutMenu();
				s_menuLeftOutAt = Clock_Milliseconds();
			}
			else
			{
				TheShell->showShellMap(TRUE);
				TheShell->showShell();
			}
			// A start from the command line (-file, a replay, a save) has no main menu: showShell returns
			// before pushing one, and MainMenuInit is what clears this flag.  Left set, W3DDisplay never
			// begins a frame, so a campaign map started that way, whose load screen does not clear it either,
			// drew nothing and presented nothing for the whole mission.  Render-only: nothing else reads it.
			// (G525) but for a replay that was handed over: the loading screen's ground stands there, and its loading screen clears it
			if( !TheGlobalData->m_initialFile.isEmpty() && !GameEngine_handedOverMatchIsNext() )
				TheWritableGlobalData->m_breakTheMovie = FALSE;
			TheWritableGlobalData->m_afterIntro = FALSE;
		}
	}

	//Update snow particles.
	if (TheSnowManager)
		TheSnowManager->UPDATE();

	// update animation 2d collection
	TheAnim2DCollection->UPDATE();

	// update the keyboard
	if( TheKeyboard )
	{
		TheKeyboard->UPDATE();
		TheKeyboard->createStreamMessages();

	}  // end if

	// Update the Eva stuff
	TheEva->UPDATE();

	// update the mouse
	if( TheMouse )
	{
		TheMouse->UPDATE();
		TheMouse->createStreamMessages();

	}  // end if
	

  if (TheInGameUI->isCameraTrackingDrawable())
  {
    // Stop following a unit the moment it can no longer be seen - stealthed, or gone into fog or
    // shroud for the player whose fog is drawn - or the camera shows where it went.
    Drawable *draw = TheInGameUI->getFirstSelectedDrawable();
    const Object *object = draw ? draw->getObject() : NULL;
    Bool isVisible = object != NULL && !draw->isDrawableEffectivelyHidden();
    if ( isVisible )
    {
      const ObjectShroudStatus shroudStatus = object->getShroudedStatus( TheObserverCamera.getShroudPlayerIndex() );
      isVisible = shroudStatus == OBJECTSHROUD_CLEAR || shroudStatus == OBJECTSHROUD_PARTIAL_CLEAR;
    }

    if ( isVisible )
    {
      const Coord3D *pos = draw->getPosition();
      TheTacticalView->lookAt( pos );
    }
    else
      TheInGameUI->setCameraTrackingDrawable( FALSE );
  }

	if(TheGlobalData->m_playIntro || TheGlobalData->m_afterIntro)
	{
		//
		// The cursor stays hidden until the main menu comes up, so through the logos and the
		// sizzle reel the pointer was gone: clicking through them was aiming blind, and on a
		// second monitor it looked like the game had hung.
		//
		if( TheMouse )
			TheMouse->setVisibility( TRUE );

		// Update before drawing, the way every other pass does it.  The other order drew the
		// frame the update was about to change, so the intro was always one frame behind.
		{
			TheDisplay->UPDATE();
		}
		{
			TheDisplay->DRAW();
		}
		return;
	}

	// update the window system itself
	{
		TheWindowManager->UPDATE();
	}

	// update the video player
	{
		TheVideoPlayer->UPDATE();
	}

	// Who is drawn in which colour can move while a match runs: the options screen is reachable
	// from inside a game, and a script can make or break an alliance. A model's tint is baked into
	// its render object when the model is built and nothing repaints itself, so when the table
	// actually changes every drawable is handed its colour again. The draw module compares before
	// rebuilding, so the ones whose colour did not move cost a comparison.
	if( updatePlayerColorScheme() )
	{
		s_fogNotes.good = FALSE;		// (G282) a note has the player's colour
		for( Drawable *draw = m_drawableList; draw; draw = draw->getNextDrawable() )
			draw->refreshIndicatorColor();

		// the observer bar writes its names' colours once, when it is filled, so it is filled again
		if( TheControlBar->isObserverControlBarOn() )
		{
			TheControlBar->populateObserverList();
			TheControlBar->populateObserverInfoWindow();
		}
	}

	Bool freezeTime = TheTacticalView->isTimeFrozen() && !TheTacticalView->isCameraMovementFinished();
	freezeTime = freezeTime || TheScriptEngine->isTimeFrozenDebug();
	freezeTime = freezeTime || TheScriptEngine->isTimeFrozenScript();
	freezeTime = freezeTime || TheGameLogic->isGamePaused();
	// the player whose fog is drawn: this machine's, or the one a watcher looks through with fog on
	Int localPlayerIndex = ThePlayerList ? TheObserverCamera.getShroudPlayerIndex() : 0;

	// hack to let client spin fast in network games but still do effects at the same pace. -MDC
	static UnsignedInt lastFrame = ~0;
	freezeTime = freezeTime || (lastFrame == m_frame);
	lastFrame = m_frame;
	TheClientStepped = freezeTime ? 0 : 1;

	compactDrawableArray();	// (G102) between ticks, before any walk of the array this pass
	mmOffMapBoxUpdate();		// Mirror Madness mm27: the map's off-map boxes, for both walks below

	if (!freezeTime)
	{
		Int numNonLocalPlayers=0;
		Int nonLocalPlayerIndices[MAX_PLAYER_COUNT];

#if defined(_DEBUG) || defined(_INTERNAL)
		if (TheGlobalData->m_shroudOn)
#else
		if (true)
#endif
		{	
			// Whether every player's fog memory is kept is a runtime question now: an observer, and
			// anyone who can take a player over mid-match, needs all of them.  It used to be the
			// compile-time DEBUG_FOG_MEMORY, so in a build anyone plays it was never on and
			// switching player handed you the first player's fog.
			static UnsignedInt s_orphanPass = 0;
			const Bool orphansNow = ( ++s_orphanPass & 3 ) == 0;
			if (TheGhostObjectManager->trackAllPlayers())
			{
				//Find indices of all active players
				Int numPlayers=ThePlayerList->getPlayerCount();
				for (Int i=0; i<numPlayers; i++)
				{	Player *player=ThePlayerList->getNthPlayer(i);
					if (player->getPlayerIndex() != localPlayerIndex)
						nonLocalPlayerIndices[numNonLocalPlayers++]=player->getPlayerIndex();
				}
				//update ghostObjects which don't have drawables or objects.
				// (G137) on every fourth pass: it walks every fog memory of the map, and one that has served its time goes
				// a tenth of a second later at most
				if( orphansNow )
					TheGhostObjectManager->updateOrphanedObjects(nonLocalPlayerIndices,numNonLocalPlayers);
			}
			else if( orphansNow )
			{
				TheGhostObjectManager->updateOrphanedObjects(NULL,0);
			}
		}


		/* (G57) 2026-12-14: one walk of the list where there were two.  Each drawable's shroud for the
			 render (noteShroudForDraw, the walk below this one) is taken right after its own update, so its object
			 and its partition data are read once a pass instead of twice: late in a 48-player match the list is
			 11,000 drawables, and both walks waited on memory for each.  Nothing an update does changes what that
			 part reads of another drawable or object, and a drawable an update made is at the front of the list,
			 with an ID past the walk's first, where the last loop gives it its part as the second walk did. */
		const UnsignedInt firstNewID = (UnsignedInt)getDrawableIDCounter();
		s_offTheGround.clear();		// (G282)

		/* (G137) the drawables with nothing to do on this pass, and the shroud of nearly all, on the job pool; the walk's own steps
			 for the rest.  Mirror Madness's sea keeps the old walk, and so does "35:0" in a replay profile. */
		static Int s_walkOnPool = -1;
		if( s_walkOnPool < 0 )
		{
			extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
			std::vector< UnsignedInt > values;
			s_walkOnPool = ( GameLogic_autoTestCode( 35, &values ) && !values.empty() && values.back() == 0 ) ? 0 : 1;
		}
		Bool walkOnPool = s_walkOnPool == 1 && TheMMSeaView.count == 0 && !m_drawableArray.empty();
#if defined(_DEBUG) || defined(_INTERNAL)
		walkOnPool = walkOnPool && TheGlobalData->m_shroudOn;
#endif
		if( walkOnPool )
		{
			const Int slots = (Int)m_drawableArray.size();
			static std::vector< UnsignedByte > s_steps;
			if( (Int)s_steps.size() < slots )
				s_steps.resize( slots + 1024 );
			extern unsigned TheDrawingAsBefore2;		// dx11runtime.h: a test's bits, 268435456 = DRAWING2_AS_BEFORE_TOLD
			ClientWalkJob job = { TheGameLogic->getFrame(), localPlayerIndex, nonLocalPlayerIndices, numNonLocalPlayers, &m_drawableArray[ 0 ], &s_steps[ 0 ],
				( TheDrawingAsBefore2 & 268435456 ) == 0 };
			JobSystem::parallel_for( slots, SHROUD_PREPASS_SLOTS_PER_CLAIM, clientWalkSlot, &job );
			Int stepped = 0;
#ifdef DEBUG_LOGGING
			static UnsignedInt s_why[ 16 ] = { 0 };
#endif
			for( Int i = slots - 1; i >= 0; --i )		// the newest first, the list's order
			{
				if( i >= 8 && s_steps[ i - 8 ] != 0 && m_drawableArray[ i - 8 ] != NULL )
					prefetchDrawable( m_drawableArray[ i - 8 ] );
				if( s_steps[ i ] == 0 || m_drawableArray[ i ] == NULL )
					continue;
#ifdef DEBUG_LOGGING
				++s_why[ s_steps[ i ] & 15 ];
#endif
				stepOfClientWalk( m_drawableArray[ i ], localPlayerIndex, nonLocalPlayerIndices, numNonLocalPlayers );
				++stepped;
			}
#ifdef DEBUG_LOGGING
			static UnsignedInt s_walks = 0, s_slots = 0, s_stepped = 0;
			++s_walks;
			s_slots += (UnsignedInt)slots;
			s_stepped += (UnsignedInt)stepped;
			if( s_walks >= 900 )
			{
				DEBUG_LOG(( "CLIENT WALK frame %u: %u drawables a pass, %u of them on the main thread: another's shroud %u, fog memory asked %u, told it stays in the fog %u, dead %u, on a bridge %u, fog changed %u, client modules %u, fading or marked %u, expires %u, tint changes %u, tinted %u, ambient sound %u\n",
					TheGameLogic->getFrame(), s_slots / s_walks, s_stepped / s_walks, s_why[ 1 ] / s_walks, s_why[ 2 ] / s_walks, s_why[ 3 ] / s_walks,
					s_why[ 4 ] / s_walks, s_why[ 5 ] / s_walks, s_why[ 6 ] / s_walks, s_why[ 8 ] / s_walks, s_why[ 9 ] / s_walks, s_why[ 10 ] / s_walks,
					s_why[ 11 ] / s_walks, s_why[ 12 ] / s_walks, s_why[ 13 ] / s_walks ));
				extern std::atomic<UnsignedInt> TheDrawsNotOnPool[ 8 ];		// Drawable.cpp (G327)
				UnsignedInt draws[ 5 ];
				for( Int k = 0; k < 5; ++k )
					draws[ k ] = TheDrawsNotOnPool[ k ].exchange( 0 );
				DEBUG_LOG(( "CLIENT WALK frame %u: of what is in view %u a pass take their step on the pool; on the main thread %u with something of the tick's to take, %u looked at by stealth, %u with a part that says no, %u rocking for the first time\n",
					TheGameLogic->getFrame(), draws[ 4 ] / s_walks, draws[ 0 ] / s_walks, draws[ 1 ] / s_walks, draws[ 2 ] / s_walks, draws[ 3 ] / s_walks ));
				extern void Drawable_tellNotOnPool( UnsignedInt walks );		// (G437)
				Drawable_tellNotOnPool( s_walks );
				s_walks = s_slots = s_stepped = 0;
				memset( s_why, 0, sizeof( s_why ) );
			}
#endif
		}
		else
		{
		// (G101) the units' shroud first, on the job pool (prepassShroud)
#if defined(_DEBUG) || defined(_INTERNAL)
		if (TheGlobalData->m_shroudOn)
#endif
		if( !m_drawableArray.empty() )
		{
			/* (G104) over the drawable array: G101 walked the object table, whose slots go by object ID - half a
				 million late in a big match, nearly all of them empty - and the fork cost the main thread as much
				 as the walk saved.  The same objects: each drawable's, as the walk below asks them. */
			ShroudPrepassJob job = { localPlayerIndex, &m_drawableArray[ 0 ] };
			JobSystem::parallel_for( (Int)m_drawableArray.size(), SHROUD_PREPASS_SLOTS_PER_CLAIM, prepassShroud, &job );
		}

		// call the update for all client drawables
		Drawable* draw = firstDrawable();
		while (draw)
		{	// update() could free the Drawable, so go ahead and grab 'next'
			Drawable* next = draw->getNextDrawable();
			prefetchWalk( next );
			stepOfClientWalk( draw, localPlayerIndex, nonLocalPlayerIndices, numNonLocalPlayers );
			draw = next;
		}
		}
		// (G57) the ones the walk's updates made: at the front of the list, the newest first
		for( Drawable *made = m_drawableList; made && (UnsignedInt)made->getID() >= firstNewID; made = made->getNextDrawable() )
			noteShroudForDraw( made, localPlayerIndex );
	}
	else
	{
		// frozen time - every picture between two ticks as well: no update walk, the shroud for the render all the same
		extern unsigned TheDrawingAsBefore;		// dx11runtime.h: a test's bits, 65536 = DRAWING_AS_BEFORE_NOTES
		const Bool kept = s_fogNotes.good && s_fogNotes.frame == m_frame && s_fogNotes.logicFrame == TheGameLogic->getFrame()
			&& s_fogNotes.turn == m_drawableArrayTurn && s_fogNotes.newestID == (UnsignedInt)getDrawableIDCounter()
			&& s_fogNotes.playerIndex == localPlayerIndex && TheMMSeaView.count == 0 && TheMMOffMapBox.count == 0
			&& ( TheDrawingAsBefore & 65536 ) == 0;
		static UnsignedInt s_kept = 0, s_made = 0;
		++( kept ? s_kept : s_made );
		if( kept && ( s_kept & 63 ) != 0 )
		{	// (G282)
			static std::vector< DrawableID > s_again;
			s_again.swap( s_offTheGround );
			s_offTheGround.clear();
			for( size_t i = 0; i < s_again.size(); ++i )
			{
				Drawable *draw = findDrawableByID( s_again[ i ] );
				if( draw != NULL )
					noteShroudForDraw( draw, localPlayerIndex );
			}
		}
		else
		{
			s_offTheGround.clear();
			stepDrawables( kept ? checkShroudStep : noteShroudStep, noteShroudHere, &localPlayerIndex );		// (G191)
		}
#ifdef DEBUG_LOGGING
		if( s_kept + s_made >= 1024 )
		{
			DEBUG_LOG(( "FOG NOTES frame %u: %u pictures between two ticks kept the notes, %u made them; of those checked %u notes differed (must be 0)\n",
				TheGameLogic->getFrame(), s_kept, s_made, s_fogNotesWrong.exchange( 0 ) ));
			s_kept = s_made = 0;
		}
#endif
	}
	// (G282) made now, or as they were
	s_fogNotes.frame = m_frame;
	s_fogNotes.logicFrame = TheGameLogic->getFrame();
	s_fogNotes.turn = m_drawableArrayTurn;
	s_fogNotes.newestID = (UnsignedInt)getDrawableIDCounter();
	s_fogNotes.playerIndex = localPlayerIndex;
	s_fogNotes.good = TRUE;

	// update all particle systems
	if( !freezeTime )
	{
		// update particle systems
		TheParticleSystemManager->setLocalPlayerIndex(localPlayerIndex);
//		TheParticleSystemManager->update();

	}  // end if

	// update the terrain visuals
	{
		TheTerrainVisual->UPDATE();
	}

	// update display
	{
		TheDisplay->UPDATE();
	}

	{
		USE_PERF_TIMER(GameClient_draw)

	// redraw all views, update the GUI
	//if(TheGameLogic->getFrame() >= 2)

		/* -headless never draws.  The device and every drawable stay alive - this skips the frame,
			 not the client - which is what makes an unattended run fast: rendering is the larger half
			 of the loop's wall clock in a normal match.  -jumpToFrame skips it the same way until its
			 frame, past the first, which draws the load away. */
		const Bool jumping = TheGlobalData->m_noDraw > TheGameLogic->getFrame() && TheGameLogic->getFrame() > 0;
		extern Bool GameEngine_undrawnTestShowsPicture( void );		// (G213) a test match without pictures shows one now and then
		if (!TheGlobalData->m_headless && (!jumping || GameEngine_undrawnTestShowsPicture()))
		{
#ifdef DEBUG_LOGGING
			Int64 drawStart, drawEnd;
			drawStart = Clock_Ticks();
			GameEngine_markPass( "client steps" );
#endif
			// LOGIC-THREAD.md phase 3, step 3b: at 1 and 2 the message stream and the pacer run here, so a
			// due tick can go to the logic thread when the draw's sync point is done
			LogicThread::prepareOverlap();
#ifdef DEBUG_LOGGING
			GameEngine_markPass( "prepare" );
#endif
			/* -directorrecord's panes: every pane past the first is drawn first, for the recording only
				 and never presented, then the frame everybody sees.  W3D's clock stands still for every
				 draw after the first on one client frame, so nothing animates twice. */
			for( Int pane = 1; pane < TheObserverCamera.getDrawnPaneCount(); pane++ )
			{
				TheObserverCamera.beginPanePass( pane );
				TheDisplay->DRAW();
				TheObserverCamera.endPanePass();
			}
			TheDisplay->DRAW();
#ifdef DEBUG_LOGGING
			GameEngine_markPass( "draw" );
			drawEnd = Clock_Ticks();
			Int64 freq;
			freq = Clock_Ticks_Per_Second();
			if( freq > 0 )
				TheClientDrawMS = (Real)((double)(drawEnd - drawStart) * 1000.0 / (double)freq);
#endif
		}
		else
		{
			//
			// The particle manager is updated from inside the draw, and its update is the only thing
			// that ever retires a particle system.  Skipping the draw therefore left every system the
			// logic created standing for the rest of the run: a four-player brutal match on one seed
			// held 1,008 of them at frame 6,000, 13,861 at 18,000 and 26,811 at 30,000, growing in a
			// straight line and never coming down.  30,000 frames is the length of a batch match.
			//
			// It cannot move the simulation: ParticleSys.cpp draws on GameClientRandomValue in all
			// thirty-three places it wants a random number and never on the logic stream, so this is
			// the same bookkeeping a rendered run does, on a run that has no picture.  The same seed
			// ends with 138 systems instead of 26,811, and the run takes 19.1s against 18.8 and 19.0.
			//
			if( TheParticleSystemManager )
				TheParticleSystemManager->update();
			// The light pulses are the same story: only the render faded and parked them, so a headless
			// match kept every muzzle flash of the match switched on, and each new one walked them all.
			TheDisplay->stepDynamicLights();
		}
	}

	{
		// let display string factory handle its update
		TheDisplayStringManager->update();
	}

	{
		// update the shell
		TheShell->UPDATE();
#ifdef DEBUG_LOGGING
		GameEngine_markPass( "shell" );		// (G360)
#endif
	}

	{
		// update the in game UI 
		TheInGameUI->UPDATE();
#ifdef DEBUG_LOGGING
		GameEngine_markPass( "ui: camera" );		// (G360)
#endif
	}

	{
		// 2026-12-01: the replay's quick saves, where the rewind points are taken (after the interface's
		// update, the logic between two frames): a save at each dot while a match is played, and while a replay
		// is watched the check against the match's saves (QuickSaves.h)
		QuickSaves_update();
		// 2026-12-03: and the save or load Alt+S / Alt+L asked for, at the same place between two frames
		QuickSaves_serviceKeys();
		// (G86) a new match's load screen, held while its first frames run behind it, goes once they run smooth
		TheGameLogic->updateHeldLoadScreen();
		// (G28c) and a replay picked in the replay list opened in a match (ReplayMenu.cpp): the match put away, the replay on
		extern void ReplayMenu_watchPicked( void );
		ReplayMenu_watchPicked();
	}
}  // end update

/** -----------------------------------------------------------------------------------------------
 * Call the given callback function for each object contained within the given region.
 */
/** (G102) Which drawables a region holds, a slot each, on the job pool: the position of every drawable
	* is a wait on memory, and most of a big match's drawables are outside the view. */
struct RegionFlagJob
{
	Drawable *const *drawables;
	UnsignedByte *flags;
	Region3D region;
	GameClient::DrawableAskPtr ask;		///< (G182) put to those inside, if given: its answer is the flag
};

static void flagDrawableInRegion( Int index, void *context )
{
	RegionFlagJob *job = (RegionFlagJob *)context;
	Drawable *draw = job->drawables[ index ];
	UnsignedByte inside = 0;
	if( draw )
	{
		const Coord3D *pos = draw->getPosition();
		const Region3D &region = job->region;
		inside = ( pos->x >= region.lo.x && pos->x <= region.hi.x &&
							 pos->y >= region.lo.y && pos->y <= region.hi.y &&
							 pos->z >= region.lo.z && pos->z <= region.hi.z ) ? 1 : 0;
		if( inside && job->ask )
			inside = job->ask( draw, -1 );
	}
	job->flags[ index ] = inside;
}

/// (G102) below this many drawables the list walk is quicker than the fork
static const Int DRAWABLE_POOL_MIN_SLOTS = 1024;
static const Int DRAWABLE_SLOTS_PER_CLAIM = 256;

/// (G102) a pool pass over the array is for the main thread, between ticks or inside the window, not nested
static Bool drawablePoolPassAllowed( void )
{
	return !LogicThread::t_isLogicThread && !JobSystem::isWorkerThread();
}

/** (G102) The sync point's walk of every drawable (W3DDisplay's takeReadsForRender): the conditions the
	* client set are flushed, then the drawable's look is taken for the render.  On the job pool: which
	* drawables have conditions to flush, then the flushes themselves in the list's order on this thread (they
	* make render objects), then every look.  A look is taken after every flush rather than after its own
	* drawable's, so it is the state the render will draw: what one drawable's flush does to another (a
	* container hiding its rider) shows the same picture, not the next. */
struct DrawableArrayJob
{
	Drawable *const *drawables;
	UnsignedByte *flags;
};

static void flagModelDirty( Int index, void *context )
{
	DrawableArrayJob *job = (DrawableArrayJob *)context;
	const Drawable *draw = job->drawables[ index ];
	job->flags[ index ] = ( draw && draw->friend_isModelDirty() ) ? 1 : 0;
}

static void takeDrawableLook( Int index, void *context )
{
	DrawableArrayJob *job = (DrawableArrayJob *)context;
	Drawable *draw = job->drawables[ index ];
	if( draw )
		draw->takeLookForDraw();
}

void GameClient::takeLooksForDraw( void )
{
	const Int slots = (Int)m_drawableArray.size();
	if( slots < DRAWABLE_POOL_MIN_SLOTS || !drawablePoolPassAllowed() )
	{
		for( Drawable *draw = m_drawableList; draw; draw = draw->getNextDrawable() )
		{
			prefetchPlaceWalk( draw->getNextDrawable() );		// (G57) the one after next
			// flushes the conditions the client set; inside the window the scene's dirty walk is a no-op
			draw->getDrawModules();
			draw->takeLookForDraw();
		}
		return;
	}

	m_lookFlags.resize( slots );
	DrawableArrayJob dirty = { &m_drawableArray[ 0 ], &m_lookFlags[ 0 ] };
	JobSystem::parallel_for( slots, DRAWABLE_SLOTS_PER_CLAIM, flagModelDirty, &dirty );
	for( Int i = slots - 1; i >= 0; --i )
	{
		if( m_lookFlags[ i ] == 0 )
			continue;
		Drawable *draw = m_drawableArray[ i ];
		if( draw )
			draw->getDrawModules();
	}
	// the array again: a flush that linked a drawable may have moved it (the new one is not looked at,
	// as the list walk, which it went in front of, did not look at it either)
	DrawableArrayJob looks = { &m_drawableArray[ 0 ], NULL };
	JobSystem::parallel_for( slots, DRAWABLE_SLOTS_PER_CLAIM, takeDrawableLook, &looks );
}

struct DrawableStepJob
{
	Drawable *const *drawables;
	UnsignedByte *left;
	Int slots;
	GameClient::DrawableStepPtr step;
	void *userData;
	GameClient::DrawableKeepPtr keep;		///< (G266) or NULL
	const Int *at;											///< (G266) stepDrawablesOf: the places it goes to
};

enum { STEP_LEFT = 1, STEP_KEPT = 2 };		///< drawableStepJob's answers

static void drawableStepJob( Int index, void *context )
{
	const DrawableStepJob &job = *(const DrawableStepJob *)context;
	enum { AHEAD = 6 };
	if( index + AHEAD < job.slots && job.drawables[ index + AHEAD ] != NULL )
		GameClient::prefetchDrawable( job.drawables[ index + AHEAD ] );
	Drawable *draw = job.drawables[ index ];
	UnsignedByte answer = 0;
	if( draw != NULL )
	{
		if( !(*job.step)( draw, job.userData ) )
			answer = STEP_LEFT;
		else if( job.keep != NULL && (*job.keep)( draw ) )
			answer = STEP_KEPT;
	}
	job.left[ index ] = answer;
}

static void drawableStepAtJob( Int index, void *context )
{
	const DrawableStepJob &job = *(const DrawableStepJob *)context;
	enum { AHEAD = 6 };
	if( index + AHEAD < job.slots && job.drawables[ job.at[ index + AHEAD ] ] != NULL )
		GameClient::prefetchDrawable( job.drawables[ job.at[ index + AHEAD ] ] );
	Drawable *draw = job.drawables[ job.at[ index ] ];
	UnsignedByte answer = 0;
	if( draw != NULL )
	{
		if( !(*job.step)( draw, job.userData ) )
			answer = STEP_LEFT;
		else if( job.keep != NULL && (*job.keep)( draw ) )
			answer = STEP_KEPT;
	}
	job.left[ index ] = answer;
}

/* (G266) A walk that concerns only a few of the drawables, told which by an earlier one.  Between two ticks the smooth motion went
	 through all of nine thousand for the one in eight that moves, and again to put those back: half a millisecond of every such
	 picture on this thread, and three of the helpers'. */
Bool GameClient::stepDrawablesOf( const DrawableSlots &slots, DrawableStepPtr step, GameClientFuncPtr left, void *userData,
	DrawableKeepPtr keep, DrawableSlots *kept )
{
	if( slots.turn != m_drawableArrayTurn )
		return FALSE;
	if( kept == NULL )
		keep = NULL;
	if( kept != NULL )
	{
		kept->at.clear();
		kept->turn = m_drawableArrayTurn;
	}
	const Int count = (Int)slots.at.size();
	if( count == 0 )
		return TRUE;
	enum { FEW = 48 };
	if( count < FEW || !drawablePoolPassAllowed() )
	{
		for( Int i = 0; i < count; ++i )
		{
			Drawable *draw = m_drawableArray[ slots.at[ i ] ];
			if( draw == NULL )
				continue;
			if( !(*step)( draw, userData ) )
				(*left)( draw, userData );
			if( keep != NULL && m_drawableArray[ slots.at[ i ] ] == draw && (*keep)( draw ) )
				kept->at.push_back( slots.at[ i ] );
		}
		return TRUE;
	}
	static std::vector< UnsignedByte > s_left;		// main thread only
	s_left.resize( count );
	DrawableStepJob job = { &m_drawableArray[ 0 ], &s_left[ 0 ], count, step, userData, keep, &slots.at[ 0 ] };
	JobSystem::parallel_for( count, 16, drawableStepAtJob, &job );
	for( Int i = 0; i < count; ++i )
	{
		if( s_left[ i ] == 0 || slots.at[ i ] >= (Int)m_drawableArray.size() )
			continue;
		Drawable *draw = m_drawableArray[ slots.at[ i ] ];
		if( draw == NULL )
			continue;
		if( ( s_left[ i ] & STEP_LEFT ) != 0 )
			(*left)( draw, userData );
		if( keep != NULL && ( ( s_left[ i ] & STEP_KEPT ) != 0 || ( m_drawableArray[ slots.at[ i ] ] == draw && (*keep)( draw ) ) ) )
			kept->at.push_back( slots.at[ i ] );
	}
	return TRUE;
}

void GameClient::stepDrawables( DrawableStepPtr step, GameClientFuncPtr left, void *userData, DrawableKeepPtr keep, DrawableSlots *kept )
{
	if( kept == NULL )
		keep = NULL;
	if( kept != NULL )
	{
		kept->at.clear();
		kept->turn = 0;
	}
	const Int slots = (Int)m_drawableArray.size();
	if( slots < DRAWABLE_POOL_MIN_SLOTS || !drawablePoolPassAllowed() )
	{
		for( Drawable *draw = m_drawableList, *next = NULL; draw; draw = next )
		{
			next = draw->getNextDrawable();
			prefetchPlaceWalk( next );
			if( !(*step)( draw, userData ) )
				(*left)( draw, userData );
			if( keep != NULL && draw->friend_getClientArrayIndex() >= 0 && (*keep)( draw ) )
				kept->at.push_back( draw->friend_getClientArrayIndex() );
		}
		if( kept != NULL )
			kept->turn = m_drawableArrayTurn;
		return;
	}
	static std::vector< UnsignedByte > s_left;		// main thread only
	s_left.resize( slots );
	DrawableStepJob job = { &m_drawableArray[ 0 ], &s_left[ 0 ], slots, step, userData, keep, NULL };
	JobSystem::parallel_for( slots, DRAWABLE_SLOTS_PER_CLAIM, drawableStepJob, &job );
	for( Int i = slots - 1; i >= 0; --i )
	{
		if( s_left[ i ] == 0 )
			continue;
		Drawable *draw = i < (Int)m_drawableArray.size() ? m_drawableArray[ i ] : NULL;
		if( draw == NULL )
			continue;
		if( ( s_left[ i ] & STEP_LEFT ) != 0 )
			(*left)( draw, userData );
		if( keep != NULL && ( ( s_left[ i ] & STEP_KEPT ) != 0 || ( m_drawableArray[ i ] == draw && (*keep)( draw ) ) ) )
			kept->at.push_back( i );
	}
	if( kept != NULL )
		kept->turn = m_drawableArrayTurn;
}

//-------------------------------------------------------------------------------------------------
struct DrawablePlaceJob
{
	Drawable *const *drawables;
	Real *places;			///< four to a drawable
	Int slots;
};

static void takeDrawablePlace( Int index, void *context )
{
	const DrawablePlaceJob &job = *(const DrawablePlaceJob *)context;
	enum { AHEAD = 8 };
	if( index + AHEAD < job.slots && job.drawables[ index + AHEAD ] != NULL )
		GameClient::prefetchDrawable( job.drawables[ index + AHEAD ] );
	const Drawable *draw = job.drawables[ index ];
	Real *to = &job.places[ index * 4 ];
	if( draw == NULL )
	{
		const Real NOWHERE = 1.0e30f;		// in no region
		to[ 0 ] = to[ 1 ] = to[ 2 ] = NOWHERE;
		to[ 3 ] = 0.0f;
		return;
	}
	const Coord3D *pos = draw->getPosition();
	to[ 0 ] = pos->x;
	to[ 1 ] = pos->y;
	to[ 2 ] = pos->z;
	to[ 3 ] = 0.0f;
}

/** (G301) What the client moves itself between two of its frames is no further than the regions' overscan covers; what was linked
	* since is looked at here, and what was unlinked is a hole in the array of the drawables. */
Bool GameClient::takePlaces( void )
{
	const Int slots = (Int)m_drawableArray.size();
	extern unsigned TheDrawingAsBefore;		// dx11runtime.h: 134217728 = DRAWING_AS_BEFORE_PLACES
	if( slots < DRAWABLE_POOL_MIN_SLOTS || !drawablePoolPassAllowed() || ( TheDrawingAsBefore & 134217728 ) != 0 )
		return FALSE;
	if( LogicThread::isInsideWindow() )		// a tick may be moving them; kept ones only
		return m_drawablePlacesTurn == m_drawableArrayTurn && (Int)m_drawablePlaces.size() == slots;
	const Bool again = m_drawablePlacesFrame != m_frame || m_drawablePlacesTurn != m_drawableArrayTurn || (Int)m_drawablePlaces.size() > slots;
	const Int from = again ? 0 : (Int)m_drawablePlaces.size();
	if( from == slots )
		return TRUE;
	m_drawablePlaces.resize( slots );
	DrawablePlaceJob job = { &m_drawableArray[ 0 ], &m_drawablePlaces[ 0 ].x, slots };
	if( slots - from >= DRAWABLE_POOL_MIN_SLOTS )
		JobSystem::parallel_for( slots, DRAWABLE_SLOTS_PER_CLAIM, takeDrawablePlace, &job );
	else
		for( Int i = from; i < slots; ++i )
			takeDrawablePlace( i, &job );
	m_drawablePlacesFrame = m_frame;
	m_drawablePlacesTurn = m_drawableArrayTurn;
	return TRUE;
}

/// the places of a row that are inside the box, the last first; the heights count if `tall`
static void placesInside( const Real *places, Int count, const Region3D &box, Bool heights, std::vector< Int > &inside )
{
	const Real lowZ = heights ? box.lo.z : -1.0e31f, highZ = heights ? box.hi.z : 1.0e31f;
#if defined(_M_X64) || defined(__SSE2__)
	const __m128 low = _mm_setr_ps( box.lo.x, box.lo.y, lowZ, -1.0f ), high = _mm_setr_ps( box.hi.x, box.hi.y, highZ, 1.0f );
	for( Int i = count - 1; i >= 0; --i )
	{
		const __m128 at = _mm_loadu_ps( &places[ i * 4 ] );
		if( _mm_movemask_ps( _mm_and_ps( _mm_cmpge_ps( at, low ), _mm_cmple_ps( at, high ) ) ) == 15 )
			inside.push_back( i );
	}
#else
	for( Int i = count - 1; i >= 0; --i )
	{
		const Real *at = &places[ i * 4 ];
		// no jump for each of the six: nearly all fail one of them, and which one is anybody's guess
		const Int in = (Int)( at[ 0 ] >= box.lo.x ) & (Int)( at[ 0 ] <= box.hi.x ) & (Int)( at[ 1 ] >= box.lo.y ) & (Int)( at[ 1 ] <= box.hi.y )
			& (Int)( at[ 2 ] >= lowZ ) & (Int)( at[ 2 ] <= highZ );
		if( in != 0 )
			inside.push_back( i );
	}
#endif
}

Bool GameClient::findDrawablesOver( const Region3D &region, DrawableSlots &slots )
{
	slots.at.clear();
	slots.turn = 0;
	if( !takePlaces() )
		return FALSE;
	placesInside( &m_drawablePlaces[ 0 ].x, (Int)m_drawablePlaces.size(), region, FALSE, slots.at );
	slots.turn = m_drawableArrayTurn;
	return TRUE;
}

struct AskInsideJob
{
	Drawable *const *drawables;
	const Int *at;
	UnsignedByte *flags;
	GameClient::DrawableAskPtr ask;
};

static void askDrawableInside( Int index, void *context )
{
	const AskInsideJob &job = *(const AskInsideJob *)context;
	Drawable *draw = job.drawables[ job.at[ index ] ];
	job.flags[ index ] = draw != NULL ? job.ask( draw, index ) : 0;
}

void GameClient::iterateDrawablesInRegion( Region3D *region, GameClientFuncPtr userFunc, void *userData )
{
	iterateDrawablesAsked( region, userFunc, userData, NULL );
}

Int GameClient::iterateDrawablesAsked( Region3D *region, GameClientFuncPtr userFunc, void *userData, DrawableAskPtr ask, DrawableTakePtr take )
{
	/* (G102) With a region and a big list: the region's test on the job pool, then the calls in the list's
		 order (the array's backwards).  A call cannot reach a drawable the test had not seen: one made in a
		 call is linked past the array's end, where the list puts it first, behind the walk, and one a call
		 destroys is a hole the loop skips.  One walk at a time: a call that walks again takes the list. */
	static Bool s_regionPassBusy = FALSE;
	const Int slots = (Int)m_drawableArray.size();
	if( region != NULL && slots >= DRAWABLE_POOL_MIN_SLOTS && !s_regionPassBusy && drawablePoolPassAllowed() )
	{
		s_regionPassBusy = TRUE;
		const Bool placed = takePlaces();		// (G301) their places from the row, and the question to those inside alone
		if( !placed )
		{
			m_drawableFlags.resize( slots );
			RegionFlagJob job = { &m_drawableArray[ 0 ], &m_drawableFlags[ 0 ], *region, ask };
			JobSystem::parallel_for( slots, ask ? DRAWABLE_SLOTS_PER_CLAIM / 4 : DRAWABLE_SLOTS_PER_CLAIM, flagDrawableInRegion, &job );
		}
		/* (G168) Where they are is written down first, so what the calls will read of the ones ahead - the drawable, its object and its
			 draw module, what hangs on those - is asked for in time: half of these walks was waiting for it.  Each is looked up again
			 when its turn comes, as a call may have destroyed it. */
		static std::vector< Int > s_inRegion;
		static std::vector< Int > s_taken;		// (G451) beside it: which one of those asked it is when the pool has done its work, else -1
		s_inRegion.clear();
		s_taken.clear();
		const UnsignedByte called = ask ? 2 : 1;
		Int onlyCounted = 0;
		if( placed )
		{
			placesInside( &m_drawablePlaces[ 0 ].x, slots, *region, TRUE, s_inRegion );
			const Int inside = (Int)s_inRegion.size();
			if( ask != NULL && inside > 0 )
			{
				m_drawableFlags.resize( inside );
				AskInsideJob job = { &m_drawableArray[ 0 ], &s_inRegion[ 0 ], &m_drawableFlags[ 0 ], ask };
				JobSystem::parallel_for( inside, take != NULL ? (Int)ASKED_A_CLAIM : 16, askDrawableInside, &job );
				if( take != NULL )
					s_taken.resize( inside );
				Int kept = 0;
				for( Int i = 0; i < inside; ++i )
				{
					if( m_drawableFlags[ i ] == called || ( take != NULL && m_drawableFlags[ i ] == 3 ) )
					{
						if( take != NULL )
							s_taken[ kept ] = m_drawableFlags[ i ] == 3 ? i : -1;
						s_inRegion[ kept++ ] = s_inRegion[ i ];
					}
					else if( m_drawableFlags[ i ] != 0 )
						++onlyCounted;
				}
				s_inRegion.resize( kept );
				if( take != NULL )
					s_taken.resize( kept );
			}
		}
		for( Int i = placed ? -1 : slots - 1; i >= 0; --i )
		{
			// (G295) eight at a time where nothing is in the region: most of a big match is not
			while( i >= 7 )
			{
				unsigned long long eight;
				memcpy( &eight, &m_drawableFlags[ i - 7 ], sizeof( eight ) );
				if( eight != 0 )
					break;
				i -= 8;
			}
			if( i < 0 )
				break;
			if( m_drawableFlags[ i ] == called )
				s_inRegion.push_back( i );
			else if( m_drawableFlags[ i ] != 0 )
				++onlyCounted;
		}
		const Int count = (Int)s_inRegion.size();
		enum { OWN = 9, HANGS_ON_IT = 5, HANGS_ON_THAT = 2 };
		const Int *const taken = (Int)s_taken.size() == count && count > 0 ? &s_taken[ 0 ] : NULL;		// (G451)
		for( Int k = 0; k < count; ++k )
		{
			const Drawable *ahead = k + OWN < count && ( taken == NULL || taken[ k + OWN ] < 0 ) ? m_drawableArray[ s_inRegion[ k + OWN ] ] : NULL;
			if( ahead )
				ahead->askForView( 0 );
			ahead = k + HANGS_ON_IT < count && ( taken == NULL || taken[ k + HANGS_ON_IT ] < 0 ) ? m_drawableArray[ s_inRegion[ k + HANGS_ON_IT ] ] : NULL;
			if( ahead )
				ahead->askForView( 1 );
			ahead = k + HANGS_ON_THAT < count && ( taken == NULL || taken[ k + HANGS_ON_THAT ] < 0 ) ? m_drawableArray[ s_inRegion[ k + HANGS_ON_THAT ] ] : NULL;
			if( ahead )
				ahead->askForView( 2 );
			Drawable *draw = m_drawableArray[ s_inRegion[ k ] ];
			if( draw == NULL )
				continue;
			if( taken != NULL && taken[ k ] >= 0 )
				(*take)( draw, taken[ k ] );
			else
				(*userFunc)( draw, userData );
		}
		s_regionPassBusy = FALSE;
		return onlyCounted;
	}

	Drawable *draw, *nextDrawable;

	for( draw = m_drawableList; draw; draw=nextDrawable )
	{
		nextDrawable = draw->getNextDrawable();
		prefetchPlaceWalk( nextDrawable );		// (G57) the one after next, while this one is looked at

		Coord3D pos = *draw->getPosition();
		if( region == NULL ||
			  (pos.x >= region->lo.x && pos.x <= region->hi.x &&
			   pos.y >= region->lo.y && pos.y <= region->hi.y &&
				 pos.z >= region->lo.z && pos.z <= region->hi.z) )
		{
			(*userFunc)( draw, userData );
		}
	}
	return 0;
}

/**Helper function to update fake GLA structures to become visible to certain players.
We should only call this during critical moments, such as changing teams, changing to
observer, etc.*/
void GameClient::updateFakeDrawables(void)
{
	for( Drawable *draw = getDrawableList(); draw; draw = draw->getNextDrawable() )
	{
		const Object *object=draw->getObject();

		if( object && object->isKindOf( KINDOF_FS_FAKE ) )
		{	
			Relationship rel=ThePlayerList->getLocalPlayer()->getRelationship(object->getTeam());
			if (rel == ALLIES || rel == NEUTRAL)
				draw->setTerrainDecal(TERRAIN_DECAL_SHADOW_TEXTURE);
			else
				draw->setTerrainDecal(TERRAIN_DECAL_NONE);
		}
	}
}

/** -----------------------------------------------------------------------------------------------
 * Destroy the drawable immediately.
 */
void GameClient::destroyDrawable( Drawable *draw )
{
	// remove any notion of the Drawable in the in-game user interface
	TheInGameUI->disregardDrawable( draw );

	//
	// because drawables and objects are tightly coupled, not only MUST we maintain
	// our links in all instances, but it is NECESSARY for the client to actually
	// modify data in the logic, that is the pointer in an object to *this* drawable
	//
	Object *obj = draw->getObject();
	if( obj )
	{

		DEBUG_ASSERTCRASH( obj->getDrawable() == draw, ("Object/Drawable pointer mismatch!\n") );
		obj->friend_bindToDrawable( NULL );

	}  // end if

	/* LOGIC-THREAD.md phase 2, M4.  Inside a tick the drawable forgets its object, which the tick may
		 delete before the flush, and leaves the selection after the tick (disregardDrawable queues it).
		 Phase 3: it stays in the list and the lookup, which the render walks beside the tick, and only
		 the tick's own lookups stop finding it; linkDrawablesOfTick takes it out after the tick.  Its draw
		 modules, render objects, shadows and sounds go in flushDestroyedDrawables, once the flush has run
		 the work other drawables deferred. */
	if( Drawable::tickDefersLifetime() )
	{
		draw->friend_forgetObject();
		m_destroyedInTick.push_back( draw );
		return;
	}

	// remove from the master list
	unlinkDrawable( draw );

	LOGIC_CENSUS( CENSUS_DESTROY_DRAWABLE );

	// what the tick deferred on it happens now or never: the batched trees and props are made, placed
	// and destroyed in one go by startNewGame, and placing them is what hands them to the terrain
	draw->flushPendingTransform( TRUE );

	// remove the drawable from our hash of drawables
	removeDrawableFromLookupTable( draw );

	// free storage
	draw->deleteInstance();

}

//-------------------------------------------------------------------------------------------------
void GameClient::flushDestroyedDrawables( void )
{
	for( size_t i = 0; i < m_destroyedInTick.size(); ++i )
	{
		LOGIC_CENSUS( CENSUS_DESTROY_DRAWABLE );
		// what the tick deferred on it before it died, which flushPendingClientWork no longer finds by ID:
		// the last mine's detonation FX, and the model's last place as on the immediate path above.  One
		// the same tick made was never drawn, and building its render objects only to delete them is not
		// worth the effect: it keeps the transform alone, as before
		Drawable *draw = m_destroyedInTick[ i ];
		if( draw->isRenderPending() )
			draw->flushPendingTransform( FALSE );
		else
			draw->doPendingClientWork( FALSE );
		draw->deleteInstance();
	}
	m_destroyedInTick.clear();
}

//-------------------------------------------------------------------------------------------------
/** LOGIC-THREAD.md phase 3: the list and the lookup take the tick's changes here, at the sync point,
	in the order the tick made them, so the list ends up as it did when they were made at the call.
	First of the flush: the drawables' deferred work and the effects look drawables up. */
void GameClient::linkDrawablesOfTick( void )
{
	for( size_t i = 0; i < m_destroyedInTick.size(); ++i )
	{
		Drawable *draw = m_destroyedInTick[ i ];
		// one the same tick made was never linked
		if( draw->getID() < m_drawableVector.size() && m_drawableVector[ draw->getID() ] == draw )
		{
			unlinkDrawable( draw );
			removeDrawableFromLookupTable( draw );
		}
	}
	for( size_t i = 0; i < m_madeInTick.size(); ++i )
	{
		Drawable *draw = m_madeInTick[ i ];
		// ponytail: a linear search per drawable made, a few dozen a tick; a flag on the drawable if it ever shows
		if( std::find( m_destroyedInTick.begin(), m_destroyedInTick.end(), draw ) != m_destroyedInTick.end() )
			continue;
		addDrawableToLookupTable( draw );
		linkDrawable( draw );
	}
	m_madeInTick.clear();
}

/** -----------------------------------------------------------------------------------------------
 * Given an object id, return the associated object.
 * This method is the primary interface for accessing objects, and should be used
 * instead of pointers to "attach" objects to each other.
 */
Drawable* GameClient::findDrawableByID( const DrawableID id )
{
	LOGIC_CENSUS( CENSUS_GAMECLIENT );
	if( id == INVALID_DRAWABLE_ID )
		return NULL;

	Drawable *draw = (Int)id < m_drawableVector.size() ? m_drawableVector[(Int)id] : NULL;

	// inside the tick the table has not taken the tick's changes yet (linkDrawablesOfTick): the tick
	// still finds what it made and no longer what it destroyed, as when the table changed at the call
	if( Drawable::tickDefersLifetime() )
	{
		if( draw == NULL )
		{
			for( size_t i = 0; i < m_madeInTick.size(); ++i )
				if( m_madeInTick[ i ]->getID() == id )
					draw = m_madeInTick[ i ];
		}
		if( draw && std::find( m_destroyedInTick.begin(), m_destroyedInTick.end(), draw ) != m_destroyedInTick.end() )
			return NULL;
	}
	return draw;
}

// ------------------------------------------------------------------------------------------------
/** Add drawable to lookup table for fast id searching */
// ------------------------------------------------------------------------------------------------
void GameClient::addDrawableToLookupTable(Drawable *draw )
{

	// sanity
	if( draw == NULL )
		return;

	// made inside a tick: linkDrawablesOfTick adds it (registerDrawable)
	if( Drawable::tickDefersLifetime() )
	{
		m_madeInTick.push_back( draw );
		return;
	}

	// add to lookup
//	m_drawableHash[ draw->getID() ] = draw;
	DrawableID newID = draw->getID();
	while( newID >= m_drawableVector.size() ) // Fail case is hella rare, so faster to double up on size() call
		m_drawableVector.resize(m_drawableVector.size() * 2, NULL);

	m_drawableVector[ newID ] = draw;

}  // end addDrawableToLookupTable

// ------------------------------------------------------------------------------------------------
/** Remove drawable from lookup table of fast id searching */
// ------------------------------------------------------------------------------------------------
void GameClient::removeDrawableFromLookupTable( Drawable *draw )
{

	// sanity
	if( draw == NULL )
		return;

	// remove from table
//	m_drawableHash.erase( draw->getID() );
	m_drawableVector[ draw->getID() ] = NULL;

}  // end removeDrawableFromLookupTable

//-------------------------------------------------------------------------------------------------
/** Load a map into the game interface */
Bool GameClient::loadMap( AsciiString mapName )
{

	// sanity
	if( mapName.isEmpty() )
		return false;

	assert( 0 );  // who calls this?

	return TRUE;

}  // end loadMap

//-------------------------------------------------------------------------------------------------
/** Unload a map from the game interface */
void GameClient::unloadMap( AsciiString mapName )
{

	assert( 0 );  // who calls this?

}  // end unloadMap

//-------------------------------------------------------------------------------------------------
void GameClient::setTimeOfDay( TimeOfDay tod )
{
	Drawable *draw = firstDrawable();

	while( draw )
	{
		draw->setTimeOfDay( tod );

		draw = draw->getNextDrawable();
	}
}

//-------------------------------------------------------------------------------------------------
void GameClient::assignSelectedDrawablesToGroup( Int group )
{
/*
	Drawable *draw = firstDrawable();
	while( draw )
	{
	
		if( draw->isSelected() && draw->getObject()->isLocallyControlled())
		{
			draw->setDrawableGroup( group );
		}
		else if( draw->getDrawableGroup() == group )
		{
			draw->setDrawableGroup( 0 );
		}

		draw = draw->getNextDrawable();

	}
*/
}

//-------------------------------------------------------------------------------------------------
void GameClient::selectDrawablesInGroup( Int group )
{
/*
	Drawable *draw = firstDrawable();

	// create a message that will assign a group ID to all the selected drawables, this
	// way when we do things with this current selected group of units, we only have
	// to refer to the group ID and not each individual object ID
	GameMessage *teamMsg = TheMessageStream->appendMessage( GameMessage::MSG_CREATE_SELECTED_GROUP );

	//We are creating a new group from scratch.
	teamMsg->appendBooleanArgument( true );

	while( draw )
	{
		int counter = 0;
	
		const Object *object = draw->getObject();

		if( object && draw->getDrawableGroup() == group && object->isLocallyControlled() && !object->isContained() )
		{
			//Only select the object if it is locally controlled and not contained by anything.
			TheInGameUI->selectDrawable(draw);
			teamMsg->appendObjectIDArgument( draw->getObject()->getID() );
		}
		else
		{
			TheInGameUI->deselectDrawable(draw);
		}

		draw = draw->getNextDrawable();
		counter++;
	}

*/
}

// ------------------------------------------------------------------------------------------------
void GameClient::addTextBearingDrawable( Drawable *tbd )
{
	if ( tbd != NULL )
		m_textBearingDrawableList.push_back( tbd );
}
// ------------------------------------------------------------------------------------------------
void GameClient::flushTextBearingDrawables( void )
{

	/////////////////////////////
	// WALK THIS LIST AND CALL EACH DRAWABLES TEXTY STUFF
	/////////////////////////////

	for( TextBearingDrawableListIterator it = m_textBearingDrawableList.begin(); it != m_textBearingDrawableList.end(); ++it )
	  (*it)->drawUIText();

	m_textBearingDrawableList.clear();
}

// ------------------------------------------------------------------------------------------------
Bool GameClient_healthBarPickHit( const IRegion2D& region, const ICoord2D& screen, Int pad )
{
	return screen.x >= region.lo.x - pad && screen.x <= region.hi.x + pad &&
				 screen.y >= region.lo.y - pad && screen.y <= region.hi.y + pad;
}

// ------------------------------------------------------------------------------------------------
Int GameClient_healthBarPickScore( const IRegion2D& region, const ICoord2D& screen )
{
	const Int dx = screen.x - (region.lo.x + region.hi.x) / 2;
	const Int dy = screen.y - (region.lo.y + region.hi.y) / 2;

	return dx * dx + dy * dy;
}

// ------------------------------------------------------------------------------------------------
void GameClient::addHealthBarPickRegion( Drawable *draw, const IRegion2D& region )
{
	HealthBarPickEntry entry;

	entry.region = region;
	entry.id = draw->getID();

	m_healthBarPickList.push_back( entry );
}

// ------------------------------------------------------------------------------------------------
void GameClient::clearHealthBarPickRegions( void )
{
	m_healthBarPickList.clear();
}

// ------------------------------------------------------------------------------------------------
/** Pick by health bar.  This is a *fallback*: the callers reach it only when the pick ray found
	* nothing at all, so it can never take a click away from the unit whose model was actually under
	* the cursor - a bar floats above its own unit and so sits over whatever is standing behind it,
	* and "I clicked the tank at the back and got the one in front" would be worse than the miss it
	* is fixing.  It is also selection-only: the command translators keep the ray, or right-clicking
	* bare ground under a bar would order an attack instead of a move.
	*
	* And it is off entirely while the player already holds a selection.  With a selection in hand
	* the next click is aimed at the world, not shopping for a unit, and every bar on screen is then
	* a trap: a click on bare ground that happens to fall under someone's bar throws the selection
	* away and hands back the unit standing behind it. */
// ------------------------------------------------------------------------------------------------
Drawable *GameClient::pickDrawableByHealthBar( const ICoord2D *screen )
{
	if( TheInGameUI->getSelectCount() > 0 )
		return NULL;

	// the bar is three pixels of art; the click target is the bar plus a finger's width of slack
	const Int pad = REAL_TO_INT_CEIL( 3.0f * TheUIScale() );

	Drawable *best = NULL;
	Int bestScore = 0;

	for( HealthBarPickListIterator it = m_healthBarPickList.begin(); it != m_healthBarPickList.end(); ++it )
	{
		if( !GameClient_healthBarPickHit( it->region, *screen, pad ) )
			continue;

		const Int score = GameClient_healthBarPickScore( it->region, *screen );
		if( best != NULL && score >= bestScore )
			continue;

		//
		// the list is last frame's drawing and this is this frame's click, so a drawable that died in
		// between is genuinely gone
		//
		Drawable *draw = findDrawableByID( it->id );
		if( draw == NULL )
			continue;

		best = draw;
		bestScore = score;
	}

	return best;
}

// ------------------------------------------------------------------------------------------------
GameMessage::Type GameClient::evaluateContextCommand( Drawable *draw,
																											const Coord3D *pos,
																											CommandTranslator::CommandEvaluateType cmdType )
{

	if( m_commandTranslator )
		return m_commandTranslator->evaluateContextCommand( draw, pos, cmdType );
	else
		return GameMessage::MSG_INVALID;

}  // end evaluateContextCommand

//-------------------------------------------------------------------------------------------------
/** Get the ray effect data for a drawable */
void GameClient::getRayEffectData( Drawable *draw, RayEffectData *effectData )
{

	TheRayEffects->getRayEffectData( draw, effectData );

}  // end getRayEffectData

//-------------------------------------------------------------------------------------------------
/** remove the drawble from the ray effects sytem if present */
void GameClient::removeFromRayEffects( Drawable *draw )
{

	TheRayEffects->deleteRayEffect( draw );

}  // end removeFromRayEffects

/** frees all shadow resources used by this module - used by Options screen.*/
void GameClient::releaseShadows(void)
{
	Drawable *draw;
	for( draw = firstDrawable(); draw; draw = draw->getNextDrawable() )
		draw->releaseShadows();
}

/** create shadow resources if not already present. Used by Options screen.*/
void GameClient::allocateShadows(void)
{
	Drawable *draw;
	for( draw = firstDrawable(); draw; draw = draw->getNextDrawable() )
		draw->allocateShadows();
}

//-------------------------------------------------------------------------------------------------
/* The memory figures preloadAssets logs before and after each step: the three it reads of Windows'
	 MEMORYSTATUS.  Windows fills them from GlobalMemoryStatus, as preloadAssets always did.  Elsewhere
	 they come from CPUDetectClass::Query_Memory, the platform code CPUDetectClass itself uses (sysctl
	 and Mach on Darwin, sysconf on Linux), asked again each time and unclamped: CPUDetectClass's own
	 getters stop at 2GB-1, and before and after would read the same on any machine with 2GB free. */
struct PreloadMemoryStatus
{
	size_t availPageFile;
	size_t availPhys;
	size_t availVirtual;
};

static void getPreloadMemoryStatus( PreloadMemoryStatus &status )
{
#if defined(_WIN32)
	MEMORYSTATUS memory;
	GlobalMemoryStatus( &memory );
	status.availPageFile = memory.dwAvailPageFile;
	status.availPhys = memory.dwAvailPhys;
	status.availVirtual = memory.dwAvailVirtual;
#else
	unsigned long long totalPhys, availPhys, totalPage, availPage, totalVirtual, availVirtual;
	CPUDetectClass::Query_Memory( totalPhys, availPhys, totalPage, availPage, totalVirtual, availVirtual );
	status.availPageFile = (size_t)availPage;
	status.availPhys = (size_t)availPhys;
	status.availVirtual = (size_t)availVirtual;
#endif
}

//-------------------------------------------------------------------------------------------------
/** Preload assets for the currently loaded map.  Those assets include all the damage states
	* for every building loaded, as well as any faction units/structures we can build and
	* all their damage states */
//-------------------------------------------------------------------------------------------------
void GameClient::preloadAssets( TimeOfDay timeOfDay )
{

	PreloadMemoryStatus before, after;
	getPreloadMemoryStatus(before);

	// first, for every drawable in the map load the assets for all states we care about
	UnsignedInt since = Clock_Milliseconds();		// (G532)
	Drawable *draw;
	for( draw = firstDrawable(); draw; draw = draw->getNextDrawable() )
		draw->preloadAssets( timeOfDay );
	LogStageClock( "LOADING", "the models of what stands on the map", since );

	//
	// now create a temporary drawble for each of the faction things we can create, preload
	// their assets, and dump the drawable
	//
	AsciiString side;
	const ThingTemplate *tTemplate;
	Int preloaded = 0, considered = 0;
	Int64 preloadStart, preloadEnd, preloadFreq = 0;
	preloadStart = Clock_Ticks();
	for( tTemplate = TheThingFactory->firstTemplate();
			 tTemplate;
			 tTemplate = tTemplate->friend_getNextTemplate() )
	{
		++considered;

		// if this isn't one of the objects that can be preloaded ignore it.  A parachute and what hangs
		// under it (a Supply Drop Zone crate) are made in the tick and asked for their bones in the same
		// tick (ParachuteContain), before their flush; made here first, their module data has the bones
		// already and the tick loads no model (LOGIC-THREAD.md M8)
		if( tTemplate->isKindOf( KINDOF_PRELOAD ) == FALSE && tTemplate->isKindOf( KINDOF_PARACHUTE ) == FALSE
				&& tTemplate->isKindOf( KINDOF_PARACHUTABLE ) == FALSE && !TheGlobalData->m_preloadEverything )
			continue;

		// create the drawable and do the preloading
		draw = TheThingFactory->newDrawable( tTemplate );
		if( draw )
		{
			++preloaded;

			// preload the assets
			draw->preloadAssets( timeOfDay );

			// destroy the drawable
			TheGameClient->destroyDrawable( draw );

		}  // end if

	}  // end for
	preloadEnd = Clock_Ticks();
	preloadFreq = Clock_Ticks_Per_Second();
	DEBUG_LOG(("PRELOAD: %d of %d templates in %.0f ms\n", preloaded, considered,
						 preloadFreq ? (Real)((double)(preloadEnd - preloadStart) * 1000.0 / (double)preloadFreq) : 0.0f));
	getPreloadMemoryStatus(after);

	DEBUG_LOG(("Preloading memory dwAvailPageFile %d --> %d : %d\n",
		before.availPageFile, after.availPageFile, before.availPageFile - after.availPageFile));
	DEBUG_LOG(("Preloading memory dwAvailPhys     %d --> %d : %d\n",
		before.availPhys, after.availPhys, before.availPhys - after.availPhys));
	DEBUG_LOG(("Preloading memory dwAvailVirtual  %d --> %d : %d\n",
		before.availVirtual, after.availVirtual, before.availVirtual - after.availVirtual));
	/*
	DEBUG_LOG(("Preloading memory dwLength        %d --> %d : %d\n",
		before.dwLength, after.dwLength, before.dwLength - after.dwLength));
	DEBUG_LOG(("Preloading memory dwMemoryLoad    %d --> %d : %d\n",
		before.dwMemoryLoad, after.dwMemoryLoad, before.dwMemoryLoad - after.dwMemoryLoad));
	DEBUG_LOG(("Preloading memory dwTotalPageFile %d --> %d : %d\n",
		before.dwTotalPageFile, after.dwTotalPageFile, before.dwTotalPageFile - after.dwTotalPageFile));
	DEBUG_LOG(("Preloading memory dwTotalPhys     %d --> %d : %d\n",
		before.dwTotalPhys , after.dwTotalPhys, before.dwTotalPhys - after.dwTotalPhys));
	DEBUG_LOG(("Preloading memory dwTotalVirtual  %d --> %d : %d\n",
		before.dwTotalVirtual , after.dwTotalVirtual, before.dwTotalVirtual - after.dwTotalVirtual));
	*/

	getPreloadMemoryStatus(before);
	since = Clock_Milliseconds();		// (G532)
	extern std::vector<AsciiString>	debrisModelNamesGlobalHack;
	// i is used after the loop; VC6 for-scope let it escape.
	Int i;
	for (i =0; i<debrisModelNamesGlobalHack.size(); ++i)
	{
		TheDisplay->preloadModelAssets(debrisModelNamesGlobalHack[i]);
	}
	getPreloadMemoryStatus(after);
	debrisModelNamesGlobalHack.clear();

	DEBUG_LOG(("Preloading memory dwAvailPageFile %d --> %d : %d\n",
		before.availPageFile, after.availPageFile, before.availPageFile - after.availPageFile));
	DEBUG_LOG(("Preloading memory dwAvailPhys     %d --> %d : %d\n",
		before.availPhys, after.availPhys, before.availPhys - after.availPhys));
	DEBUG_LOG(("Preloading memory dwAvailVirtual  %d --> %d : %d\n",
		before.availVirtual, after.availVirtual, before.availVirtual - after.availVirtual));

	LogStageClock( "LOADING", "the models of the debris", since );
	since = Clock_Milliseconds();
	TheControlBar->preloadAssets( timeOfDay );
	LogStageClock( "LOADING", "the pictures of the command bar", since );

	getPreloadMemoryStatus(before);
	since = Clock_Milliseconds();
	TheParticleSystemManager->preloadAssets( timeOfDay );
	LogStageClock( "LOADING", "the pictures of the particles", since );
	getPreloadMemoryStatus(after);

	DEBUG_LOG(("Preloading memory dwAvailPageFile %d --> %d : %d\n",
		before.availPageFile, after.availPageFile, before.availPageFile - after.availPageFile));
	DEBUG_LOG(("Preloading memory dwAvailPhys     %d --> %d : %d\n",
		before.availPhys, after.availPhys, before.availPhys - after.availPhys));
	DEBUG_LOG(("Preloading memory dwAvailVirtual  %d --> %d : %d\n",
		before.availVirtual, after.availVirtual, before.availVirtual - after.availVirtual));

	char *textureNames[] = {
		"ptspruce01.tga",
		"exrktflame.tga",
		"cvlimo3_d2.tga",
		"exfthrowerstream.tga",
		"uvrockbug_d1.tga",
		"arcbackgroundc.tga",
		"grade3.tga",
		"framebasec.tga",
		"gradec.tga",
		"frametopc.tga",
		"arcbackgrounda.tga",
		"arcglow2.tga",
		"framebasea.tga",
		"gradea.tga",
		"frametopa.tga",
		"sauserinterface256_002.tga",
		"sauserinterface256_001.tga",
		"unitbackgrounda.tga",
		"sauserinterface256_004.tga",
		"sagentank.tga",
		"sauserinterface256_005.tga",
		"sagenair.tga",
		"sauserinterface256_003.tga",
		"sagenspec.tga",
		"snuserinterface256_003.tga",
		"snuserinterface256_002.tga",
		"unitbackgroundc.tga",
		"snuserinterface256_004.tga",
		"sngenredarm.tga",
		"snuserinterface256_001.tga",
		"sngenspewea.tga",
		"sngensecpol.tga",
		"ciburn.tga",
		"ptmaple02.tga",
		"scuserinterface256_005.tga",
		"scuserinterface256_002.tga",
		"sauserinterface256_006.tga",
		"pmcrates.tga",
		""
	};

	getPreloadMemoryStatus(before);
	for (i=0; *textureNames[i]; ++i)
		TheDisplay->preloadTextureAssets(textureNames[i]);

	getPreloadMemoryStatus(after);

	DEBUG_LOG(("Preloading memory dwAvailPageFile %d --> %d : %d\n",
		before.availPageFile, after.availPageFile, before.availPageFile - after.availPageFile));
	DEBUG_LOG(("Preloading memory dwAvailPhys     %d --> %d : %d\n",
		before.availPhys, after.availPhys, before.availPhys - after.availPhys));
	DEBUG_LOG(("Preloading memory dwAvailVirtual  %d --> %d : %d\n",
		before.availVirtual, after.availVirtual, before.availVirtual - after.availVirtual));

//	preloadTextureNamesGlobalHack2 = preloadTextureNamesGlobalHack;
//	preloadTextureNamesGlobalHack.clear();

}  // end preloadAssets

// ------------------------------------------------------------------------------------------------
/** Given a string name, find the drawable TOC entry (if any) associated with it */
// ------------------------------------------------------------------------------------------------
GameClient::DrawableTOCEntry *GameClient::findTOCEntryByName( AsciiString name )
{

	for( DrawableTOCListIterator it = m_drawableTOC.begin(); it != m_drawableTOC.end(); ++it )
		if( (*it).name == name )
			return &(*it);

	return NULL;

}  // end findTOCEntryByname

// ------------------------------------------------------------------------------------------------
/** Given a drawable TOC identifier, find the drawable TOC if any */
// ------------------------------------------------------------------------------------------------
GameClient::DrawableTOCEntry *GameClient::findTOCEntryById( UnsignedShort id )
{

	for( DrawableTOCListIterator it = m_drawableTOC.begin(); it != m_drawableTOC.end(); ++it )
		if( (*it).id == id )
			return &(*it);

	return NULL;

}  // end findTOCEntryById

// ------------------------------------------------------------------------------------------------
/** Add an drawable TOC entry */
// ------------------------------------------------------------------------------------------------
void GameClient::addTOCEntry( AsciiString name, UnsignedShort id )
{

	DrawableTOCEntry tocEntry;
	tocEntry.name = name;
	tocEntry.id = id;
	m_drawableTOC.push_back( tocEntry );

}  // end addTOCEntry

// ------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 12): the drawables' table of contents by template, as the game logic's
	* (Multi-Core 5 and 7): each template's entry found by name once, every drawable after it finding its entry by
	* its template's address in an open table, where every drawable walked the table by name, twice, in every
	* rewind point.  The same entries in the same order as by name.  This thread's own, its room kept. */
class DrawableTOCByTemplate
{
public:
	void clear( void )
	{
		if( m_slots.empty() )
			m_slots.assign( 512, Slot() );
		else
			std::fill( m_slots.begin(), m_slots.end(), Slot() );
		m_mask = (UnsignedInt)m_slots.size() - 1;
		m_used = 0;
	}
	/// the slot of this template: its id if it was put in, else an empty one to put it in
	UnsignedShort *find( const ThingTemplate *thing, Bool &present )
	{
		if( ( m_used + 1 ) * 2 > (UnsignedInt)m_slots.size() )
			grow();		// never more than half full, so a search always ends
		UnsignedInt at = hashOf( thing ) & m_mask;
		for( ;; )
		{
			Slot &slot = m_slots[ at ];
			if( slot.thing == thing )
			{
				present = TRUE;
				return &slot.id;
			}
			if( slot.thing == NULL )
			{
				present = FALSE;
				slot.thing = thing;		// taken: the caller writes the id
				++m_used;
				return &slot.id;
			}
			at = ( at + 1 ) & m_mask;
		}
	}
	Bool lookup( const ThingTemplate *thing, UnsignedShort &id ) const
	{
		if( m_slots.empty() )
			return FALSE;
		UnsignedInt at = hashOf( thing ) & m_mask;
		for( ;; )
		{
			const Slot &slot = m_slots[ at ];
			if( slot.thing == thing )
			{
				id = slot.id;
				return TRUE;
			}
			if( slot.thing == NULL )
				return FALSE;
			at = ( at + 1 ) & m_mask;
		}
	}
private:
	struct Slot
	{
		Slot( void ) : thing( NULL ), id( 0 ) {}
		const ThingTemplate *thing;
		UnsignedShort id;
	};
	void grow( void )
	{
		std::vector< Slot > old;
		old.swap( m_slots );
		const UnsignedInt size = old.empty() ? 512 : (UnsignedInt)old.size() * 2;
		m_slots.assign( size, Slot() );
		m_mask = size - 1;
		m_used = 0;
		for( size_t i = 0; i < old.size(); ++i )
		{
			if( old[ i ].thing == NULL )
				continue;
			Bool present = FALSE;
			*find( old[ i ].thing, present ) = old[ i ].id;
		}
	}
	static UnsignedInt hashOf( const ThingTemplate *thing )
	{
		const UnsignedInt64 v = (UnsignedInt64)(size_t)thing;
		return (UnsignedInt)( ( ( v ^ ( v >> 29 ) ) * 0x9E3779B97F4A7C15ull ) >> 32 );
	}
	std::vector< Slot > m_slots;
	UnsignedInt m_mask = 0;
	UnsignedInt m_used = 0;
};

static DrawableTOCByTemplate &drawableTOCByTemplate( void )
{
	static thread_local DrawableTOCByTemplate *t_table = NULL;
	if( t_table == NULL )
		t_table = new DrawableTOCByTemplate();		// kept for the thread's life
	return *t_table;
}

// ------------------------------------------------------------------------------------------------
static Bool shouldSaveDrawable(const Drawable* draw)
{
	if (draw->testDrawableStatus(DRAWABLE_STATUS_NO_SAVE))
	{
		if (draw->getObject() == NULL)
		{
			return false;
		}
		else
		{
			DEBUG_CRASH(("You should not ever set DRAWABLE_STATUS_NO_SAVE for a Drawable with an object. (%s)\n",draw->getTemplate()->getName().str()));
		}
	}
	return true;
}

// ------------------------------------------------------------------------------------------------
/** Xfer drawable table of contents */
// ------------------------------------------------------------------------------------------------
void GameClient::xferDrawableTOC( Xfer *xfer )
{

	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// clear our current table of contents
	m_drawableTOC.clear();

	// xfer the table
	UnsignedInt tocCount = 0;
	if( xfer->getXferMode() == XFER_SAVE )
	{
		// generate a new TOC based on the drawables that are in the map (Multi-Core 12: each template found by
		// name once, then by its address; the same entries and ids in the same order as by name each time)
		DrawableTOCByTemplate &byTemplate = drawableTOCByTemplate();
		byTemplate.clear();
		for( Drawable *draw = getDrawableList(); draw; draw = draw->getNextDrawable() )
		{
			if (!shouldSaveDrawable(draw))
				continue;

			const ThingTemplate *thing = draw->getTemplate();
			Bool present = FALSE;
			UnsignedShort *slot = byTemplate.find( thing, present );
			if( present )
				continue;

			// if is this drawable name already in the TOC, its entry; else add this entry to the TOC
			DrawableTOCEntry *entry = findTOCEntryByName( thing->getName() );
			if( entry != NULL )
			{
				*slot = entry->id;
				continue;
			}
			addTOCEntry( thing->getName(), ++tocCount );
			*slot = (UnsignedShort)tocCount;

		}  // end for obj

		// xfer entries in the TOC
		xfer->xferUnsignedInt( &tocCount );

		// xfer each TOC entry
		DrawableTOCListIterator it;
		DrawableTOCEntry *tocEntry;
		for( it = m_drawableTOC.begin(); it != m_drawableTOC.end(); ++it )
		{

			// get this toc entry
			tocEntry = &(*it);

			// xfer the name
			xfer->xferAsciiString( &tocEntry->name );

			// xfer the paired id
			xfer->xferUnsignedShort( &tocEntry->id );

		}  // end for

	}  // end if
	else
	{
		AsciiString templateName;
		UnsignedShort id;

		// how many entries are we going to read
		xfer->xferUnsignedInt( &tocCount );

		// read all the entries
		for( UnsignedInt i = 0; i < tocCount; ++i )
		{

			// read the name
			xfer->xferAsciiString( &templateName );

			// read the id
			xfer->xferUnsignedShort( &id );
			
			// add this to the TOC
			addTOCEntry( templateName, id );
					
		}  // end for i

	}  // end else

}  // end xferDrawableTOC

// ------------------------------------------------------------------------------------------------
/** Xfer method for Game Client
  * Version History:
  * 1: Initial
  * 2: Adding mission briefing history
	* 3: Added block markers around drawable data, no version checking is done and therefore
	*		 this version breaks compatibility with previous versions. (CBD)
 */
// ------------------------------------------------------------------------------------------------
void GameClient::xfer( Xfer *xfer )
{

	// version
	XferVersion currentVersion = 3;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// client frame number
	xfer->xferUnsignedInt( &m_frame );

	//
	// note that we do not do the id counter here, we did it in the game state block because
	// it's important to do that part very early in the load process
	//
	// !!!DON'T DO THIS!!! ----> xfer->xferDrawableID( &m_nextDrawableID ); <---- !!!DON'T DO THIS!!! 

	//
	// xfer a table of contents that contain thing template and indentifier pairs.  this
	// table of contents is good for this save file only as unique numbers are only
	// generated and stored for the actual things that are on this map
	//
	xferDrawableTOC( xfer );

	// drawable count
	Drawable *draw;
	UnsignedShort drawableCount = 0;
	for( draw = getDrawableList(); draw; draw = draw->getNextDrawable() )
	{
		if (xfer->getXferMode() == XFER_SAVE && !shouldSaveDrawable(draw))
			continue;
		drawableCount++;
	}
	xfer->xferUnsignedShort( &drawableCount );

	// drawable data
	DrawableTOCEntry *tocEntry;
	ObjectID objectID;
	if( xfer->getXferMode() == XFER_SAVE )
	{
	
		// iterate all drawables
		for( draw = getDrawableList(); draw; draw = draw->getNextDrawable() )
		{
			if (!shouldSaveDrawable(draw))
				continue;

			// get TOC entry for this drawable (Multi-Core 12: by its template, as the table was built)
			UnsignedShort tocID = 0;
			if( !drawableTOCByTemplate().lookup( draw->getTemplate(), tocID ) )
			{
				tocEntry = findTOCEntryByName( draw->getTemplate()->getName() );
				if( tocEntry == NULL )
				{

					DEBUG_CRASH(( "GameClient::xfer - Drawable TOC entry not found for '%s'\n", draw->getTemplate()->getName().str() ));
					throw SC_INVALID_DATA;

				}  // end if
				tocID = tocEntry->id;
			}

			// xfer toc id entry
			xfer->xferUnsignedShort( &tocID );

			// begin data block
			xfer->beginBlock();

			// write the object ID this drawable is attached to
			objectID = draw->getObject() ? draw->getObject()->getID() : INVALID_ID;
			xfer->xferObjectID( &objectID );

			// write snapshot data
			xfer->xferSnapshot( draw );

			// end data block
			xfer->endBlock();

		}  // end for, draw

	}  // end if, save
	else
	{
		UnsignedShort tocID;
		const ThingTemplate *thingTemplate;
		Int dataSize;

		// read all entries
		for( UnsignedShort i = 0; i < drawableCount; ++i )
		{

			// read toc id entry
			xfer->xferUnsignedShort( &tocID );

			// find TOC entry with this identifier
			tocEntry = findTOCEntryById( tocID );
			if( tocEntry == NULL )
			{

				DEBUG_CRASH(( "GameClient::xfer - No TOC entry match for id '%d'\n", tocID ));
				throw SC_INVALID_DATA;

			}  // end if

			// read data block size
			dataSize = xfer->beginBlock();

			// find matching thing template
			thingTemplate = TheThingFactory->findTemplate( tocEntry->name );
			if( thingTemplate == NULL )
			{

				DEBUG_CRASH(( "GameClient::xfer - Unrecognized thing template '%s', skipping.  ENGINEERS - Are you *sure* it's OK to be ignoring this object from the save file???  Think hard about it!\n",
											tocEntry->name.str() ));
				xfer->skip( dataSize );
				continue;

			}  // end if

			// read the object ID this drawable is attached to (if any)
			xfer->xferObjectID( &objectID );

			//
			// if we have an attached object ID, we won't create a new drawable, we'll use the
			// one that has been created and attached to the object already
			//
			if( objectID != INVALID_ID )
			{
				Object *object = TheGameLogic->findObjectByID( objectID );

				// sanity
				if( object == NULL )
				{

					DEBUG_CRASH(( "GameClient::xfer - Cannot find object '%d' that is supposed to be attached to this drawable '%s'\n",
												objectID, thingTemplate->getName().str() ));
					throw SC_INVALID_DATA;

				}  // end if

				// get the drawable from the object
				draw = object->getDrawable();
				if( draw == NULL )
				{

					DEBUG_CRASH(( "GameClient::xfer - There is no drawable attached to the object '%s' (%d) and there should be\n",
												object->getTemplate()->getName().str(), object->getID() ));
					throw SC_INVALID_DATA;

				}  // end if

				// srj sez: some objects (eg, diguised bombtrucks) may have an "abnormal" drawable. so check.
				//
				// note carefully: we do NOT want to use isEquivalentTo() here, because different object reskins
				// SHOULD count as different templates for our purposes here (which are purely visual). however, we
				// do need to compare getFinalOverride, because draw->getTemplate() is always gonna return the final
				// override, while TheThingFactory->findTemplate does not.
				//
				const ThingTemplate* drawTemplate = draw->getTemplate();
				if (drawTemplate->getFinalOverride() != thingTemplate->getFinalOverride())
				{
					TheGameClient->destroyDrawable( draw );
					draw = TheThingFactory->newDrawable( thingTemplate );
					TheGameLogic->bindObjectAndDrawable(object, draw);
				}

			}  // end if
			else
			{

				//
				// there was no object attached to this drawable when we saved, we need to create a
				// whole brand new drawable now
				//
				draw = TheThingFactory->newDrawable( thingTemplate );
				
				// sanity
				if( draw == NULL )
				{

					DEBUG_CRASH(( "GameClient::xfer - Unable to create drawable for '%s'\n",
												thingTemplate->getName().str() ));
					throw SC_INVALID_DATA;

				}  // end if

			}  // end else

			// xfer the drawable data
			xfer->xferSnapshot( draw );

			// end block (not necessary since this is a no-op but symettrically nice)
			xfer->endBlock();

		}  // end for, i

	}  // end else, load
	
	// xfer the in-game mission briefing history list
	if (version >= 2)
	{
		if( xfer->getXferMode() == XFER_SAVE )
		{
			// (Multi-Core 32) not logged for each rewind point, a line or two every second frame of a run-through
			extern thread_local Bool TheCheckpointSaving;
			BriefingList *bList = GetBriefingTextList();
			Int numEntries = bList->size();
			xfer->xferInt(&numEntries);
			if( !TheCheckpointSaving )
				DEBUG_LOG(("Saving %d briefing lines\n", numEntries));
			for (BriefingList::const_iterator bIt = bList->begin(); bIt != bList->end(); ++bIt)
			{
				AsciiString tempStr = *bIt;
				if( !TheCheckpointSaving )
					DEBUG_LOG(("'%s'\n", tempStr.str()));
				xfer->xferAsciiString(&tempStr);
			}
		}
		else // XFER_LOAD
		{
			Int numEntries = 0;
			xfer->xferInt(&numEntries);
			DEBUG_LOG(("Loading %d briefing lines\n", numEntries));
			UpdateDiplomacyBriefingText(AsciiString::TheEmptyString, TRUE); // clear out briefing list first
			while (numEntries-- > 0)
			{
				AsciiString tempStr;
				xfer->xferAsciiString(&tempStr);
				DEBUG_LOG(("'%s'\n", tempStr.str()));
				UpdateDiplomacyBriefingText(tempStr, FALSE);
			}
		}
	}

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 32): xfer's save in parts (GameClient.h).  The head is xfer's up to the count,
	* and lists every drawable the loop there writes, in its order, with the entry it finds for it. */
// ------------------------------------------------------------------------------------------------
void GameClient::xferSaveHead( Xfer *xfer, std::vector< Drawable * > &drawables, std::vector< UnsignedShort > &tocIDs )
{
	// version, as xfer
	XferVersion currentVersion = 3;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// client frame number
	xfer->xferUnsignedInt( &m_frame );

	/* (G352) The list was walked twice, for the table of contents and for the drawables, nine thousand of them late in a big match and each
		 a wait on memory: four of the seven milliseconds the picture stood for a save.  The helpers ask the drawables now, by the array, and
		 the table is made and the list gone through from what they said, in the list's order, which is the array's backwards. */
	static std::vector< const ThingTemplate * > s_things;		// one a place in the array, NULL: none there, or not to be saved; kept
	const Int places = (Int)m_drawableArray.size();
	s_things.resize( places );
	enum { PLACES_A_TASK = 512 };
	runOnReplayWorkers( ( places + PLACES_A_TASK - 1 ) / PLACES_A_TASK, [ & ]( Int task )
	{
		const Int end = min( places, ( task + 1 ) * PLACES_A_TASK );
		for( Int i = task * PLACES_A_TASK; i < end; ++i )
		{
			const Drawable *draw = m_drawableArray[ i ];
			s_things[ i ] = draw != NULL && shouldSaveDrawable( draw ) ? draw->getTemplate() : NULL;
		}
	} );
	drawables.clear();
	tocIDs.clear();
	m_drawableTOC.clear();
	DrawableTOCByTemplate &byTemplate = drawableTOCByTemplate();
	byTemplate.clear();
	static SavedNames s_names;		// (G354)
	s_names.clear();
	UnsignedInt tocCount = 0;
	for( Int i = places - 1; i >= 0; --i )
	{
		const ThingTemplate *thing = s_things[ i ];
		if( thing == NULL )
			continue;
		Bool present = FALSE;
		UnsignedShort *slot = byTemplate.find( thing, present );
		if( !present )
		{
			const DrawableTOCEntry *entry = s_names.mayBeKnown( thing->getName() ) ? findTOCEntryByName( thing->getName() ) : NULL;
			if( entry == NULL )
				addTOCEntry( thing->getName(), ++tocCount );
			*slot = entry != NULL ? entry->id : (UnsignedShort)tocCount;
		}
		drawables.push_back( m_drawableArray[ i ] );
		tocIDs.push_back( *slot );
	}

	// the table of contents, as xferDrawableTOC writes it
	XferVersion tocVersion = 1;
	xfer->xferVersion( &tocVersion, tocVersion );
	xfer->xferUnsignedInt( &tocCount );
	for( DrawableTOCListIterator it = m_drawableTOC.begin(); it != m_drawableTOC.end(); ++it )
	{
		xfer->xferAsciiString( &it->name );
		xfer->xferUnsignedShort( &it->id );
	}

	UnsignedShort drawableCount = (UnsignedShort)drawables.size();
	xfer->xferUnsignedShort( &drawableCount );
}

// ------------------------------------------------------------------------------------------------
/** (Multi-Core 32) drawables first to last of the head's list, as xfer's loop writes each */
// ------------------------------------------------------------------------------------------------
void GameClient::xferSaveDrawables( Xfer *xfer, const std::vector< Drawable * > &drawables, const std::vector< UnsignedShort > &tocIDs,
	Int first, Int last )
{
	for( Int i = first; i < last; ++i )
	{
		Drawable *draw = drawables[ i ];

		// xfer toc id entry
		UnsignedShort tocID = tocIDs[ i ];
		xfer->xferUnsignedShort( &tocID );

		// begin data block
		xfer->beginBlock();

		// write the object ID this drawable is attached to
		ObjectID objectID = draw->getObject() ? draw->getObject()->getID() : INVALID_ID;
		xfer->xferObjectID( &objectID );

		// write snapshot data
		xfer->xferSnapshot( draw );

		// end data block
		xfer->endBlock();
	}
}

// ------------------------------------------------------------------------------------------------
/** (Multi-Core 32) the tail: the in-game mission briefing history list, as xfer writes it */
// ------------------------------------------------------------------------------------------------
void GameClient::xferSaveTail( Xfer *xfer )
{
	BriefingList *bList = GetBriefingTextList();
	Int numEntries = bList->size();
	xfer->xferInt( &numEntries );
	for( BriefingList::const_iterator bIt = bList->begin(); bIt != bList->end(); ++bIt )
	{
		AsciiString tempStr = *bIt;
		xfer->xferAsciiString( &tempStr );
	}
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void GameClient::loadPostProcess( void )
{

	//
	// due to the fact that during the load process we have called newDrawable for drawables
	// without objects, and then overwrote their ids with data from the save file, our allocater
	// id may be far higher than it needs to be.  We'll pull it back down as low as we can
	//
	Drawable *draw;
	for( draw = getDrawableList(); draw; draw = draw->getNextDrawable() )
		if( draw->getID() >= m_nextDrawableID )
			m_nextDrawableID = (DrawableID)((UnsignedInt)draw->getID() + 1);

}  // end loadPostProcess

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void GameClient::crc( Xfer *xfer )
{

}  // end crc
