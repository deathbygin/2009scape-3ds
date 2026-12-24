// Draws the map image the client shows in its minimap, and finds the symbols that go over it.
#ifndef MINIMAP_H
#define MINIMAP_H

#include "scene.h"
#include "worldmap.h"

#define MINIMAP_SIZE 512
#define MINIMAP_SHOWN (SCENE_SIZE * 4) // without the empty edge, which is 48 wide
#define MINIMAP_WHITE 0xEEEEEEu
#define MINIMAP_RED 0xEE0000u
#define MINIMAP_ICONS 400
#define MINIMAP_KINDS 24

typedef struct {
	int16_t x, y, function; // in scene tiles, and which of the "mapfunction" sprites
	int8_t kind;            // for one that changes with a variable, its place in kinds, otherwise -1
	uint8_t plane;
} MinimapIcon;

typedef struct {
	uint8_t* packed[SCENE_LEVELS]; // the image of each floor
	size_t packedSize;
	MinimapIcon* icons;
	MapIconKind* kinds;
	int iconCount, kindCount;
} Minimap;

// pixels must hold MINIMAP_SIZE * MINIMAP_SIZE values. Scenery's own pictures are only drawn once minimap_build has
// been used, since that reads them.
void minimap_render(Scene* s, int plane, uint32_t* pixels);

// Makes every floor's image and lists the symbols. Only one thread may do this at a time. Returns 0 on success.
int minimap_build(Minimap* m, Scene* s);

// Writes one floor as MINIMAP_SHOWN * MINIMAP_SHOWN 5-6-5 pixels.
void minimap_unpack(const Minimap* m, int plane, uint16_t* out);

// Forgets the images but keeps the lists' room for the next build.
void minimap_clear(Minimap* m);

#endif
