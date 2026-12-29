cd "$(dirname "$0")/.."; export PATH=/c/msys64/mingw64/bin:$PATH; mkdir -p out-vm; gcc -std=gnu11 -O2 -fno-strict-aliasing -fno-gcse -Wall -Wno-unused-function -Wno-unused-label -Wno-unused-variable -Wno-misleading-indentation -Wno-int-to-pointer-cast $CFLAGS vm/c/vm.c vm/c/natives.c vm/c/pack.c vm/c/pc.c -o out-vm/${1:-spvm}.exe -lws2_32 -l:libz.a -lm

# The play scripts: vm/play.sh uses these.
for c in client check again; do gcc -O2 -w -I../../core bench/$c.c ../../core/{netclient,js5,decompress,huffman}.c -o bench/$c.exe -lws2_32 -lz -lm; done
