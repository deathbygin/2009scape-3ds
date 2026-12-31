// Self-test, run only if autotest_online.txt exists. It drives handleInput exactly as real presses do.

static const touchPosition NO_TOUCH = {0, 0};
static const circlePosition NO_PAD = {0, 0};
static FILE* testOut;
static bool* testScene;

static void gameFrames(int ms) {
	long start = nowMs();
	while ((u32)nowMs() - (u32)start < (u32)ms && aptMainLoop()) {
		handleInput(0, 0, NO_TOUCH, NO_PAD);
		frameTick(16.7, testScene);
	}
}

// One press, then the stylus or button stays down for a full second.
static int flagAtPressX = -1;

static void pressAndHold(u32 key, int x, int y) {
	touchPosition touch = {(u16)x, (u16)y};
	handleInput(key, key, touch, NO_PAD);
	flagAtPressX = walkFlagX;
	frameTick(16.7, testScene);
	for (int i = 0; i < 60; i++) {
		handleInput(0, key, touch, NO_PAD);
		frameTick(16.7, testScene);
	}
}

// A quick stylus tap: down, a few frames, then up.
static void tap(int x, int y) {
	touchPosition touch = {(u16)x, (u16)y};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	frameTick(16.7, testScene);
	for (int i = 0; i < 3; i++) {
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
		frameTick(16.7, testScene);
	}
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
}

// Presses an entry of the open menu, turning pages first if it is not on this one.
static void tapMenuRow(int entry) {
	MenuBox b = menuBox();
	if (menuOnTop) { // where the stylus does not reach
		menuPage = entry / menuPageSize();
		menuSelected = entry;
		handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
		handleInput(0, 0, NO_TOUCH, NO_PAD);
		frameTick(16.7, testScene);
		return;
	}
	for (int i = 0; i < 8 && entry / menuPageSize() != menuPage; i++) {
		tap(b.x + b.w / 2, b.y + MENU_HEAD_H + (MENU_VISIBLE - 1) * b.row + 8);
		frameTick(16.7, testScene);
	}
	tap(b.x + b.w / 2, b.y + MENU_HEAD_H + (entry % menuPageSize()) * b.row + 8);
}

static bool projectTile(float tileX, float tileY, float heightAbove, int width, int* sx, int* sy) {
	CameraBasis c = cameraBasis(width);
	float dx = tileX - c.eyeX, dz = -tileY - c.eyeZ;
	float dy = groundHeight(net.plane, tileX, tileY) + heightAbove - c.eyeY;
	float depth = dx * c.fX + dy * c.fY + dz * c.fZ;
	float across = dx * c.rX + dz * c.rZ;
	float upward = dx * c.uX + dy * c.uY + dz * c.uZ;
	if (depth <= 0) return false;
	*sx = (int)((across / (depth * c.tanH) + 1.0f) * 0.5f * width);
	*sy = (int)((1.0f - upward / (depth * c.tanV)) * 0.5f * SCREEN_H);
	return true;
}

// Renders the same frame with and without the local player, and counts what changes where the maths says they are.
static int markerPixels(gfxScreen_t screen) {
	static u8 shown[FB_BYTES];
	int width = screenWidth(screen), sx, sy, found = 0;
	if (!projectTile(net.localX + 0.5f, net.localY + 0.5f, 0.8f, width, &sx, &sy)) return 0;
	size_t bytes = (size_t)width * SCREEN_H * 3;
	for (int i = 0; i < 3; i++) renderGame(true);
	u8* fb = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	GSPGPU_InvalidateDataCache(fb, (u32)bytes);
	memcpy(shown, fb, bytes);
	selfHidden = true;
	for (int i = 0; i < 3; i++) renderGame(true);
	selfHidden = false;
	fb = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	GSPGPU_InvalidateDataCache(fb, (u32)bytes);
	for (int x = sx - 24; x <= sx + 24; x++)
		for (int y = sy - 24; y <= sy + 24; y++) {
			if (x < 0 || y < 0 || x >= width || y >= SCREEN_H) continue;
			size_t at = (size_t)(x * SCREEN_H + (SCREEN_H - 1 - y)) * 3;
			if (memcmp(fb + at, shown + at, 3) != 0) found++;
		}
	return found;
}

static void capture(gfxScreen_t screen, const char* path) {
	static u8 frame[FB_BYTES];
	int width = screenWidth(screen);
	u8* fb = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	GSPGPU_InvalidateDataCache(fb, (u32)(width * SCREEN_H * 3));
	memcpy(frame, fb, (size_t)(width * SCREEN_H * 3));
	writeBmp(path, frame, width);
}

static bool walkTest(const char* name, int offsetX, int offsetY, bool useTouch) {
	gfxScreen_t screen = gameScreen();
	int width = screenWidth(screen);
	int wantLocalX = net.localX + offsetX, wantLocalY = net.localY + offsetY;
	int wantX = net_world_x(&net) + offsetX, wantY = net_world_y(&net) + offsetY;
	int sx = 0, sy = 0, pickedX = -1, pickedY = -1;
	bool visible = projectTile(wantLocalX + 0.5f, wantLocalY + 0.5f, 0, width, &sx, &sy);
	bool picked = pickTile(sx, sy, width, net.plane, &pickedX, &pickedY);
	// A press on an NPC talks to it instead of walking, so wait for the spot to be clear.
	int crowd[MAX_HITS];
	for (int i = 0; i < 100 && pickNpcsAt(sx, sy, width, crowd) + pickPlayersAt(sx, sy, width, crowd) > 0; i++) gameFrames(100);
	long before = actionsSent, walksBefore = net.walksSent;
	if (useTouch) {
		tap(sx, sy);
	} else {
		cursorX = (float)sx;
		cursorY = (float)sy;
		pressAndHold(KEY_A, 0, 0);
	}
	long presses = actionsSent - before, walks = net.walksSent - walksBefore;
	gameFrames(6500);
	bool arrived = net_world_x(&net) == wantX && net_world_y(&net) == wantY;
	int marker = markerPixels(screen);
	fprintf(testOut, "%s screen=%s press=%d,%d picked_local=%d,%d want_local=%d,%d actions=%ld walks=%ld tile=%d,%d arrived=%d marker_pixels=%d\n", name, screen == GFX_TOP ? "top" : "bottom",
		sx, sy, pickedX, pickedY, wantLocalX, wantLocalY, presses, walks, net_world_x(&net), net_world_y(&net), arrived, marker);
	fflush(testOut);
	return visible && picked && pickedX == wantLocalX && pickedY == wantLocalY && presses == 1 && walks == 1 && arrived && marker > 0;
}

// Taps or clicks a tile on the rotated minimap.
static bool mapWalkTest(const char* name, int offsetX, int offsetY, bool useTouch) {
	yaw = 0.9f;
	panelDirty = true;
	gameFrames(300);
	int wantX = net_world_x(&net) + offsetX, wantY = net_world_y(&net) + offsetY, px, py;
	tilesToMapPoint(offsetX + 0.05f, offsetY + 0.05f, &px, &py);
	int x = MAP_CENTRE_X + px, y = MAP_CENTRE_Y + py;
	long before = actionsSent, walksBefore = net.walksSent;
	if (useTouch) {
		pressAndHold(KEY_TOUCH, x, y);
	} else {
		cursorX = (float)x;
		cursorY = (float)y;
		pressAndHold(KEY_A, 0, 0);
	}
	long presses = actionsSent - before, walks = net.walksSent - walksBefore;
	bool flagged = flagAtPressX == wantX - (net.zoneX - 6) * 8;
	capture(panelScreen(), AUTOTEST_DIR "autotest_ui_map.bmp");
	gameFrames(6500);
	bool arrived = net_world_x(&net) == wantX && net_world_y(&net) == wantY;
	fprintf(testOut, "%s panel=%s press=%d,%d actions=%ld walks=%ld want=%d,%d tile=%d,%d arrived=%d flag_set=%d flag_cleared=%d\n", name, panelScreen() == GFX_TOP ? "top" : "bottom", x, y, presses, walks,
		wantX, wantY, net_world_x(&net), net_world_y(&net), arrived, flagged, walkFlagX == -1);
	fflush(testOut);
	yaw = 0;
	return presses == 1 && walks == 1 && arrived && flagged && walkFlagX == -1;
}

// Finds the nearest object offering this option, on this floor.
static int findObject(const char* option) {
	int best = -1;
	float bestDistance = 14.0f;
	for (int i = 0; i < pickCount; i++) {
		const PickObject* o = &pickList[i];
		if (o->hidden || o->plane != net.plane || !o->def->ops[0] || strcmp(o->def->ops[0], option) != 0) continue;
		float dx = o->tileX - net.localX, dy = o->tileY - net.localY, d = sqrtf(dx * dx + dy * dy);
		if (d < bestDistance) {
			bestDistance = d;
			best = i;
		}
	}
	return best;
}

static bool objectTest(int width) {
	int index = findObject("Chop down");
	if (index < 0) {
		fprintf(testOut, "object_test no tree nearby, %d objects known\n", pickCount);
		return false;
	}
	const PickObject* o = &pickList[index];
	zoom = 30.0f; // far enough out that the tree is really on screen
	gameFrames(200);
	float cx = (o->minX + o->maxX) / 256.0f, cy = (o->minZ + o->maxZ) / 256.0f;
	float heightAbove = (o->maxY - o->minY) / 256.0f;
	int sx = 0, sy = 0;
	bool visible = projectTile(cx, cy, heightAbove, width, &sx, &sy) && sx >= 0 && sy >= 0 && sx < width && sy < SCREEN_H;
	fprintf(testOut, "object %s id=%d tile=%d,%d screen=%d,%d visible=%d\n", o->def->name, o->id, o->tileX, o->tileY, sx, sy, visible);

	// People standing in front of the tree are correctly offered first, so wait until the spot is clear.
	int crowd[MAX_HITS];
	for (int i = 0; i < 300 && pickNpcsAt(sx, sy, width, crowd) + pickPlayersAt(sx, sy, width, crowd) > 0; i++) gameFrames(100);

	// A long press opens the menu and sends nothing.
	long before = actionsSent;
	pressAndHold(KEY_TOUCH, sx, sy);
	bool opened = menuOpen && actionsSent == before;
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	panelDirty = true;
	frameTick(16.7, testScene);
	frameTick(16.7, testScene);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ui_menu.bmp");
	fprintf(testOut, "object_hidden_after_menu=%d\n", o->hidden);
	bool stillOpen = menuOpen && actionsSent == before;
	int examine = -1;
	for (int i = 0; i < menuCount; i++) {
		fprintf(testOut, "  menu %d: %s\n", i, menuEntries[i].label);
		if (menuEntries[i].kind == ENTRY_EXAMINE && examine < 0) examine = i;
	}

	// A separate press chooses Examine.
	long messages = net.messages;
	bool examined = false;
	if (examine >= 0) {
		tapMenuRow(examine);
		gameFrames(1500);
		examined = !menuOpen && actionsSent == before + 1 && net.messages > messages;
	}
	fprintf(testOut, "long_press_menu=%d menu_waits=%d examined=%d message=%s\n", opened, stillOpen, examined, net.lastMessage);

	// A plain tap does the top option once.
	before = actionsSent;
	long objects = net.objectActionsSent;
	messages = net.messages;
	for (int i = 0; i < 300 && pickNpcsAt(sx, sy, width, crowd) + pickPlayersAt(sx, sy, width, crowd) > 0; i++) gameFrames(100);
	fprintf(testOut, "object_before_tap hidden=%d player=%d,%d view=%.2f,%.2f\n", o->hidden, net.localX, net.localY, playerViewX, -playerViewZ);
	tap(sx, sy);
	long sent = net.objectActionsSent - objects, actions = actionsSent - before;
	gameFrames(9000);
	fprintf(testOut, "tap_top_option actions=%ld object_packets=%ld messages=%ld last=%s tile=%d,%d\n", actions, sent, net.messages - messages, net.lastMessage, net_world_x(&net), net_world_y(&net));
	fflush(testOut);
	return visible && opened && stillOpen && examined && actions == 1 && sent == 1 && net.messages > messages;
}

// Turns the camera until a plain tap at this object's centre would select it.
static bool aimAt(int index, int width, int* sx, int* sy) {
	const PickObject* o = &pickList[index];
	float cx = (o->minX + o->maxX) / 256.0f, cy = (o->minZ + o->maxZ) / 256.0f;
	float heightAbove = (o->maxY - o->minY) / 256.0f;
	zoom = 20.0f;
	for (int i = 0; i < 24; i++) {
		yaw = i * (float)M_PI / 12.0f;
		if (!projectTile(cx, cy, heightAbove, width, sx, sy) || *sx < 4 || *sy < 4 || *sx >= width - 4 || *sy >= SCREEN_H - 4) continue;
		buildMenu(*sx, *sy, width);
		if (menuEntries[0].kind == ENTRY_OBJECT && menuEntries[0].object == index) return true;
	}
	return false;
}

static int activeDynamic(void) {
	int n = 0;
	for (int i = 0; i < dynamicCount; i++) if (dynamicObjects[i].vertexCount) n++;
	return n;
}

// Finds a door or similar object offering this option nearest the player, ignoring anything already gone.
static int findDoor(const char* option) {
	int best = -1;
	float bestDistance = 40.0f;
	for (int i = 0; i < pickCount; i++) {
		const PickObject* o = &pickList[i];
		if (o->hidden || o->plane != net.plane || !o->def->ops[0] || strcmp(o->def->ops[0], option) != 0 || o->layer != 0) continue;
		float dx = o->tileX - net.localX, dy = o->tileY - net.localY, d = sqrtf(dx * dx + dy * dy);
		if (d < bestDistance) {
			bestDistance = d;
			best = i;
		}
	}
	return best;
}

#define DOOR_VIEWS 4
static u8 doorFrames[DOOR_VIEWS][240 * 320 * 3];

// Renders the door from four sides, close up, with the camera held still.
static void viewDoor(int tileX, int tileY, u8 (*frames)[240 * 320 * 3], bool compare, long* changed, int* bestView) {
	float savedX = targetX, savedZ = targetZ, savedH = targetH, savedYaw = yaw, savedPitch = pitch, savedZoom = zoom;
	bool savedOnline = online;
	static u8 now[240 * 320 * 3];
	online = false; // hides the player marker
	targetX = tileX + 0.5f;
	targetZ = -(tileY + 0.5f);
	targetH = groundHeight(net.plane, tileX + 0.5f, tileY + 0.5f) + 0.5f;
	pitch = 0.45f;
	zoom = 6.0f;
	for (int v = 0; v < DOOR_VIEWS; v++) {
		yaw = v * (float)M_PI / 2.0f + 0.4f;
		for (int i = 0; i < 4; i++) renderGame(true);
		u8* fb = gfxGetFramebuffer(gameScreen(), GFX_LEFT, NULL, NULL);
		GSPGPU_InvalidateDataCache(fb, sizeof(now));
		memcpy(now, fb, sizeof(now));
		if (compare) {
			long diff = 0;
			for (size_t i = 0; i < sizeof(now); i += 3) if (memcmp(now + i, frames[v] + i, 3) != 0) diff++;
			if (diff > *changed) {
				*changed = diff;
				*bestView = v;
				writeBmp(AUTOTEST_DIR "autotest_door_view_open.bmp", frames[v], 320);
				writeBmp(AUTOTEST_DIR "autotest_door_view_closed.bmp", now, 320);
			}
		} else {
			memcpy(frames[v], now, sizeof(now));
		}
	}
	online = savedOnline;
	targetX = savedX;
	targetZ = savedZ;
	targetH = savedH;
	yaw = savedYaw;
	pitch = savedPitch;
	zoom = savedZoom;
}

static bool doorTest(int width) {
	int before = net.self.pathCount;
	for (int t = 0, still = 0; t < 100 && still < 8; t++) { // aiming is of no use while the camera follows someone walking
		gameFrames(100);
		still = net.self.pathCount == 0 ? still + 1 : 0;
	}
	fprintf(testOut, "door_wait steps_left=%d\n", before);
	int index = findDoor("Open"), sx = 0, sy = 0;
	if (index < 0 || !aimAt(index, width, &sx, &sy)) {
		fprintf(testOut, "door_test no reachable door index=%d\n", index);
		return false;
	}
	int doorTileX = pickList[index].tileX, doorTileY = pickList[index].tileY, doorId = pickList[index].id;
	fprintf(testOut, "door %s id=%d tile=%d,%d screen=%d,%d hidden_before=%d dynamic_before=%d\n", pickList[index].def->name, doorId, doorTileX, doorTileY, sx, sy, hiddenCount, activeDynamic());
	float aimedX = playerViewX, aimedZ = playerViewZ, aimedH = targetH;
	gameFrames(300);
	fprintf(testOut, "door_aim moved=%.3f,%.3f rose=%.3f\n", playerViewX - aimedX, playerViewZ - aimedZ, targetH - aimedH);
	capture(gameScreen(), AUTOTEST_DIR "autotest_door_closed.bmp");
	long adds = net.locAdds, deletes = net.locDeletes, applied = changesApplied, sentBefore = actionsSent;
	buildMenu(sx, sy, width);
	fprintf(testOut, "door_tap top='%s' busy=%d\n", menuCount ? menuEntries[0].label : "", mapThread != NULL);
	tap(sx, sy);
	gameFrames(9000);
	fprintf(testOut, "door_sent actions=%ld last=%s\n", actionsSent - sentBefore, net.lastMessage);
	capture(gameScreen(), AUTOTEST_DIR "autotest_door_open.bmp");
	bool removed = pickList[index].hidden;
	int closeIndex = findDoor("Close");
	fprintf(testOut, "door_opened server_adds=%ld server_deletes=%ld applied=%ld old_gone=%d hidden=%d dynamic=%d close_option=%d player=%d,%d\n", net.locAdds - adds, net.locDeletes - deletes, changesApplied - applied, removed, hiddenCount, activeDynamic(), closeIndex >= 0, net_world_x(&net), net_world_y(&net));
	fflush(testOut);
	bool opened = net.locAdds > adds && net.locDeletes > deletes && removed && activeDynamic() > 0 && closeIndex >= 0;

	long changed = 0;
	int bestView = -1;
	if (opened) viewDoor(doorTileX, doorTileY, doorFrames, false, &changed, &bestView);

	// Closing it again uses the new object, which proves it can be tapped too.
	bool closed = false;
	if (opened && aimAt(closeIndex, width, &sx, &sy)) {
		tap(sx, sy);
		gameFrames(7000);
		capture(gameScreen(), AUTOTEST_DIR "autotest_door_closed_again.bmp");
		int reopened = findDoor("Open");
		closed = reopened >= 0 && pickList[reopened].tileX == doorTileX && pickList[reopened].tileY == doorTileY;
		fprintf(testOut, "door_closed adds=%ld deletes=%ld door_back=%d dynamic=%d hidden=%d\n", net.locAdds - adds, net.locDeletes - deletes, closed, activeDynamic(), hiddenCount);
		viewDoor(doorTileX, doorTileY, doorFrames, true, &changed, &bestView);
		fprintf(testOut, "door_view_changed_pixels=%ld best_view=%d\n", changed, bestView);
	}
	yaw = 0;
	zoom = 13.0f;
	fflush(testOut);
	return opened && closed && changed > 50;
}

// Renders one NPC close up with the camera held still.
static void viewNpc(const NetNpc* n, const char* path) {
	float savedX = targetX, savedZ = targetZ, savedH = targetH, savedYaw = yaw, savedPitch = pitch, savedZoom = zoom;
	targetX = n->viewX;
	targetZ = -n->viewY;
	targetH = groundHeight(net.plane, n->viewX, n->viewY) + 0.7f;
	pitch = 0.2f;
	zoom = 5.0f;
	// Look at its front: the camera sits on the side it faces.
	yaw = -n->viewAngle * (2.0f * (float)M_PI / 2048.0f);
	selfHidden = n != &net.self;
	for (int i = 0; i < 4; i++) renderGame(true);
	capture(gameScreen(), path);
	selfHidden = false;
	targetX = savedX;
	targetZ = savedZ;
	targetH = savedH;
	yaw = savedYaw;
	pitch = savedPitch;
	zoom = savedZoom;
}

static int findNpcToTap(int width, int* sx, int* sy) {
	int best = -1;
	float bestDistance = 16.0f;
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		const NpcDef* d = npcShown(n->type);
		if (!d || !d->interactive || !d->ops[0] || !n->placed) continue;
		float dx = n->viewX - net.localX, dy = n->viewY - net.localY, distance = sqrtf(dx * dx + dy * dy);
		int x, y;
		if (distance >= bestDistance || !projectTile(n->viewX, n->viewY, 0.7f, width, &x, &y) || x < 4 || y < 4 || x >= width - 4 || y >= SCREEN_H - 4) continue;
		buildMenu(x, y, width);
		if (menuEntries[0].kind != ENTRY_NPC || menuEntries[0].object != n->index) continue;
		best = i;
		bestDistance = distance;
		*sx = x;
		*sy = y;
	}
	return best;
}

// Reads a conversation to its end. Each press must send exactly one packet, and holding must send no more.
static bool dialogueTest(void) {
	int width = screenWidth(panelScreen()), steps = 0, pages = 0;
	bool ok = true;
	for (int t = 0; t < 40 && !dialogActive(); t++) gameFrames(100);
	fprintf(testOut, "dialogue open=%d interface=%d panel_width=%d\n", dialogActive(), net_open_interface(&net, CHAT_PARENT), width);
	if (!dialogActive()) return false;
	while (dialogActive() && steps < 12) {
		panelDirty = true;
		gameFrames(300);
		if (!dialogActive()) break;
		fprintf(testOut, "  page %d interface=%d\n", pages, dialogIface.id);
		int press = -1;
		for (int i = 0; i < dialogRowCount; i++) {
			fprintf(testOut, "    %s %s\n", dialogRows[i].component == -1 ? "text" : "press", dialogRows[i].text);
			if (dialogRows[i].component != -1 && dialogRows[i].w > 0 && press < 0) press = i;
		}
		if (pages == 0) capture(panelScreen(), AUTOTEST_DIR "autotest_dialogue_0.bmp");
		else if (dialogRowCount > 3) capture(panelScreen(), AUTOTEST_DIR "autotest_dialogue_options.bmp");
		pages++;
		if (press < 0) {
			fprintf(testOut, "  nothing to press\n");
			ok = false;
			break;
		}
		long version = net.ifaceVersion, sent = net.continuesSent, actions = actionsSent;
		cursorX = (float)(dialogRows[press].x + 20);
		cursorY = (float)(dialogRows[press].y + 8);
		// The panel is on top here, so this is the cursor and A. Holding for a second must not repeat it.
		pressAndHold(KEY_A, 0, 0);
		long packets = net.continuesSent - sent;
		fprintf(testOut, "  pressed packets=%ld actions=%ld changed=%d\n", packets, actionsSent - actions, net.ifaceVersion != version);
		if (packets != 1 || actionsSent - actions != 1) ok = false;
		steps++;
		for (int t = 0; t < 30 && net.ifaceVersion == version; t++) gameFrames(100);
	}
	fprintf(testOut, "dialogue_end pages=%d steps=%d still_open=%d ok=%d\n", pages, steps, dialogActive(), ok);
	fflush(testOut);
	return ok && pages >= 2;
}

static bool npcTest(int width) {
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	long shown = 0;
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		const NpcDef* d = npcShown(n->type);
		if (d && findNpcModel(d->id)) shown++;
		if (i < 16) fprintf(testOut, "  npc index=%d type=%d name=%s tile=%d,%d size=%d angle=%d op0=%s\n", n->index, n->type, d && d->name ? d->name : "?", n->x, n->y, d ? d->size : 0, n->angle, d && d->ops[0] ? d->ops[0] : "-");
	}
	fprintf(testOut, "npcs known=%d with_model=%ld models_built=%ld pool_kb=%lu updates=%ld errors=%ld\n", net.npcCount, shown, npcModelsBuilt, (unsigned long)((npcPoolBottom + NPC_POOL_SIZE - npcPoolTop) >> 10), net.npcUpdates, net.npcErrors);

	int sx = 0, sy = 0, target = -1;
	zoom = 20.0f;
	for (int i = 0; i < 24 && target < 0; i++) {
		yaw = i * (float)M_PI / 12.0f;
		gameFrames(50);
		target = findNpcToTap(width, &sx, &sy);
	}
	if (target < 0) {
		fprintf(testOut, "npc_test nothing to tap\n");
		return false;
	}
	gameFrames(100);
	int index = net.npcs[target].index;
	const NpcDef* d = npcShown(net.npcs[target].type);
	capture(gameScreen(), AUTOTEST_DIR "autotest_npc_scene.bmp");
	fprintf(testOut, "npc_target %s index=%d screen=%d,%d drawn=%d tris=%lu\n", d->name, index, sx, sy, npcsDrawn, (unsigned long)trisSubmitted);
	int closeUps = 0;
	for (int i = 0; i < net.npcCount && closeUps < 3; i++) {
		const NpcDef* shownDef = npcShown(net.npcs[i].type);
		float dx = net.npcs[i].viewX - targetX, dy = net.npcs[i].viewY + targetZ;
		if (!shownDef || sqrtf(dx * dx + dy * dy) > 18.0f) continue;
		char path[64];
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_npc_%d.bmp", closeUps++);
		viewNpc(&net.npcs[i], path);
		fprintf(testOut, "  close_up %d %s\n", closeUps - 1, shownDef->name);
	}

	// Examine through the menu: a long press sends nothing, then one separate press chooses.
	target = findNpcToTap(width, &sx, &sy);
	if (target < 0) {
		fprintf(testOut, "npc_test target moved away\n");
		return false;
	}
	long before = actionsSent, messages = net.messages;
	pressAndHold(KEY_TOUCH, sx, sy);
	bool opened = menuOpen && actionsSent == before;
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	panelDirty = true;
	frameTick(16.7, testScene);
	frameTick(16.7, testScene);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_npc_menu.bmp");
	int examine = -1;
	for (int i = 0; i < menuCount; i++) {
		fprintf(testOut, "  menu %d: %s\n", i, menuEntries[i].label);
		if (menuEntries[i].kind == ENTRY_NPC_EXAMINE && examine < 0) examine = i;
	}
	bool examined = false;
	if (examine >= 0) {
		tapMenuRow(examine);
		gameFrames(1500);
		examined = !menuOpen && actionsSent == before + 1 && net.messages > messages;
	} else {
		pressAndHold(KEY_B, 0, 0);
	}
	fprintf(testOut, "npc_menu opened=%d examined=%d message=%s\n", opened, examined, net.lastMessage);

	// A plain tap does the top option once. The server then walks the player up to the NPC.
	target = findNpcToTap(width, &sx, &sy);
	if (target < 0) {
		fprintf(testOut, "npc_test target moved away before the tap\n");
		return false;
	}
	index = net.npcs[target].index;
	before = actionsSent;
	long sent = net.npcActionsSent, walks = net.walksSent;
	long opcodes[256];
	memcpy(opcodes, net.opcodeCounts, sizeof(opcodes));
	long faceBefore = net.npcFaceUpdates;
	tap(sx, sy);
	long actions = actionsSent - before, packets = net.npcActionsSent - sent, walkPackets = net.walksSent - walks;

	// The NPC keeps its own routine afterwards, so watch for it turning to the player as they meet.
	int facedSamples = 0, gap = 99;
	net.npcTurned = -1;
	bool talked = false; // the local server reports this in debug messages
	for (int t = 0; t < 90; t++) {
		gameFrames(100);
		if (strstr(net.lastMessage, "Dialogue opening")) talked = true;
		for (int i = 0; i < net.npcCount; i++) {
			const NetNpc* n = &net.npcs[i];
			if (n->index == index && net.npcTurned == index) {
				fprintf(testOut, "  told t=%d spot=%d,%d me=%d,%d npc=%d,%d\n", t, net.npcTurnX / 2, net.npcTurnY / 2, net_world_x(&net), net_world_y(&net), n->x - net.localX + net_world_x(&net), n->y - net.localY + net_world_y(&net));
				net.npcTurned = -1;
			}
			if (n->index == index) {
				int gx = abs(n->x - net.localX), gy = abs(n->y - net.localY), now = gx > gy ? gx : gy;
				if (now < gap) gap = now;
			}
			float dx = n->viewX - playerViewX, dy = n->viewY + playerViewZ;
			if (n->index != index || sqrtf(dx * dx + dy * dy) < 0.6f || net.npcFaceUpdates == faceBefore) continue;
			int off = ((int)n->viewAngle - angleTowards(n->viewX, n->viewY, playerViewX, -playerViewZ)) & 2047;
			if (off < 48 || off > 2000) facedSamples++;
			if (t % 15 == 0) fprintf(testOut, "  turn t=%d npc=%.2f,%.2f me=%.2f,%.2f off=%d view=%d angle=%d entity=%d\n", t, n->viewX, n->viewY, playerViewX, -playerViewZ, off, (int)n->viewAngle, n->angle, n->faceEntity);
		}
	}
	fprintf(testOut, "npc_tap actions=%ld npc_packets=%ld walk_packets=%ld gap=%d message=%s new_opcodes:", actions, packets, walkPackets, gap, net.lastMessage);
	for (int i = 0; i < 256; i++) if (i != 225 && i != 32 && net.opcodeCounts[i] != opcodes[i]) fprintf(testOut, " %d(%ld)", i, net.opcodeCounts[i] - opcodes[i]);
	fprintf(testOut, "\n");

	bool facing = facedSamples > 0 || gap == 0; // on the same tile there is no direction to face
	fprintf(testOut, "npc_facing face_updates=%ld faced_samples=%d of 90\n", net.npcFaceUpdates - faceBefore, facedSamples);
	for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].index == index) viewNpc(&net.npcs[i], AUTOTEST_DIR "autotest_npc_face.bmp");

	bool dialogue = dialogueTest();

	// Poses change over time, and walking NPCs play their walk animation.
	long posesBefore = npcPosesBuilt;
	int walkers = 0, framesSeen = 0;
	for (int t = 0; t < 120; t++) {
		gameFrames(50);
		for (int i = 0; i < net.npcCount; i++) {
			const NetNpc* n = &net.npcs[i];
			const NpcDef* shown = npcShown(n->type);
			if (!shown) continue;
			const BasDef* b = anim_get_bas(shown->basId);
			if (n->moveSeq != -1 && n->moveSeq != b->idle) walkers++;
			if (n->moveFrame > 0) framesSeen++;
		}
	}
	fprintf(testOut, "npc_anim poses_built=%ld new=%ld pool_resets=%ld walking_samples=%d moving_frame_samples=%d seq_updates=%ld face_updates=%ld\n", npcPosesBuilt, npcPosesBuilt - posesBefore, npcPoolResets, walkers, framesSeen, net.npcSeqUpdates, net.npcFaceUpdates);
	fflush(testOut);

	// Attacking makes the server send action animations, for one side or the other.
	// Each try is one press from the real menu. Targets can wander out of reach, so a few tries are allowed.
	long seqBefore = net.npcSeqUpdates + net.playerSeqUpdates;
	bool attacked = false;
	for (int tries = 0; tries < 3 && net.npcSeqUpdates + net.playerSeqUpdates == seqBefore; tries++) {
		bool pressed = false;
		for (int i = 0; i < 24 && !pressed; i++) {
			yaw = i * (float)M_PI / 12.0f;
			gameFrames(50);
			for (int k = 0; k < net.npcCount && !pressed; k++) {
				const NetNpc* n = &net.npcs[k];
				int x, y;
				if (!projectTile(n->viewX, n->viewY, 0.3f, width, &x, &y) || x < 4 || y < 4 || x >= width - 4 || y >= SCREEN_H - 4) continue;
				buildMenu(x, y, width);
				for (int e = 0; e < menuCount; e++) {
					if (menuEntries[e].kind != ENTRY_NPC || strncmp(menuEntries[e].label, "Attack", 6) != 0) continue;
					fprintf(testOut, "npc_attack %s\n", menuEntries[e].label);
					runEntry(&menuEntries[e]);
					pressed = attacked = true;
					break;
				}
			}
		}
		gameFrames(12000);
	}
	capture(gameScreen(), AUTOTEST_DIR "autotest_npc_combat.bmp");
	fprintf(testOut, "npc_combat attacked=%d seq_updates=%ld errors=%ld last=%s\n", attacked, net.npcSeqUpdates + net.playerSeqUpdates - seqBefore, net.npcErrors, net.lastMessage);
	fflush(testOut);
	return dialogue && opened && examined && actions == 1 && packets == 1 && walkPackets == 0 && (gap <= d->size + 1 || talked || dialogue) && facing && attacked && net.npcSeqUpdates + net.playerSeqUpdates > seqBefore && framesSeen > 0 && walkers > 0 && net.npcErrors == 0;
}

static bool playerTest(int width) {
	fprintf(testOut, "self name=%s combat=%d size=%d has_model=%d wear_items=%d\n", net.looks[NET_SELF_ID].name, net.looks[NET_SELF_ID].combat, net.looks[NET_SELF_ID].size, net.self.hasModel, wearCount);
	for (int i = 0; i < NET_PLAYER_OPTIONS; i++) if (net.playerOptions[i][0]) fprintf(testOut, "  player_option %d %s low=%d\n", i, net.playerOptions[i], net.playerOptionLow[i]);
	viewNpc(&net.self, AUTOTEST_DIR "autotest_self.bmp");
	fprintf(testOut, "self_angle view=%.0f target=%d face_entity=%d\n", net.self.viewAngle, net.self.angle, net.self.faceEntity);

	// With the camera south of the player, walking north must show their back and walking south their face.
	yaw = 0;
	pitch = 0.35f;
	zoom = 6.0f;
	for (int leg = 0; leg < 2; leg++) {
		net_walk(&net, net_world_x(&net), net_world_y(&net) + (leg == 0 ? 5 : -5), 0);
		gameFrames(1800);
		fprintf(testOut, "self_walk leg=%d view=%.0f target=%d move_seq=%d tile=%d,%d\n", leg, net.self.viewAngle, net.self.angle, net.self.moveSeq, net_world_x(&net), net_world_y(&net));
		capture(gameScreen(), leg == 0 ? AUTOTEST_DIR "autotest_self_north.bmp" : AUTOTEST_DIR "autotest_self_south.bmp");
		gameFrames(2600);
	}
	pitch = 0.6f;

	// The Grand Exchange has the server's bots, so there are people to see.
	net_command(&net, "tele 3165 3487 0");
	gameFrames(14000);
	// The bots wander, so wait for someone to come near.
	for (int t = 0; t < 100 && net.playerCount == 0; t++) gameFrames(500);
	gameFrames(3000);
	int ready = 0, valid = 0;
	for (int i = 0; i < net.playerCount; i++) {
		const NetNpc* n = &net.players[i];
		const NetLook* l = &net.looks[n->index];
		valid += l->valid;
		ready += n->hasModel;
		if (i < 10) fprintf(testOut, "  player index=%d %s level=%d tile=%d,%d items=%d has_model=%d\n", n->index, l->name, l->combat, n->x, n->y, (l->slots[0] >= 32768) + (l->slots[1] >= 32768) + (l->slots[3] >= 32768) + (l->slots[4] >= 32768) + (l->slots[5] >= 32768), n->hasModel);
	}
	fprintf(testOut, "players known=%d looks=%d with_model=%d models_built=%ld poses=%ld pool_kb=%lu resets=%ld look_updates=%ld seq_updates=%ld errors=%ld\n", net.playerCount, valid, ready, npcModelsBuilt, npcPosesBuilt,
		(unsigned long)((npcPoolBottom + NPC_POOL_SIZE - npcPoolTop) >> 10), npcPoolResets, net.lookUpdates, net.playerSeqUpdates, net.playerErrors);
	zoom = 20.0f;
	gameFrames(500);
	capture(gameScreen(), AUTOTEST_DIR "autotest_players.bmp");
	fprintf(testOut, "players_drawn entities=%d tris=%lu\n", npcsDrawn, (unsigned long)trisSubmitted);
	fflush(testOut);

	// Someone on screen must offer the server's options, and one press sends one packet.
	// They may walk away, so the target is chosen again just before each try.
	int sx = 0, sy = 0, row = -1;
	long before = actionsSent, sent = net.playerActionsSent;
	bool opened = false, viewed = false;
	for (int attempt = 0; attempt < 40 && row < 0; attempt++) {
		yaw = attempt * (float)M_PI / 12.0f;
		gameFrames(100);
		int target = -1;
		for (int i = 0; i < net.playerCount && target < 0; i++) {
			const NetNpc* n = &net.players[i];
			if (!n->hasModel || !projectTile(n->viewX, n->viewY, 0.7f, width, &sx, &sy) || sx < 4 || sy < 4 || sx >= width - 4 || sy >= SCREEN_H - 4) continue;
			buildMenu(sx, sy, width);
			for (int e = 0; e < menuCount; e++) if (menuEntries[e].kind == ENTRY_PLAYER && menuEntries[e].object == n->index) target = i;
		}
		if (target < 0) continue;
		if (!viewed) {
			viewNpc(&net.players[target], AUTOTEST_DIR "autotest_player_0.bmp");
			viewed = true;
		}
		before = actionsSent;
		pressAndHold(KEY_TOUCH, sx, sy);
		opened = menuOpen && actionsSent == before;
		handleInput(0, 0, NO_TOUCH, NO_PAD);
		panelDirty = true;
		frameTick(16.7, testScene);
		frameTick(16.7, testScene);
		capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_player_menu.bmp");
		for (int i = 0; i < menuCount; i++) {
			fprintf(testOut, "  menu %d: %s\n", i, menuEntries[i].label);
			if (menuEntries[i].kind == ENTRY_PLAYER && row < 0) row = i;
		}
		if (row < 0) pressAndHold(KEY_B, 0, 0);
	}
	if (row >= 0) {
		tapMenuRow(row);
		gameFrames(2500);
	}
	fprintf(testOut, "player_press opened=%d actions=%ld packets=%ld errors=%ld message=%s\n", opened, actionsSent - before, net.playerActionsSent - sent, net.playerErrors, net.lastMessage);
	fflush(testOut);
	return opened && row >= 0 && actionsSent == before + 1 && net.playerActionsSent == sent + 1 && net.playerErrors == 0 && net.self.hasModel;
}

static int findInBag(int id) {
	for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) == id) return i;
	return -1;
}

static void tapSlot(int slot) {
	int x, y;
	bagCell(slot, 320, &x, &y);
	tap(x + 20, y + 20);
}

// Keeps the stylus down for a time, wobbling by a few pixels as a real hand does, then lifts it.
static void holdFor(int x, int y, int ms, int wobble) {
	long start = nowMs();
	touchPosition touch = {(u16)x, (u16)y};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	frameTick(16.7, testScene);
	for (int i = 0; (u32)nowMs() - (u32)start < (u32)ms; i++) {
		touch.px = (u16)(x + (wobble ? (i % 3) * wobble - wobble : 0));
		touch.py = (u16)(y + (wobble ? ((i / 3) % 3) * wobble - wobble : 0));
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
		frameTick(16.7, testScene);
	}
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
}

// Drags in steps, optionally pausing past the menu delay halfway, then lifts the stylus.
static bool stylusNoise = false; // behaves like the real touch screen as the stylus lifts

static void dragStylus(int fromX, int fromY, int toX, int toY, int pauseMs) {
	touchPosition touch = {(u16)fromX, (u16)fromY};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	frameTick(16.7, testScene);
	for (int i = 1; i <= 20; i++) {
		touch.px = (u16)(fromX + (toX - fromX) * i / 20);
		touch.py = (u16)(fromY + (toY - fromY) * i / 20);
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
		frameTick(16.7, testScene);
		if (i == 10 && pauseMs) {
			long start = nowMs();
			capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bag_drag.bmp");
			while ((u32)nowMs() - (u32)start < (u32)pauseMs) {
				handleInput(0, KEY_TOUCH, touch, NO_PAD);
				frameTick(16.7, testScene);
			}
			panelDirty = true;
			frameTick(16.7, testScene);
			frameTick(16.7, testScene);
			capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bag_drag.bmp");
		}
	}
	// Rest a moment, as a hand does, then lift with the position going wrong on the way.
	for (int i = 0; i < 6; i++) {
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
		frameTick(16.7, testScene);
	}
	if (stylusNoise) {
		touchPosition bad = {(u16)300, (u16)232};
		handleInput(0, KEY_TOUCH, bad, NO_PAD);
		frameTick(16.7, testScene);
		handleInput(0, KEY_TOUCH, NO_TOUCH, NO_PAD);
		frameTick(16.7, testScene);
	}
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
}

// A level gained along the way opens a message, which has the screen until it is dismissed with one press.
static void dismissPopups(void) {
	gameFrames(600);
	for (int t = 0; t < 6 && dialogActive(); t++) {
		panelDirty = true;
		gameFrames(300);
		int press = -1;
		fprintf(testOut, "bag_popup interface=%d\n", dialogIface.id);
		for (int i = 0; i < dialogRowCount; i++) {
			fprintf(testOut, "    %s %s\n", dialogRows[i].component == -1 ? "text" : "press", dialogRows[i].text);
			if (dialogRows[i].component != -1 && dialogRows[i].w > 0 && press < 0) press = i;
		}
		capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_popup.bmp");
		if (press >= 0) tap(dialogRows[press].x + 20, dialogRows[press].y + 8);
		gameFrames(1500);
	}
}

// The three things a press on a slot can be must never be mistaken for each other.
static bool dragTest(void) {
	const int LOGS = 1511, TINDERBOX = 590;
	int logs = findInBag(LOGS), box = findInBag(TINDERBOX), x, y, tx, ty;
	if (logs < 0 || box < 0) {
		fprintf(testOut, "drag_test items missing\n");
		return false;
	}
	bagCell(logs, 320, &x, &y);
	bagCell(box, 320, &tx, &ty);

	// A drag sends exactly one packet, and the two items trade places. Pausing mid-drag must not open the menu.
	long actions = actionsSent, moves = net.itemMovesSent, other = net.itemActionsSent;
	stylusNoise = true;
	dragStylus(x + 20, y + 20, tx + 20, ty + 20, BAG_HOLD_MS + 400);
	stylusNoise = false;
	bool noMenu = !menuOpen;
	gameFrames(2000);
	bool swapped = findInBag(LOGS) == box && findInBag(TINDERBOX) == logs;
	bool one = actionsSent == actions + 1 && net.itemMovesSent == moves + 1 && net.itemActionsSent == other;
	fprintf(testOut, "drag_move swapped=%d one_packet=%d no_menu=%d logs_slot=%d tinderbox_slot=%d\n", swapped, one, noMenu, findInBag(LOGS), findInBag(TINDERBOX));

	// Moving into an empty slot is the usual case: the item goes there and its old slot empties.
	int empty = -1;
	for (int i = BAG_SLOTS - 1; i >= 0 && empty < 0; i--) if (bagItemAt(i) < 0) empty = i;
	logs = findInBag(LOGS);
	bagCell(logs, 320, &x, &y);
	bagCell(empty, 320, &tx, &ty);
	moves = net.itemMovesSent;
	stylusNoise = true;
	dragStylus(x + 20, y + 20, tx + 20, ty + 20, 0);
	stylusNoise = false;
	gameFrames(2000);
	int oldSlot = logs;
	bool movedToEmpty = empty >= 0 && bagItemAt(empty) == LOGS && bagItemAt(oldSlot) < 0 && net.itemMovesSent == moves + 1;
	fprintf(testOut, "drag_to_empty from=%d to=%d arrived=%d old_slot_empty=%d packets=%ld\n", oldSlot, empty, bagItemAt(empty) == LOGS, bagItemAt(oldSlot) < 0, net.itemMovesSent - moves);

	// Dropping it back on itself, or outside the grid, sends nothing.
	logs = findInBag(LOGS);
	bagCell(logs, 320, &x, &y);
	actions = actionsSent;
	dragStylus(x + 20, y + 20, x + 32, y + 22, 0);
	bool sameSlot = actionsSent == actions && !menuOpen;
	dragStylus(x + 20, y + 20, 160, 225, 0);
	bool outside = actionsSent == actions && !menuOpen && panelTab == TAB_BAG;
	gameFrames(500);
	fprintf(testOut, "drag_cancel same_slot=%d outside=%d still_there=%d\n", sameSlot, outside, findInBag(LOGS) == logs);

	// The old long-press time is now just a slow tap: no menu, and the top option happens once.
	// One bad sample as the stylus lifts must not turn a tap into a drag.
	long used = usingSlot;
	{
		touchPosition t = {(u16)(x + 20), (u16)(y + 20)}, bad = {(u16)300, (u16)232};
		handleInput(KEY_TOUCH, KEY_TOUCH, t, NO_PAD);
		frameTick(16.7, testScene);
		for (int i = 0; i < 4; i++) {
			handleInput(0, KEY_TOUCH, t, NO_PAD);
			frameTick(16.7, testScene);
		}
		handleInput(0, KEY_TOUCH, bad, NO_PAD);
		frameTick(16.7, testScene);
		handleInput(0, 0, NO_TOUCH, NO_PAD);
		frameTick(16.7, testScene);
	}
	bool noisyTap = usingSlot == logs;
	fprintf(testOut, "drag_noisy_tap using=%d\n", usingSlot);
	if (usingSlot >= 0) pressAndHold(KEY_B, 0, 0);
	holdFor(x + 20, y + 20, 550, 0);
	bool slowTap = !menuOpen && usingSlot == logs && used == -1;
	fprintf(testOut, "drag_slow_tap menu=%d using=%d\n", menuOpen, usingSlot);
	if (usingSlot >= 0) pressAndHold(KEY_B, 0, 0);

	// A shaky hold is still a hold: small wobbles must not start a drag, and the menu opens.
	actions = actionsSent;
	holdFor(x + 20, y + 20, BAG_HOLD_MS + 300, 2);
	bool shaky = menuOpen && actionsSent == actions;
	fprintf(testOut, "drag_shaky_hold menu=%d actions=%ld\n", menuOpen, actionsSent - actions);
	if (menuOpen) pressAndHold(KEY_B, 0, 0);
	fflush(testOut);
	return movedToEmpty && swapped && one && noMenu && sameSlot && outside && findInBag(LOGS) == logs && noisyTap && slowTap && shaky;
}

// Opens a slot's menu with a long press, then picks the row with this kind and option.
static bool chooseFromBag(int slot, int kind, int option) {
	int x, y;
	bagCell(slot, 320, &x, &y);
	holdFor(x + 20, y + 20, BAG_HOLD_MS + 300, 0);
	bool opened = menuOpen;
	int row = -1;
	for (int i = 0; i < menuCount; i++) {
		fprintf(testOut, "  menu %d: %s\n", i, menuEntries[i].label);
		if (menuEntries[i].kind == kind && menuEntries[i].option == option && row < 0) row = i;
	}
	panelDirty = true;
	frameTick(16.7, testScene);
	frameTick(16.7, testScene);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bag_menu.bmp");
	if (row >= 0) tapMenuRow(row);
	else pressAndHold(KEY_B, 0, 0);
	return opened && row >= 0;
}

static bool bagTest(void) {
	const int BREAD = 2309, LOGS = 1511, TINDERBOX = 590, AXE = 1351, POT = 1931;
	pressAndHold(KEY_SELECT, 0, 0); // the panel goes to the touch screen
	// The test account keeps its items between runs, so it starts empty.
	static const char* const SPAWNS[] = {"empty", "item 2309 3", "item 1511 1", "item 590 1", "item 1351 1", "item 1931 1", "item 995 12345"};
	for (int i = 0; i < 7; i++) {
		net_command(&net, SPAWNS[i]);
		gameFrames(700);
	}
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(320, widgets);
	for (int i = 0; i < count; i++) if (widgets[i].id == WIDGET_TAB_BAG) tap(widgets[i].x + 10, widgets[i].y + 10);
	gameFrames(3000);
	panelDirty = true;
	gameFrames(100);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bag.bmp");
	const NetInv* inv = bagItems();
	int held = 0;
	for (int i = 0; i < BAG_SLOTS; i++) {
		if (bagItemAt(i) < 0) continue;
		held++;
		fprintf(testOut, "  slot %d %s x%d\n", i, itemName(bagItemAt(i)), bagAmountAt(i));
	}
	fprintf(testOut, "bag tab=%d inventory=%d items=%d icons_built=%ld updates=%ld\n", panelTab, inv != NULL, held, iconsBuilt, net.invVersion);

	// A plain tap does the top option once, and the server's reply shows in the grid.
	int slot = findInBag(BREAD), before = bagAmountAt(slot);
	long actions = actionsSent, packets = net.itemActionsSent;
	if (slot >= 0) tapSlot(slot);
	gameFrames(2500);
	bool ate = slot >= 0 && actionsSent == actions + 1 && net.itemActionsSent == packets + 1;
	int left = 0;
	for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) == BREAD) left += bagAmountAt(i) ? 1 : 0;
	fprintf(testOut, "bag_eat one_press=%d bread_before=%d loaves_left=%d message=%s\n", ate, before, left, net.lastMessage);

	// Wielding removes it from the bag and changes how the player looks.
	slot = findInBag(AXE);
	long looks = net.lookUpdates, bagUpdates = net.invVersion;
	packets = net.itemActionsSent;
	if (slot >= 0) tapSlot(slot);
	gameFrames(2500);
	// The account may already hold the same axe, which swaps it back, so the bag changing is what counts.
	bool wielded = slot >= 0 && net.itemActionsSent == packets + 1 && net.invVersion > bagUpdates;
	fprintf(testOut, "bag_wield gone=%d look_updates=%ld bag_updates=%ld\n", findInBag(AXE) < 0, net.lookUpdates - looks, net.invVersion - bagUpdates);

	// The menu lists everything, and a long press sends nothing by itself.
	slot = findInBag(LOGS);
	actions = actionsSent;
	long messages = net.messages;
	bool dragged = dragTest();
	slot = findInBag(LOGS);
	actions = actionsSent;
	messages = net.messages;
	bool examined = slot >= 0 && chooseFromBag(slot, ENTRY_ITEM_EXAMINE, bagAmountAt(slot));
	gameFrames(1500);
	examined = examined && actionsSent == actions + 1 && net.messages > messages;
	fprintf(testOut, "bag_examine ok=%d message=%s\n", examined, net.lastMessage);

	// Use takes two presses: the item, then what it goes on. Neither repeats.
	int tinderbox = findInBag(TINDERBOX), logs = findInBag(LOGS);
	actions = actionsSent;
	packets = net.itemActionsSent;
	bool chose = tinderbox >= 0 && chooseFromBag(tinderbox, ENTRY_ITEM_USE, 0) && usingSlot == tinderbox;
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bag_use.bmp");
	bool nothingYet = actionsSent == actions && net.itemActionsSent == packets;
	if (logs >= 0) tapSlot(logs);
	gameFrames(6000);
	bool used = chose && nothingYet && actionsSent == actions + 1 && net.itemActionsSent == packets + 1 && usingSlot == -1;
	fprintf(testOut, "bag_use chose=%d waited=%d sent=%ld logs_left=%d message=%s\n", chose, nothingYet, net.itemActionsSent - packets, findInBag(LOGS) >= 0, net.lastMessage);

	dismissPopups();

	// Dropping uses the last option, and the slot empties.
	slot = findInBag(POT);
	bool dropped = slot >= 0 && chooseFromBag(slot, ENTRY_ITEM, 4);
	gameFrames(2500);
	dropped = dropped && findInBag(POT) < 0;
	fprintf(testOut, "bag_drop ok=%d\n", dropped);
	fflush(testOut);

	dismissPopups();

	// Every tab along both rows answers to a tap, and the options keep working from their tab.
	int reached = 0;
	count = panelLayout(320, widgets);
	for (int i = 0; i < count; i++) {
		if (widgets[i].id < WIDGET_TAB0) continue;
		int want = widgets[i].id - WIDGET_TAB0;
		tap(widgets[i].x + widgets[i].w / 2, widgets[i].y + widgets[i].h / 2);
		if (panelTab == want) reached++;
		if (want == TAB_WORN) {
			panelDirty = true;
			gameFrames(100);
			capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_tab_worn.bmp");
		}
		count = panelLayout(320, widgets);
	}
	Widget options[MAX_WIDGETS];
	panelTab = TAB_OPTIONS;
	panelDirty = true;
	gameFrames(100);
	int optionCount = panelLayout(320, options), found = 0;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_tab_options.bmp");
	for (int i = 0; i < optionCount; i++) if (options[i].id == WIDGET_GRAPHICS || options[i].id == WIDGET_AUDIO || options[i].id == WIDGET_HOUSE || options[i].id == WIDGET_LOGOUT) found++;
	bool allOptions = found == 4;
	panelTab = TAB_MAP;
	panelDirty = true;
	gameFrames(500);
	panelDirty = true;
	gameFrames(500);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_tab_map.bmp");
	fprintf(testOut, "tabs reached=%d of %d options=%d\n", reached, TAB_COUNT, allOptions);
	pressAndHold(KEY_SELECT, 0, 0);
	return dragged && reached == TAB_COUNT && allOptions && inv && held >= 5 && ate && wielded && examined && used && dropped;
}

// Drops something, walks away, and picks it up again with one tap.
static bool groundTest(int width) {
	const int POT = 1931;
	// Someone who stands still in front of the item would rightly take the tap, so find a place away from them.
	static const s16 QUIET[][2] = {{0, 0}, {3165, 3476}, {3172, 3476}, {3158, 3496}, {3172, 3496}};
	for (int i = 0; i < 5; i++) {
		if (i) {
			char text[32];
			snprintf(text, sizeof(text), "tele %d %d 0", QUIET[i][0], QUIET[i][1]);
			net_command(&net, text);
			gameFrames(5000);
		}
		int near = 0;
		for (int k = 0; k < net.npcCount; k++) if (abs(net.npcs[k].x - net.localX) < 5 && abs(net.npcs[k].y - net.localY) < 5) near++;
		fprintf(testOut, "ground place %d npcs_near=%d\n", i, near);
		if (!near) break;
	}
	net_command(&net, "item 1931 1");
	gameFrames(1500);
	int slot = findInBag(POT);
	if (slot < 0) {
		fprintf(testOut, "ground_test no pot\n");
		return false;
	}
	long version = net.groundVersion;
	net_item_action(&net, 4, BAG_INTERFACE, POT, slot);
	gameFrames(2500);
	int tileX = -1, tileY = -1;
	for (int i = 0; i < net.groundCount; i++) {
		if (net.ground[i].id != POT) continue;
		tileX = net.ground[i].x;
		tileY = net.ground[i].y;
	}
	fprintf(testOut, "ground dropped=%d seen=%d tile=%d,%d items=%d piles=%d version_changed=%d\n", findInBag(POT) < 0, tileX >= 0, tileX, tileY, net.groundCount, groundPileCount, net.groundVersion != version);
	if (tileX < 0) return false;

	net_walk(&net, net_world_x(&net) + 2, net_world_y(&net) - 2, 0);
	gameFrames(3500);
	yaw = 0;
	pitch = 0.6f;
	zoom = 8.0f;
	gameFrames(500);
	capture(gameScreen(), AUTOTEST_DIR "autotest_ground.bmp");
	int sx = 0, sy = 0;
	bool visible = projectTile(tileX + 0.5f, tileY + 0.5f, 0.05f, width, &sx, &sy) && sx >= 0 && sy >= 0 && sx < width && sy < SCREEN_H;
	// An NPC wandering over the pile rightly takes the top option, so wait for it to move on.
	buildMenu(sx, sy, width);
	for (int t = 0; t < 30 && menuCount > 0 && menuEntries[0].kind != ENTRY_GROUND; t++) {
		gameFrames(1000);
		buildMenu(sx, sy, width);
	}
	bool offered = false;
	for (int i = 0; i < menuCount; i++) {
		fprintf(testOut, "  menu %d: %s\n", i, menuEntries[i].label);
		if (menuEntries[i].kind == ENTRY_GROUND) offered = true;
	}
	bool top = menuCount > 0 && menuEntries[0].kind == ENTRY_GROUND;

	// A tap on the same tile but away from the item must walk, not pick it up.
	int edgeX = 0, edgeY = 0;
	projectTile(tileX + 0.04f, tileY + 0.04f, 0.0f, width, &edgeX, &edgeY);
	buildMenu(edgeX, edgeY, width);
	for (int t = 0; t < 30 && menuCount > 0 && menuEntries[0].kind == ENTRY_NPC; t++) { // as above
		gameFrames(1000);
		buildMenu(edgeX, edgeY, width);
	}
	// A tree or the like standing on that tile rightly comes before walking.
	bool edgeWalks = menuCount > 0 && (menuEntries[0].kind == ENTRY_WALK || menuEntries[0].kind == ENTRY_OBJECT);
	if (!edgeWalks && menuCount > 0) fprintf(testOut, "  edge top: %s\n", menuEntries[0].label);

	// Earlier runs can leave pots here too, so one fewer is what counts.
	int potsBefore = 0, potsAfter = 0;
	for (int i = 0; i < net.groundCount; i++) if (net.ground[i].id == POT && net.ground[i].x == tileX && net.ground[i].y == tileY) potsBefore++;
	long actions = actionsSent, packets = net.groundActionsSent;
	buildMenu(sx, sy, width);
	for (int t = 0; t < 30 && menuCount > 0 && menuEntries[0].kind != ENTRY_GROUND; t++) {
		gameFrames(1000);
		buildMenu(sx, sy, width);
	}
	tap(sx, sy);
	long pressed = net.groundActionsSent - packets;
	gameFrames(5000);
	bool back = findInBag(POT) >= 0;
	for (int i = 0; i < net.groundCount; i++) if (net.ground[i].id == POT && net.ground[i].x == tileX && net.ground[i].y == tileY) potsAfter++;
	bool cleared = potsAfter == potsBefore - 1;
	fprintf(testOut, "ground_take visible=%d offered=%d top=%d edge_walks=%d actions=%ld packets=%ld in_bag=%d cleared=%d\n", visible, offered, top, edgeWalks, actionsSent - actions, pressed, back, cleared);
	fflush(testOut);
	return visible && offered && top && edgeWalks && actionsSent == actions + 1 && pressed == 1 && back && cleared;
}

static void openTab(int tab) {
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(320, widgets);
	for (int i = 0; i < count; i++) if (widgets[i].id == WIDGET_TAB0 + tab) tap(widgets[i].x + widgets[i].w / 2, widgets[i].y + widgets[i].h / 2);
}

// Wears a helmet from the bag, finds it on the doll, then takes it off again.
static bool wornTest(void) {
	const int HELM = 1155, HEAD_SLOT = 0;
	pressAndHold(KEY_SELECT, 0, 0);
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "item 1155 1");
	gameFrames(1000);
	openTab(TAB_BAG);
	gameFrames(800);
	int slot = findInBag(HELM);
	if (slot >= 0) tapSlot(slot);
	gameFrames(2500);
	openTab(TAB_WORN);
	gameFrames(2500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_worn.bmp");
	bool wearing = wornItemAt(HEAD_SLOT) == HELM && findInBag(HELM) < 0;
	const NetInv* inv = net_inventory(&net, WORN_INVENTORY);
	int shown = 0;
	for (int i = 0; inv && i < inv->count; i++) {
		if (inv->items[i] < 0) continue;
		shown++;
		fprintf(testOut, "  worn slot %d %s\n", i, itemName(inv->items[i]));
	}
	fprintf(testOut, "worn tab=%d wearing=%d items=%d options=%s,%s\n", panelTab, wearing, shown, wornOptions[0], wornOptions[1]);

	// A long press lists the options and sends nothing.
	int x, y;
	wornCell(&WORN_PLACES[0], 320, &x, &y);
	long actions = actionsSent, messages = net.messages;
	holdFor(x + 18, y + 16, LONG_PRESS_MS + 300, 0);
	bool menu = menuOpen && actionsSent == actions;
	int examine = -1;
	for (int i = 0; i < menuCount; i++) {
		fprintf(testOut, "  menu %d: %s\n", i, menuEntries[i].label);
		if (menuEntries[i].kind == ENTRY_ITEM_EXAMINE) examine = i;
	}
	panelDirty = true;
	frameTick(16.7, testScene);
	gameFrames(100);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_worn_menu.bmp");
	if (examine >= 0) tapMenuRow(examine);
	gameFrames(1500);
	bool examined = examine >= 0 && actionsSent == actions + 1 && net.messages > messages;

	// A plain tap takes it off: it leaves the doll, returns to the bag, and the player's look changes.
	actions = actionsSent;
	long packets = net.itemActionsSent, looks = net.lookUpdates;
	tap(x + 18, y + 16);
	long sent = net.itemActionsSent - packets;
	gameFrames(2500);
	bool removed = wornItemAt(HEAD_SLOT) < 0 && findInBag(HELM) >= 0;
	fprintf(testOut, "worn_remove menu=%d examined=%d message=%s actions=%ld packets=%ld removed=%d look_updates=%ld\n", menu, examined, net.lastMessage, actionsSent - actions, sent, removed, net.lookUpdates - looks);
	bool tookOff = actionsSent == actions + 1 && sent == 1 && removed && net.lookUpdates > looks;

	// A crowd can offer more than fits: nothing may be lost, and every page must work.
	menuCount = 0;
	for (int i = 0; i < 12; i++) addEntry(i == 10 ? ENTRY_ITEM_EXAMINE : ENTRY_CANCEL, 995, 0, 0, 0, i == 10 ? "Examine" : "Filler", "");
	menuOpen = true;
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_menu_pages.bmp");
	long pageActions = actionsSent, pageMessages = net.messages;
	int pages = menuPageCount();
	tapMenuRow(10);
	gameFrames(1500);
	bool paged = pages == 2 && !menuOpen && actionsSent == pageActions + 1 && net.messages > pageMessages;
	fprintf(testOut, "menu_pages pages=%d reached_last_page=%d message=%s\n", pages, paged, net.lastMessage);
	fflush(testOut);
	panelTab = TAB_MAP;
	panelDirty = true;
	pressAndHold(KEY_SELECT, 0, 0);
	return paged && wearing && menu && examined && tookOff;
}

// The nearest NPC on screen with an Attack option.
static int findFoeToTap(int width, int* sx, int* sy) {
	int best = -1;
	float bestDistance = 1e9f;
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		const NpcDef* d = npcShown(n->type);
		if (!d || !n->hasModel) continue;
		bool foe = false;
		for (int op = 0; op < 5; op++) if (d->ops[op] && strcmp(d->ops[op], "Attack") == 0) foe = true;
		int x, y;
		if (!foe || !projectTile(n->viewX, n->viewY, 0.7f, width, &x, &y) || x < 10 || y < 10 || x >= width - 10 || y >= SCREEN_H - 10) continue;
		float dx = n->viewX - net.localX, dy = n->viewY - net.localY, distance = dx * dx + dy * dy;
		if (distance >= bestDistance) continue;
		bestDistance = distance;
		best = i;
		*sx = x;
		*sy = y;
	}
	return best;
}

// Scrolls a named spell into view and presses it.
static bool tapSpell(const char* name) {
	for (int i = 0; i < gridCount; i++) {
		if (!strstr(gridCells[i].name, name)) continue;
		int height = CONTENT_BOTTOM - GRID_TOP, limit = gridTotal - height, want = (i / gridColumns) * gridCellSize;
		gridScroll = want > limit ? limit : want;
		if (gridScroll < 0) gridScroll = 0;
		panelDirty = true;
		gameFrames(200);
		int x, y;
		gridPlace(i, 320, &x, &y);
		tap(x + gridCellSize / 2, y + gridCellSize / 2);
		return true;
	}
	return false;
}

// Choosing a spell sends nothing, and the press on its target is the one action.
// Finds a pixel on the nearest foe that offers the cast. The tile's projection sits at a fixed height, which can be
// above something small, so it looks lower down as a player's tap would. The target wanders, so it keeps trying.
static bool aimAtFoe(int* sx, int* sy, int* target) {
	for (int t = 0; t < 40; t++) {
		*target = findFoeToTap(320, sx, sy);
		if (*target < 0) {
			*target = 0;
			gameFrames(100);
			continue;
		}
		for (int dy = 0; dy <= 36; dy += 4) {
			buildMenu(*sx, *sy + dy, 320);
			if (menuCount > 0 && menuEntries[0].kind == ENTRY_CAST_NPC && menuEntries[0].object == net.npcs[*target].index) {
				const NpcDef* d = npcShown(net.npcs[*target].type);
				fprintf(testOut, "aim foe=%s dy=%d try=%d at=%d,%d\n", d && d->name ? d->name : "?", dy, t, *sx, *sy + dy);
				*sy += dy;
				return true;
			}
		}
		if (t % 13 == 0) {
			const NpcDef* d = npcShown(net.npcs[*target].type);
			fprintf(testOut, "aim missed foe=%s size=%d at=%d,%d first_kind=%d\n", d && d->name ? d->name : "?", d ? d->size : 0, *sx, *sy, menuCount > 0 ? menuEntries[0].kind : -1);
		}
		gameFrames(100);
	}
	return false;
}

static bool magicTabTest(void) {
	net_command(&net, "setlevel magic 99");
	gameFrames(2000);
	dismissPopups();
	net_command(&net, "item 556 200");
	gameFrames(600);
	net_command(&net, "item 558 200");
	gameFrames(600);
	net_command(&net, "item 554 200");
	gameFrames(600);
	net_command(&net, "item 561 20");
	gameFrames(600);
	net_command(&net, "item 1931 1");
	gameFrames(1000);
	openTab(TAB_MAGIC);
	for (int t = 0; t < 40 && gridCount == 0; t++) gameFrames(100);
	gameFrames(1000);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_magic.bmp");
	int targeted = 0, instant = 0;
	for (int i = 0; i < gridCount; i++) {
		if (gridCells[i].mask) targeted++;
		else if (gridCells[i].pressable) instant++;
		if (i < 6) fprintf(testOut, "  spell %d '%s' mask=%d sprite=%d\n", gridCells[i].component, gridCells[i].name, gridCells[i].mask, gridCells[i].sprite);
	}
	fprintf(testOut, "magic book=%d cells=%d targeted=%d instant=%d result=%d ms=%d members=%d\n", magicScript.iface, gridCount, targeted, instant, magicScript.result, magicScript.ms, net.members);
	if (gridCount < 40 || magicScript.result != 0) return false;

	long sent = net.spellsSent, buttons = net.buttonsSent;
	bool chose = tapSpell("Wind Strike") && castComponent >= 0;
	gameFrames(300);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_magic_chosen.bmp");
	bool quiet = net.spellsSent == sent && net.buttonsSent == buttons;
	pressAndHold(KEY_B, 0, 0);
	bool cancelled = castComponent < 0;
	fprintf(testOut, "magic chose=%d quiet=%d cancelled=%d\n", chose, quiet, cancelled);

	// Now cast it for real, on something that can be fought.
	net_command(&net, "tele 3235 3219 0");
	gameFrames(9000);
	openTab(TAB_MAGIC);
	gameFrames(500);
	tapSpell("Wind Strike");
	pressAndHold(KEY_SELECT, 0, 0);
	int sx = 0, sy = 0, target = -1;
	zoom = 14.0f;
	pitch = 0.7f; // earlier tests leave the camera wherever they needed it
	for (int i = 0; i < 48 && target < 0; i++) {
		yaw = i * (float)M_PI / 12.0f;
		gameFrames(100);
		target = findFoeToTap(320, &sx, &sy);
	}
	fprintf(testOut, "magic_aim target=%d screen=%d,%d cast=%d mask=%d game_on_bottom=%d\n", target, sx, sy, castComponent, castMask, gameOnBottom);
	int xpBefore = net.skillXp[6], runesBefore = invTotal(93, 556);
	bool offered = false;
	// The target wanders, so it can leave the spot between finding it and pressing.
	if (target >= 0) offered = aimAtFoe(&sx, &sy, &target);
	if (offered) {
		for (int i = 0; i < menuCount; i++) if (i < 5) fprintf(testOut, "  menu %d: %s\n", i, menuEntries[i].label);
		tap(sx, sy);
	}
	gameFrames(5000);
	bool cast = net.spellsSent == sent + 1 && castComponent < 0;
	fprintf(testOut, "magic_cast target=%d offered=%d sent=%ld xp=%d->%d air=%d->%d message=%.60s\n", target, offered, net.spellsSent - sent, xpBefore, net.skillXp[6], runesBefore, invTotal(93, 556), net.lastMessage);
	if (castComponent >= 0) pressAndHold(KEY_B, 0, 0);
	pressAndHold(KEY_SELECT, 0, 0);

	// A spell only for items goes to the bag, and the press on the item is the cast.
	openTab(TAB_MAGIC);
	gameFrames(800);
	long before = net.spellsSent;
	int slot = findInBag(1931);
	bool alchChose = tapSpell("Low Level Alchemy") && castComponent >= 0 && panelTab == TAB_BAG;
	gameFrames(500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_magic_alch.bmp");
	if (alchChose && slot >= 0) tapSlot(slot);
	gameFrames(4000);
	bool alched = net.spellsSent == before + 1 && findInBag(1931) < 0;
	fprintf(testOut, "magic_alch chose=%d slot=%d sent=%ld gone=%d\n", alchChose, slot, net.spellsSent - before, findInBag(1931) < 0);
	if (castComponent >= 0) pressAndHold(KEY_B, 0, 0);
	return chose && quiet && cancelled && offered && cast && alchChose && alched;
}

// Wields a weapon with a special attack, presses it once, then puts the axe back.
static bool specialTest(void) {
	const int BOW = 861, AXE = 1351;
	net_command(&net, "setlevel ranged 50"); // what a magic shortbow needs
	gameFrames(2000);
	dismissPopups();
	net_command(&net, "item 861 1");
	gameFrames(1200);
	int slot = findInBag(BOW);
	if (slot < 0) return false;
	net_item_action(&net, 1, BAG_INTERFACE, BOW, slot);
	gameFrames(1800);
	openTab(TAB_COMBAT);
	gameFrames(800);
	int special = -1;
	for (int i = 0; i < combatButtonCount; i++) if (combatButtons[i].special) special = i;
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_special.bmp");
	bool toggled = false;
	int energy = net.varps[VARP_STYLE_SPECIAL_ENERGY];
	if (special >= 0) {
		long sent = net.buttonsSent;
		int x, y, w, before = net.varps[VARP_SPECIAL_ON];
		combatPlace(special, 320, &x, &y, &w);
		tap(x + w / 2, y + 10);
		gameFrames(1500);
		toggled = net.varps[VARP_SPECIAL_ON] != before && net.buttonsSent == sent + 1;
		tap(x + w / 2, y + 10);
		gameFrames(1500);
	}
	fprintf(testOut, "special interface=%d buttons=%d special=%d energy=%d toggled=%d\n", combatIface.id, combatButtonCount, special, energy, toggled);
	int axe = findInBag(AXE);
	if (axe >= 0) {
		net_item_action(&net, 1, BAG_INTERFACE, AXE, axe);
		gameFrames(1800);
	}
	return special >= 0 && energy > 0 && toggled;
}

static void tapWidget(int id) {
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(320, widgets);
	for (int i = 0; i < count; i++) if (widgets[i].id == id) tap(widgets[i].x + widgets[i].w / 2, widgets[i].y + widgets[i].h / 2);
}

// Each setting goes off and on with one press, and the server's answer is what shows.
static bool optionsTabTest(void) {
	openTab(TAB_OPTIONS);
	gameFrames(500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_options.bmp");
	bool ok = true;
	for (int i = 0; i < 3; i++) {
		long sent = net.buttonsSent;
		bool before = optionOn(i);
		tapWidget(WIDGET_OPTION0 + i);
		gameFrames(1200);
		bool changed = optionOn(i) != before;
		tapWidget(WIDGET_OPTION0 + i);
		gameFrames(1200);
		bool back = optionOn(i) == before;
		fprintf(testOut, "option %s was=%d changed=%d back=%d sent=%ld\n", OPTION_ROWS[i].name, before, changed, back, net.buttonsSent - sent);
		ok = ok && changed && back && net.buttonsSent == sent + 2;
	}
	return ok;
}

// Adds a name with the keyboard, chooses it, then deletes it. Choosing sends nothing.
static bool socialListTest(int tab, const char* name) {
	openTab(tab);
	gameFrames(800);
	uint64_t key = net_name_key(name);
	long sent = net.socialSent;
	tapWidget(WIDGET_SOCIAL_DEL); // with nothing chosen this must do nothing
	gameFrames(200);
	bool refused = net.socialSent == sent;
	testKeyboardText = name;
	tapWidget(WIDGET_SOCIAL_ADD);
	testKeyboardText = NULL;
	gameFrames(1800);
	int row = -1;
	for (int i = 0; i < socialCount; i++) if (socialRows[i].key == key) row = i;
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, tab == TAB_FRIENDS ? AUTOTEST_DIR "autotest_friends.bmp" : AUTOTEST_DIR "autotest_ignore.bmp");
	fprintf(testOut, "social tab=%d row=%d count=%d name='%s' where='%s' state=%d refused=%d sent=%ld note='%s'\n", tab, row, socialCount, row >= 0 ? socialRows[row].name : "", row >= 0 ? socialRows[row].where : "", net.friendState, refused, net.socialSent - sent, socialNote);
	if (row < 0) return false;
	socialScroll = 0;
	tap(100, QUEST_LIST_TOP + row * QUEST_ROW_H + 6);
	gameFrames(300);
	bool chosen = socialChosen == key && net.socialSent == sent + 1;
	tapWidget(WIDGET_SOCIAL_DEL);
	gameFrames(1200);
	bool gone = true;
	for (int i = 0; i < socialCount; i++) if (socialRows[i].key == key) gone = false;
	fprintf(testOut, "social chosen=%d gone=%d sent=%ld\n", chosen, gone, net.socialSent - sent);
	return refused && chosen && gone && net.socialSent == sent + 2;
}

static bool chatHas(int kind, const char* text) {
	long first = net.chatVersion > NET_CHAT_LINES ? net.chatVersion - NET_CHAT_LINES : 0;
	for (long i = first; i < net.chatVersion; i++) {
		const NetChat* line = &net.chat[i % NET_CHAT_LINES];
		if (line->kind == kind && strstr(line->text, text)) return true;
	}
	return false;
}

// Messages go through the server and back, which proves both packing and unpacking.
static bool chatFocusTest(void) {
	bool ok = true;
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(500);
	long sent = net.chatSent;
	testKeyboardText = "hello from the three ds";
	tapWidget(WIDGET_CHAT_SAY);
	for (int t = 0; t < 40 && !chatHas(NET_CHAT_PUBLIC, "ello from the three ds"); t++) gameFrames(100);
	bool heard = chatHas(NET_CHAT_PUBLIC, "ello from the three ds");
	fprintf(testOut, "chat_public heard=%d sent=%ld lines=%ld\n", heard, net.chatSent - sent, net.chatVersion);
	ok = ok && heard && net.chatSent == sent + 1;

	// A second client logged in as chatpal is there to receive this.
	openTab(TAB_FRIENDS);
	gameFrames(500);
	testKeyboardText = "chatpal";
	tapWidget(WIDGET_SOCIAL_ADD);
	uint64_t pal = net_name_key("chatpal");
	int online = 0;
	for (int t = 0; t < 300 && !online; t++) {
		gameFrames(100);
		for (int i = 0; i < net.friendCount; i++) if (net.friends[i].key == pal && net.friends[i].world > 0) online = 1;
	}
	gameFrames(300);
	int row = -1;
	for (int i = 0; i < socialCount; i++) if (socialRows[i].key == pal) row = i;
	fprintf(testOut, "chat_friend online=%d row=%d where='%s'\n", online, row, row >= 0 ? socialRows[row].where : "");
	if (row >= 0) tap(100, QUEST_LIST_TOP + row * QUEST_ROW_H + 6);
	gameFrames(300);
	sent = net.chatSent;
	testKeyboardText = "a private word";
	tapWidget(WIDGET_SOCIAL_MSG);
	for (int t = 0; t < 40 && !chatHas(NET_CHAT_TO, "private word"); t++) gameFrames(100);
	bool echoed = chatHas(NET_CHAT_TO, "private word");
	fprintf(testOut, "chat_private echoed=%d sent=%ld online=%d\n", echoed, net.chatSent - sent, online);
	ok = ok && online && echoed && net.chatSent == sent + 1;
	gameFrames(300);
	if (socialChosen) tapWidget(WIDGET_SOCIAL_DEL);
	gameFrames(800);

	openTab(TAB_CLAN);
	gameFrames(500);
	testKeyboardText = "2009scape";
	tapWidget(WIDGET_SOCIAL_ADD);
	for (int t = 0; t < 40 && !net.clanOwner; t++) gameFrames(100);
	gameFrames(500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_clan.bmp");
	char owner[16];
	net_name_from_key(net.clanOwner, owner, sizeof(owner));
	fprintf(testOut, "chat_clan owner='%s' members=%d last='%.60s'\n", owner, net.clanCount, net.lastMessage);
	if (net.clanOwner) {
		tapWidget(WIDGET_TAB_CHAT);
		gameFrames(300);
		testKeyboardText = "/clan words here";
		tapWidget(WIDGET_CHAT_SAY);
		for (int t = 0; t < 40 && !chatHas(NET_CHAT_CLAN, "lan words here"); t++) gameFrames(100);
		fprintf(testOut, "chat_clan_message heard=%d\n", chatHas(NET_CHAT_CLAN, "lan words here"));
		openTab(TAB_CLAN);
		gameFrames(300);
		tapWidget(WIDGET_SOCIAL_ADD);
		for (int t = 0; t < 40 && net.clanOwner; t++) gameFrames(100);
		fprintf(testOut, "chat_clan_left left=%d\n", net.clanOwner == 0);
	}
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_chat.bmp");
	return ok;
}

// Corner messages and overhead chat: seen, limited, and gone again in time.
static bool overlayFocusTest(void) {
	net_command(&net, "tele 3222 3218 0");
	gameFrames(9000);
	yaw = 0;
	pitch = 0.6f;
	zoom = 12.0f;
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(6000); // anything from logging in has gone by now
	int idle = overlayRowCount;
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(320, widgets);
	(void)count;
	openTab(TAB_BAG);
	gameFrames(300);
	long before = net.chatVersion;
	net_chat_public(&net, "Hello up here!", 0, 0);
	for (int t = 0; t < 40 && net.chatVersion == before; t++) gameFrames(100);
	gameFrames(400);
	capture(gameScreen(), AUTOTEST_DIR "autotest_overlay.bmp");
	bool over = net.self.overhead[0] && overlayRowCount >= 1;
	int rows = overlayRowCount;
	long drawn = overlayVerts;
	u32 started = (u32)nowMs();
	for (int i = 0; i < 6; i++) {
		char text[40];
		snprintf(text, sizeof(text), "message number %d", i);
		net_chat_public(&net, text, 0, 0);
		gameFrames(1000);
	}
	int flood = overlayRowCount;
	capture(gameScreen(), AUTOTEST_DIR "autotest_overlay_flood.bmp");
	net_chat_public(&net, "this one is long enough that it has to wrap on to a second row of text ok", 0, 0);
	gameFrames(1000);
	capture(gameScreen(), AUTOTEST_DIR "autotest_overlay_long.bmp");
	int wrapped = overlayRowCount;
	gameFrames(5600);
	int after = overlayRowCount;
	long maxUntil = (long)((u32)nowMs() - started);
	fprintf(testOut, "overlay fonts=%d small=%d big=%d idle=%d shown=%d rows=%d verts=%ld flood=%d wrapped=%d after=%d ms=%ld overhead='%s'\n", fontsLoaded, smallFont.lineHeight, overheadFont.lineHeight, idle, over, rows, drawn, flood, wrapped, after, maxUntil, net.self.overhead);
	return fontsLoaded && idle == 0 && over && flood <= OVERLAY_ROWS && flood >= 2 && after == 0;
}

// Logs out, fails a login, logs back in, and checks the game comes back whole.
static bool loginFocusTest(bool* sceneReady) {
	const int LOG_IN_X = LOGIN_BUTTON_X + 10, LOG_IN_Y = LOGIN_BUTTON_Y + 10;
	openTab(TAB_OPTIONS);
	gameFrames(800);
	long sent = net.buttonsSent;
	tapWidget(WIDGET_LOGOUT);
	for (int t = 0; t < 150 && online; t++) gameFrames(100);
	bool out = !online;
	fprintf(testOut, "logout left=%d sent=%ld clean=%d error='%s'\n", out, net.buttonsSent - sent, net.loggedOut, net.error);
	if (!out) return false;
	bool clean = net.loggedOut || logoutPressed;
	endSession();
	*sceneReady = false;
	loginOpen(clean ? "" : "Connection lost.");
	gameFrames(0);
	gspWaitForVBlank();
	capture(GFX_TOP, AUTOTEST_DIR "autotest_login_top.bmp");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_login.bmp");
	password[0] = 0;
	bool titleSong = !audioReady;
	for (int t = 0; t < 100 && !titleSong; t++) {
		svcSleepThread(100 * 1000000LL);
		LightLock_Lock(&musicLock);
		titleSong = music.state == MUSIC_STEADY && music_playing(musicPlayer) && music.playing && titleGroup >= 0;
		LightLock_Unlock(&musicLock);
	}
	fprintf(testOut, "title_song=%d group=%d sounds_left=%d no_firmware=%d\n", titleSong, titleGroup, soundQueueCount + soundPlaceCount, audioNoFirmware);
	int result = loginPress(LOG_IN_X, LOG_IN_Y, sceneReady);
	bool wantsPassword = result == LOGIN_STAY && strstr(loginMessage, "password") != NULL;
	fprintf(testOut, "login_empty stay=%d message='%s'\n", wantsPassword, loginMessage);

	// Typing goes through the fields. Pressing straight after logging out gets one answer and no retry,
	// since the server holds the account for a moment. This local server does not check passwords.
	testKeyboardText = "password1";
	loginPress(LOGIN_FIELD_X + 20, LOGIN_PASS_Y + 8, sceneReady);
	bool typed = strcmp(password, "password1") == 0;
	result = loginPress(LOG_IN_X, LOG_IN_Y, sceneReady);
	bool refused = result == LOGIN_STAY;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_login_refused.bmp");
	fprintf(testOut, "login_refused typed=%d refused=%d reply=%d message='%s'\n", typed, refused, net.reply, loginMessage);
	for (int attempt = 0; attempt < 8 && result == LOGIN_STAY; attempt++) {
		svcSleepThread(8000000000LL);
		result = loginPress(LOG_IN_X, LOG_IN_Y, sceneReady);
		fprintf(testOut, "login_attempt %d result=%d reply=%d message='%s'\n", attempt, result, net.reply, loginMessage);
	}
	if (result != LOGIN_DONE) return false;
	gameFrames(3000);
	bool inLobby = net.inLobby;
	Widget widgets[MAX_WIDGETS];
	panelLayout(320, widgets);
	if (net.inLobby) pressAndHold(KEY_TOUCH, widgets[0].x + widgets[0].w / 2, widgets[0].y + widgets[0].h / 2);
	gameFrames(6000);
	openTab(TAB_BAG);
	gameFrames(1000);
	int items = 0;
	for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) >= 0) items++;
	openTab(TAB_QUESTS);
	gameFrames(1500);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_login_back.bmp");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_login_quests.bmp");
	fprintf(testOut, "login_back lobby=%d scene=%d items=%d quest_rows=%d npcs=%d password_kept=%d linear_free_kb=%lu\n", inLobby, *sceneReady, items, questRowCount, net.npcCount, password[0] != 0, (unsigned long)(linearSpaceFree() >> 10));
	fprintf(testOut, "song_after_login=%d jingle=%d\n", musicGroup, musicJingle);
	return titleSong && wantsPassword && typed && *sceneReady && !net.inLobby && questRowCount > 100 && password[0] == 0;
}

// Opens a skill's guide with one press, turns a section, and closes it.
static bool guideFocusTest(void) {
	openTab(TAB_STATS);
	gameFrames(800);
	int x, y;
	statsCell(17, 320, &x, &y); // Woodcutting
	long sent = net.buttonsSent;
	tap(x + 20, y + 15);
	for (int t = 0; t < 60 && !(guideActive() && guidePieceCount > 0); t++) gameFrames(100);
	gameFrames(1500);
	if (guideActive() && guideKind->iface == 741) {
		// Straight after a level-up the first press shows that news, and the next one the guide.
		panelDirty = true;
		gameFrames(200);
		capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_guide_levelup.bmp");
		fprintf(testOut, "guide levelup pieces=%d height=%d\n", guidePieceCount, guideTotal);
		tap(320 - 20, 10);
		for (int t = 0; t < 30 && guideActive(); t++) gameFrames(100);
		sent = net.buttonsSent;
		tap(x + 20, y + 15);
		for (int t = 0; t < 60 && !(guideActive() && guidePieceCount > 0); t++) gameFrames(100);
	}
	gameFrames(2500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_guide.bmp");
	int items = 0, texts = 0;
	for (int i = 0; i < guidePieceCount; i++) {
		if (guidePieces[i].kind == PIECE_ITEM) items++;
		if (guidePieces[i].kind == PIECE_TEXT) texts++;
	}
	fprintf(testOut, "guide open=%d sent=%ld title='%s' section='%s' xp='%s' pieces=%d items=%d texts=%d height=%d result=%d ms=%d\n", guideActive(), net.buttonsSent - sent, guideTitle, guideSection, guideXp, guidePieceCount, items, texts, guideTotal, guideScripts[0].result, guideScripts[0].ms);
	if (!guideActive()) return false;
	bool opened = net.buttonsSent == sent + 1 && texts > 3 && guideScripts[0].result == 0;
	char first[32];
	snprintf(first, sizeof(first), "%s", guideSection);
	dragStylus(100, 200, 100, 80, 0);
	gameFrames(500);
	int scrolled = guideScroll;
	bool quiet = net.buttonsSent == sent + 1;
	sent = net.buttonsSent;
	tap(320 - CLOSE_W - 6 - GUIDE_ARROW_W / 2, 28);
	for (int t = 0; t < 40 && strcmp(first, guideSection) == 0; t++) gameFrames(100);
	gameFrames(2000);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_guide_next.bmp");
	bool turned = strcmp(first, guideSection) != 0 && net.buttonsSent == sent + 1;
	fprintf(testOut, "guide scrolled=%d quiet=%d turned=%d section='%s' pieces=%d\n", scrolled, quiet, turned, guideSection, guidePieceCount);
	tap(320 - 20, 10);
	for (int t = 0; t < 30 && guideActive(); t++) gameFrames(100);
	bool closed = !guideActive();
	fprintf(testOut, "guide closed=%d\n", closed);
	return opened && scrolled > 0 && quiet && turned && closed;
}

static int bagCount(int id) {
	return invTotal(93, id);
}

static void testCommands(const char* const* list, int count);
static bool pageWait(int kind);
static void wideShot(const char* path);
static bool dialogPressFirst(void);

// Where a slot is on the page, scrolling to it if need be.
static void pagePlace(int slot, int* x, int* y) {
	int place = slot;
	if (pageIsBank()) for (int i = 0; i < bankViewCount; i++) if (bankView[i] == slot) place = i;
	pageScroll = 0;
	pageCell(place, 320, x, y);
	if (*y + PAGE_CELL_H > PAGE_BOTTOM) {
		scrollList(&pageScroll, *y - pageTop(), PAGE_BOTTOM - pageTop(), pageTotal(320));
		pageCell(place, 320, x, y);
	}
}

static void tapPageSlot(int slot) {
	int x, y;
	pagePlace(slot, &x, &y);
	tap(x + 20, y + 18);
}

// Holds on a slot and picks the option whose label starts with this.
static bool pageMenuPick(int slot, const char* label) {
	int x, y;
	pagePlace(slot, &x, &y);
	gameFrames(100);
	holdFor(x + 20, y + 18, BAG_HOLD_MS + 300, 0);
	gameFrames(200);
	if (!menuOpen) return false;
	for (int i = 0; i < menuCount; i++) {
		if (strncmp(menuEntries[i].label, label, strlen(label)) != 0) continue;
		tapMenuRow(i);
		return true;
	}
	return false;
}

static int pageFind(int id) {
	const NetInv* inv = pageInventory();
	for (int i = 0; inv && i < inv->count; i++) if (inv->items[i] == id) return i;
	return -1;
}

static void tapPageButton(int number) {
	tap(4 + number * (PAGE_BUTTON_W + 4) + 20, PAGE_BUTTON_Y + 8);
	gameFrames(800);
}

// Moves logs in and out of the bank, one press each, including a typed amount and notes.
static bool bankFocusTest(void) {
	const int LOGS = 1511, NOTED = 1512;
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "item 1511 6");
	gameFrames(1000);
	net_command(&net, "bank");
	for (int t = 0; t < 40 && !pageActive(); t++) gameFrames(100);
	gameFrames(2000);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bank.bmp");
	const NetInv* bank = net_inventory(&net, BANK_INVENTORY);
	fprintf(testOut, "bank open=%d slots=%d inv=%d\n", pageActive(), pageSlots(), bank ? bank->count : -1);
	if (!pageActive()) return false;

	tapPageButton(0); // over to the bag
	int slot = pageFind(LOGS);
	long sent = net.buttonsSent;
	tapPageSlot(slot);
	gameFrames(1200);
	bool one = bagCount(LOGS) == 5 && net.buttonsSent == sent + 1;
	bool all = pageMenuPick(pageFind(LOGS), "Deposit-All");
	gameFrames(1200);
	all = all && bagCount(LOGS) == 0;
	fprintf(testOut, "bank_deposit one=%d all=%d left=%d\n", one, all, bagCount(LOGS));
	tapPageButton(0); // back to the bank
	panelDirty = true;
	gameFrames(800);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bank_items.bmp");
	slot = pageFind(LOGS);
	tapPageSlot(slot);
	gameFrames(1200);
	bool withdrew = bagCount(LOGS) == 1;
	testKeyboardText = "2";
	bool picked = pageMenuPick(pageFind(LOGS), "Withdraw-X");
	for (int t = 0; t < 30 && testKeyboardText; t++) gameFrames(100);
	gameFrames(1500);
	bool typed = picked && bagCount(LOGS) == 3;
	testKeyboardText = NULL;
	fprintf(testOut, "bank_withdraw one=%d x_picked=%d typed=%d bag=%d prompt='%s' last=%d\n", withdrew, picked, typed, bagCount(LOGS), net.promptText, net.varps[LAST_AMOUNT_VARP]);
	tapPageButton(1); // notes on
	bool notes = bankNotes();
	tapPageSlot(pageFind(LOGS));
	gameFrames(1200);
	bool noted = bagCount(NOTED) == 1;
	tapPageButton(1);
	fprintf(testOut, "bank_notes on=%d noted=%d off=%d\n", notes, noted, !bankNotes());
	tap(320 - 20, 8);
	for (int t = 0; t < 30 && pageActive(); t++) gameFrames(100);
	bool closed = !pageActive();
	fprintf(testOut, "bank_closed=%d\n", closed);
	return one && all && withdrew && typed && notes && noted && !bankNotes() && closed;
}

static int bankSlotOf(int id) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	for (int i = 0; inv && i < inv->count; i++) if (inv->items[i] == id) return i;
	return -1;
}

static int bankTabOf(int id) {
	int slot = bankSlotOf(id);
	for (int tab = 1; tab <= bankTabCount(); tab++) if (slot >= bankTabStart(tab) && slot < bankTabStart(tab) + bankTabSize(tab)) return tab;
	return 0;
}

static void tapBankTab(int tab) {
	tap(2 + tab * BANK_TAB_W + 15, PAGE_TOP + 9);
	gameFrames(1300);
}

static void bankShot(const char* path) {
	panelDirty = true;
	gameFrames(1200);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, path);
}

static void bankReport(const char* when) {
	fprintf(testOut, "banktabs %s: tabs=%d open=%d shown=%d sizes=", when, bankTabCount(), bankTabOpen(), bankViewCount);
	for (int i = 1; i <= BANK_TABS; i++) fprintf(testOut, "%d ", bankTabSize(i));
	fprintf(testOut, "logs=%d/%d oak=%d/%d moving=%d\n", bankTabOf(1511), bankSlotOf(1511), bankTabOf(1521), bankSlotOf(1521), bankMoving);
	fflush(testOut);
}

// Makes a tab, fills it, reorders it, searches, and takes the tab apart again.
static bool bankTabsFocusTest(void) {
	static const char* const SETUP[] = {"empty", "item 1511 3", "item 1521 3", "item 1519 3", "item 995 700", "bank"};
	testCommands(SETUP, 6);
	if (!pageWait(PAGE_BANK)) return false;
	gameFrames(2500);
	if (bankTabOpen() != 0) tapBankTab(0);
	while (bankTabCount() > 0) { // left from another time
		int before = bankTabCount();
		tapBankTab(1);
		tapBankTab(1);
		if (menuOpen) tapMenuRow(1);
		gameFrames(1500);
		if (bankTabCount() == before) return false;
	}
	tapPageButton(0);
	const int THINGS[] = {1511, 1521, 1519, 995};
	for (int i = 0; i < 4; i++) {
		pageMenuPick(pageFind(THINGS[i]), "Deposit-All");
		gameFrames(1000);
	}
	tapPageButton(0);
	bankReport("start");
	long sent = net.itemMovesSent;
	bool picked = pageMenuPick(bankSlotOf(1511), "Move");
	gameFrames(400);
	bankShot(AUTOTEST_DIR "autotest_banktabs_move.bmp");
	picked = picked && bankMoving >= 0;
	tapBankTab(1); // "New"
	bool made = picked && bankTabCount() == 1 && bankTabOf(1511) == 1 && net.itemMovesSent == sent + 1;
	bankReport("new tab");
	pageMenuPick(bankSlotOf(1521), "Move");
	gameFrames(300);
	tapBankTab(1);
	bool joined = bankTabSize(1) == 2 && bankTabOf(1521) == 1;
	pageMenuPick(bankSlotOf(995), "Move");
	gameFrames(300);
	tapBankTab(2);
	bool second = bankTabCount() == 2 && bankTabOf(995) == 2;
	bankReport("two tabs");
	bankShot(AUTOTEST_DIR "autotest_banktabs_all.bmp");
	wideShot(AUTOTEST_DIR "autotest_banktabs_wide.bmp");
	tapBankTab(1);
	bool opened = bankTabOpen() == 1 && bankViewCount == 2;
	bankShot(AUTOTEST_DIR "autotest_banktabs_one.bmp");
	int logs = bankSlotOf(1511), oak = bankSlotOf(1521);
	pageMenuPick(logs, "Move");
	gameFrames(300);
	tapPageSlot(oak);
	gameFrames(1300);
	bool swapped = bankSlotOf(1511) == oak && bankSlotOf(1521) == logs;
	pageMenuPick(oak, "Move");
	gameFrames(300);
	int inserting = net.varps[BANK_INSERT_VARP];
	tapPageButton(1);
	gameFrames(700);
	bool toggled = net.varps[BANK_INSERT_VARP] != inserting;
	tapPageButton(1);
	tapPageButton(0); // Cancel
	bool cancelled = bankMoving < 0 && net.varps[BANK_INSERT_VARP] == inserting;
	bankReport("reordered");
	tapPageButton(0); // what is put in while a tab is open goes into that tab
	net_command(&net, "item 1517 1");
	gameFrames(1200);
	int maple = pageFind(1517), had = bankSlotOf(1517);
	if (maple >= 0) tapPageSlot(maple);
	gameFrames(1300);
	bool intoTab = had >= 0 || bankTabOf(1517) == 1;
	tapPageButton(0);
	bankReport("deposited");
	fprintf(testOut, "banktabs made=%d joined=%d second=%d opened=%d swapped=%d toggled=%d cancelled=%d into_tab=%d\n", made, joined, second, opened, swapped, toggled, cancelled, intoTab);
	long pressed = net.buttonsSent;
	testKeyboardText = "LOGS";
	tapPageButton(2);
	for (int t = 0; t < 40 && (testKeyboardText || bankSearching()); t++) gameFrames(100);
	testKeyboardText = NULL;
	gameFrames(300);
	bankShot(AUTOTEST_DIR "autotest_banktabs_find.bmp");
	int found = bankViewCount;
	bool matched = found >= 3;
	const NetInv* bank = net_inventory(&net, BANK_INVENTORY);
	for (int i = 0; i < found; i++) if (!strstr(itemName(bank->items[bankView[i]]), "ogs")) matched = false;
	matched = matched && net.buttonsSent == pressed;
	tapPageSlot(bankSlotOf(1519));
	gameFrames(1300);
	bool took = bagCount(1519) == 1;
	tapPageButton(2);
	bool cleared = !bankFind[0] && bankViewCount > 0;
	if (bankTabOpen() != 2) tapBankTab(2);
	tapBankTab(2);
	bankShot(AUTOTEST_DIR "autotest_banktabs_menu.bmp");
	bool menu = menuOpen && menuCount == 3;
	if (menu) tapMenuRow(1);
	gameFrames(1500);
	bool gone = bankTabCount() == 1 && bankTabOf(995) == 0 && bankTabOpen() == 0;
	bankReport("collapsed");
	tapBankTab(1); // take the last tab apart by hand while it is open, then start another
	for (int k = 0; k < 6 && bankTabCount() > 0; k++) {
		pageMenuPick(bankView[0], "Move");
		gameFrames(300);
		tapBankTab(0);
	}
	bool byHand = bankTabCount() == 0 && bankTabOpen() == 0;
	pageMenuPick(bankSlotOf(1511), "Move");
	gameFrames(300);
	tapBankTab(1);
	bool stayed = bankTabCount() == 1 && bankTabOf(1511) == 1 && bankTabOpen() == 0 && bankViewCount > 1;
	bankReport("again");
	fprintf(testOut, "banktabs by_hand=%d stayed=%d\n", byHand, stayed);
	tapPageButton(3); // Deposit asks what to put in
	for (int t = 0; t < 30 && !dialogActive(); t++) gameFrames(100);
	bool asked = dialogActive();
	bankShot(AUTOTEST_DIR "autotest_banktabs_deposit.bmp");
	if (asked) dialogPressFirst();
	gameFrames(1800);
	bool emptied = bagCount(1519) == 0;
	fprintf(testOut, "banktabs found=%d matched=%d took=%d cleared=%d menu=%d gone=%d asked=%d emptied=%d page=%d\n", found, matched, took, cleared, menu, gone, asked, emptied, pageKind);
	return made && joined && second && opened && swapped && toggled && cancelled && intoTab && matched && took && cleared && menu && gone && asked && emptied && byHand && stayed;
}

// The diary in the quest tab: swapping over, its rows, one area's journal, and back.
static bool diaryFocusTest(void) {
	openTab(TAB_QUESTS);
	for (int t = 0; t < 80 && questRowCount == 0; t++) gameFrames(100);
	gameFrames(500);
	long sent = net.buttonsSent;
	bankShot(AUTOTEST_DIR "autotest_diary_quests.bmp");
	tap(280, CONTENT_TOP + 7);
	for (int t = 0; t < 40 && !diaryAvailable; t++) gameFrames(100);
	bool swapped = diaryAvailable && net.buttonsSent == sent + 1;
	gameFrames(500);
	bankShot(AUTOTEST_DIR "autotest_diary.bmp");
	wideShot(AUTOTEST_DIR "autotest_diary_wide.bmp");
	int opened = 0;
	for (int row = 1; row < DIARY_ROWS && swapped; row++) {
		if (!diaryRowIsArea(row)) continue;
		scrollList(&diaryScroll, row * QUEST_ROW_H - 30, CONTENT_BOTTOM - QUEST_LIST_TOP, DIARY_ROWS * QUEST_ROW_H);
		tap(100, QUEST_LIST_TOP + row * QUEST_ROW_H - diaryScroll + 7);
		for (int t = 0; t < 40 && !journalOpen; t++) gameFrames(100);
		gameFrames(700);
		fprintf(testOut, "diary %s: journal=%d title='%s' rows=%d\n", DIARY[row].text, journalOpen, journalTitle, journalRowCount);
		if (journalOpen && strstr(journalTitle, "Achievement Diary") && journalRowCount > 20) opened++;
		if (row == 1) bankShot(AUTOTEST_DIR "autotest_diary_journal.bmp");
		tap(300, 8);
		for (int t = 0; t < 40 && journalOpen; t++) gameFrames(100);
	}
	net_command(&net, "completediaries");
	gameFrames(2500);
	diaryScroll = 0;
	bankShot(AUTOTEST_DIR "autotest_diary_end.bmp");
	tap(280, CONTENT_TOP + 7);
	for (int t = 0; t < 40 && diaryAvailable; t++) gameFrames(100);
	gameFrames(800);
	bool back = !diaryAvailable && questAvailable && questRowCount > 100;
	fprintf(testOut, "diary swapped=%d areas=%d back=%d\n", swapped, opened, back);
	return swapped && opened == 6 && back;
}

// What the tab behind a page answers to, counted over the whole panel. While a page covers it, that must be nothing.
static int tabSpotsFound(int tab, int width) {
	int before = panelTab, found = 0;
	panelTab = tab;
	for (int y = 0; y < SCREEN_H; y += 4)
		for (int x = 0; x < width; x += 4)
			if (bagSlotAt(x, y, width) >= 0 || wornSlotAt(x, y, width) >= 0 || statsPlaceAt(x, y, width) >= 0 || combatButtonAt(x, y, width) >= 0 || summonButtonAt(x, y, width) >= 0) found++;
	panelTab = before;
	return found;
}

static int tabSpotsAll(int width, int* tabs) {
	static const int TABS[] = {TAB_BAG, TAB_WORN, TAB_STATS, TAB_COMBAT};
	int all = 0;
	*tabs = 0;
	for (int i = 0; i < 4; i++) {
		int found = tabSpotsFound(TABS[i], width);
		all += found;
		if (found) (*tabs)++;
	}
	return all;
}

// A slot of the page lying over a filled slot of the bag tab, which is where a press could go through.
static int pageSlotOverBag(int item, int width) {
	const NetInv* inv = pageInventory();
	for (int i = 0; inv && i < inv->count; i++) {
		int px, py;
		if (inv->items[i] != item) continue;
		pageCell(i, width, &px, &py);
		px += 20;
		py += 18;
		for (int slot = 0; slot < BAG_SLOTS; slot++) {
			int x, y;
			bagCell(slot, width, &x, &y);
			if (bagItemAt(slot) >= 0 && px >= x && py >= y && px < x + BAG_CELL_W && py < y + BAG_CELL_H) return i;
		}
	}
	return -1;
}

static void cursorPress(u32 key, int x, int y) {
	cursorX = (float)x;
	cursorY = (float)y;
	handleInput(key, key, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
}

// Sells with the bag tab behind the shop, by stylus or by cursor: the first option by a press, then one from the menu.
static bool shopOverBagTest(bool cursor) {
	const int LOGS = 1511, width = cursor ? 400 : 320;
	pageScroll = 0;
	int slot = pageSlotOverBag(LOGS, width), x, y;
	if (slot < 0) {
		fprintf(testOut, "shop over bag cursor=%d: no slot\n", cursor);
		return false;
	}
	pageCell(slot, width, &x, &y);
	x += 20;
	y += 18;
	long sent = net.buttonsSent, messages = net.messages;
	if (cursor) cursorPress(KEY_A, x, y);
	else tap(x, y);
	gameFrames(1000);
	bool valued = net.buttonsSent == sent + 1 && net.messages > messages && strstr(net.lastMessage, "shop will buy");
	fprintf(testOut, "shop over bag cursor=%d slot=%d valued=%d last='%.60s'\n", cursor, slot, valued, net.lastMessage);
	if (menuOpen) closeMenu();
	cancelUse();
	if (cursor) cursorPress(KEY_Y, x, y);
	else holdFor(x, y, BAG_HOLD_MS + 300, 0);
	gameFrames(200);
	int logs = bagCount(LOGS), coins = bagCount(995), pick = -1;
	bool page = menuOpen && menuEntries[0].kind == ENTRY_PAGE;
	for (int i = 0; menuOpen && i < menuCount; i++) if (strncmp(menuEntries[i].label, "Sell 1 ", 7) == 0) pick = i;
	fprintf(testOut, "shop over bag cursor=%d menu=%d page=%d first='%s'\n", cursor, menuOpen, page, menuOpen ? menuEntries[0].label : "");
	panelDirty = true;
	gameFrames(1200);
	capture(cursor ? GFX_TOP : GFX_BOTTOM, cursor ? AUTOTEST_DIR "autotest_shop_over_wide.bmp" : AUTOTEST_DIR "autotest_shop_over.bmp");
	if (pick >= 0) tapMenuRow(pick);
	else if (menuOpen) closeMenu();
	gameFrames(1500);
	bool sold = pick >= 0 && bagCount(LOGS) == logs - 1 && bagCount(995) > coins;
	fprintf(testOut, "shop over bag cursor=%d sold=%d logs=%d->%d coins=%d->%d\n", cursor, sold, logs, bagCount(LOGS), coins, bagCount(995));
	return valued && page && sold;
}

// Trades with a shopkeeper: value, buy and sell, each a single press.
static bool shopFocusTest(void) {
	net_command(&net, "tele 3212 3246 0");
	gameFrames(9000);
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "item 995 2000");
	gameFrames(1000);
	net_command(&net, "item 1511 20");
	gameFrames(1000);
	int option = -1, index = -1;
	for (int i = 0; i < net.npcCount && index < 0; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		for (int op = 0; d && op < 5; op++) if (d->ops[op] && strcmp(d->ops[op], "Trade") == 0) {
			option = op;
			index = net.npcs[i].index;
		}
	}
	fprintf(testOut, "shop keeper index=%d option=%d\n", index, option);
	if (index < 0) return false;
	net_npc_action(&net, option, index);
	for (int t = 0; t < 120 && !pageActive(); t++) gameFrames(100);
	gameFrames(2500);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_shop.bmp");
	const NetInv* stock = pageInventory();
	fprintf(testOut, "shop open=%d kind=%d slots=%d title='%s'\n", pageActive(), pageKind, pageSlots(), net_component_text(&net, 620 << 16 | 22) ? net_component_text(&net, 620 << 16 | 22) : "");
	if (!pageActive() || !stock || pageSlots() == 0) return false;
	int item = stock->items[0];
	long sent = net.buttonsSent, messages = net.messages;
	tapPageSlot(0);
	gameFrames(1000);
	bool valued = net.messages > messages && net.buttonsSent == sent + 1;
	char value[80];
	snprintf(value, sizeof(value), "%s", net.lastMessage);
	int coins = bagCount(995), before = bagCount(item);
	bool picked = pageMenuPick(0, "Buy 1");
	gameFrames(1500);
	bool bought = picked && bagCount(item) == before + 1 && bagCount(995) < coins;
	fprintf(testOut, "shop value=%d '%.50s' bought=%d coins=%d->%d\n", valued, value, bought, coins, bagCount(995));
	tapPageButton(0);
	panelDirty = true;
	gameFrames(500);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_shop_bag.bmp");
	coins = bagCount(995);
	bool sold = pageMenuPick(pageFind(item), "Sell 1");
	gameFrames(1500);
	sold = sold && bagCount(item) == before;
	fprintf(testOut, "shop sold=%d coins_now=%d last='%.60s'\n", sold, bagCount(995), net.lastMessage);
	int tab = panelTab, tabs, tabsAfter;
	panelTab = TAB_BAG;
	panelDirty = true;
	bool stylus = shopOverBagTest(false);
	handleInput(KEY_SELECT, KEY_SELECT, NO_TOUCH, NO_PAD);
	gameFrames(500);
	bool cursor = shopOverBagTest(true);
	handleInput(KEY_SELECT, KEY_SELECT, NO_TOUCH, NO_PAD);
	gameFrames(500);
	int covered = tabSpotsAll(320, &tabs) + tabSpotsAll(400, &tabs);
	tap(320 - 20, 8);
	for (int t = 0; t < 30 && pageActive(); t++) gameFrames(100);
	bool closed = !pageActive();
	int open = tabSpotsAll(320, &tabsAfter);
	tapSlot(findInBag(1511)); // with the shop gone the tab must answer again
	bool bagBack = usingSlot >= 0 || menuOpen;
	cancelUse();
	panelTab = tab;
	fprintf(testOut, "shop over tabs stylus=%d cursor=%d covered_spots=%d open_spots=%d open_tabs=%d bag_back=%d\n", stylus, cursor, covered, open, tabsAfter, bagBack);
	return valued && bought && sold && closed && stylus && cursor && covered == 0 && tabsAfter >= 3 && bagBack; // the fighting tab has nothing to press until it is first shown
}

// Starts a fight and waits for a splat to land, then checks it goes away on time.
static bool hitsFocusTest(void) {
	net_command(&net, "tele 3235 3219 0");
	gameFrames(9000);
	zoom = 12.0f;
	pitch = 0.7f;
	// Someone who has not been hit has all zeroes here, which must not pass for a time still to come.
	int untouched = 0, marked = 0;
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		bool never = n->barUntil == 0, shows = (s32)(n->barUntil - (u32)nowMs()) > 0;
		for (int k = 0; k < 4; k++) {
			never &= n->hitUntil[k] == 0;
			shows |= (s32)(n->hitUntil[k] - (u32)nowMs()) > 0;
		}
		if (!never) continue;
		untouched++;
		if (shows) marked++;
	}
	fprintf(testOut, "hits untouched=%d wrongly_marked=%d\n", untouched, marked);
	capture(gameScreen(), AUTOTEST_DIR "autotest_hits_none.bmp");
	int marks = 0;
	for (int i = 0; i < HIT_KINDS; i++) if (hitMarks[i].count) marks++;
	fprintf(testOut, "hits sprites marks=%d bar=%d,%d size=%dx%d mark0=%d runs\n", marks, hitBars[0].count, hitBars[1].count, hitBars[0].width, hitBars[0].height, hitMarks[0].count);
	int index = -1, option = -1;
	for (int i = 0; i < net.npcCount && index < 0; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		for (int op = 0; d && op < 5; op++) if (d->ops[op] && strcmp(d->ops[op], "Attack") == 0) {
			index = net.npcs[i].index;
			option = op;
		}
	}
	if (index < 0) return false;
	for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].index == index) fprintf(testOut, "hits foe type=%d at=%d,%d self=%d,%d\n", net.npcs[i].type, net.npcs[i].x, net.npcs[i].y, net.localX, net.localY);
	net_npc_action(&net, option, index);
	u32 now = 0;
	bool seen = false, enemyBar = false;
	int shots = 0, damage = -1, kinds = 0;
	for (int t = 0; t < 400; t++) {
		gameFrames(100);
		now = (u32)nowMs();
		for (int i = 0; i < net.npcCount; i++) {
			const NetNpc* n = &net.npcs[i];
			if (n->index != index) continue;
			for (int k = 0; k < 4; k++) if ((s32)(n->hitUntil[k] - now) > 0) {
				if (!seen || n->hitDamage[k] > 0) {
					seen = true;
					damage = n->hitDamage[k];
					kinds |= 1 << n->hitType[k];
					if (n->hitDamage[k] > 0 && shots < 2) capture(gameScreen(), shots++ ? AUTOTEST_DIR "autotest_hits2.bmp" : AUTOTEST_DIR "autotest_hits.bmp");
				}
			}
			if ((s32)(n->barUntil - now) > 0) enemyBar = true;
		}
		if (shots >= 2) break;
	}
	if (shots == 0) capture(gameScreen(), AUTOTEST_DIR "autotest_hits.bmp");
	gameFrames(HIT_SHOW_MS + 300);
	fprintf(testOut, "hits overlay=%d verts=%d map_pool_kb=%lu linear_kb=%lu\n", overlayBuffer != NULL, overlayVerts, (unsigned long)(meshPoolSize >> 10), (unsigned long)(linearSpaceFree() >> 10));
	fprintf(testOut, "hits seen=%d bar=%d damage=%d kinds=%d shots=%d self_bar=%d enemy_left=%d\n", seen, enemyBar, damage, kinds, shots, net.self.bar, net.npcCount);
	fprintf(testOut, "hits message=%.60s self=%d,%d\n", net.lastMessage, net.localX, net.localY);
	fprintf(testOut, "hits parse npc_errors=%ld player_errors=%ld\n", net.npcErrors, net.playerErrors);
	return overlayBuffer && untouched > 0 && marked == 0 && marks >= 2 && hitBars[0].count > 0 && seen && enemyBar;
}

// A second client asks to trade. Accepting is one press on its line in the chat, then coins go across.
static bool tradeFocusTest(void) {
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "item 995 500");
	gameFrames(800);
	net_command(&net, "tele 3222 3218 0");
	gameFrames(9000);
	for (int t = 0; t < 400 && !chatHas(NET_CHAT_TRADE, "wishes to trade"); t++) gameFrames(100);
	bool asked = chatHas(NET_CHAT_TRADE, "wishes to trade");
	capture(gameScreen(), AUTOTEST_DIR "autotest_trade_request.bmp");
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(600);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_trade_chat.bmp");
	int row = -1;
	for (int i = 0; i < chatRowCount; i++) if (chatRows[i].request[0]) row = i;
	fprintf(testOut, "trade asked=%d row=%d rows=%d\n", asked, row, chatRowCount);
	if (row < 0) return false;
	long sent = net.playerActionsSent;
	tap(100, CHAT_TOP + row * CHAT_ROW_H - chatScroll + 7);
	for (int t = 0; t < 100 && pageKind != PAGE_TRADE; t++) gameFrames(100);
	gameFrames(1500);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_trade.bmp");
	bool opened = pageKind == PAGE_TRADE;
	fprintf(testOut, "trade opened=%d one_press=%d title='%s'\n", opened, net.playerActionsSent == sent + 1, net_component_text(&net, 335 << 16 | 15) ? net_component_text(&net, 335 << 16 | 15) : "");
	if (!opened) return false;
	int coins = bagCount(995);
	testKeyboardText = "100"; // before the press, or a quick answer opens the real keyboard and waits for a person
	bool picked = pageMenuPick(pageFind(995), "Offer-X");
	for (int t = 0; t < 30 && testKeyboardText; t++) gameFrames(100);
	gameFrames(1500);
	testKeyboardText = NULL;
	tap(8 + PAGE_BUTTON_W + 20, PAGE_BUTTON_Y + 8); // over to Yours
	gameFrames(500);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_trade_offer.bmp");
	tapPageSlot(0); // takes one coin back, which must raise the warning
	gameFrames(1500);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_trade_modified.bmp");
	bool warned = net.varps[TRADE_YOU_CHANGED_VARP] != 0;
	const NetInv* mine = net_inventory(&net, 90);
	int offered = mine && mine->count > 0 && mine->items[0] == 995 ? mine->amounts[0] : 0;
	fprintf(testOut, "trade warned=%d\n", warned);
	fprintf(testOut, "trade offered=%d picked=%d bag=%d\n", offered, picked, bagCount(995));
	tap(16 + PAGE_BUTTON_W * 3 + 20, PAGE_BUTTON_Y + 8); // Accept
	for (int t = 0; t < 100 && pageKind != PAGE_TRADE_CONFIRM; t++) gameFrames(100);
	gameFrames(800);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_trade_confirm.bmp");
	bool second = pageKind == PAGE_TRADE_CONFIRM;
	tap(60, 225);
	for (int t = 0; t < 100 && pageActive(); t++) gameFrames(100);
	gameFrames(1000);
	fprintf(testOut, "trade second=%d finished=%d coins=%d->%d last='%.50s'\n", second, !pageActive(), coins, bagCount(995), net.lastMessage);
	return opened && warned && offered == 99 && second && !pageActive() && bagCount(995) == coins - 99;
}

// Talks to someone and waits for the head, through both the NPC's speech and the player's reply.
static void duelTapView(int button) {
	tap(1 + button * (DUEL_BUTTON_W + 2) + 20, PAGE_BUTTON_Y + 8);
	gameFrames(700);
}

static void duelTapRule(int at) {
	int before = net.varps[DUEL_RULE_VARP];
	tap(at % 2 * 160 + 60, PAGE_TOP + at / 2 * DUEL_CELL_H + 13);
	for (int t = 0; t < 26 && net.varps[DUEL_RULE_VARP] == before; t++) gameFrames(50);
}

static int stakeCoins(int component) {
	const NetInv* inv = scriptItems(DUEL_STAKE_SCREEN, component);
	int total = 0;
	for (int i = 0; inv && i < inv->count; i++) if (inv->items[i] == 995) total += inv->amounts[i];
	return total;
}

// A second client challenges this one, and each kind is answered from the chat. The staked one runs to the end, but the
// other side has to forfeit: the server shields every player outside the deep wilderness, so no hit can land.
static bool duelAnswer(const char* words) {
	for (int t = 0; t < 400 && !chatHas(NET_CHAT_DUEL, words); t++) gameFrames(100);
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(600);
	int row = -1;
	for (int i = 0; i < chatRowCount; i++) if (chatRows[i].request[0] && chatRows[i].duel) row = i;
	if (row < 0) return false;
	bankShot(AUTOTEST_DIR "autotest_duel_chat.bmp");
	tap(100, CHAT_TOP + row * CHAT_ROW_H - chatScroll + 7);
	for (int t = 0; t < 100 && pageKind != PAGE_DUEL; t++) gameFrames(100);
	gameFrames(1000);
	return pageKind == PAGE_DUEL;
}

static int duelArrive(void) {
	static const char* const SETUP[] = {"empty", "item 995 500", "item 1277 1", "max", "tele 3365 3266 0"};
	testCommands(SETUP, 5);
	gameFrames(6000);
	int other = -1;
	for (int t = 0; t < 300 && other < 0; t++) {
		gameFrames(100);
		if (net.playerCount > 0) other = net.players[0].index;
	}
	for (int i = 0; i < pickCount; i++) if (pickList[i].def->id == 3203) fprintf(testOut, "duel trapdoor %d %d op=%s\n", (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY, pickList[i].def->ops[0] ? pickList[i].def->ops[0] : "");
	return other;
}

static bool duelFocusTest(void) {
	// Choosing the kind of duel, from this side.
	int other = duelArrive(), option = -1;
	for (int i = 0; i < NET_PLAYER_OPTIONS; i++) if (strcasecmp(net.playerOptions[i], "Challenge") == 0) option = i;
	fprintf(testOut, "duel other=%d option=%d\n", other, option);
	if (other < 0 || option < 0) return false;
	net_player_action(&net, option, other);
	bool pick = pageWait(PAGE_DUEL_PICK);
	gameFrames(600);
	tap(160, 122);
	gameFrames(1200);
	bankShot(AUTOTEST_DIR "autotest_duel_pick.bmp");
	bool chose = ((u32)net.varps[DUEL_PICK_VARP] >> 26 & 3) == 2;
	tap(300, 8);
	for (int t = 0; t < 40 && pageActive(); t++) gameFrames(100);
	fprintf(testOut, "duel pick=%d staked=%d closed=%d\n", pick, chose, !pageActive());
	fflush(testOut);

	net_chat_public(&net, "ready", 0, 0); // which is what the other one waits for
	bool friendly = duelAnswer("friendly");
	fprintf(testOut, "duel friendly=%d staked=%d\n", friendly, duelStaked());
	bankShot(AUTOTEST_DIR "autotest_duel_friendly.bmp");
	wideShot(AUTOTEST_DIR "autotest_duel_wide.bmp");
	bool rules = true; // every rule and every slot, on and off again, so nothing is mixed up
	for (int view = 0; view < 2 && friendly; view++) {
		duelTapView(view);
		int count = view ? DUEL_WORN : DUEL_RULES;
		for (int i = 0; i < count; i++) {
			const DuelRule* r = view ? &DUEL_WORN_LIST[i] : &DUEL_RULE_LIST[i];
			duelTapRule(i);
			bool on = net.varps[DUEL_RULE_VARP] == (int)(1u << r->bit);
			if (i == 0 && view) bankShot(AUTOTEST_DIR "autotest_duel_worn.bmp");
			duelTapRule(i);
			if (!on || net.varps[DUEL_RULE_VARP] != 0) {
				rules = false;
				fprintf(testOut, "duel rule %s wrong: on=%d after=%x\n", r->label, on, (unsigned)net.varps[DUEL_RULE_VARP]);
			}
		}
	}
	tap(300, 8); // Decline
	for (int t = 0; t < 40 && pageActive(); t++) gameFrames(100);
	bool declined = friendly && !pageActive();
	fprintf(testOut, "duel rules=%d declined=%d last='%.60s'\n", rules, declined, net.lastMessage);
	return pick && chose && friendly && rules && declined;
}

static bool duelFightFocusTest(void) {
	int other = duelArrive();
	net_chat_public(&net, "stake", 0, 0);
	bool staked = other >= 0 && duelAnswer("stake");
	bool all = staked && duelStaked();
	for (int i = 0; i < DUEL_RULES && all; i++) if (i != 1 && i != 3 && i != 4 && i != 8 && i != 9) duelTapRule(i); // those left would stop the fight, or its end
	u32 set = (u32)net.varps[DUEL_RULE_VARP];
	for (int i = 0; i < DUEL_RULES && all; i++) if ((set >> DUEL_RULE_LIST[i].bit & 1) != (u32)(i != 1 && i != 3 && i != 4 && i != 8 && i != 9)) all = false;
	duelTapRule(1); // refused, as it would leave no way to fight
	bankShot(AUTOTEST_DIR "autotest_duel_rules.bmp");
	duelTapView(1);
	for (int i = 0; i < DUEL_WORN; i++) duelTapRule(i);
	set = (u32)net.varps[DUEL_RULE_VARP];
	for (int i = 0; i < DUEL_WORN; i++) if (!(set >> DUEL_WORN_LIST[i].bit & 1)) all = false;
	duelTapView(2);
	int coins = bagCount(995);
	testKeyboardText = "100"; // before the press, or a quick answer opens the real keyboard and waits for a person
	bool picked = pageMenuPick(pageFind(995), "Offer-X");
	for (int t = 0; t < 30 && testKeyboardText; t++) gameFrames(100);
	testKeyboardText = NULL;
	gameFrames(1500);
	bankShot(AUTOTEST_DIR "autotest_duel_bag.bmp");
	duelTapView(3);
	int first = stakeCoins(103);
	tapPageSlot(0);
	gameFrames(1300);
	bankShot(AUTOTEST_DIR "autotest_duel_yours.bmp");
	int mine = stakeCoins(103);
	duelTapView(4);
	for (int t = 0; t < 100 && stakeCoins(104) == 0; t++) gameFrames(100);
	bankShot(AUTOTEST_DIR "autotest_duel_theirs.bmp");
	int theirs = stakeCoins(104);
	fprintf(testOut, "duel staked=%d rules=%d picked=%d first=%d mine=%d theirs=%d\n", staked, all, picked, first, mine, theirs);
	fflush(testOut);
	duelTapView(5);
	int gap = 0;
	for (int t = 0; t < 1200 && pageKind != PAGE_DUEL_CONFIRM; t++) {
		if (t % 400 == 399) duelTapView(5);
		gameFrames(16);
		if (pageKind == PAGE_NONE) gap++;
		if (gap == 1) capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_duel_gap.bmp");
	}
	fprintf(testOut, "duel gap=%d frames\n", gap);
	bool confirm = pageKind == PAGE_DUEL_CONFIRM;
	gameFrames(800);
	bankShot(AUTOTEST_DIR "autotest_duel_confirm.bmp");
	int rows = duelRowCount;
	pageScroll = 0;
	tap(310, DUEL_CONFIRM_BOTTOM - 8);
	bankShot(AUTOTEST_DIR "autotest_duel_confirm2.bmp");
	tap(60, 225);
	for (int t = 0; t < 150 && pageActive(); t++) gameFrames(100);
	bool started = confirm && !pageActive();
	fprintf(testOut, "duel confirm=%d rows=%d started=%d at=%d,%d\n", confirm, rows, started, net.self.x, net.self.y);
	fflush(testOut);
	gameFrames(9000);
	capture(gameScreen(), AUTOTEST_DIR "autotest_duel_fight.bmp");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_duel_tabs.bmp");
	fprintf(testOut, "duel tab=%d\n", panelTab);
	int fight = -1;
	for (int i = 0; i < NET_PLAYER_OPTIONS; i++) if (strcasecmp(net.playerOptions[i], "Fight") == 0 || strcasecmp(net.playerOptions[i], "Attack") == 0) fight = i;
	bool fought = fight >= 0 && net_player_action(&net, fight, other);
	bool won = fought && pageKind == PAGE_NONE;
	for (int t = 0; t < 900 && pageKind != PAGE_DUEL_WON; t++) {
		gameFrames(100);
		if (t % 80 == 79) net_player_action(&net, fight, other);
	}
	won = pageKind == PAGE_DUEL_WON;
	gameFrames(1500);
	bankShot(AUTOTEST_DIR "autotest_duel_won.bmp");
	int spoils = pageSlots();
	tap(300, 8);
	for (int t = 0; t < 40 && pageActive(); t++) gameFrames(100);
	gameFrames(1500);
	fprintf(testOut, "duel fight=%d fought=%d won=%d spoils=%d coins=%d->%d last='%.60s'\n", fight, fought, won, spoils, coins, bagCount(995), net.lastMessage);
	return all && first == 100 && mine == 99 && theirs == 50 && started && won && spoils == 1 && bagCount(995) == coins + 50;
}

static void summonTapButton(const char* label) {
	SummonButton buttons[SUMMON_BUTTONS];
	int count = summonButtons(buttons);
	for (int i = 0; i < count; i++) {
		if (strcmp(buttons[i].label, label) != 0) continue;
		int x, y, w;
		summonPlace(buttons, i, 320, &x, &y, &w);
		tap(x + w / 2, y + SUMMON_BUTTON_H / 2);
		return;
	}
	fprintf(testOut, "summon no button '%s'\n", label);
}

static void summonReport(const char* when) {
	long first = net.chatVersion > 6 ? net.chatVersion - 6 : 0;
	for (long i = first; i < net.chatVersion; i++) fprintf(testOut, "summon chat kind=%d %s\n", net.chat[i % NET_CHAT_LINES].kind, net.chat[i % NET_CHAT_LINES].text);
	fprintf(testOut, "summon %s open=%d tab=%d result=%d name='%s' time='%s' points='%s' scrolls='%s' special=%d follower=%d pouch=%d\n", when, summonOpen(), net_open_interface(&net, TAB_PARENT(TAB_SUMMONING)), summonScript.result, summonText(SUMMON_NAME), summonText(SUMMON_TIMER), summonText(SUMMON_POINTS), summonText(SUMMON_SCROLLS), summonSpecial(), net.varps[VARP_FOLLOWER], net.varps[448]);
}

// Summons a spirit wolf from its pouch, then uses each button once.
static bool summonFocusTest(void) {
	const int POUCH = 12047, SCROLL = 12425;
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "setlevel summoning 99");
	gameFrames(800);
	net_command(&net, "setqueststage 146 100"); // Wolf Whistle, which the server wants before any summoning
	gameFrames(800);
	net_command(&net, "item 12047 1");
	gameFrames(800);
	net_command(&net, "item 12425 5");
	gameFrames(800);
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	openTab(TAB_SUMMONING);
	gameFrames(400);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_summon_none.bmp");
	bool none = !summonOpen();
	openTab(TAB_BAG);
	gameFrames(400);
	int slot = -1;
	for (int i = 0; i < 28; i++) if (bagItemAt(i) == POUCH) slot = i;
	fprintf(testOut, "summon pouch slot=%d scrolls=%d none=%d\n", slot, bagCount(SCROLL), none);
	if (slot < 0) return false;
	long sent = actionsSent;
	// Summon sorts below Use, so a plain press would only pick the pouch up. It is chosen from the menu.
	buildBagMenu(slot);
	int summonEntry = -1;
	for (int i = 0; i < menuCount; i++) if (strncmp(menuEntries[i].label, "Summon", 6) == 0) summonEntry = i;
	if (summonEntry < 0) return false;
	runEntry(&menuEntries[summonEntry]);
	menuCount = 0;
	for (int t = 0; t < 60 && !summonOpen(); t++) gameFrames(100);
	gameFrames(1500);
	openTab(TAB_SUMMONING);
	gameFrames(800);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_summon.bmp");
	capture(gameScreen(), AUTOTEST_DIR "autotest_summon_game.bmp");
	summonReport("up");
	bool up = summonOpen() && summonScript.result == 0 && summonSpecial() >= 0 && summonText(SUMMON_NAME)[0];
	if (!up) return false;
	long buttons = net.buttonsSent;
	summonTapButton("Call Follower");
	gameFrames(1200);
	bool call = net.buttonsSent == buttons + 1;
	int before = bagCount(SCROLL);
	SummonButton list[SUMMON_BUTTONS];
	summonButtons(list);
	char special[40];
	snprintf(special, sizeof(special), "%s", list[0].label);
	long spells = net.spellsSent;
	buttons = net.buttonsSent;
	summonTapButton(special);
	gameFrames(1500);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_summon_special.bmp");
	fprintf(testOut, "summon special '%s' cast=%d mask=%d sent=%ld scrolls %d->%d\n", special, castComponent, castMask, net.buttonsSent - buttons, before, bagCount(SCROLL));
	bool aimed = castComponent >= 0 && castInterface == SUMMON_INTERFACE && net.spellsSent == spells;
	summonTapButton(special); // a second press puts it down
	gameFrames(400);
	bool dropped = castComponent < 0;
	net_command(&net, "tele 3235 3219 0");
	gameFrames(9000);
	openTab(TAB_SUMMONING);
	gameFrames(800);
	summonTapButton(special);
	gameFrames(300);
	pressAndHold(KEY_SELECT, 0, 0);
	int sx = 0, sy = 0, target = -1;
	zoom = 14.0f;
	pitch = 0.7f;
	for (int i = 0; i < 48 && target < 0; i++) {
		yaw = i * (float)M_PI / 12.0f;
		gameFrames(100);
		target = findFoeToTap(320, &sx, &sy);
	}
	bool offered = false;
	if (target >= 0) offered = aimAtFoe(&sx, &sy, &target);
	if (offered) {
		fprintf(testOut, "summon aim '%s'\n", menuEntries[0].label);
		tap(sx, sy);
	}
	gameFrames(5000);
	bool fired = offered && net.spellsSent == spells + 1 && bagCount(SCROLL) == before - 1 && castComponent < 0;
	fprintf(testOut, "summon fired=%d offered=%d spells=%ld scrolls %d->%d message=%.60s\n", fired, offered, net.spellsSent - spells, before, bagCount(SCROLL), net.lastMessage);
	if (castComponent >= 0) pressAndHold(KEY_B, 0, 0);
	pressAndHold(KEY_SELECT, 0, 0);
	gameFrames(500);
	openTab(TAB_SUMMONING);
	gameFrames(500);
	buttons = net.buttonsSent;
	summonTapButton("Take BoB");
	gameFrames(1200);
	bool bob = net.buttonsSent == buttons + 1 && chatHas(NET_CHAT_GAME, "not a beast of burden");
	buttons = net.buttonsSent;
	summonTapButton("Dismiss");
	gameFrames(2000);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_summon_dismiss.bmp");
	bool asked = net.buttonsSent == buttons + 1 && dialogActive();
	fprintf(testOut, "summon dismiss asked=%d dialog=%d\n", asked, dialogActive());
	tap(160, 70); // No
	gameFrames(1500);
	bool answered = !dialogActive();
	openTab(TAB_SUMMONING);
	gameFrames(500);
	buttons = net.buttonsSent;
	summonTapButton("Dismiss Now");
	for (int t = 0; t < 40 && summonOpen(); t++) gameFrames(100);
	gameFrames(800);
	summonReport("gone");
	bool gone = !summonOpen() && net.buttonsSent == buttons + 1;
	bool named = special[0] != 0;
	fprintf(testOut, "summon none=%d up=%d named=%d call=%d aimed=%d dropped=%d fired=%d bob=%d asked=%d answered=%d gone=%d sent_actions=%ld\n", none, up, named, call, aimed, dropped, fired, bob, asked, answered, gone, actionsSent - sent);
	return none && up && named && call && aimed && dropped && fired && bob && asked && answered && gone;
}

// Summons from a pouch in the bag, choosing it from the menu because Summon sorts below Use.
static bool summonFromBag(int pouch) {
	int slot = -1;
	for (int i = 0; i < 28; i++) if (bagItemAt(i) == pouch) slot = i;
	if (slot < 0) return false;
	buildBagMenu(slot);
	int entry = -1;
	for (int i = 0; i < menuCount; i++) if (strncmp(menuEntries[i].label, "Summon", 6) == 0) entry = i;
	if (entry >= 0) runEntry(&menuEntries[entry]);
	menuCount = 0;
	for (int t = 0; t < 60 && !summonOpen(); t++) gameFrames(100);
	gameFrames(1200);
	return summonOpen();
}

static void pageTapCell(int slot) {
	int x, y;
	pageCell(slot, 320, &x, &y);
	tap(x + PAGE_CELL_W / 2, y + PAGE_CELL_H / 2);
}

static void pageShot(const char* path) {
	gameFrames(500);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, path);
}

// Stores in, takes out and empties a thorny snail, by the pressing a player does.
static bool burdenFocusTest(void) {
	const int POUCH = 12019, LOGS = 1511;
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "setlevel summoning 99");
	gameFrames(800);
	net_command(&net, "setqueststage 146 100");
	gameFrames(800);
	net_command(&net, "item 12019 1");
	gameFrames(800);
	net_command(&net, "item 1511 3");
	gameFrames(800);
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	openTab(TAB_BAG);
	gameFrames(400);
	if (!summonFromBag(POUCH)) {
		fprintf(testOut, "burden no familiar\n");
		return false;
	}
	openTab(TAB_SUMMONING);
	gameFrames(900);
	pageShot(AUTOTEST_DIR "autotest_summon_head.bmp");
	bool head = summonHeadReady;
	int index = -1, option = -1;
	for (int i = 0; i < net.npcCount; i++) {
		if (net.npcs[i].type != net.varps[VARP_FOLLOWER]) continue;
		const NpcDef* d = npcShown(net.npcs[i].type);
		for (int o = 0; d && o < 5; o++) if (d->ops[o] && strcasecmp(d->ops[o], "Store") == 0) option = o;
		index = net.npcs[i].index;
	}
	fprintf(testOut, "burden head=%d npc=%d option=%d\n", head, index, option);
	if (index < 0 || option < 0) return false;
	net_npc_action(&net, option, index);
	for (int t = 0; t < 50 && pageKind != PAGE_BURDEN; t++) gameFrames(100);
	bool opened = pageKind == PAGE_BURDEN;
	pageShot(AUTOTEST_DIR "autotest_burden.bmp");
	if (!opened) return false;
	tap(4 + PAGE_BUTTON_W / 2, PAGE_BUTTON_Y + 8); // over to the bag
	pageShot(AUTOTEST_DIR "autotest_burden_bag.bmp");
	int slot = -1;
	for (int i = 0; i < 28; i++) if (bagItemAt(i) == LOGS) slot = i;
	pageTapCell(slot);
	gameFrames(1200);
	bool storedOne = invTotal(BURDEN_INVENTORY, LOGS) == 1 && bagCount(LOGS) == 2;
	for (int i = 0; i < 28; i++) if (bagItemAt(i) == LOGS) slot = i;
	int x, y;
	pageCell(slot, 320, &x, &y);
	openPageMenu(x + 4, y + 4, 320);
	int all = -1;
	for (int i = 0; i < menuCount; i++) if (strncmp(menuEntries[i].label, "Store-All", 9) == 0) all = i;
	if (all >= 0) runEntry(&menuEntries[all]);
	closeMenu();
	gameFrames(1200);
	int held = invTotal(BURDEN_INVENTORY, LOGS);
	tap(4 + PAGE_BUTTON_W / 2, PAGE_BUTTON_Y + 8); // back to the familiar
	pageShot(AUTOTEST_DIR "autotest_burden_full.bmp");
	pageTapCell(0);
	gameFrames(1200);
	bool tookOne = bagCount(LOGS) == 1;
	tap(8 + PAGE_BUTTON_W + PAGE_BUTTON_W / 2, PAGE_BUTTON_Y + 8); // Take all
	gameFrames(1200);
	bool tookAll = bagCount(LOGS) == 3 && invTotal(BURDEN_INVENTORY, LOGS) == 0;
	tap(4 + PAGE_BUTTON_W / 2, PAGE_BUTTON_Y + 8);
	gameFrames(500);
	for (int i = 0; i < 28; i++) if (bagItemAt(i) == LOGS) slot = i;
	pageTapCell(slot);
	gameFrames(1200);
	tap(320 - CLOSE_W, 8);
	for (int t = 0; t < 30 && pageKind != PAGE_NONE; t++) gameFrames(100);
	bool closed = pageKind == PAGE_NONE;
	openTab(TAB_SUMMONING);
	gameFrames(600);
	summonTapButton("Take BoB");
	gameFrames(1500);
	bool bob = bagCount(LOGS) == 3;
	summonTapButton("Dismiss");
	for (int t = 0; t < 30 && !dialogActive(); t++) gameFrames(100);
	gameFrames(500);
	tap(160, 40); // Yes
	for (int t = 0; t < 40 && summonOpen(); t++) gameFrames(100);
	bool gone = !summonOpen();
	if (summonOpen()) net_button_second(&net, SUMMON_INTERFACE, SUMMON_DISMISS);
	gameFrames(800);
	fprintf(testOut, "burden opened=%d stored_one=%d held=%d took_one=%d took_all=%d closed=%d bob=%d gone=%d head=%d\n", opened, storedOne, held, tookOne, tookAll, closed, bob, gone, head);
	return opened && storedOne && held == 3 && tookOne && tookAll && closed && bob && gone && head;
}

static bool infuseOpen(void) {
	for (int i = 0; i < pickCount; i++) {
		const LocDef* d = pickList[i].def;
		for (int o = 0; d && o < 5; o++) {
			if (!d->ops[o] || strcasecmp(d->ops[o], "Infuse-pouch") != 0) continue;
			fprintf(testOut, "infuse obelisk id=%d option=%d tile=%d,%d\n", pickList[i].id, o, pickList[i].tileX, pickList[i].tileY);
			net_loc_action(&net, o, pickList[i].id, (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY);
			for (int t = 0; t < 120 && pageKind != PAGE_INFUSE; t++) gameFrames(100);
			gameFrames(600);
			return pageKind == PAGE_INFUSE;
		}
	}
	fprintf(testOut, "infuse no obelisk among %d\n", pickCount);
	return false;
}

static int infuseFind(int item) {
	for (int i = 0; i < INFUSE_ENTRIES; i++) if (infuseItems[i] == item) return i;
	return -1;
}

// Makes a spirit wolf pouch at an obelisk, then turns it into scrolls.
static bool infuseFocusTest(void) {
	const int POUCH = 12047, SCROLL = 12425;
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "setlevel summoning 99");
	gameFrames(800);
	net_command(&net, "item 12158 1");
	gameFrames(600);
	net_command(&net, "item 12155 1");
	gameFrames(600);
	net_command(&net, "item 2859 1");
	gameFrames(600);
	net_command(&net, "item 12183 7");
	gameFrames(600);
	net_command(&net, "tele 2209 5346 0"); // the obelisk in the cellar
	gameFrames(12000);
	if (!infuseOpen()) return false;
	pageShot(AUTOTEST_DIR "autotest_infuse.bmp");
	int wolf = infuseFind(POUCH), lit = 0, shown = 0;
	for (int i = 0; i < INFUSE_ENTRIES; i++) {
		if (infuseList.items[i] >= 0) shown++;
		if (infuseList.items[i] >= 0 && infuseList.items[i] == infuseItems[i]) lit++;
	}
	bool wolfLit = wolf >= 0 && infuseList.items[wolf] == POUCH;
	fprintf(testOut, "infuse list shown=%d lit=%d wolf=%d wolf_lit=%d level=%d name='%s'\n", shown, lit, wolf, wolfLit, wolf >= 0 ? infuseLevels[wolf] : -1, wolf >= 0 ? itemName(infuseItems[wolf]) : "");
	for (int i = 0; i < INFUSE_ENTRIES; i++) fprintf(testOut, "infuse_map pouch slot=%d item=%d\n", i, infuseItems[i]);
	if (wolf < 0) return false;
	pageTapCell(wolf);
	for (int t = 0; t < 80 && bagCount(POUCH) == 0; t++) gameFrames(100);
	gameFrames(1500);
	bool made = bagCount(POUCH) == 1;
	if (!infuseOpen()) return false;
	gameFrames(500);
	tap(4 + PAGE_BUTTON_W / 2, PAGE_BUTTON_Y + 8); // over to scrolls
	for (int t = 0; t < 40 && infuseInterface != SCROLL_INTERFACE; t++) gameFrames(100);
	pageShot(AUTOTEST_DIR "autotest_infuse_scrolls.bmp");
	int howl = infuseFind(SCROLL);
	bool swapped = infuseInterface == SCROLL_INTERFACE;
	bool howlLit = howl >= 0 && infuseList.items[howl] == SCROLL;
	fprintf(testOut, "infuse scrolls swapped=%d howl=%d lit=%d level=%d\n", swapped, howl, howlLit, howl >= 0 ? infuseLevels[howl] : -1);
	for (int i = 0; i < INFUSE_ENTRIES; i++) fprintf(testOut, "infuse_map scroll slot=%d item=%d\n", i, infuseItems[i]);
	if (howl < 0) return false;
	pageTapCell(howl);
	for (int t = 0; t < 80 && bagCount(SCROLL) == 0; t++) gameFrames(100);
	gameFrames(800);
	int scrolls = bagCount(SCROLL);
	bool closed = pageKind == PAGE_NONE;
	fprintf(testOut, "infuse shown=%d wolf_lit=%d made=%d swapped=%d howl_lit=%d scrolls=%d pouches=%d closed=%d\n", shown, wolfLit, made, swapped, howlLit, scrolls, bagCount(POUCH), closed);
	return shown > 0 && wolfLit && made && swapped && howlLit && scrolls > 0 && bagCount(POUCH) == 0;
}

static void dialogShot(const char* path) {
	gameFrames(400);
	panelDirty = true;
	gameFrames(300);
	capture(panelScreen(), path);
}

static void dialogReport(const char* when) {
	fprintf(testOut, "%s iface=%d rows=%d tiles=%d waiting=%d\n", when, dialogLoaded ? dialogIface.id : -1, dialogRowCount, dialogTileCount, dialogWaiting);
	for (int i = 0; i < dialogRowCount; i++) fprintf(testOut, "  row %s '%.50s'\n", dialogRows[i].component == -1 ? "text" : "press", dialogRows[i].text);
	for (int t = 0; t < dialogTileCount; t++) fprintf(testOut, "  tile comp=%d kind=%d id=%d buttons=%d name='%s' first='%s'\n", dialogTiles[t].component, dialogTiles[t].kind, dialogTiles[t].id, dialogTiles[t].count, dialogTiles[t].name, dialogTiles[t].count ? dialogTiles[t].labels[0] : "");
}

// Presses the first row that can be pressed, as anyone reading through a conversation would.
static bool dialogPressFirst(void) {
	for (int i = 0; i < dialogRowCount; i++) {
		if (dialogRows[i].component == -1 || dialogRows[i].w == 0) continue;
		tap(dialogRows[i].x + 20, dialogRows[i].y + 8);
		return true;
	}
	return false;
}

static void dialogTapTile(const DialogTile* t, int button) {
	tap(t->x[button] + t->w[button] / 2, t->y[button] + t->h[button] / 2);
}

// Answers the quiz by looking at the pictures the server sent.
static int quizAnswer(void) {
	static const int SETS[5][3] = {{8828, 8829, 8829}, {8831, 8837, 8835}, {8830, 8832, 8833}, {8835, 8834, 8831}, {8837, 8836, 8828}};
	for (int s = 0; s < 5; s++) {
		int matched = 0;
		for (int t = 0; t < dialogTileCount; t++) {
			for (int k = 0; k < 3; k++) if (dialogTiles[t].id == SETS[s][k]) {
				matched++;
				break;
			}
		}
		if (matched != dialogTileCount) continue;
		for (int t = 0; t < dialogTileCount; t++) if (dialogTiles[t].id == SETS[s][0]) return t;
	}
	return -1;
}

static bool quizFocusTest(void) {
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	net_command(&net, "revent -p cwalk1 -e QUIZ_MASTER");
	int questions = 0, right = 0;
	bool shot = false, won = false;
	for (int t = 0; t < 900 && !won; t++) {
		gameFrames(100);
		if (dialogWaiting || !dialogActive()) continue;
		if (dialogLoaded && dialogIface.id == 191 && dialogTileCount == 3 && dialogTiles[0].w[0] > 0) {
			gameFrames(300);
			panelDirty = true;
			gameFrames(200);
			if (!shot) {
				shot = true;
				dialogReport("quiz question");
				dialogShot(AUTOTEST_DIR "autotest_quiz.bmp");
			}
			int answer = quizAnswer();
			fprintf(testOut, "quiz answer tile=%d\n", answer);
			dialogTapTile(&dialogTiles[answer < 0 ? 0 : answer], 0);
			questions++;
			if (answer >= 0) right++;
			gameFrames(600);
		} else if (dialogRowCount > 0) {
			for (int i = 0; i < dialogRowCount; i++) if (strstr(dialogRows[i].text, "1000 Coins")) won = true;
			if (won) {
				dialogReport("quiz prize");
				for (int i = 0; i < dialogRowCount; i++) if (strstr(dialogRows[i].text, "1000 Coins")) tap(dialogRows[i].x + 20, dialogRows[i].y + 8);
			} else {
				dialogPressFirst();
			}
			gameFrames(500);
		}
	}
	gameFrames(4000);
	fprintf(testOut, "quiz questions=%d right=%d won=%d coins=%d\n", questions, right, won, bagCount(995));
	return won && bagCount(995) >= 1000;
}

// Fletches from a make-X list, then smelts from the bars list.
static bool makeFocusTest(void) {
	const int KNIFE = 946, LOGS = 1511;
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "setlevel fletching 99");
	gameFrames(600);
	net_command(&net, "setlevel smithing 99");
	gameFrames(600);
	net_command(&net, "item 946 1");
	gameFrames(600);
	net_command(&net, "item 1511 2");
	gameFrames(600);
	net_command(&net, "item 436 1");
	gameFrames(600);
	net_command(&net, "item 438 1");
	gameFrames(600);
	net_command(&net, "tele 3226 3254 0");
	gameFrames(9000);
	openTab(TAB_BAG);
	gameFrames(400);
	int knife = -1, logs = -1;
	for (int i = 0; i < 28; i++) {
		if (bagItemAt(i) == KNIFE) knife = i;
		if (bagItemAt(i) == LOGS) logs = i;
	}
	net_use_item_on_item(&net, BAG_INTERFACE, knife, KNIFE, logs, LOGS);
	for (int t = 0; t < 40 && dialogTileCount == 0; t++) gameFrames(100);
	gameFrames(1500);
	dialogReport("fletch list");
	dialogShot(AUTOTEST_DIR "autotest_make.bmp");
	int before = bagCount(LOGS);
	bool listed = dialogTileCount > 0 && dialogTiles[0].count == 4 && strcmp(dialogTiles[0].labels[0], "1") == 0;
	if (!listed) return false;
	dialogTapTile(&dialogTiles[0], 0);
	for (int t = 0; t < 80 && bagCount(LOGS) == before; t++) gameFrames(100);
	gameFrames(2500);
	bool fletched = bagCount(LOGS) == before - 1;
	fprintf(testOut, "make fletched=%d logs %d->%d label='%s'\n", fletched, before, bagCount(LOGS), dialogTiles[0].labels[0]);
	bool opened = false;
	for (int i = 0; i < pickCount && !opened; i++) {
		const LocDef* d = pickList[i].def;
		for (int o = 0; d && o < 5; o++) {
			if (!d->ops[o] || strcasecmp(d->ops[o], "Smelt") != 0) continue;
			fprintf(testOut, "make furnace id=%d option=%d\n", pickList[i].id, o);
			net_loc_action(&net, o, pickList[i].id, (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY);
			opened = true;
			break;
		}
	}
	for (int t = 0; t < 120 && dialogTileCount == 0; t++) gameFrames(100);
	gameFrames(1500);
	dialogReport("smelt list");
	dialogShot(AUTOTEST_DIR "autotest_smelt.bmp");
	int ore = bagCount(436), tile = -1;
	for (int t = 0; t < dialogTileCount; t++) if (strstr(dialogTiles[t].name, "ronze")) tile = t;
	if (tile < 0 && dialogTileCount > 0) tile = 0;
	if (tile < 0) return false;
	dialogTapTile(&dialogTiles[tile], 0);
	for (int t = 0; t < 100 && bagCount(436) == ore; t++) gameFrames(100);
	gameFrames(1500);
	bool smelted = bagCount(2349) == 1;
	fprintf(testOut, "make listed=%d fletched=%d opened=%d smelted=%d ore %d->%d\n", listed, fletched, opened, smelted, ore, bagCount(436));
	return listed && fletched && opened && smelted;
}

static void talkToNamed(const char* name) {
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		if (!d || !d->name || !strstr(d->name, name)) continue;
		for (int o = 0; o < 5; o++) {
			if (!d->ops[o] || strcasecmp(d->ops[o], "Talk-to") != 0) continue;
			net_npc_action(&net, o, net.npcs[i].index);
			return;
		}
	}
}

// Brings up one random event and reads through it until its screen shows.
static void randomEventLook(const char* event, const char* npc, int wanted, const char* shot) {
	char command[64];
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	snprintf(command, sizeof(command), "revent -p cwalk1 -e %s", event);
	net_command(&net, command);
	bool seen = false;
	for (int t = 0; t < 300 && !seen; t++) {
		gameFrames(100);
		seen = dialogLoaded && dialogIface.id == wanted;
		if (!seen && !dialogWaiting && dialogActive()) {
			dialogPressFirst();
			gameFrames(500);
		} else if (!seen && npc && t % 25 == 24) {
			talkToNamed(npc);
		}
	}
	gameFrames(1200);
	fprintf(testOut, "random %s want=%d seen=%d\n", event, wanted, seen);
	dialogReport("random");
	dialogShot(shot);
}

// Opens a screen by itself, to see how it is laid out. Pictures only the event sends will be missing.
static bool screenLook(const char* command, int wanted, const char* shot) {
	net_command(&net, command);
	for (int t = 0; t < 30 && !(dialogLoaded && dialogIface.id == wanted); t++) gameFrames(100);
	gameFrames(1500);
	bool seen = dialogLoaded && dialogIface.id == wanted;
	fprintf(testOut, "screen %d seen=%d\n", wanted, seen);
	dialogReport("screen");
	dialogShot(shot);
	net_close_modal(&net);
	gameFrames(1000);
	return seen;
}

static bool randomsFocusTest(void) {
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	bool mime = screenLook("iface 188", 188, AUTOTEST_DIR "autotest_screen_mime.bmp");
	bool sandwich = screenLook("iface 297", 297, AUTOTEST_DIR "autotest_screen_sandwich.bmp");
	bool candle = screenLook("iface 178", 178, AUTOTEST_DIR "autotest_screen_candle.bmp");
	bool pillory = screenLook("iface 189", 189, AUTOTEST_DIR "autotest_screen_pillory.bmp");
	bool exam = screenLook("iface 103", 103, AUTOTEST_DIR "autotest_screen_exam.bmp");
	randomEventLook("CERTER", "Giles", 184, AUTOTEST_DIR "autotest_random_certer.bmp");
	bool certer = dialogLoaded && dialogIface.id == 184 && dialogTileCount == 1 && dialogRowCount >= 3;
	dialogPressFirst();
	gameFrames(2500);
	for (int t = 0; t < 12 && dialogActive(); t++) {
		if (!dialogWaiting) dialogPressFirst();
		gameFrames(600);
	}
	randomEventLook("SANDWICH_LADY", "Sandwich", 297, AUTOTEST_DIR "autotest_random_sandwich.bmp");
	bool lady = dialogLoaded && dialogIface.id == 297 && dialogTileCount == 7;
	if (lady) dialogTapTile(&dialogTiles[0], 0);
	gameFrames(2500);
	for (int t = 0; t < 12 && dialogActive(); t++) {
		if (!dialogWaiting) dialogPressFirst();
		gameFrames(600);
	}
	int food = 0;
	for (int i = 0; i < 28; i++) if (bagItemAt(i) >= 0) food++;
	fprintf(testOut, "randoms mime=%d sandwich=%d candle=%d pillory=%d exam=%d certer=%d lady=%d bag=%d\n", mime, sandwich, candle, pillory, exam, certer, lady, food);
	return mime && sandwich && candle && pillory && exam && certer && lady && food > 0;
}

// Shows models from several sides in one picture, to see which view tells them apart.
static void modelSheet(int first, const char* path) {
	static const int YAWS[3] = {1024, 900, 1150};
	static u32 pixels[DIALOG_PICTURE * DIALOG_PICTURE];
	gfxScreen_t screen = panelScreen();
	int width = screenWidth(screen);
	u8* fb = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	fillRect(fb, width, 0, 0, width, SCREEN_H, 60, 60, 90);
	for (int row = 0; row < 3; row++) {
		for (int column = 0; column < 4; column++) {
			if (!renderModelPicture(first + column, YAWS[row], pixels)) continue;
			for (int y = 0; y < DIALOG_PICTURE; y++) {
				for (int x = 0; x < DIALOG_PICTURE; x++) {
					u32 c = pixels[y * DIALOG_PICTURE + x];
					if (c) putPixel(fb, width, 4 + column * 78 + x, 4 + row * 78 + y, (u8)(c >> 16), (u8)(c >> 8), (u8)c);
				}
			}
		}
	}
	capture(screen, path);
}

static bool keysFocusTest(void) {
	gameFrames(1500);
	modelSheet(9749, AUTOTEST_DIR "autotest_sheet_keys.bmp");
	gameFrames(300);
	modelSheet(9753, AUTOTEST_DIR "autotest_sheet_locks.bmp");
	return true;
}

// Picks the key that fits the lock, by the pictures, until the cage opens.
static bool pilloryFocusTest(void) {
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	net_command(&net, "revent -p cwalk1 -e PILLORY");
	gameFrames(9000);
	for (int t = 0; t < 12 && dialogActive(); t++) {
		if (!dialogWaiting) dialogPressFirst();
		gameFrames(800);
	}
	int rounds = 0, right = 0;
	bool shot = false, freed = false;
	for (int attempt = 0; attempt < 8 && !freed; attempt++) {
		if (!(dialogLoaded && dialogIface.id == 189)) {
			bool asked = false;
			int best = -1, bestOption = 0, bestGap = 1 << 30, found = 0;
			for (int i = 0; i < pickCount; i++) {
				const LocDef* d = pickList[i].def;
				for (int o = 0; d && o < 5; o++) {
					if (!d->ops[o] || strcasecmp(d->ops[o], "Unlock") != 0) continue;
					int dx = pickList[i].tileX - net.localX, dy = pickList[i].tileY - net.localY, gap = dx * dx + dy * dy;
					found++;
					if (attempt == 0) fprintf(testOut, "pillory cage id=%d tile=%d,%d gap=%d plane=%d\n", pickList[i].id, pickList[i].tileX, pickList[i].tileY, gap, pickList[i].plane);
					if (gap < bestGap) {
						bestGap = gap;
						best = i;
						bestOption = o;
					}
				}
			}
			if (best >= 0) {
				net_loc_action(&net, bestOption, pickList[best].id, (net.zoneX - 6) * 8 + pickList[best].tileX, (net.zoneY - 6) * 8 + pickList[best].tileY);
				asked = true;
			}
			fprintf(testOut, "pillory unlock asked=%d found=%d gap=%d player=%d,%d local=%d,%d message=%.70s\n", asked, found, bestGap, net_world_x(&net), net_world_y(&net), net.localX, net.localY, net.lastMessage);
			for (int t = 0; t < 40 && !(dialogLoaded && dialogIface.id == 189); t++) gameFrames(100);
			if (!asked) freed = net_world_y(&net) < 3300 || net_world_y(&net) > 3500;
		}
		if (!(dialogLoaded && dialogIface.id == 189)) continue;
		gameFrames(1000);
		panelDirty = true;
		gameFrames(300);
		if (!shot) {
			shot = true;
			dialogReport("pillory");
			dialogShot(AUTOTEST_DIR "autotest_pillory.bmp");
		}
		int lock = -1, key = -1;
		for (int t = 0; t < dialogTileCount; t++) if (dialogTiles[t].count == 0) lock = dialogTiles[t].id;
		for (int t = 0; t < dialogTileCount; t++) if (dialogTiles[t].count == 1 && dialogTiles[t].id == lock) key = t;
		fprintf(testOut, "pillory lock=%d key_tile=%d tiles=%d\n", lock, key, dialogTileCount);
		if (key < 0) break;
		dialogTapTile(&dialogTiles[key], 0);
		rounds++;
		right++;
		gameFrames(3500);
	}
	fprintf(testOut, "pillory rounds=%d right=%d freed=%d tile=%d,%d\n", rounds, right, freed, net_world_x(&net), net_world_y(&net));
	return rounds >= 3;
}

// Arriving somewhere new loads everyone there. Measures how long the game stands still for it, and how soon all are shown.
static bool arrivalsFocusTest(void) {
	static u32 waitingSince[32768]; // by NPC, 0 once shown
	static int waitingFrame[32768]; // the frame it was last here, since leaving and coming back starts a new wait
	static const struct { int x, y; const char* name; } PLACES[] = {{3213, 3428, "varrock"}, {2965, 3380, "falador"}, {3093, 3244, "draynor"}, {3293, 3174, "al_kharid"}, {3093, 3493, "edgeville"}, {2662, 3305, "ardougne"}};
	bool all = true;
	for (int i = 0; i < 6; i++) {
		char command[48];
		snprintf(command, sizeof(command), "tele %d %d 0", PLACES[i].x, PLACES[i].y);
		long pauses = mapPauses;
		net_command(&net, command);
		for (int t = 0; t < 150 && mapPauses == pauses; t++) gameFrames(100);
		long built = npcModelsBuilt, start = nowMs(), shownAt = -1;
		int slow50 = 0, slow100 = 0, frames = 0, missing = 0, longestType = -1;
		u32 longest = 0;
		memset(waitingSince, 0, sizeof(waitingSince));
		double worst = 0, over = 0;
		u64 last = svcGetSystemTick();
		while ((u32)nowMs() - (u32)start < 7000 && aptMainLoop()) {
			handleInput(0, 0, NO_TOUCH, NO_PAD);
			frameTick(16.7, testScene);
			u64 now = svcGetSystemTick();
			double ms = (now - last) / (double)CPU_TICKS_PER_MSEC;
			last = now;
			if (frames++ == 0) continue;
			if (ms > worst) worst = ms;
			if (ms > 50) {
				slow50++;
				over += ms - 50;
			}
			if (ms > 100) slow100++;
			missing = 0;
			for (int k = 0; k < net.npcCount; k++) {
				const NetNpc* n = &net.npcs[k];
				u32* since = &waitingSince[n->index & 0x7FFF];
				const NpcDef* d = scene_npc_ready(&mainModels, n->type) ? npcShown(n->type) : NULL;
				const NpcModel* m = d ? findNpcModel((u64)d->id) : NULL;
				bool waits = !n->hasModel && (!m || m->indexCount) && (d || !scene_npc_ready(&mainModels, n->type));
				if (!waits) {
					*since = 0;
					continue;
				}
				missing++;
				if (waitingFrame[n->index & 0x7FFF] != frames - 1) *since = 0;
				waitingFrame[n->index & 0x7FFF] = frames;
				if (!*since) *since = (u32)nowMs();
				else if ((u32)nowMs() - *since > longest) {
					longest = (u32)nowMs() - *since;
					longestType = n->type;
				}
			}
			if (missing) shownAt = -1;
			else if (shownAt < 0 && net.npcCount > 0) shownAt = nowMs() - start;
		}
		bool ok = longest < 3000 && net.npcCount > 0 && net.self.hasModel;
		fprintf(testOut, "arrive %s ok=%d longest_wait_ms=%lu npc=%d missing=%d players=%d npcs=%d built=%ld worst_ms=%.0f over50=%d over100=%d stall_ms=%.0f frames=%d all_shown_ms=%ld\n", PLACES[i].name, ok, (unsigned long)longest, longestType, missing, net.playerCount, net.npcCount, npcModelsBuilt - built, worst, slow50, slow100, over, frames, shownAt);
		fflush(testOut);
		all &= ok;
	}
	capture(gameScreen(), AUTOTEST_DIR "autotest_arrivals.bmp");
	integrityFullCheck("arrivals");
	return all && meshCorrupt == 0 && guardDamage == 0 && listDamage == 0;
}

// Crossing into a new area must not stop the game. The old map stays up, its objects keep their places in the world,
// and the new map then takes over without the picture changing.
typedef struct {
	int id, x, y, level, minY;
} KnownObject;

static int rememberObjects(KnownObject* out, int max, int margin, bool withHidden) {
	int count = 0;
	for (int i = 0; i < pickCount && count < max; i++) {
		const PickObject* p = &pickList[i];
		int x = p->tileX + (coordZoneX - 6) * 8, y = p->tileY + (coordZoneY - 6) * 8;
		int onMapX = p->tileX + mapShiftX, onMapY = p->tileY + mapShiftY;
		if (p->dynamic || (p->hidden && !withHidden) || onMapX < margin || onMapY < margin || onMapX >= SCENE_SIZE - margin || onMapY >= SCENE_SIZE - margin) continue;
		out[count++] = (KnownObject){p->id, x, y, p->level, p->minY};
	}
	return count;
}

// How many of a that lie on the map on screen, away from its edges, are missing from b.
// In a private area, ground with no height of its own gets one that depends on where the area begins, as in the client.
// There an object may come back a little higher or lower, and those are only counted.
static int objectsRaised = 0;

static int missingObjects(const KnownObject* a, int aCount, const KnownObject* b, int bCount, int* compared) {
	int missing = 0;
	*compared = objectsRaised = 0;
	for (int i = 0; i < aCount; i++) {
		int x = a[i].x - (mapZoneX - 6) * 8, y = a[i].y - (mapZoneY - 6) * 8;
		if (x < 6 || y < 6 || x >= SCENE_SIZE - 6 || y >= SCENE_SIZE - 6) continue;
		(*compared)++;
		bool found = false, raised = false;
		for (int k = 0; k < bCount && !found; k++) {
			if (b[k].id != a[i].id || b[k].x != a[i].x || b[k].y != a[i].y || b[k].level != a[i].level) continue;
			found = b[k].minY == a[i].minY;
			raised |= mapInPieces && abs(b[k].minY - a[i].minY) < 60 * 8;
		}
		if (!found && raised) objectsRaised++;
		else if (!found) missing++;
	}
	return missing;
}

// The world alone, without anything that moves.
static void captureWorld(u8* out) {
	int npcs = net.npcCount, players = net.playerCount, piles = groundPileCount;
	bool hidden = selfHidden;
	net.npcCount = net.playerCount = groundPileCount = 0;
	selfHidden = ripplesHeld = true;
	renderFrames(4);
	captureTop(out);
	ripplesHeld = false;
	net.npcCount = npcs;
	net.playerCount = players;
	groundPileCount = piles;
	selfHidden = hidden;
}

// The same view from the old map, trimmed and shifted, and from the new one. The player must be standing still.
static long pictureChange(const char* name) {
	u8 *old = malloc(FB_BYTES), *now = malloc(FB_BYTES);
	long different = -1;
	if (old && now && mapThread) {
		mapHold = true;
		while (!mapJob->done) gameFrames(20);
		mapHold = false;
		if (mapThread) {
			char path[96];
			captureWorld(old);
			// What the server changed since the area did, which the old map does not show. Trees come and go this way.
			for (int i = 0; i < net.changeCount; i++) {
				const NetLocChange* c = &net.changes[(net.changeHead + i) % NET_MAX_CHANGES];
				float px = c->x + 0.5f + (net.zoneX - 6) * 8 - net_world_x(&net), py = c->y + 0.5f + (net.zoneY - 6) * 8 - net_world_y(&net);
				if (c->kind != NET_CHANGE_RESET && fabsf(px) < 26 && fabsf(py) < 26) fprintf(testOut, " held %s kind=%d id=%d shape=%d from_player=%.0f,%.0f\n", name, c->kind, c->id, c->shape, px, py);
			}
			int shift = abs(mapShiftX) + abs(mapShiftY);
			gameFrames(20);
			if (!mapThread && shift && mapJob->rc == 0) {
				captureWorld(now);
				different = 0;
				for (int i = 0; i < gameBytes(); i += 3) if (memcmp(old + i, now + i, 3) != 0) different++;
				snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_swap_%s_old.bmp", name);
				writeBmp(path, old, gameOnBottom ? 320 : 400);
				snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_swap_%s_new.bmp", name);
				writeBmp(path, now, gameOnBottom ? 320 : 400);
			}
		}
	}
	free(old);
	free(now);
	return different;
}

static bool waitForMap(int ms) {
	for (int t = 0; t < ms && mapThread; t += 50) gameFrames(50);
	return !mapThread;
}

// Moves next to the edge of the present map, which makes the server send the next area.
static bool crossTo(int x, int y, const char* name, int walkX) {
	static KnownObject before[8000], during[8000], after[8000];
	char command[40], path[96];
	long swaps = mapSwaps, pauses = mapPauses, noRoom = mapNoRoom, rebuilds = net.rebuilds;
	while (settling) gameFrames(20); // the next map is not begun before that
	int beforeCount = rememberObjects(before, 8000, 6, true);
	snprintf(command, sizeof(command), "tele %d %d 0", x, y);
	net_command(&net, command);
	for (int t = 0; t < 5000 && net.rebuilds == rebuilds; t += 20) gameFrames(20);
	bool began = mapThread != NULL;
	int duringCount = rememberObjects(during, 8000, 6, false), compared = 0, moved = 0;
	for (int i = 0; i < duringCount; i++) {
		bool found = false;
		for (int k = 0; k < beforeCount && !found; k++) found = before[k].id == during[i].id && before[k].x == during[i].x && before[k].y == during[i].y && before[k].minY == during[i].minY;
		if (!found) moved++;
	}
	int startX = net_world_x(&net), blank = 0, frames = 0, unshaded = 0;
	if (walkX) net_walk(&net, startX + walkX, net_world_y(&net), false);
	markerHidden = true;
	while (mapThread && frames < 4000) {
		gameFrames(20);
		frames++;
		if (trisSubmitted < 100) blank++;
		// After the first moments, what is in sight has its shadows, also while walking. Land that only comes with the new
		// map gets them in the frames after it.
		for (u32 i = 0; i < chunkCount && frames > 60 && mapThread; i++) {
			if (!chunks[i].seen || !mesh.chunks[i].groundCount || shadowSquares[mesh.chunks[i].sector].known) continue;
			unshaded++;
			break;
		}
	}
	int walked = net_world_x(&net) - startX;
	bool finished = waitForMap(60000);
	gameFrames(300);
	int afterCount = rememberObjects(after, 8000, 0, true);
	int missing = missingObjects(before, beforeCount, after, afterCount, &compared);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_cross_%s.bmp", name);
	capture(gameOnBottom ? GFX_BOTTOM : GFX_TOP, path);
	markerHidden = false;
	bool ok = began && finished && mapSwaps == swaps + 1 && mapPauses == pauses && blank == 0 && unshaded == 0 && moved == 0 && missing == 0 && compared > 0 && mapShiftX == 0 && mapZoneX == net.zoneX && mapZoneY == net.zoneY;
	fprintf(testOut, "cross %s ok=%d began=%d swapped=%ld paused=%ld no_room=%ld frames=%d blank=%d unshaded=%d moved=%d of %d missing=%d of %d raised=%d walked=%d lost_changes=%ld at=%d,%d\n# %s\n", name, ok, began, mapSwaps - swaps, mapPauses - pauses, mapNoRoom - noRoom, frames, blank, unshaded, moved, duringCount, missing, compared, objectsRaised, walked, net.changesLost, net_world_x(&net), net_world_y(&net), loadReport);
	fflush(testOut);
	return ok;
}

static bool swapFocusTest(void) {
	static const struct { int fromX, fromY, toX, toY; const char* name; } PLACES[] = {
		{3222, 3218, 3256, 3225, "lumbridge"}, {3213, 3428, 3179, 3428, "varrock"}, {2526, 3296, 2560, 3300, "ardougne"}, {2600, 3296, 2634, 3296, "ardougne_east"}};
	bool all = true;
	zoom = 20.0f;
	pitch = 0.7f;
	for (int i = 0; i < 4; i++) {
		char command[40];
		snprintf(command, sizeof(command), "tele %d %d 0", PLACES[i].fromX, PLACES[i].fromY);
		net_command(&net, command);
		gameFrames(1500);
		waitForMap(60000);
		long rebuilds = net.rebuilds, noRoom = mapNoRoom, pauses = mapPauses;
		snprintf(command, sizeof(command), "tele %d %d 0", PLACES[i].toX, PLACES[i].toY);
		net_command(&net, command);
		for (int t = 0; t < 5000 && net.rebuilds == rebuilds; t += 20) gameFrames(20);
		// Looking back, because ahead the new land appears where the old map ended.
		yaw = PLACES[i].toX > PLACES[i].fromX ? (float)M_PI / 2 : -(float)M_PI / 2;
		gameFrames(700);
		long different = pictureChange(PLACES[i].name);
		waitForMap(60000);
		gameFrames(100);
		bool right = mapZoneX == net.zoneX && mapZoneY == net.zoneY && !mapThread && *testScene;
		// The fallback for two maps that do not fit counts too, as long as the right map ends up on screen.
		bool fellBack = mapNoRoom == noRoom + 1 && mapPauses == pauses + 1;
		bool ok = right && (fellBack || (different >= 0 && different < 960));
		fprintf(testOut, "swap %s ok=%d pixels_changed=%ld of 96000 fell_back=%d\n# %s\n", PLACES[i].name, ok, different, fellBack, loadReport);
		fflush(testOut);
		all &= ok;
	}
	return all && meshCorrupt == 0 && guardDamage == 0;
}

static bool crossFocusTest(void) {
	bool all = true;
	zoom = 20.0f;
	pitch = 0.7f;
	net_command(&net, "tele 3222 3218 0");
	gameFrames(4000);
	waitForMap(60000);
	all &= crossTo(3256, 3225, "lumbridge_east", 6);
	all &= crossTo(3222, 3225, "lumbridge_back", -4);

	// A second crossing before the first is finished: the first is given up and only the last one counts.
	long cancels = mapCancels, swaps = mapSwaps, pauses = mapPauses, rebuilds = net.rebuilds;
	net_command(&net, "tele 3256 3225 0");
	for (int t = 0; t < 5000 && net.rebuilds == rebuilds; t += 20) gameFrames(20);
	gameFrames(400);
	bool first = mapThread != NULL;
	rebuilds = net.rebuilds;
	net_command(&net, "tele 3222 3225 0");
	for (int t = 0; t < 5000 && net.rebuilds == rebuilds; t += 20) gameFrames(20);
	bool done = waitForMap(60000);
	gameFrames(300);
	bool changedMind = first && done && mapCancels == cancels + 1 && mapSwaps == swaps + 1 && mapPauses == pauses && mapZoneX == net.zoneX && mapShiftX == 0;
	fprintf(testOut, "cross twice ok=%d first=%d cancels=%ld swaps=%ld pauses=%ld\n", changedMind, first, mapCancels - cancels, mapSwaps - swaps, mapPauses - pauses);
	all &= changedMind;

	// A long teleport leaves the old map, so it is loaded the slow way.
	pauses = mapPauses;
	net_command(&net, "tele 3213 3428 0");
	gameFrames(4000);
	bool far = mapPauses == pauses + 1 && !mapThread && mapZoneX == net.zoneX && mapZoneY == net.zoneY;
	fprintf(testOut, "cross far ok=%d\n# %s\n", far, loadReport);
	all &= far;
	all &= crossTo(3179, 3440, "varrock_west", 0);
	all &= crossTo(3213, 3440, "varrock_back", 0);
	integrityFullCheck("cross");
	fprintf(testOut, "cross after corrupt=%ld guards=%ld list=%ld linear_kb=%lu lost_changes=%ld\n", meshCorrupt, guardDamage, listDamage, (unsigned long)(linearSpaceFree() >> 10), net.changesLost);
	return all && meshCorrupt == 0 && guardDamage == 0 && listDamage == 0 && net.changesLost == 0;
}

// Goes into a private area. The commands are a helper's on the test server, not part of the real one.
static bool enterPrivate(const char* name, bool inPlace) {
	char text[96];
	long rebuilds = net.rebuilds, pauses = mapPauses, npcErrors = net.npcErrors, playerErrors = net.playerErrors;
	snprintf(text, sizeof(text), "priv %s", name);
	net_command(&net, text);
	for (int t = 0; t < 15000 && net.rebuilds == rebuilds; t += 20) gameFrames(20);
	bool finished = waitForMap(60000);
	gameFrames(3500);
	int pieces = 0, turned = 0, blank = trisSubmitted < 100;
	for (int i = 0; i < SCENE_LEVELS * WORLD_ZONES * WORLD_ZONES; i++) {
		int piece = net.pieces[0][0][i];
		if (piece < 0) continue;
		pieces++;
		if (piece >> 1 & 3) turned++;
	}
	bool shown = mapInPieces && memcmp(mapPieces, net.pieces, sizeof(mapPieces)) == 0 && mapZoneX == net.zoneX && mapZoneY == net.zoneY;
	bool ok = net.rebuilds > rebuilds && finished && net.inPieces && shown && !blank && mapPauses > pauses && net.npcErrors == npcErrors && net.playerErrors == playerErrors;
	fprintf(testOut, "private %s ok=%d rebuilds=%ld in_pieces=%d pieces=%d turned=%d regions=%d shown=%d triangles=%d objects=%d npcs=%d at=%d,%d in_place=%d\n# %s\n", name, ok, net.rebuilds - rebuilds,
		net.inPieces, pieces, turned, net.regionCount, shown, (int)trisSubmitted, pickCount, net.npcCount, net_world_x(&net), net_world_y(&net), inPlace, loadReport);
	fflush(testOut);
	snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_private_%s.bin", name);
	FILE* f = fopen(text, "wb");
	if (f) {
		fwrite(net.pieces, 1, sizeof(net.pieces), f);
		fclose(f);
	}
	snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_private_%s.bmp", name);
	capture(gameOnBottom ? GFX_BOTTOM : GFX_TOP, text);
	return ok;
}

static bool privateFocusTest(void) {
	bool all = true;
	zoom = 16.0f;
	pitch = 0.7f;
	net_command(&net, "tele 3222 3218 0");
	gameFrames(4000);
	waitForMap(60000);
	all &= enterPrivate("house", false);

	// Walking has to land where it was asked to, in an area whose edge lies outside the world.
	int fromX = net_world_x(&net), fromY = net_world_y(&net);
	net_walk(&net, fromX + 1, fromY, false);
	gameFrames(2500);
	bool walked = net_world_x(&net) == fromX + 1 && net_world_y(&net) == fromY;
	fprintf(testOut, "private walk ok=%d from=%d,%d to=%d,%d\n", walked, fromX, fromY, net_world_x(&net), net_world_y(&net));
	all &= walked;

	// Named again without a change, the area stays as it is, with everything the server has done to it.
	long rebuilds = net.rebuilds, pauses = mapPauses, adds = net.locAdds;
	int kept = pickCount;
	net_command(&net, "priv same");
	gameFrames(2500);
	bool same = net.rebuilds == rebuilds && mapPauses == pauses && !mapThread && pickCount >= kept && adds > 0;
	fprintf(testOut, "private same ok=%d rebuilds=%ld objects=%d then=%d changes_before=%ld\n", same, net.rebuilds - rebuilds, kept, pickCount, adds);
	all &= same;

	// A changed area in the same place must never be mistaken for the one on screen.
	all &= enterPrivate("swap", true);
	all &= enterPrivate("house2", false);

	// Out through the portal, which is an object like any other.
	bool left = false;
	for (int i = 0; i < pickCount && !left; i++) {
		const LocDef* d = pickList[i].def;
		if (!d || !d->name || strcmp(d->name, "Portal") != 0) continue;
		for (int o = 0; o < 5 && !left; o++) {
			if (!d->ops[o] || strcasecmp(d->ops[o], "Enter") != 0) continue;
			net_loc_action(&net, o, pickList[i].id, (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY);
			for (int t = 0; t < 12000 && net.inPieces; t += 100) gameFrames(100);
			gameFrames(1500);
			left = !net.inPieces && !mapInPieces && mapZoneX == net.zoneX;
		}
	}
	fprintf(testOut, "private portal ok=%d at=%d,%d\n", left, net_world_x(&net), net_world_y(&net));
	all &= left;

	all &= enterPrivate("cutscene", false);
	all &= enterPrivate("turned", false);
	all &= enterPrivate("caves", false);
	all &= enterPrivate("city", false);

	// Crossing inside a large private area is done in the background, like anywhere else.
	int x = net_world_x(&net), y = net_world_y(&net);
	all &= crossTo(x + 34, y, "private_east", 0);
	all &= crossTo(x, y, "private_back", 0);
	net_command(&net, "tele 3222 3218 0");
	gameFrames(4000);
	waitForMap(60000);
	bool back = !net.inPieces && !mapInPieces && mapZoneX == net.zoneX && trisSubmitted > 100;
	integrityFullCheck("private");
	fprintf(testOut, "private back ok=%d corrupt=%ld guards=%ld list=%ld lost_changes=%ld\n", back, meshCorrupt, guardDamage, listDamage, net.changesLost);
	return all && back && meshCorrupt == 0 && guardDamage == 0 && listDamage == 0;
}

// Run energy, weight and what floats over heads.
static bool statusFocusTest(void) {
	net_command(&net, "max");
	net_command(&net, "tele 3222 3218 0");
	gameFrames(4000);
	waitForMap(60000);
	int energy = net.runEnergy;
	bool runBefore = runMode;
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(320, widgets);
	if (!runMode) for (int i = 0; i < count; i++) if (widgets[i].id == WIDGET_RUN) tap(widgets[i].x + widgets[i].w / 2, widgets[i].y + widgets[i].h / 2);
	gameFrames(1500);
	bool kept = runMode && net.varps[VARP_RUN] == 1;
	int fromX = net_world_x(&net), fromY = net_world_y(&net);
	for (int leg = 0; leg < 6; leg++) {
		net_walk(&net, fromX, fromY + (leg & 1 ? 0 : 12), false);
		gameFrames(4500);
	}
	int spent = net.runEnergy;
	fprintf(testOut, "status run_before=%d kept=%d energy=%d after=%d\n", runBefore, kept, energy, spent);

	const char* text = net_component_text(&net, WEIGHT_TEXT);
	char weight[16];
	snprintf(weight, sizeof(weight), "%s", text ? text : "");
	net_command(&net, "item 1127 3");
	gameFrames(2500);
	text = net_component_text(&net, WEIGHT_TEXT);
	fprintf(testOut, "status weight='%s' with_armour='%s'\n", weight, text ? text : "");
	bool heavier = text && atoi(text) > atoi(weight);
	openTab(TAB_WORN);
	gameFrames(700);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_status_worn.bmp");

	// Protect from Melee, pressed like anyone would.
	openTab(TAB_PRAYER);
	gameFrames(1500);
	int cell = -1;
	for (int i = 0; i < gridCount; i++) if (strstr(gridCells[i].name, "Protect from Melee")) cell = i;
	if (cell >= 0) net_if_button(&net, PRAYER_INTERFACE, gridCells[cell].component);
	gameFrames(2000);
	zoom = 9.0f;
	int prayer = net.looks[NET_SELF_ID].prayerIcon, skull = net.looks[NET_SELF_ID].skullIcon;
	gameFrames(400);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_status_prayer.bmp");
	net.looks[NET_SELF_ID].skullIcon = 0; // only the picture: nobody here to be skulled by
	gameFrames(100);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_status_skull.bmp");
	bool drawn = prayerIcons[prayer < 0 ? 0 : prayer].count > 0 && skullIcons[0].count > 0;
	net.looks[NET_SELF_ID].skullIcon = (int8_t)skull;
	if (cell >= 0) net_if_button(&net, PRAYER_INTERFACE, gridCells[cell].component);
	gameFrames(1500);
	bool gone = net.looks[NET_SELF_ID].prayerIcon == -1;
	fprintf(testOut, "status prayer cell=%d icon=%d skull=%d drawn=%d gone=%d\n", cell, prayer, skull, drawn, gone);
	return kept && energy > 0 && spent < energy && heavier && prayer >= 0 && skull == -1 && drawn && gone;
}

static int roofTiles(void) {
	int count = 0;
	for (int l = 0; l < SCENE_LEVELS; l++) for (int x = 0; x < SCENE_SIZE; x++) for (int y = 0; y < SCENE_SIZE; y++) count += roofHidden[l][x][y] != 0;
	return count;
}

static bool roofsFocusTest(void) {
	static const struct { int x, y, plane; float pitch; int most, least; const char* name; } PLACES[] = {
		{3208, 3214, 0, 0.6f, 9999, 50, "castle"}, {3209, 3220, 1, 0.6f, 9999, 10, "castle_up"}, {3185, 3438, 0, 0.6f, 9999, 50, "bank"},
		{3165, 3487, 0, 1.1f, 9999, 0, "exchange"}, {3222, 3218, 0, 1.1f, 0, 0, "outside"}, {2662, 3305, 0, 1.1f, 0, 0, "market"},
		{2964, 3340, 0, 0.6f, 9999, 0, "falador"}, {3230, 3240, 0, 0.6f, 9999, 0, "behind"}};
	bool all = true;
	zoom = 14.0f;
	for (int i = 0; i < 8; i++) {
		char text[96];
		snprintf(text, sizeof(text), "tele %d %d %d", PLACES[i].x, PLACES[i].y, PLACES[i].plane);
		net_command(&net, text);
		gameFrames(2500);
		waitForMap(60000);
		gameFrames(1500);
		pitch = PLACES[i].pitch;
		roofMsMax = 0;
		roofsKept = roofStale = true;
		gameFrames(200);
		u32 before = trisSubmitted;
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_roof_%s_a.bmp", PLACES[i].name);
		capture(GFX_TOP, text);
		roofsKept = false;
		roofStale = true;
		gameFrames(200);
		int hidden = roofTiles();
		bool ok = hidden >= PLACES[i].least && hidden <= PLACES[i].most && net.plane == PLACES[i].plane;
		for (int turn = 0; turn < 32; turn++) { // the camera's side of it, from all around
			yaw += (float)M_PI / 16.0f;
			gameFrames(20);
		}
		fprintf(testOut, "roofs %s ok=%d plane=%d hidden=%d tris=%lu then=%lu ms_max=%.2f searches=%ld\n", PLACES[i].name, ok, net.plane, hidden, (unsigned long)before, (unsigned long)trisSubmitted, roofMsMax, roofSearches);
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_roof_%s_b.bmp", PLACES[i].name);
		capture(GFX_TOP, text);
		all &= ok;
	}
	return all;
}

static bool movingFocusTest(void) {
	static const struct { int x, y; float zoom; const char* name; } PLACES[] = {
		{3213, 3427, 14, "varrock"}, {3093, 3493, 14, "edgeville"}, {2662, 3305, 14, "ardougne"}, {2965, 3380, 14, "falador"}, {2438, 5171, 16, "tzhaar"}, {3222, 3218, 14, "lumbridge"},
		{2446, 5150, 16, "tzhaar2"}, {2616, 4824, 16, "altar"}, {3126, 3282, 16, "farm"}, {3222, 3344, 16, "field"}, {2844, 4836, 16, "mine"}};
	bool all = true;
	pitch = 0.75f;
	for (int i = 0; i < 11; i++) {
		char text[96];
		snprintf(text, sizeof(text), "tele %d %d 0", PLACES[i].x, PLACES[i].y);
		net_command(&net, text);
		gameFrames(2500);
		waitForMap(60000);
		zoom = PLACES[i].zoom;
		movingOff = true;
		movingDirty = true;
		gameFrames(1500);
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_moving_%s_a.bmp", PLACES[i].name);
		capture(GFX_TOP, text);
		int offCount = movingOnCount, off = hudFrameMs * 10;
		movingOff = false;
		movingDirty = true;
		gameFrames(4000);
		movingMsMax = 0;
		long poses = movingPoses, drawn = movingDrawn, start = nowMs(), frames = 0;
		double most = 0, sum = 0, work = 0;
		u64 last = svcGetSystemTick();
		while ((u32)nowMs() - (u32)start < 3000 && aptMainLoop()) {
			handleInput(0, 0, NO_TOUCH, NO_PAD);
			frameTick(16.7, testScene);
			u64 now = svcGetSystemTick();
			double ms = (now - last) / (double)CPU_TICKS_PER_MSEC;
			last = now;
			if (ms > most) most = ms;
			sum += ms;
			work += C3D_GetProcessingTime();
			frames++;
		}
		size_t used = 0;
		for (int b = 0; b < movingBlockCount; b++) used += movingBlocks[b].size;
		int broken = 0;
		for (int m = 0; m < movingMap.modelCount; m++) broken += movingMap.models[m].broken;
		bool ok = movingOnCount > 0 && movingPoses > poses && offCount == 0;
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_moving_%s_b.bmp", PLACES[i].name);
		capture(GFX_TOP, text);
		fprintf(testOut, "moving %s ok=%d on=%d of=%d kinds=%d still_kinds=%d poses=%ld blocks=%d kb=%lu no_room=%ld work_ms_max=%.2f frame_avg=%.1f frame_max=%.1f before=%d draws=%lu cmd=%.2f drawn=%ld work=%.1f\n", PLACES[i].name, ok, movingOnCount, movingMap.placeCount, movingMap.modelCount, broken,
			movingPoses - poses, movingBlockCount, (unsigned long)(used >> 10), movingNoRoom, movingMsMax, sum / frames, most, off, (unsigned long)drawCalls, cmdPeak, (movingDrawn - drawn) / frames, work / frames);
		all &= ok;
	}

	// A fire lit by the server, and then taken away with the map file's own state.
	int before = movingOnCount;
	net_command(&net, "object 2732");
	gameFrames(2500);
	bool lit = movingExtra.placeCount > 0 && movingExtra.places[movingExtra.placeCount - 1].on;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_moving_fire.bmp");
	fprintf(testOut, "moving fire lit=%d extra=%d on=%d then=%d\n", lit, movingExtra.placeCount, before, movingOnCount);

	// A rope the server swings once.
	net_command(&net, "max");
	net_command(&net, "tele 2551 3554 0");
	gameFrames(3500);
	waitForMap(60000);
	zoom = 14.0f;
	long onces = movingOnces;
	bool swung = false, over = false;
	for (int i = 0; i < pickCount && !swung; i++) {
		const LocDef* d = pickList[i].def;
		if (pickList[i].hidden || !d || !d->name || (!strstr(d->name, "ope") && !strstr(d->name, "wing"))) continue;
		for (int o = 0; o < 5 && !swung; o++) {
			if (!d->ops[o] || strncasecmp(d->ops[o], "Swing", 5) != 0) continue;
			net_loc_action(&net, o, pickList[i].id, (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY);
			for (int t = 0; t < 9000 && !swung; t += 50) {
				gameFrames(50);
				for (int n = 0; n < movingExtra.placeCount; n++) swung |= movingExtra.places[n].once && movingExtra.places[n].on;
			}
			capture(GFX_TOP, AUTOTEST_DIR "autotest_moving_rope.bmp");
			gameFrames(5000);
			over = true;
			for (int n = 0; n < movingExtra.placeCount; n++) over &= !movingExtra.places[n].once || movingExtra.places[n].gone;
			capture(GFX_TOP, AUTOTEST_DIR "autotest_moving_rope_after.bmp");
		}
	}
	fprintf(testOut, "moving rope once=%ld seen=%d over=%d at=%d,%d\n", movingOnces - onces, swung, over, net_world_x(&net), net_world_y(&net));

	// Hundreds of changes in one place must not use up the lists.
	net_command(&net, "tele 3222 3218 0");
	gameFrames(4000);
	waitForMap(60000);
	int most = 0;
	for (int i = 0; i < 700; i++) {
		int x = net.localX + i % 5, y = net.localY + 2;
		waitForGpu();
		removeAt(0, x, y, 2);
		addAt(2732, 0, 0, x, y, 10, i & 3);
		if (dynamicCount > most) most = dynamicCount;
		if (i % 10 == 9) gameFrames(20);
	}
	gameFrames(500);
	int live = activeDynamic();
	capture(GFX_TOP, AUTOTEST_DIR "autotest_moving_many.bmp");
	integrityFullCheck("moving");
	bool lists = live >= 5 && most <= MAX_DYNAMIC && meshCorrupt == 0 && guardDamage == 0 && listDamage == 0;
	fprintf(testOut, "moving many ok=%d live=%d most=%d extra=%d models=%d corrupt=%ld guards=%ld list=%ld\n", lists, live, most, movingExtra.placeCount, movingExtra.modelCount, meshCorrupt, guardDamage, listDamage);
	return all && lit && swung && over && lists;
}

static bool pressCombatNamed(const char* name) {
	for (int i = 0; i < combatButtonCount; i++) {
		if (strcasecmp(combatButtons[i].label, name) != 0) continue;
		int x, y, w;
		combatPlace(i, 320, &x, &y, &w);
		tap(x + w / 2, y + 10);
		gameFrames(2000);
		return true;
	}
	return false;
}

static bool autocastFocusTest(void) {
	static const struct { int staff, book; const char *spell, *name; int choices; } STAVES[] = {{1381, 0, "Fire strike", "modern", 17}, {13867, 1, "Ice barrage", "ancient", 21}};
	bool all = true;
	net_command(&net, "max");
	for (int i = 0; i < 2; i++) {
		char text[64];
		snprintf(text, sizeof(text), "spellbook %d", STAVES[i].book);
		net_command(&net, text);
		snprintf(text, sizeof(text), "item %d 1", STAVES[i].staff);
		net_command(&net, text);
		gameFrames(2500);
		openTab(TAB_BAG);
		gameFrames(1000);
		int slot = findInBag(STAVES[i].staff);
		if (slot >= 0) pressBag(slot);
		gameFrames(2500);
		openTab(TAB_COMBAT);
		gameFrames(1000);
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_cast_%s_a.bmp", STAVES[i].name);
		capture(GFX_BOTTOM, text);
		int button = -1;
		for (int k = 0; k < combatButtonCount; k++) if (combatIface.id == STAFF_INTERFACE && combatButtons[k].component == 5) button = k;
		if (button >= 0) {
			int x, y, w;
			combatPlace(button, 320, &x, &y, &w);
			tap(x + w / 2, y + 10);
			gameFrames(2000);
		}
		int choices = combatChoosing ? combatButtonCount : 0, unnamed = 0;
		for (int k = 0; k < choices; k++) unnamed += !combatButtons[k].label[0];
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_cast_%s_b.bmp", STAVES[i].name);
		capture(GFX_BOTTOM, text);
		bool pressed = pressCombatNamed(STAVES[i].spell);
		const IfaceComponent* shown = combatLoaded && combatIface.id == STAFF_INTERFACE ? staffSpellShown() : NULL;
		bool chosen = shown && strcasecmp(staffSpellName(shown->spriteId), STAVES[i].spell) == 0;
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_cast_%s_c.bmp", STAVES[i].name);
		capture(GFX_BOTTOM, text);
		fflush(testOut);
		fprintf(testOut, "autocast %s slot=%d button=%d choices=%d unnamed=%d pressed=%d chosen=%d shown='%s'\n", STAVES[i].name, slot, button, choices, unnamed, pressed, chosen, shown ? staffSpellName(shown->spriteId) : "");
		all &= choices == STAVES[i].choices && unnamed == 0 && pressed && chosen;
	}
	// Cancel leaves things as they were.
	int again = -1;
	for (int k = 0; k < combatButtonCount; k++) if (combatIface.id == STAFF_INTERFACE && combatButtons[k].component == 4) again = k;
	if (again >= 0) {
		int x, y, w;
		combatPlace(again, 320, &x, &y, &w);
		tap(x + w / 2, y + 10);
		gameFrames(2000);
	}
	bool opened = combatChoosing, cancelled = pressCombatNamed("Cancel") && !combatChoosing && combatIface.id == STAFF_INTERFACE;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_cast_cancel.bmp");
	fprintf(testOut, "autocast cancel opened=%d back=%d\n", opened, cancelled);

	// The spell is really cast at someone.
	net_command(&net, "spellbook 0");
	net_command(&net, "item 1381 1");
	net_command(&net, "item 558 100");
	net_command(&net, "item 554 100");
	net_command(&net, "item 556 100");
	gameFrames(2000);
	openTab(TAB_BAG);
	gameFrames(700);
	int slot = findInBag(1381);
	if (slot >= 0) pressBag(slot);
	gameFrames(2000);
	openTab(TAB_COMBAT);
	gameFrames(800);
	for (int k = 0; k < combatButtonCount; k++) if (combatIface.id == STAFF_INTERFACE && combatButtons[k].component == 5) {
		int x, y, w;
		combatPlace(k, 320, &x, &y, &w);
		tap(x + w / 2, y + 10);
		break;
	}
	gameFrames(2000);
	pressCombatNamed("Wind strike");
	net_command(&net, "tele 3235 3219 0");
	gameFrames(5000);
	int runes = findInBag(558), had = runes >= 0 ? bagAmountAt(runes) : 0, left = had;
	for (int i = 0; i < net.npcCount && left == had; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		for (int op = 0; d && op < 5; op++) if (d->ops[op] && strcmp(d->ops[op], "Attack") == 0) {
			net_npc_action(&net, op, net.npcs[i].index);
			gameFrames(7000);
			runes = findInBag(558);
			left = runes >= 0 ? bagAmountAt(runes) : 0;
			break;
		}
	}
	capture(GFX_TOP, AUTOTEST_DIR "autotest_cast_fight.bmp");
	fprintf(testOut, "autocast fight mind_runes=%d left=%d\n", had, left);
	return all && opened && cancelled && left < had;
}

static bool reconnectFocusTest(void) {
	bool all = true;
	for (int round = 0; round < 2; round++) {
		int x = net_world_x(&net), y = net_world_y(&net);
		int tries = 0;
		if (round == 0) shutdown(net.sock, SHUT_RDWR);
		for (int t = 0; t < 100 && online; t++) {
			if (round) net.lastHeardMs = nowMs() - NET_SILENCE_MS; // as if nothing had come for that long. A message that is already here undoes it
			frameTick(16.7, testScene);
			tries++;
		}
		bool noticed = !online && net.dropped && !net.loggedOut;
		char why[64];
		snprintf(why, sizeof(why), "%.60s", net.error);
		long start = nowMs();
		bool back = reconnect(testScene);
		long took = nowMs() - start;
		capture(GFX_BOTTOM, round ? AUTOTEST_DIR "autotest_reconnect2.bmp" : AUTOTEST_DIR "autotest_reconnect.bmp");
		gameFrames(5000);
		int items = 0;
		for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) >= 0) items++;
		bool same = online && !net.inLobby && abs(net_world_x(&net) - x) < 3 && abs(net_world_y(&net) - y) < 3;
		bool secret = password[0] == 0;
		fprintf(testOut, "reconnect tries=%d\n", tries);
		fprintf(testOut, "reconnect round=%d noticed=%d why='%s' back=%d ms=%ld same_place=%d lobby=%d npcs=%d items=%d typed_password_gone=%d scene=%d\n", round, noticed, why, back, took, same, net.inLobby, net.npcCount, items, secret, *testScene);
		all &= noticed && back && same && secret && *testScene;
		if (!back) return false;
	}
	capture(GFX_TOP, AUTOTEST_DIR "autotest_reconnect_game.bmp");
	return all;
}

static bool headsFocusTest(void) {
	net_command(&net, "tele 3222 3218 0");
	gameFrames(9000);
	int index = -1, option = -1;
	for (int i = 0; i < net.npcCount && index < 0; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		if (!d || !d->name || strcmp(d->name, "Hans") != 0) continue;
		for (int op = 0; op < 5; op++) if (d->ops[op] && strcmp(d->ops[op], "Talk-to") == 0) {
			index = net.npcs[i].index;
			option = op;
		}
	}
	fprintf(testOut, "heads hans=%d option=%d\n", index, option);
	if (index < 0) return false;
	net_npc_action(&net, option, index);
	for (int t = 0; t < 200 && !headShown(); t++) gameFrames(100);
	gameFrames(1500);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_head_npc.bmp");
	bool npc = headShown() && net.headKind == NET_HEAD_NPC;
	int frames = 0, last = headDrawnFrame;
	for (int t = 0; t < 30; t++) {
		gameFrames(100);
		if (headDrawnFrame != last) frames++;
		last = headDrawnFrame;
	}
	fprintf(testOut, "heads npc=%d kind=%d id=%d anim=%d component=%d frames_seen=%d triangles=%u\n", npc, net.headKind, net.headNpc, net.headAnim, net.headComponent & 0xFFFF, frames, headMesh.indexCount / 3);
	// Hans never has the player speak, but a Man starts that way.
	for (int step = 0; step < 8 && dialogActive(); step++) {
		panelDirty = true;
		gameFrames(300);
		int press = -1;
		for (int i = 0; i < dialogRowCount; i++) if (dialogRows[i].component != -1 && dialogRows[i].w > 0) press = i;
		if (press >= 0) tap(dialogRows[press].x + 20, dialogRows[press].y + 8);
		gameFrames(1500);
	}
	net_command(&net, "tele 3235 3219 0");
	gameFrames(9000);
	bool player = false;
	for (int attempt = 0; attempt < 8 && !player; attempt++) {
		int man = -1, talk = -1, skip = attempt; // a different one each time, since some are shut in
		for (int i = 0; i < net.npcCount && man < 0; i++) {
			const NpcDef* d = npcShown(net.npcs[i].type);
			if (!d || !d->name || (strcmp(d->name, "Man") != 0 && strcmp(d->name, "Woman") != 0) || skip-- > 0) continue;
			for (int op = 0; op < 5; op++) if (d->ops[op] && strcmp(d->ops[op], "Talk-to") == 0) {
				man = net.npcs[i].index;
				talk = op;
			}
		}
		fprintf(testOut, "  heads man=%d\n", man);
		if (man < 0) break;
		net_npc_action(&net, talk, man);
		for (int t = 0; t < 80 && !player; t++) {
			gameFrames(100);
			if (headShown() && net.headKind == NET_HEAD_PLAYER) player = true;
		}
	}
	gameFrames(1200);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_head_player.bmp");
	fprintf(testOut, "heads player=%d anim=%d seq=%d\n", player, net.headAnim, headSeq);
	return npc && player;
}

// ---- screens with no page of their own ----

static bool screenWait(int id) {
	for (int t = 0; t < 120 && !(screenActive() && screenNow.id == id); t++) gameFrames(100);
	for (int t = 0; t < 80 && (screenDirty || screenModelsLeft || screenNow.later); t++) gameFrames(100);
	gameFrames(300);
	return screenActive() && screenNow.id == id;
}

static void screenReport(const char* when, const char* shot) {
	fprintf(testOut, "%s id=%d main=%d side=%d parts=%d size=%dx%d stopped=%d icons=%d later=%d heap_kb=%lu linear_kb=%lu\n", when, screenNow.id, screenViews[0].id, screenViews[1].id, screenNow.itemCount, screenNow.right - screenNow.left, screenNow.bottom - screenNow.top, screenViews[screenShown].stopped, screenIconsMade, screenNow.later, (unsigned long)(mallinfo().uordblks >> 10), (unsigned long)(linearSpaceFree() >> 10));
	char seen[14][40];
	int count = 0;
	ScreenEntry found[SCREEN_MAX_ENTRIES];
	for (int y = screenNow.top + 2; y < screenNow.bottom && count < 14; y += 9) {
		for (int x = screenNow.left + 2; x < screenNow.right && count < 14; x += 9) {
			if (screen_entries(&screenNow, screenHost(), x, y, found, SCREEN_MAX_ENTRIES) == 0) continue;
			bool old = false;
			for (int i = 0; i < count; i++) if (strncmp(seen[i], found[0].label, 39) == 0) old = true;
			if (old) continue;
			snprintf(seen[count], sizeof(seen[0]), "%.39s", found[0].label);
			fprintf(testOut, "  choice '%s' kind=%d\n", seen[count++], found[0].kind);
		}
	}
	if (!shot) return;
	char path[80];
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_scr_%s.bmp", shot);
	dialogShot(path);
}

// Finds a choice by its words, moves the screen so that it shows, and gives the place to press.
static bool screenFind(const char* words, int* outX, int* outY) {
	ScreenEntry found[SCREEN_MAX_ENTRIES];
	for (int y = screenNow.top + 2; y < screenNow.bottom; y += 5) {
		for (int x = screenNow.left + 2; x < screenNow.right; x += 5) {
			if (screen_entries(&screenNow, screenHost(), x, y, found, SCREEN_MAX_ENTRIES) == 0 || !strstr(found[0].label, words)) continue;
			ScreenView* v = &screenViews[screenShown];
			v->panX = x + 4 - screenNow.left - 160;
			v->panY = y + 4 - screenNow.top - 109;
			int left, top;
			screenOrigin(320, &left, &top);
			*outX = (x + 3 - left) * 256 / screenScale(320);
			*outY = (y + 3 - top) * 256 / screenScale(320) + SCREENS_BAR_H;
			fprintf(testOut, "  found '%s' at %d,%d on the canvas, press %d,%d\n", found[0].label, x, y, *outX, *outY);
			return true;
		}
	}
	fprintf(testOut, "  no choice with '%s'\n", words);
	return false;
}

static bool screenTap(const char* words) {
	int x, y;
	if (!screenFind(words, &x, &y)) return false;
	tap(x, y);
	return true;
}

static bool screenTapClose(void) {
	tap(320 - SCREENS_BUTTON_W / 2, 10);
	for (int t = 0; t < 40 && screenActive(); t++) gameFrames(100);
	return !screenActive();
}

static void testCommands(const char* const* list, int count) {
	for (int i = 0; i < count; i++) {
		net_command(&net, list[i]);
		gameFrames(650);
	}
}

static bool pageWait(int kind) {
	for (int t = 0; t < 120 && pageKind != kind; t++) gameFrames(100);
	gameFrames(1200);
	return pageKind == kind;
}

static void useOnNearest(const char* name, int item) {
	int slot = -1;
	for (int i = 0; i < 28; i++) if (bagItemAt(i) == item) slot = i;
	for (int i = 0; i < pickCount; i++) {
		const LocDef* d = pickList[i].def;
		if (!d || !d->name || strcasecmp(d->name, name) != 0) continue;
		net_use_item_on_loc(&net, BAG_INTERFACE, slot, item, pickList[i].id, (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY);
		return;
	}
	fprintf(testOut, "no %s here\n", name);
}

static void useInBag(int item, int on) {
	int a = -1, b = -1;
	for (int i = 0; i < 28; i++) {
		if (bagItemAt(i) == item) a = i;
		if (bagItemAt(i) == on) b = i;
	}
	net_use_item_on_item(&net, BAG_INTERFACE, a, item, b, on);
}

// The same page with the screens swapped, where it is wider.
static void wideShot(const char* path) {
	swapScreens();
	gameFrames(800);
	panelDirty = true;
	gameFrames(300);
	capture(GFX_TOP, path);
	swapScreens();
	gameFrames(500);
}

static int makeFind(int product) {
	for (int i = 0; i < makeCount; i++) if (makeRows[i].product == product) return i;
	return -1;
}

static void makePlace(int row, int* x, int* y) {
	listCell(row, 320, x, y);
	if (*y + LIST_CELL_H > PAGE_BOTTOM || *y < PAGE_TOP) {
		scrollList(&pageScroll, row / LIST_COLUMNS * LIST_CELL_H, PAGE_BOTTOM - PAGE_TOP, listTotal(makeCount));
		gameFrames(300);
		listCell(row, 320, x, y);
	}
	*x += 60;
	*y += 18;
}

static void makeReport(const char* name) {
	char file[96];
	snprintf(file, sizeof(file), AUTOTEST_DIR "autotest_make_%s.bmp", name);
	pageShot(file);
	int ready = 0;
	for (int i = 0; i < makeCount; i++) {
		char label[64], note[64];
		makeName(&makeRows[i], label, sizeof(label));
		makeNote(i, note, sizeof(note));
		fprintf(testOut, "  %s row %d '%s' '%s' ready=%d\n", name, i, label, note, makeReady[i]);
		if (makeReady[i]) ready++;
	}
	if (makeScreen == SMITHING_SCREEN) wideShot(AUTOTEST_DIR "autotest_make_wide.bmp");
	fprintf(testOut, "%s rows=%d ready=%d screen=%d\n", name, makeCount, ready, makeScreen);
}

// Presses an amount and a product, and waits for that many to be made.
static bool makeOne(const char* name, int amount, int product, int each) {
	int row = makeFind(product), x, y, before = bagCount(product);
	if (row < 0) return false;
	tap(4 + amount * (PAGE_BUTTON_W + 4) + PAGE_BUTTON_W / 2, PAGE_BUTTON_Y + 8);
	gameFrames(200);
	bool chosen = makeAmount == amount;
	makePlace(row, &x, &y);
	tap(x, y);
	for (int t = 0; t < 150 && bagCount(product) < before + each; t++) gameFrames(100);
	gameFrames(700);
	bool made = bagCount(product) == before + each;
	fprintf(testOut, "%s chosen=%d product=%d %d->%d made=%d open=%d last='%.60s'\n", name, chosen, product, before, bagCount(product), made, pageKind, net.lastMessage);
	return chosen && made;
}

static bool screenSmithTest(void) {
	const int BAR = 2351, DAGGER = 1203, NAILS = 4820;
	static const char* const SETUP[] = {"empty", "max", "item 2347 1", "item 2351 10", "tele 3187 3425 0"};
	testCommands(SETUP, 5);
	gameFrames(7000);
	useOnNearest("Anvil", BAR);
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("smith");
	int x, y, row = makeFind(DAGGER);
	if (row < 0 || !makeReady[row]) return false;
	makePlace(row, &x, &y);
	pressAndHold(KEY_TOUCH, x, y);
	bool listed = menuOpen && menuCount == 5 && menuEntries[0].kind == ENTRY_PAGE;
	for (int i = 0; menuOpen && i < menuCount; i++) fprintf(testOut, "  option '%s'\n", menuEntries[i].label);
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_make_menu.bmp");
	if (menuOpen) pressAndHold(KEY_B, 0, 0);
	bool still = pageKind == PAGE_MAKE && bagCount(BAR) == 10;
	bool one = makeOne("smith one", MAKE_1, DAGGER, 1) && bagCount(BAR) == 9;
	if (pageKind != PAGE_MAKE) useOnNearest("Anvil", BAR);
	if (!pageWait(PAGE_MAKE)) return false;
	testKeyboardText = "2";
	bool typed = makeOne("smith typed", MAKE_X, NAILS, 30) && bagCount(BAR) == 7;
	if (pageKind != PAGE_MAKE) useOnNearest("Anvil", BAR);
	if (!pageWait(PAGE_MAKE)) return false;
	bool five = makeOne("smith five", MAKE_5, DAGGER, 5) && bagCount(BAR) == 2;
	if (pageKind != PAGE_MAKE) useOnNearest("Anvil", BAR);
	if (!pageWait(PAGE_MAKE)) return false;
	row = makeFind(1115); // a platebody, which takes five
	bool dark = row >= 0 && !makeReady[row];
	bool all = makeOne("smith all", MAKE_ALL, DAGGER, 2) && bagCount(BAR) == 0;
	if (pageKind == PAGE_MAKE) tap(320 - CLOSE_W / 2, 9);
	gameFrames(1000);
	bool closed = pageKind == PAGE_NONE;
	fprintf(testOut, "smith listed=%d still=%d one=%d typed=%d five=%d dark=%d all=%d closed=%d\n", listed, still, one, typed, five, dark, all, closed);
	return listed && still && one && typed && five && dark && all && closed;
}

static bool craftGoldTest(void) {
	static const char* const SETUP[] = {"empty", "max", "item 1592 1", "item 1597 1", "item 2357 3", "item 1607 1", "item 2355 3", "item 5523 1", "item 9434 1", "tele 3226 3254 0"};
	testCommands(SETUP, 10);
	gameFrames(7000);
	useOnNearest("Furnace", 2357);
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("gold");
	bool order = makeCount == 29 && makeRows[8].tool == makeRows[9].tool && bagTotal(makeRows[14].tool) == 1 && bagTotal(makeRows[15].tool) == 0;
	bool ring = makeOne("gold ring", MAKE_1, 1637, 1);
	if (pageKind != PAGE_MAKE) useOnNearest("Furnace", 2357);
	if (!pageWait(PAGE_MAKE)) return false;
	bool necklace = makeOne("gold necklace", MAKE_ALL, 1654, 2);
	if (pageKind == PAGE_MAKE) tap(320 - CLOSE_W / 2, 9);
	gameFrames(1200);
	useOnNearest("Furnace", 2355);
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("silver");
	bool tiara = makeOne("silver tiara", MAKE_1, 5525, 1);
	if (pageKind != PAGE_MAKE) useOnNearest("Furnace", 2355);
	if (!pageWait(PAGE_MAKE)) return false;
	bool bolts = makeOne("silver bolts", MAKE_ALL, 9382, 20);
	fprintf(testOut, "craftgold order=%d ring=%d necklace=%d tiara=%d bolts=%d\n", order, ring, necklace, tiara, bolts);
	return order && ring && necklace && tiara && bolts;
}

static bool craftSoftTest(void) {
	static const char* const SETUP[] = {"empty", "max", "item 1733 1", "item 1734 5", "item 1741 3", "item 1785 1", "item 1775 3", "item 1779 2", "item 10814 1", "item 1739 2", "item 995 5", "tele 3209 3213 1"};
	testCommands(SETUP, 12);
	gameFrames(6000);
	useInBag(1733, 1741);
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("leather");
	bool gloves = makeOne("leather gloves", MAKE_1, 1059, 1);
	useInBag(1785, 1775);
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("glass");
	bool vials = makeOne("glass vials", MAKE_ALL, 229, 3);
	for (int i = 0; i < pickCount; i++) {
		const LocDef* d = pickList[i].def;
		int op = -1;
		for (int k = 0; d && k < 5; k++) if (d->ops[k] && strcasecmp(d->ops[k], "Spin") == 0) op = k;
		if (op < 0) continue;
		net_loc_action(&net, op, pickList[i].id, (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY);
		break;
	}
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("spin");
	bool strings = makeOne("spin strings", MAKE_ALL, 1777, 2);
	net_command(&net, "tele 3274 3191 0");
	gameFrames(8000);
	bool tanned = false;
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		int op = -1;
		for (int k = 0; d && k < 5; k++) if (d->ops[k] && strcasecmp(d->ops[k], "Trade") == 0) op = k;
		if (op < 0 || !d->name || strcasecmp(d->name, "Ellis") != 0) continue;
		net_npc_action(&net, op, net.npcs[i].index);
		if (!pageWait(PAGE_MAKE)) return false;
		makeReport("tan");
		tanned = makeOne("tan soft", MAKE_ALL, 1741, 2);
		break;
	}
	fprintf(testOut, "craftsoft gloves=%d vials=%d strings=%d tanned=%d coins=%d\n", gloves, vials, strings, tanned, bagCount(995));
	return gloves && vials && strings && tanned && bagCount(995) == 3;
}

static bool screenEquipTest(void) {
	net_command(&net, "empty");
	gameFrames(700);
	net_command(&net, "item 1277 1");
	gameFrames(800);
	net_button(&net, 387, 55);
	bool open = screenWait(667);
	screenReport("equip", "equip");
	bool side = screenViews[1].id == 670;
	if (side) {
		tap(30, 10);
		gameFrames(1200);
		screenReport("equip side", "equip_side");
		screenTap("Equip Bronze sword");
		gameFrames(2000);
		tap(30, 10);
		gameFrames(1500);
		screenReport("equip worn", "equip_worn");
	}
	const NetInv* worn = net_inventory(&net, 94);
	bool wearing = worn && worn->count > 3 && worn->items[3] == 1277;
	bool closed = screenTapClose();
	fprintf(testOut, "equip open=%d side=%d wearing=%d closed=%d\n", open, side, wearing, closed);
	return open && side && wearing && closed;
}

static bool geTap(const char* label, int which) {
	GeButton buttons[GE_MAX_BUTTONS];
	int count = geButtons(320, buttons);
	for (int i = 0; i < count; i++) {
		if (strcmp(buttons[i].label, label) != 0 || which-- > 0) continue;
		tap(buttons[i].x + buttons[i].w / 2, buttons[i].y + buttons[i].h / 2);
		gameFrames(1400);
		return true;
	}
	fprintf(testOut, "  no button '%s' %d in mode %d\n", label, which, geModeNow);
	return false;
}

static void geShot(const char* name) {
	char file[96], stats[200];
	snprintf(file, sizeof(file), AUTOTEST_DIR "autotest_ge_%s.bmp", name);
	pageShot(file);
	if (strcmp(name, "sell") == 0 || strcmp(name, "collect") == 0) {
		snprintf(file, sizeof(file), AUTOTEST_DIR "autotest_ge_%s_wide.bmp", name);
		wideShot(file);
	}
	pageText(GE_SCREEN << 16 | GE_STATS_TEXT, stats, sizeof(stats));
	fprintf(testOut, "ge %s mode=%d open=%d item=%d amount=%ld price=%ld selling=%d list=%d stats='%s' last='%.60s'\n", name, geModeNow, geOpen(), geItem(), (long)net.varps[GE_AMOUNT_VARP], (long)net.varps[GE_PRICE_VARP], geSelling(), geListCount(), stats, net.lastMessage);
}

static int geOfferOf(int item, bool selling) {
	for (int i = 0; i < NET_OFFERS; i++) if (net.offers[i].state && net.offers[i].item == item && net.offers[i].selling == selling) return i;
	return -1;
}

static void geTapSlot(int slot) {
	int x, y;
	geCell(slot, 320, &x, &y);
	tap(x + 70, y + 30);
	gameFrames(1400);
}

// Stops an offer if it is still going, and collects all of it.
static void geEmpty(int slot) {
	geTapSlot(slot);
	if (net.offers[slot].state && net.offers[slot].state != GE_FINISHED) geTap("Abort", 0);
	for (int i = 0; i < 3 && net.offers[slot].state; i++) {
		if (!geTap("Collect", 0) && !geTap("Items", 0)) break;
	}
	if (geModeNow != GE_OVERVIEW) geTap("Back", 0);
}

static bool screenExchangeTest(void) {
	const int LOGS = 1511;
	static const char* const SETUP[] = {"empty", "item 1511 5", "item 995 100000", "tele 3165 3486 0"};
	testCommands(SETUP, 4);
	gameFrames(7000);
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		int op = -1;
		for (int k = 0; d && k < 5; k++) if (d->ops[k] && strcmp(d->ops[k], "Exchange") == 0) op = k;
		if (op < 0) continue;
		net_npc_action(&net, op, net.npcs[i].index);
		break;
	}
	if (!pageWait(PAGE_EXCHANGE)) return false;
	u32 began = (u32)nowMs();
	for (int i = 0; i < NET_OFFERS; i++) if (net.offers[i].state) geEmpty(i); // left by an earlier run
	int logs = bagCount(LOGS), money = bagCount(995);
	geShot("overview");
	geTap("Sell", 0);
	geShot("bag");
	bool bag = geModeNow == GE_BAG && geListCount() >= 2;
	int row = -1;
	for (int i = 0; i < geListCount(); i++) if (bagItemAt(geBagSlots[i]) == LOGS && row < 0) row = i;
	int x, y;
	listCell(row, 320, &x, &y);
	tap(x + 60, y + 18);
	gameFrames(1800);
	geTap("All", 0);
	geTap("+5%", 0);
	int price = net.varps[GE_PRICE_VARP];
	geTap("+", 0);
	geTap("+", 1);
	bool plus = net.varps[GE_AMOUNT_VARP] == logs + 1 && net.varps[GE_PRICE_VARP] == price + 1;
	geTap("-", 0);
	testKeyboardText = "9000";
	geTap("Other", 1);
	gameFrames(800);
	bool typed = net.varps[GE_PRICE_VARP] == 9000;
	geShot("sell");
	bool form = geModeNow == GE_FORM && geItem() == LOGS && net.varps[GE_AMOUNT_VARP] == logs;
	geTap("Confirm", 0);
	int slot = geOfferOf(LOGS, true);
	bool sold = slot >= 0 && geModeNow == GE_OVERVIEW && bagCount(LOGS) == 0 && net.offers[slot].count == logs && net.offers[slot].price == 9000;
	geShot("sold");
	fprintf(testOut, "exchange bag=%d form=%d plus=%d typed=%d sold=%d slot=%d\n", bag, form, plus, typed, sold, slot);
	for (int t = 0; t < 300 && !findReady(); t++) gameFrames(100);
	fprintf(testOut, "exchange names=%u bytes=%u ready=%d after=%lums\n", (unsigned)findCount, (unsigned)findNamesUsed, findReady(), (unsigned long)((u32)nowMs() - began));
	testKeyboardText = "yew log";
	geTap("Buy", 0);
	gameFrames(1000);
	geShot("results");
	bool found = geModeNow == GE_RESULTS && findResultCount >= 1;
	int yew = found ? findItems[findResults[0]].id : -1;
	tap(60, PAGE_TOP + 18);
	gameFrames(1800);
	geTap("+1", 0);
	geTap("-5%", 0);
	testKeyboardText = "1"; // too little for anybody to sell at
	geTap("Other", 1);
	gameFrames(800);
	geShot("buy");
	int buying = geOpen();
	bool bought = geModeNow == GE_FORM && geItem() == yew && net.varps[GE_AMOUNT_VARP] == 2 && net.varps[GE_PRICE_VARP] == 1;
	geTap("Confirm", 0);
	bool placed = buying >= 0 && net.offers[buying].state && !net.offers[buying].selling && net.offers[buying].item == yew && bagCount(995) == money - 2;
	geTapSlot(buying);
	geShot("view");
	bool viewed = geModeNow == GE_VIEW;
	geTap("Abort", 0);
	geShot("aborted");
	bool aborted = net.offers[buying].state == GE_FINISHED;
	geTap("Collect", 0);
	gameFrames(800);
	bool refunded = !net.offers[buying].state && bagCount(995) == money && geModeNow == GE_OVERVIEW;
	geTapSlot(slot);
	geTap("Abort", 0);
	geShot("stopped");
	geTap("Notes", 0);
	gameFrames(800);
	bool noted = !net.offers[slot].state && bagCount(LOGS + 1) == logs;
	testKeyboardText = "zzzz";
	geTap("Buy", 0);
	geShot("none");
	testKeyboardText = "a";
	geTap("Search", 0);
	geShot("many");
	bool limits = geModeNow == GE_RESULTS && findTooMany;
	geTap("Back", 0);
	bool back = geModeNow == GE_OVERVIEW;
	// One that somebody does sell at, for the progress and for collecting what was bought.
	testKeyboardText = "yew log";
	geTap("Buy", 0);
	gameFrames(800);
	tap(60, PAGE_TOP + 18);
	gameFrames(1800);
	geTap("+1", 0);
	testKeyboardText = "500";
	geTap("Other", 1);
	gameFrames(800);
	int filled = geOpen();
	geTap("Confirm", 0);
	for (int t = 0; t < 250 && filled >= 0 && net.offers[filled].state != GE_FINISHED; t++) gameFrames(100);
	geShot("filled");
	geTapSlot(filled);
	geShot("collect");
	geTap("Notes", 0);
	geTap("Collect", 0);
	gameFrames(800);
	bool got = filled >= 0 && !net.offers[filled].state && bagCount(yew + 1) == 2 && bagCount(995) < money;
	fprintf(testOut, "exchange filled slot=%d state=%d notes=%d coins=%d->%d got=%d\n", filled, filled >= 0 ? net.offers[filled].state : -1, bagCount(yew + 1), money, bagCount(995), got);
	back = back && got;
	tap(320 - CLOSE_W / 2, 9);
	gameFrames(1200);
	bool closed = pageKind == PAGE_NONE;
	fprintf(testOut, "exchange found=%d yew=%d bought=%d placed=%d viewed=%d aborted=%d refunded=%d noted=%d limits=%d back=%d closed=%d\n", found, yew, bought, placed, viewed, aborted, refunded, noted, limits, back, closed);
	return bag && form && plus && typed && sold && found && bought && placed && viewed && aborted && refunded && noted && limits && back && closed;
}

static bool screenBookTest(void) {
	net_command(&net, "empty");
	gameFrames(700);
	net_command(&net, "item 10999 1");
	gameFrames(1200);
	openTab(TAB_BAG);
	net_item_action(&net, 0, BAG_INTERFACE, 10999, 0);
	bool open = screenWait(26);
	screenReport("book", "book");
	long version = net.ifaceVersion;
	bool turned = open;
	tap(300, 130); // the page on the right first, and then the next two
	gameFrames(600);
	screenReport("book right", "book_right");
	if (screenNow.fit.page != 1) turned = false;
	tap(300, 130);
	gameFrames(1800);
	if (screenNow.fit.page != 0) turned = false;
	screenReport("book turned", "book2");
	bool changed = net.ifaceVersion != version, closed = screenTapClose();
	fprintf(testOut, "book open=%d turned=%d changed=%d closed=%d\n", open, turned, changed, closed);
	return open && turned && changed && closed;
}

// A brand-new player has to finish the character screen before anything else.
static bool screenDesignTest(void) {
	bool open = screenWait(771);
	screenReport("design", "design");
	bool pressed = open, womanSeen = false;
	static const char* const WORDS[] = {"Select gender options", "Select female gender", "Select body options", "Select next torso", "Select head options", "Select next hair style", "Select skin colour", "Select body options", "Select next torso", "Select gender options", "Select male gender", "Select head options"};
	for (int i = 0; i < 12 && open; i++) {
		if (i == 9) womanSeen = net.looks[NET_SELF_ID].female;
		if (!screenTap(WORDS[i])) pressed = false;
		gameFrames(1500);
		char shot[16];
		snprintf(shot, sizeof(shot), "design%d", i);
		screenReport(WORDS[i], shot);
	}
	fprintf(testOut, "design pressed=%d female=%d stopped=%d\n", pressed, womanSeen, screenViews[0].stopped);
	return open && pressed && womanSeen && !net.looks[NET_SELF_ID].female && !screenViews[0].stopped;
}

// The same with the panel on the top screen, where the cursor does everything.
static bool screenTopTest(void) {
	pressAndHold(KEY_SELECT, 0, 0);
	net_command(&net, "iface 667");
	bool open = screenWait(667) && gameOnBottom;
	gameFrames(1000);
	screenReport("top", "top");
	screenWhole = false; // all of it fits otherwise
	circlePosition right = {156, 0};
	cursorX = 390;
	cursorY = 120;
	int before = screenViews[0].panX;
	for (int i = 0; i < 30; i++) {
		handleInput(0, 0, NO_TOUCH, right);
		frameTick(16.7, testScene);
	}
	bool moved = screenViews[0].panX > before;
	screenReport("top moved", "top_moved");
	cursorX = 30;
	cursorY = 10;
	pressAndHold(KEY_A, 0, 0);
	screenReport("top items", "top_items");
	bool side = screenNow.id == 670;
	cursorX = 400 - SCREENS_BUTTON_W / 2;
	pressAndHold(KEY_A, 0, 0);
	gameFrames(2000);
	bool closed = !screenActive();
	pressAndHold(KEY_SELECT, 0, 0);
	fprintf(testOut, "top open=%d moved=%d side=%d closed=%d\n", open, moved, side, closed);
	return open && moved && side && closed;
}

// Opens many in turn, watching what each takes and whether memory comes back.
static bool screenTourTest(void) {
	static const int IDS[] = {13, 667, 220, 392, 153, 205, 575, 632, 13, 667, 220, 392, 153, 205, 575, 632}; // none with a page of its own
	unsigned long first = 0, last = 0;
	int seen = 0, stopped = 0, count = (int)(sizeof(IDS) / sizeof(IDS[0]));
	for (int i = 0; i < count; i++) {
		char command[24], shot[16];
		snprintf(command, sizeof(command), "iface %d", IDS[i]);
		snprintf(shot, sizeof(shot), "tour_%d", IDS[i]);
		u32 start = (u32)nowMs(), worst = 0;
		net_command(&net, command);
		for (int t = 0; t < 150 && (!screenActive() || screenNow.id != IDS[i] || screenDirty || screenModelsLeft || screenNow.later); t++) {
			for (int k = 0; k < 2; k++) {
				u32 from = (u32)nowMs();
				gameFrames(1);
				u32 took = (u32)nowMs() - from;
				if (took > worst) worst = took;
			}
		}
		fprintf(testOut, " tour %d ready_ms=%lu worst_frame_ms=%lu ", IDS[i], (unsigned long)((u32)nowMs() - start), (unsigned long)worst);
		if (screenActive() && screenNow.id == IDS[i]) seen++;
		if (screenViews[0].stopped) stopped++;
		screenReport("tour", i < 11 ? shot : NULL);
		screenTapClose();
		gameFrames(500);
		if (i == 4) first = mallinfo().uordblks >> 10;
		last = mallinfo().uordblks >> 10;
	}
	fprintf(testOut, "tour seen=%d of %d stopped=%d closed_heap_kb %lu->%lu\n", seen, count, stopped, first, last);
	return seen == count && stopped == 0;
}

// Watches one attack: what shows on the player, what flies, and what shows on whoever it hits.
static int effectFoe = -1;

static const NetNpc* effectFoeNow(void) {
	for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].index == effectFoe) return &net.npcs[i];
	return NULL;
}

static bool watchAttack(const char* name, int ms, bool wantEnd) {
	char path[96];
	int self = -1, flown = -1, end = -1, late = 0, frames = 0, selfShots = 0, flyShots = 0, endShots = 0;
	float first = -1, last = -1, lowest = 1e9f, highest = -1e9f;
	long missed = effectsMissed;
	u32 start = (u32)nowMs();
	while ((u32)nowMs() - start < (u32)ms) {
		gameFrames(1);
		bool flying = false;
		const NetNpc* foe = effectFoeNow();
		if (net.self.effectId != -1 && net.self.effectPoseKey) {
			self = net.self.effectId;
			if (net.self.effectFrame >= 4 && selfShots == 0) {
				snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_fx_%s_self.bmp", name);
				capture(gameScreen(), path);
				selfShots++;
			}
		}
		for (int i = 0; i < EFFECTS_SHOWN; i++) {
			const ShownEffect* e = &effects[i];
			if (!e->used || !e->from.projectile || e->from.target != effectFoe + 1) continue;
			flying = true;
			if (e->age < e->from.delay) continue;
			if (!e->ready) {
				late++;
				continue;
			}
			frames++;
			flown = e->from.id;
			if (foe) {
				float dx = foe->viewX + (net.zoneX - 6) * 8 - e->x, dy = foe->viewY + (net.zoneY - 6) * 8 - e->y;
				last = sqrtf(dx * dx + dy * dy);
				if (first < 0) first = last;
			}
			if (e->height < lowest) lowest = e->height;
			if (e->height > highest) highest = e->height;
			if (flyShots == 0 && e->age > (e->from.delay + e->from.end) / 2) {
				snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_fx_%s_fly.bmp", name);
				capture(gameScreen(), path);
				flyShots++;
			}
		}
		if (foe && foe->effectId != -1 && foe->effectPoseKey) {
			end = foe->effectId;
			if (foe->effectFrame >= 3 && endShots == 0) {
				snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_fx_%s_end.bmp", name);
				capture(gameScreen(), path);
				endShots++;
			}
		}
		if (flown != -1 && !flying && (end != -1 || !wantEnd) && (u32)nowMs() - start > 4000) break;
	}
	bool ok = self != -1 && flown != -1 && first > 0.5f && last >= 0 && last < 0.6f && (end != -1 || !wantEnd);
	fprintf(testOut, "effects %s self=%d flown=%d end=%d fly_frames=%d late_frames=%d distance %.2f->%.2f height %.0f..%.0f missed=%ld ok=%d\n",
		name, self, flown, end, frames, late, first, last, lowest, highest, effectsMissed - missed, ok);
	return ok;
}

static bool pickEffectFoe(int* option) {
	effectFoe = -1;
	float best = 99;
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcShown(net.npcs[i].type);
		float dx = net.npcs[i].x - net.localX, dy = net.npcs[i].y - net.localY, distance = sqrtf(dx * dx + dy * dy);
		for (int op = 0; d && op < 5; op++) {
			if (!d->ops[op] || strcmp(d->ops[op], "Attack") != 0 || distance < 2.5f || distance > best) continue;
			best = distance;
			effectFoe = net.npcs[i].index;
			*option = op;
		}
	}
	return effectFoe != -1;
}

static bool effectsFocusTest(void) {
	static const char* const SETUP[] = {"setlevel magic 99", "setlevel ranged 50", "item 556 200", "item 558 200", "item 554 200", "item 560 50", "item 565 50", "item 841 1", "item 882 50"};
	for (size_t i = 0; i < sizeof(SETUP) / sizeof(SETUP[0]); i++) {
		net_command(&net, SETUP[i]);
		gameFrames(700);
		dismissPopups();
	}
	net_command(&net, "tele 3235 3219 0");
	gameFrames(9000);
	zoom = 8.0f;
	pitch = 0.6f;

	// One on a tile, then one on the player.
	long shown = effectsShown, missed = effectsMissed, started = effectsStarted;
	net_command(&net, "lgfx 111 3236 3221 0 0 0");
	const ShownEffect* tile = NULL;
	for (int t = 0; t < 200 && !tile; t++) {
		gameFrames(10);
		for (int i = 0; i < EFFECTS_SHOWN; i++) if (effects[i].used && effects[i].ready && effects[i].frame >= 5) tile = &effects[i];
	}
	if (tile) fprintf(testOut, "effects tile at=%.1f,%.1f height=%.0f frame=%d\n", tile->x, tile->y, tile->height, tile->frame);
	capture(gameScreen(), AUTOTEST_DIR "autotest_fx_tile.bmp");
	bool onTile = tile && tile->x == 3236.5f && tile->y == 3221.5f && effectsStarted == started + 1;
	gameFrames(3000);
	net_command(&net, "gfx 111 96");
	gameFrames(500);
	for (int t = 0; t < 200 && !(net.self.effectId == 111 && net.self.effectFrame >= 5); t++) gameFrames(10);
	bool gfx = net.self.effectId == 111;
	capture(gameScreen(), AUTOTEST_DIR "autotest_fx_gfx.bmp");
	gameFrames(4000);
	bool gone = net.self.effectId == -1;
	fprintf(testOut, "effects gfx shown=%d gone=%d finished=%ld missed=%ld\n", gfx, gone, effectsShown - shown, effectsMissed - missed);

	// Bigger ones, for looking at: a level up, a teleport, and ice.
	static const int LOOKS[] = {199, 308, 369, 367};
	int looks = 0;
	for (int i = 0; i < 4; i++) {
		char text[80];
		snprintf(text, sizeof(text), "gfx %d", LOOKS[i]);
		net_command(&net, text);
		bool known;
		const SeqDef* s = NULL;
		for (int t = 0; t < 300; t++) {
			gameFrames(10);
			if (net.self.effectId == LOOKS[i] && !s) s = effectSeq(effectHere(LOOKS[i], &known));
			if (s && (net.self.effectId != LOOKS[i] || net.self.effectFrame >= s->frameCount / 2)) break;
		}
		if (net.self.effectId == LOOKS[i]) looks++;
		snprintf(text, sizeof(text), AUTOTEST_DIR "autotest_fx_look%d.bmp", i);
		capture(gameScreen(), text);
		gameFrames(2500);
	}
	fprintf(testOut, "effects looks=%d\n", looks);

	int option = 0;
	openTab(TAB_MAGIC);
	for (int t = 0; t < 40 && gridCount == 0; t++) gameFrames(100);
	int fire = -1, wave = -1;
	for (int i = 0; i < gridCount; i++) {
		if (strcmp(gridCells[i].name, "Fire Strike") == 0) fire = magicScript.iface << 16 | gridCells[i].component;
		if (strcmp(gridCells[i].name, "Fire Wave") == 0) wave = magicScript.iface << 16 | gridCells[i].component;
	}
	bool spell = false, big = false, bow = false;
	for (int t = 0; t < 3 && !spell && fire != -1; t++) {
		if (!pickEffectFoe(&option)) break;
		net_spell_on_npc(&net, fire, effectFoe);
		spell = watchAttack("fire", 9000, true);
	}
	gameFrames(2000);
	for (int t = 0; t < 3 && !big && wave != -1; t++) {
		if (!pickEffectFoe(&option)) break;
		net_spell_on_npc(&net, wave, effectFoe);
		big = watchAttack("wave", 9000, true);
	}
	gameFrames(2000);
	const int BOW = 841, ARROWS = 882;
	int slot = findInBag(ARROWS);
	if (slot >= 0) net_item_action(&net, 1, BAG_INTERFACE, ARROWS, slot);
	gameFrames(1200);
	slot = findInBag(BOW);
	if (slot >= 0) net_item_action(&net, 1, BAG_INTERFACE, BOW, slot);
	gameFrames(1200);
	for (int t = 0; t < 3 && !bow; t++) {
		if (!pickEffectFoe(&option)) break;
		net_npc_action(&net, option, effectFoe);
		bow = watchAttack("arrow", 9000, false);
	}
	fprintf(testOut, "effects total started=%ld people=%ld shown=%ld missed=%ld last_missed=%d draws=%d seen=%ld lost=%ld npc_errors=%ld player_errors=%ld message=%.50s\n",
		effectsStarted, effectsOnPeople, effectsShown, effectsMissed, effectLastMissed, effectDraws, net.effectsSeen, net.effectsLost, net.npcErrors, net.playerErrors, net.lastMessage);
	return looks == 4 && onTile && gfx && gone && spell && big && bow && net.npcErrors == 0 && net.playerErrors == 0;
}

// Runs only what a change could affect, instead of the whole test.
#include "over_test.inc"
#include "page_test.inc"
#include "sound_test.inc"
#include "parity_test.inc"
#include "five_test.inc"
#include "crowd_test.inc"
#include "ahead_test.inc"
#include "anim_test.inc"
#include "move_test.inc"
#include "ten_test.inc"
#include "gaps_test.inc"
#include "floor_test.inc"
#include "texture_test.inc"
#include "shadow_test.inc"
#include "typing_test.inc"
#include "box_test.inc"
#include "plugin_test.inc"
#include "prospect_test.inc"
#include "style_test.inc"
#include "rules_test.inc"
#include "look_test.inc"
#include "light_test.inc"
#include "lamp_test.inc"
#include "hover_test.inc"
#include "acts_test.inc"
#include "bars_test.inc"
#include "shift_test.inc"
#include "feedback_test.inc"
#include "ground_test.inc"
#include "watch_test.inc"

static bool updateLogGood = false; // looked at before every test, so that "log" has nothing more to do

static void runFocusTest(void) {
	bool ok = strcmp(testFocus, "log") == 0 && updateLogGood;
	static const char* const WINDOWS[] = {"parity", "soundopts", "equip", "top", "tour"};
	for (int i = 0; i < 5; i++) if (strcmp(testFocus, WINDOWS[i]) == 0) settingsAsWindows = true;
	if (strcmp(testFocus, "overlays") == 0) ok = overlaysTest();
	if (strcmp(testFocus, "watch") == 0) ok = watchFocusTest();
	if (strcmp(testFocus, "roam") == 0) ok = roamFocusTest();
	if (strcmp(testFocus, "sound") == 0) ok = soundTest();
	if (strcmp(testFocus, "parity") == 0) ok = parityTest();
	if (strcmp(testFocus, "five") == 0) ok = fiveTest();
	if (strcmp(testFocus, "crowd") == 0) ok = crowdTest();
	if (strcmp(testFocus, "move") == 0) ok = moveTest();
	if (strcmp(testFocus, "ten") == 0) ok = tenTest();
	if (strcmp(testFocus, "gaps") == 0) ok = gapsTest();
	if (strcmp(testFocus, "texture") == 0) ok = textureTest();
	else if (strcmp(testFocus, "floor") == 0) ok = floorTest();
	else if (strcmp(testFocus, "pen") == 0) ok = penTest();
	else if (strcmp(testFocus, "slabs") == 0) ok = slabTest();
	if (strcmp(testFocus, "drill") == 0) ok = drillTest();
	if (strcmp(testFocus, "circles") == 0) ok = circlesTest();
	if (strcmp(testFocus, "shadow") == 0 || strcmp(testFocus, "walls") == 0) ok = shadowTest();
	if (strcmp(testFocus, "fps") == 0) ok = fpsTest();
	if (strcmp(testFocus, "speed") == 0) ok = speedTest();
	if (strcmp(testFocus, "dragview") == 0) ok = turnTest();
	if (strcmp(testFocus, "pad") == 0) ok = padTest();
	if (strcmp(testFocus, "box") == 0) ok = boxTest();
	if (strcmp(testFocus, "paws") == 0) ok = pawsTest();
	if (strcmp(testFocus, "cancel") == 0) ok = cancelTest();
	if (strcmp(testFocus, "tips") == 0) ok = tipsTest();
	if (strcmp(testFocus, "skilltip") == 0) ok = skillTipTest();
	if (strcmp(testFocus, "acts") == 0) ok = actsTest();
	if (strcmp(testFocus, "bars") == 0) ok = barsTest();
	if (strcmp(testFocus, "shift") == 0) ok = shiftTest();
	if (strcmp(testFocus, "mine") == 0) ok = mineTest();
	if (strcmp(testFocus, "magic") == 0) ok = magicTabTest();
	if (strcmp(testFocus, "bind") == 0) ok = bindTest();
	if (strcmp(testFocus, "feedback") == 0) ok = feedbackTest();
	if (strcmp(testFocus, "ground") == 0) ok = groundFocusTest();
	if (strcmp(testFocus, "feedbacklive") == 0) ok = feedbackLiveTest();
	if (strncmp(testFocus, "plug-", 5) == 0) ok = pluginTest(testFocus + 5);
	if (strcmp(testFocus, "prospect") == 0) ok = prospectTest();
	if (strcmp(testFocus, "style") == 0) ok = styleTest();
	if (strcmp(testFocus, "rules") == 0) ok = rulesTest();
	if (strcmp(testFocus, "look") == 0) ok = lookTest();
	if (strcmp(testFocus, "guidetalk") == 0) ok = guideTalkTest();
	if (strcmp(testFocus, "typing") == 0) ok = typingTest(false);
	if (strcmp(testFocus, "typingalone") == 0) ok = typingTest(true);
	if (strcmp(testFocus, "title") == 0) ok = titleTest(testScene);
	if (strcmp(testFocus, "talk") == 0) ok = talkTest();
	if (strcmp(testFocus, "talkpal") == 0) ok = talkPalTest();
	if (strcmp(testFocus, "states") == 0) ok = statesTest();
	if (strcmp(testFocus, "wild") == 0) ok = wildTest();
	if (strcmp(testFocus, "quit") == 0) ok = quitTest();
	if (strcmp(testFocus, "tutorial") == 0) ok = tutorialTabsTest();
	if (strcmp(testFocus, "idle") == 0) ok = idleTest();
	if (strcmp(testFocus, "blend") == 0) ok = blendTest();
	if (strcmp(testFocus, "ambient") == 0) ok = ambientTest();
	if (strcmp(testFocus, "actions") == 0) ok = actionSoundsTest();
	if (strcmp(testFocus, "soundmem") == 0) ok = soundMemoryTest();
	if (strcmp(testFocus, "soundopts") == 0) ok = soundOptionsTest();
	if (strcmp(testFocus, "fades") == 0) ok = fadesTest();
	if (strcmp(testFocus, "over2") == 0) {
		bool multi = multiTest(), map = mapStateTest(), hints = hintsTest();
		ok = multi && map && hints;
	}
	if (strcmp(testFocus, "cutcam") == 0) ok = cameraTest();
	if (strcmp(testFocus, "reboot") == 0) ok = rebootTest();
	if (strcmp(testFocus, "mapicons") == 0) ok = mapIconsTest();
	if (strcmp(testFocus, "mapdots") == 0) ok = mapDotsTest();
	if (strcmp(testFocus, "mapteam") == 0) ok = mapTeamTest();
	if (strcmp(testFocus, "worldmap") == 0) ok = worldMapTest();
	if (strcmp(testFocus, "quick") == 0) ok = quickTest();
	if (strcmp(testFocus, "clan") == 0) ok = clanTest();
	if (strcmp(testFocus, "clanpal") == 0) ok = clanPalTest();
	if (strcmp(testFocus, "market") == 0) ok = marketTest();
	if (strcmp(testFocus, "collect") == 0) ok = collectTest();
	if (strcmp(testFocus, "sawbolt") == 0) ok = sawBoltTest();
	if (strcmp(testFocus, "chat") == 0) ok = chatFocusTest();
	if (strcmp(testFocus, "overlay") == 0) ok = overlayFocusTest();
	if (strcmp(testFocus, "login") == 0) ok = loginFocusTest(testScene);
	if (strcmp(testFocus, "recheck") == 0) {
		net_command(&net, "tele 3222 3218 0");
		gameFrames(9000);
		pressAndHold(KEY_SELECT, 0, 0);
		bool doors = doorTest(320);
		pressAndHold(KEY_SELECT, 0, 0);
		bool magic = magicTabTest();
		fprintf(testOut, "recheck doors=%d magic=%d\n", doors, magic);
		ok = doors && magic;
	}
	if (strcmp(testFocus, "steps") == 0) { // the parts of the full test that depend on who is standing where
		net_command(&net, "tele 3222 3218 0");
		gameFrames(9000);
		pressAndHold(KEY_SELECT, 0, 0);
		bool npcs = npcTest(320), ground = groundTest(320);
		net_command(&net, "tele 3222 3218 0");
		gameFrames(3000);
		bool doors = doorTest(320);
		pressAndHold(KEY_SELECT, 0, 0);
		fprintf(testOut, "steps npcs=%d ground=%d doors=%d\n", npcs, ground, doors);
		ok = npcs && ground && doors;
	}
	if (strcmp(testFocus, "pools") == 0) {
		// Forces the pose and model pools to reset many times in a busy place, and watches for damage.
		net_command(&net, "tele 3222 3218 0");
		gameFrames(9000);
		long resets = npcPoolResets, lost = npcPoseLost;
		pressAndHold(KEY_SELECT, 0, 0);
		for (int i = 0; i < 40; i++) {
			if (i % 4 == 0) npcModelResetWanted = true;
			else npcPoseResetWanted = true;
			gameFrames(250);
		}
		capture(gameScreen(), AUTOTEST_DIR "autotest_pools.bmp");
		integrityFullCheck("test");
		fprintf(testOut, "pools pose_lost=%ld resets=%ld poses=%ld models=%ld drawn=%d guards=%ld list=%ld corrupt=%ld linear_kb=%lu\n", npcPoseLost - lost, npcPoolResets - resets, npcPosesBuilt, npcModelsBuilt, npcsDrawn, guardDamage, listDamage, meshCorrupt, (unsigned long)(linearSpaceFree() >> 10));
		pressAndHold(KEY_SELECT, 0, 0);
		ok = npcPoseLost == lost && npcPoolResets - resets >= 30 && npcsDrawn > 0 && guardDamage == 0 && listDamage == 0;
	}
	if (strcmp(testFocus, "guide") == 0) ok = guideFocusTest();
	if (strcmp(testFocus, "heads") == 0) ok = headsFocusTest();
	if (strcmp(testFocus, "summon") == 0) ok = summonFocusTest();
	if (strcmp(testFocus, "burden") == 0) ok = burdenFocusTest();
	if (strcmp(testFocus, "infuse") == 0) ok = infuseFocusTest();
	if (strcmp(testFocus, "quiz") == 0) ok = quizFocusTest();
	if (strcmp(testFocus, "pillory") == 0) ok = pilloryFocusTest();
	if (strcmp(testFocus, "swap") == 0) ok = swapFocusTest();
	if (strcmp(testFocus, "arrivals") == 0) ok = arrivalsFocusTest();
	if (strcmp(testFocus, "ahead") == 0) ok = aheadFocusTest();
	if (strcmp(testFocus, "anims") == 0) ok = animsFocusTest();
	if (strcmp(testFocus, "cross") == 0) ok = crossFocusTest();
	if (strcmp(testFocus, "private") == 0) ok = privateFocusTest();
	if (strcmp(testFocus, "keys") == 0) ok = keysFocusTest();
	if (strcmp(testFocus, "make") == 0) ok = makeFocusTest();
	if (strcmp(testFocus, "randoms") == 0) ok = randomsFocusTest();
	if (strcmp(testFocus, "smith") == 0) ok = screenSmithTest();
	if (strcmp(testFocus, "equip") == 0) ok = screenEquipTest();
	if (strcmp(testFocus, "exchange") == 0) ok = screenExchangeTest();
	if (strcmp(testFocus, "craftgold") == 0) ok = craftGoldTest();
	if (strcmp(testFocus, "craftsoft") == 0) ok = craftSoftTest();
	if (strcmp(testFocus, "read") == 0) ok = readFocusTest();
	if (strcmp(testFocus, "rare") == 0) ok = rareFocusTest();
	if (strcmp(testFocus, "light") == 0) ok = lightFocusTest();
	if (strcmp(testFocus, "lamps") == 0) ok = lampsFocusTest();
	if (strcmp(testFocus, "sea") == 0) ok = seaFocusTest();
	if (strcmp(testFocus, "hover") == 0) ok = hoverFocusTest();
	if (strcmp(testFocus, "native") == 0) ok = nativeFocusTest();
	if (strcmp(testFocus, "rows") == 0) ok = rowsFocusTest();
	if (strcmp(testFocus, "book") == 0) ok = screenBookTest();
	if (strcmp(testFocus, "design") == 0) ok = screenDesignTest();
	if (strcmp(testFocus, "top") == 0) ok = screenTopTest();
	if (strcmp(testFocus, "tour") == 0) ok = screenTourTest();
	if (strcmp(testFocus, "trade") == 0) ok = tradeFocusTest();
	if (strcmp(testFocus, "banktabs") == 0) ok = bankTabsFocusTest();
	if (strcmp(testFocus, "diary") == 0) ok = diaryFocusTest();
	if (strcmp(testFocus, "duel") == 0) ok = duelFocusTest();
	if (strcmp(testFocus, "duelfight") == 0) ok = duelFightFocusTest();
	if (strcmp(testFocus, "status") == 0) ok = statusFocusTest();
	if (strcmp(testFocus, "roofs") == 0) ok = roofsFocusTest();
	if (strcmp(testFocus, "moving") == 0) ok = movingFocusTest();
	if (strcmp(testFocus, "autocast") == 0) ok = autocastFocusTest();
	if (strcmp(testFocus, "reconnect") == 0) ok = reconnectFocusTest();
	if (strcmp(testFocus, "effects") == 0) ok = effectsFocusTest();
	if (strcmp(testFocus, "hits") == 0) ok = hitsFocusTest();
	if (strcmp(testFocus, "shop") == 0) ok = shopFocusTest();
	if (strcmp(testFocus, "store") == 0) {
		bool bank = bankFocusTest();
		bool shop = shopFocusTest();
		fprintf(testOut, "store bank=%d shop=%d\n", bank, shop);
		ok = bank && shop;
	}
	if (audioReady) soundReport("last");
	fprintf(testOut, "summary focus=%s ok=%d\n", testFocus, ok);
	fprintf(testOut, "DONE %s connected=%d\n", ok ? "INPUT PASS" : "INPUT FAIL", net.connected);
	fclose(testOut);
}

// Each of these checks one press does one thing, and that the server's answer shows up.
static bool combatTabTest(void) {
	openTab(TAB_COMBAT);
	gameFrames(1000);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_combat.bmp");
	int style = -1, retaliate = -1, lit = 0;
	for (int i = 0; i < combatButtonCount; i++) {
		const CombatButton* b = &combatButtons[i];
		bool on = combatLit(&combatIface.components[b->component]);
		fprintf(testOut, "  combat button %d '%s' lit=%d varp=%d value=%d\n", b->component, b->label, on, combatIface.components[b->component].testVarp, combatIface.components[b->component].testValue);
		if (b->retaliate) retaliate = i;
		else if (!b->special) {
			if (on) lit++;
			else if (style < 0) style = i;
		}
	}
	if (style < 0 || retaliate < 0) return false;
	long sent = net.buttonsSent;
	int x, y, w, before = net.varps[43], off = net.varps[VARP_RETALIATE_OFF];
	combatPlace(style, 320, &x, &y, &w);
	tap(x + w / 2, y + 10);
	gameFrames(1500);
	bool styled = net.varps[43] != before && combatLit(&combatIface.components[combatButtons[style].component]);
	combatPlace(retaliate, 320, &x, &y, &w);
	tap(x + w / 2, y + 10);
	gameFrames(1500);
	bool toggled = net.varps[VARP_RETALIATE_OFF] != off;
	tap(x + w / 2, y + 10);
	gameFrames(1500);
	bool back = net.varps[VARP_RETALIATE_OFF] == off;
	fprintf(testOut, "combat buttons=%d lit=%d style_changed=%d retaliate=%d back=%d sent=%ld\n", combatButtonCount, lit, styled, toggled, back, net.buttonsSent - sent);
	return lit == 1 && styled && toggled && back && net.buttonsSent == sent + 3;
}

static bool prayerTabTest(void) {
	net_command(&net, "setlevel prayer 99");
	gameFrames(2500);
	dismissPopups();
	openTab(TAB_PRAYER);
	gameFrames(1500);
	panelDirty = true;
	gameFrames(200);
	int first = -1;
	for (int i = 0; i < gridCount; i++) if (strcmp(gridCells[i].name, "Thick Skin") == 0) first = i;
	fprintf(testOut, "prayer cells=%d note='%s' thick_skin=%d result=%d ms=%d\n", gridCount, gridNote, first, prayerScript.result, prayerScript.ms);
	if (gridCount != 27 || first < 0 || prayerScript.result != 0) return false;
	long sent = net.buttonsSent;
	int x, y;
	gridPlace(first, 320, &x, &y);
	tap(x + 15, y + 15);
	for (int t = 0; t < 30 && !gridCells[first].lit; t++) gameFrames(100);
	bool on = gridCells[first].lit;
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_prayer.bmp");
	tap(x + 15, y + 15);
	for (int t = 0; t < 30 && gridCells[first].lit; t++) gameFrames(100);
	bool off = !gridCells[first].lit;
	fprintf(testOut, "prayer on=%d off=%d sent=%ld\n", on, off, net.buttonsSent - sent);
	return on && off && net.buttonsSent == sent + 2;
}

static bool emoteTabTest(void) {
	openTab(TAB_EMOTES);
	gameFrames(1500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_emotes.bmp");
	fprintf(testOut, "emotes cells=%d columns=%d height=%d result=%d first='%s'\n", gridCount, gridColumns, gridTotal, emoteScript.result, gridCount ? gridCells[0].name : "");
	if (gridCount < 20 || emoteScript.result != 0) return false;
	long sent = net.buttonsSent;
	long seqs = net.playerSeqUpdates;
	int x, y;
	gridPlace(0, 320, &x, &y);
	tap(x + 20, y + 20);
	gameFrames(1500);
	fprintf(testOut, "emote sent=%ld note='%s' seq_updates=%ld\n", net.buttonsSent - sent, gridNote, net.playerSeqUpdates - seqs);
	return net.buttonsSent == sent + 1;
}

static bool musicTabTest(void) {
	openTab(TAB_MUSIC);
	for (int t = 0; t < 60 && musicRowCount == 0; t++) gameFrames(100);
	gameFrames(500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_music.bmp");
	int green = 0, pick = -1;
	for (int i = 0; i < musicRowCount; i++) {
		if (musicRows[i].colour == 0x00ff00 || musicRows[i].colour == 0x00dd00) {
			green++;
			if (pick < 0) pick = i;
		}
	}
	fprintf(testOut, "music rows=%d unlocked=%d now='%s' result=%d ms=%d\n", musicRowCount, green, musicNow, musicScript.result, musicScript.ms);
	if (musicRowCount < 400 || musicScript.result != 0) return false;
	long sent = net.buttonsSent;
	if (pick < 0) pick = 0;
	musicScroll = pick * QUEST_ROW_H;
	panelDirty = true;
	gameFrames(300);
	tap(100, MUSIC_LIST_TOP + 5);
	gameFrames(1500);
	fprintf(testOut, "music pressed='%s' sent=%ld now='%s'\n", musicRows[pick].text, net.buttonsSent - sent, musicNow);
	return net.buttonsSent == sent + 1;
}

static bool tabsTest(bool* combat, bool* prayer, bool* emotes, bool* music, bool* magic, bool* options, bool* friends) {
	pressAndHold(KEY_SELECT, 0, 0);
	*combat = combatTabTest();
	*combat = specialTest() && *combat;
	*prayer = prayerTabTest();
	*emotes = emoteTabTest();
	// Prayer and Emotes share a grid, so going back must not leave the wrong icons.
	openTab(TAB_PRAYER);
	gameFrames(500);
	bool prayerBack = gridCount == 27 && strstr(gridNote, "Prayer") != NULL;
	openTab(TAB_EMOTES);
	gameFrames(500);
	bool emotesBack = gridCount > 27 && !strstr(gridNote, "Prayer");
	fprintf(testOut, "grid_shared prayer_back=%d emotes_back=%d\n", prayerBack, emotesBack);
	*emotes = *emotes && prayerBack && emotesBack;
	*music = musicTabTest();
	*magic = magicTabTest();
	*options = optionsTabTest();
	*friends = socialListTest(TAB_FRIENDS, "exp23");
	*friends = socialListTest(TAB_IGNORE, "exp22") && *friends;
	pressAndHold(KEY_SELECT, 0, 0);
	return *combat && *prayer && *emotes && *music && *magic && *options && *friends;
}

// Reads the list the scripts built, scrolls it, and opens one journal with one press.
static bool questTest(void) {
	pressAndHold(KEY_SELECT, 0, 0);
	openTab(TAB_QUESTS);
	gameFrames(2500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_quests.bmp");
	int set = 0, red = 0, yellow = 0, green = 0, pressable = 0, cook = -1, header = -1;
	for (int i = 0; i < NET_MAX_VARPS; i++) if (net.varps[i]) set++;
	for (int i = 0; i < questRowCount; i++) {
		const QuestRow* r = &questRows[i];
		if (r->colour == 0xff0000) red++;
		if (r->colour == 0xffff00) yellow++;
		if (r->colour == 0x00ff00) green++;
		if (r->pressable) pressable++;
		if (strcmp(r->text, "Cook's Assistant") == 0) cook = i;
		if (strcmp(r->text, "Free Quests") == 0) header = i;
	}
	fprintf(testOut, "quests open=%d rows=%d pressable=%d red=%d yellow=%d green=%d height=%d title='%s' varps_set=%d script_ms=%d result=%d\n", questAvailable, questRowCount, pressable, red, yellow, green, questTotal, questTitle, set, questScript.ms, questScript.result);
	bool listed = questAvailable && questRowCount > 100 && pressable > 100 && questScript.result == 0 && cook >= 0 && header >= 0;
	if (!listed) {
		pressAndHold(KEY_SELECT, 0, 0);
		return false;
	}

	// Scrolling by arrow and by stylus sends nothing, and a heading does nothing when pressed.
	long buttons = net.buttonsSent;
	tap(320 - 10, CONTENT_BOTTOM - 8);
	int arrow = questScroll;
	dragStylus(100, 170, 100, 90, 0);
	gameFrames(100);
	int dragged = questScroll;
	questScroll = questRows[header].y;
	panelDirty = true;
	gameFrames(200);
	tap(100, QUEST_LIST_TOP + 5);
	gameFrames(800);
	bool quiet = arrow == SCROLL_STEP && dragged > arrow && net.buttonsSent == buttons && !journalActive();
	fprintf(testOut, "quests arrow=%d drag=%d sent=%ld\n", arrow, dragged, net.buttonsSent - buttons);

	questScroll = questRows[cook].y;
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_quests_scrolled.bmp");
	tap(100, QUEST_LIST_TOP + 5);
	for (int t = 0; t < 40 && !journalActive(); t++) gameFrames(100);
	gameFrames(500);
	bool onePress = net.buttonsSent == buttons + 1;
	bool opened = journalActive() && strstr(journalTitle, "Cook") != NULL && journalRowCount > 0;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_journal.bmp");
	fprintf(testOut, "journal opened=%d one_press=%d title='%s' rows=%d first='%s'\n", opened, onePress, journalTitle, journalRowCount, journalRowCount ? journalRows[0].text : "");

	tap(320 - 20, 10);
	for (int t = 0; t < 30 && journalActive(); t++) gameFrames(100);
	bool closed = !journalActive();
	fprintf(testOut, "journal closed=%d\n", closed);
	pressAndHold(KEY_SELECT, 0, 0);
	return listed && quiet && opened && onePress && closed;
}

// Checks the numbers against the rules the server uses, then earns experience and watches it arrive.
static bool statsTest(void) {
	pressAndHold(KEY_SELECT, 0, 0);
	openTab(TAB_STATS);
	gameFrames(500);
	panelDirty = true;
	gameFrames(200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_stats.bmp");
	int known = 0, total = totalLevel();
	for (int i = 0; i < SKILL_COUNT; i++) {
		int skill = SKILL_PLACES[i].skill;
		if (net.skillLevel[skill] > 0) known++;
		if (i < 6) fprintf(testOut, "  skill %s level=%d base=%d xp=%d\n", SKILL_PLACES[i].name, net.skillLevel[skill], baseLevel(skill), net.skillXp[skill]);
	}
	// Level 2 needs 83 experience and 99 needs 13,034,431, which are well known.
	bool table = skillXpTable[0] == 83 && skillXpTable[97] == 13034431;
	fprintf(testOut, "stats known=%d total=%d table=%d level2=%d level99=%d combat_shown=%d\n", known, total, table, skillXpTable[0], skillXpTable[97], net.looks[NET_SELF_ID].combat);

	// Pressing a skill opens its guide, which has its own test.
	bool chosen = true, cleared = true;

	// Levels must follow the server: a changed level arrives by itself.
	int before = net.skillXp[8];
	long version = net.statVersion;
	net_command(&net, "setlevel woodcutting 20");
	gameFrames(2500);
	int after = net.skillXp[8];
	bool followed = net.statVersion > version && baseLevel(8) == 20 && net.skillLevel[8] == 20;
	fprintf(testOut, "stats_live chosen=%d cleared=%d xp_before=%d xp_after=%d base=%d level=%d followed=%d\n", chosen, cleared, before, after, baseLevel(8), net.skillLevel[8], followed);
	fflush(testOut);
	panelTab = TAB_MAP;
	panelDirty = true;
	pressAndHold(KEY_SELECT, 0, 0);
	return known == SKILL_COUNT && table && chosen && cleared && followed;
}

static void runOnlineTest(bool* sceneReady) {
	testScene = sceneReady;
	testOut = fopen(AUTOTEST_DIR "autotest_result.txt", "w");
	if (!testOut) return;
	long filesFrom = nowMs();
	bool reached = filesUpdate();
	fprintf(testOut, "files reached=%d replaced=%d restart=%d ms=%ld draw_ms=%ld\n", reached, filesReplaced, filesNeedRestart, nowMs() - filesFrom, filesDrawMs);
	if (!goOnline()) {
		fprintf(testOut, "FAILED %s\n", statusLine);
		fclose(testOut);
		return;
	}
	fprintf(testOut, "login self=%d rights=%d\n", net.selfId, net.rights);
	*sceneReady = loadFromServer();
	fprintf(testOut, "# %s\n", loadReport);
	fflush(testOut);

	// The client must wait on the welcome screen for a press.
	gameFrames(4000);
	bool waited = net.inLobby && actionsSent == 0;
	fprintf(testOut, "update_log shown=%d entries=%d end=%d ms=%ld draws=%d line=%s\n", updateLogShown, updateLogEntries, updateLogEnd, updateLogMs, welcomeDraws, welcomeLines[1]);
	if (net.inLobby) handleInput(KEY_SELECT, KEY_SELECT, NO_TOUCH, NO_PAD); // does nothing here
	waited &= updateLogShown && welcomeDraws <= 3 && updateLogEntries > 0 && !gameOnBottom;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_log_top.bmp");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_log_bottom.bmp");
	NetClient* c = &net;
	for (int i = 0; i < c->textCount; i++) if (c->texts[i].id == (378 << 16 | 116)) {
		static char kept[sizeof(c->texts[i].text)];
		memcpy(kept, c->texts[i].text, sizeof(kept));
		snprintf(c->texts[i].text, sizeof(kept), "You last logged in 20810 days ago from:"); // what a missing date gives
		welcomePressed = true;
		gameFrames(300);
		bool hidden = strcmp(welcomeLines[1], "Press Play to enter the game.") == 0 && !welcomeLines[2][0] && welcomeDraws == 2;
		fprintf(testOut, "welcome_no_date=%d\n", hidden);
		waited &= hidden;
		capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_log_pressed.bmp");
		memcpy(c->texts[i].text, kept, sizeof(kept));
		welcomePressed = false;
	}
	if (net.inLobby) {
		static const UpdateEntry LONG = {"Test: a long list of changes.", {
			"This one is only for the test. It has more to say than there is room for, so that there is something to scroll.",
			"The second part is here to take up some room, as the first did, and goes on over a few lines as they really do.",
			"The third part begins about where the box ends, and so it is cut off until somebody scrolls down to it.",
			"The fourth part cannot be seen at all at first.", "This is the last line."}, NULL};
		bool newest = updateAt == 0 && updateScroll == 0, scrolls, pages = true;
		handleInput(0, KEY_DDOWN, NO_TOUCH, NO_PAD);
		scrolls = (updateScroll > 0) == (updateLimit() > 0);
		updateScroll = 0;
		updateLong = &LONG;
		scrolls = scrolls && updateLimit() > 40;
		updateLogMove();
		capture(GFX_TOP, AUTOTEST_DIR "autotest_log_long.bmp");
		for (int i = 0; i < 6; i++) handleInput(0, KEY_DDOWN, NO_TOUCH, NO_PAD);
		gameFrames(100);
		capture(GFX_TOP, AUTOTEST_DIR "autotest_log_half.bmp");
		for (int i = 0; i < 60; i++) {
			handleInput(0, KEY_DDOWN, NO_TOUCH, NO_PAD);
			gameFrames(1);
		}
		scrolls = scrolls && updateScroll == updateLimit();
		capture(GFX_TOP, AUTOTEST_DIR "autotest_log_end.bmp");
		int limit = updateLimit();
		long since = nowMs();
		updateLogMove();
		long moveMs = nowMs() - since;
		for (int i = 1; i <= UPDATE_COUNT; i++) { // one more press than there are
			handleInput(KEY_R, KEY_R, NO_TOUCH, NO_PAD);
			gameFrames(100);
			pages = pages && updateScroll == 0 && updateAt == (i < UPDATE_COUNT ? i : UPDATE_COUNT - 1);
		}
		capture(GFX_TOP, AUTOTEST_DIR "autotest_log_old.bmp");
		updateLong = NULL;
		updateLogShown = false; // opened anew, it is on the newest again
		gameFrames(300);
		newest = newest && updateAt == 0 && updateScroll == 0;
		handleInput(KEY_R, KEY_R, NO_TOUCH, NO_PAD);
		handleInput(KEY_L, KEY_L, NO_TOUCH, NO_PAD);
		gameFrames(100);
		pages = pages && updateAt == 0;
		// All of the newest one can be reached.
		for (int i = 0; i < 400 && updateScroll < updateLimit(); i++) handleInput(0, KEY_DDOWN, NO_TOUCH, NO_PAD);
		scrolls = scrolls && updateScroll == updateLimit();
		gameFrames(100);
		capture(GFX_TOP, AUTOTEST_DIR "autotest_log_newest.bmp");
		fprintf(testOut, "log newest=%d scrolls=%d pages=%d limit=%d move_ms=%ld\n", newest, scrolls, pages, limit, moveMs);
		updateLogGood = newest && scrolls && pages && updateKept != NULL;
		waited &= updateLogGood;
	}
	fprintf(testOut, "lobby_waits_for_press=%d lobby=%d actions=%ld\n", waited, net.inLobby, actionsSent);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ui_lobby.bmp");
	if (net.inLobby && strcmp(testFocus, "quit") == 0) fprintf(testOut, "quit lobby=%d\n", quitAnswers("lobby", 500) && net.inLobby);
	Widget widgets[MAX_WIDGETS];
	panelLayout(screenWidth(panelScreen()), widgets);
	if (net.inLobby) pressAndHold(KEY_TOUCH, widgets[0].x + widgets[0].w / 2, widgets[0].y + widgets[0].h / 2); // a new account has none
	bool played = !net.inLobby && actionsSent == 1 && net.buttonsSent == 1;
	gameFrames(5000);
	fprintf(testOut, "play_one_press=%d lobby=%d actions=%ld buttons=%ld\n", played, net.inLobby, actionsSent, net.buttonsSent);
	fflush(testOut);

	if (testFocus[0]) {
		runFocusTest();
		return;
	}
	net_command(&net, "tele 3222 3218 0");
	gameFrames(6000);
	fprintf(testOut, "# %s\n", loadReport);
	bool topWalk = walkTest("cursor_walk", 4, 3, false);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_ui_game_top.bmp");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ui_panel_bottom.bmp");
	bool mapTouch = mapWalkTest("map_tap", -2, -3, true);

	// Swapping sends nothing to the server.
	long before = actionsSent;
	pressAndHold(KEY_SELECT, 0, 0);
	bool swapped = gameOnBottom && actionsSent == before;
	fprintf(testOut, "swap game_on_bottom=%d actions_added=%ld\n", gameOnBottom, actionsSent - before);
	bool bottomWalk = walkTest("touch_walk", 1, 2, true);
	cursorX = 200;
	cursorY = 120;
	panelDirty = true;
	gameFrames(500);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ui_game_bottom.bmp");
	capture(GFX_TOP, AUTOTEST_DIR "autotest_ui_panel_top.bmp");

	bool mapCursor = mapWalkTest("map_cursor", -3, -2, false);
	bool objects = objectTest(320);
	bool doors = doorTest(320);
	bool npcs = npcTest(320);
	bool players = playerTest(320);
	bool bag = bagTest();
	bool groundItems = groundTest(320);
	bool worn = wornTest();
	bool stats = statsTest();
	bool quests = questTest();
	bool combatTab = false, prayerTab = false, emoteTab = false, musicTab = false, magicTab = false, optionTab = false, friendTab = false;
	bool tabs = tabsTest(&combatTab, &prayerTab, &emoteTab, &musicTab, &magicTab, &optionTab, &friendTab);

	// With the panel on top, the cursor reaches its buttons.
	Widget top[MAX_WIDGETS];
	int count = panelLayout(screenWidth(GFX_TOP), top);
	bool runBefore = runMode;
	cursorX = (float)(top[0].x + top[0].w / 2);
	cursorY = (float)(top[0].y + top[0].h / 2);
	pressAndHold(KEY_A, 0, 0);
	bool cursorPanel = count > 0 && runMode != runBefore;
	fprintf(testOut, "cursor_panel_button=%d\n", cursorPanel);

	// Y opens the menu at the cursor when the game is on top, and B cancels it without acting.
	pressAndHold(KEY_SELECT, 0, 0);
	cursorX = 200;
	cursorY = 120;
	long beforeMenu = actionsSent;
	pressAndHold(KEY_Y, 0, 0);
	bool cursorMenu = menuOpen;
	pressAndHold(KEY_B, 0, 0);
	cursorMenu = cursorMenu && !menuOpen && actionsSent == beforeMenu;
	fprintf(testOut, "cursor_menu_and_cancel=%d\n", cursorMenu);

	gameFrames(2000);

	// The detector must notice real damage: it is clean so far, and one changed byte must be caught.
	long corruptBefore = meshCorrupt, checksBefore = meshChecks;
	u32 victim = meshBlockCount / 2;
	u8* byte = mesh.pool + (size_t)victim * MESH_BLOCK_SIZE + 100;
	u8 saved = *byte;
	*byte ^= 0x55;
	GSPGPU_FlushDataCache(byte, 1);
	for (int t = 0; t < 400 && meshCorrupt == corruptBefore; t++) gameFrames(100);
	bool caught = meshCorrupt == corruptBefore + 1;
	*byte = saved;
	GSPGPU_FlushDataCache(byte, 1);
	meshBlockDirty[victim] = 1;
	fprintf(testOut, "detector clean_before=%d caught=%d checks=%ld blocks=%lu panel_cap=%d\n", corruptBefore == 0, caught, meshChecks - checksBefore, (unsigned long)meshBlockCount, PANEL_MIN_MS);
	fprintf(testOut, "gpu cmd_peak=%.3f draws_peak=%lu frames_cut=%ld buffer_kb=%d linear_free_kb=%lu\n", cmdPeak, (unsigned long)drawCallsPeak, cmdFramesCut, CMDBUF_SIZE / 1024, (unsigned long)(linearSpaceFree() >> 10));
	fprintf(testOut, "summary options=%d friends=%d magic=%d combat=%d prayer=%d emotes=%d music=%d quests=%d stats=%d worn=%d ground=%d bag=%d players=%d npcs=%d doors=%d objects=%d menu=%d lobby=%d play=%d walk=%d/%d map=%d/%d swap=%d panel=%d\n", optionTab, friendTab, magicTab, combatTab, prayerTab, emoteTab, musicTab, quests, stats, worn, groundItems, bag, players, npcs, doors, objects, cursorMenu, waited, played, topWalk, bottomWalk, mapTouch, mapCursor, swapped, cursorPanel);
	bool ok = tabs && quests && stats && worn && caught && corruptBefore == 0 && groundItems && bag && players && npcs && doors && objects && cursorMenu && waited && played && topWalk && mapTouch && swapped && bottomWalk && mapCursor && cursorPanel && net.connected;
	fprintf(testOut, "DONE %s connected=%d\n", ok ? "INPUT PASS" : "INPUT FAIL", net.connected);
	fclose(testOut);
}
