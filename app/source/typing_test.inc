// Half a second of holding a button turns, tilts and zooms as far at any frame rate and cursor speed, and one long hitch counts for little.
static bool padRates(void) {
	static const struct { double ms; int frames; float seconds; } RATES[] = {{1000 / 60.0, 30, 0.5f}, {25, 20, 0.5f}, {50, 10, 0.5f}, {100, 5, 0.5f}, {2000, 1, 0.1f}};
	touchPosition touch = {0, 0};
	circlePosition pad = {0, 0};
	const float yawWas = yaw, pitchWas = pitch, zoomWas = zoom;
	static const int CURSORS[3] = {CURSOR_LEAST, CURSOR_USUAL, 100}; // the speed of the cursor has no say in it
	const int cursorWas = prefs[PREF_CURSOR], cameraWas = prefs[PREF_CAMERA];
	prefs[PREF_CAMERA] = 0;
	bool same = true;
	for (int i = 0; i < 15; i++) {
		prefs[PREF_CURSOR] = CURSORS[i / 5];
		inputFrameMs = RATES[i % 5].ms;
		yaw = 1.0f;
		pitch = 0.5f;
		zoom = 13.0f;
		for (int k = 0; k < RATES[i % 5].frames; k++) handleInput(0, KEY_CSTICK_RIGHT | KEY_CSTICK_UP | KEY_DDOWN, touch, pad);
		const float turned = yaw - 1.0f, tilted = pitch - 0.5f, zoomed = zoom - 13.0f, s = RATES[i % 5].seconds;
		same = same && fabsf(turned - TURN_A_SECOND * s) < 0.01f && fabsf(tilted - TILT_A_SECOND * s) < 0.01f && fabsf(zoomed - ZOOM_A_SECOND * s) < 0.05f;
		fprintf(testOut, "pad cursor=%d frame_ms=%.1f frames=%d turned=%.3f tilted=%.3f zoomed=%.2f\n", prefs[PREF_CURSOR], RATES[i % 5].ms, RATES[i % 5].frames, turned, tilted, zoomed);
	}
	prefs[PREF_CURSOR] = cursorWas;
	static const int CAMERAS[3] = {10, 50, 200}; // its own setting turns and tilts it slower or faster, and leaves the zoom
	inputFrameMs = 25;
	for (int i = 0; i < 3; i++) {
		prefs[PREF_CAMERA] = CAMERAS[i];
		yaw = 1.0f;
		pitch = 0.5f;
		zoom = 13.0f;
		for (int k = 0; k < 8; k++) handleInput(0, KEY_CSTICK_RIGHT | KEY_CSTICK_UP | KEY_DDOWN, touch, pad);
		const float turned = yaw - 1.0f, tilted = pitch - 0.5f, zoomed = zoom - 13.0f, s = 0.2f * CAMERAS[i] / 100;
		same = same && fabsf(turned - TURN_A_SECOND * s) < 0.01f && fabsf(tilted - TILT_A_SECOND * s) < 0.01f && fabsf(zoomed - ZOOM_A_SECOND * 0.2f) < 0.05f;
		fprintf(testOut, "pad camera=%d turned=%.3f tilted=%.3f zoomed=%.2f\n", CAMERAS[i], turned, tilted, zoomed);
	}
	prefs[PREF_CAMERA] = cameraWas;
	inputFrameMs = 100;
	zoom = 5.1f;
	handleInput(0, KEY_DUP, touch, pad);
	const float nearest = zoom;
	zoom = 29.9f;
	handleInput(0, KEY_DDOWN, touch, pad);
	const bool ends = nearest == 5.0f && zoom == 30.0f;
	inputFrameMs = 16.7;
	yaw = yawWas;
	pitch = pitchWas;
	zoom = zoomWas;
	fprintf(testOut, "pad same_at_any_rate=%d zoom_ends=%d\n", same, ends);
	return same && ends;
}

// The D-pad turns the view as the C-stick does, and L and R zoom, but not under a menu.
static bool padTest(void) {
	static const u32 KEYS[4] = {KEY_CSTICK_LEFT, KEY_DLEFT, KEY_CSTICK_RIGHT, KEY_DRIGHT};
	touchPosition touch = {0, 0};
	circlePosition pad = {0, 0};
	float turned[4], asked = yaw, near = zoom;
	overHome();
	inputFrameMs = 25;
	for (int i = 0; i < 4; i++) {
		yaw = 1.0f;
		for (int k = 0; k < 10; k++) handleInput(0, KEYS[i], touch, pad);
		turned[i] = yaw - 1.0f;
	}
	float zoomed[2];
	for (int i = 0; i < 2; i++) {
		zoom = 13.0f;
		yaw = 1.0f;
		for (int k = 0; k < 10; k++) handleInput(0, i ? KEY_DUP : KEY_DDOWN, touch, pad);
		zoomed[i] = yaw == 1.0f ? zoom - 13.0f : 0;
	}
	zoom = near;
	yaw = 1.0f;
	menuOpen = true;
	menuCount = 1;
	handleInput(0, KEY_DLEFT, touch, pad);
	menuOpen = false;
	bool still = yaw == 1.0f && zoom == near;
	yaw = asked;
	inputFrameMs = 16.7;
	fprintf(testOut, "pad zoom_l=%.2f zoom_r=%.2f stick=%.2f left=%.2f stick=%.2f right=%.2f still_in_menu=%d\n", zoomed[0], zoomed[1], turned[0], turned[1], turned[2], turned[3], still);
	return turned[0] < -0.2f && turned[0] == turned[1] && turned[2] > 0.2f && turned[2] == turned[3] && zoomed[0] > 1.5f && zoomed[1] < -1.5f && still && padRates();
}

// Leaves the keyboard open for longer than the server waits for someone silent.
static bool typingTest(bool alone) {
	overHome();
	typingAlone = alone;
	testKeyboardText = "still here";
	testKeyboardMs = 45000;
	long bytes = net.bytes;
	int heap = (int)(mallinfo().uordblks >> 10);
	pressChatSay();
	testKeyboardMs = 0;
	long came = net.bytes - bytes;
	bool there = net.connected;
	gameFrames(4000);
	bool heard = false;
	for (int i = 0; i < NET_CHAT_LINES; i++) heard |= strstr(net.chat[i].text, "still here") != NULL;
	fprintf(testOut, "typing alone=%d connected=%d,%d came_meanwhile=%ld heard=%d dropped=%d npc_errors=%ld player_errors=%ld heap_kb=%d,%d error=%s\n",
		alone, there, net.connected, came, heard, net.dropped, net.npcErrors, net.playerErrors, heap, (int)(mallinfo().uordblks >> 10), net.error);
	return there && net.connected && heard && came > 0;
}
