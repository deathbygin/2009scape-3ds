// Animation data and skeletal posing, ported from the revision 530 client. Positions only:
// frames that change colour are not applied, and those that change transparency only where asked.
#ifndef ANIM_H
#define ANIM_H

#include "js5.h"

typedef struct {
	int id, frameCount;
	int32_t* frames; // frameset id << 16 | frame number
	int32_t* delays; // in 20 ms client cycles
	uint8_t* framegroup; // 256 entries, NULL if the sequence does not mask body parts
	int replayoff, priority, looptype, movetype, exactmove, replaycount;
	uint8_t stretches; // the body reaches ahead, onto the next tile
	int mainhand, offhand; // an item shown instead while this plays, -1 if none, 65535 for empty
	// The sounds of frame i: sounds[sounds[i]] is how many, and they follow it. The first is sound id << 8 | times to
	// play << 5 | tiles it carries, where 0 is for the player alone. The rest are ids that may take its place.
	int32_t* sounds; // NULL if there are none
	int soundFrames;
} SeqDef;

// The set of movement animations an NPC or player uses. -1 means none.
typedef struct {
	int idle, walk, walkTurn, walkCW, walkCCW, run, runTurn, runCW, runCCW, standCW, standCCW;
	int alignWidth, alignDepth; // how much ground it leans to fit, in 128ths of a tile, 0 if it stands upright
	unsigned transformsUsed; // bit i marks transforms[i] as used
	int16_t transforms[12][6];
} BasDef;

// Which vertices belong to each bone label.
typedef struct {
	int boneCount;
	uint32_t* start; // boneCount + 1 offsets into vertices
	uint16_t* vertices;
} BoneTable;

void anim_init(Js5Cache* cache);

// Definitions stay cached for the life of the program. A NULL result means the id is unknown.
const SeqDef* anim_get_seq(int id);

// Sequences are stored 128 to a group. False if getting this one would read its group from the SD card. The group
// can be read elsewhere and given here instead, and then belongs to the cache.
#define ANIM_SEQ_ARCHIVE 20
int anim_seq_ready(int id);
void anim_give_seq_group(uint32_t group, Js5Buffer data);

const BasDef* anim_get_bas(int id); // another thread may ask for one that has been asked for here before

// Framesets are loaded separately because each one is a read from the SD card.
// Reading may run on another thread, one at a time, while the rest is used here. The result is only visible once
// it is added. A set of NULL adds an empty one, so that a missing frameset is not asked for again.
typedef struct AnimFrameset AnimFrameset;
int anim_frameset_loaded(int id);
AnimFrameset* anim_read_frameset(int id);
void anim_add_frameset(int id, AnimFrameset* set);

// Nothing may be reading while this runs, and a set read before it must not be added afterwards.
void anim_clear_framesets(void);
void anim_free_frameset(AnimFrameset* set);

// True if everything needed to show this frame is in memory. Otherwise *missing is the frameset to load.
int anim_frame_ready(const SeqDef* seq, int frame, int* missing);

BoneTable* anim_build_bones(const int32_t* vertexBones, int vertexCount);
void anim_free_bones(BoneTable* bones);

// Moves vertices to a pose, as NpcType.getBodyModel does. Either sequence may be NULL.
// primary is the movement animation and secondary the action played over it.
void anim_apply_pose(const BoneTable* bones, int32_t* vx, int32_t* vy, int32_t* vz,
	const SeqDef* primary, int primaryFrame, const SeqDef* secondary, int secondaryFrame);

// The same between two frames of either sequence, as the original does to make movement smooth.
// next is the frame after, or -1 for none, and gone how many cycles of the frame's delay have passed.
typedef struct {
	const SeqDef* seq;
	int frame, next, gone;
} AnimStep;
void anim_apply_between(const BoneTable* bones, int32_t* vx, int32_t* vy, int32_t* vz, const AnimStep* primary, const AnimStep* secondary);
int anim_step_blends(const AnimStep* step); // whether it is any different from the frame alone, with what is in memory

// Applies the changes of transparency in a frame to corners of four bytes each, whose last is how solid they are.
void anim_apply_alpha(const SeqDef* seq, int frame, const uint8_t* cornerBone, uint8_t* colours, int count);
void anim_apply_alpha_between(const AnimStep* step, const uint8_t* cornerBone, uint8_t* colours, int count);
void anim_apply_alpha_both(const AnimStep* primary, const AnimStep* secondary, const uint8_t* cornerBone, uint8_t* colours, int count);

// The skeleton that a sequence moves says which parts of a body can ever fade. Labels that only fade together are given
// the same number, and those that never do share one that never does, so that a model needs no more corners than it has to. Returns 0
// if none can, and otherwise one more than the number shared by those that never do. The sequence's first frame has to be here.
int anim_fade_labels(const SeqDef* seq, uint8_t map[256]);

#endif
