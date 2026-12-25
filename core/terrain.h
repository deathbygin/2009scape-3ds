// Terrain decoding and tile building, ported from the revision 530 client's software path.
#ifndef TERRAIN_H
#define TERRAIN_H

#include <stdint.h>
#include "js5.h"
#include "lights.h"

#define SCENE_SIZE 104
#define SCENE_LEVELS 4
#define TILE_NO_COLOR 12345678
#define TERRAIN_WATER_LIGHT 1.089f // how bright the colour of deep water is: the sun and the sky on it

typedef struct {
	int saturation, weightedHue, lightness, chroma;
	uint8_t noShadow; // an upper floor of it lets the light through
} FluDef;

typedef struct {
	int baseColor, secondaryColor, texture;
	uint8_t occludeUnderlay, noShadow;
	int waterColor;     // for water: its colour, and how deep one sees
	uint8_t waterClear; // in 16ths of a tile
} FloDef;

typedef struct {
	FluDef* flu;
	FloDef* flo;
	uint32_t fluCount, floCount;
	uint16_t* textureAverage;
	uint8_t* textureOpaque; // 0 for those with holes, such as snow
	uint8_t* textureRepeating;
	uint8_t* textureWater; // 1 for the surface of water
	uint32_t textureCount;
	int water; // the overlay that is open water
} TerrainTypes;

typedef struct {
	int colorSW, colorSE, colorNE, colorNW, flatColor, texture;
	uint8_t flat;
} PlainTile;

typedef struct {
	int texture, flatColor, underlayRgb;
	int vx[6], vy[6], vz[6];
	int ca[6], cb[6], cc[6], tex[6];
	uint8_t ta[6], tb[6], tc[6];
	uint8_t shape, rotation, flat, vertexCount, triangleCount;
} ShapedTile;

// The ground under water.
typedef struct {
	uint8_t depth[105][105];                  // below the surface, in 16ths of a tile
	uint8_t underlay[SCENE_SIZE][SCENE_SIZE]; // what it is made of, 0 if there is nothing there
	uint8_t open[SCENE_SIZE][SCENE_SIZE];     // set where nothing but the colour of the water is seen
	uint8_t water[SCENE_SIZE][SCENE_SIZE];    // one more than the overlay of the water over or beside it, 0 where it is dry
	uint16_t colour[SCENE_SIZE][SCENE_SIZE];
	uint8_t light[105][105];
} Seabed;

typedef struct {
	int32_t heights[SCENE_LEVELS][105][105];
	uint8_t underlay[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	uint8_t overlay[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	uint8_t shape[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	uint8_t angle[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	uint8_t flags[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	uint8_t footing[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE]; // how thick a rug or walkway is there, in 128ths of a tile
	uint8_t shelf[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE]; // how high dropped items lie on furniture, in 64ths of a tile
	int8_t shadow[SCENE_LEVELS][105][105];
	int32_t plainIndex[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	int32_t shapedIndex[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	PlainTile* plain;
	ShapedTile* shaped;
	uint32_t plainCount, plainCapacity, shapedCount, shapedCapacity;
	Seabed* seabed; // NULL if there is none. terrain_scene_free drops it
	MapLights* lights; // the same
	int originX, originY; // world tile at scene position 0,0
	uint8_t blank[SCENE_LEVELS][105][105]; // set where there is no land, which is shaded from the start
	const uint16_t* only; // when set, a bit for each 8x8-tile sector to build tiles for, a row for each from the south
} TerrainScene;

int terrain_load_types(Js5Cache* cache, TerrainTypes* types);
void terrain_free_types(TerrainTypes* types);

// brightness is the display gamma exponent; the client uses 0.6 to 0.9.
void terrain_build_palette(uint32_t* palette, double brightness);

// The colour of blended ground, and of an overlay, on the world map. An overlay is -1 if it only hides what is below.
uint32_t terrain_ground_colour(const uint32_t* palette, int lightness, int saturation, int hue);
int32_t terrain_overlay_colour(const TerrainTypes* types, const uint32_t* palette, int overlay);

void terrain_scene_init(TerrainScene* scene, int originX, int originY);
void terrain_scene_free(TerrainScene* scene);
void terrain_drop_tiles(TerrainScene* scene); // and the shadows, so that some can be built again

// Reads one 64x64 map file placed at local position localX, localY. Returns 0 on success.
int terrain_read_region(TerrainScene* scene, const uint8_t* data, size_t size, int localX, int localY);

// Fills a region that has no map file, as the client does.
void terrain_clear_region(TerrainScene* scene, int level, int localX, int localY);

// For scenes put together from 8x8 pieces. A map file has no index, so this notes where each run of eight tiles starts.
#define TERRAIN_STARTS (SCENE_LEVELS * 64 * 8)
// Returns where the ground ends.
size_t terrain_find_pieces(const uint8_t* data, size_t size, uint32_t* starts);

// Copies one piece, turned by quarter turns. pieceX and pieceY pick it within its region, from 0 to 7.
void terrain_read_piece(TerrainScene* scene, const uint8_t* data, size_t size, const uint32_t* starts, int fromLevel, int pieceX, int pieceY,
	int level, int localX, int localY, int rotation);

// The same for the map of what is under water. scene->seabed has to be there.
void terrain_read_seabed(TerrainScene* scene, const uint8_t* data, size_t size, int localX, int localY);
void terrain_read_seabed_piece(TerrainScene* scene, const uint8_t* data, size_t size, const uint32_t* starts, int pieceX, int pieceY,
	int localX, int localY, int rotation);

void terrain_clear_piece(TerrainScene* scene, int level, int localX, int localY);

// Builds tiles. Shadows must already be in scene->shadow.
int terrain_build(TerrainScene* scene, const TerrainTypes* types, const uint32_t* palette,
	int hueJitter, int lightnessJitter, int allLevelsVisible, int centralPlane);

// Builds the seabed, once the tiles are there.
void terrain_build_seabed(TerrainScene* scene, const TerrainTypes* types);

// Whether a tile has a seabed that can be seen.
int terrain_seabed_shows(const TerrainScene* scene, int x, int y);

// The colour of one corner of the seabed itself.
uint32_t terrain_seabed_colour(const TerrainScene* scene, const uint32_t* palette, int x, int y, int cornerX, int cornerY);

// What the water of a tile lays over something this far under it: its colour, and above that how much of it there is.
uint32_t terrain_water_wash(const TerrainScene* scene, const TerrainTypes* types, int x, int y, int deep);

#endif
