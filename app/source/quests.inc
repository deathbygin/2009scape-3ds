// The Quest List tab, the Achievement Diary it swaps with, and the journal both of them open. The client's own scripts work out the list from the game's variables,
// so each quest gets the same name, colour and place as the original, and only the drawing is done here.
// Pressing a quest asks the server for its journal: one press, one request. Scrolling sends nothing.

#define QUEST_INTERFACE 274
#define QUEST_LIST_PARENT (QUEST_INTERFACE << 16 | 1)
#define QUEST_TITLE (QUEST_INTERFACE << 16 | 2)
#define QUEST_SWAP_BUTTON 3
#define DIARY_INTERFACE 259
#define DIARY_SWAP_BUTTON 8
#define DIARY_ROWS 26
#define DIARY_NOT_STARTED 0xFF0000 // the server only sends colours for what has been started
#define SWAP_W 72
#define JOURNAL_INTERFACE 275
#define JOURNAL_LIST_PARENT (JOURNAL_INTERFACE << 16 | 6)
#define JOURNAL_TITLE (JOURNAL_INTERFACE << 16 | 2)
#define QUEST_ROWS 200
#define QUEST_ROW_H 15
#define QUEST_LIST_TOP (CONTENT_TOP + 15)
#define QUEST_REFRESH_MS 600
#define JOURNAL_ROWS 400
#define JOURNAL_COLS 64
#define JOURNAL_ROW_H 13
#define JOURNAL_TOP 26
#define JOURNAL_BOTTOM (SCREEN_H - 4)
#define JOURNAL_STRUCK 0x1000000u
#define CLOSE_W 52
#define CLOSE_H 20
#define SCROLL_W 22
#define SCROLL_STEP 120
#define SCROLL_DRAG_PIXELS 8

typedef struct {
	char text[40];
	int component, y, colour;
	bool pressable;
} QuestRow;

typedef struct {
	char text[JOURNAL_COLS + 1];
	u32 marks[JOURNAL_COLS]; // the colour of each letter, and whether it is struck through
} JournalRow;

static QuestRow questRows[QUEST_ROWS];
static int questRowCount, questTotal, questScroll;
static char questTitle[40];
static int questTitleColour;
static bool questAvailable;

// Each area of the diary has its name and then its three levels, all of which open the area's journal.
typedef struct {
	int component; // -1 for a heading
	const char* text;
} DiaryRow;

static const DiaryRow DIARY[DIARY_ROWS] = {
	{-1, "Free Play Tasks"},
	{2, "Lumbridge/Draynor"}, {3, "Beginner"}, {4, "Easy"}, {5, "Medium"},
	{-1, "Members' Tasks"},
	{11, "Karamja"}, {12, "Easy"}, {13, "Medium"}, {14, "Hard"},
	{15, "Varrock"}, {16, "Easy"}, {17, "Medium"}, {18, "Hard"},
	{23, "Falador"}, {24, "Easy"}, {25, "Medium"}, {26, "Hard"},
	{19, "Fremennik"}, {20, "Easy"}, {21, "Medium"}, {22, "Hard"},
	{27, "Seers' Village"}, {28, "Easy"}, {29, "Medium"}, {30, "Hard"},
};
static int diaryScroll;
static bool diaryAvailable;
static long diaryVersion = -1;

static bool diaryRowIsArea(int row) {
	return DIARY[row].component == 2 || (DIARY[row].component >= 11 && (DIARY[row].component - 11) % 4 == 0);
}

static JournalRow journalRows[JOURNAL_ROWS];
static int journalRowCount, journalScroll, journalWidth;
static char journalTitle[48];
static bool journalOpen;
static long journalVersion = -1;

// Keeps an interface's scripts up to date while its tab is showing. Returns true if anything ran.
typedef struct {
	int iface;
	bool loaded;
	long varps, stats, invs;
	u32 refreshed;
	int ms, result;
} TabScript;

// What changed since a version, with -1 if too much did to say.
static int recentChanges(const int* ring, long from, long to, int* out) {
	if (to - from >= NET_CHANGE_RING) {
		out[0] = -1;
		return 1;
	}
	int count = 0;
	for (long i = from; i < to; i++) out[count++] = ring[i % NET_CHANGE_RING];
	return count;
}

static bool refreshTabScript(TabScript* t) {
	if (!net_interface_is_open(&net, t->iface)) return false;
	u32 now = (u32)nowMs();
	bool changed = t->varps != net.varpVersion || t->stats != net.statVersion || t->invs != net.invVersion;
	if (t->loaded && (!changed || now - t->refreshed < QUEST_REFRESH_MS)) return false;
	int varpList[NET_CHANGE_RING], statList[NET_CHANGE_RING], everything = -1;
	int varpCount = recentChanges(net.varpChanges, t->varps, net.varpVersion, varpList);
	int statCount = recentChanges(net.statChanges, t->stats, net.statVersion, statList);
	bool first = !t->loaded, invChanged = t->invs != net.invVersion;
	long before = cs2_instructions();
	t->invs = net.invVersion;
	t->varps = net.varpVersion;
	t->stats = net.statVersion;
	t->refreshed = now;
	int load = first ? cs2_run_load(t->iface) : 0;
	t->loaded = true;
	int varps = first ? cs2_run_varp_changes(t->iface, &everything, 1) : cs2_run_varp_changes(t->iface, varpList, varpCount);
	int stats = first ? cs2_run_stat_changes(t->iface, &everything, 1) : cs2_run_stat_changes(t->iface, statList, statCount);
	int invs = first || invChanged ? cs2_run_inv_changes(t->iface, &everything, 1) : 0;
	t->result = load ? load : varps ? varps : stats ? stats : invs;
	if (cs2_instructions() == before) return false; // nothing here was watching what changed
	t->ms = (int)((u32)nowMs() - now);
	return true;
}

static TabScript questScript = {QUEST_INTERFACE};

static struct {
	bool active, dragged, onBar;
	int startX, startY, startScroll, farSamples;
	u32 startMs;
} listTouch;

// The bar beside a list, held by the stylus. Every step is taken one sample late, so that the last one is never taken:
// that one is often wrong as the stylus lifts, and a pixel of the bar can be many of the list.
typedef struct { int top, track, thumb, most; } ScrollBar;
static struct { int grab, at, next; } barHold;

static int barPlace(const ScrollBar* b, int scroll) {
	return b->top + (b->most > 0 ? (int)((long long)(b->track - b->thumb) * scroll / b->most) : 0);
}

static int barScroll(const ScrollBar* b, int y) {
	int room = b->track - b->thumb, at = y - barHold.grab - b->top;
	if (room <= 0) return 0;
	at = at < 0 ? 0 : at > room ? room : at;
	return (int)(((long long)at * b->most + room / 2) / room);
}

// Beside the thumb, the thumb comes to the stylus. Returns how far down the list is then.
static int barBegin(const ScrollBar* b, int y, int scroll) {
	int place = barPlace(b, scroll);
	bool on = y >= place && y < place + b->thumb;
	barHold.grab = on ? y - place : b->thumb / 2;
	barHold.at = barHold.next = y;
	return on ? scroll : barScroll(b, y);
}

static int barFollow(const ScrollBar* b, int y, int scroll) {
	int now = barHold.next;
	barHold.next = y;
	if (now == barHold.at) return scroll;
	barHold.at = now;
	return barScroll(b, now);
}

static int measureLinesHook(const char* text, int width, int font);

static int invTotal(int inv, int item) {
	const NetInv* n = net_inventory(&net, inv);
	int total = 0;
	if (n) for (int i = 0; i < n->count; i++) if (n->items[i] == item) total += n->amounts[i];
	return total;
}

static int objMembers(int item) {
	const ObjDef* d = itemDef(item);
	return d ? d->members : 0;
}

// Called for each new connection, since the variables start again.
static void resetQuests(void) {
	cs2_init(&world.cache, net.varps);
	net.onVarbit = cs2_set_varbit;
	cs2_set_stats(net.skillLevel, net.skillXp, baseLevel);
	cs2_set_game(invTotal, objMembers, &net.members);
	cs2_set_item_names(itemName);
	cs2_set_text_measure(measureLinesHook);
	questScript.loaded = false;
	questRowCount = 0;
	questScroll = 0;
	diaryScroll = 0;
	diaryAvailable = false;
}

static bool journalActive(void) {
	return journalOpen;
}

static int* tabList(int* top, int* bottom, int* total);
static bool pressTabRow(int x, int y, int width);
static int musicRowAt(int x, int y, int width);
static bool pressMusicLoop(int x, int y, int width);

// The scrolling list showing now, if any, with the part of the screen it has and the height of what is in it.
static int* activeList(int* top, int* bottom, int* total) {
	if (!mapVisible() || dialogActive()) return NULL;
	if (pageActive() && !pageIsConfirm()) return pageList(top, bottom, total);
	if (pageActive()) return NULL;
	if (guideActive()) return guideList(top, bottom, total);
	if (journalOpen) {
		*top = JOURNAL_TOP;
		*bottom = JOURNAL_BOTTOM;
		*total = journalRowCount * JOURNAL_ROW_H;
		return &journalScroll;
	}
	if (panelTab == TAB_QUESTS && diaryAvailable) {
		*top = QUEST_LIST_TOP;
		*bottom = CONTENT_BOTTOM;
		*total = DIARY_ROWS * QUEST_ROW_H;
		return &diaryScroll;
	}
	if (panelTab == TAB_QUESTS && questRowCount > 0) {
		*top = QUEST_LIST_TOP;
		*bottom = CONTENT_BOTTOM;
		*total = questTotal;
		return &questScroll;
	}
	return tabList(top, bottom, total);
}

static void scrollList(int* list, int value, int height, int total) {
	int limit = total - height;
	if (value > limit) value = limit;
	if (value < 0) value = 0;
	if (*list != value) panelDirty = true;
	*list = value;
}

static void rebuildQuests(void) {
	questRowCount = 0;
	questTotal = 0;
	Iface* f = cs2_interface(QUEST_INTERFACE);
	if (!f) return;
	for (int i = 0; i < f->count && questRowCount < QUEST_ROWS; i++) {
		const IfaceComponent* c = &f->components[i];
		if (c->type != COMP_TEXT || c->parent != QUEST_LIST_PARENT || c->hidden || !c->text) continue;
		if (net_component_hidden(&net, c->id) == 1) continue;
		QuestRow row;
		plainText(c->text, row.text, sizeof(row.text));
		if (!row.text[0]) continue;
		row.component = i;
		row.y = c->y;
		row.colour = c->colour;
		// The original only offers an option the component has switched on.
		row.pressable = (c->events >> 1 & 1) && c->opCount > 0 && c->ops[0] && c->ops[0][0] != ' ' && c->ops[0][0] != 0;
		int at = questRowCount++;
		while (at > 0 && questRows[at - 1].y > row.y) {
			questRows[at] = questRows[at - 1];
			at--;
		}
		questRows[at] = row;
		if (row.y + QUEST_ROW_H > questTotal) questTotal = row.y + QUEST_ROW_H;
	}
	const IfaceComponent* title = cs2_component(QUEST_TITLE);
	questTitle[0] = 0;
	if (title && title->text) {
		plainText(title->text, questTitle, sizeof(questTitle));
		questTitleColour = title->colour;
	}
	scrollList(&questScroll, questScroll, CONTENT_BOTTOM - QUEST_LIST_TOP, questTotal);
}

static void addJournalRow(const char* chars, const u32* marks, int length) {
	if (journalRowCount >= JOURNAL_ROWS) return;
	JournalRow* row = &journalRows[journalRowCount++];
	memcpy(row->text, chars, (size_t)length);
	row->text[length] = 0;
	memcpy(row->marks, marks, sizeof(u32) * (size_t)length);
}

// Wraps one line at the spaces, keeping each letter's colour.
static void wrapJournalLine(const char* chars, const u32* marks, int length, int room) {
	if (length == 0) addJournalRow(chars, marks, 0);
	int at = 0;
	while (at < length) {
		int take = textFits(chars + at, length - at, room, JOURNAL_COLS);
		addJournalRow(chars + at, marks + at, take);
		at += take;
		while (at < length && chars[at] == ' ') at++;
	}
}

static void addJournalText(const char* in, u32 colour, int room) {
	static char chars[NET_TEXT_SIZE];
	static u32 marks[NET_TEXT_SIZE];
	int n = 0;
	u32 now = colour, struck = 0;
	for (;;) {
		if (*in == 0 || strncmp(in, "<br>", 4) == 0) {
			wrapJournalLine(chars, marks, n, room);
			n = 0;
			if (*in == 0) break;
			in += 4;
			continue;
		}
		char letter = *in;
		if (letter == '<') {
			const char* end = strchr(in, '>');
			if (end) {
				if (strncmp(in, "<col=", 5) == 0) now = (u32)strtoul(in + 5, NULL, 16) & 0xFFFFFF;
				else if (strncmp(in, "</col>", 6) == 0) now = colour;
				else if (strncmp(in, "<str>", 5) == 0) struck = JOURNAL_STRUCK;
				else if (strncmp(in, "</str>", 6) == 0) struck = 0;
				letter = strncmp(in, "<lt>", 4) == 0 ? '<' : strncmp(in, "<gt>", 4) == 0 ? '>' : 0;
				in = end;
			}
		}
		in++;
		if (letter && n < NET_TEXT_SIZE) {
			chars[n] = letter;
			marks[n++] = now | struck;
		}
	}
}

static void rebuildJournal(int width) {
	journalRowCount = 0;
	journalTitle[0] = 0;
	Iface* f = cs2_interface(JOURNAL_INTERFACE);
	if (!f) return;
	int room = width - SCROLL_W - 12;
	for (int i = 0; i < f->count; i++) {
		const IfaceComponent* c = &f->components[i];
		if (c->type != COMP_TEXT || c->parent != JOURNAL_LIST_PARENT) continue;
		// The cache only holds placeholders here, so what counts is what the server sent.
		const char* text = net_component_text(&net, c->id);
		if (!text || net_component_hidden(&net, c->id) == 1) continue;
		addJournalText(text, (u32)c->colour & 0xFFFFFF, room);
	}
	while (journalRowCount > 0 && !journalRows[journalRowCount - 1].text[0]) journalRowCount--;
	const char* title = net_component_text(&net, JOURNAL_TITLE);
	if (title) plainText(title, journalTitle, sizeof(journalTitle));
	scrollList(&journalScroll, journalScroll, JOURNAL_BOTTOM - JOURNAL_TOP, journalRowCount * JOURNAL_ROW_H);
}

// Runs once per frame. The first run reads scripts from the SD card, so it happens here and not while drawing.
static void updateQuests(void) {
	int width = gameOnBottom ? 400 : 320;
	bool open = net_interface_is_open(&net, JOURNAL_INTERFACE);
	if (open != journalOpen || (open && (journalVersion != net.ifaceVersion || journalWidth != width))) {
		if (open && !journalOpen) journalScroll = 0;
		if (open != journalOpen) listTouch.active = false;
		journalOpen = open;
		journalVersion = net.ifaceVersion;
		journalWidth = width;
		if (open) rebuildJournal(width);
		panelDirty = true;
	}
	if (panelTab != TAB_QUESTS || !mapVisible()) return;
	bool diary = net_interface_is_open(&net, DIARY_INTERFACE);
	if (diary != diaryAvailable || (diary && diaryVersion != net.ifaceVersion)) panelDirty = true;
	diaryAvailable = diary;
	diaryVersion = net.ifaceVersion;
	bool available = net_interface_is_open(&net, QUEST_INTERFACE);
	if (available != questAvailable) panelDirty = true;
	questAvailable = available;
	if (!available) return;
	if (!refreshTabScript(&questScript)) return;
	rebuildQuests();
	panelDirty = true;
}

static void drawSprite(u8* fb, int width, const Sprite* s, int x, int y);

// Returns false if everything fits, and then there is nothing to drag.
static bool listBar(int top, int bottom, int total, ScrollBar* b) {
	int height = bottom - top;
	b->top = top + 18;
	b->track = height - 36;
	b->most = total - height;
	if (b->most <= 0 || b->track <= 0) return false;
	b->thumb = b->track * height / total;
	if (b->thumb < 8) b->thumb = 8;
	return true;
}

static void drawScrollBar(u8* fb, int width, int top, int bottom, int scroll, int total) {
	int x = width - SCROLL_W, height = bottom - top, w = SCROLL_W - 2;
	fillRect(fb, width, x, top, w, height, 35, 32, 27);
	for (int i = 0; i < 2; i++) {
		int y = i ? bottom - 18 : top;
		if (!skinArrows[i].pixels) {
			skinButton(fb, width, x, y, w, 18, SKIN_PLAIN);
			drawText(fb, width, x + 6, y + 5, i ? "v" : "^", 255, 255, 255);
		} else drawSprite(fb, width, &skinArrows[i], x + (w - skinArrows[i].width) / 2, y + (18 - skinArrows[i].height) / 2);
	}
	ScrollBar b;
	if (!listBar(top, bottom, total, &b)) return;
	int y = barPlace(&b, scroll), thumb = b.thumb;
	fillRect(fb, width, x + 1, y, w - 2, thumb, 118, 102, 84); // the original's colours for the bar
	fillRect(fb, width, x + 2, y + 1, w - 3, thumb - 1, 51, 45, 37);
	fillRect(fb, width, x + 2, y + 1, w - 4, thumb - 2, 77, 66, 51);
}

static void drawSwapButton(u8* fb, int width, const char* label) {
	skinButton(fb, width, width - SWAP_W - 2, CONTENT_TOP + 1, SWAP_W, 13, SKIN_PLAIN);
	drawText(fb, width, width - SWAP_W / 2 - 2 - textWidth(label) / 2, CONTENT_TOP + 4, label, 255, 255, 255);
}

static void drawDiary(u8* fb, int width) {
	drawHeading(fb, width, 8, CONTENT_TOP + 3, "Achievement Diary");
	drawSwapButton(fb, width, "Quests");
	for (int i = 0; i < DIARY_ROWS; i++) {
		int y = QUEST_LIST_TOP + i * QUEST_ROW_H - diaryScroll + 3;
		if (y < QUEST_LIST_TOP || y + 11 > CONTENT_BOTTOM) continue;
		u32 colour = 0xFF981F;
		int x = 8;
		if (DIARY[i].component >= 0) {
			const char* sent = net_component_text(&net, DIARY_INTERFACE << 16 | DIARY[i].component);
			const char* tag = sent ? strstr(sent, "<col=") : NULL;
			colour = tag ? (u32)strtoul(tag + 5, NULL, 16) & 0xFFFFFF : DIARY_NOT_STARTED;
			x = diaryRowIsArea(i) ? 24 : 48;
		}
		drawText(fb, width, x, y, DIARY[i].text, (u8)(colour >> 16), (u8)(colour >> 8), (u8)colour);
	}
	drawScrollBar(fb, width, QUEST_LIST_TOP, CONTENT_BOTTOM, diaryScroll, DIARY_ROWS * QUEST_ROW_H);
}

static void drawQuests(u8* fb, int width) {
	if (diaryAvailable) {
		drawDiary(fb, width);
		return;
	}
	if (!questAvailable || questRowCount == 0) {
		const char* text = questAvailable ? "Loading..." : "Not available yet";
		drawText(fb, width, (width - textWidth(text)) / 2, 116, text, 200, 190, 170);
		return;
	}
	drawSwapButton(fb, width, "Diary");
	drawText(fb, width, 8, CONTENT_TOP + 3, questTitle, (u8)(questTitleColour >> 16), (u8)(questTitleColour >> 8), (u8)questTitleColour);
	for (int i = 0; i < questRowCount; i++) {
		const QuestRow* row = &questRows[i];
		int y = QUEST_LIST_TOP + row->y - questScroll + 3;
		if (y < QUEST_LIST_TOP || y + 11 > CONTENT_BOTTOM) continue;
		char text[40];
		snprintf(text, sizeof(text), "%.39s", row->text);
		int x = row->pressable ? 8 : (width - SCROLL_W - textWidth(text)) / 2;
		drawText(fb, width, x, y, text, (u8)(row->colour >> 16), (u8)(row->colour >> 8), (u8)row->colour);
	}
	drawScrollBar(fb, width, QUEST_LIST_TOP, CONTENT_BOTTOM, questScroll, questTotal);
}

static void drawJournal(u8* fb, int width) {
	skinPaper(fb, width, 0, 0, width, SCREEN_H);
	drawText(fb, width, 8, 8, journalTitle, 138, 8, 8);
	int closeX = width - CLOSE_W - 2;
	skinButton(fb, width, closeX, 2, CLOSE_W, CLOSE_H, SKIN_PLAIN);
	skinLabel(fb, width, closeX, 2, CLOSE_W, CLOSE_H, "Close", "Close", 255, 255, 255);
	for (int i = 0; i < journalRowCount; i++) {
		const JournalRow* row = &journalRows[i];
		int y = JOURNAL_TOP + i * JOURNAL_ROW_H - journalScroll + 2;
		if (y < JOURNAL_TOP || y + 8 > JOURNAL_BOTTOM) continue;
		int length = (int)strlen(row->text), x = 6;
		for (int at = 0; at < length;) {
			u32 mark = row->marks[at];
			int end = at;
			while (end < length && row->marks[end] == mark) end++;
			char run[JOURNAL_COLS + 1];
			memcpy(run, row->text + at, (size_t)(end - at));
			run[end - at] = 0;
			drawText(fb, width, x, y, run, (u8)(mark >> 16), (u8)(mark >> 8), (u8)mark);
			if (mark & JOURNAL_STRUCK) fillRect(fb, width, x, y + 4, textWidth(run), 1, (u8)(mark >> 16), (u8)(mark >> 8), (u8)mark);
			x += textWidth(run);
			at = end;
		}
	}
	drawScrollBar(fb, width, JOURNAL_TOP, JOURNAL_BOTTOM, journalScroll, journalRowCount * JOURNAL_ROW_H);
}

static int questRowAt(int y) {
	int at = y - QUEST_LIST_TOP + questScroll;
	if (y < QUEST_LIST_TOP || y >= CONTENT_BOTTOM) return -1;
	for (int i = 0; i < questRowCount; i++) if (at >= questRows[i].y && at < questRows[i].y + QUEST_ROW_H) return i;
	return -1;
}

// The whole line above the list swaps between quests and the diary, as it is too thin to aim at the button.
static bool pressQuestSwap(int y) {
	if (panelTab != TAB_QUESTS || !mapVisible() || dialogActive() || journalActive() || pageActive() || guideActive() || screenActive()) return false;
	if (y < CONTENT_TOP || y >= QUEST_LIST_TOP) return false;
	if (diaryAvailable) net_button(&net, DIARY_INTERFACE, DIARY_SWAP_BUTTON);
	else if (questAvailable) net_button(&net, QUEST_INTERFACE, QUEST_SWAP_BUTTON);
	else return false;
	actionsSent++;
	return true;
}

static void pressQuestRow(int y) {
	if (diaryAvailable && panelTab == TAB_QUESTS && !journalOpen) {
		int at = (y - QUEST_LIST_TOP + diaryScroll) / QUEST_ROW_H;
		if (y < QUEST_LIST_TOP || y >= CONTENT_BOTTOM || at >= DIARY_ROWS || DIARY[at].component < 0) return;
		net_button(&net, DIARY_INTERFACE, DIARY[at].component);
		actionsSent++;
		return;
	}
	int row = questRowAt(y);
	if (journalOpen || panelTab != TAB_QUESTS || row < 0 || !questRows[row].pressable) return;
	net_button(&net, QUEST_INTERFACE, questRows[row].component);
	actionsSent++;
}

static void pressListRow(int x, int y, int width) {
	if (pageActive()) {
		pressPageCell(x, y, width);
		return;
	}
	if (guideActive()) return;
	if (!pressTabRow(x, y, width)) pressQuestRow(y);
}

// A press that does not depend on dragging, which also makes it the way in for the cursor on the top screen.
static bool pressList(int x, int y, int width) {
	if (pressQuestSwap(y) || pressMusicLoop(x, y, width)) return true;
	int top, bottom, total;
	int* list = activeList(&top, &bottom, &total);
	if (!list && !(journalOpen && mapVisible() && !dialogActive())) return false;
	if (journalOpen && x >= width - CLOSE_W - 2 && y < 2 + CLOSE_H) {
		net_close_modal(&net);
		actionsSent++;
		return true;
	}
	if (y >= top && y < bottom && x >= width - SCROLL_W) {
		if (y < top + 18) scrollList(list, *list - SCROLL_STEP, bottom - top, total);
		else if (y >= bottom - 18) scrollList(list, *list + SCROLL_STEP, bottom - top, total);
		return true;
	}
	if (journalOpen) return true;
	if (y < top || y >= bottom) return false;
	pressListRow(x, y, width);
	return true;
}

static bool speedGrab(int startX, int startY, touchPosition touch, bool longEnough); // in controls.inc

// The stylus on a list: nothing happens until it lifts, since it may be about to scroll.
static bool listTouchBegin(int x, int y, int width) {
	int top, bottom, total;
	int* list = activeList(&top, &bottom, &total);
	if (!list || y < top || y >= bottom) return false;
	listTouch.onBar = x >= width - SCROLL_W;
	if (listTouch.onBar) {
		ScrollBar b;
		if (!listBar(top, bottom, total, &b) || y < b.top || y >= b.top + b.track) return false; // the arrows are pressed
		scrollList(list, barBegin(&b, y, *list), bottom - top, total);
	}
	listTouch.active = true;
	listTouch.dragged = false;
	listTouch.startX = x;
	listTouch.startY = y;
	listTouch.startScroll = *list;
	listTouch.farSamples = 0;
	listTouch.startMs = (u32)nowMs();
	return true;
}

static bool listTouching(void) {
	return listTouch.active;
}

static void listTouchCancel(void) {
	listTouch.active = false;
	panelTipCancel();
}

static void handleListTouch(u32 held, touchPosition touch) {
	int top, bottom, total;
	int* list = activeList(&top, &bottom, &total);
	if (!list) {
		listTouch.active = false;
		return;
	}
	if (held & KEY_TOUCH) {
		// As with the bag, an empty sample is noise and one far sample is not yet a drag.
		if (touch.px == 0 && touch.py == 0) return;
		if (listTouch.onBar) {
			ScrollBar b;
			if (listBar(top, bottom, total, &b)) scrollList(list, barFollow(&b, touch.py, *list), bottom - top, total);
			return;
		}
		int dy = touch.py - listTouch.startY;
		listTouch.farSamples = abs(dy) >= SCROLL_DRAG_PIXELS ? listTouch.farSamples + 1 : 0;
		if (listTouch.farSamples >= 2) listTouch.dragged = true;
		if (!listTouch.dragged && speedGrab(listTouch.startX, listTouch.startY, touch, (u32)nowMs() - listTouch.startMs >= BAG_HOLD_MS)) {
			listTouch.active = false;
			return;
		}
		if (listTouch.dragged) scrollList(list, listTouch.startScroll - dy, bottom - top, total);
		else if (pageActive() && (u32)nowMs() - listTouch.startMs >= BAG_HOLD_MS) {
			listTouch.active = false; // a hold lists the options, and the lift then does nothing
			openPageMenu(listTouch.startX, listTouch.startY, 320);
		} else if (musicRowAt(listTouch.startX, listTouch.startY, 320) >= 0 && (u32)nowMs() - listTouch.startMs >= BAG_HOLD_MS) {
			listTouch.active = false;
			openMusicMenu(listTouch.startX, listTouch.startY, 320);
		}
		return;
	}
	listTouch.active = false;
	if (!listTouch.dragged && !listTouch.onBar) pressListRow(listTouch.startX, listTouch.startY, 320);
}
