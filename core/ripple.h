// The pattern on the surface of water, as RidgedNoiseTexture makes it.
#ifndef RIPPLE_H
#define RIPPLE_H

#include <stdint.h>

#define RIPPLE_SIZE 64
#define RIPPLE_SLICES 64 // the pattern moves by going through these, and the last leads back to the first

// One slice, as the light it adds and how solid it is for every point.
void ripple_make(int slice, uint8_t* light, uint8_t* solid);

#endif
