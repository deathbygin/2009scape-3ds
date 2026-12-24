// The bank's tabs and its search, and moving things from place to place. The bank is one long row of items: tab 1
// first, then 2 and so on, then whatever is in no tab. The server says how long each tab is and which one is open.
// Searching is done here, as in the original, and sends nothing.

#define BANK_SCREEN 762
#define BANK_ITEMS 73
#define BANK_ALL_BUTTON 41 // and each tab's button is two less than the one before
#define BANK_INSERT_BUTTON 14
#define BANK_DEPOSIT_BUTTON 18
#define BANK_INSERT_VARP 304
#define BANK_TABS 8
#define BANK_SIZE_VARBIT 4885
#define BANK_OPEN_VARBIT 4893
#define BANK_TAB_W 35
#define BANK_COLLAPSE 196
#define BANK_VIEW_ALL -2  // not an opcode, and nor is BANK_MOVE, which picks an item up for the next tap to place
#define BANK_NEW_HINT_SCRIPT 1481 // says how a tab is made
#define BANK_FIND_MS 12   // the most time one frame spends reading names

static int bankMoving = -1, bankShown = -1, bankMovingItem, bankFindAt;
static char bankFind[24];
static signed char bankMatch[NET_INV_SIZE];

static int bankTabSize(int tab) {
	return tab < 1 || tab > BANK_TABS ? 0 : cs2_get_varbit(BANK_SIZE_VARBIT + tab - 1);
}

static int bankTabStart(int tab) {
	int start = 0;
	for (int i = 1; i < tab; i++) start += bankTabSize(i);
	return start;
}

static int bankTabCount(void) {
	int count = 0;
	while (count < BANK_TABS && bankTabSize(count + 1) > 0) count++;
	return count;
}

// 0 is everything. A tab that has just been emptied shows everything too.
static int bankTabOpen(void) {
	int tab = cs2_get_varbit(BANK_OPEN_VARBIT) - 1;
	return bankTabSize(tab) > 0 ? tab : 0;
}

// The server goes on thinking a tab is open after it has gone. Left like that, the next thing put in would start a new
// tab, so pressing anything that adds or moves items goes back to everything first.
static void bankSettle(void) {
	int tab = cs2_get_varbit(BANK_OPEN_VARBIT) - 1;
	if (tab > 0 && bankTabSize(tab) == 0) net_button(&net, BANK_SCREEN, BANK_ALL_BUTTON);
}

static void bankForget(void) {
	bankMoving = -1;
	bankFind[0] = 0;
	bankShown = -1;
}

static bool nameHas(const char* name, const char* words) {
	size_t length = strlen(words);
	for (; *name; name++) if (strncasecmp(name, words, length) == 0) return true;
	return false;
}

static void bankRebuild(void) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	int tab = bankTabOpen(), from = 0, to = inv ? inv->count : 0;
	bankViewCount = 0;
	if (tab > 0 && !bankFind[0]) {
		from = bankTabStart(tab);
		if (to > from + bankTabSize(tab)) to = from + bankTabSize(tab);
	}
	for (int slot = from; slot < to; slot++) if (inv->items[slot] >= 0 && (!bankFind[0] || bankMatch[slot] > 0)) bankView[bankViewCount++] = (short)slot;
}

// Returns true if what is shown may have changed.
static bool updateBank(bool changed) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	if (bankMoving >= 0 && (!inv || bankMoving >= inv->count || inv->items[bankMoving] != bankMovingItem)) bankMoving = -1;
	if (changed) bankFindAt = 0;
	bool looked = false;
	if (bankFind[0] && inv) {
		u32 start = (u32)nowMs();
		while (bankFindAt < inv->count && (u32)nowMs() - start < BANK_FIND_MS) {
			int item = inv->items[bankFindAt];
			bankMatch[bankFindAt++] = item >= 0 && nameHas(itemName(item), bankFind);
			looked = true;
		}
	}
	int tab = bankTabOpen();
	if (!changed && !looked && tab == bankShown) return false;
	if (tab != bankShown) pageScroll = 0;
	bankShown = tab;
	bankRebuild();
	return true;
}

static bool bankSearching(void) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	return bankFind[0] && inv && bankFindAt < inv->count;
}

// One more place than there are tabs, which is how a new tab is made.
static int bankTabCells(void) {
	int count = bankTabCount();
	return 1 + count + (count < BANK_TABS);
}

static bool bankTabIcons(void) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	for (int tab = 1; inv && tab <= bankTabCount(); tab++) {
		int slot = bankTabStart(tab);
		if (slot < inv->count && inv->items[slot] >= 0 && ensureIcon(inv->items[slot], inv->amounts[slot])) return true;
	}
	return false;
}

static void drawHalfIcon(u8* fb, int width, int id, int amount, int x, int y) {
	const CachedIcon* icon = findIcon(id, iconStack(id, amount));
	for (int py = 0; icon && py < ICON_H / 2; py++)
		for (int px = 0; px < ICON_W / 2; px++) {
			u32 r = 0, g = 0, b = 0, n = 0;
			for (int k = 0; k < 4; k++) {
				u32 c = icon->pixels[(py * 2 + k / 2) * ICON_W + px * 2 + k % 2];
				if (!c) continue;
				r += c >> 16 & 255;
				g += c >> 8 & 255;
				b += c & 255;
				n++;
			}
			if (n) putPixel(fb, width, x + px, y + py, (u8)(r / n), (u8)(g / n), (u8)(b / n));
		}
}

static void drawBankTabs(u8* fb, int width) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	skinPanel(fb, width, 0, PAGE_TOP - 1, width, BANK_TABS_H);
	int cells = bankTabCells(), count = bankTabCount(), open = bankFind[0] ? -1 : bankTabOpen();
	for (int tab = 0; tab < cells; tab++) {
		int x = 2 + tab * BANK_TAB_W, y = PAGE_TOP;
		bool lit = tab == open && bankMoving < 0;
		drawBoxButton(fb, width, x, y, BANK_TAB_W - 2, BANK_TABS_H - 3, tab == 0 ? (bankMoving >= 0 ? "Main" : "All") : tab > count ? (bankMoving >= 0 ? "New" : "+") : "", lit);
		if (tab == 0 || tab > count) continue;
		int slot = bankTabStart(tab);
		if (inv && slot < inv->count && inv->items[slot] >= 0) drawHalfIcon(fb, width, inv->items[slot], inv->amounts[slot], x + 3, y + 2);
		char number[4];
		snprintf(number, sizeof(number), "%d", tab);
		drawFontText(fb, width, &smallFont, number, x + BANK_TAB_W - 11, y + 5, 255, 255, 255);
	}
}

static void bankTitle(char* out, size_t size) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	int used = 0;
	for (int i = 0; inv && i < inv->count; i++) used += inv->items[i] >= 0;
	if (bankMoving >= 0) snprintf(out, size, "Move %.30s", itemName(bankMovingItem));
	else if (bankSearching()) snprintf(out, size, "Searching...");
	else if (bankFind[0] && !pageOnBag) snprintf(out, size, "%d with '%s'", bankViewCount, bankFind);
	else snprintf(out, size, "Bank %d/%d", used, inv ? inv->count : 0);
}

static void drawBankButtons(u8* fb, int width) {
	if (bankMoving >= 0) {
		pageButton(fb, width, 4, "Cancel", false);
		pageButton(fb, width, 8 + PAGE_BUTTON_W, net.varps[BANK_INSERT_VARP] ? "Insert" : "Swap", false);
		drawFontText(fb, width, &smallFont, "Tap a tab or an item", 14 + PAGE_BUTTON_W * 2, PAGE_BUTTON_Y + 2, 255, 255, 0);
		return;
	}
	pageButton(fb, width, 4, pageOnBag ? "Bank" : "Bag", false);
	pageButton(fb, width, 8 + PAGE_BUTTON_W, "Notes", bankNotes());
	if (!pageOnBag) pageButton(fb, width, 12 + PAGE_BUTTON_W * 2, bankFind[0] ? "Clear" : "Find", bankFind[0] != 0);
	pageButton(fb, width, 16 + PAGE_BUTTON_W * 3, "Deposit", false);
	if (!pageOnBag && bankViewCount == 0 && !bankSearching()) drawCentred(fb, width, &smallFont, bankFind[0] ? "Nothing found" : "Nothing here", (width - SCROLL_W) / 2, 130, 200, 190, 170);
}

static void bankSearch(void) {
	char text[24];
	panelDirty = true;
	pageScroll = 0;
	bool clear = bankFind[0] != 0;
	bankFind[0] = 0;
	if (!clear && askForText("Item to find", text, sizeof(text), 20)) snprintf(bankFind, sizeof(bankFind), "%s", text);
	bankFindAt = 0;
	bankRebuild();
	if (bankFind[0]) bankViewCount = 0;
}

static void pressBankButton(int button) {
	if (bankMoving >= 0) {
		if (button == 0) bankMoving = -1;
		if (button == 1) {
			net_button(&net, BANK_SCREEN, BANK_INSERT_BUTTON);
			actionsSent++;
		}
	} else if (button == 0) {
		pageOnBag = !pageOnBag;
		pageScroll = 0;
	} else if (button == 1 || button == 3) {
		if (button == 3) bankSettle();
		net_button(&net, BANK_SCREEN, button == 1 ? BANK_NOTE_BUTTON : BANK_DEPOSIT_BUTTON);
		actionsSent++;
	} else if (button == 2 && !pageOnBag) {
		bankSearch();
	}
	panelDirty = true;
}

static void bankDrop(int component, int slot) {
	bankSettle();
	net_drag(&net, BANK_SCREEN << 16 | BANK_ITEMS, bankMoving, BANK_SCREEN << 16 | component, slot);
	actionsSent++;
	bankMoving = -1;
	panelDirty = true;
}

static void pressBankTab(int x) {
	int tab = (x - 2) / BANK_TAB_W;
	if (x < 2 || tab >= bankTabCells()) return;
	if (bankMoving >= 0) {
		bankDrop(BANK_ALL_BUTTON - tab * 2, -1);
		return;
	}
	panelDirty = true;
	if (tab > bankTabCount()) {
		const int32_t hint = BANK_NEW_HINT_SCRIPT;
		cs2_run(&hint, 1, -1);
		net_say(&net, "Hold an item, choose Move, and then press here.");
		return;
	}
	if (!bankFind[0] && tab > 0 && tab == bankTabOpen()) { // the one that is open already
		char label[24];
		snprintf(label, sizeof(label), "tab %d", tab);
		menuCount = 0;
		menuSelected = 0;
		addEntry(ENTRY_PAGE, tab, BANK_VIEW_ALL, 0, 0, "View all", "");
		addEntry(ENTRY_PAGE, tab, BANK_COLLAPSE, 1, 0, "Collapse", label);
		menuEntries[menuCount - 1].nameRgb = 0xFFFFFF;
		addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
		menuOpen = true;
		return;
	}
	bankFind[0] = 0;
	bankShown = -1;
	pageScroll = 0;
	net_button(&net, BANK_SCREEN, BANK_ALL_BUTTON - tab * 2);
	actionsSent++;
}

// What the menus above choose, and picking up. Returns false for the plain options.
static bool runBankEntry(int at, int option, bool onTab) {
	const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
	if (option == BANK_MOVE) {
		if (inv && at < inv->count && inv->items[at] >= 0) {
			bankMoving = at;
			bankMovingItem = inv->items[at];
		}
	} else if (option == BANK_VIEW_ALL) {
		net_button(&net, BANK_SCREEN, BANK_ALL_BUTTON);
		actionsSent++;
	} else if (onTab) {
		net_if_option(&net, option, BANK_SCREEN, BANK_ALL_BUTTON - at * 2, -1);
		net_button(&net, BANK_SCREEN, BANK_ALL_BUTTON); // or the tab that moves into its place would be showing
		actionsSent++;
	} else {
		return false;
	}
	panelDirty = true;
	return true;
}
