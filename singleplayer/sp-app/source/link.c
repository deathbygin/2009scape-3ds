// The way between the client and the server inside one program: two buffers for each connection.
#include <3ds.h>
#include <errno.h>
#include <string.h>
#include "vm.h"
#define ROOM (128 * 1024)
typedef struct { u8 data[ROOM]; volatile u32 in, out; } Pipe; // one side only writes in, the other only out
typedef struct { Pipe up, down; volatile int state; } Conn;    // 0 free, 1 asked, 2 open, 3 closed by the client, 4 by the server
static Conn conns[2]; static LightEvent toServer, toClient; static bool ready;
void link_start(void) { LightEvent_Init(&toServer, RESET_ONESHOT); LightEvent_Init(&toClient, RESET_ONESHOT); ready = true; }
static int put(Pipe* p, const u8* d, int n) { u32 in = p->in, room = ROOM - (in - p->out); if ((u32)n > room) n = (int)room; for (int i = 0; i < n; i++) p->data[(in + i) % ROOM] = d[i]; __dmb(); p->in = in + n; return n; }
static int get(Pipe* p, u8* d, int n) { u32 out = p->out, have = p->in - out; __dmb(); if ((u32)n > have) n = (int)have; for (int i = 0; i < n; i++) d[i] = p->data[(out + i) % ROOM]; __dmb(); p->out = out + n; return n; }
// the client's side
int sp_socket(void) { for (int i = 0; i < 2; i++) if (conns[i].state == 0) { conns[i].up.in = conns[i].up.out = conns[i].down.in = conns[i].down.out = 0; return i + 1; } return -1; }
int sp_connect(int s) { conns[s - 1].state = 1; LightEvent_Signal(&toServer); return 0; }
int sp_send(int s, const void* d, int n) { Conn* c = &conns[s - 1]; if (c->state == 4) return 0; int k = put(&c->up, d, n); LightEvent_Signal(&toServer); if (!k) { errno = EWOULDBLOCK; svcSleepThread(1000000); return -1; } return k; }
int sp_recv(int s, void* d, int n) { Conn* c = &conns[s - 1]; int k = get(&c->down, d, n); if (k) return k; if (c->state == 4) return 0; errno = EWOULDBLOCK; return -1; }
int sp_wait(int s, int ms) { Conn* c = &conns[s - 1]; u64 end = osGetTime() + ms; while (c->down.in == c->down.out && c->state != 4) { s64 left = (s64)(end - osGetTime()); if (left <= 0) return 0; LightEvent_WaitTimeout(&toClient, left * 1000000); } return 1; }
int sp_close(int s) { Conn* c = &conns[s - 1]; c->state = c->state == 4 ? 0 : 3; LightEvent_Signal(&toServer); return 0; }
// the server's side
static bool told[2];
int link_accept(void) { for (int i = 0; i < 2; i++) if (conns[i].state == 1) { conns[i].state = 2; told[i] = false; return i; } return -1; }
int link_read(int i, u8* d, int n) { Conn* c = &conns[i]; int k = get(&c->up, d, n); return k ? k : c->state == 2 ? 0 : -1; }
void link_write(int i, const u8* d, int n) { Conn* c = &conns[i]; while (n > 0 && c->state == 2) { int k = put(&c->down, d, n); LightEvent_Signal(&toClient); if (!k) svcSleepThread(1000000); d += k; n -= k; } }
void link_close(int i) { Conn* c = &conns[i]; c->state = c->state == 3 ? 0 : 4; LightEvent_Signal(&toClient); }
void link_idle(int ms) { if (ms > 0) LightEvent_WaitTimeout(&toServer, (s64)ms * 1000000); }
