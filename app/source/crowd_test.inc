// Focus tests for tapping and talking: marks where the game was pressed, menu colours, many on one tile, speech that is
// moved apart, and with a second player crowns, "has logged in" and private messages set apart.

static void crowdShot(gfxScreen_t screen, const char* name) {
	char path[96];
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_%s.bmp", name);
	panelDirty = true;
	gameFrames(60);
	capture(screen, path);
}

static bool crossesTest(void) {
	int width = screenWidth(gameScreen()), marks[3] = {0, 0, 0}, sx = 0, sy = 0;
	bool faded = false, placed = true;
	for (int y = 90; y < 230 && !marks[1]; y += 9)
		for (int x = 60; x < width - 20 && !marks[1]; x += 17) {
			buildMenu(x, y, width);
			if (menuCount == 0 || menuEntries[0].kind != ENTRY_WALK) continue;
			tap(x, y);
			marks[1] = crossKind == 1;
			placed = crossX == x && crossY == y;
			gameFrames(50);
			capture(gameScreen(), AUTOTEST_DIR "autotest_cross_walk.bmp");
			gameFrames(600);
			faded = crossKind == 0;
		}
	gameFrames(2500);
	for (int y = 90; y < 230 && !marks[2]; y += 9)
		for (int x = 60; x < width - 20 && !marks[2]; x += 17) {
			buildMenu(x, y, width);
			if (menuCount == 0 || (menuEntries[0].kind != ENTRY_OBJECT && menuEntries[0].kind != ENTRY_NPC)) continue;
			sx = x;
			sy = y;
			fprintf(testOut, "  cross on %s\n", menuEntries[0].label);
			tap(x, y);
			marks[2] = crossKind == 2;
			placed = placed && crossX == x && crossY == y;
			gameFrames(50);
			capture(gameScreen(), AUTOTEST_DIR "autotest_cross_use.bmp");
		}
	crossKind = 0;
	if (bagItemAt(0) < 0) {
		net_command(&net, "empty");
		gameFrames(700);
		net_command(&net, "item 1511 1");
		gameFrames(1200);
	}
	buildBagMenu(0);
	bool bagQuiet = !menuOnGame;
	gameFrames(2500);
	dismissPopups();
	fprintf(testOut, "crosses walk=%d use=%d at=%d,%d placed=%d faded=%d bag_quiet=%d frames=%d,%d\n", marks[1], marks[2], sx, sy, placed, faded, bagQuiet, crossMarks[0].count, crossMarks[4].count);
	return marks[1] && marks[2] && placed && faded && bagQuiet && crossMarks[0].count && crossMarks[4].count;
}

static bool crowdTest(void) {
	const int CROWD = 12;
	int width, sx, sy;
	overHome();
	if (!gameOnBottom) swapScreens();
	gameFrames(500);
	width = screenWidth(gameScreen());
	bool crosses = crossesTest();
	overCommand("tele 3222 3218 0", 4000);
	fprintf(testOut, "  after the teleport %d,%d", net_world_x(&net), net_world_y(&net));
	gameFrames(2000);
	fprintf(testOut, " then %d,%d", net_world_x(&net), net_world_y(&net));
	// The server goes on with what was tapped above, such as walking after a man to talk to him. A step ends that.
	net_walk(&net, net_world_x(&net) + 1, net_world_y(&net), 0);
	gameFrames(2500);
	overCommand("tele 3222 3218 0", 3000);
	fprintf(testOut, " stopped %d,%d\n", net_world_x(&net), net_world_y(&net));
	overCommand("ov crowd 12 2 0", 5000);
	float x = net.localX + 2.5f, y = net.localY + 0.5f;
	int there = 0;
	for (int i = 0; i < net.npcCount; i++) if (fabsf(net.npcs[i].viewX - x) < 0.01f && fabsf(net.npcs[i].viewY - y) < 0.01f) there++;
	for (int i = 0; i < net.npcCount; i++) if (fabsf(net.npcs[i].viewX - x) < 3 && fabsf(net.npcs[i].viewY - y) < 3) fprintf(testOut, "  near %d type=%d at %.2f,%.2f\n", i, net.npcs[i].type, net.npcs[i].viewX, net.npcs[i].viewY);
	fprintf(testOut, "crowd me=%d,%d npcs=%d last='%s'\n", net_world_x(&net), net_world_y(&net), net.npcCount, net.lastMessage);
	crowdShot(gameScreen(), "crowd_tile");
	bool seen = projectTile(x, y, 0.7f, width, &sx, &sy);
	int hidden = crowdHidden;
	buildMenu(sx, sy, width);
	int listed = 0, full = menuCount;
	bool yellow = true, level = true;
	for (int i = 0; i < menuCount; i++) {
		const MenuEntry* e = &menuEntries[i];
		if (e->kind != ENTRY_NPC_EXAMINE) continue;
		listed++;
		if (e->nameRgb != 0xFFFF00) yellow = false;
		if (!e->levelAt || strncmp(e->label + e->levelAt, "(level-", 7) != 0) level = false;
	}
	pressAndHold(KEY_TOUCH, sx, sy);
	int names = 0, first = -1;
	for (int i = 0; menuOpen && i < menuCount; i++) if (menuEntries[i].kind == ENTRY_PERSON) {
		if (first < 0) first = i;
		names++;
	}
	crowdShot(GFX_BOTTOM, "crowd_names");
	bool one = false, back = false, sent = false;
	if (first >= 0) {
		int who = menuEntries[first].who;
		tapMenuRow(first);
		one = menuOpen && menuCount >= 3 && menuEntries[menuCount - 1].kind == ENTRY_CANCEL;
		for (int i = 0; i < menuCount - 1; i++) if (menuEntries[i].who != who) one = false;
		crowdShot(GFX_BOTTOM, "crowd_one");
		pressAndHold(KEY_B, 0, 0);
		int again = 0;
		for (int i = 0; menuOpen && i < menuCount; i++) if (menuEntries[i].kind == ENTRY_PERSON) again++;
		back = again == names;
		tapMenuRow(first);
		long before = actionsSent;
		for (int i = 0; i < menuCount; i++) if (menuEntries[i].kind == ENTRY_NPC_EXAMINE) {
			tapMenuRow(i);
			break;
		}
		sent = !menuOpen && actionsSent == before + 1 && crossKind == 2;
	}
	fprintf(testOut, "crowd there=%d on_screen=%d hidden=%d rows=%d listed=%d yellow=%d level=%d names=%d one=%d back=%d sent=%d\n", there, seen, hidden, full, listed, yellow, level, names, one, back, sent);
	fflush(testOut);
	if (gameOnBottom) swapScreens();
	int moved = speechMoved, most = 0;
	bool apart = true;
	net_command(&net, "ov chorus");
	for (int t = 0; t < 40; t++) {
		gameFrames(50);
		if (speechCount > most) {
			most = speechCount;
			if (most > 5) capture(gameScreen(), AUTOTEST_DIR "autotest_crowd_speech.bmp");
		}
		for (int i = 0; i < speechCount; i++)
			for (int k = 0; k < i; k++) {
				bool across = abs(speechAt[i].x - speechAt[k].x) < speechAt[i].half + speechAt[k].half;
				bool down = speechAt[i].bottom > speechAt[k].bottom - speechAt[k].height && speechAt[k].bottom > speechAt[i].bottom - speechAt[i].height;
				if (across && down) apart = false;
			}
	}
	fprintf(testOut, "speech shown=%d moved=%d apart=%d verts=%d\n", most, speechMoved - moved, apart, overlayVerts);
	overCommand("ov crowd 0 0 0", 1500);
	return crosses && there == CROWD && hidden >= CROWD - 1 && listed >= CROWD && yellow && level && names >= CROWD && one && back && sent && most > 5 && speechMoved > moved && apart;
}

static int talkRow(int widget) {
	Widget w[MAX_WIDGETS];
	int count = panelLayout(320, w);
	for (int i = 0; i < count; i++) if (w[i].id == widget) return i;
	return -1;
}

static bool talkFriend(const char* name, bool online) {
	uint64_t key = net_name_key(name);
	for (int i = 0; i < net.friendCount; i++) if (net.friends[i].key == key) return !online || net.friends[i].world > 0;
	return false;
}

// Needs the other player in the "talkpal" test, started a little later.
static bool talkTest(void) {
	overHome();
	openTab(TAB_FRIENDS);
	gameFrames(400);
	if (!talkFriend("azatest1", false)) {
		testKeyboardText = "azatest1";
		tapWidget(WIDGET_SOCIAL_ADD);
		gameFrames(1000);
	}
	bool in = false, out = false, from = false, crown = false, own = false;
	openTab(TAB_OPTIONS);
	if (optionOn(1)) tapWidget(WIDGET_OPTION0 + 1);
	gameFrames(1500);
	// One that is still on the screen as they are set apart must not show twice.
	net.chat[net.chatVersion % NET_CHAT_LINES] = (NetChat){.kind = NET_CHAT_FROM, .who = "Early", .text = "just before"};
	net.chatVersion++;
	gameFrames(100);
	bool early = false;
	for (int i = 0; i < overlayRowCount; i++) if (strstr(overlayRows[i].text, "just before")) early = true;
	bool plain = !chatSplit() && splitCount == 0 && early;
	tapWidget(WIDGET_OPTION0 + 1);
	for (int t = 0; t < 30 && !chatSplit(); t++) gameFrames(100);
	bool on = chatSplit();
	tapWidget(WIDGET_TAB_CHAT);
	testKeyboardText = "my crown shows";
	tapWidget(WIDGET_CHAT_SAY);
	for (int t = 0; t < 700 && !(in && from && chatHas(NET_CHAT_PUBLIC, "crown shows")); t++) {
		gameFrames(100);
		in = in || chatHas(NET_CHAT_LOGIN, "Azatest1 has logged in.");
		from = from || chatHas(NET_CHAT_FROM, "his is from the pal");
	}
	for (long i = net.chatVersion > NET_CHAT_LINES ? net.chatVersion - NET_CHAT_LINES : 0; i < net.chatVersion; i++) {
		const NetChat* line = &net.chat[i % NET_CHAT_LINES];
		if (line->kind == NET_CHAT_PUBLIC && strstr(line->text, "crown shows") && line->rights == 2) own = true;
		if (line->kind == NET_CHAT_FROM && strstr(line->text, "from the pal") && line->rights == 2) crown = true;
	}
	testKeyboardText = "azatest1";
	testKeyboardNext = "and this is a long answer that has to go over more than a single line up there";
	tapWidget(WIDGET_CHAT_PRIVATE);
	gameFrames(1500);
	bool apart = splitCount >= 3;
	for (int i = 0; i < splitCount; i++) fprintf(testOut, "  split %d '%s'\n", i, splitRows[i].text);
	for (int i = 0; i < overlayRowCount; i++) if (strncmp(overlayRows[i].text, "From ", 5) == 0 || strstr(overlayRows[i].text, "logged in")) apart = false;
	crowdShot(gameScreen(), "talk_split");
	crowdShot(GFX_BOTTOM, "talk_chat");
	gameFrames(6000);
	bool stays = splitCount >= 3;
	int verts = overlayVerts;
	for (int t = 0; t < 600 && !out; t++) {
		gameFrames(100);
		out = chatHas(NET_CHAT_LOGIN, "Azatest1 has logged out.");
	}
	openTab(TAB_OPTIONS);
	bool row = talkRow(WIDGET_OPTION0 + 1) >= 0;
	tapWidget(WIDGET_OPTION0 + 1);
	for (int t = 0; t < 30 && chatSplit(); t++) gameFrames(100);
	gameFrames(200);
	bool off = splitCount == 0;
	fprintf(testOut, "talk in=%d out=%d from=%d crown=%d own_crown=%d plain=%d on=%d apart=%d stays=%d row=%d off=%d verts=%d\n", in, out, from, crown, own, plain, on, apart, stays, row, off, verts);
	return in && out && from && crown && own && plain && on && apart && stays && off;
}

static bool talkPalTest(void) {
	openTab(TAB_FRIENDS);
	gameFrames(400);
	if (!talkFriend("cwalk1", false)) {
		testKeyboardText = "cwalk1";
		tapWidget(WIDGET_SOCIAL_ADD);
	}
	bool there = false;
	for (int t = 0; t < 600 && !there; t++) {
		gameFrames(100);
		there = talkFriend("cwalk1", true);
	}
	tapWidget(WIDGET_TAB_CHAT);
	testKeyboardText = "cwalk1";
	testKeyboardNext = "this is from the pal";
	tapWidget(WIDGET_CHAT_PRIVATE);
	bool back = false;
	for (int t = 0; t < 400 && !back; t++) {
		gameFrames(100);
		back = chatHas(NET_CHAT_FROM, "long answer");
	}
	gameFrames(8000);
	fprintf(testOut, "talkpal there=%d back=%d\n", there, back);
	return there && back;
}
