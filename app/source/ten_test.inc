// The last ten things before textures, with commands of the private test server.

static bool tenChatHas(int kind, const char* words) {
	long first = net.chatVersion > 12 ? net.chatVersion - 12 : 0;
	for (long i = net.chatVersion - 1; i >= first; i--) {
		const NetChat* line = &net.chat[i % NET_CHAT_LINES];
		if (line->kind == kind && strstr(line->text, words)) return true;
	}
	return false;
}

static bool tenSpeechTest(void) {
	overCommand("ov say Zezima:clanreq:", 1200);
	bool war = tenChatHas(NET_CHAT_CLAN_WAR, "wishes to challenge your clan to a Clan War.");
	tapWidget(WIDGET_TAB_CHAT);
	gameFrames(400);
	int rows = 0;
	for (int i = 0; i < chatRowCount; i++) if (strcasecmp(chatRows[i].request, "Zezima") == 0 && chatRows[i].duel) rows++;
	// A phrase with a gap, found by looking for one that takes an item.
	char words[QC_TEXT] = "", command[96], said[NET_CHAT_TEXT];
	int phrase = -1, plain = -1;
	quickLoad();
	const Js5Group* g = &world.cache.index[QC_ARCHIVE].groups[1];
	for (u32 i = 0; i < g->size && (phrase < 0 || plain < 0); i++) {
		QuickGap gaps[QC_GAPS];
		int id = (int)(g->fileIds ? g->fileIds[i] : i), count = 0;
		if (!quickRead(id, words, sizeof(words), gaps, &count, NULL)) continue;
		if (phrase < 0 && count == 1 && gaps[0].type == 1) phrase = id;
		if (plain < 0 && !strstr(words, "...") && strlen(words) > 5) plain = id;
	}
	snprintf(command, sizeof(command), "ov phrase %d %d", plain >> 8, plain & 255);
	overCommand(command, 900);
	quickRead(plain, words, sizeof(words), NULL, NULL, NULL);
	bool simple = plain >= 0 && tenChatHas(NET_CHAT_PUBLIC, words) && strcmp(net.self.overhead, words) == 0;
	snprintf(command, sizeof(command), "ov phrase %d %d %d %d", phrase >> 8, phrase & 255, 4151 >> 8, 4151 & 255);
	overCommand(command, 900);
	snprintf(said, sizeof(said), "%s", net.self.overhead);
	bool filled = phrase >= 0 && tenChatHas(NET_CHAT_PUBLIC, "Abyssal whip") && !strstr(said, "...");
	gameFrames(300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ten_chat.bmp");
	fprintf(testOut, "ten_speech war=%d rows=%d simple=%d '%s' filled=%d '%s' errors=%ld\n", war, rows, simple, words, filled, said, net.playerErrors);
	return war && rows > 0 && simple && filled;
}

static bool tenListsTest(void) {
	int friendCount = net.friendCount;
	uint64_t self = net_name_key(net.looks[NET_SELF_ID].name);
	long sent = net.socialSent;
	openTab(TAB_FRIENDS);
	gameFrames(500);
	testKeyboardText = net.looks[NET_SELF_ID].name;
	pressSocialAdd();
	bool own = tenChatHas(NET_CHAT_GAME, "You can't add yourself to your own friend list.") && strstr(socialNote, "yourself");
	net.ignores[net.ignoreCount++] = net_name_key("tentester");
	testKeyboardText = "tentester";
	pressSocialAdd();
	bool other = tenChatHas(NET_CHAT_GAME, "Please remove Tentester from your ignore list first.");
	panelDirty = true;
	gameFrames(1300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ten_list.bmp");
	bool twice = net_add_ignore(&net, net_name_key("tentester")) == 2 && tenChatHas(NET_CHAT_GAME, "Tentester is already on your ignore list.");
	net.ignoreCount--;
	int real = net.friendCount;
	net.friendCount = NET_MAX_FRIENDS;
	bool full = net_add_friend(&net, self) == 1 && tenChatHas(NET_CHAT_GAME, "Your friend list is full.");
	net.friendCount = real;
	testKeyboardText = NULL;
	socialNote[0] = 0;
	fprintf(testOut, "ten_lists own=%d other=%d twice=%d full=%d sent=%ld kept=%d\n", own, other, twice, full, net.socialSent - sent, net.friendCount == friendCount);
	return own && other && twice && full && net.socialSent == sent;
}

static bool tenLevelsTest(void) {
	int before = net.looks[NET_SELF_ID].combat;
	overCommand("ov pvp 1", 1800);
	const NetLook* self = &net.looks[NET_SELF_ID];
	int combat = self->combat, all = self->combatFull, range = self->combatRange;
	overCommand("ov pvp 0", 1800);
	bool read = all == combat + 5 && range == 7 && self->combatRange == -1 && self->combatFull == self->combat;
	// Someone else, made up here: how they are listed, and where an attack on them goes.
	static NetLook kept[2];
	static char options[NET_PLAYER_OPTIONS][24];
	const int WHO = 1999;
	kept[0] = net.looks[NET_SELF_ID];
	kept[1] = net.looks[WHO];
	memcpy(options, net.playerOptions, sizeof(options));
	NetLook *me = &net.looks[NET_SELF_ID], *them = &net.looks[WHO];
	memset(them, 0, sizeof(*them));
	snprintf(them->name, sizeof(them->name), "Rival");
	them->npcId = -1;
	them->valid = 1;
	me->combat = 60;
	them->combat = 50;
	them->combatFull = 55;
	me->combatRange = them->combatRange = 7;
	snprintf(net.playerOptions[0], sizeof(net.playerOptions[0]), "Attack");
	char label[40];
	playerLabel(them, label, sizeof(label));
	menuCount = 0;
	addEntry(ENTRY_PLAYER, WHO, 0, 0, 0, "Attack", label);
	u32 near = menuEntries[0].levelRgb;
	them->combat = 20;
	them->combatFull = 20;
	menuCount = 0;
	char far[40];
	playerLabel(them, far, sizeof(far));
	addEntry(ENTRY_PLAYER, WHO, 0, 0, 0, "Attack", far);
	u32 away = menuEntries[0].levelRgb;
	menuCount = 0;
	int capeA = -1, capeB = -1; // two team capes of different teams
	for (int i = 4315; i < 4415; i++) {
		const ObjDef* d = itemDef(i);
		if (!d || !d->team) continue;
		if (capeA < 0) capeA = i;
		else if (itemDef(capeA)->team != d->team) {
			capeB = i;
			break;
		}
	}
	bool weakLow = playerOptionLow(them, 0);
	them->combat = 100;
	bool strongLow = playerOptionLow(them, 0);
	int slotA = -1, slotB = -1;
	for (int i = 0; i < wearCount; i++) {
		if (wearIds[i] == capeA) slotA = i;
		if (wearIds[i] == capeB) slotB = i;
	}
	scene_get_obj(&mainModels, capeA); // as drawing someone who wears it does
	scene_get_obj(&mainModels, capeB);
	bool teams = false, foes = false;
	if (slotA >= 0 && slotB >= 0) {
		me->slots[1] = them->slots[1] = (u16)(32768 + slotA);
		them->combat = 20;
		teams = playerOptionLow(them, 0);
		them->slots[1] = (u16)(32768 + slotB);
		them->combat = 100;
		foes = !playerOptionLow(them, 0);
	}
	net.looks[NET_SELF_ID] = kept[0];
	net.looks[WHO] = kept[1];
	memcpy(net.playerOptions, options, sizeof(options));
	fprintf(testOut, "ten_levels before=%d read=%d combat=%d all=%d range=%d label='%s' near=%06lx away=%06lx capes=%d,%d weak_low=%d strong_low=%d team_low=%d foe_first=%d\n", before, read, combat, all, range, label,
		(unsigned long)near, (unsigned long)away, slotA, slotB, weakLow, strongLow, teams, foes);
	return read && strcmp(label, "Rival (level-50+5)") == 0 && near != 0xFFFFFF && away == 0xFFFFFF && !weakLow && strongLow && teams && foes;
}

static bool tenScreensTest(void) {
	overCommand("ov page 13", 1500);
	IfaceComponent* c = cs2_component(13 << 16 | 11);
	int x = c ? c->x : -1, y = c ? c->y : -1;
	overCommand("ov place 13 11 200 -20", 900);
	c = cs2_component(13 << 16 | 11);
	bool moved = screenActive() && c && c->x == 200 && c->y == -20 && c->xMode == 0 && (x != 200 || y != -20);
	int nx = c ? c->x : -1, ny = c ? c->y : -1;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ten_pin.bmp");
	net_close_modal(&net);
	for (int t = 0; t < 40 && screenActive(); t++) gameFrames(100);
	bool forgotten = !screenActive();
	fprintf(testOut, "ten_pin active=%d places=%d known=%d subs", screenActive(), net.placeCount, screenHasPage(13));
	for (int i = 0; i < net.subCount; i++) if (net.subs[i].id == 13) fprintf(testOut, " %x", net.subs[i].parent);
	fprintf(testOut, "\n");
	for (int i = 0; i < net.placeCount; i++) if (net.places[i].id >> 16 == 13) forgotten = false;
	// Putting a book away ends the reading.
	startSeq(&net.self, 1350, 0);
	bool reading = net.self.seqId == 1350;
	int32_t put[1] = {517};
	int result = cs2_run(put, 1, -1);
	bool ended = net.self.seqId == -1;
	gameFrames(500);
	fprintf(testOut, "ten_screens moved=%d from=%d,%d to=%d,%d forgotten=%d reading=%d ended=%d script=%d\n", moved, x, y, nx, ny, forgotten, reading, ended, result);
	return moved && forgotten && reading && ended && result == 0;
}

static bool tenLoopTest(void) {
	openTab(TAB_MUSIC);
	for (int t = 0; t < 60 && musicRowCount == 0; t++) gameFrames(100);
	int before = net.varps[MUSIC_LOOP_VARP], width = gameOnBottom ? 400 : 320;
	tap(width - 30, CONTENT_TOP + 12);
	for (int t = 0; t < 30 && net.varps[MUSIC_LOOP_VARP] == before; t++) gameFrames(100);
	int after = net.varps[MUSIC_LOOP_VARP];
	gameFrames(1300);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_ten_loop.bmp");
	tap(width - 30, CONTENT_TOP + 12);
	for (int t = 0; t < 30 && net.varps[MUSIC_LOOP_VARP] != before; t++) gameFrames(100);
	fprintf(testOut, "ten_loop before=%d after=%d back=%d\n", before, after, net.varps[MUSIC_LOOP_VARP]);
	return before != after && net.varps[MUSIC_LOOP_VARP] == before;
}

static bool tenTest(void) {
	overHome();
	const char* last = net_component_text(&net, 378 << 16 | 116);
	bool address = (u32)net.lastAddress == 0x7F000001 && last && strstr(last, "last logged in");
	fprintf(testOut, "ten_address %08lx '%s'\n", (unsigned long)net.lastAddress, last ? last : "");
	bool speech = tenSpeechTest(), lists = tenListsTest();
	fflush(testOut);
	bool levels = tenLevelsTest(), screens = tenScreensTest(), loop = tenLoopTest();
	fprintf(testOut, "ten address=%d speech=%d lists=%d levels=%d screens=%d loop=%d\n", address, speech, lists, levels, screens, loop);
	return address && speech && lists && levels && screens && loop;
}

// The title screen: its fires, a new account, the worlds, and replies only a pretend server on port 43999 gives.
static void titleFor(int ms) {
	long start = nowMs();
	while ((u32)nowMs() - (u32)start < (u32)ms) {
		flamesTick();
		gspWaitForVBlank();
	}
}

static bool titleTest(bool* sceneReady) {
	const int GO_X = LOGIN_BUTTON_X + 10, BACK_X = EXIT_BUTTON_X + 10, BUTTON_Y = LOGIN_BUTTON_Y + 10;
	char player[16], host[64], fresh[13];
	int port = serverPort;
	snprintf(player, sizeof(player), "%s", username);
	snprintf(host, sizeof(host), "%s", serverHost);
	openTab(TAB_OPTIONS);
	gameFrames(800);
	tapWidget(WIDGET_LOGOUT);
	for (int t = 0; t < 150 && online; t++) gameFrames(100);
	if (online) return false;
	endSession();
	*sceneReady = false;
	loginOpen("");
	titleFor(4000);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_title_fire.bmp");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title.bmp");
	long frames = flameFrames;
	fprintf(testOut, "title fires=%d frames=%ld ms_max=%.1f runes=%d\n", flameHeat != NULL, frames, flameMsMax, flameRuneCount);
	flamePattern(&flameRunes[0]);
	titleFor(5500);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_title_rune.bmp");

	loginPress(30, LOGIN_MORE_Y + 8, sceneReady);
	snprintf(fresh, sizeof(fresh), "ten_%lu", (unsigned long)(osGetTime() / 1000 % 10000000));
	testKeyboardText = fresh;
	loginPress(LOGIN_FIELD_X + 9, LOGIN_USER_Y + 8, sceneReady);
	testKeyboardText = "secret77";
	loginPress(LOGIN_FIELD_X + 9, LOGIN_PASS_Y + 8, sceneReady);
	testKeyboardText = "secret78";
	loginPress(LOGIN_FIELD_X + 9, LOGIN_SERVER_Y + 8, sceneReady);
	loginPress(GO_X, BUTTON_Y, sceneReady);
	bool differ = strstr(loginMessage, "not the same") != NULL;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title_create.bmp");
	testKeyboardText = "secret77";
	loginPress(LOGIN_FIELD_X + 9, LOGIN_SERVER_Y + 8, sceneReady);
	loginPress(GO_X, BUTTON_Y, sceneReady);
	bool made = loginPage == LOGIN_PAGE_MAIN && strcmp(username, fresh) == 0 && strcmp(password, "secret77") == 0 && !createPassword[0];
	fprintf(testOut, "title create differ=%d made=%d reply=%d message='%s'\n", differ, made, net.reply, loginMessage);
	loginPress(30, LOGIN_MORE_Y + 8, sceneReady);
	snprintf(createPassword, sizeof(createPassword), "secret77");
	snprintf(createAgain, sizeof(createAgain), "secret77");
	loginPress(GO_X, BUTTON_Y, sceneReady);
	bool taken = net.reply == 20 && strstr(loginMessage, "not available") != NULL;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title_taken.bmp");
	fprintf(testOut, "title taken=%d reply=%d message='%s'\n", taken, net.reply, loginMessage);
	loginPress(BACK_X, BUTTON_Y, sceneReady);
	loginPress(170, LOGIN_MORE_Y + 8, sceneReady);
	bool worlds = loginWorldCount == 1 && loginWorlds[0].id == 1 && loginWorlds[0].players >= 0 && strcmp(loginWorlds[0].region, "Anywhere, USA") == 0;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title_world.bmp");
	fprintf(testOut, "title worlds=%d count=%d '%s' '%s' '%s' flags=%d players=%d\n", worlds, loginWorldCount, loginWorlds[0].activity, loginWorlds[0].region, loginWorlds[0].host, loginWorlds[0].flags, loginWorlds[0].players);
	loginPress(60, WORLD_ROW_Y + 8, sceneReady);
	bool stays = loginPage == LOGIN_PAGE_MAIN && strcmp(serverHost, host) == 0 && serverPort == port;

	serverPort = 43999;
	loginPress(170, LOGIN_MORE_Y + 8, sceneReady);
	bool six = loginWorldCount == 6 && loginWorlds[2].players == -1 && strcmp(loginWorlds[1].region, "Canada") == 0 && loginWorlds[3].flags == 9;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title_worlds.bmp");
	loginPress(GO_X, BUTTON_Y, sceneReady);
	loginPress(60, WORLD_ROW_Y + 8, sceneReady);
	bool chose = strcmp(serverHost, "world5.example") == 0 && serverPort == 43599;
	fprintf(testOut, "title stays=%d six=%d chose=%d %s:%d\n", stays, six, chose, serverHost, serverPort);
	snprintf(serverHost, sizeof(serverHost), "%s", host);
	serverPort = 43999;
	loginPress(30, LOGIN_MORE_Y + 8, sceneReady);
	snprintf(createName, sizeof(createName), "rune");
	snprintf(createPassword, sizeof(createPassword), "secret77");
	snprintf(createAgain, sizeof(createAgain), "secret77");
	loginPress(GO_X, BUTTON_Y, sceneReady);
	bool offered = strstr(loginMessage, "Rune1, Rune2") != NULL;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title_offer.bmp");
	fprintf(testOut, "title offered=%d message='%s'\n", offered, loginMessage);
	loginPress(BACK_X, BUTTON_Y, sceneReady);
	snprintf(password, sizeof(password), "secret77");
	long start = nowMs();
	loginPress(GO_X, BUTTON_Y, sceneReady);
	long waited = nowMs() - start;
	bool hop = net.reply == 3 && waited > 2800;
	fprintf(testOut, "title hop=%d reply=%d ms=%ld message='%s'\n", hop, net.reply, waited, loginMessage);
	loginPress(GO_X, BUTTON_Y, sceneReady);
	bool lent = net.reply == 29 && net.replyDetail == 1 && strstr(loginMessage, "lent items") != NULL;
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title_lent.bmp");
	fprintf(testOut, "title again_then_lent=%d reply=%d message='%s'\n", lent, net.reply, loginMessage);
	loginPress(GO_X, BUTTON_Y, sceneReady);
	bool limit = net.reply == 9 && strstr(loginMessage, "Login limit") != NULL;
	serverPort = 1;
	loginPress(GO_X, BUTTON_Y, sceneReady);
	bool nobody = net.reply == 0 && strstr(loginMessage, "Error connecting") != NULL;
	fprintf(testOut, "title limit=%d nobody=%d message='%s'\n", limit, nobody, loginMessage);

	// And back into the game, with everything the title used given back.
	serverPort = port;
	snprintf(username, sizeof(username), "%s", player);
	int result = LOGIN_STAY;
	for (int attempt = 0; attempt < 12 && result == LOGIN_STAY; attempt++) {
		snprintf(password, sizeof(password), "password1");
		result = loginPress(GO_X, BUTTON_Y, sceneReady);
		if (result == LOGIN_STAY) titleFor(6000);
	}
	bool freed = flameHeat == NULL && flameStill == NULL;
	gameFrames(2000);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_title_welcome.bmp");
	fprintf(testOut, "title back=%d freed=%d scene=%d\n", result == LOGIN_DONE, freed, *sceneReady);
	return frames > 40 && flameRuneCount == 0 && differ && made && taken && worlds && stays && six && chose && offered && hop && lent && limit && nobody && result == LOGIN_DONE && freed && *sceneReady;
}
