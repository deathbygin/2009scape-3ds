// Connected play: login, scenes from the server, the player marker and the follow camera.

#define SOC_BUFFER_SIZE 0x40000 // a quarter of the usual, which is still far more than waits at once
#define SERVER_FILE AUTOTEST_DIR "server.txt"
#define ONLINE_TEST_FILE AUTOTEST_DIR "autotest_online.txt"
#define MARKER_VERTS 36
#define CURSOR_VERTS 6

static u8* markerBuffer = NULL;
static u8* cursorBuffer = NULL;
static int markerFrame = 0;
static bool markerHidden = false; // for close-ups in the self-test
#define SERVER_USUAL "play.2009scape.org"
static char serverHost[64] = SERVER_USUAL, username[16] = "", password[24] = "";
static int serverPort = 43595;

// Notes for the self-test. Playing the game writes nothing.
static void testLog(const char* text) {
	if (!selfTest) return;
	FILE* f = fopen(AUTOTEST_DIR "autotest_log.txt", "a");
	if (!f) return;
	fprintf(f, "%s\n", text);
	fclose(f);
}

static bool loginShowing = false; // the login screen owns both screens, so messages wait

static int loadingAt;

static void showMessage(const char* text) {
	snprintf(statusLine, sizeof(statusLine), "%s", text);
	if (loginShowing) return;
	if (mapVisible() && mapLoaded) panelPresent();
	else loadingTo(text, NULL, loadingAt);
}

// The system's keyboard stops the game's own loop until it closes, and the server drops whoever is silent for 20
// seconds. Meanwhile this goes on listening and answering. The game itself is waiting, so nothing else uses the
// connection, and what comes in is acted on once the keyboard is gone.
#define TYPING_STACK (32 * 1024)
#define TYPING_EVERY_MS 100
static Thread typingThread = NULL;
static volatile bool typingNow = false;
static bool typingAlone = false; // for the self-test: as it was without this
static long idleSince;

static void typingMain(void* unused) {
	(void)unused;
	while (typingNow && net_poll(&net, nowMs()) == 0) svcSleepThread(TYPING_EVERY_MS * 1000000ll);
}

static void typingBegin(void) {
	if (!net.connected || typingAlone) return;
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	typingNow = true;
	typingThread = threadCreate(typingMain, NULL, TYPING_STACK, priority - 1, -2, false);
}

static void typingEnd(void) {
	typingNow = false;
	if (typingThread) {
		threadJoin(typingThread, U64_MAX);
		threadFree(typingThread);
		typingThread = NULL;
	}
	idleSince = nowMs(); // typing is not idling
}

static SwkbdButton keyboardShow(SwkbdState* keyboard, char* out, size_t size) {
	typingBegin();
	SwkbdButton pressed = swkbdInputText(keyboard, out, size);
	typingEnd();
	return pressed;
}

static bool askText(const char* hint, char* out, size_t size, bool secret) {
	SwkbdState keyboard;
	swkbdInit(&keyboard, SWKBD_TYPE_WESTERN, 2, (int)size - 1);
	swkbdSetHintText(&keyboard, hint);
	if (secret) swkbdSetPasswordMode(&keyboard, SWKBD_PASSWORD_HIDE_DELAY);
	if (out[0]) swkbdSetInitialText(&keyboard, out);
	return keyboardShow(&keyboard, out, size) == SWKBD_BUTTON_CONFIRM && out[0];
}

// Reads the server that was used last. Without one it stays the 2009scape server.
static bool readServerFile(void) {
	FILE* f = fopen(SERVER_FILE, "r");
	if (!f) return false;
	int fields = fscanf(f, "%63s %d %15s", serverHost, &serverPort, username);
	fclose(f);
	return fields >= 1;
}

static void placePlayerInstantly(void) {
	net.self.jumped = 1;
	playerViewX = net.localX + 0.5f;
	playerViewZ = -(net.localY + 0.5f);
	playerViewH = standHeight(net.plane, playerViewX, -playerViewZ);
	targetX = playerViewX;
	targetZ = playerViewZ;
	targetH = playerViewH;
}

static bool loadFromServer(void) {
	if (menuOpen) closeMenu(); // its entries point into the list about to be replaced
	loadingAt = 0;
	showMessage("Building the map...");
	net.rebuildPending = 0;
	char name[32];
	snprintf(name, sizeof(name), "zone_%d_%d", net.zoneX, net.zoneY);
	mapCancel();
	forgetAnimations(true); // the scene builder needs the memory back
	bool ok = loadZone(net.zoneX, net.zoneY, (const int32_t (*)[4])net.keys, net.regionCount, serverPieces(), net.localX, net.localY, net.plane, name);
	if (ok) placePlayerInstantly();
	walkFlagX = walkFlagY = -1;
	testLog(ok ? loadReport : statusLine);
	panelDirty = true;
	return ok;
}

// The server has moved us to a new area. If the player is still on the old map, play goes on while the new one is built.
static bool changeArea(void) {
	if (menuOpen) closeMenu(); // its entries hold tiles of the old area
	struct mallinfo info = mallinfo();
	if (info.uordblks > MAP_HEAP_BUSY) forgetAnimations(false);
	step("area_animations");
	if (!mapBeginBackground()) return loadFromServer();
	net.rebuildPending = 0;
	panelDirty = true;
	return true;
}

// A plain blocking connect is what the 3DS handles reliably, so it runs on its own thread while this one
// keeps time. If the time runs out the thread is left behind and closes the socket when it is done with it, because
// closing it here would wait for the connect, which froze the app for as long as a silent server kept it waiting.
typedef struct {
	int sock, size;
	struct sockaddr_in address;
	volatile int finished, result;
	int state; // CONNECT_*, changed by whichever side comes first
} ConnectJob;

enum { CONNECT_BUSY, CONNECT_DONE, CONNECT_LEFT };

static ConnectJob connectJob;

static void connectThread(void* arg) {
	ConnectJob* job = arg;
	job->result = connect(job->sock, (const struct sockaddr*)&job->address, (socklen_t)job->size);
	if (__atomic_exchange_n(&job->state, CONNECT_DONE, __ATOMIC_SEQ_CST) == CONNECT_LEFT) closesocket(job->sock);
	job->finished = 1;
}

static int connectOnThread(int sock, const void* address, int size, int timeoutMs) {
	connectJob.sock = sock;
	connectJob.size = size;
	memcpy(&connectJob.address, address, sizeof(connectJob.address));
	connectJob.finished = 0;
	connectJob.state = CONNECT_BUSY;
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	Thread thread = threadCreate(connectThread, &connectJob, 16 * 1024, priority - 1, -2, false);
	if (!thread) return connect(sock, (const struct sockaddr*)address, (socklen_t)size);
	for (int waited = 0; waited < timeoutMs && !connectJob.finished; waited += 50) svcSleepThread(50 * 1000000LL);
	if (__atomic_exchange_n(&connectJob.state, CONNECT_LEFT, __ATOMIC_SEQ_CST) == CONNECT_BUSY) {
		threadDetach(thread);
		return NET_CONNECT_LEFT;
	}
	threadJoin(thread, U64_MAX);
	threadFree(thread);
	return connectJob.result;
}

static void* socBuffer = NULL;
static bool socReady = false;

static void shutDownNetwork(void) {
	if (net.sock > 0 && net.connected) net_close(&net);
	// A connect that never finished still holds the service, and asking it to stop would wait forever.
	if (socReady && (connectJob.finished || connectJob.size == 0)) {
		socExit();
		free(socBuffer);
		socReady = false;
	}
}

static long statsSeen = -1;

// What every session shares, done the first time only.
static bool socBegin(void) {
	if (socBuffer) return true;
	socBuffer = memalign(0x1000, SOC_BUFFER_SIZE);
	Result rc = socBuffer ? socInit(socBuffer, SOC_BUFFER_SIZE) : -1;
	if (R_SUCCEEDED(rc)) return true;
	free(socBuffer);
	socBuffer = NULL;
	snprintf(statusLine, sizeof(statusLine), "Network start failed: %08lX", (unsigned long)rc);
	return false;
}

static bool startNetwork(void) {
	if (socReady) return true;
	if (!socBegin()) return false;
	markerBuffer = linearAlloc(MARKER_VERTS * VERT_SIZE * 2);
	prepareWearTable();
	loadTabSprites();
	loadWornTab();
	loadStatsTab();
	socReady = true;
	srand((unsigned)osGetTime());
	return true;
}

// Kept while playing, in memory only, so that a lost connection can be taken up again. Wiped when the session ends.
static char sessionPassword[sizeof(password)];
static bool playAgain = false; // the welcome screen was passed before the connection was lost
static bool reconnecting = false;

#define IDLE_LIMIT_MS 300000u
#define IDLE_AGAIN_MS 10000u
static u32 idleLimitMs = IDLE_LIMIT_MS; // shorter in the self-test
static long idleSince = 0, idlesSent = 0;

static int loginFailure; // why there was no reply: a negative number from net_login

static bool goOnline(void) {
	if (!startNetwork()) return false;
	char line[96];
	snprintf(line, sizeof(line), "Connecting to %s:%d...", serverHost, serverPort);
	if (!reconnecting) showMessage(line);
	net_connect_hook = connectOnThread;
	int filters[3] = {net.publicFilter, net.privateFilter, net.tradeFilter};
	loginFailure = net_login(&net, serverHost, serverPort, username, password);
	if (loginFailure == -7) loginFailure = -3;
	if (loginFailure != 0) {
		snprintf(statusLine, sizeof(statusLine), "Login failed: %.70s", net.error);
		if (net.sock > 0) net_close(&net);
		return false;
	}
	if (reconnecting) {
		// The server kept these and never says what they are.
		net.publicFilter = filters[0];
		net.privateFilter = filters[1];
		net.tradeFilter = filters[2];
	}
	idleSince = nowMs();
	memcpy(sessionPassword, password, sizeof(sessionPassword));
	memset(password, 0, sizeof(password));
	resetQuests();
	resetTabs();
	resetScreens();
	resetEffects();
	cameraReset();
	resetSocial();
	loadChatCodec();
	loadFonts();
	if (!reconnecting) audioEnterGame();
	online = true;
	return true;
}

// client.mainLoop: nothing touched for five minutes, and then every ten seconds. The server logs the player out for it.
static void idleTick(bool touched) {
	long now = nowMs();
	if (touched || !online || net.inLobby) idleSince = now;
	if ((u32)now - (u32)idleSince <= idleLimitMs) return;
	idleSince = now - (long)(idleLimitMs - IDLE_AGAIN_MS);
	net_idle(&net);
	idlesSent++;
}

// Runs once per frame while connected. Returns false when the connection has ended.
static bool updateOnline(double frameMs, bool* sceneReady) {
	stepsBegin();
	if (net_poll(&net, nowMs()) != 0) {
		snprintf(statusLine, sizeof(statusLine), "Disconnected: %.70s", net.error);
		online = false;
		panelDirty = true;
		return false;
	}
	step("poll");
	if (net.rebuildPending) *sceneReady = changeArea();
	step("changeArea");
	int arrived = mapFinishBackground(menuOpen); // an open menu points into the old map's list
	step("mapFinishBackground");
	if (arrived > 0) panelDirty = true;
	if (arrived < 0) *sceneReady = loadFromServer();
	// Object changes belong to the new map, so they wait until it is here.
#ifdef OLD3DS
	if (!areaWaits && (!mapThread || mapJob->more)) { // more of the same map is no reason to wait
#else
	if (!mapThread) {
#endif
		if (net.changeCount > 0 && changeHere(net.changeHead)) {
			waitForGpu();
			step("waitForGpu");
			applyChanges();
		}
		step("applyChanges");
		if (*sceneReady) statesUpdate();
		step("statesUpdate");
	}
	if (net.flagCleared) {
		net.flagCleared = 0;
		walkFlagX = walkFlagY = -1;
		panelDirty = true;
	}
	runMode = net.varps[VARP_RUN] != 0;
	static int energySeen = -1, runSeen = -1;
	if (energySeen != net.runEnergy || runSeen != runMode) {
		energySeen = net.runEnergy;
		runSeen = runMode;
		panelDirty = true;
	}
	if (net.inLobby && playAgain) {
		playAgain = false;
		net_play(&net);
	}
	if (statsSeen != net.statVersion) {
		statsSeen = net.statVersion;
		if (panelTab == TAB_STATS) panelDirty = true;
	}
	updateDialog();
	step("updateDialog");
	updateBag();
	step("updateBag");
	updateQuests();
	step("updateQuests");
	updateTabs();
	step("updateTabs");
	updateSocial();
	step("updateSocial");
	updateChat();
	step("updateChat");
	updateGuide();
	step("updateGuide");
	updateHead();
	step("updateHead");
	updateStore();
	step("updateStore");
	readyUpdate();
	updateOverlays(frameMs);
	step("updateOverlays");
	updateOrbs();
	step("updateOrbs");
	updateScreens();
	step("updateScreens");
	drawOverlayPicture();
	step("drawOverlayPicture");
	updatePrompt();
	step("updatePrompt");
	updateOverlay();
	step("updateOverlay");
	updateHints();
	step("updateHints");

#ifdef OLD3DS
	u64 npcsSince = partBegin();
#endif
	updateNpcs(frameMs); // which says where the player is as well
	step("updateNpcs");
#ifdef OLD3DS
	partEnd(PART_NPCS, npcsSince);
#endif
	int flagFar = walkFlagX < 0 ? 9 : abs(net.localX - walkFlagX) > abs(net.localY - walkFlagY) ? abs(net.localX - walkFlagX) : abs(net.localY - walkFlagY);
	// Whoever it was on may have walked off, and then the player ends up somewhere else. Standing still for a while tells.
	static int stillX, stillY, stillFlagX, stillFlagY;
	static u32 stillSince;
	if (net.localX != stillX || net.localY != stillY || walkFlagX != stillFlagX || walkFlagY != stillFlagY) {
		stillX = net.localX;
		stillY = net.localY;
		stillFlagX = walkFlagX;
		stillFlagY = walkFlagY;
		stillSince = (u32)nowMs();
	}
	bool settled = walkFlagBeside && walkFlagX >= 0 && (u32)nowMs() - stillSince >= WALK_SETTLED_MS;
	if (settled || flagFar <= (walkFlagBeside ? 1 : 0)) {
		walkFlagX = walkFlagY = -1;
		panelDirty = true;
	}
	float wantH = standHeight(net.plane, playerViewX, -playerViewZ);
	playerViewH += (wantH - playerViewH) * 0.2f;
	cameraComeAfter(frameMs);
	step("cameraComeAfter");
	updateCamera(frameMs);
	step("updateCamera");
	audioUpdate(frameMs);
	step("audioUpdate");
	meshCheckStep();
	step("meshCheckStep");
#ifdef OLD3DS
	if (*sceneReady) streamUpdate();
	step("stream");
#endif
	return true;
}

// A plain box stands in for the player until their model is ready.
static void drawPlayerMarker(void) {
	if (!online || !markerBuffer || markerHidden || selfHidden || net.self.hasModel) return;
	static const s8 CORNERS[8][3] = {{-1,0,-1},{1,0,-1},{1,0,1},{-1,0,1},{-1,1,-1},{1,1,-1},{1,1,1},{-1,1,1}};
	static const u8 FACES[12][3] = {{0,1,2},{0,2,3},{4,5,6},{4,6,7},{0,1,5},{0,5,4},{1,2,6},{1,6,5},{2,3,7},{2,7,6},{3,0,4},{3,4,7}};
	u8* v = markerBuffer + markerFrame * MARKER_VERTS * VERT_SIZE;
	markerFrame ^= 1;
	int baseX = (int)(playerViewX * 128.0f), baseZ = (int)(-playerViewZ * 128.0f), baseY = (int)(-playerViewH * 128.0f);
	for (int f = 0; f < 12; f++) {
		for (int k = 0; k < 3; k++) {
			const s8* c = CORNERS[FACES[f][k]];
			s16 p[4] = {(s16)(baseX + c[0] * 40), (s16)(baseY - c[1] * 200), (s16)(baseZ + c[2] * 40), 0};
			u8* out = v + (f * 3 + k) * VERT_SIZE;
			memcpy(out, p, 8);
			out[8] = (u8)(f < 2 ? 200 : 255);
			out[9] = (u8)(f < 4 ? 220 : 120);
			out[10] = 0;
			out[11] = 255;
		}
	}
	GSPGPU_FlushDataCache(v, MARKER_VERTS * VERT_SIZE);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, v, VERT_SIZE, 2, 0x10);
	C3D_DrawArrays(GPU_TRIANGLES, 0, MARKER_VERTS);
	C3D_CullFace(GPU_CULL_BACK_CCW);
}

// The cursor over the game view, when the game is on the top screen.
static void drawGameCursor(void) {
	if (!online || gameOnBottom) return;
	if (!cursorBuffer) cursorBuffer = linearAlloc(CURSOR_VERTS * VERT_SIZE * 2);
	if (!cursorBuffer) return;
	static int frame = 0;
	u8* v = cursorBuffer + frame * CURSOR_VERTS * VERT_SIZE;
	frame ^= 1;
	static const s8 SHAPE[CURSOR_VERTS][2] = {{-1,-1},{13,10},{-1,14},{0,0},{10,9},{0,11}};
	for (int i = 0; i < CURSOR_VERTS; i++) {
		s16 p[4] = {(s16)((int)cursorX + SHAPE[i][0]), (s16)((int)cursorY + SHAPE[i][1]), 0, 0};
		u8* out = v + i * VERT_SIZE;
		u8 shade = i < 3 ? 0 : 255;
		memcpy(out, p, 8);
		out[8] = out[9] = out[10] = shade;
		out[11] = 255;
	}
	GSPGPU_FlushDataCache(v, CURSOR_VERTS * VERT_SIZE);
	C3D_Mtx ortho;
	Mtx_OrthoTilt(&ortho, 0.0f, 400.0f, 240.0f, 0.0f, -1.0f, 1.0f, true);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &ortho);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, v, VERT_SIZE, 2, 0x10);
	C3D_DrawArrays(GPU_TRIANGLES, 0, CURSOR_VERTS);
	C3D_CullFace(GPU_CULL_BACK_CCW);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
}
