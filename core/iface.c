#include "iface.h"

#include <stdlib.h>
#include <string.h>

#define ARCHIVE_INTERFACES 3

typedef struct {
	const uint8_t* data;
	size_t size, pos;
} Buf;

static int g1(Buf* b) { return b->pos < b->size ? b->data[b->pos++] : (b->pos++, 0); }
static int g1b(Buf* b) { return (int8_t)g1(b); }
static int g2(Buf* b) { int a = g1(b); return a << 8 | g1(b); }
static int g2b(Buf* b) { return (int16_t)g2(b); }
static int g3(Buf* b) { int a = g2(b); return a << 8 | g1(b); }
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

static void free_texts(char** texts, int count) {
	if (!texts) return;
	for (int i = 0; i < count; i++) free(texts[i]);
	free(texts);
}

static void skip_str(Buf* b) {
	while (b->pos < b->size && b->data[b->pos] != 0) b->pos++;
	b->pos++;
}

static void decode_if1(IfaceComponent* c, Buf* b) {
	c->type = (uint8_t)g1(b);
	c->buttonType = (uint8_t)g1(b);
	c->clientCode = g2(b);
	c->x = g2b(b);
	c->y = g2b(b);
	c->width = g2(b);
	c->height = g2(b);
	c->alpha = (uint8_t)g1(b);
	c->parent = g2(b);
	c->parent = c->parent == 65535 ? -1 : c->parent + (int)((uint32_t)c->id & 0xFFFF0000u);
	g2(b); // hover layer
	int comparisons = g1(b);
	c->testVarp = -1;
	if (comparisons) {
		c->testKinds = malloc((size_t)comparisons);
		c->testValues = malloc(sizeof(int32_t) * (size_t)comparisons);
		c->testCount = comparisons;
	}
	for (int i = 0; i < comparisons; i++) {
		int kind = g1(b), value = g2(b);
		c->testKinds[i] = (uint8_t)kind;
		c->testValues[i] = value;
		if (i == 0) {
			c->testKind = (int8_t)kind;
			c->testValue = value;
		}
	}
	int scripts = g1(b);
	if (scripts) c->formulas = calloc((size_t)scripts, sizeof(int32_t*));
	c->formulaCount = scripts;
	for (int i = 0; i < scripts; i++) {
		int length = g2(b);
		c->formulas[i] = malloc(sizeof(int32_t) * (size_t)(length + 1));
		c->formulas[i][0] = length;
		for (int k = 0; k < length; k++) {
			int word = g2(b);
			c->formulas[i][k + 1] = word == 65535 ? -1 : word;
			if (i == 0 && k == 0 && word != 5) c->testKind = 0;
			if (i == 0 && k == 1) c->testVarp = word;
		}
	}
	if (c->type == COMP_LAYER) {
		c->scrollMaxV = g2(b);
		c->hidden = g1(b) == 1;
	}
	if (c->type == 1) {
		g2(b);
		g1(b);
	}
	uint32_t events = 0;
	if (c->type == COMP_INVENTORY) {
		if (g1(b) == 1) events |= 0x10000000u;
		if (g1(b) == 1) events |= 0x40000000u;
		if (g1(b) == 1) events |= 0x80000000u;
		if (g1(b) == 1) events |= 0x20000000u;
		c->marginX = g1(b);
		c->marginY = g1(b);
		c->slotPlaces = calloc(40, sizeof(int16_t));
		c->slotSprites = malloc(sizeof(int32_t) * 20);
		for (int i = 0; i < 20; i++) {
			c->slotSprites[i] = -1;
			if (g1(b) != 1) continue;
			c->slotPlaces[i * 2] = (int16_t)g2b(b);
			c->slotPlaces[i * 2 + 1] = (int16_t)g2b(b);
			c->slotSprites[i] = g4(b);
		}
		for (int i = 0; i < 5; i++) {
			if (b->pos < b->size && b->data[b->pos] != 0) events |= 1u << (i + 23);
			c->ops[i] = gstr(b);
		}
		c->opCount = 5;
	}
	if (c->type == COMP_RECT) c->filled = g1(b) == 1;
	if (c->type == COMP_TEXT || c->type == 1) {
		c->halign = (uint8_t)g1(b);
		c->valign = (uint8_t)g1(b);
		c->vpadding = (uint8_t)g1(b);
		c->font = g2(b);
		if (c->font == 65535) c->font = -1;
		c->shadowed = g1(b) == 1;
	}
	if (c->type == COMP_TEXT) {
		c->text = gstr(b);
		c->activeText = gstr(b);
	}
	if (c->type == 1 || c->type == COMP_RECT || c->type == COMP_TEXT) c->colour = g4(b);
	if (c->type == COMP_RECT || c->type == COMP_TEXT) {
		c->activeColour = g4(b);
		b->pos += 8; // the colours while pointed at
	}
	if (c->type == COMP_SPRITE) {
		c->spriteId = g4(b);
		c->activeSpriteId = g4(b);
	}
	if (c->type == COMP_MODEL) {
		c->modelKind = MODEL_PLAIN;
		c->modelId = g2(b);
		if (c->modelId == 65535) c->modelId = -1;
		c->activeModelId = g2(b);
		if (c->activeModelId == 65535) c->activeModelId = -1;
		c->modelSeq = g2(b);
		if (c->modelSeq == 65535) c->modelSeq = -1;
		c->activeModelSeq = g2(b);
		if (c->activeModelSeq == 65535) c->activeModelSeq = -1;
		c->modelZoom = g2(b);
		c->modelPitch = g2(b);
		c->modelYaw = g2(b);
	}
	if (c->type == COMP_INV_TEXT) {
		g1(b);
		c->font = g2(b);
		if (c->font == 65535) c->font = -1;
		c->shadowed = g1(b) == 1;
		c->colour = g4(b);
		c->marginX = g2b(b);
		c->marginY = g2b(b);
		if (g1(b) == 1) events |= 0x40000000u;
		for (int i = 0; i < 5; i++) {
			if (b->pos < b->size && b->data[b->pos] != 0) events |= 1u << (i + 23);
			skip_str(b);
		}
	}
	if (c->type == COMP_TOOLTIP) c->text = gstr(b);
	if (c->buttonType == BUTTON_TARGET || c->type == COMP_INVENTORY) {
		skip_str(b);
		skip_str(b);
		events |= (uint32_t)(g2(b) & 0x3F) << 11;
	}
	if (c->buttonType == BUTTON_OK || c->buttonType == BUTTON_TOGGLE || c->buttonType == BUTTON_SELECT || c->buttonType == BUTTON_CONTINUE) {
		c->option = gstr(b);
		if (c->option && !c->option[0]) {
			free(c->option);
			const char* fallback = c->buttonType == BUTTON_OK ? "Ok" : c->buttonType == BUTTON_CONTINUE ? "Continue" : "Select";
			c->option = malloc(strlen(fallback) + 1);
			if (c->option) strcpy(c->option, fallback);
		}
	}
	if (c->buttonType == BUTTON_OK || c->buttonType == BUTTON_TOGGLE || c->buttonType == BUTTON_SELECT) events |= 0x400000;
	if (c->buttonType == BUTTON_CONTINUE) events |= 1;
	c->events = events;
}

// Stops after the options. What follows is scripts, which are not used yet.
static void decode_if3(IfaceComponent* c, Buf* b) {
	c->if3 = 1;
	b->pos++;
	int type = g1(b);
	if (type & 0x80) {
		type &= 0x7F;
		skip_str(b);
	}
	c->type = (uint8_t)type;
	c->clientCode = g2(b);
	c->x = g2b(b);
	c->y = g2b(b);
	c->width = g2(b);
	c->height = g2(b);
	int dynamicWidth = g1b(b), dynamicHeight = g1b(b);
	c->dynamicWidth = (int8_t)dynamicWidth;
	c->dynamicHeight = (int8_t)dynamicHeight;
	c->xMode = (int8_t)g1b(b);
	c->yMode = (int8_t)g1b(b);
	c->parent = g2(b);
	c->parent = c->parent == 65535 ? -1 : (int)((uint32_t)c->id & 0xFFFF0000u) + c->parent;
	c->hidden = g1(b) == 1;
	if (c->type == COMP_LAYER) {
		c->scrollMaxH = g2(b);
		c->scrollMaxV = g2(b);
		c->blocksPress = g1(b) == 1;
	}
	if (c->type == COMP_SPRITE) {
		c->spriteId = g4(b);
		c->angle = g2(b);
		int flags = g1(b);
		c->tiled = flags & 1;
		c->spriteAlpha = (flags & 2) != 0;
		c->alpha = (uint8_t)g1(b);
		c->outline = (uint8_t)g1(b);
		c->shadowColour = g4(b);
		c->flipV = g1(b) == 1;
		c->flipH = g1(b) == 1;
	}
	if (c->type == COMP_MODEL) {
		c->modelId = g2(b);
		if (c->modelId == 65535) c->modelId = -1;
		c->modelKind = MODEL_PLAIN;
		c->modelOriginX = g2b(b);
		c->modelOriginY = g2b(b);
		c->modelPitch = g2(b);
		c->modelYaw = g2(b);
		c->modelRoll = g2(b);
		c->modelZoom = g2(b);
		c->modelSeq = g2(b);
		if (c->modelSeq == 65535) c->modelSeq = -1;
		c->modelFlat = g1(b) == 1;
		b->pos += 2 + 2 + 1; // two for the original's 3D card, and see-through
		if (dynamicWidth != 0) c->modelViewW = g2(b);
		if (dynamicHeight != 0) c->modelViewH = g2(b);
	}
	if (c->type == COMP_TEXT) {
		c->font = g2(b);
		if (c->font == 65535) c->font = -1;
		c->text = gstr(b);
		c->vpadding = (uint8_t)g1(b);
		c->halign = (uint8_t)g1(b);
		c->valign = (uint8_t)g1(b);
		c->shadowed = g1(b) == 1;
		c->colour = g4(b);
	}
	if (c->type == COMP_RECT) {
		c->colour = g4(b);
		c->filled = g1(b) == 1;
		c->alpha = (uint8_t)g1(b);
	}
	if (c->type == COMP_LINE) {
		c->lineWidth = (uint8_t)g1(b);
		c->colour = g4(b);
		c->lineFlipped = g1(b) == 1;
	}
	c->events = (uint32_t)g3(b);
	int keys = g1(b);
	while (keys != 0) {
		g1(b);
		g1(b);
		g1(b);
		keys = g1(b);
	}
	c->option = gstr(b);
	int opFlags = g1(b);
	c->opCount = opFlags & 0xF;
	for (int i = 0; i < c->opCount; i++) {
		char* op = gstr(b);
		if (i < IFACE_MAX_OPS) c->ops[i] = op;
		else free(op);
	}
	int dragOps = opFlags >> 4;
	if (c->opCount > IFACE_MAX_OPS) c->opCount = IFACE_MAX_OPS;
	if (dragOps > 0) {
		g1(b);
		g2(b);
	}
	if (dragOps > 1) {
		g1(b);
		g2(b);
	}
	g1(b);
	g1(b);
	g1(b);
	skip_str(b);
	if (c->events >> 11 & 0x7F) {
		g2(b);
		g2(b);
		g2(b);
	}
	for (int handler = 0; handler < 20; handler++) {
		int count = g1(b);
		int32_t* args = count ? malloc(sizeof(int32_t) * (size_t)count) : NULL;
		char** texts = count ? calloc((size_t)count, sizeof(char*)) : NULL;
		for (int i = 0; i < count; i++) {
			int kind = g1(b), value = IFACE_STRING_ARG;
			if (kind == 0) value = g4(b);
			else if (kind == 1) {
				char* text = gstr(b);
				if (texts) texts[i] = text;
				else free(text);
			}
			if (args) args[i] = value;
		}
		if (handler == 0) {
			c->onLoad = args;
			c->onLoadCount = count;
			c->onLoadStrings = texts;
		} else if (handler == 5) {
			c->onVarpChange = args;
			c->onVarpChangeCount = count;
			c->onVarpStrings = texts;
		} else {
			if (handler == 6) {
				c->onInvChange = args;
				c->onInvChangeCount = count;
				c->onInvStrings = texts;
			} else if (handler == 7) {
				c->onStatChange = args;
				c->onStatChangeCount = count;
				c->onStatStrings = texts;
			} else if (handler == 8) {
				c->onTimer = args;
				c->onTimerCount = count;
				c->onTimerStrings = texts;
			} else if (handler == 9) {
				c->onOp = args;
				c->onOpCount = count;
				c->onOpStrings = texts;
			} else if (handler == 11) {
				c->onPress = args;
				c->onPressCount = count;
				c->onPressStrings = texts;
			} else if ((handler == 13 || handler == 14 || handler == 18) && args) {
				int at = 0; // there is a place for each of the three
				while (c->others[at].kind) at++;
				c->others[at].kind = handler == 13 ? WATCH_RELEASE : handler == 14 ? WATCH_HOLD : WATCH_VARCS;
				c->others[at].args = args;
				c->others[at].count = count;
				c->others[at].strings = texts;
			} else {
				free(args);
				free_texts(texts, count);
			}
		}
	}
	int triggers = g1(b);
	if (triggers) c->varpTriggers = malloc(sizeof(int32_t) * (size_t)triggers);
	c->varpTriggerCount = triggers;
	for (int i = 0; i < triggers; i++) c->varpTriggers[i] = g4(b);
	triggers = g1(b);
	if (triggers) c->invTriggers = malloc(sizeof(int32_t) * (size_t)triggers);
	c->invTriggerCount = triggers;
	for (int i = 0; i < triggers; i++) c->invTriggers[i] = g4(b);
	triggers = g1(b);
	if (triggers) c->statTriggers = malloc(sizeof(int32_t) * (size_t)triggers);
	c->statTriggerCount = triggers;
	for (int i = 0; i < triggers; i++) c->statTriggers[i] = g4(b);
}

int iface_load(Js5Cache* cache, int id, Iface* out) {
	memset(out, 0, sizeof(*out));
	out->id = id;
	if (js5_load_index(cache, ARCHIVE_INTERFACES) != 0) return -1;
	const Js5Index* index = &cache->index[ARCHIVE_INTERFACES];
	if (id < 0 || (uint32_t)id >= index->capacity || !index->groups[id].present) return -2;
	const Js5Group* g = &index->groups[id];
	Js5Buffer group = {0, 0};
	if (js5_read_group(cache, ARCHIVE_INTERFACES, (uint32_t)id, NULL, &group) != 0) return -3;
	int capacity = 0;
	for (uint32_t i = 0; i < g->size; i++) {
		int file = g->fileIds ? (int)g->fileIds[i] : (int)i;
		if (file + 1 > capacity) capacity = file + 1;
	}
	out->components = calloc((size_t)capacity + 1, sizeof(IfaceComponent));
	if (!out->components) {
		free(group.data);
		return -4;
	}
	out->count = capacity;
	for (int i = 0; i < capacity; i++) out->components[i].type = 255;
	for (uint32_t i = 0; i < g->size; i++) {
		uint32_t file = g->fileIds ? g->fileIds[i] : i;
		Js5Buffer data = {0, 0};
		if (js5_group_file(index, (uint32_t)id, &group, file, &data) != 0) continue;
		IfaceComponent* c = &out->components[file];
		memset(c, 0, sizeof(*c));
		c->id = (int)((uint32_t)id << 16 | file);
		c->font = c->spriteId = c->activeSpriteId = c->child = c->modelSeq = c->activeModelSeq = -1;
		Buf b = {data.data, data.size, 0};
		if (data.size > 0 && data.data[0] == 255) decode_if3(c, &b);
		else decode_if1(c, &b);
		free(data.data);
	}
	free(group.data);
	return 0;
}

void iface_free_component(IfaceComponent* c) {
	free(c->text);
	free(c->activeText);
	free(c->option);
	for (int k = 0; k < IFACE_MAX_OPS; k++) free(c->ops[k]);
	free_texts(c->onLoadStrings, c->onLoadCount);
	free_texts(c->onVarpStrings, c->onVarpChangeCount);
	free_texts(c->onInvStrings, c->onInvChangeCount);
	free_texts(c->onStatStrings, c->onStatChangeCount);
	free_texts(c->onOpStrings, c->onOpCount);
	free_texts(c->onTimerStrings, c->onTimerCount);
	free_texts(c->onPressStrings, c->onPressCount);
	free(c->onPress);
	free(c->onTimer);
	free(c->onLoad);
	free(c->onVarpChange);
	free(c->varpTriggers);
	free(c->onInvChange);
	free(c->invTriggers);
	free(c->onStatChange);
	free(c->statTriggers);
	for (int i = 0; i < IFACE_MAX_OTHERS; i++) {
		free_texts(c->others[i].strings, c->others[i].count);
		free(c->others[i].args);
	}
	free(c->onOp);
	free(c->slotPlaces);
	free(c->slotSprites);
	free(c->testKinds);
	free(c->testValues);
	for (int i = 0; i < c->formulaCount; i++) free(c->formulas[i]);
	free(c->formulas);
}

void iface_free(Iface* iface) {
	for (int i = 0; i < iface->count; i++) iface_free_component(&iface->components[i]);
	free(iface->components);
	iface->components = NULL;
	iface->count = 0;
}
