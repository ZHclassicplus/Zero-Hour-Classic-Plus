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

/* (G550) The network lobby's search for the other PCs (GameNetwork/LanSearch.h): the rule by itself, with made-up PCs and adapters.  A PC here does
	 what the game's does - a hello on each of its adapters, then the choice, then the move if it is free - and the wires are lists of names: two
	 adapters hear each other when they hang on the same wire.

	 By hand, from GeneralsMD/Code:
		 g++ -std=c++17 -I Tests -I Libraries/Include -I GameEngine/Include Tests/test_lan_search.cpp Tests/test_main.cpp -o /tmp/test_lan_search */

#include "test_harness.h"
#include "GameNetwork/LanSearch.h"

#include <string>
#include <vector>

#ifndef TRUE
#define TRUE true
#define FALSE false
#endif

static UnsignedInt IP( Int a, Int b, Int c, Int d )
{
	return ((UnsignedInt)a << 24) | ((UnsignedInt)b << 16) | ((UnsignedInt)c << 8) | (UnsignedInt)d;
}

static UnsignedInt MASK( Int prefix )
{
	return prefix == 0 ? 0 : 0xffffffffu << (32 - prefix);
}

static LanAdapter adapter( UnsignedInt ip, Int prefix, LanAdapterKind kind, Bool gateway = FALSE, UnsignedInt metric = 25 )
{
	LanAdapter a;
	a.ip = ip;
	a.mask = MASK( prefix );
	a.metric = metric;
	a.kind = kind;
	a.gateway = gateway;
	return a;
}

struct PC
{
	std::string name;
	std::vector< LanAdapter > adapters;
	std::vector< std::string > wires;
	std::vector< LanHello > heard;
	UnsignedInt sits;
	Bool stays;
	Int moves;

	PC( const char *itsName ) : name( itsName ), sits( 0 ), stays( FALSE ), moves( 0 ) {}
	PC &plug( const char *wire, const LanAdapter &a )
	{
		adapters.push_back( a );
		wires.push_back( wire );
		sits = LanSearch_quietAddress( &adapters[0], (Int)adapters.size() );
		return *this;
	}
	/// the wire its lobby is on
	std::string on( void ) const
	{
		for (size_t i = 0; i < adapters.size(); ++i)
			if (adapters[ i ].ip == sits)
				return wires[ i ];
		return "nowhere";
	}
	UnsignedInt choice( void ) const
	{
		const UnsignedInt best = LanSearch_choose( adapters.empty() ? NULL : &adapters[0], (Int)adapters.size(), heard.empty() ? NULL : &heard[0],
			(Int)heard.size(), sits );
		return best != 0 ? best : sits;
	}
};

/// deterministic numbers, the same on every compiler
static UnsignedInt s_random = 1;
static Int dice( Int sides )
{
	s_random = s_random * 1664525u + 1013904223u;
	return (Int)((s_random >> 8) % (UnsignedInt)sides);
}

/// every PC calls on all of its adapters; 'lost' hellos in a hundred do not arrive, and what was heard before then still counts
static void callAll( std::vector< PC > &pcs, Int lost = 0 )
{
	std::vector< std::vector< LanHello > > fresh( pcs.size() );
	for (size_t from = 0; from < pcs.size(); ++from)
		for (size_t a = 0; a < pcs[ from ].adapters.size(); ++a)
			for (size_t to = 0; to < pcs.size(); ++to)
				for (size_t b = 0; b < pcs[ to ].adapters.size(); ++b)
				{
					if (to == from || pcs[ from ].wires[ a ] != pcs[ to ].wires[ b ])
						continue;
					LanHello hello;
					hello.sender = (UnsignedInt)from + 100;
					hello.ip = pcs[ from ].adapters[ a ].ip;
					hello.lobbyIP = pcs[ from ].sits;
					hello.stays = pcs[ from ].stays;
					hello.kind = pcs[ from ].adapters[ a ].kind;
					hello.heardAt = 0;
					if (dice( 100 ) < lost)
					{
						// the last one of his that did arrive, if there was one
						Bool known = FALSE;
						for (size_t h = 0; h < pcs[ to ].heard.size() && !known; ++h)
							if (pcs[ to ].heard[ h ].ip == hello.ip)
							{
								hello = pcs[ to ].heard[ h ];
								known = TRUE;
							}
						if (!known)
							continue;
					}
					Bool twice = FALSE;		// two adapters of ours on one wire: the game keeps one entry for an address
					for (size_t h = 0; h < fresh[ to ].size(); ++h)
						twice = twice || fresh[ to ][ h ].ip == hello.ip;
					if (!twice)
						fresh[ to ].push_back( hello );
				}
	for (size_t p = 0; p < pcs.size(); ++p)
		pcs[ p ].heard = fresh[ p ];
}

/// all choose at once from what they heard, then all move; how many moved
static Int moveAll( std::vector< PC > &pcs )
{
	std::vector< UnsignedInt > wanted;
	for (size_t p = 0; p < pcs.size(); ++p)
		wanted.push_back( pcs[ p ].stays ? pcs[ p ].sits : pcs[ p ].choice() );
	Int moved = 0;
	for (size_t p = 0; p < pcs.size(); ++p)
	{
		if (wanted[ p ] == pcs[ p ].sits)
			continue;
		pcs[ p ].sits = wanted[ p ];
		++pcs[ p ].moves;
		++moved;
	}
	return moved;
}

/// a few seconds of the lobby; TRUE when it came to rest
static Bool settle( std::vector< PC > &pcs )
{
	for (Int second = 0; second < 10; ++second)
	{
		callAll( pcs );
		if (moveAll( pcs ) == 0)
			return TRUE;
	}
	return FALSE;
}

TEST(the_owners_two_pcs_meet_on_the_cable_between_them)
{
	// one PC: the router's network and a second card with the cable; the other PC has the cable alone
	std::vector< PC > pcs;
	pcs.push_back( PC( "his" ).plug( "router", adapter( IP( 192, 168, 0, 23 ), 24, LAN_CABLE, TRUE ) )
		.plug( "cable", adapter( IP( 192, 168, 137, 1 ), 24, LAN_CABLE ) ) );
	pcs.push_back( PC( "second" ).plug( "cable", adapter( IP( 192, 168, 137, 124 ), 24, LAN_CABLE, TRUE ) ) );
	CHECK_EQ( pcs[0].sits, IP( 192, 168, 0, 23 ) );		// alone, he opens on the way out of the house, and there nobody would see him
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[0].sits, IP( 192, 168, 137, 1 ) );
	CHECK_EQ( pcs[1].sits, IP( 192, 168, 137, 124 ) );
	CHECK_EQ( pcs[0].moves, 1 );
	CHECK_EQ( pcs[1].moves, 0 );
}

TEST(with_wifi_as_well_both_choose_the_same_network)
{
	for (Int order = 0; order < 2; ++order)
	{
		std::vector< PC > pcs;
		pcs.push_back( PC( "his" ).plug( "router", adapter( IP( 192, 168, 0, 23 ), 24, LAN_CABLE, TRUE ) )
			.plug( "cable", adapter( IP( 192, 168, 137, 1 ), 24, LAN_CABLE ) ) );
		pcs.push_back( PC( "second" ).plug( "router", adapter( IP( 192, 168, 0, 42 ), 24, LAN_WIRELESS, TRUE, 50 ) )
			.plug( "cable", adapter( IP( 192, 168, 137, 124 ), 24, LAN_CABLE, TRUE, 25 ) ) );
		pcs[ order ].sits = pcs[ order ].adapters[ 1 ].ip;		// whoever sits where at first
		CHECK( settle( pcs ) );
		CHECK_STR( pcs[0].on().c_str(), pcs[1].on().c_str() );
		CHECK_STR( pcs[0].on().c_str(), "cable" );		// though the router's network is the lower one: over there one of them is on the air
	}
}

TEST(a_network_of_cables_comes_before_wifi_and_that_before_a_vpn)
{
	// two laptops of one house with the same VPN, whose addresses are lower than the router's
	std::vector< PC > pcs;
	const char *names[] = { "a", "b" };
	for (Int i = 0; i < 2; ++i)
		pcs.push_back( PC( names[ i ] ).plug( "vpn", adapter( IP( 25, 1, 2, 3 + i ), 8, LAN_VIRTUAL ) ).plug( "wifi", adapter( IP( 192, 168, 1, 5 + i ), 24, LAN_WIRELESS, TRUE ) ) );
	pcs[0].sits = IP( 25, 1, 2, 3 );
	pcs[1].sits = IP( 25, 1, 2, 4 );
	CHECK( settle( pcs ) );
	CHECK_STR( pcs[0].on().c_str(), "wifi" );
	CHECK_STR( pcs[1].on().c_str(), "wifi" );

	// where most are comes first all the same: a third one has the VPN alone
	pcs.push_back( PC( "c" ).plug( "vpn", adapter( IP( 25, 1, 2, 9 ), 8, LAN_VIRTUAL ) ) );
	CHECK( settle( pcs ) );
	CHECK_STR( pcs[0].on().c_str(), "vpn" );
	CHECK_STR( pcs[1].on().c_str(), "vpn" );
}

TEST(a_vpn_on_one_side_does_not_part_them)
{
	std::vector< PC > pcs;
	pcs.push_back( PC( "vpn" ).plug( "tunnel", adapter( IP( 10, 8, 0, 2 ), 24, LAN_VIRTUAL, TRUE, 1 ) )
		.plug( "router", adapter( IP( 192, 168, 1, 5 ), 24, LAN_CABLE, TRUE, 25 ) ) );
	pcs.push_back( PC( "plain" ).plug( "router", adapter( IP( 192, 168, 1, 7 ), 24, LAN_WIRELESS, TRUE ) ) );
	CHECK_EQ( pcs[0].sits, IP( 192, 168, 1, 5 ) );		// not on the tunnel, though it is the lowest address and the system's favourite
	pcs[0].sits = IP( 10, 8, 0, 2 );									// where the lobby sat until now
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[0].sits, IP( 192, 168, 1, 5 ) );
	CHECK_EQ( pcs[1].moves, 0 );

	// two houses with nothing but the VPN between them
	std::vector< PC > far_apart;
	far_apart.push_back( PC( "a" ).plug( "vpn", adapter( IP( 25, 1, 2, 3 ), 8, LAN_VIRTUAL ) ).plug( "house a", adapter( IP( 192, 168, 1, 5 ), 24, LAN_CABLE, TRUE ) ) );
	far_apart.push_back( PC( "b" ).plug( "vpn", adapter( IP( 25, 9, 8, 7 ), 8, LAN_VIRTUAL ) ).plug( "house b", adapter( IP( 192, 168, 1, 5 ), 24, LAN_CABLE, TRUE ) ) );
	CHECK( settle( far_apart ) );
	CHECK_EQ( far_apart[0].sits, IP( 25, 1, 2, 3 ) );
	CHECK_EQ( far_apart[1].sits, IP( 25, 9, 8, 7 ) );
}

TEST(a_direct_cable_without_addresses_from_a_router)
{
	// both gave themselves a 169.254 address; one has Wi-Fi and one a virtual PC's network beside it
	std::vector< PC > pcs;
	pcs.push_back( PC( "a" ).plug( "cable", adapter( IP( 169, 254, 12, 1 ), 16, LAN_CABLE ) ).plug( "wifi", adapter( IP( 192, 168, 8, 100 ), 24, LAN_WIRELESS, TRUE ) ) );
	pcs.push_back( PC( "b" ).plug( "inside", adapter( IP( 172, 22, 64, 1 ), 20, LAN_VIRTUAL ) ).plug( "cable", adapter( IP( 169, 254, 200, 9 ), 16, LAN_CABLE ) ) );
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[0].sits, IP( 169, 254, 12, 1 ) );
	CHECK_EQ( pcs[1].sits, IP( 169, 254, 200, 9 ) );
}

TEST(nobody_there_leaves_the_lobby_where_it_is)
{
	std::vector< PC > pcs;
	pcs.push_back( PC( "alone" ).plug( "tunnel", adapter( IP( 10, 0, 0, 2 ), 24, LAN_VIRTUAL, TRUE, 1 ) )
		.plug( "cable", adapter( IP( 169, 254, 3, 4 ), 16, LAN_CABLE, FALSE, 5 ) )
		.plug( "wifi", adapter( IP( 192, 168, 1, 9 ), 24, LAN_WIRELESS, TRUE, 50 ) )
		.plug( "router", adapter( IP( 192, 168, 2, 9 ), 24, LAN_CABLE, TRUE, 25 ) ) );
	CHECK_EQ( pcs[0].sits, IP( 192, 168, 2, 9 ) );		// real, a way out, and the system's favourite of those
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[0].moves, 0 );
	pcs[0].sits = IP( 169, 254, 3, 4 );		// somebody was there and has gone: it does not walk back
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[0].moves, 0 );

	// nothing but a VPN is still better than nothing, and no adapter at all is no address
	const LanAdapter vpn = adapter( IP( 10, 0, 0, 2 ), 24, LAN_VIRTUAL );
	CHECK_EQ( LanSearch_quietAddress( &vpn, 1 ), IP( 10, 0, 0, 2 ) );
	CHECK_EQ( LanSearch_quietAddress( NULL, 0 ), 0u );
	CHECK_EQ( LanSearch_choose( NULL, 0, NULL, 0, IP( 1, 2, 3, 4 ) ), 0u );
}

TEST(who_sits_in_a_room_with_others_is_met_where_he_is)
{
	// a and b play in the higher network, because c is there alone; d has both and has to come to them
	std::vector< PC > pcs;
	const char *names[] = { "a", "b" };
	for (Int i = 0; i < 2; ++i)
		pcs.push_back( PC( names[ i ] ).plug( "low", adapter( IP( 192, 168, 0, 10 + i ), 24, LAN_CABLE, TRUE ) ).plug( "high", adapter( IP( 192, 168, 50, 10 + i ), 24, LAN_CABLE ) ) );
	pcs.push_back( PC( "d" ).plug( "low", adapter( IP( 192, 168, 0, 20 ), 24, LAN_CABLE, TRUE ) ).plug( "high", adapter( IP( 192, 168, 50, 20 ), 24, LAN_CABLE ) ) );
	pcs[0].sits = IP( 192, 168, 50, 10 );
	pcs[1].sits = IP( 192, 168, 50, 11 );
	pcs[0].stays = pcs[1].stays = TRUE;
	CHECK_EQ( pcs[2].sits, IP( 192, 168, 0, 20 ) );
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[2].sits, IP( 192, 168, 50, 20 ) );
	CHECK_EQ( pcs[0].moves + pcs[1].moves, 0 );
}

TEST(who_chose_his_address_himself_is_told_and_the_others_come_to_him)
{
	// both have both networks: he chose the higher one, so the other one comes there, and there is nothing to tell
	std::vector< PC > pcs;
	pcs.push_back( PC( "chose" ).plug( "low", adapter( IP( 192, 168, 0, 10 ), 24, LAN_CABLE, TRUE ) ).plug( "high", adapter( IP( 192, 168, 50, 10 ), 24, LAN_CABLE ) ) );
	pcs.push_back( PC( "free" ).plug( "low", adapter( IP( 192, 168, 0, 11 ), 24, LAN_CABLE, TRUE ) ).plug( "high", adapter( IP( 192, 168, 50, 11 ), 24, LAN_CABLE ) ) );
	pcs[0].sits = IP( 192, 168, 50, 10 );
	pcs[0].stays = TRUE;
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[1].sits, IP( 192, 168, 50, 11 ) );
	CHECK_EQ( LanSearch_missed( &pcs[0].adapters[0], 2, &pcs[0].heard[0], (Int)pcs[0].heard.size(), pcs[0].sits ), 0u );

	// the other one has the lower network alone: he cannot come, so the one who chose is told which address to take
	std::vector< PC > apart;
	apart.push_back( pcs[0] );
	apart[0].heard.clear();
	apart.push_back( PC( "low only" ).plug( "low", adapter( IP( 192, 168, 0, 12 ), 24, LAN_CABLE, TRUE ) ) );
	callAll( apart );
	CHECK_EQ( LanSearch_missed( &apart[0].adapters[0], 2, &apart[0].heard[0], (Int)apart[0].heard.size(), apart[0].sits ), IP( 192, 168, 0, 10 ) );
	CHECK_EQ( LanSearch_choose( &apart[1].adapters[0], 1, &apart[1].heard[0], (Int)apart[1].heard.size(), apart[1].sits ), 0u );	// and he hears nobody he could meet
}

TEST(two_adapters_in_one_network_are_one_network)
{
	// cable and Wi-Fi of one router: the lobby does not hop between them, and such a PC counts once
	std::vector< PC > pcs;
	pcs.push_back( PC( "both" ).plug( "router", adapter( IP( 192, 168, 1, 5 ), 24, LAN_WIRELESS, TRUE, 50 ) ).plug( "router", adapter( IP( 192, 168, 1, 6 ), 24, LAN_CABLE, TRUE, 25 ) ) );
	pcs.push_back( PC( "other" ).plug( "router", adapter( IP( 192, 168, 1, 7 ), 24, LAN_CABLE, TRUE ) ) );
	pcs[0].sits = IP( 192, 168, 1, 5 );
	CHECK( settle( pcs ) );
	CHECK_EQ( pcs[0].moves + pcs[1].moves, 0 );
	CHECK_EQ( LanSearch_countAt( pcs[1].adapters[0], &pcs[1].heard[0], (Int)pcs[1].heard.size() ), 1 );
}

TEST(a_network_without_room_is_not_called)
{
	CHECK( adapter( IP( 192, 168, 1, 5 ), 24, LAN_CABLE ).canCall() );
	CHECK( adapter( IP( 192, 168, 1, 5 ), 30, LAN_CABLE ).canCall() );
	CHECK( !adapter( IP( 100, 64, 1, 5 ), 32, LAN_VIRTUAL ).canCall() );
	CHECK( !adapter( IP( 100, 64, 1, 5 ), 31, LAN_VIRTUAL ).canCall() );
	CHECK_EQ( adapter( IP( 192, 168, 137, 1 ), 24, LAN_CABLE ).broadcast(), IP( 192, 168, 137, 255 ) );
	CHECK_EQ( adapter( IP( 172, 22, 70, 1 ), 20, LAN_VIRTUAL ).broadcast(), IP( 172, 22, 79, 255 ) );
}

/// 2 to 6 PCs with 1 to 4 adapters each on 5 wires, everybody somewhere at first
static std::vector< PC > madeUpHouse( Int most )
{
	static const char *const WIRES[] = { "w0", "w1", "w2", "w3", "w4" };
	std::vector< PC > pcs;
	const Int count = 2 + dice( most - 1 );
	// the wires' networks in any order, so that a wire's name says nothing about its number
	Int third[ 5 ];
	for (Int w = 0; w < 5; ++w)
		third[ w ] = w * 40 + dice( 40 );
	for (Int w = 4; w > 0; --w)
	{
		const Int other = dice( w + 1 ), keep = third[ w ];
		third[ w ] = third[ other ];
		third[ other ] = keep;
	}
	LanAdapterKind kinds[] = { LAN_CABLE, LAN_WIRELESS, LAN_VIRTUAL };
	for (Int p = 0; p < count; ++p)
	{
		PC pc( "made up" );
		for (Int w = 0; w < 5; ++w)
			if (dice( 100 ) < 45 || (w == 4 && pc.adapters.empty()))
				pc.plug( WIRES[ w ], adapter( IP( 192, 168, third[ w ], 10 + p ), 24, kinds[ dice( 3 ) ], dice( 2 ) == 0, 5 + dice( 50 ) ) );
		pc.sits = pc.adapters[ dice( (Int)pc.adapters.size() ) ].ip;
		pcs.push_back( pc );
	}
	return pcs;
}

static Bool shareAWire( const PC &a, const PC &b )
{
	for (size_t i = 0; i < a.wires.size(); ++i)
		for (size_t j = 0; j < b.wires.size(); ++j)
			if (a.wires[ i ] == b.wires[ j ])
				return TRUE;
	return FALSE;
}

TEST(any_two_pcs_with_a_network_in_common_meet_and_come_to_rest)
{
	s_random = 20261224;
	Int met = 0, wrong = 0, restless = 0, tooMany = 0;
	for (Int house = 0; house < 20000; ++house)
	{
		std::vector< PC > pcs = madeUpHouse( 2 );
		const Bool canMeet = shareAWire( pcs[0], pcs[1] );
		if (!settle( pcs ))
			++restless;
		if (canMeet)
			++met;
		if (canMeet != (pcs[0].on() == pcs[1].on()))
			++wrong;
		if (pcs[0].moves > 1 || pcs[1].moves > 1)
			++tooMany;		// one move each at most: nobody chases the other from network to network
	}
	CHECK( met > 5000 );
	CHECK_EQ( wrong, 0 );
	CHECK_EQ( restless, 0 );
	CHECK_EQ( tooMany, 0 );
}

TEST(in_a_full_house_everybody_of_the_best_network_is_in_it_and_nobody_runs_round)
{
	s_random = 4711;
	Int restless = 0, outside = 0, tooMany = 0;
	for (Int house = 0; house < 20000; ++house)
	{
		std::vector< PC > pcs = madeUpHouse( 6 );
		if (!settle( pcs ))
			++restless;
		// the wire with the most PCs on it, if it is one alone
		static const char *const WIRES[] = { "w0", "w1", "w2", "w3", "w4" };
		Int most = 0, times = 0;
		std::string wire;
		for (Int w = 0; w < 5; ++w)
		{
			Int on = 0;
			for (size_t p = 0; p < pcs.size(); ++p)
				for (size_t a = 0; a < pcs[ p ].wires.size(); ++a)
					on += pcs[ p ].wires[ a ] == WIRES[ w ];
			if (on > most)
			{
				most = on;
				times = 0;
				wire = WIRES[ w ];
			}
			times += on == most;
		}
		for (size_t p = 0; p < pcs.size(); ++p)
		{
			if (pcs[ p ].moves > 1)
				++tooMany;
			for (size_t a = 0; most > 1 && times == 1 && a < pcs[ p ].wires.size(); ++a)
				if (pcs[ p ].wires[ a ] == wire && pcs[ p ].on() != wire)
					++outside;
		}
	}
	CHECK_EQ( restless, 0 );
	CHECK_EQ( outside, 0 );
	CHECK_EQ( tooMany, 0 );
}

TEST(lost_hellos_do_not_part_two_pcs)
{
	// a Wi-Fi that loses a third of the calls: who was heard within the last ten counts on, so the two are together all the same
	s_random = 99;
	Int apart = 0, moves = 0;
	for (Int house = 0; house < 3000; ++house)
	{
		std::vector< PC > pcs = madeUpHouse( 2 );
		for (Int second = 0; second < 12; ++second)
		{
			callAll( pcs, 33 );
			moveAll( pcs );
		}
		if (shareAWire( pcs[0], pcs[1] ) && pcs[0].on() != pcs[1].on())
			++apart;
		moves += (pcs[0].moves > 3) + (pcs[1].moves > 3);
	}
	CHECK_EQ( apart, 0 );
	CHECK_EQ( moves, 0 );
}
