// The yellow arrows that point out someone or somewhere, over the game and on the small map.

#define HINT_FLASH_MS 200 // ten of the client's ticks on, ten off
#define HINT_REACH 150.0f // tiles
#define HINT_KINDS 2

static RunSprite hintHeads[HINT_KINDS];
static Sprite hintMarks[HINT_KINDS], hintEdges[HINT_KINDS];
static bool hintsLoaded = false;
static int hintsOnScreen = 0, hintsOnMap = 0; // for the self-test

static bool hintLit(void) {
	return nowMs() / HINT_FLASH_MS % 2 == 0;
}

static void loadHints(void) {
	if (hintsLoaded || js5_load_index(&world.cache, 8) != 0) return;
	hintsLoaded = true;
	int heads = js5_find_group(&world.cache.index[8], "hint_headicons"), marks = js5_find_group(&world.cache.index[8], "hint_mapmarkers"), edges = js5_find_group(&world.cache.index[8], "hint_mapedge");
	for (int i = 0; i < HINT_KINDS; i++) {
		makeRuns(heads, i, &hintHeads[i]);
		if (marks >= 0) sprite_load_frame(&world.cache, marks, i, &hintMarks[i]);
		if (edges >= 0) sprite_load_frame(&world.cache, edges, i, &hintEdges[i]);
	}
}

static const NetNpc* hintTarget(const NetHint* h) {
	if (h->type == NET_HINT_NPC) {
		for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].index == h->target) return &net.npcs[i];
	} else if (h->type == NET_HINT_PLAYER) {
		if (h->target == net.selfId) return &net.self;
		for (int i = 0; i < net.playerCount; i++) if (net.players[i].index == h->target) return &net.players[i];
	}
	return NULL;
}

// Over the game. Those over players stay lit, above whatever other signs they have.
static void putHints(int width) {
	hintsOnScreen = 0;
	for (int i = 0; i < NET_HINTS; i++) {
		const NetHint* h = &net.hints[i];
		if (h->type == NET_HINT_NONE || h->arrow >= HINT_KINDS) continue;
		loadHints();
		int x, y, up = 28;
		if (h->type == NET_HINT_TILE) {
			if (!hintLit()) continue;
			NetNpc at = {0};
			at.viewX = h->x - (net.zoneX - 6) * 8 + h->offX / 128.0f;
			at.viewY = h->y - (net.zoneY - 6) * 8 + h->offY / 128.0f;
			if (!projectAbove(&at, h->height / 128.0f, width, &x, &y)) continue;
		} else {
			const NetNpc* n = hintTarget(h);
			if (!n || !n->placed) continue;
			if (h->type == NET_HINT_NPC && (!hintLit() || !npcHere(n->type) || !npcShown(n->type))) continue;
			if (h->type == NET_HINT_PLAYER) {
				const NetLook* look = &net.looks[n == &net.self ? NET_SELF_ID : n->index];
				up = 30 + (look->skullIcon >= 0 && look->skullIcon < HEAD_ICONS ? 25 : 0) + (look->prayerIcon >= 0 && look->prayerIcon < HEAD_ICONS ? 25 : 0);
			}
			if (!projectAbove(n, ((n->hasModel ? npcModelTop(n->modelKey) : 200) + 15) / 128.0f, width, &x, &y)) continue;
		}
		putSpriteRuns(&hintHeads[h->arrow], x - 12, y - up, 255, width);
		hintsOnScreen++;
	}
}

// Turned about its middle, and only inside the round map.
static void mapSprite(u8* fb, int width, const Sprite* s, int middleX, int middleY, float turn) {
	if (!s->pixels) return;
	float c = cosf(turn), n = sinf(turn);
	int reach = (s->width > s->height ? s->width : s->height) * 3 / 4 + 1;
	for (int y = -reach; y <= reach; y++) {
		for (int x = -reach; x <= reach; x++) {
			int px = middleX + x, py = middleY + y;
			if (px * px + py * py > MAP_RADIUS * MAP_RADIUS) continue;
			int sx = (int)floorf(x * c + y * n + s->width / 2.0f) - s->xOffset, sy = (int)floorf(y * c - x * n + s->height / 2.0f) - s->yOffset;
			if (sx < 0 || sy < 0 || sx >= s->innerWidth || sy >= s->innerHeight) continue;
			u32 p = s->pixels[sy * s->innerWidth + sx];
			if (p >> 24 >= 128) putPixel(fb, width, MAP_CENTRE_X + px, MAP_CENTRE_Y + py, (u8)(p >> 16), (u8)(p >> 8), (u8)p);
		}
	}
}

// MiniMap.renderHintMarker: on its place, or at the edge pointing towards it.
static void drawMapHints(u8* fb, int width) {
	hintsOnMap = 0;
	for (int i = 0; i < NET_HINTS; i++) {
		const NetHint* h = &net.hints[i];
		if (h->type == NET_HINT_NONE || h->arrow >= HINT_KINDS || !hintLit()) continue;
		loadHints();
		float east, north;
		if (h->type == NET_HINT_TILE) {
			east = h->x + 0.5f - (net.zoneX - 6) * 8 - playerViewX;
			north = h->y + 0.5f - (net.zoneY - 6) * 8 + playerViewZ;
		} else {
			const NetNpc* n = hintTarget(h);
			if (!n || !n->placed) continue;
			east = n->viewX - playerViewX;
			north = n->viewY + playerViewZ;
		}
		int px, py;
		if (east * east + north * north > HINT_REACH * HINT_REACH) continue;
		tilesToMapPoint(east, north, &px, &py);
		hintsOnMap++;
		if (px * px + py * py <= MAP_RADIUS * MAP_RADIUS) {
			mapSprite(fb, width, &hintMarks[h->arrow], px, py, 0);
			continue;
		}
		float turn = atan2f((float)px, (float)-py);
		mapSprite(fb, width, &hintEdges[h->arrow], (int)(sinf(turn) * (MAP_RADIUS - 10)), (int)(-cosf(turn) * (MAP_RADIUS - 10)), turn);
	}
}

// The map shows the arrows flashing, and goes dark, without anything else asking for it to be drawn again.
static void updateHints(void) {
	static int seen = -1;
	int now = net.minimapState * 4;
	for (int i = 0; i < NET_HINTS; i++) if (net.hints[i].type != NET_HINT_NONE) now |= hintLit() ? 3 : 2;
	if (now == seen) return;
	seen = now;
	if (panelTab == TAB_MAP) panelDirty = true;
}
