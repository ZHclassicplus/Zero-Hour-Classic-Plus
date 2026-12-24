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

// FILE: MirrorMadnessBadgeCodec.h ///////////////////////////////////////////////////////////////
// (2026-12-13 MMB) The Mirror Madness badge's pictures (MirrorMadnessBadge.cpp): the see-through PNG
// renders read, cut to the box that holds them, made premultiplied B,G,R,A for the screen, and kept in
// a file of their own packed with LZ4, so a frame comes back in a few milliseconds instead of the tenth of a
// second a 5120 x 1440 PNG takes to unpack.  Nothing here knows the game: the file including this has
// zlib's and LZ4's headers in before it (the game's ZLib/zlib.h with Z_PREFIX, its LZ4/lz4.h), so it can be
// tried on its own as well.
//
//	The box: the smallest that holds every pixel at least MMB_BOX_ALPHA see-through-ness (5 of 255).  The
//	renders carry a faint noise of 1 to 4 over the whole screen (the merge of the see-through and on-black
//	renders); left outside the box it would change a colour on the screen by a level or two at the most, and
//	it would make every box the whole screen.  Inside the box every pixel is kept exactly as rendered.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef MIRROR_MADNESS_BADGE_CODEC_H
#define MIRROR_MADNESS_BADGE_CODEC_H

#include <string>
#include <vector>
#include <string.h>

namespace MMBadgeCodec
{

enum { BOX_ALPHA = 5 };

/// a picture as the screen gets it: the box of the render it covers, premultiplied B,G,R,A
struct Picture
{
	int sourceWidth;		///< the render's own size
	int sourceHeight;
	int x, y;				///< the box, in the render's pixels
	int width, height;	///< 0 x 0: nothing in it to draw
	std::vector< unsigned char > bgra;		///< width * height * 4

	Picture() : sourceWidth( 0 ), sourceHeight( 0 ), x( 0 ), y( 0 ), width( 0 ), height( 0 ) {}
	size_t bytes( void ) const { return bgra.size(); }
};

inline unsigned int bigEndian32( const unsigned char *p )
{
	return ( (unsigned int)p[ 0 ] << 24 ) | ( (unsigned int)p[ 1 ] << 16 ) | ( (unsigned int)p[ 2 ] << 8 ) | (unsigned int)p[ 3 ];
}

/// a PNG's bytes (8 bits a channel, RGBA or RGB, not interlaced) as straight R,G,B,A rows
inline bool decodePng( const unsigned char *data, size_t size, int &width, int &height,
	std::vector< unsigned char > &rgba, std::string &why )
{
	static const unsigned char SIGNATURE[ 8 ] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
	width = height = 0;
	if( size < 8 + 25 || memcmp( data, SIGNATURE, 8 ) != 0 )
	{
		why = "not a PNG";
		return false;
	}
	size_t at = 8;
	int channels = 0;
	std::vector< unsigned char > raw;			// filter byte + row, row after row
	size_t rowBytes = 0;
	z_stream stream;
	memset( &stream, 0, sizeof( stream ) );
	bool streamOpen = false, ended = false, usingSpare = false;
	unsigned char spare[ 64 ];
	while( at + 12 <= size )
	{
		const unsigned int length = bigEndian32( data + at );
		const unsigned char *type = data + at + 4;
		const unsigned char *body = data + at + 8;
		if( (size_t)length > size - at - 12 )
		{
			why = "a chunk runs past the end of the file";
			break;
		}
		if( memcmp( type, "IHDR", 4 ) == 0 )
		{
			if( length < 13 )
			{
				why = "short IHDR";
				break;
			}
			width = (int)bigEndian32( body );
			height = (int)bigEndian32( body + 4 );
			const int depth = body[ 8 ], colour = body[ 9 ], interlace = body[ 12 ];
			if( depth != 8 || ( colour != 6 && colour != 2 ) || interlace != 0 || width <= 0 || height <= 0
				|| width > 16384 || height > 16384 )
			{
				why = "not 8-bit RGBA or RGB without interlacing";
				break;
			}
			channels = colour == 6 ? 4 : 3;
			rowBytes = (size_t)width * channels;
			raw.resize( ( rowBytes + 1 ) * (size_t)height );
			if( inflateInit( &stream ) != Z_OK )
			{
				why = "zlib would not start";
				break;
			}
			streamOpen = true;
			stream.next_out = &raw[ 0 ];
			stream.avail_out = (unsigned int)raw.size();
		}
		else if( memcmp( type, "IDAT", 4 ) == 0 )
		{
			if( !streamOpen )
			{
				why = "IDAT before IHDR";
				break;
			}
			if( !ended && length > 0 )
			{
				stream.next_in = (unsigned char *)body;
				stream.avail_in = length;
			}
			while( !ended && stream.avail_in > 0 )
			{
				if( stream.avail_out == 0 )
				{
					// every row is in: what is left can only be the stream's own end
					if( usingSpare )
					{
						why = "more picture data than the picture holds";
						break;
					}
					stream.next_out = spare;
					stream.avail_out = sizeof( spare );
					usingSpare = true;
				}
				const int result = inflate( &stream, Z_NO_FLUSH );
				if( result == Z_STREAM_END )
					ended = true;
				else if( result != Z_OK )
					why = "the picture's data does not unpack";
				if( !why.empty() )
					break;
			}
			stream.avail_in = 0;
			if( !why.empty() )
				break;
		}
		else if( memcmp( type, "IEND", 4 ) == 0 )
			break;
		at += 12 + (size_t)length;
	}
	const size_t filled = streamOpen ? (size_t)stream.total_out : 0;
	if( streamOpen )
		inflateEnd( &stream );
	if( !why.empty() )
		return false;
	if( channels == 0 )
	{
		why = "no IHDR";
		return false;
	}
	if( filled != raw.size() )
	{
		why = filled < raw.size() ? "the picture's data ends early" : "more picture data than the picture holds";
		return false;
	}

	// the rows' filters undone in place (PNG's five, with the pixel to the left a whole pixel back)
	const int bpp = channels;
	unsigned char *previous = NULL;
	for( int y = 0; y < height; ++y )
	{
		unsigned char *row = &raw[ (size_t)y * ( rowBytes + 1 ) ];
		const int filter = row[ 0 ];
		unsigned char *p = row + 1;
		const unsigned char *up = previous;
		switch( filter )
		{
			case 0:
				break;
			case 1:
				for( size_t i = bpp; i < rowBytes; ++i )
					p[ i ] = (unsigned char)( p[ i ] + p[ i - bpp ] );
				break;
			case 2:
				if( up != NULL )
					for( size_t i = 0; i < rowBytes; ++i )
						p[ i ] = (unsigned char)( p[ i ] + up[ i ] );
				break;
			case 3:
				for( size_t i = 0; i < rowBytes; ++i )
				{
					const int left = i >= (size_t)bpp ? p[ i - bpp ] : 0;
					const int above = up != NULL ? up[ i ] : 0;
					p[ i ] = (unsigned char)( p[ i ] + ( ( left + above ) >> 1 ) );
				}
				break;
			case 4:
				for( size_t i = 0; i < rowBytes; ++i )
				{
					const int a = i >= (size_t)bpp ? p[ i - bpp ] : 0;
					const int b = up != NULL ? up[ i ] : 0;
					const int c = ( i >= (size_t)bpp && up != NULL ) ? up[ i - bpp ] : 0;
					const int estimate = a + b - c;
					const int pa = estimate > a ? estimate - a : a - estimate;
					const int pb = estimate > b ? estimate - b : b - estimate;
					const int pc = estimate > c ? estimate - c : c - estimate;
					const int pick = ( pa <= pb && pa <= pc ) ? a : ( pb <= pc ? b : c );
					p[ i ] = (unsigned char)( p[ i ] + pick );
				}
				break;
			default:
				why = "a row with a filter PNG has not got";
				return false;
		}
		previous = p;
	}

	rgba.resize( (size_t)width * height * 4 );
	for( int y = 0; y < height; ++y )
	{
		const unsigned char *p = &raw[ (size_t)y * ( rowBytes + 1 ) + 1 ];
		unsigned char *out = &rgba[ (size_t)y * width * 4 ];
		if( channels == 4 )
			memcpy( out, p, (size_t)width * 4 );
		else
			for( int x = 0; x < width; ++x, p += 3, out += 4 )
			{
				out[ 0 ] = p[ 0 ];
				out[ 1 ] = p[ 1 ];
				out[ 2 ] = p[ 2 ];
				out[ 3 ] = 255;
			}
	}
	return true;
}

/// x * a / 255, rounded, for a colour made premultiplied
inline unsigned char premultiplied( unsigned int colour, unsigned int alpha )
{
	const unsigned int t = colour * alpha + 128;
	return (unsigned char)( ( t + ( t >> 8 ) ) >> 8 );
}

/// the box of pixels at least BOX_ALPHA, premultiplied B,G,R,A
inline void boxAndPremultiply( const std::vector< unsigned char > &rgba, int width, int height, Picture &out )
{
	out.sourceWidth = width;
	out.sourceHeight = height;
	int x0 = width, y0 = height, x1 = -1, y1 = -1;
	for( int y = 0; y < height; ++y )
	{
		const unsigned char *a = &rgba[ (size_t)y * width * 4 + 3 ];
		int first = -1, last = -1;
		for( int x = 0; x < width; ++x, a += 4 )
			if( *a >= BOX_ALPHA )
			{
				if( first < 0 )
					first = x;
				last = x;
			}
		if( first < 0 )
			continue;
		if( first < x0 ) x0 = first;
		if( last > x1 ) x1 = last;
		if( y < y0 ) y0 = y;
		y1 = y;
	}
	if( x1 < 0 )
	{
		out.x = out.y = out.width = out.height = 0;
		out.bgra.clear();
		return;
	}
	out.x = x0;
	out.y = y0;
	out.width = x1 - x0 + 1;
	out.height = y1 - y0 + 1;
	out.bgra.resize( (size_t)out.width * out.height * 4 );
	for( int y = 0; y < out.height; ++y )
	{
		const unsigned char *in = &rgba[ ( (size_t)( y + y0 ) * width + x0 ) * 4 ];
		unsigned char *to = &out.bgra[ (size_t)y * out.width * 4 ];
		for( int x = 0; x < out.width; ++x, in += 4, to += 4 )
		{
			const unsigned int a = in[ 3 ];
			to[ 0 ] = premultiplied( in[ 2 ], a );
			to[ 1 ] = premultiplied( in[ 1 ], a );
			to[ 2 ] = premultiplied( in[ 0 ], a );
			to[ 3 ] = (unsigned char)a;
		}
	}
}

/// the file a picture is kept in: what it was made from (the PNG's size and time, so a new render is
/// seen), the box, and the B,G,R,A rows packed with LZ4
struct FileHead
{
	char magic[ 8 ];								///< "MMBADGE1"
	unsigned int headBytes;
	unsigned int boxAlpha;
	unsigned long long sourceBytes;
	unsigned long long sourceTime;
	int sourceWidth, sourceHeight;
	int x, y, width, height;
	unsigned int rawBytes;
	unsigned int packedBytes;
};

inline bool packPicture( const Picture &picture, unsigned long long sourceBytes, unsigned long long sourceTime,
	std::vector< unsigned char > &file )
{
	FileHead head;
	memset( &head, 0, sizeof( head ) );
	memcpy( head.magic, "MMBADGE1", 8 );
	head.headBytes = sizeof( FileHead );
	head.boxAlpha = BOX_ALPHA;
	head.sourceBytes = sourceBytes;
	head.sourceTime = sourceTime;
	head.sourceWidth = picture.sourceWidth;
	head.sourceHeight = picture.sourceHeight;
	head.x = picture.x;
	head.y = picture.y;
	head.width = picture.width;
	head.height = picture.height;
	head.rawBytes = (unsigned int)picture.bgra.size();
	const int bound = picture.bgra.empty() ? 0 : LZ4_compressBound( (int)picture.bgra.size() );
	file.resize( sizeof( FileHead ) + (size_t)bound );
	int packed = 0;
	if( !picture.bgra.empty() )
	{
		packed = LZ4_compress_default( (const char *)&picture.bgra[ 0 ], (char *)&file[ sizeof( FileHead ) ],
			(int)picture.bgra.size(), bound );
		if( packed <= 0 )
			return false;
	}
	head.packedBytes = (unsigned int)packed;
	memcpy( &file[ 0 ], &head, sizeof( head ) );
	file.resize( sizeof( FileHead ) + (size_t)packed );
	return true;
}

/// the head alone: is this file of that PNG as it is now
inline bool fileIsOf( const unsigned char *file, size_t size, unsigned long long sourceBytes, unsigned long long sourceTime )
{
	if( size < sizeof( FileHead ) )
		return false;
	FileHead head;
	memcpy( &head, file, sizeof( head ) );
	return memcmp( head.magic, "MMBADGE1", 8 ) == 0 && head.headBytes == sizeof( FileHead ) && head.boxAlpha == BOX_ALPHA
		&& head.sourceBytes == sourceBytes && head.sourceTime == sourceTime;
}

inline bool unpackPicture( const unsigned char *file, size_t size, unsigned long long sourceBytes,
	unsigned long long sourceTime, Picture &picture )
{
	if( !fileIsOf( file, size, sourceBytes, sourceTime ) )
		return false;
	FileHead head;
	memcpy( &head, file, sizeof( head ) );
	if( head.width < 0 || head.height < 0 || head.rawBytes != (unsigned int)head.width * (unsigned int)head.height * 4u
		|| (size_t)head.packedBytes != size - sizeof( FileHead ) )
		return false;
	picture.sourceWidth = head.sourceWidth;
	picture.sourceHeight = head.sourceHeight;
	picture.x = head.x;
	picture.y = head.y;
	picture.width = head.width;
	picture.height = head.height;
	picture.bgra.resize( head.rawBytes );
	if( head.rawBytes == 0 )
		return true;
	const int got = LZ4_decompress_safe( (const char *)file + sizeof( FileHead ), (char *)&picture.bgra[ 0 ],
		(int)head.packedBytes, (int)head.rawBytes );
	return got == (int)head.rawBytes;
}

}	// namespace MMBadgeCodec

#endif // MIRROR_MADNESS_BADGE_CODEC_H
