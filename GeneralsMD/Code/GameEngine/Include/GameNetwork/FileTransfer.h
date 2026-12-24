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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////////////
// FILE: FileTransfer.h
// Author: Matthew D. Campbell, December 2002
// Description: File Transfer wrapper using TheNetwork
///////////////////////////////////////////////////////////////////////////////////////

#pragma once
#ifndef __FILE_TRANSFER_H__
#define __FILE_TRANSFER_H__

class GameInfo;

// Convenience functions
AsciiString GetBasePathFromPath( AsciiString path );
AsciiString GetFileFromPath( AsciiString path );
AsciiString GetExtensionFromFile( AsciiString fname );
AsciiString GetBaseFileFromFile( AsciiString fname );
AsciiString GetPreviewFromMap( AsciiString path );
AsciiString GetINIFromMap( AsciiString path );
AsciiString GetStrFileFromMap( AsciiString path );
AsciiString GetSoloINIFromMap( AsciiString path );
AsciiString GetAssetUsageFromMap( AsciiString path );
AsciiString GetReadmeFromMap( AsciiString path );
AsciiString GetCreditsFromMap( AsciiString path );		///< (G225) who made the map, shown under it on the loading screen

// The meat of file (map) transfers
Bool DoAnyMapTransfers(GameInfo *game);

/** (G480) What goes over the network of a map is its own file and the few DoAnyMapTransfers names, each up to the size a guest takes
	* (NetworkUtil.cpp: 5 MB for the .map).  A bigger map, or one with models or a ground picture in its folder, would arrive without
	* them or not at all, after two minutes in front of the transfer's screen: such a map is not sent, and everybody needs its folder.
	* CanMapFolderBeSent looks at the folder on this machine (the host's, LANGameInfo::setMap); GameSendsItsMap is what every machine in
	* the room knows of it, from the map's contents mask in the game's options. */
enum { MAP_CONTENTS_SENT = 1 };		///< the mask's first bit: the .map itself goes over the network
Bool CanMapFolderBeSent(const AsciiString& map, Int contentsMask);
Bool GameSendsItsMap(const GameInfo *game);

#endif // __FILE_TRANSFER_H__
