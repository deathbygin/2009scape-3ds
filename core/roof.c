#include "roof.h"
#include "mesh.h"

#include <stdlib.h>
#include <string.h>

#define UNDER_ROOF 4
#define ALWAYS_SHOWN 8 // drawn with the ground floor, wherever it is
#define QUEUE 4096

void roof_build(RoofMap* r, const Scene* s) {
	memset(r->edges, 0, sizeof(r->edges));
	r->pieceCount = 0;
	for (int level = 1; level < SCENE_LEVELS; level++)
		for (int x = 0; x < SCENE_SIZE; x++)
			for (int y = 0; y < SCENE_SIZE; y++) {
				const SceneTile* t = &s->tiles[level][x][y];
				int floor = mesh_floor(&s->terrain, level, x, y), edges = 0;
				if (t->wall) {
					int turn = t->wall->orientation & 3, shape = t->wall->shape;
					if (shape == 0) edges |= 1 << turn;
					else if (shape == 2) edges |= 1 << turn | 1 << ((turn + 1) & 3);
					else edges |= 16 << turn;
				}
				for (int i = 0; i < t->sceneryCount; i++) {
					const SceneScenery* c = t->scenery[i];
					if (c->shape == 18) edges |= 1 << (c->orientation & 3);
					else if (c->shape == 19 || c->shape == 21) edges |= 16 << (c->orientation & 3);
					if (c->xMin != x || c->yMin != y || (c->xMin == c->xMax && c->yMin == c->yMax)) continue;
					if (r->pieceCount == r->pieceRoom) {
						int room = r->pieceRoom ? r->pieceRoom * 2 : 256;
						RoofPiece* grown = realloc(r->pieces, sizeof(RoofPiece) * (size_t)room);
						if (!grown) continue;
						r->pieces = grown;
						r->pieceRoom = room;
					}
					r->pieces[r->pieceCount++] = (RoofPiece){(uint8_t)floor, (uint8_t)c->xMin, (uint8_t)c->yMin, (uint8_t)c->xMax, (uint8_t)c->yMax};
				}
				r->edges[floor][x][y] |= (uint8_t)edges;
			}
}

// One step outwards from the building: which edges would belong to something else, by the way it was reached.
typedef struct {
	uint8_t x, y, edges;
} Step;

#define SIDE(turn) (1 << (turn))
#define CORNER(turn) (16 << (turn))

int roof_hide(const RoofMap* r, const TerrainScene* t, int plane, int startX, int startY, RoofHidden hidden) {
	static Step queue[QUEUE];
	static uint8_t seen[SCENE_SIZE][SCENE_SIZE];
	if (plane < 0 || plane >= SCENE_LEVELS - 1 || startX < 0 || startY < 0 || startX >= SCENE_SIZE || startY >= SCENE_SIZE) return 0;
	const uint8_t (*under)[SCENE_SIZE] = (const uint8_t (*)[SCENE_SIZE])t->flags[plane];
	if (!(under[startX][startY] & UNDER_ROOF)) return 0;
	memset(seen, 0, sizeof(seen));
	int head = 0, tail = 0;
	seen[startX][startY] = 1;
	queue[tail++] = (Step){(uint8_t)startX, (uint8_t)startY, 0};
	while (head != tail) {
		Step at = queue[head];
		head = (head + 1) % QUEUE;
		int x = at.x, y = at.y, outside = !(under[x][y] & UNDER_ROOF);
		for (int level = plane + 1; level < SCENE_LEVELS; level++) {
			if (t->flags[level][x][y] & ALWAYS_SHOWN) continue;
			if (outside && r->edges[level][x][y] & at.edges) continue;
			hidden[level][x][y] = 1;
		}
		if (outside) continue;
		// The sides first and then the corners, which only count where the way there is open on both sides.
		static const struct {
			int8_t dx, dy;
			uint8_t edges;
		} WAYS[8] = {
			{-1, 0, SIDE(0) | CORNER(3) | CORNER(0)}, {0, 1, SIDE(1) | CORNER(0) | CORNER(1)},
			{1, 0, SIDE(2) | CORNER(1) | CORNER(2)}, {0, -1, SIDE(3) | CORNER(2) | CORNER(3)},
			{-1, 1, SIDE(0) | SIDE(1) | CORNER(0)}, {1, 1, SIDE(1) | SIDE(2) | CORNER(1)},
			{-1, -1, SIDE(3) | SIDE(0) | CORNER(3)}, {1, -1, SIDE(3) | SIDE(2) | CORNER(2)},
		};
		for (int i = 0; i < 8; i++) {
			int nx = x + WAYS[i].dx, ny = y + WAYS[i].dy;
			if (nx < 0 || ny < 0 || nx >= SCENE_SIZE || ny >= SCENE_SIZE || seen[nx][ny]) continue;
			if (i >= 4 && (under[x][ny] & UNDER_ROOF || under[nx][y] & UNDER_ROOF)) continue;
			if ((tail + 1) % QUEUE == head) break;
			seen[nx][ny] = 1;
			queue[tail] = (Step){(uint8_t)nx, (uint8_t)ny, WAYS[i].edges};
			tail = (tail + 1) % QUEUE;
		}
	}
	// Something that covers several tiles goes as a whole. It is drawn with its first tile.
	for (int i = 0; i < r->pieceCount; i++) {
		const RoofPiece* p = &r->pieces[i];
		int touched = 0;
		if (p->level <= plane) continue;
		for (int x = p->minX; x <= p->maxX && !touched; x++)
			for (int y = p->minY; y <= p->maxY && !touched; y++) touched = hidden[p->level][x][y] == 1;
		if (touched && !hidden[p->level][p->minX][p->minY]) hidden[p->level][p->minX][p->minY] = 2; // 2, so that it does not spread
	}
	return 1;
}

void roof_find(const RoofMap* r, const TerrainScene* t, int plane, int playerX, int playerY, int cameraX, int cameraY, int low, RoofHidden hidden) {
	memset(hidden, 0, sizeof(RoofHidden));
	if (plane < 0 || plane >= SCENE_LEVELS - 1) return;
	roof_hide(r, t, plane, playerX, playerY, hidden);
	if (!low) return;
	// The first building in the way between the camera and the player goes too.
	int x = cameraX, y = cameraY, stepX = playerX > x ? 1 : -1, stepY = playerY > y ? 1 : -1;
	int dx = abs(playerX - x), dy = abs(playerY - y), across = dx > dy, longer = across ? dx : dy, shorter = across ? dy : dx;
	int gathered = 32768;
	for (int i = 0; i < longer; i++) {
		if (across) x += stepX;
		else y += stepY;
		if (roof_hide(r, t, plane, x, y, hidden)) return;
		gathered += shorter * 65536 / longer;
		if (gathered < 65536) continue;
		gathered -= 65536;
		if (across) y += stepY;
		else x += stepX;
		if (roof_hide(r, t, plane, x, y, hidden)) return;
	}
}
