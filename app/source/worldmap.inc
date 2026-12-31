// The world map. The server opens it in place of the whole game screen and waits for its close button. Reading it is
// a job for the spare core, and takes a few seconds the first time ever, after which a file on the SD card has it.

#define WORLD_MAP_SCREEN 755
#define WORLD_MAP_CLOSE 3
#define WORLD_MAP_OPEN 66 // the globe by the minimap, on the game screen's own interface
#define WORLD_MAP_FILE "sdmc:/3ds/rs3ds/worldmap.bin"
#define WORLD_MAP_TOP 20
#define WORLD_MAP_H (SCREEN_H - WORLD_MAP_TOP)
#define WORLD_MAP_KEY_W 160
#define WORLD_MAP_KEY_BAR_W 12 // how much of its edge takes hold of the bar
#define WORLD_MAP_KEY_H 16
#define WORLD_MAP_FLASH_MS 4000
#define WORLD_MAP_AT_ONCE 2 // regions unpacked in one redraw

static const struct {
	u8 icon;
	const char* name;
} WORLD_MAP_KEYS[] = {
	{0, "General Store"}, {1, "Sword Shop"}, {2, "Magic Shop"}, {3, "Axe Shop"}, {4, "Helmet Shop"}, {5, "Bank"},
	{6, "Quest Start"}, {7, "Amulet Shop"}, {8, "Mining Site"}, {9, "Furnace"}, {10, "Anvil"}, {11, "Combat Training"},
	{12, "Dungeon"}, {13, "Staff Shop"}, {14, "Platebody Shop"}, {15, "Platelegs shop"}, {16, "Scimitar Shop"}, {17, "Archery Shop"},
	{18, "Shield Shop"}, {19, "Altar"}, {20, "Herbalist"}, {21, "Jewellery Shop"}, {22, "Gem Shop"}, {23, "Crafting Shop"},
	{24, "Candle Shop"}, {25, "Fishing Shop"}, {26, "Fishing Spot"}, {27, "Clothes Shop"}, {28, "Apothecary"}, {29, "Silk Trader"},
	{30, "Kebab Seller"}, {31, "Pub / Bar"}, {32, "Mace Shop"}, {33, "Tannery"}, {34, "Rare Trees"}, {35, "Spinning Wheel"},
	{36, "Food Shop"}, {37, "Cookery Shop"}, {38, "Minigame"}, {39, "Water Source"}, {40, "Cooking Range"}, {41, "Plateskirt Shop"},
	{42, "Pottery Wheel"}, {43, "Windmill"}, {44, "Mining Shop"}, {45, "Chainmail Shop"}, {46, "Silver Shop"}, {47, "Fur Trader"},
	{48, "Spice Shop"}, {49, "Agility Training"}, {50, "Vegetable Store"}, {51, "Slayer Master"}, {52, "Hairdresser"}, {53, "Farming Patch"},
	{54, "Makeover Mage"}, {55, "Guide"}, {56, "Transportation"}, {57, "POH Portal"}, {58, "Farming Shop"}, {59, "Loom"},
	{60, "Brewery"}, {61, "Dairy Churn"}, {63, "Hunter Training"}, {65, "Hunter Store"}, {67, "Estate Agent"}, {68, "Sawmill"},
	{70, "Shortcut"}, {71, "Woodcutting Stump"}, {73, "Sandpit"}, {74, "Achievement Diary"}, {76, "Summoning Obelisk"}, {77, "Summoning Store"},
	{78, "Grand Exchange"}, {92, "Pet Shop"}, {93, "Mini Obelisk"}, {94, "Distractions/Diversions"}, {95, "Fired Up Beacon"}
};
#define WORLD_MAP_KEY_COUNT (int)(sizeof(WORLD_MAP_KEYS) / sizeof(WORLD_MAP_KEYS[0]))

enum { WM_OUT, WM_IN, WM_KEY, WM_FIND, WM_ME, WM_BUTTONS };
static const struct {
	short x, w;
	const char* label;
} WM_BUTTON[WM_BUTTONS] = {{4, 22, "-"}, {70, 22, "+"}, {98, 40, "Key"}, {142, 44, "Find"}, {190, 32, "Me"}};

static WorldMap worldMap;
static bool worldMapHere; // read, and this thread's
static volatile int worldMapProgress;
static int worldMapResult, worldMapProgressSeen;
static u16* worldMapPixels;
static int worldMapZoom = 2, worldMapX, worldMapY; // the tile in the middle
static int worldMapFracX, worldMapFracY; // and how far past it, in map pixels
static bool worldMapStale, worldMapKeyOpen, worldMapPlaced;
static int worldMapKeyScroll, worldMapHighlight = -1;
static u32 worldMapFlashAt, worldMapDrawnAt;
static char worldMapFind[32], worldMapNote[64];
static int worldMapFound = -1;
static int worldMapMarkX, worldMapMarkY; // what a search found, 0 if nothing

static struct {
	bool active, dragged, onKey, onBar;
	int startX, startY, lastX, lastY, farSamples;
} worldMapTouch;

static void worldMapRun(ModelSource* models) {
	worldMapResult = worldmap_open(&worldMap, models->cache, &world.types, world.palette, WORLD_MAP_FILE, &worldMapProgress, &worldMapStop);
}

static bool worldMapOpen(void) {
	return net.rootInterface == WORLD_MAP_SCREEN;
}

static bool worldMapHas(int x, int y) {
	return x >= worldMap.minX * 64 && y >= worldMap.minY * 64 && x < (worldMap.minX + worldMap.columns) * 64 && y < (worldMap.minY + worldMap.rows) * 64;
}

static void worldMapGo(int x, int y) {
	worldMapX = x;
	worldMapY = y;
	worldMapFracX = worldMapFracY = 0;
	worldMapStale = panelDirty = true;
}

static bool worldMapGoToMe(void) {
	int x = net_world_x(&net), y = net_world_y(&net);
	if (!worldMapHas(x, y)) return false;
	worldMapGo(x, y);
	return true;
}

static bool worldMapInUse(void) {
	return worldMapHere || worldMapPixels || worldMapJob.state != JOB_IDLE;
}

static void worldMapFree(void) {
	if (worldMapJob.state == JOB_QUEUED) {
		worldMapStop = 1; // and given up below, in a later frame
		return;
	}
	if (worldMapJob.state == JOB_DONE || worldMapHere) worldmap_close(&worldMap);
	worldMapJob.state = JOB_IDLE;
	worldMapHere = false;
	free(worldMapPixels);
	worldMapPixels = NULL;
	worldMapTouch.active = false;
}

static void updateWorldMap(int width) {
	(void)width;
	if (worldMapJob.state == JOB_DONE) {
		__dmb();
		worldMapJob.state = JOB_IDLE;
		if (worldMapResult == 0) {
			worldMapHere = true;
			worldMapPlaced = false;
		} else worldmap_close(&worldMap);
		panelDirty = true;
	}
	if (!worldMapPixels) {
		worldMapPixels = malloc(sizeof(u16) * 400 * WORLD_MAP_H);
		worldMapResult = 0;
		worldMapKeyOpen = false;
		worldMapHighlight = -1;
		worldMapMarkX = 0;
		worldMapFound = -1;
		worldMapNote[0] = 0;
		panelDirty = true;
	}
	if (!worldMapHere) {
		if (worldMapJob.state == JOB_IDLE && (worldMapResult == 0 || worldMapStop)) {
			worldMapStop = 0;
			worldMapProgress = 0;
			loaderStart(&worldMapJob);
		}
		if (worldMapProgressSeen != worldMapProgress) {
			worldMapProgressSeen = worldMapProgress;
			panelDirty = true;
		}
		return;
	}
	if (!worldMapPlaced) {
		worldMapPlaced = true;
		if (!worldMapGoToMe()) {
			worldMapGo(worldMap.startX, worldMap.startY);
			snprintf(worldMapNote, sizeof(worldMapNote), "Where you are is not on this map.");
		}
	}
	u32 now = (u32)nowMs();
	bool flashing = worldMapHighlight >= 0;
	if ((flashing || worldMapMarkX) && now - worldMapFlashAt > WORLD_MAP_FLASH_MS) {
		worldMapHighlight = -1;
		worldMapMarkX = 0;
		worldMapStale = panelDirty = true;
	} else if (now - worldMapDrawnAt >= 100) {
		if (flashing) worldMapStale = panelDirty = true;
		else if (now / 400 != worldMapDrawnAt / 400) panelDirty = true; // the player's mark blinks
	}
	if (worldMapStale) panelDirty = true;
}

static int worldMapLeft(int width) {
	return worldmap_pixel_x(&worldMap, worldMapX, worldMapZoom) + worldMapFracX - width / 2;
}

static int worldMapUp(void) {
	return worldmap_pixel_y(&worldMap, worldMapY, worldMapZoom) + worldMapFracY - WORLD_MAP_H / 2;
}

static void worldMapPan(int dx, int dy) {
	if (!worldMapHere) return;
	int middleX = worldmap_pixel_x(&worldMap, worldMapX, worldMapZoom) + worldMapFracX + dx, middleY = worldmap_pixel_y(&worldMap, worldMapY, worldMapZoom) + worldMapFracY + dy;
	int x = worldmap_tile_x(&worldMap, middleX, worldMapZoom), y = worldmap_tile_y(&worldMap, middleY, worldMapZoom);
	if (!worldMapHas(x, worldMapY)) x = worldMapX, middleX = worldmap_pixel_x(&worldMap, x, worldMapZoom);
	if (!worldMapHas(worldMapX, y)) y = worldMapY, middleY = worldmap_pixel_y(&worldMap, y, worldMapZoom);
	worldMapX = x;
	worldMapY = y;
	worldMapFracX = middleX - worldmap_pixel_x(&worldMap, x, worldMapZoom);
	worldMapFracY = middleY - worldmap_pixel_y(&worldMap, y, worldMapZoom);
	worldMapStale = panelDirty = true;
}

static void worldMapSetZoom(int zoom) {
	if (zoom < 0 || zoom >= WORLDMAP_ZOOMS || zoom == worldMapZoom) return;
	worldMapZoom = zoom;
	worldMapFracX = worldMapFracY = 0;
	worldMapStale = panelDirty = true;
}

static bool worldMapHasText(const char* in, const char* text) {
	size_t length = strlen(text);
	for (; *in; in++) if (strncasecmp(in, text, length) == 0) return true;
	return false;
}

// Asking for the same name again goes on to the next place that has it.
static void worldMapSearch(void) {
	char text[32];
	panelDirty = true;
	worldMapStale = true;
	if (!askForText("Place to find", text, sizeof(text), 30)) return;
	if (strcasecmp(text, worldMapFind) != 0) worldMapFound = -1;
	snprintf(worldMapFind, sizeof(worldMapFind), "%s", text);
	for (int i = 1; i <= worldMap.labelCount; i++) {
		int at = (worldMapFound + i) % worldMap.labelCount;
		char name[64];
		plainText(worldMap.labels[at].name, name, sizeof(name));
		if (!worldMap.labels[at].place || !worldMapHasText(name, text)) continue;
		worldMapFound = at;
		worldMapGo(worldMap.labels[at].x, worldMap.labels[at].y);
		worldMapMarkX = worldMapX;
		worldMapMarkY = worldMapY;
		worldMapFlashAt = (u32)nowMs();
		snprintf(worldMapNote, sizeof(worldMapNote), "%s", name);
		return;
	}
	snprintf(worldMapNote, sizeof(worldMapNote), "No place has \"%s\" in its name.", text);
}

static void drawWorldMapLabels(u8* fb, int width) {
	int left = worldMapLeft(width), up = worldMapUp();
	const GameFont* big = fontById(584);
	for (int i = 0; i < worldMap.labelCount; i++) {
		const MapLabel* l = &worldMap.labels[i];
		int x = worldmap_pixel_x(&worldMap, l->x, worldMapZoom) - left, y = worldmap_pixel_y(&worldMap, l->y, worldMapZoom) - up + WORLD_MAP_TOP;
		if (!l->shown || x < -100 || x > width + 100 || y < WORLD_MAP_TOP - 40 || y > SCREEN_H + 40) continue;
		const GameFont* f = l->size == 0 ? &smallFont : l->size == 1 || !big ? &overheadFont : big;
		int lines = 1, step = f->lineHeight;
		for (const char* at = l->name; (at = strstr(at, "<br>")) != NULL; at += 4) lines++;
		const char* at = l->name;
		for (int n = 0; at && n < lines; n++) {
			const char* end = strstr(at, "<br>");
			char line[64];
			snprintf(line, sizeof(line), "%.*s", end ? (int)(end - at) : 63, at);
			int top = y - lines * step / 2 + n * step, from = x - font_width(f, line) / 2;
			drawPlainFont(fb, width, f, line, from - 1, top, 0, 0, 0);
			drawPlainFont(fb, width, f, line, from, top - 1, 0, 0, 0);
			drawFontText(fb, width, f, line, from, top, (u8)(l->colour >> 16), (u8)(l->colour >> 8), (u8)l->colour);
			at = end ? end + 4 : NULL;
		}
	}
}

static int worldMapKeyTotal(void) {
	return WORLD_MAP_KEY_COUNT * WORLD_MAP_KEY_H;
}

static ScrollBar worldMapKeyBar(void) {
	return (ScrollBar){WORLD_MAP_TOP, WORLD_MAP_H, WORLD_MAP_H * WORLD_MAP_H / worldMapKeyTotal(), worldMapKeyTotal() - WORLD_MAP_H};
}

static void drawWorldMapKey(u8* fb, int width) {
	skinPanel(fb, width, 0, WORLD_MAP_TOP, WORLD_MAP_KEY_W, WORLD_MAP_H);
	for (int i = 0; i < WORLD_MAP_KEY_COUNT; i++) {
		int y = WORLD_MAP_TOP + i * WORLD_MAP_KEY_H - worldMapKeyScroll, icon = WORLD_MAP_KEYS[i].icon;
		if (y <= WORLD_MAP_TOP - WORLD_MAP_KEY_H || y >= SCREEN_H) continue;
		if (icon == worldMapHighlight) skinCell(fb, width, 0, y, WORLD_MAP_KEY_W, WORLD_MAP_KEY_H, SKIN_LIT);
		if (icon < worldMap.iconCount) drawSprite(fb, width, &worldMap.icons[icon], 3, y);
		drawFitted(fb, width, &smallFont, WORLD_MAP_KEYS[i].name, 21, y + 2, WORLD_MAP_KEY_W - 27, 255, 255, 255);
	}
	const ScrollBar b = worldMapKeyBar();
	fillRect(fb, width, WORLD_MAP_KEY_W - 4, WORLD_MAP_TOP, 4, WORLD_MAP_H, 40, 34, 26);
	fillRect(fb, width, WORLD_MAP_KEY_W - 4, barPlace(&b, worldMapKeyScroll), 4, b.thumb, 170, 150, 110);
}

static void drawWorldMapMark(u8* fb, int width, int tileX, int tileY, u8 r, u8 g, u8 b) {
	int x = worldmap_pixel_x(&worldMap, tileX, worldMapZoom) - worldMapLeft(width), y = worldmap_pixel_y(&worldMap, tileY, worldMapZoom) - worldMapUp() + WORLD_MAP_TOP;
	fillRect(fb, width, x - 4, y - 4, 9, 9, 0, 0, 0);
	fillRect(fb, width, x - 3, y - 3, 7, 7, r, g, b);
}

static void drawWorldMap(u8* fb, int width) {
	if (!worldMapHere || !worldMapPixels) {
		char text[64];
		if (worldMapResult && !worldMapStop) snprintf(text, sizeof(text), "The world map could not be read (%d).", worldMapResult);
		else snprintf(text, sizeof(text), "Unfolding the map... %d%%", worldMapProgress);
		drawCentred(fb, width, &smallFont, text, width / 2, 110, 255, 255, 255);
		drawPageHead(fb, width, "World Map");
		return;
	}
	static int widthSeen;
	if (worldMapStale || widthSeen != width) {
		int glow = 60 + (int)(sinf((float)((u32)nowMs() % 800) * (float)M_PI / 400.0f) * 50.0f);
		widthSeen = width;
		worldMapStale = worldmap_draw(&worldMap, worldMapPixels, width, WORLD_MAP_H, worldMapLeft(width), worldMapUp(), worldMapZoom, WORLD_MAP_AT_ONCE, worldMapHighlight, glow, cs2_get_varbit, net.varps) > 0;
	}
	worldMapDrawnAt = (u32)nowMs();
	for (int x = 0; x < width; x++) {
		const u16* from = worldMapPixels + (WORLD_MAP_H - 1) * width + x;
		u8* to = fb + x * SCREEN_H * 3;
		for (int y = 0; y < WORLD_MAP_H; y++, from -= width, to += 3) {
			to[0] = (u8)(*from << 3);
			to[1] = (u8)(*from >> 3 & 0xFC);
			to[2] = (u8)(*from >> 8 & 0xF8);
		}
	}
	drawWorldMapLabels(fb, width);
	if (worldMapHas(net_world_x(&net), net_world_y(&net)) && worldMapDrawnAt / 400 % 3) drawWorldMapMark(fb, width, net_world_x(&net), net_world_y(&net), 255, 255, 255);
	if (worldMapMarkX && worldMapDrawnAt / 200 % 2) drawWorldMapMark(fb, width, worldMapMarkX, worldMapMarkY, 255, 60, 40);
	if (worldMapKeyOpen) drawWorldMapKey(fb, width);
	if (worldMapNote[0]) {
		skinShade(fb, width, worldMapKeyOpen ? WORLD_MAP_KEY_W : 0, SCREEN_H - 15, width, 15);
		drawFontText(fb, width, &smallFont, worldMapNote, worldMapKeyOpen ? WORLD_MAP_KEY_W + 4 : 6, SCREEN_H - 13, 255, 255, 255);
	}
	skinPanel(fb, width, 0, 0, width, WORLD_MAP_TOP);
	for (int i = 0; i < WM_BUTTONS; i++) drawBoxButton(fb, width, WM_BUTTON[i].x, 2, WM_BUTTON[i].w, 16, WM_BUTTON[i].label, i == WM_KEY && worldMapKeyOpen);
	char percent[8];
	snprintf(percent, sizeof(percent), "%d%%", WORLDMAP_PERCENTS[worldMapZoom]);
	drawCentred(fb, width, &smallFont, percent, 48, 4, 255, 200, 60);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
}

static void pressWorldMap(int x, int y, int width) {
	(void)width;
	if (!worldMapHere) return;
	if (y >= WORLD_MAP_TOP) {
		if (!worldMapKeyOpen || x >= WORLD_MAP_KEY_W) return;
		int row = (y - WORLD_MAP_TOP + worldMapKeyScroll) / WORLD_MAP_KEY_H;
		if (row < 0 || row >= WORLD_MAP_KEY_COUNT) return;
		worldMapHighlight = worldMapHighlight == WORLD_MAP_KEYS[row].icon ? -1 : WORLD_MAP_KEYS[row].icon;
		worldMapFlashAt = (u32)nowMs();
		worldMapStale = panelDirty = true;
		return;
	}
	for (int i = 0; i < WM_BUTTONS; i++) {
		if (x < WM_BUTTON[i].x || x >= WM_BUTTON[i].x + WM_BUTTON[i].w) continue;
		panelDirty = true;
		worldMapNote[0] = 0;
		if (i == WM_OUT) worldMapSetZoom(worldMapZoom - 1);
		else if (i == WM_IN) worldMapSetZoom(worldMapZoom + 1);
		else if (i == WM_KEY) worldMapKeyOpen = !worldMapKeyOpen;
		else if (i == WM_FIND) worldMapSearch();
		else if (!worldMapGoToMe()) snprintf(worldMapNote, sizeof(worldMapNote), "Where you are is not on this map.");
	}
}

static bool worldMapShows(void) {
	return pageKind == PAGE_MAP && mapVisible() && !dialogActive();
}

static void worldMapScrollKey(int dy) {
	scrollList(&worldMapKeyScroll, worldMapKeyScroll + dy, WORLD_MAP_H, worldMapKeyTotal());
}

static bool worldMapTouchBegin(int x, int y) {
	if (!worldMapShows() || y < WORLD_MAP_TOP) return false;
	worldMapTouch.active = true;
	worldMapTouch.dragged = false;
	worldMapTouch.onKey = worldMapKeyOpen && x < WORLD_MAP_KEY_W;
	worldMapTouch.startX = worldMapTouch.lastX = x;
	worldMapTouch.startY = worldMapTouch.lastY = y;
	worldMapTouch.farSamples = 0;
	worldMapTouch.onBar = worldMapTouch.onKey && x >= WORLD_MAP_KEY_W - WORLD_MAP_KEY_BAR_W;
	if (worldMapTouch.onBar) {
		const ScrollBar b = worldMapKeyBar();
		worldMapTouch.dragged = true; // so that nothing is pressed when it lifts
		worldMapScrollKey(barBegin(&b, y, worldMapKeyScroll) - worldMapKeyScroll);
	}
	return true;
}

static bool worldMapTouching(void) {
	return worldMapTouch.active;
}

static void handleWorldMapTouch(u32 held, touchPosition touch) {
	if (!worldMapShows() || !(held & KEY_TOUCH)) {
		worldMapTouch.active = false;
		if (worldMapShows() && !worldMapTouch.dragged) pressWorldMap(worldMapTouch.startX, worldMapTouch.startY, 320);
		return;
	}
	if (touch.px == 0 && touch.py == 0) return; // an empty sample is noise, as with the bag
	if (worldMapTouch.onBar) {
		const ScrollBar b = worldMapKeyBar();
		worldMapScrollKey(barFollow(&b, touch.py, worldMapKeyScroll) - worldMapKeyScroll);
		return;
	}
	bool far = abs(touch.px - worldMapTouch.startX) >= SCROLL_DRAG_PIXELS || abs(touch.py - worldMapTouch.startY) >= SCROLL_DRAG_PIXELS;
	worldMapTouch.farSamples = far ? worldMapTouch.farSamples + 1 : 0;
	if (worldMapTouch.farSamples >= 2) worldMapTouch.dragged = true;
	if (!worldMapTouch.dragged) return;
	if (worldMapTouch.onKey) worldMapScrollKey(worldMapTouch.lastY - touch.py);
	else worldMapPan(worldMapTouch.lastX - touch.px, worldMapTouch.lastY - touch.py);
	worldMapTouch.lastX = touch.px;
	worldMapTouch.lastY = touch.py;
}

// The buttons while the map is open: the pad moves it, or the edge of the screen does under the cursor, and up and
// down on the cross zoom. Returns whether the pad is spoken for.
static bool worldMapButtons(u32 down, float mx, float my) {
	if (!worldMapShows() || !worldMapHere) return false;
	if (down & (KEY_DUP | KEY_R)) worldMapSetZoom(worldMapZoom + 1);
	if (down & (KEY_DDOWN | KEY_L)) worldMapSetZoom(worldMapZoom - 1);
	bool pushed = mx != 0 || my != 0;
	if (!gameOnBottom) {
		if (pushed) worldMapPan((int)(mx * 8.0f), (int)(-my * 8.0f));
		return true;
	}
	int dx = cursorX <= 0 && mx < 0 ? -6 : cursorX >= 399 && mx > 0 ? 6 : 0, dy = cursorY <= 0 && my > 0 ? -6 : cursorY >= 239 && my < 0 ? 6 : 0;
	if (pushed && dy && worldMapKeyOpen && cursorX < WORLD_MAP_KEY_W) worldMapScrollKey(dy);
	else if (pushed && (dx || dy)) worldMapPan(dx, dy);
	return false;
}

static void closeWorldMap(void) {
	net_button(&net, WORLD_MAP_SCREEN, WORLD_MAP_CLOSE);
	actionsSent++;
}

static void pressWorldMapOpen(void) {
	net_button(&net, 548, WORLD_MAP_OPEN);
	actionsSent++;
}
