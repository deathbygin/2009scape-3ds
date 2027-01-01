// Tile Highlight: a square round the tile someone stands on, around the one the player is walking to, and around tiles the
// player has marked, which are kept on the SD card. Each has its own colour, and its inside can be shaded too.
//
// They lie on the ground, before anyone is drawn, so whoever stands on one covers it. The tile of someone is where the server
// has them, which is a little ahead of where they are seen walking. All of them together are one draw.

#define TILE_MARKS 1000        // kept in all
#define TILE_MARKS_SHOWN 200   // the nearest, of those
#define TILE_FAR 2048          // squares of the distance in tiles that are told apart, past any view distance
#define TILE_TEXT 16           // letters
#define TILE_TEXTS_SHOWN 8
#define TILE_TEXT_ROOM 2500    // of the overlay, at the most
#define TILE_QUADS 1600        // a tile has up to four for its edges and one for its inside
#define TILE_QUADS_OWN 10      // kept for the player's own tile and the one walked to
#define TILE_SQUARES 256       // of people, told apart
#define TILE_BIAS 0.4f         // tiles towards the eye, as for the soft shadows
#define TILE_MARKS_FILE AUTOTEST_DIR "tiles.txt"
#define TILE_FILE_ROOM 16384
#define TILE_MARKS_NEW AUTOTEST_DIR "tiles_new.txt"

enum { TILE_OWN, TILE_TARGET, TILE_NPC, TILE_ENEMY, TILE_PLAYER, TILE_MARK, TILE_GROUPS };
static const u8 TILE_USUAL[TILE_GROUPS] = {6, 8, 0, 2, 5, 7}; // light blue, white, yellow, red, blue and green
static const u8 TILE_SHADES[4] = {0, 60, 130, 255}; // how solid the inside is

typedef struct {
	u16 x, y; // in the world
	u8 plane, colour, inside;
	char text[TILE_TEXT + 1];
} TileMark;

static TileMark* tileMarks = NULL; // only as big as it has to be
static int tileMarkCount = 0, tileMarkRoom = 0;
static long tileVersion = 1; // goes up with every change to them

static struct { s16 mark; u8 x, y; } tileNear[TILE_MARKS_SHOWN]; // those near the player, the nearest first
static int tileNearCount = 0;
static u8 *tileCorners = NULL, *tileOut;
static u16* tileOrder = NULL;
static int tileQuads = 0, tileQuadsMost = 0, tileTextVerts = 0, tileTextsShown = 0;
static struct { u8 x, y, size, group; } tileSquares[TILE_SQUARES];
static int tileSquareCount = 0;
static int tileShown[TILE_GROUPS]; // for the self-test

static int tileColour(int group) {
	int chosen = prefs[PREF_TILE_COLOUR + group];
	return chosen > 0 && chosen <= OUTLINE_COLOURS ? chosen - 1 : TILE_USUAL[group];
}

static void tilesInit(void) {
	tileCorners = linearAlloc(TILE_QUADS * 4 * VERT_SIZE);
	tileOrder = linearAlloc(TILE_QUADS * 6 * 2);
	if (!tileCorners || !tileOrder) return;
	static const u8 ORDER[6] = {0, 1, 2, 0, 2, 3};
	for (int i = 0; i < TILE_QUADS * 6; i++) tileOrder[i] = (u16)(i / 6 * 4 + ORDER[i % 6]);
	GSPGPU_FlushDataCache(tileOrder, TILE_QUADS * 6 * 2);
}

// ---- the marked ones ----

static int tileMarkFind(int x, int y, int plane) {
	for (int i = 0; i < tileMarkCount; i++) if (tileMarks[i].x == x && tileMarks[i].y == y && tileMarks[i].plane == plane) return i;
	return -1;
}

static TileMark* tileMarkAdd(int x, int y, int plane) {
	if (tileMarkCount == TILE_MARKS) return NULL;
	if (tileMarkCount == tileMarkRoom) {
		TileMark* more = realloc(tileMarks, sizeof(TileMark) * (size_t)(tileMarkRoom + 50));
		if (!more) return NULL;
		tileMarks = more;
		tileMarkRoom += 50;
	}
	TileMark* m = &tileMarks[tileMarkCount++];
	*m = (TileMark){.x = (u16)x, .y = (u16)y, .plane = (u8)plane, .colour = (u8)tileColour(TILE_MARK), .inside = (u8)(prefs[PREF_TILE_INSIDE + TILE_MARK] & 3)};
	tileVersion++;
	return m;
}

// A line for each: where it is, its colour, its inside and its text.
static void tileMarksLoad(void) {
	char line[96];
	FILE* f = fopen(TILE_MARKS_FILE, "r");
	if (!f) f = fopen(TILE_MARKS_NEW, "r"); // it was cut off between the two steps of saving
	if (f) setvbuf(f, NULL, _IOFBF, TILE_FILE_ROOM);
	tileMarkCount = 0;
	tileVersion++;
	while (f && fgets(line, sizeof(line), f)) {
		int x, y, plane, colour, inside, at = 0;
		if (sscanf(line, "%d %d %d %d %d%n", &x, &y, &plane, &colour, &inside, &at) < 5 || x < 0 || x > 16383 || y < 0 || y > 16383 || plane < 0 || plane > 3) continue;
		if (tileMarkFind(x, y, plane) >= 0) continue;
		TileMark* m = tileMarkAdd(x, y, plane);
		if (!m) break;
		m->colour = (u8)(colour >= 0 && colour < OUTLINE_COLOURS ? colour : TILE_USUAL[TILE_MARK]);
		m->inside = (u8)(inside & 3);
		line[strcspn(line, "\r\n")] = 0;
		if (line[at] == ' ') snprintf(m->text, sizeof(m->text), "%.*s", TILE_TEXT, line + at + 1);
	}
	if (f) fclose(f);
}

// Into another file first, so that the old one is still there should the console be turned off half way.
static void tileMarksSave(void) {
	FILE* f = fopen(TILE_MARKS_NEW, "w");
	bool good = f != NULL;
	if (f) setvbuf(f, NULL, _IOFBF, TILE_FILE_ROOM); // the card is slow with many small pieces
	for (int i = 0; i < tileMarkCount && good; i++) {
		const TileMark* m = &tileMarks[i];
		good = fprintf(f, "%d %d %d %d %d%s%s\n", m->x, m->y, m->plane, m->colour, m->inside, m->text[0] ? " " : "", m->text) > 0;
	}
	if (f && fclose(f) != 0) good = false;
	if (!good) {
		net_say(&net, "Your marked tiles could not be saved to the SD card.");
		return;
	}
	remove(TILE_MARKS_FILE);
	rename(TILE_MARKS_NEW, TILE_MARKS_FILE);
}

static void tileMarksClear(void) {
	tileMarkCount = 0;
	tileVersion++;
	tileMarksSave();
}

static void tileUnmark(int x, int y, int plane) {
	int at = tileMarkFind(x, y, plane);
	if (at < 0) return;
	tileMarks[at] = tileMarks[--tileMarkCount];
	tileVersion++;
	tileMarksSave();
}

// The tile of the world that one of the scene is. A private area is made of copies, and there it is the one that was copied, so
// that a mark is still right the next time, wherever the server puts the area then.
static bool tileOfWorld(int x, int y, int* worldX, int* worldY, int* plane) {
	*plane = net.plane & 3;
	*worldX = (net.zoneX - 6) * 8 + x;
	*worldY = (net.zoneY - 6) * 8 + y;
	if (x < 0 || y < 0 || x >= SCENE_SIZE || y >= SCENE_SIZE) return false;
	if (!net.inPieces) return true;
	const int piece = net.pieces[*plane][x >> 3][y >> 3], turn = piece >> 1 & 3;
	if (piece < 0) return false;
	x &= 7;
	y &= 7;
	*worldX = (piece >> 14 & 0x3FF) * 8 + (turn == 0 ? x : turn == 1 ? 7 - y : turn == 2 ? 7 - x : y);
	*worldY = (piece >> 3 & 0x7FF) * 8 + (turn == 0 ? y : turn == 1 ? x : turn == 2 ? 7 - y : 7 - x);
	*plane = piece >> 24 & 3;
	return true;
}

static struct { s16 mark; u16 far; u8 x, y; } tileFound[TILE_MARKS]; // all that are within view
static int tileFoundCount;

static void tileNearAdd(int mark, int x, int y) {
	const int dx = x - net.localX, dy = y - net.localY, far = dx * dx + dy * dy, reach = RADII[radiusIndex] + 1;
	if (x < 0 || y < 0 || x >= SCENE_SIZE || y >= SCENE_SIZE || far > reach * reach || far >= TILE_FAR || tileFoundCount == TILE_MARKS) return;
	tileFound[tileFoundCount].mark = (s16)mark;
	tileFound[tileFoundCount].far = (u16)far;
	tileFound[tileFoundCount].x = (u8)x;
	tileFound[tileFoundCount++].y = (u8)y;
}

// Puts the nearest in order, by counting how many there are at each distance.
static void tileNearSort(void) {
	static u16 from[TILE_FAR + 1];
	memset(from, 0, sizeof(from));
	for (int i = 0; i < tileFoundCount; i++) from[tileFound[i].far + 1]++;
	for (int i = 0; i < TILE_FAR; i++) from[i + 1] = (u16)(from[i + 1] + from[i]);
	for (int i = 0; i < tileFoundCount; i++) {
		const int at = from[tileFound[i].far]++;
		if (at >= TILE_MARKS_SHOWN) continue;
		tileNear[at].mark = tileFound[i].mark;
		tileNear[at].x = tileFound[i].x;
		tileNear[at].y = tileFound[i].y;
	}
	tileNearCount = tileFoundCount < TILE_MARKS_SHOWN ? tileFoundCount : TILE_MARKS_SHOWN;
}

// Only when the player has moved or something about them has changed.
static void tileNearUpdate(void) {
	static long seen[9];
	long pieces = 0;
	if (net.inPieces) for (int i = 0; i < 13 * 13; i++) pieces = pieces * 31 + net.pieces[net.plane & 3][i / 13][i % 13];
	const long now[9] = {tileVersion, net.localX, net.localY, net.plane, net.zoneX, net.zoneY, net.inPieces, pieces, radiusIndex};
	if (memcmp(seen, now, sizeof(seen)) == 0) return;
	memcpy(seen, now, sizeof(seen));
	tileNearCount = tileFoundCount = 0;
	if (!tileMarkCount) return;
	if (!net.inPieces) {
		for (int i = 0; i < tileMarkCount; i++) if (tileMarks[i].plane == (net.plane & 3)) tileNearAdd(i, tileMarks[i].x - (net.zoneX - 6) * 8, tileMarks[i].y - (net.zoneY - 6) * 8);
		tileNearSort();
		return;
	}
	const int reach = RADII[radiusIndex] + 9;
	for (int zone = 0; zone < 13 * 13; zone++) {
		const int left = zone / 13 * 8, low = zone % 13 * 8, piece = net.pieces[net.plane & 3][zone / 13][zone % 13], turn = piece >> 1 & 3;
		if (piece < 0 || abs(left - net.localX) > reach || abs(low - net.localY) > reach) continue;
		for (int i = 0; i < tileMarkCount; i++) {
			const TileMark* m = &tileMarks[i];
			if (m->x >> 3 != (piece >> 14 & 0x3FF) || m->y >> 3 != (piece >> 3 & 0x7FF) || m->plane != (piece >> 24 & 3)) continue;
			const int x = m->x & 7, y = m->y & 7;
			tileNearAdd(i, left + (turn == 0 ? x : turn == 1 ? y : turn == 2 ? 7 - x : 7 - y), low + (turn == 0 ? y : turn == 1 ? 7 - x : turn == 2 ? 7 - y : x));
		}
	}
	tileNearSort();
}

// ---- the list of actions ----

static bool tilesInMenu(void) {
	return prefs[PREF_TILES] && !prefs[PREF_TILE_NO_MENU];
}

static void addTileMarks(int x, int y) {
	int worldX, worldY, plane;
	if (!tilesInMenu() || !tileOfWorld(x, y, &worldX, &worldY, &plane)) return;
	const int at = worldX << 14 | worldY; // the scene may move on while the list is open
	if (tileMarkFind(worldX, worldY, plane) < 0) {
		addEntry(ENTRY_TILE_MARK, at, plane, 0, 0, "Mark Tile", "");
		return;
	}
	addEntry(ENTRY_TILE_EDIT, at, plane, 0, 0, "Edit Tile", "");
	addEntry(ENTRY_TILE_UNMARK, at, plane, 0, 0, "Unmark Tile", "");
}

static void tileEditOpen(int x, int y, int plane); // in tilepage.inc

static bool runTileMark(const MenuEntry* e) {
	const int x = e->object >> 14, y = e->object & 16383;
	if (e->kind == ENTRY_TILE_EDIT) tileEditOpen(x, y, e->option);
	else if (e->kind == ENTRY_TILE_UNMARK) tileUnmark(x, y, e->option);
	else if (e->kind == ENTRY_TILE_MARK) {
		if (tileMarkFind(x, y, e->option) >= 0) return true;
		if (tileMarkAdd(x, y, e->option)) tileMarksSave();
		else net_say(&net, "You can't mark any more tiles. Unmark one first.");
	} else return false;
	return true;
}

// ---- drawing them ----

// The corners of a tile, in the units of the game and from its south-west round by the south-east. They are those of the tile
// itself, since the one beside it may be on a bridge.
typedef struct { int x, y; float h[4]; } TileGround;

static bool tileGround(int x, int y, TileGround* out) {
	const int tx = x + mapShiftX, ty = y + mapShiftY;
	if (tx < 0 || ty < 0 || tx >= SCENE_SIZE || ty >= SCENE_SIZE) return false;
	const int level = levelUnderfoot(net.plane, tx, ty);
	const int32_t (*h)[105] = sceneHeights[level];
	const float rug = scene.terrain.footing[level][tx][ty];
	*out = (TileGround){x, y, {h[tx][ty] - rug, h[tx + 1][ty] - rug, h[tx + 1][ty + 1] - rug, h[tx][ty + 1] - rug}};
	return true;
}

// The ground is two flat halves, which meet in a line from the south-east to the north-west.
static void tilePoint(const TileGround* t, float east, float north, u32 colour) {
	const float* h = t->h;
	float high = east + north <= 1 ? h[0] + east * (h[1] - h[0]) + north * (h[3] - h[0]) : h[2] + (1 - east) * (h[3] - h[2]) + (1 - north) * (h[1] - h[2]);
	s16 p[4] = {(s16)lrintf((t->x + east) * 128.0f), (s16)lrintf(high), (s16)lrintf((t->y + north) * 128.0f), 0};
	memcpy(tileOut, p, 8);
	memcpy(tileOut + 8, &colour, 4);
	tileOut += VERT_SIZE;
}

// A point that is along one of the sides and then in from it. They go round: south, east, north and west.
static void tileSidePoint(const TileGround* t, int side, float along, float in, u32 colour) {
	if (side == 0) tilePoint(t, along, in, colour);
	else if (side == 1) tilePoint(t, 1 - in, along, colour);
	else if (side == 2) tilePoint(t, 1 - along, 1 - in, colour);
	else tilePoint(t, in, 1 - along, colour);
}

static float tileLimit; // how far away they are still drawn

// A square of size by size tiles from its south-west. Where there is no room for the whole of it, there is none.
static bool putTile(int x, int y, int size, int rgbAt, int inside, int room) {
	static const float PIXELS[3] = {2.0f, 3.5f, 1.2f};
	const float half = size * 0.5f, midX = x + half, midY = y + half, dx = midX - targetX, dz = -midY - targetZ;
	const int quads = size * 4 + (inside ? size * size : 0);
	if (dx * dx + dz * dz > (tileLimit + half) * (tileLimit + half)) return false;
	const float high = groundHeight(net.plane, midX, midY);
	if (!sphereVisible(midX, high, -midY, size * 0.75f + 0.3f)) return false;
	if (tileQuads + quads > TILE_QUADS - room) return false;
	// A line is as wide on the screen near and far, and whichever way it goes.
	float depth = (midX - viewTest.eyeX) * viewTest.fX + (high - viewTest.eyeY) * viewTest.fY + (-midY - viewTest.eyeZ) * viewTest.fZ;
	float wide = PIXELS[prefs[PREF_TILE_WIDTH] % 3] * 2.0f * fmaxf(depth, 1.0f) * viewTest.tanV / 240.0f;
	float across[2] = {wide / fmaxf(hypotf(viewTest.rZ, viewTest.uZ), 0.2f), wide / fmaxf(hypotf(viewTest.rX, viewTest.uX), 0.2f)}; // of those to the east, and to the north
	for (int i = 0; i < 2; i++) across[i] = across[i] < 0.02f ? 0.02f : across[i] > 0.3f ? 0.3f : across[i];
	const u32 rgb = OUTLINE_RGB[rgbAt], colour = (rgb >> 16 & 255) | (rgb & 0xFF00) | (rgb & 255) << 16;
	const u32 line = colour | 0xFF000000u, shade = colour | (u32)TILE_SHADES[inside] << 24;
	TileGround t;
	if (inside) for (int i = 0; i < size * size; i++) {
		if (!tileGround(x + i % size, y + i / size, &t)) continue;
		tilePoint(&t, 1, 0, shade);
		tilePoint(&t, 1, 1, shade);
		tilePoint(&t, 0, 1, shade);
		tilePoint(&t, 0, 0, shade);
		tileQuads++;
	}
	for (int side = 0; side < 4; side++) for (int i = 0; i < size; i++) {
		const int tx = side == 0 ? i : side == 1 ? size - 1 : side == 2 ? size - 1 - i : 0, ty = side == 0 ? 0 : side == 1 ? i : side == 2 ? size - 1 : size - 1 - i;
		if (!tileGround(x + tx, y + ty, &t)) continue;
		const float in = across[side & 1], corner = across[!(side & 1)];
		tileSidePoint(&t, side, 0, 0, line);
		tileSidePoint(&t, side, 1, 0, line);
		tileSidePoint(&t, side, i == size - 1 ? 1 - corner : 1, in, line);
		tileSidePoint(&t, side, i == 0 ? corner : 0, in, line);
		tileQuads++;
	}
	return true;
}

// Those who share a tile have one square.
static void putTileOf(int group, int x, int y, int size, int room) {
	if (size < 1) size = 1;
	if (x < 0 || y < 0 || x >= SCENE_SIZE || y >= SCENE_SIZE) return;
	for (int i = 0; i < tileSquareCount; i++) if (tileSquares[i].x == x && tileSquares[i].y == y && tileSquares[i].size == size && tileSquares[i].group == group) return;
	if (!putTile(x, y, size, tileColour(group), prefs[PREF_TILE_INSIDE + group] & 3, room)) return;
	tileShown[group]++;
	if (tileSquareCount == TILE_SQUARES) return;
	tileSquares[tileSquareCount].x = (u8)x;
	tileSquares[tileSquareCount].y = (u8)y;
	tileSquares[tileSquareCount].size = (u8)size;
	tileSquares[tileSquareCount++].group = (u8)group;
}

static void putTilesOfNpcs(int group) {
	if (prefs[PREF_TILE_NO_OWN + group]) return;
	for (int i = 0; i < net.npcCount; i++) {
		const NetNpc* n = &net.npcs[i];
		const NpcDef* d = n->placed && npcHere(n->type) ? npcShown(n->type) : NULL;
		if (d && d->interactive && npcIsEnemy(d) == (group == TILE_ENEMY)) putTileOf(group, n->x, n->y, d->size, TILE_QUADS_OWN);
	}
}

// After the soft shadows and before everyone. Those put last are in front.
static void drawTiles(const C3D_Mtx* mvp, float limit) {
	tileQuads = tileSquareCount = 0;
	memset(tileShown, 0, sizeof(tileShown));
	if (!prefs[PREF_TILES] || !tileCorners || !tileOrder || commandsUsed() > CMDBUF_LIMIT) return;
	tileOut = tileCorners;
	tileLimit = limit;
	tileNearUpdate();
	for (int i = tileNearCount - 1; i >= 0; i--) {
		const TileMark* m = &tileMarks[tileNear[i].mark];
		if (putTile(tileNear[i].x, tileNear[i].y, 1, m->colour, m->inside, TILE_QUADS_OWN)) tileShown[TILE_MARK]++;
	}
	if (!prefs[PREF_TILE_NO_OWN + TILE_PLAYER]) for (int i = 0; i < net.playerCount; i++)
		if (net.players[i].placed) putTileOf(TILE_PLAYER, net.players[i].x, net.players[i].y, net.looks[net.players[i].index].size, TILE_QUADS_OWN);
	putTilesOfNpcs(TILE_NPC);
	putTilesOfNpcs(TILE_ENEMY);
	if (!selfHidden) {
		if (!prefs[PREF_TILE_NO_OWN + TILE_TARGET] && walkFlagX >= 0 && (walkFlagX != net.localX || walkFlagY != net.localY)) putTileOf(TILE_TARGET, walkFlagX, walkFlagY, 1, 0);
		if (!prefs[PREF_TILE_NO_OWN]) putTileOf(TILE_OWN, net.localX, net.localY, net.looks[NET_SELF_ID].size, 0);
	}
	if (tileQuads > tileQuadsMost) tileQuadsMost = tileQuads;
	if (!tileQuads) return;
	C3D_Mtx nearer = *mvp;
	nearer.r[2].w += depthFalls * TILE_BIAS / SKY_FAR;
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &nearer);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, tileCorners, VERT_SIZE, 2, 0x10);
	C3D_DrawElements(GPU_TRIANGLES, tileQuads * 6, C3D_UNSIGNED_SHORT, tileOrder);
	drawCalls++;
	trisSubmitted += (u32)tileQuads * 2;
	C3D_CullFace(GPU_CULL_BACK_CCW);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, mvp);
}
