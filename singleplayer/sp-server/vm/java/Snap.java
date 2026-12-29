import java.io.*; import java.lang.instrument.Instrumentation; import java.lang.reflect.*; import java.net.URI; import java.nio.*; import java.nio.file.*; import java.util.*; import java.util.zip.*;
import sun.misc.Unsafe;

/**
 * Turns a started program into one file for our interpreter: its classes, its code and every object it can reach.
 * Runs inside the program, as an agent (for the list of loaded classes). usage: take(args), with args[2] the file and args[3] the first method.
 */
public class Snap {
	static Instrumentation inst; static Unsafe U;
	public static void premain(String a, Instrumentation i) { inst = i; }

	// ---- class files
	static class F { String name, desc; int flags, off = -1, con; C c; }
	static class M { C c; String name, desc; int flags, stack, locals, id; byte[] code; int[] exc; String key() { return name + desc; } }
	static class C { String name, sup; String[] ifs = {}; int flags, id, size; ByteBuffer b; int[] at; List<M> ms = new ArrayList<>(); List<F> fs = new ArrayList<>(); C parent, elem; int esize; boolean ready, laid; int[] map; int raw; List<C> kids = new ArrayList<>(); Class<?> real;
		Map<String, Integer> places = new HashMap<>(); List<Integer> table = new ArrayList<>(); int refs; Map<String, M> own = new HashMap<>(); int m0, f0; List<C> allIfs; List<int[]> vt = new ArrayList<>();
		String utf(int i) { try { int p = at[i]; return new DataInputStream(new ByteArrayInputStream(b.array(), p + 1, 2 + u2(p + 1))).readUTF(); } catch (IOException e) { throw new Error(e); } }
		int u2(int p) { return b.getShort(p) & 0xffff; }
		String cls(int i) { return i == 0 ? null : utf(u2(at[i] + 1)); }
		String[] ref(int i) { int nt = at[u2(at[i] + 3)]; return new String[]{cls(u2(at[i] + 1)), utf(u2(nt + 1)), utf(u2(nt + 3))}; }
		boolean itf() { return (flags & 0x200) != 0; }
	}
	static C parse(byte[] d) {
		C c = new C(); ByteBuffer b = c.b = ByteBuffer.wrap(d); int n = c.u2(8), p = 10; c.at = new int[n];
		for (int i = 1; i < n; i++) { c.at[i] = p; switch (b.get(p)) { case 1: p += 3 + c.u2(p + 1); break; case 3: case 4: case 9: case 10: case 11: case 12: case 17: case 18: p += 5; break; case 5: case 6: p += 9; i++; break; case 7: case 8: case 16: case 19: case 20: p += 3; break; case 15: p += 4; break; default: throw new Error("constant " + b.get(p)); } }
		c.flags = c.u2(p); c.name = c.cls(c.u2(p + 2)); c.sup = c.cls(c.u2(p + 4)); c.ifs = new String[c.u2(p + 6)]; p += 8; for (int i = 0; i < c.ifs.length; i++, p += 2) c.ifs[i] = c.cls(c.u2(p));
		for (int kind = 0; kind < 2; kind++) { int k = c.u2(p); p += 2;
			for (int i = 0; i < k; i++) { M m = new M(); m.c = c; m.flags = c.u2(p); m.name = c.utf(c.u2(p + 2)).intern(); m.desc = c.utf(c.u2(p + 4)).intern(); int a = c.u2(p + 6), con = 0; p += 8;
				for (int j = 0; j < a; j++) { int len = b.getInt(p + 2); String an = c.utf(c.u2(p));
					if (kind == 0 && an.equals("ConstantValue")) con = c.u2(p + 6);
					if (kind == 1 && an.equals("Code")) { int q = p + 6; m.stack = c.u2(q); m.locals = c.u2(q + 2); int l = b.getInt(q + 4); m.code = Arrays.copyOfRange(d, q + 8, q + 8 + l); q += 8 + l; m.exc = new int[c.u2(q) * 4]; q += 2; for (int x = 0; x < m.exc.length; x++, q += 2) m.exc[x] = c.u2(q); }
					p += 6 + len; }
				if (kind == 0) { F f = new F(); f.c = c; f.name = m.name; f.desc = m.desc; f.flags = m.flags; f.con = con; c.fs.add(f); } else { c.ms.add(m); c.own.put(m.key(), m); } } }
		return c;
	}
	static final int[] LEN = new int[256];
	static {
		for (int i = 0; i < 202; i++) LEN[i] = 1; LEN[16] = 2; LEN[17] = 3; LEN[18] = 2; LEN[19] = LEN[20] = 3; for (int i = 21; i <= 25; i++) LEN[i] = 2; for (int i = 54; i <= 58; i++) LEN[i] = 2; LEN[132] = 3; for (int i = 153; i <= 168; i++) LEN[i] = 3; LEN[169] = 2; for (int i = 178; i <= 184; i++) LEN[i] = 3; LEN[185] = LEN[186] = 5; LEN[187] = 3; LEN[188] = 2; LEN[189] = 3; LEN[192] = LEN[193] = 3; LEN[197] = 4; LEN[198] = LEN[199] = 3; LEN[200] = LEN[201] = 5;
	}
	static int len(byte[] c, int p) { int o = c[p] & 0xff; if (o == 196) return (c[p + 1] & 0xff) == 132 ? 6 : 4; if (o == 170 || o == 171) { int q = (p + 4) & ~3; ByteBuffer b = ByteBuffer.wrap(c); return o == 170 ? q + 12 + 4 * (b.getInt(q + 8) - b.getInt(q + 4) + 1) - p : q + 8 + 8 * b.getInt(q + 4) - p; } return LEN[o]; }

	// ---- which classes
	static final Map<String, byte[]> bytes = new HashMap<>(); static final Map<String, Path> jrt = new HashMap<>();
	static final Map<String, C> all = new LinkedHashMap<>(); static final List<C> cs = new ArrayList<>(); static final Map<String, Integer> lost = new TreeMap<>();
	static final String[] OUT = {"java/lang/module/", "java/lang/ClassLoader", "java/lang/Module", "java/lang/NamedPackage", "java/lang/Package", "jdk/internal/module/", "jdk/internal/loader/", "jdk/internal/jimage/", "jdk/internal/jrtfs/", "jdk/internal/org/", "jdk/internal/jshell", "jdk/internal/agent",
		"sun/security/", "sun/net/", "sun/launcher/", "sun/invoke/", "sun/instrument/", "sun/awt/", "sun/java2d/", "sun/swing/", "sun/font/", "sun/print/", "sun/nio/ch/", "sun/nio/fs/", "java/awt/", "java/beans/", "java/applet/", "javax/", "com/sun/", "com/mysql/", "com/zaxxer/", "com/github/ajalt/", "com/google/protobuf/Descriptor", "org/sqlite/", "org/java_websocket/", "org/slf4j/", "io/github/classgraph/", "nonapi/", "java/rmi/", "java/util/jar/", "java/util/logging/", "java/util/prefs/", "java/net/http/", "java/lang/management/", "java/lang/instrument/", "java/security/cert/", "java/security/Provider", "java/util/concurrent/ForkJoin", "java/util/stream/Tripwire", "jdk/nio/zipfs/", "jdk/jfr/", "kotlin/script/", "org/objectweb/"};
	static final Set<String> INVOKE = Set.of("VarHandle", "VarHandleObjects$FieldInstanceReadOnly", "VarHandleObjects$FieldInstanceReadWrite", "VarHandleObjects$Array", "VarHandleObjects", "VarHandleInts$FieldInstanceReadWrite", "VarHandleInts$FieldInstanceReadOnly", "VarHandleInts$Array", "VarHandleInts", "VarHandleLongs$FieldInstanceReadWrite", "VarHandleLongs$FieldInstanceReadOnly", "VarHandleLongs", "VarHandleBooleans$FieldInstanceReadWrite", "VarHandleBooleans", "MethodHandles", "MethodHandles$Lookup", "MethodHandle", "MethodType", "SerializedLambda", "WrongMethodTypeException");
	static final String[] IN = {"sun/security/action/", "sun/net/util/IPAddressUtil", "java/awt/Point", "java/awt/geom/", "java/awt/Rectangle", "java/awt/Dimension", "java/awt/Shape", "java/awt/Polygon"};
	static boolean allowed(String n) {
		for (String i : IN) if (n.startsWith(i)) return true;
		if (n.startsWith("java/lang/invoke/")) return INVOKE.contains(n.substring(17));
		if (n.equals("Snap") || n.startsWith("Snap$")) return false;
		for (String o : OUT) if (n.startsWith(o)) return false; return bytes.containsKey(n) || jrt.containsKey(n);
	}
	static byte[] load(String n) { byte[] b = bytes.get(n); try { return b != null ? b : Files.readAllBytes(jrt.get(n)); } catch (IOException e) { throw new Error(e); } }
	static String slash(String n) { return n.replace('.', '/'); }

	static final String[] PRIM = {"boolean", "byte", "char", "short", "int", "long", "float", "double", "void"}; static final String PC = "ZBCSIJFDV"; static final int[] PS = {0, 0, 1, 1, 2, 3, 2, 3, 0};
	static C add(C c) { c.id = cs.size(); cs.add(c); all.put(c.name, c); return c; }
	/** The class with this name in the form of a class file ("a/B", "[I", "[La/B;"), or null when it is left out. */
	static C get(String n) {
		C c = all.get(n); if (c != null || all.containsKey(n)) return c;
		if (n.startsWith("[")) {
			String e = n.substring(1); C ec = e.startsWith("[") ? get(e) : e.startsWith("L") ? get(e.substring(1, e.length() - 1)) : cs.get(1 + PC.indexOf(e)); if (ec == null) { all.put(n, null); return null; }
			c = new C(); c.name = n; c.sup = "java/lang/Object"; c.ifs = new String[]{"java/lang/Cloneable", "java/io/Serializable"}; c.flags = 0x411; c.elem = ec; c.esize = e.length() == 1 ? PS[PC.indexOf(e)] : 2; c.ready = true; return add(c);
		}
		if (!allowed(n)) { all.put(n, null); return null; }
		return add(parse(load(n)));
	}

	// ---- objects
	static final IdentityHashMap<Object, Integer> index = new IdentityHashMap<>(1 << 21); static final List<Object> objs = new ArrayList<>(); static final List<Integer> hashes = new ArrayList<>(); static final ArrayDeque<Object> todo = new ArrayDeque<>();
	static final Map<Class<?>, long[]> refOff = new HashMap<>(); static final Map<String, Class<?>> loaded = new HashMap<>();
	static final Set<String> CUT = Set.of("java.lang.Class.classLoader", "java.lang.Class.reflectionData", "java.lang.Class.module", "java.lang.Class.annotationData", "java.lang.Class.classValueMap", "java.lang.Class.genericInfo", "java.lang.Class.newInstanceCallerCache", "java.lang.Class.cachedConstructor", "java.lang.Thread.contextClassLoader", "java.lang.Thread.inheritedAccessControlContext",
		"java.lang.ref.Reference.next", "java.lang.ref.Reference.discovered", "java.lang.reflect.Method.methodAccessor", "java.lang.reflect.Constructor.constructorAccessor", "java.lang.reflect.Field.fieldAccessor", "java.lang.reflect.Field.overrideFieldAccessor", "java.lang.invoke.VarHandle.vform", "java.lang.invoke.VarHandle.typesAndInvokers", "java.lang.reflect.Method.root", "java.lang.reflect.Constructor.root", "java.lang.ref.Cleaner.cleanable");
	static final Map<Class<?>, Boolean> okClass = new HashMap<>();
	static String cname(Class<?> k) { String n = slash(k.getName()); return n; }

	static void see(Object o) {
		if (o == null) return; long mark = U.getLong(o, 0L); if (index.containsKey(o)) return; // looking it up gives it a hash, so the mark is read first
		 int h = 0; if ((mark & 7) == 1) h = (int) (mark >>> 8) & 0x7fffffff; else if ((mark & 3) != 0) h = System.identityHashCode(o);
		Class<?> k = o instanceof Class ? (Class<?>) o : o.getClass();
		if (!Okay.ok(k) || !Okay.ok(o.getClass())) { lost.merge(k.getName() + (o instanceof Class ? " (class)" : ""), 1, Integer::sum); index.put(o, -1); return; }
		index.put(o, objs.size()); objs.add(o); hashes.add(h); todo.add(o);
	}
	static final class Okay { static boolean ok(Class<?> k) { Boolean b = okClass.get(k); if (b == null) { Class<?> e = k; while (e.isArray()) e = e.getComponentType(); okClass.put(k, b = e.isPrimitive() || e.getName().indexOf('/') < 0 && allowed(slash(e.getName()))); } return b; } }
	static long[] refsOf(Class<?> k) {
		long[] r = refOff.get(k); if (r != null) return r;
		List<Long> l = new ArrayList<>(); for (Class<?> c = k; c != null; c = c.getSuperclass()) for (Field f : c.getDeclaredFields()) if (!Modifier.isStatic(f.getModifiers()) && !f.getType().isPrimitive() && !CUT.contains(c.getName() + "." + f.getName())) l.add(U.objectFieldOffset(f));
		r = l.stream().mapToLong(x -> x).toArray(); refOff.put(k, r); return r;
	}
	static void walk() {
		while (!todo.isEmpty()) { Object o = todo.poll(); Class<?> k = o.getClass();
			if (k.isArray()) { if (!k.getComponentType().isPrimitive()) for (Object e : (Object[]) o) see(e); }
			else for (long off : refsOf(k)) see(U.getObject(o, off)); }
	}

	// ---- the file
	static class Out { byte[] a = new byte[1 << 20]; int n; void need(int k) { if (n + k > a.length) a = Arrays.copyOf(a, Math.max(a.length * 2, n + k)); }
		void u1(int v) { need(1); a[n++] = (byte) v; } void u2(int v) { u1(v); u1(v >> 8); } void u4(int v) { need(4); a[n++] = (byte) v; a[n++] = (byte) (v >> 8); a[n++] = (byte) (v >> 16); a[n++] = (byte) (v >> 24); } void u8(long v) { u4((int) v); u4((int) (v >> 32)); }
		void align(int k) { while (n % k != 0) u1(0); } void bytes(byte[] b) { need(b.length); System.arraycopy(b, 0, a, n, b.length); n += b.length; }
		void put4(int at, int v) { a[at] = (byte) v; a[at + 1] = (byte) (v >> 8); a[at + 2] = (byte) (v >> 16); a[at + 3] = (byte) (v >> 24); } }
	static final Out texts = new Out(); static final Map<String, Integer> textAt = new HashMap<>();
	static int text(String s) {
		Integer i = textAt.get(s); if (i != null) return i; texts.align(4); int at = texts.n; boolean wide = false; for (int k = 0; k < s.length(); k++) wide |= s.charAt(k) > 255;
		texts.u4(s.length() << 1 | (wide ? 1 : 0)); for (int k = 0; k < s.length(); k++) if (wide) texts.u2(s.charAt(k)); else texts.u1(s.charAt(k)); texts.u1(0); textAt.put(s, at); return at;
	}
	static final Map<String, Integer> lits = new LinkedHashMap<>(), sels = new LinkedHashMap<>(); static final Out statref = new Out(), vh = new Out();
	static int lit(String s) { Integer i = lits.get(s); if (i == null) lits.put(s, i = lits.size()); return i; }
	static int sel(String nd) { Integer i = sels.get(nd); if (i == null) sels.put(nd, i = sels.size()); return i; }

	static int words(String desc) { int n = 0; for (int i = 1; desc.charAt(i) != ')'; i++) { char ch = desc.charAt(i); n += ch == 'J' || ch == 'D' ? 2 : 1; while (desc.charAt(i) == '[') i++; if (desc.charAt(i) == 'L') i = desc.indexOf(';', i); } return n; }
	static int fsize(String d) { char c = d.charAt(0); return c == 'J' || c == 'D' ? 8 : c == 'Z' || c == 'B' ? 1 : c == 'C' || c == 'S' ? 2 : 4; }
	static boolean isRef(String d) { char c = d.charAt(0); return c == 'L' || c == '['; }

	static void lay(C c) {
		if (c.laid) return; c.laid = true; int at = 4; TreeSet<Integer> refs = new TreeSet<>();
		if (c.parent != null) { lay(c.parent); at = c.parent.raw; if (c.parent.map != null) for (int r : c.parent.map) refs.add(r); }
		if (c.elem != null) { c.size = 8; c.map = new int[0]; c.raw = 8; return; }
		List<F> mine = new ArrayList<>(); for (F f : c.fs) if ((f.flags & 8) == 0) mine.add(f);
		for (int s : new int[]{1, 2}) while ((at & 3) != 0) { final int z = s; F f = mine.stream().filter(x -> x.off < 0 && fsize(x.desc) == z).findFirst().orElse(null); if (f == null || (at & (s - 1)) != 0) break; f.off = at; at += s; }
		boolean big = mine.stream().anyMatch(f -> f.off < 0 && fsize(f.desc) >= 4); if (big) at = at + 3 & ~3;
		for (int s : new int[]{9, 8, 4, 2, 1}) for (F f : mine) if (f.off < 0 && (s == 9 ? isRef(f.desc) : fsize(f.desc) == s)) { at = at + (Math.min(s, 4) == 4 || s == 9 ? 3 : s - 1) & ~(s >= 4 ? 3 : s - 1); f.off = at; at += s == 9 ? 4 : s; if (s == 9) refs.add(f.off / 4); }
		c.raw = at; c.size = at + 7 & ~7; c.map = refs.stream().mapToInt(x -> x).toArray();
	}
	static F field(C c, String n, String d) {
		for (C k = c; k != null; k = k.parent) { for (F f : k.fs) if (f.name.equals(n) && f.desc.equals(d)) return f; for (C i : k.allIfs) for (F f : i.fs) if (f.name.equals(n) && f.desc.equals(d)) return f; } return null;
	}
	static M method(C c, String key) {
		for (C k = c; k != null; k = k.parent) { M m = k.own.get(key); if (m != null) return m; }
		M any = null; for (C k = c; k != null; k = k.parent) for (C i : k.allIfs) { M m = i.own.get(key); if (m != null && (m.flags & 0xA) == 0) { if (m.code != null) { if (any == null || any.code == null || i.allIfs.contains(any.c)) any = m; } else if (any == null) any = m; } } return any;
	}
	static List<C> ifsOf(C c) {
		if (c.allIfs != null) return c.allIfs; LinkedHashSet<C> l = new LinkedHashSet<>(); for (String s : c.ifs) { C i = get(s); if (i != null) l.add(i); } for (C i : new ArrayList<>(l)) l.addAll(ifsOf(i)); if (c.parent != null) l.addAll(ifsOf(c.parent)); return c.allIfs = new ArrayList<>(l);
	}
	static final Map<String, Boolean> over = new HashMap<>();
	static boolean overridden(C c, String key) { return over.computeIfAbsent(c.id + key, z -> { for (C k : c.kids) if (over0(k, key)) return true; return false; }); }
	static boolean over0(C c, String key) { M o = c.own.get(key); if (o != null && (o.flags & 10) == 0) return true; for (C k : c.kids) { M m = k.own.get(key); if (m != null && (m.flags & 10) == 0 || over0(k, key)) return true; } return false; }

	static int place(C c, int kind, long a, Integer second) { String key = kind + ":" + a + ":" + second; Integer i = c.places.get(key); if (i == null) { c.places.put(key, i = c.table.size()); c.table.add((int) a); if (second != null) c.table.add(second); } return i; }
	static final int LDC_S = 203, LDC_S_W = 204, LDC_C = 205, LDC_C_W = 206, GETS_L = 207, PUTS_L = 208, GETS_IC = 209, GETS_LC = 210, PUTS_IC = 211, PUTS_LC = 212, GETF_L = 213, GETF_B = 214, GETF_C = 215, GETF_S = 216, PUTF_L = 217, PUTF_B = 218, PUTF_S = 219, DIRECT = 220, DIRECT5 = 221, STATIC_C = 222, NEW_C = 223, LOST = 224, VARH = 226;

	static byte[] pack(M m) {
		C c = m.c; byte[] k = m.code.clone();
		for (int p = 0, l; p < k.length; p += l) {
			l = len(m.code, p); int op = k[p] & 0xff, x = op == 18 ? k[p + 1] & 0xff : l >= 3 ? (k[p + 1] & 0xff) << 8 | k[p + 2] & 0xff : 0, to = op, at = -1;
			switch (op) {
				case 18: case 19: { int t = c.b.get(c.at[x]), q = c.at[x] + 1; if (t == 3 || t == 4) at = place(c, 1, c.b.getInt(q), null); else if (t == 8) { at = place(c, 2, lit(c.utf(c.u2(q))), null); to = op == 18 ? LDC_S : LDC_S_W; } else if (t == 7) { C o = get(c.cls(x)); at = place(c, 3, o == null ? 0 : o.id, null); to = op == 18 ? LDC_C : LDC_C_W; } else { to = op == 18 ? LDC_C : LOST; at = 0; } break; }
				case 20: { long v = c.b.getLong(c.at[x] + 1); at = place(c, 4, (int) v, (int) (v >> 32)); break; }
				case 178: case 179: case 180: case 181: {
					String[] r = c.ref(x); C o = get(r[0]); F f = o == null ? null : field(o, r[1], r[2]); if (f == null) { to = LOST; at = place(c, 5, text(String.join(".", r)), null); break; }
					int s = fsize(r[2]); boolean st = op < 180, put = (op & 1) == 1;
					if (st != ((f.flags & 8) != 0)) throw new Error("static? " + String.join(".", r));
					if (st) { boolean wide = s == 8; if (f.c.ready || f.c == c && false) { to = put ? wide ? PUTS_L : 179 : wide ? GETS_L : 178; at = place(c, 6, f.off, null); } else { to = put ? wide ? PUTS_LC : PUTS_IC : wide ? GETS_LC : GETS_IC; at = place(c, 7, f.c.id, f.off); } }
					else { char d = r[2].charAt(0); to = put ? s == 8 ? PUTF_L : s == 1 ? PUTF_B : s == 2 ? PUTF_S : 181 : s == 8 ? GETF_L : s == 1 ? GETF_B : d == 'C' ? GETF_C : d == 'S' ? GETF_S : 180; at = f.off; }
					break; }
				case 182: case 183: case 184: case 185: {
					String[] r = c.ref(x); String key = r[1] + r[2]; C o = get(r[0]); int n = words(r[2]) + (op == 184 ? 0 : 1);
					if (r[0].equals("java/lang/invoke/VarHandle") && op == 182 && o.ms.stream().anyMatch(z -> z.name.equals(r[1]) && (z.flags & 0x100) != 0)) { to = VARH; int e = vh.n / 12; vh.u4(text(r[1])); vh.u4(text(r[2])); vh.u4(n); at = place(c, 8, e, null); break; }
					M t = o == null ? null : method(o, key); boolean five = op == 185;
					if (op == 183 && t != null && !r[1].equals("<init>") && !o.itf() && (c.flags & 0x20) != 0 && o != c) { M s = c.parent == null ? null : method(c.parent, key); if (s != null) t = s; }
					if (t == null && (op == 183 || op == 184)) { to = LOST; at = place(c, 5, text(String.join(".", r)), null); break; }
					if (op == 184) { to = t.c.ready ? 184 : STATIC_C; at = place(c, 9, t.id, null); break; }
					if (op == 183 || t != null && t.code != null && !t.c.itf() && ((t.flags & 0x12) != 0 || (t.c.flags & 0x10) != 0 || op == 182 && !overridden(o, key)) || t != null && t.code != null && (t.flags & 2) != 0) { to = five ? DIRECT5 : DIRECT; at = place(c, 9, t.id, null); break; }
					at = place(c, 10, sel(key) | n << 24, null); break; }
				case 187: { C o = get(c.cls(x)); if (o == null) { to = LOST; at = place(c, 5, text(c.cls(x)), null); } else { to = o.ready ? 187 : NEW_C; at = place(c, 3, o.id, null); } break; }
				case 189: { String e = c.cls(x); C o = get(e.startsWith("[") ? "[" + e : "[L" + e + ";"); if (o == null) { to = LOST; at = place(c, 5, text(e), null); } else at = place(c, 3, o.id, null); break; }
				case 192: case 193: case 197: { C o = get(c.cls(x)); at = place(c, 3, o == null ? 0 : o.id, null); break; }
				case 186: to = LOST; at = place(c, 5, text("invokedynamic"), null); break;
			}
			if (to == LOST && (c.name.startsWith("core/") || c.name.startsWith("content/"))) { String t = op == 186 ? "invokedynamic" : op == 187 || op == 189 ? c.cls(x) : c.ref(x)[0] + "." + c.ref(x)[1]; missing.computeIfAbsent(t, z -> new TreeSet<>()).add(c.name.substring(c.name.lastIndexOf('/') + 1) + "." + m.name); }
			k[p] = (byte) to; if (at >= 0) { if (l == 2) { if (at > 255) throw new Error("short " + c.name); k[p + 1] = (byte) at; } else { if (at > 65535) throw new Error("long " + c.name); k[p + 1] = (byte) at; k[p + 2] = (byte) (at >> 8); } }
		}
		return k;
	}
	/** Sizes of the numbers in the code, turned to the order the 3DS reads. */
	static void turn(byte[] k, byte[] from) {
		for (int p = 0, l; p < k.length; p += l) { l = len(from, p); int op = from[p] & 0xff;
			if (op == 17 || op >= 153 && op <= 168 || op == 198 || op == 199) swap2(k, p + 1); else if (op == 200 || op == 201) swap4(k, p + 1);
			else if (op == 196) { swap2(k, p + 2); if (l == 6) swap2(k, p + 4); } else if (op == 170 || op == 171) for (int q = p + 4 & ~3; q < p + l; q += 4) swap4(k, q); }
	}
	static void swap2(byte[] k, int p) { byte t = k[p]; k[p] = k[p + 1]; k[p + 1] = t; }
	static void swap4(byte[] k, int p) { swap2(k, p); swap2(k, p + 2); byte t = k[p]; k[p] = k[p + 2]; k[p + 2] = t; t = k[p + 1]; k[p + 1] = k[p + 3]; k[p + 3] = t; }

	static Object st(Field f) { return U.getObject(U.staticFieldBase(f), U.staticFieldOffset(f)); }

	public static void take(String[] a) throws Exception {
		Field uf = Unsafe.class.getDeclaredField("theUnsafe"); uf.setAccessible(true); U = (Unsafe) uf.get(null); long t0 = System.nanoTime();
		String[] jars = System.getProperty("snap.jars").split(";"), first = System.getProperty("snap.first").split(",");
		for (String j : jars) try (ZipFile z = new ZipFile(j)) { for (ZipEntry e : Collections.list(z.entries())) if (e.getName().endsWith(".class")) bytes.putIfAbsent(e.getName().substring(0, e.getName().length() - 6), z.getInputStream(e).readAllBytes()); }
		FileSystem fs = FileSystems.getFileSystem(URI.create("jrt:/")); for (String mod : new String[]{"java.base", "java.sql", "java.xml", "java.desktop", "java.management", "jdk.unsupported", "java.logging"}) { Path root = fs.getPath("/modules/" + mod); try (var s = Files.walk(root)) { for (Path p : (Iterable<Path>) s::iterator) { String n = root.relativize(p).toString(); if (n.endsWith(".class")) jrt.put(n.substring(0, n.length() - 6), p); } } }
		Class<?>[] have = inst.getAllLoadedClasses(); for (Class<?> k : have) if (!k.isArray() && k.getName().indexOf('/') < 0) loaded.putIfAbsent(slash(k.getName()), k);
		C none = new C(); none.name = "?"; none.ready = true; cs.add(none); for (String p : PRIM) { C c = new C(); c.name = p; c.flags = 0x411; c.ready = true; c.id = cs.size(); cs.add(c); }

		// every object, from what the classes hold
		see(Thread.currentThread()); List<Field> sf = new ArrayList<>();
		for (Class<?> k : loaded.values()) if (!k.isPrimitive() && Okay.ok(k) && !U.shouldBeInitialized(k)) { try { for (Field f : k.getDeclaredFields()) if (Modifier.isStatic(f.getModifiers())) { sf.add(f); if (!f.getType().isPrimitive()) see(st(f)); } } catch (LinkageError e) { System.out.println("SNAP: fields of " + k + ": " + e); } }
		walk();
		if (loaded.get("core/sp/SpSeed") != null) { List<Random> dice = new ArrayList<>(); for (Object o : objs) if (o.getClass() == Random.class) dice.add((Random) o); Class<?> k = loaded.get("core/sp/SpSeed"); k.getField("dice").set(null, dice.toArray(new Random[0])); see(k.getField("dice").get(null)); walk(); System.out.println("SNAP: dice " + dice.size()); }
		System.out.println("SNAP: " + objs.size() + " objects"); int lostAll = 0; for (int v : lost.values()) lostAll += v; System.out.println("SNAP: left out " + lostAll + " objects of " + lost.size() + " kinds: " + lost);

		// every class that can be named from the program's own
		for (String f : new String[]{"java/lang/Object", "java/lang/Class", "java/lang/String", "java/lang/Thread", "java/lang/Cloneable", "java/io/Serializable", "java/lang/NullPointerException", "java/lang/ArithmeticException", "java/lang/ArrayIndexOutOfBoundsException", "java/lang/StringIndexOutOfBoundsException", "java/lang/ClassCastException", "java/lang/NegativeArraySizeException", "java/lang/ArrayStoreException", "java/lang/OutOfMemoryError", "java/lang/StackOverflowError", "java/lang/NoClassDefFoundError", "java/lang/ClassNotFoundException", "java/lang/AbstractMethodError", "java/lang/UnsatisfiedLinkError", "java/lang/InstantiationException", "java/lang/CloneNotSupportedException", "java/lang/ExceptionInInitializerError", "java/lang/reflect/InvocationTargetException", "java/io/FileNotFoundException", "java/io/IOException", "java/lang/InterruptedException", "java/lang/StackTraceElement", "java/lang/reflect/Method", "java/lang/reflect/Constructor", "java/lang/reflect/Field", "[Ljava/lang/Class;", "[Ljava/lang/Object;", "[Ljava/lang/String;", "[Ljava/lang/StackTraceElement;", "[Ljava/lang/reflect/Method;", "[Ljava/lang/reflect/Constructor;", "[Ljava/lang/reflect/Field;", "[Z", "[B", "[C", "[S", "[I", "[J", "[F", "[D"}) if (get(f) == null) System.out.println("SNAP: missing " + f);
		for (String n : bytes.keySet()) for (String f : first) if (n.startsWith(f)) { get(n); break; }
		for (Object o : objs) { get(slash(o.getClass().getName())); if (o instanceof Class && !((Class<?>) o).isPrimitive()) get(slash(((Class<?>) o).getName())); }
		for (int i = 10; i < cs.size(); i++) { C c = cs.get(i); if (c.sup != null) c.parent = get(c.sup); if (c.sup != null && c.parent == null) System.out.println("SNAP: " + c.name + " needs " + c.sup); for (String s : c.ifs) get(s); if (c.b != null) { for (int k = 1; k < c.at.length; k++) if (c.at[k] != 0 && c.b.get(c.at[k]) == 7) get(c.cls(k)); for (F f : c.fs) if (isRef(f.desc)) get(f.desc.startsWith("[") ? f.desc : f.desc.substring(1, f.desc.length() - 1));
			for (M m : c.ms) if (m.code != null) for (int p = 0; p < m.code.length; p += len(m.code, p)) if ((m.code[p] & 0xff) == 189) { String e = c.cls(c.u2(0) * 0 + ((m.code[p + 1] & 0xff) << 8 | m.code[p + 2] & 0xff)); get(e.startsWith("[") ? "[" + e : "[L" + e + ";"); } } }
		int made = cs.size();
		for (C c : cs) { if (c.parent != null) c.parent.kids.add(c); c.allIfs = null; } for (C c : cs) ifsOf(c);
		int mid = 1, sref = 0, sall; for (C c : cs) { lay(c); c.m0 = mid; for (M m : c.ms) m.id = mid++; }
		for (int kind = 0; kind < 2; kind++) { if (kind == 1) { } for (C c : cs) for (F f : c.fs) if ((f.flags & 8) != 0 && isRef(f.desc) == (kind == 0)) { f.off = sref + STAT; STAT += fsize(f.desc) == 8 ? 2 : 1; } if (kind == 0) NREF = STAT; } sall = STAT;
		int ready = 0; for (C c : cs) { Class<?> k = loaded.get(c.name); c.real = k; if (c.b != null) c.ready = k != null && !U.shouldBeInitialized(k); if (c.ready) ready++; }
		for (C c : cs) if (!c.ready) trivial(c);

		// where each object goes
		int[] where = new int[objs.size()]; int at = 8; C[] oc = new C[objs.size()]; Map<Class<?>, C> byReal = new HashMap<>();
		for (int i = 0; i < where.length; i++) { Object o = objs.get(i); C c = byReal.computeIfAbsent(o.getClass(), k -> get(slash(k.getName()))); oc[i] = c; where[i] = at; if (c.elem != null) at += 8 + ((java.lang.reflect.Array.getLength(o) << c.esize)) + 7 & ~7; else at += c == all.get("java/lang/Class") ? c.size + 8 : c.size; }
		Out heap = new Out(); heap.need(at + 16); heap.u8(0); Out hs = new Out(), cobj = new Out(), litv = new Out(), jo = new Out(); int[] cob = new int[cs.size()]; int unseen = 0;
		C klass = all.get("java/lang/Class"); Map<C, List<Object[]>> plan = new HashMap<>(); Map<String, Object> interned = new HashMap<>();
		for (C c : cs) if (c.real != null && c.b != null && c.elem == null) { Map<String, F> by = new HashMap<>(); for (F f : c.fs) by.put(f.name + f.desc, f); try { for (Field f : c.real.getDeclaredFields()) if (!Modifier.isStatic(f.getModifiers())) { F g = by.get(f.getName() + desc(f.getType())); long off = U.objectFieldOffset(f); plan.computeIfAbsent(c, z -> new ArrayList<>()).add(new Object[]{g, off, CUT.contains(c.real.getName() + "." + f.getName())}); if (g != null) { jo.u4(c.id); jo.u4((int) off); jo.u4(g.off); } } } catch (LinkageError e) { System.out.println("SNAP: " + c.name + " " + e); } }
		for (int i = 0; i < where.length; i++) { Object o = objs.get(i); C c = oc[i]; int w = where[i]; if (heap.n != w) throw new Error("place"); int h = hashes.get(i);
			heap.u4(c.id | (h != 0 ? 1 << 29 : 0)); if (h != 0) { hs.u4(w); hs.u4(h); }
			if (c.elem != null) { int n = java.lang.reflect.Array.getLength(o); heap.u4(n);
				if (o instanceof Object[]) for (Object e : (Object[]) o) { Integer x = e == null ? Integer.valueOf(-1) : index.get(e); if (x == null) { unseen++; x = -1; } heap.u4(x < 0 ? 0 : where[x]); }
				else { long b = U.arrayBaseOffset(o.getClass()); for (int k = 0; k < n; k++) switch (c.esize) { case 0: heap.u1(U.getByte(o, b + k)); break; case 1: heap.u2(U.getShort(o, b + 2L * k)); break; case 2: heap.u4(U.getInt(o, b + 4L * k)); break; default: heap.u8(U.getLong(o, b + 8L * k)); } }
				heap.align(8);
			} else { int end = w + c.size + (c == klass ? 8 : 0); heap.need(end - heap.n); heap.n = end;
				for (C k = c; k != null; k = k.parent) { List<Object[]> l = plan.get(k); if (l != null) for (Object[] f : l) { F g = (F) f[0]; if (g == null) { if (odd.add(k.name)) System.out.println("SNAP: fields differ in " + k.name); continue; } long off = (Long) f[1]; int p = w + g.off; if ((Boolean) f[2]) continue;
					switch (g.desc.charAt(0)) { case 'Z': case 'B': heap.a[p] = U.getByte(o, off); break; case 'C': case 'S': { short v = U.getShort(o, off); heap.a[p] = (byte) v; heap.a[p + 1] = (byte) (v >> 8); break; } case 'I': case 'F': heap.put4(p, U.getInt(o, off)); break; case 'J': case 'D': { long v = U.getLong(o, off); heap.put4(p, (int) v); heap.put4(p + 4, (int) (v >> 32)); break; }
						default: { Object v = U.getObject(o, off); Integer x = v == null ? Integer.valueOf(-1) : index.get(v); if (x == null) { unseen++; x = -1; } heap.put4(p, x < 0 ? 0 : where[x]); } } } }
				if (c == klass) { Class<?> r = (Class<?>) o; if (!r.isPrimitive() && get(slash(r.getName())) == null) { System.out.println("SNAP: no class for " + r); continue; } int id = r.isPrimitive() ? 1 + Arrays.asList(PRIM).indexOf(r.getName()) : get(slash(r.getName())).id; heap.put4(w + c.size, id); cob[id] = w; }
				if (o instanceof String) { String s = (String) o; interned.putIfAbsent(s, i); } } }
		if (cs.size() != made) System.out.println("SNAP: classes added late: " + cs.subList(made, cs.size()).stream().map(c -> c.name).reduce("", (x, y) -> x + " " + y));

		System.out.println("SNAP: objects placed, " + at + " bytes, " + (System.nanoTime() - t0) / 1000000000 + " s");
		// code
		Out code = new Out(), refs = new Out(), meth = new Out(), exc = new Out(), klasses = new Out(), vt = new Out(), ifs = new Out(), maps = new Out(), fields = new Out(), init = new Out();
		for (int i = 0; i < 9; i++) meth.u4(0); int fid = 0, direct = 0;
		for (C c : cs) {
			// short references reach only 256 places, so they go first
			for (M m : c.ms) if (m.code != null) for (int p = 0; p < m.code.length; p += len(m.code, p)) if (m.code[p] == 18) { int x = m.code[p + 1] & 0xff, t = c.b.get(c.at[x]), q = c.at[x] + 1; if (t == 3 || t == 4) place(c, 1, c.b.getInt(q), null); else if (t == 8) place(c, 2, lit(c.utf(c.u2(q))), null); else if (t == 7) { C o = get(c.cls(x)); place(c, 3, o == null ? 0 : o.id, null); } }
			for (M m : c.ms) { int ca = 0, ea = exc.n / 16; if (m.code != null) { byte[] k = pack(m); turn(k, m.code); code.align(4); ca = code.n; code.bytes(k); for (int i = 0; i < m.exc.length; i += 4) { exc.u4(m.exc[i]); exc.u4(m.exc[i + 1]); exc.u4(m.exc[i + 2]); if (m.exc[i + 3] == 0) exc.u4(-1); else { C o = get(c.cls(m.exc[i + 3])); exc.u4(o == null ? 0 : o.id); } } }
				String r = m.desc.substring(m.desc.indexOf(')') + 1); int rt = r.equals("V") ? 0 : fsize(r) == 8 ? 2 : 1;
				meth.u4(ca); meth.u4(c.id); meth.u4(sel(m.key())); meth.u2(m.locals); meth.u2(m.stack); meth.u1(words(m.desc) + ((m.flags & 8) != 0 ? 0 : 1)); meth.u1(rt); meth.u2(m.exc == null ? 0 : m.exc.length / 4); meth.u4(ea); meth.u4(m.flags); meth.u4(m.code == null ? 0 : m.code.length); meth.u4(0); }
			c.refs = refs.n / 4; for (int v : c.table) refs.u4(v);
			for (M m : c.ms) if ((m.flags & 8) == 0 && !m.name.equals("<init>")) c.vt.add(new int[]{sel(m.key()), m.id}); c.vt.sort((x, y) -> Integer.compare(x[0], y[0]));
			c.f0 = fid; for (F f : c.fs) { fid++; fields.u4(text(f.name)); fields.u4(text(f.desc)); fields.u4(f.flags); fields.u4(f.off); int con = 0; if (f.con != 0 && f.desc.equals("Ljava/lang/String;")) con = 1 + lit(c.utf(c.u2(c.at[f.con] + 1))); fields.u4(con); }
		}
		for (C c : cs) { klasses.u4(text(c.name)); klasses.u4(c.parent == null ? 0 : c.parent.id); klasses.u4(c.flags); klasses.u4(c == klass ? c.size + 8 : c.size);
			if (c.size > 128) { klasses.u4(0x80000000 | maps.n / 4); int[] w = new int[c.size / 128 + 1]; for (int r : c.map) w[r >> 5] |= 1 << (r & 31); for (int v : w) maps.u4(v); } else { int w = 0; for (int r : c.map) w |= 1 << r; if (c.id > 9 && w < 0) throw new Error("map"); klasses.u4(w); }
			klasses.u4(c.elem == null ? 0 : c.elem.id); int dir = 0; for (String z : c.ifs) if (get(z) != null) dir++; klasses.u4(c.elem == null ? dir : c.esize); klasses.u4(c.refs); klasses.u4(c.m0); klasses.u4(c.ms.size()); klasses.u4(vt.n / 8); klasses.u4(c.vt.size()); for (int[] v : c.vt) { vt.u4(v[0]); vt.u4(v[1]); }
			klasses.u4(ifs.n / 4); klasses.u4(c.allIfs.size()); for (C i : c.allIfs) ifs.u4(i.id); M ci = c.own.get("<clinit>()V"); klasses.u4(ci == null ? 0 : ci.id); C ar = all.get(c.name.startsWith("[") ? "[" + c.name : c.id > 0 && c.id < 10 ? "[" + PC.charAt(c.id - 1) : "[L" + c.name + ";"); klasses.u4(ar == null ? 0 : ar.id); klasses.u4(c.f0); klasses.u4(c.fs.size()); init.u1(c.ready ? 2 : 0); cobj.u4(cob[c.id]); }

		// static fields
		Out stat = new Out(); stat.need(sall * 4 + 4); stat.n = sall * 4;
		for (C c : cs) for (F f : c.fs) if ((f.flags & 8) != 0 && f.con != 0 && !f.desc.equals("Ljava/lang/String;")) { int q = c.at[f.con] + 1; stat.put4(f.off * 4, c.b.getInt(fsize(f.desc) == 8 ? q + 4 : q)); if (fsize(f.desc) == 8) stat.put4(f.off * 4 + 4, c.b.getInt(q)); }
		for (Field f : sf) { C c = all.get(slash(f.getDeclaringClass().getName())); if (c == null) continue; F g = null; String d = desc(f.getType()); for (F x : c.fs) if (x.name.equals(f.getName()) && x.desc.equals(d)) g = x; Object b = U.staticFieldBase(f); long o = U.staticFieldOffset(f); if (g == null) { System.out.println("SNAP: odd static " + f); continue; } int p = g.off * 4;
			switch (d.charAt(0)) { case 'Z': case 'B': stat.put4(p, U.getByte(b, o)); break; case 'C': stat.put4(p, U.getChar(b, o)); break; case 'S': stat.put4(p, U.getShort(b, o)); break; case 'I': case 'F': stat.put4(p, U.getInt(b, o)); break; case 'J': case 'D': { long v = U.getLong(b, o); stat.put4(p, (int) v); stat.put4(p + 4, (int) (v >> 32)); break; }
				default: { Object v = U.getObject(b, o); Integer x = v == null ? Integer.valueOf(-1) : index.get(v); if (x == null) { unseen++; x = -1; } stat.put4(p, x < 0 ? 0 : where[x]); } } }
		int litHave = 0; for (String s : lits.keySet()) { Object i = interned.get(s); int v = 0; if (i != null) { String c = s.intern(); Integer x = index.get(c); if (x != null && x >= 0) { v = where[x]; litHave++; } } litv.u4(v); litv.u4(text(s)); }
		Out sl = new Out(); for (String s : sels.keySet()) { int p = s.indexOf('('); sl.u4(text(s.substring(0, p))); sl.u4(text(s.substring(p))); }
		String[] go = a[3].split("\\."); M start = all.get(go[0]).own.get(go[1]); int me = where[index.get(Thread.currentThread())];

		Out[] parts = {klasses, meth, code, refs, exc, vt, ifs, maps, fields, texts, sl, litv, stat, init, cobj, heap, hs, jo, vh}; String[] pn = "classes methods code references exceptions virtuals interfaces maps fields texts selectors literals statics ready classobjects objects hashes offsets handles".split(" ");
		Out head = new Out(); head.u4(0x31505353); head.u4(cs.size()); head.u4(mid); head.u4(start.id); head.u4(me); head.u4(NREF); head.u4(klass.size); head.u4(parts.length); int pos = 32 + parts.length * 8;
		for (Out p : parts) { p.align(16); while (pos % 16 != 0) pos++; head.u4(pos); head.u4(p.n); pos += p.n; }
		try (OutputStream o = new BufferedOutputStream(new FileOutputStream(a[2]), 1 << 20)) { o.write(head.a, 0, head.n); int n = head.n; for (Out p : parts) { while (n % 16 != 0) { o.write(0); n++; } o.write(p.a, 0, p.n); n += p.n; } }
		System.out.printf("SNAP: %d classes (%d started), %d methods, %d selectors, %d texts in code of which %d already made, %d found too late, %.1f s%n", cs.size(), ready, mid - 1, sels.size(), lits.size(), litHave, unseen, (System.nanoTime() - t0) / 1e9);
		missing.forEach((k, v) -> System.out.println("SNAP: MISSING " + k + " in " + v));
		for (int i = 0; i < parts.length; i++) System.out.printf("SNAP:   %-14s %8.2f MB%n", pn[i], parts[i].n / 1048576.0);
	}
	static final TreeMap<String, Set<String>> missing = new TreeMap<>(); static final Set<String> odd = new HashSet<>(); static int STAT = 0, NREF;
	static void trivial(C c) { if (c.ready) return; if (c.parent != null) trivial(c.parent); if ((c.parent == null || c.parent.ready) && c.own.get("<clinit>()V") == null) { for (F f : c.fs) if ((f.flags & 8) != 0 && f.con != 0 && f.desc.equals("Ljava/lang/String;")) return; c.ready = true; } }
	static String desc(Class<?> k) { return k.isPrimitive() ? "" + PC.charAt(Arrays.asList(PRIM).indexOf(k.getName())) : k.isArray() ? slash(k.getName()) : "L" + slash(k.getName()) + ";"; }
}
