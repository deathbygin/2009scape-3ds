// The Grand Exchange's other screens: swapping sets of armour for their parts and back, the guide prices its traders
// show, and the box that collects what every offer has ready. They are lists like the ones in make.inc.

#define SETS_SCREEN 645
#define SETS_COMPONENT 16
#define SETS_BAG_SCREEN 644
#define GUIDE_SCREEN 642
#define GUIDE_TITLE 14
#define COLLECT_SCREEN 109
#define SET_PARTS 5
#define GUIDE_MAX 16
#define EXAMINE_OPCODE 124

// The set and its parts, in the server's order, which is how it knows them.
static const u16 ITEM_SETS[][SET_PARTS + 1] = {
	{11814, 1155, 1117, 1075, 1189}, {11816, 1155, 1117, 1087, 1189}, {11818, 1153, 1115, 1067, 1191}, {11820, 1153, 1115, 1081, 1191},
	{11822, 1157, 1119, 1069, 1193}, {11824, 1157, 1119, 1083, 1193}, {11826, 1165, 1125, 1077, 1195}, {11828, 1165, 1125, 1089, 1195},
	{11830, 1159, 1121, 1071, 1197}, {11832, 1159, 1121, 1085, 1197}, {11834, 1161, 1123, 1073, 1199}, {11836, 1161, 1123, 1091, 1199},
	{11838, 1163, 1127, 1079, 1201}, {11840, 1163, 1127, 1093, 1201}, {11842, 1149, 3140, 4087}, {11844, 1149, 3140, 4585},
	{11846, 4708, 4712, 4714, 4710}, {11848, 4716, 4720, 4722, 4718}, {11850, 4724, 4728, 4730, 4726}, {11852, 4732, 4736, 4738, 4734},
	{11854, 4745, 4749, 4751, 4747}, {11856, 4753, 4757, 4759, 4755}, {11858, 10350, 10348, 10346, 10352}, {11860, 10334, 10330, 10332, 10336},
	{11862, 10342, 10338, 10340, 10344}, {11864, 1135, 1099, 1065}, {11866, 2499, 2493, 2487}, {11868, 2501, 2495, 2489}, {11870, 2503, 2497, 2491},
	{11872, 4089, 4091, 4093, 4095, 4097}, {11960, 4109, 4111, 4113, 4115, 4117}, {11962, 4099, 4101, 4103, 4105, 4107},
	{11874, 6918, 6916, 6924, 6922, 6920}, {11876, 3385, 3387, 3389, 3391, 3393}, {11878, 2587, 2583, 2585, 2589}, {11880, 2587, 2583, 3472, 2589},
	{11882, 2595, 2591, 2593, 2597}, {11884, 2595, 2591, 3473, 2597}, {11886, 2605, 2599, 2601, 2603}, {11888, 2605, 2599, 3474},
	{11890, 2613, 2607, 2609, 2611}, {11892, 2613, 3475, 2611}, {11894, 2627, 2623, 2625, 2629}, {11896, 2627, 2623, 3477, 2629},
	{11898, 2619, 2615, 2617, 2621}, {11900, 2619, 2615, 3476, 2621}, {11902, 7400, 7399, 7398}, {11904, 7396, 7392, 7388}, {11906, 7394, 7390, 7386},
	{11908, 7364, 7368}, {11910, 7362, 7366}, {11912, 7372, 7380}, {11914, 7370, 7378}, {11916, 7376, 7384}, {11918, 7374, 7382},
	{11920, 10382, 10378, 10380, 10376}, {11922, 10390, 10386, 10388, 10384}, {11924, 10374, 10370, 10372, 10368}, {11926, 2673, 2669, 2671, 2675},
	{11928, 2665, 2661, 2663, 2667}, {11930, 2657, 2653, 2655, 2659}, {11932, 2673, 2669, 3480, 2675}, {11934, 2665, 2661, 3479, 2667},
	{11936, 2657, 2653, 3478, 2659}, {11938, 3486, 3481, 3483, 3488}, {11940, 3486, 3481, 3485, 3488}, {11942, 6128, 6129, 6130, 6151, 6145},
	{11944, 6131, 6133, 6135, 6149, 6143}, {11946, 6137, 6139, 6141, 6153, 6147}, {11967, 6, 8, 10, 12}
};
#define ITEM_SET_COUNT (int)(sizeof(ITEM_SETS) / sizeof(ITEM_SETS[0]))

static const struct {
	const char* name;
	int text, button; // where the server writes the first price, and the first item's button
	u16 items[GUIDE_MAX];
} GUIDE_PRICES[] = {
	{"Logs", 155, 135, {1511, 2862, 1521, 1519, 6333, 1517, 6332, 12581, 1515, 1513}},
	{"Ores", 33, 15, {436, 438, 440, 442, 453, 444, 447, 449, 451}},
	{"Runes", 183, 167, {1436, 7936, 556, 558, 555, 557, 554, 559, 564, 562, 9075, 561, 563, 560, 565, 566}},
	{"Herbs", 119, 89, {249, 251, 253, 255, 257, 2998, 259, 12172, 261, 263, 3000, 265, 2481, 267, 269}},
	{"Weapons", 73, 43, {11834, 11838, 11842, 11864, 11870, 11846, 11848, 11850, 11856, 11732, 4151, 11235, 6739, 4587, 4153}},
};

typedef struct {
	int item, amount;
	int slot;           // what the server calls it: a set, a place in the bag or an offer
	int which;          // the first or the second thing an offer has ready
	bool ready;
	char note[48];
} MarketRow;

#define MARKET_ROWS 100
static MarketRow marketRows[MARKET_ROWS];
static int marketCount, marketGuide = -1;
static bool setsOnBag;
static long marketOffersSeen = -1, marketFilled;

static MarketRow* marketAdd(int item, int amount, int slot) {
	if (marketCount >= MARKET_ROWS) return NULL;
	MarketRow* row = &marketRows[marketCount++];
	*row = (MarketRow){item, amount, slot, 0, true, ""};
	return row;
}

static int itemSetOf(int item) {
	for (int i = 0; i < ITEM_SET_COUNT; i++) if (ITEM_SETS[i][0] == item) return i;
	return -1;
}

static void rebuildSets(void) {
	for (int i = 0; setsOnBag && i < BAG_SLOTS; i++) {
		int set = itemSetOf(bagItemAt(i));
		MarketRow* row = set >= 0 ? marketAdd(bagItemAt(i), 1, i) : NULL;
		if (row) snprintf(row->note, sizeof(row->note), "Swap for its parts");
	}
	for (int i = 0; !setsOnBag && i < ITEM_SET_COUNT; i++) {
		MarketRow* row = marketAdd(ITEM_SETS[i][0], 1, i);
		int parts = 0, have = 0;
		for (int k = 1; k <= SET_PARTS; k++) if (ITEM_SETS[i][k]) parts++, have += bagTotal(ITEM_SETS[i][k]) > 0;
		if (!row) break;
		row->ready = have == parts;
		if (row->ready) snprintf(row->note, sizeof(row->note), "You have it all");
		else snprintf(row->note, sizeof(row->note), "%d of %d parts", have, parts);
	}
}

static void rebuildPrices(void) {
	char title[64];
	pageText(GUIDE_SCREEN << 16 | GUIDE_TITLE, title, sizeof(title));
	marketGuide = -1;
	for (size_t i = 0; i < sizeof(GUIDE_PRICES) / sizeof(GUIDE_PRICES[0]); i++) if (worldMapHasText(title, GUIDE_PRICES[i].name)) marketGuide = (int)i;
	for (int i = 0; marketGuide >= 0 && i < GUIDE_MAX && GUIDE_PRICES[marketGuide].items[i]; i++) {
		MarketRow* row = marketAdd(GUIDE_PRICES[marketGuide].items[i], 1, i);
		if (row) pageText(GUIDE_SCREEN << 16 | (GUIDE_PRICES[marketGuide].text + i), row->note, sizeof(row->note));
	}
}

static void rebuildCollect(void) {
	for (int i = 0; i < NET_OFFERS; i++) {
		const NetInv* inv = net_inventory(&net, GE_WITHDRAW_INVENTORY + i);
		for (int k = 0; net.offers[i].state && inv && k < 2 && k < inv->count; k++) {
			MarketRow* row = inv->items[k] >= 0 ? marketAdd(inv->items[k], inv->amounts[k], i) : NULL;
			if (!row) continue;
			char number[24];
			row->which = k;
			geNumber(inv->amounts[k], number, sizeof(number));
			snprintf(row->note, sizeof(row->note), "%s, offer %d", number, i + 1);
		}
	}
}

static void updateMarket(int width) {
	if (marketFilled != pageKind || pageInvSeen != net.invVersion || pageTextSeen != net.ifaceVersion || marketOffersSeen != net.offerVersion) {
		if (marketFilled != pageKind) setsOnBag = false;
		marketFilled = pageKind;
		pageInvSeen = net.invVersion;
		pageTextSeen = net.ifaceVersion;
		marketOffersSeen = net.offerVersion;
		marketCount = 0;
		if (pageKind == PAGE_SETS) rebuildSets();
		else if (pageKind == PAGE_GUIDE) rebuildPrices();
		else rebuildCollect();
		scrollList(&pageScroll, pageScroll, PAGE_BOTTOM - PAGE_TOP, listTotal(marketCount));
		panelDirty = true;
	}
	bool all = true;
	for (int i = 0; i < marketCount; i++) {
		int x, y;
		listCell(i, width, &x, &y);
		if (!listCellShows(y)) continue;
		if (!itemHere(marketRows[i].item)) all = false;
		else if (ensureIcon(marketRows[i].item, marketRows[i].amount)) return;
	}
	static bool allBefore;
	if (all && !allBefore) panelDirty = true;
	allBefore = all;
}

static int marketTotal(int width) {
	(void)width;
	return listTotal(marketCount);
}

// "armour" is left out of a set's name, or the end that tells two of them apart would not fit.
static void marketName(int item, char* out, size_t size) {
	snprintf(out, size, "%s", itemHere(item) ? itemName(item) : "");
	char* at = strstr(out, " armour set");
	if (at) memmove(at, at + 7, strlen(at + 7) + 1);
}

static void drawMarket(u8* fb, int width) {
	int w = listCellW(width);
	for (int i = 0; i < marketCount; i++) {
		const MarketRow* row = &marketRows[i];
		int x, y;
		listCell(i, width, &x, &y);
		if (!listCellShows(y)) continue;
		bool ready = row->ready;
		char name[64];
		marketName(row->item, name, sizeof(name));
		skinCell(fb, width, x + 1, y + 1, w - 2, LIST_CELL_H - 2, ready ? SKIN_PLAIN : SKIN_DARK);
		if (ready) drawItemIcon(fb, width, row->item, row->amount, x + 2, y + 2);
		else drawDarkIcon(fb, width, row->item, x + 2, y + 2);
		drawFitted(fb, width, &smallFont, name, x + 40, y + 5, w - 43, ready ? 255 : 160, ready ? 255 : 150, ready ? 255 : 135);
		drawFitted(fb, width, &smallFont, row->note, x + 40, y + 19, w - 43, ready ? 45 : 200, ready ? 225 : 180, ready ? 32 : 110);
	}
	if (marketCount == 0) drawCentred(fb, width, &smallFont, pageKind == PAGE_COLLECT ? "You have nothing to collect." : pageKind == PAGE_SETS ? "There are no sets in your bag." : "No prices yet.", width / 2, 110, 255, 255, 255);
	char title[64];
	if (pageKind == PAGE_GUIDE) pageText(GUIDE_SCREEN << 16 | GUIDE_TITLE, title, sizeof(title));
	else snprintf(title, sizeof(title), "%s", pageKind == PAGE_SETS ? "Item Sets" : "Collection Box");
	drawPageHead(fb, width, title);
	if (pageKind == PAGE_SETS) {
		pageButton(fb, width, 4, "Sets", !setsOnBag);
		pageButton(fb, width, 8 + PAGE_BUTTON_W, "Bag", setsOnBag);
	} else drawFontText(fb, width, &smallFont, pageKind == PAGE_COLLECT ? "Press something to collect it." : "Press an item to examine it.", 6, 22, 200, 190, 170);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, marketTotal(width));
}

static void pressMarket(int x, int y, int width) {
	(void)width;
	if (pageKind != PAGE_SETS || y < PAGE_BUTTON_Y || y >= PAGE_BUTTON_Y + PAGE_BUTTON_H || x < 4 || x >= 8 + PAGE_BUTTON_W * 2) return;
	setsOnBag = x >= 8 + PAGE_BUTTON_W;
	pageScroll = 0;
	pageInvSeen = -1;
	panelDirty = true;
}

static void runMarket(int at, int opcode) {
	if (at < 0 || at >= marketCount) return;
	const MarketRow* row = &marketRows[at];
	if (pageKind == PAGE_SETS) net_if_option(&net, opcode, setsOnBag ? SETS_BAG_SCREEN : SETS_SCREEN, setsOnBag ? 0 : SETS_COMPONENT, row->slot);
	else if (pageKind == PAGE_GUIDE) net_if_option(&net, opcode, GUIDE_SCREEN, GUIDE_PRICES[marketGuide].button + row->slot, 65535);
	else {
		static const int BOXES[NET_OFFERS] = {18, 23, 28, 36, 44, 52};
		net_if_option(&net, opcode, COLLECT_SCREEN, BOXES[row->slot], row->which * 2);
	}
	actionsSent++;
}

// Swapping a set is not something to do by accident, so a press asks first.
static bool openMarketMenu(int x, int y, int width) {
	int at = listCellAt(x, y, width, marketCount);
	if (at < 0 || pageKind == PAGE_GUIDE) return false;
	const char* name = itemHere(marketRows[at].item) ? itemName(marketRows[at].item) : "";
	menuCount = 0;
	menuSelected = 0;
	if (pageKind == PAGE_SETS) {
		addEntry(ENTRY_PAGE, at, 155, 0, 0, "Components", name);
		addEntry(ENTRY_PAGE, at, 196, 0, 0, "Exchange", name);
		addEntry(ENTRY_PAGE, at, EXAMINE_OPCODE, 0, 0, "Examine", name);
	} else {
		addEntry(ENTRY_PAGE, at, 196, 0, 0, "Collect", name);
		if (geCanNote(marketRows[at].item)) addEntry(ENTRY_PAGE, at, 155, 0, 0, "Collect notes of", name);
	}
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
	menuOpen = true;
	panelDirty = true;
	return true;
}

static void pressMarketCell(int x, int y, int width) {
	int at = listCellAt(x, y, width, marketCount);
	if (at < 0) return;
	if (pageKind == PAGE_GUIDE) runMarket(at, 155);
	else if (pageKind == PAGE_COLLECT && !geCanNote(marketRows[at].item)) runMarket(at, 196);
	else openMarketMenu(x, y, width);
}
