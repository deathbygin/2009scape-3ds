#!/bin/bash
# Gathers the game and the server into one test copy, builds it and packages it. The world comes from ../sp-server/out-vm.
set -e
cd "$(dirname "$0")"; mkdir -p ../sp-app/romfs/data cia/out; cp -u ../sp-server/out-vm/world.pak ../sp-app/romfs/
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM PATH=/opt/devkitpro/tools/bin:$PATH
python3 gather.py
rm -f sp_game.elf sp_game.cia sp_game.cci; make EXTRA_CFLAGS="$X" > make.log 2>&1 || { grep -iE "error|undefined|multiple" make.log | head -40; exit 1; }
python3 ../../app/cia/make_art.py cia/out
bannertool makebanner -i cia/out/banner.png -a cia/out/silence.wav -o cia/out/banner.bnr
bannertool makesmdh -s "Singleplayer test" -l "Singleplayer test" -p "deathbygin" -i cia/out/icon.png -o cia/out/icon.smdh
for kind in cia cci; do makerom -f $kind -o sp_game.$kind -target t -exefslogo -elf sp_game.elf -rsf cia/app.rsf -icon cia/out/icon.smdh -banner cia/out/banner.bnr; done
ls -la sp_game.cia sp_game.cci
