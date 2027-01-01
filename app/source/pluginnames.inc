// ---- Player Names, after Craftify by bushtail ----
// The name of each of the nearest other players on a dark plate over the head. In a crowd only those with room for it.

#define NAMES_LOOKED 24 // the nearest, of whom some may be off the screen or behind another's name
#define NAMES_ROOM 4500 // of the overlay, at the most

static int namesShown;

// Where someone is talking, so that names keep off it: talk stays over whoever says it.
static struct { const NetNpc* who; int x, half, bottom, height; } talkAt[OVERHEAD_LIMIT];
static int talkCount;

static bool isTalking(const NetNpc* n, u32 now) {
	return n->overhead[0] && n->placed && (n->overheadNew || (s32)(n->overheadUntil - now) > 0);
}

static void talkFrom(NetNpc* n, u32 now, int width) {
	int x, y;
	if (talkCount >= OVERHEAD_LIMIT || !isTalking(n, now)) return;
	if ((n < net.npcs || n >= net.npcs + NET_MAX_NPCS) && !net_overhead_shown(&net, net.looks[n == &net.self ? NET_SELF_ID : n->index].name)) return;
	if (!projectHead(n, width, &x, &y)) return;
	int w = font_width(&overheadFont, n->overhead), lines = 1 + w / (width - 8);
	if (w > width - 8) w = width - 8;
	if (n->overheadEffect == 4) w = 100, lines = 1;
	talkAt[talkCount].who = n;
	talkAt[talkCount].x = x;
	talkAt[talkCount].half = w / 2;
	talkAt[talkCount].bottom = y;
	talkAt[talkCount++].height = lines * (overheadFont.lineHeight + 1) + smallFont.lineHeight + 3; // with their own name under it
}

// Where the plate ends: over the head, and over the health bar and what else is above it.
static const NetLook* nameLook(const NetNpc* n) {
	return &net.looks[n == &net.self ? NET_SELF_ID : n->index];
}

static bool nameWanted(const NetNpc* n) {
	if (!n->placed || !nameLook(n)->valid || !nameLook(n)->name[0]) return false;
	if (n == &net.self) return prefs[PREF_NAMES_SELF];
	int who = prefs[PREF_NAMES_WHO] ? playerDot(n, 0) : DOT_FRIEND;
	return who == DOT_FRIEND || (prefs[PREF_NAMES_WHO] == 2 && who == DOT_CLAN);
}

static int nameBottom(const NetNpc* n, u32 now, int y, int width) {
	const NetLook* l = nameLook(n);
	int height = headTop(n, NULL), ix, iy;
	if ((s32)(n->barUntil - now) > 0 && hitBars[0].count && projectAbove(n, (height + 10 + hitBars[0].height) / 128.0f, width, &ix, &iy) && iy - 5 < y) y = iy - 5;
	int icons = (l->skullIcon >= 0) + (l->prayerIcon >= 0);
	if (icons && projectAbove(n, (height + 15) / 128.0f, width, &ix, &iy) && iy - 6 - icons * 25 < y) y = iy - 6 - icons * 25;
	return y;
}

static void putPlayerNames(int width) {
	const NetNpc* near[NAMES_LOOKED];
	const int many = prefs[PREF_NAMES_MANY] == 1 ? 5 : prefs[PREF_NAMES_MANY] == 2 ? 3 : NAMES_MOST;
	int count = 0, begin = overlayVerts, room = overlayMost - groundOthers - 600;
	float far[NAMES_LOOKED];
	namesShown = nameVerts = 0;
	if (!prefs[PREF_NAMES] || !mapVisible()) return;
	if (room > NAMES_ROOM) room = NAMES_ROOM;
	for (int i = -1; i < net.playerCount; i++) {
		const NetNpc* n = i < 0 ? &net.self : &net.players[i];
		if (!nameWanted(n)) continue;
		float dx = n->viewX - net.self.viewX, dy = n->viewY - net.self.viewY, distance = dx * dx + dy * dy;
		int at = count < NAMES_LOOKED ? count++ : NAMES_LOOKED;
		if (at == NAMES_LOOKED && distance >= far[--at]) continue;
		for (; at > 0 && far[at - 1] > distance; at--) {
			far[at] = far[at - 1];
			near[at] = near[at - 1];
		}
		far[at] = distance;
		near[at] = n;
	}
	const u32 now = (u32)nowMs();
	const int high = smallFont.lineHeight + 1;
	talkCount = 0;
	talkFrom(&net.self, now, width);
	for (int i = 0; i < net.playerCount; i++) talkFrom(&net.players[i], now, width);
	for (int i = 0; i < net.npcCount; i++) talkFrom(&net.npcs[i], now, width);
	for (int turn = 0; turn < count * 2 && namesShown < many; turn++) { // those who talk come first
		const NetNpc* n = near[turn % count];
		if (isTalking(n, now) != (turn < count)) continue;
		const char* name = nameLook(n)->name;
		int x, y;
		if (!projectHead(n, width, &x, &y) || x < 0 || x >= width) continue;
		int w = font_width(&smallFont, name), bottom = nameBottom(n, now, y, width), from = bottom;
		if (overlayVerts - begin + smallTextVerts(name) + 6 > room) break;
		int left = x - w / 2;
		if (left + w > width - 4) left = width - 4 - w;
		if (left < 4) left = 4;
		for (int k = 0; k < speechCount; k++) { // over the name of one who is nearer
			int theirs = speechAt[k].bottom - speechAt[k].height;
			if (left - 2 >= speechAt[k].x + speechAt[k].half || left + w + 2 <= speechAt[k].x - speechAt[k].half || bottom <= theirs || bottom - high >= speechAt[k].bottom) continue;
			bottom = theirs - 1;
			k = -1;
		}
		bool over = false;
		for (int k = 0; k < talkCount && !over; k++)
			over = talkAt[k].who != n && left - 2 < talkAt[k].x + talkAt[k].half && left + w + 2 > talkAt[k].x - talkAt[k].half && bottom > talkAt[k].bottom - talkAt[k].height && bottom - high < talkAt[k].bottom;
		if (over) continue;
		if (bottom - high < 16 + barRoom() || cornerTaken(left + w + 2, bottom - high, width) || from - bottom > high * 3 / 2) continue; // under the line for what a press does, or no longer clear whose it is
		overlaySolid = 125;
		putBlock(left - 2, bottom - high, w + 4, high, 0, 0, 0, width);
		overlaySolid = 255;
		putText(&smallFont, name, left, bottom - high, 255, 255, 255, width);
		speechAt[speechCount].x = left + w / 2;
		speechAt[speechCount].half = w / 2 + 3;
		speechAt[speechCount].height = high;
		speechAt[speechCount++].bottom = bottom;
		namesShown++;
	}
	nameVerts = overlayVerts - begin;
}

// ---- Tile Highlight: what marked tiles say ----
// Behind all else that is put over the game, in the room that the rest left last time.
static void putTileTexts(int width) {
	static NetNpc spot; // only for where it is
	struct { int left, top, right; } taken[TILE_TEXTS_SHOWN];
	const int begin = overlayVerts;
	int room = overlayMost - groundOthers - groundVerts - nameVerts - 600;
	tileTextsShown = tileTextVerts = 0;
	if (!prefs[PREF_TILES] || !mapVisible()) return;
	if (room > TILE_TEXT_ROOM) room = TILE_TEXT_ROOM;
	for (int i = 0; i < tileNearCount && tileTextsShown < TILE_TEXTS_SHOWN; i++) {
		const TileMark* m = &tileMarks[tileNear[i].mark];
		int x, y;
		if (!m->text[0]) continue;
		spot.viewX = tileNear[i].x + 0.5f;
		spot.viewY = tileNear[i].y + 0.5f;
		if (!projectAbove(&spot, 0, width, &x, &y) || x < 0 || x >= width) continue;
		if (overlayVerts - begin + smallTextVerts(m->text) > room) break;
		const int w = font_width(&smallFont, m->text), left = x - w / 2, top = y - smallFont.lineHeight / 2;
		if (top < barRoom() || cornerTaken(left + w, top, width)) continue;
		bool over = false; // that of a nearer tile
		for (int k = 0; k < tileTextsShown && !over; k++) over = left < taken[k].right + 3 && left + w + 3 > taken[k].left && abs(top - taken[k].top) < smallFont.lineHeight;
		if (over) continue;
		taken[tileTextsShown].left = left;
		taken[tileTextsShown].right = left + w;
		taken[tileTextsShown].top = top;
		putText(&smallFont, m->text, left, top, 255, 255, 255, width);
		tileTextsShown++;
	}
	tileTextVerts = overlayVerts - begin;
}
