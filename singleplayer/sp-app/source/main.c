// Singleplayer test 2: the real server alone on a New 3DS, in our interpreter on the spare core. The app's own network code
// plays a fixed script against it, inside this program. Results go to the screen and to sdmc:/3ds/sp-test/result.txt.
#include <3ds.h>
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include "vm.h"
#include "netclient.h"

#define HEAP_SIZE (56u * 1024 * 1024) // the same as the client
#define SPARE_CORE 2
#define FOLDER "sdmc:/3ds/sp-test"
#define CACHE "sdmc:/3ds/rs3ds/cache"
#ifndef WORLD_MB
#define WORLD_MB 40
#endif
#ifndef CODE_KB
#define CODE_KB 3072
#endif
#ifndef SPAN
#define SPAN 15000
#endif

extern u32 __ctru_heap, __ctru_heap_size, __ctru_linear_heap, __ctru_linear_heap_size;
extern char *fake_heap_start, *fake_heap_end;
void mappableInit(u32 addrMin, u32 addrMax);
static u32 memoryLimit;
void __system_allocateHeaps(void) {
	Handle limits = 0; s64 most = 0, used = 0; ResourceLimitType kind = RESLIMIT_COMMIT;
	if (R_FAILED(svcGetResourceLimit(&limits, CUR_PROCESS_HANDLE))) svcBreak(USERBREAK_PANIC);
	svcGetResourceLimitLimitValues(&most, limits, &kind, 1); svcGetResourceLimitCurrentValues(&used, limits, &kind, 1); svcCloseHandle(limits);
	memoryLimit = (u32)most; u32 left = most > used ? (u32)(most - used) & ~0xFFFu : 0;
	__ctru_heap_size = left > HEAP_SIZE + 48u * 1024 * 1024 ? HEAP_SIZE : 12u * 1024 * 1024;
	if (R_FAILED(svcControlMemory(&__ctru_heap, OS_HEAP_AREA_BEGIN, 0, __ctru_heap_size, MEMOP_ALLOC, MEMPERM_READ | MEMPERM_WRITE))) svcBreak(USERBREAK_PANIC);
	__ctru_linear_heap_size = left - __ctru_heap_size;
	while (R_FAILED(svcControlMemory(&__ctru_linear_heap, 0, 0, __ctru_linear_heap_size, MEMOP_ALLOC_LINEAR, MEMPERM_READ | MEMPERM_WRITE))) { if (__ctru_linear_heap_size <= 8u * 1024 * 1024) svcBreak(USERBREAK_PANIC); __ctru_linear_heap_size -= 1024 * 1024; }
	mappableInit(OS_MAP_AREA_BEGIN, OS_MAP_AREA_END); fake_heap_start = (char*)__ctru_heap; fake_heap_end = fake_heap_start + __ctru_heap_size;
}

// ---- showing and keeping the results
static PrintConsole top, bottom; static char report[16384]; static int reportLength;
static void say(const char* format, ...) {
	char line[200]; va_list list; va_start(list, format); vsnprintf(line, sizeof line, format, list); va_end(list);
	consoleSelect(&top); printf("%s\n", line); int n = snprintf(report + reportLength, sizeof report - reportLength, "%s\n", line); if (n > 0 && reportLength + n < (int)sizeof report) reportLength += n;
	FILE* f = fopen(FOLDER "/result.txt", "w"); if (f) { fwrite(report, 1, reportLength, f); fclose(f); }
}
static void ask(const char* format, ...) { char t[400]; va_list list; va_start(list, format); vsnprintf(t, sizeof t, format, list); va_end(list); consoleSelect(&bottom); consoleClear(); printf("\n%s\n", t); }

// ---- what the interpreter asks for
static int card = -1; static u32 linearTaken;
double vm_ms(void) { return svcGetSystemTick() / CPU_TICKS_PER_MSEC; }
void* vm_mem(u32 where, size_t n) { (void)where; if (n < 8u << 20) return calloc(n, 1); void* p = linearAlloc(n); if (p) { memset(p, 0, n); linearTaken += n; } return p; }
bool vm_card(u32 at, void* to, u32 n) { u8* o = to; if (lseek(card, at, SEEK_SET) < 0) return false; while (n) { int k = read(card, o, n > 1 << 20 ? 1 << 20 : n); if (k <= 0) return false; o += k; n -= k; } return true; }
// Where the server's files are: the game's files are the client's own, what is written goes to our folder, the rest comes with the app.
void vm_path(char* b) {
	if (strchr(b, ':')) { char* d = strstr(b, "/data/"); if (!d) return; memmove(b, d + 1, strlen(d)); } // stored in full on the PC
	char c[700]; if (!strncmp(b, "data/cache/", 11)) { snprintf(c, sizeof c, CACHE "/%s", b + 11); strcpy(b, c); return; } struct stat st;
	snprintf(c, sizeof c, FOLDER "/%s", b); if (stat(c, &st)) { char r[700]; snprintf(r, sizeof r, "romfs:/%s", b); if (!stat(r, &st) && !S_ISDIR(st.st_mode)) strcpy(c, r); } strcpy(b, c);
}
FILE* vm_log; static volatile bool failed; static volatile int stage; // 1 loading, 2 running
void vm_die(int code) { fprintf(vm_log, "ended with %d\n", code); fflush(vm_log); failed = true; threadExit(code); for (;;) { } }
void vm_idle(void) { if (stage < 2) stage = 2; }

// ---- ticks
typedef struct { u32 us, gcUs, readUs, made, live, calls, reads, bytes; } Tick;
#define TICKS 4000
static Tick* ticks; static volatile int nticks; static double t0, g0, r0; static u64 made0, calls0; static u32 reads0, bytes0;
void tick_begin(void) { g0 = vm.gcMs; r0 = vm.readMs + vm.segMs; made0 = vm.made; calls0 = vm.calls; reads0 = vm.reads + vm.segReads; bytes0 = vm.readBytes; t0 = vm_ms(); }
void tick_end(void) { if (nticks >= TICKS) return; double t = vm_ms() - t0, g = vm.gcMs - g0; Tick* k = &ticks[nticks]; k->us = (u32)((t - g) * 1000); k->gcUs = (u32)(g * 1000); k->readUs = (u32)((vm.readMs + vm.segMs - r0) * 1000); k->made = (u32)(vm.made - made0); k->live = vm.live; k->calls = (u32)(vm.calls - calls0); k->reads = vm.reads + vm.segReads - reads0; k->bytes = vm.readBytes - bytes0; __dmb(); nticks++; }

static double loadMs; static bool loaded;
static void server(void* none) {
	(void)none; stage = 1; double t = vm_ms(); loaded = vm_load(WORLD_MB << 20, CODE_KB << 10); loadMs = vm_ms() - t; if (!loaded) { failed = true; return; }
	vm_call(vm.start, NULL, 0); if (vm.exc_) { fprintf(vm_log, "ended by "); vm_print_exception(vm.exc_); } fflush(vm_log); failed = true;
}

// ---- the script, the same as on the PC
static NetClient net; static int hits; static bool quit; static double shown;
static long now_ms(void) { return (long)(u32)osGetTime(); }
static bool alive(void) { if (quit || failed) return false; if (!aptMainLoop()) { quit = true; return false; } hidScanInput(); if (hidKeysDown() & KEY_START) quit = true; if (vm_ms() - shown > 100) { gfxFlushBuffers(); gfxSwapBuffers(); shown = vm_ms(); } return !quit; }
static void run_for(int ms) { double end = vm_ms() + ms; while (vm_ms() < end && alive()) { if (net.connected) { net_poll(&net, now_ms()); for (int i = 0; i < net.npcCount; i++) { hits += net.npcs[i].newHitCount; net.npcs[i].newHitCount = 0; } } svcSleepThread(20000000); } }
static void cmd(const char* text) { if (net.connected) net_command(&net, text); run_for(700); }
static void tele(int x, int y) { char t[64]; snprintf(t, sizeof t, "tele %d %d 0", x, y); cmd(t); run_for(4000); }
static void wander(int ms) { double end = vm_ms() + ms; int k = 0, x = net_world_x(&net), y = net_world_y(&net); static const int D[8][2] = {{6,0},{6,6},{0,8},{-6,6},{-8,0},{-6,-6},{0,-8},{6,-6}}; while (vm_ms() < end && net.connected && alive()) { net_walk(&net, x + D[k & 7][0], y + D[k & 7][1], 1); k++; run_for(2400); } }
static void fight(int ms, const int* kinds, int option) {
	double end = vm_ms() + ms; while (vm_ms() < end && net.connected && alive()) { int best = -1, least = 1 << 30; for (int i = 0; i < net.npcCount; i++) for (const int* k = kinds; *k; k++) if (net.npcs[i].type == *k) { int dx = net.npcs[i].x - net.localX, dy = net.npcs[i].y - net.localY, d = dx * dx + dy * dy; if (d < least) least = d, best = net.npcs[i].index; } if (best >= 0) net_npc_action(&net, option, best); run_for(3000); }
}
static int byTime(const void* a, const void* b) { u32 x = *(const u32*)a, y = *(const u32*)b; return x < y ? -1 : x > y; }
static int from; static void begin(const char* name) { ask(" Playing by itself: %s.\n\n This takes about four minutes.\n\n START: stop", name); from = nticks; hits = 0; }
static void end(const char* name) {
	int n = nticks - from; if (n <= 0) { say("%-9s no ticks", name); return; } u32* s = malloc(n * 4); double sum = 0, read = 0, gc = 0; u32 worstRead = 0; for (int i = 0; i < n; i++) { Tick* k = &ticks[from + i]; s[i] = k->us; sum += k->us; read += k->readUs; if (k->readUs > worstRead) worstRead = k->readUs; if (k->gcUs > gc) gc = k->gcUs; }
	qsort(s, n, 4, byTime); say("%-9s%4.0f%5.0f%5.0f%6.0f%6.0f%6.0f%4.0f%4d", name, sum / n / 1000, s[n / 2] / 1000.0, s[(int)(n * .95)] / 1000.0, s[n - 1] / 1000.0, worstRead / 1000.0, gc / 1000, ticks[nticks - 1].live / 1048576.0, net.npcCount); free(s);
}
static bool login(const char* name) { double t = vm_ms(); int r = net_login(&net, "127.0.0.1", 43595, name, "password1"); if (r) { say("Login: reply %d %s", net.reply, net.error); return false; } run_for(3000); if (net.inLobby) net_play(&net); say("Logged in after %.0f ms", vm_ms() - t - 3000); return true; }
static void script(void) {
	begin("nobody there"); run_for(8000); if (failed || quit) return; say("In ms:   mean  mid  95%% worst  card clean  MB npc"); end("empty");
	begin("logging in"); if (!login("bench1")) return; run_for(2500); cmd("setattribute /save:tutorial:stage 73"); cmd("setattribute /save:tutorial:complete true"); cmd("tele 3222 3218 0"); run_for(3000); end("login"); net_close(&net); run_for(12000);
	begin("logging in again"); if (!login("bench1")) return; run_for(5000); end("again"); tele(3222, 3218);
	begin("Lumbridge"); run_for(SPAN); end("lumbridge");
	begin("walking"); wander(SPAN); end("walking"); cmd("max"); cmd("god"); tele(3257, 3267);
	begin("cows"); static const int C[] = {81, 397, 1766, 1767, 1768, 0}; fight(SPAN, C, 1); if (!hits) fight(SPAN, C, 0); end("cows"); tele(3247, 3245);
	begin("goblins"); static const int G[] = {2274, 2275, 2276, 2277, 2278, 2279, 2280, 2281, 101, 100, 298, 299, 4407, 4408, 4409, 4410, 4411, 4412, 1769, 1770, 1771, 1772, 1773, 1774, 1775, 1776, 444, 445, 0}; fight(SPAN, G, 1); end("goblins"); say("  hits %d", hits);
	begin("travel"); static const int T[][2] = {{3213,3428},{2964,3378},{3093,3493},{2757,3477},{2662,3305},{3165,3487},{3293,3174},{2606,3093},{3493,3485},{2852,2955}}; for (int i = 0; i < 10; i++) tele(T[i][0], T[i][1]); end("travel"); tele(3213, 3428);
	begin("Varrock"); run_for(SPAN); end("varrock"); tele(2528, 2912);
	begin("a crowd"); run_for(SPAN); end("crowd"); tele(3222, 3218);
	begin("Lumbridge again"); run_for(SPAN); end("back"); say("At %d,%d, connected %d", net_world_x(&net), net_world_y(&net), net.connected); net_close(&net); begin("saving"); run_for(6000); end("logout");
	struct stat st; say("Saved character: %s", stat(FOLDER "/data/players/bench1.json", &st) ? "MISSING" : "yes");
}

static void cardSpeed(const char* what, const char* path) {
	int f = open(path, O_RDONLY); if (f < 0) { say("%s: cannot be opened", what); return; } u8* b = memalign(64, 65536); double small = 0, big = 0, worst = 0; u32 size = (u32)lseek(f, 0, SEEK_END), at = 12345;
	for (int i = 0; i < 64; i++) { at = (at * 1103515245u + 12345u); lseek(f, (at % (size - 70000)) & ~15u, SEEK_SET); double t = vm_ms(); read(f, b, 4096); t = vm_ms() - t; small += t; if (t > worst) worst = t; } lseek(f, 0, SEEK_SET); double t = vm_ms(); for (int i = 0; i < 32; i++) read(f, b, 65536); big = vm_ms() - t; close(f); free(b); say("%s: 4 KB %.1f ms, worst %.1f; %.1f MB a second", what, small / 64, worst, 2000 / big);
}

int main(void) {
	gfxInitDefault(); consoleInit(GFX_TOP, &top); consoleInit(GFX_BOTTOM, &bottom); osSetSpeedupEnable(true); mkdir("sdmc:/3ds", 0777); mkdir(FOLDER, 0777); mkdir(FOLDER "/data", 0777);
	static const char* DIRS[] = {"players", "playerstats", "serverstore", "eco", "logs"}; for (int i = 0; i < 5; i++) { char p[100]; snprintf(p, sizeof p, FOLDER "/data/%s", DIRS[i]); mkdir(p, 0777); } remove(FOLDER "/data/players/bench1.json");
	aptSetHomeAllowed(false); aptSetSleepAllowed(false); bool isNew = false; APT_CheckNew3DS(&isNew); extern void link_start(void); link_start(); ask(" Starting the world.");
	say("Singleplayer test 2, %s 3DS, %lu MB", isNew ? "New" : "OLD", memoryLimit >> 20);
	vm_log = fopen(FOLDER "/log.txt", "w"); if (!vm_log) { say("The SD card cannot be written"); } else setvbuf(vm_log, NULL, _IOFBF, 8192);
	struct stat st; bool cache = !stat(CACHE "/main_file_cache.dat2", &st); say("Game files: %s, %lu", cache ? "there" : "MISSING", cache ? (u32)st.st_size : 0); ticks = calloc(TICKS, sizeof(Tick));
	if (R_FAILED(romfsInit())) say("No files inside the app"); else if (vm_log && cache && ticks) {
		cardSpeed("Inside the app", "romfs:/world.pak"); cardSpeed("Game files", CACHE "/main_file_cache.dat2"); card = open("romfs:/world.pak", O_RDONLY);
		int before = mallinfo().uordblks; s32 priority = 0x30; svcGetThreadPriority(&priority, CUR_THREAD_HANDLE); Thread t = threadCreate(server, NULL, 256 * 1024, priority + 1, SPARE_CORE, false); if (!t) { say("Core 2 was refused"); t = threadCreate(server, NULL, 256 * 1024, priority + 1, 0, false); }
		while (stage < 2 && alive()) svcSleepThread(20000000);
		if (stage == 2) { say("World ready: loaded in %.1f s, objects %.1f MB", loadMs / 1000, vm.live / 1048576.0); say("Memory: world %d MB, the rest %.1f MB", WORLD_MB, (mallinfo().uordblks - before) / 1048576.0); script(); }
		else if (failed) say(loaded ? "The world did not start, see log.txt" : "The world could not be loaded");
		if (failed && stage == 2) say("THE SERVER STOPPED, see log.txt");
		say("Clean-ups %lu, longest-lived memory %.1f MB", (u32)vm.gcs, vm.live / 1048576.0); say("Card: %lu pages, %lu pieces of code, %lu dropped, %.1f MB", vm.reads, vm.segReads, vm.evicted, vm.readBytes / 1048576.0);
		FILE* f = fopen(FOLDER "/ticks.csv", "w"); if (f) { for (int i = 0; i < nticks; i++) { Tick* k = &ticks[i]; fprintf(f, "%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu\n", k->us, k->gcUs, k->readUs, k->made, k->live, k->calls, k->reads, k->bytes); } fclose(f); }
	}
	say("Finished."); if (vm_log) fflush(vm_log); ask(" Done. You can close it with START.\n\n The results are on the SD card in\n 3ds/sp-test"); aptSetHomeAllowed(true); quit = false;
	while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank(); }
	gfxExit(); _exit(0); // the server's thread ends with the program
}
