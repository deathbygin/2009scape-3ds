// Makes the textures. The cache holds no pictures, only the steps that draw them, as in the client's Texture classes.
#ifndef TEXTURE_H
#define TEXTURE_H

#include <stdbool.h>
#include "js5.h"

#define TEXTURE_MOST 4096

typedef struct {
	uint16_t id;
	uint8_t size;     // 64 or 128, both ways
	uint8_t opaque;   // if not, black is a hole
	int8_t moveU, moveV; // how it slides, in pixels of its own per client cycle
} TextureInfo;

typedef struct {
	Js5Cache* cache;
	uint32_t count;
	uint8_t *used;    // drawn in the standard mode
	uint8_t *opaque, *small;
	uint8_t* scratch; // the generator's own state
} TextureSet;

// Lends a finished texture to what draws on the processor: red, green and blue bytes in rows. False if there is none.
// Only for the game's own thread, and only good until it is asked for others.
typedef struct {
	const uint8_t* rgb;
	int size, opaque;
} TexturePixels;
extern bool (*texture_pixels_hook)(int id, TexturePixels* out);

// Indices 8, 9 and 26 of the cache must be loaded. Returns 0 on success.
int texture_open(TextureSet* set, Js5Cache* cache);
void texture_close(TextureSet* set);

// Draws one texture as 0xRRGGBB, row by row. pixels needs room for 128 * 128. Returns 0 on success.
// brightness is the display gamma exponent, as for the palette.
// The uneven pattern that flames flicker by, from 0 to about 4096.
void texture_light_noise(int16_t out[2048]);

int texture_make(TextureSet* set, int id, double brightness, uint32_t* pixels, TextureInfo* info);

#endif
