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

// FILE: MirrorMadnessBadgeSmall.h ////////////////////////////////////////////////////////////////
// (G448, 2026-12-23) The Mirror Madness badge's pictures as the game goes out with them.  The renders are 1,274 PNGs of 5120 x 1440, 5.9 GB,
// and every player's PC made four more of them, unpacked, before the badge ran.  Here each is a file of its own of about half a megabyte: the
// box of the picture that has something in it, its premultiplied colours as one JPEG with a colour for every pixel, and its see-through-ness as a
// second, grey one.  Windows reads and writes both itself (its imaging library, wincodec.h), so the game carries nothing new for it, and a
// picture is ready in some thirty milliseconds on one of the badge's threads, which begin a dozen pictures ahead.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef MIRROR_MADNESS_BADGE_SMALL_H
#define MIRROR_MADNESS_BADGE_SMALL_H

#include "MirrorMadnessBadgeCodec.h"

namespace MMBadgeSmall
{

const float QUALITY = 0.96f;		///< of both JPEGs: a level off on average, some twenty at a hard edge's worst pixel

/// what the file begins with; the colours' JPEG and the see-through-ness' follow it
struct Head
{
	char magic[ 8 ];								///< "MMBADGE2"
	unsigned int headBytes;
	unsigned int boxAlpha;
	unsigned long long sourceBytes;		///< the PNG it was made from: its size and its time, so that a new render is seen
	unsigned long long sourceTime;
	int sourceWidth, sourceHeight;
	int x, y, width, height;
	unsigned int colourBytes;
	unsigned int alphaBytes;
};

inline bool readHead( const std::vector< unsigned char > &file, Head &head )
{
	if( file.size() < sizeof( Head ) )
		return false;
	memcpy( &head, &file[ 0 ], sizeof( head ) );
	return memcmp( head.magic, "MMBADGE2", 8 ) == 0 && head.headBytes == sizeof( Head ) && head.boxAlpha == (unsigned int)MMBadgeCodec::BOX_ALPHA
		&& head.width >= 0 && head.height >= 0 && head.width <= 16384 && head.height <= 16384;
}

const GUID CLASS_FACTORY = { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } };
const GUID IID_FACTORY = { 0xec5ec8a9, 0xc395, 0x4314, { 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70 } };
const GUID CONTAINER_JPEG = { 0x19e4a5aa, 0x5662, 0x4fc5, { 0xa0, 0xc0, 0x17, 0x58, 0x02, 0x8e, 0x10, 0x57 } };
const GUID FORMAT_BGR = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0c } };
const GUID FORMAT_GREY = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x08 } };

/// Windows' imaging library, one for each thread that uses it (made and let go of on that thread)
class Library
{
public:
	Library() : m_factory( NULL ), m_com( false )
	{
		m_com = SUCCEEDED( CoInitializeEx( NULL, COINIT_MULTITHREADED ) );
		if( FAILED( CoCreateInstance( CLASS_FACTORY, NULL, CLSCTX_INPROC_SERVER, IID_FACTORY, (void **)&m_factory ) ) )
			m_factory = NULL;
	}
	~Library()
	{
		if( m_factory != NULL )
			m_factory->Release();
		if( m_com )
			CoUninitialize();
	}

	/// a JPEG's rows, three bytes a pixel (blue, green, red) or one when it is a grey one
	bool read( const unsigned char *jpeg, unsigned int bytes, int width, int height, bool grey, std::vector< unsigned char > &rows )
	{
		if( m_factory == NULL || bytes == 0 )
			return false;
		const unsigned int pitch = (unsigned int)width * ( grey ? 1 : 3 );
		rows.resize( (size_t)pitch * height );
		IWICStream *stream = NULL;
		IWICBitmapDecoder *decoder = NULL;
		IWICBitmapFrameDecode *picture = NULL;
		IWICFormatConverter *converter = NULL;
		UINT w = 0, h = 0;
		const bool ok = SUCCEEDED( m_factory->CreateStream( &stream ) )
			&& SUCCEEDED( stream->InitializeFromMemory( const_cast< BYTE * >( jpeg ), bytes ) )
			&& SUCCEEDED( m_factory->CreateDecoderFromStream( stream, NULL, WICDecodeMetadataCacheOnDemand, &decoder ) )
			&& SUCCEEDED( decoder->GetFrame( 0, &picture ) )
			&& SUCCEEDED( picture->GetSize( &w, &h ) ) && (int)w == width && (int)h == height
			&& SUCCEEDED( m_factory->CreateFormatConverter( &converter ) )
			&& SUCCEEDED( converter->Initialize( picture, grey ? FORMAT_GREY : FORMAT_BGR, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom ) )
			&& SUCCEEDED( converter->CopyPixels( NULL, pitch, (UINT)rows.size(), &rows[ 0 ] ) );
		if( converter != NULL ) converter->Release();
		if( picture != NULL ) picture->Release();
		if( decoder != NULL ) decoder->Release();
		if( stream != NULL ) stream->Release();
		return ok;
	}

	/// rows made a JPEG and put behind what `file` holds
	bool write( std::vector< unsigned char > &rows, int width, int height, bool grey, std::vector< unsigned char > &file )
	{
		if( m_factory == NULL )
			return false;
		const unsigned int pitch = (unsigned int)width * ( grey ? 1 : 3 );
		IStream *stream = NULL;
		IWICBitmapEncoder *encoder = NULL;
		IWICBitmapFrameEncode *picture = NULL;
		IPropertyBag2 *options = NULL;
		WICPixelFormatGUID format = grey ? FORMAT_GREY : FORMAT_BGR;
		bool ok = SUCCEEDED( CreateStreamOnHGlobal( NULL, TRUE, &stream ) )
			&& SUCCEEDED( m_factory->CreateEncoder( CONTAINER_JPEG, NULL, &encoder ) )
			&& SUCCEEDED( encoder->Initialize( stream, WICBitmapEncoderNoCache ) )
			&& SUCCEEDED( encoder->CreateNewFrame( &picture, &options ) )
			&& setOption( options, L"ImageQuality", VT_R4, QUALITY, 0 )
			&& ( grey || setOption( options, L"JpegYCrCbSubsampling", VT_UI1, 0.0f, (unsigned char)WICJpegYCrCbSubsampling444 ) )
			&& SUCCEEDED( picture->Initialize( options ) )
			&& SUCCEEDED( picture->SetSize( (UINT)width, (UINT)height ) )
			&& SUCCEEDED( picture->SetPixelFormat( &format ) ) && memcmp( &format, grey ? &FORMAT_GREY : &FORMAT_BGR, sizeof( format ) ) == 0
			&& SUCCEEDED( picture->WritePixels( (UINT)height, pitch, (UINT)rows.size(), &rows[ 0 ] ) )
			&& SUCCEEDED( picture->Commit() )
			&& SUCCEEDED( encoder->Commit() );
		if( options != NULL ) options->Release();
		if( picture != NULL ) picture->Release();
		if( encoder != NULL ) encoder->Release();
		STATSTG state;
		memset( &state, 0, sizeof( state ) );
		HGLOBAL memory = NULL;
		ok = ok && SUCCEEDED( stream->Stat( &state, STATFLAG_NONAME ) ) && SUCCEEDED( GetHGlobalFromStream( stream, &memory ) );
		const void *bytes = ok ? GlobalLock( memory ) : NULL;
		if( bytes != NULL )
		{
			const size_t at = file.size();
			file.resize( at + (size_t)state.cbSize.QuadPart );
			memcpy( &file[ at ], bytes, (size_t)state.cbSize.QuadPart );
			GlobalUnlock( memory );
		}
		if( stream != NULL ) stream->Release();
		return bytes != NULL;
	}

private:
	static bool setOption( IPropertyBag2 *options, const wchar_t *name, VARTYPE type, float number, unsigned char choice )
	{
		if( options == NULL )
			return false;
		PROPBAG2 option;
		memset( &option, 0, sizeof( option ) );
		option.pstrName = const_cast< wchar_t * >( name );
		VARIANT value;
		VariantInit( &value );
		value.vt = type;
		if( type == VT_R4 )
			value.fltVal = number;
		else
			value.bVal = choice;
		return SUCCEEDED( options->Write( 1, &option, &value ) );
	}

	IWICImagingFactory *m_factory;
	bool m_com;
};

/// a picture's own small file
inline bool pack( Library &library, const MMBadgeCodec::Picture &picture, unsigned long long sourceBytes, unsigned long long sourceTime, std::vector< unsigned char > &file )
{
	Head head;
	memset( &head, 0, sizeof( head ) );
	memcpy( head.magic, "MMBADGE2", 8 );
	head.headBytes = sizeof( Head );
	head.boxAlpha = MMBadgeCodec::BOX_ALPHA;
	head.sourceBytes = sourceBytes;
	head.sourceTime = sourceTime;
	head.sourceWidth = picture.sourceWidth;
	head.sourceHeight = picture.sourceHeight;
	head.x = picture.x;
	head.y = picture.y;
	head.width = picture.width;
	head.height = picture.height;
	file.resize( sizeof( Head ) );
	const size_t pixels = (size_t)picture.width * picture.height;
	if( pixels > 0 )
	{
		std::vector< unsigned char > colours( pixels * 3 ), alphas( pixels );
		const unsigned char *in = &picture.bgra[ 0 ];
		for( size_t i = 0; i < pixels; ++i, in += 4 )
		{
			colours[ i * 3 ] = in[ 0 ];
			colours[ i * 3 + 1 ] = in[ 1 ];
			colours[ i * 3 + 2 ] = in[ 2 ];
			alphas[ i ] = in[ 3 ];
		}
		if( !library.write( colours, picture.width, picture.height, false, file ) )
			return false;
		head.colourBytes = (unsigned int)( file.size() - sizeof( Head ) );
		if( !library.write( alphas, picture.width, picture.height, true, file ) )
			return false;
		head.alphaBytes = (unsigned int)( file.size() - sizeof( Head ) ) - head.colourBytes;
	}
	memcpy( &file[ 0 ], &head, sizeof( head ) );
	return true;
}

inline bool unpack( Library &library, const std::vector< unsigned char > &file, MMBadgeCodec::Picture &picture )
{
	Head head;
	if( !readHead( file, head ) || (size_t)head.colourBytes + head.alphaBytes != file.size() - sizeof( Head ) )
		return false;
	picture.sourceWidth = head.sourceWidth;
	picture.sourceHeight = head.sourceHeight;
	picture.x = head.x;
	picture.y = head.y;
	picture.width = head.width;
	picture.height = head.height;
	const size_t pixels = (size_t)head.width * head.height;
	picture.bgra.resize( pixels * 4 );
	if( pixels == 0 )
		return true;
	std::vector< unsigned char > colours, alphas;
	if( !library.read( &file[ sizeof( Head ) ], head.colourBytes, head.width, head.height, false, colours )
		|| !library.read( &file[ sizeof( Head ) + head.colourBytes ], head.alphaBytes, head.width, head.height, true, alphas ) )
		return false;
	// what is quite clear and what is quite solid stay so, and no colour is stronger than its own see-through-ness allows
	const unsigned char *colour = &colours[ 0 ], *alpha = &alphas[ 0 ];
	unsigned char *out = &picture.bgra[ 0 ];
	for( size_t i = 0; i < pixels; ++i, colour += 3, ++alpha, out += 4 )
	{
		const unsigned char a = *alpha < 3 ? 0 : *alpha > 252 ? 255 : *alpha;
		out[ 0 ] = colour[ 0 ] < a ? colour[ 0 ] : a;
		out[ 1 ] = colour[ 1 ] < a ? colour[ 1 ] : a;
		out[ 2 ] = colour[ 2 ] < a ? colour[ 2 ] : a;
		out[ 3 ] = a;
	}
	return true;
}

}	// namespace MMBadgeSmall

#endif // MIRROR_MADNESS_BADGE_SMALL_H
