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

// LanSearch.cpp /////////////////////////////////////////////////////////////
/* (G550) The network lobby finds the network the other PCs are in; what and why stands in LanSearch.h, the rule of the choice too.

	 The hello, 24 bytes, high byte first, to the broadcast address of each of this PC's networks, on a port of its own:
		 0  'Z','C','L','S'
		 4  version (1)
		 5  HELLO_WITH_OTHERS | HELLO_CHOSEN: with either of them he does not move
		 6  the adapter's LanAdapterKind
		 8  the program's checksum: another program's PC cannot be played with, so its hellos do not count
		12  the sender's number, the same on all of his adapters
		16  this adapter's address
		20  the address his lobby sits on */

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#if defined(_WIN32)
// in front of udp.h, which brings the old winsock.h: the adapters' structures are declared only behind this one
#include <winsock2.h>
#include <ws2ipdef.h>
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <unistd.h>
#endif

#include "Lib/Clock.h"
#include "Common/GlobalData.h"
#include "GameClient/GameText.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LanSearch.h"

#include <vector>

extern Bool LANbuttonPushed;
extern Bool LANSocketErrorDetected;

static const UnsignedShort LOBBY_PORT = 8086;			// LANAPI.cpp's
static const UnsignedShort SEARCH_PORT = 8087;		// between the lobby's and the match's
static const UnsignedInt HELLO_MAGIC = 0x5A434C53;	// "ZCLS"

enum
{
	HELLO_VERSION = 1,
	HELLO_BYTES = 24,
	HELLO_WITH_OTHERS = 1,
	HELLO_CHOSEN = 2,

	LISTEN_MS = 100,
	CALL_MS = 1000,
	ADAPTERS_MS = 5000,				// a cable is plugged in, a VPN goes up, while the lobby is open
	FORGET_MS = 10000,				// ten hellos missed: he is gone
	NOT_THERE_MS = 30000,			// how long an address is left alone that the system would not give us
	SAME_ANSWERS = 2,					// hellos in a row that speak for the same address, so that both sides have heard everything
	READS_AT_ONCE = 64,
	MAX_ADAPTERS = 16,
	MAX_HEARD = 64,
	MAX_OTHER_VERSIONS = 8
};

static UDP *s_socket = NULL;
static UnsignedInt s_me = 0;									// our number in the hellos
static LanAdapter s_adapters[ MAX_ADAPTERS ];
static Int s_numAdapters = 0;
static LanHello s_heard[ MAX_HEARD ];
static Int s_numHeard = 0;
static UnsignedInt s_listenedAt = 0, s_calledAt = 0, s_adaptersAt = 0;
static UnsignedInt s_wanted = 0;							// the address the last hellos spoke for
static Int s_answers = 0;											// how many times in a row
static UnsignedInt s_movedTo = 0;							// where the search put the lobby last; the next lobby opens there
static UnsignedInt s_notThere = 0, s_notThereAt = 0;
static UnsignedInt s_told = 0;								// the address the player was told to choose
static UnsignedInt s_otherVersions[ MAX_OTHER_VERSIONS ];		// PCs with another version of the game, each once in the log
static Int s_numOtherVersions = 0;
static Bool s_fromCommandLine = FALSE;

static void put32( unsigned char *p, UnsignedInt v ) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
static UnsignedInt get32( const unsigned char *p ) { return ((UnsignedInt)p[0] << 24) | ((UnsignedInt)p[1] << 16) | ((UnsignedInt)p[2] << 8) | p[3]; }

static AsciiString dotted( UnsignedInt ip )
{
	AsciiString text;
	text.format( "%d.%d.%d.%d", ip >> 24, (ip >> 16) & 0xff, (ip >> 8) & 0xff, ip & 0xff );
	return text;
}

static const char *kindName( LanAdapterKind kind )
{
	return kind == LAN_CABLE ? "cable" : kind == LAN_WIRELESS ? "wireless" : "virtual";
}

/// This PC's IPv4 addresses on the adapters that are up, without the loopback; how many, or -1 when the system does not say
static Int readAdapters( LanAdapter *list, Int room )
{
	Int count = 0;
#if defined(_WIN32)
	ULONG bytes = 16 * 1024;
	std::vector<ULONGLONG> block;		// eight-byte places, as the structures in it want them
	ULONG result = ERROR_BUFFER_OVERFLOW;
	for (Int tries = 0; tries < 3 && result == ERROR_BUFFER_OVERFLOW; ++tries)
	{
		block.resize( bytes / sizeof( ULONGLONG ) + 1 );
		bytes = (ULONG)( block.size() * sizeof( ULONGLONG ) );
		result = GetAdaptersAddresses( AF_INET,
			GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS,
			NULL, (IP_ADAPTER_ADDRESSES *)&block[0], &bytes );
	}
	if (result == ERROR_NO_DATA)
		return 0;
	if (result != NO_ERROR)
		return -1;
	for (const IP_ADAPTER_ADDRESSES *a = (const IP_ADAPTER_ADDRESSES *)&block[0]; a != NULL; a = a->Next)
	{
		if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK)
			continue;

		LanAdapterKind kind = LAN_CABLE;
		if (a->IfType == IF_TYPE_IEEE80211)		// also the one Windows makes for its own hotspot
			kind = LAN_WIRELESS;
		else if (a->IfType != IF_TYPE_ETHERNET_CSMACD)
			kind = LAN_VIRTUAL;
		else
		{
			// Hyper-V, VirtualBox and most VPNs call theirs an Ethernet card; the system knows that there is none behind it
			MIB_IF_ROW2 row;
			memset( &row, 0, sizeof( row ) );
			row.InterfaceLuid = a->Luid;
			if (GetIfEntry2( &row ) == NO_ERROR && !row.InterfaceAndOperStatusFlags.HardwareInterface)
				kind = LAN_VIRTUAL;
		}

		Bool gateway = FALSE;
		for (const IP_ADAPTER_GATEWAY_ADDRESS *g = a->FirstGatewayAddress; g != NULL; g = g->Next)
		{
			if (g->Address.lpSockaddr != NULL && g->Address.lpSockaddr->sa_family == AF_INET)
				gateway = TRUE;
		}

		for (const IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u != NULL && count < room; u = u->Next)
		{
			if (u->Address.lpSockaddr == NULL || u->Address.lpSockaddr->sa_family != AF_INET)
				continue;
			if (u->DadState != IpDadStatePreferred && u->DadState != IpDadStateDeprecated)
				continue;		// not ours yet, or another PC has it
			const UnsignedInt prefix = u->OnLinkPrefixLength > 32 ? 32 : u->OnLinkPrefixLength;
			LanAdapter &next = list[ count++ ];
			next.ip = ntohl( ((const struct sockaddr_in *)u->Address.lpSockaddr)->sin_addr.s_addr );
			next.mask = prefix == 0 ? 0 : 0xffffffffu << (32 - prefix);
			next.metric = a->Ipv4Metric;
			next.kind = kind;
			next.gateway = gateway;
		}
	}
#else
	struct ifaddrs *interfaces = NULL;
	if (getifaddrs( &interfaces ) != 0)
		return -1;
	for (const struct ifaddrs *i = interfaces; i != NULL && count < room; i = i->ifa_next)
	{
		if (i->ifa_addr == NULL || i->ifa_netmask == NULL || i->ifa_addr->sa_family != AF_INET
				|| !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK))
			continue;
		static const char *const NOT_REAL[] = { "tun", "tap", "utun", "wg", "zt", "veth", "virbr", "docker", "br-", "vmnet", "vboxnet" };
		LanAdapterKind kind = strncmp( i->ifa_name, "wl", 2 ) == 0 ? LAN_WIRELESS : LAN_CABLE;
		for (size_t n = 0; n < sizeof( NOT_REAL ) / sizeof( NOT_REAL[0] ); ++n)
		{
			if (strncmp( i->ifa_name, NOT_REAL[ n ], strlen( NOT_REAL[ n ] ) ) == 0)
				kind = LAN_VIRTUAL;
		}
		LanAdapter &next = list[ count ];
		next.ip = ntohl( ((const struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr );
		next.mask = ntohl( ((const struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr );
		next.metric = count;		// the system's order is all there is here
		next.kind = kind;
		next.gateway = FALSE;
		++count;
	}
	freeifaddrs( interfaces );
#endif
	return count;
}

/// Reads the adapters again; a system that does not say leaves the list as it was
static void refreshAdapters( void )
{
	LanAdapter fresh[ MAX_ADAPTERS ];
	const Int count = readAdapters( fresh, MAX_ADAPTERS );
	s_adaptersAt = Clock_Milliseconds();
	if (count < 0)
		return;
	Bool same = count == s_numAdapters;
	for (Int i = 0; i < count; ++i)
	{
		same = same && fresh[ i ].ip == s_adapters[ i ].ip && fresh[ i ].mask == s_adapters[ i ].mask;
		s_adapters[ i ] = fresh[ i ];
	}
	s_numAdapters = count;
	if (same)
		return;
	DEBUG_LOG(( "LAN SEARCH: this PC's addresses, %d of them:\n", count ));
	for (Int i = 0; i < count; ++i)
	{
		DEBUG_LOG(( "LAN SEARCH:   %s, mask %8.8X, %s%s, metric %d\n", dotted( s_adapters[ i ].ip ).str(), s_adapters[ i ].mask,
			kindName( s_adapters[ i ].kind ), s_adapters[ i ].gateway ? ", the way out of the house" : "", s_adapters[ i ].metric ));
	}
}

static Bool hasAddress( UnsignedInt ip )
{
	for (Int i = 0; i < s_numAdapters; ++i)
	{
		if (s_adapters[ i ].ip == ip)
			return TRUE;
	}
	return FALSE;
}

void LanSearch::addressFromCommandLine( void )
{
	s_fromCommandLine = TRUE;
}

UnsignedInt LanSearch::chosenAddress( void )
{
	const UnsignedInt ip = TheGlobalData->m_defaultIP;
	if (ip == 0 || s_fromCommandLine)
		return ip;
	/* Until G550 the options menu wrote the first address of its list, the numerically lowest, into Options.ini with every OK, whether the player
		 had touched the box or not.  So that one is no choice of his, and choosing it leaves the search to the game; any other one is his. */
	if (s_numAdapters == 0)
		refreshAdapters();
	UnsignedInt lowest = ip;
	for (Int i = 0; i < s_numAdapters; ++i)
	{
		if (s_adapters[ i ].ip < lowest)
			lowest = s_adapters[ i ].ip;
	}
	return ip == lowest ? 0 : ip;
}

UnsignedInt LanSearch::startAddress( void )
{
	refreshAdapters();
	return s_movedTo != 0 && hasAddress( s_movedTo ) ? s_movedTo : LanSearch_quietAddress( s_adapters, s_numAdapters );
}

void LanSearch::open( void )
{
	close();
	// the relay, and the tests that bring a route of their own, have no adapters to choose from
	if (TheLAN == NULL || TheTransportRoute != NULL || TheGlobalData->m_relayHost.isNotEmpty() || Transport::getRelayIP() != 0)
		return;
#if defined(_WIN32)
	WSADATA wsadata;
	if (WSAStartup( MAKEWORD( 2, 2 ), &wsadata ) != 0)
		return;
#endif
	s_socket = NEW UDP();
	if (s_socket->Bind( (UnsignedInt)INADDR_ANY, SEARCH_PORT ) != UDP::OK)
	{
		DEBUG_LOG(( "LAN SEARCH: port %d is taken (a second copy of the game?), so nobody is looked for\n", SEARCH_PORT ));
		close();
		return;
	}
	s_socket->AllowBroadcasts( TRUE );

	refreshAdapters();
	if (s_me == 0)
	{
#if defined(_WIN32)
		s_me = (UnsignedInt)GetCurrentProcessId();
#else
		s_me = (UnsignedInt)getpid();
#endif
		s_me = (s_me * 16777619u) ^ Clock_Milliseconds();
		for (Int i = 0; i < s_numAdapters; ++i)
			s_me = (s_me * 16777619u) ^ s_adapters[ i ].ip;
	}
	s_calledAt = Clock_Milliseconds() - CALL_MS;		// the first hello goes out at once
	s_listenedAt = s_calledAt;
	s_wanted = 0;
	s_answers = 0;
	s_told = 0;
	DEBUG_LOG(( "LAN SEARCH: open, the lobby sits on %s%s\n", dotted( TheLAN->GetLocalIP() ).str(),
		chosenAddress() == 0 ? "" : s_fromCommandLine ? ", as the command line says" : ", as chosen in the options" ));
}

void LanSearch::close( void )
{
	if (s_socket == NULL)
		return;
	delete s_socket;
	s_socket = NULL;
#if defined(_WIN32)
	WSACleanup();
#endif
	DEBUG_LOG(( "LAN SEARCH: closed\n" ));
}

void LanSearch::update( void )
{
	if (s_socket == NULL || TheLAN == NULL)
		return;
	const UnsignedInt now = Clock_Milliseconds();
	if (now - s_listenedAt < LISTEN_MS)
		return;
	s_listenedAt = now;
	listen( now );
	if (now - s_calledAt < CALL_MS)
		return;
	s_calledAt = now;

	if (now - s_adaptersAt >= ADAPTERS_MS)
		refreshAdapters();
	for (Int i = s_numHeard - 1; i >= 0; --i)
	{
		if (now - s_heard[ i ].heardAt <= FORGET_MS)
			continue;
		DEBUG_LOG(( "LAN SEARCH: %s is not heard any more\n", dotted( s_heard[ i ].ip ).str() ));
		s_heard[ i ] = s_heard[ --s_numHeard ];
	}
	call();
	think( now );
}

/// What came in since the last time
void LanSearch::listen( UnsignedInt now )
{
	unsigned char data[ 64 ];
	struct sockaddr_in from;
	for (Int reads = 0; reads < READS_AT_ONCE; ++reads)
	{
		const Int length = s_socket->Read( data, sizeof( data ), &from );
		if (length == 0)
			return;		// nothing waits
		if (length != HELLO_BYTES || get32( data ) != HELLO_MAGIC || data[ 4 ] != HELLO_VERSION || get32( data + 12 ) == s_me)
			continue;		// not a hello, or our own
		const UnsignedInt ip = ntohl( from.sin_addr.s_addr );
		if (get32( data + 16 ) != ip)
			continue;		// it left that PC by another adapter: this is not the address he can be met at
		if (get32( data + 8 ) != TheGlobalData->m_exeCRC)
		{
			Bool said = s_numOtherVersions == MAX_OTHER_VERSIONS;
			for (Int i = 0; i < s_numOtherVersions; ++i)
				said = said || s_otherVersions[ i ] == ip;
			if (!said)
			{
				s_otherVersions[ s_numOtherVersions++ ] = ip;
				DEBUG_LOG(( "LAN SEARCH: %s has another version of the game (%8.8X, ours is %8.8X)\n", dotted( ip ).str(), get32( data + 8 ),
					TheGlobalData->m_exeCRC ));
			}
			continue;
		}

		Int at = 0, oldest = 0;
		while (at < s_numHeard && s_heard[ at ].ip != ip)
		{
			if (now - s_heard[ at ].heardAt > now - s_heard[ oldest ].heardAt)
				oldest = at;
			++at;
		}
		const Bool isNew = at == s_numHeard;
		if (isNew && s_numHeard < MAX_HEARD)
			++s_numHeard;
		else if (isNew)
			at = oldest;
		LanHello &his = s_heard[ at ];
		const UnsignedInt lobbyIP = get32( data + 20 );
		const Bool stays = (data[ 5 ] & (HELLO_WITH_OTHERS | HELLO_CHOSEN)) != 0;
		if (isNew || his.lobbyIP != lobbyIP || his.stays != stays)
		{
			DEBUG_LOG(( "LAN SEARCH: %s is heard, his lobby sits on %s%s%s\n", dotted( ip ).str(), dotted( lobbyIP ).str(),
				(data[ 5 ] & HELLO_WITH_OTHERS) ? ", in a room with others" : "", (data[ 5 ] & HELLO_CHOSEN) ? ", chosen by hand" : "" ));
		}
		his.sender = get32( data + 12 );
		his.ip = ip;
		his.lobbyIP = lobbyIP;
		his.heardAt = now;
		his.kind = data[ 6 ] <= LAN_VIRTUAL ? (LanAdapterKind)data[ 6 ] : LAN_VIRTUAL;
		his.stays = stays;
	}
}

/// Our hello, into every network this PC is in
void LanSearch::call( void )
{
	unsigned char data[ HELLO_BYTES ];
	memset( data, 0, sizeof( data ) );
	put32( data, HELLO_MAGIC );
	data[ 4 ] = HELLO_VERSION;
	data[ 5 ] = (unsigned char)( (isWithOthers() ? HELLO_WITH_OTHERS : 0) | (chosenAddress() != 0 ? HELLO_CHOSEN : 0) );
	put32( data + 8, TheGlobalData->m_exeCRC );
	put32( data + 12, s_me );
	put32( data + 20, TheLAN->GetLocalIP() );
	for (Int i = 0; i < s_numAdapters; ++i)
	{
		if (!s_adapters[ i ].canCall())
			continue;
		data[ 6 ] = (unsigned char)s_adapters[ i ].kind;
		put32( data + 16, s_adapters[ i ].ip );
		s_socket->Write( data, HELLO_BYTES, s_adapters[ i ].broadcast(), SEARCH_PORT );
	}
}

/// Is the lobby in the right network?  When not: there, if it is free to go; a player who chose the address himself is only told.
void LanSearch::think( UnsignedInt now )
{
	const UnsignedInt sits = TheLAN->GetLocalIP();
	const Bool chosen = chosenAddress() != 0;
	if (chosen && s_fromCommandLine)
		return;
	UnsignedInt wanted;
	if (chosen)
		wanted = LanSearch_missed( s_adapters, s_numAdapters, s_heard, s_numHeard, sits );
	else
	{
		wanted = LanSearch_choose( s_adapters, s_numAdapters, s_heard, s_numHeard, sits );
		// nobody there: it stays where it is, as long as this PC still has that address
		if (wanted == 0 && !hasAddress( sits ))
			wanted = LanSearch_quietAddress( s_adapters, s_numAdapters );
	}
	if (wanted == 0 || wanted == sits)
	{
		s_answers = 0;
		return;
	}
	if (wanted != s_wanted)
		s_answers = 0;
	s_wanted = wanted;
	if (++s_answers < SAME_ANSWERS)
		return;

	if (chosen)
	{
		if (wanted == s_told)
			return;
		s_told = wanted;
		DEBUG_LOG(( "LAN SEARCH: somebody is heard in the network of %s, but %s was chosen in the options\n", dotted( wanted ).str(), dotted( sits ).str() ));
		Bool exists = FALSE;
		UnicodeString words = TheGameText->fetch( "LAN:SomebodyInAnotherNetwork", &exists );
		if (!exists)
			words = u"Another PC with this game is in the network of your address %ls, but you have chosen %ls. To meet it, choose %ls under Options > Network > LAN IP.";
		UnicodeString there, here, text;
		there.translate( dotted( wanted ) );
		here.translate( dotted( sits ) );
		text.format( words.str(), there.str(), here.str(), there.str() );
		TheLAN->OnChat( UnicodeString( u"SYSTEM" ), sits, text, LANAPI::LANCHAT_SYSTEM );
		return;
	}
	if (!mayMove() || (wanted == s_notThere && now - s_notThereAt < NOT_THERE_MS))
		return;
	if (!moveTo( wanted ))
	{
		s_notThere = wanted;
		s_notThereAt = now;
	}
	s_answers = 0;
}

/// Somebody else sits in our room, or we in his
Bool LanSearch::isWithOthers( void )
{
	const LANGameInfo *room = TheLAN->m_currentGame;
	for (Int i = 0; room != NULL && i < MAX_SLOTS; ++i)
	{
		const LANGameSlot *seat = room->getConstLANSlot( i );
		if (seat != NULL && seat->isHuman() && seat->getIP() != TheLAN->m_localIP)
			return TRUE;
	}
	return FALSE;
}

/// In the lobby, or alone in a room of our own; not while a screen changes, somebody is asked for his game, or the countdown runs
Bool LanSearch::mayMove( void )
{
	if (LANbuttonPushed || !TheLAN->m_isInLANMenu || TheLAN->m_pendingAction != LANAPI::ACT_NONE || TheLAN->m_gameStartTime != 0)
		return FALSE;
	LANGameInfo *room = TheLAN->m_currentGame;
	if (room == NULL)
		return TheLAN->m_inLobby;
	return TheLAN->AmIHost() && !room->isGameInProgress() && !room->getIsDirectConnect() && !isWithOthers();
}

/** Would the system give the lobby this address?  Asked with a socket of our own, as the lobby's (Transport::init) tries for a whole second when it
	* is refused, and as a VPN's split tunnel or a firewall may put it on another adapter. */
Bool LanSearch::canSitOn( UnsignedInt ip )
{
	UDP trial;
	if (trial.Bind( ip, LOBBY_PORT ) != UDP::OK)
		return FALSE;
	UnsignedInt boundIP = 0;
	UnsignedShort boundPort = 0;
	trial.getLocalAddr( boundIP, boundPort );
	return boundIP == ip;
}

/** The lobby, or the room with nobody else in it, goes to another address of this PC: what the options menu and a new lobby do, without leaving the
	* screen.  FALSE when it could not. */
Bool LanSearch::moveTo( UnsignedInt ip )
{
	LANAPI *lan = TheLAN;
	const UnsignedInt before = lan->m_localIP;
	if (!canSitOn( ip ))
	{
		DEBUG_LOG(( "LAN SEARCH: the lobby belongs on %s, but the system does not give it that address\n", dotted( ip ).str() ));
		return FALSE;
	}

	// goodbye on the old address, so that nobody there lists us any longer
	LANGameInfo *room = lan->m_currentGame;
	if (room != NULL)
	{
		LANMessage msg;
		lan->fillInLANMessage( &msg );
		msg.LANMessageType = LANMessage::MSG_REQUEST_GAME_LEAVE;
		WideCharNCpy( msg.GameToLeave.gameName, room->getName().str(), g_lanGameNameLength );
		msg.GameToLeave.gameName[ g_lanGameNameLength ] = 0;
		lan->sendMessage( &msg );
		lan->m_transport->update();		// at once: the socket goes next
	}
	else
		lan->RequestLobbyLeave( TRUE );

	const Bool there = lan->SetLocalIP( ip );
	if (!there && !lan->SetLocalIP( before ))
		LANSocketErrorDetected = TRUE;		// neither of them: the lobby says so and closes, as it does when it opens without a socket
	const UnsignedInt sits = lan->m_localIP;

	// whoever is listed was heard on the old address; our own room is in the list too, and stays
	while (lan->m_lobbyPlayers != NULL)
	{
		LANPlayer *player = lan->m_lobbyPlayers;
		lan->removePlayer( player );
		delete player;
	}
	for (LANGameInfo *game = lan->m_games; game != NULL; )
	{
		LANGameInfo *next = game->getNext();
		if (game != room)
		{
			lan->removeGame( game );
			delete game;
		}
		game = next;
	}
	lan->m_directConnectRemoteIP = 0;
	lan->OnGameList( lan->m_games );

	if (room != NULL)
	{
		// what a room knows of its host's address: his seat, the room's own copy, and its name, which begins with it (RequestGameCreate)
		room->setIP( 0, sits );
		room->setLocalIP( sits );
		UnicodeString name;
		name.format( u"%8.8X%8.8X", sits, room->getSeed() );
		while (name.getLength() > g_lanGameNameLength)
			name.removeLastChar();
		room->setName( name );
		lan->RequestGameOptions( GenerateGameOptionsString(), TRUE );
		lan->RequestGameAnnounce();
	}
	else
	{
		lan->RequestSetName( lan->m_name );
		lan->RequestLocations();
	}
	DEBUG_LOG(( "LAN SEARCH: the %s %s from %s to %s\n", room != NULL ? "room" : "lobby", there ? "moved" : "could not move",
		dotted( before ).str(), dotted( ip ).str() ));
	if (!there)
		return FALSE;

	s_movedTo = ip;
	Bool exists = FALSE;
	UnicodeString words = TheGameText->fetch( "LAN:YourAddressIsNow", &exists );
	if (!exists)
		words = u"Your PC's address in this network is now %ls.";
	UnicodeString address, text;
	address.translate( dotted( ip ) );
	text.format( words.str(), address.str() );
	lan->OnChat( UnicodeString( u"SYSTEM" ), ip, text, LANAPI::LANCHAT_SYSTEM );
	return TRUE;
}
