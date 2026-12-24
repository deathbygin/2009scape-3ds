// Textures on the ground and on scenery: that they are made, that they show, that the moving ones move, and that nothing
// else on screen changes with them.

static long textureShot(u8* out, bool off) {
	texturesOff = off;
	gameFrames(100);
	captureTop(out);
	texturesOff = false;
	long sum = 0;
	for (int i = 0; i < gameBytes(); i++) sum += out[i];
	return sum / gameBytes();
}

static bool texturePlace(const char* name, int x, int y, int plane, float turn, int tilt, float near, int least) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d %d", x, y, plane);
	overCommand(command, 3000);
	for (int i = 0; i < 200 && (mapThread || !mapLoaded); i++) gameFrames(100); // the last map is still shown until then
	float asked = pitch, askedZoom = zoom, askedYaw = yaw;
	pitch = tilt * CAMERA_TURN;
	zoom = near;
	yaw = turn;
	gameFrames(1500);
	u8 *with = malloc(FB_BYTES * 3), *without = with + FB_BYTES, *later = without + FB_BYTES; // not set aside for good, since memory is short
	if (!with) return false;
	long missing = texturesMissing, switches = textureSwitches;
	long bright = textureShot(with, false);
	missing = texturesMissing - missing;
	switches = textureSwitches - switches;
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_tex_%s.bmp", name);
	writeBmp(path, with, gameOnBottom ? 320 : 400);
	textureShot(later, false);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_tex_%s2.bmp", name);
	writeBmp(path, later, gameOnBottom ? 320 : 400);
	long plain = textureShot(without, true), changed = 0;
	for (int i = 0; i < gameBytes(); i += 3) changed += abs(with[i] - without[i]) + abs(with[i + 1] - without[i + 1]) + abs(with[i + 2] - without[i + 2]) > 6;
	u32 runs = 0;
	for (u32 i = 0; i < chunkCount; i++) runs += chunks[i].runCount;
	fprintf(testOut, "texture %s changed=%ld light=%ld/%ld runs=%lu switches=%ld missing=%ld draws=%lu cmd=%.3f heap_kb=%d\n", name, changed, bright, plain, (unsigned long)runs, switches, missing, (unsigned long)drawCalls, C3D_GetCmdBufUsage(), (int)(mallinfo().uordblks >> 10));
	fflush(testOut);
	free(with);
	pitch = asked;
	zoom = askedZoom;
	yaw = askedYaw;
	return changed >= least && missing == 0 && labs(bright - plain) < 25;
}

// A cape of lava, worn and in the bag, and logs with sparkles in the bag and on the ground.
static bool textureItems(void) {
	overCommand("empty", 800);
	overCommand("item 6570 1", 500);
	overCommand("item 1513 2", 500);
	overCommand("item 1277 1", 900);
	openTab(TAB_BAG);
	gameFrames(1500);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_tex_bag.bmp");
	for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) == 6570) pressBag(i);
	gameFrames(2500);
	bool worn = false;
	for (int i = 0; i < 14; i++) worn |= wornItemAt(i) == 6570;
	int textured = 0;
	for (int i = 0; i < npcModelCount; i++) textured += npcModels[i].pieceCount > 1;
	openTab(TAB_WORN);
	gameFrames(1500);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_tex_worn.bmp");
	float asked = pitch, askedZoom = zoom, askedYaw = yaw;
	pitch = 160 * CAMERA_TURN;
	zoom = 2.5f;
	char path[80];
	for (int i = 0; i < 4; i++) {
		yaw = (float)i * (float)M_PI / 2;
		gameFrames(700);
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_tex_cape%d.bmp", i);
		capture(GFX_TOP, path);
	}
	pitch = asked;
	zoom = askedZoom;
	yaw = askedYaw;
	fprintf(testOut, "texture items worn=%d textured_models=%d\n", worn, textured);
	return worn && textured > 0;
}

// The brightest setting and back: the world and the textures have to follow each other.
static bool textureBrightness(void) {
	u8* shot = malloc(FB_BYTES);
	if (!shot) return false;
	int was = prefs[PREF_BRIGHTNESS];
	long light[3];
	for (int i = 0; i < 3; i++) {
		prefs[PREF_BRIGHTNESS] = i == 1 ? 4 : i == 0 ? 1 : was;
		for (int k = 0; k < 200 && (brightnessShown != prefs[PREF_BRIGHTNESS] || texturesFresh < textureCount); k++) gameFrames(100);
		light[i] = textureShot(shot, false);
		if (i < 2) writeBmp(i ? AUTOTEST_DIR "autotest_tex_light.bmp" : AUTOTEST_DIR "autotest_tex_dark.bmp", shot, 400);
	}
	fprintf(testOut, "texture brightness dark=%ld light=%ld usual=%ld\n", light[0], light[1], light[2]);
	free(shot);
	return light[0] < light[2] && light[2] <= light[1] && light[0] < light[1];
}

static bool textureTest(void) {
	overHome();
	int made = 0, broken = 0;
	for (int i = 0; i < textureCount; i++) {
		made += gameTextures[i].made;
		broken += !gameTextures[i].filled;
	}
	fprintf(testOut, "textures count=%d made=%d broken=%d make_ms=%ld load_ms=%ld read_ms=%ld vram_kb=%lu linear_kb=%lu\n", textureCount, made, broken, texturesMakeMs, texturesLoadMs, texturesReadMs, (unsigned long)(vramSpaceFree() >> 10), (unsigned long)(linearSpaceFree() >> 10));
	bool items = textureItems();
	bool river = texturePlace("river", 3239, 3252, 0, 0, 220, 9, 2000);
	bool relit = textureBrightness();
	bool castle = texturePlace("castle", 3222, 3218, 0, 0, 180, 9, 200);
	bool falador = texturePlace("falador", 2965, 3380, 0, 0, 220, 9, 800);
	bool fall = texturePlace("waterfall", 2511, 3466, 0, 0, 150, 9, 2000);
	bool pool = texturePlace("pool", 2761, 3476, 0, 0, 220, 6, 1000), arena = texturePlace("arena", 3356, 3314, 0, (float)M_PI, 300, 7, 500);
	bool varrock = texturePlace("varrock", 3213, 3424, 0, 0, 220, 9, 200);
	overCommand("tele 3222 3218 0", 5000);
	fprintf(testOut, "textures items=%d relit=%d river=%d castle=%d falador=%d waterfall=%d pool=%d arena=%d varrock=%d damage=%ld\n", items, relit, river, castle, falador, fall, pool, arena, varrock, meshCorrupt);
	return textureCount > 0 && made == textureCount && broken == 0 && items && relit && river && castle && falador && fall && pool && arena && varrock && meshCorrupt == 0;
}
