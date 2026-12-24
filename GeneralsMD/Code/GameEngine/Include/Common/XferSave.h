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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: XferSave.h ///////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, February 2002
// Desc:   Xfer hard disk write implementation
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __XFER_SAVE_H_
#define __XFER_SAVE_H_

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////
#include "Common/Xfer.h"

#include <vector>

// FORWARD REFERENCES /////////////////////////////////////////////////////////////////////////////
class XferBlockData;
class Snapshot;

///////////////////////////////////////////////////////////////////////////////////////////////////
typedef long XferFilePos;

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
class XferSave : public Xfer
{

public:

	XferSave( void );
	virtual ~XferSave( void );

	// Xfer methods
	virtual void open( AsciiString identifier );		///< open file for writing
	virtual void close( void );											///< write the file and put it in place
	/// Drop what was written and leave any file already at the identifier as it was.  Close writes
	/// into "<identifier>.tmp" and renames that over the identifier only once every byte is down, so
	/// a full disk or a crash mid-save never costs the save that was there.
	void discard( void );
	virtual Int beginBlock( void );									///< write placeholder block size
	virtual void endBlock( void );									///< backup to last begin block and write size
	virtual void skip( Int dataSize );							///< skipping during a write is a no-op

	virtual void xferSnapshot( Snapshot *snapshot );		///< entry point for xfering a snapshot

	/** 2026-11-23 (Multi-Core 4): a save into memory only, with no file: open, xfer, then take what
		* was written.  The replay's helpers write each object of a rewind point this way side by side, and the
		* rewind point itself is handed to a writer thread; the bytes are the ones open/close would have written. */
	void openInMemory( AsciiString identifier, std::vector< char > *reuse = NULL );	///< reuse: a buffer whose room is used again
	void takeData( std::vector< char > &out );			///< what was written; leaves this closed and empty
	/// what close does with what was written: into "<identifier>.tmp", then over the identifier; FALSE if it failed
	static Bool writeFile( const AsciiString &identifier, const std::vector< char > &data );
	/** 2026-11-23 (Multi-Core 10): room for this many bytes at the end of what is written, to be filled in
		* place, on whichever threads, before anything more is written (memoryAt); the offset the room starts at.
		* Only while open in memory.  (Multi-Core 32) The room is not zeroed: the caller writes every byte of it. */
	size_t reserveInMemory( size_t bytes );
	char *memoryAt( size_t offset ) { return &m_data[ offset ]; }
	Bool isInMemory( void ) const { return m_inMemory; }

	// xfer methods
	virtual void xferAsciiString( AsciiString *asciiStringData );  ///< xfer ascii string (need our own)
	virtual void xferUnicodeString( UnicodeString *unicodeStringData );	///< xfer unicode string (need our own);

	/** 2026-12-02: where in a save into memory the client's own numbers lie (a drawable's, a particle system's),
		* noted into the list while one is given, with every other value the client gave the logic (noteClientBytes): a
		* save the logic is compared by passes over them (QuickSaves.h).  The numbers are what the client happened to
		* hand out, which a replay hands out apart from its match.  Noted in a save written by this thread alone; a save
		* side by side on the helpers notes only what this thread wrote. */
	void noteClientBytesInto( std::vector< std::pair< UnsignedInt, UnsignedInt > > *into ) { m_clientBytesAt = into; }
	std::vector< std::pair< UnsignedInt, UnsignedInt > > *clientBytesInto( void ) const { return m_clientBytesAt; }
	/// what another save into memory noted, whose bytes went in here at the offset (a part saved side by side)
	void appendClientBytes( const std::vector< std::pair< UnsignedInt, UnsignedInt > > &noted, size_t offset )
	{
		if( m_clientBytesAt == NULL )
			return;
		for( size_t i = 0; i < noted.size(); ++i )
			m_clientBytesAt->push_back( std::make_pair( (UnsignedInt)( noted[ i ].first + offset ), noted[ i ].second ) );
	}
	size_t usedInMemory( void ) const { return m_used; }		///< where the next byte written goes
	virtual void noteClientBytes( Int count );
	/** 2026-12-03: a list the client sizes (Xfer.h), noted at its count with CLIENT_LIST and the size of one of its
		* numbers in place of a byte count; the lists' numbers are noted one by one as well, inside it */
	enum { CLIENT_LIST = 0x80000000u };
	virtual void noteClientList( Int elementSize );
	virtual void xferDrawableID( DrawableID *drawableID );
	virtual void xferParticleSystemID( ParticleSystemID *id );

protected:

	virtual void xferImplementation( void *data, Int dataSize );		///< the xfer implementation

	FILE * m_fileFP;																			///< pointer to file
	Bool m_inMemory;																			///< (Multi-Core 4) open with no file
	XferBlockData *m_blockStack;													///< stack of block data
	/// The whole file, written out in one go on close.  Written straight to the file, every endBlock
	/// sought back to fill its size in and forward again, and each seek emptied the CRT's buffer: a
	/// replay checkpoint took 30 to 60ms that way and takes 6 to 13 from memory.
	/// (Multi-Core 32) Its first m_used bytes are what is written; the rest is room, written over.
	std::vector< char > m_data;
	size_t m_used;
	void growRoom( size_t bytes );												///< (Multi-Core 32) room for this many more
	std::vector< std::pair< UnsignedInt, UnsignedInt > > *m_clientBytesAt;	///< 2026-12-02: (where, how many), noteClientBytesInto

};

#endif // __XFER_SAVE_H_

