// Light, fog and lamps: that each place has its own, that lamps light what is around them, and what it all costs.

static double lightGpuMs(void) {
	double sum = 0;
	for (int i = 0; i < 20; i++) {
		gameFrames(17);
		sum += C3D_GetDrawingTime();
	}
	return sum / 20;
}

static long lightChanged(const u8* a, const u8* b) {
	long changed = 0;
	for (int i = 0; i < gameBytes(); i += 3) changed += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]) + abs(a[i + 2] - b[i + 2]) > 6;
	return changed;
}

static bool lightPlace(const char* name, int x, int y, int plane, float turn, int tilt, float near, int lamps, bool other) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d %d", x, y, plane);
	overCommand(command, 3000);
	for (int i = 0; i < 200 && (mapThread || !mapLoaded); i++) gameFrames(100);
	float asked = pitch, askedZoom = zoom, askedYaw = yaw;
	pitch = tilt * CAMERA_TURN;
	zoom = near;
	yaw = turn;
	gameFrames(8000); // for the light of the place to be all there
	u8 *with = malloc(FB_BYTES * 2), *without = with + FB_BYTES;
	if (!with) return false;
	lampsStill = true;
	gameFrames(200);
	captureTop(with);
	double lit = lightGpuMs();
	int seen = shownLampCount, drawn = (int)lampsDrawn;
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_light_%s.bmp", name);
	writeBmp(path, with, gameOnBottom ? 320 : 400);
	lampsOff = true;
	gameFrames(200);
	captureTop(without);
	double dark = lightGpuMs();
	long byLamps = lightChanged(with, without);
	airOff = true;
	gameFrames(200);
	captureTop(without);
	double plain = lightGpuMs();
	long all = lightChanged(with, without);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_light_%s0.bmp", name);
	writeBmp(path, without, gameOnBottom ? 320 : 400);
	lampsOff = airOff = lampsStill = false;
	fprintf(testOut, "light %s lamps=%d of %d bound=%d by_lamps=%ld by_all=%ld tint=%.2f,%.2f,%.2f fog=%06lx from=%.1f to=%.1f sun=%d,%d gpu=%.1f/%.1f/%.1f cpu=%.1f cmd=%.3f linear_kb=%lu\n", name, seen, worldLights ? worldLights->count : -1, drawn, byLamps, all, airNow.light.r, airNow.light.g, airNow.light.b,
		(unsigned long)skyColour() >> 8, fogNear, fogEnd, shadowLight[0], shadowLight[1], lit, dark, plain, C3D_GetProcessingTime(), C3D_GetCmdBufUsage(), (unsigned long)(linearSpaceFree() >> 10));
	fflush(testOut);
	free(with);
	pitch = asked;
	zoom = askedZoom;
	yaw = askedYaw;
	return seen >= lamps && (!lamps || byLamps > 300) && (!other || all > 20000);
}

// The bottom of the sea, with and without the light and water over it, and that the light moves.
static bool seaPlace(const char* name, int x, int y, float turn, int tilt, float near) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d 0", x, y);
	overCommand(command, 3000);
	for (int i = 0; i < 200 && (mapThread || !mapLoaded); i++) gameFrames(100);
	float asked = pitch, askedZoom = zoom, askedYaw = yaw;
	pitch = tilt * CAMERA_TURN;
	zoom = near;
	yaw = turn;
	gameFrames(4000);
	u8 *with = malloc(FB_BYTES * 2), *other = with + FB_BYTES;
	if (!with) return false;
	captureTop(with);
	u32 washed = 0;
	for (u32 i = 0; i < mesh.chunkCount; i++) washed += mesh.chunks[i].washCount;
	double gpu = lightGpuMs();
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_sea_%s.bmp", name);
	writeBmp(path, with, gameOnBottom ? 320 : 400);
	bottomOff = true;
	gameFrames(100);
	captureTop(other);
	double without = lightGpuMs();
	long changed = lightChanged(with, other);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_sea_%s0.bmp", name);
	writeBmp(path, other, gameOnBottom ? 320 : 400);
	bottomOff = false;
	fprintf(testOut, "sea %s changed=%ld washed=%lu draws=%d gpu=%.1f/%.1f cmd=%.3f map_kb=%lu\n", name, changed, (unsigned long)washed / 3, (int)drawCalls, gpu, without, C3D_GetCmdBufUsage(), (unsigned long)(mesh.poolUsed >> 10));
	fflush(testOut);
	free(with);
	pitch = asked;
	zoom = askedZoom;
	yaw = askedYaw;
	return changed > 300;
}

static bool seaFocusTest(void) {
	overHome();
	bool ok = seaPlace("river", 3236, 3215, 0, 260, 9);
	ok &= seaPlace("draynor", 3088, 3228, 0, 260, 9);
	ok &= seaPlace("harmless", 3678, 2960, 0, 260, 10);
	ok &= seaPlace("swamp", 3440, 3345, 0, 260, 10);
	ok &= seaPlace("waterbirth", 2548, 3758, 0, 260, 10);
	ok &= seaPlace("karamja", 2925, 3178, 0, 200, 12);
	ok &= seaPlace("shore", 3087, 3228, 0, 330, 5);
	ok &= seaPlace("shorefar", 3087, 3232, 0, 180, 14);
	ok &= seaPlace("beach", 2920, 3174, 1.57f, 260, 8);
	overCommand("tele 3222 3218 0", 5000);
	return ok && meshCorrupt == 0;
}

// The strength of the lamps on screen, over a few seconds.
static bool lampsFlicker(bool still) {
	int low = 1 << 30, high = 0;
	long changes = 0, before = -1;
	lampsStill = still;
	for (int i = 0; i < 60; i++) {
		gameFrames(50);
		u8* shot = (u8*)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
		long sum = 0;
		for (int k = 0; k < FB_BYTES; k += 7) sum += shot[k];
		if (before >= 0 && labs(sum - before) > 300) changes++;
		before = sum;
		if (sum < low) low = (int)sum;
		if (sum > high) high = (int)sum;
	}
	lampsStill = false;
	fprintf(testOut, "flicker still=%d low=%d high=%d changes=%ld of 60\n", still, low, high, changes);
	return changes > 20;
}

static bool lightFocusTest(void) {
	overCommand("tele 3208 3220 0", 6000);
	for (int i = 0; i < 200 && (mapThread || !mapLoaded); i++) gameFrames(100);
	gameFrames(5000);
	lampsFlicker(true);
	bool flickers = lampsFlicker(false);
	overHome();
	bool ok = lightPlace("castle", 3208, 3220, 0, 0, 220, 9, 2, false);
	ok &= lightPlace("falador", 2965, 3380, 0, 0, 170, 12, 0, false);
	ok &= lightPlace("canifis", 3494, 3483, 0, 0, 170, 12, 1, true);
	ok &= lightPlace("desert", 3304, 3120, 0, 0, 170, 12, 0, true);
	ok &= lightPlace("barrows", 3565, 3297, 0, 0, 170, 12, 0, true);
	ok &= lightPlace("taverley", 2884, 9798, 0, 0, 200, 12, 1, true);
	ok &= lightPlace("tzhaar", 2445, 5170, 0, 0, 200, 12, 0, true);
	ok &= lightPlace("varrock", 3213, 3424, 0, 0, 200, 12, 1, false);
	overCommand("tele 3222 3218 0", 5000);
	return ok && flickers && meshCorrupt == 0;
}
