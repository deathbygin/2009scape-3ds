#include "texture.h"
#include "sprite.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Only the kinds of step that the standard mode's textures need are here. The arithmetic must wrap around as in Java, so
// anything that can overflow goes through these.
#define MUL(a, b) ((int32_t)((uint32_t)(a) * (uint32_t)(b)))
#define ADD(a, b) ((int32_t)((uint32_t)(a) + (uint32_t)(b)))
#define SUB(a, b) ((int32_t)((uint32_t)(a) - (uint32_t)(b)))
#define SHL(a, b) ((int32_t)((uint32_t)(a) << (b)))

enum {
	OP_FILL = 0, OP_COLOUR = 1, OP_ACROSS = 2, OP_DOWN = 3, OP_BRICKS = 4, OP_BLUR = 5, OP_CLAMP = 6, OP_COMBINE = 7, OP_CURVE = 8,
	OP_FLIP = 9, OP_GRADIENT = 10, OP_NOISE = 13, OP_VORONOI = 15, OP_HSL = 17, OP_POLAR = 19, OP_TILE = 20, OP_MIX = 21,
	OP_INVERT = 22, OP_GREY = 24, OP_STRIPES = 27, OP_RANGE = 30, OP_BUMP = 32, OP_PERLIN = 34, OP_TEXTURE = 36, OP_LINES = 38, OP_SPRITE = 39
};

typedef struct Op {
	int type, keep, mono, inputs;
	struct Op* in[3];
	uint8_t inputIndex[3];
	int p[8];
	int32_t *table, *table2, *table3; // worked out from the numbers above, or read with them
	int tableCount;
	// The rows worked out last. A row stays until the space is needed.
	int32_t* rows;
	int16_t *rowOf, *slotOf;
	uint32_t *stamp, clock;
	int capacity, filled;
	uint32_t* picture;
	int width, height;
	int32_t last[3]; // the colour before
} Op;

typedef struct {
	TextureSet* set;
	int width, height, depth, failed;
	int32_t fractions[128];
	uint8_t bright[256];
} Maker;

typedef struct {
	const uint8_t *at, *end;
	int bad;
} Reader;

bool (*texture_pixels_hook)(int id, TexturePixels* out) = NULL;

static int32_t sines[256], cosines[256], smooth[4096];
static uint8_t* normalLight = NULL;

static int g1(Reader* r) {
	if (r->at >= r->end) {
		r->bad = 1;
		return 0;
	}
	return *r->at++;
}

static int g2(Reader* r) {
	int high = g1(r);
	return high << 8 | g1(r);
}

static int g3(Reader* r) {
	int high = g2(r);
	return high << 8 | g1(r);
}

// ---- java.util.Random ----

typedef struct {
	uint64_t seed;
} Random;

static Random random_new(int seed) {
	return (Random){((uint64_t)(int64_t)seed ^ 0x5DEECE66DULL) & ((1ULL << 48) - 1)};
}

static int32_t random_next(Random* r) {
	r->seed = (r->seed * 0x5DEECE66DULL + 0xBULL) & ((1ULL << 48) - 1);
	return (int32_t)(uint32_t)(r->seed >> 16);
}

// RandomUtils.nextInt
static int random_below(Random* r, int bound) {
	if (bound <= 0) return 0;
	if ((bound & (bound - 1)) == 0) return (int)((uint64_t)(uint32_t)random_next(r) * (uint64_t)bound >> 32);
	int32_t limit = (int32_t)(0x80000000u - (uint32_t)(0x100000000ULL % (uint64_t)bound)), sample;
	do sample = random_next(r); while (limit <= sample);
	return ((bound - 1) & (sample >> 31)) + (int32_t)((uint32_t)sample + ((uint32_t)sample >> 31)) % bound;
}

static void make_tables(void) {
	if (normalLight) return;
	uint8_t* light = malloc(32896);
	if (!light) return;
	for (int i = 0; i < 256; i++) {
		double radians = i / 255.0 * 6.283185307179586;
		sines[i] = (int32_t)(sin(radians) * 4096.0);
		cosines[i] = (int32_t)(cos(radians) * 4096.0);
	}
	int at = 0;
	for (int i = 0; i < 256; i++)
		for (int j = 0; j <= i; j++) light[at++] = (uint8_t)(int)(255.0 / sqrt((double)((float)(j * j + i * i + 65535) / 65535.0f)));
	for (int x = 0; x < 4096; x++) {
		int cubed = x * (x * x >> 12) >> 12, factor = (x * (x * 6 - 61440) >> 12) + 40960;
		smooth[x] = cubed * factor >> 12;
	}
	normalLight = light;
}

// ---- reading the steps ----

static int input_count(int type) {
	switch (type) {
		case OP_BLUR: case OP_CLAMP: case OP_CURVE: case OP_FLIP: case OP_GRADIENT: case OP_HSL: case OP_TILE: case OP_INVERT: case OP_GREY:
		case OP_RANGE: case OP_BUMP: return 1;
		case OP_COMBINE: return 2;
		case OP_POLAR: case OP_MIX: return 3;
		case OP_FILL: case OP_COLOUR: case OP_ACROSS: case OP_DOWN: case OP_BRICKS: case OP_NOISE: case OP_VORONOI: case OP_STRIPES:
		case OP_PERLIN: case OP_TEXTURE: case OP_LINES: case OP_SPRITE: return 0;
	}
	return -1;
}

static void defaults(Op* o) {
	static const struct {
		int type, mono, p[8];
	} START[] = {
		{OP_FILL, 1, {4096}}, {OP_COLOUR, 0, {0}}, {OP_ACROSS, 1, {0}}, {OP_DOWN, 1, {0}},
		{OP_BRICKS, 1, {4, 8, 409, 204, 1024, 0, 81, 1024}}, // columns, rows, their unevenness, shift, start, mortar, colours
		{OP_BLUR, 0, {1, 1}}, {OP_CLAMP, 0, {0, 4096}}, {OP_COMBINE, 0, {6}}, {OP_CURVE, 1, {0}}, {OP_FLIP, 0, {1, 1}}, {OP_GRADIENT, 0, {1}},
		{OP_NOISE, 1, {0}}, {OP_VORONOI, 1, {5, 5, 0, 2048, 2, 1}}, // across, down, seed, unevenness, what is shown, how far is measured
		{OP_HSL, 0, {0, 0, 0}}, {OP_POLAR, 0, {32768}}, {OP_TILE, 0, {4, 4}}, {OP_MIX, 0, {0}}, {OP_INVERT, 0, {0}}, {OP_GREY, 1, {0}},
		{OP_STRIPES, 1, {10, 2048, 0}}, {OP_RANGE, 0, {1024, 3072}}, {OP_BUMP, 1, {4096, 3216, 3216}},
		{OP_PERLIN, 1, {1, 4, 1638, 4, 4, 0}}, // evened out, layers, how they fade, across, down, seed
		{OP_TEXTURE, 0, {-1}}, {OP_LINES, 1, {0, 2000, 16, 0, 4096}}, {OP_SPRITE, 0, {-1}},
	};
	for (size_t i = 0; i < sizeof(START) / sizeof(START[0]); i++)
		if (START[i].type == o->type) {
			o->mono = START[i].mono;
			memcpy(o->p, START[i].p, sizeof(o->p));
		}
}

static void read_setting(Op* o, int code, Reader* r) {
	int* p = o->p;
	switch (o->type) {
		case OP_FILL:
			if (code == 0) p[0] = (g1(r) << 12) / 255;
			break;
		case OP_COLOUR:
			if (code == 0) p[0] = g3(r);
			break;
		case OP_BRICKS:
			if (code <= 1) p[code] = g1(r);
			else if (code <= 7) p[code] = g2(r);
			break;
		case OP_BLUR:
		case OP_FLIP:
			if (code <= 1) p[code] = o->type == OP_BLUR ? g1(r) : g1(r) == 1;
			else if (code == 2) o->mono = g1(r) == 1;
			break;
		case OP_CLAMP:
		case OP_RANGE:
			if (code <= 1) p[code] = g2(r);
			else if (code == 2) o->mono = g1(r) == 1;
			break;
		case OP_COMBINE:
			if (code == 0) p[0] = g1(r);
			else if (code == 1) o->mono = g1(r) == 1;
			break;
		case OP_CURVE:
			if (code != 0) break;
			p[0] = g1(r);
			free(o->table2);
			o->tableCount = g1(r);
			o->table2 = calloc((size_t)o->tableCount + 1, 2 * sizeof(int32_t));
			for (int i = 0; o->table2 && i < o->tableCount * 2; i++) o->table2[i] = g2(r);
			break;
		case OP_GRADIENT:
			if (code != 0) break;
			p[0] = g1(r);
			if (p[0] != 0) break;
			free(o->table2);
			o->tableCount = g1(r);
			o->table2 = calloc((size_t)o->tableCount + 1, 4 * sizeof(int32_t));
			for (int i = 0; o->table2 && i < o->tableCount * 4; i++) o->table2[i] = i & 3 ? g1(r) << 4 : g2(r);
			break;
		case OP_VORONOI:
			if (code == 0) p[0] = p[1] = g1(r);
			else if (code == 1) p[2] = g1(r);
			else if (code == 2) p[3] = g2(r);
			else if (code == 3) p[4] = g1(r);
			else if (code == 4) p[5] = g1(r);
			else if (code == 5) p[0] = g1(r);
			else if (code == 6) p[1] = g1(r);
			break;
		case OP_HSL:
			if (code == 0) p[0] = (int16_t)g2(r);
			else if (code <= 2) p[code] = (int8_t)g1(r) * 4096 / 100;
			break;
		case OP_POLAR:
			if (code == 0) p[0] = g2(r) << 4;
			else if (code == 1) o->mono = g1(r) == 1;
			break;
		case OP_TILE:
			if (code <= 1) p[code] = g1(r);
			break;
		case OP_MIX:
		case OP_INVERT:
			if (code == 0) o->mono = g1(r) == 1;
			break;
		case OP_STRIPES:
			if (code == 1) p[1] = g2(r);
			else if (code <= 2) p[code] = g1(r);
			break;
		case OP_BUMP:
			if (code <= 2) p[code] = g2(r);
			break;
		case OP_PERLIN:
			if (code == 0) p[0] = g1(r) == 1;
			else if (code == 1) p[1] = g1(r);
			else if (code == 2) {
				p[2] = (int16_t)g2(r);
				if (p[2] >= 0) break;
				free(o->table2);
				o->tableCount = p[1];
				o->table2 = calloc((size_t)p[1] + 1, sizeof(int32_t));
				for (int i = 0; o->table2 && i < p[1]; i++) o->table2[i] = (int16_t)g2(r);
			} else if (code == 3) p[3] = p[4] = g1(r);
			else if (code == 4) p[5] = g1(r);
			else if (code == 5) p[3] = g1(r);
			else if (code == 6) p[4] = g1(r);
			break;
		case OP_TEXTURE:
		case OP_SPRITE:
			if (code == 0) p[0] = g2(r);
			break;
		case OP_LINES:
			if (code == 0 || code == 2) p[code] = g1(r);
			else if (code <= 4) p[code] = g2(r);
			break;
	}
}

static int32_t* shuffled(int seed) {
	int32_t* t = calloc(512, sizeof(int32_t));
	if (!t) return NULL;
	Random random = random_new(seed);
	for (int i = 0; i < 255; i++) t[i] = i;
	for (int i = 0; i < 255; i++) {
		int left = 255 - i, swap = random_below(&random, left), was = t[swap];
		t[swap] = t[left];
		t[left] = t[511 - i] = was;
	}
	return t;
}

static int16_t clamp_short(int v) {
	return (int16_t)(v <= -32768 ? -32767 : v >= 32768 ? 32767 : v);
}

static int make_curve(Op* o) {
	static const int32_t STRAIGHT[4] = {0, 0, 4096, 4096};
	const int32_t* m = o->table2 ? o->table2 : STRAIGHT;
	int count = o->table2 ? o->tableCount : 2;
	if (count < 2) return -1;
	o->table = calloc(257, sizeof(int32_t));
	if (!o->table) return -1;
	int before = 2 * m[1] - m[3], after = 2 * m[count * 2 - 3] - m[count * 2 - 1]; // the ends as if they went on
	for (int i = 0; i < 257; i++) {
		int value = i << 4, k = 1;
		while (k < count - 1 && m[k * 2] <= value) k++;
		const int32_t *prev = m + (k - 1) * 2, *cur = m + k * 2;
		int across = cur[0] - prev[0], t = across ? SHL(value - prev[0], 12) / across : 0, v;
		if (o->p[0] == 2) {
			int y0 = k >= 2 ? m[(k - 2) * 2 + 1] : before, y1 = prev[1], y2 = cur[1], y3 = k + 1 < count ? m[(k + 1) * 2 + 1] : after;
			int a = y3 + y1 - y2 - y0, square = MUL(t, t) >> 12, b = y0 - y1 - a;
			v = y1 + (MUL(square, b) >> 12) + (MUL(square, MUL(t, a) >> 12) >> 12) + (MUL(y2 - y0, t) >> 12);
		} else if (o->p[0] == 1) {
			int w = (4096 - cosines[t >> 5 & 0xFF]) >> 1;
			v = ADD(MUL(w, cur[1]), MUL(prev[1], 4096 - w)) >> 12;
		} else {
			v = ADD(MUL(cur[1], t), MUL(4096 - t, prev[1])) >> 12;
		}
		o->table[i] = clamp_short(v);
	}
	return 0;
}

static int make_gradient(Op* o) {
	static const int16_t PRESETS[][65] = {
		{2, 0, 0, 0, 0, 4096, 4096, 4096, 4096},
		{8, 0, 2650, 2602, 2361, 2867, 2313, 1799, 1558, 3072, 2618, 1734, 1413, 3276, 2296, 1220, 947, 3481, 2072, 963, 722, 3686, 2730, 2152, 1766,
			3891, 2232, 1060, 915, 4096, 1686, 1413, 1140},
		{7, 0, 0, 0, 4096, 663, 0, 4096, 4096, 1363, 0, 4096, 0, 2048, 4096, 4096, 0, 2727, 4096, 0, 0, 3411, 4096, 0, 4096, 4096, 0, 0, 4096},
		{6, 0, 0, 0, 0, 1843, 0, 0, 1493, 2457, 0, 0, 2939, 2781, 0, 1124, 3565, 3481, 546, 3084, 4031, 4096, 4096, 4096, 4096},
		{16, 0, 80, 192, 321, 155, 321, 449, 562, 389, 578, 690, 803, 671, 947, 995, 1140, 897, 1285, 1397, 1509, 1175, 1525, 1429, 1413,
			1368, 1734, 1461, 1333, 1507, 1413, 1525, 1702, 1736, 1108, 1590, 2056, 2088, 1766, 2056, 2666, 2355, 2409, 2586, 3276,
			2691, 3116, 3148, 3228, 3031, 3806, 3710, 3196, 3522, 3437, 3421, 3019, 3727, 3116, 3148, 3228, 4096, 2377, 2505, 2746},
		{4, 2048, 0, 4096, 0, 2867, 4096, 4096, 0, 3276, 4096, 4096, 0, 4096, 4096, 0, 0},
	};
	if (o->p[0] != 0) {
		if (o->p[0] > 6) return -1;
		const int16_t* preset = PRESETS[o->p[0] - 1];
		o->tableCount = preset[0];
		free(o->table2);
		o->table2 = calloc((size_t)preset[0], 4 * sizeof(int32_t));
		if (!o->table2) return -1;
		for (int i = 0; i < preset[0] * 4; i++) o->table2[i] = preset[i + 1];
	}
	o->table = calloc(257 * 3, sizeof(int32_t));
	if (!o->table || !o->table2) return -1;
	int count = o->tableCount;
	for (int i = 0; count > 0 && i < 257; i++) {
		int at = 0, value = i << 4;
		while (at < count && value >= o->table2[at * 4]) at++;
		const int32_t* s = o->table2 + (at < count ? at : count - 1) * 4;
		for (int k = 0; k < 3; k++) {
			int v = s[k + 1];
			if (at > 0 && at < count) {
				int t = SHL(value - s[-4], 12) / (s[0] - s[-4]);
				v = (s[k - 3] * (4096 - t) + s[k + 1] * t) >> 12;
			}
			v >>= 4;
			o->table[i * 3 + k] = (v < 0 ? 0 : v > 255 ? 255 : v) << 4;
		}
	}
	return 0;
}

static int make_bricks(Op* o) {
	int columns = o->p[0], rows = o->p[1];
	if (columns <= 0 || rows <= 0) return -1;
	Random random = random_new(rows);
	int32_t* starts = o->table = calloc((size_t)(rows * (columns + 1)), sizeof(int32_t));
	int32_t* tops = o->table2 = calloc((size_t)rows + 1, sizeof(int32_t));
	int32_t* light = o->table3 = calloc((size_t)(rows * columns), sizeof(int32_t));
	if (!starts || !tops || !light) return -1;
	int high = 4096 / rows, wide = 4096 / columns;
	for (int r = 0; r < rows; r++) {
		if (r > 0) tops[r] = tops[r - 1] + high + (((random_below(&random, 4096) - 2048) * o->p[3] >> 12) * (high / 2) >> 12);
		for (int c = 0; c < columns; c++) {
			if (c > 0) {
				int uneven = (random_below(&random, 4096) - 2048) * o->p[2] >> 12;
				starts[r * (columns + 1) + c] = starts[r * (columns + 1) + c - 1] + wide + (wide / 2 * uneven >> 12);
			}
			light[r * columns + c] = o->p[7] <= 0 ? 4096 : 4096 - random_below(&random, o->p[7]);
		}
		starts[r * (columns + 1) + columns] = 4096;
	}
	tops[rows] = 4096;
	return 0;
}

static int make_perlin(Op* o) {
	int layers = o->p[1];
	if (layers <= 0) return -1;
	o->table = shuffled(o->p[5]);
	int32_t* strength = calloc((size_t)layers, sizeof(int32_t));
	if (!o->table || !strength) {
		free(strength);
		return -1;
	}
	for (int i = 0; i < layers; i++) {
		if (o->p[2] > 0) strength[i] = (int16_t)(int)(pow((double)((float)o->p[2] / 4096.0f), i) * 4096.0);
		else if (o->table2 && o->tableCount == layers) strength[i] = o->table2[i];
	}
	free(o->table2);
	o->table2 = strength;
	while (o->p[1] > 1 && strength[o->p[1] - 1] <= 8 && strength[o->p[1] - 1] >= -8) o->p[1]--;
	return 0;
}

static int finish_op(Op* o) {
	if (o->type == OP_CURVE) return make_curve(o);
	if (o->type == OP_GRADIENT) return make_gradient(o);
	if (o->type == OP_BRICKS) return make_bricks(o);
	if (o->type == OP_PERLIN) return make_perlin(o);
	if (o->type == OP_VORONOI) {
		o->table = shuffled(o->p[2]);
		o->table2 = calloc(512, sizeof(int32_t));
		if (!o->table || !o->table2) return -1;
		Random random = random_new(o->p[2]);
		if (o->p[3] > 0) for (int i = 0; i < 512; i++) o->table2[i] = (int16_t)random_below(&random, o->p[3]);
	}
	if (o->type == OP_BUMP) {
		o->table = calloc(3, sizeof(int32_t));
		if (!o->table) return -1;
		int32_t* d = o->table;
		double across = (double)((float)o->p[1] / 4096.0f), up = (double)((float)o->p[2] / 4096.0f), flat = cos(up);
		d[0] = (int32_t)(flat * 4096.0 * sin(across));
		d[1] = (int32_t)(cos(across) * flat * 4096.0);
		d[2] = (int32_t)(sin(up) * 4096.0);
		int length = (int)(sqrt((double)(((d[0] * d[0] >> 12) + (d[1] * d[1] >> 12) + (d[2] * d[2] >> 12)) >> 12)) * 4096.0);
		if (length != 0) for (int i = 0; i < 3; i++) d[i] = d[i] * 4096 / length;
	}
	if (o->type == OP_STRIPES && o->p[0] <= 0) return -1;
	return 0;
}

// ---- working out rows ----

static int32_t* colour_row(Maker* m, Op* o, int row, int32_t* out[3]);

// The first channel of a step's row.
static const int32_t* grey_row(Maker* m, Op* o, int row) {
	int32_t* c[3];
	return colour_row(m, o, row, c);
}


static int noise_at(const int32_t* mix, int x, int nextY, int thisY, int across, int fy, int sy) {
	int cell = x >> 12, next = cell + 1, fx = x & 0xFFF, sx = smooth[fx], gx = fx - 4096, gy = fy - 4096;
	if (next >= across) next = 0;
	cell &= 0xFF;
	next &= 0xFF;
#define DOT(g, dx, dy) ((g) == 0 ? (dx) + (dy) : (g) == 1 ? (dy) - (dx) : (g) == 2 ? (dx) - (dy) : -(dx) - (dy))
	int a = DOT(mix[cell + thisY] & 3, fx, fy), b = DOT(mix[next + thisY] & 3, gx, fy);
	int top = a + ((b - a) * sx >> 12);
	a = DOT(mix[cell + nextY] & 3, fx, gy);
	b = DOT(mix[next + nextY] & 3, gx, gy);
	int bottom = a + ((b - a) * sx >> 12);
	return top + (sy * (bottom - top) >> 12);
}

static void perlin_row(const Maker* m, const Op* o, int row, int32_t* out) {
	int down = o->p[4] * m->fractions[row], layers = o->p[1];
	for (int layer = 0; layer < layers; layer++) {
		int strength = o->table2[layer];
		// A single layer is drawn whatever its strength.
		if (layers > 1 && strength <= 8 && strength >= -8) continue;
		int scale = (1 << layer) << 12, y = MUL(down, scale) >> 12, across = o->p[3] * scale >> 12, high = o->p[4] * scale >> 12;
		int cell = y >> 12, next = cell + 1, fy = y & 0xFFF, sy = smooth[fy];
		if (next >= high) next = 0;
		int thisY = o->table[cell & 0xFF] & 0xFF, nextY = o->table[next & 0xFF] & 0xFF, last = o->p[0] && layer == layers - 1;
		for (int x = 0; x < m->width; x++) {
			int v = noise_at(o->table, MUL(scale, o->p[3] * m->fractions[x]) >> 12, nextY, thisY, across, fy, sy) * strength >> 12;
			if (layer > 0) v += out[x];
			out[x] = last ? (v >> 1) + 2048 : v;
		}
	}
}

static int distance_between(int kind, int dx, int dy) {
	if (dx < 0) dx = -dx;
	if (dy < 0) dy = -dy;
	switch (kind) {
		case 1: return ADD(MUL(dy, dy), MUL(dx, dx)) >> 12;
		case 2: return dx + dy;
		case 3: return dx > dy ? dx : dy;
		case 4: {
			int d = (int)(sqrt((double)((float)dx / 4096.0f)) * 4096.0) + (int)(sqrt((double)((float)dy / 4096.0f)) * 4096.0);
			return MUL(d, d) >> 12;
		}
		case 5: return (int)(sqrt(sqrt((double)((float)ADD(MUL(dy, dy), MUL(dx, dx)) / 1.6777216E7f))) * 4096.0);
	}
	return (int)(sqrt((double)((float)ADD(MUL(dy, dy), MUL(dx, dx)) / 1.6777216E7f)) * 4096.0);
}

static void voronoi_row(const Maker* m, const Op* o, int row, int32_t* out) {
	int wide = o->p[0], high = o->p[1], y = high * m->fractions[row] + 2048, cellY = y >> 12;
	for (int col = 0; col < m->width; col++) {
		int near[4] = {INT32_MAX, INT32_MAX, INT32_MAX, INT32_MAX}, x = wide * m->fractions[col] + 2048, cellX = x >> 12;
		for (int cy = cellY - 1; cy <= cellY + 1; cy++) {
			int mixY = o->table[(high <= cy ? cy - high : cy) & 0xFF] & 0xFF;
			for (int cx = cellX - 1; cx <= cellX + 1; cx++) {
				int at = (o->table[((wide <= cx ? cx - wide : cx) + mixY) & 0xFF] & 0xFF) * 2;
				int d = distance_between(o->p[5], x - cx * 4096 - o->table2[at], y - o->table2[at + 1] - cy * 4096);
				for (int k = 0; k < 4; k++)
					if (d < near[k]) {
						for (int j = 3; j > k; j--) near[j] = near[j - 1];
						near[k] = d;
						break;
					}
			}
		}
		int show = o->p[4];
		if (show == 0) out[col] = near[0];
		else if (show == 1) out[col] = near[1];
		else if (show == 2) out[col] = SUB(near[1], near[0]);
		else if (show == 3 || show == 4) out[col] = near[show - 1];
	}
}

static void bricks_row(const Maker* m, const Op* o, int row, int32_t* out) {
	int columns = o->p[0], rows = o->p[1], half = o->p[6] / 2, r = 0, y = m->fractions[row] + o->p[5];
	while (y < 0) y += 4096;
	while (y > 4096) y -= 4096;
	while (r < rows && y >= o->table2[r]) r++;
	memset(out, 0, sizeof(int32_t) * (size_t)m->width);
	if (r == 0 || !(o->table2[r - 1] + half < y && o->table2[r] - half > y)) return;
	const int32_t* starts = o->table + (r - 1) * (columns + 1);
	int shift = 4096 / columns * (r & 1 ? -o->p[4] : o->p[4]) >> 12;
	for (int i = 0; i < m->width; i++) {
		int x = m->fractions[i] + shift, c = 0;
		while (x < 0) x += 4096;
		while (x > 4096) x -= 4096;
		while (c < columns && x >= starts[c]) c++;
		if (c > 0 && starts[c - 1] + half < x && starts[c] - half > x) out[i] = o->table3[(r - 1) * columns + c - 1];
	}
}

static int stripe_at(const Op* o, int at) {
	int step = 4096 / o->p[0], wide = o->p[1] * step >> 12;
	for (int i = 0; i < o->p[0]; i++) {
		int from = i * step, to = i + 1 < o->p[0] ? from + step : 4096;
		if (from <= at && at < to) return at < from + wide ? 4096 : 0;
	}
	return 0;
}

static void draw_lines(const Maker* m, const Op* o, int32_t* rows) {
	Random random = random_new(o->p[0]);
	for (int i = 0; i < o->p[1]; i++) {
		int angle = o->p[4] > 0 ? o->p[3] + random_below(&random, o->p[4]) - (o->p[4] >> 1) : o->p[3];
		int x0 = random_below(&random, m->width), turn = angle >> 4 & 0xFF, y0 = random_below(&random, m->height);
		int x1 = x0 + (o->p[2] * cosines[turn] >> 12), y1 = y0 + (sines[turn] * o->p[2] >> 12), dx = abs(x1 - x0), dy = abs(y1 - y0), t;
		if (dx == 0 && dy == 0) continue;
		int steep = dy > dx;
		if (steep) {
			t = x0, x0 = y0, y0 = t;
			t = x1, x1 = y1, y1 = t;
		}
		if (x0 > x1) {
			t = x0, x0 = x1, x1 = t;
			t = y0, y0 = y1, y1 = t;
		}
		int length = x1 - x0, rise = abs(y1 - y0), error = -length / 2, light = 1024 - (random_below(&random, 4096) >> 2);
		int up = y1 <= y0 ? -1 : 1, brighter = 2048 / length, y = y0;
		for (int x = x0; x < x1; x++) {
			int value = brighter * (x - x0) + light + 1024, atY = y & (m->height - 1), atX = x & (m->width - 1);
			error += rise;
			if (error > 0) {
				error -= length;
				y += up;
			}
			if (steep) rows[atY * m->width + atX] = value;
			else rows[atX * m->width + atY] = value;
		}
	}
}

static int combine(int how, int a, int b) {
	switch (how) {
		case 1: return ADD(a, b);
		case 2: return SUB(a, b);
		case 3: return MUL(a, b) >> 12;
		case 4: return b == 0 ? 4096 : SHL(a, 12) / b;
		case 5: return 4096 - (MUL(4096 - a, 4096 - b) >> 12);
		case 6: return b >= 2048 ? 4096 - (MUL(4096 - a, 4096 - b) >> 11) : MUL(a, b) >> 11;
		case 7: return a == 4096 ? 4096 : SHL(b, 12) / (4096 - a);
		case 8: return a == 0 ? 0 : 4096 - SHL(4096 - b, 12) / a;
		case 9: return a < b ? a : b;
		case 10: return a > b ? a : b;
		case 11: return a > b ? a - b : b - a;
		case 12: return a + b - (MUL(a, b) >> 11);
	}
	return 0;
}

// A hue at the very end of the circle has no part, and keeps the colour that was there, as in the original.
static void shift_hsl(const Op* o, int r, int g, int b, int32_t* red, int32_t* green, int32_t* blue) {
	int max = r > g ? r : g, min = r > g ? g : r, h = 0, s = 0;
	if (b > max) max = b;
	if (b < min) min = b;
	int range = max - min, l = (min + max) / 2;
	if (range > 0) {
		int dr = SHL(max - r, 12) / range, dg = SHL(max - g, 12) / range, db = SHL(max - b, 12) / range;
		if (r == max) h = min == g ? db + 20480 : 4096 - dg;
		else if (g == max) h = min == b ? dr + 4096 : 12288 - db;
		else h = min == r ? dg + 12288 : 20480 - dr;
		h /= 6;
	}
	if (l > 0 && l < 4096) s = SHL(range, 12) / (l > 2048 ? 8192 - l * 2 : l * 2);
	l += o->p[2];
	s += o->p[1];
	h += o->p[0];
	l = l < 0 ? 0 : l > 4096 ? 4096 : l;
	s = s < 0 ? 0 : s > 4096 ? 4096 : s;
	while (h < 0) h += 4096;
	while (h > 4096) h -= 4096;
	int q = l <= 2048 ? l * (s + 4096) >> 12 : l + s - (l * s >> 12);
	if (q <= 0) {
		*red = *green = *blue = l;
		return;
	}
	int p = l + l - q, part = h * 6 >> 12, ramp = (q * (SHL(q - p, 12) / q) >> 12) * (h * 6 - (part << 12)) >> 12, up = p + ramp, down = q - ramp;
	switch (part) {
		case 0: *red = q, *green = up, *blue = p; break;
		case 1: *red = down, *green = q, *blue = p; break;
		case 2: *red = p, *green = q, *blue = up; break;
		case 3: *red = p, *green = down, *blue = q; break;
		case 4: *red = up, *green = p, *blue = q; break;
		case 5: *red = q, *green = p, *blue = down; break;
	}
}

static int make_pixels(Maker* m, int id, int size, double brightness, int flip, uint32_t* pixels, TextureInfo* info);

static int load_picture(Maker* m, Op* o) {
	if (o->picture) return 1;
	if (o->p[0] < 0) return 0;
	if (o->type == OP_SPRITE) {
		Sprite s;
		if (sprite_load(m->set->cache, o->p[0], &s) != 0) return 0;
		o->picture = calloc((size_t)(s.width * s.height) + 1, 4);
		if (o->picture)
			for (int y = 0; y < s.innerHeight; y++)
				memcpy(o->picture + (y + s.yOffset) * s.width + s.xOffset, s.pixels + y * s.innerWidth, (size_t)s.innerWidth * 4);
		o->width = s.width;
		o->height = s.height;
		sprite_free(&s);
	} else {
		int width = m->width, id = o->p[0];
		if ((uint32_t)id >= m->set->count || m->depth >= 4) return 0;
		o->width = o->height = m->set->small[id] ? 64 : 128;
		o->picture = malloc((size_t)(o->width * o->height) * 4);
		if (o->picture && make_pixels(m, id, o->width, 1.0, 0, o->picture, NULL) != 0) m->failed = 1;
		m->width = m->height = width;
		for (int i = 0; i < width; i++) m->fractions[i] = (i << 12) / width;
	}
	return o->picture != NULL;
}

static void compute(Maker* m, Op* o, int row, int32_t* out[3]) {
	const int width = m->width, mask = width - 1, channels = o->mono ? 1 : 3;
	int32_t *a[3], *b[3];
	const int* p = o->p;
	switch (o->type) {
		case OP_FILL:
		case OP_DOWN:
			for (int i = 0; i < width; i++) out[0][i] = o->type == OP_FILL ? p[0] : m->fractions[row];
			break;
		case OP_ACROSS:
			memcpy(out[0], m->fractions, sizeof(int32_t) * (size_t)width);
			break;
		case OP_COLOUR:
			for (int i = 0; i < width; i++) {
				out[0][i] = p[0] >> 12 & 0xFF0;
				out[1][i] = p[0] >> 4 & 0xFF0;
				out[2][i] = (p[0] & 0xFF) << 4;
			}
			break;
		case OP_BRICKS:
			bricks_row(m, o, row, out[0]);
			break;
		case OP_PERLIN:
			perlin_row(m, o, row, out[0]);
			break;
		case OP_VORONOI:
			voronoi_row(m, o, row, out[0]);
			break;
		case OP_NOISE:
			for (int i = 0; i < width; i++) {
				uint32_t n = (uint32_t)(m->fractions[i] + m->fractions[row] * 57);
				n ^= n << 1;
				out[0][i] = (4096 - (int32_t)((n * (n * n * 15731u + 789221u) + 1376312589u) & 0x7FFFFFFF) / 262144) % 4096;
			}
			break;
		case OP_STRIPES:
			for (int i = 0; i < width; i++) {
				int x = m->fractions[i], y = m->fractions[row];
				int at = p[2] == 0 ? y : p[2] == 1 ? x : p[2] == 2 ? ((x + y - 4096) >> 1) + 2048 : p[2] == 3 ? ((x - y) >> 1) + 2048 : 0;
				out[0][i] = stripe_at(o, at);
			}
			break;
		case OP_BLUR: {
			int high = p[1] * 2 + 1, wide = p[0] * 2 + 1, partH = 65536 / high, partW = 65536 / wide;
			for (int k = 0; k < channels; k++) memset(out[k], 0, sizeof(int32_t) * (size_t)width);
			for (int y = row - p[1]; y <= row + p[1]; y++) {
				colour_row(m, o->in[0], y & (m->height - 1), a);
				for (int k = 0; k < channels; k++) {
					int sum = 0;
					for (int x = -p[0]; x <= p[0]; x++) sum += a[k][x & mask];
					for (int x = 0; x < width; x++) {
						out[k][x] += MUL(partW, sum) >> 16;
						sum += a[k][(x + 1 + p[0]) & mask] - a[k][(x - p[0]) & mask];
					}
				}
			}
			for (int k = 0; k < channels; k++) for (int x = 0; x < width; x++) out[k][x] = MUL(partH, out[k][x]) >> 16;
			break;
		}
		case OP_CLAMP:
		case OP_RANGE:
		case OP_INVERT:
			colour_row(m, o->in[0], row, a);
			for (int k = 0; k < channels; k++)
				for (int i = 0; i < width; i++) {
					int v = a[k][i];
					out[k][i] = o->type == OP_CLAMP ? (v < p[0] ? p[0] : v > p[1] ? p[1] : v) : o->type == OP_RANGE ? p[0] + (MUL(v, p[1] - p[0]) >> 12) : 4096 - v;
				}
			break;
		case OP_COMBINE:
			colour_row(m, o->in[0], row, a);
			colour_row(m, o->in[1], row, b);
			for (int k = 0; k < channels; k++) for (int i = 0; i < width; i++) out[k][i] = combine(p[0], a[k][i], b[k][i]);
			break;
		case OP_CURVE:
		case OP_GRADIENT:
			a[0] = (int32_t*)grey_row(m, o->in[0], row);
			for (int i = 0; i < width; i++) {
				int at = a[0][i] >> 4;
				at = at < 0 ? 0 : at > 256 ? 256 : at;
				if (o->type == OP_CURVE) out[0][i] = o->table[at];
				else for (int k = 0; k < 3; k++) out[k][i] = o->table[at * 3 + k];
			}
			break;
		case OP_FLIP:
			colour_row(m, o->in[0], p[1] ? m->height - 1 - row : row, a);
			for (int k = 0; k < channels; k++) for (int i = 0; i < width; i++) out[k][i] = a[k][p[0] ? mask - i : i];
			break;
		case OP_HSL:
			colour_row(m, o->in[0], row, a);
			for (int i = 0; i < width; i++) {
				shift_hsl(o, a[0][i], a[1][i], a[2][i], &o->last[0], &o->last[1], &o->last[2]);
				for (int k = 0; k < 3; k++) out[k][i] = o->last[k];
			}
			break;
		case OP_POLAR: {
			const int32_t *angles = grey_row(m, o->in[1], row), *reach = grey_row(m, o->in[2], row);
			for (int i = 0; i < width; i++) {
				int turn = o->mono ? angles[i] >> 4 & 0xFF : angles[i] * 255 >> 12 & 0xFF, far = MUL(reach[i], p[0]) >> 12;
				int x = ((MUL(cosines[turn], far) >> 12 >> 12) + i) & mask, y = (row + (MUL(sines[turn], far) >> 12 >> 12)) & (m->height - 1);
				colour_row(m, o->in[0], y, a);
				for (int k = 0; k < channels; k++) out[k][i] = a[k][x];
			}
			break;
		}
		case OP_TILE: {
			int wide = p[0] ? width / p[0] : 0, high = p[1] ? m->height / p[1] : 0;
			colour_row(m, o->in[0], high > 0 ? row % high * m->height / high : 0, a);
			for (int k = 0; k < channels; k++) for (int i = 0; i < width; i++) out[k][i] = a[k][wide > 0 ? i % wide * width / wide : 0];
			break;
		}
		case OP_MIX: {
			const int32_t* blend = grey_row(m, o->in[2], row);
			colour_row(m, o->in[0], row, a);
			colour_row(m, o->in[1], row, b);
			for (int k = 0; k < channels; k++)
				for (int i = 0; i < width; i++) {
					int t = blend[i];
					out[k][i] = t == 4096 ? a[k][i] : t == 0 ? b[k][i] : ADD(MUL(4096 - t, b[k][i]), MUL(t, a[k][i])) >> 12;
				}
			break;
		}
		case OP_GREY:
			colour_row(m, o->in[0], row, a);
			for (int i = 0; i < width; i++) out[0][i] = (a[0][i] + a[1][i] + a[2][i]) / 3;
			break;
		case OP_BUMP: {
			int scale = (width == 64 ? 2048 : 4096) * p[0] >> 12;
			const int32_t* before = grey_row(m, o->in[0], (row - 1) & (m->height - 1));
			const int32_t* here = grey_row(m, o->in[0], row);
			const int32_t* after = grey_row(m, o->in[0], (row + 1) & (m->height - 1));
			for (int i = 0; i < width; i++) {
				int dx = MUL(here[(i - 1) & mask] - here[(i + 1) & mask], scale) >> 12, dy = MUL(scale, after[i] - before[i]) >> 12;
				int ax = abs(dx >> 4), ay = abs(dy >> 4);
				if (ax > 255) ax = 255;
				if (ay > 255) ay = 255;
				// The original looks this up with no care for which is the larger.
				int z = normalLight[(ay * (ay + 1) >> 1) + ax];
				out[0][i] = ((z * 4096 >> 8) * o->table[2] >> 12) + ((dy * z >> 8) * o->table[1] >> 12) + (o->table[0] * (z * dx >> 8) >> 12);
			}
			break;
		}
		case OP_TEXTURE:
		case OP_SPRITE: {
			if (!load_picture(m, o)) break;
			const uint32_t* from = o->picture + (o->height == m->height ? row : o->height * row / m->height) * o->width;
			for (int i = 0; i < width; i++) {
				uint32_t c = from[o->width == width ? i : o->width * i / width];
				out[0][i] = (int)(c >> 12 & 0xFF0);
				out[1][i] = (int)(c >> 4 & 0xFF0);
				out[2][i] = (int)(c & 0xFF) << 4;
			}
			break;
		}
	}
}

static int32_t* colour_row(Maker* m, Op* o, int row, int32_t* out[3]) {
	const int channels = o->mono ? 1 : 3;
	int slot = o->slotOf[row], fresh = slot < 0;
	if (fresh) {
		if (o->filled < o->capacity) slot = o->filled++;
		else {
			slot = 0;
			for (int i = 1; i < o->capacity; i++) if (o->stamp[i] < o->stamp[slot]) slot = i;
			o->slotOf[o->rowOf[slot]] = -1;
		}
		o->slotOf[row] = (int16_t)slot;
		o->rowOf[slot] = (int16_t)row;
	}
	o->stamp[slot] = ++o->clock;
	int32_t* at = o->rows + slot * m->width * channels;
	for (int k = 0; k < 3; k++) out[k] = o->mono ? at : at + k * m->width;
	if (!fresh) return at;
	if (o->type == OP_LINES) {
		// Lines cross many rows, so all are drawn at once.
		draw_lines(m, o, o->rows);
		for (int i = 0; i < o->capacity; i++) o->slotOf[i] = o->rowOf[i] = (int16_t)i;
		o->filled = o->capacity;
		for (int k = 0; k < 3; k++) out[k] = o->rows + row * m->width;
		return out[0];
	}
	compute(m, o, row, out);
	return at;
}

static void set_bright(Maker* m, double value) {
	for (int i = 0; i < 256; i++) {
		int v = (int)(pow(i / 255.0, value) * 255.0);
		m->bright[i] = (uint8_t)(v > 255 ? 255 : v);
	}
}

static void free_ops(Op* ops, int count) {
	for (int i = 0; i < count; i++) {
		free(ops[i].table);
		free(ops[i].table2);
		free(ops[i].table3);
		free(ops[i].rows);
		free(ops[i].rowOf);
		free(ops[i].slotOf);
		free(ops[i].stamp);
		free(ops[i].picture);
	}
	free(ops);
}

// Texture.generateArgbPixels
static int make_pixels(Maker* m, int id, int size, double brightness, int flip, uint32_t* pixels, TextureInfo* info) {
	Js5Buffer file;
	int rc = js5_read_group(m->set->cache, 9, (uint32_t)id, NULL, &file);
	if (rc != 0) return rc;
	Reader r = {file.data, file.data + file.size, 0};
	int count = g1(&r);
	Op* ops = calloc((size_t)count + 1, sizeof(Op));
	rc = ops ? 0 : -10;
	for (int i = 0; i < count && rc == 0; i++) {
		Op* o = &ops[i];
		g1(&r);
		o->type = g1(&r);
		o->inputs = input_count(o->type);
		if (o->inputs < 0) {
			rc = -11;
			break;
		}
		defaults(o);
		o->keep = g1(&r);
		for (int k = g1(&r); k > 0; k--) {
			int code = g1(&r);
			read_setting(o, code, &r);
		}
		if (finish_op(o) != 0) rc = -12;
		for (int k = 0; k < o->inputs; k++) o->inputIndex[k] = (uint8_t)g1(&r);
	}
	int colour = g1(&r);
	g1(&r); // transparency, which the standard mode does not use
	int blurred = g1(&r) == 1, turned = g1(&r) == 1;
	g1(&r);
	g1(&r);
	g1(&r);
	int moveU = (int8_t)g1(&r), moveV = (int8_t)g1(&r);
	if (rc == 0 && (r.bad || colour >= count)) rc = -13;
	free(file.data);
	if (rc != 0) {
		if (ops) free_ops(ops, count);
		return rc;
	}
	m->depth++;
	m->width = m->height = size;
	for (int i = 0; i < size; i++) m->fractions[i] = (i << 12) / size;
	set_bright(m, brightness);
	for (int i = 0; i < count; i++) {
		Op* o = &ops[i];
		for (int k = 0; k < o->inputs; k++) {
			if (o->inputIndex[k] >= count) rc = -14;
			else o->in[k] = &ops[o->inputIndex[k]];
		}
		o->capacity = o->keep == 255 || o->keep > size || o->type == OP_LINES ? size : o->keep < 1 ? 1 : o->keep;
		o->rows = calloc((size_t)(o->capacity * size * (o->mono ? 1 : 3)), sizeof(int32_t));
		o->rowOf = calloc((size_t)o->capacity, sizeof(int16_t));
		o->slotOf = malloc((size_t)size * sizeof(int16_t));
		o->stamp = calloc((size_t)o->capacity, sizeof(uint32_t));
		if (!o->rows || !o->rowOf || !o->slotOf || !o->stamp) rc = -15;
		else memset(o->slotOf, 0xFF, (size_t)size * sizeof(int16_t));
	}
	for (int y = 0; y < size && rc == 0; y++) {
		int32_t* c[3];
		colour_row(m, &ops[colour], y, c);
		for (int i = 0; i < size; i++) {
			int x = flip ? size - 1 - i : i;
			uint32_t rgb = 0;
			for (int k = 0; k < 3; k++) {
				int v = c[k][x] >> 4;
				rgb = rgb << 8 | m->bright[v < 0 ? 0 : v > 255 ? 255 : v];
			}
			pixels[turned ? i * size + y : y * size + i] = rgb;
		}
	}
	free_ops(ops, count);
	m->depth--;
	if (m->failed && rc == 0) rc = -16;
	if (rc == 0 && info) {
		info->id = (uint16_t)id;
		info->size = (uint8_t)size;
		info->moveU = (int8_t)moveU;
		info->moveV = (int8_t)moveV;
		if (blurred) { // each point becomes the middle of its nine
			uint32_t* copy = malloc((size_t)(size * size) * 4);
			if (!copy) return -17;
			memcpy(copy, pixels, (size_t)(size * size) * 4);
			for (int y = 0; y < size; y++)
				for (int x = 0; x < size; x++) {
					uint32_t red = 0, green = 0, blue = 0;
					for (int dy = -1; dy <= 1; dy++)
						for (int dx = -1; dx <= 1; dx++) {
							uint32_t v = copy[((y + dy) & (size - 1)) * size + ((x + dx) & (size - 1))];
							red += v >> 16 & 0xFF;
							green += v >> 8 & 0xFF;
							blue += v & 0xFF;
						}
					pixels[y * size + x] = red / 9 << 16 | green / 9 << 8 | blue / 9;
				}
			free(copy);
		}
	}
	return rc;
}

int texture_make(TextureSet* set, int id, double brightness, uint32_t* pixels, TextureInfo* info) {
	if (id < 0 || (uint32_t)id >= set->count) return -1;
	make_tables();
	Maker* m = calloc(1, sizeof(Maker));
	if (!m || !normalLight) {
		free(m);
		return -2;
	}
	TextureInfo own;
	m->set = set;
	int rc = make_pixels(m, id, set->small[id] ? 64 : 128, brightness, 1, pixels, info ? info : &own);
	if (info) info->opaque = set->opaque[id];
	free(m);
	return rc;
}

int texture_open(TextureSet* set, Js5Cache* cache) {
	memset(set, 0, sizeof(*set));
	set->cache = cache;
	Js5Buffer file;
	int rc = js5_read_group(cache, 26, 0, NULL, &file);
	if (rc != 0) return rc;
	Reader r = {file.data, file.data + file.size, 0};
	uint32_t n = set->count = (uint32_t)g2(&r);
	uint8_t* known = calloc(n + 1, 4);
	if (!known || n > TEXTURE_MOST) {
		free(known);
		free(file.data);
		return -2;
	}
	set->scratch = known;
	set->used = known + n;
	set->opaque = known + n * 2;
	set->small = known + n * 3;
	uint8_t* tables[3] = {set->used, set->opaque, set->small};
	for (uint32_t i = 0; i < n; i++) known[i] = g1(&r) == 1;
	for (int t = 0; t < 3; t++) for (uint32_t i = 0; i < n; i++) if (known[i]) tables[t][i] = g1(&r) == 1;
	free(file.data);
	return r.bad ? -3 : 0;
}

void texture_light_noise(int16_t out[2048]) {
	memset(out, 0, 2048 * sizeof(int16_t));
	make_tables();
	Op o = {0};
	o.type = OP_PERLIN;
	o.p[0] = 1;
	o.p[1] = 4;
	o.p[2] = 1638;
	o.p[3] = o.p[4] = 8;
	o.p[5] = 35;
	if (make_perlin(&o) == 0) {
		for (int x = 0; x < 2048; x++) {
			int v = 0;
			for (int layer = 0; layer < o.p[1]; layer++) {
				int scale = (1 << layer) << 12, first = o.table[0] & 0xFF, next = o.table[1] & 0xFF;
				v += noise_at(o.table, MUL(scale, 8 * (x * 2)) >> 12, next, first, 8 << layer, 0, 0) * o.table2[layer] >> 12;
			}
			v = (v >> 1) + 2048;
			out[x] = (int16_t)(v < 0 ? 0 : v > 4096 ? 4096 : v);
		}
	}
	free(o.table);
	free(o.table2);
}

void texture_close(TextureSet* set) {
	free(set->scratch);
	memset(set, 0, sizeof(*set));
}
