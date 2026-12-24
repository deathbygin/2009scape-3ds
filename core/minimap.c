#include "minimap.h"

#include <stdlib.h>
#include <string.h>

// Ported from the client's MiniMap. The image is 512x512 with the scene at offset 48, 4 pixels per tile.
// Pictures for scenery go into the image itself, and symbols such as a bank's are listed, to be drawn upright over it.

static MapScene* symbols; // kept for the life of the program, about 25 KB
static int symbolCount;
static uint8_t symbolsRead;

static const uint8_t SHAPE_MASKS[13][16] = {
	{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0}, {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1}, {1,0,0,0,1,1,0,0,1,1,1,0,1,1,1,1},
	{1,1,0,0,1,1,0,0,1,0,0,0,1,0,0,0}, {0,0,1,1,0,0,1,1,0,0,0,1,0,0,0,1}, {0,1,1,1,0,1,1,1,1,1,1,1,1,1,1,1},
	{1,1,1,0,1,1,1,0,1,1,1,1,1,1,1,1}, {1,1,0,0,1,1,0,0,1,1,0,0,1,1,0,0}, {0,0,0,0,0,0,0,0,1,0,0,0,1,1,0,0},
	{1,1,1,1,1,1,1,1,0,1,1,1,0,0,1,1}, {1,1,1,1,1,1,0,0,1,0,0,0,1,0,0,0}, {0,0,0,0,0,0,1,1,0,1,1,1,0,1,1,1},
	{0,0,0,0,0,0,0,0,0,1,1,0,1,1,1,1}};
static const uint8_t SHAPE_ROTATIONS[4][16] = {
	{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15}, {12,8,4,0,13,9,5,1,14,10,6,2,15,11,7,3},
	{15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0}, {3,7,11,15,2,6,10,14,1,5,9,13,0,4,8,12}};

// A bridge moves each tile on the bridged square down one level.
static int tile_level(const Scene* s, int level, int x, int y) {
	if (s->terrain.flags[1][x][y] & 2) return level + 1 < SCENE_LEVELS ? level + 1 : -1;
	return level;
}

static void render_tile(const Scene* s, uint32_t* pixels, int index, int level, int x, int y) {
	const TerrainScene* t = &s->terrain;
	int actual = tile_level(s, level, x, y);
	if (actual < 0) return;
	int plain = t->plainIndex[actual][x][y];
	if (plain >= 0) {
		uint32_t color = (uint32_t)t->plain[plain].flatColor;
		if (color == 0) return;
		for (int row = 0; row < 4; row++, index += MINIMAP_SIZE)
			for (int i = 0; i < 4; i++) pixels[index + i] = color;
		return;
	}
	int shaped = t->shapedIndex[actual][x][y];
	if (shaped < 0) return;
	const ShapedTile* tile = &t->shaped[shaped];
	const uint8_t* mask = SHAPE_MASKS[tile->shape];
	const uint8_t* rotation = SHAPE_ROTATIONS[tile->rotation];
	uint32_t under = (uint32_t)tile->underlayRgb, over = (uint32_t)tile->flatColor;
	int m = 0;
	for (int row = 0; row < 4; row++, index += MINIMAP_SIZE) {
		for (int i = 0; i < 4; i++) {
			int solid = mask[rotation[m++]];
			if (under != 0) pixels[index + i] = solid == 0 ? under : over;
			else if (solid != 0) pixels[index + i] = over;
		}
	}
}

static void line(uint32_t* p, int start, int step, uint32_t color) {
	for (int i = 0; i < 4; i++) p[start + i * step] = color;
}

// MiniMap.renderScenery
static void render_symbol(Scene* s, uint32_t* pixels, int locId, int rotation, int x, int y) {
	const LocDef* d = scene_get_loc(s, locId);
	if (!d || d->mapscene < 0 || d->mapscene >= symbolCount || !symbols[d->mapscene].have) return;
	MapScene* m = &symbols[d->mapscene];
	rotation = d->mapsceneTurns ? (rotation + d->mapsceneTurn) & 3 : 0;
	const Sprite* sprite = worldmap_scene_turned(m, rotation);
	if (!sprite) return;
	int width = rotation & 1 ? d->length : d->width, length = rotation & 1 ? d->width : d->length;
	int left = x * 4 + 48, top = (104 - length - y) * 4 + 48, wide = m->stretch ? width * 4 : sprite->innerWidth, high = m->stretch ? length * 4 : sprite->innerHeight;
	if (!m->stretch) {
		left += sprite->xOffset > 0 ? sprite->xOffset : 0;
		top += sprite->yOffset > 0 ? sprite->yOffset : 0;
	}
	for (int j = 0; j < high; j++) {
		for (int i = 0; i < wide; i++) {
			uint32_t p = sprite->pixels[j * sprite->innerHeight / high * sprite->innerWidth + i * sprite->innerWidth / wide];
			if (!(p >> 24) || left + i < 0 || top + j < 0 || left + i >= MINIMAP_SIZE || top + j >= MINIMAP_SIZE) continue;
			if (m->tint) p = (((p >> 16 & 255) * (m->tint >> 16 & 255) >> 8) << 16) | (((p >> 8 & 255) * (m->tint >> 8 & 255) >> 8) << 8) | ((p & 255) * (m->tint & 255) >> 8);
			pixels[(top + j) * MINIMAP_SIZE + left + i] = p & 0xFFFFFF;
		}
	}
}

static void render_features(Scene* s, uint32_t* pixels, int level, int x, int y) {
	int actual = tile_level(s, level, x, y);
	if (actual < 0) return;
	const SceneTile* tile = &s->tiles[actual][x][y];
	int offset = (103 - y) * 4 * MINIMAP_SIZE + x * 4 + 48 * MINIMAP_SIZE + 48;
	const SceneWall* w = tile->wall;
	if (w && w->hasMapscene) render_symbol(s, pixels, w->locId, w->orientation, x, y);
	else if (w) {
		uint32_t color = w->interactable ? MINIMAP_RED : MINIMAP_WHITE;
		int shape = w->shape, r = w->orientation;
		const int row = MINIMAP_SIZE;
		if (shape == 0 || shape == 2) {
			if (r == 0) line(pixels, offset, row, color);
			else if (r == 1) line(pixels, offset, 1, color);
			else if (r == 2) line(pixels, offset + 3, row, color);
			else line(pixels, offset + 3 * row, 1, color);
		}
		if (shape == 3) {
			if (r == 0) pixels[offset] = color;
			else if (r == 1) pixels[offset + 3] = color;
			else if (r == 2) pixels[offset + 3 + 3 * row] = color;
			else pixels[offset + 3 * row] = color;
		}
		if (shape == 2) {
			if (r == 3) line(pixels, offset, row, color);
			else if (r == 0) line(pixels, offset, 1, color);
			else if (r == 1) line(pixels, offset + 3, row, color);
			else line(pixels, offset + 3 * row, 1, color);
		}
	}
	for (int i = 0; i < tile->sceneryCount; i++) {
		const SceneScenery* c = tile->scenery[i];
		if (c->xMin != x || c->yMin != y) continue;
		if (c->hasMapscene) {
			render_symbol(s, pixels, c->locId, c->orientation, x, y);
			break;
		}
		if (c->shape != 9) continue;
		uint32_t color = c->interactable ? MINIMAP_RED : MINIMAP_WHITE;
		const int row = MINIMAP_SIZE;
		if (c->orientation == 0 || c->orientation == 2) {
			pixels[offset + 3 * row] = color;
			pixels[offset + 2 * row + 1] = color;
			pixels[offset + row + 2] = color;
			pixels[offset + 3] = color;
		} else {
			pixels[offset] = color;
			pixels[offset + row + 1] = color;
			pixels[offset + 2 * row + 2] = color;
			pixels[offset + 3 * row + 3] = color;
		}
		break;
	}
	if (tile->ground) render_symbol(s, pixels, tile->ground->locId, tile->ground->orientation, x, y);
}

void minimap_render(Scene* s, int plane, uint32_t* pixels) {
	const TerrainScene* t = &s->terrain;
	for (int i = 0; i < MINIMAP_SIZE * MINIMAP_SIZE; i++) pixels[i] = 1;
	for (int y = 1; y < 103; y++) {
		int offset = 4 * MINIMAP_SIZE * (103 - y) + 24628;
		for (int x = 1; x < 103; x++, offset += 4) {
			if ((t->flags[plane][x][y] & 0x18) == 0) render_tile(s, pixels, offset, plane, x, y);
			if (plane < 3 && (t->flags[plane + 1][x][y] & 8) != 0) render_tile(s, pixels, offset, plane + 1, x, y);
		}
	}
	for (int y = 1; y < 103; y++) {
		for (int x = 1; x < 103; x++) {
			if ((t->flags[plane][x][y] & 0x18) == 0) render_features(s, pixels, plane, x, y);
			if (plane < 3 && (t->flags[plane + 1][x][y] & 8) != 0) render_features(s, pixels, plane + 1, x, y);
		}
	}
}

// ---- symbols ----

enum { NORTH = 2, EAST = 8, SOUTH = 32, WEST = 128, FULL = 1 };

static void block(uint8_t* cells, int x, int y, int what) {
	if (x >= 0 && y >= 0 && x < SCENE_SIZE && y < SCENE_SIZE) cells[x * SCENE_SIZE + y] |= (uint8_t)what;
}

// Where nobody can step, as the client's CollisionMap has it, on one floor. Corners make no difference here.
static void find_blocked(Scene* s, int plane, uint8_t* cells) {
	static const int STEP_X[4] = {-1, 0, 1, 0}, STEP_Y[4] = {0, 1, 0, -1}, SIDE_OF[4] = {WEST, NORTH, EAST, SOUTH};
	memset(cells, 0, SCENE_SIZE * SCENE_SIZE);
	for (int x = 0; x < SCENE_SIZE; x++) {
		for (int y = 0; y < SCENE_SIZE; y++) {
			int level = tile_level(s, plane, x, y);
			if (level < 0) continue;
			if (s->terrain.flags[level][x][y] & 1) block(cells, x, y, FULL);
			const SceneTile* t = &s->tiles[level][x][y];
			if (t->wall && t->wall->shape != 1 && t->wall->shape != 3) {
				const LocDef* d = scene_get_loc(s, t->wall->locId);
				for (int i = 0; d && d->blockwalk && i < (t->wall->shape == 2 ? 2 : 1); i++) {
					int side = (t->wall->orientation + i) & 3;
					block(cells, x, y, SIDE_OF[side]);
					block(cells, x + STEP_X[side], y + STEP_Y[side], SIDE_OF[(side + 2) & 3]);
				}
			}
			for (int i = 0; i < t->sceneryCount; i++) {
				const LocDef* d = scene_get_loc(s, t->scenery[i]->locId);
				if (d && d->blockwalk) block(cells, x, y, FULL);
			}
			if (t->ground) {
				const LocDef* d = scene_get_loc(s, t->ground->locId);
				if (d && d->blockwalk == 1) block(cells, x, y, FULL);
			}
		}
	}
}

// Symbols wander a few steps from their place, so that those of neighbours do not cover each other. The client throws
// dice for it. Here the same place always gives the same walk, or they would jump whenever the map is built again.
static void wander(const uint8_t* cells, uint32_t seed, int fromX, int fromY, int* x, int* y) {
	for (int step = 0; step < 10; step++) {
		seed ^= seed << 13;
		seed ^= seed >> 17;
		seed ^= seed << 5;
		int way = (int)(seed >> 11 & 3), at = *x * SCENE_SIZE + *y;
		if (way == 0 && *x > 0 && fromX - 3 < *x && !(cells[at - SCENE_SIZE] & (FULL | EAST))) --*x;
		if (way == 1 && *x < 103 && fromX + 3 > *x && !(cells[at + SCENE_SIZE] & (FULL | WEST))) ++*x;
		if (way == 2 && *y > 0 && fromY - 3 < *y && !(cells[at - 1] & (FULL | NORTH))) --*y;
		if (way == 3 && *y < 103 && fromY + 3 > *y && !(cells[at + 1] & (FULL | SOUTH))) ++*y;
	}
}

// Remembers what something that changes with a variable can look like. Returns its place in the list, or -1.
static int add_kind(Minimap* m, Scene* s, const LocDef* d) {
	for (int i = 0; i < m->kindCount; i++) if (m->kinds[i].locId == d->id) return i;
	if (m->kindCount >= MINIMAP_KINDS) return -1;
	MapIconKind* k = &m->kinds[m->kindCount];
	*k = (MapIconKind){.locId = d->id, .function = -1, .varbit = d->multiLocVarbit, .varp = d->multiLocVarp, .count = d->multiLocCount > 16 ? 16 : d->multiLocCount};
	for (int i = 0; i < k->count; i++) {
		int id = d->multiLocs[i == 15 ? d->multiLocCount - 1 : i];
		if (id == -1) id = d->multiLocs[d->multiLocCount - 1]; // the one for when no other fits
		const LocDef* other = id >= 0 ? scene_get_loc(s, id) : NULL;
		k->functions[i] = other ? other->mapfunction : -1;
	}
	return m->kindCount++;
}

static int function_of(Scene* s, const LocDef* d) {
	for (int i = 0; i < d->multiLocCount; i++) {
		const LocDef* other = d->multiLocs[i] >= 0 ? scene_get_loc(s, d->multiLocs[i]) : NULL;
		if (other && other->mapfunction >= 0) return other->mapfunction;
	}
	return d->mapfunction;
}

static void collect_icons(Minimap* m, Scene* s) {
	uint8_t* cells = malloc(SCENE_SIZE * SCENE_SIZE);
	m->iconCount = m->kindCount = 0;
	for (int plane = 0; cells && plane < SCENE_LEVELS; plane++) {
		int ready = 0;
		for (int x = 0; x < SCENE_SIZE; x++) {
			for (int y = 0; y < SCENE_SIZE && m->iconCount < MINIMAP_ICONS; y++) {
				int level = tile_level(s, plane, x, y);
				const SceneGround* g = level < 0 ? NULL : s->tiles[level][x][y].ground;
				const LocDef* d = g ? scene_get_loc(s, g->locId) : NULL;
				int function = d ? function_of(s, d) : -1, atX = x, atY = y, kind = -1;
				if (function < 0 || (d->multiLocs && (kind = add_kind(m, s, d)) < 0)) continue;
				if (function != 22 && function != 29 && function != 34 && function != 36 && function != 46 && function != 47 && function != 48) {
					if (!ready) find_blocked(s, plane, cells);
					ready = 1;
					uint32_t seed = (uint32_t)(s->terrain.originX + x) * 73856093u ^ (uint32_t)(s->terrain.originY + y) * 19349663u ^ (uint32_t)g->locId * 83492791u;
					wander(cells, seed ? seed : 1, x, y, &atX, &atY);
				}
				m->icons[m->iconCount++] = (MinimapIcon){(int16_t)atX, (int16_t)atY, (int16_t)function, (int8_t)kind, (uint8_t)plane};
			}
		}
	}
	free(cells);
}

// ---- keeping the picture of every floor ----

// Each row is the same as the one above, or runs of a length less one and a colour.
static uint8_t* pack(const uint32_t* pixels, size_t* size) {
	size_t room = 32768, n = 0;
	uint8_t* out = malloc(room);
	uint16_t rows[2][MINIMAP_SHOWN];
	for (int y = 0; out && y < MINIMAP_SHOWN; y++) {
		uint16_t *row = rows[y & 1], *above = rows[~y & 1];
		const uint32_t* from = pixels + (y + 48) * MINIMAP_SIZE + 48;
		for (int x = 0; x < MINIMAP_SHOWN; x++) row[x] = (uint16_t)((from[x] >> 8 & 0xF800) | (from[x] >> 5 & 0x07E0) | (from[x] >> 3 & 0x001F));
		if (n + 1 + MINIMAP_SHOWN * 3 > room) {
			uint8_t* grown = realloc(out, room += 32768);
			if (!grown) {
				free(out);
				return NULL;
			}
			out = grown;
		}
		int same = y > 0 && memcmp(row, above, sizeof(rows[0])) == 0;
		out[n++] = (uint8_t)same;
		for (int x = 0; !same && x < MINIMAP_SHOWN;) {
			int run = 1;
			while (run < 256 && x + run < MINIMAP_SHOWN && row[x + run] == row[x]) run++;
			out[n++] = (uint8_t)(run - 1);
			out[n++] = (uint8_t)(row[x] >> 8);
			out[n++] = (uint8_t)row[x];
			x += run;
		}
	}
	*size = n;
	uint8_t* fits = out ? realloc(out, n) : NULL;
	return fits ? fits : out;
}

int minimap_build(Minimap* m, Scene* s) {
	minimap_clear(m);
	if (!m->icons) m->icons = malloc(sizeof(MinimapIcon) * MINIMAP_ICONS);
	if (!m->kinds) m->kinds = malloc(sizeof(MapIconKind) * MINIMAP_KINDS);
	uint32_t* pixels = malloc(MINIMAP_SIZE * MINIMAP_SIZE * 4);
	if (!m->icons || !m->kinds || !pixels) {
		free(pixels);
		return -1;
	}
	if (!symbolsRead) {
		symbolCount = worldmap_load_scenes(s->cache, &symbols);
		symbolsRead = symbolCount > 0;
	}
	int bad = 0;
	for (int plane = 0; plane < SCENE_LEVELS; plane++) {
		size_t size = 0;
		minimap_render(s, plane, pixels);
		m->packed[plane] = pack(pixels, &size);
		m->packedSize += size;
		if (!m->packed[plane]) bad = -1;
	}
	free(pixels);
	collect_icons(m, s);
	return bad;
}

void minimap_unpack(const Minimap* m, int plane, uint16_t* out) {
	const uint8_t* p = m->packed[plane & 3];
	if (!p) {
		memset(out, 0, sizeof(uint16_t) * MINIMAP_SHOWN * MINIMAP_SHOWN);
		return;
	}
	for (int y = 0; y < MINIMAP_SHOWN; y++, out += MINIMAP_SHOWN) {
		if (*p++) {
			memcpy(out, out - MINIMAP_SHOWN, sizeof(uint16_t) * MINIMAP_SHOWN);
			continue;
		}
		for (int x = 0; x < MINIMAP_SHOWN; p += 3) {
			uint16_t colour = (uint16_t)(p[1] << 8 | p[2]);
			for (int run = *p + 1; run > 0; run--) out[x++] = colour;
		}
	}
}

void minimap_clear(Minimap* m) {
	for (int i = 0; i < SCENE_LEVELS; i++) {
		free(m->packed[i]);
		m->packed[i] = NULL;
	}
	m->packedSize = 0;
	m->iconCount = m->kindCount = 0;
}
