# Klondike Solitaire (`klondike-solitaire`)

The classic patience game, by touch or keyboard. Version **0.1.2** (published 2026-11-30), category Games, MIT, arm64 and
amd64, no network. Needs a screen of at least 640x480 (portrait 480x640 in PDA mode). The board test of 0.1.2 was OK on
the `ee524a5` build (owner, 2026-11-29); the published `a19b03ee` packages have no recorded board test.

## Screenshots

Rendered on a PC by the headless harness, **not photographs of a panel**.

| | |
|---|---|
| ![Fresh deal](screenshots/01-fresh-deal-640x480.png) | ![Draw 3](screenshots/02-draw3-midgame-640x480.png) |
| A fresh deal, 640x480 | Draw 3, four-colour deck, blue felt |
| ![Portrait](screenshots/03-portrait-midgame-480x800.png) | ![Win cascade](screenshots/04-win-cascade-640x480.png) |
| Portrait, 480x800 | The win cascade |
| ![Settings](screenshots/05-settings-640x480.png) | ![Statistics](screenshots/06-statistics-640x480.png) |
| Settings | Statistics |
| ![Menu](screenshots/07-menu-640x480.png) | ![Left-handed](screenshots/08-left-handed-640x480.png) |
| The menu | Left-handed |

## Key features

- Draw one or three; unlimited, three or one passes; Standard, Vegas or no scoring; optional timer.
- Unlimited undo and redo, hints, optional automatic safe moves, auto-finish, a warning when no useful move is left.
- Numbered deals, the same on every board, and winnable deals proven by a built-in solver.
- Statistics per variation; the game in progress is saved and resumed.
- Portrait and left-handed layouts, four-colour deck, three felts, two card backs.

## Install

Settings > Apps (category Games). Needs a launcher with full-screen app support; Copy, Cut and Paste in the deal number
field need launcher 0.10.12 or later.

## How to use

| Do | Touch | Keys |
|---|---|---|
| Draw | tap the stock | cursor on the stock, Enter or Space |
| Move cards | drag, or tap a card then the destination | arrows; Enter to pick up and to put down |
| Send to a foundation | double-tap | Enter on the picked card |
| Undo, redo, hint | Undo, Redo, Hint | U, R, H |
| New game, auto-finish | Menu, Auto | N, A |
| Menu | Menu | M or Ctrl+O |
| Back; leave (the game is saved) | the header's Esc | Esc |

[Rules, settings and scoring](docs/USER-GUIDE.md).

## Known limits

- Touch feel, drag smoothness, the cascade's frame rate and the solver's times were checked by hand on a Pi 4B only; they
  are not measured on a Pi 3A+ or Zero 2 W.
- The hint knows the order of the stock; it never looks at face-down cards. [Details](docs/USER-GUIDE.md#known-limits).

## Links

- [User guide](docs/USER-GUIDE.md), [changes](docs/CHANGELOG.md)
- [Development](docs/DEVELOPMENT.md), [decisions](docs/decisions.md), [board tests](tests/BOARD-TESTS.md)

## Credits and licences

<!-- branding-allow-begin: credits -->
The engine is this app's own code, written from scratch from the public rules of Klondike (MIT, 2026 OSRdesign); it
contains no code of other solitaire programs and no artwork of any other game. The card art (faces, backs, suit pips, the
cascade's cards, the icon) is original, drawn by the app's own code and `tools/make_icon.py`: no third-party assets, no
fonts or images are bundled. The deal generator uses the SplitMix64
mixing function (Sebastiano Vigna, public domain algorithm), implemented from its published description. The binary
links the cp0_lvgl runtime of the CardputerZero launcher by M5Stack (MIT) and LVGL (MIT): see
`root/usr/share/doc/klondike-solitaire/copyright`. An independent hobby project, not affiliated with M5Stack.
<!-- branding-allow-end -->
