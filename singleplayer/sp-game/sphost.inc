// The server inside the game: what its interpreter asks for, and its thread on the spare core.
#include <fcntl.h>
#include <unistd.h>
#include "vm.h"
#define SP_FOLDER "sdmc:/3ds/sp-test"
#define SP_CACHE "sdmc:/3ds/rs3ds/cache"
#define SP_WORLD_MB 40
#define SP_CODE_KB 2048
#define SP_CORE 2
void link_start(void);

static int spCard = -1, spHeapUsed = 0, spStage = 0; // 1 loading, 2 running
static volatile bool spFailed = false, spPaused = false, spParked = false;
static Thread spThread;
static s32 spPriority = 0x30;
static double spLoadMs;
FILE* vm_log;

// The game looks at how full its heap is. What the server has of it does not count.
static struct mallinfo spHeap(void) {
	struct mallinfo info = mallinfo();
	info.uordblks -= spHeapUsed;
	return info;
}

double vm_ms(void) { return svcGetSystemTick() / CPU_TICKS_PER_MSEC; }

void* vm_mem(u32 where, size_t n) {
	(void)where;
	if (n < 8u << 20) return calloc(n, 1);
	void* p = linearAlloc(n);
	if (p) memset(p, 0, n);
	return p;
}

bool vm_card(u32 at, void* to, u32 n) {
	u8* o = to;
	if (lseek(spCard, at, SEEK_SET) < 0) return false;
	while (n) {
		int k = read(spCard, o, n > 1 << 20 ? 1 << 20 : n);
		if (k <= 0) return false;
		o += k;
		n -= k;
	}
	return true;
}

// The game's files are the client's own, what is written goes to our folder, the rest comes with the app.
void vm_path(char* b) {
	if (strchr(b, ':')) { // stored in full on the PC
		char* d = strstr(b, "/data/");
		if (!d) return;
		memmove(b, d + 1, strlen(d));
	}
	char c[700];
	struct stat st;
	if (!strncmp(b, "data/cache/", 11)) {
		snprintf(c, sizeof(c), SP_CACHE "/%s", b + 11);
		strcpy(b, c);
		return;
	}
	snprintf(c, sizeof(c), SP_FOLDER "/%s", b);
	if (stat(c, &st)) {
		char r[700];
		snprintf(r, sizeof(r), "romfs:/%s", b);
		if (!stat(r, &st) && !S_ISDIR(st.st_mode)) strcpy(c, r);
	}
	strcpy(b, c);
}

void vm_die(int code) {
	fprintf(vm_log, "ended with %d\n", code);
	fflush(vm_log);
	spFailed = true;
	threadExit(code);
	for (;;) { }
}

void vm_idle(void) {
	if (spStage < 2) spStage = 2;
	while (spPaused) {
		spParked = true;
		svcSleepThread(5000000);
	}
	spParked = false;
}

// Each tick's costs. The times include what other threads on the core took meanwhile, as that is what the player waits for.
typedef struct { u32 us, gcUs, readUs, live; } SpTick;
#define SP_TICKS 6000
static SpTick* spTicks;
static volatile int spTickCount = 0;
static double spT0, spG0, spR0;
void tick_begin(void) { spG0 = vm.gcMs; spR0 = vm.readMs + vm.segMs; spT0 = vm_ms(); }
void tick_end(void) {
	if (spTickCount >= SP_TICKS) return;
	double t = vm_ms() - spT0, g = vm.gcMs - spG0;
	spTicks[spTickCount] = (SpTick){(u32)((t - g) * 1000), (u32)(g * 1000), (u32)((vm.readMs + vm.segMs - spR0) * 1000), vm.live};
	__dmb();
	spTickCount++;
}

static void spMain(void* none) {
	(void)none;
	spStage = 1;
	double t = vm_ms();
	if (!vm_load(SP_WORLD_MB << 20, SP_CODE_KB << 10)) {
		fprintf(vm_log, "the world could not be loaded\n");
		fflush(vm_log);
		spFailed = true;
		return;
	}
	spLoadMs = vm_ms() - t;
	vm_call(vm.start, NULL, 0);
	if (vm.exc_) {
		fprintf(vm_log, "ended by ");
		vm_print_exception(vm.exc_);
	}
	fflush(vm_log);
	spFailed = true;
}

static void spCopy(const char* name) {
	char from[80], to[80];
	static u8 part[16384];
	snprintf(from, sizeof(from), "sdmc:/3ds/rs3ds/%s", name);
	snprintf(to, sizeof(to), SP_FOLDER "/game/%s", name);
	struct stat a, b;
	if (stat(from, &a) || (!stat(to, &b) && a.st_size == b.st_size && a.st_size > 65536)) return;
	FILE *f = fopen(from, "rb"), *g = fopen(to, "wb");
	for (size_t n; f && g && (n = fread(part, 1, sizeof(part), f)) > 0;) fwrite(part, 1, n, g);
	if (f) fclose(f);
	if (g) fclose(g);
}

// The player's own settings are copied, so that this looks and costs what their game does. Nothing goes back.
static void spFolders(void) {
	static const char* const DIRS[] = {"", "/game", "/data", "/data/players", "/data/playerstats", "/data/serverstore", "/data/eco", "/data/logs"};
	static const char* const FILES[] = {"graphics.txt", "buttons.txt", "sound.txt", "plugins.txt", "grounditems.txt", "textures.bin", "worldmap.bin", "wear.bin"};
	char p[80];
	mkdir("sdmc:/3ds", 0777);
	for (int i = 0; i < 8; i++) {
		snprintf(p, sizeof(p), SP_FOLDER "%s", DIRS[i]);
		mkdir(p, 0777);
	}
	for (int i = 0; i < 8; i++) spCopy(FILES[i]);
	remove(SP_FOLDER "/data/players/bench1.json");
	aptSetSleepAllowed(false);
	aptSetHomeAllowed(false);
}

// Loads the world and waits until the server runs. Before the game takes what is left of the memory.
static bool spStart(void) {
	int before = mallinfo().uordblks;
	link_start();
	spTicks = calloc(SP_TICKS, sizeof(SpTick));
	vm_log = fopen(SP_FOLDER "/log.txt", "w");
	if (!vm_log || !spTicks || R_FAILED(romfsInit())) {
		spFailed = true;
		return false;
	}
	setvbuf(vm_log, NULL, _IOFBF, 8192);
	spCard = open("romfs:/world.pak", O_RDONLY);
	svcGetThreadPriority(&spPriority, CUR_THREAD_HANDLE);
	spThread = threadCreate(spMain, NULL, 256 * 1024, spPriority, SP_CORE, false);
	if (!spThread) spFailed = true;
	while (spStage < 2 && !spFailed) svcSleepThread(20000000);
	spHeapUsed = mallinfo().uordblks - before;
	return !spFailed;
}

// Whether the server goes before the builder of maps on the core they share.
static void spFirst(bool first) { svcSetThreadPriority(threadGetHandle(spThread), first ? spPriority : spPriority + 3); }
