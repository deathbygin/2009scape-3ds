// The Old 3DS has no room for a whole map, so only the 7 by 7 squares of 8x8 tiles round the player have geometry. When
// the player walks on, the rows behind go and those ahead are built on another thread, between what stays. The ground,
// the minimap, roofs, sounds and the like are there for the whole area, as they always are.
//
// It works on what is on screen, so the server's changes are remembered here: an object that was taken away must stay
// away when its square goes and comes back.
#include "stream.h"

#define STREAM_FILES (1536u << 10) // memory for the model files used last, which the next squares mostly want again
#define STREAM_STEP 6      // tiles from the middle of the middle square before the window moves
#define STREAM_RETRY_MS 3000
#define STREAM_FIRST 25    // squares made with a new area, and at once after that. Less at a time needs less memory
#define STREAM_MORE 14
#define STREAM_LEAST 7
#define STREAM_HEAP_SQUARE (640 << 10) // what one takes while it is made, in the most crowded places
#define STREAM_HEAP_SPARE (3 << 20)    // that is left for all else
static int streamAtOnce(int most);
#define STREAM_LOG_MAX 2048

typedef struct {
	u16 id; // 0xFFFF for anything
	u8 level, x, y, layer;
} TakenAway;

static SceneWindow streamHave = {.on = 1}; // the squares that are there, also those with nothing on them
static int streamMiddleX = 6, streamMiddleY = 6;
static int32_t streamMap[MESH_MAX_OBJECTS], streamAddMap[MESH_MAX_OBJECTS]; // where objects went
static TakenAway streamTaken[STREAM_LOG_MAX];
static int streamTakenCount = 0, streamFailures = 0;
static long streamRetryAt = 0, streamRetries = 0, streamPacks = 0;
static MovingSet* streamSet; // whose places are being gone through

static MovingSet* movingSet(int i);
static void movingRelease(MovingModel* m);
static u32 movingRandom(void);
static void movingForgetExtra(void);
static void movingLetGo(MovingSet* s, MovingPlace* p);
static void shadowsStale(const SceneWindow* made);
static void shadowsHalt(void);
static void hideAgain(const MeshObject* o);
static void hiddenMoved(const int32_t* map);
static void hiddenRestoreAll(void);
static void meshPrintsMatch(bool fresh);

static size_t meshReach(void) {
	size_t end = 0;
	for (u32 i = 0; i < mesh.chunkCount; i++) {
		const MeshChunk* c = &mesh.chunks[i];
		size_t to = (size_t)((const u8*)(c->ground + c->groundCount + c->washCount) - mesh.pool);
		if (to > end) end = to;
	}
	return (end + 15) & ~(size_t)15;
}

static void streamTake(int level, int x, int y, int layer, int id) {
	TakenAway t = {id == -1 ? 0xFFFF : (u16)id, (u8)level, (u8)x, (u8)y, (u8)layer};
	for (int i = 0; i < streamTakenCount; i++) if (memcmp(&streamTaken[i], &t, sizeof(t)) == 0) return;
	if (streamTakenCount < STREAM_LOG_MAX) streamTaken[streamTakenCount++] = t;
}

static void streamGiveBack(int chunkX, int chunkY) {
	int kept = 0;
	for (int i = 0; i < streamTakenCount; i++) {
		const TakenAway t = streamTaken[i];
		if (t.x < chunkX || t.x >= chunkX + 8 || t.y < chunkY || t.y >= chunkY + 8) streamTaken[kept++] = t;
	}
	streamTakenCount = kept;
}

static bool streamIsTaken(int level, int x, int y, int layer, int id) {
	for (int i = 0; i < streamTakenCount; i++) {
		const TakenAway* t = &streamTaken[i];
		if (t->x == x && t->y == y && t->level == level && t->layer == layer && (t->id == 0xFFFF || t->id == id)) return true;
	}
	return false;
}

static void streamGone(MovingPlace* p) {
	movingLetGo(streamSet, p);
}

// Tells everything that knows objects by their place in the list where they are now.
static void streamMoved(const SceneWindow* keep) {
	static const SceneWindow all = {1, 0, {0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF, 0x1FFF}};
	hiddenMoved(streamMap);
	streamSet = &movingMap;
	stream_moving_keep(&movingMap, keep, streamMap, streamGone, movingRelease);
	streamSet = &movingExtra;
	stream_moving_keep(&movingExtra, &all, streamMap, streamGone, movingRelease);
}

static void streamListed(void) {
	mapListChunks();
	meshPrintsMatch(false);
	shadowsHalt();
	shadowsListObjects();
	movingDirty = true;
}

// Lets go of all squares outside keep. Nothing may be drawing.
static void streamDrop(const SceneWindow* keep) {
	stream_drop(&mesh, keep, streamMap);
	streamMoved(keep);
	pickCount = stream_picks_keep(pickList, pickCount, keep);
	for (int y = 0; y < SCENE_SECTORS; y++) streamHave.rows[y] &= keep->rows[y];
	streamListed();
}

// Takes over what the job made. The maps of the objects have to be used before anything else changes.
static bool streamTakeOver(MapJob* job) {
	int models = movingMap.modelCount;
	if (stream_merge(&mesh, &job->mesh, streamMap, streamAddMap) != 0) return false;
	SceneWindow both = {.on = 1};
	for (int y = 0; y < SCENE_SECTORS; y++) both.rows[y] = streamHave.rows[y] | job->need.rows[y];
	streamMoved(&both);
	models = movingMap.modelCount;
	if (stream_moving_add(&movingMap, &job->moving, &job->need, streamAddMap) != 0) moving_free(&job->moving); // they only stand still
	for (int i = models; i < movingMap.modelCount; i++) {
		const LocDef* d = movingMap.models[i].def;
		movingMap.models[i].phase = d->inStep ? 0 : (u16)(movingRandom() % 20000);
	}
	pickCount = stream_picks_add(pickList, pickCount, MAX_PICK_OBJECTS, job->picks, job->pickCount, &job->need);
	streamHave = both;
	return true;
}

static bool streamMade(const SceneWindow* w, int x, int y) {
	return window_has(w, x >> 3, y >> 3);
}

// More of the map on screen has been built.
static bool streamInstallMore(void) {
	MapJob* job = mapJob;
	int picksBefore = pickCount, placesBefore;
	if (!streamTakeOver(job)) return false;
	placesBefore = 0;
	for (u32 i = 0; i < mesh.objectCount && streamTakenCount; i++) {
		const MeshObject* o = &mesh.objects[i];
		if (streamMade(&job->need, o->x, o->y) && streamIsTaken(o->level, o->x, o->y, o->layer, o->id)) hideAgain(o);
	}
	for (int i = picksBefore; i < pickCount && streamTakenCount; i++) {
		PickObject* p = &pickList[i];
		if (streamIsTaken(p->level, p->tileX, p->tileY, p->layer, p->id)) p->hidden = 1;
	}
	for (int i = placesBefore; i < movingMap.placeCount && streamTakenCount; i++) {
		MovingPlace* p = &movingMap.places[i];
		if (streamMade(&job->need, p->x, p->y) && streamIsTaken(p->level, p->x, p->y, p->layer, p->id)) p->gone = 1;
	}
	const TerrainScene* t = &job->scene.terrain;
	for (int l = 0; l < SCENE_LEVELS; l++)
		for (int x = 0; x < SCENE_SIZE; x++)
			for (int y = 0; y < SCENE_SIZE; y++) {
				if (!streamMade(&job->need, x, y)) continue;
				scene.terrain.footing[l][x][y] = t->footing[l][x][y];
				scene.terrain.shelf[l][x][y] = t->shelf[l][x][y];
			}
	GSPGPU_FlushDataCache(mesh.pool, meshReach());
	streamListed();
	shadowsStale(&job->need);
	return true;
}

// Another area has been built, but for the squares that were already there, which only move.
static bool streamInstallArea(void) {
	MapJob* job = mapJob;
	const TerrainScene* t = &job->scene.terrain;
	const int dx = -job->shiftX, dy = -job->shiftY; // in squares, from the old area to the new
	hiddenRestoreAll();
	movingForgetExtra();
	resetChanges();
	SceneWindow old = {.on = 1};
	for (int y = 0; y < SCENE_SECTORS; y++) for (int x = 0; x < SCENE_SECTORS; x++) if (window_has(&job->kept, x + dx, y + dy)) old.rows[y] |= (u16)(1u << x);
	stream_drop(&mesh, &old, streamMap);
	streamMoved(&old);
	stream_shift(&mesh, dx, dy, streamMap);
	streamMoved(&old);
	stream_moving_shift(&movingMap, dx, dy);
	for (int i = 0; i < movingMap.placeCount; i++) movingMap.places[i].gone = movingMap.places[i].waiting = movingMap.places[i].stuck = 0;
	int picks = 0;
	for (int i = 0; i < pickCount; i++) { // these already are where the server speaks of
		PickObject p = pickList[i];
		p.hidden = 0;
		if (!p.dynamic) pickList[picks++] = p;
	}
	pickCount = stream_picks_keep(pickList, picks, &job->kept);
	streamHave = job->kept;
	if (!streamTakeOver(job)) return false;
	RoofMap* oldRoof = roofMap;
	roofMap = job->roof;
	job->roof = oldRoof;
	Minimap oldMap = minimap;
	minimap = job->minimap;
	job->minimap = oldMap;
	minimap_clear(&job->minimap);
	minimapFloor = -1;
	static u8 footing[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE], shelf[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	memcpy(footing, t->footing, sizeof(footing));
	memcpy(shelf, t->shelf, sizeof(shelf));
	for (int l = 0; l < SCENE_LEVELS; l++)
		for (int x = 0; x < SCENE_SIZE; x++)
			for (int y = 0; y < SCENE_SIZE; y++) {
				if (!streamMade(&job->kept, x, y)) continue;
				footing[l][x][y] = scene.terrain.footing[l][x - dx * 8][y - dy * 8];
				shelf[l][x][y] = scene.terrain.shelf[l][x - dx * 8][y - dy * 8];
			}
	memcpy(scene.terrain.footing, footing, sizeof(footing));
	memcpy(scene.terrain.shelf, shelf, sizeof(shelf));
	memcpy(scene.terrain.heights, t->heights, sizeof(t->heights));
	memcpy(scene.terrain.flags, t->flags, sizeof(t->flags));
	scene.terrain.originX = t->originX;
	scene.terrain.originY = t->originY;
	audioInstall(job->sounds, job->soundCount);
	statesInstall(job->states, job->stateCount);
	job->states = NULL;
	lampsInstall(job->lights);
	job->lights = NULL;
	scene.varps = net.varps;
	scene.cache = &world.cache;
	scene.types = &world.types;
	GSPGPU_FlushDataCache(mesh.pool, meshReach());
	mapListChunks();
	meshPrintsMatch(true);
	movingDirty = true;
	mapZoneX = coordZoneX = job->zoneX;
	mapZoneY = coordZoneY = job->zoneY;
	mapInPieces = job->inPieces;
	mapDetail = jobDetail;
	if (mapInPieces) memcpy(mapPieces, job->pieces, sizeof(mapPieces));
	mapShiftX = mapShiftY = 0;
	keptMinX = keptMinY = 0;
	keptMaxX = keptMaxY = SCENE_SIZE - 1;
	mapLoaded = true;
	streamFailures = 0;
	streamRetryAt = 0;
	shadowsInstall(t, mapInPieces);
	return true;
}

static void shadowsBuildArea(const MapJob* job);
static void shadowsBuildMore(const MapJob* job);

// In place of mapJobRun. Besides the job it only reads what stays of the mesh on screen, which nothing changes meanwhile
// except to blank or bring back single objects.
#ifdef OLD3DS_TEST
extern u64 sceneProf[4];
static double profMs[4], profTail[2];
#endif

static void streamJobRun(MapJob* job) {
#ifdef OLD3DS_TEST
	memset(sceneProf, 0, sizeof(sceneProf));
#endif
	long t0 = nowMs();
	memset(&job->timing, 0, sizeof(job->timing));
	job->minimapMs = job->meshMs = 0;
	job->pickCount = 0;
	scene_keeps_files = 1;
	if (job->more) {
		job->scene.window = job->need;
		job->rc = job->placed.failed ? -31 : world_build_more(&world, &job->scene, &job->placed, job->zoneX, job->zoneY, job->inPieces ? (const int32_t (*)[WORLD_ZONES][WORLD_ZONES])job->pieces : NULL, nowMs, &job->timing);
	} else {
		free(job->sounds);
		job->sounds = NULL;
		free(job->states);
		job->states = NULL;
		if (job->lights) free(job->lights->lamps);
		free(job->lights);
		job->lights = NULL;
		scene_free(&job->scene); // the ground of the last area
		world.window = job->need;
		world.record = &job->placed;
		job->rc = world_build_zone(&world, &job->scene, job->zoneX, job->zoneY, job->useKeys ? (const int32_t (*)[4])job->keys : NULL, job->keyCount,
			job->inPieces ? (const int32_t (*)[WORLD_ZONES][WORLD_ZONES])job->pieces : NULL, loadingMap ? loadingClock : nowMs, &job->timing);
		world.record = NULL;
	}
	long t1 = nowMs(), t2 = t1;
	if (job->rc == 0) {
		job->pickCount = pick_build(&job->scene, job->picks, MAX_PICK_OBJECTS);
		if (!job->more) minimap_build(&job->minimap, &job->scene);
		t2 = nowMs();
		if (loadingMap) loadingTo("Building the scenery", NULL, 90);
		job->mesh.spans = job->spans;
		job->rc = mesh_build(&job->mesh, &job->scene, world.palette, meshPool, meshPoolSize);
	}
#ifdef OLD3DS_TEST
	u64 tail = svcGetSystemTick();
	profTail[0] = nowMs() - t2;
#endif
	moving_free(&job->moving);
	if (job->rc == 0) {
		if (!job->more) roof_build(job->roof, &job->scene);
		if (job->more) shadowsBuildMore(job);
		else shadowsBuildArea(job);
		moving_collect(&job->moving, &job->scene, &job->mesh, world.palette, -1);
	}
#ifdef OLD3DS_TEST
	profTail[1] = (svcGetSystemTick() - tail) / (double)CPU_TICKS_PER_MSEC;
	for (int i = 0; i < 4; i++) profMs[i] = sceneProf[i] / (double)CPU_TICKS_PER_MSEC;
#endif
	job->minimapMs = t2 - t1;
	job->meshMs = nowMs() - t2;
	struct mallinfo info = mallinfo();
	job->heapKb = (long)(info.uordblks >> 10);
	job->heapTopKb = (long)(info.arena >> 10);
	if (!job->more) {
		job->soundCount = job->scene.soundCount;
		job->sounds = job->scene.sounds;
		job->scene.sounds = NULL;
		job->stateCount = job->scene.stateCount;
		job->states = job->scene.states;
		job->scene.states = NULL;
		job->lights = job->scene.terrain.lights;
		job->scene.terrain.lights = NULL;
	}
	scene_free_objects(&job->scene);
	terrain_drop_tiles(&job->scene.terrain);
	scene_keeps_files = 0;
	job->totalMs = nowMs() - t0;
}

static void streamThreadMain(void* arg) {
	MapJob* job = arg;
	cacheRank = 2;
	streamJobRun(job);
	__dmb();
	job->done = 1;
}

static bool streamThreadStart(void) {
	mapFrameMax = mapFrameSum = 0;
	cacheWaitMax = 0;
	mapFrames = 0;
	mapFrameTick = svcGetSystemTick();
	mapStartedAt = nowMs();
	mapJob->done = 0;
	mapJob->mesh.spanCount = stream_spans(&mesh, mapJob->spans);
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	mapJob->core = 1; // the system's own, of which a part can be had
	if (systemCoreShare > 0) mapThread = threadCreate(streamThreadMain, mapJob, MAP_THREAD_STACK, priority, 1, false);
	if (!mapThread) {
		mapJob->core = 0;
		mapThread = threadCreate(streamThreadMain, mapJob, MAP_THREAD_STACK, priority + 3, -2, false);
	}
	return mapThread != NULL;
}

static void streamCentre(int localX, int localY) {
	int x = localX >> 3, y = localY >> 3;
	streamMiddleX = x < 0 ? 0 : x >= SCENE_SECTORS ? SCENE_SECTORS - 1 : x;
	streamMiddleY = y < 0 ? 0 : y >= SCENE_SECTORS ? SCENE_SECTORS - 1 : y;
}

// The server speaks of another area that shares land with this one, and mapMoveCoordinates has been called.
static bool streamBeginArea(int localX, int localY) {
	step("area_before");
	waitForGpu();
	step("area_gpu");
	const int dx = -mapShiftX / 8, dy = -mapShiftY / 8, last = SCENE_SECTORS - 1; // from the map on screen to the new area
	streamCentre(localX, localY);
	SceneWindow want, shown = {.on = 1};
	stream_window(&want, streamMiddleX, streamMiddleY);
	// Objects with variants are built as the server's variables have them now, so their squares are made again.
	u16 varied[SCENE_SECTORS] = {0};
	for (int i = 0; i < statePlaceCount; i++) varied[statePlaces[i].y >> 3] |= (u16)(1u << (statePlaces[i].x >> 3));
	mapJob->kept = (SceneWindow){.on = 1};
	for (int y = 0; y <= last; y++)
		for (int x = 0; x <= last; x++) {
			int nx = x + dx, ny = y + dy;
			if (!window_has(&streamHave, x, y) || !window_has(&want, nx, ny)) continue;
			shown.rows[y] |= (u16)(1u << x);
			if (x == 0 || y == 0 || x == last || y == last || nx == 0 || ny == 0 || nx == last || ny == last || (varied[y] >> x & 1)) continue;
			mapJob->kept.rows[ny] |= (u16)(1u << nx);
		}
	// The picks are in the new area's places already, so they go by those.
	SceneWindow picks = {.on = 1};
	for (int y = 0; y <= last; y++) for (int x = 0; x <= last; x++) if (window_has(&shown, x - dx, y - dy)) picks.rows[y] |= (u16)(1u << x);
	int picked = stream_picks_keep(pickList, pickCount, &picks);
	step("area_picks");
	stream_drop(&mesh, &shown, streamMap);
	step("area_drop");
	streamMoved(&shown);
	step("area_moved");
	pickCount = picked;
	for (int y = 0; y <= last; y++) streamHave.rows[y] &= shown.rows[y];
	streamListed();
	step("area_listed");
	stream_minus(&mapJob->need, &want, &mapJob->kept);
	stream_nearest(&mapJob->need, streamMiddleX, streamMiddleY, streamAtOnce(STREAM_FIRST));
	mapJob->more = false;
	mapJob->shiftX = -dx;
	mapJob->shiftY = -dy;
	return streamThreadStart();
}

static void streamPack(void) {
	waitForGpu();
	stream_pack(&mesh);
	GSPGPU_FlushDataCache(mesh.pool, meshReach());
	mapListChunks();
	meshPrintsMatch(true);
	streamPacks++;
}

// Called every frame while no map is being built. Sees whether the window has to follow the player.
static void streamUpdate(void) {
	if (mapThread || !mapLoaded || mapShiftX || mapShiftY || menuOpen || (streamRetryAt && nowMs() < streamRetryAt)) return;
	int x = (int)floorf(playerViewX), y = (int)floorf(-playerViewZ);
	if (x < 0 || y < 0 || x >= SCENE_SIZE || y >= SCENE_SIZE) return;
	if (abs(x - (streamMiddleX * 8 + 4)) > STREAM_STEP || abs(y - (streamMiddleY * 8 + 4)) > STREAM_STEP) streamCentre(x, y);
	SceneWindow want, need;
	stream_window(&want, streamMiddleX, streamMiddleY);
	stream_minus(&need, &want, &streamHave);
	if (stream_count(&need) == 0) return;
	struct mallinfo info = mallinfo();
	if ((u32)info.uordblks + STREAM_HEAP_MORE > __ctru_heap_size) forgetAnimations(false);
	stream_nearest(&need, streamMiddleX, streamMiddleY, streamAtOnce(STREAM_MORE));
	waitForGpu();
	streamDrop(&want);
	if (streamFailures) streamPack();
	mapJob->need = need;
	mapJob->more = true;
	streamThreadStart();
}

// How many squares to make at a time, so that a crowded place takes no more memory than there is. Those nearest come first.
static int streamAtOnce(int most) {
	struct mallinfo info = mallinfo();
	long room = (long)__ctru_heap_size - (long)info.uordblks - STREAM_HEAP_SPARE;
	int count = (int)(room / STREAM_HEAP_SQUARE);
	return count > most ? most : count < STREAM_LEAST ? STREAM_LEAST : count;
}

// Makes everything round the player while nothing else goes on.
static bool streamLoad(int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, MapPieces pieces, int localX, int localY) {
	mesh.pool = meshPool;
	mesh.poolSize = meshPoolSize;
	mesh.poolUsed = 0;
	mesh.chunkCount = mesh.objectCount = 0;
	pickCount = 0;
	streamHave = (SceneWindow){.on = 1};
	mapJobSet(zoneX, zoneY, keys, keyCount, pieces);
	streamCentre(localX, localY);
	stream_window(&mapJob->need, streamMiddleX, streamMiddleY);
	stream_nearest(&mapJob->need, streamMiddleX, streamMiddleY, STREAM_FIRST);
	mapJob->kept = (SceneWindow){.on = 1};
	mapJob->more = false;
	mapJob->shiftX = mapJob->shiftY = 0;
	mapJob->mesh.spanCount = 0;
	streamJobRun(mapJob);
	return mapJob->rc == 0;
}

static bool streamInit(void) {
	mesh.objects = malloc(sizeof(MeshObject) * MESH_MAX_OBJECTS);
	mesh.parts = malloc(sizeof(MeshParts) * MESH_MAX_CHUNKS);
	mapJob->spans = malloc(sizeof(MeshSpan) * MESH_MAX_CHUNKS);
	if (mesh_reserve() != 0) return false;
	scene_keep_files(STREAM_FILES); // only slower without
	return mesh.objects && mesh.parts && mapJob->spans;
}
