// Shadows of scenery and people, and what is under water: that they are there, that they can be switched off, that they
// follow what changes, and what they cost.

static int shadowsWaiting(void) {
	int waiting = shadowJob.on;
	for (int i = 0; i < GROUND_SQUARES; i++) waiting += (!shadowSquares[i].known || shadowSquares[i].stale) && squareDistance(i) <= fminf(RADII[radiusIndex] + SHADOW_AHEAD, SHADOW_FURTHEST);
	return waiting;
}

static long shadowSettle(void) {
	long since = nowMs();
	for (int i = 0; i < 400 && shadowsWaiting(); i++) gameFrames(50);
	return nowMs() - since;
}

static long laidShot(u8* out, bool noShadows, bool noWater) {
	shadowsOff = noShadows;
	waterOff = noWater;
	gameFrames(120);
	captureTop(out);
	shadowsOff = waterOff = false;
	return 0;
}

static long shotsDiffer(const u8* a, const u8* b) {
	long changed = 0;
	for (int i = 0; i < gameBytes(); i += 3) changed += abs(a[i] - b[i]) + abs(a[i + 1] - b[i + 1]) + abs(a[i + 2] - b[i + 2]) > 24;
	return changed;
}

static bool shadowPlace(const char* name, int x, int y, float turn, int tilt, float near, int least, int leastWater) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d 0", x, y);
	overCommand(command, 3000);
	for (int i = 0; i < 200 && (mapThread || !mapLoaded); i++) gameFrames(100);
	float asked = pitch, askedZoom = zoom, askedYaw = yaw;
	pitch = tilt * CAMERA_TURN;
	zoom = near;
	yaw = turn;
	gameFrames(500);
	long settled = shadowSettle();
	u8 *with = malloc(FB_BYTES * 3), *without = with + FB_BYTES, *dry = without + FB_BYTES;
	if (!with) return false;
	laidShot(with, false, false);
	long draws = drawCalls, laid = shadowsDrawn;
	int discs = discsDrawn;
	float gpu = C3D_GetDrawingTime();
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_lay_%s.bmp", name);
	writeBmp(path, with, gameOnBottom ? 320 : 400);
	laidShot(without, true, false);
	laidShot(dry, false, true);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_lay_%s_off.bmp", name);
	writeBmp(path, dry, gameOnBottom ? 320 : 400);
	long shaded = shotsDiffer(with, without), watered = shotsDiffer(with, dry);
	int known = 0, slots = 0;
	for (int i = 0; i < GROUND_SQUARES; i++) known += shadowSquares[i].known;
	for (int i = 0; i < SHADOW_SLOTS; i++) slots += shadowUsers[i] >= 0;
	fprintf(testOut, "laid %s shaded=%ld watered=%ld squares=%d slots=%d drawn=%ld discs=%d settle_ms=%ld made=%ld same=%ld step_max=%.1f step_sum=%.0f draws=%ld gpu=%.1f cmd=%.3f heap_kb=%d\n",
		name, shaded, watered, known, slots, laid, discs, settled, shadowsMade, shadowsSame, shadowMsMax, shadowMsSum, draws, gpu, C3D_GetCmdBufUsage(), (int)(mallinfo().uordblks >> 10));
	fflush(testOut);
	shadowMsMax = shadowMsSum = 0;
	shadowsMade = shadowsSame = 0;
	free(with);
	pitch = asked;
	zoom = askedZoom;
	yaw = askedYaw;
	return shaded >= least && watered >= leastWater;
}

// Takes away the nearest thing with a shadow, and puts it back. The picture has to change and change back.
static bool shadowFollows(void) {
	shadowSettle();
	int px = (int)(targetX + mapShiftX), py = (int)(mapShiftY - targetZ), best = -1, near = 1 << 30;
	for (u32 i = 0; i < mesh.objectCount; i++) {
		const MeshObject* o = &mesh.objects[i];
		int d = (o->x - px) * (o->x - px) + (o->y - py) * (o->y - py);
		if (!o->casts || o->more || o->layer != 2 || o->level != 0 || o->count < 60 || d >= near || (o->x & 7) > 4 || (o->y & 7) > 4 || alreadyHidden(o)) continue;
		best = (int)i;
		near = d;
	}
	if (best < 0) return false;
	const MeshObject* o = &mesh.objects[best];
	int square = (o->y >> 3) * MESH_SECTOR_GRID + (o->x >> 3);
	u32 before = shadowSquares[square].hash;
	waitForGpu();
	hideObject(o);
	shadowsTouch(o->x, o->y);
	long took = shadowSettle();
	u32 gone = shadowSquares[square].hash;
	for (int i = 0; i < hiddenCount; i++) if (hiddenObjects[i].object == o) {
		waitForGpu();
		restoreHidden(i);
	}
	shadowsTouch(o->x, o->y);
	shadowSettle();
	u32 after = shadowSquares[square].hash;
	fprintf(testOut, "laid follows object=%d at=%d,%d before=%08lx gone=%08lx after=%08lx took_ms=%ld\n", o->id, o->x, o->y, (unsigned long)before, (unsigned long)gone, (unsigned long)after, took);
	return before && before != gone && before == after;
}

// The rows on the graphics page, by tapping them. What is drawn has to follow each time.
static bool shadowSettings(void) {
	overCommand("tele 3239 3246 0", 3000);
	shadowSettle();
	bool came = opensPage(TAB_OPTIONS, WIDGET_GRAPHICS, PAGE_GRAPHICS, AUTOTEST_DIR "autotest_lay_page.bmp");
	int wrong = 0;
	for (int choice = 0; choice < 4; choice++) {
		tapSetting(5, choice);
		gameFrames(200);
		wrong += settingValue(5) != choice || (discsDrawn > 0) != (choice & 1) || (shadowsDrawn > 0) != (choice >> 1);
	}
	for (int choice = 0; choice < 2; choice++) {
		tapSetting(6, choice);
		gameFrames(200);
		wrong += settingValue(6) != choice || waterShown() != choice;
	}
	bool went = pageGoes(GRAPHICS_SCREEN);
	fprintf(testOut, "laid settings came=%d wrong=%d went=%d\n", came, wrong, went);
	return came && !wrong && went;
}

static bool shadowTest(void) {
	overHome();
	fprintf(testOut, "laid ready=%d water=%d map_ms=%ld vram_kb=%lu linear_kb=%lu\n", shadowsReady, waterReady, shadowMapMs, (unsigned long)(vramSpaceFree() >> 10), (unsigned long)(linearSpaceFree() >> 10));
	bool castle = shadowPlace("castle", 3222, 3222, 0, 220, 12, 4000, 0);
	bool follows = shadowFollows();
	bool river = shadowPlace("river", 3239, 3246, 0, 260, 10, 1000, 2000);
	bool beach = shadowPlace("beach", 2912, 3141, 0, 200, 12, 1000, 2000);
	bool close = shadowPlace("close", 3221, 3219, 2.4f, 160, 4, 1000, 0);
	bool market = shadowPlace("market", 3165, 3476, 0, 220, 12, 400, 0);
	bool varrock = shadowPlace("varrock", 3213, 3424, 0.8f, 220, 14, 1000, 0);
	bool settings = shadowSettings();
	overCommand("tele 3222 3218 0", 5000);
	fprintf(testOut, "laid castle=%d follows=%d river=%d beach=%d close=%d market=%d varrock=%d settings=%d damage=%ld\n", castle, follows, river, beach, close, market, varrock, settings, meshCorrupt);
	return settings && shadowsReady && waterReady && castle && follows && river && beach && close && market && varrock && meshCorrupt == 0;
}
