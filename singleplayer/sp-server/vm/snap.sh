#!/bin/bash
# Starts the world in ordinary Java and writes the snapshot. usage: snap.sh  -> out-vm/world.img
cd "$(dirname "$0")/.."; . vm/env.sh; W=out-vm/make; rm -rf $W; mkdir -p $W; cp -r data worldprops $W/; cd $W
$J/java -Xmx3g -XX:+UseSerialGC -XX:-UseBiasedLocking -Dsp=true -Djava.awt.headless=true -Dfile.encoding=UTF-8 -Duser.language=en -Duser.country=GB -Djava.locale.providers=COMPAT --patch-module java.base=$SP/out-vm/base.jar -javaagent:$SP/out-vm/snap.jar "-Dsnap.jars=$SP/out-vm/app.jar;$SP/out-vm/base.jar" -Dsnap.first=core/,content/ -cp "$SP/out-vm/app.jar;$SP/out-vm/snap.jar;$JAR" core.sp.SpMain worldprops/nobots.conf snap $SP/out-vm/world.img "core/sp/SpMain.resume()V" > log.txt 2>&1
grep "SNAP\|Exception\|Error\|^	at" log.txt | cut -c1-6000
