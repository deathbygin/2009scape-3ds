// Pages made for the stylus in place of five of the original's windows: the graphics, sound and house options, the bonuses
// of what is worn, and what is kept on death. They ask the server for the same things as the windows do.

static bool settingsAsWindows = false; // for the self-test, which tries the original windows with these

#define GRAPHICS_SCREEN 742
#define AUDIO_SCREEN 743
#define HOUSE_SCREEN 398
#define STATS_SCREEN 667
#define STATS_BAG_SCREEN 670
#define DEATH_SCREEN 102
#define SETTING_ROW_H 39
#define SETTING_LABEL_W 92
#define SETTING_BUTTON_H 32
#define GRAPHICS_ROW_H 18 // which has more of them
#define GRAPHICS_BUTTON_H 16
#define GRAPHICS_FPS_ROW 9
#define GRAPHICS_ACTION_ROW 10
#define HOUSE_BUILDING_VARP 261
#define HOUSE_ROOMS_VARP 262

typedef struct {
	const char* label;
	const char* choices[5]; // a row with one choice is a plain button
} SettingRow;

static const SettingRow GRAPHICS_ROWS[] = {
	{"Brightness", {"1", "2", "3", "4"}},
	{"View distance", {"15", "20", "25", "28"}},
	{"Floors shown", {"Yours", "All"}},
	{"Remove roofs", {"Always", "Selective"}},
	{"Ground decor", {"Off", "On"}},
	{"Shadows", {"Off", "People", "World", "All"}},
	{"Water", {"Plain", "See-through"}},
	{"Lamps", {"Off", "Steady", "Flicker"}},
	{"Thick fog", {"Off", "On"}},
	{"FPS limit", {"Off", "Custom"}}, // which says the number once there is one
	{"Action text", {"Off", "On"}},
};
static const SettingRow AUDIO_ROWS[] = {
	{"Music", {"Off", "1", "2", "3", "4"}},
	{"Effects", {"Off", "1", "2", "3", "4"}},
	{"Surroundings", {"Off", "1", "2", "3", "4"}},
	{"Speakers", {"Mono", "Stereo"}},
};
static const SettingRow HOUSE_ROWS[] = {
	{"Building mode", {"Off", "On"}},
	{"Guests", {"Expel guests"}},
	{"House", {"Leave house"}},
};

static const SettingRow* settingRows(int* count) {
	if (pageKind == PAGE_GRAPHICS) return *count = 11, GRAPHICS_ROWS;
	if (pageKind == PAGE_AUDIO) return *count = 4, AUDIO_ROWS;
	return *count = 3, HOUSE_ROWS;
}

static int settingChoices(const SettingRow* r) {
	int n = 0;
	while (n < 5 && r->choices[n]) n++;
	return n;
}

static int volumeKind(int row) {
	return row == 0 ? CS2_SOUND_MUSIC_VOLUME : row == 1 ? CS2_SOUND_EFFECT_VOLUME : CS2_SOUND_AREA_VOLUME;
}

// Which choice of a row is the one in use, or -1 for a button.
static int settingValue(int row) {
	if (pageKind == PAGE_GRAPHICS) {
		if (row == 1) return radiusIndex;
		if (row == 5) return (prefs[PREF_CHARACTER_SHADOWS] ? 1 : 0) + (prefs[PREF_SCENERY_SHADOWS] ? 2 : 0);
		if (row == 6) return prefs[PREF_WATER];
		if (row == 7) return !prefs[PREF_LAMPS] ? 0 : prefs[PREF_FLICKER] ? 2 : 1;
		if (row == 8) return prefs[PREF_FOG];
		if (row == GRAPHICS_FPS_ROW) return prefs[PREF_FPS] != 0;
		if (row == GRAPHICS_ACTION_ROW) return !prefs[PREF_NO_ACTION];
		return row == 0 ? prefs[PREF_BRIGHTNESS] - 1 : row == 2 ? prefs[PREF_LEVELS] : row == 3 ? prefs[PREF_ROOFS] : modeIndex == 0;
	}
	if (pageKind == PAGE_AUDIO) {
		if (row == 3) return audioStereo;
		int most = row == 0 ? 255 : 127, volume = audioScript(volumeKind(row), -1, 0, 0);
		int level = (volume * 4 + most / 2) / most;
		return volume > 0 && level == 0 ? 1 : level;
	}
	return row == 0 ? net.varps[HOUSE_BUILDING_VARP] != 0 : -1;
}

// Any whole number the screens can show. 0 is the same as Off.
static void fpsChoose(int choice) {
	int fps = choice ? askNumber("Most FPS, 10 to 60", 2) : 0;
	if (fps < 0) return;
	prefs[PREF_FPS] = fps == 0 ? 0 : fps < FPS_LEAST ? FPS_LEAST : fps > FPS_MOST ? FPS_MOST : fps;
	prefsSave();
}

static void settingChoose(int row, int choice) {
	panelDirty = true;
	if (pageKind == PAGE_GRAPHICS) {
		if (row == 1) {
			radiusIndex = choice;
			prefs[PREF_VIEW] = choice + 1;
			prefsSave();
		}
		else if (row == 0) prefsScript(PREF_BRIGHTNESS, choice + 1);
		else if (row == 5) {
			prefsScript(PREF_CHARACTER_SHADOWS, choice & 1);
			prefsScript(PREF_SCENERY_SHADOWS, choice & 2);
		}
		else if (row == 6) prefsScript(PREF_WATER, choice);
		else if (row == 7) {
			prefsScript(PREF_LAMPS, choice > 0);
			prefsScript(PREF_FLICKER, choice == 2);
		}
		else if (row == 8) prefsScript(PREF_FOG, choice);
		else if (row == GRAPHICS_FPS_ROW) fpsChoose(choice);
		else if (row == GRAPHICS_ACTION_ROW) {
			prefs[PREF_NO_ACTION] = !choice;
			prefsSave();
		}
		else prefsScript(row == 2 ? PREF_LEVELS : row == 3 ? PREF_ROOFS : PREF_DECOR, choice);
	} else if (pageKind == PAGE_AUDIO) {
		if (row == 3) audioScript(CS2_SOUND_STEREO, choice, 0, 0);
		else audioScript(volumeKind(row), choice * (row == 0 ? 255 : 127) / 4, 0, 0);
		audioSettingsChanged = true;
	} else {
		net_button(&net, HOUSE_SCREEN, row == 0 ? (choice ? 14 : 1) : row == 1 ? 15 : 13);
		actionsSent++;
	}
}

static void updateSettings(int width) {
	(void)width;
	if (pageVarpsSeen == net.varpVersion) return;
	pageVarpsSeen = net.varpVersion;
	panelDirty = true;
}

static int settingRowH(void) {
	return pageKind == PAGE_GRAPHICS ? GRAPHICS_ROW_H : SETTING_ROW_H;
}

static int settingButtonH(void) {
	return pageKind == PAGE_GRAPHICS ? GRAPHICS_BUTTON_H : SETTING_BUTTON_H;
}

static void settingPlace(int row, int choice, int choices, int width, int* x, int* y, int* w) {
	int room = width - SETTING_LABEL_W - 6, step = room / choices;
	*x = SETTING_LABEL_W + step * choice;
	*y = PAGE_TOP + 2 + row * settingRowH();
	*w = step - 3;
}

static void drawSettings(u8* fb, int width) {
	int count;
	const SettingRow* rows = settingRows(&count);
	drawPageHead(fb, width, pageKind == PAGE_GRAPHICS ? "Graphics Options" : pageKind == PAGE_AUDIO ? "Audio Options" : "House Options");
	for (int i = 0; i < count; i++) {
		int choices = settingChoices(&rows[i]), value = settingValue(i);
		drawFitted(fb, width, &smallFont, rows[i].label, 6, PAGE_TOP + settingButtonH() / 2 - 5 + i * settingRowH(), SETTING_LABEL_W - 10, 255, 200, 60);
		for (int k = 0; k < choices; k++) {
			int x, y, w;
			settingPlace(i, k, choices, width, &x, &y, &w);
			const char* label = rows[i].choices[k];
			char fps[12];
			if (pageKind == PAGE_GRAPHICS && i == GRAPHICS_FPS_ROW && k == 1 && prefs[PREF_FPS]) {
				snprintf(fps, sizeof(fps), "%d FPS", prefs[PREF_FPS]);
				label = fps;
			}
			drawBoxButton(fb, width, x, y, w, settingButtonH(), label, k == value);
		}
	}
	if (pageKind != PAGE_HOUSE) return;
	char text[40];
	snprintf(text, sizeof(text), "Number of rooms: %d", (int)net.varps[HOUSE_ROOMS_VARP]);
	drawFontText(fb, width, &smallFont, text, 6, PAGE_TOP + 11 + count * SETTING_ROW_H, 255, 255, 255);
}

static void pressSettings(int px, int py, int width) {
	int count;
	const SettingRow* rows = settingRows(&count);
	for (int i = 0; i < count; i++) {
		int choices = settingChoices(&rows[i]);
		for (int k = 0; k < choices; k++) {
			int x, y, w;
			settingPlace(i, k, choices, width, &x, &y, &w);
			if (px >= x && px < x + w && py >= y && py < y + settingButtonH()) settingChoose(i, k);
		}
	}
}

// ---- equipment bonuses, with what is worn or what is in the bag beside them ----

#define STATS_COLUMN_STEP 46
#define STATS_ROW_STEP 38
#define STATS_WORN_BUTTON 14

// The server words each bonus as "Stab: +5".
static void statsBonus(int component, char* out, size_t size) {
	char text[40];
	pageText(STATS_SCREEN << 16 | component, text, sizeof(text));
	const char* at = strchr(text, ':');
	at = at ? at + 1 : text;
	while (*at == ' ') at++;
	snprintf(out, size, "%s", at[0] ? at : "+0");
}

static int statsTotal(int width) {
	(void)width;
	return PAGE_BOTTOM - PAGE_TOP; // it all fits
}

static void statsWornPlace(int i, int* x, int* y) {
	*x = 4 + WORN_PLACES[i].column * STATS_COLUMN_STEP;
	*y = PAGE_TOP + 1 + WORN_PLACES[i].row * STATS_ROW_STEP;
}

static int statsSlotAt(int px, int py) {
	if (pageOnBag) {
		int column = (px - 2) / PAGE_CELL_W, row = (py - PAGE_TOP) / PAGE_CELL_H;
		if (px < 2 || py < PAGE_TOP || column >= BAG_COLUMNS || row >= BAG_SLOTS / BAG_COLUMNS) return -1;
		int slot = row * BAG_COLUMNS + column;
		return bagItemAt(slot) >= 0 ? slot : -1;
	}
	for (int i = 0; i < WORN_PLACE_COUNT; i++) {
		int x, y;
		statsWornPlace(i, &x, &y);
		if (px >= x && px < x + STATS_COLUMN_STEP - 4 && py >= y && py < y + STATS_ROW_STEP) return wornItemAt(WORN_PLACES[i].slot) >= 0 ? WORN_PLACES[i].slot : -1;
	}
	return -1;
}

static void updateStats(int width) {
	(void)width;
	if (pageInvSeen != net.invVersion || pageTextSeen != net.ifaceVersion) {
		pageInvSeen = net.invVersion;
		pageTextSeen = net.ifaceVersion;
		panelDirty = true;
	}
	for (int i = 0; i < (pageOnBag ? BAG_SLOTS : WORN_PLACE_COUNT); i++) {
		int slot = pageOnBag ? i : WORN_PLACES[i].slot, id = pageOnBag ? bagItemAt(slot) : wornItemAt(slot);
		if (id >= 0 && ensureIcon(id, pageOnBag ? bagAmountAt(slot) : wornAmountAt(slot))) return;
	}
}

static void drawStatsItem(u8* fb, int width, int id, int amount, int x, int y) {
	drawItemIcon(fb, width, id, amount, x, y);
	drawItemAmount(fb, width, id, amount, x, y);
}

static void drawBonuses(u8* fb, int width) {
	static const char* const NAMES[] = {"Stab", "Slash", "Crush", "Magic", "Ranged"};
	drawPageHead(fb, width, "Equipment Stats");
	pageButton(fb, width, 4, "Worn", !pageOnBag);
	pageButton(fb, width, 8 + PAGE_BUTTON_W, "Bag", pageOnBag);
	char value[20];
	if (pageOnBag) {
		for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) >= 0) drawStatsItem(fb, width, bagItemAt(i), bagAmountAt(i), 8 + i % BAG_COLUMNS * PAGE_CELL_W, PAGE_TOP + 2 + i / BAG_COLUMNS * PAGE_CELL_H);
		// The bonuses stay in sight, to compare as things are put on.
		for (int i = 0; i < 5; i++) {
			drawFontText(fb, width, &smallFont, NAMES[i], 58 + i * 50, 192, 255, 200, 60);
			statsBonus(36 + i, value, sizeof(value));
			drawFontText(fb, width, &smallFont, value, 58 + i * 50, 206, 255, 255, 255);
			statsBonus(41 + i, value, sizeof(value));
			drawFontText(fb, width, &smallFont, value, 58 + i * 50, 220, 255, 255, 255);
		}
		drawFontText(fb, width, &smallFont, "Attack", 6, 206, 255, 152, 31);
		drawFontText(fb, width, &smallFont, "Defence", 6, 220, 255, 152, 31);
		return;
	}
	for (int i = 0; i < WORN_PLACE_COUNT; i++) {
		int x, y, id = wornItemAt(WORN_PLACES[i].slot);
		statsWornPlace(i, &x, &y);
		drawSprite(fb, width, &wornFrame, x, y);
		if (id >= 0) drawStatsItem(fb, width, id, wornAmountAt(WORN_PLACES[i].slot), x, y + 2);
	}
	int left = 156;
	drawFontText(fb, width, &smallFont, "Attack", left + 52, PAGE_TOP + 4, 255, 152, 31);
	drawFontText(fb, width, &smallFont, "Defence", left + 104, PAGE_TOP + 4, 255, 152, 31);
	for (int i = 0; i < 5; i++) {
		int y = PAGE_TOP + 22 + i * 19;
		if (i % 2 == 0) skinCell(fb, width, left - 4, y - 3, width - left - 2, 18, SKIN_PLAIN);
		drawFontText(fb, width, &smallFont, NAMES[i], left, y, 255, 200, 60);
		statsBonus(36 + i, value, sizeof(value));
		drawFontText(fb, width, &smallFont, value, left + 58, y, 255, 255, 255);
		statsBonus(41 + i, value, sizeof(value));
		drawFontText(fb, width, &smallFont, value, left + 112, y, 255, 255, 255);
	}
	static const struct { const char* name; int component; } OTHERS[] = {{"Strength", 48}, {"Prayer", 49}, {"Summoning defence", 46}, {"Weight", 32}};
	for (int i = 0; i < 4; i++) {
		int y = PAGE_TOP + 126 + i * 18;
		drawFontText(fb, width, &smallFont, OTHERS[i].name, left, y, 255, 200, 60);
		statsBonus(OTHERS[i].component, value, sizeof(value));
		drawFontText(fb, width, &smallFont, value, left + 112, y, 255, 255, 255);
	}
}

static void pressBonuses(int x, int y, int width) {
	(void)width;
	if (y < PAGE_BUTTON_Y || y >= PAGE_BUTTON_Y + PAGE_BUTTON_H || x < 4 || x >= 8 + PAGE_BUTTON_W * 2) return;
	pageOnBag = x >= 6 + PAGE_BUTTON_W;
	panelDirty = true;
}

static void runStats(int slot, int option) {
	net_if_option(&net, option, pageOnBag ? STATS_BAG_SCREEN : STATS_SCREEN, pageOnBag ? 0 : STATS_WORN_BUTTON, slot);
	actionsSent++;
}

static void pressStatsCell(int x, int y, int width) {
	(void)width;
	int slot = statsSlotAt(x, y);
	if (slot >= 0) runStats(slot, 155);
}

static bool openStatsMenu(int x, int y, int width) {
	(void)width;
	int slot = statsSlotAt(x, y);
	if (slot < 0) return false;
	const char* name = itemName(pageOnBag ? bagItemAt(slot) : wornItemAt(slot));
	menuCount = 0;
	menuSelected = 0;
	addEntry(ENTRY_PAGE, slot, 155, 0, 0, pageOnBag ? "Equip" : wornOptions[0], name);
	if (!pageOnBag) addEntry(ENTRY_PAGE, slot, 196, 0, 0, wornOptions[1], name);
	addEntry(ENTRY_PAGE, slot, 9, 0, 0, "Examine", name);
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
	menuOpen = true;
	panelDirty = true;
	return true;
}

// ---- items kept on death ----

#define DEATH_SCRIPT 118
#define DEATH_ALWAYS_LOST 616 // an enum of what is lost whatever is kept
#define DEATH_HEAD_H 18
#define DEATH_LINE_H 14
#define DEATH_ITEMS (BAG_SLOTS + 14)

static struct { int id, amount; bool always; } deathLost[DEATH_ITEMS];
static int deathLostCount, deathKept[4], deathKeptCount, deathMost, deathZone;
static bool deathSkull, deathBeast, deathKnown;
static const char* deathNotes[8];
static int deathNoteCount, deathNamed = -1;
static long deathScriptSeen = -1;

static void deathNote(const char* text) {
	if (deathNoteCount < 8) deathNotes[deathNoteCount++] = text;
}

// Works out what the original's script does from what the server gives it: the most valuable things, and how many.
static void rebuildDeath(void) {
	const NetScript* found = NULL;
	long first = net.scriptCount > NET_MAX_SCRIPTS ? net.scriptCount - NET_MAX_SCRIPTS : 0;
	for (long i = first; i < net.scriptCount; i++) {
		const NetScript* s = &net.scripts[i % NET_MAX_SCRIPTS];
		if (s->args[0] == DEATH_SCRIPT && s->count >= 10) found = s; // its text comes before the numbers
	}
	if (found && found->order != deathScriptSeen) {
		deathScriptSeen = found->order;
		deathZone = found->args[2];
		deathMost = found->args[3];
		deathKeptCount = 0;
		for (int i = 0; i < 4 && i < deathMost; i++) if (found->args[4 + i] >= 0) deathKept[deathKeptCount++] = found->args[4 + i];
		deathSkull = found->args[8] == 1;
		deathBeast = found->args[9] == 1;
		deathKnown = true;
	}
	if (!deathKnown) return;
	deathLostCount = deathNoteCount = 0;
	int left[4]; // how many of the kept are still to be found
	for (int i = 0; i < deathKeptCount; i++) left[i] = 1;
	bool always = false;
	for (int i = 0; deathZone == 0 && i < DEATH_ITEMS; i++) {
		bool worn = i >= BAG_SLOTS;
		int slot = worn ? i - BAG_SLOTS : i, id = worn ? wornItemAt(slot) : bagItemAt(slot);
		int amount = worn ? wornAmountAt(slot) : bagAmountAt(slot);
		if (id < 0) continue;
		const ObjDef* d = itemDef(id);
		for (int k = 0; k < deathKeptCount; k++) {
			if (deathKept[k] != id || !left[k] || amount < 1) continue;
			left[k] = 0;
			amount--;
			if (!d || !d->stackable) break;
		}
		if (amount < 1) continue;
		bool lost = cs2_enum_int(DEATH_ALWAYS_LOST, id) == 1;
		always = always || lost;
		deathLost[deathLostCount].id = id;
		deathLost[deathLostCount].amount = amount;
		deathLost[deathLostCount++].always = lost;
	}
	static const char* const ZONES[] = {"", "You are in a safe area.", "You are in a player-owned house, a safe area.", "You are in Castle Wars, a safe area.", "You are in Trouble Brewing, a safe area.", "You are in Barbarian Assault, a safe area."};
	if (deathZone != 0) {
		deathNote(ZONES[deathZone > 0 && deathZone < 6 ? deathZone : 1]);
		deathNote("If you die you keep all that you brought with you.");
		if (deathZone == 2) deathNote("What the house's portal takes from you is still lost.");
		if (deathZone == 3) deathNote("You lose the team banner if you carry it.");
		if (deathZone == 4) deathNote("You lose all but that and the manual.");
		if (deathZone == 5) deathNote("You lose what came from dispensers, logs, hammers and eggs.");
		return;
	}
	deathNote("Usually three items are kept.");
	if (deathSkull) deathNote("You are skulled, which makes it none.");
	if (deathMost == 4 || deathMost == 1) deathNote("The Protect Items prayer is on, and keeps one more.");
	if (!deathSkull && deathMost == 3) deathNote("Nothing changes that for you now.");
	if (always) deathNote("Items in a white frame are always lost.");
	if (deathBeast) deathNote("Your familiar drops what it carries where it stands.");
}

static int deathColumns(int width) {
	return (width - SCROLL_W - 4) / PAGE_CELL_W;
}

static int deathRows(int count, int width) {
	return count == 0 ? 1 : (count + deathColumns(width) - 1) / deathColumns(width);
}

static int deathTotal(int width) {
	int items = deathZone ? 0 : 2 * DEATH_HEAD_H + (deathRows(deathKeptCount, width) + deathRows(deathLostCount, width)) * PAGE_CELL_H;
	return items + deathNoteCount * DEATH_LINE_H + 8;
}

// Where an item is: the kept ones first, and then the lost ones.
static void deathCell(int at, int width, int* x, int* y) {
	int columns = deathColumns(width), place = at < deathKeptCount ? at : at - deathKeptCount;
	*x = 6 + place % columns * PAGE_CELL_W;
	*y = PAGE_TOP + DEATH_HEAD_H + place / columns * PAGE_CELL_H - pageScroll;
	if (at >= deathKeptCount) *y += DEATH_HEAD_H + deathRows(deathKeptCount, width) * PAGE_CELL_H;
}

static int deathItem(int at) {
	return at < deathKeptCount ? deathKept[at] : deathLost[at - deathKeptCount].id;
}

static int deathAmount(int at) {
	return at < deathKeptCount ? 1 : deathLost[at - deathKeptCount].amount;
}

static void updateDeath(int width) {
	bool script = net.scriptCount > 0 && pageVarpsSeen != net.scriptCount;
	if (pageInvSeen != net.invVersion || script) {
		if (pageInvSeen == -1) deathNamed = -1;
		pageInvSeen = net.invVersion;
		pageVarpsSeen = net.scriptCount;
		rebuildDeath();
		if (deathNamed >= deathKeptCount + deathLostCount) deathNamed = -1;
		scrollList(&pageScroll, pageScroll, PAGE_BOTTOM - PAGE_TOP, deathTotal(width));
		panelDirty = true;
	}
	for (int i = 0; deathZone == 0 && i < deathKeptCount + deathLostCount; i++) if (ensureIcon(deathItem(i), deathAmount(i))) return;
}

static void drawDeath(u8* fb, int width) {
	int y = PAGE_TOP - pageScroll;
	if (deathZone == 0) {
		char text[48];
		snprintf(text, sizeof(text), "You keep (at most %d)", deathMost);
		if (y > PAGE_TOP - DEATH_HEAD_H) drawFontText(fb, width, &smallFont, text, 6, y + 3, 45, 225, 32);
		int lost = y + DEATH_HEAD_H + deathRows(deathKeptCount, width) * PAGE_CELL_H;
		if (deathKeptCount == 0 && y > PAGE_TOP - DEATH_HEAD_H * 2) drawFontText(fb, width, &smallFont, "Nothing", 10, y + DEATH_HEAD_H + 10, 200, 190, 170);
		if (lost > PAGE_TOP - DEATH_HEAD_H && lost < PAGE_BOTTOM) drawFontText(fb, width, &smallFont, "You lose", 6, lost + 3, 255, 90, 70);
		if (deathLostCount == 0 && lost > PAGE_TOP - DEATH_HEAD_H * 2 && lost < PAGE_BOTTOM - 24) drawFontText(fb, width, &smallFont, "Nothing", 10, lost + DEATH_HEAD_H + 10, 200, 190, 170);
		for (int i = 0; i < deathKeptCount + deathLostCount; i++) {
			int x, top;
			deathCell(i, width, &x, &top);
			if (top <= PAGE_TOP - PAGE_CELL_H || top >= PAGE_BOTTOM) continue;
			if (i == deathNamed) fillRect(fb, width, x - 3, top, PAGE_CELL_W - 2, PAGE_CELL_H - 2, 96, 80, 52);
			if (i >= deathKeptCount && deathLost[i - deathKeptCount].always) {
				fillRect(fb, width, x - 3, top, PAGE_CELL_W - 2, PAGE_CELL_H - 2, 255, 255, 255);
				skinPanel(fb, width, x - 2, top + 1, PAGE_CELL_W - 4, PAGE_CELL_H - 4);
			}
			drawStatsItem(fb, width, deathItem(i), deathAmount(i), x, top + 2);
		}
		y = lost + DEATH_HEAD_H + deathRows(deathLostCount, width) * PAGE_CELL_H;
	}
	for (int i = 0; i < deathNoteCount; i++) {
		int at = y + 4 + i * DEATH_LINE_H;
		if (at > PAGE_TOP - DEATH_LINE_H && at < PAGE_BOTTOM) drawFitted(fb, width, &smallFont, deathNotes[i], 6, at, width - SCROLL_W - 12, 255, 200, 60);
	}
	drawPageHead(fb, width, "Items Kept on Death");
	drawFitted(fb, width, &smallFont, deathNamed >= 0 ? itemName(deathItem(deathNamed)) : "Press an item for its name.", 6, 22, width - 12, 200, 190, 170);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, deathTotal(width));
}

static void pressDeathCell(int px, int py, int width) {
	deathNamed = -1;
	for (int i = 0; deathZone == 0 && i < deathKeptCount + deathLostCount; i++) {
		int x, y;
		deathCell(i, width, &x, &y);
		if (px >= x - 3 && px < x - 3 + PAGE_CELL_W && py >= y && py < y + PAGE_CELL_H) deathNamed = i;
	}
	panelDirty = true;
}
