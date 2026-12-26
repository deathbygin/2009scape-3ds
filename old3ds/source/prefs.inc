// The original's graphics options, which its own screen changes. Those that mean nothing here, such as smooth
// edges, are only remembered.

#define PREFS_FILE AUTOTEST_DIR "graphics_old2.txt" // not the usual version's, whose choices are too much for this one
enum { PREF_BRIGHTNESS = 1, PREF_LEVELS = 2, PREF_ROOFS = 3, PREF_DECOR = 5, PREF_FLICKER = 8, PREF_CHARACTER_SHADOWS = 10, PREF_SCENERY_SHADOWS = 11, PREF_LAMPS = 12, PREF_WATER = 14, PREF_FOG = 15, PREF_NO_ROOFS_GONE = 21, PREF_VIEW = 22 }; // the last is ours: one more than the view distance chosen

static int prefs[PREF_COUNT] = {[1] = 3, [2] = 1, [3] = 1, [5] = 0, [6] = 1, [7] = 1, [8] = 1, [9] = 1, [10] = 0, [11] = 0, [12] = 0, [14] = 0, [15] = 1}; // small plants and the shadows of people are off at first. Those of scenery, clear water and lamps are not in this version
static int brightnessShown = 3; // what everything on screen was coloured with

static MapDetail detailWanted(void) {
	return (MapDetail){false, false, modeIndex == 0};
}

static bool detailChanged(void) { // only what is missing matters: what is there and not wanted is just not drawn
	MapDetail want = detailWanted();
	return (want.sea && !mapDetail.sea) || (want.shadows && !mapDetail.shadows) || (want.decor && !mapDetail.decor);
}

static double brightnessPower(int brightness) {
	return 1.0 - brightness * 0.1;
}

static void prefsLoad(void) {
	FILE* f = fopen(PREFS_FILE, "r");
	int which, value;
	while (f && fscanf(f, "%d %d", &which, &value) == 2) if (which > 0 && which < PREF_COUNT && value >= 0 && value < 8) prefs[which] = value;
	if (f) fclose(f);
	if (prefs[PREF_BRIGHTNESS] < 1 || prefs[PREF_BRIGHTNESS] > 4) prefs[PREF_BRIGHTNESS] = 3;
	prefs[PREF_WATER] = prefs[PREF_SCENERY_SHADOWS] = prefs[PREF_LAMPS] = 0;
	prefs[PREF_NO_ROOFS_GONE] = 0; // the original does not keep this one
	brightnessShown = prefs[PREF_BRIGHTNESS];
	modeIndex = !prefs[PREF_DECOR];
	if (prefs[PREF_VIEW] > 0 && prefs[PREF_VIEW] <= RADIUS_COUNT) radiusIndex = prefs[PREF_VIEW] - 1;
}

static void prefsSave(void) {
	prefs[PREF_DECOR] = modeIndex == 0;
	FILE* f = fopen(PREFS_FILE, "w");
	if (!f) return;
	for (int i = 1; i < PREF_COUNT; i++) fprintf(f, "%d %d\n", i, prefs[i]);
	fclose(f);
}

static int prefsScript(int which, int value) {
	if (which < 1 || which >= PREF_COUNT) return 0;
	prefs[PREF_DECOR] = modeIndex == 0;
	if (value < 0) return prefs[which];
	if (which == PREF_BRIGHTNESS) value = value < 1 ? 1 : value > 4 ? 4 : value;
	else if (which != 11 && which != 16) value = value == 1;
	if (which == PREF_WATER || which == PREF_SCENERY_SHADOWS || which == PREF_LAMPS) value = 0; // too much for this console
	if (value == prefs[which]) return value;
	prefs[which] = value;
	if (which == PREF_DECOR) modeIndex = !value;
	roofStale = true;
	panelDirty = true;
	prefsSave();
	return value;
}

// Those with a texture have something else there, which their spare number tells. across has those when they are kept apart.
static void recolour(const u8* table, u8* first, size_t count, size_t step, const s16* across) {
	for (size_t i = 0; i < count; i++, first += step) {
		if ((across ? across[i] : ((const s16*)first)[-1]) & 1) continue;
		first[0] = table[first[0]];
		first[1] = table[first[1]];
		first[2] = table[first[2]];
	}
}

// Brightness is a power that every colour is raised to, so what is already coloured can be changed in place. Only for
// the start of a frame, when the GPU is idle, and not while another thread is using the colours.
static void texturesRelight(void);

static void brightnessUpdate(void) {
	if (brightnessShown == prefs[PREF_BRIGHTNESS] || mapThread || bodyJob.state != JOB_IDLE) return;
	u8 table[256] = {0};
	double power = brightnessPower(prefs[PREF_BRIGHTNESS]) / brightnessPower(brightnessShown);
	for (int i = 1; i < 256; i++) {
		int v = (int)(pow((i + 0.5) / 256.0, power) * 256.0);
		table[i] = (u8)(v > 255 ? 255 : v < 1 ? 1 : v);
	}
	brightnessShown = prefs[PREF_BRIGHTNESS];
	terrain_build_palette(world.palette, brightnessPower(brightnessShown));
	for (u32 i = 0; i < mesh.chunkCount; i++) recolour(table, mesh.chunks[i].vertices + 8, mesh.chunks[i].vertexCount, MESH_VERTEX_SIZE, NULL);
#ifdef OLD3DS
	if (mesh.pool) GSPGPU_FlushDataCache(mesh.pool, meshReach());
#else
	if (mesh.pool) GSPGPU_FlushDataCache(mesh.pool, mesh.poolUsed);
#endif
	for (int i = 0; i < dynamicCount; i++) recolour(table, dynamicObjects[i].vertices + 8, dynamicObjects[i].vertexCount, MESH_VERTEX_SIZE, NULL);
	GSPGPU_FlushDataCache(dynamicPool, (u32)dynamicUsed);
	for (int k = 0; k < 2; k++) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->modelCount; i++) {
			if (s->models[i].colours) recolour(table, s->models[i].colours, s->models[i].cornerCount, 4, s->models[i].across);
			s->models[i].posed = -1;
		}
	}
	for (int i = 0; i < npcModelCount; i++) {
		NpcModel* m = &npcModels[i];
		if (!m->indexCount) continue;
		recolour(table, m->colours, m->cornerCount, 4, m->across);
		recolour(table, m->restPose + 8, m->cornerCount, MESH_VERTEX_SIZE, NULL);
	}
	texturesRelight();
	npcModelResetWanted = true; // which drops every pose made with the old colours
	for (int i = 0; i < ICON_CACHE_SIZE; i++) iconCache[i].id = -1;
	meshHashLater();
	panelDirty = true;
}
