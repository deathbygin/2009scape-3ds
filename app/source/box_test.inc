// The small action menu on both screens, dragging in the bag with the cursor, the Map tab and its Controls page.
static void boxShot(gfxScreen_t screen, const char* name) {
	char path[96];
	panelDirty = true;
	gameFrames(400);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_box_%s.bmp", name);
	capture(screen, path);
}

static void cursorTo(int x, int y) {
	cursorX = (float)x;
	cursorY = (float)y;
	gameFrames(100);
}

static void padKey(u32 key) {
	handleInput(key, key, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
}

static bool boxInside(void) {
	MenuBox b = menuBox();
	return b.x >= 0 && b.y >= 0 && b.x + b.w <= b.width && b.y + b.h <= SCREEN_H && b.w < b.width * 3 / 4;
}

// Walks the cursor to a point with the Circle Pad, as a hand does, with A down or not.
static void padTo(int x, int y, u32 held) {
	for (int i = 0; i < 400 && (abs((int)cursorX - x) > 3 || abs((int)cursorY - y) > 3); i++) {
		circlePosition pad = {(s16)(cursorX < x - 3 ? 90 : cursorX > x + 3 ? -90 : 0), (s16)(cursorY < y - 3 ? -90 : cursorY > y + 3 ? 90 : 0)};
		handleInput(0, held, NO_TOUCH, pad);
		frameTick(16.7, testScene);
	}
}

static bool boxTest(void) {
	overHome();
	if (gameOnBottom) swapScreens();
	gameFrames(500);
	// The game above, with the cursor.
	long before = actionsSent;
	cursorTo(200, 120);
	padKey(KEY_Y);
	bool top = menuOpen && menuOverGame() && boxInside();
	int verts, moved = 0;
	for (int i = 0; i < 9; i++) {
		int was = overlayFrame;
		frameTick(16.7, testScene);
		if (overlayFrame != was) moved++;
	}
	boxShot(GFX_TOP, "game_top");
	verts = menuVerts;
	MenuBox b = menuBox();
	padTo(b.x + b.w / 2, b.y + MENU_HEAD_H + b.row + 8, 0);
	bool follows = menuCount < 2 || menuSelected == 1;
	boxShot(GFX_TOP, "game_top_second");
	padKey(KEY_B);
	bool shut = !menuOpen && actionsSent == before;
	cursorTo(396, 236);
	padKey(KEY_Y);
	bool corner = menuOpen && boxInside();
	boxShot(GFX_TOP, "game_corner");
	tap(100, 100);
	corner = corner && !menuOpen;
	fprintf(testOut, "box top=%d frames_go_on=%d verts=%d follows=%d shut=%d corner=%d\n", top, moved, verts, follows, shut, corner);

	// The bag below, with the stylus.
	const int THINGS[2] = {1511, 590};
	net_command(&net, "empty");
	gameFrames(700);
	net_command(&net, "item 1511 1");
	gameFrames(700);
	net_command(&net, "item 590 1");
	gameFrames(1200);
	openTab(TAB_BAG);
	gameFrames(800);
	int x, y, tx, ty;
	bagCell(findInBag(THINGS[0]), 320, &x, &y);
	holdFor(x + 20, y + 20, BAG_HOLD_MS + 300, 0);
	bool below = menuOpen && !menuOverGame() && boxInside();
	boxShot(GFX_BOTTOM, "bag_bottom");
	tap(310, 230);
	below = below && !menuOpen;

	// The game below, and the bag above with the cursor.
	swapScreens();
	gameFrames(500);
	pressAndHold(KEY_TOUCH, 160, 100);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	bool touch = menuOpen && menuOverGame() && boxInside();
	boxShot(GFX_BOTTOM, "game_bottom");
	tap(2, 238);
	touch = touch && !menuOpen;
	int from = findInBag(THINGS[0]), to = 17;
	bagCell(from, 400, &x, &y);
	bagCell(to, 400, &tx, &ty);
	cursorTo(x + 20, y + 20);
	padKey(KEY_Y);
	bool above = menuOpen && !menuOverGame() && boxInside();
	boxShot(GFX_TOP, "bag_top");
	padKey(KEY_B);
	long actions = actionsSent, moves = net.itemMovesSent;
	handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
	padTo((x + tx) / 2 + 20, (y + ty) / 2 + 20, KEY_A);
	bool carried = bagDragging && actionsSent == actions;
	panelDirty = true;
	for (int i = 0; i < 12; i++) {
		handleInput(0, KEY_A, NO_TOUCH, NO_PAD);
		frameTick(16.7, testScene);
	}
	capture(GFX_TOP, AUTOTEST_DIR "autotest_box_drag.bmp");
	padTo(tx + 20, ty + 20, KEY_A);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	gameFrames(1800);
	bool dropped = findInBag(THINGS[0]) == to && actionsSent == actions + 1 && net.itemMovesSent == moves + 1;
	// Let go outside, and nothing moves.
	handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
	padTo(12, 230, KEY_A);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	gameFrames(500);
	bool kept = findInBag(THINGS[0]) == to && actionsSent == actions + 1 && !bagDragging;
	// Without a move it is still the first option, here Use or Light.
	bagCell(findInBag(THINGS[1]), 400, &x, &y);
	cursorTo(x + 20, y + 20);
	padKey(KEY_A);
	bool pressed = usingSlot == findInBag(THINGS[1]) || actionsSent == actions + 2;
	if (usingSlot >= 0) cancelUse();
	fprintf(testOut, "bag below=%d touch=%d above=%d carried=%d dropped=%d kept=%d pressed=%d\n", below, touch, above, carried, dropped, kept, pressed);
	swapScreens();

	panelTab = TAB_MAP;
	panelDirty = true;
	gameFrames(1200);
	boxShot(GFX_BOTTOM, "map");
	tapWidget(WIDGET_CONTROLS);
	gameFrames(300);
	bool page = pageKind == PAGE_CONTROLS;
	boxShot(GFX_BOTTOM, "controls0");
	float near = zoom;
	int last = -1, shots = 1;
	while (page && pageScroll != last && shots < 8) {
		char name[16];
		last = pageScroll;
		for (int i = 0; i < 50; i++) {
			handleInput(0, KEY_DDOWN, NO_TOUCH, NO_PAD);
			frameTick(16.7, testScene);
		}
		snprintf(name, sizeof(name), "controls%d", shots++);
		boxShot(GFX_BOTTOM, name);
	}
	bool end = pageScroll == controlsTotal(320) - (PAGE_BOTTOM - PAGE_TOP) && zoom == near;
	tap(320 - CLOSE_W / 2, 8);
	gameFrames(300);
	bool gone = pageKind == PAGE_NONE;
	fprintf(testOut, "controls page=%d end=%d gone=%d server=%s\n", page, end, gone, SERVER_USUAL);
	return top && moved >= 8 && follows && shut && corner && below && touch && above && carried && dropped && kept && pressed && page && end && gone;
}
