// Self-test of what only the Old 3DS version does: goes round the busiest places, runs about in each, and sees whether
// the squares round the player keep up, and how much of the memory is left at worst.

static u32 oldHeapPeak, oldArenaPeak, oldMeshPeak, oldReachPeak, oldChunkPeak, oldObjectPeak;
static double oldFrameSum, oldFrameWorst, oldParts[PART_COUNT];
static long oldFrames;

static int panelsWrong = 0; // the one put together from what was kept is not as it should be

static int oldMissing(void) {
	SceneWindow want, need;
	stream_window(&want, streamMiddleX, streamMiddleY);
	SceneWindow have = streamHave;
	if (mapThread && !mapJob->more) { // the window is in the next area's places already, and what is there in the last one's
		have = (SceneWindow){.on = 1};
		for (int y = 0; y < SCENE_SECTORS; y++) for (int x = 0; x < SCENE_SECTORS; x++) {
			int nx = x - mapJob->shiftX, ny = y - mapJob->shiftY;
			if (window_has(&streamHave, x, y) && nx >= 0 && ny >= 0 && nx < SCENE_SECTORS && ny < SCENE_SECTORS) have.rows[ny] |= (u16)(1u << nx);
		}
	}
	stream_minus(&need, &want, &have);
	return stream_count(&need);
}

static void oldNote(void) {
	struct mallinfo info = mallinfo();
	if ((u32)info.uordblks > oldHeapPeak) oldHeapPeak = (u32)info.uordblks;
	if ((u32)info.arena > oldArenaPeak) oldArenaPeak = (u32)info.arena;
	if (mesh.poolUsed > oldMeshPeak) oldMeshPeak = (u32)mesh.poolUsed;
	if (mesh.chunkCount > oldChunkPeak) oldChunkPeak = mesh.chunkCount;
	if (mesh.objectCount > oldObjectPeak) oldObjectPeak = mesh.objectCount;
	u32 reach = (u32)meshReach();
	if (reach > oldReachPeak) oldReachPeak = reach;
}

static int oldSlow = 0;

static void oldRun(int ms, bool turns) {
	u64 last = svcGetSystemTick();
	double ran = 0;
	while (ran < ms && aptMainLoop()) {
		double before[PART_COUNT];
		memcpy(before, partMs, sizeof(before));
		long swaps0 = mapSwaps;
		handleInput(0, turns ? KEY_DRIGHT : 0, NO_TOUCH, NO_PAD);
		frameTick(oldFrames ? hudFrameMs : 16.7, testScene);
		u64 now = svcGetSystemTick();
		hudFrameMs = (now - last) / (double)CPU_TICKS_PER_MSEC;
		last = now;
		ran += hudFrameMs;
		oldFrameSum += hudFrameMs;
		if (hudFrameMs > oldFrameWorst) oldFrameWorst = hudFrameMs;
		oldFrames++;
		if (hudFrameMs > 60 && oldSlow < 60) {
			oldSlow++;
			fprintf(testOut, "   slow frame=%.0f input=%.0f online=%.0f (people=%.0f) render=%.0f panel=%.0f (turn=%.0f gpu=%.0f) swap=%ld map=%d steps:%s\n", hudFrameMs, partMs[PART_INPUT] - before[PART_INPUT], partMs[PART_ONLINE] - before[PART_ONLINE], partMs[PART_NPCS] - before[PART_NPCS], partMs[PART_RENDER] - before[PART_RENDER], partMs[PART_PANEL] - before[PART_PANEL], partMs[PART_WAIT] - before[PART_WAIT], partMs[PART_GPU] - before[PART_GPU], mapSwaps - swaps0, mapThread ? 1 + mapJob->more : 0, stepText);
		}
		oldNote();
	}
}

static bool oldTourTest(size_t from, size_t to) {
	static const struct { int x, y; const char* name; } PLACES[] = {{3222, 3218, "lumbridge"}, {3213, 3428, "varrock"}, {3165, 3487, "exchange"}, {2965, 3380, "falador"}, {3093, 3244, "draynor"},
		{3293, 3174, "al_kharid"}, {3093, 3493, "edgeville"}, {2662, 3305, "ardougne"}, {2757, 3478, "camelot"}, {2607, 3093, "yanille"}, {3428, 3538, "canifis"}, {2813, 3440, "catherby"}, {2660, 2660, "pest_control"}, {3213, 3428, "varrock_again"}};
	static const int WAYS[8][2] = {{1, 0}, {1, 0}, {0, 1}, {0, 1}, {-1, 0}, {-1, 0}, {0, -1}, {0, -1}};
	bool all = true;
	stepsOn = true;
	for (size_t i = from; i < to && net.connected; i++) {
		char command[48];
		long pauses = mapPauses, noRoom = mapNoRoom, retries = streamRetries, packs = streamPacks, swaps = mapSwaps;
		oldHeapPeak = oldArenaPeak = oldMeshPeak = oldReachPeak = oldChunkPeak = oldObjectPeak = 0;
		snprintf(command, sizeof(command), "tele %d %d 0", PLACES[i].x, PLACES[i].y);
		net_command(&net, command);
		for (int t = 0; t < 150 && mapPauses == pauses; t++) gameFrames(100);
		pauses = mapPauses;
		long loadMs = mapJob->totalMs, start = nowMs();
		while (oldMissing() && nowMs() - start < 60000) oldRun(50, false);
		long filledMs = nowMs() - start;
		oldRun(3000, false);
		oldFrameSum = oldFrameWorst = 0;
		oldFrames = 0;
		memset(partMs, 0, sizeof(partMs));
		panelsDrawn = 0;
		oldLogHeld = true;
		const long poses0 = npcPosesBuilt, bodies0 = npcModelsBuilt, resets0 = npcPoolResets;
		u64 draws0 = svcGetSystemTick();
		static u8 trial[320 * 240 * 3];
		skinPanel(trial, 320, 0, 0, 320, SCREEN_H);
		double skinMs = (svcGetSystemTick() - draws0) / (double)CPU_TICKS_PER_MSEC;
		draws0 = svcGetSystemTick();
		drawTabBars(trial, 320);
		double tabMs = (svcGetSystemTick() - draws0) / (double)CPU_TICKS_PER_MSEC;
		draws0 = svcGetSystemTick();
		drawMap(trial, 320);
		double mapMs = (svcGetSystemTick() - draws0) / (double)CPU_TICKS_PER_MSEC;
		draws0 = svcGetSystemTick();
		drawPanel(trial, 320);
		double panelMs = (svcGetSystemTick() - draws0) / (double)CPU_TICKS_PER_MSEC;
		static u8 whole[320 * 240 * 3];
		mapPanelPlain = true;
		drawPanel(whole, 320);
		mapPanelPlain = false;
		drawPanel(trial, 320);
		if (memcmp(whole, trial, sizeof(whole)) != 0) panelsWrong++;
		oldRun(5000, true);
		oldLogHeld = false;
		double stillMs = oldFrameSum / oldFrames, stillWorst = oldFrameWorst;
		for (int p = 0; p < PART_COUNT; p++) oldParts[p] = partMs[p] / oldFrames;
		fprintf(testOut, "   poses made=%ld models made=%ld resets=%ld lost=%ld turns=%d put_off=%ld in frames=%ld, script files taken=%ld\n", npcPosesBuilt - poses0, npcModelsBuilt - bodies0, npcPoolResets - resets0, npcPoseLost, poseTurns, posesPut, oldFrames, readyTaken);
		char path[80];
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_old_%s.bmp", PLACES[i].name);
		capture(GFX_TOP, path);
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_old_%s_below.bmp", PLACES[i].name);
		capture(GFX_BOTTOM, path);
		fprintf(testOut, "   front dialog=%d page=%d guide=%d journal=%d screen=%d tab=%d empty=%d kept=%ld\n", dialogInFront(), pageActive(), guideActive(), journalActive(), screenActive(), panelTab, tabEmpty(panelTab), mapPanelCopies);
		int draws = (int)drawCalls, tris = (int)trisSubmitted, missingMost = 0;
		oldFrameSum = oldFrameWorst = 0;
		oldFrames = 0;
		int x = PLACES[i].x, y = PLACES[i].y;
		for (int w = 0; w < 8; w++) for (int s = 0; s < 4; s++) { // 5 tiles in 1.5 seconds is running
			x += WAYS[w][0] * 5;
			y += WAYS[w][1] * 5;
			snprintf(command, sizeof(command), "tele %d %d 0", x, y);
			net_command(&net, command);
			oldRun(1500, false);
			int missing = oldMissing();
			if (missing > missingMost) missingMost = missing;
		}
		double runMs = oldFrameSum / oldFrames, runWorst = oldFrameWorst;
		start = nowMs();
		while ((mapThread || oldMissing()) && nowMs() - start < 60000) oldRun(50, false);
		long caughtMs = nowMs() - start;
		char name[24];
		snprintf(name, sizeof(name), "old_%s", PLACES[i].name);
		integrityFullCheck(name);
		bool ok = !oldMissing() && mapPauses == pauses && mapNoRoom == noRoom && panelsWrong == 0 && meshCorrupt == 0 && guardDamage == 0 && listDamage == 0;
		all &= ok;
		fprintf(testOut, "old %s ok=%d load_ms=%ld filled_ms=%ld caught_ms=%ld missing_most=%d swaps=%ld pauses=%ld no_room=%ld retries=%ld packs=%ld heap_kb=%lu arena_kb=%lu of %lu mesh_kb=%lu reach_kb=%lu of %lu chunks=%lu objects=%lu picks=%d\n", PLACES[i].name, ok, loadMs, filledMs, caughtMs, missingMost,
			mapSwaps - swaps, mapPauses - pauses, mapNoRoom - noRoom, streamRetries - retries, streamPacks - packs, (unsigned long)oldHeapPeak >> 10, (unsigned long)oldArenaPeak >> 10, (unsigned long)__ctru_heap_size >> 10, (unsigned long)oldMeshPeak >> 10, (unsigned long)oldReachPeak >> 10, (unsigned long)meshPoolSize >> 10, (unsigned long)oldChunkPeak, (unsigned long)oldObjectPeak, pickCount);
		fprintf(testOut, "   turning ms=%.1f worst=%.0f input=%.1f online=%.1f people=%.1f render=%.1f (turn=%.1f gpu=%.1f) panel=%.1f panels=%ld draws=%d tris=%d npcs=%d players=%d models=%d | running ms=%.1f worst=%.0f panels_wrong=%d panel_all=%.1f skin=%.1f tabs=%.1f map=%.1f view=%.1f free=%ld spared=%ld mix=%.2f linear_kb=%lu corrupt=%ld guards=%ld list=%ld\n", stillMs, stillWorst, oldParts[PART_INPUT], oldParts[PART_ONLINE], oldParts[PART_NPCS], oldParts[PART_RENDER], oldParts[PART_WAIT], oldParts[PART_GPU], oldParts[PART_PANEL], panelsDrawn,
			draws, tris, net.npcCount, net.playerCount, npcModelCount, runMs, runWorst, panelsWrong, panelMs, skinMs, tabMs, mapMs, RADII[radiusIndex], pacedFree, posesSpared, audioBlocks ? mixMsSum / audioBlocks : 0.0, (unsigned long)linearSpaceFree() >> 10, meshCorrupt, guardDamage, listDamage);
		fflush(testOut);
	}
	return all && net.connected;
}

// The buttons that stand in for a C-stick: the D-pad turns and tilts, and L and R zoom, as fast at any frame rate.
static bool oldPadTest(void) {
	static const struct { u32 key; const char* name; int turn, tilt, zoom; } KEYS[] = {{KEY_DLEFT, "left", -1, 0, 0}, {KEY_DRIGHT, "right", 1, 0, 0},
		{KEY_DUP, "up", 0, 1, 0}, {KEY_DDOWN, "down", 0, -1, 0}, {KEY_L, "l", 0, 0, 1}, {KEY_R, "r", 0, 0, -1}};
	bool all = true;
	gameFrames(500);
	zoom = 15.0f;
	for (size_t i = 0; i < sizeof(KEYS) / sizeof(KEYS[0]); i++) {
		float moved[2];
		bool ok = true;
		for (int slow = 0; slow < 2; slow++) {
			float yaw0 = yaw, tilt0 = pitch, zoom0 = zoom;
			hudFrameMs = slow ? 33.4 : 16.7;
			for (int k = 0; k < (slow ? 4 : 8); k++) handleInput(k ? 0 : KEYS[i].key, KEYS[i].key, NO_TOUCH, NO_PAD);
			float d[3] = {yaw - yaw0, pitch - tilt0, zoom - zoom0};
			const int want[3] = {KEYS[i].turn, KEYS[i].tilt, KEYS[i].zoom};
			moved[slow] = 0;
			for (int k = 0; k < 3; k++) {
				ok &= want[k] == 0 ? fabsf(d[k]) < 0.0001f : d[k] * (float)want[k] > 0.01f;
				if (want[k]) moved[slow] = d[k];
			}
			if (!slow) {
				yaw = yaw0;
				pitch = tilt0;
				zoom = zoom0;
			}
		}
		ok &= fabsf(moved[0] - moved[1]) < 0.02f * fabsf(moved[0]) + 0.001f;
		fprintf(testOut, "old_pad %s ok=%d moved=%.3f slow=%.3f\n", KEYS[i].name, ok, moved[0], moved[1]);
		all &= ok;
		gameFrames(100);
	}
	return all;
}
