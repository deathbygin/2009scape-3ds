# The singleplayer interpreter (PC stage)
- `java/Delam.java` rewrites lambdas and joined strings into plain classes, and points the server's coroutines at `core.sp.Sp`.
- `java/Snap.java` runs inside the started server and writes `out-vm/world.img`: classes, code, all objects.
- `c/vm.c` interpreter, memory and clean-up; `c/natives.c` what Java needs from below; `c/pc.c` start on the PC.
- `src/main/core/sp/` the server on one thread, with a small stand-in for SQLite.
- `all.sh` builds everything and takes the snapshot, `test.sh [MB]` compares with real Java line by line, `play.sh client|check [MB]` plays against it, `stats.py` ticks per part, `runjvm.sh <folder>` the same server in real Java.
- Left out on purpose: see OUT in Snap.java; the server's own uses of those are printed as MISSING. MD5, threads and SQLite are not there.
- Weak references are kept like normal ones.
