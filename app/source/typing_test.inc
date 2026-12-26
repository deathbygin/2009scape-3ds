// The D-pad turns the view as the C-stick does, and L and R zoom, but not under a menu.
static bool padTest(void) {
	static const u32 KEYS[4] = {KEY_CSTICK_LEFT, KEY_DLEFT, KEY_CSTICK_RIGHT, KEY_DRIGHT};
	touchPosition touch = {0, 0};
	circlePosition pad = {0, 0};
	float turned[4], asked = yaw, near = zoom;
	overHome();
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
	fprintf(testOut, "pad zoom_l=%.2f zoom_r=%.2f stick=%.2f left=%.2f stick=%.2f right=%.2f still_in_menu=%d\n", zoomed[0], zoomed[1], turned[0], turned[1], turned[2], turned[3], still);
	return turned[0] < -0.2f && turned[0] == turned[1] && turned[2] > 0.2f && turned[2] == turned[3] && zoomed[0] > 1.5f && zoomed[1] < -1.5f && still;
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
