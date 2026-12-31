// What a prayer or an attack style does, or the experience in a skill, in a box beside it: while the cursor rests on it, or
// while the stylus is held on it. A press with the stylus counts when it lifts, unless the box came up, so that reading about
// a prayer never turns it on.

#define PANEL_TIP_HOLD_MS LONG_PRESS_MS
#define PANEL_TIP_REST_MS 300
#define PANEL_TIP_LINES 5
#define PANEL_TIP_LINE_H 13

static struct {
	int component; // -1 for none; in the stats tab the place of the skill
	int tab;
	long stats; // the experience it was written from
	int count;
	char lines[PANEL_TIP_LINES][48]; // the first is its name
} panelTip = {-1};

static struct {
	bool active, showing;
	int startX, startY, component, tab, offSamples;
	u32 startMs;
} tipTouch;

// The prayers in the order of their components, which start at 5 and have a glow between them. The numbers are the server's.
static const struct { u8 level; const char* does; } PRAYER_TIPS[] = {
	{1, "+5% Defence"}, {4, "+5% Strength"}, {7, "+5% Attack"}, {8, "+5% Ranged"}, {9, "+5% Magic"},
	{10, "+10% Defence"}, {13, "+10% Strength"}, {16, "+10% Attack"},
	{19, "Restores lowered stats twice as fast,\nbut not Hitpoints, Prayer or Summoning"}, {22, "Restores Hitpoints twice as fast"},
	{25, "Keeps one more item if you die"}, {26, "+10% Ranged"}, {27, "+10% Magic"},
	{28, "+15% Defence"}, {31, "+15% Strength"}, {34, "+15% Attack"},
	{37, "Protects from magic attacks"}, {40, "Protects from ranged attacks"}, {43, "Protects from melee attacks"},
	{44, "+15% Ranged"}, {45, "+15% Magic"},
	{46, "Damages enemies next to you if you die"}, {49, "Heals you when below 10% Hitpoints,\nbut uses up all your Prayer points"},
	{52, "Your hits also lower the enemy's Prayer,\nby a quarter of the damage"}, {35, "Protects from summoned creatures"},
	{60, "+15% Attack, +18% Strength,\n+20% Defence"}, {70, "+20% Attack, +23% Strength,\n+25% Defence"},
};
#define PRAYER_TIP_COUNT ((int)(sizeof(PRAYER_TIPS) / sizeof(PRAYER_TIPS[0])))

// The prayer or combat button at a point, by its component, or the skill, by its place. -1 for none.
static int panelTipAt(int x, int y, int width) {
	if (!online || net.inLobby || !tabInFront() || tabEmpty(panelTab)) return -1;
	if (panelTab == TAB_PRAYER && gridOwner == TAB_PRAYER) {
		int cell = gridCellAt(x, y, width);
		return cell < 0 ? -1 : gridCells[cell].component;
	}
	if (panelTab == TAB_STATS) return statsPlaceAt(x, y, width);
	if (panelTab != TAB_COMBAT || !combatLoaded || combatChoosing) return -1;
	int button = combatButtonAt(x, y, width);
	return button < 0 ? -1 : combatButtons[button].component;
}

// Where it is now, since the tab may have been worked out again. False if it is gone.
static bool panelTipPlace(int width, int* x, int* y, int* w, int* h) {
	if (panelTip.component < 0 || panelTip.tab != panelTab || !tabInFront() || tabEmpty(panelTab)) return false;
	if (panelTab == TAB_PRAYER) {
		for (int i = 0; i < gridCount; i++) {
			if (gridCells[i].component != panelTip.component) continue;
			gridPlace(i, width, x, y);
			*w = *h = gridCellSize;
			return true;
		}
	} else if (panelTab == TAB_STATS) {
		statsCell(panelTip.component, width, x, y);
		*w = STATS_CELL_W;
		*h = STATS_CELL_H;
		return true;
	} else if (panelTab == TAB_COMBAT && !combatChoosing) {
		for (int i = 0; i < combatButtonCount; i++) {
			if (combatButtons[i].component != panelTip.component) continue;
			combatPlace(i, width, x, y, w);
			*h = COMBAT_BUTTON_H;
			return true;
		}
	}
	return false;
}

static void panelTipLine(const char* text, int length) {
	while (length > 0 && (*text == ' ' || *text == '(')) {
		text++;
		length--;
	}
	while (length > 0 && (text[length - 1] == ' ' || text[length - 1] == ')')) length--;
	if (length <= 0 || panelTip.count >= PANEL_TIP_LINES) return;
	char* line = panelTip.lines[panelTip.count];
	snprintf(line, sizeof(panelTip.lines[0]), "%.*s", length, text);
	if (panelTip.count == 1 && strcmp(line, panelTip.lines[0]) == 0) return; // a bow's styles are called what they are
	static const char* const DAMAGE[] = {"Stab", "Slash", "Crush", "Ranged", "Magic"};
	for (int i = 0; i < 5 && panelTip.count > 0; i++) if (strcmp(line, DAMAGE[i]) == 0) strcat(line, " damage");
	panelTip.count++;
}

// The game's own text for a combat button, such as "(Accurate)<br>(Slash)<br>(Attack XP)". For the special attack it lies
// in the same layer as the button, and for the rest over all of them.
static const char* combatTipText(const CombatButton* b) {
	const IfaceComponent* button = &combatIface.components[b->component];
	int x, y;
	combatMiddle(button, &x, &y);
	for (int i = 0; i < combatIface.count; i++) {
		const IfaceComponent* c = &combatIface.components[i];
		if (c->type != COMP_TOOLTIP || !c->text) continue;
		if (b->special ? c->parent == button->parent && strstr(c->text, "special") != NULL
			: c->parent == -1 && x >= c->x && y >= c->y && x < c->x + c->width && y < c->y + c->height) return c->text;
	}
	return NULL;
}

// Such as "Next level at: 13,034,431".
static void panelTipNumber(const char* label, int number) {
	char line[48];
	if (number >= 1000000) snprintf(line, sizeof(line), "%s %d,%03d,%03d", label, number / 1000000, number / 1000 % 1000, number % 1000);
	else if (number >= 1000) snprintf(line, sizeof(line), "%s %d,%03d", label, number / 1000, number % 1000);
	else snprintf(line, sizeof(line), "%s %d", label, number);
	panelTipLine(line, (int)strlen(line));
}

static void panelTipSkill(int place) {
	int skill = SKILL_PLACES[place].skill, xp = net.skillXp[skill], level = baseLevel(skill);
	panelTipLine(SKILL_PLACES[place].name, (int)strlen(SKILL_PLACES[place].name));
	panelTipNumber("XP:", xp);
	if (level >= 99) return;
	panelTipNumber("Next level at:", skillXpTable[level - 1]);
	panelTipNumber("XP to go:", skillXpTable[level - 1] - xp);
}

static void panelTipSet(int component) {
	// Experience goes on coming in while the box is up.
	bool stale = component >= 0 && panelTab == TAB_STATS && panelTip.stats != net.statVersion;
	if (component == panelTip.component && panelTab == panelTip.tab && !stale) return;
	panelTip.stats = net.statVersion;
	panelTip.component = component;
	panelTip.tab = panelTab;
	panelTip.count = 0;
	panelDirty = true;
	if (component < 0) return;
	if (panelTab == TAB_STATS) {
		panelTipSkill(component);
		return;
	}
	if (panelTab == TAB_PRAYER) {
		int which = (component - 5) / 2;
		for (int i = 0; i < gridCount; i++) if (gridCells[i].component == component) panelTipLine(gridCells[i].name, (int)strlen(gridCells[i].name));
		if (which < 0 || which >= PRAYER_TIP_COUNT) return;
		const char *does = PRAYER_TIPS[which].does, *second = strchr(does, '\n');
		panelTipLine(does, second ? (int)(second - does) : (int)strlen(does));
		if (second) panelTipLine(second + 1, (int)strlen(second + 1));
		char needs[48];
		int level = PRAYER_TIPS[which].level;
		snprintf(needs, sizeof(needs), level >= 60 ? "Needs level %d Prayer, %d Defence" : "Needs level %d Prayer", level, level == 60 ? 65 : 70);
		panelTipLine(needs, (int)strlen(needs));
		return;
	}
	for (int i = 0; i < combatButtonCount; i++) {
		const CombatButton* b = &combatButtons[i];
		if (b->component != component) continue;
		const char *name = b->special ? "Special Attack" : b->label, *at = combatTipText(b);
		panelTipLine(name, (int)strlen(name));
		while (at && *at) {
			const char* end = strstr(at, "<br>");
			panelTipLine(at, end ? (int)(end - at) : (int)strlen(at));
			at = end ? end + 4 : NULL;
		}
	}
}

static void panelTipCancel(void) {
	if (tipTouch.showing) panelTipSet(-1);
	tipTouch.active = tipTouch.showing = false;
}

static bool panelTipTouching(void) {
	return tipTouch.active;
}

static bool panelTipTouchBegin(int x, int y) {
	int component = panelTipAt(x, y, 320);
	if (component < 0) return false;
	tipTouch.active = true;
	tipTouch.showing = false;
	tipTouch.startX = x;
	tipTouch.startY = y;
	tipTouch.component = component;
	tipTouch.tab = panelTab;
	tipTouch.offSamples = 0;
	tipTouch.startMs = (u32)nowMs();
	return true;
}

static void handlePanelTipTouch(u32 held, touchPosition touch) {
	if (panelTab != tipTouch.tab || !tabInFront()) { // something came up, or L or R turned to another tab
		panelTipCancel();
		return;
	}
	if (held & KEY_TOUCH) {
		if (touch.px == 0 && touch.py == 0) return; // noise, as everywhere else
		int at = panelTipAt(touch.px, touch.py, 320);
		if (tipTouch.showing) { // it goes along to whatever the stylus is moved to
			if (at >= 0) panelTipSet(at);
			return;
		}
		tipTouch.offSamples = at == tipTouch.component ? 0 : tipTouch.offSamples + 1;
		if (tipTouch.offSamples >= 2) panelTipCancel(); // moved away, so it was not meant
		else if ((u32)nowMs() - tipTouch.startMs >= PANEL_TIP_HOLD_MS) {
			tipTouch.showing = true;
			panelTipSet(tipTouch.component);
		}
		return;
	}
	bool press = !tipTouch.showing && panelTipAt(tipTouch.startX, tipTouch.startY, 320) == tipTouch.component;
	panelTipCancel();
	if (press) pressPanel(tipTouch.startX, tipTouch.startY, 320);
}

// Every frame: the cursor, while the panel is on its screen.
static void panelTipHover(void) {
	static int resting = -1;
	static u32 since = 0;
	if (tipTouch.active) return;
	int at = gameOnBottom && !menuOpen ? panelTipAt((int)cursorX, (int)cursorY, 400) : -1;
	if (at != resting) {
		resting = at;
		since = (u32)nowMs();
	}
	// From one to the next it follows at once.
	if (at < 0) panelTipSet(-1);
	else if (panelTip.component >= 0 || (u32)nowMs() - since >= PANEL_TIP_REST_MS) panelTipSet(at);
}

// The box the original has for such texts: black on pale yellow.
static void drawPanelTip(u8* fb, int width) {
	int x, y, w, h;
	if (!fontsLoaded || panelTip.count == 0 || !panelTipPlace(width, &x, &y, &w, &h)) return;
	int wide = 0, high = panelTip.count * PANEL_TIP_LINE_H + 5;
	for (int i = 0; i < panelTip.count; i++) {
		int line = font_width(i ? &panelFont : &overheadFont, panelTip.lines[i]);
		if (line > wide) wide = line;
	}
	wide += 12;
	// Above, where a hand does not cover it, if there is room.
	int left = x + w / 2 - wide / 2, top = y - high - 3;
	if (top < 1) top = y + h + 3;
	if (left + wide > width - 2) left = width - 2 - wide;
	if (left < 2) left = 2;
	fillRect(fb, width, left, top, wide, high, 0, 0, 0);
	fillRect(fb, width, left + 1, top + 1, wide - 2, high - 2, 255, 255, 160);
	for (int i = 0; i < panelTip.count; i++)
		drawPlainFont(fb, width, i ? &panelFont : &overheadFont, panelTip.lines[i], left + 6, top + 3 + i * PANEL_TIP_LINE_H, i ? 0 : 110, 0, 0);
}
