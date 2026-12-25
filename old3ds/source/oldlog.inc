// Old 3DS only, and only when there is a file old3ds_log_on.txt beside the game's others, since writing to the card holds the
// game up: writes what the memory and the time go to, so that one run on a console tells where it stands. Each line
// is on the card before anything else happens, so the last one shows how far it came.

#include <stdarg.h>

#define OLD_LOG_FILE "sdmc:/3ds/rs3ds/old3ds_log.txt"
#define OLD_LOG_BEFORE "sdmc:/3ds/rs3ds/old3ds_log_before.txt"
#define OLD_LOG_SWITCH "sdmc:/3ds/rs3ds/old3ds_log_on.txt"
#define OLD_LOG_EVERY_MS 10000

static bool oldLogOn = false, oldLogHeld = false; // held while the self-test does its own counting

static void oldLogBegin(void) {
	struct stat there;
	oldLogOn = stat(OLD_LOG_SWITCH, &there) == 0;
}

// What the map on screen was built with, and what the next is. What is off is not made at all, which spares the time and
// memory, so turning something on builds a new map when the player next comes to another area.
typedef struct { bool sea, shadows, decor; } MapDetail;
static MapDetail mapDetail, jobDetail;
static MapDetail detailWanted(void);
static bool detailChanged(void);

static int systemCoreShare = 0; // percent of the system's processor core that may be used
static long oldLogLines = 0;
static double hudFrameMs;

// How much longer the last frame was than one at 60 in a second.
static float frameShare(void) {
	float share = (float)(hudFrameMs / 16.7);
	return share < 0.5f ? 0.5f : share > 6.0f ? 6.0f : share;
}

// What each part of the frames took since the last line about them.
enum { PART_INPUT, PART_ONLINE, PART_NPCS, PART_RENDER, PART_PANEL, PART_COUNT };
static double partMs[PART_COUNT];
static long panelsDrawn = 0;

static u64 partBegin(void) {
	return svcGetSystemTick();
}

static void partEnd(int part, u64 since) {
	partMs[part] += (svcGetSystemTick() - since) / (double)CPU_TICKS_PER_MSEC;
}

static void oldLog(const char* format, ...) {
	if (!oldLogOn || oldLogLines > 4000) return; // hours of play
	if (!oldLogLines) { // the last run's is kept beside it
		remove(OLD_LOG_BEFORE);
		rename(OLD_LOG_FILE, OLD_LOG_BEFORE);
	}
	FILE* f = fopen(OLD_LOG_FILE, oldLogLines++ ? "a" : "w");
	if (!f) return;
	va_list list;
	fprintf(f, "%7.1f ", (nowMs() - 60000) / 1000.0);
	va_start(list, format);
	vfprintf(f, format, list);
	va_end(list);
	fputc('\n', f);
	fclose(f);
}

static void oldLogMemory(const char* where) {
	if (!oldLogOn) return;
	struct mallinfo info = mallinfo();
	oldLog("%s: heap used=%lu KB, reached=%lu of %lu KB; linear free=%lu KB; vram free=%lu KB", where, (unsigned long)info.uordblks >> 10, (unsigned long)info.arena >> 10,
		(unsigned long)__ctru_heap_size >> 10, (unsigned long)linearSpaceFree() >> 10, (unsigned long)vramSpaceFree() >> 10);
}

// The system lends some of its core to those who ask. The more there is of it, the less the building slows the game.
static void oldCoreAsk(void) {
	static const u32 SHARES[] = {50, 30, 20};
	for (int i = 0; i < 3 && !systemCoreShare; i++) if (R_SUCCEEDED(APT_SetAppCpuTimeLimit(SHARES[i]))) systemCoreShare = (int)SHARES[i];
	u32 given = 0;
	APT_GetAppCpuTimeLimit(&given);
	oldLog("system core share asked=%d given=%lu", systemCoreShare, (unsigned long)given);
}
