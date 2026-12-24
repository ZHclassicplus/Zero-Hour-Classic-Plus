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

// W3DParticleSys.cpp
// W3D Particle System implementation
// Author: Michael S. Booth, November 2001

#include "Common/GlobalData.h"
#include "Lib/Clock.h"
#include "GameClient/Color.h"
#include "W3DDevice/GameClient/W3DParticleSys.h"
#include "W3DDevice/GameClient/FireLights.h"
#include "W3DDevice/GameClient/W3DAssetManager.h"
#include "W3DDevice/GameClient/W3DDisplay.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DSmudge.h"
#include "W3DDevice/GameClient/W3DSnow.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "W3DDevice/GameClient/W3DDynamicLight.h"
#include "W3DDevice/GameClient/W3DWater.h"
#include "W3DDevice/GameClient/Module/W3DLaserDraw.h"
#include "WW3D2/sortingrenderer.h"			// (G412)
#include "WW3D2/camera.h"
#include "WW3D2/ww3d.h"
#include "W3DDevice/GameClient/W3DSmoothMotion.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/dx11runtime.h"
#include "Platform/SunShadow.h"
#include "Common/JobSystem.h"
#include "Common/SideJobs.h"		// (G267)
#include "Common/LogicThread.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/LifetimeUpdate.h"
#include "GameLogic/PartitionManager.h"
#include "GameClient/ObserverCamera.h"
#include <algorithm>
#include "GameClient/GameClient.h"
#include "GameClient/Drawable.h"
#include "Platform/WaterFoamParticlePolicy.h"
#include <map>
#include "Common/ThingTemplate.h"
#include "GameClient/Drawable.h"
#include "Platform/HazardCloudPolicy.h"
#include "Platform/HazardCloud.h"
#include "Platform/HazardCloudShared.h"
#include "Platform/HazardCloudSharedModel.h"
#include <cstdio>
#include <array>
#include <memory>
#include <cmath>
#include <tuple>

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

//------------------------------------------------------------------------------ Performance Timers 
//#include "Common/PerfMetrics.h"
//#include "Common/PerfTimer.h"

//-------------------------------------------------------------------------------------------------


#include "Common/QuickTrig.h"
#include "Platform/MsvcFloatCasts.h"
#include "Common/MapObject.h"
#include <unordered_map>		// (G332)

// DX11GpuParticles.cpp reads the records at these strides and writes the fade window's numbers into
// its HLSL; a change here is a change there.
static_assert( sizeof( ParticleGpuSpawn ) == 80 && sizeof( ParticleGpuSystemEntry ) == 240,
	"DX11GpuParticles.cpp's SpawnStride and EntryStride" );
static_assert( PARTICLE_CLOSED_FORM_FADE_MAX_FRAMES == ( CLASSICPLUS_LOGIC_HZ == 30 ? 8 : 16 ) && PARTICLE_CLOSED_FORM_FADE_LIFETIME_DIVISOR == 4,
	"DX11GpuParticles.cpp's closed_fade (DX11_PARTICLE_FADE_MOST, 8 in the 30-step engine)" );
static_assert( GpuParticles::SYSTEM_SLOTS <= 0x10000, "a spawn record holds its slot in 16 bits" );
static_assert( MAX_KEYFRAMES == 8, "DX11GpuParticles.cpp's SystemEntry holds eight segments of each" );

/// The ring's largest size: Evaluate dispatches a group of 64 a record, and a dispatch takes 65535.
static const UnsignedInt GPU_PARTICLE_MOST_RECORDS = 64u * 65535u;

/// The ring the detail preset or -gpuparticles asks for, held to what one dispatch can age.
static UnsignedInt gpuCapacityAsked( void )
{
	const UnsignedInt asked = (UnsignedInt)TheGlobalData->getEffectiveGpuParticleCapacity();
	return asked < GPU_PARTICLE_MOST_RECORDS ? asked : GPU_PARTICLE_MOST_RECORDS;
}

/// A system entry's m_flags as DX11GpuParticles.cpp's compute pass reads them: the system is there,
/// and its particles rest on the terrain (ParticleBounce) instead of falling through it.
static const UnsignedInt PARTICLE_GPU_ALIVE = 1;
static const UnsignedInt PARTICLE_GPU_GROUND_CLAMPED = 2;

#ifdef DEBUG_LOGGING
extern Real TheParticleFillMS;
extern UnsignedInt TheParticlesPastGroupLimit;
#endif

#if ZH_MODERN_WATER
// Modern water replaces only verified vessel-surface particles, after that hull's water draw.  The
// owner is the one the frame view took at the sync point, so the draw reads no live object.
/** (G251) What replaceLegacyVesselFoam asks of the system alone, asked once a particle update; most systems are out here. */
static Bool mayBeVesselFoam(ParticleSystem *sys, ObjectID owner)
{
    if(!sys->getTemplate() || owner==INVALID_ID) return FALSE;
    if(sys->shouldBillboard() || sys->isUsingDrawables() || sys->isUsingStreak() || sys->isUsingSmudge()
        || sys->getVolumeParticleDepth()!=0) return FALSE;
    const AsciiString &texture=sys->getParticleTypeName();
    return WaterFoamParticlePolicy::SameResource(texture.str(),"EXWave01.tga")
        || WaterFoamParticlePolicy::SameResource(texture.str(),"EXShockWav.tga");
}

static Bool replaceLegacyVesselFoam(ParticleSystem *sys, ObjectID owner)
{
    if(!sys || !TheWaterRenderObj || !sys->getTemplate() || owner==INVALID_ID) return FALSE;
    const Bool ordinaryGroundParticle=!sys->shouldBillboard() && !sys->isUsingDrawables() &&
        !sys->isUsingStreak() && !sys->isUsingSmudge() && sys->getVolumeParticleDepth()==0;
    if(!ordinaryGroundParticle) return FALSE;
    // (2026-11-25) The texture first, by reference: only the two the shipped wakes use can be one
    // (KnownSurfaceFoam), and every other system then costs no copy of its names.  Same answers.
    const AsciiString &texture=sys->getParticleTypeName();
    if(!WaterFoamParticlePolicy::SameResource(texture.str(),"EXWave01.tga")
        && !WaterFoamParticlePolicy::SameResource(texture.str(),"EXShockWav.tga")) return FALSE;
    const AsciiString name=sys->getTemplate()->getName();
    if(!WaterFoamParticlePolicy::KnownSurfaceFoam(name.str(),texture.str())) return FALSE;
    const Bool mirror=ShaderClass::Is_Backface_Culling_Inverted();
    // Keep the original admission functions for each pass. In particular, reflected
    // hulls and spray remain intact; only same-interface surface ripples are isolated.
    const Bool admitted=mirror?TheWaterRenderObj->isModernWaterMirrorForOwner(owner):TheWaterRenderObj->hasModernVesselFoam(owner);
    // Simulation, emission, aging and IDs are untouched. Missing modern admission
    // immediately restores the original particle draw.
    return mirror?
        WaterFoamParticlePolicy::ExcludeSelfReflection(name.str(),texture.str(),TRUE,TRUE,admitted):
        WaterFoamParticlePolicy::Replace(name.str(),texture.str(),TRUE,TRUE,admitted,FALSE);
}
#endif

/** The preset a particle shader type draws with, and whether it names one at all.  An invalid type
	* leaves the point group's previous shader in place on the old path, so it does not take the
	* direct one. */
static Bool particlePresetShader( ParticleSystemInfo::ParticleShaderType type, ShaderClass *shader )
{
	switch( type )
	{
		case ParticleSystemInfo::ADDITIVE:	*shader = ShaderClass::_PresetAdditiveSpriteShader;				return TRUE;
		case ParticleSystemInfo::ALPHA:			*shader = ShaderClass::_PresetAlphaSpriteShader;					return TRUE;
		case ParticleSystemInfo::ALPHA_TEST:	*shader = ShaderClass::_PresetATestSpriteShader;					return TRUE;
		case ParticleSystemInfo::MULTIPLY:	*shader = ShaderClass::_PresetMultiplicativeSpriteShader;	return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
// Fire lights the smoke around it.  Each frame the additive systems (flames, explosions, muzzle
// flashes) are reduced to one light apiece at their brightness-weighted centre, the scene's enabled
// light pulses join them, and every alpha-blended particle near one of those is lit by it.  A fire's
// light is the colour of fire, not of its particles: an additive flame's vertex colour is near white
// and the orange is in its texture, so the hue taken from the vertices made the light grey.  It is
// strongest just over the flames and falls away with height above them and sideways from them, so a
// plume is lit at its base and goes grey as it rises; it flickers with the flames because the
// flames' own particles are what measure it.  The light a particle takes is reflected by its own
// colour and, past white, keeps its hue rather than clipping, so white smoke turns orange and soot
// dark orange.  All of it is client-side colour on the CPU, so both devices draw it.  It goes in
// before the shade, being vertex colour, so a plume's own shade dims it too (the shaders have no
// channel to carry it past the shade); a thin particle takes less of it, which keeps the plume's thin
// edge, unshaded, from glowing brighter than its shaded core.
//-------------------------------------------------------------------------------------------------

static const Int	SMOKE_LIGHTS_MAX							= 32;			///< lights gathered a frame, the strongest kept
static const Int	SMOKE_LIGHTS_PER_SYSTEM				= 4;			///< lights one smoke system evaluates per particle
static const Real	FIRE_LIGHT_FULL_WEIGHT				= 120.0f;	///< sum of brightness x size at which a fire is full strength
static const Real	FIRE_LIGHT_MIN_WEIGHT					= 4.0f;		///< below this an additive system lights nothing
static const Real	FIRE_LIGHT_RADIUS							= 35.0f;	///< sideways reach of a fire's light beyond its own spread
static const Real	FIRE_LIGHT_SPREAD_SCALE				= 2.0f;		///< times the flames' RMS spread, added to the reach
static const Real	FIRE_LIGHT_MAX_RADIUS					= 140.0f;
static const Real	FIRE_LIGHT_HEIGHT							= 90.0f;	///< height over the flames at which their light is gone
static const Real	FIRE_LIGHT_BELOW_SHARE				= 0.25f;	///< share of the sideways reach the light goes below them
static const Real	FIRE_LIGHT_GAIN								= 0.7f;		///< light a full-strength fire puts on the smoke over it
static const Real	PULSE_LIGHT_GAIN							= 0.4f;		///< same for an FX light pulse, whose colour is already full
static const Real	SMOKE_LIGHT_MAX_GLOW					= 0.9f;		///< most light any particle takes, brightest channel
static const Real	SMOKE_LIGHT_SOOT_SHARE				= 0.35f;	///< share of the light even black smoke gives back
static const Real	SMOKE_LIGHT_THIN_ALPHA				= 0.25f;	///< a particle thinner than this takes its share of the light
static const Real	FIRE_LIGHT_RED = 1.0f, FIRE_LIGHT_GREEN = 0.55f, FIRE_LIGHT_BLUE = 0.24f;	///< 255,140,60


/** A light as the smoke sees it: its colour is already scaled by its strength and gain.  A fire's
	* reaches its radius sideways, its height upwards and a share of the radius downwards; a pulse's
	* (invHeight zero) is a ball.  reachSq is the ball that holds either, for picking. */
struct SmokeLight
{
	Real x, y, z;
	Real radiusSq, invRadiusSq;
	Real invHeight, invBelow;
	Real reachSq;
	Real r, g, b;
	Real strength;	///< orders the list, strongest first
};

/** Keeps the list at SMOKE_LIGHTS_MAX by dropping the weakest. */
static void addSmokeLight( SmokeLight *lights, Int &count, const SmokeLight &light )
{
	Int slot = count;
	if (count == SMOKE_LIGHTS_MAX)
	{
		slot = 0;
		for (Int i = 1; i < count; ++i)
			if (lights[ i ].strength < lights[ slot ].strength)
				slot = i;
		if (lights[ slot ].strength >= light.strength)
			return;
	}
	else
		++count;
	lights[ slot ] = light;
}

/** An additive system's light before the view box has had its say.  It depends on the particles
	* alone, and they only move when ParticleSystemManager::update runs, once a logic frame, so the
	* walk over them is kept for every pass drawn until the next one. */
struct FireLight
{
	SmokeLight	light;
	Real				reach;	///< the light's reach in any one axis, for the view box test
};

static std::vector<FireLight>	s_fireLights;					///< in system list order, as the walk found them
static Bool										s_fireLightsValid = FALSE;
static UnsignedInt						s_fireLightsFrame;			///< the particle update they were taken after
static UnsignedInt						s_fireLightsParticles;
static UnsignedInt						s_fireLightsSystems;

/** One fire's light from its particles' weighted sums: w the weight, x, y and z the weighted
	* position, sq the weighted square of it.  FALSE when it is not bright enough. */
static Bool makeFireLight( Real w, Real x, Real y, Real z, Real sq, Real fade, FireLight &fire )
{
	if (w < FIRE_LIGHT_MIN_WEIGHT)
		return FALSE;

	SmokeLight &light = fire.light;
	const Real inv = 1.0f / w;
	light.x = x * inv;
	light.y = y * inv;
	light.z = z * inv;
	const Real variance = sq * inv - (light.x * light.x + light.y * light.y + light.z * light.z);
	Real radius = FIRE_LIGHT_RADIUS + FIRE_LIGHT_SPREAD_SCALE * (variance > 0.0f ? sqrtf( variance ) : 0.0f);
	if (radius > FIRE_LIGHT_MAX_RADIUS)
		radius = FIRE_LIGHT_MAX_RADIUS;

	const Real height = FIRE_LIGHT_HEIGHT;
	const Real reach = radius > height ? radius : height;
	fire.reach = reach;

	// fire's own colour, and the strength from how much of the flames there is
	light.strength = (w < FIRE_LIGHT_FULL_WEIGHT ? w / FIRE_LIGHT_FULL_WEIGHT : 1.0f) * fade;
	const Real scale = light.strength * FIRE_LIGHT_GAIN;
	light.r = FIRE_LIGHT_RED * scale;
	light.g = FIRE_LIGHT_GREEN * scale;
	light.b = FIRE_LIGHT_BLUE * scale;
	light.radiusSq = radius * radius;
	light.invRadiusSq = 1.0f / light.radiusSq;
	light.invHeight = 1.0f / height;
	light.invBelow = 1.0f / (radius * FIRE_LIGHT_BELOW_SHARE);
	light.reachSq = reach * reach;
	return TRUE;
}

/** A system's flames as weighted sums.  An Emissive body's colour stays white while its flipbook cools
	* to soot, so its weight falls with the life left. */
static void sumFlames( ParticleSystem *sys, FireLights::Flames &flames )
{
	const Bool emissive = sys->getTemplate()->isEmissive();
	for (Particle *p = sys->getFirstParticle(); p; p = p->m_systemNext)
	{
		const RGBColor *c = p->getColor();
		Real pw = (c->red + c->green + c->blue) * (1.0f / 3.0f) * p->getSize();
		if (emissive && p->m_lifetime)
			pw *= (Real)p->getLifetimeLeft() / (Real)p->m_lifetime;
		if (pw <= 0.0f)
			continue;
		const Coord3D *pos = p->getPosition();
		flames.add( pw, pos->x, pos->y, pos->z );
	}
}

/** One additive or Emissive system as a point light, if it is bright enough: (G251) its own slot on the job pool. */
struct CpuFireLight
{
	ParticleSystem *	system;
	Real							fade;
	FireLight					light;		///< written by the job
	Bool							lit;			///< written by the job
};
static std::vector<CpuFireLight>	s_cpuFireLights;	///< kept so the walk does not allocate
static const Int CPU_FIRE_LIGHTS_PER_CLAIM = 8;

static void gatherFireLight( Int index, void *context )
{
	CpuFireLight &item = ( (CpuFireLight *)context )[ index ];
	FireLights::Flames flames;
	sumFlames( item.system, flames );
	item.lit = makeFireLight( flames.w, flames.x, flames.y, flames.z, flames.sq, item.fade, item.light );
}

// The Firelight option's lights, picked by the last doParticles for the next frame's terrain and
// models: the scene takes them first and these cost nothing but the walk over the flames in view.
static FireLights::Gather	s_firelightGroups;
static FireLights::Light	s_firelights[ FireLights::MAX_LIGHTS ];
static Int								s_firelightCount = 0;

const FireLights::Light *getFirelights( Int *count )
{
	*count = s_firelightCount;
	return s_firelights;
}

/** The flames in view, grouped, then the strongest as lights.  A FireLook template that draws by
	* adding light is a flame or a blast; its smoke, FireLook or not, blends.  A FireLook system is never
	* on the GPU path (isGpuEligible), so nothing here pays for a closed form, and the systems were filed
	* once a particle update (m_frameFires). */
static void gatherFirelights( const AABoxClass &view, UnsignedInt frame, const std::vector<ParticleSystem *> &systems, const std::vector<Real> &fades )
{
	s_firelightGroups.clear();
	for (size_t i = 0; i < systems.size(); ++i)
	{
		// the view is filed once a particle update and a system can run out of particles before the next
		Particle *first = systems[ i ]->getFirstParticle();
		if (first == NULL
				|| WWMath::Fabs( first->getPosition()->x - view.Center.X ) > view.Extent.X + FireLights::MAX_REACH
				|| WWMath::Fabs( first->getPosition()->y - view.Center.Y ) > view.Extent.Y + FireLights::MAX_REACH)
			continue;
		FireLights::Flames flames;
		sumFlames( systems[ i ], flames );
		flames.scale( fades[ i ] );
		s_firelightGroups.add( flames );
	}
	const float center[3] = { view.Center.X, view.Center.Y, view.Center.Z };
	const float extent[3] = { view.Extent.X, view.Extent.Y, view.Extent.Z };
	s_firelightCount = s_firelightGroups.pick( center, extent, frame, s_firelights );

#ifdef DEBUG_LOGGING
	static UnsignedInt s_nextLog = 0;
	if (frame >= s_nextLog && s_firelightCount > 0)
	{
		s_nextLog = frame + 10 * LOGICFRAMES_PER_SECOND;
		DEBUG_LOG(( "FIRELIGHT frame %u: %d flame systems, %d groups in view, %d lit, strongest %.2f\n",
			frame, (Int)systems.size(), s_firelightGroups.count(), s_firelightCount, s_firelights[ 0 ].strength ));
	}
#endif
}

/** -heathaze, a prototype: each flame system in view (m_frameFires, so no new INI field) as one heat
	* splat for the Direct3D 11 post pass (Direct3D11_Set_Heat_Splats has the layout).  The particles
	* are summed as the Firelight sums them (sumFlames: brightness times size), and the splat is a
	* column over their weighted centre, as wide as their spread and capped in world units, so a big
	* explosion or a plume of grown particles cannot bend half the screen.  Its shift scales with its
	* height on the screen and with how much flame the system holds.  Only ground well behind the
	* flame bends (HEAT_HAZE_CLEARANCE), so a unit standing in the fire keeps its outline.  The waves
	* themselves are in dx11post.cpp (HEAT_FREQUENCY). */
static const Real HEAT_HAZE_MIN_RADIUS = 6.0f;		///< world units: a single flame's column half width
static const Real HEAT_HAZE_MAX_RADIUS = 22.0f;		///< and the widest any system's gets
static const Real HEAT_HAZE_LIFT = 1.3f;				///< the column's centre above the flames' centre, in its half widths
static const Real HEAT_HAZE_STRETCH = 2.2f;			///< its half height over its half width
static const Real HEAT_HAZE_AMPLITUDE = 0.18f;	///< the strongest shift, a share of the splat's half height on the screen
static const Real HEAT_HAZE_MAX_SHIFT = 0.00525f;	///< and never more than this share of the frame; at normal zoom a column reaches it
static const Real HEAT_HAZE_FULL = 40.0f;				///< summed brightness times size at which a system shimmers at full strength
static const Real HEAT_HAZE_CLEARANCE = 12.0f;	///< world units behind the flames before a surface bends at all
static const Real HEAT_HAZE_SOFTNESS = 20.0f;		///< and the further distance over which it comes up to full

// A missile's exhaust (m_frameExhausts) the same way, smaller: a round splat over the trail it has
// left behind it, not lifted, since a moving flame leaves its heat where it was. A trail's centre
// starts at the launcher, so the haze comes up only as the trail grows (HEAT_EXHAUST_GROWN), and a
// surface must lie further behind it than behind a fire before it bends: a launcher seen past the
// trail kept its outline neither way alone.
static const Real HEAT_EXHAUST_MIN_RADIUS = 3.0f;
static const Real HEAT_EXHAUST_MAX_RADIUS = 7.0f;
static const Real HEAT_EXHAUST_AMPLITUDE = 0.24f;
static const Real HEAT_EXHAUST_MAX_SHIFT = 0.005f;
static const Real HEAT_EXHAUST_FULL = 6.0f;			///< an exhaust's particles are small and few
static const Real HEAT_EXHAUST_GROWN = 20.0f;		///< world units of the trail's spread at which it shimmers fully
static const Real HEAT_EXHAUST_CLEARANCE = 25.0f;

struct HeatLook
{
	Real minRadius, maxRadius, lift, stretch, amplitude, maxShift, full, grown, clearance;
};
static const HeatLook HEAT_LOOKS[ 2 ] =
{
	{ HEAT_HAZE_MIN_RADIUS, HEAT_HAZE_MAX_RADIUS, HEAT_HAZE_LIFT, HEAT_HAZE_STRETCH, HEAT_HAZE_AMPLITUDE, HEAT_HAZE_MAX_SHIFT, HEAT_HAZE_FULL, 0.0f, HEAT_HAZE_CLEARANCE },
	{ HEAT_EXHAUST_MIN_RADIUS, HEAT_EXHAUST_MAX_RADIUS, 0.0f, 1.0f, HEAT_EXHAUST_AMPLITUDE, HEAT_EXHAUST_MAX_SHIFT, HEAT_EXHAUST_FULL, HEAT_EXHAUST_GROWN, HEAT_EXHAUST_CLEARANCE }
};

// A glowing laser's air (W3DLaserDraw::gatherHeat). No depth to hide behind, so the beam is kept
// still by a band along it instead; HEAT_HAZE_CLEARANCE still keeps the unit it hits.
static const Real HEAT_BEAM_RADIUS_SCALE = 0.5f;	///< a splat's radius over the halo's whole width: 5 to 11 for EA's lasers
static const Real HEAT_BEAM_MIN_RADIUS = 5.0f;		///< world units
static const Int HEAT_BEAM_MAX_SPLATS = 96;				///< a beam longer than that many radii spaces them wider
static const Real HEAT_BEAM_AMPLITUDE = 0.25f;		///< as HEAT_HAZE_AMPLITUDE, larger because the sleeve is a third as wide
static const Real HEAT_BEAM_MAX_SHIFT = 0.003f;
static const Real HEAT_BEAM_STILL_SCALE = 1.0f;		///< the still band's half width over the body's half width
static const Real HEAT_BEAM_STILL_FADE = 0.75f;		///< and the distance beyond it over which the bending comes up

static std::vector<float> s_heatSplats;	///< kept so the gather does not allocate
static std::vector<LaserHeat> s_heatBeams;

static void gatherHeatHaze( CameraClass &camera, const std::vector<ParticleSystem *> &fires, const std::vector<Real> &fireFades,
	const std::vector<ParticleSystem *> &exhausts, const std::vector<Real> &exhaustFades )
{
	s_heatSplats.clear();
	Matrix4x4 projection;
	camera.Get_D3D_Projection_Matrix( &projection );
	Matrix3D view;
	camera.Get_View_Matrix( &view );
	float zNear, zFar;
	camera.Get_Clip_Planes( zNear, zFar );
	// the camera's viewport in the frame, as CameraClass::Apply sets the device's
	const ViewportClass &viewport = camera.Get_Viewport();
	const Real viewWidth = viewport.Max.X - viewport.Min.X;
	const Real viewHeight = viewport.Max.Y - viewport.Min.Y;
	const float seconds = (float)( WW3D::Get_Sync_Time() % 3600000u ) * 0.001f;
	Int count = 0;
	// the fires first, then the exhausts
	for (Int kind = 0; kind < 2; ++kind)
	for (size_t i = 0; i < ( kind ? exhausts : fires ).size() && count < (Int)DIRECT3D11_HEAT_SPLAT_LIMIT; ++i)
	{
		const HeatLook &look = HEAT_LOOKS[ kind ];
		FireLights::Flames flames;
		sumFlames( ( kind ? exhausts : fires )[ i ], flames );
		if (flames.w <= 0.0f)
			continue;
		Real strength = flames.w * ( kind ? exhaustFades : fireFades )[ i ] / look.full;
		if (strength > 1.0f)
			strength = 1.0f;
		const Vector3 centre( flames.x / flames.w, flames.y / flames.w, flames.z / flames.w );
		const Real spread = flames.sq / flames.w - centre.Length2();
		Real radius = spread > 0.0f ? WWMath::Sqrt( spread ) : 0.0f;
		if (look.grown > 0.0f && radius < look.grown)
			strength *= radius / look.grown;
		radius = radius < look.minRadius ? look.minRadius : radius > look.maxRadius ? look.maxRadius : radius;

		// the flames' own depth decides what stands in front; the column is drawn above them
		Vector3 eye, columnEye;
		Matrix3D::Transform_Vector( view, centre, &eye );
		Matrix3D::Transform_Vector( view, Vector3( centre.X, centre.Y, centre.Z + radius * look.lift ), &columnEye );
		if (-eye.Z <= zNear || -columnEye.Z <= zNear)
			continue;
		const Vector4 flameClip = projection * eye;
		const Vector4 clip = projection * columnEye;
		if (clip.W <= 0.0f || flameClip.W <= 0.0f)
			continue;
		const Real x = clip.X / clip.W;
		const Real y = clip.Y / clip.W;
		const Real rx = radius * projection[ 0 ][ 0 ] / clip.W;
		const Real ry = radius * look.stretch * projection[ 1 ][ 1 ] / clip.W;
		if (WWMath::Fabs( x ) - rx > 1.0f || WWMath::Fabs( y ) - ry > 1.0f)
			continue;
		Real shift = look.amplitude * ry * 0.5f * viewHeight;
		if (shift > look.maxShift)
			shift = look.maxShift;
		const float splat[ DIRECT3D11_HEAT_SPLAT_FLOATS ] = {
			// the camera's clip space into the frame's
			(viewport.Min.X + ( x * 0.5f + 0.5f ) * viewWidth) * 2.0f - 1.0f,
			1.0f - (viewport.Min.Y + ( 0.5f - y * 0.5f ) * viewHeight) * 2.0f,
			rx * viewWidth, ry * viewHeight,
			flameClip.Z / flameClip.W, shift * strength, seconds, 0.0f,
			zNear, zFar, look.clearance, HEAT_HAZE_SOFTNESS,
			0.0f, 0.0f, 0.0f, 0.0f };
		s_heatSplats.insert( s_heatSplats.end(), splat, splat + DIRECT3D11_HEAT_SPLAT_FLOATS );
		++count;
	}

	// The lasers, after the fires so a crowd of beams cannot crowd a fire out: a row of round splats
	// down each beam, a radius apart so they blur into one sleeve, each with the beam's direction on
	// the screen so the band the beam is drawn in stays still (dx11post.cpp, Across).
	s_heatBeams.clear();
	W3DLaserDraw::gatherHeat( s_heatBeams );
	for (size_t b = 0; b < s_heatBeams.size() && count < (Int)DIRECT3D11_HEAT_SPLAT_LIMIT; ++b)
	{
		const LaserHeat &beam = s_heatBeams[ b ];
		Real radius = beam.glowWidth * HEAT_BEAM_RADIUS_SCALE;
		if (radius < HEAT_BEAM_MIN_RADIUS)
			radius = HEAT_BEAM_MIN_RADIUS;
		const Vector3 run = beam.end - beam.start;
		const Real length = run.Length();
		Int steps = (Int)( length / radius ) + 1;
		if (steps > HEAT_BEAM_MAX_SPLATS)
			steps = HEAT_BEAM_MAX_SPLATS;
		const Vector3 ahead = run * ( radius / length );	// gatherHeat leaves out a beam of no length
		for (Int s = 0; s < steps && count < (Int)DIRECT3D11_HEAT_SPLAT_LIMIT; ++s)
		{
			const Vector3 at = beam.start + run * ( ( s + 0.5f ) / steps );
			Vector3 eye, aheadEye;
			Matrix3D::Transform_Vector( view, at, &eye );
			Matrix3D::Transform_Vector( view, at + ahead, &aheadEye );
			if (-eye.Z <= zNear || -aheadEye.Z <= zNear)
				continue;
			const Vector4 clip = projection * eye;
			const Vector4 aheadClip = projection * aheadEye;
			if (clip.W <= 0.0f || aheadClip.W <= 0.0f)
				continue;
			const Real x = clip.X / clip.W;
			const Real y = clip.Y / clip.W;
			const Real rx = radius * projection[ 0 ][ 0 ] / clip.W;
			const Real ry = radius * projection[ 1 ][ 1 ] / clip.W;
			if (WWMath::Fabs( x ) - rx > 1.0f || WWMath::Fabs( y ) - ry > 1.0f)
				continue;
			Real shift = HEAT_BEAM_AMPLITUDE * ry * 0.5f * viewHeight;
			if (shift > HEAT_BEAM_MAX_SHIFT)
				shift = HEAT_BEAM_MAX_SHIFT;
			const Real still = beam.coreRadius * projection[ 1 ][ 1 ] / clip.W * 0.5f * viewHeight;
			const float splat[ DIRECT3D11_HEAT_SPLAT_FLOATS ] = {
				(viewport.Min.X + ( x * 0.5f + 0.5f ) * viewWidth) * 2.0f - 1.0f,
				1.0f - (viewport.Min.Y + ( 0.5f - y * 0.5f ) * viewHeight) * 2.0f,
				rx * viewWidth, ry * viewHeight,
				clip.Z / clip.W, shift * beam.light, seconds, 0.0f,
				zNear, zFar, HEAT_HAZE_CLEARANCE, HEAT_HAZE_SOFTNESS,
				( aheadClip.X / aheadClip.W - x ) * viewWidth, ( aheadClip.Y / aheadClip.W - y ) * viewHeight,
				still * HEAT_BEAM_STILL_SCALE, still * HEAT_BEAM_STILL_FADE };
			s_heatSplats.insert( s_heatSplats.end(), splat, splat + DIRECT3D11_HEAT_SPLAT_FLOATS );
			++count;
		}
	}
	Direct3D11_Set_Heat_Splats( s_heatSplats.empty() ? NULL : &s_heatSplats[ 0 ], (unsigned)count );
}

/** The same for a GPU system, from the spawns it keeps (ParticleSystem::getGpuSample) aged in closed
	* form to the last particle update, as a CPU particle stands then.
	* ponytail: GPU_SPAWN_SAMPLES spawns stand in for the whole fire, so a big one weighs as a small
	* one would; scale by a live count per slot if fires under smoke look too dim.
	* A million particles can be thousands of such systems at sixteen closed forms each, eight
	* milliseconds on one thread, so the systems go to the job pool, one item each, and the lit ones
	* join s_fireLights afterwards in the order the walk found them. */
struct GpuFireLight
{
	ParticleSystem *								system;
	Real														fade;
	UnsignedInt											slot;
	const ParticleGpuSystemEntry *	entry;
	FireLight												light;
	Bool														lit;
};

static std::vector<GpuFireLight> s_gpuFireLights;	///< kept across updates so the gather does not allocate

static const Int GPU_FIRE_LIGHTS_PER_CLAIM = 16;

static void gatherGpuFireLight( Int index, void *context )
{
	GpuFireLight &fire = ( (GpuFireLight *)context )[ index ];
	ParticleSystem *sys = fire.system;
	const UnsignedInt slot = fire.slot;
	const ParticleGpuSystemEntry &entry = *fire.entry;
	const Bool emissive = sys->getTemplate()->isEmissive();
	const UnsignedInt now = ParticleSystemManager::getParticleFrame();
	Real w = 0.0f, x = 0.0f, y = 0.0f, z = 0.0f, sq = 0.0f;
	for (UnsignedInt i = 0; i < sys->getGpuSampleCount(); ++i)
	{
		const ParticleSystem::GpuSpawnSample &sample = sys->getGpuSample( i );
		ParticleGpuSpawn spawn;
		particleGpuSpawnPack( sample.m_info, sample.m_birthFrame, slot, 0, &spawn );
		const Real k = (Real)( now - sample.m_birthFrame + 1 );
		ParticleClosedFormState state;
		particleClosedFormEvaluate( spawn, entry, k, &state );
		if (state.m_dead)
			continue;
		Real pw = (state.m_color.red + state.m_color.green + state.m_color.blue) * (1.0f / 3.0f) * state.m_size;
		if (emissive)
			pw *= ( spawn.m_lifetime - k ) / spawn.m_lifetime;
		if (pw <= 0.0f)
			continue;
		const Coord3D &pos = state.m_pos;
		w += pw;
		x += pw * pos.x;
		y += pw * pos.y;
		z += pw * pos.z;
		sq += pw * (pos.x * pos.x + pos.y * pos.y + pos.z * pos.z);
	}
	fire.lit = makeFireLight( w, x, y, z, sq, fire.fade, fire.light );
}

/** The scene's enabled light pulses, which FX lists put on explosions. */
static void gatherPulseLights( SmokeLight *lights, Int &count, const AABoxClass &view )
{
	if (W3DDisplay::m_3DScene == NULL)
		return;

	RefRenderObjListIterator it( W3DDisplay::m_3DScene->getDynamicLights() );
	for (it.First(); !it.Is_Done(); it.Next())
	{
		W3DDynamicLight *pulse = (W3DDynamicLight *)it.Peek_Obj();
		if (!pulse->isEnabled() || pulse->Get_Type() != LightClass::POINT)
			continue;

		Real nearRange, farRange;
		pulse->Get_Far_Attenuation_Range( nearRange, farRange );
		if (farRange < 1.0f)
			continue;

		const Vector3 pos = pulse->Get_Position();
		if (WWMath::Fabs( pos.X - view.Center.X ) > view.Extent.X + farRange
				|| WWMath::Fabs( pos.Y - view.Center.Y ) > view.Extent.Y + farRange
				|| WWMath::Fabs( pos.Z - view.Center.Z ) > view.Extent.Z + farRange)
			continue;

		Vector3 diffuse;
		pulse->Get_Diffuse( &diffuse );
		SmokeLight light;
		light.x = pos.X;
		light.y = pos.Y;
		light.z = pos.Z;
		light.radiusSq = farRange * farRange;
		light.invRadiusSq = 1.0f / light.radiusSq;
		light.invHeight = 0.0f;		// a ball
		light.invBelow = 0.0f;
		light.reachSq = light.radiusSq;
		light.r = diffuse.X * PULSE_LIGHT_GAIN;
		light.g = diffuse.Y * PULSE_LIGHT_GAIN;
		light.b = diffuse.Z * PULSE_LIGHT_GAIN;
		light.strength = WWMath::Max( diffuse.X, WWMath::Max( diffuse.Y, diffuse.Z ) );
		if (light.strength > 0.0f)
			addSmokeLight( lights, count, light );
	}
}

/** Fills lights[] with this frame's lights, strongest first, and returns how many.  The fires are
	* offered in the order the systems walk found them, so the weakest-out list keeps the same ones. */
static Int gatherSmokeLights( SmokeLight *lights, const AABoxClass &view )
{
	Int count = 0;
	for (size_t i = 0; i < s_fireLights.size(); ++i)
	{
		const FireLight &fire = s_fireLights[ i ];
		const SmokeLight &light = fire.light;
		if (WWMath::Fabs( light.x - view.Center.X ) > view.Extent.X + fire.reach
				|| WWMath::Fabs( light.y - view.Center.Y ) > view.Extent.Y + fire.reach
				|| WWMath::Fabs( light.z - view.Center.Z ) > view.Extent.Z + fire.reach)
			continue;
		addSmokeLight( lights, count, light );
	}
	gatherPulseLights( lights, count, view );

	for (Int i = 1; i < count; ++i)
	{
		const SmokeLight light = lights[ i ];
		Int j = i;
		for (; j > 0 && lights[ j - 1 ].strength < light.strength; --j)
			lights[ j ] = lights[ j - 1 ];
		lights[ j ] = light;
	}
	return count;
}

/** The strongest lights that reach an alpha system's particles, at most SMOKE_LIGHTS_PER_SYSTEM.
	* Any other system gets none. */
static Int pickSmokeLights( ParticleSystem *sys, const SmokeLight *lights, Int count, SmokeLight *picked )
{
	if (count == 0 || sys->getShaderType() != ParticleSystemInfo::ALPHA || sys->getTemplate()->isEmissive())
		return 0;

	Particle *p = sys->getFirstParticle();
	if (p == NULL)
		return 0;
	Real minX = p->getPosition()->x, maxX = minX;
	Real minY = p->getPosition()->y, maxY = minY;
	Real minZ = p->getPosition()->z, maxZ = minZ;
	for (p = p->m_systemNext; p; p = p->m_systemNext)
	{
		const Coord3D *pos = p->getPosition();
		minX = WWMath::Min( minX, pos->x );	maxX = WWMath::Max( maxX, pos->x );
		minY = WWMath::Min( minY, pos->y );	maxY = WWMath::Max( maxY, pos->y );
		minZ = WWMath::Min( minZ, pos->z );	maxZ = WWMath::Max( maxZ, pos->z );
	}

	Int n = 0;
	for (Int i = 0; i < count && n < SMOKE_LIGHTS_PER_SYSTEM; ++i)
	{
		const SmokeLight &l = lights[ i ];
		const Real dx = l.x < minX ? minX - l.x : (l.x > maxX ? l.x - maxX : 0.0f);
		const Real dy = l.y < minY ? minY - l.y : (l.y > maxY ? l.y - maxY : 0.0f);
		const Real dz = l.z < minZ ? minZ - l.z : (l.z > maxZ ? l.z - maxZ : 0.0f);
		if (dx * dx + dy * dy + dz * dz < l.reachSq)
			picked[ n++ ] = l;
	}
	return n;
}

/** A smoke particle's colour lit by the picked lights.  A fire's light falls as (1 - h^2/R^2)^2
	* sideways and (1 - dz/H)^2 above the flames, much faster below them; a pulse's as (1 - d^2/R^2)^2
	* all round.  The sum is held to SMOKE_LIGHT_MAX_GLOW in its brightest channel, scaled down by how
	* thin the particle is, and reflected by the particle's own colour (lifted by the soot share, so
	* black smoke still shows the fire); a result past white is scaled back whole, which keeps its
	* hue. */
static inline void lightSmoke( const Coord3D *pos, Real alpha, const SmokeLight *lights, Int count,
	Real &red, Real &green, Real &blue )
{
	Real r = 0.0f, g = 0.0f, b = 0.0f;
	for (Int i = 0; i < count; ++i)
	{
		const SmokeLight &l = lights[ i ];
		const Real dx = pos->x - l.x, dy = pos->y - l.y, dz = pos->z - l.z;
		Real f;
		if (l.invHeight > 0.0f)
		{
			const Real side = 1.0f - (dx * dx + dy * dy) * l.invRadiusSq;
			const Real up = (dz >= 0.0f) ? 1.0f - dz * l.invHeight : 1.0f + dz * l.invBelow;
			if (side <= 0.0f || up <= 0.0f)
				continue;
			f = side * side * up * up;
		}
		else
		{
			const Real t = 1.0f - (dx * dx + dy * dy + dz * dz) * l.invRadiusSq;
			if (t <= 0.0f)
				continue;
			f = t * t;
		}
		r += f * l.r;
		g += f * l.g;
		b += f * l.b;
	}

	Real peak = WWMath::Max( r, WWMath::Max( g, b ) );
	if (peak <= 0.0f)
		return;
	Real scale = (peak > SMOKE_LIGHT_MAX_GLOW) ? SMOKE_LIGHT_MAX_GLOW / peak : 1.0f;
	if (alpha < SMOKE_LIGHT_THIN_ALPHA)
		scale *= alpha / SMOKE_LIGHT_THIN_ALPHA;

	const Real soot = SMOKE_LIGHT_SOOT_SHARE;
	red += r * scale * (soot + (1.0f - soot) * red);
	green += g * scale * (soot + (1.0f - soot) * green);
	blue += b * scale * (soot + (1.0f - soot) * blue);
	peak = WWMath::Max( red, WWMath::Max( green, blue ) );
	if (peak > 1.0f)
	{
		red /= peak;
		green /= peak;
		blue /= peak;
	}
}

/** A particle of a stealthed thing's system, faded by ParticleSystem::getStealthFade, which only
	* hands a partial fade to additive and alpha blended systems: an additive particle adds less
	* light, an alpha blended one takes less alpha. */
static inline void stealthFadeParticle( ParticleSystemInfo::ParticleShaderType type, Real fade,
	Real &red, Real &green, Real &blue, Real &alpha )
{
	if (type == ParticleSystemInfo::ADDITIVE)
	{
		red *= fade;
		green *= fade;
		blue *= fade;
	}
	else
		alpha *= fade;
}

/* (G332) Round their edges the particles' pictures are empty: of the square of EA's explosion near half holds nothing, of its cloud a quarter,
	 and all of it was filled, at twice the screen's size a fifth of all the card did.  A quad is drawn over what its picture holds alone;
	 the rest of it changed no pixel.  Looked for once a picture, in each of its levels, since a texel of a smaller one spreads further. */
enum PictureContent { CONTENT_ALPHA = 0, CONTENT_COLOUR = 1, CONTENT_EITHER = 2 };

/** What of a texel must be nought for it to change nothing, drawn this way; -1 where nothing of the kind is so. */
static Int contentOf( const ShaderClass &shader )
{
	const ShaderClass::SrcBlendFuncType source = shader.Get_Src_Blend_Func();
	const ShaderClass::DstBlendFuncType under = shader.Get_Dst_Blend_Func();
	if (source == ShaderClass::SRCBLEND_SRC_ALPHA && (under == ShaderClass::DSTBLEND_ONE_MINUS_SRC_ALPHA || under == ShaderClass::DSTBLEND_ONE))
		return CONTENT_ALPHA;
	if (source == ShaderClass::SRCBLEND_ONE && (under == ShaderClass::DSTBLEND_ONE || under == ShaderClass::DSTBLEND_ONE_MINUS_SRC_COLOR))
		return CONTENT_COLOUR;
	if (source == ShaderClass::SRCBLEND_ONE && under == ShaderClass::DSTBLEND_ONE_MINUS_SRC_ALPHA)
		return CONTENT_EITHER;
	return -1;
}

/** Whether texel `at` of a compressed block of sixteen holds anything. */
static Bool blockTexelShows( const UnsignedByte *block, D3DFORMAT format, Int content, Int at )
{
	Bool alpha = TRUE;
	const UnsignedByte *colours = block;
	if (format == D3DFMT_DXT2 || format == D3DFMT_DXT3)
	{
		alpha = ((block[ at / 2 ] >> ((at & 1) * 4)) & 15) != 0;
		colours = block + 8;
	}
	else if (format == D3DFMT_DXT4 || format == D3DFMT_DXT5)
	{
		UnsignedInt64 bits = 0;
		for (Int i = 0; i < 6; ++i)
			bits |= (UnsignedInt64)block[ 2 + i ] << (8 * i);
		const Int index = (Int)((bits >> (at * 3)) & 7), first = block[ 0 ], second = block[ 1 ];
		if (index < 2)
			alpha = block[ index ] != 0;
		else if (first > second)
			alpha = (8 - index) * first + (index - 1) * second != 0;
		else
			alpha = index < 6 ? (6 - index) * first + (index - 1) * second != 0 : index == 7;
		colours = block + 8;
	}
	const UnsignedInt first = colours[ 0 ] | (colours[ 1 ] << 8), second = colours[ 2 ] | (colours[ 3 ] << 8);
	const UnsignedInt which = (colours[ 4 + at / 4 ] >> ((at & 3) * 2)) & 3;
	Bool colour = which == 0 ? first != 0 : which == 1 ? second != 0 : (first | second) != 0;
	if (format == D3DFMT_DXT1 && first <= second && which == 3)
		alpha = colour = FALSE;
	return content == CONTENT_ALPHA ? alpha : content == CONTENT_COLOUR ? colour : alpha || colour;
}

/** The texels of a level that hold anything, from the first row and column to beyond the last.  FALSE: not to be read. */
static Bool findContent( IDirect3DTexture9 *texture, UnsignedInt level, Int content, Int &width, Int &height, IRegion2D &box )
{
	D3DSURFACE_DESC description;
	D3DLOCKED_RECT locked;
	if (texture->GetLevelDesc( level, &description ) != D3D_OK)
		return FALSE;
	const D3DFORMAT format = description.Format;
	const Bool blocks = format == D3DFMT_DXT1 || format == D3DFMT_DXT2 || format == D3DFMT_DXT3 || format == D3DFMT_DXT4 || format == D3DFMT_DXT5;
	const Bool wide = format == D3DFMT_A8R8G8B8 || format == D3DFMT_X8R8G8B8;
	if (!blocks && !wide && format != D3DFMT_A4R4G4B4 && format != D3DFMT_A1R5G5B5 && format != D3DFMT_X1R5G5B5 && format != D3DFMT_R5G6B5)
		return FALSE;
	if (texture->LockRect( level, &locked, NULL, D3DLOCK_READONLY ) != D3D_OK)
		return FALSE;
	width = (Int)description.Width;
	height = (Int)description.Height;
	box.lo.x = width;
	box.lo.y = height;
	box.hi.x = box.hi.y = 0;
	const Int blockBytes = format == D3DFMT_DXT1 ? 8 : 16;
	for (Int y = 0; y < height; ++y)
	{
		const UnsignedByte *row = (const UnsignedByte *)locked.pBits + (blocks ? y / 4 : y) * locked.Pitch;
		for (Int x = 0; x < width; ++x)
		{
			Bool shows;
			if (blocks)
				shows = blockTexelShows( row + (x / 4) * blockBytes, format, content, (y & 3) * 4 + (x & 3) );
			else
			{
				const UnsignedInt texel = wide ? ((const UnsignedInt *)row)[ x ] : ((const UnsignedShort *)row)[ x ];
				const UnsignedInt alphaBits = format == D3DFMT_A8R8G8B8 ? 0xff000000 : format == D3DFMT_A4R4G4B4 ? 0xf000 : format == D3DFMT_A1R5G5B5 ? 0x8000 : 0;
				const UnsignedInt colourBits = wide ? 0xffffff : format == D3DFMT_A4R4G4B4 ? 0x0fff : format == D3DFMT_R5G6B5 ? 0xffff : 0x7fff;
				const Bool alpha = alphaBits == 0 || (texel & alphaBits) != 0, colour = (texel & colourBits) != 0;
				shows = content == CONTENT_ALPHA ? alpha : content == CONTENT_COLOUR ? colour : alpha || colour;
			}
			if (shows)
			{
				box.lo.x = min( box.lo.x, x );
				box.lo.y = min( box.lo.y, y );
				box.hi.x = max( box.hi.x, x + 1 );
				box.hi.y = max( box.hi.y, y + 1 );
			}
		}
	}
	texture->UnlockRect( level );
	return TRUE;
}

/** What of a picture there is to see, drawn this way; NULL: all of it, or it is not known yet.  Main thread. */
static const PointGroupClass::PictureTrims *trimsOf( TextureClass *texture, const ShaderClass &shader )
{
	static std::unordered_map<UnsignedInt, PointGroupClass::PictureTrims> s_known;		// by the texture's own number, which no other gets again
	const Int content = contentOf( shader );
	if (texture == NULL || content < 0 || !texture->Is_Initialized() || texture->Get_Asset_Type() != TextureBaseClass::TEX_REGULAR)
		return NULL;
	const UnsignedInt key = texture->Get_ID() * 4 + (UnsignedInt)content;
	const std::unordered_map<UnsignedInt, PointGroupClass::PictureTrims>::const_iterator known = s_known.find( key );
	if (known != s_known.end())
		return known->second.Any ? &known->second : NULL;
	PointGroupClass::PictureTrims &trims = s_known[ key ];
	memset( &trims, 0, sizeof( trims ) );
	IDirect3DTexture9 *held = texture->Peek_D3D_Texture();
	if (held == NULL)
		return NULL;
	const Bool goesRound = texture->Get_Filter().Get_U_Addr_Mode() != TextureFilterClass::TEXTURE_ADDRESS_CLAMP
		|| texture->Get_Filter().Get_V_Addr_Mode() != TextureFilterClass::TEXTURE_ADDRESS_CLAMP;
	const UnsignedInt levels = held->GetLevelCount();
	Real left = 1.0f, top = 1.0f, right = 0.0f, bottom = 0.0f;
	Int step = PointGroupClass::TRIM_STEPS - 1;
	for (UnsignedInt level = 0; level < levels && step >= 0; ++level)
	{
		Int width = 0, height = 0;
		IRegion2D box;
		if (!findContent( held, level, content, width, height, box ))
			break;
		// a quad of so many pixels takes no level of less than half as many texels: the steps this one is too small for are told
		while (level > 0 && step >= 0 && max( width, height ) < ((PointGroupClass::TRIM_LEAST_PIXELS / 2) << step))
		{
			if (right > left && bottom > top && (right - left) * (bottom - top) < 0.94f)
			{
				trims.Any = true;
				trims.Left[ step ] = left;
				trims.Top[ step ] = top;
				trims.Right[ step ] = right;
				trims.Bottom[ step ] = bottom;
			}
			--step;
		}
		if (box.hi.x <= box.lo.x)
			continue;			// nothing in it
		// a texel is seen half of another further, and where the picture goes round, over there on its other side
		const Real edge = 0.55f;
		if (goesRound && (box.lo.x == 0 || box.hi.x == width))
		{
			left = 0.0f;
			right = 1.0f;
		}
		if (goesRound && (box.lo.y == 0 || box.hi.y == height))
		{
			top = 0.0f;
			bottom = 1.0f;
		}
		left = min( left, max( 0.0f, (box.lo.x - edge) / width ) );
		right = max( right, min( 1.0f, (box.hi.x + edge) / width ) );
		top = min( top, max( 0.0f, (box.lo.y - edge) / height ) );
		bottom = max( bottom, min( 1.0f, (box.hi.y + edge) / height ) );
		if (level + 1 == levels)
			for (; step >= 0 && level == 0; --step)
				if (right > left && bottom > top && (right - left) * (bottom - top) < 0.94f)
				{	// a picture of one level: every quad takes that one
					trims.Any = true;
					trims.Left[ step ] = left;
					trims.Top[ step ] = top;
					trims.Right[ step ] = right;
					trims.Bottom[ step ] = bottom;
				}
	}
	return trims.Any ? &trims : NULL;
}

/** What every job of one frame's billboard fill reads. */
struct BillboardFillJob
{
	Real																			pixelsAtOne;		///< (G332) how many pixels a unit is wide, a unit before the camera; nought: no quad is trimmed
	W3DParticleSystemManager::BillboardFill *	fills;
	Matrix4x4																	view;
	Real																			centerX, centerY, centerZ;
	Real																			extentX, extentY, extentZ;
	SmokeLight																lights[ SMOKE_LIGHTS_MAX ];	///< this frame's, strongest first
	Int																				lightCount;
	/// Direct3D 11 is drawing the picture: the glow goes into the normals, and its pixel program adds
	/// it after the sun's shadow and the smoke's own shade, which dimmed a fire seen through the far
	/// side of a plume when it was in the colour.  Direct3D 9 shades nothing and keeps it baked.
	Bool																			glowAfterShade;
	W3DParticleSystemManager::PointFill *			pointFills;		///< (G294) taken after the billboards, by the same fork
	W3DParticleSystemManager::PointArrays *		points;
	Int																				billboards;
	Real																			back;						///< (G300) how much of its last step each particle is short of
};

/// systems a pool thread claims at once; a system is a few hundred particles, so one claim a system
/// would spend more on the interlocked claim than the work is worth
static const Int BILLBOARD_FILLS_PER_CLAIM = 4;

/** One sorted billboard system's quads, written into the range reserved for it.  Reads the system's
	* particles and writes only that range and that fill's counts: no allocation, no device calls,
	* nothing another job touches.  The cull and the 512-a-system cut are the ones the serial loop
	* below applies to every other system. */
static void fillBillboards( Int index, void *context )
{
	BillboardFillJob *job = (BillboardFillJob *)context;
	W3DParticleSystemManager::BillboardFill &fill = job->fills[ index ];
	VertexFormatXYZNDUV2 *quad = fill.range.Vertices;
	Int drawn = 0;
	SmokeLight lights[ SMOKE_LIGHTS_PER_SYSTEM ];
	const Int lightCount = pickSmokeLights( fill.system, job->lights, job->lightCount, lights );
	const ParticleSystemInfo::ParticleShaderType shaderType = fill.system->getShaderType();
	const UnsignedInt flipbookLog2 = fill.system->getTemplate()->getFlipbookGridLog2();

	for (Particle *p = fill.system->getFirstParticle(); p; p = p->m_systemNext)
	{
		Coord3D shown;		// (G300)
		Real psize;
		p->getShownPlace( job->back, shown, psize );
		const Coord3D *const pos = &shown;

		//Cull particle to edges of screen and terrain.
		if (WWMath::Fabs(pos->x - job->centerX) > (job->extentX + psize))
			continue;

		if (WWMath::Fabs(pos->y - job->centerY) > (job->extentY + psize))
			continue;

		if (WWMath::Fabs(pos->z - job->centerZ) > (job->extentZ + psize))
			continue;

		const RGBColor *color = p->getColor();
		Real red = color->red, green = color->green, blue = color->blue;
		Vector3 glow( 0.0f, 0.0f, 0.0f );
		if (lightCount > 0)
		{
			lightSmoke( pos, p->getAlpha(), lights, lightCount, red, green, blue );
			if (job->glowAfterShade)
			{
				glow.Set( red - color->red, green - color->green, blue - color->blue );
				red = color->red;
				green = color->green;
				blue = color->blue;
			}
		}
		Real alpha = p->getAlpha();
		if (fill.fade < 1.0f)
			stealthFadeParticle( shaderType, fill.fade, red, green, blue, alpha );
		const unsigned packed = DX8Wrapper::Convert_Color_Clamp( Vector4( red, green, blue, alpha ) );
		// The orientation table's index wraps, as it did on Windows (Platform/MsvcFloatCasts.h).
		const uint8 orientation = floatToByteAsMsvc( p->getAngle() * 255.0f / (2.0f * PI) );
		const Real share = PointGroupClass::Write_Billboard( quad, job->view, Vector3( pos->x, pos->y, pos->z ), psize,
			orientation, packed, glow, flipbookLog2, flipbookLog2 ? p->getFlipbookFrame() : 0, fill.trims, job->pixelsAtOne );
#ifdef DEBUG_LOGGING
		const Real pixels = quad->z < -1.0f ? psize * psize / (quad->z * quad->z) : 0.0f;
		fill.wide += pixels;
		fill.seen += pixels * share;
#endif
		if (fill.fire)
		{
			// FIRE_LOOK_SAMPLING's packing: a whole number below 256, the seed times eight plus the
			// flipbook's log2 frames a side, so the noise bends a flipbook frame inside its own cell;
			// then the age held off the whole numbers on both sides, so the interpolated value never
			// floors to the next one.  Lifetime 0 is a particle that never dies (four retail
			// systems), which stays young.
			const Real age = p->m_lifetime ? 1.0f - (Real)p->getLifetimeLeft() / (Real)p->m_lifetime : 0.0f;
			const Real fireAgeSeed = (Real)( ( ( ( p->getPersonality() * 97u ) & 31u ) << 3 ) | flipbookLog2 ) + 0.01f + 0.98f * age;
			for (Int k = 0; k < 4; ++k)
				quad[ k ].v2 = fireAgeSeed;
		}
		quad += 4;

		if (++drawn == fill.capacity)
		{
			fill.pastLimit = fill.system->getParticleCount() - drawn;
			break;
		}
	}

	fill.drawn = drawn;
	fill.glow = job->glowAfterShade && lightCount > 0;
}

/** (G294) One system's points, what doParticles did for every such system on the main thread: thousands of particles of the missiles'
	* trails in a big battle, each a wait on memory. */
static void fillPoints( Int index, BillboardFillJob *job )
{
	W3DParticleSystemManager::PointFill &fill = job->pointFills[ index ];
	W3DParticleSystemManager::PointArrays &to = *job->points;
	ParticleSystem *const sys = fill.system;
	const UnsignedInt flipbookLog2 = sys->getTemplate()->getFlipbookGridLog2();
	const ParticleSystemInfo::ParticleShaderType shaderType = sys->getShaderType();
	SmokeLight lights[ SMOKE_LIGHTS_PER_SYSTEM ];
	const Int lightCount = pickSmokeLights( sys, job->lights, job->lightCount, lights );
	Int drawn = 0;
	for (Particle *p = sys->getFirstParticle(); p; p = p->m_systemNext)
	{
		Coord3D shown;		// (G300)
		Real psize;
		p->getShownPlace( job->back, shown, psize );
		const Coord3D *const pos = &shown;

		//Cull particle to edges of screen and terrain.
		if (WWMath::Fabs(pos->x - job->centerX) > (job->extentX + psize)
				|| WWMath::Fabs(pos->y - job->centerY) > (job->extentY + psize)
				|| WWMath::Fabs(pos->z - job->centerZ) > (job->extentZ + psize))
			continue;

		const Int at = fill.first + drawn;
		to.personalities[ at ] = p->getPersonality();
		to.places[ at ].Set( pos->x, pos->y, pos->z );
		to.sizes[ at ] = psize;
		if (flipbookLog2)
			to.frames[ at ] = (uint8)p->getFlipbookFrame();
		const RGBColor *color = p->getColor();
		Vector4 &rgba = to.colors[ at ];
		rgba.X = color->red;
		rgba.Y = color->green;
		rgba.Z = color->blue;
		rgba.W = p->getAlpha();
		if (lightCount > 0)
			lightSmoke( pos, rgba.W, lights, lightCount, rgba.X, rgba.Y, rgba.Z );
		if (fill.fade < 1.0f)
			stealthFadeParticle( shaderType, fill.fade, rgba.X, rgba.Y, rgba.Z, rgba.W );
		to.angles[ at ] = floatToByteAsMsvc( p->getAngle() * 255.0f / (2.0f * PI) );

		if (++drawn == fill.capacity)
		{
			fill.pastLimit = sys->getParticleCount() - drawn;
			break;
		}
	}
	fill.drawn = drawn;
}

static void fillBillboardsAndPoints( Int index, void *context )
{
	BillboardFillJob *job = (BillboardFillJob *)context;
	if (index < job->billboards)
		fillBillboards( index, context );
	else
		fillPoints( index - job->billboards, job );
}

//-------------------------------------------------------------------------------------------------
// A contamination field - toxin, anthrax, radiation - is ground-aligned AREA_EFFECT particles:
// squares up to 170 units across, every one at the emitter's height, which UseCallersRadius spreads
// over the weapon's damage radius (140 for a large toxin field).  Drawn flat, on anything but level
// ground the uphill side of a square sank into the terrain and the downhill side hung in the air.
// Each puddle square is a grid here instead, every vertex set on the terrain under it, so the field
// lies on the hill.  A field whose emitter stands clear of the terrain, on a bridge deck, keeps its
// height.  Which squares a field draws is collectGroundFields' business, below.
//
// Before the glow, the same grid takes light off the ground under the bright part of the texture,
// mostly from the channels the field's hue lacks, so the ground under the field turns the field's
// colour and the pool reads as liquid and not as light laid on the ground.  The hue is the
// template's own, so anthrax keeps its colour.  Every field's stain goes down before any field's
// glow: drawn system by system, a later system's stain darkened the glow already laid by the ones
// before it, and the overlaps came out as black-green blotches through the pool.  Both passes are
// plain DX8Wrapper draws in world space and both devices draw them.
//-------------------------------------------------------------------------------------------------

static const Real	FIELD_GRID_SPACING		= 5.0f;		///< world units between grid vertices; a terrain cell is ten
static const Int	FIELD_GRID_MAX_STEPS	= 16;			///< per side; the largest squares get a coarser grid
static const Real	FIELD_LIFT						= 1.0f;		///< over the terrain, for the chords between vertices
static const Real	FIELD_ON_GROUND				= 10.0f;	///< an emitter higher than this over the terrain is on a deck
static const Real	FIELD_STAIN_DARKEN		= 0.05f;	///< share of the ground's light the stain takes in every channel
static const Real	FIELD_STAIN_TINT			= 0.25f;	///< further share taken from the channels the hue lacks
static const Int	FIELD_CHUNK_VERTICES	= 8192;		///< one draw's worth; a 16 step square is 289

/** Is this system a field to be laid on the terrain?  The same pair the field particle count uses.
	* A system attached to a drawable or an object is not: its position is an offset in that model's
	* space (the damaged oil tank's ToxinTankPuddle hangs off a bone), and it moves with it, so it keeps
	* the ordinary particle path. */
static Bool isGroundField( ParticleSystem *sys )
{
	return sys->getPriority() == AREA_EFFECT && sys->m_isGroundAligned
		&& !sys->isUsingStreak() && sys->getVolumeParticleDepth() <= 1
		&& sys->getAttachedDrawable() == INVALID_DRAWABLE_ID && sys->getAttachedObject() == INVALID_ID;
}

struct FieldChunk
{
	Int firstVertex, vertexCount;
	Int firstIndex, indexCount;
};

/* (G267) The corners as the card takes them, of the glow and of the stain: written by the jobs that lay the puddles, and only copied
	 when they are drawn.  Put together one by one as they were drawn, twice, they took a tenth of a millisecond of every picture. */
static std::vector<VertexFormatXYZNDUV2>	s_fieldGlow;
static std::vector<VertexFormatXYZNDUV2>	s_fieldStain;
static std::vector<unsigned short>	s_fieldIndex;
static std::vector<FieldChunk>			s_fieldChunks;

/** One field system's chunks and how it draws. */
struct FieldBatch
{
	TextureClass *texture;		///< a reference held until the frame's fields are drawn
	AsciiString textureName;	///< (G267)
	ShaderClass glow, stain;
	Bool stained;
	Int firstChunk, chunkCount;
};

static std::vector<FieldBatch>			s_fieldBatches;

/** One pass of a chunk, its corners as layFieldPuddle left them; the index buffer is already set. */
static void drawFieldPass( const FieldChunk &chunk, const std::vector<VertexFormatXYZNDUV2> &corners, const ShaderClass &shader )
{
	DynamicVBAccessClass vbAccess( BUFFER_TYPE_DYNAMIC_DX8, DX8_FVF_XYZNDUV2, (unsigned short)chunk.vertexCount );
	{
		DynamicVBAccessClass::WriteLockClass lock( &vbAccess );
		memcpy( lock.Get_Formatted_Vertex_Array(), &corners[ chunk.firstVertex ], chunk.vertexCount * sizeof( VertexFormatXYZNDUV2 ) );
	}
	DX8Wrapper::Set_Shader( shader );
	DX8Wrapper::Set_Vertex_Buffer( vbAccess );
	DX8Wrapper::Draw_Triangles( 0, (unsigned short)(chunk.indexCount / 3), 0, (unsigned short)chunk.vertexCount );
}

/* (G197) What laying a puddle needs, kept until all of the picture's are known: the ground's height under each of their grids'
	 corners is asked anew every picture, thousands of them late in a big match, half a millisecond on the main thread; the job
	 pool lays them all at once (layFieldPuddles), each into its own stretch of the buffers. */
struct FieldGrid
{
	Real cx, cy, flatZ, c, s;
	Int steps;
	size_t firstVertex, firstIndex;
	Int base;								///< its first vertex, counted from its chunk's
	Bool onGround;
	unsigned glowColor, stainColor;		///< (G267)
};
static std::vector<FieldGrid> s_fieldGrids;
static size_t s_fieldVertices = 0;				///< (G267) of the grids noted so far
static size_t s_fieldIndices = 0;

/* (G276) A picture's pools written where the card reads them.  Late in a big match they are some megabytes of corners, and laid into
	 memory first they were copied from there by the main thread, one draw for each pool and each of its two passes.  The room is mapped
	 before the pools are begun (openFieldRoom), whoever lays them writes into it, and it is closed before they are drawn: the glow's
	 corners in its first half, the stain's in the second.  Pools that do not fit are laid and copied the old way.
	 (G457) The room is as big as the last pictures' pools asked for and half as much again: it was thirteen megabytes for every picture,
	 whatever lay in it. */
enum { FIELD_ROOM_LEAST = 8192, FIELD_ROOM_MOST = 131072 };
static Int s_fieldRoomVertices = 0;				///< of each half; six indices to a vertex
static DX11BufferTwinClass *s_fieldVertexTwin = NULL;
static DX11BufferTwinClass *s_fieldIndexTwin = NULL;
static DX11BufferLockClass s_fieldVertexLock, s_fieldIndexLock;
static VertexFormatXYZNDUV2 *s_fieldRoom = NULL;				///< mapped now, or NULL
static unsigned short *s_fieldIndexRoom = NULL;
static Bool s_fieldPlaced = FALSE;											///< the picture's pools lie in the room
static VertexFormatXYZNDUV2 *s_fieldGlowAt = NULL, *s_fieldStainAt = NULL;		///< where layFieldPuddle writes
static unsigned short *s_fieldIndexAt = NULL;

static void closeFieldRoom( void )
{
	if (s_fieldRoom != NULL)
		s_fieldVertexLock.End();
	if (s_fieldIndexRoom != NULL)
		s_fieldIndexLock.End();
	s_fieldRoom = NULL;
	s_fieldIndexRoom = NULL;
}

/// the device goes, or the room is made anew
static void releaseFieldRoom( void )
{
	closeFieldRoom();
	delete s_fieldVertexTwin;
	delete s_fieldIndexTwin;
	s_fieldVertexTwin = NULL;
	s_fieldIndexTwin = NULL;
}

/// the main thread's to call, before a picture's pools are collected
static void openFieldRoom( void )
{
	closeFieldRoom();
	if (!Direct3D11_Present_Is_Enabled() || (TheDrawingAsBefore & DRAWING_AS_BEFORE_PLACED) != 0)
		return;
	Int room = s_fieldRoomVertices > 0 ? s_fieldRoomVertices : FIELD_ROOM_LEAST;
	while (room < FIELD_ROOM_MOST && s_fieldVertices + s_fieldVertices / 2 > (size_t)room)
		room *= 2;
	if (room != s_fieldRoomVertices)
		releaseFieldRoom();
	s_fieldRoomVertices = room;
	if (s_fieldVertexTwin == NULL)
		s_fieldVertexTwin = Direct3D11_Twin_Vertex_Buffer( 2 * room * sizeof( VertexFormatXYZNDUV2 ), true );
	if (s_fieldIndexTwin == NULL)
		s_fieldIndexTwin = Direct3D11_Twin_Index_Buffer( 6 * room * sizeof( unsigned short ), true );
	if (s_fieldVertexTwin == NULL || s_fieldIndexTwin == NULL)
		return;
	s_fieldRoom = (VertexFormatXYZNDUV2 *)s_fieldVertexLock.Begin( s_fieldVertexTwin, NULL, 0, 2 * room * sizeof( VertexFormatXYZNDUV2 ), D3DLOCK_DISCARD, FALSE );
	s_fieldIndexRoom = (unsigned short *)s_fieldIndexLock.Begin( s_fieldIndexTwin, NULL, 0, 6 * room * sizeof( unsigned short ), D3DLOCK_DISCARD, FALSE );
}

static void layFieldPuddle( Int index, void * )
{
	const FieldGrid &g = s_fieldGrids[ index ];
	const Int side = g.steps + 1;
	const Real step = 2.0f / g.steps;
	VertexFormatXYZNDUV2 *glow = s_fieldGlowAt + g.firstVertex;
	VertexFormatXYZNDUV2 *stain = s_fieldStainAt + g.firstVertex;
	VertexFormatXYZNDUV2 corner;
	corner.nx = 0.0f;
	corner.ny = 0.0f;
	corner.nz = 1.0f;
	corner.u2 = 0.0f;
	corner.v2 = 0.0f;
	for (Int j = 0; j < side; ++j)
	{
		const Real b = -1.0f + j * step;
		for (Int i = 0; i < side; ++i)
		{
			const Real a = -1.0f + i * step;
			const Real x = g.cx + a * g.c - b * g.s;
			const Real y = g.cy + a * g.s + b * g.c;
			const Real z = g.onGround ? TheTerrainRenderObject->getHeightMapHeight( x, y, NULL ) + FIELD_LIFT : g.flatZ;
			corner.x = x;
			corner.y = y;
			corner.z = z;
			corner.u1 = (1.0f - a) * 0.5f;
			corner.v1 = (1.0f - b) * 0.5f;
			corner.diffuse = g.glowColor;
			*glow++ = corner;
			corner.diffuse = g.stainColor;
			*stain++ = corner;
		}
	}
	unsigned short *outIndex = s_fieldIndexAt + g.firstIndex;
	for (Int j = 0; j < g.steps; ++j)
	{
		for (Int i = 0; i < g.steps; ++i)
		{
			const unsigned short v = (unsigned short)(g.base + j * side + i);
			*outIndex++ = v;
			*outIndex++ = (unsigned short)(v + 1);
			*outIndex++ = (unsigned short)(v + side);
			*outIndex++ = (unsigned short)(v + 1);
			*outIndex++ = (unsigned short)(v + side + 1);
			*outIndex++ = (unsigned short)(v + side);
		}
	}
}

static void layFieldPuddles( void )
{
	if (s_fieldPlaced)
	{
		s_fieldGlowAt = s_fieldRoom;
		s_fieldStainAt = s_fieldRoom + s_fieldRoomVertices;
		s_fieldIndexAt = s_fieldIndexRoom;
	}
	else
	{
		if (s_fieldGlow.size() < s_fieldVertices)
		{
			s_fieldGlow.resize( s_fieldVertices );
			s_fieldStain.resize( s_fieldVertices );
		}
		if (s_fieldIndex.size() < s_fieldIndices)
			s_fieldIndex.resize( s_fieldIndices );
		s_fieldGlowAt = s_fieldGlow.empty() ? NULL : &s_fieldGlow[ 0 ];
		s_fieldStainAt = s_fieldStain.empty() ? NULL : &s_fieldStain[ 0 ];
		s_fieldIndexAt = s_fieldIndex.empty() ? NULL : &s_fieldIndex[ 0 ];
	}
	if (!s_fieldGrids.empty())
		JobSystem::parallel_for( (Int)s_fieldGrids.size(), 16, layFieldPuddle, NULL );
	s_fieldGrids.clear();
}

/** One puddle square laid on the terrain as a grid, into the chunk being filled. */
static void addFieldPuddle( FieldChunk &chunk, Real cx, Real cy, Real flatZ, Bool onGround, Real size, Real angle,
	unsigned glowColor, unsigned stainColor )
{
	Int steps = (Int)ceilf( 2.0f * size / FIELD_GRID_SPACING );
	steps = steps < 1 ? 1 : (steps > FIELD_GRID_MAX_STEPS ? FIELD_GRID_MAX_STEPS : steps);
	const Int side = steps + 1;
	const Int vertices = side * side;

	if (chunk.vertexCount + vertices > (s_fieldPlaced ? 65536 : FIELD_CHUNK_VERTICES))		// (G276) what sixteen bits count, or what one copy takes
	{
		s_fieldChunks.push_back( chunk );
		chunk.firstVertex += chunk.vertexCount;
		chunk.firstIndex += chunk.indexCount;
		chunk.vertexCount = 0;
		chunk.indexCount = 0;
	}

	// the square's half axes: PointGroupClass laid a ground quad out to size on either side
	FieldGrid grid;
	grid.cx = cx;
	grid.cy = cy;
	grid.flatZ = flatZ;
	grid.onGround = onGround;
	grid.steps = steps;
	grid.c = WWMath::Cos( angle ) * size;
	grid.s = WWMath::Sin( angle ) * size;
	// the buffers grow once a puddle and are written in place: a large field is thousands of vertices
	// and tens of thousands of indices a frame, and a push_back each was most of what it cost
	const size_t firstVertex = s_fieldVertices;
	s_fieldVertices += vertices;		// (G267) the room is made when all of them are known (layFieldPuddles)
	grid.glowColor = glowColor;
	grid.stainColor = stainColor;
	const size_t firstIndex = s_fieldIndices;
	s_fieldIndices += steps * steps * 6;
	grid.firstVertex = firstVertex;
	grid.firstIndex = firstIndex;
	grid.base = chunk.vertexCount;
	s_fieldGrids.push_back( grid );		// (G197) laid when all of them are here
	chunk.vertexCount += vertices;
	chunk.indexCount += steps * steps * 6;
}

//-------------------------------------------------------------------------------------------------
// A field does not draw its particles.  The object behind it fires its field weapon every half
// second, and each shot's FX starts a new system whose particles swell from black to the field's
// colour and back to black in two seconds, at fresh random places: drawn as they are, the pool
// throbbed, its patches came and went, and past MaxFieldParticleCount new ones were refused and it
// thinned out.  The systems only say where a field is.  Every system of one template at one place
// is one field, and it is drawn as a fixed scatter of puddles over the emission radius, placed by a
// hash of the place so the scatter is the same every frame, at the template's brightest colour.  It
// fades in over FIELD_FADE_IN and out over the last FIELD_FADE_OUT frames of the field object's
// life, read off its LifetimeUpdate; a field with no such object (a one-off contamination) fades
// with its last particle instead.  This reads the logic's objects and writes nothing back.
//
// Held dead still the pool looked painted on, so each puddle stays where it is and breathes: it
// fades down by up to FIELD_PULSE and back, and swells and shrinks by FIELD_BREATHE, every puddle
// on its own period and phase, on the logic clock blended between ticks as the models are.  The
// puddles fall out of step with each other, so the pool shimmers and never throbs as a whole.
//-------------------------------------------------------------------------------------------------

static const Real	FIELD_PULSE_PERIOD		= 2.5f;		///< seconds, from 0.6 to 1.4 of it per puddle
static const Real	FIELD_PULSE						= 0.55f;	///< share of a puddle's brightness it fades by
static const Real	FIELD_BREATHE					= 0.04f;	///< share of a puddle's size it swings by
static const Real	FIELD_BUBBLE_SPACING	= 30.0f;	///< radius per bubble slot on a radiation pool
static const Int	FIELD_MAX_BUBBLES			= 8;
static const Real	FIELD_BUBBLE_PERIOD		= 1.5f;		///< seconds a bubble lives, from 0.7 to 1.3 of it per slot
static const Real	FIELD_BUBBLE_SIZE			= 5.0f;		///< half width at the pop
static const Real	FIELD_BUBBLE_GAIN			= 0.6f;
static const Real	FIELD_COVER						= 2.0f;		///< puddles per (radius / puddle size) squared
static const Int	FIELD_MAX_PUDDLES			= 48;
static const Real	FIELD_GAIN						= 0.7f;		///< of the template's brightest colour, a puddle
static const Real	FIELD_GAIN_TOXIN			= 0.35f;	///< the same for a field that is not lit like radiation: at 0.7 a pool's middle added past white and hid the ground in it
static const Int	FIELD_FADE_IN					= LOGICFRAMES_PER_SECOND / 2;			///< logic frames
static const Int	FIELD_FADE_OUT				= 3 * LOGICFRAMES_PER_SECOND;			///< logic frames before the field object dies
static const Int	FIELD_FADE_GONE				= FIELD_FADE_OUT;	///< logic frames, a field fogged over or whose object went early
// Whether the fields are tracked the way the volumetric clouds need them: a
// backend that draws them, and the Volumetric style chosen.  Classic keeps the
// retail keys, owner choice, grace and initial delay on every platform.  Changed
// only at the sync point (fieldCloudsSupported), never in the render, because
// FieldKey ordering reads it and changing it while keys exist invalidates the map.
static Int s_fieldRenderFrame = 0;
static bool s_fieldCloudsSupported = false;
static bool s_fieldCloudCapability = false;		///< the device's answer, asked once per device
static bool s_fieldCloudCapabilityKnown = false;
static bool fieldCloudsSupported();
namespace { bool warmSharedClouds(); }

static const Real	FIELD_OBJECT_REACH		= 5.0f;		///< how near the field's centre its object stands

struct FieldKey
{
	const ParticleSystemTemplate *tmpl;
	Int x, y;
	Int z;
	Int palette;
	ObjectID owner;
	bool operator<( const FieldKey &o ) const
	{
		if (s_fieldCloudsSupported) {
			// The initial nuke emitter and its periodic radiation pulses describe
			// one hazard. Keep its age/cache when the emitter template changes.
			const bool bound = palette >= 0 && owner != INVALID_ID;
			const bool otherBound = o.palette >= 0 && o.owner != INVALID_ID;
			if (bound != otherBound) return bound < otherBound;
			if (bound) {
				if (owner != o.owner) return owner < o.owner;
				return palette < o.palette;
			}
		}
		if (tmpl != o.tmpl) return tmpl < o.tmpl;
		if (x != o.x) return x < o.x;
		if (y != o.y) return y < o.y;
		return s_fieldCloudsSupported && z < o.z;
	}
};

/** A field as it is drawn, kept between frames: a shot whose particles the LOD refused leaves a
	* half second with no system at the place, and the pool stays through it. */
struct FieldState
{
	Int born;						///< logic frame it was first seen
	Int visualBorn;             ///< formation age survives fog fade changes
	Real cloudShown, cloudFormation, cloudGoneDensity, cloudGoneFormation, cloudRevealFrom;
	Int cloudGoneAt, cloudRevealAt;
	Int cloudDieFrame;          ///< owner's LifetimeUpdate die frame at the last sync point, or -1
	Real cloudTravel, cloudPeak, cloudUpdated;
	Bool cloudHistory;          ///< source history advances even outside the camera
	Int seen;						///< logic frame a system was last seen at it
	ObjectID object;		///< the object whose life it fades with, or INVALID_ID
	Int gone;						///< logic frame it began going out (fog, or its object gone), or -1
	Real goneFade;			///< the fade it had then
	Real shown;					///< the fade it was last drawn at
	Int particleEnd;		///< logic frame its last particle ends, for a field with no object
	Coord3D centre;
	Real radius;				///< the emission radius, which UseCallersRadius set from the weapon
	Real size;					///< a puddle's half width
	RGBColor color;			///< the template's brightest keyframe
	ParticleSystemInfo::ParticleShaderType shader;
	AsciiString texture;
	Real stealth;				///< ParticleSystem::getStealthFade of the last system seen at it
	Real lifeFade;			///< fieldFade's answer at the last sync point
};

static const Int	FIELD_GRACE						= LOGICFRAMES_PER_SECOND;			///< logic frames a field with no object outlives its systems
static const Real	FIELD_STACK						= 2.5f;		///< puddles' worth of cover a spot may add up to
static const Real	FIELD_SATURATE				= 0.6f;		///< share of the weakest channel taken out of the colour

static std::map<FieldKey, FieldState>	s_fieldStates;
struct FieldSystemOwner { ObjectID object; unsigned pass; };
static std::map<ParticleSystemID, FieldSystemOwner> s_fieldSystemOwners;
static unsigned s_fieldCollectionPass = 0;

static bool fieldCloudsSupported()
{
	const bool newDevice = !s_fieldCloudCapabilityKnown;
	if (newDevice) {
		s_fieldCloudCapability = HazardCloud::Supported();
		s_fieldCloudCapabilityKnown = true;
	}
	// The Classic graphics setting is the game's own picture, and its clouds.
	const bool volumetric = s_fieldCloudCapability && TheGlobalData
		&& TheGlobalData->m_cloudStyle == 1 && !TheGlobalData->m_classicGraphics;
	// The programs every layer shares are built here, on the shell map or a match's first frame,
	// or the frame the style is switched: built by the first hazard instead, a program the shader
	// cache lacked froze that frame for three and a half seconds of FXC.
	if (volumetric && (newDevice || !s_fieldCloudsSupported)) {
		if (HazardCloudShared::Supported()) warmSharedClouds();
		else if (std::unique_ptr<HazardCloud::Layer> layer = HazardCloud::CreateLayer())
			layer->initialize();
	}
	// A new device, or the style switched: destroy keys before changing their
	// comparator's mode.
	if (volumetric != s_fieldCloudsSupported) {
		s_fieldStates.clear();
		s_fieldSystemOwners.clear();
		s_fieldCloudsSupported = volumetric;
	}
	return s_fieldCloudsSupported;
}
static Bool s_fieldSkipNextFadeIn = FALSE;

/** One puddle of this frame's fields, before it is laid. */
struct FieldPuddle
{
	Real x, y, size, angle;
	Real bright;				///< its own share of the field's colour
	Real fade;					///< its field's fade
	Real overlap;				///< how many puddles, itself included, cover its middle
};

/** One field of this frame, before it is laid. */
struct FieldDraw
{
	FieldBatch batch;
	Coord3D centre;
	Bool onGround;
	Real fade;
	Bool visible;				///< inside the view; one outside is collected only for its overlap
	Bool additive;			///< (G276) adds its glow, so it may be drawn in any order among its like
	RGBColor color;
	AsciiString texture;
	Int firstPuddle, puddleCount;
	Bool glowing;				///< a warm hue, radiation: lit rather than stained, and it bubbles
	Real radius;
	UnsignedInt seed;		///< the place's hash, for its bubbles
};

/** Where one field's puddles lie this frame, for the overlap. */
struct FieldBounds
{
	Real minX, maxX, minY, maxY;	///< of the puddles' centres
	Real maxSize;									///< the largest puddle's half width
};

static std::vector<FieldPuddle>	s_fieldPuddles;
static std::vector<FieldDraw>		s_fieldDraws;
static std::vector<FieldBounds>	s_fieldBounds;	///< one a field draw, in their order

/** The CLEANUP_HAZARD object with a LifetimeUpdate standing on a field's centre, if there is one. */
static ObjectID findFieldObject( const Coord3D &centre, Int palette = -1 )
{
	static NameKeyType key_LifetimeUpdate = NAMEKEY( "LifetimeUpdate" );
	ObjectID found = INVALID_ID;
	Real best = FIELD_OBJECT_REACH * FIELD_OBJECT_REACH;
	if (!s_fieldCloudsSupported && ThePartitionManager != NULL && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_QUIET) == 0)
	{
		/* (G325) by place: a stream of poison on the move is a new field at every step, and each walked all the match's objects
			 (G348) and out of the map's cells themselves.  Asked as a search it waited for what the logic does between two steps: most often
			 that is over by then, but whenever the zones of the map were reckoned anew, the picture came 7 to 12 milliseconds late. */
		ThePartitionManager->visitObjectsNear( centre, FIELD_OBJECT_REACH, [&]( Object *obj )
		{
			if (!obj->isKindOf( KINDOF_CLEANUP_HAZARD ))
				return;
			const Real dx = obj->getPosition()->x - centre.x, dy = obj->getPosition()->y - centre.y;
			const Real d = dx * dx + dy * dy;
			// of two at one place the older one, which the walk came to last
			if ((d < best || (d == best && (found == INVALID_ID || obj->getID() < found))) && obj->findUpdateModule( key_LifetimeUpdate ) != NULL)
			{
				best = d;
				found = obj->getID();
			}
		} );
		return found;
	}
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject())
	{
		if (!obj->isKindOf( KINDOF_CLEANUP_HAZARD ))
			continue;
		if (s_fieldCloudsSupported) {
			if (obj->isDestroyed() || obj->isEffectivelyDead())
				continue;
			if (palette >= 0 && HazardCloudPolicy::paletteForOwner(obj->getTemplate()->getName().str()) != palette)
				continue;
		}
		const Coord3D *pos = obj->getPosition();
		if (s_fieldCloudsSupported && WWMath::Fabs(pos->z - centre.z) > FIELD_OBJECT_REACH)
			continue;
		const Real dx = pos->x - centre.x, dy = pos->y - centre.y;
		const Real d = dx * dx + dy * dy;
		const bool nearer = s_fieldCloudsSupported ? (d < best || (found == INVALID_ID && d <= best)) : d <= best;
		if (nearer && obj->findUpdateModule( key_LifetimeUpdate ) != NULL)
		{
			best = d;
			found = obj->getID();
		}
	}
	return found;
}

/** The owner of the hazard cloud already standing at this place, living or not.  A field's object
	* fires its weapon on the frame it dies, and that last system finds no living owner: left alone it
	* started a fresh cloud at full strength over the ended one, ten seconds of smoke after the hazard
	* was gone.  It belongs to the field it was fired into. */
static ObjectID standingFieldOwner( Int x, Int y, Int z, Int palette )
{
	for (std::map<FieldKey, FieldState>::const_iterator st = s_fieldStates.begin(); st != s_fieldStates.end(); ++st)
	{
		const FieldKey &key = st->first;
		if (key.owner != INVALID_ID && key.palette == palette && key.x == x && key.y == y && key.z == z)
			return key.owner;
	}
	return INVALID_ID;
}

/** The middle of a random range. */
static inline Real midValue( const GameClientRandomVariable &v )
{
	return 0.5f * (v.getMinimumValue() + v.getMaximumValue());
}

/** A field's fade this frame, from its object's remaining life or its particles'.
	*
	* Under the fog the pool goes out, as the retail one did: FXList::doFXPos plays nothing where the
	* watcher's cell is not clear, so no new puddles came and the old ones died off in two seconds.
	* A Scud Storm's reveal running out over its own fields did exactly that 32 seconds into their
	* 45.  It is asked here of the cell directly rather than read off the systems stopping, which
	* left the pool at full strength for the 30 frames the systems were given to come back. */
static Real fieldFade( FieldState &state, Int now )
{
	static NameKeyType key_LifetimeUpdate = NAMEKEY( "LifetimeUpdate" );
	// A capable backend follows the owner's life between sparse emitters.
	// Otherwise retain the upstream emitter grace, including for bound owners.
	Bool lost = ((!s_fieldCloudsSupported || state.object == INVALID_ID) && now - state.seen > FIELD_GRACE)
		|| ThePartitionManager->getShroudStatusForPlayer( TheObserverCamera.getShroudPlayerIndex(), &state.centre ) != CELLSHROUD_CLEAR;
	Int remaining = state.particleEnd - now;
	if (!lost && state.object != INVALID_ID)
	{
		Object *obj = TheGameLogic->findObjectByID( state.object );
		LifetimeUpdate *life = obj ? (LifetimeUpdate *)obj->findUpdateModule( key_LifetimeUpdate ) : NULL;
		if (life)
			remaining = (Int)life->getDieFrame() - now;
		else
			lost = TRUE;	// cleaned up early, or died
	}
	if (lost)
	{
		// the pool goes out over the same three seconds as at the end of its life, from where it was
		if (state.gone < 0)
		{
			state.gone = now;
			state.goneFade = state.shown;
		}
		const Real left = 1.0f - (Real)(now - state.gone) / FIELD_FADE_GONE;
		state.shown = WWMath::Max( left, 0.0f ) * state.goneFade;
		return state.shown;
	}
	if (state.gone >= 0)
	{
		// out of the fog again: up from where it had got to
		state.born = now - REAL_TO_INT_FLOOR( state.shown * FIELD_FADE_IN );
		state.gone = -1;
	}
	const Real fadeIn = WWMath::Clamp( (Real)(now - state.born) / FIELD_FADE_IN, 0.0f, 1.0f );
	const Real fadeOut = WWMath::Clamp( (Real)remaining / FIELD_FADE_OUT, 0.0f, 1.0f );
	state.shown = fadeIn * fadeOut;
	return state.shown;
}

namespace {
// A busy battlefield has a fixed visual memory/draw budget. Fields which cannot
// be admitted keep the ordinary ground effect, including unknown mod templates.
constexpr unsigned MaxCloudLayers = 8;
constexpr std::uint64_t CloudCacheBudget = 192ull * 1024 * 1024;
struct CloudLayer {
	FieldKey key = {};
	std::unique_ptr<HazardCloud::Layer> renderer;
	unsigned used = 0;
	float terrainChecked = -100;
	float terrainReach = -1;
	bool terrainValid = false;
};
std::array<CloudLayer, MaxCloudLayers> s_cloudLayers;
std::unique_ptr<HazardCloudShared::Renderer> s_sharedCloud;
HazardCloudShared::Model s_sharedCloudModel;
std::map<FieldKey, HazardCloudShared::Source> s_sharedCloudFields;
HazardCloudShared::Bounds s_sharedCloudBounds = {};
float s_sharedTerrainChecked = -100;
bool s_sharedTerrainValid = false, s_sharedCloudReady = false, s_sharedCloudFailed = false;
bool warmSharedClouds()
{
	if (s_sharedCloud) return true;
	if (s_sharedCloudFailed) return false;
	auto renderer = HazardCloudShared::CreateRenderer();
	if (!renderer) return false;
	std::string error;
	if (!renderer->initialize(error)) {
		std::fprintf(stderr, "hazard-cloud: shared renderer initialization failed: %s\n", error.c_str());
		s_sharedCloudFailed = true;
		return false;
	}
	s_sharedCloud = std::move(renderer);
	return true;
}
unsigned s_cloudPass = 0, s_cloudDraws = 0;
struct CloudWalker { Coord3D position; HazardCloud::Body body; unsigned frame; };
std::map<ObjectID, CloudWalker> s_cloudWalkers;
std::vector<HazardCloud::Body> s_cloudBodies;
unsigned s_cloudBodyFrame = ~0u;

bool isCloudMainPass()
{
	return !ShaderClass::Is_Backface_Culling_Inverted()
		&& W3DDisplay::m_3DScene
		&& W3DDisplay::m_3DScene->getCustomPassMode() == SCENE_PASS_DEFAULT;
}

bool modernCloudsEnabled()
{
	return s_fieldCloudsSupported && isCloudMainPass();
}

void releaseCloudLayers()
{
	for (auto &slot : s_cloudLayers) slot = CloudLayer{};
	if (s_sharedCloud) s_sharedCloud->reset();
	s_sharedCloudFields.clear();
	s_sharedCloudReady = false;
	s_sharedTerrainChecked = -100;
	s_sharedTerrainValid = false;
	s_cloudWalkers.clear();
	s_cloudBodies.clear();
	s_cloudBodyFrame = ~0u;
}

void beginCloudPass(unsigned now)
{
	if (!s_fieldCloudsSupported) {
		releaseCloudLayers();
		return;
	}
	// A water reflection/custom pass must not evict main-view caches or wakes.
	if (!modernCloudsEnabled()) return;
	++s_cloudPass;
	s_cloudDraws = 0;
}

void updateCloudBodies(unsigned now)
{
	if (s_cloudBodyFrame == now) return;
	s_cloudBodies.clear();
	for (Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject()) {
		if (!obj->isKindOf(KINDOF_INFANTRY) || obj->isDestroyed() || obj->isEffectivelyDead()) continue;
		Drawable *draw = obj->getDrawable();
		const Coord3D &pos = *obj->getPosition();
		// Invisible infantry must not disclose themselves through a smoke wake.
		if (!draw || draw->isDrawableEffectivelyHidden() || draw->getFullyObscuredByShroud()
			|| draw->getStealthLook() != STEALTHLOOK_NONE || draw->getEffectiveOpacity() < .99f
			|| ThePartitionManager->getShroudStatusForPlayer(TheObserverCamera.getShroudPlayerIndex(), &pos) != CELLSHROUD_CLEAR)
			continue;
		HazardCloud::Body body = {};
		body.x = pos.x; body.y = pos.y; body.z = pos.z;
		body.radius = std::clamp(obj->getGeometryInfo().getBoundingCircleRadius(), 1.f, 12.f);
		body.height = std::clamp(obj->getGeometryInfo().getMaxHeightAbovePosition(), 4.f, 30.f);
		auto old = s_cloudWalkers.find(obj->getID());
		if (old != s_cloudWalkers.end() && now > old->second.frame && now - old->second.frame <= LOGICFRAMES_PER_SECOND / 2) {
			const float dt = float(now - old->second.frame) / LOGICFRAMES_PER_SECOND;
			body.vx = (pos.x - old->second.position.x) / dt;
			body.vy = (pos.y - old->second.position.y) / dt;
			if (body.vx * body.vx + body.vy * body.vy > 100.f * 100.f) body.vx = body.vy = 0;
		}
		s_cloudWalkers[obj->getID()] = {pos, body, now};
		s_cloudBodies.push_back(body);
	}
	for (auto it = s_cloudWalkers.begin(); it != s_cloudWalkers.end();) {
		if (it->second.frame != now) it = s_cloudWalkers.erase(it); else ++it;
	}
	s_cloudBodyFrame = now;
}

bool updateCloudTerrain(CloudLayer &slot, const HazardCloud::FieldState &field, bool onGround)
{
	if (!onGround) { slot.renderer->setTerrain(0, nullptr); return true; }
	constexpr unsigned side = HazardCloud::TerrainGridSide;
	std::array<float, side * side> heights;
	const float reach = field.radius + field.fringe + 18.f;
	float low = field.ground.z, high = field.ground.z;
	for (unsigned y = 0; y < side; ++y) for (unsigned x = 0; x < side; ++x) {
		const float dx = -reach + 2 * reach * x / (side - 1), dy = -reach + 2 * reach * y / (side - 1);
		const float z = TheTerrainRenderObject->getHeightMapHeight(field.ground.x + dx, field.ground.y + dy, NULL);
		if (!std::isfinite(z)) return false;
		heights[y * side + x] = z;
		low = (std::min)(low, z); high = (std::max)(high, z);
	}
	slot.renderer->setTerrain(0, high - low > .001f ? heights.data() : nullptr);
	return true;
}

/** The camera the scene is drawn from, in the device's layout, from the camera itself: the
	* device's transforms can be whatever the last draw left until the next state flush. */
HazardCloud::Camera cloudCamera(CameraClass &camera)
{
	HazardCloud::Camera result;
	Matrix4x4 projection;
	camera.Get_D3D_Projection_Matrix(&projection);
	Matrix3D view;
	camera.Get_View_Matrix(&view);
	const Matrix4x4 d3dProjection = projection.Transpose();
	const Matrix4x4 d3dView = Matrix4x4(view).Transpose();
	memcpy(result.view, &d3dView, sizeof(result.view));
	memcpy(result.projection, &d3dProjection, sizeof(result.projection));
	// as CameraClass::Apply sets the device's viewport
	int width, height, bits;
	bool windowed;
	WW3D::Get_Render_Target_Resolution(width, height, bits, windowed);
	const ViewportClass &viewport = camera.Get_Viewport();
	result.x = (unsigned)(viewport.Min.X * (float)width);
	result.y = (unsigned)(viewport.Min.Y * (float)height);
	result.width = (unsigned)((viewport.Max.X - viewport.Min.X) * (float)width);
	result.height = (unsigned)((viewport.Max.Y - viewport.Min.Y) * (float)height);
	camera.Get_Depth_Range(&result.minZ, &result.maxZ);
	return result;
}

bool prepareModernCloud(const FieldKey &key, FieldState &state, int now,
	HazardCloud::FieldState &field, bool &onGround)
{
	const float age = (std::max)(0.f, float(now - state.visualBorn) / LOGICFRAMES_PER_SECOND);
	// the owner's life was read at the sync point (updateGroundFields), not beside the tick
	const int remaining = state.cloudDieFrame >= 0 ? state.cloudDieFrame - now : state.particleEnd - now;
	const float left = (std::max)(0.f, float(remaining) / LOGICFRAMES_PER_SECOND);
	const float lifetime = age + left;
	const auto buildup = HazardCloudPolicy::visualBuildup(key.palette, state.radius >= 100.f, age, lifetime);
	field = {};
	field.ground = state.centre;
	const float ground = TheTerrainRenderObject->getDrawHeight(state.centre.x, state.centre.y);
	onGround = state.centre.z - ground < FIELD_ON_GROUND;
	if (onGround) field.ground.z = ground;
	field.radius = state.radius;
	field.height = 18.61f; // Approved infantry-height cloud from the shared preview.
	field.palette = float(key.palette);
	field.fringe = HazardCloudPolicy::visualFringe(state.size);
	field.formation = buildup.formation;
	field.release = buildup.release;
	const float endFade = std::clamp(left / (std::max)(.1f, (std::min)(3.f, lifetime * .25f)), 0.f, 1.f);
	field.density = buildup.density * endFade * state.stealth;
	if (state.gone >= 0) {
		if (state.cloudGoneAt != state.gone) {
			state.cloudGoneAt = state.gone;
			state.cloudGoneDensity = state.cloudShown;
			state.cloudGoneFormation = state.cloudFormation;
		}
		// Do not let a young cloud keep thickening after it becomes hidden or
		// its owner is removed. Fade from the last actually shown appearance.
		field.density = state.cloudGoneDensity * std::clamp(1.f - float(now - state.gone) / FIELD_FADE_GONE, 0.f, 1.f);
		field.formation = state.cloudGoneFormation;
		field.release = 0;
	} else {
		if (state.cloudGoneAt >= 0) {
			state.cloudRevealAt = now;
			state.cloudRevealFrom = state.cloudShown;
			state.cloudGoneAt = -1;
		}
		const float reveal = std::clamp(float(now - state.cloudRevealAt) / FIELD_FADE_IN, 0.f, 1.f);
		field.density = state.cloudRevealFrom + (field.density - state.cloudRevealFrom) * reveal;
	}
	state.cloudShown = field.density;
	state.cloudFormation = field.formation;
	if (!HazardCloudPolicy::validField(field.ground.x, field.ground.y, field.ground.z, field.radius,
		field.height, field.density, field.formation, field.fringe, key.palette)) return false;
	return true;
}

void drawSharedClouds(const AABoxClass &view, const HazardCloud::Camera &camera, float seconds, int now)
{
	s_sharedCloudFields.clear();
	s_sharedCloudReady = false;
	if (!modernCloudsEnabled() || !HazardCloudShared::Supported()) return;
	std::vector<HazardCloudShared::Source> sources;
	HazardCloudShared::Bounds bounds = {};
	bool haveBounds = false;
	for (auto &entry : s_fieldStates) {
		const auto &key = entry.first;
		auto &state = entry.second;
		if (key.palette < 0) continue;
		HazardCloudShared::Source source;
		bool onGround = false;
		if (!prepareModernCloud(key, state, now, source.field, onGround)) continue;
		if (!state.cloudHistory || seconds < state.cloudUpdated) {
			state.cloudTravel = state.cloudPeak = 0;
			state.cloudUpdated = seconds;
			state.cloudHistory = TRUE;
		}
		state.cloudTravel += (seconds - state.cloudUpdated) * source.field.release * 22.f;
		state.cloudUpdated = seconds;
		state.cloudPeak = (std::max)(state.cloudPeak, source.field.density);
		source.sourceAge = (std::max)(0.f, seconds - float(state.visualBorn) / LOGICFRAMES_PER_SECOND);
		source.sourceTravel = state.cloudTravel;
		source.dissipation = state.cloudPeak > .0001f ? (std::max)(0.f, 1.f - source.field.density / state.cloudPeak) : 0;
		source.terrain = onGround;
		source.born = float(state.visualBorn) / LOGICFRAMES_PER_SECOND;
		source.expiry = float(state.cloudDieFrame >= 0 ? state.cloudDieFrame : state.particleEnd) / LOGICFRAMES_PER_SECOND;
		source.active = state.lifeFade * state.stealth > 0 && source.field.density > .00001f;
		const float reach = source.field.radius + source.field.fringe + 18.f;
		const bool visible = std::fabs(state.centre.x - view.Center.X) <= view.Extent.X + reach
			&& std::fabs(state.centre.y - view.Center.Y) <= view.Extent.Y + reach;
		if (!visible || state.lifeFade * state.stealth <= 0) continue;
		source.id = static_cast<unsigned>(sources.size());
		s_sharedCloudFields.emplace(key, source);
		sources.push_back(source);
		const float x = source.field.ground.x, y = source.field.ground.y, z = source.field.ground.z;
		if (!haveBounds) { bounds = {x - reach, y - reach, x + reach, y + reach, z, z + source.field.height * 2.6f}; haveBounds = true; }
		else {
			bounds.minX = (std::min)(bounds.minX, x - reach); bounds.maxX = (std::max)(bounds.maxX, x + reach);
			bounds.minY = (std::min)(bounds.minY, y - reach); bounds.maxY = (std::max)(bounds.maxY, y + reach);
			bounds.minZ = (std::min)(bounds.minZ, z); bounds.maxZ = (std::max)(bounds.maxZ, z + source.field.height * 2.6f);
		}
	}
	if (!haveBounds) {
		if (s_sharedCloud) s_sharedCloud->reset();
		return;
	}
	if (!warmSharedClouds()) return;
	// Quantization stabilizes the local volume and terrain grid as source
	// positions drift. Distant offscreen clouds cannot dilute voxel resolution.
	bounds.minX = std::floor(bounds.minX / 128.f) * 128.f;
	bounds.minY = std::floor(bounds.minY / 128.f) * 128.f;
	bounds.maxX = std::ceil(bounds.maxX / 128.f) * 128.f;
	bounds.maxY = std::ceil(bounds.maxY / 128.f) * 128.f;
	const bool domainChanged = bounds.minX != s_sharedCloudBounds.minX || bounds.minY != s_sharedCloudBounds.minY
		|| bounds.maxX != s_sharedCloudBounds.maxX || bounds.maxY != s_sharedCloudBounds.maxY;
	if (!s_sharedTerrainValid || domainChanged || seconds < s_sharedTerrainChecked || seconds - s_sharedTerrainChecked >= 1.f) {
		constexpr unsigned side = HazardCloud::TerrainGridSide;
		std::array<float, side * side> heights;
		s_sharedTerrainValid = true;
		for (unsigned y = 0; y < side && s_sharedTerrainValid; ++y) for (unsigned x = 0; x < side; ++x) {
			const float z = TheTerrainRenderObject->getDrawHeight(
				bounds.minX + (bounds.maxX - bounds.minX) * x / (side - 1),
				bounds.minY + (bounds.maxY - bounds.minY) * y / (side - 1));
			if (!std::isfinite(z)) { s_sharedTerrainValid = false; break; }
			heights[y * side + x] = z;
		}
		if (s_sharedTerrainValid) s_sharedCloud->setTerrain(heights.data(), side);
		s_sharedTerrainChecked = seconds;
		s_sharedCloudBounds = bounds;
	}
	if (!s_sharedTerrainValid || !s_sharedCloudModel.setSources(sources, bounds)) return;
	std::vector<HazardCloud::Body> bodies;
	for (const auto &body : s_cloudBodies) {
		for (const auto &source : sources) {
			if (!source.active) continue;
			const auto &field = source.field;
			const float dx = body.x - field.ground.x, dy = body.y - field.ground.y;
			const float reach = field.radius + field.fringe + body.radius;
			if (dx * dx + dy * dy > reach * reach) continue;
			const float ground = source.terrain ? TheTerrainRenderObject->getDrawHeight(body.x, body.y) : field.ground.z;
			if (std::fabs(body.z - ground) < field.height) { bodies.push_back(body); break; }
		}
	}
	// The wake solver retains its 32-body work bound. Moving infantry gets the
	// allowance before stationary bodies, which do not stir the smoke.
	std::stable_sort(bodies.begin(), bodies.end(), [](const HazardCloud::Body &a, const HazardCloud::Body &b) {
		return a.vx * a.vx + a.vy * a.vy > b.vx * b.vx + b.vy * b.vy;
	});
	if (bodies.size() > 32) bodies.resize(32);
	s_sharedCloud->setBodies(bodies.data(), static_cast<unsigned>(bodies.size()));
	s_sharedCloud->setHeatEnabled(TheGlobalData->m_useHeatEffects != FALSE);
	std::string error;
	s_sharedCloudReady = s_sharedCloud->render(camera, s_sharedCloudModel, seconds, error);
}

bool drawModernCloud(const FieldKey &key, FieldState &state, float fade, float seconds, int now,
	const HazardCloud::Camera &camera)
{
	if (!modernCloudsEnabled() || key.palette < 0) return false;
	if (HazardCloudShared::Supported()) {
		const auto entry = s_sharedCloudFields.find(key);
		if (entry == s_sharedCloudFields.end()) return false;
		if (entry->second.field.density <= .00001f) return true;
		return s_sharedCloudReady;
	}
	if (s_cloudDraws >= MaxCloudLayers) return false;
	HazardCloud::FieldState field = {};
	bool onGround = false;
	if (!prepareModernCloud(key, state, now, field, onGround)) return false;
	// A fully faded modern field is intentionally invisible. Drawing Classic
	// here would flash its puddle back during buildup/cleanup boundary frames.
	if (field.density <= .00001f) return true;
	CloudLayer *slot = nullptr;
	for (auto &candidate : s_cloudLayers)
		if (candidate.renderer && !(key < candidate.key) && !(candidate.key < key)) { slot = &candidate; break; }
	if (!slot) {
		for (auto &candidate : s_cloudLayers) if (!candidate.renderer) { slot = &candidate; break; }
		if (!slot) for (auto &candidate : s_cloudLayers)
			if (candidate.used != s_cloudPass && (!slot || candidate.used < slot->used)) slot = &candidate;
		if (!slot) return false;
		*slot = CloudLayer{};
		slot->key = key;
	}
	const auto wanted = HazardCloud::Layer::estimateCacheBytes(&field, 1);
	std::uint64_t used = 0;
	for (const auto &other : s_cloudLayers) if (&other != slot && other.renderer) used += other.renderer->estimatedCacheBytes();
	if (wanted > CloudCacheBudget) return false;
	while (used > CloudCacheBudget - wanted) {
		CloudLayer *oldest = nullptr;
		for (auto &other : s_cloudLayers)
			if (&other != slot && other.renderer && other.used != s_cloudPass
				&& (!oldest || other.used < oldest->used)) oldest = &other;
		if (!oldest) return false;
		used -= oldest->renderer->estimatedCacheBytes();
		*oldest = CloudLayer{};
	}
	if (!slot->renderer) {
		slot->renderer = HazardCloud::CreateLayer();
		if (!slot->renderer || !slot->renderer->initialize()) { slot->renderer.reset(); return false; }
		const float reach = field.radius + field.fringe + 24.f;
		slot->renderer->setFlowDomain(field.ground.x - reach, field.ground.y - reach, field.ground.x + reach, field.ground.y + reach);
	}
	slot->renderer->setFields(&field, 1);
	if (seconds < slot->terrainChecked || seconds - slot->terrainChecked >= 1.f
		|| slot->terrainReach != field.radius + field.fringe) {
		slot->terrainValid = updateCloudTerrain(*slot, field, onGround);
		slot->terrainChecked = seconds;
		slot->terrainReach = field.radius + field.fringe;
	}
	if (!slot->terrainValid) return false;
	std::array<HazardCloud::Body, 32> bodies;
	unsigned count = 0;
	for (const auto &body : s_cloudBodies) {
		const float dx = body.x - field.ground.x, dy = body.y - field.ground.y;
		const float reach = field.radius + field.fringe + body.radius;
		const float localGround = onGround ? TheTerrainRenderObject->getHeightMapHeight(body.x, body.y, NULL) : field.ground.z;
		if (dx * dx + dy * dy <= reach * reach && std::fabs(body.z - localGround) < field.height)
			if (count < bodies.size()) bodies[count++] = body;
	}
	slot->renderer->setBodies(bodies.data(), count);
	slot->renderer->setHeatEnabled(TheGlobalData->m_useHeatEffects != FALSE);
	slot->renderer->update(seconds);
	slot->used = s_cloudPass;
	if (!slot->renderer->render(camera)) return false;
	++s_cloudDraws;
	return true;
}
} // namespace

/** This frame's fields from their systems, and each one's fade, at the sync point before the render:
	* finding a field's object, its life and the fog over it read the logic (LOGIC-THREAD.md phase 3).
	* `systems` is every isGroundField system in list order, empty ones too. */
static void updateGroundFields( const std::vector<ParticleSystem *> &systems )
{
	const Int now = (Int)TheGameLogic->getFrame();
	// An explicit cache refresh may need an immediate comparison while paused.
	// Consume this once, even if this sync point has no fields, so later gameplay
	// emitters always retain the normal fade-in unless explicitly refreshed again.
	const bool cloudsSupported = fieldCloudsSupported();
	const Bool skipFadeIn = cloudsSupported && s_fieldSkipNextFadeIn;
	s_fieldSkipNextFadeIn = FALSE;
	if (cloudsSupported) ++s_fieldCollectionPass;
	std::map<std::tuple<Int, Int, Int, Int>, ObjectID> fieldOwners;

	// where the fields are this frame, and what each one looks like
	for (size_t f = 0; f < systems.size(); ++f)
	{
		ParticleSystem *sys = systems[ f ];
		if (cloudsSupported && sys->getInitialDelayLeft() > 0) continue;

		Coord3D pos;
		sys->getPosition( &pos );
		Int palette = -1;
		ObjectID owner = INVALID_ID;
		if (cloudsSupported) {
			palette = HazardCloudPolicy::paletteForTemplate(sys->getTemplate()->getName().str());
			const auto ownerKey = std::make_tuple(REAL_TO_INT_FLOOR(pos.x + .5f), REAL_TO_INT_FLOOR(pos.y + .5f),
				REAL_TO_INT_FLOOR(pos.z + .5f), palette);
			auto binding = s_fieldSystemOwners.find(sys->getSystemID());
			if (palette >= 0 && binding != s_fieldSystemOwners.end()) owner = binding->second.object;
			if (owner == INVALID_ID) {
				auto ownerEntry = fieldOwners.find(ownerKey);
				if (ownerEntry == fieldOwners.end()) {
					ObjectID found = findFieldObject(pos, palette);
					if (found == INVALID_ID && palette >= 0)
						found = standingFieldOwner(std::get<0>(ownerKey), std::get<1>(ownerKey), std::get<2>(ownerKey), palette);
					ownerEntry = fieldOwners.emplace(ownerKey, found).first;
				}
				owner = ownerEntry->second;
			}
			if (palette >= 0) {
				// A surviving emitter retains its hazard identity after cleanup.
				// Otherwise its last particles would create a fresh, growing cloud.
				s_fieldSystemOwners[sys->getSystemID()] = {owner, s_fieldCollectionPass};
			}
		}
		FieldKey key = { sys->getTemplate(), REAL_TO_INT_FLOOR( pos.x + 0.5f ), REAL_TO_INT_FLOOR( pos.y + 0.5f ),
			cloudsSupported ? REAL_TO_INT_FLOOR(pos.z + .5f) : 0, palette, owner };
		const ParticleSystemInfo::EmissionVolumeType volume = sys->getEmisionVolumeType();
		const Real radius = volume == ParticleSystemInfo::SPHERE ? sys->m_emissionVolume.sphere.radius
			: (volume == ParticleSystemInfo::CYLINDER ? sys->m_emissionVolume.cylinder.radius : 0.0f);
		Int life = sys->isSystemForever() ? FIELD_FADE_OUT : (Int)sys->getSystemLifetimeLeft();
		life += REAL_TO_INT_CEIL( sys->m_lifetime.getMaximumValue() );
		for (Particle *p = sys->getFirstParticle(); p; p = p->m_systemNext)
			life = WWMath::Max( life, (Int)p->getLifetimeLeft() );

		std::map<FieldKey, FieldState>::iterator st = s_fieldStates.find( key );
		// A blast FX can precede its cleanup object within the same tick. Adopt
		// that unbound visual when the owner arrives rather than drawing it twice.
		if (cloudsSupported && st == s_fieldStates.end() && palette >= 0 && owner != INVALID_ID) {
			for (auto orphan = s_fieldStates.begin(); orphan != s_fieldStates.end(); ++orphan) {
				const FieldKey &old = orphan->first;
				if (old.owner == INVALID_ID && old.palette == palette && old.x == key.x && old.y == key.y && old.z == key.z) {
					FieldState adopted = orphan->second;
					adopted.object = owner;
					s_fieldStates.erase(orphan);
					st = s_fieldStates.emplace(key, adopted).first;
					break;
				}
			}
		}
		if (st == s_fieldStates.end() || st->second.seen != now)
		{
			if (st == s_fieldStates.end())
			{
				FieldState fresh = {};
				fresh.born = now - (skipFadeIn ? FIELD_FADE_IN : 0);
				fresh.visualBorn = fresh.born;
				fresh.cloudGoneAt = -1;
				fresh.cloudRevealAt = now - FIELD_FADE_IN;
				fresh.cloudDieFrame = -1;
				fresh.seen = now;
				fresh.object = cloudsSupported ? owner : findFieldObject( pos );
				fresh.gone = -1;
				fresh.goneFade = 0.0f;
				fresh.shown = 0.0f;
				st = s_fieldStates.insert( std::make_pair( key, fresh ) ).first;
			}
			FieldState &state = st->second;
			state.seen = now;
			state.particleEnd = now + life;
			state.centre = pos;
			state.radius = radius;

			// a puddle the size a particle reaches halfway through its life
			const Real half = 0.5f * midValue( sys->m_lifetime );
			const Real rate = midValue( sys->m_sizeRate );
			const Real damping = midValue( sys->m_sizeRateDamping );
			const Real growth = damping < 1.0f ? rate * (1.0f - powf( damping, half )) / (1.0f - damping) : rate * half;
			state.size = WWMath::Max( midValue( sys->m_startSize ) + growth, 1.0f );

			// the template's brightest keyframe is the field's colour
			state.color = sys->m_colorKey[ 0 ].color;
			for (Int k = 1; k < MAX_KEYFRAMES; ++k)
			{
				const RGBColor &c = sys->m_colorKey[ k ].color;
				if (c.red + c.green + c.blue > state.color.red + state.color.green + state.color.blue)
					state.color = c;
			}
			state.shader = sys->getShaderType();
			state.texture = sys->getParticleTypeName();
		}
		else
		{
			FieldState &state = st->second;
			state.radius = WWMath::Max( state.radius, radius );
			state.particleEnd = WWMath::Max( state.particleEnd, now + life );
		}
		st->second.stealth = sys->getStealthFade();
	}
	for (auto binding = s_fieldSystemOwners.begin(); binding != s_fieldSystemOwners.end();) {
		if (binding->second.pass != s_fieldCollectionPass) binding = s_fieldSystemOwners.erase(binding);
		else ++binding;
	}

	for (std::map<FieldKey, FieldState>::iterator st = s_fieldStates.begin(); st != s_fieldStates.end(); )
	{
		FieldState &state = st->second;

		// Kept while its systems are, even faded out: the systems outlive the object by a few
		// seconds, and a field forgotten under them would be found again as a new one.
		state.lifeFade = fieldFade( state, now );
		const Bool stale = now - state.seen > FIELD_GRACE;
		if ((stale && state.lifeFade <= 0.0f) || now < state.seen)
		{
			// out, or a frame count from before a load
			s_fieldStates.erase( st++ );
			continue;
		}
		++st;
	}
	if (cloudsSupported) {
		// The hazard clouds' owners' lifetimes and the infantry wading through them read the logic, so
		// they are taken here with the rest, not in the render beside the tick.
		static NameKeyType key_cloudLife = NAMEKEY("LifetimeUpdate");
		for (std::map<FieldKey, FieldState>::iterator st = s_fieldStates.begin(); st != s_fieldStates.end(); ++st) {
			FieldState &state = st->second;
			state.cloudDieFrame = -1;
			if (state.object == INVALID_ID || st->first.palette < 0) continue;
			Object *obj = TheGameLogic->findObjectByID(state.object);
			if (obj) if (auto *life = static_cast<LifetimeUpdate *>(obj->findUpdateModule(key_cloudLife)))
				state.cloudDieFrame = Int(life->getDieFrame());
		}
		updateCloudBodies((unsigned)now);
	}
}

/** Lays the fields updateGroundFields found on the terrain into the field buffers; drawGroundFields
	* draws them.  Returns the puddles laid. */
/// (G276) the same texture and blending in both passes
static Bool fieldsLookAlike( const FieldDraw &a, const FieldDraw &b )
{
	return a.batch.stained == b.batch.stained && a.batch.glow.Get_Bits() == b.batch.glow.Get_Bits()
		&& a.batch.stain.Get_Bits() == b.batch.stain.Get_Bits() && a.texture.compare( b.texture ) == 0;
}

static bool fieldLooksFirst( Int x, Int y )
{
	const FieldDraw &a = s_fieldDraws[ x ], &b = s_fieldDraws[ y ];
	if (a.batch.stained != b.batch.stained)
		return a.batch.stained != FALSE;
	if (a.batch.glow.Get_Bits() != b.batch.glow.Get_Bits())
		return a.batch.glow.Get_Bits() < b.batch.glow.Get_Bits();
	return a.texture.compare( b.texture ) < 0;
}

static Int collectGroundFields( const AABoxClass &view, CameraClass &sceneCamera )
{
	const Int now = s_fieldRenderFrame;
	// between the last two logic ticks, as the models are, so a pulse does not step at the logic rate
	const Real seconds = ((Real)now + (TheSmoothMotionActive ? TheSmoothMotionAlpha : 0.0f)) / LOGICFRAMES_PER_SECOND;
	s_fieldPuddles.clear();
	s_fieldDraws.clear();
	s_fieldVertices = 0;
	s_fieldIndices = 0;
	s_fieldChunks.clear();
	for (size_t b = 0; b < s_fieldBatches.size(); ++b)
		REF_PTR_RELEASE( s_fieldBatches[ b ].texture );		// none, unless a picture ended before they were drawn
	s_fieldBatches.clear();
	beginCloudPass(now);
	const HazardCloud::Camera camera = cloudCamera( sceneCamera );
	drawSharedClouds(view, camera, seconds, now);

	Int laid = 0;
	for (std::map<FieldKey, FieldState>::iterator st = s_fieldStates.begin(); st != s_fieldStates.end(); ++st)
	{
		const FieldKey &key = st->first;
		FieldState &state = st->second;

		// a field on a stealthed thing goes with it, as its other particles do
		const Real fade = state.lifeFade * state.stealth;
		if (fade <= 0.0f)
			continue;

		// a field off screen is still collected, as its puddles dim the ones it overlaps on screen
		const Real size = state.size;
		Real reach = state.radius + size;
		Bool groundVolume = FALSE;
		if (modernCloudsEnabled() && key.palette >= 0) {
			reach = state.radius + HazardCloudPolicy::visualFringe(size) + 18.f;
			groundVolume = TRUE;
		}
		const Bool visible = WWMath::Fabs( state.centre.x - view.Center.X ) <= view.Extent.X + reach
			&& WWMath::Fabs( state.centre.y - view.Center.Y ) <= view.Extent.Y + reach
			&& (groundVolume || WWMath::Fabs( state.centre.z - view.Center.Z ) <= view.Extent.Z + reach);
		if (visible) {
			if (drawModernCloud(key, state, fade, seconds, now, camera)) {
				// Preserve the client's existing area-effect particle ceiling even
				// though the replacement does not build the old puddle geometry.
				const Real spread = state.radius / size;
				laid += WWMath::Clamp_Int((Int)ceilf(FIELD_COVER * spread * spread), 1, FIELD_MAX_PUDDLES);
				if (state.color.red >= state.color.green && state.color.red >= state.color.blue)
					laid += WWMath::Clamp_Int((Int)(state.radius / FIELD_BUBBLE_SPACING), 1, FIELD_MAX_BUBBLES);
				continue;
			}
		}

		FieldBatch batch;
		if (!particlePresetShader( state.shader, &batch.glow ))
			continue;
		batch.glow.Set_Cull_Mode( ShaderClass::CULL_MODE_DISABLE );
		batch.glow.Set_Primary_Gradient( ShaderClass::GRADIENT_MODULATE );
		batch.glow.Set_Texturing( ShaderClass::TEXTURING_ENABLE );
		// dst * (1 - texel * colour): black texels leave the ground alone, as they add nothing to it
		batch.stain = batch.glow;
		batch.stain.Set_Src_Blend_Func( ShaderClass::SRCBLEND_ZERO );
		batch.stain.Set_Dst_Blend_Func( ShaderClass::DSTBLEND_ONE_MINUS_SRC_COLOR );
		batch.stained = state.shader == ParticleSystemInfo::ADDITIVE;
		batch.texture = NULL;

		FieldDraw draw;
		draw.batch = batch;
		draw.centre = state.centre;
		draw.onGround = state.centre.z
			- TheTerrainRenderObject->getHeightMapHeight( state.centre.x, state.centre.y, NULL ) < FIELD_ON_GROUND;
		draw.fade = fade;
		draw.visible = visible;
		draw.additive = state.shader == ParticleSystemInfo::ADDITIVE;
		draw.texture = state.texture;

		// More saturated than the keyframe: pulling the weakest channel down keeps the hue and keeps
		// the pool from going mint where the puddles overlap.
		const RGBColor &key_color = state.color;
		const Real low = WWMath::Min( key_color.red, WWMath::Min( key_color.green, key_color.blue ) ) * FIELD_SATURATE;
		const Real peak = WWMath::Max( key_color.red, WWMath::Max( key_color.green, key_color.blue ) );
		const Real lift = peak > low ? peak / (peak - low) : 1.0f;
		draw.color.red = (key_color.red - low) * lift;
		draw.color.green = (key_color.green - low) * lift;
		draw.color.blue = (key_color.blue - low) * lift;

		// Radiation is the one warm field.  Its orange stained the ground brown and glowed at 0.7 of a
		// dim keyframe, which read as a scorch; it is lit to full strength instead and leaves the
		// ground under it alone.
		draw.glowing = draw.color.red >= draw.color.green && draw.color.red >= draw.color.blue;
		if (draw.glowing)
		{
			const Real full = WWMath::Max( draw.color.red, 1.0f / 255.0f );
			draw.color.red = 1.0f;
			draw.color.green /= full;
			draw.color.blue /= full;
			draw.batch.stained = FALSE;
		}
		draw.radius = state.radius;

		const Real spread = state.radius / size;
		const Int count = WWMath::Clamp_Int( (Int)ceilf( FIELD_COVER * spread * spread ), 1, FIELD_MAX_PUDDLES );

		// the same scatter every frame: a little generator seeded by the place
		UnsignedInt seed = (UnsignedInt)key.x * 73856093u ^ (UnsignedInt)key.y * 19349663u ^ 0x9E3779B9u;
		draw.seed = seed;
		draw.firstPuddle = (Int)s_fieldPuddles.size();
		draw.puddleCount = count;
		for (Int i = 0; i < count; ++i)
		{
			Real u[ 4 ];
			for (Int k = 0; k < 4; ++k)
			{
				seed = seed * 1664525u + 1013904223u;
				u[ k ] = (Real)(seed >> 8) * (1.0f / 16777216.0f);
			}
			const Real r = count == 1 ? 0.0f : state.radius * sqrtf( u[ 0 ] );
			const Real a = u[ 1 ] * 2.0f * PI;
			FieldPuddle puddle;
			// its own beat, from a second generator so the scatter stays where it was
			UnsignedInt h = seed * 2654435761u;
			Real w[ 3 ];
			for (Int k = 0; k < 3; ++k)
			{
				h = h * 1664525u + 1013904223u;
				w[ k ] = (Real)(h >> 8) * (1.0f / 16777216.0f);
			}
			const Real phase = w[ 0 ] * 2.0f * PI;
			const Real cycle = 2.0f * PI * seconds / (FIELD_PULSE_PERIOD * (0.6f + 0.8f * w[ 1 ]));
			const Real pulse = 0.5f + 0.5f * WWMath::Sin( cycle + phase );
			puddle.x = state.centre.x + r * WWMath::Cos( a );
			puddle.y = state.centre.y + r * WWMath::Sin( a );
			puddle.size = size * (1.0f + FIELD_BREATHE * WWMath::Sin( 0.7f * cycle + w[ 2 ] * 2.0f * PI ));
			puddle.angle = u[ 2 ] * 2.0f * PI;
			puddle.bright = (0.8f + 0.2f * u[ 3 ]) * (1.0f - FIELD_PULSE * pulse);
			puddle.fade = fade;
			puddle.overlap = 0.0f;
			s_fieldPuddles.push_back( puddle );
		}
		s_fieldDraws.push_back( draw );
	}

	// How many puddles cover each one's middle, over every field: four Scud fields on one spot and the
	// thick middle of each, added up, went past white.  Each puddle is dimmed by how far its cover
	// goes over FIELD_STACK, so the whole pool tops out at about that many puddles' worth.  A
	// neighbour counts at its own fade, so a field coming up or going out dims the others with it
	// rather than in one frame.
	//
	// A field's puddles lie inside the box of their own centres and reach no further past it than its
	// largest puddle, so two fields whose boxes stand further apart on an axis than their two largest
	// puddles together add nothing to each other and their pairs are not tried.  The rest still sum in
	// puddle order, so every overlap comes out as it did; the margin is wide enough that no pair left
	// out could have rounded to a t above zero.
	// ponytail: every pair of near fields, a few hundred puddles on the map at most; a grid when a
	// map holds more
	const Int fieldCount = (Int)s_fieldDraws.size();
	s_fieldBounds.resize( fieldCount );
	for (Int d = 0; d < fieldCount; ++d)
	{
		FieldBounds &b = s_fieldBounds[ d ];
		const FieldPuddle &first = s_fieldPuddles[ s_fieldDraws[ d ].firstPuddle ];
		b.minX = b.maxX = first.x;
		b.minY = b.maxY = first.y;
		b.maxSize = first.size;
		for (Int i = s_fieldDraws[ d ].firstPuddle + 1; i < s_fieldDraws[ d ].firstPuddle + s_fieldDraws[ d ].puddleCount; ++i)
		{
			const FieldPuddle &p = s_fieldPuddles[ i ];
			b.minX = WWMath::Min( b.minX, p.x );	b.maxX = WWMath::Max( b.maxX, p.x );
			b.minY = WWMath::Min( b.minY, p.y );	b.maxY = WWMath::Max( b.maxY, p.y );
			b.maxSize = WWMath::Max( b.maxSize, p.size );
		}
	}
	for (Int a = 0; a < fieldCount; ++a)
	{
		const FieldBounds &ba = s_fieldBounds[ a ];
		const Int aEnd = s_fieldDraws[ a ].firstPuddle + s_fieldDraws[ a ].puddleCount;
		for (Int i = s_fieldDraws[ a ].firstPuddle; i < aEnd; ++i)
		{
			FieldPuddle &p = s_fieldPuddles[ i ];
			p.overlap = 1.0f;
			for (Int f = 0; f < fieldCount; ++f)
			{
				const FieldBounds &bf = s_fieldBounds[ f ];
				const Real apart = (ba.maxSize + bf.maxSize) * 1.01f + 0.01f;
				if (bf.minX - ba.maxX > apart || ba.minX - bf.maxX > apart
						|| bf.minY - ba.maxY > apart || ba.minY - bf.maxY > apart)
					continue;
				const Int fEnd = s_fieldDraws[ f ].firstPuddle + s_fieldDraws[ f ].puddleCount;
				for (Int j = s_fieldDraws[ f ].firstPuddle; j < fEnd; ++j)
				{
					const FieldPuddle &q = s_fieldPuddles[ j ];
					const Real reach = p.size + q.size;
					const Real dx = p.x - q.x, dy = p.y - q.y;
					const Real t = 1.0f - (dx * dx + dy * dy) / (reach * reach);
					if (j != i && t > 0.0f)
						p.overlap += t * t * q.fade;
				}
			}
		}
	}

	/* (G276) Pools that look alike go down together, in one draw a pass: glows add up and stains take their shares of what is there, so
		 neither asks which came first.  With a pool of another kind among them the list's order stays, and only neighbours are joined. */
	static std::vector<Int> s_fieldOrder;
	const Bool joins = (TheDrawingAsBefore & DRAWING_AS_BEFORE_PLACED) == 0;
	Bool anyOrder = joins;
	s_fieldOrder.clear();
	for (Int d = 0; d < fieldCount; ++d)
		if (s_fieldDraws[ d ].visible)
		{
			s_fieldOrder.push_back( d );
			anyOrder = anyOrder && s_fieldDraws[ d ].additive;
		}
	if (anyOrder)
		std::stable_sort( s_fieldOrder.begin(), s_fieldOrder.end(), fieldLooksFirst );
	s_fieldPlaced = s_fieldRoom != NULL && s_fieldIndexRoom != NULL;
	const Int laidBefore = laid;
	for (;;)
	{
	laid = laidBefore;
	s_fieldVertices = 0;
	s_fieldIndices = 0;
	s_fieldChunks.clear();
	s_fieldBatches.clear();		// their textures are not fetched yet
	s_fieldGrids.clear();
	FieldChunk chunk = { 0, 0, 0, 0 };
	for (size_t o = 0; o < s_fieldOrder.size(); ++o)
	{
		FieldDraw &draw = s_fieldDraws[ s_fieldOrder[ o ] ];
		const FieldBatch &batch = draw.batch;
		if (o == 0 || !joins || !fieldsLookAlike( s_fieldDraws[ s_fieldOrder[ o - 1 ] ], draw ))
		{	// one that begins a batch
			FieldBatch begun = draw.batch;
			begun.firstChunk = (Int)s_fieldChunks.size();
			begun.chunkCount = 0;
			begun.texture = NULL;		// (G267) the main thread's to fetch (drawGroundFields)
			begun.textureName = draw.texture;
			s_fieldBatches.push_back( begun );
			chunk.firstVertex = (Int)s_fieldVertices;
			chunk.firstIndex = (Int)s_fieldIndices;
			chunk.vertexCount = 0;
			chunk.indexCount = 0;
		}
		for (Int i = draw.firstPuddle; i < draw.firstPuddle + draw.puddleCount; ++i)
		{
			const FieldPuddle &puddle = s_fieldPuddles[ i ];
			const Real stack = puddle.overlap > FIELD_STACK ? FIELD_STACK / puddle.overlap : 1.0f;
			const Real bright = (draw.glowing ? FIELD_GAIN : FIELD_GAIN_TOXIN) * draw.fade * puddle.bright * stack;
			const Real red = draw.color.red * bright, green = draw.color.green * bright, blue = draw.color.blue * bright;
			const unsigned glowColor = DX8Wrapper::Convert_Color_Clamp( Vector4( red, green, blue, 1.0f ) );
			unsigned stainColor = 0;
			const Real peak = WWMath::Max( red, WWMath::Max( green, blue ) );
			if (batch.stained && peak > 0.0f)
			{
				// once more by the fade, so the stain is gone with the glow and not after it
				const Real inv = 1.0f / peak;
				const Real k = peak * draw.fade;
				stainColor = DX8Wrapper::Convert_Color_Clamp( Vector4(
					k * (FIELD_STAIN_DARKEN + FIELD_STAIN_TINT * (1.0f - red * inv)),
					k * (FIELD_STAIN_DARKEN + FIELD_STAIN_TINT * (1.0f - green * inv)),
					k * (FIELD_STAIN_DARKEN + FIELD_STAIN_TINT * (1.0f - blue * inv)),
					1.0f ) );
			}
			addFieldPuddle( chunk, puddle.x, puddle.y, draw.centre.z, draw.onGround, puddle.size, puddle.angle,
				glowColor, stainColor );
			++laid;
		}

		// Radiation bubbles: a few small light blobs that swell out of the pool and pop, each slot on
		// its own beat and somewhere new every time.  They take no part in the overlap above.
		if (draw.glowing)
		{
			const Int bubbles = WWMath::Clamp_Int( (Int)(draw.radius / FIELD_BUBBLE_SPACING), 1, FIELD_MAX_BUBBLES );
			for (Int b = 0; b < bubbles; ++b)
			{
				UnsignedInt h = draw.seed ^ ((UnsignedInt)b * 2246822519u);
				h = h * 1664525u + 1013904223u;
				const Real period = FIELD_BUBBLE_PERIOD * (0.7f + 0.6f * (Real)(h >> 8) * (1.0f / 16777216.0f));
				h = h * 1664525u + 1013904223u;
				const Real t = seconds / period + (Real)(h >> 8) * (1.0f / 16777216.0f);
				const Real round = floorf( t );
				const Real life = t - round;

				// where this round's bubble comes up
				UnsignedInt p = h ^ ((UnsignedInt)(Int)round * 3266489917u);
				p = p * 1664525u + 1013904223u;
				const Real r = draw.radius * 0.9f * sqrtf( (Real)(p >> 8) * (1.0f / 16777216.0f) );
				p = p * 1664525u + 1013904223u;
				const Real a = (Real)(p >> 8) * (1.0f / 16777216.0f) * 2.0f * PI;

				// up over most of its life, gone in the last fifth; lighter and yellower than the pool
				const Real swell = life < 0.8f ? life / 0.8f : (1.0f - life) / 0.2f;
				const Real bright = FIELD_BUBBLE_GAIN * draw.fade * swell;
				const unsigned bubbleColor = DX8Wrapper::Convert_Color_Clamp( Vector4( bright,
					bright * (0.5f + 0.5f * draw.color.green), bright * (0.3f + 0.7f * draw.color.blue), 1.0f ) );
				addFieldPuddle( chunk, draw.centre.x + r * WWMath::Cos( a ), draw.centre.y + r * WWMath::Sin( a ),
					draw.centre.z, draw.onGround, FIELD_BUBBLE_SIZE * (0.4f + 0.6f * life), a, bubbleColor, 0 );
				++laid;
			}
		}
		if (o + 1 == s_fieldOrder.size() || !joins || !fieldsLookAlike( draw, s_fieldDraws[ s_fieldOrder[ o + 1 ] ] ))
		{	// one that ends it
			s_fieldChunks.push_back( chunk );
			s_fieldBatches.back().chunkCount = (Int)s_fieldChunks.size() - s_fieldBatches.back().firstChunk;
		}
	}
	if (!s_fieldPlaced || (s_fieldVertices <= (size_t)s_fieldRoomVertices && s_fieldIndices <= 6 * (size_t)s_fieldRoomVertices))
		break;
	s_fieldPlaced = FALSE;		// more than the room holds: once more, cut for the copies
	}
	layFieldPuddles();		// (G197)
	return laid;
}

/* (G267) The pools laid beside the picture.  Late in a big match there are a hundred and more of them, and where their puddles stand,
	 how they dim each other and what ground lies under them was worked out by the main thread when it came to the smoke.  Nothing of it
	 needs what the picture draws before: the second hand begins with it when the scene begins, and the main thread finds it done.
	 The clouds that are not Classic's draw while they are collected: there it stays where it was. */
struct BegunFields
{
	Bool begun = FALSE;
	UnsignedInt task = 0;
	UnsignedInt picture = 0;
	AABoxClass view;
	CameraClass *camera = NULL;
	Int laid = 0;
};
static BegunFields s_begunFields;
UnsignedInt TheFieldsBegun = 0, TheFieldsTaken = 0;			///< for a test run's log

static void collectFieldsTask( void * )
{
	s_begunFields.laid = collectGroundFields( s_begunFields.view, *s_begunFields.camera );
}

/// what the task works on is the main thread's again
static void dropBegunFields( void )
{
	if (!s_begunFields.begun)
		return;
	SideJobs::waitFor( s_begunFields.task );
	s_begunFields.begun = FALSE;
	closeFieldRoom();		// (G276) written; nothing of it is drawn before
}

static Bool takeBegunFields( const AABoxClass &view, Int &laid )
{
	if (!s_begunFields.begun)
		return FALSE;
	dropBegunFields();
	if (s_begunFields.picture != WW3D::Get_Frame_Count() || !(s_begunFields.view.Center == view.Center) || !(s_begunFields.view.Extent == view.Extent))
		return FALSE;
	laid = s_begunFields.laid;
	++TheFieldsTaken;
	return TRUE;
}

void W3DParticleSystemManager::beginFields( RenderInfoClass &rinfo )
{
	dropBegunFields();
	if (!SideJobs::isReady() || s_fieldStates.empty() || s_fieldCloudsSupported || TheTerrainRenderObject == NULL || TheTerrainRenderObject->getMap() == NULL
			|| (TheDrawingAsBefore & DRAWING_AS_BEFORE_BESIDE) != 0)
		return;
	TheTerrainRenderObject->getMaximumVisibleBox( rinfo.Camera.Get_Frustum(), &s_begunFields.view, TRUE );
	s_begunFields.camera = &rinfo.Camera;
	s_begunFields.picture = WW3D::Get_Frame_Count();
	s_begunFields.begun = TRUE;
	openFieldRoom();		// (G276)
	++TheFieldsBegun;
	s_begunFields.task = SideJobs::start( collectFieldsTask, NULL, SideJobs::THIRD_HAND, "pools" );
}

/** Draws every field the frame collected: all their stains, then all their glows. */
static void drawGroundFields( void )
{
	if (s_fieldBatches.empty())
		return;
	for (size_t b = 0; b < s_fieldBatches.size(); ++b)
		s_fieldBatches[ b ].texture = W3DDisplay::m_assetManager->Get_Texture( s_fieldBatches[ b ].textureName.str() );

	VertexMaterialClass *material = VertexMaterialClass::Get_Preset( VertexMaterialClass::PRELIT_DIFFUSE );
	Matrix4x4 identity( true );
	DX8Wrapper::Set_Transform( D3DTS_WORLD, identity );
	DX8Wrapper::Set_Material( material );
	REF_PTR_RELEASE( material );

	for (Int pass = 0; pass < 2; ++pass)
	{
		const Bool stainPass = pass == 0;
		for (size_t b = 0; b < s_fieldBatches.size(); ++b)
		{
			const FieldBatch &batch = s_fieldBatches[ b ];
			if (stainPass && !batch.stained)
				continue;
			DX8Wrapper::Set_Texture( 0, batch.texture );
			if (s_fieldPlaced)
			{	// (G276) they lie in the card's memory already
				DX8Wrapper::Set_Shader( stainPass ? batch.stain : batch.glow );
				DX8Wrapper::Apply_Render_State_Changes();
				Direct3D11_Mirror_Indices( s_fieldIndexTwin );
				Direct3D11_Mirror_Stream_Source( s_fieldVertexTwin, sizeof( VertexFormatXYZNDUV2 ), 0 );
				DX8Wrapper::Set_Vertex_Format( DX8_FVF_XYZNDUV2 );
				if (DX8Wrapper::_Is_Triangle_Draw_Enabled())
					for (Int k = batch.firstChunk; k < batch.firstChunk + batch.chunkCount; ++k)
						Direct3D11_Draw_Indexed_Triangles( s_fieldChunks[ k ].indexCount, s_fieldChunks[ k ].firstIndex,
							s_fieldChunks[ k ].firstVertex + (stainPass ? s_fieldRoomVertices : 0) );
				continue;
			}
			for (Int k = batch.firstChunk; k < batch.firstChunk + batch.chunkCount; ++k)
			{
				const FieldChunk &fc = s_fieldChunks[ k ];
				DynamicIBAccessClass ibAccess( BUFFER_TYPE_DYNAMIC_DX8, (unsigned short)fc.indexCount );
				{
					DynamicIBAccessClass::WriteLockClass lock( &ibAccess );
					memcpy( lock.Get_Index_Array(), &s_fieldIndex[ fc.firstIndex ], fc.indexCount * sizeof( unsigned short ) );
				}
				DX8Wrapper::Set_Index_Buffer( ibAccess, 0 );
				if (stainPass)
					drawFieldPass( fc, s_fieldStain, batch.stain );
				else
					drawFieldPass( fc, s_fieldGlow, batch.glow );
			}
		}
	}

	if (s_fieldPlaced)
	{	// whoever draws next sets buffers of its own
		DX8Wrapper::Set_Vertex_Buffer( (const VertexBufferClass *)NULL );
		DX8Wrapper::Set_Index_Buffer( (const IndexBufferClass *)NULL, 0 );
	}
	{	// (G276) now and then, how much of it there was
		static UnsignedInt s_told = 0;
		const UnsignedInt picture = WW3D::Get_Frame_Count();
		if (s_told == 0 || picture - s_told >= 1200)
		{
			s_told = picture;
			DEBUG_LOG(( "GROUND FIELDS: %d puddles' corners %d, indices %d, in %d batches and %d chunks, %s\n", (Int)s_fieldDraws.size(), (Int)s_fieldVertices,
				(Int)s_fieldIndices, (Int)s_fieldBatches.size(), (Int)s_fieldChunks.size(), s_fieldPlaced ? "written in place" : "copied" ));
		}
	}

	for (size_t b = 0; b < s_fieldBatches.size(); ++b)
		s_fieldBatches[ b ].texture->Release_Ref();	// the draw state holds its own reference to the last one
	s_fieldBatches.clear();
}

W3DParticleSystemManager::W3DParticleSystemManager()
{
	m_pointGroup = NULL;
	m_streakLine = NULL;
	m_posBuffer = NULL;
	m_RGBABuffer = NULL;
	m_sizeBuffer = NULL;
	m_angleBuffer = NULL;
	m_frameBuffer = NULL;
	m_readyToRender = false;

	m_onScreenParticleCount = 0;

	m_frameViewValid = FALSE;
	m_sunMapCastersValid = FALSE;
	m_frameViewLogicFrame = 0;
	m_frameViewFrame = 0;
	m_frameViewParticles = 0;
	m_frameViewSystems = 0;
	m_frameViewNextID = INVALID_PARTICLE_SYSTEM_ID;

	// asked again on the main thread at each map's load and each draw; this may run on the logic's
	m_gpuSupported = FALSE;
	m_gpuCapacity = 0;
	m_gpuRefused = FALSE;
	m_gpuWritten = 0;
	m_gpuTail = 0;
	m_gpuPendingFirst = 0;
	m_gpuLive = 0;
	m_gpuDrainedFrame = 0;
	m_gpuFadesDirty = FALSE;
	m_gpuDirtyFirst = 0;
	m_gpuDirtyEnd = 0;
	m_gpuLastSystem = NULL;
	m_gpuLastSlot = GPU_NO_SLOT;
	m_gpuSliceCursor = 0;
	m_gpuTexturesFullTold = FALSE;
	m_gpuSpawned = 0;
	m_gpuEvicted = 0;
	m_gpuLogFrame = 0;

	m_pointGroup = NEW PointGroupClass();
	//m_streakLine = NULL;
	m_streakLine = NEW StreakLineClass();
	
	m_posBuffer = NEW_REF( ShareBufferClass<Vector3>, (MAX_POINTS_PER_GROUP, "W3DParticleSystemManager::m_posBuffer") );
	m_RGBABuffer = NEW_REF( ShareBufferClass<Vector4>, (MAX_POINTS_PER_GROUP, "W3DParticleSystemManager::m_RGBABuffer") );
	m_sizeBuffer = NEW_REF( ShareBufferClass<float>, (MAX_POINTS_PER_GROUP, "W3DParticleSystemManager::m_sizeBuffer") );
	m_angleBuffer = NEW_REF( ShareBufferClass<uint8>, (MAX_POINTS_PER_GROUP, "W3DParticleSystemManager::m_angleBuffer") );
	m_frameBuffer = NEW_REF( ShareBufferClass<uint8>, (MAX_POINTS_PER_GROUP, "W3DParticleSystemManager::m_frameBuffer") );
}

W3DParticleSystemManager::~W3DParticleSystemManager()
{
	releaseCloudResources();
	clearFrameView();		// (G251) the textures' references
	delete m_pointGroup;

//	W3DDisplay::m_3DScene->Remove_Render_Object( m_streakLine );

	if (m_streakLine)
	{
		REF_PTR_RELEASE(m_streakLine);
	}

	REF_PTR_RELEASE(m_posBuffer);
	REF_PTR_RELEASE(m_RGBABuffer);
	REF_PTR_RELEASE(m_sizeBuffer);
	REF_PTR_RELEASE(m_angleBuffer);
	REF_PTR_RELEASE(m_frameBuffer);

	resetGpuParticles();		// the texture references it holds
}

/** A reset can be followed by an update on the same logic frame, so the fires' frame alone would
	* not tell the lights taken before it from the ones after. */
void W3DParticleSystemManager::reset()
{
	ParticleSystemManager::reset();
	s_fireLightsValid = FALSE;
	s_firelightCount = 0;
	dropBegunFills();
	m_frameViewValid = FALSE;	// its systems are gone
	clearFrameView();
	m_sunMapCasters.clear();
	invalidateGroundFields();	// the object IDs it holds belong to the game that ended
	resetGpuParticles();			// the client frame starts again, and every system is gone
}

void W3DParticleSystemManager::invalidateGroundFields(bool fadeIn)
{
	dropBegunFields();		// (G267)
	// The layers' fields and wakes belong to the game that ended; the programs the
	// layers share stay, so the next map's first hazard compiles nothing.
	releaseCloudLayers();
	// Ground draw buffers are rebuilt by the next collect/draw; their texture
	// references are already released at the end of each draw. Only this map
	// persists the footprint after an emitter is removed or changes appearance.
	s_fieldStates.clear();
	s_fieldSystemOwners.clear();
	s_fieldSkipNextFadeIn = !fadeIn;
}

void W3DParticleSystemManager::releaseCloudResources()
{
	SideJobs::wait();		// (G412) what is made beside a picture may be writing into the device's memory: a picture that broke off waits for none of it
	releaseCloudLayers();
	s_sharedCloud.reset();
	s_sharedCloudFailed = false;
	HazardCloud::ReleaseDevice();
	// Query the replacement device at the next sync point. The helper clears
	// keys before changing their ordering if support changed; unchanged support
	// retains field ages/owner bindings across a resize or device reset.
	s_fieldCloudCapabilityKnown = false;
}

/** Only for the device going: a mode change keeps the device, and with it the ring's particles,
	* where releaseCloudResources drops the clouds' screen sized targets. */
void W3DParticleSystemManager::releaseGpuResources()
{
	dropBegunFields();
	releaseFieldRoom();		// (G276)
	GpuParticles::ReleaseDevice();
}

/** LOGIC-THREAD.md phase 3.  A system's stealth fade asks its object's drawable, and a field asks for
	* its object, its life and the fog, so the frame view and the fields are taken here, before the
	* render; the render's own refreshFrameView finds the view still valid. */
void W3DParticleSystemManager::takeReadsForRender( void )
{
	dropBegunFields();		// (G267) a picture that ended before its smoke
	s_fieldRenderFrame = (Int)TheGameLogic->getFrame();
	refreshFrameView();
	updateGroundFields( m_fieldSystems );
}

/** (G101) refreshFrameView's walk, a system a slot: what the old walk asked of each system, on the job
	* pool.  Every call reads only (the drawable a stealth fade or the owner asks for included; inside the
	* window the drawable's look copies), and each item writes its own slots. */
enum { FRAME_FIELD = 1, FRAME_VIEW = 2, FRAME_FIRE = 4, FRAME_EXHAUST = 8 };
static const Int FRAME_VIEW_SLOTS_PER_CLAIM = 64;

struct FrameViewJob
{
	ParticleSystem **systems;
	UnsignedByte *flags;
	Real *fades;
	ObjectID *owners;
	UnsignedShort *looks;
	Int *counts;
	ShaderClass *shaders;
};

/** (G251) The list emptied, with the references on its textures. */
void W3DParticleSystemManager::clearFrameView( void )
{
	for (size_t v = 0; v < m_frameView.size(); ++v)
		REF_PTR_RELEASE( m_frameView[ v ].texture );
	m_frameView.clear();
	m_frameFires.clear();
	m_frameFireFades.clear();
	m_frameExhausts.clear();
	m_frameExhaustFades.clear();
	m_fieldSystems.clear();
}

void W3DParticleSystemManager::classifyForFrameView( Int index, void *context )
{
	FrameViewJob *job = (FrameViewJob *)context;
	ParticleSystem *sys = job->systems[ index ];
	UnsignedByte flags = 0;
	if (sys != NULL && !sys->isUsingDrawables())
	{
		const Bool field = isGroundField( sys );
		if (field)
			flags |= FRAME_FIELD;
		if (sys->getParticleCount() != 0)
		{
			const Real fade = sys->getStealthFade();
			if (fade > 0.0f)
			{
				flags |= FRAME_VIEW;
				job->fades[ index ] = fade;
#if ZH_MODERN_WATER
				ObjectID owner = INVALID_ID;
				if (sys->getAttachedDrawable() != INVALID_DRAWABLE_ID) {
					const Drawable *drawable = TheGameClient->findDrawableByID(sys->getAttachedDrawable());
					const Object *object = drawable ? drawable->getObject() : NULL;
					if (object) owner = object->getID();
				} else owner = sys->getAttachedObject();
				job->owners[ index ] = owner;
#endif
				// (G251) the ways doParticles sends a system, in its order: a smudge is no billboard to it, whatever else it is
				UnsignedShort look = 0;
				const Bool emissive = sys->getTemplate()->isEmissive();
				const Bool fireLook = sys->getTemplate()->isFireLook();
				const ParticleSystemInfo::ParticleShaderType shaderType = sys->getShaderType();
#if ZH_MODERN_WATER
				if (mayBeVesselFoam( sys, owner ))
					look |= LOOK_FOAM;
#endif
				if (*((UnsignedInt *)sys->getParticleTypeName().str()) == 0x44554D53)
					look |= LOOK_SMUDGE;
				else if (!sys->isUsingStreak() && sys->shouldBillboard() && sys->getVolumeParticleDepth() <= 1
						&& particlePresetShader( shaderType, &job->shaders[ index ] ))
					look |= LOOK_BILLBOARD;
				if (field)
					look |= LOOK_FIELD;
				if (shaderType == ParticleSystemInfo::ALPHA && !emissive)
					look |= LOOK_SMOKE;
				if (shaderType == ParticleSystemInfo::ADDITIVE || emissive)
					look |= LOOK_LIGHT;
				if (sys->getPriority() == AREA_EFFECT && sys->m_isGroundAligned != FALSE)
					look |= LOOK_COUNTED;
				if (fireLook)
					look |= LOOK_FIRE;
				if (emissive)
					look |= LOOK_EMISSIVE;
				if (sys->isAttachedToMine())
					look |= LOOK_HARD_EDGE;
				job->looks[ index ] = look;
				job->counts[ index ] = (Int)sys->getParticleCount();

				if (fireLook && (shaderType == ParticleSystemInfo::ADDITIVE || emissive))
					flags |= FRAME_FIRE;
				// A missile's flame: a weapon's ProjectileExhaust is created attached to the projectile object
				// (MissileAIUpdate, NeutronMissileUpdate) at WEAPON_TRAIL priority. The additive ones are the
				// flame (MissileExhaust, the Stinger's, the Raptor's); the smoke trails (Scud, Tomahawk, TOW)
				// blend, and laser flares are placed rather than attached to an object. hasRiddenObject stays
				// set once the missile has hit, so the trail's haze fades with it instead of going in a frame.
				else if (sys->getPriority() == WEAPON_TRAIL && shaderType == ParticleSystemInfo::ADDITIVE
						&& sys->hasRiddenObject())
					flags |= FRAME_EXHAUST;
			}
		}
	}
	job->flags[ index ] = flags;
}

/** The systems a pass draws from, walked again only when a particle update or anything else that
	* adds or takes away a system or a particle has run since the last walk.  A system with no
	* particles draws nothing and one the local player cannot see is skipped, so neither is kept.
	* Inside the window a new id means no walk: a system made there is filed when the window closes,
	* so the walk would find what the sync point found, by way of the objects the tick is deleting. */
void W3DParticleSystemManager::refreshFrameView( void )
{
	const UnsignedInt logicFrame = TheGameLogic->getFrame();
	if (m_frameViewValid && m_frameViewLogicFrame == logicFrame && m_frameViewFrame == m_lastLogicFrameUpdate
			&& m_frameViewParticles == m_particleCount && m_frameViewSystems == m_particleSystemCount
			&& (m_frameViewNextID == m_uniqueSystemID || LogicThread::isInsideWindow()))
		return;

	clearFrameView();
	// (G101) every system classified on the job pool, a slot each, then the lists built from the slots in
	// the list's order: the walk touches only the slots, and the job each system once
	const Int slots = (Int)m_systemArray.size();
	m_viewFlags.resize( slots );
	m_viewFades.resize( slots );
	m_viewOwners.resize( slots );
	m_viewLooks.resize( slots );
	m_viewCounts.resize( slots );
	m_viewShaders.resize( slots );
	if (slots > 0)
	{
		FrameViewJob job = { &m_systemArray[ 0 ], &m_viewFlags[ 0 ], &m_viewFades[ 0 ], &m_viewOwners[ 0 ],
			&m_viewLooks[ 0 ], &m_viewCounts[ 0 ], &m_viewShaders[ 0 ] };
		JobSystem::parallel_for( slots, FRAME_VIEW_SLOTS_PER_CLAIM, classifyForFrameView, &job );
	}
	for (Int i = 0; i < slots; ++i)
	{
		const UnsignedByte flags = m_viewFlags[ i ];
		if (flags == 0)
			continue;
		ParticleSystem *sys = m_systemArray[ i ];
		// a field is kept with no particles too: its system still says where the pool is
		if (flags & FRAME_FIELD)
			m_fieldSystems.push_back( sys );
		if ((flags & FRAME_VIEW) == 0)
			continue;
		SystemView view;
		view.system = sys;
		view.fade = m_viewFades[ i ];
#if ZH_MODERN_WATER
		view.owner = m_viewOwners[ i ];
#endif
		view.particles = m_viewCounts[ i ];
		view.texture = NULL;
		view.trims = NULL;
		view.trimsKnown = FALSE;
		view.shader = m_viewShaders[ i ];
		view.look = m_viewLooks[ i ];
		m_frameView.push_back( view );
		if (flags & FRAME_FIRE)
		{
			m_frameFires.push_back( sys );
			m_frameFireFades.push_back( view.fade );
		}
		else if (flags & FRAME_EXHAUST)
		{
			m_frameExhausts.push_back( sys );
			m_frameExhaustFades.push_back( view.fade );
		}
	}
	refreshGpuSystems();

	m_frameViewValid = TRUE;
	m_sunMapCastersValid = FALSE;
	m_frameViewLogicFrame = logicFrame;
	m_frameViewFrame = m_lastLogicFrameUpdate;
	m_frameViewParticles = m_particleCount;
	m_frameViewSystems = m_particleSystemCount;
	m_frameViewNextID = m_uniqueSystemID;
}

/** One smoke system's share of the walk getSunMapCasters hands the job pool: the room reserved for
	* its particles in the caster list, and how many of them its job kept. */
struct SunMapWalk
{
	ParticleSystem *	system;
	Real							fade;				///< its stealth fade: a stealthed thing's smoke shades only as much as it is drawn
	UnsignedInt				layers;			///< ParticleSystem::getVolumeParticleDepth
	Int								first;			///< its first slot in the caster list
	Int								capacity;		///< its particles
	Int								kept;				///< written by the job
};

struct SunMapWalkJob
{
	SunMapWalk *															walks;
	W3DParticleSystemManager::SunMapCaster *	casters;
};

/// systems a pool thread claims at once; most smoke systems are a handful of particles
static const Int SUN_MAP_WALKS_PER_CLAIM = 8;

static std::vector<SunMapWalk> s_sunMapWalks;	///< kept so the walk does not allocate

/** One system's particles into its own slots of the caster list.  Reads its particles and writes only
	* those slots and its own walk: no allocation, nothing another job touches. */
static void walkSunMapCasters( Int index, void *context )
{
	SunMapWalkJob *job = (SunMapWalkJob *)context;
	SunMapWalk &walk = job->walks[ index ];
	W3DParticleSystemManager::SunMapCaster *out = job->casters + walk.first;
	Int kept = 0;
	for (Particle *p = walk.system->getFirstParticle(); p && kept < walk.capacity; p = p->m_systemNext)
	{
		const Real opticalDepth = particleSunMapOpticalDepth( p->getAlpha() * walk.fade, walk.layers );
		if (opticalDepth <= 0.0f)
			continue;
		const Real radius = p->getSize() * 0.5f;		// the billboard's size is its full width
		if (radius <= 0.0f)
			continue;
		const Coord3D *pos = p->getPosition();
		out[ kept ].x = pos->x;
		out[ kept ].y = pos->y;
		out[ kept ].z = pos->z;
		out[ kept ].radius = radius;
		out[ kept ].opticalDepth = opticalDepth;
		out[ kept ].system = walk.system;
		++kept;
	}
	walk.kept = kept;
}

/** See W3DParticleSys.h.  A ground-aligned system is a decal already, fire is additive and casts
	* nothing, and the heat haze's texture names start with SMUD, as doParticles tests.  The particles
	* are walked on the job pool, each system into room reserved for it in list order, and the gaps
	* the faint ones leave are closed in the same order, so the list is the one a serial walk makes. */
const std::vector<W3DParticleSystemManager::SunMapCaster> &W3DParticleSystemManager::getSunMapCasters( void )
{
	refreshFrameView();
	if (m_sunMapCastersValid)
		return m_sunMapCasters;

	s_sunMapWalks.clear();
	Int reserved = 0;
	for (size_t v = 0; v < m_frameView.size(); ++v)
	{
		ParticleSystem *sys = m_frameView[ v ].system;
		if (sys->getShaderType() != ParticleSystemInfo::ALPHA || !sys->shouldBillboard()
				|| sys->isUsingStreak() || sys->isUsingSmudge() || sys->getTemplate()->isEmissive())
			continue;
		if (*((UnsignedInt *)sys->getParticleTypeName().str()) == 0x44554D53)
			continue;

		SunMapWalk walk;
		walk.system = sys;
		walk.fade = m_frameView[ v ].fade;
		walk.layers = sys->getVolumeParticleDepth();
		walk.first = reserved;
		walk.capacity = (Int)sys->getParticleCount();
		walk.kept = 0;
		reserved += walk.capacity;
		s_sunMapWalks.push_back( walk );
	}

	m_sunMapCasters.resize( (size_t)reserved );
	SunMapWalkJob job;
	job.walks = s_sunMapWalks.empty() ? NULL : &s_sunMapWalks[ 0 ];
	job.casters = m_sunMapCasters.empty() ? NULL : &m_sunMapCasters[ 0 ];
	JobSystem::parallel_for( (Int)s_sunMapWalks.size(), SUN_MAP_WALKS_PER_CLAIM, walkSunMapCasters, &job );

	size_t kept = 0;
	for (size_t w = 0; w < s_sunMapWalks.size(); ++w)
	{
		const SunMapWalk &walk = s_sunMapWalks[ w ];
		if (kept != (size_t)walk.first)
			std::copy( m_sunMapCasters.begin() + walk.first, m_sunMapCasters.begin() + walk.first + walk.kept,
				m_sunMapCasters.begin() + kept );
		kept += walk.kept;
	}
	m_sunMapCasters.resize( kept );

	m_sunMapCastersValid = TRUE;
	return m_sunMapCasters;
}

/**
 * Hack because DoParticles is called from Flush(), which is called
 * multiple times per frame.  We only want to render once.
 * @todo Clean up the flag/Flush hack.
 */
void W3DParticleSystemManager::queueParticleRender()
{
	m_readyToRender = true;
}

/**
 * Nasty hack to render particles last. Called directly by WW3D::Flush()
 */
/* (G339) A test run's (900024:1): the particles' pass in parts on the card's clock, under the names of passes that have next to nothing of
	 their own in the Classic picture: the smoke's depth is what comes before the particles, the trees are the pools on the ground, the
	 opaque ones the systems' walk; the pool's flush keeps the name. */
Bool TheParticlesInParts = FALSE;

void DoParticles( RenderInfoClass &rinfo )
{
#ifdef DEBUG_LOGGING
	static Bool s_asked = FALSE;
	if (!s_asked)
	{
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		s_asked = TRUE;
		TheParticlesInParts = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900024, NULL );
	}
#endif
	if (TheParticleSystemManager)
		TheParticleSystemManager->doParticles(rinfo);
}

static BillboardFillJob s_fillJob;			///< the picture's
static AABoxClass s_fillBox;						///< (G412) and the box it is for
static Bool s_fillLit = FALSE;					///< (G412) a smoke that takes the fires' light is in it
static Bool s_quadsHeld = FALSE;				///< (G412) a pool that was begun has the quads: their rooms are still held
/* (G313) The first half of doParticles - which systems are seen, their quads and points, on the job pool - done right after the ground is
	 drawn, when the main thread would wait for the second hand to finish the models' poses and the plan of their walk. */
struct BegunFills
{
	Bool begun;
	UnsignedInt task;									///< (G412) nought: they are there
	Bool pool, pieces;								///< (G412) a sorting pool is put together behind them, with the models' pieces in it
	UnsignedInt picture, resets, logicFrame, systems, particles;
	AABoxClass bbox;
	Matrix4x4 view;
};
static BegunFills s_begunFills;
UnsignedInt TheFillsBegun = 0, TheFillsTaken = 0;			///< for a test run's log
double TheQuadsWide = 0.0, TheQuadsSeen = 0.0;

/// the seen systems' quads and points for this view, each system's in its own room
void W3DParticleSystemManager::fillParticles( RenderInfoClass &rinfo, const AABoxClass &bbox )
{
	s_begunFills.pool = FALSE;
	prepareFills( rinfo, bbox );
	workFills();
}

void W3DParticleSystemManager::prepareFills( RenderInfoClass &rinfo, const AABoxClass &bbox )
{
	if (s_quadsHeld)
		insertQuads( TRUE );		// (G412) a picture that ended before its pool was drawn
	// Sorted billboards - most smoke, fire and dust - are written on the job pool.  With a hundred
	// thousand particles, walking them one system after another was a quarter of the frame.  Their
	// room in the sorting array is reserved here in list order, and the loop below inserts each one
	// into the sorting pool at its place in the same order, so the pool sees them as it always did.
	// Smudges, which draw on the client's random stream, streaks, volume particles, ground-aligned and
	// alpha-tested systems stay in that loop as they were.  Both loops walk the frame view, which
	// leaves out what neither would draw: drawable systems, empty ones and ones the player cannot see.
	refreshFrameView();
	m_billboardFills.clear();
	m_pointFills.clear();
	Int pointsWanted = 0;
	const Bool trimmed = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_TRIMMED) == 0 && !ShaderClass::Is_Backface_Culling_Inverted();		// (G332) not in a water's mirror
	const Bool pointsOnPool = (TheDrawingAsBefore & DRAWING_AS_BEFORE_POINTS) == 0;		// (G294)
	Bool smokeDrawn = FALSE;
	for (size_t v = 0; v < m_frameView.size(); ++v)
	{
		SystemView &view = m_frameView[ v ];		// (G251) the list alone: a system is asked nothing here
		if (view.look & LOOK_SMOKE)
			smokeDrawn = TRUE;
#if ZH_MODERN_WATER
		if ((view.look & LOOK_FOAM) && replaceLegacyVesselFoam(view.system, view.owner))
			continue;
#endif
		if ((view.look & LOOK_BILLBOARD) == 0 || !PointGroupClass::Would_Sort_Billboards( view.shader ))
		{
			if (pointsOnPool && (view.look & (LOOK_SMUDGE | LOOK_FIELD)) == 0)
			{	// (G294)
				PointFill points;
				points.system = view.system;
				points.fade = view.fade;
				points.first = pointsWanted;
				points.capacity = (view.particles < (Int)MAX_POINTS_PER_GROUP) ? view.particles : (Int)MAX_POINTS_PER_GROUP;
				points.drawn = 0;
				points.pastLimit = 0;
				pointsWanted += points.capacity;
				m_pointFills.push_back( points );
			}
			continue;
		}

		BillboardFill fill;
		fill.shader = view.shader;
		fill.fade = view.fade;
		fill.system = view.system;
		fill.capacity = (view.particles < (Int)MAX_POINTS_PER_GROUP) ? view.particles : (Int)MAX_POINTS_PER_GROUP;
		fill.fieldIncrement = (view.look & LOOK_COUNTED) ? 1 : 0;
		fill.drawn = 0;
		fill.pastLimit = 0;
		fill.glow = FALSE;
		fill.fire = (view.look & LOOK_FIRE) != 0;
		fill.hardEdge = (view.look & LOOK_HARD_EDGE) != 0;
		fill.emissive = (view.look & LOOK_EMISSIVE) != 0;
		if (view.texture == NULL)
			view.texture = W3DDisplay::m_assetManager->Get_Texture( view.system->getParticleTypeName().str() );
		fill.texture = view.texture;		// the list's reference: no walk of this pass makes a new list
		if (trimmed && !fill.fire && !view.trimsKnown)
		{	// (G412) asked once for as long as the list stands
			view.trims = trimsOf( fill.texture, fill.shader );
			view.trimsKnown = fill.texture == NULL || fill.texture->Is_Initialized();
		}
		fill.trims = trimmed && !fill.fire ? view.trims : NULL;		// (G332)
		fill.wide = fill.seen = 0.0f;
		PointGroupClass::Reserve_Sorted_Billboards( fill.capacity, &fill.range );
		m_billboardFills.push_back( fill );
	}

	/* (G300, 2026-12-22) The particles took a step a tick and stood there until the next: smoke, sparks and debris moved thirty times a
		 second between models that moved in every picture.  They are shown on the way of their last step now, at the moment the models
		 are shown at (TheSmoothMotionAlpha), one tick on for a step that is owed (W3DDisplay's particlesStepNow). */
	Real particlesBack = 0.0f;
	if (TheSmoothMotionActive && (TheDrawingAsBefore & DRAWING_AS_BEFORE_PUFFS) == 0)
	{
		const Int owed = (Int)( TheGameLogic->getFrame() - m_lastLogicFrameUpdate );
		if (owed == 0 || owed == 1)
			particlesBack = WWMath::Clamp( 1.0f - TheSmoothMotionAlpha - (Real)owed, -0.5f, 2.0f );
	}

	BillboardFillJob &fillJob = s_fillJob;
	fillJob.back = particlesBack;
	{	// (G332)
		Matrix4x4 projection;
		rinfo.Camera.Get_D3D_Projection_Matrix( &projection );
		fillJob.pixelsAtOne = trimmed ? (Real)fabs( projection[ 0 ][ 0 ] ) * 0.5f * TheDisplay->getWidth()
			* (Direct3D11_Present_Is_Enabled() ? Direct3D11_Render_Scale() / 100.0f : 1.0f) : 0.0f;
	}
	fillJob.fills = m_billboardFills.empty() ? NULL : &m_billboardFills[ 0 ];
	DX8Wrapper::Get_Transform( D3DTS_VIEW, fillJob.view );
	fillJob.centerX = bbox.Center.X;
	fillJob.centerY = bbox.Center.Y;
	fillJob.centerZ = bbox.Center.Z;
	fillJob.extentX = bbox.Extent.X;
	fillJob.extentY = bbox.Extent.Y;
	fillJob.extentZ = bbox.Extent.Z;
	fillJob.lightCount = 0;
	s_fillBox = bbox;
	s_fillLit = smokeDrawn;
	// A reflecting water's mirror comes here first with its own, smaller box; the picks are the frame's.
	if (!ShaderClass::Is_Backface_Culling_Inverted())
	{
		s_firelightCount = 0;
		if (TheGlobalData->m_firelight && Direct3D11_Lights_Per_Pixel())
			gatherFirelights( bbox, m_lastLogicFrameUpdate, m_frameFires, m_frameFireFades );
		if (TheGlobalData->m_heatHaze && !TheGlobalData->m_classicGraphics && Direct3D11_Present_Is_Enabled())
			gatherHeatHaze( rinfo.Camera, m_frameFires, m_frameFireFades, m_frameExhausts, m_frameExhaustFades );
	}
	fillJob.glowAfterShade = Direct3D11_Present_Is_Enabled();
#if defined(__linux__)
	fillJob.glowAfterShade = fillJob.glowAfterShade
		|| SunShadow::OwnsSceneShadows(DX8Wrapper::_Get_D3D_Device());
#endif
	if ((Int)m_points.places.size() < pointsWanted)		// (G294)
	{
		m_points.places.resize( pointsWanted );
		m_points.colors.resize( pointsWanted );
		m_points.sizes.resize( pointsWanted );
		m_points.angles.resize( pointsWanted );
		m_points.frames.resize( pointsWanted );
		m_points.personalities.resize( pointsWanted );
	}
	fillJob.pointFills = m_pointFills.empty() ? NULL : &m_pointFills[ 0 ];
	fillJob.points = &m_points;
	fillJob.billboards = (Int)m_billboardFills.size();
}

/** (G412) The rest of it, which no thread but the one that has it may be about: the fires' light, the quads and the points on that thread's
	* helpers, and the sorting pool behind them when there is room open for it.  It reads what the list names, as prepareFills left it. */
void W3DParticleSystemManager::workFills( void )
{
	BillboardFillJob &fillJob = s_fillJob;
	const AABoxClass &bbox = s_fillBox;
	// Only a CPU drawn smoke system takes a light (pickSmokeLights); with none, the walk over every
	// fire, a GPU one's samples aged in closed form, is a third of a frame thrown away.  (G251) smokeDrawn is
	// the first walk's.
	if (TheGlobalData->m_smokeFireLighting && s_fillLit)
	{
		// Between two particle updates nothing moves a particle; a system made in between has none
		// yet, and the counts catch a load or anything else that adds or takes some away.
		if (!s_fireLightsValid || s_fireLightsFrame != m_lastLogicFrameUpdate
				|| s_fireLightsParticles != m_particleCount || s_fireLightsSystems != m_particleSystemCount)
		{
			s_fireLights.clear();
			// a hidden fire lights nothing, an own stealthed one only as much as it shows; (G251) each into its own slot
			// on the job pool, and the lit ones filed in the list's order
			s_cpuFireLights.clear();
			for (size_t v = 0; v < m_frameView.size(); ++v)
				if (m_frameView[ v ].look & LOOK_LIGHT)
				{
					CpuFireLight item;
					item.system = m_frameView[ v ].system;
					item.fade = m_frameView[ v ].fade;
					item.lit = FALSE;
					s_cpuFireLights.push_back( item );
				}
			if (!s_cpuFireLights.empty())
				JobSystem::parallel_for( (Int)s_cpuFireLights.size(), CPU_FIRE_LIGHTS_PER_CLAIM, gatherFireLight, &s_cpuFireLights[ 0 ] );
			for (size_t c = 0; c < s_cpuFireLights.size(); ++c)
				if (s_cpuFireLights[ c ].lit)
					s_fireLights.push_back( s_cpuFireLights[ c ].light );
			s_gpuFireLights.resize( m_gpuFireSystems.size() );
			for (size_t g = 0; g < m_gpuFireSystems.size(); ++g)
			{
				const GpuFireSystem &fire = m_gpuFireSystems[ g ];
				GpuFireLight &item = s_gpuFireLights[ g ];
				item.system = fire.system;
				item.fade = fire.fade;
				item.slot = fire.slot;
				item.entry = &m_gpuEntries[ fire.slot ];
			}
			if (!s_gpuFireLights.empty())
				JobSystem::parallel_for( (Int)s_gpuFireLights.size(), GPU_FIRE_LIGHTS_PER_CLAIM, gatherGpuFireLight, &s_gpuFireLights[ 0 ] );
			for (size_t g = 0; g < s_gpuFireLights.size(); ++g)
				if (s_gpuFireLights[ g ].lit)
					s_fireLights.push_back( s_gpuFireLights[ g ].light );
			s_fireLightsValid = TRUE;
			s_fireLightsFrame = m_lastLogicFrameUpdate;
			s_fireLightsParticles = m_particleCount;
			s_fireLightsSystems = m_particleSystemCount;
		}
		fillJob.lightCount = gatherSmokeLights( fillJob.lights, bbox );
	}
	JobSystem::parallel_for( (Int)(m_billboardFills.size() + m_pointFills.size()), BILLBOARD_FILLS_PER_CLAIM, fillBillboardsAndPoints, &fillJob );

	if (s_begunFills.pool)
	{
		static std::vector<SortingRendererClass::BegunQuads> s_systems;
		s_systems.resize( m_billboardFills.size() );
		for (size_t f = 0; f < m_billboardFills.size(); ++f)
		{
			const BillboardFill &fill = m_billboardFills[ f ];
			SortingRendererClass::BegunQuads &quads = s_systems[ f ];
			quads.Corners = fill.range.Vertices;
			quads.Quads = (unsigned)fill.drawn;
			quads.Texture = fill.texture;
			quads.Shader = PointGroupClass::Billboard_Shader( fill.shader, fill.texture != NULL ).Get_Bits();
			quads.Glow = fill.glow != FALSE;
		}
		SortingRendererClass::Build_Begun( s_systems.empty() ? NULL : &s_systems[ 0 ], (unsigned)s_systems.size(), s_begunFills.pieces != FALSE );
	}
}

static void fillsTask( void *context )
{
	((W3DParticleSystemManager *)context)->workFills();
}

/// the pool's quads the way they went before: a node a system, in the list's order.  drawn: they are on the screen already
void W3DParticleSystemManager::insertQuads( Bool drawn )
{
	s_quadsHeld = FALSE;
	for (size_t f = 0; f < m_billboardFills.size(); ++f)
	{
		BillboardFill &fill = m_billboardFills[ f ];
		if (drawn)
		{
			REF_PTR_RELEASE( fill.range.Array );
		}
		else
			PointGroupClass::Insert_Sorted_Billboards( &fill.range, fill.drawn, fill.texture, fill.shader, fill.glow != FALSE, fill.fire != FALSE,
				fill.emissive != FALSE, fill.hardEdge != FALSE );		// the draw state takes its own reference on the texture
	}
}

static void begunPoolDrawn( void )
{
	static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->insertQuads( TRUE );
}

static void begunPoolNotDrawn( void )
{
	static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->insertQuads( FALSE );
}

void W3DParticleSystemManager::beginFills( RenderInfoClass &rinfo )
{
	dropBegunFills();
	if (!Direct3D11_Present_Is_Enabled() || (TheDrawingAsBefore & DRAWING_AS_BEFORE_HANDS) != 0)
		return;
	TheTerrainRenderObject->getMaximumVisibleBox( rinfo.Camera.Get_Frustum(), &s_begunFills.bbox, TRUE );
	fillParticles( rinfo, s_begunFills.bbox );
	noteBegunFills();
}

void W3DParticleSystemManager::beginFillsAside( RenderInfoClass &rinfo, Bool pieces )
{
	dropBegunFills();
	if (!Direct3D11_Present_Is_Enabled() || (TheDrawingAsBefore & DRAWING_AS_BEFORE_HANDS) != 0)
		return;
	TheTerrainRenderObject->getMaximumVisibleBox( rinfo.Camera.Get_Frustum(), &s_begunFills.bbox, TRUE );
	prepareFills( rinfo, s_begunFills.bbox );
	s_begunFills.pool = SortingRendererClass::Open_Begun( PointGroupClass::Peek_Point_Material() );
	s_begunFills.pieces = pieces;
	noteBegunFills();
	s_begunFills.task = SideJobs::start( fillsTask, this, SideJobs::SECOND_HAND, "quads" );
}

/// what they were made from
void W3DParticleSystemManager::noteBegunFills( void )
{
	s_begunFills.begun = TRUE;
	s_begunFills.task = 0;
	s_begunFills.picture = WW3D::Get_Frame_Count();
	s_begunFills.resets = DynamicVBAccessClass::_Get_Reset_Count();
	s_begunFills.logicFrame = m_frameViewFrame;
	s_begunFills.systems = m_particleSystemCount;
	s_begunFills.particles = m_particleCount;
	DX8Wrapper::Get_Transform( D3DTS_VIEW, s_begunFills.view );
	++TheFillsBegun;
}

/// TRUE: they are this view's, and all they were made from is as it was
static Bool fillsStand( const AABoxClass &bbox )
{
	Matrix4x4 view;
	DX8Wrapper::Get_Transform( D3DTS_VIEW, view );
	return s_begunFills.begun && s_begunFills.picture == WW3D::Get_Frame_Count() && s_begunFills.resets == DynamicVBAccessClass::_Get_Reset_Count()
		&& memcmp( &view, &s_begunFills.view, sizeof( view ) ) == 0 && bbox.Center == s_begunFills.bbox.Center && bbox.Extent == s_begunFills.bbox.Extent;
}

/// (G412)
static void waitForFills( void )
{
	if (s_begunFills.task != 0)
		SideJobs::waitFor( s_begunFills.task );
	s_begunFills.task = 0;
}

Bool W3DParticleSystemManager::takeBegunFills( const AABoxClass &bbox )
{
	waitForFills();
	if (!fillsStand( bbox ) || s_begunFills.logicFrame != m_frameViewFrame || s_begunFills.systems != m_particleSystemCount
			|| s_begunFills.particles != m_particleCount)
		return FALSE;
	s_begunFills.begun = FALSE;
	++TheFillsTaken;
	return TRUE;
}

void W3DParticleSystemManager::letGoOfPool( void )
{
	waitForFills();
	if (s_begunFills.pool)
		SortingRendererClass::Drop_Begun();
	s_begunFills.pool = FALSE;
}

/// what was begun is not drawn: its room in the sorting array is let go of
void W3DParticleSystemManager::dropBegunFills( void )
{
	letGoOfPool();
	if (!s_begunFills.begun)
		return;
	s_begunFills.begun = FALSE;
	for (size_t f = 0; f < m_billboardFills.size(); ++f)
		REF_PTR_RELEASE( m_billboardFills[ f ].range.Array );
	m_billboardFills.clear();
	m_pointFills.clear();
}

void W3DParticleSystemManager::doParticles(RenderInfoClass &rinfo)
{

	if (m_readyToRender == false)
		return;

	// external mechanism must tell us when it's OK to render again...
	m_readyToRender = false;

	//reset each frame
	/// @todo lorenzen sez: this should be debug only:
	m_onScreenParticleCount = 0;

	Int visibleSmudgeCount = 0;
	if (TheSmudgeManager)
		TheSmudgeManager->setSmudgeCountLastFrame(0);	//keep track of visible smudges

 	const FrustumClass & frustum = rinfo.Camera.Get_Frustum();
	AABoxClass bbox;

	//Get a bounding box around our visible universe.  Bounded by terrain and the sky
	//so much tighter fitting volume than what's actually visible.  This will cull
	//particles falling under the ground.

 	TheTerrainRenderObject->getMaximumVisibleBox(frustum, &bbox, TRUE);

	//@todo lorenzen sez: put these in registers for sure
	Real bcX = bbox.Center.X;
	Real bcY = bbox.Center.Y;
	Real bcZ = bbox.Center.Z;
	Real beX = bbox.Extent.X;
	Real beY = bbox.Extent.Y;
	Real beZ = bbox.Extent.Z;

	unsigned int personalities[MAX_POINTS_PER_GROUP];


	m_fieldParticleCount = 0;

	SmudgeSet *set=NULL;
	if (TheSmudgeManager)
		set=TheSmudgeManager->addSmudgeSet();	//global smudge set through which all smudges are rendered.

#ifdef DEBUG_LOGGING
	Int64 tFillStart, tFillEnd;
	tFillStart = Clock_Ticks();
#endif

	// their quads and points, put together already while the picture waited for its models (beginFills), or here
	if (!takeBegunFills( bbox ))
	{
		dropBegunFills();
		fillParticles( rinfo, bbox );
	}
	const BillboardFillJob &fillJob = s_fillJob;
	const Real particlesBack = fillJob.back;
	const Bool begunPool = s_begunFills.pool;		// (G412)
	s_begunFills.pool = FALSE;
	if (begunPool)
	{
		s_quadsHeld = TRUE;
		SortingRendererClass::Expect_Begun( begunPoolNotDrawn, begunPoolDrawn );
	}
	const Bool pointsOnPool = (TheDrawingAsBefore & DRAWING_AS_BEFORE_POINTS) == 0;		// (G294)

	{
		Int puddles = 0;
		if (!takeBegunFields( bbox, puddles ))		// (G267) laid beside the picture so far, or all of it here
		{
			if (!s_fieldStates.empty())
				openFieldRoom();		// (G276)
			puddles = collectGroundFields( bbox, rinfo.Camera );
			closeFieldRoom();
		}
		// counted as field particles on purpose: past MaxFieldParticleCount the field systems keep
		// one particle each, and that one is all the steady pool needs from them
		m_fieldParticleCount += puddles;
		m_onScreenParticleCount += puddles;
	}
	drawGroundFields();
	if (TheParticlesInParts)
		Direct3D11_Mark_Pass( DX11_PASS_TREES );

	size_t nextFill = 0;
	size_t nextPoints = 0;		// (G294)
#ifdef DEBUG_LOGGING
	{	// (G337) a test run's: where on the map the heat's smudges are, for a view with some in it
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		static UnsignedInt s_pictures = 0;
		if (++s_pictures % 300 == 200 && getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900023, NULL ))
			for (size_t v = 0; v < m_frameView.size(); ++v)
				if ((m_frameView[ v ].look & LOOK_SMUDGE) != 0 && m_frameView[ v ].system->getFirstParticle() != NULL)
				{
					const Coord3D *const at = m_frameView[ v ].system->getFirstParticle()->getPosition();
					DEBUG_LOG(( "SMUDGE at %.0f %.0f %.0f: %u of %s\n", at->x, at->y, at->z, m_frameView[ v ].system->getParticleCount(),
						m_frameView[ v ].system->getTemplate()->getName().str() ));
				}
	}
#endif
	for (size_t v = 0; v < m_frameView.size(); ++v)
	{
		const UnsignedShort look = m_frameView[ v ].look;
		ParticleSystem *sys = m_frameView[ v ].system;
		const Real fade = m_frameView[ v ].fade;

		// first, as a reserved system is never a smudge
		if (nextFill < m_billboardFills.size() && m_billboardFills[ nextFill ].system == sys)
		{
			BillboardFill &fill = m_billboardFills[ nextFill++ ];
			if (begunPool)
				SortingRendererClass::Pass_Begun();		// (G412)
			else
				PointGroupClass::Insert_Sorted_Billboards( &fill.range, fill.drawn, fill.texture, fill.shader, fill.glow != FALSE, fill.fire != FALSE,
					fill.emissive != FALSE, fill.hardEdge != FALSE );		// the draw state takes its own reference on the texture
			m_fieldParticleCount += fill.fieldIncrement * fill.drawn;
			m_onScreenParticleCount += fill.drawn;
#ifdef DEBUG_LOGGING
			TheParticlesPastGroupLimit += fill.pastLimit;
			TheQuadsWide += fill.wide;
			TheQuadsSeen += fill.seen;
#endif
			continue;
		}
#if ZH_MODERN_WATER
		if ((look & LOOK_FOAM) && replaceLegacyVesselFoam(sys, m_frameView[ v ].owner))
			continue;
#endif

		//temporary hack that checks if texture name starts with "SMUD" - if so, we can assume it's a smudge type
		if (look & LOOK_SMUDGE)
		{
			if (TheSmudgeManager && ((W3DSmudgeManager*)TheSmudgeManager)->getHardwareSupport() && TheGlobalData->m_useHeatEffects)
			{
				//set-up all the per-particle
				for (Particle *p = sys->getFirstParticle(); p; p = p->m_systemNext)
				{
					Coord3D shown;		// (G300)
					Real psize;
					p->getShownPlace( particlesBack, shown, psize );
					const Coord3D *const pos = &shown;

					//Cull particle to edges of screen and terrain.
					if (WWMath::Fabs( pos->x - bcX ) > ( beX + psize ) )
						continue;

					if (WWMath::Fabs( pos->y - bcY ) > ( beY + psize ) )
						continue;

					if (WWMath::Fabs( pos->z - bcZ ) > ( beZ + psize ) )
						continue;

					Smudge *smudge = set->addSmudgeToSet();

					smudge->m_pos.Set( pos->x, pos->y, pos->z );
					// Same range on both axes. The vertical one was half the horizontal, which
					// nobody could see while the centre vertex was reading the horizontal offset
					// for both - now that it reads .Y, a heat smudge pulled twice as far sideways.
					smudge->m_offset.Set( GameClientRandomValueReal(-0.06f,0.06f), GameClientRandomValueReal(-0.06f,0.06f) );
					smudge->m_size = psize;
					smudge->m_opacity = p->getAlpha() * fade;
					visibleSmudgeCount++;
				}
			}
			continue;
		}

		if (look & LOOK_FIELD)
			continue;	// drawn above, every field at once

		/// @todo lorenzen sez: declare these outside the sys loop, and put some in registers
		// initialize them here still, of course
		// build W3D particle buffer
		Int count = 0;
		Vector3 *posArray = m_posBuffer->Get_Array();
		Real *sizeArray = m_sizeBuffer->Get_Array();
		Vector4 *RGBAArray = m_RGBABuffer->Get_Array();
		uint8 *angleArray = m_angleBuffer->Get_Array();
		uint8 *frameArray = m_frameBuffer->Get_Array();
		const UnsignedInt flipbookLog2 = sys->getTemplate()->getFlipbookGridLog2();
		Coord3D shown;		// (G300)
		const Coord3D *const pos = &shown;
		const RGBColor *color;
		Real psize;
		// the same answer for every particle of the system, so asked once rather than once a particle
		const UnsignedInt fieldParticleIncrement =
			( sys->getPriority() == AREA_EFFECT && sys->m_isGroundAligned != FALSE ) ? 1 : 0;
		SmokeLight lights[ SMOKE_LIGHTS_PER_SYSTEM ];
		// (G294) put together already, but for a system the first walk above took for something else
		while (nextPoints < m_pointFills.size() && m_pointFills[ nextPoints ].system != sys && pointsOnPool)
			++nextPoints;
		const Bool filled = pointsOnPool && nextPoints < m_pointFills.size();
		if (filled)
		{
			const PointFill &fill = m_pointFills[ nextPoints++ ];
			count = fill.drawn;
			m_fieldParticleCount += fieldParticleIncrement * count;
#ifdef DEBUG_LOGGING
			TheParticlesPastGroupLimit += fill.pastLimit;
#endif
			if (count > 0)
			{
				memcpy( (void *)posArray, &m_points.places[ fill.first ], count * sizeof( posArray[ 0 ] ) );
				memcpy( (void *)RGBAArray, &m_points.colors[ fill.first ], count * sizeof( RGBAArray[ 0 ] ) );
				memcpy( sizeArray, &m_points.sizes[ fill.first ], count * sizeof( sizeArray[ 0 ] ) );
				memcpy( angleArray, &m_points.angles[ fill.first ], count * sizeof( angleArray[ 0 ] ) );
				if (flipbookLog2)
					memcpy( frameArray, &m_points.frames[ fill.first ], count * sizeof( frameArray[ 0 ] ) );
				memcpy( personalities, &m_points.personalities[ fill.first ], count * sizeof( personalities[ 0 ] ) );
			}
		}
		const Int lightCount = filled ? 0 : pickSmokeLights( sys, fillJob.lights, fillJob.lightCount, lights );

		//set-up all the per-particle
		for (Particle *p = filled ? NULL : sys->getFirstParticle(); p; p = p->m_systemNext)
		{
			p->getShownPlace( particlesBack, shown, psize );

			//Cull particle to edges of screen and terrain.
			if (WWMath::Fabs(pos->x - bcX) > (beX + psize))
				continue;

			if (WWMath::Fabs(pos->y - bcY) > (beY + psize))
				continue;

			if (WWMath::Fabs(pos->z - bcZ) > (beZ + psize))
				continue;

			m_fieldParticleCount += fieldParticleIncrement;
			
			//@todo lorenzen sez: use pointer arithmetic for these arrays
			personalities[count] = p->getPersonality();
			
			posArray[count].X = pos->x;
			posArray[count].Y = pos->y;
			posArray[count].Z = pos->z;

			sizeArray[count] = psize;
			if (flipbookLog2)
				frameArray[count] = (uint8)p->getFlipbookFrame();

			color = p->getColor();
			RGBAArray[count].X = color->red;
			RGBAArray[count].Y = color->green;
			RGBAArray[count].Z = color->blue;
			RGBAArray[count].W = p->getAlpha();
			if (lightCount > 0)
				lightSmoke( pos, RGBAArray[count].W, lights, lightCount, RGBAArray[count].X, RGBAArray[count].Y, RGBAArray[count].Z );
			if (fade < 1.0f)
				stealthFadeParticle( sys->getShaderType(), fade, RGBAArray[count].X, RGBAArray[count].Y, RGBAArray[count].Z, RGBAArray[count].W );

			angleArray[count] = floatToByteAsMsvc( p->getAngle() * 255.0f / (2.0f * PI) );
			
			if (++count == MAX_POINTS_PER_GROUP)
			{
#ifdef DEBUG_LOGGING
				TheParticlesPastGroupLimit += sys->getParticleCount() - count;
#endif
				break;
			}
		}

		if ( count == 0 )
			continue;	//this system has no particles to render

		TextureClass *texture = W3DDisplay::m_assetManager->Get_Texture( sys->getParticleTypeName().str() );

		
		if ( m_streakLine && sys->isUsingStreak() && (count >= 2) ) 
		{
			m_streakLine->Reset_Line();

			m_streakLine->Set_Texture( texture );
			texture->Release_Ref();//release reference since it's held by streakline
			switch( sys->getShaderType() )
			{
				case ParticleSystemInfo::ADDITIVE:
					m_streakLine->Set_Shader( ShaderClass::_PresetAdditiveSpriteShader );
					break;
				case ParticleSystemInfo::ALPHA:
					m_streakLine->Set_Shader( ShaderClass::_PresetAlphaSpriteShader );
					break;
				case ParticleSystemInfo::ALPHA_TEST:
					m_streakLine->Set_Shader( ShaderClass::_PresetATestSpriteShader );
					break;
				case ParticleSystemInfo::MULTIPLY:
					m_streakLine->Set_Shader( ShaderClass::_PresetMultiplicativeSpriteShader );
					break;
			}
			
			//UPDATE THE STREAK'S ARRAYS
			m_streakLine->Set_LocsWidthsColors( 
				count,
				m_posBuffer->Get_Array(),
				m_sizeBuffer->Get_Array(),
				m_RGBABuffer->Get_Array(),
				&personalities[0]
				);

			//WWASSERT( m_streakLine->Get_Num_Points() == count );

			// This is the happy place for this!
			RGBAArray[0].X = 0;//eliminates the scissor edge on the trailing edge of the streak
			RGBAArray[0].Y = 0;
			RGBAArray[0].Z = 0;
			RGBAArray[0].W = 0;


			//RENDER STREAK!
			m_streakLine->Render( rinfo );
			
		}
		else 
		{

			WWASSERT( m_pointGroup );

			if ( m_pointGroup ) // this catches the particle and volumeparticle cases
			{
				// render all the systems' particles
				m_pointGroup->Set_Texture( texture );
				texture->Release_Ref();//release reference since it's held by pointGroup
				m_pointGroup->Set_Flag( PointGroupClass::TRANSFORM, true );	// transform to screen space

				switch( sys->getShaderType() )
				{
					case ParticleSystemInfo::ADDITIVE:
						m_pointGroup->Set_Shader( ShaderClass::_PresetAdditiveSpriteShader );
						break;
					case ParticleSystemInfo::ALPHA:
						m_pointGroup->Set_Shader( ShaderClass::_PresetAlphaSpriteShader );
						break;
					case ParticleSystemInfo::ALPHA_TEST:
						m_pointGroup->Set_Shader( ShaderClass::_PresetATestSpriteShader );
						break;
					case ParticleSystemInfo::MULTIPLY:
						m_pointGroup->Set_Shader( ShaderClass::_PresetMultiplicativeSpriteShader );
						break;
				}

				/// @todo Use both QUADS and TRIS for particles
				m_pointGroup->Set_Point_Mode( PointGroupClass::QUADS );
				// A flipbook's frames go in the frame array; every other system draws the whole card.
				m_pointGroup->Set_Arrays( m_posBuffer, m_RGBABuffer, NULL, m_sizeBuffer, m_angleBuffer,
					flipbookLog2 ? m_frameBuffer : NULL, count );
				m_pointGroup->Set_Frame_Row_Column_Count_Log2( (unsigned char)flipbookLog2 );
				m_pointGroup->Set_Billboard(sys->shouldBillboard());
				m_pointGroup->Set_Point_Frame( 0 );

				//RENDER IT!
				if( sys->getVolumeParticleDepth() > 1 )
				{
					m_pointGroup->RenderVolumeParticle( rinfo, sys->getVolumeParticleDepth() );
				}
				else
					m_pointGroup->Render( rinfo );
		
			}
		}


		/// @todo lorenzen sez: this should be debug only:
		//add particle count to total
		m_onScreenParticleCount += count;

	/*
		// draw the wind vector for this particle system on the screen
		UnsignedInt width = TheDisplay->getWidth();
		UnsignedInt height = TheDisplay->getHeight();
		Coord3D worldStart, worldEnd;
		ICoord2D pixelStart, pixelEnd;
		sys->getPosition( &worldStart );
		worldEnd.x = Cos( sys->getWindAngle() ) * 50.0f + worldStart.x;
		worldEnd.y = Sin( sys->getWindAngle() ) * 50.0f + worldStart.y;
		worldEnd.z = worldStart.z;
		TheTacticalView->worldToScreen( &worldStart, &pixelStart );
		TheTacticalView->worldToScreen( &worldEnd, &pixelEnd );
		Color colorStart = GameMakeColor( 255, 255, 255, 255 );
		Color colorEnd = GameMakeColor( 255, 128, 128, 255 );
		TheDisplay->drawLine( pixelStart.x, pixelStart.y, pixelEnd.x, pixelEnd.y, 1.0f, colorStart, colorEnd );
	*/


	}// next system

		/// @todo lorenzen sez: this should be debug only:
	TheParticleSystemManager->setOnScreenParticleCount(m_onScreenParticleCount);

#ifdef DEBUG_LOGGING
	tFillEnd = Clock_Ticks();
	{
		Int64 freq;
		freq = Clock_Ticks_Per_Second();
		if( freq > 0 )
			TheParticleFillMS += (Real)((double)(tFillEnd - tFillStart) * 1000.0 / (double)freq);
	}
#endif

	if (TheParticlesInParts)
		Direct3D11_Mark_Pass( DX11_PASS_OPAQUE );

	// The GPU particles' two passes, under the sorted billboards this loop put in the sorting pool,
	// which land over them when the pool flushes.
	drawGpuParticles( rinfo );

	//Draw any particles belonging to weather effects
	if (TheSnowManager)
		((W3DSnowManager *)TheSnowManager)->render(rinfo);

	//Now process screen smudges which are particles that distort the background behind them.
	if(TheSmudgeManager)
	{
		((W3DSmudgeManager *)TheSmudgeManager)->render(rinfo);
		TheSmudgeManager->reset();	//clear all the smudges after rendering since we fill again each frame.
		TheSmudgeManager->setSmudgeCountLastFrame(visibleSmudgeCount);
	}
}

//-------------------------------------------------------------------------------------------------
// The GPU particle path's bookkeeping (GPU-PARTICLES.md in the wrapper; GpuParticles.h is the device
// half).  A spawn is packed into a record at the ring's head and kept on the CPU only as the frame
// it is surely dead on, which is what the live range and the eviction count read, and counted by
// that frame for the log line's live count.  A system gets an entry slot at its first spawn and
// gives it back when it goes; the slot is not handed out again until the last record naming it has
// died.  Everything goes up to the device in drawGpuParticles: the frame's records in at most two
// pieces, the entries and fades that changed, and a few texture slices a frame.
//-------------------------------------------------------------------------------------------------

/// A particle texture's first picture, drawn into its slice: at most this many a frame.
static const UnsignedInt GPU_SLICES_DRAWN_A_FRAME = 4;
/// Slices looked at again a frame for a view that changed (a texture's background load finishing).
static const UnsignedInt GPU_SLICES_CHECKED_A_FRAME = 8;

/** Asked by every system's constructor, which may run on the logic thread, so it reads only what the
	* main thread cached and calls nothing on the device. */
Bool W3DParticleSystemManager::acceptsGpuParticles( void ) const
{
	return m_gpuSupported && !m_gpuRefused && TheGlobalData->getEffectiveGpuParticleCapacity() > 0
		&& !TheGlobalData->m_headless && !TheGlobalData->m_classicGraphics;
}

void W3DParticleSystemManager::markGpuSlotDirty( UnsignedInt slot )
{
	if (m_gpuDirtyFirst == m_gpuDirtyEnd)
	{
		m_gpuDirtyFirst = slot;
		m_gpuDirtyEnd = slot + 1;
		return;
	}
	if (slot < m_gpuDirtyFirst)
		m_gpuDirtyFirst = slot;
	if (slot + 1 > m_gpuDirtyEnd)
		m_gpuDirtyEnd = slot + 1;
}

/** The array slice of a particle texture, given one on its first use and queued for its picture.  A
	* reference is held on each texture until the match ends, so its slice stays its own.  GPU_NO_SLOT
	* once the array is full. */
UnsignedInt W3DParticleSystemManager::gpuTextureSlice( const AsciiString &name )
{
	TextureClass *texture = W3DDisplay::m_assetManager->Get_Texture( name.str() );
	std::map<TextureClass *, UnsignedInt>::const_iterator known = m_gpuTextureSlices.find( texture );
	if (known != m_gpuTextureSlices.end())
	{
		texture->Release_Ref();
		return known->second;
	}
	if (m_gpuTextures.size() == (size_t)GpuParticles::TEXTURE_SLICES)
	{
		if (!m_gpuTexturesFullTold)
			DEBUG_LOG(( "GPUPARTICLES: the texture array is full at %d slices; %s and every texture after it stays on the CPU\n",
				(Int)GpuParticles::TEXTURE_SLICES, name.str() ));
		m_gpuTexturesFullTold = TRUE;
		texture->Release_Ref();
		return GPU_NO_SLOT;
	}
	const UnsignedInt slice = (UnsignedInt)m_gpuTextures.size();
	m_gpuTextures.push_back( texture );
	m_gpuTextureSlices[ texture ] = slice;
	m_gpuSliceQueue.push_back( slice );
	return slice;
}

/** The entry slot of a system, given one at its first spawn: the longest released slot if its records
	* have all died, else a new one.  GPU_NO_SLOT when all SYSTEM_SLOTS are taken or the texture array
	* is full, and the CPU takes the spawn; the texture refusal is kept, the slot one asked again. */
UnsignedInt W3DParticleSystemManager::gpuSlotFor( ParticleSystem *system )
{
	if (system == m_gpuLastSystem)
		return m_gpuLastSlot;

	UnsignedInt slot = GPU_NO_SLOT;
	std::unordered_map<ParticleSystem *, UnsignedInt>::const_iterator known = m_gpuSlotOf.find( system );
	if (known != m_gpuSlotOf.end())
		slot = known->second;
	else
	{
		const UnsignedInt slice = gpuTextureSlice( system->getParticleTypeName() );
		if (slice == GPU_NO_SLOT)
		{
			m_gpuSlotOf[ system ] = GPU_NO_SLOT;
			return GPU_NO_SLOT;
		}
		// ponytail: only the front is looked at; a slot released later that comes free sooner waits its turn
		if (!m_gpuFreeSlots.empty() && m_gpuSlots[ m_gpuFreeSlots.front() ].reuseFrame <= getParticleFrame())
		{
			slot = m_gpuFreeSlots.front();
			m_gpuFreeSlots.pop_front();
		}
		else
		{
			if (m_gpuSlots.size() == (size_t)GpuParticles::SYSTEM_SLOTS)
				return GPU_NO_SLOT;
			slot = (UnsignedInt)m_gpuSlots.size();
			m_gpuSlots.resize( slot + 1 );
			m_gpuEntries.resize( slot + 1 );
			m_gpuFades.resize( slot + 1 );
		}

		GpuSlot &taken = m_gpuSlots[ slot ];
		taken.system = system;
		taken.slice = slice;
		taken.reuseFrame = 0;
		ParticleGpuSystemEntry &entry = m_gpuEntries[ slot ];
		particleGpuSystemEntryBuild( *system, &entry );
		// taken once a slot, so the Weather option switched in a match reaches the systems made after it
		const Coord3D drift = system->getDriftWithWeather();
		entry.m_drift[ 0 ] = drift.x;
		entry.m_drift[ 1 ] = drift.y;
		entry.m_textureSlice = slice;
		entry.m_flags = PARTICLE_GPU_ALIVE | ( system->isGpuGroundClamped() ? PARTICLE_GPU_GROUND_CLAMPED : 0u );
		// the fade is taken at the sync point (refreshGpuSystems), which runs before the next draw
		m_gpuFades[ slot ] = 1.0f;
		m_gpuFadesDirty = TRUE;
		markGpuSlotDirty( slot );
		m_gpuSlotOf[ system ] = slot;
	}

	m_gpuLastSystem = system;
	m_gpuLastSlot = slot;
	return slot;
}

/** The records that died since the last call off the live count.  The particle frame only goes up
	* (a reset clears the counts); a gap of a whole ring of frames with no call means no spawn in it
	* either, so everything counted has died. */
void W3DParticleSystemManager::drainGpuDeaths( UnsignedInt now )
{
	if (now <= m_gpuDrainedFrame)
		return;
	if (now - m_gpuDrainedFrame >= (UnsignedInt)GPU_DEATH_FRAMES)
	{
		std::fill( m_gpuDeathCounts.begin(), m_gpuDeathCounts.end(), 0u );
		m_gpuLive = 0;
		m_gpuDrainedFrame = now;
		return;
	}
	while (m_gpuDrainedFrame < now)
	{
		UnsignedInt &dying = m_gpuDeathCounts[ ++m_gpuDrainedFrame % GPU_DEATH_FRAMES ];
		m_gpuLive -= dying;
		dying = 0;
	}
}

Bool W3DParticleSystemManager::spawnGpuParticle( ParticleSystem *system, const ParticleInfo *info )
{
	// Classic can come on mid-match, after the system was made eligible; its spawns go to the CPU
	if (m_gpuRefused || TheGlobalData->m_classicGraphics)
		return FALSE;
	const UnsignedInt slot = gpuSlotFor( system );
	if (slot == GPU_NO_SLOT)
		return FALSE;

	// k = now - birth + smooth reaches the lifetime one update after a CPU twin's last
	const UnsignedInt now = getParticleFrame();
	drainGpuDeaths( now );
	UnsignedInt &death = m_gpuDeath[ (size_t)( m_gpuWritten % m_gpuCapacity ) ];
	if (death > now)
	{
		++m_gpuEvicted;
		--m_gpuDeathCounts[ death % GPU_DEATH_FRAMES ];
		--m_gpuLive;
	}
	// ponytail: the death count's ring is 65535 frames (18 minutes), so a longer life is cut to that
	// for the tail and the count; the compute pass still ages it by its own lifetime while it is drawn
	const UnsignedInt life = info->m_lifetime < (UnsignedInt)GPU_DEATH_FRAMES ? info->m_lifetime : (UnsignedInt)GPU_DEATH_FRAMES - 1;
	death = now + life;
	++m_gpuDeathCounts[ death % GPU_DEATH_FRAMES ];
	++m_gpuLive;

	// A window drawing nothing (minimised) still spawns; past two rings of records only the newest
	// ring could ever be drawn.
	if (m_gpuPending.size() == 2 * (size_t)m_gpuCapacity)
	{
		m_gpuPending.erase( m_gpuPending.begin(), m_gpuPending.begin() + m_gpuCapacity );
		m_gpuPendingFirst += m_gpuCapacity;
	}
	m_gpuPending.resize( m_gpuPending.size() + 1 );
	particleGpuSpawnPack( *info, now, slot, (UnsignedInt)( m_gpuWritten * 2654435761u ) >> 16, &m_gpuPending.back() );
	++m_gpuWritten;
	++m_gpuSpawned;
	return TRUE;
}

void W3DParticleSystemManager::releaseGpuSystem( ParticleSystem *system )
{
	std::unordered_map<ParticleSystem *, UnsignedInt>::iterator known = m_gpuSlotOf.find( system );
	if (known == m_gpuSlotOf.end())
		return;		// an eligible system that never spawned on the GPU
	const UnsignedInt slot = known->second;
	m_gpuSlotOf.erase( known );
	if (m_gpuLastSystem == system)
		m_gpuLastSystem = NULL;
	if (slot == GPU_NO_SLOT)
		return;		// refused for its texture, it never held one

	// its records stay in the ring until they die; until then the entry culls them, and the slot waits
	GpuSlot &freed = m_gpuSlots[ slot ];
	freed.system = NULL;
	freed.reuseFrame = system->getGpuLastDeathFrame() + 1;
	m_gpuEntries[ slot ].m_flags = 0;
	m_gpuFades[ slot ] = 0.0f;
	m_gpuFadesDirty = TRUE;
	markGpuSlotDirty( slot );
	m_gpuFreeSlots.push_back( slot );
}

/** With the frame view, at the sync point: each system's stealth fade, and the fires among them for
	* the smoke's light.  The entry is not built again here: gpuSlotFor builds it at the system's first
	* GPU spawn, and the only writers of the keys it reads (tintAllColors from the beacon and the signal
	* smoke, which also sets two keys of its own) run right after createParticleSystem, before any spawn;
	* a slave's merge works on a copy.  Rebuilding and comparing every entry every update cost 0.65 ms
	* at 3450 systems.
	* ponytail: a key changed on a system already spawning on the GPU is not seen; give
	* ParticleSystemInfo a key version and rebuild on a new one if anything ever does that. */
void W3DParticleSystemManager::refreshGpuSystems( void )
{
	m_gpuFireSystems.clear();
	for (UnsignedInt slot = 0; slot < (UnsignedInt)m_gpuSlots.size(); ++slot)
	{
		ParticleSystem *sys = m_gpuSlots[ slot ].system;
		if (sys == NULL)
			continue;
		const Real fade = sys->getStealthFade();
		const Real shown = fade > 0.0f ? fade : 0.0f;
		if (m_gpuFades[ slot ] != shown)
		{
			m_gpuFades[ slot ] = shown;
			m_gpuFadesDirty = TRUE;
		}
		if (fade > 0.0f && sys->getGpuSampleCount() != 0
				&& ( sys->getShaderType() == ParticleSystemInfo::ADDITIVE || sys->getTemplate()->isEmissive() ))
		{
			const GpuFireSystem fire = { sys, fade, slot };
			m_gpuFireSystems.push_back( fire );
		}
	}
}

/** At a map's load, after the base has loaded the particle textures: everything the device makes
	* for the GPU path is made here, so the match's first frames pay none of it. */
void W3DParticleSystemManager::preloadAssets( TimeOfDay timeOfDay )
{
	ParticleSystemManager::preloadAssets( timeOfDay );
	// a detail preset changed since the last match asks for another ring: made again here, between
	// matches, never in one, and a size the device refused before may be one it takes now
	if (m_gpuCapacity != 0 && TheGlobalData->getEffectiveGpuParticleCapacity() > 0 && gpuCapacityAsked() != m_gpuCapacity)
	{
		m_gpuCapacity = 0;
		m_gpuRefused = FALSE;
	}
	if (!prepareGpu())
		return;
	sendGpuGround();		// a new map: the old ground is not this one's

	// Every texture an eligible template names gets its slice and picture now, drawn in one go.
	// ponytail: the slices go in template order, so past TEXTURE_SLICES the textures left out are
	// whichever came last, not the least used; count spawns per texture if that ever bites.
	for (TemplateMap::const_iterator it = beginParticleSystemTemplate(); it != endParticleSystemTemplate(); ++it)
	{
		const ParticleSystemTemplate *tmplate = it->second;
		if (tmplate->isGpuEligible() && !tmplate->getParticleTypeName().isEmpty()
				&& gpuTextureSlice( tmplate->getParticleTypeName() ) == GPU_NO_SLOT)
			break;
	}
	while (!m_gpuSliceQueue.empty())
	{
		const UnsignedInt slice = m_gpuSliceQueue.front();
		m_gpuSliceQueue.pop_front();
		m_gpuTextures[ slice ]->Init();
		GpuParticles::Set_Slice_Texture( slice, m_gpuTextures[ slice ]->Peek_D3D_Base_Texture() );
	}
	GpuParticles::Evaluate( 0, 0, getParticleFrame(), 0.0f );		// draws the slices asked; ages nothing
	DEBUG_LOG(( "GPUPARTICLES: %u texture slices drawn at load\n", (UnsignedInt)m_gpuTextures.size() ));
}

/** On the main thread, at a map's load and at each draw.  A device made again (a reset, a new
	* capacity) holds nothing of what went up before: those records are lost, and every entry, fade,
	* slice and the ground go up again. */
Bool W3DParticleSystemManager::prepareGpu( void )
{
	m_gpuSupported = GpuParticles::Supported();
	if (!m_gpuSupported || m_gpuRefused || TheGlobalData->getEffectiveGpuParticleCapacity() <= 0)
		return FALSE;
	if (m_gpuCapacity == 0)
	{
		m_gpuCapacity = gpuCapacityAsked();
		m_gpuDeath.assign( m_gpuCapacity, 0 );
		m_gpuDeathCounts.assign( GPU_DEATH_FRAMES, 0 );
	}

	bool fresh = false;
	if (!GpuParticles::Prepare( m_gpuCapacity, &fresh ))
	{
		m_gpuRefused = TRUE;
		m_gpuPending.clear();
		m_gpuPendingFirst = m_gpuWritten;
		m_gpuTail = m_gpuWritten;
		return FALSE;
	}
	if (fresh)
	{
		if (m_gpuTail < m_gpuPendingFirst)
			m_gpuTail = m_gpuPendingFirst;
		m_gpuDirtyFirst = 0;
		m_gpuDirtyEnd = (UnsignedInt)m_gpuSlots.size();
		m_gpuFadesDirty = TRUE;
		m_gpuSliceQueue.clear();
		for (UnsignedInt slice = 0; slice < (UnsignedInt)m_gpuTextures.size(); ++slice)
			m_gpuSliceQueue.push_back( slice );
		sendGpuGround();
	}
	return TRUE;
}

/** The drawn terrain's heights (BaseHeightMapRenderObjClass::getDrawHeight's map) for the systems
	* that rest on it, one texel a height map vertex so the device's bilinear read lands on the vertices
	* as the CPU's does.
	* ponytail: taken once a map and at a device's reset, so a crater dug in the match is not in it;
	* send it again from the terrain's own change if a resting particle is seen floating over one. */
void W3DParticleSystemManager::sendGpuGround( void )
{
	WorldHeightMap *map = TheTerrainRenderObject->getMap();
	if (map == NULL)
		return;		// no map loaded: a menu drawn with no shell map
	const UnsignedInt width = (UnsignedInt)map->getXExtent();
	const UnsignedInt height = (UnsignedInt)map->getYExtent();
	const HeightSampleType *data = map->getDataPtr();
	std::vector<float> heights( (size_t)width * height );
	for (size_t i = 0; i < heights.size(); ++i)
		heights[ i ] = data[ i ] * MAP_HEIGHT_SCALE;
	// vertex i is at world (i - border) * MAP_XY_FACTOR, its texel's centre at (i + 0.5) / extent
	const Real border = (Real)map->getBorderSizeInline();
	const float mapping[ 4 ] = { 1.0f / ( MAP_XY_FACTOR * width ), 1.0f / ( MAP_XY_FACTOR * height ),
		( border + 0.5f ) / width, ( border + 0.5f ) / height };
	GpuParticles::Set_Ground( &heights[ 0 ], width, height, mapping );
}

/** A few queued slices' first pictures a frame, and a few drawn ones looked at again in turn, so a
	* burst of new textures is spread over frames instead of landing in one. */
void W3DParticleSystemManager::drawGpuSlices( void )
{
	const auto send = [this]( UnsignedInt slice )
	{
		TextureClass *texture = m_gpuTextures[ slice ];
		texture->Init();		// as Apply would, for a texture no CPU draw has bound
		GpuParticles::Set_Slice_Texture( slice, texture->Peek_D3D_Base_Texture() );
	};
	for (UnsignedInt drawn = 0; drawn < GPU_SLICES_DRAWN_A_FRAME && !m_gpuSliceQueue.empty(); ++drawn)
	{
		send( m_gpuSliceQueue.front() );
		m_gpuSliceQueue.pop_front();
	}
	const UnsignedInt count = (UnsignedInt)m_gpuTextures.size();
	for (UnsignedInt checked = 0; checked < GPU_SLICES_CHECKED_A_FRAME && checked < count; ++checked)
	{
		m_gpuSliceCursor = ( m_gpuSliceCursor + 1 ) % count;
		send( m_gpuSliceCursor );
	}
}

/** Both passes, from doParticles before the sorted billboards: ADDITIVE first so the smoke drawn in
	* the ALPHA pass darkens the fire under it, as the sorting pool's back to front order mostly does. */
void W3DParticleSystemManager::drawGpuParticles( RenderInfoClass &rinfo )
{
	// Classic may have come on mid-match: what is in the ring waits, undrawn, until it goes off
	if (TheGlobalData->m_classicGraphics || !prepareGpu())
		return;

	const UnsignedInt now = getParticleFrame();
	drainGpuDeaths( now );

	// the records spawned since the last draw, the newest ring of them at most, in at most two pieces
	const size_t pending = m_gpuPending.size();
	if (pending != 0)
	{
		const UnsignedInt keep = pending < (size_t)m_gpuCapacity ? (UnsignedInt)pending : m_gpuCapacity;
		const ParticleGpuSpawn *from = &m_gpuPending[ pending - keep ];
		const UnsignedInt ring = (UnsignedInt)( ( m_gpuWritten - keep ) % m_gpuCapacity );
		const UnsignedInt first = keep < m_gpuCapacity - ring ? keep : m_gpuCapacity - ring;
		GpuParticles::Write_Spawns( ring, from, first );
		if (first < keep)
			GpuParticles::Write_Spawns( 0, from + first, keep - first );
		m_gpuPending.clear();
	}
	m_gpuPendingFirst = m_gpuWritten;

	if (m_gpuDirtyFirst != m_gpuDirtyEnd)
	{
		GpuParticles::Write_Systems( m_gpuDirtyFirst, &m_gpuEntries[ m_gpuDirtyFirst ], m_gpuDirtyEnd - m_gpuDirtyFirst );
		m_gpuDirtyFirst = m_gpuDirtyEnd = 0;
	}
	if (m_gpuFadesDirty && !m_gpuFades.empty())
		GpuParticles::Write_Fades( &m_gpuFades[ 0 ], (UnsignedInt)m_gpuFades.size() );
	m_gpuFadesDirty = FALSE;
	drawGpuSlices();

	// the oldest record that may still be alive: past every overwritten one, then past the dead
	if (m_gpuWritten - m_gpuTail > m_gpuCapacity)
		m_gpuTail = m_gpuWritten - m_gpuCapacity;
	while (m_gpuTail < m_gpuWritten && m_gpuDeath[ (size_t)( m_gpuTail % m_gpuCapacity ) ] <= now)
		++m_gpuTail;
	const UnsignedInt range = (UnsignedInt)( m_gpuWritten - m_gpuTail );

	GpuParticles::Evaluate( (UnsignedInt)( m_gpuTail % m_gpuCapacity ), range, now, TheSmoothMotionAlpha );

	const HazardCloud::Camera cloud = cloudCamera( rinfo.Camera );
	GpuParticles::Camera camera;
	memcpy( camera.view, cloud.view, sizeof( camera.view ) );
	memcpy( camera.projection, cloud.projection, sizeof( camera.projection ) );
	GpuParticles::Draw( ParticleSystemInfo::ADDITIVE, camera );
	GpuParticles::Draw( ParticleSystemInfo::ALPHA, camera );

#ifdef DEBUG_LOGGING
	// GPU-PARTICLES.md's measurement line, beside PARTICLES every 100 particle updates: the records
	// alive, those spawned and those overwritten alive since the last line, the range the passes
	// draw, and the systems holding a slot.
	if (m_lastLogicFrameUpdate % 100 == 0 && m_lastLogicFrameUpdate != m_gpuLogFrame)
	{
		m_gpuLogFrame = m_lastLogicFrameUpdate;
		DEBUG_LOG(( "GPUPARTICLES frame %d: live %u spawned %u ring %u evicted %u systems %u\n",
			m_lastLogicFrameUpdate, m_gpuLive, m_gpuSpawned, range, m_gpuEvicted, (UnsignedInt)m_gpuSlotOf.size() ));
		m_gpuSpawned = 0;
		m_gpuEvicted = 0;
	}
#endif
}

/** After a reset every system is gone, so nothing in the ring is drawn again, no slot waits, and the
	* match's textures are let go for the next one's. */
void W3DParticleSystemManager::resetGpuParticles( void )
{
	m_gpuTail = m_gpuWritten;
	m_gpuPendingFirst = m_gpuWritten;
	m_gpuPending.clear();
	std::fill( m_gpuDeath.begin(), m_gpuDeath.end(), 0u );
	std::fill( m_gpuDeathCounts.begin(), m_gpuDeathCounts.end(), 0u );
	m_gpuLive = 0;
	m_gpuSlots.clear();
	m_gpuEntries.clear();
	m_gpuFades.clear();
	m_gpuFadesDirty = FALSE;
	m_gpuFreeSlots.clear();
	m_gpuSlotOf.clear();
	m_gpuLastSystem = NULL;
	m_gpuDirtyFirst = m_gpuDirtyEnd = 0;
	m_gpuFireSystems.clear();
	for (size_t i = 0; i < m_gpuTextures.size(); ++i)
		m_gpuTextures[ i ]->Release_Ref();
	m_gpuTextures.clear();
	m_gpuTextureSlices.clear();
	m_gpuSliceQueue.clear();
	m_gpuSliceCursor = 0;
	m_gpuTexturesFullTold = FALSE;
}
