// What can be made on an anvil, at a furnace, spinning wheel, tanner or sawmill, from leather or from glass, and the bolts that can be enchanted: one list for them
// all, two to a row, with the level and what it takes. The buttons on top choose how many a tap makes, and a hold
// lists every amount. What cannot be made yet is dark and says what is missing, and can be pressed all the same,
// since the server has the last word.

#define LIST_COLUMNS 2
#define LIST_CELL_H 36
#define SMITHING_SCREEN 300
#define SMITHING_TITLE 14
#define SKILL_SMITHING 13
#define SKILL_CRAFTING 12
#define SKILL_MAGIC 6
#define SAWMILL_SCREEN 403
#define ENCHANT_SCREEN 432
#define ENCHANT_RUNES 3
#define WEAPON_SLOT 3
#define COINS 995
#define MAKE_ROWS 40
#define MAKE_BLURITE 1
#define MAKE_AMOUNTS 4

enum { MAKE_1, MAKE_5, MAKE_ALL, MAKE_X };
static const char* const MAKE_LABELS[MAKE_AMOUNTS] = {"1", "5", "All", "X"};

typedef struct {
	int screen, button, product, level;
	int tool;     // kept, like a mould; -1 if none
	int needs[2]; // used up, -1 if none
	int bars, price;
	const char* name; // NULL for the item's own
	u16 runes[ENCHANT_RUNES][2]; // and how many of each
} MakeRow;

#define RING 1592
#define NECKLACE 1597
#define AMULET 1595
#define BRACELET 11065
#define GOLD_BAR 2357
#define SILVER_BAR 2355
#define NEEDLE 1733
#define THREAD 1734
#define LEATHER 1741
#define GLASS 1775
#define GLASS_PIPE 1785
#define FIRE 554
#define WATER 555
#define AIR 556
#define EARTH 557
#define COSMIC 564

static const MakeRow CRAFTS[] = {
	// Gold.
	{446, 20, 1635, 5, RING, {GOLD_BAR, -1}, 0, 0, NULL},
	{446, 22, 1637, 20, RING, {1607, GOLD_BAR}, 0, 0, NULL},
	{446, 24, 1639, 27, RING, {1605, GOLD_BAR}, 0, 0, NULL},
	{446, 26, 1641, 34, RING, {1603, GOLD_BAR}, 0, 0, NULL},
	{446, 28, 1643, 43, RING, {1601, GOLD_BAR}, 0, 0, NULL},
	{446, 30, 1645, 55, RING, {1615, GOLD_BAR}, 0, 0, NULL},
	{446, 32, 6575, 67, RING, {6573, GOLD_BAR}, 0, 0, NULL},
	{446, 35, 13281, 75, RING, {4155, GOLD_BAR}, 0, 0, "Slayer ring"},
	{446, 42, 1654, 6, NECKLACE, {GOLD_BAR, -1}, 0, 0, NULL},
	{446, 44, 1656, 22, NECKLACE, {1607, GOLD_BAR}, 0, 0, NULL},
	{446, 46, 1658, 29, NECKLACE, {1605, GOLD_BAR}, 0, 0, NULL},
	{446, 48, 1660, 40, NECKLACE, {1603, GOLD_BAR}, 0, 0, NULL},
	{446, 50, 1662, 56, NECKLACE, {1601, GOLD_BAR}, 0, 0, NULL},
	{446, 52, 1664, 72, NECKLACE, {1615, GOLD_BAR}, 0, 0, "Dragon necklace"},
	{446, 54, 6577, 82, NECKLACE, {6573, GOLD_BAR}, 0, 0, NULL},
	{446, 61, 1673, 8, AMULET, {GOLD_BAR, -1}, 0, 0, NULL},
	{446, 63, 1675, 24, AMULET, {1607, GOLD_BAR}, 0, 0, NULL},
	{446, 65, 1677, 31, AMULET, {1605, GOLD_BAR}, 0, 0, NULL},
	{446, 67, 1679, 50, AMULET, {1603, GOLD_BAR}, 0, 0, NULL},
	{446, 69, 1681, 70, AMULET, {1601, GOLD_BAR}, 0, 0, NULL},
	{446, 71, 1683, 80, AMULET, {1615, GOLD_BAR}, 0, 0, NULL},
	{446, 73, 6579, 90, AMULET, {6573, GOLD_BAR}, 0, 0, NULL},
	{446, 80, 11069, 7, BRACELET, {GOLD_BAR, -1}, 0, 0, NULL},
	{446, 82, 11072, 23, BRACELET, {1607, GOLD_BAR}, 0, 0, NULL},
	{446, 84, 11076, 30, BRACELET, {1605, GOLD_BAR}, 0, 0, NULL},
	{446, 86, 11085, 42, BRACELET, {1603, GOLD_BAR}, 0, 0, NULL},
	{446, 88, 11092, 58, BRACELET, {1601, GOLD_BAR}, 0, 0, NULL},
	{446, 90, 11115, 74, BRACELET, {1615, GOLD_BAR}, 0, 0, NULL},
	{446, 92, 11130, 84, BRACELET, {6573, GOLD_BAR}, 0, 0, NULL},
	// Silver. The original also shows a demonic sigil, which the server does not make.
	{438, 16, 1714, 16, 1599, {SILVER_BAR, -1}, 0, 0, "Holy symbol"},
	{438, 23, 1720, 17, 1594, {SILVER_BAR, -1}, 0, 0, "Unholy symbol"},
	{438, 30, 2961, 18, 2976, {SILVER_BAR, -1}, 0, 0, NULL},
	{438, 37, 4201, 20, 4200, {SILVER_BAR, -1}, 0, 0, "Lightning rod"},
	{438, 66, 9382, 21, 9434, {SILVER_BAR, -1}, 0, 0, "Silver bolts"},
	{438, 44, 5525, 23, 5523, {SILVER_BAR, -1}, 0, 0, NULL},
	{438, 52, 7637, 25, 7649, {SILVER_BAR, -1}, 0, 0, "Silvthrill rod"},
	{438, 73, 13154, 47, 13153, {SILVER_BAR, -1}, 0, 0, "Silvthril chain"},
	// Leather.
	{154, 29, 1059, 1, NEEDLE, {LEATHER, THREAD}, 0, 0, NULL},
	{154, 30, 1061, 7, NEEDLE, {LEATHER, THREAD}, 0, 0, NULL},
	{154, 34, 1167, 9, NEEDLE, {LEATHER, THREAD}, 0, 0, NULL},
	{154, 31, 1063, 11, NEEDLE, {LEATHER, THREAD}, 0, 0, NULL},
	{154, 28, 1129, 14, NEEDLE, {LEATHER, THREAD}, 0, 0, NULL},
	{154, 32, 1095, 18, NEEDLE, {LEATHER, THREAD}, 0, 0, NULL},
	{154, 33, 1169, 38, NEEDLE, {LEATHER, THREAD}, 0, 0, NULL},
	// Spinning.
	{459, 19, 1759, 1, -1, {1737, -1}, 0, 0, NULL},
	{459, 17, 1777, 10, -1, {1779, -1}, 0, 0, NULL},
	{459, 27, 9438, 10, -1, {9436, -1}, 0, 0, "Crossbow string"},
	{459, 31, 9438, 10, -1, {6043, -1}, 0, 0, "Crossbow string"},
	{459, 23, 6038, 19, -1, {6051, -1}, 0, 0, NULL},
	{459, 35, 954, 30, -1, {10814, -1}, 0, 0, NULL},
	// Tanning, which takes no level but costs coins.
	{324, 1, 1741, 0, -1, {1739, -1}, 0, 1, "Soft leather"},
	{324, 2, 1743, 0, -1, {1739, -1}, 0, 3, "Hard leather"},
	{324, 3, 6289, 0, -1, {6287, -1}, 0, 15, "Snakeskin"},
	{324, 4, 6289, 0, -1, {7801, -1}, 0, 20, "Swamp snakeskin"},
	{324, 5, 1745, 0, -1, {1753, -1}, 0, 20, "Green d-leather"},
	{324, 6, 2505, 0, -1, {1751, -1}, 0, 20, "Blue d-leather"},
	{324, 7, 2507, 0, -1, {1749, -1}, 0, 20, "Red d-leather"},
	{324, 8, 2509, 0, -1, {1747, -1}, 0, 20, "Black d-leather"},
	// Glass.
	{542, 40, 1919, 1, GLASS_PIPE, {GLASS, -1}, 0, 0, NULL},
	{542, 41, 4527, 4, GLASS_PIPE, {GLASS, -1}, 0, 0, "Candle lantern"},
	{542, 42, 4525, 12, GLASS_PIPE, {GLASS, -1}, 0, 0, "Oil lamp"},
	{542, 38, 229, 33, GLASS_PIPE, {GLASS, -1}, 0, 0, NULL},
	{542, 44, 6667, 42, GLASS_PIPE, {GLASS, -1}, 0, 0, NULL},
	{542, 39, 567, 46, GLASS_PIPE, {GLASS, -1}, 0, 0, NULL},
	{542, 43, 4542, 49, GLASS_PIPE, {GLASS, -1}, 0, 0, NULL},
	{542, 45, 10973, 87, GLASS_PIPE, {GLASS, -1}, 0, 0, NULL},
	// Planks, which cost coins too.
	{SAWMILL_SCREEN, 107, 960, 0, -1, {1511, -1}, 0, 100, "Plank"},
	{SAWMILL_SCREEN, 113, 8778, 0, -1, {1521, -1}, 0, 250, "Oak plank"},
	{SAWMILL_SCREEN, 119, 8780, 0, -1, {6333, -1}, 0, 500, "Teak plank"},
	{SAWMILL_SCREEN, 125, 8782, 0, -1, {6332, -1}, 0, 1500, "Mahogany plank"},
	// Bolts, ten at a time.
	{ENCHANT_SCREEN, 14, 9236, 4, -1, {879, -1}, 0, 0, "Opal bolts", {{COSMIC, 1}, {AIR, 2}}},
	{ENCHANT_SCREEN, 29, 9240, 7, -1, {9337, -1}, 0, 0, "Sapphire bolts", {{COSMIC, 1}, {WATER, 1}, {558, 1}}},
	{ENCHANT_SCREEN, 18, 9237, 14, -1, {9335, -1}, 0, 0, "Jade bolts", {{COSMIC, 1}, {EARTH, 2}}},
	{ENCHANT_SCREEN, 22, 9238, 24, -1, {880, -1}, 0, 0, "Pearl bolts", {{COSMIC, 1}, {WATER, 2}}},
	{ENCHANT_SCREEN, 32, 9241, 27, -1, {9338, -1}, 0, 0, "Emerald bolts", {{COSMIC, 1}, {AIR, 3}, {561, 1}}},
	{ENCHANT_SCREEN, 26, 9239, 29, -1, {9336, -1}, 0, 0, "Topaz bolts", {{COSMIC, 1}, {FIRE, 2}}},
	{ENCHANT_SCREEN, 35, 9242, 49, -1, {9339, -1}, 0, 0, "Ruby bolts", {{COSMIC, 1}, {FIRE, 5}, {565, 1}}},
	{ENCHANT_SCREEN, 38, 9243, 57, -1, {9340, -1}, 0, 0, "Diamond bolts", {{COSMIC, 1}, {EARTH, 10}, {563, 2}}},
	{ENCHANT_SCREEN, 41, 9244, 68, -1, {9341, -1}, 0, 0, "Dragon bolts", {{COSMIC, 1}, {EARTH, 15}, {566, 1}}},
	{ENCHANT_SCREEN, 44, 9245, 87, -1, {9342, -1}, 0, 0, "Onyx bolts", {{COSMIC, 1}, {FIRE, 20}, {560, 1}}},
};

#undef RING
#undef NECKLACE
#undef AMULET
#undef BRACELET

static const struct {
	int id;
	const char* title;
} MAKE_SCREENS[] = {{SMITHING_SCREEN, "Smithing"}, {446, "Gold Crafting"}, {438, "Silver Casting"}, {154, "Leather Crafting"}, {459, "Spinning"}, {324, "Tanning"}, {542, "Glassblowing"}, {SAWMILL_SCREEN, "Sawmill"}, {ENCHANT_SCREEN, "Enchant Crossbow Bolts"}};

static const struct {
	const char* name;
	int item;
} BARS[] = {{"Bronze", 2349}, {"Blurite", 9467}, {"Iron", 2351}, {"Steel", 2353}, {"Mithril", 2359}, {"Adamant", 2361}, {"Runite", 2363}};

// The server says which bar in the title. Everything else about smithing is in this table, taken from its own: the
// bar, the product, the level, the bars it takes, and the component with the name, which the four buttons follow.
static const struct {
	u8 bar;
	u16 product;
	u8 level, bars;
	u16 name;
} SMITHS[] = {
	{0, 1205, 1, 1, 19}, {0, 1351, 1, 1, 27}, {0, 1422, 2, 1, 35}, {0, 1139, 3, 1, 43}, {0, 9375, 3, 1, 51}, {0, 1277, 4, 1, 59},
	{0, 819, 4, 1, 67}, {0, 4819, 4, 1, 75}, {0, 1794, 4, 1, 83}, {0, 39, 5, 1, 107}, {0, 1321, 5, 2, 115}, {0, 1265, 5, 2, 268},
	{0, 9420, 6, 1, 123}, {0, 1291, 6, 2, 131}, {0, 864, 7, 1, 139}, {0, 1155, 7, 2, 147}, {0, 1173, 8, 2, 155}, {0, 1337, 9, 3, 179},
	{0, 1375, 10, 3, 187}, {0, 1103, 11, 3, 195}, {0, 1189, 12, 3, 203}, {0, 3095, 13, 2, 211}, {0, 1307, 14, 3, 219},
	{0, 1087, 16, 3, 227}, {0, 1075, 16, 3, 235}, {0, 1117, 18, 5, 243},
	{1, 9376, 8, 1, 51}, {1, 9422, 13, 1, 123},
	{2, 1203, 15, 1, 19}, {2, 1349, 16, 1, 27}, {2, 7225, 16, 1, 91}, {2, 1420, 17, 1, 35}, {2, 1137, 18, 1, 43},
	{2, 9377, 18, 1, 51}, {2, 1279, 19, 1, 59}, {2, 820, 19, 1, 67}, {2, 4820, 19, 1, 75}, {2, 40, 20, 1, 107}, {2, 1323, 20, 2, 115},
	{2, 1267, 20, 2, 268}, {2, 1293, 21, 2, 131}, {2, 863, 22, 1, 139}, {2, 1153, 22, 2, 147}, {2, 9423, 23, 1, 123},
	{2, 1175, 23, 2, 155}, {2, 1335, 24, 3, 179}, {2, 1363, 25, 3, 187}, {2, 4540, 26, 1, 163}, {2, 1101, 26, 3, 195},
	{2, 1191, 27, 3, 203}, {2, 3096, 28, 2, 211}, {2, 1309, 29, 3, 219}, {2, 1081, 31, 3, 227}, {2, 1067, 31, 3, 235},
	{2, 1115, 33, 5, 243},
	{3, 1207, 30, 1, 19}, {3, 1353, 31, 1, 27}, {3, 1424, 32, 1, 35}, {3, 1141, 33, 1, 43}, {3, 9378, 33, 1, 51},
	{3, 1281, 34, 1, 59}, {3, 821, 34, 1, 67}, {3, 1539, 34, 1, 75}, {3, 41, 35, 1, 107}, {3, 1325, 35, 2, 115}, {3, 1269, 35, 2, 268},
	{3, 9425, 36, 1, 123}, {3, 1295, 36, 2, 131}, {3, 2370, 36, 1, 99}, {3, 865, 37, 1, 139}, {3, 1157, 37, 2, 147},
	{3, 1177, 38, 2, 155}, {3, 1339, 39, 3, 179}, {3, 1365, 40, 3, 187}, {3, 1105, 41, 3, 195}, {3, 1193, 42, 3, 203},
	{3, 3097, 43, 2, 211}, {3, 1311, 44, 3, 219}, {3, 1083, 46, 3, 227}, {3, 1069, 46, 3, 235}, {3, 1119, 48, 5, 243},
	{3, 4544, 49, 1, 163},
	{4, 1209, 50, 1, 19}, {4, 1355, 51, 1, 27}, {4, 1428, 52, 1, 35}, {4, 1143, 53, 1, 43}, {4, 9379, 53, 1, 51},
	{4, 1285, 54, 1, 59}, {4, 822, 54, 1, 67}, {4, 4822, 54, 1, 75}, {4, 42, 55, 1, 107}, {4, 1329, 55, 2, 115}, {4, 1273, 55, 2, 268},
	{4, 9427, 56, 1, 123}, {4, 1299, 56, 2, 131}, {4, 866, 57, 1, 139}, {4, 1159, 57, 2, 147}, {4, 1181, 58, 2, 155},
	{4, 9416, 59, 1, 171}, {4, 1343, 59, 3, 179}, {4, 1369, 60, 3, 187}, {4, 1109, 61, 3, 195}, {4, 1197, 62, 3, 203},
	{4, 3099, 63, 2, 211}, {4, 1315, 64, 3, 219}, {4, 1085, 66, 3, 227}, {4, 1071, 66, 3, 235}, {4, 1121, 68, 5, 243},
	{5, 1211, 70, 1, 19}, {5, 1357, 71, 1, 27}, {5, 1430, 72, 1, 35}, {5, 1145, 73, 1, 43}, {5, 9380, 73, 1, 51},
	{5, 1287, 74, 1, 59}, {5, 823, 74, 1, 67}, {5, 4823, 74, 1, 75}, {5, 43, 75, 1, 107}, {5, 1331, 75, 2, 115}, {5, 1271, 75, 2, 268},
	{5, 9429, 76, 1, 123}, {5, 1301, 76, 2, 131}, {5, 867, 77, 1, 139}, {5, 1161, 77, 2, 147}, {5, 1183, 78, 2, 155},
	{5, 1345, 79, 3, 179}, {5, 1371, 80, 3, 187}, {5, 1111, 81, 3, 195}, {5, 1199, 82, 3, 203}, {5, 3100, 83, 2, 211},
	{5, 1317, 84, 3, 219}, {5, 1091, 86, 3, 227}, {5, 1073, 86, 3, 235}, {5, 1123, 88, 5, 243},
	{6, 1213, 85, 1, 19}, {6, 1359, 86, 1, 27}, {6, 1432, 87, 1, 35}, {6, 1147, 88, 1, 43}, {6, 9381, 88, 1, 51},
	{6, 1289, 89, 1, 59}, {6, 824, 89, 1, 67}, {6, 4824, 89, 1, 75}, {6, 44, 90, 1, 107}, {6, 1333, 90, 2, 115}, {6, 1275, 90, 2, 268},
	{6, 9431, 91, 1, 123}, {6, 1303, 91, 2, 131}, {6, 868, 92, 1, 139}, {6, 1163, 92, 2, 147}, {6, 1185, 93, 2, 155},
	{6, 1347, 94, 3, 179}, {6, 1373, 95, 3, 187}, {6, 1113, 96, 3, 195}, {6, 1201, 97, 3, 203}, {6, 3101, 98, 2, 211},
	{6, 1319, 99, 3, 219}, {6, 1093, 99, 3, 227}, {6, 1079, 99, 3, 235}, {6, 1127, 99, 5, 243},
};

static int makeScreen = -1, makeBar = -1, makeAmount = MAKE_1;
static MakeRow makeRows[MAKE_ROWS];
static bool makeReady[MAKE_ROWS];
static int makeLacks[MAKE_ROWS]; // the first thing missing, -1 if none
static long makeInvSeen = -1, makeStatsSeen = -1, makeTextSeen = -1;

// ---- a list of items, two to a row, which the Grand Exchange has too ----

static int listCellW(int width) {
	return (width - SCROLL_W - 4) / LIST_COLUMNS;
}

static int listTotal(int count) {
	return (count + LIST_COLUMNS - 1) / LIST_COLUMNS * LIST_CELL_H;
}

static void listCell(int at, int width, int* x, int* y) {
	*x = 2 + at % LIST_COLUMNS * listCellW(width);
	*y = PAGE_TOP + at / LIST_COLUMNS * LIST_CELL_H - pageScroll;
}

static int listCellAt(int px, int py, int width, int count) {
	int column = (px - 2) / listCellW(width);
	if (px < 2 || py < PAGE_TOP || py >= PAGE_BOTTOM || column >= LIST_COLUMNS) return -1;
	int at = (py - PAGE_TOP + pageScroll) / LIST_CELL_H * LIST_COLUMNS + column;
	return at < count ? at : -1;
}

static bool listCellShows(int y) {
	return y > PAGE_TOP - LIST_CELL_H && y < PAGE_BOTTOM;
}

// Cuts off what does not fit.
static void drawFitted(u8* fb, int width, const GameFont* f, const char* text, int x, int y, int room, u8 r, u8 g, u8 b) {
	char line[64];
	snprintf(line, sizeof(line), "%s", text);
	size_t n = strlen(line);
	while (n > 0 && font_width(f, line) > room) line[--n] = 0;
	drawFontText(fb, width, f, line, x, y, r, g, b);
}

static void drawDarkIcon(u8* fb, int width, int id, int x, int y) {
	const CachedIcon* icon = findIcon(id, iconStack(id, 1));
	for (int py = 0; icon && py < ICON_H; py++)
		for (int px = 0; px < ICON_W; px++) {
			u32 c = icon->pixels[py * ICON_W + px];
			if (c) putPixel(fb, width, x + px, y + py, (u8)((c >> 16 & 255) * 2 / 5), (u8)((c >> 8 & 255) * 2 / 5), (u8)((c & 255) * 2 / 5));
		}
}

static void drawBoxButton(u8* fb, int width, int x, int y, int w, int h, const char* label, bool lit) {
	skinButton(fb, width, x, y, w, h, lit ? SKIN_LIT : SKIN_PLAIN);
	skinLabel(fb, width, x, y, w, h, label, label, 255, 255, 255);
}

static void drawPageHead(u8* fb, int width, const char* title) {
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	drawFontText(fb, width, &overheadFont, title, 6, 3, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
}

// ---- what can be made ----

static int makeScreenOpen(void) {
	for (size_t i = 0; i < sizeof(MAKE_SCREENS) / sizeof(MAKE_SCREENS[0]); i++) if (net_interface_is_open(&net, MAKE_SCREENS[i].id)) return MAKE_SCREENS[i].id;
	return -1;
}

static bool makeHasPage(int id) {
	for (size_t i = 0; i < sizeof(MAKE_SCREENS) / sizeof(MAKE_SCREENS[0]); i++) if (MAKE_SCREENS[i].id == id) return true;
	return false;
}

static int bagTotal(int item) {
	s64 total = 0;
	for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) == item) total += bagAmountAt(i);
	return total > 0x7FFFFFFF ? 0x7FFFFFFF : (int)total;
}

// Staves that stand in for a rune, as the server has them.
static bool staffGives(int rune) {
	static const struct {
		u16 rune, staves[10];
	} STAVES[] = {{FIRE, {1387, 1393, 1401, 3053, 3054, 3055, 3056, 11736, 11738}}, {WATER, {1383, 1395, 1403, 6563, 11736, 11738, 6562}}, {AIR, {1381, 1397, 1405}},
		{EARTH, {3053, 3054, 3055, 3056, 1385, 1399, 1407, 6563, 6562}}};
	int held = wornItemAt(WEAPON_SLOT);
	for (size_t i = 0; held > 0 && i < sizeof(STAVES) / sizeof(STAVES[0]); i++)
		for (int k = 0; STAVES[i].rune == rune && k < 10; k++) if (STAVES[i].staves[k] == held) return true;
	return false;
}

static int makeSkill(int screen) {
	return screen == SMITHING_SCREEN ? SKILL_SMITHING : screen == ENCHANT_SCREEN ? SKILL_MAGIC : SKILL_CRAFTING;
}

static int makeLacking(const MakeRow* m) {
	for (int i = 0; i < ENCHANT_RUNES; i++) if (m->runes[i][1] && bagTotal(m->runes[i][0]) < m->runes[i][1] && !staffGives(m->runes[i][0])) return m->runes[i][0];
	if (m->tool >= 0 && !bagTotal(m->tool)) return m->tool;
	for (int i = 0; i < 2; i++) if (m->needs[i] >= 0 && bagTotal(m->needs[i]) < (m->bars ? m->bars : 1)) return m->needs[i];
	return m->price && bagTotal(COINS) < m->price ? COINS : -1;
}

static void makeAdd(const MakeRow* m) {
	if (makeCount >= MAKE_ROWS) return;
	int level = net.skillLevel[makeSkill(makeScreen)];
	makeRows[makeCount] = *m;
	makeLacks[makeCount] = makeLacking(m);
	makeReady[makeCount] = makeLacks[makeCount] < 0 && level >= m->level;
	makeCount++;
}

static void rebuildMake(void) {
	makeCount = 0;
	if (makeScreen == SMITHING_SCREEN) {
		for (size_t i = 0; i < sizeof(SMITHS) / sizeof(SMITHS[0]); i++) {
			if (SMITHS[i].bar != makeBar) continue;
			MakeRow m = {SMITHING_SCREEN, SMITHS[i].name + 5, SMITHS[i].product, SMITHS[i].level, -1, {BARS[makeBar].item, -1}, SMITHS[i].bars, 0, NULL, {{0, 0}}};
			makeAdd(&m);
		}
		return;
	}
	// The moulds in the bag come first, so that a ring mould does not mean scrolling past the necklaces.
	for (int pass = 0; pass < 2; pass++)
		for (size_t i = 0; i < sizeof(CRAFTS) / sizeof(CRAFTS[0]); i++)
			if (CRAFTS[i].screen == makeScreen && (CRAFTS[i].tool < 0 || bagTotal(CRAFTS[i].tool) > 0) == (pass == 0)) makeAdd(&CRAFTS[i]);
}

static void updateMake(int width) {
	int open = makeScreenOpen();
	if (open != makeScreen) {
		makeScreen = open;
		makeInvSeen = -1;
		pageScroll = 0;
	}
	if (makeInvSeen != net.invVersion || makeStatsSeen != net.statVersion || makeTextSeen != net.ifaceVersion) {
		makeInvSeen = net.invVersion;
		makeStatsSeen = net.statVersion;
		makeTextSeen = net.ifaceVersion;
		const char* title = net_component_text(&net, SMITHING_SCREEN << 16 | SMITHING_TITLE);
		makeBar = -1;
		for (size_t i = 0; title && i < sizeof(BARS) / sizeof(BARS[0]); i++) if (strncmp(title, BARS[i].name, strlen(BARS[i].name)) == 0) makeBar = (int)i;
		rebuildMake();
		scrollList(&pageScroll, pageScroll, PAGE_BOTTOM - PAGE_TOP, listTotal(makeCount));
		panelDirty = true;
	}
	bool all = true;
	for (int i = 0; i < makeCount; i++) {
		int x, y;
		listCell(i, width, &x, &y);
		if (!listCellShows(y)) continue;
		bool here = itemHere(makeRows[i].product);
		if (makeLacks[i] >= 0 && !itemHere(makeLacks[i])) here = false;
		if (!here) all = false;
		else if (ensureIcon(makeRows[i].product, 1)) return;
	}
	static bool allBefore;
	if (all && !allBefore) panelDirty = true;
	allBefore = all;
}

// The title already says which metal, so the names leave it out.
static void makeName(const MakeRow* m, char* out, size_t size) {
	const char* name = m->name ? m->name : itemHere(m->product) ? itemName(m->product) : "";
	const char* rest = strchr(name, ' ');
	if (m->screen == SMITHING_SCREEN && rest && makeBar >= 0 && strncmp(name, BARS[makeBar].name, 3) == 0) name = rest + 1;
	snprintf(out, size, "%s", name);
	if (out[0] >= 'a' && out[0] <= 'z') out[0] -= 32;
}

static void makeNote(int row, char* out, size_t size) {
	const MakeRow* m = &makeRows[row];
	int level = net.skillLevel[makeSkill(m->screen)];
	if (level < m->level) snprintf(out, size, "Needs level %d", m->level);
	else if (m->bars) snprintf(out, size, "Lvl %d, %d bar%s", m->level, m->bars, m->bars > 1 ? "s" : "");
	else if (makeLacks[row] >= 0 && itemHere(makeLacks[row])) {
		snprintf(out, size, "No %s", itemName(makeLacks[row]));
		if (out[3] >= 'A' && out[3] <= 'Z') out[3] += 32;
	} else if (m->price) snprintf(out, size, "%d coin%s each", m->price, m->price > 1 ? "s" : "");
	else snprintf(out, size, "Level %d", m->level);
}

static void drawMake(u8* fb, int width) {
	int w = listCellW(width);
	for (int i = 0; i < makeCount; i++) {
		int x, y;
		listCell(i, width, &x, &y);
		if (!listCellShows(y)) continue;
		bool ready = makeReady[i];
		skinCell(fb, width, x + 1, y + 1, w - 2, LIST_CELL_H - 2, ready ? SKIN_PLAIN : SKIN_DARK);
		if (ready) drawItemIcon(fb, width, makeRows[i].product, 1, x + 2, y + 2);
		else drawDarkIcon(fb, width, makeRows[i].product, x + 2, y + 2);
		char text[64];
		makeName(&makeRows[i], text, sizeof(text));
		drawFitted(fb, width, &smallFont, text, x + 40, y + 5, w - 43, ready ? 255 : 160, ready ? 255 : 150, ready ? 255 : 135);
		makeNote(i, text, sizeof(text));
		drawFitted(fb, width, &smallFont, text, x + 40, y + 19, w - 43, ready ? 45 : 230, ready ? 225 : 110, ready ? 32 : 70);
	}
	char title[48];
	title[0] = 0;
	for (size_t i = 0; i < sizeof(MAKE_SCREENS) / sizeof(MAKE_SCREENS[0]); i++) if (MAKE_SCREENS[i].id == makeScreen) snprintf(title, sizeof(title), "%s", MAKE_SCREENS[i].title);
	if (makeScreen == SMITHING_SCREEN) pageText(SMITHING_SCREEN << 16 | SMITHING_TITLE, title, sizeof(title));
	drawPageHead(fb, width, title);
	if (makeScreen == ENCHANT_SCREEN) drawFontText(fb, width, &smallFont, "Each press enchants up to ten.", 6, 22, 200, 190, 170);
	else for (int i = 0; i < MAKE_AMOUNTS; i++) pageButton(fb, width, 4 + i * (PAGE_BUTTON_W + 4), MAKE_LABELS[i], i == makeAmount);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, listTotal(makeCount));
}

static void makeSend(int row, int amount) {
	static const int SMITH_BUTTONS[MAKE_AMOUNTS] = {0, 1, 3, 2}; // back from the first
	static const int OPCODES[MAKE_AMOUNTS] = {155, 196, 124, 199};
	if (row < 0 || row >= makeCount || amount < 0 || amount >= MAKE_AMOUNTS) return;
	const MakeRow* m = &makeRows[row];
	if (m->screen == SAWMILL_SCREEN) {
		// Each amount is a button, counting back from the first. Plain planks have theirs further apart.
		static const int PLAIN[MAKE_AMOUNTS] = {0, 2, 5, 4}, OTHERS[MAKE_AMOUNTS] = {0, 1, 4, 3};
		net_button(&net, m->screen, m->button - (m->button == 107 ? PLAIN : OTHERS)[amount]);
	} else if (m->screen == ENCHANT_SCREEN) net_button(&net, m->screen, m->button);
	else if (m->screen == SMITHING_SCREEN) net_if_option(&net, OPCODES[MAKE_1], m->screen, m->button - SMITH_BUTTONS[amount], 65535);
	else net_if_option(&net, m->price && amount == MAKE_ALL ? 234 : OPCODES[amount], m->screen, m->button, 65535); // a tanner's third option is 10
	actionsSent++;
}

static void pressMakeCell(int x, int y, int width) {
	makeSend(listCellAt(x, y, width, makeCount), makeAmount);
}

static bool openMakeMenu(int x, int y, int width) {
	int row = listCellAt(x, y, width, makeCount);
	if (row < 0) return false;
	char name[64], label[32];
	makeName(&makeRows[row], name, sizeof(name));
	menuCount = 0;
	menuSelected = 0;
	if (makeScreen == ENCHANT_SCREEN) addEntry(ENTRY_PAGE, row, MAKE_1, 0, 0, "Enchant", name);
	else for (int i = 0; i < MAKE_AMOUNTS; i++) {
		snprintf(label, sizeof(label), "%s %s", makeScreen == SAWMILL_SCREEN ? "Buy" : makeRows[row].price ? "Tan" : "Make", MAKE_LABELS[i]);
		addEntry(ENTRY_PAGE, row, i, 0, 0, label, name);
	}
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
	menuOpen = true;
	panelDirty = true;
	return true;
}

static void pressMakeButtons(int x, int y) {
	int button = (x - 4) / (PAGE_BUTTON_W + 4);
	if (y < PAGE_BUTTON_Y || y >= PAGE_BUTTON_Y + PAGE_BUTTON_H || x < 4 || button >= MAKE_AMOUNTS || makeScreen == ENCHANT_SCREEN) return;
	makeAmount = button;
	panelDirty = true;
}
