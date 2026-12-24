// Objects that are animated, such as fires and flags. While a map is built they are listed here with what is needed to
// pose them, since the scene they came from is gone afterwards.
#ifndef MOVING_H
#define MOVING_H

#include "anim.h"
#include "mesh.h"

// One model, shared by every object that looks the same and faces the same way.
typedef struct {
	const LocDef* def;
	int seq, shape, rotation;
	int fitted, level, xFine, zFine, base; // set for one that follows the ground, which only fits its own place
	int vertexCount;
	int32_t *vx, *vy, *vz; // facing north, on flat ground
	BoneTable* bones;
	uint32_t indexCount, cornerCount;
	uint16_t *cornerVertex, *indices;
	uint8_t* colours; // four bytes per corner
	int16_t* across;  // the spare number of each vertex
	uint8_t* cornerBone; // what the transparency of each goes by, NULL if it has no labels
	MeshPiece pieces[MESH_PIECES];
	int pieceCount;
	int top, bottom, reach; // how far it goes up, down and out from its place, in game units
	const void* from; // only while building
	// The rest is the game's own.
	uint8_t* gpu; // the indices and then the pose, while something with this model is moving
	int users, posed, gone; // posed is the frame in gpu, -1 for none, and gone how far that is towards the next one
	int heard; // the last frame whose sound was dealt with
	uint8_t seen, broken;
	uint16_t phase;
	long startedAt; // for one that plays once
} MovingModel;

typedef struct {
	int model;
	int x, y, z; // in game units, as the mesh has them
} MovingPart;

typedef struct {
	uint16_t id;
	uint8_t level, x, y, layer, partCount;
	int object; // where it is among the mesh's objects, -1 if it is not
	MovingPart parts[2];
	// The rest is the game's own.
	uint16_t* saved; // the indices of its still copy, which is blanked while this is shown
	int dynamic; // where it is among the objects the server added, -1 if it is not
	uint8_t on, gone, waiting, once, stuck;
	long askedAt;
} MovingPlace;

typedef struct {
	MovingModel* models;
	MovingPlace* places;
	int modelCount, modelRoom, placeCount, placeRoom;
} MovingSet;

// Adds every animated object of a scene. With seq other than -1, everything in it plays that. mesh may be NULL.
void moving_collect(MovingSet* out, const Scene* s, const Mesh* mesh, const uint32_t* palette, int seq);

// Works out where every vertex is. Needs the step's own frame to be ready. out holds vertexCount of each.
void moving_pose(const MovingModel* m, const AnimStep* step, const TerrainScene* t, int32_t* vx, int32_t* vy, int32_t* vz);

void moving_free_model(MovingModel* m);
void moving_free(MovingSet* s);

#endif
