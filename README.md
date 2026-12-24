<div align="center">

RELEASING SOON

# 2009scape 3DS

An unofficial 2009scape client for the New Nintendo 3DS

[Download](https://github.com/deathbygin/2009scape-3ds/releases) | [Report an issue](https://github.com/deathbygin/2009scape-3ds/issues) | [2009scape](https://2009scape.org) | [My projects](https://dbgdungeon.com) | [Ko-fi](https://ko-fi.com/deathbygin)

<img src="docs/login.png" width="520" alt="The login screen on a New Nintendo 3DS XL">

</div>

## About

2009scape 3DS is a native client for 2009scape, written in C for the New Nintendo 3DS. It connects to the live 2009scape server, so you can play on your existing account or make a new one from the login screen. It does **NOT** connect to official RuneScape or OSRS servers. In theory, it should support any vanilla 530-based server with little modification. The game will only run on **only on NEW Nintendo 3DS**.

The game runs on one screen and the menus on the other. Press Select at any time to swap them: play on the top screen with the cursor, or on the bottom screen with the stylus.

<table align="center">
  <tr>
    <td align="center"><img src="docs/game-top.png" width="400" alt="The game on the top screen and the inventory on the bottom screen"></td>
    <td align="center"><img src="docs/game-bottom.png" width="400" alt="The combat menu on the top screen and the game on the bottom screen"></td>
  </tr>
  <tr>
    <td align="center">Game on the top screen</td>
    <td align="center">Game on the bottom screen</td>
  </tr>
</table>

The menus are rebuilt for the small screens and for touch, but the way you play is the same as on PC. The client maintains 1 click = 1 action parity: each tap or button press does one thing in the game, exactly as one mouse click would. Nothing is automated.

## Installation

You need a New Nintendo 3DS, New 3DS XL or New 2DS XL with custom firmware. The original 3DS and 2DS do not have enough memory.

The game data is not included. It comes with the 2009scape server, in the Server/data folder of the [2009scape repository](https://gitlab.com/2009scape/2009scape).

1. Copy the game data to your SD card. The cache folder holds main_file_cache.dat2 and all of the .idx files, and xteas.json is in Server/data/configs.

   ```
   sdmc:/3ds/rs3ds/cache/
   sdmc:/3ds/rs3ds/xteas.json
   ```

2. Download the latest version from the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).
3. Install the .cia with FBI, or skip the download and scan the QR code below. To use the Homebrew Launcher instead, copy the .3dsx and .smdh to the 3ds folder on your SD card.
4. Restart the console once. Without this, the 3DS may not give the game enough memory the first time it opens.
5. For sound, run the DSP1 homebrew once. It creates the dspfirm.cdc file that the 3DS needs to play audio.

The first start takes longer than usual while the game prepares its textures.

To install straight from the console, open FBI, choose Remote Install, then Scan QR Code, and point the camera at this:

<p align="center">
  <img src="docs/install-qr.pn" width="220" alt="QR code that installs the latest 2009scape 3DS .cia with FBI">
</p>

## Controls

| Control | Action |
| --- | --- |
| Select | Swap the game and the menus between the screens |
| Start | Quit, after asking first |
| Circle Pad | Move the cursor on the top screen |
| Tap, or A | Do the first available action, such as walk, talk or use |
| Hold, or Y | Show every available action |
| Drag, or hold A | Move an item in the inventory |
| B | Stop using an item or casting a spell |
| L and R | Zoom out and in |
| D-pad up and down | Zoom in and out, or scroll a page |
| D-pad left and right | Turn the camera, or turn the pages of a book |
| C-stick | Turn and tilt the camera |

The stylus controls the bottom screen and the cursor controls the top screen, whichever way round the game and menus are. This list is also in the game, under the Controls button on the Map tab.

## Feedback

Found a bug or have a suggestion? Please post it on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues). For bugs, include your console model, what you were doing when it happened, and a photo if you can.

## Disclaimer

This project was created using AI-assistance. Do not post this code anywhere that AI-generated code is not allowed. This project is not an official 2009scape client and is not affiliated with the 2009scape team. Use it at your own risk.
