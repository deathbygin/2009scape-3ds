// Windows made to fit a small panel. What belongs together stays together at its own size: a choice with its picture and
// its words becomes a card, and a choice that is only words becomes a button. The cards are then packed into rows as wide
// as the panel, with the rest of the text wrapped between them, and it all scrolls. The frame of the window is left out.

#define LIST_PARTS 640
#define LIST_GROUPS 160
#define LIST_WIDE 308     // leaves room for the bar at the side
#define LIST_BESIDE 206   // the same with the player shown on the right
#define LIST_W listWide
#define LIST_TICK 180     // a mark that is smaller than the space it has
#define LIST_LEFT 3
#define LIST_BAR_W 6
#define LIST_GAP 4
#define LIST_PAD 5
#define LIST_BUTTON_H 30  // enough for a fingertip
#define LIST_REACH 26     // how far words can be from the choice they belong to
#define LIST_CARD_ART 833
#define LIST_CARD_EDGE 9

static const int16_t LIST_SCREENS[] = {700, 6, 11, 12, 14, 28, 125, 126, 134, 161, 163, 164, 301, 368, 375, 523, 540, 619, 643, 647, 648, 654, 655, 787, 837,
	 74, 104, 140, 153, 197, 267, 326, 332, 382, 396, 400, 429, 433, 434, 435,
	436, 437, 467, 468, 477, 478, 522, 560, 564, 565, 568, 574, 579, 580, 581, 583, 591, 592, 593, 594, 596, 205, 632, 640, 650, 652, 657, 668, 685, 686, 697, 723,
	732, 735, 767, 779};

// What stands in rows and columns on the original, with no part to say which belong together: each place is a card.
typedef struct {
	int16_t id, x, y, w, h; // the first place
	int8_t across, down;
} ListCells;

static const ListCells LIST_CELLS[] = {
	{28, 21, 54, 87, 110, 5, 2}, {125, 115, 68, 96, 64, 3, 3}, {126, 20, 8, 92, 48, 2, 5}, {523, 0, 48, 82, 28, 2, 13}, {540, 60, 74, 400, 52, 1, 4},
	{161, 22, 28, 80, 22, 3, 1}, {161, 50, 128, 410, 24, 1, 2}, {161, 50, 222, 290, 18, 1, 4},
	{163, 22, 28, 80, 22, 3, 1}, {163, 50, 132, 410, 52, 1, 3}, {164, 22, 28, 80, 22, 3, 1}, {164, 50, 130, 410, 31, 1, 5},
	{643, 18, 62, 478, 26, 1, 1}, {643, 18, 110, 478, 38, 1, 5}, {654, 50, 112, 430, 15, 1, 10}, {655, 50, 112, 430, 15, 1, 10},
	{787, 60, 120, 400, 36, 1, 1}, {787, 60, 159, 400, 30, 1, 5},
};

// Where the columns of a table go. A column is known by where its words start on the original.
typedef struct {
	int16_t id;
	struct {
		int16_t from, x, w;
		int8_t line, align; // as the game counts it: 0 for left, 1 for the middle, 2 for right
	} column[4];
} ListTable;

static const ListTable LIST_TABLES[] = {
	{643, {{18, 6, 80, 0, 0}, {134, 90, 210, 0, 2}, {284, 6, 140, 1, 0}, {386, 150, 150, 1, 2}}},
	{654, {{50, 4, 26, 0, 2}, {80, 38, 200, 0, 0}, {410, 240, 60, 0, 2}, {0, 0, 0, 0, 0}}},
	{655, {{50, 4, 26, 0, 2}, {80, 38, 200, 0, 0}, {410, 240, 60, 0, 2}, {0, 0, 0, 0, 0}}},
	{787, {{60, 4, 146, 0, 1}, {270, 154, 146, 0, 1}, {0, 0, 0, 0, 0}, {0, 0, 0, 0, 0}}},
};

static const struct {
	int16_t id;
	const char* title;
} LIST_TITLES[] = {{11, "Deposit Box"}, {12, "Your Bag"}, {648, "Your Bag"}, {126, "Your Tools"}, {647, "Party Chest"}, {787, "Crashed Star"}, {161, "Slayer Rewards"},
	{163, "Slayer Rewards"}, {164, "Slayer Rewards"}, {134, "Choose a skill"}, {368, "How to play"}, {375, "Disguise"}};

static const char* list_title(int id) {
	for (size_t i = 0; i < sizeof(LIST_TITLES) / sizeof(LIST_TITLES[0]); i++) if (LIST_TITLES[i].id == id) return LIST_TITLES[i].title;
	return NULL;
}

static const ListTable* list_table(int id) {
	for (size_t i = 0; i < sizeof(LIST_TABLES) / sizeof(LIST_TABLES[0]); i++) if (LIST_TABLES[i].id == id) return &LIST_TABLES[i];
	return NULL;
}

typedef struct {
	ScreenItem item;      // where it is on the original's screen, and on the panel once placed
	int16_t inkLeft, inkRight, inkTop, inkBottom; // what of that shows
	int16_t group;        // -1 while it has none
	int16_t slot;         // one more than which slot of an old container it is, or 0
	uint8_t acts, words, inScroller, reflow, shown, align; // the last is one more than the way a table has it, or 0
	uint16_t shrunk;      // how large a model is drawn, in 256ths, or 0 for as it is
	int order;
} ListPart;

typedef struct {
	int16_t left, top, right, bottom; // what shows of it, on the original's screen
	int16_t hitLeft, hitTop, hitRight, hitBottom; // the same for what can be pressed
	int16_t x, y, w, h;   // where its card goes
	uint8_t acts, pictures, words, foot, inScroller, used, cell, chosen;
	int order;
} ListGroup;

typedef struct RowPage RowPage;
static const RowPage* rowPage; // the one of screenrows.inc that is laid out, or NULL
static ListPart* listParts;
static ListGroup listGroups[LIST_GROUPS];
static int listHeading; // whether the first group is the heading
static int listPartCount, listGroupCount, listWide = LIST_WIDE, listFigure; // the figure is one more than its part
static char listNames[LIST_GROUPS][28]; // what choices with nothing written on them do

// Changing clothes, hair and the like, where the player is shown all the while.
static int list_makeover(int id) {
	return id == 205 || (id >= 591 && id <= 596);
}

static int list_known(int id) {
	for (size_t i = 0; i < sizeof(LIST_SCREENS) / sizeof(LIST_SCREENS[0]); i++) if (LIST_SCREENS[i] == id) return 1;
	return 0;
}

// The art of windows, scroll bars and plain buttons, which the panel has its own of. In pairs, from and to.
static int list_frame(int sprite) {
	static const int16_t ART[] = {170, 174, 297, 297, 301, 302, 310, 316, 444, 449, 535, 541, 773, 773, 788, 792, 820, 852, 856, 859, 913, 920, 940, 940, 943, 943,
		960, 961, 987, 997, 1064, 1064, 1074, 1075, 1121, 1125};
	for (size_t i = 0; i < sizeof(ART) / sizeof(ART[0]); i += 2) if (sprite >= ART[i] && sprite <= ART[i + 1]) return 1;
	return 0;
}

static char listName[28];

// Whether a part can be pressed. -1 is for one that only closes the window, which the bar has a button for.
static int list_acts(const ScreenHost* host, const ScreenItem* at) {
	ScreenItem one = *at;
	Screen alone;
	ScreenEntry found[2];
	memset(&alone, 0, sizeof(alone));
	alone.items = &one;
	alone.itemCount = 1;
	one.x = one.y = one.left = one.top = 0;
	one.right = one.w = 8;
	one.bottom = one.h = 8;
	if (at->c->type == COMP_INVENTORY) return 0;
	int count = screen_entries(&alone, host, 2, 2, found, 2);
	if (count == 0) return 0;
	snprintf(listName, sizeof(listName), "%.27s", found[0].label);
	// A button with words on it that closes the window is still an answer.
	return strncmp(found[0].label, "Close", 5) == 0 && at->w <= 40 ? -1 : 1;
}

static int list_colour(int colour) {
	int r = colour >> 16 & 255, g = colour >> 8 & 255, b = colour & 255;
	if (r * 3 + g * 6 + b > 900) return colour;
	if (r > 90 && g < 60 && b < 60) return 0xFF6040; // the dark reds were meant for parchment
	if (g > r && g > b) return 0x50E050;
	if (b > r && b > g + 30) return 0x80B0FF;
	return 0xFFFFFF;
}

static int list_gap(int low, int high, int otherLow, int otherHigh) {
	return otherLow > high ? otherLow - high : low > otherHigh ? low - otherHigh : 0;
}

static void list_join(ListPart* p, int g) {
	ListGroup* to = &listGroups[g];
	p->group = (int16_t)g;
	if (!to->used) {
		to->used = 1;
		to->left = to->top = 32000;
		to->right = to->bottom = -32000;
		to->order = p->order;
		to->inScroller = p->inScroller;
	}
	if (p->shown) {
		if (p->inkLeft < to->left) to->left = p->inkLeft;
		if (p->inkTop < to->top) to->top = p->inkTop;
		if (p->inkRight > to->right) to->right = p->inkRight;
		if (p->inkBottom > to->bottom) to->bottom = p->inkBottom;
		if (p->words) to->words++;
		else to->pictures++;
	}
	if (p->order < to->order) to->order = p->order;
}

static int list_new_group(void) {
	if (listGroupCount >= LIST_GROUPS) return -1;
	memset(&listGroups[listGroupCount], 0, sizeof(ListGroup));
	return listGroupCount++;
}

// An old container is as many parts as it has slots with something in them.
static void list_slots(const ScreenHost* host, const ScreenItem* at, int order, int inScroller) {
	const IfaceComponent* c = at->c;
	const NetInv* inv = container(host, c->id);
	int acts = 0;
	for (int k = 0; k < 5; k++) if (c->ops[k] && c->ops[k][0]) acts = 1;
	for (int slot = 0; inv && c->width > 0 && slot < c->width * c->height && slot < inv->count && listPartCount < LIST_PARTS; slot++) {
		if (inv->items[slot] < 0) continue;
		int x, y;
		slot_place(at, slot, &x, &y);
		ListPart* p = &listParts[listPartCount++];
		memset(p, 0, sizeof(*p));
		p->item = *at;
		p->item.x = p->inkLeft = (int16_t)x;
		p->item.y = p->inkTop = (int16_t)y;
		p->item.w = ICON_W;
		p->item.h = ICON_H;
		p->item.slot = p->slot = (int16_t)(slot + 1);
		p->inkRight = (int16_t)(x + ICON_W);
		p->inkBottom = (int16_t)(y + ICON_H);
		p->group = -1;
		p->acts = (uint8_t)acts;
		p->shown = 1;
		p->inScroller = (uint8_t)inScroller;
		p->order = (inScroller ? order : y) * 65536 + (y > 0 ? y : 0);
	}
}

// How much of a line of text or a paragraph shows.
static void list_ink(const ScreenHost* host, ListPart* p) {
	static const char* starts[MAX_LINES];
	static const char* ends[MAX_LINES];
	static char made[MAX_TEXT];
	const ScreenItem* at = &p->item;
	const IfaceComponent* c = at->c;
	p->inkLeft = at->x;
	p->inkTop = at->y;
	p->inkRight = (int16_t)(at->x + at->w);
	p->inkBottom = (int16_t)(at->y + at->h);
	if (c->type == COMP_SPRITE && c->spriteId == LIST_TICK) p->inkRight = (int16_t)(at->x + 16), p->inkBottom = (int16_t)(at->y + 16);
	const GameFont* f = c->type == COMP_TEXT ? host->font(c->font) : NULL;
	if (!f) return;
	const char* text = words_of(host, c, passes(c, host), made);
	int spacing = c->vpadding ? c->vpadding : f->lineHeight, pads = f->topPad + f->bottomPad;
	int single = at->h < pads + spacing && at->h < spacing * 2;
	int count = split(f, text, single ? -1 : at->w, starts, ends), widest = 0;
	for (int i = 0; i < count; i++) {
		int w = text_width(f, starts[i], ends[i]);
		if (w > widest) widest = w;
	}
	int tall = count * spacing + 2, x = c->halign == 1 ? at->x + (at->w - widest) / 2 : c->halign == 2 ? at->x + at->w - widest : at->x;
	int y = c->valign == 1 ? at->y + (at->h - tall) / 2 : c->valign == 2 ? at->y + at->h - tall : at->y;
	p->inkLeft = (int16_t)x;
	p->inkRight = (int16_t)(x + widest);
	p->inkTop = (int16_t)y;
	p->inkBottom = (int16_t)(y + tall);
}

static void list_collect(Screen* s, const ScreenHost* host) {
	listPartCount = listFigure = 0;
	int answered = 0; // the safety test puts what it says about an answer over the question
	for (int i = 0; i < s->itemCount && s->id == 697; i++) if ((s->items[i].c->id & 65535) == 26) answered = 1;
	for (int i = 0; i < s->itemCount && listPartCount < LIST_PARTS; i++) {
		const ScreenItem* at = &s->items[i];
		const IfaceComponent* c = at->c;
		if (answered && (c->id & 65535) < 26) continue;
		int acts = list_acts(host, at);
		if (acts < 0 || (acts && at->w > 330 && at->h > 200)) continue;
		if (!acts && c->type == COMP_MODEL && (s->id == 400 || s->id == 700)) continue; // only there to look nice
		int shown = 1, words = 0;
		switch (c->type) {
		case COMP_LAYER: shown = 0; break;
		case COMP_RECT: shown = c->filled && at->w <= 44 && at->h <= 44 && c->alpha < 200; break;
		case COMP_LINE: shown = 0; break;
		case COMP_SPRITE:
			shown = c->itemPlusOne || (c->spriteId >= 0 && c->spriteId != 952 && c->spriteId != 953 && (!list_frame(c->spriteId) || (s->id == 583 && c->spriteId == 943)) && at->w > 6 && at->h > 6 && at->w <= 200 && at->h <= 200);
			break;
		case COMP_MODEL:
			if (c->modelId == -1 && !c->itemPlusOne && c->modelKind < 2) shown = 0;
			else shown = acts || (at->w <= (s->id == 652 ? 220 : 110) && at->h <= (s->id == 652 ? 220 : 150) && at->w > 8 && c->modelId != 24206 && c->modelId != 24207); break; // those are skulls in the corners
		case COMP_TEXT: {
			static char made[MAX_TEXT];
			const char* text = words_of(host, c, passes(c, host), made);
			while (*text == ' ') text++;
			if ((s->id == 134 || s->id == 11 || s->id == 368) && at->y < 80) text = ""; // which is in the bar
			words = shown = *text != 0 && strcmp(text, "Body Text") != 0; // which is there until something else is said
			break;
		}
		default: break;
		}
		if (c->type == COMP_MODEL && !acts && list_makeover(s->id)) { // the tallest is the whole person
			if (c->modelId == -1 && !c->itemPlusOne && c->modelKind < 2) continue;
			if (listFigure && at->h <= listParts[listFigure - 1].item.h) continue;
			ListPart* p = listFigure ? &listParts[listFigure - 1] : &listParts[listPartCount++];
			memset(p, 0, sizeof(*p));
			p->item = *at;
			p->group = -2;
			if (!listFigure) listFigure = listPartCount;
			continue;
		}
		if (!shown && !acts && c->type != COMP_INVENTORY) continue;
		if (c->type == COMP_INVENTORY) shown = 0;
		if (at->w <= 0 || at->h <= 0) continue;
		int isSlots = c->type == COMP_INVENTORY;
		ListPart* p = &listParts[listPartCount++];
		memset(p, 0, sizeof(*p));
		p->item = *at;
		p->group = -1;
		p->acts = (uint8_t)acts;
		p->words = (uint8_t)words;
		p->shown = (uint8_t)shown;
		// What is in a list that scrolls comes where the list is, however far down it goes.
		int y = at->y, parent = c->parent;
		for (int depth = 0; depth < 6 && parent != -1; depth++) {
			const IfaceComponent* up = NULL;
			int upY = 0, upH = 0;
			for (int k = 0; k < s->itemCount; k++) {
				if (s->items[k].c->id != parent || s->items[k].c->child >= 0) continue;
				up = s->items[k].c;
				upY = s->items[k].y;
				upH = s->items[k].h;
				break;
			}
			if (!up) break;
			if (up->scrollMaxV > upH) {
				p->inScroller = 1;
				y = upY;
				break;
			}
			parent = up->parent;
		}
		if (isSlots) { // this was only to find where it is
			int scrolls = p->inScroller;
			listPartCount--;
			list_slots(host, at, y, scrolls);
			continue;
		}
		if (s->id == 161 && at->x > 340 && at->y > 215) { // about the whole list, which it was beside
			p->item.y = (int16_t)(at->y + 75);
			y += 75;
		}
		p->order = y * 65536 + (p->item.y > 0 ? p->item.y : 0);
		list_ink(host, p);
	}
}

// What the names, materials and marks of the furniture to build are about, since they are far from its picture.
static void list_furniture(void) {
	static const int8_t SLOTS[7] = {0, 2, 4, 6, 1, 3, 5};
	for (int i = 0; i < listPartCount; i++) {
		ListPart* p = &listParts[i];
		int part = p->item.c->id & 65535, at = part >= 97 && part < 132 ? (part - 97) / 5 : part >= 133 && part < 140 ? part - 133 : part >= 140 && part < 147 ? part - 140 : -1;
		if (at < 0 || p->group != -1) continue;
		p->group = -3; // for one that is not there
		for (int k = 0; k < listPartCount; k++) if (listParts[k].slot == SLOTS[at] + 1 && listParts[k].group >= 0) {
			list_join(p, listParts[k].group);
			break;
		}
	}
}

static void list_cells(int id) {
	for (size_t n = 0; n < sizeof(LIST_CELLS) / sizeof(LIST_CELLS[0]); n++) {
		const ListCells* k = &LIST_CELLS[n];
		if (k->id != id) continue;
		int16_t made[32];
		memset(made, -1, sizeof(made));
		for (int i = 0; i < listPartCount; i++) {
			ListPart* p = &listParts[i];
			int x = (p->inkLeft + p->inkRight) / 2 - k->x, y = (p->inkTop + p->inkBottom) / 2 - k->y;
			if (p->group != -1 || x < 0 || y < 0 || x >= k->w * k->across || y >= k->h * k->down) continue;
			int at = y / k->h * k->across + x / k->w;
			if (at >= 32) continue;
			if (made[at] < 0) made[at] = (int16_t)list_new_group();
			if (made[at] < 0) return;
			ListGroup* g = &listGroups[made[at]];
			p->order = (k->y + y / k->h * k->h) * 65536 + k->y + y / k->h * k->h;
			list_join(p, made[at]);
			g->cell = 1;
			if (p->acts) g->acts = 1;
		}
	}
}

static void list_group(int id) {
	listGroupCount = 0;
	list_cells(id);
	int before = listGroupCount;
	int highest = -1, firstChoice = 32000;
	for (int i = 0; i < listPartCount; i++) if (listParts[i].acts && listParts[i].item.y < firstChoice) firstChoice = listParts[i].item.y;
	for (int i = 0; i < listPartCount; i++) { // the heading is not about any one choice
		ListPart* p = &listParts[i];
		if (p->group != -1 || !p->words || p->acts || p->inScroller || p->item.w < 100 || (p->item.w < 170 && (p->inkBottom > firstChoice + 4 || abs(p->item.x * 2 + p->item.w - CANVAS_W) > 60)) || p->inkTop > 62 || p->inkBottom - p->inkTop > 32) continue;
		if (highest < 0 || p->inkTop < listParts[highest].inkTop) highest = i;
	}
	listHeading = highest >= 0 ? before + 1 : 0;
	if (highest >= 0) {
		int g = list_new_group();
		if (g >= 0) list_join(&listParts[highest], g);
	}
	for (int i = 0; i < listPartCount; i++) { // the choices first, joining any that share a place
		ListPart* p = &listParts[i];
		if (!p->acts || p->group != -1) continue;
		int into = -1;
		for (int g = 0; g < listGroupCount && into < 0; g++) {
			const ListGroup* o = &listGroups[g];
			if (p->slot) break;
			if (!o->acts || o->cell) continue;
			int left = p->item.x > o->hitLeft ? p->item.x : o->hitLeft, top = p->item.y > o->hitTop ? p->item.y : o->hitTop;
			int right = p->item.x + p->item.w < o->hitRight ? p->item.x + p->item.w : o->hitRight, bottom = p->item.y + p->item.h < o->hitBottom ? p->item.y + p->item.h : o->hitBottom;
			int size = p->item.w * p->item.h, other = (o->hitRight - o->hitLeft) * (o->hitBottom - o->hitTop);
			if (right > left && bottom > top && (right - left) * (bottom - top) * 2 > (size < other ? size : other)) into = g;
		}
		if (into < 0) {
			into = list_new_group();
			if (into < 0) return;
			ListGroup* o = &listGroups[into];
			o->hitLeft = p->item.x;
			o->hitTop = p->item.y;
			o->hitRight = (int16_t)(p->item.x + p->item.w);
			o->hitBottom = (int16_t)(p->item.y + p->item.h);
		}
		ListGroup* o = &listGroups[into];
		o->acts = 1;
		if (p->item.x < o->hitLeft) o->hitLeft = p->item.x;
		if (p->item.y < o->hitTop) o->hitTop = p->item.y;
		if (p->item.x + p->item.w > o->hitRight) o->hitRight = (int16_t)(p->item.x + p->item.w);
		if (p->item.y + p->item.h > o->hitBottom) o->hitBottom = (int16_t)(p->item.y + p->item.h);
		list_join(p, into);
	}
	for (int a = 0; a < listGroupCount; a++) { // a mark to tick goes with the words beside it
		ListGroup* mark = &listGroups[a];
		if (!mark->used || !mark->acts || mark->cell || mark->words || mark->hitRight - mark->hitLeft > 30 || mark->hitBottom - mark->hitTop > 30) continue;
		for (int b = 0; b < listGroupCount; b++) {
			ListGroup* o = &listGroups[b];
			if (b == a || !o->used || !o->acts || o->cell || !o->words || list_gap(mark->hitTop, mark->hitBottom, o->hitTop, o->hitBottom) || list_gap(mark->hitLeft, mark->hitRight, o->hitLeft, o->hitRight) > 24) continue;
			for (int i = 0; i < listPartCount; i++) if (listParts[i].group == a) list_join(&listParts[i], b);
			if (mark->hitLeft < o->hitLeft) o->hitLeft = mark->hitLeft;
			if (mark->hitRight > o->hitRight) o->hitRight = mark->hitRight;
			mark->used = 0;
			break;
		}
	}
	int choices = listGroupCount;
	if (id == 396) list_furniture();
	for (int i = 0; i < listPartCount; i++) { // then what each is about
		ListPart* p = &listParts[i];
		if (p->group != -1) continue;
		int best = -1, nearest = LIST_REACH + 1, middleX = (p->inkLeft + p->inkRight) / 2, middleY = (p->inkTop + p->inkBottom) / 2;
		for (int g = 0; g < choices; g++) {
			const ListGroup* o = &listGroups[g];
			if (!o->used || !o->acts || o->cell || o->inScroller != p->inScroller) continue;
			int away;
			if (middleX >= o->hitLeft && middleX <= o->hitRight && middleY >= o->hitTop && middleY <= o->hitBottom) away = -1;
			else {
				int plain = o->hitBottom - o->hitTop < 34 && o->pictures == 0 && o->words; // a button says all there is
				if (plain || p->inkRight - p->inkLeft > 200) continue;
				int across = list_gap(p->inkLeft, p->inkRight, o->hitLeft, o->hitRight), down = list_gap(p->inkTop, p->inkBottom, o->hitTop, o->hitBottom);
				away = across + down + (across && down ? 12 : 0);
				if (!across) away += abs(middleX - (o->hitLeft + o->hitRight) / 2) / 8;
				if (p->inkBottom <= o->hitTop) away += 4; // names mostly come underneath
			}
			if (away < nearest) {
				nearest = away;
				best = g;
			}
		}
		if (best >= 0) list_join(p, best);
	}
	for (int a = 0; a < choices; a++) { // an empty box to tick can be a long way from its words
		ListGroup* box = &listGroups[a];
		if (!box->used || !box->acts || box->cell || box->words || box->hitRight - box->hitLeft > 40 || box->hitBottom - box->hitTop > 40) continue;
		for (int i = 0; i < listPartCount; i++) {
			ListPart* p = &listParts[i];
			int middle = (p->inkTop + p->inkBottom) / 2;
			if (p->group < 0 && p->words && !box->pictures && middle >= box->hitTop && middle <= box->hitBottom) list_join(p, a);
		}
	}
	for (int i = 0; i < listPartCount; i++) { // each paragraph that is left is by itself, with any picture beside it
		ListPart* p = &listParts[i];
		if (p->group != -1 || !p->words) continue;
		int g = list_new_group();
		if (g < 0) return;
		list_join(p, g);
	}
	for (int i = 0; i < listPartCount; i++) {
		ListPart* p = &listParts[i];
		if (p->group != -1) continue;
		int best = -1, nearest = 40;
		for (int g = choices; g < listGroupCount; g++) {
			const ListGroup* o = &listGroups[g];
			if (g == listHeading - 1 || o->pictures || o->inScroller != p->inScroller || o->words == 0) continue;
			int across = list_gap(p->inkLeft, p->inkRight, o->left, o->right), down = list_gap(p->inkTop, p->inkBottom, o->top, o->bottom);
			if (down == 0 && across < nearest) {
				nearest = across;
				best = g;
			}
		}
		if (best < 0) best = list_new_group();
		if (best < 0) return;
		list_join(p, best);
	}
}

static int list_plain(const ListGroup* g) {
	return g->acts && !g->cell && g->pictures == 0 && g->words == 1;
}

// Moves everything in a group so that its corner comes to a place on the panel, counted from the top of the list.
static const ListTable* listTable;

static void list_put(ListGroup* g, int index, int x, int y, int w, int h) {
	g->x = (int16_t)x;
	g->y = (int16_t)y;
	g->w = (int16_t)w;
	g->h = (int16_t)h;
	const ListTable* table = g->cell ? listTable : NULL;
	if (table) {
		for (int i = 0; i < listPartCount; i++) {
			ListPart* p = &listParts[i];
			if (p->group != index) continue;
			int c = 0;
			while (c < 3 && table->column[c + 1].from > 0 && p->item.x >= table->column[c + 1].from) c++;
			int lines = table->column[3].line + 1;
			p->item.x = (int16_t)(x + table->column[c].x);
			p->item.w = table->column[c].w;
			p->item.h = (int16_t)(h / lines);
			p->item.y = (int16_t)(y + table->column[c].line * (h / lines - 2));
			p->reflow = 1;
			p->align = (uint8_t)(table->column[c].align + 1);
		}
		return;
	}
	int excess = g->right - g->left - (w - 8), middle = (g->left + g->right) / 2;
	if (excess > 0) { // what is on the right moves in, since there is room between
		for (int i = 0; i < listPartCount; i++) {
			ListPart* p = &listParts[i];
			if (p->group != index || p->inkLeft <= middle) continue;
			p->item.x = (int16_t)(p->item.x - excess);
			for (int k = 0; k < listPartCount && p->words; k++) { // unless that is over something, when it goes under it
				const ListPart* q = &listParts[k];
				if (q->group != index || !q->words || q->inkLeft > middle || q->inkRight <= p->inkLeft - excess || q->inkBottom <= p->inkTop + 2 || q->inkTop >= p->inkBottom - 2) continue;
				p->item.y = (int16_t)(p->item.y + q->inkBottom - p->inkTop + 2);
				break;
			}
		}
		g->right = (int16_t)(g->right - excess);
	}
	if (listNames[index][0]) h -= 12;
	int moveX = x + (w - (g->right - g->left)) / 2 - g->left, moveY = y + (h - (g->bottom - g->top)) / 2 - g->top;
	for (int i = 0; i < listPartCount; i++) {
		ListPart* p = &listParts[i];
		if (p->group != index) continue;
		p->item.x = (int16_t)(p->item.x + moveX);
		p->item.y = (int16_t)(p->item.y + moveY);
	}
}

static ListPart* list_words(int index) {
	for (int i = 0; i < listPartCount; i++) if (listParts[i].group == index && listParts[i].words) return &listParts[i];
	return NULL;
}

// How tall a paragraph is at a width.
static int list_tall(const ScreenHost* host, const IfaceComponent* c, int width) {
	static const char* starts[MAX_LINES];
	static const char* ends[MAX_LINES];
	static char made[MAX_TEXT];
	const GameFont* f = host->font(c->font);
	if (!f) return 0;
	int spacing = c->vpadding ? c->vpadding : f->lineHeight;
	return split(f, words_of(host, c, passes(c, host), made), width, starts, ends) * spacing + 5;
}

static void list_wrap(ListPart* p, int x, int y, int w, int h) {
	p->item.x = (int16_t)x;
	p->item.y = (int16_t)y;
	p->item.w = (int16_t)w;
	p->item.h = (int16_t)h;
	p->reflow = 1;
}

static int listMakeover, listColumns, listChest; // read down one side of the window before the other

static int list_sort_of(const ListGroup* g) { // the parts of the body, their colours, then the styles
	return g->words ? 2 : g->right - g->left <= 40 && g->bottom - g->top <= 40 && g->acts ? 1 : 0;
}

static int list_before(const ListGroup* a, const ListGroup* b) {
	if (listMakeover && list_sort_of(a) != list_sort_of(b)) return list_sort_of(a) < list_sort_of(b);
	if (listChest) {
		int sideA = a->left + a->right > CANVAS_W + 40, sideB = b->left + b->right > CANVAS_W + 40;
		if (sideA != sideB) return sideA < sideB;
	}
	if (listColumns && a->inScroller && b->inScroller) {
		int sideA = a->left + a->right > CANVAS_W, sideB = b->left + b->right > CANVAS_W;
		if (sideA != sideB) return sideA < sideB;
	}
	int rowA = a->order / 65536, rowB = b->order / 65536;
	if (a->inScroller != b->inScroller || !a->inScroller) if (abs(rowA - rowB) > 12) return rowA < rowB;
	if (a->inScroller && b->inScroller && rowA != rowB) return rowA < rowB;
	if (abs(a->top - b->top) > 12) return a->top < b->top;
	return a->left < b->left;
}

static void list_lay(Screen* s, const ScreenHost* host) {
	static int16_t line[LIST_GROUPS];
	ScreenFit* fit = &s->fit;
	int count = 0, scrolls = 0, heading = -1;
	listMakeover = list_makeover(s->id);
	listColumns = s->id == 267;
	listChest = s->id == 647;
	listTable = list_table(s->id);
	int pinned = listMakeover || s->id == 134 || s->id == 647;
	const char* title = list_title(s->id);
	for (int g = 0; g < listGroupCount; g++) {
		if (listGroups[g].inScroller) scrolls = 1;
		if (!listGroups[g].used || listGroups[g].right <= listGroups[g].left) continue;
		int n = count++;
		while (n > 0 && list_before(&listGroups[g], &listGroups[line[n - 1]])) {
			line[n] = line[n - 1];
			n--;
		}
		line[n] = (int16_t)g;
	}
	fit->title[0] = 0;
	int first = 0;
	for (int n = 0; n < count; n++) { // the heading goes in the bar
		const ListGroup* g = &listGroups[line[n]];
		if (title || g->cell || g->acts || g->pictures || !g->words || g->inScroller || g->top >= s->top + 60 || g->bottom - g->top >= 34 || g->right - g->left >= 330) continue;
		if (heading < 0 || g->top < listGroups[line[heading]].top) heading = n;
	}
	if (title) snprintf(fit->title, sizeof(fit->title), "%s", title);
	if (heading >= 0) {
		static char made[MAX_TEXT];
		plain_text(words_of(host, list_words(line[heading])->item.c, 0, made), fit->title, sizeof(fit->title));
		listGroups[line[heading]].used = 0;
		count--;
		for (int n = heading; n < count; n++) line[n] = line[n + 1];
		for (int n = 0; n < count; n++) { // some have it twice
			const ListGroup* g = &listGroups[line[n]];
			char again[80];
			if (g->acts || g->cell || g->pictures || g->words != 1) continue;
			plain_text(words_of(host, list_words(line[n])->item.c, 0, made), again, sizeof(again));
			if (strcmp(again, fit->title)) continue;
			listGroups[line[n]].used = 0;
			count--;
			for (int k = n--; k < count; k++) line[k] = line[k + 1];
		}
	}
	int foot = 0;
	for (int n = 0; n < count && pinned; n++) { // paying for it stays in sight too
		ListGroup* g = &listGroups[line[n]];
		if (!g->acts || (strncmp(listNames[line[n]], "Confirm", 7) && strncmp(listNames[line[n]], "CONFIRM", 7) && strcmp(listNames[line[n]], "Accept"))) continue;
		g->foot = 1;
		foot = LIST_BUTTON_H + LIST_GAP;
		if (!g->words) for (int i = 0; i < listPartCount; i++) if (listParts[i].group == line[n]) listParts[i].shown = 0;
	}
	if (scrolls) { // what is under a list that scrolls stays in sight
		for (int n = count - 1; n >= first; n--) {
			ListGroup* g = &listGroups[line[n]];
			if (g->inScroller) break;
			if (list_plain(g) && !listMakeover) g->foot = 1, foot = LIST_BUTTON_H + LIST_GAP;
		}
	}
	int y = LIST_GAP, footX = 0, footCount = 0;
	for (int n = first; n < count; n++) if (listGroups[line[n]].foot) footCount++;
	for (int n = first; n < count;) {
		int index = line[n];
		ListGroup* g = &listGroups[index];
		if (g->foot) {
			int w = (LIST_W - LIST_GAP * (footCount - 1)) / footCount;
			ListPart* p = list_words(index);
			g->x = (int16_t)(LIST_LEFT + footX);
			g->y = (int16_t)(FIT_H - LIST_BUTTON_H - 2);
			g->w = (int16_t)w;
			g->h = LIST_BUTTON_H;
			if (p) list_wrap(p, g->x + 4, g->y, w - 8, LIST_BUTTON_H), listNames[index][0] = 0;
			footX += w + LIST_GAP;
			n++;
			continue;
		}
		const ListGroup* next = n + 1 < count ? &listGroups[line[n + 1]] : NULL;
		if (!g->acts && !g->cell && !g->pictures && g->words == 1 && next && !next->acts && !next->cell && !next->pictures && next->words == 1 && abs(next->top - g->top) <= 5
			&& next->left >= g->right - 4 && g->right - g->left + next->right - next->left + 12 <= LIST_W) { // a name and its value
			int w = g->right - g->left, other = next->right - next->left, tall = g->bottom - g->top;
			int x = LIST_LEFT + (LIST_W - w - other - 10) / 2;
			list_put(g, index, x, y, w, tall);
			list_put(&listGroups[line[n + 1]], line[n + 1], x + w + 10, y, other, tall);
			y += tall + 1;
			n += 2;
			continue;
		}
		if (!g->acts && !g->cell) { // text to read, with its picture on the left
			ListPart* p = list_words(index);
			int beside = 0, picTall = 0;
			if (g->pictures) for (int i = 0; i < listPartCount; i++) {
				ListPart* q = &listParts[i];
				if (q->group != index || q->words) continue;
				int w = q->item.w;
				if (!p) {
					q->item.x = (int16_t)(LIST_LEFT + (LIST_W - w) / 2);
					q->item.y = (int16_t)y;
				} else {
					q->item.x = LIST_LEFT + 2;
					q->item.y = (int16_t)y;
					beside = w + 8;
				}
				if (q->item.h > picTall) picTall = q->item.h;
			}
			int tall = p ? list_tall(host, p->item.c, LIST_W - beside - 6) : 0;
			if (p) list_wrap(p, LIST_LEFT + 3 + beside, y + (tall < picTall ? (picTall - tall) / 2 : 0), LIST_W - beside - 6, tall);
			g->x = LIST_LEFT;
			g->y = (int16_t)y;
			g->w = LIST_W;
			g->h = (int16_t)(tall > picTall ? tall : picTall);
			const ListGroup* below = n + 1 < count ? &listGroups[line[n + 1]] : NULL;
			int lines = below && !below->acts && !below->cell && !below->pictures && !g->pictures && below->top - g->bottom < 6 && below->left < g->right; // of one paragraph
			y += g->h + (lines ? -2 : LIST_GAP);
			n++;
			continue;
		}
		// Choices that follow each other and are of one sort share a grid.
		int same = n, wide = 0, plain = list_plain(g);
		while (same < count && (listGroups[line[same]].acts || listGroups[line[same]].cell) && listGroups[line[same]].cell == g->cell && !listGroups[line[same]].foot && list_plain(&listGroups[line[same]]) == plain) {
			const ListGroup* o = &listGroups[line[same]];
			int w = o->cell && listTable ? LIST_W - LIST_PAD * 2 : o->right - o->left;
			if (listMakeover && same > n && list_sort_of(o) != list_sort_of(g)) break;
			if (!plain && !o->cell && same > n && (w > wide * 2 || w * 2 < wide) && wide > 0) break;
			if (w > wide) wide = w;
			same++;
		}
		int small = !plain && same - n > 6 && (listMakeover ? list_sort_of(g) == 1 : wide <= 24); // such as colours to choose from
		if (!plain && !small) for (int k = n; k < same; k++) { // say what a picture does
			ListGroup* o = &listGroups[line[k]];
			char* name = listNames[line[k]];
			if (o->words || o->bottom - o->top < 20) name[0] = 0;
			const GameFont* f = name[0] ? host->font(494) : NULL;
			int w = f ? font_width(f, name) - LIST_PAD * 2 + 6 : 0;
			if (!f) name[0] = 0;
			if (w > wide) wide = w;
		} else for (int k = n; k < same; k++) listNames[line[k]][0] = 0;
		wide += plain ? 20 : LIST_PAD * 2;
		if (small) wide = wide - LIST_PAD * 2 + 8;
		else if (wide < 46) wide = 46;
		int columns = (LIST_W + LIST_GAP) / (wide + LIST_GAP), left = same - n;
		if (columns < 1) columns = 1;
		if (columns > left) columns = left;
		if (plain && columns > 3) columns = 3;
		int cell = (LIST_W - LIST_GAP * (columns - 1)) / columns;
		while (n < same) {
			int tall = 0, across = same - n < columns ? same - n : columns;
			for (int k = 0; k < across; k++) {
				const ListGroup* o = &listGroups[line[n + k]];
				int h = plain ? list_tall(host, list_words(line[n + k])->item.c, cell - 16) + 6 : o->bottom - o->top + (small ? 8 : LIST_PAD * 2) + (listNames[line[n + k]][0] ? 12 : 0);
				if (o->cell && listTable) h = o->acts ? LIST_BUTTON_H : listTable->column[3].line ? 34 : 24;
				else if (o->cell && !o->acts) h -= 4;
				else if (h < LIST_BUTTON_H && !small) h = LIST_BUTTON_H;
				if (h > tall) tall = h;
			}
			for (int k = 0; k < across; k++) {
				ListGroup* o = &listGroups[line[n + k]];
				int x = LIST_LEFT + k * (cell + LIST_GAP);
				if (plain) {
					o->x = (int16_t)x;
					o->y = (int16_t)y;
					o->w = (int16_t)cell;
					o->h = (int16_t)tall;
					list_wrap(list_words(line[n + k]), x + 8, y, cell - 16, tall);
				} else {
					list_put(o, line[n + k], x, y, cell, tall);
				}
			}
			y += tall + LIST_GAP;
			n += across;
		}
	}
	fit->tall = (int16_t)y;
	fit->foot = (int16_t)foot;
	int most = y - (FIT_H - foot);
	if (most < 0) most = 0;
	fit->most = (int16_t)most;
	if (fit->scroll > most) fit->scroll = (int16_t)most;
	if (fit->scroll < 0) fit->scroll = 0;
}

// All that can be pressed covers the whole of its card. The drawing is done from the parts instead.
static void list_keep(Screen* s, const ScreenHost* host) {
	const ScreenFit* fit = &s->fit;
	int kept = 0;
	for (int i = 0; i < listPartCount && kept < s->itemRoom; i++) {
		const ListPart* p = &listParts[i];
		if (i == listFigure - 1) {
			ScreenItem figure = p->item;
			fit_clip(&figure, 0, 0);
			s->items[kept++] = figure;
			continue;
		}
		if (p->group < 0 || !listGroups[p->group].used) continue;
		const ListGroup* g = &listGroups[p->group];
		int model = p->item.c->type == COMP_MODEL;
		if (!p->acts && !model) continue;
		ScreenItem at = p->item;
		if (p->acts) {
			int up = g->foot ? 0 : fit->scroll;
			at.x = g->x;
			at.y = (int16_t)(g->y - up);
			at.w = g->w;
			at.h = g->h;
			if (s->id == 28) { // taking one and taking all share a card
				listName[0] = 0;
				list_acts(host, &p->item);
				int all = strncmp(listName, "Take All", 8) == 0, room = LIST_BUTTON_H + 4;
				at.h = (int16_t)(all ? room : g->h - room);
				if (all) at.y = (int16_t)(at.y + g->h - room);
			}
			at.left = 0;
			at.right = FIT_W;
			at.top = 0;
			at.bottom = (int16_t)(g->foot ? FIT_H : FIT_H - fit->foot);
		} else {
			fit_clip(&at, 0, 0); // only here so that it is built
		}
		s->items[kept++] = at;
	}
	s->itemCount = kept;
	fit_bounds(s, FIT_W, FIT_H);
}

static void list_layout(Screen* s, const ScreenHost* host) {
	if (!listParts) listParts = malloc(sizeof(ListPart) * LIST_PARTS);
	if (!listParts) return;
	listWide = list_makeover(s->id) ? LIST_BESIDE : LIST_WIDE;
	rowPage = NULL;
	list_collect(s, host);
	list_group(s->id);
	ScreenFit* fit = &s->fit;
	fit->kind = FIT_LIST;
	fit->artCount = 0;
	for (int g = 0; g < listGroupCount; g++) listNames[g][0] = 0;
	for (int i = 0; i < listPartCount; i++) {
		const ListPart* p = &listParts[i];
		if (p->group < 0 || !p->acts || listNames[p->group][0]) continue;
		ScreenItem at = p->item;
		listName[0] = 0;
		if (p->slot) {
			const NetInv* inv = container(host, at.c->id);
			if (inv) item_name(host, inv->items[p->slot - 1], inv->amounts[p->slot - 1], listName, sizeof(listName));
		} else list_acts(host, &at);
		static const char* const SAYS_NOTHING[] = {"Ok", "Select", "Continue", "Choose", "null", "Off/On", ""};
		if (strncmp(listName, "Deposit beast", 13) == 0) snprintf(listName, sizeof(listName), "Familiar's items");
		int useful = strlen(listName) < 24;
		for (size_t k = 0; k < sizeof(SAYS_NOTHING) / sizeof(SAYS_NOTHING[0]); k++) if (strcmp(listName, SAYS_NOTHING[k]) == 0) useful = 0;
		if (useful && strncmp(listName, "Select ", 7) == 0) memmove(listName, listName + 7, strlen(listName + 7) + 1);
		if (useful) memcpy(listNames[p->group], listName, sizeof(listName));
	}
	list_lay(s, host);
	if (listFigure) {
		ListPart* p = &listParts[listFigure - 1];
		int right = LIST_LEFT + LIST_W + 10;
		p->item.x = (int16_t)(right + (FIT_W - right - p->item.w) / 2);
		p->item.y = (int16_t)((FIT_H - p->item.h) / 2);
	}
	list_keep(s, host);
}

static void list_card(const Target* t, const ScreenHost* host, int x, int y, int w, int h, int* later) {
	const Sprite* s = host->sprite(LIST_CARD_ART, later);
	if (!s || s->innerWidth < LIST_CARD_EDGE * 2 + 1 || s->innerHeight < LIST_CARD_EDGE * 2 + 1) {
		fill(t, x, y, w, h, 0x54442E, 256);
		frame(t, x, y, w, h, 0x6E5A3C, 256);
		return;
	}
	int sw = s->innerWidth, sh = s->innerHeight, e = LIST_CARD_EDGE;
	for (int py = 0; py < h; py++) {
		if (y + py < t->top || y + py >= t->bottom) continue;
		int sy = py < e ? py : py >= h - e ? sh - (h - py) : e + (py - e) % (sh - e * 2);
		for (int px = 0; px < w; px++) {
			if (x + px < t->left || x + px >= t->right) continue;
			int sx = px < e ? px : px >= w - e ? sw - (w - px) : e + (px - e) % (sw - e * 2);
			uint32_t c = s->pixels[sy * sw + sx];
			if (c >> 24 >= 128) blend(&t->pixels[(y + py) * CANVAS_W + x + px], c & 0xFFFFFF, 256);
		}
	}
}

static void list_beside(Screen* s, const ScreenHost* host);
static void rows_foot(const Target* t, const ScreenHost* host);

// Draws the rows from one to another. The list part of them can be all that is needed after moving the rest.
static void list_rows(Screen* s, const ScreenHost* host, int from, int to) {
	const ScreenFit* fit = &s->fit;
	for (int pass = 0; pass < 2; pass++) { // what stays at the bottom comes last
		Target t = {s->pixels, 0, pass ? FIT_H - fit->foot : 0, FIT_W, pass ? FIT_H : FIT_H - fit->foot};
		if (t.top < from) t.top = from;
		if (t.bottom > to) t.bottom = to;
		if (t.top >= t.bottom) continue;
		int up = pass ? 0 : fit->scroll;
		for (int g = 0; g < listGroupCount; g++) {
			const ListGroup* o = &listGroups[g];
			if (o->used && (o->acts || o->cell) && o->foot == pass && o->w > 0 && o->y - up < t.bottom && o->y - up + o->h > t.top) list_card(&t, host, o->x, o->y - up, o->w, o->h, &s->later);
			if (o->chosen) for (int e = 0; e < 2; e++) frame(&t, o->x + e, o->y - up + e, o->w - e * 2, o->h - e * 2, 0xFF981F, 256);
		}
		if (pass) rows_foot(&t, host);
		for (int i = 0; i < listPartCount * 2; i++) { // the words last, over any picture
			const ListPart* p = &listParts[i % listPartCount];
			if (p->words != (i >= listPartCount)) continue;
			if (!p->shown || p->group < 0 || !listGroups[p->group].used || listGroups[p->group].foot != pass) continue;
			ScreenItem at = p->item;
			at.y = (int16_t)(at.y - up + (s->id == 652 && at.c->type == COMP_MODEL ? 45 : 0)); // gravestones stand above their places
			int beyond = p->item.c->type == COMP_MODEL ? 100 : 20; // a model is not held to its place
			if (at.y - beyond >= t.bottom || at.y + at.h + beyond < t.top) continue;
			IfaceComponent* c = at.c;
			int active = passes(c, host);
			if (p->slot) {
				const NetInv* inv = container(host, c->id);
				if (inv && p->slot <= inv->count) item_picture(&t, host, inv->items[p->slot - 1], inv->amounts[p->slot - 1], 1, at.x, at.y, ICON_W, ICON_H, 256, &s->later);
				continue;
			}
			if (!p->words) {
				int viewW = c->modelViewW, viewH = c->modelViewH;
				if (p->shrunk) c->modelViewW = at.w * 256 / p->shrunk, c->modelViewH = at.h * 256 / p->shrunk;
				draw_item(s, host, &at, &t, active);
				c->modelViewW = viewW;
				c->modelViewH = viewH;
				continue;
			}
			int colour = c->colour, other = c->activeColour;
			uint8_t halign = c->halign, valign = c->valign, shadowed = c->shadowed;
			c->colour = list_colour(colour);
			c->activeColour = list_colour(other);
			c->shadowed = 1;
			liftTags = 1;
			if (p->reflow) {
				c->valign = listGroups[p->group].acts ? 1 : 0;
				if (listGroups[p->group].acts) c->halign = 1;
				if (p->align) c->halign = (uint8_t)(p->align - 1), c->valign = 1;
			}
			draw_item(s, host, &at, &t, active);
			c->colour = colour;
			c->activeColour = other;
			c->halign = halign;
			c->valign = valign;
			c->shadowed = shadowed;
			liftTags = 0;
		}
		const GameFont* f = host->font(494);
		for (int g = 0; g < listGroupCount && f; g++) {
			const ListGroup* o = &listGroups[g];
			if (!o->used || !o->acts || o->foot != pass || !listNames[g][0] || o->w <= 0 || o->y - up >= t.bottom || o->y - up + o->h <= t.top) continue;
			Pen pen = {0xFF981F, 0xFF981F, 0, 0, -1, -1};
			letters(&t, f, listNames[g], listNames[g] + strlen(listNames[g]), o->x + (o->w - font_width(f, listNames[g])) / 2, (o->foot ? o->y + (o->h - 11) / 2 : o->y + o->h - 15) - up, &pen, 256);
		}
	}
}

static void list_draw(Screen* s, const ScreenHost* host) {
	list_rows(s, host, 0, FIT_H);
	s->fit.shown = s->fit.scroll;
	list_beside(s, host);
}

int screen_draw_scrolled(Screen* s, const ScreenHost* host) {
	ScreenFit* fit = &s->fit;
	int room = FIT_H - fit->foot, by = fit->scroll - fit->shown, far = by < 0 ? -by : by;
	if (fit->kind != FIT_LIST || !s->pixels || s->cover || s->later || listFigure || far >= room) return 0;
	if (far == 0) return 1;
	int width = LIST_LEFT + LIST_W + 2, top = by > 0 ? room - far : 0;
	for (int n = 0; n < room - far; n++) {
		int y = by > 0 ? n : room - 1 - n;
		memcpy(s->pixels + y * CANVAS_W, s->pixels + (y + by) * CANVAS_W, sizeof(uint16_t) * (size_t)width);
	}
	Target strip = {s->pixels, 0, top, width, top + far};
	fill(&strip, 0, top, width, far, BACKGROUND, 256);
	list_rows(s, host, top, top + far);
	fit->shown = fit->scroll;
	list_beside(s, host);
	return 1;
}

static void list_beside(Screen* s, const ScreenHost* host) {
	const ScreenFit* fit = &s->fit;
	Target all = {s->pixels, 0, 0, FIT_W, FIT_H};
	if (listFigure) {
		ScreenItem at = listParts[listFigure - 1].item;
		draw_item(s, host, &at, &all, 0);
	}
	int x, room, bar;
	if (screen_fit_bar(s, &x, &room, &bar)) {
		fill(&all, x, 0, LIST_BAR_W, room, 0x1C1810, 256);
		fill(&all, x, (room - bar) * fit->scroll / fit->most, LIST_BAR_W, bar, 0x8C7C58, 256);
	}
}

int screen_fit_bar(const Screen* s, int* x, int* room, int* thumb) {
	const ScreenFit* fit = &s->fit;
	if (fit->kind != FIT_LIST || fit->most <= 0) return 0;
	*x = LIST_LEFT + LIST_W + 3;
	*room = FIT_H - fit->foot;
	*thumb = *room * *room / fit->tall;
	if (*thumb < 20) *thumb = 20;
	return 1;
}
