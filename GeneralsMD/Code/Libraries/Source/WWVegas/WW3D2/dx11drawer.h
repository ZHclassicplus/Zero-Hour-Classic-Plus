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

/*
** (G308) The models of a picture drawn a kind at a time: what the card holds for it.
**
** Late in a match of sixty-four bases a picture holds some five thousand pieces of models, thirty triangles
** each, and they went out in two thousand three hundred draws: every player has the models in his own colour,
** each colour is a texture of its own and a copy of the model with vertices of its own.  Beyond All Reason's
** engine draws all of its units from a few big buffers with one command for each kind of state; Direct3D 11
** has no such command, but the vertex program can look everything up itself:
**
** - a shelf holds the textures of one size, format and number of levels as the slices of one array;
** - the pieces of the models lie in one buffer of vertices and one of indices, and what is the same byte for
**   byte lies there once;
** - a table holds the materials' numbers, and each picture brings its places (what a mesh's vertices are
**   multiplied by), its lights, its tasks (a piece in the picture: which place, material, lights, slices) and
**   its clusters: up to thirty-two triangles of a task's piece, an instance of the draw.
**
** So one draw takes any number of pieces with the same states and programs, whatever their model, colour,
** texture, material and light.  The generated program's half is VertexPipelineDescription::Pulled, the draws
** are DX11BackendClass::Draw_Pulled, and who goes this way is decided in meshdrawer.cpp.
**
** What lies on the shelves and in the store is never taken out singly.  Release lets go of all of it and
** counts Generation up, and every place given out before is void then.
*/

#ifndef DX11DRAWER_H
#define DX11DRAWER_H

#include <map>
#include <vector>

struct ID3D11Buffer;
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Resource;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;

class DX11DrawerClass
{
public:
	DX11DrawerClass();
	~DX11DrawerClass();
	void Release();
	unsigned Generation() const { return Turn; }

	enum
	{
		SLICE_BITS = 11, SLICES_MOST = 1 << SLICE_BITS, SHELVES_MOST = 256,
		CLUSTER_TRIANGLES = 32, CLUSTER_CORNERS = CLUSTER_TRIANGLES * 3,
		PLACE_ROWS = 12, MATERIAL_ROWS = 5, LIGHT_ROWS = 29, TASK_WORDS = 8, CLUSTER_WORDS = 4,		///< as the program reads them (ffvertex.cpp)
		MATERIALS_MOST = 4096, NUMBERS_MOST = 1048576,		///< (G363) 65536 clusters were too few for a whole map in view
	};

	// The texture behind a view, copied onto the shelf of its like.  The answer is its place, the shelf
	// << SLICE_BITS | the slice, or -1 when it can lie on none.  `place` is where an earlier copy of the
	// same texture lies (-1: nowhere): it is written over when it is of the same kind still.
	int Shelve(ID3D11Device * device, ID3D11DeviceContext * context, ID3D11ShaderResourceView * view, int place);
	ID3D11ShaderResourceView * Shelf_View(unsigned shelf) const { return shelf < Shelves.size() ? Shelves[shelf].View : NULL; }
	unsigned long long Texture_Bytes() const { return TextureBytes; }

	// A piece's triangles, as the program takes them: where its corners begin among the indices, how many, and
	// what is added to each.
	struct Piece
	{
		unsigned FirstCorner;
		unsigned Corners;
		unsigned BaseVertex;
	};
	// All the vertices of the model's buffer and the piece's indices into them, as they lie there: only what the
	// piece uses is stored, in the order it uses it; a strip becomes a list.
	// False: a format that is not taken (Takes_Format), or no room was made for them.
	static bool Takes_Format(unsigned format);
	// (G417) How many vertices the store should have room for when it is made: growing means a buffer of twice the size and all of the old one
	// copied, which late in a match of 64 was 200 MB and 40 ms in the middle of a picture.
	void Expect(unsigned vertices) { ExpectedVertices = vertices; }
	// bones: for each vertex the place it hangs on, counted from its task's; NULL when all hang on that one.
	bool Store(ID3D11Device * device, ID3D11DeviceContext * context, unsigned format, unsigned stride, const unsigned char * vertices,
		unsigned vertex_total, const unsigned short * indices, unsigned index_count, bool strip, const unsigned short * bones, Piece & piece);

	// Seventeen floats: ambient, diffuse, specular, emissive and the power.  The answer is its number, -1 when the table is full.
	int Material(ID3D11Device * device, ID3D11DeviceContext * context, const float values[17]);

	// A picture's own, to be written by any thread from Open to Close, whole or not at all, and read by nobody.
	struct Room
	{
		float * Places;
		unsigned * Clusters;
		unsigned * Tasks;
		float * Lights;
		unsigned PlaceRoom;
		unsigned ClusterRoom;
		unsigned TaskRoom;
		unsigned LightRoom;
	};
	bool Open(ID3D11Device * device, ID3D11DeviceContext * context, unsigned places, unsigned clusters, unsigned tasks, unsigned lights, Room & room);
	void Close(ID3D11DeviceContext * context);
	bool Is_Open() const { return Opened; }

	// The seven views the program reads, in the order of their registers, and the stream of the instances' numbers.
	enum { VIEW_COUNT = 7 };
	bool Views(ID3D11ShaderResourceView * views[VIEW_COUNT]) const;
	ID3D11Buffer * Numbers(ID3D11Device * device);

	// (G336) The sorting pool's own (sortingrenderer.cpp): a number for each vertex of a batch, and the rows its classes are told by,
	// four numbers each.  To be written from Open to Close, whole or not at all.
	unsigned * Open_Pool(ID3D11Device * device, ID3D11DeviceContext * context, bool rows, unsigned count);
	void Close_Pool(ID3D11DeviceContext * context, bool rows);
	ID3D11ShaderResourceView * Pool_View(bool rows) const { return rows ? PoolRows.View : PoolPlaces.View; }

	// (G412) A pool that is put together beside the picture: its corners, a number for each and the rows of its classes, to be written by
	// any thread from Open_Begun to Close_Begun and read by none.  Its indices come last, four bytes each.
	struct BegunRoom
	{
		unsigned char * Corners;
		unsigned * Numbers;
		unsigned * Rows;
		unsigned CornerRoom;			///< how many there is room for, of both
		unsigned RowRoom;
	};
	bool Open_Begun(ID3D11Device * device, ID3D11DeviceContext * context, unsigned corners, unsigned corner_bytes, unsigned rows, BegunRoom & room);
	void Close_Begun(ID3D11DeviceContext * context);
	unsigned * Open_Begun_Indices(ID3D11Device * device, ID3D11DeviceContext * context, unsigned count);
	void Close_Begun_Indices(ID3D11DeviceContext * context);
	ID3D11ShaderResourceView * Begun_View(bool rows) const { return rows ? BegunRows.View : BegunNumbers.View; }
	ID3D11Buffer * Begun_Corners() const { return BegunCorners.Buffer; }
	ID3D11Buffer * Begun_Indices() const { return BegunIndices.Buffer; }

	void Picture_Ended() { ++Pictures; }		///< (G424) see Stream
	bool Writes_On(ID3D11Device * device);

	// for the log
	void Describe(char * text, unsigned size) const;

private:
	DX11DrawerClass(const DX11DrawerClass &);
	DX11DrawerClass & operator=(const DX11DrawerClass &);

	struct Shelf
	{
		unsigned Format;				///< the texture's DXGI_FORMAT
		unsigned ViewFormat;
		unsigned Width;
		unsigned Height;
		unsigned Levels;
		unsigned Used;					///< (compared up to here)
		unsigned Capacity;
		unsigned SliceBytes;
		ID3D11Texture2D * Texture;
		ID3D11ShaderResourceView * View;
	};
	struct Stream
	{
		unsigned Stride;				///< an element's bytes
		unsigned ViewFormat;
		unsigned ViewStride;		///< the bytes of what the view reads
		unsigned Used;
		unsigned Capacity;
		ID3D11Buffer * Buffer;
		ID3D11ShaderResourceView * View;
		void * Mapped;
		/* (G424) A picture's own is written anew every picture.  To empty it asks the driver for other memory, which for the drawer's was a third
			 of a millisecond a picture with a whole map in view: it has as many buffers as the card can be pictures behind, and they take turns.
			 The one that has rested longest is written where it lies once the last picture that read it is RESTS_FOR pictures back. */
		enum { RESTS_MOST = 24, RESTS_FOR = 5 };
		struct Rest
		{
			ID3D11Buffer * Buffer;
			ID3D11ShaderResourceView * View;
			unsigned Capacity;
			unsigned Picture;
		};
		Rest Rests[RESTS_MOST];		///< a ring of them, from FirstRest on
		unsigned FirstRest;
		unsigned RestCount;
		unsigned Picture;					///< the last one Buffer was written for
		unsigned Most;						///< the largest capacity there has been
	};
	bool Make_Shelf(ID3D11Device * device, ID3D11DeviceContext * context, Shelf & shelf, unsigned capacity);
	static bool Make_Stream(ID3D11Device * device, ID3D11DeviceContext * context, Stream & stream, unsigned capacity, bool dynamic, const void * filled = NULL);
	static bool Make_Room(ID3D11Device * device, ID3D11DeviceContext * context, Stream & stream, unsigned more, unsigned first);
	void * Open_Stream(ID3D11Device * device, ID3D11DeviceContext * context, Stream & stream, unsigned count, unsigned first, unsigned kind);		// (G412), (G424)
	static void Close_Stream(ID3D11DeviceContext * context, Stream & stream);
	static void Drop(Stream & stream);

	unsigned Turn;
	unsigned Pictures;				///< (G424)
	int WritesOn;							///< (G424) whether what a view reads may be written without being emptied; -1: not asked yet
	std::vector<Shelf> Shelves;
	unsigned long long TextureBytes;
	Stream Vertices;
	Stream Indices;
	Stream Materials;
	Stream Places;
	unsigned ExpectedVertices = 0;
	Stream Clusters;
	Stream Tasks;
	Stream Lights;
	Stream PoolPlaces;
	Stream PoolRows;
	Stream BegunCorners;		///< (G412)
	Stream BegunNumbers;
	Stream BegunRows;
	Stream BegunIndices;
	bool Opened;
	ID3D11Buffer * NumberStream;
	unsigned StoredPieces;
	unsigned AskedPieces;
	typedef std::pair<unsigned long long, unsigned long long> Mark;		///< two hashes of all that makes a piece
	std::map<Mark, Piece> KnownPieces;
	struct MaterialValues
	{
		float Values[17];
		bool operator<(const MaterialValues & other) const;
	};
	std::map<MaterialValues, unsigned> KnownMaterials;
};

#endif // DX11DRAWER_H
