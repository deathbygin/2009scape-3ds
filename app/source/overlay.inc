// Text on the game screen: recent messages in the corner and chat above heads. The game shader has no textures,
// so each letter goes out as small rectangles, one per run of pixels. Nothing is built when there is no text.

#define OVERLAY_VERTS 12000
#define BAR_VERTS 1200        // kept for the status bar, and more than it ever takes
#define METRO_VERTS 400       // and for the metronome
#define OVERLAY_ROWS 4        // the most message rows shown at once
#define OVERLAY_SHOW_MS 5000
#define OVERHEAD_SHOW_MS 3000 // 150 of the client's 20 ms ticks
#define OVERHEAD_LIMIT 12
#define OVERHEAD_LINES 3
#define OVERLAY_MAX_WIDTH 300
#define OVERLAY_TEXT_WIDTH 272 // leaves room for the Swap button beside it
#define HIT_SHOW_MS 1400  // 70 ticks of the client
#define BAR_SHOW_MS 6000  // 300 ticks
#define HIT_KINDS 8
#define SPRITE_RUN_MAX 1024

typedef struct {
	char text[NET_CHAT_TEXT + 32];
	u8 r, g, b;
	u32 until;
	bool friends; // a message between friends
} OverlayRow;

static GameFont smallFont, overheadFont, panelFont;
static bool fontsLoaded;
static u8* overlayBuffer = NULL;
static int overlayFrame, overlayVerts, overlayMost = OVERLAY_VERTS;
static u8* overlayOut;
static OverlayRow overlayRows[OVERLAY_ROWS]; // oldest first
static int overlayRowCount;
static long overlaySeen;

#define HEAD_ICONS 32
#define CROSS_FRAMES 8
#define CROSS_FRAME_MS 100
static RunSprite hitMarks[HIT_KINDS], hitBars[2], crownIcons[2], crossMarks[CROSS_FRAMES];
static RunSprite skullIcons[HEAD_ICONS], prayerIcons[HEAD_ICONS]; // read when first seen

static void makeRuns(int group, int frame, RunSprite* out) {
	Sprite s;
	out->count = 0;
	if (group < 0 || sprite_load_frame(&world.cache, group, frame, &s) != 0) return;
	out->runs = malloc(sizeof(SpriteRun) * SPRITE_RUN_MAX);
	out->width = s.width;
	out->height = s.height;
	for (int y = 0; out->runs && y < s.innerHeight; y++) {
		int x = 0;
		while (x < s.innerWidth && out->count < SPRITE_RUN_MAX) {
			u32 p = s.pixels[y * s.innerWidth + x];
			if ((p >> 24) < 128) {
				x++;
				continue;
			}
			int start = x;
			// Close shades are merged, which looks the same at this size and halves the work.
			while (x < s.innerWidth && (s.pixels[y * s.innerWidth + x] >> 24) >= 128 && ((s.pixels[y * s.innerWidth + x] ^ p) & 0xF0F0F0) == 0) x++;
			out->runs[out->count++] = (SpriteRun){(int8_t)(s.xOffset + start), (int8_t)(s.yOffset + y), (uint8_t)(x - start), (u8)(p >> 16), (u8)(p >> 8), (u8)p};
		}
	}
	if (out->runs && out->count) {
		SpriteRun* fitted = realloc(out->runs, sizeof(SpriteRun) * (size_t)out->count);
		if (fitted) out->runs = fitted;
	}
	sprite_free(&s);
}

static void loadHitSprites(void) {
	if (js5_load_index(&world.cache, 8) != 0) return;
	int marks = js5_find_group(&world.cache.index[8], "hitmarks"), bars = js5_find_group(&world.cache.index[8], "hitbar_default");
	for (int i = 0; i < HIT_KINDS; i++) makeRuns(marks, i, &hitMarks[i]);
	for (int i = 0; i < 2; i++) makeRuns(bars, i, &hitBars[i]);
	int crowns = js5_find_group(&world.cache.index[8], "name_icons"), crosses = js5_find_group(&world.cache.index[8], "cross");
	for (int i = 0; i < 2; i++) makeRuns(crowns, i, &crownIcons[i]);
	for (int i = 0; i < CROSS_FRAMES; i++) makeRuns(crosses, i, &crossMarks[i]);
}

static RunSprite* crownSprite(int letter) {
	return letter == 1 || letter == 2 ? &crownIcons[letter - 1] : NULL;
}

static void makeOverlayBlocks(void);

static void loadFonts(void) {
	overlayRowCount = 0;
	overlaySeen = 0;
	if (fontsLoaded) return;
	loadHitSprites();
	fontsLoaded = font_load(&world.cache, "p11_full", &smallFont) == 0 && font_load(&world.cache, "b12_full", &overheadFont) == 0 && font_load(&world.cache, "p12_full", &panelFont) == 0;
	for (int i = 0; i < 2; i++) smallFont.advance[i + 1] = (u8)crownIcons[i].width;
	for (int i = 0; i < 2; i++) panelFont.advance[i + 1] = (u8)crownIcons[i].width;
	smallFont.advance[CROWN_ROOM] = panelFont.advance[CROWN_ROOM] = 1;
	if (fontsLoaded) makeOverlayBlocks();
}

static bool overlayFriends; // what the rows being added are

static void addOverlayRow(const char* text, u8 r, u8 g, u8 b, u32 until) {
	if (overlayRowCount == OVERLAY_ROWS) {
		memmove(&overlayRows[0], &overlayRows[1], sizeof(OverlayRow) * (OVERLAY_ROWS - 1));
		overlayRowCount--;
	}
	OverlayRow* row = &overlayRows[overlayRowCount++];
	snprintf(row->text, sizeof(row->text), "%s", text);
	row->r = r;
	row->g = g;
	row->b = b;
	row->until = until;
	row->friends = overlayFriends;
}

// Long messages take more than one row, breaking at a space.
static void addOverlayText(const char* text, u8 r, u8 g, u8 b, u32 until) {
	char row[NET_CHAT_TEXT + 32];
	int length = 0, lastSpace = -1, width = 0;
	const char* start = text;
	if (!fontsLoaded) return;
	for (const char* at = text; *at; at++) {
		if (*at == ' ') lastSpace = length;
		width += smallFont.advance[(u8)*at];
		length++;
		if (width <= OVERLAY_TEXT_WIDTH) continue;
		int take = lastSpace > 0 ? lastSpace : length - 1;
		snprintf(row, sizeof(row), "%.*s", take, start);
		addOverlayRow(row, r, g, b, until);
		start += take;
		while (*start == ' ') start++;
		at = start - 1;
		length = 0;
		lastSpace = -1;
		width = 0;
	}
	if (*start) addOverlayRow(start, r, g, b, until);
}

// Takes in whatever arrived since the last frame. Rows past their time go, oldest first.
static void updateOverlay(void) {
	u32 now = (u32)nowMs();
	long first = overlaySeen;
	if (net.chatVersion - first > OVERLAY_ROWS) first = net.chatVersion - OVERLAY_ROWS;
	for (long i = first; i < net.chatVersion; i++) {
		const NetChat* line = &net.chat[i % NET_CHAT_LINES];
		char plain[NET_CHAT_TEXT], text[NET_CHAT_TEXT + 32];
		u8 r, g, b;
		if (!net_chat_shown(&net, line) || (chatSplit() && chatPrivate(line))) continue;
		chatLineText(line, plain, sizeof(plain), text, sizeof(text), &r, &g, &b);
		overlayFriends = chatPrivate(line);
		addOverlayText(text, r, g, b, now + OVERLAY_SHOW_MS);
	}
	overlaySeen = net.chatVersion;
	// Those already here move to their own place as soon as they are set apart.
	if (chatSplit()) for (int i = overlayRowCount - 1; i >= 0; i--) {
		if (!overlayRows[i].friends) continue;
		overlayRowCount--;
		memmove(&overlayRows[i], &overlayRows[i + 1], sizeof(OverlayRow) * (size_t)(overlayRowCount - i));
	}
	while (overlayRowCount > 0 && (s32)(overlayRows[0].until - now) <= 0) {
		memmove(&overlayRows[0], &overlayRows[1], sizeof(OverlayRow) * (OVERLAY_ROWS - 1));
		overlayRowCount--;
	}
}

// Nothing is drawn outside this, for the speech that rolls past.
static int clipLeft = 0, clipRight = 400, clipTop = 0, clipBottom = SCREEN_H;

static void clipTo(int left, int top, int right, int bottom) {
	clipLeft = left > 0 ? left : 0;
	clipTop = top;
	clipRight = right;
	clipBottom = bottom;
}

static void clipNone(void) {
	clipTo(0, 0, 400, SCREEN_H);
}

static u8 overlaySolid = 255;

static void putGroundNames(int width); // in pluginground.inc
static void putPlayerNames(int width); // in pluginnames.inc
static void putTileTexts(int width); // in tilepage.inc

static void putBlock(int x, int y, int length, int height, u8 r, u8 g, u8 b, int width) {
	int bottom = y + height, right = x + length;
	if (y < clipTop) y = clipTop;
	if (bottom > clipBottom) bottom = clipBottom;
	if (y < 0) y = 0;
	if (bottom > SCREEN_H) bottom = SCREEN_H;
	if (bottom <= y || overlayVerts + 6 > overlayMost) return;
	if (x < clipLeft) x = clipLeft;
	if (right > clipRight) right = clipRight;
	if (right > width) right = width;
	if (right <= x) return;
	const s16 corners[6][2] = {{(s16)x, (s16)y}, {(s16)right, (s16)y}, {(s16)x, (s16)bottom}, {(s16)right, (s16)y}, {(s16)right, (s16)bottom}, {(s16)x, (s16)bottom}};
	for (int i = 0; i < 6; i++) {
		s16 p[4] = {corners[i][0], corners[i][1], 0, 0};
		u8* out = overlayOut + (overlayVerts + i) * VERT_SIZE;
		memcpy(out, p, 8);
		out[8] = r;
		out[9] = g;
		out[10] = b;
		out[11] = overlaySolid;
	}
	overlayVerts += 6;
}

static void putRun(int x, int y, int length, u8 r, u8 g, u8 b, int width) {
	putBlock(x, y, length, 1, r, g, b, width);
}

// The letters of the two fonts used here, with rows that are the same joined into one block. It takes far less to draw.
typedef struct {
	u32 first[257];
	struct { s8 x, y; u8 length, height; } *blocks;
} BlockFont;

static int overlayHintVerts = 0; // what the last one took
static BlockFont smallBlocks, overheadBlocks;

static void makeBlocks(const GameFont* f, BlockFont* out) {
	u32 count = 0;
	out->blocks = malloc(sizeof(*out->blocks) * (f->first[256] + 1));
	if (!out->blocks) return;
	for (int c = 0; c < 256; c++) {
		out->first[c] = count;
		for (u32 i = f->first[c]; i < f->first[c + 1]; i++) {
			const FontRun* run = &f->runs[i];
			u32 k = out->first[c];
			while (k < count && !(out->blocks[k].x == run->x && out->blocks[k].length == run->length && out->blocks[k].y + out->blocks[k].height == run->y)) k++;
			if (k < count) {
				out->blocks[k].height++;
				continue;
			}
			out->blocks[count].x = run->x;
			out->blocks[count].y = run->y;
			out->blocks[count].length = run->length;
			out->blocks[count++].height = 1;
		}
	}
	out->first[256] = count;
}

static void makeOverlayBlocks(void) {
	makeBlocks(&smallFont, &smallBlocks);
	makeBlocks(&overheadFont, &overheadBlocks);
}

static void putSpriteRuns(const RunSprite* s, int x, int y, int clip, int width);

static void putGlyphs(const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b, int width) {
	for (; *text; text++) {
		u8 c = (u8)*text;
		const RunSprite* crown = f == &smallFont ? crownSprite(c) : NULL;
		if (crown) {
			if (r | g | b) putSpriteRuns(crown, x, top + f->lineHeight - crown->height, 127, width); // not for the shadow
			x += f->advance[c];
			continue;
		}
		const BlockFont* blocks = f == &smallFont ? &smallBlocks : f == &overheadFont ? &overheadBlocks : NULL;
		if (blocks && blocks->blocks) {
			for (u32 i = blocks->first[c]; i < blocks->first[c + 1]; i++) putBlock(x + blocks->blocks[i].x, top + blocks->blocks[i].y, blocks->blocks[i].length, blocks->blocks[i].height, r, g, b, width);
		} else for (u32 i = f->first[c]; i < f->first[c + 1]; i++) putRun(x + f->runs[i].x, top + f->runs[i].y, f->runs[i].length, r, g, b, width);
		x += f->advance[c];
	}
}

// The black copy behind keeps text readable on any scenery, as in the original.
static void putText(const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b, int width) {
	putGlyphs(f, text, x + 1, top + 1, 0, 0, 0, width);
	putGlyphs(f, text, x, top, r, g, b, width);
}

// Where a point above an entity's feet lands on the screen.
static bool projectAbove(const NetNpc* n, float top, int width, int* sx, int* sy) {
	CameraBasis c = cameraBasis(width);
	float dx = n->viewX - c.eyeX, dz = -n->viewY - c.eyeZ;
	float dy = standHeight(net.plane, n->viewX, n->viewY) + top - c.eyeY;
	float depth = dx * c.fX + dy * c.fY + dz * c.fZ;
	if (depth <= 0.5f) return false;
	float across = dx * c.rX + dz * c.rZ, upward = dx * c.uX + dy * c.uY + dz * c.uZ;
	*sx = (int)((across / (depth * c.tanH) + 1.0f) * 0.5f * width);
	*sy = (int)((1.0f - upward / (depth * c.tanV)) * 0.5f * SCREEN_H);
	return *sx > -60 && *sx < width + 60 && *sy > -20 && *sy < SCREEN_H;
}

static bool projectHead(const NetNpc* n, int width, int* sx, int* sy) {
	return projectAbove(n, (n->hasModel ? npcModelTop(n->modelKey) : 200) / 128.0f + 0.1f, width, sx, sy);
}

static void putSpriteRuns(const RunSprite* s, int x, int y, int clip, int width) {
	for (int i = 0; i < s->count; i++) {
		const SpriteRun* r = &s->runs[i];
		int length = r->length;
		if (r->x >= clip) continue;
		if (r->x + length > clip) length = clip - r->x;
		putRun(x + r->x, y + r->y, length, r->r, r->g, r->b, width);
	}
}

// Takes in new hits, as PathingEntity.addHit does: each needs a free slot of the four, or it goes unseen.
static void acceptHits(NetNpc* n, u32 now) {
	for (int i = 0; i < n->newHitCount; i++) {
		for (int slot = 0; slot < 4; slot++) {
			if ((s32)(n->hitUntil[slot] - now) > 0) continue;
			n->hitDamage[slot] = n->newHitDamage[i];
			n->hitType[slot] = n->newHitType[i];
			n->hitUntil[slot] = now + HIT_SHOW_MS;
			break;
		}
	}
	n->newHitCount = 0;
	if (n->barNew) {
		n->barNew = 0;
		n->barUntil = now + BAR_SHOW_MS;
	}
}

// How high the things over someone's head are, in game units.
static int headTop(const NetNpc* n, const NpcDef* d) {
	return d && d->iconHeight != -1 ? d->iconHeight : n->hasModel ? npcModelTop(n->modelKey) : 200;
}

// A few NPCs have a health bar of their own. The last one seen is kept.
static const RunSprite* barsOf(const NpcDef* d) {
	static RunSprite own[2];
	static int ownId = -1;
	if (!d || d->hitBar == -1) return hitBars;
	if (d->hitBar != ownId) {
		for (int i = 0; i < 2; i++) {
			free(own[i].runs);
			memset(&own[i], 0, sizeof(own[i]));
			makeRuns(d->hitBar, i, &own[i]);
		}
		ownId = d->hitBar;
	}
	return own[0].count && own[1].count ? own : hitBars;
}

static const RunSprite* headIcon(const char* name, RunSprite* list, int index) {
	if (index < 0 || index >= HEAD_ICONS) return NULL;
	if (!list[index].runs) makeRuns(js5_find_group(&world.cache.index[8], name), index, &list[index]);
	return list[index].count ? &list[index] : NULL;
}

// The skull, and above it what the prayer protects from. NPCs can have the latter too.
static void putHeadIcons(const NetNpc* n, const NpcDef* d, int skull, int prayer, int width) {
	const RunSprite *s = headIcon("headicons_pk", skullIcons, skull), *p = headIcon("headicons_prayer", prayerIcons, prayer);
	int x, y;
	if ((!s && !p) || !n->placed || !projectAbove(n, (headTop(n, d) + 15) / 128.0f, width, &x, &y)) return;
	if (s) {
		putSpriteRuns(s, x - 12, y - 30, 255, width);
		y -= 25;
	}
	if (p) putSpriteRuns(p, x - 12, y - 30, 255, width);
}

// The health bar over the head, and the splats on the body in the original's four places.
static void putHits(NetNpc* n, const NpcDef* d, u32 now, int width) {
	acceptHits(n, now);
	if (!n->placed) return;
	int height = headTop(n, d), x, y;
	const RunSprite* bars = barsOf(d);
	if ((s32)(n->barUntil - now) > 0 && bars[0].count && projectAbove(n, (height + 10 + bars[0].height) / 128.0f, width, &x, &y)) {
		int left = x - bars[0].width / 2, top = y - 3;
		putSpriteRuns(&bars[0], left, top, bars[0].width, width);
		putSpriteRuns(&bars[1], left, top, bars[0].width * n->bar / 255, width);
	}
	if (!projectAbove(n, height / 2 / 128.0f, width, &x, &y)) return;
	for (int slot = 0; slot < 4; slot++) {
		if ((s32)(n->hitUntil[slot] - now) <= 0) continue;
		int hx = x + (slot == 2 ? -15 : slot == 3 ? 15 : 0), hy = y - (slot == 1 ? 20 : slot >= 2 ? 10 : 0);
		int kind = n->hitType[slot] < HIT_KINDS ? n->hitType[slot] : 0;
		putSpriteRuns(&hitMarks[kind], hx - 12, hy - 12, 255, width);
		char text[8];
		snprintf(text, sizeof(text), "%d", n->hitDamage[slot]);
		putText(&smallFont, text, hx - 1 - font_width(&smallFont, text) / 2, hy + 3 - smallFont.lineHeight, 255, 255, 255, width);
	}
}

// Font.renderWave and the others: each letter goes its own way. t counts from when it was said, and tick on for ever.
static void putMoving(const GameFont* f, const char* text, int x, int top, u32 rgb, int effect, int t, int tick, int width) {
	float strength = 7.0f - t / 8.0f;
	if (strength < 0) strength = 0;
	for (int i = 0; text[i]; i++) {
		char letter[2] = {text[i], 0};
		int dx = 0, dy = 0;
		if (effect == 1) dy = (int)(sinf(i / 2.0f + tick / 5.0f) * 5.0f);
		else if (effect == 2) {
			dx = (int)(sinf(i / 5.0f + tick / 5.0f) * 5.0f);
			dy = (int)(sinf(i / 3.0f + tick / 5.0f) * 5.0f);
		} else if (effect == 3) dy = (int)(sinf(i / 1.5f + tick) * strength);
		if (text[i] != ' ') putText(f, letter, x + dx, top + dy, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
		x += f->advance[(u8)text[i]];
	}
}

// OverheadChat: six plain colours, three that flash and three that fade from one to the next.
static u32 speechColour(int colour, int t, int tick) {
	static const u32 PLAIN[6] = {0xFFFF00, 0xFF0000, 0x00FF00, 0x00FFFF, 0xFF00FF, 0xFFFFFF};
	if (colour < 6) return PLAIN[colour];
	bool late = tick % 20 >= 10;
	if (colour == 6) return late ? 0xFFFF00 : 0xFF0000;
	if (colour == 7) return late ? 0x00FFFF : 0x0000FF;
	if (colour == 8) return late ? 0x80FF80 : 0x00B000;
	if (colour == 9) return (u32)(t < 50 ? t * 1280 + 0xFF0000 : t < 100 ? 0xFFFF00 + 16384000 - t * 327680 : t * 5 + 0x00FF00 - 500);
	if (colour == 10) return (u32)(t < 50 ? t * 5 + 0xFF0000 : t < 100 ? 0xFF00FF - (t - 50) * 327680 : t * 327680 + 255 + 500 - t * 5 - 32768000);
	if (colour == 11) return (u32)(t < 50 ? 0xFFFFFF - t * 327685 : t < 100 ? t * 327685 + 0x00FF00 - 16384250 : 0xFFFFFF + 32768000 - t * 327680);
	return PLAIN[0];
}

// Where speech is already, so that what comes later goes above it. The first to be placed stay where they are.
#define NAMES_MOST 8 // of players, by the plugin, which speech keeps clear of as well
#define SPEECH_PLACES (OVERHEAD_LIMIT + NAMES_MOST)
static struct { int x, half, bottom, height; } speechAt[SPEECH_PLACES];
static int speechCount, speechMoved; // moved is for the self-test

static int placeSpeech(int x, int half, int bottom, int height) {
	int from = bottom;
	for (bool again = true; again;) {
		again = false;
		for (int i = 0; i < speechCount; i++) {
			int top = speechAt[i].bottom - speechAt[i].height;
			if (top >= bottom + 2 || bottom - height >= speechAt[i].bottom + 2 || top >= bottom) continue;
			if (x - half >= speechAt[i].x + speechAt[i].half || speechAt[i].x - speechAt[i].half >= x + half) continue;
			bottom = top;
			again = true;
		}
	}
	if (bottom != from) speechMoved++;
	if (speechCount < SPEECH_PLACES) {
		speechAt[speechCount].x = x;
		speechAt[speechCount].half = half;
		speechAt[speechCount].height = height;
		speechAt[speechCount++].bottom = bottom;
	}
	return bottom;
}

static int putOverhead(NetNpc* n, u32 now, int width, int shown) {
	if (n->overheadNew) {
		n->overheadNew = 0;
		n->overheadUntil = now + OVERHEAD_SHOW_MS;
	}
	// Of players only those who are heard, or whose talk is only kept out of the list.
	if ((n < net.npcs || n >= net.npcs + NET_MAX_NPCS) && !net_overhead_shown(&net, net.looks[n == &net.self ? NET_SELF_ID : n->index].name)) return shown;
	if (shown >= OVERHEAD_LIMIT || !n->overhead[0] || !n->placed || (s32)(n->overheadUntil - now) <= 0) return shown;
	int x, y;
	if (!projectHead(n, width, &x, &y)) return shown;
	// Options can turn all of it off.
	bool plain = net.varps[171] != 0;
	int t = (int)(OVERHEAD_SHOW_MS - (n->overheadUntil - now)) / 20, tick = (int)(now / 20), effect = plain ? 0 : n->overheadEffect;
	if (t < 0) t = 0;
	if (t > 149) t = 149;
	u32 rgb = plain ? 0xFFFF00 : speechColour(n->overheadColour, t, tick);
	if (effect == 4) {
		// Rolls past from right to left, on one line however long it is.
		int textWidth = font_width(&overheadFont, n->overhead);
		y = placeSpeech(x, 50, y, overheadFont.lineHeight + 1);
		clipTo(x - 50, 0, x + 50, SCREEN_H);
		putText(&overheadFont, n->overhead, x + 50 - t * (textWidth + 100) / 150, y - overheadFont.lineHeight - 1, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
		clipNone();
		return shown + 1;
	}
	// The original's window is wider than these screens, so long lines stack upwards from the head.
	char lines[OVERHEAD_LINES][sizeof(n->overhead)];
	int count = 0, length = 0, lastSpace = -1, lineWidth = 0;
	const char* start = n->overhead;
	for (const char* at = start; *at && count < OVERHEAD_LINES - 1; at++) {
		if (*at == ' ') lastSpace = length;
		lineWidth += overheadFont.advance[(u8)*at];
		length++;
		if (lineWidth <= width - 8) continue;
		int take = lastSpace > 0 ? lastSpace : length - 1;
		snprintf(lines[count++], sizeof(lines[0]), "%.*s", take, start);
		start += take;
		while (*start == ' ') start++;
		at = start - 1;
		length = 0;
		lastSpace = -1;
		lineWidth = 0;
	}
	snprintf(lines[count++], sizeof(lines[0]), "%s", start);
	int widest = 0;
	for (int i = 0; i < count; i++) {
		int size = font_width(&overheadFont, lines[i]);
		if (size > widest) widest = size;
	}
	int middle = x + widest / 2 > width - 2 ? width - 2 - widest / 2 : x;
	if (middle - widest / 2 < 2) middle = 2 + widest / 2;
	y = placeSpeech(middle, widest / 2, y, count * (overheadFont.lineHeight + 1));
	if (effect == 5) {
		// Comes down from behind an edge, and leaves downwards behind another.
		clipTo(0, y - count * (overheadFont.lineHeight + 1), width, y + 5);
		y += t < 25 ? t - 25 : t > 125 ? t - 125 : 0;
	}
	for (int i = 0; i < count; i++) {
		int textWidth = font_width(&overheadFont, lines[i]), left = x - textWidth / 2;
		if (left + textWidth > width - 2) left = width - 2 - textWidth;
		if (left < 2) left = 2;
		int top = y - (count - i) * (overheadFont.lineHeight + 1);
		if (effect >= 1 && effect <= 3) putMoving(&overheadFont, lines[i], left, top, rgb, effect, t, tick, width);
		else putText(&overheadFont, lines[i], left, top, (u8)(rgb >> 16), (u8)(rgb >> 8), (u8)rgb, width);
	}
	clipNone();
	return shown + 1;
}

static void putHints(int width);

#define SPLIT_ROWS 5
#define SPLIT_VERTS 7000 // the most they may take, so that there is room for everything else

// The button that swaps the screens, small and see-through in a bottom corner of the game: the right one, or the left one
// for Leftpaw. What is written at the foot of the game keeps clear of it.
#define GAME_SWAP_W 30
#define GAME_SWAP_H 22
#define GAME_SWAP_AROUND 5 // a press this near still counts
#define GAME_SWAP_ROOM (GAME_SWAP_W + 6)
static struct { bool shown; int x, y; } swapSpot;

static bool swapWanted(void) {
	return !prefs[PREF_NO_SWAP];
}

static int footLeft(void) {
	return swapWanted() && prefs[PREF_LEFTPAW] ? 4 + GAME_SWAP_ROOM : 4;
}

// Messages between friends stay on the screen when they are set apart, up to five lines with the newest at the bottom.
static struct { char text[NET_CHAT_TEXT + 32]; } splitRows[SPLIT_ROWS]; // newest first
static int splitCount;

static void updateSplit(int width) {
	static long chatSeen = -1, filterSeen = -1;
	static int widthSeen, onSeen;
	int on = chatSplit() + (swapWanted() ? 2 : 0), room = width - 10 - (swapWanted() ? GAME_SWAP_ROOM : 0);
	if (chatSeen == net.chatVersion && filterSeen == net.filterVersion && widthSeen == width && onSeen == on) return;
	chatSeen = net.chatVersion;
	filterSeen = net.filterVersion;
	widthSeen = width;
	onSeen = on;
	splitCount = 0;
	long first = net.chatVersion > NET_CHAT_LINES ? net.chatVersion - NET_CHAT_LINES : 0;
	for (long i = net.chatVersion - 1; (on & 1) && i >= first && splitCount < SPLIT_ROWS; i--) {
		const NetChat* line = &net.chat[i % NET_CHAT_LINES];
		char plain[NET_CHAT_TEXT], text[NET_CHAT_TEXT + 32], parts[3][NET_CHAT_TEXT + 32];
		u8 r, g, b;
		if (!chatPrivate(line) || !net_chat_shown(&net, line)) continue;
		chatLineText(line, plain, sizeof(plain), text, sizeof(text), &r, &g, &b);
		int count = 0;
		for (const char* at = text; *at && count < 3;) {
			int length = 0, space = 0, size = 0;
			while (at[length] && size + smallFont.advance[(u8)at[length]] <= room) {
				size += smallFont.advance[(u8)at[length]];
				if (at[length] == ' ') space = length;
				length++;
			}
			if (at[length] && space > 0) length = space;
			if (length == 0) break;
			snprintf(parts[count++], sizeof(parts[0]), "%.*s", length, at);
			at += length;
			while (*at == ' ') at++;
		}
		while (count > 0 && splitCount < SPLIT_ROWS) strcpy(splitRows[splitCount++].text, parts[--count]);
	}
}

static void putSplit(int bottom, int width) {
	int rowHeight = smallFont.lineHeight + 1, room = overlayVerts + SPLIT_VERTS;
	if (room > OVERLAY_VERTS) room = OVERLAY_VERTS;
	for (int i = 0; i < splitCount; i++) {
		int before = overlayVerts, top = bottom - (i + 1) * rowHeight;
		overlaySolid = 130;
		putBlock(footLeft() - 2, top, font_width(&smallFont, splitRows[i].text) + 4, rowHeight, 1, 1, 1, width);
		overlaySolid = 255;
		overlayMost = room;
		putGlyphs(&smallFont, splitRows[i].text, footLeft(), top, 0, 255, 255, width);
		overlayMost = OVERLAY_VERTS;
		if (overlayVerts + 6 > room) { // it did not fit, and half a line is worse than none
			overlayVerts = before;
			break;
		}
	}
}

#define HINT_LINES 8
#define HINT_LINE_CHARS 96

// The box folds down to a tab at the foot of the game. How it was left is kept, also for the next time.
#define HINT_TAB_W 92
#define HINT_TAB_H 19
#define HINT_TAB_AROUND 4 // a press this near still counts
static struct { bool shown, open; int x, y, boxX, boxY, boxW, boxH; } hintTab;
static u32 hintNow = 0, hintRead = 0; // which hint is there, and which was last seen open

static void prefsSave(void);

static int hintAt(int x, int y) {
	if (!hintTab.shown || !dialogIsHint()) return 0;
	if (x >= hintTab.x - HINT_TAB_AROUND && x < hintTab.x + HINT_TAB_W + HINT_TAB_AROUND && y >= hintTab.y - HINT_TAB_AROUND && y < hintTab.y + HINT_TAB_H + HINT_TAB_AROUND) return 1;
	return hintTab.open && x >= hintTab.boxX && x < hintTab.boxX + hintTab.boxW && y >= hintTab.boxY && y < hintTab.boxY + hintTab.boxH ? 2 : 0;
}

// Opens the box with its tab, and folds it with a press on either. True if the press was for it.
static bool hintPress(int x, int y) {
	if (!hintAt(x, y)) return false;
	prefs[PREF_HINT_FOLDED] = !prefs[PREF_HINT_FOLDED];
	prefsSave();
	overlayHintVerts = 0; // it will take something else now
	return true;
}

// The tab is lit when the hint behind it has not been read yet.
static void putHintTab(int top, int width, bool open) {
	bool lit = !open && hintNow != hintRead;
	const char* label = open ? "Hide hint" : lit ? "New hint" : "Show hint";
	int left = (width - HINT_TAB_W) / 2, from = left + (HINT_TAB_W - font_width(&smallFont, label) - 14) / 2, tipX = left + HINT_TAB_W - 15, tipY = top + 7;
	putBlock(left, top, HINT_TAB_W, HINT_TAB_H, lit ? 255 : 110, lit ? 200 : 90, 60, width);
	putBlock(left + 1, top + 1, HINT_TAB_W - 2, HINT_TAB_H - 2, lit ? 92 : 62, lit ? 70 : 53, lit ? 24 : 41, width);
	putText(&smallFont, label, from, top + (HINT_TAB_H - smallFont.lineHeight) / 2, 255, lit ? 220 : 255, lit ? 90 : 255, width);
	for (int i = 0; i < 4; i++) putBlock(tipX - (open ? 3 - i : i), tipY + i, 2 * (open ? 3 - i : i) + 1, 1, 255, 200, 60, width);
	hintTab.shown = true;
	hintTab.open = open;
	hintTab.x = left;
	hintTab.y = top;
}

// A message that waits for nothing, in a box at the foot of the game. Returns the height it took.
static int putDialogHint(int bottom, int width) {
	static char lines[HINT_LINES][HINT_LINE_CHARS];
	bool titles[HINT_LINES];
	int count = 0, room = width - 28, widest = 0;
	hintTab.shown = false;
	if (!dialogIsHint()) return 0;
	hintNow = 2166136261u;
	for (int i = 0; i < dialogRowCount; i++) for (const char* c = dialogRows[i].text; *c; c++) hintNow = (hintNow ^ (u8)*c) * 16777619u;
	if (prefs[PREF_HINT_FOLDED]) {
		putHintTab(bottom - HINT_TAB_H, width, false);
		return HINT_TAB_H + 4;
	}
	hintRead = hintNow;
	for (int i = 0; i < dialogRowCount; i++) {
		// The server breaks its lines for a wider window, so a sentence that goes on in the next one is joined up again.
		static char whole[640];
		int used = snprintf(whole, sizeof(whole), "%s", dialogRows[i].text);
		while (used > 0 && !dialogRows[i].title && i + 1 < dialogRowCount && !dialogRows[i + 1].title && dialogRows[i + 1].text[0] && !strchr(".!?:", whole[used - 1])
			&& used + strlen(dialogRows[i + 1].text) + 2 < sizeof(whole)) used += snprintf(whole + used, sizeof(whole) - (size_t)used, "%s%s", whole[used - 1] == ' ' ? "" : " ", dialogRows[++i].text);
		const char* at = whole;
		while (*at && count < HINT_LINES) {
			int length = 0, space = 0, size = 0;
			while (at[length] && length < HINT_LINE_CHARS - 1 && size + smallFont.advance[(u8)at[length]] <= room) {
				size += smallFont.advance[(u8)at[length]];
				if (at[length] == ' ') space = length;
				length++;
			}
			if (at[length] && space > 0) length = space;
			if (length == 0) break;
			snprintf(lines[count], HINT_LINE_CHARS, "%.*s", length, at);
			titles[count] = dialogRows[i].title;
			size = 0;
			for (const char* c = lines[count]; *c; c++) size += smallFont.advance[(u8)*c];
			if (size > widest) widest = size;
			count++;
			at += length;
			while (*at == ' ') at++;
		}
	}
	int step = smallFont.lineHeight + 1, high = count * step + 8, wide = widest + 16, left = (width - wide) / 2, top = bottom - high;
	putBlock(left, top, wide, high, 110, 90, 60, width);
	putBlock(left + 1, top + 1, wide - 2, high - 2, 44, 37, 28, width);
	for (int i = 0; i < count; i++) {
		int size = 0;
		for (const char* c = lines[i]; *c; c++) size += smallFont.advance[(u8)*c];
		putGlyphs(&smallFont, lines[i], (width - size) / 2, top + 4 + i * step, 255, titles[i] ? 200 : 255, titles[i] ? 60 : 255, width);
	}
	putHintTab(top - HINT_TAB_H + 1, width, true);
	hintTab.boxX = left;
	hintTab.boxY = top;
	hintTab.boxW = wide;
	hintTab.boxH = high;
	return high + HINT_TAB_H + 3;
}

// ---- swapping the screens from the game ----

static bool swapAt(int x, int y) {
	return swapSpot.shown && x >= swapSpot.x - GAME_SWAP_AROUND && x < swapSpot.x + GAME_SWAP_W + GAME_SWAP_AROUND && y >= swapSpot.y - GAME_SWAP_AROUND && y < swapSpot.y + GAME_SWAP_H + GAME_SWAP_AROUND;
}

static bool swapPress(int x, int y) {
	if (!swapAt(x, y)) return false;
	swapScreens();
	swapSpot.shown = false; // until it is drawn on the other screen
	return true;
}

// ---- the rules a new player has to agree to ----

// After Tutorial Island the server opens its rules and holds the player there until "::confirmrules" and a number are
// typed. They cover the panel with the Chat button, so there is one in the middle of the game for as long as they show.
#define RULES_INTERFACE 384
#define RULES_LINES 24
#define RULES_COMMAND "::confirmrules"
#define RULES_BUTTON_W 84
#define RULES_BUTTON_H 32

// What has to be typed, or NULL. The same page opened with ::rules only shows them, and asks for nothing.
static const char* rulesAsk(void) {
	if (!online || net.inLobby || !net_interface_is_open(&net, RULES_INTERFACE)) return NULL;
	for (int i = 0; i < RULES_LINES; i++) {
		const char* text = net_component_text(&net, RULES_INTERFACE << 16 | i);
		const char* at = text ? strstr(text, RULES_COMMAND) : NULL;
		if (at) return at;
	}
	return NULL;
}

static bool rulesAt(int x, int y, int width) {
	int left = (width - RULES_BUTTON_W) / 2, top = (SCREEN_H - RULES_BUTTON_H) / 2;
	return x >= left && x < left + RULES_BUTTON_W && y >= top && y < top + RULES_BUTTON_H && rulesAsk();
}

static bool rulesPress(int x, int y) {
	if (!rulesAt(x, y, gameOnBottom ? 320 : 400)) return false;
	char command[40], hint[56];
	plainText(rulesAsk(), command, sizeof(command));
	snprintf(hint, sizeof(hint), "Type %s", command); // the keyboard covers the page with the number on it
	chatSay(hint);
	return true;
}

static void putRulesButton(int width) {
	if (!rulesAsk()) return;
	int left = (width - RULES_BUTTON_W) / 2, top = (SCREEN_H - RULES_BUTTON_H) / 2, x = left + 13, y = top + 8;
	putBlock(left, top, RULES_BUTTON_W, RULES_BUTTON_H, 255, 200, 60, width);
	putBlock(left + 1, top + 1, RULES_BUTTON_W - 2, RULES_BUTTON_H - 2, 92, 70, 24, width);
	putBlock(x + 1, y, 20, 13, 255, 255, 255, width); // a speech bubble
	putBlock(x, y + 1, 22, 11, 255, 255, 255, width);
	for (int i = 0; i < 4; i++) putBlock(x + 4, y + 13 + i, 4 - i, 1, 255, 255, 255, width);
	for (int i = 0; i < 3; i++) putBlock(x + 5 + i * 5, y + 5, 3, 3, 92, 70, 24, width);
	putText(&smallFont, "Chat", x + 30, top + (RULES_BUTTON_H - smallFont.lineHeight) / 2, 255, 255, 255, width);
}

// ---- what a press would do ----

// MiniMenu.renderTooltip: the first choice for what is under the cursor, in the corner of the game, and how many more there
// are. With the panel on the top screen the cursor is there, so it says what a press on that would do. The stylus gets none,
// since it is nowhere until it presses.
#define TIP_EVERY_MS 80
typedef struct {
	MenuEntry entry;
	int more; // choices besides the one shown, without Cancel
	bool shown;
} HoverTip;
static HoverTip tip;
static int tipVerts = 0; // what it last took
static double tipMsMax = 0, tipMsSum = 0;
static long tipsMade = 0;

static void buildPanelAction(int x, int y, int width); // in hoverpanel.inc
static bool metroShows(bool game); // in metronome.inc

static void updateTip(void) {
	static MenuEntry kept[MENU_ROWS];
	static u32 last = 0;
	if (!online || prefs[PREF_NO_ACTION] || menuOpen || net.inLobby || !mapLoaded) {
		tip.shown = false;
		return;
	}
	u32 now = (u32)nowMs();
	if (tip.shown && now - last < TIP_EVERY_MS) return;
	last = now;
	u64 start = svcGetSystemTick();
	// The list may be in use by a press that is not over yet.
	int count = menuCount, selected = menuSelected, page = menuPage;
	bool onGame = menuOnGame, atMore = menuAtMore;
	memcpy(kept, menuEntries, sizeof(MenuEntry) * (size_t)count);
	if (gameOnBottom) buildPanelAction((int)cursorX, (int)cursorY, 400);
	else buildGameMenu((int)cursorX, (int)cursorY, 400);
	tip.entry = menuEntries[0];
	tip.more = menuCount - 2;
	for (int i = 0; i < menuCount; i++) if (menuEntries[i].kind >= ENTRY_TILE_MARK && menuEntries[i].kind <= ENTRY_TILE_UNMARK) tip.more--; // or every tile would say that it has more
	tip.shown = true;
	int hint = gameOnBottom ? 0 : hintAt((int)cursorX, (int)cursorY);
	if (metroAt(!gameOnBottom, (int)cursorX, (int)cursorY)) {
		MenuEntry* e = &tip.entry;
		snprintf(e->label, sizeof(e->label), "Move metronome");
		e->nameAt = e->levelAt = 0;
		e->nameRgb = 0xFFFFFF;
		tip.more = 0;
	} else if (!gameOnBottom && rulesAt((int)cursorX, (int)cursorY, 400)) {
		MenuEntry* e = &tip.entry;
		snprintf(e->label, sizeof(e->label), "Chat");
		e->nameAt = e->levelAt = 0;
		e->nameRgb = 0xFFFFFF;
		tip.more = 0;
	} else if (!gameOnBottom && swapAt((int)cursorX, (int)cursorY)) {
		MenuEntry* e = &tip.entry;
		snprintf(e->label, sizeof(e->label), "Swap screens");
		e->nameAt = e->levelAt = 0;
		e->nameRgb = 0xFFFFFF;
		tip.more = 0;
	} else if (hint) {
		MenuEntry* e = &tip.entry;
		snprintf(e->label, sizeof(e->label), "%s hint", prefs[PREF_HINT_FOLDED] ? "Show" : "Hide");
		e->nameAt = e->levelAt = 0;
		e->nameRgb = 0xFFFFFF;
		tip.more = 0;
	} else if (menuCount < 2) {
		MenuEntry* e = &tip.entry;
		e->levelAt = 0;
		if (castComponent >= 0) {
			snprintf(e->label, sizeof(e->label), "Cast %s ->", castName);
			e->nameAt = 5;
			e->nameRgb = 0x00FF00;
		} else if (usingSlot >= 0) {
			snprintf(e->label, sizeof(e->label), "Use %s ->", itemName(usingItem));
			e->nameAt = 4;
			e->nameRgb = 0xFF9040;
		} else e->label[0] = 0;
	}
	memcpy(menuEntries, kept, sizeof(MenuEntry) * (size_t)count);
	menuCount = count;
	menuSelected = selected;
	menuPage = page;
	menuOnGame = onGame;
	menuAtMore = atMore;
	double ms = (svcGetSystemTick() - start) / (double)CPU_TICKS_PER_MSEC;
	if (ms > tipMsMax) tipMsMax = ms;
	tipMsSum += ms;
	tipsMade++;
}

static int orbsLeft(int width); // in orbs.inc

static void putTip(int width) {
	const MenuEntry* e = &tip.entry;
	int before = overlayVerts, x = 4, y = 3 + barRoom(), length = (int)strlen(e->label), level = e->levelAt ? e->levelAt : length;
	tipVerts = 0;
	if (!tip.shown || !length) return;
	const struct { int from, to; u32 rgb; } parts[3] = {{0, e->nameAt, 0xFFFFFF}, {e->nameAt, level, e->nameRgb}, {level, length, e->levelRgb}};
	char text[sizeof(e->label)];
	for (int i = 0; i < 3; i++) {
		if (parts[i].to <= parts[i].from) continue;
		snprintf(text, sizeof(text), "%.*s", parts[i].to - parts[i].from, e->label + parts[i].from);
		putText(&overheadFont, text, x, y, (u8)(parts[i].rgb >> 16), (u8)(parts[i].rgb >> 8), (u8)parts[i].rgb, width);
		x += font_width(&overheadFont, text);
	}
	if (tip.more > 0) {
		snprintf(text, sizeof(text), " / %d more options", tip.more);
		if (x + font_width(&overheadFont, text) > orbsLeft(width)) snprintf(text, sizeof(text), " / %d more", tip.more);
		if (x + font_width(&overheadFont, text) <= orbsLeft(width)) putText(&overheadFont, text, x, y, 255, 255, 255, width);
	}
	tipVerts = overlayVerts - before;
}

static void drawTextOverlay(void) {
	if (!online || !fontsLoaded) return;
	if (!overlayBuffer) overlayBuffer = linearAlloc(OVERLAY_VERTS * VERT_SIZE * 2);
	if (!overlayBuffer) return;
	int width = gameOnBottom ? 320 : 400, shown = 0;
	u32 now = (u32)nowMs();
	overlayOut = overlayBuffer + overlayFrame * OVERLAY_VERTS * VERT_SIZE;
	overlayVerts = 0;
	overlayMost = OVERLAY_VERTS;
	// Room is kept for a hint, as much as it last took, so that a crowd's speech does not cut it short.
	const int menuRoom = !menuOverGame() ? 0 : menuVerts ? menuVerts + 300 : 7000;
	const int metroRoom = metroShows(true) ? METRO_VERTS : 0;
	overlayMost -= menuRoom + metroRoom;
	if (dialogIsHint()) overlayMost -= overlayHintVerts ? overlayHintVerts + 300 : OVERLAY_VERTS / 2;
	if (tip.shown) overlayMost -= tipVerts + 600;
	if (barRoom()) overlayMost -= BAR_VERTS;
	speechCount = 0;
	putTileTexts(width);
	putPlayerNames(width); // these three behind all else
	putGroundNames(width);
	for (int i = 0; i < net.npcCount; i++) {
		const NpcDef* d = npcHere(net.npcs[i].type) ? npcShown(net.npcs[i].type) : NULL;
		if (d) putHeadIcons(&net.npcs[i], d, -1, d->headIcon, width);
	}
	for (int i = 0; i < net.playerCount; i++) putHeadIcons(&net.players[i], NULL, net.looks[net.players[i].index].skullIcon, net.looks[net.players[i].index].prayerIcon, width);
	putHeadIcons(&net.self, NULL, net.looks[NET_SELF_ID].skullIcon, net.looks[NET_SELF_ID].prayerIcon, width);
	putHints(width);
	for (int i = 0; i < net.npcCount; i++) putHits(&net.npcs[i], npcHere(net.npcs[i].type) ? npcShown(net.npcs[i].type) : NULL, now, width);
	for (int i = 0; i < net.playerCount; i++) putHits(&net.players[i], NULL, now, width);
	putHits(&net.self, NULL, now, width);
	shown = putOverhead(&net.self, now, width, shown);
	for (int i = 0; i < net.playerCount; i++) shown = putOverhead(&net.players[i], now, width, shown);
	for (int i = 0; i < net.npcCount; i++) shown = putOverhead(&net.npcs[i], now, width, shown);
	int crossFrame = (int)(now - crossAt) / CROSS_FRAME_MS;
	if (crossKind && crossFrame >= 0 && crossFrame < 4) putSpriteRuns(&crossMarks[crossFrame + (crossKind - 1) * 4], crossX - 8, crossY - 8, 127, width);
	else crossKind = 0;
	static u32 cycleAt = 0; // the client's ticks, for what is animated
	if (now - cycleAt > 1000) cycleAt = now - 20;
	int cycles = (int)((now - cycleAt) / 20), pictureAt[2];
	cycleAt += (u32)cycles * 20;
	putOverlays(width, cycles, pictureAt);
	overlayMost = OVERLAY_VERTS - menuRoom - metroRoom;
	putStatusBar(width);
	putTip(width);
	putOrbs(width);
	int rowsEnd = overlaysFloor() - 4, before = overlayVerts;
	rowsEnd -= putDialogHint(rowsEnd, width);
	overlayHintVerts = overlayVerts - before;
	int rowHeight = smallFont.lineHeight + 1, restart = net_reboot_seconds(&net);
	if (restart > 0) {
		char text[48];
		snprintf(text, sizeof(text), "System update in: %d:%02d", restart / 60, restart % 60);
		rowsEnd -= rowHeight;
		putText(&smallFont, text, footLeft(), rowsEnd, 255, 255, 0, width);
	}
	for (int i = 0; i < overlayRowCount; i++) {
		const OverlayRow* row = &overlayRows[i];
		putText(&smallFont, row->text, footLeft(), rowsEnd - (overlayRowCount - i) * rowHeight, row->r, row->g, row->b, width);
	}
	updateSplit(width);
	putSplit(rowsEnd - overlayRowCount * rowHeight - 2, width);
	putSwapButton(width);
	putRulesButton(width);
	putPlugins(width);
	overlayMost += metroRoom;
	metroDraw(NULL, width);
	overlayMost = OVERLAY_VERTS;
	menuVerts = 0;
	if (menuOverGame()) { // in front of everything else
		int from = overlayVerts;
		clipNone();
		menuDraw(NULL);
		menuVerts = overlayVerts - from;
	}
	if (overlayVerts == 0) return;
	overlayFrame ^= 1;
	C3D_Mtx ortho;
	Mtx_OrthoTilt(&ortho, 0.0f, (float)width, 240.0f, 0.0f, -1.0f, 1.0f, true);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &ortho);
	C3D_CullFace(GPU_CULL_NONE);
	depthTwice(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, overlayOut, VERT_SIZE, 2, 0x10);
	int done = 0;
	for (int i = 0; i < 2; i++) {
		if (pictureAt[i] < 0) continue;
		drawOverlayPart(done, pictureAt[i]);
		drawOverlayQuad(i, pictureAt[i]);
		done = pictureAt[i] + 6;
	}
	drawOverlayPart(done, overlayVerts);
	C3D_CullFace(GPU_CULL_BACK_CCW);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
}
