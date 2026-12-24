// Interface definitions from the cache, ported from the revision 530 client's Component decoder.
#ifndef IFACE_H
#define IFACE_H

#include "js5.h"

enum { COMP_LAYER = 0, COMP_INVENTORY = 2, COMP_RECT = 3, COMP_TEXT = 4, COMP_SPRITE = 5, COMP_MODEL = 6, COMP_INV_TEXT = 7, COMP_TOOLTIP = 8, COMP_LINE = 9 };
enum { BUTTON_NONE = 0, BUTTON_OK = 1, BUTTON_TARGET = 2, BUTTON_CLOSE = 3, BUTTON_TOGGLE = 4, BUTTON_SELECT = 5, BUTTON_CONTINUE = 6 };

#define IFACE_MAX_OPS 10
#define IFACE_MAX_OTHERS 3
enum { WATCH_FRIENDS = 1420, WATCH_CLAN = 1421, WATCH_OFFERS = 1425, WATCH_VARCS = 1428, WATCH_HOLD = 1401, WATCH_RELEASE = 1402 };
enum { MODEL_PLAIN = 1, MODEL_NPC_HEAD = 2, MODEL_SELF_HEAD = 3, MODEL_ITEM = 4, MODEL_PLAYER = 5, MODEL_NPC = 6 };

#define IFACE_STRING_ARG 0x7FFFFFFE // stands in for a text argument in event data

typedef struct {
	int id; // interface << 16 | component
	uint8_t if3, type, buttonType, hidden, filled, shadowed, halign, valign, vpadding;
	int clientCode, x, y, width, height, parent; // parent is -1 for none
	int8_t dynamicWidth, dynamicHeight; // how width and height relate to the parent
	int8_t xMode, yMode; // how the position relates to the parent. The original has these two names swapped
	int child; // which of its parent's made components this is, or -1 for one from the cache
	int itemPlusOne, itemAmount; // an item a script put here, one more than its id so that 0 means none
	int scrollX, scrollY, scrollMaxH, scrollMaxV;
	int font, colour, spriteId, modelId;
	uint32_t events; // what pressing it does: bit 0 continues a dialogue, bits 1 to 10 enable ops
	char* text;
	char* option;
	char* ops[IFACE_MAX_OPS];
	int opCount;
	int32_t* onLoad;        // script id then its number arguments, NULL if none
	int onLoadCount;
	int32_t* onVarpChange;  // the same, run when a watched variable changes
	int onVarpChangeCount;
	int32_t* varpTriggers;  // the variables watched
	int varpTriggerCount;
	char** onLoadStrings;   // text arguments, at the same places, or NULL
	char** onVarpStrings;
	char** onInvStrings;
	char** onStatStrings;
	int32_t* onInvChange;   // the same, run when a watched container changes
	int onInvChangeCount;
	int32_t* invTriggers;
	int invTriggerCount;
	int32_t* onStatChange;  // the same, run when a watched skill changes
	int onStatChangeCount;
	int32_t* statTriggers;  // the skills watched
	int statTriggerCount;
	struct {                // the same, for things few screens watch. kind is the instruction that sets it
		int kind, count;
		int32_t* args;
		char** strings;
	} others[IFACE_MAX_OTHERS];
	int32_t* onOp;          // the same, run when an option is chosen
	int onOpCount;
	char** onOpStrings;
	int32_t* onTimer;       // the same, run 50 times a second
	int onTimerCount;
	char** onTimerStrings;
	int32_t* onPress;       // the same, run as it is pressed and told where
	int onPressCount;
	char** onPressStrings;

	// How it looks.
	uint8_t alpha, tiled, flipV, flipH, outline, lineFlipped, lineWidth, spriteAlpha, blocksPress, modelKind, modelFlat, hideAmount;
	int shadowColour, angle;
	int modelSeq, activeModelSeq; // the animation a model plays, or -1
	int seqFrame, seqCycle; // how far into it the model is
	int activeColour, activeSpriteId, activeModelId; // shown instead while the test below passes
	char* activeText;
	int aspectW, aspectH;
	int modelX, modelY, modelZ, modelPitch, modelYaw, modelRoll, modelZoom, modelOriginX, modelOriginY, modelViewW, modelViewH;
	int marginX, marginY;   // between the slots of an old container
	int16_t* slotPlaces;    // for its first 20 slots, how far each is moved
	int32_t* slotSprites;   // and what an empty one shows

	// Old interfaces work out numbers and conditions with little scripts of their own.
	uint8_t* testKinds;
	int32_t* testValues;
	int testCount;
	int32_t** formulas;     // each starts with its length
	int formulaCount;
	// Old interfaces test a variable to light a button. Only the simple form buttons use is kept.
	int8_t testKind;        // how to compare, 0 for no test
	int testValue, testVarp; // testVarp is -1 if the test is not on a variable
} IfaceComponent;

typedef struct {
	int id, count;
	IfaceComponent* components; // indexed by component number; type 255 marks a missing one
} Iface;

// Returns 0 on success.
int iface_load(Js5Cache* cache, int id, Iface* out);
void iface_free(Iface* iface);

// Frees what a single component owns, but not the component.
void iface_free_component(IfaceComponent* c);

#endif
