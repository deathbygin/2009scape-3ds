<div align="center">

# 2009scape 3DS

An unofficial 2009scape client for the New Nintendo 3DS

[Download](https://github.com/deathbygin/2009scape-3ds/releases) | [Report an issue](https://github.com/deathbygin/2009scape-3ds/issues) | [Old 3DS version](https://github.com/deathbygin/2009scape-O3DS) | [2009scape](https://2009scape.org) | [My projects](https://dbgdungeon.com) | [Ko-fi](https://ko-fi.com/deathbygin)

<img src="docs/login.png" width="520" alt="The login screen on a New Nintendo 3DS XL">

</div>

## About

[See upcoming features and fixes here!](https://github.com/deathbygin/2009scape-3ds/tree/feedback)

2009scape 3DS is a native client for 2009scape, written in C for the New Nintendo 3DS. It connects to the live 2009scape server, so you can play on your existing account or make a new one from the login screen. It does **NOT** connect to official RuneScape or OSRS servers. In theory, it should support any vanilla 530-based server with little modification. This version will **only run on a NEW Nintendo 3DS**. For the original 3DS, 3DS XL and 2DS there is a [separate version](https://github.com/deathbygin/2009scape-O3DS).

The game runs on one screen and the menus on the other. Press Select, or a Swap button on either screen, at any time to swap them: play on the top screen with the cursor, or on the bottom screen with the stylus.

The app is currently in its beta phase of development. That means updates are frequent, sometimes multiple per day. New bugs may exist with each update, and certain features may changes, be added, or be removed.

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

The app doesn't come with the game's files. It downloads them from the 2009scape project's public GitLab page the first time you open it, and the game server sends any newer versions when you log in.

## Installation

You need a New Nintendo 3DS, New 3DS XL or New 2DS XL with custom firmware. The original 3DS and 2DS do not have enough memory for this version. Use the [Old 3DS version](https://github.com/deathbygin/2009scape-O3DS) on those.

1. Download the latest version from the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).
2. Install the .cia with FBI, or skip the download and scan the QR code below. To use the Homebrew Launcher instead, copy the .3dsx and .smdh to the 3ds folder on your SD card.
3. Restart the console once. Without this, the 3DS may not give the game enough memory the first time it opens.
4. Open the app while connected to Wi-Fi and press Download. It fetches the game files that the 2009scape project publishes on GitLab, about 95 MB, and only has to do this once. You can stop at any time and continue later. Keep at least 120 MB free on the SD card.
5. For sound, run the DSP1 homebrew once. It creates the dspfirm.cdc file that the 3DS needs to play audio.

The first start takes longer than usual while the game prepares its textures.

When a newer version is on the Releases page, the app offers to download and install it as it starts. It updates whichever kind you have, the .cia or the .3dsx, and you can skip it. Version 1.0-beta cannot do this yet, so update that one by hand.

To install straight from the console, open FBI, choose Remote Install, then Scan QR Code, and point the camera at this:

<p align="center">
  <img src="docs/install-qr.png" width="220" alt="QR code that installs the latest 2009scape 3DS .cia with FBI">
</p>

## Controls

These are the buttons as they start out. You can change them on the Controls page.

| Control | Action |
| --- | --- |
| Select | Swap the game and the menus between the screens |
| Start | Quit, after asking first |
| Circle Pad | Move the cursor on the top screen |
| Tap, A or ZR | Click: do the first available action, such as walk, talk or use |
| Hold, Y or ZL | Right click: show every available action |
| Drag, or hold A | Click and drag: move an item in the inventory |
| B | Cancel: stop using an item or casting a spell, or close the open window |
| L and R | Go to the previous or next tab |
| D-pad up and down | Zoom in and out, or scroll a page |
| D-pad left and right | Turn the camera, or turn the pages of a book |
| C-stick | Turn and tilt the camera |

The stylus controls the bottom screen and the cursor controls the top screen, whichever way round the game and menus are.

The Controls button on the Settings tab shows all of this in the game. There you can also:

- choose where Swap and Chat are: Rightpaw (the default) has Swap on the right, and Leftpaw has it on the left
- hide the Swap button, health or prayer on the game screen
- choose the button for each action: tap the action, then press the button you want. If another action has that button, the two swap, so each action always has one of its own
- reset all buttons to their defaults

Left click, right click and turning the camera are each listed twice, so they can have a second button. The Circle Pad, the touch screen and Start always work the same way. So do the D-pad, L and R inside lists of actions, books, long pages and the world map.

## Plugins

The client has its own versions of some of the plugins made for 2009scape on PC. They are all off at first. Press Plugins on the Settings tab to see them: the button on the right turns one on or off, and tapping the rest of the row opens its settings.

<p align="center">
  <img src="docs/plugins.png" width="400" alt="Names and prices over items on the ground, and the list of plugins on the bottom screen">
</p>

| Plugin | What it does |
| --- | --- |
| Slayer Tracker | Shows your Slayer task and how many kills are left. After logging in, it shows again at your next kill or new task, or when you check your progress with an enchanted gem or ring of slaying |
| XP Drops | Shows the XP you gain floating up on the game |
| Total XP | Shows all your XP added up, or what you gained since logging in |
| XP Globes | Shows how far you are to the next level in what you are training |
| Clue Levels | Adds easy, medium or hard to the name of a clue scroll |
| Valuable Items | Colours the names of costly items in lists of actions |
| Attack First | Lets a tap attack monsters with a higher level than yours |
| Inventory Value | Adds up what everything you carry is worth |
| Drop Button | Adds a button under the inventory. While it is lit, each tap drops one item |
| Quick Reply | Answers your last private message with X (or the button you choose), or with a button in the Chat tab |
| Ground Items | Shows names and prices over items on the ground. You can tag or hide items |
| Player Names | Shows names over the players near you |
| Status Bar | Shows Wi-Fi strength, the time and your battery at the top of the game |
| NPC Highlight | Draws an outline around NPCs, enemies and other players. Each has its own switch and colour |
| Tile Highlight | Draws a square round your tile, the one you are walking to and those of NPCs, enemies and players. You can also mark tiles, with a colour and a short text |
| Skills Progress Bars | Shows a bar under each skill for how close the next level is, and can darken the skills you have finished |
| Tick Metronome | Shows every game tick as a flashing box or a number that counts, which you can drag anywhere on either screen. It can also sound a tick or a tock |
| Door Kicker | Your character kicks the doors you open. Only you see it |

Grand Exchange prices come from a list that 2009scape publishes. The app downloads it as it starts, at most once a day, and only while a plugin that can use it is on. After you turn one of those on for the first time, restart the game to see the prices.

The people who made the original plugins are named on each settings page and in [NOTICE.md](NOTICE.md).

## Feedback

Found a bug or have a suggestion? Press App Feedback on the Settings tab. Choose Report Issue or Request Feature, type it in and send it. It is posted on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues), where everyone can read it, and you don't need a GitHub account. This form is only for the 3DS app. For anything about 2009scape itself, go to [2009scape.org](https://2009scape.org).

If you can't log in, or prefer to, post on the Issues page yourself. For bugs, include your console model, what you were doing when it happened, and a photo if you can. These files on the SD card help too:

- `3ds/rs3ds/log.txt` is what the app did since you last opened it, and `log_before.txt` is the time before that. After a crash, send both. Reports from the app include the log unless you turn that off.
- `luma/dumps/arm11/` has a file for each crash, if your custom firmware saves them. The newest one is the one to send.

The log has the app version, the console model, memory use, connection errors and which parts of the map were loaded. It never has your name, password or chat, or the address of a private server.

## Licence

2009scape 3DS is free software under the [GNU Affero General Public License, version 3](LICENSE). You may use, change and share it. If you share it, changed or not, you have to do so under the same licence and make the source code available.

It has this licence because much of it was translated from the 2009scape client and its plugins, which have it too. [NOTICE.md](NOTICE.md) lists what is based on what, and who made it. The game's art, music and other data are not covered by the licence and belong to their owners. The app doesn't come with the game's files. It downloads them from the 2009scape project's public GitLab page the first time you open it, and the game server sends any newer versions when you log in.

## Disclaimer

This project was created using AI-assistance. Do not post this code anywhere that AI-generated code is not allowed. This project is not an official 2009scape client and is not affiliated with the 2009scape team. Use it at your own risk.
