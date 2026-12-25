// What is laid over the map: the shadows of scenery on the ground, soft ones under people, and the surface of water.
//
// Where the shadows of a map fall is worked out once, behind its building. The pictures for the GPU, one for each
// 8x8-tile square, are made from that as squares are about to come into view. When something on a square changes, its
// shadows are drawn once more from the map's own triangles, a little in every frame.

#define GROUND_SQUARES (MESH_SECTOR_GRID * MESH_SECTOR_GRID)
#define SHADOW_SLOTS 64 // pictures in video memory, 8 KB each
#define SHADOW_AHEAD 10 // tiles past the view distance where they are made
#define SHADOW_FURTHEST 34.0f // where there would be more than there are places for
#define SHADOW_MS 1.0

typedef struct {
	bool known, stale; // stale is still shown, but has to be made again
	bool changed;      // and not from what was worked out for the whole map
	s8 slot;           // -1 if there is no shadow on it
	u32 hash;
} ShadowSquare;

static ShadowSquare shadowSquares[GROUND_SQUARES];
static s16 shadowUsers[SHADOW_SLOTS]; // the square each slot belongs to, -1 if none
static C3D_Tex shadowTextures[SHADOW_SLOTS];
static bool shadowsReady = false, waterReady = false;
static ShadowFloors shadowFloors[2]; // of the map on screen, and of the next
static int shadowFloorsNow = 0;
static ShadowBits shadowMap; // of the map that was built last
static volatile bool shadowMapHere = false; // that is the one on screen
static long shadowMapMs = 0;
static ShadowShapes shadowShapes;
static u8* shadowRoom = NULL; // where one is put together for the GPU
static u32 squareObjects[GROUND_SQUARES + 1]; // where the objects of each square start in the mesh's list
static int shadowOriginX = 0, shadowOriginY = 0; // the squares of the world that the first one was
static bool shadowPieces = false;
static u32 shadowRows[SHADOW_SIDE * SHADOW_WORDS(SHADOW_SIDE)];
static ShadowBits shadowBits = {shadowRows, SHADOW_SIDE};
static struct {
	int square, near; // near is which of the squares around it is being gone through
	u32 object;
	bool on, whole; // whole when it is only taken from the whole map
} shadowJob;
static long shadowsMade = 0, shadowsSame = 0, shadowsDrawn = 0;
static double shadowMsMax = 0, shadowMsSum = 0;

static shaderProgram_s layProgram;
static int uLoc_place, uLoc_haze, uLoc_wash;

#define RIPPLES 16
static C3D_Tex ripples[RIPPLES];
static C3D_Tex nothingTexture; // stays in the second place when it is not used, which citro3d cannot empty: it reads from NULL
static bool shadowsOff = false, waterOff = false, ripplesHeld = false, bottomOff = false; // for comparisons in the self-test

static bool waterShown(void) {
	return waterReady && !waterOff && prefs[PREF_WATER] && mapDetail.sea;
}

static void layInit(void) {
	DVLB_s* dvlb = DVLB_ParseFile((u32*)sshader_shbin, sshader_shbin_size);
	shaderProgramInit(&layProgram);
	shaderProgramSetVsh(&layProgram, &dvlb->DVLE[0]);
	uLoc_place = shaderInstanceGetUniformLocation(layProgram.vertexShader, "place");
	uLoc_haze = shaderInstanceGetUniformLocation(layProgram.vertexShader, "haze");
	uLoc_wash = shaderInstanceGetUniformLocation(layProgram.vertexShader, "wash");
	for (int i = 0; i < GROUND_SQUARES; i++) shadowSquares[i].slot = -1;
	memset(shadowUsers, 0xFF, sizeof(shadowUsers));
	shadowRoom = linearAlloc(SHADOW_PICTURE);
	shadowMap = (ShadowBits){linearAlloc(SHADOW_MAP_SIDE * SHADOW_WORDS(SHADOW_MAP_SIDE) * 4), SHADOW_MAP_SIDE};
	shadowsReady = shadowRoom && shadowMap.rows && shadow_load_shapes(&world.cache, shadowShapes) == 0;
	for (int i = 0; i < SHADOW_SLOTS && shadowsReady; i++) {
		shadowsReady = C3D_TexInitVRAM(&shadowTextures[i], SHADOW_TEXELS, SHADOW_TEXELS, GPU_A4);
		if (!shadowsReady) break;
		C3D_TexSetFilter(&shadowTextures[i], GPU_LINEAR, GPU_LINEAR);
		C3D_TexSetWrap(&shadowTextures[i], GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
	}
	waterReady = textureRoom != NULL && C3D_TexInitVRAM(&nothingTexture, 8, 8, GPU_A4);
	for (int i = 0; i < RIPPLES && waterReady; i++) {
		waterReady = C3D_TexInitVRAM(&ripples[i], RIPPLE_SIZE, RIPPLE_SIZE, GPU_LA8);
		if (!waterReady) break;
		C3D_TexSetFilter(&ripples[i], GPU_LINEAR, GPU_LINEAR);
		C3D_TexSetWrap(&ripples[i], GPU_REPEAT, GPU_REPEAT);
		u8 light[RIPPLE_SIZE * RIPPLE_SIZE], solid[RIPPLE_SIZE * RIPPLE_SIZE];
		ripple_make(i * (RIPPLE_SLICES / RIPPLES), light, solid);
		u16* out = textureRoom;
		for (int ty = 0; ty < RIPPLE_SIZE; ty += 8)
			for (int tx = 0; tx < RIPPLE_SIZE; tx += 8)
				for (int k = 0; k < 64; k++) {
					int at = (RIPPLE_SIZE - 1 - ty - ((k >> 1 & 1) | (k >> 2 & 2) | (k >> 3 & 4))) * RIPPLE_SIZE + tx + ((k & 1) | (k >> 1 & 2) | (k >> 2 & 4));
					*out++ = (u16)(light[at] << 8 | solid[at]);
				}
		u32 bytes = RIPPLE_SIZE * RIPPLE_SIZE * 2;
		GSPGPU_FlushDataCache(textureRoom, bytes);
		C3D_SyncTextureCopy((u32*)textureRoom, 0, (u32*)ripples[i].data, 0, bytes, 8);
	}
}

// ---- making the shadows ----

static void shadowForget(int square) {
	ShadowSquare* s = &shadowSquares[square];
	if (s->slot >= 0) shadowUsers[s->slot] = -1;
	*s = (ShadowSquare){false, false, false, -1, 0};
}

static void shadowsListObjects(void) {
	u32 at = 0;
	for (int k = 0; k <= GROUND_SQUARES; k++) {
		while (at < mesh.objectCount && mesh.chunks[mesh.objects[at].chunk].sector < (u32)k) at++;
		squareObjects[k] = at;
	}
}

// Called on the thread that builds a map, once the rest of it is there.
static void shadowsBuild(const Mesh* m, const TerrainScene* t) {
	if (!shadowsReady) return;
	long since = nowMs();
	shadowMapHere = false; // only now, so that walking on while a map is built still brings new shadows
	u8 (*floors)[SCENE_SIZE][SCENE_SIZE] = shadowFloors[!shadowFloorsNow];
	if (t->lights) {
		const MapAir* a = airAt(t->lights, SCENE_SIZE / 2, SCENE_SIZE / 2);
		int down = a->sunY < 0 ? -a->sunY : a->sunY ? a->sunY : 1, way[2] = {a->sunX, a->sunZ};
		for (int k = 0; k < 2; k++) {
			int along = -way[k] * 256 / down;
			shadowLight[k] = along > SHADOW_LIGHT_MOST ? SHADOW_LIGHT_MOST : along < -SHADOW_LIGHT_MOST ? -SHADOW_LIGHT_MOST : along;
		}
	}
	shadow_find_floors(t, &world.types, floors);
	if (!jobDetail.shadows) return;
	shadow_whole(&shadowMap, m, (const uint16_t (*)[16])shadowShapes, (const uint8_t (*)[SCENE_SIZE][SCENE_SIZE])floors, (const int32_t (*)[105][105])t->heights);
	shadowMapMs = nowMs() - since;
}

#ifdef OLD3DS
// The same for an area of which only some squares are made, and others stay from the map on screen.
static void shadowsBuildArea(const MapJob* job) {
	if (!shadowsReady) return;
	shadowsBuild(&job->mesh, &job->scene.terrain);
	if (!jobDetail.shadows) return;
	static Mesh stays; // only its objects are looked at, and those of squares that go cast nothing
	stays = mesh;
	const int32_t (*heights)[105][105] = (const int32_t (*)[105][105])job->scene.terrain.heights;
	const int left = job->shiftX * 1024, low = job->shiftY * 1024;
	for (u32 i = 0; i < mesh.objectCount;) {
		u32 end = i;
		const MeshChunk* c = &mesh.chunks[mesh.objects[i].chunk];
		while (end < mesh.objectCount && mesh.objects[end].chunk == mesh.objects[i].chunk) end++;
		if (window_has(&job->kept, (int)(c->sector % MESH_SECTOR_GRID) - job->shiftX, (int)(c->sector / MESH_SECTOR_GRID) - job->shiftY)) {
			stays.objects = mesh.objects + i;
			stays.objectCount = end - i;
			shadow_objects(&shadowMap, &stays, heights, left, low);
		}
		i = end;
	}
}

static void shadowsBuildMore(const MapJob* job) {
	if (shadowsReady && jobDetail.shadows) shadow_objects(&shadowMap, &job->mesh, (const int32_t (*)[105][105])job->scene.terrain.heights, 0, 0);
}

// Squares that new scenery may throw its shadow on are made again.
static void shadowsStale(const SceneWindow* made) {
	const int west = shadowLight[0] < 0 ? 2 : 0, south = shadowLight[1] < 0 ? 2 : 0;
	for (int y = 0; y < MESH_SECTOR_GRID; y++)
		for (int x = 0; x < MESH_SECTOR_GRID; x++) {
			if (!window_has(made, x, y)) continue;
			for (int j = y - south; j <= y + 2; j++)
				for (int i = x - west; i <= x + 2; i++) if (i >= 0 && j >= 0 && i < MESH_SECTOR_GRID && j < MESH_SECTOR_GRID) shadowSquares[j * MESH_SECTOR_GRID + i].stale = true;
		}
}

// The list of objects has changed, so one that is being drawn begins again.
static void shadowsHalt(void) {
	if (!shadowJob.on) return;
	shadowJob.on = false;
	shadowSquares[shadowJob.square].stale = true;
	if (!shadowJob.whole) shadowSquares[shadowJob.square].changed = true;
}
#endif

// A new map is there, whose tiles are all in place. What both maps have in common keeps its shadows, but they are all
// gone over once more, since doors and the like may differ, and things beyond the old map's edge had none.
static void shadowsInstall(const TerrainScene* t, bool pieces) {
	static ShadowSquare old[GROUND_SQUARES];
	int originX = t->originX >> 3, originY = t->originY >> 3, dx = originX - shadowOriginX, dy = originY - shadowOriginY;
	bool keep = !pieces && !shadowPieces;
	memcpy(old, shadowSquares, sizeof(old));
	for (int i = 0; i < GROUND_SQUARES; i++) shadowSquares[i] = (ShadowSquare){false, false, false, -1, 0};
	memset(shadowUsers, 0xFF, sizeof(shadowUsers));
	for (int i = 0; i < GROUND_SQUARES && keep; i++) {
		int x = i % MESH_SECTOR_GRID + dx, y = i / MESH_SECTOR_GRID + dy;
		if (x < 0 || y < 0 || x >= MESH_SECTOR_GRID || y >= MESH_SECTOR_GRID) continue;
		shadowSquares[i] = old[y * MESH_SECTOR_GRID + x];
		shadowSquares[i].stale = true;
		shadowSquares[i].changed = false;
		if (shadowSquares[i].slot >= 0) shadowUsers[shadowSquares[i].slot] = (s16)i;
	}
	shadowOriginX = originX;
	shadowOriginY = originY;
	shadowPieces = pieces;
	shadowJob.on = false;
	shadowFloorsNow = !shadowFloorsNow;
	shadowMapHere = true;
	shadowsListObjects();
}

// Something was put on this tile of the map on screen, or taken from it.
static void shadowsTouch(int x, int y) {
	int westward = shadowLight[0] < 0 ? SHADOW_REACH : 1, southward = shadowLight[1] < 0 ? SHADOW_REACH : 1;
	for (int i = (x - westward) >> 3; i <= (x + SHADOW_REACH) >> 3; i++) // the light is nearly always from the south-west
		for (int j = (y - southward) >> 3; j <= (y + SHADOW_REACH) >> 3; j++)
			if (i >= 0 && j >= 0 && i < MESH_SECTOR_GRID && j < MESH_SECTOR_GRID) {
				ShadowSquare* s = &shadowSquares[j * MESH_SECTOR_GRID + i];
				s->stale = s->changed = true;
			}
}

static const u16* movingSaved(u32 object);

// Whether anything in a cell can throw a shadow onto a square.
static bool cellReaches(const MeshCell* c, int left, int low) {
	if (!c->used) return false;
	int ground = -32768;
	for (int k = 0; k < 4; k++) {
		int x = (k & 1 ? c->maxX : c->minX) >> 7, y = (k & 2 ? c->maxZ : c->minZ) >> 7;
		int h = sceneHeights[0][x < 0 ? 0 : x > 104 ? 104 : x][y < 0 ? 0 : y > 104 ? 104 : y];
		if (h > ground) ground = h;
	}
	int high = ground + 64 - c->minY, alongX = high * shadowLight[0] >> 8, alongZ = high * shadowLight[1] >> 8;
	return c->maxX + (alongX > 0 ? alongX : 64) >= left - 8 && c->minX + (alongX < 0 ? alongX : 0) - 64 <= left + 1032 &&
		c->maxZ + (alongZ > 0 ? alongZ : 64) >= low - 8 && c->minZ + (alongZ < 0 ? alongZ : 0) - 64 <= low + 1032;
}

static double shadowSince(u64 tick) {
	return (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
}

// Goes on with a square, for at most ms, and returns true once all that falls on it has been drawn.
static bool shadowDraw(double ms) {
	u64 tick = svcGetSystemTick();
	int sx = shadowJob.square % MESH_SECTOR_GRID, sy = shadowJob.square / MESH_SECTOR_GRID, left = sx * 1024, low = sy * 1024, steps = 0;
	const int32_t (*ground)[105] = (const int32_t (*)[105])sceneHeights[0];
	for (; shadowJob.near < 16; shadowJob.near++, shadowJob.object = 0) {
		int nx = sx - (shadowLight[0] < 0 ? 1 : 2) + (shadowJob.near & 3), ny = sy - (shadowLight[1] < 0 ? 1 : 2) + (shadowJob.near >> 2);
		if (nx < 0 || ny < 0 || nx >= MESH_SECTOR_GRID || ny >= MESH_SECTOR_GRID) continue;
		u32 end = squareObjects[ny * MESH_SECTOR_GRID + nx + 1];
		if (shadowJob.object == 0) shadowJob.object = squareObjects[ny * MESH_SECTOR_GRID + nx];
		int cellNow = -1;
		bool reaches = false;
		for (; shadowJob.object < end; shadowJob.object++) {
			const MeshObject* o = &mesh.objects[shadowJob.object];
			if (!o->casts) continue;
			int cx = o->x >> 1 & 3, cy = o->y >> 1 & 3, cell = o->chunk << 4 | (cx & 1) | (cy & 1) << 1 | (cx & 2) << 1 | (cy & 2) << 2;
			const MeshChunk* c = &mesh.chunks[o->chunk];
			if (cell != cellNow) {
				cellNow = cell;
				reaches = cellReaches(&c->cells[cell & 15], left, low);
			}
			if (!reaches) continue;
			steps += o->count + 30;
			if (steps > 3000) { // indices, which takes a fraction of a millisecond
				if (shadowSince(tick) > ms) return false;
				steps = 0;
			}
			const u16* indices = c->indices + o->start;
			if (o->count >= 3 && !(indices[0] | indices[1] | indices[2])) {
				const u16* saved = movingSaved(shadowJob.object); // a moving copy is drawn in its place
				if (saved) indices = saved;
			}
			shadow_triangles(&shadowBits, c->vertices, indices, o->count, shadow_ground(ground, o->x, o->y, o->width, o->length), left, low);
		}
	}
	for (int i = 0; i < dynamicCount; i++) {
		const DynamicObject* d = &dynamicObjects[i];
		if (d->vertexCount && d->casts) shadow_triangles(&shadowBits, d->vertices, NULL, d->vertexCount, shadow_ground(ground, d->x, d->y, d->width, d->length), left, low);
	}
	shadow_floors(&shadowBits, (const uint16_t (*)[16])shadowShapes, (const uint8_t (*)[SCENE_SIZE][SCENE_SIZE])shadowFloors[shadowFloorsNow], (const int32_t (*)[105][105])sceneHeights, sx * 8, sy * 8, 8);
	return true;
}

static float squareDistance(int square) {
	float x = (square % MESH_SECTOR_GRID) * 8 + 4 - (targetX + mapShiftX), y = (square / MESH_SECTOR_GRID) * 8 + 4 - (mapShiftY - targetZ);
	return sqrtf(x * x + y * y);
}

static int shadowSlot(int square) {
	int at = -1;
	float far = squareDistance(square);
	for (int i = 0; i < SHADOW_SLOTS; i++) {
		if (shadowUsers[i] < 0) return i;
		float d = squareDistance(shadowUsers[i]);
		if (d > far) far = d, at = i;
	}
	if (at >= 0) shadowForget(shadowUsers[at]);
	return at;
}

static bool shadowChoose(float limit) {
	int best = -1;
	float near = 0;
	for (int i = 0; i < GROUND_SQUARES; i++) {
		const ShadowSquare* s = &shadowSquares[i];
		if (s->known && !s->stale) continue;
		// The list of objects is gone while the next map is made. Until then what did not change has to do.
		if (!(s->changed && mesh.objectCount) && !(shadowMapHere && !(s->changed && s->known))) continue;
		float d = squareDistance(i) + (s->known ? 1000.0f : 0.0f);
		if (d - (s->known ? 1000.0f : 0.0f) > limit || (best >= 0 && d >= near)) continue;
		best = i;
		near = d;
	}
	if (best < 0) return false;
	shadowJob.square = best;
	shadowJob.near = 0;
	shadowJob.object = 0;
	shadowJob.on = true;
	shadowJob.whole = !shadowSquares[best].changed || !mesh.objectCount;
	shadowSquares[best].stale = shadowSquares[best].changed && shadowJob.whole; // or if something changes while it is made
	if (!shadowJob.whole) shadow_clear(&shadowBits);
	return true;
}

// One picture is finished. The copy to video memory comes before anything drawn after this.
static bool shadowFinish(void) {
	ShadowSquare* s = &shadowSquares[shadowJob.square];
	shadowJob.on = false;
	u32 hash = shadowJob.whole ? shadow_picture(&shadowMap, shadowJob.square % MESH_SECTOR_GRID, shadowJob.square / MESH_SECTOR_GRID, shadowRoom) : shadow_picture(&shadowBits, 0, 0, shadowRoom);
	if (s->known && hash == s->hash) {
		shadowsSame++;
		return true;
	}
	if (!hash) {
		if (s->slot >= 0) shadowUsers[s->slot] = -1;
		s->slot = -1;
		s->hash = 0;
		s->known = true;
		return true;
	}
	int slot = s->slot >= 0 ? s->slot : shadowSlot(shadowJob.square);
	if (slot < 0) return false; // all the others are nearer
	shadowUsers[slot] = (s16)shadowJob.square;
	s->slot = (s8)slot;
	s->hash = hash;
	s->known = true;
	GSPGPU_FlushDataCache(shadowRoom, SHADOW_PICTURE);
	C3D_SyncTextureCopy((u32*)shadowRoom, 0, (u32*)shadowTextures[slot].data, 0, SHADOW_PICTURE, 8);
	shadowsMade++;
	return true;
}

static bool shadowsWanted(void) {
	return shadowsReady && !shadowsOff && prefs[PREF_SCENERY_SHADOWS] && mapDetail.shadows && mapLoaded;
}

// Runs at the start of a frame, when the GPU has finished with the last one.
static void shadowsStep(void) {
	if (!shadowsWanted()) return;
	if (shadowJob.on && !shadowJob.whole && !mesh.objectCount) {
		shadowJob.on = false; // the list went away halfway
		shadowSquares[shadowJob.square].stale = true;
	}
	if (!shadowJob.on && !shadowChoose(fminf((float)RADII[radiusIndex] + SHADOW_AHEAD, SHADOW_FURTHEST))) return;
	u64 tick = svcGetSystemTick();
	if (shadowJob.whole || shadowDraw(SHADOW_MS)) shadowFinish();
	double ms = shadowSince(tick);
	shadowMsSum += ms;
	if (ms > shadowMsMax) shadowMsMax = ms;
}

// Makes all that will be seen of a new place before it is shown. The GPU has to be idle.
static void shadowsFill(void) {
	if (!shadowsWanted()) return;
	shadowJob.on = false;
	while (shadowChoose((float)RADII[radiusIndex] + 4) && shadowJob.whole && shadowFinish()) {}
}

// ---- drawing over the ground ----

static void layBegin(void) {
	C3D_BindProgram(&layProgram);
	C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, uLoc_mvp, 4); // sends the matrix again
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_wash, 0, 0, 0, 0);
}

static void layEnd(void) {
	C3D_BindProgram(&gameProgram);
	worldAgain();
	C3D_TexBind(0, NULL);
	if (waterReady) C3D_TexBind(1, &nothingTexture);
	for (int i = 0; i < 3; i++) C3D_TexEnvInit(C3D_GetTexEnv(i));
	C3D_TexEnvSrc(C3D_GetTexEnv(0), C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
	C3D_TexEnvFunc(C3D_GetTexEnv(0), C3D_Both, GPU_REPLACE);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
}

// The ground is drawn once more, darker where the picture says so. Only what is seen of it is at the same depth,
// and nothing is where it was too far away to be drawn.
static void drawShadows(void) {
	shadowsDrawn = 0;
	if (!shadowsReady || shadowsOff || !prefs[PREF_SCENERY_SHADOWS] || !mapDetail.shadows) return;
	layBegin();
	C3D_DepthTest(true, GPU_EQUAL, GPU_WRITE_COLOR);
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, 0, 0);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	C3D_TexEnvColor(env, 0);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_haze, 0, 0, 0, 0);
	for (u32 i = 0; i < chunkCount; i++) {
		const Chunk* c = &chunks[i];
		const MeshChunk* m = &mesh.chunks[i];
		int slot = shadowSquares[m->sector].slot;
		if (!c->seen || slot < 0 || !m->groundCount || C3D_GetCmdBufUsage() > CMDBUF_LIMIT) continue;
		C3D_TexBind(0, &shadowTextures[slot]);
		C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_place, 1.0f / 1024.0f, 1.0f / 1024.0f, -(float)(m->sector % MESH_SECTOR_GRID), -(float)(m->sector / MESH_SECTOR_GRID));
		C3D_BufInfo* buf = C3D_GetBufInfo();
		BufInfo_Init(buf);
		BufInfo_Add(buf, m->vertices, VERT_SIZE, 2, 0x10);
		C3D_DrawElements(GPU_TRIANGLES, (int)m->groundCount, C3D_UNSIGNED_SHORT, m->ground);
		drawCalls++;
		shadowsDrawn++;
	}
	layEnd();
}

static u32 waterColour(int texture) {
	const TerrainTypes* t = &world.types;
	for (u32 i = 0; i < t->floCount; i++) {
		if (t->flo[i].texture != texture) continue;
		u32 c = (u32)t->flo[i].waterColor;
		Colour3 own = colour3(c);
		if (!airOff) own = (Colour3){fminf(own.r * airNow.light.r, 1), fminf(own.g * airNow.light.g, 1), fminf(own.b * airNow.light.b, 1)};
		return colourBytes(own);
	}
	return 0xFF3D2B12u;
}

// The two pictures between which the pattern now is.
static void rippleStage(void) {
	u32 cycles = ripplesHeld ? 0 : (u32)nowMs() / 5u % 800u; // the pattern comes round every four seconds
	u32 at = cycles * RIPPLES * 256 / 800;
	C3D_TexBind(0, &ripples[at >> 8]);
	C3D_TexBind(1, &ripples[((at >> 8) + 1) % RIPPLES]);
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE1, GPU_TEXTURE0, GPU_CONSTANT);
	C3D_TexEnvFunc(env, C3D_Both, GPU_INTERPOLATE);
	C3D_TexEnvColor(env, (at & 255) * 0x01010101u);
}

// UnderwaterMaterialRenderer: moving light on the bottom, and then the colour of the water over it, more the deeper it is.
static void drawBottom(void) {
	if (!waterShown() || bottomOff) return;
	bool begun = false;
	for (u32 i = 0; i < chunkCount; i++) {
		const MeshChunk* m = &mesh.chunks[i];
		if (!chunks[i].seen || !m->washCount || C3D_GetCmdBufUsage() > CMDBUF_LIMIT) continue;
		if (!begun) {
			begun = true;
			layBegin();
			C3D_DepthTest(true, GPU_EQUAL, GPU_WRITE_COLOR);
			rippleStage();
			// The blending takes the colour away with the water's share, and the light should be taken away with the rest.
			C3D_TexEnv* env = C3D_GetTexEnv(1);
			C3D_TexEnvInit(env);
			C3D_TexEnvSrc(env, C3D_RGB, GPU_PREVIOUS, GPU_PRIMARY_COLOR, 0);
			C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_ONE_MINUS_SRC_ALPHA, 0);
			C3D_TexEnvFunc(env, C3D_RGB, GPU_MODULATE);
			C3D_TexEnvScale(env, C3D_RGB, GPU_TEVSCALE_2);
			C3D_TexEnvSrc(env, C3D_Alpha, GPU_PRIMARY_COLOR, 0, 0);
			C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
			env = C3D_GetTexEnv(2);
			C3D_TexEnvInit(env);
			C3D_TexEnvSrc(env, C3D_Both, GPU_PREVIOUS, GPU_PRIMARY_COLOR, 0);
			C3D_TexEnvFunc(env, C3D_RGB, GPU_ADD);
			C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
			Colour3 light = airOff ? (Colour3){1, 1, 1} : airNow.light;
			C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_wash, light.r / 255.0f, light.g / 255.0f, light.b / 255.0f, 1.0f / 255.0f); // the corners go from 0 to 255
			C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_haze, 0, 0, 0, 0.0009f);
		}
		C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_place, 1.0f / 1024.0f, 1.0f / 1024.0f, -(float)(m->sector % MESH_SECTOR_GRID), -(float)(m->sector / MESH_SECTOR_GRID));
		C3D_BufInfo* buf = C3D_GetBufInfo();
		BufInfo_Init(buf);
		BufInfo_Add(buf, m->vertices, VERT_SIZE, 2, 0x10);
		C3D_DrawElements(GPU_TRIANGLES, (int)m->washCount, C3D_UNSIGNED_SHORT, m->wash);
		drawCalls++;
	}
	if (begun) layEnd();
}

// WaterMaterialRenderer: nearly clear, with a pattern moving over it, and solid in the distance.
#define WATER_NEAR 20.8f // in tiles from the eye
#define WATER_FAR 52.0f
static void drawWater(void) {
	if (!waterShown()) return;
	bool begun = false;
	int textureHere = -1;
	for (u32 i = 0; i < chunkCount; i++) {
		const Chunk* c = &chunks[i];
		if (!c->seen || !c->runCount || c->runs[c->runCount - 1].texture < MESH_WATER || C3D_GetCmdBufUsage() > CMDBUF_LIMIT) continue;
		if (!begun) {
			begun = true;
			layBegin();
			C3D_DepthTest(true, GPU_GEQUAL, GPU_WRITE_ALL);
			rippleStage();
			C3D_TexEnv* env = C3D_GetTexEnv(1);
			C3D_TexEnvInit(env);
			C3D_TexEnvSrc(env, C3D_Both, GPU_PREVIOUS, GPU_CONSTANT, 0);
			C3D_TexEnvFunc(env, C3D_Both, GPU_ADD);
			C3D_TexEnvScale(env, C3D_RGB, GPU_TEVSCALE_2);
			C3D_TexEnvColor(env, 0x1A261A1Au);
			C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_haze, 1.0f / (WATER_FAR - WATER_NEAR), -WATER_NEAR / (WATER_FAR - WATER_NEAR), 0, 0);
		}
		// The pattern repeats with every square, so each starts anew.
		const MeshChunk* m = &mesh.chunks[i];
		C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_place, 1.0f / 1024.0f, 1.0f / 1024.0f, -(float)(m->sector % MESH_SECTOR_GRID), -(float)(m->sector / MESH_SECTOR_GRID));
		drawRun.chunk = c;
		drawRun.bound = false;
		for (u32 r = 0; r < c->runCount; r++) {
			const MeshRun* run = &c->runs[r];
			if (run->texture < MESH_WATER || !(c->seen >> run->cell & 1)) continue;
			if (run->texture != textureHere) {
				drawRunEnd();
				textureHere = run->texture;
				C3D_TexEnv* env = C3D_GetTexEnv(2);
				C3D_TexEnvInit(env);
				C3D_TexEnvSrc(env, C3D_Both, GPU_CONSTANT, GPU_PREVIOUS, GPU_PRIMARY_COLOR);
				C3D_TexEnvFunc(env, C3D_Both, GPU_INTERPOLATE);
				C3D_TexEnvColor(env, waterColour(textureHere - MESH_WATER));
			}
			drawRunAdd(run->start, run->count);
		}
		drawRunEnd();
	}
	if (begun) layEnd();
}

// ---- under people ----

#define DISC_RINGS 3
#define DISC_VERTICES 1536
#define DISC_BIAS 0.4f // tiles towards the eye, so that uneven ground does not hide it

static u8* discVertices = NULL;
static u16* discIndices = NULL;
static int discStart[5], discCount[5]; // by size, from 1
static int discUsed = 0, discsDrawn = 0;
static const int DISC_SEGMENTS[5] = {9, 12, 15, 18, 21};

// A fan in the middle and two bands around it. Each has corners of its own, since each is of one strength.
static void discInit(void) {
	discVertices = linearAlloc(DISC_VERTICES * VERT_SIZE);
	int total = 0;
	for (int s = 0; s < 5; s++) total += DISC_SEGMENTS[s] * 15;
	discIndices = linearAlloc((size_t)total * 2);
	if (!discVertices || !discIndices) return;
	u16* out = discIndices;
	for (int s = 0; s < 5; s++) {
		int n = DISC_SEGMENTS[s];
		discStart[s] = (int)(out - discIndices);
		for (int i = 0; i < n; i++) {
			int j = (i + 1) % n;
			*out++ = 0;
			*out++ = (u16)(1 + j);
			*out++ = (u16)(1 + i);
			for (int band = 0; band < 2; band++) {
				int in = 1 + n + band * 2 * n, over = in + n;
				*out++ = (u16)(in + i);
				*out++ = (u16)(in + j);
				*out++ = (u16)(over + j);
				*out++ = (u16)(in + i);
				*out++ = (u16)(over + j);
				*out++ = (u16)(over + i);
			}
		}
		discCount[s] = n * 15;
	}
	GSPGPU_FlushDataCache(discIndices, (u32)total * 2);
}

static void discVertex(u8** at, const s16* p, u32 colour) {
	memcpy(*at, p, 6);
	memset(*at + 6, 0, 2);
	memcpy(*at + 8, &colour, 4);
	*at += VERT_SIZE;
}

// ShadowModelList.getOrCreateShadow, for someone on the ground.
static void drawDisc(const NetNpc* n, const NpcDef* d, int size, float limit) {
	const NpcModel* m = n->hasModel ? findNpcModel(n->modelKey) : NULL;
	if (!m || !n->placed || n->crowded || (d && d->noShadow) || C3D_GetCmdBufUsage() > CMDBUF_LIMIT) return;
	float px = n->viewX - targetX, pz = -n->viewY - targetZ;
	if (sqrtf(px * px + pz * pz) > limit) return;
	float middle = standHeight(net.plane, n->viewX, n->viewY);
	if (!sphereVisible(n->viewX, middle, -n->viewY, size * 0.75f)) return;
	int kind = (size < 1 ? 1 : size > 5 ? 5 : size) - 1, segments = DISC_SEGMENTS[kind], count = 1 + segments * 5;
	if (discUsed + count > DISC_VERTICES) return;

	const s16* reach = n->pose && n->poseKey == m->key && n->pose != m->restPose ? (const s16*)(const void*)(n->pose - 16) : m->restReach;
	int half = size * 64 - 1, minX = -half, maxX = half, minZ = -half, maxZ = half, angle = (int)n->viewAngle & 2047;
	const SeqDef* a = n->seqId != -1 && n->seqDelay == 0 && seqHere(n->seqId) ? anim_get_seq(n->seqId) : NULL;
	if (a && a->stretches) {
		if (angle > 1664 || angle < 384) minZ -= 128;
		if (angle > 1152 && angle < 1920) maxX += 128;
		if (angle > 640 && angle < 1408) maxZ += 128;
		if (angle > 128 && angle < 896) minX -= 128;
	}
	if (reach[0] > minX) minX = reach[0];
	if (reach[1] < maxX) maxX = reach[1];
	if (reach[2] > minZ) minZ = reach[2];
	if (reach[3] < maxZ) maxZ = reach[3];
	float wide = (maxX - minX) / 256.0f, deep = (maxZ - minZ) / 256.0f, midX = (minX + maxX) / 2.0f, midZ = (minZ + maxZ) / 2.0f;
	float turn = 2.0f * (float)M_PI / 2048.0f, s = sinf(n->viewAngle * turn), c = cosf(n->viewAngle * turn);

	static const int RADIUS[DISC_RINGS] = {64, 96, 128};
	s16 at[1 + 3 * 21][3];
	for (int i = 0; i < 1 + DISC_RINGS * segments; i++) {
		float x = midX, z = midZ;
		if (i) {
			float round = (float)((i - 1) % segments) * 2.0f * (float)M_PI / (float)segments;
			int r = RADIUS[(i - 1) / segments];
			x += sinf(round) * r * wide;
			z += cosf(round) * r * deep;
		}
		float east = n->viewX * 128.0f + x * c + z * s, north = n->viewY * 128.0f + z * c - x * s;
		at[i][0] = (s16)lrintf(east);
		at[i][1] = (s16)lrintf(-128.0f * standHeight(net.plane, east / 128.0f, north / 128.0f));
		at[i][2] = (s16)lrintf(north);
	}
	u32 colours[DISC_RINGS];
	int inner = d ? d->shadowInner : -96, outer = d ? d->shadowOuter : -16, first = d ? d->shadowColour1 : 0, last = d ? d->shadowColour2 : 0;
	for (int k = 0; k < DISC_RINGS; k++) {
		int w = (k * 256 + 128) / 3, i = 256 - w, clear = (outer * w + inner * i) >> 8 & 255;
		int hsl = ((((first & 127) * i + (last & 127) * w) & 0x7F00) + ((i * (first & 0x380) + w * (last & 0x380)) & 0x38000) + ((w * (last & 0xFC00) + (first & 0xFC00) * i) & 0xFC0000)) >> 8;
		u32 rgb = world.palette[hsl & 0xFFFF];
		colours[k] = (rgb >> 16 & 255) | (rgb & 0xFF00) | (rgb & 255) << 16 | (u32)(255 - clear) << 24;
	}
	u8 *start = discVertices + discUsed * VERT_SIZE, *out = start;
	discVertex(&out, at[0], colours[0]);
	for (int k = 0; k < DISC_RINGS; k++)
		for (int edge = k ? 0 : 1; edge < 2; edge++)
			for (int i = 0; i < segments; i++) discVertex(&out, at[1 + (k - 1 + edge) * segments + i], colours[k]);
	GSPGPU_FlushDataCache(start, (u32)(out - start));
	discUsed += count;
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, start, VERT_SIZE, 2, 0x10);
	C3D_DrawElements(GPU_TRIANGLES, discCount[kind], C3D_UNSIGNED_SHORT, discIndices + discStart[kind]);
	drawCalls++;
	discsDrawn++;
}

// Before the people themselves, who then cover what is behind them.
static void drawDiscs(const C3D_Mtx* mvp, float limit) {
	discUsed = discsDrawn = 0;
	if (!discVertices || !discIndices || shadowsOff || !prefs[PREF_CHARACTER_SHADOWS]) return;
	// Moves the depth, and nothing else, a little towards the eye. The last part of the third row is all of the depth
	// there is from the eye to the furthest plane.
	C3D_Mtx nearer = *mvp;
	nearer.r[2].w += depthFalls * DISC_BIAS / SKY_FAR;
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &nearer);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
	C3D_CullFace(GPU_CULL_NONE);
	if (!selfHidden) drawDisc(&net.self, NULL, net.looks[NET_SELF_ID].size, limit);
	for (int i = 0; i < net.playerCount; i++) drawDisc(&net.players[i], NULL, net.looks[net.players[i].index].size, limit);
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcHere(net.npcs[i].type) ? npcShown(net.npcs[i].type) : NULL;
		if (d) drawDisc(&net.npcs[i], d, d->size, limit);
	}
	C3D_CullFace(GPU_CULL_BACK_CCW);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, mvp);
}
