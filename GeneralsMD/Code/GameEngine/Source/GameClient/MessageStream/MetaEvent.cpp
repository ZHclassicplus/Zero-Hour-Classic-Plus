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

// FILE: MetaEvent.cpp ////////////////////////////////////////////////////////////////////////////
// Created:    Colin Day, September 2001
// Desc:       Translating keystrokes into event command messages
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/QuickSaves.h"		// 2026-12-03: the quick save keys
#include "Common/INI.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "Common/UserPreferences.h"

#include "GameClient/Drawable.h"
#include "GameClient/GlassSound.h"
#include "GameClient/Mouse.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/ParticleSys.h"	// for ParticleSystemDebugDisplay
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/DebugDisplay.h"	// for AudioDebugDisplay
#include "GameClient/GameText.h"
#include "GameClient/HotKey.h"
#include "GameClient/MetaEvent.h"

#include "GameLogic/GameLogic.h" // for TheGameLogic->getFrame()
#include "GameLogic/Object.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "Common/ActionManager.h"
#include "Common/Upgrade.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/ChinookAIUpdate.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/SupplyTruckAIUpdate.h"
#include "GameClient/View.h"
#include "Common/SpecialPower.h"
#include "GameClient/ControlBar.h"
#include "GameClient/VoiceControls.h"
#include <algorithm>
#include <vector>


#define dont_DUMP_ALL_KEYS_TO_LOG


#ifdef DUMP_ALL_KEYS_TO_LOG
#include "GameClient/Keyboard.h"
#endif

MetaMap *TheMetaMap = NULL;

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif


// DEFINES ////////////////////////////////////////////////////////////////////

// PRIVATE TYPES //////////////////////////////////////////////////////////////////////////////////

// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////

static const LookupListRec GameMessageMetaTypeNames[] = 
{
	{ "SAVE_VIEW1",																GameMessage::MSG_META_SAVE_VIEW1 },
	{ "SAVE_VIEW2",																GameMessage::MSG_META_SAVE_VIEW2 },
	{ "SAVE_VIEW3",																GameMessage::MSG_META_SAVE_VIEW3 },
	{ "SAVE_VIEW4",																GameMessage::MSG_META_SAVE_VIEW4 },
	{ "SAVE_VIEW5",																GameMessage::MSG_META_SAVE_VIEW5 },
	{ "SAVE_VIEW6",																GameMessage::MSG_META_SAVE_VIEW6 },
	{ "SAVE_VIEW7",																GameMessage::MSG_META_SAVE_VIEW7 },
	{ "SAVE_VIEW8",																GameMessage::MSG_META_SAVE_VIEW8 },
	{ "VIEW_VIEW1",																GameMessage::MSG_META_VIEW_VIEW1 },
	{ "VIEW_VIEW2",																GameMessage::MSG_META_VIEW_VIEW2 },
	{ "VIEW_VIEW3",																GameMessage::MSG_META_VIEW_VIEW3 },
	{ "VIEW_VIEW4",																GameMessage::MSG_META_VIEW_VIEW4 },
	{ "VIEW_VIEW5",																GameMessage::MSG_META_VIEW_VIEW5 },
	{ "VIEW_VIEW6",																GameMessage::MSG_META_VIEW_VIEW6 },
	{ "VIEW_VIEW7",																GameMessage::MSG_META_VIEW_VIEW7 },
	{ "VIEW_VIEW8",																GameMessage::MSG_META_VIEW_VIEW8 },
	{ "CREATE_TEAM0",															GameMessage::MSG_META_CREATE_TEAM0 },
	{ "CREATE_TEAM1",															GameMessage::MSG_META_CREATE_TEAM1 },
	{ "CREATE_TEAM2",															GameMessage::MSG_META_CREATE_TEAM2 },
	{ "CREATE_TEAM3",															GameMessage::MSG_META_CREATE_TEAM3 },
	{ "CREATE_TEAM4",															GameMessage::MSG_META_CREATE_TEAM4 },
	{ "CREATE_TEAM5",															GameMessage::MSG_META_CREATE_TEAM5 },
	{ "CREATE_TEAM6",															GameMessage::MSG_META_CREATE_TEAM6 },
	{ "CREATE_TEAM7",															GameMessage::MSG_META_CREATE_TEAM7 },
	{ "CREATE_TEAM8",															GameMessage::MSG_META_CREATE_TEAM8 },
	{ "CREATE_TEAM9",															GameMessage::MSG_META_CREATE_TEAM9 },
	{ "SELECT_TEAM0",															GameMessage::MSG_META_SELECT_TEAM0 },
	{ "SELECT_TEAM1",															GameMessage::MSG_META_SELECT_TEAM1 },
	{ "SELECT_TEAM2",															GameMessage::MSG_META_SELECT_TEAM2 },
	{ "SELECT_TEAM3",															GameMessage::MSG_META_SELECT_TEAM3 },
	{ "SELECT_TEAM4",															GameMessage::MSG_META_SELECT_TEAM4 },
	{ "SELECT_TEAM5",															GameMessage::MSG_META_SELECT_TEAM5 },
	{ "SELECT_TEAM6",															GameMessage::MSG_META_SELECT_TEAM6 },
	{ "SELECT_TEAM7",															GameMessage::MSG_META_SELECT_TEAM7 },
	{ "SELECT_TEAM8",															GameMessage::MSG_META_SELECT_TEAM8 },
	{ "SELECT_TEAM9",															GameMessage::MSG_META_SELECT_TEAM9 },
	{ "ADD_TEAM0",																GameMessage::MSG_META_ADD_TEAM0 },
	{ "ADD_TEAM1",																GameMessage::MSG_META_ADD_TEAM1 },
	{ "ADD_TEAM2",																GameMessage::MSG_META_ADD_TEAM2 },
	{ "ADD_TEAM3",																GameMessage::MSG_META_ADD_TEAM3 },
	{ "ADD_TEAM4",																GameMessage::MSG_META_ADD_TEAM4 },
	{ "ADD_TEAM5",																GameMessage::MSG_META_ADD_TEAM5 },
	{ "ADD_TEAM6",																GameMessage::MSG_META_ADD_TEAM6 },
	{ "ADD_TEAM7",																GameMessage::MSG_META_ADD_TEAM7 },
	{ "ADD_TEAM8",																GameMessage::MSG_META_ADD_TEAM8 },
	{ "ADD_TEAM9",																GameMessage::MSG_META_ADD_TEAM9 },
	{ "VIEW_TEAM0",																GameMessage::MSG_META_VIEW_TEAM0 },
	{ "VIEW_TEAM1",																GameMessage::MSG_META_VIEW_TEAM1 },
	{ "VIEW_TEAM2",																GameMessage::MSG_META_VIEW_TEAM2 },
	{ "VIEW_TEAM3",																GameMessage::MSG_META_VIEW_TEAM3 },
	{ "VIEW_TEAM4",																GameMessage::MSG_META_VIEW_TEAM4 },
	{ "VIEW_TEAM5",																GameMessage::MSG_META_VIEW_TEAM5 },
	{ "VIEW_TEAM6",																GameMessage::MSG_META_VIEW_TEAM6 },
	{ "VIEW_TEAM7",																GameMessage::MSG_META_VIEW_TEAM7 },
	{ "VIEW_TEAM8",																GameMessage::MSG_META_VIEW_TEAM8 },
	{ "VIEW_TEAM9",																GameMessage::MSG_META_VIEW_TEAM9 },
	{ "SELECT_MATCHING_UNITS",										GameMessage::MSG_META_SELECT_MATCHING_UNITS },
	{ "SELECT_NEXT_UNIT",													GameMessage::MSG_META_SELECT_NEXT_UNIT },
	{ "SELECT_PREV_UNIT",													GameMessage::MSG_META_SELECT_PREV_UNIT },
	{ "SELECT_NEXT_WORKER",												GameMessage::MSG_META_SELECT_NEXT_WORKER },
	{ "SELECT_PREV_WORKER",												GameMessage::MSG_META_SELECT_PREV_WORKER },
	{ "SELECT_NEXT_IDLE_WORKER",							GameMessage::MSG_META_SELECT_NEXT_IDLE_WORKER },
	{ "SELECT_NEXT_IDLE_UNIT",								GameMessage::MSG_META_SELECT_NEXT_IDLE_UNIT },
	{ "SELECT_NEXT_IDLE_AIRCRAFT",						GameMessage::MSG_META_SELECT_NEXT_IDLE_AIRCRAFT },
	{ "SELECT_NEXT_IDLE_VEHICLE",							GameMessage::MSG_META_SELECT_NEXT_IDLE_VEHICLE },
	{ "SELECT_NEXT_IDLE_INFANTRY",						GameMessage::MSG_META_SELECT_NEXT_IDLE_INFANTRY },
	{ "COMMAND_SLOT01",											GameMessage::MSG_META_COMMAND_SLOT01 },
	{ "COMMAND_SLOT02",											GameMessage::MSG_META_COMMAND_SLOT02 },
	{ "COMMAND_SLOT03",											GameMessage::MSG_META_COMMAND_SLOT03 },
	{ "COMMAND_SLOT04",											GameMessage::MSG_META_COMMAND_SLOT04 },
	{ "COMMAND_SLOT05",											GameMessage::MSG_META_COMMAND_SLOT05 },
	{ "COMMAND_SLOT06",											GameMessage::MSG_META_COMMAND_SLOT06 },
	{ "COMMAND_SLOT07",											GameMessage::MSG_META_COMMAND_SLOT07 },
	{ "COMMAND_SLOT08",											GameMessage::MSG_META_COMMAND_SLOT08 },
	{ "COMMAND_SLOT09",											GameMessage::MSG_META_COMMAND_SLOT09 },
	{ "COMMAND_SLOT10",											GameMessage::MSG_META_COMMAND_SLOT10 },
	{ "COMMAND_SLOT11",											GameMessage::MSG_META_COMMAND_SLOT11 },
	{ "COMMAND_SLOT12",											GameMessage::MSG_META_COMMAND_SLOT12 },
	{ "COMMAND_SLOT13",											GameMessage::MSG_META_COMMAND_SLOT13 },
	{ "COMMAND_SLOT14",											GameMessage::MSG_META_COMMAND_SLOT14 },
	{ "COMMAND_SLOT15",											GameMessage::MSG_META_COMMAND_SLOT15 },
	{ "COMMAND_SLOT16",											GameMessage::MSG_META_COMMAND_SLOT16 },
	{ "COMMAND_SLOT17",											GameMessage::MSG_META_COMMAND_SLOT17 },
	{ "COMMAND_SLOT18",											GameMessage::MSG_META_COMMAND_SLOT18 },
	{ "SHORTCUT_SLOT01",										GameMessage::MSG_META_SHORTCUT_SLOT01 },
	{ "SHORTCUT_SLOT02",										GameMessage::MSG_META_SHORTCUT_SLOT02 },
	{ "SHORTCUT_SLOT03",										GameMessage::MSG_META_SHORTCUT_SLOT03 },
	{ "SHORTCUT_SLOT04",										GameMessage::MSG_META_SHORTCUT_SLOT04 },
	{ "SHORTCUT_SLOT05",										GameMessage::MSG_META_SHORTCUT_SLOT05 },
	{ "SHORTCUT_SLOT06",										GameMessage::MSG_META_SHORTCUT_SLOT06 },
	{ "SHORTCUT_SLOT07",										GameMessage::MSG_META_SHORTCUT_SLOT07 },
	{ "SHORTCUT_SLOT08",										GameMessage::MSG_META_SHORTCUT_SLOT08 },
	{ "SHORTCUT_SLOT09",										GameMessage::MSG_META_SHORTCUT_SLOT09 },
	{ "SHORTCUT_SLOT10",										GameMessage::MSG_META_SHORTCUT_SLOT10 },
	{ "SHORTCUT_SLOT11",										GameMessage::MSG_META_SHORTCUT_SLOT11 },
	{ "SELECT_HERO",												      GameMessage::MSG_META_SELECT_HERO },
	{ "SELECT_ALL",																GameMessage::MSG_META_SELECT_ALL },
	{ "SELECT_ALL_AIRCRAFT",											GameMessage::MSG_META_SELECT_ALL_AIRCRAFT },
	{ "SELECT_ALL_MILITARY",           GameMessage::MSG_META_SELECT_ALL_MILITARY },
	{ "SELECT_ALL_VEHICLES",           GameMessage::MSG_META_SELECT_ALL_VEHICLES },
	{ "SELECT_ALL_BARRACKS",           GameMessage::MSG_META_SELECT_ALL_BARRACKS },
	{ "SELECT_ALL_WARFACTORIES",       GameMessage::MSG_META_SELECT_ALL_WARFACTORIES },
	{ "SELECT_ALL_AIRFIELDS",          GameMessage::MSG_META_SELECT_ALL_AIRFIELDS },
	{ "SELECT_ALL_IDLE_UNITS",         GameMessage::MSG_META_SELECT_ALL_IDLE_UNITS },
	{ "SELECT_ALL_IDLE_AIRCRAFT",      GameMessage::MSG_META_SELECT_ALL_IDLE_AIRCRAFT },
	{ "SELECT_ALL_IDLE_VEHICLES",      GameMessage::MSG_META_SELECT_ALL_IDLE_VEHICLES },
	{ "VIEW_COMMAND_CENTER",											GameMessage::MSG_META_VIEW_COMMAND_CENTER },
	{ "VIEW_LAST_RADAR_EVENT",										GameMessage::MSG_META_VIEW_LAST_RADAR_EVENT },
	{ "SCATTER",																	GameMessage::MSG_META_SCATTER },
	{ "STOP",																			GameMessage::MSG_META_STOP },
	{ "TOGGLE_ATTACKMOVE",											GameMessage::MSG_META_TOGGLE_ATTACKMOVE },
	{ "TOGGLE_FORCEATTACK",											GameMessage::MSG_META_TOGGLE_FORCEATTACK },
	{ "TOGGLE_PURCHASE_SCIENCE",								GameMessage::MSG_META_TOGGLE_PURCHASE_SCIENCE },
	{ "HOLD_POSITION",													GameMessage::MSG_META_HOLD_POSITION },
	{ "AUTO_GARRISON",													GameMessage::MSG_META_AUTO_GARRISON },
	{ "AUTO_REPAIR",														GameMessage::MSG_META_AUTO_REPAIR },
	{ "TOGGLE_GUARD",														GameMessage::MSG_META_TOGGLE_GUARD },
	{ "TOGGLE_MOVE",														GameMessage::MSG_META_TOGGLE_MOVE },
	{ "TOGGLE_PAUSE",														GameMessage::MSG_META_TOGGLE_PAUSE },
	{ "DEPLOY",																		GameMessage::MSG_META_DEPLOY },
	{ "CREATE_FORMATION",													GameMessage::MSG_META_CREATE_FORMATION },
	{ "FOLLOW",																		GameMessage::MSG_META_FOLLOW },
	{ "CHAT_PLAYERS",															GameMessage::MSG_META_CHAT_PLAYERS },
	{ "CHAT_ALLIES",															GameMessage::MSG_META_CHAT_ALLIES },
	{ "CHAT_EVERYONE",														GameMessage::MSG_META_CHAT_EVERYONE },
	{ "DIPLOMACY",																GameMessage::MSG_META_DIPLOMACY },
	{ "PLACE_BEACON",															GameMessage::MSG_META_PLACE_BEACON },
	{ "DELETE_BEACON",														GameMessage::MSG_META_REMOVE_BEACON },
	{ "SIGNAL_ATTACK",														GameMessage::MSG_META_SIGNAL_ATTACK },
	{ "SIGNAL_DEFEND",														GameMessage::MSG_META_SIGNAL_DEFEND },
	{ "SIGNAL_ATTENTION",													GameMessage::MSG_META_SIGNAL_ATTENTION },
	{ "REQUEST_MONEY",														GameMessage::MSG_META_REQUEST_MONEY },
	{ "OPTIONS",																	GameMessage::MSG_META_OPTIONS },
	{ "TOGGLE_LOWER_DETAILS",											GameMessage::MSG_META_TOGGLE_LOWER_DETAILS },
	{ "TOGGLE_CONTROL_BAR",												GameMessage::MSG_META_TOGGLE_CONTROL_BAR },
	{ "BEGIN_PATH_BUILD",													GameMessage::MSG_META_BEGIN_PATH_BUILD },
	{ "END_PATH_BUILD",														GameMessage::MSG_META_END_PATH_BUILD },
	{ "BEGIN_FORCEATTACK",												GameMessage::MSG_META_BEGIN_FORCEATTACK },
	{ "END_FORCEATTACK",													GameMessage::MSG_META_END_FORCEATTACK },
	{ "BEGIN_FORCEMOVE",													GameMessage::MSG_META_BEGIN_FORCEMOVE },
	{ "END_FORCEMOVE",														GameMessage::MSG_META_END_FORCEMOVE },
	{ "BEGIN_WAYPOINTS",													GameMessage::MSG_META_BEGIN_WAYPOINTS },
	{ "END_WAYPOINTS",														GameMessage::MSG_META_END_WAYPOINTS },
	{ "BEGIN_PREFER_SELECTION",										GameMessage::MSG_META_BEGIN_PREFER_SELECTION },
	{ "END_PREFER_SELECTION",											GameMessage::MSG_META_END_PREFER_SELECTION },

	{ "TAKE_SCREENSHOT",													GameMessage::MSG_META_TAKE_SCREENSHOT },
	{ "ALL_CHEER",																GameMessage::MSG_META_ALL_CHEER },

	{ "BEGIN_CAMERA_ROTATE_LEFT",									GameMessage::MSG_META_BEGIN_CAMERA_ROTATE_LEFT },
	{ "END_CAMERA_ROTATE_LEFT",										GameMessage::MSG_META_END_CAMERA_ROTATE_LEFT },
	{ "BEGIN_CAMERA_ROTATE_RIGHT",								GameMessage::MSG_META_BEGIN_CAMERA_ROTATE_RIGHT },
	{ "END_CAMERA_ROTATE_RIGHT",									GameMessage::MSG_META_END_CAMERA_ROTATE_RIGHT },
	{ "BEGIN_CAMERA_ZOOM_IN",											GameMessage::MSG_META_BEGIN_CAMERA_ZOOM_IN },
	{ "END_CAMERA_ZOOM_IN",												GameMessage::MSG_META_END_CAMERA_ZOOM_IN },
	{ "BEGIN_CAMERA_ZOOM_OUT",										GameMessage::MSG_META_BEGIN_CAMERA_ZOOM_OUT },
	{ "END_CAMERA_ZOOM_OUT",											GameMessage::MSG_META_END_CAMERA_ZOOM_OUT },
	{ "CAMERA_RESET",															GameMessage::MSG_META_CAMERA_RESET },
	{ "TOGGLE_CAMERA_TRACKING_DRAWABLE",					GameMessage::MSG_META_TOGGLE_CAMERA_TRACKING_DRAWABLE },
	{ "TOGGLE_FAST_FORWARD_REPLAY",              GameMessage::MSG_META_TOGGLE_FAST_FORWARD_REPLAY },
  	{ "DEMO_INSTANT_QUIT",												GameMessage::MSG_META_DEMO_INSTANT_QUIT },
	{ "SWITCH_CONTROL",														GameMessage::MSG_META_SWITCH_CONTROL },

#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)//may be defined in GameCommon.h
	{ "CHEAT_RUNSCRIPT1",								        	GameMessage::MSG_CHEAT_RUNSCRIPT1 },																	
	{ "CHEAT_RUNSCRIPT2",								        	GameMessage::MSG_CHEAT_RUNSCRIPT2 },																	
	{ "CHEAT_RUNSCRIPT3",								        	GameMessage::MSG_CHEAT_RUNSCRIPT3 },																	
	{ "CHEAT_RUNSCRIPT4",								        	GameMessage::MSG_CHEAT_RUNSCRIPT4 },																	
	{ "CHEAT_RUNSCRIPT5",								        	GameMessage::MSG_CHEAT_RUNSCRIPT5 },																	
	{ "CHEAT_RUNSCRIPT6",								        	GameMessage::MSG_CHEAT_RUNSCRIPT6 },																	
	{ "CHEAT_RUNSCRIPT7",								        	GameMessage::MSG_CHEAT_RUNSCRIPT7 },																	
	{ "CHEAT_RUNSCRIPT8",								        	GameMessage::MSG_CHEAT_RUNSCRIPT8 },																	
	{ "CHEAT_RUNSCRIPT9",								        	GameMessage::MSG_CHEAT_RUNSCRIPT9 },																	
	{ "CHEAT_TOGGLE_SPECIAL_POWER_DELAYS",	      GameMessage::MSG_CHEAT_TOGGLE_SPECIAL_POWER_DELAYS },	
  { "CHEAT_SWITCH_TEAMS",							        	GameMessage::MSG_CHEAT_SWITCH_TEAMS },															
	{ "CHEAT_KILL_SELECTION",						        	GameMessage::MSG_CHEAT_KILL_SELECTION },													
	{ "CHEAT_TOGGLE_HAND_OF_GOD_MODE",		        GameMessage::MSG_CHEAT_TOGGLE_HAND_OF_GOD_MODE },					
	{ "CHEAT_INSTANT_BUILD",							        GameMessage::MSG_CHEAT_INSTANT_BUILD },															
	{ "CHEAT_DESHROUD",									          GameMessage::MSG_CHEAT_DESHROUD },																			
	{ "CHEAT_ADD_CASH",									          GameMessage::MSG_CHEAT_ADD_CASH },																			
	{ "CHEAT_GIVE_ALL_SCIENCES",					        GameMessage::MSG_CHEAT_GIVE_ALL_SCIENCES },											
  { "CHEAT_GIVE_SCIENCEPURCHASEPOINTS",        	GameMessage::MSG_CHEAT_GIVE_SCIENCEPURCHASEPOINTS },
  { "CHEAT_SHOW_HEALTH",                        GameMessage::MSG_CHEAT_SHOW_HEALTH },
  { "CHEAT_TOGGLE_MESSAGE_TEXT",                GameMessage::MSG_CHEAT_TOGGLE_MESSAGE_TEXT },

#endif

#if defined(_DEBUG) || defined(_INTERNAL)
	{ "HELP",																			GameMessage::MSG_META_HELP },

	{ "DEMO_TOGGLE_BEHIND_BUILDINGS",							GameMessage::MSG_META_DEMO_TOGGLE_BEHIND_BUILDINGS },
	{ "DEMO_LOD_DECREASE",												GameMessage::MSG_META_DEMO_LOD_DECREASE },
	{ "DEMO_LOD_INCREASE",												GameMessage::MSG_META_DEMO_LOD_INCREASE },
	{ "DEMO_TOGGLE_LETTERBOX",										GameMessage::MSG_META_DEMO_TOGGLE_LETTERBOX },
	{ "DEMO_TOGGLE_MESSAGE_TEXT",									GameMessage::MSG_META_DEMO_TOGGLE_MESSAGE_TEXT },

	{ "DEMO_GIVE_ALL_SCIENCES",										GameMessage::MSG_META_DEMO_GIVE_ALL_SCIENCES },
	{ "DEMO_GIVE_RANKLEVEL",											GameMessage::MSG_META_DEMO_GIVE_RANKLEVEL },
	{ "DEMO_TAKE_RANKLEVEL",											GameMessage::MSG_META_DEMO_TAKE_RANKLEVEL },
	{ "DEMO_GIVE_SCIENCEPURCHASEPOINTS",					GameMessage::MSG_META_DEMO_GIVE_SCIENCEPURCHASEPOINTS },
	{ "DEMO_SWITCH_TEAMS",												GameMessage::MSG_META_DEMO_SWITCH_TEAMS },
	{ "DEMO_SWITCH_TEAMS_CHINA_USA",							GameMessage::MSG_META_DEMO_SWITCH_TEAMS_BETWEEN_CHINA_USA },
	{ "DEMO_TOGGLE_CASHMAPDEBUG",									GameMessage::MSG_META_DEMO_TOGGLE_CASHMAPDEBUG },
	{ "DEMO_TOGGLE_GRAPHICALFRAMERATEBAR",				GameMessage::MSG_META_DEMO_TOGGLE_GRAPHICALFRAMERATEBAR },
	{ "DEMO_TOGGLE_PARTICLEDEBUG",								GameMessage::MSG_META_DEMO_TOGGLE_PARTICLEDEBUG },
	{ "DEMO_TOGGLE_THREATDEBUG",									GameMessage::MSG_META_DEMO_TOGGLE_THREATDEBUG },
	{ "DEMO_TOGGLE_VISIONDEBUG",									GameMessage::MSG_META_DEMO_TOGGLE_VISIONDEBUG },
	{ "DEMO_TOGGLE_PROJECTILEDEBUG",							GameMessage::MSG_META_DEMO_TOGGLE_PROJECTILEDEBUG },
	{ "DEMO_LOD_DECREASE",												GameMessage::MSG_META_DEMO_LOD_DECREASE },
	{ "DEMO_LOD_INCREASE",												GameMessage::MSG_META_DEMO_LOD_INCREASE },
	{ "DEMO_TOGGLE_SHADOW_VOLUMES",								GameMessage::MSG_META_DEMO_TOGGLE_SHADOW_VOLUMES },
	{ "DEMO_TOGGLE_FOGOFWAR",											GameMessage::MSG_META_DEMO_TOGGLE_FOGOFWAR },
	{ "DEMO_KILL_ALL_ENEMIES",										GameMessage::MSG_META_DEMO_KILL_ALL_ENEMIES },
	{ "DEMO_KILL_SELECTION",											GameMessage::MSG_META_DEMO_KILL_SELECTION },
	{ "DEMO_TOGGLE_HURT_ME_MODE",									GameMessage::MSG_META_DEMO_TOGGLE_HURT_ME_MODE },
	{ "DEMO_TOGGLE_HAND_OF_GOD_MODE",							GameMessage::MSG_META_DEMO_TOGGLE_HAND_OF_GOD_MODE },
	{ "DEMO_DEBUG_SELECTION",											GameMessage::MSG_META_DEMO_DEBUG_SELECTION },
	{ "DEMO_LOCK_CAMERA_TO_SELECTION",						GameMessage::MSG_META_DEMO_LOCK_CAMERA_TO_SELECTION },
	{ "DEMO_TOGGLE_SOUND",												GameMessage::MSG_META_DEMO_TOGGLE_SOUND },
	{ "DEMO_TOGGLE_TRACKMARKS",										GameMessage::MSG_META_DEMO_TOGGLE_TRACKMARKS },
	{ "DEMO_TOGGLE_WATERPLANE",										GameMessage::MSG_META_DEMO_TOGGLE_WATERPLANE },
	{ "DEMO_TIME_OF_DAY",													GameMessage::MSG_META_DEMO_TIME_OF_DAY },
	{ "DEMO_TOGGLE_MILITARY_SUBTITLES",						GameMessage::MSG_META_DEMO_TOGGLE_MILITARY_SUBTITLES },
	{ "DEMO_TOGGLE_MUSIC",												GameMessage::MSG_META_DEMO_TOGGLE_MUSIC },
	{ "DEMO_MUSIC_NEXT_TRACK",										GameMessage::MSG_META_DEMO_MUSIC_NEXT_TRACK },
	{ "DEMO_MUSIC_PREV_TRACK",										GameMessage::MSG_META_DEMO_MUSIC_PREV_TRACK },
	{ "DEMO_NEXT_OBJECTIVE_MOVIE",								GameMessage::MSG_META_DEMO_NEXT_OBJECTIVE_MOVIE },
	{ "DEMO_PLAY_OBJECTIVE_MOVIE1",								GameMessage::MSG_META_DEMO_PLAY_OBJECTIVE_MOVIE1 },
	{ "DEMO_PLAY_OBJECTIVE_MOVIE2",								GameMessage::MSG_META_DEMO_PLAY_OBJECTIVE_MOVIE2 },
	{ "DEMO_PLAY_OBJECTIVE_MOVIE3",								GameMessage::MSG_META_DEMO_PLAY_OBJECTIVE_MOVIE3 },
	{ "DEMO_PLAY_OBJECTIVE_MOVIE4",								GameMessage::MSG_META_DEMO_PLAY_OBJECTIVE_MOVIE4 },
	{ "DEMO_PLAY_OBJECTIVE_MOVIE5",								GameMessage::MSG_META_DEMO_PLAY_OBJECTIVE_MOVIE5 },
	{ "DEMO_PLAY_OBJECTIVE_MOVIE6",								GameMessage::MSG_META_DEMO_PLAY_OBJECTIVE_MOVIE6 },
	{ "DEMO_BEGIN_ADJUST_PITCH",									GameMessage::MSG_META_DEMO_BEGIN_ADJUST_PITCH },
	{ "DEMO_END_ADJUST_PITCH",										GameMessage::MSG_META_DEMO_END_ADJUST_PITCH },
	{ "DEMO_BEGIN_ADJUST_FOV",										GameMessage::MSG_META_DEMO_BEGIN_ADJUST_FOV },
	{ "DEMO_END_ADJUST_FOV",											GameMessage::MSG_META_DEMO_END_ADJUST_FOV },
	{ "DEMO_LOCK_CAMERA_TO_PLANES",								GameMessage::MSG_META_DEMO_LOCK_CAMERA_TO_PLANES },
	{ "DEMO_REMOVE_PREREQ",												GameMessage::MSG_META_DEMO_REMOVE_PREREQ },
	{ "DEMO_RUNSCRIPT1",													GameMessage::MSG_META_DEMO_RUNSCRIPT1 },
	{ "DEMO_RUNSCRIPT2",													GameMessage::MSG_META_DEMO_RUNSCRIPT2 },
	{ "DEMO_RUNSCRIPT3",													GameMessage::MSG_META_DEMO_RUNSCRIPT3 },
	{ "DEMO_RUNSCRIPT4",													GameMessage::MSG_META_DEMO_RUNSCRIPT4 },
	{ "DEMO_RUNSCRIPT5",													GameMessage::MSG_META_DEMO_RUNSCRIPT5 },
	{ "DEMO_RUNSCRIPT6",													GameMessage::MSG_META_DEMO_RUNSCRIPT6 },
	{ "DEMO_RUNSCRIPT7",													GameMessage::MSG_META_DEMO_RUNSCRIPT7 },
	{ "DEMO_RUNSCRIPT8",													GameMessage::MSG_META_DEMO_RUNSCRIPT8 },
	{ "DEMO_RUNSCRIPT9",													GameMessage::MSG_META_DEMO_RUNSCRIPT9 },
	{ "DEMO_ADDCASH",															GameMessage::MSG_META_DEMO_ADD_CASH },
	{ "DEMO_TOGGLE_RENDER",												GameMessage::MSG_META_DEMO_TOGGLE_RENDER },
	{ "DEMO_TOGGLE_BW_VIEW",											GameMessage::MSG_META_DEMO_TOGGLE_BW_VIEW },
	{ "DEMO_TOGGLE_RED_VIEW",											GameMessage::MSG_META_DEMO_TOGGLE_RED_VIEW },
	{ "DEMO_TOGGLE_GREEN_VIEW",										GameMessage::MSG_META_DEMO_TOGGLE_GREEN_VIEW },
	{ "DEMO_TOGGLE_MOTION_BLUR_ZOOM",							GameMessage::MSG_META_DEMO_TOGGLE_MOTION_BLUR_ZOOM },
	{ "DEMO_SHOW_EXTENTS",												GameMessage::MSG_META_DEBUG_SHOW_EXTENTS },
  { "DEMO_SHOW_AUDIO_LOCATIONS",								GameMessage::MSG_META_DEBUG_SHOW_AUDIO_LOCATIONS },
  { "DEMO_SHOW_HEALTH",													GameMessage::MSG_META_DEBUG_SHOW_HEALTH },
	{ "DEMO_GIVE_VETERANCY",											GameMessage::MSG_META_DEBUG_GIVE_VETERANCY },
	{ "DEMO_TAKE_VETERANCY",											GameMessage::MSG_META_DEBUG_TAKE_VETERANCY },
	{ "DEMO_BATTLE_CRY",													GameMessage::MSG_META_DEMO_BATTLE_CRY },
#ifdef ALLOW_SURRENDER
	{ "DEMO_TEST_SURRENDER",											GameMessage::MSG_META_DEMO_TEST_SURRENDER },
#endif
	{ "DEMO_TOGGLE_AVI",													GameMessage::MSG_META_DEMO_TOGGLE_AVI },
	{ "DEMO_PLAY_CAMEO_MOVIE",										GameMessage::MSG_META_DEMO_PLAY_CAMEO_MOVIE },
	{ "DEMO_TOGGLE_ZOOM_LOCK",										GameMessage::MSG_META_DEMO_TOGGLE_ZOOM_LOCK },
	{ "DEMO_TOGGLE_SPECIAL_POWER_DELAYS",					GameMessage::MSG_META_DEMO_TOGGLE_SPECIAL_POWER_DELAYS },

	{ "DEMO_TOGGLE_METRICS",											GameMessage::MSG_META_DEMO_TOGGLE_METRICS},
	{ "DEMO_DESHROUD",														GameMessage::MSG_META_DEMO_DESHROUD },
	{ "DEMO_ENSHROUD",														GameMessage::MSG_META_DEMO_ENSHROUD },
	{ "DEMO_TOGGLE_AI_DEBUG",											GameMessage::MSG_META_DEMO_TOGGLE_AI_DEBUG },
	{ "DEMO_TOGGLE_SUPPLY_CENTER_PLACEMENT",			GameMessage::MSG_META_DEMO_TOGGLE_SUPPLY_CENTER_PLACEMENT },
	{ "DEMO_TOGGLE_NO_DRAW",											GameMessage::MSG_NO_DRAW },
	{ "DEMO_CYCLE_LOD_LEVEL",											GameMessage::MSG_META_DEMO_CYCLE_LOD_LEVEL },
	{ "DEMO_DUMP_ASSETS",													GameMessage::MSG_META_DEBUG_DUMP_ASSETS},
																								
	{ "DEMO_INSTANT_BUILD",												GameMessage::MSG_META_DEMO_INSTANT_BUILD },
	{ "DEMO_TOGGLE_CAMERA_DEBUG",									GameMessage::MSG_META_DEMO_TOGGLE_CAMERA_DEBUG },
																								
	/// Begin VTUNE																
	{ "DEMO_VTUNE_ON",														GameMessage::MSG_META_DEBUG_VTUNE_ON },
	{ "DEMO_VTUNE_OFF",														GameMessage::MSG_META_DEBUG_VTUNE_OFF },
	/// End VTUNE	
																	
																								
	//lorenzen's feather water										
	{ "DEMO_TOGGLE_FEATHER_WATER",								GameMessage::MSG_META_DEBUG_TOGGLE_FEATHER_WATER },
																								
	{ "DEMO_INCR_ANIM_SKATE_SPEED",								GameMessage::MSG_META_DEBUG_INCR_ANIM_SKATE_SPEED },
	{ "DEMO_DECR_ANIM_SKATE_SPEED",								GameMessage::MSG_META_DEBUG_DECR_ANIM_SKATE_SPEED },
	{ "DEMO_CYCLE_EXTENT_TYPE",										GameMessage::MSG_META_DEBUG_CYCLE_EXTENT_TYPE },
	{ "DEMO_INCR_EXTENT_MAJOR",										GameMessage::MSG_META_DEBUG_INCREASE_EXTENT_MAJOR },
	{ "DEMO_DECR_EXTENT_MAJOR",										GameMessage::MSG_META_DEBUG_DECREASE_EXTENT_MAJOR },
	{ "DEMO_INCR_EXTENT_MAJOR_LARGE",							GameMessage::MSG_META_DEBUG_INCREASE_EXTENT_MAJOR_BIG },
	{ "DEMO_DECR_EXTENT_MAJOR_LARGE",							GameMessage::MSG_META_DEBUG_DECREASE_EXTENT_MAJOR_BIG },
	{ "DEMO_INCR_EXTENT_MINOR",										GameMessage::MSG_META_DEBUG_INCREASE_EXTENT_MINOR },
	{ "DEMO_DECR_EXTENT_MINOR",										GameMessage::MSG_META_DEBUG_DECREASE_EXTENT_MINOR },
	{ "DEMO_INCR_EXTENT_MINOR_LARGE",							GameMessage::MSG_META_DEBUG_INCREASE_EXTENT_MINOR_BIG },
	{ "DEMO_DECR_EXTENT_MINOR_LARGE",							GameMessage::MSG_META_DEBUG_DECREASE_EXTENT_MINOR_BIG },
	{ "DEMO_INCR_EXTENT_HEIGHT",									GameMessage::MSG_META_DEBUG_INCREASE_EXTENT_HEIGHT },
	{ "DEMO_DECR_EXTENT_HEIGHT",									GameMessage::MSG_META_DEBUG_DECREASE_EXTENT_HEIGHT },
	{ "DEMO_INCR_EXTENT_HEIGHT_LARGE",						GameMessage::MSG_META_DEBUG_INCREASE_EXTENT_HEIGHT_BIG },
	{ "DEMO_DECR_EXTENT_HEIGHT_LARGE",						GameMessage::MSG_META_DEBUG_DECREASE_EXTENT_HEIGHT_BIG },
	{ "DEMO_TOGGLE_NETWORK",											GameMessage::MSG_META_DEBUG_TOGGLE_NETWORK },
	{ "DEBUG_DUMP_PLAYER_OBJECTS",								GameMessage::MSG_META_DEBUG_DUMP_PLAYER_OBJECTS },
	{ "DEBUG_DUMP_ALL_PLAYER_OBJECTS",						GameMessage::MSG_META_DEBUG_DUMP_ALL_PLAYER_OBJECTS },
	{ "DEMO_WIN",																	GameMessage::MSG_META_DEBUG_WIN },
	{ "DEMO_TOGGLE_DEBUG_STATS",									GameMessage::MSG_META_DEMO_TOGGLE_DEBUG_STATS },
	{ "DEBUG_OBJECT_ID_PERFORMANCE",							GameMessage::MSG_META_DEBUG_OBJECT_ID_PERFORMANCE },
	{ "DEBUG_DRAWABLE_ID_PERFORMANCE",						GameMessage::MSG_META_DEBUG_DRAWABLE_ID_PERFORMANCE },
	{ "DEBUG_SLEEPY_UPDATE_PERFORMANCE",					GameMessage::MSG_META_DEBUG_SLEEPY_UPDATE_PERFORMANCE },
#endif // defined(_DEBUG) || defined(_INTERNAL)


#if defined(_INTERNAL) || defined(_DEBUG) 
	{ "DEMO_TOGGLE_AUDIODEBUG",										GameMessage::MSG_META_DEMO_TOGGLE_AUDIODEBUG },
#endif//defined(_INTERNAL) || defined(_DEBUG)
#ifdef DUMP_PERF_STATS
	{ "DEMO_PERFORM_STATISTICAL_DUMP",						GameMessage::MSG_META_DEMO_PERFORM_STATISTICAL_DUMP },
#endif//DUMP_PERF_STATS


	{ NULL, 0	}// keep this last!
};


///////////////////////////////////////////////////////////////////////////////////////////////////
// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////
static const FieldParse TheMetaMapFieldParseTable[] = 
{

	{ "Key",								INI::parseLookupList,						KeyNames, offsetof( MetaMapRec, m_key ) },	
	{ "Transition",					INI::parseLookupList,						TransitionNames, offsetof( MetaMapRec, m_transition ) },		
	{ "Modifiers",					INI::parseLookupList,						ModifierNames, offsetof( MetaMapRec, m_modState ) },		
	{ "UseableIn",					INI::parseBitString32,					TheCommandUsableInNames, offsetof( MetaMapRec, m_usableIn ) },		
	{ "Category",						INI::parseLookupList,						CategoryListName, offsetof( MetaMapRec, m_category ) },		
	{ "Description",				INI::parseAndTranslateLabel,		0, offsetof( MetaMapRec, m_description ) },		
	{ "DisplayName",				INI::parseAndTranslateLabel,		0, offsetof( MetaMapRec, m_displayName ) },		
	
	{ NULL,									NULL,														0, 0 }  // keep this last

};

// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////////////////////////

// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
MetaEventTranslator::MetaEventTranslator() : 
	m_lastKeyDown(MK_NONE),
	m_lastModState(0)
{
	for (Int i = 0; i < NUM_MOUSE_BUTTONS; ++i) {
		m_nextUpShouldCreateDoubleClick[i] = FALSE;
	}


}

//-------------------------------------------------------------------------------------------------
MetaEventTranslator::~MetaEventTranslator()
{
}

//-------------------------------------------------------------------------------------------------
static const char * findGameMessageNameByType(GameMessage::Type type)
{
	for (const LookupListRec* metaNames = GameMessageMetaTypeNames; metaNames->name; metaNames++)
		if (metaNames->value == (Int)type)
			return metaNames->name;

	DEBUG_CRASH(("MetaTypeName %d not found -- did you remember to add it to GameMessageMetaTypeNames[] ?\n"));
	return "???";
}

//-------------------------------------------------------------------------------------------------
/** The command bar slot keys have to behave exactly like a click on the cell they press, and a
	* shift-click on a build button queues a whole batch instead of one unit. Holding shift must
	* therefore not stop the slot from matching. Every other modifier still has to match exactly,
	* and a slot the player deliberately bound to shift is compared as-is.  The Force Attack hold is
	* the same: shift on top of it queues the circle, so pressing shift must neither end the hold nor
	* stop it from starting.  So are the camera's rotate keys: shift held over them flips the 45 degree
	* steps (InGameUI::update), and a key let go with shift down still has to end the turn. */
//-------------------------------------------------------------------------------------------------
static Bool metaIgnoresShift(const MetaMapRec *map)
{
	const Bool slot = map->m_meta >= GameMessage::MSG_META_COMMAND_SLOT01 &&
										map->m_meta <= GameMessage::MSG_META_COMMAND_SLOT18;
	const Bool forceAttackHold = map->m_meta == GameMessage::MSG_META_BEGIN_FORCEATTACK ||
															 map->m_meta == GameMessage::MSG_META_END_FORCEATTACK;
	const Bool cameraRotate = map->m_meta >= GameMessage::MSG_META_BEGIN_CAMERA_ROTATE_LEFT &&
														map->m_meta <= GameMessage::MSG_META_END_CAMERA_ROTATE_RIGHT;
	return ( slot || forceAttackHold || cameraRotate ) && (map->m_modState & SHIFT) == 0;
}

//-------------------------------------------------------------------------------------------------
/** Ctrl+Shift+C: every selected unit that can capture a building is sent to capture one, each a
	* different one, the nearest pairs first. It is the order a right-click on the building gives,
	* one message per unit with that unit named as its source, so the logic sees nothing it would
	* not see from a player clicking each soldier onto each building in turn. A building is a target
	* only when the game's own test says this unit may capture it (ready, upgraded, seen, not an
	* ally's), and only within CAPTURE_NEAREST_RANGE of the unit, so a squad beside three oil
	* derricks takes those three and the fourth man stays where he is. */
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
// 2026-11-15.  Two orders for what is selected, each on a key and on a spoken word.
//
// "Mount" (Ctrl+Alt+M): the selected infantry board the selected transports, shared out between
// them so nobody has to be sent one at a time.  A helicopter lands for its passengers as it does
// for any order to board it.  Who goes where:
//   - a Humvee takes one Pathfinder, and Missile Defenders in its other seats;
//   - a Combat Chinook (the Air Force General's) takes Missile Defenders first;
//   - a Chinook takes Rangers first;
//   - whoever is left fills whatever seats are left, Chinooks before Combat Chinooks before Humvees.
// Only selected transports and selected infantry take part.
//
// "Drop" (Ctrl+Alt+D): every passenger of the selected Chinooks is told to get out, as a click on
// each passenger's picture tells it.  During a combat drop run that is the free fall: they ride to
// the drop point and fall there instead of roping down.
//-------------------------------------------------------------------------------------------------
static Bool nameHas( const Object *obj, const char *part )
{
	return obj != NULL && strstr( obj->getTemplate()->getName().str(), part ) != NULL;
}

static void selectOnly( const std::vector<Object *>& these )
{
	GameMessage *only = TheMessageStream->appendMessage( GameMessage::MSG_CREATE_SELECTED_GROUP_NO_SOUND );
	only->appendBooleanArgument( TRUE );
	for( size_t i = 0; i < these.size(); i++ )
		only->appendObjectIDArgument( these[ i ]->getID() );
}

// 2026-11-29: who sits where is each transport's seat plan in the VOICE CONTROLS menu
// (VoiceControls.h).  The plans the game starts with are the rules above: a Humvee's first seat for
// a Pathfinder and the rest for Missile Defenders, a Chinook's for Rangers, a Combat Chinook's for
// Missile Defenders.  A marked seat goes to its own kind first; an empty seat takes anyone; a seat
// marked for a kind nobody here is goes to anyone, unless the plan says marked seats take only their
// own kind.  A transport whose plan says so comes when infantry are told to mount on their own: the
// Humvees and Chinooks, as before.
static Bool rideIsCalled( const Object *obj )
{
	const VoiceSeatPlan *plan = VoiceControls_seatPlanOf( obj->getTemplate() );
	if( plan )
		return plan->called;
	return nameHas( obj, "Chinook" ) || nameHas( obj, "Humvee" );		// a transport the menu does not know
}

static AsciiString riderFamily( const Object *obj )
{
	const VoiceFamily *family = VoiceControls_familyOf( obj->getTemplate() );
	return family ? family->key : obj->getTemplate()->getName();
}

static void issueMountTransports( void )
{
	if( TheInGameUI == NULL || TheGameLogic == NULL || TheMessageStream == NULL )
		return;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	if( selected == NULL )
		return;

	struct Ride
	{
		Object *obj;
		Int seats;												// seats still free
		std::vector<AsciiString> open;		// the plan's seats still free, front first ("" for anyone)
		Bool strict;
		std::vector<Object *> riders;
	};
	struct Seating
	{
		/// a fresh ride: the plan's seats less what its passengers already sit in
		static void open( Ride& ride, Int seats )
		{
			ride.seats = seats;
			ride.strict = FALSE;
			ride.open.clear();
			const VoiceSeatPlan *plan = VoiceControls_seatPlanOf( ride.obj->getTemplate() );
			if( plan )
			{
				ride.open = plan->seats;
				ride.strict = plan->strict;
			}
			const ContainedItemsList *inside = ride.obj->getContain() ? ride.obj->getContain()->getContainedItemsList() : NULL;
			if( inside )
				for( ContainedItemsList::const_iterator it = inside->begin(); it != inside->end(); ++it )
					if( *it )
						occupy( ride, riderFamily( *it ) );
			while( (Int)ride.open.size() > ride.seats )
				ride.open.pop_back();
		}
		/// a passenger already aboard sits in his kind's seat, else anyone's, else the back one
		static void occupy( Ride& ride, const AsciiString& who )
		{
			for( size_t i = 0; i < ride.open.size(); i++ )
				if( ride.open[ i ] == who )
				{
					ride.open.erase( ride.open.begin() + i );
					return;
				}
			for( size_t i = 0; i < ride.open.size(); i++ )
				if( ride.open[ i ].isEmpty() )
				{
					ride.open.erase( ride.open.begin() + i );
					return;
				}
			if( !ride.open.empty() )
				ride.open.pop_back();
		}
		/// what sitting here costs a soldier of this kind: -1 when he may not
		static Int penalty( const Ride& ride, const AsciiString& who, Int *index )
		{
			for( size_t i = 0; i < ride.open.size(); i++ )
				if( ride.open[ i ] == who )
				{
					*index = (Int)i;
					return 0;
				}
			const Int unplanned = ride.seats - (Int)ride.open.size();
			Bool anyone = unplanned > 0;
			for( size_t i = 0; i < ride.open.size() && !anyone; i++ )
				anyone = ride.open[ i ].isEmpty();
			if( anyone )
				return 150;
			return ride.strict ? -1 : 300;
		}
		/// the seats a soldier of this kind fills: his own kind's first, then anyone's, then the back one
		static void take( Ride& ride, const AsciiString& who, Int needs )
		{
			for( Int n = 0; n < needs; n++ )
			{
				Bool done = FALSE;
				for( size_t i = 0; i < ride.open.size() && !done; i++ )
					if( ride.open[ i ] == who )
					{
						ride.open.erase( ride.open.begin() + i );
						done = TRUE;
					}
				if( !done && ride.seats - (Int)ride.open.size() > 0 )
					done = TRUE;		// an unplanned seat
				for( size_t i = 0; i < ride.open.size() && !done; i++ )
					if( ride.open[ i ].isEmpty() )
					{
						ride.open.erase( ride.open.begin() + i );
						done = TRUE;
					}
				if( !done && !ride.open.empty() )
					ride.open.pop_back();
				ride.seats--;
			}
		}
	};

	std::vector<Ride> rides;
	std::vector<Object *> everything, foot;
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
	{
		Object *obj = *it ? (*it)->getObject() : NULL;
		if( obj == NULL || !obj->isLocallyControlled() || obj->isEffectivelyDead() )
			continue;
		everything.push_back( obj );
		if( obj->isKindOf( KINDOF_INFANTRY ) )
		{
			if( obj->getContainedBy() == NULL )
				foot.push_back( obj );
			continue;
		}
		ContainModuleInterface *contain = obj->getContain();
		if( contain == NULL || !obj->isKindOf( KINDOF_TRANSPORT ) || obj->isKindOf( KINDOF_STRUCTURE ) )
			continue;
		const Int seats = contain->getContainMax() - (Int)contain->getContainCount();
		if( seats <= 0 )
			continue;
		Ride ride;
		ride.obj = obj;
		Seating::open( ride, seats );
		rides.push_back( ride );
	}
	DEBUG_LOG(( "MOUNT: %d transport(s) with seats and %d infantry selected\n", (Int)rides.size(), (Int)foot.size() ));

	// Only the transports selected: our own infantry on foot within 400 of one of them board.
	if( foot.empty() && !rides.empty() )
	{
		for( Object *other = TheGameLogic->getFirstObject(); other; other = other->getNextObject() )
		{
			if( !other->isLocallyControlled() || other->isEffectivelyDead() || other->getContainedBy() != NULL ||
					!other->isKindOf( KINDOF_INFANTRY ) )
				continue;
			for( size_t r = 0; r < rides.size(); r++ )
			{
				const Real dx = other->getPosition()->x - rides[ r ].obj->getPosition()->x;
				const Real dy = other->getPosition()->y - rides[ r ].obj->getPosition()->y;
				if( dx * dx + dy * dy <= 400.0f * 400.0f )
				{
					foot.push_back( other );
					break;
				}
			}
		}
	}

	// The infantry need no transport selected with them: every transport of ours whose plan says it
	// comes, with free seats, is called on, and the seating below takes the nearest for each soldier.
	// A Chinook carrying supplies is left to its work.  A Chinook lands for its passengers by itself,
	// as for any order to board it.
	if( !foot.empty() )
	{
		Int seatsFound = 0;
		for( size_t r = 0; r < rides.size(); r++ )
			seatsFound += rides[ r ].seats;
		for( Object *other = TheGameLogic->getFirstObject(); other; other = other->getNextObject() )
		{
			if( !other->isLocallyControlled() || other->isEffectivelyDead() || other->getContainedBy() != NULL )
				continue;
			if( !other->isKindOf( KINDOF_TRANSPORT ) || other->isKindOf( KINDOF_STRUCTURE ) || !rideIsCalled( other ) )
				continue;
			ContainModuleInterface *contain = other->getContain();
			if( contain == NULL )
				continue;
			const Int seats = contain->getContainMax() - (Int)contain->getContainCount();
			if( seats <= 0 )
				continue;
			AIUpdateInterface *ai = other->getAIUpdateInterface();
			SupplyTruckAIInterface *hauling = ai ? ai->getSupplyTruckAIInterface() : NULL;
			if( hauling != NULL && hauling->isCurrentlyFerryingSupplies() )
				continue;
			Bool already = FALSE;
			for( size_t r = 0; r < rides.size() && !already; r++ )
				already = rides[ r ].obj == other;
			if( already )
				continue;
			Ride ride;
			ride.obj = other;
			Seating::open( ride, seats );
			rides.push_back( ride );
			seatsFound += seats;
		}
		DEBUG_LOG(( "MOUNT: %d infantry, %d transport(s) with %d seat(s) in all\n", (Int)foot.size(), (Int)rides.size(), seatsFound ));
	}
	if( rides.empty() || foot.empty() )
		return;

	// Everyone takes the seat nearest to them: over and over, the closest pair of a soldier still on
	// foot and a transport with room is seated, until nobody or no seat is left.  A seat that is not
	// his kind's counts as extra distance, so a soldier walks a little further to a seat marked for
	// him, and the seats marked first on a plan go first, but nobody crosses the map for one.
	std::vector<Bool> seated( foot.size(), FALSE );
	std::vector<AsciiString> kinds;
	for( size_t f = 0; f < foot.size(); f++ )
		kinds.push_back( riderFamily( foot[ f ] ) );
	for( ;; )
	{
		Int bestFoot = -1, bestRide = -1;
		Real bestCost = 0.0f;
		for( size_t f = 0; f < foot.size(); f++ )
		{
			if( seated[ f ] )
				continue;
			const Int needs = foot[ f ]->getTransportSlotCount();
			if( needs <= 0 )
				continue;
			for( size_t r = 0; r < rides.size(); r++ )
			{
				const Ride& ride = rides[ r ];
				if( needs > ride.seats )
					continue;
				Int index = 0;
				const Int extra = Seating::penalty( ride, kinds[ f ], &index );
				if( extra < 0 )
					continue;
				if( !ride.obj->getContain()->isValidContainerFor( foot[ f ], FALSE ) )
					continue;
				const Real dx = foot[ f ]->getPosition()->x - ride.obj->getPosition()->x;
				const Real dy = foot[ f ]->getPosition()->y - ride.obj->getPosition()->y;
				const Real cost = sqrt( dx * dx + dy * dy ) + (Real)extra + ( extra == 0 ? 10.0f * (Real)index : 0.0f );
				if( bestFoot < 0 || cost < bestCost )
				{
					bestFoot = (Int)f;
					bestRide = (Int)r;
					bestCost = cost;
				}
			}
		}
		if( bestFoot < 0 )
			break;
		Ride& ride = rides[ bestRide ];
		seated[ bestFoot ] = TRUE;
		Seating::take( ride, kinds[ bestFoot ], foot[ bestFoot ]->getTransportSlotCount() );
		ride.riders.push_back( foot[ bestFoot ] );
	}

	Bool any = FALSE;
	for( size_t r = 0; r < rides.size(); r++ )
	{
		if( rides[ r ].riders.empty() )
			continue;
		any = TRUE;
		selectOnly( rides[ r ].riders );
		GameMessage *enter = TheMessageStream->appendMessage( GameMessage::MSG_ENTER );
		enter->appendObjectIDArgument( rides[ r ].riders[ 0 ]->getID() );
		enter->appendObjectIDArgument( rides[ r ].obj->getID() );
		DEBUG_LOG(( "MOUNT: %d into %s\n", (Int)rides[ r ].riders.size(), rides[ r ].obj->getTemplate()->getName().str() ));
	}
	if( any )
		selectOnly( everything );		// the selection the player is looking at goes straight back
	else
		DEBUG_LOG(( "MOUNT: nobody could be seated\n" ));
}

// Chinooks told to drop whose passengers are told to get out a moment later, once the Chinook is in
// the air: told on the ground, they would simply walk off it.
struct PendingDrop
{
	ObjectID chinook;
	UnsignedInt notBefore;
	UnsignedInt giveUp;
};
static std::vector<PendingDrop> s_pendingDrops;

static void tellPassengersOut( Object *chinook )
{
	const ContainedItemsList *riders = chinook->getContain() ? chinook->getContain()->getContainedItemsList() : NULL;
	if( riders == NULL || riders->empty() )
		return;
	// an order to get out names its passenger and goes to the one transport selected
	std::vector<Object *> one( 1, chinook );
	selectOnly( one );
	for( ContainedItemsList::const_iterator it = riders->begin(); it != riders->end(); ++it )
	{
		if( *it == NULL )
			continue;
		GameMessage *out = TheMessageStream->appendMessage( GameMessage::MSG_EXIT );
		out->appendObjectIDArgument( (*it)->getID() );
	}
}

static void selectionBack( void )
{
	std::vector<Object *> everything;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
		if( *it != NULL && (*it)->getObject() != NULL )
			everything.push_back( (*it)->getObject() );
	if( everything.empty() )
		TheMessageStream->appendMessage( GameMessage::MSG_DESTROY_SELECTED_GROUP );
	else
		selectOnly( everything );
}

static void servePendingDrops( void )
{
	if( s_pendingDrops.empty() )
		return;
	if( TheGameLogic == NULL || !TheGameLogic->isInGame() || TheInGameUI == NULL || TheMessageStream == NULL )
	{
		s_pendingDrops.clear();
		return;
	}
	const UnsignedInt frame = TheGameLogic->getFrame();
	Bool told = FALSE;
	for( size_t i = 0; i < s_pendingDrops.size(); )
	{
		Object *chinook = TheGameLogic->findObjectByID( s_pendingDrops[ i ].chinook );
		const Bool gone = chinook == NULL || chinook->isEffectivelyDead() || frame > s_pendingDrops[ i ].giveUp;
		if( !gone && ( frame < s_pendingDrops[ i ].notBefore || !chinook->isSignificantlyAboveTerrain() ) )
		{
			i++;
			continue;
		}
		if( !gone )
		{
			tellPassengersOut( chinook );
			told = TRUE;
		}
		s_pendingDrops.erase( s_pendingDrops.begin() + i );
	}
	if( told )
		selectionBack();
}

extern void CombatDropMark_add( const Coord3D& where, const std::vector<ObjectID>& chinooks );

/// the selected Chinooks with passengers fly to the mouse and combat drop there; FALSE with none
static Bool issueCombatDropAtCursor( Bool freeFall )
{
	if( TheInGameUI == NULL || TheGameLogic == NULL || TheMessageStream == NULL || TheTacticalView == NULL || TheMouse == NULL )
		return FALSE;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	if( selected == NULL )
		return FALSE;

	std::vector<Object *> chinooks;
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
	{
		Object *obj = *it ? (*it)->getObject() : NULL;
		if( obj == NULL || !obj->isLocallyControlled() || obj->isEffectivelyDead() )
			continue;
		if( nameHas( obj, "Chinook" ) && obj->getContain() != NULL && obj->getContain()->getContainCount() > 0 )
			chinooks.push_back( obj );
	}
	if( chinooks.empty() )
		return FALSE;

	Coord3D where;
	const MouseIO *mouse = TheMouse->getMouseStatus();
	if( !TheTacticalView->screenToTerrain( &mouse->pos, &where ) )
		return TRUE;		// the mouse is off the map: nothing to fly to, and the key is still ours

	// a Chinook already letting its men down a rope is left to it; the others go where the mouse is
	std::vector<Object *> going;
	for( size_t c = 0; c < chinooks.size(); c++ )
	{
		ChinookAIUpdate *ai = (ChinookAIUpdate *)chinooks[ c ]->getAIUpdateInterface();
		if( ai == NULL || ai->getFlightStatus() != CHINOOK_DOING_COMBAT_DROP )
			going.push_back( chinooks[ c ] );
	}
	if( !going.empty() )
	{
		selectOnly( going );
		GameMessage *drop = TheMessageStream->appendMessage( GameMessage::MSG_COMBATDROP_AT_LOCATION );
		drop->appendLocationArgument( where );

		// the spot is marked on the ground until the men are out
		std::vector<ObjectID> ids;
		for( size_t c = 0; c < going.size(); c++ )
			ids.push_back( going[ c ]->getID() );
		CombatDropMark_add( where, ids );
	}

	if( freeFall )
	{
		const UnsignedInt frame = TheGameLogic->getFrame();
		for( size_t c = 0; c < chinooks.size(); c++ )
		{
			if( chinooks[ c ]->isSignificantlyAboveTerrain() )
			{
				tellPassengersOut( chinooks[ c ] );
				continue;
			}
			PendingDrop later = { chinooks[ c ]->getID(), frame + LOGICFRAMES_PER_SECOND / 2, frame + 15 * LOGICFRAMES_PER_SECOND };
			s_pendingDrops.push_back( later );
		}
	}
	selectionBack();
	return TRUE;
}

extern Bool CaptureLines_isRanger( const Object *obj );
extern void CaptureLines_claimed( std::vector<ObjectID> *buildings );
extern void CaptureLines_claim( const Object *ranger, const Object *building );

static void issueCaptureNearestBuildings( void )
{
	const Real CAPTURE_NEAREST_RANGE = 1000.0f;

	if( TheInGameUI == NULL || TheGameLogic == NULL || TheActionManager == NULL ||
			TheMessageStream == NULL || TheControlBar == NULL )
		return;

	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	if( selected == NULL )
		return;

	struct Capturer
	{
		Object *obj;
		const CommandButton *button;
	};
	std::vector<Capturer> units;
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
	{
		Object *obj = *it ? (*it)->getObject() : NULL;
		if( obj == NULL || !obj->isLocallyControlled() || obj->isEffectivelyDead() )
			continue;
		if( obj->findSpecialPowerModuleInterface( SPECIAL_INFANTRY_CAPTURE_BUILDING ) == NULL )
			continue;

		// the button the unit's own bar captures with: its power and its options go in the order
		const CommandSet *set = TheControlBar->findCommandSet( obj->getCommandSetString() );
		const CommandButton *button = NULL;
		for( Int i = 0; set != NULL && i < MAX_COMMANDS_PER_SET && button == NULL; i++ )
		{
			const CommandButton *command = set->getCommandButton( i );
			if( command && command->getCommandType() == GUI_COMMAND_SPECIAL_POWER &&
					command->getSpecialPowerTemplate() != NULL &&
					command->getSpecialPowerTemplate()->getSpecialPowerType() == SPECIAL_INFANTRY_CAPTURE_BUILDING )
				button = command;
		}
		if( button == NULL )
			continue;

		Capturer capturer = { obj, button };
		units.push_back( capturer );
	}
	if( units.empty() )
		return;

	// every unit-and-building pair the game would allow, with how far apart they are
	struct Pair
	{
		Real distSqr;
		Int unit;
		Object *building;
		Int tier;		///< 2026-11-29: the capture priorities of the VOICE CONTROLS menu, primary first
	};
	std::vector<Pair> pairs;
	std::vector<ObjectID> claimed;
	CaptureLines_claimed( &claimed );
	for( Object *building = TheGameLogic->getFirstObject(); building; building = building->getNextObject() )
	{
		if( !building->isKindOf( KINDOF_STRUCTURE ) || building->isEffectivelyDead() )
			continue;
		const Bool isClaimed = std::find( claimed.begin(), claimed.end(), building->getID() ) != claimed.end();
		const Int tier = VoiceControls_captureTier( building->getTemplate() );
		if( tier == VOICE_CAPTURE_NEVER )
			continue;

		const Coord3D *bpos = building->getPosition();
		for( Int u = 0; u < (Int)units.size(); u++ )
		{
			const Coord3D *upos = units[ u ].obj->getPosition();
			const Real dx = bpos->x - upos->x;
			const Real dy = bpos->y - upos->y;
			const Real distSqr = dx * dx + dy * dy;
			if( distSqr > CAPTURE_NEAREST_RANGE * CAPTURE_NEAREST_RANGE )
				continue;
			if( !TheActionManager->canCaptureBuilding( units[ u ].obj, building, CMD_FROM_PLAYER ) )
				continue;
			// 2026-11-20: a Ranger leaves a building alone that another of our Rangers is already
			// on its way to or capturing; (G566) and so does every army's
			if( isClaimed && CaptureLines_isRanger( units[ u ].obj ) )
				continue;

			Pair pair = { distSqr, u, building, tier };
			pairs.push_back( pair );
		}
	}

	// the closest pair first, then the closest of what is left: no unit and no building twice.  A
	// building of a higher priority goes before any of a lower one (the default has none: all alike)
	std::vector<Bool> unitTaken( units.size(), FALSE );
	std::vector<Object *> buildingsTaken;
	for( ;; )
	{
		Int best = -1;
		for( Int p = 0; p < (Int)pairs.size(); p++ )
		{
			if( unitTaken[ pairs[ p ].unit ] )
				continue;
			Bool taken = FALSE;
			for( size_t b = 0; b < buildingsTaken.size() && !taken; b++ )
				taken = buildingsTaken[ b ] == pairs[ p ].building;
			if( taken )
				continue;
			if( best < 0 || pairs[ p ].tier < pairs[ best ].tier ||
					( pairs[ p ].tier == pairs[ best ].tier && pairs[ p ].distSqr < pairs[ best ].distSqr ) )
				best = p;
		}
		if( best < 0 )
			break;

		const Capturer &capturer = units[ pairs[ best ].unit ];
		unitTaken[ pairs[ best ].unit ] = TRUE;
		buildingsTaken.push_back( pairs[ best ].building );

		GameMessage *order = TheMessageStream->appendMessage( GameMessage::MSG_DO_SPECIAL_POWER_AT_OBJECT );
		order->appendIntegerArgument( capturer.button->getSpecialPowerTemplate()->getID() );
		order->appendObjectIDArgument( pairs[ best ].building->getID() );
		order->appendIntegerArgument( capturer.button->getOptions() );
		order->appendObjectIDArgument( capturer.obj->getID() );
		if( CaptureLines_isRanger( capturer.obj ) )
			CaptureLines_claim( capturer.obj, pairs[ best ].building );
	}
}

//-------------------------------------------------------------------------------------------------
/** Shift+C with a producing building selected: the newest thing in its queue comes off, the one at the
	* back, so whatever is half built at the front keeps its progress.  It is the cancel a click on
	* the queue gives, named with its producer.  With several buildings selected the longest queue
	* loses one.  FALSE when nothing selected has anything queued. */
//-------------------------------------------------------------------------------------------------
static Bool cancelNewestProduction( void )
{
	if( TheInGameUI == NULL || TheMessageStream == NULL )
		return FALSE;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	if( selected == NULL )
		return FALSE;

	Object *producer = NULL;
	const ProductionEntry *newest = NULL;
	UnsignedInt longest = 0;
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
	{
		Object *obj = *it ? (*it)->getObject() : NULL;
		if( obj == NULL || !obj->isLocallyControlled() || obj->isEffectivelyDead() )
			continue;
		ProductionUpdateInterface *pu = obj->getProductionUpdateInterface();
		if( pu == NULL || pu->getProductionCount() <= longest )
			continue;

		const ProductionEntry *last = NULL;
		for( const ProductionEntry *p = pu->firstProduction(); p; p = pu->nextProduction( p ) )
			last = p;
		if( last == NULL )
			continue;

		longest = pu->getProductionCount();
		producer = obj;
		newest = last;
	}
	if( producer == NULL || newest == NULL )
		return FALSE;

	if( newest->getProductionType() == PRODUCTION_UPGRADE && newest->getProductionUpgrade() )
	{
		GameMessage *cancel = TheMessageStream->appendMessage( GameMessage::MSG_CANCEL_UPGRADE );
		cancel->appendIntegerArgument( newest->getProductionUpgrade()->getUpgradeNameKey() );
		cancel->appendObjectIDArgument( producer->getID() );
	}
	else if( newest->getProductionType() == PRODUCTION_UNIT )
	{
		GameMessage *cancel = TheMessageStream->appendMessage( GameMessage::MSG_CANCEL_UNIT_CREATE );
		cancel->appendIntegerArgument( (Int)newest->getProductionID() );
		cancel->appendObjectIDArgument( producer->getID() );
	}
	else
		return FALSE;

	return TRUE;
}

// Coordinated Strikes (InGameUI.cpp)
extern Bool CoordinatedStrike_onAltNumber( Int group );
extern Bool CoordinatedStrike_isDesignating( void );
extern void CoordinatedStrike_designate( const ICoord2D *pixel );
extern void CoordinatedStrike_cancelDesignating( void );
extern void CoordinatedStrike_onAltLeftPress( void );
extern void CoordinatedStrike_onCtrlLeftPress( void );
#include "GameClient/Keyboard.h"
extern void CoordinatedStrike_toggleCountdown( void );
extern void SelectionXlat_askPrepareToStrike( void );
extern void CoordinatedStrike_standDown( void );
extern void SelectionXlat_askClearGroups( void );
extern void CoordinatedStrike_abort( void );
extern void RaptorLine_begin( void );
extern Bool RaptorLine_isPainting( void );
extern void RaptorLine_endNow( void );

//-------------------------------------------------------------------------------------------------
GameMessageDisposition MetaEventTranslator::translateGameMessage(const GameMessage *msg)
{
	GameMessageDisposition disp = KEEP_MESSAGE;
	GameMessage::Type t = msg->getType();

	servePendingDrops();
	VoiceControls_serve();		// the player's own voice words, heard by the helper since the last message

	// a right click calls off a strike group's target that is waiting for its click
	if( t == GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_DOWN && CoordinatedStrike_isDesignating() )
		CoordinatedStrike_cancelDesignating();

	// A left click while a Raptor line is being painted ends the painting there, and is nothing else:
	// neither the press nor its release reaches the game, so the Raptors get no other order from it.
	static Bool s_raptorClickSwallowed = FALSE;
	if( ( t == GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN || t == GameMessage::MSG_RAW_MOUSE_LEFT_DOUBLE_CLICK ) &&
			RaptorLine_isPainting() )
	{
		RaptorLine_endNow();
		s_raptorClickSwallowed = TRUE;
		return DESTROY_MESSAGE;
	}
	if( t == GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP && s_raptorClickSwallowed )
	{
		s_raptorClickSwallowed = FALSE;
		return DESTROY_MESSAGE;
	}

	// Alt + left click: the next strike group's target (the click behind this press places it)
	if( ( t == GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN || t == GameMessage::MSG_RAW_MOUSE_LEFT_DOUBLE_CLICK ) &&
			TheKeyboard != NULL && TheKeyboard->isAlt() && !TheKeyboard->isCtrl() && !TheKeyboard->isShift() )
		CoordinatedStrike_onAltLeftPress();

	// Ctrl + left click with nothing selected: the point the strike groups in the air circle
	if( ( t == GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN || t == GameMessage::MSG_RAW_MOUSE_LEFT_DOUBLE_CLICK ) &&
			TheKeyboard != NULL && TheKeyboard->isCtrl() && !TheKeyboard->isAlt() && !TheKeyboard->isShift() )
		CoordinatedStrike_onCtrlLeftPress();

	if (t == GameMessage::MSG_RAW_KEY_DOWN || t == GameMessage::MSG_RAW_KEY_UP)
	{
		MappableKeyType key = (MappableKeyType)msg->getArgument(0)->integer;
		Int keyState = msg->getArgument(1)->integer;

		if( TheInGameUI && TheInGameUI->pickSpectatorStatKey( key, keyState ) )
			return DESTROY_MESSAGE;

		// Ctrl+Shift+C, in a match: capture the nearest buildings with what is selected
		if( key == KEY_C && ( keyState & KEY_STATE_CONTROL ) && ( keyState & KEY_STATE_SHIFT ) &&
				!( keyState & KEY_STATE_ALT ) && TheGameLogic != NULL && TheGameLogic->isInGame() )
		{
			if( t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) )
				issueCaptureNearestBuildings();
			return DESTROY_MESSAGE;
		}

		// (G242) Ctrl+Shift+L, in a match or a replay: the shadows from the sun's picture or from the volumes, to compare
		// the two; kept in Options.ini.  The picture only.
		if( key == KEY_L && ( keyState & KEY_STATE_CONTROL ) && ( keyState & KEY_STATE_SHIFT ) &&
				!( keyState & KEY_STATE_ALT ) && TheGameLogic != NULL && TheGameLogic->isInGame() )
		{
			if( t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) )
			{
				TheWritableGlobalData->m_sunShadows = !TheGlobalData->m_sunShadows;
				OptionPreferences pref;
				pref[ AsciiString( "SunShadows" ) ] = AsciiString( TheGlobalData->m_sunShadows ? "yes" : "no" );
				pref.write();
				if( TheInGameUI )
					TheInGameUI->message( UnicodeString( TheGlobalData->m_sunShadows ? u"Shadows: NEW" : u"Shadows: OLD" ) );
			}
			return DESTROY_MESSAGE;
		}

		// C, alone, with loaded Chinooks selected: the combat drop goes where the mouse is the moment
		// the key goes down, with no click after it - the free fall, as "drop" (Ctrl+Alt+D) gives it.
		// With anything else selected C is what it was.
		if( key == KEY_C && t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) &&
				!( keyState & KEY_STATE_AUTOREPEAT ) &&
				!( keyState & ( KEY_STATE_CONTROL | KEY_STATE_SHIFT | KEY_STATE_ALT ) ) &&
				TheGameLogic != NULL && TheGameLogic->isInGame() && issueCombatDropAtCursor( TRUE ) )
		{
			HotKeyManager::strokeDown( key, FALSE );
			HotKeyManager::strokeToCommand( key );	// the release presses no button on C
			return DESTROY_MESSAGE;
		}

		// Alt going down, alone, with armed Raptors selected: a second to paint the line they fire along
		if( ( key == KEY_LALT || key == KEY_RALT ) && t == GameMessage::MSG_RAW_KEY_DOWN &&
				( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) &&
				!( keyState & ( KEY_STATE_CONTROL | KEY_STATE_SHIFT ) ) && TheGameLogic != NULL && TheGameLogic->isInGame() )
			RaptorLine_begin();

		// Ctrl+Shift+W: the selected infantry board the nearest transports with room (Ctrl+Alt+M, its
		// first key, never reached the game).  Ctrl+Alt+D: the selected Chinooks fly to the mouse and
		// their passengers free-fall there.
		const Bool mountKey = key == KEY_W && ( keyState & KEY_STATE_CONTROL ) && ( keyState & KEY_STATE_SHIFT ) && !( keyState & KEY_STATE_ALT );
		const Bool dropKey = key == KEY_D && ( keyState & KEY_STATE_CONTROL ) && ( keyState & KEY_STATE_ALT ) && !( keyState & KEY_STATE_SHIFT );
		if( ( mountKey || dropKey ) && TheGameLogic != NULL && TheGameLogic->isInGame() )
		{
			if( t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) )
			{
				if( mountKey )
					issueMountTransports();
				else
					issueCombatDropAtCursor( TRUE );
			}
			return DESTROY_MESSAGE;
		}

		// 2026-12-03: Alt+S saves the game at once into the quick save, Alt+L loads it (QuickSaves.h).  The
		// command map has nothing on either; S alone stays Stop.
		if( ( key == KEY_S || key == KEY_L ) && ( keyState & KEY_STATE_ALT ) && !( keyState & ( KEY_STATE_CONTROL | KEY_STATE_SHIFT ) )
				&& TheGameLogic != NULL && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
		{
			if( t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) )
			{
				QuickSaves_askKey( key == KEY_S );
				HotKeyManager::strokeDown( key, FALSE );
				HotKeyManager::strokeToCommand( key );
			}
			return DESTROY_MESSAGE;
		}

		// Coordinated Strikes: Alt+N names group N's target with the next click, when group N is
		// nothing but parked planes - on any other group Alt+N stays what it was; Ctrl+Shift+S
		// starts the countdown or calls it off; Ctrl+Shift+X forgets every target; Esc calls off
		// a target waiting for its click
		if( TheGameLogic != NULL && TheGameLogic->isInGame() )
		{
			static Int s_strikeKeyHeld = -1;		// a digit this took on its way down, so its release is taken too
			const Bool down = t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT );
			const Bool altOnly = ( keyState & KEY_STATE_ALT ) && !( keyState & ( KEY_STATE_CONTROL | KEY_STATE_SHIFT ) );
			const Bool ctrlShift = ( keyState & KEY_STATE_CONTROL ) && ( keyState & KEY_STATE_SHIFT ) && !( keyState & KEY_STATE_ALT );

			Int digit = -1;
			if( key >= KEY_1 && key <= KEY_9 )
				digit = 1 + ( key - KEY_1 );
			else if( key == KEY_0 )
				digit = 0;

			if( digit >= 0 )
			{
				if( down && altOnly && CoordinatedStrike_onAltNumber( digit ) )
				{
					s_strikeKeyHeld = key;
					HotKeyManager::strokeDown( key, FALSE );
					HotKeyManager::strokeToCommand( key );
					return DESTROY_MESSAGE;
				}
				if( s_strikeKeyHeld == key )
				{
					if( t == GameMessage::MSG_RAW_KEY_UP )
						s_strikeKeyHeld = -1;
					return DESTROY_MESSAGE;
				}
			}
			else if( key == KEY_SPACE && !( keyState & ( KEY_STATE_CONTROL | KEY_STATE_SHIFT | KEY_STATE_ALT ) ) )
			{
				// the space bar does nothing in a match: it is the push-to-talk key of the voice helper
				return DESTROY_MESSAGE;
			}
			else if( ctrlShift && ( key == KEY_S || key == KEY_X || key == KEY_P || key == KEY_K || key == KEY_Z ) )
			{
				if( down )
				{
					if( key == KEY_S )
						CoordinatedStrike_toggleCountdown();
					else if( key == KEY_P )
						SelectionXlat_askPrepareToStrike();
					else if( key == KEY_K )
						SelectionXlat_askClearGroups();		// "clear": every group number is emptied
					else if( key == KEY_Z )
						CoordinatedStrike_abort();				// "abort": the strike is off and its planes go home
					else
						CoordinatedStrike_standDown();
					HotKeyManager::strokeDown( key, FALSE );
					HotKeyManager::strokeToCommand( key );
				}
				return DESTROY_MESSAGE;
			}
			else if( key == KEY_ESC && down && CoordinatedStrike_isDesignating() )
			{
				CoordinatedStrike_cancelDesignating();
				return DESTROY_MESSAGE;
			}
		}

		// Shift+Tab: the general's promotion screen, open on one press and shut on the next
		if( key == KEY_TAB && ( keyState & KEY_STATE_SHIFT ) && !( keyState & ( KEY_STATE_CONTROL | KEY_STATE_ALT ) ) &&
				TheGameLogic != NULL && TheGameLogic->isInGame() && TheControlBar != NULL )
		{
			if( t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) )
			{
				TheControlBar->togglePurchaseScience();
				// (2026-12-04) Frosted Glass: the promotion is a big thing - the big buttons' sound
				GlassSound_playSlot( GLASS_SLOT_BIG_BUTTONS );
				HotKeyManager::strokeDown( key, FALSE );
				HotKeyManager::strokeToCommand( key );
			}
			return DESTROY_MESSAGE;
		}

		// a general's power on its own letter: buys it on the promotion screen, fires it at the pointer off it
		if( t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) &&
				!( keyState & ( KEY_STATE_CONTROL | KEY_STATE_SHIFT | KEY_STATE_ALT ) ) &&
				TheGameLogic != NULL && TheGameLogic->isInGame() && HotKeyManager::pressGeneralsPowerKey( key ) )
			return DESTROY_MESSAGE;

		// Shift+C with a producing building selected: cancel the newest in its queue.  Bare C stays
		// whatever the building's own bar makes of it.
		if( key == KEY_C && t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) &&
				!( keyState & KEY_STATE_AUTOREPEAT ) && ( keyState & KEY_STATE_SHIFT ) &&
				!( keyState & ( KEY_STATE_CONTROL | KEY_STATE_ALT ) ) &&
				TheGameLogic != NULL && TheGameLogic->isInGame() && cancelNewestProduction() )
		{
			HotKeyManager::strokeDown( key, FALSE );
			HotKeyManager::strokeToCommand( key );	// the release batch-presses no button on C
			return DESTROY_MESSAGE;
		}

		// for our purposes here, we don't care to distinguish between right and left keys,
		// so just fudge a little to simplify things.
		Int newModState = 0;

		if( keyState & KEY_STATE_CONTROL )
		{
			newModState |= CTRL;
		}

		if( keyState & KEY_STATE_SHIFT )
		{
			newModState |= SHIFT;
		}

		if( keyState & KEY_STATE_ALT )
		{
			newModState |= ALT;
		}

		//
		// A command bound to a key plus a modifier, with an UP transition, used to fire only when
		// the key came up while the modifier was still held.  Letting go of Ctrl first meant the
		// key's own release carried no Ctrl, the record no longer matched, and whatever the DOWN
		// had switched on stayed on.  Every key remembers the combinations it was pressed with, so
		// a modifier release can finish them off in whatever order the player let go.
		//
		const Bool isModifierKey = ( key == KEY_LCTRL || key == KEY_RCTRL ||
																 key == KEY_LSHIFT || key == KEY_RSHIFT ||
																 key == KEY_LALT || key == KEY_RALT );

		// one keystroke does one thing (HotKeyManager::strokeDown): a letter a showing button holds,
		// as the press found the bar, is the button's on its release, and no command fires on it
		Bool barKey = FALSE;
		if( !isModifierKey )
		{
			if( t == GameMessage::MSG_RAW_KEY_DOWN && ( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) )
				HotKeyManager::strokeDown( key, HotKeyManager::barHoldsKey( key, newModState ) );
			barKey = HotKeyManager::strokeToBar( key );
		}

		if( isModifierKey && ( keyState & KEY_STATE_UP ) )
		{
			for( Int keyIndex = 0; keyIndex < NUM_MAPPABLE_KEYS; ++keyIndex )
			{
				KeyDownInfo &keyDownInfo = m_keyDownInfos[ keyIndex ];
				if( !keyDownInfo.isKeyDown() )
					continue;

				for( Int modIndex = 0; modIndex < KeyDownInfo::MOD_STATE_COUNT; ++modIndex )
				{
					if( !keyDownInfo.hasModStateAtIndex( modIndex ) )
						continue;

					const Int heldModState = KeyDownInfo::modStateAtIndex( modIndex );
					if( ( newModState & heldModState ) == heldModState )
						continue;	// every modifier of that combination is still down

					keyDownInfo.clearModStateAtIndex( modIndex );

					for( const MetaMapRec *map = TheMetaMap->getFirstMetaMapRec(); map; map = map->m_next )
					{
						if( map->m_key != keyIndex || map->m_transition != UP )
							continue;

						const Int wantedModState = metaIgnoresShift( map ) ? ( heldModState & ~SHIFT ) : heldModState;
						if( map->m_modState != wantedModState )
							continue;

						// letting go of shift alone does not end what never needed shift
						if( metaIgnoresShift( map ) && ( ( newModState | SHIFT ) & heldModState ) == heldModState )
							continue;

						TheMessageStream->appendMessage( map->m_meta );
					}
				}
			}
		}

    for (const MetaMapRec *map = TheMetaMap->getFirstMetaMapRec(); map; map = map->m_next)
		{
			DEBUG_ASSERTCRASH(map->m_meta > GameMessage::MSG_BEGIN_META_MESSAGES &&
				map->m_meta < GameMessage::MSG_END_META_MESSAGES, ("hmm, expected only meta-msgs here"));
			
			//
			// if this command is *only* usable in the game, we will ignore it if the game client
			// has not yet incremented to frame 1 (keeps us from doing in-game commands during
			// a map load, which throws the input system into wack because there isn't a
			// client frame for the input event, and in the case of a command that pauses the
			// game, like the quit menu, the client frame will never get beyond 0 and we
			// lose the ability to process any input
			//
			if( map->m_usableIn == COMMANDUSABLE_GAME && TheGameClient->getFrame() < 1 )
				continue;

			// if the shell is active, and this command is not usable in shell, continue
			if (TheShell && TheShell->isShellActive() && !(map->m_usableIn & COMMANDUSABLE_SHELL) )
				continue;

			// if the shell is not active and this command is not usable in the game, continue			
			if (TheShell && !TheShell->isShellActive() && !(map->m_usableIn & COMMANDUSABLE_GAME) )
				continue;





			// check for the special case of mods-only-changed.  A record that ignores shift sees the
			// modifiers without it, so shift going down or up under Ctrl is no change at all to it.
			const Int modMask = metaIgnoresShift(map) ? ~SHIFT : ~0;
			const Int lastMods = m_lastModState & modMask;
			const Int newMods = newModState & modMask;
			if (
						map->m_key == MK_NONE &&
						newMods != lastMods &&
						(
							(map->m_transition == UP && map->m_modState == lastMods) ||
							(map->m_transition == DOWN && map->m_modState == newMods)
						)
					)
			{
				//DEBUG_LOG(("Frame %d: MetaEventTranslator::translateGameMessage() Mods-only change: %s\n", TheGameLogic->getFrame(), findGameMessageNameByType(map->m_meta)));
				/*GameMessage *metaMsg =*/ TheMessageStream->appendMessage(map->m_meta);
				disp = DESTROY_MESSAGE;
				// every record on this modifier fires, not the first one found: shift is both "add to
				// the selection" on the left button and "queue the order" on the right, and the two
				// are separate records that have to come on and go off together.
				continue;
			}

			// ok, now check for "normal" key transitions.
			Int cmpModState = metaIgnoresShift(map) ? (newModState & ~SHIFT) : newModState;
			if (
						!barKey &&
						map->m_key == key &&
						map->m_modState == cmpModState &&
						(
							(map->m_transition == UP && (keyState & KEY_STATE_UP)) ||
							(map->m_transition == DOWN && (keyState & KEY_STATE_DOWN)) //||
							//(map->m_transition == DOUBLEDOWN && (keyState & KEY_STATE_DOWN) && m_lastKeyDown == key)
						)
					)			
			{

				if( keyState & KEY_STATE_AUTOREPEAT )
				{
					// if it's an autorepeat of a "known" key, don't generate the meta-event, 
					// but DO eat the keystroke so no one else can mess with it
					//DEBUG_LOG(("Frame %d: MetaEventTranslator::translateGameMessage() auto-repeat: %s\n", TheGameLogic->getFrame(), findGameMessageNameByType(map->m_meta)));
				}
				else
				{

          // THIS IS A GREASY HACK... MESSAGE SHOULD BE HANDLED IN A TRANSLATOR, BUT DURING CINEMATICS THE TRANSLATOR IS DISABLED
          if( map->m_meta ==  GameMessage::MSG_META_TOGGLE_FAST_FORWARD_REPLAY)
		      {
				#if defined(_ALLOW_DEBUG_CHEATS_IN_RELEASE)//may be defined in GameCommon.h
			      if( TheGlobalData )
				#else
				  if( TheGlobalData && TheGameLogic->isInReplayGame())
				#endif
			      {
	            if ( TheWritableGlobalData )
                TheWritableGlobalData->m_TiVOFastMode = 1 - TheGlobalData->m_TiVOFastMode;

              if ( TheInGameUI )
  				      TheInGameUI->message( TheGlobalData->m_TiVOFastMode ? TheGameText->fetch("GUI:FF_ON") : TheGameText->fetch("GUI:FF_OFF") );
			      }  
			      disp = KEEP_MESSAGE; // cause for goodness sake, this key gets used a lot by non-replay hotkeys
			      break;
		      }  


					/*GameMessage *metaMsg =*/ TheMessageStream->appendMessage(map->m_meta);
					//DEBUG_LOG(("Frame %d: MetaEventTranslator::translateGameMessage() normal: %s\n", TheGameLogic->getFrame(), findGameMessageNameByType(map->m_meta)));
				}
				// the press is the command's: its release presses no button
				if( keyState & KEY_STATE_DOWN )
					HotKeyManager::strokeToCommand( key );
				disp = DESTROY_MESSAGE;
				break;
			}
		}

		// Home puts the camera back as well as CAMERA_RESET's own key (Numpad 5 in the shipped
		// CommandMap.ini, which keyboards without a numpad lack), unless the player gave Home to
		// something else.
		if( disp == KEEP_MESSAGE && key == MK_HOME && newModState == NONE &&
				( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) &&
				TheGameClient->getFrame() >= 1 && !( TheShell && TheShell->isShellActive() ) )
		{
			TheMessageStream->appendMessage( GameMessage::MSG_META_CAMERA_RESET );
			disp = DESTROY_MESSAGE;
		}

		// A replay's strip on the keyboard, unless CommandMap.ini gave the key to something else: P
		// pauses and resumes, minus and plus step through the speed buttons.  Nobody gives orders in
		// a replay, so the keys are free there.
		if( disp == KEEP_MESSAGE && newModState == NONE && TheGameLogic->isInReplayGame() &&
				( keyState & KEY_STATE_DOWN ) && !( keyState & KEY_STATE_AUTOREPEAT ) )
		{
			if( key == MK_P )
			{
				TheMessageStream->appendMessage( GameMessage::MSG_META_TOGGLE_PAUSE );
				disp = DESTROY_MESSAGE;
			}
			else if( key == MK_MINUS || key == MK_KPMINUS )
			{
				ReplayControlStepSpeed( -1 );
				disp = DESTROY_MESSAGE;
			}
			else if( key == MK_EQUAL || key == MK_KPPLUS )
			{
				ReplayControlStepSpeed( 1 );
				disp = DESTROY_MESSAGE;
			}
		}

		// remember, or forget, that this key is held with these modifiers
		if( !isModifierKey && newModState != NONE && key >= 0 && key < NUM_MAPPABLE_KEYS )
		{
			if( keyState & KEY_STATE_DOWN )
				m_keyDownInfos[ key ].setModState( newModState );
			else
				m_keyDownInfos[ key ].clearModState( newModState );
		}

		if (t == GameMessage::MSG_RAW_KEY_DOWN)
    {
			m_lastKeyDown = key;


#ifdef DUMP_ALL_KEYS_TO_LOG

		          WideChar Wkey = TheKeyboard->getPrintableKey(key, 0);
		          UnicodeString uKey;
		          uKey.set(&Wkey);
		          AsciiString aKey;
		          aKey.translate(uKey);
  	          DEBUG_LOG(("^%s ", aKey.str()));
#endif

    }



    m_lastModState = newModState;
	}


	if (t > GameMessage::MSG_RAW_MOUSE_BEGIN && t < GameMessage::MSG_RAW_MOUSE_END )
	{
		Int index = 0;
		switch (t)
		{
			case GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN:
			case GameMessage::MSG_RAW_MOUSE_MIDDLE_BUTTON_DOWN:
			case GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_DOWN:
			{
				// Fill out which the current mouse down position
				if (t == GameMessage::MSG_RAW_MOUSE_MIDDLE_BUTTON_DOWN)
					index = 1;
				else if (t == GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_DOWN)
					index = 2;
				// else index == 0
				m_mouseDownPosition[index] = msg->getArgument(0)->pixel;
				m_nextUpShouldCreateDoubleClick[index] = FALSE;
				
				break;
			}

			case GameMessage::MSG_RAW_MOUSE_LEFT_DOUBLE_CLICK:
			case GameMessage::MSG_RAW_MOUSE_MIDDLE_DOUBLE_CLICK:
			case GameMessage::MSG_RAW_MOUSE_RIGHT_DOUBLE_CLICK:
			{
				if (t == GameMessage::MSG_RAW_MOUSE_MIDDLE_DOUBLE_CLICK)
					index = 1;
				else if (t == GameMessage::MSG_RAW_MOUSE_RIGHT_DOUBLE_CLICK)
					index = 2;
				// else index == 0

				m_nextUpShouldCreateDoubleClick[index] = TRUE;
				break;
			}

			case GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP:
			case GameMessage::MSG_RAW_MOUSE_MIDDLE_BUTTON_UP:
			case GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_UP:
			{
				ICoord2D location = msg->getArgument(0)->pixel;

				// Fill out which the current mouse down position
				if (t == GameMessage::MSG_RAW_MOUSE_MIDDLE_BUTTON_UP)
					index = 1;
				else if (t == GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_UP)
					index = 2;
				// else index == 0

				GameMessage *newMessage = NULL;
				if (t == GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP) 
				{
					if (m_nextUpShouldCreateDoubleClick[index])
						newMessage = TheMessageStream->insertMessage(GameMessage::MSG_MOUSE_LEFT_DOUBLE_CLICK, const_cast<GameMessage*>(msg));
					else
						newMessage = TheMessageStream->insertMessage(GameMessage::MSG_MOUSE_LEFT_CLICK, const_cast<GameMessage*>(msg));
					m_nextUpShouldCreateDoubleClick[index] = FALSE;
				} 
				else if (t == GameMessage::MSG_RAW_MOUSE_MIDDLE_BUTTON_UP)
				{
					if (m_nextUpShouldCreateDoubleClick[index])
						newMessage = TheMessageStream->insertMessage(GameMessage::MSG_MOUSE_MIDDLE_DOUBLE_CLICK, const_cast<GameMessage*>(msg));
					else
						newMessage = TheMessageStream->insertMessage(GameMessage::MSG_MOUSE_MIDDLE_CLICK, const_cast<GameMessage*>(msg));
					m_nextUpShouldCreateDoubleClick[index] = FALSE;
				}
				else if (t == GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_UP) 
				{
					if (m_nextUpShouldCreateDoubleClick[index])
						newMessage = TheMessageStream->insertMessage(GameMessage::MSG_MOUSE_RIGHT_DOUBLE_CLICK, const_cast<GameMessage*>(msg));
					else
						newMessage = TheMessageStream->insertMessage(GameMessage::MSG_MOUSE_RIGHT_CLICK, const_cast<GameMessage*>(msg));
					m_nextUpShouldCreateDoubleClick[index] = FALSE;
				}

				IRegion2D pixelRegion;
				buildRegion( &m_mouseDownPosition[index], &location, &pixelRegion );
				if (abs(pixelRegion.hi.x - pixelRegion.lo.x) < TheMouse->m_dragTolerance &&
						abs(pixelRegion.hi.y - pixelRegion.lo.y) < TheMouse->m_dragTolerance)
				{
					pixelRegion.hi.x = pixelRegion.lo.x;
					pixelRegion.hi.y = pixelRegion.lo.y;
				}

				newMessage->appendPixelRegionArgument( pixelRegion );
				
				// append the modifier keys to the message.
				newMessage->appendIntegerArgument( msg->getArgument(1)->integer );
				break;
			}
		
		}

	}

	return disp;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
MetaMap::MetaMap() :
	m_metaMaps(NULL)
{
}

//-------------------------------------------------------------------------------------------------
MetaMap::~MetaMap()
{
	clear();
}

//-------------------------------------------------------------------------------------------------
void MetaMap::clear()
{
	while (m_metaMaps)
	{
		MetaMapRec *next = m_metaMaps->m_next;
		m_metaMaps->deleteInstance();
		m_metaMaps = next;
	}
}

//-------------------------------------------------------------------------------------------------
GameMessage::Type MetaMap::findGameMessageMetaType(const char* name)
{
	for (const LookupListRec* metaNames = GameMessageMetaTypeNames; metaNames->name; metaNames++)
		if (strcasecmp(metaNames->name, name) == 0)
			return (GameMessage::Type)metaNames->value;

	DEBUG_CRASH(("MetaTypeName %s not found -- did you remember to add it to GameMessageMetaTypeNames[] ?", name));
	return GameMessage::MSG_INVALID;
}

//-------------------------------------------------------------------------------------------------
MetaMapRec *MetaMap::getMetaMapRec(GameMessage::Type t)
{
	for (MetaMapRec *map = m_metaMaps; map; map = map->m_next)
	{
		if (map->m_meta == t)
			return map;
	}

	// not found.. create a new one.
	MetaMapRec *m = newInstance(MetaMapRec);
	m->m_meta = t;
	m->m_key = MK_NONE;
	m->m_transition = DOWN;
	m->m_modState = NONE;
	m->m_usableIn = COMMANDUSABLE_NONE;
	m->m_category = CATEGORY_MISC;
	m->m_description.clear();
	m->m_displayName.clear();
	m->m_next = m_metaMaps;
	m_metaMaps = m;

	return m;
}

//-------------------------------------------------------------------------------------------------
void MetaMap::keepArrowsForCamera()
{
	for( MetaMapRec *map = m_metaMaps; map; map = map->m_next )
	{
		const Bool arrow = map->m_key == MK_UP || map->m_key == MK_DOWN || map->m_key == MK_LEFT || map->m_key == MK_RIGHT;
		if( arrow && map->m_modState == NONE )
		{
			DEBUG_LOG(( "HOTKEYS: %s on a bare arrow, moved to Ctrl so the arrow scrolls\n", findGameMessageNameByType( map->m_meta ) ));
			map->m_modState = CTRL;
		}
	}
}

//-------------------------------------------------------------------------------------------------
UnicodeString MetaMap_formatChord( MappableKeyType key, MappableKeyModState mods, CommandUsableInType usable )
{
	if( usable == COMMANDUSABLE_NONE )
		return UnicodeString::TheEmptyString;

	UnicodeString text;
	if( ( mods & CTRL ) != 0 )
		text.concat( UnicodeString( u"Ctrl" ) );
	if( ( mods & ALT ) != 0 )
	{
		if( !text.isEmpty() )
			text.concat( UnicodeString( u" + " ) );
		text.concat( UnicodeString( u"Alt" ) );
	}
	if( ( mods & SHIFT ) != 0 )
	{
		if( !text.isEmpty() )
			text.concat( UnicodeString( u" + " ) );
		text.concat( UnicodeString( u"Shift" ) );
	}
	if( key != MK_NONE )
	{
		const char *token = NULL;
		for( const LookupListRec *rec = KeyNames; rec->name != NULL; ++rec )
		{
			if( rec->value == (Int)key )
			{
				token = rec->name;
				break;
			}
		}
		UnicodeString keyText;
		if( token != NULL && strncmp( token, "KEY_", 4 ) == 0 )
		{
			const char *rest = token + 4;
			if( strcmp( rest, "ESC" ) == 0 )
				keyText = UnicodeString( u"Esc" );
			else if( strcmp( rest, "SPACE" ) == 0 )
				keyText = UnicodeString( u"Space" );
			else if( strcmp( rest, "ENTER" ) == 0 )
				keyText = UnicodeString( u"Enter" );
			else if( strcmp( rest, "BACKSPACE" ) == 0 )
				keyText = UnicodeString( u"Backspace" );
			else if( strcmp( rest, "TAB" ) == 0 )
				keyText = UnicodeString( u"Tab" );
			else if( strcmp( rest, "PGUP" ) == 0 )
				keyText = UnicodeString( u"Page Up" );
			else if( strcmp( rest, "PGDN" ) == 0 )
				keyText = UnicodeString( u"Page Down" );
			else
				keyText.translate( AsciiString( rest ) );
		}
		else
			keyText = UnicodeString( u"Key" );
		if( !text.isEmpty() )
			text.concat( UnicodeString( u" + " ) );
		text.concat( keyText );
	}
	return text;
}

//-------------------------------------------------------------------------------------------------
UnicodeString MetaMap_chordLabel( GameMessage::Type meta )
{
	if( TheMetaMap == NULL )
		return UnicodeString( u"Ctrl" );
	for( const MetaMapRec *rec = TheMetaMap->getFirstMetaMapRec(); rec; rec = rec->m_next )
	{
		if( rec->m_meta == meta )
			return MetaMap_formatChord( rec->m_key, rec->m_modState, rec->m_usableIn );
	}
	return UnicodeString( u"Ctrl" );
}

//-------------------------------------------------------------------------------------------------
/*static */ void MetaMap::parseMetaMap(INI* ini)
{
	// read and ignore the meta-map name
	const char *c = ini->getNextToken();

	GameMessage::Type t = TheMetaMap->findGameMessageMetaType(c);
	if (t == GameMessage::MSG_INVALID)
		throw INI_INVALID_DATA;

	MetaMapRec *map = TheMetaMap->getMetaMapRec(t);
	if (map == NULL)
		throw INI_INVALID_DATA;

	ini->initFromINI(map, TheMetaMapFieldParseTable);
}

//-------------------------------------------------------------------------------------------------
/*static*/ void INI::parseMetaMapDefinition( INI* ini )
{
	MetaMap::parseMetaMap(ini);
}

