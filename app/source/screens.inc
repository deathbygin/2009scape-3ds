// Screens this client has no page of its own for: smithing, books, maps, the bank PIN and the rest. Each is drawn at
// the original's size, and the panel shows as much of it as fits. Drag to move it, tap for the first option and hold
// for them all. The panel that some screens open over the bag works the same way, and a button swaps between the two.

#define SCREENS_MAIN_PARENT (548 << 16 | 11)
#define SCREENS_OVER_PARENT (548 << 16 | 4) // a few that wait for the player open where overlays do
#define SCREENS_SIDE_PARENT (548 << 16 | 80)
#define SCREENS_BAR_H 22
#define SCREENS_BUTTON_W 64
#define SCREENS_DRAW_MS 100       // a full redraw is slow, so there are never more than this allows
#define SCREENS_LIST_BAR -1
#define SCREENS_BAR_REACH 14      // how far from the thin bar of a list the stylus may be
#define SCREENS_MOVE_MS 20        // the same while a page is being scrolled
#define SCREENS_FIGURE_MS 100     // the same for people and creatures that move on it
#define SCREENS_SPRITES 256
#define SCREENS_SPRITE_MS 40      // the most time one redraw spends reading pictures
#define SCREENS_SCRIPT_MS 3000    // scripts for a screen can come this long before it opens
#define SCREENS_EDGE_STEP 6
#define BOOK_TURN_Y 92
#define BOOK_TURN_H 70
#define BOOK_SWIPE 40

enum { SCREENS_MAIN, SCREENS_SIDE };

typedef struct {
	int id;       // -1 for none
	long opened;  // which opening of it this is
	long applied, heads, looks, varps, stats, invs, social, offers, varcs;
	int panX, panY, stopped;
} ScreenView;

static int overlayCount;
static ScreenView screenViews[2] = {{.id = -1}, {.id = -1}};
static Screen screenNow = {.id = -1};
static int screenShown = SCREENS_MAIN;
static bool screenDirty, screenSideAway, screenWhole; // whole: shrunk so that all of it fits
static bool screenModelsLeft;
static bool screenMoving; // a page is being scrolled, which has to keep up with the stylus
static u32 screenDrawnAt;
static long screenFigures = 0; // for the self-test
static double screenFigureMsMax = 0, screenDrawMs = 0;
static bool screenFront(void);
static void screenCloseHook(void);
static void chatFiltersHook(int* values, int set);
static void chatReportHook(const char* name, int rule, int mute);
static long screenScriptRan[NET_MAX_SCRIPTS]; // the order of the script that was run from each place in the ring
static long screenScriptSeen;
static int screenIconId, screenIconAmount, screenIconsMade;
static bool screenIconWanted;
static ScreenEntry screenEntries[SCREEN_MAX_ENTRIES];
static int screenEntryCount;

static struct { int id; Sprite sprite; bool bad; } screenSprites[SCREENS_SPRITES];
static int screenSpriteCount;
static u32 screenSpriteStart;
static bool screenSpriteReading;

static struct {
	bool active, dragged;
	int startX, startY, lastX, lastY, farSamples;
	u32 startMs;
	int bar;                         // the layer whose scroll bar is held, SCREENS_LIST_BAR for the list's own, or 0
	int barScreen, barTop, barH;
	int held, heldChild, heldScreen; // what is to be told when it is let go, or 0
	int slider, sliderChild, sliderX, sliderY, sliderW, sliderH, sliderAtX, sliderAtY; // slider is 0 for none
} screenTouch;

static const Sprite* screenSprite(int id, int* later) {
	if (id < 0) return NULL;
	for (int i = 0; i < screenSpriteCount; i++)
		if (screenSprites[i].id == id) return screenSprites[i].bad ? NULL : &screenSprites[i].sprite;
	if (screenSpriteCount >= SCREENS_SPRITES) return NULL;
	if (!screenSpriteReading) {
		screenSpriteReading = true;
		screenSpriteStart = (u32)nowMs();
	} else if ((u32)nowMs() - screenSpriteStart >= SCREENS_SPRITE_MS) {
		*later = 1;
		return NULL;
	}
	int at = screenSpriteCount++;
	memset(&screenSprites[at], 0, sizeof(screenSprites[at]));
	screenSprites[at].id = id;
	screenSprites[at].bad = sprite_load(&world.cache, id, &screenSprites[at].sprite) != 0;
	return screenSprites[at].bad ? NULL : &screenSprites[at].sprite;
}

static void screenFreeSprites(void) {
	for (int i = 0; i < screenSpriteCount; i++) if (!screenSprites[i].bad) sprite_free(&screenSprites[i].sprite);
	screenSpriteCount = 0;
}

// One icon is made each frame. The limit keeps a screen with more than the cache holds from remaking them forever.
static const uint32_t* screenIcon(int item, int amount, int* later) {
	const CachedIcon* icon = findIcon(item, iconStack(item, amount));
	if (icon) return icon->pixels;
	if (screenIconsMade >= ICON_CACHE_SIZE) return NULL;
	if (!screenIconWanted) {
		screenIconWanted = true;
		screenIconId = item;
		screenIconAmount = amount;
	}
	*later = 1;
	return NULL;
}

static const GameFont* screenAmountFont(void) {
	return &smallFont;
}

static int screenLookOf(PlayerLook* out) {
	const NetLook* l = &net.looks[NET_SELF_ID];
	if (!l->valid) return 0;
	lookOf(l, NULL, out);
	return 1;
}

static const ScreenHost* screenHost(void) {
	static ScreenHost host;
	host = (ScreenHost){fontById, screenAmountFont, screenSprite, screenIcon, screenLookOf, &mainModels, world.palette, &net, -1};
	const NetLook* l = &net.looks[NET_SELF_ID];
	const BasDef* bas = l->valid ? anim_get_bas(l->basId) : NULL;
	if (bas && bas->idle >= 0 && seqHere(bas->idle)) host.selfSeq = bas->idle;
	return &host;
}

static int screenAnswerHook(int op, int value, const char* text, int* number, char* out, size_t size) {
	return screen_answer(&net, op, value, text, number, out, size);
}

static int screenWidthHook(const char* text, int width, int font) {
	return screen_text_width(fontById(font), text, width);
}

// The server sends the real look once it is accepted.
#define LOOK_NO_BEARD 1000 // what the server sends for it

static void screenLookHook(int op, int which, int value) {
	static const u8 PLACES[8] = {8, 11, 4, 6, 9, 7, 10, 0}; // where each body part goes
	NetLook* l = &net.looks[NET_SELF_ID];
	if (!l->valid) return;
	if (op == 410) l->female = (u8)value;
	if (op == 404 && which >= 0 && which < 5) l->colours[which] = (u8)value;
	if (op == 403) {
		int part = which == 14 || which == 15 ? 7 : which >= 7 && which < 14 ? which - 7 : which; // numbered apart for women
		if (part == 1 && value == -1) value = LOOK_NO_BEARD; // a woman, and it can grow back
		if (part < 0 || part > 7 || value < 0 || value >= 32768 - 256 || !l->slots[PLACES[part]]) return;
		l->slots[PLACES[part]] = (u16)(value + 256);
	}
	net.lookUpdates++;
}

static int screenSlotHook(int inv, int slot, int amount) {
	const NetInv* n = net_inventory(&net, inv);
	if (!n || slot < 0 || slot >= n->count) return amount ? 0 : -1;
	return amount ? n->amounts[slot] : n->items[slot];
}

// The screens with a page of their own, which this leaves alone.
static bool screenHasPage(int id) {
	if (makeHasPage(id) || duelHasPage(id) || pageScreenKnown(id)) return true;
	static const int PAGES[] = {JOURNAL_INTERFACE, 378, 499, 741, 762, 763, 620, 621, 334, 335, 336, BURDEN_INTERFACE, BURDEN_BAG_INTERFACE, POUCH_INTERFACE, SCROLL_INTERFACE, GE_SCREEN, GE_BAG_SCREEN};
	for (size_t i = 0; i < sizeof(PAGES) / sizeof(PAGES[0]); i++) if (PAGES[i] == id) return true;
	for (size_t i = 0; i < sizeof(DIALOG_SCREENS) / sizeof(DIALOG_SCREENS[0]); i++) if (DIALOG_SCREENS[i] == id) return true;
	return false;
}

static bool overlayPlace(int parent);
static void overlayForget(int id);
static void overlaysReset(void);

// Choosing a look starts by asking what mouse there is. That is left out, and it begins with the next part.
#define DESIGN_SCREEN 771
#define DESIGN_MOUSE_TAB 14
#define DESIGN_GENDER_TAB 16
static bool designFresh = false;

static void designSkipMouse(void) {
	for (int i = 0; i < screenNow.itemCount; i++) {
		const ScreenItem* at = &screenNow.items[i];
		if (at->c->id != (DESIGN_SCREEN << 16 | DESIGN_GENDER_TAB)) continue;
		ScreenEntry e;
		if (screen_entries(&screenNow, screenHost(), at->x + at->w / 2, at->y + at->h / 2, &e, 1) > 0) screen_press(&e, &net);
		break;
	}
	for (int i = DESIGN_MOUSE_TAB; i < DESIGN_GENDER_TAB; i++) { // the tab and its picture
		IfaceComponent* c = cs2_component(DESIGN_SCREEN << 16 | i);
		if (c) c->hidden = 1;
	}
	screen_layout(&screenNow, screenHost());
}

static bool screenActive(void) {
	return screenNow.id >= 0;
}

static void screenDrop(void) {
	screen_close(&screenNow);
	screenFreeSprites();
	screenTouch.active = false;
	if (menuOpen && menuCount > 0 && menuEntries[0].kind == ENTRY_SCREEN) closeMenu();
	screenEntryCount = 0;
	panelDirty = true;
}

// Called as the server closes something. The original forgets everything about it here, so that texts sent after this
// are for the next time it opens.
static void screenClosed(int parent, int id) {
	if (parent == CHAT_PARENT && id != DEFAULT_CHATBOX && id != ITEM_SEARCH_CHATBOX) {
		net_forget_interface(&net, id); // or an item from one message would show beside the next one to speak
		return;
	}
	if ((parent != SCREENS_MAIN_PARENT && parent != SCREENS_SIDE_PARENT && !overlayPlace(parent) && !tabStrange(parent - TAB_PARENT(0), id)) || screenHasPage(id)) return;
	overlayForget(id);
	net_forget_interface(&net, id);
	if (screenNow.id == id) screenDrop();
	for (int i = 0; i < 2; i++) if (screenViews[i].id == id) screenViews[i].id = -1;
	cs2_forget(id);
}

// Reading a book is an animation of the player's, which the book's own script ends as it is put away.
static void screenPoseHook(int seq, int delay) {
	startSeq(&net.self, seq, delay);
}

static void screenSayHook(const char* text) {
	net_say(&net, text);
}

static void resetScreens(void) {
	kickForget();
	overlaysReset();
	screenDrop();
	screenViews[0].id = screenViews[1].id = -1;
	screenShown = SCREENS_MAIN;
	screenSideAway = false;
	screenScriptSeen = 0;
	memset(screenScriptRan, 0, sizeof(screenScriptRan));
	net.onClosed = screenClosed;
	cs2_set_items(itemDef, screenSlotHook);
	cs2_set_answers(screenAnswerHook);
	cs2_set_look_change(screenLookHook);
	cs2_set_text_width(screenWidthHook);
	static const Cs2Chat chat = {chatFiltersHook, chatReportHook, screenCloseHook};
	cs2_set_chat(&chat);
	cs2_set_say(screenSayHook);
	cs2_set_settings(prefsScript);
	cs2_set_pose(screenPoseHook);
	net.onPhrase = quickWords;
	net.onVarc = cs2_set_varc;
}

static void screenRunScript(int at) {
	NetScript* s = &net.scripts[at];
	if (screenScriptRan[at] == s->order) return;
	screenScriptRan[at] = s->order;
	if (s->args[0] == PROMPT_NUMBER || s->args[0] == PROMPT_NAME || s->args[0] == 110 || s->args[0] == 101) return; // answered elsewhere
	char* texts[24];
	for (int i = 0; i < 24; i++) texts[i] = s->text + s->textAt[i];
	cs2_run_text(s->args, s->count, texts, -1);
}

static bool screenScriptIsFor(const NetScript* s, int id) {
	for (int i = 1; i < s->count; i++) if (s->args[i] != NET_SCRIPT_TEXT && (int)((u32)s->args[i] >> 16) == id) return true;
	return false;
}

// Runs what came since order from, oldest first, up to but not including order to.
static bool screenRunScripts(long from, long to, int id) {
	bool any = false;
	long first = net.scriptCount > NET_MAX_SCRIPTS ? net.scriptCount - NET_MAX_SCRIPTS : 0;
	for (long i = first; i < net.scriptCount; i++) {
		int at = (int)(i % NET_MAX_SCRIPTS);
		const NetScript* s = &net.scripts[at];
		if (s->order <= from || s->order >= to || screenScriptRan[at] == s->order) continue;
		if (id >= 0 && (net.nowMs - s->ms > SCREENS_SCRIPT_MS || !screenScriptIsFor(s, id))) continue;
		screenRunScript(at);
		any = true;
	}
	return any;
}

static void screenBegin(ScreenView* v, const NetSub* sub) {
	bool again = v->id == sub->id;
	int everything = -1;
	if (!again) {
		memset(v, 0, sizeof(*v));
		screen_apply(sub->id, &net, 0);
	}
	v->id = sub->id;
	v->opened = sub->opened;
	screenRunScripts(0, sub->opened, sub->id);
	v->stopped = cs2_run_load(sub->id);
	int varps = cs2_run_varp_changes(sub->id, &everything, 1);
	int invs = cs2_run_inv_changes(sub->id, &everything, 1);
	int stats = cs2_run_stat_changes(sub->id, &everything, 1);
	cs2_run_created_changes(sub->id, &everything, 1, &everything, 1, &everything, 1);
	if (!v->stopped) v->stopped = varps ? varps : invs ? invs : stats;
	v->applied = net.ifaceVersion;
	v->varps = net.varpVersion;
	v->stats = net.statVersion;
	v->invs = net.invVersion;
	v->social = net.socialVersion;
	v->offers = net.offerVersion;
	v->varcs = cs2_varc_version();
}

static bool screenKeepUp(ScreenView* v) {
	bool any = false;
	if (v->looks != net.lookUpdates) {
		v->looks = net.lookUpdates;
		any = true;
	}
	if (v->applied != net.ifaceVersion || v->heads != net.headVersion) {
		v->heads = net.headVersion;
		if (screen_apply(v->id, &net, v->applied)) any = true;
		v->applied = net.ifaceVersion;
	}
	bool invChanged = v->invs != net.invVersion;
	if (v->varps != net.varpVersion || v->stats != net.statVersion || invChanged) {
		int varps[NET_CHANGE_RING], stats[NET_CHANGE_RING], everything = -1;
		int varpCount = recentChanges(net.varpChanges, v->varps, net.varpVersion, varps);
		int statCount = recentChanges(net.statChanges, v->stats, net.statVersion, stats);
		v->varps = net.varpVersion;
		v->stats = net.statVersion;
		v->invs = net.invVersion;
		if (varpCount) cs2_run_varp_changes(v->id, varps, varpCount);
		if (statCount) cs2_run_stat_changes(v->id, stats, statCount);
		if (invChanged) cs2_run_inv_changes(v->id, &everything, 1);
		cs2_run_created_changes(v->id, varps, varpCount, &everything, invChanged, stats, statCount);
		any = true; // older screens show these without any script
	}
	if (v->social != net.socialVersion) {
		v->social = net.socialVersion;
		cs2_run_other(v->id, WATCH_FRIENDS);
		cs2_run_other(v->id, WATCH_CLAN);
		any = true;
	}
	if (v->varcs != cs2_varc_version()) {
		if (cs2_has_other(v->id, WATCH_VARCS)) {
			cs2_run_other(v->id, WATCH_VARCS);
			any = true;
		}
		v->varcs = cs2_varc_version();
	}
	if (v->offers != net.offerVersion) {
		v->offers = net.offerVersion;
		cs2_run_other(v->id, WATCH_OFFERS);
		any = true;
	}
	return any;
}

static int screenPanelWidth(void) {
	return gameOnBottom ? 400 : 320;
}

// How many canvas pixels a panel pixel covers, in 256ths.
static int screenScale(int width) {
	int w = screenNow.right - screenNow.left, h = screenNow.bottom - screenNow.top, high = SCREEN_H - SCREENS_BAR_H;
	if (!screenWhole || (w <= width && h <= high)) return 256;
	int across = w * 256 / width + 1, down = h * 256 / high + 1;
	return across > down ? across : down;
}

static bool screenTooBig(int width) {
	return screenNow.right - screenNow.left > width || screenNow.bottom - screenNow.top > SCREEN_H - SCREENS_BAR_H;
}

// The canvas place at the panel's top left, below the bar. Anything that fits sits in the middle.
static void screenOrigin(int width, int* x, int* y) {
	ScreenView* v = &screenViews[screenShown];
	int scale = screenScale(width), across = width * scale / 256, down = (SCREEN_H - SCREENS_BAR_H) * scale / 256;
	int w = screenNow.right - screenNow.left, h = screenNow.bottom - screenNow.top;
	if (v->panX > w - across) v->panX = w - across;
	if (v->panX < 0) v->panX = 0;
	if (v->panY > h - down) v->panY = h - down;
	if (v->panY < 0) v->panY = 0;
	*x = screenNow.left + (w <= across ? (w - across) / 2 : v->panX);
	*y = screenNow.top + (h <= down ? (h - down) / 2 : v->panY);
}

static const NetSub* screenSub(int parent) {
	for (int i = 0; i < net.subCount; i++)
		if (net.subs[i].parent == parent && !net.subs[i].walkable && !screenHasPage(net.subs[i].id)) return &net.subs[i];
	return NULL;
}

// A script asked for the window to be closed. It waits for the script to end, since that is part of the window.
static bool screenCloseWanted = false;

static void screenCloseHook(void) {
	screenCloseWanted = true;
}

// Figures move about ten times a second, and only their own part of the canvas is drawn again for it.
static void screenAnimate(void) {
	static u32 last = 0;
	u32 now = (u32)nowMs();
	if (now - last < SCREENS_FIGURE_MS || !screenFront()) return;
	int cycles = (int)((now - last) / CLIENT_CYCLE_MS), missing;
	last = now;
	screen_animate(&screenNow, screenHost(), cycles > 50 ? 1 : cycles);
	u64 tick = svcGetSystemTick();
	if (screen_redraw_moving(&screenNow, screenHost(), &missing)) {
		panelDirty = true;
		screenFigures++;
		double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
		if (ms > screenFigureMsMax) screenFigureMsMax = ms;
	}
	if (missing >= 0) requestFrames(missing);
}

static void updateScreens(void) {
	if (screenCloseWanted) {
		screenCloseWanted = false;
		if (screenViews[SCREENS_MAIN].id >= 0) net_close_modal(&net);
	}
	static const int PARENTS[2] = {SCREENS_MAIN_PARENT, SCREENS_SIDE_PARENT};
	bool any = false;
	long newest = net.scriptOrder + 1;
	for (int i = 0; i < 2; i++) {
		ScreenView* v = &screenViews[i];
		const NetSub* sub = screenSub(PARENTS[i]);
		if (!sub && i == SCREENS_MAIN) sub = screenSub(SCREENS_OVER_PARENT);
		if (!sub && i == SCREENS_SIDE) sub = tabStrangeSub(panelTab);
		if (!sub) {
			v->id = -1;
			continue;
		}
		if (v->id == sub->id && v->opened == sub->opened) continue;
		if (i == SCREENS_MAIN && v->id != sub->id) screenShown = SCREENS_MAIN;
		if (i == SCREENS_SIDE && v->id != sub->id) screenSideAway = false;
		screenBegin(v, sub);
		any = true;
	}
	bool open = screenViews[0].id >= 0 || screenViews[1].id >= 0;
	if ((open || overlayCount > 0) && screenRunScripts(screenScriptSeen, newest, -1)) any = true;
	screenScriptSeen = newest - 1;
	if (open) for (int i = 0; i < 2; i++) if (screenViews[i].id >= 0 && screenKeepUp(&screenViews[i])) any = true;

	int want = screenShown;
	if (screenViews[want].id < 0) want = !want;
	if (screenViews[want].id < 0 || (want == SCREENS_SIDE && screenSideAway && screenViews[SCREENS_MAIN].id < 0)) {
		if (screenActive()) screenDrop();
		return;
	}
	screenShown = want;
	if (screenNow.id != screenViews[want].id) {
		screenDrop();
		if (screen_open(&screenNow, screenViews[want].id) != 0) return;
		screenIconsMade = 0;
		screenWhole = true; // all of it first, and a button makes it larger
		any = designFresh = true;
	}
	if (any) {
		screen_layout(&screenNow, screenHost()); // now, so that nothing a script removed is kept
		if (designFresh && screenNow.id == DESIGN_SCREEN) designSkipMouse();
		designFresh = false;
		screenDirty = screenModelsLeft = true;
	}
	if (screenIconWanted) {
		screenIconWanted = false;
		screenIconsMade++;
		ensureIcon(screenIconId, screenIconAmount);
		screenDirty = true;
	} else if (screenModelsLeft) {
		screenModelsLeft = screen_prepare(&screenNow, screenHost()) != 0;
		if (screenModelsLeft) screenDirty = true;
	}
	if (screenNow.later) screenDirty = true;
	if (!screenDirty && !screenMoving) screenAnimate();
	if (!(screenDirty || screenMoving) || (u32)nowMs() - screenDrawnAt < (screenMoving ? SCREENS_MOVE_MS : SCREENS_DRAW_MS)) return;
	bool onlyMoved = !screenDirty;
	screenDirty = screenMoving = false;
	screenSpriteReading = false;
	screen_layout(&screenNow, screenHost());
	u64 began = svcGetSystemTick();
	if (!onlyMoved || !screen_draw_scrolled(&screenNow, screenHost())) screen_draw(&screenNow, screenHost());
	screenDrawMs = (svcGetSystemTick() - began) / (double)CPU_TICKS_PER_MSEC;
	screenDrawnAt = (u32)nowMs(); // from the end, so a slow one leaves time for everything else
	panelDirty = true;
}

static void drawScreenButton(u8* fb, int width, int x, int w, const char* label) {
	skinButton(fb, width, x, 1, w, SCREENS_BAR_H - 2, SKIN_PLAIN);
	skinLabel(fb, width, x, 1, w, SCREENS_BAR_H - 2, label, label, 255, 255, 255);
}

// The margins beside a page of a book, which turn it.
static int bookMargin(int width) {
	return (width - FIT_BOOK_W) / 2;
}

static void screenTurn(int way) {
	if (!screen_fit_turn(&screenNow, way, &net)) return;
	actionsSent++;
	screen_layout(&screenNow, screenHost());
	screenDirty = screenModelsLeft = true;
}

static bool bookOpen(void) {
	return screenFront() && screenNow.fit.kind == FIT_BOOK;
}

static bool paperMoves(void) {
	return screenFront() && (screenNow.fit.kind == FIT_PAPER || screenNow.fit.kind == FIT_LIST) && screenNow.fit.most > 0;
}

// Left and right turn the camera on a page that only goes up and down.
static bool pageTurns(void) {
	return bookOpen() || (paperMoves() && screenNow.fit.kind == FIT_PAPER);
}

static void paperMove(int down) {
	if (screen_fit_scroll(&screenNow, down)) screenMoving = true;
}

static void drawBookSides(u8* fb, int width) {
	const ScreenFit* fit = &screenNow.fit;
	int margin = bookMargin(width), later = 0;
	for (int side = 0; side < 2; side++) {
		int x = side ? width - margin + 3 : 3, w = margin - 6;
		if (!screen_fit_can(&screenNow, side ? 1 : -1)) continue;
		skinButton(fb, width, x, BOOK_TURN_Y, w, BOOK_TURN_H, SKIN_PLAIN);
		const Sprite* s = screenSprite(side ? 1063 : 1062, &later);
		if (s) skinIconDraw(fb, width, s, x + (w - 28) / 2, BOOK_TURN_Y + (BOOK_TURN_H - 28) / 2, 28, 28);
		else drawFontText(fb, width, &overheadFont, side ? ">" : "<", x + w / 2 - 4, BOOK_TURN_Y + BOOK_TURN_H / 2 - 7, 255, 255, 255);
	}
	if (fit->number[fit->page][0]) {
		char text[24];
		snprintf(text, sizeof(text), "%s", fit->number[fit->page]);
		drawCentred(fb, width, &smallFont, "Page", margin / 2, SCREEN_H - 30, 200, 190, 170);
		drawCentred(fb, width, &smallFont, strncmp(text, "Page", 4) == 0 ? text + 4 : text, margin / 2, SCREEN_H - 18, 255, 255, 255);
	}
}

static void drawScreenPage(u8* fb, int width) {
	int left, top, scale = screenScale(width);
	screenOrigin(width, &left, &top);
	const u16 nothing = (SCREEN_BACKGROUND >> 19 & 31) << 11 | (SCREEN_BACKGROUND >> 10 & 63) << 5 | (SCREEN_BACKGROUND >> 3 & 31);
	for (int x = 0; x < width; x++) {
		int from = left + x * scale / 256;
		if (from < screenNow.left || from >= screenNow.right || from < 0 || from >= CANVAS_W) continue;
		u8* out = fb + (x * SCREEN_H + SCREEN_H - 1 - SCREENS_BAR_H) * 3;
		for (int y = 0; y < SCREEN_H - SCREENS_BAR_H; y++, out -= 3) {
			int row = top + y * scale / 256;
			if (row < screenNow.top || row >= screenNow.bottom || row < 0 || row >= CANVAS_H) continue;
			const u16* p = screenNow.pixels + row * CANVAS_W + from;
			if (*p == nothing) continue; // the stone of the panel shows there
			int r = *p >> 11, g = *p >> 5 & 63, b = *p & 31;
			if (scale > 256 && from + 1 < CANVAS_W && row + 1 < CANVAS_H) {
				// Shrunk, so neighbours are mixed to keep thin letters readable.
				u16 q = p[1], s = p[CANVAS_W], t = p[CANVAS_W + 1];
				r = (r + (q >> 11) + (s >> 11) + (t >> 11)) >> 2;
				g = (g + (q >> 5 & 63) + (s >> 5 & 63) + (t >> 5 & 63)) >> 2;
				b = (b + (q & 31) + (s & 31) + (t & 31)) >> 2;
			}
			out[0] = (u8)(b << 3 | b >> 2);
			out[1] = (u8)(g << 2 | g >> 4);
			out[2] = (u8)(r << 3 | r >> 2);
		}
	}
	drawScreenButton(fb, width, width - SCREENS_BUTTON_W - 1, SCREENS_BUTTON_W, screenViews[SCREENS_MAIN].id < 0 ? "Hide" : "Close");
	if (screenViews[0].id >= 0 && screenViews[1].id >= 0) drawScreenButton(fb, width, 1, SCREENS_BUTTON_W, screenShown == SCREENS_MAIN ? "Items" : "Screen");
	if (screenTooBig(width)) drawScreenButton(fb, width, (width - SCREENS_BUTTON_W) / 2, SCREENS_BUTTON_W, screenWhole ? "Larger" : "Whole");
	if (screenNow.fit.kind == FIT_BOOK) {
		bool index = screenNow.fit.canTurn[2];
		drawFitted(fb, width, &overheadFont, screenNow.fit.title, 6, 4, width - SCREENS_BUTTON_W - 14 - (index ? SCREENS_BUTTON_W : 0), 255, 152, 31);
		if (index) drawScreenButton(fb, width, width - SCREENS_BUTTON_W * 2 - 3, SCREENS_BUTTON_W, "Index");
		drawBookSides(fb, width);
	} else if (screenNow.fit.kind == FIT_LIST || screenNow.fit.kind == FIT_DIALS) {
		int from = screenViews[0].id >= 0 && screenViews[1].id >= 0 ? SCREENS_BUTTON_W + 6 : 6;
		int room = width - SCREENS_BUTTON_W - 8 - from;
		bool isLong = font_width(&overheadFont, screenNow.fit.title) > room;
		drawFitted(fb, width, isLong ? &smallFont : &overheadFont, screenNow.fit.title, from, isLong ? 6 : 4, room, 255, 152, 31);
	} else if (paperMoves()) {
		drawFontText(fb, width, &smallFont, "Drag to read on", 6, 6, 200, 190, 170);
	} else if (screenNow.later || screenModelsLeft) drawText(fb, width, 72, 7, "...", 200, 190, 170);
}

// A message with nothing to answer, such as the tutorial's hints, is not one: see dialogIsHint.
static bool dialogInFront(void) {
	return dialogActive();
}

static bool screenFront(void) {
	return screenActive() && mapVisible() && !dialogInFront() && !pageActive() && !guideActive() && !journalActive();
}

static int screenEntriesAt(int x, int y, int width) {
	int left, top, scale = screenScale(width);
	screenOrigin(width, &left, &top);
	screenEntryCount = y < SCREENS_BAR_H ? 0 : screen_entries(&screenNow, screenHost(), left + x * scale / 256, top + (y - SCREENS_BAR_H) * scale / 256, screenEntries, SCREEN_MAX_ENTRIES);
	return screenEntryCount;
}

static void screenChoose(int at) {
	if (at < 0 || at >= screenEntryCount) return;
	ScreenEntry e = screenEntries[at];
	int changed = screen_press(&e, &net);
	actionsSent++;
	if (!changed) return;
	int everything = -1;
	if (e.kind == SCREEN_BUTTON) cs2_run_varp_changes(screenNow.id, &everything, 1);
	screen_layout(&screenNow, screenHost());
	screenDirty = screenModelsLeft = true;
}

static void closeScreen(void) {
	if (screenViews[SCREENS_MAIN].id < 0) {
		// The original keeps this over the bag, so pressing the bag's tab brings it back.
		screenSideAway = true;
		return;
	}
	net_close_modal(&net);
	actionsSent++;
}

// The Cancel button: closes whatever is in front on the panel, as its own Close button does. An item being moved in the
// bank is put back first.
static void closeWindow(void) {
	if (!mapVisible()) return;
	if (dialogInFront()) closeDialog();
	else if (pageIsBank() && bankMoving >= 0) bankMoving = -1;
	else if (pageActive()) closePage();
	else if (guideActive() || journalActive()) {
		net_close_modal(&net);
		actionsSent++;
	} else if (screenFront()) closeScreen();
	else return;
	listTouchCancel();
	panelDirty = true;
}

static void screenPoint(int x, int y, int width, int* sx, int* sy) {
	int left, top, scale = screenScale(width);
	screenOrigin(width, &left, &top);
	*sx = left + x * scale / 256;
	*sy = top + (y - SCREENS_BAR_H) * scale / 256;
}

// Moves the slider being held to a point, which may be past its ends.
static void screenSlide(int x, int y, int width) {
	int sx, sy;
	screenPoint(x, y, width, &sx, &sy);
	sx -= screenTouch.sliderX;
	sy -= screenTouch.sliderY;
	sx = sx < 0 ? 0 : sx >= screenTouch.sliderW ? screenTouch.sliderW - 1 : sx;
	sy = sy < 0 ? 0 : sy >= screenTouch.sliderH ? screenTouch.sliderH - 1 : sy;
	if (sx == screenTouch.sliderAtX && sy == screenTouch.sliderAtY) return;
	screenTouch.sliderAtX = sx;
	screenTouch.sliderAtY = sy;
	IfaceComponent* c = screenTouch.sliderChild >= 0 ? cs2_created(screenTouch.slider, screenTouch.sliderChild) : cs2_component(screenTouch.slider);
	if (!c) return;
	cs2_run_press(c, sx, sy);
	screen_layout(&screenNow, screenHost());
	screenDirty = screenModelsLeft = true;
}

// A few buttons change as they are held and again when let go.
static void screenHoldBegin(int sx, int sy) {
	const ScreenItem* at = screen_holdable(&screenNow, sx, sy);
	screenTouch.held = 0;
	if (!at) return;
	screenTouch.held = at->c->id;
	screenTouch.heldChild = at->c->child;
	screenTouch.heldScreen = screenNow.id;
	if (!cs2_run_touch(at->c, WATCH_HOLD, sx - at->x, sy - at->y)) return;
	screen_layout(&screenNow, screenHost());
	screenDirty = screenModelsLeft = true;
}

static void screenHoldEnd(void) {
	int id = screenTouch.held;
	screenTouch.held = 0;
	if (!id || screenNow.id != screenTouch.heldScreen || !screenFront()) return;
	IfaceComponent* c = screenTouch.heldChild >= 0 ? cs2_created(id, screenTouch.heldChild) : cs2_component(id);
	if (!c || !cs2_run_touch(c, WATCH_RELEASE, 0, 0)) return;
	screen_layout(&screenNow, screenHost());
	screenDirty = screenModelsLeft = true;
}

static bool screenSlideBegin(int x, int y, int width) {
	int sx, sy;
	screenPoint(x, y, width, &sx, &sy);
	screenHoldBegin(sx, sy);
	const ScreenItem* at = screen_pressable(&screenNow, sx, sy);
	screenTouch.slider = 0;
	if (!at) return false;
	screenTouch.slider = at->c->id;
	screenTouch.sliderChild = at->c->child;
	screenTouch.sliderX = at->x;
	screenTouch.sliderY = at->y;
	screenTouch.sliderW = at->w;
	screenTouch.sliderH = at->h;
	screenTouch.sliderAtX = screenTouch.sliderAtY = -1;
	screenSlide(x, y, width);
	return true;
}

// A press that needs no dragging or holding, which is also what the cursor on the top screen does.
static bool pressScreen(int x, int y, int width) {
	if (!screenFront()) return false;
	if (screenNow.fit.kind == FIT_BOOK) {
		int margin = bookMargin(width);
		if (y >= SCREENS_BAR_H && (x < margin || x >= width - margin)) {
			screenTurn(x < margin ? -1 : 1);
			return true;
		}
		if (y < SCREENS_BAR_H && screenNow.fit.canTurn[2] && x >= width - SCREENS_BUTTON_W * 2 - 3 && x < width - SCREENS_BUTTON_W - 1) {
			screenNow.fit.pending = 1;
			screen_press(&screenNow.fit.turn[2], &net);
			actionsSent++;
			return true;
		}
	}
	if (y >= SCREENS_BAR_H) {
		if (!screenTouch.active) screenSlideBegin(x, y, width); // the stylus has done so already
		if (screenEntriesAt(x, y, width) > 0) screenChoose(0);
		if (!screenTouch.active) screenHoldEnd();
	} else if (x >= width - SCREENS_BUTTON_W - 1) {
		closeScreen();
	} else if (x <= SCREENS_BUTTON_W && screenViews[0].id >= 0 && screenViews[1].id >= 0) {
		screenShown = !screenShown;
	} else if (abs(x - width / 2) <= SCREENS_BUTTON_W / 2 && screenTooBig(width)) {
		screenWhole = !screenWhole;
		panelDirty = true;
	}
	return true;
}

static bool openScreenMenu(int x, int y, int width) {
	if (!screenFront()) return false;
	if (screenEntriesAt(x, y, width) == 0) return true;
	menuCount = 0;
	menuSelected = 0;
	for (int i = 0; i < screenEntryCount; i++) {
		addEntry(ENTRY_SCREEN, i, 0, 0, 0, screenEntries[i].label, "");
		size_t length = strlen(menuEntries[menuCount - 1].label), at = (size_t)screenEntries[i].nameAt;
		menuEntries[menuCount - 1].nameAt = (u8)(at < length ? at : length);
		menuEntries[menuCount - 1].nameRgb = screenEntries[i].nameRgb;
	}
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
	menuOpen = true;
	panelDirty = true;
	return true;
}

static bool runScreen(const void* entry) {
	const MenuEntry* e = entry;
	if (e->kind != ENTRY_SCREEN) return false;
	if (screenActive()) screenChoose(e->object);
	return true;
}

static void screenPan(int dx, int dy) {
	ScreenView* v = &screenViews[screenShown];
	int scale = screenScale(screenPanelWidth()), x, y;
	v->panX += dx * scale / 256;
	v->panY += dy * scale / 256;
	screenOrigin(screenPanelWidth(), &x, &y);
	panelDirty = true;
}

// Moves the list under a point first, and then the screen itself with what is left.
static void screenDrag(int atX, int atY, int dx, int dy, int width) {
	if (screenNow.fit.kind) {
		paperMove(dy);
		return;
	}
	int left, top, scale = screenScale(width);
	screenOrigin(width, &left, &top);
	IfaceComponent* c = dy ? screen_scroller(&screenNow, left + atX * scale / 256, top + (atY - SCREENS_BAR_H) * scale / 256) : NULL;
	if (c) {
		int limit = c->scrollMaxV - cs2_height(c), want = c->scrollY + dy * scale / 256;
		if (limit < 0) limit = 0;
		int now = want < 0 ? 0 : want > limit ? limit : want;
		if (now != c->scrollY) {
			c->scrollY = now;
			screenDirty = true;
			dy = 0;
		}
	}
	screenPan(dx, dy);
}

// The bar beside a layer as it is on the canvas, with 16 pixels of arrow at both ends.
static ScrollBar screenLayerBar(const IfaceComponent* c, int top, int h) {
	ScrollBar b = {top + 16, h - 32, 0, c->scrollMaxV - h};
	b.thumb = (int)((long long)b.track * h / c->scrollMaxV);
	if (b.thumb < 8) b.thumb = 8;
	return b;
}

static ScrollBar screenListBar(int room, int thumb) {
	return (ScrollBar){0, room, thumb, screenNow.fit.most};
}

static void screenLayerTo(IfaceComponent* c, int scroll) {
	if (scroll == c->scrollY) return;
	c->scrollY = scroll;
	screenDirty = true;
}

static bool screenBarBegin(int x, int y, int width) {
	int sx, sy, left, room, thumb;
	screenPoint(x, y, width, &sx, &sy);
	screenTouch.bar = 0;
	if (screen_fit_bar(&screenNow, &left, &room, &thumb)) {
		// The bar is thin, so what is just beside it counts too where there is nothing to press.
		if (sy < 0 || sy >= room || sx < left - SCREENS_BAR_REACH || sx >= left + SCREENS_BAR_REACH) return false;
		if ((sx < left - 3 || sx >= left + 9) && (screenEntriesAt(x, y, width) > 0 || screen_pressable(&screenNow, sx, sy))) return false;
		const ScrollBar b = screenListBar(room, thumb);
		screenTouch.bar = SCREENS_LIST_BAR;
		paperMove(barBegin(&b, sy, screenNow.fit.scroll) - screenNow.fit.scroll);
		return true;
	}
	const ScreenItem* at = screenNow.fit.kind ? NULL : screen_scroll_bar(&screenNow, sx, sy);
	if (!at) return false;
	const ScrollBar b = screenLayerBar(at->c, at->y, at->h);
	if (b.track <= b.thumb || sy < b.top || sy >= b.top + b.track) return false;
	screenTouch.bar = at->c->id;
	screenTouch.barTop = at->y;
	screenTouch.barH = at->h;
	screenLayerTo(at->c, barBegin(&b, sy, at->c->scrollY));
	return true;
}

static void screenBarFollow(int x, int y, int width) {
	int sx, sy, left, room, thumb;
	screenPoint(x, y, width, &sx, &sy);
	if (screenTouch.bar == SCREENS_LIST_BAR) {
		if (!screen_fit_bar(&screenNow, &left, &room, &thumb)) return;
		const ScrollBar b = screenListBar(room, thumb);
		paperMove(barFollow(&b, sy, screenNow.fit.scroll) - screenNow.fit.scroll);
		return;
	}
	IfaceComponent* c = cs2_component(screenTouch.bar);
	if (!c || screenNow.fit.kind || c->scrollMaxV <= screenTouch.barH) return;
	const ScrollBar b = screenLayerBar(c, screenTouch.barTop, screenTouch.barH);
	screenLayerTo(c, barFollow(&b, sy, c->scrollY));
}

static bool screenTouchBegin(int x, int y) {
	if (!screenFront()) return false;
	if (y < SCREENS_BAR_H) {
		pressScreen(x, y, 320);
		return true;
	}
	screenTouch.active = true;
	screenTouch.dragged = false;
	screenTouch.startX = screenTouch.lastX = x;
	screenTouch.startY = screenTouch.lastY = y;
	screenTouch.farSamples = 0;
	screenTouch.startMs = (u32)nowMs();
	screenTouch.barScreen = screenNow.id;
	if (screenBarBegin(x, y, 320)) screenTouch.slider = screenTouch.held = 0;
	else screenSlideBegin(x, y, 320);
	return true;
}

static bool screenTouching(void) {
	return screenTouch.active;
}

static void handleScreenTouch(u32 held, touchPosition touch) {
	if (!screenFront()) {
		screenTouch.active = false;
		return;
	}
	if (screenTouch.bar) {
		if (!(held & KEY_TOUCH) || screenNow.id != screenTouch.barScreen) screenTouch.active = false;
		else if (touch.px || touch.py) screenBarFollow(touch.px, touch.py, 320);
		return;
	}
	if (!(held & KEY_TOUCH)) {
		int across = screenTouch.lastX - screenTouch.startX;
		if (!screenTouch.dragged) pressScreen(screenTouch.startX, screenTouch.startY, 320);
		else if (bookOpen() && abs(across) >= BOOK_SWIPE) screenTurn(across < 0 ? 1 : -1); // as a page is turned
		screenTouch.active = false;
		screenHoldEnd();
		return;
	}
	if (touch.px == 0 && touch.py == 0) return; // an empty sample is noise, as with the bag
	if (screenTouch.slider) {
		screenSlide(touch.px, touch.py, 320);
		return;
	}
	bool far = abs(touch.px - screenTouch.startX) >= SCROLL_DRAG_PIXELS || abs(touch.py - screenTouch.startY) >= SCROLL_DRAG_PIXELS;
	screenTouch.farSamples = far ? screenTouch.farSamples + 1 : 0;
	if (screenTouch.farSamples >= 2) screenTouch.dragged = true;
	if (screenTouch.dragged) {
		screenDrag(screenTouch.startX, screenTouch.startY, screenTouch.lastX - touch.px, screenTouch.lastY - touch.py, 320);
		screenTouch.lastX = touch.px;
		screenTouch.lastY = touch.py;
	} else if ((u32)nowMs() - screenTouch.startMs >= LONG_PRESS_MS) {
		screenTouch.active = false;
		openScreenMenu(screenTouch.startX, screenTouch.startY, 320);
	}
}

// With the panel on the top screen, pushing the cursor against an edge moves the screen under it.
static void screenCursorEdge(float mx, float my) {
	if (!screenFront()) return;
	int dx = cursorX <= 0 && mx < 0 ? -SCREENS_EDGE_STEP : cursorX >= 399 && mx > 0 ? SCREENS_EDGE_STEP : 0;
	int dy = cursorY <= 0 && my > 0 ? -SCREENS_EDGE_STEP : cursorY >= 239 && my < 0 ? SCREENS_EDGE_STEP : 0;
	if (dx || dy) screenDrag((int)cursorX, dy < 0 ? SCREENS_BAR_H + 40 : 200, dx, dy, 400);
}

static void showSidePanel(void) {
	screenSideAway = false;
}
