// Pictures made to fit a small panel: maps, signs and the like fill it, with their words at full size and what can be
// pressed made larger wherever there is room. Combination locks get buttons of their own.

#define MAP_REACH 34 // how large something to press is made

static const int16_t MAP_SCREENS[] = {25, 29, 30, 50, 52, 53, 62, 95, 99, 135, 138, 142, 224, 270, 272, 365, 386, 527, 531, 547, 575, 659, 729, 780, 782,
	106, 108, 110, 144, 155, 266, 299, 321, 325, 364, 379, 385, 399, 409, 412, 461, 480, 505, 533, 534, 543, 544, 545, 546, 552, 646, 691, 692, 693, 734, 738, 758};

// Those that are explained in a sentence, which goes under a smaller picture with the button to go on.
static const struct {
	int16_t id;
	uint8_t words, next, boxed; // the parts, and whether the words had a box of their own over the picture
} MAP_CAPTIONS[] = {{106, 124, 145, 1}, {108, 94, 97, 1}, {110, 89, 92, 1}, {646, 11, 13, 0}, {409, 6, 255, 0}, {412, 16, 255, 0}};

#define MAP_CAPTION_H 54
#define MAP_NEXT_W 72

static int mapW = FIT_W, mapH = FIT_H, mapX;
static ScreenItem mapWords, mapNext;

static int map_caption(int id) {
	for (size_t i = 0; i < sizeof(MAP_CAPTIONS) / sizeof(MAP_CAPTIONS[0]); i++) if (MAP_CAPTIONS[i].id == id) return (int)i;
	return -1;
}

static int map_known(int id) {
	for (size_t i = 0; i < sizeof(MAP_SCREENS) / sizeof(MAP_SCREENS[0]); i++) if (MAP_SCREENS[i] == id) return 1;
	return 0;
}

static int map_overlaps(const ScreenItem* a, const ScreenItem* b) {
	return a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h;
}

static void map_layout(Screen* s, const ScreenHost* host) {
	if (!listParts) listParts = malloc(sizeof(ListPart) * LIST_PARTS);
	if (!listParts) return;
	ScreenFit* fit = &s->fit;
	fit->kind = FIT_MAP;
	fit->title[0] = 0;
	int caption = map_caption(s->id);
	mapWords.c = mapNext.c = NULL;
	mapH = caption < 0 ? FIT_H : FIT_H - MAP_CAPTION_H;
	mapW = caption < 0 ? FIT_W : FIT_W * mapH / FIT_H;
	mapX = (FIT_W - mapW) / 2;
	fit->x = (int16_t)(s->left < 0 ? 0 : s->left);
	fit->y = (int16_t)(s->top < 0 ? 0 : s->top);
	fit->w = (int16_t)(s->right - fit->x);
	fit->h = (int16_t)(s->bottom - fit->y);
	listPartCount = 0;
	for (int i = 0; i < s->itemCount && listPartCount < LIST_PARTS; i++) {
		int acts = list_acts(host, &s->items[i]), part = s->items[i].c->id & 65535;
		if (caption >= 0) {
			int words = MAP_CAPTIONS[caption].words;
			if (part == words) mapWords = s->items[i];
			else if (part == MAP_CAPTIONS[caption].next) mapNext = s->items[i];
			if (part == words || part == MAP_CAPTIONS[caption].next || (MAP_CAPTIONS[caption].boxed && part >= words - 10 && part <= words + 3)) continue;
		}
		if (acts < 0 || (s->items[i].c->type == COMP_SPRITE && s->items[i].c->spriteId >= 535 && s->items[i].c->spriteId <= 541)) continue;
		ListPart* p = &listParts[listPartCount++];
		memset(p, 0, sizeof(*p));
		p->item = s->items[i];
		p->words = p->item.c->type == COMP_TEXT;
		p->acts = (uint8_t)(acts && (p->item.w < 330 || p->item.h < 200));
	}
	if (s->id == 364) { // this scroll is to one side, so it goes in the middle
		fit->x = 23, fit->y = 13;
		fit->w = 460, fit->h = 313;
	}
	int kept = 0;
	s->itemCount = 0;
	int clip[4] = {0, 0, 0, 0};
	for (int i = 0; i < listPartCount; i++) if (listParts[i].item.c->type == COMP_MODEL) { // so that they are built
		const ScreenItem* at = &listParts[i].item;
		add_item(s, at->c, at->x, at->y, at->w, at->h, clip);
	}
	kept = s->itemCount;
	int whole[4] = {0, 0, FIT_W, FIT_H};
	for (int i = 0; i < listPartCount; i++) {
		const ScreenItem* at = &listParts[i].item;
		if (!listParts[i].acts) continue;
		add_item(s, at->c, mapX + (at->x - fit->x) * mapW / fit->w, (at->y - fit->y) * mapH / fit->h, at->w * mapW / fit->w, at->h * mapH / fit->h, whole);
	}
	if (mapNext.c) add_item(s, mapNext.c, FIT_W - MAP_NEXT_W - 4, mapH + 8, MAP_NEXT_W, MAP_CAPTION_H - 14, whole);
	for (int step = 0; step < MAP_REACH / 2; step++) { // a little at a time, and none over another
		for (int i = kept; i < s->itemCount; i++) {
			ScreenItem more = s->items[i];
			if (more.w >= MAP_REACH && more.h >= MAP_REACH) continue;
			if (more.w < MAP_REACH) more.x--, more.w += 2;
			if (more.h < MAP_REACH) more.y--, more.h += 2;
			int free = 1;
			for (int k = kept; k < s->itemCount && free; k++) if (k != i && !map_overlaps(&s->items[i], &s->items[k]) && map_overlaps(&more, &s->items[k])) free = 0;
			if (free) s->items[i] = more;
		}
	}
	fit_bounds(s, FIT_W, FIT_H);
}

static void map_captioned(Screen* s, const ScreenHost* host) {
	Target all = {s->pixels, 0, 0, FIT_W, FIT_H};
	uint16_t row[FIT_W];
	for (int y = 0; y < mapH; y++) {
		const uint16_t* from = s->pixels + y * FIT_H / mapH * CANVAS_W;
		memcpy(row, from, sizeof(row));
		uint16_t* to = s->pixels + y * CANVAS_W;
		for (int x = 0; x < mapW; x++) to[mapX + x] = row[x * FIT_W / mapW];
	}
	fill(&all, 0, 0, mapX, mapH, BACKGROUND, 256);
	fill(&all, mapX + mapW, 0, FIT_W - mapX - mapW, mapH, BACKGROUND, 256);
	fill(&all, 0, mapH, FIT_W, FIT_H - mapH, BACKGROUND, 256);
	static char made[MAX_TEXT], flat[MAX_TEXT];
	static const char* starts[MAX_LINES];
	static const char* ends[MAX_LINES];
	const GameFont* f = host->font(494);
	if (!f) return;
	if (mapWords.c) {
		const char* text = words_of(host, mapWords.c, passes(mapWords.c, host), made);
		int out = 0;
		for (int i = 0; text[i] && out < MAX_TEXT - 1;) { // the lines were broken for another shape
			if (strncmp(text + i, "<br>", 4) == 0) {
				i += 4;
				if (out > 0 && flat[out - 1] != ' ') flat[out++] = ' ';
			} else flat[out++] = text[i++];
		}
		flat[out] = 0;
		int w = FIT_W - 12 - (mapNext.c ? MAP_NEXT_W + 6 : 0), count = split(f, flat, w, starts, ends), y = mapH + (MAP_CAPTION_H - count * 11) / 2;
		Pen pen = {0xFFFFFF, 0xFFFFFF, 0, 0, -1, -1};
		for (int n = 0; n < count; n++, y += 11) letters(&all, f, starts[n], ends[n], 6, y + 11 - f->lineHeight, &pen, 256);
	}
	if (mapNext.c) {
		int x = FIT_W - MAP_NEXT_W - 4, y = mapH + 8, h = MAP_CAPTION_H - 14;
		list_card(&all, host, x, y, MAP_NEXT_W, h, &s->later);
		Pen pen = {0xFF981F, 0xFF981F, 0, 0, -1, -1};
		letters(&all, f, "Continue", "Continue" + 8, x + (MAP_NEXT_W - font_width(f, "Continue")) / 2, y + (h - f->lineHeight) / 2, &pen, 256);
	}
}

static void map_draw(Screen* s, const ScreenHost* host) {
	Target all = {s->pixels, 0, 0, CANVAS_W, CANVAS_H};
	for (int i = 0; i < listPartCount; i++) {
		const ListPart* p = &listParts[i];
		ScreenItem at = p->item;
		Target t = {s->pixels, at.left, at.top, at.right, at.bottom};
		if (!p->words) draw_item(s, host, &at, &t, passes(at.c, host));
	}
	fit_shrink(s);
	if (map_caption(s->id) >= 0) map_captioned(s, host);
	all.right = FIT_W;
	all.bottom = FIT_H;
	const GameFont* f = host->font(494);
	for (int i = 0; i < listPartCount && f; i++) {
		const ListPart* p = &listParts[i];
		IfaceComponent* c = p->item.c;
		if (!p->words) continue;
		static char made[MAX_TEXT];
		static const char* starts[MAX_LINES];
		static const char* ends[MAX_LINES];
		int active = passes(c, host);
		const char* text = words_of(host, c, active, made);
		int w = p->item.w * mapW / s->fit.w, h = p->item.h * mapH / s->fit.h, x = mapX + (p->item.x - s->fit.x) * mapW / s->fit.w, y = (p->item.y - s->fit.y) * mapH / s->fit.h;
		int count = split(f, text, p->item.h > 30 ? w : -1, starts, ends);
		uint32_t colour = (uint32_t)(active ? c->activeColour : c->colour);
		int bright = (int)(colour >> 16 & 255) + (int)(colour >> 8 & 255) > 200;
		y += c->valign == 0 ? 0 : (h - count * 11) / 2;
		for (int n = 0; n < count; n++, y += 11) {
			int wide = text_width(f, starts[n], ends[n]), at = c->halign == 0 ? x : c->halign == 2 ? x + w - wide : x + (w - wide) / 2;
			if (at + wide > FIT_W - 2) at = FIT_W - 2 - wide;
			if (at < 2) at = 2;
			Pen pen = {colour, colour, bright ? 0 : -1, bright ? 0 : -1, -1, -1};
			letters(&all, f, starts[n], ends[n], at, y + 11 - f->lineHeight, &pen, 256);
		}
	}
}

// ---- the bank PIN ----

#define PIN_KEY_W 60
#define PIN_KEY_H 52

static int pin_place(int part, ScreenItem* at) {
	int x, y, w = PIN_KEY_W, h = PIN_KEY_H;
	if ((part >= 1 && part <= 10) || (part >= 11 && part <= 20)) {
		int key = (part - 1) % 10;
		x = 4 + key % 5 * (PIN_KEY_W + 3);
		y = 56 + key / 5 * (PIN_KEY_H + 4);
	} else if (part >= 21 && part <= 24) x = 104 + (part - 21) * 28, y = 28, w = 28, h = 24;
	else if (part == 32) x = 4, y = 4, w = 312, h = 22;
	else if (part == 29) x = 4, y = 174, w = 204, h = 38;
	else if (part == 30) x = 212, y = 174, w = 104, h = 38;
	else return 0;
	at->x = (int16_t)x;
	at->y = (int16_t)y;
	at->w = (int16_t)w;
	at->h = (int16_t)h;
	return 1;
}

static void pin_layout(Screen* s, const ScreenHost* host) {
	if (!listParts) listParts = malloc(sizeof(ListPart) * LIST_PARTS);
	if (!listParts) return;
	listPartCount = 0;
	for (int i = 0; i < s->itemCount && listPartCount < LIST_PARTS; i++) {
		ListPart* p = &listParts[listPartCount];
		memset(p, 0, sizeof(*p));
		p->item = s->items[i];
		if (!pin_place(p->item.c->id & 65535, &p->item)) continue;
		p->acts = (uint8_t)(list_acts(host, &s->items[i]) > 0);
		p->words = p->item.c->type == COMP_TEXT;
		listPartCount++;
	}
	s->fit.kind = FIT_DIALS;
	snprintf(s->fit.title, sizeof(s->fit.title), "Enter your PIN");
	s->itemCount = 0;
	int whole[4] = {0, 0, FIT_W, FIT_H};
	for (int i = 0; i < listPartCount; i++) {
		const ScreenItem* at = &listParts[i].item;
		if (listParts[i].acts) add_item(s, at->c, at->x, at->y, at->w, at->h, whole);
	}
	fit_bounds(s, FIT_W, FIT_H);
}

static void pin_draw(Screen* s, const ScreenHost* host) {
	Target t = {s->pixels, 0, 0, FIT_W, FIT_H};
	for (int pass = 0; pass < 2; pass++) for (int i = 0; i < listPartCount; i++) {
		const ListPart* p = &listParts[i];
		const ScreenItem* at = &p->item;
		if (pass == 0) {
			if (p->acts) list_card(&t, host, at->x, at->y, at->w, at->h, &s->later);
			continue;
		}
		if (!p->words) continue;
		static char made[MAX_TEXT];
		char text[80];
		int part = at->c->id & 65535;
		plain_text(words_of(host, at->c, passes(at->c, host), made), text, sizeof(text));
		const GameFont* f = host->font(part >= 11 && part <= 20 ? 645 : 496);
		if (!f || !text[0]) continue;
		uint32_t colour = part == 32 ? 0xFFFFFF : 0xFF981F;
		Pen pen = {colour, colour, 0, 0, -1, -1};
		letters(&t, f, text, text + strlen(text), at->x + (at->w - font_width(f, text)) / 2, at->y + (at->h - f->lineHeight) / 2 - 1, &pen, 256);
	}
}

// ---- combination locks ----

#define DIAL_W 74
#define DIAL_STEP 79
#define DIAL_LETTER_Y 8
#define DIAL_LETTER_H 72
#define DIAL_TURN_Y 86
#define DIAL_TURN_H 56
#define DIAL_ENTER_Y 158

static void look_draw(Screen* s, const ScreenHost* host);

static int dials_known(int id) {
	return id == 285 || id == 298 || id == 369;
}

static void dials_layout(Screen* s, const ScreenHost* host) {
	if (!listParts) listParts = malloc(sizeof(ListPart) * LIST_PARTS);
	if (!listParts) return;
	listPartCount = 0;
	int enter = 0;
	for (int i = 0; i < s->itemCount && listPartCount < LIST_PARTS; i++) {
		const ScreenItem* at = &s->items[i];
		int acts = list_acts(host, at), letter = at->c->type == COMP_TEXT && at->c->text && strlen(at->c->text) == 1;
		if (acts < 0 || (!acts && !letter)) continue;
		int turns = at->c->type == COMP_SPRITE && (at->c->spriteId == 308 || at->c->spriteId == 309);
		if (!letter && !turns && enter++) continue;
		ListPart* p = &listParts[listPartCount++];
		memset(p, 0, sizeof(*p));
		p->item = *at;
		p->words = (uint8_t)letter;
		p->acts = (uint8_t)acts;
		int column = (at->x + at->w / 2) * 4 / CANVAS_W;
		if (column < 0) column = 0;
		if (column > 3) column = 3;
		int x = 4 + column * DIAL_STEP;
		if (letter) p->item.x = (int16_t)x, p->item.y = DIAL_LETTER_Y, p->item.w = DIAL_W, p->item.h = DIAL_LETTER_H;
		else if (turns) p->item.x = (int16_t)(at->c->spriteId == 308 ? x : x + DIAL_W / 2 + 1), p->item.y = DIAL_TURN_Y, p->item.w = DIAL_W / 2 - 1, p->item.h = DIAL_TURN_H;
		else p->item.x = 60, p->item.y = DIAL_ENTER_Y, p->item.w = 200, p->item.h = 44;
		p->shown = (uint8_t)turns;
	}
	s->fit.kind = FIT_DIALS;
	snprintf(s->fit.title, sizeof(s->fit.title), "Combination Lock Door");
	s->itemCount = 0;
	int whole[4] = {0, 0, FIT_W, FIT_H};
	for (int i = 0; i < listPartCount; i++) {
		const ScreenItem* at = &listParts[i].item;
		if (listParts[i].acts) add_item(s, at->c, at->x, at->y, at->w, at->h, whole);
	}
	fit_bounds(s, FIT_W, FIT_H);
}

static void dials_draw(Screen* s, const ScreenHost* host) {
	if (s->id == 13) {
		pin_draw(s, host);
		return;
	}
	if (s->id == 771) {
		look_draw(s, host);
		return;
	}
	Target t = {s->pixels, 0, 0, FIT_W, FIT_H};
	for (int i = 0; i < listPartCount; i++) {
		const ListPart* p = &listParts[i];
		const ScreenItem* at = &p->item;
		list_card(&t, host, at->x, at->y, at->w, at->h, &s->later);
		if (p->shown) {
			const Sprite* sprite = host->sprite(at->c->spriteId, &s->later);
			if (!sprite || sprite->width <= 0) continue;
			Picture picture_ = sprite_picture(sprite, at->c);
			picture(&t, &picture_, at->x + 2, at->y + (at->h - 27) / 2, at->w - 4, 27, 256);
			continue;
		}
		const char* text = p->words ? at->c->text : "Enter";
		const GameFont* f = host->font(p->words ? 645 : 496);
		if (!f) continue;
		Pen pen = {0xFF981F, 0xFF981F, 0, 0, -1, -1};
		letters(&t, f, text, text + strlen(text), at->x + (at->w - font_width(f, text)) / 2, at->y + (at->h - f->lineHeight) / 2 - 1, &pen, 256);
	}
}
