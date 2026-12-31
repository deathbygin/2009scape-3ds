// The light of the world: its colour and strength in each part of a map, the fog and the sky, and the lamps. The map's
// colours already hold the usual daylight, so the shaders only have to make them darker, brighter or another colour.

#define LAMPS_AT_ONCE 16  // for one stretch of the map, which is as many as the shaders take
#define LAMPS_NEAR 32     // for one 8x8-tile square with all of its floors, a bit for each
#define LAMPS_ON_ONE 6    // for one person or thing
#define LAMPS_SEEN 160
#define AIR_FADE_CYCLES 262 // of the client, for one place's light to become the next one's

typedef struct {
	float r, g, b;
} Colour3;

typedef struct {
	Colour3 light, fog;
	float depth;
} Air;

typedef struct {
	float x, y, z, reach, fall;
	u32 floors; // which ones it lights, a bit for each
	Colour3 colour;
} ShownLamp;

static MapLights* worldLights = NULL;
static int uLoc_tint, uLoc_lampAt, uLoc_lampIn, uLoc_lampCount, uLoc_lit;
static ShownLamp shownLamps[LAMPS_SEEN];
static int shownLampCount = 0;
static u8 squareLamps[MAX_CHUNKS][LAMPS_NEAR + 1]; // how many, and which
static int lampsBound = 0; // in the shaders now
static int lampsSquare = 0; // whose lamps they are, and which of them
static u32 lampsMask = 0;
static u32 cellLamps[16][SCENE_LEVELS]; // which of the square's lamps reach each floor of each of its cells
static Air airNow, airFrom, airTo;
static float airGone = 1.0f;
static bool airJump = true; // after a long way the light is there at once
static bool airOff = false, lampsOff = false, lampsStill = false, lampsWider = false; // for comparisons in the self-test
static C3D_FogLut fogTable;
static float fogNear = -1, fogEnd = -1;
static u32 lampsDrawn = 0, lampsTooMany = 0; // for the self-test: too many is how often there were more than fit

static Colour3 colour3(u32 rgb) {
	return (Colour3){(rgb >> 16 & 255) / 255.0f, (rgb >> 8 & 255) / 255.0f, (rgb & 255) / 255.0f};
}

static u32 colourBytes(Colour3 c) { // red lowest
	return 0xFF000000u | (u32)(c.r * 255.0f + 0.5f) | (u32)(c.g * 255.0f + 0.5f) << 8 | (u32)(c.b * 255.0f + 0.5f) << 16;
}

static void lampsInit(void) {
	uLoc_tint = shaderInstanceGetUniformLocation(gameProgram.vertexShader, "tint");
	uLoc_lampAt = shaderInstanceGetUniformLocation(gameProgram.vertexShader, "lampAt");
	uLoc_lampIn = shaderInstanceGetUniformLocation(gameProgram.vertexShader, "lampIn");
	uLoc_lampCount = shaderInstanceGetUniformLocation(gameProgram.vertexShader, "lampCount");
	uLoc_lit = shaderInstanceGetUniformLocation(gameProgram.vertexShader, "lit");
	lights_flicker_init();
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_tint, 1, 1, 1, 1);
	C3D_BoolUnifSet(GPU_VERTEX_SHADER, uLoc_lit, false);
	// Depth that falls evenly with distance. The usual kind has nearly all of its steps close to the eye, and the fog,
	// which goes by depth and has 128 steps, would have two or three for everything that is far away.
	C3D_DepthMap(false, -1.0f / SKY_NEAR, 0.0f);
}

static void lampsInstall(MapLights* from) {
	if (worldLights) free(worldLights->lamps);
	free(worldLights);
	worldLights = from;
	shownLampCount = 0;
}

// After another of the world's shaders was chosen, which starts without any of this.
static void worldAgain(void) {
	C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, uLoc_mvp, 4);
	C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, uLoc_tint, 1);
	C3D_BoolUnifSet(GPU_VERTEX_SHADER, uLoc_lit, lampsBound > 0);
	if (!lampsBound) return;
	C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, uLoc_lampAt, lampsBound);
	C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, uLoc_lampIn, lampsBound);
	C3D_IVUnifSet(GPU_VERTEX_SHADER, uLoc_lampCount, lampsBound - 1, 0, 1, 0);
}

static void lampsCount(int count) {
	if ((count > 0) != (lampsBound > 0)) C3D_BoolUnifSet(GPU_VERTEX_SHADER, uLoc_lit, count > 0);
	if (count && count != lampsBound) C3D_IVUnifSet(GPU_VERTEX_SHADER, uLoc_lampCount, count - 1, 0, 1, 0);
	lampsBound = count;
}

static void lampPut(int at, const ShownLamp* l, float x, float y, float z) {
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_lampAt + at, x, y, z, l->fall);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_lampIn + at, l->colour.r, l->colour.g, l->colour.b, 0);
}

static void lampsNone(void) {
	if (lampsBound) lampsCount(0);
	lampsMask = 0;
}

static bool lampReaches(const ShownLamp* l, float minX, float maxX, float minY, float maxY, float minZ, float maxZ) {
	float dx = l->x < minX ? minX - l->x : l->x > maxX ? l->x - maxX : 0, dy = l->y < minY ? minY - l->y : l->y > maxY ? l->y - maxY : 0;
	float dz = l->z < minZ ? minZ - l->z : l->z > maxZ ? l->z - maxZ : 0;
	const float reach = l->reach + (lampsWider ? 192.0f : 0);
	return dx * dx + dy * dy + dz * dz < reach * reach;
}

// Works out which lamps reach what of a square is in view. Most reach a tile or two, and each costs time for every corner it
// is given, so they are only for the floors of the cells that they touch. Returns false when there are none.
static bool lampsForSquare(int chunk) {
	const u8* list = squareLamps[chunk];
	const Chunk* c = &chunks[chunk];
	lampsNone();
	if (!list[0]) return false;
	lampsSquare = chunk;
	memset(cellLamps, 0, sizeof(cellLamps));
	const MeshBoxes* b = c->boxes;
	const MeshBox* box = b->boxes;
	const float stepX = (float)(1 << b->shift[0]), stepY = (float)(1 << b->shift[1]), stepZ = (float)(1 << b->shift[2]);
	bool any = false;
	for (int u = 0; u < 16; box += __builtin_popcount(b->used[u]), u++) {
		if (!(c->seen >> u & 1)) continue;
		const MeshCell* cell = &mesh.chunks[chunk].cells[u];
		u32 near = 0;
		for (int k = 0; k < list[0]; k++) if (lampReaches(&shownLamps[list[1 + k]], cell->minX, cell->maxX, cell->minY, cell->maxY, cell->minZ, cell->maxZ)) near |= 1u << k;
		if (!near) continue;
		const MeshBox* at = box;
		for (u32 left = b->used[u]; left; left &= left - 1, at++) {
			int part = __builtin_ctz(left), level = part >> 2 & 3;
			for (u32 more = near & ~cellLamps[u][level]; more; more &= more - 1) {
				int k = __builtin_ctz(more);
				const ShownLamp* l = &shownLamps[list[1 + k]];
				if (l->floors >> level & 1 && lampReaches(l, b->middle[0] + at->low[0] * stepX, b->middle[0] + at->high[0] * stepX, b->middle[1] + at->low[1] * stepY,
					b->middle[1] + at->high[1] * stepY, b->middle[2] + at->low[2] * stepZ, b->middle[2] + at->high[2] * stepZ)) cellLamps[u][level] |= 1u << k;
			}
			any |= cellLamps[u][level] != 0;
		}
	}
	return any;
}

// Before a stretch of that square that these lamps reach. What is held back to be drawn has to go first.
static void lampsChoose(u32 mask) {
	if (mask == lampsMask) return;
	drawRunEnd();
	const u8* list = squareLamps[lampsSquare];
	int count = 0;
	for (u32 left = mask; left && count < LAMPS_AT_ONCE; left &= left - 1) {
		const ShownLamp* l = &shownLamps[list[1 + __builtin_ctz(left)]];
		lampPut(count++, l, l->x, l->y, l->z);
	}
	lampsCount(count);
	if (__builtin_popcount(mask) > count) lampsTooMany++;
	lampsMask = mask;
	lampsDrawn += (u32)count;
}

// The lamps of all of a cell, if every floor with anything on it has the same ones.
static bool lampsAlike(int cell, u32 used, u32* mask) {
	bool first = true;
	*mask = 0;
	for (int level = 0; level < SCENE_LEVELS; level++) {
		if (!(used & (0x000F000Fu << level * 4))) continue;
		if (!first && cellLamps[cell][level] != *mask) return false;
		*mask = cellLamps[cell][level];
		first = false;
	}
	return true;
}

// For something drawn at a place of its own, in game units from the corner of the map on screen, and turned. y is down.
// floor is the one it is on.
static void lampsForThing(int floor, float x, float y, float z, float s, float c, float size, bool still) {
	int count = 0;
	for (int i = 0; i < shownLampCount && count < LAMPS_ON_ONE; i++) {
		const ShownLamp* l = &shownLamps[i];
		if (!(l->floors >> floor & 1)) continue;
		float dx = l->x - x, dz = l->z - z, far = l->reach + size;
		if (dx * dx + dz * dz >= far * far) continue;
		if (still) lampPut(count++, l, l->x, l->y, l->z); // its vertices are where they are on the map
		else lampPut(count++, l, c * dx - s * dz, l->y - y, s * dx + c * dz);
	}
	lampsCount(count);
}

static const MapAir* airAt(const MapLights* l, int x, int y) {
	x >>= 3;
	y >>= 3;
	x = x < 0 ? 0 : x >= LIGHTS_ZONES ? LIGHTS_ZONES - 1 : x;
	y = y < 0 ? 0 : y >= LIGHTS_ZONES ? LIGHTS_ZONES - 1 : y;
	return &l->airs[l->zones[x][y]];
}

static float airMix(float a, float b, float t) {
	return a + (b - a) * t;
}

static Colour3 airMix3(Colour3 a, Colour3 b, float t) {
	return (Colour3){airMix(a.r, b.r, t), airMix(a.g, b.g, t), airMix(a.b, b.b, t)};
}

// FogManager.updateAtmosphere. How bright a place is compared with the usual one is taken for level ground.
static void airUpdate(float mapX, float mapY) {
	static u32 last = 0;
	u32 now = (u32)nowMs(), gone = now - last;
	last = now;
	Air to = {{1, 1, 1}, colour3(0xC8C0A8), 0};
	if (worldLights) {
		const MapAir* a = airAt(worldLights, (int)floorf(mapX), (int)floorf(mapY));
		const float level = 0.645f; // of the usual sun, on the ground
		float bright = (a->ambient + a->sun * level) / (1.1523438f + 0.69921875f * level);
		Colour3 c = colour3(a->colour);
		to = (Air){{c.r * bright, c.g * bright, c.b * bright}, colour3(a->fog), prefs[PREF_FOG] ? a->fogDepth / 128.0f : 0};
	}
	if (memcmp(&to, &airTo, sizeof(to)) != 0) {
		airFrom = airNow;
		airTo = to;
		airGone = 0;
	}
	if (airJump) airGone = 1;
	airJump = false;
	if (airGone < 1) airGone += gone / (float)(AIR_FADE_CYCLES * CLIENT_CYCLE_MS);
	if (airGone >= 1) {
		airGone = 1;
		airNow = airTo;
		return;
	}
	airNow = (Air){airMix3(airFrom.light, airTo.light, airGone), airMix3(airFrom.fog, airTo.fog, airGone), airMix(airFrom.depth, airTo.depth, airGone)};
}

// The sky, for clearing the screen with: red highest.
static u32 skyColour(void) {
	u32 c = airOff ? 0xFFA8C0C8u : colourBytes(airNow.fog);
	return (c & 255) << 24 | (c >> 8 & 255) << 16 | (c >> 16 & 255) << 8 | 255;
}

// The fog is thickest where the map ends, and begins as much earlier as it does in the original, whose view is longer.
static void fogUpdate(float end) {
	float near = end * (1.0f - (8.0f + airNow.depth) / 56.0f) - 1.5f;
	if (near < 0.4f) near = 0.4f;
	if (fabsf(near - fogNear) > 0.05f || fabsf(end - fogEnd) > 0.05f) {
		fogNear = near;
		fogEnd = end;
		float table[256], last = 0;
		for (int i = 0; i <= 128; i++) {
			float far = SKY_FAR - (float)i / 128.0f * (SKY_FAR - SKY_NEAR), clear = (end - far) / (end - near);
			clear = clear < 0 ? 0 : clear > 1 ? 1 : clear;
			if (i) table[i + 127] = clear - last;
			if (i < 128) table[i] = clear;
			last = clear;
		}
		FogLut_FromArray(&fogTable, table);
		C3D_FogLutBind(&fogTable);
	}
	C3D_FogColor(colourBytes(airNow.fog) & 0xFFFFFF);
}

// Before anything of the world is drawn. end is how far the eye sees the map, in tiles.
static void worldLightBegin(float end) {
	lampsNone();
	if (airOff) return;
	fogUpdate(end);
	C3D_FogGasMode(GPU_FOG, GPU_PLAIN_DENSITY, false);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_tint, airNow.light.r, airNow.light.g, airNow.light.b, 1);
}

// Before what is laid over the picture.
static void worldLightEnd(void) {
	lampsNone();
	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_tint, 1, 1, 1, 1);
}

static bool lampsWanted(void) {
	return worldLights && !lampsOff && prefs[PREF_LAMPS];
}

// Finds the lamps in view and what each is like at this moment, and which of them reach each square.
static void lampsUpdate(float mapX, float mapY, float radius) {
	shownLampCount = 0;
	lampsDrawn = lampWork = 0;
	if (lampsWanted()) {
		u32 cycles = ripplesHeld ? 0 : (u32)nowMs() / 20u;
		bool still = lampsStill || !prefs[PREF_FLICKER];
		for (int i = 0; i < worldLights->count && shownLampCount < LAMPS_SEEN; i++) {
			const MapLight* m = &worldLights->lamps[i];
			float x = m->x / 128.0f, y = m->z / 128.0f, reach = m->radius + 0.5f, dx = x - mapX, dy = y - mapY, far = radius + reach;
			if (dx * dx + dy * dy > far * far || roofHides(m->level, m->tileX, m->tileY)) continue;
			if (!sphereVisible(x - mapShiftX, -m->y / 128.0f, -(y - mapShiftY), reach)) continue;
			Colour3 c = colour3(world.palette[m->colour]);
			float now = lights_strength(m, cycles, still);
			ShownLamp* l = &shownLamps[shownLampCount++];
			int floor = mesh_floor(&scene.terrain, m->level, m->tileX, m->tileY);
			u32 floors = 1u << floor | (m->up ? 0xFu << floor & 0xFu : 0) | (m->down ? (1u << floor) - 1 : 0); // as LightingManager.buildLightGrid
			*l = (ShownLamp){m->x, m->y, m->z, reach * 128.0f, 1.0f / (reach * 128.0f * reach * 128.0f), floors, {c.r * now, c.g * now, c.b * now}};
		}
	}
	for (u32 i = 0; i < chunkCount; i++) {
		u8* list = squareLamps[i];
		list[0] = 0;
		if (!chunks[i].seen) continue;
		if (!shownLampCount) continue;
		// Something large may stick out of its square, so this goes by what is drawn and not by the tiles.
		float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
		for (int u = 0; u < 16; u++) {
			const MeshCell* cell = &mesh.chunks[i].cells[u];
			if (!(chunks[i].seen >> u & 1)) continue;
			minX = fminf(minX, cell->minX);
			maxX = fmaxf(maxX, cell->maxX);
			minZ = fminf(minZ, cell->minZ);
			maxZ = fmaxf(maxZ, cell->maxZ);
		}
		for (int k = 0; k < shownLampCount && list[0] < LAMPS_NEAR; k++)
			if (lampReaches(&shownLamps[k], minX, maxX, -1e6f, 1e6f, minZ, maxZ)) list[1 + list[0]++] = (u8)k;
	}
}
