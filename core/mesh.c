#include "mesh.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_VERTICES 60000
#define MAX_INDICES 240000 // the most any chunk in the game needs is 211812
#define HASH_SIZE 131072
#define MAX_GROUND (64 * 6 * 3)
#define MAX_WASH 60000

// Textured triangles of one object, texture and part, as they came. They are put in order when the chunk is finished.
typedef struct {
	uint32_t start, count, object;
	uint32_t order : 20, texture : 12;
	uint8_t cell, part;
} Segment;

typedef struct {
	Mesh* mesh;
	const Scene* scene;
	const uint32_t* palette;
	uint8_t* vertices;
	uint16_t* indices;
	uint32_t* hash; // generation << 16 | vertex index
	uint32_t generation;
	uint32_t vertexCount, indexCount;
	MeshChunk* chunk;
	int sector, cell, decor, failed;
	int part; // which of the cell's parts is being added
	uint8_t* direct; // when set, triangles go straight here
	size_t directCount, directMax;
	uint32_t objectChunk, objectStart;
	// Textured triangles wait at the end of indices, growing down.
	uint32_t texturedCount;
	Segment* segments;
	uint32_t segmentCount, segmentRoom;
	uint32_t object, firstObject; // the object being added, 0 for the ground, otherwise one more than its place in the list
	// Without a mesh, one texture is added at a time.
	int only;
	int onGround; // set for the lowest ground
	uint32_t groundCount;
	uint16_t ground[MAX_GROUND];
	uint16_t* wash;
	uint32_t washCount;
	int above; // the level over the object being added, 0 for none
	int16_t (*bounds)[MESH_CELL_PARTS][6]; // of each part of each cell: lowest x, y and z, then highest. Lowest is over highest where there is nothing
	int washing, washX, washY; // set for what is under water, with the tile whose water it is
	MeshPiece* pieces;
	int pieceCount;
} Builder;

static int16_t clamp16(int v) {
	return (int16_t)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
}

static void end_part(Builder* b) {
	if (b->chunk) {
		b->chunk->groundEnds[b->cell] = (uint16_t)b->groundCount;
		b->chunk->washEnds[b->cell] = (uint16_t)b->washCount;
	}
	if (b->chunk && b->mesh->parts) b->mesh->parts[b->mesh->chunkCount - 1][b->cell][b->part] = (uint16_t)(b->chunk->cells[b->cell].count / 3);
}

static int by_texture(const void* a, const void* b) {
	const Segment *p = a, *q = b;
	if (p->texture != q->texture) return p->texture < q->texture ? -1 : 1;
	return p->order < q->order ? -1 : p->order > q->order; // cells and parts already come in order
}

static int by_object(const void* a, const void* b) {
	const Segment *p = a, *q = b;
	if (p->object != q->object) return p->object < q->object ? -1 : 1;
	return p->start < q->start ? -1 : p->start > q->start;
}

static int same_run(const Segment* p, const Segment* q) {
	return p->texture == q->texture && p->cell == q->cell && p->part == q->part;
}

// Gives each object of the chunk an entry for every stretch of textured triangles it has, after its own.
static void place_objects(Builder* b) {
	Mesh* m = b->mesh;
	if (!m->objects || b->segmentCount == 0) return;
	Segment* s = b->segments;
	qsort(s, b->segmentCount, sizeof(Segment), by_object);
	uint32_t kept = 0;
	for (uint32_t i = 0; i < b->segmentCount; i++) {
		if (s[i].object <= b->firstObject || s[i].object > m->objectCount) continue; // the ground, or cut off by the end of the chunk
		if (kept && s[kept - 1].object == s[i].object && s[kept - 1].start + s[kept - 1].count == s[i].start) s[kept - 1].count += s[i].count;
		else s[kept++] = s[i];
	}
	while (kept > MESH_MAX_OBJECTS - m->objectCount) kept--;
	uint32_t to = m->objectCount += kept;
	for (uint32_t i = to - kept; kept > 0 && i > b->firstObject; i--) { // from the last, moving each up to make room
		MeshObject o = m->objects[i - 1];
		int more = 0;
		for (; kept > 0 && s[kept - 1].object == i; kept--) {
			MeshObject* e = &m->objects[--to];
			*e = o;
			e->start = s[kept - 1].start;
			e->count = s[kept - 1].count;
			e->more = more & 1;
			more = 1;
		}
		o.more = more & 1;
		m->objects[--to] = o;
	}
}

static void fill_boxes(const Builder* b, MeshBoxes* to) {
	for (int k = 0; k < 3; k++) {
		int low = 32767, high = -32768;
		for (int i = 0; i < 16 * MESH_CELL_PARTS; i++) {
			const int16_t* p = b->bounds[i / MESH_CELL_PARTS][i % MESH_CELL_PARTS];
			if (p[k] < low) low = p[k];
			if (p[k + 3] > high) high = p[k + 3];
		}
		int middle = (low + high) >> 1, shift = 0;
		while (high - middle > 127 << shift || middle - low > 127 << shift) shift++;
		to->middle[k] = (int16_t)middle;
		to->shift[k] = (int16_t)shift;
	}
	MeshBox* box = to->boxes;
	for (int cell = 0; cell < 16; cell++)
		for (int p = 0; p < MESH_CELL_PARTS; p++) {
			if (!(to->used[cell] >> p & 1)) continue;
			for (int k = 0; k < 3; k++) {
				box->low[k] = (int8_t)((b->bounds[cell][p][k] - to->middle[k]) >> to->shift[k]);
				box->high[k] = (int8_t)-((to->middle[k] - b->bounds[cell][p][k + 3]) >> to->shift[k]);
			}
			box++;
		}
}

static int finish_chunk(Builder* b) {
	Mesh* m = b->mesh;
	MeshChunk* c = b->chunk;
	if (!c) return 0;
	end_part(b);
	for (int cell = 1; cell < 16; cell++) { // cells with nothing in them end where the one before did
		if (c->groundEnds[cell] < c->groundEnds[cell - 1]) c->groundEnds[cell] = c->groundEnds[cell - 1];
		if (c->washEnds[cell] < c->washEnds[cell - 1]) c->washEnds[cell] = c->washEnds[cell - 1];
	}
	if (m->parts) // parts with nothing in them end where the one before did
		for (int cell = 0; cell < 16; cell++) {
			uint16_t* p = m->parts[m->chunkCount - 1][cell];
			for (int i = 1; i < MESH_CELL_PARTS; i++) if (p[i] < p[i - 1]) p[i] = p[i - 1];
		}
	b->chunk = NULL;
	if (b->vertexCount == 0) {
		m->chunkCount--;
		return 0;
	}
	Segment* seg = b->segments;
	qsort(seg, b->segmentCount, sizeof(Segment), by_texture);
	uint32_t runs = 0;
	for (uint32_t i = 0; i < b->segmentCount; i++) runs += i == 0 || !same_run(&seg[i], &seg[i - 1]);
	size_t vertexBytes = (size_t)b->vertexCount * MESH_VERTEX_SIZE, total = b->indexCount + b->texturedCount;
	size_t a = (vertexBytes + 15) & ~(size_t)15;
	size_t i = (total * 2 + 15) & ~(size_t)15, r = (runs * sizeof(MeshRun) + 15) & ~(size_t)15;
	size_t g = ((b->groundCount + b->washCount) * 2 + 15) & ~(size_t)15;
	uint32_t boxed[16] = {0};
	size_t boxes = 0;
	for (int cell = 0; cell < 16; cell++)
		for (int p = 0; p < MESH_CELL_PARTS; p++) {
			if (b->bounds[cell][p][0] > b->bounds[cell][p][3]) continue;
			boxed[cell] |= 1u << p;
			boxes++;
		}
	size_t x = (sizeof(MeshBoxes) + boxes * sizeof(MeshBox) + 15) & ~(size_t)15;
	if (m->poolUsed + a + i + r + x + g > m->poolSize) return -1;
	c->vertices = m->pool + m->poolUsed;
	memcpy(c->vertices, b->vertices, vertexBytes);
	m->poolUsed += a;
	c->indices = (uint16_t*)(m->pool + m->poolUsed);
	memcpy(c->indices, b->indices, (size_t)b->indexCount * 2);
	m->poolUsed += i;
	c->runs = (MeshRun*)(m->pool + m->poolUsed);
	m->poolUsed += r;
	c->boxes = (MeshBoxes*)(m->pool + m->poolUsed);
	memcpy(c->boxes->used, boxed, sizeof(boxed));
	fill_boxes(b, c->boxes);
	m->poolUsed += x;
	c->ground = (uint16_t*)(m->pool + m->poolUsed);
	c->groundCount = b->groundCount;
	memcpy(c->ground, b->ground, (size_t)b->groundCount * 2);
	c->wash = c->ground + b->groundCount;
	c->washCount = b->washCount;
	memcpy(c->wash, b->wash, (size_t)b->washCount * 2);
	m->poolUsed += g;
	uint32_t at = b->indexCount;
	for (uint32_t k = 0; k < b->segmentCount; k++) {
		if (k == 0 || !same_run(&seg[k], &seg[k - 1])) c->runs[c->runCount++] = (MeshRun){.start = at, .cell = seg[k].cell, .part = seg[k].part, .count = 0, .texture = seg[k].texture};
		memcpy(c->indices + at, b->indices + MAX_INDICES - seg[k].start - seg[k].count, (size_t)seg[k].count * 2);
		seg[k].start = at;
		at += seg[k].count;
		c->runs[c->runCount - 1].count += seg[k].count;
	}
	c->vertexCount = b->vertexCount;
	c->indexCount = (uint32_t)total;
	m->vertices += b->vertexCount;
	place_objects(b);
	return 0;
}

static int start_chunk(Builder* b) {
	Mesh* m = b->mesh;
	if (m->chunkCount >= MESH_MAX_CHUNKS) return -1;
	MeshChunk* c = &m->chunks[m->chunkCount++];
	memset(c, 0, sizeof(*c));
	c->sector = (uint32_t)b->sector;
	if (m->parts) memset(m->parts[m->chunkCount - 1], 0, sizeof(MeshParts));
	b->chunk = c;
	b->vertexCount = 0;
	b->indexCount = 0;
	b->texturedCount = 0;
	b->segmentCount = 0;
	b->groundCount = 0;
	b->washCount = 0;
	b->firstObject = m->objectCount;
	for (int cell = 0; cell < 16; cell++) for (int p = 0; p < MESH_CELL_PARTS; p++) for (int k = 0; k < 6; k++) b->bounds[cell][p][k] = k < 3 ? 32767 : -32768;
	if (b->object) b->object = m->objectCount + 1;
	b->generation++;
	if (b->generation == 0xFFFF) {
		memset(b->hash, 0, sizeof(uint32_t) * HASH_SIZE);
		b->generation = 1;
	}
	return 0;
}

static void open_cell(Builder* b) {
	MeshCell* c = &b->chunk->cells[b->cell];
	if (c->used) return;
	c->used = 1;
	c->start = b->indexCount;
	c->minX = c->minY = c->minZ = 32767;
	c->maxX = c->maxY = c->maxZ = -32768;
}

// One corner as it goes to the GPU. For a textured one, rgb is only the light.
typedef struct {
	int x, y, z;
	uint32_t rgb;
	float u, v;
	int deep; // how far under water, for what is
} Corner;

static void write_vertex(uint8_t* v, const Corner* c, int texture, int alpha) {
	int16_t p[4] = {clamp16(c->x), clamp16(c->y), clamp16(c->z), 0};
	if (texture >= 0) {
		p[3] = (int16_t)(clamp16((int)lrintf(c->u * MESH_TEXTURE_UNIT)) | 1);
		int down = clamp16((int)lrintf(c->v * MESH_TEXTURE_UNIT)) + MESH_TEXTURE_MIDDLE;
		int light = (int)(c->rgb & 0xFFFF) * MESH_LIGHT;
		v[8] = (uint8_t)(light > 255 ? 255 : light);
		v[9] = (uint8_t)down;
		v[10] = (uint8_t)(down >> 8);
	} else {
		v[8] = (uint8_t)(c->rgb >> 16);
		v[9] = (uint8_t)(c->rgb >> 8);
		v[10] = (uint8_t)c->rgb;
	}
	v[11] = (uint8_t)alpha;
	memcpy(v, p, 8);
}

static int add_vertex(Builder* b, const uint8_t* v) {
	uint32_t w[3];
	memcpy(w, v, MESH_VERTEX_SIZE);
	uint32_t h = (w[0] * 73856093u) ^ (w[1] * 83492791u) ^ (w[2] * 2654435761u);
	h ^= h >> 15;
	for (uint32_t slot = h & (HASH_SIZE - 1);; slot = (slot + 1) & (HASH_SIZE - 1)) {
		uint32_t e = b->hash[slot];
		if (e >> 16 != b->generation) {
			uint32_t index = b->vertexCount++;
			memcpy(b->vertices + (size_t)index * MESH_VERTEX_SIZE, v, MESH_VERTEX_SIZE);
			b->hash[slot] = b->generation << 16 | index;
			return (int)index;
		}
		uint32_t index = e & 0xFFFF;
		if (memcmp(b->vertices + (size_t)index * MESH_VERTEX_SIZE, v, MESH_VERTEX_SIZE) == 0) return (int)index;
	}
}

// Textures repeat, so one that starts far from nought is brought back to where its numbers fit.
static void settle(Corner* c) {
	for (int k = 0; k < 2; k++) {
		float* t[3];
		for (int i = 0; i < 3; i++) t[i] = k ? &c[i].v : &c[i].u;
		float low = fminf(*t[0], fminf(*t[1], *t[2])), high = fmaxf(*t[0], fmaxf(*t[1], *t[2]));
		if (low > -30.0f && high < 30.0f) continue;
		float whole = floorf((low + high) / 2.0f);
		for (int i = 0; i < 3; i++) *t[i] -= whole;
	}
}

// Whether a triangle with this texture is wanted now, when there is no mesh. Remembers each texture it meets.
static int wanted(Builder* b, int texture) {
	if (b->only == texture) return 1;
	if (b->only != -1) return 0;
	for (int i = 0; i < b->pieceCount; i++) if (b->pieces[i].texture == texture) return 0;
	if (b->pieceCount < MESH_PIECES) b->pieces[b->pieceCount++].texture = texture;
	return 0;
}

static int known_piece(const Builder* b, int texture) {
	for (int i = 0; i < b->pieceCount; i++) if (b->pieces[i].texture == texture) return 1;
	return 0;
}

static int add_segment(Builder* b, int texture) {
	Segment* last = b->segmentCount ? &b->segments[b->segmentCount - 1] : NULL;
	if (last && last->texture == (uint32_t)texture && last->cell == b->cell && last->part == b->part && last->object == b->object) {
		last->count += 3;
		return 0;
	}
	if (b->segmentCount == b->segmentRoom) {
		uint32_t room = b->segmentRoom ? b->segmentRoom * 2 : 1024;
		Segment* grown = realloc(b->segments, sizeof(Segment) * room);
		if (!grown) return -1;
		b->segments = grown;
		b->segmentRoom = room;
	}
	b->segments[b->segmentCount] = (Segment){b->texturedCount, 3, b->object, b->segmentCount, (uint32_t)texture, (uint8_t)b->cell, (uint8_t)b->part};
	b->segmentCount++;
	return 0;
}

static void add_triangle(Builder* b, Corner* c, int texture, int alpha) {
	if (b->failed) return;
	uint8_t v[3][MESH_VERTEX_SIZE];
	if (texture >= 0) settle(c);
	for (int k = 0; k < 3; k++) write_vertex(v[k], &c[k], texture, alpha);
	if (b->direct) {
		if (b->directCount + 3 > b->directMax) return;
		memcpy(b->direct + b->directCount * MESH_VERTEX_SIZE, v, sizeof(v));
		b->directCount += 3;
		return;
	}
	// A triangle with no area can never draw.
	long ux = c[1].x - c[0].x, uy = c[1].y - c[0].y, uz = c[1].z - c[0].z, vx = c[2].x - c[0].x, vy = c[2].y - c[0].y, vz = c[2].z - c[0].z;
	if (uy * vz - uz * vy == 0 && uz * vx - ux * vz == 0 && ux * vy - uy * vx == 0) return;
	if (b->vertexCount + 6 > MAX_VERTICES || b->washCount + 3 > MAX_WASH || b->indexCount + b->texturedCount + 3 > MAX_INDICES) {
		if (finish_chunk(b) != 0 || start_chunk(b) != 0) {
			b->failed = 1;
			return;
		}
	}
	open_cell(b);
	MeshCell* m = &b->chunk->cells[b->cell];
	int16_t* bounds = b->bounds[b->cell][b->part];
	uint16_t index[3];
	for (int k = 0; k < 3; k++) {
		int16_t p[3];
		memcpy(p, v[k], 6);
		for (int i = 0; i < 3; i++) {
			if (p[i] < bounds[i]) bounds[i] = p[i];
			if (p[i] > bounds[i + 3]) bounds[i + 3] = p[i];
		}
		if (p[0] < m->minX) m->minX = p[0];
		if (p[0] > m->maxX) m->maxX = p[0];
		if (p[1] < m->minY) m->minY = p[1];
		if (p[1] > m->maxY) m->maxY = p[1];
		if (p[2] < m->minZ) m->minZ = p[2];
		if (p[2] > m->maxZ) m->maxZ = p[2];
		index[k] = (uint16_t)add_vertex(b, v[k]);
	}
	b->mesh->triangles++;
	if (b->washing) {
		for (int k = 0; k < 3; k++) {
			uint32_t wash = terrain_water_wash(&b->scene->terrain, b->scene->types, b->washX, b->washY, c[k].deep);
			Corner corner = {c[k].x, c[k].y, c[k].z, wash, 0, 0, 0};
			uint8_t w[MESH_VERTEX_SIZE];
			write_vertex(w, &corner, -1, (int)(wash >> 24));
			b->wash[b->washCount++] = (uint16_t)add_vertex(b, w);
		}
	}
	if (b->onGround && b->groundCount + 3 <= MAX_GROUND) {
		memcpy(b->ground + b->groundCount, index, 6);
		b->groundCount += 3;
	}
	if (texture >= 0) {
		if (add_segment(b, texture) != 0) {
			b->failed = 1;
			return;
		}
		b->texturedCount += 3;
		memcpy(b->indices + MAX_INDICES - b->texturedCount, index, 6);
		return;
	}
	memcpy(b->indices + b->indexCount, index, 6);
	b->indexCount += 3;
	m->count += 3;
	if (!b->decor) m->mainCount += 3;
}

static uint32_t pal(const Builder* b, int hsl) {
	return b->palette[hsl & 0xFFFF];
}

static int multiply(int average, int lightness) {
	int v = lightness * (average & 0x7F) >> 7;
	v = v < 2 ? 2 : v > 126 ? 126 : v;
	return (average & 0xFF80) + v;
}

// How a triangle lies on its texture: the whole of it goes from p towards m and from p towards n.
static void lay_texture(Corner* c, const float* p, const float* m, const float* n) {
	float a[3], d[3];
	for (int i = 0; i < 3; i++) {
		a[i] = m[i] - p[i];
		d[i] = n[i] - p[i];
	}
	float aa = a[0] * a[0] + a[1] * a[1] + a[2] * a[2], dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], ad = a[0] * d[0] + a[1] * d[1] + a[2] * d[2];
	float whole = aa * dd - ad * ad;
	for (int k = 0; k < 3; k++) {
		if (!(whole > aa * dd * 1e-6f)) { // no plane to lie on
			c[k].u = k == 1;
			c[k].v = k == 2;
			continue;
		}
		float x = (float)c[k].x - p[0], y = (float)c[k].y - p[1], z = (float)c[k].z - p[2];
		float ta = x * a[0] + y * a[1] + z * a[2], td = x * d[0] + y * d[1] + z * d[2];
		c[k].u = (ta * dd - td * ad) / whole;
		c[k].v = (td * aa - ta * ad) / whole;
	}
}

static void lay_face(const SceneBase* m, int i, const int32_t* vx, const int32_t* vy, const int32_t* vz, Corner* c) {
	int face = m->textureIndex && m->textureIndex[i] != -1 ? m->textureIndex[i] & 0xFF : -1;
	if (face < 0 || face >= m->texturedCount || !m->faceP) {
		for (int k = 0; k < 3; k++) {
			c[k].u = k == 1;
			c[k].v = k == 2;
		}
		return;
	}
	const int at[3] = {(uint16_t)m->faceP[face], (uint16_t)m->faceM[face], (uint16_t)m->faceN[face]}, own[3] = {m->ta[i], m->tb[i], m->tc[i]};
	float f[3][3];
	int32_t from[3] = {vx[own[0]] - c[0].x, vy[own[0]] - c[0].y, vz[own[0]] - c[0].z}; // the corners may have been moved to their place
	for (int k = 0; k < 3; k++) {
		int v = at[k] < m->vertexCount ? at[k] : own[k];
		f[k][0] = (float)(vx[v] - from[0]);
		f[k][1] = (float)(vy[v] - from[1]);
		f[k][2] = (float)(vz[v] - from[2]);
	}
	lay_texture(c, f[0], f[1], f[2]);
}

static uint32_t average_color(const Builder* b, const TerrainTypes* types, int texture, int light) {
	return pal(b, multiply(types->textureAverage[texture], light));
}

// At the shore the bottom is as high as the land over it, and the two would show through each other.
#define SEABED_UNDER 4

static void add_seabed(Builder* b, int x, int y) {
	const TerrainScene* t = &b->scene->terrain;
	if (!terrain_seabed_shows(t, x, y)) return;
	const int nothing = !t->seabed->underlay[x][y] || t->seabed->open[x][y];
	Corner c[4]; // round from the south-west
	for (int k = 0; k < 4; k++) {
		int cx = x + (k == 1 || k == 2), cy = y + (k >= 2);
		c[k] = (Corner){cx * 128, t->heights[0][cx][cy] + t->seabed->depth[cx][cy] * 8 + SEABED_UNDER, cy * 128, terrain_seabed_colour(t, b->palette, x, y, cx, cy), 0, 0, nothing ? 32767 : t->seabed->depth[cx][cy] * 8};
	}
	b->washing = 1;
	b->washX = x;
	b->washY = y;
	add_triangle(b, (Corner[3]){c[2], c[3], c[1]}, -1, 255);
	add_triangle(b, (Corner[3]){c[0], c[1], c[3]}, -1, 255);
	b->washing = 0;
}

// Water at the foot of the map is told apart from the same texture elsewhere.
static int ground_texture(const Builder* b, int level, int texture) {
	const TerrainTypes* types = b->scene->types;
	return level == 0 && texture >= 0 && (uint32_t)texture < types->textureCount && types->textureWater[texture] ? texture + MESH_WATER : texture;
}

static void add_terrain(Builder* b, int level, int x, int y) {
	const TerrainScene* t = &b->scene->terrain;
	if (level == 0) add_seabed(b, x, y);
	b->onGround = level == 0;
	int plain = t->plainIndex[level][x][y], shaped = t->shapedIndex[level][x][y];
	if (plain >= 0) {
		const PlainTile* p = &t->plain[plain];
		const int tex = ground_texture(b, level, p->texture), corners[4] = {p->colorSW, p->colorSE, p->colorNE, p->colorNW};
		Corner c[4]; // round from the south-west
		for (int k = 0; k < 4; k++) {
			int east = k == 1 || k == 2, north = k >= 2;
			c[k] = (Corner){(x + east) * 128, t->heights[level][x + east][y + north], (y + north) * 128, tex < 0 ? pal(b, corners[k]) : (uint32_t)corners[k], (float)east, (float)north};
		}
		if (p->colorNE != TILE_NO_COLOR) {
			Corner half[3] = {c[2], c[3], c[1]};
			if (!p->flat) // on a slope, this half has the texture from its own corner
				for (int k = 0; k < 3; k++) {
					half[k].u = k == 1;
					half[k].v = k == 2;
				}
			add_triangle(b, half, tex, 255);
		}
		if (p->colorSW != TILE_NO_COLOR) add_triangle(b, (Corner[3]){c[0], c[1], c[3]}, tex, 255);
	}
	if (shaped >= 0) {
		const ShapedTile* s = &t->shaped[shaped];
		for (int i = 0; i < s->triangleCount; i++) {
			if (s->ca[i] == TILE_NO_COLOR) continue;
			const int at[3] = {s->ta[i], s->tb[i], s->tc[i]}, colors[3] = {s->ca[i], s->cb[i], s->cc[i]}, tex = ground_texture(b, level, s->tex[i]);
			Corner c[3];
			for (int k = 0; k < 3; k++) {
				int v = at[k];
				c[k] = (Corner){s->vx[v], s->vy[v], s->vz[v], tex < 0 ? pal(b, colors[k]) : (uint32_t)colors[k], k == 1, k == 2};
				if (!s->flat) continue;
				c[k].u = (float)(s->vx[v] - x * 128) / 128.0f;
				c[k].v = (float)(s->vz[v] - y * 128) / 128.0f;
			}
			add_triangle(b, c, tex, 255);
		}
	}
	b->onGround = 0;
}

// A wall ends as high as the floor over it, and its top would show through that floor. So it is put a little lower,
// which cannot be seen when that floor is left out. The sides stay as they are, so that nothing comes apart.
#define TOP_UNDER 4

static void sink_top(const Builder* b, Corner* c) {
	const TerrainScene* t = &b->scene->terrain;
	int x = (c[0].x + c[1].x + c[2].x) / 3, y = (c[0].z + c[1].z + c[2].z) / 3;
	if (x < 0 || y < 0 || (x >>= 7) >= SCENE_SIZE || (y >>= 7) >= SCENE_SIZE) return;
	if (t->plainIndex[b->above][x][y] < 0 && t->shapedIndex[b->above][x][y] < 0) return;
	const int32_t (*h)[105] = (const int32_t (*)[105])t->heights[b->above];
	for (int k = 0; k < 3; k++) {
		int inX = c[k].x - x * 128, inY = c[k].z - y * 128;
		inX = inX < 0 ? 0 : inX > 128 ? 128 : inX;
		inY = inY < 0 ? 0 : inY > 128 ? 128 : inY;
		int south = h[x][y] * (128 - inX) + h[x + 1][y] * inX, north = h[x][y + 1] * (128 - inX) + h[x + 1][y + 1] * inX;
		int off = c[k].y - (south * (128 - inY) + north * inY) / (128 * 128);
		if (off < -2 || off >= TOP_UNDER) return;
	}
	for (int k = 0; k < 3; k++) c[k].y += TOP_UNDER;
}

static void add_entity(Builder* b, const SceneEntity* e, int wx, int wy, int wz) {
	if (!e || e->kind != ENTITY_LIT) return; // a model left unlit is never drawn by the client
	const SceneBase* m = e->base;
	const TerrainTypes* types = b->scene->types;
	for (int i = 0; i < m->triangleCount; i++) {
		if (e->fc[i] == -2) continue;
		const int at[3] = {m->ta[i], m->tb[i], m->tc[i]}, flat = e->fc[i] == -1, light[3] = {e->fa[i], flat ? e->fa[i] : e->fb[i], flat ? e->fa[i] : e->fc[i]};
		int alpha = m->alpha ? 255 - (m->alpha[i] & 0xFF) : 255, texture = e->textures && e->textures[i] != -1 ? (uint16_t)e->textures[i] : -1;
		int drawn = texture;
		if (b->direct) {
			if (texture < 0 ? b->only != -1 : !wanted(b, texture)) {
				// One texture too many is not left out, but drawn plainly.
				if (texture < 0 || b->only != -1 || known_piece(b, texture)) continue;
				drawn = -1;
			}
		}
		Corner c[3];
		for (int k = 0; k < 3; k++) {
			uint32_t rgb = texture < 0 ? pal(b, light[k]) : drawn < 0 ? average_color(b, types, texture, light[k] & 0xFFFF) : (uint32_t)light[k] & 0xFFFF;
			c[k] = (Corner){e->vx[at[k]] + wx, e->vy[at[k]] + wy, e->vz[at[k]] + wz, rgb, 0, 0, e->vy[at[k]] + b->washing};
		}
		if (drawn >= 0) lay_face(m, i, e->vx, e->vy, e->vz, c);
		if (b->above) sink_top(b, c);
		add_triangle(b, c, drawn, alpha);
	}
}

static void begin_object(Builder* b) {
	b->objectChunk = b->mesh ? b->mesh->chunkCount : 0;
	b->objectStart = b->indexCount;
	b->object = b->mesh ? b->mesh->objectCount + 1 : 0;
}

static void end_object(Builder* b, int level, int x, int y, int layer, int id, int width, int length) {
	Mesh* m = b->mesh;
	uint32_t own = b->object;
	b->object = 0;
	if (!m || !m->objects || m->objectCount >= MESH_MAX_OBJECTS) return;
	// If the object crossed into a new chunk, only the part in that chunk can be hidden.
	if (m->chunkCount != b->objectChunk) b->objectStart = 0;
	MeshObject* o = &m->objects[m->objectCount];
	o->start = b->objectStart;
	o->count = b->indexCount - b->objectStart;
	if (o->count == 0 && !(b->segmentCount && b->segments[b->segmentCount - 1].object == own)) return;
	o->more = 0;
	const LocDef* d = scene_get_loc((Scene*)b->scene, id);
	const LocDef* shown = d ? scene_shown_loc((Scene*)b->scene, d) : NULL;
	o->casts = d && (shown ? shown : d)->castshadow;
	o->width = (uint32_t)(width > 31 ? 31 : width);
	o->length = (uint32_t)(length > 31 ? 31 : length);
	o->chunk = (uint16_t)(m->chunkCount - 1);
	o->level = (uint8_t)level;
	o->x = (uint8_t)x;
	o->y = (uint8_t)y;
	o->layer = (uint8_t)layer;
	o->id = (uint16_t)id;
	m->objectCount++;
}

static void add_tile_objects(Builder* b, int level, int x, int y) {
	const SceneTile* t = &b->scene->tiles[level][x][y];
	b->above = level + 1 < SCENE_LEVELS ? level + 1 : 0;
	if (t->wall) {
		begin_object(b);
		add_entity(b, t->wall->primary, t->wall->xFine, t->wall->zFine, t->wall->yFine);
		add_entity(b, t->wall->secondary, t->wall->xFine, t->wall->zFine, t->wall->yFine);
		end_object(b, level, x, y, 0, t->wall->locId, 1, 1);
	}
	if (t->decor) {
		const SceneDecor* d = t->decor;
		begin_object(b);
		add_entity(b, d->primary, d->xFine + d->xOffset, d->height, d->yFine + d->yOffset);
		add_entity(b, d->secondary, d->xFine, d->height, d->yFine);
		end_object(b, level, x, y, 1, d->locId, 1, 1);
	}
	for (int i = 0; i < t->sceneryCount; i++) {
		const SceneScenery* s = t->scenery[i];
		if (s->xMin != x || s->yMin != y) continue;
		begin_object(b);
		add_entity(b, s->entity, s->xFine, s->zFine, s->yFine);
		end_object(b, level, x, y, 2, s->locId, s->xMax - s->xMin + 1, s->yMax - s->yMin + 1);
	}
	b->above = 0;
}

// The objects on the bottom belong to the ground, so nothing hides them but what is over them.
static void add_sunk(Builder* b, int x, int y) {
	const TerrainScene* t = &b->scene->terrain;
	const SceneSunk* all = b->scene->sunk;
	if (!all || !t->seabed) return;
	for (int i = all->first[x][y]; i; i = all->objects[i - 1].next) {
		const SunkObject* o = &all->objects[i - 1];
		int atX = o->xFine >> 7, atY = o->yFine >> 7;
		if (!t->seabed->water[atX][atY]) atX = x, atY = y;
		if (!t->seabed->water[atX][atY]) continue; // under dry land
		b->washX = atX;
		b->washY = atY;
		b->washing = o->zFine - t->heights[0][atX][atY]; // how far under the surface it stands
		if (b->washing == 0) b->washing = 1;
		add_entity(b, o->entity, o->xFine, o->zFine, o->yFine);
		b->washing = 0;
	}
}

static void add_tile_main(Builder* b, int level, int x, int y) {
	if (level == 0) add_sunk(b, x, y);
	add_terrain(b, level, x, y);
	add_tile_objects(b, level, x, y);
}

size_t mesh_emit_tile(const Scene* scene, const uint32_t* palette, int level, int x, int y, uint8_t* out, size_t maxVertices, MeshPiece* pieces, int* pieceCount) {
	Builder b;
	memset(&b, 0, sizeof(b));
	b.scene = scene;
	b.palette = palette;
	b.direct = out;
	b.directMax = maxVertices;
	b.pieces = pieces;
	b.pieceCount = 1;
	pieces[0].texture = -1;
	const SceneGround* g = scene->tiles[level][x][y].ground;
	for (int i = 0; i < b.pieceCount; i++) { // the first round finds out which textures there are
		b.only = pieces[i].texture;
		pieces[i].start = (uint32_t)b.directCount;
		add_tile_objects(&b, level, x, y);
		if (g) add_entity(&b, g->entity, g->xFine, g->zFine, g->yFine);
		pieces[i].count = (uint32_t)b.directCount - pieces[i].start;
	}
	*pieceCount = b.pieceCount;
	return b.directCount;
}

int mesh_index_model(const ModelSource* scene, const uint32_t* palette, const SceneBase* m, uint16_t* cornerVertex, uint8_t* cornerBone, const uint8_t* labels, int16_t* cornerAcross, uint8_t* colours, uint16_t* indices, uint32_t* indexCount, MeshPiece* pieces, int* pieceCount) {
	Builder b;
	memset(&b, 0, sizeof(b));
	b.palette = palette;
	MeshPiece single;
	b.pieces = pieces ? pieces : &single;
	b.pieceCount = 1;
	b.pieces[0].texture = -1;
	int* head = malloc(sizeof(int) * (size_t)(m->vertexCount + 1));
	int* next = malloc(sizeof(int) * ((size_t)m->triangleCount * 3 + 1));
	if (!head || !next) {
		free(head);
		free(next);
		return -1;
	}
	memset(head, 0xFF, sizeof(int) * (size_t)(m->vertexCount + 1));
	int count = 0;
	uint32_t written = 0;
	for (int piece = 0; piece < b.pieceCount; piece++) {
		b.only = b.pieces[piece].texture;
		b.pieces[piece].start = written;
		for (int i = 0; i < m->triangleCount; i++) {
			if (m->fc[i] == -2) continue;
			int texture = m->litTextures && m->litTextures[i] != -1 ? (uint16_t)m->litTextures[i] : -1, drawn = pieces ? texture : -1;
			if (drawn < 0 ? b.only != -1 : !wanted(&b, texture)) {
				if (drawn < 0 || b.only != -1 || known_piece(&b, texture)) continue;
				drawn = -1;
			}
			const int at[3] = {m->ta[i], m->tb[i], m->tc[i]}, flat = m->fc[i] == -1, light[3] = {m->fa[i], flat ? m->fa[i] : m->fb[i], flat ? m->fa[i] : m->fc[i]};
			int bone = cornerBone && m->triangleBones ? labels ? labels[m->triangleBones[i] & 0xFF] : m->triangleBones[i] & 0xFF : 0, alpha = m->alpha ? 255 - (m->alpha[i] & 0xFF) : 255;
			Corner c[3];
			for (int k = 0; k < 3; k++) {
				uint32_t rgb = texture < 0 ? pal(&b, light[k]) : drawn < 0 ? average_color(&b, scene->types, texture, light[k] & 0xFFFF) : (uint32_t)light[k] & 0xFFFF;
				c[k] = (Corner){m->vx[at[k]], m->vy[at[k]], m->vz[at[k]], rgb, 0, 0};
			}
			if (drawn >= 0) {
				lay_face(m, i, m->vx, m->vy, m->vz, c);
				settle(c);
			}
			for (int k = 0; k < 3; k++) {
				uint8_t v[MESH_VERTEX_SIZE];
				int16_t across;
				write_vertex(v, &c[k], drawn, alpha);
				memcpy(&across, v + 6, 2);
				int n = head[at[k]];
				while (n != -1 && (memcmp(colours + n * 4, v + 8, 4) != 0 || (cornerAcross && cornerAcross[n] != across) || (cornerBone && cornerBone[n] != bone))) n = next[n];
				if (n == -1) {
					if (count > 65535) {
						free(head);
						free(next);
						return -1;
					}
					n = count++;
					memcpy(colours + n * 4, v + 8, 4);
					cornerVertex[n] = (uint16_t)at[k];
					if (cornerAcross) cornerAcross[n] = across;
					if (cornerBone) cornerBone[n] = (uint8_t)bone;
					next[n] = head[at[k]];
					head[at[k]] = n;
				}
				indices[written++] = (uint16_t)n;
			}
		}
		b.pieces[piece].count = written - b.pieces[piece].start;
	}
	free(head);
	free(next);
	*indexCount = written;
	if (pieceCount) *pieceCount = b.pieceCount;
	return count;
}

void mesh_trim(Mesh* m, uint8_t* pool, int minX, int minY, int maxX, int maxY) {
	uint32_t kept = 0;
	size_t used = 0;
	for (uint32_t i = 0; i < m->chunkCount; i++) {
		MeshChunk c = m->chunks[i];
		int x = (int)(c.sector % MESH_SECTOR_GRID) * 8, y = (int)(c.sector / MESH_SECTOR_GRID) * 8;
		if (x + 8 <= minX || y + 8 <= minY || x > maxX || y > maxY) continue;
		// Chunks lie in the pool in order, each one's indices and runs right after its vertices, so they only ever move down.
		size_t indexAt = (size_t)((uint8_t*)c.indices - c.vertices), runAt = (size_t)((uint8_t*)c.runs - c.vertices), boxAt = (size_t)((uint8_t*)c.boxes - c.vertices), groundAt = (size_t)((uint8_t*)c.ground - c.vertices), size = groundAt + (((c.groundCount + c.washCount) * 2 + 15) & ~(size_t)15);
		memmove(pool + used, c.vertices, size);
		c.vertices = pool + used;
		c.indices = (uint16_t*)(c.vertices + indexAt);
		c.runs = (MeshRun*)(c.vertices + runAt);
		c.boxes = (MeshBoxes*)(c.vertices + boxAt);
		c.ground = (uint16_t*)(c.vertices + groundAt);
		c.wash = c.ground + c.groundCount;
		used += size;
		if (m->parts && kept != i) memmove(m->parts[kept], m->parts[i], sizeof(MeshParts));
		m->chunks[kept++] = c;
	}
	m->chunkCount = kept;
	m->pool = pool;
	m->poolUsed = used;
	m->objectCount = 0;
}

int mesh_build(Mesh* mesh, const Scene* scene, const uint32_t* palette, uint8_t* pool, size_t poolSize) {
	MeshObject* objects = mesh->objects;
	MeshParts* parts = mesh->parts;
	memset(mesh, 0, sizeof(*mesh));
	mesh->objects = objects ? objects : malloc(sizeof(MeshObject) * MESH_MAX_OBJECTS);
	mesh->parts = parts ? parts : malloc(sizeof(MeshParts) * MESH_MAX_CHUNKS);
	mesh->pool = pool;
	mesh->poolSize = poolSize;
	Builder b;
	memset(&b, 0, sizeof(b));
	b.mesh = mesh;
	b.scene = scene;
	b.palette = palette;
	b.vertices = malloc((size_t)(MAX_VERTICES + 3) * MESH_VERTEX_SIZE);
	b.indices = malloc(sizeof(uint16_t) * (MAX_INDICES + 3));
	b.hash = calloc(HASH_SIZE, sizeof(uint32_t));
	b.wash = malloc(sizeof(uint16_t) * MAX_WASH);
	b.bounds = malloc(sizeof(*b.bounds) * 16);
	int rc = -2;
	if (!b.vertices || !b.indices || !b.hash || !b.wash || !b.bounds) goto done;
	rc = -1;
	for (int sector = 0; sector < MESH_SECTOR_GRID * MESH_SECTOR_GRID; sector++) {
		b.sector = sector;
		if (scene->cancel && *scene->cancel) {
			rc = -3;
			goto done;
		}
		if (start_chunk(&b) != 0) goto done;
		int baseX = (sector % MESH_SECTOR_GRID) * 8, baseY = (sector / MESH_SECTOR_GRID) * 8;
		for (int cell = 0; cell < 16; cell++) {
			b.cell = cell;
			int cx = (cell & 1) | (cell >> 2 & 1) << 1, cy = (cell >> 1 & 1) | (cell >> 3 & 1) << 1;
			// Main geometry first, ground decor last, so decor can be left out by drawing less of the cell.
			for (int pass = 0; pass < 2; pass++) {
				b.decor = pass;
				for (int part = 0; part < SCENE_LEVELS * 4; part++) {
					int x = baseX + cx * 2 + (part >> 1 & 1), y = baseY + cy * 2 + (part & 1);
					if (x >= SCENE_SIZE || y >= SCENE_SIZE) continue;
					b.part = pass * SCENE_LEVELS * 4 + part;
					for (int level = 0; level < SCENE_LEVELS; level++) {
						if (mesh_floor(&scene->terrain, level, x, y) != part >> 2) continue;
						if (pass == 0) add_tile_main(&b, level, x, y);
						else if (scene->tiles[level][x][y].ground) {
							const SceneGround* g = scene->tiles[level][x][y].ground;
							begin_object(&b);
							add_entity(&b, g->entity, g->xFine, g->zFine, g->yFine);
							end_object(&b, level, x, y, 3, g->locId, 1, 1);
						}
					}
					end_part(&b);
				}
			}
			if (b.failed) goto done;
		}
		if (finish_chunk(&b) != 0) goto done;
	}
	rc = 0;
done:
	free(b.vertices);
	free(b.indices);
	free(b.hash);
	free(b.segments);
	free(b.wash);
	free(b.bounds);
	return rc;
}
