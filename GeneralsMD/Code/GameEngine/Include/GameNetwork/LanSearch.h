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

// LanSearch.h ///////////////////////////////////////////////////////////////
/* (G550) Two PCs find each other in the network lobby, whatever adapters they have.

	 The lobby sits on one address of the PC, and it took the numerically lowest one: with a VPN, a cable between two PCs, a virtual PC's
	 network or two networks at once, two PCs in one house sat in different networks and nobody saw the other's game.  Now each PC calls a
	 small hello into every network it is in, once a second, while the lobby or a room is up.  Who hears one knows where the other can be met,
	 and a lobby that is alone moves there.  Everybody goes by the same rule, so two PCs choose the same network.

	 This file has the rule by itself, without the game and without Windows, so that a small program can test it (Tests/test_lan_search.cpp). */

#pragma once

#ifndef _LANSEARCH_H_
#define _LANSEARCH_H_

#include "Lib/BaseType.h"

/// what an adapter is; it goes over the wire in the hello
enum LanAdapterKind
{
	LAN_CABLE = 0,
	LAN_WIRELESS,
	LAN_VIRTUAL						///< a VPN's, or a virtual PC's
};

/// One IPv4 address of this PC, on an adapter that is up.  Host byte order, as everywhere in the lobby.
struct LanAdapter
{
	UnsignedInt ip;
	UnsignedInt mask;
	UnsignedInt metric;		///< the system's own order of preference, lowest first
	LanAdapterKind kind;
	Bool gateway;					///< it leads out of the house

	UnsignedInt network( void ) const { return ip & mask; }
	UnsignedInt broadcast( void ) const { return ip | ~mask; }
	Bool reaches( UnsignedInt other ) const { return (other & mask) == (ip & mask); }
	Bool canCall( void ) const { return (~mask) > 1; }		///< a network with room for others, and an address that reaches all of them
};

/// Another PC's hello, as it was heard last in one of our networks
struct LanHello
{
	UnsignedInt sender;		///< a number each search makes up when it opens: the same on all of its adapters
	UnsignedInt ip;				///< his address in the network the hello came through
	UnsignedInt lobbyIP;	///< where his lobby sits now
	UnsignedInt heardAt;	///< ms
	LanAdapterKind kind;	///< his adapter's
	Bool stays;						///< he does not move: he is in a room with others, or he chose the address himself
};

/// Can he be met with our lobby on this adapter?  Who does not move is met only where his lobby is.
inline Bool LanSearch_meets( const LanAdapter &mine, const LanHello &his )
{
	return mine.reaches( his.ip ) && (!his.stays || mine.reaches( his.lobbyIP ));
}

/// How many other PCs can be met there; one with two adapters in that network counts once
inline Int LanSearch_countAt( const LanAdapter &mine, const LanHello *heard, Int numHeard )
{
	Int count = 0;
	for (Int i = 0; i < numHeard; ++i)
	{
		if (!LanSearch_meets( mine, heard[i] ))
			continue;
		Bool again = FALSE;
		for (Int j = 0; j < i && !again; ++j)
			again = heard[j].sender == heard[i].sender && LanSearch_meets( mine, heard[j] );
		if (!again)
			++count;
	}
	return count;
}

/// The slowest kind of adapter that anybody there has, ours too: everybody in that network comes to the same one
inline Int LanSearch_kindAt( const LanAdapter &mine, const LanHello *heard, Int numHeard )
{
	Int slowest = mine.kind;
	for (Int i = 0; i < numHeard; ++i)
	{
		if (heard[i].kind > slowest && LanSearch_meets( mine, heard[i] ))
			slowest = heard[i].kind;
	}
	return slowest;
}

/** The address the lobby belongs on: the network where most others are heard; of two like that the one that is cable at every end, before a
	* wireless one, before a VPN's; then the numerically lowest one.  Everybody in a network hears the same PCs there, so the others come to the
	* same answer.  0 when nobody is heard; 'sits' itself when the lobby is in that network. */
inline UnsignedInt LanSearch_choose( const LanAdapter *mine, Int numMine, const LanHello *heard, Int numHeard, UnsignedInt sits )
{
	const LanAdapter *best = NULL;
	Int bestCount = 0, bestKind = 0;
	for (Int i = 0; i < numMine; ++i)
	{
		const Int count = LanSearch_countAt( mine[i], heard, numHeard );
		if (count == 0 || count < bestCount)
			continue;
		const Int kind = LanSearch_kindAt( mine[i], heard, numHeard );
		if (best != NULL && count == bestCount)
		{
			if (kind != bestKind)
			{
				if (kind > bestKind)
					continue;
			}
			else if (mine[i].network() > best->network())
				continue;
			else if (mine[i].network() == best->network() && mine[i].metric >= best->metric)
				continue;		// two adapters in one network: the one the system prefers
		}
		best = &mine[i];
		bestCount = count;
		bestKind = kind;
	}
	if (best == NULL)
		return 0;
	for (Int i = 0; i < numMine; ++i)
	{
		if (mine[i].ip == sits && mine[i].network() == best->network())
			return sits;
	}
	return best->ip;
}

/// Our address in a network where somebody is heard whom the lobby cannot meet where it sits; 0 when there is nobody like that
inline UnsignedInt LanSearch_missed( const LanAdapter *mine, Int numMine, const LanHello *heard, Int numHeard, UnsignedInt sits )
{
	const LanAdapter *seat = NULL;
	for (Int i = 0; i < numMine && seat == NULL; ++i)
	{
		if (mine[i].ip == sits)
			seat = &mine[i];
	}
	for (Int h = 0; h < numHeard; ++h)
	{
		Bool met = FALSE;
		for (Int k = 0; k < numHeard && seat != NULL && !met; ++k)
			met = heard[k].sender == heard[h].sender && LanSearch_meets( *seat, heard[k] );
		for (Int i = 0; i < numMine && !met; ++i)
		{
			if (LanSearch_meets( mine[i], heard[h] ))
				return mine[i].ip;
		}
	}
	return 0;
}

/// The address a lobby opens on, before anybody is heard: no VPN's and no virtual one if there is a real one, then the way out of the house
inline UnsignedInt LanSearch_quietAddress( const LanAdapter *mine, Int numMine )
{
	const LanAdapter *best = NULL;
	for (Int i = 0; i < numMine; ++i)
	{
		const LanAdapter &a = mine[i];
		if (best != NULL)
		{
			const Bool aReal = a.kind != LAN_VIRTUAL, bestReal = best->kind != LAN_VIRTUAL;
			if (aReal != bestReal)
			{
				if (!aReal)
					continue;
			}
			else if (a.gateway != best->gateway)
			{
				if (!a.gateway)
					continue;
			}
			else if (a.metric != best->metric)
			{
				if (a.metric > best->metric)
					continue;
			}
			else if (a.ip > best->ip)
				continue;
		}
		best = &a;
	}
	return best != NULL ? best->ip : 0;
}

/** The search itself (LanSearch.cpp).  Main thread only; nothing in it waits, and nothing in it touches a match: it is closed when one starts. */
class LanSearch
{
public:
	static void open( void );									///< the network lobby has opened (LanLobbyMenuInit)
	static void update( void );								///< while the lobby or a room is up (LanLobbyMenuUpdate)
	static void close( void );								///< the lobby has closed, or a match starts

	static UnsignedInt chosenAddress( void );	///< the address -lanip gave or the player chose in the options; 0 when nobody did
	static UnsignedInt startAddress( void );	///< the address a lobby opens on when nobody chose one; 0 when the adapters cannot be read
	static void addressFromCommandLine( void );	///< -lanip was given: it is the last word

private:
	static void listen( UnsignedInt now );
	static void call( void );
	static void think( UnsignedInt now );
	static Bool mayMove( void );
	static Bool isWithOthers( void );
	static Bool canSitOn( UnsignedInt ip );
	static Bool moveTo( UnsignedInt ip );
};

#endif // _LANSEARCH_H_
