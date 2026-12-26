// Portable reader for the revision 530 JS5 disk cache. Plain C, no dependencies, runs on PC and 3DS.
#ifndef JS5_H
#define JS5_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define JS5_MAX_ARCHIVES 32

typedef struct {
	uint32_t* fileIds;    // NULL when ids are simply 0..size-1
	uint32_t* fileHashes; // indexed like fileIds, NULL if the archive has no names
	uint32_t size;        // number of files
	uint32_t crc;
	uint32_t nameHash;
	uint32_t version;
	uint8_t present;
} Js5Group;

typedef struct {
	Js5Group* groups; // indexed by group id
	uint32_t capacity;
	uint32_t count;
	uint8_t named;
} Js5Index;

// The 3DS allows few open files, so index files open on demand and only this many stay open.
#define JS5_MAX_OPEN_INDEXES 6

typedef struct {
	FILE* data;
	FILE* idx[JS5_MAX_ARCHIVES];
	FILE* master;
	long sectors, dataPosition;
	Js5Index index[JS5_MAX_ARCHIVES];
	char dir[256];
	long firstSector; // of the data file. Only not 0 for a piece
	char error[96];
	int openList[JS5_MAX_OPEN_INDEXES];
	int openCount, openNext, peakOpen;
	uint32_t indexCrc[JS5_MAX_ARCHIVES]; // of the reference tables, once worked out
	uint8_t indexCrcKnown[JS5_MAX_ARCHIVES];
} Js5Cache;

typedef struct {
	uint8_t* data;
	size_t size;
} Js5Buffer;

// Set this when two threads share a cache. It is called with 1 before the files or index tables are touched and 0
// after. Decompression runs outside it, so neither thread waits long.
extern void (*js5_lock_hook)(int lock);

int js5_open(Js5Cache* cache, const char* dir);
void js5_close(Js5Cache* cache);

// Returns 1 if the cache has this archive's index file.
int js5_has_archive(Js5Cache* cache, int archive);

// Reads one archive's reference table. Returns 0 on success.
int js5_load_index(Js5Cache* cache, int archive);
void js5_free_index(Js5Index* index);

// Raw container bytes with the 2-byte version trailer removed. Caller frees .data. Returns 0 on success.
int js5_read_raw(Js5Cache* cache, int archive, uint32_t group, Js5Buffer* out, uint32_t* versionOut);

// Decrypts (key may be NULL) and decompresses a container in place of out. Returns 0 on success.
int js5_decompress(const Js5Buffer* raw, const int32_t* key, Js5Buffer* out);

// Reads and decompresses a group. Returns 0 on success.
// When set, asked first for a group that needs no key. Returns 1 if it had it, and out is then the reader's to free.
extern int (*js5_ready_hook)(int archive, uint32_t group, Js5Buffer* out);
int js5_read_group(Js5Cache* cache, int archive, uint32_t group, const int32_t* key, Js5Buffer* out);

// Extracts one file from a decompressed group. Returns 0 on success.
int js5_group_file(const Js5Index* index, uint32_t group, const Js5Buffer* unpacked, uint32_t fileId, Js5Buffer* out);

// Finds a group by lower-case name, or returns -1.
int js5_find_group(const Js5Index* index, const char* name);

uint32_t js5_crc32(const uint8_t* data, size_t size);

// ---- replacing groups, when a server has other ones ----

// The checksum of an archive's reference table as it is on disk, or 0 if there is none.
uint32_t js5_index_crc(Js5Cache* cache, int archive);

// An archive's packed reference table from the disk. Caller frees .data. Returns 0 on success.
int js5_read_table(Js5Cache* cache, int archive, Js5Buffer* out);

// Reads a packed reference table that did not come from the disk. Returns 0 on success.
int js5_parse_index(const Js5Buffer* raw, Js5Index* index);

// How long a container says it is, or 0 if it cannot be one.
size_t js5_container_size(const uint8_t* data, size_t size);

typedef struct {
	int archive; // 255 for a reference table
	uint32_t group;
	Js5Buffer data; // the container, and after it the two bytes of the version, except in archive 255
} Js5Patch;

// Adds the groups to the end of the data file, and only when they are all there points the index files at them, in the
// order given. Whatever goes wrong, what was there before is still whole. Returns 0 on success.
int js5_write_groups(Js5Cache* cache, const Js5Patch* patches, int count);

// Opens a cache of which only a stretch of the data is there, in a file of its own that begins at the given sector.
int js5_open_piece(Js5Cache* cache, const char* dir, const char* file, long firstSector);

// Lets go of a reference table and reads it again. Not while another thread uses that archive.
int js5_reload_index(Js5Cache* cache, int archive);

// Decoders. Each returns 0 only if exactly outSize bytes were produced.
int js5_bunzip2(const uint8_t* in, size_t inSize, uint8_t* out, size_t outSize);
// The same, handing the output over a piece at a time, so that something large never has to be held whole. The sink
// returns nonzero to stop. Only for streams with the small blocks that every cache uses.
int js5_bunzip2_stream(const uint8_t* in, size_t inSize, int (*sink)(void* to, const uint8_t* data, size_t size), void* to);
int js5_inflate(const uint8_t* in, size_t inSize, uint8_t* out, size_t outSize);

#endif
