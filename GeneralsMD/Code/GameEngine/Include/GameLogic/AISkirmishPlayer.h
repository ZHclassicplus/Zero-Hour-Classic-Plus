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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// AISkirmishPlayer.h
// Computerized opponent
// Author: Michael S. Booth, January 2002

#pragma once

#ifndef _AI_SKIRMISH_PLAYER_H_
#define _AI_SKIRMISH_PLAYER_H_

#include "Common/GameMemory.h"
#include "GameLogic/AIPlayer.h"

class BuildListInfo;	
class SpecialPowerTemplate;


/**
 * The computer-controlled opponent.
 */
class AISkirmishPlayer : public AIPlayer
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( AISkirmishPlayer, "AISkirmishPlayer"  )		

public:	 // AISkirmish specific methods.

	AISkirmishPlayer( Player *p );							///< constructor
	virtual Bool computeSuperweaponTarget(const SpecialPowerTemplate *power, Coord3D *pos, Int playerNdx, Real weaponRadius); ///< Calculates best pos for weapon given radius.

public:	// AIPlayer interface methods.  

	virtual void update();											///< simulates the behavior of a player

	virtual void newMap();											///< New map loaded call.

	/// Invoked when a unit I am training comes into existence
	virtual void onUnitProduced( Object *factory, Object *unit );

	virtual void buildSpecificAITeam(TeamPrototype *teamProto, Bool priorityBuild); ///< Builds this team immediately.

	virtual void buildSpecificAIBuilding(const AsciiString &thingName); ///< Builds this building as soon as possible.

	virtual void buildAIBaseDefense(Bool flank); ///< Builds base defense on front or flank of base.

	virtual void buildAIBaseDefenseStructure(const AsciiString &thingName, Bool flank); ///< Builds base defense on front or flank of base.

	virtual void recruitSpecificAITeam(TeamPrototype *teamProto, Real recruitRadius); ///< Builds this team immediately.

	virtual Bool isSkirmishAI(void) {return true;}

	virtual Bool checkBridges(Object *unit, Waypoint *way);

	virtual Player *getAiEnemy(void);	///< Solo AI attacks based on scripting.  Only skirmish auto-acquires an enemy at this point.  jba.
	virtual const Player *lookAtAiEnemy( void ) const { return m_currentEnemy; }		///< (G568)

	/** (G107, rules generation 18) In a local fight - a map with more than 24 start spots, EA's AI - where a team this AI's
		* scripts send to guard the map's CombatZone guards instead: the post half way to its enemy's start spot, and how far
		* out.  FALSE without local fights or without an enemy, and the team guards the area as before. */
	virtual Bool getFrontToGuard( Coord3D *post, Real *radius );

	/** B4: where to send an attack, off the engine's own influence map instead of at the geometric
		* centre of the enemy's buildings - which is the middle of his base and so the middle of his
		* guns.  FALSE when this AI has not seen anything worth attacking yet. */
	Bool influenceMapAttackGoal(Coord3D *goal);

protected:

	// snapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

	virtual Real getBuildRateScale( void );
	virtual void doBaseBuilding(void);
	virtual void checkReadyTeams(void);
	virtual void checkQueuedTeams(void);
	virtual void doTeamBuilding(void);
	virtual Object *findDozer(const Coord3D *pos);
	virtual void queueDozer(void);

protected:

	virtual Bool selectTeamToBuild( void );			///< determine the next team to build
	virtual Bool selectTeamToReinforce( Int minPriority );			///< determine the next team to reinforce
	virtual Bool startTraining( WorkOrder *order, Bool busyOK, AsciiString teamName);	///< find a production building that can handle the order, and start building

	virtual Bool isAGoodIdeaToBuildTeam( TeamPrototype *proto );		///< return true if team should be built
	virtual void processBaseBuilding( void );		///< do base-building behaviors
	virtual void processTeamBuilding( void );		///< do team-building behaviors

protected:
	void adjustBuildList(BuildListInfo *list);
	Int getMyEnemyPlayerIndex(void);
	void acquireEnemy(void);
	void acquireEnemyRetail(void);	///< EA's acquireEnemy, for a seat that plays EA's AI (!runsOwnAI)
	void acquireEnemyEA(void);			///< EA's choice itself, gang-up penalty and all
	Bool localFights(void);					///< (G107) this AI fights its neighbours: rules generation 18, more than 24 start spots, EA's AI
	virtual Bool usesHomeBuildArea(void);	///< (G120) rules generation 35, more than 24 start spots
	void acquireEnemyLocal(void);		///< (G107) the nearest enemy that can still build, kept until it cannot
	void placeFront(void);					///< (G107) the post half way to the enemy's start spot, and its radius
	void moveFrontGuards(void);			///< (G107) the units guarding the old post go to the new one
	void doSurrender(void);			///< say GG and give up once the match is lost beyond recovery
	void doGGQuit( UnsignedInt now );	///< (G94) dozer hunted and nothing that makes an army: GG, and quit
	// (G125, rules generation 38) the free sites: a start spot nobody stands on any more, taken and built up as a second start
	Bool freeSitesOn(void);					///< rules generation 38 and the local fights (EA's AI, more than 24 start spots)
	void doFreeSites(void);					///< every 10 seconds: let go of a site lost, ask for a held site's next piece, take a new one
	Bool claimFreeSite(Int site, const Coord3D *spot, Int ground);	///< lay the side's build list at the spot, on the end of its own
	void letFreeSiteGo(Int site, UnsignedInt held);	///< its entries there named let go, and built no more
	Bool driveFreeSite(Int site, UnsignedInt now);	///< ask for the site's next piece; FALSE when it has none left to ask for
	Bool freeSiteStands(Int site, const Coord3D *spot);	///< (G125c) something of its own stands at the site: nearer it than its start or another site
	Bool freeSiteBaseUp(Int site);	///< (G125c) the site's command centre, barracks and war factory put up, or given up
	Bool startFreeSitePiece( Int site, BuildListInfo *info, Bool *shutOut = NULL );	///< a dozer puts the piece up now, when the money and the spot allow
	void frontsToNewSites(void);		///< the local fighters whose enemy is this player place their post again
	Real nearestLocalFightSpots(Player *theirs, Coord3D *home, Coord3D *there);	///< (G125) the nearest pair of the two players' spots

protected:
	Int m_curFrontBaseDefense; // First is 0.
	Int m_curFlankBaseDefense; // First is 0.
	Real m_curFrontLeftDefenseAngle;
	Real m_curFrontRightDefenseAngle;
	Real m_curLeftFlankLeftDefenseAngle;
	Real m_curLeftFlankRightDefenseAngle;
	Real m_curRightFlankLeftDefenseAngle;
	Real m_curRightFlankRightDefenseAngle;

	UnsignedInt m_frameToCheckEnemy;
	Player			*m_currentEnemy;

	UnsignedInt m_hopelessSinceFrame;		///< first check of the current hopeless stretch, 0 while there is hope
	UnsignedInt m_surrenderFrame;				///< GG said; give up on this frame.  0 until then

	// (G107) the local fight: the post its CombatZone guards hold, how far out they guard, the enemy (player index) it was
	// placed for, -1 before there is one; and the post they still stand at while their move to a new one waits for update
	Coord3D m_frontPost;
	Real m_frontRadius;
	Int m_frontEnemy;
	Bool m_frontMovePending;
	Coord3D m_frontOldPost;
	Bool m_localFightsKnown;		///< localFights worked out: it follows from the map and the rules, so a load works it out again
	Bool m_localFights;
	Bool m_bigMapKnown;					///< (G120) m_bigMap worked out (more than 24 start spots); follows from the map, not saved
	Bool m_bigMap;

};

#endif // _AI_SKIRMISH_PLAYER_H_



