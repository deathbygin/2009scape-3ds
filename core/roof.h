// Which floors above the player to leave out, so that being indoors can be seen from outside. The original finds the
// whole building from one tile of it, and so does this.
#ifndef ROOF_H
#define ROOF_H

#include "scene.h"

typedef struct {
	uint8_t level, minX, minY, maxX, maxY;
} RoofPiece;

// What the search needs to know about a scene once that is gone.
typedef struct {
	uint8_t edges[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE]; // the sides and corners with a wall or roof edge on them
	RoofPiece* pieces; // objects of upper floors covering several tiles
	int pieceCount, pieceRoom;
} RoofMap;

typedef uint8_t RoofHidden[SCENE_LEVELS][SCENE_SIZE][SCENE_SIZE];

void roof_build(RoofMap* r, const Scene* s);

// Marks what is above the building that covers this tile. Returns 0 if nothing covers it.
int roof_hide(const RoofMap* r, const TerrainScene* t, int plane, int x, int y, RoofHidden hidden);

// As it is for a player and a camera at these tiles. low is set when the camera is not high enough to look over walls.
void roof_find(const RoofMap* r, const TerrainScene* t, int plane, int playerX, int playerY, int cameraX, int cameraY, int low, RoofHidden hidden);

#endif
