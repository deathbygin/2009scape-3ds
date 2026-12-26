// The client's interface script engine, ported from ScriptRunner. Scripts here work out what a screen contains:
// text, colours, what is hidden and where things sit. Drawing is done elsewhere, from what they leave behind. An instruction that is not ported stops the script and is reported, never skipped silently.
#ifndef CS2_H
#define CS2_H

#include "iface.h"
#include "model.h"

#define CS2_MAX_VARPS 4000

// varps is the game's variable table, kept by the caller.
void cs2_init(Js5Cache* cache, int32_t* varps);

// Finds a component by its interface << 16 | number id, loading the interface if needed. NULL if there is none.
IfaceComponent* cs2_component(int id);
Iface* cs2_interface(int id);

// For one that has been read elsewhere: whether it is still needed, and to hand it over. That fails when it is there already
// or there is no place for it, and then it stays the caller's.
int cs2_has_interface(int id);
int cs2_give_interface(const Iface* f);

// Runs a script from a component's event data: the script id followed by its arguments.
// Returns 0 on success, or a negative instruction number if it stopped on one that is not ported.
int cs2_run(const int32_t* args, int count, int sourceId);

// The same for a script that answers with a number, which goes in out.
int cs2_call_int(const int32_t* args, int count, int* out);

// Runs every load script of an interface, as InterfaceList.runOnLoadScripts does.
int cs2_run_load(int interfaceId);

// Runs the scripts that watch variables. changed is the variable, or -1 to run them all.
int cs2_run_varp_change(int interfaceId, int changed);

// The same for several at once, running each script no more than once, as the client does.
// A script watching nothing in particular runs for any change. An id of -1 means everything changed.
int cs2_run_varp_changes(int interfaceId, const int* changed, int count);
int cs2_run_stat_changes(int interfaceId, const int* changed, int count);

// Runs the scripts that watch skills. changed is the skill, or -1 to run them all.
int cs2_run_stat_change(int interfaceId, int changed);

// Where scripts read skills from. base gives a skill's level before boosts.
void cs2_set_stats(const int* levels, const int* experience, int (*base)(int skill));

// What scripts ask about the game. members points at whether this is a members world.
void cs2_set_game(int (*invTotal)(int inv, int item), int (*objMembers)(int item), const int* members);

// Where scripts read item names from.
void cs2_set_item_names(const char* (*name)(int item));

// Item definitions, and a container's item or amount in a slot, for scripts that build item lists.
void cs2_set_items(const ObjDef* (*item)(int id), int (*slot)(int inv, int slot, int amount));

// Puts an item on a component, turned the way the item says.
void cs2_set_item(IfaceComponent* c, int item, int amount, int hideAmount);

// The same as cs2_run, with text arguments at the places marked IFACE_STRING_ARG.
int cs2_run_text(const int32_t* args, int count, char** strings, int sourceId);

// Runs what an option does on this side, if anything. op counts from 1.
int cs2_run_op(IfaceComponent* c, int op);

// Runs what pressing it does by itself, if anything. x and y are from its corner.
int cs2_run_press(IfaceComponent* c, int x, int y);

// Runs the scripts that run 50 times a second. Returns whether there were any.
int cs2_run_timers(int interfaceId);

// Runs what watches friends, the clan chat or Grand Exchange offers.
int cs2_run_other(int interfaceId, int kind);

// Answers questions about friends, the clan and offers, by instruction number. The answer is a number, or text put in
// out, which starts empty. Returns whether the question was understood.
void cs2_set_answers(int (*answer)(int op, int value, const char* text, int* number, char* out, size_t size));

// Changes how the player looks on this side, as choosing a new look does: 403 a body part, 404 a colour, 410 whether female.
// Sound. kind is a CS2_SOUND_ below. For the settings, a value of -1 asks for it and any other sets it.
enum { CS2_SOUND_EFFECT, CS2_SOUND_SONG, CS2_SOUND_JINGLE, CS2_SOUND_EFFECT_VOLUME, CS2_SOUND_MUSIC_VOLUME, CS2_SOUND_AREA_VOLUME, CS2_SOUND_STEREO };
void cs2_set_sound(int (*sound)(int kind, int value, int loops, int delay));

void cs2_set_look_change(void (*change)(int op, int which, int value));

// Drops an interface and what scripts made in it, so that it is read again when next wanted.
void cs2_forget(int interfaceId);

// Runs the watchers of components that scripts made. The counts and lists are as for the ones below.
int cs2_run_created_changes(int interfaceId, const int* varps, int varpCount, const int* invs, int invCount, const int* stats, int statCount);

// An enum's number for a key.
int cs2_enum_int(int id, int key);

// Goes through an enum of texts in order. Returns 0 past the end.
int cs2_enum_text(int id, int at, int* key, const char** text);

// How to count the lines text takes in a font.
void cs2_set_text_measure(int (*lines)(const char* text, int width, int font));

// The widest line of text once wrapped to a width.
void cs2_set_text_width(int (*widest)(const char* text, int width, int font));

// A component's size once its parent has been taken into account.
int cs2_width(const IfaceComponent* c);
int cs2_height(const IfaceComponent* c);

// Runs the scripts that watch containers. An id of -1 means all of them changed.
int cs2_run_inv_changes(int interfaceId, const int* changed, int count);

// A component a script made, or NULL if it has not made that one.
IfaceComponent* cs2_created(int parent, int child);

// How many a script made under a parent.
int cs2_created_count(int parent);

// Every component a script made under a parent, oldest first. Returns how many, up to max.
int cs2_created_list(int parent, IfaceComponent** out, int* children, int max);

// Reads and writes a varbit, which is part of a variable.
int cs2_get_varbit(int id);
int cs2_varbit_in(int id, const int32_t* values); // from a copy of the variables, on any thread
int cs2_set_varbit(int id, int value); // returns the variable it is part of, or -1

// The variables only scripts know, which the server can set too. The version counts the changes of their numbers.
void cs2_set_varc(int id, int value);
void cs2_set_varc_text(int id, const char* text);
const char* cs2_get_varc_text(int id);
long cs2_varc_version(void);

// Whether anything in an interface is run by cs2_run_other for this kind.
int cs2_has_other(int interfaceId, int kind);

// What scripts do about chat: the filters are three numbers in order, and a report is a name, a rule and whether to mute.
typedef struct {
	void (*filters)(int* values, int set);
	void (*report)(const char* name, int rule, int mute);
	void (*close)(void); // closes the window in the middle
} Cs2Chat;
void cs2_set_chat(const Cs2Chat* chat);

// The graphics options, numbered as the original does from 1. value is -1 to only ask.
void cs2_set_settings(int (*setting)(int which, int value));

// Makes the player do an animation on this side only, or stop with -1.
void cs2_set_pose(void (*pose)(int seq, int delay));

// Is given each line that scripts write in the chat box.
void cs2_set_say(void (*say)(const char* text));

// Runs what a component does as it is let go or held, with WATCH_RELEASE or WATCH_HOLD. Returns 1 if there was anything.
int cs2_run_touch(IfaceComponent* c, int kind, int x, int y);

long cs2_instructions(void); // how many have run, for timing

#endif
