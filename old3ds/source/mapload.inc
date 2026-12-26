// Builds the map. At the edge of an area the next map is built on another processor core while the old one stays on
// screen, and the two change places in one frame. Both share the mesh pool: the old map is first trimmed to what can
// be seen near the player and packed at the start, and the new one is built behind it.
//
// The server speaks in the new area's coordinates at once, so everything but the old map's geometry moves over
// straight away, and the old geometry is drawn with an offset until it is replaced.

#define MAP_THREAD_STACK (64 * 1024)
#define MAP_KEEP_MARGIN 14 // tiles kept past the view distance, for walking on while the new map is built
#define MAP_ROOM_ALWAYS_ENOUGH (34u * 1024 * 1024) // the largest map in the game is 33.4 MB
#ifdef OLD3DS
#define MAP_HEAP_BUSY (__ctru_heap_size - 16u * 1024 * 1024) // the first build of an area takes up to 15 MB
#define STREAM_HEAP_MORE (10u * 1024 * 1024) // and a few more squares up to 9
#else
#define MAP_HEAP_BUSY (17u * 1024 * 1024) // the builder needs up to 35 MB of the 56, holes included, so above this animations are dropped first
#endif

typedef struct {
	Scene scene;
	Mesh mesh;
	PickObject* picks;
	RoofMap* roof;
	MovingSet moving;
	SceneSound* sounds;
	int soundCount;
	SceneState* states;
	int stateCount;
	MapLights* lights;
	int32_t varps[NET_MAX_VARPS]; // as they were when the build began, since they can change under it
	Minimap minimap;
	int pickCount;
	int zoneX, zoneY, keyCount;
	int32_t keys[NET_MAX_REGIONS][4];
	int32_t pieces[SCENE_LEVELS][WORLD_ZONES][WORLD_ZONES];
	bool useKeys, inPieces;
	u8* pool;
	size_t poolSize;
	WorldTiming timing;
	long minimapMs, meshMs, totalMs, heapKb, heapTopKb;
	int rc, core;
	volatile int done;
#ifdef OLD3DS
	SceneWindow need, kept; // the squares to make, and those that stay from the map on screen, both as they are in the new area
	bool more;              // the area stays the same
	int shiftX, shiftY;     // how far the new area is from the old, in squares
	PlacedList placed;      // the objects of the area
	MeshSpan* spans;        // what is taken of the pool
#endif
} MapJob;

static MapJob* mapJob = NULL;
static Thread mapThread = NULL; // set while a map is being built in the background
static LightLock cacheLock;
static bool mapLoaded = false;
static Minimap minimap;       // every floor of the map on screen
static int minimapFloor = -1; // the one in mapImage
static int mapZoneX, mapZoneY;     // the zone the map on screen was built for
static int coordZoneX, coordZoneY; // the zone that picks and the player's view position are measured from
static bool mapInPieces = false; // the map on screen is a private area, made of these
static int32_t mapPieces[SCENE_LEVELS][WORLD_ZONES][WORLD_ZONES];
static int mapShiftX = 0, mapShiftY = 0; // added to a local tile to find it in the map on screen
static int keptMinX, keptMinY, keptMaxX, keptMaxY; // the part of the map on screen that is still there, in its own tiles
static bool mapTestFail = false; // for the self-test: the next build says it ran out of room
static long mapStartedAt = 0, mapTrimMs = 0, mapFrameMaxAt = 0;
static long mapSwaps = 0, mapPauses = 0, mapCancels = 0, mapNoRoom = 0;
static double mapFrameMax = 0, mapFrameSum = 0;
static long mapFrames = 0;
static u64 mapFrameTick = 0;

static void resetChanges(void);
static bool roofInit(void);
static bool roofStale;
static void movingInstall(MovingSet* from);
static void movingClear(void);
static void movingTrimmed(void);
static void audioInstall(const SceneSound* from, int count);
static void statesInstall(SceneState* from, int count);
static void audioMakeRoom(void);
static void audioResume(void);
static RoofMap* roofMap;
static void waitForGpu(void);
static void shadowsInstall(const TerrainScene* t, bool pieces);
static void shadowsFill(void);
static void shadowsBuild(const Mesh* m, const TerrainScene* t);
static void shadowsListObjects(void);
static void lampsInstall(MapLights* from);
static bool airJump;

#ifdef OLD3DS
#include "oldlog.inc"
static MovingSet movingMap, movingExtra;
static bool movingDirty, menuOpen;
static SceneState* statePlaces;
static int statePlaceCount;
static void forgetAnimations(bool wait);
static void mapListChunks(void);
static bool streamInit(void);
#endif

static volatile int gameWantsCache = 0, loaderWantsCache = 0, soundWantsCache = 0;
static long cacheWaitMax = 0; // the longest the game has waited for another thread, in ms

// The lock alone does not take turns: the builder reads so often that it would get it back every time.
// The game goes first, then the loader of characters, then sound, then the builder.
static void cacheLockHook(int lock) {
	if (!lock) {
		LightLock_Unlock(&cacheLock);
		return;
	}
	if (cacheRank == 2) {
		while (gameWantsCache || loaderWantsCache || soundWantsCache) svcSleepThread(200 * 1000LL);
		LightLock_Lock(&cacheLock);
		return;
	}
	if (cacheRank == 3) {
		soundWantsCache = 1;
		while (gameWantsCache || loaderWantsCache) svcSleepThread(200 * 1000LL);
		LightLock_Lock(&cacheLock);
		soundWantsCache = 0;
		return;
	}
	if (cacheRank == 1) {
		loaderWantsCache = 1;
		while (gameWantsCache) svcSleepThread(200 * 1000LL);
		LightLock_Lock(&cacheLock);
		loaderWantsCache = 0;
		return;
	}
	if (!mapThread && !loaderThread) {
		LightLock_Lock(&cacheLock);
		return;
	}
	long t0 = nowMs();
	gameWantsCache = 1;
	LightLock_Lock(&cacheLock);
	gameWantsCache = 0;
	long waited = nowMs() - t0;
	if (waited > cacheWaitMax) cacheWaitMax = waited;
}

// Everything is set aside once at the start, so a build never has to find large blocks in a broken-up heap.
static bool mapLoadInit(void) {
	LightLock_Init(&cacheLock);
	js5_lock_hook = cacheLockHook;
	scene_varbit_hook = cs2_varbit_in;
	mapJob = calloc(1, sizeof(MapJob));
	pickList = malloc(sizeof(PickObject) * MAX_PICK_OBJECTS);
	mapImage = calloc(MAP_TILES_PX * MAP_TILES_PX, sizeof(u16));
	if (!mapJob || !pickList || !mapImage) return false;
	mapJob->picks = malloc(sizeof(PickObject) * MAX_PICK_OBJECTS);
#ifdef OLD3DS
	if (!streamInit()) return false;
#endif
	return roofInit() && mapJob->picks;
}

static int loadingStep = 0;
static bool loadingMap = false; // the player waits for this one, with nothing else to look at
static long loadingClock(void);

// Runs on either core. It touches nothing the game is using: only the job, the cache behind its lock, and free pool.
static void mapJobRun(MapJob* job) {
	long t0 = nowMs();
	free(job->sounds);
	job->sounds = NULL;
	free(job->states);
	job->states = NULL;
	if (job->lights) free(job->lights->lamps);
	free(job->lights);
	job->lights = NULL;
	memset(&job->timing, 0, sizeof(job->timing));
	job->minimapMs = job->meshMs = 0;
	job->mesh.poolUsed = 0;
	job->rc = world_build_zone(&world, &job->scene, job->zoneX, job->zoneY, job->useKeys ? (const int32_t (*)[4])job->keys : NULL, job->keyCount,
		job->inPieces ? (const int32_t (*)[WORLD_ZONES][WORLD_ZONES])job->pieces : NULL, loadingMap ? loadingClock : nowMs, &job->timing);
	if (job->rc == 0) {
		long t1 = nowMs();
		job->pickCount = pick_build(&job->scene, job->picks, MAX_PICK_OBJECTS);
		minimap_build(&job->minimap, &job->scene);
		long t2 = nowMs();
		if (loadingMap) loadingTo("Building the scenery", NULL, 90);
		job->rc = mesh_build(&job->mesh, &job->scene, world.palette, job->pool, job->poolSize);
		moving_free(&job->moving);
		if (job->rc == 0) {
			roof_build(job->roof, &job->scene);
			shadowsBuild(&job->mesh, &job->scene.terrain);
			moving_collect(&job->moving, &job->scene, &job->mesh, world.palette, -1);
		}
		job->minimapMs = t2 - t1;
		job->meshMs = nowMs() - t2;
	}
	struct mallinfo info = mallinfo();
	job->heapKb = (long)(info.uordblks >> 10);
	job->heapTopKb = (long)(info.arena >> 10); // the most the heap has ever grown to
	job->soundCount = job->scene.soundCount;
	job->sounds = job->scene.sounds; // taken over, for the game to pick up
	job->scene.sounds = NULL;
	job->stateCount = job->scene.stateCount;
	job->states = job->scene.states;
	job->scene.states = NULL;
	job->lights = job->scene.terrain.lights;
	job->scene.terrain.lights = NULL;
	scene_free(&job->scene);
	job->totalMs = nowMs() - t0;
}

static void mapThreadMain(void* arg) {
	MapJob* job = arg;
	cacheRank = 2;
	mapJobRun(job);
	__dmb();
	job->done = 1;
}

static void closeMenu(void);
static bool areaWaits = false; // the next area is known, and is begun as soon as the builder has stopped

// Stops a background build, if there is one. It gives up within a few objects.
static void mapCancel(void) {
	areaWaits = false;
	if (!mapThread) return;
	world.cancel = 1;
	threadJoin(mapThread, U64_MAX);
	threadFree(mapThread);
	mapThread = NULL;
	world.cancel = 0;
	mapCancels++;
}

typedef const int32_t (*MapPieces)[WORLD_ZONES][WORLD_ZONES];

// What the server last asked for, or NULL for the ordinary map.
static MapPieces serverPieces(void) {
	return net.inPieces ? (MapPieces)net.pieces : NULL;
}

static void mapJobSet(int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, MapPieces pieces) {
	mapJob->zoneX = zoneX;
	mapJob->zoneY = zoneY;
	mapJob->useKeys = keys != NULL;
	mapJob->keyCount = keyCount > NET_MAX_REGIONS ? NET_MAX_REGIONS : keyCount;
	if (keys) memcpy(mapJob->keys, keys, sizeof(mapJob->keys[0]) * (size_t)mapJob->keyCount);
	mapJob->inPieces = pieces != NULL;
	if (pieces) memcpy(mapJob->pieces, pieces, sizeof(mapJob->pieces));
	memcpy(mapJob->varps, net.varps, sizeof(mapJob->varps));
	world.varps = mapJob->varps;
	mapJob->done = 0;
	jobDetail = detailWanted();
	world.noSeabed = !jobDetail.sea;
	world.noDecor = !jobDetail.decor;
}

// Makes the draw list from the mesh.
static void mapListChunks(void) {
	for (u32 i = 0; i < mesh.chunkCount; i++) {
		const MeshChunk* m = &mesh.chunks[i];
		Chunk* c = &chunks[i];
		memset(c, 0, sizeof(*c));
		c->verts = m->vertices;
		c->indices = m->indices;
		c->runs = m->runs;
		c->runCount = m->runCount;
		float baseX = (m->sector % MESH_SECTOR_GRID) * 8.0f, baseZ = (m->sector / MESH_SECTOR_GRID) * 8.0f;
		for (int n = 0; n < 16; n++) {
			const MeshCell* w = &m->cells[n];
			Cell* cell = &c->cells[n];
			int cx = (n & 1) | ((n >> 2 & 1) << 1), cz = (n >> 1 & 1) | ((n >> 3 & 1) << 1);
			cell->nomX = baseX + cx * 2 + 1.0f;
			cell->nomZ = -(baseZ + cz * 2 + 1.0f);
			if (!w->used) continue;
			cell->start = w->start;
			cell->count[0] = w->count;
			cell->count[1] = w->mainCount;
			boundsToCell(cell, w->minX, w->maxX, w->minZ, w->maxZ, w->minY, w->maxY);
		}
	}
	chunkCount = mesh.chunkCount;
	roofStale = true;
}

// Puts a finished build on screen. Nothing may be drawing.
static void mapInstall(void) {
	resetChanges();
	MeshObject* oldObjects = mesh.objects; // the lists take turns
	MeshParts* oldParts = mesh.parts;
	RoofMap* oldRoof = roofMap;
	roofMap = mapJob->roof;
	mapJob->roof = oldRoof;
	mesh = mapJob->mesh;
	mapJob->mesh.objects = oldObjects;
	mapJob->mesh.parts = oldParts;
	movingInstall(&mapJob->moving);
	PickObject* oldPicks = pickList;
	pickList = mapJob->picks;
	mapJob->picks = oldPicks;
	pickCount = mapJob->pickCount;
	Minimap oldMap = minimap;
	minimap = mapJob->minimap;
	mapJob->minimap = oldMap;
	minimap_clear(&mapJob->minimap);
	minimapFloor = -1;
	// Heights place characters and new objects, and the flags mark bridges. The rest is only for building.
	const TerrainScene* t = &mapJob->scene.terrain;
	memcpy(scene.terrain.heights, t->heights, sizeof(t->heights));
	memcpy(scene.terrain.flags, t->flags, sizeof(t->flags));
	memcpy(scene.terrain.footing, t->footing, sizeof(t->footing));
	memcpy(scene.terrain.shelf, t->shelf, sizeof(t->shelf));
	scene.terrain.originX = t->originX;
	scene.terrain.originY = t->originY;
	audioInstall(mapJob->sounds, mapJob->soundCount);
	statesInstall(mapJob->states, mapJob->stateCount);
	mapJob->states = NULL;
	lampsInstall(mapJob->lights);
	mapJob->lights = NULL;
	scene.varps = net.varps;
	scene.cache = &world.cache;
	scene.types = &world.types;
	GSPGPU_FlushDataCache(mesh.pool, mesh.poolUsed);
	mapListChunks();
	mapZoneX = coordZoneX = mapJob->zoneX;
	mapZoneY = coordZoneY = mapJob->zoneY;
	mapInPieces = mapJob->inPieces;
	if (mapInPieces) memcpy(mapPieces, mapJob->pieces, sizeof(mapPieces));
	mapShiftX = mapShiftY = 0;
	keptMinX = keptMinY = 0;
	keptMaxX = keptMaxY = SCENE_SIZE - 1;
	mapLoaded = true;
	shadowsInstall(t, mapInPieces);
}

static void mapReport(const char* name, const char* how) {
	const WorldTiming* t = &mapJob->timing;
	snprintf(loadReport, sizeof(loadReport), "%s total_ms=%ld terrain_ms=%ld locs_ms=%ld tiles_ms=%ld merge_ms=%ld map_ms=%ld mesh_ms=%ld objects=%ld triangles=%ld mesh_mb=%.1f heap_mb=%.1f heap_top_mb=%.1f %s",
		name, mapJob->totalMs, t->readMs, t->locsMs, t->tilesMs, t->mergeMs, mapJob->minimapMs, mapJob->meshMs, t->objects, mesh.triangles, mesh.poolUsed / 1048576.0, mapJob->heapKb / 1024.0, mapJob->heapTopKb / 1024.0, how);
}

#ifdef OLD3DS
#include "mapstream.inc"
#endif

static float groundHeight(int plane, float x, float y);

// Builds a whole scene while everything waits, for the first map and for long teleports.
static bool loadZone(int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, MapPieces pieces, int localX, int localY, int plane, const char* name) {
	mapCancel();
	const bool nothingYet = !mapLoaded || !mapVisible();
	waitForGpu(); // the old map is about to be overwritten, and the last frame may still be drawing it
	chunkCount = 0;
	mapLoaded = false;
	resetChanges(); // these belong to the old map
	movingClear();
	statesInstall(NULL, 0);
	mapShiftX = mapShiftY = 0;
	loadingStep = 0;
	loadingMap = nothingYet;
#ifdef OLD3DS
	oldLogMemory("before building an area");
	streamLoad(zoneX, zoneY, keys, keyCount, pieces, localX, localY);
#else
	mapJobSet(zoneX, zoneY, keys, keyCount, pieces);
	mapJob->pool = meshPool;
	mapJob->poolSize = meshPoolSize;
	mapJobRun(mapJob);
#endif
	loadingMap = false;
	if (mapTestFail) mapJob->rc = -99;
	mapTestFail = false;
	if (mapJob->rc != 0) {
		audioMakeRoom();
#ifdef OLD3DS
		oldLog("area failed rc=%d heap_kb=%ld, once more without sound", mapJob->rc, mapJob->heapKb);
		streamLoad(zoneX, zoneY, keys, keyCount, pieces, localX, localY);
#else
		mapJobRun(mapJob);
#endif
		audioResume();
	}
	if (mapJob->rc != 0) {
		snprintf(statusLine, sizeof(statusLine), "map build failed: %d, used %luMB", mapJob->rc, (unsigned long)(mapJob->mesh.poolUsed >> 20));
#ifdef OLD3DS
		oldLog("%s", statusLine);
#endif
		return false;
	}
#ifdef OLD3DS
	streamInstallArea();
#else
	mapInstall();
#endif
	airJump = true;
	meshHashAll();
	mapPauses++;
	targetX = localX + 0.5f;
	targetZ = -(localY + 0.5f);
	targetH = groundHeight(plane, localX + 0.5f, localY + 0.5f);
	shadowsFill();
	mapReport(name, "paused");
#ifdef OLD3DS
	oldLog("%s", loadReport);
	oldLogMemory("after building an area");
#endif
	snprintf(statusLine, sizeof(statusLine), "Loaded in %ld ms", mapJob->totalMs);
	return true;
}

// Moves everything measured in local tiles to the area the server now speaks of.
static void mapMoveCoordinates(int zoneX, int zoneY) {
	int dx = (zoneX - coordZoneX) * 8, dy = (zoneY - coordZoneY) * 8;
	coordZoneX = zoneX;
	coordZoneY = zoneY;
	mapShiftX = (zoneX - mapZoneX) * 8;
	mapShiftY = (zoneY - mapZoneY) * 8;
	if (dx == 0 && dy == 0) return;
	playerViewX -= dx;
	playerViewZ += dy;
	targetX -= dx;
	targetZ += dy;
	if (walkFlagX >= 0) {
		walkFlagX -= dx;
		walkFlagY -= dy;
		if (walkFlagX < 0 || walkFlagY < 0 || walkFlagX >= SCENE_SIZE || walkFlagY >= SCENE_SIZE) walkFlagX = walkFlagY = -1;
	}
	// Objects of the old map stay usable. The ones too far away to be seen are dropped, which keeps the numbers small.
	int count = 0;
	for (int i = 0; i < pickCount; i++) {
		PickObject p = pickList[i];
		int x = p.tileX - dx, y = p.tileY - dy;
		if (x < -SCENE_SIZE || y < -SCENE_SIZE || x >= 2 * SCENE_SIZE || y >= 2 * SCENE_SIZE) continue;
		p.tileX = (int16_t)x;
		p.tileY = (int16_t)y;
		p.minX = (int16_t)(p.minX - dx * 128);
		p.maxX = (int16_t)(p.maxX - dx * 128);
		p.minZ = (int16_t)(p.minZ - dy * 128);
		p.maxZ = (int16_t)(p.maxZ - dy * 128);
		pickList[count++] = p;
	}
	pickCount = count;
}

// Whether the new area shows the same land where it overlaps the map on screen. A private area can take the place of
// another, or change while someone is in it, and then the old map must not stay in view.
static bool mapSameLand(void) {
	if (mapInPieces != (net.inPieces != 0)) return false;
	if (!mapInPieces) return true;
	int dx = net.zoneX - mapZoneX, dy = net.zoneY - mapZoneY;
	for (int level = 0; level < SCENE_LEVELS; level++)
		for (int x = 0; x < WORLD_ZONES; x++)
			for (int y = 0; y < WORLD_ZONES; y++) {
				int oldX = x + dx, oldY = y + dy;
				if (oldX < 0 || oldY < 0 || oldX >= WORLD_ZONES || oldY >= WORLD_ZONES) continue;
				if (mapPieces[level][oldX][oldY] != net.pieces[level][x][y]) return false;
			}
	return true;
}

#ifdef OLD3DS
static bool mapBeginNow(void) {
	mapJobSet(net.zoneX, net.zoneY, (const int32_t (*)[4])net.keys, net.regionCount, serverPieces());
	streamFailures = 0;
	return streamBeginArea(net.localX, net.localY);
}
#endif

// Starts building the area the server asked for behind the old map. Returns false if the player is no longer on the
// old map, or if no thread could be had, and then the map must be loaded the slow way.
static bool mapBeginBackground(void) {
#ifndef OLD3DS // which does not wait here for the builder to stop, as that can take a tenth of a second
	mapCancel();
#endif
	if (!mapLoaded || !mapSameLand()) return false;
	int x = net.localX + (net.zoneX - mapZoneX) * 8, y = net.localY + (net.zoneY - mapZoneY) * 8;
	if (x < keptMinX || y < keptMinY || x > keptMaxX || y > keptMaxY) return false;
#ifdef OLD3DS
	if (net.inPieces || !window_has(&streamHave, x >> 3, y >> 3)) return false; // squares of a private area can be turned
	if (detailChanged()) return false;
	if (world_leaves_out(net.zoneX, net.zoneY) != world_leaves_out(mapZoneX, mapZoneY)) return false;
	mapMoveCoordinates(net.zoneX, net.zoneY);
	if (mapThread) {
		world.cancel = 1;
		areaWaits = true;
		return true;
	}
	return mapBeginNow();
#else
	mapMoveCoordinates(net.zoneX, net.zoneY);
	mapStartedAt = nowMs();
	waitForGpu(); // the old map is about to move
	size_t end = (size_t)(mesh.pool - meshPool) + mesh.poolUsed;
	if (meshPoolSize - end < MAP_ROOM_ALWAYS_ENOUGH) {
		int keep = RADII[RADIUS_COUNT - 1] + MAP_KEEP_MARGIN;
		if (radiusIndex < RADIUS_COUNT - 1) keep = RADII[radiusIndex] + MAP_KEEP_MARGIN;
		int minX = x - keep, minY = y - keep, maxX = x + keep, maxY = y + keep;
		mesh_trim(&mesh, meshPool, minX, minY, maxX, maxY);
		GSPGPU_FlushDataCache(meshPool, mesh.poolUsed);
		if (minX > keptMinX) keptMinX = minX;
		if (minY > keptMinY) keptMinY = minY;
		if (maxX < keptMaxX) keptMaxX = maxX;
		if (maxY < keptMaxY) keptMaxY = maxY;
		movingTrimmed();
		forgetHidden(); // what was hidden stays blank, but its place in the list has moved
		mapListChunks();
		shadowsListObjects();
		meshHashLater();
		end = mesh.poolUsed;
	}
	mapTrimMs = nowMs() - mapStartedAt;
	mapJobSet(net.zoneX, net.zoneY, (const int32_t (*)[4])net.keys, net.regionCount, serverPieces());
	mapJob->pool = meshPool + end;
	mapJob->poolSize = meshPoolSize - end;
	mapFrameMax = mapFrameSum = 0;
	cacheWaitMax = 0;
	mapFrames = 0;
	mapFrameTick = svcGetSystemTick();
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	mapJob->core = SPARE_CORE;
	if (spareCoreAllowed()) mapThread = threadCreate(mapThreadMain, mapJob, MAP_THREAD_STACK, priority, SPARE_CORE, false);
	if (!mapThread) {
		// Below the loader, which is itself below the game.
		mapJob->core = 0;
		mapThread = threadCreate(mapThreadMain, mapJob, MAP_THREAD_STACK, priority + 3, -2, false);
	}
	return mapThread != NULL;
#endif
}

static bool mapHold = false; // for the self-test, to look at the old map once more

// Called every frame. Returns 0 while there is nothing to do, 1 once a new map is on screen, and -1 if the build
// failed, so that it must be loaded the slow way. With hold set, a finished map waits.
static int mapFinishBackground(bool hold) {
	if (!mapThread) return 0;
	u64 tick = svcGetSystemTick();
	double frameMs = (tick - mapFrameTick) / (double)CPU_TICKS_PER_MSEC;
	mapFrameTick = tick;
	mapFrames++;
	mapFrameSum += frameMs;
	if (frameMs > mapFrameMax) {
		mapFrameMax = frameMs;
		mapFrameMaxAt = nowMs() - mapStartedAt;
	}
	if (!mapJob->done || ((hold || mapHold) && !areaWaits)) return 0;
	threadJoin(mapThread, U64_MAX);
	threadFree(mapThread);
	mapThread = NULL;
	if (areaWaits) { // whatever it made is of the last area
		mapCancels++;
		world.cancel = 0;
		areaWaits = false;
		if (menuOpen) closeMenu(); // it may have been opened since, and its entries hold tiles of the old area
		return mapBeginNow() ? 0 : -1;
	}
#ifdef OLD3DS
	long finished = nowMs();
	if (mapJob->rc != 0) {
		streamFailures++;
		oldLog("squares failed more=%d rc=%d need=%d used_kb=%lu reach_kb=%lu heap_kb=%ld times=%d", mapJob->more, mapJob->rc, stream_count(&mapJob->need), (unsigned long)(mesh.poolUsed >> 10), (unsigned long)(meshReach() >> 10), mapJob->heapKb, streamFailures);
		if (streamFailures >= 3 || (!mapJob->more && (mapJob->rc != -1 || streamFailures > 1))) {
			streamFailures = 0;
			mapNoRoom++;
			return -1;
		}
		streamRetries++;
		if (mapJob->more) streamRetryAt = nowMs() + (streamFailures == 1 ? 1 : STREAM_RETRY_MS);
		else {
			streamPack(); // there may be room, but in too many places
			if (!streamThreadStart()) return -1;
		}
		return 0;
	}
	waitForGpu();
	const bool more = mapJob->more;
	if (!(more ? streamInstallMore() : streamInstallArea())) {
		oldLog("squares did not fit in the lists: chunks=%lu objects=%lu", (unsigned long)mesh.chunkCount, (unsigned long)mesh.objectCount);
		return -1;
	}
	streamFailures = 0;
	streamRetryAt = 0;
	mapSwaps++;
	oldLog("%s squares=%d core=%d waited_ms=%ld build_ms=%ld (read=%ld place=%ld ground=%ld light=%ld map=%ld mesh=%ld) install_ms=%ld frames=%ld avg_ms=%.1f max_ms=%.1f mesh_kb=%lu reach_kb=%lu heap_kb=%ld objects=%lu", more ? "strip" : "area",
		stream_count(&mapJob->need), mapJob->core, finished - mapStartedAt, mapJob->totalMs, mapJob->timing.readMs, mapJob->timing.locsMs, mapJob->timing.tilesMs, mapJob->timing.mergeMs, mapJob->minimapMs, mapJob->meshMs, nowMs() - finished,
		mapFrames, mapFrameSum / mapFrames, mapFrameMax, (unsigned long)(mesh.poolUsed >> 10), (unsigned long)(meshReach() >> 10), mapJob->heapKb, (unsigned long)mesh.objectCount);
#ifdef OLD3DS_TEST
	oldLog("  kept=%ld read=%ld models file=%.0f unpack=%.0f all=%.0f light=%.0f; mesh=%.0f after=%.0f", scene_files_kept, scene_files_read, profMs[0], profMs[1], profMs[2], profMs[3], profTail[0], profTail[1]);
#endif
	return 1;
#else
	if (mapJob->rc != 0) {
		char line[96];
		snprintf(line, sizeof(line), "map background failed rc=%d kept_mb=%.1f heap_mb=%.1f", mapJob->rc, mesh.poolUsed / 1048576.0, mapJob->heapKb / 1024.0);
		testLog(line);
		mapNoRoom++;
		return -1;
	}
	long t0 = nowMs();
	double kept = mesh.poolUsed / 1048576.0;
	waitForGpu();
	mapInstall();
	meshHashLater();
	mapSwaps++;
	char name[32], how[176];
	snprintf(name, sizeof(name), "zone_%d_%d", mapZoneX, mapZoneY);
	snprintf(how, sizeof(how), "background core=%d waited_ms=%ld trim_ms=%ld swap_ms=%ld kept_mb=%.1f frames=%ld frame_avg=%.1f frame_max=%.1f at_ms=%ld cache_wait_ms=%ld",
		mapJob->core, nowMs() - mapStartedAt, mapTrimMs, nowMs() - t0, kept, mapFrames, mapFrameSum / mapFrames, mapFrameMax, mapFrameMaxAt, cacheWaitMax);
	mapReport(name, how);
	testLog(loadReport);
	return 1;
#endif
}

// The session is over, so whatever is on screen no longer belongs to anything.
static void mapForget(void) {
	mapCancel();
	mapLoaded = false;
	mapShiftX = mapShiftY = 0;
}
