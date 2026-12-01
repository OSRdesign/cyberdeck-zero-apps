# Deck Atlas (`deck-atlas`)

Version 0.2.1, category Tools (arm64, amd64). An offline map viewer, by touch or keyboard: import your own maps and pan
and zoom without a network, optionally with online tile sources and a USB GPS receiver. It needs a screen of at least
**480x320** (portrait 320x480 in PDA mode); pasting an API key needs launcher **0.10.12 or later**. Board test OK on
the `ee524a5` build (owner, 2026-11-29); the published `a19b03ee` packages have no recorded board test.

## Screenshots

Board captures where said; the others are PC renders.

| | |
|---|---|
| ![Map](screenshots/01-map-800x480-pi4b.png) Map, Pi 4B, 800x480 (board) | ![Portrait map](screenshots/02-map-480x800-pi3a.png) Map with the GPS chip, Pi 3A+, 480x800 (board) |
| ![Sources](screenshots/03-sources-480x800-pi3a.png) Sources, Pi 3A+ (board) | ![GPS sky](screenshots/05-gps-sky-480x800-pi3a.png) GPS sky plot, Pi 3A+ (board) |
| ![GPS chip states](screenshots/07-gps-chip-states.png) GPS chip states (render) | ![Source terms](screenshots/08-terms-640x480.png) Terms of an online source (render) |
| ![GPS status](screenshots/10-gps-status-480x800.png) GPS status, 480x800 (render, invented position) | |

## Key features

* Import **MBTiles**, **PMTiles** (raster) or a `z/x/y` tile folder from the SD card or a USB stick.
* Three online sources, all **off** by default: OpenTopoMap, and Thunderforest and Geoapify with your own free key.
  Viewed tiles are cached; offline mode stops every request.
* **GPS** (off by default, listen-only): position dot, follow mode, status page, `position.state` for other apps. The
  position never leaves the deck.

## Install

**Settings > Apps** (category Tools), from this repository's source
([how](../../README.md#install-apps-from-this-repository-on-a-deck)). For a GPS receiver add your user to `dialout`.

## How to use

Three tabs: **Map**, **Sources**, **Settings**.

### Keys and touch

| Function | Keys | Touch |
| --- | --- | --- |
| Switch tabs | Tab, Shift+Tab | the tab strip |
| Follow the GPS position (GPS on) | G (on / off), Home (on, recentre) | the crosshair button under the zoom buttons |
| GPS status page (GPS on) | S | the dish chip at the top left; Settings > GPS receiver > Status (also with GPS Off) |
| Scroll the GPS status page | Up / Down, Home / End | drag |
| Pan | arrows (Shift: half a view); the deck's F / X / Z / C aliases | drag |
| Zoom in / out | + (=, keypad +) or Page Up / - (keypad -) or Page Down | the + / - buttons, a double tap (in) |
| Move in a list, open, act | Up / Down, Enter or Right | a tap selects a row, a tap on the selected row acts |
| A choice (Units, scale, cache, offline) | Enter on its row: the next value | a tap on the selected row |
| Switch an online source | Enter on its row | a tap on the selected row |
| Back (a page, a dialog) | Esc or Left | the header's Esc, Cancel |
| Leave | Esc at a tab (hold Esc 3 s: the launcher's watchdog) | the header's Esc at a tab |
| Type a key | the keyboard; Enter saves; Ctrl+V pastes ([the field](docs/USER-GUIDE.md#the-api-key-field)) | the on-screen keyboard (only without a keyboard, the shared rule), Save key |

Every list row carries its marker (the launcher's row rule): a chevron on rows that open a page or change a value,
a dot on rows that act (Show on map, Remove, Import this tile folder, an archive, Clear saved tiles; blue while the
clearing runs), none on information rows.

## Known limits

* Raster tiles only; one source on the map at a time; no places, tracks or area download yet.
* Street labels are small on the 640x480 deck; keep the display scale on Auto.
* The GPS and `position.state` work only while the app is in front.
* You are responsible for the terms of the maps you import and of the online sources.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Test fixtures](tests/fixtures/README.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

- Deck Atlas: MIT, 2026 OSRdesign.
- The map engine of the CyberdeckZero Launcher's toolkit `cp0_lvgl` (projection, MBTiles / PMTiles readers, the shared
  store, the online sources, the map widget; MIT), compiled into the binary.
- stb_image 2.30 by Sean Barrett (public domain or MIT), inside the engine.
- SQLite (public domain) and libcurl (the curl licence, MIT-style): system libraries the engine loads at run time when
  installed; not shipped.
- LVGL (MIT), linked; the Montserrat font (SIL OFL 1.1), read from the launcher.
- Map data and styles shown in the app and credited on the map: map data © OpenStreetMap contributors (ODbL);
  OpenTopoMap style (CC-BY-SA, SRTM elevation); Maps © Thunderforest; Powered by Geoapify, © OpenMapTiles. Imported
  maps are the user's own, under their own terms.
- The test tiles in `tests/fixtures/tiles` are synthetic, generated at build time (six tiles, never packaged, not in the
  repository): see [`tests/fixtures/README.md`](tests/fixtures/README.md). No real map tile is kept in this repository.

<!-- branding-allow-begin: credits the upstream runtime the binary links -->
The binary links the cp0_lvgl runtime of the CardputerZero launcher by M5Stack (MIT); the full notices are in
`/usr/share/doc/deck-atlas/copyright`.
<!-- branding-allow-end -->
