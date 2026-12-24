// The hover line, the cursor over the panel, the stick's dead part, and people and objects that fade.

static bool hoverPad(int dx, int dy, bool still) {
	circlePosition p = {(s16)dx, (s16)dy};
	padSettle(&p);
	fprintf(testOut, "pad %d,%d -> %d,%d\n", dx, dy, p.dx, p.dy);
	return still ? !p.dx && !p.dy : (p.dx || p.dy) && abs(p.dx) <= 156 && abs(p.dy) <= 156;
}

static bool hoverTips(void) {
	long people = 0, objects = 0, walks = 0, wrong = 0, none = 0;
	bool pictured = false;
	for (int y = 20; y < 240; y += 12)
		for (int x = 10; x < 400; x += 26) {
			cursorX = (float)x;
			cursorY = (float)y;
			tip.shown = false; // so that it is made again now
			gameFrames(20);
			if (!tip.shown) {
				wrong++;
				continue;
			}
			HoverTip seen = tip;
			if (!seen.entry.label[0]) none++;
			else if (seen.entry.kind == ENTRY_WALK) walks++;
			else if (seen.entry.kind == ENTRY_NPC) people++;
			else objects++;
			if (seen.entry.kind == ENTRY_NPC && !pictured) {
				pictured = true;
				gameFrames(100);
				u8* shot = malloc(FB_BYTES);
				if (!shot) return false;
				captureTop(shot);
				writeBmp(AUTOTEST_DIR "autotest_hover_npc.bmp", shot, 400);
				free(shot);
				fprintf(testOut, "hover '%s' more=%d verts=%d\n", tip.entry.label, tip.more, tipVerts);
			}
		}
	// Leaving out what is far from the line must not lose anything.
	bool same = true;
	for (int y = 40; y < 240 && same; y += 25)
		for (int x = 5; x < 400; x += 39) {
			int hits[MAX_HITS], count = pickObjectsAt(x, y, 400, hits), all = 0;
			CameraBasis c = cameraBasis(400);
			float origin[3] = {c.eyeX, c.eyeY, c.eyeZ}, direction[3], ground = 1000.0f, d;
			int tileX, tileY;
			viewRay(&c, x, y, 400, &direction[0], &direction[1], &direction[2]);
			pickTileAt(x, y, 400, net.plane, &tileX, &tileY, &ground);
			for (int i = 0; i < pickCount; i++) if (!pickList[i].hidden && pickList[i].plane == net.plane && rayHitsBox(origin, direction, &pickList[i], &d) && d <= ground + 0.5f) all++;
			if (count != (all > MAX_HITS ? MAX_HITS : all)) same = false;
		}
	usingSlot = 0;
	usingItem = 1351;
	cursorX = 200;
	cursorY = 2; // the sky, or far off
	tip.shown = false;
	gameFrames(50);
	fprintf(testOut, "using '%s' more=%d\n", tip.entry.label, tip.more);
	bool use = strncmp(tip.entry.label, "Use ", 4) == 0 || tip.entry.kind == ENTRY_WALK;
	usingSlot = -1;
	fprintf(testOut, "tips people=%ld objects=%ld walks=%ld none=%ld missing=%ld ms_max=%.2f ms_avg=%.2f same=%d\n", people, objects, walks, none, wrong, tipMsMax, tipMsSum / tipsMade, same);
	if (!same) return false;
	return people + objects > 0 && walks > 0 && !wrong && use;
}

// The picture on screen with its cursor taken off has to be the one without.
static bool hoverArrow(void) {
	bool before = gameOnBottom;
	gameOnBottom = true;
	panelDirty = true;
	gameFrames(300);
	int spots[5][2] = {{1, 1}, {398, 2}, {397, 238}, {2, 237}, {200, 120}};
	long wrong = 0, moves = arrowMoves, frames = 0;
	touchPosition none = {0, 0};
	for (int i = 0; i < 5; i++) {
		cursorX = (float)spots[i][0];
		cursorY = (float)spots[i][1];
		gameFrames(60);
		for (int k = 0; k < 20; k++) {
			circlePosition pad = {(s16)(i % 2 ? -100 : 100), (s16)(i < 2 ? -90 : 90)};
			handleInput(0, 0, none, pad);
			gameFrames(1);
			frames++;
			if (!arrowOn) wrong++;
		}
	}
	moves = arrowMoves - moves;
	capture(GFX_TOP, AUTOTEST_DIR "autotest_hover_other.bmp");
	writeBmp(AUTOTEST_DIR "autotest_hover_panel.bmp", arrowOn, 400);
	u8* clean = malloc(FB_BYTES);
	long different = -1;
	if (clean && arrowOn) {
		arrowCopy(true);
		memcpy(clean, arrowOn, FB_BYTES);
		drawPanel(clean, 400);
		different = 0;
		int box[4] = {400, 240, -1, -1};
		for (int i = 0; i < FB_BYTES; i += 3) {
			if (memcmp(clean + i, arrowOn + i, 3) == 0) continue;
			int x = i / 720, y = 239 - i / 3 % 240;
			different++;
			if (x < box[0]) box[0] = x;
			if (y < box[1]) box[1] = y;
			if (x > box[2]) box[2] = x;
			if (y > box[3]) box[3] = y;
		}
		fprintf(testOut, "arrow at %d,%d differs %d,%d to %d,%d\n", arrowX, arrowY, box[0], box[1], box[2], box[3]);
		arrowPut(arrowOn);
	}
	free(clean);
	gameOnBottom = before;
	panelDirty = true;
	gameFrames(300);
	fprintf(testOut, "arrow frames=%ld moves=%ld lost=%ld left_behind=%ld\n", frames, moves, wrong, different);
	return moves > frames / 2 && !wrong && different >= 0 && different < 400;
}

static bool hoverFade(const char* name, int x, int y, int plane, bool wanted) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d %d", x, y, plane);
	overCommand(command, 3000);
	for (int i = 0; i < 200 && (mapThread || !mapLoaded); i++) gameFrames(100);
	gameFrames(6000);
	long before = fadedPoses, rooms = movingNoRoom;
	gameFrames(6000);
	int bodies = 0, moving = 0;
	for (int i = 0; i < npcModelCount; i++) bodies += npcModels[i].cornerBone != NULL;
	for (int k = 0; k < 2; k++) for (int i = 0; i < movingSet(k)->modelCount; i++) moving += movingSet(k)->models[i].users && movingSet(k)->models[i].cornerBone;
	u8* shot = malloc(FB_BYTES);
	if (!shot) return false;
	captureTop(shot);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_fade_%s.bmp", name);
	writeBmp(path, shot, gameOnBottom ? 320 : 400);
	free(shot);
	fprintf(testOut, "fade %s poses=%ld bodies=%d of %d moving=%d on=%d no_room=%ld ms=%.1f linear_kb=%lu\n", name, fadedPoses - before, bodies, npcModelCount, moving, movingOnCount, movingNoRoom - rooms, movingMsMax, (unsigned long)(linearSpaceFree() >> 10));
	fflush(testOut);
	return !wanted || fadedPoses > before;
}

static bool hoverFocusTest(void) {
	overHome();
	gameOnBottom = false;
	bool pad = hoverPad(0, 0, true) & hoverPad(20, -22, true) & hoverPad(35, 0, true) & hoverPad(45, 0, false) & hoverPad(-156, 0, false) & hoverPad(110, 110, false);
	bool tips = hoverTips(), arrow = hoverArrow();
	bool fade = hoverFade("river", 3240, 3245, 0, false);
	fade &= hoverFade("shades", 3488, 3290, 0, true);
	fade &= hoverFade("party", 3046, 3378, 0, false);
	fade &= hoverFade("tzhaar", 2445, 5170, 0, false);
	overCommand("tele 3222 3218 0", 5000);
	fprintf(testOut, "hover pad=%d tips=%d arrow=%d fade=%d corrupt=%d\n", pad, tips, arrow, fade, meshCorrupt);
	return pad && tips && arrow && fade && meshCorrupt == 0;
}
