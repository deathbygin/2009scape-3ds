// The shadows that scenery and upper floors cast on the ground, for a whole map or one 8x8-tile square of it, as
// ShadowManager and GlModel.projectShadow make them.
#ifndef SHADOW_H
#define SHADOW_H

#include "sprite.h"
#include "mesh.h"

#define SHADOW_TEXELS 128 // across a square, so 16 to a tile
#define SHADOW_SIDE (SHADOW_TEXELS + 2) // with one more on each side, to soften the edges
// How far a shadow reaches east and north for its height, in 256ths. It is 213 both ways but for places with a light of
// their own, where it may also fall the other way or straight down.
#define SHADOW_LIGHT_MOST 256
extern int shadowLight[2];
#define SHADOW_REACH 14 // tiles, the furthest that something tall throws one
#define SHADOW_FLOOR_SHAPES 13

#define SHADOW_MAP_SIDE (SHADOW_TEXELS * MESH_SECTOR_GRID + 2)
#define SHADOW_WORDS(side) (((side) + 31) / 32)

typedef struct {
	uint32_t* rows; // SHADOW_WORDS(side) for each of side rows
	int side;
} ShadowBits;

void shadow_clear(ShadowBits* b);

// Adds a triangle, whose corners are x and north in game units from the south-west corner, after shadow_project.
// Those that face away from the light add nothing.
void shadow_triangle(ShadowBits* b, const int* x, const int* z);

// Where the shadow of a point falls. below is how far it is above the ground, which is negative since heights go down.
static inline int shadow_project(int across, int below, int way) {
	return across - (below * shadowLight[way] >> 8);
}

// How each tile of the upper floors casts a shadow: 0 for not at all, 1 for all of it, or else a shape, its turn, and
// whether it is the part under the overlay that does.
typedef uint8_t ShadowFloors[SCENE_LEVELS - 1][SCENE_SIZE][SCENE_SIZE];
void shadow_find_floors(const TerrainScene* t, const TerrainTypes* types, ShadowFloors out);

// The shapes, 16 rows of 16 bits each. Returns 0 on success.
typedef uint16_t ShadowShapes[SHADOW_FLOOR_SHAPES][16];
int shadow_load_shapes(Js5Cache* cache, ShadowShapes out);

// Adds one tile of an upper floor, at a place in game units from the south-west corner, before it is projected.
void shadow_floor(ShadowBits* b, const ShadowShapes shapes, int kind, int x, int z, int below);

// All upper floors that can reach a square whose south-west corner is at x and y, or those of the whole map, which is
// span tiles wide. x and y are in tiles.
void shadow_floors(ShadowBits* b, const ShadowShapes shapes, const ShadowFloors floors, const int32_t (*heights)[105][105], int x, int y, int span);

// Triangles of a thing standing where the ground is at base. Without indices the vertices come one after the other.
// left and low are where the south-west corner is.
void shadow_triangles(ShadowBits* b, const uint8_t* vertices, const uint16_t* indices, uint32_t count, int base, int left, int low);

// How high the ground at the foot of the map is, under the middle of an object.
int shadow_ground(const int32_t (*heights)[105], int x, int y, int width, int length);

// Everything in a mesh, added to a whole map, whose south-west corner is at left and low in the mesh's own units.
void shadow_objects(ShadowBits* b, const Mesh* mesh, const int32_t (*heights)[105][105], int left, int low);

// Everything in the mesh, and all floors, on a whole map.
void shadow_whole(ShadowBits* b, const Mesh* mesh, const ShadowShapes shapes, const ShadowFloors floors, const int32_t (*heights)[105][105]);

// Makes the picture of a square for the GPU: 4 bits of darkness for each texel, in blocks of 8 by 8. Returns a number that tells
// one picture from another, or 0 if there is no shadow at all.
#define SHADOW_PICTURE (SHADOW_TEXELS * SHADOW_TEXELS / 2)
uint32_t shadow_picture(const ShadowBits* b, int squareX, int squareY, uint8_t* out);

#endif
