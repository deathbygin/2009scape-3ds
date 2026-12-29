// Plays by itself against the server inside, and measures both. Then the player may go on.
static char spReport[16384];
static int spLength = 0;
static bool* spReady;
static bool spQuit = false, spShots = false;

static void spSay(const char* format, ...) {
	char line[200];
	va_list list;
	va_start(list, format);
	vsnprintf(line, sizeof(line), format, list);
	va_end(list);
	int n = snprintf(spReport + spLength, sizeof(spReport) - spLength, "%s\n", line);
	if (n > 0 && spLength + n < (int)sizeof(spReport)) spLength += n;
	FILE* f = fopen(SP_FOLDER "/result.txt", "w");
	if (f) {
		fwrite(spReport, 1, spLength, f);
		fclose(f);
	}
}

// What one part of the script saw. Building a map with nothing to show meanwhile is left out of the frames.
#define SP_FRAMES 12000
static float spFrameMs[SP_FRAMES];
static struct { int frames, tick, hits, shorts; long swaps, pauses, builds; double cpu; } spPart;
static double spLast = 0;

static void spFrame(double ms) {
	if (spPart.frames < SP_FRAMES) spFrameMs[spPart.frames++] = (float)ms;
}

static int spByFloat(const void* a, const void* b) { float x = *(const float*)a, y = *(const float*)b; return x < y ? -1 : x > y; }
static int spByInt(const void* a, const void* b) { u32 x = *(const u32*)a, y = *(const u32*)b; return x < y ? -1 : x > y; }

static void spBegin(void) {
	memset(&spPart, 0, sizeof(spPart));
	spPart.tick = spTickCount;
	spPart.swaps = mapSwaps;
	spPart.pauses = mapPauses;
	spLast = vm_ms();
}

static void spEnd(const char* name) {
	int n = spPart.frames, t = spTickCount - spPart.tick, over50 = 0, over200 = 0;
	double sum = 0, ticks = 0, clean = 0;
	if (n == 0) return;
	for (int i = 0; i < n; i++) {
		sum += spFrameMs[i];
		over50 += spFrameMs[i] > 50;
		over200 += spFrameMs[i] > 200;
	}
	qsort(spFrameMs, n, 4, spByFloat);
	u32* s = malloc((t + 1) * 4);
	int late = 0;
	for (int i = 0; i < t; i++) {
		SpTick* k = &spTicks[spPart.tick + i];
		s[i] = k->us;
		ticks += k->us / 1000.0;
		late += k->us + k->gcUs > 600000;
		if (k->gcUs / 1000.0 > clean) clean = k->gcUs / 1000.0;
	}
	qsort(s, t, 4, spByInt);
	spSay("%-10s fps %4.1f  mid %3.0f 99%% %4.0f worst %5.0f  >50 %4d >200 %3d | tick %5.0f mid %4.0f 95%% %5.0f worst %5.0f late %d/%d clean %3.0f | maps %ld+%ld npc %d", name, n * 1000 / sum,
		spFrameMs[n / 2], spFrameMs[(int)(n * .99)], spFrameMs[n - 1], over50, over200, t ? ticks / t : 0, t ? s[t / 2] / 1000.0 : 0, t ? s[(int)(t * .95)] / 1000.0 : 0,
		t ? s[t - 1] / 1000.0 : 0, late, t, clean, mapSwaps - spPart.swaps, mapPauses - spPart.pauses, net.npcCount);
	free(s);
	if (spShots) {
		char path[80];
		snprintf(path, sizeof(path), SP_FOLDER "/%s.bmp", name);
		capture(GFX_TOP, path);
		snprintf(path, sizeof(path), SP_FOLDER "/%s_low.bmp", name);
		capture(GFX_BOTTOM, path);
	}
	spBegin();
}

// One frame as the game's own loop does it, with the camera going round slowly. False once it is over.
static bool spStep(void) {
	if (spQuit || spFailed || !aptMainLoop()) return false;
	hidScanInput();
	if (hidKeysDown() & KEY_START) {
		spQuit = true;
		return false;
	}
	double now = vm_ms(), ms = now - spLast;
	spLast = now;
	if (ms > 0 && ms < 60000) spFrame(ms);
	yaw += (float)((ms > 100 ? 100 : ms) * 0.0004);
	handleInput(0, 0, NO_TOUCH, NO_PAD);
	idleTick(true);
	frameTick(ms, spReady);
	return online;
}

static bool spRun(int ms) {
	double end = vm_ms() + ms;
	while (vm_ms() < end) if (!spStep()) return false;
	return true;
}

static void spCommand(const char* text) {
	if (!online) return;
	net_command(&net, text);
	spRun(700);
}

// Goes there and tells how long until the server moved us, and until the land was there.
static void spTele(int x, int y, bool say) {
	char text[40];
	snprintf(text, sizeof(text), "tele %d %d 0", x, y);
	double start = vm_ms(), moved = 0, shown = 0, stepAt = start;
	net_command(&net, text);
	while (vm_ms() - start < 30000) {
		long pauses = mapPauses;
		stepAt = vm_ms();
		if (!spStep()) return;
		if (!moved && abs(net_world_x(&net) - x) < 4 && abs(net_world_y(&net) - y) < 4) moved = mapPauses != pauses ? vm_ms() - mapJob->totalMs : stepAt;
		if (moved && mapLoaded && mapHasPlayer() && !net.rebuildPending) {
			shown = vm_ms();
			break;
		}
	}
	int from = spPart.frames;
	double at = vm_ms();
	spRun(5000);
	if (say) spSay("  to %d,%d: server %.1f s, map %.1f s, then fps %.0f, npc %d", x, y, moved ? (moved - start) / 1000 : -1, shown ? (shown - moved) / 1000 : -1, (spPart.frames - from) * 1000 / (vm_ms() - at), net.npcCount);
}

static void spWander(int ms) {
	static const int D[8][2] = {{6, 0}, {6, 6}, {0, 8}, {-6, 6}, {-8, 0}, {-6, -6}, {0, -8}, {6, -6}};
	double end = vm_ms() + ms;
	int x = net_world_x(&net), y = net_world_y(&net);
	for (int k = 0; vm_ms() < end; k++) {
		net_walk(&net, x + D[k & 7][0], y + D[k & 7][1], 1);
		if (!spRun(2400)) return;
	}
}

static void spFight(int ms, const int* kinds) {
	double end = vm_ms() + ms;
	while (vm_ms() < end) {
		int best = -1, least = 1 << 30;
		for (int i = 0; i < net.npcCount; i++) for (const int* k = kinds; *k; k++) if (net.npcs[i].type == *k) {
			int dx = net.npcs[i].x - net.localX, dy = net.npcs[i].y - net.localY, d = dx * dx + dy * dy;
			if (d < least) {
				least = d;
				best = net.npcs[i].index;
			}
		}
		if (best >= 0) net_npc_action(&net, 1, best);
		if (!spRun(3000)) return;
	}
}

// Runs along open land, with new maps built on the way. Tells the least land that was left ahead.
static void spGo(int toX, int most) {
	double start = vm_ms(), asked = 0;
	int from = net_world_x(&net), least = 1000;
	while (vm_ms() - start < most && abs(toX - net_world_x(&net)) > 2) {
		int dx = toX - net_world_x(&net);
		if (vm_ms() - asked > 1500) {
			net_walk(&net, net_world_x(&net) + (dx > 18 ? 18 : dx < -18 ? -18 : dx), 3525, true);
			asked = vm_ms();
		}
		if (!spStep()) return;
		int left = landLeft(dx > 0 ? 1 : -1, 0);
		if (left < least) least = left;
	}
	int went = abs(net_world_x(&net) - from);
	spSay("  at %d,%d, text '%s'", net_world_x(&net), net_world_y(&net), net.lastMessage);
	spSay("  ran %d tiles, %.0f ms each, land left at least %d of %d, energy %d", went, (vm_ms() - start) / (went ? went : 1), least, RADII[radiusIndex], net.runEnergy);
}

static bool spLogin(void) {
	strcpy(username, "bench1");
	strcpy(password, "password1");
	strcpy(serverHost, "127.0.0.1");
	double start = vm_ms();
	showMessage("Entering the world...");
	if (!goOnline()) {
		spSay("Login failed: %s", statusLine);
		return false;
	}
	double in = vm_ms();
	*spReady = loadFromServer();
	spSay("Logged in: server %.1f s, map %.1f s", (in - start) / 1000, (vm_ms() - in) / 1000);
	spLast = vm_ms();
	spRun(3000);
	if (net.inLobby) net_play(&net);
	return spRun(3000);
}

static bool spScript(void) {
	static const int COWS[] = {81, 397, 1766, 1767, 1768, 0};
	static const int TOWNS[15][2] = {{3213, 3428}, {2964, 3378}, {3093, 3493}, {2757, 3477}, {2662, 3305}, {3165, 3487}, {3293, 3174}, {2606, 3093}, {2957, 3214}, {2852, 2955}, {3222, 3218}, {2946, 3368}, {3087, 3250}, {2809, 3440}, {2725, 3485}};
	spBegin();
	if (!spLogin()) return false;
	spCommand("setattribute /save:tutorial:stage 73");
	spCommand("setattribute /save:tutorial:complete true");
	spCommand("tele 3222 3218 0");
	spRun(4000);
	spEnd("first");
	endSession();
	*spReady = false;
	showMessage("Entering the world once more...");
	svcSleepThread(12000000000ll);
	titleFree();
	if (!spLogin()) return false;
	spCommand("max");
	spCommand("god");
	spTele(3222, 3218, true);
	spRun(3000);
	spPaused = true;
	for (int i = 0; i < 100 && !spParked; i++) spRun(20);
	spBegin();
	spRun(9000);
	spEnd("no_server");
	spPaused = false;
	spRun(2000);
	spBegin();
	spRun(16000);
	spEnd("lumbridge");
	struct stat st;
	if (stat(SP_FOLDER "/quick.txt", &st) == 0) return true; // only to try the end
	spWander(20000);
	spSay("  walked to %d,%d", net_world_x(&net), net_world_y(&net));
	spEnd("walking");
	spTele(3257, 3267, true);
	spBegin();
	spFight(20000, COWS);
	spEnd("cows");
	for (int pass = 0; pass < 3; pass++) {
		if (pass == 2) spFirst(false);
		spSay(pass == 2 ? "Travel, maps before the server:" : "Travel, the server before maps:");
		for (int i = 0; i < 5; i++) spTele(TOWNS[pass * 5 + i][0], TOWNS[pass * 5 + i][1], true);
		spEnd(pass == 2 ? "travel_m" : pass ? "travel_s" : "travel");
	}
	spFirst(true);
	for (int pass = 0; pass < 2; pass++) {
		spTele(3222, 3218, false);
		spTele(pass ? 3136 : 3060, 3525, false);
		spFirst(pass == 0);
		spSay(pass ? "Running, maps before the server:" : "Running, the server before maps:");
		spBegin();
		spGo(pass ? 3060 : 3136, 45000);
		spEnd(pass ? "running_m" : "running_s");
	}
	spFirst(true);
	spTele(2528, 2912, true);
	spBegin();
	spRun(12000);
	spEnd("crowd");
	spTele(3222, 3218, true);
	return online;
}

static bool spPlay(bool* ready) {
	struct stat st;
	spReady = ready;
	spShots = stat(SP_FOLDER "/shots.txt", &st) == 0;
	titleFree();
	spSay("Singleplayer test 3, the game and the server together, view %d, limit %d", RADII[radiusIndex], prefs[PREF_FPS]);
	if (spFailed) {
		spSay("THE SERVER DID NOT START, see log.txt");
		return false;
	}
	spSay("World loaded in %.1f s. Memory: room for maps %.1f MB, GPU memory free %lu KB, server's part of the heap %.1f MB, game's %.1f MB", spLoadMs / 1000, meshPoolSize / 1048576.0, (unsigned long)(linearSpaceFree() >> 10), spHeapUsed / 1048576.0, spHeap().uordblks / 1048576.0);
	bool ok = spScript();
	if (spFailed) spSay("THE SERVER STOPPED, see log.txt");
	else if (!ok) spSay(spQuit ? "Stopped with START" : "The connection ended");
	spSay("Heap at most %.1f of 68 MB, long-lived memory %.1f MB, clean-ups %lu, card %lu pages", mallinfo().arena / 1048576.0, vm.live / 1048576.0, (unsigned long)vm.gcs, (unsigned long)vm.reads);
	spSay("Script finished.");
	if (!ok || spShots) return false;
	aptSetHomeAllowed(true);
	net_command(&net, "ungod");
	quitOpen = false;
	if (net.onMessage) net.onMessage("The test is done. You can play on, or close the game with Start.");
	spBegin();
	return true;
}

// Lets the server save the character before the program ends.
static void spStop(void) {
	aptSetHomeAllowed(false);
	if (spPart.frames > 60) spEnd("free_play");
	bool playing = online;
	if (net.sock > 0) endSession();
	if (playing && !spFailed) {
		showMessage("Saving your character...");
		svcSleepThread(8000000000ll);
	}
	struct stat st;
	spSay("Saved character: %s", stat(SP_FOLDER "/data/players/bench1.json", &st) ? "MISSING" : "yes");
	spPaused = true;
	for (int i = 0; i < 300 && !spParked && !spFailed; i++) svcSleepThread(10000000);
	FILE* f = fopen(SP_FOLDER "/ticks.csv", "w");
	if (f) {
		for (int i = 0; i < spTickCount; i++) fprintf(f, "%lu,%lu,%lu,%lu\n", spTicks[i].us, spTicks[i].gcUs, spTicks[i].readUs, spTicks[i].live);
		fclose(f);
	}
	if (vm_log) fflush(vm_log);
	spSay("Finished.");
}
