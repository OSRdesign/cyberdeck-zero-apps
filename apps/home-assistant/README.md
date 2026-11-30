# Home Assistant (`home-assistant`)

Version 0.3.1, category Home (arm64, amd64). A client of your own Home Assistant server on the local network: sign in by
scanning a QR code with your phone, then use your stored dashboard and a dashboard of tiles. It needs a screen of at
least **480x320** (portrait 480x640 in PDA mode) and `libcurl4t64` with WebSocket support (curl 8.11 or newer); Copy,
Cut and Paste in the server field need launcher **0.10.12 or later**. **Never board tested**, and tested against a
simulated server only. Not affiliated with or endorsed by the Home Assistant project.

## Screenshots

Renders of the PC harness with invented data.

| | |
|---|---|
| ![Connect](screenshots/01-connect-640x480.png) Sign in by QR code, 640x480 | ![Dashboard](screenshots/12-dash-640x480.png) Your stored dashboard, 640x480 |
| ![Favourites](screenshots/02-home-640x480.png) Favourite tiles, 640x480 | ![Light page](screenshots/04-light-640x480.png) A light's page |
| ![Wide dashboard](screenshots/14-dash-1280x800.png) Dashboard, 1280x800 | ![Small panel](screenshots/10-panel-480x320.png) Tiles on a 480x320 panel |

## Key features

* Your stored dashboard drawn natively (entities, sensor and weather-forecast cards), then Favourites, one tab per area
  and All.
* Switch lights and switches, run scenes and scripts, dim a light; locks and garage covers ask for confirmation.
* Keeps the last layout for a start without a connection. Local network only: no cloud.

## Install

**Settings > Apps**, from this repository's source ([how](../../README.md#install-apps-from-this-repository-on-a-deck)).
On the server, create a user without administrator rights for the deck
([steps](docs/USER-GUIDE.md#on-the-home-assistant-side)).

## How to use

### Keys and touch

On the dashboard (study 053 section 8.2):

| Action | Touch | Keys |
|---|---|---|
| Move between tiles | drag to scroll | arrows: a 2-D focus (Up / Down by row, Left / Right by column; Down from a dimmable light goes into its slider row, Up from a slider back to its light; Home / End) |
| The tile's action (toggle, run, ask for a lock) | tap the icon | Enter |
| The tile's page | tap the name or the state word | Ctrl+O |
| Brightness | drag the slider row, or tap left / right of its knob (10 %) | Left / Right on the slider row (10 %) |
| Switch view | tap a tab; a sideways swipe on the tiles (a convenience) | Page Up / Page Down anywhere; Up from the first row to the tab bar, then Left / Right |
| Quit | the header's Esc | Esc |

The focus (the launcher's highlight colour as the tile's ground, and an outline in the launcher's selection blue) shows
from the first key press, which only shows it; a tap hides it again, so a touch-only board (the Pi 3A+) never shows a
focus. In the All tab the list takes Up / Down / Home / End / Enter / Right as in 0.1.0 (Page Up / Down switch views
there too; Up from the first item reaches the tab bar). Settings shows "Tile action: Enter" and "Tile page: Ctrl+O".

On the other pages (0.1.0):

| Action | Touch | Keys |
|---|---|---|
| Move | tap a row (it highlights), drag to scroll | Up, Down, Home, End, Page Up, Page Down |
| Act on a row | tap the highlighted row (on its name) | Enter |
| Entity page of a row | tap the highlighted row on its value side | Right |
| Brightness (entity page) | tap the highlighted slider row left or right of the knob (10 %) | Left / Right (10 %) |
| Filter a room | | type letters; Backspace |
| Confirm / cancel | Yes / Cancel | Enter / Esc |
| Back, quit at the dashboard or Connect | the header's Esc | Esc (Left in a list) |

The app takes every key itself (the toolkit's keypad path is intercepted, as Mesh Hop does), so that letters typed into a
room's filter never move the list; outside a room the navigation letters work as in the other apps.

## Known limits

* Never tested against a real Home Assistant or on a board.
* Only the `entities`, `sensor` and `weather-forecast` cards are drawn; no climate control, media players, cameras or
  discovery.
* A self-signed https certificate is refused.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits-phase-1).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

- The app: MIT, 2026 OSRdesign.
- [QR Code generator library](https://www.nayuki.io/page/qr-code-generator-library) by Project Nayuki, C++ version 1.8.0, MIT,
  vendored unchanged in `src/core/qrcodegen.{cpp,hpp}` (its notice is in the files and in the package's copyright file).
- [Material Design Icons](https://pictogrammers.com/library/mdi/) 7.4.47 by Pictogrammers, Apache-2.0: the webfont
  `materialdesignicons-webfont.ttf` shipped unchanged (npm `@mdi/font`) and `mdi-names.bin` generated from `@mdi/svg`'s
  `meta.json` by `tools/make_mdi.py` (which checks both npm tarballs against their pinned sha512); the licence text is
  `/usr/share/doc/home-assistant/LICENSE.mdi`. The tiles' look follows Home Assistant's tile card as its documentation and
  the study describe it (facts: the Material colour values of its state colours, its dark surface colours); no code, CSS,
  SVG or icon table of Home Assistant's frontend (Apache-2.0) is used. No Home Assistant logo. 0.3.0's dashboard reads the
  cards' configuration keys as Home Assistant's dashboard documentation describes them and draws them its own way; the
  weather conditions' icon names are Material Design Icons names.
<!-- branding-allow-begin: credits -->
- The LVGL based `cp0_lvgl` runtime of the CyberdeckZero Launcher (derived from the MIT-licensed launcher of M5Stack Technology
  CO LTD) and LVGL (MIT), linked into the binary.
<!-- branding-allow-end -->
- libcurl (curl licence) is not shipped: the system's `libcurl.so.4` is opened at run time.
- Home Assistant's APIs as documented on contributors.home-assistant.io and read in its core sources (study 052 and its spike);
  the JSON reader is adapted from Mine Field's (same repository).
