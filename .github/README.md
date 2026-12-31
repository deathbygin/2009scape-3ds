# Planned changes

This page lists the changes being prepared for the version after 1.4-beta. They are not in a release yet, and anything here can still change. For the app itself, how to install it and the current version, go to the [main page](https://github.com/deathbygin/2009scape-3ds/tree/main).

| Change | Kind | Status |
| --- | --- | --- |
| [Camera rotation speed](#camera-rotation-speed) | New setting | Finished and tried on a New 3DS XL |
| [Symbols on the in-game keyboard](#symbols-on-the-in-game-keyboard) | Bug fix | Finished and tried on a New 3DS XL |
| [Camera speed at a low frame rate](#camera-speed-at-a-low-frame-rate) | Bug fix | Finished and tried on a New 3DS XL |
| [Quick drags in the inventory](#quick-drags-in-the-inventory) | Bug fix | Finished and tried on a New 3DS XL |
| [Old 3DS version](#old-3ds-version) | Separate build | In progress, no date |

## New

### Camera rotation speed

A slider on the Controls page, under Cursor speed, sets how fast the buttons and the C-stick turn and tilt the camera, from 10% to 200%.

## Bug fixes

### Symbols on the in-game keyboard

The keyboard for chat and other in-game typing locked its accents, Symbol and Mobile tabs. On some consoles its first tab has no colon, so those players could not type `::confirmrules` after Tutorial Island and could not go on. All the tabs now work, as they already did on the login page.

### Camera speed at a low frame rate

Turning, tilting and zooming the camera with the buttons or the C-stick went a fixed step each frame, so the camera was very slow with a low FPS limit. It now moves at the same speed at any frame rate.

### Quick drags in the inventory

An item dragged quickly with the stylus could land in the wrong slot or not move at all, unless the stylus rested on the new slot before lifting. It now lands where the stylus lifts.

## Planned

### Old 3DS version

A separate build for the original 3DS and 2DS, which have less memory and a slower processor. It started with [a contribution by Nookitlicious](https://github.com/deathbygin/2009scape-3ds/pull/1). A steady frame rate comes first, so it will have fewer features than the New 3DS version. It has no release date and may not be part of the next version.

Have an idea or found a problem? Press App Feedback on the Settings tab, or post it on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues).

## Already released

- **1.4-beta:** drag scrolling, tooltips for prayers and attack styles, a cursor speed slider, an FPS limit, a Cancel button that closes windows, and fixes for maps that failed to load, the Magic tab and the Rightpaw tab order
- **1.3.2-beta:** fixes for animations that stopped, missing tiles on the Lumbridge bridge, and the rat pen on Tutorial Island
- **1.3.1-beta:** less stuttering while land loads, land that loads before you reach it, a view distance of 25, and fixes for changed scenery, heads in conversations and flickering ground symbols
- **1.3-beta:** App Feedback, the Status Bar plugin, the app log, smoother performance and the fix for disappearing ground items

See the [Releases page](https://github.com/deathbygin/2009scape-3ds/releases).
