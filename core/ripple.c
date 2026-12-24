#include "ripple.h"

#include <math.h>

static int16_t permutations[512];
static int smooth[4096];
static int ready = 0;

// java.util.Random, and RandomUtils.nextInt on top of it.
static uint64_t seedNow;

static int32_t next_int(void) {
	seedNow = (seedNow * 0x5DEECE66Dull + 0xBull) & ((1ull << 48) - 1);
	return (int32_t)(uint32_t)(seedNow >> 16);
}

static int bounded(int bound) {
	if ((bound & (bound - 1)) == 0) return (int)(((int64_t)(uint32_t)next_int() * bound) >> 32);
	int32_t threshold = (int32_t)(0x80000000u - (uint32_t)(0x100000000ll % bound)), sample;
	do sample = next_int(); while (threshold <= sample);
	int correction = (bound - 1) & (sample >> 31);
	return correction + (int)((int32_t)((uint32_t)sample + ((uint32_t)sample >> 31)) % bound);
}

static void prepare(void) {
	seedNow = (8 ^ 0x5DEECE66Dull) & ((1ull << 48) - 1);
	for (int i = 0; i < 255; i++) permutations[i] = (int16_t)i;
	for (int i = 0; i < 255; i++) {
		int left = 255 - i, at = bounded(left);
		int16_t was = permutations[at];
		permutations[at] = permutations[left];
		permutations[left] = permutations[left + 256] = was;
	}
	for (int x = 0; x < 4096; x++) smooth[x] = ((x * (x * x >> 12) >> 12) * ((x * (x * 6 - 61440) >> 12) + 40960)) >> 12;
	ready = 1;
}

static int gradient(int x, int y, int z, int hash) {
	int h = hash & 15, v = h >= 4 ? (h == 12 || h == 14 ? x : y) : z, u = h < 8 ? x : z;
	return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v);
}

static int noise(int x, int y, int z, int octave) {
	int bound = 8 << octave, deep = 2 << octave;
	int px = x * bound, py = y * bound, pz = z * deep;
	int gx = px >> 12, gy = py >> 12, gz = pz >> 12, fx = px & 4095, fy = py & 4095, fz = pz & 4095;
	int nx = gx + 1 < bound ? (gx + 1) & 255 : 0, ny = gy + 1 < bound ? (gy + 1) & 255 : 0, nz = gz + 1 < deep ? (gz + 1) & 255 : 0;
	gx &= 255;
	gy &= 255;
	int sx = smooth[fx], layer[2];
	for (int k = 0; k < 2; k++) {
		int p = permutations[k ? nz : gz & 255], dz = fz - (k ? 4096 : 0), row[2];
		for (int j = 0; j < 2; j++) {
			int q = permutations[p + (j ? ny : gy)], dy = fy - (j ? 4096 : 0);
			int a = gradient(fx, dz, dy, permutations[q + gx]), b = gradient(fx - 4096, dz, dy, permutations[nx + q]);
			row[j] = a + (sx * (b - a) >> 12);
		}
		layer[k] = row[0] + ((row[1] - row[0]) * smooth[fy] >> 12);
	}
	return layer[0] + ((layer[1] - layer[0]) * smooth[fz] >> 12);
}

void ripple_make(int slice, uint8_t* light, uint8_t* solid) {
	if (!ready) prepare();
	const int decay = 3 * 4096, threshold = (int)(0.55f * 4096.0f), first = (int)(pow(0.5, -0.1f) * 4096.0);
	int z = (slice << 12) / RIPPLE_SLICES;
	for (int y = 0; y < RIPPLE_SIZE; y++)
		for (int x = 0; x < RIPPLE_SIZE; x++) {
			int signal = 0, sum = 0, share = first;
			for (int octave = 0; octave < 5; octave++) {
				int n = noise((x << 12) / RIPPLE_SIZE, (y << 12) / RIPPLE_SIZE, z, octave), weight = decay * signal >> 12;
				weight = weight < 0 ? 0 : weight > 4096 ? 4096 : weight;
				signal = threshold - (n < 0 ? -n : n);
				signal = signal * signal >> 12;
				if (octave == 0) {
					sum = signal;
					continue;
				}
				signal = signal * weight >> 12;
				sum += share * signal >> 12;
				share = first * share >> 12;
			}
			sum >>= 4;
			sum = sum < 0 ? 0 : sum > 255 ? 255 : sum;
			*light++ = (uint8_t)(sum * 3 >> 5);
			*solid++ = (uint8_t)(sum >> 2);
		}
}
