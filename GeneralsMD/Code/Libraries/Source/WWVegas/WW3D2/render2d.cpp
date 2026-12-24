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

 /***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : WW3D                                                         *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/ww3d2/render2d.cpp                           $*
 *                                                                                             *
 *                   $Org Author:: Byon_g                                                                                                                                                                                  $Modtime:: 1/24/01 3:54p                                               $*
 *                                                                                             *
 *                       Author : Kenny Mitchell                                               * 
 *                                                                                             * 
 *                     $Modtime:: 08/05/02 2:40p                                              $*
 *                                                                                             *
 *                    $Revision:: 48                                                          $*
 *                                                                                             *
 * 06/26/02 KM Matrix name change to avoid MAX conflicts                                       *
 * 08/05/02 KM Texture class redesign 
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */

#include "render2d.h"
#include "mutex.h"
#include "ww3d.h"
#include "refcount.h"
#include "font3d.h"
#include "rect.h"
#include "texture.h"
#include "matrix4.h"
#include "matrix3d.h"
#include "dx8wrapper.h"
#include "dx8indexbuffer.h"
#include "dx8vertexbuffer.h"
#include "sortingrenderer.h"
#include "vertmaterial.h"
#include "dx8fvf.h"
#include "dx8caps.h"
#include "wwprofile.h"
#include "wwmemlog.h"
#include "assetmgr.h"
#include "dx11runtime.h"
#include "Lib/Clock.h"
#include <math.h>
#include <string.h>
#include <vector>

//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")

RectClass							Render2DClass::ScreenResolution( 0,0,0,0 );


/*
** Render2DClass
*/
Render2DClass::Render2DClass( TextureClass* tex ) :
	CoordinateScale( 1, 1 ),
	CoordinateOffset( 0, 0 ),
	Texture(0),
	ZValue(0),
	IsHidden( false ),
	IsGrayScale (false),
	Indices(sizeof(PreAllocatedIndices)/sizeof(unsigned short),PreAllocatedIndices),
	Vertices(sizeof(PreAllocatedVertices)/sizeof(Vector2),PreAllocatedVertices),
	UVCoordinates(sizeof(PreAllocatedUVCoordinates)/sizeof(Vector2),PreAllocatedUVCoordinates),
	Colors(sizeof(PreAllocatedColors)/sizeof(unsigned long),PreAllocatedColors)
{
	Set_Texture( tex );	
   Shader = Get_Default_Shader();
	return ;
}

Render2DClass::~Render2DClass()
{
	REF_PTR_RELEASE(Texture);	
}

void	Render2DClass::Set_Screen_Resolution( const RectClass & screen )	
{ 
	ScreenResolution = screen; 
#if 0
	// Fool into pixel doubling  - Byon..
	if ( screen.Width() >= 1280 ) {
		ScreenResolution.Scale( 0.5f );
	}
//	ScreenResolution = RectClass( 0, 0, 800, 600 );
#endif
}

ShaderClass
Render2DClass::Get_Default_Shader( void )
{
	ShaderClass shader;

   shader.Set_Depth_Mask( ShaderClass::DEPTH_WRITE_DISABLE );
	shader.Set_Depth_Compare( ShaderClass::PASS_ALWAYS );	
	shader.Set_Dst_Blend_Func( ShaderClass::DSTBLEND_ONE_MINUS_SRC_ALPHA );
	shader.Set_Src_Blend_Func( ShaderClass::SRCBLEND_SRC_ALPHA );
	shader.Set_Fog_Func( ShaderClass::FOG_DISABLE );
	shader.Set_Primary_Gradient( ShaderClass::GRADIENT_MODULATE );
	shader.Set_Texturing( ShaderClass::TEXTURING_ENABLE );

	return shader;
}

void	Render2DClass::Reset(void)
{
	Vertices.Reset_Active();
	UVCoordinates.Reset_Active();
	Colors.Reset_Active();
	Indices.Reset_Active();

	Update_Bias(); // Keep the bias updated
}

void Render2DClass::Set_Texture(TextureClass* tex)
{
	REF_PTR_SET(Texture,tex);	
}

void Render2DClass::Set_Texture( const char * filename)
{
	TextureClass * tex = WW3DAssetManager::Get_Instance()->Get_Texture( filename, MIP_LEVELS_1 );
	Set_Texture( tex );
	if ( tex != NULL ) {
		SET_REF_OWNER( tex );
		tex->Release_Ref();
	}
}

/**added for generals to draw disabled button states - MW*/
void Render2DClass::Enable_Grayscale(bool b)
{
	IsGrayScale = b;
}	

void Render2DClass::Enable_Alpha(bool b)
{
	IsGrayScale = false;
	if (b) {
		Shader.Set_Dst_Blend_Func( ShaderClass::DSTBLEND_ONE_MINUS_SRC_ALPHA );
		Shader.Set_Src_Blend_Func( ShaderClass::SRCBLEND_SRC_ALPHA );
	}
	else {
		Shader.Set_Src_Blend_Func( ShaderClass::SRCBLEND_ONE);
		Shader.Set_Dst_Blend_Func( ShaderClass::DSTBLEND_ZERO );
	}
}

void Render2DClass::Enable_Additive(bool b)
{
	IsGrayScale = false;

	if (b) {
		Shader.Set_Dst_Blend_Func( ShaderClass::DSTBLEND_ONE );
		Shader.Set_Src_Blend_Func( ShaderClass::SRCBLEND_ONE );
	}
	else {
		Shader.Set_Src_Blend_Func( ShaderClass::SRCBLEND_ONE);
		Shader.Set_Dst_Blend_Func( ShaderClass::DSTBLEND_ZERO );
	}
}

void Render2DClass::Enable_Texturing(bool b)
{
	if (b) {
		Shader.Set_Texturing( ShaderClass::TEXTURING_ENABLE );
	}
	else {
		Shader.Set_Texturing( ShaderClass::TEXTURING_DISABLE );
	}
}

void	Render2DClass::Set_Coordinate_Range( const RectClass & range )
{
	// default range is (-1,1)-(1,-1)
	CoordinateScale.X = 2 / range.Width();
	CoordinateScale.Y = -2 / range.Height();
	CoordinateOffset.X = -(CoordinateScale.X * range.Left) - 1;
	CoordinateOffset.Y = -(CoordinateScale.Y * range.Top) + 1;

	Update_Bias();
}

void	  Render2DClass::Update_Bias( void )
{

	BiasedCoordinateOffset = CoordinateOffset;

	if ( WW3D::Is_Screen_UV_Biased() ) {	// Global bais setting
		Vector2 bais_add( -0.5f ,-0.5f );	// offset by -0.5,-0.5 in pixels

		// Convert from pixels to (-1,1)-(1,-1) units
		bais_add.X = bais_add.X / (Get_Screen_Resolution().Width() * 0.5f);
		bais_add.Y = bais_add.Y / (Get_Screen_Resolution().Height() * -0.5f);

		BiasedCoordinateOffset += bais_add;
	}
}

#if 0
Vector2 Render2DClass::Convert_Vert( const Vector2 & v ) 
{
	Vector2 out;

	// Convert to (-1,1)-(1,-1)
	out.X = v.X * CoordinateScale.X + CoordinateOffset.X;
	out.Y = v.Y * CoordinateScale.Y + CoordinateOffset.Y;

	// Convert to pixels 
	out.X = (out.X + 1.0f) * (Get_Screen_Resolution().Width() * 0.5f);
	out.Y = (out.Y - 1.0f) * (Get_Screen_Resolution().Height() * -0.5f);

	// Round to nearest pixel
	out.X = WWMath::Floor( out.X + 0.5f );
	out.Y = WWMath::Floor( out.Y + 0.5f );

	// Bias
	if ( WW3D::Is_Screen_UV_Biased() ) {	// Global bais setting
		out.X -= 0.5f;
		out.Y -= 0.5f;
	}


	// Convert back to (-1,1)-(1,-1)
	out.X = out.X / (Get_Screen_Resolution().Width() * 0.5f) - 1.0f;
	out.Y = out.Y / (Get_Screen_Resolution().Height() * -0.5f) + 1.0f;	

	return out;
}
#else
/*
** Convert Vert must convert from the convention defined by Set_Coordinate_Range
** into the convention (-1,1)-(1,-1), which is needed by the renderer.
// NOPE ** In addition, it rounds all coordinates off to the nearest pixel
** Also, it offsets the coordinates as need for Screen_UV_Bias
*/
void Render2DClass::Convert_Vert( Vector2 & vert_out, const Vector2 & vert_in )
{
	// Convert to (-1,1)-(1,-1)
	vert_out.X = vert_in.X * CoordinateScale.X + BiasedCoordinateOffset.X;
	vert_out.Y = vert_in.Y * CoordinateScale.Y + BiasedCoordinateOffset.Y;
}

void Render2DClass::Convert_Vert( Vector2 & vert_out, float x_in, float y_in )
{
	// Convert to (-1,1)-(1,-1)
	vert_out.X = x_in * CoordinateScale.X + BiasedCoordinateOffset.X;
	vert_out.Y = y_in * CoordinateScale.Y + BiasedCoordinateOffset.Y;
}

#endif

void	Render2DClass::Move( const Vector2 & move )	// Move all verts 
{
	Vector2 scaled_move;
	scaled_move.X = move.X * CoordinateScale.X;
	scaled_move.Y = move.Y * CoordinateScale.Y;
	for ( int i = 0; i < Vertices.Count(); i++ ) {
		Vertices[i] += scaled_move;
	}
}

void	Render2DClass::Force_Alpha( float alpha )		// Force all alphas 
{
	unsigned long a = (unsigned)(WWMath::Clamp( alpha, 0, 1 ) * 255.0f);
	a <<= 24;
	for ( int i = 0; i < Colors.Count(); i++ ) {
		Colors[i] = (Colors[i] & 0x00FFFFFF) | a;
	}
}


void	Render2DClass::Force_Color( int color )		// Force all alphas 
{
	for ( int i = 0; i < Colors.Count(); i++ ) {
		Colors[i] = color;
	}
}


/*
** Internal Add Quad Elements
** Caller must mutex lock
*/
void	Render2DClass::Internal_Add_Quad_Vertices( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3 )
{
	Convert_Vert( *Vertices.Uninitialized_Add(), v0 );
	Convert_Vert( *Vertices.Uninitialized_Add(), v1 );
	Convert_Vert( *Vertices.Uninitialized_Add(), v2 );
	Convert_Vert( *Vertices.Uninitialized_Add(), v3 );
}

void	Render2DClass::Internal_Add_Quad_Vertices( const RectClass & screen )
{
	Convert_Vert( *Vertices.Uninitialized_Add(), screen.Left,  screen.Top );
	Convert_Vert( *Vertices.Uninitialized_Add(), screen.Left,  screen.Bottom );
	Convert_Vert( *Vertices.Uninitialized_Add(), screen.Right, screen.Top );
	Convert_Vert( *Vertices.Uninitialized_Add(), screen.Right, screen.Bottom );

}

void	Render2DClass::Internal_Add_Quad_UVs( const RectClass & uv )
{
	Vector2* uvs;

	uvs=UVCoordinates.Uninitialized_Add();
	uvs->X = uv.Left;		uvs->Y = uv.Top;
	uvs=UVCoordinates.Uninitialized_Add();
	uvs->X = uv.Left;		uvs->Y = uv.Bottom;
	uvs=UVCoordinates.Uninitialized_Add();
	uvs->X = uv.Right;	uvs->Y = uv.Top;
	uvs=UVCoordinates.Uninitialized_Add();
	uvs->X = uv.Right;	uvs->Y = uv.Bottom;	

}

void	Render2DClass::Internal_Add_Quad_Colors( unsigned long color )
{
	unsigned long* colors;

	colors=Colors.Uninitialized_Add();
	*colors=color;
	colors=Colors.Uninitialized_Add();
	*colors=color;
	colors=Colors.Uninitialized_Add();
	*colors=color;
	colors=Colors.Uninitialized_Add();
	*colors=color;
}

void	Render2DClass::Internal_Add_Quad_VColors( unsigned long color1, unsigned long color2 )
{
	unsigned long* colors;

	colors=Colors.Uninitialized_Add();
	*colors=color1;
	colors=Colors.Uninitialized_Add();
	*colors=color2;
	colors=Colors.Uninitialized_Add();
	*colors=color1;
	colors=Colors.Uninitialized_Add();
	*colors=color2;

}

void	Render2DClass::Internal_Add_Quad_HColors( unsigned long color1, unsigned long color2 )
{
	unsigned long* colors;

	colors=Colors.Uninitialized_Add();
	*colors=color1;
	colors=Colors.Uninitialized_Add();
	*colors=color1;
	colors=Colors.Uninitialized_Add();
	*colors=color2;
	colors=Colors.Uninitialized_Add();
	*colors=color2;
}


void	Render2DClass::Internal_Add_Quad_Indicies( int start_vert_index, bool backfaced )
{
	unsigned short * indices;
	
	if (backfaced ^ (CoordinateScale.X * CoordinateScale.Y > 0)) {
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 1;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 0;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 2;

		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 1;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 2;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 3;
	} else {
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 0;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 1;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 2;

		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 2;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 1;
		indices=Indices.Uninitialized_Add();
		*indices = start_vert_index + 3;
	}

}


void	Render2DClass::Add_Quad( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( v0, v1, v2, v3 );
	Internal_Add_Quad_UVs( uv );
	Internal_Add_Quad_Colors( color );
}

void	Render2DClass::Add_Quad_Backfaced( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long color )
{
	Internal_Add_Quad_Indicies( Vertices.Count(), true );
	Internal_Add_Quad_Vertices( v0, v1, v2, v3 );
	Internal_Add_Quad_UVs( uv );
	Internal_Add_Quad_Colors( color );
}

void	Render2DClass::Add_Quad_VGradient( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long top_color, unsigned long bottom_color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( v0, v1, v2, v3 );
	Internal_Add_Quad_UVs( uv );
	Internal_Add_Quad_VColors( top_color, bottom_color );
}

void	Render2DClass::Add_Quad_HGradient( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long left_color, unsigned long right_color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( v0, v1, v2, v3 );
	Internal_Add_Quad_UVs( uv );
	Internal_Add_Quad_HColors( left_color, right_color );
}


void	Render2DClass::Add_Quad_VGradient( const RectClass & screen, unsigned long top_color, unsigned long bottom_color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( screen );
	Internal_Add_Quad_UVs( RectClass( 0,0,1,1 ) );
	Internal_Add_Quad_VColors( top_color, bottom_color );
}

void	Render2DClass::Add_Quad_HGradient( const RectClass & screen, unsigned long left_color, unsigned long right_color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( screen );
	Internal_Add_Quad_UVs( RectClass( 0,0,1,1 ) );
	Internal_Add_Quad_HColors( left_color, right_color );
}


void	Render2DClass::Add_Quad( const RectClass & screen, const RectClass & uv, unsigned long color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( screen );
	Internal_Add_Quad_UVs( uv );
	Internal_Add_Quad_Colors( color );
}

void	Render2DClass::Add_Quad( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, unsigned long color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( v0, v1, v2, v3 );
	Internal_Add_Quad_UVs( RectClass( 0,0,1,1 ) );
	Internal_Add_Quad_Colors( color );
}

void	Render2DClass::Add_Quad( const RectClass & screen, unsigned long color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( screen );
	Internal_Add_Quad_UVs( RectClass( 0,0,1,1 ) );
	Internal_Add_Quad_Colors( color );
}

/*
** Add Tri
*/
void	Render2DClass::Add_Tri( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & uv0, const Vector2 & uv1, const Vector2 & uv2, unsigned long color )
{
	int old_vert_count = Vertices.Count();

	// Add the verticies (translated to new coordinates)
#if 0
	Vertices.Add( Convert_Vert( v0 ), new_vert_count );
	Vertices.Add( Convert_Vert( v1 ), new_vert_count );
	Vertices.Add( Convert_Vert( v2 ), new_vert_count );
#else
	Convert_Vert( *Vertices.Uninitialized_Add(), v0 );
	Convert_Vert( *Vertices.Uninitialized_Add(), v1 );
	Convert_Vert( *Vertices.Uninitialized_Add(), v2 );
	
#endif

	// Add the uv coordinates

	*UVCoordinates.Uninitialized_Add()=uv0;
	*UVCoordinates.Uninitialized_Add()=uv1;
	*UVCoordinates.Uninitialized_Add()=uv2;

	// Add the colors
	*Colors.Uninitialized_Add()=color;
	*Colors.Uninitialized_Add()=color;
	*Colors.Uninitialized_Add()=color;

	// Add the faces
	*Indices.Uninitialized_Add()=old_vert_count + 0;
	*Indices.Uninitialized_Add()=old_vert_count + 1;
	*Indices.Uninitialized_Add()=old_vert_count + 2;

}

void	Render2DClass::Add_Line( const Vector2 & a, const Vector2 & b, float width, unsigned long color )
{
	Add_Line( a, b, width, RectClass( 0,0,1,1 ), color );
}

void	Render2DClass::Add_Line( const Vector2 & a, const Vector2 & b, float width, const RectClass & uv, unsigned long color )
{
	Vector2	corner_offset = a - b;				// get line relative to b
	float temp = corner_offset.X;					// Rotate 90
	corner_offset.X = corner_offset.Y;
	corner_offset.Y = -temp;
	corner_offset.Normalize();						// scale to length width/2
	corner_offset *= width / 2;

	Add_Quad( a - corner_offset, a + corner_offset, b - corner_offset, b + corner_offset, uv, color );
	//Add_Quad_HGradient(RectClass( a.X -corner_offset.X ,a.Y,b.X,b.Y ), color, color2);
	//Add_Quad_HGradient( const RectClass & screen, unsigned long left_color, unsigned long right_color );
}


void	Render2DClass::Add_Line( const Vector2 & a, const Vector2 & b, float width, unsigned long color, unsigned long color2 )
{
	Add_Line( a, b, width, RectClass( 0,0,1,1 ), color, color2 );
}

void Render2DClass::Add_Line( const Vector2 & a, const Vector2 & b, float width, const RectClass & uv, unsigned long color , unsigned long color2)
{
	Vector2	corner_offset = a - b;				// get line relative to b
	float temp = corner_offset.X;					// Rotate 90
	corner_offset.X = corner_offset.Y;
	corner_offset.Y = -temp;
	corner_offset.Normalize();						// scale to length width/2
	corner_offset *= width / 2;

	Add_Quad_HGradient( a - corner_offset, a + corner_offset, b - corner_offset, b + corner_offset, uv, color,color2);
	//Add_Quad_HGradient(RectClass( a.X -corner_offset.X ,a.Y,b.X,b.Y ), color, color2);
}


void	Render2DClass::Add_Rect( const RectClass & rect, float border_width, uint32 border_color, uint32 fill_color )
{
	//
	//	First add the outline
	//
	if( border_width > 0 )
	Add_Outline( rect, border_width, border_color );

	//
	//	Next, fill the contents
	//
	RectClass fill_rect = rect;
	if( border_width > 0 )
	{
		fill_rect.Left += border_width + 1;
		fill_rect.Top += border_width + 1;
		fill_rect.Right	-= border_width - 1;
		fill_rect.Bottom	-= border_width - 1;
	}
	Add_Quad (fill_rect, fill_color);
	return ;
}

void	Render2DClass::Add_Outline( const RectClass & rect, float width, unsigned long color )
{
	Add_Outline( rect, width, RectClass( 0,0,1,1 ), color );
}

void	Render2DClass::Add_Outline( const RectClass & rect, float width, const RectClass & uv, unsigned long color )
{
	//
	//	Pretty straight forward, simply add the four side of the rectangle as lines.
	//
	/** @todo colin, I had to tweak these to get precise line drawing, as we want
	the UV bias on, but it just isn't lining up */
	Add_Line (Vector2 (rect.Left + 1, rect.Bottom),	Vector2 (rect.Left + 1, rect.Top + 1),		width, color);
	Add_Line (Vector2 (rect.Left, rect.Top + 1),		Vector2 (rect.Right - 1, rect.Top + 1),			width, color);
	Add_Line (Vector2 (rect.Right, rect.Top),		Vector2 (rect.Right, rect.Bottom - 1),		width, color);
	Add_Line (Vector2 (rect.Right, rect.Bottom),	Vector2 (rect.Left + 1, rect.Bottom),	width, color);	
}

/// special case added to draw grayscale non-alpha blended images.
static void Set_Gray_Scale_States(void)
{
	DX8Wrapper::Set_Shader(ShaderClass::_PresetOpaqueShader);
	DX8Wrapper::Apply_Render_State_Changes();	//force update of all regular W3D states.
	if (DX8Wrapper::Get_Current_Caps()->Support_Dot3())
	{	//Override W3D states with customizations for grayscale
		DX8Wrapper::Set_DX8_Render_State(D3DRS_TEXTUREFACTOR, 0x80A5CA8E);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG0, D3DTA_TFACTOR | D3DTA_ALPHAREPLICATE);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG2, D3DTA_TFACTOR | D3DTA_ALPHAREPLICATE);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLOROP, D3DTOP_MULTIPLYADD);

		DX8Wrapper::Set_DX8_Texture_Stage_State( 1, D3DTSS_COLORARG1, D3DTA_CURRENT);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 1, D3DTSS_COLORARG2, D3DTA_TFACTOR);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 1, D3DTSS_COLOROP, D3DTOP_DOTPRODUCT3);
	}
	else
	{	//doesn't have DOT3 blend mode so fake it another way.
		DX8Wrapper::Set_DX8_Render_State(D3DRS_TEXTUREFACTOR, 0x60606060);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
	}
}

/* (G246) The queue.  In a big match the interface is a few hundred texts and pictures, and each was a draw of its own, its few corners
	 written into the dynamic buffers under two locks of their own: a twelfth of all that the main thread did for a picture.  Laid by,
	 they are written under one lock, and one draw carries every row of pieces with the same texture and shader.  They come in the order
	 they were asked for, so the picture is the same. */
struct Queued2DRun
{
	TextureClass * Texture;			// holds a reference
	ShaderClass Shader;
	unsigned FirstIndex;
	unsigned IndexCount;
};
static const unsigned QUEUE_2D_MOST = 60000;		// the dynamic buffers count in sixteen bits
/// (G416) what grows by some of these is not wiped first: every one is written
struct Queued2DCorner : public VertexFormatXYZNDUV2
{
	Queued2DCorner(void) {}
};
static_assert(sizeof(Queued2DCorner) == sizeof(VertexFormatXYZNDUV2), "they go to the card as they are");
static std::vector<Queued2DCorner> Queue2DVertices;
static std::vector<unsigned short> Queue2DIndices;
static std::vector<Queued2DRun> Queue2DRuns;
static bool Queue2DOpen = false;

/* (G377) What was laid by ahead of its turn, in parts. */
struct Ahead2DPart
{
	std::vector<Queued2DCorner> Vertices;
	std::vector<unsigned short> Indices;
	std::vector<Queued2DRun> Runs;
	std::vector<TextureClass *> Spare;		// (G416) references that the joining left over
	bool Joined = false;
};
static std::vector<Ahead2DPart> Ahead2DParts;		// more than there are now: they keep their room
static int Ahead2DCount = 0;
static bool Queue2DAhead = false;			// what is laid by goes to them
static bool Ahead2DSpoiled = false;
static bool Queue2DJoined = false;		// the queue holds a part, which was joined already

bool TheRender2DWaits = false;				// dx8wrapper.h
unsigned TheRender2DFlushes = 0;			///< how often the queue was drawn, for the log of a test run

void Render2D_Draw_Waiting(void)
{
	Render2DClass::Draw_Queue();
}

/* (G269) The kept picture (render2d.h). */
static Render2DKeptClass * Keeping2D = NULL;
static unsigned Keeping2DOurs = 0;			// how many of the wrapper's draws since Begin_Keeping came through here
static unsigned Keeping2DSince = 0;		// the wrapper's count then
static bool Keeping2DOnly = false;		// (G435) nothing is drawn while it is kept

Render2DKeptClass::Render2DKeptClass(void) : Good(false), Filled(false), Turn(0)
{
	VertexBuffers[0] = VertexBuffers[1] = NULL;
	IndexBuffers[0][0] = IndexBuffers[0][1] = IndexBuffers[1][0] = IndexBuffers[1][1] = NULL;
	IndicesFilled[0] = IndicesFilled[1] = false;
}

Render2DKeptClass::~Render2DKeptClass(void)
{
	Forget();
}

void Render2DKeptClass::Drop_Runs(void)
{
	for (size_t index = 0; index < Runs.size(); ++index) {
		REF_PTR_RELEASE(Runs[index].Texture);
	}
	Runs.clear();
	Joined.clear();
	JoinedIndices.clear();
	Owns.clear();
	OwnBoxes.clear();
	Vertices.clear();
	Indices.clear();
	Good = false;
	Filled = false;
	IndicesFilled[0] = IndicesFilled[1] = false;
}

void Render2DKeptClass::Forget(void)
{
	Drop_Runs();
	for (int index = 0; index < 2; ++index) {
		REF_PTR_RELEASE(VertexBuffers[index]);
		REF_PTR_RELEASE(IndexBuffers[0][index]);
		REF_PTR_RELEASE(IndexBuffers[1][index]);
	}
}

/// Its corners behind those it has; where its first index stands then.  More than one draw can count: no longer good.
unsigned Render2DKeptClass::Take(const VertexFormatXYZNDUV2 * vertices, unsigned vertex_count, const unsigned short * indices, unsigned index_count)
{
	const unsigned first_vertex = (unsigned)Vertices.size();
	const unsigned first_index = (unsigned)Indices.size();
	if (first_vertex + vertex_count > QUEUE_2D_MOST || first_index + index_count > QUEUE_2D_MOST) {
		Good = false;
		return first_index;
	}
	Vertices.insert(Vertices.end(), vertices, vertices + vertex_count);
	Indices.resize(first_index + index_count);
	for (unsigned index = 0; index < index_count; ++index) {
		Indices[first_index + index] = (unsigned short)(first_vertex + indices[index]);
	}
	return first_index;
}

/// The buffers it is drawn from, written once for as often as it is drawn.
bool Render2DKeptClass::Fill_Buffers(bool joined)
{
	const int which = joined ? 1 : 0;
	const std::vector<unsigned short> & from = joined ? JoinedIndices : Indices;
	if (Filled && IndicesFilled[which]) {
		return true;
	}
	if (Vertices.empty() || from.empty()) {
		return false;
	}
	if (!Filled) {
		Turn ^= 1;
		const unsigned vertices = (unsigned)Vertices.size();
		if (VertexBuffers[Turn] == NULL || VertexBuffers[Turn]->Get_Vertex_Count() < vertices) {
			REF_PTR_RELEASE(VertexBuffers[Turn]);
			const unsigned room = ((vertices + vertices / 4 + 1023) & ~1023u);
			VertexBuffers[Turn] = NEW_REF(DX8VertexBufferClass, (dynamic_fvf_type, (unsigned short)(room < QUEUE_2D_MOST ? room : QUEUE_2D_MOST)));
		}
		VertexBufferClass::AppendLockClass lock(VertexBuffers[Turn], 0, vertices);
		if (lock.Get_Vertex_Array() == NULL) {
			return false;
		}
		memcpy(lock.Get_Vertex_Array(), &Vertices[0], vertices * sizeof(VertexFormatXYZNDUV2));
		Filled = true;
	}
	IndexBufferClass * & buffer = IndexBuffers[which][Turn];
	const unsigned indices = (unsigned)from.size();
	if (buffer == NULL || buffer->Get_Index_Count() < indices) {
		REF_PTR_RELEASE(buffer);
		const unsigned room = ((indices + indices / 4 + 1023) & ~1023u);
		buffer = NEW_REF(DX8IndexBufferClass, ((unsigned short)(room < QUEUE_2D_MOST ? room : QUEUE_2D_MOST)));
	}
	IndexBufferClass::AppendLockClass lock(buffer, 0, indices);
	if (lock.Get_Index_Array() == NULL) {
		return false;
	}
	memcpy(lock.Get_Index_Array(), &from[0], indices * sizeof(unsigned short));
	IndicesFilled[which] = true;
	return true;
}

void Render2DClass::Begin_Keeping(Render2DKeptClass * into, bool only)
{
	Draw_Queue();		// not of it
	into->Drop_Runs();
	into->Good = true;
	Keeping2D = into;
	Keeping2DOnly = only;
	Keeping2DOurs = 0;
	Keeping2DSince = DX8Wrapper::Get_Draw_Calls();
}

bool Render2DClass::Is_Keeping(void)
{
	return Keeping2D != NULL;
}

bool Render2DClass::Is_Keeping_Only(void)
{
	return Keeping2D != NULL && Keeping2DOnly;
}

void Render2DClass::Keep_Own(int number, OwnKind kind, const float draws[4], const float reads[4])
{
	if (Keeping2D == NULL) {
		return;
	}
	Draw_Queue();
	Render2DKeptClass::RunStruct run;
	run.Texture = NULL;
	run.FirstIndex = 0;
	run.IndexCount = 1;
	run.Own = (int)Keeping2D->Owns.size();
	run.Kind = kind;
	run.GrayScale = false;
	Keeping2D->Runs.push_back(run);
	Keeping2D->Owns.push_back(number);
	Render2DKeptClass::OwnStruct where;
	where.Draws.Left = draws[0];
	where.Draws.Top = draws[1];
	where.Draws.Right = draws[2];
	where.Draws.Bottom = draws[3];
	where.Reads.Left = reads[0];
	where.Reads.Top = reads[1];
	where.Reads.Right = reads[2];
	where.Reads.Bottom = reads[3];
	Keeping2D->OwnBoxes.push_back(where);
}

/// False when something was drawn that did not come through here, or more than it can hold: then it is not drawn again.
bool Render2DClass::End_Keeping(void)
{
	if (Keeping2D == NULL) {
		return false;
	}
	Draw_Queue();
	Render2DKeptClass * kept = Keeping2D;
	Keeping2D = NULL;
	Keeping2DOnly = false;
	if (DX8Wrapper::Get_Draw_Calls() - Keeping2DSince != Keeping2DOurs) {
		kept->Good = false;
	}
	if (kept->Good) {
		Join_Kept(*kept);
	}
	return kept->Good;
}

/* (G435) The kept picture in fewer draws, as Join_Runs below does it for a queue, and across what somebody draws in between with means of
	 his own: the interface's glass came between all the rest, a text, a pill, a text, so that every text and every pill was a draw of its own
	 with all that has to be set for it, and for every button's glass the card stopped to copy what lies under it.  A piece goes into an
	 earlier run of its kind wherever nothing that was drawn since that run lies under it.  A glass that shows what lies under it comes
	 behind all of that, and is never in one run with it.  Here every piece's own box counts, to the pixel: a button's glass and the
	 picture of its neighbour are a few pixels apart. */
struct KeptPiece
{
	unsigned FirstIndex;		// or which of Owns
	unsigned IndexCount;
	int Next;
	Kept2DBoxStruct Box;
};
struct KeptJoin
{
	int Of;						// the first of the old runs in it
	int First, Last;			// its pieces
	int Before;					// the run before it of the same state
	unsigned Count;
};
struct KeptState
{
	int Of;
	int Last;
};
unsigned TheKept2DRuns = 0, TheKept2DJoined = 0, TheKept2DPieces = 0, TheKept2DTicks = 0, TheKept2DTimes = 0;		///< for a test run's log

void (*TheKept2DTold)(const char * line) = NULL;		///< set by a test run ("900046:1", W3DInGameUI.cpp)

static bool Boxes_Meet(const Kept2DBoxStruct & a, const Kept2DBoxStruct & b)
{
	return a.Left < b.Right && b.Left < a.Right && a.Top < b.Bottom && b.Top < a.Bottom;
}

static float Box_Area(const Kept2DBoxStruct & box)
{
	return (box.Right - box.Left) * (box.Bottom - box.Top);
}

static void Grow_Box(Kept2DBoxStruct & box, const Kept2DBoxStruct & by)
{
	if (by.Left < box.Left) box.Left = by.Left;
	if (by.Top < box.Top) box.Top = by.Top;
	if (by.Right > box.Right) box.Right = by.Right;
	if (by.Bottom > box.Bottom) box.Bottom = by.Bottom;
}

void Render2DClass::Join_Kept(Render2DKeptClass & kept)
{
	enum { MOST_PIECES = 3000, ONE_PIECE = 1200 };		// (the second in indices: the radar's thousands of dots are one)
	const int count = (int)kept.Runs.size();
	int width = 0, height = 0, bits;
	bool windowed;
	WW3D::Get_Device_Resolution(width, height, bits, windowed);
	if (count < 3 || width <= 0 || height <= 0) {
		return;
	}
	const long long begun = Clock_Ticks();
	static std::vector<KeptPiece> pieces;		// they keep their room
	static std::vector<KeptJoin> joins;
	static std::vector<Kept2DBoxStruct> round;		// all of a joined run
	static std::vector<KeptState> states;
	pieces.clear();
	joins.clear();
	round.clear();
	states.clear();
	const float half_wide = 0.5f * width, half_high = 0.5f * height;
	int floor = 0;		// the first run with an OWN_ALONE in it: the glass shows the battlefield as it was then, and nothing that came later may be in that picture
	for (int r = 0; r < count; ++r) {
		const Render2DKeptClass::RunStruct & run = kept.Runs[r];
		int s = -1;
		for (int k = (int)states.size() - 1; k >= 0 && s < 0; --k) {
			const Render2DKeptClass::RunStruct & other = kept.Runs[states[k].Of];
			if (run.Own >= 0 ? other.Own >= 0 && other.Kind == run.Kind && run.Kind != OWN_READS_ALONE
				: other.Own < 0 && other.Texture == run.Texture && other.Shader.Get_Bits() == run.Shader.Get_Bits() && other.GrayScale == run.GrayScale) {
				s = k;
			}
		}
		if (s < 0) {
			KeptState state;
			state.Of = r;
			state.Last = -1;
			s = (int)states.size();
			states.push_back(state);
		}
		const unsigned end = run.Own >= 0 ? 1 : run.FirstIndex + run.IndexCount;
		unsigned at = run.Own >= 0 ? 0 : run.FirstIndex;
		while (at < end) {
			KeptPiece piece;
			piece.FirstIndex = run.Own >= 0 ? (unsigned)run.Own : at;
			piece.Next = -1;
			if (run.Own >= 0) {
				piece.Box = kept.OwnBoxes[run.Own].Draws;
				at = end;
				piece.IndexCount = 1;
			} else {
				bool begins = true;
				const bool all = run.IndexCount > ONE_PIECE;
				while (at < end) {		// neighbours of the run go together: the four lines and the filling of a bar, the letters of a word
					const unsigned corners = end - at >= 6 ? 6 : 3;
					Kept2DBoxStruct box = { 1.0e30f, 1.0e30f, -1.0e30f, -1.0e30f };
					for (unsigned i = 0; i < corners; ++i) {
						const VertexFormatXYZNDUV2 & corner = kept.Vertices[kept.Indices[at + i]];
						const float x = (corner.x + 1.0f) * half_wide, y = (1.0f - corner.y) * half_high;
						if (x < box.Left) box.Left = x;
						if (x > box.Right) box.Right = x;
						if (y < box.Top) box.Top = y;
						if (y > box.Bottom) box.Bottom = y;
					}
					box.Left -= 1.0f;		// a pixel more on every side
					box.Top -= 1.0f;
					box.Right += 1.0f;
					box.Bottom += 1.0f;
					if (begins) {
						piece.Box = box;
						begins = false;
					} else {
						Kept2DBoxStruct both = piece.Box;
						Grow_Box(both, box);
						if (!all && Box_Area(both) > Box_Area(piece.Box) + Box_Area(box) + 600.0f) {
							break;
						}
						piece.Box = both;
					}
					at += corners;
				}
				piece.IndexCount = at - piece.FirstIndex;
			}

			// the last run that has anything under it, counted from one; and under what it shows
			const bool reads = run.Own >= 0 && run.Kind != OWN_ALONE;
			int under = 0, shown = 0;
			for (int j = (int)joins.size() - 1; j >= 0 && (under == 0 || (reads && shown == 0)); --j) {
				const bool meets = under == 0 && Boxes_Meet(round[j], piece.Box);
				const bool shows = reads && shown == 0 && Boxes_Meet(round[j], kept.OwnBoxes[run.Own].Reads);
				if (!meets && !shows) {
					continue;
				}
				for (int p = joins[j].First; p >= 0; p = pieces[p].Next) {
					if (meets && Boxes_Meet(pieces[p].Box, piece.Box)) {
						under = j + 1;
					}
					if (shows && Boxes_Meet(pieces[p].Box, kept.OwnBoxes[run.Own].Reads)) {
						shown = j + 1;
					}
				}
			}
			int into = -1;
			for (int j = states[s].Last; j >= floor && j + 1 >= under && j >= shown; j = joins[j].Before) {
				into = j;
			}
			if (into < 0) {
				KeptJoin join;
				join.Of = r;
				join.First = join.Last = -1;
				join.Before = states[s].Last;
				join.Count = 0;
				into = (int)joins.size();
				joins.push_back(join);
				round.push_back(piece.Box);
				states[s].Last = into;
				if (floor == 0 && run.Own >= 0 && run.Kind == OWN_ALONE) {
					floor = into;
				}
			}
			KeptJoin & join = joins[into];
			Grow_Box(round[into], piece.Box);
			const int number = (int)pieces.size();
			if (number >= MOST_PIECES) {
				return;
			}
			pieces.push_back(piece);
			if (join.Last >= 0) {
				pieces[join.Last].Next = number;
			} else {
				join.First = number;
			}
			join.Last = number;
			join.Count += piece.IndexCount;
		}
	}
	if ((int)joins.size() < count) {
		unsigned to = 0;
		kept.JoinedIndices.reserve(kept.Indices.size());
		for (size_t j = 0; j < joins.size(); ++j) {
			Render2DKeptClass::RunStruct run = kept.Runs[joins[j].Of];
			run.IndexCount = joins[j].Count;
			if (run.Own >= 0) {
				run.Own = (int)kept.Owns.size();
				for (int p = joins[j].First; p >= 0; p = pieces[p].Next) {
					kept.Owns.push_back(kept.Owns[pieces[p].FirstIndex]);
				}
			} else {
				run.FirstIndex = to;
				for (int p = joins[j].First; p >= 0; p = pieces[p].Next) {
					const unsigned short * const from = &kept.Indices[pieces[p].FirstIndex];
					kept.JoinedIndices.insert(kept.JoinedIndices.end(), from, from + pieces[p].IndexCount);
					to += pieces[p].IndexCount;
				}
			}
			kept.Joined.push_back(run);
		}
	}
	if (TheKept2DTold != NULL) {		// a test run's: the row as it is drawn now
		static unsigned s_times = 0;
		if (++s_times % 300 == 100) {
			char line[256];
			for (size_t j = 0; j < joins.size(); ++j) {
				const Render2DKeptClass::RunStruct & run = kept.Runs[joins[j].Of];
				int number = 0;
				for (int p = joins[j].First; p >= 0; p = pieces[p].Next) {
					++number;
				}
				snprintf(line, sizeof(line), "%d: %s, %d pieces, the first at %.0f %.0f %.0f %.0f, all in %.0f %.0f %.0f %.0f", (int)j,
					run.Own < 0 ? (run.Texture != NULL ? run.Texture->Get_Texture_Name().Peek_Buffer() : "no texture") : run.Kind == OWN_ALONE ? "GLASS over the battlefield" : run.Kind == OWN_READS ? "GLASS over the interface" : "GLASS frosted over the interface",
					number, pieces[joins[j].First].Box.Left, pieces[joins[j].First].Box.Top, pieces[joins[j].First].Box.Right, pieces[joins[j].First].Box.Bottom,
					round[j].Left, round[j].Top, round[j].Right, round[j].Bottom);
				TheKept2DTold(line);
			}
		}
	}
	TheKept2DRuns += (unsigned)count;
	TheKept2DJoined += (unsigned)joins.size();
	TheKept2DPieces += (unsigned)pieces.size();
	TheKept2DTicks += (unsigned)(Clock_Ticks() - begun);
	++TheKept2DTimes;
}

bool Render2DClass::Draw_Kept(Render2DKeptClass & kept, void (*own)(const int * numbers, int count, int kind, bool more), bool even_so)
{
	Draw_Queue();		// what was asked for before comes first
	if (!kept.Good && !even_so) {
		return false;
	}
	if (kept.Runs.empty()) {
		return true;
	}
	const bool any = !kept.Vertices.empty() && !kept.Indices.empty();
	const bool joined = !kept.Joined.empty() && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_KEPT_ORDER) == 0;		// (G435)
	if (any && !kept.Fill_Buffers(joined)) {
		kept.Good = false;
		return false;
	}

	// as Draw_Queue does it
	DX8Wrapper::SetAsideStruct aside;
	DX8Wrapper::Set_Aside(aside);
	VertexMaterialClass * material = VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	DX8Wrapper::Set_Material(material);
	REF_PTR_RELEASE(material);
	DX8Wrapper::Set_World_Identity();
	DX8Wrapper::Set_View_Identity();
	DX8Wrapper::Set_Transform(D3DTS_PROJECTION, Matrix4x4(true));
	if (any) {
		DX8Wrapper::Set_Vertex_Buffer(kept.VertexBuffers[kept.Turn]);
		DX8Wrapper::Set_Index_Buffer(kept.IndexBuffers[joined ? 1 : 0][kept.Turn], 0);
	}
	const unsigned short vertices = (unsigned short)kept.Vertices.size();
	const std::vector<Render2DKeptClass::RunStruct> & runs = joined ? kept.Joined : kept.Runs;
	for (size_t index = 0; index < runs.size(); ++index) {
		const Render2DKeptClass::RunStruct & run = runs[index];
		if (run.Own >= 0) {
			own(&kept.Owns[run.Own], (int)run.IndexCount, run.Kind, index + 1 < runs.size() && runs[index + 1].Own >= 0);
			continue;
		}
		DX8Wrapper::Set_Texture(0, run.Texture);
		if (run.GrayScale) {
			Set_Gray_Scale_States();
		} else {
			DX8Wrapper::Set_Shader(run.Shader);
		}
		DX8Wrapper::Draw_Triangles((unsigned short)run.FirstIndex, (unsigned short)(run.IndexCount / 3), 0, vertices);
		if (run.GrayScale) {
			ShaderClass::Invalidate();
		}
	}
	DX8Wrapper::Take_Up_Again(aside);
	return true;
}

void Render2DClass::Open_Queue(void)
{
	Queue2DOpen = true;
}

// (G373) For pieces that follow something of the world: the view may still be the world's own, and Render() draws every piece to the whole screen.
void Render2DClass::Open_Queue_Over_World(void)
{
	int width, height, bits;
	bool windowed;
	WW3D::Get_Device_Resolution(width, height, bits, windowed);
	D3DVIEWPORT9 whole = { 0 };
	whole.X = 0;
	whole.Y = 0;
	whole.Width = width;
	whole.Height = height;
	whole.MinZ = 0;
	whole.MaxZ = 1;
	DX8Wrapper::Set_Viewport(&whole);
	Queue2DOpen = true;
}

void Render2DClass::Close_Queue(void)
{
	Draw_Queue();
	Queue2DOpen = false;
}

/// False: more than the queue can hold at all, to be drawn as ever.
bool Render2DClass::Lay_By(void)
{
	const unsigned vertices = Vertices.Count();
	const unsigned indices = Indices.Count();
	if (vertices > QUEUE_2D_MOST || indices > QUEUE_2D_MOST) {
		return false;
	}
	if (Queue2DVertices.size() + vertices > QUEUE_2D_MOST || Queue2DIndices.size() + indices > QUEUE_2D_MOST) {
		if (Queue2DAhead) {
			Cut_Ahead();
		} else {
			Draw_Queue();
		}
	}
	const unsigned first_vertex = (unsigned)Queue2DVertices.size();
	const unsigned first_index = (unsigned)Queue2DIndices.size();
	Queue2DVertices.resize(first_vertex + vertices);
	VertexFormatXYZNDUV2 * corner = vertices != 0 ? &Queue2DVertices[first_vertex] : NULL;
	for (unsigned i = 0; i < vertices; ++i, ++corner) {
		corner->x = Vertices[i].X;
		corner->y = Vertices[i].Y;
		corner->z = ZValue;
		corner->nx = corner->ny = corner->nz = 0.0f;
		corner->diffuse = (unsigned)Colors[i];
		corner->u1 = UVCoordinates[i].X;
		corner->v1 = UVCoordinates[i].Y;
		corner->u2 = corner->v2 = 0.0f;
	}
	Queue2DIndices.resize(first_index + indices);
	for (unsigned i = 0; i < indices; ++i) {
		Queue2DIndices[first_index + i] = (unsigned short)(first_vertex + Indices[i]);
	}
	if (!Queue2DRuns.empty() && Queue2DRuns.back().Texture == Texture && Queue2DRuns.back().Shader == Shader) {
		Queue2DRuns.back().IndexCount += indices;
	} else {
		Queued2DRun run;
		run.Texture = Texture;
		if (run.Texture != NULL) {
			run.Texture->Add_Ref();
		}
		run.Shader = Shader;
		run.FirstIndex = first_index;
		run.IndexCount = indices;
		Queue2DRuns.push_back(run);
	}
	TheRender2DWaits = !Queue2DAhead;		// (G377) nobody needs to wait for what is laid by ahead
	return true;
}

/* (G373) The same picture in fewer draws.  Over a few thousand units the pieces come as they are asked for - a bar, a chevron, a number, the
	 next one's bar -, and every change of texture was a draw: a thousand of them with the whole map in view.  So a piece goes into an
	 earlier run of its texture and shader wherever nothing that was drawn since that run lies under it.  What lies over another stays
	 over it, and every pixel comes out as it did.  The grid holds for each cell of the screen the last run that touched it, under the
	 number of the turn it was written in, so nothing has to be wiped. */
enum { JOIN_COLUMNS = 320, JOIN_ROWS = 180, JOIN_FROM = 40, JOIN_MOST = 4000 };
struct JoinedPiece
{
	unsigned FirstIndex;
	unsigned IndexCount;
	int Next;
};
struct JoinedRun
{
	int Of;						// the first of the old runs in it: its texture and shader
	int First, Last;			// its pieces
	int Before;					// the run before it with the same texture and shader
	unsigned IndexCount;
};
struct JoinedState
{
	int Of;
	int Last;
};
struct JoinedBox
{
	int Left, Top, Right, Bottom;		// cells, all of them in it
	int Area(void) const { return (Right - Left + 1) * (Bottom - Top + 1); }
};
/* (G376) Which state a run is of, by its texture and shader: every text has a texture of its own, and looked for one after the other the few
	 hundred of them were most of what the joining cost. */
enum { JOIN_SLOTS = 8192 };		// twice the most runs there can be, a power of two
struct JoinSlot
{
	unsigned Turn;
	int State;
};
/// (G416) what the joining writes to: the main thread's, and one for what is joined beside the picture
struct JoinRoom
{
	unsigned Grid[JOIN_COLUMNS * JOIN_ROWS];
	unsigned Turn;
	JoinSlot Slots[JOIN_SLOTS];
	std::vector<JoinedPiece> Pieces;
	std::vector<JoinedRun> Runs;
	std::vector<JoinedState> States;
	std::vector<unsigned short> Indices;
	std::vector<Queued2DRun> Queue;
	unsigned Came, Went;			// runs, for the log
};
static JoinRoom JoinHere, JoinAside;
static float JoinPixelX = 0.0f, JoinPixelY = 0.0f;
static std::vector<TextureClass *> JoinSpare;
unsigned TheRender2DRuns = 0, TheRender2DJoined = 0;		///< the runs of the queues that were joined, and what became of them, for a test run's log

/// The next piece, a rectangle's two triangles or one: how many indices it has, and the cells under it, a pixel more on every side.  Nothing
/// of it on the screen: seen is false.
static unsigned Join_Piece(const std::vector<Queued2DCorner> & vertices, const std::vector<unsigned short> & indices, unsigned first, unsigned end, float pixel_x, float pixel_y,
	JoinedBox & box, bool & seen)
{
	const unsigned short * const index = &indices[first];
	unsigned low = index[0], high = low;
	unsigned count = 3;
	if (end - first >= 6) {
		for (unsigned i = 1; i < 6; ++i) {
			if (index[i] < low) low = index[i];
			if (index[i] > high) high = index[i];
		}
		if (high - low == 3) {
			count = 6;
		}
	}
	float left = 2.0f, right = -2.0f, bottom = 2.0f, top = -2.0f;
	for (unsigned i = 0; i < (count == 6 ? 4u : 3u); ++i) {
		const VertexFormatXYZNDUV2 & corner = vertices[count == 6 ? low + i : index[i]];		// a rectangle's four corners lie together
		if (corner.x < left) left = corner.x;
		if (corner.x > right) right = corner.x;
		if (corner.y < bottom) bottom = corner.y;
		if (corner.y > top) top = corner.y;
	}
	left = (left - pixel_x + 1.0f) * (0.5f * JOIN_COLUMNS);
	right = (right + pixel_x + 1.0f) * (0.5f * JOIN_COLUMNS);
	const float upper = (1.0f - top - pixel_y) * (0.5f * JOIN_ROWS);
	const float lower = (1.0f - bottom + pixel_y) * (0.5f * JOIN_ROWS);
	seen = right >= 0.0f && left < (float)JOIN_COLUMNS && lower >= 0.0f && upper < (float)JOIN_ROWS;
	if (seen) {
		box.Left = left > 0.0f ? (int)left : 0;
		box.Top = upper > 0.0f ? (int)upper : 0;
		box.Right = right < (float)(JOIN_COLUMNS - 1) ? (int)right : JOIN_COLUMNS - 1;
		box.Bottom = lower < (float)(JOIN_ROWS - 1) ? (int)lower : JOIN_ROWS - 1;
	}
	return count;
}

/// The state of a run, a new one if none was of it.
static int Join_State(JoinRoom & room, const std::vector<Queued2DRun> & runs, int number)
{
	const Queued2DRun & run = runs[number];
	const unsigned long long key = ((unsigned long long)(size_t)run.Texture >> 4) * 0x9e3779b97f4a7c15ULL ^ (unsigned long long)run.Shader.Get_Bits() * 0xc2b2ae3d27d4eb4fULL;
	for (unsigned slot = (unsigned)(key >> 40) & (JOIN_SLOTS - 1); ; slot = (slot + 1) & (JOIN_SLOTS - 1)) {
		JoinSlot & at = room.Slots[slot];
		if (at.Turn != room.Turn) {
			JoinedState state;
			state.Of = number;
			state.Last = -1;
			at.Turn = room.Turn;
			at.State = (int)room.States.size();
			room.States.push_back(state);
			return at.State;
		}
		const Queued2DRun & other = runs[room.States[at.State].Of];
		if (other.Texture == run.Texture && other.Shader.Get_Bits() == run.Shader.Get_Bits()) {
			return at.State;
		}
	}
}

/** (G416) Any thread, with a room of its own and nobody else at these rows.  The textures' counts are the main thread's: a run that stays keeps its
	* reference, and those of the runs that went into another are left in spare. */
static void Join_Runs(JoinRoom & room, std::vector<Queued2DCorner> & vertices, std::vector<unsigned short> & indices, std::vector<Queued2DRun> & runs,
	std::vector<TextureClass *> & spare, float pixel_x, float pixel_y)
{
	const int count = (int)runs.size();
	if (count < JOIN_FROM || count > JOIN_MOST || pixel_x <= 0.0f || pixel_y <= 0.0f) {
		return;
	}
	if (++room.Turn >= (1u << 20)) {
		memset(room.Grid, 0, sizeof(room.Grid));
		memset(room.Slots, 0, sizeof(room.Slots));
		room.Turn = 1;
	}
	const unsigned turn = room.Turn;
	std::vector<JoinedPiece> & JoinedPieces = room.Pieces;
	std::vector<JoinedRun> & JoinedRuns = room.Runs;
	std::vector<JoinedState> & JoinedStates = room.States;
	JoinedPieces.clear();
	JoinedRuns.clear();
	JoinedStates.clear();
	for (int r = 0; r < count; ++r) {
		const Queued2DRun & run = runs[r];
		const int s = Join_State(room, runs, r);
		const unsigned end = run.FirstIndex + run.IndexCount;
		unsigned at = run.FirstIndex;
		while (at < end) {
			// neighbours of the run go together: the four lines and the filling of a bar, the letters of a word
			const unsigned first = at;
			JoinedBox box;
			bool seen;
			at += Join_Piece(vertices, indices, at, end, pixel_x, pixel_y, box, seen);
			while (at < end) {
				JoinedBox next;
				bool next_seen;
				const unsigned piece = Join_Piece(vertices, indices, at, end, pixel_x, pixel_y, next, next_seen);
				if (next_seen) {
					if (!seen) {
						box = next;
						seen = true;
					} else {
						JoinedBox both;
						both.Left = box.Left < next.Left ? box.Left : next.Left;
						both.Top = box.Top < next.Top ? box.Top : next.Top;
						both.Right = box.Right > next.Right ? box.Right : next.Right;
						both.Bottom = box.Bottom > next.Bottom ? box.Bottom : next.Bottom;
						if (both.Area() > box.Area() + next.Area() + 8) {
							break;
						}
						box = both;
					}
				}
				at += piece;
			}

			unsigned under = 0;		// the last run under it, counted from one
			if (seen) {
				for (int row = box.Top; row <= box.Bottom; ++row) {
					const unsigned * cell = &room.Grid[row * JOIN_COLUMNS + box.Left];
					for (int column = box.Left; column <= box.Right; ++column, ++cell) {
						if ((*cell >> 12) == turn && (*cell & 4095) > under) {
							under = *cell & 4095;
						}
					}
				}
			}
			int into = -1;
			for (int j = JoinedStates[s].Last; j >= 0 && (unsigned)(j + 1) >= under; j = JoinedRuns[j].Before) {
				into = j;
			}
			if (into < 0) {
				if (JoinedRuns.size() >= 4094) {
					return;
				}
				JoinedRun joined;
				joined.Of = r;
				joined.First = joined.Last = -1;
				joined.Before = JoinedStates[s].Last;
				joined.IndexCount = 0;
				into = (int)JoinedRuns.size();
				JoinedRuns.push_back(joined);
				JoinedStates[s].Last = into;
			}
			JoinedRun & joined = JoinedRuns[into];
			joined.IndexCount += at - first;
			if (joined.Last >= 0 && JoinedPieces[joined.Last].FirstIndex + JoinedPieces[joined.Last].IndexCount == first) {
				JoinedPieces[joined.Last].IndexCount += at - first;
			} else {
				JoinedPiece one;
				one.FirstIndex = first;
				one.IndexCount = at - first;
				one.Next = -1;
				const int number = (int)JoinedPieces.size();
				JoinedPieces.push_back(one);
				if (joined.Last >= 0) {
					JoinedPieces[joined.Last].Next = number;
				} else {
					joined.First = number;
				}
				joined.Last = number;
			}
			if (seen) {
				const unsigned mark = (turn << 12) | (unsigned)(into + 1);
				for (int row = box.Top; row <= box.Bottom; ++row) {
					unsigned * cell = &room.Grid[row * JOIN_COLUMNS + box.Left];
					for (int column = box.Left; column <= box.Right; ++column) {
						*cell++ = mark;
					}
				}
			}
		}
	}
	room.Came += (unsigned)count;
	room.Went += (unsigned)JoinedRuns.size();
	if ((int)JoinedRuns.size() >= count) {
		return;
	}

	room.Indices.resize(indices.size());
	room.Queue.clear();
	unsigned to = 0;
	for (size_t j = 0; j < JoinedRuns.size(); ++j) {
		Queued2DRun & first = runs[JoinedRuns[j].Of];		// no two of them are of the same one: a new one is the last, and the rest of its run goes there or before it
		Queued2DRun run = first;
		first.Texture = NULL;
		run.FirstIndex = to;
		run.IndexCount = JoinedRuns[j].IndexCount;
		for (int p = JoinedRuns[j].First; p >= 0; p = JoinedPieces[p].Next) {
			memcpy(&room.Indices[to], &indices[JoinedPieces[p].FirstIndex], JoinedPieces[p].IndexCount * sizeof(unsigned short));
			to += JoinedPieces[p].IndexCount;
		}
		room.Queue.push_back(run);
	}
	for (int r = 0; r < count; ++r) {
		if (runs[r].Texture != NULL) {
			spare.push_back(runs[r].Texture);
		}
	}
	runs.swap(room.Queue);
	indices.swap(room.Indices);
	room.Queue.clear();
}

static void Release_Spare(std::vector<TextureClass *> & spare)
{
	for (size_t index = 0; index < spare.size(); ++index) {
		spare[index]->Release_Ref();
	}
	spare.clear();
}

/// Main thread: how big a pixel is, and whether there is any joining at all.
static bool Joins(void)
{
	int width = 0, height = 0, bits;
	bool windowed;
	WW3D::Get_Device_Resolution(width, height, bits, windowed);
	JoinPixelX = width > 0 ? 2.0f / width : 0.0f;
	JoinPixelY = height > 0 ? 2.0f / height : 0.0f;
	return width > 0 && height > 0 && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_JOINED) == 0;
}

static void Note_Joined(JoinRoom & room)
{
	TheRender2DRuns += room.Came;
	TheRender2DJoined += room.Went;
	room.Came = room.Went = 0;
}

void Render2DClass::Draw_Queue(void)
{
	TheRender2DWaits = false;		// before anything below draws, or it would come back here
	if (Queue2DRuns.empty()) {
		return;
	}
	++TheRender2DFlushes;
	if (!Queue2DJoined && (int)Queue2DRuns.size() >= JOIN_FROM && Joins()) {
		Join_Runs(JoinHere, Queue2DVertices, Queue2DIndices, Queue2DRuns, JoinSpare, JoinPixelX, JoinPixelY);
		Release_Spare(JoinSpare);
		Note_Joined(JoinHere);
	}
	if (Keeping2D != NULL) {		// (G269) before the runs' textures are given back
		const unsigned first = Keeping2D->Take(&Queue2DVertices[0], (unsigned)Queue2DVertices.size(), &Queue2DIndices[0], (unsigned)Queue2DIndices.size());
		for (size_t index = 0; Keeping2D->Good && index < Queue2DRuns.size(); ++index) {
			const Queued2DRun & run = Queue2DRuns[index];
			std::vector<Render2DKeptClass::RunStruct> & runs = Keeping2D->Runs;
			if (!runs.empty() && runs.back().Own < 0 && !runs.back().GrayScale && runs.back().Texture == run.Texture && runs.back().Shader == run.Shader) {
				runs.back().IndexCount += run.IndexCount;
				continue;
			}
			Render2DKeptClass::RunStruct one;
			one.Texture = run.Texture;
			if (one.Texture != NULL) {
				one.Texture->Add_Ref();
			}
			one.Shader = run.Shader;
			one.FirstIndex = first + run.FirstIndex;
			one.IndexCount = run.IndexCount;
			one.Own = -1;
			one.Kind = 0;
			one.GrayScale = false;
			runs.push_back(one);
		}
		if (Keeping2DOnly) {		// (G435)
			for (size_t index = 0; index < Queue2DRuns.size(); ++index) {
				REF_PTR_RELEASE(Queue2DRuns[index].Texture);
			}
			Queue2DVertices.clear();
			Queue2DIndices.clear();
			Queue2DRuns.clear();
			return;
		}
	}

	// What somebody has set and not drawn with yet stays theirs.
	DX8Wrapper::SetAsideStruct aside;
	DX8Wrapper::Set_Aside(aside);

	// as Render() sets it for one piece
	VertexMaterialClass * material = VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	DX8Wrapper::Set_Material(material);
	REF_PTR_RELEASE(material);
	DX8Wrapper::Set_World_Identity();
	DX8Wrapper::Set_View_Identity();
	DX8Wrapper::Set_Transform(D3DTS_PROJECTION, Matrix4x4(true));

	{
		const unsigned short vertices = (unsigned short)Queue2DVertices.size();
		const unsigned short indices = (unsigned short)Queue2DIndices.size();
		DynamicVBAccessClass vb(BUFFER_TYPE_DYNAMIC_DX8, dynamic_fvf_type, vertices);
		{
			DynamicVBAccessClass::WriteLockClass lock(&vb);
			memcpy(lock.Get_Formatted_Vertex_Array(), &Queue2DVertices[0], vertices * sizeof(VertexFormatXYZNDUV2));
		}
		DynamicIBAccessClass ib(BUFFER_TYPE_DYNAMIC_DX8, indices);
		{
			DynamicIBAccessClass::WriteLockClass lock(&ib);
			memcpy(lock.Get_Index_Array(), &Queue2DIndices[0], indices * sizeof(unsigned short));
		}
		DX8Wrapper::Set_Vertex_Buffer(vb);
		DX8Wrapper::Set_Index_Buffer(ib, 0);
		for (size_t index = 0; index < Queue2DRuns.size(); ++index) {
			Queued2DRun & run = Queue2DRuns[index];
			DX8Wrapper::Set_Texture(0, run.Texture);
			DX8Wrapper::Set_Shader(run.Shader);
			DX8Wrapper::Draw_Triangles((unsigned short)run.FirstIndex, (unsigned short)(run.IndexCount / 3), 0, vertices);
			REF_PTR_RELEASE(run.Texture);
		}
	}
	if (Keeping2D != NULL) {
		Keeping2DOurs += (unsigned)Queue2DRuns.size();
	}
	Queue2DVertices.clear();
	Queue2DIndices.clear();
	Queue2DRuns.clear();

	DX8Wrapper::Take_Up_Again(aside);
}

/// what was kept and never drawn: its textures are given back
static void Drop_Ahead(int from)
{
	for (int part = from; part < Ahead2DCount; ++part) {
		Ahead2DPart & kept = Ahead2DParts[part];
		for (size_t index = 0; index < kept.Runs.size(); ++index) {
			REF_PTR_RELEASE(kept.Runs[index].Texture);
		}
		Release_Spare(kept.Spare);
		kept.Vertices.clear();
		kept.Indices.clear();
		kept.Runs.clear();
	}
	Ahead2DCount = Ahead2DCount < from ? Ahead2DCount : from;
}

bool Render2DClass::Begin_Ahead(bool more)
{
	if (!more) {
		Drop_Ahead(0);
	}
	if (Queue2DOpen || !Queue2DRuns.empty() || Keeping2D != NULL) {
		return false;
	}
	Queue2DOpen = true;
	Queue2DAhead = true;
	Ahead2DSpoiled = false;
	return true;
}

int Render2DClass::Cut_Ahead(void)
{
	if (Ahead2DCount == (int)Ahead2DParts.size()) {
		Ahead2DParts.push_back(Ahead2DPart());
	}
	Ahead2DPart & kept = Ahead2DParts[Ahead2DCount++];		// empty, but for its room
	kept.Vertices.swap(Queue2DVertices);
	kept.Indices.swap(Queue2DIndices);
	kept.Runs.swap(Queue2DRuns);
	kept.Joined = false;
	return Ahead2DCount;
}

bool Render2DClass::Begin_Join_Ahead(void)
{
	size_t runs = 0;
	for (int part = 0; part < Ahead2DCount; ++part) {
		runs += Ahead2DParts[part].Runs.size();
	}
	return runs >= JOIN_FROM && Joins();
}

void Render2DClass::Join_Ahead(void)
{
	for (int part = 0; part < Ahead2DCount; ++part) {
		Ahead2DPart & kept = Ahead2DParts[part];
		if (!kept.Joined) {
			Join_Runs(JoinAside, kept.Vertices, kept.Indices, kept.Runs, kept.Spare, JoinPixelX, JoinPixelY);
			kept.Joined = true;
		}
	}
}

bool Render2DClass::End_Ahead(int keep)
{
	Cut_Ahead();
	Queue2DOpen = false;
	Queue2DAhead = false;
	if (Ahead2DSpoiled) {
		Drop_Ahead(keep);
	}
	return !Ahead2DSpoiled;
}

bool Render2DClass::Is_Ahead(void)
{
	return Queue2DAhead;
}

int Render2DClass::Ahead_Parts(void)
{
	return Ahead2DCount;
}

void Render2DClass::Draw_Ahead(int part)
{
	if (part < 0 || part >= Ahead2DCount || Ahead2DParts[part].Runs.empty()) {
		return;
	}
	Draw_Queue();		// what was asked for before comes first
	Ahead2DPart & kept = Ahead2DParts[part];
	kept.Vertices.swap(Queue2DVertices);
	kept.Indices.swap(Queue2DIndices);
	kept.Runs.swap(Queue2DRuns);
	Queue2DJoined = kept.Joined;		// (G416) or it is done here
	Draw_Queue();
	Queue2DJoined = false;
	Release_Spare(kept.Spare);
	Note_Joined(JoinAside);
	kept.Vertices.swap(Queue2DVertices);		// drawn and empty: each keeps its room
	kept.Indices.swap(Queue2DIndices);
	kept.Runs.swap(Queue2DRuns);
}

unsigned TheRender2DDraws = 0;		///< (2026-11-25) the 2D draws, counted for the replay profile (GameEngine.cpp)

/// (G269) this piece as a run of its own in what is kept
void Render2DClass::Keep_Here(void)
{
	std::vector<VertexFormatXYZNDUV2> corners(Vertices.Count());
	for (int i = 0; i < Vertices.Count(); i++) {
		VertexFormatXYZNDUV2 & corner = corners[i];
		memset(&corner, 0, sizeof(corner));
		corner.x = Vertices[i].X;
		corner.y = Vertices[i].Y;
		corner.z = ZValue;
		corner.diffuse = (unsigned)Colors[i];
		corner.u1 = UVCoordinates[i].X;
		corner.v1 = UVCoordinates[i].Y;
	}
	Render2DKeptClass::RunStruct one;
	one.FirstIndex = Keeping2D->Take(&corners[0], (unsigned)corners.size(), &Indices[0], (unsigned)Indices.Count());
	if (Keeping2D->Good) {
		one.Texture = Texture;
		if (one.Texture != NULL) {
			one.Texture->Add_Ref();
		}
		one.Shader = Shader;
		one.IndexCount = (unsigned)Indices.Count();
		one.Own = -1;
		one.Kind = 0;
		one.GrayScale = IsGrayScale;
		Keeping2D->Runs.push_back(one);
	}
}

void Render2DClass::Render(void)
{
	if ( !Indices.Count() || IsHidden) {
		return;
	}
	++TheRender2DDraws;

	if (Queue2DOpen) {
		if (!IsGrayScale && Lay_By()) {
			return;
		}
		if (Queue2DAhead) {		// (G377) it would have to be drawn here
			Ahead2DSpoiled = true;
			return;
		}
		Draw_Queue();		// what was asked for before comes first
	}
	if (Is_Keeping_Only()) {		// (G435)
		Keep_Here();
		return;
	}

	// save the view and projection matrices since we're nuking them
	Matrix4x4 view,proj;
	Matrix4x4 identity(true);

	DX8Wrapper::Get_Transform(D3DTS_VIEW,view);
	DX8Wrapper::Get_Transform(D3DTS_PROJECTION,proj);

	//
	//	Configure the viewport for entire screen
	//
	int width, height, bits;
	bool windowed;
	WW3D::Get_Device_Resolution( width, height, bits, windowed );
	D3DVIEWPORT9 vp = { 0 };
	vp.X			= 0;
	vp.Y			= 0;
	vp.Width		= width;
	vp.Height	= height;
	vp.MinZ		= 0;
	vp.MaxZ		= 1;
	DX8Wrapper::Set_Viewport(&vp);
	DX8Wrapper::Set_Texture(0,Texture);

	VertexMaterialClass *vm=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	DX8Wrapper::Set_Material(vm);
	REF_PTR_RELEASE(vm);

	DX8Wrapper::Set_World_Identity();
	DX8Wrapper::Set_View_Identity();
	DX8Wrapper::Set_Transform(D3DTS_PROJECTION,identity);

	DynamicVBAccessClass vb(BUFFER_TYPE_DYNAMIC_DX8,dynamic_fvf_type,Vertices.Count());
	{
		DynamicVBAccessClass::WriteLockClass Lock(&vb);
		const FVFInfoClass &fi=vb.FVF_Info();
		unsigned char *va=(unsigned char*)Lock.Get_Formatted_Vertex_Array();
		int i;

		for (i=0; i<Vertices.Count(); i++)
		{
			Vector3 temp(Vertices[i].X,Vertices[i].Y,ZValue);
			*(Vector3*)(va+fi.Get_Location_Offset())=temp;
			*(unsigned int*)(va+fi.Get_Diffuse_Offset())=Colors[i];
			*(Vector2*)(va+fi.Get_Tex_Offset(0))=UVCoordinates[i];
			va+=fi.Get_FVF_Size();
		}		
	}

	DynamicIBAccessClass ib(BUFFER_TYPE_DYNAMIC_DX8,Indices.Count());
	try {
		DynamicIBAccessClass::WriteLockClass Lock(&ib);
			unsigned short *mem=Lock.Get_Index_Array();
			for (int i=0; i<Indices.Count(); i++)
				mem[i]=Indices[i];
	
		IndexBufferExceptionFunc();
	} catch(...) {
		IndexBufferExceptionFunc();
	}

	DX8Wrapper::Set_Vertex_Buffer(vb);
	DX8Wrapper::Set_Index_Buffer(ib,0);

	if (IsGrayScale)
		Set_Gray_Scale_States();
	else
		DX8Wrapper::Set_Shader(Shader);
	DX8Wrapper::Draw_Triangles(0,Indices.Count()/3,0,Vertices.Count());	
	if (Keeping2D != NULL) {		// (G269) drawn past the queue: grey, or more than it holds
		++Keeping2DOurs;
		Keep_Here();
	}

	DX8Wrapper::Set_Transform(D3DTS_VIEW,view);
	DX8Wrapper::Set_Transform(D3DTS_PROJECTION,proj);
	if (IsGrayScale)
		ShaderClass::Invalidate();	//force both stages to be reset.

}


/*
** Render2DTextClass
*/
Render2DTextClass::Render2DTextClass(Font3DInstanceClass *font) :
	Location(0.0f,0.0f),
	Cursor(0.0f,0.0f),
	Font(NULL),
	WrapWidth(0),
	ClipRect(0, 0, 0, 0),
	IsClippedEnabled(false)
{
	Set_Coordinate_Range( RectClass( -320, -240, 320, 240 ) );
	Set_Font( font );
	
	Reset();
}

Render2DTextClass::~Render2DTextClass()
{
	REF_PTR_RELEASE(Font);
}

void	Render2DTextClass::Reset(void)
{
	Render2DClass::Reset();
	Cursor = Location;
	WrapWidth = 0;
	DrawExtents = RectClass( 0,0,0,0 );
	TotalExtents = RectClass( 0,0,0,0 );
	ClipRect.Set (0, 0, 0, 0);
	IsClippedEnabled = false;
}

void	Render2DTextClass::Set_Font( Font3DInstanceClass *font )
{
	REF_PTR_SET(Font,font);

	if ( Font != NULL ) {
		Set_Texture( Font->Peek_Texture() );

	#define	BLOCK_CHAR	0
		BlockUV = Font->Char_UV( BLOCK_CHAR );
		// Inset it a bit to be sure we have no edge problems
		BlockUV.Inflate( Vector2(-BlockUV.Width()/4, -BlockUV.Height()/4) );
	}
}


/*
**
*/
void	Render2DTextClass::Draw_Char( WideChar ch, unsigned long color )
{
	float char_spacing	= Font->Char_Spacing( ch );
	float char_height		= Font->Char_Height();
	
	//
	//	Check to see if this character is clipped
	//
	bool is_clipped = false;
	if (	IsClippedEnabled &&
			(Cursor.X < ClipRect.Left ||
			 Cursor.X + char_spacing > ClipRect.Right ||
			 Cursor.Y < ClipRect.Top ||
			 Cursor.Y + char_height > ClipRect.Bottom))
	{
		is_clipped = true;
	}

	if ( ch != (WideChar)' ' && !is_clipped ) {
		RectClass screen( Cursor.X, Cursor.Y, Cursor.X + Font->Char_Width(ch), Cursor.Y + char_height );

		Internal_Add_Quad_Indicies( Vertices.Count() );
		Internal_Add_Quad_Vertices( screen );
		Internal_Add_Quad_UVs( Font->Char_UV( ch ) );
		Internal_Add_Quad_Colors( color );

		DrawExtents += screen;
		TotalExtents += screen;
	}
	Cursor.X += char_spacing;
}

void	Render2DTextClass::Draw_Text( const char * text, unsigned long color )
{
	WWMEMLOG(MEM_GEOMETRY);
#if defined(_WIN32)
	WideStringClass wide(0,true);
	wide.Convert_From( text );
	//	WideStringClass holds WCHAR, which is WideChar's two bytes on Windows.
	Draw_Text( reinterpret_cast<const WideChar *>( wide.Peek_Buffer() ), color );
#else
	// WideStringClass converts through the Windows code page, which exists only there.  Each byte is
	// widened as it stands instead, as UnicodeString::translate does: the same text for ASCII and for
	// Latin-1, and different from Windows-1252 only for 0x80-0x9F (curly quotes, the euro sign).
	DynamicVectorClass<WideChar> wide;
	for (const char *p = text; *p != 0; ++p) {
		wide.Add( (WideChar)(unsigned char)*p );
	}
	wide.Add( 0 );
	Draw_Text( &wide[0], color );
#endif
}

void	Render2DTextClass::Draw_Text( const WideChar * text, unsigned long color )
{
	WWMEMLOG(MEM_GEOMETRY);

	// Reset the Extents
	DrawExtents = RectClass( Location, Location );
	if ( TotalExtents.Width() == 0 ) {
		TotalExtents = RectClass( Location, Location );
	}

	while (*text) {
		WideChar ch = *text++;

		//	Check to see if we need to move to a newline or not
		bool wrap = ( ch == (WideChar)'\n' );

		// if the current char is a space, and the next word length puts us past our Width, wrap
		if ( ch == (WideChar)' ' && WrapWidth > 0 ) {
			const WideChar * word = text;
			float word_width = Font->Char_Spacing(ch);
			while ( (*word != (WideChar)0) && (*word > (WideChar)' ') ) {
				word_width += Font->Char_Spacing(*word++);
			}
			wrap = ( (Cursor.X + word_width) >= (Location.X + WrapWidth) );
		}

		if ( wrap ) {
			Cursor.Y += Font->Char_Height();
			Cursor.X = Location.X;
		} else {

			// Draw char at cursor, update cursor and extents
			Draw_Char( ch, color );
		}
	}
}

void	Render2DTextClass::Draw_Block( const RectClass & screen, unsigned long color )
{
	Internal_Add_Quad_Indicies( Vertices.Count() );
	Internal_Add_Quad_Vertices( screen );
	Internal_Add_Quad_UVs( BlockUV );
	Internal_Add_Quad_Colors( color );

	TotalExtents += screen;
}

Vector2	Render2DTextClass::Get_Text_Extents( const WideChar * text )
{
	Vector2 extent (0, Font->Char_Height());

	if (text) {
		while (*text) {
			WideChar ch = *text++;

			if ( ch != (WideChar)'\n' ) {
				extent.X += Font->Char_Spacing( ch );
			}
		}
	}

	return extent;
}

