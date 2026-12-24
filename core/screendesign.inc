// Choosing a look, which is the first thing a new player sees: the parts of the body on the left, the person in the
// middle, colours on the right and the buttons below. The original's window is far too wide for the panel.

#define LOOK_TAB_Y 2
#define LOOK_TAB_W 60
#define LOOK_TAB_H 32
#define LOOK_ROW_Y 37
#define LOOK_ROW_H 29
#define LOOK_ARROW_W 34
#define LOOK_LEFT_W 126
#define LOOK_COLOUR_X 193
#define LOOK_COLOUR_W 25
#define LOOK_COLOUR_Y 32
#define LOOK_FOOT_Y 185
#define LOOK_FOOT_H 31

enum { LOOK_PICTURE = 1, LOOK_CARD, LOOK_WORDS, LOOK_NOTE, LOOK_MODEL };

static int look_known(int id) {
	return id == 771;
}

static void look_at(ListPart* p, int style, int x, int y, int w, int h) {
	p->shown = (uint8_t)style;
	p->item.x = (int16_t)x;
	p->item.y = (int16_t)y;
	p->item.w = (int16_t)w;
	p->item.h = (int16_t)h;
}

// Places a part by its number. 0 if it is not needed.
static int look_place(ListPart* p, int part, int asking) {
	static const int16_t STYLES[] = {90, 96, 340, 344, 348, 352, 356};
	static const struct { int16_t press, words, column; } FEET[] = {{56, 57, 0}, {58, 59, 2}, {171, 172, 0}, {169, 170, 1}, {167, 168, 2}, {323, 324, 0}, {321, 322, 1}, {319, 320, 2}};
	static const struct { int16_t press, words, column, of; } KINDS[] = {{62, 63, 0, 2}, {61, 64, 1, 2}, {178, 179, 0, 3}, {176, 177, 1, 3}, {174, 175, 2, 3}};
	if (asking) {
		switch (part) {
		case 364: case 376: case 393: look_at(p, LOOK_NOTE, 20, 30, 280, 50); return 1;
		case 362: look_at(p, LOOK_CARD, 24, 110, 130, 48); return 1;
		case 363: look_at(p, LOOK_WORDS, 24, 110, 130, 48); return 1;
		case 360: look_at(p, LOOK_CARD, 166, 110, 130, 48); return 1;
		case 361: look_at(p, LOOK_WORDS, 166, 110, 130, 48); return 1;
		case 377: case 394: look_at(p, LOOK_CARD, 20, 86, 280, 36); return 1;
		case 378: case 395: look_at(p, LOOK_CARD, 20, 126, 280, 36); return 1;
		case 380: case 397: look_at(p, LOOK_WORDS, 70, 172, 200, 30); return 1;
		case 381: case 398: look_at(p, LOOK_PICTURE, 44, 178, 19, 19); return 1;
		}
		return 0;
	}
	if (part == 16 || part == 18 || part == 20) {
		look_at(p, LOOK_CARD, 2 + (part - 16) / 2 * (LOOK_TAB_W + 2), LOOK_TAB_Y, LOOK_TAB_W, LOOK_TAB_H);
		return 1;
	}
	if (part == 17 || part == 19 || part == 21) {
		look_at(p, LOOK_PICTURE, 2 + (part - 17) / 2 * (LOOK_TAB_W + 2) + (LOOK_TAB_W - 35) / 2, LOOK_TAB_Y - 1, 35, 35);
		return 1;
	}
	if (part == 49 || part == 52) {
		look_at(p, LOOK_CARD, part == 49 ? 10 : 164, 66, 146, 106);
		return 1;
	}
	if (part == 50 || part == 53) {
		look_at(p, LOOK_PICTURE, (part == 50 ? 10 : 164) + 50, 82, 46, 46);
		return 1;
	}
	if (part == 51 || part == 54) {
		look_at(p, LOOK_WORDS, part == 51 ? 10 : 164, 138, 146, 26);
		return 1;
	}
	if (part == 55) {
		look_at(p, LOOK_NOTE, 10, 40, 300, 20);
		return 1;
	}
	if (part == 79) {
		look_at(p, LOOK_MODEL, 40, LOOK_ROW_Y + LOOK_ROW_H * 2 - 24, 110, 125);
		return 1;
	}
	if (part == 339) {
		look_at(p, LOOK_MODEL, LOOK_LEFT_W + 1, -4, 65, 179);
		return 1;
	}
	for (int i = 0; i < 7; i++) {
		int from = i == 0 ? part == 90 ? 0 : part == 92 ? 1 : part == 93 ? 2 : -1 : part - STYLES[i], y = LOOK_ROW_Y + (i < 2 ? i : i - 2) * LOOK_ROW_H;
		if (from < 0 || from > 2) continue;
		if (from == 0) look_at(p, LOOK_WORDS, 2 + LOOK_ARROW_W, y, LOOK_LEFT_W - LOOK_ARROW_W * 2, LOOK_ROW_H - 1);
		else look_at(p, LOOK_CARD, from == 1 ? 2 : 2 + LOOK_LEFT_W - LOOK_ARROW_W, y, LOOK_ARROW_W, LOOK_ROW_H - 1);
		return 1;
	}
	for (size_t i = 0; i < sizeof(FEET) / sizeof(FEET[0]); i++) if (part == FEET[i].press || part == FEET[i].words) {
		look_at(p, part == FEET[i].press ? LOOK_CARD : LOOK_WORDS, 2 + FEET[i].column * 106, LOOK_FOOT_Y, 104, LOOK_FOOT_H);
		return 1;
	}
	for (size_t i = 0; i < sizeof(KINDS) / sizeof(KINDS[0]); i++) if (part == KINDS[i].press || part == KINDS[i].words) {
		int w = LOOK_COLOUR_W * 5 / KINDS[i].of;
		look_at(p, part == KINDS[i].press ? LOOK_CARD : LOOK_WORDS, LOOK_COLOUR_X + KINDS[i].column * w, 2, w, LOOK_COLOUR_Y - 4);
		return 1;
	}
	return 0;
}

static void look_layout(Screen* s, const ScreenHost* host) {
	if (!listParts) listParts = malloc(sizeof(ListPart) * LIST_PARTS);
	if (!listParts) return;
	int asking = 0, colours = 0;
	for (int i = 0; i < s->itemCount; i++) {
		int part = s->items[i].c->id & 65535;
		if (part >= 360 && part <= 398) asking = 1; // are you sure
	}
	static int16_t colourAt[64]; // the choices of colour from left to right and down
	for (int i = 0; i < s->itemCount && !asking; i++) {
		const ScreenItem* at = &s->items[i];
		if (at->c->type != COMP_SPRITE || at->w != 28 || at->h != 25 || list_acts(host, at) <= 0 || colours >= 64) continue;
		int n = colours++;
		while (n > 0) {
			const ScreenItem* o = &s->items[colourAt[n - 1]];
			if (o->y < at->y || (o->y == at->y && o->x < at->x)) break;
			colourAt[n] = colourAt[n - 1];
			n--;
		}
		colourAt[n] = (int16_t)i;
	}
	listPartCount = 0;
	s->fit.kind = FIT_DIALS;
	s->fit.title[0] = 0;
	for (int i = 0; i < s->itemCount && listPartCount < LIST_PARTS; i++) {
		const ScreenItem* at = &s->items[i];
		int part = at->c->id & 65535;
		if (part == 13) {
			static char made[MAX_TEXT];
			plain_text(words_of(host, at->c, 0, made), s->fit.title, sizeof(s->fit.title));
		}
		ListPart* p = &listParts[listPartCount];
		memset(p, 0, sizeof(*p));
		p->item = *at;
		int kept = look_place(p, part, asking);
		for (int n = 0; n < colours && !kept; n++) { // the frame of a colour, and the colour in it
			const ScreenItem* o = &s->items[colourAt[n]];
			int inside = i != colourAt[n];
			if (inside && (at->c->type != COMP_RECT || at->x < o->x || at->y < o->y || at->x + at->w > o->x + o->w || at->y + at->h > o->y + o->h)) continue;
			int x = LOOK_COLOUR_X + n % 5 * LOOK_COLOUR_W, y = LOOK_COLOUR_Y + n / 5 * LOOK_COLOUR_W;
			if (inside) look_at(p, LOOK_PICTURE, x + 5, y + 5, LOOK_COLOUR_W - 10, LOOK_COLOUR_W - 10);
			else look_at(p, LOOK_PICTURE, x, y, LOOK_COLOUR_W, LOOK_COLOUR_W);
			kept = 1;
		}
		if (!kept) continue;
		p->acts = (uint8_t)(list_acts(host, at) > 0);
		listPartCount++;
	}
	s->itemCount = 0;
	int whole[4] = {0, 0, FIT_W, FIT_H}, nowhere[4] = {0, 0, 0, 0};
	for (int i = 0; i < listPartCount; i++) {
		const ScreenItem* at = &listParts[i].item;
		if (listParts[i].acts || listParts[i].shown == LOOK_MODEL) add_item(s, at->c, at->x, at->y, at->w, at->h, listParts[i].acts ? whole : nowhere);
	}
	fit_bounds(s, FIT_W, FIT_H);
}

static void look_draw(Screen* s, const ScreenHost* host) {
	Target t = {s->pixels, 0, 0, FIT_W, FIT_H};
	for (int i = 0; i < listPartCount; i++) { // what can be pressed is under the rest
		const ListPart* p = &listParts[i];
		const ScreenItem* at = &p->item;
		if (p->shown != LOOK_CARD) continue;
		list_card(&t, host, at->x, at->y, at->w, at->h, &s->later);
		int active = passes(at->c, host), sprite = at->c->type == COMP_SPRITE ? active ? at->c->activeSpriteId : at->c->spriteId : -1;
		int part = at->c->id & 65535, page = strcmp(s->fit.title, "Gender") == 0 ? 16 : strcmp(s->fit.title, "Head") == 0 ? 18 : strcmp(s->fit.title, "Body") == 0 ? 20 : -1;
		if (part == page || sprite == 952) { // the one that is chosen
			frame(&t, at->x + 1, at->y + 1, at->w - 2, at->h - 2, 0xFF981F, 256);
			frame(&t, at->x + 2, at->y + 2, at->w - 4, at->h - 4, 0xFF981F, 128);
		}
		if (sprite == 1450 || sprite == 1452) {
			const Sprite* art = host->sprite(sprite, &s->later);
			if (!art || art->width <= 0) continue;
			Picture made = sprite_picture(art, at->c);
			picture(&t, &made, at->x + (at->w - 26) / 2, at->y + (at->h - 26) / 2, 26, 26, 256);
		}
	}
	for (int i = 0; i < listPartCount; i++) {
		const ListPart* p = &listParts[i];
		ScreenItem at = p->item;
		if (p->shown == LOOK_PICTURE || p->shown == LOOK_MODEL) {
			int zoom = at.c->modelZoom;
			if (p->shown == LOOK_MODEL) at.c->modelZoom = zoom * 6 / 5; // further away, to stay above the buttons
			draw_item(s, host, &at, &t, passes(at.c, host));
			at.c->modelZoom = zoom;
			continue;
		}
		if (at.c->type != COMP_TEXT) continue;
		static char made[MAX_TEXT];
		static const char* starts[MAX_LINES];
		static const char* ends[MAX_LINES];
		char text[200];
		plain_text(words_of(host, at.c, passes(at.c, host), made), text, sizeof(text));
		int small = p->shown == LOOK_WORDS && at.w < 70;
		const GameFont* f = host->font(small ? 494 : p->shown == LOOK_NOTE ? 495 : 496);
		if (!f || !text[0]) continue;
		int count = split(f, text, at.w - 4, starts, ends), high = f->lineHeight, y = at.y + (at.h - count * high) / 2 - 1;
		Pen pen = {0xFF981F, 0xFF981F, 0, 0, -1, -1};
		for (int n = 0; n < count; n++, y += high) letters(&t, f, starts[n], ends[n], at.x + (at.w - text_width(f, starts[n], ends[n])) / 2, y, &pen, 256);
	}
}
