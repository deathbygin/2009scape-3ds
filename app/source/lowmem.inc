// Starting with too little memory. A New 3DS gives an installed title 124 MB, but the first start after installing or
// updating one can get only 64 MB, until the console is restarted. The library stops the program there, before main,
// which looks like a crash of the whole console. This starts it with less instead, and asks for the restart.

#ifdef OLD3DS
#define OLD_LINEAR (33u * 1024 * 1024) // for the GPU: 20 for the map, 10 for the other pools, and the screens
#define OLD_LINEAR_LEAST (30u * 1024 * 1024)
#define OLD_HEAP (38u * 1024 * 1024)       // what the heap should have before the GPU gets all of its part
#define OLD_HEAP_LEAST (33u * 1024 * 1024)
#endif
#define LOWMEM_LEAST (40u * 1024 * 1024) // for the GPU, below which even the smallest pools do not fit
#define LOWMEM_HEAP (8u * 1024 * 1024)
#define LOWMEM_LINEAR (6u * 1024 * 1024)
#define LOWMEM_WAIT_MS 5000 // a console that is still on after this did not restart

extern u32 __ctru_heap, __ctru_linear_heap, __ctru_linear_heap_size;
extern char *fake_heap_start, *fake_heap_end;
void mappableInit(u32 addrMin, u32 addrMax);

static bool memoryShort = false;
static u32 memoryGiven = 0; // what was left for both heaps

// Takes the place of the library's own, which runs before main.
void __system_allocateHeaps(void) {
	Handle limits = 0;
	s64 most = 0, used = 0;
	ResourceLimitType kind = RESLIMIT_COMMIT;
	if (R_FAILED(svcGetResourceLimit(&limits, CUR_PROCESS_HANDLE))) svcBreak(USERBREAK_PANIC);
	svcGetResourceLimitLimitValues(&most, limits, &kind, 1);
	svcGetResourceLimitCurrentValues(&used, limits, &kind, 1);
	svcCloseHandle(limits);
	memoryGiven = most > used ? (u32)(most - used) & ~0xFFFu : 0;
#ifdef OLD3DS
	memoryShort = memoryGiven < OLD_HEAP_LEAST + OLD_LINEAR_LEAST;
	u32 linear = memoryGiven >= OLD_HEAP + OLD_LINEAR ? OLD_LINEAR : memoryGiven >= OLD_HEAP + OLD_LINEAR_LEAST ? memoryGiven - OLD_HEAP : OLD_LINEAR_LEAST;
	if (!memoryShort) __ctru_heap_size = memoryGiven - linear;
#else
	memoryShort = memoryGiven < __ctru_heap_size + LOWMEM_LEAST;
#endif
	if (memoryShort) {
		__ctru_heap_size = LOWMEM_HEAP;
		__ctru_linear_heap_size = LOWMEM_LINEAR;
	} else __ctru_linear_heap_size = memoryGiven - __ctru_heap_size;
	if (R_FAILED(svcControlMemory(&__ctru_heap, OS_HEAP_AREA_BEGIN, 0, __ctru_heap_size, MEMOP_ALLOC, MEMPERM_READ | MEMPERM_WRITE))) svcBreak(USERBREAK_PANIC);
	if (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0, 0, __ctru_linear_heap_size, MEMOP_ALLOC_LINEAR, MEMPERM_READ | MEMPERM_WRITE))) svcBreak(USERBREAK_PANIC);
	mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END);
	fake_heap_start = (char*)__ctru_heap;
	fake_heap_end = fake_heap_start + __ctru_heap_size;
}

#define LOWMEM_BUTTON_X 70
#define LOWMEM_BUTTON_Y 164
#define LOWMEM_BUTTON_W 180
#define LOWMEM_BUTTON_H 44

static void lowMemoryLines(u8* fb, int width, int y, const char* const* lines) {
	for (; *lines; lines++, y += 18) drawText(fb, width, (width - textWidth(*lines)) / 2, y, *lines, 255, 255, 255);
}

static void lowMemoryDraw(bool canRestart, int step) {
	static const char* const WHY[] = {"The 3DS gave the game too little memory.", "This can happen the first time it is", "opened after installing or updating.", NULL};
	static const char* const OLD[] = {"The game needs more memory than this", "console has.", NULL};
	static const char* const ASK[] = {"Restart the console once,", "then open the game again.", NULL};
	static const char* const WAIT[] = {"Restarting...", NULL};
	static const char* const HAND[] = {"It did not restart by itself.", "Hold the power button until it is off,", "turn it on, then open the game again.", NULL};
	static const char* const LEAVE[] = {"Press Start to close.", NULL};
	u8* top = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
	skinPanel(top, 400, 0, 0, 400, SCREEN_H);
	drawHeadingMiddle(top, 400, 70, canRestart ? "One restart needed" : "New 3DS or New 2DS needed");
	lowMemoryLines(top, 400, 100, canRestart ? WHY : OLD);
	u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	skinPanel(fb, 320, 0, 0, 320, SCREEN_H);
	lowMemoryLines(fb, 320, 84, !canRestart ? LEAVE : step == 0 ? ASK : step == 1 ? WAIT : HAND);
	if (canRestart && step == 0) {
		skinButton(fb, 320, LOWMEM_BUTTON_X, LOWMEM_BUTTON_Y, LOWMEM_BUTTON_W, LOWMEM_BUTTON_H, SKIN_YES);
		const char* label = "Restart now";
		drawText(fb, 320, LOWMEM_BUTTON_X + (LOWMEM_BUTTON_W - textWidth(label)) / 2, LOWMEM_BUTTON_Y + 17, label, 255, 255, 255);
	}
	gfxFlushBuffers();
}

static void lowMemoryShow(bool canRestart, int step) {
	lowMemoryDraw(canRestart, step);
	gfxSwapBuffers();
}

static void lowMemoryPage(void) {
	bool isNew = false;
	APT_CheckNew3DS(&isNew);
#ifdef OLD3DS
	isNew = true; // here it means that a restart may help, which holds for all of them
#endif
	if (js5_open(&world.cache, "sdmc:/3ds/rs3ds/cache") == 0) { // without it the page is only plainer
		loadFonts();
		loadSkin();
	}
	int step = 0;
	long since = 0;
	struct stat trigger;
	bool test = stat(ONLINE_TEST_FILE, &trigger) == 0;
	if (test) {
		lowMemoryDraw(isNew, 0);
		capture(GFX_TOP, AUTOTEST_DIR "autotest_lowmem_top.bmp");
		capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_lowmem_bottom.bmp");
		lowMemoryDraw(isNew, 2);
		capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_lowmem_hand.bmp");
		lowMemoryDraw(false, 0);
		capture(GFX_TOP, AUTOTEST_DIR "autotest_lowmem_old.bmp");
		FILE* f = fopen(AUTOTEST_DIR "autotest_result.txt", "w");
		if (f) {
			fprintf(f, "lowmem given_kb=%lu fonts=%d skin=%d new=%d\nDONE pass=%d\n", (unsigned long)(memoryGiven >> 10), fontsLoaded, skinTile != NULL, isNew, fontsLoaded && skinTile);
			fclose(f);
		}
	}
	lowMemoryShow(isNew, step);
	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown();
		if (down & KEY_START) break;
		bool press = (down & KEY_A) != 0;
		if (down & KEY_TOUCH) {
			touchPosition touch;
			hidTouchRead(&touch);
			press = touch.px >= LOWMEM_BUTTON_X && touch.px < LOWMEM_BUTTON_X + LOWMEM_BUTTON_W && touch.py >= LOWMEM_BUTTON_Y && touch.py < LOWMEM_BUTTON_Y + LOWMEM_BUTTON_H;
		}
		if (press && isNew && step == 0) {
			lowMemoryShow(isNew, step = 1);
			gspWaitForVBlank();
			since = nowMs();
			if (R_FAILED(APT_HardwareResetAsync())) lowMemoryShow(isNew, step = 2);
		}
		if (step == 1 && nowMs() - since > LOWMEM_WAIT_MS) lowMemoryShow(isNew, step = 2);
		gspWaitForVBlank();
	}
}
