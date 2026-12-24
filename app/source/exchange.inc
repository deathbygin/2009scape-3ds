// The Grand Exchange: the six offers, one offer on its own, and the form for a new one. The server keeps the form's
// numbers in varps and changes them itself, so every button here is only a press of the original's. Buying looks
// items up by name, which needs the name of every item that can be traded. Those are read once, on the spare core.

#define GE_SCREEN 105
#define GE_BAG_SCREEN 107
#define GE_BAG_COMPONENT 18
#define GE_STATS_TEXT 142
#define GE_WITHDRAW_INVENTORY 523
#define GE_ITEM_VARP 1109
#define GE_AMOUNT_VARP 1110
#define GE_PRICE_VARP 1111
#define GE_OPEN_VARP 1112
#define GE_SELLING_VARP 1113
#define GE_GUIDE_VARP 1114
#define GE_CHOOSE 194
#define GE_CONFIRM 190
#define GE_ABORT 203
#define GE_COLLECT 209
#define GE_BACK_BUTTON 127
#define GE_FINISHED 5
#define GE_MAX_BUTTONS 32
#define GE_CELL_H 66
#define FIND_MAX 250 // as in the original, which asks for a longer name past this
#define ITEM_ARCHIVE 19

enum { GE_OVERVIEW, GE_VIEW, GE_FORM, GE_RESULTS, GE_BAG };
enum { GE_SEND, GE_SEND_FORM, GE_BACK, GE_SEARCH, GE_FROM_BAG, GE_NEW_BUY, GE_TAKE_ITEM, GE_TAKE_NOTE };

typedef struct {
	int x, y, w, h, kind, component;
	char label[12];
} GeButton;

static const int GE_SLOT_BUTTONS[NET_OFFERS] = {18, 34, 50, 69, 88, 107};
static const int GE_BUY_BUTTONS[NET_OFFERS] = {30, 46, 62, 81, 100, 119};

static int geModeNow = GE_OVERVIEW, geOpenSeen = -1;
static bool gePicking, geAskSoon; // choosing the item; waiting for the server to open the form before asking for a name
static int geBagSlots[BAG_SLOTS], geBagCount; // the first slot of each kind of item
static long geOffersSeen = -1;

// ---- names of everything that can be traded ----

typedef struct {
	int id;
	u32 name; // where it is in findNames
} FindItem;

static FindItem* findItems;
static char* findNames;
static size_t findCount, findRoom, findNamesUsed, findNamesRoom;
static u32 findGroup;
static bool findWanted, findDone, findFailed;
static int findResults[FIND_MAX], findResultCount;
static bool findTooMany;
static char findText[32];

static void findAdd(const ObjDef* d) {
	size_t length = strlen(d->name) + 1;
	if (findCount == findRoom) {
		size_t room = findRoom ? findRoom * 2 : 2048;
		FindItem* grown = realloc(findItems, room * sizeof(FindItem));
		if (!grown) return;
		findItems = grown;
		findRoom = room;
	}
	if (findNamesUsed + length > findNamesRoom) {
		size_t room = findNamesRoom ? findNamesRoom * 2 : 64 * 1024;
		char* grown = realloc(findNames, room);
		if (!grown) return;
		findNames = grown;
		findNamesRoom = room;
	}
	memcpy(findNames + findNamesUsed, d->name, length);
	findItems[findCount++] = (FindItem){d->id, (u32)findNamesUsed};
	findNamesUsed += length;
}

// Does a group at a time and stops as soon as anything else wants the loader, to go on in a later frame.
static void findRun(ModelSource* models) {
	if (js5_load_index(models->cache, ITEM_ARCHIVE) != 0) {
		findFailed = true;
		return;
	}
	const Js5Index* index = &models->cache->index[ITEM_ARCHIVE];
	for (int done = 0; findGroup < index->capacity; findGroup++) {
		if (done > 0 && (loaderBusy() || (!loaderThread && done >= 2))) return;
		Js5Buffer group = {0, 0};
		if (js5_read_group(models->cache, ITEM_ARCHIVE, findGroup, NULL, &group) != 0) continue;
		done++;
		for (int i = 0; i < 256; i++) {
			Js5Buffer file = {0, 0};
			if (js5_group_file(index, findGroup, &group, (u32)i, &file) != 0) continue;
			ObjDef d;
			obj_decode(&d, (int)findGroup << 8 | i, file.data, file.size);
			if (d.market && !d.dummy && d.name && d.certTemplate == -1 && d.lentTemplate == -1) findAdd(&d);
			obj_free(&d);
			free(file.data);
		}
		free(group.data);
	}
	findDone = true;
}

static int findOrder(const void* a, const void* b) {
	const FindItem *x = &findItems[*(const int*)a], *y = &findItems[*(const int*)b];
	int order = strcasecmp(findNames + x->name, findNames + y->name);
	return order ? order : x->id - y->id;
}

static void findSearch(void) {
	findResultCount = 0;
	findTooMany = false;
	size_t length = strlen(findText);
	for (size_t i = 0; i < findCount && !findTooMany; i++) {
		const char* name = findNames + findItems[i].name;
		bool found = false;
		for (const char* at = name; *at && !found; at++) found = strncasecmp(at, findText, length) == 0;
		if (!found) continue;
		if (findResultCount >= FIND_MAX) findTooMany = true;
		else findResults[findResultCount++] = (int)i;
	}
	qsort(findResults, (size_t)findResultCount, sizeof(int), findOrder);
	if (findTooMany) findResultCount = 0;
}

static bool findReady(void) {
	return findDone && findJob.state == JOB_IDLE;
}

static void updateFind(void) {
	if (findJob.state == JOB_DONE) {
		__dmb();
		findJob.state = JOB_IDLE;
		if (findDone && findText[0]) findSearch();
		panelDirty = true;
	}
	if (findWanted && !findDone && !findFailed && findJob.state == JOB_IDLE) loaderStart(&findJob);
}

// ---- the page ----

static int geOpen(void) {
	int open = net.varps[GE_OPEN_VARP];
	return open >= 0 && open < NET_OFFERS ? open : -1;
}

static bool geSelling(void) {
	return net.varps[GE_SELLING_VARP] != 0;
}

static int geItem(void) {
	int item = net.varps[GE_ITEM_VARP];
	return item > 0 && item < 65535 ? item : -1;
}

static int geMode(void) {
	int open = geOpen();
	if (open < 0) return GE_OVERVIEW;
	if (net.offers[open].state) return GE_VIEW;
	if (geSelling()) return gePicking || geItem() < 0 ? GE_BAG : GE_FORM;
	return gePicking ? GE_RESULTS : GE_FORM;
}

static bool geIsList(void) {
	return geModeNow == GE_RESULTS || geModeNow == GE_BAG;
}

static int geListCount(void) {
	return geModeNow == GE_RESULTS ? findResultCount : geModeNow == GE_BAG ? geBagCount : 0;
}

static void geNumber(s64 value, char* out, size_t size) {
	char digits[24];
	snprintf(digits, sizeof(digits), "%lld", (long long)value);
	size_t n = 0, length = strlen(digits);
	for (size_t i = 0; i < length && n + 2 < size; i++) {
		out[n++] = digits[i];
		if ((length - i - 1) % 3 == 0 && i + 1 < length && digits[i] != '-') out[n++] = ',';
	}
	out[n] = 0;
}

static void geSend(int component) {
	net_if_option(&net, 155, GE_SCREEN, component, 65535);
	actionsSent++;
}

// The keyboard stops everything until it closes, as every other typed answer here does.
static void geAskName(void) {
	char text[32];
	panelDirty = true;
	if (!askForText("Item to buy", text, sizeof(text), 30)) return;
	snprintf(findText, sizeof(findText), "%s", text);
	findResultCount = 0;
	findTooMany = false;
	if (findReady()) findSearch();
	gePicking = true;
	pageScroll = 0;
}

static void updateExchange(int width) {
	findWanted = true;
	int open = geOpen();
	if (open != geOpenSeen) {
		geOpenSeen = open;
		gePicking = false;
		pageScroll = 0;
		panelDirty = true;
		if (open >= 0 && geAskSoon && !net.offers[open].state) geAskName();
		geAskSoon = false;
	}
	geBagCount = 0;
	for (int i = 0; i < BAG_SLOTS; i++) {
		bool again = bagItemAt(i) < 0;
		for (int k = 0; k < geBagCount && !again; k++) again = bagItemAt(geBagSlots[k]) == bagItemAt(i);
		if (!again) geBagSlots[geBagCount++] = i;
	}
	int mode = geMode();
	if (mode != geModeNow) {
		geModeNow = mode;
		pageScroll = 0;
		listTouchCancel();
		if (menuOpen) closeMenu();
		panelDirty = true;
	}
	if (geOffersSeen != net.offerVersion || pageInvSeen != net.invVersion || pageVarpsSeen != net.varpVersion || pageTextSeen != net.ifaceVersion) {
		geOffersSeen = net.offerVersion;
		pageInvSeen = net.invVersion;
		pageVarpsSeen = net.varpVersion;
		pageTextSeen = net.ifaceVersion;
		scrollList(&pageScroll, pageScroll, PAGE_BOTTOM - PAGE_TOP, listTotal(geListCount()));
		panelDirty = true;
	}
	// Whatever shows gets its icon, one a frame, once the item is known.
	int wanted[NET_OFFERS + 2], amounts[NET_OFFERS + 2], count = 0;
	if (geIsList()) {
		for (int i = 0; i < geListCount(); i++) {
			int x, y;
			listCell(i, width, &x, &y);
			if (!listCellShows(y)) continue;
			int item = geModeNow == GE_BAG ? bagItemAt(geBagSlots[i]) : findItems[findResults[i]].id;
			if (itemHere(item) && ensureIcon(item, geModeNow == GE_BAG ? bagAmountAt(geBagSlots[i]) : 1)) return;
		}
		return;
	}
	if (geModeNow == GE_OVERVIEW) {
		for (int i = 0; i < NET_OFFERS; i++) if (net.offers[i].state) wanted[count] = net.offers[i].item, amounts[count++] = 1;
	} else {
		wanted[count] = geModeNow == GE_VIEW ? net.offers[open].item : geItem(), amounts[count++] = 1;
		const NetInv* inv = geModeNow == GE_VIEW ? net_inventory(&net, GE_WITHDRAW_INVENTORY + open) : NULL;
		for (int i = 0; inv && i < 2 && i < inv->count; i++) if (inv->items[i] >= 0) wanted[count] = inv->items[i], amounts[count++] = inv->amounts[i];
	}
	for (int i = 0; i < count; i++) if (wanted[i] >= 0 && itemHere(wanted[i]) && ensureIcon(wanted[i], amounts[i])) return;
}

static void geCell(int slot, int width, int* x, int* y) {
	*x = (width - 316) / 2 + slot % 2 * 159;
	*y = PAGE_TOP + slot / 2 * GE_CELL_H;
}

static bool geCanNote(int item) {
	const ObjDef* d = itemDef(item);
	return d && d->certLink >= 0 && d->certTemplate == -1;
}

static void geAddButton(GeButton* out, int* n, int x, int y, int w, int h, int kind, int component, const char* label) {
	if (*n >= GE_MAX_BUTTONS) return;
	GeButton* b = &out[(*n)++];
	*b = (GeButton){x, y, w, h, kind, component, ""};
	snprintf(b->label, sizeof(b->label), "%s", label);
}

// Everything that can be pressed besides Close and the lists, for drawing as well as for pressing.
static int geButtons(int width, GeButton* out) {
	int n = 0, left = (width - 316) / 2, open = geOpen();
	if (geModeNow == GE_OVERVIEW) {
		for (int i = 0; i < NET_OFFERS; i++) {
			int x, y;
			geCell(i, width, &x, &y);
			if (net.offers[i].state) {
				geAddButton(out, &n, x, y, 157, GE_CELL_H - 2, GE_SEND, GE_SLOT_BUTTONS[i], "");
				continue;
			}
			geAddButton(out, &n, x + 6, y + 24, 70, 30, GE_NEW_BUY, GE_BUY_BUTTONS[i], "Buy");
			geAddButton(out, &n, x + 81, y + 24, 70, 30, GE_SEND, GE_BUY_BUTTONS[i] + 1, "Sell");
		}
		return n;
	}
	geAddButton(out, &n, left, PAGE_BUTTON_Y, PAGE_BUTTON_W, PAGE_BUTTON_H, GE_BACK, 0, "Back");
	if (geModeNow == GE_VIEW) {
		const NetOffer* o = &net.offers[open];
		if (o->state != GE_FINISHED) geAddButton(out, &n, left + 236, PAGE_BUTTON_Y, 80, PAGE_BUTTON_H, GE_SEND, GE_ABORT, "Abort");
		const NetInv* inv = net_inventory(&net, GE_WITHDRAW_INVENTORY + open);
		for (int i = 0; inv && i < 2 && i < inv->count; i++) {
			int item = inv->items[i], x = left + i * 159;
			if (item < 0 || !itemHere(item)) continue;
			if (geCanNote(item)) {
				geAddButton(out, &n, x + 4, 206, 73, 26, GE_TAKE_ITEM, GE_COLLECT + i * 2, "Items");
				geAddButton(out, &n, x + 80, 206, 73, 26, GE_TAKE_NOTE, GE_COLLECT + i * 2, "Notes");
			} else geAddButton(out, &n, x + 4, 206, 149, 26, GE_TAKE_ITEM, GE_COLLECT + i * 2, "Collect");
		}
		return n;
	}
	if (geModeNow == GE_RESULTS || (geModeNow == GE_FORM && !geSelling())) geAddButton(out, &n, left + PAGE_BUTTON_W + 4, PAGE_BUTTON_Y, PAGE_BUTTON_W, PAGE_BUTTON_H, GE_SEARCH, 0, "Search");
	if (geModeNow != GE_FORM) return n;
	if (geSelling()) geAddButton(out, &n, left + PAGE_BUTTON_W + 4, PAGE_BUTTON_Y, PAGE_BUTTON_W, PAGE_BUTTON_H, GE_FROM_BAG, 0, "Bag");
	if (geItem() < 0) return n;
	static const int AMOUNTS[5] = {162, 164, 166, 168, 170}, PRICES[4] = {177, 180, 183, 185};
	static const char* const BUY_LABELS[5] = {"+1", "+10", "+100", "+1000", "Other"};
	static const char* const SELL_LABELS[5] = {"1", "10", "100", "All", "Other"};
	static const char* const PRICE_LABELS[4] = {"-5%", "Guide", "+5%", "Other"};
	// The server would take these below one.
	if (net.varps[GE_AMOUNT_VARP] > 1) geAddButton(out, &n, left + 84, 92, 30, 20, GE_SEND_FORM, 157, "-");
	geAddButton(out, &n, left + 286, 92, 30, 20, GE_SEND_FORM, 159, "+");
	for (int i = 0; i < 5; i++) geAddButton(out, &n, left + i * 64, 114, 60, 22, GE_SEND_FORM, AMOUNTS[i], geSelling() ? SELL_LABELS[i] : BUY_LABELS[i]);
	if (net.varps[GE_PRICE_VARP] > 1) geAddButton(out, &n, left + 84, 142, 30, 20, GE_SEND_FORM, 171, "-");
	geAddButton(out, &n, left + 286, 142, 30, 20, GE_SEND_FORM, 173, "+");
	for (int i = 0; i < 4; i++) geAddButton(out, &n, left + i * 80, 164, 76, 22, GE_SEND_FORM, PRICES[i], PRICE_LABELS[i]);
	geAddButton(out, &n, left + 78, 210, 160, 26, GE_SEND_FORM, GE_CONFIRM, "Confirm");
	return n;
}

// How much is done, green while going and once done, red if it was stopped.
static void drawGeBar(u8* fb, int width, const NetOffer* o, int x, int y, int w, int h) {
	bool stopped = o->state == GE_FINISHED && o->done < o->count;
	int done = o->count > 0 ? (int)((s64)(w - 2) * o->done / o->count) : 0;
	if (done > w - 2) done = w - 2;
	fillRect(fb, width, x, y, w, h, 20, 17, 12);
	fillRect(fb, width, x + 1, y + 1, w - 2, h - 2, stopped ? 140 : 50, stopped ? 30 : 43, stopped ? 25 : 33);
	if (!stopped) fillRect(fb, width, x + 1, y + 1, done, h - 2, o->state == GE_FINISHED ? 30 : 190, o->state == GE_FINISHED ? 130 : 120, 30);
}

static void drawGeOverview(u8* fb, int width) {
	for (int i = 0; i < NET_OFFERS; i++) {
		const NetOffer* o = &net.offers[i];
		int x, y;
		geCell(i, width, &x, &y);
		skinCell(fb, width, x, y, 157, GE_CELL_H - 2, SKIN_PLAIN);
		if (!o->state) {
			drawCentred(fb, width, &smallFont, "Empty", x + 78, y + 6, 200, 190, 170);
			continue;
		}
		char text[48], number[24];
		drawFontText(fb, width, &smallFont, o->selling ? "Sell" : "Buy", x + 5, y + 3, 255, 200, 60);
		drawFitted(fb, width, &smallFont, itemHere(o->item) ? itemName(o->item) : "", x + 32, y + 3, 122, 255, 255, 255);
		drawItemIcon(fb, width, o->item, 1, x + 3, y + 17);
		geNumber(o->price, number, sizeof(number));
		snprintf(text, sizeof(text), "%s gp each", number);
		drawFitted(fb, width, &smallFont, text, x + 44, y + 20, 110, 255, 255, 255);
		snprintf(text, sizeof(text), "%d of %d", o->done, o->count);
		drawFitted(fb, width, &smallFont, text, x + 44, y + 34, 110, 255, 255, 0);
		drawGeBar(fb, width, o, x + 5, y + 51, 147, 9);
	}
}

// What the server says about the market, a row for each of its lines. The original's rule between them is left out.
static void drawGeStats(u8* fb, int width, int x, int y, int room, int rows) {
	const char* at = net_component_text(&net, GE_SCREEN << 16 | GE_STATS_TEXT);
	while (at && *at && rows > 0) {
		const char* end = strstr(at, "<br>");
		int length = end ? (int)(end - at) : (int)strlen(at);
		char raw[96], line[96];
		snprintf(raw, sizeof(raw), "%.*s", length < 95 ? length : 95, at);
		plainText(raw, line, sizeof(line));
		if (line[strspn(line, "- ")]) {
			drawFitted(fb, width, &smallFont, line, x, y, room, 200, 190, 170);
			y += 13;
			rows--;
		}
		at = end ? end + 4 : NULL;
	}
}

static void drawGeItem(u8* fb, int width, int item, int left) {
	skinCell(fb, width, left, 42, 42, 38, SKIN_PLAIN);
	drawItemIcon(fb, width, item, 1, left + 3, 45);
	drawFitted(fb, width, &overheadFont, itemHere(item) ? itemName(item) : "", left + 50, 41, 266, 255, 255, 255);
}

static void drawGeView(u8* fb, int width) {
	const NetOffer* o = &net.offers[geOpen()];
	int left = (width - 316) / 2;
	char text[96], number[24], total[24];
	drawGeItem(fb, width, o->item, left);
	geNumber(o->price, number, sizeof(number));
	snprintf(text, sizeof(text), "%s %d for %s gp each", o->selling ? "Selling" : "Buying", o->count, number);
	drawFitted(fb, width, &smallFont, text, left + 50, 60, 266, 255, 200, 60);
	drawGeStats(fb, width, left, 84, 316, 3);
	bool stopped = o->state == GE_FINISHED && o->done < o->count;
	geNumber(o->gold, total, sizeof(total));
	snprintf(text, sizeof(text), "%s%d of %d %s for %s gp", stopped ? "Stopped: " : "", o->done, o->count, o->selling ? "sold" : "bought", total);
	drawCentred(fb, width, &smallFont, text, width / 2, 126, 255, 255, 255);
	drawGeBar(fb, width, o, left, 140, 316, 12);
	const NetInv* inv = net_inventory(&net, GE_WITHDRAW_INVENTORY + geOpen());
	for (int i = 0; i < 2; i++) {
		int x = left + i * 159, item = inv && i < inv->count ? inv->items[i] : -1;
		skinCell(fb, width, x, 160, 157, 76, SKIN_PLAIN);
		if (item < 0) {
			drawCentred(fb, width, &smallFont, "Nothing to collect", x + 78, 190, 150, 140, 120);
			continue;
		}
		drawItemIcon(fb, width, item, inv->amounts[i], x + 4, 166);
		drawFitted(fb, width, &smallFont, itemHere(item) ? itemName(item) : "", x + 44, 168, 110, 255, 255, 255);
		geNumber(inv->amounts[i], number, sizeof(number));
		drawFontText(fb, width, &smallFont, number, x + 44, 183, 255, 255, 0);
	}
}

static void drawGeForm(u8* fb, int width) {
	int left = (width - 316) / 2, item = geItem();
	if (item < 0) {
		drawCentred(fb, width, &smallFont, "Press Search and type the name of the item to buy.", width / 2, 110, 255, 255, 255);
		return;
	}
	char text[64], number[24];
	s64 amount = net.varps[GE_AMOUNT_VARP], price = net.varps[GE_PRICE_VARP];
	drawGeItem(fb, width, item, left);
	drawGeStats(fb, width, left + 50, 58, 266, 2);
	for (int i = 0; i < 2; i++) {
		int y = i ? 142 : 92;
		drawFontText(fb, width, &smallFont, i ? "Price each" : "Quantity", left, y + 4, 255, 200, 60);
		skinCell(fb, width, left + 118, y, 164, 20, SKIN_DARK);
		geNumber(i ? price : amount, number, sizeof(number));
		drawCentred(fb, width, &smallFont, number, left + 200, y + 4, 255, 255, 255);
	}
	geNumber(amount * price, number, sizeof(number));
	char guide[24];
	geNumber(net.varps[GE_GUIDE_VARP], guide, sizeof(guide));
	snprintf(text, sizeof(text), "Total %s gp", number);
	drawFontText(fb, width, &smallFont, text, left, 192, 255, 255, 255);
	snprintf(text, sizeof(text), "Guide price %s gp", guide);
	drawFontText(fb, width, &smallFont, text, left + 316 - font_width(&smallFont, text), 192, 200, 190, 170);
}

static void drawGeList(u8* fb, int width) {
	int w = listCellW(width), count = geListCount();
	for (int i = 0; i < count; i++) {
		int x, y;
		listCell(i, width, &x, &y);
		if (!listCellShows(y)) continue;
		int slot = geModeNow == GE_BAG ? geBagSlots[i] : -1;
		int item = slot >= 0 ? bagItemAt(slot) : findItems[findResults[i]].id, amount = slot >= 0 ? bagAmountAt(slot) : 1;
		const char* name = slot < 0 ? findNames + findItems[findResults[i]].name : itemHere(item) ? itemName(item) : "";
		skinCell(fb, width, x + 1, y + 1, w - 2, LIST_CELL_H - 2, SKIN_PLAIN);
		drawItemIcon(fb, width, item, amount, x + 2, y + 2);
		drawFitted(fb, width, &smallFont, name, x + 40, y + (slot >= 0 ? 5 : 12), w - 43, 255, 255, 255);
		if (slot < 0) continue;
		char number[24];
		geNumber(bagTotal(item), number, sizeof(number));
		drawFontText(fb, width, &smallFont, number, x + 40, y + 19, 255, 255, 0);
	}
	if (count) return;
	const char* text = geModeNow == GE_BAG ? "There is nothing in your bag to sell." : findFailed ? "The list of items could not be read." : !findReady() ? "Reading the names of the items..." : findTooMany ? "Too many items match. Type more of the name." : "No item has that in its name.";
	drawCentred(fb, width, &smallFont, text, width / 2, 110, 255, 255, 255);
}

static void drawExchange(u8* fb, int width) {
	if (geModeNow != GE_OVERVIEW && geOpen() < 0) return; // caught up with in the next frame
	if (geIsList()) drawGeList(fb, width);
	else if (geModeNow == GE_OVERVIEW) drawGeOverview(fb, width);
	else if (geModeNow == GE_VIEW) drawGeView(fb, width);
	else drawGeForm(fb, width);
	drawPageHead(fb, width, geModeNow == GE_OVERVIEW ? "Grand Exchange" : geModeNow == GE_VIEW ? "Your Offer" : geModeNow == GE_BAG ? "Choose What to Sell" : geModeNow == GE_RESULTS ? "Choose What to Buy" : geSelling() ? "Sell Offer" : "Buy Offer");
	if (geModeNow == GE_OVERVIEW) drawFontText(fb, width, &smallFont, "Press an offer to see it or collect from it.", 6, 22, 200, 190, 170);
	GeButton buttons[GE_MAX_BUTTONS];
	int count = geButtons(width, buttons);
	for (int i = 0; i < count; i++) {
		const GeButton* b = &buttons[i];
		if (b->component == GE_CONFIRM) {
			skinButton(fb, width, b->x, b->y, b->w, b->h, SKIN_YES);
			skinLabel(fb, width, b->x, b->y, b->w, b->h, b->label, b->label, 255, 255, 255);
		} else if (b->label[0]) drawBoxButton(fb, width, b->x, b->y, b->w, b->h, b->label, false);
	}
	if (geIsList()) drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, listTotal(geListCount()));
}

static void geGoBack(void) {
	if (gePicking && geItem() >= 0) { // only the choosing is left
		gePicking = false;
		return;
	}
	geSend(GE_BACK_BUTTON);
	net.varps[GE_OPEN_VARP] = -1; // the original changes this itself, and the server is not heard from
}

static void pressGeButton(const GeButton* b) {
	panelDirty = true;
	if (b->kind == GE_BACK) geGoBack();
	else if (b->kind == GE_FROM_BAG) {
		gePicking = true;
		pageScroll = 0;
	} else if (b->kind == GE_SEARCH) geAskName();
	else if (b->kind == GE_TAKE_ITEM || b->kind == GE_TAKE_NOTE) {
		net_if_option(&net, b->kind == GE_TAKE_NOTE ? 155 : 196, GE_SCREEN, b->component, 65535);
		actionsSent++;
	} else {
		geAskSoon = b->kind == GE_NEW_BUY;
		geSend(b->component);
	}
}

static void pressExchange(int x, int y, int width) {
	GeButton buttons[GE_MAX_BUTTONS];
	int count = geButtons(width, buttons);
	for (int i = 0; i < count; i++) {
		const GeButton* b = &buttons[i];
		if (x < b->x || y < b->y || x >= b->x + b->w || y >= b->y + b->h) continue;
		pressGeButton(b);
		return;
	}
}

static void pressExchangeCell(int x, int y, int width) {
	int at = geIsList() ? listCellAt(x, y, width, geListCount()) : -1;
	if (at < 0) return;
	if (geModeNow == GE_BAG) net_if_option(&net, 155, GE_BAG_SCREEN, GE_BAG_COMPONENT, geBagSlots[at]);
	else net_answer_item(&net, findItems[findResults[at]].id);
	actionsSent++;
	gePicking = false;
	panelDirty = true;
}

static void resetExchange(void) {
	gePicking = geAskSoon = false;
	geOpenSeen = -1;
	geModeNow = GE_OVERVIEW;
	net.varps[GE_OPEN_VARP] = -1;
}
