#!/bin/bash
# Gathers the interpreter, the app's network code and the packed world, then builds the test app.
set -e
cd "$(dirname "$0")"; S=../sp-server; mkdir -p vm core romfs/data
cp -u $S/vm/c/{vm.c,vm.h,ops.h,natives.c} vm/; cp -u ../../core/{js5,decompress,huffman}.c ../../core/*.h core/; (echo '#include "shim.h"'; cat ../../core/netclient.c) > core/netclient.new; [ core/netclient.c -nt ../../core/netclient.c ] && rm core/netclient.new || mv core/netclient.new core/netclient.c
cp -u $S/out-vm/world.pak romfs/
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM PATH=/opt/devkitpro/tools/bin:$PATH
rm -f sp_app.elf; make EXTRA_CFLAGS="$X" > make.log 2>&1 || { grep error make.log; exit 1; }
rm -f sp_app.cia sp_app.cci; bash cia/build.sh | tail -2
