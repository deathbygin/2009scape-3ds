// Draws item icons in software, as Inv.renderObjectSprite does: the item's 3D model into a small picture.
#ifndef ICON_H
#define ICON_H

#include "mesh.h"
#include "texture.h"

#define ICON_W 36
#define ICON_H 32
#define ICON_SHADOW 0x302020

// Renders an item as the bag shows it. Pixels are 0xRRGGBB, with 0 for transparent. Returns 0 on success.
// This loads models, so call scene_free afterwards if the scene is not being built.
int icon_render(ModelSource* s, const uint32_t* palette, int id, int stack, uint32_t* pixels);

// A head for dialogue, split up once so that each frame of an expression only needs new positions.
typedef struct {
	uint16_t* cornerVertex;
	uint16_t* indices;
	uint8_t* colours;
	int16_t* across; // the spare number of each corner
	MeshPiece pieces[MESH_PIECES];
	int pieceCount;
	uint8_t* cornerBone; // what each corner's transparency goes by when animated, or NULL
	uint32_t indexCount, cornerCount;
	int centreX, centreY, scale; // fitted to the canvas from the resting pose, scale in 256ths
} HeadMesh;

// Without textures it is all in their average colours.
int head_prepare(ModelSource* s, const uint32_t* palette, const SceneBase* model, int textured, HeadMesh* out);
void head_free(HeadMesh* mesh);

// Turns what head_draw draws, for models that face the viewer. A negative value goes back to the turn heads use.
void head_set_yaw(int yaw);

// Draws into a square canvas of pixels, which the caller clears. Canvases can be up to 96 pixels across.
void head_draw(const HeadMesh* mesh, const int32_t* vx, const int32_t* vy, const int32_t* vz, int vertexCount, uint32_t* pixels, int size);

// Where a corner is on its texture, 1024 to the whole of it. colour is its four bytes.
static inline void icon_texture_place(const uint8_t* colour, int across, int* u, int* v) {
	*u = across;
	*v = (colour[1] | colour[2] << 8) - MESH_TEXTURE_MIDDLE;
}

// The colour there in the given light, or 0 for a hole.
static inline uint32_t icon_texel(const TexturePixels* t, int u, int v, int light) {
	int down = t->size == 128 ? 3 : 4, mask = t->size - 1;
	const uint8_t* c = t->rgb + (((v >> down) & mask) * t->size + ((u >> down) & mask)) * 3;
	if (!t->opaque && !(c[0] | c[1] | c[2])) return 0;
	uint32_t rgb = (uint32_t)(c[0] * light / 255) << 16 | (uint32_t)(c[1] * light / 255) << 8 | (uint32_t)(c[2] * light / 255);
	return rgb ? rgb : 1;
}

#endif
