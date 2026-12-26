// Applies the server's object changes, such as a door opening, to the world already on screen.

#define DYNAMIC_POOL_SIZE (2u * 1024 * 1024)
#define MAX_DYNAMIC 256
#define MAX_HIDDEN 2048

static const u8 SHAPE_LAYERS[23] = {0,0,0,0,1,1,1,1,1,2,2,2,2,2,2,2,2,2,2,2,2,2,3};

typedef struct {
	const MeshObject* object;
	u16* saved;
} HiddenObject;

static HiddenObject hiddenObjects[MAX_HIDDEN];
static void hideObject(const MeshObject* o);
static void restoreHidden(int index);
static bool alreadyHidden(const MeshObject* o);
static int hiddenCount = 0;
static u8* dynamicPool = NULL;
static size_t dynamicUsed = 0;

// Forgets how to bring hidden objects back, without bringing them back.
static void forgetHidden(void) {
	for (int i = 0; i < hiddenCount; i++) free(hiddenObjects[i].saved);
	hiddenCount = 0;
}

#ifdef OLD3DS
static void hiddenRestoreAll(void) {
	while (hiddenCount > 0) restoreHidden(hiddenCount - 1);
}

// Objects have moved in their list, to the places map gives.
static void hiddenMoved(const int32_t* map) {
	int kept = 0;
	for (int i = 0; i < hiddenCount; i++) {
		HiddenObject h = hiddenObjects[i];
		int32_t at = map[h.object - mesh.objects];
		if (at < 0) {
			free(h.saved);
			continue;
		}
		h.object = &mesh.objects[at];
		hiddenObjects[kept++] = h;
	}
	hiddenCount = kept;
}

static void hideAgain(const MeshObject* o) {
	if (!alreadyHidden(o)) hideObject(o);
}
#endif

static void resetChanges(void) {
#ifdef OLD3DS
	streamTakenCount = 0;
#endif
	forgetHidden();
	dynamicCount = 0;
	dynamicUsed = 0;
}

// A bridge moves a tile down one level, so the server's plane and the stored level can differ.
static int actualLevel(int plane, int x, int y) {
	return plane < 3 && scene.terrain.flags[1][x][y] & 2 ? plane + 1 : plane;
}

static void audioAppend(const Scene* from);
static void audioRemoveAt(int level, int x, int y, int layer, const ObjectSounds* only);
static void statesAppend(const Scene* from);
static void statesRemoveAt(int level, int x, int y, int layer);
static void statesResetChunk(int chunkX, int chunkY);
static void audioResetChunk(int chunkX, int chunkY);
static void shadowsTouch(int x, int y);
static MovingSet movingExtra; // animated objects from the server
static void movingRemoveAt(int level, int x, int y, int layer, int id);
static void movingResetChunk(int chunkX, int chunkY);
static void movingAppend(int dynamic, int object, int seq);
static void movingOnce(int seq, int level, int x, int y, int layer, int shape, int rotation);

static void hideObject(const MeshObject* o) {
	if (hiddenCount >= MAX_HIDDEN) return;
	const MeshChunk* chunk = &mesh.chunks[o->chunk];
	HiddenObject* h = &hiddenObjects[hiddenCount++];
	h->object = o;
	size_t bytes = (size_t)o->count * 2;
	u16* range = chunk->indices + o->start;
	h->saved = malloc(bytes);
	if (h->saved) memcpy(h->saved, range, bytes);
	memset(range, 0, bytes); // every triangle collapses to a point and draws nothing
	meshMarkChanged(range, bytes);
	GSPGPU_FlushDataCache(range, (u32)bytes);
}

static void restoreHidden(int index) {
	HiddenObject* h = &hiddenObjects[index];
	const MeshObject* o = h->object;
	const MeshChunk* chunk = &mesh.chunks[o->chunk];
	if (h->saved) {
		u16* range = chunk->indices + o->start;
		memcpy(range, h->saved, (size_t)o->count * 2);
		meshMarkChanged(range, (size_t)o->count * 2);
		GSPGPU_FlushDataCache(range, (u32)o->count * 2);
		free(h->saved);
	}
	*h = hiddenObjects[--hiddenCount];
}

static bool alreadyHidden(const MeshObject* o) {
	for (int i = 0; i < hiddenCount; i++) if (hiddenObjects[i].object == o) return true;
	return false;
}

// With id other than -1, only that object goes, and anything else in the same place stays.
static void takeAway(int level, int x, int y, int layer, int id) {
#ifdef OLD3DS
	streamTake(level, x, y, layer, id);
#endif
	shadowsTouch(x, y);
	movingRemoveAt(level, x, y, layer, id); // before the rest, since it puts back the still copy that is hidden next
	for (u32 i = 0; i < mesh.objectCount; i++) {
		const MeshObject* o = &mesh.objects[i];
		if (o->level == level && o->x == x && o->y == y && o->layer == layer && (id == -1 || o->id == id) && !alreadyHidden(o)) hideObject(o);
	}
	for (int i = 0; i < dynamicCount; i++) {
		DynamicObject* d = &dynamicObjects[i];
		if (d->level == level && d->x == x && d->y == y && d->layer == layer && (id == -1 || d->id == id)) d->vertexCount = 0;
	}
	for (int i = 0; i < pickCount; i++) {
		PickObject* p = &pickList[i];
		if (p->level == level && p->tileX == x && p->tileY == y && p->layer == layer && (id == -1 || p->id == id)) p->hidden = 1;
	}
}

static void removeAt(int level, int x, int y, int layer) {
	audioRemoveAt(level, x, y, layer, NULL);
	statesRemoveAt(level, x, y, layer);
	takeAway(level, x, y, layer, -1);
}

// Drops what the server took away again, so that hours in one busy place cannot fill the list. The GPU must be idle.
static void compactChanges(void) {
	int kept = 0;
	size_t used = 0;
	for (int i = 0; i < dynamicCount; i++) {
		DynamicObject d = dynamicObjects[i];
		if (d.vertexCount == 0) continue;
		size_t bytes = (size_t)d.vertexCount * MESH_VERTEX_SIZE;
		if (d.vertices != dynamicPool + used) memmove(dynamicPool + used, d.vertices, bytes);
		d.vertices = dynamicPool + used;
		used += (bytes + 15) & ~(size_t)15;
		for (int n = 0; n < movingExtra.placeCount; n++) if (!movingExtra.places[n].gone && movingExtra.places[n].dynamic == i) movingExtra.places[n].dynamic = kept;
		dynamicObjects[kept++] = d;
	}
	dynamicCount = kept;
	dynamicUsed = used;
	GSPGPU_FlushDataCache(dynamicPool, (u32)used);
	if (menuOpen) return; // it points into the list below
	kept = 0;
	for (int i = 0; i < pickCount; i++) if (!pickList[i].dynamic || !pickList[i].hidden) pickList[kept++] = pickList[i];
	pickCount = kept;
}

// So that making one object does not go through all the tiles there are, several times over.
static void sceneOnly(int id, int level, int x, int y) {
	const LocDef* d = scene_get_loc(&scene, id);
	const int side = d ? d->width > d->length ? d->width : d->length : 1;
	scene_only(&scene, level, x, y, side > 0 ? side : 1, side > 0 ? side : 1);
}

static void addAt(int id, int level, int plane, int x, int y, int shape, int rotation) {
	if (dynamicCount >= MAX_DYNAMIC || dynamicUsed > DYNAMIC_POOL_SIZE * 3 / 4) compactChanges(); // changes are only applied while the GPU is idle
	if (dynamicCount >= MAX_DYNAMIC) return;
	LocPlacement placement = {id, shape, rotation, level, x, y};
	sceneOnly(id, level, x, y);
	scene_add_loc(&scene, &placement);
	step("add_loc");
	audioAppend(&scene);
	statesAppend(&scene);
	scene_merge(&scene);
	scene_resolve_dynamic(&scene);
	step("add_merge");
	size_t room = (DYNAMIC_POOL_SIZE - dynamicUsed) / MESH_VERTEX_SIZE;
	u8* vertices = dynamicPool + dynamicUsed;
	DynamicObject* made = &dynamicObjects[dynamicCount];
	MeshPiece pieces[MESH_PIECES];
	int pieceCount;
	u32 count = (u32)mesh_emit_tile(&scene, world.palette, level, x, y, vertices, room, pieces, &pieceCount);
	if (count) {
		GSPGPU_FlushDataCache(vertices, count * MESH_VERTEX_SIZE);
		dynamicUsed += ((size_t)count * MESH_VERTEX_SIZE + 15) & ~(size_t)15;
		dynamicObjects[dynamicCount++] = (DynamicObject){vertices, count, level, x, y, SHAPE_LAYERS[shape], id, false, false, 1, 1, 0, {{0}}};
		const LocDef *d = scene_get_loc(&scene, id), *shown = d ? scene_shown_loc(&scene, d) : NULL;
		if (d) {
			made->casts = (shown ? shown : d)->castshadow;
			if (SHAPE_LAYERS[shape] == 2) {
				made->width = (u8)(rotation & 1 ? d->length : d->width);
				made->length = (u8)(rotation & 1 ? d->width : d->length);
			}
			shadowsTouch(x, y);
		}
		memcpy(made->pieces, pieces, sizeof(pieces));
		made->pieceCount = pieceCount;
		movingAppend(dynamicCount - 1, -1, -1);
	}
	if (pickCount < MAX_PICK_OBJECTS) {
		int added = pick_build(&scene, pickList + pickCount, MAX_PICK_OBJECTS - pickCount);
		for (int i = 0; i < added; i++) pickList[pickCount + i].dynamic = 1;
		pickCount += added;
	}
	step("add_rest");
	(void)plane;
	scene_free(&scene);
}

// The server is about to resend this chunk, so it returns to how the map files describe it.
static void resetChunk(int chunkX, int chunkY) {
#ifdef OLD3DS
	streamGiveBack(chunkX, chunkY);
#endif
	audioResetChunk(chunkX, chunkY);
	statesResetChunk(chunkX, chunkY);
	movingResetChunk(chunkX, chunkY);
	for (int i = hiddenCount - 1; i >= 0; i--) {
		const MeshObject* o = hiddenObjects[i].object;
		if (o->x >= chunkX && o->x < chunkX + 8 && o->y >= chunkY && o->y < chunkY + 8) {
			shadowsTouch(o->x, o->y);
			restoreHidden(i);
		}
	}
	for (int i = 0; i < dynamicCount; i++) {
		DynamicObject* d = &dynamicObjects[i];
		if (d->x >= chunkX && d->x < chunkX + 8 && d->y >= chunkY && d->y < chunkY + 8) {
			if (d->vertexCount) shadowsTouch(d->x, d->y);
			d->vertexCount = 0;
		}
	}
	for (int i = 0; i < pickCount; i++) {
		PickObject* p = &pickList[i];
		if (p->tileX >= chunkX && p->tileX < chunkX + 8 && p->tileY >= chunkY && p->tileY < chunkY + 8) p->hidden = p->dynamic;
	}
}

#define CHANGES_MS 8 // in one frame; what is left waits for the next

// What the server puts somewhere needs its models from the card. They are read by the loader before the change is made, for as
// many changes as are waiting, and until then the change waits: a door opens a picture or two later, but nothing stands still.
#define LOCS_AT_ONCE 12
#define LOCS_FILES 48
#define LOCS_WAIT_MS 1500
static struct {
	int count, fileCount;
	int ids[LOCS_AT_ONCE];
	int models[LOCS_FILES];
	Js5Buffer files[LOCS_FILES];
} locsWork;
static bool locsHere = false; // the work is done and belongs to the game
static long locsAskedAt = 0;
static int locsAskedFor = -1;

static void locsRun(ModelSource* models) {
	locsWork.fileCount = 0;
	for (int i = 0; i < locsWork.count; i++) {
		const LocDef* d = scene_get_loc(&scene, locsWork.ids[i]);
		if (d && d->multiLocs) d = scene_shown_loc(&scene, d);
		for (int k = 0; d && k < d->modelCount && locsWork.fileCount < LOCS_FILES; k++) {
			const int id = (int)d->models[k];
			int at = 0;
			while (at < locsWork.fileCount && locsWork.models[at] != id) at++;
			if (id < 0 || at < locsWork.fileCount) continue;
			if (js5_read_group(models->cache, 7, (u32)id, NULL, &locsWork.files[at]) != 0) continue;
			locsWork.models[at] = id;
			locsWork.fileCount++;
		}
	}
}

// Gives a copy, since the next object is often the same.
static int locsTake(uint32_t model, Js5Buffer* out) {
	for (int i = 0; locsHere && i < locsWork.fileCount; i++) {
		if (locsWork.models[i] != (int)model) continue;
		u8* copy = malloc(locsWork.files[i].size + 1);
		if (!copy) return 0;
		memcpy(copy, locsWork.files[i].data, locsWork.files[i].size);
		*out = (Js5Buffer){copy, locsWork.files[i].size};
		return 1;
	}
	return 0;
}

static bool changeHere(int at) {
	const NetLocChange* c = &net.changes[at];
	if (!loaderThread || (c->kind != NET_CHANGE_ADD && c->kind != NET_CHANGE_ANIM)) return true;
	if (locsJob.state == JOB_DONE) {
		__dmb();
		locsJob.state = JOB_IDLE;
		locsHere = true;
	}
	for (int i = 0; locsHere && i < locsWork.count; i++) if (locsWork.ids[i] == c->id) return true;
	if (locsAskedFor != c->id) {
		locsAskedFor = c->id;
		locsAskedAt = nowMs();
	}
	if (nowMs() - locsAskedAt > LOCS_WAIT_MS) return true;
	if (locsJob.state != JOB_IDLE) return false;
	for (int i = 0; i < locsWork.fileCount; i++) free(locsWork.files[i].data);
	locsHere = false;
	locsWork.count = locsWork.fileCount = 0;
	for (int n = 0; n < net.changeCount && locsWork.count < LOCS_AT_ONCE; n++) {
		const NetLocChange* next = &net.changes[(net.changeHead + n) % NET_MAX_CHANGES];
		if (next->kind != NET_CHANGE_ADD && next->kind != NET_CHANGE_ANIM) continue;
		int k = 0;
		while (k < locsWork.count && locsWork.ids[k] != next->id) k++;
		if (k == locsWork.count) locsWork.ids[locsWork.count++] = next->id;
	}
	loaderStart(&locsJob);
	return false;
}

static void applyChanges(void) {
	NetLocChange c;
	u64 began = svcGetSystemTick();
	int lastX = -1, lastY = -1;
	while (net.changeCount > 0) {
		// Many come at once with a new area. What happens on one square, such as a door that turns, is never split.
		const NetLocChange* next = &net.changes[net.changeHead];
		if (!changeHere(net.changeHead)) return;
		bool same = next->x == lastX && next->y == lastY;
		if (lastX >= 0 && !same && svcGetSystemTick() - began > (u64)(CHANGES_MS * CPU_TICKS_PER_MSEC)) return;
		net_next_change(&net, &c);
		lastX = c.x;
		lastY = c.y;
		if (c.kind == NET_CHANGE_RESET) {
			resetChunk(c.x, c.y);
			step("reset_chunk");
			continue;
		}
		if (c.x >= SCENE_SIZE || c.y >= SCENE_SIZE || c.shape > 22) continue;
		int level = actualLevel(c.plane, c.x, c.y);
		if (level >= SCENE_LEVELS) continue;
		if (c.kind == NET_CHANGE_ANIM) {
			movingOnce(c.id, level, c.x, c.y, SHAPE_LAYERS[c.shape], c.shape, c.rotation);
			continue;
		}
		removeAt(level, c.x, c.y, SHAPE_LAYERS[c.shape]);
		step("remove");
		if (c.kind == NET_CHANGE_ADD) addAt(c.id, level, c.plane, c.x, c.y, c.shape, c.rotation);
		changesApplied++;
		panelDirty = true;
	}
}
