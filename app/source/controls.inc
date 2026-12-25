// How the game is held and what every button does, opened from the Settings tab. It is only on this side. What can be
// changed comes first, and below it each control with what it is on a PC.

enum { CONTROL_ZOOM_LR = 1, CONTROL_TABS_LR };

static const struct {
	const char* name;
	int pref;
	bool shows; // the setting is kept as what is taken away
} CONTROL_SWITCHES[] = {
	{"Swap button", PREF_NO_SWAP, true}, {"Health", PREF_NO_HEALTH, true}, {"Prayer", PREF_NO_PRAYER, true}, {"L/R Tab Switching", PREF_LR_TABS, false},
};
#define CONTROL_SWITCH_COUNT 4
#define CONTROL_ON_GAME 3 // so many of them are about what is on the game

// keys is what to press: pictures in capitals, and words between them. Without what it does it is a heading.
static const struct {
	const char *keys, *pc, *does;
	int when; // only with L and R set that way
} CONTROLS[] = {
	{"Clicking", NULL, NULL, 0},
	{"TAP or A or ZR", "Click", "Walk, talk, use, or whatever comes first there", 0},
	{"HOLD or Y or ZL", "Right click", "Choose Option: a list of all you can do there", 0},
	{"DRAG or CP with A", "Click and drag", "Move an item in the inventory. The stylus also drags lists", 0},
	{"CP", "Move the mouse", "Moves the cursor on the top screen", 0},
	{"B", "Click elsewhere", "Stop using an item or casting a spell, or close a list", 0},
	{"Camera", NULL, NULL, 0},
	{"DLR", "Left and right arrow keys", "Turn the camera", 0},
	{"DUD", "Mouse wheel", "Zoom in and out", 0},
	{"L R", "Mouse wheel", "Zoom out and in", CONTROL_ZOOM_LR},
	{"C", "Arrow keys", "Turn and tilt the camera", 0},
	{"TAP compass", "Click the compass", "Face north. It is on the Map tab", 0},
	{"Screens and tabs", NULL, NULL, 0},
	{"SELECT", NULL, "Swap the game and the menus between the screens, as the Swap buttons do", 0},
	{"L R", "Click a tab", "Go to the tab before or after this one", CONTROL_TABS_LR},
	{"START", "Close the window", "Quit, after asking first", 0},
	{"Choose Option list", NULL, NULL, 0},
	{"DUD or CP", "Move the mouse", "Point at a line", 0},
	{"A or ZR", "Click", "Do what it says", 0},
	{"B", "Move away", "Close the list", 0},
	{"World map", NULL, NULL, 0},
	{"DRAG or CP", "Click and drag", "Move the map", 0},
	{"L R or DUD", "Mouse wheel", "Zoom out and in", 0},
	{"Books and long pages", NULL, NULL, 0},
	{"DLR", "Click the arrows", "Turn the page", 0},
	{"DUD or DRAG", "Mouse wheel", "Scroll", 0},
	{"Tutorial hints", NULL, NULL, 0},
	{"TAP hint tab", "Click", "Fold the hint at the foot of the game away, or bring it back", 0},
};
#define CONTROL_ROWS ((int)(sizeof(CONTROLS) / sizeof(CONTROLS[0])))
#define CONTROL_LINE_H 14
#define CONTROL_HEAD_H 24
#define CONTROL_KEY_W 134
#define CONTROL_KEY_H 20
#define CONTROL_SWITCH_H 26
#define CONTROL_SCHEME_H 28
#define CONTROL_STATE_W 46

static bool controlsOpen = false;

static void closeControls(void) {
	controlsOpen = false;
	panelDirty = true;
}

static void pressControlsOpen(void) {
	controlsOpen = panelDirty = true;
}

// ---- pictures of the buttons ----

// A box with round corners and soft edges, or a disc if they are as round as it is wide.
static void keyShape(u8* fb, int width, int x, int y, int w, int h, float round, u32 rgb) {
	float cx = x + w * 0.5f, cy = y + h * 0.5f;
	for (int px = x; px < x + w; px++) for (int py = y; py < y + h; py++) {
		if (px < 0 || py < PAGE_TOP - 1 || px >= width || py >= SCREEN_H) continue;
		float dx = fabsf(px + 0.5f - cx) - (w * 0.5f - round), dy = fabsf(py + 0.5f - cy) - (h * 0.5f - round);
		float far = dx > 0 && dy > 0 ? sqrtf(dx * dx + dy * dy) : dx > dy ? dx : dy;
		float cover = round - far + 0.5f;
		if (cover <= 0) continue;
		int part = cover >= 1 ? 256 : (int)(cover * 256);
		u8* p = fb + (px * SCREEN_H + (SCREEN_H - 1 - py)) * 3;
		for (int k = 0; k < 3; k++) p[k] = (u8)(((rgb >> (8 * k) & 255) * part + p[k] * (256 - part)) >> 8);
	}
}

static void keyWord(u8* fb, int width, const GameFont* f, const char* text, int x, int w, int top, u32 rgb) {
	drawPlainFont(fb, width, f, text, x + (w - font_width(f, text) + 1) / 2, top, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb);
}

static bool keyIs(const char* key, const char* name) {
	return strcmp(key, name) == 0;
}

// Draws one from the left, and returns how wide it is. Each has the shape and the colours it has on the console. y is the
// top of the line, which is CONTROL_KEY_H high. Without fb it only measures.
static int keyDraw(u8* fb, int width, int x, int y, const char* key) {
	static const struct { char name; u32 rgb; } FACES[4] = {{'A', 0xFF5A50}, {'B', 0xFFD23C}, {'X', 0x64A8FF}, {'Y', 0x5AD75A}};
	const u32 EDGE = 0x14110C, BODY = 0x4A4A50, SHINE = 0x7A7A82, LETTER = 0xFFFFFF;
	for (int i = 0; i < 4; i++) if (key[0] == FACES[i].name && !key[1]) {
		if (!fb) return 19;
		keyShape(fb, width, x, y, 19, 19, 9.5f, EDGE);
		keyShape(fb, width, x + 1, y + 1, 17, 17, 8.5f, SHINE);
		keyShape(fb, width, x + 2, y + 2, 15, 16, 7.5f, 0x2C2C31);
		keyWord(fb, width, &overheadFont, key, x, 19, y + 2, FACES[i].rgb);
		return 19;
	}
	if (keyIs(key, "L") || keyIs(key, "R") || keyIs(key, "ZL") || keyIs(key, "ZR")) {
		int w = key[1] ? 24 : 28;
		if (!fb) return w;
		keyShape(fb, width, x, y + 2, w, 16, 5, EDGE);
		keyShape(fb, width, x + 1, y + 3, w - 2, 14, 4, 0xB4B4BA);
		keyShape(fb, width, x + 1, y + 5, w - 2, 12, 4, 0x8C8C94);
		keyWord(fb, width, &overheadFont, key, x, w, y + 2, 0x101014);
		return w;
	}
	if (keyIs(key, "SELECT") || keyIs(key, "START")) {
		int w = font_width(&smallFont, key) + 14;
		if (!fb) return w;
		keyShape(fb, width, x, y + 3, w, 15, 7.5f, EDGE);
		keyShape(fb, width, x + 1, y + 4, w - 2, 13, 6.5f, SHINE);
		keyShape(fb, width, x + 1, y + 5, w - 2, 12, 6, BODY);
		keyWord(fb, width, &smallFont, key, x, w, y + 4, LETTER);
		return w;
	}
	if (keyIs(key, "DUD") || keyIs(key, "DLR")) {
		if (!fb) return 20;
		const u32 LIT = 0xFFC83C;
		bool up = key[1] == 'U';
		keyShape(fb, width, x + 6, y, 8, 20, 2, EDGE);
		keyShape(fb, width, x, y + 6, 20, 8, 2, EDGE);
		keyShape(fb, width, x + 7, y + 1, 6, 18, 1, BODY);
		keyShape(fb, width, x + 1, y + 7, 18, 6, 1, BODY);
		for (int i = 0; i < 4; i++) { // an arrow on each of the two that count
			if (up) {
				fillRect(fb, width, x + 10 - i, y + 1 + i, i * 2, 1, LIT >> 16, LIT >> 8 & 255, LIT & 255);
				fillRect(fb, width, x + 10 - i, y + 18 - i, i * 2, 1, LIT >> 16, LIT >> 8 & 255, LIT & 255);
			} else {
				fillRect(fb, width, x + 1 + i, y + 10 - i, 1, i * 2, LIT >> 16, LIT >> 8 & 255, LIT & 255);
				fillRect(fb, width, x + 18 - i, y + 10 - i, 1, i * 2, LIT >> 16, LIT >> 8 & 255, LIT & 255);
			}
		}
		return 20;
	}
	if (keyIs(key, "CP")) { // the Circle Pad, with its hollow middle
		if (!fb) return 20;
		keyShape(fb, width, x, y, 20, 20, 10, EDGE);
		keyShape(fb, width, x + 2, y + 2, 16, 16, 8, 0xA8A8B0);
		keyShape(fb, width, x + 4, y + 4, 12, 12, 6, 0x74747C);
		keyShape(fb, width, x + 5, y + 5, 10, 10, 5, 0x8E8E96);
		return 20;
	}
	if (keyIs(key, "C")) { // the C-stick, the small light knob
		if (!fb) return 17;
		keyShape(fb, width, x, y + 2, 17, 17, 8.5f, EDGE);
		keyShape(fb, width, x + 1, y + 3, 15, 15, 7.5f, 0xDCDCE0);
		keyWord(fb, width, &overheadFont, "C", x, 17, y + 3, 0x303036);
		return 17;
	}
	if (keyIs(key, "TAP") || keyIs(key, "HOLD") || keyIs(key, "DRAG")) { // the touch screen, with what the stylus does on it
		if (!fb) return 36;
		const char* word = key[0] == 'T' ? "Tap" : key[0] == 'H' ? "Hold" : "Drag";
		keyShape(fb, width, x, y, 36, 20, 3, EDGE);
		keyShape(fb, width, x + 1, y + 1, 34, 18, 2, BODY);
		keyShape(fb, width, x + 3, y + 3, 30, 14, 1, 0xA9DCF5);
		keyWord(fb, width, &smallFont, word, x, 36, y + 4, 0x0E2A44);
		return 36;
	}
	int w = font_width(&smallFont, key);
	if (fb) drawFontText(fb, width, &smallFont, key, x, y + 4, 200, 184, 150);
	return w;
}

// All of a line's, on as many lines as they take. Returns the height.
static int keysLay(u8* fb, int width, int x, int y, int room, const char* keys) {
	int at = 0, line = 0;
	while (*keys) {
		char key[16];
		size_t n = strcspn(keys, " ");
		snprintf(key, sizeof(key), "%.*s", (int)n, keys);
		keys += n;
		while (*keys == ' ') keys++;
		int w = keyDraw(NULL, width, 0, 0, key);
		if (at && at + w > room) {
			at = 0;
			line++;
		}
		if (fb) keyDraw(fb, width, x + at, y + line * (CONTROL_KEY_H + 2), key);
		at += w + 4;
	}
	return line * (CONTROL_KEY_H + 2) + CONTROL_KEY_H;
}

// ---- the page ----

static bool controlOn(int which) {
	return (prefs[CONTROL_SWITCHES[which].pref] != 0) != CONTROL_SWITCHES[which].shows;
}

static int controlsWords(u8* fb, int width, int x, int y, int room, const char* text, u8 r, u8 g, u8 b) {
	int high = 0;
	while (*text) {
		char line[96];
		int n = textFits(text, (int)strlen(text), room, (int)sizeof(line) - 1);
		snprintf(line, sizeof(line), "%.*s", n, text);
		if (fb) drawText(fb, width, x, y + high + 3, line, r, g, b);
		high += CONTROL_LINE_H;
		text += n;
		while (*text == ' ') text++;
	}
	return high;
}

// Lays it out, and draws it if there is something to draw on. hitX and hitY are a press, for what can be changed: what
// it was on goes into hit, the schemes as -1 and -2 and the switches from 1. Returns the height.
static int controlsLay(u8* fb, int width, int hitX, int hitY, int* hit) {
	int at = 0, right = width - SCROLL_W - 6, half = (right - 12) / 2;
#define CONTROL_Y (PAGE_TOP + at - pageScroll)
#define CONTROL_SEEN (fb && CONTROL_Y > PAGE_TOP - 90 && CONTROL_Y < PAGE_BOTTOM)
	if (CONTROL_SEEN) drawHeading(fb, width, 8, CONTROL_Y + 9, "UI scheme");
	at += CONTROL_HEAD_H;
	for (int i = 0; i < 2; i++) {
		int x = 8 + i * (half + 4);
		if (CONTROL_SEEN) drawBoxButton(fb, width, x, CONTROL_Y, half, CONTROL_SCHEME_H, i ? "Rightpaw" : "Leftpaw", (prefs[PREF_LEFTPAW] != 0) == !i);
		if (hit && hitX >= x && hitX < x + half && hitY >= CONTROL_Y && hitY < CONTROL_Y + CONTROL_SCHEME_H) *hit = -1 - i;
	}
	at += CONTROL_SCHEME_H + 2;
	at += controlsWords(CONTROL_SEEN ? fb : NULL, width, 8, CONTROL_Y, right - 8, prefs[PREF_LEFTPAW] ? "Swap is on the left and Chat on the right." : "Swap is on the right and Chat on the left.", 200, 184, 150);
	for (int i = 0; i < CONTROL_SWITCH_COUNT; i++) {
		if (i == 0 || i == CONTROL_ON_GAME) {
			if (CONTROL_SEEN) drawHeading(fb, width, 8, CONTROL_Y + 9, i ? "Buttons" : "Shown on the game");
			at += CONTROL_HEAD_H;
		}
		if (CONTROL_SEEN) {
			bool on = controlOn(i);
			skinCell(fb, width, 8, CONTROL_Y, right - 8, CONTROL_SWITCH_H - 2, SKIN_PLAIN);
			drawText(fb, width, 16, CONTROL_Y + 8, CONTROL_SWITCHES[i].name, 255, 255, 255);
			skinButton(fb, width, right - CONTROL_STATE_W - 2, CONTROL_Y + 2, CONTROL_STATE_W, CONTROL_SWITCH_H - 6, on ? SKIN_YES : SKIN_NO);
			drawText(fb, width, right - CONTROL_STATE_W - 2 + (CONTROL_STATE_W - textWidth(on ? "On" : "Off")) / 2, CONTROL_Y + 8, on ? "On" : "Off", 255, 255, 255);
		}
		if (hit && hitX >= 8 && hitX < right && hitY >= CONTROL_Y && hitY < CONTROL_Y + CONTROL_SWITCH_H - 2) *hit = 1 + i;
		at += CONTROL_SWITCH_H;
	}
	at += controlsWords(CONTROL_SEEN ? fb : NULL, width, 8, CONTROL_Y, right - 8, prefs[PREF_LR_TABS] ? "L and R go through the tabs. Zoom with the D-pad." : "L and R zoom the camera.", 200, 184, 150);
	for (int i = 0; i < CONTROL_ROWS; i++) {
		if (CONTROLS[i].when && (CONTROLS[i].when == CONTROL_TABS_LR) != (prefs[PREF_LR_TABS] != 0)) continue;
		u8* on = CONTROL_SEEN ? fb : NULL;
		if (!CONTROLS[i].does) {
			if (on) drawHeading(on, width, 8, CONTROL_Y + 11, CONTROLS[i].keys);
			at += CONTROL_HEAD_H + 2;
			continue;
		}
		int x = 8 + CONTROL_KEY_W, room = right - x;
		int keys = keysLay(on, width, 8, CONTROL_Y, CONTROL_KEY_W - 6, CONTROLS[i].keys), words = 0;
		if (CONTROLS[i].pc) {
			char pc[48];
			snprintf(pc, sizeof(pc), "= %s", CONTROLS[i].pc);
			words = controlsWords(on, width, x, CONTROL_Y, room, pc, 255, 200, 60);
		}
		words += controlsWords(on, width, x, CONTROL_Y + words, room, CONTROLS[i].does, 255, 255, 255);
		at += (keys > words ? keys : words) + 7;
	}
#undef CONTROL_Y
#undef CONTROL_SEEN
	return at + 4;
}

static int controlsTotal(int width) {
	return controlsLay(NULL, width, 0, 0, NULL);
}

static void prefsSave(void);

static void pressControlsCell(int x, int y, int width) {
	int hit = 0;
	controlsLay(NULL, width, x, y, &hit);
	if (!hit) return;
	if (hit < 0) prefs[PREF_LEFTPAW] = hit == -1;
	else prefs[CONTROL_SWITCHES[hit - 1].pref] = !prefs[CONTROL_SWITCHES[hit - 1].pref];
	scrollList(&pageScroll, pageScroll, PAGE_BOTTOM - PAGE_TOP, controlsTotal(width));
	panelDirty = true;
	prefsSave();
}

static void drawControls(u8* fb, int width) {
	controlsLay(fb, width, 0, 0, NULL);
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	drawFitted(fb, width, &overheadFont, "Controls", 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
	drawFitted(fb, width, &smallFont, "Drag the list or use the D-pad to see the rest.", 6, PAGE_BUTTON_Y + 1, width - 12, 200, 184, 150);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, controlsTotal(width));
}

// Whether the D-pad belongs to this page now.
static bool controlsScroll(int step) {
	if (pageKind != PAGE_CONTROLS || !mapVisible() || dialogActive()) return false;
	if (step) {
		scrollList(&pageScroll, pageScroll + step, PAGE_BOTTOM - PAGE_TOP, controlsTotal(screenWidth(panelScreen())));
		panelDirty = true;
	}
	return true;
}
