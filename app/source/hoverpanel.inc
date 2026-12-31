// What a press with the cursor on the panel would do, for the line in the corner of the game while the panel is on the top
// screen. It fills menuEntries as the game's own list is: the first is what a press does and the last is Cancel. Nothing in
// it means there is nothing to say. It goes through the same places in the same order as pressPanel.

static void actionOnly(const char* verb, const char* name, u32 rgb) {
	menuCount = 0;
	addEntry(ENTRY_PAGE, -1, 0, 0, 0, verb, name);
	menuEntries[0].nameRgb = rgb;
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
}

static void actionOnPage(int x, int y, int width) {
	int top, bottom, total;
	if (!activeList(&top, &bottom, &total) || y < top || y >= bottom || x >= width - SCROLL_W || pageKind == PAGE_CLAN) return;
	if (pageIsBank() && bankMoving >= 0) {
		if (pageSlotAt(x, y, width) >= 0) actionOnly("Move here", "", 0xFFFFFF);
		return;
	}
	if (pageKind == PAGE_GUIDE) {
		int at = listCellAt(x, y, width, marketCount);
		if (at >= 0 && itemHere(marketRows[at].item)) actionOnly("Examine", itemName(marketRows[at].item), 0xFF9040);
		return;
	}
	if (!openPageMenu(x, y, width)) return;
	if (pageKind == PAGE_MAKE && makeAmount < menuCount - 1) menuEntries[0] = menuEntries[makeAmount];
	else if (pageKind == PAGE_SETS || (pageKind == PAGE_COLLECT && menuCount > 2)) { // a press only lists these
		char name[sizeof(menuEntries[0].label)];
		snprintf(name, sizeof(name), "%s", menuEntries[0].label + menuEntries[0].nameAt);
		actionOnly("Options for", name, 0xFF9040);
	}
}

static void actionInBag(int slot) {
	int item = bagItemAt(slot);
	if (bagDragging || item < 0) return;
	if (usingSlot >= 0) {
		char verb[40];
		snprintf(verb, sizeof(verb), "Use %s on", itemName(usingItem));
		if (slot == usingSlot) actionOnly("Cancel", "", 0xFFFFFF);
		else actionOnly(verb, itemName(item), 0xFF9040);
		return;
	}
	buildBagMenu(slot);
	const MenuEntry* e = bagTapEntry();
	if (e) menuEntries[0] = *e;
}

static void actionInGrid(int x, int y, int width) {
	int at = gridOwner == panelTab ? gridCellAt(x, y, width) : -1;
	if (at < 0 || !gridCells[at].pressable) return;
	const GridCell* cell = &gridCells[at];
	if (panelTab == TAB_EMOTES) actionOnly(cell->name, "", 0xFFFFFF);
	else if (panelTab == TAB_PRAYER) actionOnly(cell->lit ? "Deactivate" : "Activate", cell->name, 0xFF9040);
	else if (cell->mask && castComponent == cell->component) actionOnly("Cancel", cell->name, 0x00FF00);
	else actionOnly("Cast", cell->name, 0x00FF00);
}

static void actionInTab(int x, int y, int width) {
	int at;
	if (panelTab == TAB_PRAYER || panelTab == TAB_EMOTES || panelTab == TAB_MAGIC) actionInGrid(x, y, width);
	else if (panelTab == TAB_MUSIC) openMusicMenu(x, y, width);
	else if (panelTab == TAB_QUESTS && !diaryAvailable && x < width - SCROLL_W && (at = questRowAt(y)) >= 0 && questRows[at].pressable) actionOnly("Read journal:", questRows[at].text, 0xFF9040);
	else if ((at = combatButtonAt(x, y, width)) >= 0) actionOnly(combatButtons[at].label, "", 0xFFFFFF);
	else if ((at = bagSlotAt(x, y, width)) >= 0) actionInBag(at);
	else if ((at = statsPlaceAt(x, y, width)) >= 0) {
		char name[32];
		snprintf(name, sizeof(name), "%s guide", SKILL_PLACES[at].name);
		actionOnly("View", name, 0xFF9040);
	} else if ((at = wornSlotAt(x, y, width)) >= 0 && wornItemAt(at) >= 0) buildWornMenu(at);
}

static void buildPanelAction(int x, int y, int width) {
	const bool dirty = panelDirty;
	menuCount = 0;
	if (mapVisible() && !dialogInFront()) {
		if (pageActive()) actionOnPage(x, y, width);
		else if (screenFront()) openScreenMenu(x, y, width);
		else if (tabInFront()) {
			if (!tabEmpty(panelTab)) actionInTab(x, y, width);
			Widget widgets[MAX_WIDGETS];
			int count = menuCount ? 0 : panelLayout(width, widgets);
			for (int i = 0; i < count; i++) { // the tabs have only a picture
				const Widget* w = &widgets[i];
				if (w->id < WIDGET_TAB0 || w->id >= WIDGET_TAB0 + TAB_COUNT || x < w->x || y < w->y || x >= w->x + w->w || y >= w->y + w->h) continue;
				actionOnly(TAB_PLACES[w->id - WIDGET_TAB0].name, "", 0xFFFFFF);
			}
		}
	}
	menuOpen = false; // those lists were only read
	panelDirty = dirty;
}
