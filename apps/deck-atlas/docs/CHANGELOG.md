# Deck Atlas: changes and status history

Back to the [app page](../README.md).

## Changes

- **0.4.1** (2026-12-07): **published**, the code is that of 0.4.1~draft.1. Rename selects the old name, like Add place: typing replaces it; Backspace clears it; Left, Right, Home and End deselect and move the cursor; Enter saves, Esc cancels, an empty name is still refused ("A name is needed."). Scenes `places-rename-select`, `places-rename-select-keys`, `places-rename-select-long` (a 63 character name that overflows the field), `places-rename-select-cjk` (a long CJK name) and `places-rename-select-tap` (a tap on the field while the name is selected: the selection stays, typing replaces it), each at all three scene groups (156 Places scenes in all, 52 per group); the `places-rename` scene now types a whole new name. **Not tested on a board (0.4.1):** Rename select-all with a real finger on touch (the harness tap keeps the selection); the 0.4.1 Rename keyboard steps were tried on seveninch with a keyboard only (6 steps PASS on 0.4.1~draft.1, same code). Not tested from 0.4.0: the P3 touch steps (the 3 s hold, the Menu button, the taps), a real export to a USB stick, a 2000-place stress test, a damaged `places.gpx` on a board, Alt+Tab, and the portrait boards.
- **0.4.0** (2026-12-07): **Places**, published. The code is that of 0.4.0~draft.8 (named spots with pins on the map, the Places list, a page per place, Edit position, GPX import with a preview and export, the 3 s hold, the Menu button); only the version and the docs changed, the draft flag is gone, and three Places renders joined the Store pictures (11 to 13). **Not tested on a board:** the P3 touch steps (hold 3 s, the Menu button, the taps), a real export to a USB stick, a 2000-place stress test, a damaged `places.gpx` on a board, Alt+Tab, the keyboard focus ring (checked only in headless scenes), and the portrait boards.
- **0.4.0~draft.8** (2026-12-06, still a draft): the keyboard focus ring is the accent blue of the text field (owner ruling), on Edit position and in the delete dialog; it is drawn inside the button so nothing clips it; with the on-screen keyboard up the page keeps a gap under the header.
- **0.4.0~draft.7** (2026-12-06, still a draft): board retest fix. Edit position's four buttons are reachable by keyboard: a ring walks Use map centre, Use my position, the field, Cancel and Save (Tab / Shift+Tab, Up / Down, Left / Right); Enter acts. The Places list's Add button has a key (Ctrl+N).
- **0.4.0~draft.6** (2026-12-06, still a draft): the delete dialog's keys ignore Ctrl, Alt and Logo combinations (Alt+Tab stays the launcher's); touch scenes for the delete dialog; the reading of the owner's key ruling recorded.
- **0.4.0~draft.5** (2026-12-06, still a draft): the findings of the board test T10 on seveninch. The delete dialog by key (Tab / Right / Down to Delete, Enter confirms, Enter alone cancels); an edited position no longer keeps the old elevation (typed move or Use map centre clears it, Use my position
  sets it from a 3D fix); typing in the Places search no longer changes Sort (the deck's F X Z C navigation aliases are off while a search field is on the page); the log holds no position, name or path; the board-test text is corrected.
- **0.4.0~draft.4** (2026-12-06, still a draft): third design QA round. Edit position with the on-screen keyboard at 640x480: the field is whole at the top of the page and the two fill buttons above it are reached by a drag (owner's waiver of D-28 at that size); the touch scene now pans the map first so the two fills give different points, and drags and taps at 640x480.
- **0.4.0~draft.3** (2026-12-06, still a draft): second design QA round. Edit position: **Use map centre** and **Use my position** are above the field, so they work with the on-screen keyboard up; with the keyboard up the page shows only those two buttons,
  the caption "Enter saves" and the field (Cancel / Save and the hint give way: the keyboard's Enter saves, Esc cancels). Add place and Rename with the keyboard: the same (info lines and buttons hidden, "Enter saves"). The folder browser no longer cuts
  a name such as "usb0" with its grey value; the Export page writes the whole file name under its note when the File row had to shorten it.
- **0.4.0~draft.2** (2026-12-06, still a draft): the Places design QA's findings. The fixed T114 note wraps (up to five lines) and has no blank before its full stop; a list's height is a whole number of rows (no
  half row at its edge, no stray dash under the note); Edit position keeps its buttons (two to a row) in the page at 480x480 and, with the on-screen keyboard up, keeps only the field above it (the hint and the buttons give way, an error stays; the keyboard's Enter saves); the Map menu's **GPS status** row is a chevron row; the import preview's **Cancel** and the browser's **Back to the start** carry no marker. Scenes: the three `map-cjk`
  scenes now render. `decisions.md`.
- **0.4.0~draft.1** (2026-12-06, a draft: no package in `packages/`, no registry entry): **Places** (launcher report 063, phase P3). Name spots and keep them:
  Add here (a live fix only), Add at map centre, Add at a point held for 3 s; pins on the map (the engine's marker layer; dots below zoom 14, names from 14, none when more than 30
  are in view; a bubble with name and distance for the selected one); the **Menu button** (and Ctrl+O) with the Map menu; a **Places list** (sort Nearest / Name / Newest, search with a
  physical keyboard, "n of 2000", empty / full / loading / no-position states); a **place page** (Show on map, Rename, Edit position, Delete: asks first, Enter cancels); **GPX import** (file browser,
  a preview "38 places, 9 skipped", duplicates "Already here") and **export** (all or one, to the first USB stick or the home folder, a Where row). Stored in
  `~/.local/share/cyberdeckzero/places/places.gpx` (atomic writes, one `.bak`). No Bluetooth writes; Send to T114 is not in this version. Departures from the design canvas
  (no symbols, buttons for the position page, the Sort row scrolls...): `decisions.md`. New core and UI files are listed in `DEVELOPMENT.md`. Not tested on a board.
- **0.3.1** (2026-12-06): the **GPS chip is redrawn** (owner, on the seveninch's real screen with 0.3.0: "that GPS status pill is weird, satellite dish is small, bluetooth symbol is flattened").
  Its measures now follow its height only (`src/core/chip_geom.*`): the dish is as high as the plate allows (29 px on the 7 inch panel, it was about 11), the Bluetooth rune keeps its
  proportions (it was squeezed to 56 % of its width), the "!" sits after the sign, the width is the sum of the parts with even padding, and the plate is at least three quarters of a hit
  square high (up to 36 px). The plate is an **opaque fill** (at 80 % the map showed through it, and a road or tile edge under the chip read as a darker rectangle behind the sign). On the GPS
  status page the headline has a **gap** under the chip, and the accuracy is written with the **plus-minus sign** (`±12 m`) where the font has it (else `+-12 m`). Same meaning as before: bars =
  quality, blue or grey sign, "!" when the link was lost, no sign for USB; the hit area is unchanged. Tests: 11,472 checks (also under ASan/UBSan and TSan), `test_chip_geom.cpp`, 18 `qa-chip-*`
  scenes at the 7 inch panel's density, 480x320, 320x480 and the deck, and `tests/tools/check_chip_plate.py` (the plate is one fill). **Checked on seveninch (Pi 4B, 800x480) with real
  screenshots by the verifier:** the chip, the even plate, the status page gap and the plus-minus sign. Not tested on a board: as 0.3.0 (below).
- **0.3.0** (2026-12-06): **Bluetooth GPS** (launcher report 063, phase P1). A GPS that offers the Location and Navigation
  service, paired in the launcher, can be the position source: Settings > GPS receiver gets **GPS On/Off** (the saved value stays `gps=auto`),
  **Source** (Auto, USB, Bluetooth), **Device** (the paired devices that send a position, None; no scan; the page is titled Device) and the
  **GPS source** page, whose line under the list describes the highlighted row; Port and Speed are hidden for a Bluetooth source. New keys
  `gps_source`, `gps_ble`, `gps_ble_name`, `ble_hint`. Atlas only listens: BlueZ over sd-bus (loaded at run time) on a worker thread; it never
  pairs, trusts, removes, scans, writes to the GPS or switches Bluetooth on; it connects by the remembered address (one try after the first
  screen, then after 2, 4, 8, 15, 30 s, then every 30 s), shares a link the launcher already holds and lets go only of its own. The GPS chip
  gets a Bluetooth sign (blue link up, grey not) and a "connecting" look; the status page a Bluetooth variant (device, link, battery, updates,
  no sky plot); small notices (4 s) for the link's events; a one-time hint; `position.state` says `source=ble` (never the address). Names of
  devices in any script show (CJK through the launcher's font chain). USB behaviour is unchanged; Auto uses a USB GPS when one talks and lists
  the Bluetooth one as "Also found". `app.json` recommends `bluez`; the package's copyright file names libsystemd (sd-bus) among the libraries
  opened at run time. Tests: 10,002 checks (also under ASan/UBSan and TSan), a mock BlueZ test (60 checks), 78 new scenes at eight sizes.
  Design QA rounds and the owner's rulings: `decisions.md`.
  **Board test:** seveninch (Pi 4B, 800x480) with a T114-GPS (installed, choose, connect, link, battery, held link, words; the owner's own outdoor
  tests: reported "all good", no details recorded). **Not tested on a board:** touch, USB and Bluetooth together (Auto), bond lost, Bluetooth off, a phone holding the T114,
  the Zero 2 W's radio sharing, the portrait boards. The published package is a rebuild of the tested code (a build is not byte-identical).
- **0.2.1** (published 2026-11-30): built at the launcher pin `ee524a5` (the shared text field's selection and clipboard).
  The API key field gets selection (Shift+arrows, Home, End, double tap), Ctrl+A, Paste (Ctrl+V, Shift+Insert) and, after
  a tap with a finger in the field, a handle and a Select all / Paste bubble; no Copy or Cut (password). No change in the
  app's own code beyond the version number. Paste needs a launcher with the clipboard (0.10.12 or later). Board test OK (owner, 2026-11-29).
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the published `a19b03ee` packages have no recorded board test.
- **0.2.0** (2026-11-07): the GPS reader (NMEA 0183, listen-only, Auto port and speed, hot-plug), the position dot with
  its accuracy ring, heading wedge and hollow stale state, the GPS chip (a satellite dish with three reception bars: crossed out, red, orange, green; a stale fix dims the bars), follow mode (button below the zoom buttons,
  G / Home keys, a pan turns it off), Settings > GPS receiver (GPS, Port, Speed; Port Auto opens only known GPS
  receivers: u-blox, Prolific PL2303 pucks; every other serial device is listed in Port but never opened unless chosen), `position.state` for other apps; the map
  credit and the scale bar sit on the view's bottom edge in the smallest font, the credit whole (abbreviated or
  wrapped when it does not fit on one line) instead of being cut with "...".

- **0.1.0** (2026-11-07): first version. Map, Sources and Settings tabs; MBTiles, PMTiles and tile-folder
  imports with progress and cancel; the engine's three online sources off by default, with the key page and the terms
  dialog; the persistent viewing cache with its cap and clearing; offline mode; 480x320 and up, 320x480 in PDA mode.
