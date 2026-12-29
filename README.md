# 2009scape 3DS: singleplayer

This branch is a work in progress. The goal is to play 2009scape fully offline on a New Nintendo 3DS, with no Wi-Fi and no server elsewhere.

**There is nothing to download yet.** For the online app that you can use today, see the [main branch](https://github.com/deathbygin/2009scape-3ds) and the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).

## Where it stands (December 28, 2026)

A test app with the game and the real 2009scape server inside it runs on a New 3DS XL. It played a set script of about nine minutes, then six minutes of free play by hand, all offline and without a crash. The character was saved to the SD card.

What has been tried on the console:

- Logging in, saving, and logging in again with the same character
- Walking and running, with new land loading on the way
- Fighting cows
- Teleporting between 15 places
- Standing among about 90 characters

What does not work well yet:

- **Teleporting** takes 1 to 3 seconds in the server, then the map takes another 4 to 9 seconds.
- **Hitches.** In free play, 41 of 637 game ticks took longer than the 0.6 seconds they should, and 6 took over 2 seconds. The picture keeps moving, but characters and your actions wait.
- **Maps build slower** while the server is busy, up to 12 seconds instead of about 7.

What has not been checked yet: Tutorial Island, quests, most skills, shops, the bank, minigames, and long sessions. The test account skips the tutorial and has administrator rights. There is no way to make or choose your own character yet.

### Measurements

All on a New 3DS XL at view distance 25. A game tick should take less than 600 ms.

| | Average tick | Slowest tick | Frame rate |
| --- | --- | --- | --- |
| Standing in Lumbridge, server paused | - | - | 32.5 fps |
| Standing in Lumbridge | 51 ms | 456 ms | 29.9 fps |
| Walking around Lumbridge | 126 ms | 713 ms | 31.1 fps |
| Fighting cows | 75 ms | 590 ms | 55.8 fps |
| In a crowd | 79 ms | 292 ms | 56.8 fps |
| Free play | 134 ms | 4.0 s | 54.4 fps |

## How it works

- **The server is the real one.** It is the 2009scape server, written in Java and Kotlin, with a patch that makes it smaller and faster. Quests, monsters, drops and the rest of the content are left in.
- **It is started on a PC first.** Its classes, code and everything it loads at the start are written to one file of about 53 MB, which comes inside the app. The 3DS continues from there in about 3 seconds.
- **A small interpreter in C runs it** on the spare processor core, next to the game. Code and texts are read from the SD card when they are needed.
- **The client is the normal one.** Its connection goes to the server in the same app instead of to the network.
- **Memory:** the app uses the 178 MB mode of the New 3DS. The game world gets 40 MB, the rest of the server about 9 MB, and the game keeps as much room for maps as it has online. The original 3DS and 2DS do not have enough memory.

## What is next

1. Let the revenants in the Wilderness rest while no player is near. They caused most of the slow work in the last test.
2. Rewrite route finding in C.
3. Rewrite the loading of new areas in C, for faster teleports.
4. Test the rest of the game, starting with a new character on Tutorial Island.
5. A proper start screen, with characters of your own.

## The code

The new code is in [singleplayer](singleplayer), with steps to build it. `app` and `core` are the normal client, unchanged by this work. Where everything comes from is in [NOTICE.md](NOTICE.md).

Unofficial, and not made or supported by the 2009scape project. Free software under the [AGPL-3.0](LICENSE).
