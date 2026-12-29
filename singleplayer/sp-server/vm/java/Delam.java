import java.io.*; import java.net.URI; import java.nio.file.*; import java.util.*; import java.util.zip.*;
import org.objectweb.asm.*;

/** Turns lambdas and joined strings (invokedynamic) into plain classes and methods, in the server, its libraries and java.base.
 *  usage: Delam <app.jar out> <base.jar out> <class folder or jar>...   (earlier ones win) */
public class Delam implements Opcodes {
    static ZipOutputStream out; static int lams, cats;
    static final Set<String> seen = new HashSet<>();

    static void put(String name, byte[] b) throws IOException {
        if (!seen.add(name)) return;
        ZipEntry e = new ZipEntry(name + ".class"); e.setMethod(ZipEntry.STORED); e.setSize(b.length); CRC32 c = new CRC32(); c.update(b); e.setCrc(c.getValue());
        out.putNextEntry(e); out.write(b); out.closeEntry();
    }

    static void one(byte[] b, boolean base) throws IOException {
        ClassReader r = new ClassReader(b); String n = r.getClassName();
        if (n.equals("module-info") || seen.contains(n)) return;
        if (base && n.startsWith("java/lang/invoke/")) return;
        Host h = new Host(r); r.accept(h, 0);
        if (h.used == 0) { if (!base) put(n, b); return; }
        h.finish(); put(n, h.w.toByteArray());
        for (Map.Entry<String, byte[]> e : h.made.entrySet()) put(e.getKey(), e.getValue());
    }

    static class Host extends ClassVisitor {
        final ClassWriter w = new ClassWriter(ClassWriter.COMPUTE_MAXS); String name; boolean itf, server; int used, ver;
        final Map<String, byte[]> made = new LinkedHashMap<>(); final Map<String, Integer> access = new HashMap<>(); final Map<String, String> concat = new LinkedHashMap<>();
        final List<Runnable> later = new ArrayList<>(); final Set<String> open = new HashSet<>();
        Host(ClassReader r) {
            super(ASM9);
            r.accept(new ClassVisitor(ASM9) {
                public MethodVisitor visitMethod(int a, String n, String d, String s, String[] e) {
                    access.put(n + d, a);
                    return new MethodVisitor(ASM9) { public void visitInvokeDynamicInsn(String in, String id, Handle bsm, Object... x) {
                        for (Object o : x) if (o instanceof Handle) { Handle h = (Handle) o; if (h.getOwner().equals(r.getClassName())) open.add(h.getName() + h.getDesc()); } } };
                }
            }, ClassReader.SKIP_DEBUG | ClassReader.SKIP_FRAMES);
            cv = w;
        }
        public void visit(int v, int a, String n, String s, String sup, String[] i) { ver = v; name = n; server = n.startsWith("core/") && !n.startsWith("core/sp/") || n.startsWith("content/"); itf = (a & ACC_INTERFACE) != 0; super.visit(v, a, n, s, sup, i); }
        public MethodVisitor visitMethod(int a, String n, String d, String s, String[] e) {
            // private static bodies are called straight from the new class, so they may not stay private
            if (open.contains(n + d) && (a & ACC_STATIC) != 0 && (a & ACC_PRIVATE) != 0) a = a & ~ACC_PRIVATE | (itf ? ACC_PUBLIC : 0);
            return new MethodVisitor(ASM9, super.visitMethod(a, n, d, s, e)) {
                // singleplayer runs the server's coroutines on its one thread
                public void visitMethodInsn(int op, String o, String mn, String md, boolean i) {
                    if (server && op == INVOKESTATIC && (o.equals("kotlinx/coroutines/BuildersKt") || o.equals("kotlinx/coroutines/DelayKt")) && !mn.equals("CoroutineScope")) { used++; o = "core/sp/Sp"; }
                    super.visitMethodInsn(op, o, mn, md, i);
                }
                public void visitInvokeDynamicInsn(String in, String id, Handle bsm, Object... x) {
                    used++;
                    if (bsm.getOwner().equals("java/lang/invoke/StringConcatFactory")) { cats++; visitMethodInsn(INVOKESTATIC, name, cat(id, x), id, itf); return; }
                    if (!bsm.getOwner().equals("java/lang/invoke/LambdaMetafactory")) throw new IllegalStateException(name + " " + bsm);
                    lams++; String c = lambda(in, id, x, bsm.getName().startsWith("alt"));
                    if (Type.getArgumentTypes(id).length == 0) visitFieldInsn(GETSTATIC, c, "I", "L" + c + ";"); else visitMethodInsn(INVOKESTATIC, c, "of", Type.getMethodDescriptor(Type.getObjectType(c), Type.getArgumentTypes(id)), false);
                }
            };
        }
        void finish() { for (Runnable r : later) r.run(); w.visitEnd(); }
        public void visitEnd() { }

        String cat(String d, Object[] x) {
            StringBuilder key = new StringBuilder(d); for (Object o : x) key.append('|').append(o);
            String have = concat.get(key.toString()); if (have != null) return have;
            String m = "cat$" + concat.size(); concat.put(key.toString(), m);
            later.add(() -> {
                MethodVisitor v = w.visitMethod((itf ? ACC_PUBLIC : 0) | ACC_STATIC | ACC_SYNTHETIC, m, d, null, null); v.visitCode();
                String sb = "java/lang/StringBuilder"; v.visitTypeInsn(NEW, sb); v.visitInsn(DUP); v.visitMethodInsn(INVOKESPECIAL, sb, "<init>", "()V", false);
                Type[] at = Type.getArgumentTypes(d); int slot = 0, ai = 0, ci = 1; String rec = (String) x[0]; StringBuilder lit = new StringBuilder();
                for (int i = 0; i <= rec.length(); i++) {
                    char c = i < rec.length() ? rec.charAt(i) : 1;
                    if (c == 2) { lit.append(x[ci++]); continue; }
                    if (c != 1) { lit.append(c); continue; }
                    if (lit.length() > 0) { v.visitLdcInsn(lit.toString()); v.visitMethodInsn(INVOKEVIRTUAL, sb, "append", "(Ljava/lang/String;)L" + sb + ";", false); lit.setLength(0); }
                    if (i == rec.length()) break;
                    Type t = at[ai++]; v.visitVarInsn(t.getOpcode(ILOAD), slot); slot += t.getSize();
                    String td = t.getSort() == Type.BYTE || t.getSort() == Type.SHORT ? "I" : t.getSort() < Type.ARRAY ? t.getDescriptor() : t.getDescriptor().equals("Ljava/lang/String;") ? "Ljava/lang/String;" : "Ljava/lang/Object;";
                    v.visitMethodInsn(INVOKEVIRTUAL, sb, "append", "(" + td + ")L" + sb + ";", false);
                }
                v.visitMethodInsn(INVOKEVIRTUAL, sb, "toString", "()Ljava/lang/String;", false); v.visitInsn(ARETURN); v.visitMaxs(0, 0); v.visitEnd();
            });
            return m;
        }

        String lambda(String sam, String id, Object[] x, boolean alt) {
            String cn = name + "$$L" + made.size(); made.put(cn, null);
            Type iface = Type.getReturnType(id); Type[] caps = Type.getArgumentTypes(id);
            Type samT = (Type) x[0], inst = (Type) x[2]; Handle impl = (Handle) x[1];
            List<String> ifs = new ArrayList<>(List.of(iface.getInternalName())); List<Type> sams = new ArrayList<>(List.of(samT));
            if (alt) { int f = (Integer) x[3], p = 4; if ((f & 2) != 0) { int k = (Integer) x[p++]; while (k-- > 0) ifs.add(((Type) x[p++]).getInternalName()); }
                if ((f & 4) != 0) { int k = (Integer) x[p++]; while (k-- > 0) sams.add((Type) x[p++]); } if ((f & 1) != 0 && !ifs.contains("java/io/Serializable")) ifs.add("java/io/Serializable"); }
            ClassWriter c = new ClassWriter(ClassWriter.COMPUTE_MAXS);
            c.visit(ver < V1_8 ? V1_8 : ver, ACC_FINAL | ACC_SUPER | ACC_SYNTHETIC, cn, null, "java/lang/Object", new LinkedHashSet<>(ifs).toArray(new String[0]));
            String cd = Type.getMethodDescriptor(Type.VOID_TYPE, caps), self = "L" + cn + ";";
            for (int i = 0; i < caps.length; i++) c.visitField(ACC_PRIVATE | ACC_FINAL, "c" + i, caps[i].getDescriptor(), null, null);
            MethodVisitor v = c.visitMethod(0, "<init>", cd, null, null); v.visitCode(); v.visitVarInsn(ALOAD, 0); v.visitMethodInsn(INVOKESPECIAL, "java/lang/Object", "<init>", "()V", false); int s = 1;
            for (int i = 0; i < caps.length; i++) { v.visitVarInsn(ALOAD, 0); v.visitVarInsn(caps[i].getOpcode(ILOAD), s); s += caps[i].getSize(); v.visitFieldInsn(PUTFIELD, cn, "c" + i, caps[i].getDescriptor()); }
            v.visitInsn(RETURN); v.visitMaxs(0, 0); v.visitEnd();
            if (caps.length == 0) {
                c.visitField(ACC_STATIC | ACC_FINAL, "I", self, null, null);
                v = c.visitMethod(ACC_STATIC, "<clinit>", "()V", null, null); v.visitCode(); v.visitTypeInsn(NEW, cn); v.visitInsn(DUP); v.visitMethodInsn(INVOKESPECIAL, cn, "<init>", "()V", false); v.visitFieldInsn(PUTSTATIC, cn, "I", self); v.visitInsn(RETURN); v.visitMaxs(0, 0); v.visitEnd();
            } else {
                v = c.visitMethod(ACC_STATIC, "of", Type.getMethodDescriptor(Type.getObjectType(cn), caps), null, null); v.visitCode(); v.visitTypeInsn(NEW, cn); v.visitInsn(DUP); s = 0;
                for (Type t : caps) { v.visitVarInsn(t.getOpcode(ILOAD), s); s += t.getSize(); } v.visitMethodInsn(INVOKESPECIAL, cn, "<init>", cd, false); v.visitInsn(ARETURN); v.visitMaxs(0, 0); v.visitEnd();
            }
            // what the body takes, with the object it is called on in front
            int tag = impl.getTag(); List<Type> want = new ArrayList<>(); Type ret = Type.getReturnType(impl.getDesc());
            if (tag == H_NEWINVOKESPECIAL) ret = Type.getObjectType(impl.getOwner()); else if (tag != H_INVOKESTATIC) want.add(Type.getObjectType(impl.getOwner()));
            want.addAll(List.of(Type.getArgumentTypes(impl.getDesc())));
            if (tag != H_INVOKESTATIC && tag != H_NEWINVOKESPECIAL && caps.length > 0) want.set(0, caps[0]);
            String owner = impl.getOwner(), mn = impl.getName(), md = impl.getDesc(); boolean oi = impl.isInterface();
            if (!(tag == H_INVOKESTATIC && owner.equals(name))) {
                String acc = "lam$" + (made.size() - 1), ad = Type.getMethodDescriptor(ret, want.toArray(new Type[0]));
                later.add(() -> {
                    MethodVisitor q = w.visitMethod((itf ? ACC_PUBLIC : 0) | ACC_STATIC | ACC_SYNTHETIC, acc, ad, null, null); q.visitCode(); int k = 0;
                    if (tag == H_NEWINVOKESPECIAL) { q.visitTypeInsn(NEW, impl.getOwner()); q.visitInsn(DUP); }
                    for (Type t : Type.getArgumentTypes(ad)) { q.visitVarInsn(t.getOpcode(ILOAD), k); k += t.getSize(); }
                    q.visitMethodInsn(tag == H_INVOKESTATIC ? INVOKESTATIC : tag == H_INVOKEINTERFACE ? INVOKEINTERFACE : tag == H_INVOKEVIRTUAL ? INVOKEVIRTUAL : INVOKESPECIAL, impl.getOwner(), impl.getName(), impl.getDesc(), impl.isInterface());
                    q.visitInsn(Type.getReturnType(ad).getOpcode(IRETURN)); q.visitMaxs(0, 0); q.visitEnd();
                });
                owner = name; mn = acc; md = ad; oi = itf;
            }
            Set<String> did = new HashSet<>();
            for (Type st : sams) {
                if (!did.add(st.getDescriptor())) continue;
                v = c.visitMethod(ACC_PUBLIC, sam, st.getDescriptor(), null, null); v.visitCode(); int k = 0;
                for (int i = 0; i < caps.length; i++) { v.visitVarInsn(ALOAD, 0); v.visitFieldInsn(GETFIELD, cn, "c" + i, caps[i].getDescriptor()); conv(v, caps[i], want.get(k++)); }
                Type[] sa = st.getArgumentTypes(), ia = inst.getArgumentTypes(); s = 1;
                for (int i = 0; i < sa.length; i++) { v.visitVarInsn(sa[i].getOpcode(ILOAD), s); s += sa[i].getSize(); conv(v, sa[i], ia[i]); conv(v, ia[i], want.get(k++)); }
                v.visitMethodInsn(INVOKESTATIC, owner, mn, md, oi);
                Type sr = st.getReturnType(), got = Type.getReturnType(md);
                if (sr.getSort() == Type.VOID) { if (got.getSize() == 1) v.visitInsn(POP); else if (got.getSize() == 2) v.visitInsn(POP2); v.visitInsn(RETURN); }
                else { conv(v, got, inst.getReturnType()); conv(v, inst.getReturnType(), sr); v.visitInsn(sr.getOpcode(IRETURN)); }
                v.visitMaxs(0, 0); v.visitEnd();
            }
            c.visitEnd(); made.put(cn, c.toByteArray()); return cn;
        }
    }
    static boolean prim(Type t) { return t.getSort() < Type.ARRAY; }
    static final String[] BOX = {null, "Boolean", "Character", "Byte", "Short", "Integer", "Float", "Long", "Double"}, UN = {null, "boolean", "char", "byte", "short", "int", "float", "long", "double"};
    static void conv(MethodVisitor v, Type f, Type t) {
        if (f.equals(t)) return;
        if (prim(f) && prim(t)) { widen(v, f, t); return; }
        if (prim(f)) { String b = "java/lang/" + BOX[f.getSort()]; v.visitMethodInsn(INVOKESTATIC, b, "valueOf", "(" + f.getDescriptor() + ")L" + b + ";", false); return; }
        if (prim(t)) {
            Type p = t; for (int i = 1; i < 9; i++) if (f.getInternalName().equals("java/lang/" + BOX[i])) p = Type.getType(new String[]{null, "Z", "C", "B", "S", "I", "F", "J", "D"}[i]);
            String b = "java/lang/" + BOX[p.getSort()]; if (!f.getInternalName().equals(b)) v.visitTypeInsn(CHECKCAST, b); v.visitMethodInsn(INVOKEVIRTUAL, b, UN[p.getSort()] + "Value", "()" + p.getDescriptor(), false); widen(v, p, t); return;
        }
        if (!t.getInternalName().equals("java/lang/Object")) v.visitTypeInsn(CHECKCAST, t.getInternalName());
    }
    static void widen(MethodVisitor v, Type f, Type t) {
        int a = f.getSort(), b = t.getSort(); if (a == b || a < Type.INT && b <= Type.INT) return; if (a < Type.INT) a = Type.INT;
        if (a == Type.INT) { if (b == Type.LONG) v.visitInsn(I2L); else if (b == Type.FLOAT) v.visitInsn(I2F); else if (b == Type.DOUBLE) v.visitInsn(I2D); }
        else if (a == Type.LONG) v.visitInsn(b == Type.FLOAT ? L2F : L2D); else if (a == Type.FLOAT) v.visitInsn(F2D);
    }

    public static void main(String[] a) throws Exception {
        out = new ZipOutputStream(new BufferedOutputStream(new FileOutputStream(a[0]), 1 << 20));
        for (int i = 2; i < a.length; i++) {
            Path p = Paths.get(a[i]);
            if (Files.isDirectory(p)) { try (var s = Files.walk(p)) { for (Path f : (Iterable<Path>) s::iterator) if (f.toString().endsWith(".class")) one(Files.readAllBytes(f), false); } }
            else try (ZipFile z = new ZipFile(a[i])) { for (var en = z.entries(); en.hasMoreElements(); ) { ZipEntry e = en.nextElement(); if (e.getName().endsWith(".class") && !e.getName().startsWith("META-INF")) one(z.getInputStream(e).readAllBytes(), false); } }
        }
        out.close(); System.out.println("app: " + seen.size() + " classes, " + lams + " lambdas, " + cats + " joined strings");
        seen.clear(); lams = cats = 0; out = new ZipOutputStream(new BufferedOutputStream(new FileOutputStream(a[1]), 1 << 20));
        try (var s = Files.walk(FileSystems.getFileSystem(URI.create("jrt:/")).getPath("/modules/java.base"))) { for (Path f : (Iterable<Path>) s::iterator) if (f.toString().endsWith(".class")) one(Files.readAllBytes(f), true); }
        out.close(); System.out.println("java.base: " + seen.size() + " classes changed or added, " + lams + " lambdas");
    }
}
