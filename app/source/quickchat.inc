// Quick chat: phrases to pick instead of typing, sorted into groups as in the original. Some have a gap for something
// from a list or an item, and the server fills in the others itself, such as a level. It opens from the Chat tab and
// is only on this side: the server hears nothing until a phrase is said.

#define QC_ARCHIVE 24
#define QC_ROOT 85
#define QC_ROW_H 26
#define QC_ROWS 250
#define QC_DEPTH 8
#define QC_GAPS 4
#define QC_TEXT 100

enum { QC_CATEGORY, QC_PHRASE, QC_CHOICE, QC_ITEM, QC_FOUND };

typedef struct {
	int kind, id; // for a choice, the number sent for it
	char text[QC_TEXT];
} QuickRow;

typedef struct {
	int type, list; // list is the enum to choose from
} QuickGap;

static bool quickOpen, quickToClan;
static Js5Buffer quickGroups[2]; // the categories and the phrases, read when first wanted
static bool quickBroken;
static QuickRow* quickRows;
static int quickRowCount;
static int quickStack[QC_DEPTH], quickDepth;
static int quickPhrase = -1, quickValues[QC_GAPS], quickValueCount; // the one being filled in
static QuickGap quickGaps[QC_GAPS];
static int quickGapCount;
static bool quickItems;    // choosing an item, from findResults
static bool quickFinding;  // showing what a search found
static bool quickItemsReady;
static char quickTitle[QC_TEXT];

static bool quickLoad(void) {
	if (quickRows) return true;
	if (quickBroken) return false;
	quickRows = malloc(sizeof(QuickRow) * QC_ROWS);
	quickBroken = !quickRows || js5_load_index(&world.cache, QC_ARCHIVE) != 0 || js5_read_group(&world.cache, QC_ARCHIVE, 0, NULL, &quickGroups[0]) != 0
		|| js5_read_group(&world.cache, QC_ARCHIVE, 1, NULL, &quickGroups[1]) != 0;
	if (!quickBroken) return true;
	for (int i = 0; i < 2; i++) free(quickGroups[i].data), quickGroups[i].data = NULL;
	free(quickRows);
	quickRows = NULL;
	return false;
}

static int quick2(const u8* p) {
	return p[0] << 8 | p[1];
}

// Each gap reads as three dots until something is in it.
static void quickPlain(const u8* p, const u8* end, char* out, size_t size) {
	size_t n = 0;
	for (; p < end && *p && n + 4 < size; p++) {
		if (*p == '<') n += (size_t)snprintf(out + n, size - n, "...");
		else out[n++] = (char)*p;
	}
	out[n] = 0;
}

static void quickAdd(int kind, int id, const char* text) {
	if (quickRowCount >= QC_ROWS) return;
	QuickRow* row = &quickRows[quickRowCount++];
	row->kind = kind;
	row->id = id;
	snprintf(row->text, sizeof(row->text), "%s", text);
}

// Reads a phrase: how it goes and what has to be chosen for it. Returns false if there is none.
static bool quickRead(int id, char* text, size_t size, QuickGap* gaps, int* gapCount, bool* hidden) {
	static const u8 PARAMS[16] = {1, 0, 0, 0, 1, 0, 2, 1, 1, 1, 0, 2, 0, 0, 1, 0};
	Js5Buffer file = {0, 0};
	if (js5_group_file(&world.cache.index[QC_ARCHIVE], 1, &quickGroups[1], (u32)id, &file) != 0) return false;
	const u8 *p = file.data, *end = p + file.size;
	int gapsSeen = 0;
	text[0] = 0;
	if (hidden) *hidden = false;
	while (p < end && *p) {
		int op = *p++;
		if (op == 1) {
			quickPlain(p, end, text, size);
			while (p < end && *p) p++;
			p++;
		} else if (op == 2 && p < end) {
			p += 1 + *p * 2;
		} else if (op == 3 && p < end) {
			for (int n = *p++; n > 0 && p + 2 <= end; n--) {
				int type = quick2(p);
				p += 2;
				if (type > 15) break;
				if (gaps && gapsSeen < QC_GAPS && (type == 0 || type == 1 || type == 10)) gaps[gapsSeen++] = (QuickGap){type, type == 0 && p + 2 <= end ? quick2(p) : -1};
				p += PARAMS[type] * 2;
			}
		} else if (op == 4) {
			if (hidden) *hidden = true;
		} else break;
	}
	free(file.data);
	if (gapCount) *gapCount = gapsSeen;
	return text[0] != 0;
}

static bool quickEnumText(int list, int key, char* out, size_t size) {
	int at;
	const char* text;
	for (int i = 0; cs2_enum_text(list, i, &at, &text); i++) {
		if (at != key) continue;
		snprintf(out, size, "%s", text);
		return true;
	}
	return false;
}

// QuickChatPhraseType.decodeMessage: what somebody said with a phrase, with the server's value in each gap.
static int quickWords(const uint8_t* data, int size, char* out, size_t room) {
	static const u8 PARAMS[16] = {1, 0, 0, 0, 1, 0, 2, 1, 1, 1, 0, 2, 0, 0, 1, 0}, BYTES[16] = {2, 2, 4, 2, 1, 8, 4, 1, 4, 4, 2, 1, 1, 1, 4, 1};
	Js5Buffer file = {0, 0};
	if (size < 2 || !quickLoad() || js5_group_file(&world.cache.index[QC_ARCHIVE], 1, &quickGroups[1], (u32)quick2(data), &file) != 0) return 0;
	const u8 *p = file.data, *end = p + file.size, *text = NULL, *gapAt = NULL;
	int gaps = 0, at = 2;
	while (p < end && *p) {
		int op = *p++;
		if (op == 1) {
			text = p;
			while (p < end && *p) p++;
			p++;
		} else if (op == 2 && p < end) p += 1 + *p * 2;
		else if (op == 3 && p < end) {
			gaps = *p++;
			gapAt = p;
			for (int i = 0; i < gaps && p + 2 <= end; i++) {
				int type = quick2(p);
				if (type > 15) break;
				p += 2 + PARAMS[type] * 2;
			}
		} else if (op != 4) break;
	}
	size_t n = 0;
	for (; text && text < end && *text && n + 1 < room; text++) {
		if (*text != '<' || gaps <= 0 || !gapAt || gapAt + 2 > end) {
			if (*text != '<') out[n++] = (char)*text;
			continue;
		}
		int type = quick2(gapAt), list = gapAt + 4 <= end ? quick2(gapAt + 2) : -1;
		if (type > 15) break;
		unsigned long long value = 0;
		for (int i = 0; i < BYTES[type] && at < size; i++) value = value << 8 | data[at++];
		char word[64];
		const ObjDef* item = type == 1 || type == 10 ? itemDef((int)value) : NULL;
		bool known = type == 0 || type == 6 || type == 7 || type == 11;
		if (item && item->name) snprintf(word, sizeof(word), "%s", item->name);
		else if (!known || !quickEnumText(list, (int)value, word, sizeof(word))) snprintf(word, sizeof(word), "%llu", value);
		n += (size_t)snprintf(out + n, room - n, "%s", word);
		if (n >= room) n = room - 1;
		gapAt += 2 + PARAMS[type] * 2;
		gaps--;
	}
	out[n] = 0;
	free(file.data);
	return n > 0;
}

static void quickFillCategory(int id) {
	Js5Buffer file = {0, 0};
	if (js5_group_file(&world.cache.index[QC_ARCHIVE], 0, &quickGroups[0], (u32)id, &file) != 0) return;
	const u8 *p = file.data, *end = p + file.size;
	char text[QC_TEXT];
	while (p < end && *p) {
		int op = *p++;
		if (op == 1) {
			quickPlain(p, end, quickTitle, sizeof(quickTitle));
			while (p < end && *p) p++;
			p++;
		} else if ((op == 2 || op == 3) && p < end) {
			for (int n = *p++; n > 0 && p + 3 <= end; n--, p += 3) {
				int other = quick2(p);
				if (op == 3) {
					if (quickRead(other, text, sizeof(text), NULL, NULL, NULL)) quickAdd(QC_PHRASE, other, text);
					continue;
				}
				Js5Buffer sub = {0, 0};
				if (js5_group_file(&world.cache.index[QC_ARCHIVE], 0, &quickGroups[0], (u32)other, &sub) != 0) continue;
				if (sub.size > 1 && sub.data[0] == 1) {
					quickPlain(sub.data + 1, sub.data + sub.size, text, sizeof(text));
					quickAdd(QC_CATEGORY, other, text);
				}
				free(sub.data);
			}
		} else break;
	}
	free(file.data);
}

static void quickRebuild(void) {
	quickRowCount = 0;
	pageScroll = 0;
	quickItems = false;
	panelDirty = true;
	if (quickPhrase >= 0) {
		quickRead(quickPhrase, quickTitle, sizeof(quickTitle), NULL, NULL, NULL);
		const QuickGap* g = &quickGaps[quickValueCount];
		quickItems = g->type != 0;
		int key;
		const char* text;
		for (int i = 0; !quickItems && cs2_enum_text(g->list, i, &key, &text); i++) quickAdd(QC_CHOICE, key, text);
		return;
	}
	if (!quickFinding) quickFillCategory(quickStack[quickDepth - 1]);
}

static void closeQuick(void) {
	quickOpen = false;
	quickPhrase = -1;
	panelDirty = true;
}

static void pressQuickOpen(void) {
	if (!quickLoad()) {
		showMessage("The quick chat phrases could not be read.");
		return;
	}
	quickOpen = true;
	quickPhrase = -1;
	quickFinding = false;
	quickStack[0] = QC_ROOT;
	quickDepth = 1;
	quickRebuild();
}

static void quickAskItem(void) {
	char text[32];
	panelDirty = true;
	if (!askForText("Name of the item", text, sizeof(text), 30)) return;
	findWanted = true;
	snprintf(findText, sizeof(findText), "%s", text);
	findResultCount = 0;
	findTooMany = false;
	if (findReady()) findSearch();
	pageScroll = 0;
}

static void quickSay(void) {
	net_quick_chat(&net, quickToClan && net.clanName, quickPhrase, quickValues, quickValueCount);
	actionsSent++;
	closeQuick();
}

static void quickNext(void) {
	if (quickValueCount >= quickGapCount) {
		quickSay();
		return;
	}
	quickRebuild();
	if (!quickItems) return;
	findText[0] = 0;
	findResultCount = 0;
	quickAskItem();
}

static void quickSearch(void) {
	char text[32], phrase[QC_TEXT];
	panelDirty = true;
	if (!askForText("Words to look for", text, sizeof(text), 30)) return;
	quickFinding = true;
	quickPhrase = -1;
	quickRebuild();
	snprintf(quickTitle, sizeof(quickTitle), "Phrases with \"%s\"", text);
	const Js5Group* g = &world.cache.index[QC_ARCHIVE].groups[1];
	for (u32 i = 0; i < g->size; i++) {
		bool hidden;
		int id = (int)(g->fileIds ? g->fileIds[i] : i);
		if (!quickRead(id, phrase, sizeof(phrase), NULL, NULL, &hidden) || hidden) continue;
		if (worldMapHasText(phrase, text)) quickAdd(QC_PHRASE, id, phrase);
	}
}

static void quickBack(void) {
	if (quickPhrase >= 0) quickPhrase = -1;
	else if (quickFinding) quickFinding = false;
	else if (quickDepth > 1) quickDepth--;
	else {
		closeQuick();
		return;
	}
	quickRebuild();
}

static int quickCount(void) {
	return quickItems ? findResultCount : quickRowCount;
}

static void updateQuick(int width) {
	(void)width;
	if (quickItems && quickItemsReady != findReady()) {
		quickItemsReady = findReady();
		panelDirty = true;
	}
}

static int quickTotal(int width) {
	(void)width;
	return quickCount() * QC_ROW_H;
}

// Over two lines if it has to be.
static void drawQuickText(u8* fb, int width, const char* text, int x, int y, int room, u8 r, u8 g, u8 b) {
	if (font_width(&smallFont, text) <= room) {
		drawFontText(fb, width, &smallFont, text, x, y + 7, r, g, b);
		return;
	}
	char line[QC_TEXT];
	snprintf(line, sizeof(line), "%s", text);
	size_t n = strlen(line);
	while (n > 0 && font_width(&smallFont, line) > room) {
		while (n > 0 && line[n] != ' ') n--;
		line[n] = 0;
		if (n > 0 && font_width(&smallFont, line) > room) n--;
	}
	drawFontText(fb, width, &smallFont, line, x, y + 1, r, g, b);
	drawFitted(fb, width, &smallFont, text + n + (text[n] == ' '), x, y + 13, room, r, g, b);
}

static void drawQuick(u8* fb, int width) {
	int room = width - SCROLL_W - 4;
	for (int i = 0; i < quickCount(); i++) {
		int y = PAGE_TOP + i * QC_ROW_H - pageScroll;
		if (y <= PAGE_TOP - QC_ROW_H || y >= PAGE_BOTTOM) continue;
		bool group = !quickItems && quickRows[i].kind == QC_CATEGORY;
		if (group) skinButton(fb, width, 2, y + 1, room, QC_ROW_H - 2, SKIN_PLAIN);
		else skinCell(fb, width, 2, y + 1, room, QC_ROW_H - 2, SKIN_PLAIN);
		const char* text = quickItems ? findNames + findItems[findResults[i]].name : quickRows[i].text;
		drawQuickText(fb, width, text, 8, y, room - (group ? 24 : 10), 255, group ? 200 : 255, group ? 60 : 255);
		if (group) drawText(fb, width, room - 10, y + 9, ">", 255, 200, 60);
	}
	if (quickCount() == 0) {
		const char* text = !quickItems ? "Nothing here." : findFailed ? "The list of items could not be read." : !findText[0] ? "Press Find to look for an item." : !findReady() ? "Reading the names of the items..."
			: findTooMany ? "Too many items match. Type more of the name." : "No item has that in its name.";
		drawCentred(fb, width, &smallFont, text, width / 2, 110, 255, 255, 255);
	}
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	drawFitted(fb, width, &overheadFont, quickTitle, 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
	pageButton(fb, width, 4, "Back", false);
	pageButton(fb, width, 8 + PAGE_BUTTON_W, "Find", false);
	if (net.clanName) {
		pageButton(fb, width, 12 + PAGE_BUTTON_W * 2, "Public", !quickToClan);
		pageButton(fb, width, 16 + PAGE_BUTTON_W * 3, "Clan", quickToClan);
	}
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, quickTotal(width));
}

static void pressQuick(int x, int y, int width) {
	(void)width;
	if (y < PAGE_BUTTON_Y || y >= PAGE_BUTTON_Y + PAGE_BUTTON_H || x < 4) return;
	int button = (x - 4) / (PAGE_BUTTON_W + 4);
	panelDirty = true;
	if (button == 0) quickBack();
	else if (button == 1 && quickItems) quickAskItem();
	else if (button == 1) quickSearch();
	else if (net.clanName && (button == 2 || button == 3)) quickToClan = button == 3;
}

static void pressQuickCell(int x, int y, int width) {
	int at = (y - PAGE_TOP + pageScroll) / QC_ROW_H;
	if (y < PAGE_TOP || x >= width - SCROLL_W || at < 0 || at >= quickCount()) return;
	if (quickItems) {
		quickValues[quickValueCount++] = findItems[findResults[at]].id;
		quickNext();
		return;
	}
	const QuickRow row = quickRows[at];
	if (row.kind == QC_CATEGORY) {
		if (quickDepth < QC_DEPTH) quickStack[quickDepth++] = row.id;
		quickRebuild();
	} else if (row.kind == QC_PHRASE) {
		char text[QC_TEXT];
		if (!quickRead(row.id, text, sizeof(text), quickGaps, &quickGapCount, NULL)) return;
		quickPhrase = row.id;
		quickValueCount = 0;
		quickNext();
	} else {
		quickValues[quickValueCount++] = row.id;
		quickNext();
	}
}
