// Focus tests for being moved by the server, the lock with letters, chat filters, reports, speech in colour, the compass,
// leaving when idle and movement between frames.

// The server moves the player along a line, and the view goes with it without a jump.
static bool glideTest(void) {
	overHome();
	int fromX = net_world_x(&net), fromY = net_world_y(&net);
	long seen = slidesSeen;
	yaw = 0;
	net_command(&net, "ov slide 0 4 30 120");
	float last = net.self.viewY, jump = 0, first = last, back = 0;
	int zone = net.zoneY, steps = 0;
	bool shot = false;
	u32 start = (u32)nowMs(), begun = 0, ended = 0;
	while ((u32)nowMs() - start < 6000) {
		gameFrames(1);
		if (net.zoneY != zone) {
			fprintf(testOut, "glide the area changed\n");
			return false;
		}
		float step = net.self.viewY - last;
		last = net.self.viewY;
		if (step > jump) jump = step;
		if (step < back) back = step;
		if (fabsf(playerViewZ + net.self.viewY) > 0.01f) back = -9; // the camera is elsewhere
		if (step <= 0.0001f) continue;
		if (!begun) begun = (u32)nowMs();
		ended = (u32)nowMs();
		steps++;
		if (!shot && net.self.viewY - first > 2) {
			shot = true;
			capture(gameScreen(), AUTOTEST_DIR "autotest_glide.bmp");
		}
	}
	bool there = net_world_x(&net) == fromX && net_world_y(&net) == fromY + 4;
	float travelled = net.self.viewY - first;
	fprintf(testOut, "glide there=%d travelled=%.2f biggest_step=%.3f back=%.3f steps=%d ms=%lu slides=%ld\n", there, travelled, jump, back, steps, (unsigned long)(ended - begun), slidesSeen - seen);
	return there && fabsf(travelled - 4) < 0.05f && jump < 0.4f && back > -0.005f && steps > 20 && ended - begun > 1300 && slidesSeen > seen;
}

static bool flagTest(void) {
	overHome();
	openTab(TAB_BAG);
	tapWidget(WIDGET_TAB_MAP);
	walkTo(net.localX, net.localY + 8);
	gameFrames(700);
	bool set = walkFlagX >= 0;
	net_command(&net, "ov flag");
	int waited = 0;
	for (; waited < 1500 && walkFlagX >= 0; waited += 50) gameFrames(50);
	bool gone = walkFlagX < 0, walking = net.localY != walkFlagY;
	fprintf(testOut, "flag set=%d gone=%d ms=%d walking=%d\n", set, gone, waited, walking);
	return set && gone;
}

static char lockLetter(int component) {
	const IfaceComponent* c = cs2_component(298 << 16 | component);
	return c && c->text ? c->text[0] : '?';
}

static bool lockPress(int component) {
	for (int i = 0; i < screenNow.itemCount; i++) {
		const ScreenItem* at = &screenNow.items[i];
		if (at->c->id != (298 << 16 | component)) continue;
		ScreenEntry entry;
		if (screen_entries(&screenNow, screenHost(), at->x + at->w / 2, at->y + at->h / 2, &entry, 1) < 1) return false;
		if (screen_press(&entry, &net)) screenDirty = true;
		gameFrames(800);
		return true;
	}
	return false;
}

static bool lockTest(void) {
	overCommand("ov page 298", 0);
	for (int t = 0; t < 40 && !(screenActive() && screenNow.id == 298); t++) gameFrames(100);
	gameFrames(1500);
	char now[5] = {lockLetter(26), lockLetter(30), lockLetter(34), lockLetter(38), 0}, set[5], turned[5];
	overCommand("ov varcs 3 11 200 25", 1500); // the third is no letter, and goes back to the first. They count from the right
	for (int i = 0; i < 4; i++) set[i] = lockLetter(26 + i * 4);
	bool forward = lockPress(28), backward = lockPress(39);
	for (int i = 0; i < 4; i++) turned[i] = lockLetter(26 + i * 4);
	set[4] = turned[4] = 0;
	pageShot(AUTOTEST_DIR "autotest_lock.bmp");
	bool enter = false; // the one the server lets the player press, by its access list
	ScreenEntry entry;
	for (int i = 0; i < screenNow.itemCount; i++) {
		const ScreenItem* at = &screenNow.items[i];
		if (at->c->id == (298 << 16 | 1) && screen_entries(&screenNow, screenHost(), at->x + at->w / 2, at->y + at->h / 2, &entry, 1) > 0) enter = strcmp(entry.label, "Enter") == 0;
	}
	tap(320 - 30, 10); // Close. The picture of a way out cannot be pressed in the original either
	for (int t = 0; t < 30 && screenActive(); t++) gameFrames(100);
	bool shut = !screenActive();
	fprintf(testOut, "lock first=%s set=%s turned=%s pressed=%d,%d enter=%d closed=%d\n", now, set, turned, forward, backward, enter, shut);
	return strcmp(now, "AAAA") == 0 && strcmp(set, "ZALD") == 0 && forward && backward && enter && strcmp(turned, "AALC") == 0 && shut;
}

// The server answers each press a little later, and an answer to an older one undoes a newer one, as in the original.
static void filterTap(int which) {
	tapWidget(WIDGET_FILTER0 + which);
	gameFrames(900);
}

static bool filtersAre(const char* want) {
	overCommand("ov filters", 900);
	bool same = strcmp(net.lastMessage, want) == 0;
	if (!same) fprintf(testOut, "  filters wanted '%s', server says '%s'\n", want, net.lastMessage);
	return same;
}

static int chatRowsWith(const char* text) {
	int found = 0;
	for (int i = 0; i < chatRowCount; i++) if (strstr(chatRows[i].text, text)) found++;
	return found;
}

static bool filterTest(void) {
	tapWidget(WIDGET_TAB_CHAT);
	for (int i = 0; i < 4 && net.publicFilter; i++) filterTap(0); // an earlier test can have left them
	for (int i = 0; i < 3 && net.tradeFilter; i++) filterTap(2);
	bool start = filtersAre("filters 0 0 0");
	testKeyboardText = "filter words";
	tapWidget(WIDGET_CHAT_SAY);
	gameFrames(1500);
	int on = chatRowsWith("filter words");
	pageShot(AUTOTEST_DIR "autotest_filters.bmp");
	filterTap(0);
	filterTap(0); // off
	filterTap(1);
	filterTap(2);
	filterTap(2);
	gameFrames(600);
	bool sent = filtersAre("filters 2 0 2"); // the server never keeps the one for private chat, and says so
	int off = chatRowsWith("filter words");
	bool quiet = !net_overhead_shown(&net, "nobody here");
	pageShot(AUTOTEST_DIR "autotest_filters_off.bmp");
	filterTap(0); // hidden from the list only
	bool overheads = net_overhead_shown(&net, "nobody here");
	int hidden = chatRowsWith("filter words");
	filterTap(0);
	filterTap(1);
	filterTap(1);
	filterTap(2);
	gameFrames(600);
	bool back = filtersAre("filters 0 0 0");
	int again = chatRowsWith("filter words");
	fprintf(testOut, "filters start=%d on=%d sent=%d off=%d quiet=%d overheads=%d hidden=%d back=%d again=%d\n", start, on, sent, off, quiet, overheads, hidden, back, again);
	return start && on > 0 && sent && off == 0 && quiet && overheads && hidden == 0 && back && again == on;
}

static bool reportOnce(const char* name, int row, const char* want) {
	tapWidget(WIDGET_TAB_CHAT);
	testKeyboardText = name;
	tapWidget(WIDGET_REPORT);
	gameFrames(400);
	bool open = pageKind == PAGE_REPORT;
	if (row == 11) {
		pageShot(AUTOTEST_DIR "autotest_report.bmp");
		pageScroll = reportTotal(320) - (PAGE_BOTTOM - PAGE_TOP);
	}
	tap(60, PAGE_TOP + row * REPORT_ROW_H - pageScroll + 10);
	gameFrames(1200);
	bool said = false;
	for (long i = net.chatVersion - 3; i < net.chatVersion; i++) if (i >= 0 && strcmp(net.chat[i % NET_CHAT_LINES].text, want) == 0) said = true;
	if (!open || !said) fprintf(testOut, "  report %s open=%d last='%s'\n", name, open, net.lastMessage);
	return open && said && pageKind == PAGE_NONE;
}

static bool reportTest(void) {
	bool nobody = reportOnce("zzqqxx", 11, "Invalid player name.");
	gameFrames(1000);
	bool self = reportOnce(username, 0, "You can't report yourself!");
	fprintf(testOut, "report nobody=%d self=%d\n", nobody, self);
	return nobody && self;
}

static bool speechTest(void) {
	static const struct { const char *said, *file; int colour, effect, wait; } LINES[] = {
		{"red:wave:Hello wave", "wave", 1, 1, 500}, {"glow1:Hello glow", "glow", 9, 0, 1300}, {"cyan:scroll:Hello scrolling words", "scroll", 3, 4, 1300},
		{"slide:Hello slide", "slide", 0, 5, 350}, {"flash3:shake:Hello shake", "shake", 8, 3, 200}, {"wave2:purple:Hello", "wave2", 0, 2, 500},
	};
	overHome();
	yaw = 0;
	pitch = 0.6f;
	zoom = 9;
	tapWidget(WIDGET_TAB_CHAT);
	bool ok = true;
	if (net.varps[171] != 0) fprintf(testOut, "  speech effects are off\n");
	for (int i = 0; i < 6; i++) {
		testKeyboardText = LINES[i].said;
		net.self.overhead[0] = 0;
		tapWidget(WIDGET_CHAT_SAY);
		for (int t = 0; t < 100 && !net.self.overhead[0]; t++) gameFrames(20);
		gameFrames(LINES[i].wait);
		char path[80];
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_say_%s.bmp", LINES[i].file);
		capture(gameScreen(), path);
		bool same = net.self.overheadColour == LINES[i].colour && net.self.overheadEffect == LINES[i].effect && strstr(net.self.overhead, "Hello") && !strstr(net.self.overhead, "wave:") && !strstr(net.self.overhead, "red:");
		if (!same) fprintf(testOut, "  speech '%s' came as %d,%d '%s'\n", LINES[i].said, net.self.overheadColour, net.self.overheadEffect, net.self.overhead);
		if (i < 5) ok = ok && same;
		else ok = ok && net.self.overheadEffect == 2 && net.self.overheadColour == 0; // the colour has to come first, so the rest stays as text
		gameFrames(1800);
	}
	overCommand("ov force ~marked_words", 1200);
	bool forced = strcmp(net.self.overhead, "marked words") == 0 && chatRowsWith("marked words") == 1;
	fprintf(testOut, "speech ok=%d forced=%d '%s'\n", ok, forced, net.self.overhead);
	return ok && forced;
}

static bool compassTest(void) {
	openTab(TAB_BAG);
	tapWidget(WIDGET_TAB_MAP);
	yaw = 1.0f;
	pageShot(AUTOTEST_DIR "autotest_compass.bmp");
	long sent = actionsSent;
	int flag = walkFlagX;
	tap(COMPASS_X + 4, COMPASS_Y - 3);
	bool north = yaw == 0 && actionsSent == sent && walkFlagX == flag;
	pageShot(AUTOTEST_DIR "autotest_compass_north.bmp");
	fprintf(testOut, "compass sprite=%dx%d north=%d\n", mapCompass.width, mapCompass.height, north);
	return mapCompass.pixels && north;
}

static bool figureTest(void) {
	overCommand("ov page 667", 0);
	for (int t = 0; t < 60 && !(screenActive() && screenNow.id == 667); t++) gameFrames(100);
	gameFrames(4000);
	long before = screenFigures;
	screenFigureMsMax = 0;
	u32 start = (u32)nowMs();
	pageShot(AUTOTEST_DIR "autotest_figure1.bmp");
	int first = -1;
	for (int i = 0; i < screenNow.itemCount && first < 0; i++) if (screenNow.items[i].c->type == 6 && screenNow.items[i].c->clientCode == 328) first = i;
	int yawed = first >= 0 ? screenNow.items[first].c->modelYaw : -1;
	gameFrames(1500);
	pageShot(AUTOTEST_DIR "autotest_figure2.bmp");
	long drawn = screenFigures - before;
	u32 took = (u32)nowMs() - start;
	int yawNow = first >= 0 ? screenNow.items[first].c->modelYaw : -1;
	// Drawing all of it again must give the same picture as drawing only the part that moved.
	long different = -1;
	size_t bytes = CANVAS_W * CANVAS_H * 2;
	u16* kept = first >= 0 ? malloc(bytes) : NULL;
	if (kept) {
		int missing;
		screen_redraw_moving(&screenNow, screenHost(), &missing);
		memcpy(kept, screenNow.pixels, bytes);
		screen_draw(&screenNow, screenHost());
		different = 0;
		for (int i = 0; i < CANVAS_W * CANVAS_H; i++) if (kept[i] != screenNow.pixels[i]) different++;
		free(kept);
	}
	fprintf(testOut, "figure item=%d drawn=%ld in %lu ms, longest %.2f ms, yaw %d to %d, different=%ld\n", first, drawn, (unsigned long)took, screenFigureMsMax, yawed, yawNow, different);
	net_close_modal(&net);
	gameFrames(1000);
	return first >= 0 && drawn >= 8 && yawed != yawNow && different == 0;
}

static bool parityTest(void) {
	bool glide = glideTest(), flag = flagTest(), lock = lockTest(), filters = filterTest(), report = reportTest(), speech = speechTest(), compass = compassTest(), figure = figureTest();
	fprintf(testOut, "parity glide=%d flag=%d lock=%d filters=%d report=%d speech=%d compass=%d figure=%d\n", glide, flag, lock, filters, report, speech, compass, figure);
	return glide && flag && lock && filters && report && speech && compass && figure;
}

static bool idleTest(void) {
	overHome();
	overCommand("ov plain", 500);
	idleLimitMs = 12000;
	idleTick(true);
	long sent = idlesSent;
	for (int t = 0; t < 14000 && online; t += 1000) {
		gameFrames(1000);
		idleTick(true);
	}
	bool stays = online && idlesSent == sent;
	u32 start = (u32)nowMs();
	while (online && (u32)nowMs() - start < 20000) {
		gameFrames(100);
		if (online) idleTick(false);
	}
	u32 took = (u32)nowMs() - start;
	fprintf(testOut, "idle stays=%d sent=%ld left=%d clean=%d ms=%lu\n", stays, idlesSent - sent, !online, net.loggedOut, (unsigned long)took);
	idleLimitMs = IDLE_LIMIT_MS;
	return stays && idlesSent == sent + 1 && !online && net.loggedOut && took >= 11900;
}

static u32 blendMark(const NetNpc* n) {
	const NpcModel* m = findNpcModel(n->modelKey);
	const u8* p = n->blended ? n->blended : n->pose;
	u32 mark = 0;
	for (u32 i = 0; m && p && i < m->cornerCount * VERT_SIZE; i += 4) mark = mark * 31 + *(const u32*)(p + i);
	return mark;
}

// How often the picture of the player changes, with and without the time between frames being filled in.
static int blendChanges(int* frames, double* ms) {
	u32 last = 0, start = (u32)nowMs();
	int changes = 0;
	*frames = 0;
	while ((u32)nowMs() - start < 3000) {
		gameFrames(1);
		u32 mark = blendMark(&net.self);
		if (mark != last) changes++;
		last = mark;
		(*frames)++;
	}
	*ms = 3000.0 / *frames;
	return changes;
}

static bool blendTest(void) {
	static const int PLACES[3][2] = {{3222, 3218}, {3213, 3428}, {3164, 3487}};
	bool ok = true;
	for (int i = 0; i < 3; i++) {
		char line[40];
		snprintf(line, sizeof(line), "tele %d %d 0", PLACES[i][0], PLACES[i][1]);
		overCommand(line, 9000);
		int plainFrames, frames;
		double plainMs, ms;
		blendOff = true;
		int plain = blendChanges(&plainFrames, &plainMs);
		blendOff = false;
		gameFrames(3000);
		blendMsMax = movingMsMax = blendChooseMs = blendPoseMs = 0;
		long before = blendsMade, noRoom = blendsNoRoom;
		int changes = blendChanges(&frames, &ms);
		fprintf(testOut, "blend %d,%d changes %d to %d, frame %.1f to %.1f ms, made=%ld per_frame=%.1f people=%d limit=%d no_room=%ld ms_max=%.2f moving=%d of %d ms_max=%.2f\n", PLACES[i][0], PLACES[i][1], plain, changes, plainMs, ms,
			blendsMade - before, (double)(blendsMade - before) / frames, net.npcCount + net.playerCount, blendLimit, blendsNoRoom - noRoom, blendMsMax, movingSmooth, movingOnCount, movingMsMax);
		const NpcModel* own = findNpcModel(net.self.modelKey);
		fprintf(testOut, "  choosing %.2f ms a frame, posing %.2f ms each, vertices=%d corners=%lu\n", blendChooseMs / frames, blendPoseMs / (blendsMade - before + 1), own ? own->vertexCount : 0, (unsigned long)(own ? own->cornerCount : 0));
		fflush(testOut);
		if (changes < plain * 2 || ms > plainMs + 6) ok = false;
	}
	return ok;
}
