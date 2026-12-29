#!/bin/bash
# Gets the 2009scape server at the version the patch is for, and lays the singleplayer changes over it, in this folder.
# Needs git with git-lfs, Java 11 and Maven. An existing checkout can be given instead of downloading: setup.sh /path/to/2009scape
set -e
cd "$(dirname "$0")"; VERSION=2d9b9ce6b3f7028acb74ac0a67b5bb0de438c2ac; FROM=${1:-../../server}
[ -d .base ] && { echo "already set up"; exit 1; }
[ -d "$FROM/.git" ] || git clone -c core.autocrlf=false https://gitlab.com/2009scape/2009scape.git "$FROM"
git -C "$FROM" -c core.autocrlf=false archive $VERSION Server/src/main Server/worldprops Server/pom.xml Server/data/configs Server/data/botdata Server/data/eco | tar x --strip-components=1
mkdir -p data/cache; cp "$FROM"/Server/data/cache/main_file_cache.* data/cache/ # kept with git lfs, so not in the archive
mkdir -p data/{players,playerstats,serverstore,eco,logs}
export GIT_DIR=.base GIT_WORK_TREE=.; git init -q; git config core.autocrlf false; git config user.name singleplayer; git config user.email singleplayer@localhost
printf '%s\n' data/ target/ 'out*/' .changed .kt .java .javasrc/ '*.exe' server.patch setup.sh .base/ > .base/info/exclude
git add -A src worldprops pom.xml; git commit -qm "The server as it is upstream"
git apply --index server.patch; git commit -qm "Singleplayer changes"
sed 's/^\(debug\|dev\|enable_bots\) = true/\1 = false/' worldprops/default.conf > worldprops/nobots.conf
[ -f ../../server/Server/target/server-1.0.0-jar-with-dependencies.jar ] || echo "Now build the server itself: cd server/Server && sh mvnw package -DskipTests"
echo "Then: bash vm/all.sh"
