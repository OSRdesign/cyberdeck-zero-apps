# Net Walk (`net-walk`)

A network-wiring puzzle, by touch or keyboard: turn the tiles until the server's power reaches every computer. Version
**0.1.0** (published 2026-11-01), category Games, MIT, arm64 and amd64, no network. Needs a screen of at least 480x320
(portrait 480x640 in PDA mode). [`tests/BOARD-TESTS.md`](tests/BOARD-TESTS.md) records no board test results.

## Screenshots

The eight in `screenshots/` were rendered on a PC by the headless harness.

| | |
| --- | --- |
| ![New board, 480x320](screenshots/01-deck-480x320.png) | ![Game in progress, 640x480](screenshots/02-powered-640x480.png) |
| A new board, 480x320 | A game in progress, three tiles locked |
| ![Won, 800x480](screenshots/03-win-800x480.png) | ![Size, 480x320](screenshots/04-size-480x320.png) |
| A won board | The Size window |
| ![Scores, 640x480](screenshots/05-scores-640x480.png) | ![Expert wrap, 1024x600](screenshots/06-expert-1024x600.png) |
| Scores | Expert with wrap, 1024x600 |
| ![Portrait, 480x800](screenshots/07-portrait-480x800.png) | ![Portrait win, 480x640](screenshots/08-portrait-win-480x640.png) |
| Portrait | A win in portrait |

## Key features

- Four sizes: 5x5, 7x7, 9x9, and a 9x9 board whose edges wrap.
- Power flows live; any valid wiring wins.
- Lock a tile you are sure of; best moves and best time are kept per size.
- A Palm OS 4 colour look, scaled in whole steps for crisp edges.

## Install

Settings > Apps (category Games).

## How to use

| Do | Touch | Keys |
|---|---|---|
| Turn clockwise | tap the tile | arrows move the ring; Enter or Space |
| Turn counter-clockwise | press 0.35 s or more, then let go | C |
| Lock / unlock | hold 0.6 s | L |
| New game | New game | N |
| Size, Scores | the buttons | |
| Close a window; leave | OK / Cancel; the header's Esc | Esc |

[Rules and controls](docs/USER-GUIDE.md).

## Known limits

- No sound and no hint button.
- A game in progress is not saved; New game starts at once without asking.
- Right and middle mouse buttons are not bound.
- At 480x320 a 9 x 9 tile is 28 px.

## Links

- [User guide](docs/USER-GUIDE.md), [changes](docs/CHANGELOG.md)
- [Development](docs/DEVELOPMENT.md), [board tests](tests/BOARD-TESTS.md)

## Credits and licences

<!-- branding-allow-begin: credits -->
The game and the screen are this app's own code (MIT, 2026 OSRdesign), written from scratch from the public idea of a
network-wiring puzzle: no code, art, names or text of any other program of its kind; the icon is drawn by `tools/make_icon.py`;
no font file or image is bundled (the bold bitmap glyphs are the app's own, in `src/core/pixfont.cpp`). The generator uses the
SplitMix64 mixing function (Sebastiano Vigna, public domain algorithm), implemented from its published description. The binary links
the cp0_lvgl runtime of the CardputerZero launcher by M5Stack (MIT) and LVGL (MIT): see
`root/usr/share/doc/net-walk/copyright`. An independent hobby project, not affiliated with M5Stack.
<!-- branding-allow-end -->
