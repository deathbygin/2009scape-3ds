// The two fires on the title screen, ported from Flames: heat rises, cools by a drifting pattern and is blurred, and
// now and then one of twelve runes shows in it. The original draws them beside the title art at half as large again.

#define FLAME_W 128
#define FLAME_H 256
#define FLAME_SIZE (FLAME_W * FLAME_H)
#define FLAME_RUNES 12
#define FLAME_ACROSS 62 // on this screen
#define FLAME_DOWN 122
#define FLAME_TOP 46
#define FLAME_COLUMN (SCREEN_H * 3)

static s16 *flameHeat, *flameBlur, *flameCool; // all three are one block
static u8* flameStill;                          // the title art under both
static Sprite flameRunes[FLAME_RUNES];
static int flameRuneCount, flameOffset, flameShift[FLAME_H], flamePhase, flameLeft[2];
static u32 flameColours[256];
static u32 flameLast;
static long flameFrames = 0; // for the self-test
static double flameMsMax = 0;

static int flameRandom(int below) {
	return (int)((unsigned)rand() % (unsigned)below);
}

// Makes a new cooling pattern, with a rune in it that stays hot.
static void flamePattern(const Sprite* rune) {
	memset(flameCool, 0, FLAME_SIZE * sizeof(s16));
	for (int i = 0; i < 5000; i++) flameCool[(flameRandom(128) << 8) + flameRandom(256)] = (s16)flameRandom(284);
	s16 *from = flameCool, *to = flameBlur;
	for (int pass = 0; pass < 20; pass++) {
		for (int y = 1; y < FLAME_H - 1; y++) for (int x = 1; x < FLAME_W - 1; x++) {
			int i = y * FLAME_W + x;
			to[i] = (s16)((from[i - 1] + from[i + 1] + from[i - FLAME_W] + from[i + FLAME_W]) / 4);
		}
		s16* swap = from;
		from = to;
		to = swap;
	}
	if (!rune || !rune->pixels) return;
	for (int y = 0; y < rune->innerHeight; y++) for (int x = 0; x < rune->innerWidth; x++) {
		int px = rune->xOffset + x + 16, py = rune->yOffset + y + 16;
		if (rune->pixels[y * rune->innerWidth + x] >> 24 && px >= 0 && py >= 0 && px < FLAME_W && py < FLAME_H) flameCool[py * FLAME_W + px] = 0;
	}
}

static void flameStep(int delta) {
	flameOffset += delta * FLAME_W;
	if (flameOffset > FLAME_SIZE) {
		flameOffset -= FLAME_SIZE;
		flamePattern(flameRuneCount ? &flameRunes[flameRandom(flameRuneCount)] : NULL);
	}
	int kept = (FLAME_H - delta) * FLAME_W;
	for (int i = 0; i < kept; i++) {
		int heat = flameHeat[i + delta * FLAME_W] - delta * flameCool[(flameOffset + i) & (FLAME_SIZE - 1)] / 6;
		flameHeat[i] = (s16)(heat < 0 ? 0 : heat);
	}
	for (int y = FLAME_H - delta; y < FLAME_H; y++) for (int x = 0; x < FLAME_W; x++)
		flameHeat[y * FLAME_W + x] = flameRandom(100) < 50 && x > 10 && x < 118 ? 255 : 0;
	memmove(flameShift, flameShift + delta, (size_t)(FLAME_H - delta) * sizeof(int));
	for (int y = FLAME_H - delta; y < FLAME_H; y++, flamePhase++)
		flameShift[y] = (int)(sinf(flamePhase / 14.0f) * 16 + sinf(flamePhase / 15.0f) * 14 + sinf(flamePhase / 16.0f) * 12);
	for (int i = 0; i < delta; i++) flameHeat[flameRandom(124) + 2 + ((flameRandom(128) + 128) << 7)] = 192;
	int reach = (delta + 1) / 2, wide = reach * 2 + 1;
	for (int y = 0; y < FLAME_H; y++) {
		const s16* row = flameHeat + y * FLAME_W;
		int sum = 0;
		for (int x = -reach; x < FLAME_W; x++) {
			if (x + reach < FLAME_W) sum += row[x + reach];
			if (x - reach - 1 >= 0) sum -= row[x - reach - 1];
			if (x >= 0) flameBlur[y * FLAME_W + x] = (s16)(sum / wide);
		}
	}
	for (int x = 0; x < FLAME_W; x++) {
		int sum = 0;
		for (int y = -reach; y < FLAME_H; y++) {
			if (y + reach < FLAME_H) sum += flameBlur[(y + reach) * FLAME_W + x];
			if (y - reach - 1 >= 0) sum -= flameBlur[(y - reach - 1) * FLAME_W + x];
			if (y >= 0) flameHeat[y * FLAME_W + x] = (s16)(sum / wide);
		}
	}
}

static void flamesFree(void) {
	free(flameHeat);
	free(flameStill);
	flameHeat = NULL;
	flameStill = NULL;
	for (int i = 0; i < flameRuneCount; i++) sprite_free(&flameRunes[i]);
	flameRuneCount = 0;
}

// Does without them if there is no room.
static void flamesLoad(void) {
	static const u32 SOURCE[4] = {0xBF6428, 0xEC963A, 0xF2D766, 0xFFF2BA};
	flameHeat = calloc(FLAME_SIZE * 3, sizeof(s16));
	flameStill = malloc(FLAME_ACROSS * FLAME_COLUMN * 2);
	if (!flameHeat || !flameStill) {
		flamesFree();
		return;
	}
	flameBlur = flameHeat + FLAME_SIZE;
	flameCool = flameBlur + FLAME_SIZE;
	int group = js5_find_group(&world.cache.index[8], "runes");
	flameRuneCount = group >= 0 ? sprite_load_all(&world.cache, group, flameRunes, FLAME_RUNES) : 0;
	if (flameRuneCount < 0) flameRuneCount = 0;
	for (int i = 0; i < 256; i++) {
		int k = i / 64, part = i % 64;
		u32 colour = 0;
		for (int shift = 0; shift < 24 && k < 3; shift += 8) {
			int a = SOURCE[k] >> shift & 255, b = SOURCE[k + 1] >> shift & 255;
			colour |= (u32)(a + (b - a) * part / 64) << shift;
		}
		flameColours[i] = k < 3 ? colour : SOURCE[3];
	}
	flameOffset = 0;
	flamePattern(NULL);
	flameLast = (u32)nowMs();
}

// Called with the title art just drawn. left and right are the edges of the art.
static void flamesKeepStill(const u8* fb, int left, int right) {
	if (!flameHeat) return;
	flameLeft[0] = left - 15;
	flameLeft[1] = right + 12 - FLAME_ACROSS;
	for (int side = 0; side < 2; side++) for (int x = 0; x < FLAME_ACROSS; x++) {
		int at = flameLeft[side] + x;
		if (at >= 0 && at < 400) memcpy(flameStill + (side * FLAME_ACROSS + x) * FLAME_COLUMN, fb + at * FLAME_COLUMN, FLAME_COLUMN);
	}
}

// Once per screen refresh while the title shows. It moves about 25 times a second.
static void flamesTick(void) {
	u32 now = (u32)nowMs();
	int cycles = (int)((now - flameLast) / CLIENT_CYCLE_MS);
	if (!flameHeat || !loginShowing || cycles < 2) return;
	u64 tick = svcGetSystemTick();
	flameLast = now;
	flameStep(cycles > 10 ? 10 : cycles);
	u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
	for (int side = 0; side < 2; side++) for (int x = 0; x < FLAME_ACROSS; x++) {
		int at = flameLeft[side] + x;
		if (at < 0 || at >= 400) continue;
		u8* column = fb + at * FLAME_COLUMN;
		memcpy(column, flameStill + (side * FLAME_ACROSS + x) * FLAME_COLUMN, FLAME_COLUMN);
		int from = x * FLAME_W / FLAME_ACROSS;
		for (int y = 0; y < FLAME_DOWN; y++) {
			int row = 1 + y * (FLAME_H - 3) / FLAME_DOWN;
			// Each line leans to the right, further the higher it is. What the original draws there is the line moved on.
			int shift = (FLAME_H - row) * flameShift[row] / FLAME_H;
			if (shift < 0) shift = 0;
			if (from < shift) continue;
			const s16* heat = flameHeat + row * FLAME_W + from;
			int level = from + 1 < FLAME_W ? (heat[0] + heat[1] + heat[FLAME_W] + heat[FLAME_W + 1]) / 4 : heat[0];
			if (level <= 0) continue;
			if (level > 255) level = 255;
			int bright = level + 18 > 255 ? 255 : level + 18, fade = 256 - bright;
			u32 colour = flameColours[level];
			u8* p = column + (SCREEN_H - 1 - FLAME_TOP - y) * 3;
			p[0] = (u8)(((colour & 255) * bright + p[0] * fade) >> 8);
			p[1] = (u8)(((colour >> 8 & 255) * bright + p[1] * fade) >> 8);
			p[2] = (u8)(((colour >> 16 & 255) * bright + p[2] * fade) >> 8);
		}
	}
	GSPGPU_FlushDataCache(fb, 400 * SCREEN_H * 3);
	gfxScreenSwapBuffers(GFX_TOP, false);
	flameFrames++;
	double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	if (ms > flameMsMax) flameMsMax = ms;
}
