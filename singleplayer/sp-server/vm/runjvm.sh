#!/bin/bash
# Singleplayer mode in ordinary Java, over a socket on 43595. usage: runjvm.sh <folder> [java options]
cd "$(dirname "$0")/.."; . vm/env.sh; W=out-vm/$1; shift; mkdir -p $W; [ -d $W/data ] || cp -r data worldprops $W/; cd $W
exec $J/java -Xmx2g -XX:+UseSerialGC -Dsp=true -Dslim.bench=ticks.csv --patch-module java.base=$SP/out-vm/base.jar "$@" -cp "$SP/out-vm/app.jar;$JAR" core.sp.SpMain worldprops/nobots.conf 43595 > log.txt 2>&1
