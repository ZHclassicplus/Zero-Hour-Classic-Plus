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
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: VoiceControlsMenu.cpp ////////////////////////////////////////////////////////////////////
// 2026-11-29.  The VOICE CONTROLS screen, from the main menu, over the shell map.
//
//   the three emblems, China in the middle
//     -> a side: UNITS, BUILDINGS and VOICE WORDS tabs; one card per family (Red Guard and
//        Minigunner are one card)
//          -> a card: it moves up to the left, a line goes down from it and out at right angles to
//             the units it works with (a Chinook to the Rangers who board it and the other
//             transports "mount" calls); its voice commands on the right
//   the microphone of a command trains how YOUR voice says it: hold SPACE and say it, three times
//   or more, with the wave drawn as you speak; play a take back, keep it or redo it; SAVE ADVANCED
//   VOICE SETTINGS.  What the recognizer heard instead ("mouth" for "mount") then fires it too.
//   Words of your own: a unit's or building's buttons, any of them, under a word you type.
//   Seat plans for every transport, capture priorities, the planes "prepare to strike" takes.
//   Profiles: Default (the built-in setup), or your own under a name; RESET TO DEFAULT goes back.
//
// The screen is one window drawn by hand (VoiceControlsMenuDraw), laid out on a 1920x1080 page
// fitted to the middle of the screen.  It talks to the voice helper through two small files in the
// user data folder: VoiceHelper-request.txt (the game's: listen for this word, do not act on it) and
// VoiceHelper-status.txt (the helper's: what it heard, how sure, the take's sound levels, the take).
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/AudioEventRTS.h"
#include "Common/GameAudio.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/ThingTemplate.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/IMEManager.h"
#include "GameClient/Image.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/Mouse.h"
#include "GameClient/Shell.h"
#include "GameClient/VoiceControls.h"
#include "GameClient/WindowLayout.h"
#include "Lib/Clock.h"

#include <stdio.h>
#include <time.h>
#include <string>
#include <map>
#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

//=================================================================================================
// Drawing on a 1920x1080 page fitted to the screen
//=================================================================================================
struct VRect
{
	Real x, y, w, h;
	Bool has( Real px, Real py ) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

static VRect R( Real x, Real y, Real w, Real h )
{
	VRect r = { x, y, w, h };
	return r;
}

static Real s_k = 1.0f, s_ox = 0.0f, s_oy = 0.0f;
static Int PX( Real x ) { return (Int)( s_ox + x * s_k + 0.5f ); }
static Int PY( Real y ) { return (Int)( s_oy + y * s_k + 0.5f ); }
static Int PS( Real v ) { return max( 1, (Int)( v * s_k + 0.5f ) ); }

static const Color COL_TEXT = GameMakeColor( 236, 238, 240, 255 );
static const Color COL_DIM = GameMakeColor( 150, 162, 176, 255 );
static const Color COL_PANEL = GameMakeColor( 12, 16, 22, 214 );
static const Color COL_PANEL2 = GameMakeColor( 24, 30, 40, 230 );
static const Color COL_LINE = GameMakeColor( 78, 96, 116, 255 );
static const Color COL_HOT = GameMakeColor( 255, 214, 120, 255 );
static const Color COL_GOOD = GameMakeColor( 110, 220, 120, 255 );
static const Color COL_BAD = GameMakeColor( 240, 96, 80, 255 );
static const Color COL_SHADOW = GameMakeColor( 0, 0, 0, 170 );

static Color factionColor( Int faction, UnsignedByte alpha = 255 )
{
	switch( faction )
	{
		case VOICE_USA:		return GameMakeColor( 84, 150, 238, alpha );
		case VOICE_CHINA:	return GameMakeColor( 226, 70, 56, alpha );
		case VOICE_GLA:		return GameMakeColor( 214, 178, 72, alpha );
		default:					return GameMakeColor( 160, 160, 160, alpha );
	}
}

static void fill( const VRect& r, Color c )
{
	TheDisplay->drawFillRect( PX( r.x ), PY( r.y ), PS( r.w ), PS( r.h ), c );
}

static void frame( const VRect& r, Real width, Color c )
{
	TheDisplay->drawOpenRect( PX( r.x ), PY( r.y ), PS( r.w ), PS( r.h ), (Real)max( 1, PS( width ) ), c );
}

static void line( Real x1, Real y1, Real x2, Real y2, Real width, Color c )
{
	TheDisplay->drawLine( PX( x1 ), PY( y1 ), PX( x2 ), PY( y2 ), (Real)max( 1, PS( width ) ), c );
}

static std::map<std::string, const Image *> s_images;
static const Image *img( const char *name )
{
	std::map<std::string, const Image *>::iterator it = s_images.find( name );
	if( it != s_images.end() )
		return it->second;
	const Image *found = TheMappedImageCollection ? TheMappedImageCollection->findImageByName( AsciiString( name ) ) : NULL;
	s_images[ name ] = found;
	return found;
}

/// an image fitted inside the box, its own shape kept
static void picture( const Image *image, const VRect& r, Color tint = 0xFFFFFFFF )
{
	if( image == NULL )
		return;
	Real w = r.w, h = r.h;
	const ICoord2D *size = image->getImageSize();
	if( size && size->x > 0 && size->y > 0 )
	{
		const Real aspect = (Real)size->x / (Real)size->y;
		if( w / h > aspect )
			w = h * aspect;
		else
			h = w / aspect;
	}
	const Real x = r.x + ( r.w - w ) * 0.5f, y = r.y + ( r.h - h ) * 0.5f;
	TheDisplay->drawImage( image, PX( x ), PY( y ), PX( x + w ), PY( y + h ), tint );
}

//-------------------------------------------------------------------------------------------------
// Text: display strings kept while they are drawn, freed when a while unused
//-------------------------------------------------------------------------------------------------
struct CachedText
{
	DisplayString *ds;
	UnsignedInt used;
	Int width, height;
};
static std::map<std::string, CachedText> s_texts;
static UnsignedInt s_frame = 0;

static GameFont *fontOf( Int size, Bool bold )
{
	const Int points = max( 7, (Int)( (Real)size * s_k * 0.75f + 0.5f ) );
	return TheFontLibrary ? TheFontLibrary->getFont( AsciiString( "Arial" ), points, bold ) : NULL;
}

static CachedText *textOf( const UnicodeString& s, Int size, Bool bold, Real wrap )
{
	if( TheDisplayStringManager == NULL )
		return NULL;
	std::string key;
	char head[ 48 ];
	snprintf( head, sizeof( head ), "%d|%d|%d|%d|", size, (Int)bold, PS( wrap ), PS( 100.0f ) );
	key = head;
	for( Int i = 0; i < s.getLength(); i++ )
	{
		const UnsignedInt c = (UnsignedInt)s.getCharAt( i );
		if( c < 128 )
			key += (char)c;
		else
		{
			char u[ 12 ];
			snprintf( u, sizeof( u ), "\\%x;", c );
			key += u;
		}
	}
	std::map<std::string, CachedText>::iterator it = s_texts.find( key );
	if( it == s_texts.end() )
	{
		CachedText t;
		t.ds = TheDisplayStringManager->newDisplayString();
		if( t.ds == NULL )
			return NULL;
		t.ds->setFont( fontOf( size, bold ) );
		if( wrap > 0.0f )
			t.ds->setWordWrap( PS( wrap ) );
		t.ds->setText( s );
		t.ds->getSize( &t.width, &t.height );
		t.used = s_frame;
		it = s_texts.insert( std::make_pair( key, t ) ).first;
	}
	it->second.used = s_frame;
	return &it->second;
}

static void forgetTexts( Bool all )
{
	for( std::map<std::string, CachedText>::iterator it = s_texts.begin(); it != s_texts.end(); )
	{
		if( all || s_frame - it->second.used > 240 )
		{
			if( it->second.ds && TheDisplayStringManager )
				TheDisplayStringManager->freeDisplayString( it->second.ds );
			s_texts.erase( it++ );
		}
		else
			++it;
	}
}

static UnicodeString U( const char *s )
{
	UnicodeString u;
	u.translate( AsciiString( s ) );
	return u;
}

static UnicodeString U( const AsciiString& s )
{
	UnicodeString u;
	u.translate( s );
	return u;
}

/// width of the text, in page units
static Real textWidth( const UnicodeString& s, Int size, Bool bold )
{
	CachedText *t = textOf( s, size, bold, 0.0f );
	return t ? (Real)t->width / s_k : 0.0f;
}

/// draws at x (left, centre or right by align 0/1/2), top y; the height used, in page units
static Real text( const UnicodeString& s, Real x, Real y, Int size, Bool bold, Color c, Int align = 0, Real wrap = 0.0f )
{
	if( s.isEmpty() )
		return 0.0f;
	CachedText *t = textOf( s, size, bold, wrap );
	if( t == NULL || t->ds == NULL )
		return 0.0f;
	const Real w = (Real)t->width / s_k;
	Real left = x;
	if( align == 1 )
		left = x - w * 0.5f;
	else if( align == 2 )
		left = x - w;
	t->ds->draw( PX( left ), PY( y ), c, COL_SHADOW );
	return (Real)t->height / s_k;
}

static Real text( const char *s, Real x, Real y, Int size, Bool bold, Color c, Int align = 0, Real wrap = 0.0f )
{
	return text( U( s ), x, y, size, bold, c, align, wrap );
}

/// the text cut to fit, with an ellipsis
static UnicodeString fitted( const UnicodeString& s, Int size, Bool bold, Real maxWidth )
{
	if( textWidth( s, size, bold ) <= maxWidth )
		return s;
	UnicodeString cut = s;
	while( cut.getLength() > 1 )
	{
		UnicodeString shorter;
		for( Int i = 0; i < cut.getLength() - 1; i++ )
			shorter.concat( cut.getCharAt( i ) );
		cut = shorter;
		UnicodeString withDots = cut;
		withDots.concat( U( "..." ) );
		if( textWidth( withDots, size, bold ) <= maxWidth )
			return withDots;
	}
	return cut;
}

/// the size, made a point smaller at a time down to the smallest, at which the text fits
static Int fittingSize( const UnicodeString& s, Int size, Bool bold, Real maxWidth, Int smallest )
{
	for( Int k = size; k > smallest; k-- )
		if( textWidth( s, k, bold ) <= maxWidth )
			return k;
	return smallest;
}

//=================================================================================================
// Input, a frame at a time
//=================================================================================================
enum { EV_LDOWN = 0, EV_LUP, EV_RDOWN, EV_WHEEL, EV_KEY, EV_CHAR };
struct UIEvent
{
	Int type;
	Int x, y;
	Int value;
};
static std::vector<UIEvent> s_events;

static Real s_mx = -1.0f, s_my = -1.0f;
static Bool s_press = FALSE, s_release = FALSE, s_rpress = FALSE;
static Real s_pressX = 0.0f, s_pressY = 0.0f;
static Bool s_pressTaken = FALSE, s_rpressTaken = FALSE;
static Int s_wheel = 0;
static std::vector<Int> s_keys;					///< KEY_ codes went down this frame
static std::vector<WideChar> s_chars;		///< characters typed this frame
static Bool s_active = TRUE;							///< widgets answer (not under a modal)
static Bool s_leftHeld = FALSE;

static void playClick( void )
{
	if( TheAudio == NULL )
		return;
	AudioEventRTS click( "GUIClick" );
	TheAudio->addAudioEvent( &click );
}

static Bool hot( const VRect& r )
{
	return s_active && r.has( s_mx, s_my );
}

static Bool clicked( const VRect& r, Bool sound = TRUE )
{
	if( !s_active || !s_press || s_pressTaken || !r.has( s_pressX, s_pressY ) )
		return FALSE;
	s_pressTaken = TRUE;
	if( sound )
		playClick();
	return TRUE;
}

static Bool rclicked( const VRect& r )
{
	if( !s_active || !s_rpress || s_rpressTaken || !r.has( s_mx, s_my ) )
		return FALSE;
	s_rpressTaken = TRUE;
	return TRUE;
}

static Bool keyWent( Int key )
{
	for( size_t i = 0; i < s_keys.size(); i++ )
		if( s_keys[ i ] == key )
		{
			s_keys.erase( s_keys.begin() + i );
			return TRUE;
		}
	return FALSE;
}

//=================================================================================================
// Widgets
//=================================================================================================
enum { BTN_NORMAL = 0, BTN_PRIMARY, BTN_DANGER, BTN_QUIET };

static Bool button( const VRect& r, const UnicodeString& label, Int style = BTN_NORMAL, Bool enabled = TRUE, Int size = 20 )
{
	const Bool over = enabled && hot( r );
	Color back = COL_PANEL2, edge = COL_LINE, ink = COL_TEXT;
	if( style == BTN_PRIMARY )
	{
		back = GameMakeColor( 40, 86, 52, 235 );
		edge = GameMakeColor( 96, 196, 110, 255 );
	}
	else if( style == BTN_DANGER )
	{
		back = GameMakeColor( 92, 34, 30, 235 );
		edge = GameMakeColor( 210, 90, 76, 255 );
	}
	else if( style == BTN_QUIET )
		back = GameMakeColor( 18, 22, 30, 200 );
	if( !enabled )
	{
		ink = GameMakeColor( 110, 116, 124, 255 );
		edge = GameMakeColor( 56, 64, 74, 255 );
	}
	if( over )
	{
		edge = COL_HOT;
		ink = GameMakeColor( 255, 240, 200, 255 );
	}
	fill( r, back );
	frame( r, over ? 2.0f : 1.0f, edge );
	// a label too long for its button gets a few points smaller before it is cut
	const Int fit = fittingSize( label, size, TRUE, r.w - 12.0f, max( 10, size - 3 ) );
	const Real th = textWidth( label, fit, TRUE ) > 0.0f ? (Real)fit * 1.15f : 0.0f;
	text( fitted( label, fit, TRUE, r.w - 12.0f ), r.x + r.w * 0.5f, r.y + ( r.h - th ) * 0.5f, fit, TRUE, ink, 1 );
	return enabled && clicked( r );
}

static Bool button( const VRect& r, const char *label, Int style = BTN_NORMAL, Bool enabled = TRUE, Int size = 20 )
{
	return button( r, U( label ), style, enabled, size );
}

/// a box with a tick
static Bool toggle( const VRect& r, const UnicodeString& label, Bool on, Bool enabled = TRUE )
{
	const VRect box = R( r.x, r.y + ( r.h - 26.0f ) * 0.5f, 26.0f, 26.0f );
	const Bool over = enabled && hot( r );
	fill( box, COL_PANEL2 );
	frame( box, over ? 2.0f : 1.0f, over ? COL_HOT : COL_LINE );
	if( on )
	{
		line( box.x + 5.0f, box.y + 13.0f, box.x + 11.0f, box.y + 20.0f, 3.0f, COL_GOOD );
		line( box.x + 11.0f, box.y + 20.0f, box.x + 22.0f, box.y + 6.0f, 3.0f, COL_GOOD );
	}
	text( label, r.x + 38.0f, r.y + ( r.h - 22.0f ) * 0.5f, 19, FALSE, enabled ? COL_TEXT : COL_DIM );
	return enabled && clicked( r );
}

/// a button that stays in or out: a box with a tick in it, and the label
static Bool toggleButton( const VRect& r, const char *label, Bool on, Int size = 17 )
{
	const Bool over = hot( r );
	fill( r, on ? GameMakeColor( 24, 60, 34, 240 ) : ( over ? GameMakeColor( 50, 58, 70, 235 ) : COL_PANEL2 ) );
	frame( r, over ? 2.0f : 1.0f, over ? COL_HOT : ( on ? COL_GOOD : COL_LINE ) );
	const VRect box = R( r.x + 10.0f, r.y + ( r.h - 22.0f ) * 0.5f, 22.0f, 22.0f );
	fill( box, GameMakeColor( 8, 10, 14, 255 ) );
	frame( box, 1.0f, on ? COL_GOOD : COL_LINE );
	if( on )
	{
		line( box.x + 4.0f, box.y + 11.0f, box.x + 9.0f, box.y + 17.0f, 3.0f, COL_GOOD );
		line( box.x + 9.0f, box.y + 17.0f, box.x + 18.0f, box.y + 5.0f, 3.0f, COL_GOOD );
	}
	text( fitted( U( label ), size, TRUE, r.w - 52.0f ), r.x + 42.0f, r.y + ( r.h - (Real)size * 1.15f ) * 0.5f, size, TRUE,
				on || over ? COL_TEXT : COL_DIM );
	return clicked( r );
}

/// a thin bar at the right of a window onto a longer list: where in the list the window is
static void scrollBar( const VRect& area, Real contentH, Real scroll )
{
	if( contentH <= area.h + 0.5f )
		return;
	const Real barH = max( 36.0f, area.h * area.h / contentH );
	const Real maxScroll = contentH - area.h;
	const Real barY = area.y + ( area.h - barH ) * max( 0.0f, min( 1.0f, scroll / maxScroll ) );
	fill( R( area.x + area.w - 8.0f, area.y, 4.0f, area.h ), GameMakeColor( 255, 255, 255, 16 ) );
	fill( R( area.x + area.w - 9.0f, barY, 6.0f, barH ), COL_LINE );
}

/// an icon from the menu's sheet, or a letter in a circle when the sheet is missing
static void icon( const char *name, const char *fallback, const VRect& r, Color tint )
{
	const Image *image = img( name );
	if( image )
		picture( image, r, tint );
	else
		text( fallback, r.x + r.w * 0.5f, r.y + r.h * 0.5f - 12.0f, 20, TRUE, tint, 1 );
}

static Bool iconButton( const VRect& r, const char *name, const char *fallback, Bool enabled = TRUE, Color tint = COL_TEXT )
{
	const Bool over = enabled && hot( r );
	fill( r, over ? GameMakeColor( 50, 58, 70, 235 ) : COL_PANEL2 );
	frame( r, over ? 2.0f : 1.0f, over ? COL_HOT : COL_LINE );
	const Real pad = r.h * 0.18f;
	icon( name, fallback, R( r.x + pad, r.y + pad, r.w - 2.0f * pad, r.h - 2.0f * pad ), enabled ? ( over ? COL_HOT : tint ) : COL_DIM );
	return enabled && clicked( r );
}

//=================================================================================================
// The screen's state
//=================================================================================================
enum { PAGE_FACTIONS = 0, PAGE_FACTION, PAGE_FAMILY };
enum { TAB_UNITS = 0, TAB_BUILDINGS, TAB_WORDS, TAB_COUNT };
enum
{
	MODAL_NONE = 0, MODAL_TRAIN, MODAL_SEATS, MODAL_CAPTURE, MODAL_WORD, MODAL_PHRASES, MODAL_SAVE_PROFILE,
	MODAL_LOAD_PROFILE, MODAL_RESET, MODAL_DELETE_WORD, MODAL_SWITCH_ON
};

struct TrainTake
{
	std::vector<Int> levels;
	AsciiString heard, command, wav;
	Real sure, target;
	Bool fires;
	std::vector<AsciiString> dictation;
};

struct TrainState
{
	AsciiString id;											///< command name, num1..num9, or a word's id
	UnicodeString title;
	std::vector<AsciiString> phrases;
	std::vector<TrainTake> kept;
	std::vector<VoiceRecording> earlier;	///< the takes kept in earlier trainings: training again adds to them (2026-11-29)
	Int earlierCount;											///< how many, also those kept before the recordings were
	TrainTake pending;
	Bool hasPending;
	Int seenTake;												///< the helper's take counter already shown
	Bool listening;
	std::vector<Int> liveLevels;
	Bool saved;
	UnicodeString result;
};

static struct MenuState
{
	Int page;
	Int faction;
	Int tab;
	Real scroll[ TAB_COUNT ];
	AsciiString family;
	Real flyT;											///< 0..1, the card's way up to the diagram
	Real flyX, flyY;
	Int modal;
	// a line being typed into
	Bool typing;
	UnicodeString typed;
	Int typedMax;
	// seats
	AsciiString seatsFamily;
	Int seatsVariant;
	VoiceSeatPlan seatsDraft;
	// dragging a card
	Bool dragging;
	AsciiString dragKey;
	Int dragFrom;										///< seat, or capture column, -1 from the palette
	Real dragStartX, dragStartY;
	Bool dragMoved;
	// capture
	std::vector<AsciiString> captureDraft[ 5 ];
	Real captureScroll[ 5 ];
	Int captureFilter;							///< -1 all, else a faction
	// a word of the player's own
	VoiceBinding wordDraft;
	Bool wordIsNew;
	Int wordFaction;
	AsciiString wordPick;						///< the family whose buttons show
	Real wordScroll;
	Real abilityScroll;
	UnicodeString wordError;
	// a command's words
	Int phrasesCommand;
	AsciiString phrasesBinding;
	std::vector<AsciiString> phrasesDraft;
	// profiles
	std::vector<AsciiString> profiles;
	AsciiString deleteWord;
	// training
	TrainState train;
	// a line at the foot of the screen for a moment
	UnicodeString toast;
	UnsignedInt toastUntil;
	Bool wantPop;
	UnsignedInt lastStatusRead;
	UnsignedInt lastRequestWrite;
} s_m;

static void toast( const UnicodeString& t )
{
	s_m.toast = t;
	s_m.toastUntil = Clock_Milliseconds() + 3500;
}

static void startTyping( const UnicodeString& start, Int maxLength );
static void stopTyping( void );

//=================================================================================================
// The voice helper, through two files
//=================================================================================================
struct HelperStatus
{
	Bool alive;
	Int version;
	AsciiString state;
	Int take;
	std::vector<Int> levels;
	AsciiString heard, command, wav, note;
	Real sure, target;
	Bool fires;
	std::vector<AsciiString> dictation;
};
static HelperStatus s_helper;

static std::vector<std::string> splitBars( const std::string& s )
{
	std::vector<std::string> out;
	size_t start = 0;
	for( ;; )
	{
		size_t bar = s.find( '|', start );
		std::string piece = s.substr( start, bar == std::string::npos ? std::string::npos : bar - start );
		if( !piece.empty() )
			out.push_back( piece );
		if( bar == std::string::npos )
			break;
		start = bar + 1;
	}
	return out;
}

static Bool s_testFakeHelper = FALSE;		///< a test picture: the helper is said to listen
static UnsignedInt s_lastStatusRead = 0;

/// (G467) the player has switched his voice on: until then nothing listens (VoiceControls.h)
static Bool voiceOn( void )
{
	return s_testFakeHelper || VoiceControls_switchedOn();
}

static void readHelperStatus( void )
{
	if( s_testFakeHelper )
		return;
	// ten times a second while a take may come in, else four
	const UnsignedInt now = Clock_Milliseconds();
	if( now - s_lastStatusRead < ( s_m.modal == MODAL_TRAIN ? 100u : 250u ) && s_lastStatusRead != 0 )
		return;
	s_lastStatusRead = now;
	HelperStatus st;
	st.alive = FALSE;
	st.version = 0;
	st.take = 0;
	st.sure = st.target = 0.0f;
	st.fires = FALSE;
	FILE *fp = fopen( VoiceControls_userPath( "VoiceHelper-status.txt" ).str(), "rb" );
	if( fp )
	{
		char buf[ 4096 ];
		long beat = 0;
		while( fgets( buf, sizeof( buf ), fp ) )
		{
			std::string l( buf );
			while( !l.empty() && ( l[ l.size() - 1 ] == '\n' || l[ l.size() - 1 ] == '\r' ) )
				l.erase( l.size() - 1 );
			const size_t eq = l.find( '=' );
			if( eq == std::string::npos )
				continue;
			const std::string k = l.substr( 0, eq ), v = l.substr( eq + 1 );
			if( k == "helper" )
				st.version = atoi( v.c_str() );
			else if( k == "beat" )
				beat = atol( v.c_str() );
			else if( k == "state" )
				st.state = v.c_str();
			else if( k == "take" )
				st.take = atoi( v.c_str() );
			else if( k == "levels" )
			{
				size_t start = 0;
				while( start < v.size() )
				{
					size_t comma = v.find( ',', start );
					st.levels.push_back( atoi( v.substr( start, comma == std::string::npos ? std::string::npos : comma - start ).c_str() ) );
					if( comma == std::string::npos )
						break;
					start = comma + 1;
				}
			}
			else if( k == "heard" )
				st.heard = v.c_str();
			else if( k == "command" )
				st.command = v.c_str();
			else if( k == "sure" )
				st.sure = (Real)atof( v.c_str() );
			else if( k == "target" )
				st.target = (Real)atof( v.c_str() );
			else if( k == "fires" )
				st.fires = atoi( v.c_str() ) != 0;
			else if( k == "dictation" )
			{
				std::vector<std::string> d = splitBars( v );
				for( size_t i = 0; i < d.size(); i++ )
					st.dictation.push_back( AsciiString( d[ i ].c_str() ) );
			}
			else if( k == "wav" )
				st.wav = v.c_str();
			else if( k == "note" )
				st.note = v.c_str();
		}
		fclose( fp );
		const long now = (long)time( NULL );
		st.alive = st.version >= 2 && beat > 0 && now - beat <= 4 && now - beat >= -60;
	}
	s_helper = st;
}

/// listen for this command and report it, or (id empty) go back to doing what is heard
static void writeHelperRequest( const AsciiString& id, const std::vector<AsciiString>& phrases )
{
	std::string body;
	char line[ 96 ];
	snprintf( line, sizeof( line ), "beat=%ld\r\n", (long)time( NULL ) );
	body += line;
	body += id.isEmpty() ? "mode=off\r\n" : "mode=listen\r\n";
	body += "id=";
	body += id.str();
	body += "\r\nphrases=";
	for( size_t i = 0; i < phrases.size(); i++ )
	{
		if( i )
			body += "|";
		body += phrases[ i ].str();
	}
	body += "\r\n";
	const AsciiString path = VoiceControls_userPath( "VoiceHelper-request.txt" );
	AsciiString temp = path;
	temp.concat( ".new" );
	FILE *fp = fopen( temp.str(), "wb" );
	if( fp == NULL )
		return;
	fwrite( body.data(), 1, body.size(), fp );
	fclose( fp );
#ifdef _WIN32
	MoveFileExA( temp.str(), path.str(), MOVEFILE_REPLACE_EXISTING );
#else
	rename( temp.str(), path.str() );
#endif
}

static void playTake( const AsciiString& wav )
{
#ifdef _WIN32
	if( wav.isNotEmpty() )
		PlaySoundA( wav.str(), NULL, SND_FILENAME | SND_ASYNC | SND_NODEFAULT );
#endif
}

//=================================================================================================
// What the commands are, for a family
//=================================================================================================
static Bool isRaptor( const VoiceFamily *f )
{
	return f && strstr( f->key.str(), "JetRaptor" ) != NULL;
}

static Bool isChinook( const VoiceFamily *f )
{
	return f && strstr( f->key.str(), "Chinook" ) != NULL;
}

/// a plane that parks at an airfield, so a strike group can take it; helicopters don't park
static Bool strikeCapable( const VoiceFamily *f )
{
	return f && f->kind == VOICE_KIND_AIRCRAFT && f->base && !f->base->isKindOf( KINDOF_PRODUCED_AT_HELIPAD );
}

/// which built-in commands belong on this family's page
static void commandsFor( const VoiceFamily *f, std::vector<Int>& out )
{
	out.clear();
	if( f == NULL )
		return;
	if( strikeCapable( f ) )
	{
		out.push_back( VOICE_CMD_PREPARE );
		if( VoiceControls_strikesWith( f->key ) )
		{
			out.push_back( VOICE_CMD_NUMBERS );
			out.push_back( VOICE_CMD_LAUNCH );
			out.push_back( VOICE_CMD_ABORT );
			out.push_back( VOICE_CMD_CLEAR );
		}
	}
	if( f->kind == VOICE_KIND_AIRCRAFT && isRaptor( f ) )
		out.push_back( VOICE_CMD_FORCEFIRE );
	if( f->rider || f->seats > 0 )
		out.push_back( VOICE_CMD_MOUNT );
	if( isChinook( f ) )
		out.push_back( VOICE_CMD_DROP );
	if( f->capturer )
		out.push_back( VOICE_CMD_CAPTURE );
}

/// the player's words that act on this family
static void wordsFor( const VoiceFamily *f, std::vector<Int>& out )
{
	out.clear();
	const VoiceSettings& s = VoiceControls_settings();
	for( size_t b = 0; b < s.bindings.size(); b++ )
		for( size_t a = 0; a < s.bindings[ b ].actions.size(); a++ )
			if( f && s.bindings[ b ].actions[ a ].family == f->key )
			{
				out.push_back( (Int)b );
				break;
			}
}

static Bool wordInFaction( const VoiceBinding& b, Int faction )
{
	for( size_t a = 0; a < b.actions.size(); a++ )
	{
		const VoiceFamily *f = VoiceControls_family( b.actions[ a ].family );
		if( f && f->faction == faction )
			return TRUE;
	}
	return b.actions.empty();
}

static UnicodeString joinedWords( const std::vector<AsciiString>& words, Int most = 6 )
{
	UnicodeString out;
	for( size_t i = 0; i < words.size() && (Int)i < most; i++ )
	{
		if( i )
			out.concat( U( "  /  " ) );
		out.concat( U( words[ i ] ) );
	}
	if( (Int)words.size() > most )
		out.concat( U( "  ..." ) );
	return out;
}

static UnicodeString actionText( const VoiceAction& a )
{
	const VoiceFamily *f = VoiceControls_family( a.family );
	const VoiceAbility *ab = VoiceControls_ability( f, a.ability );
	UnicodeString out = f ? VoiceControls_familyName( f ) : U( a.family );
	out.concat( U( ": " ) );
	out.concat( ab ? VoiceControls_abilityName( ab ) : U( a.ability ) );
	if( ab && ab->button && ab->button->getCommandType() == GUI_COMMAND_UNIT_BUILD )
	{
		char n[ 16 ];
		snprintf( n, sizeof( n ), "  x%d", a.count );
		out.concat( U( n ) );
	}
	return out;
}

//=================================================================================================
// Cards
//=================================================================================================
static const Real CARD_W = 156.0f, CARD_H = 132.0f;

/// a thing's picture: its button's, else its portrait's - a tech building has no button
static const Image *cameoOfThing( const ThingTemplate *t )
{
	if( t == NULL )
		return NULL;
	return t->getButtonImage() ? t->getButtonImage() : t->getSelectedPortraitImage();
}

static const Image *cameoOf( const VoiceFamily *f )
{
	if( f == NULL )
		return NULL;
	const Image *image = cameoOfThing( f->base );
	for( size_t m = 0; image == NULL && m < f->members.size(); m++ )
		image = cameoOfThing( f->members[ m ].tmpl );
	return image;
}

/// a family's card: its picture, its name, chips for what answers to the voice.  TRUE when clicked
static Bool familyCard( const VoiceFamily *f, const VRect& r, Bool selected = FALSE, Bool chips = TRUE )
{
	if( f == NULL )
		return FALSE;
	const Bool over = hot( r );
	fill( r, over ? GameMakeColor( 30, 38, 50, 240 ) : COL_PANEL2 );
	frame( r, selected || over ? 2.0f : 1.0f, selected ? COL_HOT : ( over ? COL_HOT : factionColor( f->faction, 150 ) ) );
	const Real nameH = 26.0f;
	const VRect pic = R( r.x + 8.0f, r.y + 8.0f, r.w - 16.0f, r.h - nameH - 14.0f );
	const Image *cameo = cameoOf( f );
	if( cameo )
		picture( cameo, pic );
	else
		text( U( "?" ), pic.x + pic.w * 0.5f, pic.y + pic.h * 0.5f - 16.0f, 30, TRUE, COL_DIM, 1 );
	// a long name gets smaller before it gets cut
	const UnicodeString name = VoiceControls_familyName( f );
	const Int nameSize = fittingSize( name, r.w < 140.0f ? 15 : 17, TRUE, r.w - 8.0f, r.w < 140.0f ? 11 : 12 );
	text( fitted( name, nameSize, TRUE, r.w - 8.0f ), r.x + r.w * 0.5f, r.y + r.h - nameH - 2.0f + ( 17 - nameSize ) * 0.6f,
				nameSize, TRUE, COL_TEXT, 1 );

	if( chips && r.w >= 120.0f )
	{
		// what the voice does with it, top right
		std::vector<Int> cmds;
		commandsFor( f, cmds );
		std::vector<Int> words;
		wordsFor( f, words );
		const Int n = (Int)cmds.size() + (Int)words.size();
		if( n > 0 )
		{
			const VRect dot = R( r.x + r.w - 30.0f, r.y + 6.0f, 24.0f, 24.0f );
			fill( dot, GameMakeColor( 20, 70, 36, 230 ) );
			frame( dot, 1.0f, COL_GOOD );
			icon( "VoiceIconMic", "m", R( dot.x + 3.0f, dot.y + 3.0f, 18.0f, 18.0f ), COL_GOOD );
		}
	}
	return clicked( r );
}

//=================================================================================================
// Shared pieces of the page
//=================================================================================================
static UnicodeString factionTitle( Int faction )
{
	switch( faction )
	{
		case VOICE_USA:		return U( "UNITED STATES" );
		case VOICE_CHINA:	return U( "CHINA" );
		case VOICE_GLA:		return U( "GLA" );
		default:					return U( "TECH BUILDINGS" );
	}
}

static const char *emblemImage( Int faction )
{
	switch( faction )
	{
		case VOICE_USA:		return "VoiceEmblemUSA";
		case VOICE_CHINA:	return "VoiceEmblemChina";
		case VOICE_GLA:		return "VoiceEmblemGLA";
		default:					return "";
	}
}

static void emblem( Int faction, const VRect& r, Color tint = 0xFFFFFFFF )
{
	const Image *image = img( emblemImage( faction ) );
	if( image )
	{
		picture( image, r, tint );
		return;
	}
	// no sheet: a ring in the side's colour with its name
	const Color c = factionColor( faction );
	frame( R( r.x + r.w * 0.1f, r.y + r.h * 0.1f, r.w * 0.8f, r.h * 0.8f ), 6.0f, c );
	text( factionTitle( faction ), r.x + r.w * 0.5f, r.y + r.h * 0.45f, 26, TRUE, c, 1 );
}

static void openTrain( const AsciiString& id, const UnicodeString& title, const std::vector<AsciiString>& phrases );
static void openSeats( const VoiceFamily *f );
static void openCapture( void );
static void openWord( const AsciiString& bindingId, const VoiceFamily *startFamily, Int faction );
static void openPhrases( Int command, const AsciiString& bindingId );

static void goFamily( const VoiceFamily *f, const VRect& from )
{
	if( f == NULL )
		return;
	s_m.family = f->key;
	s_m.faction = f->faction == VOICE_TECH ? s_m.faction : f->faction;
	s_m.page = PAGE_FAMILY;
	s_m.flyT = 0.0f;
	s_m.flyX = from.x;
	s_m.flyY = from.y;
}

/// the top bar: the title, the profile and its buttons, whether the helper listens
static void topBar( void )
{
	text( "VOICE CONTROLS", 60.0f, 34.0f, 44, TRUE, COL_TEXT );

	// (G467) the switch, beside the title
	const VRect onOff = R( 60.0f + textWidth( U( "VOICE CONTROLS" ), 44, TRUE ) + 36.0f, 40.0f, 170.0f, 42.0f );
	if( !voiceOn() )
	{
		if( button( onOff, "SWITCH ON", BTN_PRIMARY ) )
			s_m.modal = MODAL_SWITCH_ON;
	}
	else if( button( onOff, "SWITCH OFF", BTN_QUIET ) )
	{
		VoiceControls_switch( FALSE );
		toast( U( "Voice controls are off." ) );
	}

	readHelperStatus();
	const Bool on = voiceOn();
	const Bool alive = on && s_helper.alive;
	const VRect dot = R( 64.0f, 98.0f, 14.0f, 14.0f );
	// the game starts the helper itself; while it gets going (a few seconds) it is said to be starting
	const Bool starting = on && !alive && VoiceControls_helperStarting();
	fill( dot, alive ? COL_GOOD : ( starting ? COL_HOT : ( on ? COL_BAD : COL_DIM ) ) );
	AsciiString state = "Voice helper is listening: hold SPACE in a match and speak.";
	if( !on )
		state = "Voice controls are off: the game does not use your microphone.";
	else if( starting )
		state = "Voice helper is starting...";
	else if( !alive )
	{
		state = "Voice helper is not running";
		if( VoiceControls_helperNote()[ 0 ] != 0 )
		{
			state.concat( ": " );
			state.concat( VoiceControls_helperNote() );
		}
		state.concat( "." );
	}
	text( U( state.str() ), 88.0f, 92.0f, 18, FALSE, alive ? COL_DIM : ( starting || !on ? COL_TEXT : COL_BAD ) );

	// the profile, at the right
	UnicodeString profile = U( "PROFILE:  " );
	profile.concat( U( VoiceControls_profileName() ) );
	const Bool isDefault = VoiceControls_isDefault();
	if( !isDefault && VoiceControls_profileName() == "Default" )
		profile.concat( U( "  (changed)" ) );
	text( profile, 1860.0f, 40.0f, 22, TRUE, COL_TEXT, 2 );
	if( button( R( 1250.0f, 78.0f, 170.0f, 40.0f ), "SAVE AS..." ) )
	{
		s_m.modal = MODAL_SAVE_PROFILE;
		startTyping( VoiceControls_profileName() == "Default" ? UnicodeString::TheEmptyString : U( VoiceControls_profileName() ), 24 );
	}
	if( button( R( 1430.0f, 78.0f, 150.0f, 40.0f ), "LOAD..." ) )
	{
		s_m.profiles = VoiceControls_profiles();
		s_m.modal = MODAL_LOAD_PROFILE;
	}
	if( button( R( 1590.0f, 78.0f, 270.0f, 40.0f ), "RESET TO DEFAULT", BTN_NORMAL, !isDefault ) )
		s_m.modal = MODAL_RESET;
}

static Bool backButton( void )
{
	return button( R( 60.0f, 1004.0f, 200.0f, 50.0f ), "BACK", BTN_NORMAL, TRUE, 22 ) || ( s_active && keyWent( KEY_ESC ) );
}

//=================================================================================================
// The three emblems
//=================================================================================================
static void pageFactions( void )
{
	static const Int order[ 3 ] = { VOICE_USA, VOICE_CHINA, VOICE_GLA };
	for( Int i = 0; i < 3; i++ )
	{
		const Int faction = order[ i ];
		const Real cx = 960.0f + ( i - 1 ) * 560.0f;
		const VRect box = R( cx - 230.0f, 190.0f, 460.0f, 560.0f );
		const Bool over = hot( box );
		const Real grow = over ? 16.0f : 0.0f;
		if( over )
			fill( R( box.x, box.y, box.w, box.h ), GameMakeColor( 255, 255, 255, 14 ) );
		emblem( faction, R( cx - 200.0f - grow, 210.0f - grow, 400.0f + 2.0f * grow, 400.0f + 2.0f * grow ) );
		text( factionTitle( faction ), cx, 640.0f, 34, TRUE, over ? COL_HOT : factionColor( faction ), 1 );

		// how much answers to the voice on that side
		Int families = 0, voiced = 0;
		const std::vector<VoiceFamily>& all = VoiceControls_families();
		for( size_t f = 0; f < all.size(); f++ )
		{
			if( all[ f ].faction != faction )
				continue;
			families++;
			std::vector<Int> c, w;
			commandsFor( &all[ f ], c );
			wordsFor( &all[ f ], w );
			if( !c.empty() || !w.empty() )
				voiced++;
		}
		char line[ 96 ];
		snprintf( line, sizeof( line ), "%d units and buildings, %d answer to your voice", families, voiced );
		text( line, cx, 690.0f, 19, FALSE, COL_DIM, 1 );
		if( clicked( box ) )
		{
			s_m.faction = faction;
			s_m.page = PAGE_FACTION;
			s_m.tab = TAB_UNITS;
			s_m.scroll[ TAB_UNITS ] = s_m.scroll[ TAB_BUILDINGS ] = s_m.scroll[ TAB_WORDS ] = 0.0f;
		}
	}
	text( "Pick a side to see its units and buildings and the voice commands that move them.  Every command has a "
				"microphone: train how YOU say it, so it is caught even on a bad day.",
				960.0f, 790.0f, 21, FALSE, COL_DIM, 1, 1300.0f );
	if( button( R( 760.0f, 900.0f, 400.0f, 56.0f ), "CAPTURE PRIORITIES", BTN_NORMAL, TRUE, 22 ) )
		openCapture();
	if( backButton() )
		s_m.wantPop = TRUE;
}

//=================================================================================================
// One side: units, buildings, voice words
//=================================================================================================
static void wordsList( Int faction, Real top, Real bottom );

static void pageFaction( void )
{
	emblem( s_m.faction, R( 60.0f, 150.0f, 96.0f, 96.0f ) );
	text( factionTitle( s_m.faction ), 172.0f, 170.0f, 36, TRUE, factionColor( s_m.faction ) );

	static const char *const tabNames[ TAB_COUNT ] = { "UNITS", "BUILDINGS", "VOICE WORDS" };
	for( Int t = 0; t < TAB_COUNT; t++ )
	{
		const VRect r = R( 700.0f + t * 250.0f, 170.0f, 236.0f, 52.0f );
		const Bool on = s_m.tab == t;
		fill( r, on ? GameMakeColor( 40, 52, 70, 240 ) : COL_PANEL2 );
		frame( r, on ? 2.0f : 1.0f, on ? factionColor( s_m.faction ) : ( hot( r ) ? COL_HOT : COL_LINE ) );
		text( tabNames[ t ], r.x + r.w * 0.5f, r.y + 13.0f, 22, TRUE, on ? COL_TEXT : COL_DIM, 1 );
		if( clicked( r ) )
			s_m.tab = t;
	}
	line( 60.0f, 236.0f, 1860.0f, 236.0f, 1.0f, COL_LINE );

	const Real top = 252.0f, bottom = 990.0f;
	if( s_m.tab == TAB_WORDS )
		wordsList( s_m.faction, top, bottom );
	else
	{
		// the cards, in sections
		static const Int unitKinds[ 3 ] = { VOICE_KIND_INFANTRY, VOICE_KIND_VEHICLE, VOICE_KIND_AIRCRAFT };
		static const char *const unitTitles[ 3 ] = { "INFANTRY", "VEHICLES", "AIRCRAFT" };
		const Int sections = s_m.tab == TAB_UNITS ? 3 : 1;
		const Real gap = 12.0f, left = 70.0f;
		const Int perRow = (Int)( ( 1850.0f - left ) / ( CARD_W + gap ) );
		Real y = top + 8.0f - s_m.scroll[ s_m.tab ];
		const std::vector<VoiceFamily>& all = VoiceControls_families();
		for( Int s = 0; s < sections; s++ )
		{
			const Int kind = s_m.tab == TAB_UNITS ? unitKinds[ s ] : VOICE_KIND_BUILDING;
			std::vector<const VoiceFamily *> cards;
			for( size_t f = 0; f < all.size(); f++ )
				if( all[ f ].faction == s_m.faction && all[ f ].kind == kind )
					cards.push_back( &all[ f ] );
			if( cards.empty() )
				continue;
			if( s_m.tab == TAB_UNITS )
			{
				// a title shows only with its first row of cards
				if( y >= top - 1.0f && y + 34.0f + CARD_H <= bottom + 1.0f )
					text( unitTitles[ s ], left, y, 22, TRUE, COL_DIM );
				y += 34.0f;
			}
			for( size_t c = 0; c < cards.size(); c++ )
			{
				const Int col = (Int)c % perRow;
				if( c > 0 && col == 0 )
					y += CARD_H + gap;
				const VRect r = R( left + col * ( CARD_W + gap ), y, CARD_W, CARD_H );
				if( r.y >= top - 1.0f && r.y + r.h <= bottom + 1.0f )
				{
					if( familyCard( cards[ c ], r ) )
						goFamily( cards[ c ], r );
				}
			}
			y += CARD_H + gap + 14.0f;
		}
		const Real contentH = y + s_m.scroll[ s_m.tab ] - top;
		const Real maxScroll = max( 0.0f, contentH - ( bottom - top ) );
		if( s_active && s_wheel != 0 && R( 0.0f, top, 1920.0f, bottom - top ).has( s_mx, s_my ) )
			s_m.scroll[ s_m.tab ] -= (Real)s_wheel * 120.0f;
		s_m.scroll[ s_m.tab ] = max( 0.0f, min( maxScroll, s_m.scroll[ s_m.tab ] ) );
		scrollBar( R( 0.0f, top, 1881.0f, bottom - top ), contentH, s_m.scroll[ s_m.tab ] );
	}
	if( backButton() )
		s_m.page = PAGE_FACTIONS;
}

//-------------------------------------------------------------------------------------------------
// A command's row: the microphone, its name and keys, its words, its buttons
//-------------------------------------------------------------------------------------------------
static Real commandRow( Int command, const VoiceFamily *f, Real x, Real y, Real w )
{
	const VRect r = R( x, y, w, 112.0f );
	fill( r, COL_PANEL2 );
	frame( r, 1.0f, COL_LINE );
	VoiceSettings& s = VoiceControls_settings();
	const AsciiString id( VoiceControls_commandName( command ) );
	const VoiceTrained *trained = VoiceControls_trained( id, FALSE );

	// the microphone: train it
	const VRect mic = R( x + 14.0f, y + 22.0f, 68.0f, 68.0f );
	if( command != VOICE_CMD_NUMBERS )
	{
		if( iconButton( mic, "VoiceIconMic", "MIC", TRUE, trained ? COL_GOOD : COL_TEXT ) )
			openTrain( id, VoiceControls_commandTitle( command ), s.words[ command ] );
	}
	text( VoiceControls_commandTitle( command ), x + 100.0f, y + 12.0f, 24, TRUE, COL_TEXT );
	const Int recordings = command == VOICE_CMD_NUMBERS ? 0 : VoiceControls_recordingCount( id );
	if( recordings > 0 )
	{
		char n[ 40 ];
		snprintf( n, sizeof( n ), "%d recording%s", recordings, recordings == 1 ? "" : "s" );
		text( n, x + 100.0f + textWidth( VoiceControls_commandTitle( command ), 24, TRUE ) + 22.0f, y + 17.0f, 17, FALSE, COL_GOOD );
	}
	text( VoiceControls_commandKeys( command ), x + w - 16.0f, y + 16.0f, 17, FALSE, COL_DIM, 2 );
	UnicodeString words = U( "says:  " );
	words.concat( joinedWords( s.words[ command ], command == VOICE_CMD_NUMBERS ? 9 : 6 ) );
	text( fitted( words, 19, FALSE, w - 120.0f ), x + 100.0f, y + 46.0f, 19, FALSE, COL_TEXT );

	// its buttons, bottom right; the help line under the words gets the room they leave
	Real bx = x + w - 14.0f;
	if( command == VOICE_CMD_NUMBERS )
	{
		// each number trains on its own
		for( Int n = 9; n >= 1; n-- )
		{
			char label[ 8 ];
			snprintf( label, sizeof( label ), "%d", n );
			AsciiString nid;
			nid.format( "num%d", n );
			const VRect nb = R( bx - 34.0f, y + 70.0f, 32.0f, 32.0f );
			bx -= 36.0f;
			if( button( nb, label, VoiceControls_trained( nid, FALSE ) ? BTN_PRIMARY : BTN_NORMAL, TRUE, 16 ) )
			{
				std::vector<AsciiString> one( 1, s.words[ VOICE_CMD_NUMBERS ][ n - 1 ] );
				UnicodeString title = U( "Strike group " );
				title.concat( U( label ) );
				openTrain( nid, title, one );
			}
		}
		text( "train:", bx - 8.0f, y + 74.0f, 16, FALSE, COL_DIM, 2 );
		bx -= 70.0f;
	}
	else
	{
		if( button( R( bx - 120.0f, y + 66.0f, 120.0f, 36.0f ), "WORDS", BTN_QUIET, TRUE, 17 ) )
			openPhrases( command, AsciiString::TheEmptyString );
		bx -= 130.0f;
		if( command == VOICE_CMD_MOUNT && f && f->seats > 0 )
		{
			if( button( R( bx - 120.0f, y + 66.0f, 120.0f, 36.0f ), "SEATS", BTN_NORMAL, TRUE, 17 ) )
				openSeats( f );
			bx -= 130.0f;
		}
		if( command == VOICE_CMD_CAPTURE )
		{
			if( button( R( bx - 160.0f, y + 66.0f, 160.0f, 36.0f ), "PRIORITIES", BTN_NORMAL, TRUE, 17 ) )
				openCapture();
			bx -= 170.0f;
		}
		if( command == VOICE_CMD_PREPARE && strikeCapable( f ) )
		{
			// does "prepare" put this plane into the strike groups
			const Bool on = VoiceControls_strikesWith( f->key );
			if( toggleButton( R( bx - 236.0f, y + 66.0f, 236.0f, 36.0f ), "IN STRIKE GROUPS", on ) )
			{
				VoiceControls_setStrikesWith( f->key, !on );
				VoiceControls_save();
			}
			bx -= 246.0f;
		}
	}
	UnicodeString help = VoiceControls_commandHelp( command );
	Bool green = trained && !trained->learned.empty();
	if( green )
	{
		help = U( "also hears your:  " );
		help.concat( joinedWords( trained->learned, 5 ) );
	}
	if( command == VOICE_CMD_NUMBERS )
	{
		// how many takes each number has
		AsciiString counts;
		for( Int n = 1; n <= 9; n++ )
		{
			AsciiString nid;
			nid.format( "num%d", n );
			const Int c = VoiceControls_recordingCount( nid );
			if( c > 0 )
			{
				AsciiString one;
				one.format( "%s%d: %d", counts.isEmpty() ? "" : "    ", n, c );
				counts.concat( one );
			}
		}
		if( counts.isNotEmpty() )
		{
			help = U( "recordings:  " );
			help.concat( U( counts ) );
			green = TRUE;
		}
	}
	text( fitted( help, 16, FALSE, bx - x - 116.0f ), x + 100.0f, y + 78.0f, 16, FALSE, green ? COL_GOOD : COL_DIM );
	return r.h;
}

/// a word of the player's own: what it does, its microphone, edit and delete
static Real wordRow( Int index, Real x, Real y, Real w )
{
	VoiceSettings& s = VoiceControls_settings();
	if( index < 0 || index >= (Int)s.bindings.size() )
		return 0.0f;
	const VoiceBinding binding = s.bindings[ index ];
	const VRect r = R( x, y, w, 112.0f );
	fill( r, GameMakeColor( 22, 30, 26, 232 ) );
	frame( r, 1.0f, GameMakeColor( 70, 120, 84, 255 ) );
	const VoiceTrained *trained = VoiceControls_trained( binding.id, FALSE );
	if( iconButton( R( x + 14.0f, y + 22.0f, 68.0f, 68.0f ), "VoiceIconMic", "MIC", TRUE, trained ? COL_GOOD : COL_TEXT ) )
	{
		UnicodeString title = U( "\"" );
		title.concat( U( binding.words.empty() ? AsciiString( "" ) : binding.words[ 0 ] ) );
		title.concat( U( "\"" ) );
		openTrain( binding.id, title, binding.words );
	}
	UnicodeString title = U( "\"" );
	title.concat( U( binding.words.empty() ? AsciiString( "?" ) : binding.words[ 0 ] ) );
	title.concat( U( "\"   your own word" ) );
	text( title, x + 100.0f, y + 12.0f, 24, TRUE, COL_TEXT );
	const Int recordings = VoiceControls_recordingCount( binding.id );
	if( recordings > 0 )
	{
		char n[ 40 ];
		snprintf( n, sizeof( n ), "%d recording%s", recordings, recordings == 1 ? "" : "s" );
		text( n, x + 100.0f + textWidth( title, 24, TRUE ) + 22.0f, y + 17.0f, 17, FALSE, COL_GOOD );
	}
	UnicodeString does;
	for( size_t a = 0; a < binding.actions.size(); a++ )
	{
		if( a )
			does.concat( U( "   +   " ) );
		does.concat( actionText( binding.actions[ a ] ) );
	}
	if( binding.actions.empty() )
		does = U( "does nothing yet" );
	text( fitted( does, 19, FALSE, w - 120.0f ), x + 100.0f, y + 46.0f, 19, FALSE, COL_TEXT );
	if( trained && !trained->learned.empty() )
	{
		UnicodeString also = U( "also hears your:  " );
		also.concat( joinedWords( trained->learned, 5 ) );
		text( fitted( also, 16, FALSE, w - 420.0f ), x + 100.0f, y + 78.0f, 16, FALSE, COL_GOOD );
	}
	if( button( R( x + w - 134.0f, y + 66.0f, 120.0f, 36.0f ), "DELETE", BTN_DANGER, TRUE, 17 ) )
	{
		s_m.deleteWord = binding.id;
		s_m.modal = MODAL_DELETE_WORD;
	}
	if( button( R( x + w - 264.0f, y + 66.0f, 120.0f, 36.0f ), "EDIT", BTN_NORMAL, TRUE, 17 ) )
		openWord( binding.id, NULL, s_m.faction );
	return r.h;
}

static void wordsList( Int faction, Real top, Real bottom )
{
	Real y = top + 8.0f - s_m.scroll[ TAB_WORDS ];
	const Real x = 70.0f, w = 1780.0f;

	// the player's own words first, and the way to make one
	if( y >= top - 1.0f && y + 52.0f <= bottom )
	{
		text( "YOUR OWN VOICE COMMANDS", x, y + 12.0f, 22, TRUE, COL_DIM );
		if( button( R( x + w - 460.0f, y, 460.0f, 52.0f ), "+  NEW VOICE COMMAND", BTN_PRIMARY, TRUE, 21 ) )
			openWord( AsciiString::TheEmptyString, NULL, faction );
	}
	y += 64.0f;
	const VoiceSettings& s = VoiceControls_settings();
	Int mine = 0;
	for( size_t b = 0; b < s.bindings.size(); b++ )
	{
		if( !wordInFaction( s.bindings[ b ], faction ) )
			continue;
		mine++;
		if( y >= top - 1.0f && y + 112.0f <= bottom )
			wordRow( (Int)b, x, y, w );
		y += 122.0f;
	}
	if( mine == 0 )
	{
		if( y >= top - 1.0f && y + 30.0f <= bottom )
			text( "None yet.  A word of your own can build, research, or press any button of any unit or building.",
						x, y, 19, FALSE, COL_DIM );
		y += 46.0f;
	}
	y += 12.0f;

	// then the ones every player has
	if( y >= top - 1.0f && y + 30.0f <= bottom )
		text( "THE VOICE COMMANDS", x, y, 22, TRUE, COL_DIM );
	y += 36.0f;
	for( Int c = 0; c < VOICE_CMD_COUNT; c++ )
	{
		if( y >= top - 1.0f && y + 112.0f <= bottom )
			commandRow( c, NULL, x, y, w );
		y += 122.0f;
	}
	const Real contentH = y + s_m.scroll[ TAB_WORDS ] - top;
	const Real maxScroll = max( 0.0f, contentH - ( bottom - top ) );
	if( s_active && s_wheel != 0 && R( 0.0f, top, 1920.0f, bottom - top ).has( s_mx, s_my ) )
		s_m.scroll[ TAB_WORDS ] -= (Real)s_wheel * 120.0f;
	s_m.scroll[ TAB_WORDS ] = max( 0.0f, min( maxScroll, s_m.scroll[ TAB_WORDS ] ) );
	scrollBar( R( 0.0f, top, 1881.0f, bottom - top ), contentH, s_m.scroll[ TAB_WORDS ] );
}

//=================================================================================================
// One family: the diagram and its voice commands
//=================================================================================================
enum { ROW_PLAIN = 0, ROW_SET_CAPTURE };

struct DiagramRow
{
	UnicodeString label;
	std::vector<const VoiceFamily *> cards;
	Int action;										///< with no cards, a button in their place
	DiagramRow() : action( ROW_PLAIN ) {}
};

static void diagramRows( const VoiceFamily *f, std::vector<DiagramRow>& rows )
{
	rows.clear();
	const std::vector<VoiceFamily>& all = VoiceControls_families();
	const Int faction = f->faction;
	if( f->seats > 0 )
	{
		// who boards it: the families its seat plan names first, then the side's other riders
		DiagramRow riders;
		riders.label = U( "MOUNT  -  WHO BOARDS" );
		const VoiceMember *first = f->members.empty() ? NULL : &f->members[ 0 ];
		const VoiceSeatPlan *plan = first ? VoiceControls_findSeatPlan( first->variant ) : NULL;
		if( plan )
			for( size_t k = 0; k < plan->seats.size(); k++ )
			{
				const VoiceFamily *who = VoiceControls_family( plan->seats[ k ] );
				if( who && std::find( riders.cards.begin(), riders.cards.end(), who ) == riders.cards.end() )
					riders.cards.push_back( who );
			}
		for( size_t i = 0; i < all.size() && riders.cards.size() < 6; i++ )
			if( all[ i ].faction == faction && all[ i ].rider &&
					std::find( riders.cards.begin(), riders.cards.end(), &all[ i ] ) == riders.cards.end() )
				riders.cards.push_back( &all[ i ] );
		if( !riders.cards.empty() )
			rows.push_back( riders );
		DiagramRow others;
		others.label = U( "MOUNT  -  THE OTHER TRANSPORTS" );
		for( size_t i = 0; i < all.size() && others.cards.size() < 6; i++ )
			if( all[ i ].faction == faction && all[ i ].seats > 0 && &all[ i ] != f )
				others.cards.push_back( &all[ i ] );
		if( !others.cards.empty() )
			rows.push_back( others );
	}
	if( f->rider )
	{
		DiagramRow rides;
		rides.label = U( "MOUNT  -  RIDES IN" );
		for( size_t i = 0; i < all.size() && rides.cards.size() < 6; i++ )
			if( all[ i ].faction == faction && all[ i ].seats > 0 )
				rides.cards.push_back( &all[ i ] );
		if( !rides.cards.empty() )
			rows.push_back( rides );
	}
	if( f->capturer )
	{
		DiagramRow takes;
		takes.label = U( "CAPTURE  -  TAKES FIRST" );
		const VoiceSettings& s = VoiceControls_settings();
		for( Int t = 0; t < VOICE_CAPTURE_TIERS; t++ )
			for( size_t k = 0; k < s.capture[ t ].size() && takes.cards.size() < 6; k++ )
			{
				const VoiceFamily *b = VoiceControls_family( s.capture[ t ][ k ] );
				if( b )
					takes.cards.push_back( b );
			}
		if( takes.cards.empty() )
		{
			takes.label = U( "CAPTURE  -  THE NEAREST BUILDINGS, NONE BEFORE THE OTHERS" );
			takes.action = ROW_SET_CAPTURE;
		}
		rows.push_back( takes );
	}
	if( strikeCapable( f ) )
	{
		// the planes it goes with, or - in them itself - the ones that could go too
		const VoiceSettings& s = VoiceControls_settings();
		const Bool joins = VoiceControls_strikesWith( f->key );
		DiagramRow with;
		with.label = U( joins ? "PREPARE TO STRIKE  -  FLIES WITH" : "PREPARE TO STRIKE  -  THE PLANES IN STRIKE GROUPS" );
		for( size_t k = 0; k < s.strikePlanes.size() && with.cards.size() < 6; k++ )
		{
			const VoiceFamily *p = VoiceControls_family( s.strikePlanes[ k ] );
			if( p && p != f && p->faction == faction )
				with.cards.push_back( p );
		}
		if( !with.cards.empty() )
			rows.push_back( with );
		DiagramRow could;
		could.label = U( "PREPARE TO STRIKE  -  CAN GO IN TOO" );
		for( size_t i = 0; i < all.size() && could.cards.size() < 6; i++ )
			if( &all[ i ] != f && all[ i ].faction == faction && strikeCapable( &all[ i ] ) && !VoiceControls_strikesWith( all[ i ].key ) )
				could.cards.push_back( &all[ i ] );
		if( joins && !could.cards.empty() )
			rows.push_back( could );
	}
	if( f->kind == VOICE_KIND_BUILDING )
	{
		DiagramRow builds;
		builds.label = U( "BUILDS" );
		for( size_t a = 0; a < f->abilities.size() && builds.cards.size() < 7; a++ )
		{
			const CommandButton *b = f->abilities[ a ].button;
			if( b && b->getCommandType() == GUI_COMMAND_UNIT_BUILD && b->getThingTemplate() )
			{
				const VoiceFamily *made = VoiceControls_familyOf( b->getThingTemplate() );
				if( made && std::find( builds.cards.begin(), builds.cards.end(), made ) == builds.cards.end() )
					builds.cards.push_back( made );
			}
		}
		if( !builds.cards.empty() )
			rows.push_back( builds );
	}
	// a word of the player's own that works it together with others
	std::vector<Int> words;
	wordsFor( f, words );
	const VoiceSettings& s = VoiceControls_settings();
	for( size_t w = 0; w < words.size() && rows.size() < 5; w++ )
	{
		const VoiceBinding& b = s.bindings[ words[ w ] ];
		DiagramRow row;
		row.label = U( "\"" );
		row.label.concat( U( b.words.empty() ? AsciiString( "" ) : b.words[ 0 ] ) );
		row.label.concat( U( "\"  -  TOGETHER WITH" ) );
		for( size_t a = 0; a < b.actions.size(); a++ )
		{
			const VoiceFamily *other = VoiceControls_family( b.actions[ a ].family );
			if( other && other != f && std::find( row.cards.begin(), row.cards.end(), other ) == row.cards.end() )
				row.cards.push_back( other );
		}
		if( !row.cards.empty() )
			rows.push_back( row );
	}
}

static void pageFamily( void )
{
	const VoiceFamily *f = VoiceControls_family( s_m.family );
	if( f == NULL )
	{
		s_m.page = PAGE_FACTION;
		return;
	}
	// the card flies up to the top left, then the lines grow out of it
	s_m.flyT = min( 1.0f, s_m.flyT + 0.08f );
	const Real t = s_m.flyT * s_m.flyT * ( 3.0f - 2.0f * s_m.flyT );
	const Real rootX = 90.0f, rootY = 150.0f, rootW = 240.0f, rootH = 210.0f;
	const VRect root = R( s_m.flyX + ( rootX - s_m.flyX ) * t, s_m.flyY + ( rootY - s_m.flyY ) * t,
												CARD_W + ( rootW - CARD_W ) * t, CARD_H + ( rootH - CARD_H ) * t );

	std::vector<DiagramRow> rows;
	diagramRows( f, rows );
	const Real trunkX = rootX + 60.0f;
	const Real rowGap = 160.0f, firstRow = rootY + rootH + 70.0f;
	const Real grow = max( 0.0f, ( s_m.flyT - 0.6f ) / 0.4f );
	if( !rows.empty() && grow > 0.0f )
	{
		const Real lastY = firstRow + ( rows.size() - 1 ) * rowGap + 60.0f;
		const Real trunkEnd = rootY + rootH + ( lastY - rootY - rootH ) * grow;
		line( trunkX, rootY + rootH, trunkX, trunkEnd, 3.0f, factionColor( f->faction ) );
		for( size_t r = 0; r < rows.size(); r++ )
		{
			const Real cy = firstRow + r * rowGap + 60.0f;
			if( cy > trunkEnd + 1.0f )
				break;
			const Real cardW = 136.0f, cardH = 120.0f, gap = 22.0f;
			const Real startX = trunkX + 60.0f;
			const Real endX = startX + rows[ r ].cards.size() * ( cardW + gap ) - gap;
			const Bool asButton = rows[ r ].cards.empty() && rows[ r ].action != ROW_PLAIN;
			line( trunkX, cy, rows[ r ].cards.empty() ? ( asButton ? startX : trunkX + 40.0f ) : endX - cardW * 0.5f, cy, 3.0f,
						factionColor( f->faction ) );
			text( rows[ r ].label, startX, cy - cardH * 0.5f - 30.0f, 17, TRUE, COL_DIM );
			if( asButton && rows[ r ].action == ROW_SET_CAPTURE &&
					button( R( startX, cy - 27.0f, 320.0f, 54.0f ), "SET PRIORITIES", BTN_NORMAL, TRUE, 19 ) )
				openCapture();
			for( size_t c = 0; c < rows[ r ].cards.size(); c++ )
			{
				const VRect card = R( startX + c * ( cardW + gap ), cy - cardH * 0.5f, cardW, cardH );
				fill( card, COL_PANEL );
				if( familyCard( rows[ r ].cards[ c ], card, FALSE, FALSE ) )
					goFamily( rows[ r ].cards[ c ], card );
			}
		}
	}
	familyCard( f, root, TRUE, FALSE );

	// its name and members, then its commands on the right
	const Real rx = 1000.0f, rw = 860.0f;
	text( VoiceControls_familyName( f ), rx, 150.0f, 36, TRUE, factionColor( f->faction ) );
	UnicodeString members;
	Int names = 0;
	for( size_t m = 0; m < f->members.size(); m++ )
	{
		const UnicodeString name = VoiceControls_thingName( f->members[ m ].tmpl );
		Bool dup = FALSE;
		for( size_t k = 0; k < m && !dup; k++ )
			dup = VoiceControls_thingName( f->members[ k ].tmpl ) == name;
		if( dup || name.isEmpty() )
			continue;
		if( !members.isEmpty() )
			members.concat( U( ",  " ) );
		members.concat( name );
		names++;
	}
	if( f->members.size() > 1 )
	{
		UnicodeString all = U( names > 1 ? "Every general's version:  " : "The same card for every general's " );
		all.concat( members );
		text( fitted( all, 18, FALSE, rw ), rx, 200.0f, 18, FALSE, COL_DIM );
	}

	Real y = 246.0f;
	std::vector<Int> cmds;
	commandsFor( f, cmds );
	for( size_t c = 0; c < cmds.size() && y < 900.0f; c++ )
		y += commandRow( cmds[ c ], f, rx, y, rw ) + 10.0f;
	std::vector<Int> words;
	wordsFor( f, words );
	for( size_t w = 0; w < words.size() && y < 900.0f; w++ )
		y += wordRow( words[ w ], rx, y, rw ) + 10.0f;
	if( cmds.empty() && words.empty() )
	{
		text( "No voice command works this one yet.  Give it a word of your own:", rx, y + 10.0f, 20, FALSE, COL_DIM );
		y += 50.0f;
	}
	if( y < 940.0f )
	{
		UnicodeString label = U( "+  NEW VOICE COMMAND FOR " );
		UnicodeString name = VoiceControls_familyName( f );
		for( Int i = 0; i < name.getLength(); i++ )
		{
			WideChar ch = name.getCharAt( i );
			if( ch >= 'a' && ch <= 'z' )
				ch = (WideChar)( ch - 'a' + 'A' );
			label.concat( ch );
		}
		if( button( R( rx, y + 8.0f, rw, 54.0f ), label, BTN_PRIMARY, TRUE, 21 ) )
			openWord( AsciiString::TheEmptyString, f, f->faction );
	}
	if( backButton() )
		s_m.page = PAGE_FACTION;
}

//=================================================================================================
// Modals
//=================================================================================================
static void modalFrame( const VRect& r, const char *title )
{
	fill( R( 0.0f, 0.0f, 1920.0f, 1080.0f ), GameMakeColor( 0, 0, 0, 120 ) );
	fill( r, GameMakeColor( 14, 18, 26, 246 ) );
	frame( r, 2.0f, COL_LINE );
	text( title, r.x + 30.0f, r.y + 22.0f, 30, TRUE, COL_TEXT );
}

//-------------------------------------------------------------------------------------------------
// Typing a line
//-------------------------------------------------------------------------------------------------
static void startTyping( const UnicodeString& start, Int maxLength )
{
	s_m.typing = TRUE;
	s_m.typed = start;
	s_m.typedMax = maxLength;
	s_chars.clear();
}

static void stopTyping( void )
{
	s_m.typing = FALSE;
}

/// the line being typed, in a box; TRUE when Enter went down
static Bool typedLine( const VRect& r )
{
	fill( r, GameMakeColor( 6, 8, 12, 250 ) );
	frame( r, 2.0f, COL_HOT );
	Bool enter = FALSE;
	if( s_m.typing )
	{
		for( size_t i = 0; i < s_chars.size(); i++ )
		{
			const WideChar c = s_chars[ i ];
			if( c >= 32 && c != 127 && s_m.typed.getLength() < s_m.typedMax )
				s_m.typed.concat( c );
		}
		s_chars.clear();
		if( keyWent( KEY_BACKSPACE ) && s_m.typed.getLength() > 0 )
		{
			UnicodeString shorter;
			for( Int i = 0; i < s_m.typed.getLength() - 1; i++ )
				shorter.concat( s_m.typed.getCharAt( i ) );
			s_m.typed = shorter;
		}
		enter = keyWent( KEY_ENTER ) || keyWent( KEY_KPENTER );
	}
	UnicodeString shown = s_m.typed;
	if( ( Clock_Milliseconds() / 500 ) % 2 == 0 )
		shown.concat( (WideChar)'_' );
	text( shown, r.x + 14.0f, r.y + ( r.h - 26.0f ) * 0.5f, 24, FALSE, COL_TEXT );
	return enter;
}

static AsciiString typedAscii( void )
{
	AsciiString out;
	out.translate( s_m.typed );
	return out;
}

//-------------------------------------------------------------------------------------------------
// Training how the player's voice says a command
//-------------------------------------------------------------------------------------------------
static void openTrain( const AsciiString& id, const UnicodeString& title, const std::vector<AsciiString>& phrases )
{
	s_m.train = TrainState();
	s_m.train.id = id;
	s_m.train.title = title;
	s_m.train.phrases = phrases;
	s_m.train.earlierCount = 0;
	const VoiceTrained *before = VoiceControls_trained( id, FALSE );
	if( before )
	{
		s_m.train.earlier = before->recordings;
		s_m.train.earlierCount = VoiceControls_recordingCount( id );
	}
	s_m.train.hasPending = FALSE;
	s_m.train.listening = FALSE;
	s_m.train.saved = FALSE;
	readHelperStatus();
	s_m.train.seenTake = s_helper.take;
	writeHelperRequest( id, phrases );
	s_m.lastRequestWrite = Clock_Milliseconds();
	s_m.modal = MODAL_TRAIN;
}

static void closeTrain( void )
{
	std::vector<AsciiString> none;
	writeHelperRequest( AsciiString::TheEmptyString, none );
	s_m.modal = MODAL_NONE;
}

static Bool isOwnPhrase( const AsciiString& word )
{
	for( size_t i = 0; i < s_m.train.phrases.size(); i++ )
		if( s_m.train.phrases[ i ] == word )
			return TRUE;
	return FALSE;
}

/// what the takes taught: the recognizer's guesses become words for it, its sureness from the takes.  The new
/// takes join the ones kept before, and all of them are weighed again (2026-11-29: a player can go on and
/// say more, and has more ways to say the different commands)
static void saveTraining( void )
{
	VoiceTrained *t = VoiceControls_trained( s_m.train.id, TRUE );
	const Bool olderUnrecorded = t->takes > (Int)t->recordings.size();		// takes from before the recordings were kept
	for( size_t k = 0; k < s_m.train.kept.size(); k++ )
	{
		const TrainTake& take = s_m.train.kept[ k ];
		VoiceRecording rec;
		rec.wav = take.wav;
		rec.target = take.target;
		rec.dictation = take.dictation;
		t->recordings.push_back( rec );
	}
	while( t->recordings.size() > 60 )
		t->recordings.erase( t->recordings.begin() );
	std::map<std::string, Int> score;
	Real lowest = 2.0f;
	for( size_t k = 0; k < t->recordings.size(); k++ )
	{
		const VoiceRecording& take = t->recordings[ k ];
		for( size_t d = 0; d < take.dictation.size() && d < 3; d++ )
		{
			const AsciiString word = VoiceControls_cleanWord( take.dictation[ d ] );
			if( word.isEmpty() || word.getLength() < 2 || word.getLength() > 30 || isOwnPhrase( word ) ||
					VoiceControls_wordTaken( word, s_m.train.id ) )
				continue;
			score[ std::string( word.str() ) ] += 3 - (Int)d;
		}
		if( take.target > 0.0f )
			lowest = min( lowest, take.target );
	}
	std::vector<std::pair<Int, std::string> > ranked;
	for( std::map<std::string, Int>::iterator it = score.begin(); it != score.end(); ++it )
		if( it->second >= 2 )
			ranked.push_back( std::make_pair( -it->second, it->first ) );
	std::sort( ranked.begin(), ranked.end() );
	Int added = 0;
	for( size_t i = 0; i < ranked.size() && added < 8; i++ )
	{
		const AsciiString word( ranked[ i ].second.c_str() );
		if( std::find( t->learned.begin(), t->learned.end(), word ) == t->learned.end() )
		{
			t->learned.push_back( word );
			added++;
		}
	}
	while( t->learned.size() > 16 )
		t->learned.erase( t->learned.begin() );
	Real floor = lowest <= 1.0f ? max( 0.20f, min( 0.45f, lowest * 0.8f ) ) : 0.30f;
	if( t->floor > 0.0f && ( olderUnrecorded || lowest > 1.0f ) )
		floor = min( floor, t->floor );		// what the takes without a recording taught stays
	t->floor = floor;
	t->takes += (Int)s_m.train.kept.size();
	VoiceControls_saveTraining();
	s_m.train.saved = TRUE;
	s_m.train.kept.clear();
	s_m.train.earlier = t->recordings;
	s_m.train.earlierCount = VoiceControls_recordingCount( s_m.train.id );
	s_m.train.hasPending = FALSE;
	char line[ 320 ];
	snprintf( line, sizeof( line ), "Saved: %d recordings of it in all.  It also hears %d way(s) you say it, and fires at %.0f%% sure.  "
						"It works right away, no restart needed: hold SPACE and say it to try it.",
						s_m.train.earlierCount, (Int)t->learned.size(), t->floor * 100.0f );
	s_m.train.result = U( line );
}

static void waveform( const VRect& r, const std::vector<Int>& levels, Color c )
{
	fill( r, GameMakeColor( 4, 8, 12, 250 ) );
	frame( r, 1.0f, COL_LINE );
	const Real mid = r.y + r.h * 0.5f;
	line( r.x + 6.0f, mid, r.x + r.w - 6.0f, mid, 1.0f, GameMakeColor( 50, 64, 80, 255 ) );
	const Int bars = 200;
	const Real step = ( r.w - 12.0f ) / (Real)bars;
	const Int start = max( 0, (Int)levels.size() - bars );
	for( Int i = start; i < (Int)levels.size(); i++ )
	{
		const Real x = r.x + 6.0f + ( i - start ) * step + step * 0.5f;
		const Real h = max( 2.0f, ( r.h * 0.46f ) * (Real)min( 100, max( 0, levels[ i ] ) ) / 100.0f );
		line( x, mid - h, x, mid + h, max( 1.0f, step * 0.6f ), c );
	}
}

static Bool voiceMenuTest( void );

static void modalTrain( void )
{
	const VRect r = R( 260.0f, 170.0f, 1400.0f, 760.0f );
	UnicodeString title = U( "TRAIN  " );
	title.concat( s_m.train.title );
	fill( R( 0.0f, 0.0f, 1920.0f, 1080.0f ), GameMakeColor( 0, 0, 0, 120 ) );
	fill( r, GameMakeColor( 14, 18, 26, 246 ) );
	frame( r, 2.0f, COL_LINE );
	text( title, r.x + 30.0f, r.y + 22.0f, 30, TRUE, COL_TEXT );
	const Real x = r.x + 40.0f;
	Real y = r.y + 80.0f;

	// the helper's news
	const UnsignedInt now = Clock_Milliseconds();
	if( now - s_m.lastRequestWrite > 1000 )
	{
		writeHelperRequest( s_m.train.id, s_m.train.phrases );
		s_m.lastRequestWrite = now;
	}
	readHelperStatus();
	if( !voiceOn() && !voiceMenuTest() )
	{
		// (G467) nothing listens yet: the way to switch it on
		text( "Voice controls are off, so nothing can be heard.  Switch them on to train how you say it.",
					x, y, 21, FALSE, COL_TEXT, 0, 1320.0f );
		if( button( R( x, y + 56.0f, 190.0f, 50.0f ), "SWITCH ON", BTN_PRIMARY ) )
		{
			closeTrain();
			s_m.modal = MODAL_SWITCH_ON;
			return;
		}
		if( button( R( r.x + r.w - 220.0f, r.y + r.h - 76.0f, 190.0f, 50.0f ), "CLOSE" ) || keyWent( KEY_ESC ) )
			closeTrain();
		return;
	}
	if( !s_helper.alive && !voiceMenuTest() )		// the test's pictures show the window as it is with the helper there
	{
		text( VoiceControls_helperStarting()
						? "The voice helper is starting: in a few seconds you can speak here."
						: "The voice helper is not running, so nothing can be heard.  The game starts it: leave VOICE "
							"CONTROLS and come back, or start the game again.",
					x, y, 21, FALSE, VoiceControls_helperStarting() ? COL_TEXT : COL_BAD, 0, 1320.0f );
		if( button( R( r.x + r.w - 220.0f, r.y + r.h - 76.0f, 190.0f, 50.0f ), "CLOSE" ) || keyWent( KEY_ESC ) )
			closeTrain();
		return;
	}
	s_m.train.listening = s_helper.state == "listening";
	if( s_m.train.listening )
		s_m.train.liveLevels = s_helper.levels;
	if( s_helper.take != s_m.train.seenTake && !s_m.train.listening )
	{
		s_m.train.seenTake = s_helper.take;
		TrainTake take;
		take.levels = s_helper.levels;
		take.heard = s_helper.heard;
		take.command = s_helper.command;
		take.wav = s_helper.wav;
		take.sure = s_helper.sure;
		take.target = s_helper.target;
		take.fires = s_helper.fires;
		take.dictation = s_helper.dictation;
		s_m.train.pending = take;
		s_m.train.hasPending = TRUE;
	}

	// what to say
	UnicodeString say = U( "Hold SPACE and say  \"" );
	say.concat( U( s_m.train.phrases.empty() ? AsciiString( "" ) : s_m.train.phrases[ 0 ] ) );
	say.concat( U( "\"  clearly into the microphone, then let go." ) );
	if( s_m.train.saved )
		say = U( "Hold SPACE and say it, to try it out: the line below says what it would do." );
	text( say, x, y, 24, TRUE, COL_TEXT );
	y += 44.0f;
	const Int kept = (Int)s_m.train.kept.size();
	const Int earlier = s_m.train.earlierCount;
	const Int total = earlier + kept;
	if( !s_m.train.saved )
	{
		char line[ 240 ];
		if( earlier == 0 && kept < 3 )
			snprintf( line, sizeof( line ), "Take %d of 3.  Say it the way you would in a match.", kept + ( s_m.train.hasPending ? 0 : 1 ) );
		else if( earlier == 0 )
			snprintf( line, sizeof( line ), "%d takes kept.  Say it more ways if you like (tired, with a cold, faster, quieter), "
								"or save.", kept );
		else if( kept == 0 )
			snprintf( line, sizeof( line ), "%d recording%s of it already.  Each take you keep adds one more way to say it "
								"(tired, with a cold, faster, quieter).", earlier, earlier == 1 ? "" : "s" );
		else
			snprintf( line, sizeof( line ), "%d recording%s of it already, %d new.  Keep more, or save to add the new one%s.",
								earlier, earlier == 1 ? "" : "s", kept, kept == 1 ? "" : "s" );
		text( line, x, y, 19, FALSE, COL_DIM );
	}
	y += 40.0f;

	// the takes: those kept before (dark green; a click plays one), this training's (bright), the next one
	const Int slots = max( 3, total + ( s_m.train.saved ? 0 : 1 ) );
	const Int room = 20;
	const Int first = slots > room ? slots - room : 0;
	Real dx = x;
	if( first > 0 )
	{
		char more[ 24 ];
		snprintf( more, sizeof( more ), "+%d", first );
		text( more, dx + 26.0f, y + 10.0f, 20, TRUE, COL_GOOD, 1 );
		dx += 64.0f;
	}
	const Int unrecorded = earlier - (Int)s_m.train.earlier.size();		// kept before the recordings were
	for( Int k = first; k < slots; k++ )
	{
		const VRect dot = R( dx + ( k - first ) * 58.0f, y, 46.0f, 46.0f );
		const Bool old = k < earlier;
		const Bool mine = !old && k < total;
		AsciiString wav;
		if( old && k >= unrecorded )
			wav = s_m.train.earlier[ k - unrecorded ].wav;
		else if( mine )
			wav = s_m.train.kept[ k - earlier ].wav;
		fill( dot, old ? GameMakeColor( 20, 52, 30, 240 ) : ( mine ? GameMakeColor( 30, 96, 48, 245 ) : COL_PANEL2 ) );
		frame( dot, 2.0f, old || mine ? COL_GOOD : COL_LINE );
		char n[ 8 ];
		snprintf( n, sizeof( n ), "%d", k + 1 );
		text( n, dot.x + 23.0f, dot.y + 10.0f, 20, TRUE, mine ? COL_TEXT : ( old ? COL_GOOD : COL_DIM ), 1 );
		if( wav.isNotEmpty() && clicked( dot ) )
			playTake( wav );
	}
	y += 70.0f;

	// the wave: live while SPACE is held, else the last take's
	const VRect wave = R( x, y, r.w - 80.0f, 190.0f );
	if( s_m.train.listening )
		waveform( wave, s_m.train.liveLevels, COL_HOT );
	else if( s_m.train.hasPending )
		waveform( wave, s_m.train.pending.levels, COL_GOOD );
	else
	{
		std::vector<Int> none;
		waveform( wave, none, COL_DIM );
		text( "( hold SPACE and speak )", wave.x + wave.w * 0.5f, wave.y + wave.h * 0.5f - 14.0f, 20, FALSE, COL_DIM, 1 );
	}
	if( s_m.train.listening )
		text( "LISTENING...", wave.x + 16.0f, wave.y + 12.0f, 20, TRUE, COL_HOT );
	y += 214.0f;

	// what was heard
	if( s_m.train.hasPending && !s_m.train.listening )
	{
		const TrainTake& take = s_m.train.pending;
		char line[ 256 ];
		const Bool mine = take.command == s_m.train.id;
		if( take.heard.isEmpty() )
			snprintf( line, sizeof( line ), "Nothing it knows was heard.  Windows wrote it down as:  %s",
								take.dictation.empty() ? "(nothing)" : take.dictation[ 0 ].str() );
		else if( mine )
			snprintf( line, sizeof( line ), "Heard  \"%s\"  %.0f%% sure: %s", take.heard.str(), take.sure * 100.0f,
								take.fires ? "it fires." : "too unsure to fire yet - the training fixes that." );
		else
			snprintf( line, sizeof( line ), "Heard  \"%s\"  (%s, %.0f%% sure) - not this one.  Windows wrote:  %s", take.heard.str(),
								take.command.str(), take.sure * 100.0f, take.dictation.empty() ? "(nothing)" : take.dictation[ 0 ].str() );
		text( line, x, y, 21, FALSE, mine && take.fires ? COL_GOOD : COL_HOT );
		y += 34.0f;
		if( take.dictation.size() > 1 )
		{
			UnicodeString also = U( "It might also have been:  " );
			std::vector<AsciiString> rest( take.dictation.begin() + 1, take.dictation.end() );
			also.concat( joinedWords( rest, 5 ) );
			text( also, x, y, 18, FALSE, COL_DIM );
		}
		y += 40.0f;
		if( !s_m.train.saved )
		{
			if( button( R( x, y, 170.0f, 52.0f ), "PLAY", BTN_NORMAL ) )
				playTake( take.wav );
			if( button( R( x + 186.0f, y, 170.0f, 52.0f ), "KEEP", BTN_PRIMARY ) )
			{
				s_m.train.kept.push_back( take );
				s_m.train.hasPending = FALSE;
			}
			if( button( R( x + 372.0f, y, 170.0f, 52.0f ), "REDO", BTN_QUIET ) )
				s_m.train.hasPending = FALSE;
		}
	}
	else if( s_m.train.saved && !s_m.train.result.isEmpty() )
		text( s_m.train.result, x, y, 20, FALSE, COL_GOOD, 0, 1320.0f );

	// the way out
	const Real by = r.y + r.h - 76.0f;
	if( !s_m.train.saved )
	{
		if( button( R( r.x + r.w - 600.0f, by, 380.0f, 50.0f ), "SAVE ADVANCED VOICE SETTINGS", BTN_PRIMARY, kept >= 1 && total >= 3, 19 ) )
			saveTraining();
		if( button( R( r.x + r.w - 200.0f, by, 170.0f, 50.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
			closeTrain();
		if( kept > 0 && total < 3 )
			text( "Three takes or more to save.", r.x + r.w - 600.0f, by - 30.0f, 16, FALSE, COL_DIM );
	}
	else
	{
		if( button( R( r.x + r.w - 760.0f, by, 360.0f, 50.0f ), "RECORD MORE WAYS", BTN_NORMAL ) )
		{
			s_m.train.saved = FALSE;
			s_m.train.result = UnicodeString::TheEmptyString;
			s_m.train.hasPending = FALSE;
		}
		if( button( R( r.x + r.w - 380.0f, by, 170.0f, 50.0f ), "FORGET IT", BTN_DANGER ) )
		{
			VoiceTrained *t = VoiceControls_trained( s_m.train.id, FALSE );
			if( t )
			{
				t->learned.clear();
				t->floor = 0.0f;
				t->takes = 0;
				t->recordings.clear();
				VoiceControls_saveTraining();
			}
			toast( U( "The training for it is forgotten." ) );
			closeTrain();
		}
		if( button( R( r.x + r.w - 200.0f, by, 170.0f, 50.0f ), "DONE", BTN_PRIMARY ) || keyWent( KEY_ESC ) )
			closeTrain();
	}
}

//-------------------------------------------------------------------------------------------------
// A transport's seats
//-------------------------------------------------------------------------------------------------
static std::vector<const VoiceMember *> seatVariants( const VoiceFamily *f )
{
	std::vector<const VoiceMember *> out;
	if( f == NULL )
		return out;
	for( size_t m = 0; m < f->members.size(); m++ )
		if( f->members[ m ].seats > 0 && f->members[ m ].variant == f->members[ m ].tmpl->getName() )
			out.push_back( &f->members[ m ] );
	return out;
}

static void loadSeatsDraft( void )
{
	const VoiceFamily *f = VoiceControls_family( s_m.seatsFamily );
	std::vector<const VoiceMember *> variants = seatVariants( f );
	if( variants.empty() )
		return;
	s_m.seatsVariant = max( 0, min( (Int)variants.size() - 1, s_m.seatsVariant ) );
	const VoiceMember *m = variants[ s_m.seatsVariant ];
	s_m.seatsDraft = VoiceControls_seatPlanCopy( m->variant );
	while( (Int)s_m.seatsDraft.seats.size() < m->seats )
		s_m.seatsDraft.seats.push_back( AsciiString::TheEmptyString );
	while( (Int)s_m.seatsDraft.seats.size() > m->seats )
		s_m.seatsDraft.seats.pop_back();
}

static void openSeats( const VoiceFamily *f )
{
	s_m.seatsFamily = f ? f->key : AsciiString::TheEmptyString;
	s_m.seatsVariant = 0;
	s_m.dragging = FALSE;
	loadSeatsDraft();
	s_m.modal = MODAL_SEATS;
}

static void modalSeats( void )
{
	const VoiceFamily *f = VoiceControls_family( s_m.seatsFamily );
	std::vector<const VoiceMember *> variants = seatVariants( f );
	const VRect r = R( 160.0f, 140.0f, 1600.0f, 820.0f );
	modalFrame( r, "SEATS" );
	if( f == NULL || variants.empty() )
	{
		s_m.modal = MODAL_NONE;
		return;
	}
	const Real x = r.x + 40.0f;
	Real y = r.y + 80.0f;
	// one tab per version with seats of its own (Chinook, Combat Chinook)
	for( size_t v = 0; v < variants.size(); v++ )
	{
		const VRect t = R( x + v * 290.0f, y, 276.0f, 46.0f );
		const Bool on = (Int)v == s_m.seatsVariant;
		fill( t, on ? GameMakeColor( 40, 52, 70, 240 ) : COL_PANEL2 );
		frame( t, on ? 2.0f : 1.0f, on ? factionColor( f->faction ) : COL_LINE );
		text( fitted( variants[ v ]->tmpl->getDisplayName(), 19, TRUE, 260.0f ), t.x + t.w * 0.5f, t.y + 12.0f, 19, TRUE, COL_TEXT, 1 );
		if( !on && clicked( t ) )
		{
			s_m.seatsVariant = (Int)v;
			loadSeatsDraft();
		}
	}
	y += 70.0f;
	text( "Seats front to back.  A marked seat goes to that unit first; an empty seat takes anyone.  Drag a unit "
				"onto a seat, drag seats to swap them, right-click a seat to empty it.",
				x, y, 19, FALSE, COL_DIM, 0, r.w - 80.0f );
	y += 60.0f;

	// the bar of seats
	const Int count = (Int)s_m.seatsDraft.seats.size();
	const Real seatW = min( 150.0f, ( r.w - 80.0f - ( count - 1 ) * 10.0f ) / (Real)max( 1, count ) );
	std::vector<VRect> seatRects;
	for( Int s = 0; s < count; s++ )
	{
		const VRect seat = R( x + s * ( seatW + 10.0f ), y, seatW, 150.0f );
		seatRects.push_back( seat );
		const Bool over = hot( seat );
		fill( seat, over && s_m.dragging ? GameMakeColor( 60, 70, 40, 240 ) : COL_PANEL2 );
		frame( seat, over ? 2.0f : 1.0f, over ? COL_HOT : COL_LINE );
		char n[ 8 ];
		snprintf( n, sizeof( n ), "%d", s + 1 );
		text( n, seat.x + 8.0f, seat.y + 4.0f, 16, TRUE, COL_DIM );
		const VoiceFamily *who = VoiceControls_family( s_m.seatsDraft.seats[ s ] );
		if( who )
		{
			picture( cameoOf( who ), R( seat.x + 10.0f, seat.y + 24.0f, seat.w - 20.0f, 86.0f ) );
			text( fitted( VoiceControls_familyName( who ), 15, TRUE, seat.w - 8.0f ), seat.x + seat.w * 0.5f, seat.y + 118.0f, 15, TRUE,
						COL_TEXT, 1 );
		}
		else
			text( "ANYONE", seat.x + seat.w * 0.5f, seat.y + 64.0f, 17, TRUE, COL_DIM, 1 );
		if( rclicked( seat ) )
			s_m.seatsDraft.seats[ s ] = AsciiString::TheEmptyString;
		if( who && !s_m.dragging && clicked( seat, FALSE ) )
		{
			s_m.dragging = TRUE;
			s_m.dragKey = who->key;
			s_m.dragFrom = s;
		}
	}
	y += 190.0f;

	// who can ride, to drag
	text( "UNITS", x, y, 20, TRUE, COL_DIM );
	y += 32.0f;
	const std::vector<VoiceFamily>& all = VoiceControls_families();
	Int shown = 0;
	for( size_t i = 0; i < all.size(); i++ )
	{
		if( !all[ i ].rider || all[ i ].faction != f->faction )
			continue;
		const VRect card = R( x + shown * 150.0f, y, 140.0f, 126.0f );
		shown++;
		if( card.x + card.w > r.x + r.w - 30.0f )
			break;
		if( familyCard( &all[ i ], card, FALSE, FALSE ) && !s_m.dragging )
		{
			s_m.dragging = TRUE;
			s_m.dragKey = all[ i ].key;
			s_m.dragFrom = -1;
		}
	}
	y += 150.0f;

	if( toggle( R( x, y, 760.0f, 40.0f ), U( "Comes for infantry told to mount with no transport selected" ), s_m.seatsDraft.called ) )
		s_m.seatsDraft.called = !s_m.seatsDraft.called;
	if( toggle( R( x + 800.0f, y, 700.0f, 40.0f ), U( "A marked seat takes only its own unit" ), s_m.seatsDraft.strict ) )
		s_m.seatsDraft.strict = !s_m.seatsDraft.strict;

	// the drop
	if( s_m.dragging )
	{
		const VoiceFamily *who = VoiceControls_family( s_m.dragKey );
		if( who && s_mx >= 0.0f )
		{
			const VRect ghost = R( s_mx - 60.0f, s_my - 50.0f, 120.0f, 100.0f );
			fill( ghost, GameMakeColor( 20, 24, 30, 200 ) );
			picture( cameoOf( who ), ghost );
		}
		if( !s_leftHeld )
		{
			for( Int s = 0; s < count; s++ )
				if( seatRects[ s ].has( s_mx, s_my ) )
				{
					if( s_m.dragFrom >= 0 && s_m.dragFrom < count )
					{
						const AsciiString there = s_m.seatsDraft.seats[ s ];
						s_m.seatsDraft.seats[ s ] = s_m.seatsDraft.seats[ s_m.dragFrom ];
						s_m.seatsDraft.seats[ s_m.dragFrom ] = there;
					}
					else
						s_m.seatsDraft.seats[ s ] = s_m.dragKey;
					playClick();
				}
			s_m.dragging = FALSE;
		}
	}

	const Real by = r.y + r.h - 76.0f;
	if( button( R( x, by, 260.0f, 50.0f ), "RESET TO DEFAULT" ) )
	{
		VoiceSettings defaults;
		VoiceControls_defaults( defaults );
		Bool found = FALSE;
		for( size_t p = 0; p < defaults.seatPlans.size(); p++ )
			if( defaults.seatPlans[ p ].variant == s_m.seatsDraft.variant )
			{
				s_m.seatsDraft = defaults.seatPlans[ p ];
				found = TRUE;
			}
		if( !found )
		{
			s_m.seatsDraft.called = FALSE;
			s_m.seatsDraft.strict = FALSE;
			for( size_t k = 0; k < s_m.seatsDraft.seats.size(); k++ )
				s_m.seatsDraft.seats[ k ] = AsciiString::TheEmptyString;
		}
	}
	if( button( R( r.x + r.w - 400.0f, by, 170.0f, 50.0f ), "SAVE", BTN_PRIMARY ) )
	{
		VoiceControls_seatPlanFor( s_m.seatsDraft.variant ) = s_m.seatsDraft;
		VoiceControls_save();
		toast( U( "Seats saved." ) );
		s_m.modal = MODAL_NONE;
	}
	if( button( R( r.x + r.w - 210.0f, by, 170.0f, 50.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
		s_m.modal = MODAL_NONE;
}

//-------------------------------------------------------------------------------------------------
// Capture priorities
//-------------------------------------------------------------------------------------------------
static void openCapture( void )
{
	for( Int c = 0; c < 5; c++ )
	{
		s_m.captureDraft[ c ].clear();
		s_m.captureScroll[ c ] = 0.0f;
	}
	const VoiceSettings& s = VoiceControls_settings();
	for( Int t = 0; t < VOICE_CAPTURE_TIERS; t++ )
		s_m.captureDraft[ t ] = s.capture[ t ];
	s_m.captureDraft[ 4 ] = s.captureNever;
	const std::vector<VoiceFamily>& all = VoiceControls_families();
	for( Int pass = 0; pass < 2; pass++ )		// the neutral buildings first
		for( size_t i = 0; i < all.size(); i++ )
		{
			if( !all[ i ].capturable || ( pass == 0 ) != ( all[ i ].faction == VOICE_TECH ) )
				continue;
			Bool placed = FALSE;
			for( Int c = 0; c < 5 && !placed; c++ )
				placed = std::find( s_m.captureDraft[ c ].begin(), s_m.captureDraft[ c ].end(), all[ i ].key ) != s_m.captureDraft[ c ].end();
			if( !placed )
				s_m.captureDraft[ 3 ].push_back( all[ i ].key );
		}
	s_m.captureFilter = -1;
	s_m.dragging = FALSE;
	s_m.modal = MODAL_CAPTURE;
}

static void modalCapture( void )
{
	const VRect r = R( 60.0f, 120.0f, 1800.0f, 880.0f );
	modalFrame( r, "CAPTURE PRIORITIES" );
	text( "\"Capture\" sends each selected unit to its own building, the nearest pairs first.  A building in a "
				"higher column is taken before any in a lower one; NEVER is left alone.  Drag the buildings between "
				"the columns.",
				r.x + 30.0f, r.y + 66.0f, 18, FALSE, COL_DIM, 0, r.w - 60.0f );
	static const char *const titles[ 5 ] = { "PRIMARY", "SECONDARY", "TERTIARY", "ANYTHING ELSE", "NEVER" };
	const Real colW = 340.0f, gap = 12.0f, top = r.y + 150.0f, bottom = r.y + r.h - 100.0f;
	std::vector<VRect> cols;
	for( Int c = 0; c < 5; c++ )
	{
		const VRect col = R( r.x + 30.0f + c * ( colW + gap ), top, colW, bottom - top );
		cols.push_back( col );
		const Bool target = s_m.dragging && hot( col );
		fill( col, target ? GameMakeColor( 40, 50, 34, 240 ) : COL_PANEL );
		frame( col, target ? 2.0f : 1.0f, target ? COL_HOT : ( c == 4 ? GameMakeColor( 150, 70, 60, 255 ) : COL_LINE ) );
		text( titles[ c ], col.x + colW * 0.5f, col.y + 10.0f, 21, TRUE, c == 4 ? COL_BAD : COL_TEXT, 1 );

		// the cards, two to a row; ANYTHING ELSE has the sides to show at its top
		const Real cardW = ( colW - 30.0f ) * 0.5f, cardH = 112.0f;
		const Real cardsTop = col.y + ( c == 3 ? 88.0f : 46.0f );
		if( c == 3 )
		{
			static const char *const filters[ 5 ] = { "ALL", "TECH", "USA", "CHINA", "GLA" };
			static const Int filterFaction[ 5 ] = { -1, VOICE_TECH, VOICE_USA, VOICE_CHINA, VOICE_GLA };
			const Real fw = ( colW - 8.0f - 3.0f * 4.0f ) / 5.0f;
			for( Int i = 0; i < 5; i++ )
			{
				const VRect fb = R( col.x + 4.0f + i * ( fw + 3.0f ), col.y + 44.0f, fw, 32.0f );
				if( button( fb, filters[ i ], s_m.captureFilter == filterFaction[ i ] ? BTN_PRIMARY : BTN_QUIET, TRUE, 14 ) )
				{
					s_m.captureFilter = filterFaction[ i ];
					s_m.captureScroll[ 3 ] = 0.0f;
				}
			}
		}
		Real y = cardsTop - s_m.captureScroll[ c ];
		Int n = 0;
		for( size_t k = 0; k < s_m.captureDraft[ c ].size(); k++ )
		{
			const VoiceFamily *b = VoiceControls_family( s_m.captureDraft[ c ][ k ] );
			if( b == NULL )
				continue;
			if( c == 3 && s_m.captureFilter >= 0 && b->faction != s_m.captureFilter )
				continue;
			const VRect card = R( col.x + 10.0f + ( n % 2 ) * ( cardW + 10.0f ), y + ( n / 2 ) * ( cardH + 8.0f ), cardW, cardH );
			n++;
			if( card.y < cardsTop - 1.0f || card.y + card.h > col.y + col.h - 4.0f )
				continue;
			if( familyCard( b, card, FALSE, FALSE ) && !s_m.dragging )
			{
				s_m.dragging = TRUE;
				s_m.dragKey = b->key;
				s_m.dragFrom = c;
			}
		}
		const VRect window = R( col.x, cardsTop, colW, col.y + col.h - 4.0f - cardsTop );
		const Real contentH = ( ( n + 1 ) / 2 ) * ( cardH + 8.0f );
		const Real maxScroll = max( 0.0f, contentH - window.h );
		if( s_active && s_wheel != 0 && col.has( s_mx, s_my ) )
			s_m.captureScroll[ c ] -= (Real)s_wheel * 120.0f;
		s_m.captureScroll[ c ] = max( 0.0f, min( maxScroll, s_m.captureScroll[ c ] ) );
		scrollBar( window, contentH, s_m.captureScroll[ c ] );
	}
	if( s_m.dragging )
	{
		const VoiceFamily *b = VoiceControls_family( s_m.dragKey );
		if( b && s_mx >= 0.0f )
		{
			const VRect ghost = R( s_mx - 60.0f, s_my - 50.0f, 120.0f, 100.0f );
			fill( ghost, GameMakeColor( 20, 24, 30, 200 ) );
			picture( cameoOf( b ), ghost );
		}
		if( !s_leftHeld )
		{
			for( Int c = 0; c < 5; c++ )
				if( cols[ c ].has( s_mx, s_my ) && c != s_m.dragFrom )
				{
					for( Int k = 0; k < 5; k++ )
						s_m.captureDraft[ k ].erase( std::remove( s_m.captureDraft[ k ].begin(), s_m.captureDraft[ k ].end(), s_m.dragKey ),
																				 s_m.captureDraft[ k ].end() );
					s_m.captureDraft[ c ].push_back( s_m.dragKey );
					playClick();
				}
			s_m.dragging = FALSE;
		}
	}
	const Real by = r.y + r.h - 70.0f;
	if( button( R( r.x + 30.0f, by, 300.0f, 50.0f ), "NO PRIORITIES" ) )
	{
		for( Int c = 0; c < 5; c++ )
			if( c != 3 )
			{
				s_m.captureDraft[ 3 ].insert( s_m.captureDraft[ 3 ].end(), s_m.captureDraft[ c ].begin(), s_m.captureDraft[ c ].end() );
				s_m.captureDraft[ c ].clear();
			}
	}
	if( button( R( r.x + r.w - 400.0f, by, 170.0f, 50.0f ), "SAVE", BTN_PRIMARY ) )
	{
		VoiceSettings& s = VoiceControls_settings();
		for( Int t = 0; t < VOICE_CAPTURE_TIERS; t++ )
			s.capture[ t ] = s_m.captureDraft[ t ];
		s.captureNever = s_m.captureDraft[ 4 ];
		VoiceControls_save();
		toast( U( "Capture priorities saved." ) );
		s_m.modal = MODAL_NONE;
	}
	if( button( R( r.x + r.w - 210.0f, by, 170.0f, 50.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
		s_m.modal = MODAL_NONE;
}

//-------------------------------------------------------------------------------------------------
// A word of the player's own
//-------------------------------------------------------------------------------------------------
static void openWord( const AsciiString& bindingId, const VoiceFamily *startFamily, Int faction )
{
	const VoiceBinding *existing = bindingId.isEmpty() ? NULL : VoiceControls_binding( bindingId );
	s_m.wordIsNew = existing == NULL;
	if( existing )
		s_m.wordDraft = *existing;
	else
	{
		s_m.wordDraft = VoiceBinding();
		s_m.wordDraft.id = VoiceControls_newBindingId();
	}
	s_m.wordFaction = faction >= 0 && faction < VOICE_TECH ? faction : VOICE_USA;
	s_m.wordPick = startFamily ? startFamily->key : AsciiString::TheEmptyString;
	if( s_m.wordPick.isEmpty() && existing && !existing->actions.empty() )
		s_m.wordPick = existing->actions[ 0 ].family;
	s_m.wordScroll = 0.0f;
	s_m.abilityScroll = 0.0f;
	s_m.wordError.clear();
	startTyping( existing && !existing->words.empty() ? U( existing->words[ 0 ] ) : UnicodeString::TheEmptyString, 30 );
	s_m.modal = MODAL_WORD;
}

static Int actionIndex( const AsciiString& family, const AsciiString& ability )
{
	for( size_t a = 0; a < s_m.wordDraft.actions.size(); a++ )
		if( s_m.wordDraft.actions[ a ].family == family && s_m.wordDraft.actions[ a ].ability == ability )
			return (Int)a;
	return -1;
}

static void modalWord( void )
{
	const VRect r = R( 40.0f, 110.0f, 1840.0f, 900.0f );
	modalFrame( r, s_m.wordIsNew ? "NEW VOICE COMMAND" : "EDIT VOICE COMMAND" );
	const Real top = r.y + 76.0f;

	// left: a side and its units and buildings
	static const Int sides[ 3 ] = { VOICE_USA, VOICE_CHINA, VOICE_GLA };
	for( Int i = 0; i < 3; i++ )
	{
		const VRect e = R( r.x + 30.0f + i * 110.0f, top, 96.0f, 96.0f );
		const Bool on = s_m.wordFaction == sides[ i ];
		if( on )
			fill( e, GameMakeColor( 255, 255, 255, 20 ) );
		frame( e, on ? 2.0f : 1.0f, on ? factionColor( sides[ i ] ) : COL_LINE );
		emblem( sides[ i ], R( e.x + 6.0f, e.y + 6.0f, e.w - 12.0f, e.h - 12.0f ), on ? 0xFFFFFFFF : GameMakeColor( 255, 255, 255, 150 ) );
		if( clicked( e ) )
		{
			s_m.wordFaction = sides[ i ];
			s_m.wordScroll = 0.0f;
		}
	}
	text( "1.  PICK A UNIT OR BUILDING", r.x + 380.0f, top + 34.0f, 21, TRUE, COL_DIM );
	const VRect list = R( r.x + 30.0f, top + 110.0f, 700.0f, r.h - 300.0f );
	fill( list, COL_PANEL );
	frame( list, 1.0f, COL_LINE );
	const std::vector<VoiceFamily>& all = VoiceControls_families();
	const Real cw = 128.0f, ch = 116.0f, gap = 8.0f;
	const Int perRow = 5;
	Int n = 0;
	for( size_t i = 0; i < all.size(); i++ )
	{
		if( all[ i ].faction != s_m.wordFaction || all[ i ].abilities.empty() )
			continue;
		const VRect card = R( list.x + 10.0f + ( n % perRow ) * ( cw + gap ), list.y + 10.0f + ( n / perRow ) * ( ch + gap ) - s_m.wordScroll, cw, ch );
		n++;
		if( card.y < list.y || card.y + card.h > list.y + list.h )
			continue;
		if( familyCard( &all[ i ], card, all[ i ].key == s_m.wordPick, FALSE ) && all[ i ].key != s_m.wordPick )
		{
			s_m.wordPick = all[ i ].key;
			s_m.abilityScroll = 0.0f;
		}
	}
	const Real contentH = 20.0f + ( ( n + perRow - 1 ) / perRow ) * ( ch + gap );
	const Real maxScroll = max( 0.0f, contentH - list.h );
	if( s_active && s_wheel != 0 && list.has( s_mx, s_my ) )
		s_m.wordScroll -= (Real)s_wheel * 120.0f;
	s_m.wordScroll = max( 0.0f, min( maxScroll, s_m.wordScroll ) );
	scrollBar( list, contentH, s_m.wordScroll );

	// middle: its buttons
	const Real mx = r.x + 760.0f, mw = 520.0f;
	text( "2.  PICK WHAT IT SHOULD DO  (ONE OR MORE)", mx, top + 34.0f, 21, TRUE, COL_DIM );
	const VoiceFamily *pick = VoiceControls_family( s_m.wordPick );
	const VRect abilityWindow = R( mx, top + 110.0f, mw + 14.0f, ( r.y + r.h - 190.0f ) - ( top + 110.0f ) );
	Real y = abilityWindow.y - s_m.abilityScroll;
	if( pick == NULL )
		text( "Pick a unit or building on the left.", mx, abilityWindow.y, 19, FALSE, COL_DIM );
	else
	{
		for( size_t a = 0; a < pick->abilities.size(); a++ )
		{
			const VoiceAbility& ab = pick->abilities[ a ];
			const VRect row = R( mx, y, mw, 58.0f );
			if( row.y < abilityWindow.y - 1.0f || row.y + row.h > abilityWindow.y + abilityWindow.h + 1.0f )
			{
				y += 64.0f;
				continue;
			}
			const Int at = actionIndex( pick->key, ab.key );
			const Bool on = at >= 0;
			fill( row, on ? GameMakeColor( 24, 60, 34, 240 ) : COL_PANEL2 );
			frame( row, on || hot( row ) ? 2.0f : 1.0f, on ? COL_GOOD : ( hot( row ) ? COL_HOT : COL_LINE ) );
			picture( ab.button ? ab.button->getButtonImage() : NULL, R( row.x + 6.0f, row.y + 4.0f, 64.0f, 50.0f ) );
			text( fitted( VoiceControls_abilityName( &ab ), 19, TRUE, mw - 220.0f ), row.x + 80.0f, row.y + 16.0f, 19, TRUE, COL_TEXT );
			if( on && ab.button && ab.button->getCommandType() == GUI_COMMAND_UNIT_BUILD )
			{
				// how many to build
				VoiceAction& act = s_m.wordDraft.actions[ at ];
				if( button( R( row.x + mw - 130.0f, row.y + 12.0f, 34.0f, 34.0f ), "-", BTN_QUIET, act.count > 1, 18 ) )
					act.count--;
				char cnt[ 8 ];
				snprintf( cnt, sizeof( cnt ), "x%d", act.count );
				text( cnt, row.x + mw - 74.0f, row.y + 16.0f, 19, TRUE, COL_TEXT, 1 );
				if( button( R( row.x + mw - 48.0f, row.y + 12.0f, 34.0f, 34.0f ), "+", BTN_QUIET, act.count < 9, 18 ) )
					act.count++;
			}
			else if( clicked( row ) )
			{
				if( on )
					s_m.wordDraft.actions.erase( s_m.wordDraft.actions.begin() + at );
				else
				{
					VoiceAction act;
					act.family = pick->key;
					act.ability = ab.key;
					act.count = 1;
					s_m.wordDraft.actions.push_back( act );
				}
			}
			if( on && ab.button && ab.button->getCommandType() == GUI_COMMAND_UNIT_BUILD && clicked( R( row.x, row.y, mw - 140.0f, row.h ) ) )
				s_m.wordDraft.actions.erase( s_m.wordDraft.actions.begin() + at );
			y += 64.0f;
		}
		const Real abilitiesH = (Real)pick->abilities.size() * 64.0f;
		const Real maxAbilityScroll = max( 0.0f, abilitiesH - abilityWindow.h );
		if( s_active && s_wheel != 0 && abilityWindow.has( s_mx, s_my ) )
			s_m.abilityScroll -= (Real)s_wheel * 128.0f;
		s_m.abilityScroll = max( 0.0f, min( maxAbilityScroll, s_m.abilityScroll ) );
		scrollBar( abilityWindow, abilitiesH, s_m.abilityScroll );
	}

	// right: what it does, the word
	const Real wx = r.x + 1310.0f, ww = 500.0f;
	text( "3.  THE WORD", wx, top + 34.0f, 21, TRUE, COL_DIM );
	typedLine( R( wx, top + 80.0f, ww, 56.0f ) );
	if( !s_m.wordError.isEmpty() )
		text( s_m.wordError, wx, top + 144.0f, 17, FALSE, COL_BAD, 0, ww );
	text( "IT DOES", wx, top + 190.0f, 19, TRUE, COL_DIM );
	y = top + 222.0f;
	if( s_m.wordDraft.actions.empty() )
		text( "nothing yet: pick buttons in the middle", wx, y, 18, FALSE, COL_DIM );
	for( size_t a = 0; a < s_m.wordDraft.actions.size() && y < r.y + r.h - 200.0f; a++ )
	{
		text( fitted( actionText( s_m.wordDraft.actions[ a ] ), 18, FALSE, ww - 50.0f ), wx, y, 18, FALSE, COL_TEXT );
		if( button( R( wx + ww - 36.0f, y - 4.0f, 32.0f, 32.0f ), "x", BTN_QUIET, TRUE, 16 ) )
		{
			s_m.wordDraft.actions.erase( s_m.wordDraft.actions.begin() + a );
			break;
		}
		y += 38.0f;
	}
	text( "A unit's button works on the ones of it you have selected; a target goes where the mouse is.  "
				"A building's button needs nothing selected: the least busy one of them does it.",
				wx, r.y + r.h - 186.0f, 16, FALSE, COL_DIM, 0, ww );

	// the way out
	const AsciiString word = VoiceControls_cleanWord( typedAscii() );
	const Bool ready = word.isNotEmpty() && !s_m.wordDraft.actions.empty();
	const Real by = r.y + r.h - 76.0f;
	Bool save = FALSE, train = FALSE;
	if( button( R( r.x + r.w - 820.0f, by, 380.0f, 52.0f ), "NEXT: TRAIN YOUR VOICE", BTN_PRIMARY, ready, 20 ) )
		save = train = TRUE;
	if( button( R( r.x + r.w - 420.0f, by, 200.0f, 52.0f ), "SAVE", BTN_NORMAL, ready ) )
		save = TRUE;
	if( button( R( r.x + r.w - 200.0f, by, 170.0f, 52.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
	{
		stopTyping();
		s_m.modal = MODAL_NONE;
		return;
	}
	if( save )
	{
		if( VoiceControls_wordTaken( word, s_m.wordDraft.id ) )
		{
			UnicodeString err = U( "\"" );
			err.concat( U( word ) );
			err.concat( U( "\" already does something else: pick another word." ) );
			s_m.wordError = err;
			return;
		}
		if( s_m.wordDraft.words.empty() )
			s_m.wordDraft.words.push_back( word );
		else
			s_m.wordDraft.words[ 0 ] = word;
		VoiceSettings& s = VoiceControls_settings();
		VoiceBinding *existing = VoiceControls_binding( s_m.wordDraft.id );
		if( existing )
			*existing = s_m.wordDraft;
		else
			s.bindings.push_back( s_m.wordDraft );
		VoiceControls_save();
		stopTyping();
		s_m.modal = MODAL_NONE;
		if( train )
		{
			UnicodeString title = U( "\"" );
			title.concat( U( word ) );
			title.concat( U( "\"" ) );
			openTrain( s_m.wordDraft.id, title, s_m.wordDraft.words );
		}
		else
			toast( U( "Saved." ) );
	}
}

//-------------------------------------------------------------------------------------------------
// A command's words
//-------------------------------------------------------------------------------------------------
static void openPhrases( Int command, const AsciiString& bindingId )
{
	s_m.phrasesCommand = command;
	s_m.phrasesBinding = bindingId;
	const VoiceSettings& s = VoiceControls_settings();
	s_m.phrasesDraft = command >= 0 ? s.words[ command ] : std::vector<AsciiString>();
	startTyping( UnicodeString::TheEmptyString, 30 );
	s_m.wordError.clear();
	s_m.modal = MODAL_PHRASES;
}

static void modalPhrases( void )
{
	const VRect r = R( 460.0f, 180.0f, 1000.0f, 720.0f );
	UnicodeString title = U( "WORDS FOR  " );
	title.concat( VoiceControls_commandTitle( s_m.phrasesCommand ) );
	fill( R( 0.0f, 0.0f, 1920.0f, 1080.0f ), GameMakeColor( 0, 0, 0, 120 ) );
	fill( r, GameMakeColor( 14, 18, 26, 246 ) );
	frame( r, 2.0f, COL_LINE );
	text( title, r.x + 30.0f, r.y + 22.0f, 30, TRUE, COL_TEXT );
	Real y = r.y + 84.0f;
	text( "Any of these sets it off.  The first is the one the training asks for.", r.x + 30.0f, y, 18, FALSE, COL_DIM );
	y += 40.0f;
	for( size_t i = 0; i < s_m.phrasesDraft.size() && y < r.y + r.h - 220.0f; i++ )
	{
		text( U( s_m.phrasesDraft[ i ] ), r.x + 40.0f, y + 6.0f, 22, FALSE, COL_TEXT );
		if( s_m.phrasesDraft.size() > 1 && button( R( r.x + r.w - 90.0f, y, 50.0f, 36.0f ), "x", BTN_QUIET, TRUE, 16 ) )
		{
			s_m.phrasesDraft.erase( s_m.phrasesDraft.begin() + i );
			break;
		}
		y += 44.0f;
	}
	const Real ay = r.y + r.h - 190.0f;
	text( "ADD A WORD", r.x + 30.0f, ay - 30.0f, 18, TRUE, COL_DIM );
	const Bool enter = typedLine( R( r.x + 30.0f, ay, 640.0f, 52.0f ) );
	if( button( R( r.x + 690.0f, ay, 140.0f, 52.0f ), "ADD", BTN_NORMAL ) || enter )
	{
		const AsciiString word = VoiceControls_cleanWord( typedAscii() );
		if( word.isNotEmpty() )
		{
			if( VoiceControls_wordTaken( word, AsciiString( VoiceControls_commandName( s_m.phrasesCommand ) ) ) ||
					std::find( s_m.phrasesDraft.begin(), s_m.phrasesDraft.end(), word ) != s_m.phrasesDraft.end() )
				s_m.wordError = U( "That word is taken already." );
			else
			{
				s_m.phrasesDraft.push_back( word );
				s_m.typed.clear();
				s_m.wordError.clear();
			}
		}
	}
	if( !s_m.wordError.isEmpty() )
		text( s_m.wordError, r.x + 30.0f, ay + 58.0f, 17, FALSE, COL_BAD );
	const Real by = r.y + r.h - 76.0f;
	if( button( R( r.x + r.w - 400.0f, by, 170.0f, 50.0f ), "SAVE", BTN_PRIMARY, !s_m.phrasesDraft.empty() ) )
	{
		VoiceControls_settings().words[ s_m.phrasesCommand ] = s_m.phrasesDraft;
		VoiceControls_save();
		stopTyping();
		toast( U( "Words saved." ) );
		s_m.modal = MODAL_NONE;
	}
	if( button( R( r.x + r.w - 210.0f, by, 170.0f, 50.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
	{
		stopTyping();
		s_m.modal = MODAL_NONE;
	}
}

//-------------------------------------------------------------------------------------------------
// Profiles, and the small questions
//-------------------------------------------------------------------------------------------------
static void modalSaveProfile( void )
{
	const VRect r = R( 560.0f, 330.0f, 800.0f, 380.0f );
	modalFrame( r, "SAVE PROFILE AS" );
	text( "What should these voice settings be called?  Your player name, say.", r.x + 30.0f, r.y + 80.0f, 19, FALSE, COL_DIM );
	const Bool enter = typedLine( R( r.x + 30.0f, r.y + 130.0f, r.w - 60.0f, 56.0f ) );
	const AsciiString name = typedAscii();
	const Bool ok = name.isNotEmpty() && name.compareNoCase( "Default" ) != 0;
	if( name.compareNoCase( "Default" ) == 0 )
		text( "Default is the game's own: pick another name.", r.x + 30.0f, r.y + 196.0f, 17, FALSE, COL_BAD );
	const Real by = r.y + r.h - 76.0f;
	if( ( button( R( r.x + r.w - 400.0f, by, 170.0f, 50.0f ), "SAVE", BTN_PRIMARY, ok ) || ( enter && ok ) ) )
	{
		if( VoiceControls_saveProfile( name ) )
		{
			UnicodeString t = U( "Saved as " );
			t.concat( U( VoiceControls_profileName() ) );
			toast( t );
		}
		else
			toast( U( "That name could not be saved." ) );
		stopTyping();
		s_m.modal = MODAL_NONE;
	}
	if( button( R( r.x + r.w - 210.0f, by, 170.0f, 50.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
	{
		stopTyping();
		s_m.modal = MODAL_NONE;
	}
}

static void modalLoadProfile( void )
{
	const VRect r = R( 610.0f, 200.0f, 700.0f, 680.0f );
	modalFrame( r, "LOAD PROFILE" );
	Real y = r.y + 84.0f;
	for( size_t i = 0; i < s_m.profiles.size() && y < r.y + r.h - 150.0f; i++ )
	{
		const Bool current = s_m.profiles[ i ] == VoiceControls_profileName();
		UnicodeString label = U( s_m.profiles[ i ] );
		if( s_m.profiles[ i ] == "Default" )
			label.concat( U( "   (the game's own)" ) );
		if( button( R( r.x + 30.0f, y, r.w - 60.0f, 54.0f ), label, current ? BTN_PRIMARY : BTN_NORMAL, TRUE, 21 ) )
		{
			VoiceControls_loadProfile( s_m.profiles[ i ] );
			UnicodeString t = U( "Loaded " );
			t.concat( U( s_m.profiles[ i ] ) );
			toast( t );
			s_m.modal = MODAL_NONE;
			return;
		}
		y += 64.0f;
	}
	if( button( R( r.x + r.w - 210.0f, r.y + r.h - 76.0f, 170.0f, 50.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
		s_m.modal = MODAL_NONE;
}

static void modalQuestion( const char *title, const char *question, const char *yes, Int yesStyle, Bool *answer, Real height = 320.0f )
{
	*answer = FALSE;
	const VRect r = R( 560.0f, 520.0f - height * 0.5f, 800.0f, height );
	modalFrame( r, title );
	text( question, r.x + 30.0f, r.y + 84.0f, 20, FALSE, COL_TEXT, 0, r.w - 60.0f );
	const Real by = r.y + r.h - 76.0f;
	if( button( R( r.x + r.w - 420.0f, by, 190.0f, 50.0f ), yes, yesStyle ) )
	{
		*answer = TRUE;
		s_m.modal = MODAL_NONE;
	}
	if( button( R( r.x + r.w - 210.0f, by, 170.0f, 50.0f ), "CANCEL" ) || keyWent( KEY_ESC ) )
		s_m.modal = MODAL_NONE;
}

//=================================================================================================
// The window
//=================================================================================================
static WindowLayout *s_layout = NULL;
static GameWindow *s_parent = NULL;
static Bool s_testMode = FALSE;		///< opened by a test over a replay, not pushed by the shell
static Bool voiceMenuTest( void ) { return s_testMode; }

static void layoutPage( void )
{
	const Real W = (Real)TheDisplay->getWidth(), H = (Real)TheDisplay->getHeight();
	Real areaW = min( W, H * 16.0f / 9.0f );
	Real areaH = areaW * 9.0f / 16.0f;
	if( areaH > H )
	{
		areaH = H;
		areaW = H * 16.0f / 9.0f;
	}
	s_k = areaW / 1920.0f;
	s_ox = ( W - areaW ) * 0.5f;
	s_oy = ( H - areaH ) * 0.5f;
}

/// the whole screen, drawn and answered a frame at a time
static void VoiceControlsMenuDraw( GameWindow *window, WinInstanceData *instData )
{
	if( TheDisplay == NULL )
		return;
	s_frame++;
	layoutPage();
	VoiceControls_buildCatalogue();

	// this frame's input
	const MouseIO *mouse = TheMouse ? TheMouse->getMouseStatus() : NULL;
	if( mouse )
	{
		s_mx = ( (Real)mouse->pos.x - s_ox ) / s_k;
		s_my = ( (Real)mouse->pos.y - s_oy ) / s_k;
	}
	s_press = s_release = s_rpress = FALSE;
	s_pressTaken = s_rpressTaken = FALSE;
	s_wheel = 0;
	s_keys.clear();
	for( size_t e = 0; e < s_events.size(); e++ )
	{
		const UIEvent& ev = s_events[ e ];
		switch( ev.type )
		{
			case EV_LDOWN:
				if( !s_press )
				{
					s_press = TRUE;
					s_pressX = ( (Real)ev.x - s_ox ) / s_k;
					s_pressY = ( (Real)ev.y - s_oy ) / s_k;
				}
				s_leftHeld = TRUE;
				break;
			case EV_LUP:			s_release = TRUE; s_leftHeld = FALSE; break;
			case EV_RDOWN:		s_rpress = TRUE; break;
			case EV_WHEEL:		s_wheel += ev.value; break;
			case EV_KEY:			s_keys.push_back( ev.value ); break;
			case EV_CHAR:			s_chars.push_back( (WideChar)ev.value ); break;
		}
	}
	s_events.clear();
	if( mouse && mouse->leftState == MBS_Up && !s_press )
		s_leftHeld = FALSE;

	// a dark veil over the shell map, and the page
	const Real W = (Real)TheDisplay->getWidth(), H = (Real)TheDisplay->getHeight();
	TheDisplay->drawFillRect( 0, 0, (Int)W, (Int)H, GameMakeColor( 0, 0, 0, 96 ) );
	fill( R( 20.0f, 16.0f, 1880.0f, 1048.0f ), COL_PANEL );
	frame( R( 20.0f, 16.0f, 1880.0f, 1048.0f ), 1.0f, COL_LINE );

	s_active = s_m.modal == MODAL_NONE;
	topBar();
	switch( s_m.page )
	{
		case PAGE_FACTIONS:	pageFactions(); break;
		case PAGE_FACTION:	pageFaction(); break;
		case PAGE_FAMILY:		pageFamily(); break;
	}
	s_active = TRUE;
	switch( s_m.modal )
	{
		case MODAL_TRAIN:					modalTrain(); break;
		case MODAL_SEATS:					modalSeats(); break;
		case MODAL_CAPTURE:				modalCapture(); break;
		case MODAL_WORD:					modalWord(); break;
		case MODAL_PHRASES:				modalPhrases(); break;
		case MODAL_SAVE_PROFILE:	modalSaveProfile(); break;
		case MODAL_LOAD_PROFILE:	modalLoadProfile(); break;
		case MODAL_RESET:
		{
			Bool yes = FALSE;
			modalQuestion( "RESET TO DEFAULT", "Go back to the Default voice settings?  The profiles you saved are kept, and so is the "
										 "training of your voice.", "RESET", BTN_DANGER, &yes );
			if( yes )
			{
				VoiceControls_resetToDefault();
				toast( U( "Back to Default." ) );
			}
			break;
		}
		case MODAL_DELETE_WORD:
		{
			Bool yes = FALSE;
			modalQuestion( "DELETE", "Delete this word of yours?", "DELETE", BTN_DANGER, &yes );
			if( yes )
			{
				VoiceSettings& s = VoiceControls_settings();
				for( size_t b = 0; b < s.bindings.size(); b++ )
					if( s.bindings[ b ].id == s_m.deleteWord )
					{
						s.bindings.erase( s.bindings.begin() + b );
						break;
					}
				VoiceControls_save();
				toast( U( "Deleted." ) );
			}
			break;
		}
		case MODAL_SWITCH_ON:
		{
			// (G467) what it means for the player, before anything listens.  Keep it true to VoiceHelper\VoiceCommands-v*.ps1.
			Bool yes = FALSE;
			modalQuestion( "SWITCH ON VOICE CONTROLS", "A small helper then starts with the game: a script in the game's folder VoiceHelper.  "
										 "It listens to your microphone while you hold SPACE in the game, and Windows' own speech recognition works out "
										 "the words on this PC.  Nothing you say is sent anywhere.\n\n"
										 "On your disk it keeps a list of the words it heard and, only when you train a word on this screen, the "
										 "recordings of that training (folder VoiceTraining).\n\n"
										 "You can switch it off here at any time.", "SWITCH ON", BTN_PRIMARY, &yes, 460.0f );
			if( yes )
				toast( U( VoiceControls_switch( TRUE ) ? "Voice controls are on.  The helper needs a few seconds to start."
																							 : "Voice controls are on until you close the game: Options.ini could not be written." ) );
			break;
		}
	}
	if( s_m.modal == MODAL_NONE && s_m.typing )
		stopTyping();
	// the IME hands the typed characters to this window only while a line is being typed
	if( TheIMEManager )
	{
		if( s_m.typing && !TheIMEManager->isAttachedTo( s_parent ) )
			TheIMEManager->attach( s_parent );
		else if( !s_m.typing && TheIMEManager->isAttachedTo( s_parent ) )
			TheIMEManager->attach( NULL );
	}
	if( !s_m.typing )
		s_chars.clear();

	if( !s_m.toast.isEmpty() && Clock_Milliseconds() < s_m.toastUntil )
	{
		const Real w = textWidth( s_m.toast, 21, TRUE ) + 60.0f;
		const VRect t = R( 960.0f - w * 0.5f, 1000.0f, w, 50.0f );
		fill( t, GameMakeColor( 24, 60, 34, 240 ) );
		frame( t, 1.0f, COL_GOOD );
		text( s_m.toast, 960.0f, 1012.0f, 21, TRUE, COL_TEXT, 1 );
	}
	if( s_frame % 120 == 0 )
		forgetTexts( FALSE );
}

static void resetState( void )
{
	s_m.page = PAGE_FACTIONS;
	s_m.faction = VOICE_USA;
	s_m.tab = TAB_UNITS;
	for( Int t = 0; t < TAB_COUNT; t++ )
		s_m.scroll[ t ] = 0.0f;
	s_m.family.clear();
	s_m.flyT = 1.0f;
	s_m.modal = MODAL_NONE;
	s_m.typing = FALSE;
	s_m.dragging = FALSE;
	s_m.wantPop = FALSE;
	s_m.toast.clear();
	s_m.toastUntil = 0;
	s_events.clear();
	s_chars.clear();
}

void VoiceControlsMenuInit( WindowLayout *layout, void *userData )
{
	s_layout = layout;
	s_parent = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( AsciiString( "VoiceControlsMenu.wnd:VoiceControlsParent" ) ) );
	if( s_parent )
		s_parent->winSetDrawFunc( VoiceControlsMenuDraw );
	resetState();
	VoiceControls_buildCatalogue();
	VoiceControls_settings();
	s_lastStatusRead = 0;
	// the game started the helper; one that has gone since (closed, or a crash) is started again here
	if( !s_testMode && VoiceControls_switchedOn() )		// (G467) only for a player who has switched it on
		VoiceControls_startHelper();
	layout->hide( FALSE );
	if( s_parent )
		TheWindowManager->winSetFocus( s_parent );
}

void VoiceControlsMenuUpdate( WindowLayout *layout, void *userData )
{
	if( s_parent )
		TheWindowManager->winSetFocus( s_parent );
	if( s_m.wantPop && TheShell )
	{
		s_m.wantPop = FALSE;
		TheShell->pop();
	}
}

void VoiceControlsMenuShutdown( WindowLayout *layout, void *userData )
{
	if( s_m.modal == MODAL_TRAIN )
		closeTrain();
	if( TheIMEManager && TheIMEManager->isAttachedTo( s_parent ) )
		TheIMEManager->attach( NULL );
	forgetTexts( TRUE );
	s_images.clear();
	layout->hide( TRUE );
	if( TheShell && !s_testMode )
		TheShell->shutdownComplete( layout );
	s_parent = NULL;
	s_layout = NULL;
}

WindowMsgHandledType VoiceControlsMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	UIEvent ev;
	ev.x = (Int)LOLONGTOSHORT( mData1 );
	ev.y = (Int)HILONGTOSHORT( mData1 );
	ev.value = 0;
	switch( msg )
	{
		case GWM_LEFT_DOWN:
		case GWM_LEFT_DOUBLE_CLICK:
			ev.type = EV_LDOWN;
			s_events.push_back( ev );
			return MSG_HANDLED;
		case GWM_LEFT_UP:
			ev.type = EV_LUP;
			s_events.push_back( ev );
			return MSG_HANDLED;
		case GWM_RIGHT_DOWN:
			ev.type = EV_RDOWN;
			s_events.push_back( ev );
			return MSG_HANDLED;
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			ev.type = EV_WHEEL;
			ev.value = msg == GWM_WHEEL_UP ? 1 : -1;
			s_events.push_back( ev );
			return MSG_HANDLED;
		case GWM_CHAR:
		{
			const UnsignedByte key = (UnsignedByte)mData1;
			const UnsignedInt state = (UnsignedInt)mData2;
			// the space bar is the helper's: it never types, and never presses anything here
			if( key == KEY_SPACE )
				return MSG_HANDLED;
			if( BitTest( state, KEY_STATE_DOWN ) )
			{
				ev.type = EV_KEY;
				ev.value = key;
				s_events.push_back( ev );
			}
			return MSG_HANDLED;
		}
		case GWM_IME_CHAR:
		{
			const WideChar c = (WideChar)mData1;
			if( s_m.typing && c >= 32 )
			{
				ev.type = EV_CHAR;
				ev.value = (Int)c;
				s_events.push_back( ev );
			}
			return MSG_HANDLED;
		}
	}
	return MSG_IGNORED;
}

WindowMsgHandledType VoiceControlsMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{
		case GWM_CREATE:
		case GWM_DESTROY:
			return MSG_HANDLED;
		case GWM_INPUT_FOCUS:
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;
			return MSG_HANDLED;
	}
	return MSG_IGNORED;
}

//=================================================================================================
// Test pictures (the replay autotest's "40:S", InGameUI.cpp of the test build): the screen opened
// over the replay in a given state, for a screenshot.  Nothing of the match is touched.
//=================================================================================================
static const VoiceFamily *findFamilyLike( Int faction, const char *part )
{
	const std::vector<VoiceFamily>& all = VoiceControls_families();
	for( size_t i = 0; i < all.size(); i++ )
		if( all[ i ].faction == faction && strstr( all[ i ].key.str(), part ) )
			return &all[ i ];
	return NULL;
}

void VoiceControlsMenu_testScene( Int scene )
{
	if( s_layout == NULL && TheWindowManager )
	{
		s_testMode = TRUE;
		WindowLayout *layout = TheWindowManager->winCreateLayout( AsciiString( "Menus/VoiceControlsMenu.wnd" ) );
		if( layout == NULL )
			return;
		layout->runInit();
		layout->bringForward();
	}
	if( s_layout == NULL )
		return;
	resetState();
	s_testFakeHelper = TRUE;
	s_helper.alive = TRUE;
	s_helper.version = 2;
	s_helper.state = "ready";
	s_m.flyT = 1.0f;
	const VoiceFamily *chinook = findFamilyLike( VOICE_USA, "VehicleChinook" );
	const VoiceFamily *ranger = findFamilyLike( VOICE_USA, "InfantryRanger" );
	const VoiceFamily *barracks = findFamilyLike( VOICE_USA, "Barracks" );
	const VoiceFamily *aurora = findFamilyLike( VOICE_USA, "JetAurora" );
	switch( scene )
	{
		case 1:	break;
		case 2:	s_m.page = PAGE_FACTION; s_m.faction = VOICE_USA; s_m.tab = TAB_UNITS; break;
		case 3:	s_m.page = PAGE_FACTION; s_m.faction = VOICE_USA; s_m.tab = TAB_BUILDINGS; break;
		case 4:	s_m.page = PAGE_FACTION; s_m.faction = VOICE_USA; s_m.tab = TAB_WORDS; break;
		case 5:	if( chinook ) goFamily( chinook, R( 0, 0, CARD_W, CARD_H ) ); s_m.flyT = 1.0f; break;
		case 6:	if( ranger ) goFamily( ranger, R( 0, 0, CARD_W, CARD_H ) ); s_m.flyT = 1.0f; break;
		case 7:	if( chinook ) { goFamily( chinook, R( 0, 0, CARD_W, CARD_H ) ); s_m.flyT = 1.0f; openSeats( chinook ); } break;
		case 8:	openCapture(); break;
		case 9:
		{
			if( ranger )
			{
				goFamily( ranger, R( 0, 0, CARD_W, CARD_H ) );
				s_m.flyT = 1.0f;
			}
			std::vector<AsciiString> words = VoiceControls_settings().words[ VOICE_CMD_MOUNT ];
			openTrain( AsciiString( "mount" ), VoiceControls_commandTitle( VOICE_CMD_MOUNT ), words );
			TrainTake take;
			for( Int i = 0; i < 46; i++ )
			{
				const Real t = (Real)i / 45.0f;
				const Real env = t < 0.15f ? t / 0.15f : ( t > 0.8f ? ( 1.0f - t ) / 0.2f : 1.0f );
				take.levels.push_back( (Int)( 12.0f + 70.0f * env * ( 0.6f + 0.4f * sin( (Real)i * 1.7f ) ) ) );
			}
			take.heard = "mount";
			take.command = "mount";
			take.sure = 0.41f;
			take.target = 0.58f;
			take.fires = FALSE;
			take.dictation.push_back( AsciiString( "mouth" ) );
			take.dictation.push_back( AsciiString( "mount" ) );
			take.dictation.push_back( AsciiString( "amount" ) );
			s_m.train.kept.push_back( take );
			s_m.train.pending = take;
			s_m.train.hasPending = TRUE;
			s_m.train.seenTake = s_helper.take;
			if( s_m.train.earlierCount == 0 )
				s_m.train.earlierCount = 4;		// the picture shows takes kept in an earlier training too
			break;
		}
		case 10:
			openWord( AsciiString::TheEmptyString, barracks, VOICE_USA );
			if( barracks )
				for( size_t a = 0; a < barracks->abilities.size(); a++ )
					if( strstr( barracks->abilities[ a ].key.str(), "Pathfinder" ) )
					{
						VoiceAction act;
						act.family = barracks->key;
						act.ability = barracks->abilities[ a ].key;
						act.count = 1;
						s_m.wordDraft.actions.push_back( act );
					}
			s_m.typed = U( "sniper" );
			break;
		case 11: s_m.page = PAGE_FACTION; s_m.faction = VOICE_CHINA; s_m.tab = TAB_UNITS; break;
		case 12: s_m.page = PAGE_FACTION; s_m.faction = VOICE_GLA; s_m.tab = TAB_UNITS; break;
		case 13: if( aurora ) goFamily( aurora, R( 0, 0, CARD_W, CARD_H ) ); s_m.flyT = 1.0f; break;
		case 14: if( barracks ) goFamily( barracks, R( 0, 0, CARD_W, CARD_H ) ); s_m.flyT = 1.0f; break;
		case 15: s_m.page = PAGE_FACTION; s_m.faction = VOICE_GLA; s_m.tab = TAB_BUILDINGS; break;
		case 16:
		{
			const VoiceFamily *raptor = findFamilyLike( VOICE_USA, "JetRaptor" );
			if( raptor )
				goFamily( raptor, R( 0, 0, CARD_W, CARD_H ) );
			s_m.flyT = 1.0f;
			break;
		}
		case 17:
		{
			// the training window just after SAVE (nothing is written: the line is the one a save shows)
			if( ranger )
			{
				goFamily( ranger, R( 0, 0, CARD_W, CARD_H ) );
				s_m.flyT = 1.0f;
			}
			std::vector<AsciiString> words = VoiceControls_settings().words[ VOICE_CMD_MOUNT ];
			openTrain( AsciiString( "mount" ), VoiceControls_commandTitle( VOICE_CMD_MOUNT ), words );
			s_m.train.earlierCount = max( s_m.train.earlierCount, 4 ) + 2;
			s_m.train.saved = TRUE;
			char line[ 320 ];
			snprintf( line, sizeof( line ), "Saved: %d recordings of it in all.  It also hears %d way(s) you say it, and fires at %.0f%% sure.  "
								"It works right away, no restart needed: hold SPACE and say it to try it.", s_m.train.earlierCount, 5, 36.0f );
			s_m.train.result = U( line );
			s_m.train.seenTake = s_helper.take;
			break;
		}
	}
	DEBUG_LOG(( "VOICE CONTROLS TEST: scene %d\n", scene ));
}
