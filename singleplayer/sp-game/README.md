The game and the server in one test copy. `build.sh` gathers both (`gather.py` holds every change to the game, which itself stays as it is),
`sphost.inc` runs the server on core 2, `spscript.inc` plays and measures. Installs as "Singleplayer test". The installer and reader are in ../sp-app.
Results in sdmc:/3ds/sp-test (result.txt, log.txt, ticks.csv, game/log.txt). An empty shots.txt there makes it keep pictures of each part and close at the end; quick.txt skips most parts.
