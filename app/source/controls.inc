// How the game is held and what every button does, opened from the Settings tab. It is only on this side. What can be
// changed comes first, and below it what is always the same, with what it is on a PC.

static const struct {
	const char* name;
	int pref;
	bool shows; // the setting is kept as what is taken away
} CONTROL_SWITCHES[] = {
	{"Swap button", PREF_NO_SWAP, true}, {"Health", PREF_NO_HEALTH, true}, {"Prayer", PREF_NO_PRAYER, true},
	{"Drag scrolling", PREF_DRAG_VIEW, false},
};
#define CONTROL_SHOWN_COUNT 3 // the first ones, which are about what is on the game
#define CONTROL_DRAG_VIEW 3
#define CONTROL_RESET 50 // what controlsLay calls it, and the first action
#define CONTROL_SPEED 40 // the first slider, and the others after it
#define CONTROL_BIND 100

// What stays as it is. keys is what to press: pictures in capitals, words between them, and actions by number after an @,
// for the button they have now. Without what it does it is a heading.
static const struct {
	const char *keys, *pc, *does;
} CONTROLS[] = {
	{"Always the same", NULL, NULL},
	{"TAP", "Click", "Walk, talk, use, or whatever comes first there"},
	{"HOLD", "Right click", "Choose Option: a list of all you can do there"},
	{"DRAG or CP with @0", "Click and drag", "Move an item in the inventory. The stylus also drags lists"},
	{"DRAG the game", "Arrow keys", "Turn and tilt the camera, with the game on the bottom screen and Drag scrolling on"},
	{"CP", "Move the mouse", "Moves the cursor on the top screen"},
	{"TAP compass", "Click the compass", "Face north. It is on the Map tab"},
	{"START", "Close the window", "Quit, after asking first"},
	{"Choose Option list", NULL, NULL},
	{"DUD or CP", "Move the mouse", "Point at a line"},
	{"@0 or @1", "Click", "Do what it says"},
	{"@4", "Move away", "Close the list"},
	{"World map", NULL, NULL},
	{"DRAG or CP", "Click and drag", "Move the map"},
	{"L R or DUD", "Mouse wheel", "Zoom out and in"},
	{"Books and long pages", NULL, NULL},
	{"DLR", "Click the arrows", "Turn the page"},
	{"DUD or DRAG", "Mouse wheel", "Scroll"},
	{"Tutorial hints", NULL, NULL},
	{"TAP hint tab", "Click", "Fold the hint at the foot of the game away, or bring it back"},
};
#define CONTROL_ROWS ((int)(sizeof(CONTROLS) / sizeof(CONTROLS[0])))
#define CONTROL_LINE_H 14
#define CONTROL_HEAD_H 24
#define CONTROL_KEY_W 134
#define CONTROL_KEY_H 20
#define CONTROL_SWITCH_H 26
#define CONTROL_SCHEME_H 28
#define CONTROL_STATE_W 46
#define CONTROL_BIND_W 60

static bool controlsOpen = false;

static void closeControls(void) {
	controlsOpen = bindSure = false;
	bindAsked = -1;
	panelDirty = true;
}

static void pressControlsOpen(void) {
	controlsOpen = panelDirty = true;
	bindSure = false;
	bindAsked = -1;
	bindSays[0] = 0;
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
	if (key[0] == 'D' && strlen(key + 1) <= 2 && strspn(key + 1, "UDLR") == strlen(key + 1)) { // the letters after it are the ways that count
		if (!fb) return 20;
		const u32 LIT = 0xFFC83C;
		keyShape(fb, width, x + 6, y, 8, 20, 2, EDGE);
		keyShape(fb, width, x, y + 6, 20, 8, 2, EDGE);
		keyShape(fb, width, x + 7, y + 1, 6, 18, 1, BODY);
		keyShape(fb, width, x + 1, y + 7, 18, 6, 1, BODY);
		for (int i = 0; i < 4; i++) { // an arrow on each of those
			if (strchr(key + 1, 'U')) fillRect(fb, width, x + 10 - i, y + 1 + i, i * 2, 1, LIT >> 16, LIT >> 8 & 255, LIT & 255);
			if (strchr(key + 1, 'D')) fillRect(fb, width, x + 10 - i, y + 18 - i, i * 2, 1, LIT >> 16, LIT >> 8 & 255, LIT & 255);
			if (strchr(key + 1, 'L')) fillRect(fb, width, x + 1 + i, y + 10 - i, 1, i * 2, LIT >> 16, LIT >> 8 & 255, LIT & 255);
			if (strchr(key + 1, 'R')) fillRect(fb, width, x + 18 - i, y + 10 - i, 1, i * 2, LIT >> 16, LIT >> 8 & 255, LIT & 255);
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
	if (key[0] == 'C' && (!key[1] || (!key[2] && strchr("UDLR", key[1])))) { // the C-stick, the small light knob, and which way
		int w = key[1] ? 29 : 17;
		if (!fb) return w;
		for (int i = 0; i < 5; i++) {
			if (key[1] == 'U') fillRect(fb, width, x + 24 - i, y + 8 + i, i * 2 + 1, 1, 255, 200, 60);
			if (key[1] == 'D') fillRect(fb, width, x + 24 - i, y + 12 - i, i * 2 + 1, 1, 255, 200, 60);
			if (key[1] == 'L') fillRect(fb, width, x + 21 + i, y + 10 - i, 1, i * 2 + 1, 255, 200, 60);
			if (key[1] == 'R') fillRect(fb, width, x + 26 - i, y + 10 - i, 1, i * 2 + 1, 255, 200, 60);
		}
		keyShape(fb, width, x, y + 2, 17, 17, 8.5f, EDGE);
		keyShape(fb, width, x + 1, y + 3, 15, 15, 7.5f, 0xDCDCE0);
		keyWord(fb, width, &overheadFont, "C", x, 17, y + 3, 0x303036);
		return w;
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
		if (key[0] == '@') snprintf(key, sizeof(key), "%s", BINDS[binds[atoi(key + 1)]].picture);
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

// ---- the sliders for the speed of the cursor and of the camera ----

static const struct {
	const char* name;
	int pref, usual, most; // usual is how it is at first, which is kept as 0
} SPEEDS[] = {
	{"Cursor speed", PREF_CURSOR, CURSOR_USUAL, 100},
	{"Camera rotation speed", PREF_CAMERA, CAMERA_SPEED_USUAL, CAMERA_SPEED_MOST},
};
#define SPEED_COUNT 2

#define SPEED_TEXT_W 38
#define SPEED_KNOB_W 12
#define SPEED_GRAB 3 // pixels to the side, after which it is the slider that is dragged and not the page

static bool speedHeld = false; // by the stylus, or by the cursor with A down
static u32 speedKey;
static int speedWhich = 0; // the slider that is held
static int speedAside = 0; // samples in a row that were to the side
static void prefsSave(void);

static void speedPlace(int width, int* x, int* w) {
	*x = 8 + SPEED_KNOB_W / 2;
	*w = width - SCROLL_W - 6 - SPEED_TEXT_W - SPEED_KNOB_W / 2 - *x;
}

static int speedNow(int which) {
	return prefs[SPEEDS[which].pref] ? prefs[SPEEDS[which].pref] : SPEEDS[which].usual;
}

static void drawSpeed(u8* fb, int width, int y, int which) {
	const int speed = speedNow(which), most = SPEEDS[which].most;
	int x, w;
	char text[8];
	speedPlace(width, &x, &w);
	const int at = x + w * speed / most;
	skinCell(fb, width, x, y + 7, w, 10, SKIN_DARK);
	fillRect(fb, width, x + 1, y + 9, at - x, 6, 140, 58, 40);
	fillRect(fb, width, x + w * SPEEDS[which].usual / most, y + 3, 1, 18, 255, 200, 60); // how it is at first
	skinButton(fb, width, at - SPEED_KNOB_W / 2, y, SPEED_KNOB_W, CONTROL_SWITCH_H - 2, SKIN_LIT);
	snprintf(text, sizeof(text), "%d%%", speed);
	drawText(fb, width, width - SCROLL_W - 8 - textWidth(text), y + 8, text, 255, 255, 255);
}

static void speedSet(int which, int px, int width) {
	int x, w;
	speedPlace(width, &x, &w);
	px = px < x ? x : px > x + w ? x + w : px;
	int speed = ((px - x) * SPEEDS[which].most / CURSOR_STEP + w / 2) / w * CURSOR_STEP;
	if (speed < CURSOR_LEAST) speed = CURSOR_LEAST;
	if (speed == speedNow(which)) return;
	prefs[SPEEDS[which].pref] = speed;
	panelDirty = true;
}

static void speedHold(int which, u32 key) {
	speedHeld = true;
	speedWhich = which;
	speedKey = key;
}

// Only saved once it is let go, not for every step.
static void speedFollow(u32 held, touchPosition touch) {
	const bool stylus = speedKey == KEY_TOUCH;
	if (!(held & speedKey) || pageKind != PAGE_CONTROLS || gameOnBottom == stylus) {
		speedHeld = false;
		prefsSave();
	} else if (!stylus) speedSet(speedWhich, (int)cursorX, 400);
	else if (touch.px || touch.py) speedSet(speedWhich, touch.px, 320); // an empty sample is noise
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

static void drawControlSwitch(u8* fb, int width, int y, int which) {
	const int right = width - SCROLL_W - 6;
	const bool on = controlOn(which);
	skinCell(fb, width, 8, y, right - 8, CONTROL_SWITCH_H - 2, SKIN_PLAIN);
	drawText(fb, width, 16, y + 8, CONTROL_SWITCHES[which].name, 255, 255, 255);
	skinButton(fb, width, right - CONTROL_STATE_W - 2, y + 2, CONTROL_STATE_W, CONTROL_SWITCH_H - 6, on ? SKIN_YES : SKIN_NO);
	drawText(fb, width, right - CONTROL_STATE_W - 2 + (CONTROL_STATE_W - textWidth(on ? "On" : "Off")) / 2, y + 8, on ? "On" : "Off", 255, 255, 255);
}

// Lays it out, and draws it if there is something to draw on. hitX and hitY are a press, for what can be changed: what
// it was on goes into hit, the schemes as -1 and -2, the switches from 1, the reset and the actions. Returns the height.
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
	for (int i = 0; i < SPEED_COUNT; i++) {
		if (CONTROL_SEEN) drawHeading(fb, width, 8, CONTROL_Y + 9, SPEEDS[i].name);
		at += CONTROL_HEAD_H;
		if (CONTROL_SEEN) drawSpeed(fb, width, CONTROL_Y, i);
		if (hit && hitX >= 8 && hitX < right && hitY >= CONTROL_Y && hitY < CONTROL_Y + CONTROL_SWITCH_H - 2) *hit = CONTROL_SPEED + i;
		at += CONTROL_SWITCH_H;
	}
	if (CONTROL_SEEN) drawHeading(fb, width, 8, CONTROL_Y + 9, "Camera");
	at += CONTROL_HEAD_H;
	if (CONTROL_SEEN) drawControlSwitch(fb, width, CONTROL_Y, CONTROL_DRAG_VIEW);
	if (hit && hitX >= 8 && hitX < right && hitY >= CONTROL_Y && hitY < CONTROL_Y + CONTROL_SWITCH_H - 2) *hit = 1 + CONTROL_DRAG_VIEW;
	at += CONTROL_SWITCH_H;
	at += controlsWords(CONTROL_SEEN ? fb : NULL, width, 8, CONTROL_Y, right - 8, "Drag the game with the stylus to turn and tilt the camera. Only when it is on the bottom screen.", 200, 184, 150);
	for (int i = 0; i < CONTROL_SHOWN_COUNT; i++) {
		if (i == 0) {
			if (CONTROL_SEEN) drawHeading(fb, width, 8, CONTROL_Y + 9, "Shown on the game");
			at += CONTROL_HEAD_H;
		}
		if (CONTROL_SEEN) drawControlSwitch(fb, width, CONTROL_Y, i);
		if (hit && hitX >= 8 && hitX < right && hitY >= CONTROL_Y && hitY < CONTROL_Y + CONTROL_SWITCH_H - 2) *hit = 1 + i;
		at += CONTROL_SWITCH_H;
	}
	if (CONTROL_SEEN) drawHeading(fb, width, 8, CONTROL_Y + 9, "Key Rebinding");
	at += CONTROL_HEAD_H;
	at += controlsWords(CONTROL_SEEN ? fb : NULL, width, 8, CONTROL_Y, right - 8, "Tap an action, then press the button you want. If it is taken, the two swap.", 200, 184, 150) + 4;
	for (int i = 0; i < BIND_COUNT; i++) {
		if (CONTROL_SEEN) {
			const bool asked = bindAsked == i;
			const char* picture = BINDS[binds[i]].picture;
			skinButton(fb, width, 8, CONTROL_Y, right - 8, CONTROL_SWITCH_H - 2, asked ? SKIN_LIT : SKIN_PLAIN);
			drawText(fb, width, 16, CONTROL_Y + 8, BINDS[i].name, 255, 255, 255);
			if (asked) drawText(fb, width, right - 10 - textWidth("Press a button"), CONTROL_Y + 8, "Press a button", 255, 200, 60);
			else keyDraw(fb, width, right - CONTROL_BIND_W + (CONTROL_BIND_W - 8 - keyDraw(NULL, width, 0, 0, picture)) / 2, CONTROL_Y + 2, picture);
		}
		if (hit && hitX >= 8 && hitX < right && hitY >= CONTROL_Y && hitY < CONTROL_Y + CONTROL_SWITCH_H - 2) *hit = CONTROL_BIND + i;
		at += CONTROL_SWITCH_H;
	}
	at += 4;
	if (CONTROL_SEEN) drawBoxButton(fb, width, 8, CONTROL_Y, right - 8, CONTROL_SCHEME_H, bindSure ? "Sure? Tap again to reset" : "Reset buttons to default", bindSure);
	if (hit && hitX >= 8 && hitX < right && hitY >= CONTROL_Y && hitY < CONTROL_Y + CONTROL_SCHEME_H) *hit = CONTROL_RESET;
	at += CONTROL_SCHEME_H + 2;
	for (int i = 0; i < CONTROL_ROWS; i++) {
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

// The stylus is down on the page. If that was on a slider, going to the side or holding still takes hold of it, while going
// up or down moves the page as anywhere else.
static bool speedGrab(int startX, int startY, touchPosition touch, bool longEnough) {
	if (pageKind != PAGE_CONTROLS) return false;
	int hit = 0, dx = abs(touch.px - startX), dy = abs(touch.py - startY);
	speedAside = dx >= SPEED_GRAB && dx > dy ? speedAside + 1 : 0;
	if (speedAside < 2 && !longEnough) return false; // one bad sample is not a drag
	controlsLay(NULL, 320, startX, startY, &hit);
	if (hit < CONTROL_SPEED || hit >= CONTROL_SPEED + SPEED_COUNT) return false;
	speedAside = 0;
	bindSure = false;
	bindAsked = -1;
	bindSays[0] = 0;
	speedHold(hit - CONTROL_SPEED, KEY_TOUCH);
	speedSet(speedWhich, touch.px, 320);
	return panelDirty = true;
}

static void pressControlsCell(int x, int y, int width) {
	int hit = 0;
	controlsLay(NULL, width, x, y, &hit);
	const bool sure = bindSure;
	if (bindSure) panelDirty = true;
	bindSure = false;
	if (!hit) return;
	bindSays[0] = 0;
	panelDirty = true;
	if (hit >= CONTROL_SPEED && hit < CONTROL_SPEED + SPEED_COUNT) {
		speedSet(hit - CONTROL_SPEED, x, width);
		if (width == 400) speedHold(hit - CONTROL_SPEED, KEY_A); // the cursor presses at once, and the stylus as it lifts
		else prefsSave();
		return;
	}
	if (hit >= CONTROL_BIND) {
		bindAsked = hit - CONTROL_BIND;
		return;
	}
	if (hit == CONTROL_RESET) {
		bindSure = !sure;
		if (!sure) return;
		bindsReset();
		bindsSave();
		snprintf(bindSays, sizeof(bindSays), "All buttons are as they were at first.");
		return;
	}
	if (hit < 0) prefs[PREF_LEFTPAW] = hit == -1;
	else prefs[CONTROL_SWITCHES[hit - 1].pref] = !prefs[CONTROL_SWITCHES[hit - 1].pref];
	scrollList(&pageScroll, pageScroll, PAGE_BOTTOM - PAGE_TOP, controlsTotal(width));
	panelDirty = true;
	prefsSave();
}

static void drawControls(u8* fb, int width) {
	char asks[96];
	const char* says = bindSays[0] ? bindSays : "Drag the list or use the D-pad to see the rest.";
	if (bindAsked >= 0 && !bindSays[0]) {
		snprintf(asks, sizeof(asks), "Press the button for %s, or tap to cancel.", BINDS[bindAsked].name);
		says = asks;
	}
	controlsLay(fb, width, 0, 0, NULL);
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	drawFitted(fb, width, &overheadFont, "Controls", 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
	drawFitted(fb, width, &smallFont, says, 6, PAGE_BUTTON_Y + 1, width - 12, 200, 184, 150);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, controlsTotal(width));
}

static int pluginsTotal(int width);

// Whether the D-pad belongs to this page or that of the plugins now.
static bool controlsScroll(int step) {
	if ((pageKind != PAGE_CONTROLS && pageKind != PAGE_PLUGINS) || !mapVisible() || dialogActive()) return false;
	if (step) {
		int width = screenWidth(panelScreen());
		scrollList(&pageScroll, pageScroll + step, PAGE_BOTTOM - PAGE_TOP, pageKind == PAGE_CONTROLS ? controlsTotal(width) : pluginsTotal(width));
		panelDirty = true;
	}
	return true;
}
