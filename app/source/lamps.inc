// The light of the world: its colour and strength in each part of a map, the fog and the sky, and the lamps. The map's
// colours already hold the usual daylight, so the shaders only have to make them darker, brighter or another colour.

#define LAMPS_AT_ONCE 16  // for one 8x8-tile square, which is as many as the shaders take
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
	Colour3 colour;
} ShownLamp;

static MapLights* worldLights = NULL;
static int uLoc_tint, uLoc_lampAt, uLoc_lampIn, uLoc_lampCount, uLoc_lit;
static ShownLamp shownLamps[LAMPS_SEEN];
static int shownLampCount = 0;
static u8 squareLamps[MAX_CHUNKS][LAMPS_AT_ONCE + 1]; // how many, and which
static int lampsBound = 0; // in the shaders now
static Air airNow, airFrom, airTo;
static float airGone = 1.0f;
static bool airJump = true; // after a long way the light is there at once
static bool airOff = false, lampsOff = false, lampsStill = false; // for comparisons in the self-test
static C3D_FogLut fogTable;
static float fogNear = -1, fogEnd = -1;
static u32 lampsDrawn = 0; // for the self-test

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
}

static void lampsForSquare(int chunk) {
	const u8* list = squareLamps[chunk];
	for (int i = 0; i < list[0]; i++) {
		const ShownLamp* l = &shownLamps[list[1 + i]];
		lampPut(i, l, l->x, l->y, l->z);
	}
	lampsCount(list[0]);
	lampsDrawn += list[0];
}

// For something drawn at a place of its own, in game units from the corner of the map on screen, and turned. y is down.
static void lampsForThing(float x, float y, float z, float s, float c, float size, bool still) {
	int count = 0;
	for (int i = 0; i < shownLampCount && count < LAMPS_ON_ONE; i++) {
		const ShownLamp* l = &shownLamps[i];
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
	lampsDrawn = 0;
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
			*l = (ShownLamp){m->x, m->y, m->z, reach * 128.0f, 1.0f / (reach * 128.0f * reach * 128.0f), {c.r * now, c.g * now, c.b * now}};
		}
	}
	for (u32 i = 0; i < chunkCount; i++) {
		u8* list = squareLamps[i];
		list[0] = 0;
		if (!chunks[i].seen) continue;
		float left = (mesh.chunks[i].sector % MESH_SECTOR_GRID) * 1024.0f, low = (mesh.chunks[i].sector / MESH_SECTOR_GRID) * 1024.0f;
		for (int k = 0; k < shownLampCount && list[0] < LAMPS_AT_ONCE; k++) {
			const ShownLamp* l = &shownLamps[k];
			float dx = l->x < left ? left - l->x : l->x > left + 1024 ? l->x - left - 1024 : 0, dz = l->z < low ? low - l->z : l->z > low + 1024 ? l->z - low - 1024 : 0;
			if (dx * dx + dz * dz < l->reach * l->reach) list[1 + list[0]++] = (u8)k;
		}
	}
}
