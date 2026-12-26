// The interface panel, drawn in software on whichever screen is not showing the game.

enum { WIDGET_NONE, WIDGET_PLAY, WIDGET_RUN, WIDGET_SWAP, WIDGET_TAB_MAP, WIDGET_TAB_CHAT, WIDGET_LOGOUT, WIDGET_SOCIAL_ADD, WIDGET_SOCIAL_DEL, WIDGET_SOCIAL_MSG, WIDGET_CHAT_SAY, WIDGET_CHAT_PRIVATE, WIDGET_CHAT_QUICK, WIDGET_FILTER0, WIDGET_FILTER_END = WIDGET_FILTER0 + 3, WIDGET_REPORT, WIDGET_CLAN_SETUP, WIDGET_CLAN_KICK, WIDGET_CLAN_LOOT, WIDGET_WORLD_MAP, WIDGET_CONTROLS, WIDGET_HOUSE, WIDGET_GRAPHICS, WIDGET_AUDIO, WIDGET_WORN_STATS, WIDGET_WORN_DEATH, WIDGET_OPTION0, WIDGET_OPTION_END = WIDGET_OPTION0 + 3, WIDGET_TAB0 };

// The tabs of the original interface: seven along the top and seven along the bottom.
enum { TAB_COMBAT, TAB_STATS, TAB_QUESTS, TAB_BAG, TAB_WORN, TAB_PRAYER, TAB_MAGIC,
	TAB_SUMMONING, TAB_FRIENDS, TAB_IGNORE, TAB_CLAN, TAB_OPTIONS, TAB_EMOTES, TAB_MUSIC, TAB_COUNT, TAB_MAP = TAB_COUNT, TAB_CHAT };
#define WIDGET_TAB_BAG (WIDGET_TAB0 + TAB_BAG)
#define WIDGET_TAB_OPTIONS (WIDGET_TAB0 + TAB_OPTIONS)
static int panelTab = TAB_MAP;

typedef struct {
	int x, y, w, h, id;
	char label[16];
} Widget;

#define MAX_WIDGETS 32
#define SCREEN_H 240
#define MAP_CENTRE_X 88
#define MAP_CENTRE_Y 120
#define MAP_RADIUS 80
#define COMPASS_X 21
#define COMPASS_Y 55
#define COMPASS_RADIUS 16
#define TAB_BAR_W 249
#define TAB_BAR_H 37
#define CONTENT_TOP TAB_BAR_H
#define CONTENT_BOTTOM (240 - TAB_BAR_H)
#define MAP_PIXELS_PER_TILE 4.0f

static int screenWidth(gfxScreen_t screen) {
	return screen == GFX_TOP ? 400 : 320;
}

static gfxScreen_t gameScreen(void) {
	return gameOnBottom ? GFX_BOTTOM : GFX_TOP;
}

static gfxScreen_t panelScreen(void) {
	return gameOnBottom ? GFX_TOP : GFX_BOTTOM;
}

static bool mapVisible(void) {
	return online && !net.inLobby;
}

// A point on the panel relative to the map centre, turned into tiles east and north of the player.
static void mapPointToTiles(int px, int py, float* east, float* north) {
	float c = cosf(yaw), s = sinf(yaw);
	*east = (px * c + py * s) / MAP_PIXELS_PER_TILE;
	*north = (px * s - py * c) / MAP_PIXELS_PER_TILE;
}

static void tilesToMapPoint(float east, float north, int* px, int* py) {
	float c = cosf(yaw), s = sinf(yaw);
	*px = (int)((east * c + north * s) * MAP_PIXELS_PER_TILE);
	*py = (int)((east * s - north * c) * MAP_PIXELS_PER_TILE);
}

// Where each tab sits on its bar, from interface 548. x is relative to the bar, and the bottom bar starts 3 pixels further right.
typedef struct {
	int x, w, stone, iconX, iconY, icon;
	const char* name;
} TabPlace;

static const TabPlace TAB_PLACES[TAB_COUNT] = {
	{6, 38, 1026, 13, 1, 168, "Combat Styles"}, {44, 33, 1030, 44, 0, 898, "Stats"}, {77, 33, 1030, 79, 1, 899, "Quest List"},
	{110, 33, 1030, 111, -1, 900, "Inventory"}, {143, 33, 1030, 143, 2, 901, "Worn Equipment"}, {176, 33, 1030, 176, 0, 902, "Prayer List"},
	{209, 38, 1027, 210, 1, 903, "Magic Spellbook"},
	{3, 38, 1028, 6, 1, 1242, "Follower Details"}, {41, 33, 1030, 42, 2, 904, "Friends List"}, {74, 33, 1030, 75, 2, 905, "Ignore List"},
	{107, 33, 1030, 107, 2, 1241, "Clan Chat"}, {140, 33, 1030, 142, 1, 907, "Options"}, {173, 33, 1030, 175, 3, 908, "Emotes"},
	{206, 38, 1029, 208, 3, 909, "Music Player"},
};

// The settings of the original that mean something here, which its mouse ones do not.
static const struct {
	int component, varp, onValue;
	const char* name;
} OPTION_ROWS[3] = {{4, 171, 0, "Effects"}, {5, 287, 1, "Split chat"}, {7, 427, 1, "Accept aid"}};

#define VARP_RUN 173

#define TAB_PARENT(tab) (548 << 16 | (83 + (tab)))
#define TAB_FLASH_VARBIT 3756 // the server points at a tab with this, one more than its number
#define TAB_FLASH_MS 400

// The part of the original's window that is a tab's stone. Its icon is seven further on.
static int tabComponent(int tab) {
	return tab < 7 ? 38 + tab : 13 + tab;
}

// What belongs in each tab, or -1 where the page here shows whatever the server puts there.
static bool tabStrange(int tab, int id) {
	static const s16 OWN[TAB_COUNT] = {-1, 320, 274, 149, 387, 271, -1, 662, 550, 551, 589, 261, 464, 187};
	return tab >= 0 && tab < TAB_COUNT && id != -1 && OWN[tab] != -1 && id != OWN[tab] && !(tab == TAB_QUESTS && id == 259);
}

// Something the server put in a tab in place of what belongs there, which is shown as any other screen is.
static const NetSub* tabStrangeSub(int tab) {
	for (int i = 0; i < net.subCount && tab < TAB_COUNT; i++) if (net.subs[i].parent == TAB_PARENT(tab)) return tabStrange(tab, net.subs[i].id) ? &net.subs[i] : NULL;
	return NULL;
}

// The server can take what is in a tab away. The follower's says so itself.
static bool tabEmpty(int tab) {
	if (tab >= TAB_COUNT) return false;
	int id = net_open_interface(&net, TAB_PARENT(tab));
	return tabStrange(tab, id) || (id == -1 && tab != TAB_SUMMONING);
}

static int tabFlashValue = 0; // what the server last pointed at
static bool tabFlashAnswered = false; // that tab has been opened since

// Whether a tab is to flash. The tutorial goes on pointing at some for many steps after they were opened, and says the
// same again in between, so opening one ends it until the server points at another.
static bool tabFlashing(int tab) {
	int value = cs2_get_varbit(TAB_FLASH_VARBIT);
	return value == tab + 1 && !(tabFlashAnswered && value == tabFlashValue);
}

static bool tabFlashOff(int tab) {
	return tabFlashing(tab) && (u32)nowMs() / TAB_FLASH_MS % 2;
}

// The tutorial hands the tabs out one by one. Those still to come are not there at all.
static bool tabToCome(int tab) {
	if (tab < 0 || tab >= TAB_COUNT || !net_on_tutorial_island(&net)) return false;
	return net_open_interface(&net, TAB_PARENT(tab)) == -1 && cs2_get_varbit(TAB_FLASH_VARBIT) != tab + 1;
}

static bool optionOn(int row) {
	return net.varps[OPTION_ROWS[row].varp] == OPTION_ROWS[row].onValue;
}

// The welcome screen's button, which updatelog.inc draws.
#define WELCOME_PLAY_W 160
#define WELCOME_PLAY_H 44
#define WELCOME_PLAY_X 80
#define WELCOME_PLAY_Y 186
#define WELCOME_DAYS_MOST 10000

static int panelLayout(int width, Widget* out) {
	int n = 0;
	if (online && net.inLobby) {
		out[n++] = (Widget){WELCOME_PLAY_X, WELCOME_PLAY_Y, WELCOME_PLAY_W, WELCOME_PLAY_H, WIDGET_PLAY, "Play"};
		return n;
	}
	if (!online) {
		out[n++] = (Widget){6, 200, width - 12, 34, WIDGET_SWAP, "Swap"};
		return n;
	}
	if (dialogActive() || journalActive() || guideActive() || pageActive() || screenActive()) return 0; // these have the whole screen
	int side = (width - TAB_BAR_W) / 2, right = side + TAB_BAR_W + 1;
	out[n++] = (Widget){right, 1, width - right - 1, TAB_BAR_H - 2, WIDGET_RUN, "Run"};
	out[n++] = (Widget){1, 1, side - 2, TAB_BAR_H - 2, WIDGET_TAB_MAP, "Map"};
	out[n++] = (Widget){1, CONTENT_BOTTOM + 1, side - 2, TAB_BAR_H - 2, WIDGET_SWAP, "Swap"};
	out[n++] = (Widget){right, CONTENT_BOTTOM + 1, width - right - 1, TAB_BAR_H - 2, WIDGET_TAB_CHAT, "Chat"};
	for (int i = 0; i < TAB_COUNT; i++) {
		const TabPlace* t = &TAB_PLACES[i];
		int base = i < 7 ? side : side + 3;
		if (net_component_hidden(&net, 548 << 16 | tabComponent(i)) == 1 || tabToCome(i)) continue;
		out[n++] = (Widget){base + t->x, i < 7 ? 0 : CONTENT_BOTTOM, t->w, TAB_BAR_H, WIDGET_TAB0 + i, ""};
	}
	if (tabEmpty(panelTab)) return n;
	if (panelTab == TAB_OPTIONS) {
		int left = width / 2 - 150, right = width / 2 + 4, top = CONTENT_TOP + 24;
		for (int i = 0; i < 3; i++) {
			out[n] = (Widget){(i & 1) ? right : left, top + 46 * (i / 2), 146, 40, WIDGET_OPTION0 + i, ""};
			snprintf(out[n++].label, 16, "%s: %s", OPTION_ROWS[i].name, optionOn(i) ? "On" : "Off");
		}
		out[n++] = (Widget){right, top + 46, 146, 40, WIDGET_LOGOUT, "Log Out"};
		out[n++] = (Widget){left, top + 92, 96, 40, WIDGET_HOUSE, "House"};
		out[n++] = (Widget){left + 102, top + 92, 96, 40, WIDGET_GRAPHICS, "Graphics"};
		out[n++] = (Widget){left + 204, top + 92, 96, 40, WIDGET_AUDIO, "Audio"};
	} else if (panelTab == TAB_WORN) {
		out[n++] = (Widget){width - 78, CONTENT_TOP + 6, 72, 34, WIDGET_WORN_STATS, "Stats"};
		out[n++] = (Widget){width - 78, CONTENT_TOP + 46, 72, 34, WIDGET_WORN_DEATH, "On death"};
	}
	int barY = CONTENT_BOTTOM - 23, third = (width - 16) / 3;
	if (panelTab == TAB_FRIENDS) {
		out[n++] = (Widget){6, barY, third - 2, 21, WIDGET_SOCIAL_ADD, "Add"};
		out[n++] = (Widget){8 + third, barY, third - 2, 21, WIDGET_SOCIAL_MSG, "Message"};
		out[n++] = (Widget){10 + 2 * third, barY, third - 2, 21, WIDGET_SOCIAL_DEL, "Delete"};
	} else if (panelTab == TAB_IGNORE) {
		out[n++] = (Widget){8, barY, width / 2 - 12, 21, WIDGET_SOCIAL_ADD, "Add Name"};
		out[n++] = (Widget){width / 2 + 4, barY, width / 2 - 12, 21, WIDGET_SOCIAL_DEL, "Delete"};
	} else if (panelTab == TAB_CLAN) {
		int quarter = (width - 14) / 4;
		out[n] = (Widget){6, barY, quarter - 2, 21, WIDGET_SOCIAL_ADD, ""};
		snprintf(out[n++].label, 16, "%s", net.clanOwner ? "Leave" : "Join");
		out[n++] = (Widget){6 + quarter, barY, quarter - 2, 21, WIDGET_CLAN_SETUP, "Setup"};
		out[n++] = (Widget){6 + quarter * 2, barY, quarter - 2, 21, WIDGET_CLAN_KICK, "Kick"};
		out[n++] = (Widget){6 + quarter * 3, barY, quarter, 21, WIDGET_CLAN_LOOT, "LootShare"};
	} else if (panelTab == TAB_CHAT) {
		out[n++] = (Widget){6, barY, third - 2, 21, WIDGET_CHAT_SAY, "Say"};
		out[n++] = (Widget){8 + third, barY, third - 2, 21, WIDGET_CHAT_QUICK, "Quick"};
		out[n++] = (Widget){10 + 2 * third, barY, third - 2, 21, WIDGET_CHAT_PRIVATE, "Private"};
		// The bar under the original's chat: who is heard, and reporting someone.
		static const char* const NAMES[3] = {"Public", "Private", "Trade"};
		int quarter = (width - 12) / 4;
		for (int i = 0; i < 3; i++) {
			out[n] = (Widget){6 + quarter * i, CONTENT_TOP + 1, quarter - 2, 23, WIDGET_FILTER0 + i, ""};
			snprintf(out[n++].label, 16, "%s", NAMES[i]);
		}
		out[n++] = (Widget){6 + quarter * 3, CONTENT_TOP + 1, quarter, 23, WIDGET_REPORT, "Report"};
	} else if (panelTab == TAB_MAP) {
		out[n++] = (Widget){176, 126, 136, 28, WIDGET_CONTROLS, "Controls"};
		out[n++] = (Widget){176, 160, 136, 28, WIDGET_WORLD_MAP, "World Map"};
	}
	return n;
}

static bool lootShareOn(void);

static void putPixel(u8* fb, int width, int x, int y, u8 r, u8 g, u8 b) {
	if (x < 0 || y < 0 || x >= width || y >= SCREEN_H) return;
	u8* p = fb + (x * SCREEN_H + (SCREEN_H - 1 - y)) * 3;
	p[0] = b;
	p[1] = g;
	p[2] = r;
}

static void fillRect(u8* fb, int width, int x, int y, int w, int h, u8 r, u8 g, u8 b) {
	for (int i = x; i < x + w; i++)
		for (int j = y; j < y + h; j++) putPixel(fb, width, i, j, r, g, b);
}

static void drawSystemText(u8* fb, int width, int x, int y, const char* text, u8 r, u8 g, u8 b) {
	const ConsoleFont* font = &consoleGetDefault()->font;
	for (; *text; text++, x += 8) {
		int c = (unsigned char)*text - font->asciiOffset;
		if (c < 0 || c >= font->numChars) continue;
		const u8* glyph = font->gfx + c * 8;
		for (int row = 0; row < 8; row++)
			for (int col = 0; col < 8; col++)
				if (glyph[row] & (0x80 >> col)) putPixel(fb, width, x + col, y + row, r, g, b);
	}
}

#include "skin.inc"

static void drawLine(u8* fb, int width, int x, int* y, const char* text) {
	drawText(fb, width, x, *y, text, 230, 215, 170);
	*y += 13;
}

// While the server has it dark, nothing at all is shown.
static bool mapDark(void) {
	return net.minimapState == 2 || net.minimapState == 5;
}

static int totalLevel(void);
static void drawMapHints(u8* fb, int width);
static void drawMapMarks(u8* fb, int width);
static void drawCompass(u8* fb, int width);

// The gold rim the original's map sits in.
static void drawMapRim(u8* fb, int width) {
	static const u8 RIM[6][3] = {{48, 30, 12}, {186, 120, 44}, {226, 168, 84}, {166, 104, 36}, {96, 60, 24}, {34, 26, 16}};
	const int outer = MAP_RADIUS + 5;
	for (int px = -outer; px <= outer; px++) {
		int py = abs(px) > MAP_RADIUS ? 0 : (int)sqrtf((float)(MAP_RADIUS * MAP_RADIUS - px * px)), ring = 0;
		for (; px * px + py * py <= outer * outer; py++) { // outwards, so the ring only grows
			int far = px * px + py * py;
			if (far <= MAP_RADIUS * MAP_RADIUS) continue;
			while (far >= (MAP_RADIUS + ring + 1) * (MAP_RADIUS + ring + 1)) ring++;
			if (MAP_CENTRE_Y + py < CONTENT_BOTTOM) putPixel(fb, width, MAP_CENTRE_X + px, MAP_CENTRE_Y + py, RIM[ring][0], RIM[ring][1], RIM[ring][2]);
			if (MAP_CENTRE_Y - py >= CONTENT_TOP) putPixel(fb, width, MAP_CENTRE_X + px, MAP_CENTRE_Y - py, RIM[ring][0], RIM[ring][1], RIM[ring][2]);
		}
	}
}

static void drawMap(u8* fb, int width) {
	drawMapRim(fb, width);
	if (mapDark()) {
		for (int py = -MAP_RADIUS; py <= MAP_RADIUS; py++)
			for (int px = -MAP_RADIUS; px <= MAP_RADIUS; px++)
				if (px * px + py * py <= MAP_RADIUS * MAP_RADIUS) putPixel(fb, width, MAP_CENTRE_X + px, MAP_CENTRE_Y + py, 0, 0, 0);
		return;
	}
	int floor = net.plane & 3;
	if (minimapFloor != floor) {
		minimap_unpack(&minimap, floor, mapImage);
		minimapFloor = floor;
	}
	float tileX = playerViewX, tileY = -playerViewZ;
	float mapX = tileX + mapShiftX, mapY = tileY + mapShiftY; // the picture belongs to the map on screen
	float c = cosf(yaw), s = sinf(yaw);
	// In whole numbers, 65536 to a pixel of the picture, and down the columns of the screen, which is how it is kept.
	const int32_t stepX = (int32_t)(s * 65536.0f), stepY = (int32_t)(c * 65536.0f);
	const int32_t middleX = (int32_t)(mapX * MAP_PIXELS_PER_TILE * 65536.0f), middleY = (int32_t)((104.0f - mapY) * MAP_PIXELS_PER_TILE * 65536.0f);
	for (int px = -MAP_RADIUS; px <= MAP_RADIUS; px++) {
		const int half = (int)sqrtf((float)(MAP_RADIUS * MAP_RADIUS - px * px));
		int32_t atX = middleX + px * stepY - half * stepX, atY = middleY - px * stepX - half * stepY;
		u8* p = fb + ((MAP_CENTRE_X + px) * SCREEN_H + (SCREEN_H - 1 - (MAP_CENTRE_Y - half))) * 3;
		for (int n = half * 2; n >= 0; n--, atX += stepX, atY += stepY, p -= 3) {
			const u32 ix = (u32)(atX >> 16), iy = (u32)(atY >> 16);
			const u16 v = ix < MAP_TILES_PX && iy < MAP_TILES_PX ? mapImage[iy * MAP_TILES_PX + ix] : 0;
			p[0] = (u8)(v << 3 & 0xF8);
			p[1] = (u8)(v >> 3 & 0xFC);
			p[2] = (u8)(v >> 8 & 0xF8);
		}
	}
	drawMapMarks(fb, width);
	fillRect(fb, width, MAP_CENTRE_X - 1, MAP_CENTRE_Y - 1, 3, 3, 255, 255, 255);
}

// Blends over what is already on the panel, since the tab stones have soft edges.
static void drawSprite(u8* fb, int width, const Sprite* s, int x, int y) {
	if (!s->pixels) return;
	x += s->xOffset;
	y += s->yOffset;
	const int left = x < 0 ? -x : 0, right = x + s->innerWidth > width ? width - x : s->innerWidth;
	const int top = y < 0 ? -y : 0, bottom = y + s->innerHeight > SCREEN_H ? SCREEN_H - y : s->innerHeight;
	for (int px = left; px < right; px++) {
		const u32* from = s->pixels + top * s->innerWidth + px;
		u8* p = fb + ((x + px) * SCREEN_H + (SCREEN_H - 1 - (y + top))) * 3;
		for (int py = top; py < bottom; py++, from += s->innerWidth, p -= 3) {
			const u32 c = *from;
			const int alpha = (int)(c >> 24);
			if (alpha == 0) continue;
			if (alpha == 255) {
				p[2] = (u8)(c >> 16);
				p[1] = (u8)(c >> 8);
				p[0] = (u8)c;
				continue;
			}
			p[2] = (u8)((((c >> 16) & 255) * (u32)alpha + p[2] * (u32)(255 - alpha)) / 255);
			p[1] = (u8)((((c >> 8) & 255) * (u32)alpha + p[1] * (u32)(255 - alpha)) / 255);
			p[0] = (u8)(((c & 255) * (u32)alpha + p[0] * (u32)(255 - alpha)) / 255);
		}
	}
}

static Sprite tabBarTop, tabBarBottom, tabStones[TAB_COUNT], tabIcons[TAB_COUNT];

// Read once when going online. Stones repeat, but they are tiny.
static void loadTabSprites(void) {
	loadSkin();
	sprite_load(&world.cache, 1036, &tabBarTop);
	sprite_load(&world.cache, 1032, &tabBarBottom);
	for (int i = 0; i < TAB_COUNT; i++) {
		sprite_load(&world.cache, TAB_PLACES[i].stone, &tabStones[i]);
		sprite_load(&world.cache, TAB_PLACES[i].icon, &tabIcons[i]);
	}
}

static void drawTabBars(u8* fb, int width) {
	int side = (width - TAB_BAR_W) / 2;
	drawSprite(fb, width, &tabBarTop, side, 0);
	drawSprite(fb, width, &tabBarBottom, side + 3, CONTENT_BOTTOM);
	for (int i = 0; i < TAB_COUNT; i++) {
		const TabPlace* t = &TAB_PLACES[i];
		int base = i < 7 ? side : side + 3, y = i < 7 ? 0 : CONTENT_BOTTOM;
		if (tabToCome(i)) continue;
		if (panelTab == i) drawSprite(fb, width, &tabStones[i], base + t->x, y);
		if (tabFlashOff(i) || net_component_hidden(&net, 548 << 16 | (tabComponent(i) + 7)) == 1) continue;
		drawSprite(fb, width, &tabIcons[i], base + t->iconX, y + t->iconY);
	}
}

// The Map tab is drawn far more often than any other, whenever the view turns or the player walks, while only the map
// and the compass change. The rest is kept as it was drawn last, and copied. In the self-test it can be left out.
static u8* mapPanelKept = NULL;
static u32 mapPanelKey = 0; // of what is on the one kept, 0 for nothing
#define KEPT_DIALOG 1 // a conversation, without the head of who speaks
static bool mapPanelPlain = false;
static long mapPanelCopies = 0;

static u32 keyMix(u32 key, u32 value) {
	return (key ^ value) * 16777619u;
}

static u32 mapPanelWants(int width) {
	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(width, widgets);
	u32 key = keyMix(2166136261u, (u32)width);
	for (int i = 0; i < count; i++) {
		const Widget* w = &widgets[i];
		key = keyMix(keyMix(key, (u32)w->id), (u32)(w->x | w->y << 10 | w->w << 20));
		key = keyMix(key, (u32)w->h);
		for (const char* c = w->label; *c; c++) key = keyMix(key, (u8)*c);
	}
	key = keyMix(key, (u32)(fontsLoaded | runMode << 1 | lootShareOn() << 2 | (skinRivet.pixels != NULL) << 3 | (skinTile != NULL) << 4));
	key = keyMix(keyMix(keyMix(key, (u32)net.runEnergy), (u32)net.looks[NET_SELF_ID].combat), (u32)totalLevel());
	for (const char* c = net.looks[NET_SELF_ID].name; *c; c++) key = keyMix(key, (u8)*c);
	for (int i = 0; i < TAB_COUNT; i++) key = keyMix(key, (u32)(tabToCome(i) | tabFlashOff(i) << 1 | (net_component_hidden(&net, 548 << 16 | (tabComponent(i) + 7)) == 1) << 2));
	return key > KEPT_DIALOG ? key : key + 2;
}

static void drawMapAndCompass(u8* fb, int width) {
	drawMap(fb, width);
	if (net.minimapState < 3) drawCompass(fb, width);
}

static void drawPanelAll(u8* fb, int width, bool withMap);

static void drawPanel(u8* fb, int width) {
	const size_t size = (size_t)width * SCREEN_H * 3;
	if (width == 320 && !mapPanelPlain && mapVisible() && dialogInFront() && headShown() && (mapPanelKept || (mapPanelKept = malloc(size)))) {
		if (!panelHeadOnly || mapPanelKey != KEPT_DIALOG) {
			headHeld = true;
			drawPanelAll(mapPanelKept, width, false);
			headHeld = false;
			mapPanelKey = KEPT_DIALOG;
		}
		memcpy(fb, mapPanelKept, size);
		drawHead(fb, width);
		return;
	}
	// What comes in front of the map tab is asked for in the same order as below.
	if (width != 320 || mapPanelPlain || !mapVisible() || dialogInFront() || pageActive() || guideActive() || journalActive() || screenActive() || tabEmpty(panelTab) || panelTab != TAB_MAP) {
		drawPanelAll(fb, width, true);
		return;
	}
	if (!mapPanelKept) mapPanelKept = malloc(size);
	if (!mapPanelKept) {
		drawPanelAll(fb, width, true);
		return;
	}
	const u32 key = mapPanelWants(width);
	if (key != mapPanelKey) {
		drawPanelAll(mapPanelKept, width, false);
		mapPanelKey = key;
	} else mapPanelCopies++;
	memcpy(fb, mapPanelKept, size);
	drawMapAndCompass(fb, width);
}

static void drawPanelAll(u8* fb, int width, bool withMap) {
	skinPanel(fb, width, 0, 0, width, SCREEN_H);
	char line[96];
	if (mapVisible() && dialogInFront()) {
		drawDialog(fb, width);
	} else if (mapVisible() && pageActive()) {
		drawPage(fb, width);
	} else if (mapVisible() && guideActive()) {
		drawGuide(fb, width);
	} else if (mapVisible() && journalActive()) {
		drawJournal(fb, width);
	} else if (mapVisible() && screenActive()) {
		drawScreenPage(fb, width);
	} else if (mapVisible() && tabEmpty(panelTab)) {
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_QUESTS) {
		drawQuests(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && (panelTab == TAB_FRIENDS || panelTab == TAB_IGNORE || panelTab == TAB_CLAN)) {
		drawSocial(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_CHAT) {
		drawChat(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_COMBAT) {
		drawCombat(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && (panelTab == TAB_PRAYER || panelTab == TAB_EMOTES || panelTab == TAB_MAGIC)) {
		drawGrid(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_SUMMONING) {
		drawSummon(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_MUSIC) {
		drawMusic(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_BAG) {
		drawBag(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_WORN) {
		drawWorn(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab == TAB_STATS) {
		drawStats(fb, width);
		drawTabBars(fb, width);
	} else if (mapVisible() && panelTab < TAB_COUNT) {
		drawText(fb, width, (width - textWidth(TAB_PLACES[panelTab].name)) / 2, CONTENT_TOP + 10, TAB_PLACES[panelTab].name, 255, 200, 60);
		if (panelTab != TAB_OPTIONS) drawText(fb, width, width / 2 - 44, 116, "Not built yet", 200, 190, 170);
		drawTabBars(fb, width);
	} else if (mapVisible()) {
		drawTabBars(fb, width);
		if (withMap) drawMapAndCompass(fb, width);
		int x = 176, y = CONTENT_TOP + 4;
		drawHeading(fb, width, x, y + 2, net.looks[NET_SELF_ID].name);
		y += 19;
		snprintf(line, sizeof(line), "Combat level: %d", net.looks[NET_SELF_ID].combat);
		drawLine(fb, width, x, &y, line);
		snprintf(line, sizeof(line), "Total level: %d", totalLevel());
		drawLine(fb, width, x, &y, line);
	} else if (!online && !mapLoaded) { // it could not start, and there is nothing to play
		drawHeadingMiddle(fb, width, 74, "The game could not start");
		drawText(fb, width, (width - textWidth(statusLine)) / 2, 104, statusLine, 255, 255, 255);
		static const char* const HELP[2] = {"Check the game files on the SD card,", "in 3ds/rs3ds. Press Start to quit."};
		for (int i = 0; i < 2; i++) drawText(fb, width, (width - textWidth(HELP[i])) / 2, 132 + i * 16, HELP[i], 200, 184, 150);
	} else {
		int y = 8;
		drawText(fb, width, 8, y, "2009scape 3DS", 255, 200, 60);
		y += 16;
		if (online) {
			drawLine(fb, width, 8, &y, "Welcome. Press Play to enter the game.");
			const char* last = net_component_text(&net, 378 << 16 | 116);
			y += 10;
			if (last && net.lastAddress) {
				u32 a = (u32)net.lastAddress;
				drawLine(fb, width, 8, &y, last);
				snprintf(line, sizeof(line), "%lu.%lu.%lu.%lu", (unsigned long)(a >> 24), (unsigned long)(a >> 16 & 255), (unsigned long)(a >> 8 & 255), (unsigned long)(a & 255));
				drawLine(fb, width, 8, &y, line);
			}
		} else {
			snprintf(line, sizeof(line), "Offline: %s", SCENE_NAMES[sceneIndex]);
			drawLine(fb, width, 8, &y, line);
			snprintf(line, sizeof(line), "Frame %.1f ms   GPU %.1f ms", hudFrameMs, C3D_GetDrawingTime());
			drawLine(fb, width, 8, &y, line);
			snprintf(line, sizeof(line), "Triangles %lu", (unsigned long)trisSubmitted);
			drawLine(fb, width, 8, &y, line);
			if (bench.running) {
				snprintf(line, sizeof(line), "Benchmark %d of %d", (bench.scene * RADIUS_COUNT + bench.radius) * MODE_COUNT + bench.mode + 1, SCENE_COUNT * RADIUS_COUNT * MODE_COUNT);
				drawLine(fb, width, 8, &y, line);
			}
			y += 4;
			drawLine(fb, width, 8, &y, "Select: swap  A: next  Y: benchmark");
			drawLine(fb, width, 8, &y, "Pad: pan  C-stick: rotate  X/B: zoom");
			drawLine(fb, width, 8, &y, "START: exit");
		}
		if (statusLine[0]) drawText(fb, width, 8, 186, statusLine, 255, 170, 120);
	}

	Widget widgets[MAX_WIDGETS];
	int count = panelLayout(width, widgets);
	for (int i = 0; i < count; i++) {
		const Widget* w = &widgets[i];
		if (w->id >= WIDGET_TAB0) continue; // drawn with the tab bars
		bool lit = (w->id == WIDGET_RUN && runMode) || (w->id == WIDGET_TAB_MAP && panelTab == TAB_MAP) || (w->id == WIDGET_TAB_CHAT && panelTab == TAB_CHAT) || (w->id == WIDGET_CLAN_LOOT && lootShareOn()) || (w->id >= WIDGET_OPTION0 && w->id < WIDGET_OPTION_END && optionOn(w->id - WIDGET_OPTION0));
		skinButton(fb, width, w->x, w->y, w->w, w->h, lit ? SKIN_LIT : SKIN_PLAIN);
		if (w->id == WIDGET_RUN) {
			char energy[8];
			snprintf(energy, sizeof(energy), "%d%%", net.runEnergy);
			skinLabel(fb, width, w->x, w->y, w->w, w->h, "Run", energy, 255, net.runEnergy < 20 ? 120 : 220, net.runEnergy < 20 ? 90 : 120);
			continue;
		}
		if (w->id >= WIDGET_FILTER0 && w->id < WIDGET_FILTER_END) {
			static const char* const STATES[4] = {"On", "Friends", "Off", "Hide"};
			static const u8 COLOURS[4][3] = {{0, 255, 0}, {255, 255, 0}, {255, 0, 0}, {0, 255, 255}};
			int which = w->id - WIDGET_FILTER0, state = (which == 0 ? net.publicFilter : which == 1 ? net.privateFilter : net.tradeFilter) & 3;
			if (fontsLoaded) {
				drawCentred(fb, width, &smallFont, w->label, w->x + w->w / 2, w->y + 2, 255, 255, 255);
				drawCentred(fb, width, &smallFont, STATES[state], w->x + w->w / 2, w->y + 11, COLOURS[state][0], COLOURS[state][1], COLOURS[state][2]);
			}
			continue;
		}
		skinLabel(fb, width, w->x, w->y, w->w, w->h, w->label, w->label, 255, 255, 255);
	}
}

// The cursor over the panel on the top screen. The panel is only drawn when it changes, and at most 20 times a second, so
// the cursor goes on top of the finished picture, and what was under it is put back when it moves on.
#define ARROW_W 15
#define ARROW_H 16
static u8* arrowOn = NULL; // the picture it is on
static int arrowX, arrowY;
static u8 arrowUnder[ARROW_W][ARROW_H * 3];
static long arrowMoves = 0;

static void arrowCopy(bool back) {
	int top = arrowY < 1 ? 0 : arrowY - 1, bottom = arrowY - 1 + ARROW_H > SCREEN_H ? SCREEN_H : arrowY - 1 + ARROW_H;
	for (int i = 0; i < ARROW_W; i++) {
		int x = arrowX - 1 + i;
		if (x < 0 || x >= 400) continue;
		u8* at = arrowOn + (x * SCREEN_H + SCREEN_H - bottom) * 3;
		if (back) memcpy(at, arrowUnder[i], (size_t)(bottom - top) * 3);
		else memcpy(arrowUnder[i], at, (size_t)(bottom - top) * 3);
	}
}

// The same arrow as over the game: white with a dark edge.
static void arrowPut(u8* fb) {
	arrowOn = fb;
	arrowX = (int)cursorX;
	arrowY = (int)cursorY;
	arrowCopy(false);
	for (int pass = 0; pass < 2; pass++)
		for (int y = pass ? 0 : -1; y < (pass ? 11 : 14); y++) {
			int right = pass ? (y <= 9 ? y * 10 / 9 : 10 - (y - 9) * 5) : (y <= 10 ? -1 + (y + 1) * 14 / 11 : 13 - (y - 10) * 14 / 4), left = pass ? 0 : -1;
			int x = arrowX + left, wide = right - left + 1;
			if (x < 0) {
				wide += x;
				x = 0;
			}
			if (x + wide > 400) wide = 400 - x;
			if (wide > 0 && arrowY + y >= 0 && arrowY + y < SCREEN_H) fillRect(fb, 400, x, arrowY + y, wide, 1, pass ? 255 : 0, pass ? 255 : 0, pass ? 255 : 0);
		}
}

static void arrowFlush(int from, int to) {
	from = from - 1 < 0 ? 0 : from - 1;
	to = to - 1 + ARROW_W > 400 ? 400 : to - 1 + ARROW_W;
	GSPGPU_FlushDataCache(arrowOn + from * SCREEN_H * 3, (u32)(to - from) * SCREEN_H * 3);
}

// Every frame. Anything else that was put on that screen since has its own say.
static void cursorFollow(void) {
	if (!arrowOn || !gameOnBottom || gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL) == arrowOn) return;
	int oldX = arrowX;
	if (oldX == (int)cursorX && arrowY == (int)cursorY) return;
	arrowCopy(true);
	arrowPut(arrowOn);
	arrowFlush(oldX < arrowX ? oldX : arrowX, oldX > arrowX ? oldX : arrowX);
	arrowMoves++;
}

static bool menuOpen;
static bool menuOverGame(void);
static void menuDraw(u8* fb);

static void panelPresent(void) {
	gfxScreen_t screen = panelScreen();
	int width = screenWidth(screen);
	u8* fb = gfxGetFramebuffer(screen, GFX_LEFT, NULL, NULL);
	drawPanel(fb, width);
	if (menuOpen && !menuOverGame()) menuDraw(fb);
	arrowOn = NULL;
	if (gameOnBottom) arrowPut(fb);
	GSPGPU_FlushDataCache(fb, (u32)(width * SCREEN_H * 3));
	gfxScreenSwapBuffers(screen, false);
}
