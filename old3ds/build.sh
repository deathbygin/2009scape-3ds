#!/bin/bash
# Builds the Old 3DS version. Run from anywhere, inside msys. "test" as the first word adds the self-test.
# This folder only has the files that differ from the usual version. They are laid over a copy of app and core in
# old3ds/stage, and everything is compiled there, so nothing outside this folder is ever changed.
set -e
export DEVKITPRO=/opt/devkitpro DEVKITARM=/opt/devkitpro/devkitARM PATH=/opt/devkitpro/tools/bin:$PATH
cd "$(dirname "$0")"
name=rs3ds_old flags="-DOLD3DS -DMESH_MAX_CHUNKS=96 -DMESH_MAX_OBJECTS=20000 $EXTRA"
if [ "$1" = test ]; then name=rs3ds_old_test flags="$flags -DOLD3DS_TEST"; fi
stage=stage/$name
mkdir -p $stage/app/source $stage/core out
lay() { # copies what is new, so that only that is compiled again
	for f in "$2"/*; do [ -f "$f" ] && ! cmp -s "$f" "$1/${f##*/}" && cp "$f" "$1/"; done; return 0
}
merged=stage/merged
rm -rf $merged; mkdir -p $merged/source $merged/core
cp ../app/source/* $merged/source/
cp source/* $merged/source/
cp ../core/*.[ch] ../core/*.inc $merged/core/
cp core/* $merged/core/
lay $stage/app/source $merged/source
lay $stage/core $merged/core
cp ../app/Makefile $stage/app/Makefile
if [ "$(cat $stage/flags 2>/dev/null)" != "$flags" ]; then rm -rf $stage/app/build; echo "$flags" > $stage/flags; fi
make -C $stage/app TARGET=$name APP_TITLE="2009scape Old 3DS" EXTRA_CFLAGS="$flags"

art=$stage/art
python3 ../app/cia/make_art.py $art 2>/dev/null || { mkdir -p $art; python3 ../app/cia/make_art.py $art; }
for a in banner icon; do if [ -f ../app/cia/art/$a.png ]; then cp ../app/cia/art/$a.png $art/$a.png; fi; done
sound=$art/silence.wav; if [ -f ../app/cia/art/jingle.wav ]; then sound=../app/cia/art/jingle.wav; fi
bannertool makebanner -i $art/banner.png -a $sound -o $art/banner.bnr
bannertool makesmdh -s "2009scape Old 3DS" -l "2009scape Old 3DS" -p "deathbygin" -i $art/icon.png -o $art/icon.smdh
for kind in cia cci; do
	makerom -f $kind -o out/$name.$kind $([ $kind = cia ] && echo "-major 1 -minor 0 -micro 0") -target t -exefslogo -elf $stage/app/$name.elf -rsf cia/rs3ds_old.rsf -icon $art/icon.smdh -banner $art/banner.bnr
done
ls -la out/$name.*
