#include "js5.h"

#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define SECTOR_SIZE 520
#define SECTOR_DATA 512
#define SECTOR_HEADER 8
#define MAX_UNPACKED (16u * 1024 * 1024) // far more than any real group

void (*js5_lock_hook)(int lock) = NULL;
int (*js5_ready_hook)(int archive, uint32_t group, Js5Buffer* out) = NULL;

static void lock_files(int lock) {
	if (js5_lock_hook) js5_lock_hook(lock);
}

static uint32_t crcTable[256];
static int crcReady = 0;

uint32_t js5_crc32(const uint8_t* data, size_t size) {
	if (!crcReady) {
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
			crcTable[i] = c;
		}
		crcReady = 1;
	}
	uint32_t crc = 0xFFFFFFFFu;
	for (size_t i = 0; i < size; i++) crc = crc >> 8 ^ crcTable[(crc ^ data[i]) & 0xFF];
	return ~crc;
}

static int open_files(Js5Cache* cache, const char* file) {
	char path[512];
	const char* dir = cache->dir;
	cache->master = NULL;
	snprintf(path, sizeof(path), "%s/%s", dir, file);
	cache->data = fopen(path, "rb");
	if (!cache->data) {
		snprintf(cache->error, sizeof(cache->error), "cannot open %s (errno %d)", file, errno);
		return -1;
	}
	setvbuf(cache->data, NULL, _IOFBF, 4096);
	fseek(cache->data, 0, SEEK_END);
	cache->sectors = cache->firstSector + ftell(cache->data) / SECTOR_SIZE;
	cache->dataPosition = -1;
	snprintf(path, sizeof(path), "%s/main_file_cache.idx255", dir);
	cache->master = fopen(path, "rb");
	if (!cache->master) {
		snprintf(cache->error, sizeof(cache->error), "cannot open main_file_cache.idx255 (errno %d)", errno);
		return -2;
	}
	return 0;
}

int js5_open(Js5Cache* cache, const char* dir) {
	memset(cache, 0, sizeof(*cache));
	snprintf(cache->dir, sizeof(cache->dir), "%s", dir);
	return open_files(cache, "main_file_cache.dat2");
}

int js5_open_piece(Js5Cache* cache, const char* dir, const char* file, long firstSector) {
	memset(cache, 0, sizeof(*cache));
	snprintf(cache->dir, sizeof(cache->dir), "%s", dir);
	cache->firstSector = firstSector;
	return open_files(cache, file);
}

static FILE* index_file(Js5Cache* cache, int archive) {
	if (archive < 0 || archive >= JS5_MAX_ARCHIVES) return NULL;
	if (cache->idx[archive]) return cache->idx[archive];
	if (cache->openCount == JS5_MAX_OPEN_INDEXES) {
		int oldest = cache->openList[cache->openNext];
		fclose(cache->idx[oldest]);
		cache->idx[oldest] = NULL;
		cache->openCount--;
	}
	char path[300];
	snprintf(path, sizeof(path), "%s/main_file_cache.idx%d", cache->dir, archive);
	FILE* f = fopen(path, "rb");
	if (!f) {
		snprintf(cache->error, sizeof(cache->error), "cannot open main_file_cache.idx%d (errno %d)", archive, errno);
		return NULL;
	}
	cache->idx[archive] = f;
	cache->openList[cache->openNext] = archive;
	cache->openNext = (cache->openNext + 1) % JS5_MAX_OPEN_INDEXES;
	cache->openCount++;
	if (cache->openCount > cache->peakOpen) cache->peakOpen = cache->openCount;
	return f;
}

int js5_has_archive(Js5Cache* cache, int archive) {
	lock_files(1);
	int found = index_file(cache, archive) != NULL;
	lock_files(0);
	return found;
}

void js5_free_index(Js5Index* index) {
	if (!index->groups) return;
	for (uint32_t i = 0; i < index->capacity; i++) {
		free(index->groups[i].fileIds);
		free(index->groups[i].fileHashes);
	}
	free(index->groups);
	memset(index, 0, sizeof(*index));
}

// Where each model is, kept in memory, since looking it up on the card takes as long as reading the model.
#define INDEX_KEPT 7
static uint8_t* keptIndex = NULL;
static uint32_t keptCount = 0;
static const Js5Cache* keptOf = NULL; // the cache it is of, or that it could not be had for
long js5_written = 0; // how often files were changed, for those who keep some

static void forget_index(void) {
	free(keptIndex);
	keptIndex = NULL;
	keptOf = NULL;
}

void js5_close(Js5Cache* cache) {
	for (int i = 0; i < JS5_MAX_ARCHIVES; i++) {
		js5_free_index(&cache->index[i]);
		if (cache->idx[i]) fclose(cache->idx[i]);
	}
	if (keptOf == cache) forget_index();
	if (cache->master) fclose(cache->master);
	if (cache->data) fclose(cache->data);
	memset(cache, 0, sizeof(*cache));
}

static void keep_index(const Js5Cache* cache, FILE* idx) {
	forget_index();
	keptOf = cache;
	if (fseek(idx, 0, SEEK_END) != 0) return;
	long size = ftell(idx);
	if (size < 6 || size > 1 << 20 || !(keptIndex = malloc((size_t)size))) return;
	keptCount = (uint32_t)size / 6;
	if (fseek(idx, 0, SEEK_SET) == 0 && fread(keptIndex, 1, (size_t)size, idx) == (size_t)size) return;
	free(keptIndex);
	keptIndex = NULL;
}

static int read_from(Js5Cache* cache, FILE* idx, int archive, uint32_t group, Js5Buffer* out) {
	uint8_t entry[6];
	if (!idx || !cache->data) return -1;
	if (archive == INDEX_KEPT && keptOf != cache && idx == cache->idx[archive]) keep_index(cache, idx);
	if (archive == INDEX_KEPT && keptIndex && keptOf == cache) {
		if (group >= keptCount) return -1;
		memcpy(entry, keptIndex + (size_t)group * 6, 6);
	} else if (fseek(idx, (long)group * 6, SEEK_SET) != 0 || fread(entry, 1, 6, idx) != 6) return -1;
	uint32_t size = entry[0] << 16 | entry[1] << 8 | entry[2];
	uint32_t sector = entry[3] << 16 | entry[4] << 8 | entry[5];
	if (size == 0 || sector == 0 || (long)sector > cache->sectors) return -2;
	uint8_t* data = malloc(size);
	if (!data) return -3;
	uint8_t block[SECTOR_SIZE];
	uint32_t done = 0, chunk = 0;
	while (done < size) {
		uint32_t want = size - done > SECTOR_DATA ? SECTOR_DATA : size - done;
		long position = ((long)sector - cache->firstSector) * SECTOR_SIZE;
		// Sectors are usually consecutive, and skipping the seek keeps the read buffer useful.
		if (sector == 0 || position < 0 || (position != cache->dataPosition && fseek(cache->data, position, SEEK_SET) != 0) ||
			fread(block, 1, want + SECTOR_HEADER, cache->data) != want + SECTOR_HEADER) {
			cache->dataPosition = -1;
			free(data);
			return -4;
		}
		cache->dataPosition = position + want + SECTOR_HEADER;
		uint32_t headerGroup = block[0] << 8 | block[1], headerChunk = block[2] << 8 | block[3];
		uint32_t next = block[4] << 16 | block[5] << 8 | block[6];
		if (headerGroup != (group & 0xFFFF) || headerChunk != (chunk & 0xFFFF) || block[7] != archive || (long)next > cache->sectors) {
			free(data);
			return -5;
		}
		memcpy(data + done, block + SECTOR_HEADER, want);
		done += want;
		chunk++;
		sector = next;
	}
	out->data = data;
	out->size = size;
	return 0;
}

int js5_read_raw(Js5Cache* cache, int archive, uint32_t group, Js5Buffer* out, uint32_t* versionOut) {
	if (archive < 0 || archive >= JS5_MAX_ARCHIVES) return -1;
	lock_files(1);
	int rc = read_from(cache, index_file(cache, archive), archive, group, out);
	lock_files(0);
	if (rc != 0) return rc;
	if (out->size < 2) {
		free(out->data);
		return -6;
	}
	if (versionOut) *versionOut = out->data[out->size - 2] << 8 | out->data[out->size - 1];
	out->size -= 2;
	return 0;
}

static uint32_t be32(const uint8_t* p) {
	return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static void tea_decrypt(uint8_t* data, size_t size, const int32_t* key) {
	size_t blocks = (size - 5) / 8;
	uint8_t* p = data + 5;
	for (size_t i = 0; i < blocks; i++, p += 8) {
		uint32_t sum = 0xC6EF3720u, v0 = be32(p), v1 = be32(p + 4);
		for (int r = 0; r < 32; r++) {
			v1 -= ((uint32_t)key[sum >> 11 & 3] + sum) ^ (v0 + (v0 >> 5 ^ v0 << 4));
			sum -= 0x9E3779B9u;
			v0 -= ((v1 >> 5 ^ v1 << 4) + v1) ^ ((uint32_t)key[sum & 3] + sum);
		}
		p[0] = v0 >> 24; p[1] = v0 >> 16; p[2] = v0 >> 8; p[3] = v0;
		p[4] = v1 >> 24; p[5] = v1 >> 16; p[6] = v1 >> 8; p[7] = v1;
	}
}

int js5_decompress(const Js5Buffer* raw, const int32_t* key, Js5Buffer* out) {
	if (raw->size < 5) return -1;
	uint8_t* in = raw->data;
	uint8_t* copy = NULL;
	if (key && (key[0] || key[1] || key[2] || key[3])) {
		copy = malloc(raw->size);
		if (!copy) return -2;
		memcpy(copy, raw->data, raw->size);
		tea_decrypt(copy, raw->size, key);
		in = copy;
	}
	int type = in[0], rc = 0;
	uint32_t len = be32(in + 1);
	out->data = NULL;
	out->size = 0;
	if (type == 0) {
		if ((size_t)len + 5 > raw->size) rc = -3;
		else if (!(out->data = malloc(len ? len : 1))) rc = -2;
		else {
			memcpy(out->data, in + 5, len);
			out->size = len;
		}
	} else {
		if (raw->size < 9 || (size_t)len + 9 > raw->size) rc = -3;
		else {
			uint32_t outLen = be32(in + 5);
			// A group read with the wrong key gives a nonsense length, which must not take the memory others need.
			if (outLen > MAX_UNPACKED) {
				free(copy);
				return -6;
			}
			if (!(out->data = malloc(outLen ? outLen : 1))) rc = -2;
			else {
				if (type == 1) rc = js5_bunzip2(in + 9, len, out->data, outLen);
				else if (type == 2) {
					if (len < 18 || in[9] != 0x1F || in[10] != 0x8B) rc = -4;
					else rc = js5_inflate(in + 19, len - 18, out->data, outLen);
				} else rc = -5;
				if (rc == 0) out->size = outLen;
				else {
					free(out->data);
					out->data = NULL;
				}
			}
		}
	}
	free(copy);
	return rc;
}

int js5_read_group(Js5Cache* cache, int archive, uint32_t group, const int32_t* key, Js5Buffer* out) {
	if (js5_ready_hook && !key && js5_ready_hook(archive, group, out)) return 0;
	Js5Buffer raw;
	int rc = js5_read_raw(cache, archive, group, &raw, NULL);
	if (rc != 0) return rc;
	rc = js5_decompress(&raw, key, out);
	free(raw.data);
	return rc;
}

typedef struct {
	const uint8_t* p;
	const uint8_t* end;
	int bad;
} Reader;

static uint32_t g1(Reader* r) {
	if (r->p + 1 > r->end) { r->bad = 1; return 0; }
	return *r->p++;
}
static uint32_t g2(Reader* r) {
	if (r->p + 2 > r->end) { r->bad = 1; return 0; }
	uint32_t v = r->p[0] << 8 | r->p[1];
	r->p += 2;
	return v;
}
static uint32_t g4(Reader* r) {
	if (r->p + 4 > r->end) { r->bad = 1; return 0; }
	uint32_t v = be32(r->p);
	r->p += 4;
	return v;
}

int js5_parse_index(const Js5Buffer* raw, Js5Index* index) {
	Js5Buffer data;
	int rc = js5_decompress(raw, NULL, &data);
	if (rc != 0) return rc;

	Reader r = {data.data, data.data + data.size, 0};
	uint32_t format = g1(&r);
	if (format != 5 && format != 6) {
		free(data.data);
		return -10;
	}
	if (format >= 6) g4(&r);
	uint32_t flags = g1(&r);
	uint32_t count = g2(&r);
	uint32_t* ids = malloc(sizeof(uint32_t) * (count ? count : 1));
	if (!ids) {
		free(data.data);
		return -11;
	}
	uint32_t delta = 0, maxId = 0;
	for (uint32_t i = 0; i < count; i++) {
		delta += g2(&r);
		ids[i] = delta;
		if (delta > maxId) maxId = delta;
	}
	index->capacity = count ? maxId + 1 : 0;
	index->count = count;
	index->named = flags != 0;
	index->groups = calloc(index->capacity ? index->capacity : 1, sizeof(Js5Group));
	if (!index->groups) {
		free(ids);
		free(data.data);
		return -11;
	}
	for (uint32_t i = 0; i < count; i++) index->groups[ids[i]].present = 1;
	if (flags) for (uint32_t i = 0; i < count; i++) index->groups[ids[i]].nameHash = g4(&r);
	for (uint32_t i = 0; i < count; i++) index->groups[ids[i]].crc = g4(&r);
	for (uint32_t i = 0; i < count; i++) index->groups[ids[i]].version = g4(&r);
	for (uint32_t i = 0; i < count; i++) index->groups[ids[i]].size = g2(&r);
	for (uint32_t i = 0; i < count; i++) {
		Js5Group* g = &index->groups[ids[i]];
		uint32_t fileDelta = 0, maxFile = 0;
		g->fileIds = malloc(sizeof(uint32_t) * (g->size ? g->size : 1));
		for (uint32_t f = 0; f < g->size && g->fileIds; f++) {
			fileDelta += g2(&r);
			g->fileIds[f] = fileDelta;
			if (fileDelta > maxFile) maxFile = fileDelta;
		}
		if (g->size && maxFile + 1 == g->size) {
			free(g->fileIds);
			g->fileIds = NULL;
		}
	}
	if (flags) {
		for (uint32_t i = 0; i < count; i++) {
			Js5Group* g = &index->groups[ids[i]];
			g->fileHashes = malloc(sizeof(uint32_t) * (g->size ? g->size : 1));
			for (uint32_t f = 0; f < g->size; f++) {
				uint32_t h = g4(&r);
				if (g->fileHashes) g->fileHashes[f] = h;
			}
		}
	}
	free(ids);
	free(data.data);
	return r.bad ? -12 : 0;
}

static int load_index(Js5Cache* cache, int archive) {
	if (cache->index[archive].groups) return 0;
	Js5Buffer raw;
	int rc = read_from(cache, cache->master, 255, (uint32_t)archive, &raw);
	if (rc != 0) return rc;
	rc = js5_parse_index(&raw, &cache->index[archive]);
	free(raw.data);
	return rc;
}

int js5_reload_index(Js5Cache* cache, int archive) {
	lock_files(1);
	js5_free_index(&cache->index[archive]);
	int rc = load_index(cache, archive);
	lock_files(0);
	return rc;
}

// ---- replacing groups ----

size_t js5_container_size(const uint8_t* data, size_t size) {
	if (size < 5 || data[0] > 2) return 0;
	size_t whole = (size_t)be32(data + 1) + (data[0] ? 9 : 5);
	return be32(data + 1) > MAX_UNPACKED || whole > size ? 0 : whole;
}

uint32_t js5_index_crc(Js5Cache* cache, int archive) {
	if (archive < 0 || archive >= JS5_MAX_ARCHIVES) return 0;
	if (cache->indexCrcKnown[archive]) return cache->indexCrc[archive];
	Js5Buffer raw;
	lock_files(1);
	int rc = read_from(cache, cache->master, 255, (uint32_t)archive, &raw);
	lock_files(0);
	uint32_t crc = 0;
	if (rc == 0) {
		size_t size = js5_container_size(raw.data, raw.size);
		if (size) crc = js5_crc32(raw.data, size);
		free(raw.data);
	}
	cache->indexCrc[archive] = crc;
	cache->indexCrcKnown[archive] = 1;
	return crc;
}

int js5_read_table(Js5Cache* cache, int archive, Js5Buffer* out) {
	lock_files(1);
	int rc = read_from(cache, cache->master, 255, (uint32_t)archive, out);
	lock_files(0);
	return rc;
}

static int write_groups(Js5Cache* cache, const Js5Patch* patches, int count, uint32_t* starts) {
	char path[300];
	uint8_t block[SECTOR_SIZE];
	snprintf(path, sizeof(path), "%s/main_file_cache.dat2", cache->dir);
	FILE* f = fopen(path, "rb+");
	if (!f) return -1;
	setvbuf(f, NULL, _IOFBF, 32768); // a card takes about as long over a little as over a lot
	int bad = fseek(f, 0, SEEK_END) != 0;
	long end = ftell(f);
	memset(block, 0, sizeof(block));
	if (end < SECTOR_SIZE) bad = 1;
	// The last sector may be a short one.
	size_t rest = (size_t)(end % SECTOR_SIZE);
	if (!bad && rest) bad = fwrite(block, 1, SECTOR_SIZE - rest, f) != SECTOR_SIZE - rest;
	uint32_t sector = (uint32_t)((end + SECTOR_SIZE - 1) / SECTOR_SIZE);
	for (int i = 0; i < count && !bad; i++) {
		const Js5Patch* p = &patches[i];
		starts[i] = sector;
		size_t done = 0;
		for (uint32_t chunk = 0; done < p->data.size && !bad; chunk++) {
			size_t want = p->data.size - done > SECTOR_DATA ? SECTOR_DATA : p->data.size - done;
			uint32_t next = done + want < p->data.size ? sector + 1 : 0;
			block[0] = (uint8_t)(p->group >> 8); block[1] = (uint8_t)p->group;
			block[2] = (uint8_t)(chunk >> 8); block[3] = (uint8_t)chunk;
			block[4] = (uint8_t)(next >> 16); block[5] = (uint8_t)(next >> 8); block[6] = (uint8_t)next;
			block[7] = (uint8_t)p->archive;
			memcpy(block + SECTOR_HEADER, p->data.data + done, want);
			memset(block + SECTOR_HEADER + want, 0, SECTOR_DATA - want);
			bad = fwrite(block, 1, SECTOR_SIZE, f) != SECTOR_SIZE;
			done += want;
			sector++;
		}
	}
	if (sector > 0xFFFFFF) bad = 1;
	if (fclose(f) != 0) bad = 1;
	for (int i = 0; i < count && !bad; i++) {
		const Js5Patch* p = &patches[i];
		uint32_t size = (uint32_t)p->data.size;
		uint8_t entry[6] = {(uint8_t)(size >> 16), (uint8_t)(size >> 8), (uint8_t)size, (uint8_t)(starts[i] >> 16), (uint8_t)(starts[i] >> 8), (uint8_t)starts[i]};
		snprintf(path, sizeof(path), "%s/main_file_cache.idx%d", cache->dir, p->archive);
		f = fopen(path, "rb+");
		if (!f) return -2;
		static const uint8_t none[6] = {0};
		long at = (long)p->group * 6;
		bad = fseek(f, 0, SEEK_END) != 0;
		for (long have = ftell(f) / 6 * 6; have < at && !bad; have += 6) bad = fseek(f, have, SEEK_SET) != 0 || fwrite(none, 1, 6, f) != 6;
		if (!bad) bad = fseek(f, at, SEEK_SET) != 0 || fwrite(entry, 1, 6, f) != 6;
		if (fclose(f) != 0) bad = 1;
	}
	return bad ? -3 : 0;
}

int js5_write_groups(Js5Cache* cache, const Js5Patch* patches, int count) {
	for (int i = 0; i < count; i++) if (patches[i].group > 0xFFFF || !patches[i].data.size || patches[i].data.size > 0xFFFFFF) return -10;
	uint32_t* starts = malloc(sizeof(uint32_t) * (size_t)(count ? count : 1));
	if (!starts) return -11;
	lock_files(1);
	// A file that is open for reading may not be written on the 3DS.
	for (int i = 0; i < JS5_MAX_ARCHIVES; i++) {
		if (cache->idx[i]) fclose(cache->idx[i]);
		cache->idx[i] = NULL;
	}
	cache->openCount = cache->openNext = 0;
	forget_index();
	js5_written++;
	if (cache->master) fclose(cache->master);
	if (cache->data) fclose(cache->data);
	int rc = write_groups(cache, patches, count, starts);
	free(starts);
	if (open_files(cache, "main_file_cache.dat2") != 0) rc = -12;
	for (int i = 0; i < count; i++) if (patches[i].archive == 255 && patches[i].group < JS5_MAX_ARCHIVES) cache->indexCrcKnown[patches[i].group] = 0;
	lock_files(0);
	return rc;
}

int js5_load_index(Js5Cache* cache, int archive) {
	lock_files(1);
	int rc = load_index(cache, archive);
	lock_files(0);
	return rc;
}

int js5_group_file(const Js5Index* index, uint32_t group, const Js5Buffer* unpacked, uint32_t fileId, Js5Buffer* out) {
	if (group >= index->capacity || !index->groups[group].present) return -1;
	const Js5Group* g = &index->groups[group];
	uint32_t slot = fileId;
	if (g->fileIds) {
		for (slot = 0; slot < g->size && g->fileIds[slot] != fileId; slot++) {}
	}
	if (slot >= g->size) return -2;
	if (g->size == 1) {
		out->data = malloc(unpacked->size ? unpacked->size : 1);
		if (!out->data) return -3;
		memcpy(out->data, unpacked->data, unpacked->size);
		out->size = unpacked->size;
		return 0;
	}
	if (unpacked->size < 1) return -4;
	size_t pos = unpacked->size - 1;
	uint32_t stripes = unpacked->data[pos];
	size_t tableSize = (size_t)g->size * stripes * 4;
	if (tableSize > pos) return -5;
	const uint8_t* table = unpacked->data + pos - tableSize;

	size_t total = 0, source = 0, sourceStart = 0;
	for (uint32_t s = 0; s < stripes; s++) {
		int32_t len = 0;
		for (uint32_t f = 0; f < g->size; f++) {
			len += (int32_t)be32(table + ((size_t)s * g->size + f) * 4);
			if (f == slot) total += (size_t)len;
		}
	}
	out->data = malloc(total ? total : 1);
	if (!out->data) return -3;
	out->size = total;
	size_t written = 0;
	for (uint32_t s = 0; s < stripes; s++) {
		int32_t len = 0;
		for (uint32_t f = 0; f < g->size; f++) {
			len += (int32_t)be32(table + ((size_t)s * g->size + f) * 4);
			if (f == slot) {
				memcpy(out->data + written, unpacked->data + source, (size_t)len);
				written += (size_t)len;
			}
			source += (size_t)len;
		}
	}
	(void)sourceStart;
	return 0;
}

int js5_find_group(const Js5Index* index, const char* name) {
	uint32_t hash = 0;
	for (const char* p = name; *p; p++) hash = (uint32_t)(uint8_t)tolower((unsigned char)*p) + (hash << 5) - hash;
	for (uint32_t i = 0; i < index->capacity; i++) {
		if (index->groups[i].present && index->groups[i].nameHash == hash) return (int)i;
	}
	return -1;
}
