// Focus tests for what the server shows over the game: overlays, arrows, cutscene cameras and the dark map.

static void overCommand(const char* text, int ms) {
	net_command(&net, text);
	gameFrames(ms);
}

// The server clears both picture places before a character speaks. An axe left in the icon store must not show there,
// even after a change of brightness has emptied the store, and nothing of an earlier message may stay behind.
static bool guideTalkTest(void) {
	overCommand("tele 3232 3230 0", 6000);
	memset(iconCache, 0, sizeof(iconCache));
	for (int i = 0; i < ICON_CACHE_SIZE; i++) iconCache[i].id = -1;
	iconNext = 0;
	ensureIcon(1351, 1);
	bool drawn = findIcon(1351, 1) != NULL;
	iconCache[0].id = -1; // as recolouring for the brightness does
	talkToNamed("Lumbridge Guide");
	for (int t = 0; t < 100 && !dialogActive(); t++) gameFrames(100);
	gameFrames(2000);
	bool spoke = dialogActive() && headShown();
	int tiles = dialogTileCount, box = dialogLoaded ? dialogIface.id : -1;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_guide_talk.bmp");
	dialogPressFirst();
	gameFrames(2500);
	int left = 0;
	for (int i = 0; i < net.pictureCount; i++) if (net.pictures[i].id >> 16 == box) left++;
	fprintf(testOut, "guide_talk drawn=%d spoke=%d box=%d tiles=%d left=%d\n", drawn, spoke, box, tiles, left);
	net_close_modal(&net);
	gameFrames(1000);
	return drawn && spoke && tiles == 0 && left == 0;
}

// The server keeps two places for these, and closing the last one opened leaves the other.
static void overClose(void) {
	overCommand("ov close", 100);
	overCommand("ov shut 4 0", 100);
	overCommand("ov shut 11 0", 100);
	for (int t = 0; t < 30 && (overlayCount > 0 || overlayScreen.pixels); t++) gameFrames(100);
}

static bool overHome(void) {
	overClose();
	overCommand("tele 3222 3218 0", 6000);
	return mapVisible();
}

static bool overOpen(int id) {
	char line[64];
	snprintf(line, sizeof(line), "ov open %d", id);
	net_command(&net, line);
	for (int t = 0; t < 30 && !overlayOpen(id); t++) gameFrames(100);
	for (int t = 0; t < 40 && (overlayDirty || overlayModelsLeft || overlayScreen.later || framesJob.state != JOB_IDLE); t++) gameFrames(50);
	gameFrames(300);
	return overlayOpen(id);
}

// Without 118, 180 and 482, which are left out on the Old 3DS.
static bool overlaysTest(void) {
	static const int IDS[] = {5, 24, 57, 58, 59, 96, 115, 169, 195, 209, 226, 265, 328, 333, 366, 371, 373, 381, 407, 408, 428, 461, 532, 541, 544, 597, 598, 601, 653, 656, 689, 731, 804};
	int count = (int)(sizeof(IDS) / sizeof(IDS[0])), opened = 0, shown = 0, mostParts = 0;
	double slowest = 0;
	overHome();
	unsigned long linearBefore = linearSpaceFree() >> 10;
	for (int i = 0; i < count; i++) {
		overClose();
		overlayDrawMsMax = 0;
		bool open = overOpen(IDS[i]);
		if (overlayDrawMsMax > slowest) slowest = overlayDrawMsMax;
		char path[96];
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_over_%d.bmp", IDS[i]);
		capture(GFX_TOP, path);
		int moving = 0;
		for (int k = 0; k < overlayScreen.itemCount; k++) if (overlayScreen.items[k].live == SCREEN_MOVING) moving++;
		bool any = overlayPicture || overlayFacesShown > 0 || overlayFills > 0;
		opened += open;
		shown += any;
		if (overlayPartCount > mostParts) mostParts = overlayPartCount;
		fprintf(testOut, "  overlay %d open=%d parts=%d fills=%d moving=%d faces=%d textured=%d scale=%d stopped=%d ms=%.0f\n", IDS[i], open, overlayPartCount, overlayFills, moving, overlayFacesShown, overlayRunCount, overlayPartCount ? overlayParts[0].scale : 0, overlayCount ? overlayViews[0].stopped : -1, overlayDrawMsMax);
		fflush(testOut);
	}
	// A text the server changes shows, and nothing is drawn again without a reason.
	overClose();
	overOpen(371);
	long uploads = overlayUploads;
	gameFrames(1500);
	long idle = overlayUploads - uploads;
	overCommand("ov text 371 1 Changed_words", 1500);
	long after = overlayUploads - uploads;
	overClose();
	bool gone = overlayCount == 0 && !overlayScreen.pixels;
	fprintf(testOut, "overlays opened=%d/%d shown=%d idle_uploads=%ld uploads_after_change=%ld closed=%d draw_ms_max=%.1f linear_kb=%lu->%lu connected=%d\n", opened, count, shown, idle, after, gone, slowest, linearBefore, (unsigned long)(linearSpaceFree() >> 10), net.connected);
	return opened == count && shown >= count - 3 && gone && idle == 0 && net.connected;
}

static int overBrightness(void) {
	const u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
	long sum = 0;
	for (int i = 0; i < 240 * 400 * 3; i += 31) sum += fb[i];
	return (int)(sum / (240 * 400 * 3 / 31));
}

static bool fadesTest(void) {
	overHome();
	int plain = overBrightness(), low[2] = {255, 255}, high[2] = {0, 0}, last[2] = {0, 0};
	static const int IDS[2] = {120, 170};
	for (int f = 0; f < 2; f++) {
		char line[64];
		snprintf(line, sizeof(line), "ov open %d", IDS[f]);
		net_command(&net, line);
		for (int t = 0; t < 30 && !overlayOpen(IDS[f]); t++) gameFrames(20);
		fprintf(testOut, "  fade %d:", IDS[f]);
		for (int t = 0; t < 40; t++) {
			int now = overBrightness();
			if (now < low[f]) low[f] = now;
			if (now > high[f]) high[f] = now;
			last[f] = now;
			if (t % 3 == 0) fprintf(testOut, " %d", now);
			if (t == 12) capture(GFX_TOP, f ? AUTOTEST_DIR "autotest_fade_in.bmp" : AUTOTEST_DIR "autotest_fade_out.bmp");
			gameFrames(100);
		}
		fprintf(testOut, "\n");
	}
	overCommand("ov close", 800);
	int back = overBrightness();
	fprintf(testOut, "fades plain=%d to_black=%d..%d end=%d from_black=%d..%d end=%d back=%d\n", plain, high[0], low[0], last[0], low[1], high[1], last[1], back);
	return plain > 30 && low[0] < 18 && last[0] < 18 && high[0] > plain / 2 && low[1] < 18 && last[1] > plain * 3 / 4 && back > plain * 3 / 4;
}

static bool multiTest(void) {
	overHome();
	net_command(&net, "ov at 7 745"); // read in the background here, so how long it takes is measured
	const long asked = nowMs();
	for (int t = 0; t < 100 && !overlayOpen(745); t++) gameFrames(50);
	const long opened = nowMs() - asked;
	net_command(&net, "ov show 745 1 0");
	for (int t = 0; t < 60 && !overlayPicture; t++) gameFrames(50);
	fprintf(testOut, "multi opened_ms=%ld shown_ms=%ld sending=%d at=%d last=%d\n", opened, nowMs() - asked - opened, overlaySending.on, overlaySending.at, overlaySending.last);
	bool open = overlayOpen(745), icon = overlayPicture;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_over_745.bmp");
	const OverlayPart p = overlayParts[0];
	overOpen(371);
	bool both = overlayCount == 2;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_over_two.bmp");
	// One that waits for the player goes to the panel instead.
	overCommand("ov close", 800);
	overCommand("ov at 4 144 0", 2500);
	bool panel = screenActive() && screenNow.id == 144 && !overlayOpen(144);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_over_144.bmp");
	overCommand("ov shut 4 144", 1200);
	bool closed = !screenActive();
	overCommand("ov shut 7 745", 1000);
	fprintf(testOut, "multi open=%d icon=%d at=%d,%d stopped=%d both=%d panel=%d closed=%d left=%d\n", open, icon, p.x, p.y, overlayCount ? overlayViews[0].stopped : 0, both, panel, closed, overlayCount);
	return open && icon && both && panel && closed && overlayCount == 0;
}

static void waitLit(bool lit) {
	for (int t = 0; t < 40 && hintLit() == lit; t++) gameFrames(16);
	for (int t = 0; t < 40 && hintLit() != lit; t++) gameFrames(16);
	gameFrames(90);
}

static bool hintsTest(void) {
	overHome();
	openTab(TAB_MAP);
	panelTab = TAB_MAP;
	overCommand("ov tile 3222 3222", 1000);
	waitLit(true);
	bool tile = hintsOnScreen == 1 && hintsOnMap == 1;
	waitLit(false); // the buffer to be read is the one before
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_hint_tile_map.bmp");
	waitLit(true);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_hint_tile.bmp");
	waitLit(false);
	bool flashes = hintsOnScreen == 0 && hintsOnMap == 0;
	overCommand("ov nohint", 800);
	bool gone = net.hints[0].type == NET_HINT_NONE;
	overCommand("ov tile 3270 3240", 1000);
	waitLit(true);
	bool edge = hintsOnMap == 1;
	waitLit(false);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_hint_edge_map.bmp");
	overCommand("ov nohint", 800);
	overCommand("ov me", 800);
	bool me = net.hints[0].type == NET_HINT_PLAYER && hintsOnScreen == 1;
	waitLit(false);
	me = me && hintsOnScreen == 1;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_hint_player.bmp");
	overCommand("ov nohint", 800);
	overCommand("ov npc", 800);
	bool npc = net.hints[0].type == NET_HINT_NPC && hintTarget(&net.hints[0]);
	waitLit(true);
	waitLit(false);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_hint_npc_map.bmp");
	waitLit(true);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_hint_npc.bmp");
	fprintf(testOut, "hints tile=%d flashes=%d gone=%d edge=%d player=%d npc=%d npc_seen=%d npcs=%d\n", tile, flashes, gone, edge, me, npc, hintsOnScreen, net.npcCount);
	overCommand("ov nohint", 800);
	return tile && flashes && gone && edge && me && npc;
}

static bool cameraTest(void) {
	overHome();
	View before = viewNow();
	capture(GFX_TOP, AUTOTEST_DIR "autotest_cam_before.bmp");
	// Regions are 64 tiles, so this looks at the castle's yard from the south.
	overCommand("movcam 22 6 900 255", 2500);
	overCommand("rotcam 22 18 100", 1500);
	View v = viewNow();
	NetNpc at = {0};
	int sx = -1, sy = -1;
	at.viewX = 3222.5f - (net.zoneX - 6) * 8;
	at.viewY = 3218.5f - (net.zoneY - 6) * 8;
	bool seen = projectAbove(&at, 100 / 128.0f, 400, &sx, &sy);
	float eyeX = v.eyeX + (net.zoneX - 6) * 8, eyeY = -v.eyeZ + (net.zoneY - 6) * 8;
	bool placed = camera.locked && fabsf(eyeX - 3222.5f) < 0.1f && fabsf(eyeY - 3206.5f) < 0.1f && seen && abs(sx - 200) < 6 && abs(sy - 120) < 12;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_cam_south.bmp");
	fprintf(testOut, "camera placed=%d eye=%.2f,%.2f sees_at=%d,%d yaw=%d pitch=%d\n", placed, eyeX, eyeY, sx, sy, camera.yaw, camera.pitch);
	overCommand("movcam 34 18 900 255", 2500);
	overCommand("rotcam 22 18 100", 1500);
	seen = projectAbove(&at, 100 / 128.0f, 400, &sx, &sy);
	bool east = seen && abs(sx - 200) < 6 && abs(sy - 120) < 12;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_cam_east.bmp");

	// Slow moves pass through the places between.
	int from = camera.x, between = 0, lastX = from;
	net_command(&net, "movcam 14 18 900 10");
	for (int t = 0; t < 80; t++) {
		gameFrames(100);
		if (camera.x < from && camera.x > 3214 * 128 + 64 && camera.x < lastX) between++;
		lastX = camera.x;
	}
	bool slow = between >= 5;
	fprintf(testOut, "camera east=%d (%d,%d) slow=%d steps=%d x=%d->%d\n", east, sx, sy, slow, between, from, camera.x);
	overCommand("shakecam 1 4 0 20 128", 600);
	int lowest = 999, highest = -999;
	for (int t = 0; t < 60; t++) {
		gameFrames(16);
		if (camera.shake[1].now < lowest) lowest = camera.shake[1].now;
		if (camera.shake[1].now > highest) highest = camera.shake[1].now;
	}
	bool shook = highest > 5 && lowest < -5 && highest <= 24 && lowest >= -24;
	overCommand("resetcam", 2500); // it glides back
	View after = viewNow();
	bool back = !camera.locked && !camera.shake[1].on && fabsf(after.eyeX - before.eyeX) < 0.05f && fabsf(after.eyeZ - before.eyeZ) < 0.05f && after.yaw == before.yaw && after.pitch == before.pitch;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_cam_after.bmp");
	// Going elsewhere gives the camera back too.
	overCommand("movcam 22 6 900 255", 1500);
	bool again = camera.locked;
	overCommand("tele 3165 3487 0", 7000);
	bool left = again && !camera.locked;
	fprintf(testOut, "camera before eye=%.3f,%.3f,%.3f yaw=%d pitch=%d after eye=%.3f,%.3f,%.3f yaw=%d pitch=%d rise=%.1f locked=%d\n", before.eyeX, before.eyeY, before.eyeZ, (int)(before.yaw * 1000), (int)(before.pitch * 1000), after.eyeX, after.eyeY, after.eyeZ, (int)(after.yaw * 1000), (int)(after.pitch * 1000), cameraRise, camera.locked);
	fprintf(testOut, "camera shook=%d (%d..%d) back=%d left=%d moves=%ld damage=%ld\n", shook, lowest, highest, back, left, cameraMoves, meshCorrupt);
	return placed && east && slow && shook && back && left && meshCorrupt == 0;
}

static bool mapStateTest(void) {
	overHome();
	panelTab = TAB_MAP;
	overCommand("ov map 2", 1000);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_map_dark.bmp");
	bool dark = mapDark();
	long before = actionsSent;
	tap(MAP_CENTRE_X + 12, MAP_CENTRE_Y);
	bool quiet = actionsSent == before;
	overCommand("ov map 1", 1000);
	tap(MAP_CENTRE_X + 12, MAP_CENTRE_Y);
	quiet = quiet && actionsSent == before && !mapDark();
	overCommand("ov map 0", 1000);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_map_light.bmp");
	tap(MAP_CENTRE_X + 12, MAP_CENTRE_Y);
	bool walks = actionsSent == before + 1;
	fprintf(testOut, "map dark=%d quiet=%d walks=%d\n", dark, quiet, walks);
	return dark && quiet && walks;
}
