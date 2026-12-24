// Also only for the self-test: what the block check in integrity.inc cannot see. A pool that overran into its
// neighbour shows up in the guard after it, and a damaged draw list would show the world wrongly with every
// vertex intact.

#define GUARD_WORD 0x5A17C0DEu

static u32 meshListHash;
static long guardDamage = 0, listDamage = 0;

static void guardFill(u8* pool, size_t size) {
	if (!pool) return;
	u32* guard = (u32*)(pool + size);
	for (u32 i = 0; i < GUARD_SIZE / 4; i++) guard[i] = GUARD_WORD;
}

static void guardsSet(void) {
	guardFill(meshPool, meshPoolSize);
	guardFill(dynamicPool, DYNAMIC_POOL_SIZE);
	guardFill(npcPool, NPC_POOL_SIZE);
	guardFill(movingPool, MOVING_POOL_SIZE);
}

static int guardBroken(const u8* pool, size_t size) {
	if (!pool) return 0;
	const u32* guard = (const u32*)(pool + size);
	int broken = 0;
	for (u32 i = 0; i < GUARD_SIZE / 4; i++) if (guard[i] != GUARD_WORD) broken++;
	return broken;
}

static u32 meshListFingerprint(void) {
	const u32* p = (const u32*)mesh.chunks;
	size_t words = sizeof(mesh.chunks[0]) * mesh.chunkCount / 4;
	u32 h = 2166136261u;
	for (size_t i = 0; i < words; i++) h = (h ^ p[i]) * 16777619u;
	return h;
}

static void meshListRemember(void) {
	meshListHash = meshListFingerprint();
}

static void integrityQuickCheck(void) {
	int mesh1 = guardBroken(meshPool, meshPoolSize), dynamic = guardBroken(dynamicPool, DYNAMIC_POOL_SIZE), npc = guardBroken(npcPool, NPC_POOL_SIZE) + guardBroken(movingPool, MOVING_POOL_SIZE);
	bool list = meshBlockCount > 0 && meshListFingerprint() != meshListHash;
	if (!mesh1 && !dynamic && !npc && !list) return;
	guardDamage += mesh1 + dynamic + npc;
	if (list) listDamage++;
	if (guardDamage + listDamage > 200) return;
	char line[96];
	snprintf(line, sizeof(line), "DAMAGE guards mesh=%d dynamic=%d npc=%d draw_list=%d", mesh1, dynamic, npc, list);
	testLog(line);
	if (list) meshListRemember();
}

// Goes over everything at once, for the end of a test.
static void integrityFullCheck(const char* when) {
	integrityQuickCheck();
	long bad = 0;
	for (u32 i = 0; i < meshBlockCount; i++) {
		if (!meshBlockDirty[i] && meshBlockFingerprint(i) != meshBlockHash[i]) bad++;
	}
	char line[160];
	snprintf(line, sizeof(line), "integrity %s blocks=%lu bad=%ld guards=%ld draw_list=%ld corrupt_seen=%ld", when, (unsigned long)meshBlockCount, bad, guardDamage, listDamage, meshCorrupt);
	testLog(line);
}

static void meshListRememberHook(void) {
	meshListRemember();
}
