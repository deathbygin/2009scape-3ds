// Moving items over and over, in the inventory with quick drags and in the bank with Move. Nothing may get stuck or go astray.

// A drag of a few frames that lifts almost at once, with what the touch screen may say as it lifts.
static void flickStylus(int fromX, int fromY, int toX, int toY, int steps, int rest, int bad) {
	touchPosition touch = {(u16)fromX, (u16)fromY};
	handleInput(KEY_TOUCH, KEY_TOUCH, touch, NO_PAD);
	frameTick(16.7, testScene);
	for (int i = 1; i <= steps + rest; i++) {
		int at = i > steps ? steps : i;
		touch.px = (u16)(fromX + (toX - fromX) * at / steps);
		touch.py = (u16)(fromY + (toY - fromY) * at / steps);
		handleInput(0, KEY_TOUCH, touch, NO_PAD);
		frameTick(16.7, testScene);
	}
	for (int i = 0; i < bad; i++) handleInput(0, KEY_TOUCH, (touchPosition){(u16)(300 - i * 9), (u16)(232 - i * 4)}, NO_PAD);
	if (bad) handleInput(0, KEY_TOUCH, NO_TOUCH, NO_PAD);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	frameTick(16.7, testScene);
}

static bool shiftBag(void) {
	int order[BAG_SLOTS], wrong = 0, moves = 0, x, y, tx, ty;
	for (int i = 0; i < BAG_SLOTS; i++) order[i] = bagItemAt(i);
	for (int i = 0; i < 90; i++) {
		int from = (i * 11 + 3) % BAG_SLOTS, to = (from + 1 + i * 5 % (BAG_SLOTS - 1)) % BAG_SLOTS;
		while (order[from] < 0) from = (from + 1) % BAG_SLOTS;
		if (to == from) to = (to + 1) % BAG_SLOTS;
		int bad = i % 3, steps = 3 + i / 3 % 3, rest = bad ? 1 : 0; // a wrong sample can only be told from a rest or a step before it
		bagCell(from, 320, &x, &y);
		bagCell(to, 320, &tx, &ty);
		long sent = net.itemMovesSent;
		flickStylus(x + 20, y + 20, tx + 20, ty + 20, steps, rest, bad);
		int kept = order[from];
		order[from] = order[to];
		order[to] = kept;
		for (int t = 0; t < 20 && bagItemAt(to) != order[to]; t++) gameFrames(100);
		gameFrames(100);
		bool same = net.itemMovesSent == sent + 1 && !menuOpen && usingSlot < 0;
		for (int k = 0; k < BAG_SLOTS; k++) same = same && bagItemAt(k) == order[k];
		moves++;
		if (same) continue;
		wrong++;
		fprintf(testOut, "shift bag %d: %d to %d steps=%d rest=%d bad=%d sent=%ld using=%d\n", i, from, to, steps, rest, bad, net.itemMovesSent - sent, usingSlot);
		if (usingSlot >= 0) cancelUse();
		for (int k = 0; k < BAG_SLOTS; k++) order[k] = bagItemAt(k);
	}
	fprintf(testOut, "shift bag moves=%d wrong=%d\n", moves, wrong);
	fflush(testOut);
	return wrong == 0;
}

// Picks up what is in one place and puts it in another, both on the page that shows.
static bool shiftBank(int moves) {
	int wrong = 0;
	for (int i = 0; i < moves; i++) {
		int from = bankView[(i * 7 + 2) % bankViewCount], to = bankView[(i * 5 + 1) % bankViewCount];
		if (from == to) to = bankView[(i * 5 + 2) % bankViewCount];
		if (from == to) continue;
		const NetInv* inv = net_inventory(&net, BANK_INVENTORY);
		int item = inv->items[from], other = inv->items[to];
		long sent = net.itemMovesSent;
		bool picked = pageMenuPick(from, "Move");
		gameFrames(100);
		picked = picked && bankMoving == from;
		tapPageSlot(to);
		for (int t = 0; t < 20 && net_inventory(&net, BANK_INVENTORY)->items[to] != item; t++) gameFrames(100);
		inv = net_inventory(&net, BANK_INVENTORY);
		if (picked && net.itemMovesSent == sent + 1 && inv->items[to] == item && inv->items[from] == other && bankMoving < 0 && !menuOpen) continue;
		wrong++;
		fprintf(testOut, "shift bank %d: %d to %d picked=%d sent=%ld moving=%d menu=%d\n", i, from, to, picked, net.itemMovesSent - sent, bankMoving, menuOpen);
	}
	fprintf(testOut, "shift bank view=%d tab=%d moves=%d wrong=%d\n", bankViewCount, bankTabOpen(), moves, wrong);
	fflush(testOut);
	return wrong == 0;
}

static bool shiftTest(void) {
	static const char* const SETUP[] = {"empty", "item 1511 1", "item 590 1", "item 1351 1", "item 1931 1", "item 995 12345", "item 1521 1", "item 1519 1", "item 377 1", "item 379 1", "item 301 1", "item 554 5", "item 555 5"};
	if (gameOnBottom) swapScreens();
	testCommands(SETUP, 13);
	openTab(TAB_BAG);
	gameFrames(1500);
	bool quick = shiftBag();
	bool drags = dragTest();
	net_command(&net, "bank");
	if (!pageWait(PAGE_BANK)) return false;
	gameFrames(1500);
	if (net.varps[BANK_INSERT_VARP]) net_button(&net, BANK_SCREEN, BANK_INSERT_BUTTON);
	if (bankTabOpen() != 0) tapBankTab(0);
	tapPageButton(0);
	for (int i = 0; i < BAG_SLOTS; i++) {
		if (bagItemAt(i) < 0) continue;
		net_if_option(&net, 168, 763, 0, i);
		gameFrames(150);
	}
	tapPageButton(0);
	gameFrames(1500);
	bool enough = bankViewCount >= 8;
	bool all = enough && shiftBank(40);
	// Then in a tab of its own.
	for (int k = 0; enough && k < 4; k++) {
		pageMenuPick(bankView[bankViewCount - 1], "Move");
		gameFrames(300);
		tapBankTab(1);
	}
	bool tab = enough && bankTabSize(1) >= 4;
	tapBankTab(1);
	tab = tab && bankTabOpen() == 1 && shiftBank(20);
	tapBankTab(0);
	all = all && shiftBank(10);
	fprintf(testOut, "shift quick=%d drags=%d bank=%d tab=%d\n", quick, drags, all, tab);
	return quick && drags && all && tab;
}
