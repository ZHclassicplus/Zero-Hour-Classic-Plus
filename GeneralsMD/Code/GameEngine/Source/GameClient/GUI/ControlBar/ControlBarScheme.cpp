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

// FILE: ControlBarScheme.cpp /////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//                                                                          
//                       Electronic Arts Pacific.                          
//                                                                          
//                       Confidential Information                           
//                Copyright (C) 2002 - All Rights Reserved                  
//                                                                          
//-----------------------------------------------------------------------------
//
//	created:	Apr 2002
//
//	Filename: 	ControlBarScheme.cpp
//
//	author:		Chris Huybregts
//	
//	purpose:	Contains all the Command bar goodness in terms of how it looks
//						For instrucitons on how to use, please see it's .h file
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------------
// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
// USER INCLUDES //////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "GameClient/GlassPanel.h"
#include "Lib/Clock.h"
#include "Common/GameEngine.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"

#include "Common/Player.h"
#include "Common/PlayerTemplate.h"
#include "Common/Recorder.h"
#include "GameClient/ControlBarScheme.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameText.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Image.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/UiAnimClock.h"
#include "GameLogic/GameLogic.h"			// (G29) the bar colours' unattended test
#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

//-----------------------------------------------------------------------------
// DEFINES ////////////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
enum{
	COMMAND_BAR_SIZE_OFFSET = 0
};

const FieldParse ControlBarSchemeManager::m_controlBarSchemeFieldParseTable[] = 
{

	{ "ImagePart",						ControlBarSchemeManager::parseImagePart,			NULL, NULL },
	{ "AnimatingPart",				ControlBarSchemeManager::parseAnimatingPart,	NULL, NULL },
	{ "ScreenCreationRes",		INI::parseICoord2D,						NULL, offsetof( ControlBarScheme, m_ScreenCreationRes ) },
	{ "Side",									INI::parseAsciiString,				NULL, offsetof( ControlBarScheme, m_side ) },
	{ "QueueButtonImage",			INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_buttonQueueImage ) },
	{ "RightHUDImage",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_rightHUDImage ) },
	{ "BuildUpClockColor",		INI::parseColorInt,						NULL, offsetof( ControlBarScheme, m_buildUpClockColor ) },
	{ "ButtonBorderBuildColor",			INI::parseColorInt,						NULL, offsetof( ControlBarScheme, m_borderBuildColor ) },
	{ "CommandBarBorderColor",			INI::parseColorInt,						NULL, offsetof( ControlBarScheme, m_commandBarBorderColor ) },
	{ "ButtonBorderActionColor",		INI::parseColorInt,						NULL, offsetof( ControlBarScheme, m_borderActionColor ) },
	{ "ButtonBorderUpgradeColor",		INI::parseColorInt,						NULL, offsetof( ControlBarScheme, m_borderUpgradeColor ) },
	{ "ButtonBorderSystemColor",		INI::parseColorInt,						NULL, offsetof( ControlBarScheme, m_borderSystemColor ) },
	{ "OptionsButtonEnable",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_optionsButtonEnable ) },
	{ "OptionsButtonHightlited",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_optionsButtonHightlited ) },
	{ "OptionsButtonPushed",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_optionsButtonPushed ) },
	{ "OptionsButtonDisabled",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_optionsButtonDisabled ) },
	{ "IdleWorkerButtonEnable",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_idleWorkerButtonEnable ) },
	{ "IdleWorkerButtonHightlited",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_idleWorkerButtonHightlited ) },
	{ "IdleWorkerButtonPushed",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_idleWorkerButtonPushed ) },
	{ "IdleWorkerButtonDisabled",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_idleWorkerButtonDisabled ) },
	{ "BuddyButtonEnable",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_buddyButtonEnable ) },
	{ "BuddyButtonHightlited",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_buddyButtonHightlited ) },
	{ "BuddyButtonPushed",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_buddyButtonPushed ) },
	{ "BuddyButtonDisabled",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_buddyButtonDisabled) },
	{ "BeaconButtonEnable",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_beaconButtonEnable ) },
	{ "BeaconButtonHightlited",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_beaconButtonHightlited ) },
	{ "BeaconButtonPushed",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_beaconButtonPushed ) },
	{ "BeaconButtonDisabled",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_beaconButtonDisabled ) },
	{ "GenBarButtonIn",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_genBarButtonIn ) },
	{ "GenBarButtonOn",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_genBarButtonOn ) },
	{ "ToggleButtonUpIn",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_toggleButtonUpIn ) },
	{ "ToggleButtonUpOn",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_toggleButtonUpOn ) },
	{ "ToggleButtonUpPushed",		INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_toggleButtonUpPushed ) },
	{ "ToggleButtonDownIn",			INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_toggleButtonDownIn ) },
	{ "ToggleButtonDownOn", 		INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_toggleButtonDownOn ) },
	{ "ToggleButtonDownPushed",	INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_toggleButtonDownPushed ) },

	{ "GeneralButtonEnable",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_generalButtonEnable ) },
	{ "GeneralButtonHightlited",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_generalButtonHightlited ) },
	{ "GeneralButtonPushed",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_generalButtonPushed ) },
	{ "GeneralButtonDisabled",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_generalButtonDisabled ) },

	{ "UAttackButtonEnable",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_uAttackButtonEnable ) },
	{ "UAttackButtonHightlited",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_uAttackButtonHightlited ) },
	{ "UAttackButtonPushed",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_uAttackButtonPushed ) },

	{ "GenArrow",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_genArrow) },

	{ "MinMaxButtonEnable",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_minMaxButtonEnable ) },
	{ "MinMaxButtonHightlited",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_minMaxButtonHightlited ) },
	{ "MinMaxButtonPushed",				INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_minMaxButtonPushed ) },

	{ "MinMaxUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_minMaxUL ) },
	{ "MinMaxLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_minMaxLR ) },

	{ "GeneralUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_generalUL ) },
	{ "GeneralLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_generalLR ) },

	{ "UAttackUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_uAttackUL ) },
	{ "UAttackLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_uAttackLR ) },

	{ "OptionsUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_optionsUL ) },
	{ "OptionsLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_optionsLR ) },

	{ "WorkerUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_workerUL ) },
	{ "WorkerLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_workerLR ) },

	{ "ChatUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_chatUL ) },
	{ "ChatLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_chatLR ) },

	{ "BeaconUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_beaconUL ) },
	{ "BeaconLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_beaconLR ) },

	{ "PowerBarUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_powerBarUL ) },
	{ "PowerBarLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_powerBarLR ) },

	{ "MoneyUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_moneyUL ) },
	{ "MoneyLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_moneyLR ) },
	{ "MoneyFontSize",	INI::parseInt,					NULL, offsetof( ControlBarScheme, m_moneyFontSize ) },
	{ "MoneyThousands",	INI::parseBool,					NULL, offsetof( ControlBarScheme, m_moneyThousands ) },
	{ "MoneySignPainted",	INI::parseBool,				NULL, offsetof( ControlBarScheme, m_moneySignPainted ) },
	{ "RadarUL", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_radarUL ) },
	{ "RadarLR", 		INI::parseICoord2D,				NULL, offsetof( ControlBarScheme, m_radarLR ) },
	{ "SelectionLogoUL",	INI::parseICoord2D,			NULL, offsetof( ControlBarScheme, m_selectionLogoUL ) },
	{ "SelectionLogoLR",	INI::parseICoord2D,			NULL, offsetof( ControlBarScheme, m_selectionLogoLR ) },
	{ "SelectionShift",		INI::parseICoord2D,			NULL, offsetof( ControlBarScheme, m_selectionShift ) },
	{ "CommandGridShift",	INI::parseICoord2D,			NULL, offsetof( ControlBarScheme, m_commandGridShift ) },
	{ "PowerNumbersSmaller",	INI::parseInt,				NULL, offsetof( ControlBarScheme, m_powerNumbersSmaller ) },
	{ "GlassLook",				INI::parseAsciiString,	NULL, offsetof( ControlBarScheme, m_glassLook ) },
	{ "MoneyTabUL",				INI::parseICoord2D,			NULL, offsetof( ControlBarScheme, m_moneyTabUL ) },
	{ "MoneyTabLR",				INI::parseICoord2D,			NULL, offsetof( ControlBarScheme, m_moneyTabLR ) },
	{ "MoneyTabPlainLeft",	INI::parseInt,				NULL, offsetof( ControlBarScheme, m_moneyTabPlainLeft ) },
	{ "MoneyTabPlainRight",	INI::parseInt,				NULL, offsetof( ControlBarScheme, m_moneyTabPlainRight ) },

	{ "BlockRadarUL",			INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockUL[ ControlBarScheme::BLOCK_RADAR ] ) },
	{ "BlockRadarLR",			INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockLR[ ControlBarScheme::BLOCK_RADAR ] ) },
	{ "BlockProductionUL",	INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockUL[ ControlBarScheme::BLOCK_PRODUCTION ] ) },
	{ "BlockProductionLR",	INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockLR[ ControlBarScheme::BLOCK_PRODUCTION ] ) },
	{ "BlockMoneyUL",			INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockUL[ ControlBarScheme::BLOCK_MONEY ] ) },
	{ "BlockMoneyLR",			INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockLR[ ControlBarScheme::BLOCK_MONEY ] ) },
	{ "BlockUpgradesUL",		INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockUL[ ControlBarScheme::BLOCK_UPGRADES ] ) },
	{ "BlockUpgradesLR",		INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockLR[ ControlBarScheme::BLOCK_UPGRADES ] ) },
	{ "BlockGenPowerUL",		INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockUL[ ControlBarScheme::BLOCK_GEN_POWER ] ) },
	{ "BlockGenPowerLR",		INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockLR[ ControlBarScheme::BLOCK_GEN_POWER ] ) },
	{ "BlockObserverInfoUL",	INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockUL[ ControlBarScheme::BLOCK_OBSERVER_INFO ] ) },
	{ "BlockObserverInfoLR",	INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_blockLR[ ControlBarScheme::BLOCK_OBSERVER_INFO ] ) },

	{ "IdleInfantryButtonImage",	INI::parseAsciiString,	NULL, offsetof( ControlBarScheme, m_idleButtonImage[ ControlBarScheme::IDLE_INFANTRY ] ) },
	{ "IdleInfantryUL",				INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_idleUL[ ControlBarScheme::IDLE_INFANTRY ] ) },
	{ "IdleInfantryLR",				INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_idleLR[ ControlBarScheme::IDLE_INFANTRY ] ) },
	{ "IdleVehicleButtonImage",		INI::parseAsciiString,	NULL, offsetof( ControlBarScheme, m_idleButtonImage[ ControlBarScheme::IDLE_VEHICLE ] ) },
	{ "IdleVehicleUL",				INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_idleUL[ ControlBarScheme::IDLE_VEHICLE ] ) },
	{ "IdleVehicleLR",				INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_idleLR[ ControlBarScheme::IDLE_VEHICLE ] ) },
	{ "IdleAircraftButtonImage",	INI::parseAsciiString,	NULL, offsetof( ControlBarScheme, m_idleButtonImage[ ControlBarScheme::IDLE_AIRCRAFT ] ) },
	{ "IdleAircraftUL",				INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_idleUL[ ControlBarScheme::IDLE_AIRCRAFT ] ) },
	{ "IdleAircraftLR",				INI::parseICoord2D,	NULL, offsetof( ControlBarScheme, m_idleLR[ ControlBarScheme::IDLE_AIRCRAFT ] ) },
	{ "RadarFrameImage",			INI::parseAsciiString,	NULL, offsetof( ControlBarScheme, m_radarFrameName ) },
	{ "PowerTrayImage",				INI::parseAsciiString,	NULL, offsetof( ControlBarScheme, m_powerTrayName ) },
	{ "TooltipImage",					INI::parseAsciiString,	NULL, offsetof( ControlBarScheme, m_tooltipName ) },

	{ "CommandMarkerImage",		INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_commandMarkerImage) },
	{ "ExpBarForegroundImage",		INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_expBarForeground) },
	{ "PowerPurchaseImage",			INI::parseMappedImage,				NULL, offsetof( ControlBarScheme, m_powerPurchaseImage) },
	{ "PowerPurchaseCloseButtonEnable",			INI::parseMappedImage,	NULL, offsetof( ControlBarScheme, m_powerPurchaseCloseButtonEnable ) },
	{ "PowerPurchaseCloseButtonHightlited",	INI::parseMappedImage,	NULL, offsetof( ControlBarScheme, m_powerPurchaseCloseButtonHightlited ) },
	{ "PowerPurchaseCloseButtonPushed",			INI::parseMappedImage,	NULL, offsetof( ControlBarScheme, m_powerPurchaseCloseButtonPushed ) },
	{ "PowerPurchaseCloseButtonDisabled",		INI::parseMappedImage,	NULL, offsetof( ControlBarScheme, m_powerPurchaseCloseButtonDisabled ) },

	{ NULL,										NULL,													NULL, 0 }  // keep this last

};

// used to parse the anim types that each animation part of a scheme can have
static const LookupListRec AnimTypeNames[] = 
{
	{ "SLIDE_RIGHT", ControlBarSchemeAnimation::CB_ANIM_SLIDE_RIGHT },
	{ NULL, 0	}
};

static void animSlideRight( ControlBarSchemeAnimation *anim );

//-----------------------------------------------------------------------------
// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
ControlBarSchemeImage::ControlBarSchemeImage( void )
{
	m_name.clear();
	m_position.x = m_position.y = 0;
	m_size.x = m_size.y = 0;
	m_image = NULL;
	m_layer = 0;
}

ControlBarSchemeImage::~ControlBarSchemeImage( void )
{
	m_image = NULL;
}

ControlBarSchemeAnimation::ControlBarSchemeAnimation( void )
{
	// Added by Sadullah Nader
	// Initializations missing and needed
	
	m_animDuration = 0;
	m_finalPos.x = m_finalPos.y = 0;

	// End Add
	m_name.clear();
	m_animType = 0;
	m_animImage = NULL;
	m_startPos.x = m_startPos.y = 0;
	m_currentFrame = 0;
}

ControlBarSchemeAnimation::~ControlBarSchemeAnimation( void )
{
	m_animImage = NULL;
}


void ControlBarScheme::reset(void)
{
	for (Int i = 0; i < MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS; i++)
	{
		ControlBarSchemeImageList::iterator it = m_layer[i].begin();

		while (it != m_layer[i].end())
		{
			ControlBarSchemeImage *im = *it;
			if( im )
				delete im;
			im = NULL;
			it ++;	
		}
		m_layer[i].clear();
	
	}


	ControlBarSchemeAnimationList::iterator it = m_animations.begin();

	while (it != m_animations.end())
	{
		ControlBarSchemeAnimation *anim = *it;
		if( anim )
		{
			anim->m_animImage = NULL;
			delete(anim);
		}
		anim = NULL;
		it ++;	
	}
	m_animations.clear();

	m_name.clear();
	m_ScreenCreationRes.x = m_ScreenCreationRes.y = 0;
	m_side.clear();
	m_buttonQueueImage = NULL;
	m_rightHUDImage = NULL;
		m_optionsButtonEnable = NULL;
	m_optionsButtonHightlited = NULL;
	m_optionsButtonPushed = NULL;
	m_optionsButtonDisabled = NULL;

	m_idleWorkerButtonEnable = NULL;
	m_idleWorkerButtonHightlited = NULL;
	m_idleWorkerButtonPushed = NULL;
	m_idleWorkerButtonDisabled = NULL;

	m_buddyButtonEnable = NULL;
	m_buddyButtonHightlited = NULL;
	m_buddyButtonPushed = NULL;
	m_buddyButtonDisabled = NULL;

	m_beaconButtonEnable = NULL;
	m_beaconButtonHightlited = NULL;
	m_beaconButtonPushed = NULL;
	m_beaconButtonDisabled = NULL;

	m_genBarButtonIn = NULL;
	m_genBarButtonOn = NULL;

	m_toggleButtonUpIn = NULL;
	m_toggleButtonUpOn = NULL;
	m_toggleButtonUpPushed = NULL;
	m_toggleButtonDownIn = NULL;
	m_toggleButtonDownOn = NULL;
	m_toggleButtonDownPushed = NULL;

	m_commandMarkerImage = NULL;
	m_expBarForeground = NULL;
	m_powerPurchaseImage = NULL;
	m_powerPurchaseCloseButtonEnable = NULL;
	m_powerPurchaseCloseButtonHightlited = NULL;
	m_powerPurchaseCloseButtonPushed = NULL;
	m_powerPurchaseCloseButtonDisabled = NULL;

}

ControlBarScheme::~ControlBarScheme(void)
{
	reset();
}

ControlBarScheme::ControlBarScheme(void)
{

	m_animations.clear();
	for (Int i = 0; i < MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS; i++)
		m_layer[i].clear();
	m_name.clear();
	m_ScreenCreationRes.x = m_ScreenCreationRes.y = 0;
	m_side.clear();
	m_controlBarPro = FALSE;
	m_buttonQueueImage = NULL;
	m_rightHUDImage = NULL;
	m_buildUpClockColor = GameMakeColor(0,0,0,100);
	m_borderBuildColor = GAME_COLOR_UNDEFINED;
	m_borderActionColor = GAME_COLOR_UNDEFINED;
	m_borderUpgradeColor = GAME_COLOR_UNDEFINED;
	m_borderSystemColor = GAME_COLOR_UNDEFINED;
	//m_buttonQueueImage = TheMappedImageCollection("")
	m_optionsButtonEnable = NULL;
	m_optionsButtonHightlited = NULL;
	m_optionsButtonPushed = NULL;
	m_optionsButtonDisabled = NULL;
	
	// Added By Sadullah Nader
	// Initializations needed 
	
	m_commandBarBorderColor = 0;
	
	//
	m_idleWorkerButtonEnable = NULL;
	m_idleWorkerButtonHightlited = NULL;
	m_idleWorkerButtonPushed = NULL;
	m_idleWorkerButtonDisabled = NULL;

	m_buddyButtonEnable = NULL;
	m_buddyButtonHightlited = NULL;
	m_buddyButtonPushed = NULL;
	m_buddyButtonDisabled= NULL;

	m_beaconButtonEnable = NULL;
	m_beaconButtonHightlited = NULL;
	m_beaconButtonPushed = NULL;
	m_beaconButtonDisabled= NULL;

	m_genBarButtonIn = NULL;
	m_genBarButtonOn = NULL;

	m_toggleButtonUpIn = NULL;
	m_toggleButtonUpOn = NULL;
	m_toggleButtonUpPushed = NULL;
	m_toggleButtonDownIn = NULL;
	m_toggleButtonDownOn = NULL;
	m_toggleButtonDownPushed = NULL;

	m_commandMarkerImage = NULL;
	m_expBarForeground = NULL;

	m_powerPurchaseImage = NULL;
	m_powerPurchaseCloseButtonEnable = NULL;
	m_powerPurchaseCloseButtonHightlited = NULL;
	m_powerPurchaseCloseButtonPushed = NULL;
	m_powerPurchaseCloseButtonDisabled = NULL;

	m_generalButtonEnable = NULL;
	m_generalButtonHightlited = NULL;
	m_generalButtonPushed = NULL;
	m_generalButtonDisabled = NULL;

	m_uAttackButtonEnable = NULL;
	m_uAttackButtonHightlited = NULL;
	m_uAttackButtonPushed = NULL;
	
	m_genArrow = NULL;

	m_minMaxButtonEnable = NULL;
	m_minMaxButtonHightlited = NULL;
	m_minMaxButtonPushed = NULL;
	
	m_minMaxUL.x = 0;
	m_minMaxLR.x = 0;

	m_generalUL.x = 0;
	m_generalLR.x = 0;

	m_uAttackUL.x = 0;
	m_uAttackLR.x = 0;

	m_optionsUL.x = 0;
	m_optionsLR.x = 0;

	m_workerUL.x = 0;
	m_workerLR.x = 0;

	m_chatUL.x = 0;
	m_chatLR.x = 0;

	m_beaconUL.x = 0;
	m_beaconLR.x = 0;

	m_powerBarUL.x = 0;
	m_powerBarLR.x = 0;

	m_minMaxUL.y = 0;
	m_minMaxLR.y = 0;

	m_generalUL.y = 0;
	m_generalLR.y = 0;

	m_uAttackUL.y = 0;
	m_uAttackLR.y = 0;

	m_optionsUL.y = 0;
	m_optionsLR.y = 0;

	m_workerUL.y = 0;
	m_workerLR.y = 0;

	m_chatUL.y = 0;
	m_chatLR.y = 0;

	m_beaconUL.y = 0;
	m_beaconLR.y = 0;

	m_powerBarUL.y = 0;
	m_powerBarLR.y = 0;
	
	m_moneyUL.x = 0;
	m_moneyUL.y = 0;
	
	m_moneyLR.x = 0;
	m_moneyLR.y = 0;
	m_moneyFontSize = 0;
	m_moneyThousands = FALSE;
	m_moneySignPainted = FALSE;
	m_radarUL.x = m_radarUL.y = 0;
	m_radarLR.x = m_radarLR.y = 0;
	m_selectionLogoUL.x = m_selectionLogoUL.y = 0;
	m_selectionLogoLR.x = m_selectionLogoLR.y = 0;
	m_selectionShift.x = m_selectionShift.y = 0;
	m_commandGridShift.x = m_commandGridShift.y = 0;
	m_powerNumbersSmaller = 0;
	m_glassLook.clear();
	m_moneyTabUL.x = m_moneyTabUL.y = 0;
	m_moneyTabLR.x = m_moneyTabLR.y = 0;
	m_moneyTabPlainLeft = m_moneyTabPlainRight = 0;

	for( Int i = 0; i < BLOCK_COUNT; i++ )
	{
		m_blockUL[ i ].x = m_blockUL[ i ].y = 0;
		m_blockLR[ i ].x = m_blockLR[ i ].y = 0;
	}
	for( Int i = 0; i < IDLE_COUNT; i++ )
	{
		m_idleUL[ i ].x = m_idleUL[ i ].y = 0;
		m_idleLR[ i ].x = m_idleLR[ i ].y = 0;
	}
	for( Int i = 0; i < FRAME_PIECE_COUNT; i++ )
		m_radarFrame[ i ] = NULL;
	for( Int i = 0; i < TRAY_PIECE_COUNT; i++ )
		m_powerTray[ i ] = NULL;
	m_tooltip = ControlBarTooltipImages();
}


// The scheme's layout is scaled by the display over this resolution, so a zero here divides by zero.
void ControlBarScheme::validate(void) const
{
	if (m_ScreenCreationRes.x <= 0 || m_ScreenCreationRes.y <= 0)
	{
		DEBUG_CRASH(("ControlBarScheme '%s' has an invalid screen creation resolution (%d, %d)",
			m_name.str(), m_ScreenCreationRes.x, m_ScreenCreationRes.y));
		throw INI_INVALID_DATA;
	}
}

//
// Put one of the windows the scheme owns at its UL/LR, in the .wnd loader's own stretched space.
//
static void placeSchemeWindow( GameWindow *win, const ICoord2D& ul, const ICoord2D& lr,
															 const Coord2D& resMultiplier )
{
	Int parX = 0, parY = 0;
	GameWindow *parent = win->winGetParent();
	if( parent )
		parent->winGetScreenPosition( &parX, &parY );
	const Int x = ul.x * resMultiplier.x - parX;
	const Int y = ul.y * resMultiplier.y - parY;
	win->winSetPosition( x, y );
	win->winSetSize( ( lr.x - ul.x ) * resMultiplier.x + COMMAND_BAR_SIZE_OFFSET,
									 ( lr.y - ul.y ) * resMultiplier.y + COMMAND_BAR_SIZE_OFFSET );
}

/// <prefix><middle><suffix> for each suffix from the mapped images; every one NULL when the scheme names no prefix
static void findPieces( const AsciiString& prefix, const char *middle, const char *const *suffixes, Int count, const Image **out )
{
	for( Int i = 0; i < count; i++ )
	{
		out[ i ] = NULL;
		if( prefix.isEmpty() )
			continue;
		AsciiString name = prefix;
		name.concat( middle );
		name.concat( suffixes[ i ] );
		out[ i ] = TheMappedImageCollection->findImageByName( name );
	}
}

static const char *const theFrameSuffixes[ ControlBarScheme::FRAME_PIECE_COUNT ] = { "TL", "T", "TR", "L", "C", "R", "BL", "B", "BR" };

void ControlBarTooltipImages::find( const AsciiString& prefix )
{
	// the generator's TIP_ICONS, in ICON_* order
	static const char *const iconSuffixes[ ICON_COUNT ] =
		{ "Money", "Time", "Health", "Armor", "Damage", "Rate", "Range", "Speed", "Power" };
	findPieces( prefix, "Tip", theFrameSuffixes, ControlBarScheme::FRAME_PIECE_COUNT, card );
	findPieces( prefix, "TipHead", theFrameSuffixes, 3, head );
	findPieces( prefix, "CursorTip", theFrameSuffixes, ControlBarScheme::FRAME_PIECE_COUNT, cursor );
	findPieces( prefix, "TipIcon", iconSuffixes, ICON_COUNT, icon );
	static const char *const tabSuffix[ 1 ] = { "TabPanel" };
	findPieces( prefix, "", tabSuffix, 1, &tabPanel );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G21) One column of the command bar's small buttons, as the scheme places them (UL, LR; one the scheme
	* leaves out has LR at or left of UL), each shown or kept off the bar by the player.  The shown ones close up round the
	* column's middle, the scheme's own step apart, and the column goes up by `lift` of
	* the scheme's units.  A scheme that has them in a row is closed up along the row
	* (no lift), and a column with all its buttons shown and nothing to lift is left exactly as the scheme has it. */
//-------------------------------------------------------------------------------------------------
static void layoutSmallColumn( ICoord2D *ul[], ICoord2D *lr[], const Bool shown[], Int count, Int lift )
{
	Int order[ 8 ];
	Int placed = 0;
	for( Int i = 0; i < count && placed < 8; i++ )
		if( lr[ i ]->x > ul[ i ]->x )
			order[ placed++ ] = i;
	if( placed == 0 )
		return;
	Int shownCount = 0;
	for( Int i = 0; i < placed; i++ )
		if( shown[ order[ i ] ] )
			shownCount++;
	// down a column, or along a row: whichever way the scheme spreads them further
	Int loX = ul[ order[ 0 ] ]->x, hiX = loX, loY = ul[ order[ 0 ] ]->y, hiY = loY;
	for( Int i = 1; i < placed; i++ )
	{
		loX = MIN( loX, ul[ order[ i ] ]->x );
		hiX = MAX( hiX, ul[ order[ i ] ]->x );
		loY = MIN( loY, ul[ order[ i ] ]->y );
		hiY = MAX( hiY, ul[ order[ i ] ]->y );
	}
	const Bool down = hiY - loY >= hiX - loX;
	if( !down )
		lift = 0;
	if( shownCount == placed && lift == 0 )
		return;
	#define SMALL_ALONG( c ) ( down ? ( c )->y : ( c )->x )
	// top to bottom (left to right) as the scheme has them
	for( Int a = 1; a < placed; a++ )
		for( Int b = a; b > 0 && SMALL_ALONG( ul[ order[ b ] ] ) < SMALL_ALONG( ul[ order[ b - 1 ] ] ); b-- )
		{
			const Int swap = order[ b ];
			order[ b ] = order[ b - 1 ];
			order[ b - 1 ] = swap;
		}
	const Real first = (Real)SMALL_ALONG( ul[ order[ 0 ] ] ), last = (Real)SMALL_ALONG( ul[ order[ placed - 1 ] ] );
	const Real step = placed > 1 ? ( last - first ) / (Real)( placed - 1 ) : 0.0f;
	const Real middle = ( first + last ) * 0.5f - (Real)lift;
	Int at = 0;
	for( Int i = 0; i < placed; i++ )
	{
		const Int each = order[ i ];
		if( !shown[ each ] )
			continue;
		const Real place = middle + ( (Real)at - (Real)( shownCount - 1 ) * 0.5f ) * step;
		const Int moved = REAL_TO_INT_FLOOR( place + 0.5f ) - SMALL_ALONG( ul[ each ] );
		if( down )
		{
			ul[ each ]->y += moved;
			lr[ each ]->y += moved;
		}
		else
		{
			ul[ each ]->x += moved;
			lr[ each ]->x += moved;
		}
		at++;
	}
	#undef SMALL_ALONG
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G22) A column's room upward: its top button up to `panelTop`, the top edge of the panel it stands in,
	* in the scheme's units; none for a row, or where the scheme has no panel.  (G22b) The top button is the topmost one
	* shown where layoutSmallColumn puts it with no lift - the shown ones closed up round the column's middle - so a column
	* with buttons kept off the bar still reaches the edge at the top of its slide. */
//-------------------------------------------------------------------------------------------------
static Int smallColumnRoom( ICoord2D *ul[], ICoord2D *lr[], const Bool shown[], Int count, Int panelTop )
{
	Int placed = 0, shownCount = 0, loX = 0, hiX = 0, loY = 0, hiY = 0;
	for( Int i = 0; i < count; i++ )
	{
		if( lr[ i ]->x <= ul[ i ]->x )
			continue;
		if( placed == 0 )
		{
			loX = hiX = ul[ i ]->x;
			loY = hiY = ul[ i ]->y;
		}
		loX = MIN( loX, ul[ i ]->x );
		hiX = MAX( hiX, ul[ i ]->x );
		loY = MIN( loY, ul[ i ]->y );
		hiY = MAX( hiY, ul[ i ]->y );
		placed++;
		if( shown[ i ] )
			shownCount++;
	}
	if( placed == 0 || shownCount == 0 || panelTop < 0 || hiY - loY < hiX - loX )
		return 0;
	// as layoutSmallColumn closes them up: the scheme's own step apart round the middle of its first and last
	const Real step = placed > 1 ? (Real)( hiY - loY ) / (Real)( placed - 1 ) : 0.0f;
	const Real middle = ( loY + hiY ) * 0.5f;
	const Int top = shownCount == placed ? loY : REAL_TO_INT_FLOOR( middle - (Real)( shownCount - 1 ) * 0.5f * step + 0.5f );
	return MAX( 0, top - panelTop );
}

void ControlBarScheme::init(void)
{
	// before anything below lays the bar out: layoutPanels fits the radar's frame from these
	static const char *const traySuffixes[ TRAY_PIECE_COUNT ] =
		{ "Cell", "EdgeTop", "EdgeLeft", "EdgeBottom", "CornerTopLeft", "CornerBottomLeft", "Step" };
	findPieces( m_radarFrameName, "", theFrameSuffixes, FRAME_PIECE_COUNT, m_radarFrame );
	findPieces( m_powerTrayName, "", traySuffixes, TRAY_PIECE_COUNT, m_powerTray );
	m_tooltip.find( m_tooltipName );

	// (2026-12-01) each piece of the bar takes its buttons and their places from its own style's
	// scheme (ControlBarSchemeManager::pieceScheme); with Reforged's own picked all three are this one
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	const ControlBarScheme *mm = manager ? manager->pieceScheme( this, HUD_ELEMENT_MINIMAP ) : this;
	const ControlBarScheme *cmd = manager ? manager->pieceScheme( this, HUD_ELEMENT_COMMAND_BAR ) : this;
	const ControlBarScheme *sel = manager ? manager->pieceScheme( this, HUD_ELEMENT_SELECTION_BAR ) : this;
	if( !mm ) mm = this;
	if( !cmd ) cmd = this;
	if( !sel ) sel = this;

	if(TheControlBar)
	{
		TheControlBar->switchControlBarStage(CONTROL_BAR_STAGE_DEFAULT);
		TheControlBar->updateBuildQueueDisabledImages( m_buttonQueueImage );
		TheControlBar->updateRightHUDImage(sel->m_rightHUDImage ? sel->m_rightHUDImage : m_rightHUDImage);
		TheControlBar->updateBuildUpClockColor( m_buildUpClockColor );
		// (2026-12-04) a glass command bar has no coloured lines round its cameos: its own scheme's colours
		const ControlBarScheme *edges = cmd->m_glassLook.isNotEmpty() ? cmd : this;
		TheControlBar->updateCommanBarBorderColors( edges->m_borderBuildColor, edges->m_borderActionColor, edges->m_borderUpgradeColor, edges->m_borderSystemColor );
		TheControlBar->updateBorderColor( edges->m_commandBarBorderColor );
		//TheControlBar->updateCommandMarkerImage(m_commandMarkerImage);
		TheControlBar->updateSlotExitImage(m_commandMarkerImage);
		TheControlBar->updateUpDownImages(sel->m_toggleButtonUpIn, sel->m_toggleButtonUpOn, sel->m_toggleButtonUpPushed, sel->m_toggleButtonDownIn, sel->m_toggleButtonDownOn, sel->m_toggleButtonDownPushed, sel->m_generalButtonEnable, sel->m_generalButtonHightlited);
		TheControlBar->setArrowImage( sel->m_genArrow);
	}
	GameWindow *win = NULL;

	Coord2D resMultiplier;
	resMultiplier.x = TheDisplay->getWidth()/INT_TO_REAL(m_ScreenCreationRes.x) ;
	resMultiplier.y = TheDisplay->getHeight()/INT_TO_REAL(m_ScreenCreationRes.y);
	// ...each at its own authoring size
	Coord2D mmMul, cmdMul, selMul;
	mmMul.x = TheDisplay->getWidth() / INT_TO_REAL( mm->m_ScreenCreationRes.x );
	mmMul.y = TheDisplay->getHeight() / INT_TO_REAL( mm->m_ScreenCreationRes.y );
	cmdMul.x = TheDisplay->getWidth() / INT_TO_REAL( cmd->m_ScreenCreationRes.x );
	cmdMul.y = TheDisplay->getHeight() / INT_TO_REAL( cmd->m_ScreenCreationRes.y );
	selMul.x = TheDisplay->getWidth() / INT_TO_REAL( sel->m_ScreenCreationRes.x );
	selMul.y = TheDisplay->getHeight() / INT_TO_REAL( sel->m_ScreenCreationRes.y );

	//
	// (2026-12-11 G21) the small buttons' two columns: the left one (options, idle worker, beacon, chat) and the right
	// one (the Rewind button, which places itself each frame one step over the topmost idle button, and the three idle
	// buttons).  A button the player keeps off the bar leaves no gap: the others close up round the column's middle.  On
	// Frosted Glass both columns stand a little higher, nearer the
	// middle of the panel's height than its foot, level with each other;
	// (G22) and each column stands at the height the player gives it in HUD Edit Mode's Small buttons menu.
	//
	ICoord2D optionsUL = cmd->m_optionsUL, optionsLR = cmd->m_optionsLR, workerUL = cmd->m_workerUL, workerLR = cmd->m_workerLR;
	ICoord2D beaconUL = cmd->m_beaconUL, beaconLR = cmd->m_beaconLR, chatUL = cmd->m_chatUL, chatLR = cmd->m_chatLR;
	ICoord2D idleUL[ IDLE_COUNT ], idleLR[ IDLE_COUNT ];
	for( Int i = 0; i < IDLE_COUNT; i++ )
	{
		idleUL[ i ] = cmd->m_idleUL[ i ];
		idleLR[ i ] = cmd->m_idleLR[ i ];
	}
	ICoord2D rewindUL, rewindLR;		// the Rewind button's slot in the right column, where idleStep > 0
	rewindUL.x = rewindUL.y = rewindLR.x = rewindLR.y = 0;
	Int idleStep = 0;
	{
		ICoord2D *leftUL[ 4 ] = { &optionsUL, &workerUL, &beaconUL, &chatUL };
		ICoord2D *leftLR[ 4 ] = { &optionsLR, &workerLR, &beaconLR, &chatLR };
		const Bool leftShown[ 4 ] = { !HudSmall_hidden( HUD_SMALL_OPTIONS ), !HudSmall_hidden( HUD_SMALL_IDLE_WORKER ),
																	!HudSmall_hidden( HUD_SMALL_BEACON ), !HudSmall_hidden( HUD_SMALL_CHAT ) };
		// the Rewind button's place in its column: a step over the first idle button, the idle buttons' own step
		rewindUL = idleUL[ 0 ];
		rewindLR = idleLR[ 0 ];
		if( IDLE_COUNT > 1 && idleLR[ 0 ].x > idleUL[ 0 ].x && idleLR[ IDLE_COUNT - 1 ].x > idleUL[ IDLE_COUNT - 1 ].x )
			idleStep = ( idleUL[ IDLE_COUNT - 1 ].y - idleUL[ 0 ].y ) / ( IDLE_COUNT - 1 );
		rewindUL.y -= idleStep;
		rewindLR.y -= idleStep;
		ICoord2D *rightUL[ 1 + IDLE_COUNT ] = { &rewindUL, &idleUL[ 0 ], &idleUL[ 1 ], &idleUL[ 2 ] };
		ICoord2D *rightLR[ 1 + IDLE_COUNT ] = { &rewindLR, &idleLR[ 0 ], &idleLR[ 1 ], &idleLR[ 2 ] };
		const Bool rightShown[ 1 + IDLE_COUNT ] = { !HudSmall_hidden( HUD_SMALL_REWIND ), !HudSmall_hidden( HUD_SMALL_IDLE_INFANTRY ),
																								!HudSmall_hidden( HUD_SMALL_IDLE_VEHICLE ), !HudSmall_hidden( HUD_SMALL_IDLE_AIRCRAFT ) };
		// (G22) each column's height, the player's (HUD Edit Mode's Small buttons menu): from where the scheme puts it up to its
		// top button at the panel's own top edge; in 2160ths of the screen's height, Frosted Glass's own G21's 32
		const ControlBarScheme *panel = cmd;
		const Int panelTop = panel->m_blockLR[ BLOCK_PRODUCTION ].x > panel->m_blockUL[ BLOCK_PRODUCTION ].x
			? panel->m_blockUL[ BLOCK_PRODUCTION ].y : -1;
		const Real perUnit = cmd->m_ScreenCreationRes.y > 0 ? (Real)cmd->m_ScreenCreationRes.y / 2160.0f : 1.0f;		// the scheme's units a 2160th
		Int room[ HUD_SMALL_SIDES ];
		room[ HUD_SMALL_SIDE_LEFT ] = smallColumnRoom( leftUL, leftLR, leftShown, 4, panelTop );
		room[ HUD_SMALL_SIDE_RIGHT ] = idleStep > 0 ? smallColumnRoom( rightUL, rightLR, rightShown, 1 + IDLE_COUNT, panelTop ) : 0;
		HudSmall_setHeightRange( REAL_TO_INT_FLOOR( room[ HUD_SMALL_SIDE_RIGHT ] / perUnit + 0.001f ),
														 REAL_TO_INT_FLOOR( room[ HUD_SMALL_SIDE_LEFT ] / perUnit + 0.001f ),
														 cmd->m_glassLook.isNotEmpty() ? HUD_SMALL_HEIGHT_GLASS : 0 );
		Int lift[ HUD_SMALL_SIDES ];
		for( Int side = 0; side < HUD_SMALL_SIDES; side++ )
			lift[ side ] = MIN( room[ side ], REAL_TO_INT_FLOOR( HudSmall_height( side ) * perUnit + 0.5f ) );
		layoutSmallColumn( leftUL, leftLR, leftShown, 4, lift[ HUD_SMALL_SIDE_LEFT ] );
		if( idleStep > 0 )
			layoutSmallColumn( rightUL, rightLR, rightShown, 1 + IDLE_COUNT, lift[ HUD_SMALL_SIDE_RIGHT ] );
	}

	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:PopupCommunicator" ) );
	if(win)	
	{
//		DEBUG_ASSERTCRASH(m_buddyButtonEnable,     ("No enable button image for communicator in scheme %s!\n", m_name.str()));
//		DEBUG_ASSERTCRASH(m_buddyButtonHightlited, ("No hilite button image for communicator in scheme %s!\n", m_name.str()));
//		DEBUG_ASSERTCRASH(m_buddyButtonPushed,     ("No pushed button image for communicator in scheme %s!\n", m_name.str()));
		GadgetButtonSetEnabledImage(win, cmd->m_buddyButtonEnable);
		GadgetButtonSetHiliteImage(win, cmd->m_buddyButtonHightlited);
		GadgetButtonSetHiliteSelectedImage(win, cmd->m_buddyButtonPushed);
		GadgetButtonSetDisabledImage(win, cmd->m_buddyButtonDisabled);
		placeSchemeWindow( win, chatUL, chatLR, cmdMul );
	}
	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonIdleWorker" ) );
	if(win)	
	{
		GadgetButtonSetEnabledImage(win, cmd->m_idleWorkerButtonEnable);
		GadgetButtonSetHiliteImage(win, cmd->m_idleWorkerButtonHightlited);
		GadgetButtonSetHiliteSelectedImage(win, cmd->m_idleWorkerButtonPushed);
		GadgetButtonSetDisabledImage(win, cmd->m_idleWorkerButtonDisabled);
		placeSchemeWindow( win, workerUL, workerLR, cmdMul );
	}

	//
	// The idle infantry, vehicle and aircraft buttons stand in a column at the grid's right end.  A
	// scheme that does not place one shrinks it to nothing rather than leave it at the .wnd's 0,0.
	//
	static const char *const idleNames[ IDLE_COUNT ] =
	{
		"ControlBar.wnd:ButtonIdleInfantry",
		"ControlBar.wnd:ButtonIdleVehicle",
		"ControlBar.wnd:ButtonIdleAircraft",
	};
	for( Int i = 0; i < IDLE_COUNT; i++ )
	{
		win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( idleNames[ i ] ) );
		if( win == NULL )
			continue;
		if( cmd->m_idleLR[ i ].x <= cmd->m_idleUL[ i ].x )
		{
			win->winSetSize( 0, 0 );
			continue;
		}
		static const char *const states[ 4 ] = { "", "H", "P", "I" };
		const Image *image[ 4 ];
		findPieces( cmd->m_idleButtonImage[ i ], "", states, 4, image );
		GadgetButtonSetEnabledImage( win, image[ 0 ] );
		GadgetButtonSetHiliteImage( win, image[ 1 ] );
		GadgetButtonSetHiliteSelectedImage( win, image[ 2 ] );
		GadgetButtonSetDisabledImage( win, image[ 3 ] );
		placeSchemeWindow( win, idleUL[ i ], idleLR[ i ], cmdMul );
	}
	// (2026-12-11 G21) the Rewind button's slot, laid out with its column above, handed to it (ControlBar::
	// updateRewindButton) as where it stands from the idle infantry button, worked out as placeSchemeWindow places a window
	{
		GameWindow *infantry = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( idleNames[ 0 ] ) );
		if( infantry != NULL && idleStep > 0 )
		{
			Int parX = 0, parY = 0;
			if( infantry->winGetParent() )
				infantry->winGetParent()->winGetScreenPosition( &parX, &parY );
			const Int slotX = rewindUL.x * cmdMul.x - parX, slotY = rewindUL.y * cmdMul.y - parY;
			const Int infantryX = idleUL[ 0 ].x * cmdMul.x - parX, infantryY = idleUL[ 0 ].y * cmdMul.y - parY;
			HudSmall_setRewindSlot( TRUE, slotX - infantryX, slotY - infantryY );
		}
		else
			HudSmall_setRewindSlot( FALSE, 0, 0 );
	}

	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ExpBarForeground" ) );
	if(win)	
	{
		win->winSetEnabledImage(0, sel->m_expBarForeground ? sel->m_expBarForeground : m_expBarForeground);
	}
	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonOptions" ) );
	if(win)	
	{
		GadgetButtonSetEnabledImage(win, cmd->m_optionsButtonEnable);
		GadgetButtonSetHiliteImage(win, cmd->m_optionsButtonHightlited);
		GadgetButtonSetHiliteSelectedImage(win, cmd->m_optionsButtonPushed);
		GadgetButtonSetDisabledImage(win, cmd->m_optionsButtonDisabled);
		placeSchemeWindow( win, optionsUL, optionsLR, cmdMul );
	}
	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonPlaceBeacon" ) );
	if(win)	
	{
		GadgetButtonSetEnabledImage(win, cmd->m_beaconButtonEnable);
		GadgetButtonSetHiliteImage(win, cmd->m_beaconButtonHightlited);
		GadgetButtonSetHiliteSelectedImage(win, cmd->m_beaconButtonPushed);
		GadgetButtonSetDisabledImage(win, cmd->m_beaconButtonDisabled);
		placeSchemeWindow( win, beaconUL, beaconLR, cmdMul );
	}

	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:MoneyDisplay" ) );
	Int moneyHalf = 0;		// how much the money tab, its readout and its blocker go out on each side
	if(win)
	{
		// set every time, so a scheme without the keys (the observer's, when a player is out) gets
		// ControlBar.wnd's Arial 8 and centring back
		enum { WND_MONEY_FONT_SIZE = 8 };
		const Bool own = cmd->m_moneyFontSize > 0;
		GameFont *moneyFont = TheFontLibrary->getFont( win->winGetFont()->nameString,
			TheGlobalLanguageData->adjustFontSize( own ? cmd->m_moneyFontSize : WND_MONEY_FONT_SIZE ), own );
		win->winSetFont( moneyFont );
		// money per minute: the money and the per minute side by side as two things -
		// the money in a part as wide as its widest amount ("$ 999,999"), the per minute in a part of its own
		// right after it (W3DPowerDraw draws it there), both in this very font - so a change in the one never
		// moves the other.  The tab is drawn wider by what the per minute takes (and by what the widest amount
		// would go past the readout, should it), so the pair keeps the readout's own margins to the tab's
		// sides; it stands where the money stood: from the left where the painting has the sign, else in
		// the middle.  Measured in pixels, taken back to the scheme's units at the command bar's 100% (its
		// own size carries the font and the tab alike)
		ICoord2D moneyUL = cmd->m_moneyUL, moneyLR = cmd->m_moneyLR;
		Bool pairLaidOut = FALSE;
		if( HudLayout_moneyPerMinute() && moneyFont != NULL && TheDisplayStringManager != NULL )
		{
			Int amountW = 0, minuteW = 0, wordsW = 0, wordsH = 0;
			DisplayString *words = TheDisplayStringManager->newDisplayString();
			if( words != NULL )
			{
				words->setFont( moneyFont );
				words->setText( HudMoney_widestAmountText( cmd->m_moneySignPainted, cmd->m_moneyThousands ) );
				words->getSize( &amountW, &wordsH );
				if( TheGameText != NULL )
				{
					words->setText( TheGameText->fetch( "GUI:StartingMoneyUnlimited" ) );
					words->getSize( &wordsW, &wordsH );
					amountW = MAX( amountW, wordsW );
				}
				words->setText( HudMoney_perMinuteText( 99999, cmd->m_moneyThousands ) );
				words->getSize( &minuteW, &wordsH );
				TheDisplayStringManager->freeDisplayString( words );
			}
			Real sx = 0.0f, sy = 0.0f, originX = 0.0f;
			ControlBarHudPieceTransform( ControlBar::CB_PANEL_CENTER, (Real)TheDisplay->getWidth(), (Real)TheDisplay->getHeight(), &sx, &sy, &originX );
			const Real pixelsPerUnit = sx * 800.0f / cmd->m_ScreenCreationRes.x;
			if( pixelsPerUnit > 0.0f && amountW > 0 && minuteW > 0 )
			{
				// two pixels over for the letters' shadow, so the clip at the readout's edge never takes any of it
				const Int amountUnits = REAL_TO_INT_CEIL( ( amountW + 2 ) / pixelsPerUnit );
				const Int minuteUnits = REAL_TO_INT_CEIL( minuteW / pixelsPerUnit );
				const Int ownWidth = moneyLR.x - moneyUL.x;
				// only a scheme with a tab to draw wider grows; elsewhere the pair keeps to the readout's width
				IRegion2D tab;
				Int plainLeft = 0, plainRight = 0;
				if( ControlBarSchemeManager::moneyTabOf( cmd, &tab, &plainLeft, &plainRight ) )
					moneyHalf = ( minuteUnits + MAX( 0, amountUnits - ownWidth ) + 1 ) / 2;
				const Int boxLeft = moneyUL.x - moneyHalf, boxWidth = ownWidth + 2 * moneyHalf;
				const Int pairLeft = cmd->m_moneySignPainted ? boxLeft : boxLeft + ( boxWidth - amountUnits - minuteUnits ) / 2;
				moneyUL.x = pairLeft;
				moneyLR.x = pairLeft + amountUnits;
				pairLaidOut = TRUE;
				DEBUG_LOG(( "MONEY PER MINUTE: the amount takes %d px, the per minute %d px (%.3f px a unit); the readout %d-%d, the tab goes %d units out on each side\n",
										amountW, minuteW, pixelsPerUnit, moneyUL.x, moneyLR.x, moneyHalf ));
			}
		}
		// on one line while the per minute stands beside it: the readout is then only as wide as its widest
		// amount, and a static text would wrap ten pixels short of its edge.  Otherwise as ControlBar.wnd has it
		static Int wndOneLine = -1;
		if( wndOneLine < 0 )
			wndOneLine = BitTest( win->winGetStatus(), WIN_STATUS_ONE_LINE ) ? 1 : 0;
		if( pairLaidOut || wndOneLine == 1 )
			win->winSetStatus( WIN_STATUS_ONE_LINE );
		else
			win->winClearStatus( WIN_STATUS_ONE_LINE );
		placeSchemeWindow( win, moneyUL, moneyLR, cmdMul );
		TextData *text = (TextData *)win->winGetUserData();
		text->centered = !cmd->m_moneySignPainted;
		if( cmd->m_moneySignPainted )
			text->leftMargin = 0;
	}

	// a scheme whose painting has its own radar box stands the radar in it; Radar::findDrawPositions
	// letterboxes the map inside
	win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:LeftHUD" ) );
	if( win && mm->m_radarLR.x > mm->m_radarUL.x )
		placeSchemeWindow( win, mm->m_radarUL, mm->m_radarLR, mmMul );
	else if( win && m_radarLR.x > m_radarUL.x )
		placeSchemeWindow( win, m_radarUL, m_radarLR, resMultiplier );

	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:PowerWindow" ) );
	if(win)
		placeSchemeWindow( win, cmd->m_powerBarUL, cmd->m_powerBarLR, cmdMul );

	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonGeneral" ) );
	if(win)	
	{

		GadgetButtonSetEnabledImage(win, sel->m_generalButtonEnable);
		GadgetButtonSetHiliteImage(win, sel->m_generalButtonHightlited);
		GadgetButtonSetHiliteSelectedImage(win, sel->m_generalButtonPushed);
		GadgetButtonSetDisabledImage(win, sel->m_generalButtonDisabled);
		HudAlarm_setStarDisabledArt( sel->m_generalButtonDisabled );
		placeSchemeWindow( win, sel->m_generalUL, sel->m_generalLR, selMul );
	}
	
	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonLarge" ) );
	if(win)	
	{
		// The images are set above
//		GadgetButtonSetEnabledImage(win, m_minMaxButtonEnable);
//		GadgetButtonSetHiliteImage(win, m_minMaxButtonHightlited);
//		GadgetButtonSetHiliteSelectedImage(win, m_minMaxButtonPushed);
		placeSchemeWindow( win, sel->m_minMaxUL, sel->m_minMaxLR, selMul );
	}
	
	win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:WinUAttack" ) );
	if(win)	
	{
		win->winSetEnabledImage(0,mm->m_uAttackButtonEnable);
		win->winSetDisabledImage(0,mm->m_uAttackButtonHightlited);
		HudAlarm_setAttackLampArt( mm->m_uAttackButtonHightlited );	// recoloured from this when he picks a colour
		placeSchemeWindow( win, mm->m_uAttackUL, mm->m_uAttackLR, mmMul );
	}

	win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:GenExpParent" ) );
	if(win)
	{
		// (2026-12-04) under glass the window is a pane of glass (GlassPromotion), not ControlBar Pro's picture
		win->winSetEnabledImage( 0, sel->m_glassLook.isNotEmpty() ? sel->m_powerPurchaseImage : m_powerPurchaseImage );
		// where it stands is ControlBar Pro's GeneralsExpPoints.wnd at its pieces' scale, centred at the
		// top (ControlBarLayoutUniform in ControlBar::initWindows), so nothing here moves it
	}
	// its close button stands in the window's close boss, the same rect for every side
	win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:ButtonExit" ) );
	if( win && m_powerPurchaseCloseButtonEnable )
	{
		GadgetButtonSetEnabledImage( win, m_powerPurchaseCloseButtonEnable );
		GadgetButtonSetHiliteImage( win, m_powerPurchaseCloseButtonHightlited );
		GadgetButtonSetHiliteSelectedImage( win, m_powerPurchaseCloseButtonPushed );
		GadgetButtonSetDisabledImage( win, m_powerPurchaseCloseButtonDisabled );
	}

	//
	// A painting whose plates outgrow ControlBar.wnd's input blockers names its own, so a click on
	// the new steel does not fall through to the world.
	//
	static const char *const blockNames[ BLOCK_COUNT ] =
	{
		"ControlBar.wnd:ControlBarProBlockInputRadar",
		"ControlBar.wnd:ControlBarProBlockInputProduction",
		"ControlBar.wnd:ControlBarProBlockInputMoney",
		"ControlBar.wnd:ControlBarProBlockInputUpgrades",
		"ControlBar.wnd:ControlBarProBlockInputGenPowerButton",
		"ControlBar.wnd:ControlBarProBlockInputObserverPlayerInfoH",
	};
	// each blocker with the piece it covers: its style's when that names one, else this scheme's
	for( Int i = 0; i < BLOCK_COUNT; i++ )
	{
		const ControlBarScheme *owner = ( i == BLOCK_RADAR || i == BLOCK_OBSERVER_INFO ) ? mm
			: ( ( i == BLOCK_PRODUCTION || i == BLOCK_MONEY ) ? cmd : sel );
		const Coord2D &ownerMul = owner == mm ? mmMul : ( owner == cmd ? cmdMul : selMul );
		win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( blockNames[ i ] ) );
		if( win == NULL )
			continue;
		if( owner->m_blockLR[ i ].x > owner->m_blockUL[ i ].x )
		{
			// the money tab's blocker as much wider as the tab
			ICoord2D blockUL = owner->m_blockUL[ i ], blockLR = owner->m_blockLR[ i ];
			if( i == BLOCK_MONEY && owner == cmd )
			{
				blockUL.x -= moneyHalf;
				blockLR.x += moneyHalf;
			}
			placeSchemeWindow( win, blockUL, blockLR, ownerMul );
		}
		else if( m_blockLR[ i ].x > m_blockUL[ i ].x )
			placeSchemeWindow( win, m_blockUL[ i ], m_blockLR[ i ], resMultiplier );
	}

	if( manager != NULL )
		manager->setMoneyTabExtra( cmd, (Real)( 2 * moneyHalf ) );
	HudMoney_layoutChanged();		// the readout is written afresh in the scheme it now wears

	//
	// Everything above put a window back where the loader would have stretched it to, which is
	// the whole width of the screen rather than one of the three panels the bar is really in.
	// layoutPanels reads those positions and re-anchors them; it is why it has to run last, and
	// why it runs again every time a scheme is set rather than once at startup.
	//
	if( TheControlBar )
		TheControlBar->layoutPanels();
}

//
// Add an animation to the animation list
//-----------------------------------------------------------------------------
void ControlBarScheme::addAnimation( ControlBarSchemeAnimation *schemeAnim )
{
	if( !schemeAnim )
	{
		DEBUG_ASSERTCRASH(FALSE,("Trying to add a null animation to the controlbarscheme\n"));
		return;
	}
	m_animations.push_back( schemeAnim );
}// addAnimation

//
// Add an image to the proper layer list
//-----------------------------------------------------------------------------
void ControlBarScheme::addImage( ControlBarSchemeImage *schemeImage )
{
	if( !schemeImage )
	{
		DEBUG_ASSERTCRASH(FALSE,("Trying to add a null image to the controlbarscheme\n"));
		return;
	}

	if(schemeImage->m_layer < 0 || schemeImage->m_layer >= MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS)
	{
		DEBUG_ASSERTCRASH(FALSE,("SchemeImage %s attempted to be added to layer %d which is not Between to %d, %d\n",
								 schemeImage->m_name.str(), schemeImage->m_layer, 0, MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS));
		// bring the foobar to the front so we make it obvious that something's wrong
		schemeImage->m_layer = 0;
	}

	m_layer[schemeImage->m_layer].push_back(schemeImage);
}// addImage

//
// Update the position of the image that's animating
//-----------------------------------------------------------------------------
void ControlBarScheme::updateAnim (ControlBarSchemeAnimation * anim)
{
	switch(anim->m_animType)
	{
		case ControlBarSchemeAnimation::CB_ANIM_SLIDE_RIGHT:
		{
			animSlideRight( anim );
			break;
		}
		default:
		{
			DEBUG_ASSERTCRASH(FALSE,("We tried to animate but not animate function was found %d", anim->m_animType));
		}
	}
}

//
// Add an image to the proper layer list
//-----------------------------------------------------------------------------
void ControlBarScheme::update( void )
{
	ControlBarSchemeAnimationList::iterator it = m_animations.begin();
	
	while (it != m_animations.end())
	{
		ControlBarSchemeAnimation *anim = *it;
		if( !anim )
		{
			DEBUG_ASSERTCRASH(FALSE,("THere's no Animation in the ControlBarSchemeAnimationList:m_animations"));
			return;
		}
		updateAnim( anim );
		it ++;	
	}
	
}

//
// Loop through the propper lists and draw everything for the forground
//-----------------------------------------------------------------------------
void ControlBarScheme::drawForeground( Coord2D multi, ICoord2D offset )
{
	for(Int i = CONTROL_BAR_SCHEME_FOREGROUND_IMAGE_LAYERS - 1; i >= 0; i--)
	{
		ControlBarSchemeImageList::iterator it = m_layer[i].begin();
		while (it != m_layer[i].end())
		{	
			ControlBarSchemeImage *schemeImage = *it;
			if( !schemeImage )
			{
				DEBUG_ASSERTCRASH(FALSE,("There is no ControlBarSchemeImage found in the m_layer list"));
				it++;
				continue;
			}
			
			// if we dont' have an image, don't try to draw it
			if(!schemeImage->m_image)
			{
				it++;
				continue;
			}
			
			// draw the image, its far edges rounded out: 1066 * (1920 / 1066.0f) truncated to 1919 and left
			// the screen's last column of battlefield showing past the bar
			TheDisplay->drawImage(schemeImage->m_image,
														REAL_TO_INT_FLOOR( schemeImage->m_position.x * multi.x ) + offset.x,
														REAL_TO_INT_FLOOR( schemeImage->m_position.y * multi.y ) + offset.y,
														REAL_TO_INT_CEIL( ( schemeImage->m_position.x + schemeImage->m_size.x ) * multi.x - 0.01f ) + offset.x,
														REAL_TO_INT_CEIL( ( schemeImage->m_position.y + schemeImage->m_size.y ) * multi.y - 0.01f ) + offset.y);
			
			it ++;	
		}
	}
}

//
// Add an image to the proper layer list
//-----------------------------------------------------------------------------
void ControlBarScheme::drawBackground( Coord2D multi, ICoord2D offset )
{
	
	for(Int i = MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS - 1; i >= CONTROL_BAR_SCHEME_FOREGROUND_IMAGE_LAYERS; i--)
	{
		ControlBarSchemeImageList::iterator it = m_layer[i].begin();
		while (it != m_layer[i].end())
		{	
			ControlBarSchemeImage *schemeImage = *it;
			if( !schemeImage )
			{
				DEBUG_ASSERTCRASH(FALSE,("There is no ControlBarSchemeImage found in the m_layer list"));
				it++;
				continue;
			}
			
			// if we don't have an image, don't try to draw it
			if(!schemeImage->m_image)
			{
				it++;
				continue;
			}
			
			// draw it, rounded out as drawForeground does
			TheDisplay->drawImage(schemeImage->m_image,
														REAL_TO_INT_FLOOR( schemeImage->m_position.x * multi.x ) + offset.x,
														REAL_TO_INT_FLOOR( schemeImage->m_position.y * multi.y ) + offset.y,
														REAL_TO_INT_CEIL( ( schemeImage->m_position.x + schemeImage->m_size.x ) * multi.x - 0.01f ) + offset.x,
														REAL_TO_INT_CEIL( ( schemeImage->m_position.y + schemeImage->m_size.y ) * multi.y - 0.01f ) + offset.y);
			
			it ++;	
		}
	}
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G29) The bar colours.
	* The Competitive Edition's bars take
	* any colour of the picker, with the
	* colour settings Frosted Glass has.
	*
	* A piece of the Competitive Edition - the minimap, the command bar, the selection bar, and the Talking Head window cut
	* from the minimap's painting - with a colour of its own (the one Frosted Glass gives that piece, picked in its Edit
	* Mode window: any colour of the picker, its shade, or a typed code) wears China's art turned to that colour, whatever
	* the side: China's gentle red is the model, and any other colour is to be
	* as gentle.  Each pixel keeps its lightness and its colourfulness (OKLab)
	* and its colour turns round by the angle from China's red to the colour picked.  The iron frame keeps a quarter of its
	* colour, so it stays nearly neutral: every pixel that
	* shows and is not in one of the big dark fields the bright metal shuts in, so the metal's dark rim and its hatching
	* with it.  The yellow beside the red (the buttons' lit letters, the general's stars) stays yellow; the level-up
	* banner takes the colour alone, lighter where it was yellow.  The shade makes the coloured marks lighter or darker,
	* and white, black or a grey turns the whole bar grey.  With no colour the side's own art, as it always was.
	*
	* Each piece has its own copy of each sheet of art it wears (a picture of the device's, TheHudImageFromPixels), written
	* again when its colour changes (TheHudImageRewrite); its pictures are Images of their own on those copies, and its
	* scheme a copy of its style's with those pictures in it, which pieceScheme hands out.  A colour changing only writes
	* the copies again; a piece starting or stopping wearing one lays the bar out again (updateColours). */
//-------------------------------------------------------------------------------------------------
extern Bool HudArt_readPage( const Image *image, Int *width, Int *height, std::vector< UnsignedInt > &argb );		///< ControlBar.cpp
extern Bool ( *TheHudImageRewrite )( const Image *image, const UnsignedInt *argb, Int width, Int height );			///< ControlBar.cpp, the device's
extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );										///< GameLogic.cpp
extern Bool TheReplayCommandTaken;																																			///< InGameUI.cpp

namespace
{

const Real BAR_MODEL_HUE = 27.0f;				///< China's red in its art, an OKLab hue in degrees: a colour turns from it
const Real BAR_FRAME_KEEPS = 0.25f;			///< how much of its own colour the iron frame keeps
const UnsignedInt BAR_WRITE_MS = 100;		///< while a colour is being changed, a piece's art is written at most this often
enum { BAR_PIECES = 4 };								///< the minimap, the command bar, the selection bar, the Talking Head window
const Int BAR_PIECE_ELEMENT[ BAR_PIECES ] = { HUD_ELEMENT_MINIMAP, HUD_ELEMENT_COMMAND_BAR, HUD_ELEMENT_SELECTION_BAR, HUD_ELEMENT_TALKING_HEAD };

/// a colour as the picker holds it
struct BarColour
{
	Int rgb;				///< -1 none: the art as it is
	Int hue;				///< the picker's colour round the rainbow, 0-359
	Real shade;			///< 0 white, 0.5 the colour itself, 1 black
};

Bool barSameColour( const BarColour &a, const BarColour &b )
{
	return a.rgb == b.rgb && a.hue == b.hue && fabs( a.shade - b.shade ) < 0.0001f;
}

/// one sheet of China's art, read and measured once
struct BarArt
{
	AsciiString file;							///< as its pictures name it
	Bool ok;
	Int width, height;
	std::vector< UnsignedInt > argb;		///< 0xAARRGGBB, rows top down
	std::vector< Real > lab;					///< each pixel's OKLab L, a and b
	std::vector< UnsignedByte > frame;	///< how much of the iron frame each pixel is, 0-255
	std::vector< UnsignedByte > keep;		///< how much it keeps its own colour (the yellow beside the red), 0-255
	std::vector< UnsignedByte > mark;		///< how much of a coloured mark it is, which the shade makes lighter or darker
	std::vector< UnsignedByte > mono;		///< how much it takes the colour alone (the level-up banner)
};

/// a piece's own copy of a sheet: the whole sheet as one picture of the device's, written in the piece's colour.  Only the
/// part the piece's pictures use is painted again when its colour changes, so a slide stays quick
struct BarSheet
{
	Int piece;
	BarArt *art;
	const Image *sheet;								///< NULL when the device made none
	BarColour written;
	std::vector< UnsignedInt > pixels;		///< what was written
	IRegion2D used;										///< the part the piece's pictures use, in the sheet's pixels; empty: none yet
};

/// a piece's own copy of one of China's pictures, on its copy of the sheet
struct BarPicture
{
	Int piece;
	const Image *china;
	Image *image;
};

std::vector< BarArt * > theBarArts;
std::vector< BarSheet > theBarSheets;
std::vector< BarPicture > theBarPictures;
UnsignedInt theBarWrittenMs[ BAR_PIECES ] = { 0, 0, 0, 0 };
Real theBarToLinear[ 256 ];
UnsignedByte theBarToSrgb[ 4097 ];
Bool theBarTables = FALSE;

/// (unattended test only) "78:K": once command is taken, these in turn, K logic frames each, each photographed on its last
struct BarTestColour
{
	const char *name;
	Int hue;
	Real shade;
	Bool own;
};
const BarTestColour BAR_TEST_COLOURS[] =
{
	{ "own", 0, 0.5f, TRUE },							{ "green", 120, 0.5f, FALSE },				{ "blue", 220, 0.5f, FALSE },
	{ "purple", 275, 0.5f, FALSE },				{ "gold", 45, 0.5f, FALSE },					{ "light blue", 200, 0.25f, FALSE },
	{ "dark blue", 220, 0.75f, FALSE },		{ "white", 0, 0.0f, FALSE },					{ "red", 0, 0.5f, FALSE },
};
const Int BAR_TEST_COUNT = (Int)( sizeof( BAR_TEST_COLOURS ) / sizeof( BAR_TEST_COLOURS[ 0 ] ) );
Int theBarTest = -1;					///< -1 not read yet, 0 off, 1 on
UnsignedInt theBarTestEvery = 0;
UnsignedInt theBarTestFrom = 0;
Int theBarTestShown = -1;
Int theBarTestShot = -1;

void barTables( void )
{
	if( theBarTables )
		return;
	theBarTables = TRUE;
	for( Int i = 0; i < 256; i++ )
	{
		const Real c = i / 255.0f;
		theBarToLinear[ i ] = c <= 0.04045f ? c / 12.92f : (Real)pow( ( c + 0.055 ) / 1.055, 2.4 );
	}
	for( Int i = 0; i <= 4096; i++ )
	{
		const Real l = i / 4096.0f;
		const Real c = l <= 0.0031308f ? 12.92f * l : (Real)( 1.055 * pow( (double)l, 1.0 / 2.4 ) - 0.055 );
		const Int v = REAL_TO_INT_FLOOR( c * 255.0f + 0.5f );
		theBarToSrgb[ i ] = (UnsignedByte)( v < 0 ? 0 : ( v > 255 ? 255 : v ) );
	}
}

inline UnsignedInt barSrgb( Real linear )
{
	linear = linear < 0.0f ? 0.0f : ( linear > 1.0f ? 1.0f : linear );
	return theBarToSrgb[ REAL_TO_INT_FLOOR( linear * 4096.0f + 0.5f ) ];
}

/// linear red, green and blue to OKLab
void barToLab( Real r, Real g, Real b, Real *L, Real *A, Real *B )
{
	const Real l = (Real)cbrt( 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b );
	const Real m = (Real)cbrt( 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b );
	const Real s = (Real)cbrt( 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b );
	*L = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
	*A = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
	*B = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

/// ...and back
void barFromLab( Real L, Real A, Real B, Real *r, Real *g, Real *b )
{
	Real l = L + 0.3963377774f * A + 0.2158037573f * B;
	Real m = L - 0.1055613458f * A - 0.0638541728f * B;
	Real s = L - 0.0894841775f * A - 1.2914855480f * B;
	l = l * l * l;
	m = m * m * m;
	s = s * s * s;
	*r = 4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s;
	*g = -1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s;
	*b = -0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s;
}

inline Bool barOutside( Real r, Real g, Real b )
{
	return r < -0.001f || r > 1.001f || g < -0.001f || g > 1.001f || b < -0.001f || b > 1.001f;
}

Real barSmooth( Real x, Real a, Real b )
{
	Real t = ( x - a ) / ( b - a );
	t = t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
	return t * t * ( 3.0f - 2.0f * t );
}

inline UnsignedByte barByte( Real v )
{
	const Int b = REAL_TO_INT_FLOOR( v * 255.0f + 0.5f );
	return (UnsignedByte)( b < 0 ? 0 : ( b > 255 ? 255 : b ) );
}

/// each value the mean of the nine round it, the edge's own standing in past the edge
void barBox3( const std::vector< Real > &in, Int w, Int h, std::vector< Real > &out )
{
	out.assign( in.size(), 0.0f );
	for( Int y = 0; y < h; y++ )
	{
		for( Int x = 0; x < w; x++ )
		{
			Real sum = 0.0f;
			for( Int dy = -1; dy <= 1; dy++ )
			{
				const Int yy = y + dy < 0 ? 0 : ( y + dy >= h ? h - 1 : y + dy );
				for( Int dx = -1; dx <= 1; dx++ )
				{
					const Int xx = x + dx < 0 ? 0 : ( x + dx >= w ? w - 1 : x + dx );
					sum += in[ yy * w + xx ];
				}
			}
			out[ y * w + x ] = sum / 9.0f;
		}
	}
}

/// a sheet's pixels in OKLab and what each of them is: frame, yellow to keep, coloured mark, banner
void barMeasure( BarArt *art )
{
	barTables();
	const Int w = art->width, h = art->height, n = w * h;
	art->lab.assign( (size_t)n * 3, 0.0f );
	std::vector< Real > light( n ), chroma( n );
	for( Int i = 0; i < n; i++ )
	{
		const UnsignedInt p = art->argb[ i ];
		Real L, A, B;
		barToLab( theBarToLinear[ ( p >> 16 ) & 255 ], theBarToLinear[ ( p >> 8 ) & 255 ], theBarToLinear[ p & 255 ], &L, &A, &B );
		art->lab[ 3 * i ] = L;
		art->lab[ 3 * i + 1 ] = A;
		art->lab[ 3 * i + 2 ] = B;
		light[ i ] = L;
		chroma[ i ] = (Real)sqrt( A * A + B * B );
	}

	// the iron frame: every pixel that shows and is not in one of the big dark fields the bright metal shuts in (its
	// lightness, a pixel's blur over a third, grown a pixel so its cracks close).  A field that reaches a clear pixel is the
	// outside; one under 400 pixels is a crack in the metal or its hatching, so the metal's too
	std::vector< Real > blurred;
	barBox3( light, w, h, blurred );
	std::vector< UnsignedByte > wall( n, 0 );
	for( Int y = 0; y < h; y++ )
	{
		for( Int x = 0; x < w; x++ )
		{
			Bool bright = FALSE;
			for( Int dy = -1; dy <= 1 && !bright; dy++ )
				for( Int dx = -1; dx <= 1 && !bright; dx++ )
				{
					const Int yy = y + dy, xx = x + dx;
					bright = yy >= 0 && yy < h && xx >= 0 && xx < w && blurred[ yy * w + xx ] > 0.33f;
				}
			wall[ y * w + x ] = bright ? 1 : 0;
		}
	}
	std::vector< Int > field( n, -1 ), size, todo;
	std::vector< UnsignedByte > outside;
	for( Int start = 0; start < n; start++ )
	{
		if( wall[ start ] || field[ start ] >= 0 )
			continue;
		const Int id = (Int)size.size();
		size.push_back( 0 );
		outside.push_back( 0 );
		field[ start ] = id;
		todo.push_back( start );
		while( !todo.empty() )
		{
			const Int i = todo.back();
			todo.pop_back();
			++size[ id ];
			if( ( art->argb[ i ] >> 24 ) < 13 )
				outside[ id ] = 1;
			const Int x = i % w, y = i / w;
			const Int next[ 4 ] = { x > 0 ? i - 1 : -1, x < w - 1 ? i + 1 : -1, y > 0 ? i - w : -1, y < h - 1 ? i + w : -1 };
			for( Int k = 0; k < 4; k++ )
			{
				if( next[ k ] >= 0 && !wall[ next[ k ] ] && field[ next[ k ] ] < 0 )
				{
					field[ next[ k ] ] = id;
					todo.push_back( next[ k ] );
				}
			}
		}
	}
	std::vector< Real > frame( n, 0.0f ), frameBlurred;
	for( Int i = 0; i < n; i++ )
	{
		const Int id = field[ i ];
		const Bool inside = id >= 0 && !outside[ id ] && size[ id ] >= 400;
		frame[ i ] = ( art->argb[ i ] >> 24 ) >= 13 && !inside ? 1.0f : 0.0f;
	}
	barBox3( frame, w, h, frameBlurred );

	// the level-up banner (China's LevelUP, on this sheet) takes the colour alone
	IRegion2D banner;
	banner.lo.x = banner.lo.y = banner.hi.x = banner.hi.y = 0;
	const Image *levelUp = TheMappedImageCollection ? TheMappedImageCollection->findImageByName( AsciiString( "CompetitiveEdition_ChinaProLevelUP" ) ) : NULL;
	if( levelUp != NULL && levelUp->getFilename().compareNoCase( art->file ) == 0 )
	{
		const Region2D *uv = levelUp->getUV();
		banner.lo.x = REAL_TO_INT_FLOOR( uv->lo.x * w + 0.5f );
		banner.lo.y = REAL_TO_INT_FLOOR( uv->lo.y * h + 0.5f );
		banner.hi.x = REAL_TO_INT_FLOOR( uv->hi.x * w + 0.5f );
		banner.hi.y = REAL_TO_INT_FLOOR( uv->hi.y * h + 0.5f );
	}

	art->frame.assign( n, 0 );
	art->keep.assign( n, 0 );
	art->mark.assign( n, 0 );
	art->mono.assign( n, 0 );
	for( Int i = 0; i < n; i++ )
	{
		const Real c = chroma[ i ];
		const Real hue = (Real)( atan2( (double)art->lab[ 3 * i + 2 ], (double)art->lab[ 3 * i + 1 ] ) * 180.0 / PI );
		Real apart = (Real)fmod( (double)( hue - BAR_MODEL_HUE ) + 540.0, 360.0 ) - 180.0f;
		apart = apart < 0.0f ? -apart : apart;
		// the yellow beside the red: far round from it and coloured enough to be a colour at all
		Real keep = barSmooth( apart, 45.0f, 70.0f ) * barSmooth( c, 0.03f, 0.06f );
		Real mono = 0.0f;
		const Int x = i % w, y = i / w;
		if( x >= banner.lo.x && x < banner.hi.x && y >= banner.lo.y && y < banner.hi.y )
		{
			mono = barSmooth( c, 0.02f, 0.05f );
			keep = 0.0f;
		}
		art->frame[ i ] = barByte( frameBlurred[ i ] * ( 1.0f - barSmooth( c, 0.06f, 0.09f ) ) );
		art->keep[ i ] = barByte( keep );
		art->mark[ i ] = barByte( barSmooth( c, 0.04f, 0.12f ) );
		art->mono[ i ] = barByte( mono );
	}
}

/// China's sheet a picture is on, read and measured the first time; NULL when it would not read
BarArt *barArtOf( const Image *china )
{
	const AsciiString file = china->getFilename();
	for( size_t i = 0; i < theBarArts.size(); i++ )
		if( theBarArts[ i ]->file.compareNoCase( file ) == 0 )
			return theBarArts[ i ]->ok ? theBarArts[ i ] : NULL;
	BarArt *art = NEW BarArt;
	art->file = file;
	art->ok = FALSE;
	art->width = art->height = 0;
	theBarArts.push_back( art );
	const UnsignedInt startMs = Clock_Milliseconds();
	if( !HudArt_readPage( china, &art->width, &art->height, art->argb ) || art->width <= 0 || art->height <= 0 )
	{
		DEBUG_LOG(( "BAR COLOURS: China's sheet '%s' would not read: no colours of its own for it\n", file.str() ));
		return NULL;
	}
	barMeasure( art );
	art->ok = TRUE;
	DEBUG_LOG(( "BAR COLOURS: China's sheet '%s' read and measured, %dx%d, in %u ms\n", file.str(), art->width, art->height,
		Clock_Milliseconds() - startMs ));
	return art;
}

/// a sheet in a colour, into out (0xAARRGGBB a pixel, as the sheet stands): the pixels inside 'part' painted, the rest of
/// out left as it is
void barPaint( const BarArt &art, const BarColour &colour, std::vector< UnsignedInt > &out, const IRegion2D &part )
{
	barTables();
	const Int n = art.width * art.height;
	if( (Int)out.size() != n )
		out.assign( art.argb.begin(), art.argb.end() );
	const Int x0 = MAX( 0, part.lo.x ), y0 = MAX( 0, part.lo.y ), x1 = MIN( art.width, part.hi.x ), y1 = MIN( art.height, part.hi.y );
	// the colour picked, and the colour itself (its shade at the middle), in OKLab
	const Color pure = HudAlarm_colorOf( colour.hue, 0.5f );
	UnsignedByte pr, pg, pb, pa;
	GameGetColorComponents( pure, &pr, &pg, &pb, &pa );
	Real lt, at, bt, lp, ap, bp;
	barToLab( theBarToLinear[ ( colour.rgb >> 16 ) & 255 ], theBarToLinear[ ( colour.rgb >> 8 ) & 255 ], theBarToLinear[ colour.rgb & 255 ], &lt, &at, &bt );
	barToLab( theBarToLinear[ pr ], theBarToLinear[ pg ], theBarToLinear[ pb ], &lp, &ap, &bp );
	const Real ct = (Real)sqrt( at * at + bt * bt ), cp = (Real)sqrt( ap * ap + bp * bp );
	const Real huePure = (Real)atan2( (double)bp, (double)ap );
	// round from China's red to it; as colourful as the colour is beside the colour itself; the marks as much lighter or
	// darker as the shade makes it; the frame keeps its colour only on China's own red
	const Real turn = (Real)fmod( (double)( huePure * 180.0f / PI - BAR_MODEL_HUE ) + 540.0, 360.0 ) - 180.0f;
	const Real strength = cp > 0.0001f ? MIN( 1.0f, ct / cp ) : 0.0f;
	const Real lighter = lt - lp;
	const Real frameTurns = MIN( 1.0f, (Real)fabs( turn ) / 20.0f );
	const Real cs = (Real)cos( turn * PI / 180.0f ), sn = (Real)sin( turn * PI / 180.0f );
	const Real hc = (Real)cos( huePure ), hs = (Real)sin( huePure );
	for( Int y = y0; y < y1; y++ )
	for( Int i = y * art.width + x0; i < y * art.width + x1; i++ )
	{
		const Real L = art.lab[ 3 * i ], A = art.lab[ 3 * i + 1 ], B = art.lab[ 3 * i + 2 ];
		const Real frame = art.frame[ i ] / 255.0f, keep = art.keep[ i ] / 255.0f, mark = art.mark[ i ] / 255.0f, mono = art.mono[ i ] / 255.0f;
		const Real k = strength * ( 1.0f - frame * frameTurns * ( 1.0f - BAR_FRAME_KEEPS ) );
		Real a1 = ( A * cs - B * sn ) * k, b1 = ( A * sn + B * cs ) * k;
		if( mono > 0.0f )
		{
			const Real c = (Real)sqrt( A * A + B * B ) * strength;
			a1 = ( 1.0f - mono ) * a1 + mono * c * hc;
			b1 = ( 1.0f - mono ) * b1 + mono * c * hs;
		}
		Real l1 = L + mark * lighter * 0.9f;
		l1 = l1 < 0.0f ? 0.0f : ( l1 > 1.0f ? 1.0f : l1 );
		const Real turned = 1.0f - keep;
		const Real l2 = turned * l1 + keep * L, a2 = turned * a1 + keep * A, b2 = turned * b1 + keep * B;
		// into the screen's colours: less colourful until it fits, at worst its grey
		Real r, g, b;
		barFromLab( l2, a2, b2, &r, &g, &b );
		Real f = 1.0f;
		for( Int tries = 0; tries < 14 && barOutside( r, g, b ); tries++ )
		{
			f *= 0.8f;
			barFromLab( l2, a2 * f, b2 * f, &r, &g, &b );
		}
		if( barOutside( r, g, b ) )
			barFromLab( l2, 0.0f, 0.0f, &r, &g, &b );
		out[ i ] = ( art.argb[ i ] & 0xFF000000u ) | ( barSrgb( r ) << 16 ) | ( barSrgb( g ) << 8 ) | barSrgb( b );
	}
}

/// a piece's own copy of a sheet, its index in theBarSheets: made the first time, the whole sheet in the piece's colour
Int barSheetOf( Int piece, BarArt *art, const BarColour &colour )
{
	for( size_t s = 0; s < theBarSheets.size(); s++ )
		if( theBarSheets[ s ].piece == piece && theBarSheets[ s ].art == art )
			return (Int)s;
	theBarSheets.push_back( BarSheet() );
	BarSheet &sheet = theBarSheets.back();
	sheet.piece = piece;
	sheet.art = art;
	sheet.sheet = NULL;
	sheet.written = colour;
	sheet.used.lo.x = sheet.used.lo.y = sheet.used.hi.x = sheet.used.hi.y = 0;
	if( TheHudImageFromPixels != NULL )
	{
		const UnsignedInt startMs = Clock_Milliseconds();
		IRegion2D whole;
		whole.lo.x = whole.lo.y = 0;
		whole.hi.x = art->width;
		whole.hi.y = art->height;
		barPaint( *art, colour, sheet.pixels, whole );
		sheet.sheet = TheHudImageFromPixels( &sheet.pixels[ 0 ], art->width, art->height );
		DEBUG_LOG(( "BAR COLOURS: piece %d's copy of '%s' made in #%06X in %u ms\n", piece, art->file.str(), colour.rgb,
			Clock_Milliseconds() - startMs ));
	}
	return (Int)theBarSheets.size() - 1;
}

/// one of the Competitive Edition's pictures as a piece wears it in its colour: China's picture of the same name, on the
/// piece's own copy of its sheet; NULL for one that has none (no side's, the observer's, a blank).  The painting (band) is
/// cut at the panel seams: only the piece's own band of it is painted again when the colour changes
Image *barPictureOf( Int piece, const Image *image, const BarColour &colour, Bool band )
{
	if( image == NULL || TheMappedImageCollection == NULL )
		return NULL;
	static const char *const sides[ 3 ] = { "CompetitiveEdition_AmericaPro", "CompetitiveEdition_GlaPro", "CompetitiveEdition_ChinaPro" };
	const AsciiString name = image->getName();
	const Image *china = NULL;
	for( Int s = 0; s < 3 && china == NULL; s++ )
	{
		if( !name.startsWithNoCase( sides[ s ] ) )
			continue;
		AsciiString chinaName;
		chinaName.format( "CompetitiveEdition_ChinaPro%s", name.str() + strlen( sides[ s ] ) );
		china = TheMappedImageCollection->findImageByName( chinaName );
	}
	if( china == NULL || BitTest( china->getStatus(), IMAGE_STATUS_RAW_TEXTURE ) )
		return NULL;
	for( size_t p = 0; p < theBarPictures.size(); p++ )
		if( theBarPictures[ p ].piece == piece && theBarPictures[ p ].china == china )
			return theBarPictures[ p ].image;
	BarArt *art = barArtOf( china );
	if( art == NULL || china->getTextureSize()->x != art->width || china->getTextureSize()->y != art->height )
		return NULL;
	const Int index = barSheetOf( piece, art, colour );
	const Image *sheet = theBarSheets[ index ].sheet;
	if( sheet == NULL || sheet->getRawTextureData() == NULL )
		return NULL;
	// the part of the sheet the picture covers, a few pixels round it for the filtering; the painting only the piece's band
	// (the panel seams, 182 and 616 of 800 across, as drawPainting cuts it; the Talking Head window's is the minimap's)
	const Region2D *at = china->getUV();
	Real u0 = at->lo.x, u1 = at->hi.x;
	if( band )
	{
		static const Real seams[ 4 ] = { 0.0f, 182.0f / 800.0f, 616.0f / 800.0f, 1.0f };
		const Int p = piece == 3 ? 0 : piece;
		const Real across = at->hi.x - at->lo.x;
		u0 = at->lo.x + across * seams[ p ];
		u1 = at->lo.x + across * seams[ p + 1 ];
	}
	IRegion2D part;
	part.lo.x = MAX( 0, REAL_TO_INT_FLOOR( MIN( u0, u1 ) * art->width ) - 4 );
	part.hi.x = MIN( art->width, REAL_TO_INT_FLOOR( MAX( u0, u1 ) * art->width ) + 5 );
	part.lo.y = MAX( 0, REAL_TO_INT_FLOOR( MIN( at->lo.y, at->hi.y ) * art->height ) - 4 );
	part.hi.y = MIN( art->height, REAL_TO_INT_FLOOR( MAX( at->lo.y, at->hi.y ) * art->height ) + 5 );
	IRegion2D &used = theBarSheets[ index ].used;
	if( used.hi.x <= used.lo.x || used.hi.y <= used.lo.y )
		used = part;
	else
	{
		used.lo.x = MIN( used.lo.x, part.lo.x );
		used.lo.y = MIN( used.lo.y, part.lo.y );
		used.hi.x = MAX( used.hi.x, part.hi.x );
		used.hi.y = MAX( used.hi.y, part.hi.y );
	}
	Image *own = newInstance( Image );
	AsciiString ownName;
	ownName.format( "%s_Piece%d", china->getName().str(), piece );
	own->setName( ownName );
	own->setFilename( china->getFilename() );
	own->setTextureWidth( art->width );
	own->setTextureHeight( art->height );
	Region2D uv = *china->getUV();
	own->setUV( &uv );
	ICoord2D size = *china->getImageSize();
	own->setImageSize( &size );
	own->clearStatus( own->getStatus() );
	own->setStatus( china->getStatus() | IMAGE_STATUS_RAW_TEXTURE );
	own->setRawTextureData( const_cast< void * >( sheet->getRawTextureData() ) );
	BarPicture picture;
	picture.piece = piece;
	picture.china = china;
	picture.image = own;
	theBarPictures.push_back( picture );
	return own;
}

/// the style whose art takes a colour of its own: the Competitive Edition's, made from China's
Bool barStyleTakesColour( const ControlBarScheme *scheme )
{
	return scheme != NULL && scheme->m_barStyle.compareNoCase( "CompetitiveEdition" ) == 0;
}

/// the colour a piece wears: its own, picked in its Edit Mode window, or the unattended test's; rgb -1 for none
BarColour barColourOf( Int piece )
{
	BarColour colour;
	colour.rgb = -1;
	colour.hue = 0;
	colour.shade = 0.5f;
	if( piece < 0 || piece >= BAR_PIECES )
		return colour;
	if( theBarTest == 1 && theBarTestShown >= 0 )
	{
		const BarTestColour &test = BAR_TEST_COLOURS[ theBarTestShown ];
		if( !test.own )
		{
			UnsignedByte r, g, b, a;
			GameGetColorComponents( HudAlarm_colorOf( test.hue, test.shade ), &r, &g, &b, &a );
			colour.rgb = ( (Int)r << 16 ) | ( (Int)g << 8 ) | (Int)b;
			colour.hue = test.hue;
			colour.shade = test.shade;
		}
		return colour;
	}
	const Int element = BAR_PIECE_ELEMENT[ piece ];
	const Int rgb = HudGlass_colour( element );
	if( rgb >= 0 )
	{
		colour.rgb = rgb;
		colour.hue = HudGlass_colourHue( element );
		colour.shade = HudGlass_colourShade( element );
	}
	return colour;
}

/// (unattended test only) "78:K": once command is taken, the test's colours in turn, K logic frames each, each photographed
/// on its last frame ("77:1" gives the bar the Competitive Edition, HudStyle_chosenKey).  In memory only: a test saves nothing
void barTestUpdate( void )
{
	if( theBarTest < 0 )
	{
		std::vector< UnsignedInt > values;
		theBarTest = GameLogic_autoTestCode( 78, &values ) && !values.empty() && values.front() > 0 ? 1 : 0;
		theBarTestEvery = theBarTest == 1 ? values.front() : 0;
	}
	if( theBarTest != 1 || TheGameLogic == NULL || TheDisplay == NULL || !TheReplayCommandTaken || TheGameLogic->isInReplayGame() )
		return;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( theBarTestFrom == 0 )
		theBarTestFrom = frame;
	const Int step = (Int)( ( frame - theBarTestFrom ) / theBarTestEvery );
	if( step >= BAR_TEST_COUNT )
		return;
	if( step != theBarTestShown )
	{
		theBarTestShown = step;
		DEBUG_LOG(( "BAR COLOURS TEST: %s from frame %u\n", BAR_TEST_COLOURS[ step ].name, frame ));
	}
	if( theBarTestShot < step && frame + 1 >= theBarTestFrom + ( step + 1 ) * theBarTestEvery )
	{
		theBarTestShot = step;
		TheDisplay->takeScreenShot();
		DEBUG_LOG(( "BAR COLOURS TEST: %s photographed at frame %u\n", BAR_TEST_COLOURS[ step ].name, frame ));
	}
}

}	// namespace


//
// Constructor for the manager
//-----------------------------------------------------------------------------
ControlBarSchemeManager::ControlBarSchemeManager( void )
{
	m_colouredPieces = 0;			// (G29)
	m_currentScheme = NULL;
	m_loadingControlBarPro = FALSE;
	m_loadingBarStyle.clear();
	for( Int p = 0; p < 3; p++ )
	{
		m_pieceCacheBase[ p ] = NULL;
		m_pieceCache[ p ] = NULL;
	}
	m_consoleTooltip = ControlBarTooltipImages();
	m_schemeList.clear();
	m_multiplyer.x = m_multiplyer.y = 1;
	m_moneyTabScheme = NULL;
	m_moneyTabExtra = 0.0f;
	for( Int i = 0; i < MONEY_TAB_PIECES; i++ )
		m_moneyTabPiece[ i ] = NULL;
	for( Int i = 0; i < TALKING_HEAD_PARTS; i++ )
		m_talkingHeadPart[ i ] = NULL;
	m_talkingHeadPartsUsed = 0;
}

//
// Destructor for the Manager
//-----------------------------------------------------------------------------
ControlBarSchemeManager::~ControlBarSchemeManager( void )
{
	ControlBarSchemeList::iterator it = m_schemeList.begin();

	// iterate through the list and return the scheme that we're looking for
	while (it != m_schemeList.end())
	{
		ControlBarScheme *CBScheme = *it;
		if( CBScheme )
			delete CBScheme;
		CBScheme = NULL;
		it ++;	
	}
	m_schemeList.clear();
	m_currentScheme = NULL;
	// (G29) the coloured pieces' copies of the style schemes (their pictures and copies of the art are kept for the program's
	// life: another manager wears them again)
	for( size_t i = 0; i < m_colouredSchemes.size(); i++ )
		delete m_colouredSchemes[ i ].scheme;
	m_colouredSchemes.clear();
	for( Int i = 0; i < MONEY_TAB_PIECES; i++ )
	{
		if( m_moneyTabPiece[ i ] != NULL )
			m_moneyTabPiece[ i ]->deleteInstance();
		m_moneyTabPiece[ i ] = NULL;
	}
	for( Int i = 0; i < TALKING_HEAD_PARTS; i++ )
	{
		if( m_talkingHeadPart[ i ] != NULL )
			m_talkingHeadPart[ i ]->deleteInstance();
		m_talkingHeadPart[ i ] = NULL;
	}

}

//
// Parse the Image Part of the command bar
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::parseImagePart(INI *ini, void *instance, void* /*store*/, const void* /*userData*/)
{
	static const FieldParse myFieldParse[] = 
		{
			{ "Position",				INI::parseICoord2D,				NULL, offsetof( ControlBarSchemeImage, m_position ) },
			{ "Size",						INI::parseICoord2D,				NULL, offsetof( ControlBarSchemeImage, m_size ) },
      { "ImageName",			INI::parseMappedImage,		NULL, offsetof( ControlBarSchemeImage, m_image ) },
			{ "Layer",					INI::parseInt,						NULL, offsetof( ControlBarSchemeImage, m_layer ) },
			{ NULL,							NULL,											NULL, 0 }  // keep this last
		};

	ControlBarSchemeImage *schemeImage = NEW ControlBarSchemeImage;
	ini->initFromINI(schemeImage, myFieldParse);
	((ControlBarScheme*)instance)->addImage(schemeImage);

}

//
// each animation part contains and image, parse it
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::parseAnimatingPartImage(INI *ini, void *instance, void* /*store*/, const void* /*userData*/)
{
	static const FieldParse myFieldParse[] = 
		{
			{ "Position",				INI::parseICoord2D,				NULL, offsetof( ControlBarSchemeImage, m_position ) },
			{ "Size",						INI::parseICoord2D,				NULL, offsetof( ControlBarSchemeImage, m_size ) },
      { "ImageName",			INI::parseMappedImage,		NULL, offsetof( ControlBarSchemeImage, m_image ) },
			{ "Layer",					INI::parseInt,						NULL, offsetof( ControlBarSchemeImage, m_layer ) },
			{ NULL,							NULL,											NULL, 0 }  // keep this last
		};

	ControlBarSchemeImage *schemeImage = NEW ControlBarSchemeImage;
	ini->initFromINI(schemeImage, myFieldParse);
	((ControlBarSchemeAnimation*)instance)->m_animImage = schemeImage;

}

//
// parse the animating part of the control bar scheme
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::parseAnimatingPart(INI *ini, void *instance, void* /*store*/, const void* /*userData*/)
{
	static const FieldParse myFieldParse[] = 
		{
			{ "Name",						INI::parseAsciiString,		NULL, offsetof( ControlBarSchemeAnimation, m_name ) },
      { "Animation",			INI::parseLookupList,			AnimTypeNames, offsetof( ControlBarSchemeAnimation, m_animType ) },
			{ "Duration",				INI::parseDurationUnsignedInt,			NULL, offsetof( ControlBarSchemeAnimation, m_animDuration ) },
			{ "FinalPos",				INI::parseICoord2D,			NULL, offsetof( ControlBarSchemeAnimation, m_finalPos ) },
			{ "ImagePart",			ControlBarSchemeManager::parseAnimatingPartImage,	NULL, NULL },
			{ NULL,							NULL,											NULL, 0 }  // keep this last
		};
	
	ControlBarSchemeAnimation *schemeAnim = NEW ControlBarSchemeAnimation;
	ini->initFromINI(schemeAnim, myFieldParse);
	((ControlBarScheme*)instance)->addAnimation(schemeAnim);
	((ControlBarScheme*)instance)->addImage(schemeAnim->m_animImage);
}


//
// Create a new control bar and return it.  Link it into our control bar list
//-----------------------------------------------------------------------------
ControlBarScheme *ControlBarSchemeManager::newControlBarScheme( AsciiString name )
{
	ControlBarScheme *cbScheme = 	findControlBarScheme(name);
	if(cbScheme)
	{
		DEBUG_ASSERTCRASH(false,("We're overwriting a previous control bar scheme %s",name.str()));
		cbScheme->reset();
		cbScheme->m_name.set( name );
		cbScheme->m_name.toLower();
		cbScheme->m_controlBarPro = m_loadingControlBarPro;
		cbScheme->m_barStyle = m_loadingBarStyle;
		return cbScheme;
	}

	cbScheme = NEW ControlBarScheme;

	if( !cbScheme  || name.isEmpty() )
	{
		DEBUG_ASSERTCRASH(FALSE,("Could not create controlbar %s", name.str()));
		return NULL;
	}

	cbScheme->m_name.set( name );
	cbScheme->m_name.toLower();
	cbScheme->m_controlBarPro = m_loadingControlBarPro;
	cbScheme->m_barStyle = m_loadingBarStyle;

	m_schemeList.push_back(cbScheme);
		
	return cbScheme;
}

//
// Find a scheme based on name
//-----------------------------------------------------------------------------
ControlBarScheme *ControlBarSchemeManager::findControlBarScheme( AsciiString name )
{
	name.toLower();
	
	ControlBarSchemeList::iterator it = m_schemeList.begin();

	// iterate through the list and return the scheme that we're looking for
	while (it != m_schemeList.end())
	{
		ControlBarScheme *CBScheme = *it;
		if( !CBScheme )
		{
			DEBUG_ASSERTCRASH(FALSE,("There's no ControlBarScheme in the ControlBarSchemeList:m_schemeList"));
			return NULL;
		}
		if(CBScheme->m_name.compareNoCase( name ) == 0)
			return CBScheme;
		it ++;	
	}
	return NULL;
}

//
// Preload assets
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::preloadAssets( TimeOfDay timeOfDay )
{
	for (ControlBarSchemeList::iterator it = m_schemeList.begin(); it != m_schemeList.end(); ++it)
	{
		ControlBarScheme *CBScheme = *it;
		if( !CBScheme )
		{
			DEBUG_ASSERTCRASH(FALSE,("There's no ControlBarScheme in the ControlBarSchemeList:m_schemeList"));
			continue;
		}
		if (CBScheme->m_buttonQueueImage)
		{
			TheDisplay->preloadTextureAssets(CBScheme->m_buttonQueueImage->getFilename());
		}

		if (CBScheme->m_rightHUDImage)
		{
			// was preloading m_buttonQueueImage here (copy-paste), which also meant a NULL deref
			// for a scheme that sets RightHUD but no button queue image.
			TheDisplay->preloadTextureAssets(CBScheme->m_rightHUDImage->getFilename());
		}

		for (Int layer = 0; layer < MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS; ++layer)
		{
			for (ControlBarScheme::ControlBarSchemeImageList::iterator listIt = CBScheme->m_layer[layer].begin(); listIt != CBScheme->m_layer[layer].end(); ++listIt)
			{
				ControlBarSchemeImage *cbImage = *listIt;
				if (cbImage)
				{
					const Image *image = TheMappedImageCollection->findImageByName( cbImage->m_name );
					if (image)
					{
						TheDisplay->preloadImageTexture(image->getFilename());
					}
				}
			}
		}
	}
}

//
// Find a scheme based on name
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::init( void )
{

	INI ini;
	// Read from INI all the ControlBarSchemes
	ini.load( AsciiString( "Data\\INI\\Default\\ControlBarScheme.ini" ), INI_LOAD_OVERWRITE, NULL );
	ini.load( AsciiString( "Data\\INI\\ControlBarScheme.ini" ), INI_LOAD_OVERWRITE, NULL );
	// the fork's edits to EA's schemes, each block naming only what it changes
	ini.load( OwnDataFile( "ControlBarScheme" ), INI_LOAD_MULTIFILE, NULL );
	// ControlBar Pro's schemes, the bar every side wears: each replaces EA's of the same name whole,
	// so nothing above reaches it (a Debug build asserts once a scheme, newControlBarScheme).  A
	// scheme of a name it does not have stays EA's, so the ones read here are marked and
	// findSchemeForFaction picks among them only.
	m_loadingControlBarPro = TRUE;
	ini.load( OwnDataFile( "ControlBarPro" ), INI_LOAD_OVERWRITE, NULL );
	m_loadingControlBarPro = FALSE;
	m_consoleTooltip.find( AsciiString( "Helpbox" ) );

	// (2026-12-01) the bar styles of the Frames folder: each Style.ini names its pictures first
	// (MappedImage) and then its schemes, <style>_<scheme> for the sides they are drawn for.  A file that
	// does not read is left out, the rest of the bar as it was
	for( Int style = 0; style < HudStyle_count(); style++ )
	{
		// Reforged's own is no longer first in the list (it is hidden); it has no folder to read
		if( HudStyle_key( style ).isEmpty() )
			continue;
		AsciiString path;
		path.format( "%s%s\\Style.ini", HudStyle_folder(), HudStyle_key( style ).str() );
		m_loadingBarStyle = HudStyle_key( style );
		Int before = (Int)m_schemeList.size();
		try
		{
			INI styleIni;
			styleIni.load( path, INI_LOAD_OVERWRITE, NULL );
		}
		catch( ... )
		{
			DEBUG_LOG(( "BAR STYLES: %s did not read\n", path.str() ));
		}
		DEBUG_LOG(( "BAR STYLES: %s gave %d schemes\n", path.str(), (Int)m_schemeList.size() - before ));
		m_loadingBarStyle.clear();
	}

//	//Load the user modified control bar schemes
//	WIN32_FIND_DATA findData;
//	AsciiString userDataPath;
//	if(TheGlobalData)
//	{
//		userDataPath.format("%sINI\\ControlBarScheme.ini",TheGlobalData->getPath_UserData().str());
//		if	(FindFirstFile(userDataPath.str(), &findData) !=INVALID_HANDLE_VALUE)
//			ini.load(userDataPath,  INI_LOAD_OVERWRITE, NULL );
//	}
	if( m_schemeList.size() <= 0 )
	{
		DEBUG_ASSERTCRASH(FALSE,("There's no ControlBarScheme in the ControlBarSchemeList:m_schemeList that was just read from the INI file"));
		return;
	}

}

//
// only recommended to use if you know what you're doing, cause you could actually load in
// a control bar built for 16x12 into an 8x6 screen which would use a lot more memory then it should
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::setControlBarScheme(AsciiString schemeName)
{
	ControlBarScheme *tempScheme = findControlBarScheme( schemeName );
	if(tempScheme)
	{
		// setup the multiplyer value
		// (cast like the sibling below: this was an Int/Int divide, so any resolution that is not
		// an exact multiple of the scheme's authoring resolution scaled by 1.0 or 0.)
		m_multiplyer.x = TheDisplay->getWidth() / (Real)tempScheme->m_ScreenCreationRes.x;
		m_multiplyer.y = TheDisplay->getHeight() / (Real)tempScheme->m_ScreenCreationRes.y;
		m_currentScheme = tempScheme;
	}
	else
	{
		DEBUG_ASSERTCRASH(FALSE,("There's no ControlBarScheme in the ControlBarSchemeList:m_schemeList"));
		m_currentScheme = NULL;
	}
	if(m_currentScheme)
		m_currentScheme->init();
}

//
// Update calls all the animation update calls for the
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::update( void )
{
	// (G29) the coloured pieces' art, every frame
	updateColours();

	//
	// The scheme animations count .ini-authored frames, one per call, and this is called once per
	// rendered frame. With the frame rate uncapped that runs them several times too fast, so pace
	// them off the wall clock at the rate they were authored against. State is a static rather than
	// a member because there is exactly one scheme manager and nothing restarts this animation.
	//
	static UnsignedInt lastStepMs = 0;
	static Real stepAccumMs = 0.0f;

	// Duration is parsed from ms into logic frames, so the steps are logic frames too
	if (!GameClient_isUiAnimStepDue(lastStepMs, stepAccumMs, Clock_Milliseconds(), LOGICFRAMES_PER_SECONDS_REAL))
		return;

	if(m_currentScheme)
		m_currentScheme->update();
}

//-----------------------------------------------------------------------------
void ControlBarSchemeManager::drawForeground( ICoord2D offset )
{
	if(m_currentScheme)
		m_currentScheme->drawForeground( m_multiplyer, offset );
}
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::drawBackground( ICoord2D offset )
{
	if(m_currentScheme)
		m_currentScheme->drawBackground( m_multiplyer, offset );
}

//-----------------------------------------------------------------------------
/** Which side's artwork the bar on screen is wearing, when the scheme's own name is not a side
	* anything else knows - "Observer".  ControlBar.ini builds that bar entirely out of one faction's
	* plates (the American ones, down to the logo in the right hand corner), so the scheme that shares
	* its right hand plate is the side a watcher is really looking at, and anything dressing itself to
	* match the bar - the HUD strips do - has a side to ask for. */
//-----------------------------------------------------------------------------
AsciiString ControlBarSchemeManager::getCurrentArtTwinSide( void ) const
{
	if( m_currentScheme == NULL || m_currentScheme->m_rightHUDImage == NULL )
		return AsciiString::TheEmptyString;

	for( ControlBarSchemeList::const_iterator it = m_schemeList.begin(); it != m_schemeList.end(); ++it )
	{
		const ControlBarScheme *scheme = *it;
		if( scheme == NULL || scheme->m_rightHUDImage != m_currentScheme->m_rightHUDImage )
			continue;
		if( scheme->m_side.isEmpty() || scheme->m_side.compareNoCase( m_currentScheme->m_side ) == 0 )
			continue;

		return scheme->m_side;
	}

	return AsciiString::TheEmptyString;

}

//-----------------------------------------------------------------------------
/** The side's widest scheme, as EA picked.  Neither interface draws a scheme's painting; the plates
	* stand in for it (ControlBarPlateForSide), and the scheme only places the bar's own windows. */
//-----------------------------------------------------------------------------
ControlBarScheme *ControlBarSchemeManager::findSchemeForSide( const AsciiString& side, Bool controlBarProOnly ) const
{
	ControlBarScheme *best = NULL;
	for( ControlBarSchemeList::const_iterator it = m_schemeList.begin(); it != m_schemeList.end(); ++it )
	{
		ControlBarScheme *scheme = *it;
		if( scheme->m_side.compareNoCase( side ) != 0 || ( controlBarProOnly && !scheme->m_controlBarPro ) || !scheme->m_barStyle.isEmpty() )
			continue;
		if( best == NULL || scheme->m_ScreenCreationRes.x > best->m_ScreenCreationRes.x )
			best = scheme;
	}
	return best;
}

//-----------------------------------------------------------------------------
/** The emblem is looked up by name, so a sheet that adds one for a general needs no INI edit and the
	* player templates (in the INI checksum) stay as they are.  A general without one, or a faction built
	* on another country's base side, gets that country's. */
//-----------------------------------------------------------------------------
const Image *ControlBarSideEmblem( const PlayerTemplate *pt )
{
	static const char *const PREFIX = "SSObserver";
	static const std::string LEADING = "Faction";
	static const std::string TRAILING = "General";
	// FactionAmericaLaserGeneral wears SSObserverAmericaLaser, FactionTurkiye SSObserverTurkiye
	std::string general = pt->getName().str();
	if( general.compare( 0, LEADING.size(), LEADING ) == 0 )
		general.erase( 0, LEADING.size() );
	if( general.size() >= TRAILING.size() && general.compare( general.size() - TRAILING.size(), TRAILING.size(), TRAILING ) == 0 )
		general.erase( general.size() - TRAILING.size() );
	AsciiString name;
	name.format( "%s%s", PREFIX, general.c_str() );
	const Image *emblem = TheMappedImageCollection->findImageByName( name );
	if( emblem != NULL )
		return emblem;

	const AsciiString side = pt->getBaseSide().isEmpty() ? pt->getSide() : pt->getBaseSide();
	const char *country = NULL;
	if( side.startsWithNoCase( "America" ) || side.startsWithNoCase( "USA" ) )
		country = "USA";
	else if( side.startsWithNoCase( "China" ) )
		country = "China";
	else if( side.startsWithNoCase( "GLA" ) )
		country = "GLA";
	else if( side.startsWithNoCase( "Turkiye" ) )
		country = "Turkiye";
	if( country != NULL )
	{
		name.format( "%s%s", PREFIX, country );
		emblem = TheMappedImageCollection->findImageByName( name );
		if( emblem != NULL )
			return emblem;
	}
	return pt->getEnabledImage();
}

//-----------------------------------------------------------------------------
/** The bar follows the country, and is always ControlBar Pro's.  A side with a ControlBar Pro scheme of
	* its own (Boss and Observer among them) wears it; any other wears its country's by name, the way
	* ControlBarPlateForSide reads a side, so a ChinaTankGeneral without one gets China's.  A side of no
	* country we know (the civilians) wears America's.  The squished bar does not come here. */
//-----------------------------------------------------------------------------
ControlBarScheme *ControlBarSchemeManager::findSchemeForFaction( const AsciiString& side ) const
{
	ControlBarScheme *scheme = findSchemeForSide( side, TRUE );
	if( scheme != NULL )
		return scheme;

	if( side.startsWithNoCase( "China" ) )
		return findSchemeForSide( AsciiString( "China" ), TRUE );
	if( side.startsWithNoCase( "GLA" ) )
		return findSchemeForSide( AsciiString( "GLA" ), TRUE );
	return findSchemeForSide( AsciiString( "America" ), TRUE );
}

Bool ControlBarSchemeManager::isCurrentSchemePainted( void ) const
{
	return m_currentScheme != NULL;
}

Int ControlBarSchemeManager::pieceGlassLook( Int element ) const
{
	// the Talking Head window wears the minimap's look, the general's powers the selection bar's; (2026-12-05) the
	// General's Promotions window the command bar's, as every window over the bar does (HudGlass_menuLook)
	Int piece = element;
	if( element == HUD_ELEMENT_TALKING_HEAD )
		piece = HUD_ELEMENT_MINIMAP;
	else if( element == HUD_ELEMENT_PROMOTIONS )
		piece = HUD_ELEMENT_COMMAND_BAR;
	else if( element < HUD_ELEMENT_MINIMAP || element > HUD_ELEMENT_SELECTION_BAR )
		piece = HUD_ELEMENT_SELECTION_BAR;
	const ControlBarScheme *scheme = m_currentScheme ? pieceScheme( m_currentScheme, piece ) : NULL;
	if( scheme == NULL || scheme->m_glassLook.isEmpty() )
		return -1;
	const Int chosen = HudGlass_chosenLook();
	if( chosen >= 0 )
		return chosen;
	const Int look = GlassLook_fromName( scheme->m_glassLook.str() );
	return look >= 0 ? look : GLASS_LOOK_ICE;
}

const Image *const *ControlBarSchemeManager::getRadarFrame( void ) const
{
	if( m_currentScheme == NULL || m_currentScheme->m_radarFrame[ ControlBarScheme::FRAME_TL ] == NULL
			|| m_currentScheme->m_radarFrame[ ControlBarScheme::FRAME_BR ] == NULL )
		return NULL;
	return m_currentScheme->m_radarFrame;
}

void ControlBarSchemeManager::radarFrameRect( const Image *const *frame, const IRegion2D& radar, IRegion2D *outer )
{
	// at the radar's own size under HUD Edit Mode
	const Real k = TheDisplay->getHeight() / 1080.0f * HudLayout_get( HUD_ELEMENT_MINIMAP ).scale;
	const Image *tl = frame[ ControlBarScheme::FRAME_TL ];
	const Image *br = frame[ ControlBarScheme::FRAME_BR ];
	outer->lo.x = radar.lo.x - REAL_TO_INT_CEIL( tl->getImageWidth() * k );
	outer->lo.y = radar.lo.y - REAL_TO_INT_CEIL( tl->getImageHeight() * k );
	outer->hi.x = radar.hi.x + REAL_TO_INT_CEIL( br->getImageWidth() * k );
	outer->hi.y = radar.hi.y + REAL_TO_INT_CEIL( br->getImageHeight() * k );
}

Bool ControlBarSchemeManager::isMoneyGrouped( void ) const
{
	const ControlBarScheme *cmd = pieceScheme( m_currentScheme, HUD_ELEMENT_COMMAND_BAR );
	return cmd != NULL && cmd->m_moneyThousands;
}

/// a scheme's shift in its own units taken to design units (800x600), as the windows are laid out in
static Bool schemeShiftInDesign( const ControlBarScheme *scheme, const ICoord2D &shift, Real *dx, Real *dy )
{
	*dx = *dy = 0.0f;
	if( scheme == NULL || ( shift.x == 0 && shift.y == 0 ) || scheme->m_ScreenCreationRes.x <= 0 || scheme->m_ScreenCreationRes.y <= 0 )
		return FALSE;
	*dx = shift.x * 800.0f / scheme->m_ScreenCreationRes.x;
	*dy = shift.y * 600.0f / scheme->m_ScreenCreationRes.y;
	return TRUE;
}

Bool ControlBarSchemeManager::selectionShift( Real *dx, Real *dy ) const
{
	*dx = *dy = 0.0f;
	const ControlBarScheme *sel = pieceScheme( m_currentScheme, HUD_ELEMENT_SELECTION_BAR );
	return sel != NULL && schemeShiftInDesign( sel, sel->m_selectionShift, dx, dy );
}

Bool ControlBarSchemeManager::commandGridShift( Real *dx, Real *dy ) const
{
	*dx = *dy = 0.0f;
	const ControlBarScheme *cmd = pieceScheme( m_currentScheme, HUD_ELEMENT_COMMAND_BAR );
	return cmd != NULL && schemeShiftInDesign( cmd, cmd->m_commandGridShift, dx, dy );
}

Int ControlBarSchemeManager::powerNumbersSmaller( void ) const
{
	const ControlBarScheme *cmd = pieceScheme( m_currentScheme, HUD_ELEMENT_COMMAND_BAR );
	return cmd != NULL ? MAX( 0, cmd->m_powerNumbersSmaller ) : 0;
}

Bool ControlBarSchemeManager::isMoneySignPainted( void ) const
{
	const ControlBarScheme *cmd = pieceScheme( m_currentScheme, HUD_ELEMENT_COMMAND_BAR );
	return cmd != NULL && cmd->m_moneySignPainted;
}

Int ControlBarSchemeManager::radarArtTop( Int fallback ) const
{
	const Int radar = ControlBarScheme::BLOCK_RADAR;
	const ControlBarScheme *mm = pieceScheme( m_currentScheme, HUD_ELEMENT_MINIMAP );
	if( mm == NULL || mm->m_blockLR[ radar ].x <= mm->m_blockUL[ radar ].x )
		return fallback;
	static NameKeyType blockID = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ControlBarProBlockInputRadar" );
	GameWindow *block = TheWindowManager->winGetWindowFromId( NULL, blockID );
	if( block == NULL )
		return fallback;
	Int x, y;
	block->winGetScreenPosition( &x, &y );
	return y;
}

const Image *const *ControlBarSchemeManager::getPowerTray( void ) const
{
	if( m_currentScheme == NULL || m_currentScheme->m_powerTray[ ControlBarScheme::TRAY_CELL ] == NULL )
		return NULL;
	return m_currentScheme->m_powerTray;
}

const ControlBarTooltipImages& ControlBarSchemeManager::getTooltipImages( void ) const
{
	if( m_currentScheme == NULL || m_currentScheme->m_tooltip.card[ ControlBarScheme::FRAME_TL ] == NULL )
		return m_consoleTooltip;
	return m_currentScheme->m_tooltip;
}

const Image *ControlBarSchemeManager::getTabImage( const char *piece ) const
{
	if( getTabPanelImage() == NULL )
		return NULL;
	AsciiString name = m_currentScheme->m_tooltipName;
	name.concat( "Tab" );
	name.concat( piece );
	return TheMappedImageCollection->findImageByName( name );
}

//-----------------------------------------------------------------------------
/** Nine pieces between outer and inner: the corners, the edges stretched along inner and the centre
	* under it.  A piece the art leaves out (drawImage takes NULL) leaves what is under it showing. */
//-----------------------------------------------------------------------------
static void drawNinePiece( const Image *const *pieces, const IRegion2D& outer, const IRegion2D& inner )
{
	const Int xs[ 4 ] = { outer.lo.x, inner.lo.x, inner.hi.x, outer.hi.x };
	const Int ys[ 4 ] = { outer.lo.y, inner.lo.y, inner.hi.y, outer.hi.y };
	for( Int piece = 0; piece < ControlBarScheme::FRAME_PIECE_COUNT; piece++ )
	{
		const Int col = piece % 3, row = piece / 3;
		TheDisplay->drawImage( pieces[ piece ], xs[ col ], ys[ row ], xs[ col + 1 ], ys[ row + 1 ] );
	}
}

Bool ControlBarDrawNinePieceBox( const Image *const *pieces, const IRegion2D& box, Real k )
{
	const Image *tl = pieces[ ControlBarScheme::FRAME_TL ];
	const Image *br = pieces[ ControlBarScheme::FRAME_BR ];
	if( tl == NULL || br == NULL )
		return FALSE;
	IRegion2D inner;
	inner.lo.x = box.lo.x + REAL_TO_INT_CEIL( tl->getImageWidth() * k );
	inner.lo.y = box.lo.y + REAL_TO_INT_CEIL( tl->getImageHeight() * k );
	// a box narrower than its two corners (the pointer's tooltip opening) lets the right ones overhang
	inner.hi.x = max( inner.lo.x, box.hi.x - REAL_TO_INT_CEIL( br->getImageWidth() * k ) );
	inner.hi.y = max( inner.lo.y, box.hi.y - REAL_TO_INT_CEIL( br->getImageHeight() * k ) );
	IRegion2D outer = box;
	outer.hi.x = max( outer.hi.x, inner.hi.x + REAL_TO_INT_CEIL( br->getImageWidth() * k ) );
	outer.hi.y = max( outer.hi.y, inner.hi.y + REAL_TO_INT_CEIL( br->getImageHeight() * k ) );
	drawNinePiece( pieces, outer, inner );
	return TRUE;
}

//-----------------------------------------------------------------------------
/** The radar's frame, nine pieces round wherever ControlBar::fitRadarToMap stood the radar: the
	* corners at their size, the edges stretched along the radar and the centre under it, which is
	* what shows while the player has no radar.  Drawn after the painting and before the windows. */
//-----------------------------------------------------------------------------
static void drawRadarFrame( const Image *const *frame )
{
	static NameKeyType radarID = NAMEKEY( "ControlBar.wnd:LeftHUD" );
	GameWindow *radar = TheWindowManager->winGetWindowFromId( NULL, radarID );
	if( radar == NULL || radar->winIsHidden() )
		return;
	IRegion2D inner, outer;
	radar->winGetScreenPosition( &inner.lo.x, &inner.lo.y );
	radar->winGetSize( &inner.hi.x, &inner.hi.y );
	inner.hi.x += inner.lo.x;
	inner.hi.y += inner.lo.y;
	ControlBarSchemeManager::radarFrameRect( frame, inner, &outer );
	drawNinePiece( frame, outer, inner );
}

//-----------------------------------------------------------------------------
Bool ControlBarSchemeManager::pieceStyleAndSide( Int element, AsciiString *style, AsciiString *side ) const
{
	const ControlBarScheme *scheme = m_currentScheme ? pieceScheme( m_currentScheme, element ) : NULL;
	if( scheme == NULL )
		return FALSE;
	if( style )
		*style = scheme->m_barStyle;
	if( side )
		*side = scheme->m_side;
	return TRUE;
}

const Image *ControlBarSchemeManager::slideButtonArtOf( Int element ) const
{
	const ControlBarScheme *scheme = m_currentScheme ? pieceScheme( m_currentScheme, element ) : NULL;
	return scheme ? scheme->m_generalButtonEnable : NULL;
}

const Image *ControlBarSchemeManager::slideButtonToggleArtOf( Int element, Bool up ) const
{
	const ControlBarScheme *scheme = m_currentScheme ? pieceScheme( m_currentScheme, element ) : NULL;
	if( scheme == NULL )
		return NULL;
	return up ? scheme->m_toggleButtonUpOn : scheme->m_toggleButtonDownOn;
}

const Image *ControlBarSchemeManager::attackLampOf( const AsciiString& side ) const
{
	const ControlBarScheme *minimap = m_currentScheme ? pieceScheme( m_currentScheme, HUD_ELEMENT_MINIMAP ) : NULL;
	if( minimap == NULL )
		return NULL;
	const ControlBarScheme *found = findStyleScheme( minimap->m_barStyle, side );
	return found ? found->m_uAttackButtonHightlited : NULL;
}

//-----------------------------------------------------------------------------
/** A part of a scheme's painting, in design units (800x600), drawn into a box on screen and turned
	* upside down with flip: each of the scheme's pictures cut to the part, back to front as drawPainting draws
	* them, an Image of its own per cut (m_talkingHeadPart). */
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::drawPaintingPart( const ControlBarScheme *scheme, const Region2D &from, const IRegion2D &to, Bool flip )
{
	if( scheme == NULL || scheme->m_ScreenCreationRes.x <= 0 || scheme->m_ScreenCreationRes.y <= 0
			|| from.hi.x <= from.lo.x || from.hi.y <= from.lo.y || to.hi.x <= to.lo.x || to.hi.y <= to.lo.y )
		return;
	const Real toDesignX = 800.0f / scheme->m_ScreenCreationRes.x;
	const Real toDesignY = 600.0f / scheme->m_ScreenCreationRes.y;
	const Real kx = (Real)( to.hi.x - to.lo.x ) / ( from.hi.x - from.lo.x );
	const Real ky = (Real)( to.hi.y - to.lo.y ) / ( from.hi.y - from.lo.y );
	for( Int layer = MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS - 1; layer >= 0; layer-- )
	{
		for( ControlBarScheme::ControlBarSchemeImageList::const_iterator it = scheme->m_layer[ layer ].begin();
				 it != scheme->m_layer[ layer ].end(); ++it )
		{
			const ControlBarSchemeImage *schemeImage = *it;
			const Image *painting = schemeImage ? schemeImage->m_image : NULL;
			if( painting == NULL || m_talkingHeadPartsUsed >= TALKING_HEAD_PARTS )
				continue;
			// where the picture stands, in design units, and the part of it inside 'from'
			Region2D d;
			d.lo.x = schemeImage->m_position.x * toDesignX;
			d.lo.y = schemeImage->m_position.y * toDesignY;
			d.hi.x = ( schemeImage->m_position.x + schemeImage->m_size.x ) * toDesignX;
			d.hi.y = ( schemeImage->m_position.y + schemeImage->m_size.y ) * toDesignY;
			Region2D c;
			c.lo.x = MAX( d.lo.x, from.lo.x );
			c.lo.y = MAX( d.lo.y, from.lo.y );
			c.hi.x = MIN( d.hi.x, from.hi.x );
			c.hi.y = MIN( d.hi.y, from.hi.y );
			if( c.hi.x <= c.lo.x || c.hi.y <= c.lo.y || d.hi.x <= d.lo.x || d.hi.y <= d.lo.y )
				continue;
			// where that part lands
			const Real x0 = to.lo.x + ( c.lo.x - from.lo.x ) * kx;
			const Real x1 = to.lo.x + ( c.hi.x - from.lo.x ) * kx;
			Real y0, y1;
			if( !flip )
			{
				y0 = to.lo.y + ( c.lo.y - from.lo.y ) * ky;
				y1 = to.lo.y + ( c.hi.y - from.lo.y ) * ky;
			}
			else
			{
				y0 = to.hi.y - ( c.hi.y - from.lo.y ) * ky;
				y1 = to.hi.y - ( c.lo.y - from.lo.y ) * ky;
			}
			// and where it is on the picture's texture
			const Region2D *uv = painting->getUV();
			const Real u0 = uv->lo.x + ( c.lo.x - d.lo.x ) / ( d.hi.x - d.lo.x ) * ( uv->hi.x - uv->lo.x );
			const Real u1 = uv->lo.x + ( c.hi.x - d.lo.x ) / ( d.hi.x - d.lo.x ) * ( uv->hi.x - uv->lo.x );
			Real v0 = uv->lo.y + ( c.lo.y - d.lo.y ) / ( d.hi.y - d.lo.y ) * ( uv->hi.y - uv->lo.y );
			Real v1 = uv->lo.y + ( c.hi.y - d.lo.y ) / ( d.hi.y - d.lo.y ) * ( uv->hi.y - uv->lo.y );
			if( flip )
			{
				const Real swap = v0;
				v0 = v1;
				v1 = swap;
			}
			Image *&part = m_talkingHeadPart[ m_talkingHeadPartsUsed++ ];
			if( part == NULL )
			{
				part = newInstance( Image );
				part->setName( AsciiString( "TalkingHeadFramePart" ) );
			}
			part->setFilename( painting->getFilename() );
			part->setTextureWidth( painting->getTextureSize()->x );
			part->setTextureHeight( painting->getTextureSize()->y );
			part->clearStatus( part->getStatus() );
			part->setStatus( painting->getStatus() );
			part->setRawTextureData( const_cast< void * >( painting->getRawTextureData() ) );
			Region2D partUV;
			partUV.lo.x = u0;
			partUV.lo.y = v0;
			partUV.hi.x = u1;
			partUV.hi.y = v1;
			part->setUV( &partUV );
			ICoord2D size;
			size.x = MAX( 1, REAL_TO_INT_FLOOR( fabs( u1 - u0 ) * painting->getTextureSize()->x + 0.5f ) );
			size.y = MAX( 1, REAL_TO_INT_FLOOR( fabs( v1 - v0 ) * painting->getTextureSize()->y + 0.5f ) );
			part->setImageSize( &size );
			TheDisplay->drawImage( part, REAL_TO_INT_FLOOR( x0 + 0.5f ), REAL_TO_INT_FLOOR( y0 + 0.5f ),
														 REAL_TO_INT_FLOOR( x1 + 0.5f ), REAL_TO_INT_FLOOR( y1 + 0.5f ) );
		}
	}
}

//-----------------------------------------------------------------------------
Bool ControlBarSchemeManager::drawTalkingHeadFrame( const IRegion2D &outer, Real frameRight, Real frameTop )
{
	// (G29) the minimap's style's painting, in the Talking Head window's own colour when it has one (as its glass has)
	const ControlBarScheme *scheme = m_currentScheme
		? colouredPiece( m_currentScheme, pieceStyleScheme( m_currentScheme, HUD_ELEMENT_MINIMAP ), 3 ) : NULL;
	if( scheme == NULL || TheDisplay == NULL || frameRight <= 1.0f || frameTop >= 598.0f )
		return FALSE;
	Bool painted = FALSE;
	for( Int layer = 0; layer < MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS && !painted; layer++ )
		painted = !scheme->m_layer[ layer ].empty();
	if( !painted )
		return FALSE;
	m_talkingHeadPartsUsed = 0;

	// the minimap's frame on this screen, at 100%: what one design unit is across and down
	Real sx, sy, originX;
	ControlBarHudPieceTransform( ControlBar::CB_PANEL_LEFT, (Real)TheDisplay->getWidth(), (Real)TheDisplay->getHeight(), &sx, &sy, &originX );
	const Real width = (Real)( outer.hi.x - outer.lo.x );
	const Real height = (Real)( outer.hi.y - outer.lo.y );
	if( width < 4.0f || height < 4.0f )
		return FALSE;
	// the window is the minimap's frame drawn this much bigger (its size in Edit Mode included)
	const Real k = width / ( frameRight * sx );
	const Real frameH = 600.0f - frameTop;
	// the top: the bevel along it and the right-hand panel with its curve, a third of the minimap's frame;
	// under it a stretch of plain sides; at
	// the bottom the top again, upside down
	Real band = frameH * 0.32f;
	Real bandPx = band * sy * k;
	if( bandPx * 2.0f > height * 0.8f )
	{
		bandPx = height * 0.4f;
		band = bandPx / ( sy * k );
	}
	const Real plain = frameH * 0.30f;
	Region2D top, middle;
	top.lo.x = middle.lo.x = 0.0f;
	top.hi.x = middle.hi.x = frameRight;
	top.lo.y = frameTop;
	top.hi.y = frameTop + band;
	middle.lo.y = top.hi.y;
	middle.hi.y = MIN( 600.0f, middle.lo.y + plain );
	const Int bandEdge = REAL_TO_INT_FLOOR( bandPx + 0.5f );
	IRegion2D to;
	to.lo.x = outer.lo.x;
	to.hi.x = outer.hi.x;
	to.lo.y = outer.lo.y;
	to.hi.y = outer.lo.y + bandEdge;
	drawPaintingPart( scheme, top, to, FALSE );
	to.lo.y = outer.lo.y + bandEdge;
	to.hi.y = outer.hi.y - bandEdge;
	drawPaintingPart( scheme, middle, to, FALSE );
	to.lo.y = outer.hi.y - bandEdge;
	to.hi.y = outer.hi.y;
	drawPaintingPart( scheme, top, to, TRUE );
	return TRUE;
}

//-----------------------------------------------------------------------------
/** ControlBar Pro's painting, cut at the seams below and each piece drawn where its panel stands
	* (ControlBarPanelDesignToScreen).  The seams fall in the gaps of every side's art. */
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::drawPainting( ICoord2D offset, Bool foreground )
{
	// where the left and centre, and the centre and right panels meet, in 800x600 design units
	static const Int seams[ ControlBar::CB_PANEL_COUNT + 1 ] = { 0, 182, 616, 800 };

	const Int first = foreground ? 0 : CONTROL_BAR_SCHEME_FOREGROUND_IMAGE_LAYERS;
	const Int last = foreground ? CONTROL_BAR_SCHEME_FOREGROUND_IMAGE_LAYERS : MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS;
	const Int width = TheDisplay->getWidth();
	const Int height = TheDisplay->getHeight();
	const ICoord2D barOffset = offset;

	for( Int p = 0; p < ControlBar::CB_PANEL_COUNT; p++ )
	{
		// the left piece holds only the observer's column, which stands against the radar's frame
		// (ControlBar::fitRadarToMap); a side's left piece is empty and its shift is 0
		offset.x = barOffset.x + ( p == ControlBar::CB_PANEL_LEFT ? TheControlBar->getRadarColumnShift() : 0 );

		// HUD Edit Mode's Hide Bar Art: no painting, the faint backing under what the panel holds instead
		if( HudLayout_hidesArt( HUD_ELEMENT_MINIMAP + p ) )
		{
			if( !foreground )
				TheControlBar->drawHudBackdrops( p );
			continue;
		}

		// (2026-12-04) Frosted Glass: no painting, the piece is glass
		if( pieceGlassLook( HUD_ELEMENT_MINIMAP + p ) >= 0 )
		{
			if( !foreground )
				TheControlBar->drawGlassPiece( p );
			continue;
		}

		// each piece in its own style's painting (2026-12-01), cut at the same seams
		const ControlBarScheme *scheme = pieceScheme( m_currentScheme, HUD_ELEMENT_MINIMAP + p );
		const Real toDesignX = 800.0f / scheme->m_ScreenCreationRes.x;
		const Real toDesignY = 600.0f / scheme->m_ScreenCreationRes.y;

		IRegion2D band, clip;
		band.lo.x = seams[ p ];
		band.hi.x = seams[ p + 1 ];
		band.lo.y = 0;
		band.hi.y = 600;
		ControlBarPanelDesignToScreen( p, &band, width, height, &clip );
		clip.lo.x += offset.x;
		clip.hi.x += offset.x;
		clip.lo.y += offset.y;
		clip.hi.y += offset.y;
		TheDisplay->setClipRegion( &clip );
		TheDisplay->enableClipping( TRUE );

		for( Int layer = last - 1; layer >= first; layer-- )
		{
			for( ControlBarScheme::ControlBarSchemeImageList::const_iterator it = scheme->m_layer[ layer ].begin();
					 it != scheme->m_layer[ layer ].end(); ++it )
			{
				const ControlBarSchemeImage *schemeImage = *it;
				if( schemeImage->m_image == NULL )
					continue;
				IRegion2D design, rect;
				design.lo.x = REAL_TO_INT_FLOOR( schemeImage->m_position.x * toDesignX );
				design.lo.y = REAL_TO_INT_FLOOR( schemeImage->m_position.y * toDesignY );
				design.hi.x = REAL_TO_INT_CEIL( ( schemeImage->m_position.x + schemeImage->m_size.x ) * toDesignX );
				design.hi.y = REAL_TO_INT_CEIL( ( schemeImage->m_position.y + schemeImage->m_size.y ) * toDesignY );
				ControlBarPanelDesignToScreen( p, &design, width, height, &rect );
				TheDisplay->drawImage( schemeImage->m_image, rect.lo.x + offset.x, rect.lo.y + offset.y,
															 rect.hi.x + offset.x, rect.hi.y + offset.y );
				// money per minute: the command bar's money tab drawn wider over its painting
				if( p == ControlBar::CB_PANEL_CENTER && scheme == m_moneyTabScheme && m_moneyTabExtra > 0.0f )
				{
					IRegion2D at = rect;
					at.lo.x += offset.x;
					at.hi.x += offset.x;
					at.lo.y += offset.y;
					at.hi.y += offset.y;
					drawMoneyTab( scheme, schemeImage, at );
				}
			}
		}
		TheDisplay->enableClipping( FALSE );
	}

	// the radar window travels with the bar, so its frame needs no offset
	const Image *const *frame = getRadarFrame();
	if( !foreground && frame && !HudLayout_hidesArt( HUD_ELEMENT_MINIMAP ) && pieceGlassLook( HUD_ELEMENT_MINIMAP ) < 0 )
		drawRadarFrame( frame );
}

//-----------------------------------------------------------------------------
/** (2026-12-01) The selection bar's scheme's box for the logo (SelectionLogoUL/LR) as fractions of
	* the RightHUD window it is drawn in, so the box goes wherever and at whatever size the window does -
	* the screen's size, the piece's size and place from HUD Edit Mode, the bar sliding down.  Every bar's
	* scheme has that window where ControlBar.wnd puts it, 1642,887 - 1871,1071 at 1920x1080. */
//-----------------------------------------------------------------------------
Bool ControlBarSchemeManager::selectionLogoArea( Real *left, Real *top, Real *right, Real *bottom ) const
{
	const ControlBarScheme *sel = m_currentScheme ? pieceScheme( m_currentScheme, HUD_ELEMENT_SELECTION_BAR ) : NULL;
	if( sel == NULL || sel->m_ScreenCreationRes.x <= 0 || sel->m_ScreenCreationRes.y <= 0
			|| sel->m_selectionLogoLR.x <= sel->m_selectionLogoUL.x || sel->m_selectionLogoLR.y <= sel->m_selectionLogoUL.y )
		return FALSE;
	static const Real hudLeft = 1642.0f, hudTop = 887.0f, hudRight = 1871.0f, hudBottom = 1071.0f;
	const Real kx = 1920.0f / sel->m_ScreenCreationRes.x;
	const Real ky = 1080.0f / sel->m_ScreenCreationRes.y;
	*left = ( sel->m_selectionLogoUL.x * kx - hudLeft ) / ( hudRight - hudLeft );
	*top = ( sel->m_selectionLogoUL.y * ky - hudTop ) / ( hudBottom - hudTop );
	*right = ( sel->m_selectionLogoLR.x * kx - hudLeft ) / ( hudRight - hudLeft );
	*bottom = ( sel->m_selectionLogoLR.y * ky - hudTop ) / ( hudBottom - hudTop );
	return TRUE;
}

//-----------------------------------------------------------------------------
/** (2026-12-01) A scheme's money tab, in its own units: its MoneyTab keys, else - Reforged's own
	* INIs are not touched - the one measured on Reforged's own painting it wears (1920x1080): the tab with its
	* slopes, China's with its horns, from its top down to the band under it that runs on alike from side to
	* side, and the field's plain middle, clear of the painted dollar, the rivets and the bevels. */
//-----------------------------------------------------------------------------
Bool ControlBarSchemeManager::moneyTabOf( const ControlBarScheme *scheme, IRegion2D *tab, Int *plainLeft, Int *plainRight )
{
	if( scheme == NULL )
		return FALSE;
	if( scheme->m_moneyTabLR.x > scheme->m_moneyTabUL.x && scheme->m_moneyTabLR.y > scheme->m_moneyTabUL.y
			&& scheme->m_moneyTabPlainRight > scheme->m_moneyTabPlainLeft )
	{
		tab->lo = scheme->m_moneyTabUL;
		tab->hi = scheme->m_moneyTabLR;
		*plainLeft = scheme->m_moneyTabPlainLeft;
		*plainRight = scheme->m_moneyTabPlainRight;
		return TRUE;
	}
	if( scheme->m_ScreenCreationRes.x != 1920 || scheme->m_ScreenCreationRes.y != 1080 )
		return FALSE;
	static const struct { const char *painting; Int left, top, right, bottom, plainLeft, plainRight; } theBuiltIn[] =
	{
		{ "AmericaProCommandBar", 852, 828, 1098, 887, 930, 1040 },
		{ "ChinaProCommandBar", 800, 815, 1145, 888, 930, 1040 },
		{ "GlaProCommandBar", 836, 827, 1124, 888, 930, 1040 },
		{ "TurkiyeProCommandBar", 838, 828, 1112, 887, 930, 1040 },
	};
	for( Int layer = 0; layer < MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS; layer++ )
	{
		for( ControlBarScheme::ControlBarSchemeImageList::const_iterator it = scheme->m_layer[ layer ].begin();
				 it != scheme->m_layer[ layer ].end(); ++it )
		{
			const ControlBarSchemeImage *part = *it;
			if( part == NULL || part->m_image == NULL )
				continue;
			const AsciiString name = part->m_image->getName();
			for( Int b = 0; b < (Int)( sizeof( theBuiltIn ) / sizeof( theBuiltIn[ 0 ] ) ); b++ )
			{
				if( name.compareNoCase( theBuiltIn[ b ].painting ) != 0 )
					continue;
				tab->lo.x = theBuiltIn[ b ].left;
				tab->lo.y = theBuiltIn[ b ].top;
				tab->hi.x = theBuiltIn[ b ].right;
				tab->hi.y = theBuiltIn[ b ].bottom;
				*plainLeft = theBuiltIn[ b ].plainLeft;
				*plainRight = theBuiltIn[ b ].plainRight;
				return TRUE;
			}
		}
	}
	return FALSE;
}

/// one part of a painting, its own Image (see m_moneyTabPiece)
Image *ControlBarSchemeManager::moneyTabPiece( Int which, const Image *painting, Real u0, Real v0, Real u1, Real v1 )
{
	if( which < 0 || which >= MONEY_TAB_PIECES || painting == NULL )
		return NULL;
	Image *piece = m_moneyTabPiece[ which ];
	if( piece == NULL )
	{
		piece = newInstance( Image );
		static const char *const names[ MONEY_TAB_PIECES ] = { "MoneyTabLeft", "MoneyTabRight", "MoneyTabTile", "MoneyTabRest" };
		piece->setName( AsciiString( names[ which ] ) );
		m_moneyTabPiece[ which ] = piece;
	}
	piece->setFilename( painting->getFilename() );
	piece->setTextureWidth( painting->getTextureSize()->x );
	piece->setTextureHeight( painting->getTextureSize()->y );
	piece->clearStatus( piece->getStatus() );
	piece->setStatus( painting->getStatus() );
	piece->setRawTextureData( const_cast< void * >( painting->getRawTextureData() ) );
	Region2D uv;
	uv.lo.x = u0;
	uv.lo.y = v0;
	uv.hi.x = u1;
	uv.hi.y = v1;
	piece->setUV( &uv );
	ICoord2D size;
	size.x = MAX( 1, REAL_TO_INT_FLOOR( ( u1 - u0 ) * painting->getTextureSize()->x + 0.5f ) );
	size.y = MAX( 1, REAL_TO_INT_FLOOR( ( v1 - v0 ) * painting->getTextureSize()->y + 0.5f ) );
	piece->setImageSize( &size );
	return piece;
}

//-----------------------------------------------------------------------------
/** (2026-12-01) The command bar's money tab drawn wider, over its painting where drawPainting
	* has just put it (rect, on screen): its left side moved left by half the extra width, its right side
	* right by the other half, and between them the one column of the field where the two meet, stretched.
	* Every part comes from the painting itself at the painting's own place and scale on screen, so
	* nothing is redrawn but the tab, and the bar under it runs on as it was. */
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::drawMoneyTab( const ControlBarScheme *scheme, const ControlBarSchemeImage *painting, const IRegion2D &rect )
{
	IRegion2D tab;
	Int plainLeft = 0, plainRight = 0;
	if( painting == NULL || painting->m_image == NULL || !moneyTabOf( scheme, &tab, &plainLeft, &plainRight ) )
		return;
	const Real posX = (Real)painting->m_position.x, posY = (Real)painting->m_position.y;
	const Real sizeX = (Real)painting->m_size.x, sizeY = (Real)painting->m_size.y;
	if( sizeX <= 0.0f || sizeY <= 0.0f )
		return;
	// only the painting the tab is in: the tab inside its rectangle
	if( tab.lo.x < posX || tab.hi.x > posX + sizeX || tab.lo.y < posY || tab.hi.y > posY + sizeY )
		return;
	const Image *image = painting->m_image;
	const Region2D *uv = image->getUV();
	const Real kx = ( rect.hi.x - rect.lo.x ) / sizeX, ky = ( rect.hi.y - rect.lo.y ) / sizeY;
	const Real ux = ( uv->hi.x - uv->lo.x ) / sizeX, vy = ( uv->hi.y - uv->lo.y ) / sizeY;
	#define MONEY_TAB_SX( s ) ( rect.lo.x + ( (Real)( s ) - posX ) * kx )
	#define MONEY_TAB_SY( s ) ( rect.lo.y + ( (Real)( s ) - posY ) * ky )
	#define MONEY_TAB_U( s ) ( uv->lo.x + ( (Real)( s ) - posX ) * ux )
	#define MONEY_TAB_V( s ) ( uv->lo.y + ( (Real)( s ) - posY ) * vy )
	const Real middle = ( plainLeft + plainRight ) * 0.5f;
	const Real extra = m_moneyTabExtra * kx;
	const Int top = REAL_TO_INT_FLOOR( MONEY_TAB_SY( tab.lo.y ) + 0.5f );
	const Int bottom = REAL_TO_INT_FLOOR( MONEY_TAB_SY( tab.hi.y ) + 0.5f );
	const Int a = REAL_TO_INT_FLOOR( MONEY_TAB_SX( tab.lo.x ) - extra * 0.5f + 0.5f );
	const Int b = REAL_TO_INT_FLOOR( MONEY_TAB_SX( middle ) - extra * 0.5f + 0.5f );
	const Int c = REAL_TO_INT_FLOOR( MONEY_TAB_SX( middle ) + extra * 0.5f + 0.5f );
	const Int d = REAL_TO_INT_FLOOR( MONEY_TAB_SX( tab.hi.x ) + extra * 0.5f + 0.5f );
	const Real v0 = MONEY_TAB_V( tab.lo.y ), v1 = MONEY_TAB_V( tab.hi.y );
	Image *left = moneyTabPiece( MONEY_TAB_LEFT, image, MONEY_TAB_U( tab.lo.x ), v0, MONEY_TAB_U( middle ), v1 );
	Image *right = moneyTabPiece( MONEY_TAB_RIGHT, image, MONEY_TAB_U( middle ), v0, MONEY_TAB_U( tab.hi.x ), v1 );
	if( left )
		TheDisplay->drawImage( left, a, top, b, bottom );
	if( right )
		TheDisplay->drawImage( right, c, top, d, bottom );
	// between them one plain column of the field stretched, sampled at its texel's middle so it is the one
	// colour all along: the parts on either side end and start at that column, so nothing shows a seam
	if( c <= b )
		return;
	const Real texels = (Real)image->getTextureSize()->x * ( uv->hi.x - uv->lo.x );		// the painting's width in texels
	const Real column = ( middle - posX ) / sizeX * texels;
	const Real columnU = uv->lo.x + ( REAL_TO_INT_FLOOR( column ) + 0.5f ) / MAX( 1.0f, texels ) * ( uv->hi.x - uv->lo.x );
	Image *between = moneyTabPiece( MONEY_TAB_TILE, image, columnU, v0, columnU, v1 );
	if( between )
		TheDisplay->drawImage( between, b, top, c, bottom );
	#undef MONEY_TAB_SX
	#undef MONEY_TAB_SY
	#undef MONEY_TAB_U
	#undef MONEY_TAB_V
}

//-----------------------------------------------------------------------------
/** A bar style's widest scheme for exactly that side. */
//-----------------------------------------------------------------------------
const ControlBarScheme *ControlBarSchemeManager::findStyleScheme( const AsciiString& style, const AsciiString& side ) const
{
	const ControlBarScheme *best = NULL;
	for( ControlBarSchemeList::const_iterator it = m_schemeList.begin(); it != m_schemeList.end(); ++it )
	{
		const ControlBarScheme *scheme = *it;
		if( scheme == NULL || scheme->m_barStyle.compareNoCase( style ) != 0 || scheme->m_side.compareNoCase( side ) != 0 )
			continue;
		if( best == NULL || scheme->m_ScreenCreationRes.x > best->m_ScreenCreationRes.x )
			best = scheme;
	}
	return best;
}

//-----------------------------------------------------------------------------
/** (2026-12-01) The scheme a piece of the bar is drawn and laid out from.  With a style picked in
	* HUD Edit Mode it is that style's scheme for the side on screen, else its country's (Boss is China's),
	* else America's; the observer's bar has only its own.  (G430) Where a style has none - Classic has none for
	* whoever watches a match, and a brand-new player wore that one - the piece is Frosted Glass'; the base bar
	* under the styles, Reforged's, shows only when Frames holds no style at all.
	* Only the piece's painting, buttons and their places come from it: where the player put the piece and
	* how big (HudLayout) is laid over whichever scheme it is. */
//-----------------------------------------------------------------------------
const ControlBarScheme *ControlBarSchemeManager::pieceScheme( const ControlBarScheme *base, Int element ) const
{
	// (G29) in the piece's own colour when it has one
	const Int p = element - HUD_ELEMENT_MINIMAP;
	const ControlBarScheme *found = pieceStyleScheme( base, element );
	return p >= 0 && p < 3 ? colouredPiece( base, found, p ) : found;
}

const ControlBarScheme *ControlBarSchemeManager::pieceStyleScheme( const ControlBarScheme *base, Int element ) const
{
	const Int p = element - HUD_ELEMENT_MINIMAP;
	if( base == NULL || p < 0 || p >= 3 )
		return base;
	const AsciiString key = HudStyle_chosenKey( element );
	if( key.isEmpty() )
		return base;
	if( m_pieceCacheBase[ p ] == base && m_pieceCacheKey[ p ].compareNoCase( key ) == 0 )
		return m_pieceCache[ p ] ? m_pieceCache[ p ] : base;

	const ControlBarScheme *found = findStyleScheme( key, base->m_side );
	if( found == NULL && base->m_side.compareNoCase( "Observer" ) != 0 )
	{
		if( base->m_side.startsWithNoCase( "China" ) || base->m_side.compareNoCase( "Boss" ) == 0 )
			found = findStyleScheme( key, AsciiString( "China" ) );
		else if( base->m_side.startsWithNoCase( "GLA" ) )
			found = findStyleScheme( key, AsciiString( "GLA" ) );
		else
			found = findStyleScheme( key, AsciiString( "America" ) );
	}
	if( found == NULL )
		found = findStyleScheme( AsciiString( "FrostedGlass" ), base->m_side );		// (G430)
	m_pieceCacheBase[ p ] = base;
	m_pieceCacheKey[ p ] = key;
	m_pieceCache[ p ] = found;
	return found ? found : base;
}

void ControlBarSchemeManager::reapplyCurrentScheme( void )
{
	if( m_currentScheme )
		m_currentScheme->init();
}

//-----------------------------------------------------------------------------
/** (2026-12-11 G29) The bar colours (see BarColour above): a piece's scheme as it wears its colour. */
//-----------------------------------------------------------------------------
const ControlBarScheme *ControlBarSchemeManager::colouredPiece( const ControlBarScheme *base, const ControlBarScheme *found, Int piece ) const
{
	if( found == NULL || found == base || piece < 0 || piece >= BAR_PIECES || !barStyleTakesColour( found ) )
		return found;
	const BarColour colour = barColourOf( piece );
	if( colour.rgb < 0 )
		return found;
	for( size_t i = 0; i < m_colouredSchemes.size(); i++ )
		if( m_colouredSchemes[ i ].from == found && m_colouredSchemes[ i ].piece == piece )
			return m_colouredSchemes[ i ].scheme;

	// a copy of the style's scheme, the piece's pictures China's in its colour: its painting, and what init hands that piece
	// besides - the command bar its small buttons, the selection bar its logo's box, the level-up banner and the experience
	// bar.  The minimap's attack lamp and the general's (three-star) button stay as they are: the alarms recolour those
	// themselves, and the small slide buttons are made from the star button's pixels
	ControlBarScheme *scheme = NEW ControlBarScheme;
	*scheme = *found;
	scheme->m_animations.clear();
	Int turned = 0;
	for( Int layer = 0; layer < MAX_CONTROL_BAR_SCHEME_IMAGE_LAYERS; layer++ )
	{
		ControlBarScheme::ControlBarSchemeImageList copies;
		for( ControlBarScheme::ControlBarSchemeImageList::const_iterator it = found->m_layer[ layer ].begin();
				 it != found->m_layer[ layer ].end(); ++it )
		{
			if( *it == NULL )
				continue;
			ControlBarSchemeImage *copy = NEW ControlBarSchemeImage;
			*copy = **it;
			Image *own = barPictureOf( piece, ( *it )->m_image, colour, TRUE );
			if( own != NULL )
			{
				copy->m_image = own;
				++turned;
			}
			copies.push_back( copy );
		}
		scheme->m_layer[ layer ] = copies;
	}
	Image **pictures[ 24 ];
	Int count = 0;
	if( BAR_PIECE_ELEMENT[ piece ] == HUD_ELEMENT_COMMAND_BAR )
	{
		Image **own[] = { &scheme->m_optionsButtonEnable, &scheme->m_optionsButtonHightlited, &scheme->m_optionsButtonPushed,
			&scheme->m_optionsButtonDisabled, &scheme->m_idleWorkerButtonEnable, &scheme->m_idleWorkerButtonHightlited,
			&scheme->m_idleWorkerButtonPushed, &scheme->m_idleWorkerButtonDisabled, &scheme->m_buddyButtonEnable,
			&scheme->m_buddyButtonHightlited, &scheme->m_buddyButtonPushed, &scheme->m_buddyButtonDisabled,
			&scheme->m_beaconButtonEnable, &scheme->m_beaconButtonHightlited, &scheme->m_beaconButtonPushed,
			&scheme->m_beaconButtonDisabled };
		for( size_t i = 0; i < sizeof( own ) / sizeof( own[ 0 ] ); i++ )
			pictures[ count++ ] = own[ i ];
	}
	else if( BAR_PIECE_ELEMENT[ piece ] == HUD_ELEMENT_SELECTION_BAR )
	{
		Image **own[] = { &scheme->m_rightHUDImage, &scheme->m_genArrow, &scheme->m_expBarForeground };
		for( size_t i = 0; i < sizeof( own ) / sizeof( own[ 0 ] ); i++ )
			pictures[ count++ ] = own[ i ];
	}
	for( Int i = 0; i < count; i++ )
	{
		Image *own = barPictureOf( piece, *pictures[ i ], colour, FALSE );
		if( own != NULL )
		{
			*pictures[ i ] = own;
			++turned;
		}
	}
	ColouredScheme made;
	made.from = found;
	made.piece = piece;
	made.scheme = scheme;
	m_colouredSchemes.push_back( made );
	DEBUG_LOG(( "BAR COLOURS: %s worn by piece %d in its own colour: %d pictures China's, turned to #%06X\n", found->m_name.str(),
		piece, turned, colour.rgb ));
	return scheme;
}

Bool ControlBarSchemeManager::pieceTakesColour( Int element ) const
{
	const Int art = element == HUD_ELEMENT_TALKING_HEAD ? HUD_ELEMENT_MINIMAP : element;
	if( m_currentScheme == NULL || art < HUD_ELEMENT_MINIMAP || art > HUD_ELEMENT_SELECTION_BAR )
		return FALSE;
	const ControlBarScheme *found = pieceStyleScheme( m_currentScheme, art );
	return found != NULL && found != m_currentScheme && barStyleTakesColour( found );
}

Int ControlBarSchemeManager::pieceOwnRgb( Int ) const
{
	// what each side's own art shows most - its marks, its buttons: China's red, the GLA's green, America's blue
	const AsciiString side = m_currentScheme ? m_currentScheme->m_side : AsciiString::TheEmptyString;
	if( side.startsWithNoCase( "China" ) || side.compareNoCase( "Boss" ) == 0 )
		return 0xC51F1E;
	if( side.startsWithNoCase( "GLA" ) )
		return 0x487234;
	return 0x3E7EA3;
}

void ControlBarSchemeManager::updateColours( void )
{
	barTestUpdate();

	// a piece starting or stopping wearing a colour: the bar laid out again, so init hands its buttons the right pictures
	UnsignedInt pieces = 0;
	for( Int piece = 0; piece < 3; piece++ )
		if( pieceTakesColour( BAR_PIECE_ELEMENT[ piece ] ) && barColourOf( piece ).rgb >= 0 )
			pieces |= 1u << piece;
	if( pieces != m_colouredPieces )
	{
		DEBUG_LOG(( "BAR COLOURS: the pieces wearing colours of their own now %u (were %u): the bar laid out again\n", pieces,
			m_colouredPieces ));
		m_colouredPieces = pieces;
		reapplyCurrentScheme();
	}

	// each piece's own copies of the art written again when its colour changed, a tenth of a second apart while it changes
	if( TheHudImageRewrite == NULL )
		return;
	const UnsignedInt now = Clock_Milliseconds();
	for( Int piece = 0; piece < BAR_PIECES; piece++ )
	{
		const BarColour colour = barColourOf( piece );
		if( colour.rgb < 0 || now - theBarWrittenMs[ piece ] < BAR_WRITE_MS )
			continue;
		for( size_t s = 0; s < theBarSheets.size(); s++ )
		{
			BarSheet &sheet = theBarSheets[ s ];
			if( sheet.piece != piece || sheet.sheet == NULL || barSameColour( sheet.written, colour ) )
				continue;
			const UnsignedInt startMs = Clock_Milliseconds();
			if( sheet.used.hi.x <= sheet.used.lo.x || sheet.used.hi.y <= sheet.used.lo.y )
				continue;
			barPaint( *sheet.art, colour, sheet.pixels, sheet.used );
			const Bool written = TheHudImageRewrite( sheet.sheet, &sheet.pixels[ 0 ], sheet.art->width, sheet.art->height );
			sheet.written = colour;
			theBarWrittenMs[ piece ] = now;
			DEBUG_LOG(( "BAR COLOURS: piece %d's copy of '%s' %s #%06X (colour %d, shade %d%%) in %u ms\n", piece, sheet.art->file.str(),
				written ? "written in" : "COULD NOT be written in", colour.rgb, colour.hue, REAL_TO_INT_FLOOR( colour.shade * 100.0f + 0.5f ),
				Clock_Milliseconds() - startMs ));
		}
	}
}

//-----------------------------------------------------------------------------
void ControlBarSchemeManager::setControlBarSchemeByPlayerTemplate( const PlayerTemplate *pt, Bool useSmall)
{
	if(!pt)
		return;
	AsciiString side = pt->getSide();

	// if we don't have a side, set it to Observer shell
	if(side.isEmpty())
		side.set("Observer");
	// picked again every time, even for the side on screen: a new resolution can want a different
	// scheme for it (findSchemeForSide), and the multiplier below is the screen's
	// the squished bar keeps EA's pick: the side's Small scheme, and none ships, so "Default"
	AsciiString smallSide = side;
	smallSide.concat("Small");
	// a side with no bar of its own wears its country's or America's (findSchemeForFaction)
	ControlBarScheme *tempScheme = useSmall ? findSchemeForSide( smallSide ) : findSchemeForFaction( side );
	if(tempScheme)
	{
		DEBUG_LOG(("setControlBarSchemeByPlayer gave side %s the scheme of %s\n", side.str(), tempScheme->m_side.str()));
		m_multiplyer.x = TheDisplay->getWidth() / (Real)tempScheme->m_ScreenCreationRes.x;
		m_multiplyer.y = TheDisplay->getHeight() / (Real)tempScheme->m_ScreenCreationRes.y;
		m_currentScheme = tempScheme;
	}
	else
		m_currentScheme = findControlBarScheme("Default");
	m_currentScheme->init();
}
//-----------------------------------------------------------------------------
void ControlBarSchemeManager::setControlBarSchemeByPlayer(Player *p)
{
	GameWindow *communicatorButton = TheWindowManager->winGetWindowFromId( NULL, NAMEKEY("ControlBar.wnd:PopupCommunicator") );
	if (communicatorButton && TheControlBar)
	{
		if (TheRecorder->isMultiplayer())
			TheControlBar->setControlCommand(communicatorButton, TheControlBar->findCommandButton("NonCommand_Communicator") );
		else
			TheControlBar->setControlCommand(communicatorButton, TheControlBar->findCommandButton("NonCommand_BriefingHistory") );
	}

	if(!p)
		return;
	AsciiString side = p->getSide();

	// if we don't have a side, set it to Observer shell
	if(side.isEmpty())
		side.set("Observer");
	// picked again every time, even for the side on screen: a new resolution can want a different
	// scheme for it (findSchemeForSide), and the multiplier below is the screen's
	// the neutral and civilian players are of no country, and wear America's
	m_currentScheme = findSchemeForFaction( side );
	DEBUG_LOG(("setControlBarSchemeByPlayer gave side %s the scheme of %s\n", side.str(), m_currentScheme->m_side.str()));
	m_multiplyer.x = TheDisplay->getWidth() / (Real)m_currentScheme->m_ScreenCreationRes.x;
	m_multiplyer.y = TheDisplay->getHeight() / (Real)m_currentScheme->m_ScreenCreationRes.y;
	m_currentScheme->init();
}


//-----------------------------------------------------------------------------
// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
static void animSlideRight( ControlBarSchemeAnimation *anim )
{
	if(!anim->m_animImage || (anim->m_animDuration == 0))
		return;

	UnsignedInt currentFrame = anim->getCurrentFrame();
	ICoord2D startPos = anim->getStartPos();
	// if we're at the end, bring us to the beginning
	if(currentFrame == anim->m_animDuration)
	{
		anim->m_animImage->m_position.x = startPos.x;
		anim->m_animImage->m_position.y = startPos.y;
		anim->setCurrentFrame( 0 );
		return;
	}
	else if(currentFrame == 0)
	{
		// if we're at the beginning, save off the start position
		startPos.x = anim->m_animImage->m_position.x;
		startPos.y = anim->m_animImage->m_position.y;
		anim->setStartPos(startPos);
	}
	
	// now lets animate this bad boy!
	
	// now increment the frame
	currentFrame++;
	anim->setCurrentFrame(currentFrame);

	// now lets find what position we should be at.
	anim->m_animImage->m_position.x = startPos.x + (((anim->m_finalPos.x - startPos.x) * currentFrame) / anim->m_animDuration);


}

