// Everything the buttons, the stylus and the cursor do, opened from the Map tab. It is only on this side.

static const struct {
	const char *key, *does; // without the second it is a heading
} CONTROLS[] = {
	{"The two screens", NULL},
	{"Select", "Swap the game and the menus between the screens"},
	{"Stylus", "Works whatever is on the bottom screen"},
	{"Circle Pad", "Moves the cursor on the top screen"},
	{"Start", "Asks whether to quit: A is yes, B is no"},
	{"Stylus", NULL},
	{"Tap", "Walk there, or do the first thing on the list: talk, use, open, press"},
	{"Hold", "Shows everything you can do there. Tap a line to choose it, or tap outside the box to close it"},
	{"Drag", "Moves an item in the bag, scrolls a list, or moves the world map"},
	{"Cursor", NULL},
	{"A", "The same as a tap. Over the game, the top left corner says what it will do"},
	{"Hold A", "In the bag, picks up the item. Move it and let go to drop it"},
	{"Y", "Shows everything you can do there"},
	{"B", "Stops using an item or casting a spell"},
	{"The view", NULL},
	{"L / R", "Zoom out and in"},
#ifdef OLD3DS
	{"D-pad up/down", "Tilt the view"},
	{"D-pad left/right", "Turn the view"},
#else
	{"D-pad up/down", "Zoom in and out"},
	{"D-pad left/right", "Turn the view"},
	{"C-stick", "Turn and tilt the view"},
#endif
	{"Compass", "Press it on the Map tab to face north"},
	{"Option box", NULL},
	{"D-pad, A", "Choose a line"},
	{"Circle Pad", "Points at a line on the top screen"},
	{"B", "Closes it"},
	{"World map", NULL},
	{"Drag, Circle Pad", "Move the map"},
	{"L / R, D-pad", "Zoom out and in"},
	{"Books and pages", NULL},
	{"D-pad left/right", "Turn the page"},
	{"D-pad up/down", "Scroll"},
	{"Tutorial hints", NULL},
	{"Hint tab", "Press the tab at the foot of the game to fold the hint away or bring it back"},
};
#define CONTROL_ROWS ((int)(sizeof(CONTROLS) / sizeof(CONTROLS[0])))
#define CONTROL_LINE_H 14
#define CONTROL_HEAD_H 24
#define CONTROL_KEY_W 104

static bool controlsOpen = false;

static void closeControls(void) {
	controlsOpen = false;
	panelDirty = true;
}

static void pressControlsOpen(void) {
	controlsOpen = panelDirty = true;
}

// Lays it out, and draws it if there is something to draw on. Returns the height.
static int controlsLay(u8* fb, int width) {
	int at = 0, room = width - SCROLL_W - 14 - CONTROL_KEY_W;
	for (int i = 0; i < CONTROL_ROWS; i++) {
		int y = PAGE_TOP + at - pageScroll;
		bool seen = fb && y > PAGE_TOP - 80 && y < PAGE_BOTTOM;
		if (!CONTROLS[i].does) {
			if (seen) drawHeading(fb, width, 8, y + 9, CONTROLS[i].key);
			at += CONTROL_HEAD_H;
			continue;
		}
		if (seen) drawText(fb, width, 8, y + 3, CONTROLS[i].key, 255, 200, 60);
		for (const char* text = CONTROLS[i].does; *text;) {
			char line[96];
			int n = textFits(text, (int)strlen(text), room, (int)sizeof(line) - 1);
			snprintf(line, sizeof(line), "%.*s", n, text);
			if (seen) drawText(fb, width, 8 + CONTROL_KEY_W, PAGE_TOP + at - pageScroll + 3, line, 255, 255, 255);
			at += CONTROL_LINE_H;
			text += n;
			while (*text == ' ') text++;
		}
		at += 4;
	}
	return at + 4;
}

static int controlsTotal(int width) {
	return controlsLay(NULL, width);
}

static void drawControls(u8* fb, int width) {
	controlsLay(fb, width);
	skinPanel(fb, width, 0, 0, width, PAGE_TOP - 1);
	skinRule(fb, width, PAGE_TOP - 2);
	drawFitted(fb, width, &overheadFont, "Controls", 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
	drawFitted(fb, width, &smallFont, "Drag the list or use the D-pad to see the rest.", 6, PAGE_BUTTON_Y + 1, width - 12, 200, 184, 150);
	drawScrollBar(fb, width, PAGE_TOP, PAGE_BOTTOM, pageScroll, controlsTotal(width));
}

// Whether the D-pad belongs to this page now.
static bool controlsScroll(int step) {
	if (pageKind != PAGE_CONTROLS || !mapVisible() || dialogActive()) return false;
	if (step) {
		scrollList(&pageScroll, pageScroll + step, PAGE_BOTTOM - PAGE_TOP, controlsTotal(screenWidth(panelScreen())));
		panelDirty = true;
	}
	return true;
}
