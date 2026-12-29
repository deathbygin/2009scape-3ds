// What Java asks of the machine below it, and a few of its own methods done in C for speed or to leave out what we do not have.
#include "vm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <sys/stat.h>
#include <dirent.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#define makedir(p) _mkdir(p)
#define fseeko64_ _fseeki64
#define ftello64_ _ftelli64
#else
#include <3ds.h>
#include <unistd.h>
#define makedir(p) mkdir(p, 0777)
#define fseeko64_(f, n, w) fseek(f, (long)(n), w)
#define ftello64_ ftell
extern FILE* vm_log; void vm_die(int code); void vm_path(char* b);
#define exit(n) vm_die(n)
#undef stderr
#undef stdout
#define stderr vm_log
#define stdout vm_log
#undef stderr
#undef stdout
#undef stderr
#undef stdout
#define stderr vm_log
#define stdout vm_log
#endif
typedef i64 __attribute__((aligned(4))) l4; typedef double __attribute__((aligned(4))) d4;
#define L(p) (*(l4*)(p))
#define D(p) (*(d4*)(p))
#define Fl(p) (*(float*)(p))
#define N(name) static void name(u32* a)
#define NPE(x) if (!(x)) { vm_throw("java/lang/NullPointerException", NULL); return; }
#define K(id) (&vm.cls[id])
#define ONCE(var, expr) static int var = -2; if (var == -2) var = (expr)

static u32 cls_of(u32 classObject) { return FLD(u32, classObject, vm.cidOff); }

N(none) { (void)a; } N(zero) { a[0] = 0; } N(one) { a[0] = 1; } N(zero_l) { L(a) = 0; } N(same) { (void)a; }
N(o_class) { a[0] = vm_class_object(CID(a[0])); }
N(o_hash) { a[0] = vm_hash(a[0]); }
N(o_clone) { u32 o = a[0], n = vm_size(o), id = CID(o), r = K(id)->elem ? vm_array(id, LEN(o)) : vm_new(id); if (r) memcpy(PTR(u8, r) + 4, PTR(u8, o) + 4, n - 4); a[0] = r; }

// ---- classes
static int short_name(const char* s, char* out) { int n = 0; for (; *s; s++) out[n++] = *s == '/' ? '.' : *s; out[n] = 0; return n; }
N(c_name) { char b[600]; int n = short_name(vm_name(K(cls_of(a[0]))->name), b); u32 s = vm_string(b, n); if (s) s = vm_intern(s); a[0] = s; }
N(c_simple) {
	u32 id = cls_of(a[0]); int dims = 0; while (K(id)->elem) { id = K(id)->elem; dims++; }
	const char* s = vm_name(K(id)->name), *p = s; for (const char* q = s; *q; q++) if (*q == '/' || (*q == '$' && q[1])) p = q + 1; while (*p >= '0' && *p <= '9') p++;
	char b[600]; int n = sprintf(b, "%s", p); while (dims--) n += sprintf(b + n, "[]"); a[0] = vm_string(b, n);
}
static u32 by_name(u32 str) { char b[600]; int n = vm_chars(str, b, sizeof b); for (int i = 0; i < n; i++) if (b[i] == '.') b[i] = '/'; return vm_class_n(b, n); }
N(c_forname) { NPE(a[0]); u32 id = by_name(a[0]); if (!id) { char b[600]; vm_chars(a[0], b, sizeof b); vm_throw("java/lang/ClassNotFoundException", b); return; } if (!vm_init(id)) return; a[0] = vm_class_object(id); }
N(c_isinst) { a[0] = a[1] && vm_isa(CID(a[1]), cls_of(a[0])); }
N(c_assign) { NPE(a[1]); a[0] = vm_isa(cls_of(a[1]), cls_of(a[0])); }
N(c_isitf) { u32 k = cls_of(a[0]); a[0] = !K(k)->elem && K(k)->flags >> 9 & 1; }
N(c_isarr) { a[0] = K(cls_of(a[0]))->elem != 0; }
N(c_isprim) { a[0] = cls_of(a[0]) <= S_VOID; }
N(c_super) { u32 k = cls_of(a[0]); a[0] = K(k)->flags & 0x200 || !K(k)->super ? 0 : vm_class_object(K(k)->super); }
N(c_flags) { a[0] = K(cls_of(a[0]))->flags & ~0x20; }
N(c_prim) { char b[20]; vm_chars(a[0], b, 20); a[0] = vm_class_object(vm_class(b)); }
N(c_ifs) { const Class* c = K(cls_of(a[0])); ONCE(ca, vm_array_class(vm_class("java/lang/Class"))); u32 n = c->elem ? 2 : c->shift, r = vm_array(ca, n); HOLD(r); for (u32 i = 0; i < n; i++) { u32 o = vm_class_object(vm.ifs[c->ifs + i]); DATA(u32, r)[i] = o; } DROP(1); a[0] = r; }
N(c_enums) {
	u32 id = cls_of(a[0]); ONCE(e, vm_class("java/lang/Enum")); ONCE(off, vm_field(vm_class("java/lang/Class"), "enumConstants")); u32 self = a[0], have = FLD(u32, self, off); if (have) { a[0] = have; return; }
	if ((int)K(id)->super != e) { a[0] = 0; return; } if (!vm_init(id)) return;
	for (u32 i = 0; i < K(id)->nm; i++) { u32 m = K(id)->m0 + i; Sel s = vm_sel(vm_info(m).sel); if (vm_named(s.text[0], "values") && vm_name(s.text[1])[1] == ')') { u32 r = (u32)vm_call(m, NULL, 0); if (!vm.exc_) FLD(u32, self, off) = r; a[0] = r; return; } }
	a[0] = 0;
}
// "(ILjava/lang/String;)" to an array of classes, or only the class after it
static u32 desc_class(const char** p) { const char* s = *p, *q = s; while (*q == '[') q++; if (*q == 'L') while (*q != ';') q++; q++; *p = q; if (*s == 'L') return vm_class_n(s + 1, (int)(q - s) - 2); if (*s == '[') return vm_class_n(s, (int)(q - s)); return (u32)(strchr("ZBCSIJFDV", *s) - "ZBCSIJFDV") + 1; }
static u32 params(const char* d0, u32* ret) { char d[4000]; snprintf(d, sizeof d, "%s", d0); int n = 0; const char* p = d + 1; while (*p != ')') { desc_class(&p); n++; } ONCE(ca, vm_array_class(vm_class("java/lang/Class"))); u32 r = vm_array(ca, n); HOLD(r); p = d + 1; for (int i = 0; i < n; i++) { u32 o = vm_class_object(desc_class(&p)); DATA(u32, r)[i] = o; } p++; if (ret) *ret = vm_class_object(desc_class(&p)); DROP(1); return r; }
static void setf(u32 o, const char* f, u32 v) { int p = vm_field(CID(o), f); if (p >= 0) FLD(u32, o, p) = v; }
static u32 getf(u32 o, const char* f) { int p = vm_field(CID(o), f); return p < 0 ? 0 : FLD(u32, o, p); }
static void members(u32* a, int kind) { // 0 methods, 1 constructors, 2 fields
	const Class* c = K(cls_of(a[0])); u32 self = a[0]; bool pub = a[1]; u32 id = vm_class(kind == 0 ? "java/lang/reflect/Method" : kind == 1 ? "java/lang/reflect/Constructor" : "java/lang/reflect/Field"), total = kind == 2 ? c->nf : c->nm, n = 0; u32 pick[4000];
	for (u32 i = 0; i < total && n < 4000; i++) { Info in = {0}; if (kind < 2) in = vm_info(c->m0 + i); u32 fl = kind == 2 ? vm_fieldn(c->f0 + i).flags : in.flags; const char* nm = kind == 2 ? "x" : vm_name(vm_sel(in.sel).text[0]); if (pub && !(fl & 1)) continue; if (kind < 2 && (!strcmp(nm, "<init>")) != kind) continue; if (!strcmp(nm, "<clinit>")) continue; pick[n++] = i; }
	u32 r = vm_array(vm_array_class(id), n); HOLD(r); u32 none = vm_array(vm_array_class(vm_class("java/lang/Class")), 0); HOLD(none);
	for (u32 i = 0; i < n; i++) { u32 o = vm_new(id); DATA(u32, r)[i] = o; setf(o, "clazz", self);
		if (kind == 2) { Field f = vm_fieldn(c->f0 + pick[i]); setf(o, "slot", pick[i]); setf(o, "modifiers", f.flags); setf(o, "name", vm_intern(vm_text(f.name))); char ds[300]; snprintf(ds, sizeof ds, "%s", vm_name(f.desc)); const char* d = ds; u32 t = desc_class(&d); setf(o, "type", t ? vm_class_object(t) : 0); }
		else { Info in = vm_info(c->m0 + pick[i]); Sel s = vm_sel(in.sel); setf(o, "slot", pick[i]); setf(o, "modifiers", in.flags); if (!kind) setf(o, "name", vm_intern(vm_text(s.text[0]))); u32 ret; u32 p = params(vm_name(s.text[1]), &ret); setf(o, "parameterTypes", p); if (!kind) setf(o, "returnType", ret); setf(o, "exceptionTypes", none); } }
	DROP(2); a[0] = r;
}
N(c_methods) { members(a, 0); } N(c_ctors) { members(a, 1); } N(c_fields) { members(a, 2); }

// ---- calling through reflection
static const char* BOX[] = {0, "java/lang/Boolean", "java/lang/Byte", "java/lang/Character", "java/lang/Short", "java/lang/Integer", "java/lang/Long", "java/lang/Float", "java/lang/Double"};
static u32 box(u32 prim, const u32* v) { static const char* D_[] = {0, "(Z)Ljava/lang/Boolean;", "(B)Ljava/lang/Byte;", "(C)Ljava/lang/Character;", "(S)Ljava/lang/Short;", "(I)Ljava/lang/Integer;", "(J)Ljava/lang/Long;", "(F)Ljava/lang/Float;", "(D)Ljava/lang/Double;"}; u32 k = vm_class(BOX[prim]); vm_init(k); return (u32)vm_call(vm_find(k, "valueOf", D_[prim]), v, prim == S_LONG || prim == S_DOUBLE ? 2 : 1); }
static int unbox(u32 prim, u32 o, u32* v) { // the number of words
	int p = vm_field(CID(o), "value"); const char* n = vm_name(K(CID(o))->name) + 10; i64 l = 0; double d = 0; bool fl = false;
	switch (*n) { case 'B': l = n[1] == 'y' ? FLD(i8, o, p) : FLD(u8, o, p); break; case 'C': l = FLD(u16, o, p); break; case 'S': l = FLD(i16, o, p); break; case 'I': l = FLD(i32, o, p); break; case 'L': l = L(PTR(u32, o + p)); break; case 'F': d = FLD(float, o, p); fl = true; break; case 'D': d = D(PTR(u32, o + p)); fl = true; }
	if (prim == S_LONG) { L(v) = l; return 2; } if (prim == S_DOUBLE) { D(v) = fl ? d : (double)l; return 2; } if (prim == S_FLOAT) { Fl(v) = fl ? (float)d : (float)l; return 1; } v[0] = (u32)l; return 1;
}
static void invoke(u32 mi, u32 obj, u32 args, u32* a, bool wrap) {
	Info in = vm_info(mi); u32 v[260], owner = M(mi)->cls; int n = 0; if (!(in.flags & 8)) { v[n++] = obj; } char ds[4000]; snprintf(ds, sizeof ds, "%s", vm_name(vm_sel(in.sel).text[1])); const char* d = ds + 1;
	for (int i = 0; *d != ')'; i++) { u32 t = desc_class(&d), x = args ? DATA(u32, args)[i] : 0; if (t && t < S_VOID) { NPE(x); n += unbox(t, x, v + n); } else v[n++] = x; }
	if (!vm_init(owner)) return; u64 r = vm_call(mi, v, n);
	if (vm.exc_) { u32 e = vm.exc_; vm.exc_ = 0; HOLD(e); u32 k = vm_class("java/lang/reflect/InvocationTargetException"); vm_init(k); u32 w = vm_new(k); HOLD(w); u32 q[2] = {w, e}; vm_call(vm_find(k, "<init>", "(Ljava/lang/Throwable;)V"), q, 2); DROP(2); vm.exc_ = w; return; }
	if (!wrap) return; d++; u32 t = desc_class(&d); u32 rv[2] = {(u32)r, (u32)(r >> 32)}; a[0] = t == S_VOID ? 0 : t && t < S_VOID ? box(t, rv) : rv[0];
}
static u32 reflected(u32 o) { // found by what it takes; the number inside may come from another Java
	u32 id = cls_of(getf(o, "clazz")), p = getf(o, "parameterTypes"); char name[300] = "<init>"; u32 n = getf(o, "name"); if (n) vm_chars(n, name, sizeof name);
	for (u32 i = 0; i < K(id)->nm; i++) { u32 m = K(id)->m0 + i; Sel s = vm_sel(vm_info(m).sel); if (!vm_named(s.text[0], name)) continue; char ds[4000]; snprintf(ds, sizeof ds, "%s", vm_name(s.text[1])); const char* d = ds + 1; u32 k = 0; bool ok = true; for (; *d != ')' && ok; k++) ok = k < LEN(p) && desc_class(&d) == cls_of(DATA(u32, p)[k]); if (ok && k == LEN(p)) return m; }
	return 0;
}
N(m_invoke) { u32 o = a[1], args = a[2]; u32 m = reflected(a[0]); if (!m) { vm_throw("java/lang/AbstractMethodError", "reflection"); return; } Info in = vm_info(m); if (!(in.flags & 8)) { NPE(o); if (!(in.flags & 2)) { u32 v = vm_virtual(CID(o), in.sel); if (v) m = v; } } invoke(m, o, args, a, true); }
N(k_new) { u32 m = reflected(a[0]), k = M(m)->cls, args = a[1]; if (K(k)->flags & 0x400) { vm_throw("java/lang/InstantiationException", vm_name(K(k)->name)); return; } if (!vm_init(k)) return; u32 o = vm_new(k); HOLD(o); invoke(m, o, args, a, false); DROP(1); a[0] = o; }
N(c_new) { u32 id = cls_of(a[0]); u32 m = vm_find(id, "<init>", "()V"); if (!m || M(m)->cls != id) { vm_throw("java/lang/InstantiationException", vm_name(K(id)->name)); return; } if (!vm_init(id)) return; u32 o = vm_new(id); HOLD(o); vm_call(m, &o, 1); DROP(1); a[0] = o; }
static u32* field_at(u32 f, u32 obj, u32* type) { u32 id = cls_of(getf(f, "clazz")); char n[300]; vm_chars(getf(f, "name"), n, sizeof n); *type = cls_of(getf(f, "type")); Field s; if (vm_static(id, n, &s)) { vm_init(id); return &vm.stat[s.off]; } return obj ? PTR(u32, obj + vm_field(id, n)) : NULL; }
N(f_get) { u32 t; u32* p = field_at(a[0], a[1], &t); NPE(p); if (t > S_VOID) { a[0] = *p; return; } u32 v[2] = {0, 0}; bool st = (u8*)p >= (u8*)vm.stat && p < vm.stat + 1000000; if (t == S_LONG || t == S_DOUBLE) { v[0] = p[0]; v[1] = p[1]; } else v[0] = st ? *p : t <= S_BYTE ? (u32)*(i8*)p : t == S_CHAR ? *(u16*)p : t == S_SHORT ? (u32)*(i16*)p : *p; a[0] = box(t, v); }
N(f_set) { u32 t; u32* p = field_at(a[0], a[1], &t); NPE(p); if (t > S_VOID) { *p = a[2]; return; } u32 v[2]; int n = unbox(t, a[2], v); bool st = p >= vm.stat && p < vm.stat + 1000000; if (n == 2) { p[0] = v[0]; p[1] = v[1]; } else if (st || t == S_INT || t == S_FLOAT) *p = v[0]; else if (t <= S_BYTE) *(u8*)p = v[0]; else *(u16*)p = v[0]; }
N(r_caller) { a[0] = vm.depth > 1 ? vm_class_object(vm.frames[vm.depth - 1].m->cls) : 0; }
N(r_access) { a[0] = K(cls_of(a[0]))->flags; }

// ---- arrays
u32 vm_multi(u32 cid, const i32* n, int d) { u32 r = vm_array(cid, n[0]); if (!r || d == 1) return r; HOLD(r); for (i32 i = 0; i < n[0]; i++) { u32 s = vm_multi(K(cid)->elem, n + 1, d - 1); if (!s) { DROP(1); return 0; } DATA(u32, r)[i] = s; } DROP(1); return r; }
N(ar_new) { NPE(a[0]); a[0] = vm_array(vm_array_class(cls_of(a[0])), a[1]); }
N(ar_multi) { i32 n[8]; u32 id = cls_of(a[0]); int d = LEN(a[1]); for (int i = 0; i < d; i++) { n[i] = DATA(i32, a[1])[i]; id = vm_array_class(id); } a[0] = vm_multi(id, n, d); }
N(ar_len) { NPE(a[0]); a[0] = LEN(a[0]); }
N(ar_get) { u32 o = a[0], i = a[1]; NPE(o); if (i >= LEN(o)) { vm_throw("java/lang/ArrayIndexOutOfBoundsException", NULL); return; } u32 e = K(CID(o))->elem, v[2] = {0, 0}; if (e > S_VOID) { a[0] = DATA(u32, o)[i]; return; } switch (e) { case S_BOOL: case S_BYTE: v[0] = DATA(i8, o)[i]; break; case S_CHAR: v[0] = DATA(u16, o)[i]; break; case S_SHORT: v[0] = DATA(i16, o)[i]; break; case S_INT: case S_FLOAT: v[0] = DATA(u32, o)[i]; break; default: v[0] = DATA(u32, o)[i * 2]; v[1] = DATA(u32, o)[i * 2 + 1]; } a[0] = box(e, v); }
N(ar_set) { u32 o = a[0], i = a[1]; NPE(o); if (i >= LEN(o)) { vm_throw("java/lang/ArrayIndexOutOfBoundsException", NULL); return; } u32 e = K(CID(o))->elem, v[2]; if (e > S_VOID) { DATA(u32, o)[i] = a[2]; return; } unbox(e, a[2], v); switch (K(CID(o))->shift) { case 0: DATA(u8, o)[i] = v[0]; break; case 1: DATA(u16, o)[i] = v[0]; break; case 2: DATA(u32, o)[i] = v[0]; break; default: DATA(u32, o)[i * 2] = v[0]; DATA(u32, o)[i * 2 + 1] = v[1]; } }
N(s_copy) {
	u32 s = a[0], d = a[2]; i32 sp = a[1], dp = a[3], n = a[4]; if (!s || !d) { vm_throw("java/lang/NullPointerException", NULL); return; }
	const Class* c = K(CID(s)), *t = K(CID(d)); if (!c->elem || !t->elem || c->shift != t->shift || (c->elem <= S_VOID) != (t->elem <= S_VOID)) { vm_throw("java/lang/ArrayStoreException", "arraycopy"); return; }
	if (sp < 0 || dp < 0 || n < 0 || (u32)sp + (u32)n > LEN(s) || (u32)dp + (u32)n > LEN(d)) { char b[120]; sprintf(b, "arraycopy: %d from %d of %u to %d of %u", n, sp, LEN(s), dp, LEN(d)); vm_throw("java/lang/ArrayIndexOutOfBoundsException", b); return; }
	if (c->elem > S_VOID && c != t && K(t->elem)->super) for (i32 i = 0; i < n; i++) { u32 v = DATA(u32, s)[sp + i]; if (v && !vm_isa(CID(v), t->elem)) { vm_throw("java/lang/ArrayStoreException", "arraycopy"); return; } }
	memmove(DATA(u8, d) + ((u32)dp << c->shift), DATA(u8, s) + ((u32)sp << c->shift), (u32)n << c->shift);
}

// ---- system
static i64 wall(void) {
#ifdef _WIN32
	FILETIME f; GetSystemTimeAsFileTime(&f); return (i64)(((u64)f.dwHighDateTime << 32 | f.dwLowDateTime) / 10000) - 11644473600000LL;
#else
	return (i64)osGetTime() - 2208988800000LL; // that clock starts in 1900
#endif
}
N(s_millis) { L(a) = wall(); } N(s_nanos) { L(a) = (i64)(vm_ms() * 1e6); }
N(s_vmtime) { i64 off = L(a + 1), ms = wall(); L(a) = (ms / 1000 - off) * 1000000000LL + ms % 1000 * 1000000; }
N(s_exit) { fprintf(stderr, "VM: exit %d\n", a[0]); vm_trace(); exit((int)a[0]); }
N(t_current) { a[0] = vm.thread; }
N(t_sleep) {
#ifdef _WIN32
	Sleep((DWORD)L(a));
#else
	svcSleepThread(L(a) * 1000000);
#endif
}
N(t_start) { vm_throw("java/lang/IllegalStateException", "threads are not there in singleplayer"); }
N(t_alive) { a[0] = a[0] == vm.thread; }
N(x_fill) {
	ONCE(bt, vm_field(vm_class("java/lang/Throwable"), "backtrace")); ONCE(dp, vm_field(vm_class("java/lang/Throwable"), "depth")); ONCE(ia, vm_class("[I")); ONCE(th, vm_class("java/lang/Throwable"));
	int d = vm.depth; while (d > 0 && vm.frames[d].m->cls == (u32)th && !(vm.frames[d].m->flags & IS_INIT)) d--; while (d > 0 && vm.frames[d].m->flags & IS_INIT && vm_isa(vm.frames[d].m->cls, th)) d--;
	int n = d < 24 ? d : 24; u32 e = a[0], r = vm_array(ia, n * 2); if (!r) return; for (int i = 0; i < n; i++) { const Frame* f = &vm.frames[d - i]; DATA(u32, r)[i * 2] = f->m->id; DATA(u32, r)[i * 2 + 1] = f->pc ? (u32)(f->pc - CODE(f->m)) : 0; } FLD(u32, e, bt) = r; FLD(u32, e, dp) = n; a[0] = e;
}
static void element(u32 el, u32 mi) { char b[600]; int n = short_name(vm_name(K(M(mi)->cls)->name), b); setf(el, "declaringClass", vm_string(b, n)); setf(el, "methodName", vm_text(vm_sel(vm_info(mi).sel).text[0])); setf(el, "lineNumber", (u32)-1); }
N(x_elements) { u32 b = getf(a[1], "backtrace"); for (u32 i = 0; i < LEN(a[0]) && b && i * 2 < LEN(b); i++) element(DATA(u32, a[0])[i], DATA(u32, b)[i * 2]); }
N(rt_free) { L(a) = vm.heapEnd - vm.heap - vm.live; } /* as of the last clean-up */ N(rt_total) { L(a) = vm.heapEnd - vm.heap; } N(rt_gc) { vm_gc(); }
N(str_intern) { a[0] = vm_intern(a[0]); }
N(priv) { u32 act = a[0]; NPE(act); static u32 s; if (!s) { s = vm_info(vm_find(vm_class("java/security/PrivilegedAction"), "run", "()Ljava/lang/Object;")).sel; } u32 m = vm_virtual(CID(act), s); a[0] = (u32)vm_call(m, &act, 1); }

// ---- numbers
N(raw_l) { (void)a; } N(m_sin) { D(a) = sin(D(a)); } N(m_cos) { D(a) = cos(D(a)); } N(m_tan) { D(a) = tan(D(a)); } N(m_asin) { D(a) = asin(D(a)); } N(m_acos) { D(a) = acos(D(a)); } N(m_atan) { D(a) = atan(D(a)); } N(m_exp) { D(a) = exp(D(a)); } N(m_log) { D(a) = log(D(a)); } N(m_log10) { D(a) = log10(D(a)); } N(m_sqrt) { D(a) = sqrt(D(a)); } N(m_atan2) { D(a) = atan2(D(a), D(a + 2)); } N(m_pow) { D(a) = pow(D(a), D(a + 2)); } N(m_floor) { D(a) = floor(D(a)); } N(m_ceil) { D(a) = ceil(D(a)); } N(m_hypot) { D(a) = hypot(D(a), D(a + 2)); } N(m_cbrt) { D(a) = cbrt(D(a)); }

// ---- memory by place: the snapshot holds places as the PC's Java laid them out, ours start at 0x10000
static u32* joff0;
static u8* where(u32 o, i64 off) {
	if (!o) return (u8*)(uintptr_t)off; if (K(CID(o))->elem) return PTR(u8, o) + off - 8; if (off >= 0x10000) return PTR(u8, o) + (off - 0x10000);
	if (!joff0) { joff0 = calloc(vm.ncls + 1000, 4); for (u32 i = vm.njoff; i--; ) joff0[vm.joff[i * 3]] = i + 1; }
	static struct { u32 c, off, at; } way[512]; u32 c0 = CID(o), h = (c0 * 7 + (u32)off) & 511; if (way[h].c == c0 && way[h].off == off) return PTR(u8, o) + way[h].at;
	for (u32 c = c0; c; c = K(c)->super) for (u32 i = joff0[c]; i && i <= vm.njoff && vm.joff[(i - 1) * 3] == c; i++) if (vm.joff[(i - 1) * 3 + 1] == off) { way[h].c = c0; way[h].off = (u32)off; way[h].at = vm.joff[(i - 1) * 3 + 2]; return PTR(u8, o) + way[h].at; }
	fprintf(stderr, "VM: no field at %lld in %s\n", (long long)off, vm_name(K(c0)->name)); vm_trace(); exit(3);
}
#define AT where(a[1], L(a + 2))
N(u_get4) { a[0] = *(u32*)AT; } N(u_get8) { u32* p = (u32*)AT; a[0] = p[0]; a[1] = p[1]; } N(u_get1) { a[0] = *(i8*)AT; } N(u_get2) { a[0] = *(i16*)AT; } N(u_getc) { a[0] = *(u16*)AT; }
N(u_put4) { *(u32*)AT = a[4]; } N(u_put8) { u32* p = (u32*)AT; p[0] = a[4]; p[1] = a[5]; } N(u_put1) { *(u8*)AT = a[4]; } N(u_put2) { *(u16*)AT = a[4]; }
N(u_cas4) { u32* p = (u32*)AT; if (*p == a[4]) { *p = a[5]; a[0] = 1; } else a[0] = 0; } N(u_cas8) { u32* p = (u32*)AT; if (p[0] == a[4] && p[1] == a[5]) { p[0] = a[6]; p[1] = a[7]; a[0] = 1; } else a[0] = 0; }
N(u_cax4) { u32* p = (u32*)AT, v = *p; if (v == a[4]) *p = a[5]; a[0] = v; }
N(u_add4) { u32* p = (u32*)AT, v = *p; *p = v + a[4]; a[0] = v; } N(u_add8) { l4* p = (l4*)AT; i64 v = *p; *p = v + L(a + 4); L(a) = v; } N(u_swap4) { u32* p = (u32*)AT, v = *p; *p = a[4]; a[0] = v; }
N(u_base) { a[0] = 16; } N(u_scale) { a[0] = 1u << K(cls_of(a[1]))->shift; }
N(u_off2) { char b[200]; vm_chars(a[2], b, sizeof b); L(a) = 0x10000 + vm_field(cls_of(a[1]), b); }
N(u_off1) { char b[200]; vm_chars(getf(a[1], "name"), b, sizeof b); L(a) = 0x10000 + vm_field(cls_of(getf(a[1], "clazz")), b); }
N(u_init) { vm_init(cls_of(a[1])); } N(u_shinit) { a[0] = !vm.ready[cls_of(a[1])]; } N(u_alloc) { u32 id = cls_of(a[1]); if (vm_init(id)) a[0] = vm_new(id); }
N(u_newarr) { a[0] = vm_array(vm_array_class(cls_of(a[1])), a[2]); }
N(u_throw) { vm.exc_ = a[1]; }

void vm_varhandle(const VarH* hd, u32* a) {
	static struct { u32 c; char kind[60]; } kinds[16]; int ki = 0; u32 kc = CID(a[0]); while (ki < 15 && kinds[ki].c && kinds[ki].c != kc) ki++; if (kinds[ki].c != kc) { kinds[ki].c = kc; snprintf(kinds[ki].kind, 60, "%s", vm_name(K(kc)->name) + 17); }
	const char* op = hd->op, *kind = kinds[ki].kind; u32 o = a[1], *v; u8* p; int w = kind[9] == 'O' || kind[9] == 'I' ? 4 : kind[9] == 'L' ? 8 : 1; NPE(o);
	if (strstr(kind, "$Array")) { if (a[2] >= LEN(o)) { vm_throw("java/lang/ArrayIndexOutOfBoundsException", NULL); return; } p = DATA(u8, o) + a[2] * w; v = a + 3; }
	else if (strstr(kind, "$FieldInstance")) { p = where(o, L(PTR(u32, a[0] + vm_field(CID(a[0]), "fieldOffset")))); v = a + 2; } else { fprintf(stderr, "VM: handle %s\n", kind); exit(3); }
	u32 old[2] = {w == 1 ? *p : *(u32*)p, w == 8 ? ((u32*)p)[1] : 0}; int n = w == 8 ? 2 : 1;
#define PUT(x) (w == 1 ? (void)(*p = *(x)) : (void)memcpy(p, x, w))
	if (!strncmp(op, "getAndSet", 9)) PUT(v); else if (!strncmp(op, "getAndAdd", 9)) { if (w == 8) L(p) += L(v); else *(u32*)p += *v; } else if (!strncmp(op, "getAndBitwise", 13)) { fprintf(stderr, "VM: %s\n", op); exit(3); }
	else if (!strncmp(op, "set", 3)) { PUT(v); return; } else if (!strncmp(op, "get", 3)) { }
	else { bool ok = old[0] == v[0] && (n == 1 || old[1] == v[1]); if (ok) PUT(v + n); if (!strncmp(op, "compareAndExchange", 18)) { a[0] = old[0]; if (n == 2) a[1] = old[1]; } else a[0] = ok; return; }
	a[0] = old[0]; if (n == 2) a[1] = old[1];
}

static u32 handle(u32 type, const char* what) { char b[100]; sprintf(b, "java/lang/invoke/VarHandle%s$%s", type > S_VOID ? "Objects" : type == S_INT ? "Ints" : type == S_LONG ? "Longs" : "Booleans", what); u32 k = vm_class(b); if (!k) { fprintf(stderr, "VM: no %s\n", b); exit(3); } return vm_new(k); }
N(v_find) { char b[200]; u32 k = cls_of(a[1]); vm_chars(a[2], b, sizeof b); u32 t = cls_of(a[3]); u32 h = handle(t, "FieldInstanceReadWrite"); L(PTR(u32, h + vm_field(CID(h), "fieldOffset"))) = 0x10000 + vm_field(k, b); a[0] = h; }
N(v_array) { a[0] = handle(K(cls_of(a[0]))->elem, "Array"); }

// ---- files
static FILE* files[64]; static i64 fileKeys[64]; static int nextFile = 3;
static void path_of(u32 s, char* b) { int n = vm_chars(s, b, 500); for (int i = 0; i < n; i++) if (b[i] == '\\') b[i] = '/'; while (n > 1 && b[n - 1] == '/' && b[n - 2] != ':') b[--n] = 0;
#ifndef _WIN32
	vm_path(b); return;
#endif
	const char* root = getenv("SPROOT"); static char from[300]; static int fl = -1; if (fl < 0) { from[0] = 0; const char* q = getenv("SPFROM"); if (q) strcpy(from, q); fl = (int)strlen(from); } if (root && fl && !strncmp(b, from, fl)) { char c[600]; sprintf(c, "%s%s", root, b + fl); strcpy(b, c); } }
static int fdO, hdO; static u32 fd_of(u32 stream) { static u32 k; if (!k) { k = vm_class("java/io/FileDescriptor"); fdO = vm_field(k, "fd"); hdO = vm_field(k, "handle"); } return getf(stream, "fd"); }
static bool file_open(u32 stream, u32 name, const char* mode) {
	char b[700]; path_of(name, b); FILE* f = fopen(b, mode); if (getenv("VMFILES")) fprintf(stderr, "file %s %s\n", mode, b); if (!f && !strcmp(mode, "r+b")) f = fopen(b, "w+b"); struct stat st; if (f && !stat(b, &st) && S_ISDIR(st.st_mode)) { fclose(f); f = NULL; }
	if (!f) { char m[800]; sprintf(m, "%s (The system cannot find the file specified)", b); vm_throw("java/io/FileNotFoundException", m); return false; }
	int i = 0; while (i < 64 && files[i]) i++; if (i == 64) { fclose(f); vm_throw("java/io/IOException", "too many files"); return false; } files[i] = f; fileKeys[i] = 0x7000000 + nextFile++; u32 d = fd_of(stream); L(PTR(u32, d + hdO)) = fileKeys[i]; return true;
}
static FILE* file_of(u32 stream) {
	u32 d = fd_of(stream); int fd = FLD(i32, d, fdO); i64 h = L(PTR(u32, d + hdO)); if (fd == 1 || fd == 2) return fd == 1 ? stdout : stderr; for (int i = 0; i < 64; i++) if (files[i] && fileKeys[i] == h) return files[i];
	u32 path = getf(stream, "path"); if (path && h != -1) { if (file_open(stream, path, "rb")) return file_of(stream); return NULL; } // opened before the snapshot was made
	vm_throw("java/io/IOException", "Stream Closed"); return NULL;
}
N(fi_open) { file_open(a[0], a[1], "rb"); } N(fo_open) { file_open(a[0], a[1], a[2] ? "ab" : "wb"); } N(ra_open) { file_open(a[0], a[1], a[2] & 1 ? "rb" : "r+b"); }
N(f_read1) { FILE* f = file_of(a[0]); if (f) a[0] = (u32)fgetc(f); }
N(f_read) { u32 b = a[1]; i32 o = a[2], n = a[3]; NPE(b); if (o < 0 || n < 0 || o + n > (i32)LEN(b)) { vm_throw("java/lang/IndexOutOfBoundsException", NULL); return; } FILE* f = file_of(a[0]); if (!f) return; size_t r = n ? fread(DATA(u8, b) + o, 1, n, f) : 0; a[0] = n && !r ? (u32)-1 : (u32)r; }
N(f_write1) { FILE* f = file_of(a[0]); if (f) fputc((int)a[1], f); }
N(f_write) { FILE* f = file_of(a[0]); if (f && a[3]) { fwrite(DATA(u8, a[1]) + a[2], 1, a[3], f); 
#ifdef _WIN32
	if (f == stdout) fflush(f);
#endif
	 } }
N(f_seek) { FILE* f = file_of(a[0]); if (f) fseeko64_(f, L(a + 1), SEEK_SET); }
N(f_tell) { FILE* f = file_of(a[0]); if (f) L(a) = ftello64_(f); }
N(f_len) { FILE* f = file_of(a[0]); if (f) { i64 p = ftello64_(f); fseeko64_(f, 0, SEEK_END); i64 n = ftello64_(f); fseeko64_(f, p, SEEK_SET); L(a) = n; } }
N(f_skip) { FILE* f = file_of(a[0]); if (f) { i64 n = L(a + 1); fseeko64_(f, n, SEEK_CUR); L(a) = n; } }
N(f_avail) { FILE* f = file_of(a[0]); if (f) { i64 p = ftello64_(f); fseeko64_(f, 0, SEEK_END); i64 n = ftello64_(f); fseeko64_(f, p, SEEK_SET); a[0] = (u32)(n - p); } }
N(f_close) { u32 d = a[0]; fd_of(d); if (!hdO) return; i64 h = L(PTR(u32, d + hdO)); for (int i = 0; i < 64; i++) if (files[i] && fileKeys[i] == h) { fclose(files[i]); files[i] = NULL; } L(PTR(u32, d + hdO)) = -1; }
static bool fpath(u32 file, char* b) { u32 p = getf(file, "path"); if (!p) return false; path_of(p, b); return true; }
N(w_attr) { char b[700]; struct stat s; a[0] = fpath(a[1], b) && !stat(b, &s) ? 1 | (S_ISDIR(s.st_mode) ? 4 : 2) : 0; }
N(w_len) { char b[700]; struct stat s; L(a) = fpath(a[1], b) && !stat(b, &s) ? s.st_size : 0; }
N(w_time) { char b[700]; struct stat s; L(a) = fpath(a[1], b) && !stat(b, &s) ? (i64)s.st_mtime * 1000 : 0; }
N(w_access) { char b[700]; struct stat s; a[0] = fpath(a[1], b) && !stat(b, &s); }
N(w_create) { char b[700]; path_of(a[1], b); struct stat s; if (!stat(b, &s)) { a[0] = 0; return; } FILE* f = fopen(b, "wb"); if (!f) { vm_throw("java/io/IOException", b); return; } fclose(f); a[0] = 1; }
N(w_delete) { char b[700]; a[0] = fpath(a[1], b) && (!remove(b) || !rmdir(b)); }
N(w_mkdir) { char b[700]; a[0] = fpath(a[1], b) && !makedir(b); }
N(w_rename) { char b[700], c[700]; fpath(a[1], b); fpath(a[2], c); a[0] = !rename(b, c); }
N(w_list) { char b[700]; fpath(a[1], b); DIR* d = opendir(b); if (!d) { a[0] = 0; return; } static char* names[4000]; int n = 0; struct dirent* e; while ((e = readdir(d)) && n < 4000) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) names[n++] = strdup(e->d_name); closedir(d); u32 r = vm_array(vm_class("[Ljava/lang/String;"), n); HOLD(r); for (int i = 0; i < n; i++) { u32 s = vm_string(names[i], (int)strlen(names[i])); DATA(u32, r)[i] = s; free(names[i]); } DROP(1); a[0] = r; }
N(w_same) { a[0] = a[1]; }

// ---- map files
#include <zlib.h>
static bool unzip(const u8* from, int n, u8* to, int room) { z_stream z = {0}; if (n <= 0 || inflateInit2(&z, -15) != Z_OK) return false; z.next_in = (u8*)from; z.avail_in = n; z.next_out = to; z.avail_out = room; int r = inflate(&z, Z_FINISH); inflateEnd(&z); return r == Z_STREAM_END || r == Z_OK || r == Z_BUF_ERROR; }
N(g_buffer) { u32 b = a[0], out = a[1]; int at = getf(b, "position") + getf(b, "offset"); NPE(out); unzip(DATA(u8, getf(b, "hb")) + at + 10, getf(b, "limit") - getf(b, "position") - 18, DATA(u8, out), LEN(out)); }
N(g_bytes) { u32 out = a[0], in = a[1]; int at = a[2], n = a[3]; const u8* p = DATA(u8, in) + at; a[0] = p[0] == 31 && p[1] == 0x8B && unzip(p + 10, n - at - 18, DATA(u8, out), LEN(out)); }

// ---- how long ticks take
#ifndef _WIN32
void tick_begin(void); void tick_end(void);
N(b_begin) { tick_begin(); } N(b_end) { tick_end(); }
#else
static double tk, tkGc; static u64 tkMade, tkCalls; static u32 tkRead, tkBytes; static FILE* tkf;
#ifdef PROFILE
void vm_used(void);
#endif
N(b_begin) { tk = vm_ms(); tkGc = vm.gcMs; tkMade = vm.made; tkCalls = vm.calls; tkRead = vm.reads + vm.segReads; tkBytes = vm.readBytes; }
N(b_end) { static int n; if (!tkf) tkf = fopen("ticks.csv", "w"); double t = vm_ms(), g = vm.gcMs - tkGc; fprintf(tkf, "%lld,%.0f,%llu,%u,%u,%.0f,%u,%u\n", (long long)wall(), (t - tk - g) * 1000, (unsigned long long)(vm.made - tkMade), vm.live >> 10, (u32)(vm.calls - tkCalls), g * 1000, vm.reads + vm.segReads - tkRead, vm.readBytes - tkBytes); if (++n % 10 == 0) fflush(tkf);
#ifdef PROFILE
	if (n % 100 == 0) vm_used();
#endif
 }

#endif

// ---- the client: over a socket on the PC, inside the program on the 3DS
extern void vm_idle(void);
static void tidy(i32 ms) { static double longest = 50; double t = vm_ms(); u64 n = vm.gcs; if (ms > longest * 1.3) { vm_tidy(1 << 20); if (vm.gcs != n) longest = vm_ms() - t; } } // while nobody waits
#ifdef _WIN32
#include <winsock2.h>
static SOCKET server = INVALID_SOCKET, conns[8]; int vm_port;
static void net_start(void) { static bool done; if (done) return; done = true; WSADATA w; WSAStartup(MAKEWORD(2, 2), &w); server = socket(AF_INET, SOCK_STREAM, 0); struct sockaddr_in s = {0}; s.sin_family = AF_INET; s.sin_addr.s_addr = htonl(INADDR_LOOPBACK); s.sin_port = htons((u_short)vm_port); if (bind(server, (struct sockaddr*)&s, sizeof s) || listen(server, 4)) { fprintf(stderr, "VM: port %d is taken\n", vm_port); exit(4); } u_long one = 1; ioctlsocket(server, FIONBIO, &one); for (int i = 0; i < 8; i++) conns[i] = INVALID_SOCKET; }
N(l_accept) { net_start(); SOCKET s = accept(server, NULL, NULL); a[0] = (u32)-1; if (s == INVALID_SOCKET) return; for (int i = 0; i < 8; i++) if (conns[i] == INVALID_SOCKET) { int one = 1; setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (char*)&one, sizeof one); conns[i] = s; a[0] = i; return; } closesocket(s); }
N(l_read) { int i = a[1]; if (conns[i] == INVALID_SOCKET) { a[0] = (u32)-1; return; } int n = recv(conns[i], DATA(char, a[2]), LEN(a[2]), 0); a[0] = n > 0 ? (u32)n : n < 0 && WSAGetLastError() == WSAEWOULDBLOCK ? 0 : (u32)-1; }
N(l_write) { int i = a[1]; if (conns[i] == INVALID_SOCKET) return; const char* p = DATA(char, a[2]) + a[3]; int n = a[4]; while (n > 0) { int k = send(conns[i], p, n, 0); if (k <= 0) { if (WSAGetLastError() != WSAEWOULDBLOCK) return; Sleep(1); continue; } p += k; n -= k; } }
N(l_close) { int i = a[1]; if (conns[i] != INVALID_SOCKET) { closesocket(conns[i]); conns[i] = INVALID_SOCKET; } }
N(l_idle) { vm_idle(); tidy(a[1]); fd_set r; FD_ZERO(&r); FD_SET(server, &r); for (int i = 0; i < 8; i++) if (conns[i] != INVALID_SOCKET) FD_SET(conns[i], &r); i32 ms = a[1]; struct timeval t = {ms / 1000, ms % 1000 * 1000}; select(0, &r, NULL, NULL, &t); }
#else
int link_accept(void); int link_read(int i, u8* d, int n); void link_write(int i, const u8* d, int n); void link_close(int i); void link_idle(int ms);
N(l_accept) { a[0] = (u32)link_accept(); } N(l_read) { a[0] = (u32)link_read(a[1], DATA(u8, a[2]), LEN(a[2])); } N(l_write) { link_write(a[1], DATA(u8, a[2]) + a[3], a[4]); } N(l_close) { link_close(a[1]); }
N(l_idle) { vm_idle(); double t = vm_ms(); tidy(a[1]); link_idle((i32)a[1] - (i32)(vm_ms() - t)); }
#endif

typedef struct { const char* cls, *name; Native fn; } Row;
static const Row rows[] = {
	{"*", "registerNatives", none}, {"*", "initIDs", none}, {"*", "initNative", none},
	{"java/lang/Object", "getClass", o_class}, {"java/lang/Object", "hashCode", o_hash}, {"java/lang/Object", "clone", o_clone}, {"java/lang/Object", "notify", none}, {"java/lang/Object", "notifyAll", none}, {"java/lang/Object", "wait", none},
	{"java/lang/Class", "getName0", c_name}, {"java/lang/Class", "initClassName", c_name}, {"java/lang/Class", "getSimpleName", c_simple}, {"java/lang/Class", "forName", c_forname}, {"java/lang/Class", "isInstance", c_isinst}, {"java/lang/Class", "isAssignableFrom", c_assign}, {"java/lang/Class", "isInterface", c_isitf}, {"java/lang/Class", "isArray", c_isarr}, {"java/lang/Class", "isPrimitive", c_isprim}, {"java/lang/Class", "getSuperclass", c_super}, {"java/lang/Class", "getModifiers", c_flags}, {"java/lang/Class", "getPrimitiveClass", c_prim}, {"java/lang/Class", "getInterfaces", c_ifs}, {"java/lang/Class", "desiredAssertionStatus", zero}, {"java/lang/Class", "getEnumConstantsShared", c_enums}, {"java/lang/Class", "getDeclaredMethods0", c_methods}, {"java/lang/Class", "getDeclaredConstructors0", c_ctors}, {"java/lang/Class", "getDeclaredFields0", c_fields}, {"java/lang/Class", "newInstance", c_new}, {"java/lang/Class", "getDeclaringClass0", zero}, {"java/lang/Class", "getEnclosingMethod0", zero}, {"java/lang/Class", "getGenericSignature0", zero}, {"java/lang/Class", "getRawAnnotations", zero}, {"java/lang/Class", "getClassLoader", zero}, {"java/lang/Class", "checkMemberAccess", none}, {"java/lang/Class", "isAnonymousClass", zero}, {"java/lang/Class", "getSigners", zero}, {"java/lang/Class", "getProtectionDomain0", zero},
	{"java/lang/reflect/Method", "invoke", m_invoke}, {"java/lang/reflect/Constructor", "newInstance", k_new}, {"java/lang/reflect/AccessibleObject", "setAccessible", none}, {"java/lang/reflect/Method", "setAccessible", none}, {"java/lang/reflect/Constructor", "setAccessible", none}, {"java/lang/reflect/Field", "setAccessible", none}, {"java/lang/reflect/Field", "get", f_get}, {"java/lang/reflect/Field", "set", f_set},
	{"jdk/internal/reflect/Reflection", "getCallerClass", r_caller}, {"jdk/internal/reflect/Reflection", "getClassAccessFlags", r_access}, {"jdk/internal/reflect/Reflection", "ensureMemberAccess", none}, {"jdk/internal/reflect/Reflection", "areNestMates", one},
	{"java/lang/reflect/Array", "newArray", ar_new}, {"java/lang/reflect/Array", "multiNewArray", ar_multi}, {"java/lang/reflect/Array", "getLength", ar_len}, {"java/lang/reflect/Array", "get", ar_get}, {"java/lang/reflect/Array", "set", ar_set},
	{"java/lang/System", "arraycopy", s_copy}, {"java/lang/System", "identityHashCode", o_hash}, {"java/lang/System", "currentTimeMillis", s_millis}, {"java/lang/System", "nanoTime", s_nanos}, {"java/lang/System", "getSecurityManager", zero}, {"jdk/internal/misc/VM", "getNanoTimeAdjustment", s_vmtime}, {"java/lang/Shutdown", "beforeHalt", none}, {"java/lang/Shutdown", "halt0", s_exit}, {"java/lang/System", "exit", s_exit},
	{"java/lang/Thread", "currentThread", t_current}, {"java/lang/Thread", "sleep", t_sleep}, {"java/lang/Thread", "yield", none}, {"java/lang/Thread", "start0", t_start}, {"java/lang/Thread", "isAlive", t_alive}, {"java/lang/Thread", "holdsLock", one}, {"java/lang/Thread", "setPriority0", none}, {"java/lang/Thread", "interrupt0", none}, {"java/lang/Thread", "isInterrupted", zero}, {"java/lang/Thread", "setNativeName", none},
	{"java/lang/Throwable", "fillInStackTrace(I)Ljava/lang/Throwable;", x_fill}, {"java/lang/StackTraceElement", "initStackTraceElements", x_elements}, {"java/lang/StackTraceElement", "computeFormat", none},
	{"java/lang/Runtime", "loadLibrary0", none}, {"java/lang/System", "loadLibrary", none}, {"java/lang/Runtime", "availableProcessors", one}, {"java/lang/Runtime", "freeMemory", rt_free}, {"java/lang/Runtime", "totalMemory", rt_total}, {"java/lang/Runtime", "maxMemory", rt_total}, {"java/lang/Runtime", "gc", rt_gc}, {"java/lang/String", "intern", str_intern}, {"java/lang/StringUTF16", "isBigEndian", zero}, {"java/lang/ref/Reference", "reachabilityFence", none},
	{"java/security/AccessController", "doPrivileged", priv}, {"java/security/AccessController", "getContext", zero}, {"java/security/AccessController", "getStackAccessControlContext", zero}, {"java/security/AccessController", "checkPermission", none},
	{"java/lang/Float", "floatToRawIntBits", same}, {"java/lang/Float", "intBitsToFloat", same}, {"java/lang/Double", "doubleToRawLongBits", raw_l}, {"java/lang/Double", "longBitsToDouble", raw_l},
#define MATH(n, f) {"java/lang/StrictMath", n, f}, {"java/lang/Math", n, f}
	MATH("sin", m_sin), MATH("cos", m_cos), MATH("tan", m_tan), MATH("asin", m_asin), MATH("acos", m_acos), MATH("atan", m_atan), MATH("exp", m_exp), MATH("log", m_log), MATH("log10", m_log10), MATH("sqrt", m_sqrt), MATH("atan2", m_atan2), MATH("pow", m_pow), MATH("floor", m_floor), MATH("ceil", m_ceil), MATH("hypot", m_hypot), MATH("cbrt", m_cbrt),
#define UN(n, f) {"jdk/internal/misc/Unsafe", n, f}
#define V3(n, f) UN(n, f), UN(n "Volatile", f), UN(n "Acquire", f), UN(n "Opaque", f), UN(n "Release", f)
	V3("getInt", u_get4), V3("getObject", u_get4), V3("getReference", u_get4), V3("getFloat", u_get4), V3("getLong", u_get8), V3("getDouble", u_get8), V3("getByte", u_get1), V3("getBoolean", u_get1), V3("getShort", u_get2), V3("getChar", u_getc), V3("putInt", u_put4), V3("putObject", u_put4), V3("putReference", u_put4), V3("putFloat", u_put4), V3("putLong", u_put8), V3("putDouble", u_put8), V3("putByte", u_put1), V3("putBoolean", u_put1), V3("putShort", u_put2), V3("putChar", u_put2),
	UN("compareAndSetInt", u_cas4), UN("compareAndSetObject", u_cas4), UN("compareAndSetLong", u_cas8), UN("weakCompareAndSetInt", u_cas4), UN("weakCompareAndSetObject", u_cas4), UN("weakCompareAndSetLong", u_cas8), UN("compareAndExchangeInt", u_cax4), UN("compareAndExchangeObject", u_cax4), UN("getAndAddInt", u_add4), UN("getAndAddLong", u_add8), UN("getAndSetInt", u_swap4), UN("getAndSetObject", u_swap4),
	UN("arrayBaseOffset", u_base), UN("arrayIndexScale", u_scale), UN("objectFieldOffset(Ljava/lang/Class;Ljava/lang/String;)J", u_off2), UN("objectFieldOffset(Ljava/lang/reflect/Field;)J", u_off1), UN("ensureClassInitialized", u_init), UN("shouldBeInitialized", u_shinit), UN("allocateInstance", u_alloc), UN("allocateUninitializedArray", u_newarr), UN("fullFence", none), UN("loadFence", none), UN("storeFence", none), UN("park", none), UN("unpark", none), UN("throwException", u_throw),
	{"java/lang/invoke/MethodHandles$Lookup", "findVarHandle", v_find}, {"java/lang/invoke/MethodHandles", "arrayElementVarHandle", v_array},
	{"java/io/FileInputStream", "open0", fi_open}, {"java/io/FileInputStream", "read0", f_read1}, {"java/io/FileInputStream", "readBytes", f_read}, {"java/io/FileInputStream", "skip0", f_skip}, {"java/io/FileInputStream", "available0", f_avail}, {"java/io/FileInputStream", "isRegularFile0", one},
	{"java/io/FileOutputStream", "open0", fo_open}, {"java/io/FileOutputStream", "write(IZ)V", f_write1}, {"java/io/FileOutputStream", "writeBytes", f_write},
	{"java/io/RandomAccessFile", "open0", ra_open}, {"java/io/RandomAccessFile", "read0", f_read1}, {"java/io/RandomAccessFile", "readBytes", f_read}, {"java/io/RandomAccessFile", "write0", f_write1}, {"java/io/RandomAccessFile", "writeBytes", f_write}, {"java/io/RandomAccessFile", "seek0", f_seek}, {"java/io/RandomAccessFile", "getFilePointer", f_tell}, {"java/io/RandomAccessFile", "length", f_len},
	{"java/io/FileDescriptor", "getHandle", zero_l}, {"java/io/FileDescriptor", "getAppend", zero}, {"java/io/FileDescriptor", "close0", f_close}, {"java/io/FileCleanable", "register", none}, {"java/io/FileCleanable", "unregister", none}, {"java/io/FileDescriptor", "registerCleanup", none}, {"java/io/FileDescriptor", "unregisterCleanup", none}, {"java/io/FileDescriptor", "close", f_close},
	{"java/io/WinNTFileSystem", "getBooleanAttributes", w_attr}, {"java/io/WinNTFileSystem", "getLength", w_len}, {"java/io/WinNTFileSystem", "getLastModifiedTime", w_time}, {"java/io/WinNTFileSystem", "checkAccess", w_access}, {"java/io/WinNTFileSystem", "createFileExclusively", w_create}, {"java/io/WinNTFileSystem", "delete", w_delete}, {"java/io/WinNTFileSystem", "createDirectory", w_mkdir}, {"java/io/WinNTFileSystem", "rename", w_rename}, {"java/io/WinNTFileSystem", "list", w_list}, {"java/io/WinNTFileSystem", "canonicalize", w_same},
	{"core/cache/gzip/GZipDecompressor", "decompress(Ljava/nio/ByteBuffer;[B)V", g_buffer}, {"core/cache/gzip/GZipDecompressor", "decompress([B[BII)Z", g_bytes}, {"core/tools/SlimBench", "begin", b_begin}, {"core/tools/SlimBench", "end", b_end},
	{"core/sp/SpLink$Native", "accept", l_accept}, {"core/sp/SpLink$Native", "read", l_read}, {"core/sp/SpLink$Native", "write", l_write}, {"core/sp/SpLink$Native", "close", l_close}, {"core/sp/SpLink$Native", "idle", l_idle},
	{0}
};
Native vm_native_list[400];
bool vm_natives(void) { u32 k = 0; for (; rows[k].cls; k++) vm_native_list[k + 1] = rows[k].fn; if (k != vm.p.nrows) fprintf(stderr, "VM: the snapshot was packed for other natives\n"); return k == vm.p.nrows; }
#ifdef _WIN32
u32 vm_native_row(int k, const char** cls, const char** name) { *cls = rows[k].cls; *name = rows[k].name; return rows[k].cls != NULL; }
#endif
void vm_pool_mark(void (*m)(u32));
void vm_natives_mark(void (*m)(u32)) { vm_pool_mark(m); }
