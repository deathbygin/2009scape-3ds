// The feedback form on the Settings tab, against a relay on this computer. Its address is in
// autotest_feedback.txt. What it was sent there is compared with what was typed here.

static void feedbackShot(const char* name) {
	char path[96];
	panelDirty = true;
	gameFrames(400);
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_feedback_%s.bmp", name);
	capture(GFX_BOTTOM, path);
}

static void feedbackType(int box, const char* text) {
	testKeyboardText = text;
	tap(200, FEEDBACK_BOXES[box].y + 8);
	gameFrames(200);
}

static void feedbackTapFoot(bool right) {
	tap(right ? 230 : 80, FEEDBACK_FOOT + 10);
	gameFrames(200);
}

static bool feedbackWait(void) {
	for (int t = 0; t < 450 && feedbackStep == FEEDBACK_SENDING; t++) gameFrames(100);
	return feedbackStep == FEEDBACK_DONE;
}

static bool feedbackTest(void) {
	FILE* f = fopen(AUTOTEST_DIR "autotest_feedback.txt", "r");
	if (!f || fscanf(f, "%127s", feedbackUrl) != 1) feedbackUrl[0] = 0;
	if (f) fclose(f);
	if (gameOnBottom) swapScreens();
	openTab(TAB_OPTIONS);
	feedbackShot("tab");
	tapWidget(WIDGET_FEEDBACK);
	gameFrames(200);
	bool opened = pageKind == PAGE_FEEDBACK && feedbackStep == FEEDBACK_INTRO;
	feedbackShot("intro");
	feedbackTapFoot(false);
	feedbackShot("empty");
	feedbackTapFoot(true);
	bool asks = feedbackStep == FEEDBACK_FORM && feedbackNote != NULL;
	feedbackShot("asks");
	feedbackType(0, "The \"map\" is black \\ caf\xC3\xA9");
	feedbackType(1, "I walked from Lumbridge to Varrock and the ground turned black near the fence, but only on the left side of the "
		"screen.\nIt came back after I logged out.\n\n@someone saw it too, see https://example.com #12. Then it happened again at the bank, and I have "
		"tried it with Ground Items on and off, with the shadows off, and with the view distance on 15, and none of that changed anything.");
	feedbackShot("form");
	tap(200, FEEDBACK_BOXES[2].y + 8);
	gameFrames(200);
	bool logs = !feedbackLog;
	tap(200, FEEDBACK_BOXES[2].y + 8);
	gameFrames(200);
	logs = logs && feedbackLog;
	feedbackTapFoot(true);
	bool review = feedbackStep == FEEDBACK_REVIEW;
	feedbackShot("review");
	struct mallinfo info = mallinfo();
	long before = (long)info.uordblks;
	feedbackTapFoot(true);
	feedbackShot("sending");
	long most = 0, start = nowMs();
	double worst = 0;
	while (feedbackStep == FEEDBACK_SENDING && nowMs() - start < 45000) {
		u64 tick = svcGetSystemTick();
		gameFrames(16);
		double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
		if (ms > worst) worst = ms;
		info = mallinfo();
		if ((long)info.uordblks - before > most) most = (long)info.uordblks - before;
	}
	bool sent = feedbackWait();
	feedbackShot("done");
	info = mallinfo();
	fprintf(testOut, "feedback opened=%d asks=%d logs=%d review=%d sent=%d number=%d ms=%ld worst_frame=%.0f heap_kb=%ld left_kb=%ld curl=%d status=%ld\n", opened, asks, logs, review, sent, feedbackNumber, nowMs() - start,
		worst, most >> 10, ((long)info.uordblks - before) >> 10, feedbackCurl, feedbackStatus);
	feedbackTapFoot(true);
	bool shut = pageKind == PAGE_NONE && !feedbackTitle[0];

	// A request, refused at first. What was typed must still be there, and the second try goes through.
	tapWidget(WIDGET_FEEDBACK);
	gameFrames(200);
	feedbackTapFoot(true);
	feedbackShot("request");
	feedbackType(0, "too soon");
	feedbackType(1, "A dark theme.");
	feedbackTapFoot(true);
	feedbackTapFoot(true);
	bool waits = !feedbackWait() && feedbackNote && strstr(feedbackNote, "in 10 minutes") != NULL;
	feedbackShot("wait");
	feedbackTapFoot(false);
	feedbackType(0, "refuse once");
	feedbackTapFoot(true);
	feedbackTapFoot(true);
	bool refused = !feedbackWait() && feedbackStep == FEEDBACK_FAILED;
	feedbackShot("failed");
	feedbackTapFoot(true);
	bool again = feedbackWait();
	feedbackTapFoot(true);
	fprintf(testOut, "feedback shut=%d waits=%d refused=%d again=%d connected=%d\n", shut, waits, refused, again, net.connected);

	return opened && asks && logs && review && sent && shut && waits && refused && again;
}

// Through the real relay: this makes one real issue, for everyone to see. Trying again at once has to be refused.
static bool feedbackLiveTest(void) {
	openTab(TAB_OPTIONS);
	gameFrames(300);
	tapWidget(WIDGET_FEEDBACK);
	gameFrames(200);
	feedbackTapFoot(false);
	feedbackType(0, "Test of the feedback form");
	feedbackType(1, "This is a test of the new App Feedback page, sent by the developer. It can be closed.");
	feedbackTapFoot(true);
	feedbackTapFoot(true);
	double worst = 0;
	long start = nowMs();
	while (feedbackStep == FEEDBACK_SENDING && nowMs() - start < 45000) {
		u64 tick = svcGetSystemTick();
		gameFrames(16);
		double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
		if (ms > worst) worst = ms;
	}
	bool sent = feedbackStep == FEEDBACK_DONE;
	feedbackShot("live");
	fprintf(testOut, "live sent=%d number=%d ms=%ld worst_frame=%.0f curl=%d status=%ld answer=%s\n", sent, feedbackNumber, nowMs() - start, worst, feedbackCurl, feedbackStatus, feedbackAnswer);
	if (!sent) return false;
	feedbackTapFoot(true);
	tapWidget(WIDGET_FEEDBACK);
	gameFrames(200);
	feedbackTapFoot(false);
	feedbackType(0, "Too soon");
	feedbackType(1, "This must not arrive.");
	feedbackTapFoot(true);
	feedbackTapFoot(true);
	bool waits = !feedbackWait() && feedbackNote && strstr(feedbackNote, "minute") != NULL;
	fprintf(testOut, "live waits=%d connected=%d answer=%s\n", waits, net.connected, feedbackAnswer);
	return waits && net.connected;
}
