// Loads the map around a world tile from the cache, as the client does when the server sends a new region.
#ifndef WORLD_H
#define WORLD_H

#include "mesh.h"

typedef struct RegionKey {
	int32_t region, key[4];
} RegionKey;

typedef struct {
	Js5Cache cache;
	TerrainTypes types;
	uint32_t palette[65536];
	struct RegionKey* keys; // those of the file, by region
	int keyCount;
	const int32_t* varps; // the server's variables for the next build, or NULL
	SceneWindow window; // what the next build makes geometry for
	PlacedList* record; // where it lists what it places, or NULL
	uint8_t noSeabed, noDecor; // leaves out what is under water, and plants and stones with no use
	volatile int cancel; // set from another thread to make a build in progress give up
} World;

typedef struct {
	long readMs, locsMs, tilesMs, mergeMs;
	long objects;
} WorldTiming;

typedef long (*WorldClock)(void);

// keysPath is a JSON file of region keys. On the live server these will arrive over the network instead.
extern void (*world_step_hook)(void); // called once the cache is open
int world_open(World* w, const char* cacheDir, const char* keysPath, double brightness);
void world_close(World* w);

// Whether an area round this zone is one where some of the land is left empty, which it is not in the areas beside it.
int world_leaves_out(int zoneX, int zoneY);

// Makes the geometry of more of a scene that world_build_zone built, whose objects have been freed but not its terrain,
// from the list it recorded. scene->window says of what. In timing, read is the models, place the sea bed and the rest.
int world_build_more(World* w, Scene* scene, const PlacedList* placed, int zoneX, int zoneY, const int32_t (*pieces)[13][13], WorldClock clock, WorldTiming* timing);

// Builds the scene centred on a world tile. originX and originY give the world tile at scene position 0,0.
int world_build(World* w, Scene* scene, int tileX, int tileY, WorldClock clock, WorldTiming* timing);

#define WORLD_CANCELLED (-40)

#define WORLD_ZONES 13 // a scene is this many zones of 8x8 tiles each way

// Builds the scene for a zone, with region keys from the server. With keys NULL, the key file is used.
// With pieces, the scene is put together from copies: each level and zone holds where on the real map to copy from,
// packed as the server sends it (level, zone x, zone y, quarter turns), or -1 for nothing. The keys are then those of
// the source regions, in the order they first appear.
int world_build_zone(World* w, Scene* scene, int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, const int32_t (*pieces)[WORLD_ZONES][WORLD_ZONES], WorldClock clock, WorldTiming* timing);

// The part of that which reads the ground and objects of a scene made of pieces, for the comparison with the Java client.
int world_read_pieces(World* w, Scene* scene, const int32_t (*pieces)[WORLD_ZONES][WORLD_ZONES], const int32_t (*keys)[4], int keyCount, WorldClock clock, long* groundDone);

#endif
