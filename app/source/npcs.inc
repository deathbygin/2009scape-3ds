// NPCs: models are built from the cache when first needed. Triangles are stored once per model, and each
// animation frame adds a full set of corners in the world's own vertex layout. Positions and colours used to be
// in separate buffers, which made these the only draws that changed how the GPU fetches vertices, and hardware only
// showed the flicker with them on.

#define NPC_POOL_SIZE (6656u * 1024)
#define NPC_MODEL_REGION (2560u * 1024) // models get this much, poses the rest, so neither starves the other
#define NPC_BLEND_REGION (384u * 1024)  // poses between two frames, made anew for every picture
#define NPC_BLEND_BANK (NPC_BLEND_REGION / 2) // in one half, while the GPU still draws the last picture from the other
// Poses fill one half at a time. When it is full the other half is reused, so the poses on screen stay valid.
#define NPC_POSE_BANK ((NPC_POOL_SIZE - NPC_MODEL_REGION - NPC_BLEND_REGION) / 2)
#define NPC_MODEL_MAX 160
#define NPC_POSE_SLOTS 4096
#define CLIENT_CYCLE_MS 20.0

typedef struct {
	u64 key;
	const NpcDef* def; // NULL for a player, who has no size scaling
	const EffectDef* effect; // NULL for anything else
	u8* cornerBone;   // what each corner's transparency goes by, NULL if it never changes
	bool clear;       // some of it is, or can become, see-through
	u16* indices;     // GPU memory
	u8* colours;      // four bytes per corner, copied into every pose
	s16* across;      // and the spare number of each
	MeshPiece pieces[MESH_PIECES];
	int pieceCount;
	u8* restPose;     // GPU memory, the unanimated corners
	u32 indexCount, cornerCount;
	u16* cornerVertex; // which model vertex each corner came from
	int vertexCount;
	int32_t *vx, *vy, *vz;
	BoneTable* bones;
	int top;    // height above the feet, in game units
	int radius; // reach from the centre line, in game units
	s16 restReach[6]; // how far it goes each way at rest: west, east, south, north, up and down. Poses have theirs 16 bytes before them
	size_t poolBytes; // indices and restPose together, one after the other
} NpcModel;

typedef struct {
	u32 keyA, keyB; // keyA is 0 when the slot is free
	u8* positions;
} NpcPoseSlot;

static NpcModel npcModels[NPC_MODEL_MAX];
static int npcModelCount = 0;
static NpcPoseSlot npcPoses[NPC_POSE_SLOTS];
static int npcPoseCount = 0;
static u8* npcPool = NULL;
static size_t npcPoolBottom = 0, npcPoolTop = NPC_POOL_SIZE; // models grow up from the start, poses down from their half's end
static int npcPoseBank = 1;
static long npcModelsBuilt = 0, npcPosesBuilt = 0, npcPoolResets = 0;
static long npcPoseLost = 0; // poses still in use when their memory was reused
static int npcsDrawn = 0;
static double npcCycleMs = 0;
static int32_t* poseScratch = NULL;
static int poseScratchSize = 0;
static u8* colourScratch = NULL;
static u32 colourScratchSize = 0;
static long fadedPoses = 0; // for the self-test

// A full pool cannot be emptied while a frame is being built: draws already queued still read it, and the GPU
// reads them after the frame ends. So a reset waits here until the GPU has finished and no draw is queued.
static void movingUpdate(void);
static void blendUpdate(void);
static int blendBank = 0;
static bool blendReady = false; // people are posed for the picture that is about to begin
static bool npcPoseResetWanted = false, npcModelResetWanted = false;

static const NpcDef* npcShown(int type) {
	if (!mainModels.cache) return NULL;
	return scene_shown_npc(&mainModels, scene_get_npc(&mainModels, type));
}

static const NpcModel* findNpcModel(u64 key) {
	for (int i = 0; i < npcModelCount; i++) if (npcModels[i].key == key) return &npcModels[i];
	return NULL;
}

static int npcModelTop(u64 key) {
	const NpcModel* m = findNpcModel(key);
	return m && m->top > 0 ? m->top : 200;
}

static size_t poseBankStart(void) {
	return NPC_MODEL_REGION + NPC_BLEND_REGION + (size_t)npcPoseBank * NPC_POSE_BANK;
}

static bool poseInBank(const u8* pose) {
	const u8* start = npcPool + poseBankStart();
	return pose && pose >= start && pose < start + NPC_POSE_BANK;
}

static void dropPoseInBank(NetNpc* n) {
	if (poseInBank(n->effectPose)) n->effectPose = NULL;
	if (!poseInBank(n->pose)) return;
	n->pose = NULL;
	npcPoseLost++;
}

static void dropEffectPoses(void);

// Starts filling the other half. Clearing every pose here would draw everyone unanimated for a frame.
static void switchPoseBank(void) {
	memset(npcPoses, 0, sizeof(npcPoses));
	npcPoseCount = 0;
	npcPoseBank ^= 1;
	npcPoolTop = poseBankStart() + NPC_POSE_BANK;
	for (int i = 0; i < net.npcCount; i++) dropPoseInBank(&net.npcs[i]);
	for (int i = 0; i < net.playerCount; i++) dropPoseInBank(&net.players[i]);
	dropPoseInBank(&net.self);
	dropEffectPoses();
	npcPoolResets++;
}

static void freeModelParts(NpcModel* m) {
	free(m->cornerVertex);
	free(m->colours);
	free(m->across);
	free(m->cornerBone);
	free(m->vx);
	free(m->vy);
	free(m->vz);
	anim_free_bones(m->bones);
}

static bool groundUses(u64 key);
static bool effectsUse(u64 key);

static bool modelInUse(u64 key) {
	if (net.self.hasModel && net.self.modelKey == key) return true;
	for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].hasModel && net.npcs[i].modelKey == key) return true;
	for (int i = 0; i < net.playerCount; i++) if (net.players[i].hasModel && net.players[i].modelKey == key) return true;
	return groundUses(key) || effectsUse(key);
}

// A still pose is part of the model, which is about to move. Without a pose the model's own is drawn, wherever it is.
static void dropStillPose(NetNpc* n) {
	const u8* pose = n->pose;
	if (pose && pose >= npcPool && pose < npcPool + NPC_MODEL_REGION) n->pose = NULL;
}

// Makes room by dropping the models of those who have left. Everyone still here keeps theirs, so nobody vanishes.
static void compactModels(void) {
	int kept = 0;
	size_t to = 0;
	for (int i = 0; i < npcModelCount; i++) {
		NpcModel m = npcModels[i];
		if (!m.indexCount || !modelInUse(m.key)) {
			freeModelParts(&m);
			continue;
		}
		u8* from = (u8*)m.indices;
		size_t restAt = (size_t)(m.restPose - from);
		if (from != npcPool + to) memmove(npcPool + to, from, m.poolBytes);
		m.indices = (u16*)(npcPool + to);
		m.restPose = npcPool + to + restAt;
		to += m.poolBytes;
		npcModels[kept++] = m;
	}
	npcModelCount = kept;
	npcPoolBottom = to;
	if (to) GSPGPU_FlushDataCache(npcPool, to);
	// Poses are found by their model's place in the list, which has changed. Those being shown stay where they are.
	memset(npcPoses, 0, sizeof(npcPoses));
	npcPoseCount = 0;
	for (int i = 0; i < net.npcCount; i++) dropStillPose(&net.npcs[i]);
	for (int i = 0; i < net.playerCount; i++) dropStillPose(&net.players[i]);
	dropStillPose(&net.self);
	npcPoolResets++;
}

static u8* poolAllocModel(size_t bytes) {
	bytes = (bytes + 15) & ~(size_t)15;
	if (bytes > NPC_MODEL_REGION - npcPoolBottom) return NULL;
	u8* out = npcPool + npcPoolBottom;
	npcPoolBottom += bytes;
	return out;
}

static u8* poolAllocPose(size_t bytes) {
	bytes = ((bytes + 15) & ~(size_t)15) + 16;
	if (bytes > npcPoolTop - poseBankStart()) return NULL;
	npcPoolTop -= bytes;
	return npcPool + npcPoolTop + 16;
}

// The position and colour of each corner, after the NPC's size scaling.
static void writeCorners(const NpcModel* m, int32_t* vx, int32_t* vy, int32_t* vz, const u8* colours, u8* out) {
	if (m->effect) scene_shape_effect(vx, vy, vz, m->vertexCount, m->effect);
	if (m->def) scene_resize_npc(vx, vy, vz, m->vertexCount, m->def);
	// A word at a time, since this runs for thousands of corners in every picture.
	u32* to = (u32*)out;
	const u32* colour = (const u32*)colours;
	for (u32 k = 0; k < m->cornerCount; k++) {
		int v = m->cornerVertex[k];
		*to++ = ((u32)vx[v] & 0xFFFF) | (u32)vy[v] << 16;
		*to++ = ((u32)vz[v] & 0xFFFF) | (u32)m->across[k] << 16;
		*to++ = *colour++;
	}
}

static void poseReach(const NpcModel* m, const int32_t* vx, const int32_t* vy, const int32_t* vz, s16* out) {
	int west = 32767, east = -32768, south = 32767, north = -32768, up = 32767, down = -32768;
	for (int i = 0; i < m->vertexCount; i++) {
		if (vx[i] < west) west = vx[i];
		if (vx[i] > east) east = vx[i];
		if (vz[i] < south) south = vz[i];
		if (vz[i] > north) north = vz[i];
		if (vy[i] < up) up = vy[i];
		if (vy[i] > down) down = vy[i];
	}
	out[0] = (s16)west;
	out[1] = (s16)east;
	out[2] = (s16)south;
	out[3] = (s16)north;
	out[4] = (s16)up;
	out[5] = (s16)down;
}

static void writePose(const NpcModel* m, int32_t* vx, int32_t* vy, int32_t* vz, const u8* colours, u8* out) {
	writeCorners(m, vx, vy, vz, colours, out);
}

static bool copyToScratch(const NpcModel* m) {
	if (m->vertexCount > poseScratchSize) {
		int32_t* grown = realloc(poseScratch, (size_t)m->vertexCount * 3 * 4);
		if (!grown) return false;
		poseScratch = grown;
		poseScratchSize = m->vertexCount;
	}
	size_t bytes = (size_t)m->vertexCount * 4;
	memcpy(poseScratch, m->vx, bytes);
	memcpy(poseScratch + poseScratchSize, m->vy, bytes);
	memcpy(poseScratch + poseScratchSize * 2, m->vz, bytes);
	return true;
}

// The colours of a pose, which only differ from the model's own while something of it fades.
static const u8* fadedColours(const u8* colours, u32 count, const u8* cornerBone, const AnimStep* motion, const AnimStep* action) {
	if (!cornerBone) return colours;
	if (count > colourScratchSize) {
		u8* grown = realloc(colourScratch, (size_t)count * 4);
		if (!grown) return colours;
		colourScratch = grown;
		colourScratchSize = count;
	}
	memcpy(colourScratch, colours, (size_t)count * 4);
	anim_apply_alpha_both(motion, action, cornerBone, colourScratch, (int)count);
	if (selfTest && memcmp(colourScratch, colours, (size_t)count * 4) != 0) fadedPoses++;
	return colourScratch;
}

static const u8* poseColours(const NpcModel* m, const AnimStep* motion, const AnimStep* action) {
	return fadedColours(m->colours, m->cornerCount, m->cornerBone, motion, action);
}

// Only for the start of a frame, when the GPU is idle.
static void brightnessUpdate(void);
static int brightnessShown;

// Most pictures need none of the memory the GPU is using changed, and then people are posed while it works.
static void poseAhead(void) {
	blendReady = !npcModelResetWanted && !npcPoseResetWanted;
	if (blendReady) blendUpdate();
}

static void applyPoolResets(void) {
	brightnessUpdate();
	if (npcModelResetWanted) compactModels();
	if (npcPoseResetWanted) switchPoseBank();
	npcModelResetWanted = npcPoseResetWanted = false;
	if (!blendReady) blendUpdate();
	blendReady = false;
	movingUpdate();
}

#define NO_ROOM_RETRY_MS 5000

// The body being built, by the loader while the job is queued and by the game otherwise.
static struct {
	u64 key;
	const NpcDef* def;
	const ObjDef* item;
	const EffectDef* effect;
	PlayerLook look;
	bool player;
	NpcModel model;
	u16* indices;
	bool failed;   // for want of memory
	bool madeRoom; // room has been made for it once already
	int fades;     // from anim_fade_labels
	u8 labels[256];
} body;
static long noRoomAt = 0; // when someone last had to be left out

// Reads, joins and lights the models, and works out everything that does not need the GPU's memory.
static void bodyRun(ModelSource* models) {
	NpcModel m;
	memset(&m, 0, sizeof(m));
	m.key = body.key;
	m.def = body.def;
	m.effect = body.effect;
	body.indices = NULL;
	model_short = 0;
	SceneBase* b = body.effect ? scene_build_effect(models, body.effect) : body.item ? scene_build_item(models, body.item) : body.player ? scene_build_player(models, &body.look) : scene_build_npc(models, body.def);
	if (b) {
		size_t corners = (size_t)b->triangleCount * 3;
		m.cornerVertex = malloc(corners * 2 + 2);
		m.colours = malloc(corners * 4 + 4);
		m.across = malloc(corners * 2 + 2);
		body.indices = malloc(corners * 2 + 2);
		bool wantsBone = b->triangleBones && (body.effect || body.fades);
		if (wantsBone) m.cornerBone = malloc(corners + 1);
		bool gotBone = m.cornerBone != NULL;
		int count = m.cornerVertex && m.colours && m.across && body.indices ? mesh_index_model(models, world.palette, b, m.cornerVertex, m.cornerBone, body.effect ? NULL : body.labels, m.across, m.colours, body.indices, &m.indexCount, m.pieces, &m.pieceCount) : -1;
		if (count > 0) {
			m.cornerCount = (u32)count;
			m.vertexCount = b->vertexCount;
			m.vx = b->vx;
			m.vy = b->vy;
			m.vz = b->vz;
			b->vx = b->vy = b->vz = NULL;
			m.bones = anim_build_bones(b->vertexBones, b->vertexCount);
			if (!body.effect && m.cornerBone) {
				int k = 0;
				while (k < count && m.cornerBone[k] == body.fades - 1) k++;
				if (k == count) {
					free(m.cornerBone);
					m.cornerBone = NULL;
				}
			}
			m.clear = m.cornerBone != NULL;
			for (int k = 0; k < count && !m.clear; k++) m.clear = m.colours[k * 4 + 3] < 254;
			for (int k = 0; k < m.pieceCount; k++) if (textureHasHoles(m.pieces[k].texture)) m.clear = true;
			for (int v = 0; v < m.vertexCount; v++) {
				int reach = (int)sqrtf((float)(m.vx[v] * m.vx[v] + m.vz[v] * m.vz[v]));
				if (-m.vy[v] > m.top) m.top = -m.vy[v];
				if (reach > m.radius) m.radius = reach;
			}
		} else {
			m.indexCount = 0;
		}
		if (count <= 0 && corners > 0 && !(m.cornerVertex && m.colours && m.across && body.indices)) model_short = 1;
		if ((count > 0 && !m.bones && b->vertexBones) || (wantsBone && !gotBone)) model_short = 1;
		scene_free_base(b);
	}
	body.failed = model_short;
	if (body.failed) readFailed("body", (int)body.key);
	body.model = m;
}

// Which parts of it can fade goes by the skeleton, and that comes with its animations. False while they are being read.
static void requestFrames(int id);

static bool bodyLabels(const BasDef* bas) {
	body.fades = 0;
	int id = !bas ? -1 : bas->idle >= 0 ? bas->idle : bas->walk;
	if (id < 0) return true;
	if (!seqHere(id)) return false;
	const SeqDef* s = anim_get_seq(id);
	int missing = -1;
	if (!s || !s->frames || s->frameCount < 1) return true;
	if (!anim_frame_ready(s, 0, &missing)) {
		requestFrames(missing);
		return false;
	}
	body.fades = anim_fade_labels(s, body.labels);
	return true;
}

// Asks for a body, unless another is still being built. Whoever needs it asks again every frame.
static void requestBody(u64 key, const NpcDef* d, const PlayerLook* look, const ObjDef* item) {
	if (!npcPool || bodyJob.state != JOB_IDLE || retryWaits(RETRY_BODY, 0) || prefs[1] != brightnessShown || (!d && !look && !item)) return;
	body.effect = NULL;
	if (!bodyLabels(d ? anim_get_bas(d->basId) : look ? anim_get_bas(look->basId) : NULL)) return;
	body.key = key;
	body.def = d;
	body.item = item;
	body.player = look != NULL;
	if (look) {
		body.look = *look;
	}
	body.madeRoom = false;
	loaderStart(&bodyJob);
}

static void requestEffect(u64 key, const EffectDef* d) {
	if (!npcPool || bodyJob.state != JOB_IDLE || retryWaits(RETRY_BODY, 0) || prefs[1] != brightnessShown) return;
	body.key = key;
	body.def = NULL;
	body.item = NULL;
	body.player = false;
	body.effect = d;
	body.madeRoom = false;
	loaderStart(&bodyJob);
}

// Puts a finished body into the GPU's memory.
static void collectBody(void) {
	if (bodyJob.state != JOB_DONE || npcModelResetWanted) return;
	__dmb();
	NpcModel* m = &body.model;
	if (body.failed) {
		freeModelParts(m);
		free(body.indices);
		body.indices = NULL;
		retryLater(RETRY_BODY, 0);
		bodyJob.state = JOB_IDLE;
		return;
	}
	size_t indexBytes = ((size_t)m->indexCount * 2 + 15) & ~(size_t)15, cornerBytes = ((size_t)m->cornerCount * VERT_SIZE + 15) & ~(size_t)15;
	bool full = npcModelCount == NPC_MODEL_MAX || (m->indexCount && indexBytes + cornerBytes > NPC_MODEL_REGION - npcPoolBottom);
	if (full && !body.madeRoom) {
		body.madeRoom = true;
		npcModelResetWanted = true; // it is tried again once that is done
		return;
	}
	if (full) {
		// Everyone here does not fit. This one is left out for now, rather than all of them taking turns.
		freeModelParts(m);
		memset(m, 0, sizeof(*m));
		m->key = body.key;
		noRoomAt = nowMs();
	}
	if (m->indexCount) {
		m->indices = (u16*)poolAllocModel(indexBytes);
		m->restPose = poolAllocModel(cornerBytes);
		m->poolBytes = indexBytes + cornerBytes;
		memcpy(m->indices, body.indices, (size_t)m->indexCount * 2);
		GSPGPU_FlushDataCache(m->indices, indexBytes);
		if (copyToScratch(m)) {
			writePose(m, poseScratch, poseScratch + poseScratchSize, poseScratch + poseScratchSize * 2, m->colours, m->restPose);
			poseReach(m, poseScratch, poseScratch + poseScratchSize, poseScratch + poseScratchSize * 2, m->restReach);
		}
		npcModelsBuilt++;
	}
	free(body.indices);
	body.indices = NULL;
	if (npcModelCount < NPC_MODEL_MAX) npcModels[npcModelCount++] = *m;
	else freeModelParts(m);
	bodyJob.state = JOB_IDLE;
}

// Animations come in sets of frames, each a read from the SD card.
static int framesId;
static AnimFrameset* framesRead = NULL;
static int framesBad = 0; // it could not be read this time
static long framesTestFail = 0; // for the self-test: so many reads fail
static long framesFailed = 0; // reads that came to nothing, mostly for want of memory

static void framesRun(ModelSource* models) {
	(void)models;
	framesRead = anim_read_frameset(framesId, &framesBad);
	if (framesTestFail > 0) {
		framesTestFail--;
		anim_free_frameset(framesRead);
		framesRead = NULL;
		framesBad = 1;
	}
	if (framesBad) readFailed("animation", framesId); // here, since the card is too slow for the game to wait for
}

static void requestFrames(int id) {
	if (framesJob.state != JOB_IDLE || retryWaits(RETRY_FRAMES, id)) return;
	framesId = id;
	loaderStart(&framesJob);
}

// Drops every loaded animation.
static void forgetAnimations(void) {
	loaderWait(&framesJob);
	if (framesJob.state == JOB_DONE) {
		anim_free_frameset(framesRead);
		framesRead = NULL;
		framesJob.state = JOB_IDLE;
	}
	anim_clear_framesets();
}

static void collectFrames(void) {
	if (framesJob.state != JOB_DONE) return;
	__dmb();
	if (framesBad) {
		framesFailed++;
		retryLater(RETRY_FRAMES, framesId); // whoever needs it keeps their last pose until then
	} else {
		anim_add_frameset(framesId, framesRead);
	}
	framesRead = NULL;
	framesJob.state = JOB_IDLE;
}

// Returns the positions for a pose, building them if needed. NULL means not ready yet.
static const u8* npcPose(const NpcModel* m, const SeqDef* primary, int primaryFrame, const SeqDef* secondary, int secondaryFrame) {
	if (!primary && !secondary) return m->restPose;
	if (!m->bones && !m->cornerBone) return m->restPose;
	// Asked first, so that the frames of a pose made long ago count as used too.
	int missing = -1;
	bool here = anim_frame_ready(primary, primaryFrame, &missing) & anim_frame_ready(secondary, secondaryFrame, &missing);
	int slot = (int)(m - npcModels);
	u32 keyA = (u32)(slot + 1) << 16 | (u32)(primary ? primary->id + 1 : 0);
	u32 keyB = (u32)(secondaryFrame & 0xFF) << 24 | (u32)(secondary ? secondary->id + 1 : 0) << 8 | (u32)(primaryFrame & 0xFF);
	u32 at = (keyA * 2654435761u ^ keyB * 40503u) % NPC_POSE_SLOTS;
	while (npcPoses[at].keyA) {
		if (npcPoses[at].keyA == keyA && npcPoses[at].keyB == keyB) return npcPoses[at].positions;
		at = (at + 1) % NPC_POSE_SLOTS;
	}

	if (!here) {
		requestFrames(missing);
		return NULL;
	}

	size_t bytes = (size_t)m->cornerCount * VERT_SIZE;
	if (npcPoseCount >= NPC_POSE_SLOTS * 3 / 4 || bytes + 32 > npcPoolTop - poseBankStart()) {
		npcPoseResetWanted = true; // the entity keeps its last pose for this one frame
		return NULL;
	}
	u8* out = poolAllocPose(bytes);
	if (!out || !copyToScratch(m)) return NULL;
	int32_t *vx = poseScratch, *vy = poseScratch + poseScratchSize, *vz = poseScratch + poseScratchSize * 2;
	anim_apply_pose(m->bones, vx, vy, vz, primary, primaryFrame, secondary, secondaryFrame);
	writePose(m, vx, vy, vz, poseColours(m, &(AnimStep){primary, primaryFrame, -1, 0}, &(AnimStep){secondary, secondaryFrame, -1, 0}), out);
	poseReach(m, vx, vy, vz, (s16*)(void*)(out - 16));
	npcPoses[at] = (NpcPoseSlot){keyA, keyB, out};
	npcPoseCount++;
	npcPosesBuilt++;
	return out;
}

// Protocol.animateNpc: a new action replaces the current one unless the current one matters more.
static void entitySound(const NetNpc* n, const SeqDef* s, int frame) {
	seqSound(s, frame, n->viewX, n->viewY, n == &net.self);
}

// The server asks for a long action again at about the time it ends: a swing of a pickaxe takes 8.8 seconds, and it is asked
// for every 9. The original does nothing with that while the last one is still playing, and once the game is a moment behind,
// after a slow frame or a late message, they stand still for all of the next one. So one that comes this near the
// end counts, and plays once more after it.
#define SEQ_AGAIN_CYCLES 50

static bool seqNearlyOver(const NetNpc* n, const SeqDef* s) {
	if (s->replaycount != 1 || !s->frames || n->seqDelay > 0) return false;
	int left = -n->seqClock, all = 0;
	for (int i = 0; i < s->frameCount; i++) {
		all += s->delays[i];
		if (i >= n->seqFrame) left += s->delays[i];
	}
	return left <= SEQ_AGAIN_CYCLES && left <= all / 2; // a short one that has hardly begun is not asked for twice
}

static void startSeq(NetNpc* n, int id, int delay) {
	const SeqDef* next = id == -1 ? NULL : anim_get_seq(id);
	if (n->seqId == id && id != -1) {
		if (next && next->exactmove == 1) {
			n->seqFrame = 0;
			n->seqClock = 0;
			n->seqReplay = 0;
			n->seqDelay = delay;
			entitySound(n, next, 0);
		} else if (next && next->exactmove == 2) {
			n->seqReplay = 0;
			n->seqAgain = seqNearlyOver(n, next);
		}
		return;
	}
	const SeqDef* current = n->seqId == -1 ? NULL : anim_get_seq(n->seqId);
	if (id == -1 || n->seqId == -1 || !current || (next && next->priority >= current->priority)) {
		n->seqId = id;
		n->seqFrame = 0;
		n->seqClock = 0;
		n->seqReplay = 0;
		n->seqDelay = delay;
		n->seqAgain = 0;
		n->actionSteps = n->pathCount;
		entitySound(n, next, 0);
	}
}

// NpcList.processAnimations, for the movement and action animations.
static void tickAnimations(NetNpc* n) {
	if (n->moveSeq != -1 && seqHere(n->moveSeq)) {
		const SeqDef* s = anim_get_seq(n->moveSeq);
		if (!s || !s->frames) {
			n->moveSeq = -1;
		} else {
			n->moveClock++;
			if (n->moveFrame < s->frameCount && n->moveClock > s->delays[n->moveFrame]) {
				n->moveClock = 1;
				n->moveFrame++;
				entitySound(n, s, n->moveFrame);
			}
			if (n->moveFrame >= s->frameCount) {
				n->moveFrame = 0;
				n->moveClock = 0;
				entitySound(n, s, 0);
			}
		}
	}
	if (n->seqId != -1 && n->seqDelay <= 1 && n->actionSteps > 0 && !n->slideClock) {
		const SeqDef* s = anim_get_seq(n->seqId);
		if (s && s->looptype == 1) { // waits until they have walked what they had to when it began
			n->seqDelay = 1;
			return;
		}
	}
	if (n->seqId != -1 && n->seqDelay == 0) {
		const SeqDef* s = anim_get_seq(n->seqId);
		if (!s || !s->frames) {
			n->seqId = -1;
		} else {
			n->seqClock++;
			if (n->seqFrame < s->frameCount && n->seqClock > s->delays[n->seqFrame]) {
				n->seqClock = 1;
				n->seqFrame++;
				entitySound(n, s, n->seqFrame);
			}
			if (n->seqFrame >= s->frameCount && n->seqAgain) {
				n->seqAgain = n->seqFrame = 0;
				entitySound(n, s, 0);
			} else if (n->seqFrame >= s->frameCount) {
				n->seqFrame -= s->replayoff;
				n->seqReplay++;
				if (n->seqReplay >= s->replaycount || n->seqFrame < 0 || n->seqFrame >= s->frameCount) n->seqId = -1;
				else entitySound(n, s, n->seqFrame);
			}
		}
	}
	if (n->seqDelay > 0) n->seqDelay--;
}

// NpcList.processMovement. Each axis goes its own way at the same speed, so a corner is walked round and not cut.
// No one in this version's data creeps or picks up speed slowly, so those parts are left out.
static void walkStep(NetNpc* n, const BasDef* b, int size, int turnSpeed, bool turnsFreely) {
	n->moveSeq = b->idle;
	if (n->pathCount == 0) {
		n->catchUp = 0;
		return;
	}
	if (n->seqId != -1 && n->seqDelay == 0) {
		const SeqDef* s = anim_get_seq(n->seqId);
		if (s && (n->actionSteps > 0 ? s->looptype == 0 : s->movetype == 0)) { // it holds them where they are
			n->catchUp++;
			return;
		}
	}
	int last = n->pathCount - 1, x = n->fineX, y = n->fineY;
	int toX = (last ? n->pathX[last] : n->x) * 128 + size * 64, toY = (last ? n->pathY[last] : n->y) * 128 + size * 64;
	if (abs(toX - x) > 256 || abs(toY - y) > 256) {
		n->fineX = n->lastX = toX;
		n->fineY = n->lastY = toY;
		return;
	}
	if (toX > x) n->angle = toY > y ? 1280 : toY < y ? 1792 : 1536;
	else if (toX < x) n->angle = toY > y ? 768 : toY < y ? 256 : 512;
	else if (toY != y) n->angle = toY > y ? 1024 : 0;
	int difference = (n->angle - (int)n->viewAngle) & 2047;
	if (difference > 1024) difference -= 2048;
	int walk = b->walkTurn, run = b->runTurn;
	if (difference >= -256 && difference <= 256) {
		walk = b->walk;
		run = b->run;
	} else if (difference >= 256 && difference < 768) {
		walk = b->walkCW;
		run = b->runCW;
	} else if (difference >= -768 && difference <= -256) {
		walk = b->walkCCW;
		run = b->runCCW;
	}
	if (walk == -1) {
		walk = b->walk;
		run = b->run;
	}
	int speed = 4, slack = turnsFreely ? 1 : 2; // slack is how many tiles behind they may be before they hurry
	if (!turnsFreely && difference != 0 && n->faceEntity == -1 && turnSpeed != 0) speed = 2;
	if (n->pathCount > slack) speed = 6;
	if (n->pathCount > slack + 1) speed = 8;
	if (n->catchUp > 0 && n->pathCount > 1) {
		speed = 8;
		n->catchUp--;
	}
	int pace = n->pathSpeed[last];
	if (pace == 2) speed *= 2;
	else if (pace == 0) speed /= 2;
	n->moveSeq = speed >= 8 && b->run != -1 ? (run != -1 ? run : b->run) : walk;
	n->fineX = x < toX ? (x + speed > toX ? toX : x + speed) : (x - speed < toX ? toX : x - speed);
	n->fineY = y < toY ? (y + speed > toY ? toY : y + speed) : (y - speed < toY ? toY : y - speed);
	if (n->fineX == toX && n->fineY == toY) {
		n->pathCount--;
		if (n->actionSteps > 0) n->actionSteps--;
	}
}

static int angleTowards(float fromX, float fromY, float toX, float toY) {
	return (int)(atan2f(fromX - toX, fromY - toY) * 325.949f) & 2047;
}

// NpcList.processFacing, without the smooth acceleration a few large NPCs use.
static void tickFacing(NetNpc* n, const BasDef* b, int speed) {
	if (speed == 0) return;
	if (n->faceEntity >= 32768) {
		int id = n->faceEntity - 32768;
		const NetNpc* other = id == net.selfId ? &net.self : NULL;
		for (int i = 0; i < net.playerCount && !other; i++) if (net.players[i].index == id) other = &net.players[i];
		if (other && (other->fineX != n->fineX || other->fineY != n->fineY)) n->angle = angleTowards(n->fineX, n->fineY, other->fineX, other->fineY);
	} else if (n->faceEntity != -1) {
		for (int i = 0; i < net.npcCount; i++) {
			const NetNpc* other = &net.npcs[i];
			if (other->index != n->faceEntity) continue;
			if (other->fineX != n->fineX || other->fineY != n->fineY) n->angle = angleTowards(n->fineX, n->fineY, other->fineX, other->fineY);
			break;
		}
	}
	if ((n->faceX != 0 || n->faceY != 0) && (n->pathCount == 0 || n->catchUp > 0)) {
		int x = (n->faceX - (net.zoneX - 6) * 16) * 64, y = (n->faceY - (net.zoneY - 6) * 16) * 64;
		if (x != n->fineX || y != n->fineY) n->angle = angleTowards(n->fineX, n->fineY, x, y);
		n->faceX = n->faceY = 0;
	}
	int current = (int)n->viewAngle, difference = (n->angle - current) & 2047;
	if (difference == 0) {
		n->turnCounter = 0;
		return;
	}
	n->turnCounter++;
	bool turning = true, left = difference > 1024;
	current += left ? -speed : speed;
	if (difference < speed || difference > 2048 - speed) {
		current = n->angle;
		turning = false;
	}
	n->viewAngle = (float)(current & 2047);
	if (b->idle == n->moveSeq && (n->turnCounter > 25 || turning)) {
		int turn = left ? b->standCCW : b->standCW;
		n->moveSeq = turn != -1 ? turn : b->walk;
	}
}

static long slidesSeen = 0; // for the self-test

static void updateGround(void);
static void updateEffects(double frameMs, int cycles);
static void drawEffects(const C3D_Mtx* mvp, float limit);
static void drawGroundItems(const C3D_Mtx* mvp, float limit);
static void drawModelAt(const NpcModel* m, const void* pose, float x, float y, float ground, float angleUnits, const C3D_Mtx* mvp, float limit);

// Where a model is drawn. height is upwards in game units, and pitch tips it before it is turned.
typedef struct {
	float x, y, height;
	int yaw, pitch, roll; // roll tips it sideways, after the pitch
	float rise; // how far up it is in its own space, which tips with it
} Placing;

static void drawModelPlaced(const NpcModel* m, const void* pose, const Placing* at, const C3D_Mtx* mvp, float limit);

#define SLIDE_HOLD 60 // cycles to stay where a slide ended, until the server says so too

// NpcList.lerpToForceMoveStart and lerpToForceMoveDest. The original only moves someone when the frame of their animation
// changes. Here it is every cycle, since that jerks the view of a camera that is right on the player.
static bool slideEntity(NetNpc* n, float half, int cycles) {
	if (n->slideNew) {
		n->slideNew = 0;
		n->slideClock = 1;
		n->slideHold = 0;
	}
	int left = (net.zoneX - 6) * 8, low = (net.zoneY - 6) * 8;
	float fromX = n->slideFromX - left + half, fromY = n->slideFromY - low + half, toX = n->slideToX - left + half, toY = n->slideToY - low + half;
	if (n->slideHold > 0) {
		// The server moves them there itself at about this time. Until then they would seem to walk back.
		bool there = fabsf(n->x + half - toX) < 0.01f && fabsf(n->y + half - toY) < 0.01f, here = fabsf(n->x + half - fromX) < 0.01f && fabsf(n->y + half - fromY) < 0.01f;
		n->slideHold = there || !here || n->slideHold <= cycles ? 0 : n->slideHold - cycles;
		return n->slideHold > 0;
	}
	if (!n->slideClock) return false;
	for (int c = 0; c < cycles && n->slideClock; c++) {
		int clock = n->slideClock++;
		if (clock < n->slideStart) {
			n->viewX += (fromX - n->viewX) / (float)(n->slideStart - clock);
			n->viewY += (fromY - n->viewY) / (float)(n->slideStart - clock);
		} else {
			int length = n->slideEnd - n->slideStart;
			float part = length > 0 ? (float)(clock - n->slideStart) / (float)length : 1.0f;
			if (part > 1.0f) part = 1.0f;
			n->viewX = fromX + (toX - fromX) * part;
			n->viewY = fromY + (toY - fromY) * part;
			n->viewAngle = (float)n->slideAngle;
		}
		n->angle = n->slideAngle;
		if (clock < n->slideEnd) continue;
		n->slideClock = 0;
		n->slideHold = SLIDE_HOLD;
		n->pathCount = 1; // on from there to where the server last put them
		n->actionSteps = 0;
	}
	n->catchUp = 0;
	n->fineX = n->lastX = (int)lroundf(n->viewX * 128.0f);
	n->fineY = n->lastY = (int)lroundf(n->viewY * 128.0f);
	return true;
}

static void standOnTile(NetNpc* n, int size) {
	n->fineX = n->lastX = n->x * 128 + size * 64;
	n->fineY = n->lastY = n->y * 128 + size * 64;
	n->pathCount = n->actionSteps = n->catchUp = 0;
}

// NpcList.processEntity: moves, turns and animates someone. The original draws them where the last client cycle left
// them. Here they are drawn on the way there, since a picture does not take a whole number of cycles.
static void advanceEntity(NetNpc* n, const BasDef* bas, int size, int turnSpeed, bool turnsFreely, int cycles) {
	const SeqDef* playing = n->seqId != -1 ? anim_get_seq(n->seqId) : NULL;
	if (n->pathNew && playing && playing->movetype == 1) n->seqId = -1; // any step puts an end to it
	n->pathNew = 0;
	if (n->pendingSeq != NET_NO_SEQ && seqHere(n->pendingSeq)) {
		startSeq(n, n->pendingSeq, n->pendingDelay);
		n->pendingSeq = NET_NO_SEQ;
	}
	if (!n->placed || n->jumped) {
		standOnTile(n, size);
		n->viewX = n->fineX / 128.0f;
		n->viewY = n->fineY / 128.0f;
	}
	if (!n->placed) n->viewAngle = turnSpeed == 0 ? 0 : (float)n->angle;
	n->placed = 1;
	n->jumped = 0;
	bool slides = slideEntity(n, size * 0.5f, cycles);
	if (slides) {
		n->faceX = n->faceY = 0;
		slidesSeen++;
	}
	// The edge of the area, where the original gives up on walking too.
	int edge = n == &net.self ? 12 : 1;
	for (int c = 0; c < cycles; c++) {
		if (slides) {
			n->moveSeq = bas->idle;
		} else {
			n->lastX = n->fineX;
			n->lastY = n->fineY;
			walkStep(n, bas, size, turnSpeed, turnsFreely);
			if (n->fineX < edge * 128 || n->fineY < edge * 128 || n->fineX >= (104 - edge) * 128 || n->fineY >= (104 - edge) * 128) standOnTile(n, size);
		}
		tickFacing(n, bas, turnSpeed);
		tickAnimations(n);
	}
	if (slides) return;
	float part = (float)(npcCycleMs / CLIENT_CYCLE_MS);
	if (part > 1.0f) part = 1.0f;
	n->viewX = (n->lastX + (n->fineX - n->lastX) * part) / 128.0f;
	n->viewY = (n->lastY + (n->fineY - n->lastY) * part) / 128.0f;
}

// What someone is doing: how they stand or move, and an action over it. Either can have no sequence.
static void entitySteps(const NetNpc* n, const BasDef* bas, AnimStep* motion, AnimStep* action) {
	const SeqDef* a = n->seqId != -1 && n->seqDelay == 0 && seqHere(n->seqId) ? anim_get_seq(n->seqId) : NULL;
	const SeqDef* m = !seqHere(n->moveSeq) || n->moveSeq == -1 || (n->moveSeq == bas->idle && a) ? NULL : anim_get_seq(n->moveSeq);
	*motion = (AnimStep){m, n->moveFrame, n->moveFrame + 1, n->moveClock - 1};
	if (m && motion->next >= m->frameCount) motion->next = 0;
	*action = (AnimStep){a, n->seqFrame, n->seqFrame + 1, n->seqClock - 1};
	if (a && action->next >= a->frameCount) {
		action->next -= a->replayoff;
		if (n->seqReplay + 1 >= a->replaycount || action->next < 0 || action->next >= a->frameCount) action->next = -1;
	}
}

static void poseEntity(NetNpc* n, const NpcModel* m, const BasDef* bas) {
	AnimStep steps[2];
	entitySteps(n, bas, &steps[0], &steps[1]);
	const SeqDef *motion = steps[0].seq, *action = steps[1].seq;
	const u8* pose = seqHere(n->moveSeq) ? npcPose(m, motion, n->moveFrame, action, n->seqFrame) : NULL;
	if (pose) {
		n->pose = pose;
		n->poseKey = m->key;
	} else if (!n->hasModel || n->poseKey != m->key) {
		return; // a new look waits for its first pose, and until then the old one stays, or nothing
	}
	n->hasModel = 1;
	n->modelKey = m->key;
}

// The server names worn items by position in a list of every wearable item.
static int32_t* wearIds = NULL;
static int wearCount = 0;

static void lookOf(const NetLook* l, const SeqDef* action, PlayerLook* out) {
	memset(out, 0, sizeof(*out));
	for (int i = 0; i < 12; i++) {
		int v = l->slots[i];
		if (v >= 32768) out->identikit[i] = v - 32768 < wearCount ? wearIds[v - 32768] | 0x40000000 : 0;
		else if (v != 0) out->identikit[i] = (int32_t)((u32)(v - 256) | 0x80000000u);
	}
	// Some actions show a different item in the hands while they play.
	if (action && action->mainhand >= 0) out->identikit[5] = action->mainhand == 65535 ? 0 : action->mainhand | 0x40000000;
	if (action && action->offhand >= 0) out->identikit[3] = action->offhand == 65535 ? 0 : action->offhand | 0x40000000;
	memcpy(out->colours, l->colours, 5);
	out->female = l->female;
	out->basId = l->basId;
}

static u64 lookKey(const PlayerLook* look) {
	u64 h = 0xCBF29CE484222325ULL;
	const u8* p = (const u8*)look;
	for (size_t i = 0; i < sizeof(*look); i++) h = (h ^ p[i]) * 0x100000001B3ULL;
	return h | 1ULL << 63;
}

// ---- between frames ----

static bool sphereVisible(float x, float y, float z, float r);

// Animations have few frames, and the original fills in the time between them. That takes a new pose for every picture, so
// it is for the nearest people in view, as many as the time allows. The rest go from frame to frame.
#define BLEND_MS 2.5         // for everyone together, in one picture
#define BLEND_MOVING_MS 1.5  // the same for the objects of the map
#define BLEND_MAX 48

typedef struct {
	NetNpc* n;
	float distance;
} BlendChoice;

static size_t blendUsed;
static int blendLimit = 8, blendCount = 0, blendCalm = 0;
static bool blendOff = false; // for comparisons in the self-test
static long blendsMade = 0, blendsNoRoom = 0;
static double blendMsMax = 0, blendChooseMs = 0, blendPoseMs = 0;

static double blendSince(u64 tick) {
	return (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
}

// For the plugin that draws a line round people, in outlines.inc.
static bool outlinesWanted(void);
static bool outlining = false; // in this picture
static C3D_Mtx bodyMvp;        // what the last of them was drawn with
static void outlinesBegin(float limit);
static void outlineMark(const NetNpc* n);
static void outlineAdd(const NetNpc* n, const NpcModel* m, const void* pose, const C3D_Mtx* mvp);
static bool outlinesDraw(void);

// The pose between two frames, or NULL when the frame alone will do.
static const u8* blendPose(const NpcModel* m, const AnimStep* motion, const AnimStep* action) {
	if (!anim_step_blends(motion) && !anim_step_blends(action)) {
		// Asked for now, so that it is here for the next time round.
		int missing = -1;
		if ((motion->seq && motion->next >= 0 && !anim_frame_ready(motion->seq, motion->next, &missing)) || (action && action->seq && action->next >= 0 && !anim_frame_ready(action->seq, action->next, &missing))) requestFrames(missing);
		return NULL;
	}
	if (!m->bones && !m->cornerBone) return NULL;
	size_t bytes = (((size_t)m->cornerCount * VERT_SIZE + 15) & ~(size_t)15) + 16; // the first 16 for how far it reaches
	if (blendUsed + bytes > NPC_BLEND_BANK) {
		blendsNoRoom++;
		return NULL;
	}
	if (!copyToScratch(m)) return NULL;
	u8* out = npcPool + NPC_MODEL_REGION + (size_t)blendBank * NPC_BLEND_BANK + blendUsed + 16;
	int32_t *vx = poseScratch, *vy = poseScratch + poseScratchSize, *vz = poseScratch + poseScratchSize * 2;
	anim_apply_between(m->bones, vx, vy, vz, motion, action);
	writeCorners(m, vx, vy, vz, poseColours(m, motion, action), out); // the end of the picture sends all of them to memory
	if (outlinesWanted()) poseReach(m, vx, vy, vz, (s16*)(void*)(out - 16));
	blendUsed += bytes;
	blendsMade++;
	return out;
}

static const BasDef* entityBas(const NetNpc* n) {
	if (n >= net.npcs && n < net.npcs + NET_MAX_NPCS) {
		const NpcDef* d = npcHere(n->type) ? npcShown(n->type) : NULL;
		return anim_get_bas(d ? d->basId : -1);
	}
	const NetLook* l = &net.looks[n == &net.self ? NET_SELF_ID : n->index];
	return anim_get_bas(l->valid ? l->basId : -1);
}

static void blendConsider(NetNpc* n, BlendChoice* nearest, int* count) {
	n->blended = NULL;
	if (blendOff || !n->hasModel || !n->placed || !n->pose || n->poseKey != n->modelKey) return;
	float x = n->viewX - targetX, y = -n->viewY - targetZ, distance = n == &net.self ? -1 : x * x + y * y;
	float limit = (float)RADII[radiusIndex];
	if (distance > limit * limit || !sphereVisible(n->viewX, groundHeight(net.plane, n->viewX, n->viewY) + 0.8f, -n->viewY, 2.0f)) return;
	int at = *count;
	if (at == blendLimit) {
		if (distance >= nearest[at - 1].distance) return;
		at--;
	} else {
		(*count)++;
	}
	for (; at > 0 && nearest[at - 1].distance > distance; at--) nearest[at] = nearest[at - 1];
	nearest[at] = (BlendChoice){n, distance};
}

static void blendEffects(void);

// Runs before a picture, also while the GPU is still busy with the last one.
static void blendUpdate(void) {
	static BlendChoice nearest[BLEND_MAX];
	if (!online || !npcPool) return;
	u64 tick = svcGetSystemTick();
	int count = 0;
	blendUsed = 0;
	blendBank ^= 1;
	blendConsider(&net.self, nearest, &count);
	for (int i = 0; i < net.npcCount; i++) blendConsider(&net.npcs[i], nearest, &count);
	for (int i = 0; i < net.playerCount; i++) blendConsider(&net.players[i], nearest, &count);
	blendCount = 0;
	double choosing = blendSince(tick);
	bool late = false;
	for (int i = 0; i < count && !late; i++) {
		NetNpc* n = nearest[i].n;
		const NpcModel* m = findNpcModel(n->modelKey);
		if (!m || !m->indexCount) continue;
		AnimStep steps[2];
		entitySteps(n, entityBas(n), &steps[0], &steps[1]);
		n->blended = blendPose(m, &steps[0], &steps[1]);
		if (n->blended) blendCount++;
		late = blendSince(tick) > BLEND_MS;
	}
	// How many there is time for changes slowly, since someone who goes in and out of it is worse than one who never is.
	double ms = blendSince(tick);
	blendChooseMs += choosing;
	blendPoseMs += ms - choosing;
	if (late) {
		blendLimit = blendCount > 1 ? blendCount - 1 : 1;
		blendCalm = 0;
	} else if (count == blendLimit && ms < BLEND_MS * 0.7 && blendLimit < BLEND_MAX) {
		if (++blendCalm >= 30) {
			blendCalm = 0;
			blendLimit++;
		}
	}
	blendEffects();
	if (ms > blendMsMax) blendMsMax = ms;
}

static void updatePlayer(NetNpc* n, const NetLook* l, int cycles) {
	if (!l->valid) {
		advanceEntity(n, anim_get_bas(-1), 1, 32, false, cycles);
		n->hasModel = 0;
		return;
	}
	const BasDef* bas = anim_get_bas(l->basId);
	advanceEntity(n, bas, l->size, 32, false, cycles);
	if (l->npcId != -1 && !npcHere(l->npcId)) return;
	const NpcDef* disguise = l->npcId != -1 ? npcShown(l->npcId) : NULL;
	const SeqDef* action = n->seqId != -1 && n->seqDelay == 0 ? anim_get_seq(n->seqId) : NULL;
	PlayerLook look;
	u64 key;
	if (disguise) {
		key = (u64)disguise->id;
	} else {
		lookOf(l, action, &look);
		key = lookKey(&look);
	}
	const NpcModel* m = findNpcModel(key);
	if (!m) requestBody(key, disguise, disguise ? NULL : &look, NULL);
	if (!m || !m->indexCount) return; // keeps showing the last model until the new one is ready
	poseEntity(n, m, bas);
}

static void updateNpcs(double frameMs) {
	anim_clock = (u32)nowMs();
	collectBody();
	collectFrames();
	if (noRoomAt && (u32)nowMs() - (u32)noRoomAt >= NO_ROOM_RETRY_MS) {
		noRoomAt = 0;
		npcModelResetWanted = true; // forgets who was left out, so that they are tried again
	}
	npcCycleMs += frameMs;
	int cycles = (int)(npcCycleMs / CLIENT_CYCLE_MS);
	npcCycleMs -= cycles * CLIENT_CYCLE_MS;
	if (cycles > 10) cycles = 10;
	updateEffects(frameMs, cycles);

	updatePlayer(&net.self, &net.looks[NET_SELF_ID], cycles);
	playerViewX = net.self.viewX;
	playerViewZ = -net.self.viewY;

	for (int i = 0; i < net.npcCount; i++) {
		NetNpc* n = &net.npcs[i];
		if (!npcHere(n->type)) continue; // they show up once it is known who they are
		const NpcDef* d = npcShown(n->type);
		const BasDef* bas = anim_get_bas(d ? d->basId : -1);
		advanceEntity(n, bas, d ? d->size : 1, d ? d->rotationSpeed : 32, d && d->turnsFreely, cycles);
		const NpcModel* m = d ? findNpcModel((u64)d->id) : NULL;
		if (!d || (m && !m->indexCount)) {
			n->hasModel = 0;
			continue;
		}
		if (m) poseEntity(n, m, bas);
		else requestBody((u64)d->id, d, NULL, NULL);
	}

	for (int i = 0; i < net.playerCount; i++) updatePlayer(&net.players[i], &net.looks[net.players[i].index], cycles);
	updateGround();
	defsUpdate();
}

static int selfCombat(void) {
	return net.looks[NET_SELF_ID].combat;
}

static bool sphereVisible(float x, float y, float z, float r) {
	float dx = x - viewTest.eyeX, dy = y - viewTest.eyeY, dz = z - viewTest.eyeZ;
	float depth = dx * viewTest.fX + dy * viewTest.fY + dz * viewTest.fZ;
	float across = fabsf(dx * viewTest.rX + dz * viewTest.rZ);
	float upward = fabsf(dx * viewTest.uX + dy * viewTest.uY + dz * viewTest.uZ);
	return depth >= 0.5f - r && across - depth * viewTest.tanH <= r * viewTest.kH && upward - depth * viewTest.tanV <= r * viewTest.kV;
}

// ground is the height it stands at, in tiles.
static void drawModelAt(const NpcModel* m, const void* pose, float x, float y, float ground, float angleUnits, const C3D_Mtx* mvp, float limit) {
	if (!m->indexCount || commandsUsed() > CMDBUF_LIMIT) return;
	float px = x - targetX, pz = -y - targetZ;
	if (sqrtf(px * px + pz * pz) > limit) return;
	// Animation can reach beyond the resting shape.
	float top = m->top / 128.0f, reach = m->radius / 128.0f * 1.5f;
	if (!sphereVisible(x, ground + top * 0.5f, -y, sqrtf(reach * reach + top * top * 0.25f))) return;

	// Same rotation as the client: x' = x cos + z sin, z' = z cos - x sin.
	float angle = angleUnits * (2.0f * (float)M_PI / 2048.0f), s = sinf(angle), c = cosf(angle);
	C3D_Mtx place, out;
	Mtx_Identity(&place);
	place.r[0].x = c;
	place.r[0].z = s;
	place.r[0].w = x * 128.0f;
	place.r[1].w = -ground * 128.0f;
	place.r[2].x = -s;
	place.r[2].z = c;
	place.r[2].w = y * 128.0f;
	Mtx_Multiply(&out, mvp, &place);
	if (outlining) bodyMvp = out;
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &out);
	lampsForThing(net.plane & 3, (x + mapShiftX) * 128.0f, -ground * 128.0f, (y + mapShiftY) * 128.0f, s, c, (float)m->radius, false);
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, pose, VERT_SIZE, 2, 0x10);
	drawPieces(m->pieces, m->pieceCount, m->indices);
	trisSubmitted += m->indexCount / 3;
	npcsDrawn++;
}

static void drawModelPlaced(const NpcModel* m, const void* pose, const Placing* at, const C3D_Mtx* mvp, float limit) {
	if (!m->indexCount || commandsUsed() > CMDBUF_LIMIT) return;
	float px = at->x - targetX, pz = -at->y - targetZ;
	if (sqrtf(px * px + pz * pz) > limit) return;
	// Turned any way, and with room for the animation to reach further.
	float reach = m->radius / 128.0f, top = m->top / 128.0f;
	if (!sphereVisible(at->x, at->height / 128.0f, -at->y, sqrtf(reach * reach + top * top) * 1.5f + 0.5f)) return;

	// First the pitch: y' = y cos - z sin, z' = y sin + z cos. Then the roll: x' = x cos + y sin, y' = y cos - x sin.
	// The turn comes last: x' = x cos + z sin, z' = z cos - x sin.
	float turn = 2.0f * (float)M_PI / 2048.0f;
	float s = sinf(at->yaw * turn), c = cosf(at->yaw * turn), ts = sinf(at->pitch * turn), tc = cosf(at->pitch * turn);
	float rs = sinf(at->roll * turn), rc = cosf(at->roll * turn);
	C3D_Mtx place, out;
	Mtx_Identity(&place);
	place.r[0].x = c * rc;
	place.r[0].y = c * rs * tc + s * ts;
	place.r[0].z = s * tc - c * rs * ts;
	place.r[0].w = at->x * 128.0f - place.r[0].y * at->rise;
	place.r[1].x = -rs;
	place.r[1].y = rc * tc;
	place.r[1].z = -rc * ts;
	place.r[1].w = -at->height - place.r[1].y * at->rise;
	place.r[2].x = -s * rc;
	place.r[2].y = c * ts - s * rs * tc;
	place.r[2].z = c * tc + s * rs * ts;
	place.r[2].w = at->y * 128.0f - place.r[2].y * at->rise;
	Mtx_Multiply(&out, mvp, &place);
	if (outlining) bodyMvp = out;
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &out);
	lampsForThing(net.plane & 3, (at->x + mapShiftX) * 128.0f, -at->height, (at->y + mapShiftY) * 128.0f, s, c, (float)m->radius, false);
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, pose, VERT_SIZE, 2, 0x10);
	drawPieces(m->pieces, m->pieceCount, m->indices);
	trisSubmitted += m->indexCount / 3;
}

static int tiltsDrawn = 0; // for the self-test

// PathingEntity.alignToTerrain: broad bodies lean with the ground under their four corners. False if they stay upright.
static bool tiltOf(const NetNpc* n, Placing* at) {
	const BasDef* b = entityBas(n);
	if (b->alignWidth == 0 || b->alignDepth == 0) return false;
	float turn = n->viewAngle * (2.0f * (float)M_PI / 2048.0f), s = sinf(turn), c = cosf(turn), h[4]; // down is more
	for (int i = 0; i < 4; i++) {
		float across = (i & 1 ? 0.5f : -0.5f) * b->alignWidth, along = (i & 2 ? 0.5f : -0.5f) * b->alignDepth;
		h[i] = -128.0f * groundHeight(net.plane, n->viewX + (along * s + across * c) / 128.0f, n->viewY + (along * c - across * s) / 128.0f);
	}
	float middle = -128.0f * groundHeight(net.plane, n->viewX, n->viewY);
	at->pitch = (int)(atan2f(fminf(h[0], h[1]) - fminf(h[2], h[3]), b->alignDepth) * 325.95f) & 2047;
	at->roll = (int)(atan2f(fminf(h[0], h[2]) - fminf(h[1], h[3]), b->alignWidth) * 325.95f) & 2047;
	at->height = -fminf(h[0] + h[3], h[1] + h[2]) * 0.5f;
	bool uneven = at->pitch || at->roll || fabsf(at->height + middle) >= 1.0f;
	at->height += footingAt(net.plane, n->viewX, n->viewY) * 128.0f;
	at->x = n->viewX;
	at->y = n->viewY;
	at->yaw = (int)n->viewAngle;
	at->rise = 0;
	return uneven;
}

static void drawEntity(const NetNpc* n, const C3D_Mtx* mvp, float limit) {
	const NpcModel* m = n->hasModel ? findNpcModel(n->modelKey) : NULL;
	if (!m || !n->placed) return;
	const u32 before = trisSubmitted;
	if (outlining) outlineMark(n);
#ifdef RS3DS_REST_POSE
	// Test build: poses are still worked out every frame, but the GPU only ever draws the still pose.
	const void* pose = m->restPose;
	drawModelAt(m, pose, n->viewX, n->viewY, standHeight(net.plane, n->viewX, n->viewY), n->viewAngle, mvp, limit);
#else
	const void* pose = n->pose && n->poseKey == m->key ? (n->blended ? n->blended : n->pose) : m->restPose;
	Placing tilt;
	if (tiltOf(n, &tilt)) {
		drawModelPlaced(m, pose, &tilt, mvp, limit);
		npcsDrawn++;
		tiltsDrawn++;
	} else {
		drawModelAt(m, pose, n->viewX, n->viewY, standHeight(net.plane, n->viewX, n->viewY), n->viewAngle, mvp, limit);
	}
#endif
	if (outlining && trisSubmitted != before) outlineAdd(n, m, pose, mvp);
}

// Only one of those who stand squarely on the same tile is drawn, as in the original: the player before anyone else, and
// players before NPCs, but for a few NPCs that are marked to come before other players. It also spares the GPU in a crowd.
static u8 tileTaken[104][13];
static int crowdHidden = 0;

static bool takesTile(NetNpc* n, int size) {
	n->crowded = 0;
	float left = n->viewX - size * 0.5f, low = n->viewY - size * 0.5f;
	if (!n->placed || !n->hasModel) return true;
	int x = (int)roundf(left), y = (int)roundf(low);
	if (fabsf(left - x) > 0.01f || fabsf(low - y) > 0.01f || x < 0 || y < 0 || x + size > 104 || y + size > 104) return true;
	bool free = false;
	for (int i = x; i < x + size; i++)
		for (int j = y; j < y + size; j++) {
			if (!(tileTaken[i][j >> 3] >> (j & 7) & 1)) free = true;
			tileTaken[i][j >> 3] |= (u8)(1 << (j & 7));
		}
	n->crowded = !free;
	if (!free) crowdHidden++;
	return free;
}

static void drawNpcsOnTop(bool top, const C3D_Mtx* mvp, float limit) {
	for (int i = net.npcCount - 1; i >= 0; i--) {
		const NpcDef* d = npcHere(net.npcs[i].type) ? npcShown(net.npcs[i].type) : NULL;
		if (d && d->top != top) continue;
		if (!d ? !top : takesTile(&net.npcs[i], d->size)) drawEntity(&net.npcs[i], mvp, limit);
	}
}

static void drawDiscs(const C3D_Mtx* mvp, float limit);
static void drawTiles(const C3D_Mtx* mvp, float limit); // in tiles.inc

static void drawNpcs(const C3D_Mtx* mvp) {
#ifdef RS3DS_NO_MODELS
	return;
#endif
	npcsDrawn = 0;
	if (!online) return;
	float limit = (float)RADII[radiusIndex];
	// The GPU finishes the world before the many small draws below, and those before the text and cursor.
	C3D_FrameSplit(0);
	drawDiscs(mvp, limit); // those hidden in a crowd are as they were in the last picture
	drawTiles(mvp, limit);
	memset(tileTaken, 0, sizeof(tileTaken));
	crowdHidden = tiltsDrawn = 0;
	outlinesBegin(limit);
	skipFaded(true);
	if (!selfHidden) {
		takesTile(&net.self, net.looks[NET_SELF_ID].size);
		drawEntity(&net.self, mvp, limit);
	}
	drawNpcsOnTop(true, mvp, limit);
	for (int i = net.playerCount - 1; i >= 0; i--) if (takesTile(&net.players[i], net.looks[net.players[i].index].size)) drawEntity(&net.players[i], mvp, limit);
	drawNpcsOnTop(false, mvp, limit);
	skipFaded(false);
	const bool lines = outlinesDraw();
	drawGroundItems(mvp, limit);
	drawEffects(mvp, limit);
	if (!lines) C3D_FrameSplit(0); // see depthTwice: what comes after the lines stays in one list with them
}

// Loads the list of wearable items, building it on the first run since that reads every item.
static void prepareWearTable(void) {
	const char* path = AUTOTEST_DIR "wear.bin";
	anim_init(&world.cache);
	// The first of each also sets up its table.
	anim_get_bas(0);
	anim_get_seq(0);
	npcShown(0);
	scene_get_effect(&mainModels, 0);
	if (js5_load_index(&world.cache, 19) != 0) return;
	u32 stamp = 0;
	const Js5Index* index = &world.cache.index[19];
	for (u32 i = 0; i < index->capacity; i++) stamp = stamp * 31 + index->groups[i].crc;
	FILE* f = fopen(path, "rb");
	if (f) {
		u32 saved = 0, count = 0;
		if (fread(&saved, 4, 1, f) == 1 && fread(&count, 4, 1, f) == 1 && saved == stamp && count > 0 && count < 65536) {
			wearIds = malloc(count * 4);
			if (wearIds && fread(wearIds, 4, count, f) == count) wearCount = (int)count;
		}
		fclose(f);
		if (wearCount) return;
		free(wearIds);
		wearIds = NULL;
	}
	showMessage("Preparing items (first run only)...");
	int count = scene_wear_table(&mainModels, &wearIds);
	if (count <= 0) return;
	wearCount = count;
	f = fopen(path, "wb");
	if (!f) return;
	u32 size = (u32)count;
	fwrite(&stamp, 4, 1, f);
	fwrite(&size, 4, 1, f);
	fwrite(wearIds, 4, size, f);
	fclose(f);
}
