#include "shadow.h"

#include <stdlib.h>
#include <string.h>

void shadow_clear(ShadowBits* b) {
	memset(b->rows, 0, (size_t)b->side * SHADOW_WORDS(b->side) * 4);
}

// From x up to but not with end, both of which may be outside.
static void fill_row(ShadowBits* b, int row, int x, int end) {
	if (row < 0 || row >= b->side) return;
	if (x < 0) x = 0;
	if (end > b->side) end = b->side;
	uint32_t* words = b->rows + row * SHADOW_WORDS(b->side);
	while (x < end) {
		int word = x >> 5, bit = x & 31, count = end - x < 32 - bit ? end - x : 32 - bit;
		words[word] |= (count == 32 ? 0xFFFFFFFFu : (1u << count) - 1u) << bit;
		x += count;
	}
}

// Dividing is slow on the 3DS, and most triangles are small.
static inline int32_t slope(int across, int up) {
	static const int32_t PARTS[17] = {0, 65536, 32768, 21846, 16384, 13108, 10923, 9363, 8192, 7282, 6554, 5958, 5462, 5042, 4682, 4370, 4096};
	return up <= 16 ? across * PARTS[up] : across * 65536 / up;
}

void shadow_triangle(ShadowBits* b, const int* px, const int* pz) {
	int xa = (px[0] >> 3) + 1, xb = (px[1] >> 3) + 1, xc = (px[2] >> 3) + 1, za = (pz[0] >> 3) + 1, zb = (pz[1] >> 3) + 1, zc = (pz[2] >> 3) + 1;
	if ((xa - xb) * (zb - zc) - (zb - za) * (xc - xb) <= 0) return;
	const int side = b->side;
	if ((xa < 0 && xb < 0 && xc < 0) || (xa >= side && xb >= side && xc >= side)) return;
	// From the lowest corner up.
	int t;
	if (zb < za) t = za, za = zb, zb = t, t = xa, xa = xb, xb = t;
	if (zc < za) t = za, za = zc, zc = t, t = xa, xa = xc, xc = t;
	if (zc < zb) t = zb, zb = zc, zc = t, t = xb, xb = xc, xc = t;
	if (zc <= 0 || za >= side) return;
	// No triangle is so large that these do not fit.
	int32_t whole = slope(xc - xa, zc - za), at = xa * 65536;
	for (int half = 0; half < 2; half++) {
		int from = half ? zb : za, to = half ? zc : zb;
		if (from == to) continue;
		int32_t edge = (half ? xb : xa) * 65536, step = slope(half ? xc - xb : xb - xa, to - from);
		for (int row = from; row < to; row++, at += whole, edge += step) {
			int p = at >> 16, q = edge >> 16;
			if (p != q) fill_row(b, row, p < q ? p : q, p < q ? q : p);
		}
	}
}

int shadow_ground(const int32_t (*h)[105], int x, int y, int width, int length) {
	int x1 = x + (width >> 1), x2 = x + ((width + 1) >> 1), y1 = y + (length >> 1), y2 = y + ((length + 1) >> 1);
	if (x2 > 104) x2 = 104;
	if (y2 > 104) y2 = 104;
	return (h[x1][y1] + h[x1][y2] + h[x2][y2] + h[x2][y1]) >> 2;
}

void shadow_triangles(ShadowBits* b, const uint8_t* vertices, const uint16_t* indices, uint32_t count, int base, int left, int low) {
	for (uint32_t i = 0; i + 3 <= count; i += 3) {
		int x[3], z[3];
		const uint8_t* v = NULL;
		for (int k = 0; k < 3; k++) {
			v = vertices + (indices ? indices[i + k] : i + k) * MESH_VERTEX_SIZE;
			const int16_t* p = (const int16_t*)(const void*)v;
			x[k] = shadow_project(p[0], p[1] - base, 0) - left;
			z[k] = shadow_project(p[2], p[1] - base, 1) - low;
		}
		// Between two rows of the picture, or hidden, which is common enough to be worth asking first.
		if ((z[0] >> 3) == (z[1] >> 3) && (z[0] >> 3) == (z[2] >> 3)) continue;
		if (v[11] >= 127) shadow_triangle(b, x, z);
	}
}

int shadowLight[2] = {213, 213};

void shadow_objects(ShadowBits* b, const Mesh* m, const int32_t (*heights)[105][105], int left, int low) {
	for (uint32_t i = 0; i < m->objectCount; i++) {
		const MeshObject* o = &m->objects[i];
		const MeshChunk* c = &m->chunks[o->chunk];
		int x = o->x - left / 128, y = o->y - low / 128; // where it is on the map
		if (!o->casts || x < 0 || y < 0 || x >= SCENE_SIZE || y >= SCENE_SIZE) continue;
		shadow_triangles(b, c->vertices, c->indices + o->start, o->count, shadow_ground(heights[0], x, y, o->width, o->length), left, low);
	}
}

void shadow_whole(ShadowBits* b, const Mesh* m, const ShadowShapes shapes, const ShadowFloors floors, const int32_t (*heights)[105][105]) {
	shadow_clear(b);
	shadow_objects(b, m, heights, 0, 0);
	shadow_floors(b, shapes, floors, heights, 0, 0, SCENE_SIZE);
}

void shadow_find_floors(const TerrainScene* t, const TerrainTypes* types, ShadowFloors out) {
	memset(out, 0, sizeof(ShadowFloors));
	for (int level = 1; level < SCENE_LEVELS; level++)
		for (int x = 1; x < SCENE_SIZE - 1; x++)
			for (int y = 1; y < SCENE_SIZE - 1; y++) {
				int under = t->underlay[level][x][y], over = t->overlay[level][x][y];
				int underCasts = under > 0 && (uint32_t)under <= types->fluCount && !types->flu[under - 1].noShadow;
				if (over == 0 || (uint32_t)over > types->floCount) {
					out[level - 1][x][y] = (uint8_t)underCasts;
					continue;
				}
				const FloDef* d = &types->flo[over - 1];
				int texture = d->texture;
				if (texture >= 0 && ((uint32_t)texture >= types->textureCount || !types->textureRepeating[texture])) texture = -1;
				int overCasts = !d->noShadow && (texture >= 0 || d->baseColor != -1), shape = t->shape[level][x][y] + 1;
				if (!overCasts && (!underCasts || shape == 1)) continue;
				if (overCasts && underCasts) out[level - 1][x][y] = 1;
				else if (shape == 1) out[level - 1][x][y] = 1;
				else if (shape < SHADOW_FLOOR_SHAPES) out[level - 1][x][y] = (uint8_t)(shape << 3 | (t->angle[level][x][y] & 3) << 1 | !overCasts);
			}
}

int shadow_load_shapes(Js5Cache* cache, ShadowShapes out) {
	Sprite s[SHADOW_FLOOR_SHAPES];
	memset(out, 0, sizeof(ShadowShapes));
	if (js5_load_index(cache, 8) != 0) return -1;
	int group = js5_find_group(&cache->index[8], "floorshadows");
	int count = group < 0 ? 0 : sprite_load_all(cache, group, s, SHADOW_FLOOR_SHAPES);
	for (int i = 0; i < count; i++) {
		for (int y = 0; y < s[i].innerHeight; y++)
			for (int x = 0; x < s[i].innerWidth; x++) {
				int px = x + s[i].xOffset, py = y + s[i].yOffset;
				if (px < 16 && py < 16 && s[i].pixels[y * s[i].innerWidth + x]) out[i][py] |= (uint16_t)(1u << px);
			}
		sprite_free(&s[i]);
	}
	return count > 0 ? 0 : -1;
}

void shadow_floor(ShadowBits* b, const ShadowShapes shapes, int kind, int x, int z, int below) {
	int left = (shadow_project(x, below, 0) >> 3) + 1, low = (shadow_project(z, below, 1) >> 3) + 1;
	if (kind == 0 || left >= b->side || low >= b->side || left <= -16 || low <= -16) return;
	int shape = kind >> 3, turn = kind >> 1 & 3, under = kind & 1;
	for (int row = 0; row < 16; row++) {
		if (shape == 0) {
			fill_row(b, low + row, left, left + 16);
			continue;
		}
		for (int i = 0; i < 16; i++) {
			int sx = turn == 0 ? i : turn == 1 ? 15 - row : turn == 2 ? 15 - i : row, sy = turn == 0 ? 15 - row : turn == 1 ? 15 - i : turn == 2 ? row : i;
			if ((shapes[shape][sy] >> sx & 1) != under) fill_row(b, low + row, left + i, left + i + 1);
		}
	}
}

void shadow_floors(ShadowBits* b, const ShadowShapes shapes, const ShadowFloors floors, const int32_t (*heights)[105][105], int left, int low, int span) {
	const int moreX = shadowLight[0] < 0 ? SHADOW_REACH : 1, moreY = shadowLight[1] < 0 ? SHADOW_REACH : 1;
	for (int level = 1; level < SCENE_LEVELS; level++)
		for (int x = left < SHADOW_REACH ? 0 : left - SHADOW_REACH; x < left + span + moreX && x < SCENE_SIZE; x++)
			for (int y = low < SHADOW_REACH ? 0 : low - SHADOW_REACH; y < low + span + moreY && y < SCENE_SIZE; y++) {
				if (!floors[level - 1][x][y]) continue;
				int below = 0;
				for (int k = 0; k < 4; k++) below += heights[level][x + (k & 1)][y + (k >> 1)] - heights[0][x + (k & 1)][y + (k >> 1)];
				shadow_floor(b, shapes, floors[level - 1][x][y], (x - left) * 128, (y - low) * 128, below >> 2);
			}
}

uint32_t shadow_picture(const ShadowBits* b, int squareX, int squareY, uint8_t* out) {
	// With what is on both sides, each row is 128 bits and one more at either end.
	const int words = SHADOW_WORDS(b->side), first = squareX * SHADOW_TEXELS / 32;
	const uint32_t* row = b->rows + squareY * SHADOW_TEXELS * words + first;
	uint32_t any = 0, hash = 2166136261u;
	for (int y = 0; y < SHADOW_SIDE; y++) {
		const uint32_t* w = row + y * words;
		any |= w[0] | w[1] | w[2] | w[3] | (w[4] & 3);
	}
	if (!any) return 0;
	memset(out, 0, SHADOW_PICTURE);
	for (int ty = 0; ty < SHADOW_TEXELS; ty += 8)
		for (int tx = 0; tx < SHADOW_TEXELS; tx += 8) {
			// Ten rows of ten bits: the block, and what is around it. The rows of the picture go up from the south.
			uint32_t near[10], all = 0;
			for (int k = 0; k < 10; k++) {
				const uint32_t* w = row + (SHADOW_TEXELS - 8 - ty + k) * words + (tx >> 5);
				near[k] = (tx & 31) <= 22 ? w[0] >> (tx & 31) & 1023 : (w[0] >> (tx & 31) | w[1] << (32 - (tx & 31))) & 1023;
				all |= near[k];
			}
			if (!all) continue;
			uint8_t* block = out + (ty / 8 * (SHADOW_TEXELS / 8) + tx / 8) * 32;
			for (int i = 0; i < 64; i++) {
				int x = (i & 1) | (i >> 1 & 2) | (i >> 2 & 4), y = 8 - ((i >> 1 & 1) | (i >> 2 & 2) | (i >> 3 & 4));
				uint32_t here = near[y] >> x;
				int v = here & 2 ? 4 : (int)((here & 1) + (here >> 2 & 1) + (near[y - 1] >> (x + 1) & 1) + (near[y + 1] >> (x + 1) & 1));
				block[i >> 1] |= (uint8_t)(v << ((i & 1) * 4));
			}
		}
	const uint32_t* pixels = (const uint32_t*)(const void*)out;
	any = 0;
	for (int i = 0; i < SHADOW_PICTURE / 4; i++) {
		hash = (hash ^ pixels[i]) * 16777619u;
		any |= pixels[i];
	}
	return !any ? 0 : hash ? hash : 1;
}
