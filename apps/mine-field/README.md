# Mine Field (`mine-field`)

A mine-clearing puzzle, by touch or keyboard: dig the safe cells, flag the mines, clear the board. Version **0.1.1**,
category Games, MIT, arm64 and amd64, no network. Needs a screen of at least 640x480 (portrait 480x640 in PDA mode).
[`tests/BOARD-TESTS.md`](tests/BOARD-TESTS.md) records no board test results.

## Screenshots

The eight in `screenshots/` were rendered on a PC by the headless harness.

| | |
| --- | --- |
| ![New game, 640x480](screenshots/01-deck-640x480.png) | ![Board dug open, 800x480](screenshots/02-pi4b-dug-800x480.png) |
| A new board, 640x480 | A board dug open, 800x480 |
| ![Portrait board, 480x800](screenshots/03-portrait-board-480x800.png) | ![Expert in portrait, 480x800](screenshots/04-expert-portrait-480x800.png) |
| Portrait | Expert in portrait |
| ![Hint, 640x480](screenshots/05-hint-640x480.png) | ![Lost game, 640x480](screenshots/06-loss-640x480.png) |
| A hint | A lost game |
| ![Won game, 640x480](screenshots/07-win-640x480.png) | ![Settings, 640x480](screenshots/08-settings-640x480.png) |
| A won game | Settings |

A board screenshot, portrait on a Raspberry Pi 4B (5-inch DSI), a won Beginner board of 7 x 8 cells:

![Mine Field, portrait on the Pi 4B](../../docs/screenshots/mine-field-pi4b-portrait.png)

## Key features

- The board always fits the screen, with no panning or zooming; three levels sized from your display.
- The first dig is always safe; with **Fair boards** on, a board never needs a guess.
- Hints (+10 s, no best time), chording, flag mode, best times and statistics.
- The game in progress is saved and resumed.

## Install

Settings > Apps (category Games). Needs a launcher with full-screen app support.

## How to use

| Do | Touch | Keys |
|---|---|---|
| Dig / flag | tap a hidden cell (the Dig / Flag button picks which) | arrows, then Enter or Space to dig, F to flag |
| The other action | long press (0.4 s) | |
| Open neighbours (chord) | tap an opened number | C, or Enter on a number |
| Switch mode, hint, new game | the buttons | T, H, N |
| Menu | Menu | M or Ctrl+O |
| Back, leave | the header's Esc | Esc |

[All rules, sizes and settings](docs/USER-GUIDE.md).

## Known limits

- No undo, no question-mark marks.
- On a small screen the hardest level is small (the deck: 8 x 7).
- A fair board can take seconds to prepare on a slow board; no ARM timing was measured in the PC tests.

## Links

- [User guide](docs/USER-GUIDE.md), [changes](docs/CHANGELOG.md)
- [Development](docs/DEVELOPMENT.md), [board tests](tests/BOARD-TESTS.md)

## Credits and licences

<!-- branding-allow-begin: credits -->
The engine and the screen are this app's own code (MIT, 2026 OSRdesign), written from scratch from the public idea of a
mine-clearing puzzle: no code, art or text of any other program of its kind; the icon is drawn by `tools/make_icon.py`, no
third-party assets, fonts or images are bundled. The mine layout generator uses the SplitMix64 mixing function (Sebastiano
Vigna, public domain algorithm), implemented from its published description. The binary links the cp0_lvgl runtime of the
CardputerZero launcher by M5Stack (MIT) and LVGL (MIT): see `root/usr/share/doc/mine-field/copyright`. An independent hobby
project, not affiliated with M5Stack.
<!-- branding-allow-end -->
