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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: GameWindowGlobal.cpp /////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//                                                                          
//                       Westwood Studios Pacific.                          
//                                                                          
//                       Confidential Information                           
//                Copyright (C) 2001 - All Rights Reserved                  
//                                                                          
//-----------------------------------------------------------------------------
//
// Project:   RTS3
//
// File name: GameWindowGlobal.cpp
//
// Created:   Colin Day, June 2001
//
// Desc:      These are some global functions that every game using this
//						window system must implement for their current technology
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "Common/Language.h"
#include "GameClient/Image.h"
#include "GameClient/Display.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameFont.h"

// DEFINES ////////////////////////////////////////////////////////////////////

// PRIVATE TYPES //////////////////////////////////////////////////////////////

// PRIVATE DATA ///////////////////////////////////////////////////////////////

// PUBLIC DATA ////////////////////////////////////////////////////////////////

// PRIVATE PROTOTYPES /////////////////////////////////////////////////////////

// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
/** 2026-12-03: the shell keeps the shapes it was drawn in on a screen wider (or narrower) than
	* the 4:3 it was authored at - the main menu's panels, buttons, logos and crests (GameWindowManagerScript.cpp,
	* LAYOUT_KEEP_SHAPE) and the ruler frame around the shell's screens (below).  The shell's own picture test,
	* ZH_REPLAY_AUTOTEST "62:2", asks for EA's stretch instead, so the two can be put side by side. */
//-------------------------------------------------------------------------------------------------
Bool ShellKeepsShapes( void )
{
	static Int keeps = -1;
	if( keeps < 0 )
	{
		keeps = 1;
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		for( const char *at = spec; at != NULL && *at; )
		{
			char *end = NULL;
			const unsigned long code = strtoul( at, &end, 10 );
			if( end == at )
				break;
			at = end;
			unsigned long number = 0;
			if( *at == ':' )
			{
				++at;
				number = strtoul( at, &end, 10 );
				if( end == at )
					break;
				at = end;
			}
			if( code == 62 && number == 2 )
				keeps = 0;
			if( *at != ',' )
				break;
			++at;
		}
	}
	return keeps != 0;
}

//-------------------------------------------------------------------------------------------------
/** 2026-12-03: the ruler frame the shell's screens stand in (MainMenuRuler: a band of 20-pixel
	* squares and ruler ticks around a blue frame, painted for 800x600) keeps its squares square on any
	* screen.  Stretched to the whole of a 32:9 screen its upright sides came out two and two-thirds times
	* as wide as its top and bottom; in the skirmish room, whose frame grows with the columns of seats,
	* the squares turned into rectangles from three columns on.  Now it is drawn at the one scale its
	* short side fits, cut down the middle on a grid line, and the gap between the halves is filled with
	* 20-pixel slices of its own middle - a whole square and a whole run of ticks each - so every join
	* falls on a grid line.  Whole squares never fill a window exactly: what is over or short is shared
	* among all of its squares (well under one per cent each on a 16:9, 21:9 or 32:9 screen).  A frame
	* narrower than 4:3 is cut across the middle and filled the same way.  When the game has the frame
	* painted at three times the size (MainMenuRulerHD, ReforgedMenuHD.ini) that is the one drawn, so
	* its lines stay sharp on a big screen.  FALSE for every other image, which is drawn as always. */
//-------------------------------------------------------------------------------------------------
/// the ruler's grid and its runs of ticks: 20 of the 800 x 600 pixels it was painted in, a 40th of
/// its width and a 30th of its height, whatever size the texture it is drawn from
static const Real RULER_SQUARES_ACROSS = 40.0f, RULER_SQUARES_DOWN = 30.0f;
/// its first half, a slice of its middle and its second half, cut down (0) and across (1).  Each part
/// always shows the same piece of the ruler: a display that records its 2D calls to draw them later
/// keeps the part, not its corners, so a part may never be moved to another piece in the same frame.
static Image *theRulerParts[ 2 ][ 3 ] = { { NULL, NULL, NULL }, { NULL, NULL, NULL } };

static const Image *rulerPart( Int which, const Image *ruler, Real from, Real to, Bool across )
{
	Image *&part = theRulerParts[ across ? 1 : 0 ][ which ];
	if( part == NULL )
	{
		part = newInstance( Image );
		part->setName( AsciiString( "MainMenuRulerPart" ) );
	}
	part->setFilename( ruler->getFilename() );
	part->setTextureWidth( ruler->getTextureSize()->x );
	part->setTextureHeight( ruler->getTextureSize()->y );
	part->clearStatus( part->getStatus() );
	part->setStatus( ruler->getStatus() );
	part->setRawTextureData( const_cast< void * >( ruler->getRawTextureData() ) );
	const Region2D *uv = ruler->getUV();
	Region2D partUV = *uv;
	ICoord2D size = *ruler->getImageSize();
	if( across )
	{
		partUV.lo.x = uv->lo.x + from * ( uv->hi.x - uv->lo.x );
		partUV.hi.x = uv->lo.x + to * ( uv->hi.x - uv->lo.x );
		size.x = MAX( 1, REAL_TO_INT_FLOOR( ( to - from ) * ruler->getImageWidth() + 0.5f ) );
	}
	else
	{
		partUV.lo.y = uv->lo.y + from * ( uv->hi.y - uv->lo.y );
		partUV.hi.y = uv->lo.y + to * ( uv->hi.y - uv->lo.y );
		size.y = MAX( 1, REAL_TO_INT_FLOOR( ( to - from ) * ruler->getImageHeight() + 0.5f ) );
	}
	part->setUV( &partUV );
	part->setImageSize( &size );
	return part;
}

static Bool drawRulerKeepingSquares( const Image *image, Int startX, Int startY, Int endX, Int endY, Color color )
{
	static const Image *ruler = NULL, *sharpRuler = NULL;
	static Bool looked = FALSE;
	if( !looked && TheMappedImageCollection != NULL )
	{
		ruler = TheMappedImageCollection->findImageByName( AsciiString( "MainMenuRuler" ) );
		// the same frame painted at four times the size, when the game has it (ReforgedMenuHD.ini)
		sharpRuler = TheMappedImageCollection->findImageByName( AsciiString( "MainMenuRulerHD" ) );
		looked = TRUE;
	}
	if( image == NULL || image != ruler || !ShellKeepsShapes() )
		return FALSE;
	const Image *drawn = sharpRuler != NULL ? sharpRuler : ruler;
	if( BitTest( drawn->getStatus(), IMAGE_STATUS_ROTATED_90_CLOCKWISE ) )
		return FALSE;
	const Int width = endX - startX, height = endY - startY;
	const Int ownWidth = drawn->getImageWidth(), ownHeight = drawn->getImageHeight();
	if( width <= 0 || height <= 0 || ownWidth < 80 || ownHeight < 60 )
		return FALSE;
	const Real shape = (Real)width / (Real)height, ownShape = (Real)ownWidth / (Real)ownHeight;
	if( fabs( shape - ownShape ) <= ownShape * 0.01f )
	{
		TheDisplay->drawImage( drawn, startX, startY, endX, endY, color );		// its own shape
		return TRUE;
	}
	// the long way of the window is the one it is cut and filled along
	const Bool across = shape > ownShape;
	const Real scale = across ? (Real)height / (Real)ownHeight : (Real)width / (Real)ownWidth;
	const Real ownLength = (Real)( across ? ownWidth : ownHeight );
	const Real squares = across ? RULER_SQUARES_ACROSS : RULER_SQUARES_DOWN;
	const Real start = (Real)( across ? startX : startY ), end = (Real)( across ? endX : endY );
	const Real slice = ownLength / squares * scale;
	const Int slices = MAX( 0, REAL_TO_INT_FLOOR( ( ( end - start ) - ownLength * scale ) / slice + 0.5f ) );
	// whole squares never quite fill the window: share what is over or short among every square of
	// it, the ruler's own and the ones put in, rather than among the ones put in alone
	const Real fit = ( end - start ) / ( ownLength * scale + slice * (Real)slices );
	const Real half = 0.5f * ownLength * scale * fit;
	const Real each = slice * fit;
	const Real sliceTo = 0.5f + 1.0f / squares;
	// a piece of the ruler from 'from' to 'to' of its length, put from a to b along the window's length
	#define RULER_PIECE( which, from, to, a, b ) \
		{ \
			const Image *piece = rulerPart( which, drawn, from, to, across ); \
			const Int lo = REAL_TO_INT_FLOOR( (a) + 0.5f ), hi = REAL_TO_INT_FLOOR( (b) + 0.5f ); \
			if( hi > lo ) \
			{ \
				if( across ) \
					TheDisplay->drawImage( piece, lo, startY, hi, endY, color ); \
				else \
					TheDisplay->drawImage( piece, startX, lo, endX, hi, color ); \
			} \
		}
	RULER_PIECE( 0, 0.0f, 0.5f, start, start + half );
	for( Int i = 0; i < slices; i++ )
		RULER_PIECE( 1, 0.5f, sliceTo, start + half + each * (Real)i, start + half + each * (Real)( i + 1 ) );
	RULER_PIECE( 2, 0.5f, 1.0f, end - half, end );
	#undef RULER_PIECE
	return TRUE;
}

///////////////////////////////////////////////////////////////////////////////
// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

// GameWindowManager::winDrawImage ============================================
/** draw image, coord are in screen and should be kepth within 
	* that box specified */
//=============================================================================
void GameWindowManager::winDrawImage( const Image *image, Int startX, Int startY, 
																			Int endX, Int endY, Color color )
{

	if( drawRulerKeepingSquares( image, startX, startY, endX, endY, color ) )
		return;
	TheDisplay->drawImage( image, startX, startY, endX, endY, color );

}  // end WinDrawImage

// GameWindowManager::winFillRect =============================================
/** draw filled rect, coords are absolute screen coords */
//=============================================================================
void GameWindowManager::winFillRect( Color color, Real width, 
																		 Int startX, Int startY, 
																		 Int endX, Int endY )
{

	TheDisplay->drawFillRect( startX, startY, 
														endX - startX, endY - startY, 
														color );

}  // end WinFillRect

// GameWindowManager::winOpenRect =============================================
/** draw rect outline, coords are absolute screen coords */
//=============================================================================
void GameWindowManager::winOpenRect( Color color, Real width, 
																		 Int startX, Int startY, 
																		 Int endX, Int endY )
{

	TheDisplay->drawOpenRect( startX, startY,
														endX - startX, endY - startY,
														width, color );

}  // end WinOpenRect

// GameWindowManager::winDrawLine =============================================
/** draw line, coords are absolute screen coords */
//=============================================================================
void GameWindowManager::winDrawLine( Color color, Real width, 
																		 Int startX, Int startY, 
																		 Int endX, Int endY )
{

	TheDisplay->drawLine( startX, startY, endX, endY, width, color );

}  // end WinDrawLine

// GameWindowManager::winFindImage ============================================
/** Given an image name, return an image loc to that image information.
	* You may reorganize the image loc structure however you like to suit 
	* your individual project */
//=============================================================================
const Image *GameWindowManager::winFindImage( const char *name ) 
{ 

	assert( TheMappedImageCollection );
	if( TheMappedImageCollection )
		return TheMappedImageCollection->findImageByName( AsciiString( name ) );

	return NULL;

}  // end WinFindImage

// GameWindowManager::winMakeColor ============================================
/** Given RGBA, make a color, you can change color representation for your
	* individual project needs */
//=============================================================================
Color GameWindowManager::winMakeColor( UnsignedByte red, 
																			 UnsignedByte green, 
																			 UnsignedByte blue, 
																			 UnsignedByte alpha ) 
{ 

	return GameMakeColor( red, green, blue, alpha );

}  // end WinMakeColor

// GameWindowManager::winFormatText ===========================================
/** draw text to the screen */
//=============================================================================
void GameWindowManager::winFormatText( GameFont *font, UnicodeString text, Color color,
																			 Int x, Int y, Int width, Int height )
{

	/// @todo make all display string rendering go through here!

}  // end WinFormatText

// GameWindowManager::winGetTextSize ==========================================
/** get the extent size of text */
//=============================================================================
void GameWindowManager::winGetTextSize( GameFont *font, UnicodeString text, 
																				Int *width, Int *height, Int maxWidth )
{

	/// @todo make display string size stuff go through here

	if( width )
		*width = 0;

	if( height )
		*height = 0;

}  // end WinGetTextSize

// GameWindowManager::winFontHeight ===========================================
/** Return the font height in pixels */
//=============================================================================
Int GameWindowManager::winFontHeight( GameFont *font )
{
	
	return font->height;

}  // end WinFontHeight

// GameWindowManager::winIsDigit ==============================================
/** You implementation of whether or not character is a digit */
//=============================================================================
Int GameWindowManager::winIsDigit( Int c )
{

	return GameIsDigit( c );

}  // end WinIsDigit

// GameWindowManager::winIsAscii ==============================================
/** You implementation of whether or not character is ascii */
//=============================================================================
Int GameWindowManager::winIsAscii( Int c )
{

	return GameIsAscii( c );

}  // end WinIsDigit

// GameWindowManager::winIsAlNum ==============================================
/** Your implementation of whether or not character is alpha numeric */
//=============================================================================
Int GameWindowManager::winIsAlNum( Int c )
{

	return GameIsAlNum( c );

}  // end WinIsAlNum

// GameWindowManager::winFindFont =============================================
/** Get a font */
//=============================================================================
GameFont *GameWindowManager::winFindFont( AsciiString fontName, 
																					Int pointSize, 
																					Bool bold )
{

	assert( TheFontLibrary );
	if( TheFontLibrary )
		return TheFontLibrary->getFont( fontName, pointSize, bold );

	return NULL;

}  // end WinFindFont

