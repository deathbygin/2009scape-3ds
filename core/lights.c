#include "lights.h"
#include "texture.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	const uint8_t *p, *end;
} Buf;

static int g1(Buf* b) { return b->p < b->end ? *b->p++ : 0; }
static int g2(Buf* b) { int v = g1(b) << 8; return v | g1(b); }
static uint32_t g4(Buf* b) { uint32_t v = (uint32_t)g2(b) << 16; return v | (uint32_t)g2(b); }

static const MapAir USUAL = {0xFFFFFF, 0xC8C0A8, 1.1523438f, 0.69921875f, -50, -60, -50, 0};

void lights_init(MapLights* l) {
	memset(l, 0, sizeof(*l));
	l->airs[0] = USUAL;
	l->airCount = 1;
}

static MapAir read_air(Buf* b) {
	MapAir a = USUAL;
	int has = g1(b);
	if (has & 1) a.colour = g4(b);
	if (has & 2) a.ambient = (float)g2(b) / 256.0f;
	if (has & 4) a.sun = (float)g2(b) / 256.0f;
	if (has & 8) g2(b); // the light from behind, which only deepens what is turned away
	if (has & 16) {
		a.sunX = (int16_t)g2(b);
		a.sunY = (int16_t)g2(b);
		a.sunZ = (int16_t)g2(b);
	}
	if (has & 32) a.fog = g4(b);
	if (has & 64) a.fogDepth = (uint16_t)g2(b);
	return a;
}

static int air_number(MapLights* l, const MapAir* a) {
	for (int i = 0; i < l->airCount; i++) {
		const MapAir* o = &l->airs[i];
		if (o->colour == a->colour && o->fog == a->fog && o->ambient == a->ambient && o->sun == a->sun && o->sunX == a->sunX && o->sunY == a->sunY && o->sunZ == a->sunZ && o->fogDepth == a->fogDepth) return i;
	}
	if (l->airCount == LIGHTS_AIRS) return 0;
	l->airs[l->airCount] = *a;
	return l->airCount++;
}

// Kind, speed, least and reach for each number a map can give.
static const uint16_t FLICKERS[17][4] = {
	{0, 1, 32, 0}, {0, 1, 32, 0}, {1, 1, 32, 0}, {1, 2, 32, 0}, {4, 1, 32, 0}, {4, 4, 32, 0}, {3, 1, 12, 20}, {3, 2, 12, 20}, {3, 1, 16, 16},
	{3, 2, 16, 16}, {3, 1, 8, 24}, {3, 2, 8, 24}, {2, 1, 32, 0}, {2, 4, 32, 0}, {1, 1, 12, 20}, {1, 2, 8, 24}, {1, 4, 4, 28},
};

static void read_lamp(Buf* b, MapLight* m, int* x, int* z, int* height) {
	int flags = g1(b);
	*x = g2(b);
	*z = g2(b);
	*height = g2(b);
	m->level = (uint8_t)(flags & 7);
	m->up = (flags & 8) != 0;
	m->down = (flags & 16) != 0;
	m->radius = (uint8_t)g1(b);
	for (int i = 0; i < m->radius * 2 + 1; i++) g2(b); // which tiles walls leave it. Nearly all have the whole circle
	m->colour = (uint16_t)g2(b);
	int packed = g1(b), preset = packed & 31;
	m->phase = (uint16_t)((packed & 0xE0) << 3);
	if (preset == 31) {
		g2(b); // one of its own, which no map uses
		preset = 0;
	}
	const uint16_t* f = FLICKERS[preset < 17 ? preset : 0];
	m->kind = (uint8_t)f[0];
	m->faster = (uint8_t)f[1];
	// What goes up and down comes on top of what is always there: alphaMin times the wave, and alphaMax, in 2048ths.
	m->reach = (uint8_t)(f[2] * 2);
	m->least = (uint8_t)(f[3] * 2);
}

static void add_lamp(MapLights* l, MapLight* m, int x, int z, int height, const int32_t (*heights)[105][105]) {
	int tx = x >> 7, ty = z >> 7;
	if (x < 0 || z < 0 || tx >= 104 || ty >= 104 || m->level > 3) return;
	if (l->count == l->room) {
		int room = l->room ? l->room * 2 : 64;
		MapLight* grown = realloc(l->lamps, sizeof(MapLight) * (size_t)room);
		if (!grown) return;
		l->lamps = grown;
		l->room = room;
	}
	m->x = (int16_t)x;
	m->z = (int16_t)z;
	m->y = (int16_t)(heights[m->level][tx][ty] - height);
	m->tileX = (uint8_t)tx;
	m->tileY = (uint8_t)ty;
	l->lamps[l->count++] = *m;
}

// Skips what says which tiles hide others.
static Buf after_ground(const uint8_t* data, size_t size, size_t from) {
	Buf b = {data + (from < size ? from : size), data + size};
	while (b.p < b.end && *b.p == 129) {
		b.p++;
		for (int level = 0; level < 4; level++) if ((int8_t)g1(&b) == 1) b.p = b.end - b.p > 256 ? b.p + 256 : b.end;
	}
	return b;
}

void lights_read(MapLights* l, const uint8_t* data, size_t size, size_t from, int localX, int localY, int region, const int32_t (*heights)[105][105]) {
	Buf b = after_ground(data, size, from);
	MapAir air = USUAL;
	while (b.p < b.end) {
		int what = g1(&b);
		if (what == 0) {
			air = read_air(&b);
			continue;
		}
		if (what != 1) break;
		for (int n = g1(&b); n > 0; n--) {
			MapLight m;
			int x, z, height;
			read_lamp(&b, &m, &x, &z, &height);
			if (region == 8005 && m.level == 2 && x == 3063 && z == 3046) m.kind = 0; // the original holds this one still
			add_lamp(l, &m, x + localX * 128, z + localY * 128, height, heights);
		}
	}
	int number = air_number(l, &air);
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < 8; j++) {
			int x = (localX >> 3) + i, y = (localY >> 3) + j;
			if (x >= 0 && y >= 0 && x < LIGHTS_ZONES && y < LIGHTS_ZONES) l->zones[x][y] = (uint8_t)number;
		}
}

void lights_read_piece(MapLights* l, const uint8_t* data, size_t size, size_t from, int fromLevel, int pieceX, int pieceY,
	int level, int localX, int localY, int rotation, const int32_t (*heights)[105][105]) {
	Buf b = after_ground(data, size, from);
	MapAir air = USUAL;
	while (b.p < b.end) {
		int what = g1(&b);
		if (what == 0) {
			air = read_air(&b);
			continue;
		}
		if (what != 1) break;
		for (int n = g1(&b); n > 0; n--) {
			MapLight m;
			int x, z, height;
			read_lamp(&b, &m, &x, &z, &height);
			if (m.level != fromLevel || x >> 10 != pieceX || z >> 10 != pieceY) continue;
			x &= 1023;
			z &= 1023;
			int toX = rotation == 0 ? x : rotation == 1 ? z : rotation == 2 ? 1023 - x : 1023 - z;
			int toZ = rotation == 0 ? z : rotation == 1 ? 1023 - x : rotation == 2 ? 1023 - z : x;
			m.level = (uint8_t)level;
			add_lamp(l, &m, toX + localX * 128, toZ + localY * 128, height, heights);
		}
	}
	int zx = localX >> 3, zy = localY >> 3;
	if (zx >= 0 && zy >= 0 && zx < LIGHTS_ZONES && zy < LIGHTS_ZONES) l->zones[zx][zy] = (uint8_t)air_number(l, &air);
}

static int16_t noise[2048];

void lights_flicker_init(void) {
	texture_light_noise(noise);
}

float lights_strength(const MapLight* m, uint32_t cycles, int still) {
	int t = (int)((m->phase + cycles % 50u * m->faster * 2048u / 50u) & 2047u), wave = 2048;
	if (!still) {
		if (m->kind == 1) wave = (int)(sinf((float)t * (3.14159265f / 1024.0f)) * 1024.0f) + 1024;
		else if (m->kind == 2) wave = t;
		else if (m->kind == 3) wave = noise[t] >> 1;
		else if (m->kind == 4) wave = t >> 10 << 11;
	}
	return (m->least + m->reach * (float)wave / 2048.0f) / 64.0f;
}
