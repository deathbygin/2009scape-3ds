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
	openTab(TAB_OPTIONS);
	boxShot(GFX_BOTTOM, "settings");
	tapWidget(WIDGET_CONTROLS);
	gameFrames(300);
	bool page = pageKind == PAGE_CONTROLS;
	boxShot(GFX_BOTTOM, "controls0");
	float near = zoom;
	int last = -1, shots = 1;
	while (page && pageScroll != last && shots < 16) {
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

// Where the middle of a widget is, or -1.
static int widgetX(int width, int id) {
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(width, widgets);
	for (int i = 0; i < count; i++) if (widgets[i].id == id) return widgets[i].x + widgets[i].w / 2;
	return -1;
}

// Presses a scheme (-1 and -2) or a switch (from 1) of the Controls page, wherever it is.
static bool pressControl(int which) {
	pageScroll = 0;
	for (int y = PAGE_TOP + 2; y < PAGE_BOTTOM + 700; y += 4) for (int x = 20; x < 300; x += 130) {
		int hit = 0;
		if (y - pageScroll >= PAGE_BOTTOM - 2) scrollList(&pageScroll, pageScroll + 100, PAGE_BOTTOM - PAGE_TOP, controlsTotal(320));
		controlsLay(NULL, 320, x, y - pageScroll, &hit);
		if (hit != which || y - pageScroll >= PAGE_BOTTOM - 2) continue;
		tap(x, y - pageScroll);
		gameFrames(200);
		return true;
	}
	return false;
}

static void openControls(void) {
	if (gameOnBottom) swapScreens();
	openTab(TAB_OPTIONS);
	gameFrames(200);
	tapWidget(WIDGET_CONTROLS);
	gameFrames(200);
}

static void shutControls(void) {
	tap(320 - CLOSE_W / 2, 8);
	gameFrames(200);
}

static bool bindIs(int action, u32 key) {
	return BINDS[binds[action]].key == key;
}

// Picks an action on the page and presses a button for it.
static bool bindPick(int action, u32 key) {
	bool asked = pressControl(CONTROL_BIND + action) && bindAsked == action;
	handleInput(key, key, NO_TOUCH, NO_PAD);
	handleInput(0, key, NO_TOUCH, NO_PAD); // still down
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	gameFrames(100);
	return asked && bindAsked < 0 && bindIs(action, key);
}

// Buttons for actions: by the page, swapped when taken, kept, fixed where they have to be, and all back again.
static bool bindTest(void) {
	enum { LEFT = 0, LEFT2, RIGHT, RIGHT2, CANCEL, REPLY, BEFORE, AFTER, IN, OUT, SWAP = 16 };
	const touchPosition none = {0, 0};
	bool asking = false, usual = true;
	bindsReset();
	for (int i = 0; i < BIND_COUNT; i++) usual = usual && bindsTurn(BINDS[i].key, 0) == BINDS[i].key && bindsTurn(BINDS[i].key | KEY_TOUCH, ~0u) == (BINDS[i].key | KEY_TOUCH);
	overHome();
	openControls();
	pageScroll = 150;
	panelDirty = true;
	boxShot(GFX_BOTTOM, "bind_page1");
	pageScroll = 440;
	panelDirty = true;
	boxShot(GFX_BOTTOM, "bind_page2");
	boxShot(GFX_BOTTOM, "bind_page2");
	pageScroll = 620;
	panelDirty = true;
	boxShot(GFX_BOTTOM, "bind_page3");
	float near = zoom;
	bool asks = pressControl(CONTROL_BIND + REPLY);
	boxShot(GFX_BOTTOM, "bind_asks");
	quitInput(KEY_START, none, &asking);
	handleInput(KEY_START, KEY_START, NO_TOUCH, NO_PAD);
	asks = asks && bindAsked == REPLY && !asking && !quitOpen && bindsTurn(KEY_START, 0) == KEY_START; // Start is not for choosing
	boxShot(GFX_BOTTOM, "bind_start");
	tap(160, 8);
	asks = asks && bindAsked < 0 && bindIs(REPLY, KEY_X);
	bool swaps = bindPick(LEFT, KEY_X) && bindIs(REPLY, KEY_A);
	boxShot(GFX_BOTTOM, "bind_swapped");
	swaps = swaps && bindPick(IN, KEY_R) && bindIs(AFTER, KEY_DUP) && zoom == near;
	swaps = swaps && bindPick(SWAP, KEY_ZL) && bindIs(RIGHT2, KEY_SELECT);
	swaps = swaps && bindPick(RIGHT, KEY_CSTICK_UP) && bindIs(14, KEY_Y);
	swaps = swaps && bindPick(RIGHT, KEY_CSTICK_UP) && bindIs(14, KEY_Y); // the one it has
	u32 seen = 0;
	for (int i = 0; i < BIND_COUNT; i++) seen |= 1u << binds[i];
	swaps = swaps && seen == (1u << BIND_COUNT) - 1;
	shutControls();
	bindsReset();
	bindsLoad();
	bool kept = bindIs(LEFT, KEY_X) && bindIs(REPLY, KEY_A) && bindIs(IN, KEY_R) && bindIs(SWAP, KEY_ZL) && bindIs(RIGHT, KEY_CSTICK_UP);
	// They do what they were set to.
	near = zoom;
	int tab = panelTab;
	handleInput(KEY_R, KEY_R, NO_TOUCH, NO_PAD);
	bool work = zoom < near && panelTab == tab;
	padKey(KEY_DUP);
	work = work && panelTab != tab;
	padKey(KEY_ZL);
	work = work && gameOnBottom;
	padKey(KEY_ZL);
	quitInput(KEY_START, none, &asking);
	work = work && !gameOnBottom && quitOpen;
	quitInput(KEY_B, none, &asking); // here they are as they always were
	work = work && !quitOpen;
	cursorTo(200, 120);
	padKey(KEY_CSTICK_UP);
	bool lists = menuOpen;
	int line = menuSelected;
	padKey(KEY_R); // zooming in, and not the D-pad
	lists = lists && menuSelected == line;
	padKey(KEY_DDOWN);
	lists = lists && menuSelected == (line + 1) % menuCount;
	padKey(KEY_A); // no longer a click
	lists = lists && menuOpen;
	padKey(KEY_B);
	lists = lists && !menuOpen;
	fprintf(testOut, "bind usual=%d asks=%d swaps=%d kept=%d work=%d lists=%d says='%s'\n", usual, asks, swaps, kept, work, lists, bindSays);
	openControls();
	bool back = pressControl(CONTROL_RESET) && bindSure && bindIs(LEFT, KEY_X);
	boxShot(GFX_BOTTOM, "bind_sure");
	back = back && pressControl(CONTROL_RESET) && !bindSure;
	boxShot(GFX_BOTTOM, "bind_reset");
	bindsLoad();
	for (int i = 0; i < BIND_COUNT; i++) back = back && binds[i] == i;
	shutControls();
	FILE* f = fopen(BINDS_FILE, "w"); // a spoilt file is not believed
	if (f) {
		for (int i = 0; i < BIND_COUNT; i++) fprintf(f, "3\n");
		fclose(f);
	}
	bindsLoad();
	for (int i = 0; i < BIND_COUNT; i++) back = back && binds[i] == i;
	bindsSave();
	fprintf(testOut, "bind back=%d\n", back);
	return usual && asks && swaps && kept && work && lists && back;
}

// The Swap button on the game, the two schemes, what can be hidden, L and R for the tabs, and ZL and ZR.
static bool pawsTest(void) {
	static const int OURS[4] = {PREF_LEFTPAW, PREF_NO_SWAP, PREF_NO_HEALTH, PREF_NO_PRAYER};
	for (int i = 0; i < 4; i++) prefs[OURS[i]] = 0;
	overHome();
	if (gameOnBottom) swapScreens();
	for (int i = 0; i < 3; i++) addOverlayText("A long line of what the game says at the foot of the screen, which has to stay clear of the button in the corner.", 255, 255, 255, (u32)nowMs() + 60000);
	gameFrames(500);
	// Rightpaw to begin with, on both screens, and the button works from each.
	bool right = swapSpot.shown && swapSpot.x > 300 && widgetX(320, WIDGET_SWAP) > 250 && widgetX(320, WIDGET_TAB_CHAT) < 60;
	cursorTo(swapSpot.x + 15, swapSpot.y + 11);
	bool tipped = strcmp(tip.entry.label, "Swap screens") == 0;
	boxShot(GFX_TOP, "paws_right_top");
	long sent = actionsSent, walks = net.walksSent;
	padKey(KEY_ZR);
	gameFrames(300);
	bool cursorSwap = gameOnBottom;
	bool low = swapSpot.shown && swapSpot.x > 250 && swapSpot.x < 320;
	boxShot(GFX_BOTTOM, "paws_right_bottom");
	boxShot(GFX_TOP, "paws_right_panel");
	tap(swapSpot.x + 15, swapSpot.y + 11);
	gameFrames(300);
	bool touchSwap = !gameOnBottom && actionsSent == sent && net.walksSent == walks;
	fprintf(testOut, "paws right=%d tip=%d cursor=%d low=%d touch=%d\n", right, tipped, cursorSwap, low, touchSwap);

	openControls();
	bool opened = pageKind == PAGE_CONTROLS;
	bool pressed = pressControl(-1);
	bool left = opened && pressed && prefs[PREF_LEFTPAW];
	boxShot(GFX_BOTTOM, "paws_page_left");
	shutControls();
	left = left && swapSpot.shown && swapSpot.x < 20 && widgetX(320, WIDGET_SWAP) < 60 && widgetX(320, WIDGET_TAB_CHAT) > 250;
	boxShot(GFX_TOP, "paws_left_top");
	boxShot(GFX_BOTTOM, "paws_left_panel");
	cursorTo(swapSpot.x + 15, swapSpot.y + 11);
	padKey(KEY_A);
	gameFrames(300);
	left = left && gameOnBottom;
	boxShot(GFX_BOTTOM, "paws_left_bottom");
	fprintf(testOut, "paws opened=%d left=%d orbs=%d\n", opened, left, orbsDrawn);

	openControls();
	int orbs = orbsDrawn;
	bool hid = pressControl(2) && prefs[PREF_NO_HEALTH] && orbsDrawn == orbs - 1;
	hid = pressControl(3) && prefs[PREF_NO_PRAYER] && orbsDrawn == orbs - 2 && hid;
	hid = pressControl(1) && prefs[PREF_NO_SWAP] && !swapSpot.shown && hid;
	boxShot(GFX_BOTTOM, "paws_page_off");
	shutControls();
	boxShot(GFX_TOP, "paws_hidden");
	// They are still so after a new start.
	memset(prefs, 0, sizeof(prefs));
	prefsLoad();
	bool kept = true;
	for (int i = 0; i < 4; i++) kept = kept && prefs[OURS[i]] == 1;

	panelTab = TAB_MAP;
	gameFrames(100);
	float near = zoom;
	int seen = 0, steps = 0;
	bool order = true;
	do {
		int was = panelTab;
		padKey(KEY_R);
		steps++;
		seen |= 1 << panelTab;
		int now = panelTab;
		padKey(KEY_L);
		order = order && panelTab == was;
		padKey(KEY_R);
		order = order && panelTab == now;
	} while (panelTab != TAB_MAP && steps < 40);
	bool tabs = order && steps == TAB_COUNT + 2 && seen == (1 << (TAB_COUNT + 2)) - 1 && zoom == near;
	handleInput(0, KEY_DUP, NO_TOUCH, NO_PAD);
	tabs = tabs && zoom < near;
	fprintf(testOut, "paws hid=%d kept=%d tabs=%d steps=%d seen=%x order=%d\n", hid, kept, tabs, steps, seen, order);

	openControls();
	bool back = pressControl(1) && pressControl(2) && pressControl(3) && pressControl(-2);
	for (int i = 0; i < 4; i++) back = back && !prefs[OURS[i]];
	shutControls();
	back = back && panelTab == TAB_OPTIONS && orbsDrawn == orbs && swapSpot.shown;
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	// ZL is the list, over the game and in the bag.
	cursorTo(200, 120);
	padKey(KEY_ZL);
	bool list = menuOpen && menuOverGame();
	padKey(KEY_B);
	fprintf(testOut, "paws back=%d list=%d\n", back, list);
	return right && tipped && cursorSwap && low && touchSwap && left && hid && kept && tabs && back && list;
}
