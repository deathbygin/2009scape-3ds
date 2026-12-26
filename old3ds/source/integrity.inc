// Runs only in the self-test. Watches the world's geometry for anything overwriting it. The GPU only reads this memory and the game only
// changes it through hideObject, so a part whose fingerprint changes means some other write landed there.
// That separates "the data was damaged" from "the data is fine but the GPU drew it wrongly".

//
// On the Old 3DS squares are built between those that stay, so each chunk has a fingerprint of its own, which it takes along
// as long as it is in the same place.

#define MESH_CHECK_FRAMES 6

static struct {
	const u8* at;
	u32 vertices, indices, hash;
	bool dirty;
} meshPrints[MESH_MAX_CHUNKS];
static u32 meshBlockCount = 0, meshBlockNext = 0;
static long meshCorrupt = 0, meshChecks = 0;
static int meshCheckWait = 0;

static size_t meshChunkBytes(const MeshChunk* c) {
	return (size_t)((const u8*)(c->ground + c->groundCount + c->washCount) - c->vertices);
}

static u32 meshChunkPrint(const MeshChunk* c) {
	const u32* p = (const u32*)(const void*)c->vertices;
	u32 h = 2166136261u;
	for (size_t i = 0; i < meshChunkBytes(c) / 4; i++) h = (h ^ p[i]) * 16777619u;
	return h;
}

static void meshListRememberHook(void);

// The list of chunks is another now. Those that were there keep their fingerprints, unless all have to be taken again.
static void meshPrintsMatch(bool fresh) {
	if (!selfTest) return;
	static __typeof__(meshPrints[0]) before[MESH_MAX_CHUNKS];
	u32 had = fresh ? 0 : meshBlockCount;
	memcpy(before, meshPrints, sizeof(before));
	for (u32 i = 0; i < mesh.chunkCount; i++) {
		const MeshChunk* c = &mesh.chunks[i];
		u32 k = 0;
		while (k < had && (before[k].at != c->vertices || before[k].vertices != c->vertexCount || before[k].indices != c->indexCount)) k++;
		if (k < had) meshPrints[i] = before[k];
		else {
			meshPrints[i].at = c->vertices;
			meshPrints[i].vertices = c->vertexCount;
			meshPrints[i].indices = c->indexCount;
			meshPrints[i].dirty = true;
		}
	}
	meshBlockCount = mesh.chunkCount;
	if (meshBlockNext >= meshBlockCount) meshBlockNext = 0;
	meshListRememberHook();
}

static void meshHashAll(void) {
	meshPrintsMatch(true);
}

static void meshHashLater(void) {
	meshPrintsMatch(true);
}

// The game changed this memory on purpose, so its fingerprint is taken again at the next check.
static void meshMarkChanged(const void* address, size_t size) {
	(void)size;
	if (!selfTest) return;
	for (u32 i = 0; i < meshBlockCount && i < mesh.chunkCount; i++)
		if ((const u8*)address >= mesh.chunks[i].vertices && (const u8*)address < mesh.chunks[i].vertices + meshChunkBytes(&mesh.chunks[i])) meshPrints[i].dirty = true;
}

static bool meshPrintWrong(u32 i) {
	return i < mesh.chunkCount && !meshPrints[i].dirty && meshPrints[i].at == mesh.chunks[i].vertices && meshChunkPrint(&mesh.chunks[i]) != meshPrints[i].hash;
}

static void meshCheckStep(void) {
	if (!selfTest || meshBlockCount == 0 || ++meshCheckWait < MESH_CHECK_FRAMES) return;
	meshCheckWait = 0;
	u32 i = meshBlockNext;
	meshBlockNext = (meshBlockNext + 1) % meshBlockCount;
	meshChecks++;
	if (meshPrintWrong(i) && ++meshCorrupt <= 20) {
		char line[96];
		snprintf(line, sizeof(line), "MESH CORRUPT chunk=%lu of %lu sector=%lu checks=%ld", (unsigned long)i, (unsigned long)meshBlockCount, (unsigned long)mesh.chunks[i].sector, meshChecks);
		testLog(line);
	}
	if (i >= mesh.chunkCount) return;
	meshPrints[i].hash = meshChunkPrint(&mesh.chunks[i]);
	meshPrints[i].dirty = false;
}
