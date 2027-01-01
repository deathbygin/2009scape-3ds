// The Door Kicker plugin: whoever opens a door kicks it. It comes from a plugin for RuneLite by Hydrox:
// https://github.com/Enriath/external-plugins/tree/door-kicker
// As there, it is for what is called a door and can be opened, so not for a gate or a large door, and any other action
// chosen on the way there puts it out of mind. Nothing of it is sent, so nobody else sees it.

#define KICK_SEQ 423
#define KICK_NEAR 128 // as far as the middle of the tile beside it

static struct {
	bool waits;
	int x, y;   // the door, in the whole world, as land may be loaded on the way
	long kicks; // for the self-test
} kick;

static void kickForget(void) {
	kick.waits = false;
}

// Asks for the animation while they still walk, and says whether it can begin.
static bool kickReady(void) {
	int missing = -1;
	if (!seqHere(KICK_SEQ)) return false;
	const SeqDef* s = anim_get_seq(KICK_SEQ);
	if (!s || !s->frames) return false;
	for (int i = 0; i < s->frameCount; i++) {
		if (anim_frame_ready(s, i, &missing)) continue;
		requestFrames(missing);
		return false;
	}
	return true;
}

// Called for every action chosen, before it is done.
static void kickChosen(const MenuEntry* e) {
	kickForget();
	if (!prefs[PREF_KICK] || e->kind != ENTRY_OBJECT) return;
	const PickObject* p = &pickList[e->object];
	const char *name = p->def->name, *op = p->def->ops[e->option];
	size_t length = name ? strlen(name) : 0;
	if (!op || strcmp(op, "Open") || length < 4 || strcmp(name + length - 4, "Door")) return;
	kick.waits = true;
	kick.x = (net.zoneX - 6) * 8 + p->tileX;
	kick.y = (net.zoneY - 6) * 8 + p->tileY;
}

// Every frame, once it is known where the player is.
static void kickUpdate(void) {
	if (!kick.waits) return;
	if (!prefs[PREF_KICK]) {
		kickForget();
		return;
	}
	const int dx = (kick.x - (net.zoneX - 6) * 8) * 128 + 64 - net.self.fineX, dy = (kick.y - (net.zoneY - 6) * 8) * 128 + 64 - net.self.fineY;
	if (!kickReady() || dx * dx + dy * dy > KICK_NEAR * KICK_NEAR) return;
	kickForget();
	net.self.seqId = -1; // whatever they were doing gives way, as in the original
	startSeq(&net.self, KICK_SEQ, 0);
	kick.kicks++;
}
