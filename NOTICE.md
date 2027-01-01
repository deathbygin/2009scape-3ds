# Where this code comes from

2009scape 3DS is free software under the GNU Affero General Public License, version 3. The full text is in [LICENSE](LICENSE). It comes without any warranty.

Copyright (C) 2026 deathbygin, and the authors of the work it is based on, listed below.

## Based on 2009scape

| Original | Licence | What is used here |
| --- | --- | --- |
| [rt4-client](https://gitlab.com/2009scape/rt4-client), the 2009scape client for PC | AGPL-3.0 | Much of `core/` and `app/source/` was translated from Java to C, and changed for the New Nintendo 3DS |
| [2009scape](https://gitlab.com/2009scape/2009scape), the server | AGPL-3.0 | Some tables were copied, such as clue scroll levels, Slayer tasks and the keys of the map files |
| [client-plugins](https://gitlab.com/2009scape/tools/client-plugins) | AGPL-3.0 | The plugins below were rewritten in C, and changed for small screens and touch |

These changes were made between November 2026 and January 2027. The history of this repository shows each one.

## Plugins

| Here | Original | By |
| --- | --- | --- |
| Slayer Tracker | SlayerTrackerPlugin | Ceikry, Greg |
| XP Drops, Total XP | XPDropPlugin | Ceikry |
| XP Globes | XPGlobesPlugin | Pyrethus |
| Clue Levels | IdentifyClueScrolls | bushtail |
| Valuable Items, Attack First | MiniMenuQOL | Ceikry |
| Inventory Value | ValUAdd | bushtail |
| Drop Button | BetterShiftDrop | bushtail |
| Quick Reply | TabReply | Ceikry |
| Ground Items | GroundItems | downthecrop, with thanks to Chisato for the original skeleton |
| Player Names | Craftify | bushtail |

The Status Bar, NPC Highlight and Tile Highlight plugins were made for this app and are not based on another plugin. Tick Metronome was made for this app too, without code from another plugin. Its idea comes from [Metronome](https://github.com/runelite/runelite/wiki/Metronome), which is part of RuneLite, and [Visual Metronome](https://github.com/vincent0955/Visual-metronome) by vincent0955.

Skills Progress Bars and Door Kicker are based on plugins for RuneLite instead, and were also rewritten in C and changed for small screens and touch:

| Here | Original | By | Licence |
| --- | --- | --- | --- |
| Skills Progress Bars | [Skills Tab Progress Bars](https://github.com/m0bilebtw/skills-tab-progress-bars) | m0bile btw, with a rewrite by Enriath | [BSD-2-Clause](licenses/skills-tab-progress-bars.txt). Copyright (c) 2020, m0bilebtw |
| Door Kicker | [Door Kicker](https://github.com/Enriath/external-plugins/tree/door-kicker) | Hydrox | [BSD-2-Clause](licenses/door-kicker.txt). Copyright (c) 2020, Hydrox |

## Libraries in the finished app

| Library | Licence |
| --- | --- |
| [libctru](https://github.com/devkitPro/libctru) and [citro3d](https://github.com/devkitPro/citro3d) | zlib |
| [zlib](https://zlib.net) | zlib |
| [curl](https://curl.se) | [curl](licenses/curl.txt). Copyright (c) 1996 - 2023, Daniel Stenberg and many contributors |
| [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) | [Apache-2.0](licenses/mbedtls.txt). Copyright The Mbed TLS Contributors |

## Not covered by this licence

The game's art, music, text and other data belong to their owners. They are not in this repository: the app downloads them from the 2009scape project. The pictures in `docs/` show some of that art.
