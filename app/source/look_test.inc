// Takes a picture of every tab and of the pages that open by a command, to see that they belong together.
static void lookShot(const char* name) {
	char path[96];
	panelDirty = true;
	gameFrames(700);
	snprintf(path, sizeof(path), AUTOTEST_DIR "look_%s.bmp", name);
	capture(menuOpen ? GFX_BOTTOM : panelScreen(), path);
}

static bool lookTest(void) {
	static const char* const NAMES[TAB_COUNT + 2] = {"combat", "stats", "quests", "bag", "worn", "prayer", "magic", "summon", "friends", "ignore", "clan", "options", "emotes", "music", "map", "chat"};
	overHome();
	double most = 0;
	int worst = 0;
	for (int i = 0; i < TAB_COUNT + 2; i++) {
		panelTab = i;
		panelDirty = true;
		gameFrames(1200);
		lookShot(NAMES[i]);
		u64 from = svcGetSystemTick();
		drawPanel(gfxGetFramebuffer(panelScreen(), GFX_LEFT, NULL, NULL), screenWidth(panelScreen()));
		double ms = (double)(svcGetSystemTick() - from) / CPU_TICKS_PER_MSEC;
		if (ms > most) most = ms, worst = i;
	}
	fprintf(testOut, "look slowest=%s ms=%.1f icons=%d heap_kb=%d\n", NAMES[worst], most, skinIconArtCount, (int)(mallinfo().uordblks / 1024));
	panelTab = TAB_BAG;
	int x, y;
	bagCell(0, 320, &x, &y);
	pressAndHold(KEY_TOUCH, x + 10, y + 10);
	lookShot("menu");
	closeMenu();
	overCommand("bank", 2500);
	lookShot("bank");
	net_close_modal(&net);
	gameFrames(800);
	return most < 60.0;
}

static bool readOne(const char* name, int item, const char* command, int id, int pages) {
	char shot[24];
	if (item) {
		char give[24];
		net_command(&net, "empty");
		gameFrames(700);
		snprintf(give, sizeof(give), "item %d 1", item);
		net_command(&net, give);
		gameFrames(1200);
		openTab(TAB_BAG);
		net_item_action(&net, 0, BAG_INTERFACE, item, 0);
		gameFrames(800);
	} else net_command(&net, command);
	bool open = screenWait(id);
	gameFrames(800);
	int shown = 0;
	for (int i = 0; i < pages && open; i++) {
		snprintf(shot, sizeof(shot), "read_%s%d", name, i);
		screenReport(shot, shot);
		if (screenNow.fit.kind != FIT_NONE && screenNow.right <= 320) shown++;
		if (i + 1 < pages) pressAndHold(KEY_DRIGHT, 0, 0);
		gameFrames(1500);
	}
	fprintf(testOut, "read %s open=%d shown=%d title='%s' page='%s' tall=%d small=%d\n", name, open, shown, screenNow.fit.title, screenNow.fit.number[screenNow.fit.page], screenNow.fit.tall, screenNow.fit.small);
	screenTapClose();
	gameFrames(600);
	return open && shown == pages;
}

// Opens one of each kind of book, letter and scroll.
static bool readFocusTest(void) {
	bool ok = readOne("goblin", 10999, NULL, 26, 5);
	if (!readOne("binding", 730, NULL, 49, 3)) ok = false;
	if (!readOne("castle", 4055, NULL, 27, 4)) ok = false;
	if (!readOne("knight", 11735, NULL, 220, 1)) ok = false;
	if (!readOne("king", 3206, NULL, 463, 1)) ok = false;
	if (!readOne("quest", 0, "iface 277", 277, 1)) ok = false;
	return ok;
}

static bool nativeOne(const char* name, const char* command, int id, int wantKind) {
	char shot[24];
	snprintf(shot, sizeof(shot), "page_%s", name);
	net_command(&net, command);
	bool open = screenWait(id);
	if (id == 396 && net.invCount < NET_MAX_INVS) { // as the server fills it in a house
		static const int FURNITURE[8] = {8309, 8313, 8310, 8314, 8311, 8315, 8312, -1};
		NetInv* inv = &net.invs[net.invCount++];
		memset(inv, 0, sizeof(*inv));
		inv->hash = 396 << 16 | 132;
		static int32_t kinds[8], amounts[8];
		inv->items = kinds;
		inv->amounts = amounts;
		inv->count = inv->room = 8;
		for (int i = 0; i < 8; i++) kinds[i] = FURNITURE[i], amounts[i] = 1;
		screenDirty = true;
	}
	gameFrames(2500);
	screenReport(shot, shot);
	int kind = screenNow.fit.kind, most = screenNow.fit.most, presses = 0, small = 0, moved = 0;
	double ms = screenDrawMs, scrollMs = 0;
	for (int i = 0; i < screenNow.itemCount; i++) {
		const ScreenItem* at = &screenNow.items[i];
		if (at->x >= 320 || at->y >= 218 || at->right <= at->left) continue;
		presses++;
		if (at->w < 26 || at->h < 26) small++;
	}
	if (most > 0) {
		int before = screenNow.fit.scroll;
		for (int y = 200; y >= 60; y -= 5) {
			handleInput(y == 200 ? KEY_TOUCH : 0, KEY_TOUCH, (touchPosition){150, (u16)y}, NO_PAD);
			frameTick(16.7, testScene);
			if (y < 180 && screenDrawMs > scrollMs) scrollMs = screenDrawMs;
		}
		handleInput(0, 0, NO_TOUCH, NO_PAD);
		gameFrames(300);
		moved = screenNow.fit.scroll - before;
		if (moved == 0) for (int i = 0; i < 12; i++) pressAndHold(KEY_DDOWN, 0, 0);
		gameFrames(300);
		moved = screenNow.fit.scroll - before;
		snprintf(shot, sizeof(shot), "page_%s_down", name);
		screenReport(shot, shot);
	}
	bool ok = open && kind == wantKind && screenNow.right <= 320 && (most == 0 || moved > 0);
	fprintf(testOut, "page %s open=%d kind=%d presses=%d small=%d most=%d moved=%d draw_ms=%.1f scroll_ms=%.1f title='%s' ok=%d\n", name, open, kind, presses, small, most, moved, ms, scrollMs, screenNow.fit.title, ok);
	screenTapClose();
	gameFrames(800);
	if (id == 396) for (int i = 0; i < net.invCount; i++) if (net.invs[i].hash == (396 << 16 | 132)) {
		net.invs[i] = net.invs[--net.invCount];
		memset(&net.invs[net.invCount], 0, sizeof(NetInv)); // its room is not from the heap
	}
	return ok;
}

#define RARE_CHEST_SHUT 26193
#define RARE_CHEST_OPEN 2418

static bool rareLoc(const char* does, bool chest) {
	for (int i = 0; i < pickCount; i++) {
		const LocDef* d = pickList[i].def;
		if (pickList[i].hidden || (pickList[i].id == RARE_CHEST_SHUT || pickList[i].id == RARE_CHEST_OPEN) != chest) continue; // hidden is gone, as after opening
		for (int k = 0; d && k < 5; k++) if (d->ops[k] && strcasecmp(d->ops[k], does) == 0) {
			net_loc_action(&net, k, pickList[i].id, (net.zoneX - 6) * 8 + pickList[i].tileX, (net.zoneY - 6) * 8 + pickList[i].tileY);
			return true;
		}
	}
	return false;
}

static bool rareChoose(const char* words) {
	if (!screenTap(words)) return false;
	gameFrames(2500);
	return true;
}

// The windows that are seldom met. Two are used as a player would, since they are empty until then.
static bool rareFocusTest(void) {
	static const struct { const char *name, *command; int id, kind; } PAGES[] = {
		{"bars", "iface 28", 28, FIT_LIST}, {"tools", "iface 125", 125, FIT_LIST}, {"lamp", "iface 134", 134, FIT_LIST}, {"slayer", "iface 163", 163, FIT_LIST},
		{"assist", "iface 301", 301, FIT_LIST}, {"runes", "iface 619", 619, FIT_LIST}, {"history", "iface 643", 643, FIT_LIST}, {"elnock", "iface 540", 540, FIT_LIST},
		{"hunters", "iface 654", 654, FIT_LIST}, {"star", "iface 787", 787, FIT_LIST}, {"rings", "iface 734", 734, FIT_MAP}, {"dummies", "iface 412", 412, FIT_MAP},
		{"boat", "iface 52", 52, FIT_MAP}, {"reward", "iface 364", 364, FIT_MAP}, {"exguide", "iface 106", 106, FIT_MAP}, {"stats", "iface 523", 523, FIT_LIST}, {"notes", "iface 101", 101, FIT_PAPER},
	};
	bool ok = true;
	for (size_t i = 0; i < sizeof(PAGES) / sizeof(PAGES[0]); i++) if (!nativeOne(PAGES[i].name, PAGES[i].command, PAGES[i].id, PAGES[i].kind)) ok = false;
	static const char* const SETUP[] = {"empty", "item 995 100", "item 1511 3", "item 4151 1", "tele 3093 3241 0"};
	testCommands(SETUP, 5);
	gameFrames(9000);
	bool found = rareLoc("Deposit", false), box = found && screenWait(11);
	gameFrames(1500);
	screenReport("deposit", "page_deposit");
	int before = bagTotal(4151);
	bool chose = box && rareChoose("Deposit");
	int left = bagTotal(4151) + bagTotal(1511) + bagTotal(995);
	screenReport("deposited", "page_deposited");
	fprintf(testOut, "rare box found=%d open=%d chose=%d whip=%d left=%d of 104\n", found, box, chose, before, left);
	if (!box || !chose || left >= 104) ok = false;
	screenTapClose();
	static const char* const AGAIN[] = {"empty", "item 1511 3", "item 4151 1", "tele 3055 3376 0"};
	testCommands(AGAIN, 4);
	gameFrames(9000);
	if (rareLoc("Open", true)) gameFrames(4000);
	found = rareLoc("Deposit", true);
	bool chest = false;
	for (int t = 0; found && !chest && t < 4; t++) chest = screenWait(647); // it can be a walk round to it
	gameFrames(1500);
	screenReport("chest", "page_chest");
	screenShown = SCREENS_SIDE;
	screenDirty = true;
	gameFrames(1500);
	screenReport("chest bag", "page_chest_bag");
	chose = chest && rareChoose("Deposit");
	left = bagTotal(4151) + bagTotal(1511);
	screenShown = SCREENS_MAIN;
	screenDirty = true;
	gameFrames(1500);
	screenReport("chest after", "page_chest_after");
	fprintf(testOut, "rare chest found=%d open=%d chose=%d left=%d of 4\n", found, chest, chose, left);
	if (!chest || !chose || left >= 4) ok = false;
	screenTapClose();
	gameFrames(800);
	return ok;
}

// Opens one of each kind of page made from the original's windows.
static bool nativeFocusTest(void) {
	static const struct { const char *name, *command; int id, kind; } PAGES[] = {
		{"build", "iface 396", 396, FIT_LIST}, {"map", "iface 575", 575, FIT_MAP}, {"death", "iface 153", 153, FIT_LIST}, {"altars", "iface 780", 780, FIT_MAP}, {"canoe", "iface 53", 53, FIT_MAP},
		{"clothes", "iface 591", 591, FIT_LIST}, {"hair", "iface 596", 596, FIT_LIST}, {"skin", "iface 205", 205, FIT_LIST}, {"pin", "iface 13", 13, FIT_DIALS},
		{"lock", "iface 298", 298, FIT_DIALS}, {"wild", "iface 382", 382, FIT_LIST}, {"rooms", "iface 402", 402, FIT_LIST}, {"bench", "iface 397", 397, FIT_LIST}, {"shop", "iface 491", 491, FIT_LIST}, {"grave", "iface 652", 652, FIT_LIST},
		{"warn", "iface 583", 583, FIT_LIST}, {"tablets", "iface 400", 400, FIT_LIST}, {"guild", "iface 732", 732, FIT_LIST}, {"cert", "iface 440", 440, FIT_PAPER},
	};
	bool ok = true;
	net_command(&net, "tele 3243 3235 0"); // the server only opens the canoe map near a station
	gameFrames(8000);
	for (size_t i = 0; i < sizeof(PAGES) / sizeof(PAGES[0]); i++) if (!nativeOne(PAGES[i].name, PAGES[i].command, PAGES[i].id, PAGES[i].kind)) ok = false;
	return ok;
}

static bool rowsOne(const char* name, const char* command, int id, const char* choice, int button, int down) {
	char shot[24];
	net_command(&net, command);
	bool open = screenWait(id);
	paperMove(down);
	gameFrames(500);
	snprintf(shot, sizeof(shot), "rows_%s", name);
	screenReport(shot, shot);
	int x, y;
	bool there = open && screenFind(choice, &x, &y);
	int count = there ? screenEntriesAt(x, y, 320) : 0;
	int component = count > 0 ? screenEntries[0].component & 0xFFFF : -1;
	long sent = net.buttonsSent;
	if (there) tap(x, y);
	gameFrames(1200);
	bool pressed = net.buttonsSent == sent + 1;
	snprintf(shot, sizeof(shot), "rows_%s_after", name);
	screenReport(shot, shot);
	bool ok = open && there && count == 1 && component == button && pressed && screenNow.right <= 320;
	fprintf(testOut, "rows %s open=%d found=%d choices=%d button=%d pressed=%d draw_ms=%.1f after=%d ok=%d\n", name, open, there, count, component, pressed, screenDrawMs, screenNow.id, ok);
	return ok;
}

// The windows that are a table of things to choose: each card has one thing to press, and it is the right one.
static bool rowsFocusTest(void) {
	bool shop = rowsOne("shop", "iface 491", 491, "Choose Penance Fighter hat", 111, 200);
	long sent = net.buttonsSent;
	bool accepted = shop && screenTap("Accept");
	gameFrames(500);
	accepted = accepted && net.buttonsSent == sent + 1;
	screenTapClose();
	gameFrames(800);
	bool games = rowsOne("games", "iface 402", 402, "Build Games room", 167, 280);
	net_close_modal(&net);
	gameFrames(1000);
	bool stairs = rowsOne("stairs", "iface 402", 402, "Build Dungeon - Stairs", 179, 900);
	net_close_modal(&net);
	gameFrames(1000);
	bool bench = rowsOne("bench", "iface 397", 397, "Choose Beer Barrels", 113, 0);
	screenTapClose();
	fprintf(testOut, "rows shop=%d accepted=%d games=%d stairs=%d bench=%d\n", shop, accepted, games, stairs, bench);
	return shop && accepted && games && stairs && bench;
}
