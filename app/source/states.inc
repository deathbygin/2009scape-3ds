// Objects that look different as the server's variables change, such as farming patches and trapdoors. The map is built
// with the variables of that moment, and an object is built again in its place when they come to mean another variant.

#define STATES_MS_A_FRAME 8 // the last one may go over it

static SceneState* statePlaces = NULL;
static int statePlaceCount = 0, statePlaceRoom = 0;
static bool statesBusy = false; // set while this does the changing, so that the server is not thought to have done it
static long statesChanged = 0;

// Takes over the list of a map just built, or empties it.
static void statesInstall(SceneState* from, int count) {
	free(statePlaces);
	statePlaces = from;
	statePlaceCount = statePlaceRoom = from ? count : 0;
}

static void statesAppend(const Scene* from) {
	if (statesBusy) return;
	for (int i = 0; i < from->stateCount; i++) {
		int at = 0;
		while (at < statePlaceCount && !(statePlaces[at].extra && statePlaces[at].gone)) at++;
		if (at == statePlaceRoom) {
			int room = statePlaceRoom + 32;
			SceneState* grown = realloc(statePlaces, sizeof(SceneState) * (size_t)room);
			if (!grown) return;
			statePlaces = grown;
			statePlaceRoom = room;
		}
		statePlaces[at] = from->states[i];
		statePlaces[at].extra = 1;
		if (at == statePlaceCount) statePlaceCount++;
	}
}

static void statesRemoveAt(int level, int x, int y, int layer) {
	for (int i = 0; i < statePlaceCount; i++) {
		SceneState* p = &statePlaces[i];
		if (p->level == level && p->x == x && p->y == y && SHAPE_LAYERS[p->shape] == layer) p->gone = 1;
	}
}

static void statesResetChunk(int chunkX, int chunkY) {
	for (int i = 0; i < statePlaceCount; i++) {
		SceneState* p = &statePlaces[i];
		if (p->x < chunkX || p->x >= chunkX + 8 || p->y < chunkY || p->y >= chunkY + 8) continue;
		p->gone = p->extra;
		p->shown = p->built;
	}
}

// Called every frame while the map on screen is the one the server speaks of.
static void statesUpdate(void) {
	long started = 0;
	for (int i = 0; i < statePlaceCount; i++) {
		SceneState* p = &statePlaces[i];
		if (p->gone) continue;
		const LocDef* base = scene_get_loc(&scene, p->id);
		if (!base) continue;
		const LocDef* now = scene_shown_loc(&scene, base);
		int wanted = now ? now->id : -1;
		if (wanted == p->shown) continue;
		if (!started) {
			started = nowMs();
			waitForGpu();
		} else if (nowMs() - started >= STATES_MS_A_FRAME) {
			return;
		}
		const LocDef* before = p->shown == -1 ? NULL : scene_get_loc(&scene, p->shown);
		int layer = SHAPE_LAYERS[p->shape];
		statesBusy = true;
		if (before && before->sounds) audioRemoveAt(p->level, p->x, p->y, layer, before->sounds);
		takeAway(p->level, p->x, p->y, layer, p->id);
		if (now) addAt(p->id, p->level, p->level, p->x, p->y, p->shape, p->rotation);
		statesBusy = false;
		p->shown = wanted;
		statesChanged++;
		panelDirty = true;
	}
}
