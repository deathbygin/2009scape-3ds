// The line in the corner of the game for what the cursor is over on the panel, and that the press then does the same.

static bool actsSay(const char* where, int x, int y, const char* wanted, int more) {
	cursorX = (float)x;
	cursorY = (float)y;
	tip.shown = false; // so that it is made again now
	gameFrames(150);
	bool good = tip.shown && strcmp(tip.entry.label, wanted) == 0 && (more < 0 || (tip.entry.label[0] ? tip.more : more) == more);
	fprintf(testOut, "act %s: '%s' more=%d verts=%d%s\n", where, tip.entry.label, tip.more, tipVerts, good ? "" : " WRONG");
	fflush(testOut);
	return good && !menuOpen;
}

static bool actsSlot(const char* where, int item, const char* wanted, int more) {
	int x, y, slot = findInBag(item);
	bagCell(slot < 0 ? 0 : slot, 400, &x, &y);
	return actsSay(where, x + 20, y + 14, wanted, more) && slot >= 0;
}

static bool actsCell(const char* where, const char* name, const char* wanted) {
	for (int i = 0; i < gridCount; i++) {
		if (strcasecmp(gridCells[i].name, name) != 0) continue;
		int x, y;
		gridPlace(i, 400, &x, &y);
		return actsSay(where, x + gridCellSize / 2, y + gridCellSize / 2, wanted, 0);
	}
	fprintf(testOut, "act %s: no cell '%s'\n", where, name);
	return false;
}

static void actsShot(const char* name) {
	char path[96];
	u8* shot = malloc(FB_BYTES);
	gameFrames(500);
	if (!shot) return;
	captureTop(shot);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_acts_%s_game.bmp", name);
	writeBmp(path, shot, 320);
	free(shot);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_acts_%s_panel.bmp", name);
	capture(GFX_TOP, path);
}

static void actsTab(int tab) {
	panelTab = tab;
	panelDirty = true;
	gameFrames(1200);
}

// The switch on the Graphics page, which is on at first and is kept.
static bool actsSwitch(void) {
	const int was = prefs[PREF_NO_ACTION];
	bool first = was == 0;
	bool came = opensPage(TAB_OPTIONS, WIDGET_GRAPHICS, PAGE_GRAPHICS, AUTOTEST_DIR "autotest_acts_page.bmp");
	tapSetting(GRAPHICS_ACTION_ROW, 0);
	cursorX = 200; // on the game
	cursorY = 180;
	gameFrames(300);
	bool off = prefs[PREF_NO_ACTION] && !tip.shown;
	prefs[PREF_NO_ACTION] = 0;
	prefsLoad();
	off = off && prefs[PREF_NO_ACTION] == 1;
	tapSetting(GRAPHICS_ACTION_ROW, 1);
	gameFrames(300);
	bool on = !prefs[PREF_NO_ACTION] && tip.shown;
	bool went = pageGoes(GRAPHICS_SCREEN);
	prefs[PREF_NO_ACTION] = was;
	prefsSave();
	fprintf(testOut, "acts switch first=%d came=%d off=%d on=%d went=%d\n", first, came, off, on, went);
	return first && came && off && on && went;
}

static bool actsTest(void) {
	static const char* const SETUP[] = {"empty", "item 1277 1", "item 590 1", "item 1511 3", "item 1127 1", "setlevel prayer 99", "setlevel magic 99"};
	int x, y;
	overHome();
	if (gameOnBottom) swapScreens();
	overCommand("empty", 900);
	const int wore = wornItemAt(3);
	if (wore >= 0) { // from the last time, and wearing another would only swap them
		actsTab(TAB_WORN);
		for (int i = 0; i < WORN_PLACE_COUNT; i++) if (WORN_PLACES[i].slot == 3) wornCell(&WORN_PLACES[i], 320, &x, &y);
		tap(x + 18, y + 16);
		gameFrames(1500);
	}
	fprintf(testOut, "acts wore=%d now=%d\n", wore, wornItemAt(3));
	for (int i = 0; i < 7; i++) overCommand(SETUP[i], 900);
	gameFrames(500);
	bool page = actsSwitch();
	swapScreens();
	// Off, it says nothing about the panel either.
	prefs[PREF_NO_ACTION] = 1;
	actsTab(TAB_BAG);
	page &= !tip.shown;
	prefs[PREF_NO_ACTION] = 0;
	actsTab(TAB_BAG);
	bool bag = actsSlot("sword", 1277, "Wield Bronze sword", 3);
	actsShot("bag");
	bag &= actsSlot("tinderbox", 590, "Use Tinderbox", 2);
	bagCell(27, 400, &x, &y);
	bag &= actsSay("empty slot", x + 20, y + 14, "", 0);
	usingSlot = findInBag(590);
	usingItem = 590;
	bag &= actsSlot("use on logs", 1511, "Use Tinderbox on Logs", 0);
	actsShot("use");
	overCommand("item 14484 1", 900); // one with a long name
	usingSlot = -1;
	int x2, y2, end = 4;
	bagCell(findInBag(14484), 400, &x2, &y2);
	cursorX = (float)(x2 + 20);
	cursorY = (float)(y2 + 14);
	tip.shown = false;
	gameFrames(150);
	char more[32];
	snprintf(more, sizeof(more), " / %d more options", tip.more);
	end += font_width(&overheadFont, tip.entry.label) + font_width(&overheadFont, more);
	fprintf(testOut, "act long: '%s%s' would end at %d of %d\n", tip.entry.label, more, end, orbsLeft(320));
	actsShot("long");
	usingSlot = findInBag(590);
	bag &= actsSlot("use on itself", 590, "Cancel", 0);
	bag &= actsSay("use on nothing", x + 20, y + 14, "Use Tinderbox ->", -1);
	cancelUse();
	dropLit = true;
	prefs[PREF_DROP] = 1;
	bag &= actsSlot("drop", 1511, "Drop Logs", -1);
	prefs[PREF_DROP] = 0;
	dropLit = false;

	// What the line says is what the press does.
	actsSlot("sword", 1277, "Wield Bronze sword", 3);
	padKey(KEY_A);
	gameFrames(2000);
	bool did = findInBag(1277) < 0 && wornItemAt(3) == 1277;
	actsTab(TAB_WORN);
	for (int i = 0; i < WORN_PLACE_COUNT; i++) if (WORN_PLACES[i].slot == 3) wornCell(&WORN_PLACES[i], 400, &x, &y);
	bool worn = actsSay("worn", x + 18, y + 16, "Remove Bronze sword", 2);
	actsShot("worn");

	actsTab(TAB_MAGIC);
	bool magic = actsCell("spell", "Wind Strike", "Cast Wind Strike");
	actsShot("magic");
	padKey(KEY_A);
	gameFrames(300);
	magic &= castComponent >= 0;
	magic &= actsCell("chosen spell", "Wind Strike", "Cancel Wind Strike");
	cancelCast();
	actsTab(TAB_PRAYER);
	bool prayer = actsCell("prayer", "Thick Skin", "Activate Thick Skin");
	actsShot("prayer");
	padKey(KEY_A);
	gameFrames(1500);
	prayer &= actsCell("prayer on", "Thick Skin", "Deactivate Thick Skin");
	padKey(KEY_A);
	gameFrames(900);
	actsTab(TAB_EMOTES);
	bool rest = gridCount > 0 && actsCell("emote", gridCells[0].name, gridCells[0].name);
	actsTab(TAB_STATS);
	statsCell(0, 400, &x, &y);
	rest &= actsSay("skill", x + 20, y + 20, "View Attack guide", 0);
	actsTab(TAB_COMBAT);
	int w;
	combatPlace(0, 400, &x, &y, &w);
	rest &= combatButtonCount > 0 && actsSay("style", x + 10, y + 10, combatButtons[0].label, 0);
	actsTab(TAB_MUSIC);
	char wanted[64];
	snprintf(wanted, sizeof(wanted), "Play %s", musicRows[0].text);
	rest &= musicRowCount > 0 && actsSay("track", 60, MUSIC_LIST_TOP + 6, wanted, 1);
	actsTab(TAB_QUESTS);
	for (int i = 0; i < questRowCount; i++) if (questRows[i].pressable) {
		snprintf(wanted, sizeof(wanted), "Read journal: %s", questRows[i].text);
		rest &= actsSay("quest", 60, QUEST_LIST_TOP + questRows[i].y - questScroll + 6, wanted, 0);
		break;
	}
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(400, widgets);
	for (int i = 0; i < count; i++) if (widgets[i].id == WIDGET_TAB0 + TAB_PRAYER) rest &= actsSay("tab", widgets[i].x + 16, widgets[i].y + 12, "Prayer List", 0);

	overCommand("bank", 2500);
	bool bank = pageWait(PAGE_BANK);
	pageOnBag = true;
	pageScroll = 0;
	panelDirty = true;
	gameFrames(900);
	for (int place = 0; bank && place < pageSlots(); place++) {
		if (pageInventory()->items[pageSlotIn(place)] != 1511) continue;
		pageCell(place, 400, &x, &y);
		bank = actsSay("bank", x + 16, y + 14, "Deposit-1 Logs", -1) && tip.more >= 6;
		actsShot("bank");
		break;
	}
	bank &= actsSay("bank close", 390, 8, "", -1);
	net_close_modal(&net);
	gameFrames(1200);

	// With the game on the top screen it is about the game again.
	swapScreens();
	cursorX = 200;
	cursorY = 180;
	gameFrames(1000);
	bool game = tip.shown && tip.entry.kind != ENTRY_PAGE && tip.entry.label[0];
	fprintf(testOut, "acts bag=%d did=%d worn=%d magic=%d prayer=%d rest=%d bank=%d game=%d '%s'\n", bag, did, worn, magic, prayer, rest, bank, game, tip.entry.label);
	return page && bag && did && worn && magic && prayer && rest && bank && game;
}
