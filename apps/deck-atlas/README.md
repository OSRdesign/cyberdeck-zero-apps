# Deck Atlas (`deck-atlas`)

Version 0.8.0 (2026-12-12; **Follow on BLE GPS**: have a BLE GPS with navigation follow a route it holds, and its navigation controls; 0.7.0 added **Routes**: plan a route from your places and map points, see it on the map, export it as GPX, send it to a BLE GPS; 0.6.1 fixed the 3 s touch hold, which never fired on a board in 0.4.0 to 0.6.0; 0.6.0 added **GPX tracks**: record a track, see it on the map, list, export and import tracks; the screens say BLE GPS where they said T114; 0.5.0 added the waypoints of a BLE GPS; see below), category Tools (arm64, amd64). An offline map viewer, by touch or keyboard: import your own maps and pan
and zoom without a network, with **Places** (0.4.0: named spots on the map, a list, GPX import and export), optionally with online tile sources and a GPS: a USB receiver, or (new in 0.3.0; 0.3.1 redraws the GPS chip) a **Bluetooth
GPS** that is paired in the launcher and offers the Location and Navigation service (the T114-GPS), listen-only. It needs a
screen of at least **480x320** (portrait 320x480 in PDA mode); pasting an API key needs launcher **0.10.12 or later**.

**New in 0.8.0: Follow on BLE GPS.** The route page's **Follow on BLE GPS** has a BLE GPS with navigation follow a route it already holds, after a preview (direction, start at the nearest leg or the first point; nothing starts before Follow), and the route page's options have **Navigation controls** (Pause, Resume, Next point, Previous point, Reverse, Stop). Nothing stored on the device is changed. The [user guide](docs/USER-GUIDE.md#follow-a-route-on-the-ble-gps-080); tried on seveninch with a real BLE GPS (below); the board test is `tests/BOARD-TESTS.md` T14.

**0.7.0: Routes.** A route is an ordered list of points taken from your saved places or from the map's crosshair. Make one and edit it on the map (Map menu > Routes, key U), see it on the map in magenta, list, rename, delete, import and export routes as GPX, and **send one to a BLE GPS** (a firmware with routes): Atlas reads the device's routes, shows a preview of what the send would do, and writes only when you press Send 1 route. Sending never changes or deletes anything on the device and starts no navigation (Follow on BLE GPS, 0.8.0, does).
What it does and does not do: the [user guide](docs/USER-GUIDE.md#routes-070). Tried on seveninch with a real BLE GPS (below); the board test is `tests/BOARD-TESTS.md` T13.

**0.6.0 (published before its board test): GPX tracks.** Record a track from the GPS (USB or Bluetooth) while Atlas is open and in front, see it on the map (red while recording, blue when saved), list it with distance, time and climb, rename, delete, export it and read tracks from GPX files.
What it does and does not do: the [user guide](docs/USER-GUIDE.md#gpx-tracks-060). It has been tried on the PC only (unit tests, scripted fixes, headless scenes); the board test is `tests/BOARD-TESTS.md` T12.

**What was tried on a board.** 0.8.0 (Follow on BLE GPS) was tried on seveninch (Pi 4B, 800x480) with the real BLE GPS (`tests/BOARD-TESTS.md` T14): the preview, Follow, then Pause, Resume, Next point, Previous point, Reverse and Stop navigation; one start and one control message for each press, none sent again; the device was left idle. **Not tested on a board (0.8.0):** the blocked previews and the no-fix line, replacing a navigation that runs, a real finger's hold, the BLE GPS switched off during a control. 0.7.0 (Routes) was tried on seveninch (Pi 4B, 800x480): making a route, editing it, Rename, Export, Delete; the 3 s hold on every surface (the map, the Routes list, the route page, Points, Places, Tracks), with injected touches; one real send of a route to the BLE GPS: Sent, the device's free routes went from 13 to 12 of 16; the notice for a route of the same name. **Not tested on a board (0.7.0):** the BLE GPS switched off during a send (Link lost), Esc to cancel in the middle of a send, a real finger on the route rows, the tracks field test (T12), and the portrait boards. 0.5.0 (T114 waypoints) was tried on seveninch (Pi 4B, 800x480) with a real T114-GPS on firmware 0.11.0, by the owner (`tests/BOARD-TESTS.md` T11; two rounds, the findings fixed). **Not tested on hardware:** a real power-off of the T114 during a send (Link lost), leaving Atlas in the middle of a send, the real error text when another device holds the T114 ("In use by another device" is a guess), and firmware 0.10.0 (mock and scenes only). The PC tests use a scripted T114 and a mock BlueZ. 0.4.0 (Places) was tried on seveninch (Pi 4B, 800x480) with a keyboard, by the owner and the verifier (`tests/BOARD-TESTS.md` T10): its keyboard steps passed after the findings of the draft builds were fixed; the keyboard focus ring was checked only in headless scenes, not on a board. **Not tested on a board (0.4.1):** Rename select-all with a real finger on touch (the harness tap keeps the selection); the 0.4.1 Rename keyboard steps were tried on seveninch with a keyboard only (6 steps PASS on 0.4.1~draft.1, same code). Not tested from 0.4.0: the P3 touch steps (the 3 s hold, the Menu button, the taps), a real export to a USB stick, a 2000-place stress test, a damaged `places.gpx` on a board, Alt+Tab, and the portrait boards. 0.3.0 (the Bluetooth GPS) was tried on seveninch (Pi 4B, 800x480) with a T114-GPS: choosing the
device, connecting, the link, battery and update rate on the status page, a link the launcher already holds, the words on the
pages; the owner ran their own outdoor tests and reported "all good" (no details recorded). The 0.3.1 GPS chip (a larger dish, an even opaque plate, the Bluetooth sign in proportion; the status page's gap and the plus-minus sign of the accuracy) was checked on seveninch (Pi 4B, 800x480) with real screenshots by the verifier. **Not tested on a board:** touch, a USB receiver and the Bluetooth
GPS together (Auto), a lost pairing (bond lost), Bluetooth switched off, a phone holding the T114, the radio sharing of a
Zero 2 W (Wi-Fi, Bluetooth keyboard and the GPS together), and the portrait boards. The PC tests (decoder, state machine,
BlueZ backend against a mock, every page at eight screen sizes) cover those cases without radio. 0.2.1 (maps, USB GPS): board
test OK on the `ee524a5` build (owner, 2026-11-29); the published `a19b03ee` packages have no recorded board test.

## Screenshots

Board captures where said; the others are PC renders.

| | |
|---|---|
| ![Map](screenshots/01-map-800x480-pi4b.png) Map, Pi 4B, 800x480 (board) | ![Portrait map](screenshots/02-map-480x800-pi3a.png) Map with the GPS chip, Pi 3A+, 480x800 (board) |
| ![Sources](screenshots/03-sources-480x800-pi3a.png) Sources, Pi 3A+ (board) | ![GPS sky](screenshots/05-gps-sky-480x800-pi3a.png) GPS sky plot, Pi 3A+ (board) |
| ![GPS chip states](screenshots/07-gps-chip-states.png) GPS chip states (render) | ![Source terms](screenshots/08-terms-640x480.png) Terms of an online source (render) |
| ![GPS status](screenshots/10-gps-status-480x800.png) GPS status, 480x800 (render, invented position) | ![Places map](screenshots/11-places-map-640x480.png) Places on the map, 640x480 (render, synthetic map, made-up places) |
| ![Places list](screenshots/12-places-list-640x480.png) The Places list, 640x480 (render, made-up places) | ![GPX import](screenshots/13-places-import-640x480.png) GPX import preview: places and tracks, 640x480 (render, made-up sample file) |
| ![BLE GPS page](screenshots/14-t114-page-640x480.png) The BLE GPS page, 640x480 (render, scripted T114, invented values) | ![Send preview](screenshots/15-t114-send-preview-640x480.png) Send places to the BLE GPS: the preview, 640x480 (render, made-up places) |
| ![Receive](screenshots/16-t114-receive-480x800.png) Receive from BLE GPS: pick what to add, 480x800 (render, scripted T114) | ![Pick places](screenshots/17-t114-pick-480x320.png) Pick places to send, 480x320 (render, made-up places) |
| ![Routes list](screenshots/18-routes-list-640x480.png) The Routes list, 640x480 (render, made-up routes) | ![Route editor](screenshots/19-routes-editor-640x480.png) The route editor, 640x480 (render, synthetic map, made-up route) |
| ![Send route preview](screenshots/20-routes-send-preview-640x480.png) Send a route to the BLE GPS: the preview, 640x480 (render, scripted T114) | |

## Key features

* Import **MBTiles**, **PMTiles** (raster) or a `z/x/y` tile folder from the SD card or a USB stick.
* Three online sources, all **off** by default: OpenTopoMap, and Thunderforest and Geoapify with your own free key.
  Viewed tiles are cached; offline mode stops every request.
* **Places** (0.4.0): name a spot at your position, at the map centre, or at a point held for 3 s; pins on the map (dots below zoom 14, names from 14,
  none when more than 30 are in view); a list (sort Nearest / Name / Newest, search with a keyboard, 2000 at most); a page per place (rename, edit
  position, delete); **import and export GPX** with a preview. The Menu button at the top left of the map (or Ctrl+O) opens the Map menu. They are kept in
  `~/.local/share/cyberdeckzero/places/places.gpx`. See the [user guide](docs/USER-GUIDE.md#places-040).
* **BLE GPS waypoints** (0.5.0, where it was named "T114 waypoints"; from 0.6.0 the words say BLE GPS, as any capable Bluetooth GPS can be used and the T114-GPS is one): the **BLE GPS waypoints** page of the Map menu (key T) shows the link to your BLE GPS (the one chosen in Settings > GPS receiver > Device, paired in the launcher) and offers
  **Send places to BLE GPS** (all places, those on the map view, or ones you pick; a **preview** counts what would happen before anything is written), **Receive from BLE GPS** (a preview with ticks; the marks you made on the device
  keep their names and dates) and **Back up the BLE GPS to a file** (a GPX file named `gps-<date>.gpx`; Places is not changed). **Send to BLE GPS** is also on the place page and in a Places row's options. Atlas never deletes a waypoint on the device and never pairs.
  See the [user guide](docs/USER-GUIDE.md#ble-gps-waypoints-050).
* **Routes** (0.7.0): Map menu > **Routes** (key U). A route is an ordered list of points from your saved places or from the map's crosshair, joined by great-circle
  legs: make and edit one on the map (Add here, Add place, Points to move or remove, Undo, Done), show it in magenta, list, rename, delete (one backup),
  **import and export GPX** routes, and **Send to BLE GPS** with a preview first (only Send 1 route writes; nothing on the device is changed or removed). 100 routes, kept in
  `~/.local/share/cyberdeckzero/routes/`. See the [user guide](docs/USER-GUIDE.md#routes-070).
* **Follow on BLE GPS** (0.8.0): the route page's row has a BLE GPS with navigation follow a route it holds, after a preview (Direction, Start at;
  only Follow starts), and its options' **Navigation controls** offer Pause or Resume, Next point, Previous point, Reverse and Stop navigation. A start or a control
  that gets no answer is never sent again. See the [user guide](docs/USER-GUIDE.md#follow-a-route-on-the-ble-gps-080).
* **GPS** (off by default, listen-only): position dot, follow mode, status page, `position.state` for other apps. The
  position never leaves the deck. A **USB** receiver, or 0.3.0 a **Bluetooth** one paired in the launcher: Settings > GPS
  receiver > Source (Auto, USB, Bluetooth). Atlas never pairs: see the
  [user guide](docs/USER-GUIDE.md#bluetooth-gps-030).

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
| Map menu (Places, Add here, Add at map centre, Import, Export, GPS status, Follow me) | Ctrl+O | the Menu button at the top left of the map; a hold of 3 s on a map point offers the same for that point |
| Places list, Add here, Add at map centre | P, N, Shift+N | the Menu button |
| Tracks list; record a track (Map menu, rows 2 and 3) | K; R (while recording R opens the Recording page) | the Menu button > Tracks, Record track; the REC chip |
| In the Tracks list: show or hide, options, rename, hide all, record | Space, Ctrl+O, Ctrl+R, H, Ctrl+N | a tap on the mark; a hold of 3 s on a row; the Record button |
| On the Recording page: pause or resume, stop, map | Space, S, M (Esc: back, the recording goes on) | the buttons Pause / Resume, Stop, Map |
| On the track page: show or hide, zoom to the track, rename, export | Space, G, Ctrl+R, Ctrl+E | the rows |
| Routes list (0.7.0, Map menu, under Record track) | U | the Menu button > Routes |
| In the Routes list: show or hide, options, new route, rename, send, hide all | Space, Ctrl+O, Ctrl+N, Ctrl+R, Ctrl+S, H | a tap on the mark; a hold of 3 s on a row; the New route and Import GPX buttons |
| On the route page: show or hide, zoom to the route, rename, export, send to the BLE GPS | Space, G, Ctrl+R, Ctrl+E, Ctrl+S (Ctrl+O: Rename, Export GPX, Delete) | the rows; a hold of 3 s: Rename, Export GPX, Delete |
| On the route page (0.8.0): follow on the BLE GPS, navigation controls | Down to Follow on BLE GPS, Enter; Ctrl+O > Navigation controls | the row; a hold of 3 s > Navigation controls |
| Follow preview (0.8.0): Direction, Start at, Follow | The focus starts on Cancel; Tab / Shift+Tab walk the choices and the buttons; Left / Right choose Forward or Reverse, Nearest leg or First point; Up / Down move between the choices and the buttons (on the buttons they scroll the page); Enter presses; Esc goes back (nothing starts) | a tap on a choice; drag the page; Cancel, Follow |
| Which route? (0.8.0: the BLE GPS holds several copies) | Up / Down choose a copy (its line under the list), Enter opens its preview; Tab to Cancel; Esc goes back | a tap highlights a copy, a second opens it; Cancel |
| Navigation controls (0.8.0): Pause or Resume, Next point, Previous point, Reverse, Stop navigation, Back | Up / Down (the highlight starts on Back), Enter presses the row; Esc or Left closes (not while a control waits for its answer) | a tap highlights a row, a second presses it; a tap outside the panel closes |
| In the route editor: add at the crosshair, add a place, the points, undo, done | Enter on the map, P, L, Backspace or Ctrl+Z, Esc (Done); arrows pan, Tab walks the map and the buttons | the buttons Add here, Add place, Points, Undo, Done; drag pans |
| In the route's points: move up, move down, remove | Ctrl+O on a point | a hold of 3 s on a point |
| In a dialog of two or three buttons (Stop, Leave, Return) | Tab, Right, Down / Left, Up, Shift+Tab move the ring; Enter presses the ring; Esc is the safe button | a tap on a button |
| BLE GPS waypoints page (Map menu, row 4) | T | the Menu button > BLE GPS waypoints |
| On the BLE GPS page: Send, Receive, Back up | Ctrl+S, Ctrl+R, Ctrl+B (or Up / Down and Enter on the rows) | a tap on the row (dimmed rows say why the BLE GPS cannot be used now) |
| Send to BLE GPS: one place | Ctrl+S on its page, or on its row in the list | the row **Send to BLE GPS** on its page or in its options |
| In a pick or preview page (boxes, buttons) | Space ticks, Ctrl+A all or none, Enter on the list takes the last button; Tab / Shift+Tab, Left / Right walk the ring over the buttons; Esc goes back | a tap on a row ticks it; the buttons at the bottom |
| Select the next / previous place; open it; deselect | ], [ ; Enter; Esc | a tap on a pin; a tap on its bubble; a tap elsewhere |
| Options of a place (Show on map, Rename, Edit position, Export, Delete) | Ctrl+O on its row, Ctrl+R renames | hold a row 3 s; its page has the same rows |
| Edit a place's position | The ring walks Use map centre, Use my position, the field, Cancel, Save: Tab / Shift+Tab step (and wrap), Down / Up step, Left / Right move between the two buttons of a row; Enter acts on the ring (a fill returns to the field; in the field Enter saves, as the caption says); Esc ends the editing, a second Esc cancels | Tap a button or the field; with the on-screen keyboard up Cancel and Save are away (the keyboard's Enter saves, its Esc cancels) and the ring walks Use map centre, Use my position, the field |
| Add from the Places list | Ctrl+N (the Add button: a place at the map centre) | the Add button |
| Delete a place (its dialog) | Tab, Right or Down moves to Delete, Enter confirms; Enter alone cancels; Left, Up, Shift+Tab or Esc back | a tap on Delete or Cancel |
| Search the places | just type in the list (only with a physical keyboard) | (Sort by Name) |
| Pan | arrows (Shift: half a view); the deck's F / X / Z / C aliases | drag |
| Zoom in / out | + (=, keypad +) or Page Up / - (keypad -) or Page Down | the + / - buttons, a double tap (in) |
| Move in a list, open, act | Up / Down, Enter or Right | a tap selects a row, a tap on the selected row acts |
| GPS source (Settings > GPS receiver > Source) | Enter on its row, then Up / Down and Enter on Auto, USB or Bluetooth; Esc | a tap on the row, a tap on a choice (its white dot) |
| Choose the Bluetooth GPS (Settings > GPS receiver > Device) | Enter on its row, Up / Down to a paired device or None, Enter; Esc | a tap on the row, a tap on a device or None; nothing is scanned or paired here, that is the launcher's Settings > Bluetooth |
| A choice (Units, scale, cache, offline) | Enter on its row: the next value | a tap on the selected row |
| Switch an online source | Enter on its row | a tap on the selected row |
| Back (a page, a dialog) | Esc or Left | the header's Esc, Cancel |
| Leave | Esc at a tab (hold Esc 3 s: the launcher's watchdog) | the header's Esc at a tab |
| Type a key | the keyboard; Enter saves; Ctrl+V pastes ([the field](docs/USER-GUIDE.md#the-api-key-field)) | the on-screen keyboard (only without a keyboard, the shared rule), Save key |

Every list row carries its marker (the launcher's row rule): a chevron on rows that open a page or change a value,
a dot on rows that act (Show on map, Remove, Import this tile folder, an archive, Clear saved tiles, Add here, Delete; blue while the
clearing runs), none on information rows.

## Multitasking

None (no X-Background); a send in progress is cancelled when you leave Atlas. A track is recorded only while Atlas is in front: leaving ends the recording (asked first, saved up to then).

## Known limits

* Raster tiles only; one source on the map at a time; no area download yet. Tracks (0.6.0): recorded only while Atlas is in front, 200 tracks of 100,000 points, no route following, no editing, no elevation chart. Places: GPX waypoints only (routes are not read), 2000 at most, no symbols (every place is a pin), no undo for a delete (one backup file). BLE GPS waypoints: send, receive and back up only; no delete and no Go to on the device; one BLE GPS at a time, the one chosen for the GPS. Routes (0.7.0): 100 routes of up to 5000 points; Atlas itself does not navigate (no turn instructions, no off-route alert; from 0.8.0 the BLE GPS follows a route it holds), no route delete on the device, one route sent at a time; the BLE GPS keeps 24 bytes of a route name and 12 of a point label.
* Street labels are small on the 640x480 deck; keep the display scale on Auto.
* The GPS and `position.state` work only while the app is in front.
* You are responsible for the terms of the maps you import and of the online sources.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Test fixtures](tests/fixtures/README.md) and the [made-up sample places](tests/fixtures/places/README.md) (`sample.gpx`).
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
