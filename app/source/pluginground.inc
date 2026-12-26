// ---- Ground Items, after GroundItems by downthecrop, who thanks Chisato for its beginnings ----
// Names over what lies on the ground, coloured by what it is worth. Only the nearest piles have them, and only the best
// few of each, since the screen is small and so is the room for what is drawn over the game.

#define GROUND_MARKS_FILE AUTOTEST_DIR "grounditems.txt"
#define GROUND_MARKS 64
#define GROUND_PILES 32  // looked at
#define GROUND_LINES 3   // of a pile
#define GROUND_LABELS 10 // lines on the screen
#define GROUND_KINDS 48  // told apart in one pile
#define GROUND_ROOM 6500 // of the overlay, at the most

typedef struct {
	u8 x, y, count;
	struct { char text[60]; u32 rgb; int w, verts; } lines[GROUND_LINES + 1];
} GroundName;

static u32* groundPrices; // pairs of an item and its price, by item
static int groundPriceCount;
static int groundTagged[GROUND_MARKS], groundHidden[GROUND_MARKS], groundTaggedCount, groundHiddenCount;
static GroundName groundNames[GROUND_PILES];
static int groundNameCount, groundShown;
static bool groundNamesStale = true;
static int groundLeast = 0; // what is worth less has no name

static int groundBase(int id) { // a note stands for its item
	const ObjDef* d = itemDef(id);
	return d && d->certTemplate != -1 && d->certLink >= 0 ? d->certLink : id;
}

static long groundPrice(int id) {
	int low = 0, high = groundPriceCount - 1;
	while (low <= high) {
		int middle = (low + high) / 2;
		if (groundPrices[middle * 2] == (u32)id) return (long)groundPrices[middle * 2 + 1];
		if (groundPrices[middle * 2] < (u32)id) low = middle + 1;
		else high = middle - 1;
	}
	return 0;
}

// ---- tagged and hidden ----

static int groundFind(const int* list, int count, int id) {
	for (int i = 0; i < count; i++) if (list[i] == id) return i;
	return -1;
}

static void groundMarksLoad(void) {
	FILE* f = fopen(GROUND_MARKS_FILE, "r");
	char kind;
	int id;
	groundTaggedCount = groundHiddenCount = groundLeast = 0;
	while (f && fscanf(f, " %c %d", &kind, &id) == 2) {
		if (kind == 't' && groundTaggedCount < GROUND_MARKS) groundTagged[groundTaggedCount++] = id;
		if (kind == 'm' && id >= 0) groundLeast = id;
		if (kind == 'h' && groundHiddenCount < GROUND_MARKS) groundHidden[groundHiddenCount++] = id;
	}
	if (f) fclose(f);
}

static void groundMarksSave(void) {
	FILE* f = fopen(GROUND_MARKS_FILE, "w");
	if (!f) return;
	fprintf(f, "m %d\n", groundLeast);
	for (int i = 0; i < groundTaggedCount; i++) fprintf(f, "t %d\n", groundTagged[i]);
	for (int i = 0; i < groundHiddenCount; i++) fprintf(f, "h %d\n", groundHidden[i]);
	fclose(f);
}

static bool groundMarkSet(int* list, int* count, int id, bool on) {
	int at = groundFind(list, *count, id);
	if (on == (at >= 0)) return true;
	if (!on) list[at] = list[--*count];
	else if (*count < GROUND_MARKS) list[(*count)++] = id;
	else return false;
	return true;
}

// Turns one of the two on or off for an item. It cannot be both.
static void groundMark(int id, bool hide) {
	id = groundBase(id);
	int* list = hide ? groundHidden : groundTagged;
	int* count = hide ? &groundHiddenCount : &groundTaggedCount;
	bool on = groundFind(list, *count, id) < 0;
	if (!groundMarkSet(list, count, id, on)) {
		net_say(&net, hide ? "You cannot hide any more items." : "You cannot tag any more items.");
		return;
	}
	if (on) groundMarkSet(hide ? groundTagged : groundHidden, hide ? &groundTaggedCount : &groundHiddenCount, id, false);
	groundNamesStale = true;
	groundMarksSave();
}

static void addGroundMarks(int id, const char* name, int limit) {
	if (!prefs[PREF_GROUND] || menuCount + 2 > limit) return;
	for (int i = 0; i < menuCount; i++) if (menuEntries[i].kind == ENTRY_GROUND_TAG && menuEntries[i].object == id) return;
	int base = groundBase(id);
	addEntry(ENTRY_GROUND_TAG, id, 0, 0, 0, groundFind(groundTagged, groundTaggedCount, base) >= 0 ? "Untag" : "Tag", name);
	addEntry(ENTRY_GROUND_HIDE, id, 0, 0, 0, groundFind(groundHidden, groundHiddenCount, base) >= 0 ? "Unhide" : "Hide", name);
}

// From its settings.
static void groundMarksClear(void) {
	groundTaggedCount = groundHiddenCount = 0;
	groundNamesStale = true;
	groundMarksSave();
}

static int groundLines(void) { // of one pile
	return GROUND_LINES - prefs[PREF_GROUND_LINES] % GROUND_LINES;
}

static int groundLabels(void) {
	return prefs[PREF_GROUND_MANY] == 1 ? 6 : prefs[PREF_GROUND_MANY] == 2 ? 4 : GROUND_LABELS;
}

// ---- the names ----

static void groundNumber(char* out, size_t size, long long n) {
	if (n < 10000) {
		xpNumber(out, size, n);
		return;
	}
	long long tenths = n / (n >= 1000000 ? 100000 : 100);
	char kind = n >= 1000000 ? 'M' : 'K';
	if (tenths % 10) snprintf(out, size, "%lld.%lld%c", tenths / 10, tenths % 10, kind);
	else snprintf(out, size, "%lld%c", tenths / 10, kind);
}

static int smallTextVerts(const char* text) {
	int blocks = 0;
	for (const u8* c = (const u8*)text; *c; c++) blocks += (int)(smallBlocks.blocks ? smallBlocks.first[*c + 1] - smallBlocks.first[*c] : smallFont.first[*c + 1] - smallFont.first[*c]);
	return blocks * 12; // with the black copy behind
}

static void groundLine(GroundName* g, const char* text, u32 rgb) {
	int at = g->count++;
	snprintf(g->lines[at].text, sizeof(g->lines[at].text), "%s", text);
	g->lines[at].rgb = rgb;
	g->lines[at].w = font_width(&smallFont, g->lines[at].text);
	g->lines[at].verts = smallTextVerts(g->lines[at].text);
}

// The best of what lies in one place. Nothing if all of it is hidden or worth too little.
static void groundNamePile(const GroundPile* p, GroundName* out) {
	static struct { int id; bool tagged; long long amount, worth; } kinds[GROUND_KINDS];
	int count = 0;
	out->x = p->x;
	out->y = p->y;
	out->count = 0;
	for (int i = 0; i < net.groundCount; i++) {
		const NetGround* g = &net.ground[i];
		if (g->x != p->x || g->y != p->y || g->plane != net.plane || !itemHere(g->id) || !itemDef(g->id)) continue;
		int k = 0;
		while (k < count && kinds[k].id != g->id) k++;
		if (k == GROUND_KINDS) continue;
		if (k == count) {
			kinds[count++].id = g->id;
			kinds[k].amount = 0;
		}
		kinds[k].amount += g->amount;
	}
	int kept = 0;
	for (int k = 0; k < count; k++) {
		int id = kinds[k].id, base = groundBase(id);
		long long amount = kinds[k].amount, alch = ((long long)itemDef(id)->cost * 6 + 5) / 10, price = groundPrice(base);
		if (id == 995) alch = price = 1;
		int which = prefs[PREF_GROUND_PRICE];
		long long worth = amount * (which == 0 ? price > 0 ? price : alch : which == 1 ? alch : price > alch ? price : alch);
		bool tagged = groundFind(groundTagged, groundTaggedCount, base) >= 0;
		if (!tagged && (worth < groundLeast || groundFind(groundHidden, groundHiddenCount, base) >= 0)) continue;
		int at = kept++;
		for (; at > 0 && (tagged > kinds[at - 1].tagged || (tagged == kinds[at - 1].tagged && worth > kinds[at - 1].worth)); at--) kinds[at] = kinds[at - 1];
		kinds[at].id = id;
		kinds[at].tagged = tagged;
		kinds[at].amount = amount;
		kinds[at].worth = worth;
	}
	for (int k = 0; k < kept && k < groundLines(); k++) {
		char text[96], amount[28] = "", price[32] = "", number[24];
		long long worth = kinds[k].worth;
		const ObjDef* d = itemDef(kinds[k].id);
		if (kinds[k].amount > 1) {
			groundNumber(number, sizeof(number), kinds[k].amount);
			snprintf(amount, sizeof(amount), " (%s)", number);
		}
		if (prefs[PREF_GROUND_PRICE] < 2 && kinds[k].id != 995 && worth > 0) {
			groundNumber(number, sizeof(number), worth);
			snprintf(price, sizeof(price), " (%s gp)", number);
		}
		snprintf(text, sizeof(text), "%.26s%s%s", d->name ? d->name : "Item", amount, price);
		groundLine(out, text, kinds[k].tagged ? 0xCC66FF : worth < 5000 ? 0xFFFFFF : worth < 20000 ? 0x66B2FF : worth < 50000 ? 0x99FF99 : worth < 100000 ? 0xFF9600 : 0xFF66B2);
	}
	if (kept > groundLines()) {
		char more[24];
		snprintf(more, sizeof(more), "+%d more", kept - groundLines());
		groundLine(out, more, 0xB0B0B0);
	}
}

// Only when something about it has changed.
static void groundNamesUpdate(void) {
	static long version = -1;
	static bool whole = false; // all that lies there was known, so nothing is left to come in
	static int wasX, wasY, wasPlane, wasPiles, wasPrice, wasLeast;
	static u16 far[GROUND_SHOWN_MAX];
	static u8 order[GROUND_SHOWN_MAX];
	if (!groundNamesStale && whole && version == net.groundVersion && wasX == net.localX && wasY == net.localY && wasPlane == net.plane && wasPiles == groundPileCount
		&& wasPrice == prefs[PREF_GROUND_PRICE] && wasLeast == groundLeast) return;
	version = net.groundVersion;
	whole = groundSeen == version;
	wasX = net.localX;
	wasY = net.localY;
	wasPlane = net.plane;
	wasPiles = groundPileCount;
	wasPrice = prefs[PREF_GROUND_PRICE];
	wasLeast = groundLeast;
	groundNamesStale = false;
	for (int i = 0; i < groundPileCount; i++) {
		int dx = groundPiles[i].x - net.localX, dy = groundPiles[i].y - net.localY, at = i;
		far[i] = (u16)(dx * dx + dy * dy);
		for (; at > 0 && far[order[at - 1]] > far[i]; at--) order[at] = order[at - 1];
		order[at] = (u8)i;
	}
	groundNameCount = 0;
	for (int i = 0; i < groundPileCount && groundNameCount < GROUND_PILES; i++) {
		groundNamePile(&groundPiles[order[i]], &groundNames[groundNameCount]);
		if (groundNames[groundNameCount].count) groundNameCount++;
	}
}

// The first thing put over the game, so that all else is in front. It gets the room that the rest left last time.
static void putGroundNames(int width) {
	static NetNpc spot; // only for where it is
	static struct { int left, top, right, bottom; } taken[GROUND_PILES];
	int begin = overlayVerts, count = 0, room = overlayMost - groundOthers - nameVerts - 600;
	groundShown = groundVerts = 0;
	if (!prefs[PREF_GROUND] || !mapVisible()) return;
	groundNamesUpdate();
	if (room > GROUND_ROOM) room = GROUND_ROOM;
	const int line = smallFont.lineHeight;
	for (int i = 0; i < groundNameCount; i++) {
		const GroundName* g = &groundNames[i];
		int x, y, w = 0, verts = 0;
		spot.viewX = g->x + 0.5f;
		spot.viewY = g->y + 0.5f;
		if (!projectAbove(&spot, 0.5f, width, &x, &y) || x < 0 || x >= width) continue;
		for (int k = 0; k < g->count; k++) {
			if (g->lines[k].w > w) w = g->lines[k].w;
			verts += g->lines[k].verts;
		}
		if (groundShown + g->count > groundLabels() + 1 || overlayVerts - begin + verts > room) break; // those further off have to wait
		int left = x - w / 2, h = g->count * line, top = y - h;
		if (left + w > width - 2) left = width - 2 - w;
		if (left < 2) left = 2;
		for (int k = 0; k < count; k++) { // above the names of one that is nearer
			if (left >= taken[k].right || left + w <= taken[k].left || top >= taken[k].bottom || top + h <= taken[k].top) continue;
			top = taken[k].top - h;
			k = -1;
		}
		if (top < 0 || cornerTaken(left + w, top, width) || top < y - h - 3 * line / 2) continue; // too far from what it is about
		taken[count].left = left - 3;
		taken[count].right = left + w + 3;
		taken[count].top = top;
		taken[count++].bottom = top + h;
		for (int k = 0; k < g->count; k++) {
			u32 rgb = g->lines[k].rgb;
			putText(&smallFont, g->lines[k].text, left + (w - g->lines[k].w) / 2, top + k * line, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
		}
		groundShown += g->count;
	}
	groundVerts = overlayVerts - begin;
}
