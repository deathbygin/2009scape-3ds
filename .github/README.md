# Planned changes

This page lists the changes being prepared for the version after 1.5-beta. They are not in a release yet, and anything here can still change. For the app itself, how to install it and the current version, go to the [main page](https://github.com/deathbygin/2009scape-3ds/tree/main).

| Change | Kind | Status |
| --- | --- | --- |
| [3D banner](#3d-banner) | New look | Finished and tried on a New 3DS XL |
| [NPC Highlight](#npc-highlight) | New plugin | Finished and tried on a New 3DS XL |
| [Tile Highlight](#tile-highlight) | New plugin | Finished and tried on a New 3DS XL |
| [Skills Progress Bars](#skills-progress-bars) | New plugin | Finished and tried on a New 3DS XL |
| [Tick Metronome](#tick-metronome) | New plugin | Finished and tried on a New 3DS XL |
| [Door Kicker](#door-kicker) | New plugin | Finished and tried on a New 3DS XL |
| [Old 3DS version](#old-3ds-version) | Separate build | In progress, no date |

## New

### 3D banner

The picture on the HOME Menu is now a moving 3D scene. The logo turns slowly with the player dancing on one side and the Wise Old Man cheering on the other, and a crowd of familiar characters stands around it: Vannaka, Hans, Sir Tiffy Cashien, Bob from Bob's Axes, Party Pete, Death, a gnome child, a goblin, Bob the Cat and the Evil Chicken. It comes with a new jingle. Only the .cia has it, because the Homebrew Launcher doesn't show banners.

### NPC Highlight

A plugin that draws an outline around characters, so they are easier to find on a small screen. NPCs, enemies (NPCs you can attack) and other players each have their own switch and a choice of ten colours. The outline follows the character's shape as it moves, goes behind walls and trees with it, and can be thin, normal or thick. Like the other plugins it is off until you turn it on from the Plugins page.

### Tile Highlight

A plugin that draws squares on the ground: round the tile you stand on, the one you are walking to, and the tiles of NPCs, enemies and other players. Each has its own switch and a choice of ten colours, and the inside can be empty, lightly shaded or filled. Large monsters get one square round everything they stand on.

You can also mark tiles yourself. Mark Tile is in the list of actions of any tile, and Edit Tile then changes its colour and its inside, or puts up to 16 letters on it. The app remembers up to 1,000 marked tiles and shows the nearest 200. Marks are saved on the SD card, and also work in places that are made anew for each player, such as houses.

### Skills Progress Bars

A plugin that puts a small bar under every skill in the Stats tab, which fills up and goes from red to green as you get closer to the next level. You can choose another colour and how tall the bars are, or show only the bar of the skill you hold or point at. The bars can go on past level 99, and skills are darkened once they reach 200M XP, or level 99 if you prefer. It is adapted from a RuneLite plugin by m0bile btw.

### Tick Metronome

A plugin that shows or sounds every game tick, which is 0.6 seconds, for actions that depend on timing. It follows the updates of the server, so it stays with the game.

- **Visual Metronome:** a small box that flashes between two colours, or a number that counts up to anything from 2 to 24, with its own colour for the last one. It can be on the game, on the menus or on both. Drag it anywhere with the stylus, or hold A on it with the cursor, and turn Draggable off to keep it there. A tap on it starts the count again at 1.
- **Auditory Metronome:** a high tick at every game tick, and a lower tock on every 2nd to 24th. It has its own volume, so it also works with the game's sounds turned off.

The idea comes from two metronome plugins for RuneLite.

### Door Kicker

A plugin that makes your character kick a door as you open it. It is only for show: the door opens as it always does, and other players do not see the kick. Gates and large doors are left alone. It is adapted from a RuneLite plugin by Hydrox.

## Planned

### Old 3DS version

A separate build for the original 3DS and 2DS, which have less memory and a slower processor. It started with [a contribution by Nookitlicious](https://github.com/deathbygin/2009scape-3ds/pull/1). A steady frame rate comes first, so it will have fewer features than the New 3DS version. It has no release date and may not be part of the next version.

Have an idea or found a problem? Press App Feedback on the Settings tab, or post it on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues).

## Already released

- **1.5-beta:** a box with the XP in a skill, action text for the panel on the top screen, scroll bars you can drag, a camera rotation speed slider, card lists for three windows, and fixes for camera speed at a low frame rate, symbols on the in-game keyboard, quick drags in the inventory and slow upper floors with Lamps on
- **1.4-beta:** drag scrolling, tooltips for prayers and attack styles, a cursor speed slider, an FPS limit, a Cancel button that closes windows, and fixes for maps that failed to load, the Magic tab and the Rightpaw tab order
- **1.3.2-beta:** fixes for animations that stopped, missing tiles on the Lumbridge bridge, and the rat pen on Tutorial Island
- **1.3.1-beta:** less stuttering while land loads, land that loads before you reach it, a view distance of 25, and fixes for changed scenery, heads in conversations and flickering ground symbols
- **1.3-beta:** App Feedback, the Status Bar plugin, the app log, smoother performance and the fix for disappearing ground items

See the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).
