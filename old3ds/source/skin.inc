// How the panel looks: the brown stone behind the original's windows, its riveted buttons, the sunken places its items
// lie in and the parchment of its chat box, all from the cache. Everything on the touch screen is made of these.

enum { SKIN_PLAIN, SKIN_LIT, SKIN_YES, SKIN_NO, SKIN_DARK };

#define SKIN_TILE_W 88
#define SKIN_TILE_H 60 // goes into the height of the screen a whole number of times
#define SKIN_PAPER_W 130
#define SKIN_PAPER_H 71

static u8 (*skinTile)[SKIN_TILE_H][3];  // by column from the bottom, as the screen is kept
static u8 (*skinPaperArt)[SKIN_PAPER_W][3];
static Sprite skinRivet, skinFlat, skinHollow, skinArrows[2];
static GameFont panelFont, overheadFont, smallFont;
static bool fontsLoaded;

static void drawCentred(u8* fb, int width, const GameFont* f, const char* text, int centre, int top, u8 r, u8 g, u8 b);
static void drawFontText(u8* fb, int width, const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b);
static void drawPlainFont(u8* fb, int width, const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b);

// Read once when going online, before the big memory pools are filled. Whatever is missing is drawn plain.
static void loadSkin(void) {
	if (skinTile || skinPaperArt) return;
	Sprite s;
	if (sprite_load(&world.cache, 297, &s) == 0) {
		if (s.innerWidth == SKIN_TILE_W && s.innerHeight == SKIN_TILE_H) skinTile = malloc(SKIN_TILE_W * SKIN_TILE_H * 3);
		if (skinTile) for (int x = 0; x < SKIN_TILE_W; x++) for (int y = 0; y < SKIN_TILE_H; y++) {
			u32 c = s.pixels[(SKIN_TILE_H - 1 - y) * SKIN_TILE_W + x];
			skinTile[x][y][0] = (u8)c;
			skinTile[x][y][1] = (u8)(c >> 8);
			skinTile[x][y][2] = (u8)(c >> 16);
		}
		sprite_free(&s);
	}
	if (sprite_load(&world.cache, 1017, &s) == 0) {
		// Kept at a quarter of its width, since all there is to see on it is a slow change of shade.
		skinPaperArt = malloc(SKIN_PAPER_H * SKIN_PAPER_W * 3);
		if (skinPaperArt) for (int y = 0; y < SKIN_PAPER_H; y++) for (int x = 0; x < SKIN_PAPER_W; x++) {
			u32 c = s.pixels[(y * s.innerHeight / SKIN_PAPER_H) * s.innerWidth + x * s.innerWidth / SKIN_PAPER_W];
			skinPaperArt[y][x][0] = (u8)c;
			skinPaperArt[y][x][1] = (u8)(c >> 8);
			skinPaperArt[y][x][2] = (u8)(c >> 16);
		}
		sprite_free(&s);
	}
	sprite_load(&world.cache, 833, &skinRivet);
	sprite_load(&world.cache, 1431, &skinFlat);
	sprite_load(&world.cache, 1454, &skinHollow);
	int arrows = js5_load_index(&world.cache, 8) == 0 ? js5_find_group(&world.cache.index[8], "scrollbar") : -1;
	for (int i = 0; i < 2 && arrows >= 0; i++) sprite_load_frame(&world.cache, arrows, i, &skinArrows[i]);
}

// The stone is laid from the corner of the screen, so that parts drawn apart still join up.
static void skinPanel(u8* fb, int width, int x, int y, int w, int h) {
	if (!skinTile) {
		fillRect(fb, width, x, y, w, h, 62, 53, 41);
		return;
	}
	int left = x < 0 ? 0 : x, right = x + w > width ? width : x + w;
	int low = SCREEN_H - (y + h), high = SCREEN_H - (y < 0 ? 0 : y);
	if (low < 0) low = 0;
	for (int px = left; px < right; px++) {
		u8* column = fb + px * SCREEN_H * 3;
		for (int at = low; at < high;) {
			int from = at % SKIN_TILE_H, take = SKIN_TILE_H - from;
			if (take > high - at) take = high - at;
			memcpy(column + at * 3, skinTile[px % SKIN_TILE_W][from], (size_t)take * 3);
			at += take;
		}
	}
}

// The parchment is stretched over the whole screen, and this draws a part of it.
static void skinPaperMix(u8* fb, int width, int x, int y, int w, int h) {
	if (!skinPaperArt) {
		fillRect(fb, width, x, y, w, h, 214, 190, 140);
		return;
	}
	// Each column of the picture is mixed from its two neighbours once, and from there on there is one step left for each pixel.
	// It comes to the same colours as mixing all four for each pixel.
	static int mixed[SKIN_PAPER_H][3];
	const int top = y < 0 ? 0 : y, end = y + h < SCREEN_H ? y + h : SCREEN_H;
	for (int px = x < 0 ? 0 : x; px < x + w && px < width; px++) {
		int sx = px * (SKIN_PAPER_W - 1) * 256 / (width - 1), ix = sx >> 8, fx = sx & 255;
		if (ix > SKIN_PAPER_W - 2) ix = SKIN_PAPER_W - 2, fx = 255;
		for (int iy = 0; iy < SKIN_PAPER_H; iy++) {
			const u8* a = skinPaperArt[iy][ix];
			for (int k = 0; k < 3; k++) mixed[iy][k] = a[k] * (256 - fx) + a[k + 3] * fx;
		}
		u8* p = fb + (px * SCREEN_H + (SCREEN_H - 1 - top)) * 3;
		for (int py = top; py < end; py++, p -= 3) {
			int sy = py * (SKIN_PAPER_H - 1) * 256 / (SCREEN_H - 1), iy = sy >> 8, fy = sy & 255;
			if (iy > SKIN_PAPER_H - 2) iy = SKIN_PAPER_H - 2, fy = 255;
			const int *a = mixed[iy], *b = mixed[iy + 1];
			p[0] = (u8)((a[0] * 256 + (b[0] - a[0]) * fy) >> 16);
			p[1] = (u8)((a[1] * 256 + (b[1] - a[1]) * fy) >> 16);
			p[2] = (u8)((a[2] * 256 + (b[2] - a[2]) * fy) >> 16);
		}
	}
}

// The whole sheet is kept once it has been made, as mixing it took 27 ms every time a conversation was drawn.
static void skinPaper(u8* fb, int width, int x, int y, int w, int h) {
	static u8* sheet = NULL;
	if (skinPaperArt && width == 320 && !sheet && (sheet = malloc(320 * SCREEN_H * 3))) skinPaperMix(sheet, 320, 0, 0, 320, SCREEN_H);
	if (!skinPaperArt || width != 320 || !sheet) {
		skinPaperMix(fb, width, x, y, w, h);
		return;
	}
	const int left = x < 0 ? 0 : x, right = x + w > width ? width : x + w, top = y < 0 ? 0 : y, end = y + h < SCREEN_H ? y + h : SCREEN_H;
	if (end <= top) return;
	for (int px = left; px < right; px++) {
		const size_t at = (size_t)(px * SCREEN_H + SCREEN_H - end) * 3;
		memcpy(fb + at, sheet + at, (size_t)(end - top) * 3);
	}
}

// How each kind is coloured, in 64ths of the art. The original's own lit stones are red.
static const u8 SKIN_TINTS[5][3] = {{64, 64, 64}, {118, 46, 40}, {52, 92, 44}, {104, 44, 38}, {40, 40, 40}};

// Draws art at any size with its edges kept as they are and its middle repeated.
static void skinSlice(u8* fb, int width, const Sprite* s, int edge, int x, int y, int w, int h, const u8* tint) {
	int sw = s->innerWidth, sh = s->innerHeight;
	int ex = edge * 2 > w ? w / 2 : edge, ey = edge * 2 > h ? h / 2 : edge;
	for (int px = 0; px < w; px++) {
		int sx = px < ex ? px : px >= w - ex ? sw - (w - px) : edge + (px - ex) % (sw - edge * 2);
		for (int py = 0; py < h; py++) {
			int sy = py < ey ? py : py >= h - ey ? sh - (h - py) : edge + (py - ey) % (sh - edge * 2);
			u32 c = s->pixels[sy * sw + sx];
			if (c >> 24 < 128) continue;
			int r = (int)(c >> 16 & 255) * tint[0] >> 6, g = (int)(c >> 8 & 255) * tint[1] >> 6, b = (int)(c & 255) * tint[2] >> 6;
			putPixel(fb, width, x + px, y + py, (u8)(r > 255 ? 255 : r), (u8)(g > 255 ? 255 : g), (u8)(b > 255 ? 255 : b));
		}
	}
}

// Something to press. Small ones have no room for the rivets.
static void skinButton(u8* fb, int width, int x, int y, int w, int h, int kind) {
	const Sprite* s = h >= 24 && w >= 24 ? &skinRivet : &skinFlat;
	if (s->pixels) {
		skinSlice(fb, width, s, s == &skinRivet ? 9 : 4, x, y, w, h, SKIN_TINTS[kind]);
		return;
	}
	const u8* t = SKIN_TINTS[kind];
	fillRect(fb, width, x, y, w, h, 110, 90, 60);
	fillRect(fb, width, x + 1, y + 1, w - 2, h - 2, (u8)(84 * t[0] >> 6), (u8)(68 * t[1] >> 6), (u8)(46 * t[2] >> 6));
}

// A sunken place, for an item or a line of a list.
static void skinCell(u8* fb, int width, int x, int y, int w, int h, int kind) {
	static const u8 CHOSEN[3] = {150, 128, 76};
	const u8* t = kind == SKIN_LIT ? CHOSEN : SKIN_TINTS[kind];
	if (skinHollow.pixels) skinSlice(fb, width, &skinHollow, 5, x, y, w, h, t);
	else fillRect(fb, width, x, y, w, h, (u8)(74 * t[0] >> 6), (u8)(63 * t[1] >> 6), (u8)(48 * t[2] >> 6));
}

// Darkens what is there, to put a line of text on.
static void skinShade(u8* fb, int width, int x, int y, int w, int h) {
	for (int px = x < 0 ? 0 : x; px < x + w && px < width; px++)
		for (int py = y < 0 ? 0 : y; py < y + h && py < SCREEN_H; py++) {
			u8* p = fb + (px * SCREEN_H + (SCREEN_H - 1 - py)) * 3;
			for (int k = 0; k < 3; k++) p[k] = (u8)(p[k] * 2 / 5);
		}
}

// The groove under the head of a page.
static void skinRule(u8* fb, int width, int y) {
	fillRect(fb, width, 0, y, width, 1, 24, 20, 14);
	fillRect(fb, width, 0, y + 1, width, 1, 108, 98, 74);
}

static int textWidth(const char* text) {
	return fontsLoaded ? font_width(&panelFont, text) : (int)strlen(text) * 8;
}

// How many letters go on a line, breaking at a space. The text need not end with a zero.
static int textFits(const char* text, int length, int room, int most) {
	int wide = 0, n = 0, space = 0;
	while (n < length && n < most) {
		wide += fontsLoaded ? panelFont.advance[(u8)text[n]] : 8;
		if (wide > room) break;
		if (text[n] == ' ') space = n;
		n++;
	}
	if (n == length) return n;
	if (text[n] == ' ') return n;
	return space > 0 ? space : n > 0 ? n : 1;
}

// Bright letters have the original's shadow. Dark ones are for parchment, where it has none. y is the top of the letters.
static void drawText(u8* fb, int width, int x, int y, const char* text, u8 r, u8 g, u8 b) {
	if (!fontsLoaded) drawSystemText(fb, width, x, y, text, r, g, b);
	else if (r > 150 || g > 150 || b > 180) drawFontText(fb, width, &panelFont, text, x, y - 3, r, g, b);
	else drawPlainFont(fb, width, &panelFont, text, x, y - 3, r, g, b);
}

static void drawHeading(u8* fb, int width, int x, int y, const char* text) {
	if (fontsLoaded) drawFontText(fb, width, &overheadFont, text, x, y - 3, 255, 152, 31);
	else drawSystemText(fb, width, x, y, text, 255, 152, 31);
}

static void drawHeadingMiddle(u8* fb, int width, int y, const char* text) {
	drawHeading(fb, width, (width - (fontsLoaded ? font_width(&overheadFont, text) : (int)strlen(text) * 8)) / 2, y, text);
}

// ---- pictures on buttons ----

// The game's own picture for what a button does, by the word on it. A word that ends in a colon is only the start of one.
static const struct { const char* label; s16 sprite; } SKIN_ICONS[] = {
	{"Close", 1202}, {"Hide", 1202}, {"Decline", 1203}, {"Cancel", 1203}, {"Abort", 1203}, {"Clear", 1203}, {"Accept", 1584}, {"Confirm", 1584},
	{"Map", 1408}, {"World Map", 1408}, {"Controls", 907}, {"Chat", 664}, {"Run", 670}, {"Swap", 1391}, {"Back", 1147}, {"Find", 1423}, {"Search", 1423},
	{"Say", 662}, {"Quick", 664}, {"Private", 1083}, {"Message", 1083}, {"Report", 937}, {"Public", 664}, {"Clan", 1241},
	{"Add", 1435}, {"Add Name", 1435}, {"Delete", 1165}, {"Join", 1241}, {"Leave", 906}, {"Setup", 907}, {"Kick", 940}, {"LootShare", 1084},
	{"Effects:", 662}, {"Split chat:", 664}, {"Accept aid:", 665}, {"Log Out", 906}, {"House", 676}, {"Graphics", 1392}, {"Audio", 661},
	{"Stats", 898}, {"On death", 439}, {"Loop", 1180}, {"Bag", 900}, {"Worn", 901}, {"Bank", 1084}, {"Shop", 1084}, {"Notes", 1427},
	{"Deposit", 1429}, {"Insert", 1425}, {"Take all", 1168}, {"Familiar", 1242}, {"Buy", 1084}, {"Sell", 1069}, {"Collect", 1168}, {"Items", 900},
};
#define SKIN_ICON_COUNT ((int)(sizeof(SKIN_ICONS) / sizeof(SKIN_ICONS[0])))
#define SKIN_ICON_KINDS 48
static struct { int id; Sprite sprite; } skinIconArt[SKIN_ICON_KINDS]; // read as they are first needed
static int skinIconArtCount;

static const Sprite* skinIconFind(const char* label) {
	if (!skinTile) return NULL; // not online yet
	for (int i = 0; i < SKIN_ICON_COUNT; i++) {
		size_t n = strlen(SKIN_ICONS[i].label);
		if (SKIN_ICONS[i].label[n - 1] == ':' ? strncmp(label, SKIN_ICONS[i].label, n) != 0 : strcmp(label, SKIN_ICONS[i].label) != 0) continue;
		int id = SKIN_ICONS[i].sprite;
		for (int k = 0; k < skinIconArtCount; k++) if (skinIconArt[k].id == id) return skinIconArt[k].sprite.pixels ? &skinIconArt[k].sprite : NULL;
		if (skinIconArtCount >= SKIN_ICON_KINDS) return NULL;
		int k = skinIconArtCount++;
		skinIconArt[k].id = id;
		if (sprite_load(&world.cache, id, &skinIconArt[k].sprite) != 0) memset(&skinIconArt[k].sprite, 0, sizeof(Sprite));
		return skinIconArt[k].sprite.pixels ? &skinIconArt[k].sprite : NULL;
	}
	return NULL;
}

static void skinIconSize(const Sprite* s, int most, int* w, int* h) {
	*w = s->innerWidth;
	*h = s->innerHeight;
	int longest = *w > *h ? *w : *h;
	if (longest <= most) return;
	*w = (*w * most + longest / 2) / longest;
	*h = (*h * most + longest / 2) / longest;
	if (*w < 1) *w = 1;
	if (*h < 1) *h = 1;
}

// Shrunk by mixing everything under each dot, so that thin lines stay.
static void skinIconDraw(u8* fb, int width, const Sprite* s, int x, int y, int w, int h) {
	for (int px = 0; px < w; px++) for (int py = 0; py < h; py++) {
		int x0 = px * s->innerWidth / w, x1 = (px + 1) * s->innerWidth / w, y0 = py * s->innerHeight / h, y1 = (py + 1) * s->innerHeight / h;
		int r = 0, g = 0, b = 0, a = 0, n = 0, dx = x + px, dy = y + py;
		for (int sx = x0; sx < x1; sx++) for (int sy = y0; sy < y1; sy++) {
			u32 c = s->pixels[sy * s->innerWidth + sx];
			int alpha = (int)(c >> 24);
			r += (int)(c >> 16 & 255) * alpha;
			g += (int)(c >> 8 & 255) * alpha;
			b += (int)(c & 255) * alpha;
			a += alpha;
			n++;
		}
		if (!a || dx < 0 || dy < 0 || dx >= width || dy >= SCREEN_H) continue;
		int cover = a / n;
		u8* p = fb + (dx * SCREEN_H + (SCREEN_H - 1 - dy)) * 3;
		p[2] = (u8)((r / a * cover + p[2] * (255 - cover)) / 255);
		p[1] = (u8)((g / a * cover + p[1] * (255 - cover)) / 255);
		p[0] = (u8)((b / a * cover + p[0] * (255 - cover)) / 255);
	}
}

// A button's words with its picture: above them where it is as tall as it is wide, and otherwise beside them. An X needs
// no words. icon is the word to find the picture by, for buttons that say something else.
static void skinLabel(u8* fb, int width, int x, int y, int w, int h, const char* icon, const char* label, u8 r, u8 g, u8 b) {
	const Sprite* s = skinIconFind(icon);
	if (s && h < 24 && strcmp(icon, "Swap") == 0) s = skinIconFind("Insert"); // of items, not screens
	int iw = 0, ih = 0, tw = textWidth(label);
	bool narrow = false;
	if (s && h >= 32 && w < 60) {
		skinIconSize(s, h - 15, &iw, &ih);
		skinIconDraw(fb, width, s, x + (w - iw) / 2, y + 3 + (h - 15 - ih) / 2, iw, ih);
		if (fontsLoaded) drawCentred(fb, width, &smallFont, label, x + w / 2, y + h - 12, r, g, b);
		return;
	}
	if (s) skinIconSize(s, h - 4 > 26 ? 26 : h - 4, &iw, &ih);
	if (s && (strcmp(label, "Close") == 0 || strcmp(label, "Hide") == 0)) tw = 0;
	int gap = tw && iw ? 4 : 0;
	if (iw && iw + gap + tw > w - 8) {
		if (w - 8 - gap - tw < 14 && fontsLoaded) {
			narrow = true;
			tw = font_width(&smallFont, label);
		}
		int room = w - 8 - gap - tw; // a smaller picture is better than none
		if (room > iw && room > ih) room = iw > ih ? iw : ih;
		if (room >= 10) skinIconSize(s, room, &iw, &ih);
		else iw = gap = 0;
	}
	int left = x + (w - iw - gap - tw) / 2;
	if (iw) skinIconDraw(fb, width, s, left, y + (h - ih) / 2, iw, ih);
	if (tw && narrow) drawFontText(fb, width, &smallFont, label, left + iw + gap, y + (h - 8) / 2 - 1, r, g, b);
	else if (tw) drawText(fb, width, left + iw + gap, y + (h - 8) / 2, label, r, g, b);
}

static void skinIconMiddle(u8* fb, int width, int x, int y, int w, int h, const char* icon) {
	const Sprite* s = skinIconFind(icon);
	int iw, ih;
	if (!s) {
		drawText(fb, width, x + (w - textWidth(icon)) / 2, y + (h - 8) / 2, icon, 255, 255, 255);
		return;
	}
	skinIconSize(s, h - 6 > 26 ? 26 : h - 6, &iw, &ih);
	skinIconDraw(fb, width, s, x + (w - iw) / 2, y + (h - ih) / 2, iw, ih);
}
