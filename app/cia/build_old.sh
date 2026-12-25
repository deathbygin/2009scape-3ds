#!/bin/bash
# Builds the installable Old 3DS title from rs3ds_old.elf. Run from anywhere, inside msys.
set -e
export DEVKITPRO=/opt/devkitpro PATH=/opt/devkitpro/tools/bin:$PATH
cd "$(dirname "$0")/.."
mkdir -p cia/out
python3 cia/make_art.py cia/out
bannertool makebanner -i cia/out/banner.png -a cia/out/silence.wav -o cia/out/banner_old.bnr
bannertool makesmdh -s "2009scape Old 3DS" -l "2009scape Old 3DS" -p "deathbygin" -i cia/out/icon.png -o cia/out/icon_old.smdh
makerom -f cia -o rs3ds_old.cia -major 1 -minor 0 -micro 0 -target t -exefslogo -elf rs3ds_old.elf -rsf cia/rs3ds_old.rsf -icon cia/out/icon_old.smdh -banner cia/out/banner_old.bnr
ls -la rs3ds_old.cia
