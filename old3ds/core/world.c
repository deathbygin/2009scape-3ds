#include "world.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int by_region(const void* a, const void* b) {
	return ((const RegionKey*)a)->region - ((const RegionKey*)b)->region;
}

// The key of the file for a region, or NULL. The server sends its own, so these are for looking at the world without one.
static const int32_t* file_key(const World* w, int region) {
	const RegionKey want = {.region = region}, *k = w->keyCount ? bsearch(&want, w->keys, (size_t)w->keyCount, sizeof(want), by_region) : NULL;
	return k ? k->key : NULL;
}

static void load_keys(World* w, const char* path) {
	FILE* f = fopen(path, "rb");
	if (!f) return;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	char* text = malloc((size_t)n + 1);
	if (!text) {
		fclose(f);
		return;
	}
	if (fread(text, 1, (size_t)n, f) != (size_t)n) n = 0;
	text[n] = 0;
	fclose(f);
	int room = 0;
	for (const char* p = text; (p = strstr(p, "\"regionId\"")); p++) room++;
	if (!(w->keys = malloc(sizeof(RegionKey) * (size_t)(room + 1)))) room = 0;
	for (char* p = strstr(text, "\"regionId\""); p; p = strstr(p + 1, "\"regionId\"")) {
		char* id = strchr(p + 10, '"');
		char* k = strstr(p, "\"keys\"");
		if (!id || !k || !(k = strchr(k + 6, '"'))) break;
		int region = atoi(id + 1);
		int32_t v[4];
		if (region >= 0 && region < 65536 && w->keyCount < room && sscanf(k + 1, "%ld,%ld,%ld,%ld", (long*)&v[0], (long*)&v[1], (long*)&v[2], (long*)&v[3]) == 4)
			w->keys[w->keyCount++] = (RegionKey){region, {v[0], v[1], v[2], v[3]}};
	}
	if (w->keyCount) qsort(w->keys, (size_t)w->keyCount, sizeof(RegionKey), by_region);
	free(text);
}

void (*world_step_hook)(void) = NULL;

int world_open(World* w, const char* cacheDir, const char* keysPath, double brightness) {
	memset(w, 0, sizeof(*w));
	int rc = js5_open(&w->cache, cacheDir);
	if (rc != 0) return rc;
	if (world_step_hook) world_step_hook();
	if ((rc = js5_load_index(&w->cache, 5)) != 0) return rc;
	if ((rc = terrain_load_types(&w->cache, &w->types)) != 0) return rc;
	load_keys(w, keysPath);
	terrain_build_palette(w->palette, brightness);
	return 0;
}

void world_close(World* w) {
	terrain_free_types(&w->types);
	free(w->keys);
	w->keys = NULL;
	w->keyCount = 0;
	js5_close(&w->cache);
}

static void place(void* context, const LocPlacement* p) {
	scene_add_loc(context, p);
}

static long now(WorldClock clock) {
	return clock ? clock() : 0;
}

int world_build(World* w, Scene* scene, int tileX, int tileY, WorldClock clock, WorldTiming* timing) {
	return world_build_zone(w, scene, tileX >> 3, tileY >> 3, NULL, 0, NULL, clock, timing);
}

// The client leaves a few regions around the tutorial and fishing areas empty.
int world_leaves_out(int zoneX, int zoneY) {
	return ((zoneX / 8 == 48 || zoneX / 8 == 49) && zoneY / 8 == 48) || (zoneX / 8 == 48 && zoneY / 8 == 148);
}

static int region_blacklisted(int zoneX, int zoneY, int rx, int ry) {
	return world_leaves_out(zoneX, zoneY) && (ry == 49 || ry == 149 || ry == 147 || rx == 50 || (rx == 49 && ry == 47));
}

// ---- scenes put together from pieces ----

#define MAX_SOURCES 32
#define LOC_BUCKETS (SCENE_LEVELS * 8 * 8)

typedef struct {
	int32_t id;
	uint8_t shape, orientation, x, y; // x and y within the piece
} SourceLoc;

typedef struct {
	int region;
	Js5Buffer map, sea;
	uint32_t *starts, *seaStarts;
	size_t groundEnd;
	SourceLoc* locs;                 // sorted by the piece they stand on, otherwise in the file's order
	uint32_t locStart[LOC_BUCKETS + 1];
} Source;

typedef struct {
	SourceLoc* out;
	uint32_t* next; // where each piece's next object goes, or NULL while counting
	uint32_t* counts;
} LocSorter;

// Placements arrive one tile off, because the reader leaves out the edge of a scene.
static void sort_loc(void* context, const LocPlacement* p) {
	LocSorter* s = context;
	int x = p->x - 1, y = p->y - 1, bucket = ((p->plane & 3) * 8 + (x >> 3)) * 8 + (y >> 3);
	if (!s->next) {
		s->counts[bucket]++;
		return;
	}
	s->out[s->next[bucket]++] = (SourceLoc){p->id, (uint8_t)p->shape, (uint8_t)p->orientation, (uint8_t)(x & 7), (uint8_t)(y & 7)};
}

static int source_read(World* w, Source* s, const int32_t* key) {
	char name[32];
	snprintf(name, sizeof(name), "m%d_%d", s->region >> 8, s->region & 255);
	int group = js5_find_group(&w->cache.index[5], name);
	if (group >= 0 && js5_read_group(&w->cache, 5, (uint32_t)group, NULL, &s->map) == 0) {
		s->starts = malloc(sizeof(uint32_t) * TERRAIN_STARTS);
		if (!s->starts) return -30;
		s->groundEnd = terrain_find_pieces(s->map.data, s->map.size, s->starts);
	} else {
		s->map.data = NULL;
	}
	snprintf(name, sizeof(name), "um%d_%d", s->region >> 8, s->region & 255);
	group = js5_find_group(&w->cache.index[5], name);
	if (group < 0 || js5_read_group(&w->cache, 5, (uint32_t)group, NULL, &s->sea) != 0) {
		s->sea.data = NULL;
	} else {
		s->seaStarts = malloc(sizeof(uint32_t) * TERRAIN_STARTS);
		if (!s->seaStarts) return -30;
		terrain_find_pieces(s->sea.data, s->sea.size, s->seaStarts);
	}
	snprintf(name, sizeof(name), "l%d_%d", s->region >> 8, s->region & 255);
	group = js5_find_group(&w->cache.index[5], name);
	Js5Buffer file;
	if (group < 0 || js5_read_group(&w->cache, 5, (uint32_t)group, key, &file) != 0) return 0;
	uint32_t counts[LOC_BUCKETS] = {0}, next[LOC_BUCKETS];
	LocSorter sorter = {NULL, NULL, counts};
	loc_read_placements(file.data, file.size, 1, 1, sort_loc, &sorter);
	for (int i = 0; i < LOC_BUCKETS; i++) {
		next[i] = s->locStart[i];
		s->locStart[i + 1] = s->locStart[i] + counts[i];
	}
	if (s->locStart[LOC_BUCKETS] > 0) {
		s->locs = malloc(sizeof(SourceLoc) * s->locStart[LOC_BUCKETS]);
		if (!s->locs) {
			free(file.data);
			return -30;
		}
		sorter.out = s->locs;
		sorter.next = next;
		loc_read_placements(file.data, file.size, 1, 1, sort_loc, &sorter);
	}
	free(file.data);
	return 0;
}

static void source_place(Scene* scene, const Source* s, int piece, int level, int localX, int localY) {
	int rotation = piece >> 1 & 3, bucket = ((piece >> 24 & 3) * 8 + (piece >> 14 & 7)) * 8 + (piece >> 3 & 7);
	for (uint32_t i = s->locStart[bucket]; i < s->locStart[bucket + 1]; i++) {
		const SourceLoc* l = &s->locs[i];
		const LocDef* def = scene_get_loc(scene, l->id);
		if (!def) continue;
		// Objects are placed by their south-west corner, which is another corner once turned.
		int width = l->orientation & 1 ? def->length : def->width, length = l->orientation & 1 ? def->width : def->length;
		int x = rotation == 0 ? l->x : rotation == 1 ? l->y : rotation == 2 ? 8 - l->x - width : 8 - l->y - length;
		int y = rotation == 0 ? l->y : rotation == 1 ? 8 - l->x - width : rotation == 2 ? 8 - l->y - length : l->x;
		LocPlacement p = {l->id, l->shape, (l->orientation + rotation) & 3, level, localX + x, localY + y};
		if (p.x > 0 && p.y > 0 && p.x < 103 && p.y < 103) scene_add_loc(scene, &p);
	}
}

// Fills in the ground and the objects. The order is the client's, because some of each depends on what came before.
int world_read_pieces(World* w, Scene* scene, const int32_t (*pieces)[WORLD_ZONES][WORLD_ZONES], const int32_t (*keys)[4], int keyCount, WorldClock clock, long* groundDone) {
	Source* sources = calloc(MAX_SOURCES, sizeof(Source));
	if (!sources) return -30;
	int count = 0, rc = 0;
	for (int level = 0; level < SCENE_LEVELS; level++)
		for (int x = 0; x < WORLD_ZONES; x++)
			for (int y = 0; y < WORLD_ZONES; y++) {
				int piece = pieces[level][x][y], known = 0;
				if (piece < 0) continue;
				int region = (piece >> 17 & 0x7F) << 8 | (piece >> 6 & 0xFF);
				for (int i = 0; i < count && !known; i++) known = sources[i].region == region;
				if (!known && count < MAX_SOURCES) sources[count++].region = region;
			}
	for (int i = 0; i < count && rc == 0 && !w->cancel; i++) {
		int region = sources[i].region;
		rc = source_read(w, &sources[i], keys && i < keyCount ? keys[i] : file_key(w, region));
	}
	for (int step = 0; step < 2 && rc == 0; step++) {
		for (int level = 0; level < SCENE_LEVELS; level++)
			for (int x = 0; x < WORLD_ZONES; x++)
				for (int y = 0; y < WORLD_ZONES && !w->cancel; y++) {
					int piece = pieces[level][x][y];
					const Source* s = NULL;
					for (int i = 0; i < count && piece >= 0 && !s; i++) if (sources[i].region == ((piece >> 17 & 0x7F) << 8 | (piece >> 6 & 0xFF))) s = &sources[i];
					if (step == 1) {
						if (s) source_place(scene, s, piece, level, x * 8, y * 8);
					} else if (s && s->map.data) {
						terrain_read_piece(&scene->terrain, s->map.data, s->map.size, s->starts, piece >> 24 & 3, piece >> 14 & 7, piece >> 3 & 7, level, x * 8, y * 8, piece >> 1 & 3);
						if (scene->terrain.lights) lights_read_piece(scene->terrain.lights, s->map.data, s->map.size, s->groundEnd, piece >> 24 & 3, piece >> 14 & 7, piece >> 3 & 7, level, x * 8, y * 8, piece >> 1 & 3, (const int32_t (*)[105][105])scene->terrain.heights);
						if (level == 0 && (piece >> 24 & 3) == 0 && s->sea.data && scene->terrain.seabed)
							terrain_read_seabed_piece(&scene->terrain, s->sea.data, s->sea.size, s->seaStarts, piece >> 14 & 7, piece >> 3 & 7, x * 8, y * 8, piece >> 1 & 3);
					} else {
						terrain_clear_piece(&scene->terrain, level, x * 8, y * 8);
					}
				}
		if (step == 0) *groundDone = now(clock);
	}
	for (int i = 0; i < count; i++) {
		free(sources[i].map.data);
		free(sources[i].sea.data);
		free(sources[i].seaStarts);
		free(sources[i].starts);
		free(sources[i].locs);
	}
	free(sources);
	return rc;
}

// ---- under water ----

typedef struct {
	Scene* scene;
	int32_t (*heights)[105];
	const int32_t (*pieces)[WORLD_ZONES][WORLD_ZONES];
	int region;
} SunkReader;

static void place_sunk(void* context, const LocPlacement* p) {
	const SunkReader* r = context;
	if (p->plane == 0) scene_add_sunk(r->scene, p, r->heights);
}

static void place_sunk_pieces(void* context, const LocPlacement* p) {
	const SunkReader* r = context;
	const LocDef* def = p->plane == 0 ? scene_get_loc(r->scene, p->id) : NULL;
	if (!def) return;
	int atX = p->x - 1, atY = p->y - 1, inX = atX & 7, inY = atY & 7; // one off, as above
	int width = p->orientation & 1 ? def->length : def->width, length = p->orientation & 1 ? def->width : def->length;
	for (int zx = 0; zx < WORLD_ZONES; zx++)
		for (int zy = 0; zy < WORLD_ZONES; zy++) {
			int piece = r->pieces[0][zx][zy], rotation = piece >> 1 & 3;
			if (piece < 0 || (piece >> 24 & 3) || ((piece >> 17 & 0x7F) << 8 | (piece >> 6 & 0xFF)) != r->region) continue;
			if ((piece >> 14 & 7) != atX >> 3 || (piece >> 3 & 7) != atY >> 3) continue;
			int x = rotation == 0 ? inX : rotation == 1 ? inY : rotation == 2 ? 8 - inX - width : 8 - inY - length;
			int y = rotation == 0 ? inY : rotation == 1 ? 8 - inX - width : rotation == 2 ? 8 - inY - length : inX;
			LocPlacement q = {p->id, p->shape, (p->orientation + rotation) & 3, 0, zx * 8 + x, zy * 8 + y};
			if (q.x > 0 && q.y > 0 && q.x < 103 && q.y < 103) scene_add_sunk(r->scene, &q, r->heights);
		}
}

// The rocks, plants and wrecks on the bottom. Without memory for them, the water is only emptier.
static void read_sunk(World* w, Scene* scene, int zoneX, int zoneY, const int32_t (*pieces)[WORLD_ZONES][WORLD_ZONES]) {
	const Seabed* bed = scene->terrain.seabed;
	int32_t (*heights)[105] = bed ? malloc(sizeof(int32_t) * 105 * 105) : NULL;
	if (!heights) return;
	for (int x = 0; x < 105; x++) for (int y = 0; y < 105; y++) heights[x][y] = scene->terrain.heights[0][x][y] + bed->depth[x][y] * 8;
	int regions[MAX_SOURCES], count = 0;
	if (pieces) {
		for (int x = 0; x < WORLD_ZONES; x++)
			for (int y = 0; y < WORLD_ZONES; y++) {
				int piece = pieces[0][x][y], region = (piece >> 17 & 0x7F) << 8 | (piece >> 6 & 0xFF), known = piece < 0;
				for (int i = 0; i < count && !known; i++) known = regions[i] == region;
				if (!known && count < MAX_SOURCES) regions[count++] = region;
			}
	} else {
		for (int rx = (zoneX - 6) / 8; rx <= (zoneX + 6) / 8; rx++)
			for (int ry = (zoneY - 6) / 8; ry <= (zoneY + 6) / 8; ry++)
				if (count < MAX_SOURCES && !region_blacklisted(zoneX, zoneY, rx, ry)) regions[count++] = rx << 8 | ry;
	}
	for (int i = 0; i < count && !w->cancel; i++) {
		char name[32];
		snprintf(name, sizeof(name), "ul%d_%d", regions[i] >> 8, regions[i] & 255);
		int group = js5_find_group(&w->cache.index[5], name);
		Js5Buffer file;
		if (group < 0 || js5_read_group(&w->cache, 5, (uint32_t)group, NULL, &file) != 0) continue;
		SunkReader r = {scene, heights, pieces, regions[i]};
		if (pieces) loc_read_placements(file.data, file.size, 1, 1, place_sunk_pieces, &r);
		else loc_read_placements(file.data, file.size, (regions[i] >> 8) * 64 - (zoneX - 6) * 8, (regions[i] & 255) * 64 - (zoneY - 6) * 8, place_sunk, &r);
		free(file.data);
	}
	free(heights);
}

static void build_regions(World* w, Scene* scene, int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, WorldClock clock, long* groundDone) {
	int originX = (zoneX - 6) * 8, originY = (zoneY - 6) * 8;
	int minRX = (zoneX - 6) / 8, maxRX = (zoneX + 6) / 8, minRY = (zoneY - 6) / 8, maxRY = (zoneY + 6) / 8;
	for (int rx = minRX; rx <= maxRX; rx++) {
		for (int ry = minRY; ry <= maxRY && !w->cancel; ry++) {
			char name[32];
			snprintf(name, sizeof(name), "m%d_%d", rx, ry);
			int group = region_blacklisted(zoneX, zoneY, rx, ry) ? -1 : js5_find_group(&w->cache.index[5], name);
			Js5Buffer map;
			if (group >= 0 && js5_read_group(&w->cache, 5, (uint32_t)group, NULL, &map) == 0) {
				terrain_read_region(&scene->terrain, map.data, map.size, rx * 64 - originX, ry * 64 - originY);
				free(map.data);
			} else if (zoneY < 800) {
				for (int level = 0; level < SCENE_LEVELS; level++) terrain_clear_region(&scene->terrain, level, rx * 64 - originX, ry * 64 - originY);
			}
			snprintf(name, sizeof(name), "um%d_%d", rx, ry);
			group = region_blacklisted(zoneX, zoneY, rx, ry) || !scene->terrain.seabed ? -1 : js5_find_group(&w->cache.index[5], name);
			if (group >= 0 && js5_read_group(&w->cache, 5, (uint32_t)group, NULL, &map) == 0) {
				terrain_read_seabed(&scene->terrain, map.data, map.size, rx * 64 - originX, ry * 64 - originY);
				free(map.data);
			}
		}
	}
	*groundDone = now(clock);
	int index = 0;
	for (int rx = minRX; rx <= maxRX; rx++) {
		for (int ry = minRY; ry <= maxRY && !w->cancel; ry++, index++) {
			int region = rx << 8 | ry;
			char name[32];
			snprintf(name, sizeof(name), "l%d_%d", rx, ry);
			int group = region_blacklisted(zoneX, zoneY, rx, ry) ? -1 : js5_find_group(&w->cache.index[5], name);
			const int32_t* key = keys && index < keyCount ? keys[index] : file_key(w, region);
			Js5Buffer file;
			if (group < 0 || js5_read_group(&w->cache, 5, (uint32_t)group, key, &file) != 0) continue;
			loc_read_placements(file.data, file.size, rx * 64 - originX, ry * 64 - originY, place, scene);
			free(file.data);
		}
	}
}

int world_build_more(World* w, Scene* scene, const PlacedList* placed, int zoneX, int zoneY, const int32_t (*pieces)[WORLD_ZONES][WORLD_ZONES], WorldClock clock, WorldTiming* timing) {
	long t0 = now(clock);
	scene->record = NULL;
	scene->window.on = scene->window.more = 1;
	terrain_drop_tiles(&scene->terrain);
	for (int i = 0; i < placed->count && !w->cancel; i++) {
		const PlacedLoc* l = &placed->locs[i];
		LocPlacement p = {l->id, l->shape, l->orientation, l->plane, l->x, l->y};
		scene_add_loc(scene, &p);
	}
	scene_drop_models(scene);
	long t1 = now(clock);
	scene->terrain.only = scene->window.rows;
	int rc = terrain_build(&scene->terrain, &w->types, w->palette, 0, 0, 1, 0);
	scene->terrain.only = NULL;
	if (rc != 0) return rc;
	long t2 = now(clock);
	scene_merge(scene);
	long t3 = now(clock);
	if (!w->cancel) read_sunk(w, scene, zoneX, zoneY, pieces);
	if (w->cancel) return WORLD_CANCELLED;
	scene_resolve_dynamic(scene);
	scene_find_floors(scene);
	scene_drop_sources(scene);
	if (timing) {
		timing->readMs = t1 - t0;
		timing->tilesMs = t2 - t1;
		timing->mergeMs = t3 - t2;
		timing->locsMs = now(clock) - t3;
	}
	return 0;
}

int world_build_zone(World* w, Scene* scene, int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, const int32_t (*pieces)[WORLD_ZONES][WORLD_ZONES], WorldClock clock, WorldTiming* timing) {
	long t0 = now(clock), t1 = t0;
	scene_init(scene, &w->cache, &w->types, (zoneX - 6) * 8, (zoneY - 6) * 8);
	scene->cancel = &w->cancel;
	scene->varps = w->varps;
	scene->window = w->window;
	scene->record = w->record;
	if (w->record) w->record->count = w->record->failed = 0;
	scene->noDecor = w->noDecor;
	scene->terrain.seabed = w->noSeabed ? NULL : calloc(1, sizeof(Seabed)); // without it water is only its surface
	scene->terrain.lights = malloc(sizeof(MapLights));
	if (scene->terrain.lights) lights_init(scene->terrain.lights);
	int rc = 0;
	if (pieces) rc = world_read_pieces(w, scene, pieces, keys, keyCount, clock, &t1);
	else build_regions(w, scene, zoneX, zoneY, keys, keyCount, clock, &t1);
	long t2 = now(clock);
	if (w->cancel) return WORLD_CANCELLED;
	if (rc != 0) return rc;
	scene_drop_models(scene); // the next steps need the memory more
	rc = terrain_build(&scene->terrain, &w->types, w->palette, 0, 0, 1, 0);
	terrain_build_seabed(&scene->terrain, &w->types);
	long t3 = now(clock);
	scene_merge(scene);
	read_sunk(w, scene, zoneX, zoneY, pieces);
	if (w->cancel) return WORLD_CANCELLED;
	scene_resolve_dynamic(scene);
	scene_find_floors(scene);
	scene_drop_sources(scene);
	long t4 = now(clock);
	if (timing) {
		timing->readMs = t1 - t0;
		timing->locsMs = t2 - t1;
		timing->tilesMs = t3 - t2;
		timing->mergeMs = t4 - t3;
		timing->objects = scene->entityCount;
	}
	return rc;
}
