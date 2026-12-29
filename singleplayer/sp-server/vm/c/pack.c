// Turns the snapshot from Snap.java into the file the interpreter reads: what is needed all the time in front, names, texts and lists behind it,
// and the methods in pieces of about 4 KB, those named in the list of used ones first. usage: spvm pack <world.img> <used.txt or -> <world.pak>
#include "vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PIECE 4096
typedef struct { u32 code, cls, sel; u16 locals, stack; u8 args, ret; u16 nexc; u32 exc, flags, length, native; } Old;
extern u32 vm_native_row(int k, const char** cls, const char** name); extern u32 vm_hash_name(const char* s, int n);
static u8* d; static void* p[20]; static u32 n[20]; static u32 ncls, nmeth;
static const char* nm(u32 t) { return (const char*)p[9] + t + 4; } static u32 tl(u32 t) { return *(u32*)((u8*)p[9] + t) >> 1; }
static Class* cls; static Old* meth; static u32* sels;
static FILE* out; static u32 pos; static Pack head;
static void put(int part, const void* data, u32 size) { static const u8 z[4096]; while (pos % 16) { fwrite(z, 1, 1, out); pos++; } head.part[part][0] = pos; head.part[part][1] = size; fwrite(data, 1, size, out); pos += size; }
static u32 bhash(const u8* q, u32 k) { u32 h = 7; while (k--) h = h * 31 + *q++; return h * 0x9E3779B1u; }
static u32 table(u32 count) { u32 s = 1; while (s < count * 3 / 2) s <<= 1; return s; }
static u8* body; static u32 bodyAt, bodyRoom; static Seg* segs; static u32 nseg, segFrom; static u32* where; static u32 waiting[4096], nwait;
static void piece_end(void) { if (!nwait) return; memset(body + bodyAt, 0, 8); bodyAt += 8; segs[nseg].at = segFrom; segs[nseg].size = bodyAt - segFrom; for (u32 i = 0; i < nwait; i++) where[waiting[i]] = nseg << 1 | 1; nseg++; nwait = 0; segFrom = bodyAt; }
static void add(u32 id, const u16* native) {
	const Old* o = &meth[id]; Method m = {0}; m.id = id; m.cls = o->cls; m.sel = o->sel; m.locals = o->locals; m.stack = o->stack; m.args = o->args; m.ret = o->ret; m.nexc = o->nexc; m.flags = (o->flags & 0x1FFF) | (!strcmp(nm(sels[o->sel * 2]), "<init>") ? IS_INIT : 0); m.native = native[id]; m.length = native[id] ? 0 : o->length; if (native[id]) m.nexc = 0;
	u32 code = sizeof m + m.nexc * 16; if (code > 65535) { fprintf(stderr, "PACK: too many exceptions\n"); exit(1); } m.code = code; u32 size = (code + m.length + 7) & ~7u;
	if (nwait && (bodyAt - segFrom + size + 8 > PIECE || nwait == 4096)) piece_end(); if (bodyAt + size + 5000 > bodyRoom) body = realloc(body, bodyRoom = bodyRoom * 2 + size + 5000);
	memset(body + bodyAt, 0, size); memcpy(body + bodyAt, &m, sizeof m); memcpy(body + bodyAt + sizeof m, (u32*)p[4] + o->exc * 4, m.nexc * 16); memcpy(body + bodyAt + code, (u8*)p[2] + o->code, m.length); bodyAt += size; waiting[nwait++] = id;
}
int vm_pack(const char* from, const char* used, const char* to) {
	FILE* f = fopen(from, "rb"); if (!f) return 1; fseek(f, 0, SEEK_END); long size = ftell(f); rewind(f); d = malloc(size); if (fread(d, 1, size, f) != (size_t)size) return 1; fclose(f);
	u32* h = (u32*)d; if (h[0] != 0x31505353) return 1; for (u32 i = 0; i < h[7]; i++) { p[i] = d + h[8 + i * 2]; n[i] = h[9 + i * 2]; }
	ncls = h[1]; nmeth = h[2]; cls = p[0]; meth = p[1]; sels = p[10]; head.magic = 0x32505353; head.ncls = ncls; head.nmeth = nmeth; head.start = h[3]; head.thread = h[4]; head.nref = h[5]; head.cidOff = h[6];
	// class names, then which methods are done in C
	u32 size1 = table(ncls), *names = calloc(size1, 8); for (u32 i = 1; i < ncls; i++) { u32 t = cls[i].name, k = vm_hash_name(nm(t), tl(t)), q = k; while (names[(q & (size1 - 1)) * 2 + 1]) q++; names[(q & (size1 - 1)) * 2] = k; names[(q & (size1 - 1)) * 2 + 1] = i; }
	u16* native = calloc(nmeth, 2); const char* rc, *rn; u32 k = 0;
	for (; vm_native_row(k, &rc, &rn); k++) { bool all = *rc == '*', hit = false; u32 id = 0; if (!all) for (u32 i = 1; i < ncls; i++) if (!strcmp(nm(cls[i].name), rc)) { id = i; break; } if (!all && !id) continue; const char* ds = strchr(rn, '('); size_t nl = ds ? (size_t)(ds - rn) : strlen(rn);
		for (u32 i = all ? 1 : cls[id].m0, e = all ? nmeth : cls[id].m0 + cls[id].nm; i < e; i++) { const char* s = nm(sels[meth[i].sel * 2]); if (strncmp(s, rn, nl) || s[nl] || (ds && strcmp(ds, nm(sels[meth[i].sel * 2 + 1]))) || (all && !(meth[i].flags & 0x100)) || meth[i].flags & 0x400) continue; native[i] = k + 1; hit = true; }
		if (!hit && getenv("VMCHECK")) fprintf(stderr, "PACK: nothing to put %s.%s on\n", rc, rn); }
	head.nrows = k;
	// methods: the used ones by name, then the rest in their own order
	body = malloc(bodyRoom = 1 << 24); segs = calloc(nmeth, sizeof(Seg)); where = calloc(nmeth, 4); u32 hot = 0; bodyAt = 0;
	if (strcmp(used, "-") && (f = fopen(used, "rb"))) {
		u32 tab = table(nmeth), *t = calloc(tab, 4); static char b[8000];
		for (u32 i = 1; i < nmeth; i++) { snprintf(b, sizeof b, "%s.%s%s", nm(cls[meth[i].cls].name), nm(sels[meth[i].sel * 2]), nm(sels[meth[i].sel * 2 + 1])); u32 q = vm_hash_name(b, (int)strlen(b)); while (t[q & (tab - 1)]) q++; t[q & (tab - 1)] = i; }
		while (fgets(b, sizeof b, f)) { b[strcspn(b, "\r\n")] = 0; static char c[8000]; for (u32 q = vm_hash_name(b, (int)strlen(b)), i; (i = t[q & (tab - 1)]); q++) { snprintf(c, sizeof c, "%s.%s%s", nm(cls[meth[i].cls].name), nm(sels[meth[i].sel * 2]), nm(sels[meth[i].sel * 2 + 1])); if (!strcmp(b, c)) { if (!where[i]) { where[i] = 1; add(i, native); hot++; } break; } } }
		fclose(f); piece_end(); head.nhot = nseg; free(t);
	}
	u32 hotBytes = bodyAt; for (u32 i = 1; i < nmeth; i++) if (!where[i]) { where[i] = 1; add(i, native); } piece_end(); head.nseg = nseg;
	u32* vt = p[5]; for (u32 i = 0; i < n[5] / 8; i++) if (meth[vt[i * 2 + 1]].flags & 0x400) vt[i * 2 + 1] |= 0x80000000u;
	Info* info = calloc(nmeth, sizeof(Info)); for (u32 i = 1; i < nmeth; i++) { info[i].sel = meth[i].sel; info[i].flags = meth[i].flags; }
	u32 nl = n[11] / 8, *lit = p[11], *ref = calloc(nl + 1, 4), *text = calloc(nl + 1, 4), size2 = table(nl), *pool = calloc(size2, 8);
	for (u32 i = 0; i < nl; i++) { ref[i] = lit[i * 2]; text[i] = lit[i * 2 + 1]; u32 th = *(u32*)((u8*)p[9] + text[i]), q = bhash((u8*)nm(text[i]), (th >> 1) << (th & 1)), z = q; while (pool[(z & (size2 - 1)) * 2 + 1]) z++; pool[(z & (size2 - 1)) * 2] = q; pool[(z & (size2 - 1)) * 2 + 1] = i + 1; }
	out = fopen(to, "wb"); if (!out) return 1; fwrite(&head, 1, sizeof head, out); pos = sizeof head;
	put(P_CLS, cls, n[0]); put(P_REFS, p[3], n[3]); put(P_VT, vt, n[5]); put(P_IFS, p[6], n[6]); put(P_MAPS, p[7], n[7]); put(P_STAT, p[12], n[12]); put(P_READY, p[13], n[13]); put(P_COBJ, p[14], n[14]); put(P_HASHES, p[16], n[16]); put(P_JOFF, p[17], n[17]); put(P_VH, p[18], n[18]); put(P_LITS, ref, nl * 4); put(P_SEGS, segs, nseg * sizeof(Seg)); put(P_WHERE, where, nmeth * 4);
	u32 stay = pos; put(P_HEAP, p[15], n[15]); u32 heap = pos - stay; put(P_TEXTS, p[9], n[9]); put(P_FIELDS, p[8], n[8]); put(P_SELS, sels, n[10]); put(P_INFO, info, nmeth * sizeof(Info)); put(P_LITTEXT, text, nl * 4); put(P_POOL, pool, size2 * 8); put(P_NAMES, names, size1 * 8); put(P_CODE, body, bodyAt); { static u8 z[4096]; fwrite(z, 1, 4096, out); }
	rewind(out); fwrite(&head, 1, sizeof head, out); fclose(out);
	printf("PACK: in memory %.2f MB, objects %.2f MB, on the card %.2f MB; %u methods in %u pieces, %u of them in use in %u pieces (%.2f MB)\n", stay / 1048576.0, heap / 1048576.0, (pos - stay - heap) / 1048576.0, nmeth, nseg, hot, head.nhot, hotBytes / 1048576.0);
	static const char* PN[] = {"classes", "references", "virtuals", "interfaces", "maps", "statics", "ready", "class objects", "hashes", "offsets", "handles", "literals", "pieces", "objects", "where"}; for (int i = 0; i < P_KEEP; i++) if (i != P_HEAP) printf("PACK:   %-14s %8.2f MB\n", PN[i], head.part[i][1] / 1048576.0);
	return 0;
}
