#include "vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#ifndef _WIN32
extern FILE* vm_log; void vm_die(int code);
#undef stderr
#define stderr vm_log
#define exit(n) vm_die(n)
#endif
Vm vm;
#define C(id) (&vm.cls[id])
static int oString_value, oString_coder;

// ---- what stays on the card: names, texts and lists, read through a few pages kept in memory
#define PAGE 4096
#define PAGES 48
static u8* pageMem; static u32 pageOf[PAGES]; static u8 pageUsed[PAGES], pageAt[4096]; static int pageHand;
static const u8* page(u32 n) {
	u8 g = pageAt[n & 4095]; if (g && pageOf[g - 1] == n) { pageUsed[g - 1] = 1; return pageMem + (g - 1) * PAGE; }
	for (int i = 0; i < PAGES; i++) if (pageOf[i] == n) { pageAt[n & 4095] = i + 1; pageUsed[i] = 1; return pageMem + i * PAGE; }
	while (pageUsed[pageHand]) { pageUsed[pageHand] = 0; pageHand = (pageHand + 1) % PAGES; }
	int i = pageHand; pageHand = (pageHand + 1) % PAGES; double t = vm_ms(); if (!vm_card(n * PAGE, pageMem + i * PAGE, PAGE)) { fprintf(stderr, "VM: the card could not be read\n"); exit(5); }
	vm.reads++; vm.readBytes += PAGE; vm.readMs += vm_ms() - t; pageOf[i] = n; pageUsed[i] = 1; pageAt[n & 4095] = i + 1; return pageMem + i * PAGE;
}
static void cold(int part, u32 at, void* to, u32 n) { at += vm.p.part[part][0]; u8* o = to; while (n) { u32 in = at % PAGE, k = PAGE - in < n ? PAGE - in : n; memcpy(o, page(at / PAGE) + in, k); o += k; at += k; n -= k; } }
Info vm_info(u32 id) { Info v; cold(P_INFO, id * sizeof v, &v, sizeof v); return v; }
Field vm_fieldn(u32 i) { Field v; cold(P_FIELDS, i * sizeof v, &v, sizeof v); return v; }
Sel vm_sel(u32 i) { Sel v; cold(P_SELS, i * sizeof v, &v, sizeof v); return v; }

#define MADE 0x80000000u // names of array classes made while running
static char* madeNames[512]; static int nmade;
static u32 text_head(u32 t) { if (t & MADE) return (u32)strlen(madeNames[t & 511]) << 1; u32 h; cold(P_TEXTS, t, &h, 4); return h; }
static int name_len(u32 t) { return text_head(t) >> 1; }
const char* vm_name(u32 t) {
	if (t & MADE) return madeNames[t & 511]; static char* ring[16]; static u32 room[16]; static int at; int i = at++ & 15; u32 n = name_len(t);
	if (room[i] < n + 1) { room[i] = n + 200; ring[i] = realloc(ring[i], room[i]); } cold(P_TEXTS, t + 4, ring[i], n); ring[i][n] = 0; return ring[i];
}
static const u8* vm_name_raw(u32 t, u32 n) { static u8* b; static u32 room; if (room < n) b = realloc(b, room = n + 500); cold(P_TEXTS, t + 4, b, n); return b; }
bool vm_named(u32 t, const char* s) { return !strcmp(vm_name(t), s); }

// Answers to questions asked by name, so that the card is asked once. A word of the key is a hash, 64 bits in all.
static struct { u64 key; i32 v; } memo[512];
static u64 mix(u64 h, const char* s) { while (*s) h = (h ^ (u8)*s++) * 0x100000001B3ull; return h * 31 + 7; }
#define MEMO(k, get) { u64 key_ = (k); int i_ = (int)((key_ ^ key_ >> 29) & 511); if (memo[i_].key != key_) { i32 v_ = (i32)(get); memo[i_].key = key_; memo[i_].v = v_; } return memo[i_].v; }

// ---- methods: the card holds them in pieces of about 4 KB, the ones used most in the first pieces
#define CPAGE 1024
static u16* owner; static u8* pinned; static u32 hand; // owner: the piece in each page, plus 1; the first page of a piece also has its place
static u32 piece_pages(u32 g) { return (vm.segs[g].size + CPAGE - 1) / CPAGE; }
static void drop_piece(u32 p) { u32 g = owner[p] - 1; for (u32 at = vm.cache + p * CPAGE; ; ) { Method* m = PTR(Method, at); if (!m->id) break; vm.where[m->id] = g << 1 | 1; at += (m->code + m->length + 7) & ~7u; } for (u32 k = piece_pages(g); k--; ) owner[p + k] = 0; vm.evicted++; }
static bool piece_used(u32 p) { bool u = false; for (u32 at = vm.cache + p * CPAGE; ; ) { Method* m = PTR(Method, at); if (!m->id) return u; u |= m->used; m->used = 0; at += (m->code + m->length + 7) & ~7u; } }
static u32 find_room(u32 n) {
	memset(pinned, 0, vm.cachePages); for (int d = 1; d <= vm.depth; d++) if (vm.frames[d].m) { u32 p = (REF(vm.frames[d].m) - vm.cache) / CPAGE, g = owner[p]; while (p && owner[p - 1] == g) p--; pinned[p] = 1; }
	u32 from = hand, p = hand, walked = 0;
	while (p - from < n) {
		if (walked > vm.cachePages * 3 + 100) { fprintf(stderr, "VM: no room for code\n"); vm_trace(); exit(5); }
		if (from + n > vm.cachePages) { walked += vm.cachePages - from; from = p = 0; continue; }
		if (!owner[p]) { p++; walked++; continue; }
		u32 k = piece_pages(owner[p] - 1); walked += k; if (pinned[p] || piece_used(p)) { from = p = p + k; continue; }
		p += k;
	}
	for (u32 q = from; q < from + n; ) if (owner[q]) { u32 k = piece_pages(owner[q] - 1); drop_piece(q); q += k; } else q++;
	hand = from + n; return from;
}
static void bring_piece(u32 g) {
	double t = vm_ms(); u32 n = piece_pages(g), p = find_room(n), at = vm.cache + p * CPAGE;
	if (!vm_card(vm.p.part[P_CODE][0] + vm.segs[g].at, PTR(void, at), vm.segs[g].size)) { fprintf(stderr, "VM: the card could not be read\n"); exit(5); }
	for (u32 k = 0; k < n; k++) owner[p + k] = g + 1;
	for (;;) { Method* m = PTR(Method, at); if (!m->id) break; vm.where[m->id] = at; at += (m->code + m->length + 7) & ~7u; }
	vm.segReads++; vm.readBytes += vm.segs[g].size; vm.segMs += vm_ms() - t;
}
u32 vm_bring(u32 id) { bring_piece(vm.where[id] >> 1); return vm.where[id]; }

// ---- loading
bool vm_load(u32 heapBytes, u32 cacheBytes) {
	Pack* h = &vm.p; if (!vm_card(0, h, sizeof *h) || h->magic != 0x32505353) return false;
	pageMem = malloc(PAGES * PAGE); memset(pageOf, 0xFF, sizeof pageOf); if (!pageMem) return false;
	vm.ncls = h->ncls; vm.nmeth = h->nmeth; vm.start = h->start; vm.nref = h->nref; vm.cidOff = h->cidOff; vm.nlit = h->part[P_LITS][1] / 4; vm.nhash = h->part[P_HASHES][1] / 8; vm.njoff = h->part[P_JOFF][1] / 12;
	void* p[P_KEEP]; static const int more[P_KEEP] = {[P_CLS] = 500 * sizeof(Class), [P_READY] = 500, [P_COBJ] = 500 * 4}; // room for array classes made while running
	for (int i = 0; i < P_KEEP; i++) if (i != P_HEAP) { u32 n = h->part[i][1]; p[i] = calloc(n + more[i] + 8, 1); if (!p[i] || !vm_card(h->part[i][0], p[i], n)) return false; }
	vm.cls = p[P_CLS]; vm.refs = p[P_REFS]; vm.vt = p[P_VT]; vm.ifs = p[P_IFS]; vm.maps = p[P_MAPS]; vm.stat = p[P_STAT]; vm.ready = p[P_READY]; vm.cobj = p[P_COBJ]; vm.hashes = p[P_HASHES]; vm.joff = p[P_JOFF]; vm.lits = p[P_LITS]; vm.segs = p[P_SEGS]; vm.where = p[P_WHERE];
	u32 n15 = h->part[P_HEAP][1]; if (heapBytes < n15 + (1 << 20)) heapBytes = n15 + (1 << 20);
	u8* hp = vm_mem(0x20000000, heapBytes); if (!hp || !vm_card(h->part[P_HEAP][0], hp, n15)) return false;
	vm.heap = REF(hp); vm.heapEnd = vm.heap + (heapBytes & ~7u); vm.starts = calloc(heapBytes / 256 + 2, 4); if (!vm.starts) return false;
	u32 base = vm.heap, at = base + 8, end = base + n15; HEAD(base) = FREE; LEN(base) = 8;
	while (at < end && (HEAD(at) & 0x3FFFF)) {
		u32 id = CID(at); const Class* c = C(id); u32 i = (at - base) >> 3; vm.starts[i >> 5] |= 1u << (i & 31);
		if (c->elem) { if (c->elem > S_VOID) { u32* q = DATA(u32, at); for (u32 k = LEN(at); k--; q++) if (*q) *q += base; } }
		else { const u32* w = &c->map; int words = 1; if (*w >> 31) { w = vm.maps + (*w & 0x7FFFFFFF); words = c->size / 128 + 1; } for (int k = 0; k < words; k++) for (u32 b = w[k]; b; b &= b - 1) { u32* q = PTR(u32, at) + k * 32 + __builtin_ctz(b); if (*q) *q += base; } }
		at += vm_size(at);
	}
	extern bool vm_first_run(u32 at); if (!vm_first_run(at)) return false; vm.live = at - base;
	for (u32 i = 0; i < vm.nref; i++) if (vm.stat[i]) vm.stat[i] += base;
	for (u32 i = 0; i < vm.nlit; i++) if (vm.lits[i]) vm.lits[i] += base;
	for (u32 i = 0; i < vm.ncls; i++) if (vm.cobj[i]) vm.cobj[i] += base;
	vm.thread = h->thread + base;
	vm.stack = vm_mem(0x0E000000, 1 << 19); vm.maxDepth = 2000; vm.frames = calloc(vm.maxDepth + 400, sizeof(Frame)); if (!vm.stack || !vm.frames) return false; vm.stackEnd = vm.stack + (1 << 17) - 64;
	vm.cachePages = cacheBytes / CPAGE; vm.cache = REF(vm_mem(0x0C000000, cacheBytes)); owner = calloc(vm.cachePages + 1, 2); pinned = calloc(vm.cachePages + 1, 1); if (!vm.cache || !owner || !pinned) return false;
	u32 full = 0; for (u32 g = 0; g < h->nhot && full + piece_pages(g) + 64 < vm.cachePages; g++) { full += piece_pages(g); bring_piece(g); } // the first pieces hold what is used most
	u32 nv = h->part[P_VH][1] / 12; const u32* v = p[P_VH]; vm.vh = calloc(nv + 1, sizeof(VarH)); for (u32 i = 0; i < nv; i++) { VarH* o = &vm.vh[i]; o->op = strdup(vm_name(v[i * 3])); o->desc = strdup(vm_name(v[i * 3 + 1])); o->args = v[i * 3 + 2]; const char t = strchr(o->desc, ')')[1]; o->ret = t == 'V' ? 0 : t == 'J' || t == 'D' ? 2 : 1; }
	u32 s = vm_class("java/lang/String"); oString_value = vm_field(s, "value"); oString_coder = vm_field(s, "coder");
	return vm_natives();
}

// ---- memory: objects lie one after another; what is dead becomes a free run, and new objects are cut from one run at a time
u32 vm_size(u32 r) { const Class* c = C(CID(r)); return c->elem ? (8 + (LEN(r) << c->shift) + 7) & ~7u : c->size; }
// Small ones fill the runs from the bottom, large ones are cut from the top, and the clean-up comes before all is used:
// together this keeps what lives on at the bottom and leaves large pieces free.
#define MAXRUNS 65536
static u32* runs; static u32 nruns, atRun; static u32 budget = 6 << 20, spent;
static void put_run(u32 at, u32 end) { if (end <= at) return; u32 n = end - at; HEAD(at) = FREE; LEN(at) = n; }
static u32 large(u32 n) { for (u32 i = nruns; i-- > atRun; ) { u32 r = runs[i], l = LEN(r); if (l >= n) { if (l == n) runs[i] = r, LEN(r) = 0; else LEN(r) = l - n; if (l == n) { memmove(runs + i, runs + i + 1, (nruns - i - 1) * 4); nruns--; } return r + l - n; } } return 0; }
static u32 slow_take(u32 n) {
	for (int again = 0; again < 2; again++) {
		if (n >= 2048) { u32 r = 0; if (again || spent < budget) r = large(n); if (r) { spent += n; return r; } if (vm.curEnd - vm.cur >= n && again) { u32 q = vm.cur; vm.cur += n; return q; } }
		else while ((again || spent < budget) && atRun < nruns) {
			u32 r = runs[atRun], l = LEN(r); if (l < n) { atRun++; continue; }
			put_run(vm.cur, vm.curEnd); vm.cur = r + n; if (l > 65536) { vm.curEnd = r + 65536; put_run(vm.curEnd, r + l); runs[atRun] = vm.curEnd; } else { vm.curEnd = r + l; atRun++; } spent += vm.curEnd - r; return r;
		}
		if (!again) vm_gc();
	}
	return 0;
}
bool vm_first_run(u32 at) { runs = malloc(MAXRUNS * 4); if (!runs) return false; put_run(at, vm.heapEnd); runs[0] = at; nruns = 1; if (budget > (vm.heapEnd - at) / 3) budget = (vm.heapEnd - at) / 3; vm.cur = vm.curEnd = 0; return true; }
void vm_tidy(u32 after) { if (runs && spent > after) vm_gc(); }
static inline u32 take(u32 n, u32 head) {
	u32 r = vm.cur; if (r + n <= vm.curEnd) vm.cur = r + n; else if (!(r = slow_take(n))) { { u32 big = 0, all = 0; for (u32 b = atRun, r; b < nruns && (r = runs[b]); b++) { all += LEN(r); if (LEN(r) > big) big = LEN(r); } fprintf(stderr, "VM: out of memory for %u bytes: %u live, %u free, largest %u, %llu rounds\n", n, vm.live, all, big, (unsigned long long)vm.gcs); } vm_trace(); vm_throw("java/lang/OutOfMemoryError", NULL); return 0; }
	memset(PTR(void, r), 0, n); HEAD(r) = head; u32 i = (r - vm.heap) >> 3; vm.starts[i >> 5] |= 1u << (i & 31); vm.made += n; return r;
}
u32 vm_new(u32 cid) { return take(C(cid)->size, cid); }
u32 vm_array(u32 cid, i32 n) {
	if (n < 0) { char b[16]; sprintf(b, "%d", n); vm_throw("java/lang/NegativeArraySizeException", b); return 0; }
	u64 bytes = (8 + ((u64)n << C(cid)->shift) + 7) & ~7ull; if (bytes > vm.heapEnd - vm.heap) { vm_throw("java/lang/OutOfMemoryError", "array"); return 0; }
	u32 r = take((u32)bytes, cid); if (r) LEN(r) = n; return r;
}

static u32* todo; static u32 ntodo, maxTodo; static bool over;
static inline void mark(u32 r) { if (r && !(HEAD(r) & MARK)) { HEAD(r) |= MARK; if (ntodo < maxTodo) todo[ntodo++] = r; else over = true; } }
static void scan(u32 r) {
	const Class* c = C(CID(r));
	if (c->elem) { if (c->elem > S_VOID) { u32* q = DATA(u32, r); for (u32 k = LEN(r); k--; q++) mark(*q); } return; }
	if (!(c->map >> 31)) { for (u32 b = c->map; b; b &= b - 1) mark(PTR(u32, r)[__builtin_ctz(b)]); return; }
	const u32* w = vm.maps + (c->map & 0x7FFFFFFF); int words = c->size / 128 + 1; for (int k = 0; k < words; k++) for (u32 b = w[k]; b; b &= b - 1) mark(PTR(u32, r)[k * 32 + __builtin_ctz(b)]);
}
static void drain(void) { while (ntodo) scan(todo[--ntodo]); }
static u32* top(void) { if (!vm.depth) return vm.stack; Frame* f = &vm.frames[vm.depth]; return f->locals + f->m->locals + f->m->stack + (f->pc ? 0 : f->m->args + 2); }
void vm_gc(void) {
	double t0 = vm_ms(); if (!runs) runs = malloc(MAXRUNS * 4); if (!todo) { maxTodo = 1 << 14; todo = malloc(maxTodo * 4); }
	put_run(vm.cur, vm.curEnd); vm.cur = vm.curEnd = 0; over = false;
	for (u32 i = 0; i < vm.nref; i++) { mark(vm.stat[i]); }
	drain(); for (u32 i = 0; i < vm.nlit; i++) mark(vm.lits[i]);
	drain(); for (u32 i = 0; i < vm.ncls; i++) mark(vm.cobj[i]);
	mark(vm.thread); mark(vm.exc_); for (int i = 0; i < vm.nhold; i++) mark(vm.hold[i]);
	extern void vm_natives_mark(void (*)(u32)); vm_natives_mark(mark); drain();
	// the stack also holds numbers, so a word counts only when an object starts there
	for (u32* p = vm.stack, *e = top() + 8; p < e; p++) { u32 r = *p; if (r >= vm.heap && r < vm.heapEnd && !(r & 7)) { u32 i = (r - vm.heap) >> 3; if (vm.starts[i >> 5] >> (i & 31) & 1) mark(r); } }
	drain();
	while (over) { over = false; for (u32 at = vm.heap; at < vm.heapEnd; at += HEAD(at) & FREE ? LEN(at) : vm_size(at)) if (!(HEAD(at) & FREE) && HEAD(at) & MARK) { scan(at); drain(); } }
	nruns = atRun = spent = 0; u32 run = 0, live = 0;
	for (u32 at = vm.heap, n; at < vm.heapEnd; at += n) {
		u32 h = HEAD(at); n = h & FREE ? LEN(at) : vm_size(at);
		if (h & MARK) { HEAD(at) = h & ~MARK; live += n; if (run) { put_run(run, at); if (at - run >= 64 && nruns < MAXRUNS) runs[nruns++] = run; run = 0; } continue; }
		if (!(h & FREE)) { u32 i = (at - vm.heap) >> 3; vm.starts[i >> 5] &= ~(1u << (i & 31)); }
		if (!run) run = at;
	}
	if (run) { put_run(run, vm.heapEnd); if (nruns == MAXRUNS) nruns--; runs[nruns++] = run; }
	vm.live = live; vm.gcs++; vm.gcMs += vm_ms() - t0;
}

// ---- names
static u32 hash_n(const char* s, int n) { u32 h = 0; while (n--) h = h * 31 + (u8)*s++; return h * 0x9E3779B1u; }
u32 vm_hash_name(const char* s, int n) { return hash_n(s, n); }
static u32 class_n(const char* s, int n) {
	u32 h = hash_n(s, n), mask = vm.p.part[P_NAMES][1] / 8 - 1;
	for (u32 i = h; ; i++) { u32 e[2]; cold(P_NAMES, (i & mask) * 8, e, 8); if (!e[1]) break; if (e[0] == h) { u32 t = C(e[1])->name; if (name_len(t) == n && !memcmp(vm_name(t), s, n)) return e[1]; } }
	if (*s == '[' && n > 1) { u32 e = s[1] == 'L' ? vm_class_n(s + 2, n - 3) : s[1] == '[' ? vm_class_n(s + 1, n - 1) : (u32)(strchr("ZBCSIJFDV", s[1]) - "ZBCSIJFDV") + 1; return e ? vm_array_class(e) : 0; }
	return 0;
}
u32 vm_class_n(const char* s, int n) { u64 h = 77; for (int i = 0; i < n; i++) h = (h ^ (u8)s[i]) * 0x100000001B3ull; MEMO(h * 31 + 1, class_n(s, n)) }
u32 vm_class(const char* s) { return vm_class_n(s, (int)strlen(s)); }
u32 vm_array_class(u32 e) {
	if (C(e)->array) return C(e)->array;
	static u32 like; if (!like) like = vm_class("[Ljava/lang/Object;");
	if (nmade == 500) { fprintf(stderr, "VM: too many kinds of array\n"); exit(3); }
	u32 id = vm.ncls++; Class* c = (Class*)C(id); *c = *C(like); const char* en = vm_name(C(e)->name); char* q = malloc(strlen(en) + 4); sprintf(q, *en == '[' ? "[%s" : "[L%s;", en); madeNames[nmade] = q;
	c->name = MADE | nmade++; c->elem = e; c->array = 0; ((Class*)C(e))->array = id; vm.ready[id] = 2; return id;
}
static int field_place(u32 cid, const char* name) { for (; cid; cid = C(cid)->super) { const Class* c = C(cid); for (u32 i = 0; i < c->nf; i++) { Field f = vm_fieldn(c->f0 + i); if (!(f.flags & 8) && vm_named(f.name, name)) return f.off; } } return -1; }
int vm_field(u32 cid, const char* name) { MEMO(mix(cid * 0x9E3779B97F4A7C15ull + 2, name), field_place(cid, name)) }
bool vm_static(u32 cid, const char* name, Field* out) { const Class* c = C(cid); for (u32 i = 0; i < c->nf; i++) { *out = vm_fieldn(c->f0 + i); if ((out->flags & 8) && vm_named(out->name, name)) return true; } return false; }
static u32 find_in(const Class* c, const char* name, const char* desc) { for (u32 i = 0; i < c->nm; i++) { Sel s = vm_sel(vm_info(c->m0 + i).sel); if (vm_named(s.text[0], name) && (!desc || vm_named(s.text[1], desc))) return c->m0 + i; } return 0; }
static u32 find(u32 cid, const char* name, const char* desc) {
	u32 m; for (u32 k = cid; k; k = C(k)->super) if ((m = find_in(C(k), name, desc))) return m;
	const Class* c = C(cid); for (u32 j = 0; j < c->nifs; j++) if ((m = find_in(C(vm.ifs[c->ifs + j]), name, desc))) return m;
	return 0;
}
u32 vm_find(u32 cid, const char* name, const char* desc) { MEMO(mix(mix(cid * 0x9E3779B97F4A7C15ull + 3, name), desc ? desc : "?"), find(cid, name, desc)) }
bool vm_isa(u32 have, u32 want) {
	if (have == want) return true; if (!want) return false;
	static struct { u32 a, b; } cache[2048]; static u8 yes[2048]; u32 i = (have * 31 + want * 7) & 2047; if (cache[i].a == have && cache[i].b == want) return yes[i];
	bool r = false; const Class* w = C(want), *h = C(have);
	if (w->elem) r = h->elem && w->elem > S_VOID && h->elem > S_VOID && vm_isa(h->elem, w->elem);
	else if (w->flags & 0x200) { for (u32 k = 0; k < h->nifs && !r; k++) r = vm.ifs[h->ifs + k] == want; }
	else for (u32 k = h->super; k && !r; k = C(k)->super) r = k == want;
	cache[i].a = have; cache[i].b = want; yes[i] = r; return r;
}

// ---- calls by name; the top bit in the table says that a method has no code of its own
#define NOCODE 0x80000000u
typedef struct { u32 cls, sel, m; } Way; static Way ways[4096];
static u32 own(u32 cid, u32 sel) { const Class* c = C(cid); const u32* t = vm.vt + c->vt * 2; int a = 0, b = (int)c->nvt - 1; while (a <= b) { int m = (a + b) >> 1; u32 s = t[m * 2]; if (s == sel) { u32 r = t[m * 2 + 1]; return r & NOCODE ? 0 : r; } if (s < sel) a = m + 1; else b = m - 1; } return 0; }
static u32 look(u32 cid, u32 sel) {
	for (u32 k = cid; k; k = C(k)->super) { u32 m = own(k, sel); if (m) return m; }
	const Class* c = C(cid); u32 best = 0, from = 0;
	for (u32 i = 0; i < c->nifs; i++) { u32 t = vm.ifs[c->ifs + i], m = own(t, sel); if (m && (!best || vm_isa(t, from))) best = m, from = t; }
	return best;
}
u32 vm_virtual(u32 cid, u32 sel) { Way* w = &ways[(cid * 13 ^ sel) & 4095]; if (w->cls == cid && w->sel == sel) return w->m; u32 m = look(cid, sel); if (m) { w->cls = cid; w->sel = sel; w->m = m; } return m; }

// ---- texts
u32 vm_string(const char* s, int n) {
	static u32 cs, cb; if (!cs) { cs = vm_class("java/lang/String"); cb = vm_class("[B"); }
	u32 v = vm_array(cb, n); if (!v) return 0; if (n) memcpy(DATA(u8, v), s, n); HOLD(v); u32 r = vm_new(cs); DROP(1); if (r) FLD(u32, r, oString_value) = v; return r;
}
u32 vm_text(u32 t) {
	static u32 cs, cb; if (!cs) { cs = vm_class("java/lang/String"); cb = vm_class("[B"); }
	if (t & MADE) return vm_string(vm_name(t), name_len(t)); u32 h = text_head(t), n = (h >> 1) << (h & 1), v = vm_array(cb, n); if (!v) return 0; cold(P_TEXTS, t + 4, DATA(u8, v), n); HOLD(v); u32 r = vm_new(cs); DROP(1); if (r) { FLD(u32, r, oString_value) = v; FLD(u8, r, oString_coder) = h & 1; } return r;
}
int vm_chars(u32 s, char* out, int max) {
	int k = 0; if (s) { u32 v = FLD(u32, s, oString_value); int n = LEN(v); if (FLD(u8, s, oString_coder)) { for (int i = 0; i < n / 2 && k < max - 1; i++) { u16 c = DATA(u16, v)[i]; out[k++] = c < 256 ? c : '?'; } } else for (int i = 0; i < n && k < max - 1; i++) out[k++] = DATA(u8, v)[i]; }
	out[k] = 0; return k;
}
// Texts that are the same everywhere: the program's own by a table on the card, the others in memory.
static u32* pool; static u32 poolMask, poolN;
static u32 bhash(const u8* p, u32 n) { u32 h = 7; while (n--) h = h * 31 + *p++; return h * 0x9E3779B1u; }
u32 vm_intern(u32 s) {
	if (!pool) { poolMask = (1 << 14) - 1; pool = calloc(poolMask + 1, 4); }
	u32 v = FLD(u32, s, oString_value), n = LEN(v); u8 w = FLD(u8, s, oString_coder); const u8* p = DATA(u8, v); u32 h = bhash(p, n), mask = vm.p.part[P_POOL][1] / 8 - 1;
	for (u32 i = h, o; (o = pool[i & poolMask]); i++) if (LEN(FLD(u32, o, oString_value)) == n && FLD(u8, o, oString_coder) == w && !memcmp(p, DATA(u8, FLD(u32, o, oString_value)), n)) return o;
	for (u32 i = h; ; i++) {
		u32 e[2]; cold(P_POOL, (i & mask) * 8, e, 8); if (!e[1]) break; if (e[0] != h) continue;
		u32 t; cold(P_LITTEXT, (e[1] - 1) * 4, &t, 4); u32 th = text_head(t); if ((th & 1) != w || (th >> 1) << (th & 1) != n || memcmp(vm_name_raw(t, n), p, n)) continue;
		u32* l = &vm.lits[e[1] - 1]; if (!*l) *l = s; return *l;
	}
	if (poolN * 2 > poolMask) return s; poolN++;
	while (pool[h & poolMask]) h++; pool[h & poolMask] = s; return s;
}
void vm_pool_mark(void (*m)(u32)) { if (pool) for (u32 i = 0; i <= poolMask; i++) if (pool[i]) m(pool[i]); }
u32 vm_lit(u32 i) { if (!vm.lits[i]) { u32 t; cold(P_LITTEXT, i * 4, &t, 4); u32 s = vm_text(t); if (!vm.lits[i]) vm.lits[i] = s; } return vm.lits[i]; }
i32 vm_hash(u32 r) {
	if (!r) return 0;
	if (HEAD(r) & HASHED) { u32 w = r - vm.heap; int a = 0, b = (int)vm.nhash - 1; while (a <= b) { int m = (a + b) >> 1; u32 k = vm.hashes[m * 2]; if (k == w) return vm.hashes[m * 2 + 1]; if (k < w) a = m + 1; else b = m - 1; } }
	u32 h = r >> 3; h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; return h & 0x7FFFFFFF;
}
u32 vm_class_object(u32 cid) {
	if (vm.cobj[cid]) return vm.cobj[cid];
	static u32 k; static int comp; if (!k) { k = vm_class("java/lang/Class"); comp = vm_field(k, "componentType"); }
	u32 r = vm_new(k); vm.cobj[cid] = r; FLD(u32, r, vm.cidOff) = cid; if (C(cid)->elem) { u32 e = vm_class_object(C(cid)->elem); FLD(u32, r, comp) = e; } return r;
}

// ---- exceptions
void vm_throw(const char* cls, const char* message) {
	u32 id = vm_class(cls); if (!id) { fprintf(stderr, "VM: no class %s (%s)\n", cls, message ? message : ""); vm_trace(); exit(3); }
	char dots[500]; if (message && (!strcmp(cls, "java/lang/ClassCastException") || !strcmp(cls, "java/lang/ArrayStoreException") || !strcmp(cls, "java/lang/NoClassDefFoundError"))) { int i = 0; for (; message[i] && i < 499; i++) dots[i] = message[i] == '/' ? '.' : message[i]; dots[i] = 0; message = dots; }
	static int deep; if (deep > 3) { fprintf(stderr, "VM: exception in an exception: %s %s\n", cls, message ? message : ""); vm_trace(); exit(3); } deep++;
	vm.exc_ = 0; vm_init(id); u32 e = vm_new(id); HOLD(e); u32 a[2] = {e, 0};
	u32 mi = message ? vm_find(id, "<init>", "(Ljava/lang/String;)V") : 0; if (mi && mi >= C(id)->m0 && mi < C(id)->m0 + C(id)->nm) { a[1] = vm_string(message, (int)strlen(message)); vm_call(vm_find(id, "<init>", "(Ljava/lang/String;)V"), a, 2); }
	else vm_call(vm_find(id, "<init>", "()V"), a, 1);
	DROP(1); deep--; vm.exc_ = e;
}
void vm_trace(void) { for (int i = vm.depth; i > 0 && i > vm.depth - 40; i--) { const Frame* f = &vm.frames[i]; fprintf(stderr, "\tat %s.%s%s +%d\n", vm_name(C(f->m->cls)->name), vm_name(vm_sel(f->m->sel).text[0]), vm_name(vm_sel(f->m->sel).text[1]), f->pc ? (int)(f->pc - CODE(f->m)) : -1); } }
void vm_print_exception(u32 e) {
	vm.exc_ = 0; char b[600]; int o = vm_field(CID(e), "detailMessage"), t = vm_field(CID(e), "backtrace"), ca = vm_field(CID(e), "cause"); vm_chars(FLD(u32, e, o), b, sizeof b); fprintf(stderr, "%s: %s\n", vm_name(C(CID(e))->name), b);
	u32 bt = FLD(u32, e, t); if (bt) for (u32 i = 0; i + 1 < LEN(bt); i += 2) { const Method* m = M(DATA(u32, bt)[i]); fprintf(stderr, "\tat %s.%s +%d\n", vm_name(C(m->cls)->name), vm_name(vm_sel(m->sel).text[0]), DATA(u32, bt)[i + 1]); }
	u32 c = FLD(u32, e, ca); if (c && c != e) { fprintf(stderr, "Caused by: "); vm_print_exception(c); }
}
bool vm_init(u32 cid) {
	if (vm.ready[cid]) return true; const Class* c = C(cid); vm.ready[cid] = 1;
	if (c->super && !vm_init(c->super)) return false;
	for (u32 i = 0; i < c->nf; i++) { Field f = vm_fieldn(c->f0 + i); if (f.con) vm.stat[f.off] = vm_lit(f.con - 1); }
	if (c->clinit) { u32 keep = vm.exc_; vm.exc_ = 0; vm_call(c->clinit, NULL, 0); if (vm.exc_) { fprintf(stderr, "VM: start of %s failed: ", vm_name(c->name)); u32 e = vm.exc_; vm_print_exception(e); vm.ready[cid] = 2;
		static u32 er; if (!er) er = vm_class("java/lang/Error"); if (!vm_isa(CID(e), er)) { HOLD(e); u32 w = vm_class("java/lang/ExceptionInInitializerError"); vm_init(w); u32 o = vm_new(w); HOLD(o); u32 a[2] = {o, e}; vm_call(vm_find(w, "<init>", "(Ljava/lang/Throwable;)V"), a, 2); DROP(2); e = o; }
		vm.exc_ = e; return false; } vm.exc_ = keep; }
	vm.ready[cid] = 2; return true;
}

// ---- running
typedef i64 __attribute__((aligned(4))) l4; typedef double __attribute__((aligned(4))) d4;
#define L(p) (*(l4*)(p))
#define D(p) (*(d4*)(p))
#define F(p) (*(float*)(p))
#define I(p) (*(i32*)(p))
#define S2(p) (*(const i16 __attribute__((aligned(1)))*)(p))
#define U2(p) (*(const u16 __attribute__((aligned(1)))*)(p))
#define S4(p) (*(const i32 __attribute__((aligned(1)))*)(p))
static i32 d2i(double d) { return d != d ? 0 : d >= 2147483647.0 ? 2147483647 : d <= -2147483648.0 ? INT32_MIN : (i32)d; }
static i64 d2l(double d) { return d != d ? 0 : d >= 9223372036854775807.0 ? INT64_MAX : d <= -9223372036854775808.0 ? INT64_MIN : (i64)d; }
void vm_varhandle(const VarH* h, u32* a);

static void run(int base);
extern Native vm_native_list[];
u64 vm_call(u32 id, const u32* args, int n) {
	u32* a = top(); if (a + n + 16 > vm.stackEnd) { fprintf(stderr, "VM: stack\n"); vm_trace(); exit(3); }
	if (n) memmove(a, args, n * 4);
	const Method* m = M(id); int ret = m->ret; Frame* f = &vm.frames[++vm.depth]; f->m = m; f->locals = a;
	if (m->native || m->flags & 0x100) { if (!m->native) { fprintf(stderr, "VM: no native\n"); vm_trace(); exit(3); } f->pc = NULL; vm_native_list[m->native](a); vm.depth--; }
	else { f->pc = CODE(m); run(vm.depth - 1); }
	return ret == 2 ? (u64)L(a) : a[0];
}
#ifdef PROFILE
static u32* vm_count;
void vm_used(void) { FILE* f = fopen("used.txt", "wb"); for (u32 i = 1; i < vm.nmeth; i++) if (vm_count && vm_count[i]) { Sel q = vm_sel(vm_info(i).sel); fprintf(f, "%u\t%s.%s%s\n", vm_count[i], vm_name(C(M(i)->cls)->name), vm_name(q.text[0]), vm_name(q.text[1])); } fclose(f); }
#endif

static void run(int base) {
	static const void* go[256] = {
#define X(n) [n] = &&o##n,
#include "ops.h"
#undef X
	};
	static bool set; if (!set) { set = true; for (int i = 0; i < 256; i++) if (!go[i]) go[i] = &&bad; }
	Frame* fr = &vm.frames[vm.depth]; const u8* pc = fr->pc; u32* lc = fr->locals; u32* sp = lc + fr->m->locals; const u32* rf = vm.refs + C(fr->m->cls)->refs; const Method* m; u32* a; u32 r;
#ifdef COUNT
#define NEXT do { vm.ops++; goto *go[*pc]; } while (0)
#else
#define NEXT goto *go[*pc]
#endif
#define GO(n) do { pc += n; NEXT; } while (0)
#define OP(n) o##n:
	NEXT;
	OP(0) GO(1);
	OP(1) *sp++ = 0; GO(1);
	OP(2) *sp++ = -1; GO(1); OP(3) *sp++ = 0; GO(1); OP(4) *sp++ = 1; GO(1); OP(5) *sp++ = 2; GO(1); OP(6) *sp++ = 3; GO(1); OP(7) *sp++ = 4; GO(1); OP(8) *sp++ = 5; GO(1);
	OP(9) L(sp) = 0; sp += 2; GO(1); OP(10) L(sp) = 1; sp += 2; GO(1);
	OP(11) F(sp) = 0; sp++; GO(1); OP(12) F(sp) = 1; sp++; GO(1); OP(13) F(sp) = 2; sp++; GO(1);
	OP(14) D(sp) = 0; sp += 2; GO(1); OP(15) D(sp) = 1; sp += 2; GO(1);
	OP(16) *sp++ = (i8)pc[1]; GO(2); OP(17) *sp++ = S2(pc + 1); GO(3);
	OP(18) *sp++ = rf[pc[1]]; GO(2); OP(19) *sp++ = rf[U2(pc + 1)]; GO(3);
	OP(20) { const u32* q = rf + U2(pc + 1); sp[0] = q[0]; sp[1] = q[1]; sp += 2; GO(3); }
	OP(203) r = rf[pc[1]]; r = vm.lits[r] ? vm.lits[r] : (fr->pc = pc, vm_lit(r)); *sp++ = r; GO(2);
	OP(204) r = rf[U2(pc + 1)]; r = vm.lits[r] ? vm.lits[r] : (fr->pc = pc, vm_lit(r)); *sp++ = r; GO(3);
	OP(205) fr->pc = pc; r = vm_class_object(rf[pc[1]]); *sp++ = r; GO(2); OP(206) fr->pc = pc; r = vm_class_object(rf[U2(pc + 1)]); *sp++ = r; GO(3);
	OP(21) OP(23) OP(25) *sp++ = lc[pc[1]]; GO(2);
	OP(22) OP(24) { u32* q = lc + pc[1]; sp[0] = q[0]; sp[1] = q[1]; sp += 2; GO(2); }
#define L1(o, n) OP(o) *sp++ = lc[n]; GO(1);
#define L2(o, n) OP(o) sp[0] = lc[n]; sp[1] = lc[n + 1]; sp += 2; GO(1);
	L1(26, 0) L1(27, 1) L1(28, 2) L1(29, 3) L2(30, 0) L2(31, 1) L2(32, 2) L2(33, 3) L1(34, 0) L1(35, 1) L1(36, 2) L1(37, 3) L2(38, 0) L2(39, 1) L2(40, 2) L2(41, 3) L1(42, 0) L1(43, 1) L1(44, 2) L1(45, 3)
#define ARR(k) u32 ar = sp[-(k)], ix = sp[1 - (k)]; if (!ar) goto npe; if (ix >= LEN(ar)) { r = ix; a = PTR(u32, ar); goto range; }
	OP(46) OP(48) OP(50) { ARR(2) sp--; sp[-1] = DATA(u32, ar)[ix]; GO(1); }
	OP(47) OP(49) { ARR(2) u32* q = DATA(u32, ar) + ix * 2; sp[-2] = q[0]; sp[-1] = q[1]; GO(1); }
	OP(51) { ARR(2) sp--; sp[-1] = DATA(i8, ar)[ix]; GO(1); }
	OP(52) { ARR(2) sp--; sp[-1] = DATA(u16, ar)[ix]; GO(1); }
	OP(53) { ARR(2) sp--; sp[-1] = DATA(i16, ar)[ix]; GO(1); }
	OP(54) OP(56) OP(58) lc[pc[1]] = *--sp; GO(2);
	OP(55) OP(57) { u32* q = lc + pc[1]; sp -= 2; q[0] = sp[0]; q[1] = sp[1]; GO(2); }
#define T1(o, n) OP(o) lc[n] = *--sp; GO(1);
#define T2(o, n) OP(o) sp -= 2; lc[n] = sp[0]; lc[n + 1] = sp[1]; GO(1);
	T1(59, 0) T1(60, 1) T1(61, 2) T1(62, 3) T2(63, 0) T2(64, 1) T2(65, 2) T2(66, 3) T1(67, 0) T1(68, 1) T1(69, 2) T1(70, 3) T2(71, 0) T2(72, 1) T2(73, 2) T2(74, 3) T1(75, 0) T1(76, 1) T1(77, 2) T1(78, 3)
	OP(79) OP(81) { ARR(3) DATA(u32, ar)[ix] = sp[-1]; sp -= 3; GO(1); }
	OP(80) OP(82) { ARR(4) u32* q = DATA(u32, ar) + ix * 2; q[0] = sp[-2]; q[1] = sp[-1]; sp -= 4; GO(1); }
	OP(83) { ARR(3) u32 v = sp[-1]; if (v) { u32 e = C(CID(ar))->elem, h = CID(v); if (e != h && C(e)->super && !vm_isa(h, e)) { fr->pc = pc; vm_throw("java/lang/ArrayStoreException", vm_name(C(h)->name)); goto thrown; } } DATA(u32, ar)[ix] = v; sp -= 3; GO(1); }
	OP(84) { ARR(3) DATA(u8, ar)[ix] = sp[-1]; sp -= 3; GO(1); }
	OP(85) OP(86) { ARR(3) DATA(u16, ar)[ix] = sp[-1]; sp -= 3; GO(1); }
	OP(87) sp--; GO(1); OP(88) sp -= 2; GO(1);
	OP(89) sp[0] = sp[-1]; sp++; GO(1);
	OP(90) sp[0] = sp[-1]; sp[-1] = sp[-2]; sp[-2] = sp[0]; sp++; GO(1);
	OP(91) sp[0] = sp[-1]; sp[-1] = sp[-2]; sp[-2] = sp[-3]; sp[-3] = sp[0]; sp++; GO(1);
	OP(92) sp[0] = sp[-2]; sp[1] = sp[-1]; sp += 2; GO(1);
	OP(93) sp[1] = sp[-1]; sp[0] = sp[-2]; sp[-1] = sp[-3]; sp[-2] = sp[1]; sp[-3] = sp[0]; sp += 2; GO(1);
	OP(94) sp[1] = sp[-1]; sp[0] = sp[-2]; sp[-1] = sp[-3]; sp[-2] = sp[-4]; sp[-3] = sp[1]; sp[-4] = sp[0]; sp += 2; GO(1);
	OP(95) r = sp[-1]; sp[-1] = sp[-2]; sp[-2] = r; GO(1);
#define I2(o, e) OP(o) { u32 y = sp[-1], x = sp[-2]; sp--; sp[-1] = (e); GO(1); }
#define J2(o, e) OP(o) { i64 y = L(sp - 2), x = L(sp - 4); sp -= 2; L(sp - 2) = (e); GO(1); }
#define F2(o, e) OP(o) { float y = F(sp - 1), x = F(sp - 2); sp--; F(sp - 1) = (e); GO(1); }
#define D2(o, e) OP(o) { double y = D(sp - 2), x = D(sp - 4); sp -= 2; D(sp - 2) = (e); GO(1); }
	I2(96, x + y) J2(97, (i64)((u64)x + (u64)y)) F2(98, x + y) D2(99, x + y) I2(100, x - y) J2(101, (i64)((u64)x - (u64)y)) F2(102, x - y) D2(103, x - y) I2(104, x * y) J2(105, (i64)((u64)x * (u64)y)) F2(106, x * y) D2(107, x * y)
	OP(108) { i32 y = sp[-1], x = sp[-2]; if (!y) goto zero; sp--; sp[-1] = y == -1 ? -(u32)x : (u32)(x / y); GO(1); }
	OP(109) { i64 y = L(sp - 2), x = L(sp - 4); if (!y) goto zero; sp -= 2; L(sp - 2) = y == -1 ? (i64)-(u64)x : x / y; GO(1); }
	F2(110, x / y) D2(111, x / y)
	OP(112) { i32 y = sp[-1], x = sp[-2]; if (!y) goto zero; sp--; sp[-1] = y == -1 ? 0 : (u32)(x % y); GO(1); }
	OP(113) { i64 y = L(sp - 2), x = L(sp - 4); if (!y) goto zero; sp -= 2; L(sp - 2) = y == -1 ? 0 : x % y; GO(1); }
	F2(114, fmodf(x, y)) D2(115, fmod(x, y))
	OP(116) sp[-1] = -sp[-1]; GO(1); OP(117) L(sp - 2) = (i64)-(u64)L(sp - 2); GO(1); OP(118) F(sp - 1) = -F(sp - 1); GO(1); OP(119) D(sp - 2) = -D(sp - 2); GO(1);
	I2(120, x << (y & 31)) I2(122, (u32)((i32)x >> (y & 31))) I2(124, x >> (y & 31)) I2(126, x & y) I2(128, x | y) I2(130, x ^ y)
	OP(121) r = *--sp & 63; L(sp - 2) = (i64)((u64)L(sp - 2) << r); GO(1); OP(123) r = *--sp & 63; L(sp - 2) = L(sp - 2) >> r; GO(1); OP(125) r = *--sp & 63; L(sp - 2) = (i64)((u64)L(sp - 2) >> r); GO(1);
	J2(127, x & y) J2(129, x | y) J2(131, x ^ y)
	OP(132) lc[pc[1]] += (i8)pc[2]; GO(3);
	OP(133) L(sp - 1) = (i64)I(sp - 1); sp++; GO(1); OP(134) F(sp - 1) = (float)I(sp - 1); GO(1); OP(135) D(sp - 1) = (double)I(sp - 1); sp++; GO(1);
	OP(136) sp--; GO(1); OP(137) { float v = (float)L(sp - 2); sp--; F(sp - 1) = v; GO(1); } OP(138) D(sp - 2) = (double)L(sp - 2); GO(1);
	OP(139) sp[-1] = d2i(F(sp - 1)); GO(1); OP(140) { i64 v = d2l(F(sp - 1)); L(sp - 1) = v; sp++; GO(1); } OP(141) { double v = F(sp - 1); D(sp - 1) = v; sp++; GO(1); }
	OP(142) { i32 v = d2i(D(sp - 2)); sp--; sp[-1] = v; GO(1); } OP(143) L(sp - 2) = d2l(D(sp - 2)); GO(1); OP(144) { float v = (float)D(sp - 2); sp--; F(sp - 1) = v; GO(1); }
	OP(145) sp[-1] = (i8)sp[-1]; GO(1); OP(146) sp[-1] = (u16)sp[-1]; GO(1); OP(147) sp[-1] = (i16)sp[-1]; GO(1);
	OP(148) { i64 y = L(sp - 2), x = L(sp - 4); sp -= 3; sp[-1] = x < y ? -1 : x > y; GO(1); }
	OP(149) { float y = F(sp - 1), x = F(sp - 2); sp--; sp[-1] = x > y ? 1 : x == y ? 0 : -1; GO(1); } OP(150) { float y = F(sp - 1), x = F(sp - 2); sp--; sp[-1] = x < y ? -1 : x == y ? 0 : 1; GO(1); }
	OP(151) { double y = D(sp - 2), x = D(sp - 4); sp -= 3; sp[-1] = x > y ? 1 : x == y ? 0 : -1; GO(1); } OP(152) { double y = D(sp - 2), x = D(sp - 4); sp -= 3; sp[-1] = x < y ? -1 : x == y ? 0 : 1; GO(1); }
#define IF1(o, c) OP(o) { i32 x = *--sp; if (x c 0) { pc += S2(pc + 1); NEXT; } GO(3); }
#define IF2(o, c) OP(o) { i32 y = sp[-1], x = sp[-2]; sp -= 2; if (x c y) { pc += S2(pc + 1); NEXT; } GO(3); }
	IF1(153, ==) IF1(154, !=) IF1(155, <) IF1(156, >=) IF1(157, >) IF1(158, <=) IF2(159, ==) IF2(160, !=) IF2(161, <) IF2(162, >=) IF2(163, >) IF2(164, <=) IF2(165, ==) IF2(166, !=) IF1(198, ==) IF1(199, !=)
	OP(167) pc += S2(pc + 1); NEXT; OP(200) pc += S4(pc + 1); NEXT;
	OP(170) { const u8* q = CODE(fr->m); q = q + (((pc - q) + 4) & ~3); i32 v = *--sp, lo = S4(q + 4), hi = S4(q + 8); pc += v < lo || v > hi ? S4(q) : S4(q + 12 + 4 * (v - lo)); NEXT; }
	OP(171) { const u8* q = CODE(fr->m); q = q + (((pc - q) + 4) & ~3); i32 v = *--sp; int x = 0, y = S4(q + 4) - 1, to = S4(q); while (x <= y) { int z = (x + y) >> 1; i32 k = S4(q + 8 + z * 8); if (k == v) { to = S4(q + 12 + z * 8); break; } if (k < v) x = z + 1; else y = z - 1; } pc += to; NEXT; }
	OP(172) OP(174) OP(176) lc[0] = sp[-1]; sp = lc + 1; goto back;
	OP(173) OP(175) r = sp[-2]; lc[1] = sp[-1]; lc[0] = r; sp = lc + 2; goto back;
	OP(177) sp = lc;
back:	if (--vm.depth == base) return;
	fr--; pc = fr->pc; lc = fr->locals; rf = vm.refs + C(fr->m->cls)->refs; r = *pc; pc += r == 185 || r == 221 ? 5 : 3; NEXT;

	OP(178) *sp++ = vm.stat[rf[U2(pc + 1)]]; GO(3); OP(207) { u32* q = &vm.stat[rf[U2(pc + 1)]]; sp[0] = q[0]; sp[1] = q[1]; sp += 2; GO(3); }
	OP(179) vm.stat[rf[U2(pc + 1)]] = *--sp; GO(3); OP(208) { u32* q = &vm.stat[rf[U2(pc + 1)]]; sp -= 2; q[0] = sp[0]; q[1] = sp[1]; GO(3); }
#define INIT(id) if (!vm.ready[id]) { fr->pc = pc; if (!vm_init(id)) goto thrown; }
	OP(209) { const u32* q = rf + U2(pc + 1); INIT(q[0]) *sp++ = vm.stat[q[1]]; GO(3); } OP(210) { const u32* q = rf + U2(pc + 1); INIT(q[0]) const u32* s = &vm.stat[q[1]]; sp[0] = s[0]; sp[1] = s[1]; sp += 2; GO(3); }
	OP(211) { const u32* q = rf + U2(pc + 1); INIT(q[0]) vm.stat[q[1]] = *--sp; GO(3); } OP(212) { const u32* q = rf + U2(pc + 1); INIT(q[0]) u32* s = &vm.stat[q[1]]; sp -= 2; s[0] = sp[0]; s[1] = sp[1]; GO(3); }
#define OBJ(k) r = sp[-(k)]; if (!r) goto npe; r += U2(pc + 1);
	OP(180) OBJ(1) sp[-1] = *PTR(u32, r); GO(3); OP(213) OBJ(1) { u32* q = PTR(u32, r); sp[-1] = q[0]; sp[0] = q[1]; sp++; GO(3); } OP(214) OBJ(1) sp[-1] = *PTR(i8, r); GO(3); OP(215) OBJ(1) sp[-1] = *PTR(u16, r); GO(3); OP(216) OBJ(1) sp[-1] = *PTR(i16, r); GO(3);
	OP(181) OBJ(2) *PTR(u32, r) = sp[-1]; sp -= 2; GO(3); OP(217) OBJ(3) { u32* q = PTR(u32, r); q[0] = sp[-2]; q[1] = sp[-1]; sp -= 3; GO(3); } OP(218) OBJ(2) *PTR(u8, r) = sp[-1]; sp -= 2; GO(3); OP(219) OBJ(2) *PTR(u16, r) = sp[-1]; sp -= 2; GO(3);

	OP(182) OP(185) { r = rf[U2(pc + 1)]; a = sp - (r >> 24); r &= 0xFFFFFF; if (!a[0]) goto npe; u32 k = CID(a[0]); const Way* w = &ways[(k * 13 ^ r) & 4095]; u32 t = w->m; if (w->cls != k || w->sel != r) { fr->pc = pc; if (!(t = vm_virtual(k, r))) goto lacks; } m = M(t); goto invoke; }
	OP(183) OP(220) OP(221) m = M(rf[U2(pc + 1)]); a = sp - m->args; if (!a[0]) goto npe; goto invoke;
	OP(222) r = M(rf[U2(pc + 1)])->cls; INIT(r) m = M(rf[U2(pc + 1)]); a = sp - m->args; goto invoke;
	OP(184) m = M(rf[U2(pc + 1)]); a = sp - m->args;
invoke:	fr->pc = pc;
#ifdef PROFILE
	if (!vm_count) vm_count = calloc(vm.nmeth, 4); vm_count[m->id]++;
#endif
	if (m->native) { int ret = m->ret; vm_native_list[m->native](a); if (vm.exc_) goto thrown; sp = a + ret; r = *pc; pc += r == 185 || r == 221 ? 5 : 3; NEXT; }
	if (m->flags & 0x100) { fprintf(stderr, "VM: no native %s.%s%s\n", vm_name(C(m->cls)->name), vm_name(vm_sel(m->sel).text[0]), vm_name(vm_sel(m->sel).text[1])); vm_trace(); vm_throw("java/lang/UnsatisfiedLinkError", vm_name(vm_sel(m->sel).text[0])); goto thrown; }
	if (vm.depth >= vm.maxDepth || a + m->locals + m->stack > vm.stackEnd - 4000) { vm.maxDepth += 200; vm_throw("java/lang/StackOverflowError", NULL); vm.maxDepth -= 200; goto thrown; }
	vm.calls++; fr++; vm.depth++; fr->m = m; lc = fr->locals = a; fr->pc = pc = CODE(m); sp = lc + m->locals; rf = vm.refs + C(m->cls)->refs; NEXT;

	OP(223) r = rf[U2(pc + 1)]; INIT(r) goto make;
	OP(187) r = rf[U2(pc + 1)];
make:	{ u32 n = C(r)->size, o = vm.cur; fr->pc = pc; o = take(n, r); if (!o) goto thrown; *sp++ = o; GO(3); }
	OP(188) { static u8 T[12] = {0, 0, 0, 0, 1, 3, 7, 8, 2, 4, 5, 6}; fr->pc = pc; r = vm_array(C(T[pc[1]])->array, sp[-1]); if (!r) goto thrown; sp[-1] = r; GO(2); }
	OP(189) fr->pc = pc; r = vm_array(rf[U2(pc + 1)], sp[-1]); if (!r) goto thrown; sp[-1] = r; GO(3);
	OP(197) { extern u32 vm_multi(u32 cid, const i32* n, int d); fr->pc = pc; int d = pc[3]; r = vm_multi(rf[U2(pc + 1)], (i32*)sp - d, d); if (!r) goto thrown; sp -= d; *sp++ = r; GO(4); }
	OP(190) r = sp[-1]; if (!r) goto npe; sp[-1] = LEN(r); GO(1);
	OP(191) r = sp[-1]; if (!r) goto npe; fr->pc = pc; vm.exc_ = r; goto thrown;
	OP(192) r = sp[-1]; if (r) { u32 k = CID(r), w = rf[U2(pc + 1)]; if (k != w && !vm_isa(k, w)) { char b[300]; snprintf(b, sizeof b, "%s cannot be cast to %s", vm_name(C(k)->name), vm_name(C(w)->name)); fr->pc = pc; vm_throw("java/lang/ClassCastException", b); goto thrown; } } GO(3);
	OP(193) r = sp[-1]; sp[-1] = r && vm_isa(CID(r), rf[U2(pc + 1)]); GO(3);
	OP(194) OP(195) if (!*--sp) { sp++; goto npe; } GO(1);
	OP(196) { u32 k = U2(pc + 2); switch (pc[1]) { case 21: case 23: case 25: *sp++ = lc[k]; GO(4); case 22: case 24: sp[0] = lc[k]; sp[1] = lc[k + 1]; sp += 2; GO(4); case 54: case 56: case 58: lc[k] = *--sp; GO(4); case 55: case 57: sp -= 2; lc[k] = sp[0]; lc[k + 1] = sp[1]; GO(4); case 132: lc[k] += S2(pc + 4); GO(6); } goto bad; }
	OP(224) fr->pc = pc; r = rf[U2(pc + 1)]; fprintf(stderr, "VM: left out of the snapshot: %s\n", vm_name(r)); vm_trace(); vm_throw("java/lang/NoClassDefFoundError", vm_name(r)); goto thrown;
	OP(226) { const VarH* h = vm.vh + rf[U2(pc + 1)]; a = sp - h->args; if (!a[0]) goto npe; fr->pc = pc; vm_varhandle(h, a); if (vm.exc_) goto thrown; sp = a + h->ret; GO(3); }
bad:	fprintf(stderr, "VM: instruction %d\n", *pc); fr->pc = pc; vm_trace(); exit(3);

lacks:	fr->pc = pc; { char b[400]; snprintf(b, sizeof b, "%s.%s%s", vm_name(C(CID(a[0]))->name), vm_name(vm_sel(r).text[0]), vm_name(vm_sel(r).text[1])); fprintf(stderr, "VM: no method %s\n", b); vm_throw("java/lang/AbstractMethodError", b); goto thrown; }
npe:	fr->pc = pc; vm_throw("java/lang/NullPointerException", NULL); goto thrown;
zero:	fr->pc = pc; vm_throw("java/lang/ArithmeticException", "/ by zero"); goto thrown;
range:	fr->pc = pc; { char b[80]; sprintf(b, "Index %d out of bounds for length %u", (i32)r, a[1]); vm_throw("java/lang/ArrayIndexOutOfBoundsException", b); }
thrown:	{
		u32 e = vm.exc_, k = CID(e);
		for (fr = &vm.frames[vm.depth]; ; fr--) {
			const u32* x = EXC(fr->m); u32 at = (u32)(fr->pc - CODE(fr->m));
			for (int i = fr->m->nexc; i--; x += 4) if (at >= x[0] && at < x[1] && (x[3] == 0xFFFFFFFF || vm_isa(k, x[3]))) { vm.exc_ = 0; lc = fr->locals; sp = lc + fr->m->locals; *sp++ = e; pc = CODE(fr->m) + x[2]; rf = vm.refs + C(fr->m->cls)->refs; NEXT; }
			if (--vm.depth == base) return;
		}
	}
}
