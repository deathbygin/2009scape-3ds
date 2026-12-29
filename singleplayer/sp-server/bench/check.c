// Plays through things a player does and prints what came of them, to compare two servers. usage: check <port> <name>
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
static void on_message(const char* t) { chats++; printf("  says: %s\n", t); }
static void run_for(int ms) {
	long end = now_ms() + ms;
	while (now_ms() < end && net_poll(&net, now_ms()) == 0) {
		for (int i = 0; i < net.npcCount; i++) { hits += net.npcs[i].newHitCount; net.npcs[i].newHitCount = 0; }
		Sleep(20);
	}
}
static void step(const char* t) { printf("## %s\n", t); fflush(stdout); }
static void cmd(const char* text) { net_command(&net, text); run_for(700); }
static void tele(int x, int y) { char t[64]; snprintf(t, sizeof(t), "tele %d %d 0", x, y); cmd(t); run_for(4000); }
static void wander(int ms) {
	long end = now_ms() + ms; int k = 0;
	int x = net_world_x(&net), y = net_world_y(&net);
	static const int D[8][2] = {{6,0},{6,6},{0,8},{-6,6},{-8,0},{-6,-6},{0,-8},{6,-6}};
	while (now_ms() < end && net.connected) { net_walk(&net, x + D[k & 7][0], y + D[k & 7][1], 1); k++; run_for(2400); }
}

static int near_npc(int type) { int best = -1, least = 1 << 30; for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].type == type) { int dx = net.npcs[i].x - net.localX, dy = net.npcs[i].y - net.localY, d = dx * dx + dy * dy; if (d < least) least = d, best = net.npcs[i].index; } return best; }
static void npc(int type, int option, int ms) { int i = near_npc(type); if (i < 0) { printf("  no npc %d here\n", type); return; } net_npc_action(&net, option, i); run_for(ms); }
static void place(void) { printf("  at %d,%d,%d\n", net_world_x(&net), net_world_y(&net), net.plane); }
static void go_on(void) { for (int k = 0; k < 12; k++) { int any = 0; for (int i = 0; i < net.subCount; i++) { int id = net.subs[i].id, c = id == 241 || id == 64 ? 5 : id == 242 || id == 65 ? 6 : id == 243 || id == 66 ? 7 : id == 244 || id == 67 ? 8 : id >= 210 && id <= 214 ? id - 209 : -1; if (c < 0) continue; any = 1; net_continue(&net, id << 16 | c); break; } if (!any) return; run_for(1300); } }
static void screens(void) { for (int i = 0; i < net.subCount; i++) if (net.subs[i].id >= 0) { int id = net.subs[i].id; if ((net.subs[i].parent >> 16) == net.rootInterface && !(id == 137 || id == 740 || id == 372 || id == 241 || id == 242 || id == 243 || id == 228 || id == 230 || id == 232 || id == 64 || id == 65 || id == 66 || id == 620 || id == 762 || id == 763 || id == 621)) continue; for (int c = 0; c < 30; c++) { const char* t = net_component_text(&net, id << 16 | c); if (t && *t && (id == 620 || id == 740 || id == 372 || (id >= 64 && id <= 67) || (id >= 210 && id <= 244))) printf("  screen %d.%d: %.70s\n", id, c, t); } } }
static void inv(int id) { const NetInv* v = net_inventory(&net, id); printf("  items %d:", id); if (v) for (int i = 0; i < v->count; i++) if (v->items[i] >= 0 && v->amounts[i]) printf(" %dx%d", v->items[i], v->amounts[i]); printf("\n"); }
static int slot(int item) { const NetInv* v = net_inventory(&net, 93); if (v) for (int i = 0; i < v->count; i++) if (v->items[i] == item) return i; return -1; }
static void who(void) { static int n[20000]; memset(n, 0, sizeof(n)); for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].type >= 0 && net.npcs[i].type < 20000) n[net.npcs[i].type]++; printf("  npcs:"); for (int i = 0; i < 20000; i++) if (n[i]) printf(" %dx%d", i, n[i]); printf("\n"); }
static void ground(void) { printf("  ground:"); for (int i = 0; i < net.groundCount; i++) printf(" %dx%d", net.ground[i].id, net.ground[i].amount); printf("\n"); }
#define INV (149 << 16)
static void skills(void) { printf("  xp:"); for (int i = 0; i < 24; i++) printf(" %d", net.skillXp[i]); printf("  hp %d\n", net.skillLevel[3]); }
static void login(int port, const char* name) { if (net_login(&net, "127.0.0.1", port, name, "password1")) { printf("FAILED login %d %s\n", net.reply, net.error); exit(2); } net.onMessage = on_message; run_for(3000); if (net.inLobby) net_play(&net); run_for(4000); }
int main(int argc, char** argv) {
	int port = atoi(argv[1]); const char* name = "check1";
	WSADATA w; WSAStartup(MAKEWORD(2, 2), &w);
	if (net_login(&net, "127.0.0.1", port, name, "password1")) { printf("FAILED login %d %s\n", net.reply, net.error); return 2; }
	run_for(2500); cmd("setattribute /save:tutorial:stage 73"); cmd("setattribute /save:tutorial:complete true"); cmd("tele 3222 3218 0"); run_for(3000); net_close(&net); Sleep(12000);
	login(port, name); step("start"); place(); inv(93);
	step("characters in many places");
	{ static const int T[][2] = {{3222,3218},{3213,3428},{2964,3378},{3093,3493},{2757,3477},{2662,3305},{3165,3487},{3293,3174},{2606,3093},{3493,3485},{2852,2955},{2465,9896},{3162,9574},{2658,3673},{2440,3090},{3170,3885},{2869,9777},{2400,4440},{1888,5089},{2465,3440}}; for (int i = 0; i < 20; i++) { tele(T[i][0], T[i][1]); place(); who(); ground(); } }
	screens(); go_on(); screens(); place();
	step("talk"); tele(3231, 3203); npc(519, 0, 5000); screens(); go_on(); net_close_modal(&net); run_for(1500);
	tele(3243, 3207); npc(456, 0, 5000); screens(); go_on(); net_close_modal(&net); run_for(1500);
	tele(3209, 3214); npc(278, 0, 5000); screens(); go_on(); net_close_modal(&net); run_for(1500);
	step("shop"); cmd("item 995 100000"); tele(3231, 3203); npc(519, 2, 5000); screens(); for (int i = 0; i < net.invCount; i++) if (net.invs[i].id != 93 && net.invs[i].id != 94) inv(net.invs[i].id); net_close_modal(&net); run_for(1000);
	step("fire and fletching"); cmd("empty"); cmd("max"); cmd("item 590"); cmd("item 1511 4"); cmd("item 946"); inv(93); tele(3222, 3230);
	net_use_item_on_item(&net, INV, slot(590), 590, slot(1511), 1511); run_for(8000); inv(93); place();
	net_use_item_on_item(&net, INV, slot(946), 946, slot(1511), 1511); run_for(4000); printf("  open: %d\n", net.subCount); net_close_modal(&net); run_for(1000);
	step("cooking on a range"); cmd("empty"); cmd("item 317 3"); tele(3211, 3215); net_use_item_on_loc(&net, INV, slot(317), 317, 114, 3212, 3215); run_for(5000); for (int i = 0; i < net.subCount; i++) printf(" %d", net.subs[i].id); printf("\n"); net_close_modal(&net);
	step("drop and pick up"); cmd("empty"); cmd("item 1351"); tele(3222, 3222); net_item_action(&net, 4, INV, 1351, slot(1351)); run_for(2500); inv(93); ground(); net_ground_action(&net, 2, 1351, net_world_x(&net), net_world_y(&net)); run_for(3000); inv(93);
	step("tree"); tele(3192, 3246); for (int i = 0; i < 3; i++) { net_loc_action(&net, 0, 1276, 3190 + i * 2, 3247); run_for(3000); } inv(93);
	step("arrows"); cmd("empty"); cmd("item 861"); cmd("item 892 500"); net_item_action(&net, 1, INV, 861, slot(861)); run_for(1500); net_item_action(&net, 1, INV, 892, slot(892)); run_for(1500); inv(94); inv(93);
	tele(3257, 3267); { static const int K[] = {81, 397, 1766, 1767, 1768}; hits = 0; for (int r = 0; r < 12; r++) { for (int k = 0; k < 5; k++) if (near_npc(K[k]) >= 0) { net_npc_action(&net, 1, near_npc(K[k])); break; } run_for(3000); } } printf("  hits %s\n", hits > 3 ? "many" : hits ? "few" : "none"); ground(); who();
	step("magic"); cmd("runekit"); { int c = near_npc(81); if (c < 0) c = near_npc(397); hits = 0; if (c >= 0) net_spell_on_npc(&net, 192 << 16 | 1, c); run_for(6000); printf("  hits %d effects %s\n", hits > 0, net.effectsSeen ? "yes" : "no"); }
	step("they come back"); run_for(45000); who();
	step("death"); cmd("empty"); cmd("killme"); run_for(12000); place(); printf("  hp %d\n", net.skillLevel[3]);
	step("house"); cmd("priv house"); run_for(9000); printf("  in pieces %d\n", net.inPieces); { unsigned h = 0; for (int z = 0; z < 4; z++) for (int x = 0; x < 13; x++) for (int y = 0; y < 13; y++) h = h * 31 + (unsigned)net.pieces[z][x][y]; printf("  pieces %08x\n", h); } printf("  changes %s\n", net.locAdds > 50 ? "many" : "few"); who();
	step("caves"); tele(2439, 5170); net_loc_action(&net, 0, 9356, 2437, 5166); for (int i = 0; i < 6; i++) { run_for(5000); who(); if (i == 1) go_on(); }
	step("wilderness"); tele(3100, 3700); cmd("god"); run_for(20000); who(); { int n = 0; for (int i = 0; i < net.npcCount; i++) n++; printf("  %s\n", n ? "some" : "none"); }
	step("all quests"); cmd("allquest"); run_for(3000); step("bank"); cmd("fillbank"); cmd("bank"); run_for(2500); { const NetInv* v = net_inventory(&net, 95); int n = 0; if (v) for (int i = 0; i < v->count; i++) if (v->amounts[i]) n = n * 31 + v->items[i]; printf("  bank %d sum %d\n", v ? v->count : 0, n); } net_close_modal(&net);
	step("comes back as it was"); cmd("item 4151"); tele(2964, 3378); skills(); net_close(&net); Sleep(14000); login(port, name); place(); inv(93); inv(94); skills();
	net_close(&net); return 0;
}
