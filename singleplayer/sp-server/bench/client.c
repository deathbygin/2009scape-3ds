// Plays a fixed script against a server and says when each part starts and ends. usage: client <port> <name>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winsock2.h>
#include <windows.h>
#include "../../../core/netclient.h"
static NetClient net;
static int hits, chats;
static long now_ms(void) { return (long)GetTickCount(); }
static long long wall(void) { FILETIME f; GetSystemTimeAsFileTime(&f); return (((long long)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000) - 11644473600000LL; }
static void on_message(const char* t) { chats++; if (getenv("CHAT")) printf("  : %s\n", t); }
static void run_for(int ms) {
	long end = now_ms() + ms;
	while (now_ms() < end && net_poll(&net, now_ms()) == 0) {
		for (int i = 0; i < net.npcCount; i++) { hits += net.npcs[i].newHitCount; net.npcs[i].newHitCount = 0; }
		Sleep(20);
	}
}
static void cmd(const char* text) { net_command(&net, text); run_for(700); }
static void tele(int x, int y) { char t[64]; snprintf(t, sizeof(t), "tele %d %d 0", x, y); cmd(t); run_for(4000); }
static void wander(int ms) {
	long end = now_ms() + ms; int k = 0;
	int x = net_world_x(&net), y = net_world_y(&net);
	static const int D[8][2] = {{6,0},{6,6},{0,8},{-6,6},{-8,0},{-6,-6},{0,-8},{6,-6}};
	while (now_ms() < end && net.connected) { net_walk(&net, x + D[k & 7][0], y + D[k & 7][1], 1); k++; run_for(2400); }
}
// Attacks whatever of the given kinds is nearest, again and again.
static void fight(int ms, const int* kinds, int option) {
	long end = now_ms() + ms;
	while (now_ms() < end && net.connected) {
		int best = -1, least = 1 << 30;
		for (int i = 0; i < net.npcCount; i++) for (const int* k = kinds; *k; k++) if (net.npcs[i].type == *k) {
			int dx = net.npcs[i].x - net.localX, dy = net.npcs[i].y - net.localY, d = dx * dx + dy * dy;
			if (d < least) least = d, best = net.npcs[i].index;
		}
		if (best >= 0) net_npc_action(&net, option, best);
		run_for(3000);
	}
}
static int span = 30000, longSpan;
static void part(const char* name, int start) { const char* only = getenv("ONLY"); if (only) { span = strcmp(only, name) ? 0 : longSpan; if (start && span) { char p[200]; snprintf(p, sizeof(p), "../sp-server/run-p-%s/reset", only); FILE* f = fopen(p, "w"); if (f) fclose(f); } } printf("%s %s %lld tile=%d,%d npcs=%d hits=%d connected=%d\n", start ? "START" : "END", name, wall(), net_world_x(&net), net_world_y(&net), net.npcCount, hits, net.connected); fflush(stdout); if (!start) { hits = 0; run_for(span ? 9000 : 100); } }
int main(int argc, char** argv) {
	int port = atoi(argv[1]);
	span = longSpan = getenv("SPAN") ? atoi(getenv("SPAN")) : 30000;
	WSADATA w; WSAStartup(MAKEWORD(2, 2), &w);
	part("empty", 1); Sleep((DWORD)span); part("empty", 0);
	if (net_login(&net, "127.0.0.1", port, argv[2], "password1")) { printf("FAILED login %d %s\n", net.reply, net.error); return 2; }
	run_for(2500); cmd("setattribute /save:tutorial:stage 73"); cmd("setattribute /save:tutorial:complete true"); cmd("tele 3222 3218 0"); run_for(3000); net_close(&net); Sleep(12000);
	if (net_login(&net, "127.0.0.1", port, argv[2], "password1")) { printf("FAILED login %d %s\n", net.reply, net.error); return 2; }
	net.onMessage = on_message;
	run_for(3000); if (net.inLobby) net_play(&net); run_for(5000);
	tele(3222, 3218); part("lumbridge", 1); run_for(span); part("lumbridge", 0);
	part("walking", 1); wander(span); part("walking", 0);
	cmd("max"); cmd("god");
	tele(3257, 3267); part("cows", 1); { static const int K[] = {81, 397, 1766, 1767, 1768, 0}; fight(span, K, 1); if (!hits) fight(span, K, 0); } part("cows", 0);
	tele(3247, 3245); part("goblins", 1); { static const int K[] = {2274, 2275, 2276, 2277, 2278, 2279, 2280, 2281, 101, 100, 298, 299, 4407, 4408, 4409, 4410, 4411, 4412, 1769, 1770, 1771, 1772, 1773, 1774, 1775, 1776, 444, 445, 0}; fight(span, K, 1); } part("goblins", 0);
	part("travel", 1); { static const int T[][2] = {{3213,3428},{2964,3378},{3093,3493},{2757,3477},{2662,3305},{3165,3487},{3293,3174},{2606,3093},{3493,3485},{2852,2955}}; for (int i = 0; i < 10 && span; i++) tele(T[i][0], T[i][1]); } part("travel", 0);
	tele(3213, 3428); part("varrock", 1); run_for(span); part("varrock", 0);
	tele(2528, 2912); part("crowd", 1); run_for(span); part("crowd", 0);
	tele(3222, 3218); part("back", 1); run_for(span); part("back", 0);
	net_close(&net); return 0;
}
