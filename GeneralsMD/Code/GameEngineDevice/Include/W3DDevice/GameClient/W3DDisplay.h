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

// FILE: W3DDisplay.h /////////////////////////////////////////////////////////
//
// W3D Implementation for the W3D Display which is responsible for creating
// and maintaning the entire visual display
//
// Author: Colin Day, April 2001
//
///////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __W3DDISPLAY_H_
#define __W3DDISPLAY_H_

#include "GameClient/Display.h"
#include "WW3D2/lightenvironment.h"
#include "vector2.h"		// (G21) the round clip's outline
#include "rect.h"

class VideoBuffer;
class W3DDebugDisplay;
class DisplayString;
class W3DAssetManager;
class LightClass;
class Render2DClass;
class RTS3DScene;
class RTS2DScene;
class RTS3DInterfaceScene;
class TextureClass;


//=============================================================================
/** W3D implementation of the game display which is responsible for creating
  * all interaction with the screen and updating the display 
	*/
class W3DDisplay : public Display
{

public:
	W3DDisplay();
	~W3DDisplay();

	virtual void init( void );  ///< initialize or re-initialize the sytsem
 	virtual void reset( void ) ;																///< Reset system

	virtual void setWidth( UnsignedInt width );
	virtual void setHeight( UnsignedInt height );
	virtual Bool setDisplayMode( UnsignedInt xres, UnsignedInt yres, UnsignedInt bitdepth, Bool windowed );
 	virtual void setGamma(Real gamma, Real bright, Real contrast, Bool calibrate);
	virtual void doSmartAssetPurgeAndPreload(const char* usageFileName);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual void dumpAssetUsage(const char* mapname);
#endif

	//---------------------------------------------------------------------------
	// Drawing management
	virtual void setClipRegion( IRegion2D *region );	///< Set clip rectangle for 2D draw operations.
	virtual Bool	isClippingEnabled( void ) 	{ return m_isClippedEnabled; }
	virtual void	enableClipping( Bool onoff )		{ if( isRecording() ) { record( [=]() { enableClipping( onoff ); } ); return; } m_isClippedEnabled = onoff; }
	virtual void setRoundClip( Int x0, Int y0, Int x1, Int y1, Real radius );	///< (G21) see Display.h
	virtual void clearRoundClip( void );

	virtual void draw( void );  ///< redraw the entire display

	/// @todo Replace these light management routines with a LightManager singleton
	virtual void createLightPulse( const Coord3D *pos, const RGBColor *color, Real innerRadius,Real outerRadius, 
																 UnsignedInt increaseFrameTime, UnsignedInt decayFrameTime//, Bool donut = FALSE 
																 );
	virtual void stepDynamicLights( void );
	virtual void setTimeOfDay ( TimeOfDay tod );

	/// draw a line on the display in screen coordinates
	virtual void drawLine( Int startX, Int startY, Int endX, Int endY, 
												 Real lineWidth, UnsignedInt lineColor );

	/// draw a line on the display in screen coordinates
	virtual void drawLine( Int startX, Int startY, Int endX, Int endY, 
												 Real lineWidth, UnsignedInt lineColor1, UnsignedInt lineColor2 );

	/// draw a rect border on the display in pixel coordinates with the specified color
	virtual void drawOpenRect( Int startX, Int startY, Int width, Int height,
														 Real lineWidth, UnsignedInt lineColor );

	/// draw a filled rect on the display in pixel coords with the specified color
	virtual void drawLines( const ScreenLine *lines, Int count );			///< (G416)
	virtual void drawFillRects( const ScreenFill *boxes, Int count );
	virtual void drawFillRect( Int startX, Int startY, Int width, Int height, 
														 UnsignedInt color );
	
	/// Draw a percentage of a rectangle, much like a clock (0 to x%)
	virtual void drawRectClock(Int startX, Int startY, Int width, Int height, Int percent, UnsignedInt color);

	/// Draw's the remaining percentage of a rectangle (x% to 100)
	virtual void drawRemainingRectClock(Int startX, Int startY, Int width, Int height, Int percent, UnsignedInt color);

	/// draw an image fit within the screen coordinates
	virtual void drawImage( const Image *image, Int startX, Int startY, 
													Int endX, Int endY, Color color = 0xFFFFFFFF, DrawImageMode mode=DRAW_IMAGE_ALPHA);

	/// draw a video buffer fit within the screen coordinates
	virtual void drawVideoBuffer( VideoBuffer *buffer, Int startX, Int startY,
													Int endX, Int endY );

	/// (2026-12-04) Frosted Glass: through Direct3D 11's copy of the screen, else a tinted backing
	virtual void drawGlass( const GlassPanel &panel );

	/** Mirror Madness (mm24): while Granger's Olympia goes down, the radar window shows her from a camera
		going once round her.  TRUE when it drew that picture over the given rectangle (the radar window's
		inside); its shape is the camera's. */
	Bool drawOlympiaPip( Int x, Int y, Int width, Int height );

	/// (2026-12-13 MMB) a picture of the Mirror Madness badge (MirrorMadnessBadge.cpp): premultiplied, so
	/// its glow and sparks go over the menu as rendered; opacity 0..1 fades it out
	void drawMirrorMadnessBadge( TextureClass *texture, const RectClass &screen, const RectClass &uv, Real opacity );

	/// gather the 2D calls made until endBatch2D() into as few draw calls as their state allows
	virtual void beginBatch2D( void );
	virtual void endBatch2D( void );
	virtual void flushBatch2D( void );
	virtual void setOverlayDepth( Bool on, Real depth );
	virtual void replayShifted( DrawCalls &calls, Int dx, Int dy, Real scale = 1.0f );
	virtual Bool layAhead( DrawCalls &calls, const std::vector< size_t > &late, Int dx, Int dy, Real scale, Int list = AHEAD_OVER_UNITS );		///< (G377)
	virtual void drawAhead( DrawCalls &calls, Int list = AHEAD_OVER_UNITS );
	virtual void joinAhead( void );

	virtual VideoBuffer*	createVideoBuffer( void ) ;							///< Create a video buffer that can be used for this display

	virtual void takeScreenShot(void);						//save screenshot to file
	virtual void toggleMovieCapture(void);			//enable AVI or frame capture mode.
	virtual const WideChar *getRendererName(void) const;

	virtual void toggleLetterBox(void);	///<enabled letter-boxed display
	virtual void enableLetterBox(Bool enable);	///<forces letter-boxed display on/off

	virtual Bool isLetterBoxFading(void);	///<returns true while letterbox fades in/out
	virtual Bool isLetterBoxed(void);

	virtual void clearShroud();
	virtual void setShroudLevel(Int x, Int y, CellShroudStatus setting);
	virtual void setBorderShroudLevel(UnsignedByte level);	///<color that will appear in unused border terrain.
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual void dumpModelAssets(const char *path);	///< dump all used models/textures to a file.
#endif
	virtual void preloadModelAssets( AsciiString model );			///< preload model asset
	virtual void preloadTextureAssets( AsciiString texture );	///< preload texture asset
	virtual void preloadImageTexture( AsciiString texture );

	/// @todo Need a scene abstraction
	static RTS3DScene *m_3DScene;							///< our 3d scene representation
	static RTS2DScene *m_2DScene;							///< our 2d scene representation
	static RTS3DInterfaceScene *m_3DInterfaceScene;	///< our 3d interface scene that draws last (for 3d mouse cursor, etc)
	static W3DAssetManager *m_assetManager;		///< W3D asset manager

	void drawFPSStats( void );								///< draw the fps on the screen
	virtual Real getAverageFPS( void );								///< return the average FPS.
	virtual Int getLastFrameDrawCalls( void );				///< returns the number of draw calls issued in the previous frame

protected:

	void initAssets( void );									///< init assets for WW3D
	void init3DScene( void );									///< init 3D scene for WW3D
	void init2DScene( void );									///< init 2D scene for WW3D
	void gatherDebugStats( void );						///< compute debug stats
	void drawDebugStats( void );							///< display debug stats
	void drawCurrentDebugDisplay( void );			///< draws current debug display
	void calculateTerrainLOD(void);						///< Calculate terrain LOD.
	void renderLetterBox(UnsignedInt time);							///< draw letter box border
	void updateAverageFPS(void);	///< figure out the average fps over the last 30 frames.

	Byte m_initialized;												///< TRUE when system is initialized
	LightClass *m_myLight[LightEnvironmentClass::MAX_LIGHTS];										///< light hack for now
	Render2DClass *m_2DRender;								///< interface for common 2D functions

	//
	// The 2D batch (see beginBatch2D).  m_2DRender is the one renderer every 2D call goes through,
	// so a batch is nothing more than not drawing it until something needs it drawn: the state the
	// waiting geometry was set up for is kept here and the next call either matches it and adds to
	// it, or draws it first.
	//
	void shiftReplay( Int dx, Int dy, Real scale );		///< what replayShifted sets up for its list
	struct AheadLate			///< (G377) a call that waits for its place: the parts drawn before it, and the depth that stood set when its turn came
	{
		size_t call;
		Int part;
		Bool depthOn;
		Real depth;
	};
	struct AheadList			///< (G414) its parts, and what they were laid by with
	{
		std::vector< AheadLate > late;
		Int from;
		Int to;
		ICoord2D shift;
		Real scale;
	};
	AheadList m_aheadLists[ AHEAD_LISTS ];
	UnsignedInt m_aheadJoin = 0;							///< (G416) the third hand's task
	void waitForAheadJoin( void );
	Bool m_batch2D;														///< between beginBatch2D() and endBatch2D()
	Bool m_batch2DOpen;												///< m_2DRender holds geometry nobody has drawn yet
	Bool m_batch2DKeepOpen;										///< that geometry's state is one another call can share
	const Image *m_batch2DImage;							///< the image it is drawn with, NULL for the untextured calls

	Bool setup2D( const Image *image, Bool batchable );	///< set the renderer up, unless what is waiting can take this call
	void finish2D( void );										///< draw what was added, unless a batch may still add to it
	void flush2D( void );											///< draw whatever is waiting, now

	IRegion2D m_clipRegion;									///< the clipping region for images
	Bool m_isClippedEnabled;	///<used by 2D drawing operations to define clip re
	/// (2026-12-11 G21) setRoundClip's box, its outline as a convex polygon (clockwise on the screen), each corner's
	/// arc in ROUND_CLIP_ARC segments
	enum { ROUND_CLIP_ARC = 8, ROUND_CLIP_POINTS = 4 * ( ROUND_CLIP_ARC + 1 ) };
	Bool m_roundClipOn;
	Int m_roundClipCount;
	Vector2 m_roundClip[ ROUND_CLIP_POINTS ];
	Vector2 m_roundClipSide[ ROUND_CLIP_POINTS ];		///< (G255) each side of it, turned so that what is inside measures above zero
	Bool m_roundClipSkip[ ROUND_CLIP_POINTS ];			///< a side of no length
	/// the renderer's own Add_Tri, Add_Quad and Add_Rect, cut to the round box while it is on
	void addTri2D( const Vector2 &v0, const Vector2 &v1, const Vector2 &v2, const Vector2 &uv0, const Vector2 &uv1,
								 const Vector2 &uv2, unsigned long color );
	void addQuad2D( const RectClass &screen, const RectClass &uv, unsigned long color );
	void addRect2D( const RectClass &screen, float borderWidth, unsigned long borderColor, unsigned long fillColor );
	Real m_averageFPS;		///<average fps over the last 30 frames.
#if defined(_DEBUG) || defined(_INTERNAL)
	Int64 m_timerAtCumuFPSStart;
#endif

	enum
	{
		FPS,							///< debug display frames per second
		Frame,						///< debug display current frame
		Polygons,					///< debug display polygons
		Vertices,					///< debug display vertices
		VideoRam,					///< debug display for video ram used
		DebugInfo,				///< miscellaneous debug info string
		KEY_MOUSE_STATES, ///< keyboard modifier and mouse button states.
		MousePosition,    ///< debug display mouse position
		Particles,        ///< debug display particles
		Objects,          ///< debug display total number of objects
		NetIncoming,			///< debug display network incoming stats
		NetOutgoing,			///< debug display network outgoing stats
		NetStats,					///< debug display network performance stats.
		NetFPSAverages,		///< debug display all players' average fps.
		SelectedInfo,			///< debug display for the selected object in the UI
		TerrainStats,			///< debug display for the terrain renderer

		DisplayStringCount
	};

	DisplayString *m_displayStrings[DisplayStringCount];
	DisplayString *m_benchmarkDisplayString;

	W3DDebugDisplay *m_nativeDebugDisplay;		///< W3D specific debug display interface

};  // end W3DDisplay

#endif  // end __W3DDISPLAY_H_
