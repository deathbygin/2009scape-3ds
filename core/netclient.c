#include "netclient.h"
#include "huffman.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#define NET_WOULD_BLOCK (WSAGetLastError() == WSAEWOULDBLOCK)
#define NET_IN_PROGRESS (WSAGetLastError() == WSAEWOULDBLOCK)
#define NET_CLOSE closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#define NET_WOULD_BLOCK (errno == EAGAIN || errno == EWOULDBLOCK)
// The 3DS socket service and the emulator do not agree on which of these a pending connect reports.
#define NET_IN_PROGRESS (errno == EINPROGRESS || errno == EAGAIN || errno == EWOULDBLOCK || errno == EALREADY)
#define NET_CLOSE close
#endif

#include "packet_lengths.h"

#define OP_NO_TIMEOUT 93
#define OP_WALK 215
#define OP_CHEAT 44
#define OP_REBUILD_NORMAL 162
#define OP_REBUILD_REGION 214
#define OP_PLAYER_INFO 225
#define OP_NPC_INFO 32
#define OP_PLAYER_OPTION 44
#define OP_IF_OPEN 155
#define OP_IF_CLOSE 149
#define OP_IF_TEXT 171
#define OP_IF_MODEL 130
#define OP_IF_OBJECT 50
#define OP_IF_ANGLE 132
#define OP_IF_HIDE 21
#define OP_IF_ACCESS 165
#define OP_OFFER 116
#define OP_CONTINUE 132
#define OP_STAT 38
#define OP_OBJ_REVEAL 33
#define OP_OBJ_ADD 135
#define OP_OBJ_COUNT 14
#define OP_OBJ_DEL 240
#define OP_INV_FULL 105
#define OP_INV_PARTIAL 22
#define OP_INV_CLEAR 144
#define OP_LOGOUT 86
#define OP_REBOOT 85
#define OP_MESSAGE 70
#define OP_ZONE_FOLLOWS 26
#define OP_PROJECTILE 16
#define OP_PROJECTILE_HALF 121 // from and to half tiles
#define OP_PROJECTILE_HAND 104 // the same, from someone's hand
#define OP_TILE_EFFECT 17
#define OP_ENTITY_EFFECT 56
#define OP_ZONE_ENCLOSED 230
#define OP_ZONE_RESET 112
#define OP_LOC_ADD 179
#define OP_LOC_DELETE 195
#define OP_ROOT_INTERFACE 145
#define OP_BUTTON 155
#define OP_BUTTON_SECOND 196
#define OP_CLOSE_MODAL 184
#define OP_IF_NPC_HEAD 73
#define OP_IF_PLAYER_HEAD 66
#define OP_IF_ANIM 36
#define OP_IF_PLACE 119
#define OP_LAST_LOGIN 164
#define OP_RUN_SCRIPT 115
#define OP_ANSWER_NUMBER 23
#define OP_ANSWER_NAME 244
#define OP_ANSWER_TEXT 65
#define OP_ANSWER_ITEM 111
#define OP_PUBLIC_CHAT 237
#define OP_PRIVATE_CHAT 201
#define OP_CLAN_JOIN 104
#define OP_CLAN_KICK 162
#define OP_FRIEND_RANK 188
#define OP_QUICK_CHAT 167
#define OP_PRIVATE_IN 0
#define OP_PRIVATE_ECHO 71
#define OP_CLAN_MESSAGE 54
#define OP_CLAN_FULL 55
#define OP_CLAN_UPDATE 196
#define MAX_CHAT_BYTES 256
#define OP_FRIEND_UPDATE 62
#define OP_IGNORE_LIST 126
#define OP_FRIENDS_LOADED 197
#define OP_FRIEND_ADD 120
#define OP_FRIEND_DEL 57
#define OP_IGNORE_ADD 34
#define OP_IGNORE_DEL 213
#define OP_IF_BUTTON 10
#define OP_VARP_SMALL 60
#define OP_VARP_LARGE 226
#define OP_VARBIT_SMALL 37
#define OP_VARBIT_LARGE 84
#define OP_VARP_RESET 89
#define OP_RUN_ENERGY 234
#define OP_LOC_ANIM 20
#define OP_HINT 217
#define OP_VARC_SMALL 65
#define OP_VARC_LARGE 69
#define OP_CLEAR_FLAG 153
#define OP_FILTERS 232 // the same three bytes as the client's own
#define OP_SET_FILTERS 157
#define OP_REPORT 99
#define OP_IDLE 245
#define OP_SONG 4
#define OP_JINGLE 208
#define OP_SOUND 172
#define OP_AREA_SOUND 97
#define OP_SONG_ENDED 137
#define OP_MINIMAP_STATE 192
#define OP_CAMERA_MOVE 154
#define OP_CAMERA_LOOK 125
#define OP_CAMERA_ANGLE 187
#define OP_CAMERA_SHAKE 27
#define OP_CAMERA_RESET 24
#define HINT_ARROWS 6 // how many kinds the cache has
#define LOBBY_ROOT 549

// ---- RSA with the public key from the client source ----

#define LIMBS 33

static const uint8_t MODULUS[128] = {
	0x8a,0x1b,0x7d,0x89,0xcd,0x0f,0x51,0x06,0x07,0x67,0xc6,0x63,0x14,0x62,0x8e,0xb3,
	0x58,0x31,0x2b,0x8e,0x1c,0xa4,0xc5,0x5e,0x0c,0xff,0x3f,0xa6,0x3d,0x6d,0x3c,0xdd,
	0x02,0xca,0x15,0xb3,0x03,0x13,0xf3,0x80,0xfb,0x5d,0xb5,0x08,0x59,0xd2,0x85,0xe7,
	0xe9,0x16,0x6e,0xb7,0x29,0x2a,0x08,0xb1,0x90,0x87,0x09,0x40,0x0c,0x2a,0xa4,0x49,
	0x37,0xe2,0x1b,0x23,0x1e,0xb1,0x98,0xe9,0xf7,0x05,0xf5,0xaf,0x28,0x91,0xe1,0xcd,
	0x16,0xe1,0xd5,0xfb,0x87,0xde,0xf3,0x29,0xcf,0xb2,0x09,0x3d,0x14,0xec,0xcf,0x33,
	0x9b,0x35,0xe3,0x7a,0x49,0x7d,0x8e,0x7a,0x5e,0xa0,0x09,0x9b,0x99,0xdc,0x63,0x69,
	0x07,0x84,0xa4,0x5d,0xad,0xc5,0xac,0xea,0xd2,0xc4,0xd4,0x8c,0x03,0x82,0x81,0x53};

static void big_from_bytes(uint32_t* out, const uint8_t* bytes, int size) {
	memset(out, 0, sizeof(uint32_t) * LIMBS);
	for (int i = 0; i < size; i++) {
		int position = size - 1 - i;
		out[position / 4] |= (uint32_t)bytes[i] << (position % 4 * 8);
	}
}

static int big_compare(const uint32_t* a, const uint32_t* b) {
	for (int i = LIMBS - 1; i >= 0; i--) {
		if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
	}
	return 0;
}

static void big_subtract(uint32_t* a, const uint32_t* b) {
	uint64_t borrow = 0;
	for (int i = 0; i < LIMBS; i++) {
		uint64_t d = (uint64_t)a[i] - b[i] - borrow;
		a[i] = (uint32_t)d;
		borrow = d >> 63;
	}
}

static void big_add(uint32_t* a, const uint32_t* b) {
	uint64_t carry = 0;
	for (int i = 0; i < LIMBS; i++) {
		uint64_t s = (uint64_t)a[i] + b[i] + carry;
		a[i] = (uint32_t)s;
		carry = s >> 32;
	}
}

static void big_double(uint32_t* a) {
	uint32_t carry = 0;
	for (int i = 0; i < LIMBS; i++) {
		uint32_t next = a[i] >> 31;
		a[i] = a[i] << 1 | carry;
		carry = next;
	}
}

// out = a * b mod n, by adding and doubling. Only a few multiplies happen per login.
static void big_mulmod(uint32_t* out, const uint32_t* a, const uint32_t* b, const uint32_t* n) {
	uint32_t r[LIMBS];
	memset(r, 0, sizeof(r));
	for (int bit = 1023; bit >= 0; bit--) {
		big_double(r);
		if (big_compare(r, n) >= 0) big_subtract(r, n);
		if (a[bit / 32] >> (bit % 32) & 1) {
			big_add(r, b);
			if (big_compare(r, n) >= 0) big_subtract(r, n);
		}
	}
	memcpy(out, r, sizeof(r));
}

int net_rsa_encrypt(const uint8_t* data, int size, uint8_t* out) {
	uint32_t n[LIMBS], m[LIMBS], r[LIMBS];
	big_from_bytes(n, MODULUS, 128);
	big_from_bytes(m, data, size);
	memcpy(r, m, sizeof(r));
	for (int i = 0; i < 16; i++) big_mulmod(r, r, r, n); // exponent 65537 = 2^16 + 1
	big_mulmod(r, r, m, n);
	uint8_t bytes[128];
	for (int i = 0; i < 128; i++) bytes[127 - i] = (uint8_t)(r[i / 4] >> (i % 4 * 8));
	int first = 0;
	while (first < 127 && bytes[first] == 0) first++;
	int length = 0;
	if (bytes[first] & 0x80) out[length++] = 0; // a signed big-endian integer, as Java writes it
	memcpy(out + length, bytes + first, (size_t)(128 - first));
	return length + 128 - first;
}

// ---- packet writing ----

typedef struct {
	uint8_t* data;
	int size;
} Out;

static void p1(Out* o, int v) { o->data[o->size++] = (uint8_t)v; }
static void p2(Out* o, int v) { p1(o, v >> 8); p1(o, v); }
static void p4(Out* o, uint32_t v) { p2(o, (int)(v >> 16)); p2(o, (int)(v & 0xFFFF)); }
static void p8(Out* o, uint64_t v) { p4(o, (uint32_t)(v >> 32)); p4(o, (uint32_t)v); }
static void pstr(Out* o, const char* s) {
	while (*s) p1(o, *s++);
	p1(o, 0);
}

static uint64_t encode37(const char* name) {
	uint64_t hash = 0;
	for (int i = 0; name[i] && i < 12; i++) {
		char c = name[i];
		hash *= 37;
		if (c >= 'A' && c <= 'Z') hash += (uint64_t)(c + 1 - 'A');
		else if (c >= 'a' && c <= 'z') hash += (uint64_t)(c + 1 - 'a');
		else if (c >= '0' && c <= '9') hash += (uint64_t)(c + 27 - '0');
	}
	while (hash % 37 == 0 && hash != 0) hash /= 37;
	return hash;
}

// ---- socket helpers ----

static int send_all(NetClient* c, const uint8_t* data, int size) {
	int sent = 0;
	while (sent < size) {
		int n = (int)send(c->sock, (const char*)data + sent, (size_t)(size - sent), 0);
		if (n <= 0) {
			if (n < 0 && NET_WOULD_BLOCK) continue;
			c->connected = 0;
			return -1;
		}
		sent += n;
	}
	return 0;
}

// Waits up to timeoutMs for exactly size bytes.
static int recv_exact(NetClient* c, uint8_t* out, int size, int timeoutMs) {
	int got = 0;
	while (got < size) {
		fd_set set;
		FD_ZERO(&set);
		FD_SET(c->sock, &set);
		struct timeval tv = {timeoutMs / 1000, timeoutMs % 1000 * 1000};
		if (select(c->sock + 1, &set, NULL, NULL, &tv) <= 0) return -1;
		int n = (int)recv(c->sock, (char*)out + got, (size_t)(size - got), 0);
		if (n <= 0) return -1;
		got += n;
	}
	return 0;
}

static void set_blocking(int sock, int blocking) {
#ifdef _WIN32
	u_long on = blocking ? 0 : 1;
	ioctlsocket(sock, FIONBIO, &on);
#else
	int flags = fcntl(sock, F_GETFL, 0);
	fcntl(sock, F_SETFL, blocking ? flags & ~O_NONBLOCK : flags | O_NONBLOCK);
#endif
}

static void set_nonblocking(int sock) {
	set_blocking(sock, 0);
}

// The hook returns NET_CONNECT_LEFT if it still has the socket in use and closes it itself later on.
int (*net_connect_hook)(int sock, const void* address, int addressSize, int timeoutMs) = NULL;

// Connects, giving up after timeoutMs so an absent server cannot hang the app. Returns 0 on success.
static int connect_timed(int sock, const struct sockaddr_in* address, int timeoutMs) {
	if (net_connect_hook) return net_connect_hook(sock, address, (int)sizeof(*address), timeoutMs);
	set_blocking(sock, 0);
	if (connect(sock, (const struct sockaddr*)address, sizeof(*address)) != 0) {
		if (!NET_IN_PROGRESS) return -1;
		fd_set writable, failed;
		FD_ZERO(&writable);
		FD_ZERO(&failed);
		FD_SET(sock, &writable);
		FD_SET(sock, &failed);
		struct timeval tv = {timeoutMs / 1000, timeoutMs % 1000 * 1000};
		if (select(sock + 1, NULL, &writable, &failed, &tv) <= 0 || FD_ISSET(sock, &failed)) return -1;
		int problem = 0;
		socklen_t size = sizeof(problem);
		if (getsockopt(sock, SOL_SOCKET, SO_ERROR, (char*)&problem, &size) == 0 && problem != 0) return -1;
	}
	set_blocking(sock, 1);
	return 0;
}

// ---- packet reading ----

typedef struct {
	const uint8_t* data;
	int size, pos, bitPos;
} In;

static int g1(In* b) { return b->pos < b->size ? b->data[b->pos++] : 0; }
static int g2(In* b) { int a = g1(b); return a << 8 | g1(b); }
static int g2add(In* b) { int a = g1(b); return a << 8 | ((g1(b) - 128) & 0xFF); }
static int g2le_add(In* b) { int a = (g1(b) - 128) & 0xFF; return g1(b) << 8 | a; }
static int g2le(In* b) { int a = g1(b); return g1(b) << 8 | a; }
static int ig2add(In* b) { int a = (g1(b) - 128) & 0xFF; return g1(b) << 8 | a; }
static int32_t ig4(In* b) { int a = g1(b), v = g1(b), d = g1(b), e = g1(b); return (int32_t)((uint32_t)e << 24 | (uint32_t)d << 16 | (uint32_t)v << 8 | (uint32_t)a); }
static int g1add(In* b) { return (g1(b) - 128) & 0xFF; }
static int g1neg(In* b) { return (-g1(b)) & 0xFF; }
static int g1sub(In* b) { return (128 - g1(b)) & 0xFF; }

// Middle-endian, as the rebuild packet sends region keys.
static int32_t mg4(In* b) {
	int a = g1(b), v = g1(b), c = g1(b), d = g1(b);
	return (int32_t)((uint32_t)v << 24 | (uint32_t)a << 16 | (uint32_t)d << 8 | (uint32_t)c);
}

static int32_t img4(In* b) {
	int a = g1(b), v = g1(b), c = g1(b), d = g1(b);
	return (int32_t)((uint32_t)c << 24 | (uint32_t)d << 16 | (uint32_t)a << 8 | (uint32_t)v);
}

static int gbits(In* b, int count) {
	int value = 0;
	for (int i = 0; i < count; i++, b->bitPos++) {
		int byte = b->bitPos >> 3;
		int bit = byte < b->size ? b->data[byte] >> (7 - (b->bitPos & 7)) & 1 : 0;
		value = value << 1 | bit;
	}
	return value;
}

static NetPicture* picture_slot(NetClient* c, int id) {
	for (int i = 0; i < c->pictureCount; i++) if (c->pictures[i].id == id) return &c->pictures[i];
	int at = c->pictureCount < NET_MAX_PICTURES ? c->pictureCount++ : c->pictureNext;
	c->pictureNext = (at + 1) % NET_MAX_PICTURES;
	memset(&c->pictures[at], 0, sizeof(c->pictures[at]));
	c->pictures[at].id = id;
	return &c->pictures[at];
}

static void enter_area(NetClient* c, int zoneX, int zoneY, int localX, int localY, int plane);

// The server sometimes names the area we are already in. The client ignores that, and so must this: building it again
// would lose every change to its objects, which are not sent a second time.
static int in_area(const NetClient* c, int zoneX, int zoneY, int plane) {
	return c->rebuilds > 0 && c->zoneX == zoneX && c->zoneY == zoneY && c->plane == plane;
}

static void handle_rebuild(NetClient* c, const uint8_t* data, int length) {
	In b = {data, length, 0, 0};
	int localX = g2add(&b);
	int count = (length - b.pos) / 16;
	if (count > NET_MAX_REGIONS) count = NET_MAX_REGIONS;
	int32_t keys[NET_MAX_REGIONS][4];
	for (int i = 0; i < count; i++)
		for (int k = 0; k < 4; k++) keys[i][k] = mg4(&b);
	int plane = g1sub(&b), zoneX = g2(&b), zoneY = g2add(&b), localY = g2add(&b);
	if (!c->inPieces && in_area(c, zoneX, zoneY, plane)) return;
	memcpy(c->keys, keys, sizeof(keys[0]) * (size_t)count);
	c->inPieces = 0;
	enter_area(c, zoneX, zoneY, localX, localY, plane);
	c->regionCount = 0;
	for (int rx = (c->zoneX - 6) / 8; rx <= (c->zoneX + 6) / 8; rx++)
		for (int ry = (c->zoneY - 6) / 8; ry <= (c->zoneY + 6) / 8; ry++)
			if (c->regionCount < NET_MAX_REGIONS) c->regions[c->regionCount++] = rx << 8 | ry;
}

// Houses, some minigames and cutscenes are copies made for one player. The server lists which zone of the real map
// goes in each place, and how it is turned. The keys belong to the source regions, in the order they first appear.
static void handle_rebuild_pieces(NetClient* c, const uint8_t* data, int length) {
	In b = {data, length, 0, 0};
	int localX = ig2add(&b), zoneX = ig2add(&b), plane = g1sub(&b), localY = ig2add(&b);
	b.bitPos = b.pos * 8;
	int changed = !c->inPieces;
	c->regionCount = 0;
	for (int level = 0; level < 4; level++)
		for (int x = 0; x < 13; x++)
			for (int y = 0; y < 13; y++) {
				int piece = gbits(&b, 1) ? gbits(&b, 26) : -1;
				if (c->pieces[level][x][y] != piece) changed = 1;
				c->pieces[level][x][y] = piece;
				if (piece < 0) continue;
				int region = (piece >> 17 & 0x7F) << 8 | (piece >> 6 & 0xFF), known = 0;
				for (int i = 0; i < c->regionCount && !known; i++) known = c->regions[i] == region;
				if (!known && c->regionCount < NET_MAX_REGIONS) c->regions[c->regionCount++] = region;
			}
	b.pos = (b.bitPos + 7) >> 3;
	// The zone follows the keys, so whatever stands before the last two bytes is keys.
	int count = (length - b.pos) / 16;
	memset(c->keys, 0, sizeof(c->keys));
	for (int i = 0; i < count; i++)
		for (int k = 0; k < 4; k++) {
			int32_t key = mg4(&b);
			if (i < NET_MAX_REGIONS) c->keys[i][k] = key;
		}
	c->inPieces = 1;
	int zoneY = g2(&b);
	if (!changed && in_area(c, zoneX, zoneY, plane)) return;
	enter_area(c, zoneX, zoneY, localX, localY, plane);
}

static void shift_entity(NetNpc* n, int x, int y) {
	n->x -= x;
	n->y -= y;
	for (int i = 0; i < NET_PATH; i++) {
		n->pathX[i] -= x;
		n->pathY[i] -= y;
	}
	n->fineX -= x * 128;
	n->fineY -= y * 128;
	n->lastX -= x * 128;
	n->lastY -= y * 128;
	n->viewX -= (float)x;
	n->viewY -= (float)y;
}

// PathingEntity.move, for one tile, which may be the one they are on.
static void path_to(NetNpc* n, int x, int y, int speed) {
	if (n->pathCount < NET_PATH - 1) n->pathCount++;
	n->pathX[0] = n->x;
	n->pathY[0] = n->y;
	for (int i = n->pathCount; i > 0; i--) {
		n->pathX[i] = n->pathX[i - 1];
		n->pathY[i] = n->pathY[i - 1];
		n->pathSpeed[i] = n->pathSpeed[i - 1];
	}
	n->x = n->pathX[0] = x;
	n->y = n->pathY[0] = y;
	n->pathSpeed[0] = (uint8_t)speed;
	n->pathNew = 1;
}

// PathingEntity.teleport. A short way is walked unless the server says otherwise.
static void put_entity(NetNpc* n, int x, int y, int atOnce) {
	int dx = x - n->x, dy = y - n->y;
	if (!atOnce && dx >= -8 && dx <= 8 && dy >= -8 && dy <= 8) {
		path_to(n, x, y, 1);
		return;
	}
	n->x = n->pathX[0] = x;
	n->y = n->pathY[0] = y;
	n->pathCount = 0;
	n->pathNew = n->jumped = 1;
}

// Moves everything known about to the new scene's coordinates and asks for the scene to be built.
static void enter_area(NetClient* c, int zoneX, int zoneY, int localX, int localY, int plane) {
	int oldZoneX = c->zoneX, oldZoneY = c->zoneY;
	c->zoneX = zoneX;
	c->zoneY = zoneY;
	c->localX = localX;
	c->localY = localY;
	c->plane = plane;
	// NPCs stay known across a rebuild, so their positions follow the new scene origin.
	int shiftX = (c->zoneX - oldZoneX) * 8, shiftY = (c->zoneY - oldZoneY) * 8;
	for (int i = 0; i < c->npcCount; i++) shift_entity(&c->npcs[i], shiftX, shiftY);
	for (int i = 0; i < c->playerCount; i++) shift_entity(&c->players[i], shiftX, shiftY);
	shift_entity(&c->self, shiftX, shiftY);
	if (c->self.x != localX || c->self.y != localY) put_entity(&c->self, localX, localY, 0);
	// The server sends the items of the new scene again.
	c->groundCount = 0;
	c->groundVersion++;
	c->rebuildPending = 1;
	c->rebuilds++;
	c->changeCount = 0; // anything older belonged to the previous scene
}

static void add_hit(NetNpc* n, int damage, int type) {
	if (n->newHitCount >= 4) return;
	n->newHitDamage[n->newHitCount] = (uint16_t)damage;
	n->newHitType[n->newHitCount++] = (uint8_t)type;
}

static int read_smart(In* b) {
	int first = g1(b);
	return first < 128 ? first : (first << 8 | g1(b)) - 0x8000;
}

static int g4(In* b) {
	int a = g2(b);
	return (int)((uint32_t)a << 16 | (uint32_t)g2(b));
}

static NetInv* inventory_for(NetClient* c, int id) {
	static long used = 0;
	NetInv* inv = NULL;
	for (int i = 0; i < c->invCount && !inv; i++) if (c->invs[i].id == id) inv = &c->invs[i];
	if (!inv && c->invCount < NET_MAX_INVS) inv = &c->invs[c->invCount++];
	for (int i = 0; i < c->invCount && (!inv || (inv->id != id && inv->used)); i++) {
		if (c->invs[i].id >= NET_KEPT_INVS && (!inv || c->invs[i].used < inv->used)) inv = &c->invs[i];
	}
	if (!inv) return NULL;
	if (inv->id != id) inv->count = 0;
	inv->id = id;
	inv->used = ++used;
	return inv;
}

static void set_inventory_slot(NetInv* inv, int slot, int item, int amount) {
	if (slot < 0 || slot >= NET_INV_SIZE) return;
	if (slot >= inv->room) {
		int room = slot < 28 ? 28 : slot < 100 ? 100 : NET_INV_SIZE;
		int32_t* items = realloc(inv->items, sizeof(int32_t) * (size_t)room);
		if (!items) return;
		inv->items = items;
		int32_t* amounts = realloc(inv->amounts, sizeof(int32_t) * (size_t)room);
		if (!amounts) return;
		inv->amounts = amounts;
		inv->room = room;
	}
	while (inv->count <= slot) {
		inv->items[inv->count] = -1;
		inv->amounts[inv->count++] = 0;
	}
	inv->items[slot] = item;
	inv->amounts[slot] = item < 0 ? 0 : amount;
}

static void start_entity(NetNpc* n, int index) {
	memset(n, 0, sizeof(*n));
	n->index = index;
	n->pendingSeq = n->pendingEffect = NET_NO_SEQ;
	n->faceEntity = n->seqId = n->moveSeq = n->effectId = -1;
}

static void move_npc(NetNpc* n, int direction, int speed) {
	static const int DX[8] = {-1, 0, 1, -1, 1, -1, 0, 1}, DY[8] = {1, 1, 1, 0, 0, -1, -1, -1};
	path_to(n, n->x + DX[direction], n->y + DY[direction], speed);
}

static void set_effect(NetClient* c, NetNpc* n, int id, int delay, int height) {
	n->pendingEffect = id == 65535 ? -1 : id;
	n->pendingEffectDelay = delay;
	n->pendingEffectHeight = height;
	c->effectsSeen++;
}

// Protocol.npcCombat.
static void read_npc_extended(NetClient* c, NetNpc* n, In* b) {
	int flags = g1(b);
	if (flags & 0x8) flags += g1(b) << 8;
	if (flags & 0x40) {
		int damage = g1(b), type = g1neg(b);
		add_hit(n, damage, type);
		n->bar = (uint8_t)g1sub(b);
		n->barNew = 1;
	}
	if (flags & 0x2) {
		int damage = g1neg(b), type = g1sub(b);
		add_hit(n, damage, type);
	}
	if (flags & 0x10) {
		int seq = g2(b);
		n->pendingDelay = g1(b);
		n->pendingSeq = seq == 65535 ? -1 : seq;
		c->npcSeqUpdates++;
	}
	if (flags & 0x4) {
		n->faceEntity = g2add(b);
		if (n->faceEntity == 65535) n->faceEntity = -1;
		c->npcFaceUpdates++;
	}
	if (flags & 0x80) {
		int id = g2add(b), packed = ig4(b);
		set_effect(c, n, id, packed & 0xFFFF, packed >> 16);
	}
	if (flags & 0x1) n->type = g2le(b);
	if (flags & 0x20) {
		int length = 0, letter;
		while (b->pos < b->size && (letter = g1(b)) != 0) {
			if (length < (int)sizeof(n->overhead) - 1) n->overhead[length++] = (char)letter;
		}
		n->overhead[length] = 0;
		n->overheadNew = 1;
	}
	if (flags & 0x100) {
		int count = g1neg(b);
		b->pos += count * 5;
	}
	if (flags & 0x200) {
		n->faceX = g2add(b);
		n->faceY = g2(b);
		c->npcTurned = n->index;
		c->npcTurnX = n->faceX;
		c->npcTurnY = n->faceY;
		c->npcFaceUpdates++;
	}
}

static void handle_npc_info(NetClient* c, const uint8_t* data, int length) {
	static const int ANGLES[8] = {768, 1024, 1280, 512, 1536, 256, 0, 1792};
	In b = {data, length, 0, 0};
	c->npcUpdates++;
	int count = gbits(&b, 8);
	if (count > c->npcCount) {
		c->npcErrors++;
		return;
	}
	int kept = 0, extendedCount = 0;
	static uint8_t extended[NET_MAX_NPCS];
	for (int i = 0; i < count; i++) {
		NetNpc n = c->npcs[i];
		if (gbits(&b, 1)) {
			int type = gbits(&b, 2);
			if (type == 3) continue;
			int hasExtended = type == 0;
			if (type == 1) {
				move_npc(&n, gbits(&b, 3), 1);
				hasExtended = gbits(&b, 1);
			} else if (type == 2) {
				if (gbits(&b, 1)) {
					move_npc(&n, gbits(&b, 3), 2);
					move_npc(&n, gbits(&b, 3), 2);
				} else {
					move_npc(&n, gbits(&b, 3), 0);
				}
				hasExtended = gbits(&b, 1);
			}
			if (hasExtended) extended[extendedCount++] = (uint8_t)kept;
		}
		c->npcs[kept++] = n;
	}
	c->npcCount = kept;
	while (length * 8 - b.bitPos >= 27) {
		int index = gbits(&b, 15);
		if (index == 32767) break;
		gbits(&b, 1);
		int angle = ANGLES[gbits(&b, 3)];
		int hasExtended = gbits(&b, 1);
		int dy = gbits(&b, 5);
		int type = gbits(&b, 14);
		int dx = gbits(&b, 5);
		if (dy > 15) dy -= 32;
		if (dx > 15) dx -= 32;
		if (c->npcCount == NET_MAX_NPCS) continue;
		NetNpc* n = &c->npcs[c->npcCount++];
		start_entity(n, index);
		n->type = type;
		n->x = c->localX + dx;
		n->y = c->localY + dy;
		n->angle = angle;
		if (hasExtended) extended[extendedCount++] = (uint8_t)(c->npcCount - 1);
	}
	b.pos = (b.bitPos + 7) >> 3;
	for (int i = 0; i < extendedCount; i++) read_npc_extended(c, &c->npcs[extended[i]], &b);
	if (b.pos != length) c->npcErrors++;
}

static void decode37(uint64_t value, char* out) {
	static const char TABLE[] = "_abcdefghijklmnopqrstuvwxyz0123456789";
	char reversed[13];
	int n = 0;
	while (value && n < 12) {
		reversed[n++] = TABLE[value % 37];
		value /= 37;
	}
	for (int i = 0; i < n; i++) {
		char ch = reversed[n - 1 - i];
		if (ch == '_') ch = ' ';
		else if (ch >= 'a' && ch <= 'z' && (i == 0 || out[i - 1] == ' ')) ch = (char)(ch - 32);
		out[i] = ch;
	}
	out[n] = 0;
}

// Player.decodeAppearance
static void read_look(NetLook* l, const uint8_t* data, int length) {
	In b = {data, length, 0, 0};
	int flags = g1(&b), showSkill = flags & 4;
	memset(l, 0, sizeof(*l));
	l->female = (uint8_t)(flags & 1);
	l->size = (uint8_t)((flags >> 3 & 7) + 1);
	l->npcId = -1;
	l->skullIcon = (int8_t)g1(&b);
	l->prayerIcon = (int8_t)g1(&b);
	for (int i = 0; i < 12; i++) {
		int high = g1(&b);
		if (high == 0) continue;
		int value = high << 8 | g1(&b);
		if (i == 0 && value == 65535) {
			l->npcId = g2(&b);
			l->team = g1(&b);
			break;
		}
		l->slots[i] = (uint16_t)value;
	}
	for (int i = 0; i < 5; i++) l->colours[i] = (uint8_t)g1(&b);
	l->basId = g2(&b);
	uint64_t name = 0;
	for (int i = 0; i < 8; i++) name = name << 8 | (uint64_t)g1(&b);
	decode37(name, l->name);
	l->combat = (uint8_t)g1(&b);
	l->combatFull = l->combat;
	l->combatRange = -1;
	if (showSkill) l->skill = g2(&b);
	else {
		l->combatFull = (uint8_t)g1(&b);
		int range = g1(&b);
		if (range != 255) l->combatRange = (int16_t)range;
	}
	l->valid = 1;
}

static int gsmart_size(In* b) {
	return b->pos < b->size && b->data[b->pos] >= 128 ? 2 : 1;
}

static int gsmart(In* b) {
	return gsmart_size(b) == 2 ? g2(b) - 32768 : g1(b);
}

// Protocol.readExtendedPlayerInfo. Chat, damage and graphics are skipped for now.
static void add_chat_from(NetClient* c, int kind, int rights, const char* who, const char* text) {
	NetChat* line = &c->chat[c->chatVersion % NET_CHAT_LINES];
	line->kind = (uint8_t)kind;
	line->rights = (uint8_t)rights;
	snprintf(line->who, sizeof(line->who), "%s", who);
	snprintf(line->text, sizeof(line->text), "%s", text);
	c->chatVersion++;
}

static void add_chat(NetClient* c, int kind, const char* who, const char* text) {
	add_chat_from(c, kind, 0, who, text);
}

static uint64_t g8(In* b) {
	uint64_t high = (uint32_t)g4(b);
	return high << 32 | (uint32_t)g4(b);
}

static int ignored(const NetClient* c, uint64_t key) {
	for (int i = 0; i < c->ignoreCount; i++) if (c->ignores[i] == key) return 1;
	return 0;
}

// A message: its length, then the packed text.
static void read_packed(In* b, char* out, int size) {
	int length = g1(b);
	if (length >= 128) length = (length - 128) << 8 | g1(b);
	if (length > size - 1) length = size - 1;
	int used = b->pos <= b->size ? huffman_decode(b->data + b->pos, (int)(b->size - b->pos), (uint8_t*)out, length) : -1;
	out[used < 0 ? 0 : length] = 0;
	if (used > 0) b->pos += (size_t)used;
}

static void read_string(In* b, char* out, int size) {
	int n = 0;
	while (b->pos < b->size && b->data[b->pos] != 0) {
		if (n < size - 1) out[n++] = (char)b->data[b->pos];
		b->pos++;
	}
	b->pos++;
	out[n] = 0;
}

// A chat update on a player: stored backwards, unlike other messages.
static void read_public_chat(NetClient* c, NetNpc* n, int id, In* b) {
	int effects = g1(b) | g1(b) << 8, rights = g1(b), length = g1(b);
	uint8_t reversed[256];
	for (int i = 0; i < length && b->pos + (size_t)i < b->size; i++) reversed[length - 1 - i] = b->data[b->pos + (size_t)i];
	b->pos += (size_t)length;
	char who[16], text[NET_CHAT_TEXT];
	if (effects & 0x8000) { // a phrase of the quick chat
		effects &= 0x7FFF;
		if (!c->onPhrase || !c->onPhrase(reversed, length, text, sizeof(text))) return;
	} else {
		In packed = {reversed, (size_t)length, 0, 0};
		read_packed(&packed, text, sizeof(text));
	}
	if (id == NET_SELF_ID) net_name_from_key(c->selfKey, who, sizeof(who));
	else snprintf(who, sizeof(who), "%s", c->looks[id].name);
	if (net_on_tutorial_island(c) || (rights <= 1 && ignored(c, net_name_key(who)))) return;
	add_chat_from(c, NET_CHAT_PUBLIC, rights, who, text);
	snprintf(n->overhead, sizeof(n->overhead), "%s", text);
	n->overheadColour = (uint8_t)(effects >> 8);
	n->overheadEffect = (uint8_t)effects;
	n->overheadNew = 1;
}

// The server moves someone along a line itself, first to where it begins and then to where it ends.
static void read_slide(const NetClient* c, NetNpc* n, In* b) {
	static const int ANGLES[4] = {1024, 1536, 0, 512};
	int left = (c->zoneX - 6) * 8, low = (c->zoneY - 6) * 8;
	n->slideFromX = left + g1neg(b);
	n->slideFromY = low + g1(b);
	n->slideToX = left + g1add(b);
	n->slideToY = low + g1(b);
	n->slideStart = g2le(b);
	n->slideEnd = g2le(b);
	n->slideAngle = ANGLES[g1neg(b) & 3];
	n->slideNew = 1;
}

static void read_player_extended(NetClient* c, NetNpc* n, int id, In* b) {
	int flags = g1(b);
	if (flags & 0x10) flags += g1(b) << 8;
	if (flags & 0x80) read_public_chat(c, n, id, b);
	if (flags & 0x1) {
		int damage = read_smart(b), type = g1add(b);
		add_hit(n, damage, type);
		n->bar = (uint8_t)g1sub(b);
		n->barNew = 1;
	}
	if (flags & 0x8) {
		int seq = g2(b);
		n->pendingDelay = g1(b);
		n->pendingSeq = seq == 65535 ? -1 : seq;
		c->playerSeqUpdates++;
	}
	if (flags & 0x4) {
		int length = g1add(b);
		if (b->pos + length <= b->size) read_look(&c->looks[id], b->data + b->pos, length);
		b->pos += length;
		c->lookUpdates++;
	}
	if (flags & 0x2) {
		n->faceEntity = g2add(b);
		if (n->faceEntity == 65535) n->faceEntity = -1;
	}
	if (flags & 0x400) read_slide(c, n, b);
	if (flags & 0x20) {
		int length = 0, letter;
		while (b->pos < b->size && (letter = g1(b)) != 0) {
			if (length < (int)sizeof(n->overhead) - 1) n->overhead[length++] = (char)letter;
		}
		n->overhead[length] = 0;
		n->overheadColour = n->overheadEffect = 0;
		n->overheadNew = 1;
		// The player's own are also listed, and those of others that are marked for it.
		int marked = n->overhead[0] == '~';
		if (marked) memmove(n->overhead, n->overhead + 1, (size_t)length);
		if (marked || id == NET_SELF_ID) {
			char who[16];
			if (id == NET_SELF_ID) net_name_from_key(c->selfKey, who, sizeof(who));
			else snprintf(who, sizeof(who), "%s", c->looks[id].name);
			add_chat(c, NET_CHAT_PUBLIC, who, n->overhead);
		}
	}
	if (flags & 0x200) {
		int damage = read_smart(b), type = g1sub(b);
		add_hit(n, damage, type);
	}
	if (flags & 0x800) {
		int count = g1neg(b);
		b->pos += count * 5;
	}
	if (flags & 0x100) {
		int id = g2le(b), packed = mg4(b);
		set_effect(c, n, id, packed & 0xFFFF, packed >> 16);
	}
	if (flags & 0x40) {
		n->faceX = g2(b);
		n->faceY = g2le_add(b);
	}
}

// Reads one player's walk or run. Returns whether an extended update follows.
static int read_player_move(NetNpc* n, In* b, int type) {
	if (type == 1) {
		move_npc(n, gbits(b, 3), 1);
		return gbits(b, 1);
	}
	if (gbits(b, 1)) {
		move_npc(n, gbits(b, 3), 2);
		move_npc(n, gbits(b, 3), 2);
	} else {
		move_npc(n, gbits(b, 3), 0);
	}
	return gbits(b, 1);
}

static void handle_player_info(NetClient* c, const uint8_t* data, int length) {
	static const int ANGLES[8] = {768, 1024, 1280, 512, 1536, 256, 0, 1792};
	static int16_t extended[NET_MAX_PLAYERS + 1]; // a position in c->players, or -1 for the local player
	In b = {data, length, 0, 0};
	int extendedCount = 0;
	c->playerUpdates++;
	c->self.x = c->localX;
	c->self.y = c->localY;
	if (gbits(&b, 1)) {
		int type = gbits(&b, 2);
		if (type == 0) {
			extended[extendedCount++] = -1;
		} else if (type == 3) {
			int y = gbits(&b, 7), atOnce = gbits(&b, 1);
			c->plane = gbits(&b, 2);
			if (gbits(&b, 1)) extended[extendedCount++] = -1;
			int x = gbits(&b, 7);
			put_entity(&c->self, x, y, atOnce);
			c->teleports++;
		} else {
			if (read_player_move(&c->self, &b, type)) extended[extendedCount++] = -1;
			c->moves++;
		}
		c->localX = c->self.x;
		c->localY = c->self.y;
	}
	int count = gbits(&b, 8);
	if (count > c->playerCount) {
		c->playerErrors++;
		return;
	}
	int kept = 0;
	for (int i = 0; i < count; i++) {
		NetNpc n = c->players[i];
		if (gbits(&b, 1)) {
			int type = gbits(&b, 2);
			if (type == 3) continue;
			if (type == 0) extended[extendedCount++] = (int16_t)kept;
			else if (read_player_move(&n, &b, type)) extended[extendedCount++] = (int16_t)kept;
		}
		c->players[kept++] = n;
	}
	c->playerCount = kept;
	while (length * 8 - b.bitPos >= 11) {
		int index = gbits(&b, 11);
		if (index == 2047) break;
		int hasExtended = gbits(&b, 1);
		int dx = gbits(&b, 5);
		int angle = ANGLES[gbits(&b, 3)];
		gbits(&b, 1);
		int dy = gbits(&b, 5);
		if (dx > 15) dx -= 32;
		if (dy > 15) dy -= 32;
		if (c->playerCount == NET_MAX_PLAYERS) continue;
		NetNpc* n = &c->players[c->playerCount++];
		start_entity(n, index);
		n->x = c->localX + dx;
		n->y = c->localY + dy;
		n->angle = angle;
		if (hasExtended) extended[extendedCount++] = (int16_t)(c->playerCount - 1);
	}
	b.pos = (b.bitPos + 7) >> 3;
	for (int i = 0; i < extendedCount; i++) {
		if (extended[i] < 0) read_player_extended(c, &c->self, NET_SELF_ID, &b);
		else read_player_extended(c, &c->players[extended[i]], c->players[extended[i]].index, &b);
	}
	if (b.pos != length) c->playerErrors++;
}

static void ground_add(NetClient* c, int x, int y, int id, int amount) {
	if (x < 0 || y < 0 || x >= 104 || y >= 104 || c->groundCount == NET_MAX_GROUND) return;
	c->ground[c->groundCount++] = (NetGround){(uint8_t)x, (uint8_t)y, (uint8_t)c->plane, id, amount};
	c->groundVersion++;
}

// Reads one of the ground item packets. They use the same zone as object changes.
static void read_ground(NetClient* c, int opcode, In* b) {
	if (opcode == OP_OBJ_REVEAL) {
		int id = g2le(b), coords = g1(b), amount = g2add(b);
		ground_add(c, c->chunkX + (coords >> 4 & 7), c->chunkY + (coords & 7), id, amount);
	} else if (opcode == OP_OBJ_ADD) {
		int owner = g2le_add(b), coords = g1neg(b), amount = g2le(b), id = g2le(b);
		if (owner != c->selfId) ground_add(c, c->chunkX + (coords >> 4 & 7), c->chunkY + (coords & 7), id, amount);
	} else if (opcode == OP_OBJ_COUNT) {
		int coords = g1(b), id = g2(b) & 0x7FFF, before = g2(b), after = g2(b);
		int x = c->chunkX + (coords >> 4 & 7), y = c->chunkY + (coords & 7);
		for (int i = 0; i < c->groundCount; i++) {
			NetGround* g = &c->ground[i];
			if (g->x != x || g->y != y || g->plane != c->plane || g->id != id || g->amount != before) continue;
			g->amount = after;
			c->groundVersion++;
			break;
		}
	} else {
		int coords = g1sub(b), id = g2(b) & 0x7FFF;
		int x = c->chunkX + (coords >> 4 & 7), y = c->chunkY + (coords & 7);
		for (int i = 0; i < c->groundCount; i++) {
			NetGround* g = &c->ground[i];
			if (g->x != x || g->y != y || g->plane != c->plane || g->id != id) continue;
			memmove(g, g + 1, sizeof(*g) * (size_t)(c->groundCount - i - 1));
			c->groundCount--;
			c->groundVersion++;
			break;
		}
	}
}

static void add_sound(NetClient* c, const NetSound* s) {
	c->soundsSeen++;
	if (c->soundCount == NET_MAX_SOUNDS) c->soundsLost++;
	else c->sounds[c->soundCount++] = *s;
}

// Heard only within a tile of how far it carries.
static void read_area_sound(NetClient* c, In* b) {
	int coords = g1(b), x = c->chunkX + (coords >> 4 & 7), y = c->chunkY + (coords & 7), id = g2(b), packed = g1(b), delay = g1(b);
	int radius = packed >> 4, range = radius + 1, dx = c->localX - x, dy = c->localY - y;
	if (id == 65535 || x < 0 || y < 0 || x >= 104 || y >= 104 || dx > range || dx < -range || dy > range || dy < -range) return;
	NetSound s = {NET_SOUND_AREA, (uint8_t)(packed & 7), (uint8_t)x, (uint8_t)y, (uint8_t)radius, id, delay};
	add_sound(c, &s);
}

static void read_sound(NetClient* c, int opcode, In* b) {
	NetSound s = {0};
	if (opcode == OP_SOUND) {
		s.id = g2(b);
		s.loops = (uint8_t)g1(b);
		s.delay = g2(b);
	} else {
		s.kind = opcode == OP_SONG ? NET_SOUND_SONG : NET_SOUND_JINGLE;
		if (opcode == OP_JINGLE) b->pos += 3; // how long it lasts
		s.id = opcode == OP_SONG ? ig2add(b) : g2le(b);
	}
	if (s.id == 65535) s.id = -1;
	add_sound(c, &s);
}

static NetEffect* new_effect(NetClient* c) {
	c->effectsSeen++;
	if (c->effectCount == NET_MAX_EFFECTS) {
		c->effectsLost++;
		return NULL;
	}
	NetEffect* e = &c->effects[c->effectCount++];
	memset(e, 0, sizeof(*e));
	e->plane = (uint8_t)c->plane;
	return e;
}

static int is_effect_packet(int opcode) {
	return opcode == OP_TILE_EFFECT || opcode == OP_PROJECTILE || opcode == OP_PROJECTILE_HALF || opcode == OP_PROJECTILE_HAND;
}

// An effect on a tile of the zone, or something flying from it. The middle of a tile is an odd number of half tiles.
static void read_effect(NetClient* c, int opcode, In* b) {
	NetEffect e;
	memset(&e, 0, sizeof(e));
	int originX = (c->zoneX - 6) * 16, originY = (c->zoneY - 6) * 16, coords = g1(b);
	if (opcode == OP_TILE_EFFECT) {
		e.x = originX + (c->chunkX + (coords >> 4 & 7)) * 2 + 1;
		e.y = originY + (c->chunkY + (coords & 7)) * 2 + 1;
		e.id = g2(b);
		e.height = g1(b);
		e.delay = g2(b);
	} else {
		int whole = opcode == OP_PROJECTILE, hand = opcode == OP_PROJECTILE_HAND;
		e.projectile = 1;
		e.x = originX + c->chunkX * 2 + (whole ? (coords >> 4 & 7) * 2 + 1 : coords >> 4 & 15);
		e.y = originY + c->chunkY * 2 + (whole ? (coords & 7) * 2 + 1 : coords & 15);
		int dx = (int8_t)g1(b), dy = (int8_t)g1(b);
		e.toX = e.x + dx * (whole ? 2 : 1);
		e.toY = e.y + dy * (whole ? 2 : 1);
		if (hand) g2(b); // whose hand. This server never sends these, so they leave from the tile
		e.target = (int16_t)g2(b);
		e.id = g2(b);
		e.height = hand ? (int8_t)g1(b) : g1(b) * 4;
		e.toHeight = g1(b) * 4;
		e.delay = g2(b);
		e.end = g2(b);
		e.slope = g1(b);
		if (e.slope == 255) e.slope = -1;
		e.start = g1(b);
	}
	if (e.id == 65535) return;
	e.plane = (uint8_t)c->plane;
	NetEffect* to = new_effect(c);
	if (to) *to = e;
}

// One on a character, or on a tile anywhere in the scene.
static void read_entity_effect(NetClient* c, In* b) {
	int delay = g2(b), height = g2le(b);
	uint32_t target = (uint32_t)img4(b);
	int id = ig2add(b), index = (int)(target & 0xFFFF);
	if (target >> 30) {
		NetEffect* e = id == 65535 ? NULL : new_effect(c);
		if (!e) return;
		e->plane = target >> 28 & 3;
		e->x = (int)(target >> 14 & 0x3FFF) * 2 + 1;
		e->y = (int)(target & 0x3FFF) * 2 + 1;
		e->id = id;
		e->height = height;
		e->delay = delay;
	} else if (target >> 29) {
		for (int i = 0; i < c->npcCount; i++) if (c->npcs[i].index == index) set_effect(c, &c->npcs[i], id, delay, height);
	} else if (target >> 28) {
		if (index == c->selfId) set_effect(c, &c->self, id, delay, height);
		for (int i = 0; i < c->playerCount; i++) if (c->players[i].index == index) set_effect(c, &c->players[i], id, delay, height);
	}
}

static int is_ground_packet(int opcode) {
	return opcode == OP_OBJ_REVEAL || opcode == OP_OBJ_ADD || opcode == OP_OBJ_COUNT || opcode == OP_OBJ_DEL;
}

static void push_change(NetClient* c, int kind, int x, int y, int shape, int rotation, int id) {
	if (c->changeCount == NET_MAX_CHANGES) {
		c->changesLost++;
		return;
	}
	int slot = (c->changeHead + c->changeCount++) % NET_MAX_CHANGES;
	c->changes[slot] = (NetLocChange){(uint8_t)kind, (uint8_t)x, (uint8_t)y, (uint8_t)c->plane, (uint8_t)shape, (uint8_t)rotation, id};
}

int net_next_change(NetClient* c, NetLocChange* out) {
	if (c->changeCount == 0) return 0;
	*out = c->changes[c->changeHead];
	c->changeHead = (c->changeHead + 1) % NET_MAX_CHANGES;
	c->changeCount--;
	return 1;
}

static void read_loc_add(NetClient* c, In* b) {
	int packed = g1add(b), coords = g1(b), id = g2add(b);
	push_change(c, NET_CHANGE_ADD, (coords >> 4 & 7) + c->chunkX, (coords & 7) + c->chunkY, packed >> 2, packed & 3, id);
	c->locAdds++;
}

static void read_loc_delete(NetClient* c, In* b) {
	int packed = g1neg(b), coords = g1(b);
	push_change(c, NET_CHANGE_DELETE, (coords >> 4 & 7) + c->chunkX, (coords & 7) + c->chunkY, packed >> 2, packed & 3, -1);
	c->locDeletes++;
}

// An object plays an animation. Its id here is the animation's, or -1 to stop.
static void read_loc_anim(NetClient* c, In* b) {
	int coords = g1sub(b), packed = g1sub(b), low = g1(b), seq = g1(b) << 8 | low;
	push_change(c, NET_CHANGE_ANIM, (coords >> 4 & 7) + c->chunkX, (coords & 7) + c->chunkY, packed >> 2, packed & 3, seq == 65535 ? -1 : seq);
}

static void note_varp(NetClient* c, int id) {
	c->varpChanges[c->varpVersion % NET_CHANGE_RING] = id;
	c->varpVersion++;
}

// The server tags some messages for the client to act on. A request is answered by pressing it.
static void add_game_message(NetClient* c, const char* text) {
	static const struct {
		const char* tag;
		const char* ending;
	} TAGS[] = {{":tradereq:", " wishes to trade with you."}, {":duelstake:", " wishes to duel with you (stake)."}, {":duelfriend:", " wishes to duel with you (friendly)."}, {":chalreq:", " wishes to duel with you."}, {":clanreq:", " wishes to challenge your clan to a Clan War."}, {":assistreq:", " is requesting your assistance."}, {":clan:", ""}, {":trade:", ""}};
	size_t length = strlen(text);
	for (unsigned i = 0; i < sizeof(TAGS) / sizeof(TAGS[0]); i++) {
		size_t tag = strlen(TAGS[i].tag);
		if (length < tag || strcmp(text + length - tag, TAGS[i].tag) != 0) continue;
		if (i != 6 && net_on_tutorial_island(c)) return;
		char plain[NET_CHAT_TEXT];
		const char* colon = strchr(text, ':');
		int name = (int)(colon - text);
		snprintf(plain, sizeof(plain), "%.*s%s", name, text, TAGS[i].ending);
		if (TAGS[i].ending[0]) {
			char who[16];
			snprintf(who, sizeof(who), "%.*s", name, text);
			if (ignored(c, net_name_key(who))) return;
		}
		if (i <= 4) {
			char who[16];
			snprintf(who, sizeof(who), "%.*s", name, text);
			add_chat(c, i == 0 ? NET_CHAT_TRADE : i == 4 ? NET_CHAT_CLAN_WAR : NET_CHAT_DUEL, who, TAGS[i].ending + 1);
		} else {
			add_chat(c, NET_CHAT_GAME, "", plain);
		}
		snprintf(c->lastMessage, sizeof(c->lastMessage), "%s", plain); // shown by the map, where the tag would mean nothing
		return;
	}
	add_chat(c, NET_CHAT_GAME, "", text);
}

static void read_clan_member(In* b, NetFriend* m) {
	m->key = g8(b);
	m->world = g2(b);
	m->rank = (int8_t)g1(b);
	read_string(b, m->worldName, sizeof(m->worldName));
}

static void read_hint(NetClient* c, In* b) {
	NetHint h;
	memset(&h, 0, sizeof(h));
	int flags = g1(b);
	h.type = flags & 63;
	h.arrow = g1(b);
	if (h.arrow >= HINT_ARROWS) return;
	if (h.type == NET_HINT_NPC || h.type == NET_HINT_PLAYER) {
		h.target = g2(b);
		b->pos += 3;
	} else if (h.type >= 2 && h.type <= 6) {
		static const uint8_t PLACES[5][2] = {{64, 64}, {0, 64}, {128, 64}, {64, 0}, {64, 128}};
		h.offX = PLACES[h.type - 2][0];
		h.offY = PLACES[h.type - 2][1];
		h.type = NET_HINT_TILE;
		h.x = g2(b);
		h.y = g2(b);
		h.height = g1(b) * 2;
	}
	h.model = g2(b);
	if (h.model == 65535) h.model = -1;
	c->hints[flags >> 6] = h;
}

static void add_camera(NetClient* c, const NetCamera* n) {
	if (c->cameraCount == NET_CAMERA_NEWS) memmove(c->cameraNews, c->cameraNews + 1, sizeof(NetCamera) * (size_t)--c->cameraCount);
	c->cameraNews[c->cameraCount++] = *n;
}

static void read_camera(NetClient* c, int opcode, In* b) {
	NetCamera n;
	memset(&n, 0, sizeof(n));
	if (opcode == OP_CAMERA_ANGLE) {
		n.kind = NET_CAMERA_ANGLE;
		n.yaw = g2le(b);
		g2(b);
		n.pitch = g2(b);
	} else {
		g2(b);
		if (opcode == OP_CAMERA_RESET) n.kind = NET_CAMERA_RESET;
		else if (opcode == OP_CAMERA_SHAKE) {
			n.kind = NET_CAMERA_SHAKE;
			n.part = g1(b);
			n.jitter = g1(b);
			n.amplitude = g1(b);
			n.frequency = g1(b);
			n.phase = g2(b);
			if (n.part > 4) return;
		} else {
			n.kind = opcode == OP_CAMERA_MOVE ? NET_CAMERA_MOVE : NET_CAMERA_LOOK;
			n.x = g1(b) + (c->zoneX - 6) * 8;
			n.y = g1(b) + (c->zoneY - 6) * 8;
			n.height = g2(b);
			n.step = g1(b);
			n.speed = g1(b);
		}
	}
	add_camera(c, &n);
}

static void handle_packet(NetClient* c, int opcode, const uint8_t* data, int length) {
	c->packets++;
	c->opcodeCounts[opcode]++;
	if (opcode == OP_REBUILD_NORMAL || opcode == OP_REBUILD_REGION) {
		NetCamera leave = {NET_CAMERA_LEAVE};
		int zoneX = c->zoneX, zoneY = c->zoneY;
		if (opcode == OP_REBUILD_NORMAL) handle_rebuild(c, data, length);
		else handle_rebuild_pieces(c, data, length);
		if (c->zoneX != zoneX || c->zoneY != zoneY) add_camera(c, &leave);
	}
	else if (opcode == OP_PLAYER_INFO) handle_player_info(c, data, length);
	else if (opcode == OP_NPC_INFO) handle_npc_info(c, data, length);
	else if (opcode == OP_HINT) {
		In b = {data, (size_t)length, 0, 0};
		read_hint(c, &b);
	} else if (opcode == OP_MINIMAP_STATE && length > 0) c->minimapState = data[0];
	else if (opcode == OP_CAMERA_MOVE || opcode == OP_CAMERA_LOOK || opcode == OP_CAMERA_ANGLE || opcode == OP_CAMERA_SHAKE || opcode == OP_CAMERA_RESET) {
		In b = {data, (size_t)length, 0, 0};
		read_camera(c, opcode, &b);
	} else if (opcode == OP_IF_MODEL) {
		In b = {data, (size_t)length, 0, 0};
		int id = ig4(&b);
		ig2add(&b);
		NetPicture* p = picture_slot(c, id);
		p->kind = NET_PICTURE_MODEL;
		p->value = g2add(&b);
		p->version = ++c->ifaceVersion;
	} else if (opcode == OP_IF_OBJECT) {
		In b = {data, (size_t)length, 0, 0};
		int amount = g4(&b), id = mg4(&b);
		NetPicture* p = picture_slot(c, id);
		p->kind = NET_PICTURE_ITEM;
		p->amount = amount;
		p->value = ig2add(&b);
		if (p->value == 65535) p->value = -1;
		p->version = ++c->ifaceVersion;
	} else if (opcode == OP_IF_ANGLE) {
		In b = {data, (size_t)length, 0, 0};
		int pitch = g2(&b);
		g2add(&b);
		int zoom = ig2add(&b), yaw = ig2add(&b);
		NetPicture* p = picture_slot(c, g4(&b));
		p->zoom = zoom;
		p->pitch = pitch;
		p->yaw = yaw;
		p->version = ++c->ifaceVersion;
	} else if (opcode == OP_IF_NPC_HEAD) {
		In b = {data, (size_t)length, 0, 0};
		c->headNpc = g2add(&b);
		int low = g2le(&b);
		c->headComponent = (int)((uint32_t)g2le(&b) << 16 | (uint32_t)low);
		c->headKind = c->headNpc == 65535 ? NET_HEAD_NONE : NET_HEAD_NPC;
		c->headVersion++;
	} else if (opcode == OP_IF_PLAYER_HEAD) {
		In b = {data, (size_t)length, 0, 0};
		g2(&b);
		int a = g1(&b), d = g1(&b), e = g1(&b), f = g1(&b);
		c->headComponent = (int)((uint32_t)e << 24 | (uint32_t)f << 16 | (uint32_t)a << 8 | (uint32_t)d);
		c->headKind = NET_HEAD_PLAYER;
		c->headVersion++;
	} else if (opcode == OP_IF_ANIM) {
		In b = {data, (size_t)length, 0, 0};
		int id = mg4(&b);
		int value = g2le(&b);
		c->headAnim = (int16_t)value;
		c->headAnimComponent = id;
		NetPicture* p = picture_slot(c, id);
		p->seqPlusOne = (int16_t)value + 1;
		p->version = ++c->ifaceVersion;
	} else if (opcode == OP_RUN_SCRIPT) {
		// Most of what comes this way only arranges the original's window. Prompts need an answer.
		In b = {data, (size_t)length, 0, 0};
		char types[32], text[80] = "";
		g2(&b);
		read_string(&b, types, sizeof(types));
		NetScript* s = &c->scripts[c->scriptCount % NET_MAX_SCRIPTS];
		int length = (int)strlen(types), used = 1;
		memset(s, 0, sizeof(*s)); // text starts at 1, so that 0 is an empty one
		for (int i = length - 1; i >= 0; i--) {
			int value = NET_SCRIPT_TEXT;
			if (types[i] == 's') {
				read_string(&b, text, sizeof(text));
				int size = (int)strlen(text) + 1;
				if (i < 23 && used + size <= (int)sizeof(s->text)) {
					memcpy(s->text + used, text, (size_t)size);
					s->textAt[i + 1] = (uint8_t)used;
					used += size;
				}
			} else {
				value = g4(&b);
			}
			if (i < 23) s->args[i + 1] = value;
		}
		int script = g4(&b);
		s->id = s->args[0] = script;
		s->count = length < 23 ? length + 1 : 24;
		s->order = ++c->scriptOrder;
		s->ms = c->nowMs;
		c->scriptCount++;
		if (script >= 108 && script <= 110) {
			c->promptKind = script;
			snprintf(c->promptText, sizeof(c->promptText), "%s", text);
			c->promptVersion++;
		}
	} else if (opcode == OP_PRIVATE_IN || opcode == OP_PRIVATE_ECHO || opcode == OP_CLAN_MESSAGE) {
		In b = {data, (size_t)length, 0, 0};
		uint64_t key = g8(&b);
		int rights = 0;
		if (opcode == OP_CLAN_MESSAGE) {
			g1(&b);
			g8(&b);
		}
		if (opcode != OP_PRIVATE_ECHO) {
			b.pos += 5; // the message's id
			rights = g1(&b);
		}
		char who[16], text[NET_CHAT_TEXT];
		read_packed(&b, text, sizeof(text));
		net_name_from_key(key, who, sizeof(who));
		if (opcode == OP_PRIVATE_ECHO || (!net_on_tutorial_island(c) && (rights > 1 || !ignored(c, key)))) add_chat_from(c, opcode == OP_PRIVATE_IN ? NET_CHAT_FROM : opcode == OP_PRIVATE_ECHO ? NET_CHAT_TO : NET_CHAT_CLAN, rights, who, text);
	} else if (opcode == OP_CLAN_FULL) {
		In b = {data, (size_t)length, 0, 0};
		c->clanOwner = g8(&b);
		c->clanCount = 0;
		c->clanName = 0;
		if (c->clanOwner != 0) {
			c->clanName = g8(&b);
			c->clanMinKick = (int8_t)g1(&b);
			int size = g1(&b);
			if (size != 255) {
				for (int i = 0; i < size && i < NET_MAX_CLAN; i++) read_clan_member(&b, &c->clan[c->clanCount++]);
			}
		}
		c->socialVersion++;
	} else if (opcode == OP_CLAN_UPDATE) {
		In b = {data, (size_t)length, 0, 0};
		uint64_t key = g8(&b);
		int world = g2(&b), rank = (int8_t)g1(&b), leaving = (key >> 63) != 0, at = -1;
		key &= 0x7FFFFFFFFFFFFFFFull;
		for (int i = 0; i < c->clanCount; i++) if (c->clan[i].key == key) at = i;
		if (leaving) {
			if (at >= 0) {
				memmove(&c->clan[at], &c->clan[at + 1], sizeof(NetFriend) * (size_t)(c->clanCount - at - 1));
				c->clanCount--;
			}
		} else {
			if (at < 0 && c->clanCount < NET_MAX_CLAN) at = c->clanCount++;
			if (at >= 0) {
				c->clan[at].key = key;
				c->clan[at].world = world;
				c->clan[at].rank = rank;
				read_string(&b, c->clan[at].worldName, sizeof(c->clan[at].worldName));
			}
		}
		c->socialVersion++;
	} else if (opcode == OP_FRIEND_UPDATE) {
		In b = {data, length, 0, 0};
		uint64_t key = (uint64_t)(uint32_t)g4(&b) << 32;
		key |= (uint32_t)g4(&b);
		key &= 0x7FFFFFFFFFFFFFFFull;
		int world = g2(&b), rank = g1(&b), at = -1;
		for (int i = 0; i < c->friendCount; i++) if (c->friends[i].key == key) at = i;
		if (at >= 0 && c->friends[at].world != world) { // only of those already listed, so not while the list is being sent
			char who[16], text[40];
			net_name_from_key(key, who, sizeof(who));
			snprintf(text, sizeof(text), "%s has logged %s.", who, world > 0 ? "in" : "out");
			add_chat(c, NET_CHAT_LOGIN, "", text);
		}
		if (at < 0 && c->friendCount < NET_MAX_FRIENDS) at = c->friendCount++;
		if (at >= 0) {
			NetFriend* f = &c->friends[at];
			int n = 0;
			f->key = key;
			f->world = world;
			f->rank = rank;
			if (world > 0) {
				while (b.pos < length && data[b.pos] != 0) {
					if (n < (int)sizeof(f->worldName) - 1) f->worldName[n++] = (char)data[b.pos];
					b.pos++;
				}
			}
			f->worldName[n] = 0;
		}
		c->socialVersion++;
	} else if (opcode == OP_IGNORE_LIST) {
		In b = {data, length, 0, 0};
		c->ignoreCount = length / 8 < NET_MAX_IGNORES ? length / 8 : NET_MAX_IGNORES;
		for (int i = 0; i < c->ignoreCount; i++) {
			uint64_t key = (uint64_t)(uint32_t)g4(&b) << 32;
			c->ignores[i] = key | (uint32_t)g4(&b);
		}
		c->socialVersion++;
	} else if (opcode == OP_FRIENDS_LOADED && length > 0) {
		c->friendState = data[0];
		c->socialVersion++;
	} else if (opcode == OP_VARP_SMALL || opcode == OP_VARP_LARGE) {
		In b = {data, length, 0, 0};
		int id, value;
		if (opcode == OP_VARP_SMALL) {
			id = g2add(&b);
			value = (int8_t)g1neg(&b);
		} else {
			value = g4(&b);
			id = g2add(&b);
		}
		if (id < NET_MAX_VARPS) c->varps[id] = value;
		note_varp(c, id);
	} else if (opcode == OP_VARBIT_SMALL || opcode == OP_VARBIT_LARGE) {
		In b = {data, length, 0, 0};
		int id, value;
		if (opcode == OP_VARBIT_SMALL) {
			value = g1add(&b);
			id = g2le(&b);
		} else {
			int low = g2le(&b);
			value = low | g2le(&b) << 16;
			id = g2le_add(&b);
		}
		note_varp(c, c->onVarbit ? c->onVarbit(id, value) : -1);
	} else if (opcode == OP_VARC_SMALL || opcode == OP_VARC_LARGE) {
		In b = {data, (size_t)length, 0, 0};
		int value, id;
		if (opcode == OP_VARC_SMALL) {
			g2le(&b);
			value = (int8_t)g1neg(&b);
			id = g2le_add(&b);
		} else {
			g2le_add(&b);
			value = g4(&b);
			id = g2add(&b);
		}
		if (c->onVarc) c->onVarc(id, value);
	} else if (opcode == OP_CLEAR_FLAG) {
		c->flagCleared = 1;
	} else if (opcode == OP_FILTERS && length >= 3) {
		c->publicFilter = data[0];
		c->privateFilter = data[1];
		c->tradeFilter = data[2];
		c->filterVersion++;
	} else if (opcode == OP_VARP_RESET) {
		memset(c->varps, 0, sizeof(c->varps));
		note_varp(c, -1);
	} else if (opcode == OP_STAT) {
		In b = {data, length, 0, 0};
		int level = g1add(&b), first = g1(&b), second = g1(&b), third = g1(&b), fourth = g1(&b), skill = g1(&b);
		if (skill >= 0 && skill < 32) {
			c->skillLevel[skill] = level;
			c->skillXp[skill] = (int)((uint32_t)first << 8 | (uint32_t)second | (uint32_t)third << 24 | (uint32_t)fourth << 16);
			c->statChanges[c->statVersion % NET_CHANGE_RING] = skill;
			c->statVersion++;
		}
	} else if (is_ground_packet(opcode)) {
		In b = {data, length, 0, 0};
		read_ground(c, opcode, &b);
	} else if (opcode == OP_INV_FULL || opcode == OP_INV_PARTIAL) {
		In b = {data, length, 0, 0};
		int hash = (int)((uint32_t)g2(&b) << 16);
		hash |= g2(&b);
		int id = g2(&b);
		if (hash < -70000) id += 32768;
		NetInv* inv = inventory_for(c, id);
		if (inv) {
			inv->hash = hash;
			if (opcode == OP_INV_FULL) {
				int total = g2(&b);
				inv->count = 0;
				for (int slot = 0; slot < total; slot++) {
					int amount = g1sub(&b);
					if (amount == 255) amount = g4(&b);
					int item = g2(&b);
					set_inventory_slot(inv, slot, item - 1, amount);
				}
			} else {
				while (b.pos < length) {
					int slot = b.data[b.pos] >= 128 ? g2(&b) - 0x8000 : g1(&b);
					int item = g2(&b), amount = 0;
					if (item != 0) {
						amount = g1(&b);
						if (amount == 255) amount = g4(&b);
					}
					set_inventory_slot(inv, slot, item - 1, amount);
				}
			}
			c->invVersion++;
		}
	} else if (opcode == OP_INV_CLEAR) {
		In b = {data, length, 0, 0};
		int hash = mg4(&b);
		for (int i = 0; i < c->invCount; i++) {
			NetInv* inv = &c->invs[i];
			if (inv->hash != hash) continue;
			for (int k = 0; k < inv->count; k++) {
				inv->items[k] = -1;
				inv->amounts[k] = 0;
			}
		}
		c->invVersion++;
	} else if (opcode == OP_IF_OPEN) {
		In b = {data, length, 0, 0};
		int walkable = g1(&b);
		int parent = mg4(&b);
		g2add(&b);
		int id = g2(&b), at = -1;
		for (int i = 0; i < c->subCount; i++) if (c->subs[i].parent == parent) at = i;
		if (at >= 0 && c->subs[at].id != id && c->onClosed) c->onClosed(parent, c->subs[at].id);
		if (at < 0 && c->subCount < NET_MAX_SUBS) at = c->subCount++;
		if (at >= 0) c->subs[at] = (NetSub){parent, id, walkable, ++c->scriptOrder};
		c->ifaceVersion++;
	} else if (opcode == OP_IF_CLOSE) {
		In b = {data, length, 0, 0};
		g2(&b);
		int parent = (int)((uint32_t)g2(&b) << 16);
		parent |= g2(&b);
		for (int i = 0; i < c->subCount; i++) {
			if (c->subs[i].parent != parent) continue;
			int closed = c->subs[i].id;
			c->subs[i] = c->subs[--c->subCount];
			if (c->onClosed) c->onClosed(parent, closed);
			break;
		}
		c->ifaceVersion++;
	} else if (opcode == OP_IF_TEXT) {
		In b = {data, length, 0, 0};
		int id = mg4(&b), at = -1, n = 0;
		for (int i = 0; i < c->textCount; i++) if (c->texts[i].id == id) at = i;
		if (at < 0) {
			at = c->textCount < NET_MAX_TEXTS ? c->textCount++ : c->textNext;
			c->textNext = (at + 1) % NET_MAX_TEXTS;
		}
		c->texts[at].id = id;
		while (b.pos < length && data[b.pos] != 0) {
			if (n < NET_TEXT_SIZE - 1) c->texts[at].text[n++] = (char)data[b.pos];
			b.pos++;
		}
		c->texts[at].text[n] = 0;
		c->texts[at].version = ++c->ifaceVersion;
	} else if (opcode == OP_IF_HIDE) {
		In b = {data, length, 0, 0};
		int hidden = g1neg(&b);
		g2(&b);
		uint32_t id = (uint32_t)g1(&b);
		id |= (uint32_t)g1(&b) << 8;
		id |= (uint32_t)g1(&b) << 16;
		id |= (uint32_t)g1(&b) << 24;
		int at = -1;
		for (int i = 0; i < c->hideCount; i++) if (c->hides[i].id == (int)id) at = i;
		if (at < 0) {
			at = c->hideCount < NET_MAX_HIDES ? c->hideCount++ : c->hideNext;
			c->hideNext = (at + 1) % NET_MAX_HIDES;
		}
		c->hides[at] = (NetHide){(int)id, hidden, ++c->ifaceVersion};
	} else if (opcode == OP_IF_PLACE) {
		In b = {data, (size_t)length, 0, 0};
		g2add(&b);
		NetPlace p;
		p.id = ig4(&b);
		p.x = (int16_t)g2(&b);
		p.y = (int16_t)g2add(&b);
		p.version = ++c->ifaceVersion;
		int at = -1;
		for (int i = 0; i < c->placeCount; i++) if (c->places[i].id == p.id) at = i;
		if (at < 0) {
			at = c->placeCount < NET_MAX_PLACES ? c->placeCount++ : c->placeNext;
			c->placeNext = (at + 1) % NET_MAX_PLACES;
		}
		c->places[at] = p;
	} else if (opcode == OP_LAST_LOGIN) {
		In b = {data, (size_t)length, 0, 0};
		c->lastAddress = img4(&b);
	} else if (opcode == OP_OFFER) {
		In b = {data, length, 0, 0};
		int slot = g1(&b), state = g1(&b);
		if (slot < NET_OFFERS) {
			NetOffer* o = &c->offers[slot];
			memset(o, 0, sizeof(*o));
			if (state) {
				o->state = state & 7;
				o->selling = state >> 3 & 1;
				o->item = g2(&b);
				o->price = g4(&b);
				o->count = g4(&b);
				o->done = g4(&b);
				o->gold = g4(&b);
			}
			c->offerVersion++;
		}
	} else if (opcode == OP_IF_ACCESS) {
		In b = {data, length, 0, 0};
		NetAccess a;
		g2le(&b);
		a.to = g2le(&b);
		a.id = g4(&b);
		a.from = g2add(&b);
		a.events = (uint32_t)img4(&b);
		if (a.to == 65535) a.to = -1;
		if (a.from == 65535) a.from = -1;
		int at = -1;
		for (int i = 0; i < c->accessCount; i++) if (c->access[i].id == a.id && c->access[i].from == a.from) at = i;
		if (at < 0) {
			at = c->accessCount < NET_MAX_ACCESS ? c->accessCount++ : c->accessNext;
			c->accessNext = (at + 1) % NET_MAX_ACCESS;
		}
		c->access[at] = a;
		c->ifaceVersion++;
	} else if (opcode == OP_PLAYER_OPTION) {
		In b = {data, length, 0, 0};
		g2le_add(&b);
		int top = g1(&b), slot = g1(&b) - 1;
		if (slot >= 0 && slot < NET_PLAYER_OPTIONS) {
			int n = length - b.pos;
			while (n > 0 && data[b.pos + n - 1] == 0) n--;
			if (n > (int)sizeof(c->playerOptions[0]) - 1) n = (int)sizeof(c->playerOptions[0]) - 1;
			memcpy(c->playerOptions[slot], data + b.pos, (size_t)n);
			c->playerOptions[slot][n] = 0;
			if (strcmp(c->playerOptions[slot], "null") == 0) c->playerOptions[slot][0] = 0;
			c->playerOptionLow[slot] = top == 0;
		}
	}
	else if (opcode == OP_ZONE_FOLLOWS) {
		In b = {data, length, 0, 0};
		c->chunkX = g1neg(&b);
		c->chunkY = g1(&b);
	} else if (opcode == OP_ZONE_RESET) {
		In b = {data, length, 0, 0};
		c->chunkX = g1(&b);
		c->chunkY = g1neg(&b);
		push_change(c, NET_CHANGE_RESET, c->chunkX, c->chunkY, 0, 0, -1);
		for (int i = c->groundCount - 1; i >= 0; i--) {
			NetGround* g = &c->ground[i];
			if (g->plane != c->plane || g->x < c->chunkX || g->x >= c->chunkX + 8 || g->y < c->chunkY || g->y >= c->chunkY + 8) continue;
			memmove(g, g + 1, sizeof(*g) * (size_t)(c->groundCount - i - 1));
			c->groundCount--;
		}
		c->groundVersion++;
	} else if (opcode == OP_LOC_ADD) {
		In b = {data, length, 0, 0};
		read_loc_add(c, &b);
	} else if (opcode == OP_LOC_DELETE) {
		In b = {data, length, 0, 0};
		read_loc_delete(c, &b);
	} else if (opcode == OP_LOC_ANIM) {
		In b = {data, length, 0, 0};
		read_loc_anim(c, &b);
	} else if (opcode == OP_RUN_ENERGY && length >= 1) {
		c->runEnergy = data[0];
		c->statVersion++;
	} else if (is_effect_packet(opcode)) {
		In b = {data, length, 0, 0};
		read_effect(c, opcode, &b);
	} else if (opcode == OP_AREA_SOUND) {
		In b = {data, length, 0, 0};
		read_area_sound(c, &b);
	} else if (opcode == OP_SONG || opcode == OP_JINGLE || opcode == OP_SOUND) {
		In b = {data, length, 0, 0};
		read_sound(c, opcode, &b);
	} else if (opcode == OP_ENTITY_EFFECT) {
		In b = {data, length, 0, 0};
		read_entity_effect(c, &b);
	} else if (opcode == OP_ZONE_ENCLOSED) {
		In b = {data, length, 0, 0};
		c->chunkY = g1add(&b);
		c->chunkX = g1sub(&b);
		while (b.pos < length) {
			int sub = g1(&b);
			if (sub == OP_LOC_ADD) read_loc_add(c, &b);
			else if (sub == OP_LOC_DELETE) read_loc_delete(c, &b);
			else if (sub == OP_LOC_ANIM) read_loc_anim(c, &b);
			else if (is_ground_packet(sub)) read_ground(c, sub, &b);
			else if (is_effect_packet(sub)) read_effect(c, sub, &b);
			else if (sub == OP_AREA_SOUND) read_area_sound(c, &b);
			else if (PACKET_LENGTHS[sub] >= 0) b.pos += PACKET_LENGTHS[sub];
			else break;
		}
	} else if (opcode == OP_ROOT_INTERFACE && length >= 2) {
		In b = {data, length, 0, 0};
		c->rootInterface = g2le_add(&b);
		c->inLobby = c->rootInterface == LOBBY_ROOT;
	} else if (opcode == OP_MESSAGE && length > 0) {
		int n = length < (int)sizeof(c->lastMessage) - 1 ? length : (int)sizeof(c->lastMessage) - 1;
		memcpy(c->lastMessage, data, (size_t)n);
		c->lastMessage[n] = 0;
		c->messages++;
		if (c->onMessage) c->onMessage(c->lastMessage);
		add_game_message(c, c->lastMessage);
	} else if (opcode == OP_REBOOT && length >= 2) {
		int cycles = (data[0] << 8 | data[1]) * 30; // of 20 ms
		c->rebooting = cycles > 0;
		c->rebootAt = c->nowMs + cycles * 20L;
	} else if (opcode == OP_LOGOUT) {
		c->connected = 0;
		c->loggedOut = 1;
		snprintf(c->error, sizeof(c->error), "the server logged us out");
	}
}

static void parse_packets(NetClient* c) {
	size_t pos = 0;
	while (pos < c->inLength) {
		int opcode = c->in[pos];
		int length = PACKET_LENGTHS[opcode];
		size_t header = 1;
		if (length == -1) {
			if (pos + 2 > c->inLength) break;
			length = c->in[pos + 1];
			header = 2;
		} else if (length == -2) {
			if (pos + 3 > c->inLength) break;
			length = c->in[pos + 1] << 8 | c->in[pos + 2];
			header = 3;
		}
		if (pos + header + (size_t)length > c->inLength) break;
		handle_packet(c, opcode, c->in + pos + header, length);
		pos += header + (size_t)length;
	}
	if (pos > 0) {
		memmove(c->in, c->in + pos, c->inLength - pos);
		c->inLength -= pos;
	}
}

// ---- public API ----

// Returns 0 once connected.
static int open_socket(NetClient* c, const char* host, int port) {
	c->error[0] = 0;
	c->reply = c->replyDetail = 0;
	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_port = htons((uint16_t)port);
	address.sin_addr.s_addr = inet_addr(host);
	if (address.sin_addr.s_addr == INADDR_NONE) {
		struct hostent* h = gethostbyname(host);
		if (!h) {
			snprintf(c->error, sizeof(c->error), "cannot find server %s", host);
			return -1;
		}
		memcpy(&address.sin_addr, h->h_addr_list[0], 4);
	}
	c->sock = (int)socket(AF_INET, SOCK_STREAM, 0);
	int rc = c->sock < 0 ? -1 : connect_timed(c->sock, &address, 8000);
	if (rc != 0) {
		if (rc == NET_CONNECT_LEFT) c->sock = 0;
		snprintf(c->error, sizeof(c->error), "no answer from %s:%d", host, port);
		return -2;
	}
	c->connected = 1;
	return 0;
}

static int ask_failed(NetClient* c, const char* what) {
	snprintf(c->error, sizeof(c->error), "%s", what);
	net_close(c);
	return -3;
}

int net_check_name(NetClient* c, const char* host, int port, const char* username, char names[NET_NAMES][16]) {
	uint8_t buffer[64];
	Out o = {buffer, 0};
	for (int i = 0; i < NET_NAMES; i++) names[i][0] = 0;
	int rc = open_socket(c, host, port);
	if (rc) {
		net_close(c);
		return rc;
	}
	p1(&o, 186);
	pstr(&o, username);
	if (send_all(c, buffer, o.size) != 0 || recv_exact(c, buffer, 1, 15000) != 0) return ask_failed(c, "no reply about the name");
	int reply = c->reply = buffer[0];
	if (reply == 21 && recv_exact(c, buffer, 1, 5000) == 0) {
		int count = buffer[0];
		for (int i = 0; i < count && recv_exact(c, buffer, 8, 5000) == 0; i++) {
			In b = {buffer, 8, 0, 0};
			if (i < NET_NAMES) decode37(g8(&b), names[i]);
		}
	}
	net_close(c);
	return reply;
}

// CreateManager.createAccount. The date of birth and country are sent empty: the server throws them away.
int net_create_account(NetClient* c, const char* host, int port, const char* username, const char* password) {
	uint8_t plain[160], secret[130], buffer[200];
	if (strlen(username) + strlen(password) > 60) return ask_failed(c, "too long");
	int rc = open_socket(c, host, port);
	if (rc) {
		net_close(c);
		return rc;
	}
	Out s = {plain, 0};
	p1(&s, 10);
	p2(&s, rand() % 65536);
	p2(&s, 530);
	pstr(&s, username);
	p4(&s, (uint32_t)rand());
	pstr(&s, password);
	p4(&s, (uint32_t)rand());
	p2(&s, 0); // affiliate
	p1(&s, 0); // day
	p1(&s, 0); // month
	p4(&s, (uint32_t)rand());
	p2(&s, 0); // year
	p2(&s, 0); // country
	p4(&s, (uint32_t)rand());
	int size = net_rsa_encrypt(plain, s.size, secret);
	memset(plain, 0, sizeof(plain));
	Out o = {buffer, 0};
	p1(&o, 36);
	p1(&o, size + 1);
	p1(&o, size);
	memcpy(buffer + o.size, secret, (size_t)size);
	o.size += size;
	if (send_all(c, buffer, o.size) != 0 || recv_exact(c, buffer, 1, 15000) != 0) return ask_failed(c, "no reply about the account");
	int reply = c->reply = buffer[0];
	net_close(c);
	return reply;
}

static void read_marked_string(In* b, char* out, size_t size) {
	g1(b); // always 0
	read_string(b, out, size);
}

int net_world_list(NetClient* c, const char* host, int port, NetWorld* out, int max) {
	uint8_t head[8];
	Out o = {head, 0};
	int rc = open_socket(c, host, port);
	if (rc) {
		net_close(c);
		return rc;
	}
	p1(&o, 255);
	p4(&o, 0xFFFFFFFF); // the list we have: none
	if (send_all(c, head, o.size) != 0 || recv_exact(c, head, 3, 15000) != 0) return ask_failed(c, "no world list");
	int size = head[1] << 8 | head[2];
	if (head[0] != 0 || size < 2 || size > NET_BUFFER_SIZE || recv_exact(c, c->in, size, 15000) != 0) return ask_failed(c, "the world list is broken");
	net_close(c);
	In b = {c->in, (size_t)size, 0, 0};
	if (g1(&b) != 1 || g1(&b) != 1) return ask_failed(c, "the world list is of another kind");
	char regions[NET_WORLDS][32];
	int regionCount = gsmart(&b);
	for (int i = 0; i < regionCount; i++) {
		char name[32];
		gsmart(&b);
		read_marked_string(&b, name, sizeof(name));
		if (i < NET_WORLDS) memcpy(regions[i], name, sizeof(name));
	}
	int first = gsmart(&b), n = 0;
	gsmart(&b);
	int count = gsmart(&b);
	for (int i = 0; i < count && b.pos < b.size; i++) {
		NetWorld w;
		memset(&w, 0, sizeof(w));
		w.id = first + gsmart(&b);
		w.players = -1;
		int region = g1(&b);
		w.flags = g4(&b);
		read_marked_string(&b, w.activity, sizeof(w.activity));
		read_marked_string(&b, w.host, sizeof(w.host));
		if (region < regionCount && region < NET_WORLDS) memcpy(w.region, regions[region], sizeof(w.region));
		if (n < max) out[n++] = w;
	}
	g4(&b); // which list this is
	for (int i = 0; i < count && b.pos < b.size; i++) {
		int id = first + gsmart(&b), players = g2(&b);
		for (int k = 0; k < n; k++) if (out[k].id == id) out[k].players = players == 65535 ? -1 : players;
	}
	return n;
}

// ---- the game files (Js5NetQueue) ----

#define FILES_BLOCK 512
#define FILES_MOST 3000               // groups. More than this is another game, not another version
#define FILES_AT_ONCE (768u * 1024)   // held before they are written
#define FILES_LARGEST (4u * 1024 * 1024)

// Every call to the network takes a while on the 3DS, so what has come in is fetched all at once.
typedef struct {
	NetClient* c;
	int at, have;
	uint8_t data[4096];
} FilesIn;

static int files_read(FilesIn* in, uint8_t* out, uint32_t size) {
	while (size) {
		if (in->at == in->have) {
			fd_set set;
			FD_ZERO(&set);
			FD_SET(in->c->sock, &set);
			struct timeval tv = {15, 0};
			if (select(in->c->sock + 1, &set, NULL, NULL, &tv) <= 0) return -1;
			in->at = 0;
			in->have = (int)recv(in->c->sock, (char*)in->data, sizeof(in->data), 0);
			if (in->have <= 0) {
				in->have = 0;
				return -1;
			}
		}
		uint32_t n = (uint32_t)(in->have - in->at) < size ? (uint32_t)(in->have - in->at) : size;
		memcpy(out, in->data + in->at, n);
		in->at += (int)n;
		out += n;
		size -= n;
	}
	return 0;
}

// One group, with room for the two bytes of its version. Its checksum has to be right.
static int files_get(FilesIn* in, int archive, uint32_t group, uint32_t crc, int checked, Js5Buffer* out) {
	uint8_t ask[4] = {1, (uint8_t)archive, (uint8_t)(group >> 8), (uint8_t)group}, head[8];
	if (send_all(in->c, ask, 4) != 0 || files_read(in, head, 8) != 0) return -1;
	uint32_t size = (uint32_t)head[4] << 24 | head[5] << 16 | head[6] << 8 | head[7];
	if (head[0] != archive || (uint32_t)(head[1] << 8 | head[2]) != group || (head[3] & 127) > 2 || size > FILES_LARGEST) return -2;
	head[3] &= 127; // the top bit only says that it was not urgent
	if (head[3]) size += 4;
	uint8_t* data = malloc((size_t)size + 7);
	if (!data) return -3;
	memcpy(data, head + 3, 5);
	uint32_t done = 0, place = 8;
	while (done < size) {
		if (place == FILES_BLOCK) {
			if (files_read(in, head, 1) != 0 || head[0] != 255) break;
			place = 1;
		}
		uint32_t want = size - done < FILES_BLOCK - place ? size - done : FILES_BLOCK - place;
		if (files_read(in, data + 5 + done, want) != 0) break;
		done += want;
		place += want;
	}
	if (done < size || (checked && js5_crc32(data, (size_t)size + 5) != crc)) {
		free(data);
		return -4;
	}
	*out = (Js5Buffer){data, (size_t)size + 5};
	return 0;
}

static int files_flush(Js5Cache* cache, Js5Patch* list, int* count, size_t* held) {
	int rc = *count ? js5_write_groups(cache, list, *count) : 0;
	for (int i = 0; i < *count; i++) free(list[i].data.data);
	*count = 0;
	*held = 0;
	return rc;
}

static int files_differ(const Js5Index* old, const Js5Index* now, uint32_t group) {
	const Js5Group* n = &now->groups[group];
	if (!n->present) return 0;
	if (group >= old->capacity || !old->groups[group].present) return 1;
	return old->groups[group].crc != n->crc || old->groups[group].version != n->version;
}

int net_update_files(NetClient* c, const char* host, int port, Js5Cache* cache, uint32_t* changed, void (*progress)(int done, int total)) {
	enum { BATCH = 64 };
	*changed = 0;
	int rc = open_socket(c, host, port);
	if (rc) {
		if (c->sock > 0) net_close(c);
		return rc;
	}
	uint8_t hello[5] = {15, 0, 0, 530 >> 8, 530 & 255}, ready[4] = {6, 0, 0, 3};
	if (send_all(c, hello, 5) != 0 || recv_exact(c, hello, 1, 10000) != 0 || hello[0] != 0 || send_all(c, ready, 4) != 0) return ask_failed(c, "no game files here");
	Js5Buffer master = {0, 0}, tables[JS5_MAX_ARCHIVES];
	Js5Index now[JS5_MAX_ARCHIVES], old[JS5_MAX_ARCHIVES];
	memset(tables, 0, sizeof(tables));
	memset(now, 0, sizeof(now));
	memset(old, 0, sizeof(old));
	Js5Patch* list = calloc(BATCH, sizeof(Js5Patch));
	FilesIn* in = calloc(1, sizeof(FilesIn));
	if (in) in->c = c;
	int listed = 0, total = 0, done = 0;
	size_t held = 0;
	rc = list && in ? files_get(in, 255, 255, 0, 0, &master) : -3;
	if (rc == 0 && master.data[0] != 0) rc = -5;
	int archives = rc == 0 ? (int)((master.size - 5) / 8) : 0;
	if (archives > JS5_MAX_ARCHIVES) archives = JS5_MAX_ARCHIVES;
	for (int a = 0; a < archives && rc == 0; a++) {
		const uint8_t* e = master.data + 5 + a * 8;
		uint32_t crc = (uint32_t)e[0] << 24 | e[1] << 16 | e[2] << 8 | e[3], mine = js5_index_crc(cache, a);
		// One that is not here at all was never needed.
		if (crc == 0 || mine == 0 || crc == mine) continue;
		if ((rc = files_get(in, 255, (uint32_t)a, crc, 1, &tables[a])) != 0) break;
		Js5Buffer raw;
		if ((rc = js5_parse_index(&tables[a], &now[a])) != 0 || (rc = js5_read_table(cache, a, &raw)) != 0) break;
		rc = js5_parse_index(&raw, &old[a]);
		free(raw.data);
		for (uint32_t g = 0; g < now[a].capacity && rc == 0; g++) total += files_differ(&old[a], &now[a], g);
	}
	if (rc == 0 && total > FILES_MOST) rc = NET_FILES_REFUSED;
	for (int a = 0; a < archives && rc == 0; a++) {
		if (!tables[a].data) continue;
		for (uint32_t g = 0; g < now[a].capacity && rc == 0; g++) {
			if (!files_differ(&old[a], &now[a], g)) continue;
			if (progress) progress(done, total);
			Js5Patch* p = &list[listed];
			*p = (Js5Patch){a, g, {0, 0}};
			if ((rc = files_get(in, a, g, now[a].groups[g].crc, 1, &p->data)) != 0) break;
			p->data.data[p->data.size++] = (uint8_t)(now[a].groups[g].version >> 8);
			p->data.data[p->data.size++] = (uint8_t)now[a].groups[g].version;
			held += p->data.size;
			listed++;
			done++;
			if (listed == BATCH || held > FILES_AT_ONCE) rc = files_flush(cache, list, &listed, &held);
		}
		if (rc != 0) break;
		// The table comes last, so that an update that is cut short begins again next time.
		if ((rc = files_flush(cache, list, &listed, &held)) != 0) break;
		list[listed++] = (Js5Patch){255, (uint32_t)a, tables[a]};
		tables[a].data = NULL;
		if ((rc = files_flush(cache, list, &listed, &held)) == 0) *changed |= 1u << a;
	}
	for (int i = 0; i < listed; i++) free(list[i].data.data);
	for (int a = 0; a < JS5_MAX_ARCHIVES; a++) {
		free(tables[a].data);
		js5_free_index(&now[a]);
		js5_free_index(&old[a]);
	}
	free(list);
	free(in);
	free(master.data);
	net_close(c);
	if (rc != 0) snprintf(c->error, sizeof(c->error), "game files: %d", rc);
	return rc != 0 ? (rc == NET_FILES_REFUSED ? rc : rc - 100) : done;
}

int net_login(NetClient* c, const char* host, int port, const char* username, const char* password) {
	for (int i = 0; i < NET_MAX_INVS; i++) {
		free(c->invs[i].items);
		free(c->invs[i].amounts);
	}
	memset(c, 0, sizeof(*c));
	start_entity(&c->self, -1);
	int opened = open_socket(c, host, port);
	if (opened) return opened;

	uint64_t name = encode37(username);
	c->selfKey = name;
	uint8_t buffer[512];
	Out o = {buffer, 0};
	p1(&o, 14);
	p1(&o, (int)(name >> 16 & 0x1F));
	uint8_t response[14];
	if (send_all(c, buffer, o.size) != 0 || recv_exact(c, response, 9, 10000) != 0) {
		snprintf(c->error, sizeof(c->error), "no handshake reply");
		return -3;
	}
	if (response[0] != 0) {
		c->reply = response[0];
		snprintf(c->error, sizeof(c->error), "handshake refused: %d", response[0]);
		return -4;
	}
	uint32_t seed[4] = {(uint32_t)(rand() % 99999999), (uint32_t)(rand() % 99999999), 0, 0};
	seed[2] = (uint32_t)response[1] << 24 | response[2] << 16 | response[3] << 8 | response[4];
	seed[3] = (uint32_t)response[5] << 24 | response[6] << 16 | response[7] << 8 | response[8];

	uint8_t plain[160], secret[130];
	Out s = {plain, 0};
	p1(&s, 10);
	for (int i = 0; i < 4; i++) p4(&s, seed[i]);
	p8(&s, name);
	pstr(&s, password);
	pstr(&s, "");
	pstr(&s, "");
	pstr(&s, "");
	if (s.size > 127) {
		snprintf(c->error, sizeof(c->error), "password too long");
		return -5;
	}
	int secretSize = net_rsa_encrypt(plain, s.size, secret);

	Out l = {buffer, 0};
	p1(&l, 16);
	p2(&l, 1 + secretSize + 1 + 163);
	p4(&l, 530);
	p1(&l, 0);  // login type
	p1(&l, 0);  // adverts
	p1(&l, 1);
	p1(&l, 0);  // window mode
	p2(&l, 765);
	p2(&l, 503);
	p1(&l, 0);  // anti-aliasing
	for (int i = 0; i < 24; i++) p1(&l, 0); // uid
	p1(&l, 0);  // settings string
	p4(&l, 0);  // affiliate
	p4(&l, 0);  // preferences
	p2(&l, 0);  // verify id
	for (int i = 0; i < 29; i++) p4(&l, 0); // archive checksums, which the server ignores
	p1(&l, secretSize);
	memcpy(buffer + l.size, secret, (size_t)secretSize);
	l.size += secretSize;
	if (send_all(c, buffer, l.size) != 0) {
		snprintf(c->error, sizeof(c->error), "login send failed");
		return -6;
	}
	if (recv_exact(c, response, 1, 15000) != 0) {
		snprintf(c->error, sizeof(c->error), "no login reply");
		return -7;
	}
	c->reply = response[0];
	if ((response[0] == 21 || response[0] == 29) && recv_exact(c, response + 1, 1, 15000) == 0)
		c->replyDetail = response[0] == 21 ? (response[1] + 3) * 60 / 50 : response[1];
	if (response[0] != 2) {
		snprintf(c->error, sizeof(c->error), "login refused: reply %d", response[0]);
		return -8;
	}
	if (recv_exact(c, response, 14, 15000) != 0) {
		snprintf(c->error, sizeof(c->error), "login details missing");
		return -9;
	}
	c->rights = response[0];
	c->selfId = response[7] << 8 | response[8];
	c->playerMember = response[9];
	c->members = response[10];
	int length = response[12] << 8 | response[13];
	if (length > NET_BUFFER_SIZE || recv_exact(c, c->in, length, 15000) != 0) {
		snprintf(c->error, sizeof(c->error), "first map packet missing");
		return -10;
	}
	handle_packet(c, response[11], c->in, length);
	set_nonblocking(c->sock);
	return 0;
}

int net_poll(NetClient* c, long nowMs) {
	if (!c->connected) return -1;
	c->nowMs = nowMs;
	for (;;) {
		size_t room = NET_BUFFER_SIZE - c->inLength;
		if (room == 0) {
			c->connected = 0;
			snprintf(c->error, sizeof(c->error), "packet too large");
			return -1;
		}
		int n = (int)recv(c->sock, (char*)c->in + c->inLength, room, 0);
		if (n > 0) {
			c->inLength += (size_t)n;
			c->bytes += n;
			c->lastHeardMs = nowMs;
			parse_packets(c);
			continue;
		}
		if (n < 0 && NET_WOULD_BLOCK) break;
		c->dropped = 1;
		c->connected = 0;
		if (!c->error[0]) snprintf(c->error, sizeof(c->error), "connection closed");
		return -1;
	}
	// The server speaks several times a second, so a long silence means the connection is gone. The original waits this long too.
	if (c->lastHeardMs == 0) c->lastHeardMs = nowMs;
	if ((uint32_t)nowMs - (uint32_t)c->lastHeardMs >= NET_SILENCE_MS) {
		c->connected = 0;
		c->dropped = 1;
		snprintf(c->error, sizeof(c->error), "the server went quiet");
		return -1;
	}
	// Unsigned, because the 3DS clock does not fit in a 32-bit long and can read as negative.
	if ((uint32_t)nowMs - (uint32_t)c->lastPingMs >= 1000) {
		uint8_t ping = OP_NO_TIMEOUT;
		c->lastPingMs = nowMs;
		send_all(c, &ping, 1);
	}
	return c->connected ? 0 : -1;
}

void net_close(NetClient* c) {
	if (c->sock > 0) NET_CLOSE(c->sock);
	c->sock = 0;
	c->connected = 0;
}

void net_walk(NetClient* c, int worldX, int worldY, int run) {
	uint8_t data[8];
	Out o = {data, 0};
	p1(&o, OP_WALK);
	p1(&o, 5);
	p1(&o, (run ? 1 : 0) + 128);
	p2(&o, worldX);
	p1(&o, worldY >> 8);
	p1(&o, (worldY + 128) & 0xFF);
	send_all(c, data, o.size);
	c->walksSent++;
}

void net_approach(NetClient* c, int worldX, int worldY) {
	uint8_t data[8];
	Out o = {data, 0};
	p1(&o, 77);
	p1(&o, 5);
	p1(&o, 128);
	p2(&o, worldX);
	p1(&o, worldY >> 8);
	p1(&o, (worldY + 128) & 0xFF);
	send_all(c, data, o.size);
	c->approachesSent++;
}

static void ple(Out* o, int v) { p1(o, v); p1(o, v >> 8); }
static void pa(Out* o, int v) { p1(o, v >> 8); p1(o, v + 128); }
static void plea(Out* o, int v) { p1(o, v + 128); p1(o, v >> 8); }

void net_loc_action(NetClient* c, int option, int id, int worldX, int worldY) {
	uint8_t data[8];
	Out o = {data, 0};
	if (option == 0) {
		p1(&o, 254);
		ple(&o, worldX);
		pa(&o, id);
		p2(&o, worldY);
	} else if (option == 1) {
		p1(&o, 194);
		plea(&o, worldY);
		ple(&o, worldX);
		p2(&o, id);
	} else if (option == 2) {
		p1(&o, 84);
		plea(&o, id);
		plea(&o, worldY);
		ple(&o, worldX);
	} else if (option == 3) {
		p1(&o, 247);
		ple(&o, worldY);
		plea(&o, worldX);
		p2(&o, id);
	} else {
		p1(&o, 170);
		plea(&o, id);
		plea(&o, worldX);
		plea(&o, worldY);
	}
	send_all(c, data, o.size);
	c->objectActionsSent++;
}

void net_loc_examine(NetClient* c, int id) {
	uint8_t data[4];
	Out o = {data, 0};
	p1(&o, 94);
	plea(&o, id);
	send_all(c, data, o.size);
}

void net_npc_action(NetClient* c, int option, int index) {
	uint8_t data[4];
	Out o = {data, 0};
	if (option == 0) {
		p1(&o, 78);
		ple(&o, index);
	} else if (option == 1) {
		p1(&o, 3);
		plea(&o, index);
	} else if (option == 2) {
		p1(&o, 148);
		pa(&o, index);
	} else if (option == 3) {
		p1(&o, 30);
		p2(&o, index);
	} else {
		p1(&o, 218);
		ple(&o, index);
	}
	send_all(c, data, o.size);
	c->npcActionsSent++;
}

int net_player_action(NetClient* c, int option, int index) {
	static const uint8_t OPCODES[NET_PLAYER_OPTIONS] = {68, 0, 71, 180, 0, 0, 114, 175};
	if (option < 0 || option >= NET_PLAYER_OPTIONS || OPCODES[option] == 0) return 0;
	uint8_t data[4];
	Out o = {data, 0};
	p1(&o, OPCODES[option]);
	if (option == 7) pa(&o, index);
	else plea(&o, index);
	send_all(c, data, o.size);
	c->playerActionsSent++;
	return 1;
}

void net_npc_examine(NetClient* c, int type) {
	uint8_t data[4];
	Out o = {data, 0};
	p1(&o, 72);
	p2(&o, type);
	send_all(c, data, o.size);
}

// The byte orders the client uses for four-byte values.
static void p4le(Out* o, uint32_t v) { p1(o, (int)v); p1(o, (int)(v >> 8)); p1(o, (int)(v >> 16)); p1(o, (int)(v >> 24)); }
static void p4a(Out* o, uint32_t v) { p1(o, (int)(v >> 8)); p1(o, (int)v); p1(o, (int)(v >> 24)); p1(o, (int)(v >> 16)); }
static void p4b(Out* o, uint32_t v) { p1(o, (int)(v >> 16)); p1(o, (int)(v >> 24)); p1(o, (int)v); p1(o, (int)(v >> 8)); }

const NetInv* net_inventory(const NetClient* c, int id) {
	for (int i = 0; i < c->invCount; i++) if (c->invs[i].id == id) return &c->invs[i];
	return NULL;
}

void net_item_action(NetClient* c, int option, int component, int item, int slot) {
	uint8_t data[12];
	Out o = {data, 0};
	uint32_t hash = (uint32_t)component;
	if (option == 0) {
		p1(&o, 156);
		plea(&o, slot);
		pa(&o, item);
		p4le(&o, hash);
	} else if (option == 1) {
		p1(&o, 55);
		ple(&o, item);
		pa(&o, slot);
		p4a(&o, hash);
	} else if (option == 2) {
		p1(&o, 153);
		p4le(&o, hash);
		ple(&o, slot);
		ple(&o, item);
	} else if (option == 3) {
		p1(&o, 161);
		p4le(&o, hash);
		plea(&o, item);
		plea(&o, slot);
	} else {
		p1(&o, 135);
		pa(&o, item);
		pa(&o, slot);
		p4b(&o, hash);
	}
	send_all(c, data, o.size);
	c->itemActionsSent++;
}

void net_ground_action(NetClient* c, int option, int item, int worldX, int worldY) {
	uint8_t data[8];
	Out o = {data, 0};
	if (option == 2) {
		p1(&o, 66);
		ple(&o, worldX);
		p2(&o, item);
		plea(&o, worldY);
	} else if (option == 3) {
		p1(&o, 33);
		p2(&o, item);
		p2(&o, worldX);
		ple(&o, worldY);
	} else {
		return;
	}
	send_all(c, data, o.size);
	c->groundActionsSent++;
}

void net_use_item_on_ground(NetClient* c, int component, int slot, int item, int groundItem, int worldX, int worldY) {
	uint8_t data[16];
	Out o = {data, 0};
	p1(&o, 101);
	plea(&o, worldX);
	ple(&o, slot);
	ple(&o, item);
	ple(&o, groundItem);
	plea(&o, worldY);
	p4b(&o, (uint32_t)component);
	send_all(c, data, o.size);
	c->itemActionsSent++;
}

void net_move_item(NetClient* c, int component, int fromSlot, int toSlot) {
	uint8_t data[10];
	Out o = {data, 0};
	// The server treats the first slot as the item being moved and ignores the packet if that slot is empty,
	// so the item's own slot goes first. Otherwise a move into an empty slot would do nothing.
	p1(&o, 231);
	p2(&o, fromSlot);
	p4le(&o, (uint32_t)component);
	pa(&o, toSlot);
	p1(&o, 128); // not inserting: the two items swap places
	send_all(c, data, o.size);
	c->itemMovesSent++;
}

// Dropping something made by a script on another component, such as an item in the bank on a tab.
void net_drag(NetClient* c, int fromComponent, int fromSlot, int toComponent, int toSlot) {
	uint8_t data[13];
	Out o = {data, 0};
	p1(&o, 79);
	p4b(&o, (uint32_t)fromComponent);
	ple(&o, toSlot);
	p4(&o, (uint32_t)toComponent);
	ple(&o, fromSlot);
	send_all(c, data, o.size);
	c->itemMovesSent++;
}

void net_worn_action(NetClient* c, int option, int item, int slot) {
	uint8_t data[12];
	Out o = {data, 0};
	if (option == 0) {
		p1(&o, 81);
		pa(&o, slot);
		p2(&o, item);
		p2(&o, 28);
		p2(&o, 387);
	} else {
		p1(&o, 206);
		pa(&o, item);
		ple(&o, slot);
		p4le(&o, 387u << 16 | 28u);
	}
	send_all(c, data, o.size);
	c->itemActionsSent++;
}

void net_item_examine(NetClient* c, int item) {
	uint8_t data[4];
	Out o = {data, 0};
	p1(&o, 92);
	plea(&o, item);
	send_all(c, data, o.size);
}

void net_use_item_on_item(NetClient* c, int component, int usedSlot, int usedItem, int slot, int item) {
	uint8_t data[20];
	Out o = {data, 0};
	p1(&o, 27);
	p2(&o, usedSlot);
	p4le(&o, (uint32_t)component);
	ple(&o, slot);
	p4le(&o, (uint32_t)component);
	plea(&o, usedItem);
	plea(&o, item);
	send_all(c, data, o.size);
	c->itemActionsSent++;
}

void net_use_item_on_npc(NetClient* c, int component, int slot, int item, int npc) {
	uint8_t data[12];
	Out o = {data, 0};
	p1(&o, 115);
	p4b(&o, (uint32_t)component);
	ple(&o, slot);
	ple(&o, npc);
	plea(&o, item);
	send_all(c, data, o.size);
	c->itemActionsSent++;
}

void net_use_item_on_player(NetClient* c, int component, int slot, int item, int player) {
	uint8_t data[12];
	Out o = {data, 0};
	p1(&o, 248);
	plea(&o, player);
	p2(&o, item);
	p2(&o, slot);
	p4b(&o, (uint32_t)component);
	send_all(c, data, o.size);
	c->itemActionsSent++;
}

void net_use_item_on_loc(NetClient* c, int component, int slot, int item, int id, int worldX, int worldY) {
	uint8_t data[16];
	Out o = {data, 0};
	p1(&o, 134);
	pa(&o, worldX);
	p2(&o, item);
	ple(&o, worldY);
	p2(&o, slot);
	p4b(&o, (uint32_t)component);
	pa(&o, id);
	send_all(c, data, o.size);
	c->itemActionsSent++;
}

void net_continue(NetClient* c, int component) {
	net_continue_slot(c, component, 65535);
}

void net_continue_slot(NetClient* c, int component, int slot) {
	uint8_t data[7];
	Out o = {data, 0};
	uint32_t id = (uint32_t)component;
	p1(&o, OP_CONTINUE);
	p1(&o, (int)(id >> 8));
	p1(&o, (int)id);
	p1(&o, (int)(id >> 24));
	p1(&o, (int)(id >> 16));
	ple(&o, slot);
	send_all(c, data, o.size);
	c->continuesSent++;
}

void net_component_op(NetClient* c, int component, int op, int slot) {
	static const uint8_t OPS[10] = {155, 196, 124, 199, 234, 168, 166, 64, 53, 9};
	if (op >= 0 && op < 10) net_if_option(c, OPS[op], (int)((uint32_t)component >> 16), component & 0xFFFF, slot);
}

// The original gives each of these its own byte order.
void net_slot_op(NetClient* c, int component, int op, int slot, int item) {
	static const uint8_t OPS[5] = {81, 206, 154, 85, 6};
	uint8_t data[9];
	Out o = {data, 0};
	uint32_t id = (uint32_t)component;
	if (op < 0 || op > 4) return;
	p1(&o, OPS[op]);
	if (op == 0) {
		pa(&o, slot);
		p2(&o, item);
		p2(&o, (int)(id & 0xFFFF)); // as the server reads it
		p2(&o, (int)(id >> 16));
	} else if (op == 1) {
		pa(&o, item);
		ple(&o, slot);
		ple(&o, (int)(id & 0xFFFF));
		ple(&o, (int)(id >> 16));
	} else if (op == 4) {
		p4(&o, id);
		pa(&o, slot);
		ple(&o, item);
	} else {
		if (op == 2) ple(&o, slot);
		p1(&o, (int)(id >> 8));
		p1(&o, (int)id);
		p1(&o, (int)(id >> 24));
		p1(&o, (int)(id >> 16));
		if (op == 3) {
			p2(&o, slot);
			pa(&o, item);
		} else {
			p1(&o, item + 128);
			p1(&o, item >> 8);
		}
	}
	send_all(c, data, o.size);
	c->buttonsSent++;
}

int net_component_access(const NetClient* c, int component, int child, uint32_t* events) {
	for (int i = 0; i < c->accessCount; i++) {
		const NetAccess* a = &c->access[i];
		if (a->id != component || child < a->from || child > a->to) continue;
		*events = a->events;
		return 1;
	}
	return 0;
}

void net_forget_interface(NetClient* c, int id) {
	for (int i = 0; i < c->textCount; i++) if (c->texts[i].id >> 16 == id) c->texts[i--] = c->texts[--c->textCount];
	for (int i = 0; i < c->hideCount; i++) if (c->hides[i].id >> 16 == id) c->hides[i--] = c->hides[--c->hideCount];
	for (int i = 0; i < c->placeCount; i++) if (c->places[i].id >> 16 == id) c->places[i--] = c->places[--c->placeCount];
	for (int i = 0; i < c->pictureCount; i++) if (c->pictures[i].id >> 16 == id) c->pictures[i--] = c->pictures[--c->pictureCount];
	for (int i = 0; i < c->accessCount; i++) if (c->access[i].id >> 16 == id) c->access[i--] = c->access[--c->accessCount];
}

// A spell is not a component made by a script, so its slot is always this.
#define SPELL_SLOT 65535

void net_spell_on_npc(NetClient* c, int spell, int index) {
	uint8_t data[9];
	Out o = {data, 0};
	p1(&o, 239);
	p4le(&o, (uint32_t)spell);
	pa(&o, SPELL_SLOT);
	plea(&o, index);
	send_all(c, data, o.size);
	c->spellsSent++;
}

void net_spell_on_player(NetClient* c, int spell, int index) {
	uint8_t data[9];
	Out o = {data, 0};
	p1(&o, 195);
	pa(&o, SPELL_SLOT);
	p4le(&o, (uint32_t)spell);
	plea(&o, index);
	send_all(c, data, o.size);
	c->spellsSent++;
}

void net_spell_on_item(NetClient* c, int spell, int component, int slot, int item) {
	uint8_t data[15];
	Out o = {data, 0};
	p1(&o, 253);
	p4le(&o, (uint32_t)spell);
	plea(&o, slot);
	p4le(&o, (uint32_t)component);
	pa(&o, item);
	ple(&o, SPELL_SLOT);
	send_all(c, data, o.size);
	c->spellsSent++;
}

void net_spell_on_ground(NetClient* c, int spell, int item, int worldX, int worldY) {
	uint8_t data[13];
	Out o = {data, 0};
	p1(&o, 73);
	p4a(&o, (uint32_t)spell);
	p2(&o, worldY);
	plea(&o, item);
	plea(&o, worldX);
	ple(&o, SPELL_SLOT);
	send_all(c, data, o.size);
	c->spellsSent++;
}

void net_spell_on_loc(NetClient* c, int spell, int id, int worldX, int worldY) {
	uint8_t data[15];
	Out o = {data, 0};
	p1(&o, 233);
	plea(&o, worldY);
	pa(&o, worldX);
	plea(&o, SPELL_SLOT);
	p4a(&o, (uint32_t)spell);
	pa(&o, id);
	send_all(c, data, o.size);
	c->spellsSent++;
}

uint64_t net_name_key(const char* name) {
	return encode37(name);
}

void net_name_from_key(uint64_t key, char* out, size_t size) {
	static const char LETTERS[] = "_abcdefghijklmnopqrstuvwxyz0123456789";
	char reversed[16];
	int n = 0;
	while (key != 0 && n < 15) {
		reversed[n++] = LETTERS[key % 37];
		key /= 37;
	}
	size_t at = 0;
	int capital = 1;
	while (n > 0 && at + 1 < size) {
		char letter = reversed[--n];
		if (letter == '_') {
			out[at++] = ' ';
			capital = 1;
			continue;
		}
		out[at++] = capital && letter >= 'a' && letter <= 'z' ? (char)(letter - 32) : letter;
		capital = 0;
	}
	out[at] = 0;
}

static void send_name(NetClient* c, int opcode, uint64_t key) {
	uint8_t data[9];
	Out o = {data, 0};
	p1(&o, opcode);
	p8(&o, key);
	send_all(c, data, o.size);
	c->socialSent++;
	c->socialVersion++;
}

static int name_refused(const NetClient* c, uint64_t key, int friendList) {
	if (key == 0) return 4;
	for (int i = 0; i < c->friendCount; i++) if (c->friends[i].key == key) return friendList ? 2 : 3;
	for (int i = 0; i < c->ignoreCount; i++) if (c->ignores[i] == key) return friendList ? 3 : 2;
	return key == c->selfKey ? 4 : 0;
}

// Says in the chat why a name was not added, as the original does.
static int name_answer(NetClient* c, uint64_t key, int friendList, int refused) {
	char name[16], line[NET_CHAT_TEXT];
	net_name_from_key(key, name, sizeof(name));
	const char* list = friendList ? "friend" : "ignore";
	if (refused == 1 && friendList) snprintf(line, sizeof(line), "Your friend list is full. Max of 100 for free users, and 200 for members.");
	else if (refused == 1) snprintf(line, sizeof(line), "Your ignore list is full. Max of 100 users.");
	else if (refused == 2) snprintf(line, sizeof(line), "%s is already on your %s list.", name, list);
	else if (refused == 3) snprintf(line, sizeof(line), "Please remove %s from your %s list first.", name, friendList ? "ignore" : "friend");
	else snprintf(line, sizeof(line), "You can't add yourself to your own %s list.", list);
	if (key != 0) add_chat(c, NET_CHAT_GAME, "", line);
	return refused;
}

int net_add_friend(NetClient* c, uint64_t key) {
	int refused = c->friendCount >= (c->playerMember ? NET_MAX_FRIENDS : 100) ? 1 : name_refused(c, key, 1);
	if (refused) return name_answer(c, key, 1, refused);
	NetFriend* f = &c->friends[c->friendCount++];
	memset(f, 0, sizeof(*f));
	f->key = key;
	send_name(c, OP_FRIEND_ADD, key);
	return 0;
}

int net_add_ignore(NetClient* c, uint64_t key) {
	int refused = c->ignoreCount >= NET_MAX_IGNORES ? 1 : name_refused(c, key, 0);
	if (refused) return name_answer(c, key, 0, refused);
	c->ignores[c->ignoreCount++] = key;
	send_name(c, OP_IGNORE_ADD, key);
	return 0;
}

void net_del_friend(NetClient* c, uint64_t key) {
	for (int i = 0; i < c->friendCount; i++) {
		if (c->friends[i].key != key) continue;
		memmove(&c->friends[i], &c->friends[i + 1], sizeof(NetFriend) * (size_t)(c->friendCount - i - 1));
		c->friendCount--;
		send_name(c, OP_FRIEND_DEL, key);
		return;
	}
}

void net_del_ignore(NetClient* c, uint64_t key) {
	for (int i = 0; i < c->ignoreCount; i++) {
		if (c->ignores[i] != key) continue;
		memmove(&c->ignores[i], &c->ignores[i + 1], sizeof(uint64_t) * (size_t)(c->ignoreCount - i - 1));
		c->ignoreCount--;
		send_name(c, OP_IGNORE_DEL, key);
		return;
	}
}

// The packed message: its length, then the text.
static void put_packed(Out* o, const char* text) {
	static uint8_t packed[MAX_CHAT_BYTES];
	int length = (int)strlen(text);
	if (length > 80) length = 80;
	if (length < 128) p1(o, length);
	else p2(o, length + 32768);
	int size = huffman_encode((const uint8_t*)text, length, packed, MAX_CHAT_BYTES);
	for (int i = 0; i < size; i++) p1(o, packed[i]);
}

void net_chat_public(NetClient* c, const char* text, int colour, int effect) {
	uint8_t data[MAX_CHAT_BYTES + 16];
	Out o = {data, 0};
	p1(&o, OP_PUBLIC_CHAT);
	p1(&o, 0);
	p1(&o, colour);
	p1(&o, effect);
	put_packed(&o, text);
	data[1] = (uint8_t)(o.size - 2);
	send_all(c, data, o.size);
	c->chatSent++;
}

void net_chat_private(NetClient* c, uint64_t key, const char* text) {
	uint8_t data[MAX_CHAT_BYTES + 16];
	Out o = {data, 0};
	p1(&o, OP_PRIVATE_CHAT);
	p1(&o, 0);
	p8(&o, key);
	put_packed(&o, text);
	data[1] = (uint8_t)(o.size - 2);
	send_all(c, data, o.size);
	c->chatSent++;
}

void net_set_filters(NetClient* c, int publicFilter, int privateFilter, int tradeFilter) {
	uint8_t data[4] = {OP_SET_FILTERS, (uint8_t)publicFilter, (uint8_t)privateFilter, (uint8_t)tradeFilter};
	c->publicFilter = publicFilter;
	c->privateFilter = privateFilter;
	c->tradeFilter = tradeFilter;
	c->filterVersion++;
	send_all(c, data, sizeof(data));
}

// The player counts as their own friend here, as in the original.
static int friendly(const NetClient* c, const char* who) {
	uint64_t key = net_name_key(who);
	if (key == c->selfKey) return 1;
	for (int i = 0; i < c->friendCount; i++) if (c->friends[i].key == key) return 1;
	return 0;
}

int net_chat_shown(const NetClient* c, const NetChat* line) {
	if (line->kind == NET_CHAT_LOGIN) return c->privateFilter < NET_FILTER_OFF;
	int filter = line->kind == NET_CHAT_PUBLIC ? c->publicFilter : line->kind == NET_CHAT_FROM || line->kind == NET_CHAT_TO ? c->privateFilter : line->kind == NET_CHAT_TRADE || line->kind == NET_CHAT_DUEL || line->kind == NET_CHAT_CLAN_WAR ? c->tradeFilter : NET_FILTER_ON;
	if (filter == NET_FILTER_ON) return 1;
	return filter == NET_FILTER_FRIENDS && (line->kind == NET_CHAT_TO || friendly(c, line->who));
}

int net_overhead_shown(const NetClient* c, const char* who) {
	return c->publicFilter == NET_FILTER_ON || c->publicFilter == NET_FILTER_HIDE || (c->publicFilter == NET_FILTER_FRIENDS && friendly(c, who));
}

void net_report(NetClient* c, uint64_t key, int rule, int mute) {
	uint8_t data[11];
	Out o = {data, 0};
	p1(&o, OP_REPORT);
	p8(&o, key);
	p1(&o, rule - 1);
	p1(&o, mute);
	send_all(c, data, o.size);
}

void net_idle(NetClient* c) {
	uint8_t data = OP_IDLE;
	send_all(c, &data, 1);
}

void net_clan_join(NetClient* c, uint64_t owner) {
	uint8_t data[9];
	Out o = {data, 0};
	p1(&o, OP_CLAN_JOIN);
	p8(&o, owner);
	send_all(c, data, o.size);
	c->chatSent++;
}

void net_clan_kick(NetClient* c, uint64_t key) {
	send_name(c, OP_CLAN_KICK, key);
}

void net_friend_rank(NetClient* c, uint64_t key, int rank) {
	uint8_t data[10];
	Out o = {data, 0};
	p1(&o, OP_FRIEND_RANK);
	p1(&o, rank + 128);
	p8(&o, key);
	send_all(c, data, o.size);
	for (int i = 0; i < c->friendCount; i++) if (c->friends[i].key == key) c->friends[i].rank = rank;
	c->socialSent++;
	c->socialVersion++;
}

int net_clan_rank(const NetClient* c) {
	for (int i = 0; c->clanName && i < c->clanCount; i++) if (c->clan[i].key == c->selfKey) return c->clan[i].rank;
	return -1;
}

void net_quick_chat(NetClient* c, int toClan, int phrase, const int* values, int count) {
	uint8_t data[32];
	Out o = {data, 0};
	if (count > 8) count = 8;
	p1(&o, OP_QUICK_CHAT);
	p1(&o, 3 + count * 2);
	p1(&o, toClan ? 1 : 0);
	p2(&o, phrase);
	for (int i = 0; i < count; i++) p2(&o, values[i]);
	send_all(c, data, o.size);
	c->chatSent++;
}

int net_reboot_seconds(const NetClient* c) {
	long left = c->rebooting ? c->rebootAt - c->nowMs : 0;
	return left > 0 ? (int)(left / 1000) : 0;
}

void net_if_option(NetClient* c, int opcode, int interfaceId, int button, int slot) {
	uint8_t data[7];
	Out o = {data, 0};
	p1(&o, opcode);
	p4(&o, (uint32_t)interfaceId << 16 | (uint32_t)button);
	p2(&o, slot);
	send_all(c, data, o.size);
	c->buttonsSent++;
}

void net_song_ended(NetClient* c, int song) {
	uint8_t data[5];
	Out o = {data, 0};
	p1(&o, OP_SONG_ENDED);
	p4(&o, (uint32_t)song);
	send_all(c, data, o.size);
	c->songsEnded++;
}

void net_answer_number(NetClient* c, int value) {
	uint8_t data[5];
	Out o = {data, 0};
	p1(&o, OP_ANSWER_NUMBER);
	p4(&o, (uint32_t)value);
	send_all(c, data, o.size);
}

void net_answer_name(NetClient* c, uint64_t key) {
	uint8_t data[9];
	Out o = {data, 0};
	p1(&o, OP_ANSWER_NAME);
	p8(&o, key);
	send_all(c, data, o.size);
}

void net_answer_text(NetClient* c, const char* text) {
	uint8_t data[100];
	Out o = {data, 0};
	p1(&o, OP_ANSWER_TEXT);
	p1(&o, (int)strlen(text) + 1);
	pstr(&o, text);
	send_all(c, data, o.size);
}

void net_answer_item(NetClient* c, int item) {
	uint8_t data[3];
	Out o = {data, 0};
	p1(&o, OP_ANSWER_ITEM);
	p2(&o, item);
	send_all(c, data, o.size);
}

void net_close_modal(NetClient* c) {
	uint8_t data[1] = {OP_CLOSE_MODAL};
	send_all(c, data, 1);
	c->buttonsSent++;
	// The original takes these away at once. The server does not always say so itself, for the house's options for example.
	for (int i = c->subCount - 1; i >= 0; i--) {
		if (i >= c->subCount || c->subs[i].walkable) continue;
		NetSub closed = c->subs[i];
		c->subs[i] = c->subs[--c->subCount];
		if (c->onClosed) c->onClosed(closed.parent, closed.id);
	}
}

int net_interface_is_open(const NetClient* c, int id) {
	for (int i = 0; i < c->subCount; i++) if (c->subs[i].id == id) return 1;
	return 0;
}

int net_open_interface(const NetClient* c, int parent) {
	for (int i = 0; i < c->subCount; i++) if (c->subs[i].parent == parent) return c->subs[i].id;
	return -1;
}

const char* net_component_text(const NetClient* c, int component) {
	for (int i = 0; i < c->textCount; i++) if (c->texts[i].id == component) return c->texts[i].text;
	return NULL;
}

int net_component_hidden(const NetClient* c, int component) {
	for (int i = 0; i < c->hideCount; i++) if (c->hides[i].id == component) return c->hides[i].hidden;
	return -1;
}

void net_button_slot(NetClient* c, int interfaceId, int button, int slot) {
	uint8_t data[7];
	Out o = {data, 0};
	p1(&o, OP_BUTTON);
	p4(&o, (uint32_t)interfaceId << 16 | (uint32_t)button);
	p2(&o, slot);
	send_all(c, data, o.size);
	c->buttonsSent++;
}

const NetPicture* net_component_picture(const NetClient* c, int component) {
	for (int i = 0; i < c->pictureCount; i++) if (c->pictures[i].id == component && c->pictures[i].kind) return &c->pictures[i];
	return NULL;
}

void net_button(NetClient* c, int interfaceId, int button) {
	net_button_slot(c, interfaceId, button, 65535); // not a component made by a script
}

void net_button_second(NetClient* c, int interfaceId, int button) {
	uint8_t data[7];
	Out o = {data, 0};
	p1(&o, OP_BUTTON_SECOND);
	p4(&o, (uint32_t)interfaceId << 16 | (uint32_t)button);
	p2(&o, 65535);
	send_all(c, data, o.size);
	c->buttonsSent++;
}

void net_if_button(NetClient* c, int interfaceId, int button) {
	uint8_t data[5];
	Out o = {data, 0};
	p1(&o, OP_IF_BUTTON);
	p4(&o, (uint32_t)interfaceId << 16 | (uint32_t)button);
	send_all(c, data, o.size);
	c->buttonsSent++;
}

void net_play(NetClient* c) {
	net_button(c, 378, 140);
	c->inLobby = 0;
}

void net_command(NetClient* c, const char* command) {
	uint8_t data[300];
	Out o = {data, 0};
	p1(&o, OP_CHEAT);
	p1(&o, (int)strlen(command) + 1);
	pstr(&o, command);
	send_all(c, data, o.size);
}

void net_say(NetClient* c, const char* text) {
	add_chat(c, NET_CHAT_GAME, "", text);
	snprintf(c->lastMessage, sizeof(c->lastMessage), "%s", text);
}

int net_on_tutorial_island(const NetClient* c) {
	int x = net_world_x(c), y = net_world_y(c);
	if (x >= 3072 && x <= 3118 && y >= 9492 && y <= 9535) return 1; // the caves under it
	return x >= 3053 && x <= 3156 && y >= 3056 && y <= 3136 && !(x >= 3139 && y <= 3062);
}

int net_world_x(const NetClient* c) {
	return (c->zoneX - 6) * 8 + c->localX;
}

int net_world_y(const NetClient* c) {
	return (c->zoneY - 6) * 8 + c->localY;
}
