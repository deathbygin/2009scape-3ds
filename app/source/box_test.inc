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

static bool windowShows(void) {
	return pageActive() || guideActive() || journalActive() || screenFront();
}

static bool windowOpens(const char* command) {
	net_command(&net, command);
	for (int t = 0; t < 60 && !windowShows(); t++) gameFrames(100);
	gameFrames(1000);
	return windowShows();
}

static bool cancelShuts(void) {
	long sent = actionsSent;
	padKey(KEY_B);
	for (int t = 0; t < 40 && windowShows(); t++) gameFrames(100);
	return !windowShows() && actionsSent == sent + 1;
}

// Cancel closes the window that is open, but first whatever is in front of it or was chosen in it.
static bool cancelTest(void) {
	net_command(&net, "empty");
	gameFrames(800);
	net_command(&net, "item 1511 3");
	gameFrames(1000);
	long sent = actionsSent;
	padKey(KEY_B);
	bool nothing = actionsSent == sent && !windowShows();

	bool bank = windowOpens("bank") && pageKind == PAGE_BANK;
	tapPageButton(0);
	bank = bank && pageMenuPick(pageFind(1511), "Deposit-1");
	gameFrames(1200);
	tapPageButton(0);
	gameFrames(500);
	bank = bank && pageMenuPick(pageFind(1511), "Move") && bankMoving >= 0;
	sent = actionsSent;
	padKey(KEY_B);
	bool put = bankMoving < 0 && pageActive() && actionsSent == sent;
	int x, y;
	pagePlace(pageFind(1511), &x, &y);
	holdFor(x + 20, y + 18, BAG_HOLD_MS + 300, 0);
	gameFrames(200);
	bool list = menuOpen;
	padKey(KEY_B);
	gameFrames(500);
	list = list && !menuOpen && pageActive() && actionsSent == sent;
	bank = bank && cancelShuts();

	bool deposit = windowOpens("iface 11") && screenFront();
	boxShot(GFX_BOTTOM, "cancel_deposit");
	deposit = deposit && cancelShuts();
	swapScreens();
	bool swapped = windowOpens("bank") && cancelShuts();
	swapScreens();

	openControls();
	bool controls = pageKind == PAGE_CONTROLS;
	padKey(KEY_B);
	gameFrames(200);
	controls = controls && !pageActive();
	bindSet(4, 5); // Cancel on X
	bool moved = windowOpens("bank");
	padKey(KEY_B);
	gameFrames(1000);
	moved = moved && pageActive();
	padKey(KEY_X);
	for (int t = 0; t < 40 && pageActive(); t++) gameFrames(100);
	moved = moved && !pageActive();
	bindsReset();
	bindsSave();

	openTab(TAB_BAG);
	gameFrames(300);
	tapSlot(findInBag(1511));
	bool chosen = usingSlot >= 0;
	padKey(KEY_B);
	chosen = chosen && usingSlot < 0;
	fprintf(testOut, "cancel nothing=%d bank=%d put=%d list=%d deposit=%d swapped=%d controls=%d moved=%d chosen=%d\n", nothing, bank, put, list, deposit, swapped, controls, moved, chosen);
	return nothing && bank && put && list && deposit && swapped && controls && moved && chosen;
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
	// Chat comes where it is seen: at the left of the bottom row with Rightpaw, and at its right with Leftpaw.
	const int paw = prefs[PREF_LEFTPAW];
	for (int leftpaw = 0; leftpaw < 2; leftpaw++) {
		prefs[PREF_LEFTPAW] = leftpaw;
		panelTab = TAB_MAP;
		fprintf(testOut, "paws order leftpaw=%d:", leftpaw);
		for (int i = 0; i < TAB_COUNT + 2; i++) {
			int wanted = i == 0 ? TAB_MAP : leftpaw ? (i == TAB_COUNT + 1 ? TAB_CHAT : i - 1) : i == 8 ? TAB_CHAT : i < 8 ? i - 1 : i - 2;
			fprintf(testOut, " %d", panelTab);
			tabs = tabs && panelTab == wanted;
			padKey(KEY_R);
		}
		fprintf(testOut, "\n");
	}
	prefs[PREF_LEFTPAW] = paw;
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

// Pushes the pad for ten frames from the middle, and says how far the cursor went.
static float speedWent(void) {
	circlePosition pad = {78, 0};
	cursorX = 100;
	cursorY = 120;
	for (int i = 0; i < 10; i++) {
		handleInput(0, 0, NO_TOUCH, pad);
		frameTick(16.7, testScene);
	}
	return cursorX - 100;
}

static int speedRow(int width, int which) {
	for (int y = PAGE_TOP; y < PAGE_BOTTOM; y++) {
		int hit = 0;
		controlsLay(NULL, width, 60, y, &hit);
		if (hit == CONTROL_SPEED + which) return y;
	}
	return 0;
}

// The slider for how fast the camera turns, on the open page: by stylus, kept in the file, and nothing to do with the other.
static bool speedCameraTest(void) {
	static const struct { int at, kept; } TRIES[] = {{100, 200}, {0, 10}, {25, 50}, {50, 100}};
	const int was = prefs[PREF_CAMERA], cursor = prefs[PREF_CURSOR];
	int x, w, wrong = 0;
	pageScroll = 0;
	prefs[PREF_CAMERA] = 0;
	speedPlace(320, &x, &w);
	const int y = speedRow(320, 1);
	bool first = speedNow(1) == 100 && y > speedRow(320, 0);
	for (int i = 0; i < 4; i++) {
		tap(x + w * TRIES[i].at / 100, y + 8);
		bool good = prefs[PREF_CAMERA] == TRIES[i].kept && prefs[PREF_CURSOR] == cursor && !speedHeld;
		wrong += !good;
		fprintf(testOut, "speed camera tap=%d kept=%d good=%d\n", TRIES[i].at, prefs[PREF_CAMERA], good);
	}
	touchPosition touch = {(u16)(x + w / 2), (u16)(y + 8)};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	touch.px = (u16)(x + w * 75 / 100);
	for (int i = 0; i < 2; i++) handleInput(0, KEY_TOUCH, touch, NO_PAD);
	bool drag = speedHeld && prefs[PREF_CAMERA] == 150 && prefs[PREF_CURSOR] == cursor;
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	gameFrames(500);
	pageShot(AUTOTEST_DIR "autotest_speed_camera.bmp");
	prefs[PREF_CAMERA] = 0;
	prefsLoad();
	bool saved = prefs[PREF_CAMERA] == 150;
	prefs[PREF_CAMERA] = was;
	fprintf(testOut, "speed camera first=%d wrong=%d drag=%d saved=%d\n", first, wrong, drag, saved);
	return first && !wrong && drag && saved;
}

// The slider for the speed of the cursor, by stylus and by the cursor itself.
static bool speedTest(void) {
	int was = prefs[PREF_CURSOR], x, y, w, wrong = 0;
	prefs[PREF_CURSOR] = 0;
	openControls();
	gameFrames(500);
	bool came = pageKind == PAGE_CONTROLS;
	pageShot(AUTOTEST_DIR "autotest_speed_usual.bmp");
	speedPlace(320, &x, &w);
	y = speedRow(320, 0);
	float usual = speedWent();
	static const struct { int at, kept; } TRIES[] = {{100, 100}, {0, 10}, {30, 30}, {65, 65}};
	// Half a push for ten frames. At 40 frames a second that is the 5 a frame of before there was a slider, and in the same
	// time it goes as far at any other rate, but no further in one frame than at 10.
	static const struct { double ms; float went; } RATES[] = {{25, 25}, {1000 / 60.0, 16.667f}, {1000 / 30.0, 33.333f}, {50, 50}, {100, 100}, {2000, 100}};
	bool same = true;
	for (int i = 0; i < 6; i++) {
		inputFrameMs = RATES[i].ms;
		float went = speedWent();
		same = same && fabsf(went - RATES[i].went) < 0.1f;
		fprintf(testOut, "speed frame_ms=%.1f went=%.2f wanted=%.2f\n", RATES[i].ms, went, RATES[i].went);
	}
	inputFrameMs = 16.7;
	for (int i = 0; i < 4; i++) {
		tap(x + w * TRIES[i].at / 100, y + 8);
		float went = speedWent();
		bool good = prefs[PREF_CURSOR] == TRIES[i].kept && fabsf(went - usual * TRIES[i].kept / 65) < 0.1f && !speedHeld;
		wrong += !good;
		fprintf(testOut, "speed tap=%d kept=%d went=%.2f good=%d\n", TRIES[i].at, prefs[PREF_CURSOR], went, good);
	}
	// A drag goes along, also past the end and off the row, and an empty sample changes nothing.
	touchPosition touch = {(u16)(x + w / 2), (u16)(y + 8)};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	bool drag = prefs[PREF_CURSOR] == 65 && !speedHeld; // not before it is known which way it goes
	touch.px += 20;
	for (int i = 0; i < 2; i++) handleInput(0, KEY_TOUCH, touch, NO_PAD);
	drag = drag && speedHeld && prefs[PREF_CURSOR] == 60;
	touch.px = (u16)(x + w * 80 / 100);
	touch.py = 60;
	handleInput(0, KEY_TOUCH, touch, NO_PAD);
	drag = drag && prefs[PREF_CURSOR] == 80;
	handleInput(0, KEY_TOUCH, NO_TOUCH, NO_PAD);
	drag = drag && prefs[PREF_CURSOR] == 80;
	touch.px = 319;
	handleInput(0, KEY_TOUCH, touch, NO_PAD);
	drag = drag && prefs[PREF_CURSOR] == 100;
	touch.px = (u16)(x + w * 35 / 100);
	handleInput(0, KEY_TOUCH, touch, NO_PAD);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	drag = drag && prefs[PREF_CURSOR] == 35 && !speedHeld;
	gameFrames(500);
	pageShot(AUTOTEST_DIR "autotest_speed_35.bmp");
	// Up from the slider moves the page and leaves the speed, and holding still takes hold of it.
	touch = (touchPosition){(u16)(x + w / 2), (u16)(y + 8)};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	touch.py -= 30;
	touch.px += 6;
	for (int i = 0; i < 4; i++) handleInput(0, KEY_TOUCH, touch, NO_PAD);
	bool page = pageScroll > 0 && prefs[PREF_CURSOR] == 35 && !speedHeld;
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	page = page && prefs[PREF_CURSOR] == 35;
	pageScroll = 0;
	pressAndHold(KEY_TOUCH, x + w * 45 / 100, y + 8);
	page = page && speedHeld && prefs[PREF_CURSOR] == 45;
	touch = (touchPosition){(u16)(x + w * 35 / 100), (u16)(y + 8)};
	handleInput(0, KEY_TOUCH, touch, NO_PAD);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	page = page && prefs[PREF_CURSOR] == 35 && !speedHeld;
	prefs[PREF_CURSOR] = 0;
	prefsLoad();
	bool saved = prefs[PREF_CURSOR] == 35;
	const bool turns = speedCameraTest();
	// With the page on the top screen.
	swapScreens();
	gameFrames(1200);
	speedPlace(400, &x, &w);
	y = speedRow(400, 0);
	pageScroll = 0;
	cursorX = (float)(x + w * 90 / 100);
	cursorY = (float)(y + 8);
	handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
	bool above = prefs[PREF_CURSOR] == 90;
	circlePosition left = {-156, 0};
	for (int i = 0; i < 5; i++) handleInput(0, KEY_A, NO_TOUCH, left);
	above = above && prefs[PREF_CURSOR] < 90 && speedHeld;
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	above = above && !speedHeld;
	gameFrames(500);
	swapScreens();
	gameFrames(1200);
	shutControls();
	bool went = pageKind != PAGE_CONTROLS;
	prefs[PREF_CURSOR] = was;
	prefsSave();
	fprintf(testOut, "speed came=%d same=%d wrong=%d drag=%d page=%d saved=%d above=%d went=%d\n", came, same, wrong, drag, page, saved, above, went);
	return came && same && !wrong && drag && page && saved && turns && above && went;
}

// The stylus dragged over the game. x and y are how far it goes, in steps of 10 frames.
static void viewDrag(int x, int y) {
	touchPosition touch = {160, 130};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	for (int i = 1; i <= 10; i++) {
		touch.px = (u16)(160 + x * i / 10);
		touch.py = (u16)(130 + y * i / 10);
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
	}
	touch.px += 40; // noise as it lifts
	handleInput(0, KEY_TOUCH, touch, NO_PAD);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
}

static bool turnTest(void) {
	const int was = prefs[PREF_DRAG_VIEW], cameraWas = prefs[PREF_CAMERA];
	prefs[PREF_CAMERA] = 200; // which is for the buttons, and not for the hand
	const bool bottom = gameOnBottom;
	prefs[PREF_DRAG_VIEW] = 0;
	openControls();
	gameFrames(500);
	pageShot(AUTOTEST_DIR "autotest_drag_page.bmp");
	bool page = pressControl(1 + CONTROL_DRAG_VIEW) && prefs[PREF_DRAG_VIEW] == 1;
	prefs[PREF_DRAG_VIEW] = 0;
	prefsLoad();
	page = page && prefs[PREF_DRAG_VIEW] == 1;
	shutControls();
	if (!gameOnBottom) swapScreens();
	gameFrames(1200);
	yaw = 0;
	pitch = 0.6f;
	viewDrag(80, 0);
	const float turned = yaw;
	bool turn = turned > 0.4f && turned < 0.8f && pitch == 0.6f && !touchPending && !viewDragging && !menuOpen;
	viewDrag(0, 60);
	bool tilt = yaw == turned && pitch > 0.7f;
	viewDrag(0, -100);
	tilt = tilt && pitch < 0.6f;
	float before = yaw, low = pitch;
	viewDrag(3, 3); // a shaky tap
	bool shaky = yaw == before && pitch == low;
	pressAndHold(KEY_TOUCH, 160, 130);
	bool hold = menuOpen && yaw == before;
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	padKey(KEY_B);
	prefs[PREF_DRAG_VIEW] = 0;
	viewDrag(80, 40);
	bool off = yaw == before && pitch == low;
	prefs[PREF_DRAG_VIEW] = 1;
	swapScreens();
	gameFrames(1200);
	viewDrag(80, 40); // the panel is there now
	circlePosition right = {156, 0};
	cursorTo(200, 120);
	handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
	for (int i = 0; i < 10; i++) handleInput(0, KEY_A, NO_TOUCH, right);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	bool above = yaw == before && pitch == low;
	if (gameOnBottom != bottom) swapScreens();
	prefs[PREF_CAMERA] = cameraWas;
	prefs[PREF_DRAG_VIEW] = was;
	prefsSave();
	fprintf(testOut, "drag page=%d turn=%d (%.2f) tilt=%d shaky=%d hold=%d off=%d above=%d\n", page, turn, turned, tilt, shaky, hold, off, above);
	return page && turn && tilt && shaky && hold && off && above;
}

// The boxes that say what prayers and attack styles do. Holding must never press, and a tap still must.
static bool tipsHas(const char* text) {
	for (int i = 0; i < panelTip.count; i++) if (strstr(panelTip.lines[i], text)) return true;
	return false;
}

static void tipsShow(int component, const char* name) {
	panelTipSet(component);
	fprintf(testOut, "tip %s:", name);
	for (int i = 0; i < panelTip.count; i++) fprintf(testOut, " [%s]", panelTip.lines[i]);
	fprintf(testOut, "\n");
}

static bool tipsHold(int x, int y, const char* shot) {
	touchPosition touch = {(u16)x, (u16)y};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	bool early = panelTip.component >= 0;
	for (u32 start = (u32)nowMs(); (u32)nowMs() - start < PANEL_TIP_HOLD_MS + 1000;) {
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
		frameTick(16.7, testScene);
	}
	char path[96];
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_tips_%s.bmp", shot);
	capture(GFX_BOTTOM, path);
	return !early && panelTip.component >= 0;
}

static void tipsLift(void) {
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	gameFrames(300);
}

static bool tipsTest(void) {
	int x, y, w;
	overHome();
	if (gameOnBottom) swapScreens();
	net_command(&net, "setlevel prayer 99");
	gameFrames(900);
	openTab(TAB_PRAYER);
	gameFrames(900);
	for (int i = 0; i < gridCount; i++) tipsShow(gridCells[i].component, "prayer");
	panelTipSet(-1);
	bool prayer = gridCount == PRAYER_TIP_COUNT, tapped;
	static const int CELLS[6] = {0, 8, 17, 23, 24, 26};
	long sent = actionsSent;
	for (int i = 0; i < 6; i++) {
		char name[16];
		snprintf(name, sizeof(name), "prayer%d", i);
		gridPlace(CELLS[i], 320, &x, &y);
		prayer = tipsHold(x + 17, y + 17, name) && panelTip.component == gridCells[CELLS[i]].component && prayer;
		tipsLift();
		prayer = prayer && panelTip.component < 0;
	}
	// The stylus goes on to the next, and the box with it.
	gridPlace(0, 320, &x, &y);
	prayer = tipsHold(x + 17, y + 17, "slide") && tipsHas("+5% Defence") && prayer;
	touchPosition next = {(u16)(x + 17 + PRAYER_CELL), (u16)(y + 17)};
	handleInput(0, KEY_TOUCH, next, NO_PAD);
	prayer = prayer && tipsHas("+5% Strength");
	tipsLift();
	prayer = prayer && actionsSent == sent;
	gridPlace(0, 320, &x, &y);
	holdFor(x + 17, y + 17, 60, 0);
	tapped = actionsSent == sent + 1 && panelTip.component < 0;
	gameFrames(900);
	tapped = tapped && gridCells[0].lit;
	holdFor(x + 17, y + 17, 60, 0);
	gameFrames(900);
	tapped = tapped && !gridCells[0].lit;

	static const int WEAPONS[4] = {1321, 4151, 841, 1379}; // scimitar, whip with its special attack, bow, staff
	bool styles = true;
	for (int k = 0; k < 4; k++) {
		char text[48];
		net_command(&net, "empty");
		gameFrames(700);
		snprintf(text, sizeof(text), "item %d 1", WEAPONS[k]);
		net_command(&net, text);
		gameFrames(1300);
		int slot = findInBag(WEAPONS[k]);
		if (slot >= 0) net_item_action(&net, 1, BAG_INTERFACE, WEAPONS[k], slot);
		gameFrames(1800);
		openTab(TAB_COMBAT);
		gameFrames(1300);
		for (int i = 0; i < combatButtonCount; i++) {
			tipsShow(combatButtons[i].component, combatButtons[i].label);
			styles = styles && panelTip.count >= 2;
		}
		panelTipSet(-1);
		sent = actionsSent;
		for (int i = 0; i < combatButtonCount; i += k == 1 ? 1 : 3) {
			snprintf(text, sizeof(text), "style%d_%d", k, i);
			combatPlace(i, 320, &x, &y, &w);
			styles = tipsHold(x + w / 2, y + 12, text) && styles;
			tipsLift();
		}
		styles = styles && actionsSent == sent && panelTip.component < 0;
	}
	combatPlace(1, 320, &x, &y, &w);
	sent = actionsSent;
	holdFor(x + w / 2, y + 12, 60, 0);
	tapped = tapped && actionsSent == sent + 1;

	// The cursor, with the panel above.
	openTab(TAB_PRAYER);
	swapScreens();
	cursorTo(200, 215); // clear of the prayers
	gameFrames(900);
	sent = actionsSent;
	gridPlace(19, 400, &x, &y);
	cursorTo(x + 17, y + 17);
	bool hover = panelTip.component < 0;
	gameFrames(1300);
	bool rested = panelTip.component == gridCells[19].component && actionsSent == sent;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_tips_hover.bmp");
	padKey(KEY_A);
	gameFrames(900);
	bool pressed = actionsSent == sent + 1 && gridCells[19].lit;
	padKey(KEY_A);
	gameFrames(500);
	cursorTo(200, 215);
	bool left = panelTip.component < 0;
	swapScreens();
	fprintf(testOut, "tips waits=%d rested=%d pressed=%d left=%d\n", hover, rested, pressed, left);
	hover = hover && rested && pressed && left;
	fprintf(testOut, "tips prayer=%d styles=%d tapped=%d hover=%d\n", prayer, styles, tapped, hover);
	return prayer && styles && tapped && hover;
}

// The box with the experience in a skill. Reading it sends nothing, and a tap still opens the guide.
static bool skillTipTest(void) {
	int x, y;
	overHome();
	if (gameOnBottom) swapScreens();
	net_command(&net, "setlevel woodcutting 20");
	net_command(&net, "setlevel magic 99");
	gameFrames(1500);
	openTab(TAB_STATS);
	gameFrames(900);
	for (int i = 0; i < SKILL_COUNT; i++) tipsShow(i, "skill");
	panelTipSet(-1);
	long sent = actionsSent;
	static const int PLACES[4] = {0, 5, 17, 23};
	bool held = true;
	for (int i = 0; i < 4; i++) {
		char name[16];
		snprintf(name, sizeof(name), "skill%d", i);
		statsCell(PLACES[i], 320, &x, &y);
		held = tipsHold(x + 26, y + 19, name) && panelTip.component == PLACES[i] && tipsHas(SKILL_PLACES[PLACES[i]].name) && held;
		if (i == 2) held = held && tipsHas("XP: 4,470") && tipsHas("Next level at: 5,018") && tipsHas("XP to go: 548");
		tipsLift();
		held = held && panelTip.component < 0;
	}
	held = held && actionsSent == sent;
	panelTipSet(15); // Magic
	bool top = panelTip.count == 2 && tipsHas("XP: 13,034,431");
	panelTipSet(-1);

	// The cursor, with the panel above. The box follows experience that comes in.
	swapScreens();
	statsCell(17, 400, &x, &y);
	cursorTo(x + 26, y + 19);
	bool hover = panelTip.component < 0;
	gameFrames(1300);
	hover = hover && panelTip.component == 17 && tipsHas("XP: 4,470");
	capture(GFX_TOP, AUTOTEST_DIR "autotest_tips_skillhover.bmp");
	net_command(&net, "setlevel woodcutting 21");
	gameFrames(2500);
	bool live = panelTip.component == 17 && tipsHas("XP: 5,018");
	capture(GFX_TOP, AUTOTEST_DIR "autotest_tips_skilllive.bmp");
	hover = hover && actionsSent == sent;
	cursorTo(2, 60);
	gameFrames(300);
	hover = hover && panelTip.component < 0;
	swapScreens();

	statsCell(17, 320, &x, &y);
	holdFor(x + 26, y + 19, 60, 0);
	bool tapped = actionsSent == sent + 1 && panelTip.component < 0;
	for (int t = 0; t < 60 && !guideActive(); t++) gameFrames(100);
	tapped = tapped && guideActive();
	net_close_modal(&net);
	gameFrames(1000);
	fprintf(testOut, "skilltip held=%d top=%d hover=%d live=%d tapped=%d\n", held, top, hover, live, tapped);
	return held && top && hover && live && tapped;
}

// Mining goes on while the tabs are gone through, and is seen to, and no tab holds a frame up for long. The time that goes by
// is the true one here, since what is looked for is the game falling behind the server.
static long mineFrame(u32 down) {
	static u64 last = 0;
	static double frameMs = 16.7;
	u64 now = svcGetSystemTick();
	if (last) frameMs = (now - last) / (double)CPU_TICKS_PER_MSEC;
	last = now;
	if (frameMs > 5000) frameMs = 16.7; // the first of a new round
	handleInput(down, down, NO_TOUCH, NO_PAD);
	frameTick(frameMs, testScene);
	return (long)frameMs;
}

static bool mineTest(void) {
	if (gameOnBottom) swapScreens();
	net_command(&net, "empty");
	gameFrames(700);
	net_command(&net, "setlevel mining 99");
	gameFrames(700);
	net_command(&net, "setlevel attack 99");
	gameFrames(700);
	net_command(&net, "item 1275 1");
	gameFrames(1300);
	int slot = findInBag(1275);
	if (slot >= 0) net_item_action(&net, 1, BAG_INTERFACE, 1275, slot); // worn, so that emptying the bag leaves it
	gameFrames(1300);
	net_command(&net, "tele 2911 4832 0");
	gameFrames(14000);
	int rock = -1, best = 1 << 30;
	for (int i = 0; i < pickCount; i++) {
		const PickObject* p = &pickList[i];
		int dx = p->tileX - net.localX, dy = p->tileY - net.localY;
		if (p->id != 2491 || p->hidden || dx * dx + dy * dy >= best) continue;
		best = dx * dx + dy * dy;
		rock = i;
	}
	if (rock < 0) {
		fprintf(testOut, "mine no rock at %d,%d objects=%d\n", net_world_x(&net), net_world_y(&net), pickCount);
		return false;
	}
	const PickObject* p = &pickList[rock];
	net_loc_action(&net, 0, p->id, (net.zoneX - 6) * 8 + p->tileX, (net.zoneY - 6) * 8 + p->tileY);
	bool ok = true;
	int round = 0;
	panelTab = TAB_WORN;
	// The first 30 seconds are for getting there and for all of it to load. L and R go to Prayer, Magic, and back again, and then all the way round.
	for (int k = 0; k < 26; k++) {
		int xp = net.skillXp[14], still = 0, frames = 0;
		long worst = 0, stuck = 0, start = nowMs(), length = k == 0 ? 30000 : 9500, moved = start;
		int seq = -2, frame = -2;
		u32 key = k == 0 ? 0 : k < 8 ? (k & 1 ? KEY_R : KEY_L) : KEY_R;
		if (k == 1) {
			mineFrame(KEY_R);
			mineFrame(0);
		}
		while ((u32)nowMs() - (u32)start < (u32)length && aptMainLoop()) {
			long took = mineFrame(frames == 0 ? key : 0);
			if (frames > 0 && took > worst) worst = took; // each is told of the frame before it
			frames++;
			if (net.self.seqId == -1) still++;
			if (net.self.seqId != seq || net.self.seqFrame != frame) moved = nowMs();
			seq = net.self.seqId;
			frame = net.self.seqFrame;
			long stood = (u32)nowMs() - (u32)moved;
			if (stood > stuck) stuck = stood;
			if (frames == 200) net_command(&net, "empty"); // the bag fills up in no time
		}
		bool mined = net.skillXp[14] > xp, good = mined && (k == 0 || (worst < 900 && stuck < 1500));
		ok = ok && good;
		round += good;
		fprintf(testOut, "mine %d tab=%d good=%d xp=+%d frames=%d still=%d stood_ms=%ld worst_frame=%ld\n", k, panelTab, good, net.skillXp[14] - xp, frames, still, stuck, worst);
		fflush(testOut);
	}
	fprintf(testOut, "mine good=%d of 26\n", round);
	return ok;
}
