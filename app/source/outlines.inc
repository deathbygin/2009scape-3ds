// NPC Highlight: a line round NPCs, enemies and other players, each in a colour of its own.
//
// Drawing everyone again for every side of the line would cost far too many triangles in a crowd. Instead each character leaves
// a number in the stencil buffer where it can be seen, which costs nothing. That buffer is then copied to where it can be read as
// a texture, and the place of each character on the screen is drawn from it a few times, moved by a pixel or so, in one
// colour, and only where the number is right and the character itself is not. So the line follows any shape, pose and hole.
// Those nearer have higher numbers, and a line never goes over anyone nearer.
//
// The copy lies in the picture of the other screen. The processor draws that one, so the GPU's own is not used.

#define OUTLINE_TEX 256 // rows in each of the two textures, since one buffer of the smaller screen has no room for the whole picture
#define OUTLINE_MOST 255 // the numbers there are
#define OUTLINE_GROUPS 3
#define OUTLINE_COLOURS 10
#define OUTLINE_SIDES 28
enum { OUTLINE_NPC, OUTLINE_ENEMY, OUTLINE_PLAYER };

static const u32 OUTLINE_RGB[OUTLINE_COLOURS] = {0xFFE01E, 0xFF8C1A, 0xFF2828, 0xFF28F0, 0xB060FF, 0x3C78FF, 0x28E0FF, 0x3CE03C, 0xFFFFFF, 0x101010};
static const u8 OUTLINE_USUAL[OUTLINE_GROUPS] = {0, 2, 6}; // yellow, red and light blue

// How far the picture is moved for each. The first 4 make a line of one pixel, 12 of two, and all of three.
static const s8 OUTLINE_MOVES[OUTLINE_SIDES][2] = {
	{1, 0}, {-1, 0}, {0, 1}, {0, -1},
	{1, 1}, {-1, 1}, {1, -1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2},
	{2, 1}, {-2, 1}, {2, -1}, {-2, -1}, {1, 2}, {-1, 2}, {1, -2}, {-1, -2}, {2, 2}, {-2, 2}, {2, -2}, {-2, -2}, {3, 0}, {-3, 0}, {0, 3}, {0, -3},
};

typedef struct {
	u8 number, group;
	s16 left, low, right, high; // in the pixels of the GPU's picture, which lies on its side: left is the bottom of the screen
	float depth, falls;
} Outline;

static Outline outlines[OUTLINE_MOST];
static int outlineCount = 0;
static u8 outlineNpcs[NET_MAX_NPCS], outlinePlayers[NET_MAX_PLAYERS], outlineSelf; // their numbers in this picture
static shaderProgram_s outlineProgram;
static int uLoc_spot, uLoc_shown, uLoc_texel, uLoc_plane;
static u8* outlineCorners = NULL;
static long outlinePixels = 0; // that the GPU looked at for the last picture, for the self-test
static int outlineRowsCopied = 0;

static void outlinesInit(void) {
	static const u8 CORNERS[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
	outlineCorners = linearAlloc((OUTLINE_SIDES * 6 + 3) * VERT_SIZE); // and three for depthTwice
	if (!outlineCorners) return;
	memset(outlineCorners, 0, (OUTLINE_SIDES * 6 + 3) * VERT_SIZE);
	for (int i = 0; i < OUTLINE_SIDES * 6; i++) { // laid out as all other vertices are
		s16* v = (s16*)(void*)(outlineCorners + i * VERT_SIZE);
		v[0] = CORNERS[i % 6][0];
		v[1] = CORNERS[i % 6][1];
		v[2] = OUTLINE_MOVES[i / 6][0];
		v[3] = OUTLINE_MOVES[i / 6][1];
	}
	DVLB_s* dvlb = DVLB_ParseFile((u32*)oshader_shbin, oshader_shbin_size);
	shaderProgramInit(&outlineProgram);
	shaderProgramSetVsh(&outlineProgram, &dvlb->DVLE[0]);
	uLoc_spot = shaderInstanceGetUniformLocation(outlineProgram.vertexShader, "spot");
	uLoc_shown = shaderInstanceGetUniformLocation(outlineProgram.vertexShader, "shown");
	uLoc_texel = shaderInstanceGetUniformLocation(outlineProgram.vertexShader, "texel");
	uLoc_plane = shaderInstanceGetUniformLocation(outlineProgram.vertexShader, "plane");
}

static bool outlinesWanted(void) {
	return prefs[PREF_OUTLINE] && outlineCorners && !(prefs[PREF_OUTLINE_NO_NPCS] && prefs[PREF_OUTLINE_NO_ENEMIES] && prefs[PREF_OUTLINE_NO_PLAYERS]);
}

// With lines on, a real 3DS now and then draws the first thing of a new list of commands with the depth test of what came before.
// Then the text stays behind its own shadow, and leaves are lost behind the ground. Measured on the console: with this, which
// gives the same again after a triangle without any size, it was not seen. The emulator never does it.
static void depthTwice(bool test, GPU_TESTFUNC how, GPU_WRITEMASK what) {
	C3D_DepthTest(test, how, what);
	if (!outlinesWanted()) return;
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, outlineCorners + OUTLINE_SIDES * 6 * VERT_SIZE, VERT_SIZE, 2, 0x10);
	C3D_DrawArrays(GPU_TRIANGLES, 0, 3);
	C3D_DepthTest(test, how, what);
}

// The place in the list of colours. The pref is one more than that, or 0 for how it is at first.
static int outlineColour(int group) {
	int chosen = prefs[PREF_OUTLINE_COLOUR + group];
	return chosen > 0 && chosen <= OUTLINE_COLOURS ? chosen - 1 : OUTLINE_USUAL[group];
}

static bool npcIsEnemy(const NpcDef* d) {
	for (int op = 0; op < 5; op++) if (d->ops[op] && strcasecmp(d->ops[op], "Attack") == 0) return true;
	return false;
}

// -1 for those without a line. NPCs that cannot be pressed are only there for show.
static int outlineGroup(const NetNpc* n) {
	if (n == &net.self) return -1;
	int group = OUTLINE_PLAYER;
	if (n >= net.npcs && n < net.npcs + NET_MAX_NPCS) {
		const NpcDef* d = npcHere(n->type) ? npcShown(n->type) : NULL;
		if (!d || !d->interactive) return -1;
		group = npcIsEnemy(d) ? OUTLINE_ENEMY : OUTLINE_NPC;
	}
	return prefs[PREF_OUTLINE_NO_NPCS + group] ? -1 : group;
}

static u8* outlineNumber(const NetNpc* n) {
	return n == &net.self ? &outlineSelf : n >= net.npcs && n < net.npcs + NET_MAX_NPCS ? &outlineNpcs[n - net.npcs] : &outlinePlayers[n - net.players];
}

typedef struct {
	float depth;
	u8* number;
} OutlineOrder;

static int outlineNearer(const void* a, const void* b) {
	float x = ((const OutlineOrder*)a)->depth, y = ((const OutlineOrder*)b)->depth;
	return x < y ? -1 : x > y;
}

static int outlineFirst(const void* a, const void* b) {
	return ((const Outline*)b)->number - ((const Outline*)a)->number;
}

// Gives everyone who may be in view a number, also those without a line, who can stand in front of one. Before they are drawn.
static void outlinesBegin(float limit) {
	static OutlineOrder order[NET_MAX_NPCS + NET_MAX_PLAYERS + 1];
	int count = 0;
	bool any = false;
	outlineCount = 0;
	outlinePixels = outlineRowsCopied = 0;
	outlining = false;
	if (!outlinesWanted()) return;
	for (int i = -1; i < net.npcCount + net.playerCount; i++) {
		const NetNpc* n = i < 0 ? &net.self : i < net.npcCount ? &net.npcs[i] : &net.players[i - net.npcCount];
		u8* number = outlineNumber(n);
		*number = 0;
		if (!n->placed || !n->hasModel) continue;
		float x = n->viewX - targetX, z = -n->viewY - targetZ;
		if (x * x + z * z > limit * limit) continue;
		float depth = (n->viewX - viewTest.eyeX) * viewTest.fX + (groundHeight(net.plane, n->viewX, n->viewY) - viewTest.eyeY) * viewTest.fY + (-n->viewY - viewTest.eyeZ) * viewTest.fZ;
		if (depth < -4) continue;
		order[count++] = (OutlineOrder){depth, number};
		any = any || outlineGroup(n) >= 0;
	}
	if (!any) return;
	qsort(order, (size_t)count, sizeof(order[0]), outlineNearer);
	for (int i = 0; i < count && i < OUTLINE_MOST; i++) *order[i].number = (u8)(OUTLINE_MOST - i);
	outlining = true;
}

// Before one of them is drawn.
static void outlineMark(const NetNpc* n) {
	C3D_StencilTest(true, GPU_ALWAYS, *outlineNumber(n), 0xFF, 0xFF);
	C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, GPU_STENCIL_REPLACE);
}

static void onPicture(const C3D_Mtx* m, float x, float y, float z, int rows, float* px, float* py, float* depth, float* far) {
	C3D_FVec at = Mtx_MultiplyFVec4(m, FVec4_New(x, y, z, 1.0f));
	*far = at.w;
	*depth = at.z;
	float one = at.w > 0.05f ? 1.0f / at.w : 1.0f;
	*px = (at.x * one + 1.0f) * 120.0f;
	*py = (at.y * one + 1.0f) * 0.5f * (float)rows;
}

// After one of them was drawn, with the matrix it was drawn with. mvp is that of the world.
static void outlineAdd(const NetNpc* n, const NpcModel* m, const void* pose, const C3D_Mtx* mvp) {
	const int group = outlineGroup(n), number = *outlineNumber(n), rows = gameOnBottom ? 320 : 400;
	if (group < 0 || !number || outlineCount == OUTLINE_MOST) return;
	const s16* reach = pose == m->restPose ? m->restReach : (const s16*)(const void*)((const u8*)pose - 16);
	float left = 240, right = 0, low = (float)rows, high = 0, px, py, depth, far;
	for (int i = 0; i < 8; i++) {
		onPicture(&bodyMvp, reach[i & 1], reach[4 + (i >> 1 & 1)], reach[2 + (i >> 2)], rows, &px, &py, &depth, &far);
		if (far < 0.1f) { // partly behind the eye: it may be anywhere
			left = low = 0;
			right = 240;
			high = (float)rows;
			break;
		}
		left = fminf(left, px);
		right = fmaxf(right, px);
		low = fminf(low, py);
		high = fmaxf(high, py);
	}
	Outline* o = &outlines[outlineCount];
	o->left = (s16)(left < 1 ? 0 : floorf(left) - 1);
	o->low = (s16)(low < 1 ? 0 : floorf(low) - 1);
	o->right = (s16)(right > 239 ? 240 : ceilf(right) + 1);
	o->high = (s16)(high > (float)rows - 1 ? rows : ceilf(high) + 1);
	if (o->left >= o->right || o->low >= o->high) return;
	// The line is as far away as an upright board right in front of them, so that what they stand behind covers it, and the
	// ground at their feet does not.
	int size = 1;
	if (group != OUTLINE_PLAYER) size = npcShown(n->type)->size;
	else if (net.looks[n->index].size > 1) size = net.looks[n->index].size;
	float toX = viewTest.eyeX - n->viewX, toZ = viewTest.eyeZ + n->viewY, away = sqrtf(toX * toX + toZ * toZ), front = 0.45f * (float)size;
	if (front > away * 0.5f) front = away * 0.5f;
	if (away > 0.01f) {
		toX *= front / away;
		toZ *= front / away;
	}
	float ground = standHeight(net.plane, n->viewX, n->viewY), x = (n->viewX + toX) * 128.0f, z = (n->viewY - toZ) * 128.0f, feet, top, feetDepth, topDepth;
	onPicture(mvp, x, -ground * 128.0f, z, rows, &feet, &py, &feetDepth, &far);
	onPicture(mvp, x, -(ground + 1.0f) * 128.0f, z, rows, &top, &py, &topDepth, &far);
	o->falls = far > 0.1f && fabsf(top - feet) > 1.0f ? (topDepth - feetDepth) / (top - feet) : 0;
	o->depth = feetDepth - o->falls * feet;
	float first = o->depth + o->falls * (float)(o->left - 3), last = o->depth + o->falls * (float)(o->right + 3);
	if (fminf(first, last) < -SKY_NEAR * 0.98f || fmaxf(first, last) > 0) { // it would be cut off there
		o->falls = 0;
		o->depth = fmaxf(-SKY_NEAR * 0.98f, fminf(feetDepth, -0.001f));
	}
	o->number = (u8)number;
	o->group = (u8)group;
	outlineCount++;
}

// A texture that is somewhere already.
static void outlineTexture(C3D_Tex* t, void* data) {
	memset(t, 0, sizeof(*t));
	t->data = data;
	t->fmt = GPU_RGBA8;
	t->size = OUTLINE_TEX * OUTLINE_TEX * 4;
	t->width = t->height = OUTLINE_TEX;
	C3D_TexSetFilter(t, GPU_NEAREST, GPU_NEAREST);
	C3D_TexSetWrap(t, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
}

// After everyone is drawn, and before what lies on the ground and the effects, which can be in front of a line. True if there were any.
static bool outlinesDraw(void) {
	static C3D_Tex textures[2];
	if (!outlining) return false;
	outlining = false;
	C3D_StencilTest(false, GPU_ALWAYS, 0, 0xFF, 0);
	if (!outlineCount || commandsUsed() > CMDBUF_LIMIT) return false;
	const int rows = gameOnBottom ? 320 : 400, sides = prefs[PREF_OUTLINE_WIDTH] == 1 ? 28 : prefs[PREF_OUTLINE_WIDTH] == 2 ? 4 : 12;
	const C3D_FrameBuf *own = &(gameOnBottom ? targetBottom : targetTop)->frameBuf, *idle = &(gameOnBottom ? targetTop : targetBottom)->frameBuf;
	bool used[2] = {false, false};
	for (int half = 0; half < 2; half++) {
		// Rows are kept from the top down, and the places count from the bottom up. The second texture has the last rows of the
		// picture, and is for those the first has not.
		for (int i = 0; i < outlineCount && !used[half]; i++) used[half] = half ? outlines[i].low < rows - OUTLINE_TEX : outlines[i].high > rows - OUTLINE_TEX;
		if (!used[half]) continue;
		u8* to = half ? idle->depthBuf : idle->colorBuf;
		outlineTexture(&textures[half], to);
		// Eight rows at a time, as the GPU has them in blocks. A texture is a little wider than the picture. All of its rows are
		// copied, needed or not: the emulator stretches what it has over the whole texture when there are fewer.
		C3D_SyncTextureCopy((u32*)(void*)((u8*)own->depthBuf + (half ? rows - OUTLINE_TEX : 0) * 240 * 4), GX_BUFFER_DIM(240 * 8 * 4 >> 4, 0), (u32*)(void*)to,
			GX_BUFFER_DIM(240 * 8 * 4 >> 4, (OUTLINE_TEX - 240) * 8 * 4 >> 4), OUTLINE_TEX * 240 * 4, GX_TRANSFER_RAW_COPY(1));
		outlineRowsCopied += OUTLINE_TEX;
	}

	C3D_BindProgram(&outlineProgram);
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, outlineCorners, VERT_SIZE, 2, 0x10);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
	C3D_StencilOp(GPU_STENCIL_KEEP, GPU_STENCIL_KEEP, GPU_STENCIL_KEEP);
	C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_shown, 2.0f / 240.0f, 2.0f / (float)rows, -1.0f, -1.0f);
	// Read as a colour, the number is the red of a pixel and the rest is its depth.
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, 0, 0);
	C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, 0, 0);
	C3D_TexEnvOpAlpha(env, GPU_TEVOP_A_SRC_R, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	u32 colours[OUTLINE_GROUPS];
	for (int i = 0; i < OUTLINE_GROUPS; i++) {
		u32 rgb = OUTLINE_RGB[outlineColour(i)];
		colours[i] = 0xFF000000u | (rgb >> 16 & 255) | (rgb & 0xFF00) | (rgb & 255) << 16;
	}
	// The nearest first, so that those are not the ones without a line should there be no room for more commands.
	qsort(outlines, (size_t)outlineCount, sizeof(outlines[0]), outlineFirst);
	const int split = rows - OUTLINE_TEX;
	int bound = -1;
	for (int i = 0; i < outlineCount; i++) {
		const Outline* o = &outlines[i];
		C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_plane, o->depth, o->falls, 0, 0);
		C3D_TexEnvColor(C3D_GetTexEnv(0), colours[o->group]);
		C3D_AlphaTest(true, GPU_EQUAL, o->number);
		C3D_StencilTest(true, GPU_GREATER, o->number, 0xFF, 0); // only over what is further away, and not over themselves
		for (int half = 0; half < 2; half++) {
			int low = !half && o->low < split ? split : o->low, high = half && o->high > split ? split : o->high;
			if (low >= high || commandsUsed() > CMDBUF_LIMIT) continue;
			if (bound != half) {
				C3D_TexBind(0, &textures[half]);
				C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_texel, 1.0f / OUTLINE_TEX, 1.0f / OUTLINE_TEX, 0, half ? 0 : -(float)split / OUTLINE_TEX);
				bound = half;
			}
			C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_spot, o->left, (float)low, (float)(o->right - o->left), (float)(high - low));
			C3D_DrawArrays(GPU_TRIANGLES, 0, sides * 6);
			drawCalls++;
			outlinePixels += (long)(o->right - o->left) * (high - low) * sides;
		}
	}
	C3D_StencilTest(false, GPU_ALWAYS, 0, 0xFF, 0);
	C3D_AlphaTest(false, GPU_ALWAYS, 0);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	C3D_CullFace(GPU_CULL_BACK_CCW);
	if (!airOff) C3D_FogGasMode(GPU_FOG, GPU_PLAIN_DENSITY, false);
	env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
	C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
	C3D_TexBind(0, NULL);
	C3D_BindProgram(&gameProgram);
	worldAgain();
	return true;
}
