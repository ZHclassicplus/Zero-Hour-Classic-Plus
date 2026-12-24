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

// FILE: ReplayMenu.cpp /////////////////////////////////////////////////////////////////////
// Author: Chris The masta Huybregts, December 2001
// Description: Replay Menus
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine


#include "Lib/BaseType.h"
#include "Lib/Clock.h"										// 2026-12-02: the list's own double click
#include "Platform/DoubleClickTime.h"
#include "Common/LocalFileSystem.h"
#if !defined(_WIN32)
#include "Common/EarlyOptions.h"	// findDesktopDirectory
#endif
#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/Recorder.h"
#include "Common/QuickSaves.h"		// 2026-12-01
#include "Common/version.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/Image.h"
#include "GameClient/Keyboard.h"
#include "GameClient/Shell.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/MessageBox.h"
#include "GameClient/MapUtil.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameLogic/GameLogic.h"		// (G28c) the replay list in a match

#include <vector>
#include <algorithm>

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

// window ids -------------------------------------------------------------------------------------
static NameKeyType parentReplayMenuID = NAMEKEY_INVALID;
static NameKeyType buttonLoadID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType listboxReplayFilesID = NAMEKEY_INVALID;
static NameKeyType buttonDeleteID = NAMEKEY_INVALID;
static NameKeyType buttonCopyID = NAMEKEY_INVALID;

static Bool isShuttingDown = false;

// window pointers --------------------------------------------------------------------------------
static GameWindow *parentReplayMenu = NULL;
static GameWindow *buttonLoad = NULL;
static GameWindow *buttonBack = NULL;
static GameWindow *listboxReplayFiles = NULL;
static GameWindow *buttonDelete = NULL;
static GameWindow *buttonCopy = NULL;
static Int	initialGadgetDelay = 2;
static Bool justEntered = FALSE;


#if defined _DEBUG || defined _INTERNAL
static GameWindow *buttonAnalyzeReplay = NULL;
#endif

void deleteReplay( void );
void copyReplay( void );
static Bool callCopy = FALSE;
static Bool callDelete = FALSE;
void deleteReplayFlag( void ) { callDelete = TRUE;}
void copyReplayFlag( void ) { callCopy = TRUE;}

// The replay the "this was recorded by an older version" prompt is asking about.  Held from the
// moment the prompt goes up, because the menu underneath stays live: delete a replay while it is
// on screen and the list is rebuilt, so the row index the prompt was opened on now names a
// different file, or none.
static AsciiString thePendingReplayFilename;

//-------------------------------------------------------------------------------------------------
/* 2026-12-02: the list made modern.  A search box (every word typed has to be in the replay's
	 name, map or date; a Challenge general's first name and nickname count too, so "Malcolm Granger"
	 finds General Granger's games), the columns' names above the list to sort by (a click sorts, a
	 second click turns the order round; a small triangle shows which column and which way), a Default
	 button back to the order the folder gives, Shift-click to pick a range (Ctrl-click one more), and
	 Delete for everything picked after one "are you sure".  The list also takes every replay now: it
	 held 100 and quietly left the rest out. */
//-------------------------------------------------------------------------------------------------
namespace
{
	struct ReplayRow
	{
		AsciiString file;					///< its file in the replay folder, with the extension
		UnicodeString shown;			///< the name the list shows ("Last Replay" for the last one)
		UnicodeString date;				///< date and time, as the list shows them
		UnicodeString version;
		UnicodeString map;
		UnicodeString search;			///< lower case: everything a search looks through
		Color color;
		UnsignedInt64 when;				///< when it was recorded, as one number that sorts by date and time
		Int folderOrder;					///< its place in the order the folder gives: the default order
	};

	enum
	{
		REPLAY_SORT_DEFAULT = -1,
		REPLAY_SORT_NAME = 0,
		REPLAY_SORT_DATE,
		REPLAY_SORT_VERSION,
		REPLAY_SORT_MAP,
		REPLAY_SORT_COLUMNS
	};
}

static std::vector< ReplayRow > theReplayRows;		///< every replay in the folder
static std::vector< Int > theShownRows;						///< the list's rows, as indices into theReplayRows
static Int theSortColumn = REPLAY_SORT_DEFAULT;
static Bool theSortAscending = TRUE;
static Int theAnchorRow = -1;											///< where a Shift range starts (a row of the list)
static Int theFocusRow = -1;											///< the row last clicked or moved to with the keys
static Int theLastClickRow = -1;									///< for telling a double click
static UnsignedInt theLastClickTime = 0;
static Bool theSettingSelection = FALSE;					///< our own picks come back as GLM_SELECTED: no click
static Bool theUserPicked = FALSE;								///< the picks are the player's own (a click or a key), not the first row's
static Int thePendingDeleteRow = -1;							///< the first row the "are you sure" box was opened for
static Bool theReplayMenuActive = FALSE;
static GameWindow *entrySearch = NULL;
static GameWindow *buttonDefaultSort = NULL;
static GameWindow *buttonSortColumn[ REPLAY_SORT_COLUMNS ] = { NULL, NULL, NULL, NULL };
static GameWinDrawFunc theSearchEntryDraw = NULL;	///< the text entry's own look, drawn under the hint
static DisplayString *theSearchHint = NULL;
static std::vector< AsciiString > thePendingDelete;	///< the replays the "are you sure" box asks about
static std::vector< AsciiString > thePendingCopy;

// the replay menu's own test (ZH_REPLAY_AUTOTEST "60:1"): pictures of the list being used, nothing deleted
static Int theReplayMenuTestStep = -1;
static GameWindow *theDeleteBox = NULL;						///< the last "are you sure" box, for the test to answer No in
static UnsignedInt theReplayMenuTestNextAt = 0;
static Bool theReplayMenuTestOpened = FALSE;

static const WideChar *const theColumnNames[ REPLAY_SORT_COLUMNS ] = { u"Name", u"Date", u"Version", u"Map" };

/** Challenge generals by the name a replay's name uses, and the full name with first name and nickname, so a
	* search for "Malcolm Granger" finds "General Townes vs General Granger".  Lower case. */
static const WideChar *const theGeneralNames[][ 2 ] =
{
	{ u"granger",		u"malcolm ace granger" },
	{ u"alexander",	u"alexis alexander" },
	{ u"townes",		u"pinpoint townes" },
	{ u"kwai",			u"ta hun kwai" },
	{ u"tao",				u"tsing shi tao" },
	{ u"fai",				u"anvil shin fai" },
	{ u"juhziz",		u"rodall demo juhziz" },
	{ u"thrax",			u"doctor thrax" },
	{ u"kassad",		u"prince kassad" },
	{ u"leang",			u"general leang" },
};

//-------------------------------------------------------------------------------------------------
static WideChar lowerCaseChar( WideChar c )
{
	if( ( c >= u'A' && c <= u'Z' ) || ( c >= 0xC0 && c <= 0xDE && c != 0xD7 ) )
		return (WideChar)( c + 32 );
	return c;
}

static UnicodeString lowerCaseOf( const UnicodeString &text )
{
	std::vector< WideChar > chars;
	const Int length = text.getLength();
	chars.reserve( length + 1 );
	for( Int i = 0; i < length; i++ )
		chars.push_back( lowerCaseChar( text.getCharAt( i ) ) );
	chars.push_back( 0 );
	return UnicodeString( &chars[ 0 ] );
}

static Bool isLetterOrDigit( WideChar c )
{
	return ( c >= u'a' && c <= u'z' ) || ( c >= u'A' && c <= u'Z' ) || ( c >= u'0' && c <= u'9' ) || c >= 0xC0;
}

/// where needle starts in haystack at or after from, -1 when it is not there
static Int findText( const UnicodeString &haystack, const WideChar *needle, Int from )
{
	const Int n = haystack.getLength();
	Int m = 0;
	while( needle[ m ] )
		m++;
	if( m == 0 )
		return from;
	const WideChar *h = haystack.str();
	for( Int i = from; i + m <= n; i++ )
	{
		Int j = 0;
		while( j < m && h[ i + j ] == needle[ j ] )
			j++;
		if( j == m )
			return i;
	}
	return -1;
}

/// the word on its own (not inside a longer word)
static Bool containsWord( const UnicodeString &text, const WideChar *word )
{
	Int m = 0;
	while( word[ m ] )
		m++;
	const WideChar *t = text.str();
	for( Int at = findText( text, word, 0 ); at >= 0; at = findText( text, word, at + 1 ) )
	{
		const Bool before = at == 0 || !isLetterOrDigit( t[ at - 1 ] );
		const Bool after = at + m >= text.getLength() || !isLetterOrDigit( t[ at + m ] );
		if( before && after )
			return TRUE;
	}
	return FALSE;
}

static UnsignedInt64 whenOf( const WallClockTime &t )
{
	UnsignedInt64 when = t.wYear;
	when = when * 13 + t.wMonth;
	when = when * 32 + t.wDay;
	when = when * 24 + t.wHour;
	when = when * 60 + t.wMinute;
	when = when * 60 + t.wSecond;
	when = when * 1000 + t.wMilliseconds;
	return when;
}

static UnicodeString searchTextOf( const ReplayRow &row )
{
	UnicodeString file;
	file.translate( row.file );
	UnicodeString all = row.shown;
	all.concat( u" " );
	all.concat( file );
	all.concat( u" " );
	all.concat( row.date );
	all.concat( u" " );
	all.concat( row.version );
	all.concat( u" " );
	all.concat( row.map );
	all = lowerCaseOf( all );
	for( size_t g = 0; g < sizeof( theGeneralNames ) / sizeof( theGeneralNames[ 0 ] ); g++ )
	{
		if( containsWord( all, theGeneralNames[ g ][ 0 ] ) )
		{
			all.concat( u" " );
			all.concat( theGeneralNames[ g ][ 1 ] );
		}
	}
	return all;
}

/// the words in the search box, lower case
static void searchWords( std::vector< UnicodeString > &words )
{
	words.clear();
	if( entrySearch == NULL )
		return;
	const UnicodeString query = lowerCaseOf( GadgetTextEntryGetText( entrySearch ) );
	std::vector< WideChar > word;
	const Int length = query.getLength();
	for( Int i = 0; i <= length; i++ )
	{
		const WideChar c = i < length ? query.getCharAt( i ) : u' ';
		if( c == u' ' || c == u'\t' )
		{
			if( !word.empty() )
			{
				word.push_back( 0 );
				words.push_back( UnicodeString( &word[ 0 ] ) );
				word.clear();
			}
		}
		else
			word.push_back( c );
	}
}

static Bool rowMatches( const ReplayRow &row, const std::vector< UnicodeString > &words )
{
	for( size_t w = 0; w < words.size(); w++ )
	{
		if( findText( row.search, words[ w ].str(), 0 ) < 0 )
			return FALSE;
	}
	return TRUE;
}

/// as people read names: letters without regard to case, and the numbers in them as numbers ("(2)" before "(10)")
static Int naturalCompare( const UnicodeString &a, const UnicodeString &b )
{
	const WideChar *x = a.str(), *y = b.str();
	while( *x && *y )
	{
		if( *x >= u'0' && *x <= u'9' && *y >= u'0' && *y <= u'9' )
		{
			UnsignedInt64 nx = 0, ny = 0;
			while( *x >= u'0' && *x <= u'9' )
				nx = nx * 10 + ( *x++ - u'0' );
			while( *y >= u'0' && *y <= u'9' )
				ny = ny * 10 + ( *y++ - u'0' );
			if( nx != ny )
				return nx < ny ? -1 : 1;
			continue;
		}
		const WideChar cx = lowerCaseChar( *x ), cy = lowerCaseChar( *y );
		if( cx != cy )
			return cx < cy ? -1 : 1;
		x++;
		y++;
	}
	if( *x == *y )
		return 0;
	return *x ? 1 : -1;
}

namespace
{
	struct ReplayRowOrder
	{
		bool operator()( Int a, Int b ) const
		{
			const ReplayRow &ra = theReplayRows[ a ];
			const ReplayRow &rb = theReplayRows[ b ];
			Int c = 0;
			switch( theSortColumn )
			{
				case REPLAY_SORT_NAME:			c = naturalCompare( ra.shown, rb.shown ); break;
				case REPLAY_SORT_DATE:			c = ra.when < rb.when ? -1 : ( ra.when > rb.when ? 1 : 0 ); break;
				case REPLAY_SORT_VERSION:	c = naturalCompare( ra.version, rb.version ); break;
				case REPLAY_SORT_MAP:			c = naturalCompare( ra.map, rb.map ); break;
				default: break;
			}
			if( !theSortAscending )
				c = -c;
			if( c != 0 )
				return c < 0;
			return ra.folderOrder < rb.folderOrder;
		}
	};
}

//-------------------------------------------------------------------------------------------------
/** Every replay in the folder, in the order the folder gives */
//-------------------------------------------------------------------------------------------------
static void readReplayRows( std::vector< ReplayRow > &rows )
{
	rows.clear();
	if( TheMapCache == NULL || TheRecorder == NULL )
		return;

	enum {
		COLOR_SP = 0,
		COLOR_SP_CRC_MISMATCH,
		COLOR_MP,
		COLOR_MP_CRC_MISMATCH,
		COLOR_MAX
	};
	Color colors[COLOR_MAX] = {
		GameMakeColor( 255, 255, 255, 255 ),
		GameMakeColor( 128, 128, 128, 255 ),
		GameMakeColor( 255, 255, 255, 255 ),
		GameMakeColor( 128, 128, 128, 255 )
	};

	AsciiString asciistr;
	AsciiString asciisearch;
	asciisearch = "*";
	asciisearch.concat(TheRecorder->getReplayExtention());

	FilenameList replayFilenames;
	FilenameListIter it;

	TheFileSystem->getFileListInDirectory(TheRecorder->getReplayDir(), asciisearch, replayFilenames, TRUE);

	TheMapCache->updateCache();

	for (it = replayFilenames.begin(); it != replayFilenames.end(); ++it)
	{
		// just want the filename
		asciistr.set((*it).reverseFind('\\') + 1);

		// lets get some info about the replay
		RecorderClass::ReplayHeader header;
		header.forPlayback = FALSE;
		header.filename = asciistr;
		Bool success = TheRecorder && TheMapCache && TheRecorder->readReplayHeader( header );
		if (success)
		{
			ReplayGameInfo info;
			if (ParseAsciiStringToGameInfo( &info, header.gameOptions ))
			{
				ReplayRow row;
				row.file = asciistr;

				// columns are: name, date, version, map, extra

				// name
				header.replayName.translate(asciistr);
				for (Int tmp=0; tmp < TheRecorder->getReplayExtention().getLength(); ++tmp)
					header.replayName.removeLastChar();

				row.shown = header.replayName;

				AsciiString lastReplayFName = TheRecorder->getLastReplayFileName();
				lastReplayFName.concat(TheRecorder->getReplayExtention());
				if (lastReplayFName.compareNoCase(asciistr) == 0)
					row.shown = TheGameText->fetch("GUI:LastReplay");

				// The column is headed "date" and only ever held the clock time, so a folder of
				// replays recorded over months all read as the same handful of afternoons and there
				// was no way to tell last night's game from one in April. Date first, then the time,
				// both in whatever format the player's own Region settings ask for.
				row.date = getUnicodeDateBuffer(header.timeVal);
				row.date.concat( u" " );
				row.date.concat( getUnicodeTimeBuffer(header.timeVal) );

				// version
				row.version = header.versionString;

				// map
				const MapMetaData *md = TheMapCache->findMap(info.getMap());
				if (!md)
				{
					row.map.translate(info.getMap());
				}
				else
				{
					row.map = md->m_displayName;
				}

				// pick a color
				if (header.versionString == TheVersion->getUnicodeVersion() && header.versionNumber == TheVersion->getVersionNumber() &&
					header.exeCRC == TheGlobalData->m_exeCRC && header.iniCRC == TheGlobalData->m_iniCRC)
				{
					// good version
					row.color = header.localPlayerIndex >= 0 ? colors[COLOR_MP] : colors[COLOR_SP];
				}
				else
				{
					// bad version
					row.color = header.localPlayerIndex >= 0 ? colors[COLOR_MP_CRC_MISMATCH] : colors[COLOR_SP_CRC_MISMATCH];
				}

				row.when = whenOf( header.timeVal );
				row.folderOrder = (Int)rows.size();
				row.search = searchTextOf( row );
				rows.push_back( row );
			}
		}
	}
}

/// the rows into the list box, in that order; the box grows to take them all
static void fillReplayList( GameWindow *listbox, const std::vector< ReplayRow > &rows, const std::vector< Int > &order )
{
	GadgetListBoxReset( listbox );
	// one row spare: a click under the last row of a list with every row picked writes one past the picks
	const Int needed = (Int)order.size() + 2;
	if( GadgetListBoxGetListLength( listbox ) < needed )
		GadgetListBoxSetListLength( listbox, needed );
	for( size_t i = 0; i < order.size(); i++ )
	{
		const ReplayRow &row = rows[ order[ i ] ];
		Int insertionIndex = GadgetListBoxAddEntryText(listbox, row.shown, row.color, -1, 0);
		GadgetListBoxAddEntryText(listbox, row.date, row.color, insertionIndex, 1);
		GadgetListBoxAddEntryText(listbox, row.version, row.color, insertionIndex, 2);
		GadgetListBoxAddEntryText(listbox, row.map, row.color, insertionIndex, 3);
	}
}

//-------------------------------------------------------------------------------------------------
/** The rows picked in the replay menu's list, in list order */
//-------------------------------------------------------------------------------------------------
static void pickedRows( std::vector< Int > &rows )
{
	rows.clear();
	if( listboxReplayFiles == NULL )
		return;
	ListboxData *list = (ListboxData *)listboxReplayFiles->winGetUserData();
	if( list == NULL )
		return;
	if( list->multiSelect )
	{
		// a multi-select box hands back a pointer to its own -1 ended array
		Int *selections = NULL;
		GadgetListBoxGetSelected( listboxReplayFiles, (Int *)&selections );
		for( Int i = 0; selections != NULL && i < list->listLength && selections[ i ] >= 0; i++ )
			rows.push_back( selections[ i ] );
	}
	else
	{
		Int selected = -1;
		GadgetListBoxGetSelected( listboxReplayFiles, &selected );
		if( selected >= 0 )
			rows.push_back( selected );
	}
	std::vector< Int > kept;
	for( size_t i = 0; i < rows.size(); i++ )
	{
		if( rows[ i ] >= 0 && rows[ i ] < (Int)theShownRows.size() )
			kept.push_back( rows[ i ] );
	}
	std::sort( kept.begin(), kept.end() );
	kept.erase( std::unique( kept.begin(), kept.end() ), kept.end() );
	rows.swap( kept );
}

static void setPickedRows( const std::vector< Int > &rows )
{
	if( listboxReplayFiles == NULL )
		return;
	theSettingSelection = TRUE;
	if( rows.empty() )
	{
		const Int none = -1;
		GadgetListBoxSetSelected( listboxReplayFiles, &none, 1 );
	}
	else
		GadgetListBoxSetSelected( listboxReplayFiles, &rows[ 0 ], (Int)rows.size() );
	theSettingSelection = FALSE;
}

static AsciiString fileOfRow( Int row )
{
	if( row < 0 || row >= (Int)theShownRows.size() )
		return AsciiString::TheEmptyString;
	return theReplayRows[ theShownRows[ row ] ].file;
}

/// the row a load means: the one last clicked when it is picked, else the first picked
static Int loadRow( void )
{
	std::vector< Int > rows;
	pickedRows( rows );
	if( rows.empty() )
		return -1;
	if( std::find( rows.begin(), rows.end(), theFocusRow ) != rows.end() )
		return theFocusRow;
	return rows.front();
}

/// the row in view: the list scrolled just enough
static void showRow( Int row )
{
	if( listboxReplayFiles == NULL || row < 0 )
		return;
	const Int top = GadgetListBoxGetTopVisibleEntry( listboxReplayFiles );
	const Int bottom = GadgetListBoxGetBottomVisibleEntry( listboxReplayFiles );
	if( row < top )
		GadgetListBoxSetTopVisibleEntry( listboxReplayFiles, row );
	else if( row > bottom )
		GadgetListBoxSetBottomVisibleEntry( listboxReplayFiles, row );
}

//-------------------------------------------------------------------------------------------------
/** The replay menu's list again: searched, sorted, and the same replays picked as before */
//-------------------------------------------------------------------------------------------------
static void refreshReplayMenuList( Bool reread )
{
	if( listboxReplayFiles == NULL )
		return;

	// the player's own picks are kept through a sort or a search; the first row picked for him is not, so a
	// new order or a search shows its top
	std::vector< AsciiString > picked;
	if( theUserPicked )
	{
		std::vector< Int > rows;
		pickedRows( rows );
		for( size_t i = 0; i < rows.size(); i++ )
			picked.push_back( fileOfRow( rows[ i ] ) );
	}

	if( reread )
		readReplayRows( theReplayRows );

	std::vector< UnicodeString > words;
	searchWords( words );
	theShownRows.clear();
	for( size_t i = 0; i < theReplayRows.size(); i++ )
	{
		if( rowMatches( theReplayRows[ i ], words ) )
			theShownRows.push_back( (Int)i );
	}
	std::stable_sort( theShownRows.begin(), theShownRows.end(), ReplayRowOrder() );

	fillReplayList( listboxReplayFiles, theReplayRows, theShownRows );

	std::vector< Int > rows;
	for( size_t r = 0; r < theShownRows.size(); r++ )
	{
		for( size_t p = 0; p < picked.size(); p++ )
		{
			if( picked[ p ].compareNoCase( theReplayRows[ theShownRows[ r ] ].file ) == 0 )
			{
				rows.push_back( (Int)r );
				break;
			}
		}
	}
	const Bool kept = !rows.empty();
	if( !kept )
	{
		theUserPicked = FALSE;
		if( !theShownRows.empty() )
			rows.push_back( 0 );
	}
	setPickedRows( rows );
	theAnchorRow = theFocusRow = rows.empty() ? -1 : rows.front();
	theLastClickRow = -1;
	if( kept )
		showRow( theFocusRow );
	else
		GadgetListBoxSetTopVisibleEntry( listboxReplayFiles, 0 );
}

//-------------------------------------------------------------------------------------------------
/** A click on a row: alone it picks that row, with Shift the rows from the last click to it, with Ctrl it
	* adds or takes away that row.  A second click on the same row soon after plays it. */
//-------------------------------------------------------------------------------------------------
static void playReplayRow( Int row );

static void replayRowClicked( Int row, Bool shift, Bool ctrl )
{
	std::vector< Int > rows;
	if( row < 0 || row >= (Int)theShownRows.size() )
	{
		// a click under the last replay: what was picked stays picked
		pickedRows( rows );
		setPickedRows( rows );
		return;
	}
	theUserPicked = TRUE;
	if( shift && theAnchorRow >= 0 && theAnchorRow < (Int)theShownRows.size() )
	{
		if( ctrl )
			pickedRows( rows );
		const Int from = theAnchorRow < row ? theAnchorRow : row;
		const Int to = theAnchorRow < row ? row : theAnchorRow;
		for( Int r = from; r <= to; r++ )
			rows.push_back( r );
		std::sort( rows.begin(), rows.end() );
		rows.erase( std::unique( rows.begin(), rows.end() ), rows.end() );
		theLastClickRow = -1;
	}
	else if( ctrl )
	{
		// the box has already turned this row on or off
		pickedRows( rows );
		theAnchorRow = row;
		theLastClickRow = -1;
	}
	else
	{
		rows.push_back( row );
		theAnchorRow = row;
		const UnsignedInt now = Clock_Milliseconds();
		if( row == theLastClickRow && now - theLastClickTime <= systemDoubleClickTimeMS() )
		{
			theLastClickRow = -1;
			setPickedRows( rows );
			theFocusRow = row;
			playReplayRow( row );
			return;
		}
		theLastClickRow = row;
		theLastClickTime = now;
	}
	setPickedRows( rows );
	theFocusRow = row;
}

/// the keys: up and down move (with Shift they stretch the range), Ctrl+A picks them all
static void replayRowsByKey( Int step, Bool shift )
{
	if( theShownRows.empty() )
		return;
	Int row = theFocusRow < 0 ? 0 : theFocusRow + step;
	if( row < 0 )
		row = 0;
	if( row >= (Int)theShownRows.size() )
		row = (Int)theShownRows.size() - 1;
	theUserPicked = TRUE;
	std::vector< Int > rows;
	if( shift && theAnchorRow >= 0 && theAnchorRow < (Int)theShownRows.size() )
	{
		const Int from = theAnchorRow < row ? theAnchorRow : row;
		const Int to = theAnchorRow < row ? row : theAnchorRow;
		for( Int r = from; r <= to; r++ )
			rows.push_back( r );
	}
	else
	{
		rows.push_back( row );
		theAnchorRow = row;
	}
	setPickedRows( rows );
	theFocusRow = row;
	theLastClickRow = -1;
	showRow( row );
}

static void pickAllRows( void )
{
	std::vector< Int > rows;
	for( Int r = 0; r < (Int)theShownRows.size(); r++ )
		rows.push_back( r );
	theUserPicked = TRUE;
	setPickedRows( rows );
	theLastClickRow = -1;
}

//-------------------------------------------------------------------------------------------------
/** A column's name clicked: sort by it (again: the other way round).  Default: the list as the menu opens it -
	* the search box emptied, the order the folder gives, the first row picked and the list at its top */
//-------------------------------------------------------------------------------------------------
static void sortByColumn( Int column )
{
	if( column == theSortColumn )
		theSortAscending = !theSortAscending;
	else
	{
		theSortColumn = column;
		// the newest first is what a date is wanted for; names, versions and maps A to Z
		theSortAscending = column != REPLAY_SORT_DATE;
	}
	refreshReplayMenuList( FALSE );
}

static void sortByDefault( void )
{
	theSortColumn = REPLAY_SORT_DEFAULT;
	theSortAscending = TRUE;
	theUserPicked = FALSE;
	if( entrySearch != NULL )
		GadgetTextEntrySetText( entrySearch, UnicodeString::TheEmptyString );
	refreshReplayMenuList( FALSE );
}

//-------------------------------------------------------------------------------------------------
/** A column's name: its name on the left, a small triangle after it on the column the list is sorted by
	* (pointing up for A to Z and oldest first, down for Z to A and newest first), a line under it. */
//-------------------------------------------------------------------------------------------------
static void replaySortHeaderDraw( GameWindow *window, WinInstanceData *instData )
{
	if( window == NULL || instData == NULL || TheDisplay == NULL )
		return;
	Int x, y, w, h;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &w, &h );
	const Bool hilite = BitTest( instData->getState(), WIN_STATE_HILITED );
	const Color text = hilite ? GameMakeColor( 186, 255, 12, 255 ) : GameMakeColor( 254, 254, 254, 255 );
	const Color drop = GameMakeColor( 0, 0, 0, 255 );

	Int column = -1;
	for( Int c = 0; c < REPLAY_SORT_COLUMNS; c++ )
	{
		if( buttonSortColumn[ c ] == window )
			column = c;
	}

	const Int pad = h / 3;
	Int textW = 0, textH = 0;
	DisplayString *label = instData->getTextDisplayString();
	if( label != NULL )
	{
		if( label->getFont() != window->winGetFont() )
			label->setFont( window->winGetFont() );
		label->getSize( &textW, &textH );
		label->draw( x + pad, y + ( h - textH ) / 2, text, drop );
	}

	if( column >= 0 && column == theSortColumn )
	{
		Int half = textH / 4;
		if( half < 3 )
			half = 3;
		const Int middle = x + pad + textW + pad / 2 + half + 1;
		const Int top = y + ( h - half ) / 2;
		for( Int i = 0; i < half; i++ )
		{
			// row i of the triangle is 2i+1 wide; up: the point at the top
			const Int line = theSortAscending ? i : half - 1 - i;
			TheDisplay->drawFillRect( middle - i, top + line, 2 * i + 1, 1, text );
		}
	}

	// a line under the names, the colour of the list's own border
	TheDisplay->drawFillRect( x, y + h - 1, w, 1, GameMakeColor( 49, 55, 168, 255 ) );
}

/// the search box: its own look, and a grey hint in it while it is empty and not being typed in
static void replaySearchDraw( GameWindow *window, WinInstanceData *instData )
{
	if( theSearchEntryDraw != NULL )
		theSearchEntryDraw( window, instData );
	if( theSearchHint == NULL || window == NULL || TheWindowManager == NULL )
		return;
	if( !GadgetTextEntryGetText( window ).isEmpty() || TheWindowManager->winGetFocus() == window )
		return;
	Int x, y, w, h, hintW, hintH;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &w, &h );
	theSearchHint->getSize( &hintW, &hintH );
	theSearchHint->draw( x + 5, y + ( h - hintH ) / 2, GameMakeColor( 150, 150, 150, 255 ), GameMakeColor( 0, 0, 0, 255 ) );
}

static void setDrawData( WinDrawData *data, const char *image, Color color, Color border )
{
	data->image = ( image != NULL && TheMappedImageCollection != NULL ) ? TheMappedImageCollection->findImageByName( AsciiString( image ) ) : NULL;
	data->color = color;
	data->borderColor = border;
}

//-------------------------------------------------------------------------------------------------
/** The search box, the columns' names and the Default button, made once with the menu's own looks: the
	* search box as the Save/Load menu's name box, the Default button as Copy Replay, the names in the
	* list's own font.  The list moves down by the names' row. */
//-------------------------------------------------------------------------------------------------
static void addReplayListControls( void )
{
	if( listboxReplayFiles == NULL || buttonLoad == NULL || buttonDelete == NULL || buttonCopy == NULL )
		return;
	GameWindow *panel = listboxReplayFiles->winGetParent();
	if( panel == NULL )
		return;

	// a multi-select list: Shift and Ctrl clicks, and Delete for every replay picked
	ListboxData *list = (ListboxData *)listboxReplayFiles->winGetUserData();
	if( list != NULL && !list->multiSelect )
		GadgetListBoxAddMultiSelect( listboxReplayFiles );

	const NameKeyType searchID = NAMEKEY( "ReplayMenu.wnd:EntrySearch" );
	const NameKeyType defaultID = NAMEKEY( "ReplayMenu.wnd:ButtonDefaultSort" );
	static const char *const columnIDs[ REPLAY_SORT_COLUMNS ] = { "ReplayMenu.wnd:ButtonSortName", "ReplayMenu.wnd:ButtonSortDate",
		"ReplayMenu.wnd:ButtonSortVersion", "ReplayMenu.wnd:ButtonSortMap" };

	// the menu opened again with its windows kept: they are there already
	entrySearch = TheWindowManager->winGetWindowFromId( panel, searchID );
	buttonDefaultSort = TheWindowManager->winGetWindowFromId( panel, defaultID );
	for( Int c = 0; c < REPLAY_SORT_COLUMNS; c++ )
		buttonSortColumn[ c ] = TheWindowManager->winGetWindowFromId( panel, NAMEKEY( columnIDs[ c ] ) );
	if( entrySearch != NULL && buttonDefaultSort != NULL && buttonSortColumn[ 0 ] != NULL )
		return;

	Int listX, listY, listW, listH;
	listboxReplayFiles->winGetPosition( &listX, &listY );
	listboxReplayFiles->winGetSize( &listW, &listH );
	Int loadX, loadY, loadW, loadH;
	buttonLoad->winGetPosition( &loadX, &loadY );
	buttonLoad->winGetSize( &loadW, &loadH );
	Int deleteX, deleteY;
	buttonDelete->winGetPosition( &deleteX, &deleteY );
	Int copyX, copyY, copyW, copyH;
	buttonCopy->winGetPosition( &copyX, &copyY );
	buttonCopy->winGetSize( &copyW, &copyH );

	GameFont *listFont = listboxReplayFiles->winGetFont();
	const Int fontH = ( listFont != NULL && listFont->height > 0 ) ? listFont->height : 14;
	GameFont *headerFont = listFont != NULL ? TheWindowManager->winFindFont( listFont->nameString, listFont->pointSize, TRUE ) : NULL;
	if( headerFont == NULL )
		headerFont = listFont;

	// the columns' names, over the columns of the list, which moves down to make room for them
	const Int headerH = fontH + fontH / 2 + 4;
	listboxReplayFiles->winSetPosition( listX, listY + headerH );
	listboxReplayFiles->winSetSize( listW, listH - headerH );
	Int columnX = listX;
	for( Int c = 0; c < REPLAY_SORT_COLUMNS; c++ )
	{
		Int columnW = GadgetListBoxGetColumnWidth( listboxReplayFiles, c );
		if( columnW <= 0 )
			columnW = listW / REPLAY_SORT_COLUMNS;
		WinInstanceData instData;
		instData.init();
		instData.m_style = GWS_PUSH_BUTTON | GWS_MOUSE_TRACK;
		instData.m_id = NAMEKEY( columnIDs[ c ] );
		instData.m_decoratedNameString = columnIDs[ c ];
		instData.m_font = headerFont;
		for( Int i = 0; i < MAX_DRAW_DATA; i++ )
		{
			setDrawData( &instData.m_enabledDrawData[ i ], NULL, GameMakeColor( 0, 0, 0, 0 ), GameMakeColor( 0, 0, 0, 0 ) );
			setDrawData( &instData.m_disabledDrawData[ i ], NULL, GameMakeColor( 0, 0, 0, 0 ), GameMakeColor( 0, 0, 0, 0 ) );
			setDrawData( &instData.m_hiliteDrawData[ i ], NULL, GameMakeColor( 0, 0, 0, 0 ), GameMakeColor( 0, 0, 0, 0 ) );
		}
		instData.m_enabledText.color = GameMakeColor( 254, 254, 254, 255 );
		instData.m_enabledText.borderColor = GameMakeColor( 0, 0, 0, 255 );
		instData.m_disabledText = instData.m_enabledText;
		instData.m_hiliteText.color = GameMakeColor( 186, 255, 12, 255 );
		instData.m_hiliteText.borderColor = GameMakeColor( 0, 0, 0, 255 );
		GameWindow *header = TheWindowManager->gogoGadgetPushButton( panel, WIN_STATUS_ENABLED, columnX, listY, columnW, headerH,
			&instData, headerFont, FALSE );
		if( header != NULL )
		{
			GadgetButtonSetText( header, UnicodeString( theColumnNames[ c ] ) );
			header->winSetFont( headerFont );		// after the text: the label is made with it
			header->winSetDrawFunc( replaySortHeaderDraw );
		}
		buttonSortColumn[ c ] = header;
		columnX += columnW;
	}

	// the search box: over the buttons' column, in the title's row above the line under the title
	{
		Int lineY = listY - 16;
		GameWindow *line = TheWindowManager->winGetWindowFromId( panel, NAMEKEY( "ReplayMenu.wnd:Line" ) );
		if( line != NULL )
		{
			Int lineX;
			line->winGetPosition( &lineX, &lineY );
		}
		Int entryH = loadH - loadH / 9;
		if( entryH > lineY - 4 )
			entryH = lineY - 4;
		const Int entryY = ( lineY - entryH ) / 2;
		WinInstanceData instData;
		instData.init();
		instData.m_style = GWS_ENTRY_FIELD | GWS_MOUSE_TRACK;
		instData.m_id = searchID;
		instData.m_decoratedNameString = "ReplayMenu.wnd:EntrySearch";
		instData.m_font = listFont;
		for( Int i = 0; i < MAX_DRAW_DATA; i++ )
		{
			setDrawData( &instData.m_enabledDrawData[ i ], NULL, GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
			setDrawData( &instData.m_disabledDrawData[ i ], NULL, GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
			setDrawData( &instData.m_hiliteDrawData[ i ], NULL, GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		}
		// as PopupSaveLoad.wnd's name box
		setDrawData( &instData.m_enabledDrawData[ 0 ], "TextEntryEnabledLeftEnd", GameMakeColor( 255, 0, 0, 255 ), GameMakeColor( 255, 128, 128, 255 ) );
		setDrawData( &instData.m_enabledDrawData[ 1 ], "TextEntryEnabledRightEnd", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_enabledDrawData[ 2 ], "TextEntryEnabledRepeatingCenter", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_enabledDrawData[ 3 ], "TextEntryEnabledSmallRepeatingCenter", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_disabledDrawData[ 0 ], "TextEntryDisabledLeftEnd", GameMakeColor( 128, 128, 128, 255 ), GameMakeColor( 0, 0, 0, 255 ) );
		setDrawData( &instData.m_disabledDrawData[ 1 ], "TextEntryDisabledRightEnd", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_disabledDrawData[ 2 ], "TextEntryDisabledRepeatingCenter", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_disabledDrawData[ 3 ], "TextEntryDisabledSmallRepeatingCenter", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_hiliteDrawData[ 0 ], "TextEntryHiliteLeftEnd", GameMakeColor( 0, 255, 0, 255 ), GameMakeColor( 0, 128, 0, 255 ) );
		setDrawData( &instData.m_hiliteDrawData[ 1 ], "TextEntryHiliteRightEnd", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_hiliteDrawData[ 2 ], "TextEntryHiliteRepeatingCenter", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		setDrawData( &instData.m_hiliteDrawData[ 3 ], "TextEntryHiliteSmallRepeatingCenter", GameMakeColor( 255, 255, 255, 0 ), GameMakeColor( 255, 255, 255, 0 ) );
		instData.m_enabledText.color = GameMakeColor( 254, 254, 254, 255 );
		instData.m_enabledText.borderColor = GameMakeColor( 0, 0, 0, 255 );
		instData.m_disabledText.color = GameMakeColor( 192, 192, 192, 255 );
		instData.m_disabledText.borderColor = GameMakeColor( 64, 64, 64, 255 );
		instData.m_hiliteText.color = GameMakeColor( 168, 255, 12, 255 );
		instData.m_hiliteText.borderColor = GameMakeColor( 0, 0, 128, 255 );
		EntryData entryData;
		memset( &entryData, 0, sizeof( entryData ) );
		entryData.maxTextLen = 64;
		entrySearch = TheWindowManager->gogoGadgetTextEntry( panel, WIN_STATUS_ENABLED | WIN_STATUS_IMAGE, loadX, entryY, loadW, entryH,
			&instData, &entryData, listFont, FALSE );
		if( entrySearch != NULL )
		{
			theSearchEntryDraw = entrySearch->winGetDrawFunc();
			entrySearch->winSetDrawFunc( replaySearchDraw );
		}
	}

	// the Default button: under Copy Replay, dressed as it
	{
		WinInstanceData instData;
		instData.init();
		const WinInstanceData *model = buttonCopy->winGetInstanceData();
		instData.m_style = model->m_style;
		for( Int i = 0; i < MAX_DRAW_DATA; i++ )
		{
			instData.m_enabledDrawData[ i ] = model->m_enabledDrawData[ i ];
			instData.m_disabledDrawData[ i ] = model->m_disabledDrawData[ i ];
			instData.m_hiliteDrawData[ i ] = model->m_hiliteDrawData[ i ];
		}
		instData.m_enabledText = model->m_enabledText;
		instData.m_disabledText = model->m_disabledText;
		instData.m_hiliteText = model->m_hiliteText;
		instData.m_imeCompositeText = model->m_imeCompositeText;
		instData.m_imageOffset = model->m_imageOffset;
		instData.m_font = model->m_font;
		instData.m_headerTemplateName = model->m_headerTemplateName;
		instData.m_tooltipDelay = model->m_tooltipDelay;
		instData.m_decoratedNameString = "ReplayMenu.wnd:ButtonDefaultSort";
		instData.m_id = defaultID;
		buttonDefaultSort = TheWindowManager->gogoGadgetPushButton( panel, buttonCopy->winGetStatus(),
			copyX, copyY + ( copyY - deleteY ), copyW, copyH, &instData, buttonCopy->winGetFont(), FALSE );
		if( buttonDefaultSort != NULL )
		{
			GadgetButtonSetText( buttonDefaultSort, UnicodeString( u"DEFAULT" ) );
			buttonDefaultSort->winSetFont( buttonCopy->winGetFont() );
		}
	}
}

//-------------------------------------------------------------------------------------------------
/** The replay menu's own test (ZH_REPLAY_AUTOTEST "60:1", with any replay named): the game opens the replay
	* menu instead of playing the replay, uses the list as a player would - sorts by name and by date,
	* searches, goes back to Default, picks a range with Shift, asks to delete it - with a picture after
	* each, and quits with the "are you sure" box up.  It never deletes, copies or plays anything. */
//-------------------------------------------------------------------------------------------------
static Int replayMenuTestValue( void )
{
	const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
	if( spec == NULL )
		return 0;
	Int value = 0;
	const char *at = spec;
	while( *at )
	{
		char *end = NULL;
		const unsigned long code = strtoul( at, &end, 10 );
		if( end == at )
			break;
		at = end;
		unsigned long number = 0;
		if( *at == ':' )
		{
			++at;
			number = strtoul( at, &end, 10 );
			if( end == at )
				break;
			at = end;
		}
		if( code == 60 )
			value = (Int)number;
		if( *at != ',' )
			break;
		++at;
	}
	return value;
}

Bool ReplayMenuTest_wanted( void )
{
	return replayMenuTestValue() > 0;
}

/// TRUE once, when the shell first shows: the test's replay menu goes over the main menu
Bool ReplayMenuTest_takeOpen( void )
{
	if( theReplayMenuTestOpened || !ReplayMenuTest_wanted() )
		return FALSE;
	theReplayMenuTestOpened = TRUE;
	DEBUG_LOG(( "REPLAY MENU TEST: opening the replay menu over the main menu\n" ));
	return TRUE;
}

static void logReplayMenuState( const char *what )
{
	std::vector< Int > rows;
	pickedRows( rows );
	AsciiString picked;
	for( size_t i = 0; i < rows.size() && i < 12; i++ )
	{
		AsciiString one;
		one.format( "%s%d", i ? "," : "", rows[ i ] );
		picked.concat( one );
	}
	AsciiString search;
	if( entrySearch != NULL )
		search.translate( GadgetTextEntryGetText( entrySearch ) );
	DEBUG_LOG(( "REPLAY MENU TEST: %s: %d of %d replays shown, search '%s', sorted by %d %s, picked %d (%s), anchor %d\n", what,
							(Int)theShownRows.size(), (Int)theReplayRows.size(), search.str(), theSortColumn, theSortAscending ? "up" : "down",
							(Int)rows.size(), picked.str(), theAnchorRow ));
	for( size_t r = 0; r < theShownRows.size() && r < 8; r++ )
	{
		const ReplayRow &row = theReplayRows[ theShownRows[ r ] ];
		AsciiString shown, date, map;
		shown.translate( row.shown );
		date.translate( row.date );
		map.translate( row.map );
		DEBUG_LOG(( "REPLAY MENU TEST:   row %d: %s | %s | %s\n", (Int)r, shown.str(), date.str(), map.str() ));
	}
}

static void askDeletePicked( void );

static void replayMenuTestUpdate( void )
{
	if( theReplayMenuTestStep < 0 || !theReplayMenuActive )
		return;
	const UnsignedInt now = Clock_Milliseconds();
	if( now < theReplayMenuTestNextAt )
		return;
	Bool picture = FALSE;
	switch( theReplayMenuTestStep )
	{
		case 0:		logReplayMenuState( "1 opened" ); picture = TRUE; break;
		case 1:		sortByColumn( REPLAY_SORT_NAME ); break;
		case 2:		logReplayMenuState( "2 Name clicked" ); picture = TRUE; break;
		case 3:		sortByColumn( REPLAY_SORT_DATE ); break;
		case 4:		logReplayMenuState( "3 Date clicked" ); picture = TRUE; break;
		case 5:
			if( entrySearch != NULL )
			{
				GadgetTextEntrySetText( entrySearch, UnicodeString( u"Malcolm Granger" ) );
				refreshReplayMenuList( FALSE );
			}
			break;
		case 6:		logReplayMenuState( "4 'Malcolm Granger' typed" ); picture = TRUE; break;
		case 7:
			replayRowClicked( 1, FALSE, FALSE );
			theLastClickRow = -1;
			replayRowClicked( 4, TRUE, FALSE );
			break;
		case 8:		logReplayMenuState( "5 row 2 clicked, row 5 Shift-clicked" ); picture = TRUE; break;
		case 9:		askDeletePicked(); break;
		case 10:	logReplayMenuState( "6 Delete clicked" ); picture = TRUE; break;
		case 11:
			// No, as the player would answer it: nothing is deleted
			if( theDeleteBox != NULL )
			{
				const NameKeyType noID = TheNameKeyGenerator->nameToKey( AsciiString( "MessageBox.wnd:ButtonNo" ) );
				GameWindow *no = TheWindowManager->winGetWindowFromId( theDeleteBox, noID );
				if( no != NULL )
					TheWindowManager->winSendSystemMsg( no->winGetOwner(), GBM_SELECTED, (WindowMsgData)no, noID );
				DEBUG_LOG(( "REPLAY MENU TEST: No pressed on the box (%s)\n", no != NULL ? "found" : "not found" ));
				theDeleteBox = NULL;
			}
			break;
		case 12:	sortByDefault(); break;
		case 13:	logReplayMenuState( "7 Default clicked" ); picture = TRUE; break;
		default:
			DEBUG_LOG(( "REPLAY MENU TEST: done; quitting\n" ));
			theReplayMenuTestStep = -1;
			if( TheGameEngine != NULL )
				TheGameEngine->setQuitting( TRUE );
			return;
	}
	if( picture && TheDisplay != NULL )
		TheDisplay->takeScreenShot();
	theReplayMenuTestStep++;
	theReplayMenuTestNextAt = now + ( picture ? 1200 : 700 );
}

UnicodeString GetReplayFilenameFromListbox(GameWindow *listbox, Int index)
{
	// 2026-12-02: the replay menu's own list knows each row's file
	if( theReplayMenuActive && listbox != NULL && listbox == listboxReplayFiles && index >= 0 && index < (Int)theShownRows.size() )
	{
		UnicodeString file;
		file.translate( fileOfRow( index ) );
		return file;
	}

	UnicodeString fname = GadgetListBoxGetText(listbox, index);

	if (fname == TheGameText->fetch("GUI:LastReplay"))
	{
		fname.translate(TheRecorder->getLastReplayFileName());
	}

	UnicodeString ext;
	ext.translate(TheRecorder->getReplayExtention());
	fname.concat(ext);

	return fname;
}


//-------------------------------------------------------------------------------------------------
/** Populate the listbox with the names of the available replay files */
//-------------------------------------------------------------------------------------------------
void PopulateReplayFileListbox(GameWindow *listbox)
{
	if (!TheMapCache)
		return;

	// 2026-12-02: the replay menu's own list, searched and sorted
	if( theReplayMenuActive && listbox != NULL && listbox == listboxReplayFiles )
	{
		refreshReplayMenuList( TRUE );
		return;
	}

	// any other list (the in-game "save replay" one): every replay, in the folder's order
	std::vector< ReplayRow > rows;
	readReplayRows( rows );
	std::vector< Int > order;
	for( size_t i = 0; i < rows.size(); i++ )
		order.push_back( (Int)i );
	fillReplayList( listbox, rows, order );
	GadgetListBoxSetSelected(listbox, 0);
}

//-------------------------------------------------------------------------------------------------
/** Initialize the single player menu */
//-------------------------------------------------------------------------------------------------
/// (G28c) the menu's windows found (in 'root', the layout's own, or anywhere when NULL), the list's controls added
/// and the list filled: the shell's menu and the one in a match alike
static void replayMenuSetUp( GameWindow *root )
{
	// get ids for our children controls
	parentReplayMenuID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayMenu.wnd:ParentReplayMenu") );
	buttonLoadID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayMenu.wnd:ButtonLoadReplay") );
	buttonBackID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayMenu.wnd:ButtonBack") );
	listboxReplayFilesID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayMenu.wnd:ListboxReplayFiles") );
	buttonDeleteID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayMenu.wnd:ButtonDeleteReplay") );
	buttonCopyID = TheNameKeyGenerator->nameToKey( AsciiString("ReplayMenu.wnd:ButtonCopyReplay") );

	parentReplayMenu = TheWindowManager->winGetWindowFromId( root, parentReplayMenuID );
	buttonLoad = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonLoadID );
	buttonBack = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonBackID );
	listboxReplayFiles = TheWindowManager->winGetWindowFromId( parentReplayMenu, listboxReplayFilesID );
	buttonDelete = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonDeleteID );
	buttonCopy = TheWindowManager->winGetWindowFromId( parentReplayMenu, buttonCopyID );

	// 2026-12-02: the search box, the columns' names and the Default button; a fresh start each time
	addReplayListControls();
	theReplayMenuActive = TRUE;
	theSortColumn = REPLAY_SORT_DEFAULT;
	theSortAscending = TRUE;
	theAnchorRow = theFocusRow = theLastClickRow = -1;
	theUserPicked = FALSE;
	thePendingDeleteRow = -1;
	thePendingDelete.clear();
	thePendingCopy.clear();
	if( entrySearch != NULL )
	{
		GadgetTextEntrySetText( entrySearch, UnicodeString::TheEmptyString );
		if( theSearchHint == NULL && TheDisplayStringManager != NULL )
			theSearchHint = TheDisplayStringManager->newDisplayString();
		if( theSearchHint != NULL )
		{
			theSearchHint->setFont( entrySearch->winGetFont() );
			theSearchHint->setText( UnicodeString( u"Search replays..." ) );
		}
	}

	//Load the listbox shiznit
	GadgetListBoxReset(listboxReplayFiles);
	PopulateReplayFileListbox(listboxReplayFiles);
}

void ReplayMenu_closeInGame( void );		///< (G28c) below

void ReplayMenuInit( WindowLayout *layout, void *userData )
{
	// (2026-12-19) back at the list after a replay the other engine handed over: back to that engine
	GameEngine_engineHandOverAtMenu();
	TheShell->showShellMap(TRUE);
	// (G28c) a list left from a match (its windows gone with the match) is no more: Back here is the shell's again
	ReplayMenu_closeInGame();
	replayMenuSetUp( NULL );

#if defined _DEBUG || defined _INTERNAL
	WinInstanceData instData;
	instData.init();
	BitSet( instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK );
	instData.m_textLabelString = "Debug: Analyze Replay";
	instData.setTooltipText(UnicodeString(u"Only Used in Debug and Internal!"));
	buttonAnalyzeReplay = TheWindowManager->gogoGadgetPushButton( parentReplayMenu,
																									 WIN_STATUS_ENABLED | WIN_STATUS_IMAGE,
																									 4, 4,
																									 180, 26,
																									 &instData, NULL, TRUE );
#endif

	// show menu
	layout->hide( FALSE );

	// set keyboard focus to main parent
	TheWindowManager->winSetFocus( parentReplayMenu );
	justEntered = TRUE;
	initialGadgetDelay = 2;
	GameWindow *win = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ReplayMenu.wnd:GadgetParent"));
	if(win)
		win->winHide(TRUE);
	isShuttingDown = FALSE;

	// the replay menu's own test: the steps start once the menu has faded in
	if( theReplayMenuTestOpened && theReplayMenuTestStep < 0 )
	{
		theReplayMenuTestStep = 0;
		theReplayMenuTestNextAt = Clock_Milliseconds() + 3000;
	}

}  // end ReplayMenuInit

//-------------------------------------------------------------------------------------------------
/** single player menu shutdown method */
//-------------------------------------------------------------------------------------------------
void ReplayMenuShutdown( WindowLayout *layout, void *userData )
{

	theReplayMenuActive = FALSE;

	Bool popImmediate = *(Bool *)userData;
	if( popImmediate )
	{

		layout->hide( TRUE );
		TheShell->shutdownComplete( layout );
		return;

	}  //end if

	// our shutdown is complete
	TheTransitionHandler->reverse("ReplayMenuFade");
	isShuttingDown = TRUE;
}  // end ReplayMenuShutdown

//-------------------------------------------------------------------------------------------------
/** single player menu update method */
//-------------------------------------------------------------------------------------------------
void ReplayMenuUpdate( WindowLayout *layout, void *userData )
{
	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			TheTransitionHandler->remove("MainMenuDefaultMenuLogoFade");
			TheTransitionHandler->setGroup("ReplayMenuFade");
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}

	if(callCopy)
		copyReplay();
	if(callDelete)
		deleteReplay();

	replayMenuTestUpdate();

		// We'll only be successful if we've requested to
	if(isShuttingDown && TheShell->isAnimFinished()&& TheTransitionHandler->isFinished())
		TheShell->shutdownComplete( layout );

}  // end ReplayMenuUpdate

//-------------------------------------------------------------------------------------------------
/** Replay menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ReplayMenuInput( GameWindow *window, UnsignedInt msg,
																						WindowMsgData mData1, WindowMsgData mData2 )
{

	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;

			// 2026-12-02: the list's keys, which the multi-select list passes on; not while typing a search
			const Bool typing = entrySearch != NULL && TheWindowManager->winGetFocus() == entrySearch;
			const Bool shift = TheKeyboard != NULL && TheKeyboard->isShift();
			const Bool ctrl = TheKeyboard != NULL && TheKeyboard->isCtrl();

			switch( key )
			{

				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{

					//
					// send a simulated selected event to the parent window of the
					// back/exit button
					//
					if( BitTest( state, KEY_STATE_UP ) )
					{

						TheWindowManager->winSendSystemMsg( window, GBM_SELECTED,
																								(WindowMsgData)buttonBack, buttonBackID );

					}  // end if

					// don't let key fall through anywhere else
					return MSG_HANDLED;

				}  // end escape

				case KEY_UP:
				case KEY_DOWN:
					if( typing )
						break;
					if( BitTest( state, KEY_STATE_DOWN ) )
						replayRowsByKey( key == KEY_UP ? -1 : 1, shift );
					return MSG_HANDLED;

				case KEY_ENTER:
				case KEY_KPENTER:
					if( typing )
						break;
					if( BitTest( state, KEY_STATE_UP ) )
						playReplayRow( loadRow() );
					return MSG_HANDLED;

				case KEY_DEL:
					if( typing )
						break;
					if( BitTest( state, KEY_STATE_UP ) )
						askDeletePicked();
					return MSG_HANDLED;

				case KEY_A:
					if( typing || !ctrl )
						break;
					if( BitTest( state, KEY_STATE_DOWN ) )
						pickAllRows();
					return MSG_HANDLED;

			}  // end switch( key )

		}  // end char

	}  // end switch( msg )

	return MSG_IGNORED;

}  // end ReplayMenuInput

//=================================================================================================
// (2026-12-11, G28c) The replay list in a match.  A replay
// can be gone back to from within a match under way.  The
// Escape menu's Save / Load asks Save / Load, Replays or Back
// (QuitMenu.cpp); Replays opens this menu's own layout over the paused match - the same list, search, columns, Delete
// and Copy - and only the start of a replay is different: the match is put away first, its replay kept, as the
// menu's Restart does it (QuitMenu_watchReplay).  Back (or Escape) goes back to the Escape menu, the match untouched.
//=================================================================================================
static WindowLayout *theInGameLayout = NULL;		///< the list's layout in a match, NULL when it is not up
static Bool theReplayMenuInGame = FALSE;
/// a replay picked in the match: started at the end of the client's update (ReplayMenu_watchPicked), out of the click's
/// own handling and every interface update - the match's windows, the clicked button among them, all go with the match
static AsciiString theInGameWatchNext;
extern void QuitMenu_watchReplay( const AsciiString &file );

Bool ReplayMenu_isOpenInGame( void )
{
	return theInGameLayout != NULL;
}

void ReplayMenu_closeInGame( void )
{
	if( theInGameLayout == NULL )
		return;
	// its windows go with the next pass of the window manager (and off the modal stack wherever they are in it)
	theInGameLayout->destroyWindows();
	theInGameLayout->deleteInstance();
	theInGameLayout = NULL;
	theReplayMenuInGame = FALSE;
	theReplayMenuActive = FALSE;
	parentReplayMenu = buttonLoad = buttonBack = listboxReplayFiles = buttonDelete = buttonCopy = NULL;
	entrySearch = buttonDefaultSort = NULL;
	for( Int c = 0; c < REPLAY_SORT_COLUMNS; c++ )
		buttonSortColumn[ c ] = NULL;
	callCopy = callDelete = FALSE;
	thePendingDelete.clear();
	thePendingCopy.clear();
	thePendingReplayFilename.clear();
	theDeleteBox = NULL;
	DEBUG_LOG(( "REPLAY MENU: put away in the match\n" ));
}

void ReplayMenu_openInGame( void )
{
	if( theInGameLayout != NULL || TheWindowManager == NULL )
		return;
	theInGameLayout = TheWindowManager->winCreateLayout( AsciiString( "Menus/ReplayMenu.wnd" ) );
	if( theInGameLayout == NULL )
	{
		DEBUG_LOG(( "REPLAY MENU: Menus/ReplayMenu.wnd could not be made in the match\n" ));
		return;
	}
	GameWindow *root = theInGameLayout->getFirstWindow();
	theReplayMenuInGame = TRUE;
	replayMenuSetUp( root );
	// the shell fades the controls in (ReplayMenuFade); here they are simply there
	GameWindow *gadgets = TheWindowManager->winGetWindowFromId( root, TheNameKeyGenerator->nameToKey( AsciiString( "ReplayMenu.wnd:GadgetParent" ) ) );
	if( gadgets != NULL )
		gadgets->winHide( FALSE );
	justEntered = FALSE;
	isShuttingDown = FALSE;
	theInGameLayout->hide( FALSE );
	theInGameLayout->bringForward();
	if( root != NULL )
		TheWindowManager->winSetModal( root );
	TheWindowManager->winSetFocus( parentReplayMenu );
	DEBUG_LOG(( "REPLAY MENU: opened in the match, %d replays listed\n", (Int)theShownRows.size() ));
}

/// every client frame in a match (HudEditMode_update): what the shell's update does for the list - the Delete and Copy
/// asked for in their "are you sure" boxes
void ReplayMenu_inGameUpdate( void )
{
	if( !theReplayMenuInGame )
		return;
	// its windows gone without it (the match cleared under it): only the pointers are left to drop
	if( theInGameLayout != NULL && theInGameLayout->getFirstWindow() == NULL )
	{
		ReplayMenu_closeInGame();
		return;
	}
	if( callCopy )
		copyReplay();
	if( callDelete )
		deleteReplay();
}

/// (G28c) GameClient::update's end, where Alt+L's load is done (QuickSaves_serviceKeys): the replay picked in the match
void ReplayMenu_watchPicked( void )
{
	if( theInGameWatchNext.isEmpty() )
		return;
	const AsciiString file = theInGameWatchNext;
	theInGameWatchNext.clear();
	if( TheGameLogic == NULL || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return;
	QuitMenu_watchReplay( file );
}

/// a replay picked to be watched: in a match, the list and the match put away first
static void startReplay( const AsciiString &file )
{
	if( theReplayMenuInGame )
	{
		theInGameWatchNext = file;
		DEBUG_LOG(( "REPLAY MENU: '%s' picked in the match\n", theInGameWatchNext.str() ));
		ReplayMenu_closeInGame();
		return;
	}
	TheRecorder->playbackFile( file );
	if( parentReplayMenu != NULL )
		parentReplayMenu->winHide( TRUE );
}

/// (G28c test, QuitMenu.cpp's "76:N") the list's Back, as a click on it
Bool ReplayMenu_testBack( void )
{
	if( !theReplayMenuInGame || buttonBack == NULL || buttonBack->winGetOwner() == NULL )
		return FALSE;
	TheWindowManager->winSendSystemMsg( buttonBack->winGetOwner(), GBM_SELECTED, (WindowMsgData)buttonBack, 0 );
	return TRUE;
}

static void playReplayRow( Int row );

/// (G28c test) the first row whose file has 'part' in its name played, as a double click on it; FALSE when none has
Bool ReplayMenu_testWatch( const char *part )
{
	if( !theReplayMenuInGame || part == NULL )
		return FALSE;
	for( Int row = 0; row < (Int)theShownRows.size(); ++row )
	{
		AsciiString file = fileOfRow( row );
		AsciiString lower = file;
		lower.toLower();
		AsciiString wanted = part;
		wanted.toLower();
		if( strstr( lower.str(), wanted.str() ) != NULL )
		{
			DEBUG_LOG(( "REPLAY MENU TEST: row %d of %d, '%s', double clicked\n", row, (Int)theShownRows.size(), file.str() ));
			playReplayRow( row );
			return TRUE;
		}
	}
	return FALSE;
}

void reallyLoadReplay(void)
{
	// The name was taken when the prompt went up, not now: the list behind it can have been
	// rebuilt since, and re-reading the selected row would play whatever moved into it.
	AsciiString asciiFilename = thePendingReplayFilename;
	thePendingReplayFilename.clear();

	if(asciiFilename.isEmpty())
	{
		MessageBoxOk(TheGameText->fetch("GUI:NoFileSelected"),TheGameText->fetch("GUI:PleaseSelectAFile"), NULL);
		return;
	}

	startReplay( asciiFilename );		// (G28c)
}

/// a row played straight away, as a double click on it always did
static void playReplayRow( Int row )
{
	if( row < 0 || row >= (Int)theShownRows.size() )
		return;
	if( theReplayMenuTestStep >= 0 )
	{
		DEBUG_LOG(( "REPLAY MENU TEST: would play row %d (%s); played nothing\n", row, fileOfRow( row ).str() ));
		return;
	}
	AsciiString asciiFilename = fileOfRow( row );
	startReplay( asciiFilename );		// (G28c)
}

/// Delete Replay (or the Delete key): one "are you sure" for everything picked
static void askDeletePicked( void )
{
	std::vector< Int > rows;
	pickedRows( rows );
	if( rows.empty() )
	{
		MessageBoxOk(TheGameText->fetch("GUI:NoFileSelected"),TheGameText->fetch("GUI:PleaseSelectAFile"), NULL);
		return;
	}
	thePendingDelete.clear();
	for( size_t i = 0; i < rows.size(); i++ )
		thePendingDelete.push_back( fileOfRow( rows[ i ] ) );
	thePendingDeleteRow = rows.front();
	if( rows.size() == 1 )
		theDeleteBox = MessageBoxYesNo(TheGameText->fetch("GUI:DeleteFile"), TheGameText->fetch("GUI:AreYouSureDelete"), deleteReplayFlag, NULL);
	else
	{
		UnicodeString body;
		body.format( u"Are you sure you want to delete all %d selected replays?", (Int)rows.size() );
		theDeleteBox = MessageBoxYesNo( UnicodeString( u"DELETE REPLAYS?" ), body, deleteReplayFlag, NULL );
	}
}

//-------------------------------------------------------------------------------------------------
/** single player menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ReplayMenuSystem( GameWindow *window, UnsignedInt msg,
														 WindowMsgData mData1, WindowMsgData mData2 )
{

	switch( msg )
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CREATE:
		{


			break;

		}  // end create

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{

			break;

		}  // end case

		// --------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
		{

			// if we're givin the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			return MSG_HANDLED;

		}  // end input
		//---------------------------------------------------------------------------------------------
		case GLM_SELECTED:
			{
				// 2026-12-02: a click on a row of the multi-select list (our own picks come back here too)
				GameWindow *control = (GameWindow *)mData1;
				if( control != NULL && control == listboxReplayFiles && !theSettingSelection )
				{
					const Bool shift = TheKeyboard != NULL && TheKeyboard->isShift();
					const Bool ctrl = TheKeyboard != NULL && TheKeyboard->isCtrl();
					replayRowClicked( (Int)mData2, shift, ctrl );
				}
				break;
			}
		//---------------------------------------------------------------------------------------------
		case GEM_UPDATE_TEXT:
			{
				// 2026-12-02: the search, as it is typed
				GameWindow *control = (GameWindow *)mData1;
				if( control != NULL && control == entrySearch )
					refreshReplayMenuList( FALSE );
				break;
			}
		//---------------------------------------------------------------------------------------------
		case GLM_DOUBLE_CLICKED:
			{
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
				if( controlID == listboxReplayFilesID )
				{
					int rowSelected = mData2;

					if (rowSelected >= 0)
						playReplayRow( rowSelected );
				}
				break;
			}
		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			UnicodeString filename;
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			// 2026-12-02: a column's name sorts by it; Default puts the folder's order back
			for( Int c = 0; c < REPLAY_SORT_COLUMNS; c++ )
			{
				if( control == buttonSortColumn[ c ] )
				{
					sortByColumn( c );
					return MSG_HANDLED;
				}
			}
			if( control == buttonDefaultSort )
			{
				sortByDefault();
				return MSG_HANDLED;
			}

#if defined _DEBUG || defined _INTERNAL
			if( controlID == buttonAnalyzeReplay->winGetWindowId() )
			{
				if(listboxReplayFiles)
				{
					Int selected = loadRow();
					if(selected < 0)
					{
						MessageBoxOk(UnicodeString(u"Blah Blah"),UnicodeString(u"Please select something munkee boy"), NULL);
						break;
					}

					filename = GetReplayFilenameFromListbox(listboxReplayFiles, selected);

					AsciiString asciiFilename;
					asciiFilename.translate(filename);
					if (TheRecorder->analyzeReplay(asciiFilename))
					{
						do
						{
							TheRecorder->update();
						} while (TheRecorder->isAnalysisInProgress());
					}
				}
			}
			else
#endif
			if( controlID == buttonLoadID )
			{
				if(listboxReplayFiles)
				{
					Int selected = loadRow();
					if(selected < 0)
					{
						MessageBoxOk(TheGameText->fetch("GUI:NoFileSelected"),TheGameText->fetch("GUI:PleaseSelectAFile"), NULL);
						break;
					}

					filename = GetReplayFilenameFromListbox(listboxReplayFiles, selected);

					AsciiString asciiFilename;
					asciiFilename.translate(filename);

					if(TheRecorder->testVersionPlayback(asciiFilename))
					{
						thePendingReplayFilename = asciiFilename;
						MessageBoxOkCancel(TheGameText->fetch("GUI:OlderReplayVersionTitle"), TheGameText->fetch("GUI:OlderReplayVersion"),reallyLoadReplay ,NULL);
					}
					else
						startReplay( asciiFilename );		// (G28c)

				}
			}  // end else if
			else if( controlID == buttonBackID )
			{

				// thou art directed to return to thy known solar system immediately!
				// (G28c) in a match: back to the Escape menu, the match as it was
				if( theReplayMenuInGame )
					ReplayMenu_closeInGame();
				else
					TheShell->pop();

			}  // end else if
			else if( controlID == buttonDeleteID )
			{
				askDeletePicked();
			}
			else if( controlID == buttonCopyID )
			{
				std::vector< Int > rows;
				pickedRows( rows );
				if( rows.empty() )
				{
					MessageBoxOk(TheGameText->fetch("GUI:NoFileSelected"),TheGameText->fetch("GUI:PleaseSelectAFile"), NULL);
					break;
				}
				thePendingCopy.clear();
				for( size_t i = 0; i < rows.size(); i++ )
					thePendingCopy.push_back( fileOfRow( rows[ i ] ) );
				if( rows.size() == 1 )
					MessageBoxYesNo(TheGameText->fetch("GUI:CopyReplay"), TheGameText->fetch("GUI:AreYouSureCopy"), copyReplayFlag, NULL);
				else
				{
					UnicodeString body;
					body.format( u"Copy all %d selected replays to your desktop?", (Int)rows.size() );
					MessageBoxYesNo( UnicodeString( u"COPY REPLAYS?" ), body, copyReplayFlag, NULL );
				}
			}
			break;
		}  // end selected

		default:
			return MSG_IGNORED;
	}  // end switch

	return MSG_HANDLED;
}  // end ReplayMenuSystem

void deleteReplay( void )
{
	callDelete = FALSE;
	// 2026-12-02: the replays the "are you sure" box was opened for, every one of them
	std::vector< AsciiString > files;
	files.swap( thePendingDelete );
	if( files.empty() )
	{
		MessageBoxOk(TheGameText->fetch("GUI:NoFileSelected"),TheGameText->fetch("GUI:PleaseSelectAFile"), NULL);
		return;
	}
	if( theReplayMenuTestStep >= 0 || theReplayMenuTestOpened )
	{
		DEBUG_LOG(( "REPLAY MENU TEST: would delete %d replays; deleted none\n", (Int)files.size() ));
		return;
	}

	Int failed = 0;
	UnicodeString firstError;
	for( size_t i = 0; i < files.size(); i++ )
	{
		AsciiString filename = TheRecorder->getReplayDir();
		filename.concat( files[ i ] );
		// 2026-12-01: its quick saves go with it (QuickSaves.h)
		QuickSaves_deleteAlong(filename);
		if(!TheLocalFileSystem->deleteFile(filename.str()))
		{
			AsciiString translate;
#if defined(_WIN32)
			char buffer[1024];
			FormatMessage ( FORMAT_MESSAGE_FROM_SYSTEM, NULL, GetLastError(), 0, buffer, sizeof(buffer), NULL);
			translate.set(buffer);
#else
			translate.set(strerror(errno));		// ASCII in the "C" locale the game keeps
#endif
			if( failed == 0 )
				firstError.translate(translate);
			failed++;
		}
	}
	//Load the listbox shiznit
	// the replay that comes after the deleted ones is picked, where the first of them was
	theUserPicked = FALSE;
	refreshReplayMenuList( TRUE );
	if( thePendingDeleteRow >= 0 && !theShownRows.empty() )
	{
		const Int row = thePendingDeleteRow < (Int)theShownRows.size() ? thePendingDeleteRow : (Int)theShownRows.size() - 1;
		std::vector< Int > rows( 1, row );
		setPickedRows( rows );
		theAnchorRow = theFocusRow = row;
		theUserPicked = TRUE;
		showRow( row );
	}
	thePendingDeleteRow = -1;
	if( failed > 0 )
		MessageBoxOk(TheGameText->fetch("GUI:Error"),firstError, NULL);
}


void copyReplay( void )
{
	callCopy = FALSE;
	// 2026-12-02: the replays the box was opened for, every one of them
	std::vector< AsciiString > files;
	files.swap( thePendingCopy );
	if( files.empty() )
	{
		MessageBoxOk(TheGameText->fetch("GUI:NoFileSelected"),TheGameText->fetch("GUI:PleaseSelectAFile"), NULL);
		return;
	}
	if( theReplayMenuTestStep >= 0 || theReplayMenuTestOpened )
	{
		DEBUG_LOG(( "REPLAY MENU TEST: would copy %d replays; copied none\n", (Int)files.size() ));
		return;
	}

	// The "copy" button puts a copy of the selected replay on the player's Desktop.
	char path[1024];
#if defined(_WIN32)
	LPITEMIDLIST pidl;
	SHGetSpecialFolderLocation(NULL, CSIDL_DESKTOPDIRECTORY, &pidl);
	SHGetPathFromIDList(pidl,path);
#else
	// ~/Desktop on macOS, xdg-user-dirs' Desktop on Linux (EarlyOptions.h, C1 (e))
	if (!findDesktopDirectory(path, sizeof(path)))
	{
		UnicodeString errorStr;
		errorStr.translate(AsciiString(strerror(ENOENT)));
		MessageBoxOk(TheGameText->fetch("GUI:Error"),errorStr, NULL);
		return;
	}
#endif
	for( size_t i = 0; i < files.size(); i++ )
	{
		AsciiString filename = TheRecorder->getReplayDir();
		filename.concat( files[ i ] );
		AsciiString newFilename;
		newFilename.set(path);
		newFilename.concat("\\");
		newFilename.concat( files[ i ] );
		// 2026-12-01: its quick saves with it (QuickSaves.h)
		QuickSaves_copyAlong(filename, newFilename);
		if(!TheLocalFileSystem->copyFile(filename.str(),newFilename.str(), FALSE))
		{
#if defined(_WIN32)
			// Win32 only: WideChar and WCHAR are the same two bytes there, which is what makes the cast
			// honest.  The size is in characters, as FormatMessageW takes it; it used to be
			// sizeof(buffer), twice that.
			WideChar buffer[1024];
			FormatMessageW( FORMAT_MESSAGE_FROM_SYSTEM, NULL, GetLastError(), 0, reinterpret_cast<LPWSTR>( buffer ),
				sizeof( buffer ) / sizeof( buffer[0] ), NULL );
			UnicodeString errorStr;
			errorStr.set(buffer);
#else
			UnicodeString errorStr;
			errorStr.translate(AsciiString(strerror(errno)));		// ASCII in the "C" locale the game keeps
#endif
			errorStr.trim();
			MessageBoxOk(TheGameText->fetch("GUI:Error"),errorStr, NULL);
			return;
		}
	}

}

