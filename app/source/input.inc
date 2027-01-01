// All input enters here, from the real main loop and from the self-test alike.
// One press produces at most one action. Holding never repeats anything.

#define LONG_PRESS_MS 450
#define BAG_HOLD_MS 800   // longer than in the game view, so picking up an item never opens a menu by mistake
#define BAG_DRAG_PIXELS 8 // the stylus must move this far to count as a drag, so a shaky hold stays a hold
#define MENU_ROWS 96   // every option is kept, as on PC
#define MAX_PEOPLE 24  // the most listed of one kind, when many share a tile
#define MENU_VISIBLE 8 // what fits on the screen at once
enum { MENU_HIT_OUTSIDE = -3, MENU_HIT_NOTHING, MENU_HIT_MORE }; // otherwise a choice
#define MAX_HITS 6

// In screens.inc.
static bool bookOpen(void);
static bool paperMoves(void);
static bool pageTurns(void);
static void paperMove(int down);
static bool controlsScroll(int step);
static void pressControlsOpen(void);
static void pressPluginsOpen(void);
static void feedbackOpen(void);
static void screenTurn(int way);
static void closeWindow(void);
#define PAPER_STEP 3 // pixels for each frame the button is down

// The stored level that a floor is on at a tile. On bridges, and floors built like them, it is the one above.
static int levelUnderfoot(int plane, int x, int y) {
	plane &= 3;
	return plane < 3 && scene.terrain.flags[1][x][y] & 2 ? plane + 1 : plane;
}

// SceneGraph.getTileHeight, but upwards and in tiles.
static float groundHeight(int plane, float x, float y) {
	x += mapShiftX;
	y += mapShiftY;
	int tx = (int)x, ty = (int)y;
	if (x < 0 || y < 0 || tx >= 104 || ty >= 104) return 0;
	float fx = x - tx, fy = y - ty;
	const int32_t (*h)[105] = sceneHeights[levelUnderfoot(plane, tx, ty)];
	float a = h[tx][ty] * (1 - fx) + h[tx + 1][ty] * fx;
	float b = h[tx][ty + 1] * (1 - fx) + h[tx + 1][ty + 1] * fx;
	return -(a * (1 - fy) + b * fy) / 128.0f;
}

// How far a rug or a thin walkway lifts whoever stands there, in tiles.
static float footingAt(int plane, float x, float y) {
	int tx = (int)floorf(x + mapShiftX), ty = (int)floorf(y + mapShiftY);
	if (tx < 0 || ty < 0 || tx >= 104 || ty >= 104) return 0;
	return scene.terrain.footing[levelUnderfoot(plane, tx, ty)][tx][ty] / 128.0f;
}

// Where feet are.
static float standHeight(int plane, float x, float y) {
	return groundHeight(plane, x, y) + footingAt(plane, x, y);
}

// Where a dropped item lies: on the furniture, if there is any, as in SceneGraph.setObjStack.
static float itemHeight(int plane, float x, float y) {
	int tx = (int)floorf(x + mapShiftX), ty = (int)floorf(y + mapShiftY);
	float shelf = tx < 0 || ty < 0 || tx >= 104 || ty >= 104 ? 0 : scene.terrain.shelf[levelUnderfoot(plane, tx, ty)][tx][ty] / 64.0f;
	return groundHeight(plane, x, y) + fmaxf(shelf, footingAt(plane, x, y));
}

typedef struct {
	float eyeX, eyeY, eyeZ;
	float fX, fY, fZ, rX, rZ, uX, uY, uZ;
	float tanH, tanV;
} CameraBasis;

static CameraBasis cameraBasis(int width) {
	CameraBasis c;
	const View from = viewNow();
	float cosP = cosf(from.pitch);
	c.eyeX = from.eyeX;
	c.eyeY = from.eyeY;
	c.eyeZ = from.eyeZ;
	c.fX = -sinf(from.yaw) * cosP;
	c.fY = -sinf(from.pitch);
	c.fZ = -cosf(from.yaw) * cosP;
	float length = sqrtf(c.fX * c.fX + c.fZ * c.fZ);
	c.rX = -c.fZ / length;
	c.rZ = c.fX / length;
	c.uX = -c.rZ * c.fY;
	c.uY = c.rZ * c.fX - c.rX * c.fZ;
	c.uZ = c.rX * c.fY;
	c.tanV = from.tanV;
	c.tanH = c.tanV * width / (float)SCREEN_H;
	return c;
}

static void viewRay(const CameraBasis* c, int sx, int sy, int width, float* dx, float* dy, float* dz) {
	float ndcX = 2.0f * sx / width - 1.0f, ndcY = 1.0f - 2.0f * sy / SCREEN_H;
	*dx = c->fX + c->rX * ndcX * c->tanH + c->uX * ndcY * c->tanV;
	*dy = c->fY + c->uY * ndcY * c->tanV;
	*dz = c->fZ + c->rZ * ndcX * c->tanH + c->uZ * ndcY * c->tanV;
	float length = sqrtf(*dx * *dx + *dy * *dy + *dz * *dz);
	*dx /= length;
	*dy /= length;
	*dz /= length;
}

// Finds the local tile under a screen position by stepping along the view ray until it meets the ground.
// Everything a menu asks for is under the same point, so while one is made the answer is kept.
static struct { bool on, known, hit; int x, y; float distance; } pickOnce;

static bool pickTileFresh(int sx, int sy, int width, int plane, int* outX, int* outY, float* distance);

static bool pickTileAt(int sx, int sy, int width, int plane, int* outX, int* outY, float* distance) {
	if (!pickOnce.on) return pickTileFresh(sx, sy, width, plane, outX, outY, distance);
	if (!pickOnce.known) {
		pickOnce.hit = pickTileFresh(sx, sy, width, plane, &pickOnce.x, &pickOnce.y, &pickOnce.distance);
		pickOnce.known = true;
	}
	if (!pickOnce.hit) return false;
	*outX = pickOnce.x;
	*outY = pickOnce.y;
	if (distance) *distance = pickOnce.distance;
	return true;
}

static bool pickTileFresh(int sx, int sy, int width, int plane, int* outX, int* outY, float* distance) {
	CameraBasis c = cameraBasis(width);
	float dx, dy, dz;
	viewRay(&c, sx, sy, width, &dx, &dy, &dz);
	for (float t = 0.5f; t < 80.0f; t += 0.05f) {
		float x = c.eyeX + dx * t, y = c.eyeY + dy * t, north = -(c.eyeZ + dz * t);
		if (x < 0 || north < 0 || x >= 103 || north >= 103) continue;
		if (y <= groundHeight(plane, x, north)) {
			*outX = (int)x;
			*outY = (int)north;
			if (distance) *distance = t;
			return true;
		}
	}
	return false;
}

static bool pickTile(int sx, int sy, int width, int plane, int* outX, int* outY) {
	return pickTileAt(sx, sy, width, plane, outX, outY, NULL);
}

static bool rayHitsBox(const float* origin, const float* direction, const PickObject* p, float* distance) {
	float lo[3] = {p->minX / 128.0f, -p->maxY / 128.0f, -p->maxZ / 128.0f};
	float hi[3] = {p->maxX / 128.0f, -p->minY / 128.0f, -p->minZ / 128.0f};
	float near = 0.0f, far = 1000.0f;
	for (int i = 0; i < 3; i++) {
		if (fabsf(direction[i]) < 0.00001f) {
			if (origin[i] < lo[i] || origin[i] > hi[i]) return false;
			continue;
		}
		float a = (lo[i] - origin[i]) / direction[i], b = (hi[i] - origin[i]) / direction[i];
		if (a > b) {
			float t = a;
			a = b;
			b = t;
		}
		if (a > near) near = a;
		if (b < far) far = b;
		if (near > far) return false;
	}
	*distance = near;
	return true;
}

// Keeps the nearest MAX_HITS results in order.
static void addHit(int* hits, float* distances, int* count, int index, float d) {
	int at = *count < MAX_HITS ? *count : MAX_HITS - 1;
	if (*count == MAX_HITS && d >= distances[at]) return;
	while (at > 0 && distances[at - 1] > d) {
		distances[at] = distances[at - 1];
		hits[at] = hits[at - 1];
		at--;
	}
	distances[at] = d;
	hits[at] = index;
	if (*count < MAX_HITS) (*count)++;
}

static bool entityHit(const float* origin, const float* direction, float ground, const NetNpc* n, int size, int top, float* hit) {
	int half = size * 64, x = (int)(n->viewX * 128.0f), y = (int)(n->viewY * 128.0f);
	int feet = (int)(-standHeight(net.plane, n->viewX, n->viewY) * 128.0f);
	PickObject box;
	box.minX = (int16_t)(x - half);
	box.maxX = (int16_t)(x + half);
	box.minZ = (int16_t)(y - half);
	box.maxZ = (int16_t)(y + half);
	box.minY = (int16_t)(feet - top);
	box.maxY = (int16_t)feet;
	if (!rayHitsBox(origin, direction, &box, hit) || *hit > ground + 0.5f) return false;
	if (n->crowded) *hit += 0.05f; // whoever is drawn on the tile comes first
	return true;
}

// Finds the other players under a screen position, nearest first. Results are positions in net.players.
static int pickPlayersAt(int sx, int sy, int width, int* hits) {
	CameraBasis c = cameraBasis(width);
	float origin[3] = {c.eyeX, c.eyeY, c.eyeZ}, direction[3], distances[MAX_HITS];
	viewRay(&c, sx, sy, width, &direction[0], &direction[1], &direction[2]);
	float ground = 1000.0f, hit;
	int tileX, tileY, count = 0;
	pickTileAt(sx, sy, width, net.plane, &tileX, &tileY, &ground);
	for (int i = 0; i < net.playerCount; i++) {
		const NetNpc* n = &net.players[i];
		const NetLook* l = &net.looks[n->index];
		if (!n->placed || !l->valid) continue;
		if (entityHit(origin, direction, ground, n, l->size, n->hasModel ? npcModelTop(n->modelKey) : 200, &hit)) addHit(hits, distances, &count, i, hit);
	}
	return count;
}

// Finds the NPCs under a screen position, nearest first. Results are positions in net.npcs.
static int pickNpcsAt(int sx, int sy, int width, int* hits) {
	CameraBasis c = cameraBasis(width);
	float origin[3] = {c.eyeX, c.eyeY, c.eyeZ}, direction[3], distances[MAX_HITS];
	viewRay(&c, sx, sy, width, &direction[0], &direction[1], &direction[2]);
	float ground = 1000.0f;
	int tileX, tileY, count = 0;
	pickTileAt(sx, sy, width, net.plane, &tileX, &tileY, &ground);
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		const NpcDef* d = npcShown(n->type);
		if (!d || !d->interactive || !n->placed) continue;
		float hit;
		if (entityHit(origin, direction, ground, n, d->size, npcModelTop((u64)d->id), &hit)) addHit(hits, distances, &count, i, hit);
	}
	return count;
}

// Finds the objects under a screen position, nearest first.
static int pickObjectsAt(int sx, int sy, int width, int* hits) {
	CameraBasis c = cameraBasis(width);
	float origin[3] = {c.eyeX, c.eyeY, c.eyeZ}, direction[3], distances[MAX_HITS];
	viewRay(&c, sx, sy, width, &direction[0], &direction[1], &direction[2]);
	float ground = 1000.0f;
	int tileX, tileY, count = 0;
	pickTileAt(sx, sy, width, net.plane, &tileX, &tileY, &ground);
	// Most of them are nowhere near the line to the ground, which is quickly told.
	float reach = ground + 0.6f, endX = (origin[0] + direction[0] * reach) * 128.0f, endZ = -(origin[2] + direction[2] * reach) * 128.0f, fromX = origin[0] * 128.0f, fromZ = -origin[2] * 128.0f;
	int west = (int)fmaxf(fminf(fromX, endX) - 1.0f, -32768.0f), east = (int)fminf(fmaxf(fromX, endX) + 1.0f, 32767.0f);
	int south = (int)fmaxf(fminf(fromZ, endZ) - 1.0f, -32768.0f), north = (int)fminf(fmaxf(fromZ, endZ) + 1.0f, 32767.0f);
	for (int i = 0; i < pickCount; i++) {
		float d;
		if (pickList[i].maxX < west || pickList[i].minX > east || pickList[i].maxZ < south || pickList[i].minZ > north) continue;
		if (pickList[i].hidden || pickList[i].plane != net.plane || !rayHitsBox(origin, direction, &pickList[i], &d) || d > ground + 0.5f) continue;
		addHit(hits, distances, &count, i, d);
	}
	return count;
}

static bool welcomePressed;
static void updateLogKeys(u32 down, u32 held, int padY); // in updatelog.inc

static void swapScreens(void) {
	gameOnBottom = !gameOnBottom;
	panelDirty = true;
}

static void pressReportOpen(void);
static void pressChatFilter(int which);

static void pressTab(int tab);

// The original sends its path to whatever is about to be used, and marks the end of it on the map. There is no path, and
// so nothing is sent, when the player is already beside it.
static void approach(int localX, int localY) {
	if (abs(localX - net.localX) + abs(localY - net.localY) <= 1) return;
	walkFlagBeside = true;
	net_approach(&net, (net.zoneX - 6) * 8 + localX, (net.zoneY - 6) * 8 + localY);
	walkFlagX = localX;
	walkFlagY = localY;
	panelDirty = true;
}

static void approachObject(int index) {
	approach(pickList[index].tileX, pickList[index].tileY);
}

static void approachNpc(int index) {
	for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].index == index) approach(net.npcs[i].x, net.npcs[i].y);
}

static void approachPlayer(int index) {
	for (int i = 0; i < net.playerCount; i++) if (net.players[i].index == index) approach(net.players[i].x, net.players[i].y);
}

static void kickForget(void); // in doorkick.inc

static void walkTo(int localX, int localY) {
	kickForget();
	walkFlagBeside = false;
	net_walk(&net, (net.zoneX - 6) * 8 + localX, (net.zoneY - 6) * 8 + localY, runMode);
	actionsSent++;
	walkFlagX = localX;
	walkFlagY = localY;
	panelDirty = true;
}

// ---- action menu ----

enum { ENTRY_PERSON, ENTRY_PAGE, ENTRY_SCREEN, ENTRY_CAST_NPC, ENTRY_CAST_PLAYER, ENTRY_CAST_LOC, ENTRY_CAST_GROUND, ENTRY_CAST_ITEM, ENTRY_OBJECT, ENTRY_EXAMINE, ENTRY_NPC, ENTRY_NPC_EXAMINE, ENTRY_PLAYER, ENTRY_ITEM, ENTRY_ITEM_USE, ENTRY_ITEM_EXAMINE, ENTRY_USE_NPC, ENTRY_USE_PLAYER, ENTRY_USE_LOC, ENTRY_GROUND, ENTRY_GROUND_TAG, ENTRY_GROUND_HIDE, ENTRY_TILE_MARK, ENTRY_TILE_EDIT, ENTRY_TILE_UNMARK, ENTRY_USE_GROUND, ENTRY_WORN, ENTRY_WALK, ENTRY_MUSIC, ENTRY_CANCEL };

typedef struct {
	int kind, object, option, tileX, tileY;
	int who; // whose option it is: an NPC's index + 1, a player's as -(index + 1), or 0
	u32 nameRgb, levelRgb;
	u8 nameAt, levelAt; // where in the label these colours begin, and levelAt is 0 if there is no level
	char label[64];
} MenuEntry;

static MenuEntry menuEntries[MENU_ROWS];
static int menuCount = 0, menuSelected = 0, menuPage = 0;

// With more options than fit, the last row of each page moves to the next one.
static int menuPageSize(void) {
	return menuCount > MENU_VISIBLE ? MENU_VISIBLE - 1 : MENU_VISIBLE;
}

static int menuPageCount(void) {
	return (menuCount + menuPageSize() - 1) / menuPageSize();
}
static bool menuOpen = false;
static bool menuAtMore = false; // the cursor is on the row that turns the page
// Where the last press was, which is where a menu opens.
static int menuPointX = 160, menuPointY = 60;
static bool menuOnTop = false;
static int menuHitAt(int x, int y);
static bool menuOnGame = false; // the choices are about the game view, at the point below
static int menuAtX, menuAtY, entryWho = 0;

// The mark left where something in the game was pressed: 1 is yellow, for walking, and 2 is red.
static int crossKind = 0, crossX, crossY;
static u32 crossAt;

// MiniMenu's colours: who or what it is, and how much stronger or weaker someone is than the player.
static u32 entryColour(int kind) {
	switch (kind) {
	case ENTRY_NPC: case ENTRY_NPC_EXAMINE: case ENTRY_CAST_NPC: case ENTRY_USE_NPC: return 0xFFFF00;
	case ENTRY_OBJECT: case ENTRY_EXAMINE: case ENTRY_CAST_LOC: case ENTRY_USE_LOC: return 0x00FFFF;
	case ENTRY_GROUND: case ENTRY_GROUND_TAG: case ENTRY_GROUND_HIDE: case ENTRY_USE_GROUND: case ENTRY_CAST_GROUND: case ENTRY_CAST_ITEM: return 0xFF9040;
	case ENTRY_ITEM: case ENTRY_ITEM_USE: case ENTRY_ITEM_EXAMINE: case ENTRY_WORN: case ENTRY_PAGE: case ENTRY_MUSIC: return 0xFF9040;
	}
	return 0xFFFFFF;
}

static u32 levelColour(int level) {
	int over = selfCombat() - level;
	if (over < -9) return 0xFF0000;
	if (over < -6) return 0xFF3000;
	if (over < -3) return 0xFF7000;
	if (over < 0) return 0xFFB000;
	if (over > 9) return 0x00FF00;
	if (over > 6) return 0x40FF00;
	if (over > 3) return 0x80FF00;
	return over > 0 ? 0xC0FF00 : 0xFFFF00;
}

static int teamOf(const NetLook* l);

// Only worlds for fighting limit how far apart in levels two players may be.
static bool withinFight(const NetLook* l) {
	const NetLook* self = &net.looks[NET_SELF_ID];
	if (self->combatRange == -1 || l->combatRange == -1) return true;
	int highest = l->combat > self->combat ? l->combat : self->combat, range = l->combatRange < self->combatRange ? l->combatRange : self->combatRange;
	return abs(self->combat - l->combat) <= highest * 10 / 100 + range + 5;
}

static void groundMark(int id, bool hide); // in pluginground.inc
static void addGroundMarks(int id, const char* name, int limit);
static void addTileMarks(int x, int y); // in tiles.inc
static bool tilesInMenu(void);
static const char* itemListLast; // in pluginitems.inc
static u32 itemListRgb;

static void addEntry(int kind, int object, int option, int tileX, int tileY, const char* verb, const char* name) {
	if (menuCount >= MENU_ROWS) return;
	if (menuCount == 0) {
		menuPage = 0;
		menuAtMore = false;
		menuOnGame = false;
	}
	MenuEntry* e = &menuEntries[menuCount++];
	e->kind = kind;
	e->object = object;
	e->option = option;
	e->tileX = tileX;
	e->tileY = tileY;
	e->who = entryWho;
	snprintf(e->label, sizeof(e->label), "%s%s%s", verb, name[0] ? " " : "", name);
	size_t length = strlen(e->label), at = strlen(verb) + 1;
	e->nameAt = (u8)(name[0] && at < length ? at : length);
	e->nameRgb = name == itemListLast ? itemListRgb : entryColour(kind);
	e->levelAt = 0;
	const char* level = strstr(e->label + e->nameAt, " (level-");
	if (level && (e->nameRgb == 0xFFFF00 || kind == ENTRY_PLAYER || kind == ENTRY_CAST_PLAYER || kind == ENTRY_USE_PLAYER)) {
		e->levelAt = (u8)(level + 1 - e->label);
		e->levelRgb = levelColour(atoi(level + 8));
		if (e->nameRgb != 0xFFFF00 && object >= 0 && object < 2048 && !withinFight(&net.looks[object])) e->levelRgb = 0xFFFFFF;
	}
}

static void npcLabel(const NpcDef* d, char* out, size_t size) {
	const char* name = d->name ? d->name : "";
	if (d->combatLevel > 0) snprintf(out, size, "%s (level-%d)", name, d->combatLevel);
	else snprintf(out, size, "%s", name);
}

static void playerLabel(const NetLook* l, char* out, size_t size) {
	if (l->skill) snprintf(out, size, "%s (skill-%d)", l->name, l->skill);
	else if (l->combatFull > l->combat) snprintf(out, size, "%s (level-%d+%d)", l->name, l->combat, l->combatFull - l->combat);
	else snprintf(out, size, "%s (level-%d)", l->name, l->combat);
}

// The client lists Attack below Walk here when the target is stronger, so a plain press cannot start a fight by accident. Attack First, after MiniMenuQOL
// by Ceikry, puts it above for monsters.
static bool npcOptionLow(const NpcDef* d, int op) {
	static const int WITHIN[4] = {1 << 20, 10, 20, 50};
	return strcasecmp(d->ops[op], "Attack") == 0 && d->combatLevel > selfCombat() + (prefs[PREF_ATTACK] ? WITHIN[prefs[PREF_ATTACK_WITHIN] & 3] : 0);
}

static bool playerOptionLow(const NetLook* l, int option) {
	if (strcasecmp(net.playerOptions[option], "Attack") == 0) {
		int own = teamOf(&net.looks[NET_SELF_ID]), other = teamOf(l); // from the capes they wear
		return own && other ? own == other : l->combat > selfCombat();
	}
	return net.playerOptionLow[option];
}

// Adds the options of everyone under the stylus that belong above or below Walk here.
static void addPeopleEntries(const int* npcHits, int npcHitCount, const int* playerHits, int playerHitCount, bool low, int limit) {
	char label[40];
	for (int i = 0; i < npcHitCount; i++) {
		const NetNpc* n = &net.npcs[npcHits[i]];
		const NpcDef* d = npcShown(n->type);
		npcLabel(d, label, sizeof(label));
		entryWho = n->index + 1;
		for (int op = 0; op < 5; op++)
			if (d->ops[op] && npcOptionLow(d, op) == low && menuCount < limit) addEntry(ENTRY_NPC, n->index, op, 0, 0, d->ops[op], label);
	}
	static const bool SENDABLE[NET_PLAYER_OPTIONS] = {true, false, true, true, false, false, true, true};
	for (int i = 0; i < playerHitCount; i++) {
		const NetNpc* n = &net.players[playerHits[i]];
		const NetLook* l = &net.looks[n->index];
		playerLabel(l, label, sizeof(label));
		entryWho = -(n->index + 1);
		for (int op = 0; op < NET_PLAYER_OPTIONS; op++)
			if (net.playerOptions[op][0] && SENDABLE[op] && playerOptionLow(l, op) == low && menuCount < limit) addEntry(ENTRY_PLAYER, n->index, op, 0, 0, net.playerOptions[op], label);
	}
	entryWho = 0;
}

// True for someone who stands squarely on their tiles with the other within them.
static bool standsOver(const NetNpc* a, int aSize, const NetNpc* b, int bSize) {
	float left = a->viewX - aSize * 0.5f, low = a->viewY - aSize * 0.5f, x = b->viewX - bSize * 0.5f - left, y = b->viewY - bSize * 0.5f - low;
	if (fabsf(left - roundf(left)) > 0.01f || fabsf(low - roundf(low)) > 0.01f) return false;
	return x > -0.01f && y > -0.01f && x + bSize < aSize + 0.01f && y + bSize < aSize + 0.01f;
}

static void addPerson(int* hits, int* count, int index) {
	for (int i = 0; i < *count; i++) if (hits[i] == index) return;
	if (*count < MAX_PEOPLE) hits[(*count)++] = index;
}

// Only one of those who share a tile is drawn, so pressing them stands for everyone there.
static void addSharing(int* npcHits, int* npcHitCount, int* playerHits, int* playerHitCount) {
	int npcs = *npcHitCount, players = *playerHitCount;
	for (int i = 0; i < npcs + players; i++) {
		const NetNpc* at = i < npcs ? &net.npcs[npcHits[i]] : &net.players[playerHits[i - npcs]];
		int size = i < npcs ? npcShown(at->type)->size : net.looks[at->index].size;
		for (int k = 0; k < net.playerCount; k++) {
			const NetNpc* n = &net.players[k];
			if (n->placed && net.looks[n->index].valid && standsOver(at, size, n, net.looks[n->index].size)) addPerson(playerHits, playerHitCount, k);
		}
		for (int k = 0; k < net.npcCount; k++) {
			const NetNpc* n = &net.npcs[k];
			const NpcDef* d = n->placed ? npcShown(n->type) : NULL;
			if (d && d->interactive && standsOver(at, size, n, d->size)) addPerson(npcHits, npcHitCount, k);
		}
	}
}

// Builds the same choices a right-click would show. The first entry is what a plain tap does.
static void listGameMenu(int sx, int sy, int width) {
	int hits[MAX_HITS], count = pickObjectsAt(sx, sy, width, hits);
	int npcHits[MAX_PEOPLE], npcHitCount = pickNpcsAt(sx, sy, width, npcHits);
	int playerHits[MAX_PEOPLE], playerHitCount = pickPlayersAt(sx, sy, width, playerHits);
	addSharing(npcHits, &npcHitCount, playerHits, &playerHitCount);
	char label[40];
	int tileX = -1, tileY = -1;
	bool ground = pickTile(sx, sy, width, net.plane, &tileX, &tileY);
	menuCount = 0;
	menuSelected = 0;
	if (castComponent >= 0) {
		// With a spell chosen, only what it can be cast on is offered.
		char verb[40];
		snprintf(verb, sizeof(verb), "Cast %s on", castName);
		if (castMask & 2) {
			for (int i = 0; i < npcHitCount; i++) {
				const NetNpc* n = &net.npcs[npcHits[i]];
				npcLabel(npcShown(n->type), label, sizeof(label));
				addEntry(ENTRY_CAST_NPC, n->index, 0, 0, 0, verb, label);
			}
		}
		if (castMask & 8) {
			for (int i = 0; i < playerHitCount; i++) {
				const NetNpc* n = &net.players[playerHits[i]];
				playerLabel(&net.looks[n->index], label, sizeof(label));
				addEntry(ENTRY_CAST_PLAYER, n->index, 0, 0, 0, verb, label);
			}
		}
		if (castMask & 1) addGroundEntries(sx, sy, width, false, MENU_ROWS - 2);
		if (castMask & 4) {
			for (int i = 0; i < count; i++) {
				const LocDef* d = pickList[hits[i]].def;
				if (d->name) addEntry(ENTRY_CAST_LOC, hits[i], 0, 0, 0, verb, d->name);
			}
		}
		if (ground) addEntry(ENTRY_WALK, -1, 0, tileX, tileY, "Walk here", "");
		addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
		return;
	}
	if (usingSlot >= 0) {
		// With an item chosen, everything under the stylus is a target for it.
		char verb[32];
		snprintf(verb, sizeof(verb), "Use %s on", itemName(usingItem));
		for (int i = 0; i < npcHitCount; i++) {
			const NetNpc* n = &net.npcs[npcHits[i]];
			npcLabel(npcShown(n->type), label, sizeof(label));
			addEntry(ENTRY_USE_NPC, n->index, 0, 0, 0, verb, label);
		}
		for (int i = 0; i < playerHitCount; i++) {
			const NetNpc* n = &net.players[playerHits[i]];
			playerLabel(&net.looks[n->index], label, sizeof(label));
			addEntry(ENTRY_USE_PLAYER, n->index, 0, 0, 0, verb, label);
		}
		addGroundEntries(sx, sy, width, false, MENU_ROWS - 2);
		for (int i = 0; i < count; i++) {
			const LocDef* d = pickList[hits[i]].def;
			if (d->name) addEntry(ENTRY_USE_LOC, hits[i], 0, 0, 0, verb, d->name);
		}
		if (ground) addEntry(ENTRY_WALK, -1, 0, tileX, tileY, "Walk here", "");
		addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
		return;
	}
	// The last rows are reserved so Walk here and Cancel always fit, and what there is for the tile.
	const int forTile = ground && tilesInMenu() ? 2 : 0, reserved = 2 + forTile;
	addPeopleEntries(npcHits, npcHitCount, playerHits, playerHitCount, false, MENU_ROWS - reserved);
	addGroundEntries(sx, sy, width, false, MENU_ROWS - reserved);
	for (int i = 0; i < count; i++) {
		const LocDef* d = pickList[hits[i]].def;
		const char* name = d->name ? d->name : "";
		for (int op = 0; op < 5; op++)
			if (d->ops[op] && menuCount < MENU_ROWS - reserved) addEntry(ENTRY_OBJECT, hits[i], op, 0, 0, d->ops[op], name);
	}
	if (ground) addEntry(ENTRY_WALK, -1, 0, tileX, tileY, "Walk here", "");
	addPeopleEntries(npcHits, npcHitCount, playerHits, playerHitCount, true, MENU_ROWS - 1 - forTile);
	addGroundEntries(sx, sy, width, true, MENU_ROWS - 1 - forTile);
	for (int i = 0; i < npcHitCount && menuCount < MENU_ROWS - 1 - forTile; i++) {
		const NpcDef* d = npcShown(net.npcs[npcHits[i]].type);
		npcLabel(d, label, sizeof(label));
		entryWho = net.npcs[npcHits[i]].index + 1;
		addEntry(ENTRY_NPC_EXAMINE, d->id, 0, 0, 0, "Examine", label);
	}
	entryWho = 0;
	for (int i = 0; i < count && menuCount < MENU_ROWS - 1 - forTile; i++) {
		const LocDef* d = pickList[hits[i]].def;
		addEntry(ENTRY_EXAMINE, hits[i], 0, 0, 0, "Examine", d->name ? d->name : "");
	}
	if (forTile) addTileMarks(tileX, tileY);
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
}

static void buildGameMenu(int sx, int sy, int width) {
	pickOnce.on = true;
	pickOnce.known = false;
	listGameMenu(sx, sy, width);
	pickOnce.on = false;
}

static void buildMenu(int sx, int sy, int width) {
	buildGameMenu(sx, sy, width);
	menuOnGame = true;
	menuAtX = sx;
	menuAtY = sy;
}

// With a crowd under the stylus the whole list would be pages long. It is then a list of names first, and choosing one
// shows what can be done with them.
static MenuEntry menuFull[MENU_ROWS];
static int menuFullCount;
static bool menuOnPerson = false;

static void groupMenu(void) {
	int people = 0, count = 0;
	menuOnPerson = false;
	for (int i = 0; i < menuCount; i++) {
		bool seen = menuEntries[i].who == 0;
		for (int k = 0; k < i && !seen; k++) seen = menuEntries[k].who == menuEntries[i].who;
		if (!seen) people++;
	}
	if (people < 2 || menuCount <= MENU_VISIBLE * 2) return;
	memcpy(menuFull, menuEntries, sizeof(MenuEntry) * (size_t)menuCount);
	menuFullCount = menuCount;
	for (int i = 0; i < menuFullCount; i++) {
		const MenuEntry* e = &menuFull[i];
		bool seen = false;
		for (int k = 0; k < i && e->who && !seen; k++) seen = menuFull[k].who == e->who;
		if (seen) continue;
		MenuEntry* to = &menuEntries[count++];
		*to = *e;
		if (!e->who) continue;
		to->kind = ENTRY_PERSON;
		snprintf(to->label, sizeof(to->label), "%s", e->label + e->nameAt);
		if (e->levelAt) to->levelAt = (u8)(e->levelAt - e->nameAt);
		to->nameAt = 0;
	}
	menuCount = count;
	menuSelected = menuPage = 0;
}

static void openPerson(int who) {
	int count = 0;
	for (int i = 0; i < menuFullCount; i++) if (menuFull[i].who == who || menuFull[i].kind == ENTRY_CANCEL) menuEntries[count++] = menuFull[i];
	menuCount = count;
	menuSelected = menuPage = 0;
	menuOnPerson = true;
	panelDirty = true;
}

static void leavePerson(void) {
	memcpy(menuEntries, menuFull, sizeof(MenuEntry) * (size_t)menuFullCount);
	menuCount = menuFullCount;
	groupMenu();
	panelDirty = true;
}

// The pen with the rats under Tutorial Island. Its instructor can be talked to through the fence, and after that the server
// keeps the gate shut, also for the one who is still inside. PEN_BAR is how full the bar of progress is before that talk.
#define PEN_TUTOR 944
#define PEN_BAR_VARP 406
#define PEN_BAR 15

static bool insidePen(int x, int y) {
	static const s16 LAST_X[] = {3104, 3105, 3106, 3106, 3108, 3109, 3109, 3110, 3110, 3110, 3110, 3109, 3108, 3105}; // from y 9510 on
	return y >= 9510 && y < 9510 + (int)(sizeof(LAST_X) / sizeof(LAST_X[0])) && x >= 3096 && x <= LAST_X[y - 9510];
}

static bool penWouldLock(int npc, int option) {
	if (npc != PEN_TUTOR || net.varps[PEN_BAR_VARP] != PEN_BAR || !insidePen(net_world_x(&net), net_world_y(&net))) return false;
	const NpcDef* d = npcShown(npc);
	return d && option >= 0 && option < 5 && d->ops[option] && strcasecmp(d->ops[option], "Talk-to") == 0;
}

static bool runTileMark(const MenuEntry* e); // in tiles.inc

static void runEntryNow(const MenuEntry* e) {
	if (e->kind == ENTRY_GROUND_TAG || e->kind == ENTRY_GROUND_HIDE) {
		groundMark(e->object, e->kind == ENTRY_GROUND_HIDE);
		return;
	}
	if (runTileMark(e) || runPage(e) || runScreen(e)) return;
	if (runCast(e)) return;
	if (usingSlot >= 0 && e->kind != ENTRY_USE_NPC && e->kind != ENTRY_USE_PLAYER && e->kind != ENTRY_USE_LOC && e->kind != ENTRY_USE_GROUND) cancelUse();
	if (e->kind == ENTRY_WORN) {
		int item = wornItemAt(e->object);
		if (item >= 0) {
			net_worn_action(&net, e->option, item, e->object);
			actionsSent++;
		}
	} else if (e->kind == ENTRY_ITEM) {
		int item = bagItemAt(e->object);
		if (item >= 0) {
			net_item_action(&net, e->option, BAG_INTERFACE, item, e->object);
			actionsSent++;
		}
	} else if (e->kind == ENTRY_ITEM_USE) {
		usingSlot = e->object;
		usingItem = bagItemAt(e->object);
		panelDirty = true;
	} else if (e->kind == ENTRY_ITEM_EXAMINE && e->option >= 100000) { // the amount, which is too long to show in full
		char text[80];
		snprintf(text, sizeof(text), "%d x %s", e->option, itemName(e->object));
		net_say(&net, text);
	} else if (e->kind == ENTRY_ITEM_EXAMINE) {
		net_item_examine(&net, e->object);
		actionsSent++;
	} else if (e->kind == ENTRY_MUSIC) {
		runMusic(e->object, e->option);
	} else if (e->kind == ENTRY_USE_NPC) {
		approachNpc(e->object);
		net_use_item_on_npc(&net, BAG_INTERFACE, usingSlot, usingItem, e->object);
		actionsSent++;
		cancelUse();
	} else if (e->kind == ENTRY_USE_PLAYER) {
		approachPlayer(e->object);
		net_use_item_on_player(&net, BAG_INTERFACE, usingSlot, usingItem, e->object);
		actionsSent++;
		cancelUse();
	} else if (e->kind == ENTRY_USE_LOC) {
		const PickObject* p = &pickList[e->object];
		approachObject(e->object);
		net_use_item_on_loc(&net, BAG_INTERFACE, usingSlot, usingItem, p->id, (net.zoneX - 6) * 8 + p->tileX, (net.zoneY - 6) * 8 + p->tileY);
		actionsSent++;
		cancelUse();
	} else if (e->kind == ENTRY_GROUND) {
		approach(e->tileX, e->tileY);
		net_ground_action(&net, e->option, e->object, (net.zoneX - 6) * 8 + e->tileX, (net.zoneY - 6) * 8 + e->tileY);
		actionsSent++;
	} else if (e->kind == ENTRY_USE_GROUND) {
		approach(e->tileX, e->tileY);
		net_use_item_on_ground(&net, BAG_INTERFACE, usingSlot, usingItem, e->object, (net.zoneX - 6) * 8 + e->tileX, (net.zoneY - 6) * 8 + e->tileY);
		actionsSent++;
		cancelUse();
	} else if (e->kind == ENTRY_WALK) {
		walkTo(e->tileX, e->tileY);
	} else if (e->kind == ENTRY_OBJECT) {
		const PickObject* p = &pickList[e->object];
		approachObject(e->object);
		net_loc_action(&net, e->option, p->id, (net.zoneX - 6) * 8 + p->tileX, (net.zoneY - 6) * 8 + p->tileY);
		actionsSent++;
	} else if (e->kind == ENTRY_EXAMINE) {
		net_loc_examine(&net, pickList[e->object].def->id);
		actionsSent++;
	} else if (e->kind == ENTRY_NPC) {
		// It may have left while the menu was open.
		for (int i = 0; i < net.npcCount; i++) {
			if (net.npcs[i].index != e->object) continue;
			if (penWouldLock(net.npcs[i].type, e->option)) {
				net_say(&net, "Leave the pen by the gate first, then talk to him.");
				break;
			}
			approachNpc(e->object);
			net_npc_action(&net, e->option, e->object);
			actionsSent++;
			break;
		}
	} else if (e->kind == ENTRY_PLAYER) {
		for (int i = 0; i < net.playerCount; i++) {
			if (net.players[i].index != e->object) continue;
			approachPlayer(e->object);
			if (net_player_action(&net, e->option, e->object)) actionsSent++;
			break;
		}
	} else if (e->kind == ENTRY_NPC_EXAMINE) {
		net_npc_examine(&net, e->object);
		actionsSent++;
	}
}

static void kickChosen(const MenuEntry* e); // in doorkick.inc

static void runEntry(const MenuEntry* e) {
	long before = actionsSent;
	bool onGame = menuOnGame, walk = e->kind == ENTRY_WALK;
	kickChosen(e);
	runEntryNow(e);
	if (!onGame || actionsSent == before) return;
	crossKind = walk ? 1 : 2;
	crossX = menuAtX;
	crossY = menuAtY;
	crossAt = (u32)nowMs();
}

static void closeMenu(void) {
	menuOpen = menuOnPerson = false;
	panelDirty = true;
}

static void openMenu(int sx, int sy, int width) {
	if (!online || net.inLobby) return;
	buildMenu(sx, sy, width);
	groupMenu();
	menuOpen = true;
	panelDirty = true;
}

static void chooseEntry(int index) {
	if (menuEntries[index].kind == ENTRY_PERSON) {
		openPerson(menuEntries[index].who);
		return;
	}
	runEntry(&menuEntries[index]);
	closeMenu();
}

static void menuTurn(void) {
	menuPage = (menuPage + 1) % menuPageCount();
	menuSelected = menuPage * menuPageSize();
	panelDirty = true;
}

static int cursorSpeed(void) {
	return prefs[PREF_CURSOR] ? prefs[PREF_CURSOR] : CURSOR_USUAL;
}

// The cursor and the camera go by time, so that they are as fast at any frame rate.
#define CURSOR_A_SECOND 200.0f // pixels, at the usual speed with the pad pushed all the way
#define TURN_A_SECOND 1.8f     // radians
#define TILT_A_SECOND 1.2f
#define ZOOM_A_SECOND 12.0f    // tiles
#define ZOOM_NEAR 5.0f
#define ZOOM_FAR 30.0f
#define INPUT_MOST_MS (1000.0 / FPS_LEAST)

static double inputFrameMs = 16.7; // how long the last frame took

// A longer wait than the slowest limit on frames is a hitch, which must not throw the cursor or the view far off.
static float inputSeconds(void) {
	return (float)(inputFrameMs < INPUT_MOST_MS ? inputFrameMs : INPUT_MOST_MS) / 1000.0f;
}

// How much of its usual turn or tilt the view makes in this frame. The speed of the cursor has no say in it.
static float rotateSeconds(void) {
	return inputSeconds() * (prefs[PREF_CAMERA] ? prefs[PREF_CAMERA] : CAMERA_SPEED_USUAL) / CAMERA_SPEED_USUAL;
}

static bool cursorMove(circlePosition pad) {
	float mx = pad.dx / 156.0f, my = pad.dy / 156.0f;
	if (mx == 0 && my == 0) return false;
	const float step = CURSOR_A_SECOND * inputSeconds() * cursorSpeed() / CURSOR_USUAL;
	cursorX += mx * step;
	cursorY -= my * step;
	cursorX = cursorX < 0 ? 0 : cursorX > 399 ? 399 : cursorX;
	cursorY = cursorY < 0 ? 0 : cursorY > 239 ? 239 : cursorY;
	return true;
}

static void handleMenu(u32 down, touchPosition touch, circlePosition pad) {
	if (menuOnTop && cursorMove(pad)) {
		int hit = menuHitAt((int)cursorX, (int)cursorY);
		bool more = hit == MENU_HIT_MORE;
		if (more != menuAtMore || (hit >= 0 && hit != menuSelected)) panelDirty = true;
		menuAtMore = more;
		if (hit >= 0) menuSelected = hit;
	}
	if (down & (KEY_DUP | KEY_DDOWN)) menuAtMore = false;
	if (down & KEY_DUP) menuSelected = (menuSelected + menuCount - 1) % menuCount;
	if (down & KEY_DDOWN) menuSelected = (menuSelected + 1) % menuCount;
	if (down & (KEY_DUP | KEY_DDOWN)) {
		menuPage = menuSelected / menuPageSize();
		panelDirty = true;
	}
	if (down & KEY_B) {
		if (menuOnPerson) leavePerson();
		else closeMenu();
	} else if (down & KEY_A) {
		if (menuAtMore) menuTurn();
		else chooseEntry(menuSelected);
	} else if (down & KEY_TOUCH) {
		int hit = menuOnTop ? MENU_HIT_OUTSIDE : menuHitAt(touch.px, touch.py);
		if (hit == MENU_HIT_MORE) menuTurn();
		else if (hit >= 0) chooseEntry(hit);
		else if (hit == MENU_HIT_OUTSIDE) closeMenu();
	}
}

// ---- presses ----

static bool speedHeld; // in controls.inc
static void speedFollow(u32 held, touchPosition touch);
static bool dropPress(int x, int y, int width); // in plugingame.inc
static void dropUpdate(void);
static bool metroAt(bool game, int px, int py); // in metronome.inc
static bool metroBegin(bool game, int px, int py, bool cursor);
static bool metroFollow(u32 held, touchPosition touch);
static void replyUpdate(void);
static void pressReply(void);
static bool dropLit; // in bag.inc
static void runBagTap(void);

static void pressPanel(int x, int y, int width) {
	if (dialogInFront() && pressDialog(x, y)) return;
	if (pressPage(x, y, width)) return;
	if (pressGuide(x, y, width)) return;
	if (!journalActive() && pressScreen(x, y, width)) return;
	if (!tabEmpty(panelTab) && pressList(x, y, width)) return;
	if (dropPress(x, y, width)) return;
	int combatButton = combatButtonAt(x, y, width);
	if (combatButton >= 0 && !tabEmpty(TAB_COMBAT)) {
		pressCombat(combatButton);
		return;
	}
	int summonButton = summonButtonAt(x, y, width);
	if (summonButton >= 0) {
		pressSummon(summonButton);
		return;
	}
	int bagSlot = bagSlotAt(x, y, width);
	if (bagSlot >= 0) {
		pressBag(bagSlot);
		return;
	}
	int statsPlace = statsPlaceAt(x, y, width);
	if (statsPlace >= 0 && !tabEmpty(TAB_STATS)) {
		pressStats(statsPlace);
		return;
	}
	int wornSlot = wornSlotAt(x, y, width);
	if (wornSlot >= 0) {
		pressWorn(wornSlot);
		return;
	}
	if (mapVisible() && panelTab == TAB_MAP) {
		int cx = x - COMPASS_X, cy = y - COMPASS_Y;
		if (net.minimapState < 3 && cx * cx + cy * cy <= COMPASS_RADIUS * COMPASS_RADIUS) {
			yaw = 0; // north is up
			panelDirty = true;
			return;
		}
		int px = x - MAP_CENTRE_X, py = y - MAP_CENTRE_Y;
		if (px * px + py * py <= MAP_RADIUS * MAP_RADIUS) {
			if (net.minimapState != 0 && net.minimapState != 3) return;
			float east, north;
			mapPointToTiles(px, py, &east, &north);
			walkTo((int)floorf(playerViewX + east), (int)floorf(-playerViewZ + north));
			return;
		}
	}
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(width, widgets);
	for (int i = 0; i < count; i++) {
		const Widget* w = &widgets[i];
		if (x < w->x || y < w->y || x >= w->x + w->w || y >= w->y + w->h) continue;
		if (w->id == WIDGET_PLAY) {
			net_play(&net);
			welcomePressed = true;
			actionsSent++;
		} else if (w->id == WIDGET_RUN) {
			// The server keeps the setting, and turns it off when the energy is gone.
			net.varps[VARP_RUN] = !net.varps[VARP_RUN];
			runMode = net.varps[VARP_RUN] != 0;
			net_button(&net, 261, 3);
			actionsSent++;
		} else if (w->id == WIDGET_SWAP) {
			swapScreens();
		} else if (w->id == WIDGET_TAB_MAP) {
			panelTab = TAB_MAP;
		} else if (w->id == WIDGET_TAB_CHAT) {
			panelTab = TAB_CHAT;
		} else if (w->id == WIDGET_LOGOUT) {
			pressLogout();
		} else if (w->id == WIDGET_SOCIAL_MSG) {
			pressSocialMessage();
		} else if (w->id == WIDGET_CHAT_SAY) {
			pressChatSay();
		} else if (w->id == WIDGET_CHAT_QUICK) {
			pressQuickOpen();
		} else if (w->id == WIDGET_CLAN_SETUP) {
			pressClanSetup();
		} else if (w->id == WIDGET_CLAN_KICK) {
			pressClanKick();
		} else if (w->id == WIDGET_CLAN_LOOT) {
			pressLootShare();
		} else if (w->id == WIDGET_HOUSE || w->id == WIDGET_GRAPHICS || w->id == WIDGET_AUDIO) {
			net_button(&net, 261, w->id == WIDGET_HOUSE ? 8 : w->id == WIDGET_GRAPHICS ? 16 : 18);
			actionsSent++;
			showSidePanel(); // the house's is one of those that can be put away
		} else if (w->id == WIDGET_WORN_STATS || w->id == WIDGET_WORN_DEATH) {
			net_button(&net, 387, w->id == WIDGET_WORN_STATS ? 55 : 52);
			actionsSent++;
		} else if (w->id == WIDGET_WORLD_MAP) {
			pressWorldMapOpen();
		} else if (w->id == WIDGET_CONTROLS) {
			pressControlsOpen();
		} else if (w->id == WIDGET_PLUGINS) {
			pressPluginsOpen();
		} else if (w->id == WIDGET_FEEDBACK) {
			feedbackOpen();
		} else if (w->id >= WIDGET_FILTER0 && w->id < WIDGET_FILTER_END) {
			pressChatFilter(w->id - WIDGET_FILTER0);
		} else if (w->id == WIDGET_REPORT) {
			pressReportOpen();
		} else if (w->id == WIDGET_CHAT_PRIVATE) {
			pressChatPrivate();
		} else if (w->id == WIDGET_CHAT_REPLY) {
			pressReply();
		} else if (w->id == WIDGET_SOCIAL_ADD) {
			pressSocialAdd();
		} else if (w->id == WIDGET_SOCIAL_DEL) {
			pressSocialDelete();
		} else if (w->id >= WIDGET_OPTION0 && w->id < WIDGET_OPTION_END) {
			net_button(&net, 261, OPTION_ROWS[w->id - WIDGET_OPTION0].component);
			actionsSent++;
		} else if (w->id >= WIDGET_TAB0) {
			pressTab(w->id - WIDGET_TAB0);
		}
		panelDirty = true;
		return;
	}
}

// A plain press does whatever the top of the menu would do.
static bool hintPress(int x, int y);
static bool rulesPress(int x, int y);
static bool swapPress(int x, int y);

static void pressGame(int x, int y, int width) {
	if (!online || net.inLobby || rulesPress(x, y) || hintPress(x, y) || swapPress(x, y)) return;
	buildMenu(x, y, width);
	if (menuEntries[0].kind != ENTRY_CANCEL) runEntry(&menuEntries[0]);
}

static bool touchPending = false;
static long touchStart;

// ---- the stylus turning the view ----

// The scene goes along with the stylus: to the side it turns, and pulling it down looks at it more from above.
#define VIEW_DRAG_PIXELS 8        // as in the bag, so that a shaky tap stays a tap
#define VIEW_DRAG_TURN 0.01f      // radians for each pixel, which is half a turn from one side of the screen to the other
#define VIEW_DRAG_TILT 0.005f
#define VIEW_DRAG_LEAP 80         // further than a stylus goes in a frame, so it is noise or the game stood still meanwhile

static bool viewDragging = false;
static int viewDragX, viewDragY;         // where it was last, or before it is a drag, where it came down
static int viewDragWaitX, viewDragWaitY; // the last step, which waits for the next sample
static int viewDragFar;                  // samples in a row that were far enough to be a drag

static void viewDragBegin(int x, int y) {
	viewDragging = false;
	viewDragX = x;
	viewDragY = y;
	viewDragFar = 0;
}

// Whether this press has become a drag, which then is no tap and no long press any more.
static bool viewDragStarts(touchPosition touch) {
	if (!prefs[PREF_DRAG_VIEW] || !gameOnBottom || (touch.px == 0 && touch.py == 0)) return false;
	const int dx = touch.px - viewDragX, dy = touch.py - viewDragY;
	viewDragFar = dx * dx + dy * dy >= VIEW_DRAG_PIXELS * VIEW_DRAG_PIXELS ? viewDragFar + 1 : 0;
	if (viewDragFar < 2) return false; // one bad sample is not a drag
	viewDragX = touch.px; // from here on, so that the view does not jump
	viewDragY = touch.py;
	viewDragWaitX = viewDragWaitY = 0;
	return viewDragging = true;
}

// Every step is taken one sample late, so that the last one is never taken: that one is often wrong, as the stylus lifts.
static void viewDragFollow(u32 held, touchPosition touch) {
	if (!(held & KEY_TOUCH) || !gameOnBottom) {
		viewDragging = false;
		return;
	}
	if (touch.px == 0 && touch.py == 0) return;
	if (viewDragWaitX) {
		yaw += viewDragWaitX * VIEW_DRAG_TURN;
		panelDirty = true; // the map turns too
	}
	if (viewDragWaitY) cameraTiltBy(viewDragWaitY * VIEW_DRAG_TILT);
	viewDragWaitX = touch.px - viewDragX;
	viewDragWaitY = touch.py - viewDragY;
	if (abs(viewDragWaitX) > VIEW_DRAG_LEAP || abs(viewDragWaitY) > VIEW_DRAG_LEAP) viewDragWaitX = viewDragWaitY = 0;
	viewDragX = touch.px;
	viewDragY = touch.py;
}

// Dropping it outside the grid or back on itself does nothing, which is how to change your mind.
static void bagDrop(int from, int to) {
	bagDragging = false;
	panelDirty = true;
	if (to < 0 || to == from || bagItemAt(from) != bagPressItem) return;
	net_move_item(&net, BAG_INTERFACE, from, to);
	actionsSent++;
}

// The same with the cursor: A held on an item picks it up once the cursor moves, and letting go drops it. Without a move
// it is an ordinary press, however long, since Y is what lists the options.
static bool bagByCursor = false;

static bool bagCursorBegin(void) {
	int slot = bagSlotAt((int)cursorX, (int)cursorY, 400);
	if (slot < 0 || usingSlot >= 0 || bagItemAt(slot) < 0) return false;
	touchPending = false;
	bagByCursor = true;
	bagPressSlot = slot;
	bagPressItem = bagItemAt(slot);
	bagDragging = false;
	bagStartX = bagTouchX = (int)cursorX;
	bagStartY = bagTouchY = (int)cursorY;
	return true;
}

static void bagCursorHold(u32 held) {
	int x = (int)cursorX, y = (int)cursorY, dx = x - bagStartX, dy = y - bagStartY, from = bagPressSlot;
	if (held & KEY_A) {
		if (dx * dx + dy * dy >= BAG_DRAG_PIXELS * BAG_DRAG_PIXELS) bagDragging = true;
		if (bagDragging && (x != bagTouchX || y != bagTouchY)) panelDirty = true;
		bagTouchX = x;
		bagTouchY = y;
		return;
	}
	bagPressSlot = -1;
	if (bagDragging) bagDrop(from, bagSlotAt(x, y, 400));
	else if (bagItemAt(from) == bagPressItem) pressBag(from);
}

static void bagHistoryAdd(int x, int y) {
	if (bagHistoryCount == BAG_HISTORY) {
		for (int i = 0; i < BAG_HISTORY - 1; i++) {
			bagHistoryX[i] = bagHistoryX[i + 1];
			bagHistoryY[i] = bagHistoryY[i + 1];
		}
		bagHistoryCount--;
	}
	bagHistoryX[bagHistoryCount] = x;
	bagHistoryY[bagHistoryCount++] = y;
}

// Where the stylus really was when it lifted. The last positions are often wrong as it lifts, but a quick drag has no others
// from where it ends. So one only counts if it goes on from the step before it: about the same way, and not a leap.
#define BAG_STEADY 4 // pixels that a resting hand moves
#define BAG_LEAP 3   // times the step before
static int bagLiftedAt(void) {
	int at = bagHistoryCount > 1 ? 1 : 0;
	for (; at + 1 < bagHistoryCount; at++) {
		int bx = bagHistoryX[at] - bagHistoryX[at - 1], by = bagHistoryY[at] - bagHistoryY[at - 1];
		int dx = bagHistoryX[at + 1] - bagHistoryX[at], dy = bagHistoryY[at + 1] - bagHistoryY[at];
		int before = bx * bx + by * by, step = dx * dx + dy * dy;
		if (step > BAG_STEADY * BAG_STEADY && (bx * dx + by * dy <= 0 || step > before * BAG_LEAP * BAG_LEAP)) break;
	}
	return at;
}

// A press on a bag slot is one of three things, decided by what the stylus does next:
// moving it far enough is a drag, holding it still long enough is the menu, and lifting it early is a tap.
// Once it becomes a drag it can no longer open the menu, and once the menu opens the drag is over.
static void handleBagPress(u32 held, touchPosition touch) {
	if (held & KEY_TOUCH) {
		// The touch screen reports nonsense as pressure fades, so empty samples are ignored
		// and it takes two in a row to start a drag: one bad sample must not turn a tap into a drag.
		if (touch.px == 0 && touch.py == 0) return;
		bagTouchX = touch.px;
		bagTouchY = touch.py;
		bagHistoryAdd(touch.px, touch.py);
		int dx = bagTouchX - bagStartX, dy = bagTouchY - bagStartY;
		bagFarSamples = dx * dx + dy * dy >= BAG_DRAG_PIXELS * BAG_DRAG_PIXELS ? bagFarSamples + 1 : 0;
		if (bagFarSamples >= 2) bagDragging = true;
		if (bagDragging) {
			panelDirty = true;
		} else if ((u32)nowMs() - (u32)touchStart >= BAG_HOLD_MS) {
			bagPressSlot = -1;
			menuOpen = true;
			panelDirty = true;
		}
		return;
	}
	int from = bagPressSlot;
	bagPressSlot = -1;
	const int lifted = bagLiftedAt();
	if (bagDragging) bagDrop(from, bagSlotAt(bagHistoryX[lifted], bagHistoryY[lifted], 320));
	else if (!dropLit || bagItemAt(from) == bagPressItem) runBagTap(); // never drops what took its place meanwhile
}

// A worn stick does not come to rest in the middle, so the first part of the way counts for nothing. What is left of it
// starts slowly from there.
#define PAD_DEAD 36
#define PAD_FULL 150
static void padSettle(circlePosition* pad) {
	float way = hypotf(pad->dx, pad->dy);
	if (way <= PAD_DEAD) {
		pad->dx = pad->dy = 0;
		return;
	}
	float part = (way - PAD_DEAD) / (PAD_FULL - PAD_DEAD), scale = (part > 1.0f ? 1.0f : part) * 156.0f / way;
	pad->dx = (s16)lroundf(pad->dx * scale);
	pad->dy = (s16)lroundf(pad->dy * scale);
}

// The two small buttons at the back are a mouse's: ZR is A, and ZL is Y.
static u32 mouseKeys(u32 keys) {
	if (keys & KEY_ZR) keys |= KEY_A;
	if (keys & KEY_ZL) keys |= KEY_Y;
	return keys;
}

// L and R go through what can be pressed around the panel in the order it is seen, from Map along the top and then along
// the bottom, and round again. Chat is before the bottom row with Rightpaw, and after it with Leftpaw. It is a press on that tab.
static void tabStep(int step) {
	if (!tabInFront()) return;
	const int count = TAB_COUNT + 2, chat = prefs[PREF_LEFTPAW] ? count - 1 : 8; // 8 is after Map and the seven of the top row
	int at = panelTab == TAB_MAP ? 0 : panelTab == TAB_CHAT ? chat : panelTab + 1 + (panelTab + 1 >= chat);
	for (int i = 0; i < count; i++) {
		at = (at + step + count) % count;
		int tab = at == 0 ? TAB_MAP : at == chat ? TAB_CHAT : at - 1 - (at > chat);
		if (tab < TAB_COUNT && (tabToCome(tab) || net_component_hidden(&net, 548 << 16 | tabComponent(tab)) == 1)) continue;
		if (tab < TAB_COUNT) pressTab(tab);
		else panelTab = tab;
		panelDirty = true;
		return;
	}
}

static void handleInput(u32 down, u32 held, touchPosition touch, circlePosition pad) {
	if (bindInput(down)) return;
	bindLetGo &= held;
	const u32 fixed = bindsFixed();
	down = mouseKeys(bindsTurn(down, fixed));
	held = mouseKeys(bindsTurn(held & ~bindLetGo, fixed));
	if (online && net.inLobby) { // these belong to the update log there, and not to the camera
		updateLogKeys(down, held, pad.dy);
		down &= ~(KEY_L | KEY_R | KEY_DUP | KEY_DDOWN);
		held &= ~(KEY_L | KEY_R | KEY_DUP | KEY_DDOWN);
	}
	if (menuOpen) {
		handleMenu(down, touch, pad);
		return;
	}
	if ((down & KEY_X) && prefs[PREF_REPLY] && prefs[PREF_REPLY_WITH] != 2 && online && !net.inLobby && bagPressSlot < 0 && !touchPending) {
		pressReply();
		return;
	}
	if (down & (KEY_A | KEY_Y)) {
		menuPointX = (int)cursorX;
		menuPointY = (int)cursorY;
		menuOnTop = true;
	}
	if (down & KEY_TOUCH) {
		menuPointX = touch.px;
		menuPointY = touch.py;
		menuOnTop = false;
	}
	if (bagPressSlot >= 0 && (down & KEY_SELECT)) {
		bagPressSlot = -1;
		bagDragging = false;
		panelDirty = true;
	}
	if ((down & KEY_SELECT) && !(online && net.inLobby)) {
		listTouchCancel();
		swapScreens();
	}
	// One thing for each press: a spell or an item that was chosen, and only then the window.
	if (down & KEY_B) {
		if (castComponent >= 0) cancelCast();
		else if (usingSlot >= 0) cancelUse();
		else if (online && !speedHeld) closeWindow();
	}
	const bool reading = online && (bookOpen() || paperMoves()), turning = online && pageTurns();
	if (turning && (down & (KEY_DLEFT | KEY_DRIGHT))) screenTurn(down & KEY_DRIGHT ? 1 : -1);
	if (reading && (held & (KEY_DUP | KEY_DDOWN))) paperMove(held & KEY_DDOWN ? PAPER_STEP : -PAPER_STEP);
	const u32 padTurns = online && !turning && !worldMapShows() ? KEY_DLEFT | KEY_DRIGHT : 0;
	if (held & (KEY_CSTICK_LEFT | (padTurns & KEY_DLEFT))) {
		yaw -= TURN_A_SECOND * rotateSeconds();
		panelDirty = true;
	}
	if (held & (KEY_CSTICK_RIGHT | (padTurns & KEY_DRIGHT))) {
		yaw += TURN_A_SECOND * rotateSeconds();
		panelDirty = true;
	}

	if (online) {
		float mx = pad.dx / 156.0f, my = pad.dy / 156.0f;
		const bool scrolls = controlsScroll(held & KEY_DUP ? -PAPER_STEP : held & KEY_DDOWN ? PAPER_STEP : 0);
		const u32 zoomKeys = worldMapShows() || reading || scrolls ? 0 : KEY_DUP | KEY_DDOWN;
		if ((down & (KEY_L | KEY_R)) && !worldMapShows() && bagPressSlot < 0) tabStep(down & KEY_R ? 1 : -1);
		if (held & zoomKeys & KEY_DUP && zoom > ZOOM_NEAR) zoom = fmaxf(zoom - ZOOM_A_SECOND * inputSeconds(), ZOOM_NEAR);
		if (held & zoomKeys & KEY_DDOWN && zoom < ZOOM_FAR) zoom = fminf(zoom + ZOOM_A_SECOND * inputSeconds(), ZOOM_FAR);
		if (held & KEY_CSTICK_UP) cameraTiltBy(TILT_A_SECOND * rotateSeconds());
		if (held & KEY_CSTICK_DOWN) cameraTiltBy(-TILT_A_SECOND * rotateSeconds());
		if (worldMapButtons(down, mx, my)) mx = my = 0;
		if ((mx != 0 || my != 0) && cursorMove(pad) && gameOnBottom) screenCursorEdge(mx, my); // the cursor itself does not need the panel drawn again
		if (bagPressSlot >= 0 && bagByCursor) bagCursorHold(held);
		if (down & KEY_A) {
			if (metroBegin(!gameOnBottom, (int)cursorX, (int)cursorY, true)) {
				// it is followed below
			} else if (gameOnBottom && bagCursorBegin()) {
				// what it is shows when the cursor moves or A is let go
			} else if (gameOnBottom) pressPanel((int)cursorX, (int)cursorY, 400);
			else pressGame((int)cursorX, (int)cursorY, 400);
		}
		if ((down & KEY_Y) && !gameOnBottom) {
			openMenu((int)cursorX, (int)cursorY, 400);
		} else if ((down & KEY_Y) && pageCursorMenu((int)cursorX, (int)cursorY, 400)) {
			// the page has every press, whether or not there was anything to list
		} else if ((down & KEY_Y) && openScreenMenu((int)cursorX, (int)cursorY, 400)) {
			// that was all of it
		} else if ((down & KEY_Y) && openMusicMenu((int)cursorX, (int)cursorY, 400)) {
			// nor is there more here
		} else if (down & KEY_Y) {
			int slot = bagSlotAt((int)cursorX, (int)cursorY, 400);
			int worn = wornSlotAt((int)cursorX, (int)cursorY, 400);
			if (slot >= 0 && bagItemAt(slot) >= 0) {
				buildBagMenu(slot);
				menuOpen = true;
				panelDirty = true;
			} else if (worn >= 0 && wornItemAt(worn) >= 0) {
				buildWornMenu(worn);
				menuOpen = true;
				panelDirty = true;
			}
		}
	}

	if (metroFollow(held, touch)) {
		// nothing else until it is let go
	} else if (speedHeld) {
		speedFollow(held, touch);
	} else if (bagPressSlot >= 0 && bagByCursor) {
		// one thing at a time
	} else if ((down & KEY_TOUCH) && metroBegin(gameOnBottom, touch.px, touch.py, false)) {
		// so is this one, from the next frame on
	} else if (down & KEY_TOUCH) {
		if (gameOnBottom) {
			// Wait to see whether this is a tap or a long press. The choices are fixed now,
			// so they describe what was under the stylus even if an NPC then walks away.
			touchPending = online && !net.inLobby && !rulesPress(touch.px, touch.py) && !hintPress(touch.px, touch.py) && !swapPress(touch.px, touch.py);
			if (touchPending) buildMenu(touch.px, touch.py, 320);
			viewDragBegin(touch.px, touch.py);
			touchStart = nowMs();
		} else if (!worldMapTouchBegin(touch.px, touch.py) && !screenTouchBegin(touch.px, touch.py)) {
			// A bag slot works like the game view: a tap does the top option and a long press shows them all.
			int slot = bagSlotAt(touch.px, touch.py, 320);
			if (slot >= 0 && usingSlot < 0 && bagItemAt(slot) >= 0) {
				buildBagMenu(slot);
				bagByCursor = false;
				bagPressSlot = slot;
				bagPressItem = bagItemAt(slot);
				bagDragging = false;
				bagFarSamples = 0;
				bagStartX = bagTouchX = touch.px;
				bagStartY = bagTouchY = touch.py;
				bagHistoryCount = 0;
				bagHistoryAdd(touch.px, touch.py);
				touchStart = nowMs();
			} else if (wornSlotAt(touch.px, touch.py, 320) >= 0 && wornItemAt(wornSlotAt(touch.px, touch.py, 320)) >= 0) {
				// No dragging here, so this works exactly like the game view.
				buildWornMenu(wornSlotAt(touch.px, touch.py, 320));
				touchPending = true;
				touchStart = nowMs();
			} else if (!panelTipTouchBegin(touch.px, touch.py) && !listTouchBegin(touch.px, touch.py, 320)) {
				pressPanel(touch.px, touch.py, 320);
			}
		}
	} else if (worldMapTouching()) {
		handleWorldMapTouch(held, touch);
	} else if (screenTouching()) {
		handleScreenTouch(held, touch);
	} else if (panelTipTouching()) {
		handlePanelTipTouch(held, touch);
	} else if (listTouching()) {
		handleListTouch(held, touch);
	} else if (bagPressSlot >= 0) {
		handleBagPress(held, touch);
	} else if (viewDragging) {
		viewDragFollow(held, touch);
	} else if (touchPending) {
		if (!(held & KEY_TOUCH)) {
			touchPending = false;
			if (menuEntries[0].kind != ENTRY_CANCEL) runEntry(&menuEntries[0]);
		} else if (viewDragStarts(touch)) {
			touchPending = false;
		} else if ((u32)nowMs() - (u32)touchStart >= LONG_PRESS_MS) {
			touchPending = false;
			groupMenu();
			menuOpen = true;
			panelDirty = true;
		}
	}
}
