// Focus tests for scenery and people that go by variables, the Wilderness level, the options and equipment screens, tabs
// that follow the server, and screens that close when something in the world is used.

static void fiveSettle(const char* command, int ms) {
	overCommand(command, ms);
	dismissPopups();
}

// Objects that follow a variable the server can set change, and go back, wherever this is.
static bool statesAt(const char* name, int x, int y) {
	char text[64];
	snprintf(text, sizeof(text), "tele %d %d 0", x, y);
	fiveSettle(text, 7000);
	int tried = 0, changed = 0, back = 0;
	double worst = 0;
	for (int i = 0; i < statePlaceCount && tried < 6; i++) {
		const LocDef* d = scene_get_loc(&scene, statePlaces[i].id);
		if (!d || statePlaces[i].gone || !d->multiLocs || d->multiLocVarbit < 0) continue;
		bool seen = false;
		for (int k = 0; k < i; k++) {
			const LocDef* other = scene_get_loc(&scene, statePlaces[k].id);
			if (other && other->multiLocVarbit == d->multiLocVarbit) seen = true;
		}
		if (seen) continue;
		int id = statePlaces[i].id, varbit = d->multiLocVarbit, before = statePlaces[i].shown, was = cs2_get_varbit(varbit), value = -1;
		int limit = d->multiLocCount;
		for (int v = 0; v < limit && value < 0; v++) if (d->multiLocs[v] != before && d->multiLocs[v] != -1) value = v;
		if (value < 0) continue;
		tried++;
		snprintf(text, sizeof(text), "ov varbit %d %d", varbit, value);
		net_command(&net, text);
		for (int t = 0; t < 100 && statePlaces[i].shown == before; t++) {
			double from = nowMs();
			gameFrames(20);
			if (nowMs() - from > worst) worst = nowMs() - from;
		}
		int now = statePlaces[i].shown;
		if (now != before) changed++;
		if (changed == 1 && now != before) capture(gameScreen(), AUTOTEST_DIR "autotest_states.bmp");
		snprintf(text, sizeof(text), "ov varbit %d %d", varbit, was);
		overCommand(text, 1500);
		if (statePlaces[i].shown == before) back++;
		fprintf(testOut, "  state %s id=%d varbit=%d value=%d to %d shown=%d to %d to %d\n", name, id, varbit, was, value, before, now, statePlaces[i].shown);
		fflush(testOut);
	}
	fprintf(testOut, "states %s places=%d tried=%d changed=%d back=%d total=%ld worst_step_ms=%.0f\n", name, statePlaceCount, tried, changed, back, statesChanged, worst);
	return tried > 0 && changed == tried && back == tried;
}

static bool statesTest(void) {
	bool farm = statesAt("farm", 3054, 3303), town = statesAt("varrock", 3213, 3428);
	return farm && town;
}

static bool wildTest(void) {
	static const int PLACES[][3] = {{3100, 3525, 1}, {3100, 3560, 6}, {3130, 9930, 2}};
	bool ok = true;
	for (int i = 0; i < 3; i++) {
		char text[40], wanted[20];
		snprintf(text, sizeof(text), "tele %d %d 0", PLACES[i][0], PLACES[i][1]);
		overCommand(text, 8000);
		const IfaceComponent* c = cs2_component(381 << 16 | 1);
		snprintf(wanted, sizeof(wanted), "Level: %d", PLACES[i][2]);
		bool right = overlayOpen(381) && c && c->text && strcmp(c->text, wanted) == 0;
		fprintf(testOut, "wild at=%d,%d open=%d text='%s' wanted='%s'\n", net_world_x(&net), net_world_y(&net), overlayOpen(381), c && c->text ? c->text : "", wanted);
		if (i == 1) capture(gameScreen(), AUTOTEST_DIR "autotest_wild.bmp");
		ok = ok && right;
	}
	overHome();
	return ok;
}

static bool screenComes(int id) {
	for (int t = 0; t < 40; t++) {
		if (net_interface_is_open(&net, id) && screenActive()) return true;
		gameFrames(100);
	}
	return false;
}

static bool screenGoes(int id) {
	for (int t = 0; t < 40; t++) {
		if (!net_interface_is_open(&net, id)) return true;
		gameFrames(100);
	}
	return false;
}

// The page's own Close button.
static bool pageGoes(int id) {
	tap(320 - CLOSE_W / 2, 8);
	bool gone = screenGoes(id);
	gameFrames(300);
	return gone && !pageActive() && !screenActive();
}

static void tapSetting(int row, int choice) {
	int count, x, y, w;
	const SettingRow* rows = settingRows(&count);
	settingPlace(row, choice, settingChoices(&rows[row]), 320, &x, &y, &w);
	tap(x + w / 2, y + SETTING_BUTTON_H / 2);
	gameFrames(900);
}

static bool opensPage(int tab, int widget, int kind, const char* shot) {
	openTab(tab);
	gameFrames(400);
	tapWidget(widget);
	for (int t = 0; t < 50 && pageKind != kind; t++) gameFrames(100);
	gameFrames(1500);
	pageShot(shot);
	return pageKind == kind;
}

static bool graphicsPage(void) {
	bool came = opensPage(TAB_OPTIONS, WIDGET_GRAPHICS, PAGE_GRAPHICS, AUTOTEST_DIR "autotest_five_graphics.bmp");
	long sum[2] = {0, 0};
	for (int k = 0; k < 2; k++) {
		tapSetting(0, k ? 3 : 0);
		gameFrames(800);
		for (u32 v = 0; v < mesh.chunks[0].vertexCount; v++) sum[k] += mesh.chunks[0].vertices[v * MESH_VERTEX_SIZE + 9];
		capture(gameScreen(), k ? AUTOTEST_DIR "autotest_five_bright.bmp" : AUTOTEST_DIR "autotest_five_dark.bmp");
	}
	bool bright = sum[1] > sum[0] && brightnessShown == 4;
	tapSetting(0, 2);
	int radius = radiusIndex, wrong = 0;
	tapSetting(1, 0);
	if (radiusIndex != 0) wrong++;
	tapSetting(1, radius);
	for (int row = 2; row < 5; row++) {
		int was = settingValue(row);
		tapSetting(row, !was);
		if (settingValue(row) != !was) wrong++;
		if (row < 4) for (int x = 0; x < 9; x++) if (net.plane < SCENE_LEVELS - 1 && !roofHidden[SCENE_LEVELS - 1][x][x]) { wrong++; break; }
		tapSetting(row, was);
		if (settingValue(row) != was) wrong++;
	}
	bool went = pageGoes(GRAPHICS_SCREEN);
	fprintf(testOut, "page graphics came=%d dark=%ld bright=%ld shown=%d wrong=%d went=%d\n", came, sum[0], sum[1], brightnessShown, wrong, went);
	return came && bright && brightnessShown == 3 && !wrong && went;
}

static bool audioPage(void) {
	int before[4] = {effectVolume, musicVolume, areaVolume, audioStereo}, wrong = 0;
	bool came = opensPage(TAB_OPTIONS, WIDGET_AUDIO, PAGE_AUDIO, AUTOTEST_DIR "autotest_five_audio.bmp");
	for (int row = 0; row < 3; row++) for (int v = 4; v >= 0; v -= 2) {
		tapSetting(row, v);
		int now = row == 0 ? musicVolume : row == 1 ? effectVolume : areaVolume;
		if (now != (row == 0 ? 255 : 127) * v / 4 || settingValue(row) != v) wrong++;
	}
	tapSetting(3, 0);
	if (audioStereo) wrong++;
	tapSetting(3, 1);
	if (!audioStereo) wrong++;
	audioScript(CS2_SOUND_EFFECT_VOLUME, before[0], 0, 0);
	audioScript(CS2_SOUND_MUSIC_VOLUME, before[1], 0, 0);
	audioScript(CS2_SOUND_AREA_VOLUME, before[2], 0, 0);
	audioScript(CS2_SOUND_STEREO, before[3], 0, 0);
	bool went = pageGoes(AUDIO_SCREEN);
	fprintf(testOut, "page audio came=%d wrong=%d went=%d\n", came, wrong, went);
	return came && !wrong && went;
}

static bool housePage(void) {
	bool came = opensPage(TAB_OPTIONS, WIDGET_HOUSE, PAGE_HOUSE, AUTOTEST_DIR "autotest_five_house.bmp");
	long sent = net.buttonsSent;
	tapSetting(2, 0);
	gameFrames(800);
	bool answered = strstr(net.lastMessage, "outside of your house") != NULL;
	bool went = pageGoes(HOUSE_SCREEN);
	fprintf(testOut, "page house came=%d sent=%ld answered=%d message='%.50s' went=%d\n", came, net.buttonsSent - sent, answered, net.lastMessage, went);
	return came && answered && went;
}

static bool statsPage(void) {
	const int SWORD = 1277;
	overCommand("empty", 800);
	for (int i = 0; i < 14; i++) if (wornItemAt(i) >= 0) net_worn_action(&net, 0, wornItemAt(i), i), gameFrames(700);
	overCommand("empty", 800);
	overCommand("item 1277 1", 900);
	bool came = opensPage(TAB_WORN, WIDGET_WORN_STATS, PAGE_STATS, AUTOTEST_DIR "autotest_five_stats0.bmp");
	char before[20], after[20], again[20];
	statsBonus(36, before, sizeof(before));
	tap(8 + PAGE_BUTTON_W + 20, PAGE_BUTTON_Y + 8);
	gameFrames(600);
	pageShot(AUTOTEST_DIR "autotest_five_statsbag.bmp");
	tap(24, PAGE_TOP + 18);
	gameFrames(2000);
	bool wearing = wornItemAt(3) == SWORD;
	statsBonus(36, after, sizeof(after));
	tap(20, PAGE_BUTTON_Y + 8);
	pageShot(AUTOTEST_DIR "autotest_five_stats.bmp");
	int x = 0, y = 0;
	for (int i = 0; i < WORN_PLACE_COUNT; i++) if (WORN_PLACES[i].slot == 3) statsWornPlace(i, &x, &y);
	tap(x + 16, y + 16);
	gameFrames(2000);
	bool off = wornItemAt(3) < 0;
	statsBonus(36, again, sizeof(again));
	bool went = pageGoes(STATS_SCREEN);
	fprintf(testOut, "page stats came=%d stab=%s,%s,%s wearing=%d off=%d went=%d\n", came, before, after, again, wearing, off, went);
	return came && wearing && off && atoi(after) > atoi(before) && strcmp(before, again) == 0 && went;
}

static bool deathPage(void) {
	overCommand("empty", 800);
	overCommand("item 1277 1", 500);
	overCommand("item 1319 1", 500);
	overCommand("item 1163 1", 500);
	overCommand("item 1127 1", 500);
	overCommand("item 995 5000", 900);
	bool came = opensPage(TAB_WORN, WIDGET_WORN_DEATH, PAGE_DEATH, AUTOTEST_DIR "autotest_five_death.bmp");
	int things = 0, listed = deathKeptCount;
	for (int i = 0; i < BAG_SLOTS; i++) things += bagItemAt(i) >= 0 ? (itemDef(bagItemAt(i))->stackable ? bagAmountAt(i) : 1) : 0;
	for (int i = 0; i < 14; i++) things += wornItemAt(i) >= 0 ? (itemDef(wornItemAt(i))->stackable ? wornAmountAt(i) : 1) : 0;
	for (int i = 0; i < deathLostCount; i++) listed += deathLost[i].amount;
	tap(20, PAGE_TOP + DEATH_HEAD_H + 16);
	bool named = deathNamed == 0;
	pageShot(AUTOTEST_DIR "autotest_five_deathname.bmp");
	bool went = pageGoes(DEATH_SCREEN);
	fprintf(testOut, "page death came=%d kept=%d first=%d lost=%d things=%d listed=%d notes=%d named=%d went=%d\n", came, deathKeptCount, deathKeptCount ? deathKept[0] : -1, deathLostCount, things, listed, deathNoteCount, named, went);
	return came && deathKeptCount == 3 && things == listed && named && went;
}

static bool buttonsTest(void) {
	overHome();
	overCommand("ov tabs on", 800);
	openTab(TAB_OPTIONS);
	pageShot(AUTOTEST_DIR "autotest_five_options.bmp");
	openTab(TAB_WORN);
	pageShot(AUTOTEST_DIR "autotest_five_worn.bmp");
	bool graphics = graphicsPage(), audio = audioPage(), house = housePage(), stats = statsPage(), death = deathPage();
	return graphics && audio && house && stats && death;
}

static bool fiveTabsTest(void) {
	overHome();
	openTab(TAB_BAG);
	overCommand("ov viewtab 5", 1500);
	bool turned = panelTab == 5;
	overCommand("ov varbit 3756 2", 1200);
	int on = 0, off = 0;
	for (int i = 0; i < 40; i++) {
		if (tabFlashOff(1)) off++;
		else on++;
		gameFrames(50);
	}
	openTab(1);
	gameFrames(500);
	bool still = !tabFlashOff(1);
	overCommand("ov varbit 3756 0", 600);
	overCommand("ov tabs off", 1500);
	openTab(TAB_BAG);
	gameFrames(400);
	bool empty = tabEmpty(TAB_BAG) && bagSlotAt(160, 120, 320) < 0;
	pageShot(AUTOTEST_DIR "autotest_five_empty.bmp");
	overCommand("ov tabs on", 1500);
	bool full = !tabEmpty(TAB_BAG);
	overCommand("ov tabs 4 411", 1000);
	openTab(TAB_WORN);
	bool strange = screenComes(411);
	pageShot(AUTOTEST_DIR "autotest_five_shield.bmp");
	bool shown = screenNow.id == 411;
	openTab(TAB_BAG);
	overCommand("ov tabs 4 387", 1500);
	openTab(TAB_WORN);
	gameFrames(500);
	bool normal = !screenActive() && !tabEmpty(TAB_WORN);
	fprintf(testOut, "tabs turned=%d on=%d off=%d still=%d empty=%d full=%d strange=%d shown=%d normal=%d\n", turned, on, off, still, empty, full, strange, shown, normal);
	return turned && on > 8 && off > 8 && still && empty && full && strange && shown && normal;
}

// A screen that is open when something in the world is used closes, and so does the server's idea of it.
static bool approachTest(void) {
	overHome();
	overCommand("ov page 102", 0);
	bool came = false;
	for (int t = 0; t < 50 && !came; t++) {
		gameFrames(100);
		came = pageKind == PAGE_DEATH;
	}
	int npc = -1;
	for (int t = 0; t < 200 && npc < 0; t++) { // somebody has to wander near
		gameFrames(100);
		for (int i = 0; i < net.npcCount && npc < 0; i++) {
			const NpcDef* d = npcShown(net.npcs[i].type);
			int dx = net.npcs[i].x - net.localX, dy = net.npcs[i].y - net.localY;
			if (d && abs(dx) + abs(dy) > 2 && dx * dx + dy * dy < 80 && d->ops[0]) npc = i;
		}
	}
	long sent = net.approachesSent;
	if (npc >= 0) {
		MenuEntry e = {.kind = ENTRY_NPC, .object = net.npcs[npc].index, .option = 1};
		runEntry(&e);
	}
	bool flag = walkFlagX >= 0, went = screenGoes(102);
	for (int t = 0; t < 120 && walkFlagX >= 0; t++) gameFrames(100);
	bool cleared = walkFlagX < 0;
	fprintf(testOut, "approach flag=%d cleared=%d came=%d npc=%d went=%d sent=%ld connected=%d message=%.50s\n", flag, cleared, came, npc, went, net.approachesSent - sent, net.connected, net.lastMessage);
	dismissPopups();
	return flag && cleared && came && npc >= 0 && went && net.approachesSent == sent + 1 && net.connected;
}

static bool fiveTest(void) {
	bool buttons = buttonsTest(), tabs = fiveTabsTest(), near = approachTest();
	fprintf(testOut, "five buttons=%d tabs=%d approach=%d\n", buttons, tabs, near);
	return buttons && tabs && near;
}

// Start, then each way of answering, wherever that is possible. Yes is only looked at, since it would end the test.
static bool quitAnswers(const char* where, long wait) {
	static const struct { u32 key; int x, y; bool yes, stays; } PRESSES[] = {
		{KEY_B, 0, 0, false, false}, {KEY_START, 0, 0, false, false}, {KEY_TOUCH, QUIT_NO_X + 60, QUIT_BUTTON_Y + 20, false, false},
		{KEY_TOUCH, 160, 40, false, true}, {KEY_DUP, 0, 0, false, true}, {KEY_A, 0, 0, true, true}, {KEY_TOUCH, QUIT_YES_X + 60, QUIT_BUTTON_Y + 20, true, true}};
	int good = 0, count = sizeof(PRESSES) / sizeof(PRESSES[0]);
	long before = actionsSent;
	bool used, idle = !quitInput(KEY_A | KEY_B, NO_TOUCH, &used) && !used;
	char path[80];
	for (int i = 0; i < count; i++) {
		bool asked = !quitInput(KEY_START, NO_TOUCH, &used) && used && quitOpen;
		if (online) gameFrames(i == 0 ? wait : 200);
		if (i == 0) {
			if (!online) quitPresent();
			gspWaitForVBlank();
			gspWaitForVBlank();
			if (!online) quitPresent(); // into the other one too, which is what is read here
			snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_quit_%s.bmp", where);
			capture(GFX_BOTTOM, path);
		}
		touchPosition at = {(u16)PRESSES[i].x, (u16)PRESSES[i].y};
		bool yes = quitInput(PRESSES[i].key, at, &used);
		if (asked && used && yes == PRESSES[i].yes && quitOpen == PRESSES[i].stays) good++;
		quitClose();
		if (online) gameFrames(200);
	}
	if (!online) loginDrawBottom();
	else gameFrames(500);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_quit_%s_after.bmp", where);
	if (!online) loginDrawBottom();
	capture(GFX_BOTTOM, path);
	fprintf(testOut, "  quit %s idle=%d good=%d of %d sent=%ld connected=%d covered=%d\n", where, idle, good, count, actionsSent - before, net.connected, quitCovered);
	return idle && good == count && actionsSent == before;
}

static bool quitTest(void) {
	bool top = quitAnswers("top", 24000) && net.connected; // longer than the server waits for someone silent
	swapScreens();
	gameFrames(500);
	bool below = quitAnswers("below", 500) && net.connected;
	swapScreens();
	openTab(TAB_OPTIONS);
	gameFrames(800);
	tapWidget(WIDGET_LOGOUT);
	for (int t = 0; t < 150 && online; t++) gameFrames(100);
	bool out = !online;
	endSession();
	*testScene = false;
	loginOpen("");
	bool title = quitAnswers("title", 0);
	fprintf(testOut, "quit top=%d below=%d out=%d title=%d\n", top, below, out, title);
	return top && below && out && title;
}

// Folding the box with hints and opening it again: with the cursor, and with the stylus when the game is below.
static bool hintFoldTest(void) {
	int good = 0;
	prefs[PREF_HINT_FOLDED] = 0;
	for (int below = 0; below < 2; below++) {
		if (gameOnBottom != (below == 1)) swapScreens();
		gameFrames(600);
		bool open = hintTab.shown && hintTab.open;
		long before = actionsSent;
		for (int press = 0; press < 3; press++) { // the tab, the tab, and the box itself
			int x = press == 2 ? hintTab.boxX + 12 : hintTab.x + HINT_TAB_W / 2, y = press == 2 ? hintTab.boxY + hintTab.boxH / 2 : hintTab.y + HINT_TAB_H / 2;
			char tipText[40] = "";
			if (below) tap(x, y);
			else {
				cursorX = (float)x;
				cursorY = (float)y;
				gameFrames(300);
				snprintf(tipText, sizeof(tipText), "%.30s", tip.entry.label);
				handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
			}
			gameFrames(300);
			bool folded = hintTab.shown && !hintTab.open;
			if (folded == (press != 1) && prefs[PREF_HINT_FOLDED] == folded) good++;
			fprintf(testOut, "  fold below=%d press=%d folded=%d verts=%d tip='%s'\n", below, press, folded, overlayHintVerts, tipText);
			char path[80];
			snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_fold_%d%d.bmp", below, press);
			capture(gameScreen(), path);
		}
		hintRead = 0; // as if another had come
		gameFrames(200);
		capture(gameScreen(), below ? AUTOTEST_DIR "autotest_fold_new1.bmp" : AUTOTEST_DIR "autotest_fold_new0.bmp");
		fprintf(testOut, "fold below=%d open=%d good=%d sent=%ld menu=%d\n", below, open, good, actionsSent - before, menuOpen);
		if (!open || actionsSent != before || menuOpen) good = -10;
		prefs[PREF_HINT_FOLDED] = 0;
	}
	if (gameOnBottom) swapScreens();
	prefsSave();
	return good == 6;
}

// A new account goes through every part of the tutorial that waits for a tab, by pressing that tab.
static bool tutorialTabsTest(void) {
	static const u8 STEPS[][3] = {{1, 11, 2}, {5, 3, 6}, {10, 1, 11}, {21, 13, 22}, {23, 12, 24}, {27, 2, 28}, {45, 4, 46}, {49, 0, 50}, {61, 5, 62}, {63, 8, 64}, {64, 9, 65}, {68, 6, 69}};
	int passed = 0, flashed = 0, count = sizeof(STEPS) / sizeof(STEPS[0]);
	bool design = screenWait(DESIGN_SCREEN);
	gameFrames(2500);
	const IfaceComponent *title = cs2_component(DESIGN_SCREEN << 16 | 13), *mouse = cs2_component(DESIGN_SCREEN << 16 | DESIGN_MOUSE_TAB);
	bool noMouse = design && mouse && mouse->hidden && title && title->text && strcmp(title->text, "Mouse") != 0;
	fprintf(testOut, "design open=%d title='%s' no_mouse=%d stopped=%d\n", design, title && title->text ? title->text : "", noMouse, screenViews[0].stopped);
	pageShot(AUTOTEST_DIR "autotest_five_design.bmp");
	net_close_modal(&net); // choosing a look has a test of its own
	int hints = 0, strays = 0;
	u32 given = 0;
	bool folds = false;
	for (int i = 0; i < count; i++) {
		char text[40];
		snprintf(text, sizeof(text), "ov tut %d", STEPS[i][0]);
		overCommand(text, 2500);
		if (STEPS[i][0] == 27) { // the guide does this in a conversation
			overCommand("ov varbit 3756 3", 600);
			overCommand("ov tabs 2 274", 1000);
		}
		int flash = cs2_get_varbit(TAB_FLASH_VARBIT), shown = 0, more = 0;
		// What is handed out so far, and nothing else.
		given |= 1u << STEPS[i][1];
		if (STEPS[i][0] == 64) given |= 1u << TAB_CLAN;
		Widget there[MAX_WIDGETS];
		int widgets = panelLayout(320, there);
		for (int k = 0; k < widgets; k++) if (there[k].id >= WIDGET_TAB0 && there[k].id < WIDGET_TAB0 + TAB_COUNT) {
			shown++;
			if (!(given >> (there[k].id - WIDGET_TAB0) & 1)) more++;
		}
		bool flashes = tabFlashing(STEPS[i][1]);
		if (shown != __builtin_popcount(given) || more || !flashes) strays++;
		if (i == 0 || i == 2 || i == 5) {
			char path[80];
			snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_give_%d.bmp", STEPS[i][0]);
			while (tabFlashOff(STEPS[i][1])) gameFrames(20);
			gameFrames(100);
			pageShot(path);
		}
		if (flash == STEPS[i][1] + 1) flashed++;
		if (dialogIsHint()) hints++;
		if (i == 0) {
			pageShot(AUTOTEST_DIR "autotest_five_tutorial.bmp");
			capture(gameScreen(), AUTOTEST_DIR "autotest_five_hint.bmp");
			folds = hintFoldTest();
		}
		int most = overlayHintVerts;
		openTab(STEPS[i][1]);
		gameFrames(1500);
		overCommand("ov stage", 1200);
		int stage = -1;
		const char* at = strstr(net.lastMessage, "stage ");
		if (at) stage = atoi(at + 6);
		if (stage == STEPS[i][2]) passed++;
		openTab(TAB_OPTIONS); // looking at something else must not start it again
		gameFrames(300);
		bool again = tabFlashing(STEPS[i][1]);
		if (again) strays++;
		fprintf(testOut, "  tabs shown=%d given=%x more=%d flashes=%d after=%d server=%d\n", shown, (unsigned)given, more, flashes, again, cs2_get_varbit(TAB_FLASH_VARBIT));
		fprintf(testOut, "  tutorial stage=%d tab=%d flash=%d hint=%d verts=%d after=%d wanted=%d tab_shown=%d empty=%d\n", STEPS[i][0], STEPS[i][1], flash, dialogIsHint(), most, stage, STEPS[i][2], panelTab, tabEmpty(STEPS[i][1]));
		fflush(testOut);
	}
	fprintf(testOut, "tutorial steps=%d passed=%d flashed=%d hints=%d folds=%d strays=%d\n", count, passed, flashed, hints, folds, strays);
	return noMouse && folds && strays == 0 && passed == count && flashed >= count - 3;
}
