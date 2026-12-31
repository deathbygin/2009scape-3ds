// Books, letters and scrolls made to fit a small panel. The art is shrunk and the words are not: a book shows one of
// its two pages at a time, and everything else has its lines wrapped again. The rest of screen.c draws and answers as
// always, since all this does is move the parts of the screen once they have been laid out.

#define FIT_ART_AWAY 0 // where the clip of the art ends, so that it is only drawn on purpose
#define FIT_LINE_GAP 2

typedef struct {
	int id;
	int8_t art[3];        // the parts that are its art, or -1
	int16_t x, y, w, h;   // what of the canvas that art covers
	int16_t left, top, right, bottom; // where on the panel the words go
	int8_t joins;         // 1 if lines that fill the width carry on in the next, 2 to read down the left half first
	int8_t picture;       // the part that shows an item, or -1
} FitScroll;

static const FitScroll FIT_SCROLLS[] = {
	{63, {0, 3, 4}, 13, 38, 483, 282, 66, 40, 254, 184, 0, -1},
	{101, {0, 2, -1}, 18, 38, 480, 283, 44, 32, 256, 184, 0, -1},
	{249, {3, -1, -1}, 51, 34, 384, 283, 40, 22, 286, 196, 0, -1},
	{250, {0, -1, -1}, 48, 3, 416, 310, 40, 22, 286, 196, 0, -1},
	{440, {1, 2, -1}, 60, 8, 392, 302, 72, 30, 252, 190, 0, -1},
	{441, {1, 2, -1}, 60, 8, 392, 302, 72, 30, 252, 190, 0, -1},
	{444, {1, 2, -1}, 60, 8, 392, 302, 72, 30, 252, 190, 0, -1},
	{525, {1, 4, -1}, 0, 0, 512, 334, 60, 40, 262, 170, 0, -1},
	{526, {1, -1, -1}, 0, 0, 512, 334, 60, 40, 262, 170, 0, -1},
	{529, {1, 4, -1}, 0, 0, 512, 334, 60, 40, 262, 170, 0, -1},
	{530, {0, -1, -1}, 0, 0, 512, 334, 20, 34, 300, 206, 2, -1},
	{794, {0, -1, -1}, 0, 0, 512, 329, 40, 4, 282, 214, 0, -1},
	{220, {0, -1, -1}, 17, 1, 494, 336, 26, 26, 294, 196, 1, -1},
	{222, {0, -1, -1}, 8, 4, 487, 324, 26, 26, 294, 196, 0, -1},
	{277, {2, 8, -1}, 4, 9, 507, 325, 84, 31, 290, 198, 0, 5},
	{384, {-1, -1, -1}, 0, 0, 512, 334, 8, 4, 312, 214, 1, -1},
	{463, {0, 3, -1}, 37, 47, 445, 285, 44, 26, 238, 190, 0, -1},
};

typedef struct {
	const char* text;
	int y, x, font, align;
	uint32_t colour;
	int shadow, gap;
} FitWords;

static char fitText[6144];
static FitWords fitWords[40];
static int fitWordCount;

static int fit_is_book(int id) {
	return id == 26 || id == 27 || id == 49 || id == 183;
}

static const FitScroll* fit_scroll(int id) {
	for (size_t i = 0; i < sizeof(FIT_SCROLLS) / sizeof(FIT_SCROLLS[0]); i++) if (FIT_SCROLLS[i].id == id) return &FIT_SCROLLS[i];
	return NULL;
}

static int list_acts(const ScreenHost* host, const ScreenItem* at);
static void fit_shrink(Screen* s);

static void fit_clip(ScreenItem* at, int right, int bottom) {
	at->left = at->top = 0;
	at->right = (int16_t)right;
	at->bottom = (int16_t)bottom;
}

static void fit_bounds(Screen* s, int w, int h) {
	s->left = s->top = 0;
	s->right = w;
	s->bottom = h;
}

static void fit_turn(Screen* s, const ScreenHost* host, int which, int x, int y) {
	ScreenEntry found[4];
	int count = screen_entries(s, host, x, y, found, 4);
	s->fit.canTurn[which] = 0;
	for (int i = 0; i < count && !s->fit.canTurn[which]; i++) {
		if (strncmp(found[i].label, "Close", 5) == 0) continue;
		s->fit.turn[which] = found[i];
		s->fit.canTurn[which] = 1;
	}
}

static void fit_book(Screen* s, const ScreenHost* host) {
	ScreenFit* fit = &s->fit;
	fit->kind = FIT_BOOK;
	fit->title[0] = fit->number[0][0] = fit->number[1][0] = 0;
	fit->rightHas = 0;
	int goblins = s->id == 183; // a history of theirs, laid out by itself
	fit_turn(s, host, 0, goblins ? 137 : 60, 303);
	fit_turn(s, host, 1, goblins ? 382 : 452, 304);
	fit_turn(s, host, 2, 459, 17);
	int first = s->id == 49 ? 80 : goblins ? 38 : 54, step = s->id == 49 ? 16 : 14, down = s->id == 49 ? 14 : -1;
	uint32_t mark = 2166136261u;
	for (int i = 0; i < s->itemCount; i++) {
		const ScreenItem* at = &s->items[i];
		if (at->c->type != COMP_TEXT || !at->c->text || !at->c->text[0]) continue;
		for (const char* p = at->c->text; *p; p++) mark = (mark ^ (uint8_t)*p) * 16777619u;
		int side = at->x + at->w / 2 >= CANVAS_W / 2;
		if (at->y >= 290) plain_text(at->c->text, fit->number[side], sizeof(fit->number[side]));
		else if (at->y >= 36) fit->rightHas |= (uint8_t)side;
		else if (at->x < 400) plain_text(at->c->text, fit->title, sizeof(fit->title));
	}
	for (int i = 0; i < s->itemCount; i++) if (s->items[i].c->type == COMP_MODEL && s->items[i].x >= 282 && s->items[i].w < 100) fit->rightHas = 1;
	if (fit->pending && mark != fit->mark) {
		fit->page = fit->pending - 1;
		fit->pending = 0;
	}
	if (!fit->pending) fit->mark = mark;
	if (!fit->rightHas) fit->page = 0;
	int from = fit->page ? 258 : 13, kept = 0;
	fit->x = (int16_t)from;
	fit->y = 48;
	fit->w = FIT_BOOK_W;
	fit->h = 286;
	fit->artCount = 0;
	for (int i = 0; i < s->itemCount; i++) {
		ScreenItem at = s->items[i];
		int type = at.c->type;
		if (type == COMP_MODEL && at.w > 300) { // the book itself, which is always its first part
			if (fit->artCount < 3) fit->art[fit->artCount++] = at;
			fit_clip(&at, FIT_ART_AWAY, FIT_ART_AWAY);
			s->items[kept++] = at;
			continue;
		}
		if (type == COMP_SPRITE || at.y < 36 || at.y >= 285 || (at.x + at.w / 2 >= CANVAS_W / 2) != fit->page) continue;
		at.x = (int16_t)(at.x - from);
		at.y = (int16_t)(down + (at.y - first) * step / 16);
		fit_clip(&at, FIT_BOOK_W, FIT_H);
		s->items[kept++] = at;
	}
	s->itemCount = kept;
	fit_bounds(s, FIT_BOOK_W, FIT_H);
}

// How tall the words come out in a font, drawing them if there is a target.
static int fit_flow(const Target* t, const ScreenHost* host, const FitScroll* k, int small, int top) {
	static const char* starts[MAX_LINES];
	static const char* ends[MAX_LINES];
	int y = top, room = k->right - k->left;
	for (int i = 0; i < fitWordCount; i++) {
		const FitWords* w = &fitWords[i];
		const GameFont* f = host->font(small && w->font == 495 ? 494 : w->font);
		if (!f) continue;
		int pitch = f->lineHeight + FIT_LINE_GAP;
		if (pitch > 15) pitch = 15;
		if (pitch < 12) pitch = 12;
		if (i) y += w->gap;
		int count = split(f, w->text, room, starts, ends);
		Pen pen = {w->colour, w->colour, w->shadow, w->shadow, -1, -1};
		for (int n = 0; n < count; n++, y += pitch) {
			if (!t) continue;
			int x = k->left;
			if (w->align == 1) x += (room - text_width(f, starts[n], ends[n])) / 2;
			else if (w->align == 2) x += room - text_width(f, starts[n], ends[n]);
			letters(t, f, starts[n], ends[n], x, y + pitch - FIT_LINE_GAP - f->lineHeight, &pen, 256);
		}
	}
	return y - top;
}

static void fit_paper(Screen* s, const ScreenHost* host, const FitScroll* k) {
	static char made[MAX_TEXT];
	ScreenFit* fit = &s->fit;
	fit->kind = FIT_PAPER;
	fit->title[0] = 0;
	fit->x = k->x;
	fit->y = k->y;
	fit->w = k->w;
	fit->h = k->h;
	fit->artCount = 0;
	fit->canTurn[0] = fit->canTurn[1] = fit->canTurn[2] = 0;
	const ScreenItem* found[40];
	int count = 0, kept = 0;
	for (int i = 0; i < s->itemCount; i++) {
		const ScreenItem* at = &s->items[i];
		if (at->c->type != COMP_TEXT || count >= 40) continue;
		int n = count++; // from the top down, and across for what is on one line
		while (n > 0 && (k->joins == 2 ? at->x < found[n - 1]->x : at->y < found[n - 1]->y - 4 || (at->y <= found[n - 1]->y + 4 && at->x < found[n - 1]->x))) {
			found[n] = found[n - 1];
			n--;
		}
		found[n] = at;
	}
	size_t used = 0;
	int widest = 0, lastY = 0, lastX = 0, blank = 0;
	fitWordCount = 0;
	for (int i = 0; i < count; i++) {
		const IfaceComponent* c = found[i]->c;
		const char* text = words_of(host, c, 0, made);
		const char* p = text;
		while (*p == ' ') p++;
		if (!*p) {
			blank = fitWordCount > 0;
			continue;
		}
		const GameFont* f = host->font(c->font);
		int width = f ? text_width(f, text, text + strlen(text)) : 0;
		FitWords* w = fitWordCount ? &fitWords[fitWordCount - 1] : NULL;
		int beside = w && found[i]->y <= lastY + 4 && found[i]->x > lastX;
		int carries = w && k->joins && !blank && k->joins == 1 && w->colour == (uint32_t)c->colour && widest * 4 >= found[i]->w * 3;
		size_t length = strlen(text);
		if (used + length + 2 > sizeof(fitText)) break;
		if (beside || carries) {
			fitText[used - 1] = ' ';
			memcpy(fitText + used, text, length + 1);
			used += length + 1;
		} else {
			if (fitWordCount >= (int)(sizeof(fitWords) / sizeof(fitWords[0]))) break;
			int far = w ? found[i]->y - lastY > 24 : 0;
			fitWords[fitWordCount++] = (FitWords){fitText + used, found[i]->y, found[i]->x, c->font, c->halign, (uint32_t)c->colour, c->shadowed ? 0 : -1, blank || far ? 6 : 0};
			memcpy(fitText + used, text, length + 1);
			used += length + 1;
		}
		widest = width;
		lastY = found[i]->y;
		lastX = found[i]->x;
		blank = 0;
	}
	for (int i = 0; i < s->itemCount; i++) {
		ScreenItem at = s->items[i];
		int part = at.c->id & 0xFFFF;
		if (part == k->art[0] || part == k->art[1] || part == k->art[2]) {
			if (fit->artCount < 3) fit->art[fit->artCount++] = at;
			fit_clip(&at, FIT_ART_AWAY, FIT_ART_AWAY);
		} else if (part == k->picture) {
			at.x = 26;
			at.y = 84;
			fit_clip(&at, FIT_W, FIT_H);
		} else if (list_acts(host, &at) > 0 && at.y > 250) { // the arrows of a book with a page in it
			at.x = at.x < CANVAS_W / 2 ? 2 : FIT_W - 42;
			at.y = FIT_H - 42;
			at.w = at.h = 40;
			fit_clip(&at, FIT_W, FIT_H);
		} else {
			continue;
		}
		s->items[kept++] = at;
	}
	s->itemCount = kept;
	int room = k->bottom - k->top;
	fit->small = (uint8_t)(fit_flow(NULL, host, k, 0, 0) > room);
	fit->tall = (int16_t)fit_flow(NULL, host, k, fit->small, 0);
	int most = fit->tall > room ? fit->tall - room : 0;
	if (fit->scroll > most) fit->scroll = (int16_t)most;
	if (fit->scroll < 0) fit->scroll = 0;
	fit->most = (int16_t)most;
	fit_bounds(s, FIT_W, FIT_H);
}

#include "screenlist.inc"
#include "screenrows.inc"
#include "screenmap.inc"
#include "screendesign.inc"

static void fit_layout(Screen* s, const ScreenHost* host) {
	const FitScroll* k = fit_scroll(s->id);
	s->fit.kind = FIT_NONE;
	if (s->cover) return;
	if (fit_is_book(s->id)) fit_book(s, host);
	else if (k) fit_paper(s, host, k);
	else if (row_page(s->id)) rows_layout(s, host);
	else if (list_known(s->id)) list_layout(s, host);
	else if (map_known(s->id)) map_layout(s, host);
	else if (s->id == 13) pin_layout(s, host);
	else if (look_known(s->id)) look_layout(s, host);
	else if (dials_known(s->id)) dials_layout(s, host);
}

// The art goes on the canvas at its own size and is then shrunk where it is. No pixel is needed after it is replaced,
// since each comes from the same place or from further right or down.
static void fit_art(Screen* s, const ScreenHost* host) {
	ScreenFit* fit = &s->fit;
	Target all = {s->pixels, 0, 0, CANVAS_W, CANVAS_H};
	if (fit->artCount == 0) return;
	for (int i = 0; i < fit->artCount; i++) draw_item(s, host, &fit->art[i], &all, 0);
	fit_shrink(s);
}

static void fit_shrink(Screen* s) {
	const ScreenFit* fit = &s->fit;
	int w = s->right, h = s->bottom;
	for (int y = 0; y < h; y++) {
		int fromY = fit->y + y * fit->h / h;
		uint16_t* out = s->pixels + y * CANVAS_W;
		for (int x = 0; x < w; x++) {
			int fromX = fit->x + x * fit->w / w;
			if (fromX > CANVAS_W - 2 || fromY > CANVAS_H - 2) {
				out[x] = 0;
				continue;
			}
			const uint16_t* p = s->pixels + fromY * CANVAS_W + fromX;
			unsigned a = p[0], b = p[1], c = p[CANVAS_W], d = p[CANVAS_W + 1];
			unsigned red = ((a >> 11) + (b >> 11) + (c >> 11) + (d >> 11)) >> 2;
			unsigned green = ((a >> 5 & 63) + (b >> 5 & 63) + (c >> 5 & 63) + (d >> 5 & 63)) >> 2;
			unsigned blue = ((a & 31) + (b & 31) + (c & 31) + (d & 31)) >> 2;
			out[x] = (uint16_t)(red << 11 | green << 5 | blue);
		}
	}
}

static void fit_words(Screen* s, const ScreenHost* host) {
	const FitScroll* k = fit_scroll(s->id);
	if (!k) return;
	int room = k->bottom - k->top, spare = room > s->fit.tall ? (room - s->fit.tall) / 2 : 0;
	Target t = {s->pixels, k->left, k->top, k->right, k->bottom};
	fit_flow(&t, host, k, s->fit.small, k->top + spare - s->fit.scroll);
}

int screen_fit_turn(Screen* s, int way, NetClient* net) {
	ScreenFit* fit = &s->fit;
	if (fit->kind != FIT_BOOK) return 0;
	if (way > 0 && !fit->page && fit->rightHas) fit->page = 1;
	else if (way < 0 && fit->page) fit->page = 0;
	else if (fit->canTurn[way > 0]) {
		if (fit->pending) return 0; // still on its way
		fit->pending = way > 0 ? 1 : 2;
		screen_press(&fit->turn[way > 0], net);
	} else return 0;
	return 1;
}

int screen_fit_can(const Screen* s, int way) {
	const ScreenFit* fit = &s->fit;
	if (fit->kind != FIT_BOOK) return 0;
	return way > 0 ? (!fit->page && fit->rightHas) || fit->canTurn[1] : fit->page || fit->canTurn[0];
}

int screen_fit_scroll(Screen* s, int down) {
	int before = s->fit.scroll, now = before + down;
	if (s->fit.kind != FIT_PAPER && s->fit.kind != FIT_LIST) return 0;
	s->fit.scroll = (int16_t)(now < 0 ? 0 : now > s->fit.most ? s->fit.most : now);
	return s->fit.scroll != before;
}
