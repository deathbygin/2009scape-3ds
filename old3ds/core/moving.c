#include "moving.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	MovingSet* out;
	const Scene* scene;
	const uint32_t* palette;
	int seq;
} Collector;

static void* copy_of(const void* from, size_t size) {
	void* to = malloc(size + 1);
	if (to) memcpy(to, from, size);
	return to;
}

void moving_free_model(MovingModel* m) {
	free(m->vx);
	free(m->vy);
	free(m->vz);
	free(m->cornerVertex);
	free(m->indices);
	free(m->colours);
	free(m->across);
	free(m->cornerBone);
	anim_free_bones(m->bones);
	memset(m, 0, sizeof(*m));
}

void moving_free(MovingSet* s) {
	for (int i = 0; i < s->modelCount; i++) moving_free_model(&s->models[i]);
	for (int i = 0; i < s->placeCount; i++) free(s->places[i].saved);
	free(s->models);
	free(s->places);
	memset(s, 0, sizeof(*s));
}

static void measure(MovingModel* m, const SceneEntity* e) {
	float reach = 0;
	for (int v = 0; v < m->vertexCount; v++) {
		float r = (float)e->vx[v] * e->vx[v] + (float)e->vz[v] * e->vz[v];
		if (r > reach) reach = r;
		if (-e->vy[v] > m->top) m->top = -e->vy[v];
		if (e->vy[v] > m->bottom) m->bottom = e->vy[v];
	}
	m->reach = (int)sqrtf(reach) + 1;
}

static int model_of(Collector* c, const SceneEntity* e, const LocDef* def, int seq, int x, int y, int z) {
	MovingSet* s = c->out;
	const SceneBase* b = e->base;
	int fitted = e->ownsY || e->ownsXZ;
	if (!fitted) for (int i = 0; i < s->modelCount; i++) if (s->models[i].from == b && !s->models[i].fitted && s->models[i].seq == seq) return i;
	if (s->modelCount == s->modelRoom) {
		int room = s->modelRoom ? s->modelRoom * 2 : 32;
		MovingModel* grown = realloc(s->models, sizeof(MovingModel) * (size_t)room);
		if (!grown) return -1;
		s->models = grown;
		s->modelRoom = room;
	}
	MovingModel m = {.posed = -1, .heard = -1, .def = def, .seq = seq, .shape = e->shape, .rotation = e->rotation, .fitted = fitted, .level = e->level, .xFine = x, .zFine = z, .base = y, .from = b};
	size_t corners = (size_t)b->triangleCount * 3, bytes = (size_t)b->vertexCount * 4;
	ModelSource types = {.types = c->scene->types};
	m.vertexCount = b->vertexCount;
	m.vx = copy_of(b->vx, bytes);
	m.vy = copy_of(b->vy, bytes);
	m.vz = copy_of(b->vz, bytes);
	m.cornerVertex = malloc(corners * 2 + 2);
	m.indices = malloc(corners * 2 + 2);
	m.colours = malloc(corners * 4 + 4);
	m.across = malloc(corners * 2 + 2);
	int labelled = 0;
	for (int i = 1; b->triangleBones && i < b->triangleCount && !labelled; i++) labelled = b->triangleBones[i] != b->triangleBones[0];
	if (labelled || (b->triangleBones && b->triangleBones[0])) m.cornerBone = malloc(corners + 1);
	int count = m.across && m.vx && m.vy && m.vz && m.cornerVertex && m.indices && m.colours ? mesh_index_model(&types, c->palette, b, m.cornerVertex, m.cornerBone, NULL, m.across, m.colours, m.indices, &m.indexCount, m.pieces, &m.pieceCount) : -1;
	m.bones = count > 0 ? anim_build_bones(b->vertexBones, b->vertexCount) : NULL;
	if (!m.bones) {
		moving_free_model(&m);
		return -1;
	}
	m.cornerCount = (uint32_t)count;
	void* smaller = realloc(m.cornerVertex, (size_t)count * 2);
	if (smaller) m.cornerVertex = smaller;
	smaller = realloc(m.colours, (size_t)count * 4);
	if (smaller) m.colours = smaller;
	smaller = realloc(m.across, (size_t)count * 2);
	if (smaller) m.across = smaller;
	smaller = m.cornerBone ? realloc(m.cornerBone, (size_t)count) : NULL;
	if (smaller) m.cornerBone = smaller;
	measure(&m, e);
	scene_unplace_pose(m.shape, m.rotation, m.vx, m.vz, m.vertexCount);
	s->models[s->modelCount] = m;
	return s->modelCount++;
}

static void add_part(Collector* c, MovingPlace* p, const SceneEntity* e, int x, int y, int z) {
	if (!e || e->kind != ENTITY_LIT || !e->base) return;
	int seq = c->seq != -1 ? c->seq : e->anim;
	if (seq == -1 || !e->base->vertexBones) return;
	const LocDef* def = scene_get_loc((Scene*)c->scene, e->base->key0);
	int model = def ? model_of(c, e, def, seq, x, y, z) : -1;
	if (model != -1) p->parts[p->partCount++] = (MovingPart){model, x, y, z};
}

// Both parts of a wall move or neither does, since they are hidden as one.
static void add_place(Collector* c, int id, int level, int x, int y, int layer, const SceneEntity* a, const int* placeA, const SceneEntity* b, const int* placeB) {
	MovingSet* s = c->out;
	MovingPlace p = {(uint16_t)id, (uint8_t)level, (uint8_t)x, (uint8_t)y, (uint8_t)layer, 0, -1, .dynamic = -1};
	add_part(c, &p, a, placeA[0], placeA[1], placeA[2]);
	if (b) add_part(c, &p, b, placeB[0], placeB[1], placeB[2]);
	if (p.partCount == 0 || (b && b->kind == ENTITY_LIT && p.partCount < 2)) return;
	if (s->placeCount == s->placeRoom) {
		int room = s->placeRoom ? s->placeRoom * 2 : 128;
		MovingPlace* grown = realloc(s->places, sizeof(MovingPlace) * (size_t)room);
		if (!grown) return;
		s->places = grown;
		s->placeRoom = room;
	}
	s->places[s->placeCount++] = p;
}

static int place_order(const void* a, const void* b) {
	const MovingPlace *p = a, *q = b;
	int kp = p->level << 16 | p->x << 8 | p->y, kq = q->level << 16 | q->x << 8 | q->y;
	return kp < kq ? -1 : kp > kq;
}

// Goes through the mesh's objects once, since there are thousands of them.
static void find_objects(MovingSet* s, const Mesh* mesh) {
	qsort(s->places, (size_t)s->placeCount, sizeof(MovingPlace), place_order);
	for (uint32_t i = 0; i < mesh->objectCount; i++) {
		const MeshObject* o = &mesh->objects[i];
		if (i > 0 && o[-1].more) continue; // the rest of the one before
		int key = o->level << 16 | o->x << 8 | o->y, low = 0, high = s->placeCount;
		while (low < high) {
			int mid = (low + high) / 2;
			const MovingPlace* p = &s->places[mid];
			if ((p->level << 16 | p->x << 8 | p->y) < key) low = mid + 1;
			else high = mid;
		}
		for (; low < s->placeCount; low++) {
			MovingPlace* p = &s->places[low];
			if ((p->level << 16 | p->x << 8 | p->y) != key) break;
			if (p->layer == o->layer && p->id == o->id && p->object == -1) {
				p->object = (int)i;
				break;
			}
		}
	}
}

void moving_collect(MovingSet* out, const Scene* s, const Mesh* mesh, const uint32_t* palette, int seq) {
	Collector c = {out, s, palette, seq};
	const SceneFew few = scene_tiles(s);
	for (int l = few.lowLevel; l < few.highLevel; l++)
		for (int x = few.lowX; x < few.highX; x++)
			for (int y = few.lowY; y < few.highY; y++) {
				const SceneTile* t = &s->tiles[l][x][y];
				if (t->wall) {
					int at[3] = {t->wall->xFine, t->wall->zFine, t->wall->yFine};
					add_place(&c, t->wall->locId, l, x, y, 0, t->wall->primary, at, t->wall->secondary, at);
				}
				if (t->decor) {
					const SceneDecor* d = t->decor;
					int at[3] = {d->xFine + d->xOffset, d->height, d->yFine + d->yOffset}, other[3] = {d->xFine, d->height, d->yFine};
					add_place(&c, d->locId, l, x, y, 1, d->primary, at, d->secondary, other);
				}
				if (t->ground) {
					int at[3] = {t->ground->xFine, t->ground->zFine, t->ground->yFine};
					add_place(&c, t->ground->locId, l, x, y, 3, t->ground->entity, at, NULL, NULL);
				}
				for (int i = 0; i < t->sceneryCount; i++) {
					const SceneScenery* e = t->scenery[i];
					if (e->xMin != x || e->yMin != y) continue;
					int at[3] = {e->xFine, e->zFine, e->yFine};
					add_place(&c, e->locId, l, x, y, 2, e->entity, at, NULL, NULL);
				}
			}
	if (mesh && mesh->objects) find_objects(out, mesh);
	for (int i = 0; i < out->modelCount; i++) out->models[i].from = NULL;
}

void moving_pose(const MovingModel* m, const AnimStep* step, const TerrainScene* t, int32_t* vx, int32_t* vy, int32_t* vz) {
	size_t bytes = (size_t)m->vertexCount * 4;
	memcpy(vx, m->vx, bytes);
	memcpy(vy, m->vy, bytes);
	memcpy(vz, m->vz, bytes);
	anim_apply_between(m->bones, vx, vy, vz, NULL, step);
	int fit = m->fitted && t;
	scene_place_pose(m->def, m->shape, m->rotation, vx, vy, vz, m->vertexCount, fit ? (int32_t (*)[105])t->heights[m->level] : NULL, fit && m->level < SCENE_LEVELS - 1 ? (int32_t (*)[105])t->heights[m->level + 1] : NULL, m->xFine, m->zFine, m->base);
}
