// (2026-12-04) Frosted Glass (GameClient/GlassPanel.h) drawn on Direct3D 11.
// Distributed under the repository's GPL-3.0 terms; see LICENSE.md.
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)
#pragma once

#ifndef __W3DGLASS_H__
#define __W3DGLASS_H__

#include "Lib/BaseType.h"

struct GlassPanel;
struct IRegion2D;

/** One panel of glass over what the render target holds now, in the display's pixels (displayWidth by
	* displayHeight, laid over the render target's viewport).  The first panel of a frame copies the
	* target and blurs the copy once; every panel of that frame reads the copy, so glass never shows the
	* glass drawn before it.  Clip, when given, is the display's clip rectangle.  FALSE when Direct3D 11
	* is not drawing or refused the program: the caller draws its plain backing instead. */
Bool W3DGlass_Draw( const GlassPanel &panel, const IRegion2D *clip, Int displayWidth, Int displayHeight );

/* (G269) The panels among what is kept of the interface's picture (Render2DKeptClass): each drawn anew, over what lies under it now, where
	 its number stands in the row. */
void W3DGlass_BeginKeeping( void );
Int W3DGlass_Keep( const GlassPanel &panel, const IRegion2D *clip );			///< its number
Bool W3DGlass_DrawKept( Int number, Int displayWidth, Int displayHeight );
/// (G435) Many of them, one after the other, none of them over what another of them has to show: what they need is set once, and what lies
/// under them is copied in one go.  more: the next that is drawn is a panel as well.
Bool W3DGlass_DrawKeptRow( const int *numbers, int count, Bool more, Int displayWidth, Int displayHeight );
/// ...and where such a panel draws, and where what lies under it has to be there first (the display's pixels: left, top, right, bottom);
/// its kind is one of Render2DClass::OwnKind
Int W3DGlass_KeptKind( const GlassPanel &panel, const IRegion2D *clip, Int displayWidth, Int displayHeight, Real draws[ 4 ], Real reads[ 4 ] );
Bool W3DGlass_CanDraw( void );			///< Direct3D 11 draws and has not refused the program
Bool W3DGlass_KeptMoved( void );			///< one stands elsewhere than in the row kept before, by more than what ticks along by itself
void W3DGlass_ForgetKept( void );

/// lets go of the copies, the program and the states (a device that goes away, the display shutting down)
void W3DGlass_Release( void );

#endif // __W3DGLASS_H__
