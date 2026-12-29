#!/bin/bash
# Runs the snapshot in the interpreter and plays a client script against it. usage: play.sh [client|check] [heap MB] [code KB]
cd "$(dirname "$0")/.."; C=${1:-client}; W=out-vm/play; rm -rf $W; mkdir -p $W; cp -r data worldprops $W/; cd $W
../${VMEXE:-spvm}.exe ../world.pak 43595 ${2:-48} ${3:-4096} > run.txt 2> run.err & P=$!; sleep 2
timeout ${LIMIT:-300} ../../bench/$C.exe 43595 bench1 > client.txt 2>&1; echo "client ended $?"; sleep 1; kill $P 2>/dev/null; wait 2>/dev/null
