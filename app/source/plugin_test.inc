// One test for all plugins: focus "plug-" and the plugin's name. Each turns its own on from the page as a player does, takes
// a few pictures, and puts everything back.

static void pluginShot(gfxScreen_t screen, const char* name) {
	char path[96];
	panelDirty = true;
	gameFrames(1200); // both buffers of a screen that was just swapped
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_plug_%s.bmp", name);
	capture(screen, path);
}

static void pluginsShow(void) {
	if (gameOnBottom) swapScreens();
	openTab(TAB_OPTIONS);
	gameFrames(200);
	tapWidget(WIDGET_PLUGINS);
	gameFrames(200);
}

static void pluginsShut(void) {
	tap(320 - CLOSE_W / 2, 8);
	gameFrames(200);
}

static bool pluginPress(int pref) {
	for (int i = 0; i < PLUGIN_COUNT; i++) if (PLUGINS[i].pref == pref) {
		int was = prefs[pref];
		scrollList(&pageScroll, i * PLUGIN_ROW_H - 80, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
		tap(270, PAGE_TOP + 2 + i * PLUGIN_ROW_H + PLUGIN_ROW_H / 2 - pageScroll);
		gameFrames(200);
		return prefs[pref] == !was;
	}
	return false;
}

static bool plugSlayer(void) {
	prefs[PREF_SLAYER] = 0;
	overCommand("setslayertask 1615 142", 1500);
	bool off = !slayerBox.shown && net.varps[SLAYER_VARP] >> 7 == 142;
	openTab(TAB_OPTIONS);
	pluginShot(GFX_BOTTOM, "settings");
	pluginsShow();
	bool page = pageKind == PAGE_PLUGINS;
	bool on = pluginPress(PREF_SLAYER);
	pluginShot(GFX_BOTTOM, "page");
	pluginsShut();
	bool shut = pageKind == PAGE_NONE;
	on = on && slayerBox.shown && slayerBox.x == 400 - ORB_W - 3 && slayerBox.y == orbY[1] + ORB_H + ORB_GAP;
	openTab(TAB_BAG);
	pluginShot(GFX_TOP, "slayer_top");
	int verts = slayerBox.verts, runs = slayerIcon.count;
	memset(prefs, 0, sizeof(prefs)); // it is still on after a new start
	prefsLoad();
	bool kept = prefs[PREF_SLAYER] == 1;
	swapScreens();
	overCommand("setslayertask 1615 7", 1500);
	pluginShot(GFX_BOTTOM, "slayer_bottom");
	bool low = slayerBox.shown && slayerBox.x == 320 - ORB_W - 3;
	swapScreens();
	int32_t had = net.varps[SLAYER_VARP];
	net.varps[SLAYER_VARP] = had & 0x7F; // the last one is dead
	gameFrames(200);
	bool done = !slayerBox.shown;
	net.varps[SLAYER_VARP] = had;
	int pictures = 0;
	for (int i = 0; i < SLAYER_TASKS; i++) {
		slayerMakeIcon(i);
		if (slayerIcon.count > 20) pictures++;
		if (slayerIcon.count > runs) runs = slayerIcon.count;
		if (i % 8 == 7) gameFrames(20);
	}
	pluginsShow();
	bool back = pluginPress(PREF_SLAYER) && !prefs[PREF_SLAYER];
	pluginsShut();
	back = back && !slayerBox.shown;
	fprintf(testOut, "plug slayer off=%d page=%d on=%d shut=%d kept=%d low=%d done=%d back=%d pictures=%d/%d verts=%d most_runs=%d\n", off, page, on, shut, kept, low, done, back, pictures, SLAYER_TASKS, verts, runs);
	return off && page && on && shut && kept && low && done && back && pictures == SLAYER_TASKS;
}

// Waits for so many drops with the first at least so high, then takes the picture while they are still there.
static bool xpShot(gfxScreen_t screen, int count, float high, const char* name) {
	char path[96];
	for (int i = 0; i < 250; i++) {
		gameFrames(20);
		if (xpShown < count || xpDrops[0].y > high) continue;
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_plug_%s.bmp", name);
		capture(screen, path);
		return true;
	}
	return false;
}

static bool plugXp(void) {
	prefs[PREF_XP_DROPS] = prefs[PREF_XP_TOTAL] = 0;
	overCommand("setslayertask 1615 142", 600);
	overCommand("addxp 8 25", 1200);
	bool off = xpDropCount == 0;
	pluginsShow();
	bool on = pluginPress(PREF_XP_DROPS);
	pluginShot(GFX_BOTTOM, "xp_page");
	pluginsShut();
	openTab(TAB_BAG);
	gameFrames(XP_SETTLE_MS);
	bool quiet = xpDropCount == 0; // what was there before is no gain
	int had = net.skillXp[8];
	net_command(&net, "addxp 8 175");
	bool one = xpShot(GFX_TOP, 1, 75, "xp_one") && xpDropCount == 1 && xpDrops[0].skill == 8 && xpDrops[0].xp == net.skillXp[8] - had;
	fprintf(testOut, "  xp drops=%d skill=%d xp=%d gained=%ld\n", xpDropCount, xpDrops[0].skill, xpDrops[0].xp, (long)net.skillXp[8] - had);
	int verts = overlayVerts;
	gameFrames(3000);
	bool gone = xpDropCount == 0;
	net_command(&net, "addxp 0 240");
	net_command(&net, "addxp 3 80");
	net_command(&net, "addxp 18 1850");
	bool many = xpShot(GFX_TOP, 3, 46, "xp_many");
	verts = overlayVerts > verts ? overlayVerts : verts;
	gameFrames(3000);
	pluginsShow();
	bool total = pluginPress(PREF_XP_TOTAL);
	pluginsShut();
	swapScreens();
	gameFrames(1200);
	net_command(&net, "addxp 6 320");
	net_command(&net, "addxp 3 106");
	bool low = xpShot(GFX_BOTTOM, 2, 70, "xp_total");
	gameFrames(3000);
	// A new login is no gain.
	xpFresh = true;
	int32_t kept = net.skillXp[9];
	net.skillXp[9] = 0;
	gameFrames(100);
	net.skillXp[9] = kept;
	gameFrames(100);
	bool login = xpDropCount == 0;
	swapScreens();
	pluginsShow();
	bool back = pluginPress(PREF_XP_DROPS) && pluginPress(PREF_XP_TOTAL) && !prefs[PREF_XP_DROPS] && !prefs[PREF_XP_TOTAL];
	pluginsShut();
	int icons = 0, runs = 0;
	for (int i = 0; i < SKILL_COUNT; i++) {
		if (xpIcon(i)->count > 20) icons++;
		if (xpIcon(i)->count > runs) runs = xpIcon(i)->count;
	}
	fprintf(testOut, "plug xp off=%d on=%d quiet=%d one=%d gone=%d many=%d total=%d low=%d login=%d back=%d icons=%d/%d most_runs=%d overlay_verts=%d\n", off, on, quiet, one, gone, many, total, low, login, back, icons, SKILL_COUNT, runs, verts);
	return off && on && quiet && one && gone && many && total && low && login && back && icons == SKILL_COUNT;
}

static bool plugGlobes(void) {
	prefs[PREF_XP_DROPS] = prefs[PREF_XP_TOTAL] = prefs[PREF_GLOBES] = 0;
	static const char* const LEVELS[] = {"setlevel woodcutting 50", "setlevel attack 61", "setlevel slayer 35", "setlevel fishing 70"};
	for (int i = 0; i < 4; i++) overCommand(LEVELS[i], 700);
	overCommand("addxp 8 1000", 1200);
	bool off = globeCount == 0;
	pluginsShow();
	bool on = pluginPress(PREF_GLOBES);
	pluginShot(GFX_BOTTOM, "globe_page");
	pluginsShut();
	openTab(TAB_BAG);
	gameFrames(300);
	bool quiet = globeCount == 0;
	overCommand("addxp 5 100", 1200); // at 99 there is none
	quiet = quiet && globeCount == 0;
	overCommand("addxp 8 500", 1300);
	bool one = globesShown == 1 && globes[0].skill == 8 && !globes[0].up && globeSpot.left == 200 - GLOBE_SIZE / 2 && xpDropCount == 0;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_globe_one.bmp");
	gameFrames(GLOBE_MS + 200);
	bool gone = globeCount == 0;
	pluginsShow();
	bool both = pluginPress(PREF_XP_DROPS) && pluginPress(PREF_XP_TOTAL);
	pluginsShut();
	swapScreens();
	gameFrames(600);
	net_command(&net, "addxp 8 1500");
	net_command(&net, "addxp 0 4000");
	net_command(&net, "addxp 18 900");
	both = xpShot(GFX_BOTTOM, 3, 60, "globe_three") && globesShown == 3 && globeSpot.right <= 320 - ORB_W - 9 - GLOBE_XP_ROOM && globeSpot.left > 60 && both;
	int verts = overlayVerts, runs = 0;
	for (int i = 0; i < globeCount; i++) if (globes[i].ring.count > runs) runs = globes[i].ring.count;
	overCommand("addxp 10 100", 1200);
	int fishing = 0;
	for (int i = 0; i < globeCount; i++) if (globes[i].skill == 10) fishing++;
	bool most = globeCount == 3 && fishing == 1; // a fourth takes the place of the oldest
	swapScreens();
	gameFrames(GLOBE_MS + 200);
	// A level is gained without the server, whose window for it would be in front.
	int32_t had = net.skillXp[8];
	int next = baseLevel(8) + 1;
	net.skillXp[8] = skillXpTable[next - 2] + 10;
	gameFrames(300);
	bool up = globeCount == 1 && globes[0].up && globes[0].level == next;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_globe_level.bmp");
	net.skillXp[8] = had;
	pluginsShow();
	bool back = pluginPress(PREF_XP_DROPS) && pluginPress(PREF_XP_TOTAL) && pluginPress(PREF_GLOBES) && !prefs[PREF_GLOBES] && globeCount == 0;
	pluginsShut();
	static const char* const RETURN[] = {"setlevel woodcutting 99", "setlevel attack 99", "setlevel slayer 99", "setlevel fishing 99"};
	for (int i = 0; i < 4; i++) overCommand(RETURN[i], 700);
	fprintf(testOut, "plug globes off=%d on=%d quiet=%d one=%d gone=%d both=%d most=%d up=%d back=%d ring_runs=%d overlay_verts=%d\n", off, on, quiet, one, gone, both, most, up, back, runs, verts);
	return off && on && quiet && one && gone && both && most && up && back;
}

// The list for a slot of the bag, as a hold of the stylus opens it.
static bool listShot(int id, const char* name) {
	char path[96];
	int x, y;
	bagCell(findInBag(id), 320, &x, &y);
	holdFor(x + 20, y + 20, BAG_HOLD_MS + 300, 0);
	if (!menuOpen) return false;
	panelDirty = true;
	gameFrames(300);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_plug_%s.bmp", name);
	capture(GFX_BOTTOM, path);
	return true;
}

static bool listSays(const char* words) {
	for (int i = 0; i < menuCount; i++) if (strstr(menuEntries[i].label, words)) return true;
	return false;
}

// Something on the open path before the player that only this side knows of, and the cursor on it.
static void groundPut(int id, int amount) {
	NetGround* g = &net.ground[net.groundCount++];
	memset(g, 0, sizeof(*g));
	g->id = id;
	g->amount = amount;
	g->x = net.localX;
	g->y = net.localY - 2;
	g->plane = net.plane;
	net.groundVersion++;
}

static void groundPoint(void) {
	int sx = 0, sy = 0;
	projectTile(net.localX + 0.5f, net.localY - 1.5f, 0, 400, &sx, &sy);
	cursorTo(sx, sy);
}

static bool plugClue(void) {
	prefs[PREF_CLUES] = 0;
	static const char* const ITEMS[] = {"empty", "item 2682 1", "item 2677 1", "item 2681 1", "item 1511 1"};
	for (int i = 0; i < 5; i++) overCommand(ITEMS[i], 700);
	openTab(TAB_BAG);
	gameFrames(1000);
	bool off = listShot(2682, "clue_off") && !listSays("(easy)");
	tap(310, 230);
	pluginsShow();
	bool on = pluginPress(PREF_CLUES);
	pluginShot(GFX_BOTTOM, "clue_page");
	pluginsShut();
	openTab(TAB_BAG);
	gameFrames(500);
	bool easy = listShot(2682, "clue_easy") && listSays("Clue scroll (easy)");
	tap(310, 230);
	bool medium = listShot(2677, "clue_medium") && listSays("Clue scroll (medium)");
	tap(310, 230);
	bool hard = listShot(2681, "clue_hard") && listSays("Clue scroll (hard)");
	tap(310, 230);
	bool other = listShot(1511, "clue_other") && !listSays("(");
	tap(310, 230);
	int had = net.groundCount;
	groundPut(2681, 1);
	gameFrames(1500);
	groundPoint();
	padKey(KEY_Y);
	bool ground = menuOpen && listSays("Take Clue scroll (hard)");
	gameFrames(200);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_clue_ground.bmp");
	padKey(KEY_B);
	net.groundCount = had;
	net.groundVersion++;
	pluginsShow();
	bool back = pluginPress(PREF_CLUES) && !prefs[PREF_CLUES];
	pluginsShut();
	fprintf(testOut, "plug clue off=%d on=%d easy=%d medium=%d hard=%d other=%d ground=%d back=%d\n", off, on, easy, medium, hard, other, ground, back);
	return off && on && easy && medium && hard && other && ground && back;
}

static int listRgb(const char* words) {
	for (int i = 0; i < menuCount; i++) if (strstr(menuEntries[i].label, words)) return (int)menuEntries[i].nameRgb;
	return -1;
}

static int listPlace(const char* words) {
	for (int i = 0; i < menuCount; i++) if (strstr(menuEntries[i].label, words)) return i;
	return -1;
}

// Opens the list over someone who can be attacked and is in sight, with nobody else on top.
static bool monsterList(void) {
	for (int tries = 0; tries < 60; tries++) {
		for (int i = 0; i < net.npcCount; i++) {
			const NetNpc* n = &net.npcs[i];
			const NpcDef* d = n->placed ? npcShown(n->type) : NULL;
			int sx = 0, sy = 0, near[MAX_PEOPLE];
			if (!d || !d->name || d->combatLevel < 2) continue;
			bool fights = false;
			for (int op = 0; op < 5; op++) if (d->ops[op] && strcasecmp(d->ops[op], "Attack") == 0) fights = true;
			if (!fights || !projectTile(n->viewX, n->viewY, 0.6f, 400, &sx, &sy) || sx < 30 || sx > 340 || sy < 60 || sy > 180) continue;
			if (pickPlayersAt(sx, sy, 400, near) || !pickNpcsAt(sx, sy, 400, near)) continue;
			cursorX = (float)sx;
			cursorY = (float)sy;
			padKey(KEY_Y);
			if (menuOpen && listPlace("Attack") >= 0 && menuCount < 9) return true;
			if (menuOpen) padKey(KEY_B);
		}
		gameFrames(300);
	}
	return false;
}

static bool plugMenu(void) {
	prefs[PREF_DEAR] = prefs[PREF_ATTACK] = 0;
	static const char* const ITEMS[] = {"empty", "item 4151 1", "item 1351 1"};
	for (int i = 0; i < 3; i++) overCommand(ITEMS[i], 700);
	openTab(TAB_BAG);
	gameFrames(1000);
	bool off = listShot(4151, "menu_off") && listRgb("whip") == 0xFF9040;
	tap(310, 230);
	pluginsShow();
	pageScroll = 0;
	for (int i = 0; i < 120; i++) handleInput(0, KEY_DDOWN, NO_TOUCH, NO_PAD);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	bool pad = pageScroll == pluginsTotal(320) - (PAGE_BOTTOM - PAGE_TOP);
	bool on = pluginPress(PREF_DEAR);
	pluginShot(GFX_BOTTOM, "menu_page");
	pluginsShut();
	openTab(TAB_BAG);
	gameFrames(500);
	bool dear = listShot(4151, "menu_dear") && listRgb("Drop") == (int)DEAR_RGB[0] && listRgb("Examine") == (int)DEAR_RGB[0];
	tap(310, 230);
	bool cheap = listShot(1351, "menu_cheap") && listRgb("Drop") == 0xFF9040;
	tap(310, 230);
	int had = net.groundCount;
	groundPut(4151, 1);
	groundPut(1351, 1);
	gameFrames(1500);
	groundPoint();
	padKey(KEY_Y);
	bool ground = menuOpen && listRgb("whip") == (int)DEAR_RGB[0] && listRgb("axe") == 0xFF9040;
	gameFrames(200);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_menu_ground.bmp");
	padKey(KEY_B);
	net.groundCount = had;
	net.groundVersion++;
	// Only this side takes the player for a weak one, so that the townspeople are stronger.
	NetLook* self = &net.looks[NET_SELF_ID];
	int combat = self->combat;
	self->combat = 0;
	bool low = monsterList() && listPlace("Attack") > listPlace("Walk here");
	gameFrames(200);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_attack_off.bmp");
	if (menuOpen) padKey(KEY_B);
	pluginsShow();
	bool attack = pluginPress(PREF_ATTACK);
	pluginsShut();
	self->combat = 0;
	bool first = monsterList() && listPlace("Attack") < listPlace("Walk here");
	gameFrames(200);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_attack_on.bmp");
	if (menuOpen) padKey(KEY_B);
	self->combat = combat;
	pluginsShow();
	bool back = pluginPress(PREF_DEAR) && pluginPress(PREF_ATTACK) && !prefs[PREF_DEAR] && !prefs[PREF_ATTACK];
	pluginsShut();
	fprintf(testOut, "plug menu off=%d pad=%d on=%d dear=%d cheap=%d ground=%d low=%d attack=%d first=%d back=%d\n", off, pad, on, dear, cheap, ground, low, attack, first, back);
	return off && pad && on && dear && cheap && ground && low && attack && first && back;
}

static bool plugWorth(void) {
	prefs[PREF_WORTH] = 0;
	static const char* const ITEMS[] = {"empty", "item 4151 1", "item 1351 2", "item 1128 10", "item 995 12345", "item 1511 24"};
	for (int i = 0; i < 6; i++) overCommand(ITEMS[i], 700);
	openTab(TAB_BAG);
	gameFrames(2500);
	int x, y;
	bagCell(27, 320, &x, &y);
	bool off = y == CONTENT_TOP + 1 + 3 * BAG_CELL_H;
	pluginShot(GFX_BOTTOM, "worth_off");
	pluginsShow();
	bool on = pluginPress(PREF_WORTH);
	pluginShot(GFX_BOTTOM, "worth_page");
	pluginsShut();
	openTab(TAB_BAG);
	gameFrames(500);
	long long sum = bagWorth(), whip = itemDef(4151)->cost, axe = itemDef(1351)->cost, plate = itemDef(1127)->cost, logs = itemDef(1511)->cost;
	int count = 0;
	for (int slot = 0; slot < BAG_SLOTS; slot++) if (bagItemAt(slot) == 1511) count++;
	bool right = sum == llrint(whip * 0.6) + 2 * llrint(axe * 0.6) + 10 * llrint(plate * 0.6) + 12345 + count * llrint(logs * 0.6);
	pluginShot(GFX_BOTTOM, "worth_on");
	bagCell(27, 320, &x, &y);
	bool fits = y + BAG_CELL_LOW + panelFont.lineHeight <= CONTENT_BOTTOM && bagSlotAt(x + 20, y + BAG_CELL_LOW - 2, 320) == 27 && bagSlotAt(x + 20, y + BAG_CELL_LOW + 2, 320) < 0;
	bool last = listShot(1511, "worth_list") && listSays("Drop");
	tap(310, 230);
	overCommand("empty", 1200);
	bool empty = bagWorth() == 0;
	pluginsShow();
	bool back = pluginPress(PREF_WORTH) && !prefs[PREF_WORTH] && bagCellH() == BAG_CELL_H;
	pluginsShut();
	fprintf(testOut, "plug worth off=%d on=%d right=%d fits=%d last=%d empty=%d back=%d sum=%lld\n", off, on, right, fits, last, empty, back, sum);
	return off && on && right && fits && last && empty && back;
}

static void bagTapOn(int slot) {
	int x, y;
	bagCell(slot, 320, &x, &y);
	tap(x + 20, y + 20);
}

static void dropTap(void) {
	int x, y, h;
	dropPlace(320, &x, &y, &h);
	tap(x + DROP_W / 2, y + h / 2);
	gameFrames(200);
}

static bool plugDrop(void) {
	prefs[PREF_WORTH] = prefs[PREF_DROP] = 0;
	static const char* const ITEMS[] = {"empty", "item 1511 3", "item 1351 1", "item 1 1", "item 995 500", "item 590 1"};
	for (int i = 0; i < 6; i++) overCommand(ITEMS[i], 700);
	openTab(TAB_BAG);
	pluginsShow();
	bool on = pluginPress(PREF_DROP);
	pluginShot(GFX_BOTTOM, "drop_page");
	bool both = pluginPress(PREF_WORTH);
	pluginsShut();
	openTab(TAB_BAG);
	gameFrames(2500);
	pluginShot(GFX_BOTTOM, "drop_off");
	int logs = findInBag(1511), axe = findInBag(1351), kit = findInBag(1), coins = findInBag(995);
	bagTapOn(logs); // not lit: the first option, which is Use
	bool plain = usingSlot == logs;
	cancelUse();
	gameFrames(200);
	dropTap();
	bool lit = dropLit;
	pluginShot(GFX_BOTTOM, "drop_lit");
	bagTapOn(logs);
	bagTapOn(coins);
	gameFrames(2500);
	bool drops = bagItemAt(logs) < 0 && bagItemAt(coins) < 0 && bagItemAt(axe) == 1351 && dropLit && usingSlot < 0;
	pluginShot(GFX_BOTTOM, "drop_done");
	bool list = listShot(1351, "drop_list") && listSays("Wield") && findInBag(1351) == axe;
	tap(310, 230);
	int x, y, tx, ty;
	bagCell(axe, 320, &x, &y); // moving an item still only moves it
	bagCell(27, 320, &tx, &ty);
	dragStylus(x + 20, y + 20, tx + 20, ty + 20, 0);
	gameFrames(1500);
	bool moved = bagItemAt(27) == 1351;
	bool destroys = false;
	for (int op = 0; op < 5; op++) if (itemDef(1)->iops[op] && strcasecmp(itemDef(1)->iops[op], "Destroy") == 0) destroys = true;
	bagTapOn(kit);
	gameFrames(2000);
	bool asks = destroys && findInBag(1) == kit && dialogActive();
	pluginShot(GFX_BOTTOM, "drop_destroy");
	tap(160, 107); // No
	gameFrames(1500);
	asks = asks && !dialogActive() && findInBag(1) == kit && dropLit;
	openTab(TAB_STATS);
	gameFrames(300);
	bool leaves = panelTab == TAB_STATS && !dropLit;
	openTab(TAB_BAG);
	gameFrames(300);
	leaves = leaves && !dropLit;
	fprintf(testOut, "plug drop on=%d both=%d plain=%d lit=%d drops=%d list=%d moved=%d destroys=%d asks=%d leaves=%d tab=%d\n", on, both, plain, lit, drops, list, moved, destroys, asks, leaves, panelTab);
	pluginsShow();
	bool back = pluginPress(PREF_DROP) && pluginPress(PREF_WORTH) && bagCellH() == BAG_CELL_H;
	pluginsShut();
	fprintf(testOut, "plug drop back=%d\n", back);
	return on && both && plain && lit && drops && list && moved && asks && leaves && back;
}

static int chatCount(int kind, const char* words) {
	int found = 0;
	for (long i = net.chatVersion > NET_CHAT_LINES ? net.chatVersion - NET_CHAT_LINES : 0; i < net.chatVersion; i++)
		if (net.chat[i % NET_CHAT_LINES].kind == kind && strstr(net.chat[i % NET_CHAT_LINES].text, words)) found++;
	return found;
}

// The player writes to itself, so that no second one is needed.
static bool plugReply(void) {
	prefs[PREF_REPLY] = 0;
	replyTo[0] = 0;
	overHome();
	tapWidget(WIDGET_TAB_CHAT);
	testKeyboardText = "not to be sent";
	padKey(KEY_X);
	bool off = testKeyboardText != NULL && !chatCount(NET_CHAT_GAME, "Nobody has sent");
	testKeyboardText = NULL;
	pluginsShow();
	bool on = pluginPress(PREF_REPLY);
	pluginShot(GFX_BOTTOM, "reply_page");
	pluginsShut();
	tapWidget(WIDGET_TAB_CHAT);
	padKey(KEY_X);
	bool nobody = chatCount(NET_CHAT_GAME, "Nobody has sent") == 1;
	testKeyboardText = "cwalk1";
	testKeyboardNext = "are you there";
	tapWidget(WIDGET_CHAT_PRIVATE);
	gameFrames(2500);
	bool from = chatCount(NET_CHAT_FROM, "are you there") == 1 && strcasecmp(replyTo, "cwalk1") == 0;
	testKeyboardText = "by the X button";
	padKey(KEY_X);
	gameFrames(2500);
	bool key = chatCount(NET_CHAT_TO, "by the X button") == 1;
	testKeyboardText = "by the Reply button";
	tapWidget(WIDGET_CHAT_REPLY);
	gameFrames(2500);
	bool button = chatCount(NET_CHAT_TO, "by the Reply button") == 1;
	pluginShot(GFX_BOTTOM, "reply_chat");
	pluginShot(GFX_TOP, "reply_game");
	pressControlsOpen();
	gameFrames(200);
	pageScroll = controlsTotal(320) * 53 / 100;
	panelDirty = true;
	pluginShot(GFX_BOTTOM, "reply_controls");
	closeControls();
	// A name still counts once a busy chat has pushed the line out.
	for (int i = 0; i < NET_CHAT_LINES + 5; i++) {
		net_say(&net, "busy");
		if (i % 20 == 0) gameFrames(40);
	}
	testKeyboardText = "after a busy chat";
	padKey(KEY_X);
	gameFrames(2500);
	bool busy = chatCount(NET_CHAT_TO, "after a busy chat") == 1;
	pluginsShow();
	bool back = pluginPress(PREF_REPLY) && !prefs[PREF_REPLY];
	pluginsShut();
	fprintf(testOut, "plug reply off=%d on=%d nobody=%d from=%d key=%d button=%d busy=%d back=%d to=%s\n", off, on, nobody, from, key, button, busy, back, replyTo);
	return off && on && nobody && from && key && button && busy && back;
}

static void groundPutAt(int dx, int dy, int id, int amount) {
	groundPut(id, amount);
	net.ground[net.groundCount - 1].x = (u8)(net.localX + dx);
	net.ground[net.groundCount - 1].y = (u8)(net.localY + dy);
}

static const char* groundSays(int dx, int dy, int line) {
	for (int i = 0; i < groundNameCount; i++)
		if (groundNames[i].x == net.localX + dx && groundNames[i].y == net.localY + dy && line < groundNames[i].count) return groundNames[i].lines[line].text;
	return "";
}

static bool groundPick(const char* words) {
	groundPoint();
	padKey(KEY_Y);
	for (int i = 0; menuOpen && i < menuCount; i++) if (strstr(menuEntries[i].label, words)) {
		runEntry(&menuEntries[i]);
		menuOpen = false;
		gameFrames(300);
		return true;
	}
	if (menuOpen) padKey(KEY_B);
	return false;
}

static bool plugGround(void) {
	bool wasOn = prefs[PREF_GROUND] != 0;
	prefs[PREF_GROUND] = prefs[PREF_GROUND_PRICE] = groundLeast = 0;
	groundTaggedCount = groundHiddenCount = 0;
	overHome();
	overCommand("empty", 700);
	int had = net.groundCount, prices = groundPriceCount;
	groundPut(4151, 1); // at 0,-2
	groundPut(526, 1);
	groundPut(526, 1);
	groundPutAt(-3, 1, 995, 12345);
	groundPutAt(3, -1, 1351, 1);
	groundPutAt(2, 3, 1128, 10);
	gameFrames(2000);
	bool off = groundShown == 0;
	pluginsShow();
	bool on = pluginPress(PREF_GROUND);
	pluginShot(GFX_BOTTOM, "ground_page");
	pluginsShut();
	gameFrames(500);
	bool names = groundShown >= 5 && strncmp(groundSays(0, -2, 0), "Abyssal whip ", 13) == 0 && strncmp(groundSays(0, -2, 1), "Bones (2) ", 10) == 0 && strcmp(groundSays(-3, 1, 0), "Coins (12.3K)") == 0;
	bool dear = groundPrice(4151) > 0 && strstr(groundSays(0, -2, 0), "M") != NULL && groundPrice(groundBase(1128)) == groundPrice(1127);
	fprintf(testOut, "  '%s' '%s' '%s' '%s' '%s' prices=%d\n", groundSays(0, -2, 0), groundSays(0, -2, 1), groundSays(-3, 1, 0), groundSays(3, -1, 0), groundSays(2, 3, 0), prices);
	pluginShot(GFX_TOP, "ground_few");
	groundPoint();
	padKey(KEY_Y);
	bool list = menuOpen && listSays("Tag Bones") && listSays("Hide Bones") && listPlace("Tag") > listPlace("Walk here");
	pluginShot(GFX_TOP, "ground_list");
	if (menuOpen) padKey(KEY_B);
	bool marks = groundPick("Tag Bones") && strncmp(groundSays(0, -2, 0), "Bones", 5) == 0 && groundPick("Hide Abyssal whip") && !groundSays(0, -2, 1)[0];
	groundMarksLoad();
	marks = marks && groundTaggedCount == 1 && groundHiddenCount == 1;
	pluginsShow();
	int row = 0;
	while (PLUGINS[row].pref != PREF_GROUND) row++;
	scrollList(&pageScroll, row * PLUGIN_ROW_H - 80, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
	pluginShot(GFX_BOTTOM, "ground_row");
	tap(100, PAGE_TOP + 2 + row * PLUGIN_ROW_H + 20 - pageScroll); // beside the button
	bool inside = pluginInside == row && prefs[PREF_GROUND] == 1;
	pluginShot(GFX_BOTTOM, "ground_set0");
	testKeyboardText = "25500";
	tap(250, PAGE_TOP + 2 + PLUGIN_ROW_H + 20);
	inside = inside && groundLeast == 25500;
	tap(250, PAGE_TOP + 2 + 20);
	inside = inside && prefs[PREF_GROUND_PRICE] == 1;
	pluginShot(GFX_BOTTOM, "ground_set1");
	tap(250, PAGE_TOP + 2 + 20);
	tap(250, PAGE_TOP + 2 + 20);
	testKeyboardText = "";
	tap(250, PAGE_TOP + 2 + PLUGIN_ROW_H + 20); // nothing typed changes nothing
	testKeyboardText = NULL;
	groundLeast = 0;
	groundMarksLoad();
	inside = inside && prefs[PREF_GROUND_PRICE] == 0 && groundLeast == 25500 && groundTaggedCount == 1;
	pluginsShut(); // back to the list, where it was
	inside = inside && pluginsOpen && pluginInside < 0 && pageScroll > 0;
	pluginsShut();
	inside = inside && !pluginsOpen;
	gameFrames(300);
	bool least = !groundSays(3, -1, 0)[0] && groundSays(2, 3, 0)[0] && groundSays(0, -2, 0)[0];
	pluginShot(GFX_TOP, "ground_marks");
	groundLeast = 0;
	gameFrames(100);
	marks = marks && groundPick("Untag Bones") && groundPick("Unhide Abyssal whip") && groundTaggedCount == 0 && groundHiddenCount == 0;
	static const int MANY[] = {1127, 1333, 554, 1511, 2309, 590};
	for (int i = 0; i < 6; i++) groundPut(MANY[i], 1);
	swapScreens();
	gameFrames(1500);
	bool more = strcmp(groundSays(0, -2, 3), "+5 more") == 0;
	pluginShot(GFX_BOTTOM, "ground_pile");
	swapScreens();
	for (int x = -6; x <= 6; x++) for (int y = -4; y <= 6; y++) if (x || y) groundPutAt(x, y, MANY[(x + y + 20) % 6], 1);
	gameFrames(2500);
	int verts = overlayVerts, ours = groundVerts, lines = groundShown;
	bool many = lines > 3 && lines <= GROUND_LABELS + 1 && ours <= GROUND_ROOM && verts < OVERLAY_VERTS;
	pluginShot(GFX_TOP, "ground_many");
	net.groundCount = had;
	net.groundVersion++;
	prefs[PREF_GROUND] = 1;
	pluginsShow();
	bool back = pluginPress(PREF_GROUND) && !prefs[PREF_GROUND];
	pluginsShut();
	prefs[PREF_GROUND] = wasOn;
	fprintf(testOut, "plug ground off=%d on=%d names=%d dear=%d list=%d marks=%d inside=%d least=%d more=%d many=%d back=%d lines=%d verts=%d,%d\n", off, on, names, dear, list, marks, inside, least, more, many, back, lines, ours, verts);
	return off && on && names && dear && list && marks && inside && least && more && many && back;
}

// The nearest other player who is on the screen, clear of its edges.
static NetNpc* nameSomeone(int width) {
	NetNpc* best = NULL;
	float least = 1e9f;
	for (int i = 0; i < net.playerCount; i++) {
		NetNpc* n = &net.players[i];
		int x, y;
		float dx = n->viewX - net.self.viewX, dy = n->viewY - net.self.viewY;
		if (!n->placed || !net.looks[n->index].valid || !projectHead(n, width, &x, &y) || x < 60 || x > width - 60 || y < 60 || y > 200 || dx * dx + dy * dy >= least) continue;
		least = dx * dx + dy * dy;
		best = n;
	}
	return best;
}

static bool namesApart(void) {
	for (int i = 0; i < speechCount; i++) for (int k = 0; k < i; k++) {
		bool across = abs(speechAt[i].x - speechAt[k].x) < speechAt[i].half + speechAt[k].half - 2;
		if (across && speechAt[i].bottom > speechAt[k].bottom - speechAt[k].height && speechAt[k].bottom > speechAt[i].bottom - speechAt[i].height) return false;
	}
	return true;
}

// The server's own bots are the other players.
static bool plugNames(void) {
	prefs[PREF_NAMES] = 0;
	overHome();
	for (int t = 0; t < 60 && !nameSomeone(400); t++) gameFrames(500);
	bool off = namesShown == 0;
	pluginsShow();
	bool on = pluginPress(PREF_NAMES);
	pluginShot(GFX_BOTTOM, "names_page");
	pluginsShut();
	for (int t = 0; t < 60 && !(nameSomeone(400) && namesShown); t++) gameFrames(500);
	bool few = namesShown > 0 && namesShown <= NAMES_MOST;
	pluginShot(GFX_TOP, "names_few");
	// Speech and a health bar that only this side knows of.
	bool talks = false;
	for (int t = 0; t < 60 && !talks; t++) {
		NetNpc* n = nameSomeone(400);
		if (n) {
			snprintf(n->overhead, sizeof(n->overhead), "Selling lobsters");
			n->overheadColour = n->overheadEffect = 0;
			n->overheadNew = 1;
			n->bar = 150;
			n->barNew = 1;
			gameFrames(100);
			int x = 0, y = 0;
			talks = namesShown > 0 && speechCount > namesShown && namesApart() && projectHead(n, 400, &x, &y) && y - speechAt[namesShown].bottom < 36;
			if (speechCount > namesShown) fprintf(testOut, "  talk %d over a head at %d, names %d\n", speechAt[namesShown].bottom, y, namesShown);
			if (talks) capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_names_talk.bmp");
		}
		if (!talks) gameFrames(500);
	}
	overCommand("tele 3165 3482", 6000); // where many stand together
	int most = 0, verts = 0, ours = 0, around = 0;
	bool apart = true;
	for (int t = 0; t < 40; t++) {
		gameFrames(250);
		apart = apart && namesApart();
		if (namesShown > most || t == 0) {
			most = namesShown;
			ours = nameVerts;
			for (int i = 0; i < namesShown; i++) if (cornerTaken(speechAt[i].x + speechAt[i].half - 3, speechAt[i].bottom - speechAt[i].height, 400)) apart = false;
			around = net.playerCount;
			capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_names_crowd.bmp");
		}
		if (overlayVerts > verts) verts = overlayVerts;
	}
	bool crowd = most > 2 && most <= NAMES_MOST && ours <= NAMES_ROOM && verts <= OVERLAY_VERTS && apart;
	// Many more than the test server has, for one drawing only: with room, and with the overlay nearly full.
	int full = 0, tight = 0, tightVerts = 0, had = net.playerCount, more = NET_MAX_PLAYERS - had < 60 ? NET_MAX_PLAYERS - had : 60;
	NetNpc* kept = malloc(sizeof(NetNpc) * more);
	if (kept && had > 0) {
		int begin = overlayVerts, others = groundOthers, speeches = speechCount;
		memcpy(kept, net.players + had, sizeof(NetNpc) * more);
		for (int i = 0; i < more; i++) {
			net.players[had + i] = net.players[i % had];
			net.players[had + i].viewX = net.self.viewX + i % 10 - 5;
			net.players[had + i].viewY = net.self.viewY + i / 10;
		}
		net.playerCount = had + more;
		overlayVerts = speechCount = groundOthers = 0;
		putPlayerNames(400);
		full = namesShown;
		apart = apart && namesApart();
		speechCount = overlayVerts = 0;
		groundOthers = overlayMost - 600 - 1500;
		putPlayerNames(400);
		tight = namesShown;
		tightVerts = nameVerts;
		net.playerCount = had;
		memcpy(net.players + had, kept, sizeof(NetNpc) * more);
		overlayVerts = begin;
		groundOthers = others;
		speechCount = speeches;
	}
	free(kept);
	crowd = crowd && apart && full > 2 && full <= NAMES_MOST && tight < full && tightVerts <= 1500;
	fprintf(testOut, "  of %d more: %d names, %d in little room, verts %d\n", more, full, tight, tightVerts);
	swapScreens();
	gameFrames(1500);
	pluginShot(GFX_BOTTOM, "names_bottom");
	swapScreens();
	overHome();
	pluginsShow();
	bool back = pluginPress(PREF_NAMES) && !prefs[PREF_NAMES];
	pluginsShut();
	fprintf(testOut, "plug names off=%d on=%d few=%d talks=%d crowd=%d back=%d most=%d around=%d apart=%d verts=%d,%d at=%d,%d\n", off, on, few, talks, crowd, back, most, around, apart, ours, verts, net_world_x(&net), net_world_y(&net));
	return off && on && few && talks && crowd && back;
}

static bool settingsOpen(int pref) {
	for (int i = 0; i < PLUGIN_COUNT; i++) if (PLUGINS[i].pref == pref) {
		int was = prefs[pref];
		scrollList(&pageScroll, i * PLUGIN_ROW_H - 80, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
		tap(100, PAGE_TOP + 2 + i * PLUGIN_ROW_H + 20 - pageScroll);
		return pluginInside == i && prefs[pref] == was;
	}
	return false;
}

static void settingTap(int row) {
	scrollList(&pageScroll, row * PLUGIN_ROW_H - 80, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
	tap(150, PAGE_TOP + 2 + row * PLUGIN_ROW_H + 20 - pageScroll);
}

// Every page: a picture, each choice round once, each number typed and put back.
static bool plugPages(void) {
	bool all = true;
	const int dear = dearLeast;
	pluginsShow();
	for (int p = 0; p < PLUGIN_COUNT; p++) {
		char name[24];
		bool good = settingsOpen(PLUGINS[p].pref);
		snprintf(name, sizeof(name), "set_%d", p);
		pluginShot(GFX_BOTTOM, name);
		for (int row = 0; good && row < pluginRows(); row++) {
			int at = pluginSettingAt(row), *number = PLUGIN_SETTINGS[at].number, had = number ? *number : 0;
			if (number) {
				testKeyboardText = "123456";
				settingTap(row);
				good = *number == 123456;
				*number = 7;
				if (number == &groundLeast) groundMarksLoad();
				else pluginNumbersLoad();
				good = good && *number == 123456; // it was kept on the card
				char back[12];
				snprintf(back, sizeof(back), "%d", had);
				testKeyboardText = back;
				settingTap(row);
				testKeyboardText = NULL;
				good = good && *number == had;
			} else if (PLUGIN_SETTINGS[at].steps) {
				settingTap(row);
				good = prefs[PLUGIN_SETTINGS[at].pref] == METRO_USUAL + 1;
				prefs[PLUGIN_SETTINGS[at].pref] = 0;
			} else if (PLUGIN_SETTINGS[at].run && PLUGIN_SETTINGS[at].plugin == PREF_TILES) {
				tileMarkAdd(3200, 3200, 0);
				settingTap(row);
				good = pluginSure && tileMarkCount > 0;
				settingTap(row);
				good = good && !tileMarkCount;
			} else if (PLUGIN_SETTINGS[at].run) {
				groundTaggedCount = groundHiddenCount = 1;
				settingTap(row);
				good = pluginSure && groundTaggedCount == 1;
				settingTap(row);
				good = good && !groundTaggedCount && !groundHiddenCount;
			} else if (PLUGIN_SETTINGS[at].colours) {
				settingTap(row);
				good = prefs[PLUGIN_SETTINGS[at].pref] > 0;
				prefs[PLUGIN_SETTINGS[at].pref] = 0;
			} else {
				int choices = 0, pref = PLUGIN_SETTINGS[at].pref;
				while (choices < 4 && PLUGIN_SETTINGS[at].choices[choices]) choices++;
				for (int i = 1; good && i <= choices; i++) {
					settingTap(row);
					good = prefs[pref] == i % choices;
				}
			}
			if (!good) fprintf(testOut, "  setting %s of %s\n", PLUGIN_SETTINGS[at].name, PLUGINS[p].name);
		}
		if (p == 10) {
			scrollList(&pageScroll, 9999, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
			pluginShot(GFX_BOTTOM, "set_ground_end");
		}
		pluginsShut();
		good = good && pluginInside < 0 && pluginsOpen;
		all = all && good;
	}
	pluginsShut();
	return all && dearLeast == dear && !pluginsOpen;
}

// What the settings change in the game.
static bool plugSettings(void) {
	for (int i = PREF_SLAYER; i < PREF_COUNT; i++) prefs[i] = 0;
	bool pages = plugPages();
	overHome();
	// Slayer Tracker
	overCommand("setslayertask 1615 142", 1500);
	prefs[PREF_SLAYER] = prefs[PREF_SLAYER_SHOW] = 1;
	gameFrames(200);
	bool slayer = slayerBox.shown;
	slayerChanged -= SLAYER_SHOW_MS + 100;
	gameFrames(100);
	slayer = slayer && !slayerBox.shown;
	overCommand("setslayertask 1615 141", 1500);
	slayer = slayer && slayerBox.shown;
	// XP
	prefs[PREF_SLAYER] = 0;
	prefs[PREF_XP_DROPS] = prefs[PREF_XP_TOTAL] = prefs[PREF_TOTAL_COUNT] = 1;
	xpLeast = 100;
	gameFrames(XP_SETTLE_MS + 500);
	long long before = totalXp() - totalStart;
	overCommand("addxp 8 25", 1000);
	bool xp = xpDropCount == 0;
	net_command(&net, "addxp 8 100");
	xp = xpShot(GFX_TOP, 1, 75, "set_session") && xp && totalXp() - totalStart - before == 125;
	prefs[PREF_XP_SPEED] = 1;
	xpDropCount = 0;
	xpGained(8, 500);
	gameFrames(1000);
	float slow = xpDrops[0].y;
	xpDropCount = 0;
	prefs[PREF_XP_SPEED] = 2;
	xpGained(8, 500);
	gameFrames(1000);
	xp = xp && (!xpDropCount || xpDrops[0].y < slow - 15);
	xpDropCount = xpLeast = 0;
	prefs[PREF_XP_DROPS] = prefs[PREF_XP_TOTAL] = 0;
	// XP Globes, without the server: the gains of skills that are not at 99
	prefs[PREF_GLOBES] = 1;
	prefs[PREF_GLOBE_MANY] = 1;
	prefs[PREF_GLOBE_STAY] = 2;
	gameFrames(300);
	int32_t had[3] = {net.skillXp[8], net.skillXp[0], net.skillXp[18]};
	net.skillXp[8] = net.skillXp[0] = net.skillXp[18] = 5000;
	memcpy(xpSeen, net.skillXp, sizeof(xpSeen));
	u32 now = (u32)nowMs();
	globeGained(8, 100, now);
	globeGained(0, 100, now + 1);
	globeGained(18, 100, now + 2);
	bool globe = globeCount == 2;
	gameFrames(2000);
	globe = globe && globesShown == 2;
	gameFrames(1300);
	globe = globe && globeCount == 0;
	net.skillXp[8] = had[0], net.skillXp[0] = had[1], net.skillXp[18] = had[2];
	memcpy(xpSeen, net.skillXp, sizeof(xpSeen));
	prefs[PREF_GLOBES] = 0;
	// Names in lists
	prefs[PREF_CLUES] = prefs[PREF_CLUE_SHORT] = prefs[PREF_DEAR] = 1;
	prefs[PREF_DEAR_COLOUR] = 3;
	bool lists = strcmp(itemListName(itemDef(2681)), "Clue scroll (H)") == 0;
	int cost = itemDef(1333)->cost;
	dearLeast = cost;
	itemListName(itemDef(1333));
	lists = lists && itemListLast && itemListRgb == 0xFF66B2;
	dearLeast = cost + 1;
	itemListName(itemDef(1333));
	lists = lists && !itemListLast;
	dearLeast = 1000;
	// Attack First
	NpcDef foe = {0};
	foe.ops[0] = "Attack";
	foe.combatLevel = selfCombat() + 20;
	prefs[PREF_ATTACK] = prefs[PREF_ATTACK_WITHIN] = 1;
	bool attack = npcOptionLow(&foe, 0);
	prefs[PREF_ATTACK_WITHIN] = 2;
	attack = attack && !npcOptionLow(&foe, 0);
	prefs[PREF_ATTACK] = 0;
	attack = attack && npcOptionLow(&foe, 0);
	// The inventory
	static const char* const ITEMS[] = {"empty", "item 4151 1", "item 1511 3", "item 995 500"};
	for (int i = 0; i < 4; i++) overCommand(ITEMS[i], 700);
	prefs[PREF_WORTH] = prefs[PREF_WORTH_PRICE] = prefs[PREF_WORTH_NO_COINS] = 1;
	bool worth = groundPriceCount > 0 && bagWorth() == groundPrice(4151) + 3 * groundPrice(1511);
	prefs[PREF_WORTH_NO_COINS] = 0;
	worth = worth && bagWorth() == groundPrice(4151) + 3 * groundPrice(1511) + 500;
	prefs[PREF_DROP] = prefs[PREF_DROP_ONCE] = 1;
	dropKeep = 5000;
	openTab(TAB_BAG);
	gameFrames(2000);
	int whip = findInBag(4151), logs = findInBag(1511);
	dropTap();
	bagTapOn(whip);
	gameFrames(1200);
	bool drop = bagItemAt(whip) == 4151 && dropLit && chatCount(NET_CHAT_GAME, "worth too much") == 1;
	fprintf(testOut, "  drop whip=%d at=%d now=%d lit=%d refused=%d", whip, 4151, bagItemAt(whip), dropLit, chatCount(NET_CHAT_GAME, "worth too much"));
	pluginShot(GFX_BOTTOM, "set_drop");
	pluginShot(GFX_TOP, "set_drop_top");
	bagTapOn(logs);
	for (int t = 0; t < 60 && bagItemAt(logs) >= 0; t++) gameFrames(100); // the server takes its time
	drop = drop && bagItemAt(logs) < 0 && !dropLit;
	fprintf(testOut, " logs=%d now=%d lit=%d at=%d,%d\n", logs, bagItemAt(logs), dropLit, net_world_x(&net), net_world_y(&net));
	prefs[PREF_WORTH] = prefs[PREF_DROP] = dropKeep = 0;
	// Quick Reply
	prefs[PREF_REPLY] = 1;
	prefs[PREF_REPLY_WITH] = 2;
	replyTo[0] = 0;
	tapWidget(WIDGET_TAB_CHAT);
	int said = chatCount(NET_CHAT_GAME, "Nobody has sent");
	padKey(KEY_X);
	bool reply = chatCount(NET_CHAT_GAME, "Nobody has sent") == said;
	tapWidget(WIDGET_CHAT_REPLY);
	gameFrames(200);
	reply = reply && chatCount(NET_CHAT_GAME, "Nobody has sent") == said + 1;
	prefs[PREF_REPLY_WITH] = 1;
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(320, widgets);
	for (int i = 0; i < count; i++) if (widgets[i].id == WIDGET_CHAT_REPLY) reply = false;
	padKey(KEY_X);
	reply = reply && chatCount(NET_CHAT_GAME, "Nobody has sent") == said + 2;
	prefs[PREF_REPLY] = 0;
	fprintf(testOut, "  reply said=%d now=%d\n", said, chatCount(NET_CHAT_GAME, "Nobody has sent"));
	pluginShot(GFX_TOP, "set_reply_top");
	// Ground Items
	int lay = net.groundCount;
	prefs[PREF_GROUND] = 1;
	prefs[PREF_GROUND_LINES] = 2;
	prefs[PREF_GROUND_MANY] = 2;
	groundLeast = 0; // whatever was saved, so that none is worth too little to have a name
	static const int MANY[] = {4151, 1127, 1333, 554, 1511, 2309};
	for (int i = 0; i < 6; i++) groundPut(MANY[i], 1);
	for (int x = -6; x <= 6; x += 2) for (int y = 0; y <= 6; y += 2) if (x || y) groundPutAt(x, y, MANY[(x + y + 20) % 6], 1);
	// What an item is called may still be on its way from the card, and until then it is not counted.
	bool ground = false;
	for (int t = 0; t < 100 && !ground; t++) {
		gameFrames(100);
		ground = strncmp(groundSays(0, -2, 0), "Abyssal", 7) == 0 && strcmp(groundSays(0, -2, 1), "+5 more") == 0 && groundShown > 1 && groundShown <= 5;
	}
	fprintf(testOut, "  ground '%s' '%s' shown=%d\n", groundSays(0, -2, 0), groundSays(0, -2, 1), groundShown);
	pluginShot(GFX_TOP, "set_ground");
	net.groundCount = lay;
	net.groundVersion++;
	prefs[PREF_GROUND] = 0;
	// Player Names
	prefs[PREF_NAMES] = prefs[PREF_NAMES_SELF] = 1;
	gameFrames(300);
	bool names = namesShown > 0 && nameWanted(&net.self);
	pluginShot(GFX_TOP, "set_names");
	prefs[PREF_NAMES_WHO] = 1;
	gameFrames(100);
	names = names && namesShown == 1; // none of the others is a friend
	NetNpc* other = NULL;
	for (int t = 0; t < 60 && !(other = nameSomeone(400)); t++) gameFrames(500);
	if (other) {
		NetFriend first = net.friends[0];
		int friends = net.friendCount;
		net.friends[0].key = net_name_key(nameLook(other)->name);
		net.friends[0].world = 1;
		if (!friends) net.friendCount = 1;
		names = names && nameWanted(other);
		net.friends[0] = first;
		net.friendCount = friends;
		names = names && !nameWanted(other);
	} else names = false;
	for (int i = PREF_SLAYER; i < PREF_COUNT; i++) prefs[i] = 0;
	prefsSave();
	fprintf(testOut, "plug settings pages=%d slayer=%d xp=%d globe=%d lists=%d attack=%d worth=%d drop=%d reply=%d ground=%d names=%d prices=%d\n", pages, slayer, xp, globe, lists, attack, worth, drop, reply, ground, names, groundPriceCount);
	return pages && slayer && xp && globe && lists && attack && worth && drop && reply && ground && names;
}

// Whether what the game has at the top is clear of the bar, or back in its place without it.
static bool statusClear(int room) {
	bool clear = orbY[0] == orbPlace((gameOnBottom ? 320 : 400) - ORB_W - 3, 3 + room) && barRoom() == room;
	for (int i = 0; i < overlayPartCount; i++) if (overlayParts[i].h + room <= SCREEN_H && overlayParts[i].y < room) clear = false;
	return clear;
}

static bool plugStatus(void) {
	prefs[PREF_STATUS] = prefs[PREF_STATUS_CLOCK] = prefs[PREF_STATUS_BATTERY] = 0;
	gameFrames(200);
	bool off = !bar.shown && statusClear(0);
	pluginsShow();
	bool on = pluginPress(PREF_STATUS);
	pluginShot(GFX_BOTTOM, "status_page");
	on = settingsOpen(PREF_STATUS) && on;
	pluginShot(GFX_BOTTOM, "status_set");
	pluginsShut();
	pluginsShut();
	openTab(TAB_BAG);
	gameFrames(300);
	on = on && bar.shown && statusClear(BAR_H);
	fprintf(testOut, "  status wifi=%d percent=%d steps=%d charging=%d verts=%d\n", bar.wifi, bar.percent, bar.steps, bar.charging, bar.verts);
	pluginShot(GFX_TOP, "status_top");
	memset(prefs, 0, sizeof(prefs)); // it is still on after a new start
	prefsLoad();
	bool kept = prefs[PREF_STATUS] == 1;
	// Every kind of time, and every charge
	char text[16];
	static const struct { long at; const char *twelve, *whole; } TIMES[] = {{0, "12:00 AM", "00:00"}, {43200, "12:00 PM", "12:00"}, {46799, "12:59 PM", "12:59"}, {46800, "1:00 PM", "13:00"}, {86399, "11:59 PM", "23:59"}};
	bool clock = true;
	for (int i = 0; i < 5; i++) {
		prefs[PREF_STATUS_CLOCK] = 0;
		barClock(TIMES[i].at, text, sizeof(text));
		clock = clock && strcmp(text, TIMES[i].twelve) == 0;
		prefs[PREF_STATUS_CLOCK] = 1;
		barClock(TIMES[i].at, text, sizeof(text));
		clock = clock && strcmp(text, TIMES[i].whole) == 0;
	}
	prefs[PREF_STATUS_CLOCK] = 0;
	bar.held = true;
	int most = 0;
	for (int wifi = 0; wifi <= 3; wifi++) for (int percent = -1; percent <= 100; percent++) {
		bar.wifi = wifi;
		bar.percent = percent;
		bar.steps = percent < 0 ? wifi : -1;
		gameFrames(1);
		if (bar.verts > most) most = bar.verts;
	}
	// With everything else that can be up there
	bar.wifi = 1, bar.percent = 14, bar.charging = false;
	overCommand("setslayertask 1615 142", 1500);
	prefs[PREF_SLAYER] = prefs[PREF_XP_DROPS] = prefs[PREF_XP_TOTAL] = prefs[PREF_GLOBES] = prefs[PREF_NAMES] = 1;
	gameFrames(XP_SETTLE_MS + 500);
	net_command(&net, "addxp 8 25");
	net_command(&net, "addxp 18 3");
	bool all = xpShot(GFX_TOP, 1, 80, "status_all") && slayerBox.shown && slayerBox.y == orbY[1] + ORB_H + ORB_GAP;
	if (globesShown) all = all && globeSpot.top >= GLOBE_TOP + BAR_H;
	prefs[PREF_SLAYER] = prefs[PREF_XP_DROPS] = prefs[PREF_XP_TOTAL] = prefs[PREF_GLOBES] = prefs[PREF_NAMES] = 0;
	swapScreens();
	bar.wifi = 2, bar.percent = 63, bar.charging = true;
	prefs[PREF_STATUS_CLOCK] = 1;
	pluginShot(GFX_BOTTOM, "status_bottom");
	bool low = bar.shown && statusClear(BAR_H);
	swapScreens();
	prefs[PREF_STATUS_CLOCK] = 0;
	bar.charging = false;
	// What the server opens at the top moves too: the Wilderness, whose level is a picture of its own
	bar.held = false;
	overCommand("tele 3244 3530 0", 5000);
	pluginShot(GFX_TOP, "status_wild");
	int parts = overlayPartCount;
	bool wild = parts > 0 && statusClear(BAR_H);
	overHome();
	pluginsShow();
	bool back = pluginPress(PREF_STATUS) && !prefs[PREF_STATUS];
	pluginsShut();
	gameFrames(300);
	fprintf(testOut, "  status back=%d shown=%d room=%d orb=%d parts=%d at=%d,%d\n", back, bar.shown, barRoom(), orbY[0], overlayPartCount, net_world_x(&net), net_world_y(&net));
	back = back && !bar.shown && statusClear(0);
	fprintf(testOut, "plug status off=%d on=%d kept=%d clock=%d all=%d low=%d wild=%d parts=%d back=%d most=%d of %d\n", off, on, kept, clock, all, low, wild, parts, back, most, BAR_VERTS);
	return off && on && kept && clock && all && low && wild && back && most < BAR_VERTS;
}

// ---- NPC Highlight ----

// Someone who is only here for one picture. The server knows nothing of them, so the game must not run on with them.
static void linePut(const NetNpc* like, bool player, float dx, float dy, int angle) {
	if (player ? net.playerCount >= NET_MAX_PLAYERS : net.npcCount >= NET_MAX_NPCS) return;
	NetNpc* n = player ? &net.players[net.playerCount++] : &net.npcs[net.npcCount++];
	*n = *like;
	if (player) n->index = NET_SELF_ID; // dressed as the player is
	n->viewX = net.self.viewX + dx;
	n->viewY = net.self.viewY + dy;
	n->viewAngle = (float)(angle & 2047);
	n->crowded = 0;
}

// The tallest, since the line round a rat or a spider is hardly there.
static NetNpc* lineFind(int group) {
	NetNpc* best = NULL;
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcHere(net.npcs[i].type) ? npcShown(net.npcs[i].type) : NULL;
		if (d && d->interactive && d->size == 1 && net.npcs[i].hasModel && net.npcs[i].placed && npcIsEnemy(d) == (group == OUTLINE_ENEMY) && (!best || npcModelTop(net.npcs[i].modelKey) > npcModelTop(best->modelKey))) best = &net.npcs[i];
	}
	return best;
}

typedef struct { long colour[OUTLINE_GROUPS], other; } LineCount;

// The same picture without and with lines: all that is different has to be in the colour of one of them. It is taken without
// a second time, as shadows and land that were still on their way may have changed it. The see-through boxes in the corners
// on the right, which lines show through, do not count.
static LineCount linePicture(const char* name, bool keep) {
	static u8 *without = NULL, *with, *again;
	int drifted = 0;
	LineCount out = {{0}, 0};
	char path[96];
	if (!without) without = malloc(FB_BYTES * 3);
	if (!without) return out;
	with = without + FB_BYTES;
	again = with + FB_BYTES;
	prefs[PREF_OUTLINE] = 0;
	renderFrames(3);
	captureTop(without);
	prefs[PREF_OUTLINE] = 1;
	renderFrames(3);
	captureTop(with);
	const int lines = outlineCount, rowsCopied = outlineRowsCopied;
	const long looked = outlinePixels;
	const unsigned long draws = drawCalls, tris = trisSubmitted;
	const float commands = commandsLast;
	prefs[PREF_OUTLINE] = 0;
	renderFrames(3);
	captureTop(again);
	prefs[PREF_OUTLINE] = 1;
	renderFrames(1); // what it counted is looked at afterwards
	for (int i = 0; i < gameBytes(); i += 3) {
		if (memcmp(with + i, without + i, 3) == 0) continue;
		int x = i / 720, y = 239 - i / 3 % 240;
		if (x >= (gameOnBottom ? 320 : 400) - 55 && (y < 48 || y >= 210)) continue;
		if (memcmp(again + i, without + i, 3) != 0) {
			drifted++;
			continue;
		}
		u32 rgb = (u32)with[i + 2] << 16 | (u32)with[i + 1] << 8 | with[i];
		int group = 0;
		while (group < OUTLINE_GROUPS && OUTLINE_RGB[outlineColour(group)] != rgb) group++;
		if (group < OUTLINE_GROUPS) out.colour[group]++;
		else if (out.other++ < 6) fprintf(testOut, "  line %s: pixel %d %d from %02x%02x%02x to %06lx\n", name, x, y, without[i + 2], without[i + 1], without[i], (unsigned long)rgb);
	}
	if (keep) {
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_plug_line_%s.bmp", name);
		writeBmp(path, with, gameOnBottom ? 320 : 400);
	}
	fprintf(testOut, "  line %s npcs=%ld enemies=%ld players=%ld other=%ld drifted=%d lines=%d looked_at=%ld rows=%d draws=%lu tris=%lu cmd=%.3f\n", name, out.colour[0], out.colour[1], out.colour[2], out.other, drifted, lines, looked, rowsCopied, draws, tris, commands);
	fflush(testOut);
	return out;
}

static bool plugHighlight(void) {
	for (int i = PREF_OUTLINE; i <= PREF_OUTLINE_WIDTH; i++) prefs[i] = 0;
	gameFrames(300);
	bool off = outlineCount == 0 && outlineRowsCopied == 0;
	// The pages
	pluginsShow();
	bool on = pluginPress(PREF_OUTLINE);
	pluginShot(GFX_BOTTOM, "line_list");
	on = settingsOpen(PREF_OUTLINE) && on;
	pluginShot(GFX_BOTTOM, "line_set");
	for (int i = 0; i < OUTLINE_COLOURS; i++) { // each colour of the second row, where a finger would go
		scrollList(&pageScroll, 0, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
		tap((pluginColourLeft(i, 320) + pluginColourLeft(i + 1, 320)) / 2, PAGE_TOP + 2 + PLUGIN_ROW_H + 20 - pageScroll);
		on = on && outlineColour(OUTLINE_NPC) == i && prefs[PREF_OUTLINE_COLOUR + 1] == 0;
	}
	settingTap(0);
	on = on && prefs[PREF_OUTLINE_NO_NPCS] == 1;
	memset(prefs, 0, sizeof(prefs)); // all of it is still so after a new start
	prefsLoad();
	bool kept = prefs[PREF_OUTLINE] == 1 && prefs[PREF_OUTLINE_NO_NPCS] == 1 && outlineColour(OUTLINE_NPC) == OUTLINE_COLOURS - 1 && outlineColour(OUTLINE_ENEMY) == 2;
	pluginShot(GFX_BOTTOM, "line_changed");
	scrollList(&pageScroll, 9999, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
	pluginShot(GFX_BOTTOM, "line_end");
	pluginsShut();
	pluginsShut();
	for (int i = PREF_OUTLINE + 1; i <= PREF_OUTLINE_WIDTH; i++) prefs[i] = 0;
	prefsSave();
	openTab(TAB_BAG);

	// As it is in play, with the game going on
	const float askedYaw = yaw, askedPitch = pitch, askedZoom = zoom;
	overCommand("tele 3222 3219 0", 8000);
	pitch = 300 * CAMERA_TURN;
	zoom = 13;
	for (int i = 0; i < 4; i++) {
		char name[24];
		yaw = 0.3f + (float)i * (float)M_PI / 2;
		snprintf(name, sizeof(name), "play%d", i);
		pluginShot(GFX_TOP, name);
	}
	yaw = 0.3f;

	// From here on nothing moves, and the rest are put there
	NetNpc *foe = NULL, *friendly = NULL;
	for (int t = 0; t < 60 && !(foe && friendly && (t > 30 || npcModelTop(foe->modelKey) > 120)); t++) {
		gameFrames(500);
		foe = lineFind(OUTLINE_ENEMY);
		friendly = lineFind(OUTLINE_NPC);
	}
	if (!foe || !friendly) {
		fprintf(testOut, "plug highlight nobody here foe=%d friendly=%d of %d\n", foe != NULL, friendly != NULL, net.npcCount);
		return false;
	}
	const NetNpc enemy = *foe, npc = *friendly;
	const int npcs = net.npcCount, players = net.playerCount, moving = movingOnCount;
	movingOnCount = 0;
	ripplesHeld = true;
	net.npcCount = net.playerCount = 0;
	long other = 0;
	bool seen = true;
	LineCount c;
	linePut(&npc, false, -2, 2, 0);
	linePut(&enemy, false, 0, 2, 200);
	linePut(&net.self, true, 2, 2, 400);
	c = linePicture("three", true);
	seen = seen && c.colour[0] > 50 && c.colour[1] > 50 && c.colour[2] > 50 && outlineCount == 3;
	other += c.other;
	zoom = 5;
	c = linePicture("near", true);
	other += c.other;
	prefs[PREF_OUTLINE_WIDTH] = 1;
	c = linePicture("thick", true);
	other += c.other;
	prefs[PREF_OUTLINE_WIDTH] = 2;
	c = linePicture("thin", true);
	other += c.other;
	prefs[PREF_OUTLINE_WIDTH] = 0;
	// Each group by itself
	bool apart = true;
	for (int g = 0; g < OUTLINE_GROUPS; g++) {
		for (int k = 0; k < OUTLINE_GROUPS; k++) prefs[PREF_OUTLINE_NO_NPCS + k] = k != g;
		c = linePicture("one", false);
		for (int k = 0; k < OUTLINE_GROUPS; k++) apart = apart && (c.colour[k] > 50) == (k == g);
		other += c.other;
	}
	for (int k = 0; k < OUTLINE_GROUPS; k++) prefs[PREF_OUTLINE_NO_NPCS + k] = 1;
	c = linePicture("none", false);
	apart = apart && !outlineCount && !outlineRowsCopied && !(c.colour[0] + c.colour[1] + c.colour[2] + c.other);
	for (int k = 0; k < OUTLINE_GROUPS; k++) prefs[PREF_OUTLINE_NO_NPCS + k] = 0;
	// One behind the other, closer than they can stand
	net.npcCount = net.playerCount = 0;
	zoom = 7;
	for (int i = 0; i < 3; i++) {
		linePut(&npc, false, -2.0f + i * 0.35f, 1.0f + i * 0.5f, 0);
		linePut(&enemy, false, -0.3f + i * 0.35f, 1.0f + i * 0.5f, 300);
		linePut(&net.self, true, 1.4f + i * 0.35f, 1.0f + i * 0.5f, 600);
	}
	c = linePicture("overlap", true);
	other += c.other;
	// Between walls, trees and whatever else stands round here
	net.npcCount = net.playerCount = 0;
	for (int i = 0; i < 81; i++) linePut(i % 3 == 0 ? &npc : i % 3 == 1 ? &enemy : &net.self, i % 3 == 2, (float)(i % 9 - 4) * 2, (float)(i / 9 - 4) * 2, i * 130);
	for (int i = 0; i < 4; i++) {
		char name[24];
		yaw = 0.3f + (float)i * (float)M_PI / 2;
		zoom = i & 1 ? 9 : 14;
		snprintf(name, sizeof(name), "scenery%d", i);
		c = linePicture(name, true);
		other += c.other;
	}
	// A crowd, for what it costs
	net.npcCount = net.playerCount = 0;
	yaw = 0.3f;
	zoom = 13;
	for (int i = 0; i < 60; i++) linePut(i % 3 == 0 ? &npc : i % 3 == 1 ? &enemy : &net.self, i % 3 == 2, (float)(i % 10) - 4.5f, (float)(i / 10) - 1, i * 130);
	c = linePicture("crowd", true);
	other += c.other;
	bool crowd = outlineCount > 40 && cmdFramesCut == 0;
	// On the other screen
	swapScreens();
	renderFrames(2);
	c = linePicture("bottom", true);
	other += c.other;
	bool low = c.colour[0] > 50 && c.colour[1] > 50 && c.colour[2] > 50;
	swapScreens();
	net.npcCount = npcs;
	net.playerCount = players;
	movingOnCount = moving;
	ripplesHeld = false;
	gameFrames(500);

	// Someone who can be seen through, which this side can make of anyone
	bool ghost = false;
	foe = lineFind(OUTLINE_ENEMY);
	if (foe) {
		const int type = foe->type;
		foe->type = 103;
		for (int t = 0; t < 60 && !(foe->hasModel && foe->modelKey == 103); t++) gameFrames(100);
		ghost = foe->hasModel && foe->modelKey == 103;
		NetNpc clear = *foe;
		foe->type = type;
		const int had = net.npcCount, around = net.playerCount;
		net.npcCount = net.playerCount = 0;
		zoom = 6;
		linePut(&npc, false, -0.4f, 3, 0);
		linePut(&clear, false, 0, 2, 0);
		linePut(&net.self, true, 2, 2, 0);
		c = linePicture("ghost", true);
		ghost = ghost && c.colour[1] > 50;
		net.npcCount = had;
		net.playerCount = around;
		gameFrames(500);
	}
	yaw = askedYaw;
	pitch = askedPitch;
	zoom = askedZoom;
	overHome();
	pluginsShow();
	bool back = pluginPress(PREF_OUTLINE) && !prefs[PREF_OUTLINE];
	pluginsShut();
	gameFrames(200);
	back = back && outlineCount == 0 && net.npcErrors == 0 && net.playerErrors == 0;
	fprintf(testOut, "plug highlight off=%d on=%d kept=%d seen=%d apart=%d crowd=%d low=%d ghost=%d back=%d other=%ld\n", off, on, kept, seen, apart, crowd, low, ghost, back, other);
	return off && on && kept && seen && apart && crowd && low && ghost && back && other == 0;
}

static void barsExpect(bool* good, const char* what, int shown, int dark) {
	gameFrames(300);
	if (skillBarsShown == shown && skillsDarkened == dark) return;
	*good = false;
	fprintf(testOut, "  bars %s shown=%d of %d dark=%d of %d\n", what, skillBarsShown, shown, skillsDarkened, dark);
}

// The experience is put in here and the server sends none meanwhile, so every picture is of the same skills.
static bool plugBars(void) {
	int32_t had[SKILL_COUNT];
	memcpy(had, net.skillXp, sizeof(had));
	for (int i = PREF_BARS; i <= PREF_BARS_DARKEN; i++) prefs[i] = 0;
	for (int i = 0; i < SKILL_COUNT; i++) net.skillXp[SKILL_PLACES[i].skill] = skillXpTable[i * 4] + (skillXpTable[i * 4 + 1] - skillXpTable[i * 4]) * i / 23;
	net.skillXp[SKILL_PLACES[0].skill] = 0;
	net.skillXp[SKILL_PLACES[21].skill] = 13034431;  // 99 exactly
	net.skillXp[SKILL_PLACES[22].skill] = 150000000;
	net.skillXp[SKILL_PLACES[23].skill] = SKILL_XP_MOST;
	memcpy(xpSeen, net.skillXp, sizeof(xpSeen));
	openTab(TAB_STATS);
	gameFrames(300);
	bool good = true;
	barsExpect(&good, "off", 0, 0);
	pluginShot(GFX_BOTTOM, "bars_off");
	pluginsShow();
	good = pluginPress(PREF_BARS) && good;
	pluginShot(GFX_BOTTOM, "bars_list");
	good = settingsOpen(PREF_BARS) && good;
	pluginShot(GFX_BOTTOM, "bars_set");
	settingTap(2);
	good = good && prefs[PREF_BARS_HEIGHT] == 1;
	scrollList(&pageScroll, 9999, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
	pluginShot(GFX_BOTTOM, "bars_end");
	pluginsShut();
	pluginsShut();
	memset(prefs, 0, sizeof(prefs)); // it is still so after a new start
	prefsLoad();
	good = good && prefs[PREF_BARS] == 1 && prefs[PREF_BARS_HEIGHT] == 1;
	openTab(TAB_STATS);
	barsExpect(&good, "tall", 21, 1);
	pluginShot(GFX_BOTTOM, "bars_tall");
	prefs[PREF_BARS_HEIGHT] = 2;
	pluginShot(GFX_BOTTOM, "bars_thin");
	prefs[PREF_BARS_HEIGHT] = 0;
	pluginShot(GFX_BOTTOM, "bars_on");
	// Halfway from 1 to 2, the last level there is, and the very ends
	bool parts = fabsf(skillBarPart(41) - 41.0f / 83) < 0.001f && skillBarPart(83) == 0 && skillBarPart(13034430) > 0.999f && skillBarPart(13034431) < 0;
	prefs[PREF_BARS_PAST_99] = 1;
	parts = parts && skillBarPart(13034431) == 0 && skillXpTable[124] == 188884740 && skillBarPart(188884740) == 0 && skillBarPart(SKILL_XP_MOST - 1) > 0.999f && skillBarPart(SKILL_XP_MOST) < 0;
	parts = parts && skillBarRgb(0) == 0xFF0000 && skillBarRgb(0.5f) == 0xFFFF00 && skillBarRgb(1) == 0x00FF00;
	prefs[PREF_BARS_DARKEN] = 1;
	prefs[PREF_BARS_COLOUR] = 2;
	panelDirty = true;
	barsExpect(&good, "past 99", 23, 3);
	pluginShot(GFX_BOTTOM, "bars_past");
	prefs[PREF_BARS_DARKEN] = 2;
	panelDirty = true;
	barsExpect(&good, "never dark", 23, 0);
	prefs[PREF_BARS_PAST_99] = prefs[PREF_BARS_DARKEN] = prefs[PREF_BARS_COLOUR] = 0;
	// Only the one that is pointed at: held with the stylus, and under the cursor with the panel above
	prefs[PREF_BARS_HELD] = 1;
	panelDirty = true;
	barsExpect(&good, "none held", 0, 1);
	int x, y;
	statsCell(9, 320, &x, &y);
	bool held = tipsHold(x + 26, y + 19, "bars") && skillBarsShown == 1;
	tipsLift();
	barsExpect(&good, "lifted", 0, 1);
	swapScreens();
	statsCell(13, 400, &x, &y);
	cursorTo(x + 26, y + 19);
	gameFrames(1300);
	held = held && skillBarsShown == 1;
	pluginShot(GFX_TOP, "bars_hover");
	prefs[PREF_BARS_HELD] = 0;
	cursorTo(2, 60);
	pluginShot(GFX_TOP, "bars_top");
	swapScreens();
	memcpy(net.skillXp, had, sizeof(had));
	memcpy(xpSeen, net.skillXp, sizeof(xpSeen));
	for (int i = PREF_BARS; i <= PREF_BARS_DARKEN; i++) prefs[i] = 0;
	prefsSave();
	panelDirty = true;
	barsExpect(&good, "off again", 0, 0);
	fprintf(testOut, "plug bars good=%d parts=%d held=%d\n", good, parts, held);
	return good && parts && held;
}

// ---- Tile Highlight ----

// Pixels of the game in just this colour.
static long tilePixels(u32 rgb) {
	static u8* at = NULL;
	long count = 0;
	if (!at) at = malloc(FB_BYTES);
	if (!at) return 0;
	renderFrames(3);
	captureTop(at);
	for (int i = 0; i < gameBytes(); i += 3) if (((u32)at[i + 2] << 16 | (u32)at[i + 1] << 8 | at[i]) == rgb) count++;
	return count;
}

// Opens the list of actions on a tile of the scene and takes the one with this name.
static bool tilePick(int x, int y, const char* name) {
	static NetNpc spot;
	int sx, sy;
	spot.viewX = x + 0.5f;
	spot.viewY = y + 0.5f;
	if (!projectAbove(&spot, 0, 400, &sx, &sy)) return false;
	cursorTo(sx, sy);
	padKey(KEY_Y);
	if (!menuOpen) return false;
	for (int i = 0; i < menuCount; i++) if (strcmp(menuEntries[i].label, name) == 0) {
		chooseEntry(i);
		gameFrames(300);
		return true;
	}
	padKey(KEY_B);
	return false;
}

// Each way a copied zone can be turned: a mark has to come out where it was made.
static bool tilePieces(void) {
	static int32_t had[4][13][13];
	memcpy(had, net.pieces, sizeof(had));
	const int in = net.inPieces, plane = net.plane & 3;
	bool good = true;
	net.inPieces = 1;
	for (int turn = 0; turn < 4; turn++) {
		for (int x = 0; x < 13; x++) for (int y = 0; y < 13; y++) net.pieces[plane][x][y] = -1;
		const int zx = net.localX >> 3, zy = net.localY >> 3;
		net.pieces[plane][zx][zy] = 1 << 24 | 400 << 14 | 401 << 3 | turn << 1;
		for (int i = 0; i < 64; i++) {
			int wx, wy, wp, x = zx * 8 + i % 8, y = zy * 8 + i / 8;
			tileMarkCount = 0;
			tileVersion++;
			bool there = tileOfWorld(x, y, &wx, &wy, &wp) && wx >> 3 == 400 && wy >> 3 == 401 && wp == 1 && tileMarkAdd(wx, wy, wp);
			tileNearUpdate();
			good = good && there && tileNearCount == 1 && tileNear[0].x == x && tileNear[0].y == y;
		}
		int wx, wy, wp;
		good = good && !tileOfWorld((zx ? zx - 1 : zx + 1) * 8, zy * 8, &wx, &wy, &wp);
	}
	memcpy(net.pieces, had, sizeof(had));
	net.inPieces = in;
	tileMarkCount = 0;
	tileVersion++;
	return good;
}

static bool plugTiles(void) {
	for (int i = PREF_TILES; i <= PREF_TILE_NO_MENU; i++) prefs[i] = 0;
	tileMarksClear();
	gameFrames(300);
	bool off = tileQuads == 0;
	pluginsShow();
	bool on = pluginPress(PREF_TILES);
	pluginShot(GFX_BOTTOM, "tile_list");
	on = settingsOpen(PREF_TILES) && on;
	pluginShot(GFX_BOTTOM, "tile_set");
	settingTap(2);
	on = on && prefs[PREF_TILE_INSIDE] == 1;
	settingTap(4);
	on = on && prefs[PREF_TILE_COLOUR + TILE_TARGET] > 0;
	memset(prefs, 0, sizeof(prefs)); // all of it is still so after a new start
	prefsLoad();
	bool kept = prefs[PREF_TILES] == 1 && prefs[PREF_TILE_INSIDE] == 1 && prefs[PREF_TILE_COLOUR + TILE_TARGET] > 0;
	scrollList(&pageScroll, 9999, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
	pluginShot(GFX_BOTTOM, "tile_end");
	pluginsShut();
	pluginsShut();
	for (int i = PREF_TILES + 1; i <= PREF_TILE_NO_MENU; i++) prefs[i] = 0;
	prefsSave();
	openTab(TAB_BAG);

	// Among the people of Lumbridge
	const float askedYaw = yaw, askedPitch = pitch, askedZoom = zoom;
	overCommand("tele 3222 3219 0", 8000);
	pitch = 300 * CAMERA_TURN;
	zoom = 13;
	yaw = 0.3f;
	pluginShot(GFX_TOP, "tile_play");
	bool own = tileShown[TILE_OWN] == 1 && tilePixels(OUTLINE_RGB[tileColour(TILE_OWN)]) > 20;
	int most[TILE_GROUPS] = {0};
	for (int i = 0; i < 40; i++) {
		gameFrames(200);
		for (int g = 0; g < TILE_GROUPS; g++) if (tileShown[g] > most[g]) most[g] = tileShown[g];
	}
	bool people = most[TILE_NPC] > 0 && most[TILE_ENEMY] > 0;
	walkTo(net.localX, net.localY - 8);
	gameFrames(900);
	bool target = tileShown[TILE_TARGET] == 1 && tilePixels(OUTLINE_RGB[tileColour(TILE_TARGET)]) > 20;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_tile_walk.bmp");
	gameFrames(7000);
	target = target && tileShown[TILE_TARGET] == 0;
	for (int g = 0; g < 5; g++) prefs[PREF_TILE_NO_OWN + g] = 1;
	gameFrames(200);
	bool none = tileQuads == 0;
	fprintf(testOut, "  tiles npcs=%d enemies=%d players=%d\n", most[TILE_NPC], most[TILE_ENEMY], most[TILE_PLAYER]);

	// Marking one, from the list
	const int x = net.localX + 2, y = net.localY + 1;
	bool marks = tilePick(x, y, "Mark Tile") && tileMarkCount == 1 && tileMarks[0].x == net_world_x(&net) + 2 && tileMarks[0].y == net_world_y(&net) + 1 && tileShown[TILE_MARK] == 1;
	marks = marks && !tilePick(x, y, "Mark Tile") && tilePick(x, y, "Edit Tile") && pageKind == PAGE_TILE;
	zoom = 7;
	cursorTo(2, 60);
	pluginShot(GFX_BOTTOM, "tile_edit0");
	tap((pluginColourLeft(3, 320) + pluginColourLeft(4, 320)) / 2, PAGE_TOP + 22);
	marks = marks && tileMarks[0].colour == 3;
	testKeyboardText = "Safe spot";
	tap(100, PAGE_TOP + 2 + PLUGIN_ROW_H * 2 + 20);
	testKeyboardText = NULL;
	gameFrames(300);
	marks = marks && strcmp(tileMarks[0].text, "Safe spot") == 0 && tileTextsShown == 1;
	static const char* const NAMES[3] = {"tile_light", "tile_medium", "tile_full"};
	for (int i = 0; i < 3; i++) {
		tap(250, PAGE_TOP + 2 + PLUGIN_ROW_H + 20);
		marks = marks && tileMarks[0].inside == i + 1;
		pluginShot(GFX_TOP, NAMES[i]);
	}
	marks = marks && tilePixels(OUTLINE_RGB[3]) > 300;
	pluginShot(GFX_BOTTOM, "tile_edit1");
	zoom = 13;
	tileMarksLoad();
	kept = kept && tileMarkCount == 1 && tileMarks[0].colour == 3 && tileMarks[0].inside == 3 && strcmp(tileMarks[0].text, "Safe spot") == 0;
	tap(250, PAGE_TOP + 2 + PLUGIN_ROW_H * 2 + 20);
	marks = marks && !tileMarks[0].text[0] && pageKind == PAGE_TILE;
	pluginsShut();
	marks = marks && pageKind == PAGE_NONE && tilePick(x, y, "Edit Tile") && pageKind == PAGE_TILE;
	tap(250, PAGE_TOP + 2 + PLUGIN_ROW_H * 3 + 20);
	gameFrames(300);
	marks = marks && !tileMarkCount && pageKind == PAGE_NONE && tilePick(x, y, "Mark Tile") && tilePick(x, y, "Unmark Tile") && !tileMarkCount;
	prefs[PREF_TILE_NO_MENU] = 1;
	marks = marks && !tilePick(x, y, "Mark Tile");
	prefs[PREF_TILE_NO_MENU] = 0;
	bool pieces = tilePieces();

	// As many as there can be, all of them near and filled, on every kind of ground round the castle
	const int fromX = net_world_x(&net) - 16, fromY = net_world_y(&net) - 16;
	prefs[PREF_TILE_COLOUR + TILE_MARK] = 0;
	prefs[PREF_TILE_INSIDE + TILE_MARK] = 1;
	for (int g = 0; g < 5; g++) prefs[PREF_TILE_NO_OWN + g] = 0;
	for (int i = 0; i < TILE_MARKS; i++) {
		TileMark* m = tileMarkAdd(fromX + i % 32, fromY + i / 32, net.plane);
		if (m) snprintf(m->text, sizeof(m->text), "Number %d", i), m->colour = (u8)(i % OUTLINE_COLOURS);
	}
	u64 tick = svcGetSystemTick();
	tileMarksSave();
	double saveMs = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	tick = svcGetSystemTick();
	tileMarksLoad();
	double loadMs = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	tick = svcGetSystemTick();
	tileNearUpdate();
	double nearMs = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	bool full = tileMarkCount == TILE_MARKS && !tileMarkAdd(1, 1, 0);
	pluginShot(GFX_TOP, "tile_many");
	full = full && tileNearCount == TILE_MARKS_SHOWN && tileShown[TILE_MARK] > 50 && tileShown[TILE_OWN] == 1 && tileQuads <= TILE_QUADS && tileTextsShown > 1 && tileTextsShown <= TILE_TEXTS_SHOWN && cmdFramesCut == 0;
	fprintf(testOut, "  tiles many shown=%d quads=%d texts=%d text_verts=%d save=%.1f ms load=%.1f ms near=%.2f ms bytes=%d linear_kb=%d\n", tileShown[TILE_MARK], tileQuads, tileTextsShown, tileTextVerts, saveMs, loadMs, nearMs, (int)(sizeof(TileMark) * TILE_MARKS), (TILE_QUADS * (4 * VERT_SIZE + 12)) / 1024);
	swapScreens();
	pluginShot(GFX_BOTTOM, "tile_bottom");
	swapScreens();
	tileMarksClear();

	// Something big, which only this side knows of, on a slope and with its inside filled
	prefs[PREF_TILE_INSIDE + TILE_ENEMY] = 1;
	gameFrames(500);
	NetNpc* foe = lineFind(OUTLINE_ENEMY);
	for (int t = 0; t < 40 && !foe; t++) gameFrames(500), foe = lineFind(OUTLINE_ENEMY);
	bool big = false;
	if (foe && net.npcCount < NET_MAX_NPCS) {
		NetNpc* n = &net.npcs[net.npcCount++];
		*n = *foe;
		n->type = 50; // the King Black Dragon
		n->x = net.localX + 1;
		n->y = net.localY + 1;
		const int size = npcShown(50)->size;
		n->viewX = n->x + size * 0.5f;
		n->viewY = n->y + size * 0.5f;
		renderFrames(3);
		for (int i = 0; i < tileSquareCount; i++) if (tileSquares[i].group == TILE_ENEMY && tileSquares[i].size == size && size > 2) big = true;
		capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_tile_big.bmp");
		net.npcCount--;
	}
	yaw = askedYaw;
	pitch = askedPitch;
	zoom = askedZoom;
	for (int i = PREF_TILES; i <= PREF_TILE_NO_MENU; i++) prefs[i] = 0;
	prefsSave();
	overHome();
	bool back = tileQuads == 0 && tileTextsShown == 0;
	fprintf(testOut, "plug tiles off=%d on=%d kept=%d own=%d people=%d target=%d none=%d marks=%d pieces=%d full=%d big=%d back=%d\n", off, on, kept, own, people, target, none, marks, pieces, full, big, back);
	return off && on && kept && own && people && target && none && marks && pieces && full && big && back;
}

// ---- Tick Metronome ----

// Pixels of just this colour where the metronome is on either screen.
static int metroPixels(bool game, u32 rgb) {
	const gfxScreen_t screen = game ? gameScreen() : panelScreen();
	const int width = screenWidth(screen);
	int x, y, w, h, count = 0;
	metroPlace(game, width, &x, &y, &w, &h);
	const u8* fb = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	GSPGPU_InvalidateDataCache(fb, (u32)(width * SCREEN_H * 3));
	for (int i = x; i < x + w; i++) for (int k = y; k < y + h; k++) {
		const u8* p = fb + (i * SCREEN_H + SCREEN_H - 1 - k) * 3;
		if (((u32)p[2] << 16 | (u32)p[1] << 8 | p[0]) == rgb) count++;
	}
	return count;
}

static void metroNext(void) {
	for (long had = metro.count, t = 0; metro.count == had && t < 200; t++) gameFrames(15);
}

// Until both pictures of each screen have this tick on them.
static void metroSettle(void) {
	for (int i = 0; i < 4; i++) {
		panelDirty = true;
		gameFrames(70);
	}
}

// The colour the box has in the middle of this tick is seen, and the other one is not.
static bool metroBoxSeen(bool game) {
	bool good = true;
	for (int i = 0; i < 4; i++) {
		metroNext();
		metroSettle();
		const int now = metro.count & 1, right = metroPixels(game, OUTLINE_RGB[metroColour(now)]), wrong = metroPixels(game, OUTLINE_RGB[metroColour(!now)]);
		if (right > 150 && wrong == 0) continue;
		fprintf(testOut, "  box game=%d below=%d right=%d wrong=%d\n", game, gameOnBottom, right, wrong);
		good = false;
	}
	return good;
}

static void metroDragBy(int x, int y, int dx, int dy, bool cursor) {
	if (cursor) {
		cursorTo(x, y);
		handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
		frameTick(16.7, testScene);
		padTo(x + dx, y + dy, KEY_A);
	} else for (int i = 0; i <= 11; i++) {
		touchPosition at = {(u16)(x + dx * (i < 10 ? i : 10) / 10), (u16)(y + dy * (i < 10 ? i : 10) / 10)};
		handleInput(i ? 0 : KEY_TOUCH, KEY_TOUCH, at, NO_PAD);
		frameTick(16.7, testScene);
	}
	if (!cursor) handleInput(0, KEY_TOUCH, (touchPosition){5, 200}, NO_PAD); // as the stylus lifts
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
}

static bool metroIsAt(bool game, int wantX, int wantY, int off) {
	int x, y, w, h;
	metroPlace(game, screenWidth(game ? gameScreen() : panelScreen()), &x, &y, &w, &h);
	bool good = abs(x - wantX) <= off && abs(y - wantY) <= off;
	if (!good) fprintf(testOut, "  metronome at %d,%d and not %d,%d\n", x, y, wantX, wantY);
	return good;
}

static bool plugMetronome(void) {
	for (int i = PREF_METRO; i < PREF_COUNT; i++) prefs[i] = 0;
	gameFrames(300);
	bool off = !metroShows(true) && !metroShows(false);
	pluginsShow();
	bool on = pluginPress(PREF_METRO);
	pluginShot(GFX_BOTTOM, "metro_list");
	on = settingsOpen(PREF_METRO) && on;
	pluginShot(GFX_BOTTOM, "metro_set0");
	settingTap(4);
	on = on && prefs[PREF_METRO_COLOUR] > 0 && prefs[PREF_METRO_COLOUR] <= OUTLINE_COLOURS;
	settingTap(7);
	on = on && prefs[PREF_METRO_COLOUR + METRO_NUMBER] > 0;
	pluginShot(GFX_BOTTOM, "metro_set1");
	// More and less, and round at both ends
	const int less = 320 - SCROLL_W - 6 - PLUGIN_VALUE_W - 4 + 12, more = 320 - SCROLL_W - 6 - 4 - 12;
	for (int k = 0; k < 2; k++) {
		const int row = k ? 10 : 6, pref = k ? PREF_METRO_BEAT : PREF_METRO_COUNT;
		scrollList(&pageScroll, row * PLUGIN_ROW_H - 80, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
		const int y = PAGE_TOP + 2 + row * PLUGIN_ROW_H + 20 - pageScroll;
		static const int WANT[4] = {3, 2, 24, 23};
		for (int i = 0; i < 4; i++) {
			tap(less, y);
			on = on && metroSteps(pref) == WANT[i];
		}
		for (int i = 0; i < 2; i++) tap(more, y);
		on = on && metroSteps(pref) == 2;
		tap(more, y);
		on = on && metroSteps(pref) == 3;
	}
	scrollList(&pageScroll, 9999, PAGE_BOTTOM - PAGE_TOP, pluginsTotal(320));
	pluginShot(GFX_BOTTOM, "metro_set2");
	memset(prefs, 0, sizeof(prefs));
	prefsLoad();
	bool kept = prefs[PREF_METRO] == 1 && metroSteps(PREF_METRO_COUNT) == 3 && metroSteps(PREF_METRO_BEAT) == 3 && prefs[PREF_METRO_COLOUR] > 0;
	pluginsShut();
	pluginsShut();
	for (int i = PREF_METRO + 1; i < PREF_COUNT; i++) prefs[i] = 0;
	openTab(TAB_BAG);

	// How evenly they come
	long least = 9999, most = 0, first = 0, last = 0;
	for (int i = 0; i < 21; i++) {
		metroNext();
		long now = nowMs();
		if (i) {
			if (now - last < least) least = now - last;
			if (now - last > most) most = now - last;
		} else first = now;
		last = now;
	}
	const long mean = (last - first) / 20;
	bool even = mean > 570 && mean < 630;
	fprintf(testOut, "  ticks mean=%ld ms least=%ld most=%ld\n", mean, least, most);

	// Each screen alone and both, as a box and as a number
	bool box = metroBoxSeen(true) && !metroShows(false);
	pluginShot(GFX_TOP, "metro_box_game");
	prefs[PREF_METRO_WHERE] = 1;
	box = box && metroBoxSeen(false) && !metroShows(true);
	pluginShot(GFX_BOTTOM, "metro_box_menus");
	prefs[PREF_METRO_WHERE] = 2;
	box = box && metroBoxSeen(true) && metroBoxSeen(false);
	prefs[PREF_METRO_STYLE] = 1;
	prefs[PREF_METRO_COUNT] = 3;
	bool numbers = true;
	metroNext();
	for (int i = 0, before = metroNumber(); i < 7; i++) {
		metroNext();
		metroSettle();
		const int now = metroNumber();
		const u32 rgb = OUTLINE_RGB[metroColour(now == 3 ? METRO_LAST : METRO_NUMBER)];
		numbers = numbers && now == before % 3 + 1 && metroPixels(true, rgb) > 8 && metroPixels(false, rgb) > 8;
		if (!numbers) fprintf(testOut, "  number %d after %d game=%d menus=%d\n", now, before, metroPixels(true, rgb), metroPixels(false, rgb));
		before = now;
	}
	pluginShot(GFX_TOP, "metro_number_game");
	pluginShot(GFX_BOTTOM, "metro_number_menus");
	prefs[PREF_METRO_COUNT] = 24;
	metro.count = 22;
	metroNext();
	gameFrames(200);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_metro_24.bmp");
	numbers = numbers && metroNumber() == 24;
	prefs[PREF_METRO_COLOUR + METRO_NUMBER] = OUTLINE_COLOURS;
	metro.count = 9;
	pluginShot(GFX_TOP, "metro_black_game");
	pluginShot(GFX_BOTTOM, "metro_black_menus");
	prefs[PREF_METRO_COLOUR + METRO_NUMBER] = 0;
	prefs[PREF_METRO_STYLE] = prefs[PREF_METRO_COUNT] = 0;

	// Dragging: the stylus below and the cursor above, with the screens either way round
	int x, y, w, h;
	long sent = actionsSent;
	const int bag = bagDragging;
	walkFlagX = walkFlagY = -1;
	metroPlace(false, 320, &x, &y, &w, &h);
	metroDragBy(x + 5, y + 5, 120, -60, false);
	bool drag = metroIsAt(false, x + 120, y - 60, 0);
	metroPlace(true, 400, &x, &y, &w, &h);
	metroDragBy(x + 5, y + 5, 330, 90, true);
	drag = drag && metroIsAt(true, x + 330, y + 90, 5);
	metroPlace(true, 400, &x, &y, &w, &h);
	cursorTo(x + 4, y + 4);
	gameFrames(200);
	drag = drag && strcmp(tip.entry.label, "Move metronome") == 0;
	pluginShot(GFX_TOP, "metro_dragged");
	metroDragBy(x + 5, y + 5, 300, 200, true); // no further than the edge
	drag = drag && metroIsAt(true, 400 - w, SCREEN_H - h, 30);
	const int atX = prefs[PREF_METRO_X], panelX = prefs[PREF_METRO_X + 2];
	memset(prefs, 0, sizeof(prefs));
	prefsLoad();
	kept = kept && prefs[PREF_METRO_X] == atX && prefs[PREF_METRO_X + 2] == panelX;
	swapScreens();
	gameFrames(600);
	metroPlace(true, 320, &x, &y, &w, &h);
	drag = drag && x + w <= 320;
	metroDragBy(x + 5, y + 5, -150, -80, false);
	drag = drag && metroIsAt(true, x - 150, y - 80, 0);
	metroPlace(false, 400, &x, &y, &w, &h);
	metroDragBy(x + 5, y + 5, 60, 20, true);
	cursorTo(390, 120); // off it
	drag = drag && metroIsAt(false, x + 60, y + 20, 5) && metroBoxSeen(true) && metroBoxSeen(false);
	pluginShot(GFX_BOTTOM, "metro_swapped_game");
	pluginShot(GFX_TOP, "metro_swapped_menus");
	fprintf(testOut, "  drag=%d sent=%ld flag=%d menu=%d held=%d\n", drag, actionsSent - sent, walkFlagX, menuOpen, metro.held);
	// None of that was a press on what is behind it
	drag = drag && actionsSent == sent && walkFlagX < 0 && bagDragging == bag && !menuOpen && !metro.held;

	// A tap begins the count again, and where it is fixed the press goes through it
	metroPlace(true, 320, &x, &y, &w, &h);
	metro.count = 7;
	tap(x + 9, y + 9);
	bool taps = metro.count <= 1 && metroIsAt(true, x, y, 0) && actionsSent == sent;
	prefs[PREF_METRO_FIXED] = 1;
	metro.count = 7;
	tap(x + 9, y + 9);
	taps = taps && metro.count >= 7 && metroIsAt(true, x, y, 0) && (actionsSent > sent || walkFlagX >= 0);
	prefs[PREF_METRO_FIXED] = 0;
	swapScreens();
	gameFrames(500);

	// The sounds, with everything of the game's own silent
	const int effects = effectVolume, songs = musicVolume, areas = areaVolume;
	audioScript(CS2_SOUND_EFFECT_VOLUME, 0, 0, 0);
	audioScript(CS2_SOUND_AREA_VOLUME, 0, 0, 0);
	audioScript(CS2_SOUND_MUSIC_VOLUME, 0, 0, 0);
	gameFrames(1500);
	audioPeak = 0;
	gameFrames(1300);
	const long silence = audioPeak;
	long peaks[3];
	bool sound = audioReady && silence == 0;
	prefs[PREF_METRO_SOUND] = 1;
	prefs[PREF_METRO_NO_VISUAL] = 1;
	sound = sound && !metroShows(true) && !metroShows(false);
	static const int BEATS[3] = {2, 3, 24};
	for (int i = 0; i < 3; i++) {
		prefs[PREF_METRO_BEAT] = BEATS[i];
		prefs[PREF_METRO_VOLUME] = i;
		metro.count = -1;
		metro.ticks = metro.tocks = 0;
		audioPeak = 0;
		for (int k = 1; k <= BEATS[i] + 1; k++) { // the tock is on that number and on no other before it
			const long tocks = metro.tocks;
			metroNext();
			sound = sound && metro.tocks - tocks == (k == BEATS[i]);
		}
		sound = sound && metro.tocks == 1 && metro.ticks == BEATS[i];
		gameFrames(200);
		peaks[i] = audioPeak;
	}
	sound = sound && peaks[1] > peaks[0] && peaks[0] > peaks[2] && peaks[2] > 500 && peaks[1] < 32767;
	fprintf(testOut, "  clicks normal=%ld loud=%ld quiet=%ld silence=%ld\n", peaks[0], peaks[1], peaks[2], silence);
	prefs[PREF_METRO_SOUND] = 0;
	const long heard = metro.ticks + metro.tocks;
	gameFrames(1300);
	sound = sound && metro.ticks + metro.tocks == heard;
	audioScript(CS2_SOUND_EFFECT_VOLUME, effects, 0, 0);
	audioScript(CS2_SOUND_AREA_VOLUME, areas, 0, 0);
	audioScript(CS2_SOUND_MUSIC_VOLUME, songs, 0, 0);
	for (int i = PREF_METRO; i < PREF_COUNT; i++) prefs[i] = 0;
	prefsSave();
	overHome();
	fprintf(testOut, "plug metronome off=%d on=%d kept=%d even=%d box=%d numbers=%d drag=%d taps=%d sound=%d\n", off, on, kept, even, box, numbers, drag, taps, sound);
	return off && on && kept && even && box && numbers && drag && taps && sound;
}

// ---- Door Kicker ----

static bool kickIsDoor(const PickObject* p) {
	return !p->hidden && p->def && p->def->name && strcmp(p->def->name, "Door") == 0 && p->def->ops[0] && strcmp(p->def->ops[0], "Open") == 0;
}

// The nearest door at least so many tiles away, or -1.
static int kickFind(int least) {
	int found = -1, best = 18;
	for (int i = 0; i < pickCount; i++) {
		if (!kickIsDoor(&pickList[i])) continue;
		const int dx = abs(pickList[i].tileX - net.localX), dy = abs(pickList[i].tileY - net.localY), far = dx > dy ? dx : dy;
		if (far < least || far >= best) continue;
		best = far;
		found = i;
	}
	return found;
}

// Opens a door from some way off as a press on it does. Returns how many kicks came of it, and how far off in 128ths they were.
static long kickOpen(int door, bool turnsBack, int* off) {
	const PickObject p = pickList[door];
	const long before = kick.kicks;
	MenuEntry e = {.kind = ENTRY_OBJECT, .object = door, .option = 0};
	*off = -1;
	runEntry(&e);
	if (turnsBack) walkTo(net.localX, net.localY);
	for (int t = 0; t < 600; t++) {
		gameFrames(15);
		if (kick.kicks == before || *off >= 0) continue;
		*off = (int)hypotf((float)(p.tileX * 128 + 64 - net.self.fineX), (float)(p.tileY * 128 + 64 - net.self.fineY));
		gameFrames(250);
		if (net.self.seqId != KICK_SEQ || net.self.seqFrame < 1) *off = 9999; // it must be seen to move
		capture(GFX_TOP, AUTOTEST_DIR "autotest_plug_door_kick.bmp");
	}
	return kick.kicks - before;
}

static bool plugDoor(void) {
	static const int PLACES[][2] = {{3230, 3205}, {3235, 3198}, {3222, 3218}, {3092, 3250}, {3212, 3430}, {3080, 3350}};
	prefs[PREF_KICK] = 0;
	pluginsShow();
	bool on = pluginPress(PREF_KICK);
	pluginShot(GFX_BOTTOM, "door_list");
	on = settingsOpen(PREF_KICK) && on && pluginRows() == 0;
	pluginShot(GFX_BOTTOM, "door_set");
	tap(100, PAGE_TOP + 20); // nothing is there to press
	pluginsShut();
	pluginsShut();
	prefs[PREF_KICK] = 0;
	prefsLoad();
	on = on && prefs[PREF_KICK] == 1;
	// Off, then with a change of mind on the way, and then for good. The door may be open after each, so each has a place of its own.
	int step = 0, off = -1;
	bool good[3] = {false, false, false};
	for (size_t i = 0; i < sizeof(PLACES) / sizeof(PLACES[0]) && step < 3; i++) {
		char text[48];
		snprintf(text, sizeof(text), "tele %d %d 0", PLACES[i][0], PLACES[i][1]);
		net_command(&net, text);
		gameFrames(14000);
		const int door = kickFind(3);
		fprintf(testOut, "  door at %d,%d: %d\n", PLACES[i][0], PLACES[i][1], door);
		if (door < 0) continue;
		prefs[PREF_KICK] = step > 0;
		const long kicks = kickOpen(door, step == 1, &off);
		fprintf(testOut, "  step %d kicks=%ld off=%d player=%d,%d\n", step, kicks, off, net_world_x(&net), net_world_y(&net));
		good[step] = step < 2 ? kicks == 0 : kicks == 1 && off >= 0 && off <= KICK_NEAR + 32;
		step++;
	}
	// What is not for it
	prefs[PREF_KICK] = 1;
	MenuEntry walk = {.kind = ENTRY_WALK, .tileX = net.localX, .tileY = net.localY};
	kick.waits = true;
	kickChosen(&walk);
	bool others = !kick.waits;
	for (int i = 0; i < pickCount; i++) for (int k = 0; k < 5; k++) {
		const LocDef* d = pickList[i].def;
		if (!d || !d->ops[k]) continue;
		MenuEntry e = {.kind = ENTRY_OBJECT, .object = i, .option = k};
		kickChosen(&e);
		const size_t length = d->name ? strlen(d->name) : 0;
		const bool want = strcmp(d->ops[k], "Open") == 0 && length >= 4 && strcmp(d->name + length - 4, "Door") == 0;
		if (kick.waits == want) continue;
		fprintf(testOut, "  %s %s: %d\n", d->ops[k], d->name ? d->name : "?", kick.waits);
		others = false;
	}
	kickForget();
	prefs[PREF_KICK] = 0;
	prefsSave();
	overHome();
	fprintf(testOut, "plug door on=%d none=%d turned=%d kicked=%d others=%d\n", on, good[0], good[1], good[2], others);
	return on && good[0] && good[1] && good[2] && others;
}

static bool pluginTest(const char* name) {
	static const struct { const char* name; bool (*run)(void); } TESTS[] = {{"slayer", plugSlayer}, {"xp", plugXp}, {"globes", plugGlobes}, {"clue", plugClue}, {"menu", plugMenu}, {"worth", plugWorth}, {"drop", plugDrop}, {"reply", plugReply}, {"ground", plugGround}, {"names", plugNames}, {"settings", plugSettings}, {"status", plugStatus}, {"highlight", plugHighlight}, {"bars", plugBars}, {"tiles", plugTiles}, {"metronome", plugMetronome}, {"door", plugDoor}};
	overHome();
	if (gameOnBottom) swapScreens();
	gameFrames(500);
	if (strcmp(name, "all") == 0) { // one after the other, for when something they share has changed
		bool all = true;
		for (size_t i = 0; i < sizeof(TESTS) / sizeof(TESTS[0]); i++) {
			overHome();
			if (gameOnBottom) swapScreens();
			gameFrames(500);
			if (!TESTS[i].run()) all = false;
			fflush(testOut);
		}
		return all;
	}
	for (size_t i = 0; i < sizeof(TESTS) / sizeof(TESTS[0]); i++) if (strcmp(TESTS[i].name, name) == 0) return TESTS[i].run();
	fprintf(testOut, "plug %s is not known\n", name);
	return false;
}
