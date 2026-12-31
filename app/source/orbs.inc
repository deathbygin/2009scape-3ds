// The player's hitpoints and prayer points, which are always in sight in the top right corner of the game, as the orbs
// by the original's map are. Low hitpoints make the heart flash, with a heartbeat for the first half minute.

#define ORB_HEART_SPRITE 1197
#define ORB_PRAYER_SPRITE 1198
#define ORB_HITPOINTS_SCREEN 748 // the server says with these whether each is there
#define ORB_PRAYER_SCREEN 749
#define ORB_W 48
#define ORB_H 20
#define ORB_GAP 2
#define ORB_LOW 25           // percent
#define ORB_BEAT_TICKS 32    // of the client, between beats
#define ORB_BEATS_FOR 1500
#define ORB_BEAT_SOUND 5644
#define TAB_FLASH_SOUND 5009
#define TAB_FLASH_TICKS 40

static RunSprite orbSprites[2];
static long orbLowSince = -1, orbTick = 0;
static int orbBeats = 0, orbsDrawn = 0, orbY[2]; // for the self-test
static int orbsEnd = 3; // the first free height below them

static int orbPercent(int skill) {
	int most = baseLevel(skill);
	return most > 0 ? net.skillLevel[skill] * 100 / most : 0;
}

static u32 orbColour(int percent) {
	return percent > 75 ? 0x00FF00 : percent > 50 ? 0xFFFF00 : percent > ORB_LOW ? 0xFF981F : 0xFF0000;
}

static bool orbHitpointsLow(void) {
	return net_interface_is_open(&net, ORB_HITPOINTS_SCREEN) && orbPercent(3) <= ORB_LOW;
}

static void queueSound(int id, int loops, int delay, int x, int y, int radius);

// Once a frame. The sounds come at one tick of each round, however long the frame was.
static void updateOrbs(void) {
	long now = (long)((u32)nowMs() / 20), before = orbTick;
	orbTick = now;
	if (!mapVisible() || now - before > 50 || now < before) return;
	bool low = orbHitpointsLow();
	if (!low) orbLowSince = -1;
	int wanted = cs2_get_varbit(TAB_FLASH_VARBIT) - 1;
	for (long t = before + 1; t <= now; t++) {
		if (low && t % ORB_BEAT_TICKS == 1) {
			if (orbLowSince < 0) orbLowSince = t;
			if (t - orbLowSince < ORB_BEATS_FOR) {
				queueSound(ORB_BEAT_SOUND, 1, 0, 0, 0, -1);
				orbBeats++;
			}
		}
		if (wanted >= 0 && wanted < TAB_COUNT && tabFlashing(wanted) && t % TAB_FLASH_TICKS == 21) queueSound(TAB_FLASH_SOUND, 1, 0, 0, 0, -1);
	}
}

// The first height at which one is clear of what the server has put there.
static int orbPlace(int left, int top) {
	for (int i = 0; overlayPicture && i < overlayPartCount; i++) {
		const OverlayPart* p = &overlayParts[i];
		if (p->w > 300 || p->x + p->w <= left || p->y >= top + ORB_H || p->y + p->h <= top || p->y + p->h > SCREEN_H - 60) continue;
		top = p->y + p->h + ORB_GAP;
		i = -1;
	}
	return top;
}

// Where text along the top has to end.
static int orbsLeft(int width) {
	return width - 4 - (orbsDrawn ? ORB_W : 0);
}

static void putOrbs(int width) {
	static const int SCREENS[2] = {ORB_HITPOINTS_SCREEN, ORB_PRAYER_SCREEN}, SKILLS[2] = {3, 5}, PICTURES[2] = {ORB_HEART_SPRITE, ORB_PRAYER_SPRITE};
	int left = width - ORB_W - 3, top = 3 + barRoom();
	orbsDrawn = 0;
	for (int i = 0; i < 2; i++) {
		if (!net_interface_is_open(&net, SCREENS[i]) || prefs[i ? PREF_NO_PRAYER : PREF_NO_HEALTH]) continue;
		if (!orbSprites[i].runs) makeRuns(PICTURES[i], 0, &orbSprites[i]);
		int percent = orbPercent(SKILLS[i]), full = percent < 0 ? 0 : percent > 100 ? 100 : percent;
		u32 rgb = orbColour(percent);
		char text[12];
		top = orbY[i] = orbPlace(left, top);
		overlaySolid = 150;
		putBlock(left + 1, top, ORB_W - 2, ORB_H, 30, 25, 18, width);
		putBlock(left, top + 1, 1, ORB_H - 2, 30, 25, 18, width);
		putBlock(left + ORB_W - 1, top + 1, 1, ORB_H - 2, 30, 25, 18, width);
		overlaySolid = 255;
		putBlock(left + 2, top + ORB_H - 3, ORB_W - 4, 2, 60, 50, 38, width);
		putBlock(left + 2, top + ORB_H - 3, (ORB_W - 4) * full / 100, 2, i ? 70 : 215, i ? 190 : 45, i ? 210 : 35, width);
		int part = (int)((u32)nowMs() / 20 % ORB_BEAT_TICKS / 8);
		if (i == 0 && orbHitpointsLow()) overlaySolid = part == 0 ? 255 : part == 2 ? 0 : 170;
		if (overlaySolid) putSpriteRuns(&orbSprites[i], left + 2, top - 1, 127, width);
		overlaySolid = 255;
		snprintf(text, sizeof(text), "%d", net.skillLevel[SKILLS[i]]);
		putText(&smallFont, text, left + 23, top + 4, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
		top += ORB_H + ORB_GAP;
		orbsDrawn++;
	}
	orbsEnd = top;
}

// Above whatever the server or a hint has in that corner.
static void putSwapButton(int width) {
	swapSpot.shown = swapWanted();
	if (!swapSpot.shown) return;
	int left = prefs[PREF_LEFTPAW] ? 3 : width - GAME_SWAP_W - 3, bottom = SCREEN_H - 3;
	if (hintTab.shown && hintTab.open && hintTab.boxX < left + GAME_SWAP_W + 2 && hintTab.boxX + hintTab.boxW > left - 2) bottom = hintTab.boxY - 3;
	for (int i = 0; overlayPicture && i < overlayPartCount; i++) {
		const OverlayPart* p = &overlayParts[i];
		if (p->w > 300 || p->h > 90 || p->x >= left + GAME_SWAP_W || p->x + p->w <= left || p->y >= bottom || p->y + p->h <= bottom - GAME_SWAP_H || p->y - 3 < SCREEN_H / 2) continue;
		bottom = p->y - 3;
		i = -1;
	}
	int top = bottom - GAME_SWAP_H, x = left + 9, y = top + 5;
	bool over = !gameOnBottom && swapAt((int)cursorX, (int)cursorY);
	swapSpot.x = left;
	swapSpot.y = top;
	overlaySolid = over ? 190 : 90;
	putBlock(left + 1, top, GAME_SWAP_W - 2, GAME_SWAP_H, 30, 25, 18, width);
	putBlock(left, top + 1, 1, GAME_SWAP_H - 2, 30, 25, 18, width);
	putBlock(left + GAME_SWAP_W - 1, top + 1, 1, GAME_SWAP_H - 2, 30, 25, 18, width);
	overlaySolid = over ? 255 : 150;
	// One arrow up and one down.
	for (int i = 0; i < 4; i++) {
		putBlock(x - i, y + i, 2 * i + 1, 1, 255, 235, 190, width);
		putBlock(x + 11 - i, y + 11 - i, 2 * i + 1, 1, 255, 235, 190, width);
	}
	putBlock(x - 1, y + 4, 3, 8, 255, 235, 190, width);
	putBlock(x + 10, y, 3, 8, 255, 235, 190, width);
	overlaySolid = 255;
}
