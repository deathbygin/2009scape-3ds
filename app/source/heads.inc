// The talking head beside dialogue. The server names the head and the expression to play, and the head is drawn
// in software on the panel, so it costs the GPU nothing. It only changes the picture, and sends nothing.

#define HEAD_SIZE 72

static SceneBase* headBase = NULL;
static HeadMesh headMesh;
static BoneTable* headBones = NULL;
static int32_t* headPose = NULL;
static u32 headPixels[HEAD_SIZE * HEAD_SIZE];
static long headVersion = 0;
static bool headReady = false;
static int headFrame, headDrawnFrame = -1, headSeq = -1;
static u32 headFrameAt;
static bool headWanted = false; // the head has changed and the new one is not here yet

// The head being built, by the loader while the job is queued.
static struct {
	long version;
	const NpcDef* npc;
	PlayerLook look;
	SceneBase* base;
	HeadMesh mesh;
	BoneTable* bones;
} headWork;

// The expression, if it is for this head.
static int headWantedSeq(void) {
	return net.headAnimComponent == net.headComponent ? net.headAnim : -1;
}

static void freeHead(void) {
	if (headBase) scene_free_base(headBase);
	headBase = NULL;
	head_free(&headMesh);
	if (headBones) anim_free_bones(headBones);
	headBones = NULL;
	free(headPose);
	headPose = NULL;
	headReady = false;
	headWanted = false;
}

static void resetHead(void) {
	freeHead();
	headVersion = 0;
}

static void headRun(ModelSource* models) {
	headWork.bones = NULL;
	memset(&headWork.mesh, 0, sizeof(headWork.mesh));
	headWork.base = headWork.npc ? scene_build_npc_head(models, headWork.npc) : scene_build_player_head(models, &headWork.look);
	if (!headWork.base) return;
	if (head_prepare(models, world.palette, headWork.base, 1, &headWork.mesh) != 0) {
		scene_free_base(headWork.base);
		headWork.base = NULL;
		return;
	}
	headWork.bones = anim_build_bones(headWork.base->vertexBones, headWork.base->vertexCount);
}

static void requestHead(void) {
	headWork.version = headVersion;
	headWork.npc = NULL;
	const NetLook* l = &net.looks[NET_SELF_ID];
	if (net.headKind == NET_HEAD_NPC) headWork.npc = npcShown(net.headNpc);
	else if (net.headKind == NET_HEAD_PLAYER && l->valid) lookOf(l, NULL, &headWork.look);
	if (!headWork.npc && !(net.headKind == NET_HEAD_PLAYER && l->valid)) {
		headWanted = false; // there is nothing to show
		return;
	}
	loaderStart(&headJob);
}

static void collectHead(void) {
	__dmb();
	headJob.state = JOB_IDLE;
	if (!headWanted || headWork.version != headVersion) {
		// The dialogue has moved on.
		if (headWork.base) scene_free_base(headWork.base);
		head_free(&headWork.mesh);
		if (headWork.bones) anim_free_bones(headWork.bones);
		return;
	}
	headWanted = false;
	if (!headWork.base) return;
	headBase = headWork.base;
	headMesh = headWork.mesh;
	headBones = headWork.bones;
	headPose = malloc(sizeof(int32_t) * 3 * (size_t)(headBase->vertexCount + 1));
	headReady = headPose != NULL;
	headDrawnFrame = -1;
	headFrame = 0;
	headFrameAt = (u32)nowMs();
	headSeq = headWantedSeq();
}

#define HEAD_DRAW_MS 60
static int headGone = 0; // how far the frame is towards the next one
static u32 headDrawnAt = 0;

static int headNext(const SeqDef* seq) {
	if (headFrame + 1 < seq->frameCount) return headFrame + 1;
	return seq->replayoff >= 0 && seq->replayoff < seq->frameCount ? seq->replayoff : 0;
}

// Shows the head at a frame of its expression and on the way to the next, once that frame is here.
static void poseHead(const SeqDef* seq) {
	int count = headBase->vertexCount;
	int32_t *vx = headPose, *vy = headPose + count, *vz = headPose + count * 2;
	int missing = -1;
	if (seq && !anim_frame_ready(seq, headFrame, &missing)) {
		requestFrames(missing);
		return;
	}
	memcpy(vx, headBase->vx, sizeof(int32_t) * (size_t)count);
	memcpy(vy, headBase->vy, sizeof(int32_t) * (size_t)count);
	memcpy(vz, headBase->vz, sizeof(int32_t) * (size_t)count);
	if (seq && headBones) {
		AnimStep step = {seq, headFrame, headNext(seq), headGone};
		anim_apply_between(headBones, vx, vy, vz, NULL, &step);
	}
	memset(headPixels, 0, sizeof(headPixels));
	head_draw(&headMesh, vx, vy, vz, count, headPixels, HEAD_SIZE);
	headDrawnFrame = headFrame;
	panelDirty = true;
}

// Draws an NPC's head once. Nothing is kept but the pixels, so it cannot disturb a head on show in dialogue.
static bool renderNpcHead(int npc, u32* pixels) {
	const NpcDef* d = npcShown(npc);
	SceneBase* base = d ? scene_build_npc_head(&mainModels, d) : NULL;
	scene_free_source(&mainModels);
	if (!base) return false;
	HeadMesh mesh;
	memset(&mesh, 0, sizeof(mesh));
	bool drawn = head_prepare(&mainModels, world.palette, base, 1, &mesh) == 0;
	if (drawn) {
		memset(pixels, 0, sizeof(u32) * HEAD_SIZE * HEAD_SIZE);
		head_draw(&mesh, base->vx, base->vy, base->vz, base->vertexCount, pixels, HEAD_SIZE);
	}
	head_free(&mesh);
	scene_free_base(base);
	return drawn;
}

static int axisSpan(const int32_t* v, int count) {
	int low = INT_MAX, high = INT_MIN;
	for (int i = 0; i < count; i++) {
		if (v[i] < low) low = v[i];
		if (v[i] > high) high = v[i];
	}
	return count > 0 ? high - low : 0;
}

// Turns a flat model to face the viewer, along whichever axis it is thinnest. Returns false if it already does.
// Many of these are items lying down, which would otherwise show as a thin line and could not be told apart.
static bool faceViewer(SceneBase* base, int side) {
	int count = base->vertexCount;
	int spanX = axisSpan(base->vx, count), spanY = axisSpan(base->vy, count), spanZ = axisSpan(base->vz, count);
	if (spanZ <= spanX && spanZ <= spanY) return false;
	int32_t* other = spanY <= spanX ? base->vy : base->vx;
	for (int i = 0; i < count; i++) {
		int32_t kept = other[i];
		other[i] = side * base->vz[i];
		base->vz[i] = -side * kept;
	}
	return true;
}

// Draws a model and says how many pixels it covered, or -1.
static int drawModelSide(int model, int yaw, int side, bool* turned, u32* pixels) {
	SceneBase* base = scene_build_raw(&mainModels, model);
	scene_free_source(&mainModels);
	if (!base) return -1;
	*turned = faceViewer(base, side);
	HeadMesh mesh;
	memset(&mesh, 0, sizeof(mesh));
	int covered = -1;
	if (head_prepare(&mainModels, world.palette, base, 1, &mesh) == 0) {
		memset(pixels, 0, sizeof(u32) * HEAD_SIZE * HEAD_SIZE);
		head_set_yaw(yaw);
		head_draw(&mesh, base->vx, base->vy, base->vz, base->vertexCount, pixels, HEAD_SIZE);
		head_set_yaw(-1);
		covered = 0;
		for (int i = 0; i < HEAD_SIZE * HEAD_SIZE; i++) if (pixels[i]) covered++;
	}
	head_free(&mesh);
	scene_free_base(base);
	return covered;
}

// Draws a model the server named into a picture. Like the head above, only the pixels are kept. One side of a
// turned model can have no faces at all, so both are tried and the fuller one kept.
static bool renderModelPicture(int model, int yaw, u32* pixels) {
	static u32 back[HEAD_SIZE * HEAD_SIZE];
	bool turned = false;
	int front = drawModelSide(model, yaw, 1, &turned, pixels);
	if (front < 0) return false;
	if (turned && drawModelSide(model, yaw, -1, &turned, back) > front) memcpy(pixels, back, sizeof(back));
	return true;
}

static void updateHead(void) {
	if (!dialogActive()) return;
	if (headVersion != net.headVersion) {
		headVersion = net.headVersion;
		freeHead();
		headWanted = true;
	}
	if (headJob.state == JOB_DONE) collectHead();
	if (headWanted && headJob.state == JOB_IDLE) requestHead();
	if (!headReady) return;
	const SeqDef* seq = headSeq >= 0 ? anim_get_seq(headSeq) : NULL;
	if (headSeq != headWantedSeq()) {
		headSeq = headWantedSeq();
		headFrame = 0;
		headFrameAt = (u32)nowMs();
		headDrawnFrame = -1;
		seq = headSeq >= 0 ? anim_get_seq(headSeq) : NULL;
	}
	if (seq && seq->frameCount > 0 && (u32)nowMs() - headFrameAt >= (u32)seq->delays[headFrame] * 20) {
		headFrameAt = (u32)nowMs();
		headFrame = headNext(seq);
	}
	int gone = seq && seq->frameCount > 1 && !blendOff ? (int)(((u32)nowMs() - headFrameAt) / 20) : 0, missing = -1;
	if (gone > 0 && !anim_frame_ready(seq, headNext(seq), &missing)) {
		requestFrames(missing);
		gone = 0;
	}
	if (headDrawnFrame == headFrame && (gone == headGone || (u32)nowMs() - headDrawnAt < HEAD_DRAW_MS)) return;
	headGone = gone;
	headDrawnAt = (u32)nowMs();
	poseHead(seq);
}

static bool headShown(void) {
	return headReady && dialogLoaded && (net.headComponent >> 16 & 0xFFFF) == dialogIface.id;
}

static bool headOnRight(void) {
	return net.headKind == NET_HEAD_PLAYER;
}

static void drawHead(u8* fb, int width) {
	if (!headShown()) return;
	int left = headOnRight() ? width - HEAD_SIZE - 6 : 6;
	for (int y = 0; y < HEAD_SIZE; y++) {
		for (int x = 0; x < HEAD_SIZE; x++) {
			u32 p = headPixels[y * HEAD_SIZE + x];
			if (p) putPixel(fb, width, left + x, 6 + y, (u8)(p >> 16), (u8)(p >> 8), (u8)p);
		}
	}
}
