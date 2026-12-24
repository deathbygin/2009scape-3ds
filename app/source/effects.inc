// Spell effects and projectiles: the client's SpotAnim and ProjAnim. Their models live with the characters'.
// Positions are in world tiles, so that they stay right when the scene moves on to another area.

#define EFFECT_KEY (1ULL << 61)
#define EFFECTS_SHOWN 64
#define EFFECT_WAIT_CYCLES 60 // how long one may be held back until its model has been read

typedef struct {
	NetEffect from;
	bool used, moving;
	float age;           // in client cycles, since the server sent it
	float x, y, height;  // where it is. height is in game units, upwards
	float speedX, speedY, speed, rise, lift; // per cycle, in game units, and lift per cycle squared
	int yaw, pitch;
	int frame, waited;
	float frameClock;
	const u8* pose; // of the current frame, or NULL for the still one
	const u8* blended; // between that and the next, for this picture only
	bool ready;     // it has been posed at least once
} ShownEffect;

static ShownEffect effects[EFFECTS_SHOWN];
static long effectsStarted = 0, effectsShown = 0, effectsMissed = 0, effectsOnPeople = 0; // for the self-test
static int effectDraws = 0, effectLastMissed = -1;

// NULL while it is not known yet, or if there is no such effect.
static const EffectDef* effectHere(int id, bool* known) {
	*known = false;
	if (!mainModels.cache || id < 0) return NULL;
	if (!scene_effect_ready(id)) {
		defsAsk(DEFS_EFFECT, id);
		return NULL;
	}
	const EffectDef* d = scene_get_effect(&mainModels, id);
	if (d && d->seqId != -1 && !seqHere(d->seqId)) return NULL;
	*known = true;
	return d;
}

static const SeqDef* effectSeq(const EffectDef* d) {
	const SeqDef* s = d && d->seqId != -1 ? anim_get_seq(d->seqId) : NULL;
	return s && s->frames ? s : NULL;
}

// The model with a frame's pose, asking for whatever is missing. False if it is not ready.
static bool poseEffect(const EffectDef* d, const SeqDef* s, int frame, const u8** pose) {
	u64 key = EFFECT_KEY | (u64)d->id;
	const NpcModel* m = findNpcModel(key);
	if (!m) {
		requestEffect(key, d);
		return false;
	}
	if (!m->indexCount) return false;
	const u8* made = npcPose(m, s, frame, NULL, 0);
	if (!made) return false;
	*pose = made == m->restPose ? NULL : made;
	return true;
}

static bool effectsUse(u64 key) {
	for (int i = 0; i < EFFECTS_SHOWN; i++) if (effects[i].used && (EFFECT_KEY | (u64)effects[i].from.id) == key) return true;
	const NetNpc* self = &net.self;
	if (self->effectId != -1 && (EFFECT_KEY | (u64)self->effectId) == key) return true;
	for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].effectId != -1 && (EFFECT_KEY | (u64)net.npcs[i].effectId) == key) return true;
	for (int i = 0; i < net.playerCount; i++) if (net.players[i].effectId != -1 && (EFFECT_KEY | (u64)net.players[i].effectId) == key) return true;
	return false;
}

// Their poses are about to be written over. The still one stands in for a frame.
static void dropEffectPoses(void) {
	for (int i = 0; i < EFFECTS_SHOWN; i++) if (poseInBank(effects[i].pose)) effects[i].pose = NULL;
}

static float worldGround(int plane, float x, float y) {
	return groundHeight(plane, x - (net.zoneX - 6) * 8, y - (net.zoneY - 6) * 8) * 128.0f;
}

static const NetNpc* effectTarget(int target) {
	if (target > 0) {
		for (int i = 0; i < net.npcCount; i++) if (net.npcs[i].index == target - 1) return &net.npcs[i];
	} else if (target < 0) {
		if (-target - 1 == net.selfId) return &net.self;
		for (int i = 0; i < net.playerCount; i++) if (net.players[i].index == -target - 1) return &net.players[i];
	}
	return NULL;
}

// ProjAnim.setTarget. x and y are world tiles, and height is upwards.
static void aimProjectile(ShownEffect* e, float x, float y, float height) {
	const NetEffect* f = &e->from;
	if (!e->moving) {
		float dx = x - f->x * 0.5f, dy = y - f->y * 0.5f, distance = sqrtf(dx * dx + dy * dy);
		float along = distance > 0 ? f->start / 128.0f / distance : 0;
		e->x = f->x * 0.5f + dx * along;
		e->y = f->y * 0.5f + dy * along;
		e->height = worldGround(f->plane, f->x * 0.5f, f->y * 0.5f) + f->height;
	}
	float left = f->end + 1 - (e->moving ? e->age : (float)f->delay);
	if (left < 1) left = 1;
	e->speedX = (x - e->x) * 128.0f / left;
	e->speedY = (y - e->y) * 128.0f / left;
	e->speed = sqrtf(e->speedX * e->speedX + e->speedY * e->speedY);
	if (f->slope == -1) {
		e->rise = (height - e->height) / left;
		e->lift = 0;
	} else {
		if (!e->moving) e->rise = e->speed * tanf(f->slope * 0.02454369f);
		e->lift = (height - e->height - e->rise * left) * 2.0f / (left * left);
	}
}

// ProjAnim.update
static void moveProjectile(ShownEffect* e, const SeqDef* s, float cycles) {
	e->moving = true;
	e->x += e->speedX * cycles / 128.0f;
	e->y += e->speedY * cycles / 128.0f;
	e->height += e->rise * cycles + e->lift * 0.5f * cycles * cycles;
	e->rise += e->lift * cycles;
	e->yaw = ((int)(atan2f(e->speedX, e->speedY) * 325.949f) + 1024) & 2047;
	e->pitch = (int)(atan2f(-e->rise, e->speed) * 325.949f) & 2047;
	if (!s) return;
	e->frameClock += cycles;
	for (int guard = 0; guard < 64 && e->frameClock > s->delays[e->frame]; guard++) {
		e->frameClock -= s->delays[e->frame];
		if (++e->frame < s->frameCount) continue;
		e->frame -= s->replayoff;
		if (e->frame < 0 || e->frame >= s->frameCount) e->frame = 0;
	}
}

static void endEffect(ShownEffect* e) {
	if (e->ready) effectsShown++;
	else {
		effectsMissed++;
		effectLastMissed = e->from.id;
	}
	e->used = false;
}

static void stepEffect(ShownEffect* e, float cycles) {
	const NetEffect* f = &e->from;
	e->age += cycles;
	if (f->plane != net.plane || (f->projectile && e->age > f->end)) {
		endEffect(e);
		return;
	}
	// The model is asked for during the delay, so it is usually here in time.
	bool known;
	const EffectDef* d = effectHere(f->id, &known);
	if (known && !d) {
		endEffect(e);
		return;
	}
	const SeqDef* s = effectSeq(d);
	bool here = d && poseEffect(d, s, e->frame, &e->pose);
	if (here && e->age >= f->delay) e->ready = true;
	if (e->age < f->delay) return;
	if (f->projectile) {
		const NetNpc* to = effectTarget(f->target);
		if (!e->moving) aimProjectile(e, f->toX * 0.5f, f->toY * 0.5f, worldGround(f->plane, f->toX * 0.5f, f->toY * 0.5f) + f->toHeight);
		if (to && to->placed) aimProjectile(e, to->viewX + (net.zoneX - 6) * 8, to->viewY + (net.zoneY - 6) * 8, groundHeight(net.plane, to->viewX, to->viewY) * 128.0f + f->toHeight);
		moveProjectile(e, s, cycles);
		return;
	}
	if (!e->ready) {
		e->waited += (int)(cycles + 0.5f);
		if (e->waited > EFFECT_WAIT_CYCLES) endEffect(e);
		return;
	}
	// SpotAnim.advanceAnimation: played once. One with no animation is never shown.
	if (!s) {
		endEffect(e);
		return;
	}
	e->frameClock += cycles;
	while (e->used && e->frameClock > s->delays[e->frame]) {
		e->frameClock -= s->delays[e->frame];
		if (++e->frame >= s->frameCount) endEffect(e);
	}
}

// Protocol: a new effect on someone replaces the current one unless that matters more.
static void takePersonEffect(NetNpc* n, int cycles) {
	if (n->pendingEffect == NET_NO_SEQ) return;
	if (n->pendingEffect == -1) {
		n->effectId = -1;
		n->pendingEffect = NET_NO_SEQ;
		return;
	}
	bool known, knownNow;
	const EffectDef* d = effectHere(n->pendingEffect, &known);
	if (!known) {
		n->pendingEffectDelay -= cycles;
		return;
	}
	const EffectDef* now = n->effectId != -1 ? effectHere(n->effectId, &knownNow) : NULL;
	const SeqDef *next = effectSeq(d), *current = effectSeq(now);
	if (d && (!next || !current || next->priority >= current->priority)) {
		n->effectId = d->id;
		n->effectDelay = n->pendingEffectDelay > 0 ? n->pendingEffectDelay : 0;
		n->effectHeight = n->pendingEffectHeight;
		n->effectFrame = n->effectClock = n->effectWait = 0;
		n->effectPose = NULL;
		n->effectPoseKey = 0;
		n->effectHeard = 0;
		effectsOnPeople++;
	}
	n->pendingEffect = NET_NO_SEQ;
}

// The last part of NpcList.processAnimations
static void stepPersonEffect(NetNpc* n, int cycles) {
	takePersonEffect(n, cycles);
	if (n->effectId == -1) return;
	bool known;
	const EffectDef* d = effectHere(n->effectId, &known);
	const SeqDef* s = effectSeq(d);
	if (!s) {
		if (known) n->effectId = -1;
		return;
	}
	const u8* pose;
	bool first = n->effectPoseKey == 0;
	if (first) {
		bool here = poseEffect(d, s, 0, &pose);
		if (n->effectDelay > cycles) {
			n->effectDelay -= cycles;
			return;
		}
		n->effectDelay = 0;
		if (!here) {
			n->effectWait += cycles;
			if (n->effectWait > EFFECT_WAIT_CYCLES) {
				effectLastMissed = n->effectId;
				n->effectId = -1;
				effectsMissed++;
			}
			return;
		}
	}
	if (first && !n->effectHeard) entitySound(n, s, 0);
	n->effectHeard = 1;
	for (int c = 0; c < cycles; c++) {
		n->effectClock++;
		if (n->effectClock > s->delays[n->effectFrame]) {
			n->effectClock = 1;
			entitySound(n, s, n->effectFrame + 1);
			if (++n->effectFrame >= s->frameCount) {
				n->effectId = -1;
				effectsShown++;
				return;
			}
		}
	}
	if (poseEffect(d, s, n->effectFrame, &pose)) {
		n->effectPose = pose;
		n->effectPoseKey = EFFECT_KEY | (u64)n->effectId;
	}
}

// Runs once per frame, before anyone asks the loader for a character: an effect is over sooner than they leave.
static void updateEffects(double frameMs, int cycles) {
	float passed = (float)(frameMs / CLIENT_CYCLE_MS);
	if (passed > 10) passed = 10;
	for (int i = 0; i < net.effectCount; i++) {
		ShownEffect* e = NULL;
		for (int k = 0; k < EFFECTS_SHOWN && !e; k++) if (!effects[k].used) e = &effects[k];
		if (!e) {
			effectsMissed++;
			continue;
		}
		memset(e, 0, sizeof(*e));
		e->from = net.effects[i];
		e->used = true;
		e->x = e->from.x * 0.5f;
		e->y = e->from.y * 0.5f;
		if (!e->from.projectile) e->height = worldGround(e->from.plane, e->x, e->y) + e->from.height;
		effectsStarted++;
	}
	net.effectCount = 0;
	for (int i = 0; i < EFFECTS_SHOWN; i++) if (effects[i].used) stepEffect(&effects[i], passed);
	stepPersonEffect(&net.self, cycles);
	for (int i = 0; i < net.npcCount; i++) stepPersonEffect(&net.npcs[i], cycles);
	for (int i = 0; i < net.playerCount; i++) stepPersonEffect(&net.players[i], cycles);
}

static const u8* blendEffect(u64 key, const EffectDef* d, int frame, int gone) {
	const SeqDef* s = effectSeq(d);
	const NpcModel* m = s ? findNpcModel(key) : NULL;
	if (!m || !m->indexCount) return NULL;
	AnimStep step = {s, frame, frame + 1 < s->frameCount ? frame + 1 : -1, gone};
	return blendPose(m, &step, NULL);
}

static void blendPersonEffect(NetNpc* n) {
	bool known;
	n->effectBlended = NULL;
	if (blendOff || n->effectId == -1 || !n->effectPose || n->effectPoseKey != (EFFECT_KEY | (u64)n->effectId)) return;
	n->effectBlended = blendEffect(n->effectPoseKey, effectHere(n->effectId, &known), n->effectFrame, n->effectClock - 1);
}

// Spells are short and few, and all of them get this.
static void blendEffects(void) {
	bool known;
	for (int i = 0; i < EFFECTS_SHOWN; i++) {
		ShownEffect* e = &effects[i];
		e->blended = NULL;
		if (blendOff || !e->used || !e->ready || !e->pose || e->age < e->from.delay) continue;
		e->blended = blendEffect(EFFECT_KEY | (u64)e->from.id, effectHere(e->from.id, &known), e->frame, (int)e->frameClock);
	}
	blendPersonEffect(&net.self);
	for (int i = 0; i < net.npcCount; i++) blendPersonEffect(&net.npcs[i]);
	for (int i = 0; i < net.playerCount; i++) blendPersonEffect(&net.players[i]);
}

static void resetEffects(void) {
	memset(effects, 0, sizeof(effects));
}

static void drawPersonEffect(const NetNpc* n, bool clear, const C3D_Mtx* mvp, float limit) {
	if (n->effectId == -1 || n->effectPoseKey != (EFFECT_KEY | (u64)n->effectId) || !n->placed || !n->hasModel) return;
	const NpcModel* m = findNpcModel(n->effectPoseKey);
	if (!m || (clear && !m->clear)) return;
	Placing at = {n->viewX, n->viewY, standHeight(net.plane, n->viewX, n->viewY) * 128.0f + n->effectHeight, (int)n->viewAngle, 0, 0, 0};
	Placing tilt;
	bool known;
	const EffectDef* d = effectHere(n->effectId, &known);
	if (d && d->leans && tiltOf(n, &tilt)) {
		at = tilt;
		at.rise = n->effectHeight;
	}
	drawModelPlaced(m, n->effectBlended ? n->effectBlended : n->effectPose ? n->effectPose : m->restPose, &at, mvp, limit);
	effectDraws++;
}

static void drawEffectsOnce(bool clear, const C3D_Mtx* mvp, float limit) {
	for (int i = 0; i < EFFECTS_SHOWN; i++) {
		const ShownEffect* e = &effects[i];
		if (!e->used || !e->ready || e->age < e->from.delay) continue;
		const NpcModel* m = findNpcModel(EFFECT_KEY | (u64)e->from.id);
		if (!m || (clear && !m->clear)) continue;
		Placing at = {e->x - (net.zoneX - 6) * 8, e->y - (net.zoneY - 6) * 8, e->height, e->yaw, e->pitch, 0, 0};
		drawModelPlaced(m, e->blended ? e->blended : e->pose ? e->pose : m->restPose, &at, mvp, limit);
		effectDraws++;
	}
	if (!selfHidden) drawPersonEffect(&net.self, clear, mvp, limit);
	for (int i = 0; i < net.npcCount; i++) drawPersonEffect(&net.npcs[i], clear, mvp, limit);
	for (int i = 0; i < net.playerCount; i++) drawPersonEffect(&net.players[i], clear, mvp, limit);
}

// Solid faces first, then the see-through ones over them, which must not hide each other or what is behind.
static void drawEffects(const C3D_Mtx* mvp, float limit) {
	effectDraws = 0;
	alphaTestHeld = true;
	C3D_AlphaTest(true, GPU_GEQUAL, 254);
	drawEffectsOnce(false, mvp, limit);
	C3D_AlphaTest(true, GPU_LESS, 254);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_COLOR);
	drawEffectsOnce(true, mvp, limit);
	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	alphaTestHeld = false;
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
}
