// A small interpreter for the server's Java code, started from a snapshot (made by vm/java/Snap.java).
// References are 32-bit addresses, also on the PC, where all memory is taken below 4 GB.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int8_t i8; typedef int16_t i16; typedef int32_t i32; typedef int64_t i64;

typedef struct { u32 name, super, flags, size, map, elem, shift, refs, m0, nm, vt, nvt, ifs, nifs, clinit, array, f0, nf; } Class;
// A method lies in memory only while it is in use: this head, then its exceptions (4 words each), then its code.
typedef struct { u32 id, cls, sel; u16 locals, stack; u8 args, ret; u16 nexc; u16 flags, native; u16 code; u8 used, pad; u32 length; } Method;
#define IS_INIT 0x8000 // in the flags: named <init>
typedef struct { u32 sel, flags; } Info; // of every method, on the card
typedef struct { u32 at, size; } Seg;
typedef struct { u32 name, desc, flags, off, con; } Field;
typedef struct { u32 text[2]; } Sel;
typedef struct { const Method* m; const u8* pc; u32* locals; } Frame;
#define CODE(m) ((const u8*)(m) + (m)->code)
#define EXC(m) ((const u32*)((m) + 1))
typedef void (*Native)(u32* a); // arguments in a, the result goes to a[0] (and a[1])

#define PTR(T, r) ((T*)(uintptr_t)(u32)(r))
#define REF(p) ((u32)(uintptr_t)(p))
#define HEAD(r) (*PTR(u32, r))
#define CID(r) (HEAD(r) & 0x3FFFF)
#define LEN(r) (PTR(u32, r)[1])
#define DATA(T, r) PTR(T, (r) + 8)
#define FLD(T, r, off) (*PTR(T, (r) + (off)))
#define MARK 0x80000000u
#define FREE 0x40000000u
#define HASHED 0x20000000u
enum { S_BOOL = 1, S_BYTE, S_CHAR, S_SHORT, S_INT, S_LONG, S_FLOAT, S_DOUBLE, S_VOID };

enum { P_CLS, P_REFS, P_VT, P_IFS, P_MAPS, P_STAT, P_READY, P_COBJ, P_HASHES, P_JOFF, P_VH, P_LITS, P_SEGS, P_HEAP, P_WHERE, P_KEEP, P_TEXTS = P_KEEP, P_FIELDS, P_SELS, P_INFO, P_LITTEXT, P_POOL, P_NAMES, P_CODE, P_COUNT }; // from P_KEEP on it stays on the card
typedef struct { u32 magic, ncls, nmeth, start, thread, nref, cidOff, nseg, nhot, nrows, part[P_COUNT][2]; } Pack;
typedef struct { const char* op, *desc; u32 args; int ret; } VarH;
typedef struct {
	const Class* cls; u32* refs; const u32* vt; const u32* ifs; const u32* maps; u32* lits; u32* stat; u8* ready; u32* cobj; const u32* hashes; const u32* joff; VarH* vh; const Seg* segs; u32* where;
	Pack p; u32 nlit, nhash, njoff; u32 ncls, nmeth, nref, start, thread, cidOff;
	u32 cache, cachePages, reads, readBytes, segReads, evicted; double readMs, segMs;
	u32 exc_; // the exception on its way, or 0
	u32* stack; u32* stackEnd; Frame* frames; int depth, maxDepth;
	u32 heap, heapEnd, cur, curEnd; u32* starts;
	u32 hold[64]; int nhold;
	u64 made, ops, calls, gcs; double gcMs; u32 live;
} Vm;
extern Vm vm;

// What the machine around it gives: memory below 4 GB, and the file the snapshot is in.
void* vm_mem(u32 where, size_t n);
bool vm_card(u32 at, void* to, u32 n);
bool vm_load(u32 heapBytes, u32 cacheBytes);
u32 vm_bring(u32 id); // loads a method from the card
static inline const Method* M(u32 id) { u32 w = vm.where[id]; if (w & 1) w = vm_bring(id); Method* m = PTR(Method, w); m->used = 1; return m; } // good until the next one is asked for, unless it is running
Info vm_info(u32 id); Field vm_fieldn(u32 i); Sel vm_sel(u32 i);
bool vm_natives(void);
u64 vm_call(u32 id, const u32* args, int n);
u32 vm_new(u32 cid);
u32 vm_array(u32 cid, i32 n);
void vm_gc(void);
void vm_tidy(u32 after); // cleans up when more than this was used since the last time
void vm_throw(const char* cls, const char* message);
void vm_trace(void);
void vm_print_exception(u32 e);
bool vm_isa(u32 have, u32 want);
bool vm_init(u32 cid);
u32 vm_virtual(u32 cid, u32 sel);
u32 vm_find(u32 cid, const char* name, const char* desc); // searches upwards; desc may be NULL
u32 vm_class(const char* name);                                    // 0 when there is none
u32 vm_class_n(const char* name, int n);
u32 vm_class_object(u32 cid);
u32 vm_array_class(u32 elem);
int vm_field(u32 cid, const char* name);                           // the place of an instance field, or -1
bool vm_static(u32 cid, const char* name, Field* out);
u32 vm_string(const char* latin1, int n);
u32 vm_text(u32 text);
int vm_chars(u32 str, char* out, int max);                          // for file names and messages; ends with a 0
u32 vm_lit(u32 i);
u32 vm_intern(u32 str);
i32 vm_hash(u32 r);
u32 vm_size(u32 r);
const char* vm_name(u32 text);                                      // a copy, good for the next 15 calls
bool vm_named(u32 text, const char* s);
double vm_ms(void);
#define HOLD(r) (vm.hold[vm.nhold++] = (r))
#define DROP(n) (vm.nhold -= (n))
