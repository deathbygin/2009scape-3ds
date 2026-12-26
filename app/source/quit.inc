// Start asks before it closes the game, on the touch screen like the menu. The game goes on behind it, so that the server
// does not drop the player who is thinking about it. A is yes, and B or Start again is no.

#define QUIT_BUTTON_Y 136
#define QUIT_BUTTON_W 124
#define QUIT_BUTTON_H 48
#define QUIT_YES_X 28
#define QUIT_NO_X 168

static bool quitOpen = false;
static bool quitCovered = false; // it was over something that is only drawn once, which has to be drawn again

static void quitButton(u8* fb, int x, const char* label, const char* key, int kind) {
	skinButton(fb, 320, x, QUIT_BUTTON_Y, QUIT_BUTTON_W, QUIT_BUTTON_H, kind);
	int wide = textWidth(label);
	drawText(fb, 320, x + (QUIT_BUTTON_W - wide) / 2, QUIT_BUTTON_Y + 12, label, 255, 255, 255);
	drawText(fb, 320, x + (QUIT_BUTTON_W - textWidth(key)) / 2, QUIT_BUTTON_Y + 28, key, 200, 184, 150);
}

static void quitPresent(void) {
	static const char* const OUT = "You will be logged out.";
	u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	skinPanel(fb, 320, 0, 0, 320, SCREEN_H);
	drawHeadingMiddle(fb, 320, 74, "Do you want to quit?");
	if (online) drawText(fb, 320, (320 - textWidth(OUT)) / 2, 100, OUT, 255, 255, 255);
	quitButton(fb, QUIT_YES_X, "Yes", "A", SKIN_NO);
	quitButton(fb, QUIT_NO_X, "No", "B", SKIN_YES);
	GSPGPU_FlushDataCache(fb, 320 * SCREEN_H * 3);
	gfxScreenSwapBuffers(GFX_BOTTOM, false);
}

static void quitClose(void) {
	if (!quitOpen) return;
	quitOpen = false;
	quitCovered = panelDirty = true;
}

// Takes the buttons while it is open, and Start when it is not. used tells that they were for this. True to quit.
static bool quitInput(u32 down, touchPosition touch, bool* used) {
	*used = quitOpen || (bindAsked < 0 && (down & KEY_START));
	if (!*used) return false;
	if (!quitOpen) {
		quitOpen = panelDirty = true;
		if (menuOpen) closeMenu();
		listTouchCancel(); // whatever the stylus was in the middle of
		touchPending = bagDragging = false;
		bagPressSlot = -1;
		return false;
	}
	if (down & (KEY_A | KEY_ZR)) return true;
	if (down & (KEY_B | KEY_START)) quitClose();
	else if ((down & KEY_TOUCH) && touch.py >= QUIT_BUTTON_Y && touch.py < QUIT_BUTTON_Y + QUIT_BUTTON_H) {
		if (touch.px >= QUIT_YES_X && touch.px < QUIT_YES_X + QUIT_BUTTON_W) return true;
		if (touch.px >= QUIT_NO_X && touch.px < QUIT_NO_X + QUIT_BUTTON_W) quitClose();
	}
	return false;
}
