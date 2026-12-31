// Scroll bars dragged with the stylus. Dragging one must never press anything, and the arrows must still work.

// Down at one place and on to another, a rest there, then a wrong sample as it lifts.
static void barDrag(int x, int from, int to) {
	touchPosition touch = {(u16)x, (u16)from};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	frameTick(16.7, testScene);
	for (int i = 1; i <= 12; i++) {
		touch.py = (u16)(from + (to - from) * (i > 10 ? 10 : i) / 10);
		if (i == 5) touch.px = (u16)(x - 90); // a hand does not keep to the bar
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
		frameTick(16.7, testScene);
	}
	handleInput(0, KEY_TOUCH, (touchPosition){0, 0}, NO_PAD);
	touch.py = 120;
	handleInput(0, KEY_TOUCH, touch, NO_PAD);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	gameFrames(200);
}

// Any list that activeList knows.
static bool barsList(const char* name) {
	int top, bottom, total, x = 320 - SCROLL_W / 2;
	gameFrames(500);
	int* list = activeList(&top, &bottom, &total);
	ScrollBar b;
	if (!list || !listBar(top, bottom, total, &b)) {
		fprintf(testOut, "bar %s: list=%d total=%d nothing to scroll\n", name, list != NULL, list ? total : 0);
		return false;
	}
	const long buttons = net.buttonsSent, actions = actionsSent;
	const int end = b.top + b.track - 1;
	*list = 0;
	panelDirty = true;
	pressAndHold(KEY_TOUCH, x, b.top + 1); // on the thumb, and held still
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	bool still = *list == 0 && !menuOpen;
	barDrag(x, b.top + 1, end);
	int down = *list;
	barDrag(x, end - 1, end - 1 - (b.track - b.thumb) / 2);
	int half = *list;
	char path[96];
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_bar_%s.bmp", name);
	capture(GFX_BOTTOM, path);
	barDrag(x, barPlace(&b, half) + b.thumb / 2, top - 5 < 0 ? 0 : top - 5);
	int up = *list;
	tap(x, b.top + b.track * 3 / 4); // beside the thumb
	int jump = *list, want = (int)((long long)(b.track * 3 / 4 - b.thumb / 2) * b.most / (b.track - b.thumb));
	if (want > b.most) want = b.most;
	if (want < 0) want = 0;
	*list = 0;
	tap(x, bottom - 8);
	int arrow = *list, step = b.most < SCROLL_STEP ? b.most : SCROLL_STEP;
	tap(x, top + 8);
	int back = *list, pixel = b.most / (b.track - b.thumb) + 1;
	bool quiet = net.buttonsSent == buttons && actionsSent == actions && !menuOpen && !listTouching();
	bool ok = still && down == b.most && abs(half - b.most / 2) <= pixel && up == 0 && abs(jump - want) <= pixel && arrow == step && back == 0 && quiet;
	fprintf(testOut, "bar %s: still=%d most=%d thumb=%d/%d down=%d half=%d up=%d jump=%d (%d) arrow=%d back=%d quiet=%d%s\n", name, still, b.most, b.thumb, b.track, down, half, up, jump, want, arrow, back, quiet, ok ? "" : " WRONG");
	fflush(testOut);
	return ok;
}

static bool barsTab(const char* name, int tab) {
	panelTab = tab;
	panelDirty = true;
	gameFrames(1500);
	return barsList(name);
}

// A window made into a page, with its thin bar.
static bool barsPage(const char* name, const char* command, int id) {
	net_command(&net, command);
	bool open = screenWait(id);
	gameFrames(1500);
	int left, room, thumb;
	if (!open || !screen_fit_bar(&screenNow, &left, &room, &thumb)) {
		fprintf(testOut, "bar page %s: open=%d kind=%d most=%d no bar\n", name, open, screenNow.fit.kind, screenNow.fit.most);
		return false;
	}
	const long actions = actionsSent;
	int most = screenNow.fit.most, x = left + 2;
	barDrag(x, SCREENS_BAR_H + 3, SCREEN_H - 1);
	int down = screenNow.fit.scroll;
	char path[96];
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_bar_%s.bmp", name);
	gameFrames(500);
	capture(GFX_BOTTOM, path);
	barDrag(x, SCREENS_BAR_H + room - 3, SCREENS_BAR_H);
	int up = screenNow.fit.scroll;
	tap(x, SCREENS_BAR_H + room - 3); // beside the thumb
	int jump = screenNow.fit.scroll;
	bool ok = down == most && up == 0 && jump == most && actionsSent == actions && screenActive() && !menuOpen;
	fprintf(testOut, "bar page %s: most=%d thumb=%d/%d down=%d up=%d jump=%d actions=%ld%s\n", name, most, thumb, room, down, up, jump, actionsSent - actions, ok ? "" : " WRONG");
	screenTapClose();
	gameFrames(500);
	return ok;
}

// A window as it is on the PC, with the bar that belongs to one of its lists.
static bool barsWindow(void) {
	int tried = 0;
	for (int id = 0; id < 800 && tried < 12; id++) {
		Iface f;
		memset(&f, 0, sizeof(f));
		if (iface_load(&world.cache, id, &f) != 0) continue;
		int most = 0;
		for (int i = 0; i < f.count; i++) if (f.components[i].type == COMP_LAYER && !f.components[i].if3 && f.components[i].scrollMaxV > f.components[i].height + 20 && f.components[i].height > 60) most = f.components[i].scrollMaxV;
		iface_free(&f);
		if (!most) continue;
		char command[24];
		snprintf(command, sizeof(command), "iface %d", id);
		net_command(&net, command);
		for (int t = 0; t < 30 && !(screenActive() && screenNow.id == id); t++) gameFrames(100);
		bool open = screenActive() && screenNow.id == id;
		if (open) screenWait(id);
		const ScreenItem* at = NULL;
		for (int i = 0; open && !screenNow.fit.kind && i < screenNow.itemCount; i++) {
			const ScreenItem* item = &screenNow.items[i];
			if (item->c->type == COMP_LAYER && !item->c->if3 && item->c->scrollMaxV > item->h && item->h > 60) at = item;
		}
		fprintf(testOut, "bar window %d: open=%d kind=%d bar=%d\n", id, open, screenNow.fit.kind, at != NULL);
		fflush(testOut);
		if (!open) continue;
		tried++;
		if (!at) {
			net_close_modal(&net);
			gameFrames(1000);
			continue;
		}
		screenWhole = true; // so that all of the bar is on the screen
		gameFrames(500);
		IfaceComponent* c = at->c;
		int ox, oy, scale = screenScale(320);
		screenOrigin(320, &ox, &oy);
		int x = (at->x + at->w + 8 - ox) * 256 / scale, y0 = (at->y + 18 - oy) * 256 / scale + SCREENS_BAR_H, y1 = (at->y + at->h - 18 - oy) * 256 / scale + SCREENS_BAR_H, h = at->h;
		c->scrollY = 0;
		screenDirty = true;
		gameFrames(300);
		const long actions = actionsSent;
		barDrag(x, y0, y1 + 10);
		int down = c->scrollY;
		gameFrames(600);
		capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bar_window.bmp");
		barDrag(x, y1 - 2, y0 - 12);
		int up = c->scrollY;
		bool ok = down == c->scrollMaxV - h && up == 0 && actionsSent == actions && !menuOpen;
		fprintf(testOut, "bar window %d: most=%d down=%d up=%d scale=%d%s\n", id, c->scrollMaxV - h, down, up, scale, ok ? "" : " WRONG");
		screenTapClose();
		gameFrames(500);
		return ok;
	}
	fprintf(testOut, "bar window: %d opened, none left as on the PC\n", tried); // each has a page made to fit, with a bar of its own
	return tried > 0;
}

static bool barsMap(void) {
	tapWidget(WIDGET_TAB_MAP);
	gameFrames(400);
	tapWidget(WIDGET_WORLD_MAP);
	for (int t = 0; t < 900 && !worldMapHere; t++) gameFrames(50);
	gameFrames(1500);
	if (!worldMapHere) {
		fprintf(testOut, "bar map: page=%d screen=%d reading, result=%d\n", pageKind, screenActive(), worldMapResult);
		return false;
	}
	tap(WM_BUTTON[WM_KEY].x + 20, 10);
	gameFrames(300);
	const int x = WORLD_MAP_KEY_W - 5, lit = worldMapHighlight, mapX = worldMapX, mapY = worldMapY;
	const ScrollBar b = worldMapKeyBar();
	barDrag(x, WORLD_MAP_TOP + 2, SCREEN_H - 1);
	int down = worldMapKeyScroll;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_bar_map.bmp");
	barDrag(x, SCREEN_H - 3, 5);
	int up = worldMapKeyScroll;
	bool ok = b.most > 0 && down == b.most && up == 0 && worldMapHighlight == lit && worldMapX == mapX && worldMapY == mapY && worldMapKeyOpen;
	fprintf(testOut, "bar map key: most=%d down=%d up=%d%s\n", b.most, down, up, ok ? "" : " WRONG");
	pageCloseTap();
	return ok;
}

static bool barsTest(void) {
	overHome();
	if (gameOnBottom) swapScreens();
	bool tabs = barsTab("quests", TAB_QUESTS), music = barsTab("music", TAB_MUSIC), magic = barsTab("magic", TAB_MAGIC);
	openControls();
	bool controls = barsList("controls");
	shutControls();
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(400);
	tapWidget(WIDGET_CHAT_QUICK);
	gameFrames(500);
	fprintf(testOut, "bar quick: page=%d rows=%d\n", pageKind, quickCount());
	bool quick = pageKind == PAGE_QUICK && quickPick("General") && barsList("quick");
	pageCloseTap();
	openTab(TAB_STATS);
	gameFrames(500);
	int x, y;
	statsCell(0, 320, &x, &y);
	tap(x + 10, y + 8);
	for (int t = 0; t < 60 && !guideActive(); t++) gameFrames(100);
	bool guide = guideActive() && barsList("guide");
	net_close_modal(&net);
	gameFrames(1000);
	bool page = barsPage("hair", "iface 596", 596), rooms = barsPage("rooms", "iface 402", 402);
	bool map = barsMap(), window = barsWindow();
	fprintf(testOut, "bars quests=%d music=%d magic=%d controls=%d quick=%d guide=%d page=%d rooms=%d window=%d map=%d\n", tabs, music, magic, controls, quick, guide, page, rooms, window, map);
	return tabs && music && magic && controls && quick && guide && page && rooms && window && map;
}
