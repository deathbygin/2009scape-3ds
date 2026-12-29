# compiles the server copy and rewrites it for the interpreter
cd "$(dirname "$0")/.."; . vm/env.sh; mkdir -p "$T" out-vm; $J/javac -nowarn -d "$T" -cp "$A" vm/java/Delam.java; bash build.sh out-sp; $J/java -cp "$T;$A" Delam out-vm/app.jar out-vm/base.jar $EXTRA out-sp $JAR
