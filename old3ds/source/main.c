// 2009scape 3DS client: builds scenes from the game cache on the SD card and connects to a server.
// The game shows on one screen and the interface panel on the other. Select swaps them.
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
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
#ifdef OLD3DS
u32 __ctru_heap_size = 0; // what the linear heap leaves, see lowmem.inc
#define MESH_POOL_SIZE (20u * 1024 * 1024) // only the squares round the player are there, which take up to 14.5 MB
#define MESH_POOL_LEAST (15u * 1024 * 1024)
#else
u32 __ctru_heap_size = 56 * 1024 * 1024;
#define MESH_POOL_SIZE (46u * 1024 * 1024) // at most. It gets what the rest leaves, which differs between consoles
#define MESH_POOL_LEAST (35u * 1024 * 1024) // the largest map has to fit
#endif
#define LINEAR_SPARE (96u * 1024) // for what is only asked for later
#define GUARD_SIZE 4096u // a fenced strip after each GPU pool, to catch anything running past the end

// Commands for one frame go in this buffer. When it fills, libctru silently drops what follows, including the
// end of the list, and the GPU runs on into whatever comes next and hangs the whole system. So drawing stops
// well before that: a few missing objects for one frame is far better than a hung console.
#define CMDBUF_SIZE 0x80000
#define CMDBUF_LIMIT 0.85f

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
	Cell groups[4];  // 4x4-tile groups: each covers four consecutive cells
	u32 gone[16];    // which parts of each cell are left out: four to a floor, first the main ones and then the rest
	u32 hide[16];    // the same for this picture, with the floors that are not in view
} Chunk;

static const char* const SCENE_NAMES[] = {"lumbridge", "varrock", "grand_exchange"};
#define SCENE_COUNT 3
static const int SCENE_TILES[SCENE_COUNT][2] = {{3222, 3218}, {3213, 3428}, {3165, 3487}};
#ifdef OLD3DS
static const float RADII_MOST[] = {9, 12, 15, 18}; // no further than there are squares
static float RADII[] = {9, 12, 15, 18};              // what is shown now, which viewAdapt brings in when the game gets slow
#else
static const int RADII[] = {15, 20, 25, 28};
#endif
#define RADIUS_COUNT 4
static const char* const MODE_NAMES[] = {"full", "no_decor"};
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
static int sceneIndex = 0, radiusIndex = 1, modeIndex = 0;
static int uLoc_mvp;
static shaderProgram_s gameProgram;
static C3D_Mtx modelScale;
static u32 trisSubmitted, drawCalls;
static float cmdPeak = 0;
static u32 drawCallsPeak = 0;
static long cmdFramesCut = 0;
static char statusLine[96] = "";
static bool noViewTest = false;
static float viewTestScale = 1.0f; // below 1 only for the self-test negative control
static bool headHeld = false; // for the picture of a conversation that is kept, over which the head is put
static bool panelHeadDirty = false, panelHeadOnly = false; // only the head of who speaks has moved
static bool gameOnBottom = false, panelDirty = true, online = false, runMode = false;
static float cursorX = 200.0f, cursorY = 120.0f;
static double hudFrameMs = 0;
static long actionsSent = 0; // game actions sent to the server, one per deliberate press
static float playerViewX, playerViewZ, playerViewH;
#define MAX_PICK_OBJECTS 2048 // the most seen round the player is 472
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
static bool alphaTestHeld;
static void skipFaded(bool on);
static void updateTip(void);
static void drawPlayerMarker(void);
static void drawGameCursor(void);
static void drawNpcs(const C3D_Mtx* mvp);
static void shadowsStep(void);
static void overlaysSend(void);
static void readyUpdate(void);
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
static void waitForGpu(void);
static void movingDraw(const C3D_Mtx* mapMvp);
static void lampsForSquare(int chunk);
static void lampsNone(void);
static void lampsForThing(float x, float y, float z, float s, float c, float size, bool still);
static void lampsUpdate(float mapX, float mapY, float radius);
static void airUpdate(float mapX, float mapY);
static void worldLightBegin(float end);
static void worldLightEnd(void);
static void worldAgain(void);
static u32 skyColour(void);
static bool pageActive(void);
static bool pageIsConfirm(void);
static void pressChatRow(int y);
static void drawPage(u8* fb, int width);
static bool pressPage(int x, int y, int width);
static void pressPageCell(int x, int y, int width);
static bool openPageMenu(int x, int y, int width);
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
static int bagHistoryX[3], bagHistoryY[3]; // recent stylus positions, newest last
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
	drawCalls++;
	drawRun.count = 0;
}

static void drawRunAdd(u32 start, u32 count) {
	if (count == 0) return;
	if (drawRun.count && drawRun.start + drawRun.count != start) drawRunEnd();
	if (drawRun.count == 0) drawRun.start = start;
	drawRun.count += count;
}

// One side of what the camera sees, in game units from the map's corner: inside is below 0.
typedef struct {
	float x, y, z, w, aX, aY, aZ;
} SidePlane;

static void sidePlanes(SidePlane* out, int shiftX, int shiftY) {
	for (int i = 0; i < 5; i++) {
		const float side = i & 1 ? -1.0f : 1.0f;
		float x, y, z, w;
		if (i == 4) { // what is behind the eye
			x = -viewTest.fX;
			y = -viewTest.fY;
			z = -viewTest.fZ;
			w = SKY_NEAR;
		} else if (i < 2) {
			x = side * viewTest.rX - viewTest.fX * viewTest.tanH;
			y = -viewTest.fY * viewTest.tanH;
			z = side * viewTest.rZ - viewTest.fZ * viewTest.tanH;
			w = 0;
		} else {
			x = side * viewTest.uX - viewTest.fX * viewTest.tanV;
			y = side * viewTest.uY - viewTest.fY * viewTest.tanV;
			z = side * viewTest.uZ - viewTest.fZ * viewTest.tanV;
			w = 0;
		}
		w -= x * (viewTest.eyeX + shiftX) + y * viewTest.eyeY + z * (viewTest.eyeZ - shiftY);
		// The mesh counts in 128ths of a tile, down and north where the view has up and south.
		out[i] = (SidePlane){x / 128.0f, -y / 128.0f, -z / 128.0f, w, fabsf(x) / 128.0f, fabsf(y) / 128.0f, fabsf(z) / 128.0f};
	}
}

// Which parts of a cell are of floors that are wholly outside of the view. High buildings beside the player have most of
// their triangles there, while their lowest floor is in view.
static u32 floorsOut(const MeshChunk* m, int cell, const SidePlane* sides) {
	const float west = (float)(m->sector % MESH_SECTOR_GRID * 1024), south = (float)(m->sector / MESH_SECTOR_GRID * 1024);
	u32 out = 0;
	for (int l = 0; l < SCENE_LEVELS; l++) {
		const MeshBox* b = &m->boxes[cell][l];
		if (b->low[0] > b->high[0]) continue;
		if (b->low[0] == -128 || b->low[1] == -128 || b->low[2] == -128 || b->high[0] == 127 || b->high[1] == 127 || b->high[2] == 127) continue; // bigger than what fits
		const float half = MESH_BOX_STEP * 0.5f, x = west + (b->low[0] + b->high[0]) * half, y = (b->low[1] + b->high[1]) * half, z = south + (b->low[2] + b->high[2]) * half;
		const float w = (b->high[0] - b->low[0]) * half, h = (b->high[1] - b->low[1]) * half, d = (b->high[2] - b->low[2]) * half;
		for (int i = 0; i < 5; i++) {
			const SidePlane* s = &sides[i];
			if (s->x * x + s->y * y + s->z * z + s->w <= s->aX * w + s->aY * h + s->aZ * d) continue;
			out |= 0x000F000Fu << (l * 4);
			break;
		}
	}
	return out;
}

// Each chunk has its textured triangles in order of texture, then cell, then part.
static void drawTexturedMap(void) {
	const bool water = waterShown();
	for (u32 i = 0; i < chunkCount; i++) {
		const Chunk* c = &chunks[i];
		if (!c->seen || !c->runCount || C3D_GetCmdBufUsage() > CMDBUF_LIMIT) continue;
		drawRun.chunk = c;
		drawRun.bound = false;
		lampsForSquare((int)i);
		for (u32 r = 0; r < c->runCount; r++) {
			const MeshRun* run = &c->runs[r];
			if (run->texture >= MESH_WATER && water) break; // which comes last, and is drawn later
			if (!(c->seen >> run->cell & 1) || (c->hide[run->cell] >> run->part & 1)) continue;
			int texture = run->texture & (MESH_WATER - 1);
			if (texture != textureNow) {
				drawRunEnd();
				setTexture(texture);
			}
			drawRunAdd(run->start, run->count);
		}
		drawRunEnd();
	}
	setTexture(-1);
}

static void drawScene(void) {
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
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &mapMvp);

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
	float radius = (float)RADII[radiusIndex];
	int stream = modeIndex == 1 && mapDetail.decor ? 1 : 0; // built without, what is left has a use
	const u32 plants = stream ? 0xFu << 16 : 0; // only those on the ground floor have been asked to go
	const int units = 16;
	const float nominalRadius = 1.625f;
	SidePlane sides[5];
	sidePlanes(sides, mapShiftX, mapShiftY);

	roofUpdate(eyeX, eyeZ);
	const float mapX = targetX + mapShiftX, mapZ = targetZ - mapShiftY, mapEyeX = eyeX + mapShiftX, mapEyeZ = eyeZ - mapShiftY;
	trisSubmitted = 0;
	drawCalls = 0;
	bool cut = false;
	for (u32 i = 0; i < chunkCount; i++) {
		Chunk* c = &chunks[i];
		const Cell* list = c->cells;
		c->seen = 0;
		for (int u = 0; u < units; u++) {
			bool visible = false, whole = false;
			if (list[u].r > 0) {
				const Cell* cell = &list[u];
				float px = cell->nomX - mapX, pz = cell->nomZ - mapZ;
				if (sqrtf(px * px + pz * pz) <= radius + nominalRadius) {
					float dx = cell->cx - mapEyeX, dy = cell->cy - eyeY, dz = cell->cz - mapEyeZ;
					float depth = dx * fX + dy * fY + dz * fZ;
					float across = fabsf(dx * rX + dz * rZ);
					float upward = fabsf(dx * uX + dy * uY + dz * uZ);
					whole = depth >= 0.5f + cell->r && across - depth * tanH <= -cell->r * kH && upward - depth * tanV <= -cell->r * kV;
					visible = noViewTest || (depth >= 0.5f - cell->r && across - depth * tanH <= cell->r * kH && upward - depth * tanV <= cell->r * kV);
				}
			}
			if (!visible) continue;
			c->hide[u] = c->gone[u] | plants | (whole || noViewTest ? 0 : floorsOut(&mesh.chunks[i], u, sides));
			if (c->hide[u] != 0xFFFFFFFFu) c->seen |= 1u << u;
		}
	}
	// Straight ahead the map goes on for the radius past the player, and towards the sides of the screen it ends sooner.
	float across = hypotf(eyeX - targetX, eyeZ - targetZ), ahead = across + radius, down = (eyeY - targetH) * -fY;
	float turn = cosf(atanf(from.tanH)), beside = across * turn + sqrtf(fmaxf(radius * radius - across * across * (1.0f - turn * turn), 1.0f));
	lampsUpdate(mapX, -mapZ, radius);
	worldLightBegin((ahead * 0.75f + beside * turn * 0.25f) * cosP + down);
	// What has a texture goes first, since panes of glass and the like do not, and have to come after what is behind them.
	drawTexturedMap();
	for (u32 i = 0; i < chunkCount; i++) {
		Chunk* c = &chunks[i];
		if (!c->seen) continue;
		if (C3D_GetCmdBufUsage() > CMDBUF_LIMIT) {
			cut = true;
			break;
		}
		const Cell* list = c->cells;
		drawRun.chunk = c;
		drawRun.bound = false;
		lampsForSquare((int)i);
		// Neighbouring units touch, so a visible run is one draw, unless something left out in between breaks it.
		for (int u = 0; u < units; u++) {
			if (!(c->seen >> u & 1)) continue;
			if (!c->hide[u]) {
				drawRunAdd(list[u].start, list[u].count[0]);
				continue;
			}
			const uint16_t* ends = mesh.parts[i][u];
			u32 show = ~c->hide[u];
			while (show) { // one stretch of parts at a time
				int from = __builtin_ctz(show), to = from;
				while (to < MESH_CELL_PARTS && show >> to & 1) to++;
				u32 begin = from ? ends[from - 1] : 0;
				drawRunAdd(list[u].start + begin * 3, (ends[to - 1] - begin) * 3);
				show = to < MESH_CELL_PARTS ? show & 0xFFFFFFFFu << to : 0;
			}
		}
		drawRunEnd();
	}
	lampsNone();
	drawBottom();
	drawWater();
	drawShadows();
	for (int i = 0; i < dynamicCount; i++) {
		const DynamicObject* d = &dynamicObjects[i];
		if (d->vertexCount == 0 || d->moving || roofHides(d->level, d->x, d->y)) continue;
		if (C3D_GetCmdBufUsage() > CMDBUF_LIMIT) {
			cut = true;
			break;
		}
		C3D_BufInfo* buf = C3D_GetBufInfo();
		BufInfo_Init(buf);
		BufInfo_Add(buf, d->vertices, VERT_SIZE, 2, 0x10);
		lampsForThing(d->x * 128.0f + 64.0f, 0, d->y * 128.0f + 64.0f, 0, 1, 128.0f, true);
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
	float used = C3D_GetCmdBufUsage();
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
	int samples;
} Bench;
static Bench bench;
#define BENCH_WARMUP 30
#define BENCH_MS 5000.0

static void benchStart(void) {
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/rs3ds", 0777);
	bench.out = fopen("sdmc:/3ds/rs3ds/bench5.csv", "w");
	if (!bench.out) {
		snprintf(statusLine, sizeof(statusLine), "cannot write bench5.csv");
		return;
	}
	bool isNew = false;
	APT_CheckNew3DS(&isNew);
	fprintf(bench.out, "# new3ds=%d linear_free_mb=%lu\n", isNew, (unsigned long)(linearSpaceFree() >> 20));
	fprintf(bench.out, "scene,radius,mode,frames,avg_frame_ms,worst_frame_ms,avg_gpu_ms,avg_cpu_ms,avg_tris\n");
	fflush(bench.out);
	bench.running = true;
	bench.scene = bench.radius = bench.mode = bench.frame = 0;
	bench.samples = 0;
	loadScene(0);
	fprintf(bench.out, "# %s\n", loadReport);
	radiusIndex = 0;
	modeIndex = 0;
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
	fprintf(bench.out, "%s,%d,%s,%d,%.2f,%.2f,%.2f,%.2f,%.0f\n", SCENE_NAMES[bench.scene], (int)RADII[bench.radius],
		MODE_NAMES[bench.mode], bench.samples, bench.frameMs / n, bench.frameMax, bench.gpuMs / n, bench.cpuMs / n, bench.tris / n);
	fflush(bench.out);

	bench.frame = 0;
	if (++bench.mode == MODE_COUNT) {
		bench.mode = 0;
		if (++bench.radius == RADIUS_COUNT) {
			bench.radius = 0;
			if (++bench.scene == SCENE_COUNT) {
				fclose(bench.out);
				bench.out = NULL;
				bench.running = false;
				snprintf(statusLine, sizeof(statusLine), "Benchmark finished. bench5.csv saved.");
				return;
			}
			if (!loadScene(bench.scene)) {
				fprintf(bench.out, "# load failed: %s\n", statusLine);
				fclose(bench.out);
				bench.out = NULL;
				bench.running = false;
				return;
			}
			fprintf(bench.out, "# %s\n", loadReport);
		}
	}
	radiusIndex = bench.radius;
	modeIndex = bench.mode;
}

#include "panel.inc"
#include "dialog.inc"

// Self-test, run only if sdmc:/3ds/rs3ds/autotest.txt exists. Renders each camera with the view test on and off.
// The images must match exactly: any difference means culling removed something visible.
#define FB_BYTES (240 * 400 * 3)
#define AUTOTEST_DIR "sdmc:/3ds/rs3ds/"

// A picture is shown for two refreshes, which makes 30 in a second. One that took longer is followed at once, so that it only
// is itself late and not the next as well.
#define PACE_REFRESHES 2
static long pacedFree = 0, pacedHeld = 0; // for the log
static double pacedMs = 0; // waited in the last frame

static void framePace(void) {
	static u32 last = 0;
	u64 since = svcGetSystemTick();
	if (C3D_FrameCounter(GFX_TOP) - last >= PACE_REFRESHES) pacedFree++;
	else {
		pacedHeld++;
		while (C3D_FrameCounter(GFX_TOP) - last < PACE_REFRESHES) gspWaitForVBlank0();
	}
	last = C3D_FrameCounter(GFX_TOP);
	pacedMs = (svcGetSystemTick() - since) / (double)CPU_TICKS_PER_MSEC;
	partMs[PART_WAIT] += pacedMs;
}

static void renderGame(bool sceneReady) {
	C3D_RenderTarget* target = gameOnBottom ? targetBottom : targetTop;
	texturesStep();
	framePace();
	u64 gpuSince = partBegin();
	C3D_FrameBegin(0);
	partEnd(PART_GPU, gpuSince);
	overlaysSend();
	shadowsStep();
	applyPoolResets(); // beginning a frame waits for the GPU, so nothing is reading these now
	if (sceneReady) airUpdate(targetX + mapShiftX, mapShiftY - targetZ);
	C3D_RenderTargetClear(target, C3D_CLEAR_ALL, sceneReady ? skyColour() : CLEAR_COLOR, 0);
	C3D_FrameDrawOn(target);
	if (sceneReady) drawScene();
	C3D_FrameEnd(0);
}

// Returns once the GPU has finished, so memory it reads can safely change.
static void waitForGpu(void) {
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
	fprintf(out, "scene,yaw_deg,pitch,zoom,tris_culled,tris_all,diff_pixels\n");
	long cameras = 0, badCameras = 0, worst = 0;
	radiusIndex = 1;
	modeIndex = 0;
	for (int s = 0; s < SCENE_COUNT; s++) {
		if (!loadScene(s)) {
			fprintf(out, "FAILED load %s: %s\n", SCENE_NAMES[s], statusLine);
			fclose(out);
			return;
		}
		fprintf(out, "# %s\n", loadReport);
		for (int p = 0; p < 3; p++) for (int z = 0; z < 3; z++) for (int y = 0; y < 8; y++) {
			pitch = PITCHES[p];
			zoom = ZOOMS[z];
			yaw = y * (float)M_PI / 4.0f;
			noViewTest = false;
			if (!renderFrames(4)) goto end;
			u32 trisCulled = trisSubmitted;
			captureTop(culled);
			noViewTest = true;
			if (!renderFrames(4)) goto end;
			u32 trisAll = trisSubmitted;
			captureTop(full);
			noViewTest = false;
			long diff = 0;
			for (int i = 0; i < gameBytes(); i += 3) if (memcmp(culled + i, full + i, 3) != 0) diff++;
			fprintf(out, "%s,%d,%.2f,%.0f,%lu,%lu,%ld\n", SCENE_NAMES[s], y * 45, pitch, zoom, (unsigned long)trisCulled, (unsigned long)trisAll, diff);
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
	fprintf(out, "DONE cameras=%ld bad_cameras=%ld worst_diff_pixels=%ld\n", cameras, badCameras, worst);
end:
	fclose(out);
	free(culled);
	free(full);
}

#include "input.inc"
#include "bag.inc"
#include "worn.inc"
#include "stats.inc"
#include "quests.inc"
#include "social.inc"
#include "tabs.inc"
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
#include "online.inc"

// One frame of everything except input.
#ifdef RS3DS_SLOW_PANEL
#define PANEL_MIN_MS 500
#else
#define PANEL_MIN_MS 50 // the panel is shown at most 20 times a second
#endif

static long panelLast = 0;
// How many frames it stays as it is when nothing has said that it changed. Only the map has something that moves by itself.
#define PANEL_IDLE (mapVisible() && panelTab == TAB_MAP ? 20 : 90)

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

#ifdef OLD3DS
#define VIEW_LEAST 9.0f   // tiles
#define VIEW_SLOW_MS 32.0 // of work, without the waiting for the next picture's turn. More than this, and less of the map is drawn
#define VIEW_FAST_MS 26.0 // and with less than this more again, up to what was chosen
#define VIEW_FRAMES 12
static bool viewHeld = false; // for the self-test

// Brings the edge of the map in while drawing takes too long, and lets it out again after. The fog ends where the map does,
// so there is no edge to see.
static void viewAdapt(double frameMs) {
	static int chosen = -1, count = 0;
	static double sum = 0, drawing = 0;
	static float want = 0;
	const float most = RADII_MOST[radiusIndex];
	float* now = &RADII[radiusIndex];
	if (chosen != radiusIndex || viewHeld) {
		chosen = radiusIndex;
		*now = want = most;
		count = 0;
		sum = drawing = 0;
	}
	if (frameMs > 150) return; // it stood still for something else
	double busy = C3D_GetDrawingTime() + C3D_GetProcessingTime();
	const double whole = frameMs;
	frameMs -= pacedMs < frameMs ? pacedMs : 0;
	sum += frameMs;
	drawing += busy < frameMs ? busy : frameMs;
	if (++count >= VIEW_FRAMES) {
		if (sum > VIEW_SLOW_MS * count && drawing > sum * 0.6) want -= 1.0f;
		else if (sum < VIEW_FAST_MS * count) want += 0.5f;
		want = want < VIEW_LEAST ? VIEW_LEAST : want > most ? most : want;
		count = 0;
		sum = drawing = 0;
	}
	float by = (float)(whole * 0.003); // three tiles in a second
	if (fabsf(want - *now) <= by) *now = want;
	else *now += want < *now ? -by : by;
}

// Every ten seconds, how the frames were.
static void oldLogFrames(double frameMs, bool sceneReady) {
	if (!oldLogOn || oldLogHeld) return;
	static double sum = 0, worst = 0, cpu = 0, gpu = 0;
	static long frames = 0, slow = 0, since = 0;
	static u32 tris = 0, draws = 0;
	if (!sceneReady || !online) {
		frames = 0;
		return;
	}
	if (frames == 0) {
		sum = worst = cpu = gpu = 0;
		slow = 0;
		tris = draws = 0;
		since = nowMs();
		memset(partMs, 0, sizeof(partMs));
		panelsDrawn = 0;
	}
	frames++;
	sum += frameMs;
	if (frameMs > worst) worst = frameMs;
	if (frameMs > 50) slow++;
	cpu += C3D_GetProcessingTime();
	gpu += C3D_GetDrawingTime();
	tris += trisSubmitted / 100;
	draws += drawCalls;
	if (nowMs() - since < OLD_LOG_EVERY_MS) return;
	struct mallinfo info = mallinfo();
	oldLog("fps=%.1f frame_ms avg=%.1f max=%.1f over50=%ld draw_cpu=%.1f gpu=%.1f tris=%lu draws=%lu cmdbuf=%.2f npcs=%d view=%.1f free_paced=%ld heap_kb=%lu mesh_kb=%lu at=%d,%d building=%d", 1000.0 * frames / sum, sum / frames, worst, slow, cpu / frames, gpu / frames,
		(unsigned long)(tris / frames * 100), (unsigned long)(draws / frames), cmdPeak, npcsDrawn, RADII[radiusIndex], pacedFree, (unsigned long)info.uordblks >> 10, (unsigned long)(mesh.poolUsed >> 10), net_world_x(&net), net_world_y(&net), mapThread != NULL);
	oldLog("  each frame: input=%.1f online=%.1f (people=%.1f) render=%.1f (turn=%.1f gpu=%.1f) panel=%.1f; panels=%ld at %.1f ms, tab=%d; players=%d models=%d resets=%ld lost=%ld; heap reached=%lu vram free=%lu linear free=%lu", partMs[PART_INPUT] / frames, partMs[PART_ONLINE] / frames, partMs[PART_NPCS] / frames,
		partMs[PART_RENDER] / frames, partMs[PART_WAIT] / frames, partMs[PART_GPU] / frames, partMs[PART_PANEL] / frames, panelsDrawn, panelsDrawn ? partMs[PART_PANEL] / panelsDrawn : 0.0, panelTab, net.playerCount, npcModelCount, npcPoolResets, npcPoseLost, (unsigned long)info.arena >> 10, (unsigned long)vramSpaceFree() >> 10, (unsigned long)linearSpaceFree() >> 10);
	slowWrite();
	frames = 0;
}
#endif

static void frameTick(double frameMs, bool* sceneReady) {
#ifdef OLD3DS
	if (*sceneReady && online) viewAdapt(frameMs);
	{
		static double before[PART_COUNT];
		slowNote(frameMs, before, mapThread ? 1 + mapJob->more : 0);
		oldLogFrames(frameMs, *sceneReady);
		memcpy(before, partMs, sizeof(before));
	}
#endif
	static int hudTick = 0;
#ifdef OLD3DS
	u64 since = partBegin();
#endif
	if (online) updateOnline(frameMs, sceneReady);
#ifdef OLD3DS
	partEnd(PART_ONLINE, since);
	since = partBegin();
#endif
	if (stepsOn) stepAt = svcGetSystemTick();
	updateTip();
	step("updateTip");
	bool welcome = updateLogFrame(); // it has both screens
	if (welcome || (quitOpen && gameOnBottom)) gspWaitForVBlank();
	else renderGame(*sceneReady);
#ifdef OLD3DS
	partEnd(PART_RENDER, since);
#endif
	hudFrameMs = frameMs;
	// Dragging and rotating ask for a redraw on every frame. Swapping this screen that often, on top of what
	// the GPU is doing for the other one, is a suspect for the glitching seen on real hardware.
	hudTick++;
	if ((!welcome || quitOpen) && (hudTick >= PANEL_IDLE || panelDirty || panelHeadDirty) && (u32)nowMs() - (u32)panelLast >= PANEL_MIN_MS) {
		panelHeadOnly = !panelDirty && hudTick < (online && mapVisible() && dialogInFront() ? 200 : PANEL_IDLE); // nothing else in a conversation moves
		if (!panelHeadOnly) hudTick = 0;
		panelDirty = panelHeadDirty = false;
		panelLast = nowMs();
#ifdef OLD3DS
		since = partBegin();
		panelsDrawn++;
#endif
		if (quitOpen) quitPresent();
		else panelPresent();
#ifdef OLD3DS
		partEnd(PART_PANEL, since);
#endif
	}
	cursorFollow();
}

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
#include "market.inc"
#include "settings.inc"
#include "pages.inc"
#include "ready.inc"
#include "screens.inc"
static void screenAdopt(int id, Sprite* sprite, bool bad) {
	bool have = bad || screenSpriteCount >= SCREENS_SPRITES;
	for (int i = 0; i < screenSpriteCount && !have; i++) have = screenSprites[i].id == id;
	if (have) {
		if (!bad) sprite_free(sprite);
		return;
	}
	screenSprites[screenSpriteCount].id = id;
	screenSprites[screenSpriteCount].bad = false;
	screenSprites[screenSpriteCount++].sprite = *sprite;
}
#include "overlays.inc"
#include "orbs.inc"
#if defined(OLD3DS) && !defined(OLD3DS_TEST) // the self-test holds many pictures of the screen, which there is no room for
static void capture(gfxScreen_t screen, const char* path) {
	(void)screen;
	(void)path;
}
static void runOnlineTest(bool* sceneReady) {
	(void)sceneReady;
}
#else
#include "online_test.inc"
#endif
#include "lowmem.inc"
#include "loading.inc"
#include "route.inc"
#include "getfiles.inc"

int main(void) {
	clockBegin();
#ifndef RS3DS_NO_L2
	osSetSpeedupEnable(true);
#endif
	gfxInitDefault();
#ifdef OLD3DS
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/rs3ds", 0777);
	oldLogBegin();
	{
		bool isNew = false;
		APT_CheckNew3DS(&isNew);
		oldLog("2009scape Old 3DS, " __DATE__ ", new3ds=%d, given=%lu KB, heap=%lu KB, linear=%lu KB", isNew, (unsigned long)memoryGiven >> 10, (unsigned long)__ctru_heap_size >> 10, (unsigned long)__ctru_linear_heap_size >> 10);
	}
	if (!memoryShort) oldCoreAsk();
#endif
	if (memoryShort) { // nothing else would fit
		lowMemoryPage();
		gfxExit();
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
		js5_ready_hook = readyTake;
		loadingTo("Starting the sound", NULL, 90);
		audioBegin();
	}
	if (opened == 0) loadingTo("Making room for the world", NULL, 96);
#ifdef RS3DS_LESS_MEMORY
	linearAlloc(RS3DS_LESS_MEMORY * 1024); // to see what happens where there is less of it than in the emulator
#endif
	// All that has a fixed size comes first. Without the overlay there would be no hits, health bars or speech.
	overlaysRoom = linearAlloc(OVERLAYS_SEND * OVERLAYS_BLOCK);
	overlayBuffer = linearAlloc(OVERLAY_VERTS * VERT_SIZE * 2);
	cursorBuffer = linearAlloc(CURSOR_VERTS * VERT_SIZE * 2);
	dynamicPool = linearAlloc(DYNAMIC_POOL_SIZE + GUARD_SIZE);
	npcPool = linearAlloc(NPC_POOL_SIZE + GUARD_SIZE);
	movingPool = linearAlloc(MOVING_POOL_SIZE + GUARD_SIZE);
	for (meshPoolSize = MESH_POOL_SIZE; meshPoolSize >= MESH_POOL_LEAST; meshPoolSize -= 64 * 1024) {
		if (linearSpaceFree() < meshPoolSize + GUARD_SIZE + LINEAR_SPARE) continue;
		meshPool = linearAlloc(meshPoolSize + GUARD_SIZE);
		if (meshPool) break;
	}
	bool poolsMade = meshPool && overlayBuffer && cursorBuffer && dynamicPool && npcPool && movingPool;
#ifdef OLD3DS
	oldLog("pools made=%d mesh_pool=%lu KB", poolsMade, (unsigned long)meshPoolSize >> 10);
	oldLogMemory("ready");
#endif
	bool sceneReady = false;
	if (opened != 0) snprintf(statusLine, sizeof(statusLine), "Cache error %d: %.70s", opened, world.cache.error);
	else if (!poolsMade) snprintf(statusLine, sizeof(statusLine), "Not enough GPU memory, %lu KB free", (unsigned long)(linearSpaceFree() >> 10));
	else if (!roomToLoad) snprintf(statusLine, sizeof(statusLine), "Not enough memory to load maps");

	bool autotest = false, quitting = false;
	struct stat trigger;
	bool worldOk = opened == 0 && poolsMade && roomToLoad;
	if (worldOk && stat(ROUTE_SWITCH, &trigger) == 0) {
		titleFree();
		runRoute();
	}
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
#ifdef RS3DS_SOAK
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
#ifdef OLD3DS
		u64 inputSince = partBegin();
#endif
		if (!bench.running && !asking) handleInput(down, held, touch, pad);
#ifdef OLD3DS
		partEnd(PART_INPUT, inputSince);
#endif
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
			if (down & KEY_DRIGHT && modeIndex < MODE_COUNT - 1) modeIndex++;
			if (down & KEY_DLEFT && modeIndex > 0) modeIndex--;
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
	shutDownNetwork();
	waitForGpu(); // nothing may still be running when the launcher takes the GPU back
	C3D_Fini();
	if (meshPool) linearFree(meshPool);
	if (dynamicPool) linearFree(dynamicPool);
	if (npcPool) linearFree(npcPool);
	if (movingPool) linearFree(movingPool);
	irrstExit();
	gfxExit();
	return 0;
}
