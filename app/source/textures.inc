#include <fcntl.h>
#include <unistd.h>

// Textures on the ground, on scenery, and on people and items. The cache only has the steps that draw them, so they are
// drawn once, the first time the program starts, and kept in a file on the SD card. They are used from video memory.

#define TEXTURES_FILE "sdmc:/3ds/rs3ds/textures.bin"
#define TEXTURES_MAGIC 0x31585452u // RTX1
#define TEXTURES_MAX 128
#define TEXTURES_POWER 0.7 // the brightness they are kept at
#define TEXTURES_LIGHT 96  // a usual light, for the average colour shown until a texture is there

typedef struct {
	u32 magic, mark, count, size;
} TextureHeader;

typedef struct {
	TextureInfo info;
	u32 at; // in the file
	C3D_Tex tex;
	bool made, filled, fresh;
} GameTexture;

static GameTexture gameTextures[TEXTURES_MAX];
static int textureCount = 0, texturesFresh = 0;
static u8 textureSlots[TEXTURE_MOST]; // one more than its place above, 0 if there is none
static shaderProgram_s textureProgram;
static int uLoc_shift;
static bool textureProgramMade = false, alphaTestHeld = false, textureCut = false, fadedSkipped = false;
static int textureNow = -1; // what the GPU is set to draw with
static long textureSwitches = 0, texturesMissing = 0, texturesMakeMs = 0, texturesLoadMs = 0, texturesReadMs = 0;
static u16* textureRoom = NULL; // where they are put together for the GPU
static int texturesFile = -1; // stays open while all of them are read
static bool texturesOff = false; // for comparisons in the self-test

// What the file depends on: the list of textures, which any change to the cache changes.
static u32 texturesMark(void) {
	Js5Buffer file;
	if (js5_read_group(&world.cache, 26, 0, NULL, &file) != 0) return 0;
	u32 mark = 2166136261u;
	for (size_t i = 0; i < file.size; i++) mark = (mark ^ file.data[i]) * 16777619u;
	free(file.data);
	return mark ? mark : 1;
}

static bool texturesReadList(u32 mark) {
	FILE* f = fopen(TEXTURES_FILE, "rb");
	if (!f) return false;
	TextureHeader h;
	static TextureInfo list[TEXTURES_MAX];
	bool good = fread(&h, sizeof(h), 1, f) == 1 && h.magic == TEXTURES_MAGIC && h.mark == mark && h.count <= TEXTURES_MAX && fread(list, sizeof(TextureInfo), h.count, f) == h.count;
	fseek(f, 0, SEEK_END);
	if (good) good = (u32)ftell(f) == h.size;
	fclose(f);
	if (!good) return false;
	u32 at = sizeof(h) + h.count * sizeof(TextureInfo);
	for (u32 i = 0; i < h.count; i++) {
		if (list[i].id >= TEXTURE_MOST || (list[i].size != 64 && list[i].size != 128)) return false;
		gameTextures[i].info = list[i];
		gameTextures[i].at = at;
		at += (u32)list[i].size * list[i].size * 3;
		textureSlots[list[i].id] = (u8)(i + 1);
	}
	textureCount = (int)h.count;
	return at == h.size;
}

// Draws them all and writes the file. It is only given its name when it is complete.
static bool texturesMake(u32 mark) {
	TextureSet set;
	if (js5_load_index(&world.cache, 9) != 0 || texture_open(&set, &world.cache) != 0) return false;
	int total = 0, done = 0;
	for (u32 i = 0; i < set.count; i++) total += set.used[i];
	static TextureInfo list[TEXTURES_MAX];
	u32* pixels = malloc(128 * 128 * 4);
	FILE* f = total <= TEXTURES_MAX && pixels ? fopen(TEXTURES_FILE ".new", "wb") : NULL;
	bool good = f != NULL;
	TextureHeader h = {TEXTURES_MAGIC, mark, (u32)total, (u32)(sizeof(h) + (size_t)total * sizeof(TextureInfo))};
	if (good) good = fwrite(&h, sizeof(h), 1, f) == 1 && fwrite(list, sizeof(TextureInfo), (size_t)total, f) == (size_t)total;
	for (u32 i = 0; i < set.count && good; i++) {
		if (!set.used[i]) continue;
		if (done % 4 == 0) {
			char line[64];
			snprintf(line, sizeof(line), "Drawing the textures: %d of %d", done, total);
			loadingTo(line, "This is only needed the first time.", 16 + (total ? done * 44 / total : 0));
		}
		TextureInfo* info = &list[done++];
		if (texture_make(&set, (int)i, TEXTURES_POWER, pixels, info) != 0) {
			good = false;
			break;
		}
		size_t count = (size_t)info->size * info->size;
		u8* out = (u8*)pixels; // packed in place
		for (size_t k = 0; k < count; k++) {
			u32 c = pixels[k];
			out[k * 3] = (u8)(c >> 16);
			out[k * 3 + 1] = (u8)(c >> 8);
			out[k * 3 + 2] = (u8)c;
		}
		good = fwrite(out, 3, count, f) == count;
		h.size += (u32)count * 3;
	}
	if (good) good = fseek(f, 0, SEEK_SET) == 0 && fwrite(&h, sizeof(h), 1, f) == 1 && fwrite(list, sizeof(TextureInfo), (size_t)total, f) == (size_t)total;
	if (f && fclose(f) != 0) good = false;
	free(pixels);
	texture_close(&set);
	remove(good ? TEXTURES_FILE : TEXTURES_FILE ".new");
	return good && rename(TEXTURES_FILE ".new", TEXTURES_FILE) == 0;
}

// Reads one as red, green and blue bytes, in the brightness chosen now.
static bool textureRead(const GameTexture* t, u8* out) {
	long t0 = nowMs();
	// Straight from the file, since the C library would fetch it in small pieces.
	int f = texturesFile >= 0 ? texturesFile : open(TEXTURES_FILE, O_RDONLY);
	if (f < 0) return false;
	size_t bytes = (size_t)t->info.size * t->info.size * 3;
	bool good = lseek(f, (off_t)t->at, SEEK_SET) == (off_t)t->at && read(f, out, bytes) == (ssize_t)bytes;
	if (f != texturesFile) close(f);
	texturesReadMs += nowMs() - t0;
	static u8 table[256];
	static int tableFor = -1;
	if (tableFor != prefs[PREF_BRIGHTNESS]) {
		tableFor = prefs[PREF_BRIGHTNESS];
		double power = brightnessPower(tableFor) / TEXTURES_POWER;
		for (int i = 0; i < 256; i++) table[i] = (u8)(pow(i / 255.0, power) * 255.0 + 0.5);
	}
	// Black means a hole, so nothing else may become black.
	for (size_t i = 0; good && i < bytes; i++) out[i] = out[i] && !table[out[i]] ? 1 : table[out[i]];
	return good;
}

// Colours the holes like what is around them, so that no dark edge shows where they are blended.
static void textureBleed(u8* p, int size) {
	for (int round = 0; round < 4; round++)
		for (int y = 0; y < size; y++)
			for (int x = 0; x < size; x++) {
				u8* at = p + (y * size + x) * 4;
				if (at[3]) continue;
				int sum[3] = {0}, found = 0;
				for (int k = 0; k < 4; k++) {
					const u8* n = p + (((y + (k == 0) - (k == 1)) & (size - 1)) * size + ((x + (k == 2) - (k == 3)) & (size - 1))) * 4;
					if (!n[3] && !(n[0] | n[1] | n[2])) continue;
					for (int c = 0; c < 3; c++) sum[c] += n[c];
					found++;
				}
				for (int c = 0; c < 3 && found; c++) at[c] = (u8)(sum[c] / found);
			}
}

// The GPU has pictures in blocks of 8 by 8, and inside those in Z order. The first row goes where the second number is nought.
static u16* textureTile(const u8* p, int size, bool opaque, u16* out) {
	for (int ty = 0; ty < size; ty += 8)
		for (int tx = 0; tx < size; tx += 8)
			for (int i = 0; i < 64; i++) {
				int x = tx + ((i & 1) | (i >> 1 & 2) | (i >> 2 & 4)), y = size - 1 - ty - ((i >> 1 & 1) | (i >> 2 & 2) | (i >> 3 & 4));
				const u8* c = p + (y * size + x) * 4;
				*out++ = opaque ? (u16)((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3) : (u16)((c[0] >> 3) << 11 | (c[1] >> 3) << 6 | (c[2] >> 3) << 1 | (c[3] >= 128));
			}
	return out;
}

static bool textureLoad(GameTexture* t) {
	const int size = t->info.size;
	const bool opaque = t->info.opaque;
	u8* p = malloc((size_t)size * size * 4);
	u16* room = textureRoom;
	bool good = p && room && textureRead(t, p + size * size);
	if (good) {
		const u8* from = p + size * size;
		for (int i = 0; i < size * size; i++, from += 3) { // the two overlap, but reading stays ahead
			u8 r = from[0], g = from[1], b = from[2];
			p[i * 4] = r;
			p[i * 4 + 1] = g;
			p[i * 4 + 2] = b;
			p[i * 4 + 3] = opaque || r || g || b ? 255 : 0;
		}
		if (!opaque) textureBleed(p, size);
		if (!t->made) {
			C3D_TexInitParams params = {(u16)size, (u16)size, (u8)C3D_TexCalcMaxLevel((u32)size, (u32)size), opaque ? GPU_RGB565 : GPU_RGBA5551, GPU_TEX_2D, true};
			t->made = C3D_TexInitWithParams(&t->tex, NULL, params);
			if (!t->made) {
				params.onVram = false;
				t->made = C3D_TexInitWithParams(&t->tex, NULL, params);
			}
			if (t->made) {
				C3D_TexSetFilter(&t->tex, GPU_LINEAR, GPU_LINEAR);
				C3D_TexSetFilterMipmap(&t->tex, GPU_LINEAR);
				C3D_TexSetWrap(&t->tex, GPU_REPEAT, GPU_REPEAT);
			}
		}
		good = t->made;
	}
	if (good) {
		u16* out = room;
		for (int s = size; s >= 8; s /= 2) {
			out = textureTile(p, s, opaque, out);
			for (int y = 0; y < s / 2; y++) // each smaller one is the average of the one before
				for (int x = 0; x < s / 2; x++)
					for (int c = 0; c < 4; c++) {
						const u8* q = p + (y * 2 * s + x * 2) * 4 + c;
						p[(y * (s / 2) + x) * 4 + c] = (u8)((q[0] + q[4] + q[s * 4] + q[s * 4 + 4] + 2) / 4);
					}
		}
		u32 bytes = (u32)((u8*)out - (u8*)room);
		GSPGPU_FlushDataCache(room, bytes);
		waitForGpu(); // it may be drawing with the old one
		t->filled = true;
		C3D_SyncTextureCopy((u32*)room, 0, (u32*)t->tex.data, 0, bytes, 8);
	}
	free(p);
	return good;
}

// Brings in the next one that is not up to date, if any. Not while a frame is being made.
static bool texturesStep(void) {
	if (texturesFresh >= textureCount) return false;
	for (int i = 0; i < textureCount; i++) {
		GameTexture* t = &gameTextures[i];
		if (t->fresh) continue;
		textureLoad(t); // one that cannot be brought in stays as it was
		t->fresh = true;
		texturesFresh++;
		return true;
	}
	texturesFresh = textureCount;
	return false;
}

// The colour to show for one that is not there, with red lowest.
static u32 textureAverage(int id) {
	int average = (u32)id < world.types.textureCount ? world.types.textureAverage[id] : 0;
	u32 rgb = world.palette[(average & 0xFF80) + (TEXTURES_LIGHT * (average & 127) >> 7)], out = 0xFF000000;
	for (int k = 0; k < 3; k++) {
		u32 v = (rgb >> (16 - 8 * k) & 0xFF) * 128 / TEXTURES_LIGHT;
		out |= (v > 255 ? 255 : v) << (8 * k);
	}
	return out;
}

// ---- reading them on the processor, for pictures of items and heads ----

#define TEXELS_KEPT 2
static struct {
	int id;
	long used;
	u8* rgb;
} texels[TEXELS_KEPT];
static long texelsClock = 0;

static bool textureTexels(int id, TexturePixels* out) {
	if (id < 0 || id >= TEXTURE_MOST) return false;
	const GameTexture* t = textureSlots[id] ? &gameTextures[textureSlots[id] - 1] : NULL;
	int at = 0;
	for (int i = 0; i < TEXELS_KEPT; i++) {
		if (texels[i].used && texels[i].id == id) {
			at = i;
			goto found;
		}
		if (texels[i].used < texels[at].used) at = i;
	}
	texels[at].id = -1;
	if (!texels[at].rgb) return false;
	if (!t || !textureRead(t, texels[at].rgb)) {
		u32 rgb = textureAverage(id);
		for (int i = 0; i < 128 * 128; i++) for (int k = 0; k < 3; k++) texels[at].rgb[i * 3 + k] = (u8)(rgb >> (8 * k));
	}
	texels[at].id = id;
found:
	texels[at].used = ++texelsClock;
	*out = (TexturePixels){texels[at].rgb, t ? t->info.size : 128, t ? t->info.opaque : 1};
	return true;
}

// ---- drawing with them ----

// Chooses what the next triangles are drawn with. -1 is no texture, which is how everything else expects to find it.
static void setTexture(int id) {
	if (id == textureNow) return;
	const GameTexture* t = id >= 0 && id < TEXTURE_MOST && textureSlots[id] ? &gameTextures[textureSlots[id] - 1] : NULL;
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	textureSwitches++;
	if ((textureNow < 0) != (id < 0)) {
		C3D_BindProgram(id < 0 ? &gameProgram : &textureProgram);
		worldAgain();
	}
	bool holes = t && !t->info.opaque;
	if (!alphaTestHeld && holes != textureCut) {
		// Hard edges, as in the original. Soft ones would show what is drawn so far, before the ground behind is there.
		textureCut = holes;
		C3D_AlphaTest(holes || fadedSkipped, holes || fadedSkipped ? GPU_GREATER : GPU_ALWAYS, holes ? 110 : 0);
		if (holes) C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
		else C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
	}
	C3D_TexEnvInit(env);
	textureNow = id;
	if (id < 0) {
		C3D_TexBind(0, NULL);
		C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, 0, 0);
		C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
		return;
	}
	float moveU = 0, moveV = 0;
	if (t && t->filled && !texturesOff) {
		C3D_TexBind(0, (C3D_Tex*)&t->tex);
		C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR, 0);
		if (t->info.moveU || t->info.moveV) { // whole pixels, as many as client cycles have gone by
			u32 cycles = ripplesHeld ? 0 : (u32)nowMs() / 20u, mask = t->info.size - 1u;
			moveU = (float)(cycles * (u32)(s32)t->info.moveU & mask) / (float)t->info.size;
			moveV = (float)(cycles * (u32)(s32)t->info.moveV & mask) / (float)t->info.size;
		}
	} else {
		C3D_TexBind(0, NULL);
		C3D_TexEnvSrc(env, C3D_Both, GPU_CONSTANT, GPU_PRIMARY_COLOR, 0);
		C3D_TexEnvColor(env, textureAverage(id));
		texturesMissing++;
	}
	C3D_TexEnvFunc(env, C3D_Both, GPU_MODULATE);
	C3D_FVUnifSet(GPU_VERTEX_SHADER, uLoc_shift, moveU, moveV - (float)MESH_TEXTURE_MIDDLE / MESH_TEXTURE_UNIT, 0.0f, 1.0f);
}

// What has faded away altogether must not hide what is behind it. Only with no texture chosen.
static void skipFaded(bool on) {
	fadedSkipped = on;
	C3D_AlphaTest(on, on ? GPU_GREATER : GPU_ALWAYS, 0);
}

// Draws something of one mesh, whose vertices are already chosen. Without indices the pieces count vertices.
static void drawPieces(const MeshPiece* pieces, int count, const u16* indices) {
	for (int i = 0; i < count; i++) {
		if (pieces[i].count == 0) continue;
		setTexture(pieces[i].texture);
		if (indices) C3D_DrawElements(GPU_TRIANGLES, (int)pieces[i].count, C3D_UNSIGNED_SHORT, indices + pieces[i].start);
		else C3D_DrawArrays(GPU_TRIANGLES, (int)pieces[i].start, (int)pieces[i].count);
		lampWork += pieces[i].count * (u32)lampsBound;
		drawCalls++;
	}
	setTexture(-1);
}

static bool textureHasHoles(int id) {
	return id >= 0 && id < TEXTURE_MOST && textureSlots[id] && !gameTextures[textureSlots[id] - 1].info.opaque;
}

static void texturesInit(void) {
	if (!textureProgramMade) {
		DVLB_s* dvlb = DVLB_ParseFile((u32*)gshader_shbin, gshader_shbin_size);
		shaderProgramInit(&textureProgram);
		shaderProgramSetVsh(&textureProgram, &dvlb->DVLE[0]);
		uLoc_shift = shaderInstanceGetUniformLocation(textureProgram.vertexShader, "shift");
		textureProgramMade = true;
	}
	// Set aside for good, because later there may be no room.
	textureRoom = linearAlloc(128 * 128 * 2 * 3 / 2);
	for (int i = 0; i < TEXELS_KEPT; i++) texels[i].rgb = linearAlloc(128 * 128 * 3);
	long t0 = nowMs();
	u32 mark = texturesMark();
	if (!texturesReadList(mark)) {
		memset(textureSlots, 0, sizeof(textureSlots));
		textureCount = 0;
		if (texturesMake(mark)) texturesReadList(mark);
	}
	loadingTo("Loading the textures", NULL, 62);
	long t1 = nowMs();
	texturesFile = open(TEXTURES_FILE, O_RDONLY);
	while (texturesStep()) {}
	if (texturesFile >= 0) close(texturesFile);
	texturesFile = -1;
	texture_pixels_hook = textureTexels;
	texturesMakeMs = t1 - t0;
	texturesLoadMs = nowMs() - t1;
}

// Another brightness was chosen. They are brought in again one after the other, and the old ones are shown until then.
static void texturesRelight(void) {
	for (int i = 0; i < textureCount; i++) gameTextures[i].fresh = false;
	for (int i = 0; i < TEXELS_KEPT; i++) texels[i].id = -1;
	texturesFresh = 0;
}
