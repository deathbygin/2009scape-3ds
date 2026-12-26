#include "cs2.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ARCHIVE_SCRIPTS 12
#define ARCHIVE_ENUMS 17
#define ARCHIVE_VARBITS 22
#define STACK_SIZE 1000
#define MAX_FRAMES 50
#define MAX_CYCLES 2000000
#define MAX_TEMP_STRINGS 4096
#define MAX_LOADED 48
#define SCRIPT_BUCKETS 256
#define ENUM_BUCKETS 64
#define MAX_VARCS 2000
#define MAX_VARCS_TEXT 400
#define MAX_ARRAYS 5
#define ARRAY_SIZE 5000

typedef struct {
	int count;
	int32_t* keys;
	int32_t* offsets;
} SwitchTable;

typedef struct Script {
	int id, intLocals, stringLocals, intArgs, stringArgs, instructions, switchCount;
	uint16_t* ops;
	int32_t* operands;
	char** strings;
	SwitchTable* switches;
	struct Script* next;
} Script;

typedef struct EnumDef {
	int id, keyType, valueType, defaultInt, count;
	char* defaultString;
	int32_t* keys;
	int32_t* ints;
	char** strings;
	struct EnumDef* next;
} EnumDef;

typedef struct {
	const Script* script;
	int pc;
	int32_t* intLocals;
	const char** stringLocals;
} Frame;

typedef struct {
	const uint8_t* data;
	size_t size, pos;
} Buf;

static Js5Cache* cache = NULL;
static int32_t* varps = NULL;
static void varbits_read(void);
static int32_t varcs[MAX_VARCS];
static long varcVersion = 0;
static Cs2Chat gameChat;
static int32_t arrays[MAX_ARRAYS][ARRAY_SIZE];
static int arrayLengths[MAX_ARRAYS];
static Script* scripts[SCRIPT_BUCKETS];
static EnumDef* enums[ENUM_BUCKETS];
static Iface loaded[MAX_LOADED];
static uint8_t loadedUsed[MAX_LOADED];
static char* tempStrings[MAX_TEMP_STRINGS];
static int tempCount = 0;
static long instructionCount = 0;
static const int* statLevels = NULL;
static const int* statExperience = NULL;
static int (*statBase)(int skill) = NULL;
static int (*gameInvTotal)(int inv, int item) = NULL;
static int (*gameObjMembers)(int item) = NULL;
static const int* gameMembers = NULL;
static int (*gameSetting)(int which, int value) = NULL;
static void (*gamePose)(int seq, int delay) = NULL;
static const ObjDef* (*gameObj)(int id) = NULL;
static void (*lookChange)(int op, int which, int value) = NULL;
static int (*gameAnswer)(int op, int value, const char* text, int* number, char* out, size_t size) = NULL;
static char varcTexts[MAX_VARCS_TEXT][104];
static int (*gameInvSlot)(int inv, int slot, int amount) = NULL;
static int (*textLines)(const char* text, int width, int font) = NULL;
static int (*textWidth)(const char* text, int width, int font) = NULL;

// Components made by scripts belong to a parent. They only need to exist so the script can run.
typedef struct Created {
	IfaceComponent component;
	int parent, child;
	struct Created* next;
} Created;
static Created* created = NULL;
static Created* removed = NULL; // the script that removed one can still be using it, so these go when it ends

static int g1(Buf* b) { return b->pos < b->size ? b->data[b->pos++] : (b->pos++, 0); }
static int g2(Buf* b) { int a = g1(b); return a << 8 | g1(b); }
static int g4(Buf* b) { int a = g2(b); return (int)((uint32_t)a << 16 | (uint32_t)g2(b)); }

static char* gstr(Buf* b) {
	size_t start = b->pos;
	while (b->pos < b->size && b->data[b->pos] != 0) b->pos++;
	size_t length = b->pos - start;
	b->pos++;
	char* out = malloc(length + 1);
	if (out) {
		memcpy(out, b->data + start, length);
		out[length] = 0;
	}
	return out;
}

void cs2_init(Js5Cache* c, int32_t* v) {
	cache = c;
	varps = v;
	varbits_read();
}

void cs2_set_stats(const int* levels, const int* experience, int (*base)(int skill)) {
	statLevels = levels;
	statExperience = experience;
	statBase = base;
}

void cs2_set_game(int (*invTotal)(int inv, int item), int (*objMembers)(int item), const int* members) {
	gameInvTotal = invTotal;
	gameObjMembers = objMembers;
	gameMembers = members;
}

void cs2_set_items(const ObjDef* (*item)(int id), int (*slot)(int inv, int slot, int amount)) {
	gameObj = item;
	gameInvSlot = slot;
}

void cs2_set_text_measure(int (*lines)(const char* text, int width, int font)) {
	textLines = lines;
}

void cs2_set_answers(int (*answer)(int op, int value, const char* text, int* number, char* out, size_t size)) {
	gameAnswer = answer;
}

static int (*gameSound)(int kind, int value, int loops, int delay) = NULL;

void cs2_set_sound(int (*sound)(int kind, int value, int loops, int delay)) {
	gameSound = sound;
}

static void (*gameSay)(const char* text) = NULL;

void cs2_set_say(void (*say)(const char* text)) {
	gameSay = say;
}

void cs2_set_look_change(void (*change)(int op, int which, int value)) {
	lookChange = change;
}

void cs2_set_text_width(int (*widest)(const char* text, int width, int font)) {
	textWidth = widest;
}

long cs2_instructions(void) {
	return instructionCount;
}

Iface* cs2_interface(int id) {
	int free = -1;
	for (int i = 0; i < MAX_LOADED; i++) {
		if (loadedUsed[i] && loaded[i].id == id) return &loaded[i];
		if (!loadedUsed[i] && free < 0) free = i;
	}
	if (free < 0 || iface_load(cache, id, &loaded[free]) != 0) return NULL;
	loadedUsed[free] = 1;
	return &loaded[free];
}

int cs2_has_interface(int id) {
	for (int i = 0; i < MAX_LOADED; i++) if (loadedUsed[i] && loaded[i].id == id) return 1;
	return 0;
}

int cs2_give_interface(const Iface* f) {
	if (cs2_has_interface(f->id)) return 0;
	for (int i = 0; i < MAX_LOADED; i++) {
		if (loadedUsed[i]) continue;
		loaded[i] = *f;
		loadedUsed[i] = 1;
		return 1;
	}
	return 0;
}

IfaceComponent* cs2_component(int id) {
	Iface* f = cs2_interface((int)((uint32_t)id >> 16));
	int number = id & 0xFFFF;
	if (!f || number >= f->count || f->components[number].type == 255) return NULL;
	return &f->components[number];
}

static void remove_created(Created** at) {
	Created* gone = *at;
	*at = gone->next;
	gone->next = removed;
	removed = gone;
}

static void free_removed(void) {
	while (removed) {
		Created* gone = removed;
		removed = gone->next;
		iface_free_component(&gone->component);
		free(gone);
	}
}

void cs2_forget(int interfaceId) {
	for (Created** at = &created; *at;) {
		if ((int)((uint32_t)(*at)->parent >> 16) == interfaceId) remove_created(at);
		else at = &(*at)->next;
	}
	free_removed();
	for (int i = 0; i < MAX_LOADED; i++) {
		if (!loadedUsed[i] || loaded[i].id != interfaceId) continue;
		iface_free(&loaded[i]);
		loadedUsed[i] = 0;
	}
}

static IfaceComponent* created_component(int parent, int child) {
	for (Created* c = created; c; c = c->next) if (c->parent == parent && c->child == child) return &c->component;
	return NULL;
}

IfaceComponent* cs2_created(int parent, int child) {
	return created_component(parent, child);
}

int cs2_created_count(int parent) {
	int count = 0;
	for (Created* c = created; c; c = c->next) if (c->parent == parent) count++;
	return count;
}

int cs2_created_list(int parent, IfaceComponent** out, int* children, int max) {
	int count = cs2_created_count(parent);
	if (count > max) count = max;
	int at = count;
	// The list is newest first, and walking it once matters: a music list has hundreds.
	for (Created* c = created; c && at > 0; c = c->next) {
		if (c->parent != parent) continue;
		at--;
		out[at] = &c->component;
		children[at] = c->child;
	}
	return count;
}

// ---- scripts and enums from the cache ----

static const Script* get_script(int id) {
	int bucket = id & (SCRIPT_BUCKETS - 1);
	for (Script* s = scripts[bucket]; s; s = s->next) if (s->id == id) return s;
	Js5Buffer group = {0, 0}, file = {0, 0};
	if (js5_load_index(cache, ARCHIVE_SCRIPTS) != 0 || js5_read_group(cache, ARCHIVE_SCRIPTS, (uint32_t)id, NULL, &group) != 0) return NULL;
	int rc = js5_group_file(&cache->index[ARCHIVE_SCRIPTS], (uint32_t)id, &group, 0, &file);
	free(group.data);
	if (rc != 0) return NULL;
	Buf b = {file.data, file.size, file.size - 2};
	int trailerLength = g2(&b);
	size_t trailer = file.size - (size_t)trailerLength - 12 - 2;
	b.pos = trailer;
	Script* s = calloc(1, sizeof(Script));
	if (!s) {
		free(file.data);
		return NULL;
	}
	s->id = id;
	s->instructions = g4(&b);
	s->intLocals = g2(&b);
	s->stringLocals = g2(&b);
	s->intArgs = g2(&b);
	s->stringArgs = g2(&b);
	s->switchCount = g1(&b);
	if (s->switchCount > 0) {
		s->switches = calloc((size_t)s->switchCount, sizeof(SwitchTable));
		for (int i = 0; i < s->switchCount; i++) {
			SwitchTable* t = &s->switches[i];
			t->count = g2(&b);
			t->keys = malloc(sizeof(int32_t) * (size_t)(t->count + 1));
			t->offsets = malloc(sizeof(int32_t) * (size_t)(t->count + 1));
			for (int k = 0; k < t->count; k++) {
				t->keys[k] = g4(&b);
				t->offsets[k] = g4(&b);
			}
		}
	}
	b.pos = 0;
	while (b.pos < file.size && file.data[b.pos] != 0) b.pos++;
	b.pos++;
	size_t n = (size_t)s->instructions + 1;
	s->ops = calloc(n, 2);
	s->operands = calloc(n, 4);
	s->strings = calloc(n, sizeof(char*));
	for (int i = 0; i < s->instructions && b.pos < trailer; i++) {
		int op = g2(&b);
		if (op == 3) s->strings[i] = gstr(&b);
		else if (op >= 100 || op == 21 || op == 38 || op == 39) s->operands[i] = g1(&b);
		else s->operands[i] = g4(&b);
		s->ops[i] = (uint16_t)op;
	}
	free(file.data);
	s->next = scripts[bucket];
	scripts[bucket] = s;
	return s;
}

static const char* (*gameObjName)(int item);

void cs2_set_item_names(const char* (*name)(int item)) {
	gameObjName = name;
}

static const EnumDef* get_enum(int id) {
	int bucket = id & (ENUM_BUCKETS - 1);
	for (EnumDef* e = enums[bucket]; e; e = e->next) if (e->id == id) return e;
	Js5Buffer group = {0, 0}, file = {0, 0};
	uint32_t g = (uint32_t)id >> 8;
	if (js5_load_index(cache, ARCHIVE_ENUMS) != 0 || js5_read_group(cache, ARCHIVE_ENUMS, g, NULL, &group) != 0) return NULL;
	int rc = js5_group_file(&cache->index[ARCHIVE_ENUMS], g, &group, (uint32_t)(id & 255), &file);
	free(group.data);
	if (rc != 0) return NULL;
	EnumDef* e = calloc(1, sizeof(EnumDef));
	if (!e) {
		free(file.data);
		return NULL;
	}
	e->id = id;
	Buf b = {file.data, file.size, 0};
	while (b.pos < b.size) {
		int op = g1(&b);
		if (op == 0) break;
		if (op == 1) e->keyType = g1(&b);
		else if (op == 2) e->valueType = g1(&b);
		else if (op == 3) e->defaultString = gstr(&b);
		else if (op == 4) e->defaultInt = g4(&b);
		else if (op == 5 || op == 6) {
			e->count = g2(&b);
			e->keys = malloc(sizeof(int32_t) * (size_t)(e->count + 1));
			if (op == 5) e->strings = calloc((size_t)e->count + 1, sizeof(char*));
			else e->ints = malloc(sizeof(int32_t) * (size_t)(e->count + 1));
			for (int i = 0; i < e->count; i++) {
				e->keys[i] = g4(&b);
				if (op == 5) e->strings[i] = gstr(&b);
				else e->ints[i] = g4(&b);
			}
		}
	}
	free(file.data);
	e->next = enums[bucket];
	enums[bucket] = e;
	return e;
}

int cs2_enum_text(int id, int at, int* key, const char** text) {
	const EnumDef* e = get_enum(id);
	if (!e || !e->strings || at < 0 || at >= e->count || !e->strings[at]) return 0;
	*key = e->keys[at];
	*text = e->strings[at];
	return 1;
}

static int enum_int(const EnumDef* e, int key) {
	if (e->ints) for (int i = 0; i < e->count; i++) if (e->keys[i] == key) return e->ints[i];
	return e->defaultInt;
}

int cs2_enum_int(int id, int key) {
	const EnumDef* e = get_enum(id);
	return e ? enum_int(e, key) : -1;
}

static const char* enum_string(const EnumDef* e, int key) {
	if (e->strings) for (int i = 0; i < e->count; i++) if (e->keys[i] == key) return e->strings[i];
	return e->defaultString ? e->defaultString : "";
}

// ---- variables ----

// All of them are read at the start, and never change, so that a map can be built with them on another thread.
typedef struct {
	uint16_t base; // 65535 for one that does not exist
	uint8_t start, end;
} VarbitEntry;
static VarbitEntry* varbits = NULL;
static int varbitCount = 0;

static void varbits_read(void) {
	if (varbits || js5_load_index(cache, ARCHIVE_VARBITS) != 0) return;
	const Js5Index* index = &cache->index[ARCHIVE_VARBITS];
	int count = (int)index->capacity * 1024;
	varbits = malloc(sizeof(VarbitEntry) * (size_t)(count + 1));
	if (!varbits) return;
	memset(varbits, 0xFF, sizeof(VarbitEntry) * (size_t)(count + 1));
	varbitCount = count;
	for (int g = 0; g < (int)index->capacity; g++) {
		Js5Buffer group = {0, 0};
		if (js5_read_group(cache, ARCHIVE_VARBITS, (uint32_t)g, NULL, &group) != 0) continue;
		// Taking the files out one at a time would go through the whole list of sizes for each.
		const Js5Group* info = &index->groups[g];
		size_t table = info->size > 1 ? (size_t)info->size * 4 + 1 : 0, at = 0;
		if (info->size > 1 && (group.size < table || group.data[group.size - 1] != 1)) table = 0, at = group.size; // never so in this cache
		Buf sizes = {group.data, group.size, group.size - table};
		int32_t size = table ? 0 : (int32_t)(group.size - at);
		for (uint32_t i = 0; i < info->size; i++) {
			if (table) size += g4(&sizes);
			if (size < 0 || at + (size_t)size > group.size - table) break;
			uint32_t id = info->fileIds ? info->fileIds[i] : i;
			if (size >= 5 && group.data[at] == 1 && id < 1024) {
				Buf b = {group.data, group.size, at + 1};
				VarbitEntry* v = &varbits[g * 1024 + (int)id];
				v->base = (uint16_t)g2(&b);
				v->start = (uint8_t)g1(&b);
				v->end = (uint8_t)g1(&b);
			}
			at += (size_t)size;
		}
		free(group.data);
	}
}

static const VarbitEntry* varbit(int id) {
	return id >= 0 && id < varbitCount && varbits[id].base != 65535 ? &varbits[id] : NULL;
}

static uint32_t bit_mask(int bits) {
	return bits >= 31 ? 0x7FFFFFFFu | (bits >= 32 ? 0x80000000u : 0) : (1u << bits) - 1;
}

int cs2_varbit_in(int id, const int32_t* values) {
	const VarbitEntry* v = varbit(id);
	if (!v || v->base >= CS2_MAX_VARPS) return 0;
	return (int)(((uint32_t)values[v->base] >> v->start) & bit_mask(v->end - v->start + 1));
}

int cs2_get_varbit(int id) {
	return cs2_varbit_in(id, varps);
}

int cs2_set_varbit(int id, int value) {
	const VarbitEntry* v = varbit(id);
	if (!v || v->base >= CS2_MAX_VARPS) return -1;
	uint32_t mask = bit_mask(v->end - v->start + 1);
	if (value < 0 || (uint32_t)value > mask) value = 0;
	mask <<= v->start;
	varps[v->base] = (int32_t)(((uint32_t)value << v->start & mask) | ((uint32_t)varps[v->base] & ~mask));
	return v->base;
}

// ---- strings ----

static const char* temp_string(size_t size, char** out) {
	char* s = malloc(size + 1);
	if (!s) s = NULL;
	if (s && tempCount < MAX_TEMP_STRINGS) tempStrings[tempCount++] = s;
	*out = s;
	return s;
}

static const char* temp_concat(const char* a, const char* b) {
	char* s;
	size_t la = strlen(a), lb = strlen(b);
	if (!temp_string(la + lb, &s)) return "";
	memcpy(s, a, la);
	memcpy(s + la, b, lb + 1);
	return s;
}

static const char* temp_int(int v) {
	char number[16];
	snprintf(number, sizeof(number), "%d", v);
	return temp_concat(number, "");
}

// A script can replace the watcher it is running from, so the old text has to last until the scripts finish.
static void retire_strings(char** texts, int count) {
	if (!texts) return;
	for (int i = 0; i < count; i++) {
		if (texts[i] && tempCount < MAX_TEMP_STRINGS) tempStrings[tempCount++] = texts[i];
	}
	free(texts);
}

static void free_temp_strings(void) {
	for (int i = 0; i < tempCount; i++) free(tempStrings[i]);
	tempCount = 0;
}

static void set_text(IfaceComponent* c, const char* text) {
	size_t n = strlen(text);
	char* copy = malloc(n + 1);
	if (!copy) return;
	memcpy(copy, text, n + 1);
	free(c->text);
	c->text = copy;
}

static void set_op(IfaceComponent* c, int index, const char* text) {
	if (index < 0 || index >= IFACE_MAX_OPS) return;
	size_t n = strlen(text);
	char* copy = malloc(n + 1);
	if (!copy) return;
	memcpy(copy, text, n + 1);
	free(c->ops[index]);
	c->ops[index] = copy;
	if (c->opCount <= index) c->opCount = index + 1;
}

// A size can be fixed, or taken from the parent.
static int layout_size(const IfaceComponent* c, int vertical, int depth) {
	int base = vertical ? c->height : c->width, mode = vertical ? c->dynamicHeight : c->dynamicWidth;
	if (mode == 0 || depth > 16) return base;
	int parentSize = vertical ? 334 : 512;
	if (c->parent != -1) {
		const IfaceComponent* p = cs2_component(c->parent);
		int whole = !p ? 0 : vertical ? p->scrollMaxV : p->scrollMaxH; // what can be scrolled through, if it scrolls
		if (p) parentSize = whole ? whole : layout_size(p, vertical, depth + 1);
	}
	if (mode == 1) return parentSize - base;
	if (mode == 2) return (int)((long long)parentSize * base >> 14);
	if (mode == 4) {
		int over = vertical ? c->aspectW : c->aspectH, under = vertical ? c->aspectH : c->aspectW;
		return over ? (int)((long long)layout_size(c, !vertical, depth + 1) * under / over) : base;
	}
	return base;
}

int cs2_width(const IfaceComponent* c) {
	return layout_size(c, 0, 0);
}

int cs2_height(const IfaceComponent* c) {
	return layout_size(c, 1, 0);
}

// ---- the interpreter ----

// Reads one file of the config archive.
static int read_config(uint32_t group, uint32_t id, Js5Buffer* file) {
	Js5Buffer data = {0, 0};
	if (js5_load_index(cache, 2) != 0 || js5_read_group(cache, 2, group, NULL, &data) != 0) return -1;
	int rc = js5_group_file(&cache->index[2], group, &data, id, file);
	free(data.data);
	return rc;
}

// Reads a parameter of a struct, falling back to the parameter's default as the client does.
static int struct_param(int structId, int paramId, int* value, const char** text) {
	Js5Buffer file = {0, 0};
	int isString = 0;
	*value = 0;
	*text = "";
	if (paramId >= 0 && read_config(11, (uint32_t)paramId, &file) == 0) {
		Buf b = {file.data, file.size, 0};
		while (b.pos < b.size) {
			int op = g1(&b);
			if (op == 0) break;
			if (op == 1) isString = g1(&b) == 's';
			else if (op == 2) *value = g4(&b);
			else if (op == 5) {
				char* t = gstr(&b);
				const char* kept = temp_concat(t ? t : "", "");
				free(t);
				*text = kept;
			}
		}
		free(file.data);
	}
	file.data = NULL;
	if (structId < 0 || read_config(26, (uint32_t)structId, &file) != 0) return isString;
	Buf b = {file.data, file.size, 0};
	while (b.pos < b.size) {
		int op = g1(&b);
		if (op != 249) break;
		int count = g1(&b);
		for (int i = 0; i < count; i++) {
			int stringValue = g1(&b), key = g1(&b) << 16;
			key |= g2(&b);
			if (stringValue) {
				char* t = gstr(&b);
				if (key == paramId) *text = temp_concat(t ? t : "", "");
				free(t);
			} else {
				int v = g4(&b);
				if (key == paramId) *value = v;
			}
		}
	}
	free(file.data);
	return isString;
}

static int lastReturn;

// How much a kind of container holds.
static int inv_size(int id) {
	Js5Buffer file = {0, 0};
	if (id < 0 || read_config(5, (uint32_t)id, &file) != 0) return 0;
	int size = file.size >= 3 && file.data[0] == 2 ? file.data[1] << 8 | file.data[2] : 0;
	free(file.data);
	return size;
}

// What an item looks like as a model on a screen.
void cs2_set_item(IfaceComponent* c, int item, int amount, int hideAmount) {
	c->itemPlusOne = item + 1;
	c->itemAmount = amount;
	c->hideAmount = (uint8_t)hideAmount;
	const ObjDef* d = item >= 0 && gameObj ? gameObj(item) : NULL;
	if (item < 0) {
		c->modelKind = MODEL_PLAIN;
		c->modelId = -1;
	}
	if (!d) return;
	c->modelRoll = d->zan2d;
	c->modelX = d->xof2d;
	c->modelPitch = d->xan2d;
	c->modelZ = d->yof2d;
	c->modelYaw = d->yan2d;
	c->modelZoom = d->zoom2d;
	if (c->modelViewW > 0) c->modelZoom = c->modelZoom * 32 / c->modelViewW;
	else if (c->width > 0) c->modelZoom = c->modelZoom * 32 / c->width;
}

// As a cast does in the original, which has no overflow.
static int to_int(double v) {
	return v >= 2147483647.0 ? 0x7FFFFFFF : v <= -2147483648.0 ? (int)0x80000000 : (int)v;
}

static int clamp(int v, int max) {
	return v < 0 || max < 0 ? 0 : v > max ? max : v;
}

static int runX = 0, runY = 0;               // where a component was pressed
static int runChild = -1, runOp = 0;         // what an option script is told about
static const char* runOption = "";

static int run(const int32_t* args, int count, char** strings, int sourceId) {
	static int32_t intStack[STACK_SIZE];
	static const char* stringStack[STACK_SIZE];
	static Frame frames[MAX_FRAMES];
	const Script* script = get_script(args[0]);
	if (!script) return -1;
	IfaceComponent* active[2] = {NULL, NULL}; // active[1] is the one operand 1 selects
	int isp = 0, ssp = 0, pc = -1, fp = 0, result = 0;
	long cycles = 0;
	int32_t* intLocals = calloc((size_t)script->intLocals + 1, 4);
	const char** stringLocals = calloc((size_t)script->stringLocals + 1, sizeof(char*));
	int intArg = 0, stringArg = 0;
	for (int i = 0; i < script->stringLocals; i++) stringLocals[i] = "";
	for (int i = 1; i < count; i++) {
		int32_t v = args[i];
		if (v == IFACE_STRING_ARG) {
			if (stringArg < script->stringLocals) stringLocals[stringArg++] = strings && strings[i] ? (strcmp(strings[i], "event_opbase") == 0 ? runOption : strings[i]) : "";
			continue;
		}
		if (v == (int32_t)0x80000003) v = sourceId;
		else if (v == (int32_t)0x80000004) v = runOp;
		else if (v == (int32_t)0x80000005) v = runChild;
		else if (v == (int32_t)0x80000001) v = runX;
		else if (v == (int32_t)0x80000002) v = runY;
		else if (v == (int32_t)0x80000006 || v == (int32_t)0x80000007) v = -1;
		else if (v == (int32_t)0x80000008 || v == (int32_t)0x80000009) v = 0;
		if (intArg <= script->intLocals) intLocals[intArg++] = v;
	}

	for (;;) {
		if (++cycles > MAX_CYCLES) {
			result = -2;
			break;
		}
		instructionCount++;
		pc++;
		if (pc >= script->instructions) {
			result = -3;
			break;
		}
		int op = script->ops[pc], operand = script->operands[pc], a, b2, c2;
		const char* s1;
		const char* s2;
		IfaceComponent* comp;

		if (op < 100) {
			switch (op) {
			case 0: intStack[isp++] = operand; continue;
			case 1: intStack[isp++] = operand < CS2_MAX_VARPS ? varps[operand] : 0; continue;
			case 2:
				isp--;
				if (operand < CS2_MAX_VARPS) varps[operand] = intStack[isp];
				continue;
			case 3: stringStack[ssp++] = script->strings[pc] ? script->strings[pc] : ""; continue;
			case 6: pc += operand; continue;
			case 7: isp -= 2; if (intStack[isp] != intStack[isp + 1]) pc += operand; continue;
			case 8: isp -= 2; if (intStack[isp + 1] == intStack[isp]) pc += operand; continue;
			case 9: isp -= 2; if (intStack[isp] < intStack[isp + 1]) pc += operand; continue;
			case 10: isp -= 2; if (intStack[isp + 1] < intStack[isp]) pc += operand; continue;
			case 21: {
				if (fp == 0) goto finished;
				free(intLocals);
				free((void*)stringLocals);
				Frame* f = &frames[--fp];
				script = f->script;
				intLocals = f->intLocals;
				stringLocals = f->stringLocals;
				pc = f->pc;
				continue;
			}
			case 25: intStack[isp++] = cs2_get_varbit(operand); continue;
			case 27: isp--; cs2_set_varbit(operand, intStack[isp]); continue;
			case 31: isp -= 2; if (intStack[isp + 1] >= intStack[isp]) pc += operand; continue;
			case 32: isp -= 2; if (intStack[isp] >= intStack[isp + 1]) pc += operand; continue;
			case 33: intStack[isp++] = intLocals[operand]; continue;
			case 34: isp--; intLocals[operand] = intStack[isp]; continue;
			case 35: stringStack[ssp++] = stringLocals[operand]; continue;
			case 36: ssp--; stringLocals[operand] = stringStack[ssp]; continue;
			case 37: {
				ssp -= operand;
				const char* joined = "";
				for (int i = 0; i < operand; i++) joined = temp_concat(joined, stringStack[ssp + i]);
				stringStack[ssp++] = joined;
				continue;
			}
			case 38: isp--; continue;
			case 39: ssp--; continue;
			case 40: {
				const Script* next = get_script(operand);
				if (!next || fp >= MAX_FRAMES) {
					result = -40;
					goto finished;
				}
				int32_t* nextInts = calloc((size_t)next->intLocals + 1, 4);
				const char** nextStrings = calloc((size_t)next->stringLocals + 1, sizeof(char*));
				for (int i = 0; i < next->stringLocals; i++) nextStrings[i] = "";
				for (int i = 0; i < next->intArgs; i++) nextInts[i] = intStack[i + isp - next->intArgs];
				for (int i = 0; i < next->stringArgs; i++) nextStrings[i] = stringStack[i + ssp - next->stringArgs];
				isp -= next->intArgs;
				ssp -= next->stringArgs;
				frames[fp++] = (Frame){script, pc, intLocals, stringLocals};
				script = next;
				pc = -1;
				intLocals = nextInts;
				stringLocals = nextStrings;
				continue;
			}
			case 42: intStack[isp++] = operand < MAX_VARCS ? varcs[operand] : 0; continue;
			case 43: isp--; cs2_set_varc(operand, intStack[isp]); continue;
			case 47: stringStack[ssp++] = operand >= 0 && operand < MAX_VARCS_TEXT ? temp_concat(varcTexts[operand], "") : ""; continue;
			case 48:
				ssp--;
				if (operand >= 0 && operand < MAX_VARCS_TEXT) snprintf(varcTexts[operand], sizeof(varcTexts[0]), "%s", stringStack[ssp]);
				continue;
			case 44: {
				int id = operand >> 16, type = operand & 0xFFFF, size = intStack[--isp];
				if (id >= MAX_ARRAYS || size < 0 || size > ARRAY_SIZE) {
					result = -44;
					goto finished;
				}
				arrayLengths[id] = size;
				for (int i = 0; i < size; i++) arrays[id][i] = type == 105 ? 0 : -1;
				continue;
			}
			case 45:
				a = intStack[--isp];
				if (operand >= MAX_ARRAYS || a < 0 || a >= arrayLengths[operand]) {
					result = -45;
					goto finished;
				}
				intStack[isp++] = arrays[operand][a];
				continue;
			case 46:
				isp -= 2;
				a = intStack[isp];
				if (operand >= MAX_ARRAYS || a < 0 || a >= arrayLengths[operand]) {
					result = -46;
					goto finished;
				}
				arrays[operand][a] = intStack[isp + 1];
				continue;
			case 51: {
				const SwitchTable* t = &script->switches[operand];
				a = intStack[--isp];
				for (int i = 0; i < t->count; i++) {
					if (t->keys[i] == a) {
						pc += t->offsets[i];
						break;
					}
				}
				continue;
			}
			default:
				result = -op - 10000;
				goto finished;
			}
		}

		int useFirst = operand == 1;
		IfaceComponent** slot = &active[useFirst ? 1 : 0];

		if (op == 100) {
			isp -= 3;
			// A script making a component again replaces the old one, as the client's array does.
			for (Created** at = &created; *at; at = &(*at)->next) {
				if ((*at)->parent != intStack[isp] || (*at)->child != intStack[isp + 2]) continue;
				remove_created(at);
				break;
			}
			Created* n = calloc(1, sizeof(Created));
			if (!n) {
				result = -100;
				goto finished;
			}
			n->parent = intStack[isp];
			n->child = intStack[isp + 2];
			n->component.id = n->parent;
			n->component.type = (uint8_t)intStack[isp + 1];
			n->component.parent = n->parent;
			n->component.if3 = 1;
			n->component.child = n->child;
			n->component.font = n->component.spriteId = n->component.modelId = n->component.activeSpriteId = -1;
			n->component.modelSeq = n->component.activeModelSeq = -1;
			n->next = created;
			created = n;
			*slot = &n->component;
			continue;
		}
		if (op == 101) {
			for (Created** at = &created; *slot && *at; at = &(*at)->next) {
				if (&(*at)->component != *slot) continue;
				remove_created(at);
				break;
			}
			continue;
		}
		if (op == 102) {
			isp--;
			Created** at = &created;
			while (*at) {
				if ((*at)->parent == intStack[isp]) {
					remove_created(at);
				} else {
					at = &(*at)->next;
				}
			}
			continue;
		}
		if (op == 200) {
			isp -= 2;
			comp = created_component(intStack[isp], intStack[isp + 1]);
			intStack[isp++] = comp ? 1 : 0;
			if (comp) *slot = comp;
			continue;
		}
		if (op == 201) {
			comp = cs2_component(intStack[isp - 1]);
			intStack[isp - 1] = comp ? 1 : 0;
			if (comp) *slot = comp;
			continue;
		}

		// Setters work on the active component, or on one from the stack in the 2000 range.
		if ((op >= 1000 && op < 1500) || (op >= 2000 && op < 2500)) {
			if (op >= 2000) {
				comp = cs2_component(intStack[--isp]);
				op -= 1000;
			} else {
				comp = *slot;
			}
			static IfaceComponent scratch;
			if (!comp) {
				memset(&scratch, 0, sizeof(scratch));
				comp = &scratch;
			}
			if (op >= 1400) {
				// Hooks. Only the variable watch matters here, since nothing else can fire without a mouse.
				int32_t* triggers = NULL;
				int triggerCount = 0;
				s1 = stringStack[--ssp];
				size_t length = strlen(s1);
				if (length > 0 && s1[length - 1] == 'Y') {
					triggerCount = intStack[--isp];
					if (triggerCount > 0) triggers = malloc(sizeof(int32_t) * (size_t)triggerCount);
					for (int i = triggerCount - 1; i >= 0; i--) {
						isp--;
						if (triggers) triggers[i] = intStack[isp];
					}
					length--;
				}
				int32_t* hook = malloc(sizeof(int32_t) * (length + 1));
				char** texts = NULL;
				for (int i = (int)length; i >= 1; i--) {
					if (s1[i - 1] == 's') {
						ssp--;
						if (hook) hook[i] = IFACE_STRING_ARG;
						if (!texts) texts = calloc(length + 1, sizeof(char*));
						if (texts) {
							texts[i] = malloc(strlen(stringStack[ssp]) + 1);
							if (texts[i]) strcpy(texts[i], stringStack[ssp]);
						}
					} else {
						isp--;
						if (hook) hook[i] = intStack[isp];
					}
				}
				a = intStack[--isp];
				if ((op == 1400 || op == 1407 || op == 1408 || op == 1409 || op == 1414 || op == 1415) && comp != &scratch) {
					int32_t** hookArgs = op == 1400 ? &comp->onPress : op == 1407 ? &comp->onVarpChange : op == 1408 ? &comp->onTimer : op == 1409 ? &comp->onOp : op == 1414 ? &comp->onInvChange : &comp->onStatChange;
					int* hookCount = op == 1400 ? &comp->onPressCount : op == 1407 ? &comp->onVarpChangeCount : op == 1408 ? &comp->onTimerCount : op == 1409 ? &comp->onOpCount : op == 1414 ? &comp->onInvChangeCount : &comp->onStatChangeCount;
					int32_t** hookTriggers = op == 1407 ? &comp->varpTriggers : op == 1400 || op == 1408 || op == 1409 ? NULL : op == 1414 ? &comp->invTriggers : &comp->statTriggers;
					int* hookTriggerCount = op == 1407 ? &comp->varpTriggerCount : op == 1400 || op == 1408 || op == 1409 ? NULL : op == 1414 ? &comp->invTriggerCount : &comp->statTriggerCount;
					char*** hookTexts = op == 1400 ? &comp->onPressStrings : op == 1407 ? &comp->onVarpStrings : op == 1408 ? &comp->onTimerStrings : op == 1409 ? &comp->onOpStrings : op == 1414 ? &comp->onInvStrings : &comp->onStatStrings;
					retire_strings(*hookTexts, *hookCount);
					*hookTexts = a == -1 ? NULL : texts;
					if (a == -1) texts = NULL;
					free(*hookArgs);
					if (hookTriggers) free(*hookTriggers);
					*hookArgs = a == -1 ? NULL : hook;
					*hookCount = a == -1 ? 0 : (int)length + 1;
					if (a != -1 && hook) hook[0] = a;
					if (hookTriggers) {
						*hookTriggers = triggers;
						*hookTriggerCount = triggers ? triggerCount : 0;
					} else {
						free(triggers);
					}
					if (a == -1) free(hook);
				} else if ((op == WATCH_FRIENDS || op == WATCH_CLAN || op == WATCH_OFFERS || op == WATCH_VARCS) && comp != &scratch) {
					int at = -1;
					for (int i = IFACE_MAX_OTHERS - 1; i >= 0; i--) if (!comp->others[i].kind) at = i;
					for (int i = 0; i < IFACE_MAX_OTHERS; i++) if (comp->others[i].kind == op) at = i;
					free(triggers);
					if (at >= 0) {
						retire_strings(comp->others[at].strings, comp->others[at].count);
						free(comp->others[at].args);
						memset(&comp->others[at], 0, sizeof(comp->others[at]));
					}
					if (at >= 0 && a != -1 && hook) {
						hook[0] = a;
						comp->others[at].kind = op;
						comp->others[at].count = (int)length + 1;
						comp->others[at].args = hook;
						comp->others[at].strings = texts;
						texts = NULL;
					} else {
						free(hook);
					}
				} else {
					free(hook);
					free(triggers);
				}
				if (texts && !((op == 1400 || op == 1407 || op == 1408 || op == 1409 || op == 1414 || op == 1415) && comp != &scratch)) {
					for (size_t i = 0; i <= length; i++) free(texts[i]);
					free(texts);
				}
				continue;
			}
			switch (op) {
			case 1000:
				isp -= 4;
				comp->x = intStack[isp];
				comp->y = intStack[isp + 1];
				comp->xMode = (int8_t)clamp(intStack[isp + 2], 5);
				comp->yMode = (int8_t)clamp(intStack[isp + 3], 5);
				continue;
			case 1001:
				isp -= 4;
				comp->width = intStack[isp];
				comp->height = intStack[isp + 1];
				comp->dynamicWidth = (int8_t)clamp(intStack[isp + 2], 4);
				comp->dynamicHeight = (int8_t)clamp(intStack[isp + 3], 4);
				comp->modelViewW = comp->modelViewH = 0;
				continue;
			case 1003: comp->hidden = intStack[--isp] == 1; continue;
			case 1004:
				isp -= 2;
				comp->aspectW = intStack[isp];
				comp->aspectH = intStack[isp + 1];
				continue;
			case 1005: comp->blocksPress = intStack[--isp] == 1; continue;
			case 1100:
				isp -= 2;
				comp->scrollX = clamp(intStack[isp], comp->scrollMaxH - layout_size(comp, 0, 0));
				comp->scrollY = intStack[isp + 1];
				if (comp->scrollY > comp->scrollMaxV - layout_size(comp, 1, 0)) comp->scrollY = comp->scrollMaxV - layout_size(comp, 1, 0);
				if (comp->scrollY < 0) comp->scrollY = 0;
				continue;
			case 1101: comp->colour = intStack[--isp]; continue;
			case 1102: comp->filled = intStack[--isp] == 1; continue;
			case 1105: comp->spriteId = intStack[--isp]; continue;
			case 1108:
				comp->modelKind = MODEL_PLAIN;
				comp->modelId = intStack[--isp];
				continue;
			case 1103: comp->alpha = (uint8_t)intStack[--isp]; continue;
			case 1104: comp->lineWidth = (uint8_t)intStack[--isp]; continue;
			case 1106: comp->angle = intStack[--isp]; continue;
			case 1107: comp->tiled = intStack[--isp] == 1; continue;
			case 1115: comp->shadowed = intStack[--isp] == 1; continue;
			case 1116: comp->outline = (uint8_t)intStack[--isp]; continue;
			case 1117: comp->shadowColour = intStack[--isp]; continue;
			case 1118: comp->flipV = intStack[--isp] == 1; continue;
			case 1119: comp->flipH = intStack[--isp] == 1; continue;
			case 1122: comp->spriteAlpha = intStack[--isp] == 1; continue;
			case 1123: comp->modelZoom = intStack[--isp]; continue;
			case 1121: isp -= 2; continue;
			case 1111: comp->modelFlat = intStack[--isp] == 1; continue;
			case 1110: {
				int seq = intStack[--isp];
				if (comp->modelSeq != seq) {
					comp->modelSeq = seq;
					comp->seqFrame = comp->seqCycle = 0;
				}
				continue;
			}
			case 1109:
				isp -= 6;
				comp->modelX = intStack[isp];
				comp->modelZ = intStack[isp + 1];
				comp->modelPitch = intStack[isp + 2];
				comp->modelYaw = intStack[isp + 3];
				comp->modelRoll = intStack[isp + 4];
				comp->modelZoom = intStack[isp + 5];
				continue;
			case 1112: set_text(comp, stringStack[--ssp]); continue;
			case 1113: comp->font = intStack[--isp]; continue;
			case 1114:
				isp -= 3;
				comp->halign = (uint8_t)intStack[isp];
				comp->valign = (uint8_t)intStack[isp + 1];
				comp->vpadding = (uint8_t)intStack[isp + 2];
				continue;
			case 1120:
				isp -= 2;
				comp->scrollMaxH = intStack[isp];
				comp->scrollMaxV = intStack[isp + 1];
				continue;
			case 1200: case 1205:
				isp -= 2;
				cs2_set_item(comp, intStack[isp], intStack[isp + 1], op == 1205);
				continue;
			case 1201: case 1203: case 1204:
				comp->modelKind = op == 1201 ? MODEL_NPC_HEAD : op == 1203 ? MODEL_NPC : MODEL_PLAYER;
				comp->modelId = intStack[--isp];
				continue;
			case 1202: comp->modelKind = MODEL_SELF_HEAD; continue;
			case 1300:
				a = intStack[--isp] - 1;
				s1 = stringStack[--ssp];
				set_op(comp, a, s1);
				continue;
			case 1301: isp -= 2; continue;
			case 1302: case 1303: case 1304: isp--; continue;
			case 1305: {
				s1 = stringStack[--ssp];
				char* name = malloc(strlen(s1) + 1);
				if (name) {
					strcpy(name, s1);
					free(comp->option);
					comp->option = name;
				}
				continue;
			}
			case 1306: ssp--; continue;
			case 1307:
				for (int i = 0; i < IFACE_MAX_OPS; i++) {
					free(comp->ops[i]);
					comp->ops[i] = NULL;
				}
				comp->opCount = 0;
				continue;
			case 1308: case 1309: isp -= 2; continue;
			default:
				result = -(op < 2000 && script->ops[pc] >= 2000 ? script->ops[pc] : op);
				goto finished;
			}
		}

		// Getters: the active component in 1500 to 1899, or one from the stack in 2500 to 2899.
		if ((op >= 1500 && op < 1900) || (op >= 2500 && op < 2900)) {
			if (op >= 2500) {
				comp = cs2_component(intStack[--isp]);
				op -= 1000;
			} else {
				comp = *slot;
			}
			if (!comp) {
				result = -op;
				goto finished;
			}
			switch (op) {
			case 1500: intStack[isp++] = comp->x; continue;
			case 1501: intStack[isp++] = comp->y; continue;
			case 1502: intStack[isp++] = layout_size(comp, 0, 0); continue;
			case 1503: intStack[isp++] = layout_size(comp, 1, 0); continue;
			case 1504: intStack[isp++] = comp->hidden; continue;
			case 1505: intStack[isp++] = comp->parent; continue;
			case 1600: intStack[isp++] = comp->scrollX; continue;
			case 1601: intStack[isp++] = comp->scrollY; continue;
			case 1602: stringStack[ssp++] = temp_concat(comp->text ? comp->text : "", ""); continue; // a copy, as the text can be replaced
			case 1603: intStack[isp++] = comp->scrollMaxH; continue;
			case 1604: intStack[isp++] = comp->scrollMaxV; continue;
			case 1605: intStack[isp++] = comp->modelZoom; continue;
			case 1606: intStack[isp++] = comp->modelPitch; continue;
			case 1607: intStack[isp++] = comp->modelRoll; continue;
			case 1608: intStack[isp++] = comp->modelYaw; continue;
			case 1609: intStack[isp++] = comp->alpha; continue;
			case 1610: intStack[isp++] = comp->modelX; continue;
			case 1611: intStack[isp++] = comp->modelZ; continue;
			case 1612: intStack[isp++] = comp->spriteId; continue;
			case 1700: intStack[isp++] = comp->itemPlusOne - 1; continue;
			case 1701: intStack[isp++] = comp->itemPlusOne ? comp->itemAmount : 0; continue;
			case 1702: // the component's place, or for one named by id, whether something is open in it
				intStack[isp++] = script->ops[pc] == 2702 ? 0 : comp->child;
				continue;
			case 1703: {
				int next = 0;
				while (created_component(comp->id, next)) next++;
				intStack[isp++] = next;
				continue;
			}
			case 1801:
				a = intStack[--isp] - 1;
				stringStack[ssp++] = a >= 0 && a < IFACE_MAX_OPS && comp->ops[a] ? temp_concat(comp->ops[a], "") : "";
				continue;
			case 1802: stringStack[ssp++] = temp_concat(comp->option ? comp->option : "", ""); continue;
			case 1800: intStack[isp++] = (int)(comp->events >> 11 & 0x7F); continue;
			default:
				result = -op;
				goto finished;
			}
		}

		switch (op) {
		case 3200:
			isp -= 3;
			if (gameSound) gameSound(CS2_SOUND_EFFECT, intStack[isp], intStack[isp + 1], intStack[isp + 2]);
			continue;
		case 3201:
			isp--;
			if (gameSound) gameSound(CS2_SOUND_SONG, intStack[isp], 0, 0);
			continue;
		case 3202:
			isp -= 2;
			if (gameSound) gameSound(CS2_SOUND_JINGLE, intStack[isp], 0, 0);
			continue;
		case 6018: case 6019: case 6020:
			a = intStack[--isp];
			if (gameSound) gameSound(CS2_SOUND_EFFECT_VOLUME + op - 6018, a < 0 ? 0 : a, 0, 0);
			continue;
		case 6017:
			a = intStack[--isp] == 1;
			if (gameSound) gameSound(CS2_SOUND_STEREO, a, 0, 0);
			continue;
		case 6117: intStack[isp++] = gameSound ? gameSound(CS2_SOUND_STEREO, -1, 0, 0) : 1; continue;
		case 6118: case 6119: case 6120:
			intStack[isp++] = gameSound ? gameSound(CS2_SOUND_EFFECT_VOLUME + op - 6118, -1, 0, 0) : 0;
			continue;
		case 3100:
			ssp--;
			if (gameSay) gameSay(stringStack[ssp]);
			continue;
		case 3300: intStack[isp++] = (int)((long long)clock() * 50 / CLOCKS_PER_SEC); continue;
		case 3301: case 3302: case 3313: case 3314:
			isp -= 2;
			a = intStack[isp] + (op >= 3313 ? 32768 : 0);
			b2 = gameInvSlot ? gameInvSlot(a, intStack[isp + 1], op == 3302 || op == 3314) : op == 3302 || op == 3314 ? 0 : -1;
			intStack[isp++] = b2;
			continue;
		case 3304: intStack[isp - 1] = inv_size(intStack[isp - 1]); continue;
		case 3330:
			a = intStack[isp - 1];
			b2 = 0;
			for (int i = 0, size = inv_size(a); i < size; i++) if (!gameInvSlot || gameInvSlot(a, i, 0) < 0) b2++;
			intStack[isp - 1] = b2;
			continue;
		case 3315:
			isp -= 2;
			intStack[isp] = gameInvTotal ? gameInvTotal(intStack[isp] + 32768, intStack[isp + 1]) : 0;
			isp++;
			continue;
		case 3303:
			isp -= 2;
			intStack[isp] = gameInvTotal ? gameInvTotal(intStack[isp], intStack[isp + 1]) : 0;
			isp++;
			continue;
		case 5306: intStack[isp++] = 0; continue; // the window mode: standard detail at the fixed size, whose places everything here goes by
		case 3309: intStack[isp - 1] = intStack[isp - 1] >> 14 & 0x3FFF; continue; // the parts of a place
		case 3310: intStack[isp - 1] = intStack[isp - 1] >> 28; continue;
		case 3311: intStack[isp - 1] &= 0x3FFF; continue;
		// A computer's window, which stays as it is.
		case 5300: isp -= 2; intStack[isp++] = 0; continue;
		case 5301: continue;
		case 5302: case 5308: intStack[isp++] = 0; continue;
		case 5303: intStack[isp - 1] = 0; intStack[isp++] = 0; continue;
		case 5305: intStack[isp++] = -1; continue;
		case 5307: case 5309: case 6024: isp--; continue;
		case 6121: case 6123: case 6124: intStack[isp++] = 0; continue; // smooth edges, particles and the kept window mode
		case 6023: intStack[isp - 1] = 1; continue;
		case 6001: case 6002: case 6003: case 6005: case 6006: case 6007: case 6008: case 6009: case 6010: case 6011: case 6012: case 6014: case 6015: case 6016: case 6021:
			isp--;
			if (gameSetting) gameSetting(op - 6000, intStack[isp] < 0 ? 0 : intStack[isp]);
			continue;
		case 6101: case 6102: case 6103: case 6105: case 6106: case 6107: case 6108: case 6109: case 6110: case 6111: case 6112: case 6114: case 6115: case 6116:
			intStack[isp++] = gameSetting ? gameSetting(op - 6100, -1) : op == 6101 ? 3 : op == 6116 ? 0 : 1;
			continue;
		case 3312: intStack[isp++] = gameMembers ? *gameMembers : 0; continue;
		case 4200: isp--; stringStack[ssp++] = gameObjName ? gameObjName(intStack[isp]) : ""; continue;
		case 403: case 404:
			isp -= 2;
			if (lookChange) lookChange(op, intStack[isp], intStack[isp + 1]);
			continue;
		case 410:
			isp--;
			if (lookChange) lookChange(op, 0, intStack[isp] != 0);
			continue;
		case 3328: intStack[isp++] = 0; continue; // whether this is a child who may not chat
		case 3325: intStack[isp++] = gameMembers ? *gameMembers : 0; continue;
		case 3101:
			isp -= 2;
			if (gamePose) gamePose(intStack[isp], intStack[isp + 1]);
			continue;
		case 3103: if (gameChat.close) gameChat.close(); continue;
		case 5000: case 5005: case 5016: {
			int values[3] = {0, 0, 0};
			if (gameChat.filters) gameChat.filters(values, 0);
			intStack[isp++] = values[op == 5000 ? 0 : op == 5005 ? 1 : 2];
			continue;
		}
		case 5001: {
			isp -= 3;
			int values[3] = {intStack[isp], intStack[isp + 1], intStack[isp + 2]};
			if (gameChat.filters) gameChat.filters(values, 1);
			continue;
		}
		case 5002:
			isp -= 2;
			ssp--;
			if (gameChat.report) gameChat.report(stringStack[ssp], intStack[isp], intStack[isp + 1]);
			continue;
		case 3600: case 3601: case 3602: case 3603: case 3609: case 3610: case 3611: case 3612: case 3613: case 3614: case 3615: case 3616: case 3618: case 3317: case 3621: case 3622: case 3308:
		case 3903: case 3904: case 3905: case 3906: case 3907: case 3908: case 3910: case 3911: case 3912: case 3913: case 5015: case 3327: {
			char out[104] = "";
			int number = 0, wantsText = op == 3609, plain = op == 5015 || op == 3327 || op == 3600 || op == 3611 || op == 3612 || op == 3616 || op == 3618 || op == 3317 || op == 3621 || op == 3308;
			int answersText = op == 5015 || op == 3601 || op == 3610 || op == 3611 || op == 3613 || op == 3622;
			const char* text = wantsText ? stringStack[--ssp] : "";
			a = wantsText || plain ? 0 : intStack[--isp];
			if (gameAnswer && !gameAnswer(op, a, text, &number, out, sizeof(out))) {
				result = -op;
				goto finished;
			}
			if (answersText) stringStack[ssp++] = temp_concat(out, "");
			else intStack[isp++] = number;
			continue;
		}
		case 4201: case 4202: {
			isp -= 2;
			const ObjDef* d = gameObj ? gameObj(intStack[isp]) : NULL;
			a = intStack[isp + 1];
			const char* label = d && a >= 1 && a <= 5 ? (op == 4201 ? d->ops[a - 1] : d->iops[a - 1]) : NULL;
			stringStack[ssp++] = label ? label : "";
			continue;
		}
		case 4203: case 4204: case 4205: case 4206: {
			const ObjDef* d = gameObj ? gameObj(intStack[isp - 1]) : NULL;
			a = intStack[isp - 1];
			if (op == 4203) a = d ? d->cost : 0;
			else if (op == 4204) a = d && d->stackable == 1;
			else if (d && d->certLink >= 0 && (d->certTemplate == -1) == (op == 4205)) a = d->certLink;
			intStack[isp - 1] = a;
			continue;
		}
		case 4207: intStack[isp - 1] = gameObjMembers ? gameObjMembers(intStack[isp - 1]) : 0; continue;
		case 4500: {
			isp -= 2;
			int value;
			const char* text;
			if (struct_param(intStack[isp], intStack[isp + 1], &value, &text)) stringStack[ssp++] = text;
			else intStack[isp++] = value;
			continue;
		}
		case 3305: case 3306: case 3307:
			a = intStack[isp - 1];
			if (!statLevels || a < 0 || a >= 32) {
				result = -op;
				goto finished;
			}
			intStack[isp - 1] = op == 3305 ? statLevels[a] : op == 3306 ? statBase(a) : statExperience[a];
			continue;
		case 3400:
			isp -= 2;
			{
				const EnumDef* e = get_enum(intStack[isp]);
				if (!e) {
					result = -3400;
					goto finished;
				}
				if (e->valueType == 's') stringStack[ssp++] = enum_string(e, intStack[isp + 1]);
				else {
					intStack[isp] = enum_int(e, intStack[isp + 1]);
					isp++;
				}
			}
			continue;
		case 3408:
			isp -= 4;
			{
				const EnumDef* e = get_enum(intStack[isp + 2]);
				int key = intStack[isp + 3], valueType = intStack[isp + 1];
				if (!e || e->keyType != intStack[isp] || e->valueType != valueType) {
					result = -3408;
					goto finished;
				}
				if (valueType == 's') stringStack[ssp++] = enum_string(e, key);
				else intStack[isp++] = enum_int(e, key);
			}
			continue;
		case 3411:
			{
				const EnumDef* e = get_enum(intStack[isp - 1]);
				intStack[isp - 1] = e ? e->count : 0;
			}
			continue;
		case 4000: isp -= 2; intStack[isp] = intStack[isp] + intStack[isp + 1]; isp++; continue;
		case 4001: isp -= 2; intStack[isp] = intStack[isp] - intStack[isp + 1]; isp++; continue;
		case 4002: isp -= 2; intStack[isp] = intStack[isp] * intStack[isp + 1]; isp++; continue;
		case 4003: isp -= 2; intStack[isp] = intStack[isp + 1] ? intStack[isp] / intStack[isp + 1] : 0; isp++; continue;
		case 4004: intStack[isp - 1] = (int)((double)intStack[isp - 1] * rand() / (RAND_MAX + 1.0)); continue;
		case 4005: intStack[isp - 1] = (int)(((double)intStack[isp - 1] + 1) * rand() / (RAND_MAX + 1.0)); continue;
		case 4007: isp -= 2; intStack[isp] = (int)((long long)intStack[isp] * intStack[isp + 1] / 100 + intStack[isp]); isp++; continue;
		case 4012: isp -= 2; intStack[isp] = intStack[isp] == 0 ? 0 : to_int(pow(intStack[isp], intStack[isp + 1])); isp++; continue;
		case 4013:
			isp -= 2;
			intStack[isp] = intStack[isp] == 0 ? 0 : intStack[isp + 1] == 0 ? 0x7FFFFFFF : to_int(pow(intStack[isp], 1.0 / intStack[isp + 1]));
			isp++;
			continue;
		case 4008: isp -= 2; intStack[isp] = intStack[isp] | 1 << intStack[isp + 1]; isp++; continue;
		case 4009: isp -= 2; intStack[isp] = (-(1 << intStack[isp + 1]) - 1) & intStack[isp]; isp++; continue;
		case 4010: isp -= 2; intStack[isp] = (intStack[isp] & 1 << intStack[isp + 1]) == 0 ? 0 : 1; isp++; continue;
		case 4011: isp -= 2; intStack[isp] = intStack[isp + 1] ? intStack[isp] % intStack[isp + 1] : 0; isp++; continue;
		case 4014: isp -= 2; intStack[isp] = intStack[isp] & intStack[isp + 1]; isp++; continue;
		case 4015: isp -= 2; intStack[isp] = intStack[isp] | intStack[isp + 1]; isp++; continue;
		case 4016: isp -= 2; intStack[isp] = intStack[isp] < intStack[isp + 1] ? intStack[isp] : intStack[isp + 1]; isp++; continue;
		case 4017: isp -= 2; intStack[isp] = intStack[isp + 1] >= intStack[isp] ? intStack[isp + 1] : intStack[isp]; isp++; continue;
		case 4018:
			isp -= 3;
			a = intStack[isp];
			b2 = intStack[isp + 1];
			c2 = intStack[isp + 2];
			intStack[isp++] = b2 ? (int)((long long)a * c2 / b2) : 0;
			continue;
		case 4100:
			s1 = stringStack[--ssp];
			a = intStack[--isp];
			stringStack[ssp++] = temp_concat(s1, temp_int(a));
			continue;
		case 4102: {
			char number[16];
			a = intStack[--isp];
			snprintf(number, sizeof(number), a >= 0 ? "+%d" : "%d", a);
			ssp--;
			stringStack[ssp] = temp_concat(stringStack[ssp], number);
			ssp++;
			continue;
		}
		case 4105: { // the wording for a man, and then for a woman
			int female = 0;
			char none[4];
			if (gameAnswer) gameAnswer(3327, 0, "", &female, none, sizeof(none));
			ssp--;
			if (female) stringStack[ssp - 1] = stringStack[ssp];
			continue;
		}
		case 4109:
			isp -= 2;
			s1 = stringStack[--ssp];
			intStack[isp] = textWidth ? textWidth(s1, intStack[isp], intStack[isp + 1]) : 0;
			isp++;
			continue;
		case 4110:
			ssp -= 2;
			if (intStack[--isp] != 1) stringStack[ssp] = stringStack[ssp + 1];
			ssp++;
			continue;
		case 4111: case 4119: {
			char* out;
			s1 = stringStack[ssp - 1];
			if (!temp_string(strlen(s1) * 4 + 1, &out)) continue;
			int n = 0, tag = 0;
			for (; *s1; s1++) {
				if (op == 4111 && (*s1 == '<' || *s1 == '>')) {
					memcpy(out + n, *s1 == '<' ? "<lt>" : "<gt>", 4);
					n += 4;
				} else if (op == 4119 && (*s1 == '<' || *s1 == '>')) {
					tag = *s1 == '<';
				} else if (!tag) {
					out[n++] = *s1;
				}
			}
			out[n] = 0;
			stringStack[ssp - 1] = out;
			continue;
		}
		case 4112: {
			char one[2] = {(char)intStack[--isp], 0};
			stringStack[ssp - 1] = temp_concat(stringStack[ssp - 1], one);
			continue;
		}
		case 4113: a = intStack[isp - 1]; intStack[isp - 1] = (a >= 32 && a <= 126) || (a >= 160 && a <= 255); continue;
		case 4114: a = intStack[isp - 1]; intStack[isp - 1] = a > 0 && a < 128 && isalnum(a); continue;
		case 4115: a = intStack[isp - 1]; intStack[isp - 1] = a > 0 && a < 128 && isalpha(a); continue;
		case 4116: a = intStack[isp - 1]; intStack[isp - 1] = a >= '0' && a <= '9'; continue;
		case 4118: {
			char* out;
			isp -= 2;
			s1 = stringStack[ssp - 1];
			int length = (int)strlen(s1), from = clamp(intStack[isp], length), to = clamp(intStack[isp + 1], length);
			if (!temp_string((size_t)length + 1, &out)) continue;
			if (to < from) to = from;
			memcpy(out, s1 + from, (size_t)(to - from));
			out[to - from] = 0;
			stringStack[ssp - 1] = out;
			continue;
		}
		case 4120: case 4121: {
			char one[2] = {0, 0};
			const char* found = NULL;
			if (op == 4121) s2 = stringStack[--ssp];
			s1 = stringStack[--ssp];
			a = intStack[--isp];
			if (op == 4120) {
				one[0] = (char)intStack[--isp];
				s2 = one;
			}
			if (a < 0) a = 0;
			if (a <= (int)strlen(s1)) found = strstr(s1 + a, s2);
			intStack[isp++] = found ? (int)(found - s1) : -1;
			continue;
		}
		case 4122: case 4123: a = intStack[isp - 1]; intStack[isp - 1] = a > 0 && a < 128 ? (op == 4122 ? tolower(a) : toupper(a)) : a; continue;
		case 4124: {
			char plain[16], grouped[24];
			int n = 0;
			isp -= 2;
			snprintf(plain, sizeof(plain), "%d", intStack[isp]);
			for (const char* p = plain; *p; p++) {
				grouped[n++] = *p;
				int left = (int)strlen(p + 1);
				if (intStack[isp + 1] && *p != '-' && left > 0 && left % 3 == 0) grouped[n++] = ',';
			}
			grouped[n] = 0;
			stringStack[ssp++] = temp_concat(grouped, "");
			continue;
		}
		case 3409: {
			isp -= 3;
			const EnumDef* e = get_enum(intStack[isp + 1]);
			b2 = 0;
			for (int i = 0; e && e->ints && i < e->count; i++) if (e->ints[i] == intStack[isp + 2]) b2 = 1;
			intStack[isp++] = b2;
			continue;
		}
		case 4101:
			ssp -= 2;
			stringStack[ssp] = temp_concat(stringStack[ssp], stringStack[ssp + 1]);
			ssp++;
			continue;
		case 4103: {
			char* lower;
			s1 = stringStack[--ssp];
			if (!temp_string(strlen(s1), &lower)) lower = (char*)"";
			else {
				size_t i = 0;
				for (; s1[i]; i++) lower[i] = (char)tolower((unsigned char)s1[i]);
				lower[i] = 0;
			}
			stringStack[ssp++] = lower;
			continue;
		}
		case 4106: a = intStack[--isp]; stringStack[ssp++] = temp_int(a); continue;
		case 4107:
			ssp -= 2;
			s1 = stringStack[ssp];
			s2 = stringStack[ssp + 1];
			intStack[isp++] = strcmp(s1, s2);
			continue;
		case 4117: s1 = stringStack[--ssp]; intStack[isp++] = (int)strlen(s1); continue;
		case 4108:
			s1 = stringStack[--ssp];
			isp -= 2;
			a = textLines ? textLines(s1, intStack[isp], intStack[isp + 1]) : 1;
			intStack[isp++] = a;
			continue;
		default:
			result = -op;
			goto finished;
		}
	}
finished:
	lastReturn = isp > 0 ? intStack[isp - 1] : 0;
	free(intLocals);
	free((void*)stringLocals);
	while (fp > 0) {
		fp--;
		free(frames[fp].intLocals);
		free((void*)frames[fp].stringLocals);
	}
	// Text set by a script is copied, so temporary strings can go now.
	free_temp_strings();
	free_removed();
	return result;
}

int cs2_run(const int32_t* args, int count, int sourceId) {
	if (!cache || count < 1) return -1;
	return run(args, count, NULL, sourceId);
}

int cs2_run_text(const int32_t* args, int count, char** strings, int sourceId) {
	if (!cache || count < 1) return -1;
	return run(args, count, strings, sourceId);
}

int cs2_run_press(IfaceComponent* c, int x, int y) {
	if (!cache || !c->onPress) return 0;
	runChild = c->child;
	runX = x;
	runY = y;
	int rc = run(c->onPress, c->onPressCount, c->onPressStrings, c->id);
	runChild = -1;
	runX = runY = 0;
	return rc;
}

int cs2_run_touch(IfaceComponent* c, int kind, int x, int y) {
	for (int k = 0; cache && k < IFACE_MAX_OTHERS; k++) {
		if (c->others[k].kind != kind) continue;
		runChild = c->child;
		runX = x;
		runY = y;
		run(c->others[k].args, c->others[k].count, c->others[k].strings, c->id);
		runChild = -1;
		runX = runY = 0;
		return 1;
	}
	return 0;
}

int cs2_run_op(IfaceComponent* c, int op) {
	if (!cache || !c->onOp) return 0;
	char* option = NULL;
	if (c->option) {
		option = malloc(strlen(c->option) + 1);
		if (option) strcpy(option, c->option);
	}
	runChild = c->child;
	runOp = op;
	runOption = option ? option : "";
	int rc = run(c->onOp, c->onOpCount, c->onOpStrings, c->id);
	runChild = -1;
	runOp = 0;
	runOption = "";
	free(option);
	return rc;
}

void cs2_set_varc(int id, int value) {
	if (id < 0 || id >= MAX_VARCS || varcs[id] == value) return;
	varcs[id] = value;
	varcVersion++;
}

void cs2_set_varc_text(int id, const char* text) {
	if (id >= 0 && id < MAX_VARCS_TEXT) snprintf(varcTexts[id], sizeof(varcTexts[0]), "%s", text);
}

const char* cs2_get_varc_text(int id) {
	return id >= 0 && id < MAX_VARCS_TEXT ? varcTexts[id] : "";
}

long cs2_varc_version(void) {
	return varcVersion;
}

void cs2_set_settings(int (*setting)(int which, int value)) {
	gameSetting = setting;
}

void cs2_set_pose(void (*pose)(int seq, int delay)) {
	gamePose = pose;
}

void cs2_set_chat(const Cs2Chat* chat) {
	gameChat = *chat;
}

int cs2_has_other(int interfaceId, int kind) {
	const Iface* f = cs2_interface(interfaceId);
	for (int i = 0; f && i < f->count; i++)
		for (int k = 0; k < IFACE_MAX_OTHERS && f->components[i].type != 255; k++) if (f->components[i].others[k].kind == kind) return 1;
	return 0;
}

int cs2_run_other(int interfaceId, int kind) {
	Iface* f = cs2_interface(interfaceId);
	int result = 0;
	for (int i = 0; f && i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (c->type == 255) continue;
		for (int k = 0; k < IFACE_MAX_OTHERS; k++) {
			if (c->others[k].kind != kind) continue;
			int rc = run(c->others[k].args, c->others[k].count, c->others[k].strings, c->id);
			if (rc != 0) result = rc;
			break;
		}
	}
	return result;
}

int cs2_call_int(const int32_t* args, int count, int* out) {
	if (!cache || count < 1) return -1;
	int rc = run(args, count, NULL, -1);
	*out = lastReturn;
	return rc;
}

int cs2_run_load(int interfaceId) {
	Iface* f = cs2_interface(interfaceId);
	if (!f) return -1;
	int result = 0;
	for (int i = 0; i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (c->type == 255 || !c->onLoad) continue;
		int rc = run(c->onLoad, c->onLoadCount, c->onLoadStrings, c->id);
		if (rc != 0) result = rc;
	}
	return result;
}

int cs2_run_timers(int interfaceId) {
	Iface* f = cs2_interface(interfaceId);
	int ran = 0;
	for (int i = 0; f && i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (c->type == 255 || !c->onTimer) continue;
		run(c->onTimer, c->onTimerCount, c->onTimerStrings, c->id);
		ran = 1;
	}
	int32_t (*todo)[2] = NULL;
	int count = 0, n = 0;
	for (Created* c = created; c; c = c->next) if ((int)((uint32_t)c->parent >> 16) == interfaceId && c->component.onTimer) count++;
	if (count == 0 || (todo = malloc(sizeof(*todo) * (size_t)count)) == NULL) return ran;
	for (Created* c = created; c; c = c->next) {
		if ((int)((uint32_t)c->parent >> 16) != interfaceId || !c->component.onTimer) continue;
		todo[n][0] = c->parent;
		todo[n++][1] = c->child;
	}
	for (int i = 0; i < count; i++) {
		IfaceComponent* c = created_component(todo[i][0], todo[i][1]);
		if (!c || !c->onTimer) continue;
		runChild = c->child;
		run(c->onTimer, c->onTimerCount, c->onTimerStrings, c->id);
		runChild = -1;
	}
	free(todo);
	return 1;
}

static int watches(const int32_t* triggers, int triggerCount, const int* changed, int count) {
	if (triggerCount == 0) return count > 0;
	for (int i = 0; i < count; i++) {
		if (changed[i] == -1) return 1;
		for (int k = 0; k < triggerCount; k++) if (triggers[k] == changed[i]) return 1;
	}
	return 0;
}

int cs2_run_created_changes(int interfaceId, const int* changedVarps, int varpCount, const int* invs, int invCount, const int* stats, int statCount) {
	int result = 0;
	// Any of these can add or remove components, so the ones to run are found first.
	int32_t (*todo)[2] = NULL;
	int count = 0;
	for (Created* c = created; c; c = c->next) if ((int)((uint32_t)c->parent >> 16) == interfaceId) count++;
	if (count == 0 || (todo = malloc(sizeof(*todo) * (size_t)count)) == NULL) return 0;
	int n = count;
	for (Created* c = created; c; c = c->next) {
		if ((int)((uint32_t)c->parent >> 16) != interfaceId) continue;
		todo[--n][0] = c->parent;
		todo[n][1] = c->child;
	}
	for (int i = 0; i < count; i++) {
		for (int kind = 0; kind < 3; kind++) {
			IfaceComponent* c = created_component(todo[i][0], todo[i][1]);
			if (!c) break;
			int32_t* args = kind == 0 ? c->onVarpChange : kind == 1 ? c->onInvChange : c->onStatChange;
			const int32_t* triggers = kind == 0 ? c->varpTriggers : kind == 1 ? c->invTriggers : c->statTriggers;
			int triggerCount = kind == 0 ? c->varpTriggerCount : kind == 1 ? c->invTriggerCount : c->statTriggerCount;
			if (!args || !watches(triggers, triggerCount, kind == 0 ? changedVarps : kind == 1 ? invs : stats, kind == 0 ? varpCount : kind == 1 ? invCount : statCount)) continue;
			runChild = c->child;
			int rc = run(args, kind == 0 ? c->onVarpChangeCount : kind == 1 ? c->onInvChangeCount : c->onStatChangeCount, kind == 0 ? c->onVarpStrings : kind == 1 ? c->onInvStrings : c->onStatStrings, c->id);
			runChild = -1;
			if (rc != 0) result = rc;
		}
	}
	free(todo);
	return result;
}

int cs2_run_varp_changes(int interfaceId, const int* changed, int count) {
	Iface* f = cs2_interface(interfaceId);
	if (!f) return -1;
	int result = 0;
	for (int i = 0; i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (c->type == 255 || !c->onVarpChange || !watches(c->varpTriggers, c->varpTriggerCount, changed, count)) continue;
		int rc = run(c->onVarpChange, c->onVarpChangeCount, c->onVarpStrings, c->id);
		if (rc != 0) result = rc;
	}
	return result;
}

int cs2_run_stat_changes(int interfaceId, const int* changed, int count) {
	Iface* f = cs2_interface(interfaceId);
	if (!f) return -1;
	int result = 0;
	for (int i = 0; i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (c->type == 255 || !c->onStatChange || !watches(c->statTriggers, c->statTriggerCount, changed, count)) continue;
		int rc = run(c->onStatChange, c->onStatChangeCount, c->onStatStrings, c->id);
		if (rc != 0) result = rc;
	}
	return result;
}

int cs2_run_inv_changes(int interfaceId, const int* changed, int count) {
	Iface* f = cs2_interface(interfaceId);
	if (!f) return -1;
	int result = 0;
	for (int i = 0; i < f->count; i++) {
		IfaceComponent* c = &f->components[i];
		if (c->type == 255 || !c->onInvChange || !watches(c->invTriggers, c->invTriggerCount, changed, count)) continue;
		int rc = run(c->onInvChange, c->onInvChangeCount, c->onInvStrings, c->id);
		if (rc != 0) result = rc;
	}
	return result;
}

int cs2_run_stat_change(int interfaceId, int changed) {
	return cs2_run_stat_changes(interfaceId, &changed, 1);
}

int cs2_run_varp_change(int interfaceId, int changed) {
	return cs2_run_varp_changes(interfaceId, &changed, 1);
}
