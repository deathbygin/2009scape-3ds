// The rules after Tutorial Island: the Chat button has to be there only while they ask for the command, on either screen.
static bool rulesTest(void) {
	overHome();
	net_command(&net, "setattribute tutorial:complete true");
	gameFrames(700);
	bool before = rulesAsk() != NULL;
	net_command(&net, "rules"); // the same page, only to read
	for (int t = 0; t < 40 && !net_interface_is_open(&net, RULES_INTERFACE); t++) gameFrames(100);
	gameFrames(1300);
	bool reading = net_interface_is_open(&net, RULES_INTERFACE), quiet = !rulesAsk();
	net_command(&net, "setattribute /save:rules:confirmed false");
	gameFrames(1300);
	net_close_modal(&net); // it comes back at once, and now it asks
	for (int t = 0; t < 60 && !rulesAsk(); t++) gameFrames(100);
	bool asks = rulesAsk() != NULL;
	gameFrames(1500);
	dismissPopups();
	gameFrames(1500);
	asks = asks && rulesAsk();
	cursorX = 200;
	cursorY = 120;
	gameFrames(1300);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_rules_top.bmp");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_rules_page.bmp");
	bool tipped = tip.shown && strcmp(tip.entry.label, "Chat") == 0;
	char typed[48] = "";
	if (asks) plainText(rulesAsk(), typed, sizeof(typed));
	// First a wrong number with the cursor, which must leave the button where it is.
	testKeyboardText = "::confirmrules 1";
	handleInput(KEY_A, KEY_A, NO_TOUCH, NO_PAD);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	bool opened = testKeyboardText == NULL;
	gameFrames(2000);
	dismissPopups();
	gameFrames(1300);
	bool stays = rulesAsk() != NULL;
	swapScreens();
	gameFrames(1500);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_rules_swapped.bmp");
	if (rulesAsk()) plainText(rulesAsk(), typed, sizeof(typed));
	testKeyboardText = typed;
	pressAndHold(KEY_TOUCH, 160, 120);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	bool tapped = testKeyboardText == NULL;
	testKeyboardText = NULL;
	gameFrames(2500);
	bool gone = !rulesAsk() && !net_interface_is_open(&net, RULES_INTERFACE);
	dismissPopups();
	swapScreens();
	gameFrames(1300);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_rules_after.bmp");
	fprintf(testOut, "rules before=%d reading=%d quiet=%d asks=%d tip=%d opened=%d stays=%d tapped=%d gone=%d typed='%s'\n", before, reading, quiet, asks, tipped, opened, stays, tapped, gone, typed);
	return !before && reading && quiet && asks && tipped && opened && stays && tapped && gone;
}
