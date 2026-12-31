#include "screen.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "anim.h"
#include "icon.h"
#include "mesh.h"

#define BACKGROUND SCREEN_BACKGROUND
#define MAX_DEPTH 12
#define MAX_TEXT 2048
#define GAME_VIEW 1 // of the main window
#define MODEL_CACHE 80 // a clothes shop shows over sixty

// ---- placing things ----

static void add_item(Screen* s, IfaceComponent* c, int x, int y, int w, int h, const int* clip) {
	if (s->itemCount == s->itemRoom) {
		int room = s->itemRoom ? s->itemRoom * 2 : 256;
		ScreenItem* more = realloc(s->items, sizeof(ScreenItem) * (size_t)room);
		if (!more) return;
		s->items = more;
		s->itemRoom = room;
	}
	s->items[s->itemCount++] = (ScreenItem){c, (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, (int16_t)clip[0], (int16_t)clip[1], (int16_t)clip[2], (int16_t)clip[3], 0, 0, 0, 0, 0};
}

static int place_axis(int mode, int base, int size, int parent) {
	int part = (int)((long long)base * parent >> 14);
	switch (mode) {
	case 0: return base;
	case 1: return (parent - size) / 2 + base;
	case 2: return parent - size - base;
	case 3: return part;
	case 4: return part + (parent - size) / 2;
	default: return parent - part - size;
	}
}

static void grow(Screen* s, int x, int y, int w, int h, const int* clip) {
	int left = x > clip[0] ? x : clip[0], top = y > clip[1] ? y : clip[1];
	int right = x + w < clip[2] ? x + w : clip[2], bottom = y + h < clip[3] ? y + h : clip[3];
	if (right <= left || bottom <= top) return;
	if (left < s->left) s->left = left;
	if (top < s->top) s->top = top;
	if (right > s->right) s->right = right;
	if (bottom > s->bottom) s->bottom = bottom;
}

static void place_children(Screen* s, const Iface* f, int parent, int x, int y, int w, int h, const int* clip, int depth);

static void place(Screen* s, const Iface* f, IfaceComponent* c, int x, int y, int w, int h, const int* clip, int depth) {
	if (c->hidden && (c->if3 || c->type == COMP_LAYER)) return;
	int cw = cs2_width(c), ch = cs2_height(c);
	if (c->type == COMP_INVENTORY || c->type == COMP_INV_TEXT) { // theirs is counted in slots
		int cellW = c->type == COMP_INVENTORY ? 32 : 115, cellH = c->type == COMP_INVENTORY ? 32 : 12;
		cw = c->width * (cellW + c->marginX) - c->marginX;
		ch = c->height * (cellH + c->marginY) - c->marginY;
	}
	int cx = x + place_axis(c->xMode, c->x, cw, w), cy = y + place_axis(c->yMode, c->y, ch, h);
	if (cx < -16000 || cx > 16000 || cy < -16000 || cy > 16000 || cw > 16000 || ch > 16000) return;
	add_item(s, c, cx, cy, cw, ch, clip);
	if (c->type != COMP_LAYER) {
		// Nearly every screen has an invisible part covering all the room, which says nothing about where the screen is.
		int shows = c->type == COMP_TEXT ? (c->text && c->text[0]) || c->itemPlusOne : c->type == COMP_SPRITE ? c->spriteId >= 0 || c->itemPlusOne : c->type == COMP_RECT ? c->alpha < 250 : 1;
		if (shows) grow(s, cx, cy, cw, ch, clip);
		return;
	}
	int inner[4] = {cx > clip[0] ? cx : clip[0], cy > clip[1] ? cy : clip[1], cx + cw < clip[2] ? cx + cw : clip[2], cy + ch < clip[3] ? cy + ch : clip[3]};
	if (inner[2] <= inner[0] || inner[3] <= inner[1]) return;
	if (!c->if3 && c->scrollMaxV > ch) grow(s, cx + cw, cy, 16, ch, clip);
	int most = c->scrollMaxV - ch;
	if (c->scrollY > most) c->scrollY = most;
	if (c->scrollY < 0) c->scrollY = 0;
	if (depth < MAX_DEPTH) place_children(s, f, c->id, cx - c->scrollX, cy - c->scrollY, c->scrollMaxH ? c->scrollMaxH : cw, c->scrollMaxV ? c->scrollMaxV : ch, inner, depth + 1);
}

static void place_children(Screen* s, const Iface* f, int parent, int x, int y, int w, int h, const int* clip, int depth) {
	for (int i = 0; i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (c->type != 255 && c->parent == parent) place(s, f, c, x, y, w, h, clip, depth);
	}
	if (parent == -1) return;
	int count = cs2_created_count(parent);
	if (count <= 0) return;
	IfaceComponent** made = malloc(sizeof(*made) * (size_t)count);
	int* numbers = malloc(sizeof(int) * (size_t)count);
	if (made && numbers) {
		count = cs2_created_list(parent, made, numbers, count);
		// They draw by number, and are nearly always made in that order.
		for (int i = 1; i < count; i++) {
			for (int k = i; k > 0 && numbers[k] < numbers[k - 1]; k--) {
				int n = numbers[k];
				numbers[k] = numbers[k - 1];
				numbers[k - 1] = n;
				IfaceComponent* m = made[k];
				made[k] = made[k - 1];
				made[k - 1] = m;
			}
		}
		for (int i = 0; i < count; i++) place(s, f, made[i], x, y, w, h, clip, depth);
	}
	free(made);
	free(numbers);
}

static int selfLook; // stands for how the player looks now, so that a change makes a new model
static int selfSeq = -1;
static int swayCycle;

// Where the player themself is shown, whatever the cache names
static int shows_self(const IfaceComponent* c) {
	return c->clientCode == 327 || c->clientCode == 328;
}

static void look_now(const ScreenHost* host) {
	PlayerLook look;
	uint32_t mark = 2166136261u;
	memset(&look, 0, sizeof(look));
	if (host->look && host->look(&look)) for (size_t i = 0; i < sizeof(look); i++) mark = (mark ^ ((const uint8_t*)&look)[i]) * 16777619u;
	selfLook = (int)(mark & 0x7FFFFFFF);
	selfSeq = host->selfSeq;
}

void screen_begin(Screen* s) {
	s->itemCount = 0;
	s->left = CANVAS_W;
	s->top = CANVAS_H;
	s->right = s->bottom = 0;
}

// The room a component of the main window gives what is opened in it. The game view is the canvas.
// Anything opened outside that gets all of it too.
static void room_of(int component, int* room) {
	const IfaceComponent* c = cs2_component(component);
	room[0] = room[1] = 0;
	room[2] = CANVAS_W;
	room[3] = CANVAS_H;
	if (!c || c->parent == -1) return;
	const IfaceComponent* top = c;
	while (top && top->parent != -1) top = cs2_component(top->parent);
	if (!top || (top->id & 0xFFFF) != GAME_VIEW) return;
	int around[4];
	room_of(c->parent, around);
	room[2] = cs2_width(c);
	room[3] = cs2_height(c);
	room[0] = around[0] + place_axis(c->xMode, c->x, room[2], around[2]);
	room[1] = around[1] + place_axis(c->yMode, c->y, room[3], around[3]);
}

void screen_add(Screen* s, const ScreenHost* host, int id, int parent) {
	int room[4], clip[4];
	look_now(host);
	room_of(parent, room);
	clip[0] = room[0] < 0 ? 0 : room[0];
	clip[1] = room[1] < 0 ? 0 : room[1];
	clip[2] = room[0] + room[2] > CANVAS_W ? CANVAS_W : room[0] + room[2];
	clip[3] = room[1] + room[3] > CANVAS_H ? CANVAS_H : room[1] + room[3];
	const Iface* f = cs2_interface(id);
	if (f && clip[2] > clip[0] && clip[3] > clip[1]) place_children(s, f, -1, room[0], room[1], room[2], room[3], clip, 0);
}

static void fit_layout(Screen* s, const ScreenHost* host);
static void fit_art(Screen* s, const ScreenHost* host);
static void fit_words(Screen* s, const ScreenHost* host);
static void list_draw(Screen* s, const ScreenHost* host);
static void map_draw(Screen* s, const ScreenHost* host);
static void dials_draw(Screen* s, const ScreenHost* host);
static const char* rows_says(const Screen* s, const ScreenHost* host, const IfaceComponent* c, const char** does);
static int rows_pressed(int component);
static int rowChosen;

void screen_layout(Screen* s, const ScreenHost* host) {
	look_now(host);
	screen_begin(s);
	const Iface* f = s->id >= 0 ? cs2_interface(s->id) : NULL;
	int clip[4] = {0, 0, CANVAS_W, CANVAS_H};
	// The original puts the player here whatever model the cache names. screen_animate makes it sway.
	for (int i = 0; f && i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (!shows_self(c)) continue;
		c->modelKind = MODEL_PLAYER;
		c->itemPlusOne = 0;
		c->modelPitch = 150;
	}
	if (f) place_children(s, f, -1, 0, 0, CANVAS_W, CANVAS_H, clip, 0);
	if (s->right <= s->left || s->bottom <= s->top) {
		s->left = s->top = 0;
		s->right = CANVAS_W;
		s->bottom = CANVAS_H;
	}
	fit_layout(s, host);
}

// ---- the old way of testing and counting ----

static int formula(const IfaceComponent* c, int index, const ScreenHost* host) {
	if (index >= c->formulaCount || !c->formulas) return -2;
	const int32_t* code = c->formulas[index];
	const NetClient* net = host->net;
	int length = code[0], total = 0, mode = 0;
	code++;
	for (int pc = 0; pc < length;) {
		int op = code[pc++], value = 0, next = 0;
		if (op == 0) return total;
		int need = op == 4 || op == 10 ? 3 : op == 13 ? 2 : (op >= 1 && op <= 3) || (op >= 5 && op <= 7) || op == 14 || op == 20 ? 1 : 0;
		if (pc + need > length) return -1;
		int32_t a = need ? code[pc] : 0;
		pc += need;
		if (op == 15) next = 1;
		else if (op == 16) next = 2;
		else if (op == 17) next = 3;
		else if (op == 1 && a >= 0 && a < 32) value = net->skillLevel[a];
		else if ((op == 2 || op == 3 || op == 6) && a >= 0 && a < 32) {
			value = net->skillXp[a];
			if (op != 3) {
				// Experience to a level, and op 6 on to what the next one takes.
				int level = 1, points = 0, needed = 0;
				for (int i = 1; i < 99; i++) {
					points += (int)(i + 300.0 * pow(2.0, i / 7.0));
					needed = points / 4;
					if (value < needed) break;
					level = i + 1;
				}
				value = op == 2 ? level : needed;
			}
		} else if (op == 4 || op == 10) {
			int id = (int)((uint32_t)a << 16) + code[pc - 2], item = code[pc - 1];
			for (int i = 0; i < net->invCount; i++) {
				const NetInv* inv = &net->invs[i];
				if (inv->hash != id) continue;
				for (int k = 0; k < inv->count; k++) if (item >= 0 && inv->items[k] == item) value = op == 10 ? 999999999 : value + inv->amounts[k];
			}
		} else if (op == 5 && a >= 0 && a < NET_MAX_VARPS) value = net->varps[a];
		else if (op == 7 && a >= 0 && a < NET_MAX_VARPS) value = net->varps[a] * 100 / 46875;
		else if (op == 8) value = net->looks[NET_SELF_ID].combat;
		else if (op == 13 && a >= 0 && a < NET_MAX_VARPS) value = net->varps[a] >> (code[pc - 1] & 31) & 1;
		else if (op == 14) value = cs2_get_varbit(a);
		else if (op == 20) value = a;
		if (next) {
			mode = next;
			continue;
		}
		if (mode == 0) total += value;
		else if (mode == 1) total -= value;
		else if (mode == 2) total = value ? total / value : total;
		else total *= value;
		mode = 0;
	}
	return -1;
}

static int passes(const IfaceComponent* c, const ScreenHost* host) {
	if (c->if3 || !c->testCount) return 0;
	for (int i = 0; i < c->testCount; i++) {
		int value = formula(c, i, host), against = c->testValues[i];
		if (c->testKinds[i] == 2 ? value >= against : c->testKinds[i] == 3 ? value <= against : c->testKinds[i] == 4 ? value == against : value != against) return 0;
	}
	return 1;
}

// ---- drawing ----

typedef struct {
	uint16_t* pixels;
	int left, top, right, bottom;
} Target;

// Only while a clear canvas is drawn. The canvas starts black, so what is blended onto it is already multiplied.
static uint8_t* coverNow = NULL;
static const uint16_t* coverFrom;
static int coverBox[4];

static void blend(uint16_t* p, uint32_t rgb, int opacity) {
	if (coverNow) {
		int at = (int)(p - coverFrom), x = at % CANVAS_W, y = at / CANVAS_W;
		int solid = opacity >= 255 ? 255 : opacity + (coverNow[at] * (256 - opacity) >> 8);
		coverNow[at] = (uint8_t)(solid > 255 ? 255 : solid);
		if (x < coverBox[0]) coverBox[0] = x;
		if (y < coverBox[1]) coverBox[1] = y;
		if (x >= coverBox[2]) coverBox[2] = x + 1;
		if (y >= coverBox[3]) coverBox[3] = y + 1;
	}
	int r = rgb >> 16 & 255, g = rgb >> 8 & 255, b = rgb & 255;
	if (opacity < 255) {
		int back = 256 - opacity, old = *p;
		r = (r * opacity + (old >> 8 & 0xF8) * back) >> 8;
		g = (g * opacity + (old >> 3 & 0xFC) * back) >> 8;
		b = (b * opacity + (old << 3 & 0xF8) * back) >> 8;
	}
	*p = (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3);
}

static void fill(const Target* t, int x, int y, int w, int h, uint32_t rgb, int opacity) {
	int right = x + w < t->right ? x + w : t->right, bottom = y + h < t->bottom ? y + h : t->bottom;
	if (x < t->left) x = t->left;
	if (y < t->top) y = t->top;
	for (int py = y; py < bottom; py++) for (int px = x; px < right; px++) blend(&t->pixels[py * CANVAS_W + px], rgb, opacity);
}

static void frame(const Target* t, int x, int y, int w, int h, uint32_t rgb, int opacity) {
	fill(t, x, y, w, 1, rgb, opacity);
	fill(t, x, y + h - 1, w, 1, rgb, opacity);
	fill(t, x, y + 1, 1, h - 2, rgb, opacity);
	fill(t, x + w - 1, y + 1, 1, h - 2, rgb, opacity);
}

static void line(const Target* t, int x1, int y1, int x2, int y2, uint32_t rgb, int width) {
	int dx = x2 - x1, dy = y2 - y1, steps = abs(dx) > abs(dy) ? abs(dx) : abs(dy);
	if (width < 1) width = 1;
	for (int i = 0; i <= steps; i++) {
		int x = steps ? x1 + dx * i / steps : x1, y = steps ? y1 + dy * i / steps : y1;
		if (abs(dx) > abs(dy)) fill(t, x, y - (width - 1) / 2, 1, width, rgb, 256);
		else fill(t, x - (width - 1) / 2, y, width, 1, rgb, 256);
	}
}

// A picture as it is stored, and the size it stands for.
typedef struct {
	const uint32_t* pixels;
	int w, h, innerW, innerH, offsetX, offsetY;
	int solid, flipH, flipV; // solid ignores how see-through each pixel is
} Picture;

static uint32_t picture_at(const Picture* p, int x, int y) {
	if (p->flipH) x = p->w - 1 - x;
	if (p->flipV) y = p->h - 1 - y;
	x -= p->offsetX;
	y -= p->offsetY;
	if (x < 0 || y < 0 || x >= p->innerW || y >= p->innerH) return 0;
	uint32_t c = p->pixels[y * p->innerW + x];
	return c && p->solid ? c | 0xFF000000u : c;
}

static void picture(const Target* t, const Picture* p, int x, int y, int w, int h, int opacity) {
	if (w <= 0 || h <= 0 || p->w <= 0 || p->h <= 0) return;
	int left = x > t->left ? x : t->left, right = x + w < t->right ? x + w : t->right;
	int top = y > t->top ? y : t->top, bottom = y + h < t->bottom ? y + h : t->bottom;
	for (int py = top; py < bottom; py++) {
		int sy = h == p->h ? py - y : (py - y) * p->h / h;
		for (int px = left; px < right; px++) {
			uint32_t c = picture_at(p, w == p->w ? px - x : (px - x) * p->w / w, sy);
			if (c) blend(&t->pixels[py * CANVAS_W + px], c & 0xFFFFFF, (int)(c >> 24) == 255 ? opacity : (int)(c >> 24) * opacity >> 8);
		}
	}
}

// Turned about its middle. scale is the drawn size over the picture's.
static void picture_turned(const Target* t, const Picture* p, int cx, int cy, int angle, float scale) {
	if (scale <= 0) return;
	float turn = (float)(angle & 0xFFFF) * 9.587379924285257E-5f, sine = sinf(turn) / scale, cosine = cosf(turn) / scale;
	int reach = (int)(sqrtf((float)(p->w * p->w + p->h * p->h)) * scale / 2) + 2;
	for (int y = cy - reach < t->top ? t->top : cy - reach; y < cy + reach && y < t->bottom; y++) {
		for (int x = cx - reach < t->left ? t->left : cx - reach; x < cx + reach && x < t->right; x++) {
			float dx = (float)(x - cx) + 0.5f, dy = (float)(y - cy) + 0.5f;
			uint32_t c = picture_at(p, (int)floorf(dx * cosine - dy * sine + (float)p->w / 2), (int)floorf(dx * sine + dy * cosine + (float)p->h / 2));
			if (c) blend(&t->pixels[y * CANVAS_W + x], c & 0xFFFFFF, (int)(c >> 24));
		}
	}
}

// ---- text ----

// Reads one letter or tag. Returns the letter, 0 for a tag that is not one, or -1 at the end.
static int next_letter(const char** text, const char** tag) {
	const char* p = *text;
	*tag = NULL;
	if (!*p) return -1;
	const char* end = *p == '<' ? strchr(p, '>') : NULL;
	if (end) {
		static const struct { const char* name; int letter; } NAMED[] = {{"lt", '<'}, {"gt", '>'}, {"nbsp", 160}, {"shy", 173}, {"times", 215}, {"euro", 128}, {"copy", 169}, {"reg", 174}};
		*text = end + 1;
		*tag = p + 1;
		for (size_t i = 0; i < sizeof(NAMED) / sizeof(NAMED[0]); i++) {
			size_t n = strlen(NAMED[i].name);
			if ((size_t)(end - p - 1) == n && memcmp(p + 1, NAMED[i].name, n) == 0) return NAMED[i].letter;
		}
		return 0;
	}
	*text = p + 1;
	return (uint8_t)*p;
}

static int text_width(const GameFont* f, const char* text, const char* end) {
	int width = 0;
	const char* tag;
	while (text < end) {
		int letter = next_letter(&text, &tag);
		if (letter < 0) break;
		if (letter > 0) width += f->advance[letter];
	}
	return width;
}

typedef struct {
	uint32_t colour, base;
	int shadow, baseShadow, under, through; // -1 for none
} Pen;

static int liftTags; // colours meant for parchment are made lighter
static int list_colour(int colour);

static void letters(const Target* t, const GameFont* f, const char* text, const char* end, int x, int top, Pen* pen, int opacity) {
	const char* tag;
	while (text < end) {
		int letter = next_letter(&text, &tag);
		if (letter < 0) break;
		if (letter == 0) {
			if (strncmp(tag, "col=", 4) == 0) {
				pen->colour = (uint32_t)strtoul(tag + 4, NULL, 16);
				if (liftTags) pen->colour = (uint32_t)list_colour((int)pen->colour);
			}
			else if (strncmp(tag, "/col", 4) == 0) pen->colour = pen->base;
			else if (strncmp(tag, "shad=", 5) == 0) pen->shadow = (int)strtol(tag + 5, NULL, 16);
			else if (strncmp(tag, "shad>", 5) == 0) pen->shadow = 0;
			else if (strncmp(tag, "/shad", 5) == 0) pen->shadow = pen->baseShadow;
			else if (strncmp(tag, "u=", 2) == 0) pen->under = (int)strtol(tag + 2, NULL, 16);
			else if (strncmp(tag, "u>", 2) == 0) pen->under = 0;
			else if (strncmp(tag, "/u", 2) == 0) pen->under = -1;
			else if (strncmp(tag, "str=", 4) == 0) pen->through = (int)strtol(tag + 4, NULL, 16);
			else if (strncmp(tag, "str>", 4) == 0) pen->through = 0x800000;
			else if (strncmp(tag, "/str", 4) == 0) pen->through = -1;
			continue;
		}
		if (letter != ' ') {
			for (int pass = pen->shadow == -1; pass < 2; pass++) {
				for (uint32_t r = f->first[letter]; r < f->first[letter + 1]; r++) {
					const FontRun* run = &f->runs[r];
					fill(t, x + run->x + !pass, top + run->y + !pass, run->length, 1, pass ? pen->colour : (uint32_t)pen->shadow, opacity);
				}
			}
		}
		if (pen->through != -1) fill(t, x, top + f->lineHeight * 7 / 10, f->advance[letter], 1, (uint32_t)pen->through, 256);
		if (pen->under != -1) fill(t, x, top + f->lineHeight + 1, f->advance[letter], 1, (uint32_t)pen->under, 256);
		x += f->advance[letter];
	}
}

#define MAX_LINES 100

static int split(const GameFont* f, const char* text, int width, const char** starts, const char** ends) {
	const char* start = text;
	const char* rest = NULL;    // where the next line would start if this one were broken now
	const char* breakEnd = NULL;
	const char* tag;
	int lineWidth = 0, restWidth = 0, lines = 0;
	while (lines < MAX_LINES - 1) {
		const char* before = text;
		int letter = next_letter(&text, &tag);
		if (letter < 0) break;
		if (letter == 0) {
			if (strncmp(tag, "br>", 3) == 0) {
				starts[lines] = start;
				ends[lines++] = before;
				start = text;
				rest = NULL;
				lineWidth = 0;
			}
			continue;
		}
		lineWidth += f->advance[letter];
		if (letter == ' ') {
			rest = text;
			breakEnd = before;
			restWidth = lineWidth;
		}
		if (width >= 0 && lineWidth > width && rest) {
			starts[lines] = start;
			ends[lines++] = breakEnd;
			start = rest;
			rest = NULL;
			lineWidth -= restWidth;
		}
		if (letter == '-') {
			rest = breakEnd = text;
			restWidth = lineWidth;
		}
	}
	if (*start) {
		starts[lines] = start;
		ends[lines++] = start + strlen(start);
	}
	return lines;
}

static void paragraph(const Target* t, const GameFont* f, const char* text, const ScreenItem* at, uint32_t colour, int opacity) {
	static const char* starts[MAX_LINES];
	static const char* ends[MAX_LINES];
	const IfaceComponent* c = at->c;
	int spacing = c->vpadding ? c->vpadding : f->lineHeight, pads = f->topPad + f->bottomPad;
	int single = at->h < pads + spacing && at->h < spacing * 2;
	int count = split(f, text, single ? -1 : at->w, starts, ends);
	int y, spare = at->h - pads - (count - 1) * spacing;
	if (c->valign == 0) y = at->y + f->topPad;
	else if (c->valign == 1) y = at->y + f->topPad + spare / 2;
	else if (c->valign == 2) y = at->y + at->h - f->bottomPad - (count - 1) * spacing;
	else {
		int extra = spare / (count + 1);
		if (extra < 0) extra = 0;
		y = at->y + f->topPad + extra;
		spacing += extra;
	}
	Pen pen = {colour, colour, c->shadowed ? 0 : -1, c->shadowed ? 0 : -1, -1, -1};
	for (int i = 0; i < count; i++, y += spacing) {
		int x = at->x;
		if (c->halign == 1) x += (at->w - text_width(f, starts[i], ends[i])) / 2;
		else if (c->halign == 2) x += at->w - text_width(f, starts[i], ends[i]);
		letters(t, f, starts[i], ends[i], x, y - f->lineHeight, &pen, opacity);
	}
}

static void amount_text(int amount, char* out, size_t size) {
	if (amount < 100000) snprintf(out, size, "<col=ffff00>%d", amount);
	else if (amount < 10000000) snprintf(out, size, "<col=ffffff>%dK", amount / 1000);
	else snprintf(out, size, "<col=00ff80>%dM", amount / 1000000);
}

static int counted(const ScreenHost* host, int item, int amount) {
	const ObjDef* d = scene_get_obj(host->models, item);
	return amount != -1 && (amount != 1 || (d && d->stackable == 1));
}

static void item_picture(const Target* t, const ScreenHost* host, int item, int amount, int showAmount, int x, int y, int w, int h, int opacity, int* later) {
	const uint32_t* icon = host->icon(item, amount, later);
	if (!icon) return;
	Picture p = {icon, ICON_W, ICON_H, ICON_W, ICON_H, 0, 0, 1, 0, 0};
	picture(t, &p, x, y, w, h, opacity);
	const GameFont* f = host->amountFont();
	if (!showAmount || !f || !counted(host, item, amount)) return;
	char text[32];
	amount_text(amount, text, sizeof(text));
	Pen pen = {0xFFFF00, 0xFFFF00, 1, 1, -1, -1};
	letters(t, f, text, text + strlen(text), x, y + 9 - f->lineHeight, &pen, 256);
}

// ---- models ----

typedef struct {
	int kind, id, amount;
	SceneBase* base; // NULL if there is none to show
	HeadMesh mesh;
	BoneTable* bones; // plain ones only
	long used;
} CachedModel;

static CachedModel models[MODEL_CACHE];
static int modelCount = 0;
static long modelClock = 0;

static void drop_model(CachedModel* m) {
	if (m->base) scene_free_base(m->base);
	head_free(&m->mesh);
	anim_free_bones(m->bones);
	memset(m, 0, sizeof(*m));
}

static const CachedModel* find_model(int kind, int id, int amount) {
	for (int i = 0; i < modelCount; i++) {
		if (models[i].kind != kind || models[i].id != id || models[i].amount != amount) continue;
		models[i].used = ++modelClock;
		return &models[i];
	}
	return NULL;
}

static void build_model(const ScreenHost* host, CachedModel* m, int kind, int id, int amount) {
	memset(m, 0, sizeof(*m));
	m->kind = kind;
	m->id = id;
	m->amount = amount;
	m->used = ++modelClock;
	PlayerLook look;
	if (kind == MODEL_PLAIN) m->base = scene_build_raw(host->models, id);
	else if (kind == MODEL_ITEM) {
		const ObjDef* d = scene_get_obj(host->models, id);
		int other = -1;
		if (d && d->hasCounts && amount > 1) for (int i = 0; i < 10; i++) if (amount >= d->countCo[i] && d->countCo[i] != 0) other = d->countObj[i];
		if (other != -1) d = scene_get_obj(host->models, other);
		if (d) m->base = scene_build_item(host->models, d);
	} else if (kind == MODEL_NPC_HEAD || kind == MODEL_NPC) {
		const NpcDef* d = scene_get_npc(host->models, id);
		if (d) d = scene_shown_npc(host->models, d);
		if (d) m->base = kind == MODEL_NPC ? scene_build_npc(host->models, d) : scene_build_npc_head(host->models, d);
	} else if (host->look && host->look(&look)) {
		m->base = kind == MODEL_PLAYER ? scene_build_player(host->models, &look) : scene_build_player_head(host->models, &look);
	}
	scene_free_source(host->models);
	if (m->base && head_prepare(host->models, host->palette, m->base, 1, &m->mesh) != 0) {
		scene_free_base(m->base);
		m->base = NULL;
	}
	if (m->base && kind != MODEL_ITEM && m->base->vertexBones) m->bones = anim_build_bones(m->base->vertexBones, m->base->vertexCount);
}

// Which model a component shows. Returns 0 if none.
static int wanted_model(const IfaceComponent* c, int active, int* kind, int* id, int* amount) {
	*kind = c->itemPlusOne ? MODEL_ITEM : c->modelKind;
	*id = c->itemPlusOne ? c->itemPlusOne - 1 : active ? c->activeModelId : c->modelId;
	*amount = c->itemPlusOne ? c->itemAmount : 0;
	if (*kind == MODEL_SELF_HEAD || *kind == MODEL_PLAYER) *id = selfLook;
	return *kind != 0 && c->modelZoom > 0 && *id >= 0;
}

typedef struct {
	float x, y, depth;
	const uint8_t* colour;
	int u, v;
} Point;

static int16_t clamp_place(float v) {
	return (int16_t)(v < 0 ? 0 : v > CANVAS_W ? CANVAS_W : v);
}

static void triangle(const Target* t, const Point* a, const Point* b, const Point* c, const TexturePixels* texture, float* depths, int left, int top, int width) {
	float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
	if (area == 0) return;
	float lowX = fminf(a->x, fminf(b->x, c->x)), highX = fmaxf(a->x, fmaxf(b->x, c->x));
	float lowY = fminf(a->y, fminf(b->y, c->y)), highY = fmaxf(a->y, fmaxf(b->y, c->y));
	if (highX < (float)t->left || lowX >= (float)t->right || highY < (float)t->top || lowY >= (float)t->bottom) return;
	int minX = lowX < (float)t->left ? t->left : (int)lowX, maxX = highX > (float)(t->right - 1) ? t->right - 1 : (int)highX;
	int minY = lowY < (float)t->top ? t->top : (int)lowY, maxY = highY > (float)(t->bottom - 1) ? t->bottom - 1 : (int)highY;
	float one = 1.0f / area;
	float stepB = (c->y - a->y) * one, stepC = -(b->y - a->y) * one;
	int opacity = a->colour[3];
	for (int y = minY; y <= maxY; y++) {
		float px = (float)minX - a->x, py = (float)y - a->y;
		float wb = (px * (c->y - a->y) - py * (c->x - a->x)) * one, wc = (py * (b->x - a->x) - px * (b->y - a->y)) * one;
		float* depthAt = depths + (y - top) * width + (minX - left);
		uint16_t* out = t->pixels + y * CANVAS_W + minX;
		for (int x = minX; x <= maxX; x++, wb += stepB, wc += stepC, depthAt++, out++) {
			float wa = 1.0f - wb - wc;
			if (wa < -0.0001f || wb < -0.0001f || wc < -0.0001f) continue;
			float depth = wa * a->depth + wb * b->depth + wc * c->depth;
			if (depth >= *depthAt) continue;
			if (texture) {
				int light = (int)(wa * a->colour[0] + wb * b->colour[0] + wc * c->colour[0]);
				uint32_t texel = icon_texel(texture, (int)(wa * (float)a->u + wb * (float)b->u + wc * (float)c->u), (int)(wa * (float)a->v + wb * (float)b->v + wc * (float)c->v), light < 0 ? 0 : light > 255 ? 255 : light);
				if (!texel) continue;
				if (opacity == 255) *depthAt = depth;
				blend(out, texel, opacity);
				continue;
			}
			if (opacity == 255) *depthAt = depth;
			int rgb[3];
			for (int k = 0; k < 3; k++) {
				rgb[k] = (int)(wa * a->colour[k] + wb * b->colour[k] + wc * c->colour[k]);
				rgb[k] = rgb[k] < 0 ? 0 : rgb[k] > 255 ? 255 : rgb[k];
			}
			blend(out, (uint32_t)rgb[0] << 16 | (uint32_t)rgb[1] << 8 | (uint32_t)rgb[2], opacity);
		}
	}
}

// Where each vertex comes on the canvas. The positions are the model's own or those of a pose, and the depth is -1 for
// one behind the viewer. Returns memory to free, or NULL.
static Point* project(const ScreenItem* at, const SceneBase* m, const int32_t* vx, const int32_t* vy, const int32_t* vz, float* low, float* high) {
	const IfaceComponent* c = at->c;
	Point* points = malloc(sizeof(Point) * (size_t)(m->vertexCount + 1));
	if (!points) return NULL;
	int scaleX = c->modelViewW > 0 ? (at->w << 8) / c->modelViewW : 256, scaleY = c->modelViewH > 0 ? (at->h << 8) / c->modelViewH : 256;
	float middleX = (float)(at->x + at->w / 2 + (scaleX * c->modelOriginX >> 8)), middleY = (float)(at->y + at->h / 2 + (scaleY * c->modelOriginY >> 8));
	const float STEP = 0.0030679615f;
	float pitch = (float)(c->modelPitch & 2047) * STEP, yaw = (float)(c->modelYaw & 2047) * STEP, roll = c->if3 ? (float)(c->modelRoll & 2047) * STEP : 0;
	float sinPitch = sinf(pitch), cosPitch = cosf(pitch), sinYaw = sinf(yaw), cosYaw = cosf(yaw), sinRoll = sinf(roll), cosRoll = cosf(roll);
	float offsetX = 0, offsetY = sinPitch * (float)c->modelZoom, offsetZ = cosPitch * (float)c->modelZoom;
	if (c->if3) {
		int lift = 0;
		if (c->itemPlusOne) for (int v = 0; v < m->vertexCount; v++) if (m->vy[v] < lift) lift = m->vy[v];
		offsetX = (float)c->modelX;
		offsetY += (float)(c->modelZ - lift / 2);
		offsetZ += (float)c->modelZ;
	}
	float lowX = 1e9f, lowY = 1e9f, highX = -1e9f, highY = -1e9f;
	for (int v = 0; v < m->vertexCount; v++) {
		float x = (float)vx[v], y = (float)vy[v], z = (float)vz[v], turned;
		turned = y * sinRoll + x * cosRoll;
		y = y * cosRoll - x * sinRoll;
		x = turned;
		turned = z * sinYaw + x * cosYaw;
		z = z * cosYaw - x * sinYaw;
		x = turned + offsetX;
		y += offsetY;
		z += offsetZ;
		turned = y * cosPitch - z * sinPitch;
		z = y * sinPitch + z * cosPitch;
		float over = c->modelFlat && c->if3 ? (float)c->modelZoom : z;
		points[v].depth = z;
		if (over < 1) {
			points[v].depth = -1; // behind the viewer
			points[v].x = points[v].y = 0;
			continue;
		}
		points[v].x = middleX + x * 512 / over * (float)scaleX / 256;
		points[v].y = middleY + turned * 512 / over * (float)scaleY / 256;
		lowX = fminf(lowX, points[v].x);
		highX = fmaxf(highX, points[v].x);
		lowY = fminf(lowY, points[v].y);
		highY = fmaxf(highY, points[v].y);
	}
	low[0] = lowX;
	low[1] = lowY;
	high[0] = highX;
	high[1] = highY;
	return points;
}

static int item_seq(const IfaceComponent* c, int active) {
	if (c->type != COMP_MODEL || c->itemPlusOne || c->modelKind == MODEL_ITEM) return -1;
	return shows_self(c) ? selfSeq : active ? c->activeModelSeq : c->modelSeq;
}

// These go on for ever, so the frame after the last is wherever they start again.
static AnimStep item_step(const IfaceComponent* c, const SeqDef* seq) {
	AnimStep step = {seq, c->seqFrame, c->seqFrame + 1, c->seqCycle};
	if (seq && step.next >= seq->frameCount) step.next -= seq->replayoff;
	if (seq && (step.next < 0 || step.next >= seq->frameCount)) step.next = 0;
	return step;
}

static void model_picture(const Target* t, ScreenItem* at, int active, int* later) {
	const IfaceComponent* c = at->c;
	int kind, id, amount;
	if (!wanted_model(c, active, &kind, &id, &amount)) return;
	const CachedModel* cached = find_model(kind, id, amount);
	if (!cached) *later = 1;
	if (!cached || !cached->base) return;
	float low[2], high[2];
	const SceneBase* m = cached->base;
	const int32_t *vx = m->vx, *vy = m->vy, *vz = m->vz;
	const SeqDef* seq = anim_get_seq(item_seq(c, active));
	int missing = -1;
	int32_t* posed = seq && cached->bones && anim_frame_ready(seq, c->seqFrame, &missing) ? malloc((size_t)m->vertexCount * 12 + 4) : NULL;
	if (posed) {
		size_t bytes = (size_t)m->vertexCount * 4;
		int32_t *px = posed, *py = px + m->vertexCount, *pz = py + m->vertexCount;
		memcpy(px, vx, bytes);
		memcpy(py, vy, bytes);
		memcpy(pz, vz, bytes);
		AnimStep step = item_step(c, seq);
		anim_apply_between(cached->bones, px, py, pz, &step, NULL);
		vx = px;
		vy = py;
		vz = pz;
	}
	Point* points = project(at, m, vx, vy, vz, low, high);
	free(posed);
	if (!points) return;
	at->drawnLeft = clamp_place(low[0]);
	at->drawnTop = clamp_place(low[1]);
	at->drawnRight = clamp_place(high[0] + 2);
	at->drawnBottom = clamp_place(high[1] + 2);
	float lowX = low[0], lowY = low[1], highX = high[0], highY = high[1];
	Target box = *t;
	if (lowX > (float)box.left) box.left = lowX > (float)box.right ? box.right : (int)lowX;
	if (lowY > (float)box.top) box.top = lowY > (float)box.bottom ? box.bottom : (int)lowY;
	if (highX < (float)(box.right - 1)) box.right = highX < (float)box.left ? box.left : (int)highX + 1;
	if (highY < (float)(box.bottom - 1)) box.bottom = highY < (float)box.top ? box.top : (int)highY + 1;
	int width = box.right - box.left, height = box.bottom - box.top;
	float* depths = width > 0 && height > 0 ? malloc(sizeof(float) * (size_t)width * (size_t)height) : NULL;
	if (depths) {
		for (int i = 0; i < width * height; i++) depths[i] = 1e9f;
		// See-through faces go last, over the solid ones behind them.
		for (int pass = 0; pass < 2; pass++) {
			for (int n = 0; n < cached->mesh.pieceCount; n++) {
				const MeshPiece* piece = &cached->mesh.pieces[n];
				TexturePixels own;
				const TexturePixels* texture = piece->texture >= 0 && texture_pixels_hook && texture_pixels_hook(piece->texture, &own) ? &own : NULL;
				for (uint32_t i = piece->start; i + 2 < piece->start + piece->count; i += 3) {
					Point p[3];
					int behind = 0;
					for (int k = 0; k < 3; k++) {
						int corner = cached->mesh.indices[i + (uint32_t)k];
						p[k] = points[cached->mesh.cornerVertex[corner]];
						p[k].colour = cached->mesh.colours + corner * 4;
						if (texture) icon_texture_place(p[k].colour, cached->mesh.across[corner], &p[k].u, &p[k].v);
						if (p[k].depth < 0) behind = 1;
					}
					int opacity = p[0].colour[3];
					if (behind || opacity == 0 || (opacity < 255) != pass) continue;
					if ((p[0].x - p[1].x) * (p[2].y - p[1].y) - (p[0].y - p[1].y) * (p[2].x - p[1].x) <= 0) continue;
					triangle(&box, &p[0], &p[1], &p[2], texture, depths, box.left, box.top, width);
				}
			}
		}
		free(depths);
	}
	free(points);
}

int screen_live(const Screen* s, const ScreenHost* host, int item) {
	const ScreenItem* at = &s->items[item];
	const IfaceComponent* c = at->c;
	if (c->type == COMP_RECT) return c->filled && at->x <= 0 && at->y <= 0 && at->x + at->w >= CANVAS_W && at->y + at->h >= CANVAS_H ? SCREEN_FILL : SCREEN_STILL;
	return c->type == COMP_MODEL && item_seq(c, passes(c, host)) >= 0 ? SCREEN_MOVING : SCREEN_STILL;
}

uint32_t screen_colour(const IfaceComponent* c, const ScreenHost* host) {
	return (uint32_t)(passes(c, host) ? c->activeColour : c->colour);
}

// InterfaceList.updateAnimationsRecursive
void screen_animate(const Screen* s, const ScreenHost* host, int cycles) {
	swayCycle += cycles;
	selfSeq = host->selfSeq;
	for (int i = 0; i < s->itemCount; i++) {
		IfaceComponent* c = s->items[i].c;
		if (c->type == COMP_MODEL && shows_self(c)) c->modelYaw = (int)(sinf((float)(swayCycle % 25133) / 40.0f) * 256.0f) & 2047;
		int id = c->type == COMP_MODEL ? item_seq(c, passes(c, host)) : -1;
		const SeqDef* seq = id >= 0 ? anim_get_seq(id) : NULL;
		if (!seq || seq->frameCount <= 0) continue;
		if (c->seqFrame >= seq->frameCount) c->seqFrame = c->seqCycle = 0;
		c->seqCycle += cycles;
		for (int guard = 0; guard < 256 && c->seqCycle > seq->delays[c->seqFrame]; guard++) {
			c->seqCycle -= seq->delays[c->seqFrame];
			if (++c->seqFrame < seq->frameCount) continue;
			c->seqFrame -= seq->replayoff;
			if (c->seqFrame < 0 || c->seqFrame >= seq->frameCount) c->seqFrame = 0;
		}
	}
}

typedef struct {
	float depth;
	int first, texture;
} FaceOrder;

static int nearer_last(const void* a, const void* b) {
	float x = ((const FaceOrder*)a)->depth, y = ((const FaceOrder*)b)->depth;
	return x > y ? -1 : x < y;
}

int screen_faces(const Screen* s, const ScreenHost* host, int item, ScreenFace* out, int max, int* missing) {
	const ScreenItem* at = &s->items[item];
	const IfaceComponent* c = at->c;
	int kind, id, amount, active = passes(c, host), found = 0;
	*missing = -1;
	if (!wanted_model(c, active, &kind, &id, &amount)) return 0;
	const CachedModel* cached = find_model(kind, id, amount);
	if (!cached || !cached->base) return 0;
	const SceneBase* m = cached->base;
	const SeqDef* seq = anim_get_seq(item_seq(c, active));
	if (seq && !anim_frame_ready(seq, c->seqFrame, missing)) return 0;
	size_t vertices = (size_t)m->vertexCount, corners = cached->mesh.cornerCount;
	int32_t* posed = malloc(vertices * 12 + 4);
	uint8_t* colours = malloc(corners * 4 + 4);
	FaceOrder* order = malloc(sizeof(FaceOrder) * (cached->mesh.indexCount / 3 + 1));
	Point* points = NULL;
	if (posed && colours && order) {
		int32_t *vx = posed, *vy = posed + vertices, *vz = vy + vertices;
		float low[2], high[2];
		memcpy(vx, m->vx, vertices * 4);
		memcpy(vy, m->vy, vertices * 4);
		memcpy(vz, m->vz, vertices * 4);
		memcpy(colours, cached->mesh.colours, corners * 4);
		if (seq) {
			AnimStep step = item_step(c, seq);
			anim_apply_between(cached->bones, vx, vy, vz, &step, NULL);
			if (cached->mesh.cornerBone) anim_apply_alpha_between(&step, cached->mesh.cornerBone, colours, (int)corners);
		}
		points = project(at, m, vx, vy, vz, low, high);
	}
	const uint16_t* indices = cached->mesh.indices;
	const MeshPiece* pieces = cached->mesh.pieces;
	int piece = 0;
	for (uint32_t i = 0; points && i + 2 < cached->mesh.indexCount; i += 3) {
		const Point* p[3];
		while (piece + 1 < cached->mesh.pieceCount && i >= pieces[piece].start + pieces[piece].count) piece++;
		for (int k = 0; k < 3; k++) p[k] = &points[cached->mesh.cornerVertex[indices[i + (uint32_t)k]]];
		if (p[0]->depth < 0 || p[1]->depth < 0 || p[2]->depth < 0 || colours[indices[i] * 4 + 3] == 0) continue;
		if ((p[0]->x - p[1]->x) * (p[2]->y - p[1]->y) - (p[0]->y - p[1]->y) * (p[2]->x - p[1]->x) <= 0) continue;
		order[found].depth = p[0]->depth + p[1]->depth + p[2]->depth;
		order[found].texture = pieces[piece].texture;
		order[found++].first = (int)i;
	}
	if (found > 1) qsort(order, (size_t)found, sizeof(FaceOrder), nearer_last);
	int skip = found > max ? found - max : 0; // the furthest matter least
	for (int i = skip; i < found; i++) {
		out[i - skip].texture = order[i].texture;
		for (int k = 0; k < 3; k++) {
			int corner = indices[order[i].first + k];
			const Point* p = &points[cached->mesh.cornerVertex[corner]];
			out[i - skip].x[k] = p->x;
			out[i - skip].y[k] = p->y;
			memcpy(out[i - skip].rgba[k], colours + corner * 4, 4);
			if (order[i].texture >= 0) {
				int u, v;
				icon_texture_place(colours + corner * 4, cached->mesh.across[corner], &u, &v);
				out[i - skip].u[k] = (float)u / MESH_TEXTURE_UNIT;
				out[i - skip].v[k] = (float)v / MESH_TEXTURE_UNIT;
			}
		}
	}
	free(points);
	free(order);
	free(colours);
	free(posed);
	return found - skip;
}

// ---- each kind of component ----

static const NetInv* container(const ScreenHost* host, int component) {
	const NetInv* best = NULL;
	for (int i = 0; i < host->net->invCount; i++) {
		const NetInv* inv = &host->net->invs[i];
		if (inv->hash == component && (!best || inv->used > best->used)) best = inv;
	}
	return best;
}

static void slot_place(const ScreenItem* at, int slot, int* x, int* y) {
	const IfaceComponent* c = at->c;
	*x = at->x + slot % c->width * (32 + c->marginX);
	*y = at->y + slot / c->width * (32 + c->marginY);
	if (slot < 20 && c->slotPlaces) {
		*x += c->slotPlaces[slot * 2];
		*y += c->slotPlaces[slot * 2 + 1];
	}
}

static Picture sprite_picture(const Sprite* s, const IfaceComponent* c) {
	return (Picture){s->pixels, s->width, s->height, s->innerWidth, s->innerHeight, s->xOffset, s->yOffset, !c->spriteAlpha, c->flipH, c->flipV};
}

static void draw_slots(const Target* t, const ScreenHost* host, const ScreenItem* at, int* later) {
	const IfaceComponent* c = at->c;
	const NetInv* inv = container(host, c->id);
	for (int slot = 0; c->width > 0 && slot < c->width * c->height; slot++) {
		int x, y;
		slot_place(at, slot, &x, &y);
		int item = inv && slot < inv->count ? inv->items[slot] : -1;
		if (item >= 0) item_picture(t, host, item, inv->amounts[slot], 1, x, y, ICON_W, ICON_H, 256, later);
		else if (slot < 20 && c->slotSprites && c->slotSprites[slot] >= 0) {
			const Sprite* s = host->sprite(c->slotSprites[slot], later);
			if (!s) continue;
			Picture p = sprite_picture(s, c);
			picture(t, &p, x, y, p.w, p.h, 256);
		}
	}
}

static void item_name(const ScreenHost* host, int item, int amount, char* out, size_t size) {
	const ObjDef* d = scene_get_obj(host->models, item);
	const char* name = d && d->name ? d->name : "null";
	if (!counted(host, item, amount)) snprintf(out, size, "<col=ff9040>%s</col>", name);
	else {
		char number[32];
		amount_text(amount, number, sizeof(number));
		snprintf(out, size, "<col=ff9040>%s</col> x %s", name, number);
	}
}

static void draw_names(const Target* t, const ScreenHost* host, const ScreenItem* at) {
	const IfaceComponent* c = at->c;
	const NetInv* inv = container(host, c->id);
	const GameFont* f = host->font(c->font);
	if (!inv || !f || c->width <= 0) return;
	for (int slot = 0; slot < c->width * c->height && slot < inv->count; slot++) {
		if (inv->items[slot] < 0) continue;
		char text[160];
		item_name(host, inv->items[slot], inv->amounts[slot], text, sizeof(text));
		int x = at->x + slot % c->width * (115 + c->marginX), y = at->y + slot / c->width * (12 + c->marginY);
		int width = text_width(f, text, text + strlen(text));
		x += c->halign == 1 ? 57 - width / 2 : c->halign == 2 ? 114 - width : 0;
		Pen pen = {(uint32_t)c->colour, (uint32_t)c->colour, c->shadowed ? 0 : -1, c->shadowed ? 0 : -1, -1, -1};
		letters(t, f, text, text + strlen(text), x, y - f->lineHeight, &pen, 256);
	}
}

// What a part says now. made is where that is put if it is not simply its own text.
static const char* words_of(const ScreenHost* host, const IfaceComponent* c, int active, char made[MAX_TEXT]) {
	const char* text = active && c->activeText && c->activeText[0] ? c->activeText : c->text ? c->text : "";
	if (c->if3 && c->itemPlusOne) {
		item_name(host, c->itemPlusOne - 1, c->itemAmount, made, MAX_TEXT);
		text = made;
	} else if (!c->if3 && strchr(text, '%')) {
		size_t n = 0;
		for (const char* p = text; *p && n + 16 < MAX_TEXT; p++) {
			if (*p == '%' && p[1] >= '1' && p[1] <= '5') {
				int value = formula(c, p[1] - '1', host);
				n += (size_t)snprintf(made + n, MAX_TEXT - n, value < 999999999 ? "%d" : "*", value);
				p++;
			} else {
				made[n++] = *p;
			}
		}
		made[n] = 0;
		text = made;
	}
	return text;
}

static void draw_words(const Target* t, const ScreenHost* host, const ScreenItem* at, int active) {
	const IfaceComponent* c = at->c;
	const GameFont* f = host->font(c->font);
	if (!f) return;
	static char made[MAX_TEXT];
	const char* text = words_of(host, c, active, made);
	paragraph(t, f, text, at, (uint32_t)(active ? c->activeColour : c->colour), c->alpha ? 256 - c->alpha : 256);
}

static void draw_sprite(const Target* t, const ScreenHost* host, const ScreenItem* at, int active, int* later) {
	const IfaceComponent* c = at->c;
	int opacity = c->alpha ? 256 - c->alpha : 256;
	if (c->if3 && c->itemPlusOne) {
		item_picture(t, host, c->itemPlusOne - 1, c->itemAmount, !c->hideAmount, at->x, at->y, at->w, at->h, opacity, later);
		return;
	}
	int id = active ? c->activeSpriteId : c->spriteId;
	const Sprite* s = id >= 0 ? host->sprite(id, later) : NULL;
	if (!s || s->width <= 0 || s->height <= 0) return;
	Picture p = sprite_picture(s, c);
	if (!c->if3) {
		picture(t, &p, at->x, at->y, p.w, p.h, 256);
		return;
	}
	if (c->tiled) {
		Target box = *t;
		if (at->x > box.left) box.left = at->x;
		if (at->y > box.top) box.top = at->y;
		if (at->x + at->w < box.right) box.right = at->x + at->w;
		if (at->y + at->h < box.bottom) box.bottom = at->y + at->h;
		for (int y = at->y; y < box.bottom; y += p.h) {
			if (y + p.h <= box.top) continue;
			for (int x = at->x; x < box.right; x += p.w) {
				if (x + p.w <= box.left) continue;
				if (c->angle) picture_turned(&box, &p, x + p.w / 2, y + p.h / 2, c->angle, 1);
				else picture(&box, &p, x, y, p.w, p.h, opacity);
			}
		}
	} else if (c->angle) {
		picture_turned(t, &p, at->x + at->w / 2, at->y + at->h / 2, c->angle, (float)at->w / (float)p.w);
	} else {
		picture(t, &p, at->x, at->y, at->w, at->h, opacity);
	}
}

static void draw_scroll_bar(const Target* t, const ScreenItem* at) {
	const IfaceComponent* c = at->c;
	int x = at->x + at->w, y = at->y, h = at->h, room = h - 32;
	if (room < 8) return;
	int thumb = (int)((long long)room * h / c->scrollMaxV);
	if (thumb < 8) thumb = 8;
	int place = y + 16 + (int)((long long)(room - thumb) * c->scrollY / (c->scrollMaxV - h));
	fill(t, x, y, 16, h, 0x23201B, 256);
	fill(t, x, place, 16, thumb, 0x4D4233, 256);
	frame(t, x, place, 16, thumb, 0x766654, 256);
	for (int end = 0; end < 2; end++) {
		int top = end ? y + h - 16 : y;
		fill(t, x, top, 16, 16, 0x4D4233, 256);
		frame(t, x, top, 16, 16, 0x766654, 256);
		for (int i = 0; i < 5; i++) fill(t, x + 7 - i, end ? top + 10 - i : top + 5 + i, 2 + i * 2, 1, 0xD8C8A0, 256);
	}
}

int screen_prepare(Screen* s, const ScreenHost* host) {
	long before = modelClock; // anything used after this is on the screen, so it has to stay
	for (int i = 0; i < s->itemCount; i++) {
		const IfaceComponent* c = s->items[i].c;
		int kind, id, amount;
		if (c->type != COMP_MODEL || !wanted_model(c, passes(c, host), &kind, &id, &amount) || find_model(kind, id, amount)) continue;
		CachedModel* m = NULL;
		if (modelCount < MODEL_CACHE) m = &models[modelCount++];
		else {
			for (int k = i + 1; k < s->itemCount; k++) {
				const IfaceComponent* other = s->items[k].c;
				int otherKind, otherId, otherAmount;
				if (other->type == COMP_MODEL && wanted_model(other, passes(other, host), &otherKind, &otherId, &otherAmount)) find_model(otherKind, otherId, otherAmount);
			}
			for (int k = 0; k < MODEL_CACHE; k++) if (models[k].used <= before && (!m || models[k].used < m->used)) m = &models[k];
			if (!m) return 0; // more than fits, so the rest are left out
			drop_model(m);
		}
		build_model(host, m, kind, id, amount);
		return 1;
	}
	return 0;
}

static void draw_item(Screen* s, const ScreenHost* host, ScreenItem* at, const Target* t, int active) {
	IfaceComponent* c = at->c;
	switch (c->type) {
	case COMP_LAYER: if (!c->if3 && c->scrollMaxV > at->h) draw_scroll_bar(t, at); break;
	case COMP_INVENTORY: draw_slots(t, host, at, &s->later); break;
	case COMP_RECT: {
		uint32_t colour = (uint32_t)(active ? c->activeColour : c->colour);
		int opacity = c->alpha ? 256 - c->alpha : 256;
		if (c->filled) fill(t, at->x, at->y, at->w, at->h, colour, opacity);
		else frame(t, at->x, at->y, at->w, at->h, colour, opacity);
		break;
	}
	case COMP_TEXT: draw_words(t, host, at, active); break;
	case COMP_SPRITE: draw_sprite(t, host, at, active, &s->later); break;
	case COMP_MODEL: model_picture(t, at, active, &s->later); break;
	case COMP_INV_TEXT: draw_names(t, host, at); break;
	case COMP_LINE:
		if (c->lineFlipped) line(t, at->x, at->y + at->h, at->x + at->w, at->y, (uint32_t)c->colour, c->lineWidth);
		else line(t, at->x, at->y, at->x + at->w, at->y + at->h, (uint32_t)c->colour, c->lineWidth);
		break;
	default: break;
	}
}

int screen_redraw_moving(Screen* s, const ScreenHost* host, int* missing) {
	int drawn = 0;
	*missing = -1;
	if (!s->pixels || s->cover || s->fit.kind) return 0;
	for (int i = 0; i < s->itemCount; i++) {
		ScreenItem* at = &s->items[i];
		int kind, id, amount, active = passes(at->c, host);
		const SeqDef* seq = at->c->type == COMP_MODEL ? anim_get_seq(item_seq(at->c, active)) : NULL;
		if (!seq || !wanted_model(at->c, active, &kind, &id, &amount)) continue;
		const CachedModel* m = find_model(kind, id, amount);
		if (!m || !m->base || !m->bones || !anim_frame_ready(seq, at->c->seqFrame, missing)) continue;
		AnimStep step = item_step(at->c, seq);
		if (step.next >= 0) anim_frame_ready(seq, step.next, missing);
		// What it covered before has to go, and it may reach a little further now. A pose moves a few pixels at a time.
		int reach = 6;
		Target area = {s->pixels, at->drawnLeft - reach, at->drawnTop - reach, at->drawnRight + reach, at->drawnBottom + reach};
		if (area.left < at->left) area.left = at->left;
		if (area.top < at->top) area.top = at->top;
		if (area.right > at->right) area.right = at->right;
		if (area.bottom > at->bottom) area.bottom = at->bottom;
		if (area.right <= area.left || area.bottom <= area.top) continue;
		fill(&area, area.left, area.top, area.right - area.left, area.bottom - area.top, BACKGROUND, 256);
		for (int k = 0; k < s->itemCount; k++) {
			ScreenItem* other = &s->items[k];
			Target t = area;
			if (t.left < other->left) t.left = other->left;
			if (t.top < other->top) t.top = other->top;
			if (t.right > other->right) t.right = other->right;
			if (t.bottom > other->bottom) t.bottom = other->bottom;
			if (t.right > t.left && t.bottom > t.top) draw_item(s, host, other, &t, passes(other->c, host));
		}
		drawn = 1;
	}
	return drawn;
}

void screen_draw_part(Screen* s, const ScreenHost* host, int from, int to) {
	if (from == 0) s->later = 0;
	s->drawn++;
	if (!s->pixels) return;
	Target all = {s->pixels, 0, 0, CANVAS_W, CANVAS_H};
	if (s->cover) {
		memset(s->pixels, 0, sizeof(uint16_t) * CANVAS_W * CANVAS_H);
		memset(s->cover, 0, CANVAS_W * CANVAS_H);
		coverNow = s->cover;
		coverFrom = s->pixels;
	} else {
		int own = s->fit.kind == FIT_LIST || s->fit.kind == FIT_DIALS; // these stay within the panel
		fill(&all, 0, 0, own ? FIT_W : CANVAS_W, own ? FIT_H : CANVAS_H, BACKGROUND, 256);
		if (s->fit.kind == FIT_BOOK || s->fit.kind == FIT_PAPER) fit_art(s, host);
	}
	if (s->fit.kind == FIT_LIST) {
		list_draw(s, host);
		return;
	}
	if (s->fit.kind == FIT_MAP) {
		map_draw(s, host);
		return;
	}
	if (s->fit.kind == FIT_DIALS) {
		dials_draw(s, host);
		return;
	}
	for (int i = from; i < to; i++) {
		ScreenItem* at = &s->items[i];
		IfaceComponent* c = at->c;
		Target t = {s->pixels, at->left, at->top, at->right, at->bottom};
		int active = passes(c, host);
		if (s->cover) {
			at->live = (uint8_t)screen_live(s, host, i);
			coverBox[0] = CANVAS_W;
			coverBox[1] = CANVAS_H;
			coverBox[2] = coverBox[3] = 0;
			at->drawnLeft = at->drawnTop = at->drawnRight = at->drawnBottom = 0;
			if (at->live != SCREEN_STILL) continue;
		}
		draw_item(s, host, at, &t, active);
		if (s->cover && coverBox[2] > coverBox[0]) {
			at->drawnLeft = (int16_t)coverBox[0];
			at->drawnTop = (int16_t)coverBox[1];
			at->drawnRight = (int16_t)coverBox[2];
			at->drawnBottom = (int16_t)coverBox[3];
		}
	}
	coverNow = NULL;
	if (s->fit.kind == FIT_PAPER) fit_words(s, host);
}

void screen_draw(Screen* s, const ScreenHost* host) {
	screen_draw_part(s, host, 0, s->itemCount);
}

static uint32_t mix(uint32_t mark, uint32_t value) {
	return (mark ^ value) * 16777619u;
}

uint32_t screen_mark(const Screen* s, const ScreenHost* host) {
	uint32_t mark = 2166136261u;
	for (int i = 0; i < s->itemCount; i++) {
		const ScreenItem* at = &s->items[i];
		const IfaceComponent* c = at->c;
		int active = passes(c, host);
		mark = mix(mix(mix(mark, (uint32_t)(at->x << 16 | (at->y & 0xFFFF))), (uint32_t)(at->w << 16 | (at->h & 0xFFFF))), (uint32_t)c->id);
		mark = mix(mix(mix(mark, (uint32_t)(c->colour ^ (active ? c->activeColour << 1 : 0))), (uint32_t)(active ? c->activeSpriteId : c->spriteId)), (uint32_t)(c->alpha << 16 | c->angle));
		mark = mix(mix(mix(mark, (uint32_t)(active ? c->activeModelId : c->modelId)), (uint32_t)c->itemPlusOne), (uint32_t)c->itemAmount);
		mark = mix(mix(mix(mark, (uint32_t)c->modelPitch), shows_self(c) ? 0 : (uint32_t)c->modelYaw), (uint32_t)c->modelZoom);
		mark = mix(mark, (uint32_t)item_seq(c, active));
		if (c->type != COMP_TEXT) continue;
		for (const char* p = active && c->activeText && c->activeText[0] ? c->activeText : c->text; p && *p; p++) mark = mix(mark, (uint8_t)*p);
		for (int k = 0; !c->if3 && k < c->formulaCount && k < 5; k++) mark = mix(mark, (uint32_t)formula(c, k, host));
	}
	return mark;
}

// ---- pressing ----

static void plain_text(const char* text, char* out, size_t size) {
	size_t n = 0;
	const char* tag;
	int letter;
	while (n + 1 < size && (letter = next_letter(&text, &tag)) >= 0) {
		if (letter == 0 && strncmp(tag, "br>", 3) == 0) letter = ' ';
		if (letter == 160) letter = ' ';
		if (letter == ' ' && (n == 0 || out[n - 1] == ' ')) continue;
		if (letter > 0) out[n++] = (char)letter;
	}
	while (n > 0 && out[n - 1] == ' ') n--;
	out[n] = 0;
}

static ScreenEntry* add_entry(ScreenEntry* out, int* count, int max, int kind, int op, const IfaceComponent* c, const char* verb, const char* name) {
	if (*count >= max) return NULL;
	ScreenEntry* e = &out[(*count)++];
	char both[256];
	snprintf(both, sizeof(both), "%s %s", verb ? verb : "", name ? name : "");
	memset(e, 0, sizeof(*e));
	e->kind = (uint8_t)kind;
	e->op = (uint8_t)op;
	e->component = c->id;
	e->child = c->child;
	e->slot = e->item = -1;
	plain_text(both, e->label, sizeof(e->label));
	char alone[80];
	plain_text(verb ? verb : "", alone, sizeof(alone));
	size_t at = strlen(alone) + 1, length = strlen(e->label);
	e->nameAt = (int)(at < length ? at : length);
	const char* colour = name ? strstr(name, "<col=") : NULL;
	e->nameRgb = colour ? (uint32_t)strtoul(colour + 5, NULL, 16) & 0xFFFFFF : kind == SCREEN_SLOT ? 0xFF9040 : 0xFFFFFF;
	return e;
}

int screen_entries(const Screen* s, const ScreenHost* host, int x, int y, ScreenEntry* out, int max) {
	int count = 0;
	for (int i = s->itemCount - 1; i >= 0; i--) {
		const ScreenItem* at = &s->items[i];
		const IfaceComponent* c = at->c;
		if (x < at->left || y < at->top || x >= at->right || y >= at->bottom) continue;
		if (c->type == COMP_INVENTORY) {
			const NetInv* inv = container(host, c->id);
			for (int slot = 0; inv && c->width > 0 && slot < c->width * c->height && slot < inv->count; slot++) {
				int sx, sy;
				if (at->slot) {
					if (slot != at->slot - 1 || inv->items[slot] < 0 || x < at->x || y < at->y || x >= at->x + at->w || y >= at->y + at->h) continue;
				} else {
					slot_place(at, slot, &sx, &sy);
					if (inv->items[slot] < 0 || x < sx || y < sy || x >= sx + 32 || y >= sy + 32) continue;
				}
				const ObjDef* d = scene_get_obj(host->models, inv->items[slot]);
				for (int k = 0; k < 5; k++) {
					if (!c->ops[k] || !c->ops[k][0]) continue;
					ScreenEntry* e = add_entry(out, &count, max, SCREEN_SLOT, k, c, c->ops[k], d && d->name ? d->name : "");
					if (!e) continue;
					e->slot = slot;
					e->item = inv->items[slot];
				}
			}
			continue;
		}
		if (x < at->x || y < at->y || x >= at->x + at->w || y >= at->y + at->h) continue;
		if (!c->if3) {
			if (c->buttonType == BUTTON_CLOSE) add_entry(out, &count, max, SCREEN_CLOSE, 0, c, "Close", "");
			else if (c->buttonType == BUTTON_CONTINUE) add_entry(out, &count, max, SCREEN_CONTINUE, 0, c, c->option, "");
			else if (c->buttonType == BUTTON_OK || c->buttonType == BUTTON_TOGGLE || c->buttonType == BUTTON_SELECT) {
				const char *does = c->option, *name = rows_says(s, host, c, &does);
				add_entry(out, &count, max, SCREEN_BUTTON, 0, c, does, name ? name : "");
			}
			continue;
		}
		uint32_t events = c->child >= 0 ? 0 : c->events;
		net_component_access(host->net, c->id, c->child, &events);
		if (events & 1) add_entry(out, &count, max, SCREEN_CONTINUE, 0, c, "Continue", "");
		for (int k = 0; k < IFACE_MAX_OPS; k++) {
			if (!(events >> (k + 1) & 1) && !c->onOp) continue;
			const char* p = c->ops[k];
			while (p && *p == ' ') p++;
			if (p && *p) add_entry(out, &count, max, SCREEN_OP, k, c, p, c->option);
		}
		if (c->blocksPress) break; // nothing underneath can be pressed
	}
	return count;
}

int screen_press(const ScreenEntry* e, NetClient* net) {
	IfaceComponent* c = e->child >= 0 ? cs2_created(e->component, e->child) : cs2_component(e->component);
	if (!c) return 0;
	switch (e->kind) {
	case SCREEN_CLOSE: net_close_modal(net); return 0;
	case SCREEN_CONTINUE: net_continue_slot(net, e->component, e->child < 0 ? 65535 : e->child); return 0;
	case SCREEN_SLOT: net_slot_op(net, e->component, e->op, e->slot, e->item); return 0;
	case SCREEN_BUTTON: {
		net_if_button(net, (int)((uint32_t)e->component >> 16), e->component & 0xFFFF);
		if (rows_pressed(e->component)) return 1;
		if (c->buttonType == BUTTON_OK || c->formulaCount < 1 || c->formulas[0][0] < 2 || c->formulas[0][1] != 5) return 0;
		int varp = c->formulas[0][2]; // the original changes these at once, before the server answers
		if (varp < 0 || varp >= NET_MAX_VARPS) return 0;
		if (c->buttonType == BUTTON_TOGGLE) net->varps[varp] = 1 - net->varps[varp];
		else if (c->testCount > 0) net->varps[varp] = c->testValues[0];
		return 1;
	}
	default: {
		uint32_t events = e->child >= 0 ? 0 : c->events;
		net_component_access(net, e->component, e->child, &events);
		int ran = c->onOp != NULL;
		cs2_run_op(c, e->op + 1); // this can remove the component
		if (events >> (e->op + 1) & 1) net_component_op(net, e->component, e->op, e->child < 0 ? 65535 : e->child);
		return ran;
	}
	}
}

IfaceComponent* screen_scroller(const Screen* s, int x, int y) {
	for (int i = s->itemCount - 1; i >= 0; i--) {
		const ScreenItem* at = &s->items[i];
		if (at->c->type != COMP_LAYER || at->c->scrollMaxV <= at->h) continue;
		int right = at->x + at->w + (at->c->if3 ? 0 : 16);
		if (x >= at->x && y >= at->y && x < right && y < at->y + at->h && x >= at->left && y >= at->top && x < at->right && y < at->bottom) return at->c;
	}
	return NULL;
}

const ScreenItem* screen_scroll_bar(const Screen* s, int x, int y) {
	for (int i = s->itemCount - 1; i >= 0; i--) {
		const ScreenItem* at = &s->items[i];
		if (at->c->type != COMP_LAYER || at->c->if3 || at->c->scrollMaxV <= at->h) continue;
		if (x >= at->x + at->w && x < at->x + at->w + 16 && y >= at->y && y < at->y + at->h) return at;
	}
	return NULL;
}

const ScreenItem* screen_holdable(const Screen* s, int x, int y) {
	for (int i = s->itemCount - 1; i >= 0; i--) {
		const ScreenItem* at = &s->items[i];
		if (x < at->left || y < at->top || x >= at->right || y >= at->bottom || x < at->x || y < at->y || x >= at->x + at->w || y >= at->y + at->h) continue;
		for (int k = 0; k < IFACE_MAX_OTHERS; k++) if (at->c->others[k].kind == WATCH_RELEASE || at->c->others[k].kind == WATCH_HOLD) return at;
		if (at->c->blocksPress) return NULL;
	}
	return NULL;
}

const ScreenItem* screen_pressable(const Screen* s, int x, int y) {
	for (int i = s->itemCount - 1; i >= 0; i--) {
		const ScreenItem* at = &s->items[i];
		if (x < at->left || y < at->top || x >= at->right || y >= at->bottom || x < at->x || y < at->y || x >= at->x + at->w || y >= at->y + at->h) continue;
		if (at->c->onPress) return at;
		if (at->c->blocksPress) return NULL;
	}
	return NULL;
}

int screen_answer(const NetClient* net, int op, int value, const char* text, int* number, char* out, size_t size) {
	int friend = net->friendState == 2 && value >= 0 && value < net->friendCount;
	int member = net->clanName && value >= 0 && value < net->clanCount;
	const NetOffer* offer = value >= 0 && value < NET_OFFERS ? &net->offers[value] : &net->offers[0];
	switch (op) {
	case 3308: *number = (net->plane & 3) << 28 | net_world_x(net) << 14 | net_world_y(net); break;
	case 3600: *number = net->friendState == 2 ? net->friendCount : net->friendState - 2; break;
	case 3601: if (friend) net_name_from_key(net->friends[value].key, out, size); break;
	case 3602: *number = friend ? net->friends[value].world : 0; break;
	case 3603: *number = friend ? net->friends[value].rank : 0; break;
	case 3609: {
		uint64_t key = net_name_key(strncmp(text, "<img=", 5) == 0 ? text + 7 : text);
		for (int i = 0; i < net->friendCount; i++) if (net->friends[i].key == key) *number = 1;
		break;
	}
	case 3610: if (friend) snprintf(out, size, "%s", net->friends[value].worldName); break;
	case 3611: if (net->clanName) net_name_from_key(net->clanName, out, size); break;
	case 3612: *number = net->clanName ? net->clanCount : 0; break;
	case 3613: if (member) net_name_from_key(net->clan[value].key, out, size); break;
	case 3614: *number = member ? net->clan[value].world : 0; break;
	case 3615: *number = member ? net->clan[value].rank : 0; break;
	case 3616: *number = net->clanMinKick; break;
	case 3618: *number = net_clan_rank(net); break;
	case 3317: *number = net_reboot_seconds(net) * 50; break;
	case 3621: *number = net->friendState == 0 ? -1 : net->ignoreCount; break;
	case 3622: if (value >= 0 && value < net->ignoreCount) net_name_from_key(net->ignores[value], out, size); break;
	case 3903: *number = offer->selling; break;
	case 3904: *number = offer->item; break;
	case 3905: *number = offer->price; break;
	case 3906: *number = offer->count; break;
	case 3907: *number = offer->done; break;
	case 3908: *number = offer->gold; break;
	case 3910: *number = offer->state == 0; break;
	case 3911: *number = offer->state == 2; break;
	case 3912: *number = offer->state == 5; break;
	case 3913: *number = offer->state == 1; break;
	case 3327: *number = net->looks[NET_SELF_ID].female != 0; break;
	case 5015: snprintf(out, size, "%s", net->looks[NET_SELF_ID].name); break;
	default: return 0;
	}
	return 1;
}

// ---- opening, closing and what the server says ----

int screen_apply(int id, const NetClient* net, long after) {
	int news = 0;
	for (int i = 0; i < net->textCount; i++) {
		const NetText* t = &net->texts[i];
		if (t->id >> 16 != id || t->version <= after) continue;
		IfaceComponent* c = cs2_component(t->id);
		if (!c) continue;
		free(c->text);
		c->text = malloc(strlen(t->text) + 1);
		if (c->text) strcpy(c->text, t->text);
		news = 1;
	}
	for (int i = 0; i < net->hideCount; i++) {
		const NetHide* h = &net->hides[i];
		if (h->id >> 16 != id || h->version <= after) continue;
		IfaceComponent* c = cs2_component(h->id);
		if (c) c->hidden = h->hidden != 0;
		news = 1;
	}
	for (int i = 0; i < net->placeCount; i++) {
		const NetPlace* p = &net->places[i];
		if (p->id >> 16 != id || p->version <= after) continue;
		IfaceComponent* c = cs2_component(p->id);
		if (!c) continue;
		c->x = p->x;
		c->y = p->y;
		c->xMode = c->yMode = 0;
		news = 1;
	}
	for (int i = 0; i < net->pictureCount; i++) {
		const NetPicture* p = &net->pictures[i];
		if (p->id >> 16 != id || p->version <= after) continue;
		IfaceComponent* c = cs2_component(p->id);
		if (!c) continue;
		news = 1;
		if (p->seqPlusOne && c->modelSeq != p->seqPlusOne - 1) {
			c->modelSeq = p->seqPlusOne - 1;
			c->seqFrame = c->seqCycle = 0;
		}
		if (p->kind == NET_PICTURE_MODEL) {
			c->itemPlusOne = 0;
			c->modelKind = MODEL_PLAIN;
			c->modelId = p->value == 65535 ? -1 : p->value;
		} else if (p->kind == NET_PICTURE_ITEM && c->if3) {
			cs2_set_item(c, p->value, 1, 0);
			c->itemAmount = p->amount;
		} else if (p->kind == NET_PICTURE_ITEM) {
			// Older interfaces are told a size here instead of an amount.
			IfaceComponent turned = {0};
			cs2_set_item(&turned, p->value, 1, 0);
			c->modelKind = p->value < 0 ? 0 : MODEL_ITEM;
			c->modelId = p->value;
			c->modelPitch = turned.modelPitch;
			c->modelYaw = turned.modelYaw;
			c->modelZoom = p->amount > 0 ? turned.modelZoom * 100 / p->amount : turned.modelZoom;
		}
		if (p->zoom > 0) {
			c->modelZoom = p->zoom;
			c->modelPitch = p->pitch;
			c->modelYaw = p->yaw;
		}
	}
	if (net->headKind != NET_HEAD_NONE && net->headComponent >> 16 == id) {
		IfaceComponent* c = cs2_component(net->headComponent);
		int kind = net->headKind == NET_HEAD_NPC ? MODEL_NPC_HEAD : MODEL_SELF_HEAD, npc = net->headKind == NET_HEAD_NPC ? net->headNpc : -1;
		if (c && (c->modelKind != kind || c->modelId != npc)) {
			c->itemPlusOne = 0;
			c->modelKind = kind;
			c->modelId = npc;
			news = 1;
		}
	}
	return news;
}

int screen_text_width(const GameFont* font, const char* text, int width) {
	const char *starts[MAX_LINES], *ends[MAX_LINES];
	int lines = split(font, text, width, starts, ends), widest = 0;
	for (int i = 0; i < lines; i++) {
		int w = text_width(font, starts[i], ends[i]);
		if (w > widest) widest = w;
	}
	return widest;
}

static int openScreens = 0; // the models are shared, and go with the last

int screen_open_clear(Screen* s) {
	screen_close(s);
	s->pixels = malloc(sizeof(uint16_t) * CANVAS_W * CANVAS_H);
	s->cover = malloc(CANVAS_W * CANVAS_H);
	if (!s->pixels || !s->cover) {
		free(s->pixels);
		free(s->cover);
		s->pixels = NULL;
		s->cover = NULL;
		return -1;
	}
	openScreens++;
	return 0;
}

int screen_open(Screen* s, int id) {
	screen_close(s);
	memset(&s->fit, 0, sizeof(s->fit));
	if (!cs2_interface(id)) return -1;
	rowChosen = -1;
	s->pixels = malloc(sizeof(uint16_t) * CANVAS_W * CANVAS_H);
	if (!s->pixels) return -1;
	openScreens++;
	s->id = id;
	return 0;
}

void screen_close(Screen* s) {
	if (s->pixels && openScreens > 0) openScreens--;
	if (openScreens == 0) {
		for (int i = 0; i < modelCount; i++) drop_model(&models[i]);
		modelCount = 0;
	}
	free(s->pixels);
	free(s->cover);
	free(s->items);
	memset(s, 0, sizeof(*s));
	s->id = -1;
}

#include "screenfit.inc"
