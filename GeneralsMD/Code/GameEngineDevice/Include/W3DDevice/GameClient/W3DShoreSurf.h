// Waves on the beaches, drawn on Direct3D 11.
// (surf) Claude, 2026-12-23: subtle waves that come up over the land, as
// on the shore of the original game's menu map: here a small stretch of an
// island's beach, there a third of it, never all at quite the same moment.
// Distributed under the repository's GPL-3.0 terms; see LICENSE.md.
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)
#pragma once

#ifndef __W3DSHORESURF_H__
#define __W3DSHORESURF_H__

#include "Lib/BaseType.h"

class RenderInfoClass;

/** Only a map that asks for them has them: "surf <water area> <picture>" in its MMScenery.txt, for example
	* "surf Ocean SERENESURF.TGA".  Numbers may follow, 0 for the usual: seconds between two waves (8), how far a big one runs up
	* the sand in world units (14), how strong all of it is, 0 to 1 (1).  FALSE: the line does not read. */
Bool W3DShoreSurf_SceneryLine( const char *line );

/// the map's scenery goes away (mmSceneryRelease)
void W3DShoreSurf_Forget( void );

/** At the read point, with the logic standing still: how high the sea stands.  classicSea: EA's water is drawn; the Modern
	* water has its own foam on the shore. */
void W3DShoreSurf_TakeReads( Bool classicSea );

/** The ground was lowered at this sample of the map's heights (its border counted), as under a building: called where the drawn map
	* gets it (W3DTerrainVisual::setRawMapHeight, after the tick).  The next pictures send those spots to the card, one a picture. */
void W3DShoreSurf_GroundChanged( Int x, Int y );

/// right after EA's wave tracks and the Olympia's wake
void W3DShoreSurf_Render( RenderInfoClass &rinfo );

/// lets go of everything on the card (a device that goes away, the water's object going)
void W3DShoreSurf_Release( void );

#endif // __W3DSHORESURF_H__
