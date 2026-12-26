// The test route: starts when there is a file old3ds_bench_on.txt beside the game's others. It needs no server and nobody at the
// buttons. It looks all round in six places and walks through each, the same way every time, so that two versions can be compared
// on a console. What it finds goes to old3ds_bench.txt. Start stops it.

#define ROUTE_SWITCH AUTOTEST_DIR "old3ds_bench_on.txt"
#define ROUTE_FILE AUTOTEST_DIR "old3ds_bench.txt"
#define ROUTE_TURN_MS 6000.0
#define ROUTE_WALK_TILES 30.0f
#define ROUTE_WALK_SPEED 3.33f // tiles in a second, as running

static struct {
	long frames, late, slow;
	double ms, worst, work, cpu, gpu, tris, draws, view;
} route;

static double routeBefore[PART_COUNT];
static u64 routeLast = 0;

static void routeClear(void) {
	memset(routeBefore, 0, sizeof(routeBefore));
	memset(&route, 0, sizeof(route));
	memset(partMs, 0, sizeof(partMs));
}

// One picture, as the game makes it but without anyone in it. Returns how long it took, or below 0 to stop.
static double routeFrame(double lastMs) {
	if (!aptMainLoop()) return -1;
	hidScanInput();
	if (hidKeysDown() & KEY_START) return -1;
	if (!routeLast) routeLast = svcGetSystemTick();
	stepsBegin();
	viewAdapt(lastMs);
	if (mapFinishBackground(false) < 0) return -1;
	step("mapFinishBackground");
	streamUpdate();
	step("stream");
	u64 since = partBegin();
	renderGame(true);
	partEnd(PART_RENDER, since);
	u64 now = svcGetSystemTick();
	double ms = (now - routeLast) / (double)CPU_TICKS_PER_MSEC;
	routeLast = now;
	hudFrameMs = ms;
	slowNote(ms, routeBefore, mapThread ? 1 + mapJob->more : 0);
	memcpy(routeBefore, partMs, sizeof(routeBefore));
	route.frames++;
	route.ms += ms;
	if (ms > route.worst) route.worst = ms;
	if (ms > 37) route.late++;
	if (ms > 51) route.slow++;
	route.work += ms - (pacedMs < ms ? pacedMs : ms);
	route.cpu += C3D_GetProcessingTime();
	route.gpu += C3D_GetDrawingTime();
	route.tris += trisSubmitted;
	route.draws += drawCalls;
	route.view += RADII[radiusIndex];
	return ms;
}

static void routeWrite(FILE* f, const char* place, const char* what) {
	const double n = route.frames ? route.frames : 1;
	fprintf(f, "%-10s %-8s fps=%.1f avg=%.1f worst=%.0f over_37=%ld over_51=%ld of=%ld work=%.1f cpu=%.1f gpu=%.1f tris=%.0f draws=%.0f view=%.1f\n", place, what, route.ms > 0 ? 1000.0 * n / route.ms : 0.0, route.ms / n, route.worst, route.late, route.slow, route.frames,
		route.work / n, route.cpu / n, route.gpu / n, route.tris / n, route.draws / n, route.view / n);
	for (int i = 0; i < slowCount; i++) fprintf(f, "    %s\n", slowLines[i]);
	slowCount = 0;
	slowMissed = 0;
	fflush(f);
}

static void routeTell(const char* place, int at, int of) {
	snprintf(statusLine, sizeof(statusLine), "Test route %d of %d: %s. Start stops it.", at, of, place);
	panelPresent();
}

static void runRoute(void) {
	static const struct { int x, y; const char* name; } PLACES[] = {{3222, 3218, "lumbridge"}, {3213, 3428, "varrock"}, {3165, 3487, "exchange"}, {2965, 3380, "falador"}, {3093, 3244, "draynor"}, {2662, 3305, "ardougne"}};
	static const struct { int radius; const char* name; } TURNS[] = {{0, "turn_9"}, {1, "turn_12"}, {2, "turn_15"}};
	const int count = sizeof(PLACES) / sizeof(PLACES[0]);
	FILE* f = fopen(ROUTE_FILE, "w");
	if (!f) return;
	bool isNew = false, stopped = false;
	APT_CheckNew3DS(&isNew);
	fprintf(f, "# new3ds=%d built " __DATE__ " heap=%lu KB linear free=%lu KB system core share=%d\n", isNew, (unsigned long)__ctru_heap_size >> 10, (unsigned long)linearSpaceFree() >> 10, systemCoreShare);
	stepsOn = true;
	const int chosen = radiusIndex;
	for (int p = 0; p < count && !stopped; p++) {
		const int zoneX = PLACES[p].x >> 3, zoneY = PLACES[p].y >> 3, x = PLACES[p].x - (zoneX - 6) * 8, y = PLACES[p].y - (zoneY - 6) * 8;
		routeTell(PLACES[p].name, p + 1, count);
		pitch = 0.6f;
		zoom = 13.0f;
		yaw = 0;
		radiusIndex = 1;
		if (!loadZone(zoneX, zoneY, NULL, 0, NULL, x, y, 0, PLACES[p].name)) {
			fprintf(f, "%s failed: %s\n", PLACES[p].name, statusLine);
			break;
		}
		coordZoneX = zoneX;
		coordZoneY = zoneY;
		fprintf(f, "# %s\n", loadReport);
		playerViewX = targetX;
		playerViewZ = targetZ;
		routeTell(PLACES[p].name, p + 1, count);
		double ms = 33.3;
		routeClear();
		routeLast = 0;
		long since = nowMs(), quiet = 0; // until all the squares round the place are there
		while (!stopped && nowMs() - since < 60000 && quiet < 30) {
			stopped = (ms = routeFrame(ms)) < 0;
			quiet = mapThread ? 0 : quiet + 1;
		}
		routeWrite(f, PLACES[p].name, "filling");
		viewHeld = true;
		for (size_t t = 0; t < sizeof(TURNS) / sizeof(TURNS[0]) && !stopped; t++) {
			radiusIndex = TURNS[t].radius;
			for (int i = 0; i < 6 && !stopped; i++) stopped = (ms = routeFrame(ms)) < 0;
			routeClear();
			slowCount = 0;
			for (double gone = 0; gone < ROUTE_TURN_MS && !stopped; gone += ms) {
				yaw = (float)(gone / ROUTE_TURN_MS * 2.0 * M_PI);
				stopped = (ms = routeFrame(ms)) < 0;
			}
			routeWrite(f, PLACES[p].name, TURNS[t].name);
		}
		viewHeld = false;
		radiusIndex = 1;
		routeClear();
		for (float gone = 0; gone < ROUTE_WALK_TILES * 2 && !stopped;) { // east and back, looking the way it goes
			const bool back = gone >= ROUTE_WALK_TILES;
			const float at = back ? ROUTE_WALK_TILES * 2 - gone : gone;
			yaw = back ? (float)M_PI / 2 : -(float)M_PI / 2;
			targetX = playerViewX = x + 0.5f + at;
			targetH += (groundHeight(0, targetX, -targetZ) - targetH) * 0.2f;
			stopped = (ms = routeFrame(ms)) < 0;
			if (!stopped) gone += (float)(ms > 100 ? 100 : ms) * 0.001f * ROUTE_WALK_SPEED;
		}
		routeWrite(f, PLACES[p].name, "walk");
	}
	struct mallinfo info = mallinfo();
	fprintf(f, "%s heap used=%lu KB, reached=%lu KB\n", stopped ? "STOPPED" : "FINISHED", (unsigned long)info.uordblks >> 10, (unsigned long)info.arena >> 10);
	fclose(f);
	radiusIndex = chosen;
	stepsOn = oldLogOn;
	snprintf(statusLine, sizeof(statusLine), stopped ? "Test route stopped." : "Test route finished: old3ds_bench.txt");
	panelPresent();
	svcSleepThread(3000 * 1000000LL);
}
