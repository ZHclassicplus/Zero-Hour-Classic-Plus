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
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

 /***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : WW3D                                                         *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/ww3d2/render2d.h                             $*
 *                                                                                             *
 *                       Author:: Greg Hjelstrom                                               *
 *                                                                                             *
 *                     $Modtime:: 12/17/01 11:47a                                             $*
 *                                                                                             *
 *                    $Revision:: 26                                                          $*
 *                                                                                             *
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef RENDER2D_H
#define RENDER2D_H

#include "Lib/WideChar.h"	// WideChar, the engine's text type (B1); its own header, so WW3D2 needs no BaseType.h
#include "always.h"
//#include "simplevec.h"
#include "Vector.H"
#include "vector2.h"

#include "shader.h"
#include "widestring.h"
#include "rect.h"
#include "bittype.h"
#include "dx8fvf.h"
#include <vector>

class	Font3DInstanceClass;
class TextureClass;
class	Vector3;
class	Vector4;

/*
** Macros
*/

//
//	Vector RGB to INT32 methods (normalized components)
//
#define VRGB_TO_INT32(rgb)		(unsigned(rgb[0]*255.0f)<<16)|(unsigned(rgb[1]*255.0f)<<8)|(unsigned(rgb[2]*255.0f))|0xFF000000
#define VRGBA_TO_INT32(rgb)	(unsigned(rgb[3]*255.0f)<<24)|(unsigned(rgb[0]*255.0f)<<16)|(unsigned(rgb[1]*255.0f)<<8)|(unsigned(rgb[2]*255.0f))

//
//	RGB to INT32 methods (each component is a value from 0 - 255)
//
#define RGB_TO_INT32(r,g,b)		(unsigned(r)<<16)|(unsigned(g)<<8)|(unsigned(b))|0xFF000000
#define RGBA_TO_INT32(r,g,b,a)	(unsigned(a)<<24)|(unsigned(r)<<16)|(unsigned(g)<<8)|(unsigned(b))

//
// Float RGB to INT32 methods (each component is a float between 0.0 and 1.0)
//
#define FRGB_TO_INT32(r,g,b)		(unsigned(r*255.0f)<<16)|(unsigned(g*255.0f)<<8)|(unsigned(b*255.0f))|0xFF000000
#define FRGBA_TO_INT32(r,g,b,a)	(unsigned(a*255.0f)<<24)|(unsigned(r*255.0f)<<16)|(unsigned(g*255.0f)<<8)|(unsigned(b*255.0f))

//
//	INT32 to Vector RGB methods
//
#define INT32_TO_VRGB(color, vrgb)							\
	vrgb[0] = ((color & 0x00FF0000) >> 16) / 256.0F;	\
	vrgb[1] = ((color & 0x0000FF00) >> 8) / 256.0F;		\
	vrgb[2] = ((color & 0x000000FF)) / 256.0F;

#define INT32_TO_VRGBA(color, vrgba)						\
	vrgba[0] = ((color & 0x00FF0000) >> 16) / 256.0F;	\
	vrgba[1] = ((color & 0x0000FF00) >> 8) / 256.0F;	\
	vrgba[2] = ((color & 0x000000FF)) / 256.0F;			\
	vrgba[3] = ((color & 0xFF000000) >> 24) / 256.0F;


/*
** Render2DKeptClass
** (G269) What was drawn in two dimensions between Begin_Keeping and End_Keeping, as it went to the card: every corner, in the order it was
** asked for, with its texture and shader.  Draw_Kept draws all of it once more without asking anybody what it was made of.  Where somebody
** drew in between with means of his own (the interface's glass) his number stands in the row, and he is called for it.  It holds its
** textures, so what was written anew since keeps what it wore till then.
*/
class VertexBufferClass;
class IndexBufferClass;
struct Kept2DBoxStruct
{
	float Left, Top, Right, Bottom;		// pixels
};
class Render2DKeptClass
{
public:
	Render2DKeptClass(void);
	~Render2DKeptClass(void);
	void	Forget(void);					// textures and buffers given back
	bool	Is_Good(void) const { return Good; }
	unsigned	Get_Vertex_Count(void) const { return (unsigned)Vertices.size(); }
	unsigned	Get_Run_Count(void) const { return (unsigned)Runs.size(); }

private:
	Render2DKeptClass(const Render2DKeptClass &);
	Render2DKeptClass & operator=(const Render2DKeptClass &);
	friend class Render2DClass;

	struct RunStruct
	{
		TextureClass *	Texture;			// holds a reference
		ShaderClass		Shader;
		unsigned			FirstIndex;
		unsigned			IndexCount;		// or how many of somebody's own drawings
		int				Own;				// -1, or where the numbers of somebody's own drawings begin in Owns
		int				Kind;				// what they are (Render2DClass::OwnKind)
		bool				GrayScale;
	};
	struct OwnStruct
	{
		Kept2DBoxStruct Draws;		// where it draws, and
		Kept2DBoxStruct Reads;		// where what lies under it has to be there first
	};
	void	Drop_Runs(void);
	bool	Fill_Buffers(bool joined);
	unsigned	Take(const VertexFormatXYZNDUV2 * vertices, unsigned vertex_count, const unsigned short * indices, unsigned index_count);

	std::vector<VertexFormatXYZNDUV2>	Vertices;
	std::vector<unsigned short>			Indices;
	std::vector<RunStruct>					Runs;
	std::vector<int>							Owns;			// (G435) the numbers of somebody's own drawings
	std::vector<OwnStruct>					OwnBoxes;	// and where they are, in the order of Runs
	std::vector<RunStruct>					Joined;		// the same picture in fewer draws; its textures are held by Runs
	std::vector<unsigned short>			JoinedIndices;
	bool					Good;					// all that was drawn is in it
	bool					Filled;				// the buffer holds its corners
	bool					IndicesFilled[2];		// and these its indices, as they were asked for and joined
	int					Turn;					// which of the two buffers: the card may still read the other
	VertexBufferClass *	VertexBuffers[2];
	IndexBufferClass *	IndexBuffers[2][2];
};

/*
** Render2DClass
*/
class Render2DClass : public W3DMPO
{
	W3DMPO_GLUE(Render2DClass)
public:
	Render2DClass( TextureClass* tex = NULL );
	virtual ~Render2DClass(void);

	virtual	void	Reset(void);
	void	Render(void);

	// (G246) While the queue is open Render() lays its geometry by, and all of it goes to the card in one go: when the queue is
	// closed, or before anything else draws or changes how something is drawn (DRAW_WAITING_2D, dx8wrapper.h).
	static void	Open_Queue(void);
	static void	Open_Queue_Over_World(void);
	static void	Close_Queue(void);
	static void	Draw_Queue(void);

	// (G377) Laid by ahead of its turn: what Render() is asked for from Begin_Ahead to End_Ahead is put together, joined and kept, and
	// nothing is drawn or set.  Cut_Ahead: what follows is a part of its own, for something that has to be drawn between the
	// two; it says how many parts there are before it.  Draw_Ahead draws one.  End_Ahead false: something would not wait, and
	// nothing is kept.
	// (G414) more: behind what is laid by already.  keep: how many parts stay when this one is spoiled.
	static bool	Begin_Ahead(bool more = false);
	static int	Cut_Ahead(void);
	static bool	End_Ahead(int keep = 0);
	static bool	Is_Ahead(void);
	// (G416) All that is laid by joined to fewer draws: Begin_Join_Ahead by the main thread, true when there is something to join; Join_Ahead by any
	// one thread before the next Begin_Ahead or Draw_Ahead, or never: then it is done as it is drawn.
	static bool	Begin_Join_Ahead(void);
	static void	Join_Ahead(void);
	static int	Ahead_Parts(void);
	static void	Draw_Ahead(int part);

	// (G269) what follows is drawn as ever and kept as well; End_Keeping says whether all of it could be
	static void	Begin_Keeping(Render2DKeptClass * into, bool only = false);		// (G435) only: kept and not drawn, that is left to Draw_Kept
	static bool	Is_Keeping(void);
	static bool	Is_Keeping_Only(void);
	/* (G435) What the others have to know of what somebody draws in between with means of his own. */
	enum OwnKind {
		OWN_ALONE,			// asks for nothing that is drawn here: any number of them in a row
		OWN_READS,			// shows what lies under it, so it comes behind all of that; any number of them in a row that do not lie on each other
		OWN_READS_ALONE	// the same, never together with others
	};
	static void	Keep_Own(int number, OwnKind kind, const float draws[4], const float reads[4]);		// left, top, right, bottom in pixels
	static bool	End_Keeping(void);
	// own is called with the numbers of those that come together; more: the next that is drawn is somebody's own as well.  even_so: also when
	// not all of it could be kept, what there is of it.
	static bool	Draw_Kept(Render2DKeptClass & kept, void (*own)(const int * numbers, int count, int kind, bool more), bool even_so = false);
	static void	Join_Kept(Render2DKeptClass & kept);
	void	Keep_Here(void);

	void	Set_Coordinate_Range( const RectClass & range );

	void	Set_Texture(TextureClass* tex);
	TextureClass * Peek_Texture( void )			{ return Texture; }
	void	Set_Texture( const char * filename );
	void	Enable_Additive(bool b);
	void	Enable_Alpha(bool b);
	void	Enable_Grayscale(bool b);///<added for generals to draw disabled button states - MW
	void  Enable_Texturing(bool b);
	
	ShaderClass *			Get_Shader( void ) { return &Shader; }
	static ShaderClass	Get_Default_Shader( void );

	// Add Quad
	void	Add_Quad( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long color = 0xFFFFFFFF  );
	void	Add_Quad_Backfaced( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long color = 0xFFFFFFFF  );
	void	Add_Quad( const RectClass & screen, const RectClass & uv, unsigned long color = 0xFFFFFFFF  );
	void	Add_Quad( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, unsigned long color = 0xFFFFFFFF  );
	void	Add_Quad( const RectClass & screen, unsigned long color = 0xFFFFFFFF );

	void	Add_Quad_VGradient( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long top_color, unsigned long bottom_color );
	void	Add_Quad_VGradient( const RectClass & screen, unsigned long top_color, unsigned long bottom_color );
	void	Add_Quad_HGradient( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3, const RectClass & uv, unsigned long left_color, unsigned long right_color );
	void	Add_Quad_HGradient( const RectClass & screen, unsigned long left_color, unsigned long right_color );

	// Add Tri
	void	Add_Tri( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & uv0, const Vector2 & uv1, const Vector2 & uv2, unsigned long color = 0xFFFFFFFF  );

	// Primitive support
	void	Add_Line( const Vector2 & a, const Vector2 & b, float width, unsigned long color = 0xFFFFFFFF );
	void	Add_Line( const Vector2 & a, const Vector2 & b, float width, const RectClass & uv, unsigned long color = 0xFFFFFFFF );
	void	Add_Line( const Vector2 & a, const Vector2 & b, float width, unsigned long color , unsigned long color2);
	void	Add_Line( const Vector2 & a, const Vector2 & b, float width, const RectClass & uv, unsigned long color, unsigned long color2);
	void	Add_Outline( const RectClass & rect, float width = 1.0F, unsigned long color = 0xFFFFFFFF );
	void	Add_Outline( const RectClass & rect, float width, const RectClass & uv, unsigned long color = 0xFFFFFFFF );
	void	Add_Rect( const RectClass & rect, float border_width = 1.0F, uint32 border_color = 0xFF000000, uint32 fill_color = 0xFFFFFFFF);

	void Set_Hidden( bool hide )			{ IsHidden = hide; }

	// Z-value support (this is usefull for playing tricks with the z-buffer)
	void	Set_Z_Value (float z_value)	{ ZValue = z_value; }

	// Move all verts 
	void	Move( const Vector2 & a );

	// Force all alphas 
	void	Force_Alpha( float alpha );
	void	Force_Color( int color );

	// Color access
	DynamicVectorClass<unsigned long> &	Get_Color_Array (void)	{ return Colors; }

	// statics to access the Screen Resolution in Pixels
	static void	Set_Screen_Resolution( const RectClass & screen );
	static const RectClass & Get_Screen_Resolution( void )			{ return ScreenResolution; }

protected:
	Vector2										CoordinateScale;
	Vector2										CoordinateOffset;
	Vector2										BiasedCoordinateOffset;
	TextureClass *								Texture;
	ShaderClass									Shader;
	DynamicVectorClass<unsigned short>	Indices;
	unsigned short								PreAllocatedIndices[60];
	DynamicVectorClass<Vector2>				Vertices;
	Vector2										PreAllocatedVertices[60];
	DynamicVectorClass<Vector2>				UVCoordinates;
	Vector2										PreAllocatedUVCoordinates[60];
	DynamicVectorClass<unsigned long>		Colors;
	unsigned long								PreAllocatedColors[60];
	bool											IsHidden;
	bool											IsGrayScale;
	float											ZValue;

	static RectClass							ScreenResolution;

	bool	Lay_By(void);

	Vector2 Convert_Vert( const Vector2 & v );
	void	  Convert_Vert( Vector2 & vert_out, const Vector2 & vert_in );
	void	  Convert_Vert( Vector2 & vert_out, float x_in, float y_in );
	void	  Update_Bias( void );

	void	Internal_Add_Quad_Vertices( const Vector2 & v0, const Vector2 & v1, const Vector2 & v2, const Vector2 & v3 );
	void	Internal_Add_Quad_Vertices( const RectClass & screen );
	void	Internal_Add_Quad_UVs( const RectClass & uv );
	void	Internal_Add_Quad_Colors( unsigned long color );
	void	Internal_Add_Quad_VColors( unsigned long color1, unsigned long color2 );
	void	Internal_Add_Quad_HColors( unsigned long color1, unsigned long color2 );
	void	Internal_Add_Quad_Indicies( int start_vert_index, bool backfaced = false );
};


/*
** Render2DTextClass
*/
class Render2DTextClass : public Render2DClass {
public:
	Render2DTextClass(Font3DInstanceClass *font=NULL);
	~Render2DTextClass();

	virtual	void	Reset(void);

	Font3DInstanceClass *	Peek_Font( void )				{ return Font; }
	void	Set_Font( Font3DInstanceClass *font );

	void	Set_Location( const Vector2 & loc )				{ Location = loc; Cursor = loc; }
	void	Set_Wrapping_Width (float width)					{ WrapWidth = width; }
	
	// Clipping support
	void	Set_Clipping_Rect( const RectClass &rect )	{ ClipRect = rect; IsClippedEnabled = true; }
	bool	Is_Clipping_Enabled( void ) const				{ return IsClippedEnabled; }
	void	Enable_Clipping( bool onoff )						{ IsClippedEnabled = onoff; }

	void	Draw_Text( const char * text, unsigned long color = 0xFFFFFFFF );
	void	Draw_Text( const WideChar * text, unsigned long color = 0xFFFFFFFF );

	void	Draw_Block( const RectClass & screen, unsigned long color = 0xFFFFFFFF );

	const RectClass & Get_Draw_Extents( void )			{ return DrawExtents; }
	const RectClass & Get_Total_Extents( void )			{ return TotalExtents; }
	const Vector2 & Get_Cursor( void )						{ return Cursor; }

	Vector2	Get_Text_Extents( const WideChar * text );

private:
	Font3DInstanceClass* Font;
	Vector2					Location;
	Vector2					Cursor;
	float						WrapWidth;
	RectClass				DrawExtents;
	RectClass				TotalExtents;
	RectClass				BlockUV;
	RectClass				ClipRect;
	bool						IsClippedEnabled;

	void	Draw_Char( WideChar ch, unsigned long color );
};

#endif	// RENDER2D_H
