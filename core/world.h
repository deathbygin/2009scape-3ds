// Loads the map around a world tile from the cache, as the client does when the server sends a new region.
#ifndef WORLD_H
#define WORLD_H

#include "mesh.h"

typedef struct {
	Js5Cache cache;
	TerrainTypes types;
	uint32_t palette[65536];
	int32_t (*keys)[4];
	uint8_t* hasKey;
	const int32_t* varps; // the server's variables for the next build, or NULL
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
