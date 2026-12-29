#!/bin/bash
# Compiles only the files changed since the upstream commit, against the server jar that is already built, into out/.
# The jar goes behind out/ on the class path. usage: build.sh [folder of classes]
cd "$(dirname "$0")"
OUT=${1:-out}
. vm/env.sh; [ -d .base ] && export GIT_DIR=.base GIT_WORK_TREE=. # made by setup.sh
K=$(cygpath "$M")/org/jetbrains; BASE=$(git rev-list --max-parents=0 HEAD | tail -1)
V=$(ls $K/kotlin/kotlin-compiler | tail -1)
KC=$(find $K/kotlin/kotlin-{compiler,stdlib,script-runtime,reflect}/$V $K/kotlin/kotlin-reflect $K/{intellij/deps/trove4j,annotations,kotlinx/kotlinx-coroutines-core-jvm} -name '*.jar' 2>/dev/null | grep -v sources | while read -r f; do cygpath -m "$f"; done | tr '\n' ';')
{ git diff --name-only --diff-filter=d $BASE -- src/main; git ls-files --others --exclude-standard src/main; } | sort -u > .changed
rm -rf "$OUT"; mkdir -p "$OUT"
grep '\.kt$' .changed > .kt; grep '\.java$' .changed > .java
rm -rf .javasrc; mkdir .javasrc; while read -r f; do mkdir -p ".javasrc/$(dirname "${f#src/main/}")"; cp "$f" ".javasrc/${f#src/main/}"; done < .java
# Entity and Item have the same outside as in the jar, and Kotlin only finds it there when it is not also a source
rm -f .javasrc/core/game/node/entity/Entity.java .javasrc/core/game/node/item/Item.java
if [ -s .kt ]; then "$J/java" -Xmx1500m -cp "$KC" org.jetbrains.kotlin.cli.jvm.K2JVMCompiler -nowarn -no-stdlib -no-reflect -jvm-target 11 -Xfriend-paths="$JAR" -cp "$JAR" -d "$OUT" $(cat .kt) .javasrc 2>&1 | grep -v "^warning\|^WARNING"; fi
if [ -s .java ]; then "$J/javac" -nowarn -proc:none -encoding UTF-8 -cp "$OUT;$JAR" -d "$OUT" $(cat .java) 2>&1 | grep -v "^Note"; fi
echo "$(wc -l < .changed) files, $(find "$OUT" -name '*.class' | wc -l) classes"
