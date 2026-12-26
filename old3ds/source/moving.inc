// Animated objects: fires, fountains, flags, and whatever the server tells to move once, such as a lever. The map's mesh
// holds a still copy of each. Near the player that copy is blanked and a posed one is drawn in its place. Every object
// with the same model shares one pose, so a street of torches costs little more than one torch.
//
// Everything here that changes GPU memory runs at the start of a frame, when the GPU is idle.

#define MOVING_POOL_SIZE (1276u * 1024)
#define MOVING_BLOCKS 384
#define MOVING_SHOWN 60      // the nearest ones move and the rest keep still
#define MOVING_REACH 8       // tiles, past which they keep still as well
#define MOVING_POSES 6       // the most that take their next pose in one picture. The rest follow in the next
#define MOVING_WAIT_MS 3000 // an animation played once is let go if it cannot be loaded by then

typedef struct {
	size_t at, size;
} MovingBlock;

static u8* movingPool = NULL;
static MovingBlock movingBlocks[MOVING_BLOCKS]; // in order of place
static int movingBlockCount = 0;
static MovingSet movingMap; // from the map files. movingExtra is from the server
static bool movingDirty = true, movingOff = false; // off is for comparisons in the self-test
static int movingOnCount = 0;
static long movingPoses = 0, movingDrawn = 0, movingNoRoom = 0, movingOnces = 0;
static double movingMsMax = 0;
static int movingSmooth = 8, movingCalm = 0; // how many are posed between frames, and pictures with time to spare

static MovingSet* movingSet(int i) {
	return i ? &movingExtra : &movingMap;
}

// As in the original, where in its animation an object begins is a matter of chance. Those that share a model share it.
static u32 movingRandom(void) {
	static u32 state = 0;
	if (!state) state = (u32)svcGetSystemTick() | 1;
	state ^= state << 13;
	state ^= state >> 17;
	return state ^= state << 5;
}

static u8* movingAlloc(size_t size) {
	size = (size + 15) & ~(size_t)15;
	if (!movingPool || movingBlockCount == MOVING_BLOCKS) return NULL;
	size_t at = 0;
	int i = 0;
	for (; i < movingBlockCount && movingBlocks[i].at - at < size; i++) at = movingBlocks[i].at + movingBlocks[i].size;
	if (i == movingBlockCount && MOVING_POOL_SIZE - at < size) return NULL;
	memmove(&movingBlocks[i + 1], &movingBlocks[i], sizeof(MovingBlock) * (size_t)(movingBlockCount - i));
	movingBlocks[i] = (MovingBlock){at, size};
	movingBlockCount++;
	return movingPool + at;
}

static void movingRelease(MovingModel* m) {
	if (!m->gpu) return;
	size_t at = (size_t)(m->gpu - movingPool);
	for (int i = 0; i < movingBlockCount; i++) {
		if (movingBlocks[i].at != at) continue;
		memmove(&movingBlocks[i], &movingBlocks[i + 1], sizeof(MovingBlock) * (size_t)(--movingBlockCount - i));
		break;
	}
	m->gpu = NULL;
	m->posed = -1;
}

static size_t movingIndexBytes(const MovingModel* m) {
	return ((size_t)m->indexCount * 2 + 15) & ~(size_t)15;
}

// The frame a sequence shows after so many client cycles, or -1 once it has ended. gone is how long it has been there.
static int movingFrame(const SeqDef* s, long cycles, int* gone) {
	long total = 0, loop = 0;
	int from = s->frameCount - s->replayoff;
	for (int i = 0; i < s->frameCount; i++) {
		total += s->delays[i];
		if (i >= from) loop += s->delays[i];
	}
	if (cycles >= total) {
		if (s->replayoff <= 0 || from < 0 || loop <= 0) return -1;
		cycles = total - loop + (cycles - total) % loop;
	}
	for (int i = 0; i < s->frameCount; i++) {
		*gone = (int)cycles;
		if (cycles < s->delays[i]) return i;
		cycles -= s->delays[i];
	}
	return s->frameCount - 1;
}

// Works out the frame to show now and writes it, if it is not already there. False if it is not to be had yet.
static bool movingPose(MovingModel* m, bool once, long now, bool smooth) {
	if (!seqHere(m->seq)) return false;
	const SeqDef* s = anim_get_seq(m->seq);
	if (!s || !s->frames || s->frameCount < 1 || (!once && s->replayoff <= 0)) {
		m->broken = 1; // nothing to play, or nothing that goes on
		return false;
	}
	long cycles = (u32)((u32)now - (u32)(once ? m->startedAt : 0)) / 20u;
	int missing = -1;
	AnimStep step = {s, 0, -1, 0};
	int frame = step.frame = movingFrame(s, once && !m->startedAt ? 0 : cycles + (once ? 0 : m->phase), &step.gone);
	if (frame < 0) return true;
	if (smooth && step.gone > 0) {
		step.next = frame + 1 < s->frameCount ? frame + 1 : frame + 1 - s->replayoff;
		if (step.next < 0 || step.next >= s->frameCount) step.next = -1;
		if (step.next >= 0 && !anim_frame_ready(s, step.next, &missing)) requestFrames(missing);
	}
	if (!anim_step_blends(&step)) step.gone = 0;
	if (frame == m->posed && step.gone == m->gone) return true;
	if (!anim_frame_ready(s, frame, &missing)) {
		requestFrames(missing);
		return m->posed >= 0;
	}
	if (m->vertexCount > poseScratchSize) {
		int32_t* grown = realloc(poseScratch, (size_t)m->vertexCount * 3 * 4);
		if (!grown) return false;
		poseScratch = grown;
		poseScratchSize = m->vertexCount;
	}
	size_t indexBytes = movingIndexBytes(m);
	if (!m->gpu) {
		m->gpu = movingAlloc(indexBytes + (size_t)m->cornerCount * VERT_SIZE);
		if (!m->gpu) {
			movingNoRoom++;
			return false;
		}
		memcpy(m->gpu, m->indices, (size_t)m->indexCount * 2);
		GSPGPU_FlushDataCache(m->gpu, (u32)indexBytes);
	}
	int32_t *vx = poseScratch, *vy = poseScratch + poseScratchSize, *vz = poseScratch + poseScratchSize * 2;
	moving_pose(m, &step, &scene.terrain, vx, vy, vz);
	u8* out = m->gpu + indexBytes;
	const u8* colours = fadedColours(m->colours, m->cornerCount, m->cornerBone, &step, NULL);
	for (u32 k = 0; k < m->cornerCount; k++) {
		int v = m->cornerVertex[k];
		s16 p[4] = {(s16)vx[v], (s16)vy[v], (s16)vz[v], m->across[k]};
		memcpy(out + k * VERT_SIZE, p, 8);
		memcpy(out + k * VERT_SIZE + 8, colours + k * 4, 4);
	}
	GSPGPU_FlushDataCache(out, m->cornerCount * VERT_SIZE);
	m->posed = frame;
	m->gone = step.gone;
	movingPoses++;
	return true;
}

// The still copy of an object in the map, which is in several stretches if it has textures.
static size_t stillCount(const MeshObject* o) {
	size_t count = o->count;
	while (o->more) count += (++o)->count;
	return count;
}

// Puts it back from saved, or takes it away into saved.
static void stillSwap(const MeshObject* o, u16* saved, bool back) {
	for (;; o++) {
		u16* range = mesh.chunks[o->chunk].indices + o->start;
		size_t bytes = (size_t)o->count * 2;
		if (back) {
			memcpy(range, saved, bytes);
		} else {
			memcpy(saved, range, bytes);
			memset(range, 0, bytes);
		}
		if (bytes) {
			meshMarkChanged(range, bytes);
			GSPGPU_FlushDataCache(range, (u32)bytes);
		}
		saved += o->count;
		if (!o->more) return;
	}
}

// The indices of a still copy that is taken away, or NULL if this one is not.
static const u16* movingSaved(u32 object) {
	for (int k = 0; k < 2; k++) {
		const MovingSet* s = movingSet(k);
		for (int i = 0; i < s->placeCount; i++) {
			const MovingPlace* p = &s->places[i];
			if (!p->on || !p->saved || p->object < 0 || (u32)p->object > object) continue;
			const u16* at = p->saved;
			for (u32 o = (u32)p->object;; o++) {
				if (o == object) return at;
				at += mesh.objects[o].count;
				if (!mesh.objects[o].more) break;
			}
		}
	}
	return NULL;
}

static void movingHide(MovingSet* s, MovingPlace* p) {
	if (!p->on) return;
	p->on = 0;
	movingOnCount--;
	for (int i = 0; i < p->partCount; i++) {
		MovingModel* m = &s->models[p->parts[i].model];
		if (--m->users == 0) movingRelease(m);
	}
	if (p->dynamic != -1) dynamicObjects[p->dynamic].moving = false;
	if (p->saved && p->object != -1) stillSwap(&mesh.objects[p->object], p->saved, true);
	free(p->saved);
	p->saved = NULL;
}

#ifdef OLD3DS
// Its still copy is gone from the mesh, so there is nothing to put back.
static void movingLetGo(MovingSet* s, MovingPlace* p) {
	p->object = -1;
	movingHide(s, p);
}

static void movingForgetExtra(void) {
	for (int i = 0; i < movingExtra.placeCount; i++) movingHide(&movingExtra, &movingExtra.places[i]);
	for (int i = 0; i < movingExtra.modelCount; i++) movingRelease(&movingExtra.models[i]);
	moving_free(&movingExtra);
	movingDirty = true;
}
#endif

static bool movingShow(MovingSet* s, MovingPlace* p, long now) {
	if (p->on) return true;
	if (p->object == -1 && p->dynamic == -1) return false;
	for (int i = 0; i < p->partCount; i++) {
		MovingModel* m = &s->models[p->parts[i].model];
		if (m->broken) return false;
		if (movingPose(m, p->once, now, false) && m->gpu) continue;
		for (int k = 0; k <= i; k++) if (s->models[p->parts[k].model].users == 0) movingRelease(&s->models[p->parts[k].model]);
		return false;
	}
	if (p->object != -1) {
		const MeshObject* o = &mesh.objects[p->object];
		p->saved = malloc(stillCount(o) * 2);
		if (!p->saved) return false;
		stillSwap(o, p->saved, false);
	} else {
		dynamicObjects[p->dynamic].moving = true;
	}
	for (int i = 0; i < p->partCount; i++) {
		MovingModel* m = &s->models[p->parts[i].model];
		m->users++;
		m->seen = 1;
		if (p->once) m->startedAt = now;
	}
	p->on = 1;
	movingOnCount++;
	return true;
}

// Another animation at the same place waits while one is played once.
static void movingHoldPlace(const MovingPlace* once, bool hold) {
	for (int k = 0; k < 2; k++) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->placeCount; i++) {
			MovingPlace* p = &s->places[i];
			if (p->once || p->level != once->level || p->x != once->x || p->y != once->y || p->layer != once->layer) continue;
			if (hold) movingHide(s, p);
			p->waiting = hold;
		}
	}
	movingDirty = true;
}

static void movingEndOnce(MovingPlace* p) {
	movingHide(&movingExtra, p);
	p->gone = 1;
	movingHoldPlace(p, false);
}

static int movingDistance(const MovingPlace* p, int x, int y) {
	int dx = p->x - x, dy = p->y - y;
	return (int)sqrtf((float)(dx * dx + dy * dy));
}

// Decides which objects move: all in view distance, or the nearest if those are too many.
static void movingChoose(int x, int y, long now) {
	int counts[64] = {0}, reach = MOVING_REACH, sum = 0;
	for (int k = 0; k < 2; k++) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->placeCount; i++) {
			const MovingPlace* p = &s->places[i];
			int d = movingDistance(p, x, y);
			if (!p->gone && !p->waiting && !p->once && d < 64) counts[d]++;
		}
	}
	for (int d = 0; d < reach; d++) if ((sum += counts[d]) > MOVING_SHOWN) reach = d;
	if (movingOff) reach = -10;
	bool all = true;
	for (int pass = 0; pass < 2; pass++) // those that stop make room first
		for (int k = 0; k < 2; k++) {
			MovingSet* s = movingSet(k);
			for (int i = 0; i < s->placeCount; i++) {
				MovingPlace* p = &s->places[i];
				if (p->gone || p->waiting || p->once || p->stuck) continue;
				int d = movingDistance(p, x, y);
				if (pass == 0 && p->on && d > reach + 1) movingHide(s, p);
				if (pass == 1 && !p->on && d < reach && movingOnCount < MOVING_SHOWN + 32 && !movingShow(s, p, now)) all = false;
			}
		}
	movingDirty = !all && framesJob.state != JOB_IDLE; // still loading, so look again soon
}

// Drops what is over, so that hours in one place cannot fill the lists.
static void movingSweep(void) {
	MovingSet* s = &movingExtra;
	int kept = 0, models = 0;
	for (int i = 0; i < s->placeCount; i++) if (!s->places[i].gone) s->places[kept++] = s->places[i];
	s->placeCount = kept;
	for (int m = 0; m < s->modelCount; m++) {
		bool used = false;
		for (int i = 0; i < kept; i++)
			for (int k = 0; k < s->places[i].partCount; k++) {
				if (s->places[i].parts[k].model != m) continue;
				s->places[i].parts[k].model = models;
				used = true;
			}
		if (!used) {
			movingRelease(&s->models[m]);
			moving_free_model(&s->models[m]);
			continue;
		}
		if (models != m) s->models[models] = s->models[m];
		models++;
	}
	s->modelCount = models;
}

static void movingUpdate(void) {
	static int wait = 0, lastX, lastY;
	if (!online || !mapLoaded) return;
	u64 tick = svcGetSystemTick();
	long now = nowMs();
	for (int i = 0; i < movingExtra.placeCount; i++) {
		MovingPlace* p = &movingExtra.places[i];
		if (!p->once || p->gone) continue;
		if (!p->on) {
			if (!movingShow(&movingExtra, p, now) && ((u32)now - (u32)p->askedAt > MOVING_WAIT_MS || movingExtra.models[p->parts[0].model].broken)) movingEndOnce(p);
			continue;
		}
		const MovingModel* m = &movingExtra.models[p->parts[0].model];
		int gone;
		if (movingFrame(anim_get_seq(m->seq), (long)((u32)now - (u32)m->startedAt) / 20, &gone) < 0) movingEndOnce(p);
	}
	int x = (int)floorf(targetX) + mapShiftX, y = (int)floorf(-targetZ) + mapShiftY;
	if (++wait >= (movingDirty ? 4 : 60) || x != lastX || y != lastY) {
		wait = 0;
		lastX = x;
		lastY = y;
		if (movingExtra.placeCount > 64) movingSweep();
		movingChoose(x, y, now);
	}
	// As with people, as many as there is time for are posed between their frames, and always the same ones.
	static int turn = 0;
	int smooth = 0, posed = 0;
	bool late = false;
	u64 start = svcGetSystemTick();
	for (int k = 0; k < 2; k++) {
		MovingSet* s = movingSet(k);
		for (int n = 0; n < s->modelCount; n++) {
			MovingModel* m = &s->models[(n + turn) % s->modelCount]; // not always the same ones first
			if (m->users && m->seen && (posed < MOVING_POSES || m->posed < 0 || m->startedAt)) {
				const int before = m->posed;
				bool between = !blendOff && smooth < movingSmooth;
				movingPose(m, m->startedAt != 0, now, between);
				if (m->posed != before) posed++;
				if (between) {
					smooth++;
					if (!late && blendSince(start) > BLEND_MOVING_MS) {
						late = true;
						movingSmooth = smooth > 1 ? smooth - 1 : 1;
					}
				}
			}
			m->seen = 0;
		}
	}
	turn = (turn + 1) & 0xFFF;
	if (late) movingCalm = 0;
	else if (smooth == movingSmooth && movingSmooth < MOVING_BLOCKS && blendSince(start) < BLEND_MOVING_MS * 0.7 && ++movingCalm >= 30) {
		movingCalm = 0;
		movingSmooth++;
	}
	double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	if (ms > movingMsMax) movingMsMax = ms;
}

static void movingDraw(const C3D_Mtx* mapMvp) {
	if (!online || movingOnCount == 0) return;
	float limit = (float)RADII[radiusIndex] + 1.6f;
	for (int k = 0; k < 2; k++) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->placeCount; i++) {
			const MovingPlace* p = &s->places[i];
			if (!p->on || (modeIndex == 1 && mapDetail.decor && p->layer == 3) || roofHides(p->level, p->x, p->y) || furnitureHides(p->level, p->x, p->y, p->layer)) continue;
			for (int n = 0; n < p->partCount; n++) {
				const MovingPart* part = &p->parts[n];
				MovingModel* m = &s->models[part->model];
				float x = part->x / 128.0f - mapShiftX, z = -part->z / 128.0f + mapShiftY;
				float px = x - targetX, pz = z - targetZ;
				if (sqrtf(px * px + pz * pz) > limit) continue;
				// Animation can reach beyond the resting shape.
				float top = m->top / 128.0f, bottom = m->bottom / 128.0f, reach = m->reach / 128.0f, half = (top + bottom) * 0.5f;
				if (!noViewTest && !sphereVisible(x, -part->y / 128.0f + top - half, z, sqrtf(reach * reach + half * half) * 1.5f + 0.25f)) continue;
				m->seen = 1;
				if (C3D_GetCmdBufUsage() > CMDBUF_LIMIT) return;
				C3D_Mtx out = *mapMvp;
				Mtx_Translate(&out, (float)part->x, (float)part->y, (float)part->z, true);
				C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uLoc_mvp, &out);
				lampsForThing((float)part->x, (float)part->y, (float)part->z, 0, 1, (float)m->reach, false);
				C3D_BufInfo* buf = C3D_GetBufInfo();
				BufInfo_Init(buf);
				BufInfo_Add(buf, m->gpu + movingIndexBytes(m), VERT_SIZE, 2, 0x10);
				drawPieces(m->pieces, m->pieceCount, (const u16*)m->gpu);
				movingDrawn++;
				trisSubmitted += m->indexCount / 3;
			}
		}
	}
}

static void movingClear(void) {
	moving_free(&movingMap);
	moving_free(&movingExtra);
	movingBlockCount = 0;
	movingOnCount = 0;
	movingDirty = true;
}

// A finished map comes with its own list.
static void movingInstall(MovingSet* from) {
	movingClear();
	movingMap = *from;
	memset(from, 0, sizeof(*from));
	for (int i = 0; i < movingMap.modelCount; i++) {
		const LocDef* d = movingMap.models[i].def;
		movingMap.models[i].phase = d->inStep ? 0 : (u16)(movingRandom() % 20000);
	}
	roofStale = true;
}

// The old map was cut down while the next one is built. Its objects have moved, so what moves goes on and the rest stays still.
static void movingTrimmed(void) {
	for (int k = 0; k < 2; k++) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->placeCount; i++) {
			MovingPlace* p = &s->places[i];
			free(p->saved);
			p->saved = NULL;
			if (p->object != -1) p->stuck = 1;
			p->object = -1;
		}
	}
}

// The server took away what stands here.
static void movingRemoveAt(int level, int x, int y, int layer, int id) {
	for (int k = 1; k >= 0; k--) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->placeCount; i++) {
			MovingPlace* p = &s->places[i];
			if (p->gone || p->level != level || p->x != x || p->y != y || p->layer != layer || (id != -1 && p->id != id)) continue;
			movingHide(s, p);
			p->waiting = 0;
			p->gone = 1;
		}
	}
}

// Before a chunk goes back to how the map files have it.
static void movingResetChunk(int chunkX, int chunkY) {
	for (int k = 1; k >= 0; k--) {
		MovingSet* s = movingSet(k);
		for (int i = 0; i < s->placeCount; i++) {
			MovingPlace* p = &s->places[i];
			if (p->x < chunkX || p->x >= chunkX + 8 || p->y < chunkY || p->y >= chunkY + 8) continue;
			if (k) movingHide(s, p);
			p->gone = (uint8_t)k;
			p->waiting = 0;
		}
	}
	movingDirty = true;
}

// Takes over what a scene of one object has. Those already moving elsewhere lend their model.
static void movingAppend(int dynamic, int object, int seq) {
	MovingSet made = {0}, *s = &movingExtra;
	int moved[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
	moving_collect(&made, &scene, NULL, world.palette, seq);
	for (int i = 0; i < made.placeCount && made.modelCount <= 8; i++) {
		MovingPlace p = made.places[i];
		int kept = 0;
		for (int k = 0; k < p.partCount; k++) {
			MovingModel* m = &made.models[p.parts[k].model];
			int at = moved[p.parts[k].model];
			for (int n = 0; n < s->modelCount && at == -1 && seq == -1 && !m->fitted; n++) {
				const MovingModel* o = &s->models[n];
				if (o->def == m->def && o->seq == m->seq && o->shape == m->shape && o->rotation == m->rotation && !o->fitted && !o->startedAt && o->cornerCount == m->cornerCount) at = n;
			}
			if (at == -1) {
				if (s->modelCount == s->modelRoom) {
					int room = s->modelRoom ? s->modelRoom * 2 : 16;
					MovingModel* grown = realloc(s->models, sizeof(MovingModel) * (size_t)room);
					if (!grown) break;
					s->models = grown;
					s->modelRoom = room;
				}
				at = s->modelCount++;
				s->models[at] = *m;
				memset(m, 0, sizeof(*m)); // no longer this set's to free
			}
			moved[p.parts[k].model] = at;
			p.parts[k].model = at;
			kept++;
		}
		if (kept < p.partCount) break;
		if (s->placeCount == s->placeRoom) {
			int room = s->placeRoom ? s->placeRoom * 2 : 16;
			MovingPlace* grown = realloc(s->places, sizeof(MovingPlace) * (size_t)room);
			if (!grown) break;
			s->places = grown;
			s->placeRoom = room;
		}
		p.dynamic = dynamic;
		p.object = object;
		p.once = seq != -1;
		p.askedAt = nowMs();
		s->places[s->placeCount++] = p;
	}
	moving_free(&made);
	movingDirty = true;
}

// The server tells an object to play an animation once.
static void movingOnce(int seq, int level, int x, int y, int layer, int shape, int rotation) {
	int object = -1, dynamic = -1, id = -1;
	for (int i = 0; i < movingExtra.placeCount; i++) {
		MovingPlace* p = &movingExtra.places[i];
		if (p->once && !p->gone && p->level == level && p->x == x && p->y == y && p->layer == layer) movingEndOnce(p);
	}
	if (seq == -1) return;
	for (int i = 0; i < dynamicCount; i++) {
		const DynamicObject* d = &dynamicObjects[i];
		if (d->vertexCount && d->level == level && d->x == x && d->y == y && d->layer == layer) dynamic = i, id = d->id;
	}
	for (u32 i = 0; i < mesh.objectCount && dynamic == -1; i++) {
		const MeshObject* o = &mesh.objects[i];
		if (i > 0 && o[-1].more) continue; // the rest of the one before
		if (o->level == level && o->x == x && o->y == y && o->layer == layer && !alreadyHidden(o)) object = (int)i, id = o->id;
	}
	if (id == -1) return;
	LocPlacement placement = {id, shape, rotation, level, x, y};
	scene.keepBones = 1;
	sceneOnly(id, level, x, y);
	scene_add_loc(&scene, &placement);
	scene_merge(&scene);
	scene_resolve_dynamic(&scene);
	scene.keepBones = 0;
	int before = movingExtra.placeCount;
	movingAppend(dynamic, object, seq);
	scene_free(&scene);
	if (movingExtra.placeCount == before) return;
	movingOnces++;
	MovingPlace wanted = movingExtra.places[before];
	movingHoldPlace(&wanted, true);
}
