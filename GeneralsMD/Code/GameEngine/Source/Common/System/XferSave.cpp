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

// FILE: XferSave.cpp /////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, February 2002
// Desc:   Xfer disk write implementation
///////////////////////////////////////////////////////////////////////////////////////////////////

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "zhio.h"
#include "Common/XferSave.h"
#include "Common/Snapshot.h"
#include "Common/GameMemory.h"
#include "Common/LocalFileSystem.h"

// PRIVATE TYPES //////////////////////////////////////////////////////////////////////////////////
class XferBlockData : public MemoryPoolObject
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(XferBlockData, "XferBlockData")		

public:

	XferFilePos filePos;			///< the file position of this block
	XferBlockData *next;			///< next block on the stack

};
EMPTY_DTOR(XferBlockData)

/// 2026-11-23 (Multi-Core 5): this thread's spent block entries, used again by every save on it.  A
/// block took one from the memory pools and gave it back, every module of every object, and the replay's
/// helpers saving side by side queued on the pools' lock for them.  As deep as saves nest, so a handful.
static thread_local XferBlockData *t_spareBlocks = NULL;

// ------------------------------------------------------------------------------------------------
/** Where the file is written before it replaces 'identifier' */
// ------------------------------------------------------------------------------------------------
static AsciiString tempPathOf( const AsciiString &identifier )
{
	AsciiString temp = identifier;
	temp.concat( ".tmp" );
	return temp;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// PUBLIC METHDOS /////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
XferSave::XferSave( void )
{

	m_xferMode = XFER_SAVE;
	m_fileFP = NULL;
	m_inMemory = FALSE;
	m_blockStack = NULL;
	m_used = 0;
	m_clientBytesAt = NULL;

}  // end XferSave

//-------------------------------------------------------------------------------------------------
/** 2026-12-02: the client's own numbers, noted where they lie when asked (XferSave.h) */
//-------------------------------------------------------------------------------------------------
void XferSave::noteClientBytes( Int count )
{
	if( m_clientBytesAt != NULL && m_inMemory && count > 0 )
		m_clientBytesAt->push_back( std::make_pair( (UnsignedInt)m_used, (UnsignedInt)count ) );
}

/** 2026-12-03: a list the client sizes, noted where its count lies (XferSave.h) */
void XferSave::noteClientList( Int elementSize )
{
	if( m_clientBytesAt != NULL && m_inMemory && elementSize > 0 )
		m_clientBytesAt->push_back( std::make_pair( (UnsignedInt)m_used, (UnsignedInt)CLIENT_LIST | (UnsignedInt)elementSize ) );
}

void XferSave::xferDrawableID( DrawableID *drawableID )
{
	noteClientBytes( sizeof( DrawableID ) );
	Xfer::xferDrawableID( drawableID );
}

void XferSave::xferParticleSystemID( ParticleSystemID *id )
{
	noteClientBytes( sizeof( ParticleSystemID ) );
	Xfer::xferParticleSystemID( id );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
XferSave::~XferSave( void )
{

	// a file still open here was left by an exception part way through the save: what was written
	// is incomplete, so it never replaces the file already there
	discard();


	//
	// the block stack should be empty, if it's not that means we started blocks but never
	// called enough matching end blocks
	//
	if( m_blockStack != NULL )
	{

		// tell the user there is an error
		DEBUG_CRASH(( "Warning: XferSave::~XferSave - m_blockStack was not NULL!\n" ));

		// delete the block stack
		XferBlockData *next;
		while( m_blockStack )
		{

			next = m_blockStack->next;
			m_blockStack->deleteInstance();
			m_blockStack = next;

		}  // end while

	}  // end if

}  // end ~XferSave

//-------------------------------------------------------------------------------------------------
/** Open file 'identifier' for writing */
//-------------------------------------------------------------------------------------------------
void XferSave::open( AsciiString identifier )
{

	// sanity, check to see if we're already open
	if( m_fileFP != NULL )
	{

		DEBUG_CRASH(( "Cannot open file '%s' cause we've already got '%s' open\n",
									identifier.str(), m_identifier.str() ));
		throw XFER_FILE_ALREADY_OPEN;

	}  // end if

	// call base class
	Xfer::open( identifier );
	m_used = 0;		// (Multi-Core 32)

	// open the file it is written to first; close puts it in place
	m_fileFP = zh_fopen( tempPathOf( identifier ).str(), "wb" );
	if( m_fileFP == NULL )
	{

		DEBUG_CRASH(( "File '%s' not found\n", identifier.str() ));
		throw XFER_FILE_NOT_FOUND;

	}  // end if

}  // end open

//-------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 4): open for a save into memory only (XferSave.h) */
//-------------------------------------------------------------------------------------------------
void XferSave::openInMemory( AsciiString identifier, std::vector< char > *reuse )
{
	if( m_fileFP != NULL || m_inMemory )
	{
		DEBUG_CRASH(( "Cannot open '%s' in memory cause '%s' is still open\n", identifier.str(), m_identifier.str() ));
		throw XFER_FILE_ALREADY_OPEN;
	}
	Xfer::open( identifier );
	m_inMemory = TRUE;
	if( reuse != NULL )
		m_data.swap( *reuse );
	m_used = 0;		// (Multi-Core 32) a reused buffer's bytes are room to write over, not zeroed again
}

//-------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 4): everything written since openInMemory, handed over */
//-------------------------------------------------------------------------------------------------
void XferSave::takeData( std::vector< char > &out )
{
	m_data.resize( m_used );		// (Multi-Core 32) only what was written; a shrink, nothing is copied or zeroed
	out.swap( m_data );
	m_data.clear();
	m_used = 0;
	m_inMemory = FALSE;
	m_identifier.clear();
}

//-------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 10): room at the end to be filled in place (XferSave.h) */
//-------------------------------------------------------------------------------------------------
size_t XferSave::reserveInMemory( size_t bytes )
{
	DEBUG_ASSERTCRASH( m_inMemory, ("XferSave::reserveInMemory - '%s' is not open in memory\n", m_identifier.str()) );
	const size_t at = m_used;
	if( m_data.size() - m_used < bytes )
		growRoom( bytes );
	m_used += bytes;		// (Multi-Core 32) the room as it lies: the caller fills every byte of it
	return at;
}

//-------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 32): room for this many more bytes after what is written.  The buffer is
	* grown by an eighth past what is asked, at least, so a save a little bigger than the last one into the
	* same buffer grows it once; the new part is zeroed once by the vector, and written over from then on. */
//-------------------------------------------------------------------------------------------------
void XferSave::growRoom( size_t bytes )
{
	const size_t want = m_used + bytes;
	size_t grown = want + want / 8;
	if( grown < 256 )
		grown = 256;
	m_data.resize( grown );
}

//-------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 4): close's writing, for bytes saved into memory (the rewind points'
	* writer thread).  A complete file replaces the one there, or nothing does. */
//-------------------------------------------------------------------------------------------------
Bool XferSave::writeFile( const AsciiString &identifier, const std::vector< char > &data )
{
	const AsciiString temp = tempPathOf( identifier );
	FILE *fp = zh_fopen( temp.str(), "wb" );
	if( fp == NULL )
	{
		DEBUG_LOG(( "XferSave - could not open '%s' to write\n", temp.str() ));
		return FALSE;
	}
	const size_t size = data.size();
	const Bool written = size == 0 || fwrite( &data[ 0 ], size, 1, fp ) == 1;
	const Bool closed = fclose( fp ) == 0;
	if( !written || !closed || !TheLocalFileSystem->moveFileReplacing( temp.str(), identifier.str() ) )
	{
		DEBUG_LOG(( "XferSave - Error writing %u bytes to file '%s'\n", (UnsignedInt)size, identifier.str() ));
		zh_remove( temp.str() );
		return FALSE;
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** Close our current file */
//-------------------------------------------------------------------------------------------------
void XferSave::close( void )
{

	// sanity, if we don't have an open file we can do nothing
	if( m_fileFP == NULL )
	{

		DEBUG_CRASH(( "Xfer close called, but no file was open\n" ));
		throw XFER_FILE_NOT_OPEN;

	}  // end if

	// write the file and close it; fclose flushes, so a full disk can show first there
	const size_t size = m_used;
	const Bool written = size == 0 || fwrite( &m_data[ 0 ], size, 1, m_fileFP ) == 1;
	const Bool closed = fclose( m_fileFP ) == 0;
	m_fileFP = NULL;
	m_data.clear();
	m_used = 0;

	// only a complete file replaces the one there
	const AsciiString temp = tempPathOf( m_identifier );
	if( !written || !closed || !TheLocalFileSystem->moveFileReplacing( temp.str(), m_identifier.str() ) )
	{
		DEBUG_LOG(( "XferSave - Error writing %u bytes to file '%s'\n", (UnsignedInt)size, m_identifier.str() ));
		zh_remove( temp.str() );
		m_identifier.clear();
		throw XFER_WRITE_ERROR;
	}

	// erase the filename
	m_identifier.clear();

}  // end close

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void XferSave::discard( void )
{

	// (Multi-Core 4) a save into memory has no file to throw away
	if( m_inMemory )
	{
		m_inMemory = FALSE;
		m_data.clear();
		m_used = 0;
		m_identifier.clear();
		return;
	}

	// closed already: by close, which cleaned up after itself if it failed
	if( m_fileFP == NULL )
		return;

	fclose( m_fileFP );
	m_fileFP = NULL;
	m_data.clear();
	m_used = 0;
	zh_remove( tempPathOf( m_identifier ).str() );
	m_identifier.clear();

}  // end discard

//-------------------------------------------------------------------------------------------------
/** Write a placeholder at the current location in the file and store this location
	* internally.  The next endBlock that is called will back up to the most recently stored
	* beginBlock and write the difference in file bytes from the endBlock call to the 
	* location of this beginBlock.  The current file position will then return to the location
	* at which endBlock was called */
//-------------------------------------------------------------------------------------------------
Int XferSave::beginBlock( void )
{

	// sanity
	DEBUG_ASSERTCRASH( m_fileFP != NULL || m_inMemory, ("Xfer begin block - file pointer for '%s' is NULL\n",
										 m_identifier.str()) );

	// get the current file position so we can back up here for the next end block call
	XferFilePos filePos = (XferFilePos)m_used;

	// write a placeholder
	XferBlockSize blockSize = 0;
	xferImplementation( &blockSize, sizeof( XferBlockSize ) );

	// save this block position on the top of the "stack" (Multi-Core 5: a spent entry first, if there is one)
	XferBlockData *top = t_spareBlocks;
	if( top != NULL )
		t_spareBlocks = top->next;
	else
		top = newInstance(XferBlockData);
// impossible -- exception will be thrown (srj)
//	if( top == NULL )
//	{
//
//		DEBUG_CRASH(( "XferSave - Begin block, out of memory - can't save block stack data\n" ));
//		return XFER_OUT_OF_MEMORY;
//
//	}  // end if

	top->filePos = filePos;
	top->next = m_blockStack;
	m_blockStack = top;

	return XFER_OK;

}  // end beginBlock

//-------------------------------------------------------------------------------------------------
/** Do the tail end as described in beginBlock above.  Back up to the last begin block,
	* write the file difference from current position to the last begin position, and put
	* current file position back to where it was */
//-------------------------------------------------------------------------------------------------
void XferSave::endBlock( void )
{

	// sanity
	DEBUG_ASSERTCRASH( m_fileFP != NULL || m_inMemory, ("Xfer end block - file pointer for '%s' is NULL\n",
										 m_identifier.str()) );

	// sanity, make sure we have a block started
	if( m_blockStack == NULL )
	{

		DEBUG_CRASH(( "Xfer end block called, but no matching begin block was found\n" ));
		throw XFER_BEGIN_END_MISMATCH;

	}  // end if

	// save our current file position
	XferFilePos currentFilePos = (XferFilePos)m_used;

	// pop the block descriptor off the top of the block stack
	XferBlockData *top = m_blockStack;
	m_blockStack = m_blockStack->next;

	// write the size in bytes between the block position and what is our current file position
	// over the placeholder
	XferBlockSize blockSize = currentFilePos - top->filePos - sizeof( XferBlockSize );
	memcpy( &m_data[ top->filePos ], &blockSize, sizeof( XferBlockSize ) );

	// the block data is used up now: kept for this thread's next block (Multi-Core 5)
	top->next = t_spareBlocks;
	t_spareBlocks = top;

}  // end endBlock

//-------------------------------------------------------------------------------------------------
/** Skip forward 'dataSize' bytes in the file */
//-------------------------------------------------------------------------------------------------
void XferSave::skip( Int dataSize )
{

	// sanity
	DEBUG_ASSERTCRASH( m_fileFP != NULL || m_inMemory, ("XferSave - file pointer for '%s' is NULL\n",
										 m_identifier.str()) );


	// skip forward dataSize bytes, which a file sought past its end fills with zeros
	if( dataSize > 0 )
	{
		const size_t bytes = (size_t)dataSize;
		if( m_data.size() - m_used < bytes )
			growRoom( bytes );
		memset( &m_data[ m_used ], 0, bytes );
		m_used += bytes;
	}

}  // end skip

// ------------------------------------------------------------------------------------------------
/** Entry point for xfering a snapshot */
// ------------------------------------------------------------------------------------------------
void XferSave::xferSnapshot( Snapshot *snapshot )
{

	if( snapshot == NULL )
	{

		DEBUG_CRASH(( "XferSave::xferSnapshot - Invalid parameters\n" ));
		throw XFER_INVALID_PARAMETERS;

	}  // end if

	// run the xfer function of the snapshot
	snapshot->xfer( this );

}  // end xferSnapshot

// ------------------------------------------------------------------------------------------------
/** Save ascii string */
// ------------------------------------------------------------------------------------------------
void XferSave::xferAsciiString( AsciiString *asciiStringData )
{

	// sanity
	if( asciiStringData->getLength() > 255 )
	{

		DEBUG_CRASH(( "XferSave cannot save this unicode string because it's too long.  Change the size of the length header (but be sure to preserve save file compatability\n" ));
		throw XFER_STRING_ERROR;

	}  // end if
	
	// save length of string to follow
	UnsignedByte len = asciiStringData->getLength();
	xferUnsignedByte( &len );

	// save string data
	if( len > 0 )
		xferUser( (void *)asciiStringData->str(), sizeof( Byte ) * len );

}  // end xferAsciiString

// ------------------------------------------------------------------------------------------------
/** Save unicodee string */
// ------------------------------------------------------------------------------------------------
void XferSave::xferUnicodeString( UnicodeString *unicodeStringData )
{
	
	// sanity
	if( unicodeStringData->getLength() > 255 )
	{

		DEBUG_CRASH(( "XferSave cannot save this unicode string because it's too long.  Change the size of the length header (but be sure to preserve save file compatability\n" ));
		throw XFER_STRING_ERROR;

	}  // end if

	// save length of string to follow
	UnsignedByte len = unicodeStringData->getLength();
	xferUnsignedByte( &len );

	// save string data
	if( len > 0 )
		xferUser( (void *)unicodeStringData->str(), sizeof( WideChar ) * len );

}  // end xferUnicodeString

//-------------------------------------------------------------------------------------------------
/** Perform the write operation */
//-------------------------------------------------------------------------------------------------
void XferSave::xferImplementation( void *data, Int dataSize )
{

	// sanity
	DEBUG_ASSERTCRASH( m_fileFP != NULL || m_inMemory, ("XferSave - file pointer for '%s' is NULL\n",
										 m_identifier.str()) );

	// the file is written out on close.  (Multi-Core 32) Into the room after what is written, the small values a
	// save is made of copied by size: a vector insert for each of them was a fifth of a rewind point's writing
	if( dataSize <= 0 )
		return;
	const size_t bytes = (size_t)dataSize;
	if( m_data.size() - m_used < bytes )
		growRoom( bytes );
	char *to = &m_data[ m_used ];
	switch( bytes )
	{
		case 1: *to = *(const char *)data; break;
		case 2: memcpy( to, data, 2 ); break;
		case 4: memcpy( to, data, 4 ); break;
		case 8: memcpy( to, data, 8 ); break;
		case 12: memcpy( to, data, 12 ); break;
		default: memcpy( to, data, bytes ); break;
	}
	m_used += bytes;

}  // end xferImplementation
