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

// GameClient.h ///////////////////////////////////////////////////////////////
// GameClient singleton class - defines interface to GameClient methods and drawables
// Author: Michael S. Booth, March 2001

#pragma once

#ifndef _GAME_INTERFACE_H_
#define _GAME_INTERFACE_H_

#include "Common/GameType.h"
#include "Common/LogicThread.h"
#include "Common/MessageStream.h"		// for GameMessageTranslator
#include "Common/Snapshot.h"
#include "Common/STLTypedefs.h"
#include "Common/SubsystemInterface.h"
#include "GameClient/CommandXlat.h"
#include "GameClient/Drawable.h"

// forward declarations
class AsciiString;
class Display;
class DisplayStringManager;
class Drawable;
class FontLibrary;
class GameWindowManager;
class InGameUI;
class Keyboard;
class Mouse;
class ParticleSystemManager;
class TerrainVisual;
class ThingTemplate;
class VideoPlayerInterface;
struct RayEffectData;
class ChallengeGenerals;
class SnowManager;

/// Function pointers for use by GameClient callback functions.
typedef void (*GameClientFuncPtr)( Drawable *draw, void *userData ); 
//typedef std::hash_map<DrawableID, Drawable *, rts::hash<DrawableID>, rts::equal_to<DrawableID> > DrawablePtrHash;
//typedef DrawablePtrHash::iterator DrawablePtrHashIt;

typedef std::vector<Drawable*> DrawablePtrVector;

//-----------------------------------------------------------------------------
/** Does this screen pixel land on a health bar's click target?  `pad` widens the drawn rectangle
	* on all four sides - a bar is three pixels tall, which is a bar to read, not a bar to hit. */
//-----------------------------------------------------------------------------
extern Bool GameClient_healthBarPickHit( const IRegion2D& region, const ICoord2D& screen, Int pad );

//-----------------------------------------------------------------------------
/** Squared pixel distance from the click to the centre of a bar.  When bars overlap - a column of
	* tanks seen side on - the one whose middle the cursor is nearest wins. */
//-----------------------------------------------------------------------------
extern Int GameClient_healthBarPickScore( const IRegion2D& region, const ICoord2D& screen );

//-----------------------------------------------------------------------------
/** The Client message dispatcher, this is the last "translator" on the message
	* stream before the messages go to the network for processing.  It gives
	* the client itself the opportunity to respond to any messages on the stream
	* or create new ones to pass along to the network and logic */
class GameClientMessageDispatcher : public GameMessageTranslator
{
public:
	virtual GameMessageDisposition translateGameMessage(const GameMessage *msg);
	virtual ~GameClientMessageDispatcher() { }
};	


//-----------------------------------------------------------------------------
/**
 * The GameClient class is used to instantiate a singleton which 
 * implements the interface to all GameClient operations such as Drawable access and user-interface functions.
 */
class GameClient : public SubsystemInterface,
									 public Snapshot
{

public:

	GameClient();
	virtual ~GameClient();

	// subsystem methods
	virtual void init( void );																					///< Initialize resources
	virtual void update( void );																				///< Updates the GUI, display, audio, etc
	virtual void reset( void );																					///< reset system

	virtual void setFrame( UnsignedInt frame ) { LOGIC_CENSUS( CENSUS_GAMECLIENT ); m_frame = frame; }	///< Set the GameClient's internal frame number
	virtual void registerDrawable( Drawable *draw );										///< Given a drawable, register it with the GameClient and give it a unique ID

	void addDrawableToLookupTable( Drawable *draw );			///< add drawable ID to hash lookup table
	void removeDrawableFromLookupTable( Drawable *draw );	///< remove drawable ID from hash lookup table

	virtual Drawable *findDrawableByID( const DrawableID id );					///< Given an ID, return the associated drawable

	void setDrawableIDCounter( DrawableID nextDrawableID ) { m_nextDrawableID = nextDrawableID; }
	DrawableID getDrawableIDCounter( void ) { return m_nextDrawableID; }

	virtual Drawable *firstDrawable( void ) { return m_drawableList; }

	virtual GameMessage::Type evaluateContextCommand( Drawable *draw, 
																										const Coord3D *pos, 
																										CommandTranslator::CommandEvaluateType cmdType );
	void addTextBearingDrawable( Drawable *tbd );
	void flushTextBearingDrawables( void);

	void addHealthBarPickRegion( Drawable *draw, const IRegion2D& region );	///< a drawable that just drew a health bar, and where
	void clearHealthBarPickRegions( void );																	///< start a fresh frame's worth
	Drawable *pickDrawableByHealthBar( const ICoord2D *screen );						///< the drawable whose health bar is under this pixel, if any

	void updateFakeDrawables(void);

	/// (G57) a walk of the drawable list asks for the lines of the drawable after `next` and of `next`'s object
	static void prefetchWalk( const Drawable *next );
	/// (G57) the same for a walk that reads only where each drawable is (no object)
	static void prefetchPlaceWalk( const Drawable *next );
	/// (G57) the lines a walk reads of one drawable: its start, its place, its link (addresses only)
	static void prefetchDrawable( const Drawable *draw );
	/// (G57) what the draw asks of the shroud and of a drawable's object, taken for one drawable (update's walk)
	static void noteShroudForDraw( Drawable *draw, Int localPlayerIndex );
	void stepOfClientWalk( Drawable *draw, Int localPlayerIndex, const Int *nonLocalPlayerIndices, Int numNonLocalPlayers );	///< (G137) update's walk, one drawable
	
	virtual void removeFromRayEffects( Drawable *draw );  ///< remove the drawable from the ray effect system if present
	virtual void getRayEffectData( Drawable *draw, RayEffectData *effectData );  ///< get ray effect data for a drawable
	virtual void createRayEffectByTemplate( const Coord3D *start, const Coord3D *end, const ThingTemplate* tmpl ) = 0;  ///< create effect needing start and end location

	virtual void addScorch(const Coord3D *pos, Real radius, Scorches type) = 0;
	virtual void addGroundMark(const Coord3D *pos, Real radius, Int type) {}	///< the Battle Marks option: a burn that fades, nothing logic reads
	virtual void structureFell(const Coord3D *pos, Real radius) {}							///< a building is down: what the client alone does about it
	virtual void splashInWater(const Coord3D *pos, Real radius) {}							///< the Water Splashes option: a blast or a body came down here, nothing logic reads
	virtual void structureCollapsing(Drawable *draw, Real height) {}	///< the Collapse option: this drawable's model as it stands is the building's last, nothing logic reads

	virtual Bool loadMap( AsciiString mapName );  ///< load a map into our scene
	virtual void unloadMap( AsciiString mapName );  ///< unload the specified map from our scene

	virtual void iterateDrawablesInRegion( Region3D *region, GameClientFuncPtr userFunc, void *userData );		///< Calls userFunc for each drawable contained within the region
	/** (G182) The same, but `ask` is put to each drawable first, on a thread of the job pool: 0: userFunc need not be called for it,
		* 1: nor for it, but it counts, 2: userFunc.  Returns how many said 1.  Off the pool userFunc is called for all of them.
		* (G451) With `take`, an answer of 3: the pool's thread has done userFunc's work and laid it by, and `take` fetches it in the drawable's
		* turn among those userFunc is called for.  `ask` is told which one of those in the region it is (below roomForAsked); ASKED_A_CLAIM
		* of them, from a multiple of that on, are one thread's, one after the other.  -1: none, and nothing can be laid by. */
	enum { ASKED_A_CLAIM = 8 };
	typedef UnsignedByte (*DrawableAskPtr)( Drawable *draw, Int item );
	typedef void (*DrawableTakePtr)( Drawable *draw, Int item );
	Int iterateDrawablesAsked( Region3D *region, GameClientFuncPtr userFunc, void *userData, DrawableAskPtr ask, DrawableTakePtr take = NULL );
	Int roomForAsked( void ) const { return (Int)m_drawableArray.size(); }
	/** (G190) 'step' for every drawable: on the job pool when there are many, so it may concern nothing but the drawable; those it
		* answers FALSE for get 'left' after that, on this thread, in the list's order. */
	typedef Bool (*DrawableStepPtr)( Drawable *draw, void *userData );
	/** (G266) With `keep`, those it says TRUE for after the step are written down in `kept`: stepDrawablesOf goes to them alone, as
		* long as their places hold.  FALSE from it: they no longer do, and nothing was done. */
	typedef Bool (*DrawableKeepPtr)( Drawable *draw );
	struct DrawableSlots
	{
		std::vector< Int > at;			///< places in the array, in the list's order
		UnsignedInt turn = 0;				///< the array's turn they are for (m_drawableArrayTurn); 0: none
	};
	void stepDrawables( DrawableStepPtr step, GameClientFuncPtr left, void *userData, DrawableKeepPtr keep = NULL, DrawableSlots *kept = NULL );
	Bool stepDrawablesOf( const DrawableSlots &slots, DrawableStepPtr step, GameClientFuncPtr left, void *userData,
		DrawableKeepPtr keep = NULL, DrawableSlots *kept = NULL );
	/** (G301) The drawables whose place (as of this client frame's first question) is in the region across the map, whatever their
		* height, in the list's order.  FALSE where the places are not kept: a small match, inside the window. */
	Bool findDrawablesOver( const Region3D &region, DrawableSlots &slots );

	virtual Drawable *friend_createDrawable( const ThingTemplate *thing, DrawableStatus statusBits = DRAWABLE_STATUS_NONE ) = 0;
	virtual void destroyDrawable( Drawable *draw );											///< Destroy the given drawable
	void flushDestroyedDrawables( void );		///< delete what destroyDrawable left for after the tick (Drawable::tickDefersLifetime)
	void linkDrawablesOfTick( void );				///< after the tick: what it destroyed leaves the list and the lookup, what it made joins them

	virtual void setTimeOfDay( TimeOfDay tod );													///< Tell all the drawables what time of day it is now

	virtual void selectDrawablesInGroup( Int group );									///< select all drawables belong to the specifies group
	virtual void assignSelectedDrawablesToGroup( Int group );						///< assign all selected drawables to the specified group
	//---------------------------------------------------------------------------------------
	virtual UnsignedInt getFrame( void ) { return LogicThread::isInsideWindow() ? m_frameForDraw : m_frame; }	///< Returns the current simulation frame number
	/** LOGIC-THREAD.md phase 3, step 3b: the frame the render draws.  A tick handed over beside the render
		* moves m_frame to its own frame first (LogicThread::runTick), and the window's clocks (tree sway,
		* move hints, string caches) read the frame they read when the tick ran after the draw. */
	void takeFrameForDraw( void ) { m_frameForDraw = m_frame; }

	//---------------------------------------------------------------------------
	virtual void setTeamColor( Int red, Int green, Int blue ) = 0;  ///< @todo superhack for demo, remove!!!
	virtual void adjustLOD( Int adj ) = 0; ///< @todo hack for evaluation, remove.

	virtual void releaseShadows(void);	///< frees all shadow resources used by this module - used by Options screen.
	virtual void allocateShadows(void); ///< create shadow resources if not already present. Used by Options screen.

  virtual void preloadAssets( TimeOfDay timeOfDay );									///< preload assets

	virtual Drawable *getDrawableList( void ) { return m_drawableList; }
	
	void resetRenderedObjectCount() { m_renderedObjectCount = 0; }
	UnsignedInt getRenderedObjectCount() const { return m_renderedObjectCount; }
	void incrementRenderedObjectCount( Int by = 1 ) { m_renderedObjectCount += by; }
	virtual void notifyTerrainObjectMoved(Object *obj) = 0;
	virtual Bool wouldTerrainNotice(const Object *obj) const { return TRUE; }	///< (G139) FALSE when notifyTerrainObjectMoved would find nothing where it stands; only reads, for the logic's helpers too

	/** 2026-11-23 (Multi-Core 32): xfer's save in three parts for a rewind point, so its drawables can be
		* written in runs side by side: the head (up to the drawables' count, the table of contents made, and every
		* drawable to save with its entry), the drawables from first to last, the tail.  One after the other, the
		* bytes xfer writes.  The game stands still meanwhile. */
	void xferSaveHead( Xfer *xfer, std::vector< Drawable * > &drawables, std::vector< UnsignedShort > &tocIDs );
	void xferSaveDrawables( Xfer *xfer, const std::vector< Drawable * > &drawables, const std::vector< UnsignedShort > &tocIDs,
		Int first, Int last );
	void xferSaveTail( Xfer *xfer );

protected:

	// snapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

	// @todo Should there be a separate GameClient frame counter?
	UnsignedInt m_frame;																				///< Simulation frame number from server
	UnsignedInt m_frameForDraw = 0;																///< see takeFrameForDraw

	Drawable *m_drawableList;																		///< All of the drawables in the world
	/** (G102) The master list again, as an array, so a walk of every drawable can hand ranges of it to the
		* job pool.  The list puts the newest first and the array last, so the list's order is the array's
		* backwards; one that went leaves a NULL, closed at compactDrawableArray, which keeps the order. */
	std::vector<Drawable *> m_drawableArray;
	Int m_drawableArrayHoles = 0;
	UnsignedInt m_drawableArrayTurn = 1;												///< (G266) counts what gives its drawables other places
	/* (G301) Where each of m_drawableArray is, in a row of its own: asked of the drawables once a client's frame (takePlaces), as every
		 walk of what is in view was a wait on memory for each of nine thousand of them, two of those a picture. */
	struct DrawablePlace { Real x, y, z, unused; };
	std::vector<DrawablePlace> m_drawablePlaces;
	UnsignedInt m_drawablePlacesFrame = 0xFFFFFFFFu;
	UnsignedInt m_drawablePlacesTurn = 0;
	Bool takePlaces( void );																		///< FALSE when they are not kept now
	std::vector<UnsignedByte> m_drawableFlags;									///< (G102) per array slot, a pool pass's answer for the list-order pass after it
	std::vector<UnsignedByte> m_lookFlags;											///< (G102) takeLooksForDraw's, apart from the region walks'
	void linkDrawable( Drawable *draw );												///< (G102) prepend to the list, append to the array
	void unlinkDrawable( Drawable *draw );											///< (G102) out of the list, a hole in the array
	void forgetDrawableArray( void );														///< (G102) the list was emptied
public:
	void compactDrawableArray( void );													///< (G102) close the holes; only between ticks, outside any walk
	void takeLooksForDraw( void );															///< (G102) the sync point's walk: every drawable's conditions flushed in list order, then its look taken, on the pool
protected:
//	DrawablePtrHash m_drawableHash;															///< Used for DrawableID lookups
	DrawablePtrVector m_drawableVector;
	std::vector<Drawable*> m_destroyedInTick;										///< destroyed inside a tick: unlinked by linkDrawablesOfTick, deleted by flushDestroyedDrawables
	std::vector<Drawable*> m_madeInTick;												///< made inside a tick: neither in the list nor in the lookup until linkDrawablesOfTick

	DrawableID m_nextDrawableID;																///< For allocating drawable id's
	DrawableID allocDrawableID( void );													///< Returns a new unique drawable id

	enum { MAX_CLIENT_TRANSLATORS = 32 };
	TranslatorID m_translators[ MAX_CLIENT_TRANSLATORS ];				///< translators we have used
	UnsignedInt m_numTranslators;																///< number of translators in m_translators[]
	CommandTranslator *m_commandTranslator;											///< the command translator on the message stream

private:

	UnsignedInt m_renderedObjectCount;													///< Keeps track of the number of rendered objects -- resets each frame.

	//---------------------------------------------------------------------------

	virtual Display *createGameDisplay( void ) = 0;							///< Factory for Display classes. Called during init to instantiate TheDisplay.
	virtual InGameUI *createInGameUI( void ) = 0;								///< Factory for InGameUI classes. Called during init to instantiate TheInGameUI
	virtual GameWindowManager *createWindowManager( void ) = 0; ///< Factory to window manager
	virtual FontLibrary *createFontLibrary( void ) = 0;					///< Factory for font library
	virtual DisplayStringManager *createDisplayStringManager( void ) = 0;  ///< Factory for display strings
	virtual VideoPlayerInterface *createVideoPlayer( void ) = 0;///< Factory for video device
	virtual TerrainVisual *createTerrainVisual( void ) = 0;			///< Factory for TerrainVisual classes. Called during init to instance TheTerrainVisual
	virtual Keyboard *createKeyboard( void ) = 0;								///< factory for the keyboard
	virtual Mouse *createMouse( void ) = 0;											///< factory for the mouse
	virtual SnowManager *createSnowManager(void) = 0;
	virtual void setFrameRate(Real msecsPerFrame) = 0;

	// ----------------------------------------------------------------------------------------------
	struct DrawableTOCEntry
	{
		AsciiString name;
		UnsignedShort id;
	};
	typedef std::list< DrawableTOCEntry > DrawableTOCList;
	typedef DrawableTOCList::iterator DrawableTOCListIterator;
	DrawableTOCList m_drawableTOC;														///< the drawable TOC
	void addTOCEntry( AsciiString name, UnsignedShort id );		///< add a new name/id TOC pair
	DrawableTOCEntry *findTOCEntryByName( AsciiString name );	///< find DrawableTOC by name
	DrawableTOCEntry *findTOCEntryById( UnsignedShort id );		///< find DrawableTOC by id
	void xferDrawableTOC( Xfer *xfer );												///< save/load drawable TOC for current state of map
	
	typedef std::list< Drawable* > TextBearingDrawableList;
	typedef TextBearingDrawableList::iterator TextBearingDrawableListIterator;
	TextBearingDrawableList m_textBearingDrawableList;	///< the drawables that have registered here during drawablepostdraw

	//
	// Where each health bar was drawn this frame.  The bars are a 2D overlay - they are not in the
	// scene the pick ray is cast against - so a click that lands on one hits nothing.  Recording the
	// rectangles as they are drawn costs nothing (they are already computed) and inherits every rule
	// the drawing has: shrouded, hidden and scenery objects never register, so they can never be
	// picked this way.
	//
	struct HealthBarPickEntry
	{
		IRegion2D region;
		DrawableID id;
	};
	typedef std::vector< HealthBarPickEntry > HealthBarPickList;
	typedef HealthBarPickList::iterator HealthBarPickListIterator;
	HealthBarPickList m_healthBarPickList;
};

//Kris: Try not to use this if possible. In every case I found in the code base, the status was always Drawable::SELECTED.
//      There is another iterator already in game that stores JUST selected drawables. Take a look at the efficient 
//      example, InGameUI::getAllSelectedDrawables(). 
#define BEGIN_ITERATE_DRAWABLES_WITH_STATUS(STATUS, DRAW) \
	do \
	{ \
		Drawable* _xq_nextDrawable; \
		for (Drawable* DRAW = TheGameClient->firstDrawable(); DRAW != NULL; DRAW = _xq_nextDrawable ) \
		{ \
			_xq_nextDrawable = DRAW->getNextDrawable(); \
			if (DRAW->getStatusFlags() & (STATUS)) \
			{ 

#define END_ITERATE_DRAWABLES \
			} \
		} \
	} while (0);



// the singleton
///< does the shroud hide this drawable from the local player?
extern Bool GameClient_hiddenByShroud( ObjectShroudStatus status, Bool ownPlacementSilhouette );

/** Mirror Madness mm26 (2026-11-27): the sea that opens is seen out past the map's edge, where it
	* was drawn black.  Past the edge and inside one of these boxes the ground is drawn as the nearest cell
	* inside the edge is (W3DShroud::extendSeaView), and a thing out there is drawn as that cell would show it
	* (GameClient::update) - for the picture only: the logic's own shroud, and with it what anyone can see, target or
	* reveal, is the game's as it was.  Filled from a map's MMScenery.txt (W3DDisplay.cpp), empty on every other map. */
struct MMSeaView
{
	enum { MAX_BOXES = 8 };
	Int count;
	Int generation;										///< changes whenever the boxes do
	Real box[ MAX_BOXES ][ 4 ];				///< x0, y0, x1, y1
	Bool contains( Real x, Real y ) const;
};
extern MMSeaView TheMMSeaView;
extern void MMSeaView_forget( void );		///< a new map: no ship of hers seen out there yet

/** Mirror Madness mm27 (2026-11-28): the black corner of Kwai's Levels 1 and 2
	* raised into a box: what is beneath it stays there and is only not seen.  A polygon
	* area named "MM Off Map Box" (black on the ground as every "MM Off Map" area is,
	* W3DShroud::isOffMapCell) gets a black lid a little above its ground and black walls round it (W3DScene.cpp,
	* MMOffMapBox_Render), and what stands under the lid is not drawn (GameClient::update, the trees' and props' culls,
	* the ghosts in RTS3DScene::Visibility_Check).  "MM Off Map Box 80" stands its lid 80 over the ground; 60 without.
	* For the picture only: the logic's objects, its shroud and everything that reads them are the game's as they were. */
struct MMOffMapBox
{
	enum { MAX_BOXES = 4, MAX_SIDE = 256 };
	struct Box
	{
		Real x0, y0, x1, y1;					///< the ground it stands on, inside the map
		Int nx, ny;										///< its lid's cells each way
		Real stepX, stepY;
		std::vector< Real > lid;			///< (nx+1)*(ny+1) corners of the lid, row by row from (x0, y0)
		std::vector< Real > foot;			///< under each corner: below the lowest ground round it, where a wall starts
		/** mm30 (2026-11-29, for Granger's Level 2, where the dark ends in a straight
			* line close along the supply dock): an area with one slanted edge - not
			* along x or y - is a box cut along it; only its inside is the box. */
		Bool cut;
		Real cutX, cutY, cutC;				///< the inside: cutX * x + cutY * y <= cutC
		std::vector< Real > lidTris;	///< a cut box's lid, cut along the slant: triangles, x y z at each corner
		std::vector< Real > wall;			///< a cut box's walls round it, the slant too: x y foot lid at each point, closed
		Bool inside( Real x, Real y ) const { return !cut || cutX * x + cutY * y <= cutC; }
	};
	Int count;
	Int generation;									///< changes whenever the boxes do
	Box box[ MAX_BOXES ];
	Bool covers( Real x, Real y, Real z ) const;		///< under a box's lid
};
extern MMOffMapBox TheMMOffMapBox;

extern GameClient *TheGameClient;

#endif // _GAME_INTERFACE_H_
