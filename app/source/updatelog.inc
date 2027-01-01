// The welcome screen: what is new in this client on the top screen, and Play on the touch screen. There is nothing to see of the
// game yet at that point, because the server only sends the player's looks once it has begun.

#define UPDATE_LINES 9 // the most that an entry has

typedef struct {
	const char* title;
	const char* lines[UPDATE_LINES]; // a paragraph each, with some room between them
	const char* link;
} UpdateEntry;

// The newest comes first, and is what the log opens on. Each has a page of its own.
static const UpdateEntry UPDATES[] = {
	{"1.6-beta: Five new plugins and a 3D banner.",
		{"There are five new plugins on the Plugins page of the Settings tab. They are all off until you turn them on.",
		 "New: NPC Highlight. It draws an outline around NPCs, enemies and other players. Each has its own switch and colour, and you can choose how thick the outline is.",
		 "New: Tile Highlight. It draws a square around your tile, the tile you are walking to, and those of NPCs, enemies and players. You can also mark tiles from their list of actions, and give them a colour and a short text.",
		 "New: Skills Progress Bars. Each skill on the Stats tab gets a bar that fills up as you get closer to the next level.",
		 "New: Tick Metronome. It shows every game tick as a flashing box or a number that counts, which you can drag anywhere. It can also play a tick and a tock.",
		 "New: Door Kicker. Your character kicks the doors you open. Only you see it.",
		 "New: an animated 3D banner on the HOME Menu, with a new jingle. Only the .cia version has it."},
		NULL},
	{"1.5-beta: Skill XP, action text and touch controls.",
		{"New: rest the cursor on a skill, or hold the stylus on it, to see its XP, the next level and the XP to go. It does not open the guide or interrupt your action. Skill guides now open when you lift the stylus.",
		 "New: action text. With the game on the bottom screen, it shows what a press would do to the item, spell or button under the cursor on the top screen. You can turn it off on the Graphics page.",
		 "New: drag any scroll bar on the touch screen with the stylus.",
		 "New: a camera rotation speed slider on the Controls page, for the buttons and the C-stick.",
		 "The camera now turns, tilts and zooms at the same speed at any frame rate. It was very slow with a low FPS limit.",
		 "The room creation, workbench and Barbarian Assault reward windows are now lists made for the touch screen. Pictures in the first two were misplaced.",
		 "Fixed: on some consoles, the in-game keyboard locked its symbol tabs, so commands such as ::confirmrules could not be typed.",
		 "Fixed: items dragged quickly with the stylus could land in the wrong slot or not move at all.",
		 "Fixed: with Lamps on, the frame rate dropped sharply on the upper floors of buildings, such as Lumbridge Castle. Lamps were lighting every floor; they now light only their own, as in the original client."},
		NULL},
	{"1.4-beta: Controls, tooltips and map memory fixes.",
		{"New: Drag scrolling on the Controls page. With the game on the bottom screen, drag the stylus to turn and tilt the camera. It is off by default.",
		 "New: hold the stylus on a prayer or a Combat tab button, or rest the cursor on it, to see what it does. Combat tab buttons now act when you lift the stylus.",
		 "New: a cursor speed slider on the Controls page. The cursor now moves at the same speed at any frame rate.",
		 "New: an FPS limit on the Graphics page, from 10 to 60. It is off by default.",
		 "The Cancel button (B by default) now closes the open window, such as the bank or a shop. In a trade or duel, it declines.",
		 "Fixed: maps could fail to build when memory was fragmented or full, which left the top screen empty, such as at the Grand Exchange. Map building now reserves its large buffers at startup and uses up to 8 MB less memory. Failed maps are retried.",
		 "Fixed: opening the Magic tab caused a lag spike, and long actions such as mining could lose their animation after one.",
		 "Fixed: with Rightpaw, L and R reached the Chat tab out of order."},
		NULL},
	{"1.3.2-beta: Bug fixes.",
		{"Fixed: animations could stop when free memory was too fragmented to load them. Failed memory allocations for animations, models and maps are now detected and handled.",
		 "Fixed: missing floor tiles, such as on the Lumbridge bridge. This is a server issue: it places empty objects that replace the ground decoration. The fix is specific to this client, which now ignores them.",
		 "Fixed: talking to the Combat Instructor through the fence locked players in the rat pen on Tutorial Island. This is a server issue. The fix is specific to this client, which now asks you to leave the pen first. It cannot free players who are already locked in."},
		NULL},
	{"1.3.1-beta: Bug fixes and map loading performance.",
		{"Reduced frame drops during map loading. Scenery updates and memory cleanup are now spread over several frames.",
		 "Fixed: map regions loaded too late when running, which left unloaded terrain in view. They now preload in the direction you move.",
		 "Fixed: scenery changes, such as opened doors and cut trees, were lost when the map was rebuilt.",
		 "Fixed: depth flickering (z-fighting) on ground effects and symbols, such as the home teleport circle.",
		 "Fixed: dialogue head models were scaled wrong and clipped, and the symbol in Sergeant Damien's drill did not render.",
		 "The default view distance is now 25 tiles, up from 20. A distance you have already set is kept."},
		NULL},
	{"1.3-beta: Smoother performance and app feedback.",
		{"The game runs smoother. In Lumbridge, a New 3DS XL gets up to 40% more frames per second.",
		 "New: App Feedback on the Settings tab. Report an issue or request a feature from inside the app, without a GitHub account.",
		 "New: a Status Bar plugin with Wi-Fi strength, the time and your battery. Turn it on from the Plugins page.",
		 "New: the app keeps a short log on the SD card, which helps to find the cause of crashes. It never has your name, password or chat.",
		 "Fixed: items on the ground disappeared as you walked towards them."},
		NULL},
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

// Above the newest entry, in small letters. It scrolls with the rest.
#define UPDATE_THANKS "Many of these features and fixes came from App Feedback on the Settings tab, thanks to users like you!"

static int updateEntry(u8* fb, const UpdateEntry* e, int y) {
	if (updateAt == 0) y = updateText(fb, &smallFont, UPDATE_THANKS, y, 255, 236, 190) + 6;
	y = updateText(fb, &overheadFont, e->title, y, 255, 255, 0) + 5;
	for (int i = 0; i < UPDATE_LINES && e->lines[i]; i++) y = updateText(fb, &overheadFont, e->lines[i], y, 255, 255, 255) + 7;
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
