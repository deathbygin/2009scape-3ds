#include "stream.h"

#include <stdlib.h>
#include <string.h>

void stream_window(SceneWindow* out, int sectorX, int sectorY) {
	memset(out, 0, sizeof(*out));
	out->on = 1;
	for (int y = sectorY - STREAM_REACH; y <= sectorY + STREAM_REACH; y++)
		for (int x = sectorX - STREAM_REACH; x <= sectorX + STREAM_REACH; x++)
			if (x >= 0 && y >= 0 && x < SCENE_SECTORS && y < SCENE_SECTORS) out->rows[y] |= (uint16_t)(1u << x);
}

int stream_count(const SceneWindow* w) {
	int count = 0;
	for (int y = 0; y < SCENE_SECTORS; y++) count += __builtin_popcount(w->rows[y]);
	return count;
}

void stream_nearest(SceneWindow* w, int sectorX, int sectorY, int most) {
	for (int count = stream_count(w); count > most; count--) {
		int far = -1, farX = 0, farY = 0;
		for (int y = 0; y < SCENE_SECTORS; y++)
			for (int x = 0; x < SCENE_SECTORS; x++) {
				int d = (x - sectorX) * (x - sectorX) + (y - sectorY) * (y - sectorY);
				if (window_has(w, x, y) && d > far) far = d, farX = x, farY = y;
			}
		w->rows[farY] &= (uint16_t)~(1u << farX);
	}
}

void stream_minus(SceneWindow* out, const SceneWindow* from, const SceneWindow* less) {
	SceneWindow made = {.on = 1};
	for (int y = 0; y < SCENE_SECTORS; y++) made.rows[y] = from->rows[y] & (uint16_t)~less->rows[y];
	*out = made;
}

static size_t chunk_size(const MeshChunk* c) {
	return (size_t)((uint8_t*)c->ground - c->vertices) + (((c->groundCount + c->washCount) * 2 + 15) & ~(size_t)15);
}

static void count_used(Mesh* m) {
	m->poolUsed = 0;
	m->vertices = m->triangles = 0;
	for (uint32_t i = 0; i < m->chunkCount; i++) {
		m->poolUsed += chunk_size(&m->chunks[i]);
		m->vertices += m->chunks[i].vertexCount;
		m->triangles += m->chunks[i].indexCount / 3;
	}
}

// Keeps the chunks for which there is a place in to, which are in order.
static void keep_chunks(Mesh* m, const int16_t* to, int32_t* map) {
	uint32_t objects = 0, chunks = 0;
	for (uint32_t i = 0; i < m->objectCount; i++) {
		MeshObject o = m->objects[i];
		int at = to[o.chunk];
		map[i] = at < 0 ? -1 : (int32_t)objects;
		if (at < 0) continue;
		o.chunk = (uint16_t)at;
		m->objects[objects++] = o;
	}
	for (uint32_t i = 0; i < m->chunkCount; i++) {
		if (to[i] < 0) continue;
		if (chunks != i) {
			m->chunks[chunks] = m->chunks[i];
			memcpy(m->parts[chunks], m->parts[i], sizeof(MeshParts));
		}
		chunks++;
	}
	m->chunkCount = chunks;
	m->objectCount = objects;
	count_used(m);
}

void stream_drop(Mesh* m, const SceneWindow* keep, int32_t* map) {
	int16_t to[MESH_MAX_CHUNKS];
	int kept = 0;
	for (uint32_t i = 0; i < m->chunkCount; i++) {
		uint32_t s = m->chunks[i].sector;
		to[i] = window_has(keep, (int)(s % MESH_SECTOR_GRID), (int)(s / MESH_SECTOR_GRID)) ? (int16_t)kept++ : -1;
	}
	keep_chunks(m, to, map);
}

uint32_t stream_spans(const Mesh* m, MeshSpan* spans) {
	uint32_t count = 0;
	for (uint32_t i = 0; i < m->chunkCount; i++) {
		MeshSpan s = {(size_t)(m->chunks[i].vertices - m->pool), chunk_size(&m->chunks[i])};
		uint32_t at = count++;
		for (; at > 0 && spans[at - 1].at > s.at; at--) spans[at] = spans[at - 1];
		spans[at] = s;
	}
	return count;
}

static void move_chunk(MeshChunk* c, uint8_t* to) {
	size_t indexAt = (size_t)((uint8_t*)c->indices - c->vertices), runAt = (size_t)((uint8_t*)c->runs - c->vertices), groundAt = (size_t)((uint8_t*)c->ground - c->vertices);
	memmove(to, c->vertices, chunk_size(c));
	c->vertices = to;
	c->indices = (uint16_t*)(to + indexAt);
	c->runs = (MeshRun*)(to + runAt);
	c->ground = (uint16_t*)(to + groundAt);
	c->wash = c->ground + c->groundCount;
}

void stream_pack(Mesh* m) {
	uint8_t* from = m->pool;
	size_t used = 0;
	for (uint32_t done = 0; done < m->chunkCount; done++) { // always the lowest that is left, so that they only move down
		MeshChunk* next = NULL;
		for (uint32_t i = 0; i < m->chunkCount; i++) if (m->chunks[i].vertices >= from && (!next || m->chunks[i].vertices < next->vertices)) next = &m->chunks[i];
		if (!next) break;
		from = next->vertices + 1;
		size_t size = chunk_size(next);
		if (next->vertices != m->pool + used) move_chunk(next, m->pool + used);
		used += size;
	}
}

void stream_shift(Mesh* m, int dx, int dy, int32_t* map) {
	int16_t to[MESH_MAX_CHUNKS];
	int kept = 0;
	for (uint32_t i = 0; i < m->chunkCount; i++) {
		int x = (int)(m->chunks[i].sector % MESH_SECTOR_GRID), y = (int)(m->chunks[i].sector / MESH_SECTOR_GRID);
		const int last = MESH_SECTOR_GRID - 1;
		int whole = x > 0 && y > 0 && x < last && y < last && x + dx > 0 && y + dy > 0 && x + dx < last && y + dy < last;
		to[i] = whole ? (int16_t)kept++ : -1;
	}
	keep_chunks(m, to, map);
	for (uint32_t i = 0; i < m->chunkCount; i++) {
		MeshChunk* c = &m->chunks[i];
		c->sector = (uint32_t)((int)c->sector + dy * MESH_SECTOR_GRID + dx);
		uint8_t* v = c->vertices;
		for (uint32_t k = 0; k < c->vertexCount; k++, v += MESH_VERTEX_SIZE) {
			int16_t* p = (int16_t*)(void*)v;
			p[0] = (int16_t)(p[0] + dx * 1024);
			p[2] = (int16_t)(p[2] + dy * 1024);
		}
		for (int k = 0; k < 16; k++) {
			MeshCell* w = &c->cells[k];
			if (!w->used) continue;
			w->minX = (int16_t)(w->minX + dx * 1024);
			w->maxX = (int16_t)(w->maxX + dx * 1024);
			w->minZ = (int16_t)(w->minZ + dy * 1024);
			w->maxZ = (int16_t)(w->maxZ + dy * 1024);
		}
	}
	for (uint32_t i = 0; i < m->objectCount; i++) {
		m->objects[i].x = (uint8_t)(m->objects[i].x + dx * 8);
		m->objects[i].y = (uint8_t)(m->objects[i].y + dy * 8);
	}
}

int stream_merge(Mesh* m, Mesh* add, int32_t* map, int32_t* addMap) {
	if (m->chunkCount + add->chunkCount > MESH_MAX_CHUNKS || m->objectCount + add->objectCount > MESH_MAX_OBJECTS) return -1;
	int16_t to[MESH_MAX_CHUNKS], addTo[MESH_MAX_CHUNKS];
	// From the last, so that each only moves up.
	int a = (int)m->chunkCount - 1, b = (int)add->chunkCount - 1;
	for (int at = a + b + 1; at >= 0; at--) {
		if (b >= 0 && (a < 0 || add->chunks[b].sector > m->chunks[a].sector)) {
			m->chunks[at] = add->chunks[b];
			memcpy(m->parts[at], add->parts[b], sizeof(MeshParts));
			addTo[b--] = (int16_t)at;
		} else {
			if (at != a) {
				m->chunks[at] = m->chunks[a];
				memcpy(m->parts[at], m->parts[a], sizeof(MeshParts));
			}
			to[a--] = (int16_t)at;
		}
	}
	a = (int)m->objectCount - 1;
	b = (int)add->objectCount - 1;
	for (int at = a + b + 1; at >= 0; at--) {
		MeshObject o;
		if (b >= 0 && (a < 0 || addTo[add->objects[b].chunk] > to[m->objects[a].chunk])) {
			o = add->objects[b];
			o.chunk = (uint16_t)addTo[o.chunk];
			addMap[b--] = at;
		} else {
			o = m->objects[a];
			o.chunk = (uint16_t)to[o.chunk];
			map[a--] = at;
		}
		m->objects[at] = o;
	}
	m->chunkCount += add->chunkCount;
	m->objectCount += add->objectCount;
	add->chunkCount = add->objectCount = 0;
	count_used(m);
	return 0;
}

static int inside(const SceneWindow* w, int x, int y) {
	return x >= 0 && y >= 0 && window_has(w, x >> 3, y >> 3);
}

int stream_picks_keep(PickObject* list, int count, const SceneWindow* keep) {
	int kept = 0;
	for (int i = 0; i < count; i++) if (list[i].dynamic || inside(keep, list[i].tileX, list[i].tileY)) list[kept++] = list[i];
	return kept;
}

int stream_picks_add(PickObject* list, int count, int max, const PickObject* from, int fromCount, const SceneWindow* made) {
	for (int i = 0; i < fromCount && count < max; i++) if (inside(made, from[i].tileX, from[i].tileY)) list[count++] = from[i];
	return count;
}

// Frees the models no place uses, and closes the gaps.
static void sweep_models(MovingSet* s, void (*release)(MovingModel*)) {
	int32_t* to = calloc((size_t)s->modelCount + 1, sizeof(int32_t));
	if (!to) return;
	for (int i = 0; i < s->placeCount; i++) for (int k = 0; k < s->places[i].partCount; k++) to[s->places[i].parts[k].model] = 1;
	int kept = 0;
	for (int i = 0; i < s->modelCount; i++) {
		if (!to[i]) {
			if (release) release(&s->models[i]);
			moving_free_model(&s->models[i]);
			continue;
		}
		if (kept != i) s->models[kept] = s->models[i];
		to[i] = kept++;
	}
	s->modelCount = kept;
	for (int i = 0; i < s->placeCount; i++) for (int k = 0; k < s->places[i].partCount; k++) s->places[i].parts[k].model = to[s->places[i].parts[k].model];
	free(to);
}

void stream_moving_keep(MovingSet* s, const SceneWindow* keep, const int32_t* map, void (*gone)(MovingPlace*), void (*release)(MovingModel*)) {
	int kept = 0;
	for (int i = 0; i < s->placeCount; i++) {
		MovingPlace p = s->places[i];
		int object = p.object >= 0 && map ? map[p.object] : p.object;
		if (!inside(keep, p.x, p.y) || (p.object >= 0 && object < 0)) {
			if (gone) gone(&p);
			free(p.saved);
			continue;
		}
		p.object = object;
		s->places[kept++] = p;
	}
	s->placeCount = kept;
	sweep_models(s, release);
}

void stream_moving_shift(MovingSet* s, int dx, int dy) {
	for (int i = 0; i < s->placeCount; i++) {
		MovingPlace* p = &s->places[i];
		p->x = (uint8_t)(p->x + dx * 8);
		p->y = (uint8_t)(p->y + dy * 8);
		for (int k = 0; k < p->partCount; k++) {
			p->parts[k].x += dx * 1024;
			p->parts[k].z += dy * 1024;
		}
	}
	for (int i = 0; i < s->modelCount; i++) {
		s->models[i].xFine += dx * 1024;
		s->models[i].zFine += dy * 1024;
	}
}

int stream_moving_add(MovingSet* s, MovingSet* from, const SceneWindow* made, const int32_t* addMap) {
	int kept = 0;
	for (int i = 0; i < from->placeCount; i++) { // those round the edge belong to sectors that were not made
		MovingPlace p = from->places[i];
		if (!inside(made, p.x, p.y)) continue;
		p.object = p.object >= 0 ? addMap[p.object] : -1;
		from->places[kept++] = p;
	}
	from->placeCount = kept;
	sweep_models(from, NULL);
	int models = s->modelCount + from->modelCount, places = s->placeCount + from->placeCount;
	if (models > s->modelRoom) {
		MovingModel* grown = realloc(s->models, sizeof(MovingModel) * (size_t)models);
		if (!grown) return -1;
		s->models = grown;
		s->modelRoom = models;
	}
	if (places > s->placeRoom) {
		MovingPlace* grown = realloc(s->places, sizeof(MovingPlace) * (size_t)places);
		if (!grown) return -1;
		s->places = grown;
		s->placeRoom = places;
	}
	for (int i = 0; i < from->placeCount; i++) {
		MovingPlace p = from->places[i];
		for (int k = 0; k < p.partCount; k++) p.parts[k].model += s->modelCount;
		s->places[s->placeCount++] = p;
	}
	if (from->modelCount) memcpy(s->models + s->modelCount, from->models, sizeof(MovingModel) * (size_t)from->modelCount);
	s->modelCount = models;
	free(from->models);
	free(from->places);
	memset(from, 0, sizeof(*from));
	return 0;
}
