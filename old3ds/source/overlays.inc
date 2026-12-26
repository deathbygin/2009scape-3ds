// What the server opens over the game without stopping the player: scores and timers of minigames, fades, darkness,
// mud on the face. Whatever keeps still is drawn like any other screen, onto a clear canvas, and goes to the GPU as one
// picture. What covers everything, or is animated, is drawn by the GPU each frame. Whatever is over something animated
// is a second picture, so that a sign can glow behind its words.
//
// The original's view is 512 by 334. Each separate part keeps its size where the screen allows, and its place in
// proportion.

#define OVERLAYS_MAX 6
#define OVERLAYS_DRAW_MS 100
#define OVERLAYS_TICK_MS 20
#define OVERLAYS_GAP_X 30        // parts closer than this belong together
#define OVERLAYS_GAP_Y 14
#define OVERLAYS_PARTS 24
#define OVERLAYS_SPILL 40         // something moving that reaches further than this from a part is not of it
#define OVERLAYS_FACES 700
#define OVERLAYS_TEX_W 512
#define OVERLAYS_TEX_H 256
#define OVERLAYS_BLOCK (OVERLAYS_TEX_W * 8 * 4) // bytes for eight rows of the picture
#define OVERLAYS_BLOCKS (SCREEN_H / 8)
#define FADE_FROM_BLACK 170

typedef struct {
	int left, top, right, bottom; // on the canvas
	int x, y, w, h;               // on the screen
	int scale;                    // canvas pixels to a screen pixel, in 256ths
} OverlayPart;

static ScreenView overlayViews[OVERLAYS_MAX];
static int overlayParents[OVERLAYS_MAX];
static int overlayCount = 0;
static Screen overlayScreen = {.id = -1};
static OverlayPart overlayParts[OVERLAYS_PARTS];
static int overlayPartCount = 0;
static bool overlayDirty = false, overlayPicture = false;
static u32 overlayMark = 0, overlayDrawnAt = 0;
static int overlayModelsLeft = 0, overlayWidth = 0;
static double overlayTicks = 0;
// The pictures under and over whatever moves. The blocks are which rows of each have anything on them.
static struct {
	C3D_Tex tex;
	bool made, shown;
	int from, to;
} overlayLayers[2];
static ScreenFace* overlayFaces = NULL;
static shaderProgram_s overlayProgram;
static long overlayUploads = 0;
// The picture goes to the GPU a few rows with each frame, at the start of it, when the GPU is idle anyway. The game then
// never waits for that, and what was there before is seen until the last of it has come.
#define OVERLAYS_SEND 6 // blocks of eight rows at a time
static u8* overlaysRoom = NULL;
static struct {
	bool on;
	int at, last, from, to;
} overlaySending;
static double overlayDrawMsMax = 0;
static int overlayFacesShown = 0, overlayFills = 0; // for the self-test

static const int OVERLAY_PLACES[] = {548 << 16 | 4, 548 << 16 | 7, 548 << 16 | 11, 548 << 16 | 77}; // in drawing order

// Nothing but decoration over the whole view, which the GPU would have to draw over everything else: smoke, lightning, snow.
static bool overlayDecorates(int id) {
	return id == 118 || id == 180 || id == 482;
}

// Fades hide someone being moved, and must not come late.
static bool overlayHurries(int id) {
	return id == 115 || id == 120 || id == FADE_FROM_BLACK;
}

static bool overlayPlace(int parent) {
	for (size_t i = 0; i < sizeof(OVERLAY_PLACES) / sizeof(OVERLAY_PLACES[0]); i++) if (OVERLAY_PLACES[i] == parent) return true;
	return false;
}

static bool overlayOpen(int id) {
	for (int i = 0; i < overlayCount; i++) if (overlayViews[i].id == id) return true;
	return false;
}

static void overlaysDrop(void) {
	if (!overlayScreen.pixels) return;
	screen_close(&overlayScreen);
	if (!screenActive()) screenFreeSprites();
	free(overlayFaces);
	overlayFaces = NULL;
	overlayPicture = overlayLayers[0].shown = overlayLayers[1].shown = overlaySending.on = false;
	overlayPartCount = 0;
}

static void overlaysReset(void) {
	overlaysDrop();
	overlayCount = 0;
	overlayTicks = 0;
}

static void overlayForget(int id) {
	for (int i = 0; i < overlayCount; i++) {
		if (overlayViews[i].id != id) continue;
		memmove(&overlayViews[i], &overlayViews[i + 1], sizeof(ScreenView) * (size_t)(overlayCount - i - 1));
		memmove(&overlayParents[i], &overlayParents[i + 1], sizeof(int) * (size_t)(overlayCount - i - 1));
		overlayCount--;
		screen_begin(&overlayScreen); // so that nothing points into what is about to go
		overlayDirty = true;
		return;
	}
}

static void overlaysLayout(void) {
	screen_begin(&overlayScreen);
	for (int i = 0; i < overlayCount; i++) screen_add(&overlayScreen, screenHost(), overlayViews[i].id, overlayParents[i]);
}

// ---- where the parts go ----

static bool partsTouch(const OverlayPart* a, const OverlayPart* b) {
	return a->left < b->right + OVERLAYS_GAP_X && b->left < a->right + OVERLAYS_GAP_X && a->top < b->bottom + OVERLAYS_GAP_Y && b->top < a->bottom + OVERLAYS_GAP_Y;
}

static void joinPart(OverlayPart* a, const OverlayPart* b) {
	if (b->left < a->left) a->left = b->left;
	if (b->top < a->top) a->top = b->top;
	if (b->right > a->right) a->right = b->right;
	if (b->bottom > a->bottom) a->bottom = b->bottom;
}

static void placePart(OverlayPart* p, int width) {
	int w = p->right - p->left, h = p->bottom - p->top;
	int across = w * 256 / width, down = h * 256 / SCREEN_H;
	p->scale = across > down ? across : down;
	p->scale = p->scale <= 256 ? 256 : p->scale + 1;
	p->w = w * 256 / p->scale;
	p->h = h * 256 / p->scale;
	p->x = w < CANVAS_W ? p->left * (width - p->w) / (CANVAS_W - w) : (width - p->w) / 2;
	p->y = h < CANVAS_H ? p->top * (SCREEN_H - p->h) / (CANVAS_H - h) : (SCREEN_H - p->h) / 2;
}

static void overlaysPlace(int width) {
	overlayPartCount = 0;
	for (int i = 0; i < overlayScreen.itemCount; i++) {
		const ScreenItem* at = &overlayScreen.items[i];
		if (at->live != SCREEN_STILL || at->drawnRight <= at->drawnLeft) continue;
		OverlayPart p = {.left = at->drawnLeft, .top = at->drawnTop, .right = at->drawnRight, .bottom = at->drawnBottom};
		// Joining makes it bigger, so it may then touch ones it did not before.
		for (int k = 0; k < overlayPartCount; k++) {
			if (!partsTouch(&p, &overlayParts[k])) continue;
			joinPart(&p, &overlayParts[k]);
			overlayParts[k] = overlayParts[--overlayPartCount];
			k = -1;
		}
		if (overlayPartCount == OVERLAYS_PARTS) joinPart(&overlayParts[OVERLAYS_PARTS - 1], &p);
		else overlayParts[overlayPartCount++] = p;
	}
	bool crowded = false;
	for (int i = 0; i < overlayPartCount; i++) placePart(&overlayParts[i], width);
	for (int i = 0; i < overlayPartCount; i++) {
		for (int k = 0; k < i; k++) {
			const OverlayPart *a = &overlayParts[i], *b = &overlayParts[k];
			if (a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h) crowded = true;
		}
	}
	if (!crowded) return;
	// Too much to keep every part at its size, so all of it shrinks as one.
	overlayPartCount = 1;
	overlayParts[0] = (OverlayPart){.right = CANVAS_W, .bottom = CANVAS_H};
	placePart(&overlayParts[0], width);
}

// ---- the picture ----

// One pixel as the GPU wants it, which is alpha first.
static inline void overlayPixel(const OverlayPart* p, int x, int y, u8* out) {
	int fx = p->left + ((x - p->x) * p->scale >> 8), fy = p->top + ((y - p->y) * p->scale >> 8);
	if (fx >= p->right || fy >= p->bottom) return;
	int at = fy * CANVAS_W + fx;
	const u16* c = overlayScreen.pixels + at;
	const u8* a = overlayScreen.cover + at;
	int r = *c >> 11, g = *c >> 5 & 63, b = *c & 31, solid = *a;
	if (p->scale > 256 && fx + 1 < CANVAS_W && fy + 1 < CANVAS_H) {
		const u16 q = c[1], s = c[CANVAS_W], t = c[CANVAS_W + 1];
		r = (r + (q >> 11) + (s >> 11) + (t >> 11)) >> 2;
		g = (g + (q >> 5 & 63) + (s >> 5 & 63) + (t >> 5 & 63)) >> 2;
		b = (b + (q & 31) + (s & 31) + (t & 31)) >> 2;
		solid = (solid + a[1] + a[CANVAS_W] + a[CANVAS_W + 1]) >> 2;
	}
	out[0] = (u8)solid;
	out[1] = (u8)(b << 3 | b >> 2);
	out[2] = (u8)(g << 2 | g >> 4);
	out[3] = (u8)(r << 3 | r >> 2);
}

static void overlayFillBlock(u8* out, int block) {
	memset(out, 0, OVERLAYS_BLOCK);
	for (int i = 0; i < overlayPartCount; i++) {
		const OverlayPart* p = &overlayParts[i];
		int top = p->y > block * 8 ? p->y : block * 8, bottom = p->y + p->h < block * 8 + 8 ? p->y + p->h : block * 8 + 8;
		int left = p->x > 0 ? p->x : 0, right = p->x + p->w < overlayWidth ? p->x + p->w : overlayWidth;
		for (int y = top; y < bottom; y++) {
			int v = y & 7, rowBits = (v & 1) << 1 | (v & 2) << 2 | (v & 4) << 3;
			for (int x = left; x < right; x++) {
				int u = x & 7, at = (x >> 3) * 64 + (rowBits | (u & 1) | (u & 2) << 1 | (u & 4) << 2);
				overlayPixel(p, x, y, out + at * 4);
			}
		}
	}
}

static bool overlayHasStill(int from, int to) {
	for (int i = from; i < to; i++) if (overlayScreen.items[i].live == SCREEN_STILL && overlayScreen.items[i].drawnRight > overlayScreen.items[i].drawnLeft) return true;
	return false;
}

static bool overlaysMake(int which) {
	if (!overlayLayers[which].made) {
		if (!C3D_TexInitVRAM(&overlayLayers[which].tex, OVERLAYS_TEX_W, OVERLAYS_TEX_H, GPU_RGBA8)) return false;
		overlayLayers[which].made = true;
		C3D_TexSetFilter(&overlayLayers[which].tex, GPU_NEAREST, GPU_NEAREST);
		overlayLayers[which].from = 0;
		overlayLayers[which].to = OVERLAYS_BLOCKS; // whatever was there before
	}
	return true;
}

// Sends what is on the canvas. The texture is in video memory, which has room, and is filled through the text's buffer in
// as many turns as needed.
static void overlaysUpload(int which) {
	int from = OVERLAYS_BLOCKS, to = 0;
	if (!overlaysMake(which)) return;
	if (!overlayBuffer) overlayBuffer = linearAlloc(OVERLAY_VERTS * VERT_SIZE * 2);
	if (!overlayBuffer) return;
	for (int i = 0; i < overlayPartCount; i++) {
		int a = overlayParts[i].y / 8, b = (overlayParts[i].y + overlayParts[i].h + 7) / 8;
		if (a < from) from = a;
		if (b > to) to = b;
	}
	if (from < 0) from = 0;
	if (to > OVERLAYS_BLOCKS) to = OVERLAYS_BLOCKS;
	int first = from < overlayLayers[which].from ? from : overlayLayers[which].from, last = to > overlayLayers[which].to ? to : overlayLayers[which].to;
	overlayLayers[which].from = from;
	overlayLayers[which].to = to;
	overlayLayers[which].shown = to > from;
	const int room = (int)(OVERLAY_VERTS * VERT_SIZE * 2 / OVERLAYS_BLOCK);
	waitForGpu(); // the last frame's text is in the buffer, and it reads the texture
	for (int at = first; at < last; at += room) {
		int count = last - at < room ? last - at : room;
		for (int i = 0; i < count; i++) overlayFillBlock(overlayBuffer + i * OVERLAYS_BLOCK, at + i);
		GSPGPU_FlushDataCache(overlayBuffer, (u32)(count * OVERLAYS_BLOCK));
		C3D_SyncTextureCopy((u32*)overlayBuffer, 0, (u32*)((u8*)overlayLayers[which].tex.data + at * OVERLAYS_BLOCK), 0, (u32)(count * OVERLAYS_BLOCK), 8);
	}
	overlayUploads++;
}

// The same for a picture with nothing moving in it, in which case the canvas keeps still until it has gone.
static bool overlaysUploadLater(void) {
	if (!overlaysRoom || !overlaysMake(0)) return false;
	int from = OVERLAYS_BLOCKS, to = 0;
	for (int i = 0; i < overlayPartCount; i++) {
		int a = overlayParts[i].y / 8, b = (overlayParts[i].y + overlayParts[i].h + 7) / 8;
		if (a < from) from = a;
		if (b > to) to = b;
	}
	if (from < 0) from = 0;
	if (to > OVERLAYS_BLOCKS) to = OVERLAYS_BLOCKS;
	overlaySending.from = from;
	overlaySending.to = to;
	overlaySending.at = from < overlayLayers[0].from ? from : overlayLayers[0].from;
	overlaySending.last = to > overlayLayers[0].to ? to : overlayLayers[0].to;
	overlaySending.on = true;
	return true;
}

// Only for the start of a frame.
static void overlaysSend(void) {
	if (!overlaySending.on || !overlayScreen.pixels) return;
	int count = overlaySending.last - overlaySending.at;
	if (count > OVERLAYS_SEND) count = OVERLAYS_SEND;
	if (count > 0) {
		const u32 bytes = (u32)(count * OVERLAYS_BLOCK);
		for (int i = 0; i < count; i++) overlayFillBlock(overlaysRoom + i * OVERLAYS_BLOCK, overlaySending.at + i);
		GSPGPU_FlushDataCache(overlaysRoom, bytes);
		C3D_SyncTextureCopy((u32*)overlaysRoom, 0, (u32*)((u8*)overlayLayers[0].tex.data + overlaySending.at * OVERLAYS_BLOCK), 0, bytes, 8);
		overlaySending.at += count;
	}
	if (overlaySending.at < overlaySending.last) return;
	overlaySending.on = false;
	overlayLayers[0].from = overlaySending.from;
	overlayLayers[0].to = overlaySending.to;
	overlayLayers[0].shown = overlayPicture = overlaySending.to > overlaySending.from;
	overlayUploads++;
}

static void overlaysPaint(int width) {
	int count = overlayScreen.itemCount, split = 0;
	while (split < count && screen_live(&overlayScreen, screenHost(), split) != SCREEN_MOVING) split++;
	screen_draw_part(&overlayScreen, screenHost(), 0, split);
	bool under = overlayHasStill(0, split), over = false;
	if (split < count) {
		screen_draw_part(&overlayScreen, screenHost(), split, count);
		over = overlayHasStill(split, count);
	}
	step("overlay_paint");
	overlaysPlace(width);
	if (under && !over && split == count && !overlayLayers[1].shown && overlaysUploadLater()) return;
	overlayLayers[0].shown = overlayLayers[1].shown = false;
	if (over) overlaysUpload(1);
	if (under && split < count) screen_draw_part(&overlayScreen, screenHost(), 0, split); // the canvas has the other now
	if (under) overlaysUpload(0);
	overlayPicture = overlayLayers[0].shown || overlayLayers[1].shown;
}

// ---- keeping up ----

static void overlaysFind(void) {
	int found = 0;
	ScreenView views[OVERLAYS_MAX];
	int parents[OVERLAYS_MAX];
	const NetSub* subs[OVERLAYS_MAX];
	bool changed = false;
	for (size_t p = 0; p < sizeof(OVERLAY_PLACES) / sizeof(OVERLAY_PLACES[0]); p++) {
		for (int i = 0; i < net.subCount && found < OVERLAYS_MAX; i++) {
			const NetSub* s = &net.subs[i];
			if (s->parent != OVERLAY_PLACES[p] || !s->walkable || screenHasPage(s->id) || overlayDecorates(s->id)) continue;
			if (!overlayOpen(s->id) && !overlayHurries(s->id) && !readyFor(s->id)) continue;
			memset(&views[found], 0, sizeof(ScreenView));
			views[found].id = -1;
			for (int k = 0; k < overlayCount; k++) if (overlayViews[k].id == s->id) views[found] = overlayViews[k];
			parents[found] = s->parent;
			subs[found++] = s;
		}
	}
	if (found != overlayCount) changed = true;
	for (int i = 0; i < found && !changed; i++) if (overlayViews[i].id != views[i].id || overlayParents[i] != parents[i]) changed = true;
	memcpy(overlayViews, views, sizeof(ScreenView) * (size_t)found);
	memcpy(overlayParents, parents, sizeof(int) * (size_t)found);
	overlayCount = found;
	for (int i = 0; i < found; i++) {
		if (overlayViews[i].id == subs[i]->id && overlayViews[i].opened == subs[i]->opened) continue;
		screenBegin(&overlayViews[i], subs[i]);
		if (stepsOn) {
			char name[24];
			snprintf(name, sizeof(name), "overlay_%d", subs[i]->id);
			step(name);
		}
		changed = true;
	}
	if (!changed) return;
	overlayDirty = true;
	screenIconsMade = 0;
}

// Runs once per frame, before the screens, which run whatever scripts came for either.
static void updateOverlays(double frameMs) {
	overlaysFind();
	if (overlayCount == 0 || !mapVisible()) {
		overlaysDrop();
		return;
	}
	if (!overlayScreen.pixels) {
		if (screen_open_clear(&overlayScreen) != 0) return;
		overlayDirty = true;
		overlayTicks = 0;
	}
	for (int i = 0; i < overlayCount; i++) screenKeepUp(&overlayViews[i]);
	overlayTicks += frameMs;
	if (overlayTicks > 500) overlayTicks = 500;
	int cycles = (int)(overlayTicks / OVERLAYS_TICK_MS);
	overlayTicks -= cycles * OVERLAYS_TICK_MS;
	for (int t = 0; t < cycles && t < 5; t++)
		for (int i = 0; i < overlayCount; i++) cs2_run_timers(overlayViews[i].id);
}

static void drawOverlayPicture(void) {
	if (overlayCount == 0 || !overlayScreen.pixels) return;
	overlaysLayout();
	overlayModelsLeft = screen_prepare(&overlayScreen, screenHost());
	step("overlay_prepare");
	if (screenIconWanted && !screenActive()) {
		screenIconWanted = false;
		screenIconsMade++;
		ensureIcon(screenIconId, screenIconAmount);
		overlayDirty = true;
	}
	int width = gameOnBottom ? 320 : 400;
	u32 mark = screen_mark(&overlayScreen, screenHost());
	if (mark != overlayMark || width != overlayWidth || overlayScreen.later || overlayModelsLeft) overlayDirty = true;
	if (overlaySending.on || !overlayDirty || (u32)nowMs() - overlayDrawnAt < OVERLAYS_DRAW_MS) return;
	u64 tick = svcGetSystemTick();
	overlayDirty = false;
	overlayMark = mark;
	overlayWidth = width;
	screenSpriteReading = false;
	overlaysPaint(width);
	double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	if (ms > overlayDrawMsMax) overlayDrawMsMax = ms;
	overlayDrawnAt = (u32)nowMs();
}

// ---- drawing ----

typedef struct {
	float x, y, c[4], u, v;
} OverlayPoint;

// The stretches of the buffer that have a texture, such as snow blowing over the view.
#define OVERLAY_RUNS 24
static struct {
	int start, count, texture;
} overlayRuns[OVERLAY_RUNS];
static int overlayRunCount = 0;

static void putOverlayVertex(const OverlayPoint* p, int texture) {
	s16 at[4] = {(s16)lroundf(p->x), (s16)lroundf(p->y), 0, 0};
	u8* out = overlayOut + overlayVerts++ * VERT_SIZE;
	memcpy(out, at, 8);
	for (int i = 0; i < 4; i++) out[8 + i] = (u8)(p->c[i] < 0 ? 0 : p->c[i] > 255 ? 255 : p->c[i]);
	if (texture < 0) return;
	at[3] = (s16)(lroundf(p->u * MESH_TEXTURE_UNIT) | 1);
	memcpy(out, at, 8);
	int down = (int)lroundf(p->v * MESH_TEXTURE_UNIT) + MESH_TEXTURE_MIDDLE;
	out[9] = (u8)down;
	out[10] = (u8)(down >> 8);
}

// Cut to the screen, since a fade reaches far beyond what a vertex can hold.
static void putOverlayFace(const OverlayPoint* corners, int texture, int width) {
	OverlayPoint from[8], to[8];
	int count = 3;
	memcpy(from, corners, sizeof(OverlayPoint) * 3);
	const float edges[4] = {0, (float)width, 0, SCREEN_H};
	for (int e = 0; e < 4 && count > 0; e++) {
		int kept = 0;
		for (int i = 0; i < count; i++) {
			const OverlayPoint *a = &from[i], *b = &from[(i + 1) % count];
			float da = (e < 2 ? a->x : a->y) - edges[e], db = (e < 2 ? b->x : b->y) - edges[e];
			if (e & 1) {
				da = -da;
				db = -db;
			}
			if (da >= 0 && kept < 8) to[kept++] = *a;
			if ((da >= 0) == (db >= 0) || kept >= 8) continue;
			float t = da / (da - db);
			OverlayPoint* p = &to[kept++];
			p->x = a->x + (b->x - a->x) * t;
			p->y = a->y + (b->y - a->y) * t;
			p->u = a->u + (b->u - a->u) * t;
			p->v = a->v + (b->v - a->v) * t;
			for (int k = 0; k < 4; k++) p->c[k] = a->c[k] + (b->c[k] - a->c[k]) * t;
		}
		count = kept;
		memcpy(from, to, sizeof(OverlayPoint) * (size_t)count);
	}
	if (count < 3 || overlayVerts + (count - 2) * 3 > OVERLAY_VERTS) return;
	if (texture >= 0) {
		// Textures repeat, so the numbers are brought back to where they fit.
		float lowU = floorf(from[0].u), lowV = floorf(from[0].v);
		for (int i = 0; i < count; i++) {
			from[i].u = fminf(fmaxf(from[i].u - lowU, -31), 31);
			from[i].v = fminf(fmaxf(from[i].v - lowV, -31), 31);
		}
		int last = overlayRunCount - 1;
		if (last >= 0 && overlayRuns[last].texture == texture && overlayRuns[last].start + overlayRuns[last].count == overlayVerts) overlayRuns[last].count += (count - 2) * 3;
		else if (overlayRunCount < OVERLAY_RUNS) {
			overlayRuns[overlayRunCount].start = overlayVerts;
			overlayRuns[overlayRunCount].count = (count - 2) * 3;
			overlayRuns[overlayRunCount++].texture = texture;
		} else return;
	}
	for (int i = 1; i + 1 < count; i++) {
		putOverlayVertex(&from[0], texture);
		putOverlayVertex(&from[i], texture);
		putOverlayVertex(&from[i + 1], texture);
	}
}

static void putOverlayCover(uint32_t rgb, int solid, int width) {
	const float w = (float)width, xs[6] = {0, w, w, 0, w, 0}, ys[6] = {0, 0, SCREEN_H, 0, SCREEN_H, SCREEN_H};
	if (solid <= 0 || overlayVerts + 6 > OVERLAY_VERTS) return;
	for (int i = 0; i < 6; i++) {
		OverlayPoint p = {xs[i], ys[i], {(float)(rgb >> 16 & 255), (float)(rgb >> 8 & 255), (float)(rgb & 255), (float)solid}, 0, 0};
		putOverlayVertex(&p, -1);
	}
	overlayFills++;
}

// The part of the picture that something moving belongs to, so that it stays in its place there.
static const OverlayPart* overlayPartOf(const ScreenItem* at) {
	for (int i = 0; i < overlayPartCount; i++) {
		const OverlayPart* p = &overlayParts[i];
		if (at->x < p->right && at->x + at->w > p->left && at->y < p->bottom && at->y + at->h > p->top) return p;
	}
	return NULL;
}

static void putOverlayModel(int item, int width) {
	const ScreenItem* at = &overlayScreen.items[item];
	int missing, count = screen_faces(&overlayScreen, screenHost(), item, overlayFaces, OVERLAYS_FACES, &missing);
	if (missing >= 0) {
		requestFrames(missing);
		// This one starts black, and must not show what is behind it before it can begin.
		if ((u32)at->c->id >> 16 == FADE_FROM_BLACK) putOverlayCover(0, 255, width);
		return;
	}
	if (count == 0) return;
	float lowX = 1e9f, lowY = 1e9f, highX = -1e9f, highY = -1e9f;
	for (int i = 0; i < count; i++) {
		for (int k = 0; k < 3; k++) {
			lowX = fminf(lowX, overlayFaces[i].x[k]);
			lowY = fminf(lowY, overlayFaces[i].y[k]);
			highX = fmaxf(highX, overlayFaces[i].x[k]);
			highY = fmaxf(highY, overlayFaces[i].y[k]);
		}
	}
	const OverlayPart* p = overlayPartOf(at);
	float scaleX, scaleY, moveX, moveY;
	// Mud and mist have a small place of their own but go all over the view.
	if (!p || lowX < p->left - OVERLAYS_SPILL || highX > p->right + OVERLAYS_SPILL || lowY < p->top - OVERLAYS_SPILL || highY > p->bottom + OVERLAYS_SPILL) {
		scaleX = (float)width / CANVAS_W;
		scaleY = (float)SCREEN_H / CANVAS_H;
		moveX = moveY = 0;
	} else {
		scaleX = scaleY = 256.0f / p->scale;
		moveX = p->x - p->left * scaleX;
		moveY = p->y - p->top * scaleY;
	}
	for (int i = 0; i < count; i++) {
		OverlayPoint c[3];
		for (int k = 0; k < 3; k++) {
			c[k].x = overlayFaces[i].x[k] * scaleX + moveX;
			c[k].y = overlayFaces[i].y[k] * scaleY + moveY;
			for (int n = 0; n < 4; n++) c[k].c[n] = overlayFaces[i].rgba[k][n];
			c[k].u = overlayFaces[i].texture < 0 ? 0 : overlayFaces[i].u[k];
			c[k].v = overlayFaces[i].texture < 0 ? 0 : overlayFaces[i].v[k];
		}
		putOverlayFace(c, overlayFaces[i].texture, width);
	}
	overlayFacesShown += count;
}

// The lowest row still free for messages at the bottom left, above a bar there.
static int overlaysFloor(void) {
	int low = SCREEN_H;
	for (int i = 0; overlayPicture && i < overlayPartCount; i++) {
		const OverlayPart* p = &overlayParts[i];
		if (p->x < OVERLAY_MAX_WIDTH && p->h < 90 && p->y + p->h > SCREEN_H - 60 && p->y < low) low = p->y;
	}
	return low;
}

static void putOverlayLayer(int which, int width, int* at) {
	static const u8 CORNERS[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
	if (!overlayLayers[which].shown || overlayWidth != width || overlayVerts + 6 > OVERLAY_VERTS) return;
	*at = overlayVerts;
	for (int i = 0; i < 6; i++) {
		s16 x = (s16)(CORNERS[i][0] * width), y = (s16)((CORNERS[i][1] ? overlayLayers[which].to : overlayLayers[which].from) * 8), place[4] = {x, y, x, y};
		u8* out = overlayOut + overlayVerts++ * VERT_SIZE;
		memcpy(out, place, 8);
		memset(out + 8, 255, 4);
	}
}

// Adds everything to the buffer. at is where the two triangles of each picture are, or -1.
static void putOverlays(int width, double cycles, int* at) {
	at[0] = at[1] = -1;
	overlayFacesShown = overlayFills = overlayRunCount = 0;
	if (overlayCount == 0 || !overlayScreen.pixels) return;
	overlaysLayout(); // a press may have removed something since
	for (int i = 0; i < overlayScreen.itemCount; i++) {
		ScreenItem* item = &overlayScreen.items[i];
		item->live = (u8)screen_live(&overlayScreen, screenHost(), i);
		if (item->live == SCREEN_FILL) putOverlayCover(screen_colour(item->c, screenHost()), item->c->alpha ? 256 - item->c->alpha : 255, width);
	}
	putOverlayLayer(0, width, &at[0]);
	if (!overlayFaces) overlayFaces = malloc(sizeof(ScreenFace) * OVERLAYS_FACES);
	screen_animate(&overlayScreen, screenHost(), (int)cycles);
	for (int i = 0; overlayFaces && i < overlayScreen.itemCount; i++) if (overlayScreen.items[i].live == SCREEN_MOVING) putOverlayModel(i, width);
	putOverlayLayer(1, width, &at[1]);
}

// Draws a part of the buffer that may have such stretches in it. Everything behind is there already, so edges can be soft.
static void drawOverlayPart(int from, int to) {
	for (int i = 0; i < overlayRunCount; i++) {
		int start = overlayRuns[i].start, end = start + overlayRuns[i].count;
		if (start < from || end > to) continue;
		if (start > from) C3D_DrawArrays(GPU_TRIANGLES, from, start - from);
		setTexture(overlayRuns[i].texture);
		C3D_AlphaTest(true, GPU_GREATER, 0);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
		C3D_DrawArrays(GPU_TRIANGLES, start, end - start);
		setTexture(-1);
		C3D_AlphaTest(false, GPU_ALWAYS, 0);
		from = end;
	}
	if (to > from) C3D_DrawArrays(GPU_TRIANGLES, from, to - from);
}

static void drawOverlayQuad(int which, int at) {
	static bool made = false;
	if (!made) {
		DVLB_s* dvlb = DVLB_ParseFile((u32*)tshader_shbin, tshader_shbin_size);
		shaderProgramInit(&overlayProgram);
		shaderProgramSetVsh(&overlayProgram, &dvlb->DVLE[0]);
		made = true;
	}
	C3D_BindProgram(&overlayProgram);
	C3D_Mtx ortho;
	Mtx_OrthoTilt(&ortho, 0.0f, (float)overlayWidth, 240.0f, 0.0f, -1.0f, 1.0f, true);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, shaderInstanceGetUniformLocation(overlayProgram.vertexShader, "mvp"), &ortho);
	C3D_TexBind(0, &overlayLayers[which].tex);
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
	C3D_DrawArrays(GPU_TRIANGLES, at, 6);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	C3D_TexBind(0, NULL);
	C3D_BindProgram(&gameProgram);
	worldAgain();
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &ortho);
}
