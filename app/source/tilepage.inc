// The page that changes a marked tile: its colour, its inside and its text.

static struct { int x, y, plane; } tileEdited;
enum { TILE_ROW_COLOUR, TILE_ROW_INSIDE, TILE_ROW_TEXT, TILE_ROW_UNMARK, TILE_ROWS };

static void tileEditOpen(int x, int y, int plane) {
	if (tileMarkFind(x, y, plane) < 0) return;
	tileEdited.x = x;
	tileEdited.y = y;
	tileEdited.plane = plane;
	quickOpen = reportOpen = controlsOpen = pluginsOpen = feedbackOpened = false;
	tilePageOpen = panelDirty = true;
	pageScroll = 0;
}

static void closeTilePage(void) {
	tilePageOpen = false;
	panelDirty = true;
}

static void updateTilePage(int width) {
	(void)width;
	if (tileMarkFind(tileEdited.x, tileEdited.y, tileEdited.plane) < 0) closeTilePage();
}

static int tilePageTotal(int width) {
	(void)width;
	return TILE_ROWS * PLUGIN_ROW_H + 4;
}

static void pressTileCell(int x, int y, int width) {
	const int at = y - PAGE_TOP - 2 + pageScroll, row = at / PLUGIN_ROW_H, mark = tileMarkFind(tileEdited.x, tileEdited.y, tileEdited.plane);
	if (at < 0 || row >= TILE_ROWS || x < 8 || x >= width - SCROLL_W - 6 || mark < 0) return;
	TileMark* m = &tileMarks[mark];
	panelDirty = true;
	if (row == TILE_ROW_UNMARK) {
		tileUnmark(tileEdited.x, tileEdited.y, tileEdited.plane);
		closeTilePage();
		return;
	}
	if (row == TILE_ROW_COLOUR) m->colour = (u8)pluginColourAt(x, width);
	else if (row == TILE_ROW_INSIDE) m->inside = (u8)((m->inside + 1) & 3);
	else if (m->text[0] && x >= width - SCROLL_W - 10 - PLUGIN_VALUE_W) m->text[0] = 0;
	else {
		char text[TILE_TEXT + 1] = "";
		if (!askForText("Text on this tile", text, sizeof(text), TILE_TEXT)) return;
		for (char* c = text; *c; c++) if ((u8)*c < 32) *c = ' ';
		snprintf(m->text, sizeof(m->text), "%s", text);
	}
	tileVersion++;
	tileMarksSave();
}

static void drawTilePage(u8* fb, int width) {
	const int mark = tileMarkFind(tileEdited.x, tileEdited.y, tileEdited.plane);
	if (mark >= 0) {
		const TileMark* m = &tileMarks[mark];
		drawPluginColours(fb, width, TILE_ROW_COLOUR, m->colour, "");
		drawPluginSetting(fb, width, TILE_ROW_INSIDE, "Inside", "How the tile is filled.", TILE_INSIDES[m->inside & 3], SKIN_PLAIN);
		drawPluginSetting(fb, width, TILE_ROW_TEXT, "Text", m->text[0] ? m->text : "Up to 16 letters.", m->text[0] ? "Clear" : "Add", SKIN_PLAIN);
		drawPluginSetting(fb, width, TILE_ROW_UNMARK, "Unmark Tile", "Takes the mark away.", "Unmark", SKIN_PLAIN);
	}
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	drawFitted(fb, width, &overheadFont, "Edit Tile", 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
	drawFitted(fb, width, &smallFont, "Changes show in the game right away.", 6, PAGE_BUTTON_Y + 1, width - 12, 200, 184, 150);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, tilePageTotal(width));
}
