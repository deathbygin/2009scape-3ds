# 2009scape 3DS

#### [Check out all of my projects here!](https://dbgdungeon.com)

I post public progress screenshots of this project on my [Ko-Fi Page](https://ko-fi.com/deathbygin).

This is a work in progress, shared so people can follow along. **It is not ready to play yet.** There are no releases so far, and it has only been tested against a private local server so far.

A native client for [2009scape](https://2009scape.org) on the New Nintendo 3DS, written in C with libctru and citro3d with AI assistance. Based on revision 530, the version 2009scape is built on.

Disclaimer: This project is created with AI assistance. Use it at your own risk and do not share this code anywhere that AI-generated code is not allowed.

<p align="center">
  <a href="docs/screenshot.jpg"><img src="docs/screenshot.jpg" width="480" alt="2009scape 3DS running on a New 3DS XL: the game outside Lumbridge Castle on the top screen and the skills tab on the bottom screen"></a>
</p>

## Status

**Working on real hardware:** the 3D world, walking, objects and doors, NPCs and other players with animation, chat heads and dialogue, hit splats, ground items, and logging in and out. These interface tabs work too: inventory, worn equipment, skills and skill guides, quests and the quest journal, combat, prayer, emotes, music, all three spellbooks, options, friends, ignore and chat. So do the bank, shops and the on-screen keyboard.

**Built:** textures on the ground, scenery, people and items, including lava that moves, water you can see the bottom of, with its rocks, weeds and wrecks and light playing over it, fog, sky and light that change by region, lamps and fires that light what is around them and flicker, scenery and creatures that fade, snow over the view, shadows of scenery and people, hitpoints and prayer always in sight, a camera that tilts, follows softly and rises beside hills, making an account and choosing a world from the login screen, the title screen's fires, the original's login messages, the bank PIN's moving buttons, team capes, clan war requests, looping music, walking and turning at the original's exact pace, dragons, spiders and other broad creatures that lean with the ground, crowns by staff names, notes when friends log in or out, split private chat, click crosses, coloured menus, a list of everyone who shares a tile, scenery and people that change with the server's variables (farming patches, trapdoors), the Wilderness level, tabs that follow the server and flash when it points at them, pages made for touch for the graphics, audio and house options, equipment stats and items kept on death, smooth animation between frames for the nearest people and scenery, being carried along by the game (agility and similar), chat filters, Report Abuse, coloured and moving chat (`red:`, `wave:` and so on), a compass that turns the view north, logging out after five idle minutes, figures that move on every screen, music, jingles, sound effects and area sounds with the original volume and mono/stereo options, minimap symbols, dots and floors, the world map, quick chat, clan chat setup, the countdown to a server restart, item sets, guide prices, the collection box, the sawmill and bolt enchanting, scores, timers, fades and darkness shown over the game, arrows that point things out in the world and on the map, cutscene cameras, roofs and upper floors that open up when you walk indoors, moving scenery such as fires and flags, autocasting, run energy and weight, skulls and prayer icons, picking a lost connection back up, bank tabs and bank search, friendly and staked duels, the Achievement Diary, spell effects and projectiles such as arrows, smithing, crafting, tanning and the Grand Exchange on pages made for touch, books that show a page at a time and letters that fit the screen (turn pages with the arrows, a swipe or the D-pad), menus and buttons in the game's own stone, parchment and icons, an update log before you press Play, shops for clothes, hair and gravestones, warnings, reward shops, building in a house, combination locks and the bank PIN on pages with large buttons that scroll with the stylus or the D-pad, maps that fill the screen with readable names, character creation, deposit boxes, slayer rewards, the party room chest and other seldom-seen windows made for touch too, and any screen without a page of its own drawn as the original lays it out (all of it at first, or larger with a button: then drag to move around it, tap for the first option, hold for them all), private areas such as player-owned houses and the Fight Caves, trading, clan chat, the Summoning tab with familiar storage and pouch making, make-X screens such as fletching and smelting, and random events like the Quiz Master and the pillory.

**Known problem:** on real hardware the graphics can occasionally break up during play, and closing the app afterwards can leave the HOME Menu / Homebrew Menu garbled until the console is restarted.

**Left out:** the extra textures of the original's high-detail mode, which cover most scenery there and need more memory than the 3DS has. Here most scenery has its plain colours, as in the original's standard mode.

## Requirements

- A New Nintendo 3DS, New 3DS XL or New 2DS XL with CFW. Does not work on O3DS.
- Your own copy of the game data (see Setting up). None of the game's files or artwork are included here.

## Setting up

The client reads the game data from the SD card:

```
sdmc:/3ds/rs3ds/cache/       the revision 530 cache (main_file_cache.dat2 and .idx files)
sdmc:/3ds/rs3ds/xteas.json   map keys
sdmc:/3ds/rs3ds/server.txt   optional: server address, then port and username (play.2009scape.org without it)
sdmc:/3ds/dspfirm.cdc        needed for sound: run the DSP1 homebrew once to make it
```

The cache and `xteas.json` come with the [2009scape server](https://gitlab.com/2009scape/2009scape) (`Server/data/cache` and `Server/data/configs/xteas.json`). A `server.txt` might read `192.168.1.10 43595 myname`.

After installing or updating the `.cia`, restart the console once before opening the game. Without that the 3DS can give it too little memory, and the game then asks for the restart itself.

The first start takes a little longer, because the textures are drawn from the cache and saved as `sdmc:/3ds/rs3ds/textures.bin` (3 MB). It is safe to delete, and is made again at the next start.

When you log in, the game files are compared with the server's, and the few that differ are replaced on the SD card, as the original client does.

## Controls

The stylus controls the bottom screen. A cursor controls the top screen. The game is on one screen and the interface is on the other, and select swaps them, allowing either control scheme to be used for either screen at anytime. A tap, or A with the cursor, does the first thing on the list, and holding, or Y, opens the whole list in a small box. Bag items can be dragged with the stylus, or with the cursor while A is held. While the game is on the top screen, the top left corner says what A would do under the cursor. 

L and R zoom out and in, as does the D-pad down/up. The C-stick or the D-pad left/right turn the view, and C-stick up/down tilts it. With a book open, the D-pad left/right turns its pages instead. On a page that scrolls, the D-pad up/down moves it. Start asks whether to quit. Tutorial hints fold down to a tab at the foot of the game: tap it, or press A with the cursor on it.

Combat styles say which experience they give. After Tutorial Island the server shows its rules until a command is typed: a Chat button in the middle of the game opens the keyboard for it.

The Controls button on the Map tab lists all of this in the game.

## Disclaimer

This is an unofficial fan project, not made by or connected with Jagex or the 2009scape team.
