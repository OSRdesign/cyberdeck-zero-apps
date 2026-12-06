# Deck Atlas: changes and status history

Back to the [app page](../README.md).

## Changes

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
