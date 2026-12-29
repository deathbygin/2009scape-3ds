#!/bin/bash
# Builds the test app as a .cia to install and a .cci for the emulator.
set -e
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM PATH=/opt/devkitpro/tools/bin:$PATH
cd "$(dirname "$0")/.."
make
mkdir -p cia/out
python3 ../../app/cia/make_art.py cia/out
bannertool makebanner -i cia/out/banner.png -a cia/out/silence.wav -o cia/out/banner.bnr
bannertool makesmdh -s "Singleplayer test" -l "Singleplayer test" -p "deathbygin" -i cia/out/icon.png -o cia/out/icon.smdh
for kind in cia cci; do makerom -f $kind -o sp_app.$kind -target t -exefslogo -elf sp_app.elf -rsf cia/app.rsf -icon cia/out/icon.smdh -banner cia/out/banner.bnr; done
ls -la sp_app.cia sp_app.cci
