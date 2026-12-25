// What both screens show while the game gets ready: the title above, and on the touch screen what is being done and how
// far along it is.

#define LOADING_BAR_X 40
#define LOADING_BAR_Y 128
#define LOADING_BAR_W 240
#define LOADING_BAR_H 18
#define LOADING_SHOTS 24

static int loadingAt = 0;

static void loadingTo(const char* text, const char* note, int percent) {
	static int shots = 0;
	static struct stat trigger;
	loadingAt = percent;
#ifdef OLD3DS
	oldLogMemory(text);
#endif
	u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	skinPanel(fb, 320, 0, 0, 320, SCREEN_H);
	drawHeadingMiddle(fb, 320, 80, "Loading");
	drawText(fb, 320, (320 - textWidth(text)) / 2, 106, text, 255, 255, 255);
	skinCell(fb, 320, LOADING_BAR_X, LOADING_BAR_Y, LOADING_BAR_W, LOADING_BAR_H, SKIN_DARK);
	fillRect(fb, 320, LOADING_BAR_X + 3, LOADING_BAR_Y + 3, (LOADING_BAR_W - 6) * percent / 100, LOADING_BAR_H - 6, 140, 58, 40);
	if (note) drawText(fb, 320, (320 - textWidth(note)) / 2, 160, note, 200, 184, 150);
	GSPGPU_FlushDataCache(fb, 320 * SCREEN_H * 3);
	if (shots < LOADING_SHOTS && (shots || stat(ONLINE_TEST_FILE, &trigger) == 0)) { // for the self-test
		char path[80];
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_load_%02d.bmp", shots++);
		capture(GFX_BOTTOM, path);
	}
	gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

// The cache is open, so there are letters and stone to draw with. Until then the screens stay dark.
static void loadingOpened(void) {
	loadFonts();
	loadSkin();
	loadingTo("Opening the game files", NULL, 4);
	if (!titleLoaded) titleArt();
	loginDrawTop();
	loadingTo("Reading the kinds of ground", NULL, 10);
}

// The builder asks for the time between its steps.
static long loadingClock(void) {
	static const char* const STEPS[5] = {"Reading the land", "Placing the scenery", "Shaping the ground", "Joining the scenery", "Drawing the minimap"};
	if (loadingStep < 5) loadingTo(STEPS[loadingStep], NULL, 5 + loadingStep * 17);
	loadingStep++;
	return nowMs();
}
