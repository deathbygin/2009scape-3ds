# Planned changes

This branch holds the changes being prepared for versions after 1.2-beta. They are not in a release yet, and anything here can still change. For the app itself, how to install it and the current version, go to the [main page](https://github.com/deathbygin/2009scape-3ds/tree/main).

| Change | Kind | Status |
| --- | --- | --- |
| [App Feedback](#app-feedback) | New feature | Finished, not yet tested on a real 3DS |
| [App log](#app-log) | New feature | Finished, not yet tested on a real 3DS |
| [Smoother performance](#smoother-performance) | Improvement | Built and timed on a New 3DS XL |
| [Ground items disappearing](#ground-items-disappearing) | Bug fix | Finished, not yet tested on a real 3DS |
| [Old 3DS version](#old-3ds-version) | Separate build | In progress, no date |

## New features

### App Feedback

Report a problem or ask for a feature from inside the app, without a GitHub account. The button is on the Settings tab. What you send is posted on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues), marked as an issue or a request, and the app shows its number so you can follow it.

It is only for the 3DS app, not for the 2009scape server.

<table align="center">
  <tr>
    <td align="center"><img src="../docs/feedback-settings.png" width="320" alt="The Settings tab with the new App Feedback button"></td>
    <td align="center"><img src="../docs/feedback-intro.png" width="320" alt="The first page, which explains what the form is for"></td>
  </tr>
  <tr>
    <td align="center">The new button on the Settings tab</td>
    <td align="center">What the form is for</td>
  </tr>
  <tr>
    <td align="center"><img src="../docs/feedback-issue.png" width="320" alt="The form for reporting an issue, filled in"></td>
    <td align="center"><img src="../docs/feedback-request.png" width="320" alt="The form for requesting a feature, filled in"></td>
  </tr>
  <tr>
    <td align="center">Reporting an issue</td>
    <td align="center">Requesting a feature</td>
  </tr>
  <tr>
    <td align="center"><img src="../docs/feedback-review.png" width="320" alt="A last look at the report before it is sent"></td>
    <td align="center"><img src="../docs/feedback-sent.png" width="320" alt="The page after sending, with the number of the issue"></td>
  </tr>
  <tr>
    <td align="center">A last look before sending</td>
    <td align="center">Sent, with a number to follow</td>
  </tr>
</table>

<p align="center"><sub>The reports in these pictures are made-up examples.</sub></p>

- The app version and console model are sent along. Issues also include the app log, unless you turn that off.
- To prevent spam, you can send something every 10 minutes, and up to 5 times a day.
- If sending fails, what you typed is kept until you close the app.

### App log

The app now keeps a short log on the SD card, which makes crashes and lost connections easier to track down. `3ds/rs3ds/log.txt` is from the last time you opened the app, and `log_before.txt` is from the time before that. It never has your name, password or chat, or the address of a private server.

```text
0:00:00 2009scape 3DS 1.2-beta (cia) on a New 3DS XL, kernel 2.58
0:00:04 memory at the start: heap 8693 of 57344 KB, gpu 135 KB free
0:00:16 map 402,402: built, 9643 ms, 23.9 MB, heap 30122 KB
0:00:36 feedback: sent, curl 0, status 200
0:00:44 by the player: closed as it should
```

## Improvements

### Smoother performance

The app used to draw a lot of scenery that was just out of view. Now it leaves out much more of it, and prepares part of the next picture while the graphics chip is still busy with the last one. The game looks the same: 216 camera views were compared, and every pixel matched.

Frames per second in Lumbridge, on a New 3DS XL:

| View distance | Before | After |
| --- | --- | --- |
| 15 | 51 | 59 |
| 20 | 39 | 51 |
| 25 | 31 | 43 |
| 28 | 29 | 41 |

These are from a benchmark that turns the camera around, without players, NPCs or menus, so the game itself runs somewhat slower. Places that already ran close to 60 frames per second gain little.

## Bug fixes

### Ground items disappearing

Items on the ground could vanish as you walked towards them, such as the ones in the Lumbridge kitchen, monster drops, or your own items after a death. They were still there on the server, but the app forgot them whenever it loaded the next part of the map. Now it keeps them. Reported in [issue 3](https://github.com/deathbygin/2009scape-3ds/issues/3).

The Lumbridge kitchen after walking away and back, with the bowl and jug on the table:

| Before | After |
| --- | --- |
| <img src="../docs/ground-items-before.png" width="400" alt="The kitchen table with nothing on it"> | <img src="../docs/ground-items-after.png" width="400" alt="The kitchen table with a bowl and a jug on it"> |

## Planned

### Old 3DS version

A separate build for the original 3DS and 2DS, which have less memory and a slower processor. It started with [a contribution by Nookitlicious](https://github.com/deathbygin/2009scape-3ds/pull/1). A steady frame rate comes first, so it will have fewer features than the New 3DS version. It has no release date and may not be part of the next version.

## Before the release

- [x] App Feedback works from the app to the Issues page, tested in an emulator
- [ ] Test on a real New 3DS
- [ ] Version number and in-app update log

Have an idea or found a problem? Post it on the [Issues page](https://github.com/deathbygin/2009scape-3ds/issues).
