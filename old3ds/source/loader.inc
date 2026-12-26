// Reads and assembles characters, items on the ground, animations and dialogue heads, and their definitions, on the spare processor core, so
// that the game never stops for the SD card when someone new appears. The game asks for one thing of each kind at a
// time and picks the result up in a later frame. Whatever a job touches is its own until then.

#define SPARE_CORE 2 // New 3DS only, and only if the title is allowed it
#ifndef USE_SPARE_CORE
#define USE_SPARE_CORE 1
#endif
#define LOADER_STACK (64 * 1024)

enum { JOB_IDLE, JOB_QUEUED, JOB_DONE };

typedef struct {
	void (*run)(ModelSource* models);
	volatile int state;
} LoaderJob;

static void bodyRun(ModelSource* models);
static void framesRun(ModelSource* models);
static void headRun(ModelSource* models);
static void defsRun(ModelSource* models);
static void findRun(ModelSource* models);
static void worldMapRun(ModelSource* models);
static void readyRun(ModelSource* models);
static void locsRun(ModelSource* models);
static LoaderJob bodyJob = {bodyRun, JOB_IDLE}, framesJob = {framesRun, JOB_IDLE}, headJob = {headRun, JOB_IDLE}, defsJob = {defsRun, JOB_IDLE}, findJob = {findRun, JOB_IDLE}, worldMapJob = {worldMapRun, JOB_IDLE}, readyJob = {readyRun, JOB_IDLE}, locsJob = {locsRun, JOB_IDLE};
static volatile int worldMapStop = 0; // making the world map takes seconds, so anyone who has to wait stops it
static LoaderJob* const LOADER_JOBS[] = {&locsJob, &defsJob, &readyJob, &bodyJob, &framesJob, &headJob, &findJob, &worldMapJob};

static ModelSource mainModels, loaderModels; // one for each thread
static Thread loaderThread = NULL;
static LightEvent loaderEvent;
static volatile bool loaderQuit = false;
static int loaderCore = -1;

// Who asks for the cache, first come first: 0 the game, 1 this loader, 3 sound, 2 the map builder.
static __thread int cacheRank = 0;

static void loaderRun(LoaderJob* job, ModelSource* models) {
	__dmb();
	job->run(models);
	scene_free_source(models);
	__dmb();
	job->state = JOB_DONE;
}

// Whether a long job should make way.
static bool loaderBusy(void) {
	if (loaderQuit) return true;
	for (size_t i = 0; i < sizeof(LOADER_JOBS) / sizeof(LOADER_JOBS[0]); i++) if (LOADER_JOBS[i] != &findJob && LOADER_JOBS[i]->state == JOB_QUEUED) return true;
	return false;
}

static void loaderMain(void* arg) {
	(void)arg;
	cacheRank = 1;
	while (true) {
		LightEvent_Wait(&loaderEvent);
		if (loaderQuit) return;
		for (size_t i = 0; i < sizeof(LOADER_JOBS) / sizeof(LOADER_JOBS[0]); i++)
			if (LOADER_JOBS[i]->state == JOB_QUEUED) loaderRun(LOADER_JOBS[i], &loaderModels);
	}
}

static bool spareCoreAllowed(void) {
	bool isNew = false;
	APT_CheckNew3DS(&isNew);
	return isNew && USE_SPARE_CORE;
}

static void loaderBegin(void) {
	mainModels.cache = loaderModels.cache = &world.cache;
	mainModels.types = loaderModels.types = &world.types;
	mainModels.varps = net.varps; // the loader is told what to build, so it has no need of them
	LightEvent_Init(&loaderEvent, RESET_ONESHOT);
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	// Ahead of the map builder on whichever core they share, because a character is wanted sooner and takes far less.
	loaderCore = SPARE_CORE;
	if (spareCoreAllowed()) loaderThread = threadCreate(loaderMain, NULL, LOADER_STACK, priority - 2, SPARE_CORE, false);
	if (loaderThread) return;
	// Below the game's own priority, it runs whenever the game waits for the screen or the GPU.
	loaderCore = 0;
	loaderThread = threadCreate(loaderMain, NULL, LOADER_STACK, priority + 1, -2, false);
}

// Hands over a job whose input has been filled in. With no thread to be had, it is done on the spot.
static void loaderStart(LoaderJob* job) {
	__dmb();
	job->state = JOB_QUEUED;
	if (loaderThread) LightEvent_Signal(&loaderEvent);
	else loaderRun(job, &loaderModels);
}

static void loaderWait(LoaderJob* job) {
	if (job->state == JOB_QUEUED) worldMapStop = 1;
	while (job->state == JOB_QUEUED) svcSleepThread(1000 * 1000LL);
	__dmb();
}

static void loaderStop(void) {
	if (!loaderThread) return;
	loaderQuit = true;
	worldMapStop = 1;
	LightEvent_Signal(&loaderEvent);
	threadJoin(loaderThread, U64_MAX);
	threadFree(loaderThread);
	loaderThread = NULL;
}

// Definitions come in groups, each a read from the SD card the first time. What a frame finds missing is noted here,
// read together, and there a few frames later.
#define DEFS_MAX 16
enum { DEFS_NPC, DEFS_SEQ, DEFS_ITEM, DEFS_EFFECT };

typedef struct {
	int kind, id; // for all but items, the group they are in
	Js5Buffer data;
} DefsWanted;

static DefsWanted defsNext[DEFS_MAX], defsWork[DEFS_MAX];
static int defsNextCount = 0, defsWorkCount = 0;
static int defsNoItem[DEFS_MAX], defsNoItemCount = 0; // items that turned out not to exist

static void defsAsk(int kind, int id) {
	if (kind != DEFS_ITEM) id >>= kind == DEFS_EFFECT ? 8 : 7;
	for (int i = 0; i < defsNextCount; i++) if (defsNext[i].kind == kind && defsNext[i].id == id) return;
	if (defsNextCount < DEFS_MAX) defsNext[defsNextCount++] = (DefsWanted){kind, id, {0, 0}};
}

static void defsRun(ModelSource* models) {
	for (int i = 0; i < defsWorkCount; i++) {
		DefsWanted* w = &defsWork[i];
		if (w->kind == DEFS_ITEM) {
			scene_get_obj(models, w->id);
			continue;
		}
		int archive = w->kind == DEFS_NPC ? SCENE_NPC_ARCHIVE : w->kind == DEFS_EFFECT ? SCENE_EFFECT_ARCHIVE : ANIM_SEQ_ARCHIVE;
		if (js5_read_group(models->cache, archive, (u32)w->id, NULL, &w->data) == 0) continue;
		w->data.data = calloc(1, 1); // an empty group, so that a damaged one is not asked for again and again
		w->data.size = 0;
	}
}

// Runs once per frame, after everything has had its chance to ask.
static void defsUpdate(void) {
	if (defsJob.state == JOB_DONE) {
		__dmb();
		for (int i = 0; i < defsWorkCount; i++) {
			if (defsWork[i].kind == DEFS_NPC) scene_give_npc_group((u32)defsWork[i].id, defsWork[i].data);
			if (defsWork[i].kind == DEFS_ITEM && !scene_obj_ready(defsWork[i].id)) defsNoItem[defsNoItemCount++ % DEFS_MAX] = defsWork[i].id;
			if (defsWork[i].kind == DEFS_EFFECT) scene_give_effect_group((u32)defsWork[i].id, defsWork[i].data);
			if (defsWork[i].kind == DEFS_SEQ) anim_give_seq_group((u32)defsWork[i].id, defsWork[i].data);
		}
		defsJob.state = JOB_IDLE;
		defsNextCount = 0; // some of these have just arrived, and the rest are asked for again
		return;
	}
	if (defsJob.state != JOB_IDLE || defsNextCount == 0) return;
	memcpy(defsWork, defsNext, sizeof(defsWork));
	defsWorkCount = defsNextCount;
	defsNextCount = 0;
	loaderStart(&defsJob);
}

static bool seqHere(int id) {
	if (anim_seq_ready(id)) return true;
	defsAsk(DEFS_SEQ, id);
	return false;
}

// True once both an NPC and whatever it is shown as can be had without waiting.
static bool npcHere(int type) {
	if (!mainModels.cache || type < 0) return true;
	if (scene_npc_ready(&mainModels, type)) {
		const NpcDef* d = scene_get_npc(&mainModels, type);
		if (!d || !d->multiNpcs) return true;
		type = scene_shown_npc_id(&mainModels, d);
		if (type == -1) return true;
		if (scene_npc_ready(&mainModels, type)) return true;
	}
	defsAsk(DEFS_NPC, type);
	return false;
}

static bool itemHere(int id) {
	if (scene_obj_ready(id)) return true;
	for (int i = 0; i < defsNoItemCount && i < DEFS_MAX; i++) if (defsNoItem[i] == id) return true;
	defsAsk(DEFS_ITEM, id);
	return false;
}
