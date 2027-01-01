// The Tick Metronome plugin: a box that changes colour or a number that counts, and a tick or a tock, at every tick of the
// game. It is not from the PC client. RuneLite's Metronome and the Visual Metronome from its Plugin Hub gave the idea.
// A tick is when the server's update comes in, which it sends every 0.6 seconds, and not a clock of our own. So it is
// never ahead of the game or behind it.

#define METRO_LEAST 2
#define METRO_MOST 24
#define METRO_USUAL 4
#define METRO_BOX 18
#define METRO_PLATE_W 26
#define METRO_PLATE_H 20
#define METRO_AROUND 5 // a press so far beside it still counts
#define METRO_MOVES 6  // pixels before a press is a drag
#define METRO_CLICK (SOUND_RATE / 20)

enum { METRO_ONE, METRO_OTHER, METRO_NUMBER, METRO_LAST };

static struct {
	long count;          // ticks since it began, or -1 before the first
	bool held, game, cursor, moved, bottom, waits;
	int grabX, grabY;    // where on it the press was
	int startX, startY;
	int nextX, nextY;    // the last place of the stylus, which waits for another one
	long ticks, tocks;   // heard, for the self-test
} metro = {.count = -1};

static int metroColour(int which) {
	static const u8 USUAL[4] = {2, 7, 8, 0}; // red and green, and white with yellow
	int chosen = prefs[PREF_METRO_COLOUR + which];
	return chosen > 0 && chosen <= OUTLINE_COLOURS ? chosen - 1 : USUAL[which];
}

static int metroSteps(int pref) {
	return prefs[pref] >= METRO_LEAST && prefs[pref] <= METRO_MOST ? prefs[pref] : METRO_USUAL;
}

// One up or down, and round from either end to the other.
static void metroStep(int pref, int by) {
	int next = metroSteps(pref) + by;
	prefs[pref] = next < METRO_LEAST ? METRO_MOST : next > METRO_MOST ? METRO_LEAST : next;
}

static int metroNumber(void) {
	return metro.count < 0 ? 1 : (int)(metro.count % metroSteps(PREF_METRO_COUNT)) + 1;
}

static bool metroShows(bool game);

// ---- what is heard ----

// Two short knocks that die away at once, one high and one low. They are made here, so that nothing has to be read for them.
static const PcmSound* metroSound(bool tock) {
	static int8_t samples[2][METRO_CLICK];
	static PcmSound sounds[2];
	PcmSound* s = &sounds[tock];
	if (s->samples) return s;
	const float pitch = (tock ? 850.0f : 1900.0f) * 2 * (float)M_PI / SOUND_RATE, fades = SOUND_RATE * (tock ? 0.011f : 0.007f);
	for (int i = 0; i < METRO_CLICK; i++) {
		float end = (METRO_CLICK - 1 - i) / (METRO_CLICK * 0.25f), loud = expf(-i / fades) * (end < 1 ? end : 1) * (i < 8 ? i / 8.0f : 1);
		samples[tock][i] = (int8_t)(loud * (90 * sinf(i * pitch) + 30 * sinf(i * pitch * 2.7f)));
	}
	s->length = METRO_CLICK;
	s->rate = SOUND_RATE;
	s->samples = samples[tock];
	return s;
}

// It has a volume of its own, so that it can be heard with the sounds of the game turned off.
static void metroClick(bool tock) {
	static const u8 VOLUMES[3] = {110, 220, 45};
	if (tock) metro.tocks++;
	else metro.ticks++;
	if (!audioReady) return;
	for (int i = 0; i < AUDIO_VOICES; i++) {
		Voice* v = &voices[i];
		if (v->state != VOICE_FREE) continue;
		__dmb();
		v->sound = metroSound(tock);
		v->effect = -1; // none of those that are kept
		v->volume = VOLUMES[prefs[PREF_METRO_VOLUME] < 3 ? prefs[PREF_METRO_VOLUME] : 0];
		v->loops = 0;
		v->owner = OWNER_NONE;
		__dmb();
		v->state = VOICE_START;
		return;
	}
}

// Once a frame.
static void metroUpdate(void) {
	static long seen = 0;
	long came = net.playerUpdates - seen;
	seen = net.playerUpdates;
	if (came < 0) { // it is another session
		metro.count = -1;
		came = seen;
	}
	if (came <= 0) return;
	// After a hitch there may be more than one. They make one sound, which is a tock if any of them is.
	const int beat = metroSteps(PREF_METRO_BEAT);
	bool tock = false;
	for (long i = 0; i < came; i++) if (++metro.count % beat == beat - 1) tock = true;
	if (!prefs[PREF_METRO]) return;
	if (prefs[PREF_METRO_SOUND]) metroClick(tock);
	if (metroShows(false)) panelDirty = true;
}

// ---- what is seen ----

// Whether it is on the screen with the game, or on the other one.
static bool metroShows(bool game) {
	const int where = prefs[PREF_METRO_WHERE];
	return prefs[PREF_METRO] && !prefs[PREF_METRO_NO_VISUAL] && mapVisible() && fontsLoaded && (where == 2 || where == !game);
}

static void metroPlace(bool game, int width, int* x, int* y, int* w, int* h) {
	const int* at = &prefs[PREF_METRO_X + (game ? 0 : 2)]; // each is one more, and 0 is where it is at first
	*w = prefs[PREF_METRO_STYLE] ? METRO_PLATE_W : METRO_BOX;
	*h = prefs[PREF_METRO_STYLE] ? METRO_PLATE_H : METRO_BOX;
	*x = at[0] ? at[0] - 1 : 4;
	*y = at[1] ? at[1] - 1 : game ? 22 + barRoom() : CONTENT_BOTTOM - *h - 4;
	if (*x > width - *w) *x = width - *w; // the other screen is narrower
	if (*y > SCREEN_H - *h) *y = SCREEN_H - *h;
}

// On the panel if there is a picture to draw in, and else on the game.
static void metroBlock(u8* fb, int width, int x, int y, int w, int h, u32 rgb) {
	if (fb) fillRect(fb, width, x, y, w, h, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb);
	else putBlock(x, y, w, h, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
}

static void metroDraw(u8* fb, int width) {
	int x, y, w, h;
	if (!metroShows(!fb)) return;
	metroPlace(!fb, width, &x, &y, &w, &h);
	if (!prefs[PREF_METRO_STYLE]) {
		metroBlock(fb, width, x, y, w, h, 0x000000);
		metroBlock(fb, width, x + 2, y + 2, w - 4, h - 4, OUTLINE_RGB[metroColour(metro.count & 1 ? METRO_OTHER : METRO_ONE)]);
		return;
	}
	const int number = metroNumber(), colour = metroColour(number == metroSteps(PREF_METRO_COUNT) ? METRO_LAST : METRO_NUMBER);
	const u32 rgb = OUTLINE_RGB[colour];
	char text[4];
	snprintf(text, sizeof(text), "%d", number);
	const int tx = x + (w - font_width(&overheadFont, text) + 1) / 2, ty = y + (h - overheadFont.lineHeight) / 2;
	overlaySolid = 190;
	metroBlock(fb, width, x, y, w, h, colour == OUTLINE_COLOURS - 1 ? 0xC8B896 : 0x1E1912); // black needs something light behind it
	overlaySolid = 255;
	if (colour == OUTLINE_COLOURS - 1 && fb) drawPlainFont(fb, width, &overheadFont, text, tx, ty, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb);
	else if (fb) drawFontText(fb, width, &overheadFont, text, tx, ty, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb);
	else if (colour == OUTLINE_COLOURS - 1) putGlyphs(&overheadFont, text, tx, ty, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
	else putText(&overheadFont, text, tx, ty, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
}

// ---- moving it ----

static bool metroAt(bool game, int px, int py) {
	int x, y, w, h;
	if (prefs[PREF_METRO_FIXED] || !metroShows(game)) return false;
	metroPlace(game, screenWidth(game ? gameScreen() : panelScreen()), &x, &y, &w, &h);
	return px >= x - METRO_AROUND && py >= y - METRO_AROUND && px < x + w + METRO_AROUND && py < y + h + METRO_AROUND;
}

// With the stylus, or with A down and the cursor.
static bool metroBegin(bool game, int px, int py, bool cursor) {
	int x, y, w, h;
	if (metro.held || !metroAt(game, px, py)) return false;
	metroPlace(game, screenWidth(game ? gameScreen() : panelScreen()), &x, &y, &w, &h);
	metro.held = true;
	metro.game = game;
	metro.cursor = cursor;
	metro.bottom = gameOnBottom;
	metro.moved = metro.waits = false;
	metro.grabX = px - x;
	metro.grabY = py - y;
	metro.startX = px;
	metro.startY = py;
	return true;
}

static void metroMove(int px, int py) {
	int x, y, w, h, dx = px - metro.startX, dy = py - metro.startY, width = screenWidth(metro.game ? gameScreen() : panelScreen());
	if (!metro.moved && dx * dx + dy * dy < METRO_MOVES * METRO_MOVES) return;
	metro.moved = true;
	metroPlace(metro.game, width, &x, &y, &w, &h);
	x = px - metro.grabX;
	y = py - metro.grabY;
	int* at = &prefs[PREF_METRO_X + (metro.game ? 0 : 2)];
	at[0] = (x < 0 ? 0 : x > width - w ? width - w : x) + 1;
	at[1] = (y < 0 ? 0 : y > SCREEN_H - h ? SCREEN_H - h : y) + 1;
	if (!metro.game) panelDirty = true;
}

// Returns whether it is being held. A press that did not move it makes this tick the first of the count.
static bool metroFollow(u32 held, touchPosition touch) {
	if (!metro.held) return false;
	if (!(held & (metro.cursor ? KEY_A : KEY_TOUCH)) || metro.bottom != gameOnBottom) {
		metro.held = false;
		if (metro.moved) prefsSave();
		else metro.count = 0;
		panelDirty = true;
	} else if (metro.cursor) metroMove((int)cursorX, (int)cursorY);
	else if (touch.px || touch.py) {
		// One step late, as the last place is often wrong when the stylus lifts.
		if (metro.waits) metroMove(metro.nextX, metro.nextY);
		metro.waits = true;
		metro.nextX = touch.px;
		metro.nextY = touch.py;
	}
	return true;
}
