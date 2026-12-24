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

// FILE: seat_runs_test.cpp
/* (G531) Proves GameNetwork/SeatRuns.h, the seats of a network room beyond the network's eight in the options string, without the engine:
	   c++ -std=c++17 -Wall -Wextra -fsanitize=address,undefined -I GeneralsMD/Code/GameEngine/Include GeneralsMD/Code/Tests/seat_runs_test.cpp -o seat_runs_test
	 Every room is written, read back and compared seat by seat, and its letters are counted; then the reader is given broken fields. */

#include "GameNetwork/SeatRuns.h"

#include <random>
#include <string.h>

using namespace SeatRuns;

static const size_t EXTRA = 92;			// MAX_GAME_SLOTS - MAX_SLOTS
static int theFailures = 0;
static int theChecks = 0;

static void check( bool good, const char *what, const std::string &field )
{
	++theChecks;
	if (good)
		return;
	++theFailures;
	printf( "FAILED: %s\n  %s\n", what, field.c_str() );
}

static bool same( const std::vector< Seat > &a, const std::vector< Seat > &b )
{
	if (a.size() != b.size())
		return false;
	for (size_t i = 0; i < a.size(); ++i)
		if (a[ i ].state != b[ i ].state || memcmp( a[ i ].value, b[ i ].value, sizeof( a[ i ].value ) ) != 0)
			return false;
	return true;
}

/// written, read, compared, and written again to the same letters; the field
static std::string roundTrip( const char *what, const std::vector< Seat > &room, bool show )
{
	const std::string field = write( room );
	std::vector< Seat > back;
	check( read( field.c_str(), EXTRA, back ), "the reader refuses what the writer wrote", field );
	check( same( room, back ), "a seat came back changed", field );
	check( write( back ) == field, "the same seats, other letters", field );
	check( field.find_first_of( ",:;=\r\n %\\/" ) == std::string::npos, "a letter the options string is cut at", field );
	if (show)
		printf( "%-52s %4d letters  %s\n", what, (int)field.size(), field.size() > 120 ? ( field.substr( 0, 117 ) + "..." ).c_str() : field.c_str() );
	return field;
}

static std::vector< Seat > filled( char state )
{
	Seat seat;
	seat.state = state;
	return std::vector< Seat >( EXTRA, seat );
}

static void refused( const char *field )
{
	std::vector< Seat > seats( 3 );
	const bool taken = read( field, EXTRA, seats );
	check( !taken && seats.empty(), "the reader took a broken field", field );
}

int main( void )
{
	roundTrip( "all closed", filled( 'X' ), true );
	roundTrip( "92 hard computers, all random", filled( 'H' ), true );

	std::vector< Seat > room = filled( 'H' );
	for (size_t i = 0; i < EXTRA; ++i)
		room[ i ].value[ TEAM ] = i < 42 ? 0 : 1;
	roundTrip( "two teams of fifty (seats 9 to 50, 51 to 100)", room, true );

	for (size_t i = 0; i < EXTRA; ++i)
		room[ i ].value[ TEAM ] = (int)( ( i + 8 ) % 2 );
	roundTrip( "two teams, seat by seat", room, true );

	for (size_t i = 0; i < EXTRA; ++i)
		room[ i ].value[ TEAM ] = (int)( ( i + 8 ) % 50 );
	roundTrip( "fifty teams of two", room, true );

	// "Fill in the blanks": everybody on a spot of his own, two teams
	std::mt19937 dice( 20261224 );
	std::vector< int > spots;
	for (int s = 0; s < 100; ++s)
		spots.push_back( s );
	for (size_t i = spots.size() - 1; i > 0; --i)
		std::swap( spots[ i ], spots[ dice() % ( i + 1 ) ] );
	for (size_t i = 0; i < EXTRA; ++i)
	{
		room[ i ].value[ TEAM ] = i < 42 ? 0 : 1;
		room[ i ].value[ SPOT ] = spots[ i ];
	}
	roundTrip( "two teams of fifty, every start spot chosen", room, true );

	// thirty seats chosen one by one, the rest closed
	room = filled( 'X' );
	for (size_t i = 0; i < 30; ++i)
	{
		room[ i ].state = "EMH"[ dice() % 3 ];
		room[ i ].value[ TEAM ] = (int)( dice() % 50 );
		room[ i ].value[ SPOT ] = spots[ i ];
		room[ i ].value[ ARMY ] = (int)( dice() % 20 );
		room[ i ].value[ COLOR ] = (int)i;
		room[ i ].value[ HANDICAP ] = 1 + (int)( dice() % 9 );
	}
	roundTrip( "thirty seats, everything in them chosen", room, true );

	// all ninety-two, everything chosen; a colour is given once, so thirty-two of them have one
	room = filled( 'H' );
	for (size_t i = 0; i < EXTRA; ++i)
	{
		room[ i ].state = "EMH"[ i % 3 ];
		room[ i ].value[ TEAM ] = (int)( i % 50 );
		room[ i ].value[ SPOT ] = spots[ i ];
		room[ i ].value[ ARMY ] = (int)( ( i * 7 ) % 20 );
		room[ i ].value[ COLOR ] = i % 3 == 0 && i / 3 < 32 ? (int)( i / 3 ) : (int)USUAL;
		room[ i ].value[ HANDICAP ] = 1 + (int)( i % 9 );
	}
	roundTrip( "ninety-two seats, everything in them chosen", room, true );
	for (size_t i = 0; i < EXTRA; ++i)
		room[ i ].value[ PERSONA ] = 1 + (int)( i % 14 );
	roundTrip( "the same with a character each", room, true );
	for (size_t i = 0; i < EXTRA; ++i)
		room[ i ].value[ ARMY ] = -16 - (int)( 0x3FFFFFFF - i );
	roundTrip( "and an army from a list of its own each", room, true );

	// the armies' special numbers
	room = filled( 'M' );
	room[ 0 ].value[ ARMY ] = -2;							// an observer
	room[ 1 ].value[ ARMY ] = -16 - 1;					// a list of one army
	room[ 2 ].value[ ARMY ] = -16 - 0x3FFFFFFF;	// a list of all thirty
	room[ 3 ].value[ ARMY ] = 51;
	room[ 4 ].value[ ARMY ] = 52;
	room[ 5 ].value[ ARMY ] = 104;
	roundTrip( "armies at the ends of their range", room, true );

	// rooms drawn at random, some with long runs, some with every seat different
	size_t longest = 0;
	for (int round = 0; round < 200000; ++round)
	{
		std::vector< Seat > drawn( 1 + dice() % EXTRA );
		const unsigned int change = 1 + dice() % 40;		// how often a neighbour differs, of forty
		Seat seat;
		for (size_t i = 0; i < drawn.size(); ++i)
		{
			if (dice() % 40 < change)
			{
				seat.state = "EMHPXO"[ dice() % 6 ];
				for (int k = 0; k < KIND_COUNT; ++k)
					seat.value[ k ] = dice() % 3 == 0 ? (int)USUAL : (int)( dice() % 100 );
				if (dice() % 8 == 0)
					seat.value[ ARMY ] = -2 - (int)( dice() % 0x40000000u );
			}
			drawn[ i ] = seat;
		}
		const std::string field = roundTrip( "", drawn, false );
		if (field.size() > longest)
			longest = field.size();
	}
	printf( "%-52s %4d letters at the most\n", "200,000 rooms drawn at random, nonsense in them too", (int)longest );

	// what the reader has to refuse
	refused( "" );
	refused( "93H" );
	refused( "92HH" );
	refused( "0H" );
	refused( "H0X" );
	refused( "99999999999999999999H" );
	refused( "5" );
	refused( "5h" );
	refused( "Q" );
	refused( ".tA" );
	refused( "5H." );
	refused( "5H.zA" );
	refused( "5H.t6A" );
	refused( "5H.tAAAAAA" );
	refused( "5H.t5" );
	refused( "5H.t+" );
	refused( "5H.a(" );
	refused( "5H.a()" );
	refused( "5H.a(1)" );
	refused( "5H.a(12" );
	refused( "5H.a(80000000)" );
	refused( "5H.a(123456789)" );
	refused( "5H.a(3f)" );
	refused( "5H.t++++++++++++A" );
	refused( "5H,tA" );

	// letters thrown together: the reader may say yes or no, it may not write past its seats or run on
	static const char SOUP[] = "0123456789EMHPXOAZaz.tsachk-+()F";
	int taken = 0;
	for (int round = 0; round < 1000000; ++round)
	{
		char field[ 24 ];
		const size_t length = dice() % ( sizeof( field ) - 1 );
		for (size_t i = 0; i < length; ++i)
			field[ i ] = SOUP[ dice() % ( sizeof( SOUP ) - 1 ) ];
		field[ length ] = 0;
		std::vector< Seat > seats;
		if (read( field, EXTRA, seats ))
		{
			++taken;
			check( !seats.empty() && seats.size() <= EXTRA, "more seats than there are", field );
			std::vector< Seat > again;
			check( read( write( seats ).c_str(), EXTRA, again ) && same( seats, again ), "a field taken once is not taken again", field );
		}
		else
			check( seats.empty(), "seats from a field refused", field );
	}
	printf( "1,000,000 fields thrown together: %d of them make sense, none does harm\n", taken );

	printf( "%d checks, %d failures\n", theChecks, theFailures );
	return theFailures == 0 ? 0 : 1;
}
