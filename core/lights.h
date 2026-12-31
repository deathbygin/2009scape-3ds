// The lamps and the light and fog of each part of a map, which the map files hold after the ground.
#ifndef LIGHTS_H
#define LIGHTS_H

#include <stddef.h>
#include <stdint.h>

#define LIGHTS_ZONES 13

typedef struct {
	int16_t x, y, z;    // where it hangs in game units from the map's corner. y goes down, as heights do
	uint8_t radius;     // in tiles, and half a tile more
	uint8_t level, tileX, tileY;
	uint8_t up, down;   // it also lights every floor above, and below. Otherwise only its own
	uint8_t kind, least, reach; // how it flickers, and between which strengths, in 64ths
	uint8_t faster;     // 1 for the slowest
	uint16_t phase;
	uint16_t colour;    // in the game's palette
} MapLight;

typedef struct {
	uint32_t colour, fog; // 0xRRGGBB
	float ambient, sun;
	int16_t sunX, sunY, sunZ;
	uint16_t fogDepth;
} MapAir;

#define LIGHTS_AIRS 32
typedef struct {
	MapLight* lamps;
	int count, room;
	MapAir airs[LIGHTS_AIRS]; // the first is what a place without its own has
	int airCount;
	uint8_t zones[LIGHTS_ZONES][LIGHTS_ZONES]; // which one each 8x8-tile square has
} MapLights;

void lights_init(MapLights* l);

// Reads what is after the ground of a map file placed at localX, localY. region is its number in the world.
void lights_read(MapLights* l, const uint8_t* data, size_t size, size_t from, int localX, int localY, int region, const int32_t (*heights)[105][105]);

// The same for one 8x8 piece of it.
void lights_read_piece(MapLights* l, const uint8_t* data, size_t size, size_t from, int fromLevel, int pieceX, int pieceY,
	int level, int localX, int localY, int rotation, const int32_t (*heights)[105][105]);

// How strong a lamp is now, from 0 to 1. cycles is the client's clock, 50 to the second.
void lights_flicker_init(void);
float lights_strength(const MapLight* lamp, uint32_t cycles, int still);

#endif
