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
# the unit tests alone, without the scenes (about 2,260 renders, two hours): build only the unit binary of the headless Makefile and run it
# (it links the core and the tests, no LVGL object; GEN and LVBUILD as build_app.sh sets them; absolute APP: make runs in _common/headless)
make -C apps/_common/headless -j4 APP=$PWD/apps/deck-atlas LAUNCHER=<launcher tree> BUILD=<dir>/host GEN=<dir>/gen LVBUILD=<lvgl cache> <dir>/host/test-deck-atlas && <dir>/host/test-deck-atlas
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

## NavLink client (P2)

Phase A of "T114 waypoints" (0.5.0~draft.1; rulings and what each canvas question became: `decisions.md`, "T114 waypoints, P2"). Core and transport, no pages yet. Phase B (0.5.0~draft.2) is the pages: see "T114 pages (P2, phase B)" below.
The T114 (firmware 0.10.0 and 0.11.0) speaks NavLink, a framed request / response protocol on one GATT service; the spec is `docs/NAVLINK.md` of the T114 firmware repository.

**Architecture**, bottom up (every file MIT, no LVGL except none at all; the UI files of phase B will sit on top):

| Layer | Files | Role |
| --- | --- | --- |
| BlueZ | `src/core/bluez_backend.*` (`IBleGps::open_navlink`, `navlink_put`, `close_navlink`), `ble_thread.*` | finds the service `62d85b40-fb67-4348-9685-fee25e6a0001` (RX `...0002` written, TX `...0003` notified), subscribes TX, writes whole frames to RX in pieces of MTU - 3 bytes, one write with response at a time |
| Transport | `src/core/navlink_bt.*`, factory `src/ui/atlas_navlink_bt.*` | `NavlinkBt`: a `navlink::Transport` and a state machine (Connected, Connecting, NotConnected, InUse, BluetoothOff, NoDevice, NotPaired, FirmwareOld); `NavlinkSession` builds the real one (own BlueZ connection and worker thread) |
| Session | `src/core/navlink_client.*` | `Client` over an abstract `Transport`: `hello()`, `list_all()`, `send()`; one request at a time; 2 s answer timeout, resend of the same bytes twice, BUSY waits; cancel between requests; link-lost accounting |
| Plans | `src/core/navlink_plan.*` | pure: the send preview counts, the receive preview counts, the Place to waypoint mapping, the id rule, `confirm()` |
| Codec | `src/core/navlink_codec.*` | pure: CRC-16/CCITT-FALSE, COBS, frames (at most 240 bytes between the markers), the stream parser, the records, HELLO / put / list; a port of the reference codec of the T114 repository |

**How a page will use it** (phase B): `NavlinkSession s; s.bt().open(address, keep_link, now_ms)`; tick `s.bt().tick(now)` and `client.tick()` from the UI timer (about 50 ms);
on Connected `client.hello()`, then `client.list_all()` (the listing is complete or the plan is refused), then `plan_send(selection, listing, hello_info().info)` for the preview, and only when the user
presses the preview's last button `confirm(plan)` and `client.send(*confirmed, progress, done)`. Receive is `list_all()` then `plan_receive(...)` and `places_to_add(plan)`.

**Safety rules** (pinned by `tests/test_package.cpp` and the client tests):
1. **Writes only after a confirmed preview.** `send()` takes a `ConfirmedSend`, `send_route()` a `ConfirmedRouteSend` and `follow()` a `ConfirmedFollow`; only `confirm()` makes them; `control()` takes a `ConfirmedControl`, which only `press_control()` makes (the press of that control); there is no other write path (one `t.write(` in the client, one `"WriteValue"` in the backend).
2. **Never delete.** The codec builds fourteen request types (HELLO, WP_PUT, WP_LIST, WP_PUT2, WP_LIST2, since 0.7.0 RT_BEGIN, RT_POINTS, RT_END, RT_ABORT, RT_LIST, RT_GET, and since 0.8.0 NAV_ROUTE, NAV_CTRL, NAV_STATE_GET) and refuses any other, so no delete (of a waypoint or a route),
   go-to (NAV_GOTO), configuration, track or stream message (STREAM_SET) exists, and the device's own state frame and events are ignored. One write path per kind: the client writes a put only while `send()` runs, a route request only while `send_route()` runs,
   NAV_ROUTE only while `follow()` runs, NAV_CTRL only while `control()` runs and NAV_STATE_GET only while `nav_state()` runs. The navigation messages are named only in the codec, the client and the follow plan. NAV_ROUTE and NAV_CTRL change what the device does, never what it stores.
   A put on an id that the device holds overwrites that waypoint, and an RT_END on a held id replaces that route, so ids avoid every listed id (the id rules are in `navlink_plan.hpp`, `navlink_route_plan.hpp` and `decisions.md`) and a plan is valid only against a complete listing.
   RT_ABORT drops only this client's unfinished upload (see "Routes (P5a, phase A)").
   **A navigation write is never sent twice blindly** (0.8.0): NAV_ROUTE or NAV_CTRL without an answer is not resent after the timeout; the operation ends (No answer, Link lost) and the result says unknown; only an answer BUSY lets the same request go again (see "Follow route (phase A)").
3. **Never pair, trust, remove, scan or power the adapter.** `IBleGps` has no such call. A device that is not paired, or whose characteristics refuse the link, is NotPaired; pairing is the launcher's.
4. **One link.** The T114 talks to one central, this deck's BlueZ; the GPS (LNS) and NavLink are two clients of it. `NavlinkBt` uses a link that is already up as it is, lets go of a link it opened only
   (and not with `keep_link`), switches its notifications off at the end.
5. **No private data in a log:** no address, name, position or frame byte; HELLO's identity is dropped by the parser.

**Firmware 0.10.0 (v1)** has no waypoint time and no WP_PUT2 / WP_LIST2: HELLO's feature bit 8 selects the messages, `HelloResult::wp2` tells the page (the amber notice of the canvas). Firmware before 0.10.0, or without
the waypoint feature, is `Outcome::FirmwareOld` and the page stops.

**Tests.** `tests/test_navlink_codec.cpp` (the firmware's vectors in `tests/fixtures/navlink`, replayed byte for byte whole, byte by byte and split at every position; CRC and COBS known answers; limits; fuzz of the
parser and the body parsers), `test_navlink_plan.cpp` (counts, 128 limit, free bytes, name cut, duplicates, same-place, ids, v1 against v2, receive), `test_navlink_client.cpp` (against `tests/fake_t114.hpp`:
a 0.11 device, a 0.10 device, busy, full, dropped, corrupted, duplicated and split answers, the link lost before and after a request is stored, retry, cancel), `test_navlink_bt.cpp` (the transport on a scripted
BlueZ, the whole stack through notifications of 20 to 244 bytes, and once behind the real `BleThread`). Run plain, with ASan + UBSan, and once with TSan (the same unit binary: `build.sh host` runs the plain one).
`tests/ble/run_mock.sh` also runs the real backend, transport and client (`tools/ble_probe.cpp navlink`) against `tests/ble/mock_bluez.py`, whose T114 is written again from the spec in Python, so the sd-bus
calls (the write with its `type` option, the notifications, the MTU property) meet something that is not their own code: connect, HELLO, list, send, list; MTU 23; a link the GPS holds; the GPS and NavLink on one
link at once; refused characteristics; no service; Bluetooth off.

**Not tested:** against a real T114 (needs an authenticated pairing in the launcher and the owner's go-ahead for a board), another central holding the T114 (the real Connect error text), and BlueZ versions other
than the build box's.

## T114 pages (P2, phase B)

0.5.0 (the drafts merged): the pages on top of the NavLink client. Nothing in the launcher.

| File | Role |
| --- | --- |
| `src/core/t114_text.hpp` | every fixed string of the T114 pages (the canvas' strings table; strings the canvas did not draw are marked "added") |
| `src/core/t114_model.*` | pure and unit tested (`tests/test_t114_model.cpp`): the link card's words and tone per `LinkState`, `shown_state` (a link that is up but has not answered HELLO is still Connecting), the card lines (battery only when given), the counts cards and the groups of the send and receive previews (from `navlink_plan`), the buttons, notices, results (`send_outcome`, `read_failure`), `state_ask` (which state asks in a dialog and which in a notice), the backup name and its places, `ring_step` (the keyboard ring) |
| `src/ui/atlas_t114.cpp` | the pages and the session: `T114Ui` (in `atlas_app.hpp`) holds the NavlinkSession, the Client, the plans; the T114 page, Send (choose, pick, preview, run, result), Receive, Back up, the keys (`t114_key`), the button bar, the checkbox rows |
| `src/ui/atlas_t114_demo.*` | **harness only** (compiled only where `CDK_APP_DIR` is defined: the headless and unit builds, never the scons device build): the scenes' scripted T114, `tests/fake_t114.hpp` with a scenario of `DECKATLAS_T114` |
| `tests/tools/gen_t114_scenes.py` | writes `qa-t114-*`, `qa-small-t114-*`, `qa-narrow-t114-*` |

**Session life.** `t114_begin()` makes the NavlinkSession (BlueZ on a thread of its own) and the Client when a T114 page opens (`open_t114`, `t114_send_place`); a 30 ms LVGL timer ticks the transport and the client and builds the T114 page again when what the card shows changes (the state, the
device name, the battery, the counts). `AtlasApp::tick` ends the session (`t114_end()`: client first, then the session, which lets go of a link it opened itself unless the GPS holds the same T114) as soon as no T114 page is open. HELLO is read when the link comes up and after a send or a read.
`keep_link` is set when the Bluetooth GPS is on for the same address (`BleGpsSource::config()`), and the battery line comes from that GPS session (`t114_battery()`), never from a NavLink request.

**The one write.** `t114_do_send()` is the only caller of `Client::send()`, with the `ConfirmedSend` that `navlink::confirm(plan)` makes there, when the preview's last button (or its Enter) is pressed. `tests/test_package.cpp` pins one `client->send(`, one `navlink::confirm(`, no
pair / trust / remove / scan / power token and no delete, route or navigation name in the page file, and that the scripted T114 and its environment variable (`DECKATLAS_T114`) exist only inside `#ifdef CDK_APP_DIR`. Back up writes one file through the same atomic writer as Export (`export_for_t114_` makes
the Where browser return to it, `prepare_export_target()` / `export_return()` in `atlas_places_io.cpp`).

**Lists with boxes (Pick, Receive).** The toolkit's list has no check box: a row is "☑ name" or "☐ name" (U+2611 and U+2610, from the DejaVu face behind the toolkit's), Space or a tap toggles. A tap toggles at once: the press on a row is noted (`T114Ui::tap`), and the list's own select or activate within 800 ms of it is taken
for the tap (`t114_bind_taps`; the toolkit's rule is select first, act on the second tap). Enter on these lists is the page's last button (the list's own Enter does nothing here).

**Scenes.** `python3 -I tests/tools/gen_t114_scenes.py` writes 52 scenes for each of the three groups (156 files). The scripted T114 (`atlas_t114_demo.hpp` lists the scenarios): `ok` (8 waypoints: Cafe and Home that the "t114" places also have, two new, three marks with dates, one without a position), `old`, `fwold`,
`connecting`, `off`, `inuse`, `btoff`, `unpaired`, `empty`, `full` (126 of 128), `fullstore` (128), `slow` (answers 450 ms apart), `lost` (the link goes down after the 3rd put), `readlost`, `fullreply`. The scene environment: `DECKATLAS_T114=<tokens joined by +>`, `DECKATLAS_BLE_DEVICE=T114-GPS` (the device chosen),
`DECKATLAS_PLACES=t114` (15 places: 9 new, 3 with a long name, 2 on the scripted T114, 1 twice). Run 2 jobs at a time: `taskset -c 0,1`, and the other rules of `docs/DEVELOPMENT.md` above.

## GPX tracks (P4, phase A)

0.6.0~draft.1 (rulings, the gap threshold and every departure: `decisions.md`, "GPX tracks, P4, phase A"). The core of recording, storing, importing, exporting and drawing tracks, and its tests; **no page, no scene, nothing on the screen** yet (phase B).
All files are MIT, pure (no LVGL, no engine), and the disk and the clock are parameters, so every sequence is a unit test.

| Layer | Files | Role |
| --- | --- | --- |
| Model | `src/core/tracks_model.*` | `Track` (name, segments of `TrackPoint`), `StatsAccumulator` / `compute_stats` (distance, recorded time, average speed, climb with the 3 m filter, lowest and highest, box), `auto_track_name`, the limits `kTracksMax` 200, `kTrackPointsMax` 100,000 |
| GPX | `src/core/tracks_gpx.*`, `gpx_xml.hpp` | `parse_tracks_gpx` (strict; `keep_points = false` for the list; `salvage = true` for a cut autosave file) and the writer; answers CannotRead, TooBig (16 MB), NoTracks; the helpers shared with `places_gpx.cpp` |
| Store | `src/core/tracks_store.*` | `TrackFileIo` (a `FileIo` plus append, remove, rename, list, sizes, free space, the system's error) and `PosixTrackIo`; `TracksStore`: the Tracks folder (`tracks_dir()`), list, load, save, rename, delete with `last-deleted.gpx.bak`, export, import plan and apply, recovery of `.gpx.rec` files |
| Recorder | `src/core/tracks_recorder.*` | `Recorder`: Idle, Recording, Paused (User or Away), WaitingForFix; `feed(RecSample)`, `start`, `pause`, `resume`, `leave_front`, `stop(Save or Discard)`; events; the 30 s autosave; `sample_from_status()` reads the position source's `GpsStatus` |
| Overlay | `src/core/tracks_overlay.*` | `overlay_track()`: a track as simplified screen polylines for one view (radial decimation, Douglas-Peucker, culling) |

**The rules in one place.** A point every 5 s or 10 m, none while standing still (3 m floor); no valid fix for 10 s is a gap (a new segment, state WaitingForFix); Start needs a fix younger than 10 s; the autosave file `<id>.gpx.rec` is a GPX text that is a valid
prefix, saved at once and then every 30 s (a whole atomic write first and after a failure, appends otherwise); Stop(Save) writes `<id>.gpx` atomically and removes the `.rec`; the next start offers every `.rec` that holds a point. The files of the Tracks
folder are the store (`track-YYYYMMDD-HHMMSS.gpx`, the display name inside), `~/.local/share/cyberdeckzero/tracks` (`DECKATLAS_TRACKS_DIR` for tests, next to `places`).

**Tests.** `test_tracks_model.cpp`, `test_tracks_gpx.cpp`, `test_tracks_store.cpp`, `test_tracks_recorder.cpp`, `test_tracks_overlay.cpp` and the fixtures in `tests/fixtures/tracks` (a README with the hand-worked numbers; a 3-segment file, a file without
elevation or time, CJK names, a damaged file, routes only); `tests/fake_track_io.hpp` is the disk in memory with failures. Run plain, with ASan + UBSan and with TSan (the same unit binary; `build.sh host` runs the plain one). A power loss is tested by cutting the
autosave file at every byte offset; the Places import still ignoring tracks is tested with both readers on every fixture.

## GPX tracks (P4, phase B)

0.6.0~draft.2 (rulings, every departure from the canvas and the risks: `decisions.md`, "GPX tracks, P4, phase B"). The pages on top of phase A; nothing in the launcher, `cp0_lvgl` unchanged.

| File | Role |
| --- | --- |
| `src/core/tracks_text.hpp` | every fixed string of the Tracks pages (the canvas' strings table) |
| `src/core/tracks_page.*` | pure and unit tested (`tests/test_tracks_page.cpp`): the numbers (km or mi), the list rows and detail lines, the track page's card, the Recording tiles and status, the chip's words, `trk_check_start` (the recorder's refusals in the recorder's order), the dialog texts, the import card and the file's track list, the export names and failures, `dialog_ring_step` |
| `src/core/settings.*` | `tracks_on` / `tracks_off` (the show and hide choices), `track_shown`, `set_track_shown`, `prune_track_choices` |
| `src/ui/atlas_tracks.cpp` | `TracksUi` (in `atlas_app.hpp`) holds the store, the recorder and what the pages show; the start (read on the worker, `recoverable()`), the list page, the row options, show and hide, keys (`tracks_key`, called first by `places_key`), `choice_dialog` and its ring |
| `src/ui/atlas_rec.cpp` | `rec_tick` (every 100 ms: `Recorder::feed(sample)`, `take_events()`), the start question and refusals, Pause / Stop / Discard / Leave, the return from the back, trouble dialogs, the recoveries, the REC chip, the Recording page (its button bar is the T114 pages' `t114_bar`, so `t114_family()` includes `Sub::Recording` for the ring keys) |
| `src/ui/atlas_track_page.cpp` | the track page, Rename, Delete, Zoom to track |
| `src/ui/atlas_tracks_map.cpp` | the points of the shown tracks (worker), the cache of the polylines per view, `draw_tracks` (called from the GPS layer before the dot) |
| `src/ui/atlas_tracks_io.cpp` | the preview of places and tracks, the import (tracks on the worker), the Export page of tracks; `atlas_places_io.cpp` reads a file twice (the Places reader and `parse_tracks_gpx`) and dispatches |
| `src/ui/atlas_tracks_demo.*` | **harness only** (inside `#ifdef CDK_APP_DIR`): made-up tracks, a scripted walk on a clock that runs ahead (the "skew": `rec_now()` is `mono_ms() + skew`), a disk that fails when told to, the Import folder |
| `tests/tools/gen_tracks_scenes.py` | writes `qa-tracks-*`, `qa-small-tracks-*`, `qa-narrow-tracks-*` |

**The recorder's clock.** The recorder has none: the app passes `rec_now()` and a `RecSample` (`sample_from_status(gps_status_, ...)`, or the scripted walk in a scene). While Atlas is hidden (`cdk::hidden()`) nothing is fed and `leave_front()` is called once;
on return a dialog asks. The destructor stops a recording that is going (Save), so a launcher that closes Atlas loses nothing.

**The map lines.** The engine's widget has no polyline layer: `atlas_tracks_map.cpp` draws them in the GPS layer (`lv_draw_line`, round caps): a white pass (width + 3) and a colour pass per track, blue 3 px saved, red 5 px recording; `overlay_track()` makes the polylines for the view and they are kept until the view or the points change (`ShownTrack::key`).
The points of a shown saved track are read on the worker with a reader of its own (`TracksStore::load_track` is `const` and needs no list), at most about 600,000 together.

**Dialogs with a ring.** `choice_dialog(title, lines, buttons, actions, focus, esc_index)`: two or three toolkit buttons plus a blue ring that Tab, Right and Down / Left, Up and Shift+Tab move (`delete_dialog_key_of`, `dialog_ring_step`) and Enter presses; the first press closes the dialog and any later one
(the toolkit's own Enter for the Primary button) is ignored. Used by Start, Stop, Discard, Leave, Return, the recoveries, Cannot save, GPS lost and Delete.

**Keys that are not letters of your choice.** On the deck W E R T are Up, Down, Right, Left (the raw evdev codes are the LVGL keys) and F X Z C are Up, Down, Left, Right (the navigation aliases): none of them is a command of the Tracks pages except R on the map (its echo pans the map an eighth to the right, as T does for the T114 page).

**Scenes.** `python3 -I tests/tools/gen_tracks_scenes.py` (see `decisions.md` for the environment). Run them as the others: `build.sh host`; `OMP_NUM_THREADS=2` for two jobs. A scene's runtime folder keeps `settings.conf`: a re-run into the same output folder starts with the choices of the last run (the build script clears the output first).

## Routes (P5a, phase A)

0.7.0~draft.1 (the owner's decisions, the limits with their sources, every choice and the open questions: `decisions.md`, "Routes, P5a, phase A"). The core of making, storing, importing, exporting and sending routes, and its tests; **no page, no scene,
nothing on the screen** yet (phase B). All files are MIT and pure (no LVGL, no engine); the routes core has no Bluetooth or NavLink code, and the NavLink route code has no file access.

| Layer | Files | Role |
| --- | --- | --- |
| Model | `src/core/routes_model.*` | `RoutePoint`, `Route`, **every limit in one block** (Atlas: 100 routes, 2 to 5000 points, undo 50, fit floor 1 m; the device: 24-byte names, 12-byte labels, 16 routes and 1000 points when HELLO says 0, 200 km legs, 21 bytes a point + 40), lengths, box, `check_route`, `auto_route_name`, `device_route_name` / `device_point_label`, the edits and `RouteEditor` (undo) |
| Words | `src/core/routes_text.hpp` | the core's words ("BLE GPS", never the board's name); proposals until phase B's design |
| GPX | `src/core/routes_gpx.*` | `parse_routes_gpx` (top-level `rte` / `rtept`, `name`, `ele`, `time`; 16 MB; CannotRead, TooBig, NoRoutes) and the writer; the Places reader is unchanged and ignores routes |
| Store | `src/core/routes_store.*` | `RoutesStore`: the Routes folder (`routes_dir()`, `DECKATLAS_ROUTES_DIR` for tests), one `route-YYYYMMDD-HHMMSS.gpx` per route, list (by name), load, add, update, rename, delete with `last-deleted.gpx.bak`, export, import plan and apply; the disk through `TrackFileIo` |
| Fit | `src/core/routes_fit.*` | `fit_route(route, max_points)`: RDP, most important point first, first / last / named points kept, no leg over 200 km made |
| NavLink | `src/core/navlink_codec.*`, `navlink_route_plan.*`, `navlink_client.*` | the route messages and records, the zlib CRC-32; `plan_route_send()`, `confirm()`, `ConfirmedRouteSend`, the id rule; `Client::send_route()`, `list_routes()`, `get_route()` |

**How phase B will send:** HELLO, `list_routes()` read to its end, `plan_route_send(route, items, route_device_info(hello), complete)` for the preview (the cut name and labels, the points dropped by the fit, the room, the problems), and only on the preview's last button
`confirm(plan)` and `send_route(*confirmed, progress, done)`. The upload is RT_BEGIN, the chunks (as many records as fit the frame, at most 24), RT_END with the CRC-32 of the records; a cancel or a failure before the commit sends RT_ABORT; a lost RT_END answer is checked with RT_LIST.
RT_LIST and RT_GET are read-only and no page uses them yet.

**Tests.** `tests/test_routes_model.cpp`, `test_routes_gpx.cpp`, `test_routes_store.cpp`, `test_routes_fit.cpp`, `test_navlink_routes.cpp` and the fixtures in `tests/fixtures/routes` (made up: the open sea). `tests/fake_t114.hpp` has the firmware's route store and staging with the faults (BUSY, FULL, a wrong CRC,
forced statuses, lost requests and answers by type, a lying `next_expected`, the link down after a chunk). Run plain, with ASan + UBSan and with TSan (the same unit binary; `build.sh host` runs the plain one). `tests/test_package.cpp` pins the eleven types, the route names only in the NavLink files, the write gate,
the private constructor and the routes core's banned tokens (phase B replaced the pin "no file of `src/ui` names a route operation" with the pins below).

## Routes (P5a, phase B)

0.7.0~draft.1, the pages on top of phase A (the canvas, the owner's rulings, my choices and the departures: `decisions.md`, "Routes, P5a, phase B"). Map menu > **Routes (n)** (key U): the list, the route page, the editor on the map, Points, Add place, Import GPX, Export, Send to BLE GPS.

| Layer | Files | Role |
| --- | --- | --- |
| Words | `src/core/routes_page.*`, `src/core/routes_text.hpp` | pure: the list rows and the detail line, the card, the plate, the points, delete, import and export words |
| Send preview | `src/core/route_send_model.*` | pure: `rsend::preview(plan, device, listing, units)` (rows, amber notes, the blocking problem), `rsend::outcome(result, ...)`, `name_on_device` |
| Settings | `src/core/settings.*` | `routes_on` (shown on the map), `routes_sent` (id, day, shape of the last send from this deck) |
| Pages | `src/ui/atlas_routes.cpp`, `atlas_route_edit.cpp`, `atlas_routes_io.cpp` | the list, the route page, the editor (crosshair, plate, the bar in the strip under the map), Points, Add place, import, export, keys |
| Map | `src/ui/atlas_routes_map.cpp` | magenta 5 px with a white edge in the GPS layer, under the tracks; the editor's route, pins and crosshair over them |
| Send | `src/ui/atlas_route_send.cpp` | **the only file that lists, plans and sends**: the BLE GPS page's session, `list_routes()`, `plan_route_send()`, the preview, `confirm()` and `send_route()` from the preview's Send alone |
| Scenes | `src/ui/atlas_routes_demo.*`, `tests/tools/gen_routes_scenes.py` | made-up routes (`DECKATLAS_ROUTES`: `sample`, `sent`, `none`, `cjk`, `long`, `farleg`, `many`, `full`, and the tokens added to one of them: `rofail` (the routes folder cannot be written), `unreadable` (Old town's file is spoiled after the list read it); harness build only); the scripted BLE GPS's route scenarios in `DECKATLAS_T114` (`rtsame`, `rtfull`, `rtnone`, `rtspace`, `rtlost`, `rtbusy`) |

**Keys.** List: Enter opens, Space shows or hides, H hides all, Ctrl+N New route, Ctrl+R Rename, Ctrl+S Send, Ctrl+O options. Route page: Space, G (zoom), Ctrl+R, Ctrl+E, Ctrl+S, Ctrl+O. Editor: Enter on the map adds at the crosshair, P Add place, L Points, Backspace or Ctrl+Z Undo, Esc Done, arrows pan, Tab walks the map and the buttons. Points: Ctrl+O or a 3 s hold.

**Package pins** (`tests/test_package.cpp`): the routes words and preview are pure (no LVGL, no transport, no `confirm(`); `plan_route_send(`, `list_routes(`, `send_route(` and `rte_.conf =` only in `atlas_route_send.cpp`; exactly one `rte_.conf = atlas::navlink::confirm(rte_.plan);`, one `client->send_route(`, one `client->list_routes(`, and one call of `route_do_send();` (the preview's Send); `ConfirmedRouteSend` only in `atlas_app.hpp` and the send file; no route message name, `get_route(`, `NAV_` or `CFG_` in any page; the Routes pages have no Bluetooth, socket, process or transport; their log lines hold no name, path or position; the demo only under `CDK_APP_DIR`; the line's colour and width.

**Scenes.** `python3 -I tests/tools/gen_routes_scenes.py` (44 scenes in each of the three groups). Run them as the others: `build.sh host`.

**Totals of the phase B fix round** (`build.sh host`, plain): 132,641 unit checks, 0 failed (Routes 20,223, NavLink 19,850, Tracks 56,981, T114 model 310, the rest of the core 35,277; plus the 144 of the shared test-common), the plain host build (`build.sh host`; ASan + UBSan and TSan not run for this round); 848 scene files, 2,254 renders, all PASS (Routes 132 files and 352 renders: 44 scenes at the six QA sizes, at 480x320 and at 320x480). **Not tested on a board:** everything (BOARD-TESTS.md T13).

**Totals of the phase B run** (`build.sh host`, plain): 132,628 unit checks, 0 failed (Routes 20,213, NavLink 19,850, Tracks 56,981, T114 model 310, the rest of the core 35,274 with the new package pins; plus the 144 of the shared test-common), the plain host build (`build.sh host`; ASan + UBSan and TSan not run for this phase); 821 scene files, 2,184 renders, all PASS (Routes 105 files and 280 renders: 35 scenes at the six QA sizes, at 480x320 and at 320x480).

## Follow route (phase A)

0.8.0~draft.1 (the owner's rulings, the no-retry rule and why, the match, my choices and the open questions: `decisions.md`, "Follow route, phase A"). Have the BLE GPS follow a route it already holds, and the six navigation controls. The core and its tests; **no page, no scene, nothing on the screen** yet (phase B).

| Layer | Files | Role |
| --- | --- | --- |
| Codec | `src/core/navlink_codec.*` | NAV_ROUTE (id, reverse 0 or 1, start mode 0 or 1, start index 0), NAV_CTRL (ops 0 to 4 and 6), NAV_STATE_GET; the nav state record (40 bytes, longer read); `kFeatNav` |
| Plan | `src/core/navlink_follow_plan.*` | pure: `plan_follow(route + saved id, device route list, nav state, HELLO, options)`: the match (saved id, else name + points + length within max(10 m, 1 %); several: candidates), the problems, the warnings, the exact request; `confirm()` makes the `ConfirmedFollow`; `control_available()` and `press_control()` make the `ConfirmedControl` (Stop always) |
| Session | `src/core/navlink_client.*` | `follow()`, `control()`, `nav_state()`; `NavWriteResult` (done, **unknown**, sent, the start leg); `write_unanswered()` |
| Settings | `src/core/settings.*` | `routes_sent_gps=<id>:<hex>` (the id a send from this deck got on the device; its own line so 0.7.0 keeps its records), `sent_route_gps_id()` |
| Words | `src/core/nav_text.hpp` | the canvas's words ("BLE GPS", never the board's name); "added" marks the proposals |

**Invariants** (pinned by `tests/test_package.cpp` and `tests/test_navlink_follow.cpp`):

| Invariant | How |
| --- | --- |
| Navigation is allowed: exactly NAV_ROUTE, NAV_CTRL and NAV_STATE_GET | the codec's enum (14 types, in order) and `request_allowed()`; NAV_GOTO, STREAM_SET, the bare NAV_STATE frame, CFG_, TRK_, the deletes named in no NavLink file; no source of `src/core` or `src/ui` names NAV_GOTO or STREAM_SET |
| From the confirmed path only | `follow(const ConfirmedFollow &)` and `control(const ConfirmedControl &)`; both classes have a private constructor and one friend (`confirm(const FollowPlan &)`, `press_control(NavOp, const NavStateRead &)`) |
| One write path | one `t.write(` in the client; the gates `ptype == kNavRoute && op != Op::Follow` (and NAV_CTRL, NAV_STATE_GET); one `begin_request(` per navigation type; `Op::Follow;` and `Op::Control;` set once |
| Named only where needed | NAV_ROUTE, NAV_CTRL, NAV_STATE_GET and their constants only in the codec, the client and the follow plan (every file of `src/core` and `src/ui` scanned) |
| No blind second write | no timeout resend of a navigation write; no write while the last is unanswered; `unknown` set only when one went out unanswered; the tests assert one write and one execution on the device in every no-answer case |
| Stop always | `control_available(NavOp::Stop, ...)` is true whatever the state |
| ~~Not on the screen yet~~ | replaced in phase B (below): the pages follow from `src/ui/atlas_route_follow.cpp` alone |

**How phase B will follow:** HELLO, `list_routes()` to its end, `nav_state()`, `plan_follow({route, sent_route_gps_id(settings, id)}, list, state, hello, options)` for the preview ("Which route?" when `needs_choice()`, the problems, the warnings), and only on Follow `confirm(plan)` and `follow(*confirmed, done)`; a result with `unknown` says "unknown whether it was done: check the BLE GPS". The controls sheet reads `nav_state()` when it opens and after each result, and a press calls `press_control(op, state)` then `control(*c, done)`.

**Tests.** `tests/test_navlink_follow.cpp` (the codec, `tests/fixtures/navlink/nav-vectors.json` and the T114 vectors' nav state, the plan, the controls, the client against `tests/fake_t114.hpp`, which answers the three messages as the firmware does, with BUSY for N requests, lost requests and answers, and the link lost after the device acted; the settings line and 0.7.0's reading rule). Run the unit binary alone (above): 135,202 unit checks, 0 failed (Follow 1,016). No scene ran (no screen changed). Not tested on a board.

## Follow route (phase B)

0.8.0~draft.1, the pages on top of phase A (the canvas, the owner's decisions, my choices and the departures: `decisions.md`, "Follow route, phase B"). The route page's row **Follow on BLE GPS** (under Send to BLE GPS) and its options' first row **Navigation controls**.

| Layer | Files | Role |
| --- | --- | --- |
| Words | `src/core/route_follow_model.*`, `src/core/nav_text.hpp` | pure: `rfollow::preview(plan, name, reading, units)` (the card rows with Copy "n of m" when a copy was chosen, the blocked texts, the warnings, the neutral line), `which()`, `started()`, `sheet()` with `status_parts()` / `status_line()` (the device's numbering: point leg + 1 of legs; the page breaks the line only between parts), `row_slot()` / `sheet_focus()` (where the highlight goes when the sheet is built again: the user's row, else Back), `control_said()`, `gps_fix()` |
| Pages | `src/ui/atlas_route_follow.cpp` | **the only file that plans a follow, starts one, reads the device's navigation and sends a control**: the reading (the link card, then `list_routes()` to its end and `nav_state()`, with Cancel), the preview (B, F), Which route? (C), the start page, the result dialog (D), the controls sheet (E) and their keys |
| Hooks | `atlas_routes.cpp`, `atlas_t114.cpp`, `atlas_app.cpp`, `atlas_places.cpp` | the row and the options' row; the BLE GPS session (goal Follow; the route page holds it while the result or the sheet is open); titles and Esc; the sheet's close and keys |
| Scenes | `tests/tools/gen_follow_scenes.py`, `src/ui/atlas_t114_demo.cpp` | 27 scenes in each of the three groups; the scripted BLE GPS's follow tokens in `DECKATLAS_T114`: `flhere`, `fltwo`, `flcjk`, `fllong` (copies of the Atlas routes), `navother`, `navhere`, `navpaused`, `navlast`, `navcjk`, `navlong`, `navlongp`, `navgoto` (what it navigates), `navold` (routes without navigation), `rtlbusy`, `rtlfail`, `flunknown`, `stunknown`, `ctlrefuse`, `nofix`; `DECKATLAS_ROUTES=sample+longname` adds a route with a long Latin name |

**Keys.** Route page: Down to Follow on BLE GPS, Enter. Preview: Tab walks the segments and the buttons, Left / Right choose within a pair, Up / Down move between the pairs and the buttons (and scroll the page), Esc goes back. Which route?: Up / Down, Enter, Esc. Start page: Esc cancels only while the device answered BUSY. Sheet: the highlight starts on Back (the last row) and stays where the user moves it when the sheet is built again; Up / Down, Enter (no control in the 400 ms after a build: `FollowUi::built_ms`), Esc closes (not while a control waits for its answer). The sheet's list draws its bar also at rest (`rest_scrollbar_cb`, LVGL's own geometry; the toolkit's list hides its bar a second after it moves).

**Invariants** (pinned by `tests/test_package.cpp`):

| Invariant | How |
| --- | --- |
| One file | `navlink_follow_plan`, `plan_follow(`, `press_control(`, `ConfirmedFollow`, `ConfirmedControl`, `FollowPlan`, `NavWriteResult`, `NavStateResult`, `->follow(`, `->control(`, `->nav_state(`, `rfollow::` named by no file of `src/ui` but `atlas_route_follow.cpp`; the navigation message names (`NAV_`, `kNav*`) in no page |
| One start | exactly one `f.conf = atlas::navlink::confirm(f.plan);` and one `t114_.client->follow(`, both in `follow_do()`; one call of `follow_do();` (the Follow button's action, set only when the preview can follow); the preview's focus starts on Cancel |
| One control path | exactly one `atlas::navlink::press_control(` and one `t114_.client->control(`, both in `nav_press()`; one call of `nav_press(r.op);` (a sheet row) |
| One plan, one state read | one `atlas::navlink::plan_follow(`, one `t114_.client->nav_state(`; the device's routes listed by the send file and this file only (two `client->list_routes(`) |
| Never again | leaving the start page cancels only when no request is unanswered (`write_unanswered()`); the sheet does not close while a control waits; no "again" or "retry" in the file |
| Pure words | `route_follow_model.*`: no LVGL, no client, no `confirm(` or `press_control(` |
| Privacy | the file's log lines hold no name, path or position |

**Tests.** `tests/test_route_follow.cpp` (the preview's rows, every warning and blocked text, Which route?, the result texts, the sheet's rows and their on flags, the status line, a control's answer, the fix). Scenes: `python3 -I tests/tools/gen_follow_scenes.py`, run with the others (`build.sh host`).

**Totals of the phase B run:** 136,214 unit checks, 0 failed (Follow 1,146, NavLink 19,852, Routes 20,223, Tracks 56,981, T114 model 310; plus the 144 of the shared test-common), the plain host build (`build.sh host`, run once after the last code change; no sanitizer build); 924 scene files, 2,450 renders: 2,449 PASS and 1 FAIL in that run, `qa-narrow-routes-page-rename-osk` (its script tapped Rename once, as when Rename was the options' first row; fixed during the run in `gen_routes_scenes.py` with a second tap: the qa and qa-small forms passed in the same run, the narrow one passed re-run alone on the same binary). Follow: 72 scene files, 192 renders, all PASS. **Not tested on a board** (BOARD-TESTS.md T14).

**Totals of fix round 1** (after the design QA, `decisions.md` "Follow route, fix round 1"): 136,257 unit checks, 0 failed (Follow 1,189, NavLink 19,852, Routes 20,223, Tracks 56,981, T114 model 310). Scenes: the Follow scenes only, as the QA asked (not the full `build.sh host` run): 81 scene files (27 in each of the three groups), 216 renders. In the first run 78 files passed; `qa-follow-long`, `qa-follow-preview-replaces` and `qa-follow-which` failed at 480x480 on their own scripts (words checked before the page was scrolled: the Copy line and the long name push the Start at pair and the amber box below the fold there); corrected in `gen_follow_scenes.py`, the nine files of those three scenes re-run: all PASS. No Routes scene changed. Not tested on a board.

## Roadmap

1. **GPS, next steps**: set the system clock from the receiver (an offer with a sudo prompt, never automatic),
   `X-Background=run` for recording. (The GPS status page with satellites, DOP and the receiver's name is in 0.2.0.)
2. Tracks: route following (follow this track, off-track alert), editing points, an elevation chart, recording in the background (`X-Background`); the area download (Geoapify). (Tracks recording, pages, map lines, import and export: 0.6.0~draft.2.) (Places, with GPX import and export: 0.4.0.)
3. Mesh Hop shows its nodes on the same engine and store (read-only, report 054 6.2).
