// Feedback on this app, which becomes an issue on its GitHub page. The app has no key for GitHub, since anyone could take
// it out of here. It sends the form to a small relay (the folder relay/), and that has it. The page is on the Settings tab.
// Sending goes on beside the game, on a thread of its own.

#include <curl/curl.h>
#include <mbedtls/sha256.h>
#include "cacerts.h"

// Where the relay is. Without an address there is no button for any of this.
#define FEEDBACK_URL "https://feedback.deathbygin.workers.dev/"
#define FEEDBACK_ISSUES "github.com/deathbygin/2009scape-3ds/issues"
#define FEEDBACK_TITLE 60 // letters
#define FEEDBACK_DETAILS 500
#define FEEDBACK_LEAST 3
#define FEEDBACK_LOG 4000 // how much of the log goes along
#define FEEDBACK_LOG_BEFORE 3000
#define FEEDBACK_STACK (48 * 1024)
#define FEEDBACK_SECONDS 40L
#define FEEDBACK_FOOT 208
#define FEEDBACK_FOOT_H 28

enum { FEEDBACK_INTRO, FEEDBACK_FORM, FEEDBACK_REVIEW, FEEDBACK_SENDING, FEEDBACK_DONE, FEEDBACK_FAILED };

static bool feedbackOpened = false;
static int feedbackStep = FEEDBACK_INTRO;
static bool feedbackRequest = false, feedbackLog = true;
static char feedbackTitle[FEEDBACK_TITLE * 3 + 1], feedbackDetails[FEEDBACK_DETAILS * 3 + 1]; // UTF-8
static const char* feedbackNote = NULL;
static int feedbackNumber = 0;
static char feedbackUrl[128] = FEEDBACK_URL;

static Thread feedbackThread = NULL;
static volatile bool feedbackFinished = false, feedbackStopping = false;
static char* feedbackBody = NULL;
static char feedbackAnswer[256];
static size_t feedbackAnswerSize;
static int feedbackCurl;
static long feedbackStatus;

static CURLcode updSecure(CURL* curl, void* config, void* unused); // in update.inc

static bool feedbackOn(void) {
	return feedbackUrl[0] != 0;
}

// ---- sending ----

static size_t feedbackWrite(char* data, size_t one, size_t size, void* to) {
	(void)one;
	(void)to;
	size_t room = sizeof(feedbackAnswer) - 1 - feedbackAnswerSize, part = size < room ? size : room; // the relay's own answers are short
	memcpy(feedbackAnswer + feedbackAnswerSize, data, part);
	feedbackAnswer[feedbackAnswerSize += part] = 0;
	return size;
}

// Waiting inside the network service would hold up the game's own connection, so it only ever looks, and sleeps itself.
static void feedbackMain(void* unused) {
	(void)unused;
	struct curl_blob roots = {(void*)CA_ROOTS, sizeof(CA_ROOTS), CURL_BLOB_NOCOPY};
	sslcInit(0); // for the chance numbers of the secure connection
	curl_global_init(CURL_GLOBAL_DEFAULT);
	CURL* curl = curl_easy_init();
	CURLM* multi = curl_multi_init();
	struct curl_slist* heads = curl_slist_append(NULL, "Content-Type: application/json");
	heads = curl_slist_append(heads, "Expect:");
	feedbackCurl = CURLE_OUT_OF_MEMORY;
	if (curl && multi && heads) {
		curl_easy_setopt(curl, CURLOPT_URL, feedbackUrl);
		curl_easy_setopt(curl, CURLOPT_HTTPHEADER, heads);
		curl_easy_setopt(curl, CURLOPT_POSTFIELDS, feedbackBody);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
		curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
		curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, updSecure); // allows for the console's clock
		curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &roots);
		curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
		curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, FEEDBACK_SECONDS);
		curl_easy_setopt(curl, CURLOPT_USERAGENT, "2009scape-3ds");
		curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, feedbackWrite);
		curl_multi_add_handle(multi, curl);
		int running = 1, left;
		while (running && !feedbackStopping && curl_multi_perform(multi, &running) == CURLM_OK) if (running) svcSleepThread(20 * 1000000ll);
		CURLMsg* message = curl_multi_info_read(multi, &left);
		feedbackCurl = message ? (int)message->data.result : CURLE_ABORTED_BY_CALLBACK;
		curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &feedbackStatus);
		curl_multi_remove_handle(multi, curl);
	}
	curl_slist_free_all(heads);
	if (multi) curl_multi_cleanup(multi);
	if (curl) curl_easy_cleanup(curl);
	curl_global_cleanup();
	sslcExit();
	__dmb();
	feedbackFinished = true;
}

// Adds a piece of text as JSON has it.
static size_t feedbackQuote(char* out, size_t at, size_t size, const char* key, const char* text) {
	at += (size_t)snprintf(out + at, size - at, ",\"%s\":\"", key);
	for (; *text && at + 12 < size; text++) {
		u8 c = (u8)*text;
		if (c == '"' || c == '\\') out[at++] = '\\';
		if (c < ' ') at += (size_t)snprintf(out + at, size - at, "\\u%04x", c);
		else out[at++] = (char)c;
	}
	out[at++] = '"';
	out[at] = 0;
	return at;
}

// Text that has not changed gets the same number again, so that trying once more never makes a second issue.
static void feedbackId(char* out) {
	static u64 session = 0;
	u8 sum[32];
	mbedtls_sha256_context sha;
	if (!session) session = svcGetSystemTick() ^ osGetTime() << 20;
	mbedtls_sha256_init(&sha);
	mbedtls_sha256_starts_ret(&sha, 0);
	mbedtls_sha256_update_ret(&sha, (const u8*)&session, sizeof(session));
	mbedtls_sha256_update_ret(&sha, (const u8*)&feedbackRequest, sizeof(feedbackRequest));
	mbedtls_sha256_update_ret(&sha, (const u8*)feedbackTitle, strlen(feedbackTitle) + 1);
	mbedtls_sha256_update_ret(&sha, (const u8*)feedbackDetails, strlen(feedbackDetails) + 1);
	mbedtls_sha256_finish_ret(&sha, sum);
	mbedtls_sha256_free(&sha);
	for (int i = 0; i < 8; i++) sprintf(out + i * 2, "%02x", sum[i]);
}

// The log of this session, and that of the one before if it ended badly, since then that is what this is about.
static char* feedbackLogs(void) {
	const size_t size = FEEDBACK_LOG + FEEDBACK_LOG_BEFORE + 80;
	char* text = malloc(size);
	if (!text) return NULL;
	size_t at = 0;
	text[0] = 0;
	if (logCrashed) {
		at = (size_t)sprintf(text, "--- the session before, which did not close ---\n");
		at += logTail(LOG_BEFORE, text + at, FEEDBACK_LOG_BEFORE);
		at += (size_t)sprintf(text + at, "--- this session ---\n");
	}
	logTail(LOG_FILE, text + at, FEEDBACK_LOG);
	return text;
}

static bool feedbackMake(void) {
	const size_t size = 2 * (sizeof(feedbackTitle) + sizeof(feedbackDetails) + FEEDBACK_LOG + FEEDBACK_LOG_BEFORE) + 1024;
	char id[20];
	char* log = feedbackLog && !feedbackRequest ? feedbackLogs() : NULL;
	feedbackBody = malloc(size);
	if (feedbackBody) {
		feedbackId(id);
		size_t at = (size_t)sprintf(feedbackBody, "{\"id\":\"%s\"", id);
		at = feedbackQuote(feedbackBody, at, size, "kind", feedbackRequest ? "request" : "issue");
		at = feedbackQuote(feedbackBody, at, size, "title", feedbackTitle);
		at = feedbackQuote(feedbackBody, at, size, "details", feedbackDetails);
		at = feedbackQuote(feedbackBody, at, size, "version", APP_VERSION);
		at = feedbackQuote(feedbackBody, at, size, "type", envIsHomebrew() ? "3dsx" : "cia");
		at = feedbackQuote(feedbackBody, at, size, "console", logConsole);
		if (log) at = feedbackQuote(feedbackBody, at, size, "log", log);
		strcpy(feedbackBody + at, "}");
	}
	free(log);
	return feedbackBody != NULL;
}

static void feedbackFail(const char* why) {
	feedbackStep = FEEDBACK_FAILED;
	feedbackNote = why;
	panelDirty = true;
}

static void feedbackSend(void) {
	if (feedbackThread) return;
	feedbackNote = NULL;
	panelDirty = true;
	if (!socBegin()) {
		feedbackFail("The network could not be used. Check that the Wi-Fi is on.");
		return;
	}
	if (!feedbackMake()) {
		feedbackFail("There is too little memory right now. Please try again in a minute.");
		return;
	}
	feedbackAnswer[feedbackAnswerSize = 0] = 0;
	feedbackStatus = 0;
	feedbackFinished = feedbackStopping = false;
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	feedbackThread = threadCreate(feedbackMain, NULL, FEEDBACK_STACK, priority + 2, -2, false);
	if (!feedbackThread) {
		free(feedbackBody);
		feedbackBody = NULL;
		feedbackFail("There is too little memory right now. Please try again in a minute.");
		return;
	}
	feedbackStep = FEEDBACK_SENDING;
}

static const char* feedbackWhy(void) {
	static const struct { const char *why, *says; } WHYS[] = {
		{"limit", "You have sent as much as one player can in a day. Please try again tomorrow."},
		{"full", "A lot of feedback came in today. Please try again tomorrow."},
		{"closed", "The form is switched off at the moment. You can still use the GitHub page."},
		{"busy", "Your last try is still being handled. Please try again in a minute."},
		{"bad", "The form was not accepted. Is the app up to date?"},
	};
	if (feedbackCurl == CURLE_PEER_FAILED_VERIFICATION) return "The connection could not be trusted. Is the date right in System Settings?";
	if (feedbackCurl == CURLE_OUT_OF_MEMORY) return "There is too little memory right now. Please try again in a minute.";
	if (feedbackCurl != CURLE_OK) return "It could not be sent. Check the Wi-Fi, or try again later.";
	for (size_t i = 0; i < sizeof(WHYS) / sizeof(WHYS[0]); i++) {
		char find[24];
		snprintf(find, sizeof(find), "\"why\":\"%s\"", WHYS[i].why);
		if (strstr(feedbackAnswer, find)) return WHYS[i].says;
	}
	const char* minutes = strstr(feedbackAnswer, "\"minutes\":");
	if (minutes) {
		static char wait[96];
		int left = atoi(minutes + 10);
		snprintf(wait, sizeof(wait), "You have just sent something. Please try again in %d minute%s.", left, left == 1 ? "" : "s");
		return wait;
	}
	return "GitHub did not take it. Please try again later.";
}

static void feedbackJoined(void) {
	threadFree(feedbackThread);
	feedbackThread = NULL;
	free(feedbackBody);
	feedbackBody = NULL;
}

// Every frame, for when the answer comes.
static void feedbackTick(void) {
	if (!feedbackThread || !feedbackFinished) return;
	threadJoin(feedbackThread, U64_MAX);
	feedbackJoined();
	const char* number = feedbackCurl == CURLE_OK && feedbackStatus == 200 && strstr(feedbackAnswer, "\"ok\":true") ? strstr(feedbackAnswer, "\"number\":") : NULL;
	feedbackNumber = number ? atoi(number + 9) : 0;
	logLine("feedback: %s, curl %d, status %ld", feedbackNumber > 0 ? "sent" : "not sent", feedbackCurl, feedbackStatus);
	if (feedbackNumber > 0) {
		feedbackStep = FEEDBACK_DONE;
		feedbackTitle[0] = feedbackDetails[0] = 0;
	} else feedbackFail(feedbackWhy());
	panelDirty = true;
}

// Before the network goes away. False if it cannot, because something in it does not come back.
static bool feedbackStop(void) {
	if (!feedbackThread) return true;
	feedbackStopping = true;
	if (R_FAILED(threadJoin(feedbackThread, 5000000000ull)) || !feedbackFinished) return false;
	feedbackJoined();
	return true;
}

// ---- the page ----

// The game's letters have one byte each, and what the keyboard gives does not.
static void feedbackPlain(const char* text, char* out, size_t size) {
	size_t n = 0;
	while (*text && n + 1 < size) {
		u8 c = (u8)*text++;
		u32 code = c;
		if (c >= 0xC0) {
			int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
			code = c & (0x3F >> more);
			while (more-- && ((u8)*text & 0xC0) == 0x80) code = code << 6 | ((u8)*text++ & 0x3F);
		}
		out[n++] = code == '\n' || (code >= 0xA0 && code < 0x100) || (code >= ' ' && code < 0x7F) ? (char)code : '?';
	}
	out[n] = 0;
}

// Text in lines from the left, in the small letters, with its own line breaks kept. Whatever does not fit ends in dots.
static void feedbackLines(u8* fb, int width, int x, int y, int room, int most, const char* utf8, u8 r, u8 g, u8 b) {
	static char text[FEEDBACK_DETAILS + 1];
	feedbackPlain(utf8, text, sizeof(text));
	const char* at = text;
	for (int line = 0; line < most && *at; line++) {
		char row[128];
		int n = 0, space = 0, wide = 0;
		while (at[n] && at[n] != '\n' && n < (int)sizeof(row) - 4) {
			wide += smallFont.advance[(u8)at[n]];
			if (wide > room) break;
			if (at[n] == ' ') space = n;
			n++;
		}
		if (at[n] && at[n] != '\n' && at[n] != ' ' && space) n = space;
		if (n == 0 && at[0] != '\n') n = 1;
		memcpy(row, at, (size_t)n);
		row[n] = 0;
		at += n;
		if (*at == '\n' || *at == ' ') at++;
		if (line == most - 1 && *at) {
			while (n > 0 && font_width(&smallFont, row) > room - 12) row[--n] = 0;
			strcpy(row + n, "...");
		}
		drawFontText(fb, width, &smallFont, row, x, y + line * smallFont.lineHeight, r, g, b);
	}
}

static int feedbackHalf(int width) {
	return (width - 24) / 2;
}

static void feedbackFoot(u8* fb, int width, const char* left, const char* right) {
	int half = feedbackHalf(width);
	if (left) drawBoxButton(fb, width, 8, FEEDBACK_FOOT, half, FEEDBACK_FOOT_H, left, false);
	if (right) drawBoxButton(fb, width, 16 + half, FEEDBACK_FOOT, half, FEEDBACK_FOOT_H, right, true);
}

// Where the boxes of the form are. The last one is only there for an issue.
static const struct { const char* name; int y, h; } FEEDBACK_BOXES[3] = {{"Title", 42, 22}, {"Details", 68, 112}, {"App log", 184, 20}};
#define FEEDBACK_BOX_X 66

static void drawFeedbackForm(u8* fb, int width) {
	const int room = width - FEEDBACK_BOX_X - 8;
	for (int i = 0; i < (feedbackRequest ? 2 : 3); i++) {
		int y = FEEDBACK_BOXES[i].y, h = FEEDBACK_BOXES[i].h;
		drawFontText(fb, width, &overheadFont, FEEDBACK_BOXES[i].name, 8, y + (h > 40 ? 4 : h / 2 - 8), 255, 255, 0);
		if (i == 2) {
			skinButton(fb, width, FEEDBACK_BOX_X, y, room, h, feedbackLog ? SKIN_YES : SKIN_NO);
			drawFontText(fb, width, &smallFont, feedbackLog ? "Added: what the app did, without names or chat" : "Not added", FEEDBACK_BOX_X + 7, y + h / 2 - 6, 255, 255, 255);
			continue;
		}
		const char* text = i == 0 ? feedbackTitle : feedbackDetails;
		const char* hint = i == 0 ? "Tap to type a short title" : feedbackRequest ? "Tap to describe what you would like" : "Tap to describe what went wrong, and what you were doing";
		skinCell(fb, width, FEEDBACK_BOX_X, y, room, h, SKIN_DARK);
		if (text[0]) feedbackLines(fb, width, FEEDBACK_BOX_X + 7, y + 5, room - 14, i == 1 ? (h - 8) / smallFont.lineHeight : 1, text, 255, 255, 255);
		else feedbackLines(fb, width, FEEDBACK_BOX_X + 7, y + 5, room - 14, 2, hint, 160, 146, 118);
	}
	feedbackFoot(fb, width, "Back", "Review");
}

static void drawFeedback(u8* fb, int width) {
	static const char* const HEADS[] = {"App Feedback", NULL, "Is this right?", "Sending", "Thank you!", "It was not sent"};
	const char* kind = feedbackRequest ? "Request Feature" : "Report Issue";
	const char* under = "";
	const int room = width - 20;
	char line[96];
	skinPanel(fb, width, 0, 0, width, SCREEN_H);
	int y = PAGE_TOP + 8;
	if (feedbackStep == FEEDBACK_INTRO) {
		under = "For the people who make this 3DS app.";
		y += controlsWords(fb, width, 10, y, room, "Use this form only for the 3DS app: something that is broken, looks wrong or is missing.", 255, 255, 255) + 7;
		y += controlsWords(fb, width, 10, y, room, "It is not for 2009scape itself. The people who run the server do not read it. For your account, other players, or anything that is the same on PC, go to 2009scape.org.", 255, 200, 60) + 7;
		controlsWords(fb, width, 10, y, room, "What you send is public on GitHub. Leave out passwords and personal details.", 255, 255, 255);
		feedbackFoot(fb, width, "Report Issue", NULL);
		drawBoxButton(fb, width, 16 + feedbackHalf(width), FEEDBACK_FOOT, feedbackHalf(width), FEEDBACK_FOOT_H, "Request Feature", false);
	} else if (feedbackStep == FEEDBACK_FORM) {
		under = feedbackNote ? feedbackNote : "Tap a box to type. English is best.";
		drawFeedbackForm(fb, width);
	} else if (feedbackStep == FEEDBACK_REVIEW) {
		under = "Everyone will be able to read this on GitHub.";
		feedbackLines(fb, width, 10, PAGE_TOP + 5, room, 2, feedbackTitle, 255, 255, 0);
		skinCell(fb, width, 8, 70, width - 16, 112, SKIN_DARK);
		feedbackLines(fb, width, 15, 74, room - 10, 104 / smallFont.lineHeight, feedbackDetails, 255, 255, 255);
		snprintf(line, sizeof(line), "Also sent: version %s, %s%s", APP_VERSION, logConsole, feedbackLog && !feedbackRequest ? ", app log" : "");
		drawFitted(fb, width, &smallFont, line, 10, 188, room, 200, 184, 150);
		feedbackFoot(fb, width, "Back", "Send");
	} else if (feedbackStep == FEEDBACK_SENDING) {
		controlsWords(fb, width, 10, y, room, "This takes a few seconds.", 255, 255, 255);
		controlsWords(fb, width, 10, y + 22, room, "You can close this page and play on. The answer will be here when you come back.", 200, 184, 150);
	} else if (feedbackStep == FEEDBACK_DONE) {
		snprintf(line, sizeof(line), "Your %s is number %d. You can follow it here:", feedbackRequest ? "request" : "issue", feedbackNumber);
		y += controlsWords(fb, width, 10, y, room, line, 255, 255, 255) + 6;
		snprintf(line, sizeof(line), FEEDBACK_ISSUES "/%d", feedbackNumber);
		drawFitted(fb, width, font_width(&panelFont, line) > room ? &smallFont : &panelFont, line, 10, y, room, 255, 200, 60);
		y += 22;
		controlsWords(fb, width, 10, y, room, "Answers and questions are posted there too, so it helps to have a look now and then.", 200, 184, 150);
		feedbackFoot(fb, width, NULL, "Done");
	} else {
		y += controlsWords(fb, width, 10, y, room, feedbackNote ? feedbackNote : "", 255, 255, 255) + 6;
		controlsWords(fb, width, 10, y, room, "What you typed is kept until you close the app. This also works: " FEEDBACK_ISSUES, 200, 184, 150);
		feedbackFoot(fb, width, "Back", "Try again");
	}
	skinRule(fb, width, PAGE_TOP - 2);
	drawFitted(fb, width, &overheadFont, HEADS[feedbackStep] ? HEADS[feedbackStep] : kind, 6, 3, width - CLOSE_W - 14, 255, 152, 31);
	drawBoxButton(fb, width, width - CLOSE_W - 2, 2, CLOSE_W, 16, "Close", false);
	drawFitted(fb, width, &smallFont, under, 6, PAGE_BUTTON_Y + 1, width - 12, 200, 184, 150);
}

static void feedbackAsk(const char* hint, char* out, size_t size, int limit, bool lines) {
	static char typed[sizeof(feedbackDetails)];
	snprintf(typed, sizeof(typed), "%s", out);
	if (testKeyboardText) {
		if (!askForText(hint, typed, size, limit)) return;
	} else {
		static SwkbdState keyboard; // it is a big thing for the stack
		swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, limit);
		swkbdSetHintText(&keyboard, hint);
		if (lines) swkbdSetFeatures(&keyboard, SWKBD_MULTILINE | SWKBD_PREDICTIVE_INPUT);
		if (typed[0]) swkbdSetInitialText(&keyboard, typed);
		if (keyboardShow(&keyboard, typed, size) != SWKBD_BUTTON_CONFIRM) return;
	}
	snprintf(out, size, "%s", typed);
}

static bool feedbackFilled(const char* text) {
	int letters = 0;
	for (; *text; text++) if ((u8)*text > ' ' && ((u8)*text & 0xC0) != 0x80) letters++;
	return letters >= FEEDBACK_LEAST;
}

static void feedbackTo(int step) {
	feedbackStep = step;
	feedbackNote = NULL;
}

static void closeFeedback(void) {
	feedbackOpened = false;
	panelDirty = true;
	if (feedbackStep == FEEDBACK_DONE) feedbackTo(FEEDBACK_INTRO);
}

static void feedbackOpen(void) {
	feedbackOpened = panelDirty = true;
	// What was typed is still there, but who it is for is worth reading again.
	if (feedbackStep < FEEDBACK_SENDING) feedbackTo(FEEDBACK_INTRO);
}

// Everything under the head of the page.
static void pressFeedback(int x, int y, int width) {
	bool left = x >= 8 && x < 8 + feedbackHalf(width), right = x >= 16 + feedbackHalf(width) && x < width - 8;
	bool foot = y >= FEEDBACK_FOOT && y < FEEDBACK_FOOT + FEEDBACK_FOOT_H;
	panelDirty = true;
	if (feedbackStep == FEEDBACK_FORM && !foot) {
		for (int i = 0; i < (feedbackRequest ? 2 : 3); i++) {
			if (y < FEEDBACK_BOXES[i].y || y >= FEEDBACK_BOXES[i].y + FEEDBACK_BOXES[i].h) continue;
			feedbackNote = NULL;
			if (i == 0) feedbackAsk("A short title", feedbackTitle, sizeof(feedbackTitle), FEEDBACK_TITLE, false);
			else if (i == 1) feedbackAsk(feedbackRequest ? "What would you like?" : "What went wrong, and when?", feedbackDetails, sizeof(feedbackDetails), FEEDBACK_DETAILS, true);
			else feedbackLog = !feedbackLog;
			return;
		}
		return;
	}
	if (!foot || (!left && !right)) return;
	if (feedbackStep == FEEDBACK_INTRO) {
		feedbackRequest = right;
		feedbackTo(FEEDBACK_FORM);
	} else if (feedbackStep == FEEDBACK_FORM) {
		if (left) feedbackTo(FEEDBACK_INTRO);
		else if (!feedbackFilled(feedbackTitle)) feedbackNote = "Please type a title first.";
		else if (!feedbackFilled(feedbackDetails)) feedbackNote = "Please type some details first.";
		else feedbackTo(FEEDBACK_REVIEW);
	} else if (feedbackStep == FEEDBACK_REVIEW) {
		if (left) feedbackTo(FEEDBACK_FORM);
		else feedbackSend();
	} else if (feedbackStep == FEEDBACK_DONE) {
		if (right) closeFeedback();
	} else if (feedbackStep == FEEDBACK_FAILED) {
		if (left) feedbackTo(FEEDBACK_FORM);
		else feedbackSend();
	}
}

static void updateFeedback(int width) {
	(void)width;
}
