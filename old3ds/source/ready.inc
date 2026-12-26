// Reads what a window over the game needs before it is opened, on the loader's thread, so that the game does not stand still
// for the card: the window itself, the scripts it runs with those they call, and its pictures. Until all of that is here
// the window is not opened, which nobody notices, as it takes a fraction of a second.

#define READY_SCRIPTS 64
#define READY_SPRITES 48
#define READY_FONTS 4
#define READY_WAIT_MS 2500 // a window that takes longer is opened the slow way
#define READY_KEEP_MS 8000 // scripts nobody asked for in this time are dropped

typedef struct {
	int id;
	bool bad;
	Sprite sprite;
} ReadySprite;

static struct {
	int id; // the window being read
	bool gotIface;
	Iface iface;
	int scriptCount, spriteCount;
	int scripts[READY_SCRIPTS];
	Js5Buffer files[READY_SCRIPTS];
	ReadySprite sprites[READY_SPRITES];
	int fontCount, fonts[READY_FONTS]; // that the game did not have yet
	GameFont fontMade[READY_FONTS];
} readyWork;
static int readyDone = -1;       // the window that has been read
static long readyDoneAt = 0, readyAskedAt = 0;
static int readyAsked = -1;
static long readyTaken = 0;      // for the log: files that did not have to be read by the game

static void readyScript(int id) {
	if (id < 0 || readyWork.scriptCount == READY_SCRIPTS) return;
	for (int i = 0; i < readyWork.scriptCount; i++) if (readyWork.scripts[i] == id) return;
	readyWork.scripts[readyWork.scriptCount++] = id;
}

static void readySprite(int id) {
	if (id < 0 || readyWork.spriteCount == READY_SPRITES) return;
	for (int i = 0; i < readyWork.spriteCount; i++) if (readyWork.sprites[i].id == id) return;
	readyWork.sprites[readyWork.spriteCount++].id = id;
}

// The scripts that one calls. A file of an archive with one file to a group is the group.
static void readyCalls(const Js5Buffer* file) {
	const u8* d = file->data;
	const size_t size = file->size;
	if (size < 16) return;
	const size_t tail = (size_t)(d[size - 2] << 8 | d[size - 1]) + 14;
	if (tail > size) return;
	size_t at = 0;
	while (at < size - tail && d[at]) at++;
	at++;
	while (at + 2 < size - tail) {
		const int op = d[at] << 8 | d[at + 1];
		at += 2;
		if (op == 3) {
			while (at < size - tail && d[at]) at++;
			at++;
		} else if (op >= 100 || op == 21 || op == 38 || op == 39) at++;
		else {
			if (op == 40 && at + 4 <= size) readyScript(d[at] << 24 | d[at + 1] << 16 | d[at + 2] << 8 | d[at + 3]);
			at += 4;
		}
	}
}

static void readyRun(ModelSource* models) {
	readyWork.gotIface = iface_load(models->cache, readyWork.id, &readyWork.iface) == 0;
	readyWork.scriptCount = readyWork.spriteCount = readyWork.fontCount = 0;
	memset(readyWork.files, 0, sizeof(readyWork.files));
	memset(readyWork.sprites, 0, sizeof(readyWork.sprites));
	if (!readyWork.gotIface) return;
	for (int i = 0; i < readyWork.iface.count; i++) {
		const IfaceComponent* c = &readyWork.iface.components[i];
		if (c->type == 255) continue;
		const int32_t* hooks[] = {c->onLoad, c->onVarpChange, c->onInvChange, c->onStatChange, c->onTimer};
		const int counts[] = {c->onLoadCount, c->onVarpChangeCount, c->onInvChangeCount, c->onStatChangeCount, c->onTimerCount};
		for (int k = 0; k < 5; k++) if (hooks[k] && counts[k] > 0) readyScript(hooks[k][0]);
		if (c->type == COMP_TEXT && c->font >= 0 && readyWork.fontCount < READY_FONTS) {
			bool have = false;
			for (int k = 0; k < fontSlotCount && !have; k++) have = fontSlots[k].id == c->font;
			for (int k = 0; k < readyWork.fontCount && !have; k++) have = readyWork.fonts[k] == c->font;
			if (!have && font_load_id(models->cache, c->font, &readyWork.fontMade[readyWork.fontCount]) == 0) readyWork.fonts[readyWork.fontCount++] = c->font;
		}
		if (c->type == COMP_SPRITE) {
			readySprite(c->spriteId);
			readySprite(c->activeSpriteId);
		}
	}
	for (int i = 0; i < readyWork.scriptCount && !loaderQuit; i++) { // which grows as it goes
		if (js5_load_index(models->cache, 12) != 0 || js5_read_group(models->cache, 12, (u32)readyWork.scripts[i], NULL, &readyWork.files[i]) != 0) {
			readyWork.files[i] = (Js5Buffer){0, 0};
			continue;
		}
		readyCalls(&readyWork.files[i]);
	}
	for (int i = 0; i < readyWork.spriteCount && !loaderQuit; i++) readyWork.sprites[i].bad = sprite_load(models->cache, readyWork.sprites[i].id, &readyWork.sprites[i].sprite) != 0;
}

// Fonts are kept for good.
static void readyFonts(void) {
	for (int i = 0; i < readyWork.fontCount; i++) {
		int k = 0;
		while (k < fontSlotCount && fontSlots[k].id != readyWork.fonts[i]) k++;
		if (k < fontSlotCount || k == FONT_SLOTS) {
			free(readyWork.fontMade[i].runs);
			continue;
		}
		fontSlots[k].font = readyWork.fontMade[i];
		fontSlots[k].id = readyWork.fonts[i];
		fontSlotCount++;
	}
	readyWork.fontCount = 0;
}

static void readyDrop(void) {
	if (readyWork.gotIface) iface_free(&readyWork.iface);
	readyWork.gotIface = false;
	for (int i = 0; i < readyWork.scriptCount; i++) free(readyWork.files[i].data);
	for (int i = 0; i < readyWork.spriteCount; i++) if (!readyWork.sprites[i].bad) sprite_free(&readyWork.sprites[i].sprite);
	readyWork.scriptCount = readyWork.spriteCount = 0;
	readyFonts();
	readyDone = -1;
}

// The game's own reading looks here first.
static int readyTake(int archive, uint32_t group, Js5Buffer* out) {
	if (archive == 7 && cacheRank == 0) return locsTake(group, out);
	if (archive != 12 || cacheRank != 0 || readyDone < 0) return 0;
	for (int i = 0; i < readyWork.scriptCount; i++) {
		if (readyWork.scripts[i] != (int)group || !readyWork.files[i].data) continue;
		*out = readyWork.files[i];
		readyWork.files[i] = (Js5Buffer){0, 0};
		readyTaken++;
		return 1;
	}
	return 0;
}

static void readyUpdate(void) {
	if (readyJob.state == JOB_DONE) {
		__dmb();
		readyDone = readyWork.id;
		readyDoneAt = nowMs();
		readyJob.state = JOB_IDLE;
	}
	if (readyDone >= 0 && readyJob.state == JOB_IDLE && nowMs() - readyDoneAt > READY_KEEP_MS) readyDrop();
}

static void screenAdopt(int id, Sprite* sprite, bool bad);

// Whether a window can be opened now without waiting for the card. Asks for it if not, so it has to be asked every frame.
static bool readyFor(int id) {
	if (cs2_has_interface(id) || !loaderThread) return true;
	if (readyAsked != id) {
		readyAsked = id;
		readyAskedAt = nowMs();
	}
	if (readyDone == id) {
		if (readyWork.gotIface) {
			if (cs2_give_interface(&readyWork.iface)) readyWork.gotIface = false; // it is the scripts' now
			for (int i = 0; i < readyWork.spriteCount; i++) screenAdopt(readyWork.sprites[i].id, &readyWork.sprites[i].sprite, readyWork.sprites[i].bad);
			readyWork.spriteCount = 0;
			readyFonts();
		}
		readyAsked = -1;
		return true;
	}
	if (nowMs() - readyAskedAt > READY_WAIT_MS) {
		readyAsked = -1;
		return true;
	}
	if (readyJob.state == JOB_IDLE) {
		readyDrop();
		readyWork.id = id;
		loaderStart(&readyJob);
	}
	return false;
}
