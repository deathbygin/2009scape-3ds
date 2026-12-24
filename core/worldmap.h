// The world map, ported from the client's WorldMap. The cache holds all of it as one group that unpacks to 10 MB, so
// it is read once as a stream, packed again a region at a time, and kept in a file of about 1 MB beside the cache.
#ifndef WORLDMAP_H
#define WORLDMAP_H

#include "sprite.h"
#include "terrain.h"

#define WORLDMAP_ZOOMS 5
#define WORLDMAP_FUNCTIONS 98
#define WORLDMAP_REGIONS_KEPT 40 // more than are ever on screen

typedef struct {
	char name[64];
	int x, y, size;  // in world tiles. size is 0 for small text up to 2 for the largest
	uint32_t colour;
	uint8_t shown, place; // place is whether a search finds it
} MapLabel;

typedef struct {
	int spriteId, stretch;
	uint32_t tint;
	Sprite turns[4]; // read as needed, by quarter turns
	uint8_t have;
} MapScene;

typedef struct {
	uint16_t at;
	uint32_t value;
} MapThing;

// A region ready to draw. Tiles go row by row from the north.
typedef struct {
	int column, row; // -1 for none
	long used;
	uint8_t empty;
	uint16_t ground[4096];
	uint8_t over[4096], overShape[4096], over2[4096], over2Shape[4096], walls[4096];
	MapThing *scenes, *icons;
	int sceneCount, iconCount;
} MapRegion;

typedef struct {
	int locId, function;
	int varbit, varp, count; // for those that change with a variable
	int functions[16];
} MapIconKind;

typedef struct {
	int minX, minY, columns, rows; // minX and minY in regions
	int startX, startY, startZoom;
	uint8_t* packed;
	size_t packedSize;
	const uint32_t* places; // where each region's four parts are in packed
	MapIconKind* kinds;
	int kindCount;
	MapScene* scenes;
	int sceneCount;
	Sprite icons[WORLDMAP_FUNCTIONS];
	int iconCount;
	MapLabel* labels;
	int labelCount;
	int32_t overlays[257]; // 0 for none and -1 for one that only hides
	const TerrainTypes* types;
	const uint32_t* palette;
	MapRegion* regions[WORLDMAP_REGIONS_KEPT];
	long clock;
	int fromFile; // the file was there already
} WorldMap;

// The kind of symbol to show for something, which may depend on a variable. -1 for none.
int worldmap_icon_function(const MapIconKind* k, int (*varbit)(int id), const int32_t* varps);

// Reads the small pictures that stand for scenery, which the small map uses too. Returns how many. Free with
// worldmap_free_scenes. turns is how many quarter turns, and only worldmap_scene_turned makes those after the first.
int worldmap_load_scenes(Js5Cache* cache, MapScene** out);
const Sprite* worldmap_scene_turned(MapScene* s, int turns);
void worldmap_free_scenes(MapScene* scenes, int count);

// Pixels for each tile at each zoom, in 65536ths, and what the original calls it in percent.
extern const int WORLDMAP_SCALES[WORLDMAP_ZOOMS];
extern const int WORLDMAP_PERCENTS[WORLDMAP_ZOOMS];

// Reads everything, making the file first if it is missing or old. progress goes up to 100, and setting *stop makes it
// give up. This takes seconds the first time, so it belongs on another thread. Returns 0 on success.
int worldmap_open(WorldMap* map, Js5Cache* cache, const TerrainTypes* types, const uint32_t* palette, const char* path, volatile int* progress, volatile int* stop);
void worldmap_close(WorldMap* map);

// Draws the map with a map pixel at the top left. Pixels are 5-6-5, row by row. highlight is a kind of symbol to mark, or
// -1, and hidden says which kinds are off, or NULL. No more than most regions are unpacked, and it returns how many of
// those wanted were left out.
int worldmap_draw(WorldMap* map, uint16_t* pixels, int width, int height, int left, int top, int zoom, int most, int highlight, int glow, int (*varbit)(int id), const int32_t* varps);

// Between world tiles and map pixels.
int worldmap_pixel_x(const WorldMap* map, int tileX, int zoom);
int worldmap_pixel_y(const WorldMap* map, int tileY, int zoom);
int worldmap_tile_x(const WorldMap* map, int pixel, int zoom);
int worldmap_tile_y(const WorldMap* map, int pixel, int zoom);

#endif
