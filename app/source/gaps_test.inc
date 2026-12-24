// What the last comparison with the original turned up: the orbs, lines that scripts write in the chat, hints, large
// amounts, buttons that change while held, and quiet on Tutorial Island.

static bool gapsOrbsTest(void) {
	int hitpoints = net.skillLevel[3], points = net.skillLevel[5], most = baseLevel(3);
	gameFrames(300);
	bool both = orbsDrawn == 2;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_gaps_orbs.bmp");
	int none = orbBeats;
	gameFrames(1500);
	bool quiet = orbBeats == none;
	net.skillLevel[3] = most / 5;
	gameFrames(3200);
	int beats = orbBeats - none;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_gaps_low.bmp");
	net.skillLevel[3] = hitpoints;
	bool colours = orbColour(76) == 0x00FF00 && orbColour(75) == 0xFFFF00 && orbColour(50) == 0xFF981F && orbColour(25) == 0xFF0000;
	overCommand("ov open 24", 1500); // something of the server's in a corner
	capture(GFX_TOP, AUTOTEST_DIR "autotest_gaps_over.bmp");
	int moved = orbY[0];
	overClose();
	fprintf(testOut, "gaps_orbs both=%d quiet=%d beats=%d colours=%d y=%d->%d hp=%d prayer=%d\n", both, quiet, beats, colours, moved, orbY[0], hitpoints, points);
	return both && quiet && beats >= 4 && beats <= 6 && colours && orbY[0] == 3;
}

static bool gapsPrayerTest(void) {
	overCommand("setlevel prayer 99", 900);
	openTab(TAB_PRAYER);
	gameFrames(1200);
	int points = net.skillLevel[5], first = 0;
	net.skillLevel[5] = 0;
	pressTabRow(PRAYER_CELL / 2, GRID_TOP + PRAYER_CELL / 2 - gridScroll, 320);
	bool empty = tenChatHas(NET_CHAT_GAME, "You need to recharge your Prayer at an altar.");
	net.skillLevel[5] = points;
	gameFrames(1500);
	bool wasLit = gridCells[first].lit;
	if (wasLit) { // the server did not know of the empty points
		pressTabRow(PRAYER_CELL / 2, GRID_TOP + PRAYER_CELL / 2 - gridScroll, 320);
		gameFrames(1500);
	}
	pressTabRow(PRAYER_CELL / 2, GRID_TOP + PRAYER_CELL / 2 - gridScroll, 320);
	bool atOnce = gridCells[first].lit;
	gameFrames(1500);
	bool stayed = gridCells[first].lit;
	pressTabRow(PRAYER_CELL / 2, GRID_TOP + PRAYER_CELL / 2 - gridScroll, 320);
	gameFrames(1500);
	bool off = !gridCells[first].lit;
	fprintf(testOut, "gaps_prayer empty=%d was=%d at_once=%d stayed=%d off=%d cells=%d\n", empty, wasLit, atOnce, stayed, off, gridCount);
	return empty && stayed && off;
}

static bool gapsMusicTest(void) {
	openTab(TAB_MUSIC);
	gameFrames(1500);
	long sent = actionsSent;
	bool opened = openMusicMenu(60, MUSIC_LIST_TOP + 5, 320) && menuCount == 3;
	gameFrames(1200);
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_gaps_music.bmp");
	if (opened) chooseEntry(1);
	gameFrames(300);
	bool hint = tenChatHas(NET_CHAT_GAME, "This track ") && actionsSent == sent && !menuOpen;
	fprintf(testOut, "gaps_music opened=%d hint=%d '%s'\n", opened, hint, net.lastMessage);
	return opened && hint;
}

static bool gapsBankTest(void) {
	overCommand("bank", 2500);
	bool open = pageIsBank();
	int count = bankTabCount();
	pressBankTab(2 + (count + 1) * BANK_TAB_W + 4);
	gameFrames(1300);
	bool told = tenChatHas(NET_CHAT_GAME, "Please drag an item here to create a new tab.");
	capture(GFX_BOTTOM, AUTOTEST_DIR "autotest_gaps_bank.bmp");
	pageCloseTap();
	gameFrames(800);
	fprintf(testOut, "gaps_bank open=%d tabs=%d told=%d closed=%d\n", open, count, told, !pageActive());
	return open && told && !pageActive();
}

static bool gapsAmountTest(void) {
	overCommand("item 995 250000", 1200);
	int slot = -1;
	for (int i = 0; i < BAG_SLOTS; i++) if (bagItemAt(i) == 995) slot = i;
	bool said = false, small = false;
	if (slot >= 0) {
		long sent = actionsSent;
		buildBagMenu(slot);
		for (int i = 0; i < menuCount; i++) if (menuEntries[i].kind == ENTRY_ITEM_EXAMINE) runEntry(&menuEntries[i]);
		said = tenChatHas(NET_CHAT_GAME, " x Coins") && actionsSent == sent;
		int real = net_inventory(&net, BAG_INVENTORY)->amounts[slot];
		((NetInv*)net_inventory(&net, BAG_INVENTORY))->amounts[slot] = 99999;
		buildBagMenu(slot);
		for (int i = 0; i < menuCount; i++) if (menuEntries[i].kind == ENTRY_ITEM_EXAMINE) runEntry(&menuEntries[i]);
		((NetInv*)net_inventory(&net, BAG_INVENTORY))->amounts[slot] = real;
		small = actionsSent == sent + 1;
	}
	fprintf(testOut, "gaps_amount slot=%d said=%d small=%d '%s'\n", slot, said, small, net.lastMessage);
	return said && small;
}

static bool gapsFriendTest(void) {
	NetFriend* f = &net.friends[net.friendCount];
	memset(f, 0, sizeof(*f));
	f->key = net_name_key("awayfriend");
	net.friendCount++;
	long sent = actionsSent;
	sendPrivate(f->key);
	net.friendCount--;
	bool away = tenChatHas(NET_CHAT_GAME, "That player is currently offline.") && actionsSent == sent;
	fprintf(testOut, "gaps_friend away=%d\n", away);
	return away;
}

// The colour or hiding of everything on a screen, to see that a button changes and then changes back.
static u32 gapsLooks(void) {
	u32 sum = 0;
	Iface* f = cs2_interface(screenNow.id);
	for (int i = 0; f && i < f->count; i++) {
		const IfaceComponent* c = &f->components[i];
		sum = sum * 31 + (u32)c->hidden * 7 + (u32)c->spriteId * 3 + (u32)c->colour + c->alpha * 13 + c->filled * 5;
	}
	return sum;
}

static bool gapsHeldTest(void) {
	static const int IDS[] = {161, 301, 54};
	bool ok = true;
	for (int i = 0; i < 3; i++) {
		char line[32];
		snprintf(line, sizeof(line), "ov page %d", IDS[i]);
		overCommand(line, 2500);
		int found = 0, changed = 0, back = 0;
		for (int k = 0; screenActive() && k < screenNow.itemCount; k++) {
			const ScreenItem* at = &screenNow.items[k];
			bool release = false;
			for (int n = 0; n < IFACE_MAX_OTHERS; n++) release = release || at->c->others[n].kind == WATCH_RELEASE;
			int x = at->x + at->w / 2, y = at->y + at->h / 2;
			if (!release || screen_holdable(&screenNow, x, y) != at) continue;
			found++;
			u32 before = gapsLooks();
			screenTouch.active = true;
			const ScreenItem* press = screen_pressable(&screenNow, x, y);
			if (press && IDS[i] != 301) cs2_run_press(press->c, 1, 1); // there a press ticks a box, which stays
			screenHoldBegin(x, y);
			u32 held = gapsLooks();
			screenHoldEnd();
			screenTouch.active = false;
			changed += held != before;
			back += gapsLooks() == before;
		}
		fprintf(testOut, "gaps_held id=%d active=%d buttons=%d changed=%d back=%d\n", IDS[i], screenActive(), found, changed, back);
		ok = ok && found > 0 && changed > 0 && back == found;
		net_close_modal(&net);
		gameFrames(1200);
	}
	return ok;
}

static bool gapsQuietTest(void) {
	overCommand("tele 3094 3107 0", 5000);
	bool there = net_on_tutorial_island(&net) != 0;
	overCommand("ov say Zezima:tradereq:", 900);
	bool quiet = !tenChatHas(NET_CHAT_TRADE, "wishes to trade");
	overCommand("ov say still_heard", 900);
	bool game = tenChatHas(NET_CHAT_GAME, "still heard");
	for (long i = net.chatVersion > 5 ? net.chatVersion - 5 : 0; i < net.chatVersion; i++) fprintf(testOut, "line %d '%s'\n", net.chat[i % NET_CHAT_LINES].kind, net.chat[i % NET_CHAT_LINES].text);
	overCommand("tele 3222 3218 0", 6000);
	overCommand("ov say Zezima:tradereq:", 900);
	bool heard = tenChatHas(NET_CHAT_TRADE, "wishes to trade") && !net_on_tutorial_island(&net);
	fprintf(testOut, "gaps_quiet there=%d quiet=%d game=%d heard=%d varp4895=%d\n", there, quiet, game, heard, cs2_get_varbit(4895));
	return there && quiet && game && heard;
}

// The view tilts as asked, rises beside something tall, comes after the player softly, and is there at once after a jump.
static bool gapsCameraTest(void) {
	float asked = pitch;
	overCommand("tele 3230 3295 0", 7000); // open farmland
	pitch = CAMERA_LOW * CAMERA_TURN;
	gameFrames(2500);
	float open = cameraTilt() / CAMERA_TURN, near = viewNow().eyeY - targetH;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_gaps_tilt_low.bmp");
	cameraTiltBy(10);
	gameFrames(200);
	float steep = cameraTilt() / CAMERA_TURN, far = viewNow().eyeY - targetH;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_gaps_tilt_high.bmp");
	cameraTiltBy(-10);
	overCommand("tele 2891 3680 0", 9000); // on a mountainside
	float jumped = fabsf(playerViewX - targetX) + fabsf(playerViewZ - targetZ);
	int bestX = 0, bestY = 0, best = 0;
	for (int x = 12; x < 92; x++)
		for (int y = 12; y < 92; y++) {
			int up = 0;
			for (int i = x - 4; i <= x + 4; i++) for (int j = y - 4; j <= y + 4; j++) if (scene.terrain.heights[0][x][y] - scene.terrain.heights[0][i][j] > up) up = scene.terrain.heights[0][x][y] - scene.terrain.heights[0][i][j];
			if (up > best) {
				best = up;
				bestX = x;
				bestY = y;
			}
		}
	char command[40];
	snprintf(command, sizeof(command), "tele %d %d 0", bestX + (net.zoneX - 6) * 8, bestY + (net.zoneY - 6) * 8);
	overCommand(command, 6000);
	float beside = cameraTilt() / CAMERA_TURN;
	fprintf(testOut, "steepest %s up=%d\n", command, best);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_gaps_tilt_rise.bmp");
	pitch = asked;
	overCommand("tele 3203 3424 0", 6000);
	net_walk(&net, net.localX + 6 + (net.zoneX - 6) * 8, net.localY + (net.zoneY - 6) * 8, 0);
	float behind = 0, stepMost = 0, lastX = targetX;
	for (int i = 0; i < 90; i++) {
		gameFrames(1);
		float d = fabsf(playerViewX - targetX);
		if (d > behind) behind = d;
		if (fabsf(targetX - lastX) > stepMost) stepMost = fabsf(targetX - lastX);
		lastX = targetX;
	}
	gameFrames(4000);
	float rest = fabsf(playerViewX - targetX) + fabsf(playerViewZ - targetZ);
	overCommand("tele 3222 3218 0", 5000);
	fprintf(testOut, "gaps_camera open=%.0f steep=%.0f eye=%.1f->%.1f beside=%.0f jumped=%.2f behind=%.2f step=%.3f rest=%.3f\n", open, steep, near, far, beside, jumped, behind, stepMost, rest);
	return open < 140 && steep > 380 && far > near * 2 && beside > open + 5 && jumped < 0.2f && behind > 0.2f && behind < 3.9f && rest < 0.05f;
}

static bool gapsTest(void) {
	overHome();
	bool camera = gapsCameraTest();
	fflush(testOut);
	bool orbs = gapsOrbsTest(), prayer = gapsPrayerTest(), music = gapsMusicTest(), bank = gapsBankTest(), amount = gapsAmountTest();
	fflush(testOut);
	bool friend = gapsFriendTest(), held = gapsHeldTest(), quiet = gapsQuietTest();
	struct mallinfo heap = mallinfo();
	fprintf(testOut, "gaps camera=%d orbs=%d prayer=%d music=%d bank=%d amount=%d friend=%d held=%d quiet=%d heap_kb=%d damage=%ld\n", camera, orbs, prayer, music, bank, amount, friend, held, quiet, (int)(heap.uordblks >> 10), meshCorrupt);
	return camera && orbs && prayer && music && bank && amount && friend && held && quiet && meshCorrupt == 0;
}
