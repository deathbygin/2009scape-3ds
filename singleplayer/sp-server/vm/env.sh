# Sourced from this server's folder. JAVA11 and M2 can say where Java 11 and the Maven files are.
SP=$(cygpath -m "$PWD"); R=$(cygpath -m "$PWD/../.."); J=${JAVA11:-$R/tools/jdk-11.0.32.1+1}/bin; M=${M2:-$(cygpath -m "$USERPROFILE")/.m2/repository}; A=$M/org/ow2/asm/asm/9.2/asm-9.2.jar
JAR=$R/server/Server/target/server-1.0.0-jar-with-dependencies.jar; T=$SP/out-tools
