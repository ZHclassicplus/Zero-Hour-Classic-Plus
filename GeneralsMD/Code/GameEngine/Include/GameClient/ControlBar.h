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

// FILE: ControlBar.h /////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, March 2002
// Desc:   Context sensitive command interface
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __CONTROLBAR_H_
#define __CONTROLBAR_H_

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////
#include "Common/AudioEventRTS.h"
#include "Common/CommandStore.h"
#include "Common/GameType.h"
#include "Common/LogicThread.h"
#include "Common/Overridable.h"
#include "Common/Science.h"
#include "GameClient/Color.h"
#include "Common/BitFlags.h"
#include "GameLogic/WeaponBonusConditionFlags.h"
#include "GameLogic/WeaponSetFlags.h"

#include <functional>

// FORWARD REFERENCES /////////////////////////////////////////////////////////////////////////////
class Drawable;
class GameWindow;
class Image;
class Object;
class ThingTemplate;
class WeaponTemplate;
class WeaponBonus;
class SpecialPowerTemplate;
class WindowVideoManager;
class WindowVideoManager;
class AnimateWindowManager;
class GameWindow;
class WindowLayout;
class Player;
class PlayerTemplate;
class AudioEventRTS;
class ControlBarSchemeManager;
class GameFont;
class UpgradeTemplate;
class ProductionUpdateInterface;
class GameWindowTransitionsHandler;
class DisplayString;

enum ProductionID : Int;

enum CommandSourceType : Int;
enum ProductionType : Int;
enum GadgetGameMessage : Int;
enum ScienceType : Int;
enum TimeOfDay : Int;
enum RadiusCursorType : Int;

//-------------------------------------------------------------------------------------------------
/** Command options */
//-------------------------------------------------------------------------------------------------
enum CommandOption : Int
{
	COMMAND_OPTION_NONE					= 0x00000000,
	NEED_TARGET_ENEMY_OBJECT		= 0x00000001, // command now needs user to select enemy target
	NEED_TARGET_NEUTRAL_OBJECT	= 0x00000002, // command now needs user to select neutral target
	NEED_TARGET_ALLY_OBJECT			= 0x00000004, // command now needs user to select ally target
#ifdef ALLOW_SURRENDER
	NEED_TARGET_PRISONER				= 0x00000008, // needs user to now select prisoner object
#endif
	ALLOW_SHRUBBERY_TARGET			= 0x00000010, // allow neutral shrubbery as a target
	NEED_TARGET_POS							= 0x00000020, // command now needs user to select target position
	NEED_UPGRADE								= 0x00000040, // command requires upgrade to be enabled
	NEED_SPECIAL_POWER_SCIENCE	= 0x00000080, // command requires a science in the special power specified
	OK_FOR_MULTI_SELECT					= 0x00000100, // command is ok to show when multiple objects selected
	CONTEXTMODE_COMMAND					= 0x00000200, // a context sensitive command mode that requires code to determine whether cursor is valid or not.
	CHECK_LIKE									= 0x00000400, // dynamically change the UI element push button to be "check like"
	ALLOW_MINE_TARGET						= 0x00000800, // allow (land)mines as a target
	ATTACK_OBJECTS_POSITION			=	0x00001000, // for weapons that need an object target but attack the position indirectly (like burning trees)
	OPTION_ONE									= 0x00002000, // User data -- option 1
	OPTION_TWO									= 0x00004000,	// User data -- option 2
	OPTION_THREE								= 0x00008000,	// User data -- option 3
	NOT_QUEUEABLE								= 0x00010000,	// Option not build queueable meaning you can only build it when queue is empty!
	SINGLE_USE_COMMAND					= 0x00020000, // Once used, it can never be used again!
	COMMAND_FIRED_BY_SCRIPT			= 0x00040000, // Used only by code to tell special powers that they have been fired by a script.
	SCRIPT_ONLY									= 0x00080000, // Only a script can use this command (not by users)
	IGNORES_UNDERPOWERED				= 0x00100000, // this button isn't disabled if its object is merely underpowered
	USES_MINE_CLEARING_WEAPONSET= 0x00200000,	// uses the special mine-clearing weaponset, even if not current
	CAN_USE_WAYPOINTS						= 0x00400000, // button has option to use a waypoint path
	MUST_BE_STOPPED							= 0x00800000, // Unit must be stopped in order to be able to use button.

	NUM_COMMAND_OPTIONS						// keep this last
};

#ifdef DEFINE_COMMAND_OPTION_NAMES
static const char *TheCommandOptionNames[] = 
{
	"NEED_TARGET_ENEMY_OBJECT",
	"NEED_TARGET_NEUTRAL_OBJECT",
	"NEED_TARGET_ALLY_OBJECT",
#ifdef ALLOW_SURRENDER
	"NEED_TARGET_PRISONER",
#else
	"unused-reserved",
#endif
	"ALLOW_SHRUBBERY_TARGET",
	"NEED_TARGET_POS",
	"NEED_UPGRADE",
	"NEED_SPECIAL_POWER_SCIENCE",
	"OK_FOR_MULTI_SELECT",
	"CONTEXTMODE_COMMAND",
	"CHECK_LIKE",
	"ALLOW_MINE_TARGET",
	"ATTACK_OBJECTS_POSITION",
	"OPTION_ONE",
	"OPTION_TWO",
	"OPTION_THREE",
	"NOT_QUEUEABLE",
	"SINGLE_USE_COMMAND",
	"---DO-NOT-USE---", //COMMAND_FIRED_BY_SCRIPT
	"SCRIPT_ONLY",
	"IGNORES_UNDERPOWERED",
	"USES_MINE_CLEARING_WEAPONSET",
	"CAN_USE_WAYPOINTS",
	"MUST_BE_STOPPED",

	NULL
};
#endif  // end DEFINE_COMMAND_OPTION_NAMES

// convenient bit masks to group some command options together
const UnsignedInt COMMAND_OPTION_NEED_TARGET = 
					NEED_TARGET_ENEMY_OBJECT |
					NEED_TARGET_NEUTRAL_OBJECT |
					NEED_TARGET_ALLY_OBJECT |
					NEED_TARGET_POS |
					CONTEXTMODE_COMMAND;

const UnsignedInt COMMAND_OPTION_NEED_OBJECT_TARGET =
					NEED_TARGET_ENEMY_OBJECT |
					NEED_TARGET_NEUTRAL_OBJECT |
					NEED_TARGET_ALLY_OBJECT;

//-------------------------------------------------------------------------------------------------
/** These are the list of commands that can be assigned to buttons that will appear
	* in the context sensitive GUI for a selected unit.  Not all commands are available
	* on all units, in fact, many commands are for a particular single command.  It will
	* be up to the command GUI to translate the command assigned to a button into the
	* appropriate game command and get it across the network to the game logic to perform the
	* actual command logic 
	*
	* IMPORTANT: Make sure the GUICommandType enum and the TheGuiCommandNames[] have the same
	*						 entries in the same order */
//-------------------------------------------------------------------------------------------------
enum GUICommandType : Int
{
	GUI_COMMAND_NONE = 0,									///< invalid command
	GUI_COMMAND_DOZER_CONSTRUCT,					///< dozer construct
	GUI_COMMAND_DOZER_CONSTRUCT_CANCEL,		///< cancel a dozer construction process
	GUI_COMMAND_UNIT_BUILD,								///< build a unit
	GUI_COMMAND_CANCEL_UNIT_BUILD,				///< cancel a unit build
	GUI_COMMAND_PLAYER_UPGRADE,						///< put an upgrade that applies to the player in the queue
	GUI_COMMAND_OBJECT_UPGRADE,						///< put an object upgrade in the queue
	GUI_COMMAND_CANCEL_UPGRADE,						///< cancel an upgrade
	GUI_COMMAND_ATTACK_MOVE,							///< attack move command
	GUI_COMMAND_GUARD,										///< guard command
	GUI_COMMAND_GUARD_WITHOUT_PURSUIT,		///< guard command, no pursuit out of guard area
	GUI_COMMAND_GUARD_FLYING_UNITS_ONLY,	///< guard command, ignore nonflyers
	GUI_COMMAND_STOP,											///< stop moving
	GUI_COMMAND_WAYPOINTS,								///< create a set of waypoints for this unit
	GUI_COMMAND_EXIT_CONTAINER,						///< an inventory box for a container like a structure or transport
	GUI_COMMAND_EVACUATE,									///< dump all our contents
	GUI_COMMAND_EXECUTE_RAILED_TRANSPORT,	///< execute railed transport sequence
	GUI_COMMAND_BEACON_DELETE,						///< delete a beacon
	GUI_COMMAND_SET_RALLY_POINT,					///< set rally point for a structure
	GUI_COMMAND_SELL,											///< sell a structure
	GUI_COMMAND_FIRE_WEAPON,							///< fire a weapon
	GUI_COMMAND_SPECIAL_POWER,						///< do a special power
	GUI_COMMAND_PURCHASE_SCIENCE,					///< purchase science
	GUI_COMMAND_HACK_INTERNET,						///< gain income from the ether (by hacking the internet)
	GUI_COMMAND_TOGGLE_OVERCHARGE,				///< Overcharge command for power plants
#ifdef ALLOW_SURRENDER
	GUI_COMMAND_POW_RETURN_TO_PRISON,			///< POW Truck, return to prison
#endif
	GUI_COMMAND_COMBATDROP,								///< rappel contents to ground or bldg
	GUI_COMMAND_SWITCH_WEAPON,						///< switch weapon use

	//Context senstive command modes
	GUICOMMANDMODE_HIJACK_VEHICLE,
	GUICOMMANDMODE_CONVERT_TO_CARBOMB,
	GUICOMMANDMODE_SABOTAGE_BUILDING,
#ifdef ALLOW_SURRENDER
	GUICOMMANDMODE_PICK_UP_PRISONER,			///< POW Truck assigned to pick up a specific prisoner
#endif

	// context-insensitive command mode(s)
	GUICOMMANDMODE_PLACE_BEACON,

	GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT,			///< do a special power from localPlayer's command center, regardless of selection
	GUI_COMMAND_SPECIAL_POWER_CONSTRUCT,					///< do a special power using the construct building interface
	GUI_COMMAND_SPECIAL_POWER_CONSTRUCT_FROM_SHORTCUT, ///< do a shortcut special power using the construct building interface
	
	GUI_COMMAND_SELECT_ALL_UNITS_OF_TYPE,
	GUI_COMMAND_FORCE_ATTACK,							///< arm force-fire; the next click attacks whatever is under the pointer

	// add more commands here, don't forget to update the string command list below too ...

	GUI_COMMAND_NUM_COMMANDS							// keep this last
};

#ifdef DEFINE_GUI_COMMMAND_NAMES
static const char *TheGuiCommandNames[] = 
{
	"NONE",
	"DOZER_CONSTRUCT",
	"DOZER_CONSTRUCT_CANCEL",
	"UNIT_BUILD",
	"CANCEL_UNIT_BUILD",
	"PLAYER_UPGRADE",
	"OBJECT_UPGRADE",
	"CANCEL_UPGRADE",
	"ATTACK_MOVE",
	"GUARD",
	"GUARD_WITHOUT_PURSUIT",
	"GUARD_FLYING_UNITS_ONLY",
	"STOP",
	"WAYPOINTS",
	"EXIT_CONTAINER",
	"EVACUATE",
	"EXECUTE_RAILED_TRANSPORT",
	"BEACON_DELETE",
	"SET_RALLY_POINT",
	"SELL",
	"FIRE_WEAPON",
	"SPECIAL_POWER",
	"PURCHASE_SCIENCE",
	"HACK_INTERNET",
	"TOGGLE_OVERCHARGE",
#ifdef ALLOW_SURRENDER
	"POW_RETURN_TO_PRISON",
#endif
	"COMBATDROP",
	"SWITCH_WEAPON",
	"HIJACK_VEHICLE",
	"CONVERT_TO_CARBOMB",
	"SABOTAGE_BUILDING",
#ifdef ALLOW_SURRENDER
	"PICK_UP_PRISONER",
#endif
	"PLACE_BEACON",
	"SPECIAL_POWER_FROM_SHORTCUT",
	"SPECIAL_POWER_CONSTRUCT",					
	"SPECIAL_POWER_CONSTRUCT_FROM_SHORTCUT", 
	"SELECT_ALL_UNITS_OF_TYPE",
	"FORCE_ATTACK",

	NULL
};
#endif  // end DEFINE_GUI_COMMAND_NAMES

enum CommandButtonMappedBorderType
{
	COMMAND_BUTTON_BORDER_NONE = 0,
	COMMAND_BUTTON_BORDER_BUILD,
	COMMAND_BUTTON_BORDER_UPGRADE,
	COMMAND_BUTTON_BORDER_ACTION,
	COMMAND_BUTTON_BORDER_SYSTEM,

	COMMAND_BUTTON_BORDER_COUNT // keep this last
};

static const LookupListRec CommandButtonMappedBorderTypeNames[] = 
{
	{ "NONE",					COMMAND_BUTTON_BORDER_NONE },
	{ "BUILD",				COMMAND_BUTTON_BORDER_BUILD },
	{ "UPGRADE",			COMMAND_BUTTON_BORDER_UPGRADE },
	{ "ACTION",				COMMAND_BUTTON_BORDER_ACTION },
	{ "SYSTEM",				COMMAND_BUTTON_BORDER_SYSTEM },
	
	{ NULL, 0	}// keep this last!
};
//-------------------------------------------------------------------------------------------------
/** Command buttons are used to load the buttons we place on throughout the command bar 
	* interface in different context sensitive windows depending on the situation and
	* type of the object selected */
//-------------------------------------------------------------------------------------------------
class CommandButton : public Overridable
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( CommandButton, "CommandButton" );

public:

	CommandButton( void );
	// virtual destructor prototype provided by MemoryPoolObject

	/// INI parsing
	const FieldParse *getFieldParse() const { return s_commandButtonFieldParseTable; }
	static const FieldParse s_commandButtonFieldParseTable[];		///< the parse table
	static void parseCommand( INI* ini, void *instance, void *store, const void *userData );

	Bool isContextCommand() const;									///< determines if this is a context sensitive command.
	Bool isValidRelationshipTarget(Relationship r) const;
	Bool isValidObjectTarget(const Player* sourcePlayer, const Object* targetObj) const;
	Bool isValidObjectTarget(const Object* sourceObj, const Object* targetObj) const;
	Bool isValidObjectTarget(const Drawable* source, const Drawable* target) const;
	
	// Note: It is perfectly valid for either (or both!) of targetObj and targetLocation to be NULL.
	// This is a convenience function to make several calls to other functions.
	Bool isValidToUseOn(const Object *sourceObj, const Object *targetObj, const Coord3D *targetLocation, CommandSourceType commandSource) const;
	Bool isReady(const Object *sourceObj) const;

	const AsciiString& getName() const { return m_name; }
	const AsciiString& getCursorName() const { return m_cursorName; }
	const AsciiString& getInvalidCursorName() const { return m_invalidCursorName; }
	const AsciiString& getTextLabel() const { return m_textLabel; }
	const AsciiString& getDescriptionLabel() const { return m_descriptionLabel; }
	const AsciiString& getPurchasedLabel() const { return m_purchasedLabel; }
	const AsciiString& getConflictingLabel() const { return m_conflictingLabel; }
	const AudioEventRTS* getUnitSpecificSound() const { return &m_unitSpecificSound; }

	GUICommandType getCommandType() const { return m_command; }
	UnsignedInt getOptions() const { return m_options; }
	OVERRIDE<ThingTemplate> getThingTemplate() const { return m_thingTemplate; }
	const UpgradeTemplate* getUpgradeTemplate() const { return m_upgradeTemplate; }
	const SpecialPowerTemplate* getSpecialPowerTemplate() const { return m_specialPower; }
	RadiusCursorType getRadiusCursorType() const { return m_radiusCursor; }
	WeaponSlotType getWeaponSlot() const { return m_weaponSlot; }
	Int getMaxShotsToFire() const { return m_maxShotsToFire; }
	const ScienceVec& getScienceVec() const { return m_science; }
	CommandButtonMappedBorderType getCommandButtonMappedBorderType() const { return m_commandButtonBorder; }
	const Image* getButtonImage() const { return m_buttonImage;	}
	void cacheButtonImage();

	GameWindow* getWindow() const { return m_window;	}
	Int getFlashCount() const { return m_flashCount; }

	const CommandButton* getNext() const { return m_next; }

	void setName(const AsciiString& n) { m_name = n; }

	void setButtonImage( const Image *image ) { m_buttonImage = image; }

	// bleah. shouldn't be const, but is. sue me. (srj)
	void copyImagesFrom( const CommandButton *button, Bool markUIDirtyIfChanged ) const;
	
	// bleah. shouldn't be const, but is. sue me. (Kris) -snork!
	void copyButtonTextFrom( const CommandButton *button, Bool shortcutButton, Bool markUIDirtyIfChanged ) const;

	// bleah. shouldn't be const, but is. sue me. (srj)
	void setFlashCount(Int c) const { LOGIC_CENSUS( CENSUS_CONTROLBAR ); m_flashCount = c; }
	
	// only for ControlBar!
	void friend_addToList(CommandButton** list) {	m_next = *list;	*list = this; }
	void friend_setCommandType(GUICommandType c) { m_command = c; }
	void friend_setBorderType(CommandButtonMappedBorderType t) { m_commandButtonBorder = t; }
	CommandButton* friend_getNext() { return m_next; }

private:
	AsciiString										m_name;												///< template name
	GUICommandType								m_command;										///< type of command this button 
	CommandButton*								m_next;
	UnsignedInt										m_options;										///< command options (see CommandOption enum)
	const ThingTemplate*					m_thingTemplate;							///< for commands that use thing templates in command data
	const UpgradeTemplate*				m_upgradeTemplate;						///< for commands that use upgrade templates in command data
	const SpecialPowerTemplate*		m_specialPower;								///< actual special power template
	RadiusCursorType							m_radiusCursor;								///< radius cursor, if any
	AsciiString										m_cursorName;									///< cursor name for placement (NEED_TARGET_POS) or valid version (CONTEXTMODE_COMMAND)
	AsciiString										m_invalidCursorName;					///< cursor name for invalid version

	// bleah. shouldn't be mutable, but is. sue me. (Kris) -snork!
	mutable AsciiString										m_textLabel;									///< string manager text label
	mutable AsciiString										m_descriptionLabel;						///< The description of the current command, read in from the ini
	
	AsciiString										m_purchasedLabel;							///< Description for the current command if it has already been purchased.
	AsciiString										m_conflictingLabel;						///< Description for the current command if it can't be selected due to multually-exclusive choice.
	WeaponSlotType								m_weaponSlot;									///< for commands that refer to a weapon slot
	Int														m_maxShotsToFire;							///< for commands that fire weapons
	ScienceVec										m_science;										///< actual science
	CommandButtonMappedBorderType	m_commandButtonBorder;
	AsciiString										m_buttonImageName;
	GameWindow*										m_window;											///< used during the run-time assignment of a button to a gadget button window
	AudioEventRTS									m_unitSpecificSound;					///< Unit sound played whenever button is clicked.

	// bleah. shouldn't be mutable, but is. sue me. (srj)
	mutable const Image*					m_buttonImage;								///< button image
	// bleah. shouldn't be mutable, but is. sue me. (srj)
	mutable Int										m_flashCount;                 ///< the number of times a cameo is supposed to flash

};

//-------------------------------------------------------------------------------------------------
/** Command sets are collections of configurable command buttons.  They are used in the
	* command context sensitive window in the battle user interface */
//-------------------------------------------------------------------------------------------------
//
// How many units one click on a build button queues, and how many a right-click takes back out.
// Shift is five, control is twenty, the two together mean "as many as will go" - the queue is nine
// deep by default and the batch loop stops on its own at a full queue or an empty bank, so the
// third rung fills every selected factory and spends whatever is left.
//
enum { SHIFT_BUILD_QUEUE_COUNT = 5 };
enum { CTRL_BUILD_QUEUE_COUNT = 20 };
enum { CTRL_SHIFT_BUILD_QUEUE_COUNT = 100 };

// the count the modifiers currently held ask for; 1 with nothing held
Int getBuildBatchCount( void );

// how deep a producer's queue may go from the bar: its own MaxQueueEntries, and no deeper than
// the nine queue buttons that show it
UnsignedInt getQueueCap( const ProductionUpdateInterface *pu );

enum { MAX_COMMANDS_PER_SET = 18 };  // user interface max is 14 (but internally it's 18 for script only buttons!)

/** The command grid, six places across and three down, read along the rows.  A place is its key:
	* COMMAND_SLOTnn is bound to place nn - 1, Q W E R T Y over A S D F G H over Z X C V B N as shipped.
	* See ControlBar_commandPlaces. */
enum CommandPlace
{
	COMMAND_PLACE_Q = 0,
	COMMAND_PLACE_W,
	COMMAND_PLACE_E,
	COMMAND_PLACE_R,
	COMMAND_PLACE_T,
	COMMAND_PLACE_Y,
	COMMAND_PLACE_A,
	COMMAND_PLACE_S,
	COMMAND_PLACE_D,
	COMMAND_PLACE_F,
	COMMAND_PLACE_G,
	COMMAND_PLACE_H,
	COMMAND_PLACE_Z,
	COMMAND_PLACE_X,
	COMMAND_PLACE_C,
	COMMAND_PLACE_V,
	COMMAND_PLACE_B,
	COMMAND_PLACE_N,
	COMMAND_PLACE_COUNT,
	COMMAND_PLACE_COLUMNS = 6,

	// the owner's fixed places, 2026-09-28: a unit's orders under the left hand, a building's on the right
	COMMAND_PLACE_ATTACK = COMMAND_PLACE_A,
	COMMAND_PLACE_STOP = COMMAND_PLACE_S,
	COMMAND_PLACE_ATTACK_MOVE = COMMAND_PLACE_D,
	COMMAND_PLACE_EJECT = COMMAND_PLACE_Z,		///< a transport's passengers out, or a building's garrison
	COMMAND_PLACE_GUARD = COMMAND_PLACE_X,
	COMMAND_PLACE_HOLD = COMMAND_PLACE_C,
	COMMAND_PLACE_MOVE = COMMAND_PLACE_V,
	COMMAND_PLACE_RALLY = COMMAND_PLACE_B,
	COMMAND_PLACE_SELL = COMMAND_PLACE_N,
	COMMAND_PLACE_CLEAR_MINES = COMMAND_PLACE_N,	///< a dozer's or worker's
	COMMAND_PLACE_FAKE_STRUCTURES = COMMAND_PLACE_H,	///< the GLA worker's switch to and from the fakes, the end of the defense row
	COMMAND_PLACE_EXPLOSIVE = COMMAND_PLACE_B			///< the Demolition worker's suicide charge
};

/** The place a command button always stands at by its name, -1 for none: the worker's three, which
	* share a command type with things that flow.  See ControlBar_commandPlaces. */
Int ControlBar_namedCommandPlace( const char *buttonName );

/** What a command button is for, which picks its row on the grid.  See ControlBar_commandPlaces. */
enum CommandGroup
{
	COMMAND_GROUP_PRODUCTION = 0,	///< a unit to train, or a structure that makes units (a factory, a command center, a fake)
	COMMAND_GROUP_DEFENSE,				///< a base defense to build
	COMMAND_GROUP_UTILITY,				///< any other structure to build: power, supply, tech, superweapons
	COMMAND_GROUP_ABILITY,				///< upgrades, special powers, weapon switches and the rest
	COMMAND_GROUP_PASSENGER				///< one passenger's way out of a transport or bunker
};

/** The group of a command button; GUI_COMMAND_DOZER_CONSTRUCT reads the structure's KindOf. */
Int ControlBar_commandGroup( const class CommandButton *command );

/** Where each of `count` command slots stands: `types` is what each slot holds, GUI_COMMAND_NONE for
	* an empty one, `groups` its CommandGroup, `pinned` a place a slot's button always takes by name or
	* -1, and `places` gets a CommandPlace for each or -1.  Pinned buttons, stop, attack move, guard,
	* evacuate, rally point and sell go to their own places.  A set with an attack move has attack, hold
	* position and move too, keys no command set has a button for, so their places are kept for them;
	* the return is TRUE then.  Passengers gather in the bottom right corner.  The rest go by rows, the
	* owner's of 2026-09-30: production along Q, defenses along A, other structures along Z, and
	* abilities along Q, or along A under a set's production.  A row fills left to right in slot order;
	* what does not fit goes on in the next row down with room, then in the rows above. */
Bool ControlBar_commandPlaces( const Int *types, const Int *groups, const Int *pinned, Int count, Int *places );

/** The page's keys past attack, hold position and move, which no command set has a button for either. */
enum OrderKeyExtra
{
	ORDER_KEY_STANCE = 0,		///< aggressive or defensive, for one that attack moves
	ORDER_KEY_EXTRAS
};

/** Where the ORDER_KEY_EXTRAS keys stand once `count` slots are at `places` (ControlBar_commandPlaces'
	* answer, `fights` its return), or -1 for a key that is not offered or finds no room.  They come
	* after every button, so none of them moves one.  Each has its own place, the stance H; one that
	* finds its own taken goes on B, then N, then the first free place in reading order. */
void ControlBar_orderKeyPlaces( const Int *places, Int count, Bool fights, Int *keys );
enum { MAX_RIGHT_HUD_UPGRADE_CAMEOS = 5};
enum { MAX_MULTI_SELECT_GROUPS = 36 };	///< unit types a multi-selection tells apart (6x6 grid)
enum { 
			 MAX_PURCHASE_SCIENCE_RANK_1 = 4,
			 MAX_PURCHASE_SCIENCE_RANK_3 = 15,
			 MAX_PURCHASE_SCIENCE_RANK_8 = 4,
			};
//
// GeneralsExpPoints.wnd lays the promotion screen out in five columns: the 1 point row across the
// top (x 247, 315, 383, 451), the 3 point block three deep under it (the same four x plus 520) and
// the 5 point row along the bottom.  So Rank3Number0..2 sit in the first column, 3..5 in the
// second, and a column is one science chain read top to bottom.
//
enum { PURCHASE_SCIENCE_COLUMNS = 5 };
enum { PURCHASE_SCIENCE_RANK_3_PER_COLUMN = 3 };
enum { PURCHASE_SCIENCE_COLUMN_DEPTH = 1 + PURCHASE_SCIENCE_RANK_3_PER_COLUMN + 1 };
enum { MAX_STRUCTURE_INVENTORY_BUTTONS = 10 }; // there are this many physical buttons in "inventory" windows for structures
enum { MAX_BUILD_QUEUE_BUTTONS = 9 };// physical button count for the build queue
enum { MAX_SPECIAL_POWER_SHORTCUTS = 11};
enum { SPECIAL_POWER_SHORTCUT_COLS = 3 };	///< general's powers side by side in one row; the rest wrap upward
class CommandSet : public Overridable
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( CommandSet, "CommandSet" )

public:

	CommandSet( const AsciiString& name );
	// virtual destructor prototype provided by MemoryPoolObject

	const AsciiString& getName() const { return m_name; }
	const CommandButton* getCommandButton(Int i) const;

	// only for the control bar.
	CommandSet* friend_getNext() { return m_next; }
	const FieldParse* friend_getFieldParse() const { return m_commandSetFieldParseTable; }
	void friend_addToList(CommandSet** listHead);
	void friend_clearCommands();

private:

	static const FieldParse m_commandSetFieldParseTable[];		///< the parse table
	static void parseCommandButton( INI* ini, void *instance, void *store, const void *userData );

	AsciiString m_name;															  ///< name of this command set
	const CommandButton *m_command[ MAX_COMMANDS_PER_SET ]; ///< the set of command buttons that make this set

	CommandSet *m_next;

};

//-------------------------------------------------------------------------------------------------
/** The Side selece window data is used to animate on the proper generals select */
//-------------------------------------------------------------------------------------------------
class SideSelectWindowData
{
public:
	SideSelectWindowData(void)
	{
		//Added By Sadullah Nader
		//Initializations
		generalSpeak = NULL;
		m_currColor = 0;
		m_gereralsNameWin = NULL;
		m_lastTime = 0;
		m_pTemplate = NULL;
		m_sideNameWin = NULL;
		m_startTime = 0;
		m_state = 0;
		m_upgradeImage1 = NULL;
		m_upgradeImage1Win = NULL;
		m_upgradeImage2 = NULL;
		m_upgradeImage2Win = NULL;
		m_upgradeImage3 = NULL;
		m_upgradeImage3Win = NULL;
		m_upgradeImage4 = NULL;
		m_upgradeImage4Win = NULL;
		m_upgradeImageSize.x = m_upgradeImageSize.y = 0;

		m_upgradeLabel1Win = NULL;
		m_upgradeLabel2Win = NULL;
		m_upgradeLabel3Win = NULL;
		m_upgradeLabel4Win = NULL;
		sideWindow = NULL;
		//
	}
	~SideSelectWindowData(void);
	
	void init( ScienceType science, GameWindow *control );
	void reset( void );
	void update( void );
	void draw( void );

	GameWindow *sideWindow;
	GameWindow *m_animWindowWin;
	AudioEventRTS *generalSpeak;
private:
	enum
	{
		STATE_NONE = 0,
		STATE_1,
		STATE_2,
		STATE_3,
		STATE_4,
		STATE_5,
		STATE_6
	};

	const PlayerTemplate *m_pTemplate;

	GameWindow *m_gereralsNameWin;
	GameWindow *m_sideNameWin;

	
	GameWindow *m_upgradeLabel1Win;
	GameWindow *m_upgradeLabel2Win;
	GameWindow *m_upgradeLabel3Win;
	GameWindow *m_upgradeLabel4Win;

	GameWindow *m_upgradeImage1Win;
	GameWindow *m_upgradeImage2Win;
	GameWindow *m_upgradeImage3Win;
	GameWindow *m_upgradeImage4Win;
	
	Image *m_upgradeImage1;
	Image *m_upgradeImage2;
	Image *m_upgradeImage3;
	Image *m_upgradeImage4;

	IRegion2D m_leftLineFromButton;
	IRegion2D m_rightLineFromButton;
	
	IRegion2D m_upgradeLine1a;
	IRegion2D m_upgradeLine2a;
	IRegion2D m_upgradeLine3a;
	IRegion2D m_upgradeLine4a;

	IRegion2D m_upgradeLine1;
	IRegion2D m_upgradeLine2;
	IRegion2D m_upgradeLine3;
	IRegion2D m_upgradeLine4;
	
	IRegion2D m_upgradeLine1MidReg;
	IRegion2D m_upgradeLine2MidReg;
	IRegion2D m_upgradeLine3MidReg;
	IRegion2D m_upgradeLine4MidReg;

	IRegion2D m_upgrade1Clip;
	IRegion2D m_upgrade2Clip;
	IRegion2D m_upgrade3Clip;
	IRegion2D m_upgrade4Clip;

	Color m_currColor;
	ICoord2D m_line1End;
	ICoord2D m_line2End;

	
	ICoord2D m_upgradeLine1Mid;
	ICoord2D m_upgradeLine2Mid;
	ICoord2D m_upgradeLine3Mid;
	ICoord2D m_upgradeLine4Mid;
	
	ICoord2D m_upgradeLine1End;
	ICoord2D m_upgradeLine2End;
	ICoord2D m_upgradeLine3End;
	ICoord2D m_upgradeLine4End;

	ICoord2D m_upgradeImagePos1;
	ICoord2D m_upgradeImagePos2;
	ICoord2D m_upgradeImagePos3;
	ICoord2D m_upgradeImagePos4;

	ICoord2D m_upgradeImageSize;

	Int m_state;
	UnsignedInt m_lastTime;
	UnsignedInt m_startTime;
};

//-------------------------------------------------------------------------------------------------
/** A command bar context is a window or set of windows that make up a context sensitive
	* display of commands and information to the user based on what objects are selected
	* and their capabilities */
//-------------------------------------------------------------------------------------------------
enum ControlBarContext
{
	CB_CONTEXT_NONE,									///< default view for center bar and portrait window
//	CB_CONTEXT_PURCHASE_SCIENCE,
	CB_CONTEXT_COMMAND,								///< set of commands (attack-move,stop,deploy etc)
	CB_CONTEXT_STRUCTURE_INVENTORY,		///< garrisonable building inventory interface
	CB_CONTEXT_BEACON,								///< beacon interface
	CB_CONTEXT_UNDER_CONSTRUCTION,		///< building under construction
	CB_CONTEXT_MULTI_SELECT,					///< for when we have multiple objects selected
	CB_CONTEXT_OBSERVER_INFO,					///< for when we want to populate the player info
	CB_CONTEXT_OBSERVER_LIST,					///< for when we want to update the observer list
	CB_CONTEXT_OCL_TIMER,							///< Countdown for OCL spewers

	NUM_CB_CONTEXTS
};

//-------------------------------------------------------------------------------------------------
/** Context parents, are parent windows in the control bar interface that are the key
	* parts we care about to make the whole interface a context sensitive one.  We will
	* hide and un-hide these windows and their interface controls in order to make
	* the control bar context sensitive to the object that is selected */
//-------------------------------------------------------------------------------------------------
enum ContextParent
{
	CP_MASTER,									///< *The* control bar window as a whole
	CP_PURCHASE_SCIENCE,
	CP_COMMAND,									///< configurable command buttons parent
	CP_BUILD_QUEUE,							///< build queue parent
	CP_BEACON,									///< beacon parent
	CP_UNDER_CONSTRUCTION,			///< building under construction parent
	CP_OBSERVER_INFO,						///< Observer Info window parent
	CP_OBSERVER_LIST,						///< Observer player list parent
	CP_OCL_TIMER,								///< Countdown for OCL spewers

	NUM_CONTEXT_PARENTS
};

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
enum CBCommandStatus
{
	CBC_COMMAND_NOT_USED = 0,		///< gui control message was *not* used
	CBC_COMMAND_USED						///< gui control message was used
};

// ------------------------------------------------------------------------------------------------
/** Command availability is used during the context update so that we can set the
	* GUI button to be enabled/disabled/checked/unchecked to represent the current
	* state of that command availability */
// ------------------------------------------------------------------------------------------------
enum CommandAvailability
{
	COMMAND_RESTRICTED,
	COMMAND_AVAILABLE,
	COMMAND_ACTIVE,
  COMMAND_HIDDEN,
	COMMAND_NOT_READY,
	COMMAND_CANT_AFFORD,
};

enum ControlBarStages
{
	CONTROL_BAR_STAGE_DEFAULT = 0,		///< full view for the world to see
	CONTROL_BAR_STAGE_SQUISHED,				///< squished just for expeirenced players
	CONTROL_BAR_STAGE_LOW,						///< control bar a la minimalist
	CONTROL_BAR_STAGE_HIDDEN,					///< yo, where be da control bar at?
	
	MAX_CONTROL_BAR_STAGES
};

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
class ControlBar : public SubsystemInterface
{

public:

	ControlBar( void );
	virtual ~ControlBar( void );

	virtual void init( void );					///< from subsystem interface
	virtual void reset( void );					///< from subsystem interface
	virtual void update( void );				///< from subsystem interface

	//
	// The window half of init, on its own, because a resolution change throws every window away and
	// builds it again while the bar's command buttons and command sets have to stay where they are:
	// an object holding a const CommandButton * would be left pointing at a freed one.  initWindows
	// drops what it is holding (shutdownWindows) and looks the new windows up.
	//
	void initWindows( void );
	void shutdownWindows( void );

	/// mark the UI as dirty so the context of everything is re-evaluated; inside a tick it waits for the sync point
	void markUIDirty( void );
	/// (HUD Edit Mode's unattended pictures, 2026-12-01) the bar shows this drawable as if its
	/// player had it selected - portrait, upgrade cells, command buttons - until it is called again (NULL:
	/// the bar goes back to what is really selected).  Only the pictures' test scenes call it
	void testShowSelected( Drawable *draw );
	ControlBarStages getControlBarStage( void ) const { return m_currentControlBarStage; }	///< for a replay jump to keep the bar where the player put it

	/** LOGIC-THREAD.md phase 2, M2: a call the tick makes on the bar.  Inside GameLogic::update it is
		kept and run by flushLogicCalls on the main thread right after the tick, at both -logicthread
		settings; outside a tick it runs at once.  The map start calls in startNewGame stay direct. */
	static void callFromLogic( const std::function<void()>& call );
	static void flushLogicCalls( void );		///< LogicThread::runTick, after every tick
	Bool selectionRepeatsUnit( const ThingTemplate *thing );	///< a selected factory of ours builds it on repeat
	void toggleRepeatUnit( const ThingTemplate *thing );		///< Ctrl+Alt on a build button: repeat on or off

	/// a drawable has just become selected
	void onDrawableSelected( Drawable *draw );

	/// a drawable has just become de-selected
	void onDrawableDeselected( Drawable *draw );

	void onPlayerRankChanged(const Player *p);
	void onPlayerSciencePurchasePointsChanged(const Player *p);

	/** if this button is part of the context sensitive command system, process a button click
	the gadgetMessage is either a GBM_SELECTED or GBM_SELECTED_RIGHT */
	CBCommandStatus processContextSensitiveButtonClick( GameWindow *button, 
																											GadgetGameMessage gadgetMessage );

	/** if this button is part of the context sensitive command system, process the Transition
	gadgetMessage is either a GBM_MOUSE_LEAVING or GBM_MOUSE_ENTERING */
	CBCommandStatus processContextSensitiveButtonTransition( GameWindow *button, 
																											GadgetGameMessage gadgetMessage );
	

	/** press the command at grid place `place` (a CommandPlace), exactly as a mouse click would.
		This is what the COMMAND_SLOTnn grid keys are wired to.  Where the place holds one of the
		orders every unit shares, or nothing, the key sends that order's own message, the one its
		key sent before the grid took it: A force fire, S stop, D attack move, X guard, C hold.
		A building going up and a building counting down to a unit answer from their own button
		when the command group is hidden. */
	void pressCommandButton( Int place );

	/** The place each command window stands at right now, -1 for a hidden one, and whether the
		attack and hold places hold the page's two orders.  `places` has MAX_COMMANDS_PER_SET. */
	Bool getCommandPlaces( Int *places ) const;

	/** Where the page's stance key stands for what is selected now,
		ORDER_KEY_EXTRAS of them, -1 for one that is not offered.  See ControlBar_orderKeyPlaces. */
	void getOrderKeyPlaces( Int *keys ) const;

	/** The general's powers are laid out SPECIAL_POWER_SHORTCUT_COLS to a group, so one key press
		cannot reach eleven of them.  The first press picks a group, which stands on the HUD as a
		column (F1 is the column against the console, F2 the next) and the second picks a power
		inside it (F1 is the bottom one),
		which puts every power two keystrokes away: F1-F1, F2-F1, F2-F3.  This is what the
		SHORTCUT_SLOTnn keys are wired to. */
	void pressSpecialPowerShortcut( Int index );

	/** forget a half-finished row-then-power keystroke, so the next key picks a row again.
		TRUE when there was one to forget. */
	Bool clearSpecialPowerShortcutRow( void );

	/** What a press would do this instant, for whoever shows the bar somewhere other than the
		screen - the hardware lighting is the one that does.  These run the same resolution the two
		press calls above run and stop short of pressing: a second copy of that logic kept elsewhere
		is a copy that goes stale, and this file has been bitten by one already.  button comes back
		as the window the press would reach.  For a tray key that only picks a row it is the first
		window in that row, or NULL when the row holds nothing to press. */
	enum PressOutcome
	{
		PRESS_DOES_NOTHING,		///< no button behind this key right now
		PRESS_ARMS_CHORD,			///< first half of the powers tray's two key press
		PRESS_IS_REFUSED,			///< a button is there and it is disabled
		PRESS_FIRES						///< the button would take it
	};
	PressOutcome peekCommandButtonPress( Int index, GameWindow **button );
	PressOutcome peekSpecialPowerShortcutPress( Int index, GameWindow **button );

	/** Where a tray key lands: a slot index, or one of these two.  resolveTrayPress is the whole
		decision and touches no window, so the tests can hold every row of it; the press and the peek
		calls gather what is on the tray and ask it. */
	enum { SLOT_NOTHING = -1, SLOT_ARMS_CHORD = -2 };
	static Int resolveTrayPress( Int index, Int armedRow, Int visibleSlots );

	/** The promotion screen answers the group keys while it is open: 1 to 5 name its five columns.
		A promotion point is spent for good, so it takes two presses like the general's powers do -
		the first marks the next science the column will sell you, the same key again buys it.  A
		different number marks that column instead, and CHORD_TIMEOUT_MS of nothing drops the mark. */
	void pressPurchaseScienceColumn( Int column );
	/** A general's power on its own letter (the name HotKeyManager::nameOf gives): with the
		* promotion screen open it buys the science that letter's power needs, otherwise it presses
		* that power on the shortcut tray and, where the power wants a target, fires it at the mouse
		* pointer at once.  FALSE when no power showing answers to the letter. */
	Bool pressGeneralsPowerKey( const AsciiString& key );
	Bool isSpecialPowerShortcutButton( const GameWindow *win ) const;	///< win is one of the tray's buttons

	/** forget a marked column.  TRUE when there was one to forget. */
	Bool clearPurchaseScienceColumn( void );

	/** with multiple units selected the right HUD shows the unit types; a left click at
		screen (x, y) on one of those type tiles keeps only that type selected, and
		with shift drops that type from the selection; FALSE when (x, y) is on no tile */
	Bool clickMultiSelectTile( Int x, Int y );

	/** how long a half-finished two key press waits for its second key, the powers tray's row and
		the promotion screen's marked column */
	enum { CHORD_TIMEOUT_MS = 4000 };			///< real time, not frames: the client frame rate is uncapped

	/// is the drawable the currently selected drawable for the context sensitive UI?
	Bool isDrivingContextUI( Drawable *draw ) const { return draw == m_currentSelectedDrawable; }
	/// the drawable whose portrait and commands the bar is showing, NULL for none
	Drawable *getContextDrawable( void ) const { return m_currentSelectedDrawable; }

	//-----------------------------------------------------------------------------------------------
	// the remaining methods are used to construct the command buttons and command sets for
	// the command bar
	//-----------------------------------------------------------------------------------------------

	/// TheCommandStore's lookups, for the client; logic asks the store itself
	const CommandButton *findCommandButton( const AsciiString& name );
	const CommandSet *findCommandSet( const AsciiString& name );

	/// whose promotion screen and skills are shown: your own while playing, the selected or
	/// observed player's while watching
	Player *getWatchedPlayer( void );

	/// watching, the player whose thing is selected; NULL for nothing selected, which is the
	/// whole-match view
	Player *getSelectedPlayer( void );

	/// watching, follow the selection: the player's readouts, his money and his side's metal
	void updateWatchedPlayer( void );
	/// watching, look at this player - what pressing his button in the player list did - or at
	/// everybody for NULL, the list's cancel; the portrait's panel follows whatever is selected
	void watchPlayer( Player *player );
	void showObserverPlayerInfo( void );		///< his readouts up, the player list down
	void showObserverPlayerList( void );		///< and back again

	void showPurchaseScience( void );
	void hidePurchaseScience( void );
	void togglePurchaseScience( void );
	Bool isPurchaseScienceVisible( void );
	void updateRewindButton( void );		///< (2026-12-11; G20) the Rewind button placed over the small buttons, shown or not
	void updateSmallButtons( void );		///< (2026-12-11 G21) the small buttons the player keeps off the bar, hidden
	/** (2026-12-05) HUD Edit Mode: the General's Promotions window is one of its pieces (HUD_ELEMENT_PROMOTIONS), up
		* while Edit Mode is, so it can be seen, placed and sized - shown only, not opened: no key buys from it, a press off it
		* does not shut it, nothing is deselected and nothing sounds.  Otherwise it could only be
		* looked at by opening it with its button.  Edit Mode gone (FALSE), it is as the player had it:
		* shut, or open.  TRUE when it has just brought the window up in front (Edit Mode's own window goes back over it). */
	Bool showPurchaseScienceForEditMode( Bool on );
	/** (2026-12-05) the window where the player has put it and at his size (HUD_ELEMENT_PROMOTIONS, hanging from the
		* middle of its top edge), everything in it with it; EA's place and size until he moves it.  initWindows and every
		* relayoutForHud */
	void placePurchaseScienceForHud( void );

	void showSpecialPowerShortcut( void );
	void hideSpecialPowerShortcut( void );
	void animateSpecialPowerShortcut( Bool isOn );
	

	/// set the control bar to the proper scheme based off a player template that's passed in
	ControlBarSchemeManager *getControlBarSchemeManager( void ) { return m_controlBarSchemeManager; }
	void setControlBarSchemeByPlayer(Player *p);
	void setControlBarSchemeByName(const AsciiString& name);
	void setControlBarSchemeByPlayerTemplate(const PlayerTemplate *pt);

	/// We need to sometime change what the images look like depending on what scheme we're using
	void updateBuildQueueDisabledImages( const Image *image );

	/// We need to sometime change what the images look like depending on what scheme we're using
	void updateRightHUDImage( const Image *image );
	
	/// We need to be able to update the command marker image based on which scheme we're using.
	void updateCommandMarkerImage( const Image *image );
	void updateSlotExitImage( const Image *image);

	void updateUpDownImages( const Image *toggleButtonUpIn, const Image *toggleButtonUpOn, const Image *toggleButtonUpPushed, const Image *toggleButtonDownIn, const Image *toggleButtonDownOn, const Image *toggleButtonDownPushed,const Image *generalButtonEnable, const Image *generalButtonHighlight  );

	void preloadAssets( TimeOfDay timeOfDay );		///< preload the assets

	/// We want to be able to have the control bar scheme set the color of the build up clock
	void updateBuildUpClockColor( Color color);

	WindowVideoManager *m_videoManager;						///< Video manager to take care of all animations on screen.
	AnimateWindowManager *m_animateWindowManager; ///< The animate window manager
	AnimateWindowManager *m_animateWindowManagerForGenShortcuts; ///< The animate window manager
	void updatePurchaseScience( void );
	AnimateWindowManager *m_generalsScreenAnimate; ///< The animate window manager

	// Initialize the Observer controls Must be called after we've already loaded the window
	void initObserverControls( void );
	void setObserverLookAtPlayer (Player *p) { m_observerLookAtPlayer = p;}
	Player *getObserverLookAtPlayer (void ) { LOGIC_CENSUS( CENSUS_OBSERVER_LOOKAT ); return m_observerLookAtPlayer;}
	void populateObserverInfoWindow ( void );
	void populateObserverList( void );
	Bool isObserverControlBarOn( void ) { return m_isObserverCommandBar;}
	

	// Functions for repositioning/resizing the control bar
	void switchControlBarStage( ControlBarStages stage );
	void restoreStageAfterScheme( void );		///< a new scheme keeps a minimised bar minimised
	void toggleControlBarStage( void );

	const Image *getStarImage( void );

	Color getBorderColor( void ){return m_commandBarBorderColor;}
	/// the button border colours the bar itself uses, so anything drawn outside it can match
	Color getBuildBorderColor( void ){return m_commandButtonBorderBuildColor;}
	Color getUpgradeBorderColor( void ){return m_commandButtonBorderUpgradeColor;}
	Color getActionBorderColor( void ){return m_commandButtonBorderActionColor;}
	Color getSystemBorderColor( void ){return m_commandButtonBorderSystemColor;}
	void updateBorderColor( Color color) {m_commandBarBorderColor = color;	}

	/// set the command data into the button
	void setControlCommand( GameWindow *button, const CommandButton *commandButton );

	void getForegroundMarkerPos(Int *x, Int *y);
	void getBackgroundMarkerPos(Int *x, Int *y);

	void drawTransitionHandler( void );
	const Image *getArrowImage( void ){ return m_genArrow;	}
	void setArrowImage( const Image *arrowImage ){ m_genArrow = arrowImage;	}
	
	void initSpecialPowershortcutBar( Player *player);
	///< put the general's powers bar on screen now, filled in, with no slide-in (control changed hands)
	void showSpecialPowerShortcutInstantly( Player *player );

	void drawSpecialPowerShortcutMultiplierText();

	Bool hasAnyShortcutSelection() const;

	//
	// The bar is three independently anchored panels rather than one strip stretched across the
	// bottom edge.  layoutPanels() re-places every window in ControlBar.wnd at a single uniform
	// scale inside one of them; the plate art is drawn around the content rectangles it records.
	//
	enum ControlBarPanel
	{
		CB_PANEL_LEFT = 0,		///< radar, hard against the left edge
		CB_PANEL_CENTER,			///< money, power, the toolbar column and the command grid, centred
		CB_PANEL_RIGHT,				///< selection portrait and the general's tabs, hard against the right edge

		CB_PANEL_COUNT
	};

	/// the whole panel, art included - this is what blocks a click from reaching the world
	const IRegion2D *getPanelRect( Int which ) const { return &m_panelRect[ which ]; }

	/** Where ControlBarParent stood when layoutPanels last ran.  Everything the panels hold is a
		* child of that window and travels with it - the minimise stage drops it a tenth of the
		* screen, the intro slides it up from below - but the plate art is drawn from the design
		* rectangles rather than from a window, so it has to be told by how much.  Draw offset is
		* the frame's screen position now, minus this. */
	const ICoord2D *getPanelOrigin( void ) const { return &m_panelOrigin; }

	/** Re-anchor the three panels at one uniform scale.  Idempotent, and safe to call again after
		* something else has moved a window - ControlBarScheme::init does, every time a scheme is
		* set - because it remembers both the authored rectangle and the one it last handed out. */
	void layoutPanels( void );

	/** HUD Edit Mode moved or resized one of the three panels or the general's powers tray: the bar is
		* laid out again where the player has put its pieces, and a bar the minimise stage has dropped
		* or the intro is sliding stays as far from its place as it was.  (2026-12-05) The General's
		* Promotions window too (placePurchaseScienceForHud). */
	void relayoutForHud( void );
	/// the three pieces' own slide-down buttons placed where their pieces stand, once a frame
	void updatePieceDropButtons( void );
	void updateAlarmColours( void );		///< the alarms' pictures in their colours, and Edit Mode's preview
	const Image *alarmArt( Int alarm, Bool lit );	///< the alarm's picture as the bar draws it (HudAlarm_art)
	/// how far the big button has the bar down from its place right now, in pixels (0 when it is up)
	Int getBarSlideY( void ) const;
	/// (hud3) the radar's under-attack lamp is flashing; the general has promotion points to spend (his stars flash)
	Bool isAttackAlarmOn( void ) const { return m_remainingRadarAttackGlowFrames > 0; }
	Bool isPromotionAlarmOn( void ) const;

	/** The general's powers tray as HUD Edit Mode boxes it: its tallest tray, where the player has put
		* it and at his size, shown or not.  FALSE with no tray (no powers bar, or a scheme without
		* PowerTrayImage). */
	Bool getGeneralPowersBox( IRegion2D *box );

	/// tells HUD Edit Mode where the three panels and the powers tray stand this frame (HudLayout_report)
	void reportHudPieces( void );

	/// Hide Bar Art: the faint backing under what a panel holds, drawn where its painting would be
	void drawHudBackdrops( Int panel );
	/// (2026-12-04) Frosted Glass: the piece as glass - its slab, the wells what it holds sits in, its small buttons
	void drawGlassPiece( Int panel );
	/// ...where its glass stands on the screen, from the windows it holds (round 5's layout on the real windows)
	Bool glassGeometry( Int panel, struct HudGlassGeometry *g );
	void drawGlassMoney( const struct HudGlassGeometry &g, Int look );
	Bool drawGlassPower( Int consumption, Int production, Int pendingConsumption, Int pendingProduction );
	Bool isGlassPictureWindow( GameWindow *window ) const;		///< a cameo, the portrait or an upgrade cell: framed in glass

	/// Whether command set slot `slot` has a window on this bar, for what lays a set out without an object.
	Bool hasCommandWindow( Int slot ) const { return m_commandWindows[ slot ] != NULL; }

	/// top edge of the highest visible window the bar owns, and where MoneyDisplay is; see -uidrill
	void forEachPlacedWindow( Int *topOut, Int *moneyOut );
	ControlBarContext getCurrentContext( void ) const { return m_currContext; }	///< for -uidrill's log

	/// the window every other one on the bar hangs off, so -uidrill can walk it looking for a button
	GameWindow *getMasterParent( void ) { return m_contextParent[ CP_MASTER ]; }

	/** TRUE when a click at this screen point, over this window, belongs to the world after all: the
		* window is one of the bar's input-blocking panes or CenterBackground, no window inside it is
		* under the point, and every plate painted there is transparent at that texel.  The panes are
		* rectangles and the plates are not, so without this a click on the sky above a sloped edge
		* went nowhere.  GameWindow::winPointInChild asks, so clicking and unit picking agree. */
	Bool letsClickThrough( GameWindow *window, Int x, Int y );

	/// the radar's under-attack lamp, EA's
	void triggerRadarAttackGlow( void );

	/** Puts one of the bar's windows on `rect`, screen pixels, and leaves its children standing where
		* they were on screen.  The place layoutPanels recorded for it moves with it, so a rebuild of the
		* layout reads the window as put there and not as moved in the loader's stretched space. */
	void placeWindowAt( GameWindow *window, const IRegion2D &rect );

	/// the portrait bar's upgrade cameos and type tiles, which have no command button: TRUE and their
	/// tooltip's name and description for one of them, FALSE for any other window
	Bool describePortraitBarWindow( GameWindow *window, UnicodeString &name, UnicodeString &description ) const;

	/// post process step, after all commands and command sets are loaded - and again after a map.ini
	void postProcessCommands( void );

protected:
	/// place one window and its descendants inside 'panel'; see layoutPanels
	void placeInPanel( GameWindow *win, Int panel,
										 Int oldParentX, Int oldParentY, Int newParentX, Int newParentY,
										 Int shiftX = 0, Int shiftY = 0 );

	void setDefaultControlBarConfig( void );
	void setSquishedControlBarConfig( void );
	void setLowControlBarConfig( void );
	void setHiddenControlBar( void );

	/// evaluate what the user should see based on what selected drawables we have in our UI
	void evaluateContextUI( void );

	/// add the common commands of this drawable to the common command set

	/// switch the interface context to the new mode and populate as needed
	void switchToContext( ControlBarContext context, Drawable *draw );

	/// set the command data into the button
	void setControlCommand( const AsciiString& buttonWindowName, GameWindow *parent,
											 const CommandButton *commandButton );

	/// show/hide the portrait window image using the image pointer to set
	void setPortraitByImage( const Image *image );

	/// show/hide the portrait window image using the image from the object
	void setPortraitByObject( Object *obj );

	/// show rally point at world location, a NULL location will hide any visible rally point marker
	void showRallyPoint( const Coord3D *loc );

	// the following methods are for resetting data for vaious contexts
	void resetContainData( void );			/// reset container data we use to tie controls to objects IDs for containment
	void resetBuildQueueData( void );			/// reset the build queue data we use to die queue entires to control
	void resetBuildQueueButtons( void );	/// attach the queue button windows and wipe them to empty
	void populateBuildQueue( Object *producer );	///< the producer's queue into the queue buttons
	void updateBuildQueue( Object *obj, ProductionUpdateInterface *pu );	///< the queue over the portrait while it holds anything

	// the following methods are for populating the context GUI controls for a particular context
	static void populateButtonProc( Object *obj, void *userData );
	void populatePurchaseScience(Player* player);
	/// one rank's section of the promotion screen: slot i of the command set goes on windows[i]
	void populatePurchaseScienceRank( Player *player, const CommandSet *commandSet, GameWindow **windows, Int windowCount );
	void populateCommand( Object *obj );
	void populateMultiSelect( void );
	void populateMultiSelectUnitList( void );
	void setMultiSelectFocus( Int index );
	void updateMultiSelectStrip( void );
	void layoutMultiSelectTiles( Int count );		///< make sure count cells exist, laid out n x n over the right HUD
	Bool cancelLastQueuedUnit( const ThingTemplate *thing );	///< returns FALSE when there was nothing left to cancel	///< right-click on a build button
	Bool cancelQueuedUpgrade( const UpgradeTemplate *upgrade );	///< right-click on an upgrade button
	void populateStructureInventory( Object *building );
	void populateBeacon( Object *beacon );
	void populateUnderConstruction( Object *objectUnderConstruction );
	void populateOCLTimer( Object *creatorObject );
	void doTransportInventoryUI( Object *transport, const CommandSet *commandSet );
	static void populateInvDataCallback( Object *obj, void *userData );

	// the following methods are for updating the currently showing context
	CommandAvailability getCommandAvailability( const CommandButton *command, Object *obj, GameWindow *win, GameWindow *applyToWin = NULL, Bool forceDisabledEvaluation = FALSE ) const;

public:
	/** How permissive an availability is.  The enum is not written in that order - COMMAND_RESTRICTED
		* is 0 and COMMAND_AVAILABLE is 1, with HIDDEN and the two "nearly" states after them - so a
		* group cannot just take the numeric max.  Inline and static so a test can reach it. */
	static Int commandAvailabilityRank( CommandAvailability a )
	{
		switch( a )
		{
			case COMMAND_ACTIVE:			return 5;
			case COMMAND_AVAILABLE:		return 4;
			case COMMAND_CANT_AFFORD:	return 3;		// the money is the player's; the button reads live
			case COMMAND_NOT_READY:		return 2;
			case COMMAND_RESTRICTED:	return 1;
			default:									return 0;		// COMMAND_HIDDEN
		}
	}

protected:
	/** The same question asked of a whole multi-selection: a command one of the selected buildings
		* can carry out is offered, not greyed out because the group's representative happens to have
		* it already - or to be the one airfield of four that is already full. Returns the best
		* availability over the whole selection (the focused type first, so the member handed back is
		* the one the player is looking at whenever it can do the job), and hands back the member that
		* earned it so the press can be sent there. Outside a multi-selection it is just
		* getCommandAvailability on the one selected object. */
	CommandAvailability getGroupCommandAvailability( const CommandButton *command, Object *obj, GameWindow *win, Object **ableObj = NULL ) const;
	void updateContextMultiSelect( void );
	void updateContextPurchaseScience( void );
	void updateContextCommand( void );
	void updateContextStructureInventory( void );
	void updateContextBeacon( void );
	void updateContextUnderConstruction( void );
	void updateContextOCLTimer( void );
	
	// the following methods are for the special power shortcut window

	void populateSpecialPowerShortcut( Player *player);
	void updateSpecialPowerShortcut( void );
	void arrangeSpecialPowerShortcutGrid( void );	///< re-lay the layout's single column as rows of SPECIAL_POWER_SHORTCUT_COLS
	Int countVisibleSpecialPowerShortcuts( void );	///< how many slots carry a power right now, which is not the command set's size
	UnsignedInt visibleSpecialPowerShortcutMask( void );	///< the slots showing a power, one bit a slot
	void rearrangeSpecialPowerShortcutGrid( void );	///< arrangeSpecialPowerShortcutGrid when the slots shown or the scheme's pieces changed
	static const UnsignedInt TRAY_NOT_LAID_OUT = 0xFFFFFFFFu;	///< no mask of MAX_SPECIAL_POWER_SHORTCUTS bits is this
	UnsignedInt m_trayLaidOutMask;								///< the slots arrangeSpecialPowerShortcutGrid stepped the tray for
	const Image *const *m_trayLaidOutFor;				///< and the scheme pieces it used, NULL for the shipped column
	Bool m_trayFramePlaced;												///< the frame stands at the stepped tray's box for this layout
	enum { POWER_TRAY_FOOT_Y = 790 };							///< at 1080, where the tray stands: the top of the general's tab
	void powerTrayMetrics( const Image *const *tray, ICoord2D *origin, ICoord2D *cell,
												 Int *left, Int *top, Int *foot, Int *bottom );	///< see arrangeSpecialPowerShortcutGrid

	void fitRadarToMap( Bool fromLayout );				///< the radar window, its frame and its blocker take the map's shape; see layoutPanels
	Real m_radarFitWidth, m_radarFitHeight;				///< the map extent fitRadarToMap last fitted to
	/// the observer's player column (its list, the watched player's panel, Options and Chat) stands
	/// against the frame's right edge, so it is fitted with the radar
	enum { RADAR_FIT_RADAR, RADAR_FIT_BLOCK, RADAR_FIT_LAMP, RADAR_FIT_LIST, RADAR_FIT_INFO, RADAR_FIT_OPTIONS,
				 RADAR_FIT_CHAT, RADAR_FIT_COUNT, RADAR_FIT_COLUMN_FIRST = RADAR_FIT_LIST };
	IRegion2D m_radarFitBox[ RADAR_FIT_COUNT ];		///< where layoutPanels put each, against the bar's frame
	Int m_radarColumnShift;												///< how far the column stands left of where the square map has it
public:
	/// drawPainting moves the left piece of the painting, the column's plate, by as much
	Int getRadarColumnShift( void ) const { return m_radarColumnShift; }
protected:
	void showIdleButtons( Bool show );						///< the idle worker, infantry, vehicle and aircraft buttons, hidden while watching

	/** Where a key lands: the command slot at grid place `place`, or SLOT_NOTHING; and the tray slot
		a shortcut key reaches with its row as it stands.  The press calls and the peek calls both go
		through these, which is the point of them. */
	Int resolveCommandSlot( Int place ) const;
	Int resolveSpecialPowerShortcutSlot( Int index );

	static const Image* calculateVeterancyOverlayForThing( const ThingTemplate *thingTemplate );
	static const Image* calculateVeterancyOverlayForObject( const Object *obj );

	// the following methods do command processing for GUI selections
	CBCommandStatus processCommandUI( GameWindow *control, GadgetGameMessage gadgetMessage );
	CBCommandStatus processCommandTransitionUI( GameWindow *control, GadgetGameMessage gadgetMessage );

	// methods to help out with each context
	void updateConstructionTextDisplay( Object *obj );
	void updateOCLTimerTextDisplay( UnsignedInt totalSeconds, Real percent );

	void setUpDownImages( void );
		// methods for flashing cameos
public:
	void setFlash( Bool b ) { LOGIC_CENSUS( CENSUS_CONTROLBAR ); m_flash = b; }

	// get method for list of commandbuttons
	const CommandButton *getCommandButtons( void ) { return TheCommandStore->getCommandButtons(); }

	Drawable *findStandInBuilder( Bool freeOnly );				///< with BuildWithoutWorker on, the local player's free builder (or, unless freeOnly, any builder) to stand in for an empty selection

protected:

	ICoord2D m_defaultControlBarPosition;				///< Stored the original position of the control bar on the screen
	ControlBarStages m_currentControlBarStage;

	IRegion2D m_panelRect[ CB_PANEL_COUNT ];				///< screen rect of each panel, filled by layoutPanels()
	ICoord2D m_panelOrigin;													///< where the frame was put, so the plates can follow it
	Bool m_UIDirty;																///< the context UI must be re-evaluated

	ControlBarSchemeManager *m_controlBarSchemeManager;		///< The Scheme singleton

	GameWindow *m_contextParent[ NUM_CONTEXT_PARENTS ];		///< "parent" window for buttons that are part of the context sensitive interface

	Drawable *m_currentSelectedDrawable;					///< currently selected drawable for the context sensitive interface
	ControlBarContext m_currContext;							///< our current displayed context

	DrawableID m_rallyPointDrawableID;						///< rally point drawable for visual rally point
	DrawableID m_standInBuilderID;								///< with nothing selected, the builder whose command bar is shown (INVALID_DRAWABLE_ID otherwise)

	Real m_displayedConstructPercent;							///< construct percent last displayed to user
	UnsignedInt m_displayedOCLTimerSeconds;				///< OCL Timer seconds remaining last displayed to user
	UnsignedInt m_displayedQueueCount;						///< queue count last displayed to user
	UnsignedInt m_lastRecordedInventoryCount;			///< last known UI state of an inventory count

	GameWindow *m_rightHUDWindow;									///< window of the right HUD display
	GameWindow *m_rightHUDCameoWindow;									///< window of the right HUD display
	GameWindow *m_rightHUDUpgradeCameos[MAX_RIGHT_HUD_UPGRADE_CAMEOS];
	const UpgradeTemplate *m_rightHUDUpgrades[MAX_RIGHT_HUD_UPGRADE_CAMEOS];	///< what each upgrade cameo shows, for its tooltip
	GameWindow *m_rightHUDUnitSelectParent;

	GameWindow *m_communicatorButton;             ///< button for the communicator
	
	WindowLayout *m_scienceLayout;								///< the Science window layout
	GameWindow *m_sciencePurchaseWindowsRank1[ MAX_PURCHASE_SCIENCE_RANK_1 ];			///< command window controls for easy access
	GameWindow *m_sciencePurchaseWindowsRank3[ MAX_PURCHASE_SCIENCE_RANK_3 ];			///< command window controls for easy access
	GameWindow *m_sciencePurchaseWindowsRank8[ MAX_PURCHASE_SCIENCE_RANK_8 ];			///< command window controls for easy access
	GameWindow *m_specialPowerShortcutButtons[ MAX_SPECIAL_POWER_SHORTCUTS ];
	GameWindow *m_specialPowerShortcutButtonParents[ MAX_SPECIAL_POWER_SHORTCUTS ];
	DisplayString *m_shortcutDisplayStrings[ MAX_SPECIAL_POWER_SHORTCUTS ];
	Int m_currentlyUsedSpecialPowersButtons; ///< Value will be <= MAX_SPECIAL_POWER_SHORTCUTS;
	Int m_specialPowerShortcutRow;					 ///< row a first key press picked, -1 when none is pending
	UnsignedInt m_specialPowerShortcutRowMs;  ///< millisecond that row was picked on, for CHORD_TIMEOUT_MS

	Int m_purchaseScienceColumn;						 ///< promotion screen column a first key press marked, -1 when none
	UnsignedInt m_purchaseScienceColumnMs;	 ///< millisecond it was marked on, for CHORD_TIMEOUT_MS

	/** the window a press on that column would buy from: the topmost science in it that is on
		screen and can be bought right now.  NULL when the column has nothing to sell. */
	GameWindow *purchaseScienceCandidate( Int column );

	/** the window sitting 'depth' rows down column 'column', NULL where the layout has no button */
	GameWindow *purchaseScienceWindow( Int column, Int depth );

	/** paint the column numbers onto the sciences those keys would buy, and mark the armed one */
	void updatePurchaseScienceHotKeys( void );


	WindowLayout *m_specialPowerLayout;
	GameWindow *m_specialPowerShortcutParent;

public:
	/** Where one slot of the stepped tray draws its plate, in its own window's pixels: the cell
		* under the power, and the thickness of each edge the tray's outline runs along it (0 where a
		* neighbour stands).  stepRight is how much of the top edge the step above takes off its outer
		* end; stepBelow how much of the left edge the step at its foot takes. */
	struct TraySlot
	{
		IRegion2D cell;
		Int edgeLeft, edgeTop, edgeBottom;
		Int stepRight, stepBelow;
	};
protected:
	TraySlot m_traySlot[ MAX_SPECIAL_POWER_SHORTCUTS ];

	GameWindow *m_commandWindows[ MAX_COMMANDS_PER_SET ];			///< command window controls for easy access
	Real m_glassCrestHalf;																		///< (Frosted Glass) half the money crest's width, from what it last said
	Int m_commandUpgradeRank[ MAX_COMMANDS_PER_SET ];					///< each window's upgradeRank on the bar populateCommand last filled (HotKeyManager::playerButtonKey)


	/** A player upgrade is researched once, so it goes to exactly one of the selected buildings -
		* and the bar cannot see the queue an earlier click in this same frame just filled, because
		* the message only reaches the logic on the next one. Clicking three upgrades on four selected
		* barracks therefore stacked all three on whichever building the bar was drawn from, and the
		* other three sat idle. These remember what has been handed out this frame so the next click
		* can pick a building that is genuinely free. */
	enum { UPGRADE_SPREAD_MAX = 32 };										///< selections past this fall back to the plain queue count
	UnsignedInt m_upgradeSpreadFrame;										///< logic frame the tallies below describe; a new frame clears them
	ObjectID m_upgradeSpreadID[ UPGRADE_SPREAD_MAX ];		///< building handed an upgrade this frame
	Int m_upgradeSpreadCount[ UPGRADE_SPREAD_MAX ];			///< how many, since one building can take several
	Int m_upgradeSpreadEntries;													///< used entries in the two arrays above
	Int upgradesSpreadTo( ObjectID id );								///< upgrades already sent to this building this frame
	void noteUpgradeSpread( ObjectID id );							///< record one more upgrade sent to this building
	Object *pickUpgradeProducer( const UpgradeTemplate *upgradeT, Object *fallback );	///< freest selected building that can research it

		// removed from multiplayer branch
	//GameWindow *m_commandMarkers[ MAX_COMMANDS_PER_SET ];			///< When we don't have a command, they want to show an image	
// removed from multiplayer branch
	//void showCommandMarkers( void );													///< function that compare's what's being shown in m_commandWindows and shows the ones that are hidden.


public:
	// method for hiding communicator window CCB
	void hideCommunicator( Bool b );

protected:

	struct ContainEntry
	{
	  GameWindow *control;
		ObjectID objectID;
	};
	static ContainEntry m_containData[ MAX_COMMANDS_PER_SET ];  ///< inventory buttons integrated into the regular command set for buildings/transports

	struct QueueEntry
	{
		GameWindow *control;											///< window that the GUI control is tied to
		ProductionType type;											///< type of queue data
		union
		{
			ProductionID productionID;										///< production id for unit productions
			const UpgradeTemplate *upgradeToResearch;			///< upgrade template for upgrade productions
		};

	};
	QueueEntry m_queueData[ MAX_BUILD_QUEUE_BUTTONS ];	///< what the build queue represents

	// a multi-selection grouped by unit type: one cameo cell per type, with its count, in an
	// n x n grid over the right HUD (n = ceil(sqrt(types))); Tab walks the focus over the types
	std::vector<GameWindow *> m_multiSelectTiles;		///< grid cells, created in code on demand over the right HUD
	const ThingTemplate *m_multiSelectGroupTemplate[ MAX_MULTI_SELECT_GROUPS ];	///< one entry per selected unit type
	Int m_multiSelectGroupSize[ MAX_MULTI_SELECT_GROUPS ];	///< how many of that type are selected
	DrawableID m_multiSelectGroupFirst[ MAX_MULTI_SELECT_GROUPS ];	///< a member of the group, the context representative
	Int m_multiSelectGroupCount;																///< number of type groups
	Int m_multiSelectFocus;																			///< the group that drives the context

	//cameo flash
	Bool m_flash;                                       ///< tells update whether or not to check for flash

	Bool m_sideSelectAnimateDown;
	ICoord2D m_animateDownWin1Size;
	ICoord2D m_animateDownWin2Size;
	ICoord2D m_animateDownWin1Pos;
	ICoord2D m_animateDownWin2Pos;
	GameWindow *m_animateDownWindow;
	UnsignedInt m_animTime;

	Color m_buildUpClockColor;

	Bool m_isObserverCommandBar;												///< If this is true, the command bar behaves greatly differnt
	Player *m_observerLookAtPlayer;											///< The current player we're looking at, Null if we're not looking at anyone.
	GameWindow *m_radarAttackGlowWindow;										///< WinUAttack
	Int m_remainingRadarAttackGlowFrames;										///< logic frames left on the lamp's flashing
	Player *m_watchedSelection;													///< the player the selection last named while watching, NULL for nobody

	WindowLayout *m_buildToolTipLayout;										///< The window that will slide on/display tooltips
	Bool m_showBuildToolTipLayout;											///< every frame we test to see if we aregoing to continue showing this or not.
public:
	void showBuildTooltipLayout( GameWindow *cmdButton );
	void hideBuildTooltipLayout( void );
	void deleteBuildTooltipLayout( void );
	Bool getShowBuildTooltipLayout( void ){return m_showBuildToolTipLayout;	}
	void populateBuildTooltipLayout( const CommandButton *commandButton, GameWindow *tooltipWin = NULL );
	/// the same with the prices and figures counted for player rather than the local one
	void populateBuildTooltipLayout( const CommandButton *commandButton, GameWindow *tooltipWin, Player *player );
	void repopulateBuildTooltipLayout( void );
	/// where the popup lives, so -uidrill can read the rectangle it landed in.  The tooltip stands on
	/// the radar's frame, so it goes wherever the bar's windows went
	WindowLayout *getBuildTooltipLayout( void ) { return m_buildToolTipLayout; }
private:


	// Command Bar button border bars stuff
	Color m_commandButtonBorderBuildColor;
	Color m_commandButtonBorderActionColor;
	Color m_commandButtonBorderUpgradeColor;
	Color m_commandButtonBorderSystemColor;
	
	Color m_commandBarBorderColor;

	void setCommandBarBorder( GameWindow *button, CommandButtonMappedBorderType type);
public:
	void updateCommanBarBorderColors(Color build, Color action, Color upgrade, Color system );

private:

	const Image *m_genStarOn;
	const Image *m_genStarOff;

	const Image *m_toggleButtonUpIn;
	const Image *m_toggleButtonUpOn;
	const Image *m_toggleButtonUpPushed;
	const Image *m_toggleButtonDownIn;
	const Image *m_toggleButtonDownOn;
	const Image *m_toggleButtonDownPushed;

	GameWindowTransitionsHandler *m_transitionHandler;
	const Image *m_genArrow;

	static const Image *m_rankVeteranIcon;
	static const Image *m_rankEliteIcon;
	static const Image *m_rankHeroicIcon;

	const Image *m_generalButtonEnable;
	const Image *m_generalButtonHighlight;


	Bool m_genStarFlash;

	/** Is the promotion screen open?  Not the same question as "is its window hidden": the fade it
		* opens with drives that window's hidden flag itself, several frames either way, so the window
		* answers no while the screen is opening and yes for a frame after it was told to close. */
	Bool m_purchaseScienceOpen;
	Bool m_purchaseScienceEditShown;		///< (2026-12-05) HUD Edit Mode has the window up (showPurchaseScienceForEditMode)
	Bool m_purchaseScienceEditWasOpen;	///< ...and it was open when Edit Mode came: open again when Edit Mode goes
	Int m_lastFlashedAtPointValue;
	
	ICoord2D m_controlBarForegroundMarkerPos;
	ICoord2D m_controlBarBackgroundMarkerPos;

#if defined( _INTERNAL ) || defined( _DEBUG )
	UnsignedInt m_lastFrameMarkedDirty;
	UnsignedInt m_consecutiveDirtyFrames;
#endif

}; 

// EXTERNALS //////////////////////////////////////////////////////////////////////////////////////
extern ControlBar *TheControlBar;

/// -uidrill: write one line saying where the bar's windows actually are, so a long run says whether
/// they hold still.
extern void ControlBar_logPlacement( const char *tag, Int frame );

//-------------------------------------------------------------------------------------------------
/** The plate one panel wears.
	*
	* The scheme art (ControlBarScheme) is one wide painting of the whole bar, drawn from a single
	* anchor and stretched by the display over 800x600.  The bar is three separately anchored panels
	* now, so that painting has nowhere to go and is not drawn at all: each panel wears a plate.
	*
	* The nine plates are the three shipped paintings cut into three, so each one has an exact
	* rectangle in the .wnd's own 800x600 space - the rectangle of the painting it came from.  That
	* is what a plate carries, and drawing it is that rectangle put through the same anchor and the
	* same uniform scale layoutPanels puts every window through.  Nothing is measured by eye, so the
	* money slot, the power rail and the toolbar column land on the windows the scheme puts there,
	* and at 4:3 each side's three plates slide back together into the strip they came from. */
//-------------------------------------------------------------------------------------------------
struct ControlBarPlate
{
	const char *filename;			///< the targa, which is all the Image needs
	IRegion2D design;					///< the 800x600 rectangle of the painting this piece is
	Int readoutShiftY;				///< design units the money readout moves to sit in this art's box
	Int powerShiftY;					///< design units the power bar moves to sit in this art's rail
	Int gridShiftX;						///< design units the command grid moves to centre in this art's field
	Int artW, artH;						///< texels of painting in the targa; the rest is power-of-two padding
	IRegion2D minTab;					///< the minimise tab this art paints, in design units, bezel and all;
														///< a minimised panel stops with this row standing on the bottom edge
};

/** The plate 'panel' wears while the bar is dressed in 'side'.  A general's scheme names a side
	* like "ChinaTankGeneral", so the match is on the front of the name.  NULL when nothing fits. */
extern const ControlBarPlate *ControlBarPlateForSide( const AsciiString& side, Int panel );

/** One flag per texel of a plate's painting, read out of its targa (32 bits, plain or run-length
	* encoded), row 0 at the top: 1 where the painting is solid enough to catch a click.  FALSE, and
	* nothing to rely on in 'mask', for anything that is not a 32-bit targa at least artW by artH. */
extern Bool ControlBarPlateMaskFromTarga( const UnsignedByte *data, Int length, Int artW, Int artH,
																				 std::vector<UnsignedByte> &mask );

/** Where a design rectangle belonging to 'panel' lands on a display this size.  This is the one
	* piece of arithmetic the whole layout is built out of: one uniform scale, and an anchor that
	* pins the left panel to the left edge, the right panel to the right edge and the middle one to
	* the middle.  FALSE for a panel that does not exist. */
extern Bool ControlBarPanelDesignToScreen( Int panel, const IRegion2D *design,
																					 Int displayWidth, Int displayHeight,
																					 IRegion2D *rectOut );

/** ControlBar Pro's bar in three pieces, each at the screen's height alone and pinned to its own
	* anchor: 800x600 design units to the screen for 'panel' (CB_PANEL_LEFT, _CENTER, _RIGHT). */
extern void ControlBarHudPieceTransform( Int panel, Real dispW, Real dispH, Real *sx, Real *sy, Real *originX );

/// which of those pieces a window whose middle is at this design x belongs to
extern Int ControlBarHudPieceForDesignX( Real designCenterX );

/** The one scale the whole HUD is drawn at: the display over the 800x600 everything was authored
	* at, the smaller of the two axes so nothing is distorted.  The .wnd loader multiplies x and y
	* separately, which on a 16:9 screen is a 1.33x horizontal smear; anything that wants to sit
	* beside the command bar without being smeared measures itself with this instead.  Never below
	* 1 - nothing shrinks under 800 wide. */
extern Real ControlBarUniformScale( void );
extern Real ControlBarUniformScaleFor( Int displayWidth, Int displayHeight );	///< ...for a screen you name

/** The scale the HUD's own drawing is done at: the screen's height over 600, cut to
	* CONTROL_BAR_HUD_PERCENT of itself, the owner's "too big" of 2026-09-28.  It follows the height
	* alone and is not rounded or floored, the owner's rule of 2026-10-01: the HUD covers the same part
	* of the screen's height at every resolution, and a wider screen does not make it bigger.  1.26 at
	* 1920x1080; 0.84 at 1280x720. */
enum { CONTROL_BAR_HUD_PERCENT = 70 };
extern Real ControlBarHudScale( void );
extern Real ControlBarHudScaleFor( Int displayWidth, Int displayHeight );
/** The text lists drawn over the battlefield, authored at the uniform scale's size: the HUD scale
	* over CONTROL_BAR_HUD_PERCENT, so they are what they were at 1920x1080 at every resolution. */
extern Real ControlBarHudPageScale( void );

/** Undo the .wnd loader's separate-axis stretch over a whole layout: every window under 'root' is
	* recovered to its authored 800x600 rectangle and put back at ControlBarUniformScale(), anchored
	* at the given fraction of the screen (0 = left/top edge, 1 = right/bottom, 0.5 = centred) with
	* the matching fraction of the design space as its fixed point.  This is layoutPanels for a
	* layout that is one piece rather than three: the generals' power bar hangs off the right edge
	* with (1,1) and the science screen is centred at the top with (0.5,0).  Both interfaces.
	*
	* Call it once, on a layout straight out of winCreateLayout.  It reads the authored rectangle
	* back out of where the loader put each window, so a second call would divide a scale out that
	* is no longer there.  layoutPanels is the idempotent one, and it is idempotent because the
	* scheme rewrites the command bar's windows behind it; nothing rewrites these. */
extern void ControlBarLayoutUniform( GameWindow *root, Real anchorFracX, Real anchorFracY );

//-------------------------------------------------------------------------------------------------
/** Logic frames as the whole seconds they will really take at the current logic rate, rounded up
	* and never down to zero. Defined in ControlBarCommand.cpp; every countdown and build time the
	* UI prints goes through it, so they all answer the game speed the same way. */
//-------------------------------------------------------------------------------------------------
extern Int ControlBar_secondsFromFrames( Real frames );
extern Int ControlBar_secondsFromFramesAt( Real frames, Int logicFps );	///< ...at a rate you name

//-------------------------------------------------------------------------------------------------
/** What the build card's draw (W3DCommandBarHelpPopupDraw) puts beside the .wnd's texts: the price and
	* build time at the header's right, then a row of figure cells, each an icon and its value.  Filled by
	* ControlBar::populateBuildTooltipLayout. */
//-------------------------------------------------------------------------------------------------
struct BuildTooltipFigures
{
	enum { MAX_CELLS = 7 };
	/// a card with no figures wears the short top row (<prefix>TipHead*, 38 high at 1080) and its
	/// description starts here (the generator's TIP_TEXT_HEAD)
	enum { HEAD_HEIGHT = 36 };
	UnicodeString cost;									///< empty when there is nothing to pay
	Bool costIsMoney;										///< the money icon goes before it; a science's points go without
	UnicodeString time;									///< empty for none
	Int cellCount;											///< 0: no row, and the description moves up into it
	Int cellIcon[ MAX_CELLS ];					///< ControlBarTooltipImages::ICON_*
	UnicodeString cellValue[ MAX_CELLS ];
};
extern const BuildTooltipFigures& ControlBarBuildTooltipFigures( void );

//-------------------------------------------------------------------------------------------------
/** HUD Edit Mode (2026-12-01): World of Warcraft's Edit Mode for this HUD.  Each piece below
	* is drawn first where it always was, at the size it always had, and then carried: a point p of
	* it lands on anchor + ( p - anchor ) * size + offset, the anchor being the point of the piece that
	* holds still when it grows (the corner or edge it keeps against the screen).  The layout is kept
	* in HudLayout.ini in the user data folder, the offsets as fractions of the screen's width and
	* height and the sizes as fractions of 100%.  None of it is the game's: the logic never reads it,
	* and a replay plays the same under any layout.  The window itself is in QuitMenu.cpp. */
//-------------------------------------------------------------------------------------------------
enum HudElement
{
	HUD_ELEMENT_MINIMAP = 0,						///< ControlBar::CB_PANEL_LEFT, which is why the three come first, in panel order
	HUD_ELEMENT_COMMAND_BAR,						///< CB_PANEL_CENTER: money, power bar, toolbar column and the command grid
	HUD_ELEMENT_SELECTION_BAR,					///< CB_PANEL_RIGHT: the selection and the general's tabs
	HUD_ELEMENT_GENERAL_POWERS,					///< the general's powers tray over the general's tab
	HUD_ELEMENT_SUPERWEAPONS,						///< the superweapon timers' tray against the right edge
	HUD_ELEMENT_PRODUCTION_QUEUE,				///< the production queue's tray over the radar
	HUD_ELEMENT_EVENT_TIMERS,						///< Mirror Madness's counters ("MM ..."): the strike group's timers and its alerts
	HUD_ELEMENT_COORDINATED_STRIKE,			///< the coordinated strike's countdown banner and bar
	HUD_ELEMENT_MATCH_TIMER,						///< the match's clock at the top in the middle
	HUD_ELEMENT_DATE_TIME,							///< the computer's date and time at the top left
	HUD_ELEMENT_MISSION_TIMERS,					///< every other map counter (EA's named timers)
	HUD_ELEMENT_TALKING_HEAD,						///< the Talking Head / Scenario Window above the minimap
	HUD_ELEMENT_CHALLENGE_TIMERS,				///< a Challenge's DBM bars: the five soonest of the computer's mechanics
	HUD_ELEMENT_CHALLENGE_TIMERS_NEXT,	///< ...and the ten after them
	HUD_ELEMENT_PROMOTIONS,							///< (2026-12-05) the General's Promotions window (GeneralsExpPoints.wnd: the stars, Shift+Tab)
	HUD_ELEMENT_STRIKE_GROUPS,					///< (G61) 2026-12-14: the Strike Groups gauge, how many groups still want a target

	HUD_ELEMENT_COUNT
};

/// one piece's place: offset as fractions of the screen's width and height, size as a fraction of 100%,
/// and Hide Bar Art: the bar's or the tray's painting left out, the icons kept on a faint backing
struct HudPlacement
{
	Real x, y, scale;
	Bool hideArt;
};

/// how one piece is carried from where it always was to where the player has put it
struct HudCarry
{
	Real k;						///< the size, 1 at 100%
	Real dx, dy;			///< the offset, whole pixels
	Real ax, ay;			///< the point that holds still while it grows, where it always was
	Real x( Real at ) const { return ax + ( at - ax ) * k + dx; }
	Real y( Real at ) const { return ay + ( at - ay ) * k + dy; }
	Int toX( Real at ) const { return REAL_TO_INT_FLOOR( x( at ) + 0.5f ); }
	Int toY( Real at ) const { return REAL_TO_INT_FLOOR( y( at ) + 0.5f ); }
	Real backX( Real at ) const { return ax + ( at - ax - dx ) / k; }		///< a point on screen back where it always was
	Real backY( Real at ) const { return ay + ( at - ay - dy ) / k; }
	Bool isIdentity( void ) const { return k == 1.0f && dx == 0.0f && dy == 0.0f; }
};

enum
{
	HUD_SIZE_MIN_PERCENT = 50,			///< the smallest a piece goes
	HUD_SIZE_MAX_PERCENT = 200,			///< and the largest: over 100% the same pictures, stretched
	HUD_GRID_MIN = 20,							///< the grid's spacing, at 1080 lines
	HUD_GRID_MAX = 300,
	HUD_GRID_DEFAULT = 100
};

extern HudCarry HudLayout_carry( Int element, Real anchorX, Real anchorY );		///< for the display that is up
extern HudCarry HudLayout_carryFor( Int element, Real displayWidth, Real displayHeight, Real anchorX, Real anchorY );
extern Int HudLayout_points( Int points, Real k );					///< a font's size at a piece's size
extern GameFont *HudLayout_font( GameFont *base, Real k );	///< the same face at a piece's size
extern void HudLayout_report( Int element, const IRegion2D &rect );		///< where a piece is drawn this frame, for Edit Mode
extern Bool HudLayout_reported( Int element, IRegion2D *rect );				///< ...and whether it was, lately
extern void HudLayout_tick( void );																		///< a client frame has gone by
extern const WideChar *HudLayout_label( Int element );
extern HudPlacement HudLayout_get( Int element );
extern void HudLayout_set( Int element, const HudPlacement &place );		///< lays the bar out again for the bar's pieces
extern void HudLayout_resetAll( void );
extern Bool HudLayout_hidesArt( Int element );				///< Hide Bar Art is ticked for it
extern Bool HudLayout_isPreset( void );								///< Reforged's own layout is up rather than Custom
extern void HudLayout_usePreset( Bool preset );
extern void HudLayout_revertElement( Int element );		///< one piece back to what was saved
extern Bool HudLayout_elementDirty( Int element );			///< one piece changed since the last save
extern void HudLayout_writePreference( const char *key, Bool value );	///< Edit Mode's own choices, written at once
extern Bool HudLayout_readPreference( const char *key, Bool fallback );
extern void HudLayout_writePreferenceText( const char *key, const char *value );	///< ...a word rather than a yes or no
/// (2026-12-01) the money tab shows what came in over the last minute too (HudLayout.ini
/// MoneyPerMinute, saved and reverted with the layout); every bar's tab is drawn that much wider
extern Bool HudLayout_moneyPerMinute( void );
extern void HudLayout_setMoneyPerMinute( Bool on );
/// (2026-12-11 G21) the command bar's small round buttons, each of which the player can keep off the bar (HUD Edit Mode,
/// the Command Bar's window, "Small buttons"): the right column's top to bottom, then the left column's
enum HudSmallButton
{
	HUD_SMALL_REWIND, HUD_SMALL_IDLE_INFANTRY, HUD_SMALL_IDLE_VEHICLE, HUD_SMALL_IDLE_AIRCRAFT,
	HUD_SMALL_OPTIONS, HUD_SMALL_IDLE_WORKER, HUD_SMALL_BEACON, HUD_SMALL_CHAT,
	HUD_SMALL_BUTTONS
};
extern Bool HudSmall_hidden( Int button );									///< kept off the bar
extern void HudSmall_setHidden( Int button, Bool hide );
extern const char *HudSmall_window( Int button );					///< its window's name
extern void HudSmall_testHide( UnsignedInt buttons );			///< test only: kept off in memory, never saved
/// (2026-12-11 G22) the small buttons' two columns' heights: 0 where the bar style puts them, up to the room it leaves
/// (the top button at the panel's own top edge); in 2160ths of the screen's height, each bar style its own
enum { HUD_SMALL_SIDE_RIGHT = 0, HUD_SMALL_SIDE_LEFT = 1, HUD_SMALL_SIDES = 2 };
enum { HUD_SMALL_HEIGHT_GLASS = 32 };																///< Frosted Glass's own (G21's lift)
extern Int HudSmall_height( Int side );
extern Int HudSmall_heightMax( Int side );
extern void HudSmall_setHeight( Int side, Int height );					///< ...both by the same step while "together"
extern Bool HudSmall_together( void );
extern void HudSmall_setTogether( Bool together );
extern void HudSmall_setHeightRange( Int maxRight, Int maxLeft, Int byDefault );	///< ControlBarScheme::init: the bar worn
extern void HudSmall_testHeights( Int right, Int left );			///< test only: in memory, never saved (-1 the player's)
extern Int HudFont_chosen( void );														///< (G23) the HUD's font family (GlassFont_families)
extern void HudFont_choose( Int family );
extern void HudFont_ensureLoaded( void );
extern void HudSmall_setRewindSlot( Bool known, Int dx, Int dy );	///< the Rewind button's laid-out place, from the idle infantry button
extern Bool HudSmall_rewindSlot( ICoord2D *offset );				///< ...and FALSE where the scheme has none
/// what the player earned over the last minute of game time (ScoreKeeper's total earned, read once a game
/// second), -1 with the setting off; only read, nothing the game computes changes
extern Int HudMoney_perMinute( Player *player );
/// " (+1,234/min)", the thousands grouped as the bar groups its money
extern UnicodeString HudMoney_perMinuteText( Int perMinute, Bool grouped );
/// the money and the money per minute are two things in the tab: the readout gadget shows the
/// money alone, in the part of the tab kept for the widest amount, and the per minute is drawn beside it in a
/// part of its own (W3DPowerDraw), so a change in the one never moves the other.  The figure to draw, -1: none
extern void HudMoney_setShown( Int perMinute );
extern Int HudMoney_shown( void );
/// the widest amount the readout is laid out for, as it would read: "$ 999,999" (no "$" when the painting has it)
extern UnicodeString HudMoney_widestAmountText( Bool signPainted, Bool grouped );
/// a count that goes up whenever the bar's scheme lays the readout out again, so it is written afresh
extern Int HudMoney_layoutStamp( void );
extern void HudMoney_layoutChanged( void );
extern AsciiString HudLayout_readPreferenceText( const char *key, const char *fallback );
extern const char *HudLayout_key( Int element );			///< its name in HudLayout.ini
extern void HudLayout_save( void );					///< HudLayout.ini, and what Revert goes back to
extern void HudLayout_saveElement( Int element );	///< (G65) one piece's place written to HudLayout.ini at once, the rest left
extern void HudLayout_revert( void );				///< what was saved, grid settings and all
extern Bool HudLayout_isDirty( void );				///< anything changed since the last save
extern Int HudLayout_gridSpacing( void );		///< at 1080 lines
extern void HudLayout_setGridSpacing( Int spacing );
extern Bool HudLayout_showGrid( void );
extern void HudLayout_setShowGrid( Bool show );
extern Bool HudLayout_snap( void );
extern void HudLayout_setSnap( Bool snap );

/// a window's font before the HUD layout sized it, for what copies a bar window's lettering
extern GameFont *ControlBar_unscaledFont( GameWindow *window );

/** (2026-12-01) Each of the bar's three pieces - minimap, command bar, selection bar - slides down
	* on a small button of its own in the bar's theme colour, a triangle beside the piece's frame (the selection
	* bar's on the left of its left edge, the command bar's and the minimap's on the right of their right edges);
	* the big button still takes all three.  How far each goes, and how far the big button takes them, is set in
	* HUD Edit Mode (HudLayout.ini, saved and reverted with the layout): 100% leaves a tenth of the screen of the
	* piece showing, as EA's big button always did.  Down or up is this match's, as the big button's is.
	* (2026-12-05) Every slide in steps of 1% (any whole percent can be typed); and the
	* Talking Head window has a slide of its own, HUD_DROP_TALKING_HEAD_WINDOW (HudLayout.ini TalkingHeadSlideDown): how far
	* to the left its small button puts it away, 100% all the way off the screen as it always went. */
enum { HUD_DROP_ALL = 3, HUD_DROP_TALKING_HEAD_WINDOW = 4, HUD_DROP_SETTINGS = 5, HUD_DROP_MIN_PERCENT = 10, HUD_DROP_MAX_PERCENT = 100 };
extern Int HudDrop_percent( Int which );									///< 0-2 the pieces (HUD_ELEMENT_*), HUD_DROP_ALL the big button, HUD_DROP_TALKING_HEAD_WINDOW its window's
extern void HudDrop_setPercent( Int which, Int percent );
extern Bool HudDrop_isDown( Int piece );
extern void HudDrop_toggle( Int piece );
extern void HudDrop_raiseAll( void );											///< a new match, Edit Mode opening
extern Real HudDrop_pixels( Int piece, Real displayWidth, Real displayHeight );	///< how far it is down now, 0: up
extern void HudDrop_minimapFrame( Real *right, Real *top );	///< the minimap frame's right edge and top in design units
/// the theme colour of a piece's painting (its side's: America green, China red, GLA orange), for its button
extern Color HudTheme_color( Int piece, Int alpha );
/** (hud3, 2026-12-03) ControlBar Pro's and the
	* Competitive Edition's pieces get small square buttons instead of the triangles: a copy of the big down button (the
	* Competitive Edition's of its star tab) in that button's colour, in a little housing on the frame - the selection
	* bar's at its top left corner, the command bar's at its top right, the minimap's left of the attack lamp - and the
	* Talking Head window a bigger one on its right side.  Each rides down with its bar and points up while it is down;
	* 100% is all the way down (each piece to its own line, the big button too); a right-click opens the bar's own
	* little window with its slide (only this bar), live while dragged.  Each has its own colour or follows the theme
	* (the colour profiles), and the minimap's and selection bar's blink in their alarm's colour while their bar is
	* down.  Classic and Reforged's own keep the triangles. */
enum { HUD_SLIDE_BUTTONS = 4, HUD_SLIDE_TALKING_HEAD = 3 };
extern Bool HudDrop_bigButtonPerPiece( void );								///< the big button takes each piece to its own line
extern void HudDrop_setPreview( Int which, Int percent );				///< a slide being dragged: that bar (HUD_DROP_ALL all, HUD_DROP_TALKING_HEAD_WINDOW the Talking Head window) shown so far down; -1 off
extern Int HudSlideButton_ofElement( Int element );							///< the button of a piece's window (0-3), -1 none
extern Bool HudSlideButton_rect( Int which, IRegion2D *rect );		///< where it stands this frame; FALSE: not on the screen
extern const WideChar *HudSlideButton_name( Int which );				///< its bar's name
extern Bool HudSlideButton_hasAlarm( Int which );								///< the minimap's and the selection bar's
extern Bool HudSlideButton_isSquare( Int which );								///< ControlBar Pro's or the Competitive Edition's (the others' are triangles)
extern void HudSlideButton_drawPreview( Int which, const IRegion2D &box, Bool blinkLit );	///< Edit Mode's preview of it
extern void HudSlideButton_testBlink( Int which );							///< the test build's pictures: blinking as on its alarm (-1 none)
extern Bool HudSlideButton_followsTheme( Int which );
extern Int HudSlideButton_hue( Int which );
extern Real HudSlideButton_shade( Int which );
extern void HudSlideButton_set( Int which, Int hue, Real shade );	///< its own colour
extern void HudSlideButton_setFollowsTheme( Int which, Bool follows );
extern Color HudSlideButton_swatch( Int which );
extern Bool HudSlideButton_blinks( Int which );
extern void HudSlideButton_setBlinks( Int which, Bool on );
extern void HudSlideButton_dragAlong( Int which, Int x, Int y );		///< (hud3e) Edit Mode: slid along its edge under the pointer
extern void HudSlideButton_resetAlong( Int which );							///< (hud3e) back to its own place on its edge
extern Bool HudSlideButton_alongMoved( Int which );							///< (hud3e) moved along its edge from its own place
extern void HudSlideButton_setAlong( Int which, Int thousandths );	///< (hud3e) the test pictures: a place along its edge (-1 its own)
extern void HudSlideButton_saveNow( Int which );								///< its bar's slide and blink written at once (the in-game window); the Talking Head's its slide
extern void HudSlideWindow_open( Int which );										///< QuitMenu.cpp: the button's own little window
extern void HudSlideWindow_close( void );
extern Bool HudSlideWindow_isOpen( void );

/** (2026-12-01) The Talking Head / Scenario Window: StarCraft's portrait window, a little
	* bigger than the minimap and above it, framed in the minimap's own painting (its top, the top-right panel
	* and all, mirrored below it so the bottom curves in the same way), black inside.  The talking heads a map's
	* scripts play "in the radar" and the scenario films (Mirror Madness's picture in picture) play in it instead
	* of over the minimap.  On or off in HUD Edit Mode (HudLayout.ini TalkingHeadWindow, saved with the layout),
	* moved and sized there like any piece; its own small button at its right slides it down behind the minimap,
	* and while it is down or off the films play over the minimap as they always did.
	* (2026-12-05) Put away, it slides to the left by its own slide (HUD_DROP_TALKING_HEAD_WINDOW, set in its Edit
	* Mode window and its small button's window): at 100% all of it off the screen, only its button showing; below that the
	* rest of it stays on the screen where it stopped, its button at its edge, empty (parked, it never shows a film). */
extern Bool HudTalkingHead_on( void );
extern void HudTalkingHead_setOn( Bool on );
/** (2026-12-05 G12) not everybody wants the clocks on the screen
	* while playing: the Match Timer's and the Date & Time's "Show
	* while playing".  Unticked, nothing of the piece is
	* drawn in a match; HUD Edit Mode still draws it, faded, where it is, so it can be picked and ticked again.  Only seen:
	* the match's clock goes on counting either way.  Saved with the layout (MatchTimerShown, DateTimeShown); every other
	* piece always shows */
extern Bool HudLayout_hasShowWhilePlaying( Int element );
extern Bool HudLayout_showWhilePlaying( Int element );
extern void HudLayout_setShowWhilePlaying( Int element, Bool on );
extern Bool HudTalkingHead_isDown( void );
extern void HudTalkingHead_toggleDown( void );
extern Bool HudTalkingHead_showsFilms( void );								///< on and out: the films play in it, not over the minimap
/// (hud3, picture 6) the window pops up only while something plays; the pop-ups can be turned off (voice only)
extern Bool HudTalkingHead_popups( void );
extern void HudTalkingHead_setPopups( Bool on );									///< written at once (Edit Mode and Options > Interface)
extern void HudTalkingHead_testSet( Bool out );									///< the test build's pictures: out at its place, or parked
extern Bool ( *TheHudFilmPictureLive )( void );								///< the device's: Mirror Madness's picture in picture is filming
extern Bool HudTalkingHead_rect( IRegion2D *outer, IRegion2D *inner );	///< where it is drawn now (outer frame, inner screen); FALSE: not up

/** (2026-12-01) The Superweapon Timers piece's own settings in HUD Edit Mode, saved with
	* the layout: how many timers its tray shows (the rest behind its "+N" tab), and a countdown spoken in DBM's
	* female voice, Corsica (Data\audioforsuperweapontimers\Corsica\SuperweaponCount5..1.wav), as a superweapon
	* comes ready: from 5, from 3, or none.  Only heard: nothing the game computes reads it.
	* (2026-12-04) the player says how many timers there are, how many of them
	* to a row and how many rows down: up to 48 timers, up to 12 to a row and 8
	* rows down (at 100% that is 1224 x 616 pixels at 1440 lines, ending above the general's powers).  Timers, Per Row and
	* Rows always agree: the rows are as many as the timers need at that many to a row, the last one short when they do
	* not fill it; Rows set by hand fills that many rows; more timers than 8 rows hold
	* widen the rows.  And the padding: the space between two pictures, a percent of the
	* space there always was (100), 0 touching.  Saved with the layout (SuperweaponTimersShown, SuperweaponTimersColumns,
	* SuperweaponTimersPadding); in every bar style.
	* (2026-12-05) a big skirmish can have more than 48: up
	* to 120 timers, 12 to a row and 10 rows down (at 100%
	* 1224 x 770 pixels at 1440 lines, a little over half
	* the screen's height).  A row that would reach past the screen's foot, at a big Size or placed low, waits behind the
	* "+N" tab with the rest (InGameUI.cpp, superweaponCellsOnScreen); a tray on the screen is drawn as it always was.
	* And Corsica's countdown can count the enemies' superweapons
	* only, SuperweaponCountdownEnemyOnly; EA's own voice lines are as
	* they were.
	* (2026-12-05 G11) The countdown's voice is a choice (Corsica, Kolt), Edit Mode plays it with a Play button, and
	* "Count for" is a menu of nine: every superweapon, the enemies' (all, or nukes, particle cannons or Scud Storms only),
	* the friendly ones (the same).
	* (2026-12-11 G17) ...and "Count for" became the Timers menu: tick boxes by general and side, for what the tray
	* shows and for what the voice counts (HudSuperweapons_tick). */
enum
{
	HUD_SUPERWEAPON_CELLS_MAX = 120,			///< the most timers the tray shows (it was 12, then 48)
	HUD_SUPERWEAPON_CELLS_DEFAULT = 12,		///< as it always was: two rows of six
	HUD_SUPERWEAPON_COLUMNS_MAX = 12,
	HUD_SUPERWEAPON_COLUMNS_DEFAULT = 6,
	HUD_SUPERWEAPON_ROWS_MAX = 10,				///< (2026-12-05) it was 8: 12 to a row and 10 rows hold the 120
	HUD_SUPERWEAPON_PADDING_MAX = 400,		///< percent of the space between the pictures there always was
	HUD_SUPERWEAPON_PADDING_DEFAULT = 100
};

/** (2026-12-05 G13) The Production Queue piece's own settings in HUD Edit Mode, settings
	* like the superweapon tray's: how many to a row (4, as it always was), how many rows (1;
	* more rows stand on the row before, above the radar), the space between two pictures (a percent of the space there always
	* was, 0 touching) and the size of each picture's seconds (a percent).  Saved with the layout (ProductionQueuePerRow,
	* ProductionQueueRows, ProductionQueuePadding, ProductionQueueNumberSize); in every bar style.  Only seen. */
enum
{
	HUD_PRODUCTION_COLUMNS_MAX = 12,
	HUD_PRODUCTION_COLUMNS_DEFAULT = 4,
	HUD_PRODUCTION_ROWS_MAX = 8,
	HUD_PRODUCTION_PADDING_MAX = 400,
	HUD_PRODUCTION_PADDING_DEFAULT = 100,
	HUD_PRODUCTION_NUMBER_MIN = 50,
	HUD_PRODUCTION_NUMBER_MAX = 250,
	HUD_PRODUCTION_NUMBER_DEFAULT = 100
};
extern Int HudProduction_columns( void );
extern void HudProduction_setColumns( Int columns );
extern Int HudProduction_rows( void );
extern void HudProduction_setRows( Int rows );
extern Int HudProduction_padding( void );
extern void HudProduction_setPadding( Int percent );
extern Int HudProduction_numberSize( void );
extern void HudProduction_setNumberSize( Int percent );
/// (2026-12-05 G14) the 3D cards over the buildings have a size of
/// their own: the cards' size, -100 to +100, 0 today's, +100 30% bigger
/// and -100 30% smaller; the hand still stands on its foot over the factory.  On the Production Queue's window; saved with the
/// layout (ProductionCardSize).  Only seen
enum { HUD_PRODUCTION_CARD_SIZE_MAX = 100 };
extern Int HudProduction_cardSize( void );
extern void HudProduction_setCardSize( Int percent );
extern Real HudProduction_cardScale( void );		///< 0.7 to 1.3

/** (2026-12-01) Challenge timers, after Deadly Boss Mods: in a Generals Challenge or Mirror Madness
	* match, the followed computer base's attack waves, powers, map timers and the money its scripts wait for, as DBM
	* bars in two windows (ControlBar.cpp).  Read between two ticks and only read. */
/** (2026-12-01) The HUD's colours, picked in Edit Mode and saved with the layout: the theme colour (the
	* pieces' slide-down triangles and the rest the HUD draws in the side's colour), and the two alarms' colours -
	* the radar's under-attack lamp (the minimap's window) and the general's promotion stars (the selection bar's) - each
	* its art's own unless the player picks one, by hue and shade, on its own or linked to the other.  Kept in colour
	* profiles: Default, which is the own colours and never changes, and three of the player's. */
enum { HUD_COLOR_THEME = 0, HUD_COLOR_PROFILES = 4 };
enum { HUD_ALARM_ATTACK = 0, HUD_ALARM_PROMOTION = 1, HUD_ALARMS = 2 };
extern Int HudColor_choice( Int kind );									///< 0: the own colour; else a palette entry
extern void HudColor_step( Int kind );										///< the next palette entry (Default turns into Profile 1)
extern Int HudColor_choices( Int kind );
extern const WideChar *HudColor_name( Int kind, Int choice );
extern Bool HudColor_rgb( Int kind, Int choice, Int *r, Int *g, Int *b );	///< FALSE for the own colour
extern Int HudColor_profile( void );											///< 0 Default, 1-3 the player's
extern void HudColor_stepProfile( void );
extern const WideChar *HudColor_profileName( Int profile );
extern Bool HudAlarm_isOwn( Int alarm );										///< the art's own colour
extern Int HudAlarm_hue( Int alarm );												///< 0-359
extern Real HudAlarm_shade( Int alarm );										///< 0 white, 0.5 the colour itself, 1 black
extern void HudAlarm_set( Int alarm, Int hue, Real shade );	///< linked: the other one too
extern void HudAlarm_setOwn( Int alarm );										///< back to the art's own (linked: both)
extern Bool HudAlarm_linked( void );
extern void HudAlarm_setLinked( Int from, Bool linked );		///< linking gives the other alarm this one's colour
extern Color HudAlarm_swatch( Int alarm );									///< the colour as picked, or the art's own one
extern Color HudAlarm_colorOf( Int hue, Real shade );				///< a hue at a shade, as the alarms take it
extern const Image *HudAlarm_art( Int alarm, Bool lit );		///< Edit Mode's preview: the alarm as the bar draws it, lit or not
extern Bool HudAlarm_elementDirty( Int element );						///< Edit Mode: the minimap's / selection bar's alarm changed
extern void HudAlarm_revertElement( Int element );
extern void HudAlarm_setPreview( Int alarm, Bool on );			///< Edit Mode: blink it on the bar while it is being picked
extern void HudAlarm_testHoldLit( Bool hold );							///< the test build's pictures: the preview held lit
extern const Image *HudAlarm_attackLampArt( void );					///< the lamp's lit picture the scheme put up (ControlBarScheme.cpp)
extern void HudAlarm_setAttackLampArt( const Image *lit );
extern void HudAlarm_setStarDisabledArt( const Image *art );	///< the star button's disabled picture the scheme put up (an observer's is disabled)
/// (2026-12-04) a colour typed as its code in Edit Mode (#RRGGBB): kept exactly as typed, in the profile up, saved with
/// it under the same keys as the picked ones; the slides take it on from the hue and shade nearest it.  0xRRGGBB
extern void HudColor_setRgb( Int kind, Int rgb );								///< the theme colour ("Custom")
extern Int HudColor_shownRgb( Int kind );												///< the theme colour shown now (the side's own on Side's Own)
extern void HudAlarm_setRgb( Int alarm, Int rgb );							///< linked: the other one too
extern void HudSlideButton_setRgb( Int which, Int rgb );				///< its own colour, no longer the theme's
/// the device's half: a picture made from pixels (0xAARRGGBB, rows from the top), and let go of again
extern const Image *( *TheHudImageFromPixels )( const UnsignedInt *argb, Int width, Int height );
extern void ( *TheHudImageRelease )( const Image *image );

extern void ChallengeTimers_update( void );		///< once a client frame, from ControlBar::update
extern void ChallengeTimers_reset( void );		///< the match is over
extern void ChallengeTimers_forShow( Bool on );	///< the test build's pictures: a skirmish replay's computer players shown so
extern Int HudSuperweapons_cells( void );
extern void HudSuperweapons_setCells( Int cells );					///< more than 10 rows hold widen the rows
extern Int HudSuperweapons_columns( void );								///< (2026-12-04) timers to a row
extern void HudSuperweapons_setColumns( Int columns );			///< fewer timers when 10 rows no longer hold them
extern Int HudSuperweapons_rows( void );									///< as many as the timers need, at that many to a row
extern void HudSuperweapons_setRows( Int rows );						///< that many full rows
extern Int HudSuperweapons_padding( void );								///< the space between the pictures, percent; 0 touching
extern void HudSuperweapons_setPadding( Int percent );
extern Int HudSuperweapons_countdown( void );						///< 0, 3 or 5
extern void HudSuperweapons_setCountdown( Int from );

/// (2026-12-05 G11) the countdown's voices, each with its 5 to 1 recorded.
/// Saved with the layout (SuperweaponCountdownVoice); only heard
enum
{
	HUD_SUPERWEAPON_VOICE_CORSICA = 0,		///< DBM's female voice, as it always was
	HUD_SUPERWEAPON_VOICE_KOLT,						///< the Coordinated Strike's own countdown voice
	HUD_SUPERWEAPON_VOICES
};
extern Int HudSuperweapons_voice( void );
extern void HudSuperweapons_setVoice( Int voice );
extern const WideChar *HudSuperweapons_voiceName( Int voice );
/// (G66) the countdown voices (InGameUI.cpp), read from Data\Voices\Countdowns: a voice in one style a choice ("Kwai, emotional"),
/// saved by its key ("Kwai|Emotional"; a voice of one style by its name, "Corsica"); find gives -1 for a key no longer there.
/// HudSuperweapons_voice and StrikeGauge_voice are choices of these.
extern Int CountdownVoices_count( void );
extern const WideChar *CountdownVoices_name( Int choice );
extern const char *CountdownVoices_key( Int choice );
extern Int CountdownVoices_find( const AsciiString& key );

/// the kinds of superweapon the timers know
enum { HUD_COUNT_KIND_ANY = 0, HUD_COUNT_KIND_NUKE, HUD_COUNT_KIND_PARTICLE_CANNON, HUD_COUNT_KIND_SCUD_STORM };

/** (2026-12-11 G17) the timers by
	* general, each with his
	* superweapon (the Boss General's
	* three each their own,
	* and a row for anything else, a superweapon taken from another side), and by side: the local player's enemies', his
	* allies' and his own.  A timer is on the tray only where its row's Show tick for its side is on, and the countdown voice
	* counts it only where its Voice tick is; Eva's lines are as they were.  One with no side of his own (a replay's viewer, an
	* observer) goes by the row: any of its Show (Voice) ticks.  Everything on, as it always was.  Saved with the layout, a row
	* a key (SuperweaponTimer<key>: the ticks' mask); a layout saved before reads its "Count for" choice into the Voice ticks */
enum
{
	HUD_SW_ROW_USA = 0, HUD_SW_ROW_AIRF, HUD_SW_ROW_LAZR, HUD_SW_ROW_SUPW,
	HUD_SW_ROW_CHINA, HUD_SW_ROW_TANK, HUD_SW_ROW_INFA, HUD_SW_ROW_NUKE,
	HUD_SW_ROW_GLA, HUD_SW_ROW_CHEM, HUD_SW_ROW_DEMO, HUD_SW_ROW_SLTH,
	HUD_SW_ROW_BOSS_NUKE, HUD_SW_ROW_BOSS_CANNON, HUD_SW_ROW_BOSS_SCUD,
	HUD_SW_ROW_OTHER,
	HUD_SW_ROWS
};
enum { HUD_SW_SIDE_ENEMY = 0, HUD_SW_SIDE_ALLY, HUD_SW_SIDE_OWN, HUD_SW_SIDES };
enum { HUD_SW_GROUP_USA = 0, HUD_SW_GROUP_CHINA, HUD_SW_GROUP_GLA, HUD_SW_GROUP_BOSS, HUD_SW_GROUP_OTHER, HUD_SW_GROUPS };
extern Int HudSuperweapons_rowGroup( Int row );									///< HUD_SW_GROUP_
extern const WideChar *HudSuperweapons_rowName( Int row );
extern const WideChar *HudSuperweapons_groupName( Int group );
extern Bool HudSuperweapons_tick( Int row, Int side, Bool voice );		///< Show (voice FALSE) or Voice
extern void HudSuperweapons_setTick( Int row, Int side, Bool voice, Bool on );
extern Bool HudSuperweapons_allTicked( void );								///< every tick on, as it always was
/// the row of a superweapon of this kind (HUD_COUNT_KIND_) its owner's general (his player template) has
extern Int HudSuperweapons_rowOf( const AsciiString& playerTemplate, Int kind );

/// (2026-12-05 G11) Edit Mode's Play button (InGameUI.cpp): the countdown as it is set, in its voice, a number a second
/// by the clock (the match may be paused under Edit Mode), the playhead at its end a second after "1"; nothing while it is Off
extern void SuperweaponCountdown_previewPlay( void );
extern void SuperweaponCountdown_previewStop( void );
extern Bool SuperweaponCountdown_previewPlaying( void );
extern Real SuperweaponCountdown_previewAt( Int *saying );		///< the playhead, 0 to 1, and the number being said (0: none)
extern void SuperweaponCountdown_previewUpdate( void );			///< once a frame while Edit Mode is up

extern Bool HudEditMode_isOn( void );
/// Edit Mode is on and the piece is ticked in its list: a piece with nothing to show reports where its box goes
extern Bool HudEditMode_showsPlaceholder( Int element );
extern void HudEditMode_open( void );		///< the Escape menu's Edit Mode button
extern void HudEditMode_update( void );	///< once a client frame, from ControlBar::update
extern void HudEditMode_testScene( Int scene );	///< the test build's unattended pictures (ZH_REPLAY_AUTOTEST "30:S")

/** (2026-12-04) Typing a value (QuitMenu.cpp): a click on a percentage and it can be
	* typed, and a colour's code the same way.  One box at a time, anywhere: HUD Edit
	* Mode's windows, a small slide button's own window, the glass replay bar's pages.  It opens with the value it has all
	* picked, so what is typed replaces it; digits (a colour: its code, with or without '#', 3 or 6 of them) and Backspace;
	* Enter or a press anywhere else puts it in, kept to the field's range and rounded to its step; Escape leaves it as it
	* was.  While it is open the window it is in has the keyboard: nothing typed reaches the game or Edit Mode's own keys.
	* A window's own drawing shows the box (HudTyping_text, _isPicked, _caretShown) and says where it is (HudTyping_setBox);
	* its press hands HudTyping_pressAt the point first and its keys go to HudTyping_key; its system callback takes the
	* keyboard focus while HudTyping_isOn() and tells HudTyping_windowGone when it is destroyed. */
enum { HUD_TYPING_NUMBER = 0, HUD_TYPING_COLOUR };
struct HudTypingField
{
	Int id;																		///< what is typed: any number no other typed value on screen has
	Int kind;																	///< HUD_TYPING_NUMBER or HUD_TYPING_COLOUR
	Int lo, hi, step;													///< a number's range, and the step its slider keeps to
	const WideChar *suffix;										///< written after a number, quieter ("%"); never NULL
	std::function< Int( void ) > get;					///< the value now (a colour: 0xRRGGBB)
	std::function< void( Int ) > set;					///< ...and what puts a typed one in
};
extern HudTypingField HudTyping_number( Int id, Int lo, Int hi, Int step, const WideChar *suffix,
																				std::function< Int( void ) > get, std::function< void( Int ) > set );
extern HudTypingField HudTyping_colour( Int id, std::function< Int( void ) > get, std::function< void( Int ) > set );
extern UnicodeString HudTyping_colourCode( Int rgb );		///< "#RRGGBB"
/// the box opens over 'box' (pixels); 'keys' is the window that takes the keyboard while it is open
extern void HudTyping_begin( const HudTypingField &field, const IRegion2D &box, GameWindow *keys );
extern Bool HudTyping_isOn( void );
extern Bool HudTyping_isFor( Int id );
extern const HudTypingField *HudTyping_field( void );		///< what is being typed, NULL none
extern UnicodeString HudTyping_text( void );						///< what is in the box
extern Bool HudTyping_isPicked( void );									///< ...still the value it opened with, all of it picked
extern Bool HudTyping_caretShown( void );								///< the caret's blink
extern void HudTyping_setBox( const IRegion2D &box );		///< where the box is drawn this frame (a press on it is its own)
extern Bool HudTyping_pressAt( Int x, Int y );					///< a press: TRUE on the box; anywhere else it puts in what was typed
extern Bool HudTyping_key( UnsignedByte key, Int state );	///< a key (GWM_CHAR): TRUE, eaten, while a box is open
extern void HudTyping_commit( void );
extern void HudTyping_cancel( void );
extern void HudTyping_windowGone( GameWindow *window );	///< the window that has its keys is destroyed: it is left as it was
extern void HudTyping_update( void );										///< once a client frame (HudEditMode_update)
// (2026-12-01) the Selection Bar's logo, with nothing selected: the general's own, or one the player
// picks in HUD Edit Mode from the AddOns\SelectionBarLogos folder (its Logos.txt names them)
extern Int HudLogo_count( void );													///< the folder's pictures that loaded
extern UnicodeString HudLogo_name( Int logo );						///< the menu's name for one
extern const Image *HudLogo_image( Int logo );						///< ...and its picture
extern Int HudLogo_chosen( void );												///< the one picked, -1 for the general's own
extern void HudLogo_choose( Int logo );										///< pick one, -1 for the general's own; saved with the layout
extern const Image *HudLogo_ownImage( void );							///< the local side's or general's own, NULL for none
extern const Image *HudLogo_forSelectionBar( void );			///< what the bar shows with nothing selected, NULL: the bar's own
extern const Image *HudLogo_barImage( void );							///< the bar's own emblem, the scheme's RightHUDImage
extern Int HudLogo_ownIndex( void );										///< the logo the side wears with none picked (USA's without one of its own)
/// (2026-12-04) how opaque the logo is drawn, 0-100 (100: as it always was), in every bar style; saved with the
/// layout (SelectionBarLogoOpacity=...), the Selection Bar's window sets it
extern Int HudLogo_opacity( void );
extern void HudLogo_setOpacity( Int percent );
// (2026-12-01) the bar's style, picked in HUD Edit Mode's main window: Reforged's own painting, or one
// of the game folder's Frames\<style>\ folders (Style.ini, and About.txt naming it and its makers)
extern Int HudStyle_count( void );											///< 0 is Reforged's own
extern UnicodeString HudStyle_name( Int style );
extern UnicodeString HudStyle_credits( Int style );
extern AsciiString HudStyle_key( Int style );								///< its folder in Frames, empty for Reforged's own
extern const char *HudStyle_folder( void );									///< "Frames\\"
extern Int HudStyle_chosen( void );											///< the style picked, 0 for Reforged's own
extern void HudStyle_choose( Int style );									///< saved with the layout; the bar wears it at once
extern AsciiString HudStyle_chosenKey( Int element );				///< a bar piece's style's folder, empty for Reforged's own
// (2026-12-04) Frosted Glass (GameClient/GlassPanel.h): a style whose Style.ini schemes carry GlassLook draws
// the bar as glass; the look can be changed in HUD Edit Mode and is saved with the layout (GlassLook=...)
extern Int HudGlass_look( Int element );										///< the glass look a piece wears (GlassLookIndex), -1 for a painting
extern Int HudGlass_chosenLook( void );											///< the look picked in Edit Mode, -1: the style's own
extern void HudGlass_chooseLook( Int look );									///< saved with the layout; -1 back to the style's own
extern void HudGlass_drawTalkingHead( const IRegion2D &outer, const IRegion2D &inner );	///< the Talking Head window as glass
extern Bool HudGlass_drawSlideButton( Int which, const IRegion2D &housing, Bool hot, Int arrow, UnsignedInt blinkColour );	///< a small slide button as glass
extern void HudGlass_drawPowerCell( Int x0, Int y0, Int x1, Int y1 );		///< a general's power's cell in the tray, as glass
extern void HudGlass_drawPanel( const IRegion2D &box, Int element );		///< any window of the bar's (the General's Promotion) as a glass slab
extern Bool HudGlass_isOn( void );												///< the bar (its command bar) wears Frosted Glass
extern Int HudGlass_pieceOfWindow( GameWindow *win );					///< HUD_ELEMENT_MINIMAP / _COMMAND_BAR / _SELECTION_BAR a bar window is on, -1
extern Int HudGlass_menuLook( void );											///< the look windows over the bar wear (the command bar's); -1 none
extern Int HudGlass_edgeBending( void );										///< GLASS_BENDING_*, saved with the layout (GlassEdgeBending=...)
extern void HudGlass_setEdgeBending( Int bending );
extern Int HudGlass_darkLayer( void );											///< 0-100, saved with the layout (GlassDarkLayer=...)
extern void HudGlass_setDarkLayer( Int percent );
extern Int HudGlass_frost( void );													///< 0-100, saved with the layout (GlassFrost=...)
extern void HudGlass_setFrost( Int percent );
/// (2026-12-05 G10c) how far in from the glass's edge the dark layer and the frost start, 0-100 % of the rounded edge's
/// width (GlassLook_setDarkEdge / GlassLook_setFrostEdge, GlassPanel.h): HUD Edit Mode's Glass window and the replay bar's
/// Glass page, saved with the layout (GlassDarkEdge=..., GlassFrostEdge=...; GLASS_DARK_EDGE_DEFAULT, GLASS_FROST_EDGE_DEFAULT)
extern Int HudGlass_darkEdge( void );
extern void HudGlass_setDarkEdge( Int percent );
extern Int HudGlass_frostEdge( void );
extern void HudGlass_setFrostEdge( Int percent );
/// (2026-12-04 G4) a glass bar's own glass colour: the look's tinted layer on its slab takes it, full in the bar's
/// middle and fading back to the look's own tint toward its edges.  Minimap, Command Bar, Selection Bar, General's Powers
/// and Talking Head each have their own, set in their Edit Mode window ("Glass Colour") and saved with the layout
/// (HudLayout.ini <Piece>GlassColour = -1 none, or RRGGBB), with Save and Revert as the rest.  (2026-12-05) And the
/// General's Promotions window: its pane and its bubble (GlassPromotion.cpp), PromotionsGlassColour
extern Bool HudGlass_hasColour( Int element );												///< it can have one: one of the six, wearing glass now
extern Int HudGlass_colour( Int element );														///< -1 none (the look's own), else 0xRRGGBB
extern void HudGlass_setColour( Int element, Int rgb );								///< exactly this colour, -1 none (a typed colour code's way in)
extern Int HudGlass_colourHue( Int element );													///< the picker's colour 0-359: its own, or with none the look's tint's
extern Real HudGlass_colourShade( Int element );											///< ...and its shade: 0 white, 0.5 the colour itself, 1 black
extern void HudGlass_setColourHueShade( Int element, Int hue, Real shade );	///< the picker's two slides: a colour of its own
extern Color HudGlass_colourSwatch( Int element );										///< what the picker shows: its own, or the look's own tint
extern UnsignedInt HudGlass_panelColour( Int element );								///< for GlassPanel::colour: 0 none, else 0xFFRRGGBB
extern Bool HudGlass_talkingHeadScreen( const IRegion2D &outer, IRegion2D *inner );	///< the Talking Head's screen in its glass frame
extern void HudGlass_drawPictureFrame( Int x0, Int y0, Int x1, Int y1, Real radiusPx );	///< the rounded frame over a picture in a well
extern void HudGlass_beginPictureRound( Int x0, Int y0, Int x1, Int y1, Real radiusPx );	///< (G21) what is drawn now is cut to that frame's round corners...
extern void HudGlass_endPictureRound( void );																						///< ...till this
extern Bool HudGlass_isPictureWindow( GameWindow *window );					///< a cameo, the portrait or an upgrade cell, under glass
/// (2026-12-11) a general's power on the tray whose letter the selection's own bar holds now (its plate goes grey)
extern Bool HudPowers_keyTaken( GameWindow *window );
/// (2026-12-11; G19) the powers path (GeneralsExpPoints.cpp): the general's powers picked in advance, in order, and
/// bought one by one as the promotions bring the points.  The promotion window's Path button turns picking on - a click on
/// a power then puts it on the path (with the earlier levels it needs before it) or takes it off (with what needs it) -
/// and Clear empties it.  Each general (player template) has his own, kept in PowersPath.ini until it is cleared
extern Bool PowersPath_allowed( void );						///< the window shows the local player's own general, live
extern Bool PowersPath_editing( void );						///< a click on a power picks it for the path instead of buying it
extern void PowersPath_setEditing( Bool on );
extern Int PowersPath_place( ScienceType science );	///< 1.. its place on the path, 0 not on it
extern Bool PowersPath_isNext( ScienceType science );	///< the power the next point goes to
extern void PowersPath_toggle( ScienceType science );	///< picking: on the path, or off it
extern void PowersPath_clear( void );
extern void PowersPath_update( void );							///< ControlBar::update: the next power on the path bought when the points are there
/// (G70) the powers path kept under a name for this general (his player template), PowersPathProfiles.ini, and put back with a
/// click: the Profile button beside Clear opens their menu (GlassPromotion.cpp).  The local player's own general, live, as the path
enum { PATH_PROFILE_LIMIT = 10, PATH_PROFILE_NAME_CHARS = 24 };
enum { PATH_PROFILE_SAVED = 0, PATH_PROFILE_SAVED_OVER, PATH_PROFILE_NO_NAME, PATH_PROFILE_NO_PATH, PATH_PROFILE_FULL, PATH_PROFILE_NOT_NOW };
extern Int PowersPathProfiles_count( void );								///< this general's, in the order of their names
extern UnicodeString PowersPathProfiles_name( Int i );
extern Bool PowersPathProfiles_isCurrent( Int i );						///< the path is this one as it stands
extern UnicodeString PowersPathProfiles_general( void );			///< the general's name, as the game writes it
extern Int PowersPathProfiles_save( const UnicodeString &name );	///< the path under that name: PATH_PROFILE_*
extern void PowersPathProfiles_load( Int i );									///< the path is this one now
extern void PowersPathProfiles_remove( Int i );
extern Bool HudGlass_drawPower( Int consumption, Int production, Int pendingConsumption, Int pendingProduction );	///< FALSE: not glass

/** (G60) 2026-12-14, the power bar: the bar is 110 hundredths of the power there is - ten parts of
	* ten for the capacity, and one part of ten past it, the buffer, lit only when more is used than there is.
	* 'used': what is used, in hundredths of the capacity, rounded up (1 to 100; 0 when nothing is used) - yellow over
	* the green (glass: over the blue).  'over': how far past the capacity, in hundredths, rounded up and at most the
	* buffer's 10 - the bar goes red and that much of the buffer with it.  'state': 0 no power at all (grey), 1 power
	* to spare or just enough, 2 more used than there is (red; no power but something using it is 2 with a full buffer). */
enum { POWER_BAR_UNITS = 110, POWER_BAR_CAPACITY_UNITS = 100, POWER_BAR_BUFFER_UNITS = 10 };
extern void PowerBar_units( Int consumption, Int production, Int *used, Int *over, Int *state );
extern Real PowerBar_alarmPulse( void );		///< 0.6 to 1.0, twice a second: the red bar's beat while there is too little power
/** (G61) 2026-12-14: the colours of the consumption and the
	* capacity can be picked, and Default puts today's two back.
	* The power bar's two colours, set in the Command Bar's Edit
	* Mode window and saved with the layout (CommandBarPowerCapacityColour=..., CommandBarPowerUsedColour=..., -1 or RRGGBB),
	* Save and Revert as the rest: POWER_BAR_CAPACITY the power there is (default: the glass's blue, the classic bar's
	* green), POWER_BAR_USED what is used (default: the yellow).  -1 is the default; PowerBar_defaultColours puts both back.
	* The grey of no power and the red of too little stay as they are. */
enum { POWER_BAR_CAPACITY = 0, POWER_BAR_USED, POWER_BAR_COLOURS };
extern Int PowerBar_colour( Int which );								///< -1 the default, else 0xRRGGBB
extern Int PowerBar_shownRgb( Int which );							///< what is drawn: its own, else the default of the bar's look
extern void PowerBar_setColour( Int which, Int rgb );		///< -1: back to the default
extern Int PowerBar_colourHue( Int which );							///< the picker's slides, kept as they were set
extern Real PowerBar_colourShade( Int which );
extern void PowerBar_setColourHueShade( Int which, Int hue, Real shade );
extern Bool PowerBar_ownColours( void );								///< either is not the default
extern void PowerBar_defaultColours( void );						///< both back to the defaults

/** (G61) 2026-12-14: the Strike Groups gauge (HUD_ELEMENT_STRIKE_GROUPS, drawn in InGameUI.cpp).
	* Ctrl+Shift+P ("prepare to strike") pops it up; it shows how many strike groups still want a target, and each Alt + left
	* click that gives one a target takes it down one, with the replay speed pill's little spring.  Two looks: the Bar, a tall
	* piece of frosted glass with the Aurora on top, the number under it and a long tube like an old mercury thermometer's
	* without its bulb, the coloured column in it falling as the groups get their targets (standing, or lying down with the
	* column running out toward the Aurora); and the Number, a small rounded
	* square of glass with the Aurora in it and the number over it.  The number is see-through glass, as the iPhone's lock
	* screen clock, each digit in a place of its own for one, two and three digits so it never dances.  The Aurora is one
	* of two pictures (Frosted, Clear), as see-through as its opacity says, with or without an outline of any colour.  The
	* gauge has a colour (the column, the glow in the glass; default the power bar's blue), and its glass is the HUD's or, with
	* that off, a design of its own.  All of it is set in its Edit Mode window and saved with the layout (StrikeGroups...). */
/// the Bar standing or lying down
enum { STRIKE_GAUGE_BAR = 0, STRIKE_GAUGE_BAR_HORIZONTAL, STRIKE_GAUGE_NUMBER, STRIKE_GAUGE_LOOKS };
enum { STRIKE_GAUGE_ICON_FROSTED = 0, STRIKE_GAUGE_ICON_CLEAR, STRIKE_GAUGE_ICONS };
enum { STRIKE_GAUGE_COLOUR = 0, STRIKE_GAUGE_OUTLINE, STRIKE_GAUGE_COLOURS };
/// its own glass, while it does not follow the HUD's: the look (GLASS_LOOK_*), the edge bending (GLASS_BENDING_*) and the
/// Glass window's four shares, percent
enum { STRIKE_GAUGE_GLASS_LOOK = 0, STRIKE_GAUGE_GLASS_BENDING, STRIKE_GAUGE_GLASS_DARK, STRIKE_GAUGE_GLASS_DARK_EDGE,
			 STRIKE_GAUGE_GLASS_FROST, STRIKE_GAUGE_GLASS_FROST_EDGE, STRIKE_GAUGE_GLASS_SETTINGS };
extern Int StrikeGauge_look( void );
extern void StrikeGauge_setLook( Int look );
extern Int StrikeGauge_icon( void );
extern void StrikeGauge_setIcon( Int icon );
extern Int StrikeGauge_iconOpacity( void );							///< 0-100
extern void StrikeGauge_setIconOpacity( Int percent );
extern Bool StrikeGauge_outline( void );
extern void StrikeGauge_setOutline( Bool on );
extern Int StrikeGauge_colour( Int which );							///< -1 the default, else 0xRRGGBB
extern Int StrikeGauge_shownRgb( Int which );						///< what is drawn: its own, else the default
extern void StrikeGauge_setColour( Int which, Int rgb );
extern Int StrikeGauge_colourHue( Int which );
extern Real StrikeGauge_colourShade( Int which );
extern void StrikeGauge_setColourHueShade( Int which, Int hue, Real shade );
extern Bool StrikeGauge_ownColours( void );
extern void StrikeGauge_defaultColours( void );
extern Bool StrikeGauge_ownGlass( void );								///< FALSE: the HUD's glass
extern void StrikeGauge_setOwnGlass( Bool own );				///< turned on, its own design starts from the HUD's as it is
extern Int StrikeGauge_glass( Int setting );						///< STRIKE_GAUGE_GLASS_*: its own design's, or the HUD's
extern void StrikeGauge_setGlass( Int setting, Int value );
/// how many Auroras "prepare to strike" (Ctrl+Shift+P) deals into each group, 1 to 10 (2: pairs, as always)
enum { STRIKE_GAUGE_PLANES_DEFAULT = 2, STRIKE_GAUGE_PLANES_MAX = 10 };
extern Int StrikeGauge_planesPerGroup( void );
extern void StrikeGauge_setPlanesPerGroup( Int planes );
/// (G64) when the gauge
/// stands: through
/// a coordinated strike - from Ctrl+Shift+P (or a target's Alt click), thirty seconds at the least, until (G65) Ctrl+Shift+S
/// starts the attack - only while one is being prepared, or always, in every match
enum { STRIKE_GAUGE_SHOW_STRIKE = 0, STRIKE_GAUGE_SHOW_PREPARING, STRIKE_GAUGE_SHOW_ALWAYS, STRIKE_GAUGE_SHOWS };
extern Int StrikeGauge_show( void );
extern void StrikeGauge_setShow( Int show );
/// (G66) the Coordinated Strike countdown's voice, a CountdownVoices choice (Kolt unless another is picked; StrikeGroupsVoice),
/// and its window's preview of it (3-2-1 and the zero), heard as it is picked
extern Int StrikeGauge_voice( void );
extern void StrikeGauge_setVoice( Int voice );
extern void StrikeVoice_previewPlay( void );
extern void StrikeVoice_previewStop( void );
extern void StrikeVoice_previewUpdate( void );			///< once a frame while Edit Mode is up
extern Bool StrikeVoice_previewPlaying( void );			///< (G68) the window's Preview row: playing,
extern Int StrikeVoice_previewSteps( void );				///< ...its seconds (3-2-1 and the zero),
extern Real StrikeVoice_previewAt( Int *saying );		///< ...its playhead, 0 to 1, and the number being said (-1: none)
/// (G65) the gauge moved by the mouse in a match, Alt or not (InGameUI.cpp; WindowXlat sends it the left press, the drags
/// and the release before anything else sees them): a press on it takes it, the mouse carries it, the release puts it
/// down and saves its place
extern Bool StrikeGauge_grab( Int x, Int y );
extern Bool StrikeGauge_isHeld( void );
extern void StrikeGauge_carry( Int x, Int y );
extern void StrikeGauge_putDown( void );
/// the strike numbers past the
/// keys' 1-9 and 0 run 10 to this
enum { STRIKE_NUMBER_LAST = 200 };
struct GlassPanel;
extern void StrikeGauge_glassPanel( GlassPanel *panel, Int kind );	///< a panel of the gauge's glass, the HUD's or its own
extern void StrikeGauge_popUp( void );									///< InGameUI.cpp: Ctrl+Shift+P
extern void StrikeGauge_draw( void );										///< InGameUI.cpp: after the HUD
/// (2026-12-05) the command bar's power figures in glass (drawGlassPower): their size - the bolt, the lettering, the
/// gaps and the backing together, still in the power bar's middle - and how opaque the dark backing under them is (0: none).
/// The Command Bar's Edit Mode window sets them while it is glass; saved with the layout (CommandBarPowerTextSize=...,
/// CommandBarPowerBacking=..., percent), with Save and Revert as the rest.  100 and 100: as they always were
enum { HUD_POWER_TEXT_MIN_PERCENT = 50, HUD_POWER_TEXT_MAX_PERCENT = 250 };
extern Int HudGlass_powerTextSize( void );									///< HUD_POWER_TEXT_MIN_PERCENT-HUD_POWER_TEXT_MAX_PERCENT
extern void HudGlass_setPowerTextSize( Int percent );
extern Int HudGlass_powerBacking( void );										///< 0-100
extern void HudGlass_setPowerBacking( Int percent );
extern Bool HudGlass_powerFiguresBox( IRegion2D *box );			///< where the figures were drawn lately (their backing's box); FALSE none
extern Bool HudGlass_slidePlace( Int which, Int *cx, Int *cy, Int *size, Int *edgeLo, Int *edgeHi );	///< a glass piece's slide button

/** (G69) 2026-12-16: the General's Promotions window's lights and its promotion, set in its Edit Mode
	* window and saved with the layout (Promotions...), with Save and Revert as the rest (GlassPromotion.cpp draws them).
	* The powers path's glow: a soft light behind the pictures picked for the path that runs from the first pick to the next
	* in the path's order and dies out, then starts again - each of the three ranks' groups (1 Star, 3 Star, 5 Star) on its
	* own, never from one into another, whichever of its places are picked, one pick glowing on
	* its own; its strength.  The frame lights: two soft lights round every picked picture's frame, opposite each other (one
	* on the top while the other is on the bottom) - running round, standing still on the top and the bottom, or off; their
	* strength.  The speed of both, and their two colours (the theme's colour unless picked: the colour picked for the HUD's
	* theme, with none the glass's blue, under every other style the side's own).  The size of the rank's stars.  A
	* promotion's glow - the new star filling, a light going out from it - and its sound,
	* a unit's promotion; and the points' pulse while some are left to spend (a path
	* spends them at once, so with one it is not seen). */
enum { PROMO_LIGHTS_MOVING = 0, PROMO_LIGHTS_STILL, PROMO_LIGHTS_OFF, PROMO_LIGHTS_MODES };
enum { PROMO_COLOUR_PATH = 0, PROMO_COLOUR_FRAME, PROMO_COLOURS };
enum
{
	PROMO_STAR_MIN_PERCENT = 60, PROMO_STAR_MAX_PERCENT = 140,		///< the stars' size: so they keep clear of the rank's name and the pills
	PROMO_SPEED_MIN_PERCENT = 25, PROMO_SPEED_MAX_PERCENT = 300
};
extern Bool Promotions_pathGlow( void );
extern void Promotions_setPathGlow( Bool on );
extern Int Promotions_glowStrength( void );						///< 0-100
extern void Promotions_setGlowStrength( Int percent );
extern Int Promotions_frameLights( void );						///< PROMO_LIGHTS_*
extern void Promotions_setFrameLights( Int mode );
extern Int Promotions_lightsStrength( void );					///< 0-100
extern void Promotions_setLightsStrength( Int percent );
extern Int Promotions_speed( void );									///< PROMO_SPEED_MIN_PERCENT-PROMO_SPEED_MAX_PERCENT, 100 as designed
extern void Promotions_setSpeed( Int percent );
extern Int Promotions_starSize( void );								///< PROMO_STAR_MIN_PERCENT-PROMO_STAR_MAX_PERCENT
extern void Promotions_setStarSize( Int percent );
extern Bool Promotions_rankUpGlow( void );
extern void Promotions_setRankUpGlow( Bool on );			///< turned on in Edit Mode, the window's top star shows it once
extern Bool Promotions_rankUpSound( void );
extern void Promotions_setRankUpSound( Bool on );			///< turned on in Edit Mode, heard once
extern Bool Promotions_unspentPulse( void );
extern void Promotions_setUnspentPulse( Bool on );		///< turned on in Edit Mode, the points pulse a moment to be seen
extern Int Promotions_colour( Int which );						///< PROMO_COLOUR_*: -1 the theme's, else 0xRRGGBB
extern Int Promotions_shownRgb( Int which );					///< what is drawn: its own, else the theme's
extern void Promotions_setColour( Int which, Int rgb );
extern Int Promotions_colourHue( Int which );
extern Real Promotions_colourShade( Int which );
extern void Promotions_setColourHueShade( Int which, Int hue, Real shade );
extern Bool Promotions_ownColours( void );
extern void Promotions_defaultColours( void );
/// a promotion of the local player's own general, live (not a replay, not watching), seen once a frame (ControlBar::update):
/// its sound, and the glow the window shows (GlassPromotion.cpp)
extern void Promotions_update( void );
/// the last promotion's glow while it lasts: when it began (::GetTickCount()), the rank it went from and to (both -1: Edit
/// Mode's showing of it, on the rank's own star)
extern Bool Promotions_rankUpShown( UnsignedInt *startedMs, Int *fromRank, Int *toRank );
extern Bool Promotions_pulsePreview( void );				///< Edit Mode's moment of the points' pulse
extern void Promotions_previewRankUp( Bool glow, Bool sound );		///< Edit Mode: a promotion's glow on the window's top star, its sound
extern void Promotions_previewPulse( void );

#endif  // end __CONTROLBAR_H_

