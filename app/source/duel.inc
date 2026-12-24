// Duels: choosing friendly or staked, the rules and stakes, the last look before the fight, and winning. The server
// decides everything; the rules are bits of one variable and pressing one asks for it to change, for both players.

#define DUEL_PICK_SCREEN 640
#define DUEL_STAKE_SCREEN 631
#define DUEL_FRIENDLY_SCREEN 637
#define DUEL_STAKE_CONFIRM 626
#define DUEL_FRIENDLY_CONFIRM 639
#define DUEL_STAKE_WON 634
#define DUEL_FRIENDLY_WON 633
#define DUEL_RULE_VARP 286
#define DUEL_PICK_VARP 283
#define DUEL_RULES 12
#define DUEL_WORN 11
#define DUEL_BUTTON_W 51
#define DUEL_CELL_H 27
#define DUEL_ROWS 96
#define DUEL_ROW_H 13
#define ITEMS_SCRIPT 150 // fills a component with a container: its component, then which container

enum { DUEL_VIEW_RULES, DUEL_VIEW_WORN }; // then the bag, your stake and theirs

typedef struct {
	const char* label;
	int bit, stake, friendly; // its bit in the variable, and its button on each screen
} DuelRule;

static const DuelRule DUEL_RULE_LIST[DUEL_RULES] = {
	{"No Ranged", 4, 29, 19}, {"No Melee", 5, 31, 21}, {"No Magic", 6, 33, 23}, {"Fun Weapons", 12, 35, 25},
	{"No Forfeit", 0, 37, 27}, {"No Drinks", 7, 39, 29}, {"No Food", 8, 41, 31}, {"No Prayer", 9, 43, 33},
	{"No Movement", 1, 45, 35}, {"Obstacles", 10, 47, 37}, {"No Special Attacks", 13, 50, 41}, {"Enable Summoning", 28, 52, 39},
};
static const DuelRule DUEL_WORN_LIST[DUEL_WORN] = {
	{"No Hats", 14, 57, 46}, {"No Capes", 15, 58, 47}, {"No Amulets", 16, 59, 48}, {"No Arrows", 27, 60, 49},
	{"No Weapons", 17, 61, 50}, {"No Bodies", 18, 62, 51}, {"No Shields", 19, 63, 52}, {"No Legs", 21, 64, 53},
	{"No Rings", 26, 65, 54}, {"No Boots", 24, 66, 55}, {"No Gloves", 23, 67, 56},
};

static int duelRowCount;
static struct { char text[64]; bool heading; } duelRows[DUEL_ROWS];

static int duelKind(void) {
	if (net_interface_is_open(&net, DUEL_PICK_SCREEN)) return PAGE_DUEL_PICK;
	if (net_interface_is_open(&net, DUEL_STAKE_SCREEN) || net_interface_is_open(&net, DUEL_FRIENDLY_SCREEN)) return PAGE_DUEL;
	if (net_interface_is_open(&net, DUEL_STAKE_CONFIRM) || net_interface_is_open(&net, DUEL_FRIENDLY_CONFIRM)) return PAGE_DUEL_CONFIRM;
	if (net_interface_is_open(&net, DUEL_STAKE_WON) || net_interface_is_open(&net, DUEL_FRIENDLY_WON)) return PAGE_DUEL_WON;
	return PAGE_NONE;
}

static bool duelHasPage(int id) {
	return id == DUEL_PICK_SCREEN || id == DUEL_STAKE_SCREEN || id == DUEL_FRIENDLY_SCREEN || id == DUEL_STAKE_CONFIRM || id == DUEL_FRIENDLY_CONFIRM || id == DUEL_STAKE_WON || id == DUEL_FRIENDLY_WON;
}

static bool duelStaked(void) {
	return net_interface_is_open(&net, pageKind == PAGE_DUEL ? DUEL_STAKE_SCREEN : pageKind == PAGE_DUEL_CONFIRM ? DUEL_STAKE_CONFIRM : DUEL_STAKE_WON);
}

// The server puts items in these screens under a new number every time, which only its script mentions.
static const NetInv* scriptItems(int iface, int component) {
	long opened = -1, first = net.scriptCount > NET_MAX_SCRIPTS ? net.scriptCount - NET_MAX_SCRIPTS : 0;
	for (int i = 0; i < net.subCount; i++) if (net.subs[i].id == iface) opened = net.subs[i].opened;
	if (opened < 0) return NULL;
	for (long i = net.scriptCount - 1; i >= first; i--) {
		const NetScript* s = &net.scripts[i % NET_MAX_SCRIPTS];
		if (s->order < opened) break;
		if (s->count > 2 && s->args[0] == ITEMS_SCRIPT && s->args[1] == (iface << 16 | component)) return net_inventory(&net, s->args[2]);
	}
	return NULL;
}

static const NetInv* duelInventory(void) {
	if (pageKind == PAGE_DUEL_WON) return duelStaked() ? scriptItems(DUEL_STAKE_WON, 33) : NULL;
	if (pageKind != PAGE_DUEL || duelView < DUEL_VIEW_BAG) return NULL;
	if (duelView == DUEL_VIEW_BAG) return net_inventory(&net, BAG_INVENTORY);
	return scriptItems(DUEL_STAKE_SCREEN, duelView == DUEL_VIEW_YOURS ? 103 : 104);
}

static bool duelScrolls(void) {
	return pageKind == PAGE_DUEL_WON || pageKind == PAGE_DUEL_CONFIRM || (pageKind == PAGE_DUEL && duelView >= DUEL_VIEW_BAG);
}

static void addDuelRow(const char* text, bool heading) {
	if (duelRowCount >= DUEL_ROWS) return;
	plainText(text, duelRows[duelRowCount].text, sizeof(duelRows[0].text));
	duelRows[duelRowCount++].heading = heading;
}

static void addDuelLines(int component) {
	const char* text = net_component_text(&net, component);
	while (text && *text) {
		const char* end = strstr(text, "<br>");
		size_t length = end ? (size_t)(end - text) : strlen(text);
		char raw[96];
		snprintf(raw, sizeof(raw), "%.*s", length < 95 ? (int)length : 95, text);
		if (raw[0]) addDuelRow(raw, false);
		text = end ? end + 4 : NULL;
	}
}

static void rebuildDuelConfirm(void) {
	bool staked = duelStaked();
	int iface = (staked ? DUEL_STAKE_CONFIRM : DUEL_FRIENDLY_CONFIRM) << 16;
	duelRowCount = 0;
	if (staked) {
		addDuelRow("Your stake:", true);
		addDuelLines(iface | 25);
		addDuelRow("Your opponent's stake:", true);
		addDuelLines(iface | 26);
	}
	addDuelRow("Before the duel starts:", true);
	for (int i = staked ? 28 : 16; i <= (staked ? 31 : 20); i++) addDuelLines(iface | i);
	addDuelRow("During the duel:", true);
	for (int i = staked ? 34 : 22; i <= (staked ? 44 : 32); i++) addDuelLines(iface | i);
}

static int duelTotal(void) {
	return duelRowCount * DUEL_ROW_H;
}

static void drawDuelStatus(u8* fb, int width, int component, int y) {
	char text[96], line[96];
	pageText(component, text, sizeof(text));
	const char* at = text;
	for (int row = 0; row < 2 && *at; row++) {
		size_t n = strlen(at);
		snprintf(line, sizeof(line), "%s", at);
		while (font_width(&smallFont, line) > width - 8) {
			while (n > 0 && line[n - 1] != ' ') n--;
			while (n > 0 && line[n - 1] == ' ') n--;
			if (n == 0) break;
			line[n] = 0;
		}
		drawCentred(fb, width, &smallFont, line, width / 2, y + row * 13, 255, 255, 0);
		at += strlen(line);
		while (*at == ' ') at++;
	}
}

static void drawDuelRules(u8* fb, int width) {
	const DuelRule* list = duelView == DUEL_VIEW_RULES ? DUEL_RULE_LIST : DUEL_WORN_LIST;
	int count = duelView == DUEL_VIEW_RULES ? DUEL_RULES : DUEL_WORN;
	for (int i = 0; i < count; i++) {
		int w = width / 2, x = i % 2 * w, y = PAGE_TOP + i / 2 * DUEL_CELL_H;
		bool on = (u32)net.varps[DUEL_RULE_VARP] >> list[i].bit & 1;
		skinCell(fb, width, x + 2, y + 1, w - 4, DUEL_CELL_H - 2, on ? SKIN_LIT : SKIN_PLAIN);
		fillRect(fb, width, x + 8, y + 6, 15, 15, 150, 130, 90);
		skinShade(fb, width, x + 9, y + 7, 13, 13);
		if (on) for (int k = 0; k < 10; k++) { // a tick
			int tx = x + 10 + k, ty = k < 4 ? y + 12 + k : y + 18 - k;
			fillRect(fb, width, tx, ty, 2, 3, 90, 220, 90);
		}
		drawFontText(fb, width, &smallFont, list[i].label, x + 29, y + 7, 255, on ? 255 : 220, on ? 120 : 190);
	}
}

static void drawDuel(u8* fb, int width) {
	bool staked = duelStaked();
	int iface = (staked ? DUEL_STAKE_SCREEN : DUEL_FRIENDLY_SCREEN) << 16;
	if (duelView >= DUEL_VIEW_BAG) drawPageGrid(fb, width);
	else drawDuelRules(fb, width);
	char name[32], level[8], title[64];
	pageText(iface | (staked ? 25 : 16), name, sizeof(name));
	pageText(iface | (staked ? 27 : 18), level, sizeof(level));
	snprintf(title, sizeof(title), "Duel with %s (level %s)", name, level);
	drawPageHead(fb, width, "");
	drawFitted(fb, width, &overheadFont, title, 6, 3, width - CLOSE_W - 12, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "", false);
	drawText(fb, width, width - 2 - (CLOSE_W + textWidth("Decline")) / 2, 6, "Decline", 255, 200, 200);
	static const char* const LABELS[] = {"Rules", "Worn", "Bag", "Yours", "Theirs", "Accept"};
	for (int i = 0; i < 6; i++) if (staked || i < 2 || i == 5) drawBoxButton(fb, width, 1 + i * (DUEL_BUTTON_W + 2), PAGE_BUTTON_Y, DUEL_BUTTON_W, PAGE_BUTTON_H, LABELS[i], i == duelView);
	if (duelView >= DUEL_VIEW_BAG) {
		const NetInv* inv = duelInventory();
		if (!inv || pageSlots() == 0) drawCentred(fb, width, &smallFont, duelView == DUEL_VIEW_BAG ? "Nothing to stake" : "Nothing staked", (width - SCROLL_W) / 2, 110, 200, 190, 170);
		drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, pageTotal(width));
		char status[96];
		pageText(iface | (staked ? 28 : 45), status, sizeof(status));
		if (status[0]) skinShade(fb, width, 0, PAGE_BOTTOM - 28, width - SCROLL_W, 28);
	}
	drawDuelStatus(fb, width, iface | (staked ? 28 : 45), PAGE_BOTTOM - 27);
}

static void drawDuelConfirm(u8* fb, int width) {
	skinPanel(fb, width, 0, 0, width, SCREEN_H);
	for (int i = 0; i < duelRowCount; i++) {
		int y = DUEL_CONFIRM_TOP + i * DUEL_ROW_H - pageScroll;
		if (y < DUEL_CONFIRM_TOP || y + DUEL_ROW_H > DUEL_CONFIRM_BOTTOM) continue;
		drawFitted(fb, width, &smallFont, duelRows[i].text, duelRows[i].heading ? 6 : 16, y, width - SCROLL_W - 22, 255, 255, duelRows[i].heading ? 0 : 255);
	}
	drawFontText(fb, width, &overheadFont, "Are you sure you want to fight?", 6, 3, 255, 152, 31);
	drawScrollBar(fb, width, DUEL_CONFIRM_TOP, DUEL_CONFIRM_BOTTOM, pageScroll, duelTotal());
	char status[64];
	pageText(duelStaked() ? DUEL_STAKE_CONFIRM << 16 | 45 : DUEL_FRIENDLY_CONFIRM << 16 | 33, status, sizeof(status));
	drawCentred(fb, width, &smallFont, status, width / 2, 201, 255, 255, 0);
	skinButton(fb, width, 8, 216, 146, 21, SKIN_YES);
	skinButton(fb, width, width - 154, 216, 146, 21, SKIN_NO);
	skinLabel(fb, width, 8, 216, 146, 21, "Accept", "Accept", 255, 255, 255);
	skinLabel(fb, width, width - 154, 216, 146, 21, "Decline", "Decline", 255, 255, 255);
}

static void drawDuelWon(u8* fb, int width) {
	bool staked = duelStaked();
	int iface = (staked ? DUEL_STAKE_WON : DUEL_FRIENDLY_WON) << 16;
	drawPageGrid(fb, width);
	drawPageHead(fb, width, "You are victorious!");
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, staked ? "Claim" : "Close", staked);
	char name[32], level[8], line[80];
	pageText(iface | (staked ? 23 : 22), name, sizeof(name));
	pageText(iface | (staked ? 22 : 21), level, sizeof(level));
	snprintf(line, sizeof(line), "You defeated %s (level %s).%s", name, level, staked ? " The spoils:" : "");
	drawFontText(fb, width, &smallFont, line, 6, PAGE_BUTTON_Y + 1, 255, 255, 255);
	if (!staked) drawCentred(fb, width, &smallFont, "It was a friendly duel, so nothing was at stake.", width / 2, 110, 200, 190, 170);
	else if (pageSlots() == 0) drawCentred(fb, width, &smallFont, "Nothing was staked.", width / 2, 110, 200, 190, 170);
	if (staked) drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, pageTotal(width));
}

static void drawDuelPick(u8* fb, int width) {
	skinPanel(fb, width, 0, 0, width, SCREEN_H);
	drawPageHead(fb, width, "Challenge to a duel");
	bool staked = ((u32)net.varps[DUEL_PICK_VARP] >> 26 & 3) == 2;
	drawBoxButton(fb, width, width / 2 - 110, 60, 220, 36, "Friendly duel", !staked);
	drawBoxButton(fb, width, width / 2 - 110, 104, 220, 36, "Staked duel", staked);
	drawCentred(fb, width, &smallFont, staked ? "The winner takes what both players stake." : "Nothing is lost or won.", width / 2, 148, 255, 255, 255);
	skinButton(fb, width, width / 2 - 110, 176, 220, 36, SKIN_YES);
	drawCentred(fb, width, &overheadFont, "Challenge!", width / 2, 187, 255, 255, 255);
}

static void drawDuelPage(u8* fb, int width) {
	if (pageKind == PAGE_DUEL) drawDuel(fb, width);
	else if (pageKind == PAGE_DUEL_CONFIRM) drawDuelConfirm(fb, width);
	else if (pageKind == PAGE_DUEL_WON) drawDuelWon(fb, width);
	else drawDuelPick(fb, width);
}

static void duelPress(int iface, int button) {
	net_button(&net, iface, button);
	actionsSent++;
}

static void duelClose(void) {
	net_close_modal(&net); // declines, or takes the winnings
	actionsSent++;
}

// Everything but the items and the scroll bar. Returns false for those.
static bool pressDuel(int x, int y, int width) {
	bool staked = duelStaked();
	if (pageKind == PAGE_DUEL_CONFIRM) {
		if (y >= 214 && x >= 8 && x < 154) duelPress(staked ? DUEL_STAKE_CONFIRM : DUEL_FRIENDLY_CONFIRM, staked ? 53 : 35);
		else if (y >= 214 && x >= width - 154 && x < width - 8) duelClose();
		else if (x >= width - SCROLL_W && y >= DUEL_CONFIRM_TOP && y < DUEL_CONFIRM_BOTTOM) {
			int step = y < DUEL_CONFIRM_TOP + 18 ? -SCROLL_STEP : y >= DUEL_CONFIRM_BOTTOM - 18 ? SCROLL_STEP : 0;
			scrollList(&pageScroll, pageScroll + step, DUEL_CONFIRM_BOTTOM - DUEL_CONFIRM_TOP, duelTotal());
		}
		return true;
	}
	if (y < PAGE_BUTTON_Y && x >= width - CLOSE_W - 2) {
		duelClose();
		return true;
	}
	if (pageKind == PAGE_DUEL_PICK) {
		if (x < width / 2 - 110 || x >= width / 2 + 110) return true;
		int button = y >= 60 && y < 96 ? 18 : y >= 104 && y < 140 ? 19 : y >= 176 && y < 212 ? 20 : -1;
		if (button >= 0) duelPress(DUEL_PICK_SCREEN, button);
		return true;
	}
	if (pageKind == PAGE_DUEL_WON) return y < PAGE_TOP;
	int iface = staked ? DUEL_STAKE_SCREEN : DUEL_FRIENDLY_SCREEN;
	if (y < PAGE_TOP) {
		int button = (x - 1) / (DUEL_BUTTON_W + 2);
		if (y < PAGE_BUTTON_Y || x < 1 || button > 5) return true;
		if (button == 5) duelPress(iface, staked ? 102 : 83);
		else if (staked || button < 2) {
			duelView = button;
			pageScroll = 0;
			panelDirty = true;
		}
		return true;
	}
	if (duelView >= DUEL_VIEW_BAG) return false;
	int at = (y - PAGE_TOP) / DUEL_CELL_H * 2 + (x >= width / 2);
	if (at >= (duelView == DUEL_VIEW_RULES ? DUEL_RULES : DUEL_WORN)) return true;
	const DuelRule* rule = duelView == DUEL_VIEW_RULES ? &DUEL_RULE_LIST[at] : &DUEL_WORN_LIST[at];
	duelPress(iface, staked ? rule->stake : rule->friendly);
	return true;
}
