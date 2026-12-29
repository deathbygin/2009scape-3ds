# Building the singleplayer test

This is for developers. It makes a test app that plays a script by itself and then lets you play. It has only been built on Windows, with devkitPro and its MSYS2 shell.

| Folder | What it is |
| --- | --- |
| `sp-server` | The patch for the 2009scape server, and the interpreter with its tools in `vm` |
| `sp-game` | The game and the server in one app. `gather.py` holds every change made to the client |
| `sp-app` | The server alone with the same kind of script, and the installer and result reader for 3dslink |

You need devkitARM with the libraries of the normal app, makerom, bannertool, Python 3, MinGW gcc with zlib, Java 11, Maven, and git with git-lfs.

1. Run `bash sp-server/setup.sh`. It downloads the server to `server` in the top folder, unless a checkout is there, and applies the patch to a copy.
2. Build the server itself once: `cd server/Server && sh mvnw package -DskipTests`.
3. Set `JAVA11` to your Java 11 folder, and `M2` to the Maven repository if it is not in the usual place. Then run `bash vm/all.sh` in `sp-server`. This writes `out-vm/world.pak` and needs about 3 GB of free memory.
4. Run `bash build.sh` in `sp-game`, from the devkitPro shell. This makes `sp_game.cia`.

To check the interpreter on the PC, run `bash vm/test.sh 12 2048` and `bash vm/play.sh client 40 2048` in `sp-server`. The first compares it with real Java, the second plays against the world on port 43595.

The app reads the game files that the normal app has already downloaded, in `3ds/rs3ds/cache` on the SD card. It writes only to `3ds/sp-test`. It installs as "Singleplayer test" beside the normal app.

Do not hand out a world file or an app you have built as it is: they contain folder names from your PC.
