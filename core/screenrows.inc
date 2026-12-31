// Windows that are one long table of things to choose, each with a picture, a name and a price. Every row of the original
// becomes a card: its picture shrunk to fit on the left, its name beside that and what it costs on the right. The parts of
// a row are not tied together in the cache, so they are matched by where they are. A picture is matched by where it is
// drawn, since that can be a whole row away from its place.

#define ROWS_ART_X 4
#define ROWS_ART_W 54
#define ROWS_NAME_X 62
#define ROWS_REACHES 48
#define ROWS_ART_BOX 128   // a picture is turned about the middle of this, and it is large so that shrinking it is exact
#define ROWS_FOOT_H 38
#define ROWS_ACCEPT_W 84
#define ROWS_TOTALS 4

struct RowPage {
	int16_t id, tall;          // how tall a card is
	int16_t costX, costW;
	int16_t noteAt, costAt;    // where those columns start on the original, counted from the row
	int16_t accept;            // the button that takes what was chosen, or -1 if choosing is all there is to do
	int16_t totals;            // the first of the names of what there is to spend, with the amounts after them, or -1
	const char* does;          // what pressing a card does
};

static const RowPage ROW_PAGES[] = {
	{397, 44, 300, 0, 1000, 1000, -1, -1, "Choose"},
	{402, 44, 224, 80, 1000, 200, -1, -1, "Build"},
	{491, 50, 226, 78, 235, 330, 213, 215, "Choose"},
};

// How far a picture reaches, from the corner of its place.
typedef struct {
	int component;
	int16_t left, top, right, bottom;
} RowReach;

static RowReach rowReaches[ROWS_REACHES];
static int rowReachCount, rowReachScreen = -1;
static IfaceComponent* rowTotals[ROWS_TOTALS * 2];
static int rowChosen = -1;              // the component of the card last pressed, where that is not the end of it
static int rowParts[LIST_GROUPS];       // the component each card presses

static const RowPage* row_page(int id) {
	for (size_t i = 0; i < sizeof(ROW_PAGES) / sizeof(ROW_PAGES[0]); i++) if (ROW_PAGES[i].id == id) return &ROW_PAGES[i];
	return NULL;
}

// NULL until its model has been built.
static const RowReach* row_reach(const ScreenHost* host, const ScreenItem* at) {
	for (int i = 0; i < rowReachCount; i++) if (rowReaches[i].component == at->c->id) return &rowReaches[i];
	int kind, id, amount;
	if (rowReachCount >= ROWS_REACHES || !wanted_model(at->c, passes(at->c, host), &kind, &id, &amount)) return NULL;
	const CachedModel* m = find_model(kind, id, amount);
	if (!m || !m->base || m->base->vertexCount == 0) return NULL;
	float low[2], high[2];
	Point* points = project(at, m->base, m->base->vx, m->base->vy, m->base->vz, low, high);
	if (!points) return NULL;
	free(points);
	if (high[0] < low[0]) return NULL;
	RowReach* r = &rowReaches[rowReachCount++];
	*r = (RowReach){at->c->id, (int16_t)(low[0] - at->x), (int16_t)(low[1] - at->y), (int16_t)(high[0] - at->x + 1), (int16_t)(high[1] - at->y + 1)};
	return r;
}

static ListPart* rows_part(const ScreenItem* at, int group) {
	if (listPartCount >= LIST_PARTS) return NULL;
	ListPart* p = &listParts[listPartCount++];
	memset(p, 0, sizeof(*p));
	p->item = *at;
	p->group = (int16_t)group;
	p->shown = 1;
	return p;
}

static void rows_words(const ScreenItem* at, int group, int x, int y, int w, int h, int align) {
	ListPart* p = rows_part(at, group);
	if (!p) return;
	p->words = 1;
	p->align = (uint8_t)(align + 1);
	list_wrap(p, x, y, w, h);
}

// Shrinks the pictures of a row together until they fit, and puts them in the middle of their place.
static void rows_art(const ScreenHost* host, int group, const RowPage* k) {
	const ListGroup* g = &listGroups[group];
	int left = 32000, top = 32000, right = -32000, bottom = -32000, room = k->tall - 6;
	for (int i = 0; i < listPartCount; i++) {
		const ListPart* p = &listParts[i];
		const RowReach* r = p->group == group && !p->words ? row_reach(host, &p->item) : NULL;
		if (!r) continue;
		if (p->item.x + r->left < left) left = p->item.x + r->left;
		if (p->item.y + r->top < top) top = p->item.y + r->top;
		if (p->item.x + r->right > right) right = p->item.x + r->right;
		if (p->item.y + r->bottom > bottom) bottom = p->item.y + r->bottom;
	}
	if (right <= left || bottom <= top) return;
	int scale = 256, across = ROWS_ART_W * 256 / (right - left), down = room * 256 / (bottom - top);
	if (across < scale) scale = across;
	if (down < scale) scale = down;
	int middleX = g->x + ROWS_ART_X + ROWS_ART_W / 2, middleY = g->y + k->tall / 2;
	for (int i = 0; i < listPartCount; i++) {
		ListPart* p = &listParts[i];
		if (p->group != group || p->words) continue;
		int x = middleX + ((p->item.x + p->item.w / 2) * 2 - left - right) * scale / 512, y = middleY + ((p->item.y + p->item.h / 2) * 2 - top - bottom) * scale / 512;
		p->item.x = (int16_t)(x - ROWS_ART_BOX / 2);
		p->item.y = (int16_t)(y - ROWS_ART_BOX / 2);
		p->item.w = p->item.h = ROWS_ART_BOX;
		p->shrunk = (uint16_t)scale;
	}
}

static void rows_layout(Screen* s, const ScreenHost* host) {
	if (!listParts) listParts = malloc(sizeof(ListPart) * LIST_PARTS);
	if (!listParts) return;
	const RowPage* k = row_page(s->id);
	ScreenFit* fit = &s->fit;
	if (rowReachScreen != s->id) rowReachCount = 0, rowReachScreen = s->id;
	rowPage = k;
	listWide = LIST_WIDE;
	listTable = NULL;
	listPartCount = listGroupCount = listFigure = 0;
	memset(rowTotals, 0, sizeof(rowTotals));
	fit->kind = FIT_LIST;
	fit->artCount = 0;
	fit->title[0] = 0;
	fit->foot = k->accept >= 0 ? ROWS_FOOT_H : 0;
	const ScreenItem *asks = NULL, *accept = NULL;
	for (int i = 0; i < s->itemCount; i++) {
		const ScreenItem* at = &s->items[i];
		const IfaceComponent* c = at->c;
		int part = c->id & 0xFFFF;
		if (part == k->accept) accept = at;
		if (k->totals >= 0 && part >= k->totals && part < k->totals + ROWS_TOTALS * 2) rowTotals[part - k->totals] = at->c;
		else if (c->type == COMP_TEXT && c->parent == -1 && at->y < 70 && c->text && c->text[0]) { // the title, and what to do under it
			if (at->y < 45) plain_text(c->text, fit->title, sizeof(fit->title));
			else asks = at;
		}
	}
	int y = LIST_GAP;
	if (asks) {
		int g = list_new_group();
		listGroups[g].used = 1;
		rows_words(asks, g, LIST_LEFT + 3, y, LIST_W - 6, 16, 0);
		y += 18;
	}
	int first = listGroupCount;
	for (int i = 0; i < s->itemCount; i++) { // the cards, which the original has in order
		const ScreenItem* at = &s->items[i];
		if (at->c->type != COMP_RECT || at->c->buttonType != BUTTON_OK || at->c->parent == -1) continue;
		int index = list_new_group();
		if (index < 0) break;
		ListGroup* g = &listGroups[index];
		g->used = g->acts = g->inScroller = 1;
		g->hitLeft = at->x;
		g->hitTop = at->y;
		g->hitBottom = (int16_t)(at->y + at->h);
		g->x = LIST_LEFT;
		g->y = (int16_t)y;
		g->w = LIST_W;
		g->h = k->tall;
		g->chosen = at->c->id == rowChosen;
		rowParts[index] = at->c->id;
		y += k->tall + LIST_GAP;
		ListPart* p = rows_part(at, index);
		if (p) p->acts = 1, p->shown = 0;
	}
	int cards = listGroupCount;
	for (int i = 0; i < s->itemCount; i++) {
		const ScreenItem* at = &s->items[i];
		const IfaceComponent* c = at->c;
		if (c->parent == -1 || (c->type != COMP_MODEL && c->type != COMP_TEXT)) continue;
		const RowReach* r = c->type == COMP_MODEL ? row_reach(host, at) : NULL;
		int middle = r ? at->y + (r->top + r->bottom) / 2 : at->y + at->h / 2, index = -1;
		for (int g = first; g < cards && index < 0; g++) if (middle >= listGroups[g].hitTop - 2 && middle <= listGroups[g].hitBottom + 2) index = g;
		if (index < 0) continue;
		const ListGroup* g = &listGroups[index];
		int from = at->x - g->hitLeft;
		if (c->type == COMP_MODEL) rows_part(at, index);
		else if (from >= k->costAt) {
			int more = 0; // some need something done as well, which is a part of its own
			for (int n = 0; n < s->itemCount; n++) {
				const ScreenItem* o = &s->items[n];
				if (o == at || o->c->type != COMP_TEXT || o->c->parent != c->parent || o->x - g->hitLeft < k->costAt || o->y + o->h / 2 < g->hitTop || o->y + o->h / 2 > g->hitBottom) continue;
				more = o->h < at->h ? 1 : 2;
			}
			rows_words(at, index, g->x + k->costX, more == 2 ? g->y + g->h - 17 : g->y, k->costW, more == 2 ? 15 : more ? g->h - 14 : g->h, k->accept >= 0 ? 1 : 2);
		} else if (from >= k->noteAt) rows_words(at, index, g->x + ROWS_NAME_X, g->y + g->h / 2, k->costX - ROWS_NAME_X - 2, g->h / 2 - 5, 0);
		else rows_words(at, index, g->x + ROWS_NAME_X, k->noteAt < 1000 ? g->y + 6 : g->y, k->costX - ROWS_NAME_X - 2, k->noteAt < 1000 ? g->h / 2 - 5 : g->h, 0);
	}
	for (int g = first; g < cards; g++) rows_art(host, g, k);
	if (accept) {
		int index = list_new_group();
		if (index >= 0) {
			ListGroup* g = &listGroups[index];
			g->used = g->acts = g->foot = 1;
			g->x = LIST_LEFT + LIST_W - ROWS_ACCEPT_W + 4;
			g->y = FIT_H - ROWS_FOOT_H + 4;
			g->w = ROWS_ACCEPT_W;
			g->h = ROWS_FOOT_H - 6;
			rowParts[index] = -1;
			rows_words(accept, index, g->x + 4, g->y, g->w - 8, g->h, 1);
			listParts[listPartCount - 1].acts = 1;
		}
	}
	for (int g = 0; g < listGroupCount; g++) listNames[g][0] = 0;
	fit->tall = (int16_t)y;
	int most = y - (FIT_H - fit->foot);
	fit->most = (int16_t)(most < 0 ? 0 : most);
	if (fit->scroll > fit->most) fit->scroll = fit->most;
	if (fit->scroll < 0) fit->scroll = 0;
	list_keep(s, host);
}

// What there is to spend, beside the button that spends it.
static void rows_foot(const Target* t, const ScreenHost* host) {
	static char made[MAX_TEXT];
	const GameFont* f = host->font(495);
	if (!rowPage || rowPage->totals < 0 || !f) return;
	int wide = (LIST_W - ROWS_ACCEPT_W) / 2;
	for (int i = 0; i < ROWS_TOTALS; i++) {
		const IfaceComponent *name = rowTotals[i], *amount = rowTotals[ROWS_TOTALS + i];
		if (!name || !amount) continue;
		char says[24], has[16];
		plain_text(name->text ? name->text : "", says, sizeof(says));
		says[strcspn(says, " ")] = 0; // the rest is the same for all of them
		plain_text(words_of(host, amount, passes(amount, host), made), has, sizeof(has));
		int x = LIST_LEFT + 3 + i / 2 * wide, y = FIT_H - ROWS_FOOT_H + 4 + i % 2 * 16;
		Pen pen = {0xFF981F, 0xFF981F, 0, 0, -1, -1}, white = {0xFFFFFF, 0xFFFFFF, 0, 0, -1, -1};
		letters(t, f, says, says + strlen(says), x, y, &pen, 256);
		letters(t, f, has, has + strlen(has), x + wide - 12 - font_width(f, has), y, &white, 256);
	}
}

// What pressing a card does, for the menu and the line above the panel. NULL if it is not one.
static const char* rows_says(const Screen* s, const ScreenHost* host, const IfaceComponent* c, const char** does) {
	static char made[MAX_TEXT], name[48];
	if (!rowPage || s->id != rowPage->id || s->fit.kind != FIT_LIST) return NULL;
	if ((c->id & 0xFFFF) == rowPage->accept) {
		*does = "Accept";
		return "";
	}
	for (int i = 0; i < listPartCount; i++) {
		const ListPart* p = &listParts[i];
		if (!p->words || p->group < 0 || !listGroups[p->group].inScroller || rowParts[p->group] != c->id || p->item.x != LIST_LEFT + ROWS_NAME_X) continue;
		plain_text(words_of(host, p->item.c, 0, made), name, sizeof(name));
		name[strcspn(name, ":")] = 0;
		*does = rowPage->does;
		return name;
	}
	return NULL;
}

// Remembers which card was pressed where it only counts once accepted. Returns 1 if it looks different now.
static int rows_pressed(int component) {
	const RowPage* k = row_page((int)((uint32_t)component >> 16));
	if (!k || k->accept < 0 || (component & 0xFFFF) == k->accept || component == rowChosen) return 0;
	rowChosen = component;
	return 1;
}
