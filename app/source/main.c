// 2009scape 3DS client: builds scenes from the game cache on the SD card and connects to a server.
// The game shows on one screen and the interface panel on the other. Select swaps them.
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <limits.h>
#include "vshader_shbin.h"
#include "tshader_shbin.h"
#include "gshader_shbin.h"
#include "sshader_shbin.h"
#include "oshader_shbin.h"
#include "world.h"
#include "netclient.h"
#include "minimap.h"
#include "worldmap.h"
#include "pick.h"
#include "anim.h"
#include "moving.h"
#include "roof.h"
#include "iface.h"
#include "cs2.h"
#include "screen.h"
#include "huffman.h"
#include "font.h"
#include "icon.h"
#include "sprite.h"
#include "shadow.h"
#include "ripple.h"
#include <malloc.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

// The scene builder needs CPU heap. libctru gives the rest to the GPU-accessible linear heap.
u32 __ctru_heap_size = 56 * 1024 * 1024;
#define MESH_POOL_SIZE (46u * 1024 * 1024) // at most. It gets what the rest leaves, which differs between consoles
#define MESH_POOL_LEAST (35u * 1024 * 1024) // the largest map has to fit
#define LINEAR_SPARE (96u * 1024) // for what is only asked for later
#define GUARD_SIZE 4096u // a fenced strip after each GPU pool, to catch anything running past the end

// Commands for one frame go in this buffer. When it fills, libctru silently drops what follows, including the
// end of the list, and the GPU runs on into whatever comes next and hangs the whole system. So drawing stops
// well before that: a few missing objects for one frame is far better than a hung console.
#define CMDBUF_SIZE 0x80000
#define CMDBUF_LIMIT 0.85f

// How full it is at this moment, from 0 to 1, while a frame is made. The one in citro3d only counts when a frame is split or
// ended, so in between it says how full it was some time before.
static float commandsUsed(void) {
	const u32 all = CMDBUF_SIZE / 4;
	return (float)(all - gpuCmdBufSize + gpuCmdBufOffset) / (float)all;
}

#define SKY_NEAR 0.5f // the planes of the projection, in tiles
#define SKY_FAR 90.0f
#define MAX_CHUNKS MESH_MAX_CHUNKS
#define VERT_SIZE MESH_VERTEX_SIZE
#define CLEAR_COLOR 0x87A0C0FF
#define ALIGN16(x) (((x) + 15) & ~15u)
#define DISPLAY_TRANSFER_FLAGS \
	(GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
	GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | \
	GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

typedef struct {
	u32 start, count[2];    // how much to draw: 0 = with ground decor, 1 = without
	float nomX, nomZ;       // nominal centre, used for draw distance
	float cx, cy, cz, r;    // bounding sphere, used for the view test
} Cell;

typedef struct {
	u8* verts;
	u16* indices;
	const MeshRun* runs; // the textured triangles
	u32 runCount;
	u16 seen;        // which cells are in view
	Cell cells[16];  // 2x2-tile cells in Morton order
	const MeshBoxes* boxes; // round the parts of the cells
	u32 out[16];     // which parts of each cell in view are not in view themselves
	u16 gone[16];    // which floors and tiles of each cell are left out, four bits to a floor
} Chunk;

static const char* const SCENE_NAMES[] = {"lumbridge", "varrock", "grand_exchange"};
#define SCENE_COUNT 3
static const int SCENE_TILES[SCENE_COUNT][2] = {{3222, 3218}, {3213, 3428}, {3165, 3487}};
static const int RADII[] = {15, 20, 25, 28};
#define RADIUS_COUNT 4
static const char* const MODE_NAMES[] = {"before", "after"}; // the benchmark compares drawing whole cells with leaving out what is not in view
#define MODE_COUNT 2

static Chunk chunks[MAX_CHUNKS];
static u32 chunkCount = 0;
static World world;
static Scene scene;
static Mesh mesh;
static u8* meshPool = NULL;
static u32 meshPoolSize = 0;
static char loadReport[400] = "";
#define sceneHeights scene.terrain.heights
#define MAP_TILES_PX 416
static u16* mapImage; // the scene at 4 pixels per tile, north up
static float targetX, targetZ, targetH; // view space, in tiles
static float yaw = 0.0f, pitch = 0.6f, zoom = 13.0f;
static int sceneIndex = 0, radiusIndex = 2, modeIndex = 0;
static int uLoc_mvp;
static shaderProgram_s gameProgram;
static C3D_Mtx modelScale;
static u32 trisSubmitted, trisOfMap, drawCalls;
static float cmdPeak = 0, commandsLast = 0;
static u32 drawCallsPeak = 0;
static long cmdFramesCut = 0;
static char statusLine[96] = "";
static bool noViewTest = false;
static bool wholeCells = false; // for comparisons: draws all of a cell when any of it may be in view, as before
static float viewTestScale = 1.0f; // below 1 only for the self-test negative control
static bool gameOnBottom = false, panelDirty = true, online = false, runMode = false;
static float cursorX = 200.0f, cursorY = 120.0f;
static double hudFrameMs = 0;
static long actionsSent = 0; // game actions sent to the server, one per deliberate press
static float playerViewX, playerViewZ, playerViewH;
#define MAX_PICK_OBJECTS 16384
static PickObject* pickList;
static int pickCount = 0;
typedef struct {
	u8* vertices;
	u32 vertexCount;
	int level, x, y, layer, id;
	bool moving; // a posed copy is drawn instead
	bool casts;  // and how many tiles it covers, for its shadow
	u8 width, length;
	int pieceCount;
	MeshPiece pieces[MESH_PIECES];
} DynamicObject;
#define DYNAMIC_MAX 256
static DynamicObject dynamicObjects[DYNAMIC_MAX];
static int dynamicCount = 0;
static long changesApplied = 0;
static int walkFlagX = -1, walkFlagY = -1; // local tile of the walk destination
#define WALK_SETTLED_MS 2400 // four of the server's ticks, so that setting out late does not count as standing still
static bool walkFlagBeside = false;        // it is on something, and the player only goes up to it
static NetClient net;
static C3D_RenderTarget* targetTop;
static C3D_RenderTarget* targetBottom;

static void boundsToCell(Cell* c, int minX, int maxX, int minZ, int maxZ, int minY, int maxY) {
	c->cx = (minX + maxX) / 256.0f;
	c->cz = -(minZ + maxZ) / 256.0f;
	c->cy = -(minY + maxY) / 256.0f;
	float dx = (maxX - minX) / 256.0f, dy = (maxY - minY) / 256.0f, dz = (maxZ - minZ) / 256.0f;
	c->r = sqrtf(dx * dx + dy * dy + dz * dz);
}

static bool selfTest = false; // set only while the self-test runs
static void testLog(const char* text);
static void meshHashAll(void);
static void meshHashLater(void);
static void meshHashNone(void);
static void forgetHidden(void);
static void meshMarkChanged(const void* address, size_t size);

// Milliseconds since shortly before the program started. The system's own count began in 1900 and is far too big for
// 32 bits, so half the time a stored 0, meaning never, looked like a time still to come. From here it is always past.
static u64 clockStart = 0;

static void clockBegin(void) {
	clockStart = osGetTime() - 60000;
}

static long nowMs(void) {
	return (long)(osGetTime() - clockStart);
}

static void loadingTo(const char* text, const char* note, int percent);
static bool mapVisible(void);
#include "log.inc"
#include "loader.inc"
#include "mapload.inc"
#include "camera.inc"
#include "roofs.inc"

static bool loadScene(int index) {
	int x = SCENE_TILES[index][0], y = SCENE_TILES[index][1], zoneX = x >> 3, zoneY = y >> 3;
	if (!loadZone(zoneX, zoneY, NULL, 0, NULL, x - (zoneX - 6) * 8, y - (zoneY - 6) * 8, 0, SCENE_NAMES[index])) return false;
	sceneIndex = index;
	return true;
}

static void sceneInit(void) {
	DVLB_s* dvlb = DVLB_ParseFile((u32*)vshader_shbin, vshader_shbin_size);
	shaderProgramInit(&gameProgram);
	shaderProgramSetVsh(&gameProgram, &dvlb->DVLE[0]);
	C3D_BindProgram(&gameProgram);
	uLoc_mvp = shaderInstanceGetUniformLocation(gameProgram.vertexShader, "mvp");

	C3D_AttrInfo* attr = C3D_GetAttrInfo();
	AttrInfo_Init(attr);
	AttrInfo_AddLoader(attr, 0, GPU_SHORT, 4);
	AttrInfo_AddLoader(attr, 1, GPU_UNSIGNED_BYTE, 4);

	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);

	C3D_CullFace(GPU_CULL_BACK_CCW);

	// Game space is x east, y down, z north, 128 units per tile.
	Mtx_Identity(&modelScale);
	modelScale.r[0].x = 1.0f / 128.0f;
	modelScale.r[1].y = -1.0f / 128.0f;
	modelScale.r[2].z = -1.0f / 128.0f;
}

static void setTexture(int id);
static void drawPieces(const MeshPiece* pieces, int count, const u16* indices);
static bool texturesStep(void);
static int textureNow;
static bool ripplesHeld = false; // keeps moving water and flickering lamps still, for comparisons in the self-test
static bool alphaTestHeld;
static void skipFaded(bool on);
static void updateTip(void);
static void drawPlayerMarker(void);
static void drawGameCursor(void);
static void drawNpcs(const C3D_Mtx* mvp);
static void shadowsStep(void);
static void drawShadows(void);
static void drawWater(void);
static void drawBottom(void);
static bool waterShown(void);
static float depthFalls; // the part of the depth that changes with distance
static bool dialogActive(void);
static void drawDialog(u8* fb, int width);
static void drawBag(u8* fb, int width);
static void drawWorn(u8* fb, int width);
static void drawStats(u8* fb, int width);
static void drawQuests(u8* fb, int width);
// A spell waiting for its target, chosen on the Magic tab. -1 when there is none.
static int castComponent = -1, castInterface, castMask;
static char castName[28];
static void cancelCast(void);
static void drawSummon(u8* fb, int width);
static int summonButtonAt(int px, int py, int width);
static void pressSummon(int index);
static bool renderNpcHead(int npc, u32* pixels);
static bool runCast(const void* entry);
static void drawCombat(u8* fb, int width);
static void drawSocial(u8* fb, int width);
static void drawChat(u8* fb, int width);
static void pressSocialMessage(void);
static void pressChatSay(void);
static void pressChatPrivate(void);
static void drawTextOverlay(void);
static bool headShown(void);
static bool headOnRight(void);
static void drawHead(u8* fb, int width);
static void updateHead(void);
static void resetHead(void);
static void applyPoolResets(void);
static void poseAhead(void);
static void watchTick(bool sceneReady);
static bool watchTestLost;
static void waitForGpu(void);
static void changesStep(void);
static bool gpuResting = false; // a picture has been begun, and nothing is drawn in it yet
static void movingDraw(const C3D_Mtx* mapMvp);
static bool lampsForSquare(int chunk);
static void lampsChoose(u32 mask);
static bool lampsAlike(int cell, u32 used, u32* mask);
static u32 cellLamps[16][SCENE_LEVELS];
static void lampsNone(void);
static int lampsBound; // in the shaders now
static u32 lampsMask;
static u32 lampWork = 0; // corners drawn times the lamps on each, which is what they cost the GPU. For the self-test
static void lampsForThing(int floor, float x, float y, float z, float s, float c, float size, bool still);
static void lampsUpdate(float mapX, float mapY, float radius);
static void airUpdate(float mapX, float mapY);
static void worldLightBegin(float end);
static void worldLightEnd(void);
static void worldAgain(void);
static void depthTwice(bool test, GPU_TESTFUNC how, GPU_WRITEMASK what);
static u32 skyColour(void);
static bool pageActive(void);
static bool pageIsConfirm(void);
static void pressChatRow(int y);
static void drawPage(u8* fb, int width);
static bool pressPage(int x, int y, int width);
static void pressPageCell(int x, int y, int width);
static bool openPageMenu(int x, int y, int width);
static bool pageCursorMenu(int x, int y, int width);
static bool runPage(const void* entry);
static int* pageList(int* top, int* bottom, int* total);
static void updateStore(void);
static void updatePrompt(void);
static void resetStore(void);
static void pressQuickOpen(void);
static void pressClanSetup(void);
static void pressClanKick(void);
static void pressLootShare(void);
static void pressWorldMapOpen(void);
static bool worldMapShows(void);
static bool worldMapButtons(u32 down, float mx, float my);
static bool worldMapTouchBegin(int x, int y);
static bool worldMapTouching(void);
static void handleWorldMapTouch(u32 held, touchPosition touch);
static int guideSkill = -1;
static bool guideActive(void);
static void drawGuide(u8* fb, int width);
static bool pressGuide(int x, int y, int width);
static int* guideList(int* top, int* bottom, int* total);
static void updateGuide(void);
static void resetGuide(void);
static bool journalActive(void);
static bool screenActive(void);
static bool dialogInFront(void);
static void drawScreenPage(u8* fb, int width);
static bool pressScreen(int x, int y, int width);
static bool openScreenMenu(int x, int y, int width);
static bool runScreen(const void* entry);
static bool screenTouchBegin(int x, int y);
static bool screenTouching(void);
static void handleScreenTouch(u32 held, touchPosition touch);
static void screenCursorEdge(float mx, float my);
static void showSidePanel(void);
static void updateScreens(void);
static void updateOverlays(double frameMs);
static void updateOrbs(void);
static void putOrbs(int width);
static void putPlugins(int width);
static void putStatusBar(int width);
static int barRoom(void); // what the status bar takes of the top of the game
static void putSwapButton(int width);
static void drawOverlayPicture(void);
static void putOverlays(int width, double cycles, int* at);
static void drawOverlayPart(int from, int to);
static void drawOverlayQuad(int which, int at);
static int overlaysFloor(void);
static void resetScreens(void);
static void resetEffects(void);
static const Sprite* cachedSprite(int id);
static void pressLogout(void);
static bool logoutPressed = false;
static char testFocus[16] = ""; // the automatic test runs only this part when set
static void pressSocialAdd(void);
static void pressSocialDelete(void);
static void drawGrid(u8* fb, int width);
static void drawMusic(u8* fb, int width);
static int combatButtonAt(int px, int py, int width);
static void pressCombat(int index);
static void drawJournal(u8* fb, int width);
static bool journalActive(void);
static bool pressList(int x, int y, int width);
static bool listTouchBegin(int x, int y, int width);
static bool listTouching(void);
static bool panelTipTouchBegin(int x, int y);
static bool panelTipTouching(void);
static void panelTipCancel(void);
static void handlePanelTipTouch(u32 held, touchPosition touch);
static void listTouchCancel(void);
static void handleListTouch(u32 held, touchPosition touch);
static int statsPlaceAt(int px, int py, int width);
static void pressStats(int place);
static int wornSlotAt(int px, int py, int width);
static int wornItemAt(int slot);
static void pressWorn(int slot);
static void buildWornMenu(int slot);
#define BAG_INTERFACE (149 << 16)
static int usingSlot = -1, usingItem = -1; // the item chosen with Use, waiting for what to use it on
static int bagSlotAt(int px, int py, int width);
static int bagPressSlot = -1, bagPressItem = -1; // the slot the stylus went down on
static int bagTouchX, bagTouchY, bagStartX, bagStartY;
static bool bagDragging = false;
static int bagFarSamples = 0;
#define BAG_HISTORY 4
static int bagHistoryX[BAG_HISTORY], bagHistoryY[BAG_HISTORY], bagHistoryCount = 0; // recent stylus positions, newest last
static int bagItemAt(int slot);
static void pressBag(int slot);
static void buildBagMenu(int slot);
static bool openMusicMenu(int x, int y, int width);
static void runMusic(int child, int option);
static const char* itemName(int id);
static void cancelUse(void);
static const char* itemName(int id);
static bool ensureIcon(int id, int amount);
static void drawItemIconScaled(u8* fb, int width, int id, int amount, int x, int y, int scale);
static bool renderModelPicture(int model, int yaw, u32* pixels);
static void addGroundEntries(int sx, int sy, int width, bool examine, int limit);
static const NpcDef* npcShown(int type);
static int npcModelTop(u64 key);
static int selfCombat(void);
static bool selfHidden = false; // for comparisons in the self-test

// The current camera, for testing whether a sphere can be seen.
static struct {
	float eyeX, eyeY, eyeZ, fX, fY, fZ, rX, rZ, uX, uY, uZ, tanH, tanV, kH, kV;
} viewTest;


// A stretch of a chunk's indices, held back until it is known where it ends.
static struct {
	const Chunk* chunk;
	bool bound;
	u32 start, count;
} drawRun;

static void drawRunEnd(void) {
	if (drawRun.count == 0) return;
	if (!drawRun.bound) {
		C3D_BufInfo* buf = C3D_GetBufInfo();
		BufInfo_Init(buf);
		BufInfo_Add(buf, drawRun.chunk->verts, VERT_SIZE, 2, 0x10);
		drawRun.bound = true;
	}
	C3D_DrawElements(GPU_TRIANGLES, drawRun.count, C3D_UNSIGNED_SHORT, drawRun.chunk->indices + drawRun.start);
	trisSubmitted += drawRun.count / 3;
	lampWork += drawRun.count * (u32)lampsBound;
	drawCalls++;
	drawRun.count = 0;
}

static void drawRunAdd(u32 start, u32 count) {
	if (count == 0) return;
	if (drawRun.count && drawRun.start + drawRun.count != start) drawRunEnd();
	if (drawRun.count == 0) drawRun.start = start;
	drawRun.count += count;
}

// Each chunk has its textured triangles in order of texture, then cell, then part.
static void drawTexturedMap(int stream) {
	const bool water = waterShown();
	for (u32 i = 0; i < chunkCount; i++) {
		const Chunk* c = &chunks[i];
		if (!c->seen || !c->runCount || commandsUsed() > CMDBUF_LIMIT) continue;
		drawRun.chunk = c;
		drawRun.bound = false;
		const bool lit = lampsForSquare((int)i);
		for (u32 r = 0; r < c->runCount; r++) {
			const MeshRun* run = &c->runs[r];
			if (run->texture >= MESH_WATER && water) break; // which comes last, and is drawn later
			if (!(c->seen >> run->cell & 1) || (c->gone[run->cell] >> (run->part & 15) & 1) || (c->out[run->cell] >> run->part & 1) || (stream && run->part >= MESH_CELL_PARTS / 2)) continue;
			int texture = run->texture & (MESH_WATER - 1);
			if (texture != textureNow) {
				drawRunEnd();
				setTexture(texture);
			}
			if (lit) lampsChoose(cellLamps[run->cell][run->part >> 2 & 3]);
			drawRunAdd(run->start, run->count);
		}
		drawRunEnd();
	}
	setTexture(-1);
}

// The sides of what the camera sees, in the units of the map. A point is on the inner side of one when the sum is not below nought.
#define VIEW_SIDES 5
static struct {
	float n[VIEW_SIDES][3], d[VIEW_SIDES];
	u8 far[VIEW_SIDES][3]; // which corner of a box is furthest in, as places in its six numbers
} viewSides;

static void viewSide(int i, float x, float y, float z, float eyeX, float eyeY, float eyeZ, float from) {
	float n[3] = {x, -y, -z}; // the map has y and z the other way round
	for (int k = 0; k < 3; k++) {
		viewSides.n[i][k] = n[k];
		viewSides.far[i][k] = (u8)(n[k] > 0 ? k + 3 : k);
	}
	viewSides.d[i] = (4.0f - from * 128.0f) - 128.0f * (x * eyeX + y * eyeY + z * eyeZ); // and a little room for rounding
}

// The same sides in the steps of one chunk's boxes.
static float boxSides[VIEW_SIDES][4];

static void boxSidesFor(const MeshBoxes* b) {
	for (int i = 0; i < VIEW_SIDES; i++) {
		const float* n = viewSides.n[i];
		for (int k = 0; k < 3; k++) boxSides[i][k] = n[k] * (float)(1 << b->shift[k]);
		boxSides[i][3] = viewSides.d[i] + n[0] * b->middle[0] + n[1] * b->middle[1] + n[2] * b->middle[2];
	}
}

static bool boxInView(const MeshBox* box) {
	const s8* at = (const s8*)box; // low and then high
	for (int i = 0; i < VIEW_SIDES; i++) {
		const float* n = boxSides[i];
		const u8* far = viewSides.far[i];
		if (n[0] * at[far[0]] + n[1] * at[far[1]] + n[2] * at[far[2]] + n[3] < 0) return false;
	}
	return true;
}

// Which parts of a cell are not in view. The boxes of the cells before it have to be passed over.
static u32 partsOut(const MeshBoxes* b, int cell) {
	const MeshBox* box = b->boxes;
	for (int i = 0; i < cell; i++) box += __builtin_popcount(b->used[i]);
	u32 out = 0;
	for (u32 left = b->used[cell]; left; left &= left - 1, box++) if (!boxInView(box)) out |= left & -left;
	return out;
}

static struct {
	View from;
	C3D_Mtx mvp, mapMvp;
	float fY, cosP, radius, mapX, mapZ;
} sceneView;

// Works out what is in view. Nothing here is read by the GPU, so it can still be busy with the last picture.
static void chooseScene(void) {
	const View from = viewNow();
	const float cosP = cosf(from.pitch), sinP = sinf(from.pitch), eyeX = from.eyeX, eyeY = from.eyeY, eyeZ = from.eyeZ;
	const float fX = -sinf(from.yaw) * cosP, fY = -sinP, fZ = -cosf(from.yaw) * cosP;

	C3D_Mtx projection, view, viewModel, mvp;
	Mtx_PerspTilt(&projection, 2.0f * atanf(from.tanV), gameOnBottom ? C3D_AspectRatioBot : C3D_AspectRatioTop, SKY_NEAR, SKY_FAR, false);
	Mtx_LookAt(&view, FVec3_New(eyeX, eyeY, eyeZ), FVec3_New(eyeX + fX * 10.0f, eyeY + fY * 10.0f, eyeZ + fZ * 10.0f), FVec3_New(0, 1, 0), false);
	Mtx_Multiply(&viewModel, &view, &modelScale);
	Mtx_Multiply(&mvp, &projection, &viewModel);
	depthFalls = projection.r[2].w;
	// While the next map is built, the one on screen is measured from a different corner than everything else.
	C3D_Mtx mapMvp = mvp;
	if (mapShiftX || mapShiftY) Mtx_Translate(&mapMvp, -mapShiftX * 128.0f, 0.0f, -mapShiftY * 128.0f, true);

	// Camera basis for the view test. The camera is tilted, so this must be a true 3D test:
	// a flat test misses the wider view near the bottom corners of the screen.
	float rLen = sqrtf(fX * fX + fZ * fZ);
	float rX = -fZ / rLen, rZ = fX / rLen;
	float uX = -rZ * fY, uY = rZ * fX - rX * fZ, uZ = rX * fY;
	const float tanV = from.tanV, tanH = from.tanH * viewTestScale;
	const float kV = sqrtf(1.0f + tanV * tanV), kH = sqrtf(1.0f + tanH * tanH);
	viewTest.eyeX = eyeX;
	viewTest.eyeY = eyeY;
	viewTest.eyeZ = eyeZ;
	viewTest.fX = fX;
	viewTest.fY = fY;
	viewTest.fZ = fZ;
	viewTest.rX = rX;
	viewTest.rZ = rZ;
	viewTest.uX = uX;
	viewTest.uY = uY;
	viewTest.uZ = uZ;
	viewTest.tanH = tanH;
	viewTest.tanV = tanV;
	viewTest.kH = kH;
	viewTest.kV = kV;
	const float radius = (float)RADII[radiusIndex], nominalRadius = 1.625f;

	roofUpdate(eyeX, eyeZ);
	const float mapX = targetX + mapShiftX, mapZ = targetZ - mapShiftY, mapEyeX = eyeX + mapShiftX, mapEyeZ = eyeZ - mapShiftY;
	viewSide(0, fX, fY, fZ, mapEyeX, eyeY, mapEyeZ, SKY_NEAR);
	viewSide(1, fX * tanH + rX, fY * tanH, fZ * tanH + rZ, mapEyeX, eyeY, mapEyeZ, 0);
	viewSide(2, fX * tanH - rX, fY * tanH, fZ * tanH - rZ, mapEyeX, eyeY, mapEyeZ, 0);
	viewSide(3, fX * tanV + uX, fY * tanV + uY, fZ * tanV + uZ, mapEyeX, eyeY, mapEyeZ, 0);
	viewSide(4, fX * tanV - uX, fY * tanV - uY, fZ * tanV - uZ, mapEyeX, eyeY, mapEyeZ, 0);
	for (u32 i = 0; i < chunkCount; i++) {
		Chunk* c = &chunks[i];
		c->seen = 0;
		if (watchTestLost) continue;
		bool sidesKnown = false;
		for (int u = 0; u < 16; u++) {
			bool visible = false;
			const Cell* cell = &c->cells[u];
			c->out[u] = 0;
			if (cell->r > 0) {
				float px = cell->nomX - mapX, pz = cell->nomZ - mapZ;
				if (sqrtf(px * px + pz * pz) <= radius + nominalRadius) {
					float dx = cell->cx - mapEyeX, dy = cell->cy - eyeY, dz = cell->cz - mapEyeZ;
					float depth = dx * fX + dy * fY + dz * fZ;
					float across = fabsf(dx * rX + dz * rZ);
					float upward = fabsf(dx * uX + dy * uY + dz * uZ);
					visible = noViewTest || (depth >= 0.5f - cell->r && across - depth * tanH <= cell->r * kH && upward - depth * tanV <= cell->r * kV);
					// One that is in view as a whole has no need for a closer look.
					if (visible && !noViewTest && !wholeCells && mesh.parts && !(depth >= 0.5f + cell->r && across - depth * tanH <= -cell->r * kH && upward - depth * tanV <= -cell->r * kV)) {
						if (!sidesKnown) boxSidesFor(c->boxes);
						sidesKnown = true;
						c->out[u] = partsOut(c->boxes, u);
						visible = c->out[u] != c->boxes->used[u];
					}
				}
			}
			if (visible) c->seen |= 1u << u;
		}
	}
	sceneView.from = from;
	sceneView.mvp = mvp;
	sceneView.mapMvp = mapMvp;
	sceneView.fY = fY;
	sceneView.cosP = cosP;
	sceneView.radius = radius;
	sceneView.mapX = mapX;
	sceneView.mapZ = mapZ;
}

// A few triangles out of view cost less than starting anew after them.
#define TOO_FEW_TO_SKIP (16 * 3)

// Draws what chooseScene found.
static void drawScene(void) {
	const View from = sceneView.from;
	const C3D_Mtx mvp = sceneView.mvp, mapMvp = sceneView.mapMvp;
	const float eyeX = from.eyeX, eyeY = from.eyeY, eyeZ = from.eyeZ, fY = sceneView.fY, cosP = sceneView.cosP, radius = sceneView.radius, mapX = sceneView.mapX, mapZ = sceneView.mapZ;
	const int stream = modeIndex == 1 ? 1 : 0;
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &mapMvp);
	trisSubmitted = 0;
	drawCalls = 0;
	bool cut = false;
	// Straight ahead the map goes on for the radius past the player, and towards the sides of the screen it ends sooner.
	float across = hypotf(eyeX - targetX, eyeZ - targetZ), ahead = across + radius, down = (eyeY - targetH) * -fY;
	float turn = cosf(atanf(from.tanH)), beside = across * turn + sqrtf(fmaxf(radius * radius - across * across * (1.0f - turn * turn), 1.0f));
	lampsUpdate(mapX, -mapZ, radius);
	worldLightBegin((ahead * 0.75f + beside * turn * 0.25f) * cosP + down);
	// What has a texture goes first, since panes of glass and the like do not, and have to come after what is behind them.
	depthTwice(true, GPU_GREATER, GPU_WRITE_ALL);
	drawTexturedMap(stream);
	for (u32 i = 0; i < chunkCount; i++) {
		Chunk* c = &chunks[i];
		if (!c->seen) continue;
		if (commandsUsed() > CMDBUF_LIMIT) {
			cut = true;
			break;
		}
		const Cell* list = c->cells;
		drawRun.chunk = c;
		drawRun.bound = false;
		const bool lit = lampsForSquare((int)i);
		// Neighbouring units touch, so a visible run is one draw, unless something left out in between breaks it, or other lamps.
		for (int u = 0; u < 16; u++) {
			if (!(c->seen >> u & 1)) continue;
			u32 lamps = 0;
			const bool alike = !lit || lampsAlike(u, c->boxes->used[u], &lamps);
			if (!c->gone[u] && !c->out[u] && alike) {
				if (lit) lampsChoose(lamps);
				drawRunAdd(list[u].start, list[u].count[stream]);
				continue;
			}
			const uint16_t* ends = mesh.parts[i][u];
			for (int p = 0; p < (stream ? MESH_CELL_PARTS / 2 : MESH_CELL_PARTS); p++) {
				u32 from = p ? ends[p - 1] : 0;
				u32 start = list[u].start + from * 3, count = (ends[p] - from) * 3;
				if (!count || c->gone[u] >> (p & 15) & 1) continue;
				if (lit) lamps = cellLamps[u][p >> 2 & 3];
				if ((c->out[u] >> p & 1) && (count > TOO_FEW_TO_SKIP || !drawRun.count || drawRun.start + drawRun.count != start || (lit && lamps != lampsMask))) continue;
				if (lit) lampsChoose(lamps);
				drawRunAdd(start, count);
			}
		}
		drawRunEnd();
	}
	trisOfMap = trisSubmitted; // before anyone on it is drawn
	lampsNone();
	drawBottom();
	drawWater();
	drawShadows();
	for (int i = 0; i < dynamicCount; i++) {
		const DynamicObject* d = &dynamicObjects[i];
		if (d->vertexCount == 0 || d->moving || roofHides(d->level, d->x, d->y)) continue;
		if (commandsUsed() > CMDBUF_LIMIT) {
			cut = true;
			break;
		}
		C3D_BufInfo* buf = C3D_GetBufInfo();
		BufInfo_Init(buf);
		BufInfo_Add(buf, d->vertices, VERT_SIZE, 2, 0x10);
		lampsForThing(mesh_floor(&scene.terrain, d->level, d->x, d->y), d->x * 128.0f + 64.0f, 0, d->y * 128.0f + 64.0f, 0, 1, 128.0f, true);
		drawPieces(d->pieces, d->pieceCount, NULL);
	}
	skipFaded(true);
	movingDraw(&mapMvp);
	skipFaded(false);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &mvp);
	drawPlayerMarker();
	drawNpcs(&mvp);
	worldLightEnd();
	drawTextOverlay();
	drawGameCursor();
	float used = commandsUsed();
	commandsLast = used;
	if (used > cmdPeak) cmdPeak = used;
	if (drawCalls > drawCallsPeak) drawCallsPeak = drawCalls;
	if (cut || used > CMDBUF_LIMIT) cmdFramesCut++;
}

typedef struct {
	bool running;
	FILE* out;
	int scene, radius, mode, frame;
	u64 phaseStart;
	double frameMs, frameMax, gpuMs, cpuMs, tris;
	double gpuAll[2], trisAll[2]; // averages of all places added up, for before and after
	int samples;
} Bench;
static Bench bench;
#define BENCH_WARMUP 30
#define BENCH_MS 5000.0

// Goes to the SD card, and to the computer that sent the app if there is one.
static void benchLine(const char* form, ...) {
	char line[600];
	va_list args;
	va_start(args, form);
	vsnprintf(line, sizeof(line), form, args);
	va_end(args);
	if (bench.out) {
		fputs(line, bench.out);
		fflush(bench.out);
	}
#ifdef RS3DS_BENCH
	printf("%s", line);
	fflush(stdout);
#endif
}

static void benchStart(void) {
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/rs3ds", 0777);
	bench.out = fopen("sdmc:/3ds/rs3ds/bench6.csv", "w");
	if (!bench.out) {
		snprintf(statusLine, sizeof(statusLine), "cannot write bench6.csv");
		return;
	}
	bool isNew = false;
	APT_CheckNew3DS(&isNew);
	for (int i = 0; i < MODE_COUNT; i++) bench.gpuAll[i] = bench.trisAll[i] = 0;
	benchLine("# new3ds=%d linear_free_mb=%lu\n", isNew, (unsigned long)(linearSpaceFree() >> 20));
	benchLine("scene,radius,mode,frames,avg_frame_ms,worst_frame_ms,avg_gpu_ms,avg_cpu_ms,avg_tris\n");
	bench.running = true;
	bench.scene = bench.radius = bench.mode = bench.frame = 0;
	bench.samples = 0;
	loadScene(0);
	benchLine("# %s\n", loadReport);
	radiusIndex = 0;
	modeIndex = 0;
	wholeCells = true;
	pitch = 0.6f;
	zoom = 13.0f;
}

static void benchFrame(double frameMs) {
	bench.frame++;
	yaw += (float)(2.0 * M_PI * frameMs / BENCH_MS);
	if (bench.frame <= BENCH_WARMUP) {
		bench.phaseStart = osGetTime();
		bench.frameMs = bench.frameMax = bench.gpuMs = bench.cpuMs = bench.tris = 0;
		bench.samples = 0;
		return;
	}
	bench.frameMs += frameMs;
	if (frameMs > bench.frameMax) bench.frameMax = frameMs;
	bench.gpuMs += C3D_GetDrawingTime();
	bench.cpuMs += C3D_GetProcessingTime();
	bench.tris += trisSubmitted;
	bench.samples++;
	if (osGetTime() - bench.phaseStart < (u64)BENCH_MS) return;

	double n = bench.samples;
	benchLine("%s,%d,%s,%d,%.2f,%.2f,%.2f,%.2f,%.0f\n", SCENE_NAMES[bench.scene], RADII[bench.radius],
		MODE_NAMES[bench.mode], bench.samples, bench.frameMs / n, bench.frameMax, bench.gpuMs / n, bench.cpuMs / n, bench.tris / n);
	bench.gpuAll[bench.mode] += bench.gpuMs / n;
	bench.trisAll[bench.mode] += bench.tris / n;

	bench.frame = 0;
	if (++bench.mode == MODE_COUNT) {
		bench.mode = 0;
		if (++bench.radius == RADIUS_COUNT) {
			bench.radius = 0;
			if (++bench.scene == SCENE_COUNT) {
				fclose(bench.out);
				bench.out = NULL;
				bench.running = false;
				wholeCells = false;
				snprintf(statusLine, sizeof(statusLine), "Done. GPU %.1f ms, was %.1f. Saved bench6.csv", bench.gpuAll[1] / (SCENE_COUNT * RADIUS_COUNT), bench.gpuAll[0] / (SCENE_COUNT * RADIUS_COUNT));
				panelDirty = true;
				benchLine("# %s\n", statusLine);
				return;
			}
			if (!loadScene(bench.scene)) {
				benchLine("# load failed: %s\n", statusLine);
				fclose(bench.out);
				bench.out = NULL;
				bench.running = false;
				return;
			}
			benchLine("# %s\n", loadReport);
		}
	}
	radiusIndex = bench.radius;
	wholeCells = bench.mode == 0;
	panelDirty = true;
}

#include "panel.inc"
#include "dialog.inc"

// Self-test, run only if sdmc:/3ds/rs3ds/autotest.txt exists. Renders each camera with the view test on and off.
// The images must match exactly: any difference means culling removed something visible.
#define FB_BYTES (240 * 400 * 3)
#define AUTOTEST_DIR "sdmc:/3ds/rs3ds/"

// Keeps to the most frames a second that the player chose. The screens show 60, so it counts their refreshes: a frame is due
// every 60 / limit of them, and what is left of a refresh is carried on to the next. Beginning a frame waits for one refresh
// more, so this stops one short. It comes right before that, so that the time a frame takes to prepare counts as well.
static void limitFrames(void) {
	static s64 due = 0; // in parts of a refresh, of which there are as many as the limit
	static int dueFor = 0;
	const int limit = prefs[PREF_FPS];
	if (limit < FPS_LEAST || limit >= FPS_MOST || bench.running) {
		dueFor = 0;
		return;
	}
	s64 now = (s64)C3D_FrameCounter(0) * limit;
	if (dueFor != limit) due = now;
	dueFor = limit;
	due += FPS_MOST;
	if (due <= now) due = now + limit; // too late for it: go on from here, without hurrying to catch up
	while (((s64)C3D_FrameCounter(0) + 1) * limit < due) gspWaitForVBlank();
}

static void renderGame(bool sceneReady) {
	C3D_RenderTarget* target = gameOnBottom ? targetBottom : targetTop;
	texturesStep();
	if (sceneReady && !wholeCells) {
		chooseScene();
		poseAhead();
	}
	limitFrames();
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	gpuResting = true;
	if (settleStuck) mapSettle(true);
	changesStep();
	gpuResting = false;
	shadowsStep();
	applyPoolResets(); // beginning a frame waits for the GPU, so nothing is reading these now
	if (sceneReady) airUpdate(targetX + mapShiftX, mapShiftY - targetZ);
	C3D_RenderTargetClear(target, C3D_CLEAR_ALL, sceneReady ? skyColour() : CLEAR_COLOR, 0);
	C3D_FrameDrawOn(target);
	if (sceneReady && wholeCells) chooseScene();
	if (sceneReady) drawScene();
	C3D_FrameEnd(0); // which also sends all of the memory for the GPU on its way, so nothing drawn above has to
}

// Returns once the GPU has finished, so memory it reads can safely change.
static void waitForGpu(void) {
	if (gpuResting) return;
	C3D_FrameBegin(0);
	C3D_FrameEnd(0);
}

static bool renderFrames(int count) {
	for (int i = 0; i < count; i++) {
		if (!aptMainLoop()) return false;
		renderGame(true);
	}
	return true;
}

static int gameBytes(void) {
	return (gameOnBottom ? 320 : 400) * 240 * 3;
}

static void captureTop(u8* out) {
	u8* fb = gfxGetFramebuffer(gameOnBottom ? GFX_BOTTOM : GFX_TOP, GFX_LEFT, NULL, NULL);
	GSPGPU_InvalidateDataCache(fb, (u32)gameBytes());
	memcpy(out, fb, (size_t)gameBytes());
}

static void writeBmp(const char* path, const u8* fb, int width) {
	static u8 row[1200];
	FILE* f = fopen(path, "wb");
	if (!f) return;
	u8 h[54] = {'B', 'M'};
	u32 imageSize = (u32)width * 240 * 3, size = 54 + imageSize, offset = 54, dib = 40, w = (u32)width, ht = 240, planesBits = 1 | (24 << 16);
	memcpy(h + 2, &size, 4);
	memcpy(h + 10, &offset, 4);
	memcpy(h + 14, &dib, 4);
	memcpy(h + 18, &w, 4);
	memcpy(h + 22, &ht, 4);
	memcpy(h + 26, &planesBits, 4);
	memcpy(h + 34, &imageSize, 4);
	fwrite(h, 1, 54, f);
	// The framebuffer is stored rotated: 240-pixel columns running up the screen.
	for (int y = 239; y >= 0; y--) {
		for (int x = 0; x < width; x++) memcpy(row + x * 3, fb + (x * 240 + (239 - y)) * 3, 3);
		fwrite(row, 1, (size_t)width * 3, f);
	}
	fclose(f);
}

static void runAutotest(void) {
	static const float PITCHES[] = {0.35f, 0.6f, 1.1f};
	static const float ZOOMS[] = {5.0f, 13.0f, 30.0f};
	FILE* out = fopen(AUTOTEST_DIR "autotest_result.txt", "w");
	if (!out) return;
	u8* culled = malloc(FB_BYTES);
	u8* full = malloc(FB_BYTES);
	if (!culled || !full) {
		fprintf(out, "FAILED no memory\n");
		fclose(out);
		return;
	}
	fprintf(out, "scene,yaw_deg,pitch,zoom,tris_culled,tris_whole_cells,tris_all,draws,draws_whole_cells,diff_pixels\n");
	long cameras = 0, badCameras = 0, worst = 0;
	radiusIndex = 1;
	modeIndex = 0;
	ripplesHeld = true; // or the water and the lamps differ by when each picture was made
	for (int s = 0; s < SCENE_COUNT; s++) {
		if (!loadScene(s)) {
			fprintf(out, "FAILED load %s: %s\n", SCENE_NAMES[s], statusLine);
			fclose(out);
			return;
		}
		fprintf(out, "# %s\n", loadReport);
		for (int p = 0; p < 3; p++) for (int z = 0; z < 3; z++) for (int y = 0; y < 8; y++) {
			if (p + z + y == 0 && !renderFrames(300)) goto end; // until the shadows are there
			pitch = PITCHES[p];
			zoom = ZOOMS[z];
			yaw = y * (float)M_PI / 4.0f;
			noViewTest = false;
			if (!renderFrames(4)) goto end;
			u32 trisCulled = trisSubmitted, draws = drawCalls;
			captureTop(culled);
			wholeCells = true;
			if (!renderFrames(1)) goto end;
			u32 trisWhole = trisSubmitted, drawsWhole = drawCalls;
			wholeCells = false;
			noViewTest = true;
			if (!renderFrames(4)) goto end;
			u32 trisAll = trisSubmitted;
			captureTop(full);
			noViewTest = false;
			long diff = 0;
			for (int i = 0; i < gameBytes(); i += 3) if (memcmp(culled + i, full + i, 3) != 0) diff++;
			fprintf(out, "%s,%d,%.2f,%.0f,%lu,%lu,%lu,%lu,%lu,%ld\n", SCENE_NAMES[s], y * 45, pitch, zoom, (unsigned long)trisCulled, (unsigned long)trisWhole, (unsigned long)trisAll, (unsigned long)draws, (unsigned long)drawsWhole, diff);
			fflush(out);
			cameras++;
			if (diff) badCameras++;
			char path[80];
			if (diff > worst) {
				worst = diff;
				writeBmp(AUTOTEST_DIR "autotest_worst_culled.bmp", culled, gameOnBottom ? 320 : 400);
				writeBmp(AUTOTEST_DIR "autotest_worst_full.bmp", full, gameOnBottom ? 320 : 400);
			}
			if (p == 1 && z == 1 && y == 0) {
				snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_%s.bmp", SCENE_NAMES[s]);
				writeBmp(path, culled, gameOnBottom ? 320 : 400);
			}
		}
	}
	fprintf(out, "DONE cameras=%ld bad_cameras=%ld worst_diff_pixels=%ld cmd_peak=%.3f frames_cut=%ld\n", cameras, badCameras, worst, cmdPeak, cmdFramesCut);
end:
	fclose(out);
	free(culled);
	free(full);
}

#include "binds.inc"
#include "input.inc"
#include "pluginitems.inc"
#include "bag.inc"
#include "pluginbag.inc"
#include "worn.inc"
#include "stats.inc"
#include "quests.inc"
#include "social.inc"
#include "tabs.inc"
#include "paneltip.inc"
#include "skillbars.inc"
#include "summon.inc"
#include "menu.inc"
#include "quit.inc"
#include "integrity.inc"
#include "changes.inc"
#include "states.inc"
static void showMessage(const char* text);
static void loadingTo(const char* text, const char* note, int percent);
static void seqSound(const SeqDef* s, int frame, float x, float y, bool self);
static bool textureHasHoles(int id);
#include "npcs.inc"
#include "moving.inc"
#include "guards.inc"
#include "heads.inc"
#include "ground.inc"
#include "effects.inc"
#include "overlay.inc"
#include "hints.inc"
#include "mapicons.inc"
#include "audio.inc"
#include "prefs.inc"
#include "lamps.inc"
#include "textures.inc"
#include "shadows.inc"
#include "outlines.inc"
#include "tiles.inc"
#include "metronome.inc"
#include "doorkick.inc"
#include "online.inc"
#include "watch.inc"

// One frame of everything except input.
#ifdef RS3DS_SLOW_PANEL
#define PANEL_MIN_MS 500
#else
#define PANEL_MIN_MS 50 // the panel is shown at most 20 times a second
#endif

static long panelLast = 0;

#ifdef RS3DS_SOAK
#define SOAK_SCENE_MS (5 * 60 * 1000)

// Keeps the GPU and the panel busy the way turning the camera does, with nobody at the console. It never connects,
// so nothing here can reach a server. Start finishes it, and the HOME Menu after that shows whether the glitch came.
static void soakTick(bool* sceneReady) {
	static long sceneAt = 0;
	static float phase = 0;
	static bool started = false;
	if (!started) {
		started = true;
		sceneAt = nowMs();
		snprintf(statusLine, sizeof(statusLine), "Soak test. Press Start to finish.");
	}
	phase += 0.01f;
	yaw += 0.03f;
	pitch = 0.75f + 0.25f * sinf(phase);
	zoom = 16.0f + 8.0f * sinf(phase * 0.37f);
	panelDirty = true;
	if ((u32)nowMs() - (u32)sceneAt >= SOAK_SCENE_MS) {
		sceneAt = nowMs();
		*sceneReady = loadScene((sceneIndex + 1) % SCENE_COUNT);
	}
}
#endif

static bool updateLogFrame(void);

// In feedback.inc.
static bool feedbackOpened;
static void feedbackTick(void);

static void frameTick(double frameMs, bool* sceneReady) {
	static int hudTick = 0;
	if (online) updateOnline(frameMs, sceneReady);
	feedbackTick();
	updateTip();
	bool welcome = updateLogFrame(); // it has both screens
	if (welcome || (quitOpen && gameOnBottom)) {
		changesStep();
		gspWaitForVBlank();
	}
	else {
		if (watchRebuild && *sceneReady) *sceneReady = watchRepair();
		renderGame(*sceneReady);
		watchTick(*sceneReady);
	}
	hudFrameMs = frameMs;
	// Dragging and rotating ask for a redraw on every frame. Swapping this screen that often, on top of what
	// the GPU is doing for the other one, is a suspect for the glitching seen on real hardware.
	hudTick++;
	if ((!welcome || quitOpen) && (hudTick >= 20 || panelDirty) && (u32)nowMs() - (u32)panelLast >= PANEL_MIN_MS) {
		hudTick = 0;
		panelDirty = false;
		panelLast = nowMs();
		if (quitOpen) quitPresent();
		else panelPresent();
	}
	cursorFollow();
}

#include "version.h"
#include "login.inc"
#include "updatelog.inc"
#include "guide.inc"
#include "store.inc"
#include "make.inc"
#include "exchange.inc"
#include "bank.inc"
#include "duel.inc"
#include "worldmap.inc"
#include "quickchat.inc"
#include "clan.inc"
#include "report.inc"
#include "controls.inc"
#include "plugins.inc"
#include "feedback.inc"
#include "market.inc"
#include "settings.inc"
#include "tilepage.inc"
#include "pages.inc"
#include "screens.inc"
#include "hoverpanel.inc"
#include "overlays.inc"
#include "orbs.inc"
#include "statusbar.inc"
#include "plugingame.inc"
#include "pluginground.inc"
#include "pluginnames.inc"
#include "online_test.inc"
#include "lowmem.inc"
#include "loading.inc"
#include "getfiles.inc"
#include "update.inc"
#include "prices.inc"

int main(int argc, char** argv) {
	clockBegin();
	logBegin();
#ifndef RS3DS_NO_L2
	osSetSpeedupEnable(true);
#endif
	gfxInitDefault();
#ifdef RS3DS_BENCH
	if (socBegin()) link3dsStdio();
	printf("# benchmark begins, %lu KB of memory\n", (unsigned long)(memoryGiven >> 10));
	fflush(stdout);
#endif
	if (memoryShort) { // nothing else would fit
		logLine("too little memory: %lu KB", (unsigned long)(memoryGiven >> 10));
		lowMemoryPage();
		gfxExit();
		logEnd("too little memory");
		return 0;
	}
	irrstInit();
	C3D_Init(CMDBUF_SIZE);

	targetTop = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	targetBottom = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(targetTop, GFX_TOP, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
	C3D_RenderTargetSetOutput(targetBottom, GFX_BOTTOM, GFX_LEFT, DISPLAY_TRANSFER_FLAGS);
	sceneInit();
	lampsInit();

	prefsLoad();
	bindsLoad();
	if (updatePage(argc, argv)) {
		irrstExit();
		C3D_Fini();
		gfxExit();
		logEnd("during the update check");
		updateStart();
		return 0;
	}
	pricesLoad();
	world_step_hook = loadingOpened;
	int opened = world_open(&world, "sdmc:/3ds/rs3ds/cache", "sdmc:/3ds/rs3ds/xteas.json", brightnessPower(prefs[PREF_BRIGHTNESS]));
	bool left = false;
	while (opened != 0 && getFilesWanted(opened)) {
		world_close(&world);
		if ((left = !getFilesPage(opened == -1))) break;
		opened = world_open(&world, "sdmc:/3ds/rs3ds/cache", "sdmc:/3ds/rs3ds/xteas.json", brightnessPower(prefs[PREF_BRIGHTNESS]));
	}
	if (left) {
		C3D_Fini();
		gfxExit();
		logEnd("without the game files");
		return 0;
	}
	bool roomToLoad = mapLoadInit();
	if (opened == 0 && roomToLoad) {
		texturesInit(); // before anything else needs the memory and the processors
		loadingTo("Preparing the shadows and the water", NULL, 80);
		layInit();
		discInit();
		loadingTo("Preparing the characters", NULL, 86);
		loaderBegin();
		loadingTo("Starting the sound", NULL, 90);
		audioBegin();
	}
	if (opened == 0) loadingTo("Making room for the world", NULL, 96);
#ifdef RS3DS_LESS_HEAP
	static void* volatile heapTaken;
	heapTaken = malloc(RS3DS_LESS_HEAP * 1024); // the same for the other heap
#endif
#ifdef RS3DS_LESS_MEMORY
	linearAlloc(RS3DS_LESS_MEMORY * 1024); // to see what happens where there is less of it than in the emulator
#endif
	// All that has a fixed size comes first. Without the overlay there would be no hits, health bars or speech.
	overlayBuffer = linearAlloc(OVERLAY_VERTS * VERT_SIZE * 2);
	cursorBuffer = linearAlloc(CURSOR_VERTS * VERT_SIZE * 2);
	dynamicPool = linearAlloc(DYNAMIC_POOL_SIZE + GUARD_SIZE);
	npcPool = linearAlloc(NPC_POOL_SIZE + GUARD_SIZE);
	outlinesInit();
	tilesInit();
	movingPool = linearAlloc(MOVING_POOL_SIZE + GUARD_SIZE);
	for (meshPoolSize = MESH_POOL_SIZE; meshPoolSize >= MESH_POOL_LEAST; meshPoolSize -= 64 * 1024) {
		if (linearSpaceFree() < meshPoolSize + GUARD_SIZE + LINEAR_SPARE) continue;
		meshPool = linearAlloc(meshPoolSize + GUARD_SIZE);
		if (meshPool) break;
	}
	bool poolsMade = meshPool && overlayBuffer && cursorBuffer && dynamicPool && npcPool && movingPool;
	bool sceneReady = false;
	if (opened != 0) snprintf(statusLine, sizeof(statusLine), "Cache error %d: %.70s", opened, world.cache.error);
	else if (!poolsMade) snprintf(statusLine, sizeof(statusLine), "Not enough GPU memory, %lu KB free", (unsigned long)(linearSpaceFree() >> 10));
	else if (!roomToLoad) snprintf(statusLine, sizeof(statusLine), "Not enough memory to load maps");

	if (statusLine[0] && (opened != 0 || !poolsMade || !roomToLoad)) logLine("cannot start: %s", statusLine);
	logLine("room for maps: %lu KB", (unsigned long)(meshPoolSize >> 10));
	logMemory("at the start");

	bool autotest = false, quitting = false;
	struct stat trigger;
	bool worldOk = opened == 0 && poolsMade && roomToLoad;
	if (worldOk && stat(ONLINE_TEST_FILE, &trigger) == 0) {
		autotest = true;
		titleFree();
		FILE* f = fopen(ONLINE_TEST_FILE, "r");
		if (f) {
			if (fscanf(f, "%63s %15s %15s", serverHost, username, testFocus) < 2) serverHost[0] = 0;
			fclose(f);
		}
		strcpy(password, "password1");
		selfTest = true;
		guardsSet();
		runOnlineTest(&sceneReady);
	} else if (worldOk && stat(AUTOTEST_DIR "autotest.txt", &trigger) != 0 && stat(AUTOTEST_DIR "offline.txt", &trigger) != 0) {
#if defined(RS3DS_BENCH)
		titleFree();
		sceneReady = loadScene(0); // measures by itself, without a login
		if (sceneReady) benchStart();
		else benchLine("# cannot begin: %s\n", statusLine);
#elif defined(RS3DS_SOAK)
		sceneReady = loadScene(0); // no server and no login: it only looks at the world
#else
		readServerFile();
		quitting = !loginScreen("", &sceneReady);
#endif
	} else if (worldOk) {
		titleFree();
		sceneReady = loadScene(0);
	}

	if (sceneReady && !autotest && stat(AUTOTEST_DIR "autotest.txt", &trigger) == 0) {
		if (stat(AUTOTEST_DIR "autotest_break.txt", &trigger) == 0) viewTestScale = 0.6f;
		if (stat(AUTOTEST_DIR "autotest_bottom.txt", &trigger) == 0) gameOnBottom = true;
		autotest = true;
		runAutotest();
	}

	u64 last = svcGetSystemTick();
	double frameMs = 16.7;
	while (!autotest && !quitting && aptMainLoop()) {
		hidScanInput();
		u32 down = hidKeysDown(), held = hidKeysHeld();
		touchPosition touch;
		circlePosition pad;
		hidTouchRead(&touch);
		hidCircleRead(&pad);
		padSettle(&pad);
		bool asking;
		if (quitInput(down, touch, &asking)) break;
		inputFrameMs = frameMs;
		if (!bench.running && !asking) handleInput(down, held, touch, pad);
		idleTick(held != 0 || down != 0 || pad.dx || pad.dy);

		if (!online && !bench.running && !asking && sceneReady) {
			float mx = pad.dx / 156.0f, my = pad.dy / 156.0f;
			if (fabsf(mx) < 0.1f) mx = 0;
			if (fabsf(my) < 0.1f) my = 0;
			targetX += (cosf(yaw) * mx - sinf(yaw) * my) * 0.25f;
			targetZ += (-sinf(yaw) * mx - cosf(yaw) * my) * 0.25f;
			if (held & KEY_X && zoom > 5.0f) zoom -= 0.2f;
			if (held & KEY_B && zoom < 30.0f) zoom += 0.2f;
			if (down & KEY_DUP && radiusIndex < RADIUS_COUNT - 1) radiusIndex++;
			if (down & KEY_DDOWN && radiusIndex > 0) radiusIndex--;
			if (down & KEY_DRIGHT) modeIndex = 1; // without the ground decor
			if (down & KEY_DLEFT) modeIndex = 0;
			if (down & KEY_A) sceneReady = loadScene((sceneIndex + 1) % SCENE_COUNT);
			if (down & KEY_Y) benchStart();
		}

#ifdef RS3DS_SOAK
		soakTick(&sceneReady);
#endif
		bool wasOnline = online;
		frameTick(frameMs, &sceneReady);
		if (wasOnline && !online) {
			// Logged out or cut off: either way, back to the title.
			bool clean = net.loggedOut || logoutPressed;
			if (clean || !net.dropped || !reconnect(&sceneReady)) {
				int reply = clean ? 0 : net.reply;
				sessionForget();
				endSession();
				sceneReady = false;
				if (!loginScreen(clean ? "" : reply > 2 ? loginReplyText(reply) : "Connection lost.", &sceneReady)) break;
			}
			last = svcGetSystemTick();
		}

		u64 now = svcGetSystemTick();
		frameMs = (now - last) / (double)CPU_TICKS_PER_MSEC;
		last = now;
		if (bench.running) benchFrame(frameMs);
	}

	if (bench.out) fclose(bench.out);
	// Homebrew runs inside the launcher's process, so everything must be handed back or the launcher inherits the mess.
	sessionForget();
	mapForget();
	audioStop();
	loaderStop();
	if (feedbackStop()) shutDownNetwork();
	waitForGpu(); // nothing may still be running when the launcher takes the GPU back
	C3D_Fini();
	if (meshPool) linearFree(meshPool);
	if (dynamicPool) linearFree(dynamicPool);
	if (npcPool) linearFree(npcPool);
	if (movingPool) linearFree(movingPool);
	irrstExit();
	gfxExit();
	logEnd("by the player");
	return 0;
}
