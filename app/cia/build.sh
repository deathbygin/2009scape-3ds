#!/bin/bash
# Builds the installable title from the client already compiled by make. Run from anywhere, inside msys.
set -e
export DEVKITPRO=/opt/devkitpro PATH=/opt/devkitpro/tools/bin:$PATH
cd "$(dirname "$0")/.."
mkdir -p cia/out
python3 cia/make_art.py cia/out
# Pictures of one's own go in cia/art, which stays out of the repository: banner.png (256x128), icon.png (48x48) and
# jingle.wav (at most 3 seconds) for the banner. A 3D banner, banner.cgfx (under 512 KiB), takes the place of banner.png.
for art in banner icon; do if [ -f cia/art/$art.png ]; then cp cia/art/$art.png cia/out/$art.png; fi; done
sound=cia/out/silence.wav; if [ -f cia/art/jingle.wav ]; then sound=cia/art/jingle.wav; fi
picture="-i cia/out/banner.png"; flags=visible,allow3d,recordusage
if [ -f cia/art/banner.cgfx ]; then picture="-ci cia/art/banner.cgfx"; flags=$flags,extendedbanner; fi # the HOME Menu ignores a 3D banner without that flag
bannertool makebanner $picture -a $sound -o cia/out/banner.bnr
bannertool makesmdh -s "2009scape 3DS" -l "2009scape 3DS" -p "deathbygin" -f $flags -i cia/out/icon.png -o cia/out/icon.smdh
# The numbers of the version. The system only has room for these three, so what follows a dash is left out.
version=$(sed -n 's/^#define APP_VERSION "\([0-9.]*\).*/\1/p' source/version.h)
IFS=. read -r major minor micro <<< "$version"
makerom -f cia -o rs3ds_client.cia -major "$major" -minor "${minor:-0}" -micro "${micro:-0}" -target t -exefslogo -elf rs3ds_client.elf -rsf cia/rs3ds.rsf -icon cia/out/icon.smdh -banner cia/out/banner.bnr
makerom -f cci -o cia/out/rs3ds_client.cci -target t -exefslogo -elf rs3ds_client.elf -rsf cia/rs3ds.rsf -icon cia/out/icon.smdh -banner cia/out/banner.bnr
ls -la rs3ds_client.cia cia/out/rs3ds_client.cci
