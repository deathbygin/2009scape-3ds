// What the lamps cost on each floor of a building, and that the picture is as it should be with them.

static bool lampPlace(const char* name, int x, int y, int plane) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d %d", x, y, plane);
	overCommand(command, 3000);
	for (int i = 0; i < 200 && (mapThread || !mapLoaded); i++) gameFrames(100);
	const float asked = pitch, askedZoom = zoom, askedYaw = yaw;
	gameFrames(6000); // for the light of the place to be all there
	pitch = 300 * CAMERA_TURN;
	zoom = 12;
	ripplesHeld = true;
	u32 work = 0, most = 0;
	long lost = 0;
	u8 *with = malloc(FB_BYTES * 2), *wider = with + FB_BYTES;
	if (!with) return false;
	for (int turn = 0; turn < 8; turn++) {
		yaw = (float)turn * (float)M_PI / 4.0f;
		gameFrames(150);
		work += lampWork;
		if (lampWork > most) most = lampWork;
		fprintf(testOut, "lamps %s turn=%d seen=%d work=%lu tris=%lu map=%lu draws=%d cmd=%.3f cut=%d\n", name, turn, shownLampCount, (unsigned long)lampWork, (unsigned long)trisSubmitted, (unsigned long)trisOfMap, (int)drawCalls, commandsLast, (int)cmdFramesCut);
		// Leaving out the lamps that do not reach a place must not change a thing there. Only what stands still can be compared.
		const int npcs = net.npcCount, players = net.playerCount, moving = movingOnCount;
		net.npcCount = net.playerCount = movingOnCount = 0;
		selfHidden = shadowsOff = true;
		lampsTooMany = 0;
		renderFrames(3);
		captureTop(with);
		const u32 full = lampsTooMany;
		lampsWider = true;
		renderFrames(3);
		captureTop(wider);
		lampsWider = selfHidden = shadowsOff = false;
		net.npcCount = npcs;
		net.playerCount = players;
		movingOnCount = moving;
		long changed = lightChanged(with, wider);
		lost += changed;
		fprintf(testOut, "lamps %s turn=%d changed=%ld wider_work=%lu full=%lu wider_full=%lu\n", name, turn, changed, (unsigned long)lampWork, (unsigned long)full, (unsigned long)(lampsTooMany - full));
		if (turn & 1) continue;
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_lamp_%s%d.bmp", name, turn / 2);
		capture(gameScreen(), path);
	}
	fprintf(testOut, "lamps %s floor=%d average=%lu most=%lu\n", name, net.plane & 3, (unsigned long)(work / 8), (unsigned long)most);
	fflush(testOut);
	free(with);
	ripplesHeld = false;
	pitch = asked;
	zoom = askedZoom;
	yaw = askedYaw;
	return (net.plane & 3) == plane && shownLampCount > 0 && lost == 0;
}

static bool lampsFocusTest(void) {
	const int before = prefs[PREF_LAMPS], view = radiusIndex;
	prefs[PREF_LAMPS] = 1;
	bool ok = lampPlace("yard", 3222, 3218, 0);
	ok &= lampPlace("castle0", 3208, 3220, 0);
	if (worldLights) for (int i = 0; i < worldLights->count; i++) {
		const MapLight* m = &worldLights->lamps[i];
		int wx = net_world_x(&net) + m->tileX - (int)(targetX + mapShiftX), wy = net_world_y(&net) + m->tileY - (int)(mapShiftY - targetZ);
		if (abs(wx - 3215) < 18 && abs(wy - 3218) < 20) fprintf(testOut, "lamp at=%d,%d level=%d radius=%d kind=%d high=%d colour=%d\n", wx, wy, m->level, m->radius, m->kind, m->y, m->colour);
	}
	ok &= lampPlace("castle1", 3208, 3214, 1);
	ok &= lampPlace("castle2", 3208, 3218, 2);
	ok &= lampPlace("varrock0", 3213, 3424, 0);
	ok &= lampPlace("varrock1", 3207, 3476, 1);
	prefs[PREF_LAMPS] = 0;
	gameFrames(200);
	fprintf(testOut, "lamps off work=%lu view=%d\n", (unsigned long)lampWork, RADII[view]);
	ok &= lampWork == 0;
	prefs[PREF_LAMPS] = before;
	overCommand("tele 3222 3218 0", 5000);
	return ok && meshCorrupt == 0;
}
