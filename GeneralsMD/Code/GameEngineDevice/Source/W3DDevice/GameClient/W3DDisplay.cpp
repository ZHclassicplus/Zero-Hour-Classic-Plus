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

// FILE: W3DDisplay.cpp ///////////////////////////////////////////////////////
//
// W3D Implementation for the Game Display which is responsible for creating
// and maintaning the entire visual display
//
// Author: Colin Day, April 2001
//
///////////////////////////////////////////////////////////////////////////////

static void drawFramerateBar(void);

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include <atomic>
#include <stdlib.h>
#include <algorithm>
#include "Lib/Clock.h"
#if defined(_WIN32)
#include <windows.h>
#include <condition_variable>
#include <mutex>
#endif
#if defined(_WIN32)
#include <io.h>
#endif
#include <time.h>
#include "stringex.h"

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "Common/SideJobs.h"		// (G280)
#include "Common/ThingFactory.h"
#include "Common/LogicThread.h"
#include "Common/GameEngine.h"
#include "GameClient/LookAtXlat.h"
#include "Common/GlobalData.h"
#include "Common/Monitors.h"
#include "Common/OptionsCatalog.h"
#include "dx8wrapper.h"
#include "ffprobe.h"
#include "ffshadercache.h"
#include "dx11runtime.h"
#include "Common/MessageBoxFlags.h"
#include "Common/PerfTimer.h"
#include "Common/JobSystem.h"
#include "Common/FileSystem.h"
#include "Common/LocalFileSystem.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/NameKeyGenerator.h"		// G41: the ghosts' owners
#include "Common/ThingTemplate.h"
#include "Common/GameLOD.h"
#include "Common/DrawModule.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/Module/PhysicsUpdate.h"

#include "GameClient/Drawable.h"
#include "GameClient/PictureClock.h"
#include "W3DDevice/GameClient/W3DSmoothMotion.h"
#include "W3DDevice/GameClient/Module/W3DModelDraw.h"
#include "GameLogic/Object.h"
#include "GameClient/Keyboard.h"		// TheKeyboard; on Windows WinMain.h brought it too
#include "Platform/SleepMilliseconds.h"
#if !defined(_WIN32)
#include "Platform/RendererName.h"
#endif
#include "GameClient/GameText.h"
#include "GameClient/GameConsole.h"
#include "GameClient/GraphDraw.h"
#include "GameClient/Line2D.h"
#include "GameClient/Mouse.h"
#include "GameClient/ObserverCamera.h"
#include "GameClient/CinemaDirector.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/Water.h"

#include "GameNetwork/NetworkInterface.h"
#include "Common/ModelState.h"
#include "Lib/BaseType.h"
#include "W3DDevice/Common/W3DConvert.h"
#include "W3DDevice/GameClient/W3DAssetManager.h"
#include "W3DDevice/GameClient/W3DGameClient.h"
#include "W3DDevice/GameClient/W3DFileSystem.h"
#include "W3DDevice/GameClient/W3DDynamicLight.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "W3DDevice/GameClient/W3DShoreSurf.h"		// (surf)
#include "W3DDevice/GameClient/W3DParticleSys.h"
#include "W3DDevice/GameClient/W3DView.h"
#include "W3DDevice/GameClient/W3DGlass.h"
#include "GameClient/GlassPanel.h"
#include "W3DDevice/GameClient/W3DTerrainTracks.h"
#include "W3DDevice/GameClient/W3DWater.h"
#include "W3DDevice/GameClient/W3DVideobuffer.h"
#include "W3DDevice/GameClient/W3DShaderManager.h"
#include "W3DDevice/GameClient/W3DDebugDisplay.h"
#include "W3DDevice/GameClient/W3DDisplayString.h"
#include "W3DDevice/GameClient/W3DProjectedShadow.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "WWMath/wwmath.h"
#if defined(_WIN32)
#include "WWLib/registry.h"
#endif
#include "WW3D2/ww3d.h"
#include "WW3D2/predlod.h"
#include "WW3D2/part_emt.h"
#include "WW3D2/part_ldr.h"
#include "WW3D2/dx8caps.h"
#include "WW3D2/ww3dformat.h"
#include "WW3D2/agg_def.h"
#include "WW3D2/render2dsentence.h"
#include "WW3D2/sortingrenderer.h"
#include "WW3D2/textureloader.h"
#if defined(_WIN32)
#include "WW3D2/dx8webbrowser.h"
#endif
#include "WW3D2/mesh.h"
#include "WW3D2/hlod.h"
#include "WW3D2/meshmatdesc.h"
#include "WW3D2/meshmdl.h"
#include "WW3D2/rddesc.h"
#include "WW3D2/menucurves.h"		// (G394)
#include "TARGA.H"
#include "Lib/BaseType.h"

#include "GameLogic/ScriptEngine.h"		// For TheScriptEngine - jkmcd
#include "GameLogic/GameLogic.h"
#include "GameLogic/TerrainLogic.h"		// mm26: the Olympia window's border test
#include "Common/AudioAffect.h"				// mm26: the Olympia window's sound
#include "Common/AudioEventInfo.h"
#include "Common/AudioEventRTS.h"
#include "Common/AudioHandleSpecialValues.h"
#include "Common/GameAudio.h"
#include "Common/GameState.h"						// mm26: the scenery file beside a saved game's map
#include "GameClient/GameClient.h"				// mm26: the sea seen past the map's edge
#include <string>
#ifdef DUMP_PERF_STATS
#include "GameLogic/PartitionManager.h"
#endif

#if defined(_WIN32)
#include "WinMain.h"
#else
// The window the device draws into: C2's, and null under -headless.  On Windows, WinMain's HWND, which
// RenderWindow is there.
extern RenderWindow ApplicationHWnd;
// What applyWindowFrame and sizeWindowToClient do to the window on Windows, the window's owner does here.
#include "W3DDevice/GameClient/W3DWindowHooks.h"
W3DWindowFrameHook TheW3DWindowFrameHook = NULL;
W3DWindowSizeHook TheW3DWindowSizeHook = NULL;
#endif
#include "zhio.h"		// zh_fopen, zh_remove, zh_mkdir: the engine's Windows-spelled paths (C1)

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

// DEFINE AND ENUMS ///////////////////////////////////////////////////////////
#define W3D_DISPLAY_DEFAULT_BIT_DEPTH 32

#define no_SAMPLE_DYNAMIC_LIGHT	1
#ifdef SAMPLE_DYNAMIC_LIGHT
static W3DDynamicLight * theDynamicLight = NULL;
static Real theLightXOffset = 0.1f;
static Real theLightYOffset = 0.07f;
static Int theFlashCount = 0;
#endif

//*****************************************************************************************
//*****************************************************************************************
//**** Start Statistical Dump *************************************************************
//*****************************************************************************************

#ifdef DUMP_PERF_STATS

#include <cstdarg>

class StatDumpClass
{
public:
	StatDumpClass( const char *fname );
	~StatDumpClass();
	void dumpStats( Bool brief = FALSE, Bool flagSpikes = FALSE );

protected:
	FILE *m_fp;
};

//=============================================================================
//Open the file once at the beginning of the game -- everything appends to it.
//=============================================================================
StatDumpClass::StatDumpClass( const char *fname )
{
	char buffer[ _MAX_PATH ];
	GetModuleFileName( NULL, buffer, sizeof( buffer ) );
	char *pEnd = buffer + strlen( buffer );
	while( pEnd != buffer )
	{
		if( *pEnd == '\\' )
		{
			*pEnd = 0;
			break;
		}
		pEnd--;
	}
	AsciiString fullPath;
	fullPath.format( "%s\\%s", buffer, fname );
	m_fp = fopen( fullPath.str(), "wt" );
}

//=============================================================================
//Close the file at the end of the application 
//=============================================================================
StatDumpClass::~StatDumpClass()
{
	if( m_fp )
	{
		fclose( m_fp );
	}
}

static const char *getCurrentTimeString(void)
{
	time_t aclock;
	time(&aclock);
	struct tm *newtime = localtime(&aclock);
	return asctime(newtime);
}

//=============================================================================
//Dump the stats
//=============================================================================


static Bool s_notFirstDump = FALSE;

void StatDumpClass::dumpStats( Bool brief, Bool flagSpikes )
{
	if( !m_fp )
	{
		return;
	}

  
  Bool beBrief = brief & s_notFirstDump;
  s_notFirstDump = TRUE;

	fprintf( m_fp, "----------------------------------------------------------------\n" );
	fprintf( m_fp, "Performance Statistical Dump -- Frame %d\n", TheGameLogic->getFrame() );
  if ( ! beBrief )
  {
	  //static char buf[1024];
	  fprintf( m_fp, "Time:\t%s", getCurrentTimeString() );
	  fprintf( m_fp, "Map:\t%s\n", TheGlobalData->m_mapName.str());
	  fprintf( m_fp, "Side:\t%s\n", ThePlayerList->getLocalPlayer()->getSide().str());
	  fprintf( m_fp, "----------------------------------------------------------------\n" );
  }

	//FPS
	Real fps = TheDisplay->getAverageFPS();
	fprintf( m_fp, "Average FPS: %.1f (%.5f msec)\n", fps, 1000.0f / fps );
  if ( flagSpikes && fps<20.0f )
  	fprintf( m_fp, "                                                                      FPS OUT OF TOLERANCE\n" );


	//Rendering stats
	fprintf( m_fp, "Draws: %d \nSkins: %d \nSortedPolys: %d \nSkinPolys: %d\n",(Int)Debug_Statistics::Get_Draw_Calls(),
		(Int)Debug_Statistics::Get_DX8_Skin_Renders(),
		(Int)Debug_Statistics::Get_Sorting_Polygons(), (Int)Debug_Statistics::Get_DX8_Skin_Polygons());

	Int onScreenParticleCount = TheParticleSystemManager->getOnScreenParticleCount();

  if ( flagSpikes )
  {
    if ( Debug_Statistics::Get_Draw_Calls()>2000 )
  	  fprintf( m_fp, "                                                                      DRAWS OUT OF TOLERANCE(2000)\n" );
    if ( Debug_Statistics::Get_Sorting_Polygons() > (onScreenParticleCount*2) + 300 )
  	  fprintf( m_fp, "                                                                      NON-PARTICLE-SORTS OUT OF TOLERANCE(300)\n" );
    if ( Debug_Statistics::Get_DX8_Skin_Renders()>100 )
  	  fprintf( m_fp, "                                                                      SKINS OUT OF TOLERANCE(100)\n" );
  }


	//Object stats
	UnsignedInt objCount = TheGameLogic->getObjectCount();
	UnsignedInt objScreenCount = TheGameClient->getRenderedObjectCount();
	fprintf( m_fp, "Objects: %d in world (%d onscreen)\n", objCount, objScreenCount );
  if ( flagSpikes && objCount > 800 )
  	fprintf( m_fp, "                                                                      OBJS OUT OF TOLERANCE(800)\n" );

	//AI stats
	UnsignedInt numAI, numMoving, numAttacking, numWaitingForPath, overallFailedPathfinds;
	TheGameLogic->getAIMetricsStatistics( &numAI, &numMoving, &numAttacking, &numWaitingForPath, &overallFailedPathfinds );
	fprintf( m_fp, "\n" );
	fprintf( m_fp, "AI Statistics:\n" );
	fprintf( m_fp, "  Total AI Objects: %d\n", numAI );
	fprintf( m_fp, "    -moving: %d\n", numMoving );
	fprintf( m_fp, "    -attacking: %d\n", numAttacking );
	fprintf( m_fp, "    -waiting for path: %d\n", numWaitingForPath );
	fprintf( m_fp, "  Total failed pathfinds: %d\n", overallFailedPathfinds );
  if ( flagSpikes && overallFailedPathfinds > 0 )
  	fprintf( m_fp, "                                                                      FAILEDPATHFINDS OUT OF TOLERANCE(0)\n" );
	fprintf( m_fp, "\n" );

	// Script stats
	Real timeLastFrame, slowScript1, slowScript2;
	AsciiString slowScripts = TheScriptEngine->getStats(&timeLastFrame, &slowScript1, &slowScript2);
	fprintf( m_fp, "\n" );
	fprintf( m_fp, "Script Engine Statistics:\n" );
	fprintf( m_fp, "  Total time last frame: %.5f msec\n", timeLastFrame*1000 );
	fprintf( m_fp, "    -Slowest 2 scripts      %s\n", slowScripts.str() );
	fprintf( m_fp, "    -Slowest 2 script times %.5f msec, %.5f msec \n", slowScript1*1000, slowScript2*1000 );
  if ( flagSpikes && slowScript1*1000 > 0.2f || slowScript2*1000 > 0.2f )
  	fprintf( m_fp, "                                                                      SLOW SCRIPT OUT OF TOLERANCE(0.2)\n" );
	fprintf( m_fp, "\n" );



	//PartitionMgr stats
	double gcoTimeThisFrameTotal, gcoTimeThisFrameAvg;
	ThePartitionManager->getPMStats(gcoTimeThisFrameTotal, gcoTimeThisFrameAvg);
	fprintf(m_fp, "Partition Manager Statistics:\n");
	fprintf(m_fp, "  Total time for object scans this frame is %.5f msec\n", gcoTimeThisFrameTotal);
	fprintf(m_fp, "  Avg time per object scan this frame is %.5f msec\n", gcoTimeThisFrameAvg);
	fprintf( m_fp, "\n" );

	// setup texture stats
	Debug_Statistics::Record_Texture_Mode(Debug_Statistics::RECORD_TEXTURE_SIMPLE/*RECORD_TEXTURE_NONE*/);

	fprintf( m_fp, "Video Statistics:\n" );
	//Particle system stats
	fprintf( m_fp, "  Particle Systems: %d\n", TheParticleSystemManager->getParticleSystemCount() );
	Int totalParticles = TheParticleSystemManager->getParticleCount();
	fprintf( m_fp, "  Particles: %d in world (%d onscreen)\n", totalParticles, onScreenParticleCount );

  if ( flagSpikes && totalParticles > TheGlobalData->m_maxParticleCount - 10 )
  	fprintf( m_fp, "                                                                      PARTICLES OUT OF TOLERANCE(CAP-10)\n" );
  if ( flagSpikes && onScreenParticleCount > TheGlobalData->m_maxParticleCount - 10 )
  	fprintf( m_fp, "                                                                      ON_SCREEN_PARTICLES OUT OF TOLERANCE(CAP-10)\n" );


	// polygons this frame	
	Int polyPerFrame = Debug_Statistics::Get_DX8_Polygons();
	Int polyPerSecond = (Int)(polyPerFrame * fps);
	fprintf( m_fp, "  Polygons: %d per frame (%d per second)\n", polyPerFrame, polyPerSecond );

	// vertices this frame
	fprintf( m_fp, "  Vertices: %d\n", Debug_Statistics::Get_DX8_Vertices() );

	//
	// I'm adjusting the texture memory usage counter by subtracting 
	// out the terrain alpha texture (since it's really == terrain texture).
	//
	fprintf( m_fp, "  Video RAM: %d\n", Debug_Statistics::Get_Record_Texture_Size() - 1376256 );

	// terrain stats
	fprintf( m_fp, "  3-Way Blends: %d/%d, \n Shoreline Blends: %d/%d\n", TheTerrainRenderObject->getNumExtraBlendTiles(TRUE),TheTerrainRenderObject->getNumExtraBlendTiles(FALSE), TheTerrainRenderObject->getNumShoreLineTiles(TRUE),TheTerrainRenderObject->getNumShoreLineTiles(FALSE));
  if ( flagSpikes && TheTerrainRenderObject->getNumExtraBlendTiles(TRUE) > 2000 )
  	fprintf( m_fp, "                                                                      3-WAYS OUT OF TOLERANCE(2000)\n" );
  if ( flagSpikes && TheTerrainRenderObject->getNumShoreLineTiles(TRUE) > 2000 )
  	fprintf( m_fp, "                                                                      SHORELINES OUT OF TOLERANCE(2000)\n" );

	fprintf( m_fp, "\n" );

#if defined(_DEBUG) || defined(_INTERNAL)
  if ( ! beBrief )
  {
    TheAudio->audioDebugDisplay( NULL, NULL, m_fp );
	  fprintf( m_fp, "\n" );
  }
#endif
	
#ifdef MEMORYPOOL_DEBUG
	//Report memory usage.
	TheMemoryPoolFactory->debugMemoryReport( REPORT_FACTORYINFO | REPORT_POOLINFO, 0, 0, m_fp );
#else
	fprintf( m_fp, "Memory Report -- unavailable \n(build doesn't have MEMORYPOOL_DEBUG defined)\n" );
#endif
	fprintf( m_fp, "\n" );

	fprintf( m_fp, "%s", TheSubsystemList->dumpTimesForAll().str());

  if ( ! beBrief )
  {
	  fprintf( m_fp, "----------------------------------------------------------------\n" );
	  fprintf( m_fp, "END -- Frame %d\n", TheGameLogic->getFrame() );
	  fprintf( m_fp, "----------------------------------------------------------------\n" );
  }
	fprintf( m_fp, "\n\n" );
	fflush(m_fp);
}

StatDumpClass TheStatDump("StatisticsDump.txt");

#endif //DUMP_PERF_STATS

//*****************************************************************************************
//**** End Statistical Dump ***************************************************************
//*****************************************************************************************
//*****************************************************************************************



///////////////////////////////////////////////////////////////////////////////
// DEFINITIONS ////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

//=============================================================================
RTS3DScene *W3DDisplay::m_3DScene = NULL;
RTS2DScene *W3DDisplay::m_2DScene = NULL;
RTS3DInterfaceScene *W3DDisplay::m_3DInterfaceScene = NULL;
W3DAssetManager *W3DDisplay::m_assetManager = NULL;

//=============================================================================
	// note, can't use the ones from PerfTimer.h 'cuz they are currently
	// only valid when "-vtune" is used... (srj)
inline Int64 getPerformanceCounter()
{
	Int64 tmp;
	tmp = Clock_Ticks();
	return tmp;
}

inline Int64 getPerformanceCounterFrequency()
{
	Int64 tmp;
	tmp = Clock_Ticks_Per_Second();
	return tmp;
}

// W3DDisplay::W3DDisplay =====================================================
/** */
//=============================================================================
W3DDisplay::W3DDisplay()
{
	Int i;

	m_initialized = false;
	m_assetManager = NULL;
	m_3DScene = NULL;
	m_2DScene = NULL;
	m_3DInterfaceScene = NULL;
	m_averageFPS = TheGlobalData->m_framesPerSecondLimit;
#if defined(_DEBUG) || defined(_INTERNAL)
	m_timerAtCumuFPSStart = 0;
#endif
	for (i=0; i<LightEnvironmentClass::MAX_LIGHTS; i++)
		m_myLight[i] = NULL;
	m_2DRender = NULL;
	m_batch2D = FALSE;
	m_batch2DOpen = FALSE;
	m_batch2DKeepOpen = FALSE;
	m_batch2DImage = NULL;
	m_isClippedEnabled = FALSE;
	m_roundClipOn = FALSE;		// (G21)
	m_roundClipCount = 0;
	m_clipRegion.lo.x = 0;
	m_clipRegion.lo.y = 0;
	m_clipRegion.hi.x = 0;
	m_clipRegion.hi.y = 0;

	for (i = 0; i < DisplayStringCount; i++)
		m_displayStrings[i] = NULL;

}  // end W3DDisplay

static void finishVideo(void);

// W3DDisplay::~W3DDisplay ====================================================
/** */
//=============================================================================
// R1's aircraft-lead measurement (smoothMotionApply, below), reported by the destructor.
static double s_aircraftLeadSum = 0.0;
static unsigned long long s_aircraftLeadCount = 0;
static Real s_aircraftLeadMax = 0.0f;
static Real s_aircraftRadiusMax = 0.0f;
static Int64 s_smoothPassTicks = 0;			// R1's captures, blend and restore, together, over the run
static unsigned long long s_smoothPasses = 0;
// R1's pacing (notePacing, below): the spread of the picture's game time about the wall clock, [0] a
// tick's state held until the next, [1] blended
static double s_pacingSpread[2] = { 0.0, 0.0 };
static unsigned long long s_pacingPictures = 0;

W3DDisplay::~W3DDisplay()
{
	W3DGlass_Release();		// (2026-12-04) Frosted Glass's copies and program
	W3DParticleSystemManager::releaseCloudResources();
	W3DParticleSystemManager::releaseGpuResources();
	// R1: how each captured model was treated per tick, for the snap rules' tuning.
	{
		const unsigned long long *counts = SmoothMotion_Counts();
		unsigned long long total = 0;
		for (Int i = 0; i < SMOOTH_SNAP_COUNT; ++i)
			total += counts[i];
		if (total > 0 && getenv("ZH_SMOOTH_MOTION_STATS") != NULL)
		{
			fprintf(stderr, "smooth motion: %llu model ticks:", total);
			for (Int i = 0; i < SMOOTH_SNAP_COUNT; ++i)
				fprintf(stderr, " %s %llu;", SmoothMotion_SnapName((SmoothMotionSnap)i), counts[i]);
			fprintf(stderr, "\n");
		}
		if (s_smoothPasses > 0 && getenv("ZH_SMOOTH_MOTION_STATS") != NULL)
			fprintf(stderr, "smooth motion: capture, blend and restore cost %.1f us a render frame over %llu frames\n",
				(double)s_smoothPassTicks * 1.0e6 / (double)Clock_Ticks_Per_Second() / (double)s_smoothPasses, s_smoothPasses);
		if (s_pacingPictures > 0 && getenv("ZH_SMOOTH_MOTION_STATS") != NULL)
			fprintf(stderr, "smooth motion: pacing over %llu pictures, shown game time about the wall clock spreads %.2f ms stepped, %.2f ms blended\n",
				s_pacingPictures, sqrt(s_pacingSpread[0] / (double)s_pacingPictures), sqrt(s_pacingSpread[1] / (double)s_pacingPictures));
		if (s_aircraftLeadCount > 0 && getenv("ZH_SMOOTH_MOTION_STATS") != NULL)
			fprintf(stderr, "smooth motion: aircraft lead (logic position ahead of the drawn one): %llu samples, mean %.2f, max %.2f world units; the largest aircraft's bounding radius %.2f\n",
				s_aircraftLeadCount, s_aircraftLeadSum / (double)s_aircraftLeadCount, s_aircraftLeadMax, s_aircraftRadiusMax);
	}

	// a -video run that ended before its range did, on -maxframes or a decided match, still gets its movie
	finishVideo();

	// What -ffshader did, written from here because WW3D2 is built without RELEASE_DEBUG_LOGGING
	// and its own WWDEBUG_SAY does not exist in a shipping build.  Before W3D shuts down, which is
	// where the cache is released.
	if( CombinerShaders_Are_Enabled() )
	{
		unsigned compiled = 0;
		unsigned refusedDescriptions = 0;
		unsigned long long shadedDraws = 0;
		unsigned long long refusedDraws = 0;
		CombinerShaderCache_Statistics( compiled, refusedDescriptions, shadedDraws, refusedDraws );
		DEBUG_LOG(("-ffshader: %u programs compiled, %u descriptions refused; %I64u draws shaded, "
			"%I64u left on the fixed-function path\n",
			compiled, refusedDescriptions, shadedDraws, refusedDraws));
	}

	// Same reason as above: WW3D2 has no logging in a shipping build, and a -dx11 run that made no
	// device at all would otherwise look exactly like one that made a device nothing drew through.
	if( Direct3D11_Is_Enabled() )
	{
		unsigned pipelines = 0;
		unsigned long long drawsMade = 0;
		unsigned long long drawsRefused = 0;
		unsigned twinBuffers = 0;
		unsigned long long twinBytes = 0;
		unsigned texturesMirrored = 0;
		unsigned texturesReused = 0;
		unsigned texturesRefused = 0;
		Direct3D11_Statistics( pipelines, drawsMade, drawsRefused );
		Direct3D11_Twin_Statistics( twinBuffers, twinBytes );
		Direct3D11_Texture_Statistics( texturesMirrored, texturesReused, texturesRefused );
		DEBUG_LOG(("-dx11: device %s; %u buffers mirrored (%I64u KB); %u textures mirrored, "
			"%u reused, %u refused; %u pipelines built, %I64u draws made, %I64u refused\n",
			Direct3D11_Is_Active() ? "created" : "REFUSED",
			twinBuffers, twinBytes / 1024,
			texturesMirrored, texturesReused, texturesRefused,
			pipelines, drawsMade, drawsRefused));
		if( Direct3D11_Is_Active() )
		{
			DEBUG_LOG(("-dx11 constants: %s\n", Direct3D11_Constant_Path()));
			DEBUG_LOG(("-dx11 water: %s\n", Direct3D11_Water_Report().c_str()));
		}
		unsigned programsShipped = 0;
		unsigned programsHeld = 0;
		unsigned programsOffFrame = 0;
		double longestOffFrame = 0.0;
		unsigned long long drawsWaited = 0;
		Direct3D11_Program_Statistics( programsShipped, programsHeld, programsOffFrame, longestOffFrame,
			drawsWaited );
		DEBUG_LOG(("-dx11 programs: %u shipped with the game, %u held at the end; %u compiled off the "
			"frame (longest %.0f ms), %I64u draws left out while they compiled\n",
			programsShipped, programsHeld, programsOffFrame, longestOffFrame, drawsWaited));

		unsigned long long noBuffer = 0;
		unsigned long long noStage = 0;
		unsigned long long noLayout = 0;
		unsigned long long noProgram = 0;
		unsigned long long noObject = 0;
		unsigned long long foreignShader = 0;
		unsigned long long noTexture = 0;
		Direct3D11_Refusals( noBuffer, noStage, noLayout, noProgram, noObject, foreignShader,
			noTexture );
		DEBUG_LOG(("-dx11 refusals: %I64u no buffer, %I64u no texture stage, %I64u no input layout, "
			"%I64u no program, %I64u no device object, %I64u engine shader bound, "
			"%I64u unmirrored texture\n",
			noBuffer, noStage, noLayout, noProgram, noObject, foreignShader, noTexture));

		// The distinct states behind those counts.  There are a few dozen at most - the engine sets
		// the same handful over and over - and each one names what is missing from the picture.
		const unsigned refusedCount = Direct3D11_Refused_Description_Count();
		for( unsigned refused = 0; refused < refusedCount; refused++ )
			DEBUG_LOG(("-dx11 refused: %s\n", Direct3D11_Refused_Description( refused )));

		if( Direct3D11_Texture_First_Refusal()[0] != '\0' )
			DEBUG_LOG(("-dx11 texture: %s\n", Direct3D11_Texture_First_Refusal()));

		const unsigned shapeCount = Direct3D11_Texture_Copy_Shape_Count();
		for( unsigned shape = 0; shape < shapeCount; shape++ )
			DEBUG_LOG(("-dx11 copies: %s\n", Direct3D11_Texture_Copy_Shape( shape )));

		// The text textures lead that list, and these are the strings they were built for.
		W3DDisplayString_logSentenceBuilds();

		unsigned long long targetsBound = 0;
		unsigned long long targetsRestored = 0;
		unsigned long long drawsIntoTargets = 0;
		Direct3D11_Target_Statistics( targetsBound, targetsRestored, drawsIntoTargets );
		DEBUG_LOG(("-dx11 targets: %I64u binds, %I64u restores, %I64u draws landed in a texture\n",
			targetsBound, targetsRestored, drawsIntoTargets));

		if( Direct3D11_Diagnostic()[0] != '\0' )
			DEBUG_LOG(("-dx11 note: %s\n", Direct3D11_Diagnostic()));

		DEBUG_LOG(("-dx11 post: %s\n", Direct3D11_Post_Diagnostic()));

		const unsigned traceCount = Direct3D11_Target_Trace_Count();
		for( unsigned trace = 0; trace < traceCount; trace++ )
			DEBUG_LOG(("-dx11 target trace: %s\n", Direct3D11_Target_Trace( trace )));

		const unsigned pipelineCount = Direct3D11_Pipeline_Report_Count();
		for( unsigned pipeline = 0; pipeline < pipelineCount; pipeline++ )
			DEBUG_LOG(("-dx11 drew: %s\n", Direct3D11_Pipeline_Report( pipeline )));

		const unsigned foreignCount = Direct3D11_Foreign_Report_Count();
		for( unsigned foreign = 0; foreign < foreignCount; foreign++ )
			DEBUG_LOG(("-dx11 foreign: %s\n", Direct3D11_Foreign_Report( foreign )));

		const unsigned noteCount = Direct3D11_Texture_Note_Count();
		for( unsigned note = 0; note < noteCount; note++ )
			DEBUG_LOG(("-dx11 16bit: %s\n", Direct3D11_Texture_Note( note )));

		if( Direct3D11_First_Compiler_Error()[0] != '\0' )
			DEBUG_LOG(("-dx11 compiler: %s\n", Direct3D11_First_Compiler_Error()));
	}

	// get rid of the debug display
	delete m_debugDisplay;

	// delete the display strings
	for (int i = 0; i < DisplayStringCount; i++)
		TheDisplayStringManager->freeDisplayString(m_displayStrings[i]);

	// delete 2D renderer
	if( m_2DRender )
	{

		m_2DRender->Reset();
		delete m_2DRender;
		m_2DRender = NULL;

	}  // end if

	//
	// delete all our views now since they are W3D views and we need to
	// free them BEFORE we shutdown W3D
	//
	Display::deleteViews();

	REF_PTR_RELEASE( m_3DScene );
	REF_PTR_RELEASE( m_2DScene );
	REF_PTR_RELEASE( m_3DInterfaceScene );
	for (Int j=0; j<LightEnvironmentClass::MAX_LIGHTS; j++)
		REF_PTR_RELEASE( m_myLight[j] );

	PredictiveLODOptimizerClass::Free();

	// shutdown
	Debug_Statistics::Shutdown_Statistics();
	// the shader manager and the browser control are the two things init skipped under -nodevice,
	// so they are the two things there is nothing here to take down
	const Bool hadDevice = !(TheGlobalData && TheGlobalData->m_noRenderDevice);
	if( hadDevice )
		W3DShaderManager::shutdown();
	m_assetManager->Free_Assets();
	delete m_assetManager;
	WW3D::Shutdown();
	WWMath::Shutdown();
#if defined(_WIN32)	// the embedded browser: Windows only
	if( hadDevice )
		DX8WebBrowser::Shutdown();
#endif
	delete TheW3DFileSystem;
	TheW3DFileSystem = NULL;

}  // end ~W3DDisplay


Bool IS_FOUR_BY_THREE_ASPECT( Real x, Real y )
{
  if ( y == 0 )
    return FALSE;
  
  Real aspectRatio = fabs( x / y ); 
  return (( aspectRatio > 1.332f) && ( aspectRatio < 1.334f));
  
}


void W3DDisplay::setGamma(Real gamma, Real bright, Real contrast, Bool calibrate)
{
	if (m_windowed)
		return;	//we don't allow gamma to change in window because it would affect desktop.

	DX8Wrapper::Set_Gamma(gamma,bright,contrast,calibrate, false);
}

/*Giant hack in order to keep the game from getting stuck when alt-tabbing*/
void Reset_D3D_Device(bool active)
{
	if (TheDisplay && WW3D::Is_Initted() && !TheDisplay->getWindowed())
	{
		W3DParticleSystemManager::releaseCloudResources();
		// On Windows nothing owns the display exclusively under either renderer, so leaving loses no
		// device: the window covering the monitor goes, and comes back with the game.
#if defined(_WIN32)
		DX8Wrapper::Apply_Fullscreen_Display(active);
		return;
#endif
		if (active)
		{	
			//switch back to desired mode when user alt-tabs back into game
			WW3D::Set_Render_Device( WW3D::Get_Render_Device(),TheDisplay->getWidth(),TheDisplay->getHeight(),TheDisplay->getBitDepth(),TheDisplay->getWindowed(),true, true);
#if defined(_WIN32)	// Windows 9x's alt-tab; there is no counterpart anywhere else
			OSVERSIONINFO	osvi;
			osvi.dwOSVersionInfoSize=sizeof(OSVERSIONINFO);
			if (GetVersionEx(&osvi))
			{	//check if we're running Win9x variant since they have buggy alt-tab that requires
				//reloading all textures.
				if (osvi.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS)
				{	//only do this on Win9x boxes because it makes alt-tab very slow.
						WW3D::_Invalidate_Textures();
				}
			}
#endif
		}
		else
		{
			//switch to windowed mode whenever the user alt-tabs out of game. Don't restore assets after reset since we'll do it when returning.
			WW3D::Set_Render_Device( WW3D::Get_Render_Device(),TheDisplay->getWidth(),TheDisplay->getHeight(),TheDisplay->getBitDepth(),TheDisplay->getWindowed(),true, true, false);
		}
	}
}

//=============================================================================
/** The monitor Options.ini names, or the primary. */
//=============================================================================
static MonitorEntry chosenMonitor( void )
{
	return findMonitor( TheGlobalData ? TheGlobalData->m_monitor.str() : "" );
}

//=============================================================================
/** Dress the application window for one WindowModeType, while the game is running.
	*
	* WinMain picks this style once, before the engine exists, out of the command line and
	* Options.ini - which is why changing the setting in the options screen only ever showed up on
	* the next run.  The rules are WinMain's own (initializeAppWindows): a frame and a caption for a
	* plain window, neither for the two that own the screen, and a system menu on all of them so
	* alt+F4 still closes it.
	*
	* ApplicationIsBorderless has to travel with it: WndProc reads it on every WM_SIZE to keep a
	* borderless window pinned at the origin. */
//=============================================================================
static void applyWindowFrame( Int mode )
{
#if defined(_WIN32)
	extern RenderWindow ApplicationHWnd;	// WinMain's HWND on Windows
	extern Bool ApplicationIsBorderless;

	// a headless run has no picture at all, so there is nothing for any of the three to mean
	if( ApplicationHWnd == NULL || ( TheGlobalData && TheGlobalData->m_headless ) )
		return;

	ApplicationIsBorderless = ( mode == WINDOW_MODE_BORDERLESS );

	UnsignedInt style = WS_POPUP | WS_VISIBLE | WS_SYSMENU;
	if( mode == WINDOW_MODE_WINDOWED )
		style |= WS_DLGFRAME | WS_CAPTION | WS_MINIMIZEBOX;		// see WinMain: windowed means a real window

	::SetWindowLong( ApplicationHWnd, GWL_STYLE, style );

	//
	// The resize that follows keeps the top left corner where it is (SWP_NOMOVE), so a window that
	// is about to cover the display is put at the monitor's corner now - otherwise it hangs off the
	// bottom right by however far down the screen it happened to be sitting.
	//
	const RenderRect screen = chosenMonitor().rect;
	const UINT move =( mode == WINDOW_MODE_WINDOWED ) ? SWP_NOMOVE : 0;
	::SetWindowPos( ApplicationHWnd,
									( mode == WINDOW_MODE_FULLSCREEN ) ? HWND_TOPMOST : HWND_NOTOPMOST,		// (G483) borderless is a window like any other
									screen.left, screen.top, 0, 0, SWP_NOSIZE | SWP_FRAMECHANGED | move );
#else
	// the window is C2's off Windows: the same rules, and the platform layer's hook does the dressing
	extern RenderWindow ApplicationHWnd;	// SdlGameEngine's window (PosixMain.cpp)
	extern Bool ApplicationIsBorderless;

	if( ApplicationHWnd == NULL || ( TheGlobalData && TheGlobalData->m_headless ) )
		return;

	ApplicationIsBorderless = ( mode == WINDOW_MODE_BORDERLESS );
	if( TheW3DWindowFrameHook != NULL )
		TheW3DWindowFrameHook( mode );
#endif
}

//=============================================================================
/** Give the window a client area exactly this big, wearing whatever frame it now has.  A plain
	* window goes back to the middle of its monitor, where one is born; a borderless one covers the
	* monitor from its corner. Fullscreen is not our business - D3D owns that window. */
//=============================================================================
static void sizeWindowToClient( Int mode, Int width, Int height )
{
#if defined(_WIN32)
	extern RenderWindow ApplicationHWnd;	// WinMain's HWND on Windows

	if( ApplicationHWnd == NULL || ( TheGlobalData && TheGlobalData->m_headless ) )
		return;
	if( mode == WINDOW_MODE_FULLSCREEN )
		return;

	RenderRect rect;
	rect.left = 0;
	rect.top = 0;
	rect.right = width;
	rect.bottom = height;
	::AdjustWindowRect( &rect, ::GetWindowLong( ApplicationHWnd, GWL_STYLE ), FALSE );

	const Int outerW = rect.right - rect.left;
	const Int outerH = rect.bottom - rect.top;

	const RenderRect screen = chosenMonitor().rect;
	Int x = screen.left, y = screen.top;
	if( mode == WINDOW_MODE_WINDOWED )
	{
		x += ( screen.right - screen.left - outerW ) / 2;
		y += ( screen.bottom - screen.top - outerH ) / 2;
	}

	::SetWindowPos( ApplicationHWnd,
									( mode == WINDOW_MODE_FULLSCREEN ) ? HWND_TOPMOST : HWND_NOTOPMOST,		// (G483) borderless is a window like any other
									x, y, outerW, outerH, SWP_NOACTIVATE );
#else
	extern RenderWindow ApplicationHWnd;	// SdlGameEngine's window (PosixMain.cpp)

	if( ApplicationHWnd == NULL || ( TheGlobalData && TheGlobalData->m_headless ) )
		return;
	if( mode == WINDOW_MODE_FULLSCREEN )
		return;

	if( TheW3DWindowSizeHook != NULL )
		TheW3DWindowSizeHook( mode, width, height, chosenMonitor().rect );
#endif
}

//=============================================================================
// GlobalData carries the whole chain by default and -dx11post replaces it, "off" included.  FXAA is
// always in the default, and the chain leaves it out by itself while the scene is multisampled.
static void pushDirect3D11PostChain( void )
{
	// Classic graphics is the game's own picture, which is what -d3d9 draws: hard edged sprites.
	Direct3D11_Allow_Soft_Particles( !TheGlobalData->m_classicGraphics );
	// and its own looks for the power outage, the EMP and the two stealth states
	Direct3D11_Allow_Draw_Effects( !TheGlobalData->m_classicGraphics );
	const AsciiString & requested = TheGlobalData->m_direct3D11PostChain;
	if( !Direct3D11_Post_Chain( requested.str() ) && !requested.isEmpty() )
	{
		DEBUG_LOG(( "-dx11post: '%s' names no effect this build has, so no chain runs\n", requested.str() ));
	}
}

/** Set resolution of display */
//=============================================================================
Bool W3DDisplay::setDisplayMode( UnsignedInt xres, UnsignedInt yres, UnsignedInt bitdepth, Bool windowed )
{
	extern Bool ApplicationIsBorderless;

	// WW3D2 cannot see GlobalData, so a vsync change has to be pushed in before the reset below
	// the way the sample count is pushed in before the device exists.  The monitor too: a fullscreen
	// game changes that monitor's mode and nobody else's.
	if( TheGlobalData )
	{
		DX8Wrapper::Set_Requested_VSync( TheGlobalData->m_vsync != FALSE );
		Direct3D11_Set_VSync( TheGlobalData->m_vsync != FALSE );
		DX8Wrapper::Set_Requested_Fullscreen_Keep_Aspect( TheGlobalData->m_fullscreenScaling == FULLSCREEN_SCALING_KEEP_ASPECT );
		pushDirect3D11PostChain();
	}
	DX8Wrapper::Set_Requested_Monitor( chosenMonitor().device );

	//
	// Which of the three the window is wearing, and which it is being asked for.  The test cannot be
	// on the windowed flag alone: borderless and windowed are both windowed devices and differ only
	// in the frame, so a switch between those two would look like no change at all and the caption
	// would stay on a window covering the display.
	//
	const Bool wasWindowed = getWindowed();
	W3DParticleSystemManager::releaseCloudResources();
	const Int wasMode = wasWindowed
											? ( ApplicationIsBorderless ? WINDOW_MODE_BORDERLESS : WINDOW_MODE_WINDOWED )
											: WINDOW_MODE_FULLSCREEN;
	const Int mode = windowed
									 ? ( ( TheGlobalData && TheGlobalData->m_windowMode == WINDOW_MODE_BORDERLESS )
											 ? WINDOW_MODE_BORDERLESS : WINDOW_MODE_WINDOWED )
									 : WINDOW_MODE_FULLSCREEN;

	//
	// Windowed against fullscreen is a different device rather than a resize, and
	// Set_Device_Resolution says so itself - "TODO: support changing windowed status" - by quietly
	// resetting the old one and returning success.  So the mode dropdown used to take a restart.
	// Set_Render_Device with reset_device is the call that rebuilds the device, the same one the
	// alt-tab handler above uses; the window's frame goes on first, because the resize inside it
	// measures whatever frame the window is wearing.
	//
	if( mode != wasMode )
	{
		//
		// Which way round the frame and the device go depends on which way we are travelling.
		//
		// Into fullscreen, the frame comes off first: the resize inside Set_Render_Device measures
		// whatever frame the window is wearing.  Coming *out* of fullscreen it is the other way
		// round, and this is not a preference.  While the device still owns the display, hanging a
		// caption on its window loses the device, and Reset_Device answers a lost device by
		// returning false without trying - so the switch failed, the fallback put fullscreen back,
		// and the mode dropdown looked like it did nothing at all in that one direction.
		//
		const Bool leavingFullscreen = ( wasMode == WINDOW_MODE_FULLSCREEN );

		if( !leavingFullscreen )
			applyWindowFrame( mode );

		Bool ok = ( WW3D_ERROR_OK == WW3D::Set_Render_Device( WW3D::Get_Render_Device(), xres, yres,
																												 bitdepth, windowed, true, true, true ) );
		if( ok == FALSE )
		{
			// a device that was lost for a moment cannot be reset until it is not; one more go
			ok = ( WW3D_ERROR_OK == WW3D::Set_Render_Device( WW3D::Get_Render_Device(), xres, yres,
																											 bitdepth, windowed, true, true, true ) );
		}

		if( ok )
		{
			if( leavingFullscreen )
				applyWindowFrame( mode );

			sizeWindowToClient( mode, xres, yres );

			Render2DClass::Set_Screen_Resolution( RectClass( 0, 0, xres, yres ) );
			Display::setDisplayMode( xres, yres, bitdepth, windowed );

			DEBUG_LOG(( "Window mode %d -> %d at %dx%d\n", wasMode, mode, xres, yres ));
			return TRUE;
		}

		// the device is still the old one, so put the frame back on the window that goes with it
		DEBUG_LOG(( "Window mode %d -> %d refused by the device; staying put\n", wasMode, mode ));
		applyWindowFrame( wasMode );
		WW3D::Set_Render_Device( WW3D::Get_Render_Device(), getWidth(), getHeight(), getBitDepth(),
														 wasWindowed, true, true, true );
		sizeWindowToClient( wasMode, getWidth(), getHeight() );
		Render2DClass::Set_Screen_Resolution( RectClass( 0, 0, getWidth(), getHeight() ) );
		Display::setDisplayMode( getWidth(), getHeight(), getBitDepth(), wasWindowed );
		return FALSE;
	}

	if (WW3D_ERROR_OK == WW3D::Set_Device_Resolution(xres,yres,bitdepth,windowed,true))
	{
		// the resize above keeps the window's corner, which is on the old monitor when the options
		// menu has just picked another one
		sizeWindowToClient( mode, xres, yres );
		Render2DClass::Set_Screen_Resolution(RectClass(0, 0, xres, yres));
		Display::setDisplayMode(xres, yres, bitdepth, windowed);
		return TRUE;
	}

	//set back to the original mode.
	WW3D::Set_Device_Resolution(getWidth(),getHeight(),getBitDepth(),getWindowed(), true);
	Render2DClass::Set_Screen_Resolution(RectClass(0, 0, getWidth(),getHeight()));
	Display::setDisplayMode(getWidth(),getHeight(),getBitDepth(), getWindowed());
	return FALSE;	//did not change to a new mode.
}

/** Set width of display */
//=============================================================================
void W3DDisplay::setWidth( UnsignedInt width )
{

	// extending functionality
	Display::setWidth( width );

	// our 2D renderer will use mapping coords to make (0,0) the upper left
	// of the screen with (width,height) at the lower right
	m_2DRender->Set_Coordinate_Range( RectClass( 0, 0, getWidth(), getHeight() ) );

}  // end set width

// W3DDisplay::setHeight ======================================================
/** Set height of display */
//=============================================================================
void W3DDisplay::setHeight( UnsignedInt height )
{

	// extending functionality
	Display::setHeight( height );

	// our 2D renderer will use mapping coords to make (0,0) the upper left
	// of the screen with (width,height) at the lower right
	m_2DRender->Set_Coordinate_Range( RectClass( 0, 0, getWidth(), getHeight() ) );

}  // end set height

// W3DDisplay::initAssets =====================================================
/** */
//=============================================================================
void W3DDisplay::initAssets( void )
{

}  // end initAssets

// W3DDisplay::init3DScene ====================================================
/** */
//=============================================================================
void W3DDisplay::init3DScene( void )
{

}  // end init3DScene

// W3DDisplay::init2DScene ====================================================
/** This is the 2D scene, you can use it to draw on a 2D plane over the
	* 3D background */
//=============================================================================
void W3DDisplay::init2DScene( void )
{

}  // end init2DScene

// W3DDisplay::init ===========================================================
/** Initialize or re-initialize the W3D display system.  Here we need to
  * create our window, and get our 3D hardware setup and online */
//=============================================================================
/// 2026-11-24: WinMain's animated startup picture draws into the window until the display
/// takes it; set while it does, called once as the display starts below (NULL in every other program)
void (*TheSplashStopHook)( void ) = NULL;

/// 2026-11-24: the advance load's screen (ReplayControls.cpp) is put together in a 32-bit texture;
/// createVideoBuffer gives the movies 16 bits outside the intro, which would band its blues
extern VideoBuffer *(*TheTrueColourVideoBufferMaker)( void );
extern Bool ReplayLoadScreen_isUp( void );
extern Bool ReplayLoadScreen_wantsPicture( void );
extern void ReplayLoadScreen_paint( void );
extern void ReplayLoadScreen_notePicture( double seconds );
extern void ReplayLoadScreen_noteReplayPicture( double seconds );
static VideoBuffer *makeTrueColourVideoBuffer( void )
{
	if( !DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( WW3D_FORMAT_X8R8G8B8 ) )
		return NULL;
	return NEW W3DVideoBuffer( VideoBuffer::TYPE_X8R8G8B8 );
}
/// 2026-11-24: the load screen's finished picture written straight into the Direct3D 11 copy of
/// that texture (Direct3D11_Write_Texture_Rows: one upload of the picture's own 800x600, where a lock
/// and unlock had the whole 1024x1024 converted and uploaded again); FALSE when that cannot be done,
/// and the screen locks the texture instead
extern Bool (*TheTrueColourVideoBufferWrite)( VideoBuffer *buffer, const void *rows, Int pitch, Int width, Int height );
static Bool writeTrueColourVideoBuffer( VideoBuffer *buffer, const void *rows, Int pitch, Int width, Int height )
{
	TextureClass *texture = buffer != NULL ? ( (W3DVideoBuffer *)buffer )->texture() : NULL;
	if( texture == NULL || texture->Peek_D3D_Base_Texture() == NULL || width < 1 || height < 1 || pitch < width * 4 )
		return FALSE;
	return Direct3D11_Write_Texture_Rows( texture->Peek_D3D_Base_Texture(), 0, 0, (unsigned)width, (unsigned)height,
		rows, (unsigned)pitch );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-13 MMB) The Mirror Madness badge's layers (MirrorMadnessBadge.cpp): see-through 32-bit textures
	* its pictures are written into - premultiplied B,G,R,A, straight into the Direct3D 11 copy as the advance load's
	* screen is, else through a lock - and drawn over the menu */
//-------------------------------------------------------------------------------------------------
#include "WW3D2/texture.h"
#include "WW3D2/surfaceclass.h"
#include "WW3D2/meshdrawer.h"
#include "GameClient/MirrorMadnessBadge.h"
struct MMBadgeTexture
{
	TextureClass *texture;
	Int width;
	Int height;
	Bool fast;		///< rows go straight into the Direct3D 11 copy
};

static MMBadgeTexture *mmBadgeTextureMake( Int width, Int height )
{
	if( width < 1 || height < 1 || DX8Wrapper::_Get_D3D_Device() == NULL
		|| !DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( WW3D_FORMAT_A8R8G8B8 ) )
		return NULL;
	unsigned w = (unsigned)width, h = (unsigned)height, depth = 1;
	TextureLoader::Validate_Texture_Size( w, h, depth );
	if( w < (unsigned)width || h < (unsigned)height )
		return NULL;		// bigger than the device can hold
	// one level, never made smaller by the texture quality option: it is drawn pixel for pixel
	TextureClass *texture = MSGNEW("TextureClass") TextureClass( w, h, WW3D_FORMAT_A8R8G8B8, MIP_LEVELS_1,
		TextureBaseClass::POOL_MANAGED, false, false );
	if( texture == NULL )
		return NULL;
	// see-through to begin with: Direct3D 11's copy of it starts from this
	SurfaceClass *surface = texture->Get_Surface_Level();
	if( surface != NULL )
	{
		int pitch = 0;
		char *bits = (char *)surface->Lock( &pitch );
		if( bits != NULL )
		{
			for( unsigned y = 0; y < h; ++y )
				memset( bits + (size_t)y * pitch, 0, (size_t)w * 4 );
			surface->Unlock();
		}
		surface->Release_Ref();
	}
	MMBadgeTexture *made = NEW MMBadgeTexture;
	made->texture = texture;
	made->width = (Int)w;
	made->height = (Int)h;
	made->fast = TRUE;
	return made;
}

static void mmBadgeTextureFree( MMBadgeTexture *badge )
{
	if( badge == NULL )
		return;
	if( badge->texture != NULL )
		badge->texture->Release_Ref();
	delete badge;
}

static void mmBadgeTextureSize( MMBadgeTexture *badge, Int *width, Int *height )
{
	*width = badge != NULL ? badge->width : 0;
	*height = badge != NULL ? badge->height : 0;
}

static Bool mmBadgeTextureWrite( MMBadgeTexture *badge, Int width, Int height, const void *rows, Int pitch )
{
	if( badge == NULL || badge->texture == NULL || rows == NULL || width < 1 || height < 1 || width > badge->width
		|| height > badge->height || pitch < width * 4 )
		return FALSE;
	if( badge->fast && badge->texture->Peek_D3D_Base_Texture() != NULL
		&& Direct3D11_Write_Texture_Rows( badge->texture->Peek_D3D_Base_Texture(), 0, 0, (unsigned)width, (unsigned)height,
			rows, (unsigned)pitch ) )
		return TRUE;
	if( badge->fast )
	{
		badge->fast = FALSE;
		DEBUG_LOG(( "MM BADGE: no direct upload here; its pictures go in through the texture's lock\n" ));
	}
	SurfaceClass *surface = badge->texture->Get_Surface_Level();
	if( surface == NULL )
		return FALSE;
	int texturePitch = 0;
	char *bits = (char *)surface->Lock( &texturePitch );
	if( bits != NULL )
	{
		for( Int y = 0; y < height; ++y )
			memcpy( bits + (size_t)y * texturePitch, (const char *)rows + (size_t)y * pitch, (size_t)width * 4 );
		surface->Unlock();
	}
	surface->Release_Ref();
	return bits != NULL;
}

static void mmBadgeTextureDraw( MMBadgeTexture *badge, Int width, Int height, Real left, Real top, Real right, Real bottom,
	Real opacity )
{
	if( badge == NULL || badge->texture == NULL || TheDisplay == NULL )
		return;
	( (W3DDisplay *)TheDisplay )->drawMirrorMadnessBadge( badge->texture, RectClass( left, top, right, bottom ),
		RectClass( 0.0f, 0.0f, (Real)width / (Real)badge->width, (Real)height / (Real)badge->height ), opacity );
}

/// (2026-12-18 G78) a part of the picture in it (texels sx0, sy0 to sx1, sy1) over that box: the levels' shield
/// in three parts while Q3 and Q4 move at once
static void mmBadgeTextureDrawPart( MMBadgeTexture *badge, Real sx0, Real sy0, Real sx1, Real sy1, Real left, Real top,
	Real right, Real bottom, Real opacity )
{
	if( badge == NULL || badge->texture == NULL || TheDisplay == NULL || sx1 <= sx0 || sy1 <= sy0 )
		return;
	( (W3DDisplay *)TheDisplay )->drawMirrorMadnessBadge( badge->texture, RectClass( left, top, right, bottom ),
		RectClass( sx0 / (Real)badge->width, sy0 / (Real)badge->height, sx1 / (Real)badge->width, sy1 / (Real)badge->height ),
		opacity );
}

/** (G511) The device refused the size or the mode the settings ask for: a mode this monitor does not have, a settings file from another PC, a
	* driver that gives no full screen.  A window without a frame at the monitor's own size works wherever the game works at all, so that is
	* tried before the player is sent away with a box about DirectX. */
static Bool startAtTheMonitorsOwnSize( W3DDisplay *display )
{
	if( TheWritableGlobalData == NULL || TheGlobalData->m_headless )
		return FALSE;
	const MonitorEntry monitor = chosenMonitor();
	const Int width = (Int)( monitor.rect.right - monitor.rect.left ), height = (Int)( monitor.rect.bottom - monitor.rect.top );
	if( width <= 0 || height <= 0 )
		return FALSE;
	DEBUG_LOG(( "W3DDisplay::init - no picture at %d x %d (%s); once more at the monitor's own %d x %d, without a frame\n", (Int)display->getWidth(),
		(Int)display->getHeight(), display->getWindowed() ? "a window" : "full screen", width, height ));
	TheWritableGlobalData->m_windowMode = WINDOW_MODE_BORDERLESS;
	applyWindowMode();		// the monitor's size, and what goes with it
	applyWindowFrame( WINDOW_MODE_BORDERLESS );
	display->setWindowed( TRUE );
	display->setWidth( TheGlobalData->m_xResolution );
	display->setHeight( TheGlobalData->m_yResolution );
	display->setBitDepth( W3D_DISPLAY_DEFAULT_BIT_DEPTH );
	return WW3D::Set_Render_Device( 0, display->getWidth(), display->getHeight(), display->getBitDepth(), display->getWindowed(), true ) == WW3D_ERROR_OK;
}

void W3DDisplay::init( void )
{
	if( TheSplashStopHook != NULL )
	{
		void (*stop)( void ) = TheSplashStopHook;
		TheSplashStopHook = NULL;
		stop();		// the picture's last frame stays until the display draws over it
	}
	TheTrueColourVideoBufferMaker = makeTrueColourVideoBuffer;
	TheTrueColourVideoBufferWrite = writeTrueColourVideoBuffer;
	TheMMBadgeTextureMake = mmBadgeTextureMake;		// (MMB)
	TheMMBadgeTextureFree = mmBadgeTextureFree;
	TheMMBadgeTextureSize = mmBadgeTextureSize;
	TheMMBadgeTextureWrite = mmBadgeTextureWrite;
	TheMMBadgeTextureDraw = mmBadgeTextureDraw;
	TheMMBadgeTextureDrawPart = mmBadgeTextureDrawPart;	// (G78)

	//
	// call our base class init, this method should be able to handle re-entry
	// with its own logic
	//
	Display::init();

	// handle re-entry for ourselves
	if( m_initialized )
	{

		/// @todo W3DDisplay needs RE-init logic!
		return;

	}  // end if
	// Override the W3D File system
	TheW3DFileSystem = NEW W3DFileSystem;

	// init the Westwood math library
	WWMath::Init();

	// create our 3D interface scene
	m_3DInterfaceScene = NEW_REF( RTS3DInterfaceScene, () );
	m_3DInterfaceScene->Set_Ambient_Light( Vector3( 1, 1, 1 ) );

	// create our 2D scene
	m_2DScene = NEW_REF( RTS2DScene, () );
	m_2DScene->Set_Ambient_Light( Vector3( 1, 1, 1 ) );

	// create our 3D scene
	m_3DScene =NEW_REF( RTS3DScene, () );
#if defined(_DEBUG) || defined(_INTERNAL)
	if( TheGlobalData->m_wireframe )
		m_3DScene->Set_Polygon_Mode( SceneClass::LINE );
#endif
//============================================================================
	// m_myLight = NEW_REF
//============================================================================
	Int lindex;
	for (lindex=0; lindex<TheGlobalData->m_numGlobalLights; lindex++) 
	{	m_myLight[lindex] = NEW_REF( LightClass, (LightClass::DIRECTIONAL) );
	}

	setTimeOfDay( TheGlobalData->m_timeOfDay );	//set each light to correct values for given time

	for (lindex=0; lindex<TheGlobalData->m_numGlobalLights; lindex++) 
	{	m_3DScene->setGlobalLight( m_myLight[lindex], lindex );
	}

#ifdef SAMPLE_DYNAMIC_LIGHT
	theDynamicLight = NEW_REF(W3DDynamicLight, ());
	Real red = 1;
	Real green = 1;
	Real blue = 0;
	if(red==0 && blue==0 && green==0) {
		red = green = blue = 1;
	}
	theDynamicLight->Set_Ambient( Vector3( red, green, blue ) );
	theDynamicLight->Set_Diffuse( Vector3( red, green, blue) );
	theDynamicLight->Set_Position(Vector3(0, 0, 4));
	theDynamicLight->Set_Far_Attenuation_Range(1, 8);
	// Note: Don't Add_Render_Object dynamic lights. 
	m_3DScene->addDynamicLight( theDynamicLight );
#endif

	// create a new asset manager
	m_assetManager = NEW W3DAssetManager;	
	m_assetManager->Register_Prototype_Loader(&_ParticleEmitterLoader );
	m_assetManager->Register_Prototype_Loader(&_AggregateLoader);
	m_assetManager->Set_WW3D_Load_On_Demand( true );


	if (TheGlobalData->m_incrementalAGPBuf)
	{
		SortingRendererClass::SetMinVertexBufferSize(1);
	}
	if (WW3D::Init( ApplicationHWnd ) != WW3D_ERROR_OK)
		throw ERROR_INVALID_D3D;	//failed to initialize.  User probably doesn't have DX 8.1

	// The sorting pool's depth pass and batch copy split across the job pool.  WW3D2 cannot see it,
	// so it is handed over here; parallel_for runs inline when the pool has no workers.
	SortingRendererClass::Set_Parallel_For( JobSystem::parallel_for );

	WW3D::Set_Prelit_Mode( WW3D::PRELIT_MODE_LIGHTMAP_MULTI_PASS );
	WW3D::Set_Collision_Box_Display_Mask(0x00);	///<set to 0xff to make collision boxes visible
	WW3D::Enable_Static_Sort_Lists(true);
	WW3D::Set_Thumbnail_Enabled(false);
	// The bias is half a pixel taken off every 2D vertex, and it makes text look good on Direct3D 9
	// because a pixel's centre sits at an integer screen coordinate there.  It stays on under the
	// Direct3D 11 backend as well: that backend shifts its viewport half a pixel instead, so a
	// vertex lands where Direct3D 9 lands it and the bias means the same thing on both.  Turning it
	// off there as well was tried, and with the viewport shift in place it moves the 2D layer twice.
	WW3D::Set_Screen_UV_Bias( TRUE );
	WW3D::Set_Texture_Bitdepth(32);
			
	setWindowed( TheGlobalData->m_windowed );

	// create a 2D renderer helper
	m_2DRender = NEW Render2DClass;
	DEBUG_ASSERTCRASH( m_2DRender, ("Cannot create Render2DClass") );

	// set our default width and height and bit depth
	/// @todo we should set this according to options read from a file
	setWidth( TheGlobalData->m_xResolution );
	setHeight( TheGlobalData->m_yResolution );
	setBitDepth( W3D_DISPLAY_DEFAULT_BIT_DEPTH );

	// Multisampling has to be known before the device exists, and WW3D2 cannot read GlobalData, so
	// the sample count is handed to it here.  msaaSamplesForLevel turns the stored index into 0, 2,
	// 4, 8 or 16; the device degrades an unsupported one on its own.  While Direct3D 11 presents,
	// the Direct3D 9 frame is never shown, so its samples would be memory spent on nothing: the
	// count goes to the Direct3D 11 scene instead, which drops its FXAA while it has samples.
	DX8Wrapper::Set_Requested_MultiSample_Level( TheGlobalData->m_direct3D11
		? 0 : msaaSamplesForLevel( TheGlobalData->m_msaaLevel ) );
	Direct3D11_Set_Sample_Count( msaaSamplesForLevel( TheGlobalData->m_msaaLevel ) );
	DX8Wrapper::Set_Requested_VSync( TheGlobalData->m_vsync != FALSE );
	Direct3D11_Set_VSync( TheGlobalData->m_vsync != FALSE );
	DX8Wrapper::Set_Requested_Monitor( chosenMonitor().device );
	DX8Wrapper::Set_Requested_Fullscreen_Keep_Aspect( TheGlobalData->m_fullscreenScaling == FULLSCREEN_SCALING_KEEP_ASPECT );

	// Same reason: WW3D2 cannot see GlobalData, so the backend choice is pushed in from here.  The
	// fixed-function probe and the generated combiner shaders are always on.
	FixedFunctionProbe_Enable( true );
	CombinerShaders_Enable( true );
	Direct3D11_Enable( TheGlobalData->m_direct3D11 != FALSE );
	Direct3D11_Present_Enable( TheGlobalData->m_direct3D11 != FALSE );
	Direct3D11_Dump_Programs_To( TheGlobalData->m_direct3D11DumpPath.str() );
	// The compiled-program cache is the player's, like Options.ini: an installed game cannot write
	// next to its exe, and the shipped programs there are read-only anyway.
	Direct3D11_Set_Shader_Cache_Directory( TheGlobalData->getPath_UserData().str() );
	pushDirect3D11PostChain();
	// Classic graphics is read here once and not again: a tile size cannot change under a loaded
	// map.  The menu says the setting waits for the next launch.
	// Before any map is read: every tile and the atlas are sized by it.  A headless run draws no
	// ground, so it keeps EA's tile and the memory, and classic graphics keeps EA's tile to look it.
	// Nor is there a bigger tile to draw without the HD ground (HD Textures off, or the add-on not
	// installed): the shipped tile stretched to twice its size wraps at its own edge and lines every
	// tile border, for four times the atlas memory.
	FilenameList hdTiles;
	TheFileSystem->getFileListInDirectory( AsciiString( TERRAIN_HD_TGA_DIR_PATH ), AsciiString( "*.tga" ), hdTiles, FALSE );
	TheTilePixelExtent = (TheGlobalData->m_headless || TheGlobalData->m_classicGraphics || hdTiles.empty())
		? SOURCE_TILE_PIXEL_EXTENT : MAX_TILE_PIXEL_EXTENT;
	DEBUG_LOG(( "W3DDisplay::init - ground tiles %d pixels, %d HD tiles to draw them from\n", TheTilePixelExtent, (Int)hdTiles.size() ));

	// Same problem, same answer: the filter table is built the moment the device exists and WW3D2
	// cannot see GlobalData, so the player's texture filtering goes in here. Nothing in the game
	// ever called Set_Texture_Filter, so before this the mode was whatever the WW3D2 default was.
	WW3D::Set_Requested_Texture_Filter( TheGlobalData->m_textureFilterMode );
	TextureFilterClass::_Set_Requested_Anisotropy( (unsigned int)TheGlobalData->m_anisotropyLevel );

	/* -nodevice: never ask for a device at all.  D3D9 answers CreateDevice with D3DERR_DEVICELOST
		 while the workstation is locked, and init then threw ERROR_INVALID_D3D and took the run with
		 it, so an unattended measurement needed somebody logged in with the screen awake.
		 Enumeration above still happens - DX8Wrapper::Init only counts adapters and modes, which
		 works locked - so anything that asks what the hardware is still gets an answer.
		 Everything below this point is the device and the things drawn with it: the shader manager,
		 the debug display's font, the browser control.  None of it has a caller in a run that draws
		 nothing. */
	if( TheGlobalData && TheGlobalData->m_noRenderDevice )
	{
		// The subsystems the device would normally have brought up, minus the ones that are D3D
		// resources.  Every render object's constructor reaches for a preset vertex material, so
		// without these the first drawable built takes the process down.
		DX8Wrapper::Do_Onetime_Device_Independent_Inits();
		DEBUG_LOG(("W3DDisplay::init - headless: no render device, nothing will be drawn\n"));
		m_initialized = true;
		return;
	}

	if( WW3D::Set_Render_Device( 0,
															 getWidth(),
															 getHeight(),
															 getBitDepth(),
															 getWindowed(),
															 true ) != WW3D_ERROR_OK )
	{
		// Getting the device at the default bit depth (32) didn't work, so try
		// getting a 16 bit display.  (Voodoo 1-3 only supported 16 bit.) jba.
		setBitDepth( 16 );
		if( WW3D::Set_Render_Device( 0, 
																 getWidth(), 
																 getHeight(), 
																 getBitDepth(), 
																 getWindowed(), 
																 true ) != WW3D_ERROR_OK
				&& !startAtTheMonitorsOwnSize( this ) ) 
		{

			WW3D::Shutdown();
			WWMath::Shutdown();
			throw ERROR_INVALID_D3D;	//failed to initialize.  User probably doesn't have DX 8.1
			DEBUG_ASSERTCRASH( 0, ("Unable to set render device\n") );
			return;
		}

	}  // end if

	// Which backend draws what is on screen.  d3d9.dll is loaded either way, because the Direct3D 9
	// device is always made and the Direct3D 11 one mirrors it, so the loaded dll says nothing.
#if defined(_WIN32)
	// (G517) A plain window is born small in the middle of its monitor and grew to its size from that corner, so a big one hung over the
	// screen's edge: back to the middle with it, as the options menu does
	{
		extern Bool ApplicationIsBorderless;
		if( getWindowed() && !ApplicationIsBorderless )
			sizeWindowToClient( WINDOW_MODE_WINDOWED, getWidth(), getHeight() );
	}
	DEBUG_LOG(("W3DDisplay::init - renderer runtime: %s\n",
						 Direct3D11_Present_Is_Enabled() ? "Direct3D 11"
						                                 : "Direct3D 9"));
	DEBUG_LOG(("W3DDisplay::init - D3DX: %s\n", D3DX9_Runtime_Name()));
	if( Direct3D11_Present_Is_Enabled() )
	{
		// (G489) which card draws; and a player whose processor has to do it is told why the game crawls
		char card[ 256 ];
		const bool software = Direct3D11_Describe_Card( card, sizeof( card ) );
		DEBUG_LOG(( "W3DDisplay::init - Direct3D 11 draws on: %s\n", card ));
		if( software && getenv( "ZH_DX11_DRIVER" ) == NULL && TheGlobalData != NULL && !TheGlobalData->m_headless )
			MessageBoxWrapper( "Windows found no graphics card that can draw this game, so the processor has to do it and the game will be very slow.\n\n"
				"Install the newest driver of your graphics card, then start the game again.", "Zero Hour Classic +",
				MSGBOX_OK | MSGBOX_TASKMODAL | MSGBOX_ICONERROR );
	}
#else
	DEBUG_LOG(("W3DDisplay::init - renderer runtime: the POSIX Direct3D 9 device (posixd3d9)\n"));
	// On Windows Set_Render_Device's resize_window gives the window a client area of the resolution;
	// off Windows dx8wrapper leaves the window to its owner, so the display asks for that here.
	{
		extern Bool ApplicationIsBorderless;
		sizeWindowToClient( getWindowed() ? ( ApplicationIsBorderless ? WINDOW_MODE_BORDERLESS : WINDOW_MODE_WINDOWED )
																			: WINDOW_MODE_FULLSCREEN,
												getWidth(), getHeight() );
	}
#endif
	// multisampling is opt-in with "-msaa" / "-msaa N" and silently degrades to whatever the
	// device supports, so log what was actually granted, by whichever device presents
	DEBUG_LOG(("W3DDisplay::init - multisampling: %ux\n", Direct3D11_Present_Is_Enabled()
		? Direct3D11_Sample_Count() : DX8Wrapper::Get_MultiSample_Level()));
#if defined(_WIN32)
	DEBUG_LOG(("W3DDisplay::init - vsync: %s\n", DX8Wrapper::Get_Requested_VSync() ? "on" : "off"));
#else
	// The POSIX device never reads D3D9's presentation interval: SdlGpuFrame claims the window with SDL's
	// defaults, whose present mode is VSYNC.  So "off" was only the request, and read as the truth it sent a
	// 119 fps reading (a locked session: no drawable) looking for a vsync bug.
	DEBUG_LOG(("W3DDisplay::init - vsync: always on (the SDL GPU swapchain's VSYNC; D3D9 asked for %s, which is not used;"
		" -offscreen paces by ZH_OFFSCREEN_HZ instead)\n", DX8Wrapper::Get_Requested_VSync() ? "on" : "off"));
#endif
	DEBUG_LOG(("W3DDisplay::init - present: %s\n", DX8Wrapper::Is_Flip_Present() ? "flip" : "discard"));
	if (Direct3D11_Present_Is_Enabled())
		DEBUG_LOG(("W3DDisplay::init - dx11 swap chain: %s%s\n",
							 Direct3D11_Can_Tear() ? "flip, tearing allowed" : "blt, held to the refresh",
							 Direct3D11_Has_Frame_Wait() ? ", the frame waits for room in its queue" : ""));
	DEBUG_LOG(("W3DDisplay::init - adapter: %s\n",
						 WW3D::Get_Render_Device_Name(WW3D::Get_Render_Device())));
	{
		const char *lodName = "off";
		if (TheGameLODManager && TheGlobalData && TheGlobalData->isDynamicLODEnabled())
		{
			const DynamicGameLODLevel lod = TheGameLODManager->getDynamicLODLevel();
			if (lod >= DYNAMIC_GAME_LOD_LOW && lod < DYNAMIC_GAME_LOD_COUNT)
				lodName = TheGameLODManager->getDynamicGameLODLevelName(lod);
		}
		DEBUG_LOG(("W3DDisplay::init - quality: filter %d aniso %d particles %d (in force %d) shadows vol %d decal %d trees %d heat %d dynamicLOD %s\n",
							 TheGlobalData ? TheGlobalData->m_textureFilterMode : -1,
							 TheGlobalData ? TheGlobalData->m_anisotropyLevel : -1,
							 TheGlobalData ? TheGlobalData->m_maxParticleCount : -1,
							 TheGlobalData ? TheGlobalData->getEffectiveParticleCap() : -1,
							 TheGlobalData ? (Int)TheGlobalData->m_useShadowVolumes : -1,
							 TheGlobalData ? (Int)TheGlobalData->m_useShadowDecals : -1,
							 TheGlobalData ? (Int)TheGlobalData->m_useTrees : -1,
							 TheGlobalData ? (Int)TheGlobalData->m_useHeatEffects : -1,
							 lodName));
	}

	//Check if level was never set and default to setting most suitable for system.
	if (TheGameLODManager->getStaticLODLevel() == STATIC_GAME_LOD_UNKNOWN)
		TheGameLODManager->setStaticLODLevel(TheGameLODManager->findStaticLODLevel());
	else
	{	//Static LOD level was applied during GameLOD manager init except for texture reduction
		//which needs to be applied here.
		Int txtReduction=TheWritableGlobalData->m_textureReductionFactor;
		if (txtReduction > 0)
		{		WW3D::Set_Texture_Reduction(txtReduction,32);
				//Tell LOD manager that texture reduction was applied.
				TheGameLODManager->setCurrentTextureReduction(txtReduction);
		}
	}

	// the setup this run draws: every option as it stands now the preset is in, and what ClassicGraphics took back
	logOptionCatalog();
	DEBUG_LOG(("OPTIONS in force: detail %s reduction %d particles %d volumes %d decals %d lightmap %d softwater %d scaffolds %d sway %d heat %d dynamicLOD %d trees %d; shadow map %d post chain '%s' smooth motion %d\n",
						 TheGameLODManager->getStaticGameLODLevelName(TheGameLODManager->getStaticLODLevel()),
						 TheGlobalData->m_textureReductionFactor, TheGlobalData->m_maxParticleCount,
						 (Int)TheGlobalData->m_useShadowVolumes, (Int)TheGlobalData->m_useShadowDecals,
						 (Int)TheGlobalData->m_useLightMap, (Int)TheGlobalData->m_showSoftWaterEdge, (Int)!TheGlobalData->m_useDrawModuleLOD,
						 (Int)TheGlobalData->m_useTreeSway, (Int)TheGlobalData->m_useHeatEffects, (Int)TheGlobalData->m_enableDynamicLOD, (Int)TheGlobalData->m_useTrees,
						 (Int)TheGlobalData->m_shadowMap, TheGlobalData->m_direct3D11PostChain.str(), (Int)TheGlobalData->m_smoothMotion));

	if (TheGlobalData->m_displayGamma != 1.0f)
		setGamma(TheGlobalData->m_displayGamma,0.0f,1.0f,FALSE);

	initAssets();
	init2DScene();
	init3DScene();
	W3DShaderManager::init();

	// Create and initialize the debug display
	m_nativeDebugDisplay = NEW W3DDebugDisplay();
	m_debugDisplay = m_nativeDebugDisplay;
	if ( m_nativeDebugDisplay )
	{
		m_nativeDebugDisplay->init();
		GameFont *font;

		if (TheGlobalLanguageData && TheGlobalLanguageData->m_nativeDebugDisplay.name.isNotEmpty())
		{
			font=TheFontLibrary->getFont(
				TheGlobalLanguageData->m_nativeDebugDisplay.name,
				TheGlobalLanguageData->m_nativeDebugDisplay.size,
				TheGlobalLanguageData->m_nativeDebugDisplay.bold);
		}
		else
			font=TheFontLibrary->getFont( AsciiString("FixedSys"), 8, FALSE );

		m_nativeDebugDisplay->setFont( font );
		m_nativeDebugDisplay->setFontHeight( 13 );
		m_nativeDebugDisplay->setFontWidth( 9 );
	}

#if defined(_WIN32)	// the embedded browser: Windows only
	DX8WebBrowser::Initialize();
#endif

	// we're now online
	m_initialized = true;
	if( TheGlobalData->m_displayDebug )
	{
		m_debugDisplayCallback = StatDebugDisplay;
	}
}  // end init

// W3DDisplay::reset ===========================================================
/** Reset the W3D display system.  Here we need to
  * remove the objects from the previous map. */
//=============================================================================
static void mmSceneryUpdate( void );		// Mirror Madness mm26: the Arctic scenery (beside mmOlympiaPipRender)
static void mmSceneryShimmerTake( void );	// G40 (mm47): the hidden bases' shimmer, set before the window opens
static void mmSceneryRelease( void );

void W3DDisplay::reset( void )
{

	Display::reset();

	mmSceneryRelease();		// Mirror Madness mm26: the scenery's objects out of the scene with the rest

	// Remove all render objects.

	SceneIterator *sceneIter = m_3DScene->Create_Iterator();
	sceneIter->First();
	while(!sceneIter->Is_Done()) {
		RenderObjClass * robj = sceneIter->Current_Item();
		robj->Add_Ref();
		m_3DScene->Remove_Render_Object(robj);
		robj->Release_Ref();
		sceneIter->Next();
	}
	m_3DScene->Destroy_Iterator(sceneIter);
	TheMeshDrawer.Forget();		// (G308) the next match brings its own models and textures

	m_isClippedEnabled = FALSE;
	m_roundClipOn = FALSE;		// (G21)
	m_roundClipCount = 0;

	// release any unused assets from W3D
	/// @todo really need that "scene abstraction", having this stuff in the display is icky
	m_assetManager->Release_Unused_Assets();

	if (TheWritableGlobalData)
		TheWritableGlobalData->m_drawSkyBox =0;
}

const UnsignedInt START_CUMU_FRAME = LOGICFRAMES_PER_SECOND / 2;	// skip first half-sec

/** Update a moving average of the last 30 fps measurements.  Also try to filter out temporary spikes.
	This code is designed to be used by the GameLOD sytems to determine the correct dynamic LOD setting.
*/
void W3DDisplay::updateAverageFPS(void)
{
	const Real MaximumFrameTimeCutoff = 0.5f;	//largest frame interval (seconds) we accept before ignoring it as a momentary "spike"
	const Int FPS_HISTORY_SIZE = 30;	//keep track of the last 30 frames

	static Int64 lastUpdateTime64 = 0;
	static Int historyOffset = 0;
	static Int numSamples = 0;
	static double fpsHistory[FPS_HISTORY_SIZE];

	Int64 freq64 = getPerformanceCounterFrequency();
	Int64 time64 = getPerformanceCounter();

#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheGameLogic->getFrame() == START_CUMU_FRAME)
	{
		m_timerAtCumuFPSStart = time64;
	}
#endif

	Int64 timeDiff = time64 - lastUpdateTime64;

	// convert elapsed time to seconds
	double elapsedSeconds = (double)timeDiff/(double)(freq64);

	if (elapsedSeconds <= MaximumFrameTimeCutoff)	//make sure it's not a spike
	{
		// append new sameple to fps history.
		if (historyOffset >= FPS_HISTORY_SIZE)
			historyOffset = 0;

		double currentFPS = 1.0/elapsedSeconds; 
		fpsHistory[historyOffset++] = currentFPS;
		numSamples++;
		if (numSamples > FPS_HISTORY_SIZE)
			numSamples = FPS_HISTORY_SIZE;
	}

	if (numSamples)
	{	
		// determine average frame rate over our past history.
		Real average=0;
		for (Int i=0,j=historyOffset-1; i<numSamples; i++,j--)
		{
			if (j < 0)
				j=FPS_HISTORY_SIZE-1;	// wrap around to front of buffer
			average += fpsHistory[j];
		}

		m_averageFPS = average / (Real)numSamples;
	}

	lastUpdateTime64 = time64;
}

#if defined(_DEBUG) || defined(_INTERNAL)	//debug hack to view object under mouse stats
ICoord2D TheMousePos;
#endif

// W3DDisplay::gatherDebugStats ===================================================
/** Compute and display debug stats on screen */
//=============================================================================
void W3DDisplay::gatherDebugStats( void )
{
	static UnsignedInt s_framesRenderedSinceLastUpdate = 0;
	static Int64 s_lastUpdateTime64 = 0;
	static double s_timeSinceLastUpdateInSecs = 0.0;
	static Int s_drawCallsSinceLastUpdate = 0;
	static Int s_sortedPolysSinceLastUpdate = 0;

	// allocate the display strings if needed
	if( m_displayStrings[0] == NULL )
	{
		GameFont *font;
		if (TheGlobalLanguageData && TheGlobalLanguageData->m_nativeDebugDisplay.name.isNotEmpty())
		{
			font=TheFontLibrary->getFont(
				TheGlobalLanguageData->m_nativeDebugDisplay.name,
				TheGlobalLanguageData->m_nativeDebugDisplay.size,
				TheGlobalLanguageData->m_nativeDebugDisplay.bold);
		}
		else
			font = TheFontLibrary->getFont( AsciiString("FixedSys"), 8, FALSE );

		for (int i = 0; i < DisplayStringCount; i++)
		{
			if (m_displayStrings[i] == NULL)
			{
				m_displayStrings[i] = TheDisplayStringManager->newDisplayString();
				DEBUG_ASSERTCRASH( m_displayStrings[i], ("Failed to create DisplayString") );
				m_displayStrings[i]->setFont( font );
			}
		}

	}  // end if

	if (m_benchmarkDisplayString == NULL)
	{
		GameFont *thisFont = TheFontLibrary->getFont( AsciiString("FixedSys"), 8, FALSE );
		m_benchmarkDisplayString = TheDisplayStringManager->newDisplayString();
		DEBUG_ASSERTCRASH( m_benchmarkDisplayString, ("Failed to create DisplayString") );
		m_benchmarkDisplayString->setFont( thisFont );
	}

	++s_framesRenderedSinceLastUpdate;
  s_drawCallsSinceLastUpdate += Debug_Statistics::Get_Draw_Calls();
	s_sortedPolysSinceLastUpdate += Debug_Statistics::Get_Sorting_Polygons();

	Int64 freq64 = getPerformanceCounterFrequency();
	Int64 time64 = getPerformanceCounter();

	s_timeSinceLastUpdateInSecs = ((double)(time64 - s_lastUpdateTime64) / (double)(freq64));

#ifdef EXTENDED_STATS
		static FILE *pListFile = NULL;
		static Int64 lastFrameTime=0;
		static samples = 0;
		if (pListFile == NULL) {
			pListFile = fopen("FrameRateLog.txt", "w");
		}
		samples++;
		if (pListFile && lastFrameTime && samples<100) {
			float timeSinceLastFrame = (float)((double)(time64-lastFrameTime) / (double)(freq64));
			fprintf(pListFile, "%d ", (int)(1/timeSinceLastFrame));
		}
		lastFrameTime = time64;
#endif

	// we update stats on a delay
	const Real UPDATE_RATE_SECS = 2.0;
	if( s_timeSinceLastUpdateInSecs >= UPDATE_RATE_SECS || TheGlobalData->m_constantDebugUpdate )
	{	
		UnicodeString unibuffer, unibuffer2;
		UnicodeString fpsString;
			
		// setup texture stats
		Debug_Statistics::Record_Texture_Mode(Debug_Statistics::RECORD_TEXTURE_SIMPLE/*RECORD_TEXTURE_NONE*/);

		// frames per second	
		double fps = (Real)s_framesRenderedSinceLastUpdate / s_timeSinceLastUpdateInSecs;
		double drawsPerFrame = Debug_Statistics::Get_Draw_Calls(); //(Real)s_drawCallsSinceLastUpdate / (Real)s_framesRenderedSinceLastUpdate;
		double sortPolysPerFrame = Debug_Statistics::Get_Sorting_Polygons();  //(Real)s_sortedPolysSinceLastUpdate / (Real)s_framesRenderedSinceLastUpdate;
		double skinDrawsPerFrame = Debug_Statistics::Get_DX8_Skin_Renders();

		if (fps<0.1) fps = 0.1;

		double ms = 1000.0f/fps;


#if defined(_DEBUG) || defined(_INTERNAL)
		double cumuTime = ((double)(time64 - m_timerAtCumuFPSStart) / (double)(freq64));
		if (cumuTime < 0.0) cumuTime = 0.0;
		Int numFrames = (Int)TheGameLogic->getFrame() - (Int)START_CUMU_FRAME;
		double cumuFPS = (numFrames > 0 && cumuTime > 0.0) ? (numFrames / cumuTime) : 0.0;
		double skinPolysPerFrame = Debug_Statistics::Get_DX8_Skin_Polygons();

		Int LOD = TheGlobalData->m_terrainLOD;
		//unibuffer.format( L"FPS: %.2f, %.2fms mapLOD=%d [cumu FPS=%.2f] draws: %.2f sort: %.2f", fps, ms, LOD, cumuFPS, drawsPerFrame,sortPolysPerFrame);
		if (TheGlobalData->m_useFpsLimit) 
				unibuffer.format( u"%.2f/%d FPS, ", fps, TheGameEngine->getFramesPerSecondLimit());
		else
				unibuffer.format( u"%.2f FPS, ", fps);

		unibuffer2.format( u"%.2fms [cumuFPS=%.2f] draws: %d skins: %d sortP: %d skinP: %d LOD %d", ms, cumuFPS, (Int)drawsPerFrame,(Int)skinDrawsPerFrame,(Int)sortPolysPerFrame, (Int)skinPolysPerFrame, LOD);
		unibuffer.concat(unibuffer2);
#else
		//Int LOD = TheGlobalData->m_terrainLOD;
		//unibuffer.format( L"FPS: %.2f, %.2fms mapLOD=%d draws: %.2f sort %.2f", fps, ms, LOD, drawsPerFrame,sortPolysPerFrame);
		unibuffer.format( u"FPS: %.2f, %.2fms draws: %.2f skins: %.2f sort %.2f", fps, ms, drawsPerFrame,skinDrawsPerFrame,sortPolysPerFrame);
		if (TheGlobalData->m_useFpsLimit) 
		{
			unibuffer2.format(u", FPSLock %d",TheGlobalData->m_framesPerSecondLimit);
			unibuffer.concat(unibuffer2);
		}
#endif

		fpsString.format( u"FPS: %.2f", fps);
		m_benchmarkDisplayString->setText( fpsString );

		Int polyPerFrame = Debug_Statistics::Get_DX8_Polygons();

#ifdef EXTENDED_STATS
		static float gameOverheadMS = 0.0f;
		static float consoleMS = 0.0f;
		static float threeDOverheadMS = 0.0f;
		static float terrainMS = 0.0f;
		static float objectMS = 0.0f;
		static float overlapMS = 0.0f;
		static int  extendedStats = 0;
		const int SHOW_STATS_TIME=12; // show extended stats for 5 cycles == 10 seconds.
		static enum {disabled, sync, gameOverhead, console, threeDOverhead, terrain, objects, overlap, normal} statMode = disabled;

		if (statMode == sync) {
			extendedStats = SHOW_STATS_TIME;
			statMode = gameOverhead;
		} else if (statMode == gameOverhead) {
			gameOverheadMS = ms;
			statMode = console;
			DX8Wrapper::stats.m_disableTerrain = true;
			DX8Wrapper::stats.m_disableOverhead = true;
			DX8Wrapper::stats.m_disableWater = true;
			DX8Wrapper::stats.m_disableObjects = true;
			DX8Wrapper::stats.m_disableConsole = false;
			DX8Wrapper::stats.m_debugLinesToShow = 1;
		} else if (statMode == console) {
			consoleMS = ms;
			statMode = threeDOverhead;
			DX8Wrapper::stats.m_disableTerrain = true;
			DX8Wrapper::stats.m_disableOverhead = true;
			DX8Wrapper::stats.m_disableWater = true;
			DX8Wrapper::stats.m_disableObjects = true;
			DX8Wrapper::stats.m_disableConsole = true;
			DX8Wrapper::stats.m_debugLinesToShow = 1;
		} else if (statMode == threeDOverhead) {				 
			threeDOverheadMS = ms;
			statMode = terrain;
			DX8Wrapper::stats.m_disableTerrain = false;
			DX8Wrapper::stats.m_disableOverhead = true;
			DX8Wrapper::stats.m_disableWater = true;
			DX8Wrapper::stats.m_disableObjects = true;
			DX8Wrapper::stats.m_disableConsole = true;
			DX8Wrapper::stats.m_debugLinesToShow = 1;
		} else if (statMode == terrain) {
			terrainMS = ms;
			statMode = objects;
			DX8Wrapper::stats.m_disableOverhead = true;
			DX8Wrapper::stats.m_disableTerrain = true;
			DX8Wrapper::stats.m_disableWater = true;
			DX8Wrapper::stats.m_disableObjects = false;
			DX8Wrapper::stats.m_disableConsole = true;
			DX8Wrapper::stats.m_debugLinesToShow = 1;
		} else if (statMode == objects) {
			objectMS = ms;
			statMode = overlap;
			DX8Wrapper::stats.m_disableOverhead = false;
			DX8Wrapper::stats.m_disableTerrain = false;
			DX8Wrapper::stats.m_disableWater = false;
			DX8Wrapper::stats.m_disableObjects = false;
			DX8Wrapper::stats.m_disableConsole = true;
			DX8Wrapper::stats.m_sleepTime = (int)(terrainMS);
			DX8Wrapper::stats.m_debugLinesToShow = 1;
		} else if (statMode == overlap) {
			overlapMS = ms;
			statMode = normal;
			DX8Wrapper::stats.m_disableOverhead = false;
			DX8Wrapper::stats.m_disableTerrain = false;
			DX8Wrapper::stats.m_disableWater = false;
			DX8Wrapper::stats.m_disableObjects = false;
			DX8Wrapper::stats.m_disableConsole = true;
			DX8Wrapper::stats.m_sleepTime = 0;
			DX8Wrapper::stats.m_debugLinesToShow = 1;
		} else if (statMode == normal) {
			overlapMS = (ms + ((int)terrainMS) - overlapMS );
			statMode = disabled;
			extendedStats = SHOW_STATS_TIME;

			// Done collecting stats. Re-enable stuff
			DX8Wrapper::stats.m_disableConsole = false;
			DX8Wrapper::stats.m_debugLinesToShow = -1;
		} else if (!DX8Wrapper::stats.m_showingStats) {
			// start collecting extended info. 
			DX8Wrapper::stats.m_showingStats = true;
			DX8Wrapper::stats.m_disableOverhead = false;
			DX8Wrapper::stats.m_disableTerrain = true;
			DX8Wrapper::stats.m_disableWater = true;
			DX8Wrapper::stats.m_disableObjects = true;
			DX8Wrapper::stats.m_disableConsole = true;
			DX8Wrapper::stats.m_debugLinesToShow = 1;
			statMode = sync;
			gameOverheadMS = 0.0f;
			threeDOverheadMS = 0.0f;
			terrainMS = 0.0f;
			objectMS = 0.0f;
		}
		if (statMode != disabled) {
			unibuffer.format(u"FPS: %.2f, %.2fms - Collecting extended stats.", fps, ms);
		} else if (extendedStats>0) {
			extendedStats--;
			unibuffer.format( u"FPS: %.2f, %.2fms - OH %.2fms, Console %.2fms, 3D OH %.2fms, Terrain %.2fms, Obs %.2fms, CPU %.2fms", 
				fps, ms, gameOverheadMS, consoleMS, threeDOverheadMS, terrainMS, objectMS, overlapMS);
			if (extendedStats==SHOW_STATS_TIME-2) {
				char bufferA[ 256 ];
				sprintf( bufferA, "FPS: %.2f, %.2fms - OH %.2fms, Console %.2fms, 3D OH %.2fms, Terrain %.2fms, Obs %.2fms, CPU %.2fms\n", 
					fps, ms, gameOverheadMS, consoleMS, threeDOverheadMS, terrainMS, objectMS, overlapMS);
				::OutputDebugString(bufferA);
				if (pListFile) {
					fprintf(pListFile, "\n%s", bufferA);
				}				
				sprintf( bufferA, "Polygons: per frame %d, per second %d\n", polyPerFrame,
						(Int)(polyPerFrame*fps));
				::OutputDebugString(bufferA);
				if (pListFile) {
					fprintf(pListFile, "%s", bufferA);
					fflush(pListFile);
				}				
			}
		} 
 		if (pListFile) {
			fprintf(pListFile, "\nFPS: %.2f, %.2fms\n", fps, ms);
			fflush(pListFile);
		}				
		if (pListFile) {
			samples = 0;
			if (statMode != disabled) {
				fprintf(pListFile, "Stat%d-", statMode);
			} 
		}				

#endif
		// check for debug D3D
		Bool debugD3D=false;
#if defined(_WIN32)	// the Direct3D debug runtime is a registry switch, and Windows's
		RegistryClass registry ("Software\\Microsoft\\Direct3d");
		if (registry.Is_Valid ()) {
			if (registry.Get_Int ("LoadDebugRuntime", 0) == 1) {
				debugD3D = true;
			}
		}
#endif
		if (debugD3D) {
			unibuffer.concat(u", DEBUG D3D");
		}
#ifdef _DEBUG
		unibuffer.concat(u", DEBUG app");
#endif

		m_displayStrings[FPS]->setText( unibuffer );

		// Actual GameLogic frame number
		unibuffer.format(u"Frame: %d", TheGameLogic->getFrame());
		m_displayStrings[Frame]->setText( unibuffer );

		// polygons this frame	
		unibuffer.format( u"Polygons: per frame %d, per second %d", polyPerFrame,
				(Int)(polyPerFrame*fps));
		m_displayStrings[Polygons]->setText( unibuffer );

		// vertices this frame
		unibuffer.format( u"Vertices: %d", Debug_Statistics::Get_DX8_Vertices() );
		m_displayStrings[Vertices]->setText( unibuffer );		

		//
		// I'm adjusting the texture memory usage counter by subtracting 
		// out the terrain alpha texture (since it's really == terrain texture).
		//
		unibuffer.format( u"Video RAM: %d", Debug_Statistics::Get_Record_Texture_Size() - 1376256 );
		m_displayStrings[VideoRam]->setText( unibuffer );

		s_lastUpdateTime64 = time64;
		s_timeSinceLastUpdateInSecs = 0.0f;
		s_framesRenderedSinceLastUpdate = 0;
		s_drawCallsSinceLastUpdate = 0;
		s_sortedPolysSinceLastUpdate = 0;

		// terrain stats
		unibuffer.format( u"3-Way Blends: %d/%d, Shoreline Blends: %d/%d", TheTerrainRenderObject->getNumExtraBlendTiles(TRUE),
			TheTerrainRenderObject->getNumExtraBlendTiles(FALSE),
			TheTerrainRenderObject->getNumShoreLineTiles(TRUE),
			TheTerrainRenderObject->getNumShoreLineTiles(FALSE));
		m_displayStrings[TerrainStats]->setText( unibuffer );

		// misc debug info
		Coord3D camPos;
		TheTacticalView->getPosition(&camPos);
		Real zoom = TheTacticalView->getZoom();
		Real pitch = TheTacticalView->getPitch();
		Real FXPitch = TheTacticalView->getFXPitch();
		Real angle = TheTacticalView->getAngle();
		Real FOV = TheTacticalView->getFieldOfView();
		//Real desiredHeight = TheTacticalView->getHeightAboveGround();
		Real terrainHeight = TheTacticalView->getTerrainHeightUnderCamera();
		Real actualHeightAboveGround = TheTacticalView->getCurrentHeightAboveGround();

		unibuffer.format( u"Camera zoom: %g, pitch: %g/%g, yaw: %g, pos: %g, %g, %g, FOV: %g\n       Height above ground: %g Terrain height: %g",
												zoom,
												pitch,
												FXPitch,
												angle,
												camPos.x, camPos.y, camPos.z,
												FOV,
												/*
												zoom,
												pitch * 180.0f / PI,
												FXPitch * 180.0f / PI,
												angle * 180.0f / PI,
												camPos.x, camPos.y, camPos.z,
												FOV * 180.0f / PI,
												*/
												actualHeightAboveGround, terrainHeight );
		m_displayStrings[DebugInfo]->setText( unibuffer );

		// display the keyboard modifier and mouse states.
		unibuffer.format( u"States: " );
		if( TheKeyboard->isShift() )
		{
			unibuffer.concat( u"Shift(" );
			if( TheKeyboard->getModifierFlags() & KEY_STATE_LSHIFT )
			{
				unibuffer.concat( u"L" );
			}
			if( TheKeyboard->getModifierFlags() & KEY_STATE_RSHIFT )
			{
				unibuffer.concat( u"R" );
			}
			unibuffer.concat( u") " );
		}
		if( TheKeyboard->isCtrl() )
		{
			unibuffer.concat( u"Ctrl(" );
			if( TheKeyboard->getModifierFlags() & KEY_STATE_LCONTROL )
			{
				unibuffer.concat( u"L" );
			}
			if( TheKeyboard->getModifierFlags() & KEY_STATE_RCONTROL )
			{
				unibuffer.concat( u"R" );
			}
			unibuffer.concat( u") " );
		}
		if( TheKeyboard->isAlt() )
		{
			unibuffer.concat( u"Alt(" );
			if( TheKeyboard->getModifierFlags() & KEY_STATE_LALT )
			{
				unibuffer.concat( u"L" );
			}
			if( TheKeyboard->getModifierFlags() & KEY_STATE_RALT )
			{
				unibuffer.concat( u"R" );
			}
			unibuffer.concat( u") " );
		}

		const MouseIO *mouseStatus = TheMouse->getMouseStatus();

		if( mouseStatus->leftState )
		{
			unibuffer.concat( u"LMB " );
		}
		if( mouseStatus->middleState )
		{
			unibuffer.concat( u"MMB " );
		}
		if( mouseStatus->rightState )
		{
			unibuffer.concat( u"RMB " );
		}

		Object *object = NULL;
#if defined(_DEBUG) || defined(_INTERNAL)	//debug hack to view object under mouse stats
		Drawable *draw = 	TheTacticalView->pickDrawable(&TheMousePos, FALSE, (PickType)0xffffffff );
#else
		Drawable *draw = TheGameClient->findDrawableByID( TheInGameUI->getMousedOverDrawableID() );
#endif
		if( draw  )
			object = draw->getObject();
		if( object )
		{
			unibuffer2.format( u"Moused over object: %S (%d) ", object->getTemplate()->getName().str(), object->getID() );
			unibuffer.concat( unibuffer2 );
		}
		else
		{
			unibuffer.concat( u"Moused over object: TERRAIN " );
		}
		
		m_displayStrings[ KEY_MOUSE_STATES ]->setText( unibuffer );

		//display the x and y mouse coordinates
		const MouseIO *mouseIO = TheMouse->getMouseStatus();
		Coord3D worldPos;
		if( TheTacticalView->screenToTerrain(&mouseIO->pos, &worldPos) )
			unibuffer.format( u"Mouse position: screen: (%d, %d), world: (%g, %g, %g)", mouseIO->pos.x, mouseIO->pos.y,
				worldPos.x, worldPos.y, worldPos.z);
		else
			unibuffer.format( u"Mouse position: screen: (%d, %d), world: none", mouseIO->pos.x, mouseIO->pos.y);
		m_displayStrings[MousePosition]->setText( unibuffer );
		
		//display the number of particles in the world and being displayed on screen
		Int totalParticles = TheParticleSystemManager->getParticleCount();
		Int onScreenParticleCount = TheParticleSystemManager->getOnScreenParticleCount();
		unibuffer.format( u"Particles: %d in world, %d being displayed", totalParticles, onScreenParticleCount );
		m_displayStrings[Particles]->setText( unibuffer );

		//display the number of objects in the world
		UnsignedInt objCount = TheGameLogic->getObjectCount();
		UnsignedInt objScreenCount = TheGameClient->getRenderedObjectCount();

		unibuffer.format(u"Objects: %d in world, %d being displayed", objCount, objScreenCount );
		m_displayStrings[Objects]->setText( unibuffer );

		// Network incoming bandwidth stats
		if (TheNetwork != NULL) {
			unibuffer.format(u"IN: %.2f bytes/sec, %.2f packets/sec",
				TheNetwork->getIncomingBytesPerSecond(), TheNetwork->getIncomingPacketsPerSecond());
			m_displayStrings[NetIncoming]->setText( unibuffer );

			// Network outgoing bandwidth stats
			unibuffer.format(u"OUT: %.2f bytes/sec, %.2f packets/sec",
				TheNetwork->getOutgoingBytesPerSecond(), TheNetwork->getOutgoingPacketsPerSecond());
			m_displayStrings[NetOutgoing]->setText( unibuffer );

			// Network performance stats
			unibuffer.format(u"Run Ahead: %d, Net FPS: %d, Packet arrival cushion: %d",
				TheNetwork->getRunAhead(), TheNetwork->getFrameRate(), TheNetwork->getPacketArrivalCushion());
			m_displayStrings[NetStats]->setText( unibuffer );

			// Client frame rate averages for all players in the game.  This only works right for the packet router.
			unibuffer.clear();
			Int numPlayers = TheNetwork->getNumPlayers();
			for (Int i = 0; i < numPlayers; ++i) {
				UnicodeString tempstr;
				tempstr.format(u"%s: %d ", TheNetwork->getPlayerName(i).str(), TheNetwork->getSlotAverageFPS(i));
				unibuffer.concat(tempstr);
			}
			m_displayStrings[NetFPSAverages]->setText( unibuffer );
		} else {
//			unibuffer.format(L"IN: 0.0 bytes/sec, 0.0 packets/sec");
//			m_displayStrings[NetIncoming]->setText( unibuffer );

			// Network outgoing bandwidth stats
//			unibuffer.format(L"OUT: 0.0 bytes/sec, 0.0 packets/sec");
//			m_displayStrings[NetOutgoing]->setText( unibuffer );
      unibuffer.format(u"");
//			unibuffer.format(L"Network not present");
			m_displayStrings[NetOutgoing]->setText(unibuffer);
			m_displayStrings[NetIncoming]->setText(unibuffer);
			m_displayStrings[NetStats]->setText(unibuffer);
			m_displayStrings[NetFPSAverages]->setText( unibuffer );
		}

		// selected object info stats
		unibuffer.format( u"Select Info: '%d' drawables selected", TheInGameUI->getSelectCount() );
		


		//Sorry, guys. I need a special kluge here to get constantdebug results for angry mob.
		//Do no be cross with me.
		//if there is not exactly one drawable selected it will report on the moused-over drawable
		if (TheInGameUI->getSelectCount() == 1)
			draw = TheInGameUI->getFirstSelectedDrawable();


		if( draw )
		{
			Object *obj = draw->getObject();
			AsciiString objectName;

			objectName.set( "No-Name" );
			if( obj && obj->getName().isEmpty() == FALSE )
				objectName = obj->getName();

			unibuffer.format( u"Select Info: '%S'(%S) at (%.3f,%.3f,%.3f)",
												draw->getTemplate()->getName().str(),
												objectName.str(),
												draw->getPosition()->x,
												draw->getPosition()->y,
												draw->getPosition()->z
											);

			const PhysicsBehavior *physics = obj->getPhysics();
			PhysicsTurningType turnType = physics ? physics->getTurning() : TURN_NONE;

			const DrawableLocoInfo *locoInfo = draw->getLocoInfo();
			if( locoInfo )
			{
				unibuffer2.format( u"\nPhysics Info -- Turn: %d, Pitch(accel): %.3f(%.3f), Roll(accel): %.3f(%.3f)",
													 turnType,
													 locoInfo->m_accelerationPitch, locoInfo->m_accelerationPitchRate,
													 locoInfo->m_accelerationRoll, locoInfo->m_accelerationRollRate );
				unibuffer.concat( unibuffer2 );
			}



		
			

			// (gth) compute some stats about the rendering cost of this drawable
#if defined(_DEBUG) || defined(_INTERNAL)	
			RenderCost rcost;
			for (DrawModule** dm = draw->getDrawModules(); *dm; ++dm)
			{
				(*dm)->getRenderCost(rcost);
			}
			if (rcost.getDrawCallCount() > 0) 
			{
				unibuffer2.format( u"\ndraw calls: %d(+%d) sort meshes: %d skins: %d  bones: %d",rcost.getDrawCallCount(),rcost.getShadowDrawCount(),rcost.getSortedMeshCount(),rcost.getSkinMeshCount(),rcost.getBoneCount());
				unibuffer.concat( unibuffer2 );
			}
#endif

			unibuffer.concat( u"\nModelStates: " );
			ModelConditionFlags mcFlags = draw->getModelConditionFlags();
			const int numEntriesPerLine = 4;
			int lineCount = 0;

			for( int i = 0; i < MODELCONDITION_COUNT; i++ )
			{
				if( mcFlags.test( i ) )
				{
					unibuffer2.format( u"%S ", ModelConditionFlags::getBitNames()[ i ] );
					unibuffer.concat( unibuffer2 );
					lineCount++;
					if( lineCount == numEntriesPerLine )
					{
						lineCount = 0;
						unibuffer.concat( u"\n" );
					}
				}
			}

			//Render ALL modelcondition statii

		}  // end if
		m_displayStrings[ SelectedInfo ]->setText( unibuffer );

	}

}

// W3DDisplay::drawDebugStats =================================================
/** Draw debug statistics */
//=============================================================================
void W3DDisplay::drawDebugStats( void )
{
	Int	x = 3;
	Int	y = 3;
	Color textColor = GameMakeColor( 255, 255, 255, 255 );
	Color dropColor = GameMakeColor( 0, 0, 0, 255 );

	int linesOfStrings = DisplayStringCount;
#ifdef EXTENDED_STATS
	if (DX8Wrapper::stats.m_debugLinesToShow > -1) 
	{
		linesOfStrings = DX8Wrapper::stats.m_debugLinesToShow;
	}

#endif


	Int w, h;
	for (int i = 0; i < linesOfStrings; i++)
	{
		m_displayStrings[i]->draw( x, y, textColor, dropColor );
		m_displayStrings[i]->getSize(&w, &h);
		y += h;
	}

}  // end drawDebugStats

// W3DDisplay::drawFPSStats =================================================
/** Draw the FPS on the screen */
//=============================================================================
void W3DDisplay::drawFPSStats( void )
{
	Int	x = 3;
	Int	y = 20;
	Color textColor = GameMakeColor( 255, 255, 255, 255 );
	Color dropColor = GameMakeColor( 0, 0, 0, 255 );

	int linesOfStrings = 1;

	for (int i = 0; i < linesOfStrings; i++)
	{
		m_benchmarkDisplayString->draw( x, y, textColor, dropColor );
	}
}


//=============================================================================
void StatDebugDisplay( DebugDisplayInterface *, void *, FILE *fp )
{
	DEBUG_CRASH(("This should never be called directly, but is just a placeholder for drawDebugStats()"));
}

// W3DDisplay::drawCurrentDebugDisplay =================================================
/** Draw current debug display */
//=============================================================================
void W3DDisplay::drawCurrentDebugDisplay( void )
{
	if (m_debugDisplayCallback == StatDebugDisplay)
	{
		drawDebugStats();
	}
	else
	{
		if ( m_debugDisplay && m_debugDisplayCallback )
		{
			m_debugDisplay->reset();
			// third parameter is the optional dump-to-file the stat dumper uses; on
			// screen there is no file, so NULL - Zero Hour grew the typedef and
			// never updated this one call.
			m_debugDisplayCallback( m_debugDisplay, m_debugDisplayUserData, NULL );
		}
	}
}  // end drawCurrentDebugDisplay

// W3DDisplay::calculateTerrainLOD =================================================
/** Calculates an adequately speedy terrain Level Of Detail. */
//=============================================================================
void W3DDisplay::calculateTerrainLOD( void )
{
	const Int NUM_SAMPLES=20;
	const Int NUM_TO_DISCARD=5;
	
	Int64 freq64 = getPerformanceCounterFrequency();

	char buf[_MAX_PATH];
	float frameTime = 0;
	float maxTimeLimit = TheGlobalData->m_terrainLODTargetTimeMS/1000.0f;
	TerrainLOD goodLOD = TERRAIN_LOD_MIN;
	TerrainLOD curLOD = TERRAIN_LOD_AUTOMATIC;
	Int count = 0;
#ifdef _DEBUG
	// just go to TERRAIN_LOD_NO_WATER, mirror off.
	TheWritableGlobalData->m_terrainLOD = TERRAIN_LOD_NO_WATER;
	m_3DScene->drawTerrainOnly(false);
	TheTerrainRenderObject->adjustTerrainLOD(0);
	return;
#endif
	do {
		Int i;
		float timeForFrame=0;
		frameTime = 0;
		switch(curLOD) {
			default: curLOD = TERRAIN_LOD_DISABLE; break;
			case TERRAIN_LOD_AUTOMATIC: curLOD = TERRAIN_LOD_MAX; break;
			case TERRAIN_LOD_MAX: curLOD = TERRAIN_LOD_NO_WATER; break;
			case TERRAIN_LOD_HALF_CLOUDS: curLOD = TERRAIN_LOD_DISABLE; break;
			case TERRAIN_LOD_NO_WATER: curLOD = TERRAIN_LOD_HALF_CLOUDS; break;
		}
		if (curLOD == TERRAIN_LOD_DISABLE) {
			break;
		}
		TheWritableGlobalData->m_terrainLOD = curLOD;
		m_3DScene->drawTerrainOnly(true);
		TheTerrainRenderObject->adjustTerrainLOD(0);
		for (i=0; i<NUM_SAMPLES; i++) {
			Int64 startTime64 = getPerformanceCounter();
			// start render block
			updateViews();
			if (WW3D::Begin_Render( true, true, Vector3( 0.0f, 0.0f, 0.0f ) ) == WW3D_ERROR_OK)
			{	// draw all views of the world
				drawViews();
				// render is all done!
				WW3D::End_Render();
			}
			Int64 time64 = getPerformanceCounter();
			timeForFrame = (float)((double)(time64-startTime64) / (double)(freq64));
			sprintf(buf, "%.2fms ", timeForFrame*1000.0f);
#if defined(_WIN32)
			::OutputDebugString(buf);
#else
			DEBUG_LOG(("%s", buf));
#endif
			if (i>=NUM_TO_DISCARD) {
				frameTime += timeForFrame;
				if (i>NUM_TO_DISCARD+1 && 
					(timeForFrame / ((i+1)-NUM_TO_DISCARD)) > 2*maxTimeLimit) {
					i++;
					break;
				}
			}
		}
		frameTime /= ((i)-NUM_TO_DISCARD);
		count++;
		sprintf(buf, "\n LOD %d, time %.2fms\n", curLOD, frameTime*1000.0f);
#if defined(_WIN32)
		::OutputDebugString(buf);
#else
		DEBUG_LOG(("%s", buf));
#endif
		if (frameTime<maxTimeLimit && goodLOD<curLOD) {
			goodLOD = curLOD;
		}
		if (frameTime < maxTimeLimit) break;
	} while (count<10);

	TheWritableGlobalData->m_terrainLOD = goodLOD;
	m_3DScene->drawTerrainOnly(false);
	TheTerrainRenderObject->adjustTerrainLOD(0);
#ifdef _DEBUG
	DEBUG_ASSERTCRASH(count<10, ("calculateTerrainLOD") );
#endif

}


Real W3DDisplay::getAverageFPS()
{
	return m_averageFPS;
}

Int W3DDisplay::getLastFrameDrawCalls()
{
	return Debug_Statistics::Get_Draw_Calls();
}

DECLARE_PERF_TIMER(BigAssRenderLoop)

static void mmOlympiaPipRender( RTS3DScene *scene );		// Mirror Madness mm24, beside drawVideoBuffer
static void mmKwaiDirect( void );		// Mirror Madness mm27: the director of Kwai's tank columns, before the views update
static void mmKwaiPipUpdate( void );	// (mm27) after them: what the radar window films that the view did not draw
static void mmOlympiaPipUpdate( void );	// (G63) and the same for the Olympia's film: her parked Raptors on her deck

// W3DDisplay::draw ===========================================================
/** Draw the entire W3D Display */
//=============================================================================
DECLARE_PERF_TIMER(W3DDisplay_draw)
static Bool s_screenShotPending = FALSE;	// F12 pressed: save the frame at the end of the next draw()
static Bool takeTwinPicture(void);		// (G262)
static void saveScreenShot(void);
static void captureVideoFrame(void);
static Bool videoRecordingFrame(void);

#ifdef DEBUG_LOGGING
//
// The frame rate watchdog in GameEngine.cpp reports the renderer as one number.  These split it:
// the world, and the interface drawn on top of it.  A slow frame is one or the other and they have
// nothing to do with each other.
//
extern Real TheSceneDrawMS;
extern Real TheUIDrawMS;
extern Real TheParticleUpdateMS;
extern Real TheOverlapWindowMS;
extern UnsignedInt TheSceneDrawCalls;

//=============================================================================
// R1, smooth motion (W3DSmoothMotion.h).  Three steps around the scene's render, and only the picture:
//   smoothMotionBegin    before updateViews: the blend's alpha, and on a new tick each drawable's position
//                        (the camera's lock follows the blended one)
//   smoothMotionApply    after the particles and the sync point, before the overlap window opens: on a new
//                        tick each model's transform is captured, then every model is shown blended
//   smoothMotionRestore  after the render loop: the logic transforms go back before picking and the logic
// A tick reads live bones (ParticleUplinkCannonUpdate), so it never runs beside a blend: a picture that holds
// one keeps its tick serial.  A picture with a tick beside it shows the state before that tick, which was due
// when it was handed over, so it is a whole tick behind and blends nothing anyway; the pictures drawn again
// beside it (phase 4) show the logic transforms as they stand.
//=============================================================================
bool TheSmoothMotionActive = false;
float TheSmoothMotionAlpha = 1.0f;
bool TheSmoothMotionShown = false;		// (G266) W3DSmoothMotion.h
static GameClient::DrawableSlots s_smoothMoving;		// (G266) since the last tick: the drawables the blend moves, by their places
static UnsignedInt s_smoothPositionFrame = 0xFFFFFFFFu;
static UnsignedInt s_smoothModelFrame = 0xFFFFFFFFu;
static Bool s_smoothApplied = FALSE;
static Bool s_smoothBehind = FALSE;		// this picture is a whole tick or more behind: nothing captured or blended
static Bool s_pacingNoted = FALSE;			// ZH_SMOOTH_MOTION_STATS samples this pass's pictures, of s_pacingFrame
static UnsignedInt s_pacingFrame = 0;

/* Smooth motion's default: a blend only on a display that refreshes faster than the logic ticks.  At 60 Hz
	 every refresh shows a new tick already, and the blend would only draw each one a tick late.  The
	 adapter's mode is asked once. */
static Bool displayOutpacesLogic()
{
	static Int refresh = -1;
	if (refresh < 0)
	{
		D3DDISPLAYMODE mode;
		memset(&mode, 0, sizeof(mode));
		DX8Wrapper::_Get_D3D()->GetAdapterDisplayMode(WW3D::Get_Render_Device(), &mode);
		refresh = (Int)mode.RefreshRate;
		DEBUG_LOG(("smooth motion: the display refreshes at %d Hz, the logic ticks at %d: %s\n", refresh,
			LOGICFRAMES_PER_SECOND, refresh > LOGICFRAMES_PER_SECOND ? "models drawn between ticks" : "no blend"));
	}
	return refresh > LOGICFRAMES_PER_SECOND;
}

/* With ZH_SMOOTH_MOTION_STATS, how evenly the picture's game time follows the wall clock: per window of 120
	 pictures, the spread of shown game time about the straight line through it against the wall clock, with
	 each tick's state held until the next (frame ticks) and blended (frame - 1 + fraction ticks).  A 60 Hz
	 state held on a faster screen spreads a tick over the square root of 12, 4.8 ms.  The line, and not
	 the wall clock itself, so a game the catch-up cap holds below full speed still measures; a gap over
	 100 ms (the load, a pause, a hitch) starts the window again. */
static void notePacing(UnsignedInt frame)
{
	const Int WINDOW = 120;
	const Int SHOWN = 2;
	// sums over the window, game time and wall time each counted from the window's start to keep them small
	static double wallStart, wallLast, x, xx, shownStart[SHOWN], y[SHOWN], yy[SHOWN], xy[SHOWN];
	static Int pictures = 0;
	const double tickMs = 1000.0 / (double)LOGICFRAMES_PER_SECOND;
	const double wallMs = (double)Clock_Ticks() * 1000.0 / (double)Clock_Ticks_Per_Second();
	const double shown[SHOWN] = { (double)frame * tickMs,
		((double)frame - 1.0 + (double)GameEngine_logicTickFraction()) * tickMs };
	if (pictures > 0 && wallMs - wallLast > 100.0)
		pictures = 0;
	wallLast = wallMs;
	if (pictures == 0)
	{
		wallStart = wallMs;
		x = xx = 0.0;
		for (Int i = 0; i < SHOWN; ++i)
			y[i] = yy[i] = xy[i] = 0.0;
	}
	const double w = wallMs - wallStart;
	x += w;
	xx += w * w;
	for (Int i = 0; i < SHOWN; ++i)
	{
		if (pictures == 0)
			shownStart[i] = shown[i];
		const double s = shown[i] - shownStart[i];
		y[i] += s;
		yy[i] += s * s;
		xy[i] += w * s;
	}
	if (++pictures < WINDOW)
		return;
	const double n = (double)WINDOW;
	const double sxx = xx - x * x / n;
	for (Int i = 0; i < SHOWN; ++i)
	{
		const double sxy = xy[i] - x * y[i] / n;
		const double syy = yy[i] - y[i] * y[i] / n;
		s_pacingSpread[i] += syy - sxy * sxy / sxx;
	}
	s_pacingPictures += WINDOW;
	pictures = 0;
}

/* (G190) The three walks of the smooth motion - where everything stands at a new tick, everything shown a part of the way there,
	 everything put back after the picture - went through nine thousand drawables late in a big match, each a wait on memory for
	 itself, its module and its model, on every picture between two ticks: a millisecond and a half of it.  What they do to a
	 drawable concerns nothing but that drawable's own module and model, so they are made on the job pool.  A drawable whose
	 model is still to follow its conditions, and a laser, have theirs here after it, as ever. */
struct SmoothStep
{
	UnsignedInt frame;
	Bool newTick;
	Real alpha;
};

static Bool smoothPositionStep( Drawable *draw, void *userData )
{
	draw->smoothMotionCapturePosition( ( (const SmoothStep *)userData )->frame );
	return TRUE;
}

static void smoothApplyTo( Drawable *draw, void *userData )
{
	const SmoothStep &step = *(const SmoothStep *)userData;
	DrawModule **modules = draw->getDrawModules();
	if (modules == NULL)
		return;
	if (step.newTick)
	{
		const Bool marked = draw->isMotionDiscontinuous();
		for (DrawModule **dm = modules; *dm; ++dm)
			(*dm)->smoothMotionCapture(step.frame, marked);
		draw->clearMotionDiscontinuity();
	}
	for (DrawModule **dm = modules; *dm; ++dm)
		(*dm)->smoothMotionApply(step.alpha);
}

static Bool smoothOnPool( Drawable *draw )
{
	if (draw->friend_isModelDirty())
		return FALSE;
	DrawModule **modules = draw->getDrawModules();
	for (DrawModule **dm = modules; dm != NULL && *dm; ++dm)
		if (!(*dm)->smoothMotionOnPool())
			return FALSE;
	return TRUE;
}

static Bool smoothApplyStep( Drawable *draw, void *userData )
{
	if (!smoothOnPool( draw ))
		return FALSE;
	smoothApplyTo( draw, userData );
	return TRUE;
}

/// (G266) after the tick's capture: whether a picture has anything to blend on it, or to put back
static Bool smoothMoves( Drawable *draw )
{
	DrawModule **modules = draw->getDrawModules();
	for (DrawModule **dm = modules; dm != NULL && *dm; ++dm)
		if ((*dm)->smoothMotionMoves())
			return TRUE;
	return FALSE;
}

/* (G298) Without the flush of its conditions that getDrawModules makes: a tick may have run beside the picture and set some, and a
	 model made for them would take the blend for its place.  Each model's own transform and nothing else, so on any thread. */
static void smoothRestoreOf( Drawable *draw, void *userData )
{
	DrawModule **modules = draw->getDrawModulesNonDirty();
	for (DrawModule **dm = modules; dm != NULL && *dm; ++dm)
		(*dm)->smoothMotionRestore();
}

static Bool smoothRestoreStep( Drawable *draw, void *userData )
{
	smoothRestoreOf( draw, userData );
	return TRUE;
}

/// (G298) the next picture of the same pass, a tick running beside it: the models alone, a beam stays where the pass's first put it
static Bool smoothAgainStep( Drawable *draw, void *userData )
{
	const SmoothStep &step = *(const SmoothStep *)userData;
	DrawModule **modules = draw->getDrawModulesNonDirty();
	for (DrawModule **dm = modules; dm != NULL && *dm; ++dm)
		if ((*dm)->smoothMotionOnPool())
			(*dm)->smoothMotionApply(step.alpha);
	return TRUE;
}

static void smoothAgainOf( Drawable *draw, void *userData )
{
	smoothAgainStep( draw, userData );
}

/* (G298, 2026-12-22) The blend ran from the moment a tick was due, and the tick's result was there 8 to 16 ms after that late in a
	 big match.  Until then there was nothing to blend towards: the models stood still for two pictures of six, and in the next they
	 were a third of a tick further on.  Thirty times a second.  Now the blend is as far behind as the results come late, so that it
	 is under way still when the next one is there; and it goes on in the pictures beside the tick, which had to be without one as long
	 as a tick asked the models themselves for their bones (they are asked after it now, ParticleUplinkCannonUpdate::placeOnUpBones).

	 The lag is the longest but one of the last thirty-two ticks' - how long after its due time the last picture without its result
	 was begun - and it moves there slowly, so that nobody sees it move.  A result that is there sooner than the lag finds the blend still
	 on its way to the tick before it: hence the third state of W3DSmoothMotion.h. */
struct BlendLag
{
	enum { TICKS = 32 };
	double lag;							///< milliseconds
	double wanted;
	double late[ TICKS ];
	UnsignedInt ticks;			///< how many are in `late`, all told
	double lateNow;					///< the tick's that is not there yet
	Int64 movedAt;
	Real picturesATick;			///< lately
	UnsignedInt pictures;		///< since the last tick's result
	Bool on;
};
static BlendLag s_blendLag = { 0.0, 0.0, { 0.0 }, 0, 0.0, 0, 0.0f, 0, FALSE };
static Bool s_blendBeside = FALSE;		///< the pictures of this pass may hold a blend beside a tick

/* (G394, 2026-12-23) The menu's one clock.  Three clocks moved the menu: its tour's camera went by the logic's seconds - whole steps, and as
	 much of the next as had gone by when it asked, never more than all of it - the set pieces' animations by the wall clock as the picture's
	 drawing began, and the game's own movers by the first again, asked a little later.  They were a fraction of a millisecond apart, another
	 fraction in every picture, and whenever a step came late the camera stood still for a moment under a scene that went on.  From high up
	 nobody sees that; a camera in the street eight units from a car that does seventy sees nothing else.

	 So there is one: W3D's own, moved on by the time the picture is made for (PictureClock), and drawn towards the logic's seconds, which the
	 scripts' set pieces keep, by never more than a hundredth of its speed (a quarter for a second or two after a picture that took long, as
	 the first ones of a map do: the steps have not made all of that good, and the picture has jumped anyway).  The tour, the
	 animations, what the game moves, its smoke and the gulls all read it, so nothing in the menu's picture moves against anything else. */
struct MenuClock
{
	Bool on;
	UnsignedInt syncAtStart;		///< W3D's clock while the map came in: all of its animations began then
	double seconds;							///< since the map's first step
	double animations;					///< since its animations began
	double fromStart;						///< a test's: the seconds the menu is begun at (900032)
	double hurry;								///< seconds left in which it may catch up fast
};
static MenuClock s_menuClock = { FALSE, 0, 0.0, 0.0, 0.0, 0.0 };

/* (G407, 2026-12-23) The menu's curtain.  The menu opens with a flight down into its city, and its first picture took 400 ms, the next
	 one 90, and a hundred and fifty after them 10 each: whatever is drawn for the first time has its textures, its states and its place on
	 the mesh drawer's shelves made then.  So the first twenty pictures of the menu's map are drawn from places all along that flight and
	 none is shown: the screen stays as the loading left it for about a second longer, the logic waits at its first steps, and then the
	 menu is there and moves evenly from its first picture on.  "900041:1" in a test is without it. */
struct MenuCurtain
{
	Bool due;										///< a map of the menu's has come in and its pictures have not begun
	Int drawn;
	double second;							///< of the tour, for the picture that is being drawn
	Int64 begun;
};
static MenuCurtain s_menuCurtain = { FALSE, 0, 0.0, 0 };
extern Bool TheMenuCurtainDown;		// GameEngine.cpp

/// a picture of the menu's map is begun: is it one of those nobody sees
static Bool menuCurtainStep( void )
{
	const Int UNSEEN = 20;
	const double APART = 2.4;		// seconds of the tour
	if (!s_menuCurtain.due)
		return FALSE;
	if (s_menuCurtain.drawn == 0)
	{
		extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
		if (getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900041, NULL ))
			s_menuCurtain.drawn = UNSEEN;
		s_menuCurtain.begun = Clock_Ticks();
	}
	if (s_menuCurtain.drawn >= UNSEEN)
	{
		if (TheMenuCurtainDown)
			DEBUG_LOG(( "MENU CURTAIN: %d pictures of the tour drawn before the menu is shown, in %.0f ms\n", UNSEEN,
				(double)( Clock_Ticks() - s_menuCurtain.begun ) * 1000.0 / (double)Clock_Ticks_Per_Second() ));
		s_menuCurtain.due = FALSE;
		TheMenuCurtainDown = FALSE;
		return FALSE;
	}
	++s_menuCurtain.drawn;
	s_menuCurtain.second = s_menuCurtain.drawn < UNSEEN ? 1.0 + APART * ( s_menuCurtain.drawn - 1 ) : 0.05;		// the last from where it opens
	TheMenuCurtainDown = TRUE;
	return TRUE;
}

/// TRUE while the menu's pictures are not shown, and the second of the tour this one is drawn for
Bool W3DDisplay_menuUnseen( double *second )
{
	if (!TheMenuCurtainDown)
		return FALSE;
	*second = s_menuCurtain.second;
	return TRUE;
}

/// the menu's clock, for whatever is drawn by it; FALSE: this is not the menu, or its map is not in yet
Bool W3DDisplay_menuClock( double *seconds, double *animations )
{
	if (!s_menuClock.on)
		return FALSE;
	if (seconds != NULL)
		*seconds = s_menuClock.seconds;
	if (animations != NULL)
		*animations = s_menuClock.animations;
	return TRUE;
}

/// the logic's seconds at the moment this picture is made for
static double menuLogicSeconds( void )
{
	double position = 1.0;
	Real msPerTick;
	if (!GameEngine_logicTickPosition( PictureClock::ticks(), &position, &msPerTick ))
		position = 1.0;
	position = position < 0.0 ? 0.0 : ( position > 2.0 ? 2.0 : position );
	return ( (double)TheGameLogic->getFrame() + position ) / (double)LOGICFRAMES_PER_SECOND + s_menuClock.fromStart;
}

/// `ms` went by since the last picture: how many the menu's clock moves on for them
static double menuClockStep( double ms )
{
	if (!s_menuClock.on)
	{
		s_menuClock.on = TRUE;
		s_menuClock.fromStart = 0.0;
		extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
		std::vector<UnsignedInt> values;
		if (getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900032, &values ) && !values.empty())
		{
			s_menuClock.fromStart = (double)values.back();
			ms += s_menuClock.fromStart * 1000.0;
		}
		s_menuClock.seconds = menuLogicSeconds();
		s_menuClock.hurry = 3.0;
		DEBUG_LOG(( "MENU CLOCK: one for the tour, the animations and all that moves; begun %.3f s after the map's first step\n", s_menuClock.seconds ));
		return ms;
	}
	const double now = s_menuClock.seconds + ms * 0.001, behind = menuLogicSeconds() - now;
	const double A_JUMP = 1.0, A_LONG_PICTURE = 50.0;		// seconds; milliseconds
	if (ms > A_LONG_PICTURE && s_menuClock.hurry < 1.5)
		s_menuClock.hurry = 1.5;
	const Bool hurries = s_menuClock.hurry > 0.0;
	s_menuClock.hurry -= ms * 0.001;
	if (behind < -A_JUMP)
	{	// the steps began again from nought, or stood still for long: what is drawn goes on
		s_menuClock.seconds = now + behind;
		return ms;
	}
	if (behind > A_JUMP)
		ms += behind * 1000.0;
	else
	{
		const double most = hurries ? 0.25 : 0.01, share = behind * ( hurries ? 4.0 : 0.5 );
		ms *= 1.0 + ( share > most ? most : ( share < -most ? -most : share ) );
	}
	s_menuClock.seconds += ms * 0.001;
	return ms;
}

/// (G394) the menu's movers go by its clock, and lag behind the steps as a match's do (G298): enough that none is late for them
static Bool menuBlends( Bool video )
{
	return TheSmoothMotionActive && !video && s_menuClock.on && TheGameLogic->isInShellGame() && (TheDrawingAsBefore & DRAWING_AS_BEFORE_EVEN) == 0;
}

/// a picture is begun: counts them, and whether the blend may go so far behind that no tick is late for it
static Bool blendMayLag( Bool newTick, Bool video )
{
	BlendLag &lag = s_blendLag;
	if (newTick)
	{
		lag.picturesATick += ( (Real)lag.pictures - lag.picturesATick ) * 0.125f;
		lag.pictures = 0;
	}
	++lag.pictures;
	Bool may = TheSmoothMotionActive && !video && (TheDrawingAsBefore & DRAWING_AS_BEFORE_EVEN) == 0 && LogicThread::runsBesidePictures()
		&& TheGameLogic->isInGame() && !TheGameLogic->isInShellGame()		// (G521) in a network match too
		&& lag.picturesATick > ( lag.on ? 2.2f : 2.7f );
	if (menuBlends( video ))		// (G394)
		may = lag.picturesATick > ( lag.on ? 1.05f : 1.2f );
	// a camera that follows somebody moves with him, and stands still beside a tick
	for (View *view = may ? TheDisplay->getFirstView() : NULL; view != NULL; view = TheDisplay->getNextView( view ))
		if (view->getCameraLock() != INVALID_ID || view->getCameraLockDrawable() != NULL)
			may = FALSE;
	if (!may)
	{
		lag.lag = lag.wanted = lag.lateNow = 0.0;
		lag.ticks = 0;
		lag.movedAt = 0;
	}
	lag.on = may;
	return may;
}

/// where between the ticks this picture is: 1 the last one's state, 0 the one's before it, -1 the one's before that
static Real blendPosition( Bool newTick )
{
	double position;
	Real msPerTick;
	const Int64 at = PictureClock::ticks();
	if (!GameEngine_logicTickPosition( at, &position, &msPerTick ))
		return 1.0f;
	if (s_menuClock.on && TheGameLogic->isInShellGame())		// (G394)
		position = ( s_menuClock.seconds - s_menuClock.fromStart ) * (double)LOGICFRAMES_PER_SECOND - (double)TheGameLogic->getFrame();
	BlendLag &lag = s_blendLag;
	if (newTick)
	{
		lag.late[ lag.ticks++ % BlendLag::TICKS ] = lag.lateNow;
		lag.lateNow = 0.0;
		// the longest but one: a single tick that took twice as long shows once, and nobody waits a second for the like of it
		const UnsignedInt known = lag.ticks < BlendLag::TICKS ? lag.ticks : (UnsignedInt)BlendLag::TICKS;
		double longest = 0.0, next = 0.0;
		for (UnsignedInt i = 0; i < known; ++i)
		{
			if (lag.late[ i ] >= longest)
			{
				next = longest;
				longest = lag.late[ i ];
			}
			else if (lag.late[ i ] > next)
				next = lag.late[ i ];
		}
		lag.wanted = known > 4 ? next : longest;
		const double A_LITTLE_MORE = 0.25, AT_MOST = 0.8;		// of a millisecond, of a tick
		lag.wanted = MIN( lag.wanted + A_LITTLE_MORE, AT_MOST * (double)msPerTick );
	}
	else if (position > 1.0)
		lag.lateNow = MIN( ( position - 1.0 ) * (double)msPerTick, (double)msPerTick );
	const double UP = 0.12, DOWN = 0.02;		// for each millisecond that goes by
	const double since = lag.movedAt == 0 ? 0.0 : (double)( at - lag.movedAt ) * 1000.0 / (double)Clock_Ticks_Per_Second();
	lag.movedAt = at;
	const double way = lag.wanted - lag.lag;
	lag.lag += way > 0.0 ? MIN( way, UP * since ) : MAX( way, -DOWN * since );
	const double blend = position - lag.lag / (double)msPerTick;
	return (Real)( blend < -1.0 ? -1.0 : ( blend > 1.0 ? 1.0 : blend ) );
}

/// (G297) for a test run's figures: the moment of the game the models are shown at
static void noteShownMoment( void )
{
	const double tickMs = 1000.0 / (double)LOGICFRAMES_PER_SECOND;
	PictureClock::noteModels( ( (double)TheGameClient->getFrame() - 1.0 + (double)TheSmoothMotionAlpha ) * tickMs, s_blendLag.lag );
}

static void smoothMotionBegin()
{
	// on a display faster than the logic, unless -nosmoothmotion says no, at every -logicthread setting;
	// -recordfps's pictures between two logic frames always blend, from the frame before the first so that
	// one is captured
	const Bool video = GameEngine_videoBlends();
	TheSmoothMotionActive = !TheGlobalData->m_headless
		&& ((TheGlobalData->m_smoothMotion && (TheGlobalData->m_smoothMotionAnyDisplay || displayOutpacesLogic()))
			|| video);
	TheSmoothMotionAlpha = TheSmoothMotionActive ? GameEngine_logicTickFraction() : 1.0f;
	static UnsignedInt s_resultSeen = 0xFFFFFFFFu;
	const Bool newResult = TheGameClient->getFrame() != s_resultSeen;		// (G298)
	s_resultSeen = TheGameClient->getFrame();
	s_blendBeside = blendMayLag( newResult, video );
	if (s_blendBeside)
		TheSmoothMotionAlpha = blendPosition( newResult );
	noteShownMoment();
	/* (G290) The pacer counts whole milliseconds, the blend finer ones: every twentieth tick was due by the one and a hair short of its
		 whole length by the other.  A picture with a blend in it cannot have a tick beside it, so the tick ran behind the picture with
		 nothing drawn meanwhile: fifteen times in ten seconds a picture took 18 to 20 ms instead of 7.  Such a picture shows the end of
		 the tick; nothing is further than a tenth of a tick's way from where the blend would have put it. */
	const Real AS_GOOD_AS_WHOLE = 0.9f;
	if (!video && !s_blendBeside && TheSmoothMotionAlpha > AS_GOOD_AS_WHOLE && LogicThread::isTickPlanned() && (TheDrawingAsBefore & DRAWING_AS_BEFORE_DUE) == 0)
		TheSmoothMotionAlpha = 1.0f;
	// A picture a whole tick or more behind the battle shows every model at its logic transform, so it
	// captures and blends nothing, and a game that has fallen behind pays nothing for the blend.  The next
	// picture under a tick captures, late in its tick if need be (the transforms are still that tick's),
	// and a capture after a tick it missed snaps.  -recordfps pictures never skip: a frame's last one has
	// an alpha of 1, and the frame before the first blended one has to be captured.
	s_smoothBehind = TheSmoothMotionAlpha >= 1.0f && !video && !s_blendBeside;		// (G298) every tick is captured: the next is blended with it
	static const Bool stats = getenv("ZH_SMOOTH_MOTION_STATS") != NULL;
	s_pacingNoted = stats && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() && !TheGameLogic->isGamePaused();
	s_pacingFrame = TheGameClient->getFrame();
	if (s_pacingNoted)
		notePacing(s_pacingFrame);
	if (!TheSmoothMotionActive || s_smoothBehind)
		return;
	const UnsignedInt frame = TheGameClient->getFrame();
	if (frame == s_smoothPositionFrame)
		return;
	const Int64 passStart = Clock_Ticks();
	s_smoothPositionFrame = frame;
	SmoothMotion_Counting() = stats;
	SmoothStep step = { frame, TRUE, 0.0f };
	/* (G266) Nobody asks where a drawable stood a tick ago but the camera for the one it is locked to (W3DView::update), and the
		 figures of a test: that one alone is written down, not all nine thousand of a big match.  A lock just made has no tick
		 before it, so its first tick is not eased. */
	if (stats)
		TheGameClient->stepDrawables( smoothPositionStep, smoothApplyTo, &step );		// (G190)
	else
		for (View *view = TheDisplay->getFirstView(); view != NULL; view = TheDisplay->getNextView( view ))
		{
			if (view->getCameraLockDrawable() != NULL)
				view->getCameraLockDrawable()->smoothMotionCapturePosition( frame );
			const Object *locked = view->getCameraLock() != INVALID_ID ? TheGameLogic->findObjectByID( view->getCameraLock() ) : NULL;
			if (locked != NULL && locked->getDrawable() != NULL)
				locked->getDrawable()->smoothMotionCapturePosition( frame );
		}
	s_smoothPassTicks += Clock_Ticks() - passStart;
}

/// (G301) FALSE: all of them.  With one view on the map only; a film in the radar's window shows other parts of it
static Bool nearViewDrawables( GameClient::DrawableSlots &slots )
{
	View *view = TheDisplay->getFirstView();
	if (view == NULL || TheDisplay->getNextView( view ) != NULL || (TheDrawingAsBefore & DRAWING_AS_BEFORE_PLACES) != 0 || GameEngine_videoBlends()
			|| TheObserverCamera.getDrawnPaneCount() > 1)
		return FALSE;
	const Real MARGIN = 400.0f;		// what throws a shadow into the picture, and a fast scroll's way in a tick or two
	Region3D region;
	static_cast<W3DView *>( view )->takeViewRegion( region );
	region.lo.x -= MARGIN;
	region.lo.y -= MARGIN;
	region.hi.x += MARGIN;
	region.hi.y += MARGIN;
	return TheGameClient->findDrawablesOver( region, slots );
}

/* (G302) The capture on its own, ahead of what is recorded to be drawn over the models (takeReadsForRender).  The building under the
	 cursor is placed after this, and is marked: it has no blend. */
static void smoothCaptureOf( Drawable *draw, void *userData )
{
	const SmoothStep &step = *(const SmoothStep *)userData;
	const Bool marked = draw->isMotionDiscontinuous();
	DrawModule **modules = draw->getDrawModules();
	for (DrawModule **dm = modules; dm != NULL && *dm; ++dm)
		(*dm)->smoothMotionCapture(step.frame, marked);
	draw->clearMotionDiscontinuity();
}

static Bool smoothCaptureStep( Drawable *draw, void *userData )
{
	if (draw->friend_isModelDirty())
		return FALSE;
	smoothCaptureOf( draw, userData );
	return TRUE;
}

static void smoothMotionTake()
{
	static const Bool walked = getenv("ZH_SMOOTH_MOTION_STATS") != NULL || getenv("ZH_R1_LEAK") != NULL;		// smoothMotionApply's own walk
	const UnsignedInt frame = TheGameClient->getFrame();
	if (!TheSmoothMotionActive || s_smoothBehind || walked || frame == s_smoothModelFrame)
		return;
	const Int64 passStart = Clock_Ticks();
	s_smoothModelFrame = frame;
	SmoothStep step = { frame, TRUE, 1.0f };
	/* (G301) Of those alone that are in the view or near it, as nobody sees the others move.  One that comes near has its first tick
		 there without a blend, well outside the picture; after a leap of the camera it is one tick in the picture. */
	static GameClient::DrawableSlots s_near;
	if (!nearViewDrawables( s_near ) || !TheGameClient->stepDrawablesOf( s_near, smoothCaptureStep, smoothCaptureOf, &step, smoothMoves, &s_smoothMoving ))
		TheGameClient->stepDrawables( smoothCaptureStep, smoothCaptureOf, &step, smoothMoves, &s_smoothMoving );		// (G190)
	s_smoothPassTicks += Clock_Ticks() - passStart;
}

static void smoothMotionApply()
{
	if (!TheSmoothMotionActive)
		return;
	++s_smoothPasses;
	if (s_smoothBehind)
		return;
	const Int64 passStart = Clock_Ticks();
	const UnsignedInt frame = TheGameClient->getFrame();
	const Bool newTick = frame != s_smoothModelFrame;
	s_smoothModelFrame = frame;
	static const Bool walked = getenv("ZH_SMOOTH_MOTION_STATS") != NULL || getenv("ZH_R1_LEAK") != NULL;
	if (!walked)
	{
		SmoothStep step = { frame, newTick, TheSmoothMotionAlpha };
		// (G266) every drawable once a tick, which says which ones move; the tick's other pictures go to those alone
		if (newTick || (TheDrawingAsBefore & DRAWING_AS_BEFORE_MOTION) != 0		// (G302) a new tick is taken already (smoothMotionTake)
				|| !TheGameClient->stepDrawablesOf( s_smoothMoving, smoothApplyStep, smoothApplyTo, &step ))
			TheGameClient->stepDrawables( smoothApplyStep, smoothApplyTo, &step, smoothMoves, &s_smoothMoving );		// (G190)
	}
	else
		s_smoothMoving.turn = 0;
	for (Drawable *draw = walked ? TheGameClient->firstDrawable() : NULL; draw != NULL; draw = draw->getNextDrawable())
	{
		DrawModule **modules = draw->getDrawModules();
		if (modules == NULL)
			continue;
		if (newTick)
		{
			const Bool marked = draw->isMotionDiscontinuous();
			for (DrawModule **dm = modules; *dm; ++dm)
				(*dm)->smoothMotionCapture(frame, marked);
			draw->clearMotionDiscontinuity();
			// The armed control of R1's proof, and nothing else: ZH_R1_LEAK=1 writes the blended position back
			// into the Object - exactly what smooth motion must never do - so a run with it has to end on a
			// different CRC than one without.  Never set outside that test.
			static const Bool leak = getenv("ZH_R1_LEAK") != NULL;
			Coord3D shown;
			if (leak && draw->getObject() != NULL && draw->getSmoothMotionPosition(0.5f, &shown))
				draw->getObject()->setPosition(&shown);
		}
		for (DrawModule **dm = modules; *dm; ++dm)
			(*dm)->smoothMotionApply(TheSmoothMotionAlpha);
		// With ZH_SMOOTH_MOTION_STATS, how far an aircraft's logic position - where its exhaust and its health
		// bar are, which stay on the ticks - leads the place it is drawn (a question about fast units).
		static const Bool stats = getenv("ZH_SMOOTH_MOTION_STATS") != NULL;
		Coord3D shown;
		if (stats && draw->getObject() != NULL && draw->getObject()->isKindOf(KINDOF_AIRCRAFT)
			&& draw->getSmoothMotionPosition(TheSmoothMotionAlpha, &shown))
		{
			const Coord3D *logic = draw->getPosition();
			const Real dx = logic->x - shown.x, dy = logic->y - shown.y, dz = logic->z - shown.z;
			const Real lead = sqrtf(dx * dx + dy * dy + dz * dz);
			s_aircraftLeadSum += lead;
			++s_aircraftLeadCount;
			if (lead > s_aircraftLeadMax)
				s_aircraftLeadMax = lead;
			const Real radius = draw->getObject()->getGeometryInfo().getBoundingSphereRadius();
			if (radius > s_aircraftRadiusMax)
				s_aircraftRadiusMax = radius;
		}
	}
	s_smoothApplied = TRUE;
	TheSmoothMotionShown = true;
	s_smoothPassTicks += Clock_Ticks() - passStart;
}

/* Phase 4's picture drawn again beside the tick.  Only a pass with no blend held hands its tick over, so
	 this picture, like the pass's first, is a whole tick behind and shows the logic transforms; it touches
	 no drawable and no logic, and is only counted, for the cost and pacing figures. */
static void smoothMotionDrawAgain()
{
	DEBUG_ASSERTCRASH(!s_smoothApplied || s_blendBeside, ("smooth motion: a blend held beside a tick"));
	++s_blendLag.pictures;
	if (s_blendBeside && s_smoothApplied)
	{	// (G298) the models go on
		TheSmoothMotionAlpha = blendPosition( FALSE );
		SmoothStep step = { TheGameClient->getFrame(), FALSE, TheSmoothMotionAlpha };
		TheGameClient->stepDrawablesOf( s_smoothMoving, smoothAgainStep, smoothAgainOf, &step );
	}
	noteShownMoment();
	if (s_pacingNoted)
		notePacing(s_pacingFrame);
	if (TheSmoothMotionActive)
		++s_smoothPasses;
}

static void smoothMotionRestore()
{
	if (!s_smoothApplied)
		return;
	s_smoothApplied = FALSE;
	TheSmoothMotionShown = false;
	const Int64 passStart = Clock_Ticks();
	if ((TheDrawingAsBefore & DRAWING_AS_BEFORE_MOTION) != 0 || !TheGameClient->stepDrawablesOf( s_smoothMoving, smoothRestoreStep, smoothRestoreOf, NULL ))		// (G266)
		TheGameClient->stepDrawables( smoothRestoreStep, smoothRestoreOf, NULL );		// (G190)
	s_smoothPassTicks += Clock_Ticks() - passStart;
}

static Real w3dElapsedMS( const Int64 &from, const Int64 &to )
{
	Int64 freq;
	freq = Clock_Ticks_Per_Second();
	if( freq < 1 )
		return 0.0f;
	return (Real)((double)(to - from) * 1000.0 / (double)freq);
}
#endif

/* (G296) The first picture after a tick had all of the client's work of it: every drawable's step, the views', the particles', and what
	 the scene makes new of all that; 10 ms late in a big match, where the pictures around it took 5.  The particles have theirs one
	 picture later now, when four or more come to a tick: they see the same models and the same game there (no tick starts before a
	 pass's update of the particles), and a puff of smoke moves on 5 ms later than it did.  One that is owed when the next tick's result
	 is there already is not put off again. */
static Bool particlesStepNow( void )
{
	static UnsignedInt s_seen = ~0u, s_passes = 0, s_passesATick = 0;
	static Bool s_owed = FALSE;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame == s_seen)
	{
		++s_passes;
		s_owed = FALSE;
		return TRUE;
	}
	s_passesATick = s_passes;
	s_passes = 1;
	s_seen = frame;
	const Bool later = !s_owed && s_passesATick >= 3 && s_blendBeside && (TheDrawingAsBefore & DRAWING_AS_BEFORE_SPREAD) == 0;
	s_owed = later;
	return !later;
}

/* (G299) W3D's clock in a match, see W3DDisplay::draw. */
static Int64 s_fineClockAt = 0;						///< PictureClock::ticks (in the menu Clock_Ticks) up to which W3D's clock has come
static double s_fineClockCarryMs = 0.0;		///< and the part of a millisecond it is short of that
static Bool s_matchClock = FALSE;

static Bool matchClockRuns( void )
{
	if (!s_blendLag.on || GameEngine_videoPictures() != 1 || (TheDrawingAsBefore & DRAWING_AS_BEFORE_POSED) != 0)
		return FALSE;
	double position;
	Real msPerTick;
	return GameEngine_logicTickPosition( PictureClock::ticks(), &position, &msPerTick ) && position < 2.0;
}

/// a picture drawn again beside a tick: the whole milliseconds W3D's clock moves on for it
static UnsignedInt matchClockStep( void )
{
	const Int64 at = PictureClock::ticks();
	double ms = s_fineClockCarryMs + (double)( at - s_fineClockAt ) * 1000.0 / (double)Clock_Ticks_Per_Second();
	s_fineClockAt = at;
	const double MOST_MS = 60.0;
	ms = ms < 0.0 ? 0.0 : ( ms > MOST_MS ? MOST_MS : ms );
	const UnsignedInt whole = (UnsignedInt)ms;
	s_fineClockCarryMs = ms - (double)whole;
	WW3D::Set_Sync_Fraction( (float)s_fineClockCarryMs, true );
	return whole;
}

/// for the views: W3D's clock moving says nothing of a new step of the client then
Bool W3DDisplay_clockRunsBetweenTicks( void )
{
	return s_matchClock || ( s_menuClock.on && s_blendLag.on );		// (G394)
}

/* (G394) "900035:N" in a test of the menu: N of its pictures written down, one line each in the log when the last is drawn - when it was seen, the
	 clock it was made for, the camera, and where some of what moves stood in it.  From those the way everything takes over the screen can be
	 looked at picture by picture, and a jerk is a number. */
#ifdef DEBUG_LOGGING
struct MenuTraced { double seen, seconds, animations; Real camera[ 12 ], lens[ 2 ], movers[ 5 ][ 3 ]; };
static void menuTrace( CameraClass *camera )
{
	static Int s_left = -1;
	static std::vector<MenuTraced> s_traced;
	extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
	if (s_left < 0)
	{
		std::vector<UnsignedInt> values;
		s_left = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900035, &values ) && !values.empty() ? (Int)values.back() : 0;
		s_traced.reserve( s_left );
	}
	if (s_left == 0 || !s_menuClock.on || camera == NULL)
		return;
	static const struct { const char *thing, *bone; } MOVERS[ 5 ] = {
		{ "SMPCHASE", "COP2" }, { "SMSPLANE3", "PLANE" }, { "SMPCHASE", "RED" }, { "SMPWALK", "S0A" }, { NULL, NULL } };
	static DrawableID s_ids[ 5 ] = { INVALID_DRAWABLE_ID, INVALID_DRAWABLE_ID, INVALID_DRAWABLE_ID, INVALID_DRAWABLE_ID, INVALID_DRAWABLE_ID };
	MenuTraced t;
	memset( &t, 0, sizeof( t ) );
	t.seen = (double)Clock_Ticks() * 1000.0 / (double)Clock_Ticks_Per_Second();
	t.seconds = s_menuClock.seconds;
	t.animations = s_menuClock.animations;
	const Matrix3D &view = camera->Get_Transform();
	for (Int row = 0; row < 3; ++row)
		for (Int column = 0; column < 4; ++column)
			t.camera[ row * 4 + column ] = view[ row ][ column ];
	Vector2 lo, hi;
	camera->Get_View_Plane( lo, hi );
	t.lens[ 0 ] = hi.X;
	t.lens[ 1 ] = hi.Y;
	for (Int m = 0; m < 5; ++m)
	{
		Drawable *draw = s_ids[ m ] != INVALID_DRAWABLE_ID ? TheGameClient->findDrawableByID( s_ids[ m ] ) : NULL;
		if (draw == NULL)
			for (Drawable *d = TheGameClient->firstDrawable(); d != NULL && draw == NULL; d = d->getNextDrawable())
			{
				if (MOVERS[ m ].thing != NULL ? d->getTemplate()->getName().compareNoCase( MOVERS[ m ].thing ) == 0
						: ( d->getObject() != NULL && d->getObject()->getPhysics() != NULL && d->getObject()->getPhysics()->getVelocityMagnitude() > 0.3f ))
					draw = d;		// (the last one: whatever of the game's own is on its way)
			}
		if (draw == NULL)
			continue;
		if (s_ids[ m ] != draw->getID())
			DEBUG_LOG(( "MENU PICTURES: %d follows '%s'\n", m, draw->getTemplate()->getName().str() ));
		s_ids[ m ] = draw->getID();
		Matrix3D bone( 1 );
		Vector3 at( draw->getPosition()->x, draw->getPosition()->y, draw->getPosition()->z );
		if (MOVERS[ m ].bone != NULL && draw->getCurrentWorldspaceClientBonePositions( MOVERS[ m ].bone, bone ))
			at = bone.Get_Translation();
		else
		{	// where its model is drawn
			Coord3D shown = *draw->getPosition();
			draw->movePlaceWithModel( &shown );
			at.Set( shown.x, shown.y, shown.z );
		}
		t.movers[ m ][ 0 ] = at.X;
		t.movers[ m ][ 1 ] = at.Y;
		t.movers[ m ][ 2 ] = at.Z;
	}
	s_traced.push_back( t );
	if ((Int)s_traced.size() < s_left)
		return;
	for (size_t i = 0; i < s_traced.size(); ++i)
	{
		const MenuTraced &p = s_traced[ i ];
		DEBUG_LOG(( "MENU PICTURE %d seen %.4f clock %.6f %.6f camera %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f %.4f lens %.5f %.5f at %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f | %.3f %.3f %.3f\n",
			(Int)i, p.seen - s_traced[ 0 ].seen, p.seconds, p.animations, p.camera[ 0 ], p.camera[ 1 ], p.camera[ 2 ], p.camera[ 3 ], p.camera[ 4 ], p.camera[ 5 ],
			p.camera[ 6 ], p.camera[ 7 ], p.camera[ 8 ], p.camera[ 9 ], p.camera[ 10 ], p.camera[ 11 ], p.lens[ 0 ], p.lens[ 1 ],
			p.movers[ 0 ][ 0 ], p.movers[ 0 ][ 1 ], p.movers[ 0 ][ 2 ], p.movers[ 1 ][ 0 ], p.movers[ 1 ][ 1 ], p.movers[ 1 ][ 2 ],
			p.movers[ 2 ][ 0 ], p.movers[ 2 ][ 1 ], p.movers[ 2 ][ 2 ], p.movers[ 3 ][ 0 ], p.movers[ 3 ][ 1 ], p.movers[ 3 ][ 2 ],
			p.movers[ 4 ][ 0 ], p.movers[ 4 ][ 1 ], p.movers[ 4 ][ 2 ] ));
	}
	DEBUG_LOG(( "MENU PICTURES: %d written down\n", (Int)s_traced.size() ));
	s_traced.clear();
	s_left = 0;
}
#endif

/* Whether this pass draws a picture.  TiVO's fast forward through a replay draws one logic frame a
	 second of game time. */
static Bool rendersThisPass( void )
{
#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)
	return (TheGameLogic->getFrame() % LOGICFRAMES_PER_SECOND == 1) || ( ! ( !TheGameLogic->isGamePaused() && TheGlobalData->m_TiVOFastMode) );
#else
	return (TheGameLogic->getFrame() % LOGICFRAMES_PER_SECOND == 1) || ( ! (!TheGameLogic->isGamePaused() && TheGlobalData->m_TiVOFastMode && TheGameLogic->isInReplayGame()) );
#endif
}

/* LOGIC-THREAD.md phase 3.  The sync point of the render: everything the render below reads of logic
	 is taken here, before the overlap window opens, and the render reads only these.  The logic frame,
	 the overlays that ask objects what to show, recorded for the render to replay, the particles'
	 stealth fades and fields, the toppling trees, and the strings the last pass's overlays freed, now
	 that nothing recorded draws them.  The scene's own reads of an object were taken by
	 GameClient::update's drawable walk (Drawable::getObjectForDraw) and the radar's blips by its update. */
extern void W3DControlBar_takeReadsForRender( void );

/* 2026-12-03: the steps of a slow picture (GameEngine.cpp's GameEngine_markPass, logging only) */
#ifdef DEBUG_LOGGING
extern void GameEngine_markPass( const char *what );
#define PICTURE_MARK( what ) GameEngine_markPass( what )
#else
#define PICTURE_MARK( what )
#endif

/* (G427) The particles take their step once a tick, and late in a big match it is a millisecond of that picture.  What is recorded meanwhile -
	 the icons and bars over the units, the interface's marks over the world - reads the game and writes its own lists, and the particles read
	 the same game and write themselves: the two go side by side, the step on the second hand with its helpers.  It begins once the models'
	 conditions have been flushed, which starts and ends systems, and is over before a falling tree may, and before any model is moved to
	 where it is drawn. */
static void particlesTask( void * )
{
	TheParticleSystemManager->update();
}

static void takeReadsForRender( Bool renders, Bool particlesBeside )
{
	TheDisplay->freeDeferred();
	PICTURE_MARK( "reads: deferred frees" );
	TheGameLogic->takeFrameForDraw();
	PICTURE_MARK( "reads: logic frame" );
	// step 3b: what the tick handed over at the window's opening writes beside the render, the client's
	// clock, each drawable's look (after the views' update eased its fades) and the players the control
	// bar's painters ask
	TheGameClient->takeFrameForDraw();
	PICTURE_MARK( "reads: client frame" );
	// G40 (mm47): the map's "shimmer" boxes (MMScenery.txt) set their structures' look here, where the drawables are
	// the main thread's, so the looks taken just below carry it
	mmSceneryShimmerTake();
	// each drawable's conditions flushed and its look taken (G102: on the job pool, GameClient::takeLooksForDraw)
	TheGameClient->takeLooksForDraw();
	PICTURE_MARK( "reads: drawables" );
	smoothMotionTake();		// (G302) the models have their last tick's places now; the marks over them ask where they are shown
	const UnsignedInt particles = particlesBeside ? SideJobs::start( particlesTask, NULL, SideJobs::SECOND_HAND, "particles" ) : 0;		// (G427)
	W3DControlBar_takeReadsForRender();
	PICTURE_MARK( "reads: command bar" );
	if( !renders || TheGlobalData->m_breakTheMovie || TheGlobalData->m_disableRender )
		return;
	for( View *view = TheDisplay->getFirstView(); view; view = TheDisplay->getNextView( view ) )
		static_cast<W3DView *>( view )->recordPostDraw();
	PICTURE_MARK( "reads: post draw" );
	TheInGameUI->recordDraw();
	PICTURE_MARK( "reads: interface" );
	TheTerrainRenderObject->takeWaypointsForRender();
	PICTURE_MARK( "reads: waypoints" );
	// never the load screen's: no tick runs beside it, and with the shroud off nothing wipes what it would
	// read before the partition's first update
	if( !TheGlobalData->m_loadScreenRender )
		TheTerrainRenderObject->takePropShroudForRender();
	PICTURE_MARK( "reads: prop shroud" );
	if( particles != 0 )
	{
		SideJobs::waitFor( particles );
		PICTURE_MARK( "reads: particles' step" );
	}
	TheTerrainRenderObject->stepTrees();	// before the particles: a falling tree's FX makes systems
	PICTURE_MARK( "reads: trees" );
#if ZH_MODERN_WATER
	if (TheWaterRenderObj) TheWaterRenderObj->takeReadsForRender();
	PICTURE_MARK( "reads: water" );
#endif
	static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->takeReadsForRender();
	PICTURE_MARK( "reads: particles" );
}

/** (Multi-Core 22) The scene's render forks to the helpers a dozen times a picture - the particles, the
	* poses, the shadows, the skins, the instanced groups, the billboards - and the gaps between those forks
	* are longer than the helpers spin for, so each fork used to start by waking sleeping threads.  From the
	* particle update to the end of the views the spinning helpers stay awake (JobSystem::beginBurst); the
	* guard ends the burst on every way out of a pass, the early ones included.  Timing only. */
extern void W3DScene_beginPictureLighting( void );		// (Multi-Core 25) W3DScene.cpp

struct RenderBurst
{
	Bool m_on;
	RenderBurst() : m_on( FALSE ) {}
	~RenderBurst() { end(); }
	void begin( void ) { if( !m_on ) { JobSystem::beginBurst(); m_on = TRUE; } }
	void end( void ) { if( m_on ) { JobSystem::endBurst(); m_on = FALSE; } }
};

extern Bool InGameUI_replayPreparing( Real *progress );		// InGameUI.cpp
extern Bool InGameUI_replayAboutToPrepare( void );		// InGameUI.cpp

/** 2026-11-23: the render scale (Options > Display > Supersampling), pushed in before every
	* picture so a change on the options screen shows on the next one.  Held at 100% while a replay is
	* run through for its rewind points and checked: those pictures are drawn one in thirty behind
	* the loading screen, and the run-through is not to be slowed for them.  The scale comes back on
	* the picture after it ends.  Only a match's or a replay's battlefield is drawn bigger: the menus'
	* backdrop and a map's loading screen draw their interface into the scene's target (no view ends
	* the scene before it), and filtered down from a scale that is no whole number the letters would
	* soften.  Every change of the scale asked for and of the scale the last picture was drawn at goes
	* in the log, with the frame, which is how a test sees both. */
static void pushRenderScale( void )
{
	const Bool preparing = InGameUI_replayPreparing( NULL ) || InGameUI_replayAboutToPrepare();
	const Bool battlefield = TheGameLogic != NULL && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame()
		&& !TheGameLogic->isLoadingMap() && !TheGlobalData->m_loadScreenRender;
	Int wanted = TheGlobalData->m_renderScale > 100 ? TheGlobalData->m_renderScale : 100;
	{
		// (G232) test runs only: ZH_REPLAY_AUTOTEST "54:P" draws the battlefield at P percent, whatever the option says
		static Int s_testScale = -1;
		if( s_testScale < 0 )
		{
			extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
			std::vector< UnsignedInt > values;
			s_testScale = GameLogic_autoTestCode( 54, &values ) && !values.empty() ? (Int)values.back() : 0;
		}
		if( s_testScale >= 100 && s_testScale <= 200 )
			wanted = s_testScale;
	}
	const Int asked = ( preparing || !battlefield ) ? 100 : wanted;
	/* (G304-G306) "900013:SB" in a replay's test: at most S samples a pixel from 150% on, and with 1 in B the scene brought to the screen step by
		 step, with 2 its depth in every picture ("900013:83" is as before all of it, "900013:40" the new way) */
	static Bool s_sceneWayAsked = FALSE;
	if( !s_sceneWayAsked )
	{
		s_sceneWayAsked = TRUE;
		extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
		std::vector<UnsignedInt> ways;
		if( getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900013, &ways ) && !ways.empty() )
			Direct3D11_Test_Scene_Way( ways.back() / 10, ways.back() % 10 );
	}
	Direct3D11_Set_Render_Scale( (unsigned)asked );
#ifdef DEBUG_LOGGING
	static Int loggedAsked = -1;
	static Int loggedDrawn = -1;
	const Int drawn = (Int)Direct3D11_Render_Scale();
	const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	if( asked != loggedAsked )
	{
		DEBUG_LOG(( "RENDER SCALE: %d%% asked at frame %u (the option says %d%%%s)\n", asked, frame, wanted,
			preparing ? ", held at 100% while the replay is prepared" : !battlefield ? ", no battlefield on the screen" : "" ));
		loggedAsked = asked;
	}
	if( drawn != loggedDrawn )
	{
		DEBUG_LOG(( "RENDER SCALE: pictures drawn at %d%% from frame %u: %s\n", drawn, frame, Direct3D11_Post_Diagnostic() ));
		loggedDrawn = drawn;
	}
#endif
}

/** (G525) One picture outside draw(), for a moment of the start at which nothing calls that yet: paint puts it together, and the window keeps it
	* until the next one.  FALSE where nothing is drawn. */
Bool W3DDisplay_onePicture( void (*paint)( void ) )
{
	if( TheDisplay == NULL || TheGlobalData->m_noRenderDevice || TheGlobalData->m_headless || TheGlobalData->m_disableRender )
		return FALSE;
	pushRenderScale();
	if( WW3D::Begin_Render( true, true, Vector3( 0.0f, 0.0f, 0.0f ), 1.0f ) != WW3D_ERROR_OK )
		return FALSE;
	paint();
	TheDisplay->flushBatch2D();
	WW3D::End_Render();
	return TRUE;
}

void W3DDisplay::draw( void )
{
	USE_PERF_TIMER(W3DDisplay_draw)
	static UnsignedInt syncTime = 0;

	extern RenderWindow ApplicationHWnd;	// WinMain's HWND on Windows
#if defined(_WIN32)	// off Windows a minimised window is C2's to report
	if (ApplicationHWnd && ::IsIconic(ApplicationHWnd)) {
		// A network game keeps its logic running while minimized (Win32GameEngine::update), and
		// the particle update below is the only thing that retires a particle system, so skipping
		// it with the draw stacked up every system the match made in the meantime, all of them to
		// start emitting at once on return (TheSuperHackers #2709 reproduce it with Propaganda
		// Towers).  Same bookkeeping as the lost-device branch below, and the light pulses' with it.
		TheParticleSystemManager->update();
		stepDynamicLights();
		return;
	}
#endif

	// -nodevice: there is no device to begin a scene on.  The load screen asks for a draw of its
	// own while a map loads, so this is reached before the first frame and not only from the loop.
	if (TheGlobalData && TheGlobalData->m_noRenderDevice) {
		return;
	}

	pushRenderScale();

	updateAverageFPS();
	if (TheGlobalData->isDynamicLODEnabled() && TheGameLogic->getShowDynamicLOD())
	{
		DynamicGameLODLevel lod=TheGameLODManager->findDynamicLODLevel(m_averageFPS);
		TheGameLODManager->setDynamicLODLevel(lod);
	}
	else
	{	//if dynamic LOD is turned off, force highest LOD
		TheGameLODManager->setDynamicLODLevel(DYNAMIC_GAME_LOD_VERY_HIGH);
	}

	if (TheGlobalData->m_terrainLOD == TERRAIN_LOD_AUTOMATIC && TheTerrainRenderObject) 
	{
		calculateTerrainLOD();
	}
#ifdef EXTENDED_STATS
AGAIN:
#endif

#ifdef DUMP_PERF_STATS
	if( TheGlobalData->m_dumpPerformanceStatistics )
	{
		TheStatDump.dumpStats( FALSE, TRUE );
		TheWritableGlobalData->m_dumpPerformanceStatistics = FALSE;
	}
  //The <= GAME_REPLAY essentially means, GAME_SINGLE_PLAYER || GAME_LAN || GAME_SKIRMISH || GAME_REPLAY
  else if ( TheGlobalData->m_dumpStatsAtInterval && TheGameLogic->getGameMode() <= GAME_REPLAY )
  {
    Int interval = TheGlobalData->m_statsInterval;
    if ( TheGameLogic->getFrame() > 0 && (TheGameLogic->getFrame() % interval) == 0 )
    {
  	  TheStatDump.dumpStats( TRUE, TRUE );
    	TheInGameUI->message( UnicodeString( u"-stats is running, at interval: %d." ), TheGlobalData->m_statsInterval );
    }
  }




#endif

	// compute debug statistics for display later
	if ( m_debugDisplayCallback == StatDebugDisplay 
#if defined(_DEBUG) || defined(_INTERNAL)
				|| TheGlobalData->m_benchmarkTimer > 0
#endif
			)
	{
		gatherDebugStats();
	}
#ifdef EXTENDED_STATS
	else 
	{
		DX8Wrapper::stats.m_showingStats = false;
	}
#endif

#ifdef SAMPLE_DYNAMIC_LIGHT
	Vector3 loc;
	loc = theDynamicLight->Get_Position();
	loc.X += theLightXOffset;
	if(loc.X>128) theLightXOffset = -theLightXOffset;
	if(loc.X<0) theLightXOffset = -theLightXOffset;
	loc.Y += theLightYOffset;
	if(loc.Y>128) theLightYOffset = -theLightYOffset;
	if(loc.Y<0) theLightYOffset = -theLightYOffset;
	theDynamicLight->Set_Position(loc);
#endif


	/// @todo Make more explicit drawing layers(ground, ground UI, objects, object UI, overlay UI)

	///@todo: Ask Vegas why the LOD optimizer hangs particle system.
 	//
  	// Predictive LOD optimizer optimizes the mesh LOD levels to match 
  	// the given polygon budget
  	//
	//PredictiveLODOptimizerClass::Optimize_LODs( 5000 );

	// Only a scripted frozen-time camera pan may hold us inside the render do-loop
	// below. The "client outran logic" case (lastFrame == getFrame()) must NOT: with
	// rendering decoupled from the logic tick that is the common case, and looping on
	// it kept draw() spinning - message pump dead - until the shell map's camera
	// movement of the moment finished.
	Bool loopForCameraMovement = TheTacticalView->isTimeFrozen() && !TheTacticalView->isCameraMovementFinished()
		&& !TheScriptEngine->isTimeFrozenDebug() && !TheScriptEngine->isTimeFrozenScript()
		&& !TheGameLogic->isGamePaused();

	Bool freezeTime = TheTacticalView->isTimeFrozen() && !TheTacticalView->isCameraMovementFinished();
	freezeTime = freezeTime || TheScriptEngine->isTimeFrozenDebug() || TheScriptEngine->isTimeFrozenScript();
	freezeTime = freezeTime || TheGameLogic->isGamePaused();

	// hack to let client spin fast in network games but still do effects at the same pace. -MDC
	// A -recordfps picture is a step of its own: the clock moves on each picture of a logic frame and
	// stands still on a pane's second draw of one
	static UnsignedInt lastFrame = ~0;
	const UnsignedInt picture = TheGameClient->getFrame() * GameEngine_videoPictures() + GameEngine_videoPicture();
	// (G75b) 2026-12-17: in the menu W3D's clock moves on every picture.  The client's frame is the
	// logic's, so at 240 pictures a second the clock stood still on three pictures of four and moved 17 ms
	// on the fourth: every skeletal animation stepped at 60 Hz under a camera that now moves on every
	// picture, and the airliner's take-off jumped 3 units every fourth picture (the faster it
	// went, the harder its lettering was to read).  A match keeps its freeze and reads its
	// animations exactly as it did; the shell is never in a replay or a save.
	const Bool shellClock = TheGameLogic->isInShellGame() && GameEngine_videoPictures() == 1;
	TheMenuCurvesOn = shellClock && !TheGameLogic->isLoadingMap();		// (G394) menucurves.h
	if (!shellClock)
	{
		s_menuClock.on = FALSE;
		s_menuCurtain.due = TheMenuCurtainDown = FALSE;
	}
	/* (G299) And in a match, as long as the models move on in every picture (G298): a soldier's legs and a rotor stood still in five
		 pictures of six under a body that glided along.  The clock the pictures are made for (G297) moves them, each picture by its own
		 time.  Where the game itself stands still - a tick more than a tick late - so do they, as before. */
	s_matchClock = !shellClock && matchClockRuns();
	if (!shellClock && !s_matchClock && WW3D::Is_Sync_Fraction_On())
		WW3D::Set_Sync_Fraction( 0.0f, false );
	freezeTime = freezeTime || (lastFrame == picture && !shellClock && !s_matchClock);
	lastFrame = picture;

	/// @todo: I'm assuming the first view is our main 3D view.
	W3DView *primaryW3DView=(W3DView *)getFirstView();
	if (!freezeTime && TheScriptEngine->isTimeFast())
	{
		// the scripted camera moves step once a retail frame, as everywhere else
		static UnsignedInt lastCameraRetailFrame = ~0u;
		const UnsignedInt cameraRetailFrame = TheGameClient->getFrame() / LOGICFRAMES_PER_RETAIL_FRAME;
		if (cameraRetailFrame != lastCameraRetailFrame)
		{
			lastCameraRetailFrame = cameraRetailFrame;
			primaryW3DView->updateCameraMovements();  // Update camera motion effects.
		}
		syncTime += TheW3DFrameLengthInMsec;
		return;
	}

	Debug_Statistics::Begin_Statistics();	//reset all counters (polygons, vertices, etc) before drawing

	//update state of all the terrain tracks (fade, remove, etc.)
	/// @todo: Is there a better place to put per-frame updates like this?

	if(TheGlobalData->m_loadScreenRender != TRUE)
	{

		if (TheTerrainTracksRenderObjClassSystem)
			TheTerrainTracksRenderObjClassSystem->update();

		//Shroud data is needed to render all other views, so handle this first.
		if (TheTerrainRenderObject)
		{	
			//update the shroud surface here since it may be needed by reflections
			if (TheTerrainRenderObject->getMap())	//make sure a valid map is loaded into terrain.
			{
				if (TheTerrainRenderObject->getShroud())
				{
					TheTerrainRenderObject->getShroud()->render(primaryW3DView->get3DCamera());
				}
			}
		}
	}

	if (!freezeTime)
	{
		//
		// This is W3D's clock: every skeletal animation, texture flipbook and W3D-driven effect
		// reads its time from it. EA advanced it a constant TheW3DFrameLengthInMsec per rendered
		// frame - the @todo below - which is only the right answer while the renderer is pinned to
		// 30fps. It is not any more, so advance it by the real time that has actually passed and
		// the animations keep their authored speed at whatever frame rate the machine manages.
		//
		static UnsignedInt prevSyncMs = 0;
		const UnsignedInt nowSyncMs = Clock_Milliseconds();
		if (prevSyncMs == 0)
			prevSyncMs = nowSyncMs;

		UnsignedInt deltaMs = nowSyncMs - prevSyncMs;
		prevSyncMs = nowSyncMs;
		// a level load must not fast-forward everything; four retail frames, as it was at 30
		const UnsignedInt MAX_SYNC_STEP_MS = TheW3DFrameLengthInMsec * 4 * LOGICFRAMES_PER_RETAIL_FRAME;
		if (deltaMs > MAX_SYNC_STEP_MS)
			deltaMs = MAX_SYNC_STEP_MS;
		// a cinematic that slowed the game slows the animations with it, or soldiers march on the spot
		const Real missionRate = GameEngine_missionTimeRate();
		if (missionRate < 1.0f)
		{
			static Real slowedMs = 0.0f;
			slowedMs += deltaMs * missionRate;
			deltaMs = (UnsignedInt)slowedMs;
			slowedMs -= deltaMs;
		}
		// a recorded picture is its share of a logic frame however long it took to draw and save, so the
		// clock moves that much too, or the footage plays every animation fast.  Read off the pictures'
		// own clock rather than added up: a 60 Hz frame is not a whole number of milliseconds, and
		// TheW3DFrameLengthInMsec's 16 played the footage 4% slow
		if (videoRecordingFrame())
		{
			static UnsignedInt prevPictureMs = 0;
			const UnsignedInt pictureMs = GameEngine_pictureMilliseconds();
			deltaMs = pictureMs - prevPictureMs;
			if (pictureMs < prevPictureMs || deltaMs > MAX_SYNC_STEP_MS)
				deltaMs = TheW3DFrameLengthInMsec / GameEngine_videoPictures();	// the first recorded picture
			prevPictureMs = pictureMs;
		}

		// (G75b) the menu: the step from the fine clock, the part of a millisecond it leaves carried on and
		// handed to the skeletal animations (WW3D::Set_Sync_Fraction), so each picture's pose is the
		// picture's own time and not the last whole millisecond's
		Int64 &shellPrevTicks = s_fineClockAt;			// (G299) file scope: a picture drawn again beside a tick moves them on
		double &shellCarryMs = s_fineClockCarryMs;
		if (shellClock && TheGameLogic->isLoadingMap())		// (G407)
		{
			s_menuCurtain.due = TRUE;
			s_menuCurtain.drawn = 0;
			TheMenuCurtainDown = FALSE;
		}
		if (shellClock && ( TheGameLogic->isLoadingMap() || menuCurtainStep() ))
		{
			// (G75c) while the menu's map loads W3D's clock stands still, as the freeze held it before G75b:
			// the set pieces made during the load then start with the logic's first frame and keep the places
			// the tour is timed to (run on through the load, the airliner and the castaway ran 1.95 s ahead)
			deltaMs = 0;
			shellPrevTicks = 0;
			shellCarryMs = 0.0;
			WW3D::Set_Sync_Fraction( 0.0f, true );
			s_menuClock.on = FALSE;		// (G394)
			s_menuClock.syncAtStart = syncTime;
		}
		else if ((shellClock || s_matchClock) && !videoRecordingFrame() && missionRate >= 1.0f)
		{
			const Int64 nowTicks = PictureClock::ticks();		// (G394) in the menu, too
			double exactMs = shellCarryMs;
			if (shellPrevTicks != 0 && WW3D::Is_Sync_Fraction_On())
				exactMs += (double)(nowTicks - shellPrevTicks) * 1000.0 / (double)Clock_Ticks_Per_Second();
			else
				exactMs += (double)deltaMs;
			shellPrevTicks = nowTicks;
			if (exactMs < 0.0)
				exactMs = 0.0;
			if (exactMs > (double)MAX_SYNC_STEP_MS)
				exactMs = (double)MAX_SYNC_STEP_MS;
			if (shellClock)		// (G394)
			{
				const double gone = exactMs - shellCarryMs;
				exactMs = shellCarryMs + menuClockStep( gone > 0.0 ? gone : 0.0 );
			}
			deltaMs = (UnsignedInt)exactMs;
			shellCarryMs = exactMs - (double)deltaMs;
			if (!WW3D::Is_Sync_Fraction_On() && shellClock)
				DEBUG_LOG(( "W3D CLOCK: the menu's animations move on every picture, to a fraction of a millisecond\n" ));
			WW3D::Set_Sync_Fraction( (float)shellCarryMs, true );
		}
		else
		{
			shellPrevTicks = 0;
			shellCarryMs = 0.0;
			WW3D::Set_Sync_Fraction( 0.0f, false );
		}

		syncTime += deltaMs;
		if (s_menuClock.on)		// (G394)
			s_menuClock.animations = ( (double)( syncTime - s_menuClock.syncAtStart ) + (double)WW3D::Get_Sync_Fraction() ) * 0.001;
		// allow W3D to update its internals
		//	WW3D::Sync( GetTickCount() );
	}
	WW3D::Sync( syncTime );

	// Fast & Frozen time limits the time to 33 fps.
	Int minTime = 30;
	static Int prevTime = Clock_Milliseconds(), now;

	now=Clock_Milliseconds();
	if (TheTacticalView->getTimeMultiplier()>1) 
	{
		static Int timeMultiplierCounter = 1;
		timeMultiplierCounter--;
		if (timeMultiplierCounter>1) 
			return;
		timeMultiplierCounter = TheTacticalView->getTimeMultiplier();
		// limit the framerate, because while fast time is on, the game logic is running as fast as it can.
	}	
	else 
	{
		now = Clock_Milliseconds();
		prevTime = now - minTime;		 // do the first frame immediately.
	} 


	// the span a logic thread could run beside, marked for LOGIC-THREAD.md phase 3's count of logic reads
	// made inside it; opened each time round below and closed after End_Render, or after the loop when
	// a continue skips that.  Phase 4: while the tick handed over at its opening runs on and another
	// picture fits before the next tick is due, it stays open and the loop draws the same state again
	LogicThread::g_beforeTickHasTheModels = smoothMotionRestore;		// (G298)
	LogicThread::OverlapWindow overlapWindow;
	Bool drawAgain = FALSE;
	do {
		Int64 pictureStart = Clock_Ticks();	// phase 4 weighs the next picture by this one, sync point left out
		PICTURE_MARK( "picture" );
		LogicThread_noteMainProcessor();		// (G100) logging only: the main thread's processor, a picture
		RenderBurst renderBurst;			// (Multi-Core 22) the helpers kept awake from the particles to the end of the views
		W3DScene_beginPictureLighting();	// (Multi-Core 25) the objects' lightings are held for one picture
#ifdef DEBUG_LOGGING
		Int64 tOverlapStart = 0;		// the part a logic thread could run beside, TheOverlapWindowMS
#endif

		{
			if(TheGlobalData->m_loadScreenRender != TRUE)
			{
			
				//
				// The frame rate is no longer capped: this used to hold every frame to 33fps
				// whenever m_useFpsLimit was set, which is any game started from the menus, and
				// everything that rode on the render rate has been put on a clock of its own
				// instead. The scripted-camera loop below is the exception - it advances the
				// camera one step per iteration and has no clock, so a cinematic pan would run
				// through in a few milliseconds. That one still gets paced.
				//
				while(loopForCameraMovement && (now - prevTime) < minTime-1)
				{
					sleepMilliseconds(1);	// ::Sleep on Windows; was a pure spin; this loop can run for whole camera pans
					now = Clock_Milliseconds();
				}
				prevTime = now;
			}
		}

		// update all views of the world - recomputes data which will affect drawing
		if (DX8Wrapper::_Get_D3D_Device() && (DX8Wrapper::_Get_D3D_Device()->TestCooperativeLevel()) == D3D_OK)
		{	//Checking if we have the device before updating views because the heightmap crashes otherwise while
			//trying to refresh the visible terrain geometry.
			if (drawAgain)
			{
				// Phase 4: the last tick's state again, with only the scroll the input holds applied to the
				// camera.  No view update, particle update or sync point, which read logic, and W3D's clock
				// stands still, so nothing that steps on the frame time steps twice
				PictureClock::begin( PictureClock::DRAWN_AGAIN );		// (G297)
				if (s_matchClock && WW3D::Is_Sync_Fraction_On())		// (G299)
					syncTime += matchClockStep();
				WW3D::Sync( syncTime );
				now = Clock_Milliseconds();		// the letterbox's fade runs on it
				TheLookAtTranslator->scrollView();
				primaryW3DView->updateCameraBesideTick();
				smoothMotionDrawAgain();
#ifdef DEBUG_LOGGING
				tOverlapStart = Clock_Ticks();
#endif
			}
			else
			{
				smoothMotionBegin();
				mmKwaiDirect();		// Mirror Madness mm27: the camera of this moment of the columns' film (it reads the blend)
//				if(TheGlobalData->m_loadScreenRender != TRUE)
					updateViews();
				PICTURE_MARK( "views" );
				mmKwaiPipUpdate();		// (mm27) and what the radar window films that the view did not draw
				mmOlympiaPipUpdate();	// (G63) the same for the Olympia's film (her parked Raptors stand on her deck in it)
#ifdef DEBUG_LOGGING
				Int64 tParticleStart, tParticleEnd;
				tParticleStart = Clock_Ticks();
#endif
				renderBurst.begin();
				const Bool particlesNow = particlesStepNow();		// (G296)
				const Bool particlesBeside = particlesNow && SideJobs::isReady() && rendersThisPass() && !TheGlobalData->m_loadScreenRender
					&& !TheGlobalData->m_breakTheMovie && !TheGlobalData->m_disableRender && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_PARTICLES) == 0;		// (G427)
				if (particlesNow && !particlesBeside)
	     		TheParticleSystemManager->update();//LORENZEN AND WILCZYNSKI MOVED THIS FROM ITS NATIVE POSITION, ABOVE
	                                           //FOR THE PURPOSE OF LETTING THE PARTICLE SYSTEM LOOK UP THE RENDER OBJECT"S
	                                           //TRANSFORM MATRIX, WHILE IT IS STILL VALID (HAVING DONE ITS CLIENT TRANSFORMS
	                                           //BUT NOT YET RESETTING TOT HE LOGICAL TRANSFORM)
	                                           //THE RESULT IS THAT PARTICLESYSTEMS LINKED TO BONES IN DRAWABLES.OBJECTS
	                                           //MOVE WITH THE CLIENT TRANSFORMS, NOW.
	                                           //REVOLUTIONARY!
	                                           //-LORENZEN

#ifdef DEBUG_LOGGING
				tParticleEnd = Clock_Ticks();
				TheParticleUpdateMS = w3dElapsedMS( tParticleStart, tParticleEnd );
#endif
				PICTURE_MARK( "particles" );
				takeReadsForRender( rendersThisPass(), particlesBeside );
				// R1: after the particles read the logic bones (Lorenzen's note above) and the sync point
				// flushed the models' conditions, before anything renders and before a tick may start
				smoothMotionApply();
				PICTURE_MARK( "smooth motion" );
				pictureStart = Clock_Ticks();
#ifdef DEBUG_LOGGING
				tOverlapStart = Clock_Ticks();
#endif
				// a draw from inside a tick (the load screen the map start paints) is the tick's own.  The
				// tick runs beside a render that reads logic only through the sync point's copies, which
				// rules out the scripted camera's loop of renders, the debug overlays and displays that walk
				// the objects live, -cinema's own interface, a blend on the models (the tick reads live
				// bones) and the load screen.
				if( !TheGameLogic->isInGameLogicUpdate() )
				{
					Bool mayOverlap = !loopForCameraMovement && rendersThisPass() && ( !s_smoothApplied || s_blendBeside )		// (G298)
						&& m_debugDisplayCallback == NULL && !TheGlobalData->m_loadScreenRender
						&& !TheGlobalData->m_breakTheMovie && !TheGlobalData->m_disableRender	// takeReadsForRender took nothing
						&& !TheGlobalData->m_showLanes && !CinemaDirector_hidesHud()
						&& TheObserverCamera.getDrawnPaneCount() <= 1;
#if defined(_DEBUG) || defined(_INTERNAL)
					mayOverlap = mayOverlap && !TheGlobalData->m_debugAI && !TheGlobalData->m_debugCamera
						&& !TheGlobalData->m_showAudioLocations;
#else
					mayOverlap = mayOverlap && !TheGlobalData->m_debugAI;
#endif
					overlapWindow.open( mayOverlap );
				}
				PICTURE_MARK( "window" );
			}

			renderBurst.begin();			// (Multi-Core 22) a picture drawn again starts its burst here
			// After the smooth motion, so a lamp's light sits where its model is drawn this frame.
			if (primaryW3DView && primaryW3DView->get3DCamera())
				W3DModelDraw::lightHeadlights(primaryW3DView->get3DCamera()->Get_Position());

			// Once a frame and before any view draws, so a script's blur or black and white filter
			// does not cost the haze its levels and shroud the way pushing it from the default filter did.
			W3DShaderManager::pushProtoHaze();

			// Mirror Madness mm26: the Arctic scenery placed for this frame, before any pass draws it (the water's mirror first)
			mmSceneryUpdate();

			if (TheWaterRenderObj)
				TheWaterRenderObj->updateRenderTargetTextures(primaryW3DView->get3DCamera());	//do a render into each texture

			//Can't render into textures while rendering to screen so these textures need to be updated
			//before we enter main rendering loop.
			if (TheW3DProjectedShadowManager)
				TheW3DProjectedShadowManager->updateRenderTargetTextures();

			// Mirror Madness (mm24): the Olympia going down, for the radar window, the same way
			mmOlympiaPipRender( m_3DScene );
			PICTURE_MARK( "render targets" );
		}
		else
		{
			//
			// The particle manager's update is bookkeeping, not drawing: it ages particles, retires
			// the systems that have finished and frees them.  Skipping it along with the rendering
			// meant that for as long as the device was gone the game went on creating particle
			// systems and destroyed none.  Locking the Windows session is the reliable way to see
			// it - a hundred rocket buggies firing at the ground push that list into six figures in
			// under a minute, every walk of it gets slower as it grows, and what you unlock to is a
			// game that has either run out of memory or stopped responding.
			//
			// Above it runs right after updateViews on purpose (see Lorenzen's note), so the systems
			// read the client transform while it is still valid.  There is no updateViews here and
			// nothing to draw the result of, so a frame's worth of stale transforms costs nothing.
			// Not beside a tick (phase 4's pictures drawn again), which may be making systems.
			// The light pulses fade and park only in the render as well (RTS3DScene::stepDynamicLights).
			//
			if (!drawAgain)
				TheParticleSystemManager->update();
			stepDynamicLights();
		}

		Debug_Statistics::End_Statistics();	//record number of polygons rendered in RenderTargetTextures.

		//Store number of polygons rendered in renderTargetTextures.
		Int numRenderTargetPolygons=Debug_Statistics::Get_DX8_Polygons();
		Int numRenderTargetVertices=Debug_Statistics::Get_DX8_Vertices();

		// start render block
		if ( rendersThisPass() )
		{
			USE_PERF_TIMER(BigAssRenderLoop)
			static Bool couldRender = true;
			if ((TheGlobalData->m_breakTheMovie == FALSE) && (TheGlobalData->m_disableRender == false) && WW3D::Begin_Render( true, true, Vector3( 0.0f, 0.0f, 0.0f ), TheWaterTransparency->m_minWaterOpacity ) == WW3D_ERROR_OK)		
			{
				
				if(TheGlobalData->m_loadScreenRender == TRUE)
				{	
					TheInGameUI->draw();
					if( TheMouse )
						TheMouse->draw();	//keep applying the current cursor style so it remains hidden if needed.
					WW3D::End_Render();
					overlapWindow.close();
					drawAgain = FALSE;
					continue;
				}
				couldRender = true;
				PICTURE_MARK( "begin render" );
				// add the number of verts/polygons drawn before the main scene
				if (numRenderTargetPolygons || numRenderTargetVertices)
					Debug_Statistics::Record_DX8_Polys_And_Vertices(numRenderTargetPolygons,numRenderTargetVertices,ShaderClass::_PresetOpaqueShader);

				// draw all views of the world
#ifdef DEBUG_LOGGING
				Int64 tSceneStart, tSceneEnd, tUIEnd;
				tSceneStart = Clock_Ticks();
#endif
				drawViews();
				renderBurst.end();			// (Multi-Core 22) the interface above has no forks
				PICTURE_MARK( "scene" );
#ifdef DEBUG_LOGGING
				tSceneEnd = Clock_Ticks();
#endif

				// W3DView::draw has normally run the chain already, at the point where the world
				// was finished and before the health bars went over it.  This is the frame that
				// drew no view at all: without it the scene would sit in the offscreen texture with
				// the command bar drawn over a black screen.
				Direct3D11_Finish_Scene();
				PICTURE_MARK( "finish scene" );

				// (2026-12-13 G47) the Mirror Madness badge's explosion goes under the menu's windows and the badge:
				// its smoke behind the logo it lands with
				MirrorMadnessBadge_paintBehind();

				// draw the user interface
				if ((TheDrawingAsBefore2 & DRAWING2_TEST_INTERFACE_UNSEEN) != 0)		// (G335)
					Direct3D11_Test_Unseen( true );
				TheInGameUI->DRAW();
				Direct3D11_Test_Unseen( false );
				PICTURE_MARK( "interface" );
#ifdef DEBUG_LOGGING
				tUIEnd = Clock_Ticks();
				TheSceneDrawMS = w3dElapsedMS( tSceneStart, tSceneEnd );
				TheUIDrawMS = w3dElapsedMS( tSceneEnd, tUIEnd );
				TheSceneDrawCalls = DX8Wrapper::Get_Draw_Calls();
#endif

				// end of video example code

				//
				// The movie goes down before the cursor, not after it. Drawn the other way round a
				// full screen video covered the pointer, so through the intro and every in-game
				// cinematic there was nothing on screen to aim the click with.
				//
				if ( m_videoStream && m_videoBuffer )
				{
					drawVideoBuffer( m_videoBuffer, 0, 0, getWidth(), getHeight() );
				}

				// 2026-11-24: the advance load's screen goes over everything the interface drew,
				// the corner's info strip and the windows above the replay strip included, the same as
				// it is painted on its own between the replay's pictures, so nothing flickers through it
				if( ReplayLoadScreen_isUp() )
					ReplayLoadScreen_paint();

				// (2026-12-13 MMB) the Mirror Madness badge over the menu's windows, under the mouse
				MirrorMadnessBadge_paint();

				// draw the mouse
				if( TheMouse )
					TheMouse->DRAW();

				if( m_copyrightDisplayString )
				{
					Int x, y, dX, dY;
					m_copyrightDisplayString->getSize(&dX, &dY);
					x = (getWidth() / 2) - (dX /2);
					y = getHeight()  - dY - 20 ;
					m_copyrightDisplayString->draw(x, y, GameMakeColor(0,0,0,255), GameMakeColor(0,0,0,0),0,0);
				}
				// render letter box before debug display so debug info isn't hidden
				renderLetterBox(now);

				// display cinematicText over the black
				if( m_cinematicText != AsciiString::TheEmptyString && m_cinematicTextFrames != 0)
				{
					DisplayString *displayString = TheDisplayStringManager->newDisplayString();

					// set word wrap if neccessary

					Int wordWrapWidth = TheDisplay->getWidth() - 20;
					displayString->setWordWrap( wordWrapWidth );
					displayString->setWordWrapCentered( TRUE );

					UnicodeString text;
					text.translate( m_cinematicText );
					displayString->setText( text );
					Color color = GameMakeColor( 255, 255, 255, 255 );  // white
					Color backColor = GameMakeColor( 0, 0, 0, 0 );      // black
					displayString->setFont( m_cinematicFont );
					Int height = TheDisplay->getHeight() * .9;

					Int width;
					if( displayString->getWidth() > TheDisplay->getWidth() )
						width = 20;
					else
						width = ( TheDisplay->getWidth() - displayString->getWidth() ) / 2;
					displayString->draw( width, height, color, backColor );

					// counted in passes; a picture drawn again beside a tick is not one
					if (!drawAgain)
						m_cinematicTextFrames--;
				}

				if ( m_debugDisplayCallback )
				{
					// draw the current debug display
					drawCurrentDebugDisplay();
				}

#if defined(_DEBUG) || defined(_INTERNAL)
				if (TheGlobalData->m_benchmarkTimer > 0)
				{
					drawFPSStats();
				}
#endif


#if defined(_DEBUG) || defined(_INTERNAL)
				if (TheGlobalData->m_debugShowGraphicalFramerate)
				{
					drawFramerateBar();
				}
#endif

#ifdef PERF_TIMERS
				TheGraphDraw->render();
				TheGraphDraw->clear();
#endif
				// last of the 2D overlays, so the console covers everything it drops over
				if( TheGameConsole )
					TheGameConsole->render();

				if (s_screenShotPending && !takeTwinPicture())
				{
					s_screenShotPending = FALSE;
					saveScreenShot();
				}
				captureVideoFrame();
				PICTURE_MARK( "overlays" );
				Direct3D11_Mark_Pass( DX11_PASS_INTERFACE );		// (G328)
				// render is all done!  -directorrecord's second fight is for the recording only and is
				// never presented: the frame drawn next over it is
				Direct3D11_Hold_Present( TheMenuCurtainDown != FALSE );		// (G407)
				WW3D::End_Render(!TheObserverCamera.isDrawingSecond());
				PictureClock::shown();		// (G297)
#ifdef DEBUG_LOGGING
				menuTrace( primaryW3DView->get3DCamera() );		// (G394)
#endif
				PICTURE_MARK( "present" );
				// 2026-11-24: what the replay's own pictures take while the advance load's screen
				// covers them, the battlefield drawn under it included (in the log as the load ends)
				if( ReplayLoadScreen_isUp() )
					ReplayLoadScreen_noteReplayPicture( (double)( Clock_Ticks() - pictureStart ) / (double)Clock_Ticks_Per_Second() );

				/* A pipeline is compiled and a texture copied the first time it reaches a Direct3D 11
					 draw, which is the frame a new explosion first shows up on.  A frame that spent more
					 than a few milliseconds doing that says so, with the logic frame to set beside the
					 SLOW PASS line it caused. */
				{
					const double DX11_FRAME_COST_REPORT_MS = 5.0;
					double pipelineMS = 0.0;
					unsigned pipelines = 0;
					double textureMS = 0.0;
					unsigned textures = 0;
					unsigned depthCopies = 0;
					unsigned constantWrites = 0;
					unsigned constantRenames = 0;
					Direct3D11_Take_Frame_Cost( pipelineMS, pipelines, textureMS, textures, depthCopies,
						constantWrites, constantRenames );
					if( pipelineMS + textureMS > DX11_FRAME_COST_REPORT_MS )
						DEBUG_LOG(("DX11 FRAME COST frame %d: %u pipelines built in %.1f ms, %u textures copied in %.1f ms, %u soft particle depth copies, %u constant writes, %u renames\n",
							TheGameLogic->getFrame(), pipelines, pipelineMS, textures, textureMS, depthCopies,
							constantWrites, constantRenames));

					/* Once a second in a match, what the GPU's own clock says the frames cost and how
						 long it sat idle between them: busy well under 100% beside a low frame rate is a
						 frame held up on the CPU side, not by the card. */
					const char *gpuReport = Direct3D11_Take_GPU_Report();
					if( gpuReport && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
						DEBUG_LOG(("DX11 GPU frame %d: %s\n", TheGameLogic->getFrame(), gpuReport));
					// (G88) and the same window split between the world's passes
					const char *passReport = Direct3D11_Take_Pass_Report();
					// (G308) what the meshes of a picture have in common, once a second
					{
						extern bool TheMeshCensus;
						extern char TheMeshCensusText[];
						static Int s_census = -1;
						if( s_census < 0 )
						{
							extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
							std::vector<UnsignedInt> values;
							s_census = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900014, &values ) && !values.empty() ? 1 : 0;
						}
						if( TheMeshCensusText[ 0 ] != 0 )
						{
							DEBUG_LOG(( "MESH CENSUS frame %d\n", TheGameLogic->getFrame() ));
							for( char *line = strtok( TheMeshCensusText, "\n" ); line != NULL; line = strtok( NULL, "\n" ) )
								DEBUG_LOG(( "MESH CENSUS%s\n", line ));
							TheMeshCensusText[ 0 ] = 0;
						}
						TheMeshCensus = s_census > 0 && gpuReport != NULL;		// for the next picture
					}
					// (G306) who asked for the scene's depth over the finished picture, each of the first few once
					static UnsignedInt s_depthAskersTold = 0;
					if( gpuReport && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
					{
						while( const unsigned long long *places = Direct3D11_Screen_Depth_Asker( s_depthAskersTold ) )
						{
							AsciiString line;
							for( Int place = 0; place < 24 && places[ place ] != 0; ++place )
							{
								AsciiString one;
								one.format( " %llx", places[ place ] );
								line.concat( one );
							}
							DEBUG_LOG(( "SCREEN DEPTH asked for by%s\n", line.str() ));
							++s_depthAskersTold;
						}
					}
					if( gpuReport && passReport && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
					{
						// (G88e) and the occluded flush's player flushes and colour fills a frame
						extern UnsignedInt TheOutlineFlushes, TheOutlineFills, TheOutlineFlushFrames;
						extern Real TheOutlineFillViews;
						const Real outlineFrames = TheOutlineFlushFrames > 0 ? (Real)TheOutlineFlushFrames : 1.0f;
						DEBUG_LOG(("DX11 GPU PASSES frame %d: %s | units' flushes %.1f, outline fills %.1f over %.2f views a frame\n",
							TheGameLogic->getFrame(), passReport, TheOutlineFlushes / outlineFrames, TheOutlineFills / outlineFrames,
							TheOutlineFillViews / outlineFrames));
						{	// (G457) "900050:1": where the driver keeps the main thread waiting
							static Int s_timed = -1;
							if( s_timed < 0 )
							{
								extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
								s_timed = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900050, NULL ) ? 1 : 0;
								Direct3D11_Time_Driver_Calls( s_timed != 0 );
							}
							char calls[ 2048 ];
							if( s_timed && Direct3D11_Take_Driver_Calls( calls, sizeof( calls ), TheOutlineFlushFrames ) )
								DEBUG_LOG(( "DRIVER CALLS way %d, a picture: %s\n", ( TheDrawingAsBefore | TheDrawingAsBefore2 ) != 0 ? 71 : 70, calls ));
						}
						TheOutlineFlushes = TheOutlineFills = TheOutlineFlushFrames = 0;
						TheOutlineFillViews = 0.0f;
						// (G232) the ways to count the shadow volumes, each for one of these lines
						extern UnsignedInt TheVolumeCountTest;
						if( TheVolumeCountTest != 0xffffffffu )
						{
							DEBUG_LOG(( "VOLUME COUNT TEST: the line before is way %u\n", TheVolumeCountTest >= 400 ? TheVolumeCountTest / 10 : TheVolumeCountTest % 100 ));
							if( TheVolumeCountTest >= 400 )
							{	// (G236) the smoke's depth with its copy (405) and without (505)
								TheVolumeCountTest = TheVolumeCountTest == 405 ? 505 : 405;
								Direct3D11_Set_Smoke_Depth_Copied( TheVolumeCountTest == 405 );
							}
							else if( TheVolumeCountTest >= 300 )
								TheVolumeCountTest = TheVolumeCountTest >= 309 ? 305 : TheVolumeCountTest == 305 ? 308 : 309;		// 5, 8, 9
							else if( TheVolumeCountTest >= 200 )
								TheVolumeCountTest = 405 - TheVolumeCountTest;			// (G234) 200 and 205: the volumes and the sun's picture
							else if( TheVolumeCountTest >= 100 )
								TheVolumeCountTest = 100 + ( TheVolumeCountTest - 100 + 1 ) % 5;
						}
						/* (G246) "900006:M": the bits M of the drawing (TheDrawingAsBefore) done the old way and the new one by turns, each
							 for one of these lines; way 70 is all new, 71 as before. */
						extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
						static UnsignedInt s_drawingTest = 0, s_drawingTest2 = 0;		// (G314) the second: 900018
						static Bool s_drawingTestRead = FALSE;
						if( !s_drawingTestRead )
						{
							std::vector<UnsignedInt> bits;
							s_drawingTest = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900006, &bits ) && !bits.empty() ? bits.back() : 0;
							bits.clear();
							s_drawingTest2 = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900018, &bits ) && !bits.empty()
								&& !GameLogic_autoTestCode( 900008, NULL ) ? bits.back() : 0;
							bits.clear();
							if( getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900025, &bits ) && !bits.empty() )
								TheUnseenAfterPass = (Int)bits.back();		// (G342)
							s_drawingTestRead = TRUE;
						}
						if( ( s_drawingTest | s_drawingTest2 ) != 0 )
						{
							extern unsigned TheRender2DFlushes, TheInstancedRowDraws, TheInstancedLikeDraws, TheInstancedLikeClasses;
							DEBUG_LOG(( "VOLUME COUNT TEST: the line before is way %d\n", ( TheDrawingAsBefore | TheDrawingAsBefore2 ) != 0 ? 71 : 70 ));
							DEBUG_LOG(( "DRAWING TEST: since the last such line the interface's queue was drawn %u times, and %u instanced draws were one more call after another, %u came from the packet of another category like theirs, %u packets were filled\n",
								TheRender2DFlushes, TheInstancedRowDraws, TheInstancedLikeDraws, TheInstancedLikeClasses ));
							TheRender2DFlushes = TheInstancedRowDraws = TheInstancedLikeDraws = TheInstancedLikeClasses = 0;
							{	// (G373)
								extern unsigned TheRender2DRuns, TheRender2DJoined;
								DEBUG_LOG(( "2D JOINED: %u runs of pieces became %u draws\n", TheRender2DRuns, TheRender2DJoined ));
								TheRender2DRuns = TheRender2DJoined = 0;
								extern unsigned TheKept2DRuns, TheKept2DJoined, TheKept2DPieces, TheKept2DTicks, TheKept2DTimes;		// (G435)
								extern UnsignedInt TheGlassRows, TheGlassRowPanels, TheGlassRowCopies;
								if( TheKept2DTimes > 0 )
									DEBUG_LOG(( "INTERFACE JOINED: kept %u times, each time %.1f runs of %.1f pieces became %.1f, in %.3f ms; since the last such line %u rows of glass with %u panels, %u pieces of what lies under them copied\n",
										TheKept2DTimes, (Real)TheKept2DRuns / TheKept2DTimes, (Real)TheKept2DPieces / TheKept2DTimes, (Real)TheKept2DJoined / TheKept2DTimes,
										(Real)( (double)TheKept2DTicks * 1000.0 / (double)Clock_Ticks_Per_Second() / TheKept2DTimes ), TheGlassRows, TheGlassRowPanels, TheGlassRowCopies ));
								TheKept2DRuns = TheKept2DJoined = TheKept2DPieces = TheKept2DTicks = TheKept2DTimes = 0;
								TheGlassRows = TheGlassRowPanels = TheGlassRowCopies = 0;
							}
							{	// (G308)
								static char drawer[ 2048 ];
								TheMeshDrawer.Describe( drawer, sizeof( drawer ) );
								memset( &TheMeshDrawer.Counted, 0, sizeof( TheMeshDrawer.Counted ) );
								DEBUG_LOG(( "DRAWER way %d: %s\n", ( TheDrawingAsBefore | TheDrawingAsBefore2 ) != 0 ? 71 : 70, drawer ));
							}
							{	// (G297)
								Real clock, whole, models;
								UnsignedInt pictures;
								PictureClock::takeEvenness( clock, whole, models, pictures );
								DEBUG_LOG(( "EVENNESS way %d: from one of %u pictures to the next a scroll is %.2f ms off the time between them on the screen (%.2f on whole milliseconds), the models %.2f; the blend %.1f ms behind the ticks, %.1f pictures a tick\n",
									( TheDrawingAsBefore | TheDrawingAsBefore2 ) != 0 ? 71 : 70, pictures, clock, whole, models, s_blendLag.lag, s_blendLag.picturesATick ));
							}
							{	// (G267) what was made beside the picture
								extern UnsignedInt TheWalksBegun, TheWalksTaken, TheFieldsBegun, TheFieldsTaken;
								extern double TheSideJobsWaited;
								static double s_waitedBefore = 0.0;
								extern UnsignedInt TheDecalsBegun, TheDecalsTaken;		// (G277)
								DEBUG_LOG(( "DRAWING TEST: beside the picture %u walks were begun and %u taken, %u pools on the ground begun and %u taken, %u pictures' decals begun and %u taken; the main thread waited %.3f ms for its second hand in all\n",
									TheWalksBegun, TheWalksTaken, TheFieldsBegun, TheFieldsTaken, TheDecalsBegun, TheDecalsTaken, ( TheSideJobsWaited - s_waitedBefore ) * 1000.0 ));
								TheDecalsBegun = TheDecalsTaken = 0;
								extern UnsignedInt TheFillsBegun, TheFillsTaken;		// (G313)
								extern double TheQuadsWide, TheQuadsSeen;		// (G332)
								{
									extern void SortingRenderer_Describe_Pool( char *text, unsigned size );		// (G336)
									char pool[ 1024 ];
									SortingRenderer_Describe_Pool( pool, sizeof( pool ) );
									DEBUG_LOG(( "SORTING POOL: %s\n", pool ));
									unsigned times;		// (G337)
									double share;
									Direct3D11_Describe_Scene_Under( times, share );
									DEBUG_LOG(( "DRAWING TEST: of the scene what the heat's smudges bend was taken %u times, %.2f%% of it each\n", times, share * 100.0 ));
								}
								DEBUG_LOG(( "DRAWING TEST: the particles' quads and points put together while the picture waited: %u begun, %u taken; %.0f%% of the quads drawn\n", TheFillsBegun, TheFillsTaken,
									TheQuadsWide > 0.0 ? 100.0 * TheQuadsSeen / TheQuadsWide : 100.0 ));
								TheQuadsWide = TheQuadsSeen = 0.0;
								TheFillsBegun = TheFillsTaken = 0;
								extern UnsignedInt TheSeeThrough[ 6 ], TheSeeThroughPlanned;
								DEBUG_LOG(( "DRAWING TEST: see-through objects in %u pictures: %u planned; one after the other %u buildings, %u foot soldiers, %u vehicles, %u mines, %u others; %u of them cloaked\n",
									TheWalksBegun, TheSeeThroughPlanned, TheSeeThrough[ 0 ], TheSeeThrough[ 1 ], TheSeeThrough[ 2 ], TheSeeThrough[ 3 ], TheSeeThrough[ 4 ], TheSeeThrough[ 5 ] ));
								TheSeeThroughPlanned = 0;
								memset( TheSeeThrough, 0, sizeof( TheSeeThrough ) );
								{
									extern std::atomic<UnsignedInt> TheWalkLeft[];
									UnsignedInt left[ 9 ];
									for( Int why = 0; why < 9; ++why )
										left[ why ] = TheWalkLeft[ why ].exchange( 0 );
									DEBUG_LOG(( "DRAWING TEST: objects past the walk's plan since the last such line: %u hidden or of no drawable, %u see-through with a look, %u with a second pass, %u in the fog, %u tinted, %u without room for a lighting, %u of another kind, %u with meshes it does not plan; %u meshes of the others put into the categories\n",
										left[ 0 ], left[ 1 ], left[ 2 ], left[ 3 ], left[ 4 ], left[ 5 ], left[ 6 ], left[ 7 ], left[ 8 ] ));
								}
								char tasks[ 640 ];		// (G280)
								SideJobs::describeTasks( tasks, sizeof( tasks ) );
								DEBUG_LOG(( "DRAWING TEST: the two hands' tasks: %s\n", tasks ));
								extern UnsignedInt TheHudDrawnAgain, TheHudDrawnNew[ 8 ];			// (G269)
								const UnsignedInt *n = TheHudDrawnNew;
								DEBUG_LOG(( "DRAWING TEST: the interface drawn again as kept %u times, new %u times: due %u, not good %u, no match or paused %u, pulled at %u, moving %u and its windows %u, never kept %u\n",
									TheHudDrawnAgain, n[ 0 ] + n[ 1 ] + n[ 2 ] + n[ 3 ] + n[ 4 ] + n[ 5 ] + n[ 6 ], n[ 0 ], n[ 1 ], n[ 2 ], n[ 3 ], n[ 4 ], n[ 6 ], n[ 5 ] ));
								TheHudDrawnAgain = 0;
								memset( TheHudDrawnNew, 0, sizeof( TheHudDrawnNew ) );
								TheWalksBegun = TheWalksTaken = TheFieldsBegun = TheFieldsTaken = 0;
								s_waitedBefore = TheSideJobsWaited;
							}
							const Bool newWay = ( TheDrawingAsBefore | TheDrawingAsBefore2 ) != 0;
							TheDrawingAsBefore = newWay ? 0 : (unsigned)s_drawingTest;
							TheDrawingAsBefore2 = newWay ? 0 : (unsigned)s_drawingTest2;
#if defined(_WIN32)
							if( ( s_drawingTest & 16384 ) != 0 )
							{	/* (G279) the main thread above normal, as the logic's threads are, and (way 71) at the normal priority as before;
									 (G287) or the two ways of placing the threads that "900010:X,900011:Y" name (JobSystem::tryPlacement) */
								static Int s_new = -1, s_before = 0;
								if( s_new < 0 )
								{
									std::vector<UnsignedInt> way;
									s_new = GameLogic_autoTestCode( 900010, &way ) && !way.empty() ? (Int)way.back() : 20;
									way.clear();
									s_before = GameLogic_autoTestCode( 900011, &way ) && !way.empty() ? (Int)way.back() : 0;
								}
								JobSystem::tryPlacement( TheDrawingAsBefore != 0 ? s_before : s_new );
							}
#endif
							if( ( s_drawingTest & ( 2048 | 4096 ) ) != 0 )
							{	/* (G272) what a map's own scenery costs: way 71 without its walls (2048), or with them but without the shadows they
									 throw (4096).  Every object whose name begins with "HSWall" or "HSBalcony". */
								Int walls = 0;
								for( Drawable *scenery = TheGameClient->firstDrawable(); scenery; scenery = scenery->getNextDrawable() )
								{
									const char *name = scenery->getTemplate()->getName().str();
									if( strncmp( name, "HSWall", 6 ) != 0 && strncmp( name, "HSBalcony", 9 ) != 0 )
										continue;
									++walls;
									if( ( s_drawingTest & 2048 ) != 0 )
										scenery->setDrawableHidden( TheDrawingAsBefore != 0 );
									if( ( s_drawingTest & 4096 ) != 0 )
										scenery->setShadowsEnabled( TheDrawingAsBefore == 0 );
								}
								DEBUG_LOG(( "DRAWING TEST: %d walls, %s\n", walls, TheDrawingAsBefore == 0 ? "as they are" : ( s_drawingTest & 2048 ) != 0 ? "hidden" : "without shadows" ));
							}
						}
						/* (G264) "900009:1": every draw from the packet of another category like its own is weighed against the same draw the
							 whole way; a line a second of how many there were and what differed. */
						static Int s_likeCheck = -1;
						if( s_likeCheck < 0 )
						{
							std::vector<UnsignedInt> bits;
							s_likeCheck = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900009, &bits ) && !bits.empty() ? (Int)bits.back() : 0;
							TheLikeCheck = s_likeCheck > 0;
						}
						if( TheLikeCheck )
						{
							extern unsigned TheLikeChecked, TheLikeDiffered[ 16 ], TheInstancedLikeClasses;
							const unsigned *d = TheLikeDiffered;
							DEBUG_LOG(( "LIKE CHECK frame %d: %u draws weighed, %u packets filled; differing in: no packet %u, blend %u, depth %u, raster %u, samplers %u, textures %u, maps %u, programs %u, buffers %u, notes %u, texture matrices %u, material %u, lights %u, alpha reference %u, pixel block %u\n",
								TheGameLogic->getFrame(), TheLikeChecked, TheInstancedLikeClasses, d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], d[8], d[9], d[10], d[11], d[12], d[13], d[14] ));
							TheLikeChecked = TheInstancedLikeClasses = 0;
							memset( TheLikeDiffered, 0, sizeof( TheLikeDiffered ) );
						}
					}

					long presentResult = 0;
					if( Direct3D11_Take_Present_Failure( presentResult ) )
						DEBUG_LOG(("DX11 PRESENT refused at frame %d: 0x%08X, logged once\n",
							TheGameLogic->getFrame(), (UnsignedInt)presentResult));

					/* A removed device (a driver reset after a GPU hang, a driver update, the card gone)
						 never presents again.  The game used to play on blind until the player killed it,
						 which reached us as a crash report with nothing in it.  No re-creation: the crash
						 report names the reason instead. */
					const long removedReason = Direct3D11_Device_Removed_Reason();
					if( removedReason != 0 )
					{
						char reason[ 256 ];
						snprintf( reason, ARRAY_SIZE(reason), "Graphics device removed at frame %d (DXGI reason 0x%08X): the graphics driver reset or the graphics card stopped responding",
							TheGameLogic->getFrame(), (UnsignedInt)removedReason );
						ReleaseCrash( reason );
					}
				}

				/* End_Render is where a lost device is noticed and reset, and that reset is the most
					 dangerous thing this process does: it hands every default-pool resource back and asks
					 the driver to rebuild the swap chain.  WW3D2 is built without RELEASE_DEBUG_LOGGING, so its own
					 "Resetting device" line does not exist in a shipping build and the log went straight
					 from an ordinary frame to a crash dump.  This is on the GameEngineDevice side of the
					 fence, where logging is compiled in. */
				{
					static Bool s_wasDeviceLost = FALSE;
					const Bool lost = DX8Wrapper::Is_Device_Lost();
					if (lost != s_wasDeviceLost)
					{
						s_wasDeviceLost = lost;
						DEBUG_LOG(("Direct3D device %s\n",
							lost ? "LOST - End_Render will try to reset it" : "recovered"));
					}
				}
			}
			else
			{
				if (couldRender && !TheGlobalData->m_breakTheMovie)		// (G525) held back on purpose, it is no loss
				{
					couldRender = false;
					DEBUG_LOG(("Could not do WW3D::Begin_Render()!  Are we ALT-Tabbed out?\n"));
				}
			}
		}
		else
		{
			// A replay's fast forward and a seek draw one frame a game second, and only the draw
			// faded and parked the light pulses, so the frame after a seek was lit by its muzzle flashes.
			stepDynamicLights();

			// 2026-11-24: while a replay is prepared the advance load's screen covers the
			// battlefield; between the replay's pictures it is drawn on its own, nothing else with it,
			// so its animation moves smoothly (ReplayControls.cpp keeps these pictures to their time
			// budget).  The way a map's loading screen is drawn above.
			if( TheGlobalData->m_disableRender == false && ReplayLoadScreen_wantsPicture() )
			{
				const Int64 loadPictureFrom = Clock_Ticks();
				if( WW3D::Begin_Render( true, true, Vector3( 0.0f, 0.0f, 0.0f ), TheWaterTransparency->m_minWaterOpacity ) == WW3D_ERROR_OK )
				{
					ReplayLoadScreen_paint();
					if( TheMouse )
						TheMouse->draw();
					WW3D::End_Render();
				}
				ReplayLoadScreen_notePicture( (double)( Clock_Ticks() - loadPictureFrom ) / (double)Clock_Ticks_Per_Second() );
			}
		}
#ifdef DEBUG_LOGGING
		if (tOverlapStart)
			TheOverlapWindowMS += w3dElapsedMS( tOverlapStart, Clock_Ticks() );
#endif
		PICTURE_MARK( "reports" );
		drawAgain = overlapWindow.closeOrDrawAgain(
			(Real)( (double)( Clock_Ticks() - pictureStart ) * 1000.0 / (double)Clock_Ticks_Per_Second() ) );
		PICTURE_MARK( "window closed" );
		if (drawAgain)
		{
			GameEngine_noteExtraPicture();
			continue;
		}

		if (TheScriptEngine->isTimeFrozenDebug() || TheScriptEngine->isTimeFrozenScript() || TheGameLogic->isGamePaused())
		{
			freezeTime = false; // We're frozen for debug or for pause, and need to continue out of the loop.
		}

		// A scripted pan holds us in here for seconds - keep the window responsive
		// (same pattern as LoadScreen::update).
		if (loopForCameraMovement)
			TheGameEngine->serviceWindowsOS();

	} while (drawAgain || (loopForCameraMovement && !TheTacticalView->isCameraMovementFinished()));
	overlapWindow.close();

	// R1: the logic transforms back on every model, before picking (the message stream) and the logic.
	smoothMotionRestore();

	// LOGIC-THREAD.md phase 3, step 3b: the tick that ran beside the render hands the client its work here,
	// after the restore, so the transforms it gives the models are the ones they keep
	LogicThread::flushOverlap();

#ifdef EXTENDED_STATS
	if (DX8Wrapper::stats.m_disableOverhead) {
		goto AGAIN;
	}
#endif
}  // end draw

#define LETTER_BOX_FADE_TIME	1000.0f		///1000 ms.

/** Render letter-box border at top/bottom of display
*/
void W3DDisplay::renderLetterBox(UnsignedInt currentTime)
{
		if (m_letterBoxEnabled)
		{	if (m_letterBoxFadeLevel != 1.0f)
			{
				m_letterBoxFadeLevel = (currentTime - m_letterBoxFadeStartTime)/LETTER_BOX_FADE_TIME;
				if (m_letterBoxFadeLevel > 1.0f)
					m_letterBoxFadeLevel = 1.0f;
			}

			UnsignedInt lbcolor = (Int)(m_letterBoxFadeLevel * 255.0f) << 24;

#ifdef SLIDE_LETTERBOX
			Int height = (Int)(getHeight() * 0.12f * m_letterBoxFadeLevel);
			TheTacticalView->setOrigin(0, height);
#else
			drawFillRect( 0, 0, m_width, (m_height-(m_width / m_letterBoxAspect))*0.5f, lbcolor );
			drawFillRect( 0, m_height-(m_height-(m_width / m_letterBoxAspect))*0.5f, m_width, m_height, lbcolor );
#endif
		}
		else
		{	//letter box is disabled, but may still be fading out
			if (m_letterBoxFadeLevel != 0.0f)
			{
				m_letterBoxFadeLevel = 1.0f - (currentTime - m_letterBoxFadeStartTime)/LETTER_BOX_FADE_TIME;
				if (m_letterBoxFadeLevel < 0.0f)
					m_letterBoxFadeLevel = 0.0f;

				UnsignedInt lbcolor = (Int)(m_letterBoxFadeLevel * 255.0f) << 24;

#ifdef SLIDE_LETTERBOX
				Int height = (Int)(getHeight() * 0.12f * m_letterBoxFadeLevel);
				TheTacticalView->setOrigin(0, height);
#else
				drawFillRect( 0, 0, m_width, (m_height-(m_width / m_letterBoxAspect))*0.5f, lbcolor );
				drawFillRect( 0, m_height-(m_height-(m_width / m_letterBoxAspect))*0.5f, m_width, m_height, lbcolor );
#endif
			}
			else
			{	//box has finished fading out
#ifdef SLIDE_LETTERBOX
				TheTacticalView->setOrigin(0, 0);
#else
				m_letterBoxEnabled = FALSE;
#endif
			}
		}
}

Bool W3DDisplay::isLetterBoxFading(void)
{
	if (m_letterBoxEnabled && m_letterBoxFadeLevel != 1.0f)
		return TRUE;
	if (!m_letterBoxEnabled && m_letterBoxFadeLevel != 0.0f)
		return TRUE;
	return FALSE;
}

//WST 10/2/2002 added query function.  JSC Integrated 5/20/03
Bool W3DDisplay::isLetterBoxed(void)
{
	return (m_letterBoxEnabled);
}

// W3DDisplay::createLightPulse ===============================================
/** Create a "light pulse" which is a dynamic light that grows, decays 
	* and vanishes over several frames */
//=============================================================================
void W3DDisplay::createLightPulse( const Coord3D *pos, const RGBColor *color, 
																	 Real innerRadius, Real attenuationWidth, 
																	 UnsignedInt increaseFrameTime, 
																	 UnsignedInt decayFrameTime//, Bool donut
																	 )
{
	if (innerRadius+attenuationWidth<2.0*PATHFIND_CELL_SIZE_F + 1.0f) {
		return; // it basically won't make any visual difference.  jba.
	}
	W3DDynamicLight * theDynamicLight = m_3DScene->getADynamicLight();
	// turn it on.
	theDynamicLight->setEnabled(true);

	theDynamicLight->Set_Ambient( Vector3( color->red, color->green, color->blue ) );
	theDynamicLight->Set_Diffuse( Vector3( color->red, color->green, color->blue) );
	theDynamicLight->Set_Position(Vector3(pos->x, pos->y, pos->z));
	theDynamicLight->Set_Far_Attenuation_Range(innerRadius, innerRadius + attenuationWidth);
	theDynamicLight->setFrameFade(increaseFrameTime, decayFrameTime);
	theDynamicLight->setDecayRange();
	theDynamicLight->setDecayColor();
	//theDynamicLight->setDonut(donut);
	// (gth) CNC3 enable far attenuation.  C&C3 defaults to disabled.  Must enable to match Generals. MW 8-06-03
	theDynamicLight->Set_Flag(LightClass::FAR_ATTENUATION,true);
}

void W3DDisplay::stepDynamicLights( void )
{
	m_3DScene->stepDynamicLights();
}

void W3DDisplay::toggleLetterBox(void)
{
	m_letterBoxEnabled = !m_letterBoxEnabled;
	m_letterBoxFadeStartTime = Clock_Milliseconds();

	//WST  9/18/2002 This is not a script api to prevent cheat. JSC Integrated 5/20/03
	if( TheTacticalView )
	{
		TheTacticalView->setZoomLimited( !m_letterBoxEnabled );
	}  
}

void W3DDisplay::enableLetterBox(Bool enable)
{
	if (enable)
	{
		if (!m_letterBoxEnabled)
		{	//letterbox mode not previously enabled
			m_letterBoxEnabled = TRUE;
			m_letterBoxFadeStartTime = Clock_Milliseconds();

			//WST  9/18/2002 - This is not a script api to prevent cheat.  JSC Integrated 5/20/03
			if( TheTacticalView )
			{
				TheTacticalView->setZoomLimited( 0 );
			}  
		}
	}
	else
	{
		if (m_letterBoxEnabled)
		{	//letterbox mode no previously disabled
			m_letterBoxEnabled = FALSE;
			m_letterBoxFadeStartTime = Clock_Milliseconds();

			//WST  9/18/2002. JSC Integrated 5/20/03
			if( TheTacticalView )
			{
				TheTacticalView->setZoomLimited( 1 );
			}
		}
	}
}

// W3DDisplay::setTimeOfDay ===================================================
/** */
//=============================================================================
void W3DDisplay::setTimeOfDay( TimeOfDay tod )
{
	const GlobalData::TerrainLighting *ol=&TheGlobalData->m_terrainObjectsLighting[tod][0];

	if( m_3DScene )
	{
		m_3DScene->Set_Ambient_Light( Vector3(ol->ambient.red, ol->ambient.green, ol->ambient.blue) );
	}

	for (Int i=0; i<LightEnvironmentClass::MAX_LIGHTS; i++)
	{
		if( m_myLight[i] )
		{
			ol=&TheGlobalData->m_terrainObjectsLighting[tod][i];

			m_myLight[i]->Set_Ambient( Vector3( 0.0f, 0.0f, 0.0f ) );
			m_myLight[i]->Set_Diffuse( Vector3(ol->diffuse.red, ol->diffuse.green, ol->diffuse.blue ) );
			m_myLight[i]->Set_Specular( Vector3(0,0,0) );
			Matrix3D mtx;
			mtx.Set(Vector3(1,0,0), Vector3(0,1,0), Vector3(ol->lightPos.x, ol->lightPos.y, ol->lightPos.z), Vector3(0,0,0));
			m_myLight[i]->Set_Transform(mtx);
		}
	}
	if(TheTerrainRenderObject) {
		TheTerrainRenderObject->setTimeOfDay(tod);
		TheTacticalView->forceRedraw();
	}
}

// W3DDisplay::setup2D ========================================================
/** Get the 2D renderer ready for the geometry a drawing call is about to add.  Returns TRUE when
	* the renderer was emptied for it and the caller has to set its state up - the texture it wants,
	* or none - and FALSE when a batch is already open in exactly that state and the call may simply
	* add to it.  Whatever was waiting in a state this call cannot share is drawn first, so nothing
	* ever changes the order things appear in. */
//=============================================================================
// (Multi-Core 18) The most vertices a batch carries on to: Render2DClass::Render hands its vertices
// and its indices (a quad's four and six) to buffers counted in sixteen bits, and a batch over the
// whole post draw can run long.  No single call adds more than a few dozen.
static const Int BATCH_2D_MOST_VERTICES = 40000;

// (Multi-Core 21) Whether two images draw with the same texture: images cut from one texture page name
// the same file, and drawImage's batchable (alpha) state is the texture and nothing else, so a batch
// opened for one carries the other - a new batch would only set the same texture again.
static Bool sameBatchTexture( const Image *open, const Image *image )
{
	if( open == image )
		return TRUE;
	if( open == NULL || image == NULL )
		return FALSE;
	const Bool openRaw = BitTest( open->getStatus(), IMAGE_STATUS_RAW_TEXTURE );
	if( openRaw != BitTest( image->getStatus(), IMAGE_STATUS_RAW_TEXTURE ) )
		return FALSE;
	if( openRaw )
		return open->getRawTextureData() == image->getRawTextureData();
	return open->getFilename() == image->getFilename();
}

Bool W3DDisplay::setup2D( const Image *image, Bool batchable )
{

	if( m_batch2D && batchable && m_batch2DOpen && m_batch2DKeepOpen && sameBatchTexture( m_batch2DImage, image )
			&& m_2DRender->Get_Color_Array().Count() < BATCH_2D_MOST_VERTICES )
		return FALSE;		// what is waiting was set up for exactly this: add to it

	flush2D();

	m_batch2DImage = image;
	m_batch2DKeepOpen = batchable;
	m_batch2DOpen = TRUE;
	m_2DRender->Reset();
	return TRUE;

}  // end setup2D

// W3DDisplay::finish2D =======================================================
/** The geometry is in.  Outside a batch - and for the calls whose renderer state nobody else can
	* share - that means draw it now, which is what every one of these calls always did. */
//=============================================================================
void W3DDisplay::finish2D( void )
{

	if( m_batch2D == FALSE || m_batch2DKeepOpen == FALSE )
		flush2D();

}  // end finish2D

// W3DDisplay::flush2D ========================================================
/** Draw whatever is waiting in the 2D renderer. */
//=============================================================================
unsigned TheBatch2DFlushes = 0;				///< (2026-11-25) the image and shape batches drawn, for the replay profile
unsigned TheBatch2DUntextured = 0;			///< ...of them the untextured (lines and rectangles)
unsigned TheBatch2DVertices = 0;				///< ...and the vertices they carried

void W3DDisplay::flush2D( void )
{

	if( m_batch2DOpen )
	{
		++TheBatch2DFlushes;
		if( m_batch2DImage == NULL )
			++TheBatch2DUntextured;
		TheBatch2DVertices += (unsigned)m_2DRender->Get_Color_Array().Count();
		m_2DRender->Render();
		m_batch2DOpen = FALSE;
		m_batch2DKeepOpen = FALSE;
		m_batch2DImage = NULL;
	}

}  // end flush2D

// W3DDisplay::beginBatch2D ===================================================
//=============================================================================
void W3DDisplay::beginBatch2D( void )
{
	if( isRecording() ) { record( [=]() { beginBatch2D(); } ); return; }

	flush2D();
	m_batch2D = TRUE;

}  // end beginBatch2D

// W3DDisplay::endBatch2D =====================================================
//=============================================================================
void W3DDisplay::endBatch2D( void )
{
	if( isRecording() ) { record( [=]() { endBatch2D(); } ); return; }

	flush2D();
	m_batch2D = FALSE;

}  // end endBatch2D

// W3DDisplay::flushBatch2D ===================================================
/** draw what the batch is holding, for a caller that is about to draw around it */
//=============================================================================
void W3DDisplay::flushBatch2D( void )
{
	if( isRecording() ) { record( [=]() { flushBatch2D(); } ); return; }

	flush2D();

}  // end flushBatch2D

// W3DDisplay::setOverlayDepth ================================================
/** (2026-11-30) See Display::setOverlayDepth.  The 2D renderer draws through identity
	* transforms, so the z it gives its corners is the depth they land at; it tests that against the
	* world's depth, which is what the target holds over the interface (with the render scale up, the
	* scene's depth filtered down to it, Direct3D11_Finish_Scene), and writes it, so a card drawn after a
	* nearer one stays behind it.  What is waiting in the batch was set up without it and is drawn first. */
//=============================================================================
void W3DDisplay::setOverlayDepth( Bool on, Real depth )
{
	if( isRecording() ) { record( [=]() { setOverlayDepth( on, depth ); } ); return; }

	if( on == m_overlayDepthOn && ( !on || depth == m_overlayDepth ) )
		return;

	flush2D();
	m_overlayDepthOn = on;
	m_overlayDepth = on ? depth : 0.0f;
	ShaderClass *shader = m_2DRender->Get_Shader();
	shader->Set_Depth_Compare( on ? ShaderClass::PASS_LEQUAL : ShaderClass::PASS_ALWAYS );
	shader->Set_Depth_Mask( on ? ShaderClass::DEPTH_WRITE_ENABLE : ShaderClass::DEPTH_WRITE_DISABLE );
	m_2DRender->Set_Z_Value( m_overlayDepth );

}  // end setOverlayDepth

// W3DDisplay::replayShifted ==================================================
/** The 2D renderer turns a corner into screen space as it is added, so a coordinate range moved by
	* the shift moves every quad the list adds; strings add the shift themselves (getReplayShift). */
//=============================================================================
void W3DDisplay::replayShifted( DrawCalls &calls, Int dx, Int dy, Real scale )
{
	if( dx == 0 && dy == 0 && scale == 1.0f )
	{
		replay( calls );
		return;
	}
	flush2D();
	shiftReplay( dx, dy, scale );
	replay( calls );
	flush2D();
	shiftReplay( 0, 0, 1.0f );

}  // end replayShifted

void W3DDisplay::shiftReplay( Int dx, Int dy, Real scale )
{
	if( scale == 1.0f )
		m_2DRender->Set_Coordinate_Range( RectClass( -dx, -dy, (Real)getWidth() - dx, (Real)getHeight() - dy ) );
	else
		m_2DRender->Set_Coordinate_Range( RectClass( -dx / scale, -dy / scale, ((Real)getWidth() - dx) / scale, ((Real)getHeight() - dy) / scale ) );
	m_replayShift.x = dx;
	m_replayShift.y = dy;
	m_replayScale = scale;
}

// W3DDisplay::layAhead =======================================================
/** (G377) See Display::layAhead.  With the whole map in view the bars, the lines and the numbers over the units took the main thread more
	* than a millisecond when their turn came, right after it had stood for longer than that waiting for the plan of the units.  Every
	* call here ends in the 2D renderer's Render, which lays its corners by (Render2DClass::Begin_Ahead); a late one cuts the row. */
//=============================================================================
Bool W3DDisplay::layAhead( DrawCalls &calls, const std::vector< size_t > &late, Int dx, Int dy, Real scale, Int list )
{
	AheadList &laid = m_aheadLists[ list ];
	laid.late.clear();
	waitForAheadJoin();
	if( isRecording() || m_batch2D || m_batch2DOpen || !Render2DClass::Begin_Ahead( list != 0 ) )
		return FALSE;
	laid.from = Render2DClass::Ahead_Parts();
	shiftReplay( dx, dy, scale );
	m_batch2D = TRUE;
	size_t next = 0;
	for( size_t i = 0; i < calls.size(); ++i )
	{
		if( next == late.size() || late[ next ] != i )
		{
			calls[ i ]();
			continue;
		}
		++next;
		flush2D();
		AheadLate one;
		one.call = i;
		one.part = Render2DClass::Cut_Ahead();
		one.depthOn = m_overlayDepthOn;
		one.depth = m_overlayDepth;
		laid.late.push_back( one );
	}
	flush2D();
	m_batch2D = FALSE;
	shiftReplay( 0, 0, 1.0f );
	laid.shift.x = dx;
	laid.shift.y = dy;
	laid.scale = scale;
	const Bool kept = Render2DClass::End_Ahead( laid.from );
	laid.to = Render2DClass::Ahead_Parts();
	if( !kept )
		laid.late.clear();
	return kept;

}  // end layAhead

// W3DDisplay::joinAhead ======================================================
/** (G416) Which piece may go into which earlier draw was a third of the main thread's time for what lies over the world, and it is drawn only
	* when all of the scene is: the third hand finds it out meanwhile, behind the shadows and the pools. */
//=============================================================================
static void joinAheadTask( void * )
{
	Render2DClass::Join_Ahead();
}

void W3DDisplay::joinAhead( void )
{
	waitForAheadJoin();
	if( SideJobs::isReady() && ( TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_JOINED_HERE ) == 0 && Render2DClass::Begin_Join_Ahead() )
		m_aheadJoin = SideJobs::start( joinAheadTask, NULL, SideJobs::THIRD_HAND, "joined" );
}

void W3DDisplay::waitForAheadJoin( void )
{
	if( m_aheadJoin != 0 )
		SideJobs::waitFor( m_aheadJoin );
	m_aheadJoin = 0;
}

// W3DDisplay::drawAhead ======================================================
//=============================================================================
void W3DDisplay::drawAhead( DrawCalls &calls, Int list )
{
	waitForAheadJoin();
	AheadList &laid = m_aheadLists[ list ];
	const Bool depthOn = m_overlayDepthOn;		// as the list left it
	const Real depth = m_overlayDepth;
	Int part = laid.from;
	for( size_t l = 0; l < laid.late.size(); ++l )
	{
		const AheadLate &one = laid.late[ l ];
		for( ; part < one.part; ++part )
			Render2DClass::Draw_Ahead( part );
		setOverlayDepth( one.depthOn, one.depth );
		shiftReplay( laid.shift.x, laid.shift.y, laid.scale );
		calls[ one.call ]();
		flush2D();
		shiftReplay( 0, 0, 1.0f );
	}
	for( ; part < laid.to; ++part )
		Render2DClass::Draw_Ahead( part );
	setOverlayDepth( depthOn, depth );
	laid.late.clear();
	laid.to = laid.from;

}  // end drawAhead

// W3DDisplay::drawLine =======================================================
/** draw a line on the display in pixel coordinates with the specified color */
//=============================================================================
void W3DDisplay::drawLine( Int startX, Int startY,
													 Int endX, Int endY,
													 Real lineWidth,
													 UnsignedInt lineColor )
{
	if( isRecording() ) { record( [=]() { drawLine( startX, startY, endX, endY, lineWidth, lineColor ); } ); return; }

	if( setup2D( NULL, TRUE ) )
		m_2DRender->Enable_Texturing( FALSE );
	m_2DRender->Add_Line( Vector2( startX, startY ), Vector2( endX, endY ),
												lineWidth, lineColor );
	finish2D();

}  // end drawLine

// W3DDisplay::drawLine =======================================================
/** draw a line on the display in pixel coordinates with the specified color */
//=============================================================================
void W3DDisplay::drawLine( Int startX, Int startY, 
													 Int endX, Int endY, 
													 Real lineWidth,
													 UnsignedInt lineColor1,UnsignedInt lineColor2 )
{
	if( isRecording() ) { record( [=]() { drawLine( startX, startY, endX, endY, lineWidth, lineColor1, lineColor2 ); } ); return; }

	if( setup2D( NULL, TRUE ) )
		m_2DRender->Enable_Texturing( FALSE );
	m_2DRender->Add_Line( Vector2( startX, startY ), Vector2( endX, endY ),
												lineWidth, lineColor1, lineColor2 );
	finish2D();

}  // end drawLine


// W3DDisplay::drawOpenRect ===================================================
//=============================================================================
void W3DDisplay::drawOpenRect( Int startX, Int startY, Int width, Int height,
															 Real lineWidth, UnsignedInt lineColor )
{
	if( isRecording() ) { record( [=]() { drawOpenRect( startX, startY, width, height, lineWidth, lineColor ); } ); return; }

	if (m_isClippedEnabled)
	{
		ICoord2D start, end, returnStart, returnEnd;
		start.x = startX;
		start.y = startY;

		end.x = start.x;
		end.y = start.y + height;
		if(ClipLine2D(&start, &end, &returnStart, &returnEnd, &m_clipRegion ))
			drawLine( returnStart.x, returnStart.y, returnEnd.x, returnEnd.y, lineWidth, lineColor);
			
		end.x = start.x + width;
		end.y = start.y;
		if(ClipLine2D(&start, &end, &returnStart, &returnEnd, &m_clipRegion ))
			drawLine( returnStart.x, returnStart.y, returnEnd.x, returnEnd.y, lineWidth, lineColor);

		start.x = startX + width;
		start.y = startY;
		end.x = start.x;
		end.y = start.y + height;
		if(ClipLine2D(&start, &end, &returnStart, &returnEnd, &m_clipRegion ))
			drawLine( returnStart.x, returnStart.y, returnEnd.x, returnEnd.y, lineWidth, lineColor);

		start.x = startX;
		start.y = startY + height;
		end.x = start.x + width;
		end.y = start.y;
		if(ClipLine2D(&start, &end, &returnStart, &returnEnd, &m_clipRegion ))
			drawLine( returnStart.x, returnStart.y, returnEnd.x, returnEnd.y, lineWidth, lineColor);
	}
	else
	{
		if( setup2D( NULL, TRUE ) )
			m_2DRender->Enable_Texturing( FALSE );

		m_2DRender->Add_Outline( RectClass( startX, startY,
																				startX + width, startY + height ),
														 lineWidth, lineColor );

		finish2D();
	}

}  // end drawOpenRect

// W3DDisplay::drawFillRect ===================================================
//=============================================================================
void W3DDisplay::drawFillRect( Int startX, Int startY, Int width, Int height,
															 UnsignedInt color )
{
	if( isRecording() ) { record( [=]() { drawFillRect( startX, startY, width, height, color ); } ); return; }

	if( setup2D( NULL, TRUE ) )
		m_2DRender->Enable_Texturing( FALSE );
	m_2DRender->Add_Rect( RectClass( startX, startY,
																	 startX + width, startY + height ),
												0, 0, color );

	finish2D();

}  // end drawFillRect

// W3DDisplay::drawLines ======================================================
/** (G416) What an aircraft leaves on the ground was a call a line, each of them recorded, kept and set up by itself. */
//=============================================================================
void W3DDisplay::drawLines( const ScreenLine *lines, Int count )
{
	if( count <= 0 )
		return;
	if( isRecording() ) { record( [ this, kept = std::vector< ScreenLine >( lines, lines + count ) ]() { drawLines( &kept[ 0 ], (Int)kept.size() ); } ); return; }

	if( setup2D( NULL, TRUE ) )
		m_2DRender->Enable_Texturing( FALSE );
	for( Int i = 0; i < count; ++i )
		m_2DRender->Add_Line( Vector2( lines[ i ].from.x, lines[ i ].from.y ), Vector2( lines[ i ].to.x, lines[ i ].to.y ), lines[ i ].width, lines[ i ].color );
	finish2D();

}  // end drawLines

void W3DDisplay::drawFillRects( const ScreenFill *boxes, Int count )
{
	if( count <= 0 )
		return;
	if( isRecording() ) { record( [ this, kept = std::vector< ScreenFill >( boxes, boxes + count ) ]() { drawFillRects( &kept[ 0 ], (Int)kept.size() ); } ); return; }

	if( setup2D( NULL, TRUE ) )
		m_2DRender->Enable_Texturing( FALSE );
	for( Int i = 0; i < count; ++i )
		m_2DRender->Add_Rect( RectClass( boxes[ i ].x, boxes[ i ].y, boxes[ i ].x + boxes[ i ].width, boxes[ i ].y + boxes[ i ].height ), 0, 0, boxes[ i ].color );
	finish2D();

}  // end drawFillRects

void W3DDisplay::drawRectClock(Int startX, Int startY, Int width, Int height, Int percent, UnsignedInt color)
{
	if( isRecording() ) { record( [=]() { drawRectClock( startX, startY, width, height, percent, color ); } ); return; }
	// sanity
	if(percent < 1 || percent > 100)
		return;

	if( setup2D( NULL, TRUE ) )
		m_2DRender->Enable_Texturing( FALSE );

// The rectanges are numberd as follows
//(x,y)	|---------|
//			| 4  | 1  |
//			|----+----|
//			| 3  | 2  |
//			|---------| (x + width, y + width)
//	
	// we're done, lets just draw one rectangle for it all.
	if(percent == 100)
	{
		addRect2D(RectClass( startX, startY, 
																		startX + width, startY + height), 0,0, color);
	}
	else if( percent> 75)
	{
		//rectangle #1 & 2
		addRect2D(RectClass( startX + width/2, startY, 
																		startX + width, startY + height), 0,0, color);
		// rectangle #3
		addRect2D(RectClass( startX, startY + height/2, 
																		startX + width/2, startY + height), 0,0, color);
		// draw the part of rectangle 4
		Real remain = percent - 75;
		if(remain > 12)
		{
			//draw the full triangle
			addTri2D(Vector2(startX, startY), 
													Vector2(startX, startY + height/2),
													Vector2(startX + width/2, startY + height/2),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
			
			// draw the part of triangle
			Real percentDraw = (Real)(remain - 12)/ 13;
			addTri2D(Vector2(startX, startY), 
													Vector2(startX + width/2, startY + height/2),
													Vector2(startX + (width/2 * percentDraw), startY),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}
		else
		{
			// draw the part of triangle
			Real percentDraw = (Real)(remain)/ 12;
			addTri2D(Vector2(startX, startY + height/2 - (height/2 * percentDraw)), 
													Vector2(startX, startY + height/2),
													Vector2(startX + width/2, startY + height/2),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}

	}
	else if( percent > 50)
	{
		//rectangle #1 & 2
		addRect2D(RectClass( startX + width/2, startY, 
																		startX + width, startY + height), 0,0, color);
		// draw the part of rectangle 3
		Real remain = percent - 50;
		if(remain > 12)
		{
			//draw the full triangle
			addTri2D(Vector2(startX + width/2, startY + height/2), 
													Vector2(startX, startY + height),
													Vector2(startX + width/2, startY + height),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
			
			// draw the part of triangle
			Real percentDraw = (Real)(remain - 12)/ 13;
			addTri2D(Vector2(startX, startY + height - (height/2 * percentDraw)), 
													Vector2(startX, startY + height),
													Vector2(startX + width/2, startY + height/2),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}
		else
		{
			// draw the part of triangle
			Real percentDraw = (Real)(remain)/ 12;
			addTri2D(Vector2(startX + width/2, startY + height),  
													Vector2(startX + width/2, startY + height/2),
													Vector2(startX + width/2 - ( width/2 * percentDraw), startY + height),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}
	}
	else if(percent > 25)
	{
		// rectangel #1
		addRect2D(RectClass( startX + width/2, startY, 
																		startX + width, startY + height/2), 0,0, color);
		// draw the part of rectangle 2
		Real remain = percent - 25;
		if(remain > 12)
		{
			//draw the full triangle
			addTri2D(Vector2(startX + width/2, startY + height/2), 
													Vector2(startX + width, startY + height),
													Vector2(startX + width, startY + height/2),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
			
			// draw the part of triangle
			Real percentDraw = (Real)(remain - 12)/ 13;
			addTri2D(Vector2(startX + width/2, startY + height/2), 
													Vector2(startX + width - (width/2 * percentDraw), startY + height),
													Vector2(startX + width, startY + height),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}
		else
		{
			// draw the part of triangle
			Real percentDraw = (Real)(remain)/ 12;
			addTri2D(Vector2(startX + width, startY + height/2),  
													Vector2(startX + width/2, startY + height/2),
													Vector2(startX + width, startY + height/2 + ( height/2 * percentDraw)),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}
	}
	else
	{
				// draw the part of rectangle 1
		
		if(percent > 12)
		{
			//draw the full triangle
			addTri2D(Vector2(startX + width/2, startY), 
													Vector2(startX + width/2, startY + height/2),
													Vector2(startX + width, startY),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
			
			// draw the part of triangle
			Real percentDraw = (Real)(percent - 12)/ 13;
			addTri2D(Vector2(startX + width, startY),
													Vector2(startX + width/2, startY + height/2), 
													Vector2(startX + width, startY + (height/2 * percentDraw)),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}
		else
		{
			// draw the part of triangle
			Real percentDraw = (Real)(percent)/ 12;
			addTri2D(Vector2(startX + width/2, startY),  
													Vector2(startX + width/2, startY + height/2),
													Vector2(startX + width/2 + (width/2 * percentDraw), startY ),
													Vector2(0,0),Vector2(0,0),Vector2(0,0),color);
		}
	}

	finish2D();

}


//--------------------------------------------------------------------------------------------------------------------
// W3DDisplay::drawRemainingRectClock
// Variation added by Kris -- October 2002
// This version will overlay a clock progress from the specified percentage to 100%. Essentially, this function will
// "reveal" an icon as it progresses towards completion.
//--------------------------------------------------------------------------------------------------------------------
void W3DDisplay::drawRemainingRectClock(Int startX, Int startY, Int width, Int height, Int percent, UnsignedInt color)
{
	if( isRecording() ) { record( [=]() { drawRemainingRectClock( startX, startY, width, height, percent, color ); } ); return; }
	// sanity
	if( percent < 0 || percent > 99 )
		return;

	if( setup2D( NULL, TRUE ) )
		m_2DRender->Enable_Texturing( FALSE );

// The rectanges are numbered as follows
//(x,y)	|---------|
//			| 4  | 1  |
//			|----+----|
//			| 3  | 2  |
//			|---------| (x + width, y + width)
//	

	Int midX = startX + width/2;
	Int midY = startY + height/2;
	Int endX = startX + width;
	Int endY = startY + height;
	Int halfWidth = width/2;
	Int halfHeight = height/2;

	if( percent == 0 )
	{
		// We just started, so draw the entire remaining rectangle.
		// #1, #2, #3, and #4
		addRect2D( RectClass( startX, startY, endX, endY ), 0, 0, color );
	}
	else if( percent < 25 )
	{
		//1-25%
		//-----

		//Rectangle #3 & 4
		addRect2D( RectClass( startX, startY, midX, endY ), 0, 0, color );
		
		//Rectangle #2
		addRect2D( RectClass( midX, midY, endX, endY ), 0, 0, color );

		//Handle rectangle #1 than needs partial rendering.
		if( percent < 13 )
		{
			//1-12%
  		//-----

			//Draw the 2nd half of rectangle #1
			addTri2D( Vector2( midX, midY ), Vector2( endX, midY ), Vector2( endX, startY ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );

			//Draw the last part of the 1st portion of rectangle #1
			Real percentDraw = (Real)( 13 - percent ) / 13;
			addTri2D( Vector2( midX, midY ), Vector2( endX, startY ), Vector2( endX - halfWidth * percentDraw, startY ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
		else
		{
			//13-24%
			//------

			//Draw the last part of the 2nd half of rectangle #1
			Real percentDraw = (Real)( percent - 13 ) / 12;
			addTri2D( Vector2( midX, midY ), Vector2( endX, midY ), Vector2( endX, startY + halfHeight * percentDraw ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
	}
	else if( percent < 50 )
	{
		//25-49%
		//------

		//rectangle #3 & 4
		addRect2D( RectClass( startX, startY, midX, endY ), 0, 0, color );

		//Handle rectangle #2 that needs partial rendering.
		if( percent < 38 )
		{
			//25-37%
  		//-----

			//Draw the 2nd half of rectangle #2
			addTri2D( Vector2( midX, midY ), Vector2( midX, endY ), Vector2( endX, endY ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );

			//Draw the last part of the 1st portion of rectangle #2
			Real percentDraw = (Real)( percent - 25 ) / 13;
			addTri2D( Vector2( midX, midY ), Vector2( endX, endY ), Vector2( endX, midY + halfHeight * percentDraw ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
		else
		{
			//38-49%
			//------

			//Draw the last part of the 2nd half of rectangle #1
			Real percentDraw = (Real)( percent - 38 ) / 12;
			addTri2D( Vector2( midX, midY ), Vector2( midX, endY ), Vector2( endX - halfWidth * percentDraw, endY ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
	}
	else if( percent < 75 )
	{
		//50-74%
		//------

		//Rectangle #4
		addRect2D( RectClass( startX, startY, midX, midY ), 0, 0, color );

		//Handle rectangle #3 that needs partial rendering.
		if( percent < 63 )
		{
			//50-62%
  		//-----

			//Draw the 2nd half of rectangle #3
			addTri2D( Vector2( midX, midY ), Vector2( startX, midY ), Vector2( startX, endY ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );

			//Draw the last part of the 1st portion of rectangle #3
			Real percentDraw = (Real)( percent - 50 ) / 13;
			addTri2D( Vector2( midX, midY ), Vector2( startX, endY ), Vector2( midX - halfWidth * percentDraw, endY ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
		else
		{
			//62-74%
			//------

			//Draw the last part of the 2nd half of rectangle #3
			Real percentDraw = (Real)( percent - 62 ) / 12;
			addTri2D( Vector2( midX, midY ), Vector2( startX, midY ), Vector2( startX, endY - halfHeight * percentDraw ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
	}
	else
	{
		//75-99%
		//------
		
		//Handle rectangle #4 that needs partial rendering.
		if( percent < 87 )
		{
			//75-87%
  		//-----

			//Draw the 2nd half of rectangle #4
			addTri2D( Vector2( midX, midY ), Vector2( midX, startY ), Vector2( startX, startY ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );

			//Draw the last part of the 1st portion of rectangle #4
			Real percentDraw = (Real)( percent - 75 ) / 13;
			addTri2D( Vector2( midX, midY ), Vector2( startX, startY ), Vector2( startX, midY - halfHeight * percentDraw ), 
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
		else
		{
			//88-99%
			//------

			//Draw the last part of the 2nd half of rectangle #4
			Real percentDraw = (Real)( percent - 88 ) / 12;
			addTri2D( Vector2( midX, midY ), Vector2( midX, startY ), Vector2( startX + halfWidth * percentDraw, startY ),
													 Vector2( 0, 0 ), Vector2( 0, 0 ), Vector2( 0, 0 ), color );
		}
	}

	finish2D();
}


// W3DDisplay::drawImage ======================================================
/** Draws an images at the screen coordinates and keeps it within the end
	* screen coords specified */
//=============================================================================
void W3DDisplay::drawImage( const Image *image, Int startX, Int startY, 
														Int endX, Int endY, Color color, DrawImageMode mode)
{

	// sanity
	if( image == NULL )
		return;
	if( isRecording() ) { record( [=]() { drawImage( image, startX, startY, endX, endY, color, mode ); }, mode == DRAW_IMAGE_GRAYSCALE ); return; }

	// !!
	// Remember to update the GUIEditDisplay::drawImage when you make
	// changes to this, it technically uses W3D code to render itself,
	// but it not derived on the W3DDisplay
	// !!

	const Region2D *uv = image->getUV();

	Bool doAlphaReset=FALSE;

	//
	// only the plain alpha mode - what nearly every image is drawn in - can share a batch: the
	// others leave the renderer in a state of their own and have to put it back afterwards.
	//
	if( setup2D( image, mode == DRAW_IMAGE_ALPHA ) )
	{
		m_2DRender->Enable_Texturing( TRUE );

		///@todo: Why are we alpha blending all images?  Reduces our fillrate. -MW
		switch (mode)
		{
			case DRAW_IMAGE_ALPHA:	//nothing to do since alpha is the default state
				break;
			case DRAW_IMAGE_GRAYSCALE:
				m_2DRender->Enable_Grayscale(true);
				break;
			case DRAW_IMAGE_ADDITIVE:
				m_2DRender->Enable_Additive(true);
				doAlphaReset = TRUE;
				break;
			case DRAW_IMAGE_SOLID:
				m_2DRender->Enable_Additive(false);
				m_2DRender->Enable_Alpha(false);
				doAlphaReset = TRUE;
			default:
				break;
		}

		// if we have raw texture data we will use it, otherwise we are referencing filenames
		if( BitTest( image->getStatus(), IMAGE_STATUS_RAW_TEXTURE ) )
			m_2DRender->Set_Texture( (TextureClass *)(image->getRawTextureData()) );
		else
			m_2DRender->Set_Texture( image->getFilename().str() );
	}

	RectClass screen_rect(startX,startY,endX,endY);
	RectClass uv_rect(uv->lo.x,uv->lo.y,uv->hi.x,uv->hi.y);

	if (m_isClippedEnabled)
	{	//need to clip this quad to clip rectangle

		//
		//	Check for completely clipped
		//
		if (	endX <= m_clipRegion.lo.x ||
				endY <= m_clipRegion.lo.y)
		{
			return;	//nothing to render
		} else {
			RectClass clipped_rect;
			RectClass clipped_uv_rect;

			if( BitTest( image->getStatus(), IMAGE_STATUS_ROTATED_90_CLOCKWISE ) )
			{

	
				//
				//	Clip the polygons to the specified area
				//
				
				clipped_rect.Left		= __max (screen_rect.Left, m_clipRegion.lo.x);
				clipped_rect.Right	= __min (screen_rect.Right, m_clipRegion.hi.x);
				clipped_rect.Top		= __max (screen_rect.Top, m_clipRegion.lo.y);
				clipped_rect.Bottom	= __min (screen_rect.Bottom, m_clipRegion.hi.y);

				//
				//	Clip the texture to the specified area
				//
				
				float percent				= ((clipped_rect.Left - screen_rect.Left) / screen_rect.Width ());
				clipped_uv_rect.Top		= uv_rect.Top + (uv_rect.Height () * percent);

				percent						= ((clipped_rect.Right - screen_rect.Left) / screen_rect.Width ());
				clipped_uv_rect.Bottom	= uv_rect.Top + (uv_rect.Height () * percent);

				percent						= ((clipped_rect.Top - screen_rect.Top) / screen_rect.Height ());
				clipped_uv_rect.Right	= uv_rect.Right - (uv_rect.Width () * percent);

				percent						= ((clipped_rect.Bottom - screen_rect.Top) / screen_rect.Height ());
				clipped_uv_rect.Left		= uv_rect.Right - (uv_rect.Width () * percent);
			}
			else

			{
			
				//
				//	Clip the polygons to the specified area
				//
				
				clipped_rect.Left		= __max (screen_rect.Left, m_clipRegion.lo.x);
				clipped_rect.Right	= __min (screen_rect.Right, m_clipRegion.hi.x);
				clipped_rect.Top		= __max (screen_rect.Top, m_clipRegion.lo.y);
				clipped_rect.Bottom	= __min (screen_rect.Bottom, m_clipRegion.hi.y);

				//
				//	Clip the texture to the specified area
				//
				
				float percent				= ((clipped_rect.Left - screen_rect.Left) / screen_rect.Width ());
				clipped_uv_rect.Left		= uv_rect.Left + (uv_rect.Width () * percent);

				percent						= ((clipped_rect.Right - screen_rect.Left) / screen_rect.Width ());
				clipped_uv_rect.Right	= uv_rect.Left + (uv_rect.Width () * percent);

				percent						= ((clipped_rect.Top - screen_rect.Top) / screen_rect.Height ());
				clipped_uv_rect.Top		= uv_rect.Top + (uv_rect.Height () * percent);

				percent						= ((clipped_rect.Bottom - screen_rect.Top) / screen_rect.Height ());
				clipped_uv_rect.Bottom	= uv_rect.Top + (uv_rect.Height () * percent);
			}

			//
			//	Use the clipped rectangles to render
			//
			screen_rect = clipped_rect;
			uv_rect		= clipped_uv_rect;
		}
	}

	// if rotated 90 degrees clockwise we have to adjust the uv coords
	if( BitTest( image->getStatus(), IMAGE_STATUS_ROTATED_90_CLOCKWISE ) )
	{

		addTri2D( Vector2( screen_rect.Left, screen_rect.Top ), 
												 Vector2( screen_rect.Left, screen_rect.Bottom ),
												 Vector2( screen_rect.Right, screen_rect.Top ),
												 Vector2( uv_rect.Right, uv_rect.Top),
												 Vector2( uv_rect.Left, uv_rect.Top),
												 Vector2( uv_rect.Right, uv_rect.Bottom ),
												 color );

		addTri2D( Vector2( screen_rect.Right, screen_rect.Bottom ),
												 Vector2( screen_rect.Right, screen_rect.Top ),
												 Vector2( screen_rect.Left, screen_rect.Bottom ),
												 Vector2( uv_rect.Left, uv_rect.Bottom ),
												 Vector2( uv_rect.Right, uv_rect.Bottom ),
												 Vector2( uv_rect.Left, uv_rect.Top ),
												 color );

	}  // end if
	else
	{

		// just draw as normal
		addQuad2D( screen_rect, uv_rect, color );

	}  // end else

	finish2D();

	//reset to default states for next time this method is called.
	if( mode != DRAW_IMAGE_ALPHA )
	{
		m_2DRender->Enable_Grayscale(false);	//never leave it in this mode
		if (doAlphaReset)
			m_2DRender->Enable_Alpha(true);
	}

}  // end drawImage

//============================================================================
// W3DDisplay::createVideoBuffer
//============================================================================

VideoBuffer*	W3DDisplay::createVideoBuffer( void )
{
	VideoBuffer::Type format = VideoBuffer::TYPE_UNKNOWN;

	/// @todo query video player for supported formats - we assume bink formats here

	// first try to use the native format

	WW3DFormat displayFormat = DX8Wrapper::getBackBufferFormat();

	if ( DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( displayFormat ))
	{
		format = W3DVideoBuffer::W3DFormatToType( displayFormat );
	}

	if ( format == VideoBuffer::TYPE_UNKNOWN )
	{
		if ( DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( WW3D_FORMAT_X8R8G8B8 ))
		{
			format = VideoBuffer::TYPE_X8R8G8B8;
		}
		else if ( DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( WW3D_FORMAT_R8G8B8 ))
		{
			format = VideoBuffer::TYPE_R8G8B8;
		}
		else if ( DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( WW3D_FORMAT_R5G6B5 ))
		{
			format = VideoBuffer::TYPE_R5G6B5;
		}
		else if ( DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( WW3D_FORMAT_X1R5G5B5 ))
		{
			format = VideoBuffer::TYPE_X1R5G5B5;
		}
		else
		{
			// card does not support any of the formats we need
			return NULL;
		}
	}
	// on low mem machines, render every video in 16bit except for the EA Logo movie.
	// The low-memory half of that test is commented out right there, so this fires on
	// every machine - and it used to fire even when the device had just told us it does
	// not support R5G6B5, handing the video player a format it cannot create.
	if( !TheGlobalData->m_playIntro//&& TheGameLODManager && (!TheGameLODManager->didMemPass() || W3DShaderManager::getChipset() == DC_GEFORCE2))
			&& DX8Wrapper::Get_Current_Caps()->Support_Texture_Format( WW3D_FORMAT_R5G6B5 ) )
		format = VideoBuffer::TYPE_R5G6B5;

	W3DVideoBuffer *buffer = NEW W3DVideoBuffer( format );

	return buffer;
}


//============================================================================
// W3DDisplay::drawVideoBuffer
//============================================================================

//=============================================================================
/** Mirror Madness, 2026-11-27: a camera of its own goes round
	* the aircraft carrier as it sinks, shown in the radar window instead of
	* the map; it never takes hold of the player's camera, and one turn takes
	* slightly longer than the ship's sinking; its shape is the radar window's.
	* The scene is drawn from that camera into a texture of its own before the frame, as the water's mirror
	* is, and the radar window's draw (W3DLeftHUDDraw) puts the texture there while it lasts.  What it films
	* is client state only: the wreck's drawable (map.ini MM_OlympiaWreck, which shows RUBBLE from the
	* frame it goes down) and the synced logic frame; nothing of the game's is read or changed. */
//=============================================================================
static const Real MM_PIP_ORBIT_SECONDS = 40.0f;		///< one turn: her sinking is 1000 frames at 30 a second, 33.3 s
static const Real MM_PIP_DISTANCE = 390.0f;				///< out from her middle
static const Real MM_PIP_HEIGHT = 510.0f;					///< over her base: looking down at the sea; the view's corners reach no more than 850 from her
																									///< either way, inside the map (on station she is 925 from its nearest edge, Level 1's east)
static const Real MM_PIP_AIM_HEIGHT = 30.0f;			///< at her middle, a little over the water
static const Real MM_PIP_FOV = DEG_TO_RADF( 62.0f );	///< across
static const Int MM_PIP_TEXTURE_SIZE = 512;
/* mm26 (2026-11-27): her groups' arrival, in the same window.  Once all of her carriers that came are inside
	 the map's border, each group's carrier in turn, in the order they came in, is filmed head on from low over the water:
	 the camera waits close in front of her bow - MM_PIP_ARRIVAL_BOW_GAP, 40% closer than at first - and she
	 sails almost into it for MM_PIP_ARRIVAL_SECONDS; then it swings quickly over to the next group, and the next.  Her
	 sinking, when it comes, goes first.  Client state only, as the sinking's: a loaded game whose carriers are already
	 in shows no arrival. */
static const Real MM_PIP_ARRIVAL_SECONDS = 6.0f;			///< she sails 180 towards the camera, ending 40 short of it
static const Real MM_PIP_ARRIVAL_ZOOM_SECONDS = 1.2f;	///< the swing over to the next group
static const Real MM_PIP_ARRIVAL_BOW_GAP = 220.0f;		///< the camera this far ahead of her bow as each shot begins (it was 366)
static const Real MM_PIP_ARRIVAL_HEIGHT = 55.0f;			///< and this high over her base, a little over her bow
static const Real MM_PIP_ARRIVAL_AIM_AHEAD = 70.0f;		///< looking at her, a little ahead of her middle
static const Real MM_PIP_ARRIVAL_AIM_HEIGHT = 40.0f;
static const Real MM_PIP_HALF_LENGTH = 283.72f;			///< her hull, from her middle (AIUpdate.cpp)
static const Real MM_PIP_HALF_WIDTH = 84.046f;
static const Int MM_PIP_GROUPS = 3;
static TextureClass *s_mmPipTexture = NULL;
static CameraClass *s_mmPipCamera = NULL;
static DrawableID s_mmPipWreck = INVALID_DRAWABLE_ID;
static UnsignedInt s_mmPipStart = 0;							///< the logic frame she was first seen going down
static Bool s_mmPipLive = FALSE;
static Bool s_mmOlympiaPipFilmed = FALSE;		///< (G63) the Olympia's film (not Kwai's) was drawn the last frame, from s_mmPipEyeNow
static UnsignedInt s_mmOlympiaPipDrawsLogged = 0;	///< (G63) the logic frame of the last MM OLYMPIA PIP DRAWS line
static Real s_mmPipAspect = 1.4f;									///< the radar window's width over its height, from its last draw
static DrawableID s_mmPipCarrier[ MM_PIP_GROUPS + 1 ];	///< each group's carrier, as last seen
static UnsignedInt s_mmPipEntered[ MM_PIP_GROUPS + 1 ];	///< the logic frame she first showed inside the border, 0 not yet
static Bool s_mmPipAllIn[ MM_PIP_GROUPS + 1 ];				///< all of her inside it
static Bool s_mmPipInBefore[ MM_PIP_GROUPS + 1 ];			///< first seen already inside (a loaded game): no arrival of hers to show
static Bool s_mmPipGone[ MM_PIP_GROUPS + 1 ];				///< seen, and gone since
static UnsignedInt s_mmPipArrivalStart = 0;						///< the frame the arrival began, 0 not yet
static UnsignedInt s_mmPipLastFrame = 0;
static Int s_mmPipShotEyeFor = -1;									///< the arrival shot whose camera place is s_mmPipShotEye
static Vector3 s_mmPipShotEye( 0.0f, 0.0f, 0.0f );			///< where the camera waits for her through that shot
static Vector3 s_mmPipLastEye( 0.0f, 0.0f, 0.0f );			///< the last shot's camera, where the swing to the next starts
static Vector3 s_mmPipLastTarget( 0.0f, 0.0f, 0.0f );
static UnsignedInt s_mmPipFirstShotFrame = 0;			///< (mm26 scenery) the logic frame the first arrival shot's camera began to wait, 0 none
static Vector3 s_mmPipEyeNow( 0.0f, 0.0f, 0.0f );			///< where the window's camera is, and what it looks at, as last drawn
static Vector3 s_mmPipTargetNow( 0.0f, 0.0f, 0.0f );
static Vector3 s_mmPipFirstShotEye( 0.0f, 0.0f, 0.0f );
static Vector3 s_mmPipFirstShotAim( 0.0f, 0.0f, 0.0f );

/* mm26 (2026-11-27): the arrival's own sound, to make it lively - the jets' roar as they
	 take off from her deck, and the sound the ship makes as she sails.  The game's world sounds are
	 heard from the player's camera, seldom near her then, so what this window films is heard as the window's own:
	 flat, from no place in the world (SpeechReforged.ini, MM_OlympiaPip*), each only as loud as its own volume and
	 the effects slider let it be.  Her engines (EA's battleship loop) and the water at her bow (EA's river) play all
	 through her arrival, louder as she comes at the camera; each of her Raptors that lights its afterburners to take
	 off (MODELCONDITION_JETAFTERBURNER, set in JetAIUpdate) roars once (EA's Raptor afterburner), as loud as it is
	 near the camera.  Client state only, as the window's picture: nothing of the game's is read or changed. */
static const Real MM_PIP_TAKEOFF_NEAR = 600.0f;		///< a take-off this near the window's camera roars at its full volume
static const Real MM_PIP_TAKEOFF_FAR = 1600.0f;		///< and one from farther is not heard
static const Int MM_PIP_BURNERS = 64;
static DrawableID s_mmPipBurning[ MM_PIP_BURNERS ];		///< her Raptors with their afterburners lit at the last look
static Int s_mmPipBurningCount = 0;
struct MMPipLoop
{
	const char *name;
	AudioHandle handle;
	Real level;						///< of its own volume, as last asked for
	UnsignedInt retry;		///< cut off (its channel taken by a line or a reply) or refused: the logic frame to ask again
};
static MMPipLoop s_mmPipEngine = { "MM_OlympiaPipEngine", AHSV_Error, -1.0f, 0 };
static MMPipLoop s_mmPipBow = { "MM_OlympiaPipBowWave", AHSV_Error, -1.0f, 0 };

static Real mmPipClamp01( Real v )
{
	return v < 0.0f ? 0.0f : ( v > 1.0f ? 1.0f : v );
}

static void mmOlympiaPipLoopStop( MMPipLoop *loop )
{
	if( loop->handle >= AHSV_FirstHandle && TheAudio != NULL )
	{
		TheAudio->removeAudioEvent( loop->handle );		// her engines' own wind-down (the loop's decay) plays out
		DEBUG_LOG(( "MM OLYMPIA PIP SOUND frame %u: %s off\n", TheGameLogic ? TheGameLogic->getFrame() : 0, loop->name ));
	}
	loop->handle = AHSV_Error;
	loop->level = -1.0f;
	loop->retry = 0;
}

static void mmOlympiaPipSoundStop( void )
{
	mmOlympiaPipLoopStop( &s_mmPipEngine );
	mmOlympiaPipLoopStop( &s_mmPipBow );
}

/// one of the window's loops, kept playing at this much of its own volume
static void mmOlympiaPipLoop( MMPipLoop *loop, Real level, UnsignedInt now )
{
	if( loop->handle >= AHSV_FirstHandle && !TheAudio->isCurrentlyPlaying( loop->handle ) )
	{
		loop->handle = AHSV_Error;		// cut off, or never given a channel: again in a moment
		loop->level = -1.0f;
		loop->retry = now + LOGICFRAMES_PER_SECOND / 2;
	}
	AudioEventRTS sound( loop->name );
	TheAudio->getInfoForAudioEvent( &sound );
	const AudioEventInfo *info = sound.getAudioEventInfo();
	if( info == NULL )
		return;
	if( loop->handle < AHSV_FirstHandle )
	{
		if( now < loop->retry )
			return;
		sound.setVolume( info->m_volume * level );
		loop->handle = TheAudio->addAudioEvent( &sound );
		loop->level = level;
		if( loop->handle < AHSV_FirstHandle )
			loop->retry = now + LOGICFRAMES_PER_SECOND / 2;		// the effects are off or muted
		DEBUG_LOG(( "MM OLYMPIA PIP SOUND frame %u: %s on at %.0f%% (handle %u)\n", now, loop->name, level * 100.0f, loop->handle ));
		return;
	}
	if( fabsf( level - loop->level ) > 0.01f )
	{
		// EA's adjustVolumeOfPlayingAudio sets the sample's volume as given, without the effects slider: it goes in here
		TheAudio->adjustVolumeOfPlayingAudio( AsciiString( loop->name ), info->m_volume * level * TheAudio->getVolume( AudioAffect_Sound ) );
		loop->level = level;
	}
}

/// the roar of one of her Raptors taking off, as loud as it is near the window's camera
static void mmOlympiaPipTakeoff( const Coord3D *jet, const Vector3 &eye, UnsignedInt now )
{
	const Real dx = jet->x - eye.X, dy = jet->y - eye.Y, dz = jet->z - eye.Z;
	const Real distance = sqrtf( dx * dx + dy * dy + dz * dz );
	const Real level = mmPipClamp01( ( MM_PIP_TAKEOFF_FAR - distance ) / ( MM_PIP_TAKEOFF_FAR - MM_PIP_TAKEOFF_NEAR ) );
	if( level < 0.05f )
		return;
	AudioEventRTS sound( "MM_OlympiaPipTakeoff" );
	TheAudio->getInfoForAudioEvent( &sound );
	const AudioEventInfo *info = sound.getAudioEventInfo();
	if( info == NULL )
		return;
	sound.setVolume( info->m_volume * level );
	const AudioHandle handle = TheAudio->addAudioEvent( &sound );
	DEBUG_LOG(( "MM OLYMPIA PIP SOUND frame %u: take-off %.0f from the camera, at %.0f%% (handle %u)\n", now, distance, level * 100.0f, handle ));
}

static void mmOlympiaPipForget( void )
{
	mmOlympiaPipSoundStop();
	s_mmPipBurningCount = 0;
	for( Int g = 0; g <= MM_PIP_GROUPS; ++g )
	{
		s_mmPipCarrier[ g ] = INVALID_DRAWABLE_ID;
		s_mmPipEntered[ g ] = 0;
		s_mmPipAllIn[ g ] = FALSE;
		s_mmPipInBefore[ g ] = FALSE;
		s_mmPipGone[ g ] = FALSE;
	}
	s_mmPipArrivalStart = 0;
	s_mmPipWreck = INVALID_DRAWABLE_ID;
	s_mmPipShotEyeFor = -1;
	s_mmPipFirstShotFrame = 0;
}

/// the camera's place in front of her bow were her shot to begin now, and where it looks at her
static void mmOlympiaPipArrivalPose( const Drawable *carrier, Vector3 *eye, Vector3 *aim )
{
	const Coord3D *at = carrier->getPosition();
	const Real heading = carrier->getOrientation() - PI;		// her model's bow is where the game puts a ship's stern
	const Real c = cosf( heading );
	const Real s = sinf( heading );
	const Real ahead = MM_PIP_HALF_LENGTH + MM_PIP_ARRIVAL_BOW_GAP;
	eye->Set( at->x + ahead * c, at->y + ahead * s, at->z + MM_PIP_ARRIVAL_HEIGHT );
	aim->Set( at->x + MM_PIP_ARRIVAL_AIM_AHEAD * c, at->y + MM_PIP_ARRIVAL_AIM_AHEAD * s, at->z + MM_PIP_ARRIVAL_AIM_HEIGHT );
}

/// how much of her hull is inside the map's border: 0 none, 1 some, 2 all
static Int mmOlympiaPipInside( const Drawable *carrier )
{
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	const Coord3D *at = carrier->getPosition();
	const Real c = cosf( carrier->getOrientation() );
	const Real s = sinf( carrier->getOrientation() );
	Int in = 0;
	for( Int a = -1; a <= 1; a += 2 )
	{
		for( Int b = -1; b <= 1; b += 2 )
		{
			const Real x = at->x + a * MM_PIP_HALF_LENGTH * c - b * MM_PIP_HALF_WIDTH * s;
			const Real y = at->y + a * MM_PIP_HALF_LENGTH * s + b * MM_PIP_HALF_WIDTH * c;
			if( x >= extent.lo.x && x <= extent.hi.x && y >= extent.lo.y && y <= extent.hi.y )
				++in;
		}
	}
	return in == 0 ? 0 : in == 4 ? 2 : 1;
}

//=============================================================================
/* Mirror Madness mm26 (2026-11-27): the Arctic scenery round the Olympia's
	 sea.  The ground that opens up can be seen, and past the map's edge it is not
	 black: a wide ocean with icebergs of many sizes and shapes that move a little in
	 the water, some more than others and all very slowly, the water round them light
	 blue; icebergs and mountains in the background, an Arctic daylight sky, and
	 gulls that cross the map, by the camera above all in the first arrival shot.
	 A map's folder may hold MMScenery.txt (olympia.py writes it for Granger's Mirror Madness maps); without one none of
	 this exists.  Its lines:
		 sky <model> <radius>				a part of the sky round the camera, drawn as far out as the radius
		 seaview <x0> <y0> <x1> <y1>		past the map's edge, in this box, the sea is seen (GameClient.h MMSeaView)
		 berg <model> <halo|-> <x> <y> <z> <yaw> <scale> <drift> <drift s> <phase> <turn> <turn s> <bob>
		 gull <model>						the gulls' model (bones WINGL, WINGR)
		 flock <birds> <x0> <y0> <x1> <y1> <height> <speed> <start s> <every s> <seed>
		 roam <birds> <cx> <cy> <rx> <ry> <tilt deg> <wobble> <height> <speed> <phase 0-1> <seed>
		                                     a flock that keeps flying round a lazy loop: an
		                                     ellipse with a little of its second harmonic
		 camflock <birds> <seed>				the flock past the first arrival shot's camera (mmOlympiaPipRender)
		 show border						(mm27, Kwai's land, 2026-11-28) shown once the map's border shroud is off
		                                     (DISABLE_BORDER_SHROUD, the enrage's reveal), not with the second border
	 Everything here is client state only: render objects in the scene with no drawable and no object, placed each
	 frame by the logic's clock, so a replay shows them the same way and nothing of the game's is read or changed.
	 None of it is shown before the sea is open (the map's second border), nor the sea past the edge. */
//=============================================================================
struct MMSceneryBerg
{
	RenderObjClass *body;
	RenderObjClass *halo;
	Real x, y, z, yaw, drift, driftSeconds, phase, turn, turnSeconds, bob;
};
struct MMSceneryFlock
{
	Int birds;
	Real x0, y0, x1, y1, height, speed, start, every;
	UnsignedInt seed;
	Bool camera;
	Bool roam;					///< round its loop for good: centre (x0, y0), radii (x1, y1), turned by tilt, start = phase
	Real tilt, wobble;
	std::vector< RenderObjClass * > gulls;
	std::vector< Int > wingL, wingR;
	std::vector< Int > tipL, tipR;		///< (fish) bones TIPL and TIPR, if the model has them
	std::vector< Real > along, across, up, phase, glide;
	Bool shown;
};
static Bool s_mmSceneryRead = FALSE;
static AsciiString s_mmSceneryMap;
static std::vector< RenderObjClass * > s_mmScenerySky;
static Real s_mmScenerySkyRadius = 0.0f;
static std::vector< MMSceneryBerg > s_mmSceneryBergs;
static std::vector< MMSceneryFlock > s_mmSceneryFlocks;
static AsciiString s_mmSceneryGull;
static Int s_mmScenerySeaBoxes = 0;
static Real s_mmScenerySeaBox[ MMSeaView::MAX_BOXES ][ 4 ];
static Bool s_mmSceneryShown = FALSE;
static Bool s_mmSceneryWithBorder = FALSE;	///< (mm27) "show border": shown when the border shroud is cleared
/// (look) What a map's own MMScenery.txt says about how the map is drawn: "look <what> <number>".  As they stand here the game is as it
/// always was, and every map without the word keeps it so.  Read by HeightMap, BaseHeightMap, W3DShaderManager, W3DWater and W3DTreeBuffer.cpp.
Real MMScenery_GroundLighting = 1.0f;		///< 0: no "Ground Lighting" noise over the ground
Real MMScenery_Haze = 1.0f;		///< Warm Light's haze, times this
Real MMScenery_Mirror = 1.0f;		///< what the classic sea mirrors, times this; 0: its mirror picture is not even made
Real MMScenery_PlantShapes = 0.0f;		///< above 0: the plants' shadows in the shape of the plants, with Classic graphics too, so dark (1 = as without them)
Real MMScenery_SoftEdge = 0.0f;		///< above 0: the clear strip along the water's edge goes with the sea when a script moves it
/// (G515) "tracks <picture> <picture>": what treads and tyres leave behind on this map, in snow for example; NULL: the game's own brown marks
TextureClass *MMScenery_Tracks[2] = { NULL, NULL };
/// G40 (mm47, 2026-12-12, General Alexander's hidden bases): "shimmer <x0> <y0> <x1> <y1>" - the structures in the
/// box drawn as a friendly stealthed unit is (Direct3D 11's cloak: a shimmer, not quite unseen).
/// The drawables' look only, as the scenery is: nothing of the game's is read or changed.
struct MMSceneryBox { Real x0, y0, x1, y1; };
static std::vector< MMSceneryBox > s_mmSceneryShimmer;
static std::vector< DrawableID > s_mmSceneryShimmering;	///< G40b: the drawables given the look, breathed each picture
/// G41 (mm47): "ghost <template> <x> <y> <angle> <colour> <from s> <owner>" - a look-alike of one of the hidden bases'
/// buildings, which her own scripts take away early (the airfields at once, the power plants and uplinks at 60 s), so
/// when the land opens with the carriers there is nothing left to shimmer.  Drawn only: a drawable with no object (as
/// the rally point's marker is), never saved, given the shimmer as the boxes' structures are; there while the scenery
/// is shown (the land open), from that second of the logic's clock on, and while its owner is not dead.
struct MMSceneryGhost
{
	const ThingTemplate *tmpl;
	Coord3D pos;
	Real angle;
	Color color;
	UnsignedInt fromFrame;
	NameKeyType owner;
	DrawableID id;
};
static std::vector< MMSceneryGhost > s_mmSceneryGhosts;
static Int s_mmSceneryGeneration = 0;

/// a number from 0 to 1 for this seed and index, the same on every machine and every run
static Real mmSceneryHash( UnsignedInt seed, UnsignedInt index )
{
	UnsignedInt h = seed * 0x9E3779B1u ^ ( index + 0x7F4A7C15u ) * 0x85EBCA77u;
	h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
	return (Real)( h & 0xFFFFFF ) / (Real)0x1000000;
}

static RenderObjClass *mmSceneryObject( const char *model, Real scale, Bool inScene = TRUE )
{
	if( W3DDisplay::m_assetManager == NULL || W3DDisplay::m_3DScene == NULL || model == NULL || *model == 0 )
		return NULL;
	RenderObjClass *robj = fabs( scale - 1.0f ) > 0.001f ? W3DDisplay::m_assetManager->Create_Render_Obj( model, scale, 0 )
		: W3DDisplay::m_assetManager->Create_Render_Obj( model );
	if( robj == NULL )
	{
		DEBUG_LOG(( "MM SCENERY: no model %s\n", model ));
		return NULL;
	}
	robj->Set_Hidden( TRUE );
	if( inScene )
		W3DDisplay::m_3DScene->Add_Render_Object( robj );
	return robj;
}

static void mmSceneryDrop( RenderObjClass *&robj )
{
	if( robj == NULL )
		return;
	if( W3DDisplay::m_3DScene )
		W3DDisplay::m_3DScene->Remove_Render_Object( robj );
	REF_PTR_RELEASE( robj );
}

// (fish) Two additions to the map scenery in W3DDisplay.cpp (mmScenery..., beside mmSceneryFlockUpdate).
//
// 1. Schools of fish.  2026-12-23: fish that lie here and there on the
//    ground when the tide has gone, and swim again when it is back.
//    New lines in a map's MMScenery.txt:
//      fish <model>       the model of the schools after it
//      school <fish> <cx> <cy> <rx> <ry> <tilt deg> <depth> <speed> <phase 0-1> <seed>
//    A school swims round a loop like a roaming flock, `depth` under the water line.  Every fish also has a place of its own
//    on the sand.  The water over that place decides: 28 and more = he swims, 2 and less = he lies there, in between he is on
//    his way.  Nothing is remembered from picture to picture, so a school that is not in view costs nothing at all.
//
// 2. The gulls' wing tips (bones TIPL, TIPR, if the model has them) bend a moment after the wings.

struct MMSceneryFish
{
	RenderObjClass *body;
	Real x, y;						///< his place on the sand
	Real yaw, along, across, deep, phase, side, flopEvery, jumpEvery;
};
struct MMScenerySchool
{
	Real cx, cy, rx, ry, tilt, depth, speed, start;
	UnsignedInt seed;
	Bool shown;
	std::vector< MMSceneryFish > fish;
};
static std::vector< MMScenerySchool > s_mmScenerySchools;
static AsciiString s_mmSceneryFish;

/// 0 at a, 1 at b, soft at both ends
static Real mmScenerySoft( Real a, Real b, Real x )
{
	const Real u = __max( 0.0f, __min( 1.0f, ( x - a ) / ( b - a ) ) );
	return u * u * ( 3.0f - 2.0f * u );
}

static Real mmSceneryFraction( Real v ) { return v - floorf( v ); }

/// (mmSceneryLoad) the line after its first word; FALSE = it does not read
static Bool mmScenerySchoolLine( const char *line )
{
	MMScenerySchool s;
	Int count = 0;
	unsigned int seed = 0;
	if( sscanf( line, "%*s %d %f %f %f %f %f %f %f %f %u", &count, &s.cx, &s.cy, &s.rx, &s.ry, &s.tilt, &s.depth, &s.speed, &s.start, &seed ) != 10
			|| count <= 0 || s_mmSceneryFish.isEmpty() )
		return FALSE;
	s.seed = seed;
	s.tilt *= PI / 180.0f;
	s.rx = __max( 10.0f, s.rx );
	s.ry = __max( 10.0f, s.ry );
	s.shown = FALSE;
	count = __min( count, 24 );
	for( Int i = 0; i < count; ++i )
	{
		MMSceneryFish f;
		f.body = mmSceneryObject( s_mmSceneryFish.str(), 1.0f );
		if( f.body == NULL )
			break;
		Real h[ 7 ];
		for( Int k = 0; k < 7; ++k )
			h[ k ] = mmSceneryHash( s.seed, 7 * i + k );
		const Real r = ( 0.10f + 0.90f * sqrtf( h[ 0 ] ) ) * 0.8f * __min( s.rx, s.ry ), a = 6.2832f * h[ 1 ];
		f.x = s.cx + r * cosf( a );
		f.y = s.cy + r * sinf( a );
		f.yaw = 6.2832f * h[ 2 ];
		f.along = -34.0f * ( h[ 3 ] - 0.5f ) * 1.6f;
		f.across = 26.0f * ( h[ 4 ] - 0.5f ) * 1.6f;
		f.deep = 0.65f + 0.8f * h[ 5 ];
		f.phase = 6.2832f * h[ 6 ];
		f.side = h[ 6 ] > 0.5f ? 1.0f : -1.0f;
		f.flopEvery = 1.5f + 3.4f * h[ 5 ];
		f.jumpEvery = 6.0f + 13.0f * h[ 3 ];
		s.fish.push_back( f );
	}
	s_mmScenerySchools.push_back( s );
	return TRUE;
}

/// every picture, for a school in view: seconds = the logic's clock, waterZ = the water at the school's middle
static void mmScenerySchoolUpdate( MMScenerySchool &s, Real seconds, Real waterZ )
{
	const Real w = s.speed / ( 0.5f * ( s.rx + s.ry ) );
	const Real a = 2.0f * PI * s.start + w * seconds;
	const Real ex = s.rx * ( cosf( a ) + 0.18f * cosf( 2.0f * a + 1.3f ) ), ey = s.ry * ( sinf( a ) + 0.18f * sinf( 2.0f * a + 0.4f ) );
	const Real dx = s.rx * ( -sinf( a ) - 0.36f * sinf( 2.0f * a + 1.3f ) ), dy = s.ry * ( cosf( a ) + 0.36f * cosf( 2.0f * a + 0.4f ) );
	const Real ct = cosf( s.tilt ), st = sinf( s.tilt );
	const Real X = s.cx + ex * ct - ey * st, Y = s.cy + ex * st + ey * ct;
	const Real heading = atan2f( dx * st + dy * ct, dx * ct - dy * st ), c = cosf( heading ), q = sinf( heading );
	for( size_t i = 0; i < s.fish.size(); ++i )
	{
		MMSceneryFish &f = s.fish[ i ];
		// asked each time: when the scenery is read the map has no ground yet (the loading screen), and somebody may flatten it later
		const Real sand = TheTerrainLogic->getGroundHeight( f.x, f.y ), wet = waterZ - sand;
		const Real swims = mmScenerySoft( 2.0f, 28.0f, wet ), lies = 1.0f - mmScenerySoft( 0.4f, 5.5f, wet );

		// where he would be in the school, and how far he is on the way there from his place on the sand
		const Real along = f.along + 6.0f * sinf( 0.9f * seconds + f.phase ), across = f.across + 5.0f * sinf( 0.7f * seconds + 2.0f * f.phase );
		const Real x = f.x + ( X + along * c - across * q - f.x ) * swims, y = f.y + ( Y + along * q + across * c - f.y ) * swims;
		const Real deepZ = __max( waterZ - s.depth * f.deep, TheTerrainLogic->getGroundHeight( x, y ) + 2.5f );
		Real z = sand + 0.55f + ( deepZ - sand - 0.55f ) * swims;
		Real turn = heading + 0.10f * sinf( 0.8f * seconds + f.phase ) - f.yaw;
		turn -= 2.0f * PI * floorf( ( turn + PI ) / ( 2.0f * PI ) );
		Real yaw = f.yaw + turn * swims + 0.20f * swims * sinf( 2.0f * PI * 2.4f * seconds + f.phase );
		Real roll = f.side * DEG_TO_RADF( 86.0f ) * lies, pitch = 0.0f;

		// on the sand he flops now and then
		const Real flop = mmSceneryFraction( seconds / f.flopEvery + f.phase ) * f.flopEvery / 0.40f;
		if( flop < 1.0f && lies > 0.5f )
		{
			z += 2.6f * sinf( PI * flop ) * lies;
			yaw += 0.55f * sinf( 2.0f * PI * flop );
			roll += 0.5f * sinf( PI * flop ) * f.side;
			pitch = 0.45f * sinf( 3.0f * PI * flop );
		}
		// and in the water he jumps now and then
		const Real jump = mmSceneryFraction( seconds / f.jumpEvery + 1.7f * f.phase ) * f.jumpEvery / 0.95f;
		if( jump < 1.0f && swims > 0.98f )
		{
			z = __max( z, waterZ - 1.6f + 7.4f * sinf( PI * jump ) );
			pitch = -0.95f * cosf( PI * jump );
		}

		Matrix3D m( true );
		m.Set_Translation( Vector3( x, y, z ) );
		m.Rotate_Z( yaw );
		m.Rotate_Y( pitch );
		m.Rotate_X( roll );
		f.body->Set_Transform( m );
	}
}

/// (mmSceneryUpdate, after the flocks) open = the scenery is shown; lookX, lookY = the ground the camera looks at
static void mmScenerySchoolsUpdate( Real seconds, Bool open, Real lookX, Real lookY )
{
	const Real SEEN_WITHIN = 1600.0f;
	for( size_t k = 0; k < s_mmScenerySchools.size(); ++k )
	{
		MMScenerySchool &s = s_mmScenerySchools[ k ];
		const Bool show = open && ( s.cx - lookX ) * ( s.cx - lookX ) + ( s.cy - lookY ) * ( s.cy - lookY ) < SEEN_WITHIN * SEEN_WITHIN;
		if( show != s.shown )
		{
			s.shown = show;
			for( size_t i = 0; i < s.fish.size(); ++i )
				s.fish[ i ].body->Set_Hidden( !show );
		}
		if( !show )
			continue;
		Real waterZ = 0.0f, groundZ = 0.0f;
		if( !TheTerrainLogic->isUnderwater( s.cx, s.cy, &waterZ, &groundZ ) )
			waterZ = __min( waterZ, groundZ );
		mmScenerySchoolUpdate( s, seconds, waterZ );
	}
}

/// (mmSceneryRelease)
static void mmScenerySchoolsRelease( void )
{
	for( size_t k = 0; k < s_mmScenerySchools.size(); ++k )
		for( size_t i = 0; i < s_mmScenerySchools[ k ].fish.size(); ++i )
			mmSceneryDrop( s_mmScenerySchools[ k ].fish[ i ].body );
	s_mmScenerySchools.clear();
	s_mmSceneryFish.clear();
}

static void mmScenerySeaView( Bool on )
{
	const Int count = on ? s_mmScenerySeaBoxes : 0;
	if( TheMMSeaView.count == count )
		return;
	TheMMSeaView.count = count;
	for( Int i = 0; i < count; ++i )
		for( Int k = 0; k < 4; ++k )
			TheMMSeaView.box[ i ][ k ] = s_mmScenerySeaBox[ i ][ k ];
	TheMMSeaView.generation = ++s_mmSceneryGeneration;
}

//-------------------------------------------------------------------------------------------------
/** Mirror Madness mm27 (2026-11-28): how the director films General Kwai's tank
	* columns, in the radar window (mmKwaiDirect).  The map's MMScenery.txt may set any of these: "kwaicam <name> <value>". */
//-------------------------------------------------------------------------------------------------
struct MMKwaiCameraSettings
{
	Real secondAfter;		///< the second column sets off this long after the first (the map's scripts: 28 s, so the two
							///< Emperors come in at most 30 s apart; it was 2 minutes)
	Real leadIn;			///< a column's head sets off this far out past its wall's gap (kwai_enrage.py LEAD_IN)
	Real speed;				///< and drives this fast (kwai_enrage.py SPEED): where the second will be, before it sets off
	Real firstRowBack;		///< a column's first row of Battlemasters this far behind its Emperor's middle (FIRST_ROW_BACK)
	Real rowSpacing;		///< and each next row this much further (ROW_SPACING)
	Real camUp;				///< the camera this high over a column's road
	Real camTilt;			///< looking this many degrees down (a little more than the 8 before)
	Real runFromRow;		///< the film starts over this row (counted from the front: 48 of 50, the third from the back)
	Real runSeconds;		///< and goes up the column to its front in this long (as long as the camera stood at it before)
	Real frontAhead;		///< to this far ahead of the Emperor's middle
	Real turnSeconds;		///< where it turns round in this long, to look back at the Emperor and the column
	Real flightSeconds;		///< then flies across to the second column in this long (2/3 of the old 20 s flight)
	Real flightRise;		///< rising this much over the straight line, at its middle
	Real arriveAfter;		///< arriving this long after the second column has set off (97: 125 s after the first, as it
							///< was with the 2 minutes, both columns well in past their walls)
	Real glideToRow;		///< then back over the second column, from its front to over this row
	Real glideSeconds;		///< in this long
	Real glideUp;			///< rising to this high over its road
	Real endTilt;			///< and looking down more and more, to this many degrees (at the film's end)
	Real fadeSeconds;		///< then the window fades to black in this long
	Real dustEvery;			///< (not the camera's) a carried tank kicks up a puff of dirt on one frame in this many (0: none)
	// (no stops between the parts, as After Effects' smoothed keyframes)
	Real runEndSpeed;		///< how much faster than the first column the camera still goes as it reaches the front
	Real leaveSpeed;		///< and as the flight takes it on, having turned round on past the front
	Real arriveSpeed;		///< how fast it goes back over the second column as the flight brings it there
	Real endSpeed;			///< and still at the end, on toward the tail as the window fades
};
static const MMKwaiCameraSettings MM_KWAI_CAMERA_DEFAULTS = { 28.0f, 400.0f, 20.0f, 60.0f, 42.0f, 46.0f, 12.0f, 48.0f,
	19.25f, 90.0f, 3.0f, 40.0f / 3.0f, 350.0f, 97.0f, 15.0f, 8.0f, 60.0f, 70.0f, 2.0f, 3.0f, 100.0f, 60.0f, 120.0f, 60.0f };
static MMKwaiCameraSettings s_mmKwaiCamera = MM_KWAI_CAMERA_DEFAULTS;

static void mmKwaiCameraSetting( const char *name, Real value )
{
	static const struct { const char *name; Real MMKwaiCameraSettings::*member; } SETTINGS[] =
	{
		{ "second_after", &MMKwaiCameraSettings::secondAfter },
		{ "lead_in", &MMKwaiCameraSettings::leadIn },
		{ "speed", &MMKwaiCameraSettings::speed },
		{ "first_row_back", &MMKwaiCameraSettings::firstRowBack },
		{ "row_spacing", &MMKwaiCameraSettings::rowSpacing },
		{ "cam_up", &MMKwaiCameraSettings::camUp },
		{ "cam_tilt", &MMKwaiCameraSettings::camTilt },
		{ "run_from_row", &MMKwaiCameraSettings::runFromRow },
		{ "run_seconds", &MMKwaiCameraSettings::runSeconds },
		{ "front_ahead", &MMKwaiCameraSettings::frontAhead },
		{ "turn_seconds", &MMKwaiCameraSettings::turnSeconds },
		{ "flight_seconds", &MMKwaiCameraSettings::flightSeconds },
		{ "flight_rise", &MMKwaiCameraSettings::flightRise },
		{ "arrive_after", &MMKwaiCameraSettings::arriveAfter },
		{ "glide_to_row", &MMKwaiCameraSettings::glideToRow },
		{ "glide_seconds", &MMKwaiCameraSettings::glideSeconds },
		{ "glide_up", &MMKwaiCameraSettings::glideUp },
		{ "end_tilt", &MMKwaiCameraSettings::endTilt },
		{ "fade_seconds", &MMKwaiCameraSettings::fadeSeconds },
		{ "dust_every", &MMKwaiCameraSettings::dustEvery },
		{ "run_end_speed", &MMKwaiCameraSettings::runEndSpeed },
		{ "leave_speed", &MMKwaiCameraSettings::leaveSpeed },
		{ "arrive_speed", &MMKwaiCameraSettings::arriveSpeed },
		{ "end_speed", &MMKwaiCameraSettings::endSpeed },
	};
	for( size_t i = 0; i < sizeof( SETTINGS ) / sizeof( SETTINGS[ 0 ] ); ++i )
	{
		if( strcmp( name, SETTINGS[ i ].name ) == 0 )
		{
			s_mmKwaiCamera.*( SETTINGS[ i ].member ) = value;
			return;
		}
	}
	DEBUG_LOG(( "MM SCENERY: no kwaicam setting %s\n", name ));
}

/// everything taken out of the scene (a new map, the game's end)
/// G41: the ghost's drawable if it is still the one made for it - a game's end or a rewind may have taken it, and its
/// number given to another
static Drawable *mmSceneryGhostDrawable( const MMSceneryGhost &g )
{
	if( g.id == INVALID_DRAWABLE_ID || TheGameClient == NULL )
		return NULL;
	Drawable *draw = TheGameClient->findDrawableByID( g.id );
	if( draw == NULL || draw->getObject() != NULL || !draw->testDrawableStatus( DRAWABLE_STATUS_NO_SAVE )
		|| draw->getTemplate() == NULL || g.tmpl == NULL || draw->getTemplate()->getName() != g.tmpl->getName() )
		return NULL;
	return draw;
}

/// G41: make the ghosts that are wanted (a few a picture, so the land opening does not stall) and take away the ones
/// that are not.  Before the logic's window opens, when the drawables are the main thread's.
static void mmSceneryGhostsTake( void )
{
	if( s_mmSceneryGhosts.empty() || TheThingFactory == NULL || TheGameClient == NULL || TheGameLogic == NULL )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	Int made = 0, taken = 0;
	NameKeyType downKey[ 8 ];		// each owner asked once a picture
	Bool down[ 8 ];
	Int owners = 0;
	for( size_t i = 0; i < s_mmSceneryGhosts.size(); ++i )
	{
		MMSceneryGhost &g = s_mmSceneryGhosts[ i ];
		Bool want = s_mmSceneryShown && frame >= g.fromFrame;
		if( want && g.owner != NAMEKEY_INVALID && ThePlayerList != NULL )
		{
			Int k = 0;
			while( k < owners && downKey[ k ] != g.owner )
				++k;
			if( k == owners )
			{
				// her base is down, its secret part goes with it.  In a Challenge a killed computer player is not marked
				// dead (Player::killPlayer keeps him for later), so: no buildings left
				Player *owner = ThePlayerList->findPlayerWithNameKey( g.owner );
				const Bool isDown = owner != NULL && ( owner->isPlayerDead() || !owner->hasAnyBuildings() );
				if( owners < 8 )
				{
					downKey[ owners ] = g.owner;
					down[ owners ] = isDown;
					++owners;
				}
				if( isDown )
					want = FALSE;
			}
			else if( down[ k ] )
				want = FALSE;
		}
		Drawable *draw = mmSceneryGhostDrawable( g );
		if( draw == NULL )
			g.id = INVALID_DRAWABLE_ID;
		if( want && draw == NULL && made < 24 )
		{
			draw = TheThingFactory->newDrawable( g.tmpl, DRAWABLE_STATUS_NO_SAVE );
			if( draw == NULL )
				continue;
			draw->setDrawableStatus( DRAWABLE_STATUS_NO_SAVE );
			Coord3D pos = g.pos;
			pos.z = TheTerrainLogic != NULL ? TheTerrainLogic->getGroundHeight( pos.x, pos.y ) : 0.0f;
			draw->setPosition( &pos );
			draw->setOrientation( g.angle );
			draw->setIndicatorColor( g.color );
			draw->setStealthLook( STEALTHLOOK_VISIBLE_FRIENDLY );
			draw->setEffectiveOpacity( 0.2f );
			g.id = draw->getID();
			s_mmSceneryShimmering.push_back( g.id );
			++made;
		}
		else if( !want && draw != NULL )
		{
			TheGameClient->destroyDrawable( draw );
			g.id = INVALID_DRAWABLE_ID;
			++taken;
		}
	}
	if( made > 0 || taken > 0 )
		DEBUG_LOG(( "MM SCENERY: %d ghosts made, %d taken away (frame %u)\n", made, taken, frame ));
}

static void mmSceneryRelease( void )
{
	W3DShoreSurf_Forget();		// (surf)
	for( size_t i = 0; i < s_mmScenerySky.size(); ++i )
		REF_PTR_RELEASE( s_mmScenerySky[ i ] );		// never in the scene: drawn by MMScenery_RenderSky
	s_mmScenerySky.clear();
	for( size_t i = 0; i < s_mmSceneryBergs.size(); ++i )
	{
		mmSceneryDrop( s_mmSceneryBergs[ i ].body );
		mmSceneryDrop( s_mmSceneryBergs[ i ].halo );
	}
	s_mmSceneryBergs.clear();
	MMScenery_GroundLighting = MMScenery_Haze = MMScenery_Mirror = 1.0f;		// (look)
	MMScenery_PlantShapes = MMScenery_SoftEdge = 0.0f;
	REF_PTR_RELEASE( MMScenery_Tracks[ 0 ] );
	REF_PTR_RELEASE( MMScenery_Tracks[ 1 ] );
	for( size_t f = 0; f < s_mmSceneryFlocks.size(); ++f )
		for( size_t i = 0; i < s_mmSceneryFlocks[ f ].gulls.size(); ++i )
			mmSceneryDrop( s_mmSceneryFlocks[ f ].gulls[ i ] );
	s_mmSceneryFlocks.clear();
	mmScenerySchoolsRelease();		// (fish)
	s_mmScenerySeaBoxes = 0;
	s_mmSceneryShimmer.clear();
	s_mmSceneryShimmering.clear();
	for( size_t i = 0; i < s_mmSceneryGhosts.size(); ++i )		// G41: still ours (a game's end may have taken them first)
	{
		Drawable *draw = mmSceneryGhostDrawable( s_mmSceneryGhosts[ i ] );
		if( draw != NULL )
			TheGameClient->destroyDrawable( draw );
	}
	s_mmSceneryGhosts.clear();
	mmScenerySeaView( FALSE );
	MMSeaView_forget();
	s_mmScenerySkyRadius = 0.0f;
	s_mmSceneryShown = FALSE;
	s_mmSceneryWithBorder = FALSE;
	s_mmSceneryRead = FALSE;
	s_mmPipFirstShotFrame = 0;
	s_mmKwaiCamera = MM_KWAI_CAMERA_DEFAULTS;		// (mm27)
}

static void mmSceneryFlockBirds( MMSceneryFlock &flock )
{
	for( Int i = 0; i < flock.birds; ++i )
	{
		RenderObjClass *gull = mmSceneryObject( s_mmSceneryGull.str(), 1.0f );
		if( gull == NULL )
			break;
		const Int l = gull->Get_Bone_Index( "WINGL" );
		const Int r = gull->Get_Bone_Index( "WINGR" );
		if( l > 0 )
			gull->Capture_Bone( l );
		if( r > 0 )
			gull->Capture_Bone( r );
		flock.gulls.push_back( gull );
		flock.wingL.push_back( l );
		flock.wingR.push_back( r );
		const Int tl = gull->Get_Bone_Index( "TIPL" ), tr = gull->Get_Bone_Index( "TIPR" );		// (fish)
		if( tl > 0 )
			gull->Capture_Bone( tl );
		if( tr > 0 )
			gull->Capture_Bone( tr );
		flock.tipL.push_back( tl );
		flock.tipR.push_back( tr );
		// her place in it: a loose wedge, the lead bird ahead
		const Real row = (Real)( ( i + 1 ) / 2 );
		const Real side = ( i % 2 ) ? 1.0f : -1.0f;
		const Real spread = flock.camera ? 0.7f : 1.0f;
		flock.along.push_back( spread * ( -26.0f * row + 18.0f * ( mmSceneryHash( flock.seed, 5 * i ) - 0.5f ) ) );
		flock.across.push_back( spread * ( side * 21.0f * row + 16.0f * ( mmSceneryHash( flock.seed, 5 * i + 1 ) - 0.5f ) ) );
		flock.up.push_back( 22.0f * ( mmSceneryHash( flock.seed, 5 * i + 2 ) - 0.5f ) );
		flock.phase.push_back( 6.2832f * mmSceneryHash( flock.seed, 5 * i + 3 ) );
		flock.glide.push_back( 2.5f + 2.5f * mmSceneryHash( flock.seed, 5 * i + 4 ) );
	}
	flock.shown = FALSE;
}

/// the map's MMScenery.txt, if its folder has one (GameLogic.cpp finds map.ini the same way)
static void mmSceneryLoad( const AsciiString &mapName )
{
	if( TheFileSystem == NULL || mapName.isEmpty() )
		return;
	AsciiString name = mapName;
	if( TheGameState && TheGameState->isInSaveDirectory( name ) && TheGameState->getSaveGameInfo() )
		name = TheGameState->getSaveGameInfo()->pristineMapName;
	char path[ _MAX_PATH ];
	strlcpy( path, name.str(), sizeof( path ) );
	char *cut = strrchr( path, '\\' );
	char *cut2 = strrchr( path, '/' );
	if( cut2 > cut )
		cut = cut2;
	if( cut == NULL || (size_t)( cut + 1 - path ) + 16 > sizeof( path ) )
		return;
	strcpy( cut + 1, "MMScenery.txt" );
	File *file = TheFileSystem->openFile( path, File::READ | File::BINARY );
	if( file == NULL )
		return;
	const Int size = file->size();
	std::string text;
	if( size > 0 && size < 4 * 1024 * 1024 )
	{
		text.resize( size );
		if( file->read( &text[ 0 ], size ) != size )
			text.clear();
	}
	file->close();

	// (fish) the loading screen is drawn, and so this runs, before GameLogic has said where the map's own folder is (G226): without this
	// none of the gulls, fish and pictures that lie beside the map is found.  It is the same folder, and still the last place looked in.
	cut[ 1 ] = 0;
	strlcpy( TheMapOwnFolder, path, _MAX_PATH );

	Int lineNumber = 0;
	size_t at = 0;
	while( at < text.size() )
	{
		size_t end = text.find( '\n', at );
		if( end == std::string::npos )
			end = text.size();
		std::string line = text.substr( at, end - at );
		at = end + 1;
		++lineNumber;
		const size_t hash = line.find( '#' );
		if( hash != std::string::npos )
			line.resize( hash );
		char word[ 32 ] = { 0 }, a[ 64 ] = { 0 }, b[ 64 ] = { 0 };
		if( sscanf( line.c_str(), "%31s", word ) != 1 )
			continue;
		if( strcmp( word, "show" ) == 0 )
		{
			if( sscanf( line.c_str(), "%*s %63s", a ) == 1 && strcmp( a, "border" ) == 0 )
				s_mmSceneryWithBorder = TRUE;
		}
		else if( strcmp( word, "sky" ) == 0 )
		{
			Real radius = 0.0f;
			if( sscanf( line.c_str(), "%*s %63s %f", a, &radius ) == 2 )
			{
				RenderObjClass *part = mmSceneryObject( a, 1.0f, FALSE );
				if( part != NULL )
				{
					s_mmScenerySky.push_back( part );
					s_mmScenerySkyRadius = __max( s_mmScenerySkyRadius, radius );
				}
			}
		}
		else if( strcmp( word, "look" ) == 0 )		// (look) how this map is drawn
		{
			Real value = 0.0f;
			Bool read = sscanf( line.c_str(), "%*s %63s %f", a, &value ) == 2 && value >= 0.0f && value <= 2.0f;
			if( read && strcmp( a, "groundlighting" ) == 0 )
				MMScenery_GroundLighting = value;
			else if( read && strcmp( a, "haze" ) == 0 )
				MMScenery_Haze = value;
			else if( read && strcmp( a, "mirror" ) == 0 )
				MMScenery_Mirror = value;
			else if( read && strcmp( a, "plantshapes" ) == 0 )
				MMScenery_PlantShapes = value;
			else if( read && strcmp( a, "softedge" ) == 0 )
				MMScenery_SoftEdge = value;
			else
				read = FALSE;
			if( read )
				DEBUG_LOG(( "MM SCENERY: look %s %g\n", a, value ));
			else
				DEBUG_LOG(( "MM SCENERY: line %d does not read\n", lineNumber ));
		}
		else if( strcmp( word, "tracks" ) == 0 )		// (G515)
		{
			if( sscanf( line.c_str(), "%*s %63s %63s", a, b ) == 2 && MMScenery_Tracks[ 0 ] == NULL && MMScenery_Tracks[ 1 ] == NULL )
			{
				MMScenery_Tracks[ 0 ] = WW3DAssetManager::Get_Instance()->Get_Texture( a );
				MMScenery_Tracks[ 1 ] = WW3DAssetManager::Get_Instance()->Get_Texture( b );
				DEBUG_LOG(( "MM SCENERY: tracks %s and %s\n", a, b ));
			}
			else
				DEBUG_LOG(( "MM SCENERY: line %d does not read\n", lineNumber ));
		}
		else if( strcmp( word, "seaview" ) == 0 )
		{
			Real v[ 4 ];
			if( s_mmScenerySeaBoxes < MMSeaView::MAX_BOXES && sscanf( line.c_str(), "%*s %f %f %f %f", &v[ 0 ], &v[ 1 ], &v[ 2 ], &v[ 3 ] ) == 4 )
			{
				for( Int k = 0; k < 4; ++k )
					s_mmScenerySeaBox[ s_mmScenerySeaBoxes ][ k ] = v[ k ];
				++s_mmScenerySeaBoxes;
			}
		}
		else if( strcmp( word, "berg" ) == 0 )
		{
			MMSceneryBerg berg;
			Real scale = 1.0f;
			if( sscanf( line.c_str(), "%*s %63s %63s %f %f %f %f %f %f %f %f %f %f %f", a, b, &berg.x, &berg.y, &berg.z, &berg.yaw, &scale,
					&berg.drift, &berg.driftSeconds, &berg.phase, &berg.turn, &berg.turnSeconds, &berg.bob ) != 13 )
			{
				DEBUG_LOG(( "MM SCENERY: line %d does not read\n", lineNumber ));
				continue;
			}
			berg.yaw = DEG_TO_RADF( berg.yaw );
			berg.phase = DEG_TO_RADF( berg.phase );
			berg.turn = DEG_TO_RADF( berg.turn );
			berg.driftSeconds = __max( 1.0f, berg.driftSeconds );
			berg.turnSeconds = __max( 1.0f, berg.turnSeconds );
			berg.body = mmSceneryObject( a, scale );
			berg.halo = strcmp( b, "-" ) != 0 ? mmSceneryObject( b, scale ) : NULL;
			if( berg.body != NULL )
				s_mmSceneryBergs.push_back( berg );
			else
				mmSceneryDrop( berg.halo );
		}
		else if( strcmp( word, "shimmer" ) == 0 )		// G40 (mm47)
		{
			MMSceneryBox box;
			if( sscanf( line.c_str(), "%*s %f %f %f %f", &box.x0, &box.y0, &box.x1, &box.y1 ) == 4 )
				s_mmSceneryShimmer.push_back( box );
			else
				DEBUG_LOG(( "MM SCENERY: line %d does not read\n", lineNumber ));
		}
		else if( strcmp( word, "ghost" ) == 0 )		// G41 (mm47)
		{
			MMSceneryGhost ghost;
			unsigned int color = 0;
			Real from = 0.0f;
			if( sscanf( line.c_str(), "%*s %63s %f %f %f %x %f %63s", a, &ghost.pos.x, &ghost.pos.y, &ghost.angle, &color,
					&from, b ) == 7 && TheThingFactory != NULL && TheNameKeyGenerator != NULL
				&& ( ghost.tmpl = TheThingFactory->findTemplate( AsciiString( a ), FALSE ) ) != NULL )
			{
				ghost.pos.z = 0.0f;
				ghost.color = (Color)color;
				ghost.fromFrame = (UnsignedInt)( __max( 0.0f, from ) * LOGICFRAMES_PER_SECOND + 0.5f );
				ghost.owner = strcmp( b, "-" ) != 0 ? TheNameKeyGenerator->nameToKey( AsciiString( b ) ) : NAMEKEY_INVALID;
				ghost.id = INVALID_DRAWABLE_ID;
				s_mmSceneryGhosts.push_back( ghost );
			}
			else
				DEBUG_LOG(( "MM SCENERY: line %d does not read (or no template %s)\n", lineNumber, a ));
		}
		else if( strcmp( word, "kwaicam" ) == 0 )		// (mm27) mmKwaiDirect's settings
		{
			Real value = 0.0f;
			if( sscanf( line.c_str(), "%*s %63s %f", a, &value ) == 2 )
				mmKwaiCameraSetting( a, value );
		}
		else if( strcmp( word, "surf" ) == 0 )		// (surf) waves on the beaches
		{
			if( !W3DShoreSurf_SceneryLine( line.c_str() ) )
				DEBUG_LOG(( "MM SCENERY: line %d does not read\n", lineNumber ));
		}
		else if( strcmp( word, "gull" ) == 0 )
		{
			if( sscanf( line.c_str(), "%*s %63s", a ) == 1 )
				s_mmSceneryGull = a;
		}
		else if( strcmp( word, "fish" ) == 0 )		// (fish)
		{
			if( sscanf( line.c_str(), "%*s %63s", a ) == 1 )
				s_mmSceneryFish = a;
		}
		else if( strcmp( word, "school" ) == 0 )
		{
			if( !mmScenerySchoolLine( line.c_str() ) )
				DEBUG_LOG(( "MM SCENERY: line %d does not read (or no fish model before it)\n", lineNumber ));
		}
		else if( strcmp( word, "flock" ) == 0 || strcmp( word, "camflock" ) == 0 || strcmp( word, "roam" ) == 0 )
		{
			MMSceneryFlock flock;
			flock.camera = word[ 0 ] == 'c';
			flock.roam = word[ 0 ] == 'r';
			flock.x0 = flock.y0 = flock.x1 = flock.y1 = flock.height = flock.speed = flock.start = flock.every = 0.0f;
			flock.tilt = flock.wobble = 0.0f;
			Int birds = 0;
			unsigned int seed = 0;
			Int n = 0, wanted = 0;
			if( flock.camera )
			{
				n = sscanf( line.c_str(), "%*s %d %u", &birds, &seed );
				wanted = 2;
			}
			else if( flock.roam )
			{
				n = sscanf( line.c_str(), "%*s %d %f %f %f %f %f %f %f %f %f %u", &birds, &flock.x0, &flock.y0, &flock.x1,
					&flock.y1, &flock.tilt, &flock.wobble, &flock.height, &flock.speed, &flock.start, &seed );
				wanted = 11;
				flock.tilt *= PI / 180.0f;
				flock.x1 = __max( 100.0f, flock.x1 );
				flock.y1 = __max( 100.0f, flock.y1 );
				flock.wobble = __min( 0.3f, __max( 0.0f, flock.wobble ) );
			}
			else
			{
				n = sscanf( line.c_str(), "%*s %d %f %f %f %f %f %f %f %f %u", &birds, &flock.x0, &flock.y0, &flock.x1, &flock.y1,
					&flock.height, &flock.speed, &flock.start, &flock.every, &seed );
				wanted = 10;
			}
			if( n != wanted || birds <= 0 || s_mmSceneryGull.isEmpty() )
			{
				DEBUG_LOG(( "MM SCENERY: line %d does not read (or no gull model before it)\n", lineNumber ));
				continue;
			}
			flock.birds = __min( birds, 24 );
			flock.seed = seed;
			flock.speed = __max( 1.0f, flock.speed );
			s_mmSceneryFlocks.push_back( flock );
			mmSceneryFlockBirds( s_mmSceneryFlocks.back() );
		}
	}
	Int gulls = 0;
	for( size_t f = 0; f < s_mmSceneryFlocks.size(); ++f )
		gulls += (Int)s_mmSceneryFlocks[ f ].gulls.size();
	DEBUG_LOG(( "MM SCENERY: %s - %d sky parts (out to %.0f), %d sea boxes, %d icebergs, %d flocks (%d gulls), %d shimmer boxes, %d ghosts\n", path,
		(Int)s_mmScenerySky.size(), s_mmScenerySkyRadius, s_mmScenerySeaBoxes, (Int)s_mmSceneryBergs.size(),
		(Int)s_mmSceneryFlocks.size(), gulls, (Int)s_mmSceneryShimmer.size(), (Int)s_mmSceneryGhosts.size() ));
}

/// G40 (mm47): every eighth picture, each structure in a shimmer box that has no stealth of its own and no look yet
/// gets the friendly stealthed look (StealthUpdate never touches a structure without one).  Called before the logic's
/// window opens (takeReadsForRender), when the drawables are the main thread's.
static void mmSceneryShimmerTake( void )
{
	if( ( s_mmSceneryShimmer.empty() && s_mmSceneryGhosts.empty() ) || TheGameClient == NULL || TheGameLogic == NULL
		|| TheGlobalData == NULL )
		return;
	if( !TheGameLogic->isInGame() || TheGlobalData->m_mapName != s_mmSceneryMap )
		return;		// another map's boxes: mmSceneryUpdate reads this map's
	mmSceneryGhostsTake();		// G41
	// G40b: each picture the ones with the look breathe - their opacity between StealthFriendlyOpacity (50%) and 70%,
	// over three seconds, each a little out of step with the others (as a stealthed unit pulses, softer).  Without it the
	// look drew them solid: the cloak's opacity follows the drawable's effective opacity, which a StealthUpdate keeps
	// pulsing, and a structure has none.  By the logic's clock, so a replay looks the same.
	{
		const Real seconds = (Real)TheGameLogic->getFrame() / LOGICFRAMES_PER_SECOND;
		size_t kept = 0;
		for( size_t i = 0; i < s_mmSceneryShimmering.size(); ++i )
		{
			Drawable *draw = TheGameClient->findDrawableByID( s_mmSceneryShimmering[ i ] );
			if( draw == NULL || draw->getStealthLook() != STEALTHLOOK_VISIBLE_FRIENDLY )
				continue;
			const Real phase = (Real)( ( (UnsignedInt)s_mmSceneryShimmering[ i ] * 2654435761u ) % 1000u ) * ( 2.0f * PI / 1000.0f );
			draw->setEffectiveOpacity( 0.2f + 0.2f * sinf( 2.0f * PI * seconds / 3.0f + phase ) );
			s_mmSceneryShimmering[ kept++ ] = s_mmSceneryShimmering[ i ];
		}
		s_mmSceneryShimmering.resize( kept );
	}
	if( s_mmSceneryShimmer.empty() || ( TheGameClient->getFrame() & 7 ) != 0 )
		return;
	Int set = 0;
	for( Drawable *draw = TheGameClient->firstDrawable(); draw; draw = draw->getNextDrawable() )
	{
		if( draw->getStealthLook() != STEALTHLOOK_NONE )
			continue;
		const Object *obj = draw->getObject();
		if( obj == NULL || !obj->isKindOf( KINDOF_STRUCTURE ) || obj->getStealth() != NULL )
			continue;
		const Coord3D *pos = obj->getPosition();
		for( size_t i = 0; i < s_mmSceneryShimmer.size(); ++i )
		{
			const MMSceneryBox &b = s_mmSceneryShimmer[ i ];
			if( pos->x >= b.x0 && pos->x <= b.x1 && pos->y >= b.y0 && pos->y <= b.y1 )
			{
				draw->setStealthLook( STEALTHLOOK_VISIBLE_FRIENDLY );
				draw->setEffectiveOpacity( 0.2f );
				s_mmSceneryShimmering.push_back( draw->getID() );
				++set;
				break;
			}
		}
	}
	if( set > 0 )
		DEBUG_LOG(( "MM SCENERY: shimmer on %d structures (frame %u)\n", set, TheGameClient->getFrame() ));
}

//-------------------------------------------------------------------------------------------------
/** Mirror Madness mm27: the director of General Kwai's two tank columns (AIUpdate.cpp carries them; their clocks and
	* ways are its, MMKwai_columnClock and MMKwai_routeAt).  2026-11-28 (the film before took
	* the player's camera): the camera starts at the back of the
	* column, behind its third last Battlemaster, tilted a little
	* more than before, and goes all the way to the Emperor at the
	* front in the time it used to stand there.  There it turns
	* round, so the whole column is seen, with the same tilt.
	* Then it does not follow the road but swings across to the
	* other column, in two thirds of the time that took: straight
	* at first, then curving to the side as it turns, until it
	* looks at the other Emperor.  From there it films slowly back
	* to the last Battlemasters, looks more and more down on the
	* way, and fades to black.  None of it is the player's camera:
	* it is one of its own, shown in the radar window and in its
	* shape, as the Olympia's film is.  The second
	* column sets off second_after (28 s) after the first (the "Armored Spearhead Division" timers: 30
	* seconds apart at the most; it was 2 minutes), and the film arrives at it arrive_after seconds
	* after that, 125 s after the first set off, as before, with both columns well in past their walls.
	* The camera's moves run smoothly into each other, without a jerk
	* or a stop, and it is still moving toward the column's end as
	* the picture fades.  So the parts' ends are keyframes the camera
	* passes through without stopping, as After Effects' smoothed
	* (Bezier) keyframes: its place, how fast it goes and the way it turns carry on from each part into the next
	* (mmKwaiHermite); only the film's very start is from rest (with the column).
	*  1. run_seconds: from over row run_from_row (the third from the back) up the first column to front_ahead ahead of its
	*     Emperor, cam_up over the road, cam_tilt down, looking the way it drives, still run_end_speed faster than the
	*     column there;
	*  2. turn_seconds: on past the front, slowing to leave_speed faster than the column, turning round (clockwise) to
	*     look back at the Emperor and the column behind it, still turning as the flight begins;
	*  3. flight_seconds: across to the second column's front in one smooth curve (off the first way at the speed it had
	*     there, onto the second at arrive_speed back over it), rising flight_rise at the middle, turning on the same way
	*     round (over the map's middle it looks east, at the quadrants every level has) to look back at that column's
	*     Emperor;
	*  4. glide_seconds: back over it toward its tail, to over row glide_to_row, slowing from arrive_speed to end_speed,
	*     up to glide_up, looking down more and more;
	*  5. fade_seconds: still going on back over it at end_speed, still turning down to end_tilt, as the window fades to
	*     black.  With no second column (Level 1) the window fades out instead as part 2 ends, the camera still going on
	*     away from the first column's front at leave_speed, looking back at it.
	* Each moment of it follows from the columns' clocks and the frame (smooth motion's blend included, so the camera
	* keeps step with the drawn tanks): nothing is remembered, and a saved game, a replay or its rewind films the same.
	* It is drawn into the radar window (mmKwaiPipRender) and heard as the window's own (mmKwaiSounds); the player's
	* camera and the sounds he hears from it are his.  For the picture and its sound only: nothing the game computes
	* changes. */
//-------------------------------------------------------------------------------------------------
extern Bool MMKwai_columnClock( Int column, Real *speed, Real *start, UnsignedInt *from );
extern Bool MMKwai_routeAt( Int column, Real s, Coord3D *at, Real *heading );
extern Bool MMKwai_routeProject( Int column, Real x, Real y, Real *s, Real *total );
extern Bool MMKwai_isColumnMember( const Object *obj );		// AIUpdate.cpp

/// (the test build's replay camera stood aside while the director filmed with the
/// player's camera: since then it films in the radar window, so it never takes the view)
Bool MMKwaiCinema_isFilming( void )
{
	return FALSE;
}

/// W3DTankDraw.cpp: a tank carried in Kwai's column kicks up a puff of dirt on one frame in this many (0: none)
Int MMKwai_dustEvery( void )
{
	return s_mmKwaiCamera.dustEvery > 0.0f ? (Int)( s_mmKwaiCamera.dustEvery + 0.5f ) : 0;
}

struct MMKwaiPose
{
	Coord3D eye;
	Real heading;			///< radians, 0 looks along +x
	Real tilt;				///< radians, 0 is level, down negative
};

static Real mmKwaiEase( Real t )
{
	if( t <= 0.0f )
		return 0.0f;
	if( t >= 1.0f )
		return 1.0f;
	return t * t * ( 3.0f - 2.0f * t );
}

/// a column's gap in the wall: how far along its way, the ground there
static Bool mmKwaiGap( Int column, Real *sGap, Coord3D *gap )
{
	char name[ 64 ];
	snprintf( name, sizeof( name ), "MM Kwai %d Gap", column );
	const Waypoint *wp = TheTerrainLogic->getWaypointByName( AsciiString( name ) );
	Real total = 0.0f;
	if( wp == NULL || !MMKwai_routeProject( column, wp->getLocation()->x, wp->getLocation()->y, sGap, &total ) )
		return FALSE;
	return MMKwai_routeAt( column, *sGap, gap, NULL );
}

/// how far behind its Emperor's middle row "row" of a column drives (counted from the front, 1 the first)
static Real mmKwaiRowBack( Real row )
{
	return s_mmKwaiCamera.firstRowBack + s_mmKwaiCamera.rowSpacing * ( row - 1.0f );
}

/// column "n"'s head along its way "tau" seconds after the first column set off (on frame "from1"): from its own clock
/// once it has set off; the second's, before it does, from where and when the map sets it off (lead_in out past its
/// gap, second_after seconds after the first); FALSE when neither can be told
static Bool mmKwaiHeadAt( Int column, Real tau, UnsignedInt from1, Real *s )
{
	const MMKwaiCameraSettings &c = s_mmKwaiCamera;
	Real v = 0.0f, start = 0.0f;
	UnsignedInt from = 0;
	if( MMKwai_columnClock( column, &v, &start, &from ) && v > 0.0f )
	{
		const Real t = tau - ( (Real)from - (Real)from1 ) / (Real)LOGICFRAMES_PER_SECOND;
		*s = start + v * ( t > 0.0f ? t : 0.0f );
		return TRUE;
	}
	Real sGap = 0.0f;
	Coord3D gap;
	if( column == 1 || !mmKwaiGap( column, &sGap, &gap ) )
		return FALSE;
	const Real t = tau - c.secondAfter;
	*s = sGap - c.leadIn + c.speed * ( t > 0.0f ? t : 0.0f );
	return TRUE;
}

/// the camera on column n's way at "s", "up" over the middle of its road, facing the way the column drives.  The way
/// is the column's waypoints joined by straight lines 40 apart: the camera's road is that way smoothed, a weighted
/// average over 60 either side (the weights falling off evenly), so the camera goes round its corners and its heading
/// turns steadily instead of by jerks at every waypoint.
/// The ground under it is averaged the same way.
static void mmKwaiOnRoad( Int column, Real s, Real up, Coord3D *eye, Real *heading )
{
	if( !MMKwai_routeAt( column, s, eye, heading ) )
		return;
	const Int HALF = 6;					// samples either side of s
	const Real STEP = 10.0f;			// this far apart along the way
	const Real SECANT = 20.0f;			// the way's direction at a sample: from this far behind it to this far ahead
	Real weights = 0.0f, dx = 0.0f, dy = 0.0f;
	Coord3D sum;
	sum.zero();
	for( Int k = -HALF; k <= HALF; ++k )
	{
		const Real w = (Real)( HALF + 1 - ( k < 0 ? -k : k ) );
		const Real at = s + STEP * (Real)k;
		Coord3D p, ahead, behind;
		Real h = 0.0f;
		MMKwai_routeAt( column, at, &p, &h );
		MMKwai_routeAt( column, at + SECANT, &ahead, &h );
		MMKwai_routeAt( column, at - SECANT, &behind, &h );
		sum.x += w * p.x;
		sum.y += w * p.y;
		sum.z += w * p.z;
		dx += w * ( ahead.x - behind.x );
		dy += w * ( ahead.y - behind.y );
		weights += w;
	}
	eye->x = sum.x / weights;
	eye->y = sum.y / weights;
	eye->z = sum.z / weights + up;
	*heading = atan2f( dy, dx );
}

/// when each part of the film begins, in seconds after the first column set off
struct MMKwaiTimes
{
	Real film, turn, flight, arrive, glideEnd, end;
};

static void mmKwaiTimes( MMKwaiTimes *t )
{
	const MMKwaiCameraSettings &c = s_mmKwaiCamera;
	t->arrive = c.secondAfter + c.arriveAfter;
	t->flight = t->arrive - c.flightSeconds;
	t->turn = t->flight - c.turnSeconds;
	t->film = t->turn - c.runSeconds;
	t->glideEnd = t->arrive + c.glideSeconds;
	t->end = t->glideEnd + c.fadeSeconds;
}

static Real mmKwaiPartOf( Real t, Real from, Real seconds )
{
	return seconds > 0.01f ? ( t - from ) / seconds : 1.0f;
}

/// a cubic Hermite curve: p0 at u = 0 and p1 at u = 1, leaving p0 with slope m0 and coming into p1 with slope m1 (both
/// per whole u): keyframes passed through smoothly, as After Effects' smoothed (Bezier) keyframes
static Real mmKwaiHermite( Real p0, Real m0, Real p1, Real m1, Real u )
{
	const Real u2 = u * u, u3 = u2 * u;
	return ( 2.0f * u3 - 3.0f * u2 + 1.0f ) * p0 + ( u3 - 2.0f * u2 + u ) * m0 + ( 3.0f * u2 - 2.0f * u3 ) * p1 + ( u3 - u2 ) * m1;
}

/// how far ahead of the first column's Emperor the camera is along its way at "tau" (negative: behind it): from over
/// row run_from_row (at the column's own pace) up to front_ahead ahead of it as the turn begins, then on past the front
/// as it turns round (run_end_speed faster than the column, slowing to leave_speed), and on at leave_speed after that
/// (the flight has taken it by then; with one column, as the window fades)
static Real mmKwaiAhead1( Real tau, const MMKwaiTimes &t )
{
	const MMKwaiCameraSettings &c = s_mmKwaiCamera;
	const Real turnSeconds = t.flight - t.turn;
	const Real aLeave = c.frontAhead + 0.5f * ( c.runEndSpeed + c.leaveSpeed ) * turnSeconds;
	if( tau < t.turn )
	{
		const Real runSeconds = t.turn - t.film;
		return mmKwaiHermite( -mmKwaiRowBack( c.runFromRow ), 0.0f, c.frontAhead, c.runEndSpeed * runSeconds,
			mmPipClamp01( mmKwaiPartOf( tau, t.film, runSeconds ) ) );
	}
	if( tau < t.flight )
		return mmKwaiHermite( c.frontAhead, c.runEndSpeed * turnSeconds, aLeave, c.leaveSpeed * turnSeconds,
			mmPipClamp01( mmKwaiPartOf( tau, t.turn, turnSeconds ) ) );
	return aLeave + c.leaveSpeed * ( tau - t.flight );
}

/// how far behind the second column's Emperor the camera is along its way at "tau": from front_ahead ahead of it as the
/// flight brings it there (going back over the column arrive_speed faster than it drives) to over row glide_to_row as
/// the glide ends (end_speed), and on back toward the tail at end_speed as the window fades: it never stops
static Real mmKwaiBehind2( Real tau, const MMKwaiTimes &t )
{
	const MMKwaiCameraSettings &c = s_mmKwaiCamera;
	const Real glideSeconds = t.glideEnd - t.arrive;
	const Real toRow = mmKwaiRowBack( c.glideToRow );
	if( tau < t.glideEnd )
		return mmKwaiHermite( -c.frontAhead, c.arriveSpeed * glideSeconds, toRow, c.endSpeed * glideSeconds,
			mmPipClamp01( mmKwaiPartOf( tau, t.arrive, glideSeconds ) ) );
	return toRow + c.endSpeed * ( tau - t.glideEnd );
}

/// an angle's difference brought into (-PI, PI]
static Real mmKwaiWrap( Real a )
{
	while( a > PI )
		a -= 2.0f * PI;
	while( a <= -PI )
		a += 2.0f * PI;
	return a;
}

/// mmKwaiOnRoad, and how that place moves for each unit further along the way ("perS")
static void mmKwaiOnRoadSlope( Int column, Real s, Real up, Coord3D *eye, Real *heading, Coord3D *perS )
{
	mmKwaiOnRoad( column, s, up, eye, heading );
	const Real ds = 20.0f;
	Coord3D a, b;
	Real h = 0.0f;
	mmKwaiOnRoad( column, s + ds, up, &b, &h );
	mmKwaiOnRoad( column, s - ds, up, &a, &h );
	perS->x = ( b.x - a.x ) / ( 2.0f * ds );
	perS->y = ( b.y - a.y ) / ( 2.0f * ds );
	perS->z = ( b.z - a.z ) / ( 2.0f * ds );
}

/** The film's shot "tau" seconds after the first column set off (on frame "from1"), how far it has faded to black (0
	* not at all, 1 black) and which part it is (1-5, as above); FALSE when there is none at this moment */
static Bool mmKwaiShot( Real tau, UnsignedInt from1, MMKwaiPose *pose, Real *fade, Int *part )
{
	const MMKwaiCameraSettings &c = s_mmKwaiCamera;
	MMKwaiTimes t;
	mmKwaiTimes( &t );
	*fade = 0.0f;
	*part = 0;
	// a second column to fly to: set off (its own clock), or still to set off by now (its place foretold from its gap);
	// none with no second way on the map (Level 1), nor when it never set off (the game was won first)
	Real v2 = 0.0f, start2 = 0.0f;
	UnsignedInt from2 = 0;
	const Bool setOff2 = MMKwai_columnClock( 2, &v2, &start2, &from2 ) && v2 > 0.0f;
	Real s2Arrive = 0.0f;
	const Bool two = mmKwaiHeadAt( 2, t.arrive, from1, &s2Arrive ) && ( setOff2 || tau < c.secondAfter + 1.0f );
	if( !setOff2 )
		v2 = c.speed;
	const Real end = two ? t.end : t.flight + c.fadeSeconds;
	if( tau < t.film || tau >= end )
		return FALSE;
	const Real tilt = -c.camTilt * PI / 180.0f;
	Real s1 = 0.0f, v1 = 0.0f, start1 = 0.0f;
	UnsignedInt fromClock1 = 0;
	if( !mmKwaiHeadAt( 1, tau, from1, &s1 ) || !MMKwai_columnClock( 1, &v1, &start1, &fromClock1 ) )
		return FALSE;
	// 1: from over the third row from the back up the column to its front, looking the way it drives
	if( tau < t.turn )
	{
		Real h = 0.0f;
		mmKwaiOnRoad( 1, s1 + mmKwaiAhead1( tau, t ), c.camUp, &pose->eye, &h );
		pose->heading = h;
		pose->tilt = tilt;
		*part = 1;
		return TRUE;
	}
	// the turn's start: where its heading is counted from
	Real s1Turn = s1;
	mmKwaiHeadAt( 1, t.turn, from1, &s1Turn );
	Coord3D atTurn;
	Real hRef = 0.0f;
	mmKwaiOnRoad( 1, s1Turn + c.frontAhead, c.camUp, &atTurn, &hRef );
	// where the flight brings it (the second column's front, looking back at its Emperor), and how far round it turns
	// from the turn's start: round clockwise to look back at the first column (-PI), on the same way round to that
	Coord3D to, toPerS;
	to.zero();
	toPerS.zero();
	Real hTo = 0.0f, thetaEnd = -PI, rate = 0.0f;
	if( two )
	{
		mmKwaiOnRoadSlope( 2, s2Arrive + c.frontAhead, c.camUp, &to, &hTo, &toPerS );
		hTo += PI;
		Real d = hTo - ( hRef - PI );
		while( d > 0.0f )
			d -= 2.0f * PI;
		while( d <= -2.0f * PI )
			d += 2.0f * PI;
		thetaEnd = -PI + d;
		rate = thetaEnd / ( t.arrive - t.turn );		// radians a second as the turn hands over to the flight
	}
	// how fast the heading turns as the turn begins (the run's, round the first way's bend there) and as the glide
	// begins (round the second way's): the turning carries on into both without a jolt
	const Real EPS = 0.05f;
	Real rateIn = 0.0f, rateOut = 0.0f;
	{
		Real sBefore = s1Turn;
		mmKwaiHeadAt( 1, t.turn - EPS, from1, &sBefore );
		Coord3D p;
		Real hBefore = hRef;
		mmKwaiOnRoad( 1, sBefore + mmKwaiAhead1( t.turn - EPS, t ), c.camUp, &p, &hBefore );
		rateIn = mmKwaiWrap( hRef - hBefore ) / EPS;
	}
	if( two )
	{
		Real sAfter = s2Arrive;
		mmKwaiHeadAt( 2, t.arrive + EPS, from1, &sAfter );
		Coord3D p;
		Real hAfter = hTo - PI;
		mmKwaiOnRoad( 2, sAfter - mmKwaiBehind2( t.arrive + EPS, t ), c.camUp, &p, &hAfter );
		rateOut = mmKwaiWrap( hAfter + PI - hTo ) / EPS;
	}
	// 2: on past the front, still faster than the column, turning round to look back at its Emperor and the column
	// (still turning as the flight takes it); with one column, then on away from it, looking back, as the window fades
	if( tau < t.flight || !two )
	{
		Real h = 0.0f;
		mmKwaiOnRoad( 1, s1 + mmKwaiAhead1( tau, t ), c.camUp, &pose->eye, &h );
		const Real turnSeconds = t.flight - t.turn;
		pose->heading = hRef + mmKwaiHermite( 0.0f, rateIn * turnSeconds, -PI, rate * turnSeconds,
			mmPipClamp01( mmKwaiPartOf( tau, t.turn, turnSeconds ) ) );
		pose->tilt = tilt;
		*part = 2;
		if( tau >= t.flight )
		{
			*fade = mmKwaiPartOf( tau, t.flight, c.fadeSeconds );
			*part = 5;
		}
		return TRUE;
	}
	// 3: across to the second column's front in one smooth curve, off the first way at the speed it had there and onto
	// the second at the speed the glide begins with, rising flight_rise at the middle, turning on to its Emperor
	if( tau < t.arrive )
	{
		const Real flightSeconds = t.arrive - t.flight;
		const Real u = mmPipClamp01( mmKwaiPartOf( tau, t.flight, flightSeconds ) );
		Real s1Leave = s1;
		mmKwaiHeadAt( 1, t.flight, from1, &s1Leave );
		Coord3D from, fromPerS;
		Real hFrom = 0.0f;
		mmKwaiOnRoadSlope( 1, s1Leave + mmKwaiAhead1( t.flight, t ), c.camUp, &from, &hFrom, &fromPerS );
		const Real mFrom = ( v1 + c.leaveSpeed ) * flightSeconds;		// along the first way, as it left it
		const Real mTo = ( v2 - c.arriveSpeed ) * flightSeconds;		// along the second (back over it: against its way)
		pose->eye.x = mmKwaiHermite( from.x, fromPerS.x * mFrom, to.x, toPerS.x * mTo, u );
		pose->eye.y = mmKwaiHermite( from.y, fromPerS.y * mFrom, to.y, toPerS.y * mTo, u );
		pose->eye.z = mmKwaiHermite( from.z, fromPerS.z * mFrom, to.z, toPerS.z * mTo, u )
			+ c.flightRise * 16.0f * u * u * ( 1.0f - u ) * ( 1.0f - u );
		pose->heading = hRef + mmKwaiHermite( -PI, rate * flightSeconds, thetaEnd, rateOut * flightSeconds, u );
		pose->tilt = tilt;
		*part = 3;
		return TRUE;
	}
	// the second column did not set off after all (the game was won as the film flew to it): the window fades out there
	if( !setOff2 )
	{
		if( tau >= t.arrive + c.fadeSeconds )
			return FALSE;
		pose->eye = to;
		pose->heading = hTo;
		pose->tilt = tilt;
		*fade = mmKwaiPartOf( tau, t.arrive, c.fadeSeconds );
		*part = 5;
		return TRUE;
	}
	// 4: back over it toward its tail (never stopping), rising a little and looking down more and more to the film's
	// end; 5: on so, as the window fades to black
	Real s2 = s2Arrive;
	mmKwaiHeadAt( 2, tau, from1, &s2 );
	const Real w = mmKwaiEase( mmKwaiPartOf( tau, t.arrive, t.end - t.arrive ) );
	Real h2 = 0.0f;
	mmKwaiOnRoad( 2, s2 - mmKwaiBehind2( tau, t ), c.camUp + ( c.glideUp - c.camUp ) * w, &pose->eye, &h2 );
	pose->heading = h2 + PI;
	pose->tilt = tilt + ( -c.endTilt * PI / 180.0f - tilt ) * w;
	if( tau >= t.glideEnd )
	{
		*fade = mmKwaiPartOf( tau, t.glideEnd, c.fadeSeconds );
		*part = 5;
	}
	else
		*part = 4;
	return TRUE;
}

static Bool s_mmKwaiPipLive = FALSE;				///< the window has a shot of the film this frame
static MMKwaiPose s_mmKwaiPipPose;					///< this one
static Real s_mmKwaiPipFade = 0.0f;					///< faded this far to black (0 not at all, 1 black)
static Int s_mmKwaiPart = 0;						///< the film's part last filmed (0 none), for the log

/* The film's sound (a helix is heard as the camera goes past it,
	 and so are the tanks), heard as the window's own, as the Olympia
	 window's is: the world's sounds stay the player's, heard from
	 his camera, and the window adds its own, flat, from no place in
	 the world, each as loud as the nearest of its kind is near the window's camera: the rumble of the China parade's
	 tanks (EA's Cin_TankAmbientLoop) by the nearest tank, the parade's march (Cin_ParadeMarchingLoop) by the nearest Red
	 Guard, a Helix's rotor (HelixAmbientLoop) by the nearest Helix; and every second or two a near tank revs as tanks do
	 moving off (BattleMasterTankMoveStart, the Emperor's OverlordTankMoveStart).  The window's copies of those sounds
	 (mmKwaiPipSound: the same sounds and volumes, Type ui as the Olympia window's) are made the first time the film
	 plays.  All of it fades with the picture.  Which tank revs goes by the frame, never by a random number.  Sound
	 only: nothing the game computes changes. */
struct MMKwaiPipLoop
{
	const char *name;
	AudioHandle handle;
	Real level;						///< of its own volume, as last asked for
	UnsignedInt retry;				///< cut off (its channel taken) or refused: the logic frame to ask again
};
static MMKwaiPipLoop s_mmKwaiPipRumble = { "MM_KwaiPipRumble", AHSV_Error, -1.0f, 0 };
static MMKwaiPipLoop s_mmKwaiPipMarch = { "MM_KwaiPipMarch", AHSV_Error, -1.0f, 0 };
static MMKwaiPipLoop s_mmKwaiPipRotor = { "MM_KwaiPipRotor", AHSV_Error, -1.0f, 0 };
static Bool s_mmKwaiSounding = FALSE;			///< the window's sounds are on
static UnsignedInt s_mmKwaiSoundFrame = 0;		///< the logic frame they were last seen to
static UnsignedInt s_mmKwaiNextRev = 0;			///< the logic frame a near tank revs next
static UnsignedInt s_mmKwaiSoundLogAt = 0;		///< the logic frame of the next once-a-second line in the log
static UnsignedInt s_mmKwaiRevs = 0;				///< revs played this film
static const Real MM_KWAI_RUMBLE_NEAR = 150.0f;	///< a tank this near the window's camera: the rumble at its full volume
static const Real MM_KWAI_RUMBLE_FAR = 1200.0f;	///< none from farther
static const Real MM_KWAI_MARCH_NEAR = 80.0f;		///< a Red Guard, the march
static const Real MM_KWAI_MARCH_FAR = 600.0f;
static const Real MM_KWAI_ROTOR_NEAR = 100.0f;		///< a Helix, its rotor
static const Real MM_KWAI_ROTOR_FAR = 900.0f;
static const Real MM_KWAI_REV_NEAR = 120.0f;		///< a tank revving
static const Real MM_KWAI_REV_FAR = 500.0f;
static const Int MM_KWAI_NEAREST = 6;

struct MMKwaiNear
{
	ObjectID id;
	Real d2;
	Bool emperor;
};

/// keeps `list` the MM_KWAI_NEAREST nearest so far, nearest first
static void mmKwaiNearAdd( MMKwaiNear *list, Int *count, ObjectID id, Real d2, Bool emperor )
{
	Int n = *count;
	if( n == MM_KWAI_NEAREST && d2 >= list[ n - 1 ].d2 )
		return;
	Int i = n < MM_KWAI_NEAREST ? n : n - 1;
	while( i > 0 && list[ i - 1 ].d2 > d2 )
	{
		list[ i ] = list[ i - 1 ];
		--i;
	}
	list[ i ].id = id;
	list[ i ].d2 = d2;
	list[ i ].emperor = emperor;
	if( n < MM_KWAI_NEAREST )
		*count = n + 1;
}

/// the distance of the nearest in `list`, a long way for none
static Real mmKwaiNearest( const MMKwaiNear *list, Int count )
{
	return count > 0 ? (Real)sqrt( (double)list[ 0 ].d2 ) : 1.0e9f;
}

/// how loud a sound is by the distance of what makes it: all of its volume from "full" in, none from "none" out
static Real mmKwaiLevel( Real distance, Real full, Real none )
{
	return mmPipClamp01( ( none - distance ) / ( none - full ) );
}

/// the window's copy "name" of EA's sound "from": the same sounds, flat (Type ui, as the Olympia window's), at most
/// "limit" at once
static void mmKwaiPipSound( const char *name, const char *from, Int limit )
{
	if( TheAudio->findAudioEventInfo( name ) != NULL )
		return;
	const AudioEventInfo *source = TheAudio->findAudioEventInfo( from );
	if( source == NULL )
	{
		DEBUG_LOG(( "MM KWAI SOUND: there is no %s to copy as %s\n", from, name ));
		return;
	}
	AudioEventInfo *pip = TheAudio->newAudioEventInfo( name );
	*pip = *source;
	pip->m_audioName = name;
	pip->m_type = ST_UI | ST_EVERYONE;
	pip->m_limit = limit;
	pip->m_priority = AP_LOW;
}

static void mmKwaiPipLoopStop( MMKwaiPipLoop *loop )
{
	if( loop->handle >= AHSV_FirstHandle && TheAudio != NULL )
		TheAudio->removeAudioEvent( loop->handle );		// the loop's own decay plays out
	loop->handle = AHSV_Error;
	loop->level = -1.0f;
	loop->retry = 0;
}

/// one of the window's loops, kept playing at this much of its own volume (off while it is next to nothing)
static void mmKwaiPipLoop( MMKwaiPipLoop *loop, Real level, UnsignedInt now )
{
	if( loop->handle >= AHSV_FirstHandle && !TheAudio->isCurrentlyPlaying( loop->handle ) )
	{
		loop->handle = AHSV_Error;		// cut off, or never given a channel: again in a moment
		loop->level = -1.0f;
		loop->retry = now + LOGICFRAMES_PER_SECOND / 2;
	}
	AudioEventRTS sound( loop->name );
	TheAudio->getInfoForAudioEvent( &sound );
	const AudioEventInfo *info = sound.getAudioEventInfo();
	if( info == NULL )
		return;
	if( loop->handle < AHSV_FirstHandle )
	{
		if( now < loop->retry || level < 0.05f )
			return;
		sound.setVolume( info->m_volume * level );
		loop->handle = TheAudio->addAudioEvent( &sound );
		loop->level = level;
		if( loop->handle < AHSV_FirstHandle )
			loop->retry = now + LOGICFRAMES_PER_SECOND / 2;		// the effects are off or muted
		return;
	}
	if( level < 0.02f )
	{
		mmKwaiPipLoopStop( loop );
		return;
	}
	if( fabsf( level - loop->level ) > 0.01f )
	{
		// EA's adjustVolumeOfPlayingAudio sets the sample's volume as given, without the effects slider: it goes in here
		TheAudio->adjustVolumeOfPlayingAudio( AsciiString( loop->name ), info->m_volume * level * TheAudio->getVolume( AudioAffect_Sound ) );
		loop->level = level;
	}
}

/// is one of the window's loops playing
static Bool mmKwaiPipLoopOn( const MMKwaiPipLoop *loop )
{
	return loop->handle >= AHSV_FirstHandle && TheAudio->isCurrentlyPlaying( loop->handle );
}

static void mmKwaiSounds( Bool live, const Coord3D *eye, Real fade )
{
	if( !live || eye == NULL || TheAudio == NULL || TheGameClient == NULL || TheGameLogic == NULL )
	{
		if( s_mmKwaiSounding )
		{
			mmKwaiPipLoopStop( &s_mmKwaiPipRumble );
			mmKwaiPipLoopStop( &s_mmKwaiPipMarch );
			mmKwaiPipLoopStop( &s_mmKwaiPipRotor );
			s_mmKwaiSounding = FALSE;
			DEBUG_LOG(( "MM KWAI SOUND frame %u: the window's sounds off (%u revs)\n", TheGameLogic ? TheGameLogic->getFrame() : 0, s_mmKwaiRevs ));
		}
		return;
	}
	if( TheGameLogic->isGamePaused() )
		return;		// the engine holds every sound then (as the Olympia window's)
	const UnsignedInt now = TheGameLogic->getFrame();
	if( s_mmKwaiSounding && now == s_mmKwaiSoundFrame )
		return;		// once a logic frame
	s_mmKwaiSoundFrame = now;
	if( !s_mmKwaiSounding )
	{
		mmKwaiPipSound( "MM_KwaiPipRumble", "Cin_TankAmbientLoop", 1 );
		mmKwaiPipSound( "MM_KwaiPipMarch", "Cin_ParadeMarchingLoop", 1 );
		mmKwaiPipSound( "MM_KwaiPipRotor", "HelixAmbientLoop", 1 );
		mmKwaiPipSound( "MM_KwaiPipBattleMasterRev", "BattleMasterTankMoveStart", 2 );
		mmKwaiPipSound( "MM_KwaiPipEmperorRev", "OverlordTankMoveStart", 2 );
		DEBUG_LOG(( "MM KWAI SOUND frame %u: the window's sounds on\n", now ));
		s_mmKwaiSoundLogAt = now + LOGICFRAMES_PER_SECOND;
		s_mmKwaiRevs = 0;
		s_mmKwaiSounding = TRUE;
	}

	// the nearest of each kind to the window's camera
	MMKwaiNear tanks[ MM_KWAI_NEAREST ], guards[ MM_KWAI_NEAREST ], helixes[ MM_KWAI_NEAREST ];
	Int nTanks = 0, nGuards = 0, nHelixes = 0;
	for( Drawable *draw = TheGameClient->firstDrawable(); draw != NULL; draw = draw->getNextDrawable() )
	{
		const Object *obj = draw->getObject();
		if( obj == NULL || obj->isEffectivelyDead() || obj->getContainedBy() != NULL || !MMKwai_isColumnMember( obj ) )
			continue;
		const Coord3D *at = draw->getPosition();
		const Real dx = at->x - eye->x, dy = at->y - eye->y, dz = at->z - eye->z;
		const Real d2 = dx * dx + dy * dy + dz * dz;
		if( obj->isKindOf( KINDOF_AIRCRAFT ) )
			mmKwaiNearAdd( helixes, &nHelixes, obj->getID(), d2, FALSE );
		else if( obj->isKindOf( KINDOF_INFANTRY ) )
			mmKwaiNearAdd( guards, &nGuards, obj->getID(), d2, FALSE );
		else if( obj->isKindOf( KINDOF_VEHICLE ) )
			mmKwaiNearAdd( tanks, &nTanks, obj->getID(), d2, obj->getTemplate()->getName().compare( "Tank_ChinaTankEmperor" ) == 0 );
	}
	const Real shown = 1.0f - fade;
	const Real dTank = mmKwaiNearest( tanks, nTanks ), dGuard = mmKwaiNearest( guards, nGuards ), dHelix = mmKwaiNearest( helixes, nHelixes );
	const Real rumble = shown * mmKwaiLevel( dTank, MM_KWAI_RUMBLE_NEAR, MM_KWAI_RUMBLE_FAR );
	const Real march = shown * mmKwaiLevel( dGuard, MM_KWAI_MARCH_NEAR, MM_KWAI_MARCH_FAR );
	const Real rotor = shown * mmKwaiLevel( dHelix, MM_KWAI_ROTOR_NEAR, MM_KWAI_ROTOR_FAR );
	mmKwaiPipLoop( &s_mmKwaiPipRumble, rumble, now );
	mmKwaiPipLoop( &s_mmKwaiPipMarch, march, now );
	mmKwaiPipLoop( &s_mmKwaiPipRotor, rotor, now );

	// a near tank revs, every 1.2 to 2.2 seconds
	if( now >= s_mmKwaiNextRev )
	{
		Int nearTanks = 0;		// (not "near": windef.h makes that word nothing)
		while( nearTanks < nTanks && tanks[ nearTanks ].d2 <= MM_KWAI_REV_FAR * MM_KWAI_REV_FAR )
			++nearTanks;
		const UnsignedInt mix = now * 2654435761u;
		if( nearTanks > 0 )
		{
			const MMKwaiNear &tank = tanks[ ( mix >> 16 ) % (UnsignedInt)nearTanks ];
			const Real level = shown * mmKwaiLevel( (Real)sqrt( (double)tank.d2 ), MM_KWAI_REV_NEAR, MM_KWAI_REV_FAR );
			AudioEventRTS rev( tank.emperor ? "MM_KwaiPipEmperorRev" : "MM_KwaiPipBattleMasterRev" );
			TheAudio->getInfoForAudioEvent( &rev );
			const AudioEventInfo *info = rev.getAudioEventInfo();
			if( info != NULL && level >= 0.05f )
			{
				rev.setVolume( info->m_volume * level );
				TheAudio->addAudioEvent( &rev );
				++s_mmKwaiRevs;
			}
		}
		s_mmKwaiNextRev = now + ( LOGICFRAMES_PER_SECOND * 6 ) / 5 + ( ( mix >> 8 ) % (UnsignedInt)LOGICFRAMES_PER_SECOND );
	}

	// once a second, what is heard
	if( now >= s_mmKwaiSoundLogAt )
	{
		s_mmKwaiSoundLogAt = now + LOGICFRAMES_PER_SECOND;
		DEBUG_LOG(( "MM KWAI SOUND frame %u: rumble %s at %.0f%% (nearest tank %.0f away), march %s at %.0f%% (nearest Red Guard %.0f), "
			"rotor %s at %.0f%% (nearest Helix %.0f); %u revs so far; the camera at (%.0f, %.0f, %.0f)\n", now,
			mmKwaiPipLoopOn( &s_mmKwaiPipRumble ) ? "on" : "off", rumble * 100.0f, dTank < 1.0e8f ? dTank : -1.0f,
			mmKwaiPipLoopOn( &s_mmKwaiPipMarch ) ? "on" : "off", march * 100.0f, dGuard < 1.0e8f ? dGuard : -1.0f,
			mmKwaiPipLoopOn( &s_mmKwaiPipRotor ) ? "on" : "off", rotor * 100.0f, dHelix < 1.0e8f ? dHelix : -1.0f,
			s_mmKwaiRevs, eye->x, eye->y, eye->z ));
	}
}

extern Bool TheMMMainViewDrewDrawables;		// W3DView.cpp
extern Region3D TheMMMainViewDrawnRegion;

/** Every frame the views gave drawables their draw, after them: while the radar window films, what it films that the
	* player's view did not draw (it gives the draw only to what is in its region) gets its draw here, once, as the view
	* gives it.  The draw is where a tank's turret and treads are posed, its dust kicked up, and the muzzle flashes of its
	* model put out: a model starts with them lit (W3DModelDraw::setModelState hides them before it makes the new model,
	* so only the first draw does), and a shot lights them until the next draw (W3DModelDraw::handleClientRecoil "will
	* only get called every frame that it is visible", EA).  Without it the window showed Division 2's Battlemasters with
	* their flashes lit from the moment they were made (film test 5b: they looked stuck in their firing).
	* The column's members get it wherever they are; any other unit, or anything that can fire, as near the window's
	* camera as a flash can be seen, in front of it, and round it (the land's trees, rocks and houses do not change
	* in their draw, and there are thousands of them round the columns). */
static void mmKwaiPipUpdate( void )
{
	if( !s_mmKwaiPipLive || !TheMMMainViewDrewDrawables || TheGameClient == NULL || TheTacticalView == NULL )
		return;
	const Region3D &r = TheMMMainViewDrawnRegion;
	const MMKwaiPose &pose = s_mmKwaiPipPose;
	const Real level = cosf( pose.tilt );
	const Real lookX = level * cosf( pose.heading ), lookY = level * sinf( pose.heading ), lookZ = sinf( pose.tilt );
	const Real SEEN_WITHIN = 2000.0f;		// a flash farther off is a pixel or two of the window's 512
	const Real ROUND_IT = 300.0f;				// so near that what is beside the camera reaches into the picture
	const Real CONE_COS = 0.7071f;			// 45 degrees round where it looks (the picture's corners are 37 off)
	Drawable *next = NULL;
	for( Drawable *draw = TheGameClient->firstDrawable(); draw != NULL; draw = next )
	{
		next = draw->getNextDrawable();
		const Coord3D *pos = draw->getPosition();
		if( pos->x >= r.lo.x && pos->x <= r.hi.x && pos->y >= r.lo.y && pos->y <= r.hi.y && pos->z >= r.lo.z && pos->z <= r.hi.z )
			continue;		// the view gave it its draw (GameClient::iterateDrawablesInRegion's own test)
		const Object *obj = draw->getObject();
		if( obj == NULL )
			continue;
		if( !MMKwai_isColumnMember( obj ) )
		{
			if( !obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isKindOf( KINDOF_VEHICLE ) && !obj->isKindOf( KINDOF_INFANTRY )
				&& !obj->isKindOf( KINDOF_AIRCRAFT ) )
				continue;
			const Real dx = pos->x - pose.eye.x, dy = pos->y - pose.eye.y, dz = pos->z - pose.eye.z;
			const Real d2 = dx * dx + dy * dy + dz * dz;
			if( d2 > SEEN_WITHIN * SEEN_WITHIN )
				continue;
			if( d2 > ROUND_IT * ROUND_IT && dx * lookX + dy * lookY + dz * lookZ < CONE_COS * sqrtf( d2 ) )
				continue;
		}
		draw->draw( TheTacticalView );
	}
}

/** (G63, 2026-12-14: the aircraft of the groups that come in did not stand on their decks, Mirror
	* Madness Level 3, Townes against Granger.)  The Olympia window films her groups far out at
	* sea while the player's view is on his base, and the view gives its draw only to what is in its region (W3DView,
	* drawDrawable).  A model the view did not draw stands where its object's transform puts it
	* (W3DModelDraw::reactToTransformChange), without what the draw adds to it: the lift that stands a parked carrier
	* Raptor on her deck (JetAIUpdate's instance matrix, its MinHeight 5 over her LandingDeckHeightOffset 45; EA's deck
	* places are 2.3 under the deck's top), a turret's aim, a lean.  So in the window her Raptors stood 5 lower, in her
	* deck, and her deck looked empty, while the player's own view, which draws them, showed them on it (replay
	* "ClaudeTest-GrangerDeck", the logic's heights checked: every Raptor 45 over her, as made).  As Kwai's film does
	* (mmKwaiPipUpdate, just above), what the window filmed the last frame that the view did not draw gets its draw
	* here, once, as the view gives it.  Every carrier these maps have (Granger's, Townes', Alexander's) is filmed by
	* this one window; the shell map's has no window.  The picture only: nothing the game computes reads any of it. */
static void mmOlympiaPipUpdate( void )
{
	if( !s_mmOlympiaPipFilmed || !TheMMMainViewDrewDrawables || TheGameClient == NULL || TheTacticalView == NULL || TheGameLogic == NULL )
		return;
	const Region3D &r = TheMMMainViewDrawnRegion;
	Vector3 look = s_mmPipTargetNow - s_mmPipEyeNow;
	const Real lookLength = look.Length();
	if( lookLength < 0.001f )
		return;
	look /= lookLength;
	const Real SEEN_WITHIN = 2000.0f;		// a Raptor farther off is a pixel or two of the window's 512
	const Real ROUND_IT = 300.0f;				// so near that what is beside the camera reaches into the picture
	const Real CONE_COS = 0.7071f;			// 45 degrees round where it looks (the picture's corners are 37 off)
	Int given = 0;
	Drawable *next = NULL;
	for( Drawable *draw = TheGameClient->firstDrawable(); draw != NULL; draw = next )
	{
		next = draw->getNextDrawable();
		const Coord3D *pos = draw->getPosition();
		if( pos->x >= r.lo.x && pos->x <= r.hi.x && pos->y >= r.lo.y && pos->y <= r.hi.y && pos->z >= r.lo.z && pos->z <= r.hi.z )
			continue;		// the view gave it its draw (GameClient::iterateDrawablesInRegion's own test)
		const Object *obj = draw->getObject();
		if( obj == NULL )
			continue;
		if( !obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isKindOf( KINDOF_VEHICLE ) && !obj->isKindOf( KINDOF_INFANTRY )
			&& !obj->isKindOf( KINDOF_AIRCRAFT ) )
			continue;
		const Real dx = pos->x - s_mmPipEyeNow.X, dy = pos->y - s_mmPipEyeNow.Y, dz = pos->z - s_mmPipEyeNow.Z;
		const Real d2 = dx * dx + dy * dy + dz * dz;
		if( d2 > SEEN_WITHIN * SEEN_WITHIN )
			continue;
		if( d2 > ROUND_IT * ROUND_IT && dx * look.X + dy * look.Y + dz * look.Z < CONE_COS * sqrtf( d2 ) )
			continue;
		draw->draw( TheTacticalView );
		++given;
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	if( now >= s_mmOlympiaPipDrawsLogged + 2 * LOGICFRAMES_PER_SECOND || now < s_mmOlympiaPipDrawsLogged )
	{
		s_mmOlympiaPipDrawsLogged = now;
		DEBUG_LOG(( "MM OLYMPIA PIP DRAWS frame %u: %d drawables the window films and the view did not draw given their draw (the camera at %.0f,%.0f,%.0f)\n",
			now, given, s_mmPipEyeNow.X, s_mmPipEyeNow.Y, s_mmPipEyeNow.Z ));
	}
}

/// every drawn frame, before the views update: the window's shot of this moment, if the film is on
static void mmKwaiDirect( void )
{
	Bool live = FALSE;
	MMKwaiPose pose;
	pose.eye.zero();
	pose.heading = 0.0f;
	pose.tilt = 0.0f;
	Real fade = 0.0f;
	Int part = 0;
	if( TheGameLogic != NULL && TheTerrainLogic != NULL && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
	{
		Real v1 = 0.0f, start1 = 0.0f;
		UnsignedInt from1 = 0;
		if( MMKwai_columnClock( 1, &v1, &start1, &from1 ) && v1 > 0.0f )
		{
			// the tanks are drawn a blend between the last two ticks (W3DSmoothMotion.h): so is their film
			const Real behind = TheSmoothMotionActive ? 1.0f - TheSmoothMotionAlpha : 0.0f;
			const Real tau = ( (Real)TheGameLogic->getFrame() - (Real)from1 - behind ) / (Real)LOGICFRAMES_PER_SECOND;
			live = mmKwaiShot( tau, from1, &pose, &fade, &part );
		}
	}
	if( part != s_mmKwaiPart )
	{
		static const char *const PARTS[] = { "over", "up the first column", "turned round at its front",
			"across to the second column", "back over the second column", "fading to black" };
		DEBUG_LOG(( "MM KWAI DIRECTOR frame %u: the window's film: %s\n", TheGameLogic ? TheGameLogic->getFrame() : 0,
			PARTS[ part >= 0 && part <= 5 ? part : 0 ] ));
		s_mmKwaiPart = part;
	}
	s_mmKwaiPipLive = live;
	if( live )
	{
		s_mmKwaiPipPose = pose;
		s_mmKwaiPipFade = mmPipClamp01( fade );
	}
	else
		s_mmKwaiPipFade = 0.0f;
	mmKwaiSounds( live, live ? &pose.eye : NULL, s_mmKwaiPipFade );
}

/// (fish) the wing tips bend a moment after the wings
static void mmSceneryGullTips( RenderObjClass *gull, Int tipL, Int tipR, Real tip )
{
	if( tipL > 0 )
	{
		Matrix3D w( true );
		w.Rotate_X( tip );
		gull->Control_Bone( tipL, w );
	}
	if( tipR > 0 )
	{
		Matrix3D w( true );
		w.Rotate_X( -tip );
		gull->Control_Bone( tipR, w );
	}
}

/// a gull where she is, heading and banking so, her wings up by `flap` (radians) from level
static void mmSceneryGullPose( RenderObjClass *gull, Int wingL, Int wingR, const Vector3 &at, Real heading, Real bank, Real flap )
{
	Matrix3D m( true );
	m.Set_Translation( at );
	m.Rotate_Z( heading );
	m.Rotate_X( bank );
	gull->Set_Transform( m );
	if( wingL > 0 )
	{
		Matrix3D w( true );
		w.Rotate_X( flap );
		gull->Control_Bone( wingL, w );
	}
	if( wingR > 0 )
	{
		Matrix3D w( true );
		w.Rotate_X( -flap );
		gull->Control_Bone( wingR, w );
	}
}

/// her wings at this moment: beating, then a glide on them held a little up
static Real mmSceneryFlap( Real seconds, Real phase, Real glide )
{
	const Real cycle = seconds / glide + phase * 0.159f;
	const Real inCycle = cycle - floorf( cycle );
	const Real beat = 0.62f * sinf( 2.0f * PI * 3.1f * seconds + phase );
	const Real held = 0.10f;
	if( inCycle < 0.55f )
		return beat;
	if( inCycle < 0.62f )
	{
		const Real u = ( inCycle - 0.55f ) / 0.07f;
		return beat + ( held - beat ) * u;
	}
	if( inCycle > 0.93f )
	{
		const Real u = ( inCycle - 0.93f ) / 0.07f;
		return held + ( beat - held ) * u;
	}
	return held;
}

static void mmSceneryShowFlock( MMSceneryFlock &flock, Bool show )
{
	if( flock.shown == show )
		return;
	flock.shown = show;
	for( size_t i = 0; i < flock.gulls.size(); ++i )
		flock.gulls[ i ]->Set_Hidden( !show );
}

static void mmSceneryFlockUpdate( MMSceneryFlock &flock, Real seconds, UnsignedInt frame )
{
	Vector3 from( 0.0f, 0.0f, 0.0f ), to( 0.0f, 0.0f, 0.0f );
	Real local = 0.0f, length = 0.0f;
	Real roamHeading = 0.0f, roamBank = 0.0f;
	Vector3 roamCentre( 0.0f, 0.0f, 0.0f );
	if( flock.roam )
	{
		// round its loop at its speed, always in the air: x = rx (cos a + w cos(2a + 1.3)), y = ry (sin a + w sin(2a + 0.4)),
		// turned by tilt round its centre, a slow rise and fall on it, banked into its turn
		const Real w = flock.speed / ( 0.5f * ( flock.x1 + flock.y1 ) );
		const Real a = 2.0f * PI * flock.start + w * seconds;
		const Real c1 = cosf( a ), s1 = sinf( a ), c2 = cosf( 2.0f * a + 1.3f ), s2 = sinf( 2.0f * a + 0.4f );
		const Real s2b = sinf( 2.0f * a + 1.3f ), c2b = cosf( 2.0f * a + 0.4f );
		const Real ex = flock.x1 * ( c1 + flock.wobble * c2 ), ey = flock.y1 * ( s1 + flock.wobble * s2 );
		const Real dx = flock.x1 * ( -s1 - 2.0f * flock.wobble * s2b ), dy = flock.y1 * ( c1 + 2.0f * flock.wobble * c2b );
		const Real ddx = flock.x1 * ( -c1 - 4.0f * flock.wobble * c2 ), ddy = flock.y1 * ( -s1 - 4.0f * flock.wobble * s2 );
		const Real ct = cosf( flock.tilt ), st = sinf( flock.tilt );
		roamCentre.Set( flock.x0 + ex * ct - ey * st, flock.y0 + ex * st + ey * ct,
			flock.height + 16.0f * sinf( 0.7f * a + 6.2832f * mmSceneryHash( flock.seed, 999 ) ) );
		roamHeading = atan2f( dx * st + dy * ct, dx * ct - dy * st );
		const Real speed2 = dx * dx + dy * dy;
		const Real turn = speed2 > 1.0f ? w * ( dx * ddy - dy * ddx ) / speed2 : 0.0f;		// radians a second, anticlockwise +
		roamBank = __max( -0.45f, __min( 0.45f, -4.0f * turn ) );
		mmSceneryShowFlock( flock, TRUE );
	}
	else if( flock.camera )
	{
		// across in front of the first arrival shot's camera, a little over it
		const Real delay = 0.6f, crossing = 4.4f;
		if( s_mmPipFirstShotFrame == 0 || frame < s_mmPipFirstShotFrame )
		{
			mmSceneryShowFlock( flock, FALSE );
			return;
		}
		local = (Real)( frame - s_mmPipFirstShotFrame ) / LOGICFRAMES_PER_SECOND - delay;
		Vector3 ahead = s_mmPipFirstShotAim - s_mmPipFirstShotEye;
		ahead.Z = 0.0f;
		if( ahead.Length() < 1.0f )
			ahead.Set( 1.0f, 0.0f, 0.0f );
		ahead.Normalize();
		const Vector3 right( ahead.Y, -ahead.X, 0.0f );
		// a little over the camera's own height (the window sees about 22 degrees up from where it looks), between
		// it and her bow
		const Vector3 middle = s_mmPipFirstShotEye + ahead * 115.0f + Vector3( 0.0f, 0.0f, 12.0f );
		from = middle - right * 240.0f;
		to = middle + right * 240.0f;
		length = ( to - from ).Length();
		flock.speed = length / crossing;
		if( local < 0.0f || local > crossing )
		{
			mmSceneryShowFlock( flock, FALSE );
			return;
		}
	}
	else
	{
		from.Set( flock.x0, flock.y0, flock.height );
		to.Set( flock.x1, flock.y1, flock.height );
		length = ( to - from ).Length();
		local = seconds - flock.start;
		if( flock.every > 0.0f && local > 0.0f )
			local = fmodf( local, flock.every );
		if( local < 0.0f || local * flock.speed > length )
		{
			mmSceneryShowFlock( flock, FALSE );
			return;
		}
	}
	Vector3 centre;
	Real heading;
	if( flock.roam )
	{
		centre = roamCentre;
		heading = roamHeading;
	}
	else
	{
		mmSceneryShowFlock( flock, TRUE );
		const Real u = length > 1.0f ? local * flock.speed / length : 0.0f;
		centre = from + ( to - from ) * u;
		heading = atan2f( to.Y - from.Y, to.X - from.X );
	}
	const Real c = cosf( heading ), s = sinf( heading );
	for( size_t i = 0; i < flock.gulls.size(); ++i )
	{
		const Real ph = flock.phase[ i ];
		const Real along = flock.along[ i ] + 5.0f * sinf( 0.7f * seconds + ph );
		const Real across = flock.across[ i ] + 4.0f * sinf( 0.5f * seconds + 2.0f * ph );
		const Real up = flock.up[ i ] + 3.5f * sinf( 1.1f * seconds + 3.0f * ph );
		const Vector3 at( centre.X + along * c - across * s, centre.Y + along * s + across * c, centre.Z + up );
		const Real bank = roamBank + 0.16f * sinf( 0.6f * seconds + ph );
		mmSceneryGullPose( flock.gulls[ i ], flock.wingL[ i ], flock.wingR[ i ], at, heading + 0.08f * sinf( 0.4f * seconds + ph ), bank,
			mmSceneryFlap( seconds, ph, flock.glide[ i ] ) );
		if( flock.tipL[ i ] > 0 || flock.tipR[ i ] > 0 )		// (fish)
			mmSceneryGullTips( flock.gulls[ i ], flock.tipL[ i ], flock.tipR[ i ], 0.75f * mmSceneryFlap( seconds - 0.055f, ph, flock.glide[ i ] ) - 0.10f );
	}
}

/** Each frame before anything is drawn: the map's scenery read when a map comes in, shown once the sea is open, and
	* moved to where the logic's clock puts it. */
static void mmSceneryUpdate( void )
{
	if( TheGlobalData == NULL || TheGameLogic == NULL || TheTerrainLogic == NULL || W3DDisplay::m_3DScene == NULL )
		return;
	// 2026-12-11 (G33): the menu's map too.  The shell map scenario (ShellMapScenario ExpandedCam, the menu's
	// map since G30b) has its own MMScenery.txt - the sky dome, the sea to the horizon, the far mesas and the city,
	// the gulls - and the menu skipped it ("the shell's map has none" was true of EA's), so past its edge the menu
	// showed black.   Between games
	// there is still no map at all.
	if( !TheGameLogic->isInGame() )
		return;
	if( !s_mmSceneryRead || TheGlobalData->m_mapName != s_mmSceneryMap )
	{
		mmSceneryRelease();
		s_mmSceneryRead = TRUE;
		s_mmSceneryMap = TheGlobalData->m_mapName;
		mmSceneryLoad( s_mmSceneryMap );
	}
	if( s_mmScenerySky.empty() && s_mmSceneryBergs.empty() && s_mmSceneryFlocks.empty() && s_mmScenerySeaBoxes == 0 && s_mmScenerySchools.empty() )
		return;

	Bool open = TheTerrainLogic->getActiveBoundary() >= 1;
	if( s_mmSceneryWithBorder )		// (mm27) Kwai's land: once the border shroud is off, the land round the map is seen
	{
		open = TheTerrainRenderObject != NULL && TheTerrainRenderObject->getShroud() != NULL &&
			TheTerrainRenderObject->getShroud()->getBorderShroudLevel() == (W3DShroudLevel)TheGlobalData->m_clearAlpha;
	}
	if( open != s_mmSceneryShown )
	{
		s_mmSceneryShown = open;
		mmScenerySeaView( open );
		for( size_t i = 0; i < s_mmSceneryBergs.size(); ++i )
		{
			s_mmSceneryBergs[ i ].body->Set_Hidden( !open );
			if( s_mmSceneryBergs[ i ].halo )
				s_mmSceneryBergs[ i ].halo->Set_Hidden( !open );
		}
		for( size_t f = 0; f < s_mmSceneryFlocks.size(); ++f )
			mmSceneryShowFlock( s_mmSceneryFlocks[ f ], FALSE );
		if( !open )
			mmScenerySchoolsUpdate( 0.0f, FALSE, 0.0f, 0.0f );		// (fish)
	}
	if( !open )
		return;

	const UnsignedInt frame = TheGameLogic->getFrame();
	// (G75) between the ticks too: the gulls and the ice moved in the logic's 60 steps a second under a 240 Hz
	// picture, and the menu's gulls shuddered beside the smooth camera
	Real tickFraction = GameEngine_logicTickFraction();
	if( tickFraction < 0.0f ) tickFraction = 0.0f;
	if( tickFraction > 1.0f ) tickFraction = 1.0f;
	const Real seconds = s_menuClock.on ? (Real)s_menuClock.seconds : ( (Real)frame + tickFraction ) / LOGICFRAMES_PER_SECOND;		// (G394)
	for( size_t i = 0; i < s_mmSceneryBergs.size(); ++i )
	{
		const MMSceneryBerg &berg = s_mmSceneryBergs[ i ];
		const Real w = 2.0f * PI / berg.driftSeconds;
		const Real x = berg.x + berg.drift * sinf( w * seconds + berg.phase );
		const Real y = berg.y + 0.6f * berg.drift * sinf( 0.73f * w * seconds + 1.7f * berg.phase );
		const Real yaw = berg.yaw + berg.turn * sinf( 2.0f * PI * seconds / berg.turnSeconds + berg.phase );
		const Real bob = berg.bob * sinf( 2.0f * PI * seconds / 6.3f + 2.3f * berg.phase );
		Matrix3D m( true );
		m.Set_Translation( Vector3( x, y, berg.z + bob ) );
		m.Rotate_Z( yaw );
		berg.body->Set_Transform( m );
		if( berg.halo )
		{
			Matrix3D h( true );
			h.Set_Translation( Vector3( x, y, berg.z ) );
			h.Rotate_Z( yaw );
			berg.halo->Set_Transform( h );
		}
	}
	for( size_t f = 0; f < s_mmSceneryFlocks.size(); ++f )
		mmSceneryFlockUpdate( s_mmSceneryFlocks[ f ], seconds, frame );
	if( !s_mmScenerySchools.empty() && TheTacticalView != NULL )		// (fish)
	{
		Coord3D look;
		TheTacticalView->getPosition( &look );
		mmScenerySchoolsUpdate( seconds, TRUE, look.x, look.y );
	}
}

/** RTS3DScene::Render, at the start of every pass that draws the picture (the player's view, the Olympia window): the
	* sky round the camera of that pass, drawn first and written into no depth, so everything after it - the ground, the
	* water over it, the ships, the far ice - is drawn in front.  Not in a shadow pass, nor for a camera whose clip
	* planes do not hold it (the isometric view's, from far off), nor in the water's mirror: EA's water multiplies that
	* picture into the sea (its background is white, "no change"), so the sky there only darkened the far sea in the
	* shapes of the mountains. */
void MMScenery_RenderSky( RenderInfoClass &rinfo )
{
	if( !s_mmSceneryShown || s_mmScenerySky.empty() )
		return;
	if( rinfo.Current_Override_Flags() & RenderInfoClass::RINFO_OVERRIDE_SHADOW_RENDERING )
		return;
	float zNear = 0.0f, zFar = 0.0f;
	rinfo.Camera.Get_Clip_Planes( zNear, zFar );
	if( zNear > 100.0f || zFar < s_mmScenerySkyRadius )
		return;
	{
		// the mirror's camera (W3DWater renderMirror) is the view reflected in the sea: a left-handed frame
		const Matrix3D &view = rinfo.Camera.Get_Transform();
		const Real handed = view[ 0 ][ 0 ] * ( view[ 1 ][ 1 ] * view[ 2 ][ 2 ] - view[ 1 ][ 2 ] * view[ 2 ][ 1 ] )
			- view[ 0 ][ 1 ] * ( view[ 1 ][ 0 ] * view[ 2 ][ 2 ] - view[ 1 ][ 2 ] * view[ 2 ][ 0 ] )
			+ view[ 0 ][ 2 ] * ( view[ 1 ][ 0 ] * view[ 2 ][ 1 ] - view[ 1 ][ 1 ] * view[ 2 ][ 0 ] );
		if( handed < 0.0f )
			return;
	}
	Matrix3D at( true );
	at.Set_Translation( rinfo.Camera.Get_Position() );
	for( size_t i = 0; i < s_mmScenerySky.size(); ++i )
	{
		RenderObjClass *part = s_mmScenerySky[ i ];
		part->Set_Transform( at );
		part->Set_Hidden( FALSE );
		part->Set_Visible( TRUE );
		part->Render( rinfo );
	}
	WW3D::Flush( rinfo );
}

/// how far a camera must see for the sky and what stands under it, 0 with none shown
Real MMScenery_FarPlane( void )
{
	if( !s_mmSceneryShown || s_mmScenerySkyRadius <= 0.0f )
		return 0.0f;
	return s_mmScenerySkyRadius * 1.04f + 500.0f;
}

static Real s_mmPipShade = 1.0f;		///< (mm27) how much of the window's picture shows: 1 all of it, 0 black (Kwai's film fading out)

/** (mm27, 2026-11-28) General Kwai's columns filmed into the radar
	* window as the Olympia is: not with the player's camera but with one
	* of its own, in the shape of the radar window.  The director's shot of
	* this frame (mmKwaiDirect), drawn from the window's own camera into
	* the window's texture; TRUE when it filmed this frame. */
static Bool mmKwaiPipRender( RTS3DScene *scene )
{
	if( !s_mmKwaiPipLive )
		return FALSE;
	if( s_mmPipTexture == NULL )
		s_mmPipTexture = DX8Wrapper::Create_Render_Target( MM_PIP_TEXTURE_SIZE, MM_PIP_TEXTURE_SIZE );
	if( s_mmPipCamera == NULL )
		s_mmPipCamera = NEW_REF( CameraClass, () );
	if( s_mmPipTexture == NULL || s_mmPipCamera == NULL )
		return FALSE;
	const MMKwaiPose &pose = s_mmKwaiPipPose;
	const Vector3 eye( pose.eye.x, pose.eye.y, pose.eye.z );
	const Real across = cosf( pose.tilt );
	const Vector3 target( eye.X + 100.0f * across * cosf( pose.heading ), eye.Y + 100.0f * across * sinf( pose.heading ),
		eye.Z + 100.0f * sinf( pose.tilt ) );
	Matrix3D look;
	look.Look_At( eye, target, 0.0f );
	s_mmPipCamera->Set_Transform( look );
	s_mmPipCamera->Set_Viewport( Vector2( 0.0f, 0.0f ), Vector2( 1.0f, 1.0f ) );
	const Real aspect = s_mmPipAspect > 0.1f ? s_mmPipAspect : 1.4f;
	s_mmPipCamera->Set_View_Plane( MM_PIP_FOV, 2.0f * atanf( tanf( MM_PIP_FOV * 0.5f ) / aspect ) );
	// out to the sky round the land (mm27 scenery) when it is shown, and across the map in any case
	const Real sceneryFar = MMScenery_FarPlane();
	s_mmPipCamera->Set_Clip_Planes( 2.0f, sceneryFar > 20000.0f ? sceneryFar : 20000.0f );
	s_mmPipCamera->Apply();

	DX8Wrapper::Set_Render_Target_With_Z( s_mmPipTexture );
	WW3D::Begin_Render( true, true, Vector3( 0.0f, 0.0f, 0.0f ), 1.0f );
	WW3D::Render( scene, s_mmPipCamera );
	WW3D::End_Render( false );
	DX8Wrapper::Set_Render_Target( (IDirect3DSurface9 *)NULL );
	s_mmPipEyeNow = eye;
	s_mmPipTargetNow = target;
	s_mmPipShade = 1.0f - s_mmKwaiPipFade;
	s_mmPipLive = TRUE;
	return TRUE;
}

static void mmOlympiaPipRender( RTS3DScene *scene )
{
	s_mmPipLive = FALSE;
	s_mmOlympiaPipFilmed = FALSE;
	s_mmPipShade = 1.0f;
	if( scene == NULL || TheThingFactory == NULL || TheGameClient == NULL || TheGameLogic == NULL || TheTerrainLogic == NULL || TheAudio == NULL )
	{
		REF_PTR_RELEASE( s_mmPipTexture );
		mmOlympiaPipSoundStop();
		return;
	}
	if( mmKwaiPipRender( scene ) )		// (mm27) General Kwai's columns, on his map (the Olympia's are on Granger's)
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	if( now < s_mmPipLastFrame || ( now == 0 && s_mmPipLastFrame != 0 ) )
		mmOlympiaPipForget();		// a new game, or a replay gone back
	s_mmPipLastFrame = now;

	// her wrecks (MM_OlympiaWreck<n>) and her carriers (MM_MirrorMadnessCarrier<n>), at most three of each
	const ThingTemplate *wreckTemplates[ MM_PIP_GROUPS + 1 ];
	const ThingTemplate *carrierTemplates[ MM_PIP_GROUPS + 1 ];
	Bool any = FALSE;
	for( Int g = 1; g <= MM_PIP_GROUPS; ++g )
	{
		char name[ 64 ];
		snprintf( name, sizeof( name ), "MM_OlympiaWreck%d", g );
		wreckTemplates[ g ] = TheThingFactory->findTemplate( AsciiString( name ), FALSE );
		snprintf( name, sizeof( name ), "MM_MirrorMadnessCarrier%d", g );
		carrierTemplates[ g ] = TheThingFactory->findTemplate( AsciiString( name ), FALSE );
		any = any || wreckTemplates[ g ] != NULL || carrierTemplates[ g ] != NULL;
	}
	if( !any )
	{
		REF_PTR_RELEASE( s_mmPipTexture );
		mmOlympiaPipSoundStop();
		s_mmPipBurningCount = 0;
		return;
	}
	const ThingTemplate *raptorTemplate = TheThingFactory->findTemplate( AsciiString( "MM_OlympiaRaptor" ), FALSE );

	Drawable *wreck = NULL;
	if( s_mmPipWreck != INVALID_DRAWABLE_ID )
	{
		wreck = TheGameClient->findDrawableByID( s_mmPipWreck );
		if( wreck == NULL || now < s_mmPipStart )
		{
			wreck = NULL;
			s_mmPipWreck = INVALID_DRAWABLE_ID;
		}
	}
	Drawable *carriers[ MM_PIP_GROUPS + 1 ] = { NULL, NULL, NULL, NULL };
	DrawableID burning[ MM_PIP_BURNERS ];		// her Raptors' afterburners lit now, and which of them were not at the last look
	Int burningCount = 0;
	const Drawable *lit[ MM_PIP_BURNERS ];
	Int litCount = 0;
	for( Drawable *d = TheGameClient->firstDrawable(); d != NULL; d = d->getNextDrawable() )
	{
		const ThingTemplate *t = d->getTemplate();
		if( t != NULL && t == raptorTemplate )
		{
			if( d->getModelConditionFlags().test( MODELCONDITION_JETAFTERBURNER ) && burningCount < MM_PIP_BURNERS )
			{
				Bool before = FALSE;
				for( Int i = 0; i < s_mmPipBurningCount && !before; ++i )
					before = s_mmPipBurning[ i ] == d->getID();
				if( !before )
					lit[ litCount++ ] = d;
				burning[ burningCount++ ] = d->getID();
			}
			continue;
		}
		for( Int g = 1; g <= MM_PIP_GROUPS; ++g )
		{
			if( t == NULL )
				break;
			if( t == wreckTemplates[ g ] && wreck == NULL && s_mmPipWreck == INVALID_DRAWABLE_ID &&
					d->getModelConditionFlags().test( MODELCONDITION_RUBBLE ) )
			{
				wreck = d;
				s_mmPipWreck = d->getID();
				s_mmPipStart = now;
			}
			else if( t == carrierTemplates[ g ] )
				carriers[ g ] = d;
		}
	}
	if( wreck != NULL && (Real)( now - s_mmPipStart ) >= MM_PIP_ORBIT_SECONDS * LOGICFRAMES_PER_SECOND )
		wreck = NULL;		// her turn is over: the radar again

	// the arrival: where each carrier is, and once all of them are in, whose turn it is
	Bool known = FALSE, allIn = TRUE;
	for( Int g = 1; g <= MM_PIP_GROUPS; ++g )
	{
		Drawable *d = carriers[ g ];
		if( d == NULL )
		{
			if( s_mmPipCarrier[ g ] != INVALID_DRAWABLE_ID )
				s_mmPipGone[ g ] = TRUE;
			continue;
		}
		const Bool first = s_mmPipCarrier[ g ] != d->getID();
		if( first )
		{
			s_mmPipCarrier[ g ] = d->getID();
			s_mmPipEntered[ g ] = 0;
			s_mmPipAllIn[ g ] = FALSE;
			s_mmPipInBefore[ g ] = FALSE;
			s_mmPipGone[ g ] = FALSE;
		}
		const Int in = mmOlympiaPipInside( d );
		if( in > 0 && s_mmPipEntered[ g ] == 0 )
			s_mmPipEntered[ g ] = now != 0 ? now : 1;
		if( in == 2 )
		{
			if( first )
				s_mmPipInBefore[ g ] = TRUE;
			s_mmPipAllIn[ g ] = TRUE;
		}
		known = TRUE;
		if( !s_mmPipAllIn[ g ] )
			allIn = FALSE;
	}
	if( s_mmPipArrivalStart == 0 && known && allIn )
		s_mmPipArrivalStart = now != 0 ? now : 1;
	Bool arriving = FALSE;
	Vector3 arrivalEye( 0.0f, 0.0f, 0.0f ), arrivalTarget( 0.0f, 0.0f, 0.0f );
	const Drawable *filmed = NULL;		// the carrier whose shot (or the swing over to it) this is
	if( wreck == NULL && s_mmPipArrivalStart != 0 )
	{
		// every group in turn, in the order they came in (the lower number first when they came in together)
		Int order[ MM_PIP_GROUPS ];
		Int shots = 0;
		Bool used[ MM_PIP_GROUPS + 1 ] = { FALSE, FALSE, FALSE, FALSE };
		for( Int pick = 0; pick < MM_PIP_GROUPS; ++pick )
		{
			Int best = 0;
			for( Int g = 1; g <= MM_PIP_GROUPS; ++g )
			{
				if( used[ g ] || s_mmPipEntered[ g ] == 0 || s_mmPipInBefore[ g ] )
					continue;
				if( best == 0 || s_mmPipEntered[ g ] < s_mmPipEntered[ best ] )
					best = g;
			}
			if( best == 0 )
				break;
			used[ best ] = TRUE;
			order[ shots++ ] = best;
		}
		const Real shotFrames = MM_PIP_ARRIVAL_SECONDS * LOGICFRAMES_PER_SECOND;
		const Real zoomFrames = MM_PIP_ARRIVAL_ZOOM_SECONDS * LOGICFRAMES_PER_SECOND;
		Real local = (Real)( now - s_mmPipArrivalStart );
		Int shot = 0;
		while( shot < shots )
		{
			const Real length = ( shot == 0 ? 0.0f : zoomFrames ) + shotFrames;
			if( local < length )
				break;
			local -= length;
			++shot;
		}
		if( shot < shots && carriers[ order[ shot ] ] != NULL )
		{
			Vector3 startEye, aim;
			mmOlympiaPipArrivalPose( carriers[ order[ shot ] ], &startEye, &aim );
			if( shot > 0 && local < zoomFrames )
			{
				// the quick swing over from the last one to where this one's camera will wait
				Real u = local / zoomFrames;
				u = u * u * ( 3.0f - 2.0f * u );
				arrivalEye = s_mmPipLastEye + ( startEye - s_mmPipLastEye ) * u;
				arrivalTarget = s_mmPipLastTarget + ( aim - s_mmPipLastTarget ) * u;
			}
			else
			{
				if( s_mmPipShotEyeFor != shot )
				{
					s_mmPipShotEye = startEye;		// it waits here while she sails at it
					s_mmPipShotEyeFor = shot;
					if( shot == 0 )
					{
						// (mm26 scenery) the gulls that fly by this camera (mmSceneryFlockUpdate)
						s_mmPipFirstShotFrame = now != 0 ? now : 1;
						s_mmPipFirstShotEye = startEye;
						s_mmPipFirstShotAim = aim;
					}
				}
				arrivalEye = s_mmPipShotEye;
				arrivalTarget = aim;
				s_mmPipLastEye = arrivalEye;
				s_mmPipLastTarget = arrivalTarget;
			}
			arriving = TRUE;
			filmed = carriers[ order[ shot ] ];
		}
	}

	// the arrival's sound (not while the game is paused: the engine holds every sound then, and none is asked for)
	if( !TheGameLogic->isGamePaused() )
	{
		if( arriving && filmed != NULL )
		{
			// her engines amidships, louder as she comes at the camera; the water at her bow, louder as it comes close
			const Coord3D *at = filmed->getPosition();
			const Real heading = filmed->getOrientation() - PI;
			const Vector3 middle( at->x, at->y, at->z );
			const Vector3 bow( at->x + MM_PIP_HALF_LENGTH * cosf( heading ), at->y + MM_PIP_HALF_LENGTH * sinf( heading ), at->z );
			const Real toMiddle = ( middle - arrivalEye ).Length();
			const Real toBow = ( bow - arrivalEye ).Length();
			mmOlympiaPipLoop( &s_mmPipEngine, 0.55f + 0.45f * mmPipClamp01( ( 560.0f - toMiddle ) / 260.0f ), now );
			mmOlympiaPipLoop( &s_mmPipBow, 0.25f + 0.75f * mmPipClamp01( ( 260.0f - toBow ) / 220.0f ), now );
			for( Int i = 0; i < litCount; ++i )
				mmOlympiaPipTakeoff( lit[ i ]->getPosition(), arrivalEye, now );
		}
		else
			mmOlympiaPipSoundStop();
		for( Int i = 0; i < burningCount; ++i )
			s_mmPipBurning[ i ] = burning[ i ];
		s_mmPipBurningCount = burningCount;
	}

	if( wreck == NULL && !arriving )
	{
		REF_PTR_RELEASE( s_mmPipTexture );
		return;
	}

	if( s_mmPipTexture == NULL )
		s_mmPipTexture = DX8Wrapper::Create_Render_Target( MM_PIP_TEXTURE_SIZE, MM_PIP_TEXTURE_SIZE );
	if( s_mmPipCamera == NULL )
		s_mmPipCamera = NEW_REF( CameraClass, () );
	if( s_mmPipTexture == NULL || s_mmPipCamera == NULL )
		return;

	Matrix3D look;
	if( wreck != NULL )
	{
		// once round her, starting from the south (where the player's camera looks from), anticlockwise
		const Coord3D *her = wreck->getPosition();
		const Real turned = (Real)( now - s_mmPipStart ) / ( MM_PIP_ORBIT_SECONDS * LOGICFRAMES_PER_SECOND );
		const Real angle = -PI * 0.5f + 2.0f * PI * turned;
		const Vector3 target( her->x, her->y, her->z + MM_PIP_AIM_HEIGHT );
		const Vector3 eye( her->x + MM_PIP_DISTANCE * cosf( angle ), her->y + MM_PIP_DISTANCE * sinf( angle ), her->z + MM_PIP_HEIGHT );
		look.Look_At( eye, target, 0.0f );
		s_mmPipEyeNow = eye;
		s_mmPipTargetNow = target;
	}
	else
	{
		look.Look_At( arrivalEye, arrivalTarget, 0.0f );		// head on, low over the water, in front of her bow
		s_mmPipEyeNow = arrivalEye;
		s_mmPipTargetNow = arrivalTarget;
	}
	s_mmPipCamera->Set_Transform( look );
	s_mmPipCamera->Set_Viewport( Vector2( 0.0f, 0.0f ), Vector2( 1.0f, 1.0f ) );
	const Real aspect = s_mmPipAspect > 0.1f ? s_mmPipAspect : 1.4f;
	s_mmPipCamera->Set_View_Plane( MM_PIP_FOV, 2.0f * atanf( tanf( MM_PIP_FOV * 0.5f ) / aspect ) );
	// out to the Arctic sky round the open sea (mm26 scenery), as far as the map's own picture needs otherwise
	const Real sceneryFar = MMScenery_FarPlane();
	s_mmPipCamera->Set_Clip_Planes( 2.0f, sceneryFar > 4000.0f ? sceneryFar : 4000.0f );
	s_mmPipCamera->Apply();

	DX8Wrapper::Set_Render_Target_With_Z( s_mmPipTexture );
	WW3D::Begin_Render( true, true, Vector3( 0.0f, 0.0f, 0.0f ), 1.0f );
	WW3D::Render( scene, s_mmPipCamera );
	WW3D::End_Render( false );
	DX8Wrapper::Set_Render_Target( (IDirect3DSurface9 *)NULL );
	s_mmPipLive = TRUE;
	s_mmOlympiaPipFilmed = TRUE;
}

//=============================================================================
Bool W3DDisplay::drawOlympiaPip( Int x, Int y, Int width, Int height )
{
	if( width > 0 && height > 0 )
		s_mmPipAspect = (Real)width / (Real)height;
	if( !s_mmPipLive || s_mmPipTexture == NULL )
		return FALSE;
	if( isRecording() ) { record( [=]() { drawOlympiaPip( x, y, width, height ); }, TRUE ); return TRUE; }
	// drawn solid: the picture's own alpha is whatever the scene left in it (DRAW_IMAGE_SOLID does the same)
	setup2D( NULL, FALSE );
	m_2DRender->Enable_Texturing( TRUE );
	m_2DRender->Enable_Additive( false );
	m_2DRender->Enable_Alpha( false );
	m_2DRender->Set_Texture( s_mmPipTexture );
	// (mm27) Kwai's film fades to black at its end: the picture drawn darker (the Olympia's always as it is)
	const unsigned long grey = (unsigned long)( mmPipClamp01( s_mmPipShade ) * 255.0f + 0.5f );
	addQuad2D( RectClass( (Real)x, (Real)y, (Real)( x + width ), (Real)( y + height ) ), RectClass( 0.0f, 0.0f, 1.0f, 1.0f ),
		0xFF000000UL | ( grey << 16 ) | ( grey << 8 ) | grey );		// (G21) cut round in its glass frame
	finish2D();
	m_2DRender->Enable_Alpha( true );
	return TRUE;
}

//=============================================================================
/** (2026-12-13 MMB) A picture of the Mirror Madness badge (MirrorMadnessBadge.cpp).  Its colours are already
	* times its own see-through-ness, so it is added on as ONE / ONE MINUS ITS ALPHA: the glow and sparks the renders
	* hold as half-see-through light land on the menu as rendered, and a picture scaled on another screen has no
	* dark fringe.  The vertex colour, opacity in all four of its channels, fades the whole of it. */
//=============================================================================
void W3DDisplay::drawMirrorMadnessBadge( TextureClass *texture, const RectClass &screen, const RectClass &uv, Real opacity )
{
	if( texture == NULL || isRecording() )
		return;
	if( opacity > 1.0f ) opacity = 1.0f;
	if( opacity <= 0.0f )
		return;
	setup2D( NULL, FALSE );
	m_2DRender->Enable_Texturing( TRUE );
	m_2DRender->Enable_Additive( false );
	m_2DRender->Enable_Alpha( true );
	m_2DRender->Get_Shader()->Set_Src_Blend_Func( ShaderClass::SRCBLEND_ONE );
	m_2DRender->Set_Texture( texture );
	const unsigned long level = (unsigned long)( opacity * 255.0f + 0.5f );
	addQuad2D( screen, uv, ( level << 24 ) | ( level << 16 ) | ( level << 8 ) | level );
	finish2D();
	m_2DRender->Enable_Alpha( true );		// back to plain see-through for the calls after
}

/// (hud3) Mirror Madness's picture in picture is filming this frame: the Talking Head window pops up for it (ControlBar.cpp)
Bool W3DDisplay_olympiaPipLive( void )
{
	return s_mmPipLive && s_mmPipTexture != NULL;
}

/** (mm26) the Olympia window's camera as it last filmed, FALSE while it films nothing: for a test run's pictures of
	* what it shows (InGameUI.cpp, a replay autotest's "27:1"), nothing else */
Bool MMOlympiaPip_Camera( Coord3D *eye, Real *heading, Real *tilt )
{
	if( !s_mmPipLive )
		return FALSE;
	const Vector3 d = s_mmPipTargetNow - s_mmPipEyeNow;
	eye->x = s_mmPipEyeNow.X;
	eye->y = s_mmPipEyeNow.Y;
	eye->z = s_mmPipEyeNow.Z;
	*heading = atan2f( d.Y, d.X );
	*tilt = atan2f( d.Z, sqrtf( d.X * d.X + d.Y * d.Y ) );
	return TRUE;
}

// W3DDisplay::drawGlass ======================================================
/** (2026-12-04) Frosted Glass: one panel through Direct3D 11's copy of what is on the screen under
	* it (W3DGlass.cpp), or the plain backing Display draws where that cannot be done.  What the batch holds
	* is drawn first, so the glass lands in the order it was asked for.  A recorded panel replayed moved
	* (replayShifted) moves by the same shift as the strings. */
//=============================================================================
void W3DDisplay::drawGlass( const GlassPanel &panel )
{
	if( isRecording() ) { record( [=]() { drawGlass( panel ); }, TRUE ); return; }

	flush2D();
	GlassPanel moved = panel;
	if( m_replayShift.x != 0 || m_replayShift.y != 0 || m_replayScale != 1.0f )
	{
		const Real k = m_replayScale;		// (G297)
		for( Int i = 0; i < moved.shapes; ++i )
		{
			moved.shape[ i ].x0 = moved.shape[ i ].x0 * k + m_replayShift.x;
			moved.shape[ i ].x1 = moved.shape[ i ].x1 * k + m_replayShift.x;
			moved.shape[ i ].y0 = moved.shape[ i ].y0 * k + m_replayShift.y;
			moved.shape[ i ].y1 = moved.shape[ i ].y1 * k + m_replayShift.y;
		}
		for( Int l = 0; l < moved.lights; ++l )
		{
			moved.light[ l ].x0 = moved.light[ l ].x0 * k + m_replayShift.x;
			moved.light[ l ].x1 = moved.light[ l ].x1 * k + m_replayShift.x;
			moved.light[ l ].y0 = moved.light[ l ].y0 * k + m_replayShift.y;
			moved.light[ l ].y1 = moved.light[ l ].y1 * k + m_replayShift.y;
		}
	}
	if( moved.shapes <= 0 )
		return;
	const IRegion2D *clip = m_isClippedEnabled ? &m_clipRegion : NULL;
	if( Render2DClass::Is_Keeping_Only() ? W3DGlass_CanDraw() : W3DGlass_Draw( moved, clip, getWidth(), getHeight() ) )		// (G435) or it is drawn with its row
	{
		if( Render2DClass::Is_Keeping() )		// (G269) its place in the row
		{
			Real draws[ 4 ], reads[ 4 ];
			const Int kind = W3DGlass_KeptKind( moved, clip, getWidth(), getHeight(), draws, reads );
			Render2DClass::Keep_Own( W3DGlass_Keep( moved, clip ), (Render2DClass::OwnKind)kind, draws, reads );
		}
		return;
	}
	Display::drawGlass( moved );

}  // end drawGlass

void W3DDisplay::drawVideoBuffer( VideoBuffer *buffer, Int startX, Int startY, Int endX, Int endY )
{
	if( isRecording() ) { record( [=]() { drawVideoBuffer( buffer, startX, startY, endX, endY ); }, TRUE ); return; }
	W3DVideoBuffer *vbuffer = (W3DVideoBuffer*) buffer;

	// (G440) A film that keeps its own shape fills the place with its middle: the EA intro and Granger's film were made
	// for 32:9 screens and used to play on those only.  What sticks out is cut off, on both sides alike.
	Real cutX = 0.0f, cutY = 0.0f;
	if( buffer->keepsShape() && endX > startX && endY > startY && buffer->width() > 0 && buffer->height() > 0 )
	{
		const Real place = (Real)( endX - startX ) / (Real)( endY - startY );
		const Real own = (Real)buffer->width() / (Real)buffer->height();
		if( own > place * 1.001f )
			cutX = 0.5f * ( 1.0f - place / own );
		else if( own < place * 0.999f )
			cutY = 0.5f * ( 1.0f - own / place );
	}
	setup2D( NULL, FALSE );
	m_2DRender->Enable_Texturing( TRUE );
	m_2DRender->Set_Texture( vbuffer->texture() );
	addQuad2D( RectClass( startX, startY, endX, endY ), vbuffer->Rect( cutX, cutY, 1.0f - cutX, 1.0f - cutY ), 0xFFFFFFFF );		// (G21) cut round in a framed screen
	finish2D();

}

// W3DDisplay::setClipRegion ============================================
/** Set the clipping region for images.
  @todo: Make this work for all primitives, not just drawImage. */
//=============================================================================
void W3DDisplay::setClipRegion( IRegion2D *region )
{
	if( isRecording() ) { const IRegion2D at = *region; record( [=]() { IRegion2D copy = at; setClipRegion( &copy ); } ); return; }
		// assign new region
		m_clipRegion = *region;
		m_isClippedEnabled = TRUE;

}  // end setClipRegion

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G21) the curved corners are the picture's own edge, with nothing black behind them.
	* A picture framed in the glass is cut to its frame's round corners here, every triangle the
	* 2D calls hand the renderer - the picture, the overlays over it, its build clock - clipped to the round box's outline
	* (a convex polygon, each corner's arc in ROUND_CLIP_ARC straight pieces) with its texture coordinates carried along, so
	* nothing square is left for the frame's corners to hide. */
//-------------------------------------------------------------------------------------------------
void W3DDisplay::setRoundClip( Int x0, Int y0, Int x1, Int y1, Real radius )
{
	if( isRecording() ) { record( [=]() { setRoundClip( x0, y0, x1, y1, radius ); } ); return; }
	if( x1 <= x0 || y1 <= y0 )
	{
		m_roundClipOn = FALSE;
		return;
	}
	const Real w = (Real)( x1 - x0 ), h = (Real)( y1 - y0 );
	Real r = radius < 0.0f ? 0.0f : radius;
	r = MIN( r, MIN( w, h ) * 0.5f );
	// the corners' middles, each with the quarter of a turn its arc takes, clockwise on the screen from the left edge
	const Real cx[ 4 ] = { x0 + r, x1 - r, x1 - r, x0 + r };
	const Real cy[ 4 ] = { y0 + r, y0 + r, y1 - r, y1 - r };
	const Real from[ 4 ] = { PI, PI * 1.5f, 0.0f, PI * 0.5f };
	Int n = 0;
	for( Int c = 0; c < 4; c++ )
		for( Int i = 0; i <= ROUND_CLIP_ARC; i++ )
		{
			const Real a = from[ c ] + ( PI * 0.5f ) * (Real)i / (Real)ROUND_CLIP_ARC;
			m_roundClip[ n++ ] = Vector2( cx[ c ] + r * (Real)cos( a ), cy[ c ] + r * (Real)sin( a ) );
		}
	m_roundClipCount = n;
	m_roundClipOn = TRUE;
	// (G255) each side as addTri2D asks of it, worked out once an outline: from where it starts, square to it and inwards
	Vector2 middle( 0.0f, 0.0f );
	for( Int i = 0; i < n; i++ )
		middle += m_roundClip[ i ];
	middle *= 1.0f / (Real)n;
	for( Int e = 0; e < n; e++ )
	{
		const Vector2 &a = m_roundClip[ e ];
		const Vector2 side = m_roundClip[ ( e + 1 ) % n ] - a;
		m_roundClipSkip[ e ] = side.Length() < 0.0001f;		// a corner of no radius: its arc is a single point
		const Real inward = ( side.X * ( middle.Y - a.Y ) - side.Y * ( middle.X - a.X ) ) >= 0.0f ? 1.0f : -1.0f;
		m_roundClipSide[ e ] = side * inward;
	}
}

void W3DDisplay::clearRoundClip( void )
{
	if( isRecording() ) { record( [=]() { clearRoundClip(); } ); return; }
	m_roundClipOn = FALSE;
}

namespace
{
	struct ClipVertex
	{
		Vector2 at;
		Vector2 uv;
	};
}

void W3DDisplay::addTri2D( const Vector2 &v0, const Vector2 &v1, const Vector2 &v2, const Vector2 &uv0, const Vector2 &uv1,
													 const Vector2 &uv2, unsigned long color )
{
	if( !m_roundClipOn || m_roundClipCount < 3 )
	{
		m_2DRender->Add_Tri( v0, v1, v2, uv0, uv1, uv2, color );
		return;
	}
	// Sutherland-Hodgman against each side of the outline, the inside being the side its middle is on
	enum { MOST = 3 + ROUND_CLIP_POINTS + 4 };
	ClipVertex bufA[ MOST ], bufB[ MOST ];
	ClipVertex *in = bufA, *out = bufB;
	Int count = 3;
	in[ 0 ].at = v0; in[ 0 ].uv = uv0;
	in[ 1 ].at = v1; in[ 1 ].uv = uv1;
	in[ 2 ].at = v2; in[ 2 ].uv = uv2;
	Real apart[ MOST ];		// how far inside the side each corner lies
	for( Int e = 0; e < m_roundClipCount && count >= 3; e++ )
	{
		if( m_roundClipSkip[ e ] )
			continue;
		const Vector2 &a = m_roundClip[ e ];
		const Vector2 &side = m_roundClipSide[ e ];
		// (G255) most sides cut nothing of a triangle: then it stays as it is, with no corner copied
		Bool cuts = FALSE;
		for( Int i = 0; i < count; i++ )
		{
			apart[ i ] = side.X * ( in[ i ].at.Y - a.Y ) - side.Y * ( in[ i ].at.X - a.X );
			if( !( apart[ i ] >= 0.0f ) )
				cuts = TRUE;
		}
		if( !cuts )
			continue;
		Int made = 0;
		for( Int i = 0; i < count && made < MOST - 1; i++ )
		{
			const Int next = ( i + 1 ) % count;
			const ClipVertex &p = in[ i ];
			const ClipVertex &q = in[ next ];
			const Real dp = apart[ i ];
			const Real dq = apart[ next ];
			if( dp >= 0.0f )
				out[ made++ ] = p;
			if( ( dp >= 0.0f ) != ( dq >= 0.0f ) && made < MOST - 1 )
			{
				const Real t = dp / ( dp - dq );
				ClipVertex cut;
				cut.at = p.at + ( q.at - p.at ) * t;
				cut.uv = p.uv + ( q.uv - p.uv ) * t;
				out[ made++ ] = cut;
			}
		}
		ClipVertex *swap = in;
		in = out;
		out = swap;
		count = made;
	}
	for( Int i = 1; i + 1 < count; i++ )
		m_2DRender->Add_Tri( in[ 0 ].at, in[ i ].at, in[ i + 1 ].at, in[ 0 ].uv, in[ i ].uv, in[ i + 1 ].uv, color );
}

void W3DDisplay::addQuad2D( const RectClass &screen, const RectClass &uv, unsigned long color )
{
	if( !m_roundClipOn )
	{
		m_2DRender->Add_Quad( screen, uv, color );
		return;
	}
	// the renderer's own two triangles of a quad, each cut
	addTri2D( Vector2( screen.Left, screen.Top ), Vector2( screen.Left, screen.Bottom ), Vector2( screen.Right, screen.Top ),
						Vector2( uv.Left, uv.Top ), Vector2( uv.Left, uv.Bottom ), Vector2( uv.Right, uv.Top ), color );
	addTri2D( Vector2( screen.Right, screen.Top ), Vector2( screen.Left, screen.Bottom ), Vector2( screen.Right, screen.Bottom ),
						Vector2( uv.Right, uv.Top ), Vector2( uv.Left, uv.Bottom ), Vector2( uv.Right, uv.Bottom ), color );
}

void W3DDisplay::addRect2D( const RectClass &screen, float borderWidth, unsigned long borderColor, unsigned long fillColor )
{
	// a filled box with no border is all the clocks ask for; anything else is drawn whole
	if( !m_roundClipOn || borderWidth != 0.0f )
	{
		m_2DRender->Add_Rect( screen, borderWidth, borderColor, fillColor );
		return;
	}
	addQuad2D( screen, RectClass( 0.0f, 0.0f, 1.0f, 1.0f ), fillColor );		// as Add_Rect fills it
}

//=============================================================================
/* we don't really need to override this call, since we will soon be called to
	update every shroud cell explicitly...
*/
void W3DDisplay::clearShroud()
{
	// nothing
}

//=============================================================================
void W3DDisplay::setBorderShroudLevel(UnsignedByte level)
{
	// LOGIC-THREAD.md M6: what a tick pushes here waits for the end of it, in order
	LOGIC_AFTER_TICK( [=]() { setBorderShroudLevel( level ); } );
	LOGIC_CENSUS( CENSUS_DISPLAY );
	if (TheTerrainRenderObject && TheTerrainRenderObject->getShroud())
	{
		TheTerrainRenderObject->getShroud()->setBorderShroudLevel((W3DShroudLevel)level);
	}
}

//=============================================================================
void W3DDisplay::setShroudLevel( Int x, Int y, CellShroudStatus setting )
{
	LOGIC_AFTER_TICK( [=]() { setShroudLevel( x, y, setting ); } );
	LOGIC_CENSUS( CENSUS_DISPLAY );
	if (TheTerrainRenderObject && TheTerrainRenderObject->getShroud())
	{
		#ifdef INTENSE_DEBUG
		TheTerrainRenderObject->getShroud()->setShroudFilter(false);
		#endif
		if( setting == CELLSHROUD_SHROUDED )
			TheTerrainRenderObject->getShroud()->setShroudLevel(x, y, (W3DShroudLevel)TheGlobalData->m_shroudAlpha );
		else if( setting == CELLSHROUD_FOGGED )
			TheTerrainRenderObject->getShroud()->setShroudLevel(x, y, (W3DShroudLevel)TheGlobalData->m_fogAlpha );///< @todo placeholder to get feedback on logic work while graphic side being decided
		else
			TheTerrainRenderObject->getShroud()->setShroudLevel(x, y, (W3DShroudLevel)TheGlobalData->m_clearAlpha );
		//Logic is saying shroud.  We can add alpha levels here in client if needed.  
		// W3DShroud is a 0-255 alpha byte.  Logic shroud is a double reference count.

		TheTerrainRenderObject->notifyShroudChanged();
	
	}
}

//=============================================================================
///Utility function to dump data into a .BMP file
static void CreateBMPFile(char *pszFile, char *image, Int width, Int height)
{
	// A 24-bit bottom-up .bmp written by hand, on every platform: the two headers are little-endian
	// fields, put a byte at a time.  Each row is padded to four bytes, as the format requires, and only
	// the image's own 3 * width * height bytes are read.  The Windows writer this replaces sized the image
	// (width + 7) / 8 * height * 24 bytes and wrote that many out of a 3 * width * height buffer: past its
	// end whenever the width is not a multiple of 8 (a 1366-wide screen), and with unpadded rows, so a
	// skewed picture, whenever it is not a multiple of 4 (port defect 18).  The image comes top row
	// first, the way the screen is read, and the file takes the bottom row first.
	FILE *fp = zh_fopen(pszFile, "wb");
	if (fp == NULL)
		return;
	const UnsignedInt rowBytes = 3 * (UnsignedInt)width;
	const UnsignedInt stride = (rowBytes + 3) & ~3u;
	const UnsignedInt imageBytes = stride * (UnsignedInt)height;
	unsigned char header[54];
	memset(header, 0, sizeof(header));
	struct Put
	{
		static void u16(unsigned char *at, UnsignedInt v) { at[0] = (unsigned char)v; at[1] = (unsigned char)(v >> 8); }
		static void u32(unsigned char *at, UnsignedInt v) { u16(at, v & 0xFFFF); u16(at + 2, v >> 16); }
	};
	Put::u16(header + 0, 0x4d42);			// "BM"
	Put::u32(header + 2, 54 + imageBytes);	// the file's size
	Put::u32(header + 10, 54);				// where the pixels start
	Put::u32(header + 14, 40);				// the info header's size
	Put::u32(header + 18, (UnsignedInt)width);
	Put::u32(header + 22, (UnsignedInt)height);
	Put::u16(header + 26, 1);				// planes
	Put::u16(header + 28, 24);				// bits per pixel
	Put::u32(header + 34, imageBytes);
	fwrite(header, 1, sizeof(header), fp);
	static const unsigned char pad[3] = { 0, 0, 0 };
	for (Int row = height - 1; row >= 0; --row) {
		fwrite(image + row * rowBytes, 1, rowBytes, fp);
		fwrite(pad, 1, stride - rowBytes, fp);
	}
	fclose(fp);
}

// The back buffer (32-bit, not multisampled) copied into *copy, a system-memory surface kept from
// call to call and made again when the size or the format changes.  The copy may still be on its
// way when this returns: locking *copy is what waits for it.  FALSE when the back buffer could not
// be read.  Taken at the end of draw(), before Present: the front-buffer path is a desktop
// capture, and a window presented through a DXGI flip swap chain is one that desktop captures do
// not see - the old code saved black.
static Bool copyBackBuffer(IDirect3DSurface9 **copy)
{
	IDirect3DDevice9 *dev = DX8Wrapper::_Get_D3D_Device();
	IDirect3DSurface9 *bb = NULL;
	if (dev == NULL || Render_Failed(dev->GetBackBuffer(PRIMARY_SWAP_CHAIN, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || bb == NULL)
		return FALSE;

	D3DSURFACE_DESC desc;
	bb->GetDesc(&desc);
	Bool copied = FALSE;
	if (desc.Format == D3DFMT_X8R8G8B8 || desc.Format == D3DFMT_A8R8G8B8)
	{
		// GetRenderTargetData refuses a multisampled source, and with -msaa or the options menu's
		// anti-aliasing set the back buffer is exactly that.  StretchRect between two render
		// targets of the same size is D3D9's resolve, so the samples are averaged down into a
		// plain target first and the readback comes off that.  Miss this and the caller falls
		// through to the front-buffer path, which photographs the desktop: whatever window happens
		// to sit over the game ends up in the screenshot, and nothing says so.
		IDirect3DSurface9 *resolved = NULL;
		IDirect3DSurface9 *source = bb;
		if (desc.MultiSampleType != D3DMULTISAMPLE_NONE
			&& Render_Succeeded(dev->CreateRenderTarget(desc.Width, desc.Height, desc.Format,
					D3DMULTISAMPLE_NONE, 0, FALSE, &resolved, NULL))
			&& Render_Succeeded(dev->StretchRect(bb, NULL, resolved, NULL, D3DTEXF_NONE)))
		{
			source = resolved;
		}

		if (Render_Succeeded(source->GetDesc(&desc)) && desc.MultiSampleType == D3DMULTISAMPLE_NONE)
		{
			if (*copy != NULL)
			{
				D3DSURFACE_DESC held;
				(*copy)->GetDesc(&held);
				if (held.Width != desc.Width || held.Height != desc.Height || held.Format != desc.Format)
				{
					(*copy)->Release();
					*copy = NULL;
				}
			}
			if (*copy == NULL && Render_Failed(dev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format,
					D3DPOOL_SYSTEMMEM, copy, NULL)))
				*copy = NULL;
			copied = *copy != NULL && Render_Succeeded(dev->GetRenderTargetData(source, *copy));
		}

		if (resolved != NULL)
			resolved->Release();
	}
	bb->Release();
	return copied;
}

// A system-memory copy of the back buffer, NULL when that is not possible.
static IDirect3DSurface9 *captureBackBuffer(void)
{
	IDirect3DSurface9 *copy = NULL;
	if (copyBackBuffer(&copy))
		return copy;
	if (copy != NULL)
		copy->Release();
	DEBUG_LOG(("takeScreenShot - the back buffer could not be read, falling back to a desktop capture\n"));
	return NULL;
}

///Save Screen Capture to a file - deferred to the end of the next rendered frame
void W3DDisplay::takeScreenShot(void)
{
	s_screenShotPending = TRUE;
}

/** The frame being drawn, as blue-green-red bytes, top row first, width * 3 bytes a row, in a buffer
	* the caller deletes.  NULL when there was no picture to read, which is what a device that has gone
	* away gives.  Runs before End_Render, while the back buffers still hold it. */
static char *captureFrameRows(Int *rowsWidth, Int *rowsHeight)
{
	// With -dx11present the picture on the screen is the Direct3D 11 one, so that is what a
	// screenshot has to be: reading the D3D9 back buffer here would photograph a frame nobody saw
	// and quietly compare the old renderer against itself.  This runs before End_Render, while the
	// D3D11 back buffer still holds the frame.
	if (Direct3D11_Present_Is_Enabled())
	{
		unsigned captureWidth = 0;
		unsigned captureHeight = 0;
		unsigned capturePitch = 0;
		unsigned char *captured =
			Direct3D11_Capture_Back_Buffer(captureWidth, captureHeight, capturePitch);
		if (captured == NULL)
			return NULL;

		char *rows = NEW char[3*captureWidth*captureHeight];
		for (unsigned row = 0; row < captureHeight; row++)
		{
			const unsigned char *in = captured + row*capturePitch;
			char *out = rows + row*captureWidth*3;
			for (unsigned column = 0; column < captureWidth; column++)
			{
				out[column*3+0] = (char)in[column*4+0];
				out[column*3+1] = (char)in[column*4+1];
				out[column*3+2] = (char)in[column*4+2];
			}
		}
		Direct3D11_Release_Capture(captured);
		*rowsWidth = (Int)captureWidth;
		*rowsHeight = (Int)captureHeight;
		return rows;
	}

	RenderRect bounds;
	IDirect3DSurface9 *fb = captureBackBuffer();
	if (fb != NULL)
	{
		D3DSURFACE_DESC desc;
		fb->GetDesc(&desc);
#if defined(_WIN32)
		SetRect(&bounds, 0, 0, desc.Width, desc.Height);
#else
		bounds.left = 0;
		bounds.top = 0;
		bounds.right = (Int)desc.Width;
		bounds.bottom = (Int)desc.Height;
#endif
	}
	else
	{
#if defined(_WIN32)
		// Lock front buffer and copy
		fb=DX8Wrapper::_Get_DX8_Front_Buffer();

		RenderPoint point;
		GetClientRect(ApplicationHWnd,&bounds);
		point.x=bounds.left; point.y=bounds.top;
		ClientToScreen(ApplicationHWnd, &point);
		bounds.left=point.x; bounds.top=point.y;
		point.x=bounds.right; point.y=bounds.bottom;
		ClientToScreen(ApplicationHWnd, &point);
		bounds.right=point.x; bounds.bottom=point.y;
#else
		// The front buffer is a desktop capture, which only Windows has; the back buffer is all there is.
		bounds.left = bounds.top = bounds.right = bounds.bottom = 0;
#endif
	}

	// The front-buffer path above turns the window's client area into desktop coordinates, and a
	// window can hang off the edge of the desktop - ask for a 1600x1200 window on a 1080-tall
	// monitor and it does. Reading that rectangle walks off the end of the front buffer and faults
	// inside the copy loop below, which is a screenshot taking the game down. Clamp to the surface.
	{
		D3DSURFACE_DESC fbDesc;
		if (fb != NULL && Render_Succeeded(fb->GetDesc(&fbDesc)))
		{
			if (bounds.left < 0) bounds.left = 0;
			if (bounds.top < 0) bounds.top = 0;
			if (bounds.right > (Int)fbDesc.Width) bounds.right = (Int)fbDesc.Width;
			if (bounds.bottom > (Int)fbDesc.Height) bounds.bottom = (Int)fbDesc.Height;
		}

		if (fb == NULL || bounds.right <= bounds.left || bounds.bottom <= bounds.top)
		{
			if (fb != NULL)
				fb->Release();
			return NULL;		// nothing to save; better than a fault
		}
	}

	D3DLOCKED_RECT lrect;

	DX8_ErrorCode(fb->LockRect(&lrect,&bounds,D3DLOCK_READONLY));

	unsigned int x,y,index,index2,width,height;

	width=bounds.right-bounds.left;
	height=bounds.bottom-bounds.top;

	char *image=NEW char[3*width*height];
	//bmp is same byte order
	for (y=0; y<height; y++)
	{
		for (x=0; x<width; x++)
		{
			// index for image
			index=3*(x+y*width);
			// index for fb
			index2=y*lrect.Pitch+4*x;

			image[index]=*((char *) lrect.pBits + index2+0);
			image[index+1]=*((char *) lrect.pBits + index2+1);
			image[index+2]=*((char *) lrect.pBits + index2+2);
		}
	}

	fb->Release();

	*rowsWidth = (Int)width;
	*rowsHeight = (Int)height;
	return image;
}

/** Write the frame being drawn to pathname.  FALSE when there was no picture to read. */
static Bool writeFrameBMP(char *pathname)
{
	Int width = 0;
	Int height = 0;
	char *image = captureFrameRows(&width, &height);
	if (image == NULL)
		return FALSE;
	CreateBMPFile(pathname, image, width, height);
	delete [] image;
	return TRUE;
}

/* (G262) Test runs only, "900008:M": a picture asked for is two, one right after the other: with the bits M of the drawing as it was
	 before (TheDrawingAsBefore), and the new way.  The first is held in memory until the second is written, so a picture's time lies
	 between them and little has moved; the file of the first follows that of the second. */
static char *s_twinRows = NULL;
static Int s_twinWidth = 0, s_twinHeight = 0;
static Int s_twinStage = 0;

static Bool takeTwinPicture(void)
{
	static UnsignedInt s_twinBits = 0, s_twinBits2 = 0;		// (G314) the second: 900018, beside a 900008 that may be 0
	static Bool s_twinBitsRead = FALSE;
	if (!s_twinBitsRead)
	{
		extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
		std::vector<UnsignedInt> bits;
		s_twinBitsRead = TRUE;
		if (getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900008, &bits ) && !bits.empty())
		{
			s_twinBits = bits.back();
			bits.clear();
			s_twinBits2 = GameLogic_autoTestCode( 900018, &bits ) && !bits.empty() ? bits.back() : 0;
		}
	}
	if ((s_twinBits | s_twinBits2) == 0)
		return FALSE;
	switch (s_twinStage)
	{
		case 0:
			TheDrawingAsBefore = (unsigned)s_twinBits;		// the next picture
			TheDrawingAsBefore2 = (unsigned)s_twinBits2;
			s_twinStage = 1;
			return TRUE;
		case 1:
			s_twinRows = captureFrameRows(&s_twinWidth, &s_twinHeight);
			TheDrawingAsBefore = TheDrawingAsBefore2 = 0;
			s_twinStage = 2;
			return TRUE;
		default:
			s_twinStage = 0;
			return FALSE;		// saveScreenShot writes this one, and the held one after it
	}
}

static void saveScreenShot(void)
{
	char leafname[256];
	char pathname[1024];

	static int frame_number = 1;

	Bool done = false;
	while (!done) {
#ifdef CAPTURE_TO_TARGA
		snprintf( leafname, ARRAY_SIZE(leafname), "%s%.3d.tga", "sshot", frame_number++);
#else
		snprintf( leafname, ARRAY_SIZE(leafname), "%s%.3d.bmp", "sshot", frame_number++);
#endif
		strlcpy(pathname, TheGlobalData->getPath_UserData().str(), ARRAY_SIZE(pathname));
		strlcat(pathname, leafname, ARRAY_SIZE(pathname));
		if (access( pathname, 0 ) == -1)
			done = true;
	}

	if (!writeFrameBMP(pathname))
		return;
	if (s_twinRows != NULL)		// (G262)
	{
		char *rows = s_twinRows;
		s_twinRows = NULL;
		snprintf( leafname, ARRAY_SIZE(leafname), "%s%.3d.bmp", "sshot", frame_number++);
		strlcpy(pathname, TheGlobalData->getPath_UserData().str(), ARRAY_SIZE(pathname));
		strlcat(pathname, leafname, ARRAY_SIZE(pathname));
		CreateBMPFile(pathname, rows, s_twinWidth, s_twinHeight);
		delete [] rows;
	}

	// 2026-12-04 (tcdiag2) the colour probe: a picture taken, so its moment can be found in the log
	{
		extern Bool GameLogic_colorProbe( void );
		extern const char *GameLogic_colorProbeWhen( void );
		if( GameLogic_colorProbe() )
			DEBUG_LOG(( "COLORDIAG %s: screenshot %s\n", GameLogic_colorProbeWhen(), leafname ));
	}

	UnicodeString ufileName;
	ufileName.translate(leafname);
	TheInGameUI->message(TheGameText->fetch("GUI:ScreenCapture"), ufileName.str());
}

//=============================================================================
// -video <from> <to> [name]: one picture per logic frame across the range, piped raw into ffmpeg for
// Videos\<name>.mp4 (numbered .bmp files under Videos\<name>\ where there is no ffmpeg).  GameEngine runs
// one logic frame a pass over the range, so a picture is a logic frame and a second of video is
// LOGICFRAMES_PER_SECOND of them.  -recordfps 60 draws each frame twice before the next one runs, and
// a second is twice as many pictures; a picture is numbered by its logic frame times the pictures a
// frame plus which of them it is.
//=============================================================================
static const char VIDEO_FRAME_PATTERN[] = "frame%06d.bmp";
static const char VIDEO_ENCODER[] = "ffmpeg.exe";

static Int videoFramesPerSecond(void)
{
	return GameEngine_videoFramesPerSecond();
}

static Bool s_videoStarted = FALSE;
static Bool s_videoFinished = FALSE;
static UnsignedInt s_videoLastPicture = 0;
static Int s_videoFramesWritten = 0;
static Int s_videoFramesMissed = 0;
static char s_videoDirectory[_MAX_PATH];
/* Every picture of the recording is copied off the GPU into a slot of the record its frame is drawn
	 into, and read back a frame later while the next frame is drawn into the other record: reading the
	 copy as soon as it is asked for waits for the GPU to finish the frame.  -directorrecord's panes past
	 the first are drawn before pane 0 on the same logic frame and have slots of their own; the record
	 keeps where the panes lay when pane 0 was drawn, which is what its picture shows. */
enum { VIDEO_RECORDS = 2 };
enum { VIDEO_PIXEL_BYTES = 4 };		// blue, green, red and a byte nothing reads
static_assert(VIDEO_RECORDS * OBSERVER_MOST_PANES <= DX11_FRAME_COPY_SLOTS,
	"every pane of both records has a Direct3D 11 slot");
struct VideoRecord
{
	Bool pending;			///< pane 0's copy is made and the frame is still to be written
	UnsignedInt picture;
	Bool paneCopied[OBSERVER_MOST_PANES];
	UnsignedInt panePicture[OBSERVER_MOST_PANES];
	Int paneCount;
	Real paneRays[OBSERVER_MOST_PANES];
	Coord2D paneOrigin;
	IRegion2D radarFrame;
	std::vector<IRegion2D> broadcast;
};
static VideoRecord s_videoRecords[VIDEO_RECORDS];
static Int s_videoDrawingRecord = 0;
static IDirect3DSurface9 *s_videoSystemCopies[VIDEO_RECORDS * OBSERVER_MOST_PANES] = { NULL };
static std::vector<UnsignedByte> s_videoJoined;
/* the panes' runs are worked out again only when the picture or where its panes lie changes, which is
	 only while they slide in or out */
struct VideoPaneShape
{
	Int width;
	Int height;
	Int count;
	Coord2D origin;
	Real rays[OBSERVER_MOST_PANES];
};
static VideoPaneShape s_videoPaneRunsShape;
static std::vector<ObserverPaneRun> s_videoPaneRuns;
static std::vector<IRegion2D> s_videoRowKept;
#if defined(_WIN32)
/* A recording writes no frames to disk: they go down a pipe into ffmpeg as they are drawn.  A whole
	 match of 1080p bitmaps needs tens of gigabytes, and -video writing a 1440p bitmap a picture to the
	 disk and reading them all back at the end cost 0.85 s a picture against a 26 ms draw.  A thread of
	 its own writes the pipe, so the draw waits on the encoder only once VIDEO_QUEUED_FRAMES pictures are
	 waiting for it.  With no ffmpeg -directorrecord records nothing and quits, and -video falls back to
	 numbered bitmaps it leaves where they are. */
static Bool s_videoPipeTried = FALSE;
static HANDLE s_videoPipe = NULL;
static HANDLE s_videoEncoder = NULL;
static Int s_videoPipeWidth = 0;
static Int s_videoPipeHeight = 0;
enum { VIDEO_QUEUED_FRAMES = 8 };
static std::vector<UnsignedByte> s_videoQueue[VIDEO_QUEUED_FRAMES];
static Int s_videoQueueHead = 0;			///< the oldest picture still to go down the pipe
static Int s_videoQueueCount = 0;
static Bool s_videoQueueClosed = FALSE;	///< the recording is over: the writer empties the queue and stops
static Bool s_videoPipeBroken = FALSE;		///< ffmpeg stopped taking pictures
static std::mutex s_videoQueueLock;
static std::condition_variable s_videoQueueChanged;
static HANDLE s_videoWriter = NULL;

// the directory with its trailing backslash taken off is the movie's own name
static void buildVideoMoviePath(char *moviePath, size_t size)
{
	strlcpy(moviePath, s_videoDirectory, size);
	moviePath[strlen(moviePath) - 1] = '\0';
	strlcat(moviePath, ".mp4", size);
}

// ffmpeg.exe beside generals.exe first, then off the PATH.  FALSE when neither has one
static Bool findVideoEncoder(char *encoderPath, DWORD size)
{
	const DWORD length = GetModuleFileNameA(NULL, encoderPath, size);
	char *slash = strrchr(encoderPath, '\\');
	if (length > 0 && length < size && slash != NULL)
	{
		slash[1] = '\0';
		strlcat(encoderPath, VIDEO_ENCODER, size);
		if (GetFileAttributesA(encoderPath) != INVALID_FILE_ATTRIBUTES)
			return TRUE;
	}
	return SearchPathA(NULL, VIDEO_ENCODER, NULL, size, encoderPath, NULL) != 0;
}
#endif

static void buildVideoFramePath(char *pathname, size_t size, Int index)
{
	char leafname[32];
	snprintf(leafname, ARRAY_SIZE(leafname), VIDEO_FRAME_PATTERN, index);
	strlcpy(pathname, s_videoDirectory, size);
	strlcat(pathname, leafname, size);
}

// frames are numbered from 0 without a gap, so the first name that is not there is the end of them
static void deleteVideoFrames(void)
{
	char pathname[_MAX_PATH];
	for (Int index = 0; ; ++index)
	{
		buildVideoFramePath(pathname, ARRAY_SIZE(pathname), index);
#if defined(_WIN32)
		if (!DeleteFileA(pathname))
			return;
#else
		if (zh_remove(pathname) != 0)
			return;
#endif
	}
}

static void writeVideoRecord(Int recordIndex);

static void releaseFrameCopies(void)
{
	Direct3D11_Release_Frame_Copies();
	for (Int slot = 0; slot < VIDEO_RECORDS * OBSERVER_MOST_PANES; ++slot)
	{
		if (s_videoSystemCopies[slot] != NULL)
			s_videoSystemCopies[slot]->Release();
		s_videoSystemCopies[slot] = NULL;
	}
}

static void finishVideo(void)
{
	if (!s_videoStarted || s_videoFinished)
	{
		// a recording that never started, or stopped for want of ffmpeg, can still hold copies
		releaseFrameCopies();
		return;
	}
	s_videoFinished = TRUE;

	// the last frame drawn is still waiting on its copy
	writeVideoRecord(1 - s_videoDrawingRecord);
	DEBUG_LOG(("VIDEO: %d frames written to %s at %d a second, %d pictures went by unrecorded\n",
		s_videoFramesWritten, s_videoDirectory, videoFramesPerSecond(), s_videoFramesMissed));
	releaseFrameCopies();
	std::vector<UnsignedByte>().swap(s_videoJoined);
	std::vector<ObserverPaneRun>().swap(s_videoPaneRuns);

#if defined(_WIN32)
	// the end of the pipe is the end of the stream: ffmpeg finishes the movie and exits
	if (s_videoEncoder != NULL)
	{
		{
			std::lock_guard<std::mutex> lock(s_videoQueueLock);
			s_videoQueueClosed = TRUE;
		}
		s_videoQueueChanged.notify_all();
		WaitForSingleObject(s_videoWriter, INFINITE);
		CloseHandle(s_videoWriter);
		s_videoWriter = NULL;
		for (Int index = 0; index < VIDEO_QUEUED_FRAMES; ++index)
			std::vector<UnsignedByte>().swap(s_videoQueue[index]);
		CloseHandle(s_videoPipe);
		s_videoPipe = NULL;
		WaitForSingleObject(s_videoEncoder, INFINITE);
		DWORD pipedExitCode = 0;
		GetExitCodeProcess(s_videoEncoder, &pipedExitCode);
		CloseHandle(s_videoEncoder);
		s_videoEncoder = NULL;
		RemoveDirectoryA(s_videoDirectory);

		char pipedMoviePath[_MAX_PATH];
		buildVideoMoviePath(pipedMoviePath, ARRAY_SIZE(pipedMoviePath));
		if (pipedExitCode != 0)
			DEBUG_LOG(("VIDEO: %s exited with %u, so %s may be short or missing\n",
				VIDEO_ENCODER, (unsigned)pipedExitCode, pipedMoviePath));
		else
			DEBUG_LOG(("VIDEO: wrote %s\n", pipedMoviePath));
		return;
	}
#endif

	if (s_videoFramesWritten == 0)
		return;

	// No ffmpeg was there to pipe into, so the frames stay, and this is how to make the movie.
	DEBUG_LOG(("VIDEO: encode with: ffmpeg -framerate %d -i \"%s%s\" -c:v libx264 -pix_fmt yuv420p out.mp4\n",
		videoFramesPerSecond(), s_videoDirectory, VIDEO_FRAME_PATTERN));
}

/** A -video range is being recorded and this logic frame is inside it. */
static Bool videoRecordingFrame(void)
{
	if (TheGlobalData->m_videoEndFrame <= 0 || s_videoFinished || TheGameLogic == NULL
			|| !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return FALSE;
	const UnsignedInt frame = TheGameLogic->getFrame();
	return frame >= (UnsignedInt)TheGlobalData->m_videoStartFrame && frame <= (UnsignedInt)TheGlobalData->m_videoEndFrame;
}

#if defined(_WIN32)
/** -video is footage for an edit, so it is encoded close to lossless: on NVIDIA's encoder where the card
	* has one, which costs the machine next to nothing, and on x264 everywhere else.  -directorrecord's
	* whole match keeps x264 at a size a match can be kept at.  The probe opens the encoder with these
	* very arguments, so a card or an ffmpeg that refuses one of them falls back here and not after the
	* first picture has gone down the pipe. */
static const char *videoCodecArguments(const char *encoderPath)
{
	static const char NVENC[] = "-c:v h264_nvenc -preset p5 -tune hq -profile:v high -rc vbr -cq 17 -b:v 0";
	static const char X264[] = "-c:v libx264 -preset fast -crf 16";
	if (TheGlobalData->m_directorRecord)
		return "-c:v libx264 -crf 18";

	char commandLine[2 * _MAX_PATH];
	snprintf(commandLine, ARRAY_SIZE(commandLine),
		"\"%s\" -hide_banner -loglevel quiet -nostdin -f lavfi -i nullsrc=s=256x256 -frames:v 1 %s "
		"-pix_fmt yuv420p -f null -", encoderPath, NVENC);
	STARTUPINFOA startup;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION process;
	if (!CreateProcessA(encoderPath, commandLine, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL,
			&startup, &process))
		return X264;
	WaitForSingleObject(process.hProcess, INFINITE);
	DWORD exitCode = 1;
	GetExitCodeProcess(process.hProcess, &exitCode);
	CloseHandle(process.hThread);
	CloseHandle(process.hProcess);
	return exitCode == 0 ? NVENC : X264;
}

/** The pipe's writer: every queued picture down to ffmpeg in turn, until the queue is closed and empty
	* or ffmpeg stops taking them. */
static DWORD WINAPI writeVideoQueue(LPVOID)
{
	std::unique_lock<std::mutex> lock(s_videoQueueLock);
	for (;;)
	{
		s_videoQueueChanged.wait(lock, [] { return s_videoQueueCount > 0 || s_videoQueueClosed; });
		if (s_videoQueueCount == 0)
			return 0;
		const std::vector<UnsignedByte> &frame = s_videoQueue[s_videoQueueHead];
		lock.unlock();
		DWORD written = 0;
		const Bool wrote = WriteFile(s_videoPipe, &frame[0], (DWORD)frame.size(), &written, NULL)
			&& written == frame.size();
		const DWORD error = GetLastError();
		lock.lock();
		if (!wrote)
		{
			DEBUG_LOG(("VIDEO: %s stopped taking frames (error %u)\n", VIDEO_ENCODER, (unsigned)error));
			s_videoPipeBroken = TRUE;
			s_videoQueueChanged.notify_all();
			return 0;
		}
		s_videoQueueHead = (s_videoQueueHead + 1) % VIDEO_QUEUED_FRAMES;
		--s_videoQueueCount;
		s_videoQueueChanged.notify_all();
	}
}

/** ffmpeg started with its stdin a pipe this end writes raw frames of this size into, and the thread
	* that writes them.  FALSE when there is no ffmpeg or it would not start. */
static Bool openVideoPipe(Int width, Int height)
{
	char encoderPath[_MAX_PATH];
	if (!findVideoEncoder(encoderPath, ARRAY_SIZE(encoderPath)))
	{
		DEBUG_LOG(("VIDEO: no %s beside the game or on the PATH\n", VIDEO_ENCODER));
		return FALSE;
	}
	const char *codec = videoCodecArguments(encoderPath);

	SECURITY_ATTRIBUTES inherited;
	memset(&inherited, 0, sizeof(inherited));
	inherited.nLength = sizeof(inherited);
	inherited.bInheritHandle = TRUE;
	HANDLE readEnd = NULL;
	HANDLE writeEnd = NULL;
	if (!CreatePipe(&readEnd, &writeEnd, &inherited, 0))
	{
		DEBUG_LOG(("VIDEO: no pipe to %s (error %u)\n", VIDEO_ENCODER, (unsigned)GetLastError()));
		return FALSE;
	}
	// ffmpeg holding the end written to as well would never see the stream end
	SetHandleInformation(writeEnd, HANDLE_FLAG_INHERIT, 0);

	char moviePath[_MAX_PATH];
	buildVideoMoviePath(moviePath, ARRAY_SIZE(moviePath));
	char commandLine[4 * _MAX_PATH];
	snprintf(commandLine, ARRAY_SIZE(commandLine),
		"\"%s\" -y -loglevel error -f rawvideo -pix_fmt bgr0 -s %dx%d -framerate %d -i - "
		"-vf pad=ceil(iw/2)*2:ceil(ih/2)*2 %s -pix_fmt yuv420p \"%s\"",
		encoderPath, width, height, videoFramesPerSecond(), codec, moviePath);

	STARTUPINFOA startup;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = readEnd;
	PROCESS_INFORMATION process;
	const BOOL started = CreateProcessA(encoderPath, commandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL,
		&startup, &process);
	CloseHandle(readEnd);
	if (!started)
	{
		CloseHandle(writeEnd);
		DEBUG_LOG(("VIDEO: %s would not start (error %u)\n",
			encoderPath, (unsigned)GetLastError()));
		return FALSE;
	}

	CloseHandle(process.hThread);
	s_videoPipe = writeEnd;
	s_videoEncoder = process.hProcess;
	s_videoPipeWidth = width;
	s_videoPipeHeight = height;
	s_videoWriter = CreateThread(NULL, 0, writeVideoQueue, NULL, 0, NULL);
	DEBUG_LOG(("VIDEO: %dx%d frames go straight into %s (%s) for %s\n", width, height, encoderPath, codec, moviePath));
	return TRUE;
}
#endif

static Int videoCopySlot(Int recordIndex, Int pane)
{
	return recordIndex * OBSERVER_MOST_PANES + pane;
}

/** Start copying the frame being drawn off the GPU into slot, without waiting for it.  FALSE when there
	* was no picture to copy, which is what a device that has gone away gives. */
static Bool queueFrameCopy(Int slot)
{
	if (Direct3D11_Present_Is_Enabled())
		return Direct3D11_Queue_Frame_Copy((unsigned)slot);
	return copyBackBuffer(&s_videoSystemCopies[slot]);
}

/** slot's copy, VIDEO_PIXEL_BYTES a pixel, top row first, until unmapFrameCopy; NULL when it cannot be read. */
static const UnsignedByte *mapFrameCopy(Int slot, Int *width, Int *height, Int *pitch)
{
	if (Direct3D11_Present_Is_Enabled())
	{
		unsigned mappedWidth = 0;
		unsigned mappedHeight = 0;
		unsigned mappedPitch = 0;
		const unsigned char *pixels = Direct3D11_Map_Frame_Copy((unsigned)slot, mappedWidth, mappedHeight, mappedPitch);
		*width = (Int)mappedWidth;
		*height = (Int)mappedHeight;
		*pitch = (Int)mappedPitch;
		return pixels;
	}
	IDirect3DSurface9 *copy = s_videoSystemCopies[slot];
	D3DLOCKED_RECT locked;
	if (copy == NULL || Render_Failed(copy->LockRect(&locked, NULL, D3DLOCK_READONLY)))
		return NULL;
	D3DSURFACE_DESC desc;
	copy->GetDesc(&desc);
	*width = (Int)desc.Width;
	*height = (Int)desc.Height;
	*pitch = (Int)locked.Pitch;
	return (const UnsignedByte *)locked.pBits;
}

static void unmapFrameCopy(Int slot)
{
	if (Direct3D11_Present_Is_Enabled())
		Direct3D11_Unmap_Frame_Copy((unsigned)slot);
	else
		s_videoSystemCopies[slot]->UnlockRect();
}

static bool keptLeftOf(const IRegion2D &first, const IRegion2D &second)
{
	return first.lo.x < second.lo.x;
}

/** The rectangles that stay pane 0's on row y, the radar's frame and the broadcast's, left to right. */
static void collectRowKept(const VideoRecord &record, Int y)
{
	s_videoRowKept.clear();
	for (size_t index = 0; index <= record.broadcast.size(); ++index)
	{
		const IRegion2D &region = index < record.broadcast.size() ? record.broadcast[index] : record.radarFrame;
		if (y >= region.lo.y && y < region.hi.y && region.lo.x < region.hi.x)
			s_videoRowKept.push_back(region);
	}
	std::sort(s_videoRowKept.begin(), s_videoRowKept.end(), keptLeftOf);
}

static void copyVideoSpan(UnsignedByte *joined, Int width, const UnsignedByte *pane, Int panePitch, Int y, Int x0, Int x1)
{
	if (x1 > x0)
		memcpy(joined + ((size_t)y * width + x0) * VIDEO_PIXEL_BYTES, pane + (size_t)y * panePitch + (size_t)x0 * VIDEO_PIXEL_BYTES,
			(size_t)(x1 - x0) * VIDEO_PIXEL_BYTES);
}

/** -directorrecord's panes joined into pane 0's picture: each pixel is taken from the pane whose wedge
	* it lies in, a row's stretch of one pane at a time.  A pane's camera already slid its picture with the
	* rays' meeting point, so the copy is pixel for pixel; moving the pixels instead read past a picture's
	* edge and smeared it.  Every pane draws the lines and the radar's frame, so a seam needs nothing of its
	* own.  Pane 0 keeps the framed radar and the broadcast's score bar and labels, which only its draw has.
	* A pane with no picture of this frame and size stays pane 0's. */
static void joinVideoPanes(const VideoRecord &record, Int recordIndex, UnsignedByte *joined, Int width, Int height)
{
	VideoPaneShape shape = {};
	shape.width = width;
	shape.height = height;
	shape.count = record.paneCount;
	shape.origin = record.paneOrigin;
	memcpy(shape.rays, record.paneRays, sizeof(Real) * record.paneCount);
	if (memcmp(&shape, &s_videoPaneRunsShape, sizeof(shape)) != 0)
	{
		s_videoPaneRunsShape = shape;
		ObserverCamera_paneRuns(width, height, shape.origin.x, shape.origin.y, shape.rays, shape.count, s_videoPaneRuns);
	}

	const UnsignedByte *panes[OBSERVER_MOST_PANES] = { NULL };
	Int panePitches[OBSERVER_MOST_PANES] = { 0 };
	for (Int pane = 1; pane < record.paneCount; ++pane)
	{
		if (!record.paneCopied[pane] || record.panePicture[pane] != record.picture)
			continue;
		Int paneWidth = 0;
		Int paneHeight = 0;
		panes[pane] = mapFrameCopy(videoCopySlot(recordIndex, pane), &paneWidth, &paneHeight, &panePitches[pane]);
		if (panes[pane] != NULL && (paneWidth != width || paneHeight != height))
		{
			unmapFrameCopy(videoCopySlot(recordIndex, pane));
			panes[pane] = NULL;
		}
	}

	Int keptRow = -1;
	for (size_t index = 0; index < s_videoPaneRuns.size(); ++index)
	{
		const ObserverPaneRun &run = s_videoPaneRuns[index];
		const UnsignedByte *pane = panes[run.pane];
		if (pane == NULL)
			continue;
		if (run.y != keptRow)
		{
			keptRow = run.y;
			collectRowKept(record, run.y);
		}
		Int start = run.x0;
		for (size_t kept = 0; kept < s_videoRowKept.size() && start < run.x1; ++kept)
		{
			const IRegion2D &region = s_videoRowKept[kept];
			if (region.hi.x <= start)
				continue;
			if (region.lo.x >= run.x1)
				break;
			copyVideoSpan(joined, width, pane, panePitches[run.pane], run.y, start, region.lo.x);
			start = region.hi.x;
		}
		copyVideoSpan(joined, width, pane, panePitches[run.pane], run.y, start, run.x1);
	}

	for (Int pane = 1; pane < record.paneCount; ++pane)
	{
		if (panes[pane] != NULL)
			unmapFrameCopy(videoCopySlot(recordIndex, pane));
	}
}

/** One picture of the recording, VIDEO_PIXEL_BYTES a pixel with no gap between rows, queued for ffmpeg's
	* pipe, or as the next numbered .bmp where there is no ffmpeg.  The picture is copied, so pixels may go
	* as soon as this returns. */
static Bool writeVideoFrame(const UnsignedByte *pixels, Int width, Int height)
{
#if defined(_WIN32)
	if (!s_videoPipeTried)
	{
		s_videoPipeTried = TRUE;
		openVideoPipe(width, height);
	}
	if (s_videoPipe != NULL)
	{
		// ffmpeg was told one size; a picture of another would shear every frame after it
		if (width != s_videoPipeWidth || height != s_videoPipeHeight)
			return FALSE;
		std::unique_lock<std::mutex> lock(s_videoQueueLock);
		s_videoQueueChanged.wait(lock, [] { return s_videoQueueCount < VIDEO_QUEUED_FRAMES || s_videoPipeBroken; });
		if (s_videoPipeBroken)
			return FALSE;
		// the writer reads only the pictures already counted, so the free one is filled without the lock
		std::vector<UnsignedByte> &frame = s_videoQueue[(s_videoQueueHead + s_videoQueueCount) % VIDEO_QUEUED_FRAMES];
		lock.unlock();
		frame.assign(pixels, pixels + (size_t)VIDEO_PIXEL_BYTES * width * height);
		lock.lock();
		++s_videoQueueCount;
		s_videoQueueChanged.notify_all();
		return TRUE;
	}
#endif
	// a whole match as bitmaps is tens of gigabytes, and one run filled a disk with 13 GB before it
	// was stopped, so without the encoder there is no recording at all
	if (TheGlobalData->m_directorRecord)
	{
		DEBUG_LOG(("VIDEO: -directorrecord records only through %s, beside the game or on the PATH; nothing recorded, quitting\n",
			VIDEO_ENCODER));
		s_videoFinished = TRUE;
#if defined(_WIN32)
		RemoveDirectoryA(s_videoDirectory);
#endif
		TheGameEngine->setQuitting(TRUE);
		return FALSE;
	}
	char pathname[_MAX_PATH];
	buildVideoFramePath(pathname, ARRAY_SIZE(pathname), s_videoFramesWritten);
	char *rows = NEW char[3 * width * height];
	for (Int pixel = 0; pixel < width * height; ++pixel)
		memcpy(rows + pixel * 3, pixels + pixel * VIDEO_PIXEL_BYTES, 3);
	CreateBMPFile(pathname, rows, width, height);
	delete [] rows;
	return TRUE;
}

/** The frame held in a record, pane 0's picture with the other panes' wedges taken into it, written out
	* once. */
static void writeVideoRecord(Int recordIndex)
{
	VideoRecord &record = s_videoRecords[recordIndex];
	if (!record.pending)
		return;
	record.pending = FALSE;

	const Int slot = videoCopySlot(recordIndex, 0);
	Int width = 0;
	Int height = 0;
	Int pitch = 0;
	const UnsignedByte *picture = mapFrameCopy(slot, &width, &height, &pitch);
	if (picture == NULL)
	{
		++s_videoFramesMissed;
		return;
	}

	const Int rowBytes = width * VIDEO_PIXEL_BYTES;
	const UnsignedByte *pixels = picture;
	if (record.paneCount >= 2 || pitch != rowBytes)
	{
		s_videoJoined.resize((size_t)rowBytes * height);
		for (Int y = 0; y < height; ++y)
			memcpy(&s_videoJoined[(size_t)y * rowBytes], picture + (size_t)y * pitch, rowBytes);
		if (record.paneCount >= 2)
			joinVideoPanes(record, recordIndex, &s_videoJoined[0], width, height);
		pixels = &s_videoJoined[0];
	}

	if (writeVideoFrame(pixels, width, height))
		++s_videoFramesWritten;
	else
		++s_videoFramesMissed;
	unmapFrameCopy(slot);
}

static void captureVideoFrame(void)
{
	if (TheGlobalData->m_videoEndFrame <= 0 || s_videoFinished || TheGameLogic == NULL
			|| !TheGameLogic->isInGame() || TheGameLogic->isInShellGame())
		return;

	const UnsignedInt frame = TheGameLogic->getFrame();
	if (frame < (UnsignedInt)TheGlobalData->m_videoStartFrame)
		return;

	if (frame > (UnsignedInt)TheGlobalData->m_videoEndFrame)
	{
		finishVideo();
		return;
	}

	// a picture is a logic frame and which of its -recordfps pictures it is
	const UnsignedInt picture = frame * GameEngine_videoPictures() + GameEngine_videoPicture();

	// -directorrecord's panes past the first: kept for pane 0's draw, the last of this picture
	if (TheObserverCamera.isDrawingSecond())
	{
		const Int pane = TheObserverCamera.getDrawingPane();
		VideoRecord &drawing = s_videoRecords[s_videoDrawingRecord];
		drawing.paneCopied[pane] = queueFrameCopy(videoCopySlot(s_videoDrawingRecord, pane));
		drawing.panePicture[pane] = picture;
		return;
	}

	if (!s_videoStarted)
	{
		s_videoStarted = TRUE;
		snprintf(s_videoDirectory, ARRAY_SIZE(s_videoDirectory), "%sVideos\\",
			TheGlobalData->getPath_UserData().str());
#if defined(_WIN32)
		CreateDirectoryA(s_videoDirectory, NULL);
#else
		zh_mkdir(s_videoDirectory);
#endif
		strlcat(s_videoDirectory, TheGlobalData->m_videoName.str(), ARRAY_SIZE(s_videoDirectory));
		strlcat(s_videoDirectory, "\\", ARRAY_SIZE(s_videoDirectory));
#if defined(_WIN32)
		CreateDirectoryA(s_videoDirectory, NULL);
#else
		zh_mkdir(s_videoDirectory);
#endif

		// a directory left over from an earlier run would hand ffmpeg its tail as well
		deleteVideoFrames();
		DEBUG_LOG(("VIDEO: recording logic frames %d to %d into %s, the first picture on frame %d\n",
			TheGlobalData->m_videoStartFrame, TheGlobalData->m_videoEndFrame, s_videoDirectory, frame));
		// the files are numbered from the first picture taken, so a late first one moves every file after it
		// that many frames early; say so in the summary rather than leave the count short and silent
		s_videoFramesMissed += picture - (UnsignedInt)TheGlobalData->m_videoStartFrame * GameEngine_videoPictures();
	}
	else if (picture <= s_videoLastPicture)
	{
		return;
	}
	else if (picture > s_videoLastPicture + 1)
	{
		s_videoFramesMissed += picture - s_videoLastPicture - 1;
	}
	s_videoLastPicture = picture;

	const Int drawingIndex = s_videoDrawingRecord;
	VideoRecord &drawing = s_videoRecords[drawingIndex];
	if (!queueFrameCopy(videoCopySlot(drawingIndex, 0)))
	{
		++s_videoFramesMissed;
		return;
	}
	drawing.pending = TRUE;
	drawing.picture = picture;
	drawing.paneCount = TheObserverCamera.getDrawnPaneCount();
	memcpy(drawing.paneRays, TheObserverCamera.getPaneRays(), sizeof(drawing.paneRays));
	drawing.paneOrigin = TheObserverCamera.getPaneOrigin();
	drawing.radarFrame = TheObserverCamera.getRadarFrame();
	drawing.broadcast = TheObserverCamera.getBroadcast();

	// the frame before this one is long drawn, so reading its copies waits on nothing
	s_videoDrawingRecord = 1 - drawingIndex;
	writeVideoRecord(s_videoDrawingRecord);
}

/** Start/Stop campturing an AVI movie*/
void W3DDisplay::toggleMovieCapture(void)
{
	WW3D::Toggle_Movie_Capture("Movie",30);
}

/** Asks the device rather than the switch: a machine that cannot make a Direct3D 11 device carries
	* on with Direct3D 9 whatever -d3d9 said, and the corner has to name what is actually drawing.
	* A 64-bit exe names its architecture beside it. */
const WideChar *W3DDisplay::getRendererName(void) const
{
#if defined(_WIN32)
#if defined(_M_ARM64)
	return Direct3D11_Is_Active() ? u"DX11 arm64" : u"DX9 arm64";
#elif defined(_WIN64)
	return Direct3D11_Is_Active() ? u"DX11 x64" : u"DX9 x64";
#else
	return Direct3D11_Is_Active() ? u"DX11" : u"DX9";
#endif
#else
	// Off Windows the picture is drawn by the SDL3 GPU device: its backend, "Metal arm64" or "Vulkan x64",
	// or "Headless" with no window (Platform/RendererName.h).
	return PosixRenderer_Name();
#endif
}


#if defined(_DEBUG) || defined(_INTERNAL)

static FILE *AssetDumpFile=NULL;

void dumpMeshAssets(MeshClass *mesh)
{
	if (mesh)
	{
		TextureClass *texture;
		//MaterialInfoClass	*material = mesh->Get_Material_Info();
		MeshModelClass *model=mesh->Get_Model();
		for (int stage=0;stage<MeshMatDescClass::MAX_TEX_STAGES;++stage)
		{
			for (int pass=0;pass<model->Get_Pass_Count();++pass) 
			{
				if (model->Has_Texture_Array(pass,stage))
				{
					for (int i=0;i<model->Get_Polygon_Count();++i)
					{
						if ((texture=model->Peek_Texture(i,pass,stage)) != NULL)
						{
							fprintf(AssetDumpFile,"\t%s\n",texture->Get_Texture_Name());
						}
					}
				}
				else
				{
					if ((texture=model->Peek_Single_Texture(pass,stage)) != NULL)
					{
						fprintf(AssetDumpFile,"\t%s\n",texture->Get_Texture_Name());
					}
				}
			}
		}
	}
}

void dumpHLODAssets(HLodClass *hlod)
{
	if (hlod)
	{
		//model composed of multiple meshes.
		for (Int i=0; i<hlod->Get_Num_Sub_Objects(); i++)
		{
			RenderObjClass *subObj=hlod->Get_Sub_Object(i);
			if (subObj->Class_ID() == RenderObjClass::CLASSID_HLOD)
				dumpHLODAssets((HLodClass *)subObj);
			else
			if (subObj->Class_ID() == RenderObjClass::CLASSID_MESH)
				dumpMeshAssets((MeshClass *)subObj);
		}
	}
}

//-------------------------------------------------------------------------------------------------
/**  dump all used models/textures to a file.*/
//-------------------------------------------------------------------------------------------------
void W3DDisplay::dumpModelAssets(const char *path)
{
	if (m_3DScene)
	{	
		AssetDumpFile=fopen(path,"w");
		if (AssetDumpFile)
		{
			fprintf(AssetDumpFile,"Models and Textures used on %s:\n\n",TheGlobalData->m_mapName.str());
			SceneIterator *sceneIter = m_3DScene->Create_Iterator();
			sceneIter->First();
			while(!sceneIter->Is_Done())
			{
				RenderObjClass * robj = sceneIter->Current_Item();
				if (robj->Class_ID() == RenderObjClass::CLASSID_HLOD)
				{	fprintf(AssetDumpFile,"%s.W3D:\n",robj->Get_Name());
					dumpHLODAssets((HLodClass *)robj);
				}
				else
				if (robj->Class_ID() == RenderObjClass::CLASSID_MESH)
				{	fprintf(AssetDumpFile,"%s.W3D:\n",robj->Get_Name());
					dumpMeshAssets((MeshClass *)robj);
				}
				sceneIter->Next();
			}
			m_3DScene->Destroy_Iterator(sceneIter);
			fclose(AssetDumpFile);
		}
	}
}
#endif	//only include above code in debug and internal
//-------------------------------------------------------------------------------------------------
/** Preload using the W3D asset manager the model referenced by the string parameter */
//-------------------------------------------------------------------------------------------------
void W3DDisplay::preloadModelAssets( AsciiString model )
{

	if( m_assetManager )
	{
		AsciiString nameWithExtension;

		nameWithExtension.format( "%s.w3d", model.str() );
		m_assetManager->Load_3D_Assets( nameWithExtension.str() );

	}  // end if

}  // end preloadModelAssets

//-------------------------------------------------------------------------------------------------
/** Preload using the W3D asset manager the texture referenced by the string parameter */
//-------------------------------------------------------------------------------------------------
void W3DDisplay::preloadTextureAssets( AsciiString texture )
{

	if( m_assetManager )
	{
		TextureClass *theTexture = m_assetManager->Get_Texture( texture.str() );
		theTexture->Release_Ref();//release reference
	}  // end if

}  // end preloadModelAssets

//-------------------------------------------------------------------------------------------------
/** The asset manager keeps the first TextureClass made under a name, and Render2D's Set_Texture
	* reuses it.  Preloaded with Get_Texture's defaults it had every mip level and went through the
	* Texture Quality reduction, so a 4096 wide bar painting was drawn at 2048 below the top setting.
	* Asked for the way Render2D asks, one level, which the loader never reduces. */
//-------------------------------------------------------------------------------------------------
void W3DDisplay::preloadImageTexture( AsciiString texture )
{
	if( m_assetManager )
	{
		TextureClass *theTexture = m_assetManager->Get_Texture( texture.str(), MIP_LEVELS_1 );
		theTexture->Release_Ref();
	}
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void W3DDisplay::doSmartAssetPurgeAndPreload(const char* usageFileName)
{
	if (!m_assetManager || !usageFileName || !*usageFileName)
		return;

	DynamicVectorClass<StringClass> names(8000);

	// use TheFileSystem here so we can bigify these files
	File* f = TheFileSystem->openFile(usageFileName, File::READ | File::TEXT);
	if (f)
	{
		for (;;)
		{
			AsciiString tmp;
			if (f->scanString(tmp) == FALSE)
				break;

			// allow for comments in the file. Note that this doesn't allow for comments
			// with spaces! doh. oh well. better than nothing.
			if (tmp.str()[0] == ';')
				continue;

			names.Add(StringClass(tmp.str()));
		}
		f->close();
	}

	// just free everything if there's no exclusion list file (send in an empty list)
	m_assetManager->Free_Assets_With_Exclusion_List(names);
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
#if defined(_DEBUG) || defined(_INTERNAL)
void W3DDisplay::dumpAssetUsage(const char* mapname)
{
	if (!m_assetManager || !mapname || !*mapname)
		return;

	DynamicVectorClass<StringClass> names(8000);
	m_assetManager->Create_Asset_List(names);

	const char* leafname = strrchr(mapname, '\\');
	if (leafname)
		++leafname;					// point to first character after the last backslash
	else
		leafname = mapname;		// point to the start of the filename

	char buf[256];
	int idx = 1;
	while (true)
	{
		sprintf(buf, "AssetUsage_%s_%04d.txt",leafname,idx);
		if (access(buf, 0) != 0)
			break;	// it exists, we're good
		++idx;
	}
	
	FILE *fp = fopen(buf, "w");
	if (fp)
	{
		for (int i=0; i<names.Count(); i++) 
		{
			const char* n = names[i];
			fprintf(fp, "%s\n", n);
		}
		fclose(fp);
	}
}
#endif

//-------------------------------------------------------------------------------------------------
static void drawFramerateBar(void)
{
	static UnsignedInt prevTime = Clock_Milliseconds();
	UnsignedInt now = Clock_Milliseconds();
	Real percTime = (1000.0f / (now - prevTime) ) / (1000.0f / TheGlobalData->m_framesPerSecondLimit);

	if (percTime > 1.0f)
		percTime = 1.0f;
	else if (percTime < 0.0f)
		percTime = 0.0f;
	Int width = REAL_TO_INT(percTime * TheDisplay->getWidth());
	UnsignedInt colorToUse = GameMakeColor( REAL_TO_UNSIGNEDBYTE((1.0f - percTime) * 255), 
																					REAL_TO_UNSIGNEDBYTE(percTime * 255), 
																					0, 
																					0x7F);

	TheDisplay->drawFillRect(1, 1, width, 15, colorToUse);
	prevTime = now;
}
