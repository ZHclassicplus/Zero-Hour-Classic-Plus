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

// AISkirmishPlayer.cpp
// Computerized opponent
// Author: Michael S. Booth, January 2002

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine


#include "Common/GameMemory.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/BuildAssistant.h"
#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/WellKnownKeys.h"
#include "Common/Xfer.h"
#include "Common/Recorder.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ControlBar.h"				// (G94) TheCommandStore: what a building can make
#include "Common/LogicThread.h"					// (G94) the chat line after the tick
#include "GameNetwork/GameInfo.h"					// (G94) RULES_GENERATION_G94
#include "GameLogic/VictoryConditions.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/AISkirmishPlayer.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIGuard.h"				// (G107) GUARD_RADIUS_MAX
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/DozerAIUpdate.h"
#include "GameLogic/Module/RebuildHoleBehavior.h"
#include "GameLogic/Module/SupplyTruckAIUpdate.h"	// (G125c) a worker fetching supplies is no builder
#include "GameLogic/Module/UpdateModule.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameClient/TerrainVisual.h"
#include <map>							// (G125) the free sites' holders	

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

#define USE_DOZER 1	 



///////////////////////////////////////////////////////////////////////////////////////////////////
// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

AISkirmishPlayer::AISkirmishPlayer( Player *p ) :	AIPlayer(p), 
m_curFlankBaseDefense(0),
m_curFrontBaseDefense(0),
m_curFrontLeftDefenseAngle(0),
m_curFrontRightDefenseAngle(0),
m_curLeftFlankLeftDefenseAngle(0),
m_curLeftFlankRightDefenseAngle(0),
m_curRightFlankLeftDefenseAngle(0),
m_curRightFlankRightDefenseAngle(0),
m_frameToCheckEnemy(0),
m_currentEnemy(NULL),
m_hopelessSinceFrame(0),
m_surrenderFrame(0),
m_frontRadius(0.0f),
m_frontEnemy(-1),
m_frontMovePending(FALSE),
m_localFightsKnown(FALSE),
m_localFights(FALSE),
m_bigMapKnown(FALSE),
m_bigMap(FALSE)

{
	m_frontPost.zero();
	m_frontOldPost.zero();
	m_frameLastBuildingBuilt = TheGameLogic->getFrame();
	p->setCanBuildUnits(true); // turn on ai production by default.

	//
	// Role is rolled once and kept for the whole match.  Sins is explicit that its AI does not flip
	// personality mid-game, and that consistency is what makes an opponent readable and therefore
	// counterable - an AI that turtles for ten minutes and then rushes is not deep, it is noise.
	// GameLogicRandomValue, so a replay rolls the same one.  Rolled here rather than in AIPlayer's
	// constructor so a Challenge or mission opponent leaves the logic random stream as retail did;
	// nothing between the two constructors draws, so a skirmish rolls on the same draw as before.
	// A seat that plays EA's AI (a player's own map, or one that scripts its seats) does not roll at
	// all: retail had no role and drew nothing here.  The sides list is read before the players are
	// made, so runsOwnAI() already knows, and in this body isSkirmishAI() is this class's.
	//
	if (runsOwnAI()) {
		m_role = (GameLogicRandomValue( 0, AIROLE_COUNT - 1 ) == 0) ? AIROLE_AGGRESSIVE : AIROLE_DEFENSIVE;
	}
}

AISkirmishPlayer::~AISkirmishPlayer()
{
	clearTeamsInQueue();
}


// (G97) AIPlayer.cpp: one site at a time on a spot EA's scripts asked for
const Object *AI_siteGoingUpBeside( Player *player, const BuildListInfo *waiting, Real *distance );
Bool AI_isMirrorMadnessMap( void );

#ifdef DEBUG_LOGGING
// (G97) logging only: the requests a site held, so the log says when each was held and when it went up
struct OneSiteHeld { const BuildListInfo *info; Int player; UnsignedInt since; Real x, y; };
static std::vector<OneSiteHeld> s_oneSiteHeld;
static UnsignedInt s_oneSiteLastFrame = 0;
static Int s_oneSiteLines = 0;
static void oneSiteNote( Player *player, const BuildListInfo *info, const ThingTemplate *plan, const Object *site, Real away, Bool built )
{
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( frame < s_oneSiteLastFrame )
	{
		s_oneSiteHeld.clear();		// another match
		s_oneSiteLines = 0;
	}
	s_oneSiteLastFrame = frame;
	const Int who = player->getPlayerIndex();
	size_t k = 0;
	while( k < s_oneSiteHeld.size() && !( s_oneSiteHeld[ k ].info == info && s_oneSiteHeld[ k ].player == who &&
			s_oneSiteHeld[ k ].x == info->getLocation()->x && s_oneSiteHeld[ k ].y == info->getLocation()->y ) )
		++k;
	if( built )
	{
		if( k < s_oneSiteHeld.size() )
		{
			if( s_oneSiteLines++ < 600 )
				DEBUG_LOG(( "AI ONE SITE frame %u player %d puts up '%s' at (%.0f,%.0f), held since frame %u (%u frames)\n",
					frame, who, plan->getName().str(), info->getLocation()->x, info->getLocation()->y, s_oneSiteHeld[ k ].since,
					frame - s_oneSiteHeld[ k ].since ));
			s_oneSiteHeld.erase( s_oneSiteHeld.begin() + k );
		}
		return;
	}
	if( k < s_oneSiteHeld.size() )
		return;		// held already, told already
	if( s_oneSiteHeld.size() < 1024 )
	{
		OneSiteHeld held = { info, who, frame, info->getLocation()->x, info->getLocation()->y };
		s_oneSiteHeld.push_back( held );
	}
	if( s_oneSiteLines++ < 600 )
		DEBUG_LOG(( "AI ONE SITE frame %u player %d holds '%s' at (%.0f,%.0f): '%s' %d still going up %.0f away\n",
			frame, who, plan->getName().str(), info->getLocation()->x, info->getLocation()->y,
			site->getTemplate()->getName().str(), (Int)site->getID(), away ));
}
#endif

/**
 * Build our base.
 */
void AISkirmishPlayer::processBaseBuilding( void )
{
	//
	// Refresh base buildings. Scan through list, if a building is missing,
	// rebuild it, unless it's rebuild count is zero.
	//
	// A Hard AI in the dark does not wait out the structure timer for its power plant: a USA whose plants a
	// superweapon took sat dark for two minutes of logic frames with a plant asked for and money coming in.
	// Once a second rather than every frame, because a pass walks the whole plan.
	const Bool darkRush = runsOwnAI() && getSkillProfile()->m_economyBuildings && !m_player->getEnergy()->hasSufficientPower() &&
		TheGameLogic->getFrame() % LOGICFRAMES_PER_SECOND == 0;
	if (m_readyToBuildStructure || darkRush)
	{
		const ThingTemplate *bldgPlan=NULL;
		BuildListInfo	*bldgInfo = NULL;
		Bool isPriority = false;
		// and a Tech AI from Medium up, whose whole plan is the tree and the superweapon at its top, and a
		// GLA Air one, whose SCUD Storm stands in for the air force it cannot build
		const Bool rushBigGuns = runsOwnAI() && (getSkillProfile()->m_economyBuildings ||
			(m_persona != AIPERSONA_NORMAL && m_skillLevel >= AISKILL_MEDIUM && superweaponIsPlan()));
		Bool rushTaken = false;
		// With the purchase queue the priority entries are taken by its score, the first of the best in
		// list order, so an early drop zone does not wait behind the scripts' bunkers.
		const Bool byScore = purchaseQueueOn();
		const Bool earlyGame = TheGameLogic->getFrame() < AI_PURCHASE_EARLY_FRAMES;
		Int bldgScore = 0;
		Object *bldg = NULL;
		const ThingTemplate *powerPlan=NULL;
		BuildListInfo	*powerInfo = NULL;
		Bool isUnderPowered = !m_player->getEnergy()->hasSufficientPower();
		const Bool powerThin = isPowerThin();
		Bool powerUnderConstruction = false;
		// (G97, 2026-12-19: the timers piled on one spot by a dock) EA's own AI puts up one site at a time on a
		// spot its scripts asked for: a request with a site of the same building still going up beside it (or any site
		// on its very spot) is not this pass's pick, and waits until that one stands (AI_siteGoingUpBeside)
		const Bool oneSite = !runsOwnAI() && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G97 &&
			TheRecorder->isMultiplayer();
		for( BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext() )
		{
			AsciiString name = info->getTemplateName();
			if (name.isEmpty()) continue;
			const ThingTemplate *curPlan = TheThingFactory->findTemplate( name );
			if (!curPlan) {																											 
				DEBUG_LOG(("*** ERROR - Build list building '%s' doesn't exist.\n", name.str()));
				continue;
			}
			bldg = TheGameLogic->findObjectByID( info->getObjectID() );	
			// check for hole.
			if (info->getObjectID() != INVALID_ID) {
				// used to have a building.
				Object *bldg = TheGameLogic->findObjectByID( info->getObjectID() );
				if (bldg==NULL) {
					// got destroyed.
					ObjectID priorID;
					priorID = info->getObjectID();
					info->setObjectID(INVALID_ID);
					info->setObjectTimestamp(TheGameLogic->getFrame()+1);
					// Scan for a GLA hole.	KINDOF_REBUILD_HOLE
					AIPlayer::profileBaseSubBegin();
					Object *obj;
					for( obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() ) {
						if (!obj->isKindOf(KINDOF_REBUILD_HOLE)) continue;
						RebuildHoleBehaviorInterface *rhbi = RebuildHoleBehavior::getRebuildHoleBehaviorInterfaceFromObject( obj );
						if( rhbi ) {
							ObjectID spawnerID = rhbi->getSpawnerID();
							if (priorID == spawnerID) {
								DEBUG_LOG(("AI Found hole to rebuild %s\n", curPlan->getName().str()));
								info->setObjectID(obj->getID());
								break;
							}
						}
 					}
					AIPlayer::profileBaseSubEnd( AIPlayer::BASE_SUB_HOLE );
					// The hole rebuilds it by itself.  The bldg this pass tests further down is the outer
					// one, still the null lookup of the dead building, so the entry went on to be picked
					// for a dozer as well and a second copy went up beside the hole.
					if (info->getObjectID() != INVALID_ID) {
						continue;
					}
				}	else {
					if (bldg->getControllingPlayer() == m_player) {
						// Check for built or dozer missing.
						if( bldg->getStatusBits().test( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
						{
							// a site its dozers cannot reach, or die on the way to, is cancelled for the money;
							// EA's AI waits on it for ever, as retail did
							if (runsOwnAI() && watchSite(info, bldg)) {
								continue;
							}
							if (bldg->isKindOf(KINDOF_FS_POWER) && !bldg->isKindOf(KINDOF_CASH_GENERATOR))
							{
								powerUnderConstruction = true;
							}
							// make sure dozer is working on him.
							ObjectID builder = bldg->getBuilderID();
							Object* myDozer = TheGameLogic->findObjectByID(builder);
              
              if (myDozer && ( myDozer->getControllingPlayer() != m_player || myDozer->isDisabledByType( DISABLED_UNMANNED ) ) )
              {//I don't expect this dozer to work well with me.
                myDozer = NULL;
                bldg->setBuilder( NULL );
              }

							if (myDozer==NULL) {
								DEBUG_LOG(("AI's Dozer got killed (or captured).  Find another dozer.\n"));
								queueDozer();
 								myDozer = findDozer(bldg->getPosition());
								if (myDozer==NULL || myDozer->getAI()==NULL) {
									continue;
								}
								myDozer->getAI()->aiResumeConstruction(bldg, CMD_FROM_AI);
							}	else {
								// make sure he is building.
								myDozer->getAI()->aiResumeConstruction(bldg, CMD_FROM_AI);
							}
						}
					} else {
						// oops, got captured.
						info->setObjectID(INVALID_ID);
						info->setObjectTimestamp(TheGameLogic->getFrame()+1);
					}	
				}
			}
			if (info->getObjectID()==INVALID_ID && info->getObjectTimestamp()>0) {
				// this object was built at some time, and got destroyed at or near objectTimestamp.
				// Wait a few seconds before initiating a rebuild.
				if (info->getObjectTimestamp()+TheAI->getAiData()->m_rebuildDelaySeconds*LOGICFRAMES_PER_SECOND > TheGameLogic->getFrame()) {
					continue;
				}	else {
					DEBUG_LOG(("Enabling rebuild for %s\n", info->getTemplateName().str()));
					info->setObjectTimestamp(0); // ready to build.
				}
			}
			if (bldg) {
				continue; // already built.
			}
			// A second war factory, barracks or airfield of the plan's waits until the ones standing
			// fall behind their queues, as an extra one would.  Only for the fork's AI: the queues are
			// sampled by its doSpending, so EA's would wait on a sample that never comes.
			// The factory that founds a base on an empty start position is not an extra one: held here,
			// a Hard GLA's Arms Dealer waited from frame 26175 to the end of the match behind one still
			// going up at home.
			if (runsOwnAI() && holdsExtraFactory(curPlan) && !(info->isPriorityBuild() && onEmptyStart(info->getLocation()))) {
				continue;
			}
			// The safety check below is a range query over everything near the spot, most of a
			// millisecond each late in a 4v4, and it ran for every unbuilt entry on every pass (36 of
			// them, 28ms, in one frame). An entry that cannot change what this pass picks skips it.
			// A priority entry whose prerequisite is not standing yet was taken all the same, and
			// buildObjectNow refused it on every pass, so nothing queued behind it went up either: a
			// China AI asked for a bunker before its barracks and sat on 35,000 until frame 8116.
			// A Hard AI puts its superweapon and the tech building it needs ahead of every other priority
			// entry: the scripts keep seven to twenty of those waiting through a match, one goes up a
			// pass, and a tech building asked for at frame 1932 was still in that queue at 30000.
			// A power plant jumps it as well once the margin is thin: the plant doPower asked for ahead
			// of an outage waited 45 seconds in that queue and the base went dark before it was started.
			// A silo whose missile is silenced is no superweapon and is not rushed.
			const Bool rushThis = rushBigGuns && (IsSuperweaponInMatch(curPlan) || curPlan->isKindOf(KINDOF_FS_ADVANCED_TECH) ||
				(powerThin && curPlan->isKindOf(KINDOF_FS_POWER) && !curPlan->isKindOf(KINDOF_CASH_GENERATOR)));
			const AIPurchaseKind planKind = purchaseKindOf(curPlan);
			const Int planScore = byScore ? aiPurchaseScore(planKind, earlyGame) +
				(m_persona != AIPERSONA_NORMAL ? personaWeights().m_buy[planKind] + personaBuildingScore(curPlan) : 0) : 0;
			Bool couldBePriority = info->isPriorityBuild() &&
				(!isPriority || (rushThis && !rushTaken) || planScore > bldgScore) && m_player->canBuild(curPlan);
			if (couldBePriority && oneSite) {
				Real away = 0.0f;
				const Object *site = AI_siteGoingUpBeside(m_player, info, &away);
				if (site != NULL && !AI_isMirrorMadnessMap()) {
#ifdef DEBUG_LOGGING
					oneSiteNote(m_player, info, curPlan, site, away, FALSE);
#endif
					couldBePriority = FALSE;
				}
			}
			const Bool couldBePower = powerPlan==NULL && curPlan->isKindOf(KINDOF_FS_POWER) &&
				!curPlan->isKindOf(KINDOF_CASH_GENERATOR) && (isUnderPowered || info->isAutomaticBuild());
			// The rest of the plan, unasked: a seat its map scripts builds what the scripts ask and the
			// power, as retail's did, or an Art of Defense GLA puts up a base and leaves its waves.
			const Bool couldBeBuilt = runsOwnAI() && bldgPlan==NULL && info->isAutomaticBuild() && info->isBuildable();
			// EA's AI walked every entry on, and short of power an automatic one with no free dozer
			// queues one below; that entry keeps going for it, so the dozer comes when retail's did.
			const Bool retailDozerAsk = !runsOwnAI() && isUnderPowered && info->isAutomaticBuild();
			if (!couldBePriority && !couldBePower && !couldBeBuilt && !retailDozerAsk) {
				continue;
			}
			// Make sure it is safe to build here.
			AIPlayer::profileBaseSubBegin();
			const Bool locationSafe = isLocationSafe(info->getLocation(), curPlan);
			AIPlayer::profileBaseSubEnd( AIPlayer::BASE_SUB_SAFE );
			if (!locationSafe) {
				continue;
			}
			if (couldBePriority) {
				// Always take priority build, unless we already have priority build.
				bldgPlan = curPlan;
				bldgInfo = info;
				isPriority = true;
				rushTaken = rushThis;
				bldgScore = planScore;
			}
			if (curPlan->isKindOf(KINDOF_FS_POWER)) {
				if (powerPlan==NULL && !curPlan->isKindOf(KINDOF_CASH_GENERATOR)) {
					if (isUnderPowered || info->isAutomaticBuild()) {
						powerPlan = curPlan;
						powerInfo = info;
					}
				}
			}
			if (!info->isAutomaticBuild()) {
				continue; // marked to not build automatically.
			}
			AIPlayer::profileBaseSubBegin();
			Object *dozer = findDozer(info->getLocation());
			AIPlayer::profileBaseSubEnd( AIPlayer::BASE_SUB_FINDDOZER );
			if (dozer==NULL) {
				if (isUnderPowered) {
					queueDozer();
				}
				continue;
			}
			// this used to test bldgPlan, which is still NULL for anything but a priority build at
			// this point - and canMakeUnit(dozer, NULL) is CANMAKE_NO_PREREQ, so every
			// AutomaticallyBuild entry hit the continue below and the AI only ever built what its
			// scripts marked priority (plus the forced power plant).
			AIPlayer::profileBaseSubBegin();
			const CanMakeType canMake = TheBuildAssistant->canMakeUnit(dozer, curPlan);
			AIPlayer::profileBaseSubEnd( AIPlayer::BASE_SUB_CANMAKE );
			if (canMake!=CANMAKE_OK) {
				if (info->isBuildable()) {
					AsciiString bldgName = info->getTemplateName();
					bldgName.concat(" - Dozer unable to build - money or technology missing.");
					TheScriptEngine->AppendDebugMessage(bldgName, false);
				}
				continue;
			}
			// check if this building has any "rebuilds" left.  EA's test above read bldgPlan, so this
			// never took anything for retail; EA's AI still builds only what is asked and the power.
			if (info->isBuildable() && runsOwnAI())
			{
				if (bldgPlan == NULL) {
					bldgPlan = curPlan;
					bldgInfo = info;
				}
			}
		}
		if (powerPlan && powerInfo && !powerPlan->isEquivalentTo(bldgPlan)) {
			if (!powerUnderConstruction) {
				bldgPlan = powerPlan;
				bldgInfo = powerInfo;
				DEBUG_LOG(("Forcing build of power plant.\n"));
			}
		}
		if (!m_readyToBuildStructure && bldgPlan != powerPlan) {
			bldgPlan = NULL;		// the timer is only skipped for the power plant
		}
		if (bldgPlan && bldgInfo) {
#ifdef USE_DOZER
			// dozer-construct the building
			AIPlayer::profileBaseSubBegin();
			bldg = buildStructureWithDozer(bldgPlan, bldgInfo);
			AIPlayer::profileBaseSubEnd( AIPlayer::BASE_SUB_BUILD );
			// store the object with the build order
			if (bldg)
			{
#ifdef DEBUG_LOGGING
				if (!s_oneSiteHeld.empty())
					oneSiteNote(m_player, bldgInfo, bldgPlan, NULL, 0.0f, TRUE);		// (G97) logging only
#endif
				bldgInfo->setObjectID( bldg->getID() );
				bldgInfo->decrementNumRebuilds();

				m_readyToBuildStructure = false;
				m_structureTimer = computeStructureDelay();
				m_frameLastBuildingBuilt = TheGameLogic->getFrame();
				// only build one building per delay loop
			} // bldg built

#else
			// force delay between rebuilds
			if (TheGameLogic->getFrame() - m_frameLastBuildingBuilt < framesToBuild) 
			{
				m_buildDelay = framesToBuild - (TheGameLogic->getFrame() - m_frameLastBuildingBuilt); 
				return;
			}	else {
				// building is missing, (re)build it
				// deduct money to build, if we have it
				Int cost = bldgPlan->calcCostToBuild( m_player );
				if (m_player->getMoney()->countMoney() >= cost)
				{
					// we have the money, deduct it
					m_player->getMoney()->withdraw( cost );

					// inst-construct the building
					bldg = buildStructureNow(bldgPlan, info, NULL);
					// store the object with the build order
					if (bldg)
					{
						info->setObjectID( bldg->getID() );
						info->decrementNumRebuilds();

						m_readyToBuildStructure = false;
						m_structureTimer = computeStructureDelay();
						m_frameLastBuildingBuilt = TheGameLogic->getFrame();
						// only build one building per delay loop
						break;
					} // bldg built
				} // have money
			} // rebuild delay ok
#endif
		}
	}
}

/**
 * Invoked when a unit I am training comes into existence
 */
void AISkirmishPlayer::onUnitProduced( Object *factory, Object *unit )
{
	AIPlayer::onUnitProduced(factory, unit);
}

/**
 * Search the computer player's buildings for one that can build the given request
 * and start training the unit.
 * If busyOK is true, it will queue a unit even if one is building.  This lets 
 * script invoked teams "push" to the front of the queue.
 */
Bool AISkirmishPlayer::startTraining( WorkOrder *order, Bool busyOK, AsciiString teamName)
{
	Object *factory = findFactory(order->m_thing, busyOK);
	if( factory )
	{
		ProductionUpdateInterface *pu = factory->getProductionUpdateInterface();
		if (pu && buyUnit( pu, order->m_thing, purchaseKindOf( order->m_thing ) )) {
			order->m_factoryID = factory->getID(); 
			if (TheGlobalData->m_debugAI) {
				AsciiString teamStr = "Queuing ";
				teamStr.concat(order->m_thing->getName());
				teamStr.concat(" for ");
				teamStr.concat(teamName);
				TheScriptEngine->AppendDebugMessage(teamStr, false);
			}
			return true;
		}
	}  // end if

	return FALSE;

}


/**
 * Check if this team is buildable, doesn't exceed maximum limits, meets conditions, and isn't under construction.
 */
Bool AISkirmishPlayer::isAGoodIdeaToBuildTeam( TeamPrototype *proto )
{
	// Check condition.
	if (!proto->evaluateProductionCondition()) {
		return false;
	}

	// the hacker cap and the hoard are the fork's AI; EA's builds what its scripts ask, as many as the data says
	if (runsOwnAI() && hasEnoughMoneyUnitsFor(proto)) {
		return false;
	}
	// check build limit, which a hoard raises for attack teams; defence teams keep the data's, and so do
	// the guard teams the scripts never send, or a rich AI stood four copies of its tunnel guards at home
	const TeamTemplateInfo *info = proto->getTemplateInfo();
	Int allowedInstances = info->m_maxInstances;
	if (!info->m_isBaseDefense && !info->m_isPerimeterDefense && aiTeamAttacks(info)) {
		allowedInstances = aiHoardAllowedTeamInstances( allowedInstances, m_player->getMoney()->countMoney(),
																										hoardThreshold() );
	}
	if (proto->countTeamInstances() >= allowedInstances){
		if (TheGlobalData->m_debugAI) {	
			AsciiString str;
			str.format("Team %s not chosen - %d already exist.", proto->getName().str(), proto->countTeamInstances());
			TheScriptEngine->AppendDebugMessage(str, false);
		}
		return false;	// Max already built.
	}

	for ( DLINK_ITERATOR<TeamInQueue> iter = iterate_TeamBuildQueue(); !iter.done(); iter.advance())
	{
		TeamInQueue *team = iter.cur();
		if (team->m_team->getPrototype() == proto) {
			return false; // currently building one of these.
		}
	}
	Bool needMoney;
	if (!isPossibleToBuildTeam( proto, true, needMoney)) {
		if (TheGlobalData->m_debugAI) {	
			AsciiString str;
			if (needMoney) {
				str.format("Team %s not chosen - Not enough money.", proto->getName().str());
			} else {
				str.format("Team %s not chosen - Factory/tech missing or busy.", proto->getName().str());
			}
			TheScriptEngine->AppendDebugMessage(str, false);
		}
		return false;
	}
	return true;
}

/**
 * See if any existing teams need reinforcements, and have higher priority.
 */
Bool AISkirmishPlayer::selectTeamToReinforce( Int minPriority )
{
	return AIPlayer::selectTeamToReinforce(minPriority);
}

/**
 * Determine the next team to build.  Return true if one was selected.
 */
Bool AISkirmishPlayer::selectTeamToBuild( void )
{
	return AIPlayer::selectTeamToBuild();	
}

/** 
	Build a specific building.  
	*/
void AISkirmishPlayer::buildSpecificAIBuilding(const AsciiString &thingName)
{
	//
	Bool found = false;
	Bool foundUnbuilt = false;
	for( BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext() )
	{
		if (info->getTemplateName()==thingName) 
		{
			AsciiString name = info->getTemplateName();
			if (name.isEmpty()) continue;
			const ThingTemplate *bldgPlan = TheThingFactory->findTemplate( name );
			if (!bldgPlan) {																											 
				DEBUG_LOG(("*** ERROR - Build list building '%s' doesn't exist.\n", name.str()));
				continue;
			}
			Object *bldg = TheGameLogic->findObjectByID( info->getObjectID() );
			found = true;
			if (bldg) {
				continue; // already built.
			}
			if (info->isPriorityBuild()) {
				continue; // already marked for priority build.
			}
			foundUnbuilt = true;
			info->markPriorityBuild();
			break;
		}
	}	
	if (foundUnbuilt) {
		m_buildDelay = 0;
		AsciiString buildingStr = "Queueing building '";
		buildingStr.concat(thingName);
		buildingStr.concat("' for construction.");
		TheScriptEngine->AppendDebugMessage(buildingStr, false); 
	}	else if (found) {
		AsciiString buildingStr = "Warning - all instances of building '";
		buildingStr.concat(thingName);
		buildingStr.concat("' are already built or queued for build, not queueing.");
		TheScriptEngine->AppendDebugMessage(buildingStr, false); 
	}	else {
		AsciiString buildingStr = "Error - could not find building '";
		buildingStr.concat(thingName);
		buildingStr.concat("' in the building template list.");
		TheScriptEngine->AppendDebugMessage(buildingStr, false); 
	}
}



/** 
	Gets the player index of my enemy.  
	*/
Int AISkirmishPlayer::getMyEnemyPlayerIndex(void) {
	Int playerNdx;
	if (m_currentEnemy) {
		return m_currentEnemy->getPlayerIndex();
	}
	// For now, return first human player, as there should only be one. jba
	for (playerNdx=0; playerNdx<ThePlayerList->getPlayerCount(); playerNdx++) {
		if (ThePlayerList->getNthPlayer(playerNdx)->getPlayerType() == PLAYER_HUMAN) {
			break;
		}
	}
	return playerNdx;
}

/** 
	Get the AI's enemy.  Recalc if it has been a while (5 seconds.)  
*/
//----------------------------------------------------------------------------------------------------------
/** Where to send an attack, off the engine's own influence map.
	*
	* This is B4: the map is already there, per player, with cash and threat per cell, with a query
	* API and even an in-game debug view - and until now its only users were two script actions.  The
	* C++ AI never touched it, and aimed every attack at the geometric centre of the enemy's
	* buildings, which is the middle of his base and therefore the middle of his defences.
	*
	* The enemy's most valuable cell is where his economy is, which is usually not where his guns
	* are.  Fog-masked, so it is somewhere this AI has actually seen; FALSE means it has not looked
	* yet and the caller keeps the old aim point.
	*
	* Hard's alone, and only where the map has no approach path to take: with one the attack goes down
	* the road chooseApproachLabel picks instead, since aiming at the money walked past the army.  See the
	* note on useInfluenceMapForAttackLane in AI.cpp.  This is the engine's cash layer, not AIInfluenceMap.
	*/
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::influenceMapAttackGoal( Coord3D *goal )
{
	// EA's AI aims at the middle of the buildings, as retail did
	if( !runsOwnAI() || !getSkillProfile()->m_useInfluenceMapForAttackLane )
		return FALSE;
	if( ThePartitionManager == NULL || goal == NULL )
		return FALSE;

	Coord3D found;
	if( !ThePartitionManager->getMostValuableVisibleLocation( m_player->getPlayerIndex(), ALLOW_ENEMIES,
																													 VOT_CashValue, &found ) )
		return FALSE;

	goal->x = found.x;
	goal->y = found.y;
	goal->z = TheTerrainLogic->getGroundHeight( goal->x, goal->y );
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------
/** EA's acquireEnemy as it shipped, for a seat that plays EA's AI.  Its quirks are the point: the
	* crippled enemy pushed to half the map, the gang-up penalty counting this AI's own pick, the
	* "attacking me" nudge going to whoever else is targeted, and the bounds read through the fog. */
//----------------------------------------------------------------------------------------------------------
void AISkirmishPlayer::acquireEnemyRetail(void)
{
	// (G107) on a big map in a match of rules generation 18 or later, the neighbours' fight instead
	if (localFights()) {
		acquireEnemyLocal();
		return;
	}
	acquireEnemyEA();
}

/// EA's choice itself, gang-up penalty and all: acquireEnemyRetail's, and a local fight's once no enemy can build
void AISkirmishPlayer::acquireEnemyEA(void)
{
	Player *bestEnemy = NULL;
	Real bestDistanceSqr = HUGE_DIST*HUGE_DIST;

	if (m_currentEnemy) {
		Bool inBadShape = !m_currentEnemy->hasAnyUnits() || !m_currentEnemy->hasAnyBuildFacility();
		if (!inBadShape) return;
	}

	// look for the closest enemy.
	Int i;
	for (i=0; i<ThePlayerList->getPlayerCount(); i++) {
		Player *curPlayer = ThePlayerList->getNthPlayer(i);
		if (m_player->getRelationship(curPlayer->getDefaultTeam()) == ENEMIES) {
			if (curPlayer->hasAnyObjects()==false) continue; // not much of an enemy.
			// ok, we got an enemy;
			// If a player is out of units, or out of build facilities, we can lower his priority.
			Bool inBadShape = !curPlayer->hasAnyUnits() || !curPlayer->hasAnyBuildFacility();

			Coord3D enemyPos = m_baseCenter;
			Region2D bounds;
			getPlayerStructureBounds(&bounds, i);
			enemyPos.x = bounds.lo.x + bounds.width()/2;
			enemyPos.y = bounds.lo.y + bounds.height()/2;
			Real curDistSqr = sqr(enemyPos.x-m_baseCenter.x) + sqr(enemyPos.y-m_baseCenter.y);

			//Fudge for in bad shape.	 If an enemy is crippled, concentrate on the other ones.
			if (inBadShape) {
				curDistSqr = HUGE_DIST*HUGE_DIST*0.5f;
			}
			// See if other ai's are attacking this target.
			// We don't want the ai's to gang up on one enemy.
			Int k;
			for (k=0; k<ThePlayerList->getPlayerCount(); k++) {
				if (k==i) continue;  // don't count self.
				Player *somePlayer = ThePlayerList->getNthPlayer(k);
				if (somePlayer->isSkirmishAIPlayer() && (somePlayer->getCurrentEnemy()==curPlayer)) {
					// Some ai is already targeting this guy.  Add a distance penalty.
					curDistSqr += (500*500);
				}
				if (somePlayer->isSkirmishAIPlayer() && (somePlayer->getCurrentEnemy()==m_player)) {
					// he is attacking me.  So I will (gently) prefer to attack him.
					curDistSqr -= (25*25);
					if (curDistSqr<0) curDistSqr = 0;
				}
			}

			// Ai enemy - will take if we don't get a better offer.
			if (curDistSqr<bestDistanceSqr) {
				bestEnemy = curPlayer;
				bestDistanceSqr = curDistSqr;
			}
		}
	}
	if (bestEnemy!=NULL && (bestEnemy!=m_currentEnemy)) {
		m_currentEnemy = bestEnemy;
		AsciiString msg = TheNameKeyGenerator->keyToName(m_player->getPlayerNameKey());
		msg.concat(" acquiring target enemy player: ");
		msg.concat(TheNameKeyGenerator->keyToName(m_currentEnemy->getPlayerNameKey()));
		TheScriptEngine->AppendDebugMessage( msg, false);
	}
}

//----------------------------------------------------------------------------------------------------------
// (G107, rules generation 18) Local fights: on a map with more than 24 start spots a computer player that plays EA's AI
// fights its neighbours (2026-12-20): no anti-gang-up rule
// on such a map, and who has beaten one enemy goes on to the
// nearest living one, whoever else is fighting it already.
//----------------------------------------------------------------------------------------------------------
enum
{
	LOCAL_FIGHTS_MORE_THAN_SPOTS = 24,			///< a map with more start spots than this is a big map
	LOCAL_FRONT_SEARCH_CELLS = 60					///< how far from half way the post may move to stand on open ground
};
static const Real LOCAL_FRONT_RADIUS_SHARE = 0.3f;	///< the post's guard radius: this share of the distance between the spots
static const Real LOCAL_FRONT_RADIUS_MIN = 300.0f;
static const Real LOCAL_FRONT_RADIUS_MAX = GUARD_RADIUS_MAX;	///< 800, the widest a player's guard order may give

/// (G107) what the local fights did, for the 10-second LOCAL FIGHTS line: posts placed, guard orders sent to a post and the
/// units that took them, guards moved to a new post, and enemies changed
static Int s_localFightStats[ 5 ];
static UnsignedInt s_localFightStatsFrame = 0;

void AISkirmishPlayer_noteFrontGuardOrder( Int units )
{
	++s_localFightStats[ 1 ];
	s_localFightStats[ 2 ] += units;
}

/** (G107) Where a player started: the map's Player_N_Start waypoint for its start position.  Public, as the map's
	* preview shows every start spot; which spot is whose every player sees in the lobby. */
static Bool localStartSpot( Player *player, Coord3D *pos )
{
	if( player == NULL || TheTerrainLogic == NULL )
		return FALSE;
	const Int ndx = player->getMpStartIndex();
	if( ndx < 0 )
		return FALSE;
	AsciiString name;
	name.format( "Player_%d_Start", ndx + 1 );		// the waypoints are 1-based
	Waypoint *way = TheTerrainLogic->getWaypointByName( name );
	if( way == NULL )
		return FALSE;
	*pos = *way->getLocation();
	return TRUE;
}

/** (G107) How many start spots the map has: its Player_N_Start waypoints, from 1 up to the first one missing. */
static Int localStartSpotCount( void )
{
	Int count = 0;
	AsciiString name;
	while( count < 1000 )
	{
		name.format( "Player_%d_Start", count + 1 );
		if( TheTerrainLogic->getWaypointByName( name ) == NULL )
			break;
		++count;
	}
	return count;
}

//----------------------------------------------------------------------------------------------------------
/** (G107) This computer player fights its neighbours: a match of rules generation 18 or later, on a map with more than 24
	* start spots, and EA's AI (the fork's own AI keeps its own enemy choice). */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::localFights( void )
{
	if( !m_localFightsKnown )
	{
		m_localFightsKnown = TRUE;
		m_localFights = !runsOwnAI() && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G107
			&& localStartSpotCount() > LOCAL_FIGHTS_MORE_THAN_SPOTS;
	}
	return m_localFights;
}

//----------------------------------------------------------------------------------------------------------
/** (G120) The home build area (AIPlayer::inHomeBuildArea) on the big maps the local fights play on: rules generation 35
	* and more than 24 start spots, whichever brain plays the seat.  Mirror Madness and every small map build as before. */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::usesHomeBuildArea( void )
{
	if( TheGameLogic->getRulesGeneration() < RULES_GENERATION_G120 )
		return FALSE;
	if( !m_bigMapKnown )
	{
		m_bigMapKnown = TRUE;
		m_bigMap = localStartSpotCount() > LOCAL_FIGHTS_MORE_THAN_SPOTS;
	}
	return m_bigMap;
}

//----------------------------------------------------------------------------------------------------------
/** (G125, rules generation 38) Where a player stands in the local fights: its start spot, and every free site it holds.
	* Before rules 38, its start spot alone, as G107 had it.  None at all: the middle of its buildings. */
//----------------------------------------------------------------------------------------------------------
enum { LOCAL_FIGHT_SPOTS_MAX = MAX_PLAYER_COUNT + 1 };		// every start spot of the largest map, and one's own
static Int localFightSpots( Player *player, Coord3D *spots )
{
	Int count = 0;
	if( localStartSpot( player, &spots[ 0 ] ) )
		count = 1;
	if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G125 )
	{
		Int sites[ LOCAL_FIGHT_SPOTS_MAX - 1 ];
		const Int held = AIPlayer::heldFreeSites( player, sites, NULL, LOCAL_FIGHT_SPOTS_MAX - 1 );
		for( Int i = 0; i < held && count < LOCAL_FIGHT_SPOTS_MAX; ++i )
			if( AIPlayer::freeSiteSpot( sites[ i ], &spots[ count ] ) )
				++count;
	}
	return count;
}

/** (G125) The two spots, one of each player's, nearest each other: G107's start spot against start spot, or, without a start
	* spot, the base centre and the middle of the enemy's buildings.  Returns the distance squared. */
Real AISkirmishPlayer::nearestLocalFightSpots( Player *theirs, Coord3D *home, Coord3D *there )
{
	Coord3D a[ LOCAL_FIGHT_SPOTS_MAX ], b[ LOCAL_FIGHT_SPOTS_MAX ];
	Int na = localFightSpots( m_player, a );
	if( na == 0 )
	{
		a[ 0 ] = m_baseCenter;
		na = 1;
	}
	Int nb = localFightSpots( theirs, b );
	if( nb == 0 )
	{
		Region2D bounds;
		getPlayerStructureBounds( &bounds, theirs->getPlayerIndex() );
		b[ 0 ].x = bounds.lo.x + bounds.width()/2;
		b[ 0 ].y = bounds.lo.y + bounds.height()/2;
		b[ 0 ].z = 0.0f;
		nb = 1;
	}
	Real best = -1.0f;
	for( Int i = 0; i < na; ++i )
		for( Int j = 0; j < nb; ++j )
		{
			const Real dSqr = sqr( b[ j ].x - a[ i ].x ) + sqr( b[ j ].y - a[ i ].y );
			if( best < 0.0f || dSqr < best )
			{
				best = dSqr;
				*home = a[ i ];
				*there = b[ j ];
			}
		}
	return best;
}

//----------------------------------------------------------------------------------------------------------
/** (G107) The enemy of a local fight: the one it has, as long as that one still has something to build with (a command
	* centre or a production building standing); then the enemy whose start spot is nearest its own among those that
	* still have.  Nobody else's choice counts: no penalty for an enemy another computer player already fights, no pull
	* toward one that fights this one.  When no enemy has anything left to build with, EA's choice among what is left. */
//----------------------------------------------------------------------------------------------------------
void AISkirmishPlayer::acquireEnemyLocal( void )
{
	Player *was = m_currentEnemy;
	if( m_currentEnemy == NULL || m_player->getRelationship( m_currentEnemy->getDefaultTeam() ) != ENEMIES
			|| !m_currentEnemy->hasAnyBuildFacility() )
	{
		Player *bestEnemy = NULL;
		Real bestDistSqr = 0.0f;
		for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
		{
			Player *cur = ThePlayerList->getNthPlayer( i );
			if( cur == m_player || m_player->getRelationship( cur->getDefaultTeam() ) != ENEMIES )
				continue;
			if( !cur->hasAnyBuildFacility() )
				continue;		// beaten: nothing left to build with
			// (G125) the nearest of its spots to the nearest of this one's: start spots, and from rules 38 the free sites held
			Coord3D home, spot;
			const Real distSqr = nearestLocalFightSpots( cur, &home, &spot );
			if( bestEnemy == NULL || distSqr < bestDistSqr )
			{
				bestEnemy = cur;
				bestDistSqr = distSqr;
			}
		}
		if( bestEnemy != NULL )
		{
			if( bestEnemy != m_currentEnemy )
			{
				m_currentEnemy = bestEnemy;
				AsciiString msg = TheNameKeyGenerator->keyToName( m_player->getPlayerNameKey() );
				msg.concat( " acquiring target enemy player: " );
				msg.concat( TheNameKeyGenerator->keyToName( m_currentEnemy->getPlayerNameKey() ) );
				TheScriptEngine->AppendDebugMessage( msg, false );
			}
		}
		else
			acquireEnemyEA();		// nobody left can build: EA's choice among what is left
	}
	if( m_currentEnemy != was )
		++s_localFightStats[ 4 ];
	if( m_currentEnemy != NULL && m_frontEnemy != m_currentEnemy->getPlayerIndex() )
		placeFront();
}

//----------------------------------------------------------------------------------------------------------
/** (G107) The post this AI's CombatZone guards hold: half way between its start spot and its enemy's, moved to the nearest
	* open ground its base can walk to within 60 cells (none: half way as it is), and the radius they guard out to - 30% of
	* the distance between the two spots, at least 300, at most 800.  The units guarding the post it had move to the new one
	* in this AI's next update (moveFrontGuards), where giving orders cannot cut into a unit's own turn. */
//----------------------------------------------------------------------------------------------------------
void AISkirmishPlayer::placeFront( void )
{
	if( m_currentEnemy == NULL )
		return;
	// (G125) between the nearest of the two players' spots: start spots, and from rules 38 the free sites they hold
	Coord3D home, there;
	nearestLocalFightSpots( m_currentEnemy, &home, &there );
	Coord3D post;
	post.x = ( home.x + there.x ) * 0.5f;
	post.y = ( home.y + there.y ) * 0.5f;
	post.z = 0.0f;
	const Real dist = (Real)sqrt( sqr( there.x - home.x ) + sqr( there.y - home.y ) );
	Real radius = dist * LOCAL_FRONT_RADIUS_SHARE;
	if( radius < LOCAL_FRONT_RADIUS_MIN )
		radius = LOCAL_FRONT_RADIUS_MIN;
	if( radius > LOCAL_FRONT_RADIUS_MAX )
		radius = LOCAL_FRONT_RADIUS_MAX;
	const Bool open = TheAI->pathfinder()->findOpenGroundNear( &home, &post, LOCAL_FRONT_SEARCH_CELLS );
	post.z = TheTerrainLogic->getGroundHeight( post.x, post.y );

	// the guards stand at the first post until they move; a second move before then still starts from there
	if( m_frontEnemy >= 0 && !m_frontMovePending )
	{
		m_frontOldPost = m_frontPost;
		m_frontMovePending = TRUE;
	}
	m_frontPost = post;
	m_frontRadius = radius;
	m_frontEnemy = m_currentEnemy->getPlayerIndex();
	++s_localFightStats[ 0 ];
	DEBUG_LOG(( "LOCAL FIGHT frame %d: player %d's enemy is player %d, %.0f away; its post (%.0f, %.0f)%s, guarded out to %.0f\n",
		TheGameLogic->getFrame(), m_player->getPlayerIndex(), m_frontEnemy, dist, post.x, post.y,
		open ? "" : " (no open ground near half way)", radius ));
}

//----------------------------------------------------------------------------------------------------------
/** (G107) The units guarding the old post go to the new one, with its radius.  In update, between turns. */
//----------------------------------------------------------------------------------------------------------
void AISkirmishPlayer::moveFrontGuards( void )
{
	if( !m_frontMovePending )
		return;
	m_frontMovePending = FALSE;
	Int moved = 0;
	for( Player::PlayerTeamList::const_iterator it = m_player->getPlayerTeams()->begin(); it != m_player->getPlayerTeams()->end(); ++it )
	{
		for( DLINK_ITERATOR<Team> iter = (*it)->iterate_TeamInstanceList(); !iter.done(); iter.advance() )
		{
			Team *team = iter.cur();
			if( team == NULL )
				continue;
			for( DLINK_ITERATOR<Object> member = team->iterate_TeamMemberList(); !member.done(); member.advance() )
			{
				Object *obj = member.cur();
				AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
				if( ai == NULL || obj->isEffectivelyDead() || !ai->isGuardingSpot( &m_frontOldPost ) )
					continue;
				ai->aiGuardPosition( &m_frontPost, GUARDMODE_NORMAL, CMD_FROM_SCRIPT );
				if( ai->isGuardingSpot( &m_frontPost ) )
				{
					ai->setGuardRadius( m_frontRadius );
					++moved;
				}
			}
		}
	}
	s_localFightStats[ 3 ] += moved;
	DEBUG_LOG(( "LOCAL FIGHT frame %d: player %d's guards to its new post (%.0f, %.0f): %d\n",
		TheGameLogic->getFrame(), m_player->getPlayerIndex(), m_frontPost.x, m_frontPost.y, moved ));
}

//----------------------------------------------------------------------------------------------------------
/** (G107) Where a team sent to guard the map's CombatZone guards in a local fight.  The enemy is asked for as the scripts'
	* ENEMY_ areas ask, so it is chosen again when its five seconds are up. */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::getFrontToGuard( Coord3D *post, Real *radius )
{
	if( !localFights() )
		return FALSE;
	Player *enemy = getAiEnemy();
	if( enemy == NULL )
		return FALSE;
	if( m_frontEnemy != enemy->getPlayerIndex() )
		placeFront();
	*post = m_frontPost;
	*radius = m_frontRadius;
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------
/* (G125, rules generation 38) the free sites (2026-12-21): a base whose player has
	 been beaten is free ground, the computer players close to it know that, and one of
	 them builds there as if it were another start of its own, on two sites from then on.
	 There is only more ground to build on - so not a second script: the side's own build
	 list, laid at the site the way newMap laid it at the start, on the end of its list.  EA's AI builds what its scripts ask
	 for (every skirmish entry but the command centre is AutomaticallyBuild = No); the site's pieces are asked for here, one
	 at a time, in the order a start goes up, and a script asking for one more of a kind finds the site's entry once the
	 start's stand.  The first to take it holds it; from the moment it is claimed it is a place
	 to be fought over like any other - the local fights count it as the holder's spot. */
//----------------------------------------------------------------------------------------------------------
enum
{
	FREE_SITE_CHECK_SECONDS = 10,				///< how often a computer player looks
	FREE_SITE_FIRST_SECONDS = 300,			///< no site taken before five minutes into the match
	FREE_SITE_SPACING_SECONDS = 240,		///< one taken every four minutes at the most
	FREE_SITE_GRACE_SECONDS = 180,			///< a site with nothing of its holder's standing there yet is held this long
	FREE_SITE_ASK_GIVE_UP_SECONDS = 120,	///< a piece asked for, paid for, and not up after this: its spot will not take it
	FREE_SITE_IDLE_SECONDS = 60,				///< ... while the player has put nothing else up for this long either
	FREE_SITE_MONEY_SLACK = 500,				///< over the command centre's price, in the bank, to take a site
	FREE_SITE_SHUT_OUT_SECONDS = 30,		///< (G129) a piece with an enemy's building beside its spot this long: the next one's turn
	FREE_SITE_DOZER_MONEY = 20000,			///< (G129) in the bank, each: a dozer more for the sites, up to twice their own
	FREE_SITE_MAX = MAX_PLAYER_COUNT,
};
static const Real FREE_SITE_VICINITY = 3000.0f;		///< the computer players this near a free start spot know it
static const Real FREE_SITE_CORE_RADIUS = 700.0f;	///< no player's building within this of the spot: nobody stands on it
static const Real FREE_SITE_HOLD_RADIUS = 1200.0f;	///< a building of the holder's within this of the spot: the site holds

/** (G125) Which player holds each start spot, from every living player's build list; read at most once a frame. */
static UnsignedInt s_siteHoldersFrame = 0xFFFFFFFF;
static std::map< Int, Int > s_siteHolders;
static void forgetSiteHolders( void )
{
	s_siteHoldersFrame = 0xFFFFFFFF;
}
static Int siteHolder( Int site )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if( s_siteHoldersFrame != now )
	{
		s_siteHoldersFrame = now;
		s_siteHolders.clear();
		for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
		{
			Player *p = ThePlayerList->getNthPlayer( i );
			if( p == NULL || !p->isPlayerActive() )
				continue;
			Int sites[ FREE_SITE_MAX ];
			const Int count = AIPlayer::heldFreeSites( p, sites, NULL, FREE_SITE_MAX );
			for( Int k = 0; k < count; ++k )
				if( s_siteHolders.find( sites[ k ] ) == s_siteHolders.end() )
					s_siteHolders[ sites[ k ] ] = i;
		}
	}
	std::map< Int, Int >::const_iterator it = s_siteHolders.find( site );
	return it == s_siteHolders.end() ? -1 : it->second;
}

/** (G125) A base building of a player's stands within radius of the spot - a command centre, a barracks, a war factory or an
	* airfield: a supply centre by the spot's docks or a gun is no base on it.  Any building of 'only', when it is given. */
static Bool isBaseBuilding( const Object *obj )
{
	return obj->isKindOf( KINDOF_COMMANDCENTER ) || obj->isKindOf( KINDOF_FS_BARRACKS ) || obj->isKindOf( KINDOF_FS_WARFACTORY ) ||
		obj->isKindOf( KINDOF_FS_AIRFIELD );
}
static const Object *buildingStandsNear( const Coord3D *spot, Real radius, const Player *only )
{
	PartitionFilterAlive filterAlive;
	PartitionFilterAcceptByKindOf filterStructure( MAKE_KINDOF_MASK( KINDOF_STRUCTURE ), KINDOFMASK_NONE );
	PartitionFilterOnMap filterOnMap;
	PartitionFilter *filters[] = { &filterAlive, &filterStructure, &filterOnMap, NULL };
	ObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( spot, radius, FROM_CENTER_2D, filters );
	MemoryPoolObjectHolder hold( iter );
	for( Object *obj = iter->first(); obj; obj = iter->next() )
	{
		const Player *owner = obj->getControllingPlayer();
		if( owner == NULL || obj->isEffectivelyDead() )
			continue;
		if( only != NULL ? owner == only : ( owner->isPlayableSide() && isBaseBuilding( obj ) ) )
			return obj;
	}
	return NULL;
}

/** (G125) The side's build list laid at a free site as newMap lays it at the start (adjustBuildList's anchor, the command
	* centre's entry, and its turn by the map's 3x3 grid), every entry still to build and named for the site.  NULL when the
	* side's list has no command centre to lay it by. */
static BuildListInfo *layFreeSiteList( const AISideBuildList *build, const Coord3D *spot, Int site, UnsignedInt now )
{
	if( build == NULL || build->m_buildList == NULL )
		return NULL;
	BuildListInfo *list = build->m_buildList->duplicate();
	Bool foundAnchor = FALSE;
	Coord3D anchor;
	anchor.zero();
	for( BuildListInfo *cur = list; cur; cur = cur->getNext() )
	{
		const ThingTemplate *tmpl = TheThingFactory->findTemplate( cur->getTemplateName() );
		if( tmpl && tmpl->isKindOf( KINDOF_COMMANDCENTER ) )
		{
			foundAnchor = TRUE;
			anchor = *cur->getLocation();
		}
	}
	if( !foundAnchor )
	{
		list->deleteInstance();
		return NULL;
	}
	Region3D bounds;
	TheTerrainLogic->getMaximumPathfindExtent( &bounds );
	Int gridIndex = 0;
	if( spot->x > bounds.lo.x + bounds.width()/3 )
		gridIndex++;
	if( spot->x > bounds.lo.x + 2*bounds.width()/3 )
		gridIndex++;
	if( spot->y > bounds.lo.y + bounds.height()/3 )
		gridIndex += 3;
	if( spot->y > bounds.lo.y + 2*bounds.height()/3 )
		gridIndex += 3;
	Real baseRotation = 0;
	if( TheAI->getAiData()->m_rotateSkirmishBases )
	{
		switch( gridIndex )
		{
			case 0 : baseRotation = 0; break;
			case 1 : baseRotation = PI/4; break;
			case 2 : baseRotation = PI/2; break;
			case 3 : baseRotation = -PI/4; break;
			case 4 : baseRotation = 0; break;
			case 5 : baseRotation = 3*PI/4; break;
			case 6 : baseRotation = -PI/2; break;
			case 7 : baseRotation = -3*PI/4; break;
			case 8 : baseRotation = PI; break;
		}
	}
	const Real angle = baseRotation + 3*PI/4;
	const Real sn = Sin( angle );
	const Real cs = Cos( angle );
	const AsciiString tag = AIPlayer::freeSiteTagName( site, now, 0, TRUE );
	for( BuildListInfo *cur = list; cur; cur = cur->getNext() )
	{
		Coord3D at = *cur->getLocation();
		at.x -= anchor.x;
		at.y -= anchor.y;
		const Real newX = at.x*cs - at.y*sn;
		const Real newY = at.y*cs + at.x*sn;
		at.x = newX + spot->x;
		at.y = newY + spot->y;
		cur->setLocation( at );
		cur->setAngle( cur->getAngle() + baseRotation );
		cur->setInitiallyBuilt( FALSE );
		cur->incrementNumRebuilds();		// the first build takes one, as newMap's entries
		cur->setBuildingName( tag );
	}
	return list;
}

/** (G125) The order a site's pieces are asked for: what a start puts up first, then the rest of its list as it stands. */
static Bool freeSiteStage( const ThingTemplate *tmpl, Int stage, Int *quota )
{
	switch( stage )
	{
		case 0: *quota = 1; return tmpl->isKindOf( KINDOF_COMMANDCENTER );
		case 1: *quota = 1; return tmpl->isKindOf( KINDOF_FS_POWER ) && !tmpl->isKindOf( KINDOF_CASH_GENERATOR );
		case 2: *quota = 1; return tmpl->isKindOf( KINDOF_FS_BARRACKS );
		case 3: *quota = 1; return tmpl->isKindOf( KINDOF_FS_WARFACTORY );
		case 4: *quota = 1; return tmpl->isKindOf( KINDOF_FS_AIRFIELD );
		case 5: *quota = 1; return tmpl->isKindOf( KINDOF_FS_SUPPLY_DROPZONE ) || tmpl->isKindOf( KINDOF_FS_SUPPLY_CENTER ) ||
														 tmpl->isKindOf( KINDOF_FS_BLACK_MARKET );
		case 6: *quota = 2; return tmpl->isKindOf( KINDOF_FS_POWER ) && !tmpl->isKindOf( KINDOF_CASH_GENERATOR );
		case 7: *quota = 2; return tmpl->isKindOf( KINDOF_FS_BASE_DEFENSE );
		default: *quota = 0x7FFFFFFF; return TRUE;
	}
}
enum { FREE_SITE_STAGES = 9 };

/** (G125c) The dozers of a player, as AIPlayer::findDozer counts them (a worker fetching supplies is none), and how many of them
	* have a building to put up. */
struct FreeSiteBuilders
{
	Int total, building;
	FreeSiteBuilders( void ) : total( 0 ), building( 0 ) { }
};
static void countFreeSiteBuilder( Object *obj, void *userData )
{
	FreeSiteBuilders *count = (FreeSiteBuilders *)userData;
	if( !obj->isKindOf( KINDOF_DOZER ) || obj->isEffectivelyDead() )
		return;
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	DozerAIInterface *dozer = ai ? ai->getDozerAIInterface() : NULL;
	if( dozer == NULL )
		return;
	SupplyTruckAIInterface *truck = ai->getSupplyTruckAIInterface();
	if( truck != NULL && !dozer->isAnyTaskPending() && ( truck->isCurrentlyFerryingSupplies() || truck->isForcedIntoWantingState() ) )
		return;
	++count->total;
	if( dozer->isTaskPending( DOZER_TASK_BUILD ) )
		++count->building;
}

//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::freeSitesOn( void )
{
	return TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G125 && localFights();
}

//----------------------------------------------------------------------------------------------------------
/** (G125) A second start puts its own buildings up beside the first's: the site's piece is started here with a dozer when the
	* money is there and its spot is safe, not behind the start's own queue (processBaseBuilding starts one building at a time,
	* the start's first, and the first test match's sites waited minutes behind it).  TRUE when it went up. */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::startFreeSitePiece( Int site, BuildListInfo *info, Bool *shutOut )
{
	if( shutOut != NULL )
		*shutOut = FALSE;		// (G129) an enemy's building stands beside its spot
	const ThingTemplate *tmpl = TheThingFactory->findTemplate( info->getTemplateName() );
	const char *why = NULL;
	Object *bldg = NULL;
	Object *enemy = NULL;
	if( tmpl == NULL || !m_player->canBuild( tmpl ) )
		why = "it may not be built now";
	else if( (Int)m_player->getMoney()->countMoney() < tmpl->calcCostToBuild( m_player ) )
		why = "no money for it";
	else if( ( enemy = enemyBySpot( info->getLocation(), tmpl, TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G129 ) ) != NULL )
	{
		why = "an enemy by its spot";
		if( shutOut != NULL )
			*shutOut = enemy->isKindOf( KINDOF_STRUCTURE );
	}
	else
	{
		bldg = buildStructureWithDozer( tmpl, info );
		if( bldg == NULL )
			why = "no free dozer, or no room";
	}
	if( bldg == NULL )
	{
#ifdef DEBUG_LOGGING
		// logging only: what a piece asked for half a minute ago still waits on
		UnsignedInt asked = 0;
		static Int s_waitLines = 0;
		if( AIPlayer::freeSiteTag( info, NULL, NULL, &asked, NULL ) && asked > 0 &&
				TheGameLogic->getFrame() >= asked + 30 * LOGICFRAMES_PER_SECOND && s_waitLines < 3000 )
		{
			++s_waitLines;
			FreeSiteBuilders builders;
			m_player->iterateObjects( countFreeSiteBuilder, &builders );
			DEBUG_LOG(( "FREE SITE WAIT frame %d: player %d '%s' at start %d, asked %.0f s ago: %s%s%s%s%s; dozers %d, building %d; %d in the bank\n",
				TheGameLogic->getFrame(), m_player->getPlayerIndex(), info->getTemplateName().str(), site + 1,
				(Real)( TheGameLogic->getFrame() - asked ) / LOGICFRAMES_PER_SECOND, why,
				enemy ? " (" : "", enemy ? enemy->getTemplate()->getName().str() : "",
				enemy ? ( enemy->isKindOf( KINDOF_STRUCTURE ) ? ", a building" : ", a unit" ) : "", enemy ? ")" : "",
				builders.total, builders.building, m_player->getMoney()->countMoney() ));
		}
#endif
		return FALSE;
	}
	info->setObjectID( bldg->getID() );
	info->decrementNumRebuilds();
	DEBUG_LOG(( "FREE SITE frame %d: player %d starts '%s' at start %d at (%.0f,%.0f), %d in the bank\n", TheGameLogic->getFrame(),
		m_player->getPlayerIndex(), tmpl->getName().str(), site + 1, bldg->getPosition()->x, bldg->getPosition()->y,
		m_player->getMoney()->countMoney() ));
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------
/** (G125) The site's next piece: one asked for at a time.  A piece asked for that has the money and is still not up after
	* two minutes is given up (its spot will not take it).  FALSE when the site has nothing left to ask for. */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::driveFreeSite( Int site, UnsignedInt now )
{
	BuildListInfo *pending = NULL;
	UnsignedInt pendingAsked = 0;
	UnsignedInt claimFrame = 0;
	for( BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext() )
	{
		Int s;
		UnsignedInt claimed, asked;
		Bool held;
		if( !AIPlayer::freeSiteTag( info, &s, &claimed, &asked, &held ) || !held || s != site )
			continue;
		claimFrame = claimed;
		if( pending == NULL && info->isPriorityBuild() && info->isBuildable() && info->getObjectID() == INVALID_ID )
		{
			pending = info;
			pendingAsked = asked;
		}
	}
	Bool shutOut = FALSE;
	if( pending != NULL && !startFreeSitePiece( site, pending, &shutOut ) )
	{
		// asked two minutes ago, the money there, and nothing of its own put up for a minute: its spot will not take it
		const ThingTemplate *tmpl = TheThingFactory->findTemplate( pending->getTemplateName() );
		const Bool paid = tmpl != NULL && (Int)m_player->getMoney()->countMoney() >= tmpl->calcCostToBuild( m_player );
		const Bool idle = (Int)now >= m_frameLastBuildingBuilt + FREE_SITE_IDLE_SECONDS * LOGICFRAMES_PER_SECOND;
		// (G129) an enemy's building beside its spot is there to stay: the site goes on with what fits
		const Bool noHope = shutOut && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G129 && pendingAsked > 0 &&
			now >= pendingAsked + FREE_SITE_SHUT_OUT_SECONDS * LOGICFRAMES_PER_SECOND;
		if( !noHope && !( pendingAsked > 0 && now >= pendingAsked + FREE_SITE_ASK_GIVE_UP_SECONDS * LOGICFRAMES_PER_SECOND && paid && idle ) )
			return TRUE;		// waiting for it
		pending->setNumRebuilds( 0 );
		DEBUG_LOG(( "FREE SITE frame %d: player %d gives up '%s' at start %d, asked for %.0f s ago %s\n",
			now, m_player->getPlayerIndex(), pending->getTemplateName().str(), site + 1,
			(Real)( now - pendingAsked ) / LOGICFRAMES_PER_SECOND, noHope ? "and an enemy's building beside its spot" : "with the money for it" ));
	}
	for( Int stage = 0; stage < FREE_SITE_STAGES; ++stage )
	{
		Int asked = 0, quota = 0;
		BuildListInfo *next = NULL;
		for( BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext() )
		{
			Int s;
			Bool held;
			if( !AIPlayer::freeSiteTag( info, &s, NULL, NULL, &held ) || !held || s != site )
				continue;
			const ThingTemplate *tmpl = TheThingFactory->findTemplate( info->getTemplateName() );
			if( tmpl == NULL || !freeSiteStage( tmpl, stage, &quota ) )
				continue;
			if( info->isPriorityBuild() )
				++asked;
			else if( next == NULL && info->isBuildable() && info->getObjectID() == INVALID_ID && m_player->canBuild( tmpl ) )
				next = info;
		}
		if( next == NULL || asked >= quota )
			continue;
		next->markPriorityBuild();
		next->setBuildingName( AIPlayer::freeSiteTagName( site, claimFrame, now, TRUE ) );
		DEBUG_LOG(( "FREE SITE frame %d: player %d asks for '%s' at start %d (step %d), %d in the bank\n",
			now, m_player->getPlayerIndex(), next->getTemplateName().str(), site + 1, stage, m_player->getMoney()->countMoney() ));
		startFreeSitePiece( site, next );
		return TRUE;
	}
	return FALSE;
}

//----------------------------------------------------------------------------------------------------------
/** (G125c) Something of this player's stands at its site: a building within the hold radius, nearer this site's spot than its
	* start's or any other site's of its own (a site a screen away from home was held for ten minutes by the home base). */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::freeSiteStands( Int site, const Coord3D *spot )
{
	PartitionFilterAlive filterAlive;
	PartitionFilterAcceptByKindOf filterStructure( MAKE_KINDOF_MASK( KINDOF_STRUCTURE ), KINDOFMASK_NONE );
	PartitionFilterOnMap filterOnMap;
	PartitionFilter *filters[] = { &filterAlive, &filterStructure, &filterOnMap, NULL };
	ObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( spot, FREE_SITE_HOLD_RADIUS, FROM_CENTER_2D, filters );
	MemoryPoolObjectHolder hold( iter );
	for( Object *obj = iter->first(); obj; obj = iter->next() )
	{
		if( obj->getControllingPlayer() != m_player || obj->isEffectivelyDead() )
			continue;
		Int nearest;
		Coord3D nearestSpot;
		if( heldSiteNearer( obj->getPosition(), &nearest, &nearestSpot ) && nearest == site )
			return TRUE;
	}
	return FALSE;
}

//----------------------------------------------------------------------------------------------------------
/** (G125c) The site is a base: of its command centre, barracks and war factory, each kind its list has there is up, going up or
	* given up.  A Hard computer player takes its next site then. */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::freeSiteBaseUp( Int site )
{
	static const Int STAGES[ 3 ] = { 0, 2, 3 };		// freeSiteStage's
	for( Int i = 0; i < 3; ++i )
	{
		Bool has = FALSE, done = FALSE;
		for( BuildListInfo *info = m_player->getBuildList(); info && !done; info = info->getNext() )
		{
			Int s, quota;
			Bool held;
			if( !AIPlayer::freeSiteTag( info, &s, NULL, NULL, &held ) || !held || s != site )
				continue;
			const ThingTemplate *tmpl = TheThingFactory->findTemplate( info->getTemplateName() );
			if( tmpl == NULL || !freeSiteStage( tmpl, STAGES[ i ], &quota ) )
				continue;
			has = TRUE;
			done = info->getObjectID() != INVALID_ID || !info->isBuildable();
		}
		if( has && !done )
			return FALSE;
	}
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------
/** (G125) Let a site go: its entries are named let go and built no more. */
//----------------------------------------------------------------------------------------------------------
void AISkirmishPlayer::letFreeSiteGo( Int site, UnsignedInt held )
{
	for( BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext() )
	{
		Int s;
		UnsignedInt claimed, asked;
		Bool isHeld;
		if( !AIPlayer::freeSiteTag( info, &s, &claimed, &asked, &isHeld ) || !isHeld || s != site )
			continue;
		info->setNumRebuilds( 0 );
		info->setBuildingName( AIPlayer::freeSiteTagName( site, claimed, asked, FALSE ) );
	}
	forgetHeldSites();
	forgetSiteHolders();
	DEBUG_LOG(( "FREE SITE frame %d: player %d lets start %d go: nothing of its stands within %.0f of it, held %.0f s\n",
		TheGameLogic->getFrame(), m_player->getPlayerIndex(), site + 1, FREE_SITE_HOLD_RADIUS, (Real)held / LOGICFRAMES_PER_SECOND ));
	frontsToNewSites();
}

//----------------------------------------------------------------------------------------------------------
/** (G125) Take a free site: the side's build list laid there, on the end of its own (what its scripts ask for finds its
	* start's entries first), and its command centre asked for at once. */
//----------------------------------------------------------------------------------------------------------
Bool AISkirmishPlayer::claimFreeSite( Int site, const Coord3D *spot, Int ground )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const AISideBuildList *build = TheAI->getAiData()->findBuildList( m_player->getSide() );
	BuildListInfo *list = layFreeSiteList( build, spot, site, now );
	if( list == NULL )
		return FALSE;
	BuildListInfo *tail = m_player->getBuildList();
	if( tail == NULL )
		m_player->setBuildList( list );
	else
	{
		while( tail->getNext() )
			tail = tail->getNext();
		tail->setNextBuildList( list );
	}
	forgetHeldSites();
	forgetSiteHolders();
	Coord3D home;
	if( !localStartSpot( m_player, &home ) )
		home = m_baseCenter;
	DEBUG_LOG(( "FREE SITE frame %d: player %d (skill %d) takes start %d at (%.0f,%.0f), %.0f from its start, %d cells by the ground, %d in the bank\n",
		now, m_player->getPlayerIndex(), (Int)m_skillLevel, site + 1, spot->x, spot->y,
		(Real)sqrt( sqr( spot->x - home.x ) + sqr( spot->y - home.y ) ), ground / AI_GROUND_STEP, m_player->getMoney()->countMoney() ));
	driveFreeSite( site, now );
	frontsToNewSites();
	return TRUE;
}

//----------------------------------------------------------------------------------------------------------
/** (G125) Every local fighter whose enemy is this player places its post again, between the nearest of their spots now. */
//----------------------------------------------------------------------------------------------------------
void AISkirmishPlayer::frontsToNewSites( void )
{
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *p = ThePlayerList->getNthPlayer( i );
		AIPlayer *ai = p ? p->getAIPlayer() : NULL;
		if( ai == NULL || !ai->isSkirmishAI() )
			continue;
		AISkirmishPlayer *fighter = static_cast< AISkirmishPlayer * >( ai );
		if( fighter->m_currentEnemy == m_player && fighter->localFights() )
			fighter->placeFront();
	}
	if( m_currentEnemy != NULL && localFights() )
		placeFront();
}

//----------------------------------------------------------------------------------------------------------
/** (G125) Every ten seconds: a held site with nothing of its standing there after the grace is let go; a held site's next
	* piece is asked for; and, when it may take one more, the nearest free site by the ground within reach, with no enemy by
	* its spot, is taken. */
//----------------------------------------------------------------------------------------------------------
void AISkirmishPlayer::doFreeSites( void )
{
	if( !freeSitesOn() )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt rate = FREE_SITE_CHECK_SECONDS * LOGICFRAMES_PER_SECOND;
	if( ( now + (UnsignedInt)m_player->getPlayerIndex() * 37 ) % rate != 0 )
		return;
	if( !m_player->isPlayerActive() || !m_baseCenterSet )
		return;
#ifdef DEBUG_LOGGING
	// logging only: every two minutes, every start spot no base of its own starter stands on, and what stands there
	static UnsignedInt s_freeSitesSaid = 0;
	if( now < s_freeSitesSaid )
		s_freeSitesSaid = 0;		// another match
	if( now >= s_freeSitesSaid + 120 * LOGICFRAMES_PER_SECOND )
	{
		s_freeSitesSaid = now;
		AsciiString line, part;
		const Int count = localStartSpotCount();
		for( Int site = 0; site < count; ++site )
		{
			Coord3D spot;
			if( !AIPlayer::freeSiteSpot( site, &spot ) )
				continue;
			const Object *base = buildingStandsNear( &spot, FREE_SITE_CORE_RADIUS, NULL );
			const Player *starter = NULL;
			for( Int i = 0; i < ThePlayerList->getPlayerCount() && starter == NULL; ++i )
				if( ThePlayerList->getNthPlayer( i )->getMpStartIndex() == site && ThePlayerList->getNthPlayer( i )->isPlayableSide() )
					starter = ThePlayerList->getNthPlayer( i );
			if( base != NULL && base->getControllingPlayer() == starter )
				continue;		// its own starter's base
			const Int holder = siteHolder( site );
			if( holder >= 0 )
				part.format( " %d held by %d;", site + 1, holder );
			else if( base != NULL )
				part.format( " %d %d's '%s';", site + 1, base->getControllingPlayer()->getPlayerIndex(), base->getTemplate()->getName().str() );
			else
				part.format( " %d free;", site + 1 );
			line.concat( part );
		}
		DEBUG_LOG(( "FREE SITES frame %d:%s\n", now, line.str() ));
	}
#endif

	// what it holds: let go of what it lost, ask for the next piece of the rest
	Int sites[ FREE_SITE_MAX ];
	UnsignedInt claimed[ FREE_SITE_MAX ];
	const Int heldBefore = AIPlayer::heldFreeSites( m_player, sites, claimed, FREE_SITE_MAX );
	Int held = 0;
	Bool stillFounding = FALSE;
	for( Int i = 0; i < heldBefore; ++i )
	{
		Coord3D spot;
		if( !AIPlayer::freeSiteSpot( sites[ i ], &spot ) )
			continue;
		if( now >= claimed[ i ] + FREE_SITE_GRACE_SECONDS * LOGICFRAMES_PER_SECOND && !freeSiteStands( sites[ i ], &spot ) )
		{
			letFreeSiteGo( sites[ i ], now - claimed[ i ] );
			continue;
		}
		++held;
		driveFreeSite( sites[ i ], now );
		if( !freeSiteBaseUp( sites[ i ] ) )
			stillFounding = TRUE;
	}
	// (G125c) a second start has a builder of its own: a dozer more than the sites held (EA's AI trains one when it has none)
	if( held > 0 )
	{
		FreeSiteBuilders builders;
		m_player->iterateObjects( countFreeSiteBuilder, &builders );
		Int wanted = 1 + held;
		if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G129 )
		{
			// (G129) money to spare is a dozer more, up to twice those above
			const Int spare = (Int)( m_player->getMoney()->countMoney() / FREE_SITE_DOZER_MONEY );
			wanted += spare < 1 + held ? spare : 1 + held;
		}
		if( builders.total < wanted )
			queueDozer();
	}

	// a new one
	if( m_skillLevel == AISKILL_EASY )
		return;
	if( m_skillLevel == AISKILL_MEDIUM && held >= 1 )
		return;
	if( now < (UnsignedInt)( FREE_SITE_FIRST_SECONDS * LOGICFRAMES_PER_SECOND ) || stillFounding )
		return;
	UnsignedInt lastClaim = 0;
	for( BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext() )
	{
		UnsignedInt c;
		if( AIPlayer::freeSiteTag( info, NULL, &c, NULL, NULL ) && c > lastClaim )
			lastClaim = c;
	}
	if( lastClaim > 0 && now < lastClaim + FREE_SITE_SPACING_SECONDS * LOGICFRAMES_PER_SECOND )
		return;
	const AISideBuildList *build = TheAI->getAiData()->findBuildList( m_player->getSide() );
	const ThingTemplate *centre = NULL;
	for( BuildListInfo *info = build ? build->m_buildList : NULL; info; info = info->getNext() )
	{
		const ThingTemplate *tmpl = TheThingFactory->findTemplate( info->getTemplateName() );
		if( tmpl && tmpl->isKindOf( KINDOF_COMMANDCENTER ) )
			centre = tmpl;
	}
	if( centre == NULL || (Int)m_player->getMoney()->countMoney() < centre->calcCostToBuild( m_player ) + FREE_SITE_MONEY_SLACK )
		return;
	Coord3D home;
	if( !localStartSpot( m_player, &home ) )
		return;
	const Int spots = localStartSpotCount();
	Int bestSite = -1, bestGround = AI_GROUND_UNREACHED;
	Coord3D bestSpot;
	bestSpot.zero();
	for( Int site = 0; site < spots; ++site )
	{
		if( site == m_player->getMpStartIndex() )
			continue;
		Coord3D spot;
		if( !AIPlayer::freeSiteSpot( site, &spot ) )
			continue;
		if( sqr( spot.x - home.x ) + sqr( spot.y - home.y ) > sqr( FREE_SITE_VICINITY ) )
			continue;
		if( siteHolder( site ) >= 0 || buildingStandsNear( &spot, FREE_SITE_CORE_RADIUS, NULL ) != NULL )
			continue;		// somebody's base stands on it, or somebody holds it
		const Int ground = AIPlayer::groundBetweenStarts( m_player->getMpStartIndex(), site );
		if( ground == AI_GROUND_UNREACHED || ground >= bestGround )
			continue;
		if( enemyBySpot( &spot, centre, TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G129 ) != NULL )
			continue;		// (G125c) an enemy's outpost or units by the spot: a command centre cannot go up there
		bestSite = site;
		bestGround = ground;
		bestSpot = spot;
	}
	if( bestSite >= 0 )
		claimFreeSite( bestSite, &bestSpot, bestGround );
}

void AISkirmishPlayer::acquireEnemy(void)
{
	if (!runsOwnAI()) {
		acquireEnemyRetail();
		return;
	}

	Player *bestEnemy = NULL;
	Real bestDistanceSqr = HUGE_DIST*HUGE_DIST;

	// a personality joins an ally's attack (the team board): his target is ours while it stands
	if (m_persona != AIPERSONA_NORMAL && m_persona != AIPERSONA_OPPORTUNIST) {
		const AITeamRequest *attack = freshRequest(AIREQ_ATTACK, AI_COOP_JOIN_FRAMES);
		Player *target = attack && attack->enemy >= 0 ? ThePlayerList->getNthPlayer(attack->enemy) : NULL;
		if (target && target != m_currentEnemy && m_player->getRelationship(target->getDefaultTeam()) == ENEMIES &&
				target->hasAnyObjects()) {
			DEBUG_LOG(("AI COOP frame %d player %d joins player %d's attack on player %d\n", TheGameLogic->getFrame(),
				m_player->getPlayerIndex(), attack->from, attack->enemy));
			m_currentEnemy = target;
			coopChat("Join");
			return;
		}
	}

	// an Opportunist keeps looking for the weaker, busier enemy, and changes when one is clearly cheaper
	const Bool opportunist = m_persona == AIPERSONA_OPPORTUNIST;
	Real currentCost = HUGE_DIST*HUGE_DIST;
	if (m_currentEnemy && !opportunist) {
		Bool inBadShape = !m_currentEnemy->hasAnyUnits() || !m_currentEnemy->hasAnyBuildFacility();
		if (!inBadShape) return;
	}

	//
	// How much of what this AI can see belongs to each candidate, so a fat enemy outweighs a thin
	// one at the same distance. Gathered first because each player's share is of the total.
	//
	Real estate[ MAX_PLAYER_COUNT ];
	Real estateTotal = 0.0f;
	{
		for (Int e = 0; e < ThePlayerList->getPlayerCount() && e < MAX_PLAYER_COUNT; e++) {
			estate[e] = visibleEstateValue(e);
			estateTotal += estate[e];
		}
	}

	// look for the best enemy to go after.
	Int i;
	for (i=0; i<ThePlayerList->getPlayerCount(); i++) {
		Player *curPlayer = ThePlayerList->getNthPlayer(i);
		if (m_player->getRelationship(curPlayer->getDefaultTeam()) == ENEMIES) {
			if (curPlayer->hasAnyObjects()==false) continue; // not much of an enemy.
			// ok, we got an enemy;
			// If a player is out of units, or out of build facilities, we can lower his priority.
			Bool inBadShape = !curPlayer->hasAnyUnits() || !curPlayer->hasAnyBuildFacility();

			Coord3D enemyPos = m_baseCenter;
			Region2D bounds;
			getPlayerStructureBounds(&bounds, i, FALSE, m_player->getPlayerIndex());
			enemyPos.x = bounds.lo.x + bounds.width()/2;
			enemyPos.y = bounds.lo.y + bounds.height()/2;
			Real curDistSqr = sqr(enemyPos.x-m_baseCenter.x) + sqr(enemyPos.y-m_baseCenter.y);

			//
			// The two flags EA folded straight into the distance, gathered rather than applied:
			// aiEnemyCost decides what each is worth, and its test says what that is.  The "in bad
			// shape" rule went with them, with its sign corrected - EA set a crippled enemy's
			// distance to half the map, which reads as "ignore the one you are about to beat".
			//
			Bool alreadyTargeted = FALSE;
			// The candidate itself has to have picked us. EA asked this of every other AI in the loop
			// below, which skips the candidate, so the bonus went to anyone but the aggressor.
			Bool attackingMe = curPlayer->isSkirmishAIPlayer() && curPlayer->getCurrentEnemy()==m_player;
			Bool targetedByAnother = FALSE;		// as alreadyTargeted, this AI's own pick left out
			Int k;
			for (k=0; k<ThePlayerList->getPlayerCount(); k++) {
				if (k==i) continue;  // don't count self.
				Player *somePlayer = ThePlayerList->getNthPlayer(k);
				if (!somePlayer->isSkirmishAIPlayer()) continue;
				if (somePlayer->getCurrentEnemy()==curPlayer) {
					alreadyTargeted = TRUE;
					if (somePlayer != m_player)
						targetedByAnother = TRUE;
				}
			}

			const Real share = (estateTotal > 0.0f && i < MAX_PLAYER_COUNT) ? (estate[i] / estateTotal) : 0.0f;
			// an Opportunist does not count its own pick as somebody else's: its current enemy would pay
			// the gang-up term and the busy discount for being its own target
			curDistSqr = aiEnemyCost( curDistSqr, inBadShape, opportunist ? targetedByAnother : alreadyTargeted, attackingMe, share,
														getAIRole() == AIROLE_SUPPORTIVE );
			if (opportunist) {
				// busy: another computer's chosen enemy, or hit in the last twenty seconds while he is not
				// ours, so the hit was somebody else's.  The player keeps only when he was last hit, not by whom.
				const UnsignedInt hit = curPlayer->getAttackedFrame();
				const Bool busy = targetedByAnother ||
					(curPlayer != m_currentEnemy && hit != 0 && hit + 20 * LOGICFRAMES_PER_SECOND > TheGameLogic->getFrame());
				curDistSqr = aiPersonaEnemyCost( m_persona, curDistSqr, share, busy );
				if (curPlayer == m_currentEnemy)
					currentCost = curDistSqr;
			}

			// Ai enemy - will take if we don't get a better offer.
			if (curDistSqr<bestDistanceSqr) {
				bestEnemy = curPlayer;
				bestDistanceSqr = curDistSqr;
			}
		}
	}
	// a standing enemy the Opportunist could still fight is dropped only for one at under 70% of his cost
	if (opportunist && m_currentEnemy && bestDistanceSqr >= 0.7f * currentCost &&
			m_currentEnemy->hasAnyUnits() && m_currentEnemy->hasAnyBuildFacility())
		return;
	if (bestEnemy!=NULL && (bestEnemy!=m_currentEnemy)) {
		if (opportunist)
			DEBUG_LOG(("AI PERSONA frame %d player %d turns on player %d, cost %.0f against %.0f\n", TheGameLogic->getFrame(),
				m_player->getPlayerIndex(), bestEnemy->getPlayerIndex(), bestDistanceSqr, currentCost));
		m_currentEnemy = bestEnemy;
		AsciiString msg = TheNameKeyGenerator->keyToName(m_player->getPlayerNameKey());
		msg.concat(" acquiring target enemy player: ");
		msg.concat(TheNameKeyGenerator->keyToName(m_currentEnemy->getPlayerNameKey()));
		TheScriptEngine->AppendDebugMessage( msg, false);
	}
}



/** 
	Get the AI's enemy.  Recalc if it has been a while (20 seconds.)  
*/
Player *AISkirmishPlayer::getAiEnemy(void)
{
	if (TheGameLogic->getFrame()>=m_frameToCheckEnemy) {
		m_frameToCheckEnemy = TheGameLogic->getFrame() + 5*LOGICFRAMES_PER_SECOND;
		acquireEnemy();
	}
	return m_currentEnemy;
}

/** 
	Build base defense structures on the front or flank of the base.  
*/
void AISkirmishPlayer::buildAIBaseDefense(Bool flank)
{
	const AISideInfo *resInfo = TheAI->getAiData()->findSideInfo( m_player );
	AsciiString defenseTemplateName;
	if (resInfo) {
		defenseTemplateName = resInfo->m_baseDefenseStructure1;
	}
	// the data names one defence per side, so a script asking for ten got ten of it: the side's mix
	// comes off a dozer's buttons instead, and the data's choice stands in when no dozer is left.
	// EA's AI builds the data's one, on the approach-path ring, as retail did.
	Object *dozer = runsOwnAI() ? findNearestDozer(&m_baseCenter) : NULL;
	const ThingTemplate *mix = dozer ? nextBaseDefense(dozer) : NULL;
	if (mix) {
		// the spot with the widest field of fire first; the approach-path ring when none scores
		if (!placeDefense(mix))
			buildAIBaseDefenseStructure(mix->getName(), flank);
	} else if (resInfo) {
		buildAIBaseDefenseStructure(resInfo->m_baseDefenseStructure1, flank);
	}
}

/** 
	Build base defense structures on the front or flank of the base.  
	Base defenses are placed as follows:
	m_baseCenter and m_baseRadius are calculated on map load.
	Defenses are placed along the this circle.
	Front defenses (!flank) are placed starting at the "Center" approach path.  
	The first front defense is placed towards th Center path.  Number 2 is placed
	to the left of #1, #3 is placed to the right of #1, #4 is placed to the left of 
	#2 and so on.  So it looks like:

												#1
									 #2 			#3
					#6  #4								 #5	  #7
		  #8																	#9

	The flank base defenses cover the "Flank" approach, and the "Backdoor" approach.
	They alternate between these two, so the first flank defense covers flank, and the second 
	covers backdoor, and continue to alternate.  They cover the approach using the same 
	pattern as front above.
	John A.

	*/
void AISkirmishPlayer::buildAIBaseDefenseStructure(const AsciiString &thingName, Bool flank)
{
	const ThingTemplate *tTemplate = TheThingFactory->findTemplate(thingName);
	if (tTemplate==NULL) {
		DEBUG_CRASH(("Couldn't find base defense structure '%s' for side %s", thingName.str(), m_player->getSide().str()));
		return;
	}
	do {
		AsciiString pathLabel;
		if (flank) {
			if (m_curFlankBaseDefense&1) {
				pathLabel.format("%s%d", SKIRMISH_FLANK, m_player->getMpStartIndex()+1);
			}	else {
				pathLabel.format("%s%d", SKIRMISH_BACKDOOR, m_player->getMpStartIndex()+1);
			}
		}	else {
			pathLabel.format("%s%d", SKIRMISH_CENTER, m_player->getMpStartIndex()+1);
		}

		Coord3D goalPos = m_baseCenter;
		Waypoint *way = TheTerrainLogic->getClosestWaypointOnPath( &goalPos, pathLabel );
		if (way) {
			goalPos = *way->getLocation();
		} else {
			if (flank) return;
			if (!influenceMapAttackGoal(&goalPos)) {
				Region2D bounds;
				// what this AI has seen of him; EA's sees every building, as retail did
				getPlayerStructureBounds(&bounds, getMyEnemyPlayerIndex(), FALSE, runsOwnAI() ? m_player->getPlayerIndex() : -1);
				goalPos.x = bounds.lo.x + bounds.width()/2;
				goalPos.y = bounds.lo.y + bounds.height()/2;
			}
		}
		Coord2D offset;
		offset.x = goalPos.x-m_baseCenter.x;
		offset.y = goalPos.y-m_baseCenter.y;
		offset.normalize();
		Real defenseDistance = m_baseRadius;
		defenseDistance += TheAI->getAiData()->m_skirmishBaseDefenseExtraDistance;
		offset.x *= defenseDistance;
		offset.y *= defenseDistance;

		Real structureRadius = tTemplate->getTemplateGeometryInfo().getBoundingCircleRadius();
		Real baseCircumference = 2*PI*defenseDistance;
		Real angleOffset = 2*PI*(structureRadius*4/baseCircumference);

		Int selector;
		Real angle;
		if (flank) {
			selector = m_curFlankBaseDefense>>1;
			if (m_curFlankBaseDefense&1) {
				if (selector&1) {
					m_curLeftFlankRightDefenseAngle -= angleOffset;
					angle = m_curLeftFlankRightDefenseAngle;
				}	else {
					angle = m_curLeftFlankLeftDefenseAngle;
					m_curLeftFlankLeftDefenseAngle += angleOffset;
				}
			}	else {
				if (selector&1) {
					m_curRightFlankRightDefenseAngle -= angleOffset;
					angle = m_curRightFlankRightDefenseAngle;
				}	else {
					angle = m_curRightFlankLeftDefenseAngle;
					m_curRightFlankLeftDefenseAngle += angleOffset;
				}
			}

		} else {
			selector = m_curFrontBaseDefense;
			if (selector&1) {
				m_curFrontRightDefenseAngle -= angleOffset;
				angle = m_curFrontRightDefenseAngle;
			}	else {
				angle = m_curFrontLeftDefenseAngle;
				m_curFrontLeftDefenseAngle += angleOffset;
			}
		}

		// fabs: the right-hand angles walk NEGATIVE (they are decremented above), so a bare
		// "angle > PI/3" only ever bounded the left side and right-side defenses wrapped past
		// the intended +/-60 degree arc.
		if (fabs(angle) > PI/3) break;
		Real s = Sin(angle);
		Real c = Cos(angle);

		/* Two DEBUG_LOG lines used to sit here, printing the angle and the candidate position for
			 every position this loop tries, and DebugLog fflushes every line. Removed as noise - they
			 are sin and cos of a placement angle, which nobody reads, and RELEASE_DEBUG_LOGGING is on
			 by default so they were doing synchronous writes in a shipping build.

			 They are NOT what makes this action expensive, which is worth writing down because it
			 looked like they might be: removing them changed nothing measurable. The action costs
			 10-13ms in one logic frame, and the old logging shows why - it never printed more than
			 ten candidates for one call, so the cost is roughly a millisecond per candidate, inside
			 isLocationLegalToBuild. */
		Coord3D buildPos = m_baseCenter;
		buildPos.x += offset.x*c - offset.y*s;
		buildPos.y += offset.y*c + offset.x*s;

		/* See if we can build there. */
		Bool canBuild;
		Real placeAngle = tTemplate->getPlacementViewAngle();
		if (!inHomeBuildArea(&buildPos, tTemplate)) {
			/* (G120, rules generation 35) the ring's spot is below the base's own cliffs, a walk round: it moves in toward
				 the base until it is on the base's own ground -
				 the platform's edge, or the foot of its ramp. */
			Coord3D pulled;
			canBuild = pullIntoHomeBuildArea(&buildPos, tTemplate, placeAngle, &pulled);
#ifdef DEBUG_LOGGING
			static Int s_ringMovedLines = 0;
			if (s_ringMovedLines < 300) {
				++s_ringMovedLines;
				DEBUG_LOG(("BUILD AREA frame %u player %d '%s': the defence ring's spot (%.0f,%.0f) is a walk round a cliff from the base, %s (%.0f,%.0f)\n",
					TheGameLogic->getFrame(), m_player->getPlayerIndex(), tTemplate->getName().str(), buildPos.x, buildPos.y,
					canBuild ? "moved in to" : "no room in on the line to", canBuild ? pulled.x : m_baseCenter.x, canBuild ? pulled.y : m_baseCenter.y));
			}
#endif
			if (canBuild)
				buildPos = pulled;
		} else {
			// a spot the base cannot drive to guards nothing: a ledge, or across a valley the path runs beside.
			// EA's AI takes the first legal spot, as retail did.
			canBuild = (!runsOwnAI() || reachableFromBase(&buildPos)) && LBC_OK == TheBuildAssistant->isLocationLegalToBuild(&buildPos, tTemplate, placeAngle,
				BuildAssistant::TERRAIN_RESTRICTIONS|BuildAssistant::NO_OBJECT_OVERLAP, NULL, m_player);
		}
		TheTerrainVisual->removeAllBibs();	// isLocationLegalToBuild adds bib feedback, turn it off.  jba.
		if (flank) {
			m_curFlankBaseDefense++;
		} else {
			m_curFrontBaseDefense++;
		}
		if (canBuild) {
			m_player->addToPriorityBuildList(thingName, &buildPos, placeAngle);
			break;
		}
	}	while (true);

}


/** 
	Checks bridges along a waypoint path.  If any are destroyed, sends a dozer to fix, and returns true.
	If there is no bridge problem, returns false.
	*/
Bool AISkirmishPlayer::checkBridges(Object *unit, Waypoint *way)
{
	Coord3D unitPos = *unit->getPosition();
	AIUpdateInterface *ai = unit->getAI();
	if (!ai) return false; // no ai 
	const LocomotorSet& locoSet = ai->getLocomotorSet();
	Waypoint *curWay;
	for (curWay = way; curWay; curWay = curWay->getNext()) {
		if (TheAI->pathfinder()->clientSafeQuickDoesPathExist(locoSet, &unitPos, curWay->getLocation())) {
			continue;
		}
		ObjectID brokenBridge = INVALID_ID;
		if (TheAI->pathfinder()->findBrokenBridge(locoSet, &unitPos, curWay->getLocation(), &brokenBridge)) {
			repairStructure(brokenBridge);
			return true;
		}
	}
	return false;

}


/** 
	Build a specific team.  If priorityBuild, put at front of queue with priority set.
	*/
void AISkirmishPlayer::buildSpecificAITeam( TeamPrototype *teamProto, Bool priorityBuild)
{
	AIPlayer::buildSpecificAITeam(teamProto, priorityBuild);
}


/** 
	Recruit a specific team, within the specific radius of the home position.
	*/
void AISkirmishPlayer::recruitSpecificAITeam(TeamPrototype *teamProto, Real recruitRadius)
{
	if (recruitRadius < 1) recruitRadius = 99999.0f;
	//
	// Create "Team in queue" based on team population
	//
	if (teamProto)
	{	
		if (teamProto->getIsSingleton()) {
			Team *singletonTeam = TheTeamFactory->findTeam( teamProto->getName() );
			if (singletonTeam && singletonTeam->hasAnyObjects()) {
				AsciiString teamStr = "Unable to recruit singleton team '";
				teamStr.concat("' because team already exists.");
				TheScriptEngine->AppendDebugMessage(teamStr, false); 
				return;
			}
		}
		if (!teamProto->getTemplateInfo()->m_hasHomeLocation) 
		{
			AsciiString teamStr = "Error : team '";
			teamStr.concat(teamProto->getName());
			teamStr.concat("' has no Home Position (or Origin).");
			TheScriptEngine->AppendDebugMessage(teamStr, false);
		}
		// create inactive team to place members into as they are built
		// when team is complete, the team is activated
		Team *theTeam = TheTeamFactory->createInactiveTeam( teamProto->getName() ); 
		AsciiString teamName = teamProto->getName();
		teamName.concat(" - Recruiting.");
		TheScriptEngine->AppendDebugMessage(teamName, false);
		const TCreateUnitsInfo *unitInfo = &teamProto->getTemplateInfo()->m_unitsInfo[0];
//		WorkOrder *orders = NULL;
		Int i;
		Int unitsRecruited = 0;
		// Recruit.
		for( i=0; i<teamProto->getTemplateInfo()->m_numUnitsInfo; i++ )
		{
			const ThingTemplate *thing = TheThingFactory->findTemplate( unitInfo[i].unitThingName );
			if (thing)
			{
				int count = unitInfo[i].maxUnits;
				while (count>0) {
					Object *unit = theTeam->tryToRecruit(thing, &teamProto->getTemplateInfo()->m_homeLocation, recruitRadius);
					if (unit) 
					{
						unitsRecruited++;

						AsciiString teamStr = "Team '";
						teamStr.concat(theTeam->getPrototype()->getName());
						teamStr.concat("' recruits ");
						teamStr.concat(thing->getName());
						teamStr.concat(" from team '");
						teamStr.concat(unit->getTeam()->getPrototype()->getName());
						teamStr.concat("'");
						TheScriptEngine->AppendDebugMessage(teamStr, false);

						unit->setTeam(theTeam);

						AIUpdateInterface *ai = unit->getAIUpdateInterface();
						if (ai) 
						{
#if defined(_DEBUG) || defined(_INTERNAL)
							Coord3D pos = *unit->getPosition();
							Coord3D to = teamProto->getTemplateInfo()->m_homeLocation;
							DEBUG_LOG(("Moving unit from %f,%f to %f,%f\n", pos.x, pos.y , to.x, to.y ));
#endif
							ai->aiMoveToPosition( &teamProto->getTemplateInfo()->m_homeLocation, CMD_FROM_AI);
						}
					} else {
						break;
					}
					count--;
				}
			}
		}
		if (unitsRecruited>0) 
		{
			/* We have something to build. */
			TeamInQueue *team = newInstance(TeamInQueue);
			// Put in front of queue.
			prependTo_TeamReadyQueue(team);
			team->m_priorityBuild = false;
			team->m_workOrders = NULL;
			team->m_frameStarted = TheGameLogic->getFrame();
			team->m_team = theTeam; 
			AsciiString teamName = teamProto->getName();
			teamName.concat(" - Finished recruiting.");
			TheScriptEngine->AppendDebugMessage(teamName, false);
		}	else {
			//disband.
			if (!theTeam->getPrototype()->getIsSingleton()) {
				theTeam->deleteInstance();
				theTeam = NULL;
			}
			AsciiString teamName = teamProto->getName();
			teamName.concat(" - Recruited 0 units, disbanding.");
			TheScriptEngine->AppendDebugMessage(teamName, false);
		}
	}
}




/**
 * Train our teams.
 */
void AISkirmishPlayer::processTeamBuilding( void )
{
	// select a new team
	if (selectTeamToBuild()) {
		queueUnits();
	}
}

//----------------------------------------------------------------------------------------------------------
/**
 * How much faster than AIData's written delays the skirmish AI works.
 *
 * EA got the same effect by clamping m_structureTimer and m_teamTimer to a flat 3 seconds on
 * every frame they counted down.  That did make the skirmish AI brisk, but it also silently
 * threw away everything the data said: with the shipped TeamSeconds of 10 the clamp fired for
 * every player, so TeamsWealthyRate and TeamsPoorRate changed nothing, a rich AI and a broke
 * AI queued teams at exactly the same 3 second beat, and the SET_BASE_CONSTRUCTION_SPEED
 * script action could only ever slow an AI down to 3 seconds too.  Expressed as a rate
 * instead, the shipped values land on the same 3 seconds they do today, and the modifiers
 * work again around it: a wealthy skirmish AI presses at 1.5 seconds, a poor one drops to 5.
 * See FINDINGS.md 4.
 *
 * A seat that plays EA's AI keeps the data's delays and EA's clamp (doBaseBuilding, doTeamBuilding).
 */
Real AISkirmishPlayer::getBuildRateScale( void )
{
	return runsOwnAI() ? 10.0f/3.0f : 1.0f;
}

//----------------------------------------------------------------------------------------------------------
/**
 * See if it's time to build another base building.
 */
void AISkirmishPlayer::doBaseBuilding( void )
{
	if (m_player->getCanBuildBase()) {
		// See if we are ready to start trying a structure.
		if (!m_readyToBuildStructure) {
			m_structureTimer--;
			if (m_structureTimer<=0) {
				m_readyToBuildStructure = true;
				m_buildDelay = 0;
			}
			// EA's flat 3 seconds, for a seat that plays EA's AI; the fork's works off getBuildRateScale
			if (!runsOwnAI() && m_structureTimer > 3*LOGICFRAMES_PER_SECOND) {
				m_structureTimer = 3*LOGICFRAMES_PER_SECOND;
			}
		}
		// This timer is to keep from banging on the logic each frame.  If something interesting
		// happens, like a building is added or a unit finished, the timers are shortcut.
		m_buildDelay--;		
		if (m_buildDelay<1) {
			if (m_readyToBuildStructure) {
				processBaseBuilding();
			}
			if (m_buildDelay<1) {	// processBaseBuilding may reset m_buildDelay.
				m_buildDelay = 2*LOGICFRAMES_PER_SECOND; // check again in 2 seconds.
			}
			// Note that this timer gets shortcut when a building is completed.
		}
	}
}

//----------------------------------------------------------------------------------------------------------
/**
 * See if any ready teams have finished moving to the rally point.
 */
void AISkirmishPlayer::checkReadyTeams( void )
{
	AIPlayer::checkReadyTeams();
}

//----------------------------------------------------------------------------------------------------------
/**
 * See if any queued teams have finished building, or have run out of time.
 */
void AISkirmishPlayer::checkQueuedTeams( void )
{
	AIPlayer::checkQueuedTeams();
}

//----------------------------------------------------------------------------------------------------------
/**
 * See if it is time to start another ai team building.
 */
void AISkirmishPlayer::doTeamBuilding( void )
{
	// See if any teams are expired.
	if (m_player->getCanBuildUnits()) {
		// See if we are ready to start trying a team.
		if (!m_readyToBuildTeam) {
			m_teamTimer--;
			if (m_teamTimer<=0) {
				m_readyToBuildTeam = true;
				m_teamDelay = 0;
			}
			// EA's flat 3 seconds, as for the structure timer above
			if (!runsOwnAI() && m_teamTimer > 3*LOGICFRAMES_PER_SECOND) {
				m_teamTimer = 3*LOGICFRAMES_PER_SECOND;
			}
		}

		// This timer is to keep from banging on the logic each frame.  If something interesting
		// happens, like a building is added or a unit finished, the timers are shortcut.
		m_teamDelay--;
		if (m_teamDelay<1) {
			queueUnits(); // update the queues.
			if (m_readyToBuildTeam) {
				processTeamBuilding();
			}
			m_teamDelay = 2*LOGICFRAMES_PER_SECOND; // check again in 5 seconds.
			// Note that this timer gets shortcut when a unit or building is completed.
		}
	}
}

//----------------------------------------------------------------------------------------------------------
/**
 * Perform computer-controlled player AI
 */
void AISkirmishPlayer::update( void )
{
	// (G107) a local fight's guards go to the new post first, between turns
	if( m_frontMovePending )
		moveFrontGuards();
	AIPlayer::update();
	doSurrender();
	doFreeSites();		// (G125) free start sites
	// (G107) the LOCAL FIGHTS line, every 10 seconds, from the first local fighter to update then
	const UnsignedInt now = TheGameLogic->getFrame();
	if( m_localFights && now % ( 10 * LOGICFRAMES_PER_SECOND ) == 0 && now != s_localFightStatsFrame )
	{
		s_localFightStatsFrame = now;
		DEBUG_LOG(( "LOCAL FIGHTS frame %d: posts placed %d, guard orders to a post %d (units %d), guards moved to a new post %d, enemies changed %d\n",
			now, s_localFightStats[ 0 ], s_localFightStats[ 1 ], s_localFightStats[ 2 ], s_localFightStats[ 3 ], s_localFightStats[ 4 ] ));
		for( Int i = 0; i < 5; ++i )
			s_localFightStats[ i ] = 0;
	}
}

//----------------------------------------------------------------------------------------------------------
/** What a player is worth on the field: the build cost of everything alive he owns, and how many of
	* it can put a building up. */
struct SurrenderTally
{
	Int64 value;		// an Unlimited bank alone is 10 million, and the check multiplies by 100
	Int builders;
};

static void tallyForSurrender( Object *obj, void *userData )
{
	if( obj->isEffectivelyDead() )
		return;
	SurrenderTally *tally = (SurrenderTally *)userData;
	tally->value += obj->getTemplate()->friend_getBuildCost();
	if( obj->isKindOf( KINDOF_DOZER ) )
		++tally->builders;
}

/// The bank counts toward worth, except an Unlimited one: every side holds the same bottomless 10
/// million there, which would bury the field in the comparison and never let anyone fall behind.
static Int64 bankForSurrender( Player *player )
{
	const Money *money = player->getMoney();
	return money->isUnlimited() ? 0 : money->countMoney();
}

//----------------------------------------------------------------------------------------------------------
/**
 * Give up the way a person does when the match is gone: say GG, and a moment later surrender, handing
 * whatever is left to a living ally.  Lost means one of two things, held for a while so a dip in a
 * fight or a base being rebuilt does not count:
 *   - nothing left that builds and nothing that could put a builder back up, while behind on worth;
 *   - worth (build cost of everything alive, plus the bank unless it is Unlimited) a small fraction of the strongest
 *     living enemy's.
 * Easy gives up soonest, Hard fights longest.  Only in skirmish and multiplayer, and their replays:
 * a mission or Challenge opponent belongs to its script.  Every input is logic state, so every
 * machine and the replay say GG on the same frame; the chat line is a write to the client.
 */
void AISkirmishPlayer::doSurrender( void )
{
	if( m_player->isPlayerDead() )
		return;

	const UnsignedInt now = TheGameLogic->getFrame();
	if( m_surrenderFrame != 0 )
	{
		if( now >= m_surrenderFrame )
		{
			DEBUG_LOG(( "AI SURRENDER player %d frame %u\n", (Int)m_player->getPlayerIndex(), now ));
			m_player->surrender( TRUE );
		}
		return;
	}

	if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G94 )
	{
		doGGQuit( now );
		return;
	}

	// Every five seconds, players a few frames apart.
	const UnsignedInt CHECK_FRAMES = 5 * LOGICFRAMES_PER_SECOND;
	if( (now + 7 * (UnsignedInt)m_player->getPlayerIndex()) % CHECK_FRAMES != 0 )
		return;
	// a seat its map scripts may hold no base by design, an Art of Defense GLA's waves
	if( !TheRecorder->isMultiplayer() || !m_player->isPlayableSide() || !runsOwnAI() )
		return;

	// Easy, Medium, Hard.
	static const Int EARLIEST_MINUTE[ DIFFICULTY_COUNT ] = { 6, 8, 10 };	// never before this
	static const Int WORTH_PERCENT[ DIFFICULTY_COUNT ]   = { 20, 12, 8 };	// of the strongest enemy's
	static const Int HOLD_SECONDS[ DIFFICULTY_COUNT ]    = { 30, 45, 60 };	// lost this long before GG
	const Int difficulty = getAIDifficulty();

	if( now < (UnsignedInt)( EARLIEST_MINUTE[ difficulty ] * 60 * LOGICFRAMES_PER_SECOND ) )
		return;

	SurrenderTally mine = { 0, 0 };
	m_player->iterateObjects( tallyForSurrender, &mine );
	mine.value += bankForSurrender( m_player );

	Int64 strongestEnemy = 0;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *other = ThePlayerList->getNthPlayer( i );
		if( other == m_player || !other->isPlayableSide() || other->isPlayerObserver() )
			continue;
		if( m_player->getRelationship( other->getDefaultTeam() ) != ENEMIES )
			continue;
		if( TheVictoryConditions->hasSinglePlayerBeenDefeated( other ) )
			continue;
		SurrenderTally theirs = { 0, 0 };
		other->iterateObjects( tallyForSurrender, &theirs );
		theirs.value += bankForSurrender( other );
		if( theirs.value > strongestEnemy )
			strongestEnemy = theirs.value;
	}

	const Bool cannotRebuild = !m_player->hasAnyBuildFacility() && mine.builders == 0 && mine.value < strongestEnemy;
	const Bool outweighed = mine.value * 100 < strongestEnemy * WORTH_PERCENT[ difficulty ];
	if( !cannotRebuild && !outweighed )
	{
		m_hopelessSinceFrame = 0;
		return;
	}
	if( m_hopelessSinceFrame == 0 )
	{
		m_hopelessSinceFrame = now;
		return;
	}
	if( now - m_hopelessSinceFrame < (UnsignedInt)( HOLD_SECONDS[ difficulty ] * LOGICFRAMES_PER_SECOND ) )
		return;

	DEBUG_LOG(( "AI GG player %d frame %u worth %lld enemy %lld rebuild %d\n", (Int)m_player->getPlayerIndex(),
		now, (long long)mine.value, (long long)strongestEnemy, (Int)!cannotRebuild ));
	TheInGameUI->chatMessage( m_player, UnicodeString( u"GG" ) );
	m_surrenderFrame = now + 2 * LOGICFRAMES_PER_SECOND;
}

//----------------------------------------------------------------------------------------------------------
/** (G94) The building can turn out a dozer, a worker or something that fights: one of its buttons builds it. */
static Bool commandSetMakesBuilderOrArmy( const AsciiString &commandSetName )
{
	const CommandSet *commandSet = TheCommandStore->findCommandSet( commandSetName );
	if( commandSet == NULL )
		return FALSE;
	for( Int i = 0; i < MAX_COMMANDS_PER_SET; ++i )
	{
		const CommandButton *button = commandSet->getCommandButton( i );
		if( button == NULL || button->getCommandType() != GUI_COMMAND_UNIT_BUILD )
			continue;
		const ThingTemplate *tmpl = button->getThingTemplate();
		if( tmpl && ( tmpl->isKindOf( KINDOF_DOZER ) || tmpl->isKindOf( KINDOF_CAN_ATTACK ) ) )
			return TRUE;
	}
	return FALSE;
}

/** (G94) Something of the player's that keeps him in the fight: a dozer or worker, or a finished building that
	* makes one or makes fighting units (a command center, barracks, war factory, airfield, arms dealer, a GLA supply
	* stash), or a GLA hole that will put such a building back up. */
static void findStillInTheFight( Object *obj, void *userData )
{
	Bool *inTheFight = (Bool *)userData;
	if( *inTheFight || obj->isEffectivelyDead() || obj->isDestroyed() )
		return;
	if( obj->isKindOf( KINDOF_DOZER ) )
	{
		*inTheFight = TRUE;
		return;
	}
	if( obj->isKindOf( KINDOF_REBUILD_HOLE ) )
	{
		RebuildHoleBehaviorInterface *hole = RebuildHoleBehavior::getRebuildHoleBehaviorInterfaceFromObject( obj );
		const ThingTemplate *rebuild = hole ? hole->getRebuildTemplate() : NULL;
		if( rebuild && commandSetMakesBuilderOrArmy( rebuild->friend_getCommandSetString() ) )
			*inTheFight = TRUE;
		return;
	}
	if( !obj->isKindOf( KINDOF_STRUCTURE ) ||
			obj->getStatusBits().testForAny( MAKE_OBJECT_STATUS_MASK2( OBJECT_STATUS_UNDER_CONSTRUCTION, OBJECT_STATUS_SOLD ) ) )
		return;
	if( commandSetMakesBuilderOrArmy( obj->getCommandSetString() ) )
		*inTheFight = TRUE;
}

/**
 * (G94, 2026-12-19) A skirmish AI, Easy, Normal or Hard, any side and any general, quits once it has been
 * dozer hunted - no dozer or worker left, and nothing standing that can make one: the command center gone - and has
 * nothing left that can make a fighting unit: every barracks, war factory, airfield and arms dealer gone.  Then it
 * says GG, and 30 seconds after it was beaten it quits, so a big map stops carrying a beaten army that can do
 * nothing but sit there.  One barracks, war factory or airfield left, and it is still in the fight.  Base defenses
 * do not count.  On every map whose seats play the standard skirmish scripts (a map that scripts its AI seats, an
 * Art of Defense map's waves, may hold no base by design); checked every second, a few frames apart per player.
 */
void AISkirmishPlayer::doGGQuit( UnsignedInt now )
{
	if( (now + 7 * (UnsignedInt)m_player->getPlayerIndex()) % LOGICFRAMES_PER_SECOND != 0 )
		return;
	if( !TheRecorder->isMultiplayer() || !m_player->isPlayableSide() || TheSidesList->skirmishScriptsFromMap() )
		return;

	Bool inTheFight = FALSE;
	m_player->iterateObjects( findStillInTheFight, &inTheFight );
	if( inTheFight )
	{
		m_hopelessSinceFrame = 0;
		return;
	}
	if( m_hopelessSinceFrame == 0 )
	{
		m_hopelessSinceFrame = now;
		DEBUG_LOG(( "AI BEATEN player %d frame %u: dozer hunted and nothing left that makes an army\n",
			(Int)m_player->getPlayerIndex(), now ));
		return;
	}
	const UnsignedInt GG_AFTER_FRAMES = 28 * LOGICFRAMES_PER_SECOND;	// and the quit 2 seconds after the GG: 30
	if( now - m_hopelessSinceFrame < GG_AFTER_FRAMES )
		return;

	DEBUG_LOG(( "AI GG player %d frame %u: beaten since frame %u\n", (Int)m_player->getPlayerIndex(), now, m_hopelessSinceFrame ));
	const Int playerIndex = m_player->getPlayerIndex();
	LogicThread::callAfterTick( [playerIndex]() {
		Player *player = ThePlayerList->getNthPlayer( playerIndex );
		if( player && TheInGameUI )
			TheInGameUI->chatMessage( player, UnicodeString( u"GG" ) );
	} );
	m_surrenderFrame = now + 2 * LOGICFRAMES_PER_SECOND;
}

//----------------------------------------------------------------------------------------------------------
/**
 * Adjusts the build list to match the starting position.
 */
void AISkirmishPlayer::adjustBuildList(BuildListInfo *list)
{
	Bool foundStart = false;
	Coord3D startPos;
	
	// Find our command center location.
	Object *obj;
	for( obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{	

		Player *owner = obj->getControllingPlayer();
		if (owner==m_player) {
			// See if it's a command center.
			if (obj->isKindOf(KINDOF_COMMANDCENTER)) {
				foundStart = true;
				startPos = *obj->getPosition();
				m_player->onStructureUndone(obj);
				TheAI->pathfinder()->removeObjectFromPathfindMap(obj);
				TheGameLogic->destroyObject(obj);
				break;
			}
		}
	}
	if (!foundStart) {
		DEBUG_LOG(("Couldn't find starting command center for ai player.\n"));
		return;
	}
	// Find the location of the command center in the build list.
	Bool foundInBuildList = false;
	Coord3D buildPos;
	BuildListInfo *cur = list;
	while (cur) {
		const ThingTemplate *tTemplate = TheThingFactory->findTemplate(cur->getTemplateName());
		if (tTemplate && tTemplate->isKindOf(KINDOF_COMMANDCENTER)) {
			foundInBuildList = true;
			buildPos = *cur->getLocation();
			cur->setInitiallyBuilt(true);
		}
		cur = cur->getNext();
	}
	Region3D bounds;
	TheTerrainLogic->getMaximumPathfindExtent(&bounds);
	/* calculate section of 3x3 grid:
		6 7 8
		3 4 5
		0 1 2 */

	Int gridIndex = 0;
	if (startPos.x > bounds.lo.x + bounds.width()/3) {
		gridIndex++;
	}
	if (startPos.x > bounds.lo.x + 2*bounds.width()/3) {
		gridIndex++;
	}

	if (startPos.y > bounds.lo.y + bounds.height()/3) {
		gridIndex+=3;
	}
	if (startPos.y > bounds.lo.y + 2*bounds.height()/3) {
		gridIndex+=3;
	}

	Real baseRotation = 0;
	if (TheAI->getAiData()->m_rotateSkirmishBases) {
		switch (gridIndex) {
			case 0 : baseRotation = 0; break;
			case 1 : baseRotation = PI/4; break;// 45 degrees.
			case 2 : baseRotation = PI/2; break; // 90 degrees;
			case 3 : baseRotation = -PI/4; break; // -45 degrees.
			case 4 : baseRotation = 0; break;
			case 5 : baseRotation = 3*PI/4; break; // 135 degrees.
			case 6 : baseRotation = -PI/2; break; // -90 degrees;
			case 7 : baseRotation = -3*PI/4; break; // -135 degrees.
			case 8 : baseRotation = PI; break; // 180 degrees.
		}
	}

	// the 3*PI/4 is a fixed offset between the build list's authoring frame and the world, so it
	// belongs to the position transform only - baseRotation alone is what the buildings turn by.
	Real angle = baseRotation + 3*PI/4;

	Real s = Sin(angle);
	Real c = Cos(angle);

	// every entry moves with the base, not just the command center. This loop used to carry a
	// condition copy-pasted from the search loop above that tested list->getTemplateName() - the
	// list HEAD - so it was loop-invariant: if the first entry happened to be the command center
	// every entry was transformed, otherwise none was and the base stayed at the INI's absolute
	// coordinates. It also fed setAngle its own angle, so RotateSkirmishBases turned the layout
	// but left every building facing its authored direction.
	if (foundInBuildList) {
		cur = list;
		while (cur) {
			Coord3D curPos = *cur->getLocation();
			// Transform to new coords.
			curPos.x -= buildPos.x;
			curPos.y -= buildPos.y;
			Real newX = curPos.x*c - curPos.y*s;
			Real newY = curPos.y*c + curPos.x*s;
			curPos.x = newX + startPos.x;
			curPos.y = newY + startPos.y;
			cur->setLocation(curPos);
			cur->setAngle(cur->getAngle() + baseRotation);
			cur = cur->getNext();
		}
	}

}



//----------------------------------------------------------------------------------------------------------
/**
 * Find any things that build stuff & add them to the build list.  Then build any initially built
 * buildings.
 */
void AISkirmishPlayer::newMap( void )
{
	// (G125c) the start spots' ground fields while the map loads, not in the match's first building placements: this player's
	// own, and from rules generation 38 every spot's (the first player's call works them out, the rest find them)
	forgetSiteHolders();
	if( usesHomeBuildArea() )
	{
		if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G125 )
			AIPlayer::readyStartFields( 0, localStartSpotCount() );
		else
			AIPlayer::readyStartFields( m_player->getMpStartIndex(), 1 );
	}
	// what the setup handed out over the default, which doSpending spends as it would a hoard
	m_startFortune = (Int)m_player->getMoney()->countMoney() - (Int)TheGlobalData->m_defaultStartingCash.countMoney();
	if( m_startFortune < 0 )
		m_startFortune = 0;

	/* Get our proper build list. */
	AsciiString mySide = m_player->getSide();
	DEBUG_LOG(("AI Player side is %s\n", mySide.str()));
	const AISideBuildList *build = TheAI->getAiData()->findBuildList( mySide );
	if (build) {
		BuildListInfo *buildList = build->m_buildList->duplicate();
		adjustBuildList(buildList); // adjust to  our start position.
		m_player->setBuildList(buildList);
		computeCenterAndRadiusOfBase(&m_baseCenter, &m_baseRadius);
		DEBUG_LOG(("AI Player build list is %s's\n", build->m_side.str()));
	}
	DEBUG_ASSERTLOG(build!=NULL, ("Couldn't find build list for skirmish player.\n"));

	// Build any with the initially built flag.
	for( BuildListInfo *info = m_player->getBuildList(); info; info = info->getNext() )
	{
		AsciiString name = info->getTemplateName();
		if (name.isEmpty()) continue;
		const ThingTemplate *bldgPlan = TheThingFactory->findTemplate( name );
		if (!bldgPlan) {																											 
			DEBUG_LOG(("*** ERROR - Build list building '%s' doesn't exist.\n", name.str()));
			continue;
		}
		if (info->isInitiallyBuilt()) {
			buildStructureNow(bldgPlan, info);
		} else {
			info->incrementNumRebuilds(); // the initial build in the normal build list consumes a rebuild, so add one.
		}
	}
}

//----------------------------------------------------------------------------------------------------------
/**
 * Queues up a dozer.
 */
void AISkirmishPlayer::queueDozer( void )
{
	AIPlayer::queueDozer();
}

//----------------------------------------------------------------------------------------------------------
/**
 * Finds a dozer that isn't building or collecting resources.
 */
Object * AISkirmishPlayer::findDozer( const Coord3D *pos )
{
	return AIPlayer::findDozer(pos);
}


//----------------------------------------------------------------------------------------------------------
/**
 * Find a good spot to fire a superweapon.
 */
Bool AISkirmishPlayer::computeSuperweaponTarget(const SpecialPowerTemplate *power, Coord3D *retPos, Int playerNdx, Real weaponRadius)
{

	// what this AI has seen of the target; EA's sees every building, as retail did
	const Int observer = runsOwnAI() ? m_player->getPlayerIndex() : -1;
	Region2D bounds;
	getPlayerStructureBounds(&bounds, playerNdx, FALSE, observer);

	if( power->getSpecialPowerType() == SPECIAL_CLUSTER_MINES || power->getSpecialPowerType() == NUKE_SPECIAL_CLUSTER_MINES )
	{
		// hackus brutus - mine the entrances to our base.
		AsciiString pathLabel;
		Int mode = GameLogicRandomValue(0, 2);
		if (mode==1) {
				pathLabel.format("%s%d", SKIRMISH_FLANK, m_player->getMpStartIndex()+1);
		}	else if (mode==2) {
				pathLabel.format("%s%d", SKIRMISH_BACKDOOR, m_player->getMpStartIndex()+1);
		}	else {
			pathLabel.format("%s%d", SKIRMISH_CENTER, m_player->getMpStartIndex()+1);
		}

		Coord3D goalPos = m_baseCenter;
		Waypoint *way = TheTerrainLogic->getClosestWaypointOnPath( &goalPos, pathLabel );
		if (way) {
			goalPos = *way->getLocation();
		} else {
			if (!influenceMapAttackGoal(&goalPos)) {
				Region2D bounds;
				getPlayerStructureBounds(&bounds, getMyEnemyPlayerIndex(), FALSE, observer);
				goalPos.x = bounds.lo.x + bounds.width()/2;
				goalPos.y = bounds.lo.y + bounds.height()/2;
			}
		}
		Coord2D offset;
		offset.x = goalPos.x-m_baseCenter.x;
		offset.y = goalPos.y-m_baseCenter.y;
		offset.normalize();
		offset.x *= m_baseRadius;
		offset.y *= m_baseRadius;
		*retPos = m_baseCenter;
		retPos->x += offset.x;
		retPos->y += offset.y;
		retPos->z = TheTerrainLogic->getGroundHeight(retPos->x, retPos->y);
		return TRUE;
	}

	return AIPlayer::computeSuperweaponTarget(power, retPos, playerNdx, weaponRadius);

}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void AISkirmishPlayer::crc( Xfer *xfer )
{

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info;
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void AISkirmishPlayer::xfer( Xfer *xfer )
{

	// version
	// 2: the current enemy and the frame to look for one again.  Without them a loaded game picked
	//    its enemy afresh on the first frame and played on differently from the one that was saved.
	// 3: the surrender clock.
	// 4: (G107) the local fight's post, its radius, the enemy it was placed for and a move of its guards still to make.
	XferVersion currentVersion = 4;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// xfer base class info
	AIPlayer::xfer( xfer );

	if( version >= 2 )
	{
		xfer->xferUnsignedInt( &m_frameToCheckEnemy );
		Int enemyIndex = m_currentEnemy ? m_currentEnemy->getPlayerIndex() : -1;
		xfer->xferInt( &enemyIndex );
		if( xfer->getXferMode() == XFER_LOAD )
			m_currentEnemy = enemyIndex >= 0 ? ThePlayerList->getNthPlayer( enemyIndex ) : NULL;
	}

	if( version >= 3 )
	{
		xfer->xferUnsignedInt( &m_hopelessSinceFrame );
		xfer->xferUnsignedInt( &m_surrenderFrame );
	}

	if( version >= 4 )
	{
		xfer->xferCoord3D( &m_frontPost );
		xfer->xferReal( &m_frontRadius );
		xfer->xferInt( &m_frontEnemy );
		xfer->xferBool( &m_frontMovePending );
		xfer->xferCoord3D( &m_frontOldPost );
	}
	if( xfer->getXferMode() == XFER_LOAD )
		m_localFightsKnown = FALSE;		// from the map and the loaded game's rules, worked out again when first asked

	// front base defense
	xfer->xferInt( &m_curFrontBaseDefense );

	// flank base defense
	xfer->xferInt( &m_curFlankBaseDefense );

	// front left defense angle
	xfer->xferReal( &m_curFrontLeftDefenseAngle );

	// front right defense angle
	xfer->xferReal( &m_curFrontRightDefenseAngle );

	// left flank left defense angle
	xfer->xferReal( &m_curLeftFlankLeftDefenseAngle );

	// left flank right defense angle
	xfer->xferReal( &m_curLeftFlankRightDefenseAngle );

	// right flank left defense angle
	xfer->xferReal( &m_curRightFlankLeftDefenseAngle );

	// right flank right defense angle
	xfer->xferReal( &m_curRightFlankRightDefenseAngle );

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void AISkirmishPlayer::loadPostProcess( void )
{
	// (G125) the free sites' caches are read off build lists a frame at a time: a load starts them afresh
	forgetHeldSites();
	forgetSiteHolders();

	AIPlayer::loadPostProcess();
}  // end loadPostProcess

