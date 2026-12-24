// Prospects rocks near by and a walk away, through the menu as a player does, and notes every message that comes back.
static bool prospectTest(void) {
	overHome();
	if (!gameOnBottom) swapScreens();
	overCommand("tele 3227 3147 0", 6000);
	int told = 0, tried = 0, seen[4] = {-1, -1, -1, -1};
	for (int y = 40; y < 230 && tried < 4; y += 8)
		for (int x = 10; x < 310 && tried < 4; x += 9) {
			buildMenu(x, y, 320);
			int row = -1;
			for (int i = 0; i < menuCount; i++) if (menuEntries[i].kind == ENTRY_OBJECT && strncmp(menuEntries[i].label, "Prospect", 8) == 0) { row = i; break; }
			if (row < 0) continue;
			const PickObject* p = &pickList[menuEntries[row].object];
			int place = p->tileX * 1000 + p->tileY;
			bool again = false;
			for (int k = 0; k < tried; k++) if (seen[k] == place) again = true;
			if (again) continue;
			seen[tried++] = place;
			int option = menuEntries[row].option, id = p->id;
			long version = net.chatVersion, before = net.objectActionsSent;
			pressAndHold(KEY_TOUCH, x, y);
			handleInput(0, 0, NO_TOUCH, NO_PAD);
			row = -1;
			for (int i = 0; menuOpen && i < menuCount; i++) if (strncmp(menuEntries[i].label, "Prospect", 8) == 0) { row = i; break; }
			if (row >= 0) tapMenuRow(row);
			fprintf(testOut, "prospect id=%d option=%d row=%d sent=%ld at=%d,%d me=%d,%d\n", id, option, row, net.objectActionsSent - before, p->tileX, p->tileY, net.localX, net.localY);
			for (int t = 0; t < 14; t++) {
				gameFrames(500);
				if (t == 9) {
					char path[96];
					snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_prospect_%d.bmp", tried);
					capture(gameScreen(), path);
				}
			}
			for (long i = version; i < net.chatVersion; i++) {
				const char* text = net.chat[i % NET_CHAT_LINES].text;
				fprintf(testOut, "  said: %s\n", text);
				if (strstr(text, "This rock contains") || strstr(text, "no ore currently")) told++;
			}
			fprintf(testOut, "  me=%d,%d\n", net.localX, net.localY);
		}
	swapScreens();
	return tried > 1 && told == tried;
}
