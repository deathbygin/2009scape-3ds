// Focus test for movement and bodies: walking round corners at the original's pace, leaning on slopes, actions that wait
// for walking to end or stop at a step, an NPC's own health bar, and who is drawn on a shared tile.

// Walks to a tile and watches every picture on the way. Returns how long it took, or -1 if they did not get there.
static long moveWalk(int dx, int dy, int run, float* worst, int* turns, bool* backwards) {
	int toX = net_world_x(&net) + dx, toY = net_world_y(&net) + dy;
	float startX = net.self.viewX, startY = net.self.viewY, lastX = startX, lastY = startY, far = 0;
	int angle = -1;
	*worst = 0;
	*turns = 0;
	*backwards = false;
	net_walk(&net, toX, toY, run);
	long began = 0;
	for (int t = 0; t < 900; t++) {
		double before = nowMs();
		gameFrames(1);
		float x = net.self.viewX, y = net.self.viewY, step = fmaxf(fabsf(x - lastX), fabsf(y - lastY));
		if (step > 0 && !began) began = (long)before;
		float speed = step / (float)((nowMs() - before) / 1000.0);
		if (speed > *worst && speed < 1000) *worst = speed;
		float gone = fabsf(x - startX) + fabsf(y - startY);
		if (gone < far - 0.02f) *backwards = true;
		if (gone > far) far = gone;
		if (step > 0 && net.self.angle != angle) {
			angle = net.self.angle;
			(*turns)++;
		}
		lastX = x;
		lastY = y;
		if (net_world_x(&net) == toX && net_world_y(&net) == toY && net.self.pathCount == 0 && x == net.localX + 0.5f && y == net.localY + 0.5f) return (long)nowMs() - began;
	}
	return -1;
}

static bool moveWalkTest(void) {
	float worst[3];
	int turns[3];
	bool back[3];
	overCommand("tele 3165 3487 0", 7000); // open ground at the exchange
	if (runMode) tapWidget(WIDGET_RUN); // which an earlier test can have left on
	for (int t = 0; t < 30 && runMode; t++) gameFrames(100);
	long straight = moveWalk(0, -8, 0, &worst[0], &turns[0], &back[0]);
	gameFrames(1500);
	long running = moveWalk(0, 8, 1, &worst[1], &turns[1], &back[1]);
	gameFrames(1500);
	long corner = moveWalk(3, -7, 0, &worst[2], &turns[2], &back[2]);
	gameFrames(1500);
	fprintf(testOut, "walk straight_ms=%ld turns=%d back=%d fastest=%.1f run_ms=%ld turns=%d back=%d fastest=%.1f corner_ms=%ld turns=%d back=%d fastest=%.1f\n",
		straight, turns[0], back[0], worst[0], running, turns[1], back[1], worst[1], corner, turns[2], back[2], worst[2]);
	fflush(testOut);
	return straight > 4000 && straight < 6500 && running > 1800 && running < 3800 && corner > 3400 && corner < 6500 && turns[2] >= 2 && !back[0] && !back[1] && !back[2];
}

static bool moveActionTest(void) {
	// 623 waits for the steps before it, and any step ends 618.
	NetNpc* n = &net.self;
	int held = 0, early = 0;
	bool played = false, ended = false, started = false;
	int toY = net_world_y(&net) + 3; // the last step has to be known, or the next one ends the action
	net_walk(&net, net_world_x(&net), toY, 0);
	for (int t = 0; t < 300 && !(net_world_y(&net) == toY && n->pathCount > 0); t++) gameFrames(20);
	n->pendingSeq = 623;
	n->pendingDelay = 0;
	for (int t = 0; t < 300 && !played; t++) {
		gameFrames(20);
		if (n->seqId != 623) continue;
		if (n->actionSteps > 0) {
			held++;
			if (n->seqFrame > 0 || n->seqDelay == 0) early++;
		} else if (n->seqDelay == 0) {
			played = true;
		}
	}
	fprintf(testOut, "action waits looptype=%d movetype=%d delay=%d\n", anim_get_seq(623)->looptype, anim_get_seq(623)->movetype, (int)anim_get_seq(623)->delays[0]);
	gameFrames(4000);
	n->pendingSeq = 618;
	n->pendingDelay = 0;
	for (int t = 0; t < 100 && !started; t++) {
		gameFrames(20);
		started = n->seqId == 618;
	}
	net_walk(&net, net_world_x(&net), net_world_y(&net) - 3, 0);
	for (int t = 0; t < 100 && started && !ended; t++) {
		gameFrames(20);
		ended = n->seqId != 618;
	}
	bool steps = n->pathCount > 0;
	gameFrames(3000);
	fprintf(testOut, "actions held=%d early=%d played=%d started=%d ended=%d by_step=%d\n", held, early, played, started, ended, steps);
	return held > 0 && early == 0 && played && started && ended && steps;
}

// The nearest tile where broad feet would lean most, in world coordinates.
static float moveSlope(int* x, int* y) {
	float best = 0;
	for (int i = 20; i < 84; i++)
		for (int j = 20; j < 84; j++) {
			float a = groundHeight(net.plane, i - 0.5f, j + 0.5f), b = groundHeight(net.plane, i + 1.5f, j + 0.5f), c = groundHeight(net.plane, i + 0.5f, j - 0.5f), d = groundHeight(net.plane, i + 0.5f, j + 1.5f);
			float slope = fmaxf(fabsf(b - a), fabsf(d - c)), bend = fabsf(a + b - c - d);
			if (slope - bend <= best || slope > 0.8f) continue;
			best = slope - bend;
			*x = i + (net.zoneX - 6) * 8;
			*y = j + (net.zoneY - 6) * 8;
		}
	return best;
}

static NetNpc* moveFind(int type) {
	for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].type == type) return &net.npcs[i];
	return NULL;
}

static bool moveTiltTest(void) {
	char line[64];
	int x = 0, y = 0;
	overCommand("tele 2890 3480 0", 7000); // hills by the Druids' circle
	float slope = moveSlope(&x, &y);
	snprintf(line, sizeof(line), "tele %d %d 0", x, y);
	overCommand(line, 6000);
	overCommand("ov one 59 0 0", 300);
	overCommand("ov one 55 0 0", 5000);
	NetNpc *spider = moveFind(59), *dragon = moveFind(55);
	Placing s, d;
	bool leans = spider && tiltOf(spider, &s), dragonLeans = dragon && tiltOf(dragon, &d);
	bool upright = !tiltOf(&net.self, &(Placing){0});
	// Under its four corners the leaning body has to be near the ground, and far closer than an upright one would be.
	float off = 0, flat = 0;
	if (leans) {
		float turn = 2.0f * (float)M_PI / 2048.0f, c = cosf(s.yaw * turn), sn = sinf(s.yaw * turn);
		for (int i = 0; i < 4; i++) {
			float across = (i & 1 ? 64.0f : -64.0f), along = (i & 2 ? 64.0f : -64.0f);
			float py = -along * sinf(s.pitch * turn), pz = along * cosf(s.pitch * turn);
			float px = across * cosf(s.roll * turn) + py * sinf(s.roll * turn);
			py = py * cosf(s.roll * turn) - across * sinf(s.roll * turn);
			float wx = s.x + (px * c + pz * sn) / 128.0f, wy = s.y + (pz * c - px * sn) / 128.0f;
			float ground = groundHeight(net.plane, wx, wy) * 128.0f;
			off += fabsf(s.height - py - ground) / 4;
			flat += fabsf(groundHeight(net.plane, s.x, s.y) * 128.0f - ground) / 4;
		}
	}
	float yawWas = yaw, pitchWas = pitch, zoomWas = zoom;
	pitch = 0.3f;
	zoom = 7;
	selfHidden = true;
	overCommand("ov one 59 1 0", 2500);
	int drawn = 0;
	for (int i = 0; i < 4; i++) {
		char path[96];
		yaw = i * (float)M_PI / 2;
		gameFrames(150);
		if (tiltsDrawn > drawn) drawn = tiltsDrawn;
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_tilt_%d.bmp", i);
		capture(gameScreen(), path);
	}
	selfHidden = false;
	yaw = yawWas;
	pitch = pitchWas;
	zoom = zoomWas;
	fprintf(testOut, "tilt at=%d,%d slope=%.2f spider=%d pitch=%d roll=%d off=%.1f flat=%.1f dragon=%d drawn=%d self_upright=%d\n", x, y, slope, leans, leans ? s.pitch : -1, leans ? s.roll : -1, off, flat, dragonLeans, drawn, upright);
	overCommand("ov crowd 0 0 0", 1000);
	return leans && dragonLeans && drawn >= 2 && upright && flat > 5 && off < flat * 0.4f;
}

static bool moveHeadsTest(void) {
	overCommand("tele 3222 3218 0", 6000);
	overCommand("ov one 8133 3 2", 300);
	overCommand("ov one 8349 -5 2", 300);
	overCommand("ov one 1 1 -2", 300);
	overCommand("ov one 171 1 -2", 6000);
	NetNpc *beast = moveFind(8133), *demon = moveFind(8349), *gnome = moveFind(171), *man = NULL;
	for (int i = 0; gnome && i < net.npcCount; i++) if (net.npcs[i].type == 1 && net.npcs[i].x == gnome->x && net.npcs[i].y == gnome->y) man = &net.npcs[i];
	const RunSprite* bars = beast ? barsOf(npcShown(8133)) : NULL;
	bool own = bars && bars != hitBars && bars[0].width != hitBars[0].width;
	int raised = demon ? headTop(demon, npcShown(8349)) : 0;
	bool first = gnome && man && !gnome->crowded && man->crowded;
	overCommand("ov hurt", 900);
	bool shown = beast && (s32)(beast->barUntil - (u32)nowMs()) > 0;
	capture(gameScreen(), AUTOTEST_DIR "autotest_heads.bmp");
	fprintf(testOut, "heads beast=%d own_bar=%d width=%d,%d demon=%d raised=%d shown=%d first=%d\n", beast != NULL, own, bars ? bars[0].width : 0, hitBars[0].width, demon != NULL, raised, shown, first);
	overCommand("ov crowd 0 0 0", 1000);
	return own && raised == 400 && shown && first;
}

static bool moveTest(void) {
	overHome();
	bool walks = moveWalkTest(), actions = moveActionTest();
	fflush(testOut);
	bool tilts = moveTiltTest();
	fflush(testOut);
	bool heads = moveHeadsTest();
	fprintf(testOut, "move walks=%d actions=%d tilts=%d heads=%d\n", walks, actions, tilts, heads);
	return walks && actions && tilts && heads;
}
