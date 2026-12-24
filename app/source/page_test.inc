// Focus tests for the world map, quick chat, the clan setup, the restart countdown and the pages in market.inc.

static void pageButtonTap(int which) {
	tap(4 + which * (PAGE_BUTTON_W + 4) + PAGE_BUTTON_W / 2, PAGE_BUTTON_Y + 8);
	gameFrames(500);
}

static void pageCloseTap(void) {
	tap(320 - CLOSE_W / 2 - 2, 10);
	for (int t = 0; t < 40 && pageKind != PAGE_NONE; t++) gameFrames(100);
	gameFrames(500);
}

static bool menuPick(const char* verb) {
	for (int i = 0; menuOpen && i < menuCount; i++) {
		if (strncmp(menuEntries[i].label, verb, strlen(verb)) != 0) continue;
		const MenuEntry e = menuEntries[i];
		closeMenu();
		runPage(&e);
		gameFrames(1500);
		return true;
	}
	fprintf(testOut, "  no option '%s' (menu open=%d)\n", verb, menuOpen);
	if (menuOpen) closeMenu();
	return false;
}

static bool rebootTest(void) {
	overHome();
	overCommand("ov update 200", 1500);
	int first = net_reboot_seconds(&net);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_reboot.bmp");
	gameFrames(5000);
	int second = net_reboot_seconds(&net);
	bool counts = first >= 117 && first <= 120 && first - second >= 4 && first - second <= 7;
	overCommand("ov update 0", 1500);
	bool gone = net_reboot_seconds(&net) <= 0 && !net.rebooting;
	fprintf(testOut, "reboot %d->%d gone=%d\n", first, second, gone);
	return counts && gone;
}

static bool worldMapTest(void) {
	overHome();
	openTab(TAB_MAP);
	gameFrames(400);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_wm_tab.bmp");
	remove(WORLD_MAP_FILE);
	bool ok = true;
	unsigned long before = linearSpaceFree() >> 10;
	struct mallinfo heap = mallinfo();
	int heapBefore = heap.uordblks >> 10;
	for (int round = 0; round < 2; round++) {
		u32 began = (u32)nowMs();
		tapWidget(WIDGET_WORLD_MAP);
		for (int t = 0; t < 900 && !worldMapHere; t++) gameFrames(50);
		u32 took = (u32)nowMs() - began;
		gameFrames(1500);
		heap = mallinfo();
		fprintf(testOut, "worldmap round=%d open=%d read=%d rc=%d ms=%lu heap_kb=%d->%d stale=%d at=%d,%d\n", round, worldMapOpen(), worldMapHere, worldMapResult, (unsigned long)took, heapBefore, (int)(heap.uordblks >> 10), worldMapStale, worldMapX, worldMapY);
		fflush(testOut);
		if (!worldMapHere) return false;
		ok = ok && worldMapX == net_world_x(&net) && worldMapY == net_world_y(&net);
		pageShot(round ? AUTOTEST_DIR "autotest_wm_again.bmp" : AUTOTEST_DIR "autotest_wm_first.bmp");
		if (round == 0) {
			pageCloseTap();
			bool freed = pageKind == PAGE_NONE && !worldMapInUse() && net.rootInterface == 548;
			fprintf(testOut, "worldmap closed freed=%d root=%d\n", freed, net.rootInterface);
			ok = ok && freed;
		}
	}
	// The slowest drawing, with everything new.
	double slowest = 0;
	for (int z = 0; z < WORLDMAP_ZOOMS; z++) {
		worldMapSetZoom(z);
		double t0 = nowMs();
		gameFrames(16);
		if (nowMs() - t0 > slowest) slowest = nowMs() - t0;
		for (int t = 0; t < 60 && worldMapStale; t++) gameFrames(30);
		char path[96];
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_wm_zoom%d.bmp", z);
		pageShot(path);
	}
	worldMapSetZoom(2);
	gameFrames(500);
	int x = worldMapX;
	worldMapPan(200, 0);
	gameFrames(500);
	bool panned = worldMapX > x + 40;
	tap(WM_BUTTON[WM_KEY].x + 20, 10);
	gameFrames(300);
	tap(40, WORLD_MAP_TOP + 5 * WORLD_MAP_KEY_H + 8);
	gameFrames(700);
	bool lit = worldMapKeyOpen && worldMapHighlight == 5;
	pageShot(AUTOTEST_DIR "autotest_wm_key.bmp");
	tap(WM_BUTTON[WM_KEY].x + 20, 10);
	testKeyboardText = "varrock";
	tap(WM_BUTTON[WM_FIND].x + 20, 10);
	gameFrames(900);
	bool found = worldMapMarkX && abs(worldMapX - 3213) < 60 && abs(worldMapY - 3428) < 90;
	pageShot(AUTOTEST_DIR "autotest_wm_find.bmp");
	fprintf(testOut, "worldmap find='%s' at=%d,%d\n", worldMapNote, worldMapX, worldMapY);
	tap(WM_BUTTON[WM_ME].x + 16, 10);
	gameFrames(500);
	bool me = worldMapX == net_world_x(&net) && worldMapY == net_world_y(&net);
	wideShot(AUTOTEST_DIR "autotest_wm_wide.bmp");
	pageCloseTap();
	tapWidget(WIDGET_WORLD_MAP); // and closed while it is still being read
	for (int t = 0; t < 100 && pageKind != PAGE_MAP; t++) gameFrames(16);
	pageCloseTap();
	for (int t = 0; t < 100 && worldMapInUse(); t++) gameFrames(100);
	overCommand("tele 3165 3487 0", 6000);
	heap = mallinfo();
	bool after = mapVisible() && !worldMapInUse() && pageKind == PAGE_NONE;
	fprintf(testOut, "worldmap panned=%d key=%d found=%d me=%d after=%d frame_ms_max=%.0f heap_kb=%d linear_kb=%lu->%lu damage=%ld\n", panned, lit, found, me, after, slowest, (int)(heap.uordblks >> 10), before, (unsigned long)(linearSpaceFree() >> 10), meshCorrupt);
	return ok && panned && lit && found && me && after && meshCorrupt == 0;
}

static bool quickPick(const char* text) {
	for (int i = 0; i < quickCount(); i++) {
		const char* row = quickItems ? findNames + findItems[findResults[i]].name : quickRows[i].text;
		if (strncasecmp(row, text, strlen(text)) != 0) continue;
		scrollList(&pageScroll, i * QC_ROW_H, PAGE_BOTTOM - PAGE_TOP, quickTotal(320));
		gameFrames(300);
		tap(80, PAGE_TOP + i * QC_ROW_H - pageScroll + QC_ROW_H / 2);
		gameFrames(500);
		return true;
	}
	fprintf(testOut, "  quick: no row '%s' in '%s' (%d rows)\n", text, quickTitle, quickCount());
	return false;
}

static bool quickHeard(int kind, const char* text) {
	for (int t = 0; t < 40 && !chatHas(kind, text); t++) gameFrames(100);
	bool heard = chatHas(kind, text);
	long last = net.chatVersion - 1;
	fprintf(testOut, "  quick '%s' heard=%d closed=%d last='%s'\n", text, heard, pageKind == PAGE_NONE, last >= 0 ? net.chat[last % NET_CHAT_LINES].text : "");
	gameFrames(1300);
	return heard && pageKind == PAGE_NONE;
}

static void quickFind(const char* text) {
	tapWidget(WIDGET_CHAT_QUICK);
	gameFrames(500);
	testKeyboardText = text;
	pageButtonTap(1);
}

static bool quickTest(void) {
	overHome();
	overCommand("max", 800);
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(400);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_qc_tab.bmp");
	tapWidget(WIDGET_CHAT_QUICK);
	gameFrames(500);
	bool open = pageKind == PAGE_QUICK && quickCount() > 3;
	pageShot(AUTOTEST_DIR "autotest_qc_root.bmp");
	for (int i = 0; i < quickRowCount; i++) fprintf(testOut, "  root %d '%s' kind=%d\n", i, quickRows[i].text, quickRows[i].kind);
	bool deeper = quickPick("Group events") && quickPick("Combat minigames");
	pageShot(AUTOTEST_DIR "autotest_qc_group.bmp");
	pageButtonTap(0);
	deeper = deeper && quickDepth == 2;
	pageButtonTap(0);
	deeper = deeper && quickDepth == 1;
	pageButtonTap(0);
	deeper = deeper && pageKind == PAGE_NONE;
	quickFind("agility level");
	pageShot(AUTOTEST_DIR "autotest_qc_find.bmp");
	bool level = quickPick("My Agility level") && quickHeard(NET_CHAT_PUBLIC, "Agility level is 99");
	quickFind("please fish me");
	bool choice = quickPick("Would you please fish");
	pageShot(AUTOTEST_DIR "autotest_qc_choice.bmp");
	char first[QC_TEXT] = "?";
	if (quickRowCount > 1) snprintf(first, sizeof(first), "%s", quickRows[1].text);
	choice = choice && quickPick(first) && quickHeard(NET_CHAT_PUBLIC, first);
	quickFind("please smith me");
	bool two = quickPick("Would you please smith") && quickCount() > 0;
	snprintf(first, sizeof(first), "%s", two ? quickRows[0].text : "?");
	two = two && quickPick(first) && quickCount() > 0 && pageKind == PAGE_QUICK;
	snprintf(first, sizeof(first), "%s", two ? quickRows[0].text : "?");
	two = two && quickPick(first) && quickHeard(NET_CHAT_PUBLIC, first);
	for (int t = 0; t < 300 && !findReady(); t++) gameFrames(100);
	testKeyboardNext = "yew log";
	quickFind("where can i get item");
	bool item = quickPick("Where can I get");
	pageShot(AUTOTEST_DIR "autotest_qc_item.bmp");
	item = item && quickPick("Yew logs") && quickHeard(NET_CHAT_PUBLIC, "ew logs");
	fprintf(testOut, "quick open=%d deeper=%d level=%d choice=%d two=%d item=%d connected=%d\n", open, deeper, level, choice, two, item, net.connected);
	return open && deeper && level && choice && two && item && net.connected;
}

static void clanRowTap(int row) {
	scrollList(&pageScroll, row * CLAN_ROW_H - 40, PAGE_BOTTOM - PAGE_TOP, clanTotal(320));
	gameFrames(300);
	tap(100, PAGE_TOP + row * CLAN_ROW_H - pageScroll + 12);
	gameFrames(300);
}

static bool clanText(int row, const char* want) {
	char text[48];
	pageText(CLAN_SETUP_SCREEN << 16 | CLAN_SETTING[row].component, text, sizeof(text));
	fprintf(testOut, "  clan %s = '%s'\n", CLAN_SETTING[row].name, text);
	return strcasecmp(text, want) == 0;
}

// Needs the other player in the "clanpal" test at the same time.
static bool clanTest(void) {
	const uint64_t PAL = net_name_key("azatest2");
	overHome();
	openTab(TAB_FRIENDS);
	gameFrames(400);
	bool friendly = false;
	for (int i = 0; i < net.friendCount; i++) if (net.friends[i].key == PAL) friendly = true;
	if (!friendly) {
		testKeyboardText = "azatest2";
		tapWidget(WIDGET_SOCIAL_ADD);
		gameFrames(1500);
	}
	openTab(TAB_CLAN);
	gameFrames(400);
	tapWidget(WIDGET_CLAN_SETUP);
	bool open = pageWait(PAGE_CLAN);
	clanRowTap(0);
	testKeyboardText = "test clan";
	bool named = menuPick("Set the name");
	for (int t = 0; t < 30 && !(named = clanText(0, "Test Clan") || clanText(0, "Test clan")); t++) gameFrames(200);
	static const char* const WANT[] = {"", "Any friends", "Recruit+", "Captain+", "No-one"};
	bool set = true;
	for (int i = 1; i < CLAN_SETTINGS; i++) {
		clanRowTap(i);
		if (i == 3) capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_clan_menu.bmp");
		set = menuPick(WANT[i]) && set;
		set = clanText(i, WANT[i]) && set;
	}
	int row = -1;
	for (int i = 0; i < clanFriendCount; i++) if (net.friends[clanFriends[i]].key == PAL) row = CLAN_SETTINGS + 1 + i;
	bool ranked = false;
	if (row >= 0) {
		clanRowTap(row);
		menuPick("Sergeant");
		for (int i = 0; i < net.friendCount; i++) if (net.friends[i].key == PAL) ranked = net.friends[i].rank == 3;
	}
	pageShot(AUTOTEST_DIR "autotest_clan_setup.bmp");
	pageCloseTap();
	bool closed = pageKind == PAGE_NONE;
	fprintf(testOut, "clan open=%d named=%d set=%d ranked=%d closed=%d\n", open, named, set, ranked, closed);
	fflush(testOut);
	openTab(TAB_CLAN);
	testKeyboardText = "cwalk1";
	tapWidget(WIDGET_SOCIAL_ADD);
	for (int t = 0; t < 60 && !net.clanName; t++) gameFrames(100);
	bool joined = net.clanName != 0;
	tapWidget(WIDGET_CLAN_LOOT);
	gameFrames(1200);
	bool loot = lootShareOn();
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_clan_tab.bmp");
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(300);
	tapWidget(WIDGET_CHAT_QUICK);
	gameFrames(400);
	pageButtonTap(3);
	testKeyboardText = "agility level";
	pageButtonTap(1);
	bool said = quickPick("My Agility level") && quickHeard(NET_CHAT_CLAN, "Agility level is");
	openTab(TAB_CLAN);
	bool here = false;
	for (int t = 0; t < 900 && !here; t++) {
		gameFrames(100);
		for (int i = 0; i < net.clanCount; i++) if (net.clan[i].key == PAL) here = true;
	}
	gameFrames(1500);
	bool kicked = false;
	for (int i = 0; i < socialCount; i++) if (socialRows[i].key == PAL) {
		tap(100, QUEST_LIST_TOP + i * QUEST_ROW_H + 6);
		gameFrames(400);
		tapWidget(WIDGET_CLAN_KICK);
		break;
	}
	for (int t = 0; t < 60 && here && !kicked; t++) {
		gameFrames(100);
		kicked = true;
		for (int i = 0; i < net.clanCount; i++) if (net.clan[i].key == PAL) kicked = false;
	}
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_clan_kicked.bmp");
	if (loot) tapWidget(WIDGET_CLAN_LOOT);
	gameFrames(800);
	fprintf(testOut, "clan joined=%d loot=%d said=%d here=%d kicked=%d rank=%d min=%d note='%s'\n", joined, loot, said, here, kicked, net_clan_rank(&net), net.clanMinKick, socialNote);
	net_clan_join(&net, 0);
	gameFrames(800);
	return open && named && set && ranked && closed && joined && loot && said && here && kicked;
}

static bool clanPalTest(void) {
	const uint64_t OWNER = net_name_key("cwalk1");
	overCommand("ov plain", 800); // the server lets nobody put an administrator out
	openTab(TAB_FRIENDS);
	testKeyboardText = "cwalk1";
	tapWidget(WIDGET_SOCIAL_ADD);
	openTab(TAB_CLAN);
	bool in = false, out = false;
	for (int t = 0; t < 45 && !in; t++) {
		net_clan_join(&net, OWNER);
		for (int i = 0; i < 20 && !in; i++) {
			gameFrames(100);
			in = net.clanName != 0;
		}
	}
	for (int t = 0; t < 600 && net_clan_rank(&net) != 3; t++) gameFrames(100);
	int rank = net_clan_rank(&net);
	tapWidget(WIDGET_CLAN_KICK); // as a sergeant, not allowed
	gameFrames(300);
	bool refused = strstr(socialNote, "may not") != NULL;
	for (int t = 0; t < 600 && in && !out; t++) {
		gameFrames(100);
		out = net.clanName == 0;
	}
	fprintf(testOut, "clanpal in=%d rank=%d refused=%d out=%d\n", in, rank, refused, out);
	return in && rank == 3 && refused && out;
}

static void marketTap(int row) {
	int x, y;
	scrollList(&pageScroll, row / LIST_COLUMNS * LIST_CELL_H, PAGE_BOTTOM - PAGE_TOP, listTotal(marketCount));
	gameFrames(300);
	listCell(row, 320, &x, &y);
	tap(x + 60, y + 18);
	gameFrames(500);
}

static bool marketTest(void) {
	// Bronze (l): what goes in and comes out is read from the table.
	static const char* const SETUP[] = {"empty", "tele 3165 3487 0"};
	testCommands(SETUP, 2);
	gameFrames(6000);
	const u16* set = ITEM_SETS[0];
	int parts = 0;
	for (int i = 1; i <= SET_PARTS; i++) if (set[i]) {
		char line[32];
		snprintf(line, sizeof(line), "item %d 1", set[i]);
		overCommand(line, 700);
		parts++;
	}
	overCommand("ov sets", 500);
	bool open = pageWait(PAGE_SETS) && marketCount == ITEM_SET_COUNT && marketRows[0].ready && !marketRows[1].ready;
	pageShot(AUTOTEST_DIR "autotest_sets.bmp");
	marketTap(0);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_sets_menu.bmp");
	bool made = menuPick("Exchange") && bagCount(set[0]) == 1 && bagCount(set[1]) == 0;
	int last = ITEM_SET_COUNT - 1;
	marketTap(last);
	char before[128];
	snprintf(before, sizeof(before), "%s", net.lastMessage);
	menuPick("Components");
	bool told = strcmp(before, net.lastMessage) != 0;
	fprintf(testOut, "  sets components '%.100s'\n", net.lastMessage);
	pageButtonTap(1);
	bool inBag = marketCount == 1 && marketRows[0].item == set[0];
	pageShot(AUTOTEST_DIR "autotest_sets_bag.bmp");
	marketTap(0);
	bool split = menuPick("Exchange") && bagCount(set[0]) == 0;
	for (int i = 1; i <= parts; i++) split = split && bagCount(set[i]) >= 1;
	pageCloseTap();
	bool closed = pageKind == PAGE_NONE;
	fprintf(testOut, "sets open=%d rows=%d made=%d told=%d in_bag=%d split=%d closed=%d\n", open, marketCount, made, told, inBag, split, closed);

	bool guides = true;
	for (int g = 0; g < 5; g++) {
		char line[96];
		snprintf(line, sizeof(line), "ov guide %d", g);
		overCommand(line, 500);
		bool here = pageWait(PAGE_GUIDE);
		int prices = 0;
		for (int i = 0; i < marketCount; i++) if (strpbrk(marketRows[i].note, "0123456789")) prices++;
		snprintf(line, sizeof(line), AUTOTEST_DIR "autotest_guide%d.bmp", g);
		pageShot(line);
		snprintf(before, sizeof(before), "%s", net.lastMessage);
		marketTap(marketCount - 1);
		gameFrames(1000);
		bool examined = strcmp(before, net.lastMessage) != 0;
		fprintf(testOut, "  guide %d open=%d which=%d rows=%d prices=%d examined=%d '%.70s'\n", g, here, marketGuide, marketCount, prices, examined, net.lastMessage);
		guides = guides && here && marketGuide == g && prices == marketCount && marketCount > 0 && examined;
		pageCloseTap();
	}
	return open && made && told && inBag && split && closed && guides;
}

static bool collectTest(void) {
	const int LOGS = 1511;
	static const char* const SETUP[] = {"empty", "item 1511 3", "item 995 1000", "tele 3165 3486 0"};
	testCommands(SETUP, 4);
	gameFrames(6000);
	overCommand("ov ge", 500);
	if (!pageWait(PAGE_EXCHANGE)) return false;
	for (int i = 0; i < NET_OFFERS; i++) if (net.offers[i].state) geEmpty(i);
	geTap("Sell", 0);
	int x, y, row = -1;
	for (int i = 0; i < geListCount(); i++) if (bagItemAt(geBagSlots[i]) == LOGS && row < 0) row = i;
	listCell(row, 320, &x, &y);
	tap(x + 60, y + 18);
	gameFrames(1800);
	geTap("All", 0);
	testKeyboardText = "9000";
	geTap("Other", 1);
	gameFrames(800);
	geTap("Confirm", 0);
	int slot = geOfferOf(LOGS, true);
	if (slot < 0) return false;
	geTapSlot(slot);
	geTap("Abort", 0);
	gameFrames(800);
	pageCloseTap();
	overCommand("ov collect", 500);
	bool open = pageWait(PAGE_COLLECT) && marketCount == 1 && marketRows[0].item == LOGS;
	pageShot(AUTOTEST_DIR "autotest_collect.bmp");
	marketTap(0);
	bool noted = menuPick("Collect notes of") && bagCount(LOGS + 1) == 3;
	bool empty = marketCount == 0;
	pageShot(AUTOTEST_DIR "autotest_collect_none.bmp");
	pageCloseTap();
	fprintf(testOut, "collect open=%d noted=%d empty=%d closed=%d logs=%d notes=%d\n", open, noted, empty, pageKind == PAGE_NONE, bagCount(LOGS), bagCount(LOGS + 1));
	return open && noted && empty && pageKind == PAGE_NONE;
}

static bool sawBoltTest(void) {
	static const char* const SETUP[] = {"empty", "max", "item 1511 6", "item 1521 3", "item 6332 1", "item 995 5000", "item 9337 25", "item 564 5", "item 555 5", "item 558 5", "item 9342 10", "tele 3222 3218 0"};
	testCommands(SETUP, 12);
	gameFrames(5000);
	int money = bagCount(995);
	overCommand("ov page 403", 500);
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("saw");
	bool one = makeOne("plank", MAKE_1, 960, 1);
	overCommand("ov page 403", 500);
	pageWait(PAGE_MAKE);
	bool five = makeOne("planks", 1, 960, 5);
	overCommand("ov page 403", 500);
	pageWait(PAGE_MAKE);
	bool all = makeOne("oak planks", MAKE_ALL, 8778, 3);
	overCommand("ov page 403", 500);
	pageWait(PAGE_MAKE);
	testKeyboardText = "1";
	bool typed = makeOne("mahogany plank", MAKE_X, 8782, 1);
	int paid = money - bagCount(995);
	fprintf(testOut, "saw one=%d five=%d all=%d typed=%d paid=%d\n", one, five, all, typed, paid);
	fflush(testOut);
	overCommand("ov page 432", 500);
	if (!pageWait(PAGE_MAKE)) return false;
	makeReport("bolts");
	int x, y, row = makeFind(9240);
	bool ready = makeReady[row] && !makeReady[makeFind(9245)];
	makePlace(row, &x, &y);
	tap(x, y);
	for (int t = 0; t < 50 && bagCount(9240) < 10; t++) gameFrames(100);
	bool bolts = bagCount(9240) == 10 && bagCount(9337) == 15 && bagCount(564) == 4 && bagCount(555) == 4 && bagCount(558) == 4;
	fprintf(testOut, "bolts ready=%d made=%d (%d) left=%d runes=%d,%d,%d open=%d\n", ready, bolts, bagCount(9240), bagCount(9337), bagCount(564), bagCount(555), bagCount(558), pageKind);
	if (pageKind != PAGE_NONE) pageCloseTap();
	return one && five && all && typed && paid == 6 * 100 + 3 * 250 + 1500 && ready && bolts;
}

// ---- the small map ----

#define TEAM_CAPE 4315

static void mapShot(const char* name) {
	char path[96];
	panelTab = TAB_MAP;
	panelDirty = true;
	gameFrames(400);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_map_%s.bmp", name);
	pageShot(path);
	fprintf(testOut, "  map %s floor=%d symbols=%d of %d kinds=%d dots item=%d npc=%d player=%d friend=%d team=%d clan=%d packed_kb=%u\n", name, minimapFloor, mapSymbolsShown, minimap.iconCount, minimap.kindCount,
		mapDotsShown[DOT_ITEM], mapDotsShown[DOT_NPC], mapDotsShown[DOT_PLAYER], mapDotsShown[DOT_FRIEND], mapDotsShown[DOT_TEAM], mapDotsShown[DOT_CLAN], (unsigned)(minimap.packedSize >> 10));
	fflush(testOut);
}

static void wearFromBag(int item) {
	char line[32];
	overCommand("empty", 800);
	snprintf(line, sizeof(line), "item %d 1", item);
	overCommand(line, 900);
	openTab(TAB_BAG);
	gameFrames(400);
	int slot = findInBag(item);
	if (slot >= 0) tapSlot(slot);
	gameFrames(1500);
}

static bool mapIconsTest(void) {
	overHome();
	overCommand("empty", 800);
	mapShot("home");
	bool symbols = mapSymbolsShown >= 5 && mapSymbolCount == WORLDMAP_FUNCTIONS && mapDotsShown[DOT_NPC] > 0;
	yaw += 0.8f;
	mapShot("turned");
	yaw -= 0.8f;
	wideShot(AUTOTEST_DIR "autotest_map_wide.bmp");
	// Drawing it all, at worst.
	u8* scratch = malloc(320 * 240 * 3); // not static, since that would take memory from the graphics
	if (!scratch) return false;
	u64 tick = svcGetSystemTick();
	for (int i = 0; i < 20; i++) drawMap(scratch, 320);
	double all = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC / 20;
	tick = svcGetSystemTick();
	for (int i = 0; i < 20; i++) drawMapMarks(scratch, 320);
	double marks = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC / 20;
	tick = svcGetSystemTick();
	minimap_unpack(&minimap, 0, mapImage);
	double unpack = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	free(scratch);

	overCommand("item 1931 1", 900);
	openTab(TAB_BAG);
	int slot = findInBag(1931);
	if (slot >= 0) chooseFromBag(slot, ENTRY_ITEM, 4);
	gameFrames(1500);
	panelTab = TAB_MAP;
	tap(MAP_CENTRE_X + 24, MAP_CENTRE_Y - 16);
	gameFrames(300);
	bool flag = walkFlagX >= 0;
	mapShot("flag");
	bool item = mapDotsShown[DOT_ITEM] > 0;

	// Another floor of the same area, for which no map is built.
	long rebuilds = net.rebuilds, swaps = mapSwaps + mapPauses;
	overCommand("tele 3208 3219 2", 3000);
	mapShot("upstairs");
	bool up = minimapFloor == 2 && mapSymbolsShown >= 1 && mapSymbolsShown < 8;
	overCommand("tele 3222 3218 0", 3000);
	mapShot("back");
	bool down = minimapFloor == 0 && mapSymbolsShown >= 5;
	fprintf(testOut, "mapicons upstairs=%d back=%d rebuilds=%ld builds=%ld\n", up, down, net.rebuilds - rebuilds, mapSwaps + mapPauses - swaps);
	overCommand("tele 3213 3428 0", 7000);
	mapShot("varrock");
	bool there = mapSymbolsShown >= 5;
	// Over the edge of an area on foot, while the old map is still shown with its offset.
	overCommand("tele 3253 3428 0", 900);
	bool shifted = mapThread != NULL && mapShiftX != 0;
	mapShot("moving");
	int before = mapSymbolsShown;
	bool kept = shifted && before > 0;
	gameFrames(12000);
	kept = kept && mapThread == NULL && mapShiftX == 0;
	mapShot("moved");
	kept = kept && mapSymbolsShown == before && meshCorrupt == 0;
	fprintf(testOut, "mapicons symbols=%d flag=%d item=%d up=%d down=%d there=%d kept=%d draw_ms=%.1f marks_ms=%.1f unpack_ms=%.1f linear_kb=%lu\n", symbols, flag, item, up, down, there, kept, all, marks, unpack, (unsigned long)(linearSpaceFree() >> 10));
	return symbols && flag && item && up && down && there && kept;
}

// The kind of dot one player gets, since bots may be about as well, some of them in team capes.
static int dotOf(uint64_t key) {
	for (int i = 0; i < net.playerCount; i++) {
		const NetLook* l = &net.looks[net.players[i].index];
		if (l->valid && net_name_key(l->name) == key) return playerDot(&net.players[i], teamOf(&net.looks[NET_SELF_ID]));
	}
	return -1;
}

// Needs the other player in the "mapteam" test at the same time.
static bool mapDotsTest(void) {
	const uint64_t PAL = net_name_key("azatest2");
	net_del_friend(&net, PAL);
	wearFromBag(TEAM_CAPE);
	overHome();
	const NetNpc* pal = NULL;
	for (int t = 0; t < 900 && !pal; t++) {
		gameFrames(100);
		for (int i = 0; i < net.playerCount; i++) if (net.looks[net.players[i].index].valid && net_name_key(net.looks[net.players[i].index].name) == PAL && teamOf(&net.looks[net.players[i].index])) pal = &net.players[i];
	}
	if (!pal) {
		fprintf(testOut, "mapdots nobody came, players=%d\n", net.playerCount);
		return false;
	}
	gameFrames(1000);
	mapShot("team");
	bool team = dotOf(PAL) == DOT_TEAM && mapDotsShown[DOT_TEAM] > 0;
	openTab(TAB_FRIENDS);
	testKeyboardText = "azatest2";
	tapWidget(WIDGET_SOCIAL_ADD);
	for (int t = 0; t < 40; t++) {
		gameFrames(100);
		bool on = false;
		for (int i = 0; i < net.friendCount; i++) if (net.friends[i].key == PAL && net.friends[i].world) on = true;
		if (on) break;
	}
	mapShot("friend");
	bool friendly = dotOf(PAL) == DOT_FRIEND && mapDotsShown[DOT_FRIEND] == 1;
	net_del_friend(&net, PAL);
	gameFrames(800);
	// Who is in the clan comes from the server, which the clan test covers, so it is only written in here.
	uint64_t name = net.clanName;
	int count = net.clanCount;
	net.clanName = 1;
	net.clanCount = 1;
	net.clan[0].key = PAL;
	mapShot("clan");
	bool clan = dotOf(PAL) == DOT_CLAN && mapDotsShown[DOT_CLAN] == 1;
	net.clanName = name;
	net.clanCount = count;
	overCommand("empty", 500);
	wearFromBag(4317);
	mapShot("other");
	bool other = dotOf(PAL) == DOT_PLAYER && mapDotsShown[DOT_PLAYER] > 0;
	fprintf(testOut, "mapdots team=%d friend=%d clan=%d other=%d own_team=%d\n", team, friendly, clan, other, teamOf(&net.looks[NET_SELF_ID]));
	return team && friendly && clan && other;
}

static bool mapTeamTest(void) {
	wearFromBag(TEAM_CAPE);
	overCommand("tele 3226 3221 0", 5000);
	gameFrames(60000);
	return net.connected;
}
