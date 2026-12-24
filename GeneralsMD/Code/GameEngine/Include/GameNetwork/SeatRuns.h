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

// FILE: SeatRuns.h ///////////////////////////////////////////////////////////////////////////////
/* (G531, 2026-12-24) The seats of a network room beyond the network's eight, in a few letters: the options string's field "XS"
	 (GameInfo.cpp).  Nobody sits there but computers, so a seat is a letter for what is in it and six numbers.  They are written
	 one kind after the other, not seat by seat, for neighbours are mostly equal in most of them, and equal neighbours stand once
	 with their count in front:

	   XS=92H                 92 hard computers, everything random
	   XS=92H.t42A50B         the first 42 of them in team 1, the other 50 in team 2
	   XS=2H90X.s-c           two hard computers, the second on start spot 29, and 90 closed seats

	   field  = states, then for every kind that is not the usual one everywhere: "." letter values
	   states = E M H P for a computer (as in the slot list), X closed, O open
	   kinds  = t team, s start spot, a army, c colour, h handicap, k character
	   values = "-" for the usual one (no team, random, 100 %, normal), A to Z for 0 to 25, a to z for 26 to 51, a "+" in front for
	            52 more; "(" hex ")" for the other numbers below nought (an army drawn from a list of armies)
	   A kind's values may stop early: the seats after them have the usual one.

	 No comma, colon, semicolon or equals sign is ever in it: the options string is cut at those.  The reader takes what the network
	 brings: it never writes past the seats it was given room for, and says no to whatever it does not understand.
	 No engine type in here, so that the test program (Tests/seat_runs_test.cpp) is built from this very file. */
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __SEATRUNS_H__
#define __SEATRUNS_H__

#include <stdio.h>
#include <string>
#include <vector>

namespace SeatRuns
{

enum Kind { TEAM = 0, SPOT, ARMY, COLOR, HANDICAP, PERSONA, KIND_COUNT };
enum { USUAL = -1 };							///< what every kind of value is when nothing was chosen
enum { LETTERS = 52 };						///< A to Z and a to z

struct Seat
{
	char state;											///< E, M, H, P, X or O
	int value[ KIND_COUNT ];				///< USUAL, or the number; an army also below USUAL
	Seat() : state( 'X' ) { for (int k = 0; k < KIND_COUNT; ++k) value[ k ] = USUAL; }
};

inline char kindLetter( int kind )
{
	static const char LETTER[ KIND_COUNT + 1 ] = "tsachk";
	return LETTER[ kind ];
}

inline void writeValue( std::string &out, int value )
{
	if (value == USUAL)
	{
		out += '-';
		return;
	}
	if (value < USUAL)
	{
		char hex[ 16 ];
		snprintf( hex, sizeof( hex ), "(%X)", 0u - (unsigned int)value );
		out += hex;
		return;
	}
	for (; value >= LETTERS; value -= LETTERS)
		out += '+';
	out += (char)( value < 26 ? 'A' + value : 'a' + ( value - 26 ) );
}

inline void writeCount( std::string &out, size_t count )
{
	if (count < 2)
		return;
	char digits[ 16 ];
	snprintf( digits, sizeof( digits ), "%u", (unsigned int)count );
	out += digits;
}

inline std::string write( const std::vector< Seat > &seats )
{
	std::string out;
	for (size_t i = 0; i < seats.size(); )
	{
		size_t next = i + 1;
		while (next < seats.size() && seats[ next ].state == seats[ i ].state)
			++next;
		writeCount( out, next - i );
		out += seats[ i ].state;
		i = next;
	}
	for (int kind = 0; kind < KIND_COUNT; ++kind)
	{
		size_t used = seats.size();				// the seats up to the last one with a choice of its own
		while (used > 0 && seats[ used - 1 ].value[ kind ] == USUAL)
			--used;
		if (used == 0)
			continue;
		out += '.';
		out += kindLetter( kind );
		for (size_t i = 0; i < used; )
		{
			size_t next = i + 1;
			while (next < used && seats[ next ].value[ kind ] == seats[ i ].value[ kind ])
				++next;
			writeCount( out, next - i );
			writeValue( out, seats[ i ].value[ kind ] );
			i = next;
		}
	}
	return out;
}

/// a value's own letters at `at`, which is moved behind them
inline bool readValue( const char *&at, int &value )
{
	if (*at == '-')
	{
		value = USUAL;
		++at;
		return true;
	}
	if (*at == '(')
	{
		unsigned int number = 0;
		int digits = 0;
		for (++at; *at != ')'; ++at, ++digits)
		{
			const int digit = ( *at >= '0' && *at <= '9' ) ? *at - '0' : ( *at >= 'A' && *at <= 'F' ) ? *at - 'A' + 10 : -1;
			if (digit < 0 || digits >= 8)
				return false;
			number = number * 16 + (unsigned int)digit;
		}
		++at;
		if (number < 2 || number > 0x7FFFFFFFu)
			return false;		// nought and one have forms of their own
		value = -(int)number;
		return true;
	}
	int above = 0;
	for (; *at == '+'; ++at)
	{
		above += LETTERS;
		if (above > 10 * LETTERS)
			return false;
	}
	if (*at >= 'A' && *at <= 'Z')
		value = above + ( *at - 'A' );
	else if (*at >= 'a' && *at <= 'z')
		value = above + 26 + ( *at - 'a' );
	else
		return false;
	++at;
	return true;
}

/// "42" in front of a value; 1 when there is none.  0 is no count: more than there are seats, or nought
inline size_t readCount( const char *&at, size_t atMost )
{
	if (*at < '0' || *at > '9')
		return atMost > 0 ? 1 : 0;
	size_t count = 0;
	for (; *at >= '0' && *at <= '9'; ++at)
	{
		count = count * 10 + (size_t)( *at - '0' );
		if (count > atMost)
			return 0;
	}
	return count;
}

/// the seats of a field; false, and no seats, for one that is not whole or names more than atMost seats
inline bool read( const char *field, size_t atMost, std::vector< Seat > &seats )
{
	seats.clear();
	const char *at = field;
	std::vector< Seat > found;
	while (*at != 0 && *at != '.')
	{
		const size_t count = readCount( at, atMost - found.size() );
		if (count == 0 || ( *at != 'E' && *at != 'M' && *at != 'H' && *at != 'P' && *at != 'X' && *at != 'O' ))
			return false;
		Seat seat;
		seat.state = *at++;
		found.insert( found.end(), count, seat );
	}
	while (*at == '.')
	{
		++at;
		int kind = 0;
		while (kind < KIND_COUNT && kindLetter( kind ) != *at)
			++kind;
		if (kind == KIND_COUNT)
			return false;
		++at;
		size_t seat = 0;
		while (*at != 0 && *at != '.')
		{
			const size_t count = readCount( at, found.size() - seat );
			int value = USUAL;
			if (count == 0 || !readValue( at, value ))
				return false;
			for (size_t n = 0; n < count; ++n)
				found[ seat++ ].value[ kind ] = value;
		}
	}
	if (found.empty())
		return false;
	seats.swap( found );
	return true;
}

}		// namespace SeatRuns

#endif // __SEATRUNS_H__
