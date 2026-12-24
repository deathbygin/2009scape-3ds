// Feet on bridges, on floors built like them, on rugs, and dropped items on furniture.

static bool floorPlace(const char* name, int x, int y, int kind) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d 0", x, y);
	overCommand(command, 7000);
	int tx = net.localX + mapShiftX, ty = net.localY + mapShiftY;
	const TerrainScene* t = &scene.terrain;
	bool bridge = t->flags[1][tx][ty] & 2;
	int below = -t->heights[0][tx][ty], above = -t->heights[1][tx][ty], feet = (int)roundf(standHeight(net.plane, net.localX + 0.5f, net.localY + 0.5f) * 128.0f);
	int plain = (int)roundf(groundHeight(net.plane, net.localX + 0.5f, net.localY + 0.5f) * 128.0f), rugs = 0, shelves = 0, items = 0;
	for (int i = 0; i < SCENE_SIZE; i++) for (int j = 0; j < SCENE_SIZE; j++) {
		rugs += t->footing[0][i][j] != 0;
		shelves += t->shelf[0][i][j] != 0;
	}
	for (int i = 0; i < groundPileCount; i++) {
		int px = groundPiles[i].x + mapShiftX, py = groundPiles[i].y + mapShiftY;
		if (px >= 0 && py >= 0 && px < SCENE_SIZE && py < SCENE_SIZE && t->shelf[levelUnderfoot(net.plane, px, py)][px][py]) items++;
	}
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_floor_%s.bmp", name);
	float asked = pitch, near = zoom;
	pitch = 220 * CAMERA_TURN;
	zoom = 6;
	gameFrames(1500);
	capture(GFX_TOP, path);
	pitch = asked;
	zoom = near;
	int own = (int)roundf(playerViewH * 128.0f);
	fprintf(testOut, "floor %s at=%d,%d bridge=%d below=%d above=%d plain=%d feet=%d player=%d rugs=%d shelves=%d items_on_them=%d\n", name, net_world_x(&net), net_world_y(&net), bridge, below, above, plain, feet, own, rugs, shelves, items);
	fflush(testOut);
	if (abs(own - feet) > 1) return false;
	if (kind == 0) return bridge && plain > below && abs(plain - above) < 40;
	if (kind == 1) return feet > plain;
	return items > 0;
}

static bool floorTest(void) {
	overHome();
	bool bridge = floorPlace("bridge", 3237, 3262, 0), exchange = floorPlace("exchange", 3165, 3485, 0);
	bool rug = floorPlace("rug", 3185, 3437, 1), table = floorPlace("table", 3208, 3213, 2);
	overCommand("tele 3222 3218 0", 5000);
	fprintf(testOut, "floors bridge=%d exchange=%d rug=%d table=%d damage=%ld\n", bridge, exchange, rug, table, meshCorrupt);
	return bridge && exchange && rug && table && meshCorrupt == 0;
}
