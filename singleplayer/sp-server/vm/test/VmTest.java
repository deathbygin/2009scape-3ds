package vmtest;
import java.io.*; import java.math.*; import java.nio.*; import java.text.*; import java.util.*; import java.util.concurrent.*; import java.util.concurrent.atomic.*; import java.util.function.*; import java.util.regex.*; import java.util.stream.*;

/** The same work in ordinary Java and in the interpreter; what they print has to be equal. */
public class VmTest {
	static int[] INTS = {0, 1, -1, 2, 7, -7, 31, 32, 33, 255, 256, 65535, 65536, 0x7fffffff, 0x80000000, 123456789, -987654321};
	static long[] LONGS = {0, 1, -1, 7, -7, 63, 64, 1L << 31, 1L << 32, Long.MAX_VALUE, Long.MIN_VALUE, 1234567890123L, -998877665544332211L};
	static double[] DBL = {0.0, -0.0, 1, -1, 0.1, 1.5, -2.5, 1e10, -1e10, 1e19, -1e19, 1e300, 1e-300, Double.NaN, Double.POSITIVE_INFINITY, Double.NEGATIVE_INFINITY, 3.999999};
	static float[] FLT = {0f, -0f, 1, -1, 0.1f, 1.5f, 1e10f, -1e20f, Float.NaN, Float.POSITIVE_INFINITY, Float.NEGATIVE_INFINITY, 16777217f};
	static Map<String, Integer> kept = new HashMap<>(); static Set<Object> byIdentity = new HashSet<>(); static List<Object> objects = new ArrayList<>(); static Object lock = new Object(); static VmTest me = new VmTest(); static AtomicInteger atom = new AtomicInteger(5); static ConcurrentHashMap<String, List<Integer>> conc = new ConcurrentHashMap<>();
	enum Colour { RED, GREEN { @Override String say() { return "g!"; } }, BLUE; String say() { return name().toLowerCase(); } }
	interface Shape { double area(); default String describe() { return getClass().getSimpleName() + " " + String.format("%.3f", area()); } }
	static class Square implements Shape { double s; Square(double s) { this.s = s; } public double area() { return s * s; } }
	static class Circle implements Shape { double r; Circle(double r) { this.r = r; } public double area() { return Math.PI * r * r; } public String describe() { return "round " + Shape.super.describe(); } }
	static class Fields { boolean z = true; byte b = -3; char c = 'x'; short s = -300; int i = 70000; long l = 1L << 40; float f = 1.25f; double d = -9.5; Object o = "o"; byte b2 = 9; static long sl = 77; static byte sb = -8; }
	static class Late { static final String NAME = "late" + System.nanoTime() % 1; static int n = 3; static { n *= 14; } static final String CONST = "constant"; static final long BIG = 123456789012L; }
	static class Bad { static int x = Integer.parseInt("nope"); }
	static class MyEx extends RuntimeException { MyEx(String m, Throwable c) { super(m, c); } }
	private static <T> void p(String what, T v) { System.out.println(what + ": " + v); }

	static void numbers() {
		int h = 0; long lh = 0; double dh = 0; StringBuilder b = new StringBuilder();
		for (int x : INTS) for (int y : INTS) { h = h * 31 + (x + y) ^ (x - y) ^ (x * y) ^ (x << y) ^ (x >> y) ^ (x >>> y) ^ (x & y) ^ (x | ~y); if (y != 0) h = h * 31 + x / y + x % y; h += x < y ? 1 : x == y ? 2 : 3; h ^= (byte) x + (short) y + (char) x; }
		p("ints", h);
		for (long x : LONGS) for (long y : LONGS) { lh = lh * 31 + (x + y) ^ (x - y) ^ (x * y) ^ (x << y) ^ (x >> y) ^ (x >>> y) ^ (x & y) ^ (x | ~y); if (y != 0) lh = lh * 31 + x / y + x % y; lh += Long.compare(x, y) + (x < y ? 5 : 9) + (int) x; }
		p("longs", lh);
		for (double x : DBL) { b.append((int) x).append(' ').append((long) x).append(' ').append((float) x).append(' ').append(x).append('|'); for (double y : DBL) { double z = x * y + x / y - y % 3 + (x < y ? 1 : 0) + (x >= y ? 2 : 0) + (x != y ? 4 : 0); lh = lh * 31 + Double.doubleToLongBits(z); } }
		for (float x : FLT) { b.append((int) x).append(' ').append((long) x).append(' ').append((double) x).append(' ').append(x).append('|'); for (float y : FLT) { float z = x * y + x / y - y % 3 + (x < y ? 1 : 0) + (x >= y ? 2 : 0); lh = lh * 31 + Float.floatToIntBits(z); } }
		p("reals", b); p("real hash", lh); p("maths", Math.sin(1) + " " + Math.pow(2.5, 3.5) + " " + Math.sqrt(2) + " " + Math.floor(-1.5) + " " + Math.round(2.5) + " " + Math.round(-2.5f) + " " + Math.ceil(1.2) + " " + Math.atan2(1, 2) + " " + Math.floorMod(-7, 3) + " " + Math.abs(-3) + " " + Math.log(10) + " " + Math.exp(1.5));
		p("big", new BigInteger("123456789012345678901234567890").pow(5).mod(new BigInteger("9876543210987654321")) + " " + new BigDecimal("1.10").multiply(new BigDecimal("3.333")).setScale(2, RoundingMode.HALF_UP));
		p("texts of numbers", Integer.toHexString(-5) + Long.toString(1L << 50, 36) + Integer.parseInt("-123") + Double.parseDouble("1e-3") + Integer.toBinaryString(10) + Integer.bitCount(12345) + Long.numberOfTrailingZeros(4096) + Integer.reverse(77));
	}
	static void exceptions() {
		String[] what = new String[12];
		try { int[] a = new int[2]; a[2] = 1; } catch (ArrayIndexOutOfBoundsException e) { what[0] = "range"; }
		try { Object o = "x"; Integer i = (Integer) o; } catch (ClassCastException e) { what[1] = "cast"; }
		try { String s = null; s.length(); } catch (NullPointerException e) { what[2] = "null"; }
		try { int z = 0; z = 1 / z; } catch (ArithmeticException e) { what[3] = e.getMessage(); }
		try { Object[] o = new String[1]; o[0] = 1; } catch (ArrayStoreException e) { what[4] = e.getMessage(); }
		try { int[] a = new int[-1]; } catch (NegativeArraySizeException e) { what[5] = e.getMessage(); }
		try { deep(0); } catch (StackOverflowError e) { what[6] = "deep"; }
		try { try { throw new IOException("in"); } finally { what[7] = "finally"; } } catch (IOException e) { what[8] = e.getMessage(); }
		try { try { Integer.parseInt("q"); } catch (NumberFormatException e) { throw new MyEx("outer", e); } } catch (MyEx e) { what[9] = e.getMessage() + "<" + e.getCause().getMessage(); }
		try { p("bad", Bad.x); } catch (Throwable e) { what[10] = e.getClass().getName(); }
		StackTraceElement[] t = new Exception().getStackTrace(); what[11] = t[0].getMethodName() + " " + t[0].getClassName();
		p("exceptions", Arrays.toString(what));
	}
	static int deep(int n) { return deep(n + 1) + 1; }
	static int sw(int x) { switch (x) { case 1: return 10; case 2: return 20; case 3: return 30; case 1000: return 5; case -7: return 6; default: return -1; } }
	static String sw(String s) { switch (s) { case "Aa": return "1"; case "BB": return "2"; case "c": return "3"; } return "-"; }
	static void language() throws Exception {
		int k = 0; for (int i = -10; i < 1010; i++) k = k * 3 + sw(i); p("switch", k + sw("Aa") + sw("BB") + sw("c") + sw("d"));
		for (Shape s : new Shape[]{new Square(2), new Circle(1.5)}) p("shape", s.describe());
		for (Colour c : Colour.values()) p("colour", c + c.say() + c.ordinal() + Colour.valueOf("RED").compareTo(c) + " " + c.getDeclaringClass().getSimpleName());
		EnumMap<Colour, Integer> em = new EnumMap<>(Colour.class); em.put(Colour.BLUE, 1); em.put(Colour.RED, 2); p("enum map", em + " " + EnumSet.complementOf(EnumSet.of(Colour.RED)));
		Fields f = new Fields(); f.b += 5; f.s *= 3; f.c++; f.i <<= 3; f.l ^= 5; f.f /= 3; f.d *= f.f; Fields.sl += f.b; Fields.sb -= 100; p("fields", f.z + " " + f.b + " " + f.c + " " + f.s + " " + f.i + " " + f.l + " " + f.f + " " + f.d + " " + f.o + f.b2 + Fields.sl + Fields.sb);
		p("late", Late.n + Late.NAME + Late.CONST + Late.BIG); int[][][] m = new int[3][4][]; m[1][2] = new int[]{1, 2}; p("arrays", Arrays.deepToString(m) + m.getClass().getName() + new String[0][0].getClass() + (m instanceof Object[]) + ((Object) m[0] instanceof int[][]));
		long[] la = {5, 6}; la[1] += la[0]++; double[] da = {1.5}; da[0]--; short[] sa = {-1}; sa[0] >>>= 1; char[] ca = {'a'}; ca[0] += 2; boolean[] za = {true, false}; za[1] |= za[0]; byte[] ba = {127}; ba[0]++; p("elements", Arrays.toString(la) + da[0] + sa[0] + ca[0] + za[1] + ba[0] + Arrays.toString(la.clone()));
		Object c = Class.forName("vmtest.VmTest$Square").getDeclaredConstructor(double.class).newInstance(3.0); p("made", ((Shape) c).area() + " " + Shape.class.getMethod("area").invoke(c) + " " + Modifier(ArrayList.class));
		Runnable r = () -> kept.merge("ran", 1, Integer::sum); r.run(); r.run(); Supplier<List<String>> s = ArrayList::new; List<String> l = s.get(); l.add("z"); BiFunction<Integer, Integer, Integer> add = Integer::sum; Function<Integer, Integer> twice = add.andThen(x -> x * 2).apply(1, 2)::compareTo; p("lambdas", kept.get("ran") + l.toString() + add.apply(3, 4) + twice.apply(6));
		synchronized (lock) { synchronized (lock) { p("locked", true); } }
	}
	static String Modifier(Class<?> k) { return java.lang.reflect.Modifier.toString(k.getModifiers()) + k.isInterface() + k.getSuperclass() + Arrays.toString(k.getInterfaces()); }
	static void library() throws Exception {
		Random r = new Random(42); List<Integer> l = new ArrayList<>(); for (int i = 0; i < 2000; i++) l.add(r.nextInt(500)); p("random", r.nextDouble() + " " + r.nextLong() + " " + r.nextGaussian());
		TreeMap<Integer, Long> t = l.stream().collect(Collectors.groupingBy(x -> x % 17, TreeMap::new, Collectors.counting())); p("streams", t + " " + l.stream().mapToInt(x -> x).filter(x -> x > 250).sum() + " " + l.stream().sorted(Comparator.reverseOrder()).distinct().limit(9).map(String::valueOf).collect(Collectors.joining("/")));
		Collections.sort(l); Collections.shuffle(l, new Random(3)); p("shuffled", l.hashCode()); Map<Object, Object> hm = new HashMap<>(); for (int i = 0; i < 3000; i++) hm.put("k" + i % 700, i); hm.keySet().removeIf(k -> k.hashCode() % 3 == 0); p("map", hm.size() + " " + hm.get("k5") + " " + hm.hashCode() + " " + hm.toString().hashCode());
		LinkedHashMap<String, Integer> lh = new LinkedHashMap<>(16, .75f, true); lh.put("a", 1); lh.put("b", 2); lh.get("a"); p("linked", lh); PriorityQueue<Integer> pq = new PriorityQueue<>(l); StringBuilder b = new StringBuilder(); for (int i = 0; i < 20; i++) b.append(pq.poll()).append(','); p("queue", b); ArrayDeque<Integer> dq = new ArrayDeque<>(l); dq.addFirst(-1); p("deque", dq.pollLast() + dq.pollFirst()); BitSet bs = new BitSet(); bs.set(3, 90); bs.clear(50); p("bits", bs.cardinality() + " " + bs);
		p("text", "Hello, World".replace("l", "L").toUpperCase().substring(3).indexOf("W") + " a,b,,c ".trim().split(",").length + "x".repeat(5) + String.join("-", "a", "b") + "ünïcode €".length() + "€".getBytes("UTF-8").length + "abc".contains("bc") + "abc".compareTo("abd") + new StringBuilder("abc").reverse().insert(1, 2.5f) + " tEst".strip().equalsIgnoreCase("TEST") + "a\tb".chars().sum() + "Straße".toUpperCase());
		p("format", String.format("%5d|%-6s|%08.3f|%x|%,d|%s|%c|%b|%e", 42, "ab", 3.14159, 255, 1234567, null, 'q', true, 12345.678)); p("regex", "The 12 quick 345 foxes".replaceAll("([0-9]+)", "<$1>") + Pattern.compile("(\\w+)@(\\w+)\\.com").matcher("me@home.com").replaceFirst("$2 $1") + "a1b22c".split("\\d+").length);
		SimpleDateFormat f = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss EEE", Locale.ENGLISH); f.setTimeZone(TimeZone.getTimeZone("UTC")); p("date", f.format(new Date(1234567890123L))); Calendar cal = Calendar.getInstance(TimeZone.getTimeZone("UTC")); cal.setTimeInMillis(1e12 > 0 ? 1000000000000L : 0); cal.add(Calendar.MONTH, 5); p("calendar", cal.get(Calendar.DAY_OF_WEEK) + " " + cal.getTime().getTime()); p("decimal", new DecimalFormat("#,##0.00").format(1234567.891) + NumberFormat.getInstance(Locale.US).format(98765));
		ByteBuffer bb = ByteBuffer.allocate(64); bb.put((byte) 5).putShort((short) -2).putInt(0x12345678).putLong(-3L).order(ByteOrder.LITTLE_ENDIAN).putInt(7).flip(); p("buffer", bb.get() + " " + bb.order(ByteOrder.BIG_ENDIAN).getShort() + " " + bb.getInt() + " " + bb.getLong() + " " + bb.get(15) + " " + bb.remaining() + bb);
		conc.computeIfAbsent("q", k -> new ArrayList<>()).add(4); conc.merge("z", List.of(1), (x, y) -> y); p("concurrent", conc + " " + atom.incrementAndGet() + atom.compareAndSet(6, 9) + atom); ConcurrentLinkedQueue<Integer> cq = new ConcurrentLinkedQueue<>(List.of(1, 2, 3)); cq.poll(); cq.add(8); LinkedBlockingDeque<Integer> bd = new LinkedBlockingDeque<>(); bd.offer(3); p("queues", cq + " " + bd.pollFirst() + bd.pollFirst() + new CopyOnWriteArrayList<>(List.of(3, 4)) + new AtomicLong(4).addAndGet(1L << 33) + new AtomicReference<>("r").getAndSet("s"));
		StringWriter sw = new StringWriter(); new PrintWriter(sw).printf("%s%n", "w"); p("writer", sw.toString().trim()); File d = new File("vmtest.tmp"); try (FileWriter w = new FileWriter(d)) { w.write("line one\nline twö\n"); } try (BufferedReader q = new BufferedReader(new FileReader(d))) { p("file", q.readLine() + q.readLine() + q.readLine() + d.length() + d.exists() + d.isDirectory()); } try (RandomAccessFile q = new RandomAccessFile(d, "rw")) { q.seek(5); q.writeInt(77); q.seek(5); p("random access", q.readInt() + " " + q.length() + " " + q.getFilePointer()); } p("deleted", d.delete() + "" + d.exists());
		p("wrapped", Integer.valueOf(127) == Integer.valueOf(127) ? "same" : "other"); p("optional", Optional.of(3).map(x -> x + 1).filter(x -> x > 9).orElse(-1)); p("iterator", iter()); p("identity", byIdentity.contains(me) + " " + objects.stream().allMatch(byIdentity::contains) + " " + byIdentity.contains(new Object()));
	}
	static String iter() { List<Integer> l = new ArrayList<>(List.of(1, 2, 3, 4)); for (Iterator<Integer> i = l.iterator(); i.hasNext(); ) if (i.next() % 2 == 0) i.remove(); try { for (Integer i : l) l.add(i); } catch (ConcurrentModificationException e) { return l + " caught"; } return "no"; }
	static class Node { Node next; int[] load; Node(Node n, int k) { next = n; load = new int[k]; load[k - 1] = k; } }
	static void memory() { // far more than fits, with a part that stays
		Node keep = null; long sum = 0; Map<Integer, String> stay = new HashMap<>(); Random r = new Random(9);
		for (int i = 0; i < 300000; i++) { Node n = new Node(i % 100 == 0 ? keep : null, 1 + r.nextInt(i % 1000 == 0 ? 5000 : 60)); if (i % 100 == 0) keep = n; if (i % 7 == 0) stay.put(r.nextInt(5000), "v" + i); }
		for (Node n = keep; n != null; n = n.next) sum += n.load[n.load.length - 1]; for (Map.Entry<Integer, String> e : stay.entrySet()) sum = sum * 31 + e.getKey() + e.getValue().hashCode(); p("memory", sum + " " + stay.size());
	}
	static void speed() { long t = System.nanoTime(); int[] a = new int[10000]; int x = 1; for (int k = 0; k < 200; k++) for (int i = 1; i < a.length; i++) { x = x * 1103515245 + 12345; a[i] = a[i - 1] ^ x >>> 7; } p("loop", a[9999]); Map<Integer, Integer> m = new HashMap<>(); for (int i = 0; i < 300000; i++) m.merge(i & 4095, i, Integer::sum); p("maps", m.get(77)); System.err.println("speed " + (System.nanoTime() - t) / 1000000 + " ms"); }
	public static void go() throws Exception { numbers(); exceptions(); language(); library(); memory(); speed(); p("end", "ok"); }
	public static void main(String[] a) throws Exception {
		byIdentity.add(me); for (int i = 0; i < 100; i++) { Object o = new Object(); objects.add(o); byIdentity.add(o); } conc.put("a", new ArrayList<>(List.of(1)));
		String.format("%.3f %,d %5s %x %e %b", 1.5, 12345, "a", 3, 2.5, true); new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss EEE MMM a u", Locale.ENGLISH).format(new Date()); new SimpleDateFormat("HHmmss").format(new Date()); new DecimalFormat("#,##0.00").format(1.5); NumberFormat.getInstance(Locale.US).format(98765); NumberFormat.getInstance().format(1); Calendar.getInstance(TimeZone.getTimeZone("UTC")).getTime(); Calendar.getInstance().get(Calendar.DAY_OF_WEEK); "a".toUpperCase();
		if (a.length > 1) Class.forName("Snap").getMethod("take", String[].class).invoke(null, (Object) a); go(); System.exit(0);
	}
}
