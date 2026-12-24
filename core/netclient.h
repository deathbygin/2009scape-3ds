// Game connection: login, packet framing, player position and walking.
// Plain BSD sockets, so it runs on PC and 3DS. The caller starts the socket service.
#ifndef NETCLIENT_H
#define NETCLIENT_H

#include <stddef.h>
#include <stdint.h>

#include "js5.h"

#define NET_MAX_REGIONS 32
#define NET_BUFFER_SIZE 65536

enum { NET_HEAD_NONE, NET_HEAD_NPC, NET_HEAD_PLAYER };
enum { NET_CHANGE_DELETE, NET_CHANGE_ADD, NET_CHANGE_RESET, NET_CHANGE_ANIM };
#define NET_SILENCE_MS 15000
#define NET_MAX_CHANGES 2048 // a new area's changes wait here while its map is built

// An object change from the server. For a reset, x and y are the corner of the chunk.
typedef struct {
	uint8_t kind, x, y, plane, shape, rotation;
	int id;
} NetLocChange;

#define NET_MAX_NPCS 256
#define NET_NO_SEQ (-2)
#define NET_MAX_PLAYERS 256
#define NET_MAX_EFFECTS 64
#define NET_SELF_ID 2047 // where the local player's look is kept
#define NET_PLAYER_OPTIONS 8
#define NET_MAX_SUBS 64
#define NET_MAX_TEXTS 512 // a quest journal alone sets 311
#define NET_MAX_VARPS 4000
#define NET_MAX_FRIENDS 200
#define NET_MAX_CLAN 100
#define NET_CHAT_LINES 100
#define NET_CHAT_TEXT 104

enum { NET_CHAT_GAME, NET_CHAT_PUBLIC, NET_CHAT_FROM, NET_CHAT_TO, NET_CHAT_CLAN, NET_CHAT_TRADE, NET_CHAT_DUEL, NET_CHAT_LOGIN, NET_CHAT_CLAN_WAR };
#define NET_MAX_IGNORES 100
#define NET_CHANGE_RING 32 // recent variables and skills that changed, as the client keeps them
#define NET_MAX_HIDES 128
#define NET_TEXT_SIZE 200
#define NET_MAX_GROUND 512
#define NET_MAX_INVS 64
#define NET_KEPT_INVS 600 // the server numbers the throwaway containers it fills screens with from here
#define NET_MAX_ACCESS 64
#define NET_SCRIPT_TEXT 0x7FFFFFFE // stands in for a text argument, the same as IFACE_STRING_ARG
#define NET_MAX_SCRIPTS 48 // smithing alone sends 29 before its screen opens
#define NET_INV_SIZE 512

// An item lying on a scene tile.
typedef struct {
	uint8_t x, y, plane;
	int id, amount;
} NetGround;

// A container of items, such as the bag. An empty slot has item -1.
typedef struct {
	int id, hash, count, room;
	int32_t *items, *amounts;
	long used; // to find the one unused for longest
} NetInv;

// A model or item the server has put on a component. These stay until replaced, because the server often sends
// them just before it opens the interface, so opening one must not clear them.
enum { NET_PICTURE_MODEL = 1, NET_PICTURE_ITEM = 2 };
#define NET_MAX_PICTURES 64
#define NET_OFFERS 6
typedef struct {
	int id, kind, value, amount;
	int zoom, pitch, yaw;
	int seqPlusOne; // an animation to play, one more than its id, or 0 if none was named
	long version;
} NetPicture;

// An interface the server has opened inside another. parent is interface << 16 | component.
typedef struct {
	int parent, id, walkable;
	long opened; // in the order of scripts, below
} NetSub;

// What may be pressed on a component, or on some of the ones a script made in it. from and to are -1 for itself.
typedef struct {
	int id, from, to;
	uint32_t events;
} NetAccess;

// A script the server asked to run.
typedef struct {
	int id, count;
	int32_t args[24];      // the script and what it is given, with IFACE_STRING_ARG for text
	uint8_t textAt[24];    // where each text starts
	char text[160];
	long order, ms;
} NetScript;

typedef struct {
	int id;
	char text[NET_TEXT_SIZE];
	long version; // the interface version that set it, here and below
} NetText;

typedef struct {
	int id, hidden;
	long version;
} NetHide;

// A component the server has moved to another place in its parent.
#define NET_MAX_PLACES 64
typedef struct {
	int id, x, y;
	long version;
} NetPlace;

// state is 0 for an empty place, 1 waiting, 2 trading, 5 done.
typedef struct {
	int state, selling, item, price, count, done, gold;
} NetOffer;

enum { NET_SOUND_EFFECT, NET_SOUND_AREA, NET_SOUND_SONG, NET_SOUND_JINGLE };
#define NET_MAX_SOUNDS 64

// Something to be heard. x, y and radius are only for one that comes from a scene tile. A song of -1 is silence.
typedef struct {
	uint8_t kind, loops, x, y, radius;
	int id, delay; // delay in client cycles
} NetSound;

// Someone on the friends list. world is 0 while they are offline.
typedef struct {
	uint64_t key;
	int world, rank;
	char worldName[24];
} NetFriend;

// One line of the chat log. who is empty for messages from the game.
typedef struct {
	uint8_t kind, rights; // rights is 1 for a moderator who said it and 2 for an administrator
	char who[16];
	char text[NET_CHAT_TEXT];
} NetChat;

// Who is heard, as set on the bar under the original's chat. Private and trade only go up to off.
enum { NET_FILTER_ON, NET_FILTER_FRIENDS, NET_FILTER_OFF, NET_FILTER_HIDE };

// What a player looks like, from the server. Kept after they leave view, since the server may not resend it.
typedef struct {
	uint16_t slots[12]; // 0 empty, below 32768 a body part + 256, otherwise a worn item + 32768
	uint8_t colours[5], female, size, combat, valid;
	uint8_t combatFull; // with summoning
	int16_t combatRange; // how far apart in levels a fight may be, or -1 if there is no limit
	int8_t skullIcon, prayerIcon; // over the head, -1 if none
	int basId, npcId, skill, team; // team is only sent for those who look like an NPC
	char name[13];
} NetLook;

#define NET_PATH 10
typedef struct {
	int index, type; // the server's id for this NPC, and its definition
	int x, y;        // scene tile
	// The tiles they still have to cross, newest first, so that corners are walked as the server means them. The first
	// is x and y again. A speed of 2 is running and 0 creeping. The app takes them off the end.
	int pathX[NET_PATH], pathY[NET_PATH], pathCount;
	uint8_t pathSpeed[NET_PATH];
	uint8_t pathNew, jumped; // set when they are told to move, or put somewhere at once, and cleared by the app
	int angle;       // the way it should face, 0 to 2047
	int pendingSeq, pendingDelay; // an action from the server, NET_NO_SEQ if none
	int faceEntity;  // -1, an NPC index, or 32768 plus a player index
	int faceX, faceY; // in half tiles, 0 if none
	uint16_t newHitDamage[4]; // hits waiting for the app to show them
	uint8_t newHitType[4], newHitCount;
	uint8_t bar, barNew;      // health as a fraction of 255, and whether it just changed
	uint16_t hitDamage[4];    // from here on, kept by the app
	uint8_t hitType[4];
	uint32_t hitUntil[4], barUntil;
	char overhead[84]; // the last thing said
	uint8_t overheadColour, overheadEffect; // how it is shown, 0 to 11 and 0 to 5
	uint8_t overheadNew; // set when it changes, and cleared by the app
	uint32_t overheadUntil; // kept by the app
	int pendingEffect, pendingEffectDelay, pendingEffectHeight; // a spell effect on them, NET_NO_SEQ if nothing new
	uint8_t slideNew; // the server moves them itself, over a fence for example. Set when it says so, and cleared by the app
	int slideFromX, slideFromY, slideToX, slideToY; // tiles in the world
	int slideStart, slideEnd, slideAngle; // client cycles from when it was sent, and the way to face

	// Kept by the app.
	float viewX, viewY, viewAngle; // where it is drawn
	int fineX, fineY, lastX, lastY; // where it is in 128ths of a tile after the last client cycle, and the one before
	int actionSteps, catchUp; // steps left from before the current action, and cycles it kept them from walking
	uint8_t crowded; // someone else on the tile is drawn instead
	uint8_t placed;  // the view values are set
	uint8_t hasModel;
	uint64_t modelKey;
	int seqId, seqDelay, seqFrame, seqClock, seqReplay;
	int moveSeq, moveFrame, moveClock;
	int turnCounter;
	int slideClock, slideHold; // slideClock is 0 when not being moved, and slideHold counts down after it
	const void* pose; // positions of the current animation frame
	const void* blended; // the same between two frames, for the current picture only, or NULL
	uint64_t poseKey;
	int effectId, effectDelay, effectHeight, effectFrame, effectClock, effectWait, effectHeard; // effectId is -1 for none
	const void *effectPose, *effectBlended;
	uint64_t effectPoseKey;
} NetNpc;

// An effect on a tile, or a projectile. Positions are in half tiles of the world, and the times in client cycles.
typedef struct {
	uint8_t projectile, plane;
	int id, x, y, height;
	int toX, toY, toHeight;
	int target; // an NPC's index + 1, or a player's as -(index + 1)
	int delay, end;
	int slope, start; // slope is -1 for a straight line, and start how far along it begins
} NetEffect;

// An arrow that points something out. x and y are its tile in the world, and offX and offY how far across it, in 128ths.
enum { NET_HINT_NONE = 0, NET_HINT_NPC = 1, NET_HINT_TILE = 2, NET_HINT_PLAYER = 10 };
#define NET_HINTS 4
typedef struct {
	int type, arrow, target; // target is an NPC's or a player's index
	int x, y, offX, offY, height;
	int model; // an arrow on the ground around the player, or -1
} NetHint;

// What the server does with the camera. Tiles are in the world, and heights in game units above the ground.
enum { NET_CAMERA_MOVE, NET_CAMERA_LOOK, NET_CAMERA_ANGLE, NET_CAMERA_SHAKE, NET_CAMERA_RESET, NET_CAMERA_LEAVE };
#define NET_CAMERA_NEWS 32
typedef struct {
	int kind; // leaving is a move to another area, after which the player has the camera again
	int x, y, height, step, speed;            // moving and looking
	int yaw, pitch;                           // the angle
	int part, jitter, amplitude, frequency, phase; // shaking
} NetCamera;

typedef struct {
	int sock;
	int connected;
	int loggedOut; // the server ended the session because the player asked it to
	int reply;
	int replyDetail; // for 21 the seconds to wait, and for 29 why this world is not for them
	char error[96];

	uint8_t in[NET_BUFFER_SIZE];
	size_t inLength;
	long lastPingMs;

	int selfId, rights, members; // members is whether this is a members world
	int playerMember;
	uint64_t selfKey;
	int plane, localX, localY; // the player's position within the scene
	int zoneX, zoneY;          // the zone the scene is centred on
	int rebuildPending;        // set when the server asks for a new scene
	int rootInterface;
	int inLobby;               // the welcome screen is showing
	int regionCount;
	int regions[NET_MAX_REGIONS];
	int32_t keys[NET_MAX_REGIONS][4];
	int inPieces;                  // a private area: the scene is put together from the pieces below
	int32_t pieces[4][13][13];     // by level and zone, packed as sent, or -1 for nothing

	NetLocChange changes[NET_MAX_CHANGES];
	int changeHead, changeCount;
	long changesLost; // arrived with no room left to keep them
	int chunkX, chunkY; // the zone the next object changes apply to
	long locAdds, locDeletes;
	int runEnergy;     // out of 100
	long lastHeardMs;  // when the server last sent anything
	int dropped;       // the connection was lost, rather than ended by either side

	NetEffect effects[NET_MAX_EFFECTS]; // new ones the app has not taken yet
	int effectCount;
	NetSound sounds[NET_MAX_SOUNDS]; // since the game last took them, oldest first
	int soundCount;
	long soundsSeen, soundsLost, songsEnded;
	long effectsSeen, effectsLost;

	NetHint hints[NET_HINTS];
	int minimapState; // 1 and 4 are not to be pressed, 2 and 5 are dark
	NetCamera cameraNews[NET_CAMERA_NEWS]; // in order, until the app takes them
	int cameraCount;

	NetNpc npcs[NET_MAX_NPCS]; // in the server's order, which the update packet relies on
	int npcCount;
	long npcUpdates, npcErrors, npcSeqUpdates, npcFaceUpdates;
	int npcTurned, npcTurnX, npcTurnY; // the last NPC told to face a spot, and that spot in half tiles; for the self-test

	NetNpc players[NET_MAX_PLAYERS]; // other players, in the server's order
	int playerCount;
	NetNpc self;
	NetLook looks[2048];
	char playerOptions[NET_PLAYER_OPTIONS][24];
	uint8_t playerOptionLow[NET_PLAYER_OPTIONS]; // listed below Walk here
	long playerErrors, playerSeqUpdates, lookUpdates, playerActionsSent;

	long approachesSent;
	NetSub subs[NET_MAX_SUBS];
	int subCount;
	NetText texts[NET_MAX_TEXTS]; // the server's text for components, replacing the cache's
	int textCount, textNext;
	NetHide hides[NET_MAX_HIDES];
	int hideCount, hideNext;
	NetPlace places[NET_MAX_PLACES];
	int placeCount, placeNext;
	NetPicture pictures[NET_MAX_PICTURES];
	int pictureCount, pictureNext;
	NetAccess access[NET_MAX_ACCESS];
	int accessCount, accessNext;
	NetScript scripts[NET_MAX_SCRIPTS]; // a ring, and scriptOrder counts every script and opening
	long scriptCount, scriptOrder, nowMs;
	long ifaceVersion; // changes whenever any of the above does
	long continuesSent;

	NetOffer offers[NET_OFFERS]; // the player's on the Grand Exchange
	long offerVersion;

	NetInv invs[NET_MAX_INVS];
	int invCount;
	long invVersion, itemActionsSent, itemMovesSent;

	NetFriend friends[NET_MAX_FRIENDS];
	int friendCount, friendState; // friendState is 2 once the server has sent the list
	uint64_t ignores[NET_MAX_IGNORES];
	int ignoreCount;
	long socialVersion, socialSent;

	NetFriend clan[NET_MAX_CLAN]; // the people in the clan chat
	int clanCount;
	uint64_t clanName, clanOwner; // 0 when not in one
	int clanMinKick; // the rank it takes to kick someone

	NetChat chat[NET_CHAT_LINES]; // a ring, and chatVersion counts every line ever added
	long chatVersion, chatSent;
	int publicFilter, privateFilter, tradeFilter;
	long filterVersion;
	int flagCleared; // the walk the player asked for is off. Set by the server, and cleared by the app

	int32_t varps[NET_MAX_VARPS]; // the game's variables, which interface scripts read
	long varpVersion; // counts changes, and varpChanges[version % NET_CHANGE_RING] is where the next goes
	int varpChanges[NET_CHANGE_RING]; // -1 means all of them
	void (*onClosed)(int parent, int id); // called as the server closes an interface or puts another in its place
	void (*onVarc)(int id, int value); // a variable that only the interface scripts know
	int (*onVarbit)(int id, int value); // varbits need the cache to place, so the caller does it. Returns the variable.

	int skillLevel[32], skillXp[32]; // current level, which boosts change, and experience
	long statVersion;
	int statChanges[NET_CHANGE_RING];

	NetGround ground[NET_MAX_GROUND];
	int groundCount;
	long groundVersion, groundActionsSent;

	int headKind, headNpc, headComponent; // the talking head the server wants
	int headAnim, headAnimComponent; // an expression, which can arrive before or after the head it is for
	long headVersion;

	int promptKind;     // the script that asked: 108 for a number, 109 for a name, 110 for text
	char promptText[80];
	long promptVersion; // counts prompts

	long rebootAt; // when the server restarts, on the clock given to net_poll
	int rebooting; // whether it has said it will

	char lastMessage[128];
	long messages;
	void (*onMessage)(const char* text);
	int lastAddress; // where this account last logged in from, or 0 if the server has not said

	// Turns a phrase of the quick chat into words: its number and then a value for each gap. Returns 0 if it cannot.
	int (*onPhrase)(const uint8_t* data, int size, char* out, size_t outSize);

	long packets, bytes, opcodeCounts[256];
	long playerUpdates, moves, teleports, rebuilds;
	long walksSent, buttonsSent, objectActionsSent, npcActionsSent, spellsSent;
} NetClient;

// Set this to replace how the socket connects, for systems where a non-blocking connect is unreliable.
// It gets the socket, a struct sockaddr_in and a time limit, and returns 0 once connected.
#define NET_CONNECT_LEFT -2
extern int (*net_connect_hook)(int sock, const void* address, int addressSize, int timeoutMs);

// Before logging in. Each connects, asks one thing and leaves, blocking until the server answers or time runs out. They
// use the client's socket, so it must not be in use.
#define NET_NAMES 5
#define NET_WORLDS 32
typedef struct {
	int id, flags, players; // players is -1 if the world is not answering
	char activity[40], host[48], region[32];
} NetWorld;
enum { NET_WORLD_MEMBERS = 1, NET_WORLD_QUICK_CHAT = 2, NET_WORLD_PVP = 4, NET_WORLD_LOOTSHARE = 8 };

// Whether a name is free, and making the account. These return the server's reply, where 2 is yes, or a negative number
// if there was none. With a reply of 21 names has others that are free, up to NET_NAMES, and the rest empty.
int net_check_name(NetClient* c, const char* host, int port, const char* username, char names[NET_NAMES][16]);
int net_create_account(NetClient* c, const char* host, int port, const char* username, const char* password);

// The list of worlds. Returns how many, or a negative number.
int net_world_list(NetClient* c, const char* host, int port, NetWorld* out, int max);

#define NET_FILES_REFUSED -20 // the server's files are of quite another kind

// Compares the game files with those the server hands out, as the original does when it starts, and replaces what is
// different. Returns how many groups were replaced, or a negative number: what was there before is then still good.
// changed gets a bit for each archive whose reference table is new. progress may be NULL.
int net_update_files(NetClient* c, const char* host, int port, Js5Cache* cache, uint32_t* changed, void (*progress)(int done, int total));

// Connects and logs in, blocking until the server answers. Returns 0 on success.
int net_login(NetClient* c, const char* host, int port, const char* username, const char* password);

// Reads and handles whatever has arrived, and keeps the connection alive. Returns 0 while connected.
int net_poll(NetClient* c, long nowMs);

void net_close(NetClient* c);

// Takes the oldest queued object change. Returns 0 when there are none.
int net_next_change(NetClient* c, NetLocChange* out);

// Asks the server to walk the player to a world tile. The server finds the path.
// Goes before anything done to something in the world. The server closes whatever is open, and does the walking itself.
void net_approach(NetClient* c, int worldX, int worldY);
void net_walk(NetClient* c, int worldX, int worldY, int run);

// Uses option 0 to 4 on the object at a world tile. The server walks the player there.
void net_loc_action(NetClient* c, int option, int id, int worldX, int worldY);

// Asks the server for an object's examine text.
void net_loc_examine(NetClient* c, int id);

// Uses option 0 to 4 on an NPC. The server walks the player there.
void net_npc_action(NetClient* c, int option, int index);

// Asks the server for an NPC's examine text.
void net_npc_examine(NetClient* c, int type);

// Uses one of the options the server gave for players. Returns 0 if the server has no such option.
int net_player_action(NetClient* c, int option, int index);

// The same as net_continue, below, for a component a script made.
void net_continue_slot(NetClient* c, int component, int slot);

// Chooses option 0 to 9 of a component, or of one a script made in it.
void net_component_op(NetClient* c, int component, int op, int slot);

// Chooses option 0 to 4 of an item in one of the older containers.
void net_slot_op(NetClient* c, int component, int op, int slot, int item);

// What the server allows on a component. Returns 0 if it has not said.
int net_component_access(const NetClient* c, int component, int child, uint32_t* events);

// Drops everything the server said about an interface that has closed, as the original does.
void net_forget_interface(NetClient* c, int id);

// Presses a component that continues a dialogue or picks an option.
void net_continue(NetClient* c, int component);

// Presses a button of the older kind, which has no options of its own.
void net_if_button(NetClient* c, int interfaceId, int button);

// Presses a row of a list that a script made.
void net_button_slot(NetClient* c, int interfaceId, int button, int slot);

// Casts a spell on a target. spell is interface << 16 | component.
void net_spell_on_npc(NetClient* c, int spell, int index);
void net_spell_on_player(NetClient* c, int spell, int index);
void net_spell_on_item(NetClient* c, int spell, int component, int slot, int item);
void net_spell_on_ground(NetClient* c, int spell, int item, int worldX, int worldY);
void net_spell_on_loc(NetClient* c, int spell, int id, int worldX, int worldY);

// Names as the game stores them, and back to how they are shown.
uint64_t net_name_key(const char* name);
void net_name_from_key(uint64_t key, char* out, size_t size);

// Change the lists, which update at once as in the original.
// Adding returns 0 if sent, 1 if the list is full, 2 if already on it, 3 if on the other list, 4 if it is the player.
int net_add_friend(NetClient* c, uint64_t key);
int net_add_ignore(NetClient* c, uint64_t key);
void net_del_friend(NetClient* c, uint64_t key);
void net_del_ignore(NetClient* c, uint64_t key);

// Says something out loud, or to one player. The colour is 0 to 11, and the effect 0 to 5.
void net_chat_public(NetClient* c, const char* text, int colour, int effect);
void net_chat_private(NetClient* c, uint64_t key, const char* text);

// Chooses who is heard. The server keeps it.
void net_set_filters(NetClient* c, int publicFilter, int privateFilter, int tradeFilter);

// Whether a chat line passes the filters, and the same for what someone says over their head.
int net_chat_shown(const NetClient* c, const NetChat* line);
int net_overhead_shown(const NetClient* c, const char* who);

// Reports someone for breaking a rule, numbered from 1.
void net_report(NetClient* c, uint64_t key, int rule, int mute);

// Tells the server that nobody has touched the controls for a long time. It logs most players out for that.
void net_idle(NetClient* c);

// Joins the clan chat of an owner. A key of 0 leaves.
void net_clan_join(NetClient* c, uint64_t owner);

// Puts someone out of the clan chat, if the server finds the player may.
void net_clan_kick(NetClient* c, uint64_t key);

// Gives a friend a rank in the player's own clan chat, from -1 for none up to 6.
void net_friend_rank(NetClient* c, uint64_t key, int rank);

// The player's own rank in the clan chat they are in, or -1.
int net_clan_rank(const NetClient* c);

// Says a phrase of the quick chat, aloud or to the clan. Each value fills one of its gaps, except those the server fills.
void net_quick_chat(NetClient* c, int toClan, int phrase, const int* values, int count);

// How long until the server restarts, in seconds, or 0 if it is not about to.
int net_reboot_seconds(const NetClient* c);

// Picks an option of a component with slots, such as a bank. opcode says which option.
void net_if_option(NetClient* c, int opcode, int interfaceId, int button, int slot);

// Answers a prompt from the server.
void net_answer_number(NetClient* c, int value);
void net_answer_name(NetClient* c, uint64_t key);
void net_answer_text(NetClient* c, const char* text);
void net_answer_item(NetClient* c, int item); // the one chosen to buy on the Grand Exchange

// Closes the window in the middle of the screen, as its close button does.
void net_close_modal(NetClient* c);

// 1 if this interface is open anywhere.
int net_interface_is_open(const NetClient* c, int id);

// The interface open at this parent, or -1.
int net_open_interface(const NetClient* c, int parent);

// The server's text for a component, or NULL if it has not set any.
const char* net_component_text(const NetClient* c, int component);

// What the server has put on a component, or NULL.
const NetPicture* net_component_picture(const NetClient* c, int component);

// 1 if the server hid this component, 0 if it showed it, -1 if it has not said.
int net_component_hidden(const NetClient* c, int component);

// The container with this id, or NULL if the server has not sent it.
const NetInv* net_inventory(const NetClient* c, int id);

// Uses option 0 to 4 of the item in a slot.
void net_item_action(NetClient* c, int option, int component, int item, int slot);
void net_item_examine(NetClient* c, int item);

// Swaps two slots of a container.
void net_move_item(NetClient* c, int component, int fromSlot, int toSlot);
void net_drag(NetClient* c, int fromComponent, int fromSlot, int toComponent, int toSlot); // a slot is -1 for the component itself

// Uses ground option 2 or 3 on an item at a world tile. The server walks the player there.
void net_ground_action(NetClient* c, int option, int item, int worldX, int worldY);

// Takes off a worn item, or uses its Operate option.
void net_worn_action(NetClient* c, int option, int item, int slot);

// Uses a chosen item on something else. Each is a single action.
void net_use_item_on_ground(NetClient* c, int component, int slot, int item, int groundItem, int worldX, int worldY);
void net_use_item_on_item(NetClient* c, int component, int usedSlot, int usedItem, int slot, int item);
void net_use_item_on_npc(NetClient* c, int component, int slot, int item, int npc);
void net_use_item_on_player(NetClient* c, int component, int slot, int item, int player);
void net_use_item_on_loc(NetClient* c, int component, int slot, int item, int id, int worldX, int worldY);

// Presses an interface button.
void net_button(NetClient* c, int interfaceId, int button);

// The same for a button's second option.
void net_button_second(NetClient* c, int interfaceId, int button);

// Tells the server that a song has run out, so that it can start it again.
void net_song_ended(NetClient* c, int song);

// Presses Play on the welcome screen.
void net_play(NetClient* c);

// Sends a chat command without its "::" prefix.
void net_command(NetClient* c, const char* command);

int net_world_x(const NetClient* c);
int net_on_tutorial_island(const NetClient* c); // where the chat of others is kept quiet
void net_say(NetClient* c, const char* text); // adds a line of the game's to the chat
int net_world_y(const NetClient* c);

// Public for testing: RSA-encrypts data with the server's public key. Returns the output length.
int net_rsa_encrypt(const uint8_t* data, int size, uint8_t* out);

#endif
