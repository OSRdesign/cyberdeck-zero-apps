# Deck Atlas: development notes

Back to the [app page](../README.md).

## Background

An offline map viewer for the cyberdeck, by touch or keyboard: import your own maps (MBTiles or PMTiles files, or a
`z/x/y` tile folder from a tile downloader, converted on the board into one MBTiles file) from the SD card or a USB
stick, then pan and zoom without any network. Three online tile sources come with the map engine, all **off** until you
switch them on (OpenTopoMap, and Thunderforest and Geoapify with your own free key); the tiles you looked at stay on the
SD card. Version **0.4.0** (2026-12-07; **Places**: markers, list, place page, GPX import and export; 0.3.1 redrew the GPS chip, 0.3.0 added the Bluetooth GPS, 0.2.1 of 2026-11-30 was the last before them; published: 0.4.0; before it 0.3.1), category Tools. Native fullscreen app (kind A of
the guidelines: it has its own pages, lists and forms) on the launcher's `cp0_lvgl` with its **map engine**
(`cp0_map.h`, switched on for this app only), MIT. Version 0.2.0 adds the **GPS**: a USB receiver's position as a dot on the map, follow mode and
`position.state` for other apps (off until you switch it on in Settings; listen-only, and the position never leaves the
deck). Places came in 0.4.0; tracks come after that.

## Build and test

```sh
wsl -e sh apps/deck-atlas/build.sh host                 # unit tests (32,941 checks at 0.4.0, plain; the sanitizer runs of the drafts are in decisions.md) and the scenes (sheets in ~/cdk-build/deck-atlas/host/out/sheets)
python3 apps/deck-atlas/tests/tools/check_follow_shots.py <host out dir>   # the follow button against the zoom buttons (Pillow, numpy, scipy)
python3 apps/deck-atlas/tests/tools/check_chip_shots.py <host out dir>     # the chip's bars and colours in the GPS shots
python3 apps/deck-atlas/tests/tools/check_status_shots.py <host out dir>   # the GPS status page: nothing clipped, the chip, the systems' colours, the sky ring round
python3 apps/deck-atlas/tests/tools/check_chip_plate.py <host out dir>     # the chip's plate is one even fill in the qa-chip-* shots (optional: needs Pillow only; fails on a translucent plate)
wsl -e sh apps/deck-atlas/build.sh cross                # the arm64 binary into root/
wsl -e sh apps/deck-atlas/build.sh cross --arch amd64   # the amd64 binary into root.amd64/
python3 tools/make_registry.py --only deck-atlas --out <dir>            # a local arm64 .deb, no registry
python3 tools/make_registry.py --only deck-atlas --arch amd64 --out <dir>
```

- **The map engine for this app only.** `cp0_config.mk` holds `CONFIG_CP0_LVGL_MAP=y`; `apps/_common/build_app.sh`
  appends it to this app's scratch configuration and `apps/_common/headless/Makefile` includes it (the
  [`_common` README](../../_common/README.md#toolkit-switches-of-one-app-cp0_configmk)); no other app changes.
- **GPS in the scenes.** `DECKATLAS_GPS=auto|off` switches the GPS on or off; `DECKATLAS_GPS_FEED=<name>` plays
  `tests/gps-feeds/<name>.nmea` through a fake port (demonstration mode only; without it there is no device). The feeds
  (searching, fix2d, fix3d, moving, follow, stale, noise, weak3d, sky, skylost, and for the status page nofix3, sky20, sky20lost, weak2d; `sky` is a multi-constellation fix with GPS
  and SBAS under `$GP`, GLONASS under `$GL`, one `$GNGSA` per system and multi-message GSV groups) are made at build time by
  `tests/tools/gen_nmea.py` (`sky20`: a good fix with 21 satellites over GPS, SBAS and GLONASS; `weak2d`: a 2D fix, HDOP 4.2; `nofix3`:
  connected, three satellites in view, no fix) around an invented point in the fixture tiles' area, with an invented satellite geometry and
  valid checksums; no recording, never packaged or committed.
- **What the GPS reader parses.** RMC, GGA, GSA and GSV (strict checksum; any talker). GSV groups of several messages are
  folded into a satellite table when the group is complete (message number = total): constellation (GP GPS, GL GLONASS,
  GA Galileo, GB / BD BeiDou, GQ QZSS; PRN 33-64 and 120-158 under GPS are SBAS), PRN, elevation, azimuth, SNR (-1 =
  in view, not tracked), used in the fix (from the GSA reports, per talker and the NMEA 4.1 system id), last seen; a
  satellite not reported for 10 s is dropped. The link adds its facts: port, speed, device (the USB product string),
  how it was chosen, valid sentences per second, the last valid sentence, bad checksums. The GPS status page reads
  `GpsStatus` (`src/core/gps_fix.hpp`: `sats`, `gsa`, `dop`, `link`, `receiver_alive`); the chip's levels are
  `chip_state()` in `src/core/gps_chip.hpp`. The page's texts, the sky plot's and the bars' geometry, the colours, how it is
  opened and what changed since the last look are `src/core/gps_page.hpp` (pure, unit tested); `src/ui/atlas_gps_page.cpp`
  builds and draws it.
- **Demonstration mode** (the scenes; never on a board): `DECKATLAS_DEMO=1` keeps the settings and the store under the
  harness's runtime folder, converts the generated `tests/fixtures/tiles` with the engine's own import at the start, and forces the
  network off. `DECKATLAS_DEMO=empty` starts with nothing; `DECKATLAS_DEMO=import-hold` replaces the import with a
  simulated 10,326-tile conversion held at 40 % (the progress shots). `DECKATLAS_VIEW=lat,lon,zoom`,
  `DECKATLAS_SCALE=auto|1x|1.5x|2x` and `DECKATLAS_UNITS=km|mi` set the first view; `DECKATLAS_MBTILES=<file>` registers
  that archive in place instead of the fixture.
- **The real-tile check** (optional, needs a tile folder; skipped with a message otherwise):
  `DECKATLAS_TILES=<folder> wsl -e sh apps/deck-atlas/tests/real/run.sh` builds `tests/real/import_bench.c` against the
  engine, imports the folder into a scratch store (rate, size, tile count) and renders `tests/real/scenes` (zoom 13, 15,
  17 at the four canvases; the legibility shots at 1x, 1.5x, 2x on zero8's density and 2x on the deck's). An owner's set,
  2026-11-07 (MapTileDl, 10,326 tiles, zoom 1-17): 10,326 tiles imported out of 10,326 image files (`inventory.json`
  ignored), a 260 MB MBTiles (273,063,936 bytes); 4,000 to 22,000 tiles/s on the PC (i5-12450H, WSL2) from a
  native copy of the folder (four runs: the page cache decides), 165-200 tiles/s read straight from the Windows folder
  over WSL's `/mnt/c`.
- **Bluetooth GPS (0.3.0, phase P1).** Sources: `src/core/lns.*` (the LNS decoders and `LnsTracker`), `ble_types.*` (types and the `IBleGps`
  interface: no pair, scan, write), `ble_source.*` (`BleGpsSource`, the state machine and the notices), `bluez_backend.*` (BlueZ over
  sd-bus, `dlopen`ed), `ble_thread.*` (the worker thread), `position_source.*` (`PositionManager`: USB or Bluetooth, Auto), `fake_ble.hpp`
  (the scripted peer of the tests), `ble_demo.*` (the scenes' device); UI: `src/ui/atlas_ble_pages.cpp` (the GPS source and Choose device
  pages), `atlas_notice.cpp` (the notices), the chip's sign in `atlas_chip.cpp`, the page variants in `atlas_gps_page.cpp`.
  Tests: `test_lns.cpp` (the frames of a real T114 with invented coordinates, `tests/lns_fixtures.hpp`), `test_ble_source.cpp` (the machine on
  `FakeBle`, the manager, the worker thread), `test_ble_state.cpp` (settings, chip, page words, notices, position.state), and the extended
  listen-only test in `test_package.cpp`. `tests/ble/run_mock.sh` runs the real backend against a mock BlueZ on a private D-Bus
  (`mock_bluez.py`, `tools/ble_probe.cpp`, ASan + UBSan and once TSan; it exports every call a listener must not make and fails when one is made).
  Scenes: `python3 -I tests/tools/gen_ble_scenes.py` writes `qa-ble-*`, `qa-small-ble-*` (480x320, ppmm 630) and `qa-narrow-ble-*` (320x480, ppmm 630)
  for every state of the design canvas; the scene environment: `DECKATLAS_BLE=<scenario>` (see `src/core/ble_demo.hpp`: fix, weak, search,
  lastknown, connecting, lost, back, unpaired, btoff, nobt, lowbat, nobat, two, cjk, empty, held), `DECKATLAS_BLE_DEVICE=<name>` (the device
  chosen), `DECKATLAS_GPS_SOURCE=auto|usb|ble`, `DECKATLAS_BLE_HINT=1` (the one-time hint already shown). Build note: the harness uses
  `-j$(nproc)`; run it with `OMP_NUM_THREADS=2` for two jobs.
- **Places (0.4.0, report 063 P3).** Core (MIT, no GPL code): `src/core/place.*` (model and text rules), `places_gpx.*` (the safe XML reader and the GPX 1.1 writer),
  `places_store.*` (the store: `FileIo` interface, atomic write, backup, damaged file, 2000 limit, import plan, sort, search), `places_geo.*` (distance, direction), `places_model.*`
  (every decision a page makes; pure), `places_text.hpp` (every fixed string), `places_demo.*` (the scenes' made-up places). UI: `src/ui/atlas_places.cpp` (list, place page, sheets,
  dialogs, keys, the hold), `atlas_places_io.cpp` (import, export), `atlas_markers.cpp` (marker layer, bubble, Menu button, taps). Tests: `test_places_gpx.cpp` (text rules, geodesy, time, the
  sample and golden files in `tests/fixtures/places`, dialects, 24 broken inputs, every truncation of the sample, hostile XML, 4000 mutations), `test_places_store.cpp` (store, failures with a
  fake disk, limits, duplicates, ordering, a real folder, a load on a thread), `test_places_model.cpp`, `test_places_demo.cpp`. Scenes: `python3 -I tests/tools/gen_places_scenes.py` writes
  `qa-places-*` (QA sizes), `qa-small-places-*` (480x320, ppmm 630) and `qa-narrow-places-*` (320x480, ppmm 630); the scene environment (demonstration mode only): `DECKATLAS_PLACES=<scenario>` (sample, n47,
  cjk, long, many, full, one, damaged), `DECKATLAS_PLACE_SELECT=<name>`, `DECKATLAS_PLACES_DELAY_MS=<ms>` (a slow card), `DECKATLAS_VIEW_FIXTURE=<zoom>` and `DECKATLAS_PLACES_AT=fix` (the view and the places
  round the demonstration GPS's invented point), `DECKATLAS_EXPORT=stick|fail`, `DECKATLAS_BROWSE=<folder>`; Ctrl+Alt+H stands for the 3 s hold on the map (the harness cannot press at a point). The engine's marker layer
  draws the pins and labels; the zoom rule, the bubble, the taps and the hold are the app's (`atlas_markers.cpp`, `docs/decisions.md` "Places, P3").
- The board protocol: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md). The icon: `python tools/make_icon.py`
  (`--sheet <png>` for the check picture).

## Roadmap

1. **GPS, next steps**: set the system clock from the receiver (an offer with a sudo prompt, never automatic),
   `X-Background=run` for recording. (The GPS status page with satellites, DOP and the receiver's name is in 0.2.0.)
2. Tracks (record, list, show, GPX export); the area download (Geoapify). (Places, with GPX import and export: 0.4.0.)
3. Mesh Hop shows its nodes on the same engine and store (read-only, report 054 6.2).
