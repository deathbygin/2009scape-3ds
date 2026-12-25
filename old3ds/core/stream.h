// Keeps geometry for only the part of a map that is near the player. The mesh on screen loses chunks and gets others
// without being built anew, so that a console with little memory never needs room for a whole map.
#ifndef STREAM_H
#define STREAM_H

#include "mesh.h"
#include "moving.h"
#include "pick.h"

#define STREAM_REACH 3 // sectors kept each way from the one in the middle, so the window is 7 by 7

// The window round a sector.
void stream_window(SceneWindow* out, int sectorX, int sectorY);
int stream_count(const SceneWindow* w);
void stream_nearest(SceneWindow* w, int sectorX, int sectorY, int most); // keeps only so many, those nearest to a sector

// Which of these sectors the mesh has. Empty ones leave no chunk, so what was asked for is kept separately from this.
void stream_minus(SceneWindow* out, const SceneWindow* from, const SceneWindow* less); // what is in one and not in the other

// Drops every chunk outside keep. Nothing in the pool moves. map gets the new place of every object, or -1.
void stream_drop(Mesh* m, const SceneWindow* keep, int32_t* map);

// Lists what the mesh takes of its pool, for mesh_build to go between. spans has room for MESH_MAX_CHUNKS.
uint32_t stream_spans(const Mesh* m, MeshSpan* spans);

// Packs the chunks together at the start of the pool.
void stream_pack(Mesh* m);

// Moves every chunk by whole sectors, to where the same land is in another area. Those that leave the area go, and so do
// those that were on its edge, which are not whole. map is as above.
void stream_shift(Mesh* m, int sectorsX, int sectorsY, int32_t* map);

// Takes over the chunks of add, which must be of other sectors, and in the same pool. Chunks and objects stay in order
// of sector. map and addMap get the new places of the objects of each. Returns -1, having done nothing, without room.
int stream_merge(Mesh* m, Mesh* add, int32_t* map, int32_t* addMap);

// Drops the static objects outside keep, and returns how many are left. Those the server added stay.
int stream_picks_keep(PickObject* list, int count, const SceneWindow* keep);

// Adds those of from that belong to the sectors of made. Returns the new count.
int stream_picks_add(PickObject* list, int count, int max, const PickObject* from, int fromCount, const SceneWindow* made);

// The same for animated objects. gone is called for a place before it goes, and release for a model that nothing uses.
void stream_moving_keep(MovingSet* s, const SceneWindow* keep, const int32_t* map, void (*gone)(MovingPlace*), void (*release)(MovingModel*));
void stream_moving_shift(MovingSet* s, int sectorsX, int sectorsY);
int stream_moving_add(MovingSet* s, MovingSet* from, const SceneWindow* made, const int32_t* addMap); // empties from

#endif
