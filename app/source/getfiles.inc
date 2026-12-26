// The first start: the card has none of the game's files, so they are fetched from where the 2009scape project
// publishes them. Not from the game server: that takes so many requests in a row for an attack. It can be stopped and
// taken up again at any time, also after the console was switched off.

#include <curl/curl.h>
#include <mbedtls/sha256.h>
#include "getlist.h"

// Until the letters are there it is written in the system's, which are eight wide: no line may have more than 38.

#define GET_DIR "sdmc:/3ds/rs3ds/cache"
#define GET_PART GET_DIR "/main_file_cache.dat2.get" // only there once all of the index files are
#define GET_ART "art.get"
#define GET_WHOLE GET_DIR "/main_file_cache.dat2"
#define GET_ROOM_MB 100     // what all of it takes on the card
#define GET_TRIES 6         // in a row without anything coming in
#define GET_WAIT_MS 5000
#define GET_SAVE (8 * 1024 * 1024)  // how much may be lost if the console is switched off
#define GET_BACK (1024 * 1024)      // the end of what is there may not have reached the card
#define GET_DRAW_MS 400
#define GET_BUTTON_Y 176
#define GET_BUTTON_W 124
#define GET_BUTTON_H 40
#define GET_YES_X 30
#define GET_NO_X 166

enum { GET_DONE, GET_STOPPED, GET_LOST, GET_REFUSED, GET_DISK, GET_WRONG };

static FILE* getOut;            // where what comes in goes, or
static u8* getMemory;           // here
static u32 getAt, getEnd;       // in the file being fetched
static u32 getBase, getUnsaved; // what came before it, for the bar
static bool getDiskBad;
#define GET_TOTAL (GET_DATA_SIZE + GET_ART_COUNT * 520u)

static bool getLeaving, getStopping, getTest;
static long getSince, getDrawn;
static int getShots;
static u32 getSinceBytes;

// Running out of memory is no reason to fetch anything.
static bool getFilesWanted(int error) {
	return error != -3 && error != -11 && error != -30;
}

static void getShot(void) {
	char path[80];
	if (!getTest || getShots >= 12) return;
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_get_%02d.bmp", getShots++);
	capture(GFX_BOTTOM, path);
}

static void getButton(u8* fb, int x, const char* label, int kind) {
	skinButton(fb, 320, x, GET_BUTTON_Y, GET_BUTTON_W, GET_BUTTON_H, kind);
	drawText(fb, 320, x + (GET_BUTTON_W - textWidth(label)) / 2, GET_BUTTON_Y + 15, label, 255, 255, 255);
}

static void getTop(void) {
	if (titleLoaded) {
		loginDrawTop();
		return;
	}
	for (int i = 0; i < 2; i++) {
		u8* fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
		skinPanel(fb, 400, 0, 0, 400, SCREEN_H);
		drawHeadingMiddle(fb, 400, 104, "Welcome to 2009scape 3DS");
		GSPGPU_FlushDataCache(fb, 400 * SCREEN_H * 3);
		gfxScreenSwapBuffers(GFX_TOP, false);
		gspWaitForVBlank();
	}
}

static u8* getPage(const char* heading, const char* const* lines) {
	u8* fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	skinPanel(fb, 320, 0, 0, 320, SCREEN_H);
	drawHeadingMiddle(fb, 320, 28, heading);
	for (int y = 58; lines && *lines; lines++, y += 17) drawText(fb, 320, (320 - textWidth(*lines)) / 2, y, *lines, 255, 255, 255);
	return fb;
}

static void getPresent(u8* fb, bool shot) {
	GSPGPU_FlushDataCache(fb, 320 * SCREEN_H * 3);
	if (shot) getShot();
	gfxScreenSwapBuffers(GFX_BOTTOM, false);
	gspWaitForVBlank();
}

static void getDrawProgress(const char* note) {
	char count[64], left[64] = "";
	int percent = (int)((getBase + getAt) / (GET_TOTAL / 100));
	u8* fb = getPage("Downloading the game files", NULL);
	const char* what = note ? note : "This is only needed once.";
	drawText(fb, 320, (320 - textWidth(what)) / 2, 58, what, 255, 255, 255);
	skinCell(fb, 320, LOADING_BAR_X, 84, LOADING_BAR_W, LOADING_BAR_H, SKIN_DARK);
	fillRect(fb, 320, LOADING_BAR_X + 3, 87, (LOADING_BAR_W - 6) * percent / 100, LOADING_BAR_H - 6, 140, 58, 40);
	if (percent > 100) percent = 100;
	snprintf(count, sizeof(count), "%d%%: %lu of %lu MB", percent, (unsigned long)((getBase + getAt) / 1000000), (unsigned long)(GET_TOTAL / 1000000));
	drawText(fb, 320, (320 - textWidth(count)) / 2, 110, count, 200, 184, 150);
	long ms = nowMs() - getSince;
	u32 came = getBase + getAt - getSinceBytes;
	if (!note && ms > 8000 && getBase + getAt > getSinceBytes + 200000) {
		int minutes = (int)((long long)ms * (GET_TOTAL - getBase - getAt) / came / 60000) + 1;
		snprintf(left, sizeof(left), minutes == 1 ? "About a minute left" : "About %d minutes left", minutes);
		drawText(fb, 320, (320 - textWidth(left)) / 2, 128, left, 200, 184, 150);
	}
	const char* keep = "You can stop and go on later.";
	drawText(fb, 320, (320 - textWidth(keep)) / 2, 152, keep, 200, 184, 150);
	getButton(fb, (320 - GET_BUTTON_W) / 2, "Stop", SKIN_NO);
	static int shown = -20;
	bool shot = percent >= shown + 20;
	if (shot) shown = percent;
	getPresent(fb, shot);
}

static bool getPressed(int x) {
	touchPosition touch;
	hidTouchRead(&touch);
	return touch.px >= x && touch.px < x + GET_BUTTON_W && touch.py >= GET_BUTTON_Y && touch.py < GET_BUTTON_Y + GET_BUTTON_H;
}

// While it is going. Nonzero stops it.
static int getTick(void) {
	if (!aptMainLoop()) return getLeaving = getStopping = true;
	hidScanInput();
	u32 down = hidKeysDown();
	if ((down & (KEY_B | KEY_START)) || ((down & KEY_TOUCH) && getPressed((320 - GET_BUTTON_W) / 2))) getStopping = true;
	return getStopping;
}

// The letters, the stone and the title come first, so that the pages can look like the game as soon as they are there.
// The letters are the last of them: with those there, so is the rest.
static void getArt(void) {
	if (titleLoaded) return;
	if (js5_open_piece(&world.cache, GET_DIR, GET_ART, GET_ART_FIRST) == 0) {
		loadFonts();
		if (fontsLoaded) {
			loadSkin();
			titleArt();
		}
	}
	js5_close(&world.cache);
}

// Has the page and the buttons keep up. Returns true to stop.
static bool getKeepUp(const char* note) {
	static long ticked = 0;
	long now = nowMs();
	if (now - ticked < 30) return getStopping;
	ticked = now;
	if (now - getDrawn >= GET_DRAW_MS) {
		getDrawn = now;
		getDrawProgress(note);
	}
	return getTick();
}

static bool getOpen(const char* path, u32 at) {
	getOut = fopen(path, at ? "rb+" : "wb");
	if (!getOut) return false;
	setvbuf(getOut, NULL, _IOFBF, 64 * 1024);
	getUnsaved = 0;
	return fseek(getOut, (long)at, SEEK_SET) == 0;
}

static bool getClose(void) {
	bool good = getOut && fclose(getOut) == 0;
	getOut = NULL;
	return good;
}

static size_t getWrite(char* data, size_t one, size_t size, void* to) {
	(void)one;
	(void)to;
	if (size > getEnd - getAt) return 0;
	if (getMemory) memcpy(getMemory + getAt, data, size);
	else {
		if (fwrite(data, 1, size, getOut) != size) {
			getDiskBad = true;
			return 0;
		}
		getUnsaved += size;
	}
	getAt += size;
	return size;
}

// Gets the bytes from getAt up to getEnd of one file. The checksums say afterwards whether it is the right one, so it
// does not matter who signed for the connection.
static int getPull(CURL* curl, CURLM* multi, const char* name, u32 skip, const char* path) {
	char url[256], range[40];
	snprintf(url, sizeof(url), GET_URL "%s", name);
	FILE* other = getTest ? fopen(AUTOTEST_DIR "autotest_geturl.txt", "r") : NULL; // so that a test can lose connections
	if (other) {
		char base[128];
		if (fscanf(other, "%127s", base) == 1) snprintf(url, sizeof(url), "%s%s", base, name);
		fclose(other);
	}
	curl_easy_reset(curl);
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 3L);
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 100L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
	curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 64 * 1024L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "libcurl");
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, getWrite);
	if (path) {
		snprintf(range, sizeof(range), "%lu-%lu", (unsigned long)(skip + getAt), (unsigned long)(skip + getEnd - 1));
		curl_easy_setopt(curl, CURLOPT_RANGE, range);
		if (!getOpen(path, getAt)) {
			getClose();
			return GET_DISK;
		}
	}
	int rc = GET_LOST, running = 1;
	getDiskBad = false;
	curl_multi_add_handle(multi, curl);
	while (running) {
		if (curl_multi_perform(multi, &running) != CURLM_OK) break;
		if (path && getUnsaved >= GET_SAVE && (!getClose() || !getOpen(path, getAt))) {
			getDiskBad = true;
			break;
		}
		if (getKeepUp(NULL)) {
			rc = GET_STOPPED;
			break;
		}
		if (running) curl_multi_wait(multi, NULL, 0, 50, NULL);
	}
	int left;
	CURLMsg* message = curl_multi_info_read(multi, &left);
	long status = 0;
	curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
	int result = message ? (int)message->data.result : -1;
	if (rc != GET_STOPPED && message) {
		if (result == CURLE_OK && getAt == getEnd) rc = GET_DONE;
		else if (status >= 400 || result == CURLE_OK) rc = GET_REFUSED;
	}
	curl_multi_remove_handle(multi, curl);
	if ((path && !getClose()) || getDiskBad) rc = GET_DISK;
	if (rc != GET_DONE) logLine("game files, %s: %s, curl %d, status %ld, at %lu of %lu", name, rc == GET_STOPPED ? "stopped" : rc == GET_DISK ? "card trouble" : "failed", result, status, (unsigned long)getAt, (unsigned long)getEnd);
	if (getTest) {
		FILE* f = fopen(AUTOTEST_DIR "autotest_get.txt", "a");
		if (f) fprintf(f, "get %s rc=%d curl=%d status=%ld at=%lu of %lu\n", name, rc, result, status, (unsigned long)getAt, (unsigned long)getEnd);
		if (f) fclose(f);
	}
	return rc;
}

static bool getSumRight(const u8* data, u32 size, const u8* right) {
	u8 sum[32];
	return mbedtls_sha256_ret(data, size, sum, 0) == 0 && memcmp(sum, right, 32) == 0;
}

static u32 getSize(const char* path) {
	struct stat found;
	return stat(path, &found) == 0 ? (u32)found.st_size : 0;
}

// The small files first. What was there belongs to another data file and would point at the wrong things.
static int getIndexes(CURL* curl, CURLM* multi) {
	remove(GET_WHOLE);
	remove(GET_WHOLE ".part"); // from the first version of this
	for (size_t i = 0; i < sizeof(GET_INDEXES) / sizeof(GET_INDEXES[0]); i++) {
		char name[16], path[80];
		snprintf(name, sizeof(name), "idx%d", GET_INDEXES[i].archive);
		snprintf(path, sizeof(path), GET_DIR "/main_file_cache.%s", name);
		getAt = 0;
		getEnd = GET_INDEXES[i].size;
		getMemory = malloc(getEnd);
		if (!getMemory) return GET_DISK;
		int rc = GET_DONE;
		FILE* f = getSize(path) == getEnd ? fopen(path, "rb") : NULL; // from a try that got this far
		bool have = f && fread(getMemory, 1, getEnd, f) == getEnd && getSumRight(getMemory, getEnd, GET_INDEXES[i].sum);
		if (f) fclose(f);
		if (!have) {
			rc = getPull(curl, multi, name, 0, NULL);
			if (rc == GET_DONE && !getSumRight(getMemory, getEnd, GET_INDEXES[i].sum)) rc = GET_WRONG;
			if (rc == GET_DONE) {
				f = fopen(path, "wb");
				if (!f || fwrite(getMemory, 1, getEnd, f) != getEnd) rc = GET_DISK;
				if (f && fclose(f) != 0) rc = GET_DISK;
			}
		}
		free(getMemory);
		getMemory = NULL;
		getAt = 0;
		if (rc != GET_DONE) return rc;
	}
	return GET_DONE;
}

// Whether the whole data file is what it should be. It is worth the time: a card that forgets is not that rare.
static int getCheck(void) {
	const u32 size = 256 * 1024;
	u8 sum[32], *block = malloc(size);
	FILE* f = fopen(GET_PART, "rb");
	int rc = block && f ? GET_DONE : GET_DISK;
	mbedtls_sha256_context sha;
	mbedtls_sha256_init(&sha);
	mbedtls_sha256_starts_ret(&sha, 0);
	for (u32 done = 0; done < GET_DATA_SIZE && rc == GET_DONE;) {
		size_t got = fread(block, 1, size, f);
		if (!got) rc = GET_DISK;
		mbedtls_sha256_update_ret(&sha, block, got);
		done += got;
		if (getKeepUp("Checking the files...")) rc = GET_STOPPED;
	}
	mbedtls_sha256_finish_ret(&sha, sum);
	mbedtls_sha256_free(&sha);
	if (f) fclose(f);
	free(block);
	if (rc == GET_DONE && memcmp(sum, GET_DATA_SUM, 32) != 0) {
		remove(GET_PART);
		rc = GET_WRONG;
	}
	return rc;
}

// Goes on from wherever it is.
static int getAll(CURL* curl, CURLM* multi, bool fresh) {
	struct stat found;
	getBase = getAt = 0;
	int rc;
	if (stat(GET_PART, &found) != 0) {
		if ((rc = getIndexes(curl, multi)) != GET_DONE) return rc;
		FILE* f = fopen(GET_PART, "wb");
		if (!f || fclose(f) != 0) return GET_DISK;
	}
	if (!titleLoaded && getSize(GET_DIR "/" GET_ART) != GET_ART_COUNT * 520) {
		getEnd = GET_ART_COUNT * 520;
		if ((rc = getPull(curl, multi, "dat2", GET_ART_FIRST * 520, GET_DIR "/" GET_ART)) != GET_DONE) return rc;
	}
	if (!titleLoaded) {
		getArt();
		if (titleLoaded) getTop();
	}
	getBase = GET_ART_COUNT * 520;
	getAt = getSize(GET_PART);
	getEnd = GET_DATA_SIZE;
	if (getAt > getEnd) getAt = 0;
	if (fresh && getAt < getEnd) getAt = getAt > GET_BACK ? getAt - GET_BACK : 0;
	getSince = nowMs();
	getSinceBytes = getBase + getAt;
	if (getAt < getEnd && (rc = getPull(curl, multi, "dat2", 0, GET_PART)) != GET_DONE) return rc;
	if ((rc = getCheck()) != GET_DONE) return rc;
	remove(GET_WHOLE);
	if (rename(GET_PART, GET_WHOLE) != 0) return GET_DISK;
	remove(GET_DIR "/" GET_ART);
	return GET_DONE;
}

static bool getRoom(void) {
	struct statvfs card;
	struct stat part;
	if (statvfs("sdmc:/", &card) != 0) return true; // it will show soon enough
	unsigned long long have = (unsigned long long)card.f_bavail * card.f_frsize;
	if (stat(GET_PART, &part) == 0) have += (unsigned long long)part.st_size;
	return have >= GET_ROOM_MB * 1024ull * 1024;
}

// Returns what went wrong, or NULL if it is all there or was stopped.
static const char* const* getRun(bool* whole) {
	static const char* const NO_WIFI[] = {"The 3DS could not use the network.", "Check that the Wi-Fi is on.", NULL};
	static const char* const NO_SERVER[] = {"The files could not be reached.", "Check the Wi-Fi, or try again later.", NULL};
	static const char* const LOST[] = {"The connection keeps getting lost.", "What was downloaded is kept.", NULL};
	static const char* const FULL[] = {"The SD card is too full.", "The game files need about 100 MB.", NULL};
	static const char* const WRONG[] = {"What came in was damaged.", "It has to be downloaded again.", NULL};
	static const char* const DISK[] = {"The SD card could not be written.", "It may be full, or locked.", NULL};
	getStopping = false;
	if (!getRoom()) return FULL;
	getDrawn = nowMs();
	getDrawProgress(NULL);
	if (!socBegin()) return NO_WIFI;
	sslcInit(0); // for the chance numbers of the secure connection
	curl_global_init(CURL_GLOBAL_DEFAULT);
	CURL* curl = curl_easy_init();
	CURLM* multi = curl_multi_init();
	int rc = GET_LOST;
	bool ever = false;
	for (int tries = 0; curl && multi && tries < GET_TRIES;) {
		getSince = nowMs();
		getSinceBytes = 0;
		u32 had = getSize(GET_PART);
		rc = getAll(curl, multi, tries == 0 && !ever);
		if (rc != GET_LOST) break;
		bool more = getSize(GET_PART) > had;
		ever |= more;
		tries = more ? 1 : tries + 1;
		for (long until = nowMs() + GET_WAIT_MS; nowMs() < until && !getStopping;) {
			getKeepUp("Connection lost. Trying again...");
			gspWaitForVBlank();
		}
		if (getStopping) {
			rc = GET_STOPPED;
			break;
		}
	}
	if (multi) curl_multi_cleanup(multi);
	if (curl) curl_easy_cleanup(curl);
	curl_global_cleanup();
	sslcExit();
	*whole = rc == GET_DONE;
	logLine("game files: %s", rc == GET_DONE ? "all there" : rc == GET_WRONG ? "damaged" : "not all there");
	if (rc == GET_DONE || rc == GET_STOPPED) return NULL;
	return rc == GET_DISK ? DISK : rc == GET_WRONG ? WRONG : rc == GET_REFUSED || !ever ? NO_SERVER : LOST;
}

// The network takes a megabyte that the game has other uses for until someone logs in.
static void getGiveBack(void) {
	if (!socBuffer) return;
	socExit();
	free(socBuffer);
	socBuffer = NULL;
}

// Returns false if the player leaves without them.
static bool getFilesPage(bool none) {
	static const char* const NONE[] = {"The SD card has no game files yet.", "They can be downloaded over Wi-Fi.", "It is about 95 MB, only needed once.", NULL};
	static const char* const BROKEN[] = {"The game files on the SD card are", "damaged or not complete. They can be", "downloaded again, about 95 MB.", NULL};
	static const char* const PART[] = {"The download was not finished.", "It goes on from where it stopped.", NULL};
	struct stat found;
	getTest = stat(ONLINE_TEST_FILE, &found) == 0;
	getLeaving = false;
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/rs3ds", 0777);
	mkdir(GET_DIR, 0777);
	aptSetSleepAllowed(false); // closing the lid would drop the connection
	const char* const* trouble = NULL;
	bool whole = false, dirty = true, pressed = false;
	getArt(); // from a download that was stopped
	getTop();
	while (!whole && !getLeaving && aptMainLoop()) {
		if (dirty) {
			bool begun = stat(GET_PART, &found) == 0;
			u8* fb = getPage(trouble ? "The download stopped" : "Game files", trouble ? trouble : begun ? PART : none ? NONE : BROKEN);
			getButton(fb, GET_YES_X, trouble ? "Try again" : begun ? "Continue" : "Download", SKIN_YES);
			getButton(fb, GET_NO_X, "Exit", SKIN_NO);
			getPresent(fb, true);
			dirty = false;
		}
		hidScanInput();
		u32 down = hidKeysDown();
		if ((down & KEY_START) || ((down & KEY_TOUCH) && getPressed(GET_NO_X))) break;
		if ((down & (KEY_A | KEY_ZR)) || ((down & KEY_TOUCH) && getPressed(GET_YES_X)) || (getTest && !pressed)) {
			pressed = dirty = true;
			trouble = getRun(&whole);
		}
		gspWaitForVBlank();
	}
	aptSetSleepAllowed(true);
	getGiveBack();
	return whole;
}
