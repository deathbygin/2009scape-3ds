// The welcome screen: what is new in this client on the top screen, and Play on the touch screen. There is nothing to see of the
// game yet at that point, because the server only sends the player's looks once it has begun.

typedef struct {
	const char* title;
	const char* lines[8]; // a paragraph each, with some room between them
	const char* link;
} UpdateEntry;

// The newest comes first, and is what the log opens on. Each has a page of its own.
static const UpdateEntry UPDATES[] = {
	{"1.2-beta: Plugins and key rebinding.",
		{"New: a Plugins page on the Settings tab. Ground item names and prices, XP drops, a Slayer tracker, player names and more. "
		 "They are all off until you turn them on.",
		 "New: Key Rebinding on the Controls page. Choose the button for each action. "
		 "By default, L and R now switch tabs, and up / down on the D-pad control zoom.",
		 "This log scrolls when it is long, and L and R show the other versions.",
		 "Fixed: grainy shadows on the ground.",
		 "Fixed: lines showing through the floors of buildings, such as Lumbridge bank.",
		 "Fixed: Automatic update delivered updates late."},
		NULL},
	{"1.1-beta: Updates and controls.",
		{"The app now updates itself when a new version is released.",
		 "There is a Swap button on the game screen, and ZR and ZL work as left and right click.",
		 "The Controls page is now on the Settings tab, with button layouts and other options to choose from.",
		 "Fixed: presses in a shop reached the inventory behind it."},
		NULL},
	{"1.0-beta: Initial release.",
		{"I hope you enjoy playing 2009scape on your 3DS device! As this is the first build of the 3DS client, your feedback is greatly "
		 "appreciated! Please post any issues you encounter to the github page so that they can be fixed promptly!"},
		"https://github.com/deathbygin/2009scape-3ds/"},
};

#define UPDATE_LEFT 30
#define UPDATE_ROOM 340
#define UPDATE_TOP 48
#define UPDATE_BOTTOM 206
#define UPDATE_FOOT 211
#define UPDATE_COUNT ((int)(sizeof(UPDATES) / sizeof(UPDATES[0])))
#define UPDATE_STEP 6 // pixels for each drawing while the button is down
// What changes when it scrolls: from one line above the text to below the foot, with the scroll bar.
#define UPDATE_EDGE 16
#define UPDATE_KEPT_X 26
#define UPDATE_KEPT_W 358
#define UPDATE_KEPT_Y (UPDATE_TOP - UPDATE_EDGE)
#define UPDATE_KEPT_H 198

static bool updateLogShown = false, updateLogSwapped = false;
static int updateAt = 0, updateScroll = 0; // which of them, and how far down
static bool updateMoved = false;
static u8* updateKept = NULL; // the empty box behind the text, since drawing that again takes too long to scroll with
static int updateLogEntries = 0, updateLogEnd = 0; // for the self-test
static long updateLogMs = 0;

// Text from the left, broken at spaces. Returns where the next line goes. Without fb it only measures.
static int updateText(u8* fb, const GameFont* f, const char* text, int y, u8 r, u8 g, u8 b) {
	while (*text) {
		char line[128];
		size_t length = strlen(text);
		if (length >= sizeof(line)) length = sizeof(line) - 1;
		for (;;) {
			snprintf(line, length + 1, "%s", text);
			if (font_width(f, line) <= UPDATE_ROOM || !strchr(line, ' ')) break;
			length = (size_t)(strrchr(line, ' ') - line);
		}
		if (fb && y > UPDATE_KEPT_Y && y < UPDATE_BOTTOM) drawFontText(fb, 400, f, line, UPDATE_LEFT, y, r, g, b);
		y += f->lineHeight + 2;
		text += length;
		while (*text == ' ') text++;
	}
	return y;
}

static int updateEntry(u8* fb, const UpdateEntry* e, int y) {
	y = updateText(fb, &overheadFont, e->title, y, 255, 255, 0) + 5;
	for (int i = 0; i < 8 && e->lines[i]; i++) y = updateText(fb, &overheadFont, e->lines[i], y, 255, 255, 255) + 7;
	if (e->link) y = updateText(fb, &overheadFont, e->link, y, 120, 210, 255) + 7;
	return y;
}

// Shows what was just drawn, and puts the same in the screen's other buffer, which saves drawing it twice.
static void updateShow(gfxScreen_t screen, u8* fb, int width) {
	u32 size = (u32)(width * SCREEN_H * 3);
	GSPGPU_FlushDataCache(fb, size);
	gfxScreenSwapBuffers(screen, false);
	gspWaitForVBlank();
	gspWaitForVBlank();
	u8* other = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	if (other == fb) return;
	memcpy(other, fb, size);
	GSPGPU_FlushDataCache(other, size);
}

static void updateBack(u8* fb, int width) {
	int scaled = titleBg.width * TITLE_SCALE_H / (titleBg.height ? titleBg.height : 1);
	fillRect(fb, width, 0, 0, width, SCREEN_H, 0, 0, 0);
	drawScaled(fb, width, &titleBg, (width - scaled) / 2, 0, scaled, TITLE_SCALE_H);
}

// The screens are stored in columns, from the bottom up. Rows are from the top of what is kept.
static void updateCopy(u8* fb, bool keep, int row, int rows) {
	for (int x = 0; x < UPDATE_KEPT_W; x++) {
		u8* on = fb + ((UPDATE_KEPT_X + x) * SCREEN_H + SCREEN_H - (UPDATE_KEPT_Y + row + rows)) * 3;
		u8* in = updateKept + (x * UPDATE_KEPT_H + UPDATE_KEPT_H - (row + rows)) * 3;
		if (keep) memcpy(in, on, (size_t)rows * 3);
		else memcpy(on, in, (size_t)rows * 3);
	}
}

static const UpdateEntry* updateLong = NULL; // the self-test puts one here that does not fit

static const UpdateEntry* updateNow(void) {
	return updateLong && updateAt == 0 ? updateLong : &UPDATES[updateAt];
}

static int updateLimit(void) {
	int over = updateEntry(NULL, updateNow(), 0) - 7 - (UPDATE_BOTTOM - UPDATE_TOP);
	return over > 0 ? over : 0;
}

// The text, cut off where the box for it ends, and below it which one it is.
static void updateLogPage(u8* fb) {
	int limit = updateLimit(), room = UPDATE_BOTTOM - UPDATE_TOP;
	updateLogEnd = updateEntry(fb, updateNow(), UPDATE_TOP - updateScroll);
	updateLogEntries = 1;
	if (updateKept) {
		updateCopy(fb, false, 0, UPDATE_EDGE);
		updateCopy(fb, false, UPDATE_BOTTOM - UPDATE_KEPT_Y, UPDATE_KEPT_H - (UPDATE_BOTTOM - UPDATE_KEPT_Y));
	}
	if (limit) {
		int size = room * room / (room + limit), y = UPDATE_TOP + (room - size) * updateScroll / limit;
		fillRect(fb, 400, 376, UPDATE_TOP, 4, room, 40, 34, 26);
		fillRect(fb, 400, 376, y, 4, size, 200, 170, 110);
	}
	char text[48];
	snprintf(text, sizeof(text), limit ? "%d of %d - D-pad scrolls" : "%d of %d", updateAt + 1, UPDATE_COUNT);
	drawCentred(fb, 400, &smallFont, text, 200, UPDATE_FOOT, 200, 184, 150);
	if (updateAt > 0) drawFontText(fb, 400, &smallFont, "L: Newer", UPDATE_LEFT, UPDATE_FOOT, 255, 200, 60);
	if (updateAt + 1 < UPDATE_COUNT) drawFontText(fb, 400, &smallFont, "R: Older", UPDATE_LEFT + UPDATE_ROOM - font_width(&smallFont, "R: Older"), UPDATE_FOOT, 255, 200, 60);
}

// The keys of the log while it is shown. Up and down scroll, and L and R go to a newer or an older one.
static void updateLogKeys(u32 down, u32 held, int padY) {
	if (!updateLogShown || quitOpen) return;
	int at = updateAt + (down & KEY_R ? 1 : down & KEY_L ? -1 : 0);
	if (at != updateAt && at >= 0 && at < UPDATE_COUNT) {
		updateAt = at;
		updateScroll = 0;
		updateMoved = true;
		return;
	}
	int to = updateScroll + (held & KEY_DUP || padY > 60 ? -UPDATE_STEP : held & KEY_DDOWN || padY < -60 ? UPDATE_STEP : 0), limit = updateLimit();
	if (to > limit) to = limit;
	if (to < 0) to = 0;
	if (to == updateScroll) return;
	updateScroll = to;
	updateMoved = true;
}

static void updateLogDraw(void) {
	u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
	updateBack(fb, 400);
	drawScaled(fb, 400, &titleBox, 8, 6, 384, 228);
	drawCentred(fb, 400, &overheadFont, "2009scape 3DS Client Update Log", 200, 22, 255, 200, 60);
	if (!updateKept) updateKept = malloc(UPDATE_KEPT_W * UPDATE_KEPT_H * 3);
	if (updateKept) updateCopy(fb, true, 0, UPDATE_KEPT_H);
	updateLogPage(fb);
	updateShow(GFX_TOP, fb, 400);
}

static void updateLogMove(void) {
	updateMoved = false;
	if (!updateKept) { // no memory for it: all of it again, which is slower
		titleArt();
		updateLogDraw();
		titleFree();
		return;
	}
	u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
	updateCopy(fb, false, 0, UPDATE_KEPT_H);
	updateLogPage(fb);
	updateShow(GFX_TOP, fb, 400);
}

// The welcome screen's own part, under the log: the login screen's stone, with Play where Log In was.
static char welcomeLines[3][128];
static bool welcomePressed = false;
static int welcomeDraws = 0; // for the self-test

// Fills in what there is to say, and returns whether it has changed.
static bool welcomeRead(void) {
	char lines[3][128] = {"", "", ""};
	const char* title = net_component_text(&net, 378 << 16 | 115);
	const char* last = net_component_text(&net, 378 << 16 | 116);
	plainText(title && title[0] ? title : "Welcome to 2009scape", lines[0], sizeof(lines[0]));
	// Without an earlier visit on record the server counts the days from 1970.
	int days = 0;
	bool known = last && last[0] && !(sscanf(last, "You last logged in %d days", &days) == 1 && days > WELCOME_DAYS_MOST);
	if (known && net.lastAddress) {
		u32 a = (u32)net.lastAddress;
		plainText(last, lines[1], sizeof(lines[1]));
		snprintf(lines[2], sizeof(lines[2]), "%lu.%lu.%lu.%lu", (unsigned long)(a >> 24), (unsigned long)(a >> 16 & 255), (unsigned long)(a >> 8 & 255), (unsigned long)(a & 255));
	} else snprintf(lines[1], sizeof(lines[1]), "Press Play to enter the game.");
	if (memcmp(lines, welcomeLines, sizeof(lines)) == 0) return false;
	memcpy(welcomeLines, lines, sizeof(lines));
	return true;
}

static void welcomeButton(u8* fb) {
	drawScaled(fb, 320, &titleButton, WELCOME_PLAY_X, WELCOME_PLAY_Y, WELCOME_PLAY_W, WELCOME_PLAY_H);
	drawCentred(fb, 320, &overheadFont, welcomePressed ? "Please wait..." : "Play", 160, WELCOME_PLAY_Y + WELCOME_PLAY_H / 2 - 7, 255, 255, 255);
}

// The rest of the screen is still in both buffers.
static void welcomeAnswer(void) {
	u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	titleSprite("titlebutton", &titleButton);
	welcomeButton(fb);
	sprite_free(&titleButton);
	updateShow(GFX_BOTTOM, fb, 320);
}

static void welcomeDraw(void) {
	u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	updateBack(fb, 320);
	drawScaled(fb, 320, &titleBox, 8, 6, 304, 172);
	drawScaled(fb, 320, &titleLogo, 60, 16, 200, 68);
	drawCentred(fb, 320, &overheadFont, welcomeLines[0], 160, 94, 255, 200, 60);
	int lines = drawFontLines(fb, 320, &overheadFont, 160, 118, 270, welcomeLines[1], 255, 255, 255);
	drawCentred(fb, 320, &overheadFont, welcomeLines[2], 160, 118 + lines * overheadFont.lineHeight + 2, 255, 255, 255);
	welcomeButton(fb);
	updateShow(GFX_BOTTOM, fb, 320);
	welcomeDraws++;
}

// Returns whether the log has the top screen, so that the game is not drawn. Play is always on the touch screen meanwhile.
static bool updateLogFrame(void) {
	static bool drawnPressed = false;
	bool shows = online && net.inLobby && !playAgain && fontsLoaded;
	if (shows && !updateLogShown) {
		long since = nowMs();
		updateLogSwapped = gameOnBottom;
		gameOnBottom = false;
		welcomePressed = false;
		updateAt = updateScroll = 0;
		updateMoved = false;
		waitForGpu();
		titleArt();
		updateLogDraw();
		welcomeRead();
		welcomeDraw();
		titleFree(); // the textures may need the room
		updateLogMs = nowMs() - since;
	} else if (shows && !quitOpen) {
		// Only when something is different, since all of it is drawn by the processor.
		if (welcomeRead() || quitCovered) {
			titleArt();
			welcomeDraw();
			titleFree();
		} else if (drawnPressed != welcomePressed) welcomeAnswer();
		if (updateMoved) updateLogMove();
	} else if (updateLogShown) {
		gameOnBottom = updateLogSwapped;
		panelDirty = true;
		free(updateKept);
		updateKept = NULL;
	}
	if (!quitOpen) {
		drawnPressed = welcomePressed;
		quitCovered = false;
	}
	updateLogShown = shows;
	if (shows) texturesStep(); // they go on being made ready
	return shows;
}
