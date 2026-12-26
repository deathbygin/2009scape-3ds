// What the plugins put on the line below the squares of the inventory.

// ---- Inventory Value, after ValUAdd by bushtail ----

static long groundPrice(int id); // in pluginground.inc
static int groundBase(int id);
static int groundPriceCount;

static bool bagWorthExchange(void) {
	return prefs[PREF_WORTH_PRICE] == 1 && groundPriceCount > 0;
}

// What High Alchemy would pay for all of the inventory: six tenths of each item's worth, rounded. Or what it goes for on
// the Grand Exchange, where that is known.
static long long bagWorth(void) {
	long long total = 0;
	for (int slot = 0; slot < BAG_SLOTS; slot++) {
		const ObjDef* d = itemDef(bagItemAt(slot));
		if (!d || (bagItemAt(slot) == 995 && prefs[PREF_WORTH_NO_COINS])) continue;
		long long each = bagWorthExchange() && bagItemAt(slot) != 995 ? groundPrice(groundBase(bagItemAt(slot))) : 0;
		total += (each > 0 ? each : ((long long)d->cost * 6 + 5) / 10) * bagAmountAt(slot);
	}
	return total;
}

static void xpNumber(char* out, size_t room, long long n);

// ---- Drop Button, after BetterShiftDrop by bushtail ----

#define DROP_W 72

// At the right end of the line, away from the number.
static void dropPlace(int width, int* x, int* y, int* h) {
	*x = (width + BAG_COLUMNS * BAG_CELL_W) / 2 - 1 - DROP_W;
	*y = CONTENT_TOP + 1 + BAG_SLOTS / BAG_COLUMNS * bagCellH();
	*h = CONTENT_BOTTOM - *y - 1;
}

static void drawDropButton(u8* fb, int width) {
	int x, y, h;
	if (!prefs[PREF_DROP]) return;
	dropPlace(width, &x, &y, &h);
	const char* label = dropLit ? "Dropping" : "Drop";
	skinButton(fb, width, x, y, DROP_W, h, dropLit ? SKIN_NO : SKIN_PLAIN);
	drawText(fb, width, x + (DROP_W - font_width(&panelFont, label)) / 2, y + (h - 8) / 2 - 1, label, 255, dropLit ? 255 : 230, dropLit ? 255 : 190);
}

// The line below the squares.
static void drawBagFoot(u8* fb, int width) {
	char number[28];
	int x = (width - BAG_COLUMNS * BAG_CELL_W) / 2 + 3, y = CONTENT_TOP + 1 + BAG_SLOTS / BAG_COLUMNS * bagCellH();
	drawDropButton(fb, width);
	if (!prefs[PREF_WORTH]) return;
	y += (CONTENT_BOTTOM - y - panelFont.lineHeight) / 2;
	xpNumber(number, sizeof(number), bagWorth());
	const char* label = bagWorthExchange() ? "Exchange: " : "High Alchemy: ";
	drawText(fb, width, x, y, label, 200, 190, 170);
	drawText(fb, width, x + font_width(&panelFont, label), y, number, 255, 255, 0);
}
