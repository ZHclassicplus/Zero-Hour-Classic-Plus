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

// FILE: LogicRate.h /////////////////////////////////////////////////////////////////////////////
// Zero Hour Classic + (2026-12-19): the logic's steps a second, chosen when the game is built.
//
// 60 is the game everyone plays.  The 30-step engine for the big maps (32 start spots and more, in
// skirmish and multiplayer) is the same source built with this one line saying 30, the rate EA wrote
// the game for and the rate Beyond All Reason's engine runs its simulation at: every EA number the
// 60-step change doubled or halved goes through the Retail conversions in GameCommon.h, which leave
// it as EA wrote it at 30.  The two engines are separate programs (generals.exe, generals30.exe), so
// nothing the 60-step game does, its replays or its saves can change because the other one exists.
//
// Only 30 and 60 build: the conversions are exact only for those two.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef CLASSICPLUS_LOGIC_HZ
#define CLASSICPLUS_LOGIC_HZ 60
#endif

/// a skirmish or multiplayer map with this many start spots or more is played by the 30-step engine
#define CLASSICPLUS_BIG_MAP_START_SPOTS 32

// (2026-12-22) The most seats of a match, chosen when the game is built as well.  A player mask of 64 bits
// holds 56 seats and the map's own eight sides.  With more the masks are two words long and every table with a
// place a player is twice as wide (GameCommon.h); measured on a match of 56, that costs nothing one can see (77 pictures a second
// at minute 17 against 74-80), so both programs of the game are built with 100.
#ifndef CLASSICPLUS_SEATS
#define CLASSICPLUS_SEATS 100
#endif
