// Plugins of the 2009scape client, made again for this one, and the page that turns each on and off. All are off at first.
// The originals are at https://gitlab.com/2009scape/tools/client-plugins, and what is taken from each names its makers.
// The Status Bar, NPC Highlight and Tile Highlight are our own, and Skills Progress Bars comes from a plugin for RuneLite:
// https://github.com/m0bilebtw/skills-tab-progress-bars
// Door Kicker comes from one as well: https://github.com/Enriath/external-plugins/tree/door-kicker
// The Tick Metronome is our own too, after the idea of two plugins for RuneLite, which metronome.inc names.

static const struct {
	const char *name, *does;
	int pref;
	const char *from, *by; // the original and who made it, or nothing
} PLUGINS[] = {
	{"Slayer Tracker", "Your Slayer task and the kills left.", PREF_SLAYER, "SlayerTrackerPlugin", "Ceikry, Greg"},
	{"XP Drops", "The XP you gain floats up on the game.", PREF_XP_DROPS, "XPDropPlugin", "Ceikry"},
	{"Total XP", "All your XP added up, on the game.", PREF_XP_TOTAL, "XPDropPlugin", "Ceikry"},
	{"XP Globes", "How far you are to the next level.", PREF_GLOBES, "XPGlobesPlugin", "Pyrethus"},
	{"Clue Levels", "Easy, medium or hard after the name.", PREF_CLUES, "IdentifyClueScrolls", "bushtail"},
	{"Valuable Items", "Coloured names for costly items.", PREF_DEAR, "MiniMenuQOL", "Ceikry"},
	{"Attack First", "A tap attacks stronger monsters too.", PREF_ATTACK, "MiniMenuQOL", "Ceikry"},
	{"Inventory Value", "What all you carry is worth.", PREF_WORTH, "ValUAdd", "bushtail"},
	{"Drop Button", "While it is lit, a tap drops an item.", PREF_DROP, "BetterShiftDrop", "bushtail"},
	{"Quick Reply", "Answers your last private message.", PREF_REPLY, "TabReply", "Ceikry"},
	{"Ground Items", "Names over what lies on the ground.", PREF_GROUND, "GroundItems", "downthecrop"},
	{"Player Names", "Names over the players near you.", PREF_NAMES, "Craftify", "bushtail"},
	{"Status Bar", "Wi-Fi, the time and your battery.", PREF_STATUS, NULL, NULL},
	{"NPC Highlight", "Outlines NPCs, enemies and players.", PREF_OUTLINE, NULL, NULL},
	{"Tile Highlight", "Squares round tiles, and marks.", PREF_TILES, NULL, NULL},
	{"Skills Progress Bars", "How close each next level is.", PREF_BARS, "Skills Progress", "m0bile btw"},
	{"Tick Metronome", "Shows or sounds every game tick.", PREF_METRO, NULL, NULL},
	{"Door Kicker", "Kicks the doors that you open.", PREF_KICK, "Door Kicker", "Hydrox"},
};
#define PLUGIN_COUNT ((int)(sizeof(PLUGINS) / sizeof(PLUGINS[0])))
#define PLUGIN_ROW_H 40

#define PLUGIN_VALUE_W 92
#define PLUGIN_CREDIT_H 14

// ---- the settings of each ----

static int xpLeast = 0; // smaller gains do not float up
static int groundLeast;
static bool groundNamesStale;
static int groundTaggedCount, groundHiddenCount;
static int groundPriceCount;
static void groundMarksSave(void);
static void groundMarksClear(void);
static void xpNumber(char* out, size_t room, long long n);

#define TILE_INSIDE_CHOICES {"Empty", "Light", "Medium", "Full"}
static const char* const TILE_INSIDES[4] = TILE_INSIDE_CHOICES;
#define TILE_COLOURS 4 // the first of its groups in the list below, after those of NPC Highlight
#define METRO_COLOURS (TILE_COLOURS + TILE_GROUPS) // and those of Tick Metronome after that

// Each is one of a few choices kept in prefs, or a number that is typed, or something to do.
static const struct {
	int plugin; // by its switch
	const char *name, *does;
	int pref;
	const char* choices[4];
	int* number;
	const char *hint, *zero; // for the keyboard, and what 0 is called
	void (*run)(void);
	bool toggle; // its choices are on and off, shown as the switches in the list are
	int colours; // a row of colours for this group of NPC Highlight, which are 1 to 3, or of Tile Highlight, from TILE_COLOURS on. What it does is then a line above them
	bool steps; // a number from METRO_LEAST to METRO_MOST in prefs, with a button for less and one for more
} PLUGIN_SETTINGS[] = {
	{PREF_SLAYER, "Show", "Or for a minute after a kill.", PREF_SLAYER_SHOW, {"Always", "After kills"}},
	{PREF_XP_DROPS, "Speed", "How fast they float up.", PREF_XP_SPEED, {"Normal", "Slow", "Fast"}},
	{PREF_XP_DROPS, "Smallest Drop", "Leaves out smaller gains.", .number = &xpLeast, .hint = "Least XP to show, 0 for all", .zero = "All"},
	{PREF_XP_TOTAL, "Count", "All, or since you logged in.", PREF_TOTAL_COUNT, {"All XP", "Session"}},
	{PREF_GLOBES, "Stay For", "After the last XP you gained.", PREF_GLOBE_STAY, {"5 seconds", "10 seconds", "3 seconds"}},
	{PREF_GLOBES, "At Once", "The most that show together.", PREF_GLOBE_MANY, {"3", "2", "1"}},
	{PREF_CLUES, "Level", "How it is written.", PREF_CLUE_SHORT, {"(hard)", "(H)"}},
	{PREF_DEAR, "Minimum", "What an item has to be worth.", .number = &dearLeast, .hint = "Least worth to colour", .zero = "None"},
	{PREF_DEAR, "Colour", "Of the names of those items.", PREF_DEAR_COLOUR, {"Yellow", "Green", "Blue", "Pink"}},
	{PREF_ATTACK, "Levels Above", "How much stronger they can be.", PREF_ATTACK_WITHIN, {"Any", "Up to 10", "Up to 20", "Up to 50"}},
	{PREF_WORTH, "Price", "Which value is added up.", PREF_WORTH_PRICE, {"Alchemy", "Exchange"}},
	{PREF_WORTH, "Coins", "Whether coins count too.", PREF_WORTH_NO_COINS, {"Counted", "Left out"}},
	{PREF_DROP, "Stay Lit", "Or go out after one drop.", PREF_DROP_ONCE, {"Yes", "One drop"}},
	{PREF_DROP, "Never Drop", "Keeps what is worth this or more.", .number = &dropKeep, .hint = "Worth to keep, 0 to drop all", .zero = "Off"},
	{PREF_REPLY, "Reply With", "Its button, or Reply in Chat.", PREF_REPLY_WITH, {"Both", "Button", "Chat tab"}},
	{PREF_GROUND, "Ground Price", "The price beside the name.", PREF_GROUND_PRICE, {"Exchange", "Alchemy", "None"}},
	{PREF_GROUND, "Ground Minimum", "Hides what is worth less.", .number = &groundLeast, .hint = "Least value to show, 0 for all", .zero = "None"},
	{PREF_GROUND, "Items in a Pile", "The best ones, by value.", PREF_GROUND_LINES, {"3", "2", "1"}},
	{PREF_GROUND, "Names at Once", "The nearest come first.", PREF_GROUND_MANY, {"10", "6", "4"}},
	{PREF_GROUND, "Tagged and Hidden", "Forgets all you have marked.", .run = groundMarksClear},
	{PREF_NAMES, "Show", "Whose names you see.", PREF_NAMES_WHO, {"Everyone", "Friends", "Friends+Clan"}},
	{PREF_NAMES, "Names at Once", "The nearest come first.", PREF_NAMES_MANY, {"8", "5", "3"}},
	{PREF_NAMES, "Your Own Name", "Over your own head as well.", PREF_NAMES_SELF, {"Off", "On"}},
	{PREF_STATUS, "Clock", "How the time is written.", PREF_STATUS_CLOCK, {"12-hour", "24-hour"}},
	{PREF_STATUS, "Battery", "A percentage, or just the icon.", PREF_STATUS_BATTERY, {"Percent", "Icon only"}},
	{PREF_OUTLINE, "NPCs", "Those you can't attack.", PREF_OUTLINE_NO_NPCS, {"On", "Off"}, .toggle = true},
	{PREF_OUTLINE, "NPC Colour", "", PREF_OUTLINE_COLOUR, .colours = 1 + OUTLINE_NPC},
	{PREF_OUTLINE, "Enemies", "NPCs you can attack.", PREF_OUTLINE_NO_ENEMIES, {"On", "Off"}, .toggle = true},
	{PREF_OUTLINE, "Enemy Colour", "", PREF_OUTLINE_COLOUR + 1, .colours = 1 + OUTLINE_ENEMY},
	{PREF_OUTLINE, "Players", "Everyone except you.", PREF_OUTLINE_NO_PLAYERS, {"On", "Off"}, .toggle = true},
	{PREF_OUTLINE, "Player Colour", "", PREF_OUTLINE_COLOUR + 2, .colours = 1 + OUTLINE_PLAYER},
	{PREF_OUTLINE, "Thickness", "How wide the lines are.", PREF_OUTLINE_WIDTH, {"Normal", "Thick", "Thin"}},
	{PREF_TILES, "Your Tile", "The one you stand on.", PREF_TILE_NO_OWN + TILE_OWN, {"On", "Off"}, .toggle = true},
	{PREF_TILES, "Your Tile Colour", "", PREF_TILE_COLOUR + TILE_OWN, .colours = TILE_COLOURS + TILE_OWN},
	{PREF_TILES, "Inside", "Of your own tile.", PREF_TILE_INSIDE + TILE_OWN, TILE_INSIDE_CHOICES},
	{PREF_TILES, "Destination", "Where you are walking to.", PREF_TILE_NO_OWN + TILE_TARGET, {"On", "Off"}, .toggle = true},
	{PREF_TILES, "Destination Colour", "", PREF_TILE_COLOUR + TILE_TARGET, .colours = TILE_COLOURS + TILE_TARGET},
	{PREF_TILES, "Inside", "Of your destination.", PREF_TILE_INSIDE + TILE_TARGET, TILE_INSIDE_CHOICES},
	{PREF_TILES, "NPCs", "Those you can't attack.", PREF_TILE_NO_OWN + TILE_NPC, {"On", "Off"}, .toggle = true},
	{PREF_TILES, "NPCs Colour", "", PREF_TILE_COLOUR + TILE_NPC, .colours = TILE_COLOURS + TILE_NPC},
	{PREF_TILES, "Inside", "Of the tiles of NPCs.", PREF_TILE_INSIDE + TILE_NPC, TILE_INSIDE_CHOICES},
	{PREF_TILES, "Enemies", "NPCs you can attack.", PREF_TILE_NO_OWN + TILE_ENEMY, {"On", "Off"}, .toggle = true},
	{PREF_TILES, "Enemies Colour", "", PREF_TILE_COLOUR + TILE_ENEMY, .colours = TILE_COLOURS + TILE_ENEMY},
	{PREF_TILES, "Inside", "Of the tiles of enemies.", PREF_TILE_INSIDE + TILE_ENEMY, TILE_INSIDE_CHOICES},
	{PREF_TILES, "Players", "Everyone except you.", PREF_TILE_NO_OWN + TILE_PLAYER, {"On", "Off"}, .toggle = true},
	{PREF_TILES, "Players Colour", "", PREF_TILE_COLOUR + TILE_PLAYER, .colours = TILE_COLOURS + TILE_PLAYER},
	{PREF_TILES, "Inside", "Of the tiles of players.", PREF_TILE_INSIDE + TILE_PLAYER, TILE_INSIDE_CHOICES},
	{PREF_TILES, "Thickness", "How wide the lines are.", PREF_TILE_WIDTH, {"Normal", "Thick", "Thin"}},
	{PREF_TILES, "Mark Tile", "Adds it to the list of actions.", PREF_TILE_NO_MENU, {"On", "Off"}, .toggle = true},
	{PREF_TILES, "Mark Colour", "", PREF_TILE_COLOUR + TILE_MARK, .colours = TILE_COLOURS + TILE_MARK},
	{PREF_TILES, "Inside", "Of tiles you mark from now on.", PREF_TILE_INSIDE + TILE_MARK, TILE_INSIDE_CHOICES},
	{PREF_TILES, "Marked Tiles", "", .run = tileMarksClear},
	{PREF_BARS, "Show", "Or only the skill you point at.", PREF_BARS_HELD, {"Always", "Pointed at"}},
	{PREF_BARS, "Colour", "Of the part that is filled.", PREF_BARS_COLOUR, {"Red to green", "Green", "Blue", "Yellow"}},
	{PREF_BARS, "Height", "How tall the bars are.", PREF_BARS_HEIGHT, {"Normal", "Tall", "Thin"}},
	{PREF_BARS, "Past Level 99", "Goes on by XP, up to 200M.", PREF_BARS_PAST_99, {"Off", "On"}},
	{PREF_BARS, "Darken Skills", "Once they are done.", PREF_BARS_DARKEN, {"At 200M XP", "At level 99", "Never"}},
	{PREF_METRO, "Visual Metronome", "Changes at every game tick.", PREF_METRO_NO_VISUAL, {"On", "Off"}, .toggle = true},
	{PREF_METRO, "Style", "A flashing box, or a count.", PREF_METRO_STYLE, {"Box", "Numbers"}},
	{PREF_METRO, "Show On", "The game, the menus or both.", PREF_METRO_WHERE, {"Game", "Menus", "Both"}},
	{PREF_METRO, "Draggable", "Hold it and move it.", PREF_METRO_FIXED, {"On", "Off"}, .toggle = true},
	{PREF_METRO, "Box Colour 1", "First box colour", PREF_METRO_COLOUR + METRO_ONE, .colours = METRO_COLOURS + METRO_ONE},
	{PREF_METRO, "Box Colour 2", "Second box colour", PREF_METRO_COLOUR + METRO_OTHER, .colours = METRO_COLOURS + METRO_OTHER},
	{PREF_METRO, "Count To", "Then the numbers start again.", PREF_METRO_COUNT, .steps = true},
	{PREF_METRO, "Number Colour", "Number colour", PREF_METRO_COLOUR + METRO_NUMBER, .colours = METRO_COLOURS + METRO_NUMBER},
	{PREF_METRO, "Last Number Colour", "Last number colour", PREF_METRO_COLOUR + METRO_LAST, .colours = METRO_COLOURS + METRO_LAST},
	{PREF_METRO, "Auditory Metronome", "A click at every game tick.", PREF_METRO_SOUND, {"Off", "On"}, .toggle = true},
	{PREF_METRO, "Tock Every", "4 is tick, tick, tick, tock.", PREF_METRO_BEAT, .steps = true},
	{PREF_METRO, "Volume", "Apart from the game's sounds.", PREF_METRO_VOLUME, {"Normal", "Loud", "Quiet"}},
};
#define PLUGIN_SETTING_COUNT ((int)(sizeof(PLUGIN_SETTINGS) / sizeof(PLUGIN_SETTINGS[0])))
#define PLUGIN_NUMBERS_FILE AUTOTEST_DIR "plugins.txt"

// The typed ones, which are too big for prefs. That of Ground Items is kept with what it has tagged.
static int* const PLUGIN_NUMBERS[] = {&xpLeast, &dearLeast, &dropKeep};

static void pluginNumbersLoad(void) {
	FILE* f = fopen(PLUGIN_NUMBERS_FILE, "r");
	int which, value;
	while (f && fscanf(f, "%d %d", &which, &value) == 2) if (which >= 0 && which < 3 && value >= 0) *PLUGIN_NUMBERS[which] = value;
	if (f) fclose(f);
}

static void pluginNumbersSave(void) {
	FILE* f = fopen(PLUGIN_NUMBERS_FILE, "w");
	if (!f) return;
	for (int i = 0; i < 3; i++) fprintf(f, "%d %d\n", i, *PLUGIN_NUMBERS[i]);
	fclose(f);
}

// Returns -1 if nothing was typed.
static int askNumber(const char* hint, int digits) {
	char text[12] = "";
	if (testKeyboardText) askForText(hint, text, sizeof(text), digits);
	else {
		SwkbdState keyboard;
		swkbdInit(&keyboard, SWKBD_TYPE_NUMPAD, 2, digits);
		swkbdSetHintText(&keyboard, hint);
		swkbdSetValidation(&keyboard, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
		if (keyboardShow(&keyboard, text, sizeof(text)) != SWKBD_BUTTON_CONFIRM) return -1;
	}
	return text[0] < '0' || text[0] > '9' ? -1 : (int)strtol(text, NULL, 10);
}

static void pluginAskNumber(int* number, const char* hint) {
	int typed = askNumber(hint, 9);
	if (typed < 0) return;
	*number = typed;
	if (number == &groundLeast) groundMarksSave();
	else pluginNumbersSave();
}

// What there is to know about one, under its settings.
static const struct { int plugin; const char* lines[4]; } PLUGIN_NOTES[] = {
	{PREF_SLAYER, {"The server does not send your kills left when you log in.",
		"The tracker shows again after your next Slayer kill, a",
		"new task, or when you check your progress with an",
		"enchanted gem or ring of slaying."}},
	{PREF_TILES, {"Edit Tile, in the list of actions of a marked tile,",
		"changes its colour, its inside and its text."}},
	{PREF_METRO, {"To move it, drag it with the stylus, or hold A on it with",
		"the cursor. Tap it to start the count again at 1.",
		"Inspired by two metronome plugins for RuneLite."}},
	{PREF_KICK, {"Assert your dominance against the doors. Your",
		"character kicks a door as you open it. It is only for",
		"show, and other players do not see it. Gates and large",
		"doors are left alone."}},
};
#define PLUGIN_NOTE_COUNT ((int)(sizeof(PLUGIN_NOTES) / sizeof(PLUGIN_NOTES[0])))
#define PLUGIN_NOTE_LINE_H 13

static int pluginInside = -1;   // whose settings are shown
static int pluginsScrolled = 0; // where the list was

// From the settings of one it goes back to the list.
static void closePlugins(void) {
	if (pluginInside >= 0) pageScroll = pluginsScrolled;
	else pluginsOpen = false;
	pluginInside = -1;
	panelDirty = true;
}

static void pressPluginsOpen(void) {
	pluginsOpen = panelDirty = true;
	pluginInside = -1;
}

// The setting in a row of the one that is shown, or -1.
static int pluginSettingAt(int row) {
	for (int i = 0; i < PLUGIN_SETTING_COUNT; i++) if (PLUGIN_SETTINGS[i].plugin == PLUGINS[pluginInside].pref && row-- == 0) return i;
	return -1;
}

static int pluginRows(void) {
	int rows = 0;
	if (pluginInside < 0) return PLUGIN_COUNT;
	while (pluginSettingAt(rows) >= 0) rows++;
	return rows;
}

static int pluginsTotal(int width) {
	(void)width;
	int notes = 0;
	for (int i = 0; pluginInside >= 0 && i < PLUGIN_NOTE_COUNT; i++) {
		if (PLUGIN_NOTES[i].plugin != PLUGINS[pluginInside].pref) continue;
		for (int k = 0; k < 4 && PLUGIN_NOTES[i].lines[k]; k++) notes += PLUGIN_NOTE_LINE_H;
		notes += 8;
	}
	return pluginRows() * PLUGIN_ROW_H + 4 + notes + (pluginInside >= 0 ? PLUGIN_CREDIT_H : 0);
}

static bool pluginSure; // the thing to do was pressed once, and is done at the second press

// The colours lie side by side over the whole row, each as wide as a finger needs on this screen.
#define PLUGIN_COLOURS_LEFT 13
static int pluginColourLeft(int i, int width) {
	return PLUGIN_COLOURS_LEFT + i * (width - SCROLL_W - 11 - PLUGIN_COLOURS_LEFT) / OUTLINE_COLOURS;
}

// The one at a point of the row.
static int pluginColourAt(int x, int width) {
	int i = 0;
	while (i < OUTLINE_COLOURS - 1 && x >= pluginColourLeft(i + 1, width)) i++;
	return i;
}

// How many there are of what a setting would clear.
static int pluginRunCount(int at) {
	return PLUGIN_SETTINGS[at].plugin == PREF_TILES ? tileMarkCount : groundTaggedCount + groundHiddenCount;
}

#define PLUGIN_STEP_W 28

static void pressPluginSetting(int at, int x, int width) {
	bool sure = pluginSure;
	pluginSure = false;
	if (PLUGIN_SETTINGS[at].colours) prefs[PLUGIN_SETTINGS[at].pref] = pluginColourAt(x, width) + 1;
	else if (PLUGIN_SETTINGS[at].steps) { // all of the row but the button for less is for more
		const int left = width - SCROLL_W - 6 - PLUGIN_VALUE_W - 4;
		metroStep(PLUGIN_SETTINGS[at].pref, x >= left && x < left + PLUGIN_VALUE_W / 2 ? -1 : 1);
	} else if (PLUGIN_SETTINGS[at].number) pluginAskNumber(PLUGIN_SETTINGS[at].number, PLUGIN_SETTINGS[at].hint);
	else if (PLUGIN_SETTINGS[at].run) {
		if (sure) PLUGIN_SETTINGS[at].run();
		else pluginSure = pluginRunCount(at) > 0;
	} else {
		int next = prefs[PLUGIN_SETTINGS[at].pref] + 1;
		prefs[PLUGIN_SETTINGS[at].pref] = next < 4 && PLUGIN_SETTINGS[at].choices[next] ? next : 0;
	}
	groundNamesStale = true;
}

static void pressPluginsCell(int x, int y, int width) {
	int at = y - PAGE_TOP - 2 + pageScroll, row = at / PLUGIN_ROW_H;
	if (at < 0 || row >= pluginRows() || x < 8 || x >= width - SCROLL_W - 6) return;
	panelDirty = true;
	if (pluginInside >= 0) {
		pressPluginSetting(pluginSettingAt(row), x, width);
	} else if (x < width - SCROLL_W - 6 - CONTROL_STATE_W - 10) {
		pluginInside = row;
		pluginSure = false;
		pluginsScrolled = pageScroll;
		pageScroll = 0;
		return;
	} else prefs[PLUGINS[row].pref] = !prefs[PLUGINS[row].pref];
	prefsSave();
}

// A line of the settings of one: what it is, and on the button what it is set to.
static void drawPluginSetting(u8* fb, int width, int row, const char* name, const char* does, const char* value, int kind) {
	const int valueW = kind == SKIN_PLAIN ? PLUGIN_VALUE_W : CONTROL_STATE_W, right = width - SCROLL_W - 6, y = PAGE_TOP + 2 + row * PLUGIN_ROW_H - pageScroll;
	skinButton(fb, width, 8, y, right - 8, PLUGIN_ROW_H - 2, SKIN_PLAIN);
	drawFitted(fb, width, &panelFont, name, 16, y + 5, right - valueW - 24, 255, 255, 255);
	drawFitted(fb, width, &smallFont, does, 16, y + 21, right - valueW - 24, 200, 184, 150);
	skinButton(fb, width, right - valueW - 4, y + 7, valueW, PLUGIN_ROW_H - 16, kind);
	drawText(fb, width, right - valueW - 4 + (valueW - textWidth(value)) / 2, y + 14, value, 255, 255, 255);
}

// The one that is chosen has a light edge.
static void drawPluginColours(u8* fb, int width, int row, int shown, const char* label) {
	const int right = width - SCROLL_W - 6, y = PAGE_TOP + 2 + row * PLUGIN_ROW_H - pageScroll, down = label[0] ? 11 : 0;
	skinButton(fb, width, 8, y, right - 8, PLUGIN_ROW_H - 2, SKIN_PLAIN);
	for (int i = 0; i < OUTLINE_COLOURS; i++) {
		int x = pluginColourLeft(i, width), w = pluginColourLeft(i + 1, width) - x - 2;
		u32 rgb = OUTLINE_RGB[i];
		bool chosen = shown == i;
		if (chosen) fillRect(fb, width, x, y + 4 + down, w, PLUGIN_ROW_H - 10 - down, 255, 255, 255);
		fillRect(fb, width, x + 2, y + 6 + down, w - 4, PLUGIN_ROW_H - 14 - down, 0, 0, 0);
		fillRect(fb, width, x + 3, y + 7 + down, w - 6, PLUGIN_ROW_H - 16 - down, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb);
	}
	if (label[0]) drawFitted(fb, width, &smallFont, label, 16, y + 3, right - 24, 200, 184, 150);
}

// Less on the left of the number and more on the right of it.
static void drawPluginSteps(u8* fb, int width, int row, int at) {
	const int right = width - SCROLL_W - 6, left = right - PLUGIN_VALUE_W - 4, y = PAGE_TOP + 2 + row * PLUGIN_ROW_H - pageScroll;
	char text[8];
	skinButton(fb, width, 8, y, right - 8, PLUGIN_ROW_H - 2, SKIN_PLAIN);
	drawFitted(fb, width, &panelFont, PLUGIN_SETTINGS[at].name, 16, y + 5, left - 20, 255, 255, 255);
	drawFitted(fb, width, &smallFont, PLUGIN_SETTINGS[at].does, 16, y + 21, left - 20, 200, 184, 150);
	for (int i = 0; i < 2; i++) {
		int x = i ? left + PLUGIN_VALUE_W - PLUGIN_STEP_W : left, mx = x + PLUGIN_STEP_W / 2, my = y + PLUGIN_ROW_H / 2 - 1;
		skinButton(fb, width, x, y + 7, PLUGIN_STEP_W, PLUGIN_ROW_H - 16, SKIN_PLAIN);
		fillRect(fb, width, mx - 4, my - 1, 9, 2, 255, 255, 255);
		if (i) fillRect(fb, width, mx - 1, my - 4, 2, 9, 255, 255, 255);
	}
	snprintf(text, sizeof(text), "%d", metroSteps(PLUGIN_SETTINGS[at].pref));
	drawText(fb, width, left + (PLUGIN_VALUE_W - textWidth(text)) / 2, y + 14, text, 255, 255, 255);
}

static void drawPluginInside(u8* fb, int width) {
	int rows = pluginRows(), y = PAGE_TOP + 2 + rows * PLUGIN_ROW_H;
	char text[64], marked[32];
	for (int row = 0; row < rows; row++) {
		int at = pluginSettingAt(row), top = PAGE_TOP + 2 + row * PLUGIN_ROW_H - pageScroll;
		if (top + PLUGIN_ROW_H <= PAGE_TOP || top >= SCREEN_H) continue;
		if (PLUGIN_SETTINGS[at].colours) {
			const int group = PLUGIN_SETTINGS[at].colours;
			drawPluginColours(fb, width, row, group < TILE_COLOURS ? outlineColour(group - 1) : group < METRO_COLOURS ? tileColour(group - TILE_COLOURS) : metroColour(group - METRO_COLOURS), PLUGIN_SETTINGS[at].does);
			continue;
		}
		if (PLUGIN_SETTINGS[at].steps) {
			drawPluginSteps(fb, width, row, at);
			continue;
		}
		const char *does = PLUGIN_SETTINGS[at].does, *value = text;
		const int pref = PLUGIN_SETTINGS[at].pref, *number = PLUGIN_SETTINGS[at].number;
		if (number && *number) xpNumber(text, sizeof(text), *number);
		else if (number) value = PLUGIN_SETTINGS[at].zero;
		else if (PLUGIN_SETTINGS[at].run) {
			if (pluginRunCount(at)) snprintf(text, sizeof(text), "%s", pluginSure ? "Sure?" : "Clear");
			else value = "None";
			if (PLUGIN_SETTINGS[at].plugin == PREF_TILES) {
				snprintf(marked, sizeof(marked), "%d of %d marked.", tileMarkCount, TILE_MARKS);
				does = marked;
			}
		} else {
			value = PLUGIN_SETTINGS[at].choices[prefs[pref] & 3];
			if (!value) value = PLUGIN_SETTINGS[at].choices[0];
			if (pref == PREF_METRO_SOUND && !audioReady) does = audioNoFirmware ? "No sound. Run DSP1 once." : "No sound on this console.";
			// The list is only got and kept from a start of the game on.
			if (!groundPriceCount && ((pref == PREF_WORTH_PRICE && prefs[pref] == 1) || (pref == PREF_GROUND_PRICE && prefs[pref] == 0 && prefs[PREF_GROUND]))) does = "Restart the game for prices.";
		}
		drawPluginSetting(fb, width, row, PLUGIN_SETTINGS[at].name, does, value, !PLUGIN_SETTINGS[at].toggle ? SKIN_PLAIN : strcmp(value, "On") ? SKIN_NO : SKIN_YES);
	}
	for (int i = 0; i < PLUGIN_NOTE_COUNT; i++) {
		if (PLUGIN_NOTES[i].plugin != PLUGINS[pluginInside].pref) continue;
		for (int k = 0; k < 4 && PLUGIN_NOTES[i].lines[k]; k++, y += PLUGIN_NOTE_LINE_H) drawFitted(fb, width, &smallFont, PLUGIN_NOTES[i].lines[k], 10, y + 6 - pageScroll, width - SCROLL_W - 18, 230, 214, 180);
		y += 8;
	}
	if (!PLUGINS[pluginInside].from) return;
	// At the foot of the page, or after the last setting where they do not all fit.
	if (y < PAGE_BOTTOM - PLUGIN_CREDIT_H + 2) y = PAGE_BOTTOM - PLUGIN_CREDIT_H + 2;
	snprintf(text, sizeof(text), "Adapted from \"%s\" by \"%s\".", PLUGINS[pluginInside].from, PLUGINS[pluginInside].by);
	drawFitted(fb, width, &smallFont, text, 10, y - pageScroll, width - SCROLL_W - 18, 170, 155, 125);
}

static void drawPlugins(u8* fb, int width) {
	const int right = width - SCROLL_W - 6;
	if (pluginInside >= 0) drawPluginInside(fb, width);
	else for (int i = 0; i < PLUGIN_COUNT; i++) {
		int y = PAGE_TOP + 2 + i * PLUGIN_ROW_H - pageScroll;
		if (y + PLUGIN_ROW_H <= PAGE_TOP || y >= SCREEN_H) continue;
		bool on = prefs[PLUGINS[i].pref] != 0;
		const char* state = on ? "On" : "Off";
		const int words = right - CONTROL_STATE_W - 24;
		skinButton(fb, width, 8, y, right - 8, PLUGIN_ROW_H - 2, SKIN_PLAIN); // raised, since all of it can be pressed
		drawFitted(fb, width, &panelFont, PLUGINS[i].name, 16, y + 5, words, 255, 255, 255);
		drawFitted(fb, width, &smallFont, PLUGINS[i].does, 16, y + 21, words, 200, 184, 150);
		skinButton(fb, width, right - CONTROL_STATE_W - 4, y + 7, CONTROL_STATE_W, PLUGIN_ROW_H - 16, on ? SKIN_YES : SKIN_NO);
		drawText(fb, width, right - CONTROL_STATE_W - 4 + (CONTROL_STATE_W - textWidth(state)) / 2, y + 14, state, 255, 255, 255);
	}
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	drawFitted(fb, width, &overheadFont, pluginInside >= 0 ? PLUGINS[pluginInside].name : "Plugins", 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, pluginInside >= 0 ? "Back" : "Close", false);
	drawFitted(fb, width, &smallFont, pluginInside >= 0 ? pluginRows() ? "Tap a setting to change it." : "There is nothing to set for this one." : "Tap a plugin to open its settings.", 6, PAGE_BUTTON_Y + 1, width - 12, 200, 184, 150);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, pluginsTotal(width));
}
