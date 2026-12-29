// Logs in once and prints what the server remembers. usage: again <port> <name>
#include <stdio.h>
#include <stdlib.h>
#include <winsock2.h>
#include <windows.h>
#include "../../../core/netclient.h"
static NetClient net;
int main(int n, char** v) {
	WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); if (net_login(&net, "127.0.0.1", atoi(v[1]), v[2], "password1")) { printf("FAILED %d %s\n", net.reply, net.error); return 2; }
	for (int i = 0; i < 400; i++) { net_poll(&net, (long)GetTickCount()); if (i == 150 && net.inLobby) net_play(&net); Sleep(20); }
	long long xp = 0; for (int i = 0; i < 24; i++) xp += net.skillXp[i]; printf("at %d,%d npcs %d xp %lld connected %d\n", net_world_x(&net), net_world_y(&net), net.npcCount, xp, net.connected); net_close(&net); return 0;
}
