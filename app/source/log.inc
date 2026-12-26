// What happened, in log.txt on the card, for when a player has a problem to report. The one of the session before is kept
// beside it. Only events are written, never something in every frame, and each line is on the card before the game goes
// on, so that the last ones are there after a crash. No name, no password, no chat and no address of a server at home:
// it has to be safe to post for everyone to see.

#include <stdarg.h>
#include "version.h"

#define LOG_DIR "sdmc:/3ds/rs3ds/"
#define LOG_FILE LOG_DIR "log.txt"
#define LOG_BEFORE LOG_DIR "log_before.txt"
#define LOG_MOST (48 * 1024) // then the older half goes
#define LOG_LINE 200
#define LOG_OVER "closed as it should"

static LightLock logLock; // a map is built, and written about, on another thread
static bool logReady = false;
static bool logCrashed = false; // the session before never got to its last line
static long logSize = 0;
static char logLast[LOG_LINE];
static int logSame = 0; // how often the last line has come again since
static char logConsole[24] = "unknown";
static char serverHost[64]; // in online.inc

// The end of a file from the start of a line on. Returns how much there is.
static size_t logTail(const char* path, char* out, size_t size) {
	FILE* f = fopen(path, "rb");
	size_t n = 0;
	out[0] = 0;
	if (!f) return 0;
	fseek(f, 0, SEEK_END);
	long length = ftell(f), from = length > (long)size - 1 ? length - ((long)size - 1) : 0;
	fseek(f, from, SEEK_SET);
	n = fread(out, 1, size - 1, f);
	fclose(f);
	out[n] = 0;
	char* line = from ? strchr(out, '\n') : NULL;
	if (line) {
		n -= (size_t)(line + 1 - out);
		memmove(out, line + 1, n + 1);
	}
	return n;
}

// Someone's own server is nobody else's business.
static void logHide(char* text) {
	size_t length = strlen(serverHost);
	if (length < 3 || strcasecmp(serverHost, "play.2009scape.org") == 0) return;
	for (char* at = text; *at;) {
		if (strncasecmp(at, serverHost, length) != 0) {
			at++;
			continue;
		}
		memset(at, '*', 3);
		memmove(at + 3, at + length, strlen(at + length) + 1);
		at += 3;
	}
}

static void logShorten(void) {
	char* kept = malloc(LOG_MOST / 2);
	if (!kept) return;
	size_t n = logTail(LOG_FILE, kept, LOG_MOST / 2);
	FILE* f = fopen(LOG_FILE, "wb");
	if (f) {
		logSize = fprintf(f, "(older lines were left out)\n");
		logSize += (long)fwrite(kept, 1, n, f);
		fclose(f);
	}
	free(kept);
}

static void logPut(const char* text) {
	FILE* f = fopen(LOG_FILE, "ab");
	if (!f) return;
	long s = (nowMs() - 60000) / 1000; // the clock starts a minute early
	int n = fprintf(f, "%ld:%02ld:%02ld %s\n", s / 3600, s / 60 % 60, s % 60, text);
	if (n > 0) logSize += n;
	fclose(f);
}

__attribute__((format(printf, 1, 2))) static void logLine(const char* format, ...) {
	char text[LOG_LINE];
	if (!logReady) return;
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	logHide(text);
	for (char* at = text; *at; at++) if (*at < ' ' || *at > '~') *at = ' ';
	LightLock_Lock(&logLock);
	if (strcmp(text, logLast) == 0) logSame++;
	else {
		if (logSame) {
			char again[40];
			snprintf(again, sizeof(again), "(%d more of the same)", logSame);
			logPut(again);
		}
		logSame = 0;
		strcpy(logLast, text);
		logPut(text);
		if (logSize > LOG_MOST) logShorten();
	}
	LightLock_Unlock(&logLock);
}

static void logMemory(const char* when) {
	struct mallinfo info = mallinfo();
	logLine("memory %s: heap %d of %lu KB, gpu %lu KB free", when, info.uordblks >> 10, (unsigned long)(__ctru_heap_size >> 10), (unsigned long)(linearSpaceFree() >> 10));
}

static void logBegin(void) {
	static const char* const MODELS[] = {"Old 3DS", "Old 3DS XL", "New 3DS", "Old 2DS", "New 3DS XL", "New 2DS XL"};
	char end[160], date[40] = "";
	LightLock_Init(&logLock);
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/rs3ds", 0777);
	logCrashed = logTail(LOG_FILE, end, sizeof(end)) > 0 && !strstr(end, LOG_OVER);
	remove(LOG_BEFORE);
	rename(LOG_FILE, LOG_BEFORE);
	logReady = true;
	u8 model = 255;
	if (R_SUCCEEDED(cfguInit())) {
		if (R_FAILED(CFGU_GetSystemModel(&model))) model = 255;
		cfguExit();
	}
	if (model < 6) snprintf(logConsole, sizeof(logConsole), "%s", MODELS[model]);
	time_t now = time(NULL);
	struct tm at;
	if (gmtime_r(&now, &at)) strftime(date, sizeof(date), "%Y-%m-%d %H:%M", &at);
	u32 kernel = osGetKernelVersion();
	logLine("2009scape 3DS %s (%s) on a %s, kernel %lu.%lu", APP_VERSION, envIsHomebrew() ? "3dsx" : "cia", logConsole, (unsigned long)GET_VERSION_MAJOR(kernel), (unsigned long)GET_VERSION_MINOR(kernel));
	logLine("console's date %s, app memory %lu MB", date, (unsigned long)(osGetMemRegionSize(MEMREGION_APPLICATION) >> 20));
	if (logCrashed) logLine("the session before did not close: a crash, or the console was switched off. See log_before.txt");
}

static void logEnd(const char* why) {
	logLine("%s: " LOG_OVER, why);
}
