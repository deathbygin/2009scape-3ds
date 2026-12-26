// Before anything is loaded: whether GitHub has a newer release than this, and if the player wants it, putting it in
// place. An installed title gets the .cia and has the system install it. One from the Homebrew Launcher gets the .3dsx,
// over its own file. Everything comes into memory and is checked before anything on the card is touched.
// Without a network, or with anything unexpected in the answer, the game just starts.

#include <ctype.h>
#include <mbedtls/ssl.h>

#define UPD_API "https://api.github.com/repos/deathbygin/2009scape-3ds/releases/latest"
#define UPD_FROM "https://github.com/deathbygin/2009scape-3ds/releases/download/" // nothing is taken from elsewhere
#define UPD_NAME "2009scape-3ds" // the names of the files in a release start with this
#define UPD_DIR "sdmc:/3ds/rs3ds/"
#define UPD_ANSWER (512u * 1024)
#define UPD_LEAST (64u * 1024)
#define UPD_MOST (16u * 1024 * 1024)
#define UPD_PIECE (64u * 1024)
#define UPD_CHECK_SECONDS 12L // the longest a start may be held up
#define UPD_CLOCK_OFF (24 * 60 * 60) // seconds the console's clock may be wrong by
#define UPD_TELL_MS 6000 // how long it says that the check failed, if nobody presses anything
#define UPD_TAG 24
#define UPD_PATH 256

enum { UPD_NONE, UPD_CIA, UPD_3DSX };
enum { UPD_GO_ON, UPD_LEAVE };

typedef struct {
	char url[320];
	u32 size;
	u8 sum[32];
} UpdFile;

static int updKind = UPD_NONE;
static char updPath[UPD_PATH];       // of the running .3dsx
static char updTest[128];            // where a test keeps its release, "github" for the real one, or nothing
static bool updPressed;
static u64 updTitle = 0;             // the installed title to start once we have left

static void updNote(const char* what, long a, long b) {
	if (!updTest[0]) return;
	FILE* f = fopen(AUTOTEST_DIR "autotest_update_result.txt", "a");
	if (f) fprintf(f, "%s %ld %ld\n", what, a, b);
	if (f) fclose(f);
}

static bool updElsewhere(void) {
	return updTest[0] && strcmp(updTest, "github") != 0;
}

// ---- versions ----

// "v1.2.1-beta3" as numbers that can be compared from the left. What comes before a release sorts under it.
static bool updVersion(const char* text, int* out) {
	for (int i = 0; i < 5; i++) out[i] = 0;
	if (*text == 'v' || *text == 'V') text++;
	if (*text < '0' || *text > '9') return false;
	for (int i = 0; i < 3; i++) {
		char* end;
		long n = strtol(text, &end, 10);
		if (end == text || n < 0 || n > 9999) return false;
		out[i] = (int)n;
		text = end;
		if (*text != '.' || text[1] < '0' || text[1] > '9') break;
		text++;
	}
	out[3] = 3;
	if (!*text) return true;
	while (*text == '-' || *text == '.' || *text == '_' || *text == ' ') text++;
	out[3] = strncasecmp(text, "alpha", 5) == 0 ? 0 : strncasecmp(text, "rc", 2) == 0 ? 2 : 1;
	while (*text && (*text < '0' || *text > '9')) text++;
	out[4] = *text ? (int)strtol(text, NULL, 10) : 0;
	return true;
}

static bool updNewer(const char* tag, const char* mine) {
	int a[5], b[5];
	if (!updVersion(tag, a) || !updVersion(mine, b)) return false;
	for (int i = 0; i < 5; i++) if (a[i] != b[i]) return a[i] > b[i];
	return false;
}

// ---- the answer ----

// The text after a key, up to its closing quote. Quotes inside other text have a backslash, so a key cannot be found there.
static const char* updText(const char* at, const char* key, char* out, size_t size) {
	char find[40];
	snprintf(find, sizeof(find), "\"%s\":", key);
	if (!at || !(at = strstr(at, find))) return NULL;
	at += strlen(find);
	while (*at == ' ') at++;
	if (*at++ != '"') return NULL;
	size_t n = 0;
	for (; *at && *at != '"'; at++) {
		if (*at == '\\' || n + 1 >= size) return NULL;
		out[n++] = *at;
	}
	out[n] = 0;
	return *at ? at : NULL;
}

static bool updSum(const char* text, u8* out) {
	if (strncmp(text, "sha256:", 7) != 0 || strlen(text) != 7 + 64) return false;
	for (int i = 0; i < 32; i++) {
		unsigned int byte;
		char two[3] = {text[7 + i * 2], text[8 + i * 2], 0};
		if (!isxdigit((u8)two[0]) || !isxdigit((u8)two[1]) || sscanf(two, "%x", &byte) != 1) return false;
		out[i] = (u8)byte;
	}
	return true;
}

// Finds a file of the release. One without a size or a checksum counts as not being there.
static bool updFind(const char* answer, const char* name, UpdFile* out) {
	char text[320];
	const char* at = strstr(answer, "\"assets\":");
	while ((at = strstr(at ? at : "", "\"name\":"))) {
		const char* after = strstr(at + 1, "\"name\":");
		const char* end = updText(at, "name", text, sizeof(text));
		if (!end || strcmp(text, name) != 0) {
			at++;
			continue;
		}
		const char* size = strstr(end, "\"size\":");
		if (!size || (after && size > after)) return false;
		out->size = (u32)strtoul(size + 7, NULL, 10);
		const char* sum = updText(end, "digest", text, sizeof(text));
		if (!sum || (after && sum > after) || !updSum(text, out->sum)) return false;
		const char* url = updText(end, "browser_download_url", out->url, sizeof(out->url));
		if (!url || (after && url > after)) return false;
		const char* from = updElsewhere() ? updTest : UPD_FROM;
		return strncmp(out->url, from, strlen(from)) == 0;
	}
	return false;
}

// ---- pages ----

static void updDraw(const char* heading, const char* what, u32 done, u32 of, const char* button) {
	u8* fb = getPage(heading, NULL);
	drawText(fb, 320, (320 - textWidth(what)) / 2, 58, what, 255, 255, 255);
	if (of) {
		char count[48];
		skinCell(fb, 320, LOADING_BAR_X, 84, LOADING_BAR_W, LOADING_BAR_H, SKIN_DARK);
		fillRect(fb, 320, LOADING_BAR_X + 3, 87, (int)((LOADING_BAR_W - 6) * (u64)done / of), LOADING_BAR_H - 6, 140, 58, 40);
		snprintf(count, sizeof(count), "%lu of %lu KB", (unsigned long)(done / 1000), (unsigned long)(of / 1000));
		drawText(fb, 320, (320 - textWidth(count)) / 2, 110, count, 200, 184, 150);
	}
	if (button) getButton(fb, (320 - GET_BUTTON_W) / 2, button, SKIN_NO);
	static const char* shown;
	getPresent(fb, shown != heading);
	shown = heading;
}

// Two buttons, or one. True for the first.
static bool updAsk(const char* heading, const char* const* lines, const char* yes, const char* no) {
	u8* fb = getPage(heading, lines);
	getButton(fb, no ? GET_YES_X : (320 - GET_BUTTON_W) / 2, yes, SKIN_YES);
	if (no) getButton(fb, GET_NO_X, no, SKIN_NO);
	getPresent(fb, true);
	while (aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown();
		if (updTest[0]) return !updPressed ? (updPressed = true) : !no; // a test says yes once
		if ((down & (KEY_A | KEY_ZR)) || ((down & KEY_TOUCH) && getPressed(no ? GET_YES_X : (320 - GET_BUTTON_W) / 2))) return true;
		if (no && ((down & (KEY_B | KEY_START)) || ((down & KEY_TOUCH) && getPressed(GET_NO_X)))) return false;
		gspWaitForVBlank();
	}
	getLeaving = true;
	return false;
}

// ---- getting ----

// Fills getMemory, which has room for getEnd. Whoever answers for the release has to prove to be GitHub, since the
// checksums come from there. The files themselves are checked with those, so for them it does not matter, and prices are
// only shown.
enum { UPD_A_FILE, UPD_AN_ANSWER, UPD_PRICES };
static int updError; // what curl said of the last one

// Whether a moment comes after another one.
static bool updAfter(const mbedtls_x509_time* a, const struct tm* b) {
	const int A[6] = {a->year, a->mon, a->day, a->hour, a->min, a->sec};
	const int B[6] = {b->tm_year + 1900, b->tm_mon + 1, b->tm_mday, b->tm_hour, b->tm_min, b->tm_sec};
	for (int i = 0; i < 6; i++) if (A[i] != B[i]) return A[i] > B[i];
	return false;
}

// The console's clock has the time of the place and does not know which place, so it can be most of a day away from the
// time in a certificate, and one that was made an hour ago would not count yet. Only the dates get this room: who made
// it, and for whom, is checked as always.
static int updDates(void* unused, mbedtls_x509_crt* crt, int depth, uint32_t* flags) {
	(void)unused;
	(void)depth;
	struct tm at;
	time_t later = time(NULL) + UPD_CLOCK_OFF, earlier = later - 2 * UPD_CLOCK_OFF;
	if ((*flags & MBEDTLS_X509_BADCERT_FUTURE) && gmtime_r(&later, &at) && !updAfter(&crt->valid_from, &at)) *flags &= ~MBEDTLS_X509_BADCERT_FUTURE;
	if ((*flags & MBEDTLS_X509_BADCERT_EXPIRED) && gmtime_r(&earlier, &at) && updAfter(&crt->valid_to, &at)) *flags &= ~MBEDTLS_X509_BADCERT_EXPIRED;
	return 0;
}

static CURLcode updSecure(CURL* curl, void* config, void* unused) {
	(void)curl;
	(void)unused;
	mbedtls_ssl_conf_verify(config, updDates, NULL);
	return CURLE_OK;
}

static int updPull(CURL* curl, CURLM* multi, const char* url, int answer) {
	struct curl_blob roots = {(void*)CA_ROOTS, sizeof(CA_ROOTS), CURL_BLOB_NOCOPY};
	curl_easy_reset(curl);
	curl_easy_setopt(curl, CURLOPT_URL, url);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, answer == UPD_AN_ANSWER ? 1L : 0L);
	curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, answer == UPD_AN_ANSWER ? 2L : 0L);
	if (answer == UPD_AN_ANSWER) curl_easy_setopt(curl, CURLOPT_SSL_CTX_FUNCTION, updSecure);
	if (answer) {
		curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &roots);
		curl_easy_setopt(curl, CURLOPT_TIMEOUT, UPD_CHECK_SECONDS);
		curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "https");
	}
	curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 4L);
	curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
	curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, answer ? 6L : 20L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 100L);
	curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
	curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 64 * 1024L);
	curl_easy_setopt(curl, CURLOPT_USERAGENT, "2009scape-3ds"); // GitHub turns away those without a name
	curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, getWrite);
	getAt = 0;
	int rc = GET_LOST, running = 1;
	long drawn = 0;
	curl_multi_add_handle(multi, curl);
	while (running) {
		if (curl_multi_perform(multi, &running) != CURLM_OK) break;
		if (nowMs() - drawn >= 100) {
			drawn = nowMs();
			if (answer == UPD_PRICES) updDraw("Getting item prices", "This only takes a moment.", 0, 0, "Skip");
			else if (answer) updDraw("Checking for updates", "This only takes a moment.", 0, 0, "Skip");
			else updDraw("Downloading the update", "Please keep the console on.", getAt, getEnd, "Cancel");
		}
		if (getTick()) {
			rc = GET_STOPPED;
			break;
		}
		if (running) curl_multi_wait(multi, NULL, 0, 30, NULL);
	}
	int left;
	CURLMsg* message = curl_multi_info_read(multi, &left);
	int result = updError = message ? (int)message->data.result : -1;
	if (rc != GET_STOPPED && result == CURLE_OK && (answer || getAt == getEnd)) rc = GET_DONE;
	curl_multi_remove_handle(multi, curl);
	updNote(answer ? "answer curl/bytes" : "file curl/bytes", result, (long)getAt);
	if (rc != GET_DONE) logLine("%s: %s, curl %d after %lu bytes", answer == UPD_PRICES ? "prices" : answer ? "update check" : "update download", rc == GET_STOPPED ? "stopped" : "failed", result, (unsigned long)getAt);
	return rc;
}

static int updFetch(CURL* curl, CURLM* multi, const UpdFile* file, u8** out) {
	*out = NULL;
	if (!(getMemory = malloc(file->size))) return GET_DISK;
	getEnd = file->size;
	int rc = updPull(curl, multi, file->url, UPD_A_FILE);
	if (rc == GET_DONE && !getSumRight(getMemory, file->size, file->sum)) rc = GET_WRONG;
	if (rc == GET_DONE) *out = getMemory;
	else free(getMemory);
	getMemory = NULL;
	return rc;
}

// ---- putting it in place ----

static bool updInstall(const u8* data, u32 size) {
	Handle cia;
	u32 done = 0;
	Result rc = amInit();
	if (R_FAILED(rc)) {
		updNote("no am", rc, 0);
		return false;
	}
	rc = AM_StartCiaInstall(MEDIATYPE_SD, &cia);
	if (R_SUCCEEDED(rc)) {
		while (done < size && R_SUCCEEDED(rc)) {
			u32 part = size - done > UPD_PIECE ? UPD_PIECE : size - done, wrote = 0;
			updDraw("Installing the update", "Do not switch the console off.", done, size, NULL);
			rc = FSFILE_Write(cia, &wrote, done, data + done, part, FS_WRITE_FLUSH);
			if (R_SUCCEEDED(rc) && wrote != part) rc = -1;
			done += part;
		}
		if (R_SUCCEEDED(rc)) rc = AM_FinishCiaInstall(cia);
		else AM_CancelCIAInstall(cia);
	}
	amExit();
	updNote("install rc/bytes", rc, (long)done);
	logLine("update install: %08lX after %lu bytes", (unsigned long)rc, (unsigned long)done);
	return R_SUCCEEDED(rc);
}

static bool updHas(const char* path) {
	struct stat found;
	return stat(path, &found) == 0;
}

// Writes it beside the old one and reads it back. Only then do they change places, and the old one goes back if that fails.
static bool updReplace(const char* path, const u8* data, const UpdFile* file) {
	char fresh[UPD_PATH + 8], old[UPD_PATH + 8];
	snprintf(fresh, sizeof(fresh), "%s.new", path);
	snprintf(old, sizeof(old), "%s.old", path);
	FILE* f = fopen(fresh, "wb");
	bool good = f && fwrite(data, 1, file->size, f) == file->size;
	if (f && fclose(f) != 0) good = false;
	u8* back = good ? malloc(file->size) : NULL;
	f = back ? fopen(fresh, "rb") : NULL;
	good = f && fread(back, 1, file->size, f) == file->size && getSumRight(back, file->size, file->sum);
	if (f) fclose(f);
	free(back);
	if (good) {
		remove(old);
		good = rename(path, old) == 0;
		if (good && rename(fresh, path) != 0) {
			rename(old, path);
			good = false;
		}
	}
	remove(good ? old : fresh);
	updNote("replace ok/bytes", good, (long)file->size);
	logLine("update file: %s", good ? "replaced" : "could not be replaced");
	return good;
}

// Asks the Homebrew Launcher's own loader to open this file when we leave. Not every way of starting homebrew has it.
static bool updReopen(void) {
	static u32 args[0x400 / 4];
	Handle loader;
	if (strncmp(updPath, "sdmc:/", 6) != 0 || R_FAILED(svcConnectToPort(&loader, "hb:ldr"))) return false;
	const char* target = updPath + 5; // it wants the path from the card's root
	u32* cmd = getThreadCommandBuffer();
	cmd[0] = IPC_MakeHeader(2, 0, 2);
	cmd[1] = IPC_Desc_StaticBuffer(strlen(target) + 1, 0);
	cmd[2] = (u32)target;
	Result rc = svcSendSyncRequest(loader);
	if (R_SUCCEEDED(rc)) rc = (Result)cmd[1];
	if (R_SUCCEEDED(rc)) {
		args[0] = 1;
		snprintf((char*)&args[1], sizeof(args) - 4, "%s", updPath);
		cmd[0] = IPC_MakeHeader(3, 0, 2);
		cmd[1] = IPC_Desc_StaticBuffer(sizeof(args), 1);
		cmd[2] = (u32)args;
		rc = svcSendSyncRequest(loader);
		if (R_SUCCEEDED(rc)) rc = (Result)cmd[1];
	}
	svcCloseHandle(loader);
	return R_SUCCEEDED(rc);
}

// ---- which release was put in place last ----

// Should a release hold a program that says it is older than its tag, it would otherwise be offered again at every start.
static const char* updMark(void) {
	return updKind == UPD_CIA ? UPD_DIR "updated_cia.txt" : UPD_DIR "updated_3dsx.txt";
}

static bool updHadIt(const char* tag) {
	char last[UPD_TAG] = "";
	FILE* f = fopen(updMark(), "r");
	if (!f) return false;
	if (fscanf(f, "%23s", last) != 1) last[0] = 0;
	fclose(f);
	return strcmp(last, tag) == 0;
}

static void updRemember(const char* tag) {
	FILE* f = fopen(updMark(), "w");
	if (f) fprintf(f, "%s\n", tag);
	if (f) fclose(f);
}

// ---- all of it ----

static void updFindKind(int argc, char** argv) {
	updKind = UPD_NONE;
	if (!envIsHomebrew() && !(updTest[0] && argc > 0 && argv)) { // the emulator does not tell the two apart
		FS_MediaType media; // which the emulator does not know
		if (updTest[0] || (R_SUCCEEDED(FSUSER_GetMediaType(&media)) && media == MEDIATYPE_SD)) updKind = UPD_CIA;
		return;
	}
	size_t length = argc > 0 && argv && argv[0] ? strlen(argv[0]) : 0; // sent over the network it has no file here
	if (length < 11 || length >= sizeof(updPath) || strncmp(argv[0], "sdmc:/", 6) != 0 || strcasecmp(argv[0] + length - 5, ".3dsx") != 0) return;
	strcpy(updPath, argv[0]);
	if (updHas(updPath)) updKind = UPD_3DSX;
}

// The letters and the stone, if the card has the game's files already.
static void updArt(void) {
	if (js5_open(&world.cache, GET_DIR) == 0) {
		loadFonts();
		if (fontsLoaded) {
			loadSkin();
			if (!titleLoaded) titleArt();
		}
	}
	js5_close(&world.cache);
}

static bool updOnline(void) {
	u32 wifi = 1;
	if (R_FAILED(acInit())) return true;
	if (R_FAILED(ACU_GetWifiStatus(&wifi))) wifi = 1;
	acExit();
	return wifi != 0;
}

static int updOffer(CURL* curl, CURLM* multi, const char* tag, const UpdFile* file, const UpdFile* icon, const char* iconPath) {
	static const char* const LOST[] = {"The download did not finish.", "Check the Wi-Fi, or try again later.", NULL};
	static const char* const WRONG[] = {"What came in was damaged.", "Nothing was changed.", NULL};
	static const char* const CARD[] = {"The update could not be put in place.", "The SD card may be full, or locked.", NULL};
	static const char* const DONE[] = {"The update is in place.", "Open the game again to play.", NULL};
	char versions[2][40], size[40];
	snprintf(versions[0], sizeof(versions[0]), "New version: %s", tag[0] == 'v' ? tag + 1 : tag);
	snprintf(versions[1], sizeof(versions[1]), "You have: %s", APP_VERSION);
	snprintf(size, sizeof(size), "Download: %lu.%lu MB", (unsigned long)(file->size / 1000000), (unsigned long)(file->size / 100000 % 10));
	const char* const lines[] = {versions[0], versions[1], size, NULL};
	bool again = updAsk("Update available", lines, "Update", "Later");
	while (again) {
		u8 *data = NULL, *picture = NULL;
		getStopping = false;
		int rc = updFetch(curl, multi, file, &data);
		if (rc == GET_DONE && icon) rc = updFetch(curl, multi, icon, &picture);
		if (rc == GET_DONE) {
			aptSetHomeAllowed(false);
			bool good = updKind == UPD_CIA ? updInstall(data, file->size) : updReplace(updPath, data, file);
			if (good && picture) updReplace(iconPath, picture, icon); // it is only the launcher's picture
			aptSetHomeAllowed(true);
			if (!good) rc = GET_DISK;
		}
		free(data);
		free(picture);
		if (rc == GET_DONE) {
			updRemember(tag);
			if (updKind == UPD_CIA && R_SUCCEEDED(APT_GetProgramID(&updTitle))) updDraw("Update installed", "Starting the new version...", 0, 0, NULL);
			else if (updKind == UPD_3DSX && updReopen()) updDraw("Update installed", "Starting the new version...", 0, 0, NULL);
			else updAsk("Update installed", DONE, "Close", NULL);
			return UPD_LEAVE;
		}
		if (rc == GET_STOPPED) break;
		again = updAsk("The update stopped", rc == GET_WRONG ? WRONG : rc == GET_DISK ? CARD : LOST, "Try again", "Play");
	}
	return UPD_GO_ON;
}

// The game starts all the same, but nobody should think there is nothing newer.
static void updTell(bool clock) {
	static const char* const NO_ANSWER[] = {"GitHub could not be reached.", "The game will start as usual.", NULL};
	static const char* const CLOCK[] = {"GitHub could not be trusted. Is the date", "right in System Settings?", "The game will start as usual.", NULL};
	u8* fb = getPage("Could not check for updates", clock ? CLOCK : NO_ANSWER);
	getButton(fb, (320 - GET_BUTTON_W) / 2, "Play", SKIN_YES);
	getPresent(fb, true);
	updNote("told/clock", 1, clock);
	long since = nowMs();
	while (nowMs() - since < UPD_TELL_MS) {
		if (!aptMainLoop()) {
			getLeaving = true;
			return;
		}
		hidScanInput();
		u32 down = hidKeysDown();
		if ((down & (KEY_A | KEY_ZR | KEY_B | KEY_START)) || ((down & KEY_TOUCH) && getPressed((320 - GET_BUTTON_W) / 2))) return;
		gspWaitForVBlank();
	}
}

static void pricesFetch(CURL* curl, CURLM* multi); // in prices.inc

static int updRun(void) {
	int result = UPD_GO_ON;
	if (!socBegin()) return result;
	sslcInit(0); // for the chance numbers of the secure connection
	curl_global_init(CURL_GLOBAL_DEFAULT);
	CURL* curl = curl_easy_init();
	CURLM* multi = curl_multi_init();
	char url[160], tag[UPD_TAG] = "";
	snprintf(url, sizeof(url), "%s%s", updElsewhere() ? updTest : UPD_API, updElsewhere() ? "latest.json" : "");
	char* answer = curl && multi ? malloc(UPD_ANSWER + 1) : NULL;
	bool offer = false, failed = false, clock = false;
	UpdFile file, icon;
	char iconPath[UPD_PATH];
	bool withIcon = false;
	if (answer) {
		getMemory = (u8*)answer;
		getEnd = UPD_ANSWER;
		int rc = updPull(curl, multi, url, UPD_AN_ANSWER);
		getMemory = NULL;
		answer[rc == GET_DONE ? getAt : 0] = 0;
		const bool read = updText(answer, "tag_name", tag, sizeof(tag)) != NULL;
		failed = !read && rc != GET_STOPPED;
		clock = updError == CURLE_PEER_FAILED_VERIFICATION;
		offer = read && updNewer(tag, APP_VERSION) && !updHadIt(tag)
			&& updFind(answer, updKind == UPD_CIA ? UPD_NAME ".cia" : UPD_NAME ".3dsx", &file) && file.size >= UPD_LEAST && file.size <= UPD_MOST;
		if (offer && updKind == UPD_3DSX) {
			snprintf(iconPath, sizeof(iconPath), "%.*s.smdh", (int)strlen(updPath) - 5, updPath);
			withIcon = updHas(iconPath) && updFind(answer, UPD_NAME ".smdh", &icon) && icon.size > 0 && icon.size <= UPD_LEAST;
		}
		free(answer);
	}
	updNote("offer/kind", offer, updKind);
	if (tag[0]) logLine("newest version %s%s", tag, offer ? ", offered" : "");
	if (failed && !getLeaving) updTell(clock);
	if (offer) result = updOffer(curl, multi, tag, &file, withIcon ? &icon : NULL, iconPath);
	if (result == UPD_GO_ON && curl && multi && !getLeaving) pricesFetch(curl, multi);
	if (multi) curl_multi_cleanup(multi);
	if (curl) curl_easy_cleanup(curl);
	curl_global_cleanup();
	sslcExit();
	return result;
}

// The last thing before leaving: has the system start the title again, which now is the new version.
static void updateStart(void) {
	static u8 message[0x300], proof[0x20];
	if (!updTitle) return;
	aptSetChainloader(updTitle, MEDIATYPE_SD); // should it not work here, there is another try as the program ends
	if (R_SUCCEEDED(APT_PrepareToDoApplicationJump(0, updTitle, MEDIATYPE_SD)) && R_SUCCEEDED(APT_DoApplicationJump(message, sizeof(message), proof)))
		svcSleepThread(10000000000LL); // it is closed during this
}

// True to leave: the new version has been put in place, or the player closed the game.
static bool updatePage(int argc, char** argv) {
#ifdef RS3DS_BENCH
	return false; // it only measures
#endif
	struct stat found;
	getTest = stat(ONLINE_TEST_FILE, &found) == 0;
	if (getTest) { // the other tests are not to be held up
		FILE* f = fopen(AUTOTEST_DIR "autotest_update.txt", "r");
		if (!f) return false;
		static char path[UPD_PATH], *given[] = {path}; // the emulator does not say which file it runs
		int words = fscanf(f, "%127s %255s", updTest, path);
		fclose(f);
		if (words == 2) {
			argc = 1;
			argv = given;
		}
	} else if (stat(AUTOTEST_DIR "autotest.txt", &found) == 0 || stat(AUTOTEST_DIR "offline.txt", &found) == 0) return false;
	updFindKind(argc, argv);
	updNote("kind/wifi", updKind, updOnline());
	if (updKind == UPD_NONE || !updOnline()) return false;
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/rs3ds", 0777);
	getLeaving = getStopping = false;
	aptSetSleepAllowed(false); // closing the lid would drop the connection
	updArt();
	getTop();
	int result = updRun();
	aptSetSleepAllowed(true);
	getGiveBack();
	updNote("leaving", result == UPD_LEAVE || getLeaving, 0);
	return result == UPD_LEAVE || getLeaving;
}
