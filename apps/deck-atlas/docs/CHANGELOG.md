# Deck Atlas: changes and status history

Back to the [app page](../README.md).

## Changes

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
