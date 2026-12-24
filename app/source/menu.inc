// The action menu: a small box where the press was, on the screen that was pressed. Over the game it is part of what the
// GPU draws, so the game goes on behind it, and over the panel it is part of the panel's picture.

#define MENU_HEAD_H 16
#define MENU_TITLE "Choose Option"

typedef struct {
	int x, y, w, h, row, rows, width; // row is the height of one, and width that of the screen
} MenuBox;

static GameFont overheadFont;
static int menuVerts = 0; // what it last took of the overlay

static void putBlock(int x, int y, int length, int height, u8 r, u8 g, u8 b, int width);
static void putGlyphs(const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b, int width);

static bool menuOverGame(void) {
	return menuOpen && menuOnTop != gameOnBottom;
}

// As wide as its longest choice, whichever page is shown, so that it stays in place.
static MenuBox menuBox(void) {
	MenuBox b;
	b.width = menuOnTop ? 400 : 320;
	b.row = menuOnTop ? 16 : 20; // a stylus needs more room than a cursor
	b.rows = menuCount > MENU_VISIBLE ? MENU_VISIBLE : menuCount;
	b.w = font_width(&overheadFont, MENU_TITLE);
	for (int i = 0; i < menuCount; i++) {
		int wide = font_width(&overheadFont, menuEntries[i].label) + (menuEntries[i].kind == ENTRY_PERSON ? 14 : 0);
		if (wide > b.w) b.w = wide;
	}
	b.w += 14;
	if (b.w > b.width - 8) b.w = b.width - 8;
	b.h = MENU_HEAD_H + b.rows * b.row + 3;
	b.x = menuPointX - b.w / 2;
	b.y = menuPointY;
	if (b.x + b.w > b.width - 2) b.x = b.width - 2 - b.w;
	if (b.y + b.h > SCREEN_H - 2) b.y = SCREEN_H - 2 - b.h;
	if (b.x < 2) b.x = 2;
	if (b.y < 2) b.y = 2;
	return b;
}

static int menuHitAt(int x, int y) {
	MenuBox b = menuBox();
	if (x < b.x || y < b.y || x >= b.x + b.w || y >= b.y + b.h) return MENU_HIT_OUTSIDE;
	if (y < b.y + MENU_HEAD_H) return MENU_HIT_NOTHING;
	int row = (y - b.y - MENU_HEAD_H) / b.row, entry = menuPage * menuPageSize() + row;
	if (menuCount > MENU_VISIBLE && row == MENU_VISIBLE - 1) return MENU_HIT_MORE;
	return row < menuPageSize() && entry < menuCount ? entry : MENU_HIT_NOTHING;
}

// Without a picture to draw on, these go into the overlay.
static void menuBlock(u8* fb, int width, int x, int y, int w, int h, u8 r, u8 g, u8 b) {
	if (fb) fillRect(fb, width, x, y, w, h, r, g, b);
	else putBlock(x, y, w, h, r, g, b, width);
}

static void menuText(u8* fb, int width, const char* from, const char* to, int* x, int right, int y, u32 rgb) {
	char part[64];
	snprintf(part, sizeof(part), "%.*s", (int)(to - from), from);
	int wide = font_width(&overheadFont, part);
	for (size_t n = strlen(part); n > 0 && *x + wide > right; wide = font_width(&overheadFont, part)) part[--n] = 0;
	if (fb) drawFontText(fb, width, &overheadFont, part, *x, y, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb);
	else putGlyphs(&overheadFont, part, *x, y, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
	*x += wide;
}

static void menuDraw(u8* fb) {
	MenuBox b = menuBox();
	int width = b.width, right = b.x + b.w - 5, x = b.x + 7, down = (b.row - overheadFont.lineHeight) / 2;
	menuBlock(fb, width, b.x, b.y, b.w, b.h, 110, 90, 60);
	menuBlock(fb, width, b.x + 1, b.y + 1, b.w - 2, b.h - 2, 24, 20, 14);
	menuBlock(fb, width, b.x + 2, b.y + MENU_HEAD_H, b.w - 4, b.h - MENU_HEAD_H - 2, 62, 53, 41);
	menuText(fb, width, MENU_TITLE, MENU_TITLE + strlen(MENU_TITLE), &x, right, b.y + (MENU_HEAD_H - overheadFont.lineHeight) / 2, 0xFF981F);
	for (int i = 0; i < menuPageSize(); i++) {
		int index = menuPage * menuPageSize() + i, y = b.y + MENU_HEAD_H + i * b.row;
		if (index >= menuCount) break;
		if (index == menuSelected && !menuAtMore) menuBlock(fb, width, b.x + 2, y, b.w - 4, b.row, 110, 90, 60);
		const MenuEntry* e = &menuEntries[index];
		const char *end = e->label + strlen(e->label), *name = e->label + e->nameAt, *level = e->levelAt ? e->label + e->levelAt : end;
		x = b.x + 7;
		menuText(fb, width, e->label, name, &x, right, y + down, e->kind == ENTRY_CANCEL ? 0xFFAA78 : 0xFFFFFF);
		menuText(fb, width, name, level, &x, right, y + down, e->nameRgb);
		menuText(fb, width, level, end, &x, right, y + down, e->levelRgb);
		if (e->kind == ENTRY_PERSON) {
			x = right - 8;
			menuText(fb, width, ">", ">" + 1, &x, right + 4, y + down, 0xFFC83C);
		}
	}
	if (menuCount > MENU_VISIBLE) {
		char more[32];
		int y = b.y + MENU_HEAD_H + (MENU_VISIBLE - 1) * b.row;
		snprintf(more, sizeof(more), "More (%d/%d)", menuPage + 1, menuPageCount());
		if (menuAtMore) menuBlock(fb, width, b.x + 2, y, b.w - 4, b.row, 110, 90, 60);
		x = b.x + 7;
		menuText(fb, width, more, more + strlen(more), &x, right, y + down, 0xFFC83C);
	}
}
