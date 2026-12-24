#include "worldmap.h"

#include <stdlib.h>
#include <string.h>

#include "model.h"

#define ARCHIVE_MAPS 23
#define ARCHIVE_LOCS 16
#define GROUP_SCENES 34
#define SPRITE_FUNCTIONS 318
#define TILES 4096
#define SIDE 64
#define MAP_MAGIC 0x31504D57
#define MAX_KINDS 1024
#define NOT_THERE 0x4B5368

enum { PART_UNDER, PART_OVER, PART_OVER2, PART_LOCS, PARTS };
static const char* const PART_NAMES[PARTS] = {"underlay", "overlay", "overlay2", "loc"};

const int WORLDMAP_SCALES[WORLDMAP_ZOOMS] = {98304, 131072, 196608, 262144, 524288};
const int WORLDMAP_PERCENTS[WORLDMAP_ZOOMS] = {37, 50, 75, 100, 200};

typedef struct {
	uint32_t magic, crc, size;
	int32_t minX, minY, columns, rows, kinds;
} MapHead;

static int be16(const uint8_t* p) {
	return p[0] << 8 | p[1];
}

// ---- making the file ----

typedef struct {
	uint8_t* data;
	size_t size, room;
	int bad;
} Packed;

static void put(Packed* p, const void* data, size_t size) {
	if (p->bad) return;
	if (p->size + size > p->room) {
		size_t room = p->room + (size > 128 * 1024 ? size : 128 * 1024);
		uint8_t* grown = realloc(p->data, room);
		if (!grown) {
			p->bad = 1;
			return;
		}
		p->data = grown;
		p->room = room;
	}
	memcpy(p->data + p->size, data, size);
	p->size += size;
}

// Runs of three or more become two bytes, and anything else is kept as it is.
static void put_runs(Packed* p, const uint8_t* in, int count) {
	int at = 0;
	while (at < count) {
		int run = 1;
		while (at + run < count && run < 130 && in[at + run] == in[at]) run++;
		if (run >= 3) {
			uint8_t pair[2] = {(uint8_t)(run + 125), in[at]};
			put(p, pair, 2);
			at += run;
			continue;
		}
		int length = run;
		while (at + length < count && length < 128) {
			if (at + length + 2 < count && in[at + length] == in[at + length + 1] && in[at + length] == in[at + length + 2]) break;
			length++;
		}
		uint8_t n = (uint8_t)(length - 1);
		put(p, &n, 1);
		put(p, in + at, (size_t)length);
		at += length;
	}
}

static const uint8_t* get_runs(const uint8_t* in, uint8_t* out, int count) {
	int at = 0;
	while (at < count) {
		int n = *in++;
		if (n < 128) {
			int length = n + 1 > count - at ? count - at : n + 1;
			memcpy(out + at, in, (size_t)length);
			in += n + 1;
			at += length;
		} else {
			int length = n - 125 > count - at ? count - at : n - 125;
			memset(out + at, *in++, (size_t)length);
			at += length;
		}
	}
	return in;
}

// Takes the unpacked group a piece at a time. Its files follow one another with nothing between them, and each has
// every region once, so a region that comes again is the first of the next file.
typedef struct {
	Packed out;
	int minX, minY, columns, rows;
	int order[PARTS], file;
	uint32_t* places;
	uint8_t* seen;
	uint8_t *first, *second; // what has been read of this region: ids and shapes, or walls
	MapThing *scenes, *icons;
	int sceneCount, iconCount;
	int32_t* kinds;
	int kindCount;
	int head[3], headAt, tile, step, column, row;
	int flags, value;
	size_t total, expected;
	volatile int *progress, *stop;
	int rc;
} Maker;

static int maker_kind(Maker* m, int loc) {
	for (int i = 0; i < m->kindCount; i++) if (m->kinds[i] == loc) return i;
	if (m->kindCount >= MAX_KINDS) return -1;
	m->kinds[m->kindCount] = loc;
	return m->kindCount++;
}

static void put_things(Packed* p, const MapThing* things, int count) {
	uint16_t n = (uint16_t)count;
	put(p, &n, 2);
	for (int i = 0; i < count; i++) {
		uint8_t b[5] = {(uint8_t)things[i].at, (uint8_t)(things[i].at >> 8), (uint8_t)things[i].value, (uint8_t)(things[i].value >> 8), (uint8_t)(things[i].value >> 16)};
		put(p, b, 5);
	}
}

static void region_done(Maker* m) {
	int part = m->order[m->file];
	if (m->column >= 0) {
		m->places[(m->row * m->columns + m->column) * PARTS + part] = (uint32_t)m->out.size;
		put_runs(&m->out, m->first, TILES);
		if (part == PART_OVER || part == PART_OVER2) put_runs(&m->out, m->second, TILES);
		if (part == PART_LOCS) {
			put_things(&m->out, m->scenes, m->sceneCount);
			put_things(&m->out, m->icons, m->iconCount);
		}
	}
	m->headAt = 0;
}

static int region_begin(Maker* m) {
	if (m->head[0] == 1) return -20; // part of a region, which this map never has
	int x = m->head[1] - m->minX, y = m->head[2] - m->minY;
	m->column = x >= 0 && x < m->columns && y >= 0 && y < m->rows ? x : -1;
	m->row = y;
	if (m->column >= 0) {
		uint8_t* seen = &m->seen[y * m->columns + x];
		if (*seen == m->file + 1) {
			if (++m->file >= PARTS) return -21;
		}
		*seen = (uint8_t)(m->file + 1);
	}
	memset(m->first, 0, TILES);
	memset(m->second, 0, TILES);
	m->sceneCount = m->iconCount = 0;
	m->tile = m->step = 0;
	return 0;
}

static void next_tile(Maker* m) {
	m->step = 0;
	if (++m->tile >= TILES) region_done(m);
}

static void loc_step(Maker* m, int b) {
	// step 0 is the flags, 1 the wall, 2 to 4 the scene and 5 to 7 the symbol.
	int tile = m->tile;
	if (m->step == 0) {
		m->flags = b;
		m->value = 0;
		m->step = 1;
	} else if (m->step == 1) {
		m->first[tile] = (uint8_t)b;
		m->flags &= ~1;
		m->step = 2;
	} else {
		m->value = m->value << 8 | b;
		m->step++;
		if (m->step == 5) {
			if (m->sceneCount < TILES) m->scenes[m->sceneCount++] = (MapThing){(uint16_t)tile, (uint32_t)m->value};
			m->flags &= ~2;
			m->value = 0;
		} else if (m->step == 8) {
			int kind = maker_kind(m, m->value - 1);
			if (kind >= 0 && m->iconCount < TILES) m->icons[m->iconCount++] = (MapThing){(uint16_t)tile, (uint32_t)kind};
			m->flags &= ~4;
		}
	}
	if (m->step == 1 && !(m->flags & 1)) m->step = 2;
	if (m->step == 2 && !(m->flags & 2)) m->step = 5;
	if (m->step == 5 && !(m->flags & 4)) m->step = 8;
	if (m->step == 8) next_tile(m);
}

static int maker_sink(void* to, const uint8_t* data, size_t size) {
	Maker* m = to;
	for (size_t i = 0; i < size && !m->rc; i++) {
		int b = data[i];
		if (m->headAt < 3) {
			// After the last region comes the table of sizes, which looks like nothing sensible.
			if (m->total + i + 4 * PARTS + 1 >= m->expected) return 0;
			m->head[m->headAt++] = b;
			if (m->headAt == 3) m->rc = region_begin(m);
			continue;
		}
		int part = m->order[m->file];
		if (part == PART_UNDER) {
			m->first[m->tile] = (uint8_t)b;
			next_tile(m);
		} else if (part == PART_LOCS) loc_step(m, b);
		else if (m->step == 0) {
			m->first[m->tile] = (uint8_t)b;
			if (b) m->step = 1;
			else next_tile(m);
		} else {
			m->second[m->tile] = (uint8_t)b;
			next_tile(m);
		}
	}
	m->total += size;
	if (m->expected) *m->progress = (int)(m->total * 90 / m->expected);
	if (*m->stop) m->rc = -22;
	return m->rc || m->out.bad;
}

// The bounds of the only map there is, from its own description.
static int read_details(WorldMap* map, Js5Cache* cache, int group) {
	Js5Buffer packed = {0, 0}, file = {0, 0};
	const Js5Index* index = &cache->index[ARCHIVE_MAPS];
	if (js5_read_group(cache, ARCHIVE_MAPS, (uint32_t)group, NULL, &packed) != 0) return -10;
	const Js5Group* g = &index->groups[group];
	int rc = js5_group_file(index, (uint32_t)group, &packed, g->fileIds ? g->fileIds[0] : 0, &file);
	free(packed.data);
	if (rc != 0) return -11;
	const uint8_t *p = file.data, *end = p + file.size;
	for (int i = 0; i < 2; i++) {
		while (p < end && *p) p++;
		p++;
	}
	if (p + 11 > end) {
		free(file.data);
		return -12;
	}
	map->startX = be16(p) * SIDE;
	map->startY = be16(p + 2) * SIDE;
	map->startZoom = p[9];
	int count = p[10], minX = 65535, minY = 65535, maxX = 0, maxY = 0;
	for (p += 11; count > 0 && p + 8 <= end; count--, p += 8) {
		if (be16(p) < minX) minX = be16(p);
		if (be16(p + 2) < minY) minY = be16(p + 2);
		if (be16(p + 4) > maxX) maxX = be16(p + 4);
		if (be16(p + 6) > maxY) maxY = be16(p + 6);
	}
	free(file.data);
	map->minX = minX >> 6;
	map->minY = minY >> 6;
	map->columns = (maxX >> 6) - map->minX + 1;
	map->rows = (maxY >> 6) - map->minY + 1;
	return map->columns < 1 || map->rows < 1 || map->columns > 128 || map->rows > 128 ? -13 : 0;
}

static int make(WorldMap* map, Js5Cache* cache, int group, volatile int* progress, volatile int* stop) {
	const Js5Index* index = &cache->index[ARCHIVE_MAPS];
	const Js5Group* g = &index->groups[group];
	if (!g->fileHashes || g->size != PARTS) return -30;
	Maker m;
	memset(&m, 0, sizeof(m));
	for (int i = 0; i < PARTS; i++) {
		m.order[i] = -1;
		for (int k = 0; k < PARTS; k++) {
			uint32_t hash = 0;
			for (const char* c = PART_NAMES[k]; *c; c++) hash = hash * 31 + (uint8_t)*c;
			if (hash == g->fileHashes[i]) m.order[i] = k;
		}
		if (m.order[i] < 0) return -31;
	}
	Js5Buffer raw = {0, 0};
	uint32_t version;
	if (js5_read_raw(cache, ARCHIVE_MAPS, (uint32_t)group, &raw, &version) != 0) return -32;
	int cells = map->columns * map->rows, rc = 0;
	m.minX = map->minX;
	m.minY = map->minY;
	m.columns = map->columns;
	m.rows = map->rows;
	m.progress = progress;
	m.stop = stop;
	m.places = calloc((size_t)cells * PARTS, sizeof(uint32_t));
	m.seen = calloc((size_t)cells, 1);
	m.first = malloc(TILES);
	m.second = malloc(TILES);
	m.scenes = malloc(sizeof(MapThing) * TILES);
	m.icons = malloc(sizeof(MapThing) * TILES);
	m.kinds = malloc(sizeof(int32_t) * MAX_KINDS);
	MapHead head = {MAP_MAGIC, g->crc, 0, map->minX, map->minY, map->columns, map->rows, 0};
	if (!m.places || !m.seen || !m.first || !m.second || !m.scenes || !m.icons || !m.kinds) rc = -33;
	if (rc == 0) {
		put(&m.out, &head, sizeof(head));
		put(&m.out, m.places, (size_t)cells * PARTS * 4);
		put(&m.out, m.kinds, sizeof(int32_t) * MAX_KINDS); // filled in at the end
		uint32_t length = raw.size >= 9 ? (uint32_t)be16(raw.data + 1) << 16 | (uint32_t)be16(raw.data + 3) : 0;
		if (raw.size < 9 || raw.data[0] != 1 || length + 9 > raw.size) rc = -34;
		else {
			m.expected = (size_t)((uint32_t)be16(raw.data + 5) << 16 | (uint32_t)be16(raw.data + 7));
			rc = js5_bunzip2_stream(raw.data + 9, length, maker_sink, &m);
			if (m.rc) rc = m.rc;
			// The last file ends with the table still to come, which nothing above read.
			else if (rc == 0 && m.file != PARTS - 1) rc = -35;
			if (rc == 0 && m.out.bad) rc = -36;
		}
	}
	free(raw.data);
	if (rc == 0) {
		head.size = (uint32_t)m.out.size;
		head.kinds = m.kindCount;
		memcpy(m.out.data, &head, sizeof(head));
		memcpy(m.out.data + sizeof(head), m.places, (size_t)cells * PARTS * 4);
		memcpy(m.out.data + sizeof(head) + (size_t)cells * PARTS * 4, m.kinds, sizeof(int32_t) * (size_t)m.kindCount);
		map->packed = m.out.data;
		map->packedSize = m.out.size;
	} else free(m.out.data);
	free(m.places);
	free(m.seen);
	free(m.first);
	free(m.second);
	free(m.scenes);
	free(m.icons);
	free(m.kinds);
	return rc;
}

static int read_made(WorldMap* map, const char* path, uint32_t crc) {
	FILE* f = fopen(path, "rb");
	if (!f) return -1;
	MapHead head;
	int ok = fread(&head, 1, sizeof(head), f) == sizeof(head) && head.magic == MAP_MAGIC && head.crc == crc && head.minX == map->minX && head.minY == map->minY
		&& head.columns == map->columns && head.rows == map->rows && head.size > sizeof(head) && head.size < 8 * 1024 * 1024 && head.kinds >= 0 && head.kinds <= MAX_KINDS;
	if (ok) {
		map->packed = malloc(head.size);
		ok = map->packed != NULL;
	}
	if (ok) {
		memcpy(map->packed, &head, sizeof(head));
		ok = fread(map->packed + sizeof(head), 1, head.size - sizeof(head), f) == head.size - sizeof(head) && fgetc(f) == EOF;
		map->packedSize = head.size;
	}
	fclose(f);
	if (ok) return 0;
	free(map->packed);
	map->packed = NULL;
	return -2;
}

// Written under another name first, so that one cut short is never taken for a whole one.
static void write_made(const WorldMap* map, const char* path) {
	char other[300];
	snprintf(other, sizeof(other), "%s.new", path);
	FILE* f = fopen(other, "wb");
	if (!f) return;
	int ok = fwrite(map->packed, 1, map->packedSize, f) == map->packedSize;
	if (fclose(f) != 0) ok = 0;
	remove(path);
	if (!ok || rename(other, path) != 0) remove(other);
}

// ---- opening ----

static int read_loc(Js5Cache* cache, int id, LocDef* out) {
	if (js5_load_index(cache, ARCHIVE_LOCS) != 0) return -1;
	Js5Buffer group = {0, 0}, file = {0, 0};
	if (js5_read_group(cache, ARCHIVE_LOCS, (uint32_t)id >> 8, NULL, &group) != 0) return -2;
	int rc = js5_group_file(&cache->index[ARCHIVE_LOCS], (uint32_t)id >> 8, &group, (uint32_t)id & 255, &file);
	free(group.data);
	if (rc != 0) return -3;
	loc_decode(out, id, file.data, file.size);
	free(file.data);
	return 0;
}

static void read_kinds(WorldMap* map, Js5Cache* cache) {
	const MapHead* head = (const MapHead*)(const void*)map->packed;
	const int32_t* ids = (const int32_t*)(const void*)(map->packed + sizeof(MapHead) + (size_t)(map->columns * map->rows) * PARTS * 4);
	map->kinds = calloc((size_t)(head->kinds ? head->kinds : 1), sizeof(MapIconKind));
	map->kindCount = map->kinds ? head->kinds : 0;
	for (int i = 0; i < map->kindCount; i++) {
		MapIconKind* k = &map->kinds[i];
		*k = (MapIconKind){.locId = ids[i], .function = -1, .varbit = -1, .varp = -1};
		LocDef d;
		if (read_loc(cache, ids[i], &d) != 0) continue;
		k->function = d.mapfunction;
		if (d.multiLocs) {
			k->varbit = d.multiLocVarbit;
			k->varp = d.multiLocVarp;
			k->count = d.multiLocCount > 16 ? 16 : d.multiLocCount;
			for (int n = 0; n < k->count; n++) {
				LocDef other;
				k->functions[n] = -1;
				if (d.multiLocs[n] < 0 || read_loc(cache, d.multiLocs[n], &other) != 0) continue;
				k->functions[n] = other.mapfunction;
				loc_free(&other);
			}
			// Past the end means the last, wherever that really was.
			if (d.multiLocCount > 16) k->functions[15] = -1;
		}
		loc_free(&d);
	}
}

static void turn(Sprite* s) {
	uint32_t* out = malloc(sizeof(uint32_t) * (size_t)(s->innerWidth * s->innerHeight + 1));
	if (!out) return;
	int at = 0;
	for (int column = 0; column < s->innerWidth; column++)
		for (int row = s->innerHeight - 1; row >= 0; row--) out[at++] = s->pixels[column + row * s->innerWidth];
	free(s->pixels);
	s->pixels = out;
	int w = s->innerWidth;
	s->innerWidth = s->innerHeight;
	s->innerHeight = w;
	s->width = s->innerWidth;
	s->height = s->innerHeight;
	int edge = s->yOffset;
	s->yOffset = s->xOffset;
	s->xOffset = -edge; // the client works this out from sizes it has just made equal
}

int worldmap_load_scenes(Js5Cache* cache, MapScene** out) {
	*out = NULL;
	const Js5Index* index = &cache->index[2];
	Js5Buffer group = {0, 0};
	if (js5_load_index(cache, 2) != 0 || js5_read_group(cache, 2, GROUP_SCENES, NULL, &group) != 0) return 0;
	const Js5Group* g = &index->groups[GROUP_SCENES];
	int count = (int)(g->fileIds ? g->fileIds[g->size - 1] + 1 : g->size);
	MapScene* scenes = calloc((size_t)(count ? count : 1), sizeof(MapScene));
	if (!scenes) count = 0;
	for (int i = 0; i < count; i++) {
		MapScene* s = &scenes[i];
		Js5Buffer file = {0, 0};
		s->spriteId = -1;
		if (js5_group_file(index, GROUP_SCENES, &group, (uint32_t)i, &file) != 0) continue;
		const uint8_t *p = file.data, *end = p + file.size;
		while (p < end && *p) {
			int op = *p++;
			if (op == 1 && p + 2 <= end) s->spriteId = be16(p), p += 2;
			else if (op == 2 && p + 3 <= end) s->tint = (uint32_t)p[0] << 16 | (uint32_t)be16(p + 1), p += 3;
			else if (op == 3) s->stretch = 1;
			else if (op == 4) s->spriteId = -1;
		}
		free(file.data);
		if (s->spriteId < 0 || sprite_load(cache, s->spriteId, &s->turns[0]) != 0) continue;
		s->have = 1;
	}
	free(group.data);
	*out = scenes;
	return count;
}

const Sprite* worldmap_scene_turned(MapScene* s, int turns) {
	Sprite* sprite = &s->turns[turns];
	if (s->have & 1 << turns) return sprite;
	// Each is the one before it turned once more.
	*sprite = s->turns[0];
	sprite->pixels = malloc(sizeof(uint32_t) * (size_t)(sprite->innerWidth * sprite->innerHeight + 1));
	if (!sprite->pixels) return NULL;
	memcpy(sprite->pixels, s->turns[0].pixels, sizeof(uint32_t) * (size_t)(sprite->innerWidth * sprite->innerHeight));
	for (int n = 0; n < turns; n++) turn(sprite);
	s->have |= (uint8_t)(1 << turns);
	return sprite;
}

void worldmap_free_scenes(MapScene* scenes, int count) {
	for (int i = 0; i < count; i++) for (int k = 0; k < 4; k++) sprite_free(&scenes[i].turns[k]);
	free(scenes);
}

static void read_labels(WorldMap* map, Js5Cache* cache) {
	const Js5Index* index = &cache->index[ARCHIVE_MAPS];
	int group = js5_find_group(index, "main_labels");
	Js5Buffer packed = {0, 0};
	if (group < 0 || js5_read_group(cache, ARCHIVE_MAPS, (uint32_t)group, NULL, &packed) != 0) return;
	const Js5Group* g = &index->groups[group];
	map->labels = calloc(g->size ? g->size : 1, sizeof(MapLabel));
	for (uint32_t i = 0; map->labels && i < g->size; i++) {
		Js5Buffer file = {0, 0};
		if (js5_group_file(index, (uint32_t)group, &packed, g->fileIds ? g->fileIds[i] : i, &file) != 0) continue;
		size_t length = 0;
		while (length < file.size && file.data[length]) length++;
		if (length + 10 <= file.size) {
			MapLabel* l = &map->labels[map->labelCount++];
			const uint8_t* p = file.data + length + 1;
			snprintf(l->name, sizeof(l->name), "%s", (const char*)file.data);
			l->size = p[0] & 3;
			l->shown = (p[0] & 8) != 0;
			l->place = (p[0] & 16) == 0;
			l->x = be16(p + 1);
			l->y = be16(p + 3);
			l->colour = (uint32_t)be16(p + 5) << 16 | (uint32_t)be16(p + 7);
			if (l->colour == 0xFFFFFFFFu) l->colour = l->size == 2 ? 0xFFAA00 : 0xFFFFFF;
			l->colour &= 0xFFFFFF;
		}
		free(file.data);
	}
	free(packed.data);
}

int worldmap_open(WorldMap* map, Js5Cache* cache, const TerrainTypes* types, const uint32_t* palette, const char* path, volatile int* progress, volatile int* stop) {
	memset(map, 0, sizeof(*map));
	*progress = 0;
	map->types = types;
	map->palette = palette;
	int rc = js5_load_index(cache, ARCHIVE_MAPS);
	if (rc != 0) return rc;
	int details = js5_find_group(&cache->index[ARCHIVE_MAPS], "details"), group = js5_find_group(&cache->index[ARCHIVE_MAPS], "main");
	if (details < 0 || group < 0) return -9;
	if ((rc = read_details(map, cache, details)) != 0) return rc;
	map->fromFile = path && read_made(map, path, cache->index[ARCHIVE_MAPS].groups[group].crc) == 0;
	if (!map->fromFile) {
		rc = make(map, cache, group, progress, stop);
		if (rc != 0) return rc;
		if (path) write_made(map, path);
	}
	*progress = 92;
	map->places = (const uint32_t*)(const void*)(map->packed + sizeof(MapHead));
	for (int i = 0; i < 256; i++) map->overlays[i + 1] = terrain_overlay_colour(types, palette, i);
	read_kinds(map, cache);
	*progress = 95;
	if (!*stop) map->sceneCount = worldmap_load_scenes(cache, &map->scenes);
	*progress = 98;
	int icons = *stop ? 0 : sprite_load_all(cache, SPRITE_FUNCTIONS, map->icons, WORLDMAP_FUNCTIONS);
	map->iconCount = icons < 0 ? 0 : icons;
	read_labels(map, cache);
	*progress = 100;
	return *stop ? -22 : 0;
}

void worldmap_close(WorldMap* map) {
	free(map->packed);
	free(map->kinds);
	worldmap_free_scenes(map->scenes, map->sceneCount);
	for (int i = 0; i < map->iconCount; i++) sprite_free(&map->icons[i]);
	free(map->labels);
	for (int i = 0; i < WORLDMAP_REGIONS_KEPT; i++) {
		if (!map->regions[i]) continue;
		free(map->regions[i]->scenes);
		free(map->regions[i]->icons);
		free(map->regions[i]);
	}
	memset(map, 0, sizeof(*map));
}

// ---- regions ----

static uint16_t to565(uint32_t c) {
	return (uint16_t)((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F));
}

// The place of a tile in reading order, which goes up each column from the south west.
static int place_of(int order) {
	return (SIDE - 1 - (order & 63)) << 6 | order >> 6;
}

static const uint8_t* part_of(const WorldMap* map, int column, int row, int part) {
	if (column < 0 || row < 0 || column >= map->columns || row >= map->rows) return NULL;
	uint32_t at = map->places[(row * map->columns + column) * PARTS + part];
	return at && at < map->packedSize ? map->packed + at : NULL;
}

static void unpack(const uint8_t** from, uint8_t* out) {
	uint8_t order[TILES];
	*from = get_runs(*from, order, TILES);
	for (int i = 0; i < TILES; i++) out[place_of(i)] = order[i];
}

static MapThing* unpack_things(const uint8_t** from, int* count) {
	const uint8_t* p = *from;
	int n = p[0] | p[1] << 8;
	MapThing* out = malloc(sizeof(MapThing) * (size_t)(n ? n : 1));
	p += 2;
	*from = p + n * 5;
	*count = out ? n : 0;
	for (int i = 0; i < *count; i++, p += 5) out[i] = (MapThing){(uint16_t)place_of(p[0] | p[1] << 8), (uint32_t)p[2] | (uint32_t)p[3] << 8 | (uint32_t)p[4] << 16};
	return out;
}

#define EDGE 5
#define WIDE (SIDE + EDGE * 2)

// Each tile takes the average of the ten by ten around it, from four before to five after.
static void blend_ground(const WorldMap* map, MapRegion* r) {
	uint8_t* all = calloc(WIDE * WIDE, 1); // from five tiles north west of the region
	uint8_t* one = malloc(TILES);
	if (!all || !one) {
		free(all);
		free(one);
		return;
	}
	for (int dy = -1; dy <= 1; dy++) {
		for (int dx = -1; dx <= 1; dx++) {
			const uint8_t* from = part_of(map, r->column + dx, r->row - dy, PART_UNDER);
			if (!from) continue;
			unpack(&from, one);
			for (int y = 0; y < SIDE; y++) {
				int ay = y + dy * SIDE + EDGE;
				if (ay < 0 || ay >= WIDE) continue;
				for (int x = 0; x < SIDE; x++) {
					int ax = x + dx * SIDE + EDGE;
					if (ax >= 0 && ax < WIDE) all[ay * WIDE + ax] = one[y << 6 | x];
				}
			}
		}
	}
	free(one);
	int hue[WIDE] = {0}, sat[WIDE] = {0}, light[WIDE] = {0}, chroma[WIDE] = {0}, count[WIDE] = {0};
	for (int y = 0; y < SIDE + 2 * EDGE; y++) {
		// Each column's sum over ten rows, of which this row is the last.
		for (int x = 0; x < WIDE; x++) {
			for (int turnOf = 0; turnOf < 2; turnOf++) {
				int from = turnOf ? y - 2 * EDGE : y, sign = turnOf ? -1 : 1;
				int id = from >= 0 ? all[from * WIDE + x] : 0;
				if (!id || (uint32_t)id > map->types->fluCount) continue;
				const FluDef* f = &map->types->flu[id - 1];
				hue[x] += sign * f->weightedHue;
				sat[x] += sign * f->saturation;
				light[x] += sign * f->lightness;
				chroma[x] += sign * f->chroma;
				count[x] += sign;
			}
		}
		int row = y - 2 * EDGE;
		if (row < 0) continue;
		int h = 0, s = 0, l = 0, c = 0, n = 0;
		for (int x = 1; x < WIDE; x++) {
			h += hue[x], s += sat[x], l += light[x], c += chroma[x], n += count[x];
			if (x > 2 * EDGE) h -= hue[x - 2 * EDGE], s -= sat[x - 2 * EDGE], l -= light[x - 2 * EDGE], c -= chroma[x - 2 * EDGE], n -= count[x - 2 * EDGE];
			int column = x - 2 * EDGE;
			if (column < 0) continue;
			if (n > 0 && all[(row + EDGE) * WIDE + column + EDGE])
				r->ground[row << 6 | column] = to565(c == 0 ? map->palette[2] : terrain_ground_colour(map->palette, l / n, s / n, h * 256 / c));
		}
	}
	free(all);
}

static void read_region(const WorldMap* map, MapRegion* r) {
	free(r->scenes);
	free(r->icons);
	r->scenes = r->icons = NULL;
	r->sceneCount = r->iconCount = 0;
	memset(r->ground, 0, sizeof(r->ground));
	memset(r->over, 0, TILES * 5);
	const uint8_t* p = part_of(map, r->column, r->row, PART_OVER);
	r->empty = !part_of(map, r->column, r->row, PART_UNDER);
	if (p) {
		unpack(&p, r->over);
		unpack(&p, r->overShape);
	}
	if ((p = part_of(map, r->column, r->row, PART_OVER2)) != NULL) {
		unpack(&p, r->over2);
		unpack(&p, r->over2Shape);
	}
	if ((p = part_of(map, r->column, r->row, PART_LOCS)) != NULL) {
		unpack(&p, r->walls);
		r->scenes = unpack_things(&p, &r->sceneCount);
		r->icons = unpack_things(&p, &r->iconCount);
	}
	if (!r->empty) blend_ground(map, r);
}

// NULL if it is not on the map, or not ready and may not be read now.
static MapRegion* region_at(WorldMap* map, int column, int row, int* most, int* left) {
	if (column < 0 || row < 0 || column >= map->columns || row >= map->rows || !part_of(map, column, row, PART_UNDER)) return NULL;
	int oldest = 0;
	for (int i = 0; i < WORLDMAP_REGIONS_KEPT; i++) {
		MapRegion* r = map->regions[i];
		if (r && r->column == column && r->row == row) {
			r->used = map->clock;
			return r;
		}
		if (!map->regions[oldest]) continue;
		if (!r || r->used < map->regions[oldest]->used) oldest = i;
	}
	if (*most <= 0) {
		(*left)++;
		return NULL;
	}
	(*most)--;
	if (!map->regions[oldest]) map->regions[oldest] = calloc(1, sizeof(MapRegion));
	MapRegion* r = map->regions[oldest];
	if (!r) return NULL;
	r->column = column;
	r->row = row;
	r->used = map->clock;
	read_region(map, r);
	return r;
}

// ---- drawing ----

static int scaled(int value, int zoom) {
	return (int)((int64_t)value * WORLDMAP_SCALES[zoom] >> 16);
}

// Positions are from the map's north west corner.
int worldmap_pixel_x(const WorldMap* map, int tileX, int zoom) {
	return scaled(tileX - map->minX * SIDE, zoom);
}

int worldmap_pixel_y(const WorldMap* map, int tileY, int zoom) {
	return scaled((map->minY + map->rows) * SIDE - 1 - tileY, zoom);
}

static int tile_of(int pixel, int zoom) {
	return (int)((((int64_t)pixel << 16) + 65535) / WORLDMAP_SCALES[zoom]);
}

int worldmap_tile_x(const WorldMap* map, int pixel, int zoom) {
	return map->minX * SIDE + tile_of(pixel, zoom);
}

int worldmap_tile_y(const WorldMap* map, int pixel, int zoom) {
	return (map->minY + map->rows) * SIDE - 1 - tile_of(pixel, zoom);
}

typedef struct {
	uint16_t* pixels;
	int width, height;
} Canvas;

static void box(const Canvas* c, int x, int y, int w, int h, uint16_t colour) {
	int right = x + w > c->width ? c->width : x + w, bottom = y + h > c->height ? c->height : y + h;
	if (x < 0) x = 0;
	if (y < 0) y = 0;
	for (; y < bottom; y++) for (int i = x; i < right; i++) c->pixels[y * c->width + i] = colour;
}

// Whether an overlay covers a pixel of its tile. x and y are from the top left, and r and b from the far sides.
static int covers(int shape, int rotation, int x, int y, int w, int h) {
	int r = w - 1 - x, b = h - 1 - y;
	if (shape == 9) rotation = (rotation + 1) & 3, shape = 1;
	else if (shape == 10) rotation = (rotation + 3) & 3, shape = 1;
	else if (shape == 11) rotation = (rotation + 3) & 3, shape = 8;
	switch (shape << 2 | rotation) {
	case 1 << 2: return x <= y;
	case 1 << 2 | 1: return x <= b;
	case 1 << 2 | 2: return x >= y;
	case 1 << 2 | 3: return x >= b;
	case 2 << 2: return b >> 1 >= x;
	case 2 << 2 | 1: return y << 1 <= x;
	case 2 << 2 | 2: return y >> 1 >= r;
	case 2 << 2 | 3: return b << 1 <= r;
	case 3 << 2: return b >> 1 >= r;
	case 3 << 2 | 1: return b << 1 <= x;
	case 3 << 2 | 2: return y >> 1 >= x;
	case 3 << 2 | 3: return y << 1 <= r;
	case 4 << 2: return b >> 1 <= x;
	case 4 << 2 | 1: return y << 1 >= x;
	case 4 << 2 | 2: return y >> 1 <= r;
	case 4 << 2 | 3: return b << 1 >= r;
	case 5 << 2: return b >> 1 <= r;
	case 5 << 2 | 1: return b << 1 >= x;
	case 5 << 2 | 2: return y >> 1 <= x;
	case 5 << 2 | 3: return y << 1 >= r;
	case 6 << 2: return x <= w / 2;
	case 6 << 2 | 1: return y <= h / 2;
	case 6 << 2 | 2: return x >= w / 2;
	case 6 << 2 | 3: return y >= h / 2;
	case 7 << 2: return x <= y - h / 2;
	case 7 << 2 | 1: return x <= b - h / 2;
	case 7 << 2 | 2: return r <= b - h / 2;
	case 7 << 2 | 3: return r <= y - h / 2;
	case 8 << 2: return x >= y - h / 2;
	case 8 << 2 | 1: return x >= b - h / 2;
	case 8 << 2 | 2: return r >= b - h / 2;
	case 8 << 2 | 3: return r >= y - h / 2;
	default: return 0;
	}
}

static void shape(const Canvas* c, int x, int y, int w, int h, int data, uint16_t colour) {
	if (data >> 2 == 0 || w <= 1 || h <= 1) {
		box(c, x, y, w, h, colour);
		return;
	}
	for (int j = 0; j < h; j++) {
		if (y + j < 0 || y + j >= c->height) continue;
		for (int i = 0; i < w; i++)
			if (x + i >= 0 && x + i < c->width && covers(data >> 2, data & 3, i, j, w, h)) c->pixels[(y + j) * c->width + x + i] = colour;
	}
}

static void wall(const Canvas* c, int x, int y, int w, int h, int type) {
	const uint16_t white = 0xFFFF;
	uint16_t colour = to565(13421772);
	int right = x + w - 1, bottom = y + h - 1;
	if ((type >= 5 && type <= 8) || (type >= 13 && type <= 16) || (type >= 21 && type <= 24) || type == 27 || type == 28) {
		colour = to565(13369344); // a door
		type -= 4;
		if (type == 23 || type == 24) type += 2;
	}
	if (type == 1) box(c, x, y, 1, h, colour);
	else if (type == 2) box(c, x, y, w, 1, colour);
	else if (type == 3) box(c, right, y, 1, h, colour);
	else if (type == 4) box(c, x, bottom, w, 1, colour);
	else if (type >= 9 && type <= 12) {
		box(c, type == 9 || type == 12 ? x : right, y, 1, h, white);
		box(c, x, type < 11 ? y : bottom, w, 1, colour);
	} else if (type >= 17 && type <= 20) box(c, type == 17 || type == 20 ? x : right, type < 19 ? y : bottom, 1, 1, colour);
	else if (type == 25) for (int i = 0; i < h; i++) box(c, x + i, bottom - i, 1, 1, colour);
	else if (type == 26) for (int i = 0; i < h; i++) box(c, x + i, y + i, 1, 1, colour);
}

static void picture(const Canvas* c, const Sprite* s, int x, int y, int w, int h, uint32_t tint) {
	if (!s->pixels || w <= 0 || h <= 0 || x >= c->width || y >= c->height || x + w <= 0 || y + h <= 0) return;
	for (int j = y < 0 ? -y : 0; j < h && y + j < c->height; j++) {
		const uint32_t* row = s->pixels + j * s->innerHeight / h * s->innerWidth;
		for (int i = x < 0 ? -x : 0; i < w && x + i < c->width; i++) {
			uint32_t p = row[i * s->innerWidth / w];
			if (!(p >> 24)) continue;
			if (tint) p = (((p >> 16 & 255) * (tint >> 16 & 255) >> 8) << 16) | (((p >> 8 & 255) * (tint >> 8 & 255) >> 8) << 8) | ((p & 255) * (tint & 255) >> 8);
			c->pixels[(y + j) * c->width + x + i] = to565(p);
		}
	}
}

static void draw_scenes(WorldMap* map, const Canvas* c, const MapRegion* r, int left, int top, int zoom) {
	for (int i = 0; i < r->sceneCount; i++) {
		int tile = r->scenes[i].at, value = (int)r->scenes[i].value, id = (value & 0x3FFF) - 1, turns = value >> 14 & 3;
		if (id < 0 || id >= map->sceneCount || !map->scenes[id].have) continue;
		int tx = r->column * SIDE + (tile & 63), ty = (map->rows - 1 - r->row) * SIDE + (tile >> 6);
		int x = scaled(tx, zoom), y = scaled(ty, zoom), w = scaled(tx + 1, zoom) - x, h = scaled(ty + 1, zoom) - y;
		if (x - left > c->width + 64 || x - left < -128 || y - top > c->height + 128 || y - top < -64) continue;
		MapScene* s = &map->scenes[id];
		const Sprite* sprite = worldmap_scene_turned(s, turns);
		if (!sprite) continue;
		int wide = w * sprite->innerWidth / 4, high = h * sprite->innerHeight / 4;
		if (s->stretch) {
			int a = value >> 16 & 15, b = value >> 20 & 15;
			wide = w * (turns & 1 ? b : a);
			high = h * (turns & 1 ? a : b);
		}
		picture(c, sprite, x - left, y - top + h - high, wide, high, s->tint);
	}
}

int worldmap_icon_function(const MapIconKind* k, int (*varbit)(int id), const int32_t* varps) {
	if (k->count == 0) return k->function;
	int value = k->varbit >= 0 ? (varbit ? varbit(k->varbit) : 0) : k->varp >= 0 && varps ? varps[k->varp] : -1;
	if (value < 0 || value >= k->count - 1) value = k->count - 1;
	return k->functions[value];
}

static void circle(const Canvas* c, int x, int y, int radius, int alpha) {
	for (int j = -radius; j <= radius; j++) {
		if (y + j < 0 || y + j >= c->height) continue;
		for (int i = -radius; i <= radius; i++) {
			if (i * i + j * j > radius * radius || x + i < 0 || x + i >= c->width) continue;
			uint16_t* p = &c->pixels[(y + j) * c->width + x + i];
			int r = *p >> 11, g = *p >> 5 & 63, b = *p & 31;
			*p = (uint16_t)((r + (31 - r) * alpha / 256) << 11 | (g + (63 - g) * alpha / 256) << 5 | (b + (0 - b) * alpha / 256));
		}
	}
}

int worldmap_draw(WorldMap* map, uint16_t* pixels, int width, int height, int left, int top, int zoom, int most, int highlight, int glow, int (*varbit)(int id), const int32_t* varps) {
	Canvas c = {pixels, width, height};
	int leftOut = 0, high = map->rows * SIDE, wide = map->columns * SIDE;
	int firstX = tile_of(left < 0 ? 0 : left, zoom) - 1, lastX = tile_of(left + width, zoom) + 1, firstY = tile_of(top < 0 ? 0 : top, zoom) - 1, lastY = tile_of(top + height, zoom) + 1;
	uint16_t water = to565((uint32_t)map->overlays[map->types->water + 1]), other = to565(NOT_THERE);
	map->clock++;
	memset(pixels, 0, sizeof(uint16_t) * (size_t)(width * height));
	if (firstX < 0) firstX = 0;
	if (firstY < 0) firstY = 0;
	if (lastX > wide) lastX = wide;
	if (lastY > high) lastY = high;
	uint16_t over[257];
	for (int i = 0; i < 257; i++) over[i] = map->overlays[i] == -1 ? 0 : to565((uint32_t)map->overlays[i]);
	for (int by = firstY >> 6; by << 6 < lastY; by++) {
		for (int bx = firstX >> 6; bx << 6 < lastX; bx++) {
			int before = leftOut;
			const MapRegion* r = region_at(map, bx, map->rows - 1 - by, &most, &leftOut);
			int fromX = bx * SIDE > firstX ? bx * SIDE : firstX, toX = (bx + 1) * SIDE < lastX ? (bx + 1) * SIDE : lastX;
			int fromY = by * SIDE > firstY ? by * SIDE : firstY, toY = (by + 1) * SIDE < lastY ? (by + 1) * SIDE : lastY;
			if (leftOut > before) continue; // stays black until it is there
			for (int ty = fromY; ty < toY; ty++) {
				int y = scaled(ty, zoom), h = scaled(ty + 1, zoom) - y;
				y -= top;
				for (int tx = fromX; tx < toX; tx++) {
					int x = scaled(tx, zoom), w = scaled(tx + 1, zoom) - x;
					x -= left;
					if (!r) {
						box(&c, x, y, w, h, (tx & 4) == (ty & 4) ? water : other);
						continue;
					}
					int at = (ty & 63) << 6 | (tx & 63);
					int32_t one = map->overlays[r->over[at]], two = map->overlays[r->over2[at]];
					box(&c, x, y, w, h, r->ground[at]);
					if (one) shape(&c, x, y, w, h, r->overShape[at], over[r->over[at]]);
					if (two) shape(&c, x, y, w, h, r->over2Shape[at], two == -1 ? r->ground[at] : over[r->over2[at]]);
					if (r->walls[at]) wall(&c, x, y, w, h, r->walls[at]);
				}
			}
		}
	}
	// Then what stands on it, and the symbols over everything.
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < WORLDMAP_REGIONS_KEPT; i++) {
			const MapRegion* r = map->regions[i];
			if (!r || r->used != map->clock) continue;
			if (pass == 0) {
				draw_scenes(map, &c, r, left, top, zoom);
				continue;
			}
			for (int n = 0; n < r->iconCount; n++) {
				int tile = r->icons[n].at, kind = (int)r->icons[n].value;
				int function = kind < map->kindCount ? worldmap_icon_function(&map->kinds[kind], varbit, varps) : -1;
				if (function < 0 || function >= map->iconCount || !map->icons[function].pixels) continue;
				int x = scaled(r->column * SIDE + (tile & 63), zoom) - left, y = scaled((map->rows - 1 - r->row) * SIDE + (tile >> 6), zoom) - top;
				const Sprite* s = &map->icons[function];
				if (function == highlight) for (int radius = 15; radius >= 9; radius -= 2) circle(&c, x, y, radius, glow);
				picture(&c, s, x - 7 + s->xOffset, y - 7 + s->yOffset, s->innerWidth, s->innerHeight, 0);
			}
		}
	}
	return leftOut;
}
