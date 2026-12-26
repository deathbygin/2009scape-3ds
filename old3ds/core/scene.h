// Builds a complete scene from the cache: terrain plus lit, placed objects.
// Ported from the revision 530 client's software path.
#ifndef SCENE_H
#define SCENE_H

#include "model.h"
#include "terrain.h"

typedef struct { int x, y, z, magnitude; } VertexNormal;
typedef struct { int x, y, z; } TriangleNormal;

// One model after loc transforms. Shared by every placement of the same loc, rotation and shape.
typedef struct SceneBase {
	int key0, key1;
	struct SceneBase* next;
	int vertexCount, triangleCount, texturedCount;
	int32_t *vx, *vy, *vz, *ta, *tb, *tc;
	int16_t* colors;
	int16_t* textures;
	int8_t *info, *alpha, *textureIndex;
	uint8_t* textureTypes;
	int16_t *faceP, *faceM, *faceN; // the vertices a texture is laid over, NULL if there are none
	VertexNormal* normals;
	TriangleNormal* triangleNormals;
	int ambient, contrast;
	uint8_t shareLight;
	int32_t *fa, *fb, *fc; // lit colours, when not shareLight
	int16_t* litTextures;
	int32_t* vertexBones; // NPC models only, NULL if the model has none
	int32_t* triangleBones; // of what is animated, for its transparency
} SceneBase;

enum { ENTITY_LIT = 1, ENTITY_RAW = 2, ENTITY_DYNAMIC = 3, ENTITY_FAR = 4 }; // far ones are placed but have no geometry

// The 8x8-tile sectors to make geometry for. Everything else about the scene stays whole: the ground, the minimap,
// roofs, sounds and variants. All of it is made when on is 0.
#define SCENE_SECTORS 13
#define SCENE_WINDOW_MARGIN 3 // tiles round one whose objects are made too, since light is shared between neighbours
typedef struct {
	int on;
	int more; // only the geometry is wanted, because the rest is there from an earlier build
	uint16_t rows[SCENE_SECTORS]; // a bit for each sector from west to east, southernmost row first
} SceneWindow;

// The tiles that have anything on them, when that is known to be few: from low up to but not including high. Not used when
// highX is 0. A scene made for one object is then gone through in no time, where all its tiles are 43,264.
typedef struct {
	int lowLevel, highLevel, lowX, highX, lowY, highY;
} SceneFew;

static inline int window_has(const SceneWindow* w, int sectorX, int sectorY) {
	return sectorX >= 0 && sectorY >= 0 && sectorX < SCENE_SECTORS && sectorY < SCENE_SECTORS && (w->rows[sectorY] >> sectorX & 1);
}

// Every object the map files place, in their order, so that more of a scene can be made without reading them again.
typedef struct {
	uint16_t id;
	uint8_t shape, orientation, plane, x, y;
} PlacedLoc;

typedef struct {
	PlacedLoc* locs;
	int count, room, failed;
} PlacedList;

typedef struct {
	SceneBase* base;
	int32_t *vx, *vy, *vz;
	int8_t* info;
	VertexNormal* merged;
	uint8_t* mergedSet;
	int32_t *fa, *fb, *fc;
	int16_t* textures;
	uint8_t kind, ownsXZ, ownsY, ownsInfo, ownsLit;
	int locId, shape, rotation, level, tileX, tileY;
	int anim; // what it plays by itself, -1 if nothing
} SceneEntity;

typedef struct {
	SceneEntity* entity;
	int xFine, yFine, zFine, xMin, yMin, xMax, yMax, locId;
	uint8_t shape, orientation, interactable, hasMapscene;
} SceneScenery;

typedef struct {
	SceneEntity *primary, *secondary;
	int xFine, yFine, zFine, locId;
	uint8_t shape, orientation, interactable, hasMapscene;
} SceneWall;

typedef struct {
	SceneEntity *primary, *secondary;
	int xFine, yFine, height, xOffset, yOffset, locId;
} SceneDecor;

typedef struct {
	SceneEntity* entity;
	int xFine, yFine, zFine, locId;
	uint8_t orientation;
} SceneGround;

typedef struct {
	SceneWall* wall;
	SceneDecor* decor;
	SceneGround* ground;
	SceneScenery* scenery[5];
	uint8_t sceneryCount;
} SceneTile;

#define SCENE_BASE_BUCKETS 4096
#define SCENE_MODEL_BUCKETS 2048

typedef struct SceneModel {
	int id;
	RawModel model;
	struct SceneModel* next;
} SceneModel;

// What characters, items and heads are built from. Each thread that builds them has its own, holding the models it
// has decoded, so they never wait for each other. It needs only cache and types set.
typedef struct {
	Js5Cache* cache;
	const TerrainTypes* types;
	SceneModel* models[SCENE_MODEL_BUCKETS];
	const int32_t* varps; // the server's variables, which decide how some NPCs look. All 0 when NULL
} ModelSource;

// Drops the decoded models.
void scene_free_source(ModelSource* s);

// An object that makes a sound by itself, and the tiles it covers.
typedef struct SceneSound {
	const ObjectSounds* sounds; // stays for the life of the program
	uint8_t level, x, y, width, length, layer;
} SceneSound;

// An object that looks different as the server's variables change.
typedef struct {
	int32_t id, shown; // shown is the variant it was built as, or -1 if it cannot be seen
	int32_t built; // the same, but stays as the map was built
	uint8_t level, x, y, shape, rotation;
	uint8_t extra, gone; // the game's own
} SceneState;

// The objects under water, in a list for each tile.
typedef struct {
	SceneEntity* entity;
	int xFine, yFine, zFine;
	uint16_t next; // one more than the place of the next one on the tile
} SunkObject;

typedef struct SceneSunk {
	uint16_t first[SCENE_SIZE][SCENE_SIZE]; // one more than the place in objects, 0 if there is none
	SunkObject* objects;
	int count, room;
} SceneSunk;

typedef struct {
	TerrainScene terrain;
	SceneTile tiles[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];
	Js5Cache* cache;
	const TerrainTypes* types;
	SceneBase* bases[SCENE_BASE_BUCKETS];
	SceneModel* models[SCENE_MODEL_BUCKETS];
	long entityCount, baseCount;
	uint8_t placeShape, placeOrientation, placeInteractable, placeMapscene;
	int placeLocId;
	struct SceneSound* sounds; // the objects that can be heard. scene_free drops these
	int soundCount, soundRoom;
	SceneState* states; // the objects with variants. scene_free drops these
	int stateCount, stateRoom;
	const int32_t* varps; // the server's variables, which choose the variants. All 0 when NULL
	SceneWindow window;
	SceneFew few; // see there
	PlacedList* record; // when set, what is placed is added to it
	int keepBones; // set when an object is about to be animated that does not move by itself
	uint8_t noDecor; // objects on the ground that have no use get no geometry
	struct SceneSunk* sunk; // the objects under water, NULL if there are none. scene_free drops them
	const volatile int* cancel; // when set and nonzero, building stops early and the scene is only good for freeing
} Scene;

void scene_init(Scene* s, Js5Cache* cache, const TerrainTypes* types, int originX, int originY);
void scene_free(Scene* s);
void scene_free_objects(Scene* s); // all but the terrain, after which more can be built on it

// Adds one placement, as SceneGraph.addLoc does. Terrain must already be read.
// Says that until it is freed, the scene will only have what is put on this square of tiles of one level.
void scene_only(Scene* s, int level, int x, int y, int width, int length);
static inline SceneFew scene_tiles(const Scene* s) {
	return s->few.highX ? s->few : (SceneFew){0, SCENE_LEVELS, 0, SCENE_SIZE, 0, SCENE_SIZE};
}

void scene_add_loc(Scene* s, const LocPlacement* p);
const LocDef* scene_get_loc(Scene* s, int id);

// After a server's own definitions have replaced those on disk.
void scene_forget_locs(void);

// Reads part of a variable, from cs2.c. Must work on any thread.
extern int (*scene_varbit_hook)(int id, const int32_t* varps);

// The variant of an object that is shown now, which is itself for most, or NULL if it cannot be seen.
const LocDef* scene_shown_loc(Scene* s, const LocDef* d);

// Blends lighting between neighbouring objects and finishes them. Run after terrain_build.
void scene_merge(Scene* s);

// Adds an object on the bottom of the sea. heights are those of the bottom. After scene_merge.
void scene_add_sunk(Scene* s, const LocPlacement* p, int32_t (*heights)[105]);

// Gives animated and state-changing objects their default, unanimated model.
// Their real appearance depends on the server and on animation time.
void scene_resolve_dynamic(Scene* s);

// Fills in the footing and shelf of the terrain, from the finished objects.
void scene_find_floors(Scene* s);

// Turns and settles the vertices of an animated object, which are posed facing north on flat ground. d is the definition
// shown, and the rest is how its entity was placed.
void scene_place_pose(const LocDef* d, int shape, int rotation, int32_t* vx, int32_t* vy, int32_t* vz, int count, int32_t (*heights)[105], int32_t (*above)[105], int xFine, int zFine, int base);
void scene_unplace_pose(int shape, int rotation, int32_t* vx, int32_t* vz, int count);

// Frees the decoded models once everything is placed. The few that scene_resolve_dynamic needs are read again.
// Model files are kept from one build to the next in this much memory, which is taken once. Only builds on a thread that
// has set scene_keeps_files use it, and there may be only one of those at a time.
int scene_keep_files(size_t room);
extern __thread int scene_keeps_files;
extern long scene_files_kept, scene_files_read; // for the self-test: found there, and not

void scene_drop_models(Scene* s);

// Frees what only the steps above need, before the mesh is made. The scene can still be drawn and picked from.
void scene_drop_sources(Scene* s);

// NPC definitions are cached for the life of the program. Only one thread may ask for them. Returns NULL for an unknown id.
const NpcDef* scene_get_npc(ModelSource* s, int id);

// NPCs are stored 128 to a group. False if getting this one would read its group from the SD card. The group can be
// read elsewhere and given here instead, and then belongs to the cache.
#define SCENE_NPC_ARCHIVE 18
int scene_npc_ready(ModelSource* s, int id);
void scene_give_npc_group(uint32_t group, Js5Buffer data);

// The one shown for an NPC, which the server's variables can decide, or -1 if it is invisible.
int scene_shown_npc_id(const ModelSource* s, const NpcDef* d);
const NpcDef* scene_shown_npc(ModelSource* s, const NpcDef* d);

// Builds a lit NPC model in its default pose, before resizing. Free with scene_free_base. Returns NULL if it has no model.
SceneBase* scene_build_npc(ModelSource* s, const NpcDef* d);

// Effects work the same way as NPCs, with 256 to a group.
#define SCENE_EFFECT_ARCHIVE 21
const EffectDef* scene_get_effect(ModelSource* s, int id);
int scene_effect_ready(int id);
void scene_give_effect_group(uint32_t group, Js5Buffer data);
SceneBase* scene_build_effect(ModelSource* s, const EffectDef* d);

// Scales and turns an effect, which comes after its animation.
void scene_shape_effect(int32_t* vx, int32_t* vy, int32_t* vz, int count, const EffectDef* d);

// Builds the head shown beside dialogue. Free with scene_free_base. NULL if there is none.
SceneBase* scene_build_npc_head(ModelSource* s, const NpcDef* d);

// Builds a model by its own number, for a picture on an interface. Free with scene_free_base.
SceneBase* scene_build_raw(ModelSource* s, int model);

// A player's look. identikit holds 0, or 0x80000000 | body part, or 0x40000000 | item.
typedef struct {
	int32_t identikit[12];
	uint8_t colours[5], female;
	int basId;
} PlayerLook;

// Builds a lit player model in its default pose. Free with scene_free_base. Returns NULL if it has no parts.
SceneBase* scene_build_player(ModelSource* s, const PlayerLook* look);
SceneBase* scene_build_player_head(ModelSource* s, const PlayerLook* look);

// Item definitions are cached for the life of the program, and may be asked for from any thread. Returns NULL for an unknown id.
const ObjDef* scene_get_obj(ModelSource* s, int id);
int scene_obj_ready(int id); // false if getting it would read the SD card

// Builds a lit item model for an icon, as ObjType.getInvModel does. Free with scene_free_base.
SceneBase* scene_build_item(ModelSource* s, const ObjDef* d);

// Lists every wearable item in id order. The server names worn items by position in this list.
// Slow, since it reads every item. Returns the count, or -1. Free *out with free().
int scene_wear_table(ModelSource* s, int32_t** out);

// Applies an NPC's size scaling, which the client does last, after any animation.
void scene_resize_npc(int32_t* vx, int32_t* vy, int32_t* vz, int count, const NpcDef* d);
void scene_free_base(SceneBase* b);

#endif
