// Turns a built scene into GPU-ready indexed geometry, one 8x8-tile chunk at a time.
#ifndef MESH_H
#define MESH_H

#include "scene.h"

#define MESH_MAX_CHUNKS 320
#define MESH_VERTEX_SIZE 12
#define MESH_SECTOR_GRID 13

// A vertex is x, y, z and a spare number as int16, then r, g, b, a. A textured one has its place in the texture instead of
// some of that: across in the spare number, always odd there and even elsewhere, and down in g and b. r is then the light.
#define MESH_TEXTURE_UNIT 1024   // one whole texture
#define MESH_TEXTURE_MIDDLE 32768 // what counts as nought in g and b
#define MESH_LIGHT 2             // r for one step of light, where 128 would be the texture's own colours

// Triangles of one texture, in one part of one cell.
// Added to the texture of water at the foot of the map, which can be drawn so that what is under it shows.
#define MESH_WATER 2048

typedef struct {
	uint32_t start : 20, cell : 4, part : 5;
	uint32_t count : 20, texture : 12;
} MeshRun;

// Part of something drawn by itself. The texture is -1 for the triangles without one, which come first.
typedef struct {
	int texture;
	uint32_t start, count;
} MeshPiece;
#define MESH_PIECES 8 // textures beyond these are drawn in their average colour

// What one part of a cell takes up: x, y and z, in steps from the middle of its chunk. It may be a little larger than the
// part, and never smaller.
typedef struct {
	int8_t low[3], high[3];
} MeshBox;

typedef struct {
	uint32_t used[16];             // for each cell, which of its parts have anything in them
	int16_t middle[3], shift[3];   // a step is 1 << shift game units
	MeshBox boxes[];               // of those parts, in order
} MeshBoxes;

typedef struct {
	uint32_t start, count;
	uint32_t mainCount; // the part before the ground decor, which comes last in every cell
	int16_t minX, maxX, minY, maxY, minZ, maxZ; // true bounds in game units
	uint8_t used;
} MeshCell;

typedef struct {
	uint32_t sector, vertexCount, indexCount, runCount, groundCount, washCount;
	uint8_t* vertices;
	uint16_t* indices; // the cells, and then the textured triangles
	MeshRun* runs;     // the textured triangles, by texture, then cell, then part
	uint16_t* ground;  // the lowest ground once more, which is what shadows fall on
	uint16_t* wash;    // all that is under water once more, right after ground. Its corners have the colour of the water and how much of it
	MeshCell cells[16]; // 2x2-tile cells in Morton order
	MeshBoxes* boxes;
	uint16_t groundEnds[16], washEnds[16]; // where each cell ends in those two
} MeshChunk;

// Where one placed object lives in the index data, so it can be hidden later. One with textures is in several places.
typedef struct {
	uint32_t start : 31, more : 1; // more when the next entry is of the same object
	uint32_t count : 18, casts : 1, width : 5, length : 5; // casts when it has a shadow. The rest is how many tiles it covers
	uint16_t chunk;
	uint8_t level, x, y, layer;
	uint16_t id;
} MeshObject;

#define MESH_MAX_OBJECTS 60000

// Where each tile of each floor ends within a cell, in triangles from its start, so that floors above can be left out.
// First the main part and then the ground decor, each by floor and then by tile: x and y odd are 2 and 1.
#define MESH_CELL_PARTS (2 * SCENE_LEVELS * 4)
typedef uint16_t MeshParts[16][MESH_CELL_PARTS]; // a part's number fits a bit of 32

typedef struct {
	MeshChunk chunks[MESH_MAX_CHUNKS];
	MeshParts* parts; // one for each chunk
	uint32_t chunkCount;
	uint8_t* pool;
	size_t poolSize, poolUsed;
	long triangles, vertices;
	MeshObject* objects;
	uint32_t objectCount;
} Mesh;

// Fills mesh using pool, which must be GPU-accessible on the 3DS. Returns 0 on success.
// The floor a stored level is part of. A bridge is stored one up, over what is under it.
static inline int mesh_floor(const TerrainScene* t, int level, int x, int y) {
	return level > 0 && t->flags[1][x][y] & 2 ? level - 1 : level;
}

int mesh_build(Mesh* mesh, const Scene* scene, const uint32_t* palette, uint8_t* pool, size_t poolSize);

// Keeps only the chunks touching a square of tiles and packs them together at pool, which must not be after the
// mesh's present place. Placed objects are forgotten, since they no longer match.
void mesh_trim(Mesh* mesh, uint8_t* pool, int minX, int minY, int maxX, int maxY);

// Writes the objects on one tile as a plain triangle list, in pieces counted in vertices. pieces has room for MESH_PIECES.
// Returns the number of vertices.
size_t mesh_emit_tile(const Scene* scene, const uint32_t* palette, int level, int x, int y, uint8_t* out, size_t maxVertices, MeshPiece* pieces, int* pieceCount);

// Splits a lit model into corners, each a vertex with one colour, so that animation only changes positions.
// Each output needs room for three entries per triangle. cornerAcross gets the spare number of each vertex. pieces has
// room for MESH_PIECES, counted in indices. Without them everything is in average colours. cornerBone gets the label that animated transparency goes by,
// and may be NULL. Returns the number of corners, or -1 on failure.
int mesh_index_model(const ModelSource* scene, const uint32_t* palette, const SceneBase* model, uint16_t* cornerVertex, uint8_t* cornerBone, const uint8_t* labels, int16_t* cornerAcross, uint8_t* colours, uint16_t* indices, uint32_t* indexCount, MeshPiece* pieces, int* pieceCount);

#endif
