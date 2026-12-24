// The Combat, Prayer, Emotes and Music tabs. As with quests, the client's scripts decide what each one contains,
// and pressing anything sends one request. Nothing here repeats by itself.

#define PRAYER_INTERFACE 271
#define EMOTE_INTERFACE 464
#define MUSIC_INTERFACE 187
#define MUSIC_LIST_COMPONENT 1
#define MUSIC_NOW_COMPONENT 14
#define MUSIC_ROWS 800
#define MUSIC_LOOP_COMPONENT 11
#define MUSIC_UNLOCKED_COMPONENT 16
#define MUSIC_LOOP_VARP 19
#define MUSIC_LOOP_W 56
#define MUSIC_LIST_TOP (QUEST_LIST_TOP + 14)
#define MUSIC_MADE_LIMIT 1024
#define GRID_CELLS 80
#define MAGIC_CELL 34
#define SPELL_SCRIPT 6
#define GRID_TOP (CONTENT_TOP + 15)
#define PRAYER_COLUMNS 9
#define PRAYER_CELL 34
#define EMOTE_CELL 50
#define SPRITE_CACHE 192
#define COMBAT_BUTTONS 24
#define STAFF_INTERFACE 90
#define CHOICE_COLUMNS 4
#define CHOICE_H 27
#define COMBAT_BUTTON_H 28
#define VARP_STYLE_SPECIAL_ENERGY 300
#define VARP_SPECIAL_ON 301
#define VARP_RETALIATE_OFF 172

static GameFont smallFont;
static void drawFontText(u8* fb, int width, const GameFont* f, const char* text, int x, int top, u8 r, u8 g, u8 b);

typedef struct {
	int component, sprite, mask;
	bool lit, pressable;
	char name[28];
} GridCell;

typedef struct {
	char text[32];
	int child, colour;
} MusicRow;

typedef struct {
	int component;
	bool retaliate, special;
	char label[24];
	char gives[32]; // the experience a style gives
} CombatButton;

static TabScript prayerScript = {PRAYER_INTERFACE}, emoteScript = {EMOTE_INTERFACE}, musicScript = {MUSIC_INTERFACE}, magicScript = {-1};

static GridCell gridCells[GRID_CELLS];
static int gridCount, gridColumns, gridCellSize, gridScroll, gridTotal;
static int gridOwner = -1; // the tab the grid holds, since Prayer and Emotes share it
static char gridNote[32];

static MusicRow musicRows[MUSIC_ROWS];
static int musicRowCount, musicScroll;
static char musicNow[40];
static long musicVersion = -1;

static Iface combatIface;
static bool combatLoaded;
static CombatButton combatButtons[COMBAT_BUTTONS];
static int combatButtonCount;
static bool combatChoosing; // the tab shows the spells to cast by itself
static struct {
	int sprite;
	char name[20];
} staffSpells[64]; // the staff screen names every spell next to its picture, which the lists to choose from do not
static int staffSpellCount;
static long combatVarps = -1, combatVersion = -1;

static struct {
	int id;
	Sprite sprite;
} spriteCache[SPRITE_CACHE];
static int spriteCacheCount;

#define VIEW_TAB_SCRIPT 115
static long tabScriptSeen = 0; // the scripts dealt with here

// The server can turn to another tab, and point at one by making it flash.
static void followTabs(void) {
	static bool flashOff = false;
	long first = net.scriptCount > NET_MAX_SCRIPTS ? net.scriptCount - NET_MAX_SCRIPTS : 0;
	for (long i = first; i < net.scriptCount; i++) {
		const NetScript* s = &net.scripts[i % NET_MAX_SCRIPTS];
		if (s->order <= tabScriptSeen) continue;
		tabScriptSeen = s->order;
		if (s->count < 2 || s->args[0] != VIEW_TAB_SCRIPT || s->args[1] < 0 || s->args[1] >= TAB_COUNT) continue;
		panelTab = s->args[1];
		panelDirty = true;
	}
	int wanted = cs2_get_varbit(TAB_FLASH_VARBIT) - 1;
	if (wanted + 1 != tabFlashValue) {
		tabFlashValue = wanted + 1;
		tabFlashAnswered = false;
	}
	static u32 comeSeen = 0;
	u32 come = 0;
	for (int i = 0; i < TAB_COUNT; i++) if (!tabToCome(i)) come |= 1u << i;
	if (come != comeSeen) panelDirty = true;
	comeSeen = come;
	if (tabToCome(panelTab)) panelTab = TAB_MAP;
	bool off = wanted >= 0 && wanted < TAB_COUNT && tabFlashOff(wanted);
	if (off != flashOff) panelDirty = true;
	flashOff = off;
}

static void pressTab(int tab) {
	if (tabFlashing(tab)) {
		tabFlashValue = tab + 1;
		tabFlashAnswered = true;
	}
	panelTab = tab;
	net_button(&net, 548, tabComponent(tab)); // the tutorial waits to hear of it
	actionsSent++;
	if (tab == TAB_BAG || tabStrangeSub(tab)) showSidePanel();
}

static void resetTabs(void) {
	tabScriptSeen = 0;
	tabFlashValue = 0;
	tabFlashAnswered = false;
	prayerScript.loaded = emoteScript.loaded = musicScript.loaded = magicScript.loaded = false;
	magicScript.iface = -1;
	castComponent = -1;
	gridCount = musicRowCount = 0;
	gridOwner = -1;
	gridScroll = musicScroll = 0;
	gridNote[0] = 0;
	musicVersion = combatVersion = combatVarps = -1;
}

// Sprites change as levels do, so they are read when a tab is rebuilt and never while drawing.
static const Sprite* cachedSprite(int id) {
	if (id < 0) return NULL;
	for (int i = 0; i < spriteCacheCount; i++) if (spriteCache[i].id == id) return &spriteCache[i].sprite;
	if (spriteCacheCount >= SPRITE_CACHE) return NULL;
	if (sprite_load(&world.cache, id, &spriteCache[spriteCacheCount].sprite) != 0) return NULL;
	spriteCache[spriteCacheCount].id = id;
	return &spriteCache[spriteCacheCount++].sprite;
}

static const char* firstOp(const IfaceComponent* c) {
	if (c->opCount < 1 || !c->ops[0]) return NULL;
	const char* op = c->ops[0];
	while (*op == ' ') op++;
	return *op ? c->ops[0] : NULL;
}

static void addGridCell(const IfaceComponent* c, int index, bool lit, const char* name) {
	if (gridCount >= GRID_CELLS) return;
	GridCell cell;
	cell.component = index;
	cell.sprite = c->spriteId;
	cell.lit = lit;
	cell.mask = (int)(c->events >> 11 & 0x7F);
	cell.pressable = (c->events >> 1 & 1) != 0 || cell.mask != 0;
	plainText(name, cell.name, sizeof(cell.name));
	cachedSprite(c->spriteId);
	int at = gridCount++;
	// Reading order, which is not the order they are stored in.
	while (at > 0) {
		const IfaceComponent* before = cs2_component((c->id & (int)0xFFFF0000) | gridCells[at - 1].component);
		if (before->y < c->y || (before->y == c->y && before->x <= c->x)) break;
		gridCells[at] = gridCells[at - 1];
		at--;
	}
	gridCells[at] = cell;
}

static void rebuildPrayer(void) {
	gridCount = 0;
	gridColumns = PRAYER_COLUMNS;
	gridCellSize = PRAYER_CELL;
	Iface* f = cs2_interface(PRAYER_INTERFACE);
	if (!f) return;
	for (int i = 1; i < f->count; i++) {
		const IfaceComponent* c = &f->components[i];
		const char* op = firstOp(c);
		if (c->type != COMP_SPRITE || !op || !strstr(op, "ctivate")) continue; // it reads Deactivate while on
		// The glow behind each prayer comes just before it, and its scripts show it while the prayer is on.
		addGridCell(c, i, !f->components[i - 1].hidden, c->option ? c->option : "");
	}
	gridTotal = (gridCount + gridColumns - 1) / gridColumns * gridCellSize;
	const IfaceComponent* points = cs2_component(PRAYER_INTERFACE << 16 | 1);
	if (points && points->text) snprintf(gridNote, sizeof(gridNote), "Prayer: %s", points->text);
}

static void rebuildEmotes(int width) {
	gridCount = 0;
	gridCellSize = EMOTE_CELL;
	gridColumns = (width - SCROLL_W - 4) / EMOTE_CELL;
	Iface* f = cs2_interface(EMOTE_INTERFACE);
	if (!f) return;
	for (int i = 0; i < f->count; i++) {
		const IfaceComponent* c = &f->components[i];
		const char* op = firstOp(c);
		if (c->type != COMP_SPRITE || c->hidden || !op) continue;
		addGridCell(c, i, false, op);
	}
	gridTotal = (gridCount + gridColumns - 1) / gridColumns * gridCellSize;
}

static void rebuildMagic(int width) {
	gridCount = 0;
	gridCellSize = MAGIC_CELL;
	gridColumns = (width - SCROLL_W - 4) / MAGIC_CELL;
	Iface* f = cs2_interface(magicScript.iface);
	if (!f) return;
	for (int i = 0; i < f->count; i++) {
		const IfaceComponent* c = &f->components[i];
		if (c->type != COMP_SPRITE || c->hidden || !c->onLoad || c->onLoad[0] != SPELL_SCRIPT || !c->option) continue;
		addGridCell(c, i, castComponent == i, c->option);
	}
	gridTotal = (gridCount + gridColumns - 1) / gridColumns * gridCellSize;
}

static void rebuildMusic(void) {
	static IfaceComponent* made[MUSIC_MADE_LIMIT];
	static int children[MUSIC_MADE_LIMIT];
	musicRowCount = 0;
	int count = cs2_created_list(MUSIC_INTERFACE << 16 | MUSIC_LIST_COMPONENT, made, children, MUSIC_MADE_LIMIT);
	static int ys[MUSIC_ROWS];
	for (int i = 0; i < count && musicRowCount < MUSIC_ROWS; i++) {
		const IfaceComponent* c = made[i];
		if (c->hidden || !c->text || !c->text[0]) continue;
		MusicRow row;
		plainText(c->text, row.text, sizeof(row.text));
		row.child = children[i];
		row.colour = c->colour;
		int at = musicRowCount++;
		while (at > 0 && ys[at - 1] > c->y) {
			musicRows[at] = musicRows[at - 1];
			ys[at] = ys[at - 1];
			at--;
		}
		musicRows[at] = row;
		ys[at] = c->y;
	}
}

// Choosing a spell sends nothing. The press on its target is the action, as in the original.
static void selectSpell(const GridCell* cell) {
	castInterface = magicScript.iface;
	castComponent = cell->component;
	castMask = cell->mask;
	snprintf(castName, sizeof(castName), "%s", cell->name);
	for (int i = 0; i < gridCount; i++) gridCells[i].lit = gridCells[i].component == castComponent;
	snprintf(gridNote, sizeof(gridNote), "Cast on what?");
	// A spell that only works on items is no use without the bag, so it opens, as the original does.
	if ((castMask & 0x10) && !(castMask & 0x0A)) panelTab = TAB_BAG;
	panelDirty = true;
}

static void cancelCast(void) {
	castComponent = -1;
	if (gridOwner == TAB_MAGIC) {
		for (int i = 0; i < gridCount; i++) gridCells[i].lit = false;
		gridNote[0] = 0;
	}
	panelDirty = true;
}

// Sends a cast if this entry is one. Any other choice drops the spell, as walking away does.
static bool runCast(const void* entry) {
	const MenuEntry* e = entry;
	if (castComponent < 0) return false;
	int spell = castInterface << 16 | castComponent;
	int worldX = (net.zoneX - 6) * 8 + e->tileX, worldY = (net.zoneY - 6) * 8 + e->tileY;
	if (e->kind == ENTRY_CAST_NPC) approachNpc(e->object);
	else if (e->kind == ENTRY_CAST_PLAYER) approachPlayer(e->object);
	else if (e->kind == ENTRY_CAST_GROUND) approach(e->tileX, e->tileY);
	else if (e->kind == ENTRY_CAST_LOC) approachObject(e->object);
	if (e->kind == ENTRY_CAST_NPC) net_spell_on_npc(&net, spell, e->object);
	else if (e->kind == ENTRY_CAST_PLAYER) net_spell_on_player(&net, spell, e->object);
	else if (e->kind == ENTRY_CAST_GROUND) net_spell_on_ground(&net, spell, e->object, worldX, worldY);
	else if (e->kind == ENTRY_CAST_ITEM) {
		int item = bagItemAt(e->object);
		if (item >= 0) net_spell_on_item(&net, spell, BAG_INTERFACE, e->object, item);
	} else if (e->kind == ENTRY_CAST_LOC) {
		const PickObject* p = &pickList[e->object];
		net_spell_on_loc(&net, spell, p->id, (net.zoneX - 6) * 8 + p->tileX, (net.zoneY - 6) * 8 + p->tileY);
	} else {
		cancelCast();
		return false;
	}
	actionsSent++;
	cancelCast();
	return true;
}

static void updateMusicTitle(void) {
	const char* now = net_component_text(&net, MUSIC_INTERFACE << 16 | MUSIC_NOW_COMPONENT);
	musicNow[0] = 0;
	if (now) plainText(now, musicNow, sizeof(musicNow));
}

static bool combatLit(const IfaceComponent* c) {
	if (!c->testKind || c->testVarp < 0 || c->testVarp >= NET_MAX_VARPS) return false;
	int value = net.varps[c->testVarp];
	if (c->testKind == 2) return value < c->testValue;
	if (c->testKind == 3) return value > c->testValue;
	if (c->testKind == 4) return value != c->testValue;
	return value == c->testValue;
}

static bool combatHidden(const IfaceComponent* c) {
	while (c) {
		int said = net_component_hidden(&net, c->id);
		if (said == 1 || (said != 0 && c->hidden)) return true;
		int index = c->parent & 0xFFFF;
		c = c->parent != -1 && index < combatIface.count ? &combatIface.components[index] : NULL;
	}
	return false;
}

static const char* staffSpellName(int sprite) {
	if (sprite == 331) return "Smoke blitz"; // the screen has no name for this one,
	if (sprite == 339) return "Shadow blitz"; // and the wrong one for this
	for (int i = 0; i < staffSpellCount; i++) if (staffSpells[i].sprite == sprite) return staffSpells[i].name;
	return "";
}

static void readStaffSpells(void) {
	static Iface f;
	if (staffSpellCount || iface_load(&world.cache, STAFF_INTERFACE, &f) != 0) return;
	for (int i = 0; i < f.count; i++) {
		const IfaceComponent* t = &f.components[i];
		if (t->type != 8 || !t->text || t->parent == -1 || !strstr(t->text, "Magic XP")) continue;
		for (int k = 0; k < f.count && staffSpellCount < 64; k++) {
			const IfaceComponent* c = &f.components[k];
			if (c->type != COMP_SPRITE || c->parent != t->parent || c->spriteId < 0 || staffSpellName(c->spriteId)[0]) continue;
			char name[64];
			snprintf(name, sizeof(name), "%s", t->text);
			char* end = strstr(name, "<br>(");
			if (end) *end = 0;
			for (char* at; (at = strstr(name, "<br>"));) {
				*at = ' ';
				memmove(at + 1, at + 4, strlen(at + 4) + 1);
			}
			bool shroud = strncmp(name, "Shroud ", 7) == 0; // the spellbook has another name for these
			staffSpells[staffSpellCount].sprite = c->spriteId;
			snprintf(staffSpells[staffSpellCount++].name, sizeof(staffSpells[0].name), "%s%s", shroud ? "Miasmic " : "", shroud ? name + 7 : name);
			break;
		}
	}
	iface_free(&f);
}

// The spell a staff casts by itself, whose picture the server shows on the button for it.
static const IfaceComponent* staffSpellShown(void) {
	for (int i = 13; i < combatIface.count; i++) {
		const IfaceComponent* c = &combatIface.components[i];
		if (c->type == COMP_SPRITE && c->spriteId >= 0 && staffSpellName(c->spriteId)[0] && !combatHidden(c)) return c;
	}
	return NULL;
}

// On PC the pointer over a style shows what it is and what it trains: "(Accurate)<br>(Slash)<br>(Attack XP)". Those texts
// lie over the buttons, and there is no pointer here, so the last part goes on the button itself.
static void combatMiddle(const IfaceComponent* c, int* x, int* y) {
	*x = c->x + c->width / 2;
	*y = c->y + c->height / 2;
	while (c->parent != -1 && (c->parent & 0xFFFF) < combatIface.count) {
		c = &combatIface.components[c->parent & 0xFFFF];
		*x += c->x;
		*y += c->y;
	}
}

static void combatGives(const IfaceComponent* button, char* out, size_t size) {
	static const struct { const char *says, *is; } SKILLS[] = {{"Attack XP", "Attack"}, {"Strength XP", "Strength"}, {"Shared XP", "Att + Str + Def"}, {"Ranged XP", "Ranged"}, {"Magic XP", "Magic"}, {"Defence XP", "Defence"}};
	int x, y;
	out[0] = 0;
	combatMiddle(button, &x, &y);
	for (int i = 0; i < combatIface.count; i++) {
		const IfaceComponent* c = &combatIface.components[i];
		if (c->type != COMP_TOOLTIP || c->parent != -1 || !c->text || x < c->x || y < c->y || x >= c->x + c->width || y >= c->y + c->height) continue;
		for (size_t k = 0; k < sizeof(SKILLS) / sizeof(SKILLS[0]); k++) {
			if (!strstr(c->text, SKILLS[k].says)) continue;
			size_t n = strlen(out);
			snprintf(out + n, size - n, "%s%s", n ? " + " : "", SKILLS[k].is);
		}
		if (!out[0]) continue;
		size_t n = strlen(out);
		snprintf(out + n, size - n, " XP");
		return;
	}
}

static void rebuildCombat(void) {
	combatButtonCount = 0;
	int wanted = net_open_interface(&net, TAB_PARENT(TAB_COMBAT));
	if (combatLoaded && combatIface.id != wanted) {
		iface_free(&combatIface);
		combatLoaded = false;
	}
	if (!combatLoaded && wanted != -1 && iface_load(&world.cache, wanted, &combatIface) == 0) combatLoaded = true;
	if (!combatLoaded) return;
	combatChoosing = wanted == 319 || wanted == 797 || wanted == 310 || wanted == 406;
	if (combatChoosing || wanted == STAFF_INTERFACE) readStaffSpells();
	for (int i = 0; i < combatIface.count && combatButtonCount < COMBAT_BUTTONS; i++) {
		const IfaceComponent* c = &combatIface.components[i];
		if (combatChoosing && firstOp(c)) { // this screen is of the newer kind, whose buttons have menu options
			CombatButton* b = &combatButtons[combatButtonCount++];
			b->component = i;
			b->retaliate = b->special = false;
			plainText(c->type == COMP_SPRITE ? staffSpellName(c->spriteId) : firstOp(c), b->label, sizeof(b->label));
			continue;
		}
		if (c->type == 255 || !c->option || !c->option[0] || combatHidden(c)) continue;
		if (c->buttonType != BUTTON_OK && c->buttonType != BUTTON_TOGGLE && c->buttonType != BUTTON_SELECT) continue;
		CombatButton* b = &combatButtons[combatButtonCount++];
		b->component = i;
		plainText(c->option, b->label, sizeof(b->label));
		b->retaliate = strstr(b->label, "Retaliate") != NULL;
		b->special = strstr(b->label, "Special") != NULL;
		combatGives(c, b->gives, sizeof(b->gives));
		if (b->retaliate || b->special) b->gives[0] = 0;
	}
}

// Each button's place: the styles two to a row, then whole rows for the rest.
static void combatPlace(int index, int width, int* x, int* y, int* w) {
	if (combatChoosing) {
		*w = (width - 16) / CHOICE_COLUMNS - 2;
		*x = 8 + index % CHOICE_COLUMNS * (*w + 2);
		*y = CONTENT_TOP + 29 + index / CHOICE_COLUMNS * CHOICE_H;
		if (combatIface.components[combatButtons[index].component].type != COMP_SPRITE) { // Cancel, beside the heading
			*w = 70;
			*x = width - 78;
			*y = CONTENT_TOP + 1;
		}
		return;
	}
	int styles = 0, place = 0;
	for (int i = 0; i < combatButtonCount; i++) {
		bool style = !combatButtons[i].retaliate && !combatButtons[i].special;
		if (i < index && style) styles++;
		if (style) place++;
	}
	int left = 8, full = width - 16, half = (full - 6) / 2, rows = (place + 1) / 2;
	if (!combatButtons[index].retaliate && !combatButtons[index].special) {
		*x = left + (styles & 1) * (half + 6);
		*y = CONTENT_TOP + 28 + (styles / 2) * (COMBAT_BUTTON_H + 3);
		*w = half;
		return;
	}
	int extra = 0;
	for (int i = 0; i < index; i++) if (combatButtons[i].retaliate || combatButtons[i].special) extra++;
	*x = left;
	*y = CONTENT_TOP + 28 + (rows + extra) * (COMBAT_BUTTON_H + 3);
	*w = full;
}

static int combatButtonAt(int px, int py, int width) {
	if (panelTab != TAB_COMBAT || !mapVisible() || dialogActive() || journalActive()) return -1;
	for (int i = 0; i < combatButtonCount; i++) {
		int x, y, w;
		combatPlace(i, width, &x, &y, &w);
		if (px >= x && py >= y && px < x + w && py < y + (combatChoosing ? CHOICE_H - 2 : COMBAT_BUTTON_H)) return i;
	}
	return -1;
}

static void pressCombat(int index) {
	const IfaceComponent* c = &combatIface.components[combatButtons[index].component];
	if (combatChoosing) net_button(&net, combatIface.id, combatButtons[index].component);
	else net_if_button(&net, combatIface.id, combatButtons[index].component);
	actionsSent++;
	// The original shows the change straight away, and the server's answer settles it.
	if (c->testKind && c->testVarp >= 0 && c->testVarp < NET_MAX_VARPS) {
		if (c->buttonType == BUTTON_SELECT) net.varps[c->testVarp] = c->testValue;
		else if (c->buttonType == BUTTON_TOGGLE) net.varps[c->testVarp] = 1 - net.varps[c->testVarp];
	}
	panelDirty = true;
}

static void drawCombat(u8* fb, int width) {
	if (!combatLoaded) {
		drawText(fb, width, width / 2 - 68, 116, "Not available yet", 200, 190, 170);
		return;
	}
	if (combatChoosing) {
		drawHeading(fb, width, 10, CONTENT_TOP + 9, "Cast which spell?");
		for (int i = 0; i < combatButtonCount; i++) {
			const IfaceComponent* c = &combatIface.components[combatButtons[i].component];
			int x, y, w;
			combatPlace(i, width, &x, &y, &w);
			skinButton(fb, width, x, y, w, CHOICE_H - 2, SKIN_PLAIN);
			if (c->type != COMP_SPRITE) {
				drawText(fb, width, x + (w - textWidth(combatButtons[i].label)) / 2, y + 9, combatButtons[i].label, 255, 255, 255);
				continue;
			}
			const Sprite* s = cachedSprite(c->spriteId);
			if (s) drawSprite(fb, width, s, x + 1, y + 1);
			char word[24];
			snprintf(word, sizeof(word), "%s", combatButtons[i].label);
			char* second = strchr(word, ' ');
			if (second) *second++ = 0;
			drawFontText(fb, width, &smallFont, word, x + 26, y + 1, 255, 255, 255);
			if (second) drawFontText(fb, width, &smallFont, second, x + 26, y + 12, 255, 255, 255);
		}
		return;
	}
	const IfaceComponent* casts = combatIface.id == STAFF_INTERFACE ? staffSpellShown() : NULL;
	char line[64];
	const char* weapon = net_component_text(&net, combatIface.id << 16);
	snprintf(line, sizeof(line), "%s", weapon ? weapon : "");
	drawHeadingMiddle(fb, width, CONTENT_TOP + 3, line);
	snprintf(line, sizeof(line), "Combat Lvl: %d", net.looks[NET_SELF_ID].combat);
	drawHeadingMiddle(fb, width, CONTENT_TOP + 15, line);
	for (int i = 0; i < combatButtonCount; i++) {
		const CombatButton* b = &combatButtons[i];
		const IfaceComponent* c = &combatIface.components[b->component];
		int x, y, w;
		combatPlace(i, width, &x, &y, &w);
		bool lit = b->retaliate ? net.varps[VARP_RETALIATE_OFF] == 0 : b->special ? net.varps[VARP_SPECIAL_ON] == 1 : combatLit(c);
		skinButton(fb, width, x, y, w, COMBAT_BUTTON_H, lit ? SKIN_LIT : SKIN_PLAIN);
		char label[40];
		if (b->special) {
			int energy = net.varps[VARP_STYLE_SPECIAL_ENERGY] / 10;
			fillRect(fb, width, x + 4, y + COMBAT_BUTTON_H - 8, (w - 8) * energy / 100, 4, 230, 200, 40);
			snprintf(label, sizeof(label), "Special Attack: %d%%", energy);
		} else if (b->retaliate) {
			snprintf(label, sizeof(label), "Auto Retaliate (%s)", lit ? "On" : "Off");
		} else if (combatIface.id == STAFF_INTERFACE && (b->component == 4 || b->component == 5)) {
			// 4 gives defence experience as well. The picture is of what it casts, once that is chosen.
			const Sprite* s = lit && casts ? cachedSprite(casts->spriteId) : NULL;
			if (s) drawSprite(fb, width, s, x + 4, y + 4);
			drawFontText(fb, width, &smallFont, b->component == 4 ? "Cast: Magic + Def XP" : "Cast: Magic XP", x + 30, y + 3, 255, 255, 255);
			drawFontText(fb, width, &smallFont, lit && casts ? staffSpellName(casts->spriteId) : "Choose a spell", x + 30, y + 14, 255, 220, 120);
			continue;
		} else {
			snprintf(label, sizeof(label), "%s", b->label);
		}
		bool gives = fontsLoaded && !b->special && !b->retaliate && b->gives[0];
		drawText(fb, width, x + (w - textWidth(label)) / 2, y + (b->special ? 6 : gives ? 4 : 10), label, 255, 255, 255);
		if (gives) drawFontText(fb, width, &smallFont, b->gives, x + (w - font_width(&smallFont, b->gives)) / 2, y + 14, 255, 220, 120);
	}
}

// Returns true if the grid held another tab, leaving it empty for this one.
static bool takeGrid(void) {
	if (gridOwner == panelTab) return false;
	gridOwner = panelTab;
	gridScroll = 0;
	gridNote[0] = 0;
	return true;
}

// The server may refuse, such as just after a fight, and says why in a message.
static void pressLogout(void) {
	net_if_button(&net, 182, 6);
	logoutPressed = true;
	actionsSent++;
}

static void updateSummon(void);

// Runs once per frame while the tab is showing.
static void updateTabs(void) {
	updateSummon();
	if (!mapVisible()) return;
	followTabs();
	int width = gameOnBottom ? 400 : 320;
	if (panelTab == TAB_COMBAT) {
		if (combatVersion != net.ifaceVersion) {
			combatVersion = net.ifaceVersion;
			rebuildCombat();
			panelDirty = true;
		}
		if (combatVarps != net.varpVersion) {
			combatVarps = net.varpVersion;
			panelDirty = true;
		}
	} else if (panelTab == TAB_OPTIONS) {
		if (combatVarps != net.varpVersion) {
			combatVarps = net.varpVersion;
			panelDirty = true;
		}
	} else if (panelTab == TAB_PRAYER) {
		if (refreshTabScript(&prayerScript) || takeGrid()) {
			rebuildPrayer();
			panelDirty = true;
		}
	} else if (panelTab == TAB_EMOTES) {
		if (refreshTabScript(&emoteScript) || takeGrid() || gridColumns != (width - SCROLL_W - 4) / EMOTE_CELL) {
			rebuildEmotes(width);
			panelDirty = true;
		}
	} else if (panelTab == TAB_MAGIC) {
		int book = net_open_interface(&net, TAB_PARENT(TAB_MAGIC));
		bool changedBook = book != magicScript.iface;
		if (changedBook) {
			magicScript.iface = book;
			magicScript.loaded = false;
			if (castComponent >= 0) cancelCast();
		}
		if (book != -1 && (refreshTabScript(&magicScript) || takeGrid() || changedBook || gridColumns != (width - SCROLL_W - 4) / MAGIC_CELL)) {
			rebuildMagic(width);
			panelDirty = true;
		}
	} else if (panelTab == TAB_MUSIC) {
		if (refreshTabScript(&musicScript)) {
			rebuildMusic();
			panelDirty = true;
		}
		if (combatVarps != net.varpVersion) {
			combatVarps = net.varpVersion;
			panelDirty = true;
		}
		if (musicVersion != net.ifaceVersion) {
			musicVersion = net.ifaceVersion;
			updateMusicTitle();
			panelDirty = true;
		}
	}
}

static void gridPlace(int index, int width, int* x, int* y) {
	int across = gridColumns * gridCellSize;
	int room = panelTab == TAB_PRAYER ? width : width - SCROLL_W;
	*x = (room - across) / 2 + (index % gridColumns) * gridCellSize;
	*y = GRID_TOP + (index / gridColumns) * gridCellSize - gridScroll;
}

static void drawGrid(u8* fb, int width) {
	const char* title = gridNote[0] ? gridNote : TAB_PLACES[panelTab].name;
	drawHeadingMiddle(fb, width, CONTENT_TOP + 3, title);
	const Sprite* glow = panelTab == TAB_EMOTES ? NULL : cachedSprite(155);
	for (int i = 0; i < gridCount; i++) {
		int x, y;
		gridPlace(i, width, &x, &y);
		if (y < GRID_TOP || y + gridCellSize > CONTENT_BOTTOM) continue;
		const GridCell* cell = &gridCells[i];
		if (cell->lit && glow) drawSprite(fb, width, glow, x, y);
		const Sprite* s = cachedSprite(cell->sprite);
		if (s) drawSprite(fb, width, s, x + (gridCellSize - s->width) / 2, y + (gridCellSize - s->height) / 2);
	}
	if (panelTab != TAB_PRAYER) drawScrollBar(fb, width, GRID_TOP, CONTENT_BOTTOM, gridScroll, gridTotal);
}

static void drawMusic(u8* fb, int width) {
	if (musicRowCount == 0) {
		drawText(fb, width, width / 2 - 40, 116, "Loading...", 200, 190, 170);
		return;
	}
	drawText(fb, width, 8, CONTENT_TOP + 4, musicNow, 233, 153, 0);
	const IfaceComponent* unlocked = cs2_component(MUSIC_INTERFACE << 16 | MUSIC_UNLOCKED_COMPONENT);
	if (unlocked && unlocked->text) {
		char line[40];
		plainText(unlocked->text, line, sizeof(line));
		drawText(fb, width, 8, CONTENT_TOP + 17, line, 200, 190, 170);
	}
	bool loop = net.varps[MUSIC_LOOP_VARP] == 1;
	int left = width - MUSIC_LOOP_W - 4;
	skinButton(fb, width, left, CONTENT_TOP + 2, MUSIC_LOOP_W, 25, SKIN_PLAIN);
	fillRect(fb, width, left + 2, CONTENT_TOP + 4, MUSIC_LOOP_W - 4, 21, loop ? 120 : 84, loop ? 60 : 68, loop ? 40 : 46);
	skinLabel(fb, width, left, CONTENT_TOP + 2, MUSIC_LOOP_W, 25, "Loop", "Loop", 255, 255, 255);
	for (int i = 0; i < musicRowCount; i++) {
		int y = MUSIC_LIST_TOP + i * QUEST_ROW_H - musicScroll + 3;
		if (y < MUSIC_LIST_TOP || y + 11 > CONTENT_BOTTOM) continue;
		const MusicRow* row = &musicRows[i];
		drawText(fb, width, 8, y, row->text, (u8)(row->colour >> 16), (u8)(row->colour >> 8), (u8)row->colour);
	}
	drawScrollBar(fb, width, MUSIC_LIST_TOP, CONTENT_BOTTOM, musicScroll, musicRowCount * QUEST_ROW_H);
}

static int gridCellAt(int px, int py, int width) {
	for (int i = 0; i < gridCount; i++) {
		int x, y;
		gridPlace(i, width, &x, &y);
		if (y < GRID_TOP || y + gridCellSize > CONTENT_BOTTOM) continue;
		if (px >= x && py >= y && px < x + gridCellSize && py < y + gridCellSize) return i;
	}
	return -1;
}

// The list on these tabs, for the scrolling shared with quests.
static int* tabList(int* top, int* bottom, int* total) {
	if (panelTab == TAB_PRAYER || panelTab == TAB_EMOTES || panelTab == TAB_MAGIC) {
		if (gridCount == 0) return NULL;
		*top = GRID_TOP;
		*bottom = CONTENT_BOTTOM;
		*total = gridTotal;
		return &gridScroll;
	}
	if (panelTab == TAB_CHAT && chatRowCount > 0) {
		*top = CHAT_TOP;
		*bottom = SOCIAL_BOTTOM;
		*total = chatRowCount * CHAT_ROW_H;
		return &chatScroll;
	}
	if (socialTabShown() && socialCount > 0) {
		*top = QUEST_LIST_TOP;
		*bottom = SOCIAL_BOTTOM;
		*total = socialCount * QUEST_ROW_H;
		return &socialScroll;
	}
	if (panelTab == TAB_MUSIC && musicRowCount > 0) {
		*top = MUSIC_LIST_TOP;
		*bottom = CONTENT_BOTTOM;
		*total = musicRowCount * QUEST_ROW_H;
		return &musicScroll;
	}
	return NULL;
}

static bool pressMusicLoop(int x, int y, int width) {
	if (panelTab != TAB_MUSIC || !mapVisible() || dialogActive() || journalActive() || pageActive() || guideActive() || screenActive()) return false;
	if (y < CONTENT_TOP || y >= MUSIC_LIST_TOP || x < width - MUSIC_LOOP_W - 4) return false;
	net_button(&net, MUSIC_INTERFACE, MUSIC_LOOP_COMPONENT);
	actionsSent++;
	return true;
}

static int musicRowAt(int x, int y, int width) {
	if (panelTab != TAB_MUSIC || !mapVisible() || dialogActive() || journalActive() || pageActive() || guideActive() || screenActive() || tabEmpty(TAB_MUSIC)) return -1;
	int row = (y - MUSIC_LIST_TOP + musicScroll) / QUEST_ROW_H;
	return y >= MUSIC_LIST_TOP && y < CONTENT_BOTTOM && x < width - SCROLL_W && row >= 0 && row < musicRowCount ? row : -1;
}

static bool openMusicMenu(int x, int y, int width) {
	int row = musicRowAt(x, y, width);
	if (row < 0) return false;
	menuCount = 0;
	menuSelected = 0;
	addEntry(ENTRY_MUSIC, musicRows[row].child, 0, 0, 0, "Play", musicRows[row].text);
	addEntry(ENTRY_MUSIC, musicRows[row].child, 1, 0, 0, "Unlock hint", musicRows[row].text);
	addEntry(ENTRY_CANCEL, -1, 0, 0, 0, "Cancel", "");
	menuOpen = true;
	panelDirty = true;
	return true;
}

// The hint comes from the tab's own script, and the server hears nothing of it.
static void runMusic(int child, int option) {
	if (option == 0) {
		net_button_slot(&net, MUSIC_INTERFACE, MUSIC_LIST_COMPONENT, child);
		actionsSent++;
		return;
	}
	IfaceComponent* c = cs2_created(MUSIC_INTERFACE << 16 | MUSIC_LIST_COMPONENT, child);
	if (c) cs2_run_op(c, 2);
}

// One press on a list row or icon. Returns true if it belonged to one of these tabs.
static bool pressTabRow(int x, int y, int width) {
	if (socialTabShown()) {
		pressSocialRow(y);
		return true;
	}
	if (panelTab == TAB_CHAT) {
		pressChatRow(y);
		return true;
	}
	if (panelTab == TAB_MAGIC) {
		int cell = gridCellAt(x, y, width);
		if (cell < 0 || !gridCells[cell].pressable) return true;
		if (gridCells[cell].mask == 0) {
			if (castComponent >= 0) cancelCast();
			net_button(&net, magicScript.iface, gridCells[cell].component);
			actionsSent++;
		} else if (castComponent == gridCells[cell].component) {
			cancelCast();
		} else {
			selectSpell(&gridCells[cell]);
		}
		return true;
	}
	if (panelTab == TAB_PRAYER || panelTab == TAB_EMOTES) {
		int cell = gridCellAt(x, y, width);
		if (cell >= 0 && gridCells[cell].pressable) {
			net_button(&net, panelTab == TAB_PRAYER ? PRAYER_INTERFACE : EMOTE_INTERFACE, gridCells[cell].component);
			actionsSent++;
			if (panelTab == TAB_EMOTES) snprintf(gridNote, sizeof(gridNote), "%s", gridCells[cell].name);
			IfaceComponent* c = panelTab == TAB_PRAYER ? cs2_component(PRAYER_INTERFACE << 16 | gridCells[cell].component) : NULL;
			if (c) { // it says why one cannot be used, or lights it before the server answers
				cs2_run_op(c, 1);
				rebuildPrayer();
			}
			panelDirty = true;
		}
		return true;
	}
	if (panelTab == TAB_MUSIC) {
		int row = musicRowAt(x, y, width);
		if (row >= 0) runMusic(musicRows[row].child, 0);
		return true;
	}
	return false;
}
