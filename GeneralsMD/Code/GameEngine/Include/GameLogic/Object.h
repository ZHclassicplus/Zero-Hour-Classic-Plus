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

// Object.h ///////////////////////////////////////////////////////////////////
// Simple base object
// Author: Michael S. Booth, October 2000

#pragma once
#ifndef _OBJECT_H_
#define _OBJECT_H_

#include "Lib/BaseType.h"

#include "Common/Geometry.h"
#include "Common/LogicThread.h"
#include "Common/Snapshot.h"
#include "Common/SpecialPowerMaskType.h"
#include "Common/DisabledTypes.h"
#include "Common/Thing.h"
#include "Common/ObjectStatusTypes.h"
#include "Common/Upgrade.h"

#include "GameClient/Color.h"

#include "GameLogic/Damage.h" //for kill()
#include "GameLogic/MoveLeft.h"
#include "GameLogic/WeaponBonusConditionFlags.h"
#include "GameLogic/WeaponSet.h"
#include "GameLogic/WeaponSetFlags.h"
#include "GameLogic/Module/StealthUpdate.h"

/* (G59) A hint that a cache line is about to be read, as GL_PREFETCH in GameLogic.cpp.  It decides nothing. */
#if defined(__GNUC__) || defined(__clang__)
	#define OBJECT_PREFETCH(addr) __builtin_prefetch(addr)
#elif defined(_M_X64) || defined(_M_IX86)
	#include <xmmintrin.h>
	#define OBJECT_PREFETCH(addr) _mm_prefetch((const char *)(addr), _MM_HINT_T0)
#elif defined(_M_ARM64)
	#include <intrin.h>
	#define OBJECT_PREFETCH(addr) __prefetch(addr)
#else
	#define OBJECT_PREFETCH(addr) ((void)0)
#endif

//-----------------------------------------------------------------------------
//           Forward References
//-----------------------------------------------------------------------------

class AIGroup;
class AIUpdateInterface;
class Anim2DTemplate;
class BehaviorModule;
class BehaviorModuleInterface;
class BodyModuleInterface;
class CollideModule;
class CollideModuleInterface;
class CommandButton;
class ContainModuleInterface;
class CountermeasuresBehaviorInterface;
class CreateModuleInterface;
class DamageInfo;
class DamageInfoInput;
class DamageModule;
class DamageModuleInterface;
class DestroyModuleInterface;
class DockUpdateInterface;
class Dict;
class DieModule;
class DieModuleInterface;
class ExitInterface;
class ExperienceTracker;
class FiringTracker;
class Module;
class PartitionData;
class PhysicsBehavior;
class PhysicsUpdate;
class Player;
class PolygonTrigger;
class ProductionUpdateInterface;
class ProjectileUpdateInterface;
class RadarObject;
class SightingInfo;
class SpawnBehaviorInterface;
class SpecialAbilityUpdate;
class SpecialPowerCompletionDie;
class SpecialPowerModuleInterface;
class SpecialPowerTemplate;
class SpecialPowerUpdateInterface;
class Team;
class UpdateModule;
class UpdateModuleInterface;
class UpgradeModule;
class UpgradeModuleInterface;
class UpgradeTemplate;

class ObjectHeldHelper;
class ObjectDisabledHelper;
class ObjectSMCHelper;
class ObjectRepulsorHelper;
class StatusDamageHelper;
class SubdualDamageHelper;
class TempWeaponBonusHelper;
class ObjectWeaponStatusHelper;
class ObjectDefectionHelper;

enum CommandSourceType : Int;
enum HackerAttackMode : Int;
enum NameKeyType : Int;
enum SpecialPowerType : Int;
enum WeaponBonusConditionType : Int;
enum WeaponChoiceCriteria : Int;
enum WeaponSetConditionType : Int;
enum WeaponSetType : Int;
enum ArmorSetType : Int;
enum WeaponStatus : Int;
enum RadarPriorityType : Int;
enum CanAttackResult : Int;

// For ObjectStatusTypes
#include "Common/ObjectStatusTypes.h"

// For ObjectScriptStatusBit
#include "GameLogic/ObjectScriptStatusBits.h"

//-----------------------------------------------------------------------------
//           Type Defines
//-----------------------------------------------------------------------------

struct TTriggerInfo
{
	const PolygonTrigger*	pTrigger; ///< The trigger area that the object is inside.
	Byte									entered;	///< True if the object entered this trigger area this frame.
	Byte									exited;		///< True if the object entered this trigger area this frame.
	Byte									isInside;	///< True if the object is inside this trigger area this frame.
	Byte									padding;	///< unused.

	TTriggerInfo() : entered(false), exited(false), isInside(false), padding(false), pTrigger(NULL) { }

};

//----------------------------------------------------


enum CrushSquishTestType
{
	TEST_CRUSH_ONLY, 
	TEST_SQUISH_ONLY, 
	TEST_CRUSH_OR_SQUISH
};


// ---------------------------------------------------
/**
 * Object definition. Objects are manipulated via TheGameLogic singleton.
 * @todo Create an ObjectInterface class.
 */
//-------------------------------------------------------------------------------------------------
/** Has a structure been planned but not started?  It is on the map, at zero percent, waiting for a
	* builder to walk over to it. */
//-------------------------------------------------------------------------------------------------
extern Bool Object_isAwaitingBuilder( Bool underConstruction, Real constructionPercent );

///< has the builder just arrived, so the plan's footprint becomes solid to pathfinding now?
extern Bool Object_constructionFootprintGoesDown( Bool underConstruction, Real wasPercent,
																								  Real nowPercent );

///< how far a structure clears shroud, given where it is in its construction
extern Real Object_shroudClearingRange( Real ownRange, Bool underConstruction, Real constructionPercent );

///< how far an armed unit clears shroud: no further than half as far again as its longest weapon reaches
extern Real Object_armedShroudClearingRange( Real clearingRange, Real largestWeaponRange );

///< does this object go away without any death of its own - no explosion, no collapse, no rubble?
extern Bool Object_deathIsSilent( Bool underConstruction, Real constructionPercent );

///< is there anything standing here for a weapon to shoot at, or is it still only a plan?
extern Bool Object_isAttackableStructure( Bool underConstruction, Real constructionPercent );

///< does this object count as something its player still has, for defeat and "team destroyed"?
extern Bool Object_keepsOwnerAlive( Bool underConstruction, Real constructionPercent );

///< is this a plan a viewer on that footing with its owner must not see, live or remembered in the fog?
extern Bool Object_isPlanHiddenFrom( Bool underConstruction, Real constructionPercent, Relationship viewerToOwner );

//-------------------------------------------------------------------------------------------------
/** What one player saw of a structure the moment the last of it went out of their sight.  An order
	* that player gives against it in the fog is judged on this, not on what has happened there since. */
//-------------------------------------------------------------------------------------------------
struct ObjectSeenState
{
	UnsignedInt	teamID;								///< the TeamID it belonged to, TEAM_ID_INVALID while nothing is remembered
	Int					apparentPlayerIndex;	///< the owner its contain showed, or NO_APPARENT_PLAYER when it showed none
	Int					nonStealthOccupants;	///< occupants anyone could see
	Bool				suppliesExhausted;		///< a supply warehouse with no boxes left
	Bool				atFullHealth;

	enum { NO_APPARENT_PLAYER = -1 };
};

/* (G167) the parts of a unit the schedule's look-ahead asks for beside its own block and its object's: what each is worth is measured
	 with "87:N" in a replay profile, the bits that are to stay on */
enum { LOOK_PLACE = 1, LOOK_LOCOMOTOR = 2, LOOK_PATH = 4, LOOK_TURRETS = 8, LOOK_PATH_NODE = 16, LOOK_TURRET_STATES = 32, LOOK_MACHINE = 64,
	LOOK_STATE = 128, LOOK_PHYSICS = 256, LOOK_BODY = 512, LOOK_PARTITION = 1024, LOOK_PARTS_DEFAULT = 2026 };		// (G171) its route is the helpers' now
extern UnsignedInt TheLookAheadParts;		// GameLogic.cpp

class Object : public Thing, public Snapshot
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(Object, "ObjectPool" )		
	/// destructor is non-public in order to require the use of TheGameLogic->destroyObject()
	MEMORY_POOL_DELETEINSTANCE_VISIBILITY(protected)

public:

	/// Object constructor automatically attaches all objects to "TheGameLogic"
	Object(const ThingTemplate *thing, const ObjectStatusMaskType &objectStatusMask, Team *team);

	void initObject();

	void onDestroy();																							///< run during TheGameLogic::destroyObject

	Object* getNextObject() { return m_next; }
	const Object* getNextObject() const { return m_next; }
	Object* getPrevObject() { return m_prev; }
	const Object* getPrevObject() const { return m_prev; }

	// only the save/load code relinks the global list by hand, to put a loaded list back in the
	// order it was saved in
	void friend_setNextObject( Object *obj ) { m_next = obj; }
	void friend_setPrevObject( Object *obj ) { m_prev = obj; }

	void updateObjValuesFromMapProperties(Dict* properties);			///< Brings in properties set in the editor.

	// ids and binding
	ObjectID getID() const { return m_id; }												///< this object's unique ID
	void friend_bindToDrawable( Drawable *draw );									///< set drawable association. for use ONLY by GameLogic!
	Drawable* getDrawable() const { return m_drawable; }	///< drawable (if any) bound to obj

	ObjectID getProducerID() const { return m_producerID; }
	void setProducer(const Object* obj);

	ObjectID getBuilderID() const { return m_builderID; }
	void setBuilder( const Object *obj );

	void enterGroup( AIGroup *group );							///< become a member of the AIGroup
	void leaveGroup( void );												///< leave our current AIGroup
	AIGroup *getGroup(void);

	// physical properties
	Bool isMobile() const;																	///< returns true if object is currently able to move
	Bool isAbleToAttack() const;														///< returns true if object currently has some kind of attack capability

	void maskObject( Bool mask );				///< mask/unmask object
	
	/** 
		Booby traps are set off by many random actions, so those actions are responsible for calling this.
		Return value is if a booby trap was set off, so caller can react.
		Those actions are: planting any type of bomb, entering, starting to capture, dying.
	*/
	Bool checkAndDetonateBoobyTrap(const Object *victim);

	// cannot set velocity, since this is calculated from position every frame
	Bool isDestroyed() const { return m_status.test( OBJECT_STATUS_DESTROYED ); }		///< Returns TRUE if object has been destroyed
	Bool isAirborneTarget() const { return m_status.test( OBJECT_STATUS_AIRBORNE_TARGET ); }	///< Our locomotor will control marking us as a valid target for anti air weapons or not
	Bool isUsingAirborneLocomotor( void ) const;										///< returns true if the current locomotor is an airborne one

	/// central place for us to put any additional capture logic
	void onCapture( Player *oldOwner, Player *newOwner );

	/// And game death logic.  Destroy is deletion of object as code
	void onDie( DamageInfo *damageInfo );

	// health and damage
	void attemptDamage( DamageInfo *damageInfo );			///< damage object as specified by the info
	void attemptHealing(Real amount, const Object* source);		///< heal object as specified by the info
	Bool attemptHealingFromSoleBenefactor ( Real amount, const Object* source, UnsignedInt duration );///< for the non-stacking healers like ambulance and propaganda
	ObjectID getSoleHealingBenefactor( void ) const;

	Real estimateDamage( DamageInfoInput& damageInfo ) const;
	void kill( DamageType damageType = DAMAGE_UNRESISTABLE, DeathType deathType = DEATH_NORMAL );	///< kill the object with an optional type of damage and death.
	void healCompletely();														///< Restore max health to this Object
	void notifySubdualDamage( Real amount );///< At this level, we just pass this on to our helper and do a special tint
	void doStatusDamage( ObjectStatusTypes status, Real duration );///< At this level, we just pass this on to our helper
	void doTempWeaponBonus( WeaponBonusConditionType status, UnsignedInt duration );///< At this level, we just pass this on to our helper

	void scoreTheKill( const Object *victim );						///< I just killed this object.
	void scoreTheHeal( const Object *patient, Real restored, Real maxHealth );	///< I just put restored health back on this object
	void onVeterancyLevelChanged( VeterancyLevel oldLevel, VeterancyLevel newLevel, Bool provideFeedback = TRUE );	///< I just achieved this level right this moment
	ExperienceTracker* getExperienceTracker() {return m_experienceTracker;}
	const ExperienceTracker* getExperienceTracker() const {return m_experienceTracker;}
	VeterancyLevel getVeterancyLevel() const;
	Bool isSpotter() const;																	///< SpotterSight on the template

	inline const AsciiString& getName() const { return m_name; }
	inline void setName( const AsciiString& newName ) { m_name = newName; }

	inline Team* getTeam() { return m_team; }
	/* (G131, exact) What of the set pieces' own business concerns this object, kept with its team so that a unit's update need
		 not ask four names for it on every tick: a Humvee (its template's name), a member of one of the Mirror Madness films'
		 teams or Humvee squads (its team's name).  AIUpdate.cpp works them out (AIUpdate_setPieceKinds). */
	enum { SET_PIECE_HUMVEE = 1, SET_PIECE_OLYMPIA = 2, SET_PIECE_KWAI = 4, SET_PIECE_HUMVEE_SQUAD = 8 };
	inline Int getSetPieceKinds() const { return m_setPieceKinds; }
	inline const Team *getTeam() const { return m_team; }

	void restoreOriginalTeam();

	void setTeam( Team* team );						///< sets the unit's team AND original team
	void setTemporaryTeam( Team* team );	///< sets the unit's team BUT NOT its original team

	Player* getControllingPlayer() const;
	Real getHandicapHealthFactor() const;	///< what the owner's lobby handicap makes of this object's max health and of flat healing into it
	Real getOwnerHandicap() const;				///< the owner's lobby handicap for what this object deals, whatever it is; 1 with no owner
	void friend_ownerChangedHandicap( const Player *oldOwner );	///< a new owner's factor, its share of health kept: no damage, no heal
	Relationship getRelationship(const Object *that) const;

	Color getIndicatorColor() const;
	Color getNightIndicatorColor() const;
	Bool hasCustomIndicatorColor() const { return m_indicatorColor != 0; }
	void setCustomIndicatorColor(Color c);
	void removeCustomIndicatorColor();

	Bool isLocallyControlled() const;
	Bool isNeutralControlled() const;
	
	Bool getIsUndetectedDefector(void) const { return BitTest(m_privateStatus, UNDETECTED_DEFECTOR); }
	void friend_setUndetectedDefector(Bool status);

	inline Bool isOffMap() const { return BitTest(m_privateStatus, OFF_MAP); }

	inline Bool isCaptured() const { return BitTest(m_privateStatus, CAPTURED); }
	void setCaptured(Bool isCaptured);

	inline const GeometryInfo& getGeometryInfo() const { return m_geometryInfo; }
	void setGeometryInfo(const GeometryInfo& geom);
	void setGeometryInfoZ( Real newZ );

	void onCollide( Object *other, const Coord3D *loc, const Coord3D *normal );
	
	Real getCarrierDeckHeight() const;
	// access to modules
	//-----------------------------------------------------------------------------
	
	//This is a good creation inspector. There's been multitudes of issues with conflicts of
	//Objects getting constructed causing crashes either because the modules aren't created
	//yet, and there's stuff being done inside of setTeam() that cares.
	Bool areModulesReady() const { return m_modulesReady; }

	BehaviorModule** getBehaviorModules() const { return m_behaviors; }

	BodyModuleInterface* getBodyModule() const { return m_body; }
	ContainModuleInterface* getContain() const { return m_contain; }
  StealthUpdate*          getStealth() const { return m_stealth; }
	SpawnBehaviorInterface* getSpawnBehaviorInterface() const;
	ProjectileUpdateInterface* getProjectileUpdateInterface() const;


	// special case for the AIUpdateInterface, since it will be referred to a great deal
	inline AIUpdateInterface *getAIUpdateInterface() { return m_ai; }
	inline const AIUpdateInterface* getAIUpdateInterface() const { return m_ai; }

	inline AIUpdateInterface *getAI() { return m_ai; }
	inline const AIUpdateInterface* getAI() const { return m_ai; }

	inline PhysicsBehavior* getPhysics() { return m_physics; }
	inline const PhysicsBehavior* getPhysics() const { return m_physics; }
	void topple( const Coord3D *toppleDirection, Real toppleSpeed, UnsignedInt options );

	UpdateModule* findUpdateModule(NameKeyType key) const { return (UpdateModule*)findModule(key); }
	DamageModule* findDamageModule(NameKeyType key) const { return (DamageModule*)findModule(key); }

	Bool isSalvageCrate() const;

	//
	// Find us our production update interface if we have one.  This method exists simply
	// because we do this in a lot of places in the code and I want a convenient way to get thsi (CBD)
	//
	ProductionUpdateInterface* getProductionUpdateInterface( void );

	// 
	// Find us our dock update interface if we have one.  Again, this method exists simple
	// because we want to do this in a lot of places throughout the code
	//
	DockUpdateInterface *getDockUpdateInterface( void );

	// Ditto for special powers -- Kris
	SpecialPowerModuleInterface* findSpecialPowerModuleInterface( SpecialPowerType type ) const;
	SpecialPowerModuleInterface* findAnyShortcutSpecialPowerModuleInterface() const;
	SpecialAbilityUpdate* findSpecialAbilityUpdate( SpecialPowerType type ) const;
	SpecialPowerCompletionDie* findSpecialPowerCompletionDie() const;
	Bool getCaptureProgress( ObjectID *targetID, Real *progress ) const;	///< the building this one is taking, and how far through it is
	Bool getCaptureTarget( ObjectID *targetID ) const;	///< the building this one is taking, the walk to the door included
	SpecialPowerUpdateInterface* findSpecialPowerWithOverridableDestinationActive( SpecialPowerType type = SPECIAL_INVALID ) const;
	SpecialPowerUpdateInterface* findSpecialPowerWithOverridableDestination( SpecialPowerType type = SPECIAL_INVALID ) const;

	CountermeasuresBehaviorInterface* getCountermeasuresBehaviorInterface();
	const CountermeasuresBehaviorInterface* getCountermeasuresBehaviorInterface() const;

	inline ObjectStatusMaskType getStatusBits() const { return m_status; }
	inline Bool testStatus( ObjectStatusTypes bit ) const { return m_status.test( bit ); }
	void setStatus( ObjectStatusMaskType objectStatus, Bool set = true );
	inline void clearStatus( ObjectStatusMaskType objectStatus ) { setStatus( objectStatus, false ); }
	void updateUpgradeModules();	///< We need to go through our Upgrade Modules and see which should be activated
	UpgradeMaskType getObjectCompletedUpgradeMask() const { return m_objectUpgradesCompleted; } ///< Upgrades I complete locally

	//This function sucks.
	//It was added for objects that can disguise as other objects and contain upgraded subobject overrides. 
	//A concrete example is the bomb truck. Different payloads are displayed based on which upgrades have been
	//made. When the bomb truck disguises as something else, these subobjects are lost because the vector is
	//stored in W3DDrawModule. When we revert back to the original bomb truck, we call this function to 
	//recalculate those upgraded subobjects.
	void forceRefreshSubObjectUpgradeStatus();

	// Useful for status bits that can be set by the scripting system
	inline Bool testScriptStatusBit(ObjectScriptStatusBit b) const { return BitTest(m_scriptStatus, b); }
	void setScriptStatus( ObjectScriptStatusBit bit, Bool set = true );
	inline void clearScriptStatus( ObjectScriptStatusBit bit ) { setScriptStatus(bit, false); }

	// Selectable is individually controlled on an object by object basis for design now.
	// It defaults to the thingTemplate->isKindof(KINDOF_SELECTABLE), however, it can be overridden on an 
	// object by object basis.  Finally, it can be temporarily overriden by the OBJECT_STATUS_UNSELECTABLE. 
	// jba.
	void setSelectable(Bool selectable);
	Bool isSelectable() const;
	
	Bool isMassSelectable() const;

	// User specified formation.
	void setFormationID(enum FormationID id) {m_formationID = id;}
	enum FormationID getFormationID(void) const {return m_formationID;}
	void setFormationOffset(const Coord2D& offset) {m_formationOffset = offset;}
	void getFormationOffset(Coord2D* offset) const {*offset = m_formationOffset;}
		

//THIS FUNCTION BELONGS AT THE OBJECT LEVEL BECAUSE THERE IS AT LEAST ONE SPECIAL UNIT
//(ANGRY MOB) WHICH NEEDS LOGIC-SIDE POSITION CALC'S...
//IT WOULD PROBABLY BE WISE TO MOVE ALL THE HARD-CODED DEFAULTS BELOW
//INTO A new Drawable::getHealthBox..() WHICH USES GEOM0INFO, MODEL DATA, INI DATA, ETC.
	void getHealthBoxPosition(Coord3D& pos) const;
	Bool getHealthBoxDimensions(Real &healthBoxHeight, Real &healthBoxWidth) const;

	inline Bool isEffectivelyDead() const { return (m_privateStatus & EFFECTIVELY_DEAD) != 0; }
	void setEffectivelyDead(Bool dead);

	void markSingleUseCommandUsed() { m_singleUseCommandUsed = true; }
	Bool hasSingleUseCommandBeenUsed() const { return m_singleUseCommandUsed; }
	/// (G115t) where the object stands in the game logic's object list: the list is only ever prepended to (registerObject)
	/// and taken from, so a larger number is nearer its head - the order every walk down it meets objects in
	UnsignedInt friend_getListSeq() const { return m_listSeq; }
	void friend_setListSeq( UnsignedInt seq ) { m_listSeq = seq; }
	Int friend_getRowPlace() const { return m_rowPlace; }		///< (G155) where in GameLogic's m_objRow
	void friend_setRowPlace( Int place ) { m_rowPlace = place; }
	
	/// returns true iff the object can run over the other object. 
	Bool canCrushOrSquish(Object *otherObj, CrushSquishTestType testType = TEST_CRUSH_OR_SQUISH) const;
	UnsignedByte getCrusherLevel() const;
	UnsignedByte getCrushableLevel() const;

	Bool hasUpgrade( const UpgradeTemplate *upgradeT ) const ;			///< does this object already have this upgrade
	Bool affectedByUpgrade( const UpgradeTemplate *upgradeT ) const ; ///< can the object even "have" this upgrade, will it do something?
	void giveUpgrade( const UpgradeTemplate *upgradeT );		///< give upgrade to this object
	void removeUpgrade( const UpgradeTemplate *upgradeT );	///< remove upgrade from this object

	Bool hasCountermeasures() const;
	void reportMissileForCountermeasures( Object *missile );
	ObjectID calculateCountermeasureToDivertTo( const Object& victim );

	void calcNaturalRallyPoint(Coord2D *pt); ///< calc the "natural" starting rally point
  void setConstructionPercent( Real percent );
	Real getConstructionPercent() const { return m_constructionPercent; }
	Int getConstructionSecondsRemaining() const;	///< estimate from the rate the builders actually achieve (nominal single-builder rate until measured)

  void setLayer( PathfindLayerEnum layer );
	PathfindLayerEnum getLayer() const { return m_layer; }

  void setDestinationLayer( PathfindLayerEnum layer );
	PathfindLayerEnum getDestinationLayer() const { return m_destinationLayer; }

	void prependToList(Object **pListHead);
	void removeFromList(Object **pListHead);
	Bool isInList(Object **pListHead) const;

	// this is intended for use ONLY by GameLogic.
	void friend_deleteInstance() { deleteInstance(); }

	/// cache the partition module (should be called only by PartitionData)
	void friend_setPartitionData(PartitionData *pd) { m_partitionData = pd; ++s_partitionDataSets; }
	static UnsignedInt friend_getPartitionDataSets( void ) { return s_partitionDataSets; }	///< (G139) an object's partition data kept from before a change of this may be another's
	/// (G166) nothing but this module of its own is told when it collides
	Bool collidesOnlyBy( const CollideModuleInterface *collide ) const { return m_collides[ 0 ] == collide && m_collides[ 1 ] == NULL; }
	static Bool friend_moveUntold( Bool untold );		///< (G163) this thread's moves of objects tell nobody (reactToTransformChange); returns what was set
	void moveOnHelper( const Place &before, MoveLeft &left );		///< reactToTransformChange's own part, once the object stands in its new place
	void sinkOnHelper( Real by );		///< (G174) straight down; nobody but its picture hears of it (GameLogic::aloneOnHelperJob)
	void seeToMoveLeft( const MoveLeft &left );									///< and the parts of it others share (OTHERS)
	PartitionData *friend_getPartitionData() const { return m_partitionData; }
	const PartitionData *friend_getConstPartitionData() const { return m_partitionData; }

	void onPartitionCellChange();///< We have moved a 'significant' amount, so do maintenence that can be considered 'cell-based'
	void handlePartitionCellMaintenance();					///< Undo and redo all shroud actions.  Call when something has changed, like position or ownership or Death

	Real getVisionRange() const;				///< How far can you see?  This is dynamic so it is in Object.
	void setVisionRange( Real newVisionRange );	///< Access to setting someone's Vision distance
	Real getShroudRange() const;				///< How far can you shroud?  Even more dynamic since it'll start at zero for everyone.
	void setShroudRange( Real newShroudRange );	///< Access to setting someone's shrouding distance
	Real getShroudClearingRange() const;				///< How far do you clear shroud?
	Real getOwnShroudClearingRange() const { return m_shroudClearingRange; }	///< the range set on us, before a scaffold's zero; what a scalar multiplies
	void setShroudClearingRange( Real newShroudClearingRange );	///< Access to setting someone's clear shroud distance
	void setVisionSpied(Bool setting, Int byWhom);///< Change who is looking through our eyes
	void addSightJammer();		///< an enemy jammer's field took it in: its sight shrinks until the last one lets go
	void removeSightJammer();	///< a jammer's field let go of it
	Bool isSightJammed() const { return m_sightJammerCount > 0; }

	// Both of these calls are intended to only be used by TerrainLogic, specifically setActiveBoundary()
	void friend_prepareForMapBoundaryAdjust(void);
	void friend_notifyOfNewMapBoundary(void);

	// data for the radar
	void friend_setRadarData( RadarObject *rd ) { m_radarData = rd; }
	RadarObject *friend_getRadarData() { return m_radarData; }
	RadarPriorityType getRadarPriority() const;

	// contained-by
	inline Object *getContainedBy() { return m_containedBy; }
	inline const Object *getContainedBy() const { return m_containedBy; }
	inline UnsignedInt getContainedByFrame() const { return m_containedByFrame; }
	inline Bool isContained() const { return m_containedBy != NULL; }
	void onContainedBy( Object *containedBy );
	void onRemovedFrom( Object *removedFrom );
	/** (G93c) on the ground in a deadly kill zone cell (TerrainLogic::getKillZoneAt): a soldier, a vehicle or an
		aircraft, alive, inside nothing, on the ground layer and within KILL_ZONE_TOUCH_HEIGHT of it.  zoneBits, if
		given, gets the cell's bits.  Always FALSE on a map without kill zones and in a match before G93. */
	Bool isTouchingKillZone( UnsignedByte *zoneBits ) const;
	Int getTransportSlotCount() const;
	void friend_setContainedBy( Object *containedBy ) { m_containedBy = containedBy; }
	const Object* getEnclosingContainedBy() const;	///< the first container up the chain that hides what is inside it
	const Object* getOuterObject() const;						///< that container, or this object when nothing hides it
	Bool isLogicallyVisible() const;								///< can the watching player see this at all, shroud aside

	// Special Powers -------------------------------------------------------------------------------
	SpecialPowerModuleInterface *getSpecialPowerModule( const SpecialPowerTemplate *specialPowerTemplate ) const;
	void doSpecialPower( const SpecialPowerTemplate *specialPowerTemplate, UnsignedInt commandOptions, Bool forced = false );	///< execute power
	void doSpecialPowerAtObject( const SpecialPowerTemplate *specialPowerTemplate, Object *obj, UnsignedInt commandOptions, Bool forced = false );	///< execute power
	void doSpecialPowerAtLocation( const SpecialPowerTemplate *specialPowerTemplate, const Coord3D *loc, Real angle, UnsignedInt commandOptions, Bool forced = false );	///< execute power
	void doSpecialPowerUsingWaypoints( const SpecialPowerTemplate *specialPowerTemplate, const Waypoint *way, UnsignedInt commandOptions, Bool forced = false );	///< execute power

	void doCommandButton( const CommandButton *commandButton, CommandSourceType cmdSource );
	void doCommandButtonAtObject( const CommandButton *commandButton, Object *obj, CommandSourceType cmdSource );
	void doCommandButtonAtPosition( const CommandButton *commandButton, const Coord3D *pos, CommandSourceType cmdSource );
	void doCommandButtonUsingWaypoints( const CommandButton *commandButton, const Waypoint *way, CommandSourceType cmdSource );
	
	/**
		 For Object specific dynamic command sets.  Different from the Science specific ones handled in ThingTemplate
	*/
	const AsciiString& getCommandSetString() const;
	void setCommandSetStringOverride( AsciiString newCommandSetString ) { m_commandSetStringOverride = newCommandSetString; }

	/// People are faking their commandsets, and, Surprise!, they are authoritative.  Challenge everything.
	Bool canProduceUpgrade( const UpgradeTemplate *upgrade ); 
	Bool canSwitchToWeapon( WeaponSlotType weaponSlot ) const;	///< does our command set hold a button that switches to this slot


	// Weapons & Damage -------------------------------------------------------------------------------------------------
	void reloadAllAmmo(Bool now);
	Bool isOutOfAmmo() const;
	Bool hasAnyWeapon() const;
	Bool hasAnyDamageWeapon() const; //Kris: a should be used for real weapons that directly inflict damage... not deploy, hack, etc.
	Bool hasWeaponToDealDamageType(DamageType typeToDeal) const;
	Real getLargestWeaponRange() const;
	UnsignedInt getMostPercentReadyToFireAnyWeapon() const;

	Weapon* getWeaponInWeaponSlot(WeaponSlotType wslot) const { return m_weaponSet.getWeaponInWeaponSlot(wslot); }
	UnsignedInt getWeaponInWeaponSlotCommandSourceMask( WeaponSlotType wSlot ) const { return m_weaponSet.getNthCommandSourceMask( wSlot ); }

	// see if this current weapon set's weapons has shared reload times
	const Bool isReloadTimeShared() const { return m_weaponSet.isSharedReloadTime(); }

	Weapon* getCurrentWeapon(WeaponSlotType* wslot = NULL);
	const Weapon* getCurrentWeapon(WeaponSlotType* wslot = NULL) const;
	void setFiringConditionForCurrentWeapon() const;
	void adjustModelConditionForWeaponStatus();	///< Check to see if I should change my model condition. 
	/** (G128) the same question asked ahead, on one of the logic's helpers: TRUE when the call above would show something -
		* a weapon's condition changed, or a model that shows its rounds.  What it writes, in this object and its own weapons
		* alone (a slot without a weapon, a status whose time has run out), the call would have written. */
	Bool weaponStatusHasNews( UnsignedInt now );
	void fireCurrentWeapon(Object *target);
	void fireCurrentWeapon(const Coord3D* pos);
	void preFireCurrentWeapon( const Object *victim );
	UnsignedInt getLastShotFiredFrame() const;					///< Get the frame a shot was last fired on
	ObjectID getLastVictimID() const;						///< Get the last victim we shot at
	Weapon* findWaypointFollowingCapableWeapon();
	Bool getAmmoPipShowingInfo(Int& numTotal, Int& numFull) const;

  void notifyFiringTrackerShotFired( const Weapon* weaponFired, ObjectID victimID ) ;

  /**
		Determines if the unit has any weapon that could conceivably
		harm the victim. this does not take range, ammo, etc. into 
		account, but immutable weapon properties, such as "can you
		target airborne victims".
	*/
	/*
		NOTE: getAbleToAttackSpecificObject NO LONGER internally calls isAbleToAttack(), 
		since that isn't an incredibly fast call, and this is called repeatedly in some inner loops
		where we already know that isAbleToAttack() == true. so you should always
		call isAbleToAttack prior to calling this! (srj)
	*/
	CanAttackResult getAbleToAttackSpecificObject( AbleToAttackType t, const Object* target, CommandSourceType commandSource, WeaponSlotType specificSlot = (WeaponSlotType)-1 ) const;

	//Used for base defenses and otherwise stationary units to see if you can attack a position potentially out of range.
	CanAttackResult getAbleToUseWeaponAgainstTarget( AbleToAttackType attackType, const Object *victim, const Coord3D *pos, CommandSourceType commandSource, WeaponSlotType specificSlot = (WeaponSlotType)-1 ) const;

	/**
		Selects the best weapon for the given target, and sets it as the current weapon.
		If there is no weapon that can damage the target, false is returned (and the current-weapon is unchanged).
		Note that this DOES take weapon attack range into account.
	*/
	Bool chooseBestWeaponForTarget(const Object* target, WeaponChoiceCriteria criteria, CommandSourceType cmdSource);

	// set and/or clear a single modelcondition flag
	void setModelConditionState( ModelConditionFlagType a );
	void clearModelConditionState( ModelConditionFlagType a );
	void clearAndSetModelConditionState( ModelConditionFlagType clr, ModelConditionFlagType set );

	//Special model states are states that are turned on for a period of time, and turned off
	//automatically -- used for cheer, and scripted special moment animations. Setting a special
	//state will automatically clear any other special states that may be turned on so you can only
	//have one at a time.
	void setSpecialModelConditionState( ModelConditionFlagType set, UnsignedInt frames = 0 );
	void clearSpecialModelConditionStates();

	// set and/or clear multiple modelcondition flags
	void clearModelConditionFlags( const ModelConditionFlags& clr );
	void setModelConditionFlags( const ModelConditionFlags& set );
	void clearAndSetModelConditionFlags( const ModelConditionFlags& clr, const ModelConditionFlags& set );

	void setWeaponSetFlag(WeaponSetType wst);
	void clearWeaponSetFlag(WeaponSetType wst);
	inline Bool testWeaponSetFlag(WeaponSetType wst) const { return m_curWeaponSetFlags.test(wst); }
	inline const WeaponSetFlags& getWeaponSetFlags() const { return m_curWeaponSetFlags; }
	Bool setWeaponLock( WeaponSlotType weaponSlot, WeaponLockType lockType ){ return m_weaponSet.setWeaponLock( weaponSlot, lockType ); }
	void releaseWeaponLock(WeaponLockType lockType){ m_weaponSet.releaseWeaponLock(lockType); }
	Bool isCurWeaponLocked() const { return m_weaponSet.isCurWeaponLocked(); }

	void setArmorSetFlag(ArmorSetType ast);
	void clearArmorSetFlag(ArmorSetType ast);
	Bool testArmorSetFlag(ArmorSetType ast) const;

	/// return true if the template has the specified special power flag set
	// @todo: inline
	Bool hasSpecialPower( SpecialPowerType type ) const;
	Bool hasAnySpecialPower() const;

	void setWeaponBonusCondition(WeaponBonusConditionType wst);
	void clearWeaponBonusCondition(WeaponBonusConditionType wst);
	
  // note, the !=0 at the end is important, to convert this into a boolean type! (srj)
	Bool testWeaponBonusCondition(WeaponBonusConditionType wst) const { return (m_weaponBonusCondition & (1 << wst)) != 0; }
	inline WeaponBonusConditionFlags getWeaponBonusCondition() const { return m_weaponBonusCondition; }

	Bool getSingleLogicalBonePosition(const char* boneName, Coord3D* position, Matrix3D* transform) const;
	Bool getSingleLogicalBonePositionOnTurret(WhichTurretType whichTurret, const char* boneName, Coord3D* position, Matrix3D* transform) const;
	Int getMultiLogicalBonePosition(const char* boneNamePrefix, Int maxBones, Coord3D* positions, Matrix3D* transforms, Bool convertToWorld = TRUE ) const;
	
	// Entered & exited.
	Bool didEnter(const PolygonTrigger *pTrigger) const;
	Bool didExit(const PolygonTrigger *pTrigger) const;
	Bool isInside(const PolygonTrigger *pTrigger) const;
	/// (G115w) how many trigger areas the object keeps a record of: none, and isInside answers false for every area
	inline Int getNumTriggerAreasActive() const { return m_numTriggerAreasActive; }

	// exiting of any kind
	ExitInterface *getObjectExitInterface() const;  ///< get exit interface is present
	Bool hasExitInterface() const { return getObjectExitInterface() != 0; }

	ObjectShroudStatus getShroudedStatus(Int playerIndex) const;

	const ObjectSeenState *getSeenStateFor( Int playerIndex ) const;	///< NULL while that player can see it
	void rememberAsSeenBy( Int playerIndex );		///< it just went out of that player's sight
	void forgetAsSeenBy( Int playerIndex );			///< it is back in that player's sight
	Bool isUnknownTo( Int playerIndex ) const;	///< neither in that player's sight nor remembered; the logic's own answer, unlike getShroudedStatus

	DisabledMaskType getDisabledFlags() const { return m_disabledMask; }
	Bool isDisabled() const { return m_disabledMask.any(); }

	/// (G59) the lines a module's update reads first - the thing's transform, the status, the disabled
	/// mask, the module pointers - asked for ahead of its turn.  A hint only: it reads and changes nothing.
	/// (G168) what its icons over it and its picture ask of it, then what hangs on that: hints only
	inline void prefetchForView() const
	{
		OBJECT_PREFETCH( this );
		OBJECT_PREFETCH( getPosition() );
		OBJECT_PREFETCH( &m_status );
		OBJECT_PREFETCH( &m_geometryInfo );
		OBJECT_PREFETCH( &m_behaviors );
		OBJECT_PREFETCH( &m_privateStatus );
	}
	inline void prefetchPartsForView() const
	{
		OBJECT_PREFETCH( m_body );
		OBJECT_PREFETCH( (const char *)m_body + 64 );
		OBJECT_PREFETCH( m_experienceTracker );
	}
	Bool hasSpecialPowerUpdates( void ) const;		///< (G168) a module of its own runs a special power (a soldier's capture among them)
	inline void prefetchForUpdate() const
	{
		OBJECT_PREFETCH( this );
		OBJECT_PREFETCH( &m_status );
		OBJECT_PREFETCH( &m_disabledMask );
		OBJECT_PREFETCH( &m_behaviors );
	}
	/// (G131) the same for a module that thinks for it or moves it: everything up to its place in the map and its
	/// private status, which is all that the updates read of it (the weapons' set, the team, the triggers it stands in)
	inline void prefetchForMove() const
	{
		/* (G157) but for the lines of its sleeping helpers and of its upgrades and construction, which they pass over: every line asked
			 for holds one of the processor's sixteen places for what is on its way */
		const char *end = (const char *)&m_iPos + sizeof( m_iPos ) + 64;
		const char *helpers = (const char *)&m_smcUntil, *modules = (const char *)&m_behaviors - 63;
		const char *upgrades = (const char *)&m_constructionRateFrame + sizeof( m_constructionRateFrame ), *team = (const char *)&m_team - 63;
		for( const char *line = (const char *)this; line < end; line += 64 )
			if( !( line > helpers && line < modules ) && !( line >= upgrades && line < team ) )
				OBJECT_PREFETCH( line );
	}
	/// (G135) the trigger areas it is in now, for Player's roster: how many
	Int getAreasInside( const PolygonTrigger **areas, Int most ) const
	{
		Int count = 0;
		for( Int i = 0; i < m_numTriggerAreasActive && count < most; ++i )
			if( m_triggerInfo[ i ].isInside )
				areas[ count++ ] = m_triggerInfo[ i ].pTrigger;
		return count;
	}
	/// (G132) reads a byte of each of its lines that the scripts' and the AI players' walks over a team read, and the first
	/// ones of its place in the map's grid: GameLogic::warmUpForTick.  What it returns means nothing.
	inline UnsignedInt touchForWalks( void ) const
	{
		const volatile UnsignedByte *own = (const volatile UnsignedByte *)this;
		const size_t link = (const volatile UnsignedByte *)&m_team - own, where = (const volatile UnsignedByte *)&m_triggerInfo[ 0 ] - own,
			priv = (const volatile UnsignedByte *)&m_iPos - own;
		return own[ 0 ] + own[ (const volatile UnsignedByte *)&m_status - own ] + own[ link ] + own[ where ] + own[ where + 63 ] + own[ priv + sizeof( m_iPos ) + 32 ];
	}
	/// (G156) what a touch asks of either side: its kind and place, its status, its modules, what holds it, its corner of the map
	inline void prefetchForTouch() const
	{
		OBJECT_PREFETCH( this );
		OBJECT_PREFETCH( (const char *)this + 64 );
		OBJECT_PREFETCH( &m_status );
		OBJECT_PREFETCH( &m_disabledMask );
		OBJECT_PREFETCH( &m_collides );
		OBJECT_PREFETCH( &m_physics );
		OBJECT_PREFETCH( &m_containedBy );
	}
	inline void prefetchCollides() const { OBJECT_PREFETCH( m_collides ); }
	/// (G155) its number and whether it is disabled: a hint, NULL or not
	static inline void prefetchForRow( const Object *obj )
	{
		OBJECT_PREFETCH( &obj->m_id );
		OBJECT_PREFETCH( &obj->m_disabledMask );
	}
	/// (G155) the lines a roster entry is made of, asked for: a hint, the object may be gone
	static inline void prefetchForRoster( const Object *obj )
	{
		const char *own = (const char *)obj;
		OBJECT_PREFETCH( own );
		OBJECT_PREFETCH( &obj->m_team );
		OBJECT_PREFETCH( &obj->m_status );
		OBJECT_PREFETCH( &obj->m_triggerInfo[ 0 ] );
		OBJECT_PREFETCH( (const char *)&obj->m_triggerInfo[ 0 ] + 63 );
		OBJECT_PREFETCH( (const char *)&obj->m_iPos + sizeof( ICoord3D ) + 32 );
	}
	/// (G131) what hangs on it, once its own lines are in: hints only, NULL or not
	inline void prefetchSatellites() const
	{
		const UnsignedInt parts = TheLookAheadParts;		// (G167)
		const char *physics = (const char *)m_physics;
		OBJECT_PREFETCH( physics );
		if( parts & LOOK_PHYSICS )
		{
			OBJECT_PREFETCH( physics + 64 );
			OBJECT_PREFETCH( physics + 128 );
		}
		const char *body = (const char *)m_body;
		OBJECT_PREFETCH( body );
		if( parts & LOOK_BODY )
		{
			OBJECT_PREFETCH( body + 64 );
			OBJECT_PREFETCH( body + 128 );
		}
		const char *partition = (const char *)m_partitionData;
		if( parts & LOOK_PARTITION )
		{
			OBJECT_PREFETCH( partition );
			OBJECT_PREFETCH( partition + 64 );
			OBJECT_PREFETCH( partition + 128 );
		}
		const char *weapon = (const char *)m_weaponSet.getCurWeapon();
		OBJECT_PREFETCH( weapon );
		OBJECT_PREFETCH( weapon + 64 );
		OBJECT_PREFETCH( weapon + 128 );
	}
	Bool clearDisabled( DisabledType type );

	void setDisabled( DisabledType type );
	void setDisabledUntil( DisabledType type, UnsignedInt frame );
	Bool isDisabledByType( DisabledType type ) const { return TEST_DISABLEDMASK( m_disabledMask, type ); }
	Bool isAIHaltedByDisable() const;	///< disabled in a way that stops this object's AI from updating at all

	UnsignedInt getDisabledUntil( DisabledType type = DISABLED_ANY ) const;

	void pauseAllSpecialPowers( const Bool disabling ) const;	
	
	//Checks any timers and clears disabled statii that have expired.
	void checkDisabledStatus();
	
	//When an AIAttackState is over, it needs to clean up any weapons that might be in leech range mode
	//or else those weapons will have unlimited range!
	void clearLeechRangeModeForAllWeapons();
	
	Int getNumConsecutiveShotsFiredAtTarget( const Object *victim) const;

	void setHealthBoxOffset( const Coord3D& offset ) { m_healthBoxOffset = offset; } ///< for special amorphous like angry mob

	void defect( Team *newTeam, UnsignedInt detectionTime );
	void takeOverUnmanned( Object *pilot );	///< an unmanned vehicle gets this infantryman as its driver; he is used up
	void goInvulnerable( UnsignedInt time );
	
	// This is public, since there is no Thing level master setting of Turret stuff.  It is all done in a sleepy hamlet
	// of a module called TurretAI.
	virtual void reactToTurretChange( WhichTurretType turret, Real oldRotation, Real oldPitch );

	// Convenience function for checking certain kindof bits
	Bool isStructure(void) const;
	
	// Convenience function for checking certain kindof bits
	Bool isFactionStructure(void) const;

	// Convenience function for checking certain kindof bits
	Bool isNonFactionStructure(void) const;

	Bool isHero(void) const;

	Bool getReceivingDifficultyBonus() const { return m_isReceivingDifficultyBonus; }
	void setReceivingDifficultyBonus(Bool receive);

	inline UnsignedInt getSafeOcclusionFrame(void) { return m_safeOcclusionFrame; }	//< this is an object specific frame at which it's safe to enable building occlusion.
	inline void	setSafeOcclusionFrame(UnsignedInt frame) { m_safeOcclusionFrame = frame;} 

	// All of our cheating for radars and power go here.
	// This is the function that we now call in becomingTeamMember to adjust our power.
	// If incoming is true, we're working on the incoming player, if its false, we're on the outgoing
	// player. These are friend_s for player.
	void friend_adjustPowerForPlayer( Bool incoming );

protected:

	void setOrRestoreTeam( Team* team, Bool restoring );

	void onDisabledEdge(Bool becomingDisabled);
	// All of our cheating for radars and power go here.


	// snapshot methods
	void crc( Xfer *xfer );
	void xfer( Xfer *xfer );
	void loadPostProcess();

	void handleShroud();
	void handleValueMap();
	void handleThreatMap();

	// NOTE NOTE NOTE -- this is a private method. Do Not Ever Make It Public.
	// If you think you need to make it public, you are wrong. Don't do it.
	// It will go away someday. Yeah, right. Just like GlobalData.
	Module* findModule(NameKeyType key) const;

	Bool didEnterOrExit() const;

	void setID( ObjectID id );
	virtual Object *asObjectMeth() { return this; }
	virtual const Object *asObjectMeth() const { return this; }

	virtual Real calculateHeightAboveTerrain(void) const;		// Calculates the actual height above terrain.  Doesn't use cache.

	void updateTriggerAreaFlags(void);
	void setTriggerAreaFlagsForChangeInPosition(void);
	UnsignedInt enterAreasOnHelper(void);						///< (G139) what of the above is left for the logic thread (MoveLeft)
	static UnsignedInt s_partitionDataSets;					///< (G139) see friend_getPartitionDataSets
	
	/// Look and unlook are protected.  They should be called from Object::reasonToLook.  Like Capture, or death.
	void look();
	void unlook();
	void shroud();
	void unshroud();

	/// value and threat functions are protected, and should only be called from handleValueMap
	void addValue();
	void removeValue();

	void addThreat();
	void removeThreat();

	virtual void reactToTransformChange(const Matrix3D* oldMtx, const Coord3D* oldPos, Real oldAngle);

private:

	// yes, private. No, really. Private. Don't expose.
	enum ObjectPrivateStatusBits
	{
		EFFECTIVELY_DEAD		= (1 << 0),		///< Object is effectively dead
		UNDETECTED_DEFECTOR	= (1 << 1),		///< set to true when I defect from my team; set to false when I attack anything or when time runs out
		CAPTURED						= (1 << 2),		///< set to true if I've been captured, otherwise, its false. (Note: Never becomes false once it's true)
		OFF_MAP							= (1 << 3)		///< set to true if I am known to be OFF the current map.
		// NOTE: Object currently only uses a Byte for this, so if you add status bits, you may need to enlarge that field.
	};

	ObjectID			m_id;												///< this object's unique ID
	ObjectID			m_producerID;								///< object that produced us, if any
	ObjectID			m_builderID;								///< object that is building or has built us (dozers or workers are builders)
	Drawable*			m_drawable;									///< drawable (if any) for this object
	AsciiString		m_name;										///< internal name

	Object *			m_next;
	Object *			m_prev;
	ObjectStatusMaskType		m_status;									///< status bits (see ObjectStatusMaskType)

	GeometryInfo	m_geometryInfo;

	AIGroup*			m_group;								///< if non-NULL, we are part of this group of agents

	// These will last for my lifetime.  I will reuse them and reset them.  The truly dynamic ones are in PartitionManager
	SightingInfo		*m_partitionLastLook;								///< Where and for whom I last looked, so I can undo its effects when I stop
	SightingInfo		*m_partitionRevealAllLastLook;			///< And a seperate look to reveal at a different range if so marked

	SightingInfo	*m_partitionLastShroud;	///< Where and for whom I last shrouded, so I can undo its effects when I stop
	SightingInfo	*m_partitionLastThreat;	///< Where and for whom I last delt with threat, so I can undo its effects when I stop
	SightingInfo	*m_partitionLastValue;	///< Where and for whom I last delt with value, so I can undo its effects when I stop

	Real					m_visionRange;										///< looking range
	Real					m_shroudClearingRange;						///< looking range for shroud ONLY
	Real					m_shroudRange;										///< like looking range, this is how far I shroud others' looks
	Int						m_sightJammerCount;								///< enemy jammers in whose field this stands; above zero its sight shrinks to a few feet

	DisabledMaskType	m_disabledMask;
	UnsignedInt				m_disabledTillFrame[ DISABLED_COUNT ];

	UnsignedInt		m_smcUntil;

	enum { NUM_SLEEP_HELPERS = 8 };
	ObjectRepulsorHelper*					m_repulsorHelper;
	ObjectSMCHelper*							m_smcHelper;
	ObjectWeaponStatusHelper*			m_wsHelper;
	ObjectDefectionHelper*				m_defectionHelper;
	StatusDamageHelper*						m_statusDamageHelper;
	SubdualDamageHelper*					m_subdualDamageHelper;
	TempWeaponBonusHelper*				m_tempWeaponBonusHelper;
	FiringTracker*								m_firingTracker;	///< Tracker is really a "helper" and is included NUM_SLEEP_HELPERS

	// modules
	BehaviorModule**							m_behaviors;	// BehaviorModule, not BehaviorModuleInterface
	mutable Byte									m_specialPowerUpdates;		///< (G168) whether any of them is a special power's update: 0 not looked yet, 1 none, 2 some
	CollideModuleInterface**			m_collides;		///< the m_behaviors that are collide modules, in their order, null-terminated

	// cache these, for convenience
	ContainModuleInterface*				m_contain;
	BodyModuleInterface*					m_body;
  StealthUpdate*                m_stealth;

	AIUpdateInterface*						m_ai;	///< ai interface (if any), cached for handy access. (duplicate of entry in the module array!)
	PhysicsBehavior*							m_physics;	///< physics interface (if any), cached for handy access. (duplicate of entry in the module array!)

	PartitionData*								m_partitionData;	///< our PartitionData
	RadarObject*									m_radarData;				///< radar data
	ExperienceTracker*						m_experienceTracker;	///< Manages experience, gaining levels, and value when killed

	Object*												m_containedBy;					/**< an object can only be contained by at most one
																	other object, this is that object (if present) */
	ObjectID											m_xferContainedByID;	///< xfer uses IDs to store pointers and looks them up after
	UnsignedInt										m_containedByFrame;	///< frame we were contained by m_containedBy

	Real													m_constructionPercent;			///< for objects being built ... this is the amount completed (0.0 to 100.0)
	Real													m_constructionRate;					///< percent gained per logic frame, all builders summed (0 = not measured yet)
	Real													m_constructionRateAccum;		///< percent gained so far in frame m_constructionRateFrame
	UnsignedInt										m_constructionRateFrame;
	UpgradeMaskType								m_objectUpgradesCompleted;	///< Bit field of upgrades locally completed.

	Team*													m_team;								///< team that is current owner of this guy
	AsciiString										m_originalTeamName;		///< team that was the original ("birth") team of this guy
	Color													m_indicatorColor;			///< if nonzero, use this instead of controlling player's color

	Coord3D												m_healthBoxOffset; ///< generally zero, except for special amorphous ones like angry mob
	
	/// @todo srj -- convert to non-DLINK list, after it is once again possible to test the change
	MAKE_DLINK(Object, TeamMemberList)			///< other Things that are members of the same team

	// Weapons & Damage -------------------------------------------------------------------------------------------------
	WeaponSet											m_weaponSet;
	WeaponSetFlags								m_curWeaponSetFlags;
	WeaponBonusConditionFlags			m_weaponBonusCondition;
	Byte													m_lastWeaponCondition[WEAPONSLOT_COUNT];
	Byte													m_setPieceKinds;			///< (G131) SET_PIECE_ bits; not saved, a load sets the team again
	WeaponSetConditionType weaponConditionNow( Int slot, const Weapon *w, UnsignedInt now ) const;	///< (G128) what a slot's model should show

	SpecialPowerMaskType					m_specialPowerBits; ///< bits determining what kind of special abilities this object has access to.

	//////////////////////////////////////< for the non-stacking healers like ambulance and propaganda
	ObjectID m_soleHealingBenefactorID; ///< who is the only other object that can give me this non-stacking heal benefit?
	UnsignedInt m_soleHealingBenefactorExpirationFrame; ///< on what frame can I accept healing (thus to switch) from a new benefactor
	///////////////////////////////////

	// Entered & exited housekeeping.
	enum { MAX_TRIGGER_AREA_INFOS = 5 };
	TTriggerInfo									m_triggerInfo[MAX_TRIGGER_AREA_INFOS];
	UnsignedInt										m_enteredOrExitedFrame;
	ICoord3D											m_iPos;
	
	PathfindLayerEnum							m_layer;							// Layer object is pathing on.
	PathfindLayerEnum							m_destinationLayer;		// Layer of current path goal.

	// User formations.
	FormationID										m_formationID;
	Coord2D												m_formationOffset;

	AsciiString										m_commandSetStringOverride;///< To allow specific object to switch command sets
	
	UnsignedInt										m_safeOcclusionFrame;	///<flag used by occlusion renderer so it knows when objects have exited their production building.

	// --------- BYTE-SIZED THINGS GO HERE
	Bool													m_isSelectable;
	Bool													m_modulesReady;
#if defined(_DEBUG) || defined(_INTERNAL)
	Bool													m_hasDiedAlready;
#endif
	UnsignedByte									m_scriptStatus;					///< status as set by scripting, corresponds to ORed ObjectScriptStatusBits
	UnsignedByte									m_privateStatus;					///< status bits that are never directly accessible to outside world
	Byte													m_numTriggerAreasActive;
	Bool													m_singleUseCommandUsed;
	UnsignedInt										m_listSeq;							///< (G115t) friend_getListSeq; not saved: set again as a load registers the objects in order
	Int														m_rowPlace;							///< (G155) friend_getRowPlace; not saved
	Bool													m_isReceivingDifficultyBonus;

	// (2026-11-25, the 64 player version) the per-player fields last: 64 players' worth is 1.3 KB, and in the middle of the
	// class it pushed every field after it that much further from the ones before
	PlayerMaskType	m_visionSpiedMask;									///< For quick lookup and edge triggered maintenance
	Int							m_visionSpiedBy[MAX_PLAYER_COUNT];  ///< Reference count of having units spied on by players.
	ObjectSeenState	m_seenState[MAX_PLAYER_COUNT];			///< each player's memory of this structure while it is out of their sight

};  // end class Object

#ifdef DEBUG_LOGGING
// describe an object as an AsciiString: e.g. "Object 102 (KillerBuggy) [GLARocketBuggy, owned by player 2 (GLAIntroPlayer)]"
AsciiString DescribeObject(const Object *obj);
#endif // DEBUG_LOGGING

#if defined(_DEBUG) || defined(_INTERNAL)
	#define DEBUG_OBJECT_ID_EXISTS
#else
	#undef DEBUG_OBJECT_ID_EXISTS
#endif

#ifdef DEBUG_OBJECT_ID_EXISTS
extern ObjectID TheObjectIDToDebug;
#endif

#endif // _OBJECT_H_
