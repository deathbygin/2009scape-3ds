<div align="center">

# 2009scape 3DS

An unofficial 2009scape client for the New Nintendo 3DS

[Download](https://github.com/deathbygin/2009scape-3ds/releases) | [Report an issue](https://github.com/deathbygin/2009scape-3ds/issues) | [2009scape](https://2009scape.org) | [My projects](https://dbgdungeon.com) | [Ko-fi](https://ko-fi.com/deathbygin)

<img src="docs/login.png" width="520" alt="The login screen on a New Nintendo 3DS XL">

</div>

## About

2009scape 3DS is a native client for 2009scape, written in C for the New Nintendo 3DS. It connects to the live 2009scape server, so you can play on your existing account or make a new one from the login screen. It does **NOT** connect to official RuneScape or OSRS servers. In theory, it should support any vanilla 530-based server with little modification. The game will **only run on a NEW Nintendo 3DS**.

The game runs on one screen and the menus on the other. Press Select, or a Swap button on either screen, at any time to swap them: play on the top screen with the cursor, or on the bottom screen with the stylus.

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

1. Download the latest version from the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).
2. Install the .cia with FBI, or skip the download and scan the QR code below. To use the Homebrew Launcher instead, copy the .3dsx and .smdh to the 3ds folder on your SD card.
3. Restart the console once. Without this, the 3DS may not give the game enough memory the first time it opens.
4. Open the app while connected to Wi-Fi and press Download. It fetches the game files that the 2009scape project publishes on GitLab, about 95 MB, and only has to do this once. You can stop at any time and continue later. Keep at least 100 MB free on the SD card.
5. For sound, run the DSP1 homebrew once. It creates the dspfirm.cdc file that the 3DS needs to play audio.

The first start takes longer than usual while the game prepares its textures.

When a newer version is on the Releases page, the app offers to download and install it as it starts. It updates whichever kind you have, the .cia or the .3dsx, and you can skip it. Version 1.0-beta cannot do this yet, so update that one by hand.

To install straight from the console, open FBI, choose Remote Install, then Scan QR Code, and point the camera at this:

<p align="center">
  <img src="docs/install-qr.png" width="220" alt="QR code that installs the latest 2009scape 3DS .cia with FBI">
</p>

## Controls

| Control | Action |
| --- | --- |
| Select | Swap the game and the menus between the screens |
| Start | Quit, after asking first |
| Circle Pad | Move the cursor on the top screen |
| Tap, A or ZR | Click: do the first available action, such as walk, talk or use |
| Hold, Y or ZL | Right click: show every available action |
| Drag, or hold A | Click and drag: move an item in the inventory |
| B | Stop using an item or casting a spell |
| L and R | Zoom out and in, or go through the tabs if you turn that on |
| D-pad up and down | Zoom in and out, or scroll a page |
| D-pad left and right | Turn the camera, or turn the pages of a book |
| C-stick | Turn and tilt the camera |

The stylus controls the bottom screen and the cursor controls the top screen, whichever way round the game and menus are.

The Controls button on the Settings tab shows all of this in the game. There you can also:

- choose where Swap and Chat are: Rightpaw (the default) has Swap on the right, and Leftpaw has it on the left
- hide the Swap button, health or prayer on the game screen
- turn on L/R Tab Switching

## Feedback

Found a bug or have a suggestion? Please post it on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues). For bugs, include your console model, what you were doing when it happened, and a photo if you can.

## Disclaimer

This project was created using AI-assistance. Do not post this code anywhere that AI-generated code is not allowed. This project is not an official 2009scape client and is not affiliated with the 2009scape team. Use it at your own risk.
