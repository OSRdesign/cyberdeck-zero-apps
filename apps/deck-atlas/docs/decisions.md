# Deck Atlas: decisions in force

The owner's rulings that shape Deck Atlas. Where the owner spoke, the owner's words are quoted exactly; everything else says
who decided.

## Design QA for the 0.2.1 publish (2026-11-30)

- **2026-11-30: the app design QA is waived for this publish (owner).** The app design QA
  (`docs/dev/checklists/app-design.md` in the launcher repo) was not run for 0.2.1 and is waived for this publish. To the
  Controller's question about the publish gate the owner chose the option "Quick checks, waive QA", described to them
  as: "You run the 5 short checks on seveninch (installed already) while the launcher builds, and waive design QA for
  this publish since no screen design changed. I record your waiver in the publish PR."

## Bluetooth GPS, P1 (0.3.0~draft.1, 2026-12-05)

Design: the 35-board canvas of 2026-12-05 (launcher reports `063-deck-atlas-t114-study.md` and `063a-p0-results.md`); the owner
accepted all 15 recommendations of its notes board on 2026-12-05. P1 is the position source only: no waypoints, tracks or routes.

### Owner rulings (2026-12-05, quoted from the brief that started this work)

- "Atlas never pairs/trusts/removes/powers the adapter (pairing happens in the launcher's Settings > Bluetooth; T114 is already
  paired there)."
- "Atlas lists devices already paired in the launcher that offer position (LNS 0x1819) - NO scan in P1; connect by remembered
  address; GPS and LNS code is subscribe-only (the existing test banning send/write in GPS sources must keep passing and extend
  to the LNS source; no writes at all in P1 except enabling notifications)."
- "Auto: USB wins when both present, Bluetooth one listed as 'Also found'; auto-connect at app start when GPS On and a device
  chosen, one try after first screen then 2,4,8,15,30 s backoff, then every 30 s while Atlas is in front; release only a link
  Atlas opened itself (leave a link the launcher already held); battery shown only if the device has one (amber <=20 %, one notice
  per link); no signal strength; forget/unpair only in launcher ('None' row only stops Atlas using the device); no special
  phone-connected detection (after 60 s status '<name> does not answer' + hint)."
- "Settings: GPS row becomes Off/On, new Position source row (Auto/USB GPS/Bluetooth GPS), saved key gps=auto stays, new keys
  gps_source, gps_ble (address), gps_ble_name, ble_hint=1; small in-app notices (4 s, no sound) for the events of canvas board 5
  and a Bluetooth sign on the chip (blue link up, grey not, none for USB) are the only new widgets; 'Open Bluetooth settings' text
  only (no launcher request in P1; if the launcher exposes none, show the hint text); one-time first-use hint; position.state
  source=ble (no address in it)."
- "Status page for a Bluetooth source: receiver = device name (+battery), position, speed, heading, altitude (no '(MSL)'),
  satellites in solution/in view, HDOP, update age, no sky plot, footer 'Atlas only listens to the Bluetooth GPS.'"
- Earlier the same day (report 063, owner rulings): pairing owner is the launcher only; writes only in a separate NavLink module on
  an explicit user action (P2, not here); the shared BlueZ library comes later, a third copy now; the P0 board was seveninch.

### What was built

- **Source interface:** `PositionManager` (`src/core/position_source.*`) sits above the USB reader (`GpsLink`, unchanged in
  behaviour) and `BleGpsSource` (`ble_source.*`). The chip, the status page, the dot, follow mode and `position.state` read one
  `GpsStatus`, which now also says where it came from (`source`, `via_auto`, `ble`, `also_found`).
- **LNS:** `lns.*` decodes Location and Speed 0x2A67 (flags per frame: 22 and 24 byte frames of the real T114; speed, distance,
  location, elevation, heading, rolling time, UTC; status bits 7-8 and the 3D bit 9), Position Quality 0x2A69, LN Feature 0x2A6A,
  Battery 0x2A19 and Software Revision 0x2A28. Tolerant: short, empty, unknown-flag, longer and invalid-value frames never make a fix.
  Only a position status of "ok" is a fix; "none", "estimated" and "last known" end the fix (the last known position is never drawn).
- **Backend:** `bluez_backend.*`, BlueZ over sd-bus loaded with `dlopen("libsystemd.so.0")`, the pattern of Mesh Hop's backend
  (MIT, the owner's own code, written again and cut down; drift note: Mesh Hop and mmWave Radar have their own copies, the shared
  library is a follow-up). It calls only `GetManagedObjects`, `Device1.Connect` / `Disconnect`, `GattCharacteristic1.StartNotify` /
  `StopNotify` / `ReadValue` and listens to the signals. Notifications use `StartNotify` plus the `Value` property (one path for
  three characteristics).
- **Thread model:** BlueZ I/O runs on a worker thread (`ble_thread.*`: commands in, events and a copy of the device list out, under
  one mutex); the state machine and every LVGL object stay on the UI thread, ticked by the app's 100 ms timer. (Mesh Hop polls
  sd-bus from the UI timer; the brief asked for it off the UI thread.)
- **States:** `BleLink` None, Starting, Connecting, Subscribing, Live, Lost (reconnecting), NotPaired, BtOff, NoBt, NoAnswer,
  NoService. Timings: first try 0.8 s after the first screen, then 2, 4, 8, 15, 30 s, then every 30 s; "does not answer" after
  60 s; no position for 5 s is stale, for 10 s with the link up the link is treated as lost and opened again.
- **Never:** pair, trust, remove, scan, register an agent, set an adapter property, write to the GPS. `tests/test_package.cpp`
  bans those D-Bus members and every send/write call in the Bluetooth sources (the list of the USB reader is extended to them);
  the mock BlueZ test exports all of them and fails if one is called. Stopping notifications (`StopNotify`) at the end is the only
  other thing the GPS sees.
- **UI:** Settings rows (GPS On/Off, Source, Device, Port and Speed hidden for a Bluetooth source), the GPS source
  page, the Choose device page (paired devices that send a position, None, the text under the list, the one-time hint), the
  chip with a Bluetooth sign and a "connecting" look, the status page variants, the notices.

### Strings (the canvas' Notes board; "proposed" = not on the board, for review)

| Where | Text |
| --- | --- |
| Settings | GPS: Off, On. **Source: Auto, USB, Bluetooth** (was "Position source: Auto, USB GPS, Bluetooth GPS", owner 2026-12-06 "Shorter words"). **Device: the name, or None** (was "Bluetooth GPS"). Port, Speed unchanged |
| Settings > Status | Off, None chosen, Connecting, Searching, 2D fix, 3D fix, Signal lost, Reconnecting, Not paired, Bluetooth off, No Bluetooth, No answer; **No service (proposed)** |
| GPS source page (title "GPS source") | Auto, USB, Bluetooth; "In use" on the chosen row (proposed). The line under the list describes the **highlighted** row (keys and touch): Auto "Uses a USB GPS when one is plugged in, otherwise the Bluetooth GPS you chose."; **USB "Uses only a USB GPS. Bluetooth is never touched." (proposed)**; **Bluetooth "Uses only the Bluetooth GPS you chose in Device. No serial port is opened." (proposed)** |
| Choose device page (title **"Device"**, see below) | Section **"Paired devices"** (was "Paired devices that send position": a section row cannot wrap and was cut at 480 px and narrower); Connected, Not connected, Not paired; **In use, Chosen (proposed)**; None; "To pair a new device, use Settings > Bluetooth in the launcher." |
| Choose device page, empty / unpaired / off / none | No Bluetooth GPS found ...; "<name> is not paired any more" ...; Bluetooth is off ...; No Bluetooth on this board. Use a USB GPS receiver instead. **Set Source to Auto or USB.** A None row is there in every one of these states when a device is chosen |
| Status page rows | Source, Device, Link (Connected, Connecting, Reconnecting, Not answering), Battery, Updates, Last data, Also found; the values of Source: Bluetooth GPS, USB GPS (Auto), Bluetooth GPS (Auto); Also found: "<name>, not used" |
| Status page headlines | as the notes board, with "Settings > GPS receiver > Device" where it named the row; **"<name> does not send a position" with "It does not offer a position. Choose another device in Settings > GPS receiver > Device." (proposed, plain words, owner 2026-12-06)** |
| Sky card | "Sky and signal", "Not sent by a Bluetooth GPS. Plug in a USB GPS to see the sky plot and the signal bars." |
| Footer | "Atlas only listens to the Bluetooth GPS. Your position never leaves this device." |
| Notices | the ten of board 5, exactly |
| First use | "Bluetooth GPS. Atlas uses a GPS that is already paired in the launcher (Settings > Bluetooth). It only listens: it never changes the GPS. A Bluetooth GPS talks to one device at a time, so disconnect it from your phone first." Button OK |

### Departures from the canvas

- **The tick** of a chosen row is a word (proposed strings): the chosen row of the Choose device page reads **"In use"** while it is connected, **"Chosen"**
  while it is not (the other rows say Connected or Not connected); "In use" alone on the GPS source page and on None. `CompactList` has no tick
  affordance and the list font has no tick glyph (`LV_SYMBOL_OK` drew a box in the scenes); the roller's Choice rows have a tick but no room for the text
  under the list. The words are short so that the name of a device keeps its room on a 480 px canvas.
- **Text under a list** is a plain label placed under the list (the list is as tall as its rows), not a row between rows; the
  choose page puts the text after the "None" row also when the board draws it between rows.
- **"Open Bluetooth settings"** is not drawn (owner: text only in P1).
- **The status page's problem pages** show only the card with the chip, the headline and the detail; the canvas' three-pages-in-one
  frames (4h, 4i) are one page per state here.
- **Row heights** follow the toolkit's tokens at each size (the canvas drew 54 px rows at 640x480 in places).
- **A device whose key no longer fits** (BlueZ still lists it as paired, Connect is refused): the choose page shows its row as "Not paired" in amber with the canvas' amber text, as for a device BlueZ forgot.
- **CJK device names** use the launcher's font chain (DejaVu, Noto Sans CJK, behind the toolkit's faces: `atlas_fonts.*`, copied from Reticulum); the package ships no font.
- **Notice position:** bottom, centred, above the tab strip (the canvas listed them stacked on a sheet).
- **"Also found" and "Source" rows** appear on the USB page only when a Bluetooth GPS is chosen (a USB-only user sees the 0.2.x page unchanged).
- **Auto with a Bluetooth GPS chosen, USB present:** the Bluetooth link still runs (cheap, one subscription) so Auto can switch back
  without waiting; "Also found" shows while it is connected.
- **"Connecting to <name>." notice** is raised when the device is chosen on the page (when GPS is on and the source allows Bluetooth).
- **"Does not answer" notice** comes once per window of 60 s without an answer (a new window starts when the link was up and is lost).

### Not in P1 / follow-ups

- **Open Bluetooth settings:** a launcher request (a `launcher.sock` verb that opens Settings > Bluetooth); draw the row only when the
  board's requests list has it. Request for `launcher-dev`.
- **Shared BlueZ library:** Mesh Hop, mmWave Radar and now Atlas each carry a backend; extract `apps/_common/bluez` as its own task.
- **P2:** NavLink waypoints (writes in a separate module, on an explicit user action), the Places UI, the Nordic UART sky plot (P1b).
- Not seen on real hardware yet (P0 had a fix throughout): the "no fix" and "last known" statuses, a reconnect after the T114 restarted,
  went out of range or slept, a phone holding the T114; `tests/BOARD-TESTS.md` lists the owner's tests.

### Design QA, first round (2026-12-06, 0.3.0~draft.2)

Owner rulings of 2026-12-06, as the Controller gave them:
- **"Shorter words"**: the Settings row "Position source" is **Source** (values Auto, USB, Bluetooth), the row "Bluetooth GPS" is **Device**, the page
  titles are **GPS source** and **Choose device**, the section of the device list is **Paired devices**. **Open point for the owner:** the title "Choose device" is cut by the toolkit's title area at 640x480 and 480x480 ("Choose dev..."; "Bluetooth GPS" was cut the same way), so the page is titled **Device** (as its Settings row) until the owner picks another short word; "GPS source" fits. No fixed string is cut at any QA size
  (640x480, 800x480, 480x480, 720x720, 480x640, 480x800, 480x320, 320x480; the scenes say `expect whole` for them); a cut device name is user data and fine.
- **"Yes, add None"**: the Bluetooth-off page and every problem-state page keep a **None** row when a device is chosen, so it can be cleared (`ble_choose.cpp`,
  unit tested, scenes `choose-btoff`, `choose-nobt`, `choose-unpaired`).
- **"Plain words + accept sign"**: "It does not offer a position." replaces the Location and Navigation wording (proposed string). **The Bluetooth sign on the chip
  (blue link up, grey not) is accepted** by the owner as drawn, although blue and grey alone are not a full signal: the bars and the "!" also show the state.
- Done for the QA findings: the choice rows (GPS source, Choose device, None) carry the **white dot** of a row that acts (D-45), as "Map shows"; the speed in the
  Position card drops the "(m/s)" part in the two-column layout and on a card narrower than 360 px so it never wraps (both the USB and the Bluetooth page, D-18);
  a notice breaks at a blank (a name such as T114-GPS stays whole), its plate has more side padding and rounder corners than a pill; the narrow set is rendered at
  ppmm 630 (the scene guide), not 667; the QA hand-off has the `notice` and `nocontract` renders.

### Design QA, owner rulings on draft.2 (2026-12-06)

- **2026-12-06: the device page title stays "Device" (owner).** The owner answered "Keep Device" to the Controller's question about the page title that the
  toolkit's title area cuts at 640x480 and 480x480 when it reads "Choose device".
- **2026-12-06: the transient connection notice may overlay the Status card (owner).** The owner answered "Accept as is" to the Controller's question
  about the notice ("Bluetooth GPS connected: ...", 4 s) drawn over the bottom of the GPS status page.
- **2026-12-06: the drawn follow button and GPS chip are accepted (owner).** At 480x320 and 320x480 the follow button is drawn 5.2 mm and the GPS chip
  4.1 mm high, each with a 7 mm hit area; the owner answered "Accept".

### Board test finding on seveninch (draft.2, fixed in 0.3.0~draft.3)

On the GPS source page the line under the list kept describing Auto while USB or Bluetooth was highlighted. It now follows the highlighted row, whatever moved
the highlight (Up / Down, a tap, the first open with the row in use highlighted). One text per row (`gps_source_description`, unit tested; the scene
`qa-ble-settings` walks the three rows by keys and by a tap). The two new texts are proposed strings.

### The GPS chip on the seveninch's real screen (0.3.1~draft.1, 2026-12-06)

Owner, looking at the 7 inch 800x480 panel at display scale 1.5x: "that GPS status pill is weird, satellite dish is small, bluetooth symbol is flattened".
**Root cause**, two things in `atlas_chip.cpp` of 0.3.0:
1. The plate's width was taken from the map's zoom buttons (1.5 plates plus a fixed room for the sign), not from what the chip holds. The dish took what the
   bars, the "!" slot and the sign left over: on a small panel the three bars and the sign (their sizes follow the plate's height) already used the width, so the
   dish was squeezed to about 11 px in a 26 px high plate. On the PC renders (a denser panel, a wider plate) the same code looked fine, so the PC scenes did not show it.
2. The Bluetooth rune was drawn in a box 3/8 of H wide and H high from a drawing that is 16 units wide and 24 high: one axis scaled 0.023 H per unit, the other 0.042 H, the
   rune squeezed to 56 % of its width ("flattened").
**Fix:** the measures are a function of the plate's height only (`atlas::chip_geom`, unit tested): the dish is H high, the bars, gaps and the "!" are fractions of H, the rune is
drawn at one scale on both axes (90 % of H high), the width is the sum of the parts and their padding, and the plate is at least three quarters of a hit square high (at most
36 px for that rule). Meaning unchanged; the owner-accepted blue / grey sign stays; the hit square is as before (44 px high on the small panels, 79 px on the deck).
Renders before and after at 800x480 @ 520 px per 100 mm (the 7 inch panel, scale 1.5x), 480x320 and 320x480 @ 630, and the deck: `pkg-out-atlas-p1/qa-chip/`; scenes `qa-chip-*`.

### The chip's plate, the status page gap and the accuracy sign (0.3.1~draft.2, 2026-12-06)

Seen on the seveninch's real screen with 0.3.1~draft.1: a darker rectangle behind the Bluetooth sign, the "3D fix" line right under the chip's border, "+-12 m".
- **Darker rectangle, root cause:** the plate was filled at 80 % opacity (the engine's zoom buttons are too, and 0.3.0 did the same). The map shows through a fifth of the
  way: where a tile edge, a road or a dark area lay under the right part of the chip, that part looked like a rectangle of another shade, as if the sign had a tile of its own.
  It does not: the chip is one drawing in one event (the object has no child, and the sign is lines only; nothing but the plate is filled except the bars and the "!").
  The PC scenes did not show it because the fixture map is flat under the chip. **Fix:** the plate is opaque (LV_OPA_COVER). `tests/tools/check_chip_plate.py` reads the shots of
  the `qa-chip-*` scenes and fails when the first and last row inside the plate's outline are not one exact colour; on the draft.1 shots it fails for all 24, on draft.2 it passes.
- **Gap:** the card's headline wraps under the chip and the wrapping row had no row gap; it has half a card gap now.
- **Accuracy:** "+-" is the core's plain ASCII text, not a design choice (the tests and `position.state` knowledge use it). The page now draws the plus-minus sign (U+00B1) when the label's font
  (the builtin Montserrat copy with the launcher's DejaVu Sans behind it) has the glyph, else it stays "+-" (checked at run time, `lv_font_get_glyph_dsc`). The builtin Montserrat has no U+00B1; DejaVu Sans does.

## Places, P3 (0.4.0~draft.1, 2026-12-06)

Design: the owner-approved canvas (launcher report 063 sections B4, C3-C5, P3; the canvas "Atlas P3 Places"). Rulings recorded here as the owner gave
them to the Controller, in the owner's own words where they were words:

- **"Accept 1-5"** (1) Map menu = a visible Menu button + Ctrl+O + a 3 s hold. (2) "Send to T114" is **absent** in P3: no row, no button; only the
  grey 24-byte name note stays. (3) Import duplicates: skip when the name and the position (within 5 m) match a stored place, counted "Already
  here". (4) Unknown GPX tags are dropped; only name, position, elevation, time, symbol and note are kept; the original file is never changed.
  (5) No undo for delete: it asks first with the focus on Cancel; one backup, `places.gpx.bak`.
- **"Accept 6-10"** (6) Default name "Place 7" (the next free number). (7) Add here without a position refuses and says why, offers "Add at centre";
  a last-known position is never treated as a fix. (8) Markers: no clusters, dots below zoom 14, names from 14, names dropped when more than about
  30 places are in view, 2000 at most, a 7 mm hit area. (9) Search only with a physical keyboard; touch users get Sort by Name. (10) Export goes to
  the first USB stick or card, else the home folder; a "Where" row changes it.
- **"Add only; Import/Export in the menu"**: the list's bar has only **Add**; Import and Export live in menus (so more rows are visible at 480x320).
- Earlier rulings kept: Places is a **page** from the Map menu (not a tab); GPX files are the canonical store in
  `~/.local/share/cyberdeckzero/places/` (a small sync file later); Atlas does no Bluetooth writes in P3; text entry is the toolkit's TextField
  (no virtual keyboard while a physical one is present); P1's "Shorter words", no cut fixed labels, the row rule (chevron opens a page, a dot acts,
  grey is information), Esc 9 mm, touch targets of 7 mm or more.

### What was built

- **Core (MIT, written fresh, no GPL code):** `place.*` (the model, the text rules: control characters, bidirectional marks and invalid UTF-8 out, names of 1
  to 100 characters, the default name, the 24 byte T114 cut), `places_gpx.*` (a small safe XML reader and the GPX 1.1 writer), `places_store.*` (the
  store, atomic writes, the backup, the damaged file, the 2000 limit, the import plan with the duplicate rule, sorting and search), `places_geo.*`
  (distance, direction and their words), `places_model.*` (what the pages decide: the sort cycle, counts, rows, the place page, the marker rules, the 3 s
  hold, a typed position, the Add here gate, the import preview, the export names and target, the GPX and folder browsers' rows), `places_text.hpp`
  (every fixed string), `places_demo.*` (the scenes' made-up places).
- **Pages (`src/ui`):** `atlas_places.cpp` (the list, the place page, the sheets, Add / Rename / Position / Delete), `atlas_places_io.cpp` (GPX import and
  export, the folder chooser), `atlas_markers.cpp` (the markers, the bubble, the Menu button, taps and the hold on the map).
- **The map markers.** The engine's marker layer draws the pins (kind WAYPOINT, red), the grown selected pin, and the labels (31 bytes). What the engine
  cannot do, the app does: **no zoom rule** (the app swaps the kind to the engine's small GENERIC dot below zoom 14 and switches the names off with
  `cp0_map_markers_label_zoom` when more than 30 places are in view, the selected one never labelled by the engine), **no bubble** (drawn by the app in its own
  layer over the map: name, distance and direction, a tap on it opens the place), **no tap on a marker** (the app projects the places with the
  same Web Mercator numbers the position dot uses and takes the nearest within a TARGET wide circle), **no hold** (the app polls the pointer: 3 s
  without moving more than a quarter of a touch square; a ring fills from half a second). These are limits of the engine, not requests: nothing in the
  launcher was changed.

### Departures from the canvas (and why)

- **Import and Export in the menus, not on the bar** (owner ruling above). They are rows of the Map menu ("Import GPX", "Export places") and of the list's options
  sheet ("Import GPX", "Export all places", after a row's own actions), so every path is reachable by touch without the hold.
- **The symbols** (pin, flag, home, camp, parking, cafe) are **not drawn**: the engine's marker layer has five fixed kinds and the toolkit's list rows have
  no icon. Every place is the engine's pin (a dot below zoom 14). The GPX `sym` text is kept as it is and exported unchanged. Open point for a later version.
- **The Sort row is the first row of the list** (it scrolls with the list); the canvas keeps it fixed above the rows. The count and the hint line are fixed above the list.
- **No search icon in the field**; the placeholder says "Search".
- **The place page:** the head (name up to two lines, distance, note up to two lines, the T114 note) is fixed above the list of rows; the canvas scrolls the whole page. The
  note shows two lines then dots (the toolkit's list rows are one line). **Delete** shows the word "Asks" in red where the canvas draws a red dot (the list has one dot colour).
- **Edit position** uses buttons (Use map centre, Use my position, Cancel, Save) in a row under the field, as the API key page does; the canvas draws dot rows.
- **Import preview:** the counts are lines of text and the two actions are list rows ("Import 38", "Cancel") instead of two buttons, so the keyboard has one focus.
- **Menu rows show their key letters only with a physical keyboard** (as the canvas shows them for the list's sheet); the canvas draws them on every Map menu frame.
- **Reading places** has no progress bar: the count line says "Reading places...   1200"; the bar has no toolkit widget here.
- **`places.sync` is not written in P3.** "Place n" is the number after the highest stored one, so deleting the highest frees its number (the canvas's rule D6, as written).
- **Added strings** (not on the canvas): "Import GPX", "Export places", "Export all places" (the menu rows), "Use this folder" and "Folder" (the folder chooser of Export > Where),
  "Asks" (Delete's marker), "It is bigger than 16 MB. Nothing was changed." and "It has no places. Nothing was changed." (two more import errors), the damaged and unreadable
  `places.gpx` notes, "Cannot save: read-only" for a failed save (the canvas lists it among the notices), "Point: <lat>  <lon>" in the hold's Add dialog.

### Rules in the code (what the tests pin)

- **Limits.** 2000 places (store, markers, import); a GPX file of at most 16 MB; the reader holds at most 20,000 waypoints (the rest are only counted, "Over the limit");
  element depth 64; names 100 characters; notes 2000 bytes; symbol text 64 bytes.
- **Saving.** Every change writes the whole `places.gpx` through a temporary file, `fsync`, `rename`, after copying the old file to `places.gpx.bak`. A write that fails
  leaves the memory and the file as they were (the page says "Cannot save: read-only"). A file that cannot be read as GPX is copied to `places.gpx.damaged`; a file that
  cannot be read at all, or is over the limit, is never replaced (saves are refused).
- **Duplicate rule (import).** Same name (trimmed, ignoring ASCII case) and within 5 m of a stored place, or of an earlier place of the same file; a nameless waypoint is
  compared with the places that have a default name. Importing a file twice adds nothing the second time.
- **Add here** needs a 2D or 3D fix that is not stale and not older than 10 s; elevation only from a 3D fix.

### Strings (every fixed string is in `src/core/places_text.hpp`)

| Where | String |
| --- | --- |
| Titles | Places, Place, Position, Import, Export, Folder |
| Map menu | Map (title) / Places (47), Add here, Add at map centre, Import GPX, Export places, GPS status, Follow me / Esc closes |
| Hold sheet | This point: 12.345600, 65.432100 / Add place here, Add at my position, Places (47) / Esc closes |
| List | Add / Sort: Nearest, Name, Newest / Search / 47 of 2000 places, 3 of 47 match / Hold 3 s: options, Ctrl+O: options / No place matches. |
| List states | No position, so no distances. Sorted by newest. / No places yet; Add one from the map menu or with Add, or import a GPX file. Places stay on this device. / Reading places... / places.gpx was damaged; a copy is kept next to it as places.gpx.damaged. |
| Options of a row | Show on map, Rename, Edit position, Export this place, Delete (Asks), Import GPX, Export all places / Esc closes |
| Place page | Latitude, Longitude, Elevation (412 m, unknown), Created (2026-12-05 21:56, unknown), NOTE / Show on map, Rename, Edit position, Delete / The T114 keeps 24 bytes. It shows: <cut>. Atlas keeps the full name. |
| Delete | Delete <name>? (Delete this place?) / It is removed from Atlas. A copy on the T114 is not touched. / This cannot be undone. / Cancel, Delete / <name> deleted |
| Rename | Rename / Up to 100 characters. / A name is needed. / Cancel, Save / Renamed |
| Add | Add place / Your position: 12.345600 N  65.432100 E (Map centre: ..., Point: ...) / Elevation 412 m, accuracy 8 m. (No elevation.) / Cancel, Add / Place 7 added |
| No position | GPS is off: The GPS is off. Turn it on in Settings > GPS receiver, or add the place at the map centre. / No position yet: Waiting for a fix. Try again in a moment, or add the place at the map centre. / Position is old: The last fix is more than 10 s old. Try again in a moment, or add the place at the map centre. / Add at centre, OK |
| Full | Places are full / 2000 places is the limit. Delete some places, then try again. (list: 2000 is the limit. Delete some places, then add more.) / OK |
| Position | Latitude, longitude / Two numbers, latitude then longitude. Example: 12.3456, 65.4321. Signs or N S E W. / Use map centre, Use my position / Not a position. Use two numbers: 12.3456, 65.4321. / Latitude must be from -90 to 90. / Longitude must be from -180 to 180. / Position changed |
| Import | Where is your GPX file? / Only .gpx files are shown. / No folders or .gpx files here / 38 places, 9 skipped (9 skipped: the list is full) / New, Already here, No position, Over the limit / Only places are read. Tracks, routes and extra tags are left out. The file is never changed. / Import 38, Cancel / Reading file, Esc cancels / 38 places added, 9 skipped |
| Import errors | Cannot read this file: It is not a valid GPX file, or it is damaged. Nothing was changed. (It is bigger than 16 MB. Nothing was changed.) / No places in this file: It has tracks or routes only. Atlas reads places (waypoints) for now. (It has no places. Nothing was changed.) |
| Export | A GPX 1.1 file with name, position, elevation, time, symbol and note of each place. / What (All places (47), a place's name), Where (USB stick, Home folder, a path), File, Save file / Use this folder |
| Export result | Saved: 47 places on the USB stick as places-2026-12-06.gpx. / 1 place in the Home folder as cafe.gpx. / Cannot save the file: The stick is full or read-only. Nothing was written. Choose another place. |
| Notices | Cannot save: read-only |

### Engine and launcher limits found (nothing was changed in the launcher; no request is open)

- The marker layer has five fixed kinds (no symbols), no zoom rule, no tap on a marker, no bubble and no selected state beyond a larger pin: the app does the rest (above). A marker label is at most 31 bytes.
- `CompactList` has no row icon, no red dot, no hold event and rows that are one line: the symbols, the red delete dot, the 3 s hold on a row (the app polls the pointer) and the multi-line note of the place page are the app's.
- The headless harness cannot press at a point of the map: the hold on the map is checked by the unit tests of the tracker and, in the scenes, by Ctrl+Alt+H (demonstration mode), which opens the same sheet at the map's centre.
- The demonstration GPS and map are the fixture's (an invented point inside the synthetic tiles); the renders therefore show that point's numbers (as the earlier GPS renders do). Every file this version adds
  (`tests/fixtures/places/*`, the unit tests, the docs) uses made-up places in the open sea.

### Verified and not verified

- Verified on the PC: 32,868 checks (plain, ASan + UBSan, TSan: 0 failed, none skipped); 126 Places scenes at the QA sizes, 480x320 and 320x480 (`expect whole` on the fixed words of every page, `expect text` inside dialogs and sheets), `i-notice` and `j-nocontract`.
- Not verified: anything on a board (the touch hold on a finger, the feel of the markers, a real USB stick, a real Zero 2 W reading 2000 places), the crosshair's look over the dialog (the dialog covers the middle of the small screens), Bluetooth (not used).

### Design QA, first round on Places (0.4.0~draft.2, 2026-12-06)

Owner rulings, as the Controller gave them (the owner's picks, quoted):
- **"Accept"**: the Menu button and the GPS chip are drawn 5.2 mm with a 7 mm hit area at 480x320 and 320x480.
- **"Chevron on GPS status; no marker on Cancel/Back"**: the Map menu's GPS status row (it opens a page) is a chevron row, not a dot; the import preview's Cancel row and the browser's "Back to the start" row have no marker.
  ("Up one level" keeps the chevron it has in the map importer's browser: not named in the ruling.)
- **"Accept as is"**: a short notice may cover a row's text, as in 0.3.0.
- **"No hint, Menu button is enough"**: the map has no hold hint line.
- **"Accept"** (round 2): the place page of a long-named place shows only 3 rows under its head at 640x480 and 800x480 (the head is fixed above the list). (Round 1 had noted this as not raised with the owner.)

Fixed for the QA's findings: D-18a the T114 note wraps (five lines at most) and its cut has no stray blank before the full stop; D-18b Edit position's Save row at 480x480 (the column's row gap is tighter);
D-18c a list is a whole number of rows high, so no half row shows at its edge (the "dash" under the note was the top of a scrolled row); D-39 with the on-screen keyboard, Edit position hides its hint and its four buttons (an error stays visible) so
nothing of the page lies under the keyboard: the field stays, the keyboard's own Enter saves, its Esc and the header's Esc cancel (no room for a button row above a keyboard that is half the screen); the buttons are two to a row; D-45 the chevrons above; D-01 the three `map-cjk` scenes render (the scene file's `env` line takes one word, so the CJK scene selects its place as `#1`, the first stored; the PC has no CJK font in its resource folder, so the PC renders show the CJK characters as boxes, as the 0.3.0 CJK renders do: the board has the launcher's Noto Sans CJK).

### Design QA, second round on Places (0.4.0~draft.3, 2026-12-06)

Owner rulings, as the Controller gave them (the owner's picks, quoted):
- **"Put the two buttons above the field"** (D-28): on Edit position, Use map centre and Use my position lie above the field, so they stay reachable by touch while the on-screen keyboard is up; Cancel and Save go
  (keyboard Enter saves, keyboard Esc and the header's Esc cancel).
- **"Yes, Enter saves"**: a short caption "Enter saves" above the field while the keyboard is up. It is the field's label on Edit position (it reads "Latitude, longitude" again when the keyboard goes); where the label's line does not fit above the keyboard (480x320) it is the header's title for that time and the message line of a
  text dialog (Add place, Rename); the same words in both places.
- **"Yes, same treatment"** (D-18): the Add place card (and Rename) with the on-screen keyboard hides its info lines and its button row; keyboard Enter adds (saves), Esc cancels. The Add card has no fill buttons.
- **"Accept"**: the long-name place page shows 3 rows under its head at 640x480 and 800x480 (above).

Also fixed: the folder browser's grey value ("USB stick or card", a file size) is left out when it would cut its row's name ("usb0"); the Export File row shortens a name that does not fit in its middle (`places-...-05.gpx` at 480x480 and 320x480; nothing else could be done without a design change: a second line under the note costs a list row on those screens); the Saved dialog names the whole file.
- **Unfixed, by size:** Edit position with the on-screen keyboard at 640x480 (the deck's size): the keyboard takes 300 of the 480 px, 124 px are left, and the field (79 px, a 7 mm row) with its caption leaves no room for the 79 px fill buttons: they scroll above the field (a drag reaches them), the harness reports them cut. The deck normally has a physical keyboard. The other sizes fit.
New string: `Enter saves`.

### Design QA, third round on Places (0.4.0~draft.4, 2026-12-06)

Owner rulings, as the Controller gave them (the owner's picks, quoted):
- **"Reach them by drag, waive D-28 here"**: Edit position at 640x480 with the on-screen keyboard up: the two fill buttons are reachable only by a drag down (no room: 124 px above the keyboard for a 79 px field and 79 px buttons). Waiver recorded; the 640x480 deck normally has a physical keyboard.
- **"Accept"**: the "Enter saves" caption is the field's label at some sizes and the page's title slot at 640x480, 480x480 and 480x320 while the keyboard is up, as the toolkit's own dialogs do.

Fixed: at 640x480 with the keyboard up the field is whole with its top at the body's top (the body is scrolled to it for the first moments after the keyboard shows); the fills lie above it. The scene drags (`drag 0.5 0.20 0.5 0.46`) and then taps a fill at 640x480; before the drag it asserts the fills are not in view (`expect notext`), so a hidden problem cannot pass as "partly scrolled"; the other sizes assert `expect whole` for both fills.
The touch scene plays the walking GPS feed (the fix moves 12 m a second), so "Use my position" (the GPS point) differs from "Use map centre": the two fills' shots differ (checked by file comparison).

### Board test T10 on seveninch (0.4.0~draft.4) and 0.4.0~draft.5 (2026-12-06)

No test failed on the board; the findings, with the owner's rulings as the Controller gave them:
- **"Allow keys: Tab/Right moves to Delete, Enter confirms"**: in the delete dialog the focus starts on Cancel (a ring, blue from draft.8; Enter alone still cancels); Tab, Right and Down move it to Delete, Enter confirms; Left, Up and Shift+Tab move it back
  (`delete_dialog_key`, unit tested; the scene `place` walks it; the demonstration key Ctrl+Alt+Y is gone).
- **"Clear it on a typed move; Use my position sets it from the fix"**: editing the position by typing clears the place's elevation; Use map centre clears it; Use my position sets it from the fix when it is a 3D fix, else clears it; saving the unchanged text keeps it
  (`elevation_after_edit`, `PlacesStore::set_position(id, lat, lon, has_ele, ele)`, unit tested). The page shows a cleared elevation as "unknown" (the canvas's word), not "-".
- **Search and Sort:** typing "ca" with the highlight on the Sort row changed Sort. Root cause: the deck's keyboard maps F, X, Z, C to Up, Down, Left, Right in the navigation context, so the "c" arrived as Right on the Sort row and activated it (the
  letters were also taken for the search, so both happened). **Chosen:** while the list shows a search field (a physical keyboard) the input context is Text, so the navigation aliases are off on that page: letters are text, the arrows, Enter and Esc navigate, Ctrl+O and
  Ctrl+R stay; the context is restored when the page is left. Typing in the search field never triggers a shortcut (the map's P, N, [ and ] and the list's keys are ignored while a field edits). The scene `list-keys-search` types c, a (with key codes, as a real keyboard does), then f, x, z, and checks Sort stays Nearest.
- **Privacy:** the log no longer holds a position or a name: `place added (n of 2000)`, `place deleted (n left)`, `places: n read`, `export: n place(s) written`, `import: counts`; notices (which can hold a name) are not logged; no file path is logged. Checked by grep over the Places sources (no `lat`/`lon`/name/path argument to `log_line`).
- **"Accept"** (QA D-39 WARN): at 640x480 after the drag the field is half covered by the keyboard.

### Design QA on 0.4.0~draft.5 and 0.4.0~draft.6 (2026-12-06)

- **D-61, the reading:** in the delete dialog Enter confirms the button that has the focus, and the focus starts on Cancel (the safe default), per the owner's "Allow keys: Tab/Right moves to Delete, Enter confirms". So Enter alone cancels; Tab, Right or Down then Enter deletes.
- **D-36:** the delete dialog's keys ignore a key held with Ctrl, Alt or Logo (`delete_dialog_key_of`, unit tested): Alt+Tab stays the launcher's. No other Places key handler uses Tab (the app's own Tab / Shift+Tab tab switch already returns for Ctrl, Alt and Logo); the list's search context (Text) leaves Tab to the toolkit.
- Scenes: `delete-touch` taps Cancel (the place stays) and Delete (it goes) at every size; in demonstration mode the dialog's red button is named "Delete " (a blank at the end, nothing shows) so a scene can tell it from the page's own "Delete" row.

### Edit position by key: a fix after the board retest of 0.4.0~draft.6 (0.4.0~draft.7, 2026-12-06)

Board retest on seveninch: everything passed except one gap: Use my position and Use map centre had no key path (D-28: every function needs one); the focus stayed in the field. No owner ruling was needed beyond "every function has a key path".
**The key map chosen** (`pos_focus_key`, a pure function, unit tested; the scenes `edit-position-keys` and `edit-position-keys-osk`):
- The four buttons join the input group around the field, in the page's own order, top to bottom: **Use map centre, Use my position, the field, Cancel, Save**, with a ring (white in draft.7, blue from draft.8; the toolkit's keyboard-focus state) on the focused button.
- **Tab / Shift+Tab** step through them and wrap; **Down / Up** step without wrapping; **Left / Right** move between the two buttons of a row (the fills; Cancel and Save) and do nothing on the field, where they are the caret. **Enter** acts on the ring: a fill sets the field and returns the focus to it, editing (as a tap does), Cancel goes back, Save saves; in the field it begins editing, and while editing it saves ("Enter saves"). **Esc** ends the editing; with the ring on a button it leaves the page.
- **While the field edits** Tab, Up and Down also move out to the buttons: the toolkit's own text field steps the input group with them, and they are never letters, so no typed character is swallowed; this is consistent with the search fix (the Text context keeps the F X Z C aliases off, so those letters are typed). Left, Right, Home, End stay the caret's; Esc and Enter keep their meaning.
- With the on-screen keyboard up Cancel and Save are hidden and leave the walk (the keyboard's Enter saves, its Esc cancels); the walk is then Use map centre, Use my position, the field. At 640x480 the fills are then scrolled above the field: the ring can reach and use them by key.
**Other Places pages checked for the same gap:** the Add and Rename dialogs (Enter = the primary button, Esc = Cancel: both buttons by key), the delete dialog (since draft.5), the import preview, Export, the folder chooser, the row options sheet, the place page and the Map menu (lists: Up / Down / Enter) are fully key-reachable. **The Places list's Add button had no key**: it is now **Ctrl+N** (README). Not key-reachable by design: the 3 s hold (the Menu button and Ctrl+O do the same) and the zoom buttons' touch squares (the + and - keys).

### Focus ring: colour, room, gap (0.4.0~draft.8, 2026-12-06)

Design QA on draft.7: READY with three warnings, all fixed; the board retest on seveninch passed.
- **Owner ruling, in the owner's words: "Blue ring everywhere, incl. delete dialog".** The keyboard focus ring is the accent blue the toolkit's text field uses for its focus (`0x2D9CDB`, the home grid's selection blue; the toolkit keeps it private, so `pal::kFocus` in `atlas_util.hpp` repeats it, with that source named in its comment; no colour was invented). It is used on the Edit position buttons and in the delete dialog. The Add and Rename dialogs have no ring of their own: their buttons are touch-only (Enter is Save, Esc is Cancel, the toolkit's rule) and the focus ring there is the text field's own blue border.
- **Ring clipped:** the 3 px ring was cut by the button rows. It is now drawn inside the button (outline offset -3), so no container can clip it, at every size; the delete dialog uses the same inset ring.
- **Page gap:** with the on-screen keyboard up the body had no top padding and the top buttons sat flush under the header (y 57 against the header's 56 at 640x480, 64 at 720x720). The body now keeps a 6 px gap (ring width 3 plus a margin) there; when the ring is on a fill above the field, the page scrolls to the top (never past it), and back to the field when the ring returns.

### Rename selects the old name (0.4.1~draft.1, 2026-12-07)

- **Owner request, in the owner's words: "make Rename select the old name".** The Rename dialog opens with the old name selected, as Add place does with its default name: typing replaces it. Left, Right, Home and End deselect and move the cursor, Backspace clears, Enter saves, Esc cancels; an empty name is still refused with "A name is needed.". No earlier ruling about the Rename field's cursor or selection existed (checked in this file and the user guide). Code: `ask_rename()` passes `select_all = true` to `ask_text_dialog`.

## T114 waypoints, P2 (0.5.0~draft.1, 2026-12-07)

Send places to a T114, receive its waypoints, back it up to a file (launcher report 063, phase P2; design canvas "Deck Atlas P2 'T114 waypoints'", drawn
and sent to the owner for review). Phase A (this entry) is the core and the Bluetooth transport, with no screen; Phase B is the pages.

### Owner ruling (2026-12-07), quoted

- **"I agree with all your recommendations"** (the owner, 2026-12-07, answering the canvas, which gave a recommended option first for every decision and
  every per-screen question). It means:
  - **D1, entry points:** a T114 waypoints page in the Map menu (second row, key T), plus Send to T114 on the place page and in the Places list's row sheet.
  - **D2, "already there":** the same name cut to 24 bytes within 5 m (`kSamePlaceM`, the rule of import); no hidden ids in the GPX or anywhere.
  - **D3, firmware 0.10.0:** supported with the v1 messages (WP_PUT, WP_LIST), no time, and an amber notice in the preview.
  - **D4, marks made on the T114:** received marks keep their name "Mark n" and their time (as the created time).
  - **D5, delete on the T114:** not in P2. Atlas never deletes a waypoint on the device.
  - **D6, "Go to on T114":** later, not built (no navigation message exists in the code).
  - **D7, back up to a file:** in P2 (receive all, saved to a GPX file with the Export Where choice; Places unchanged).
  - **D8, routes:** not in P2 (P5 has them).
  - **And the recommended option of every per-screen question of the canvas.** Those that Phase A decides are applied below ("A"); those that are a
    drawing (the pages) are recorded for Phase B ("B"), so Phase B does not have to read the canvas again:
    - 1a: key T for the new Map menu row (B); the sheet may scroll by a row or two (B).
    - 1b: Send to T114 sits after Edit position on the place page (B). 1c: Ctrl+S sends from the row sheet, Ctrl+R on the T114 page receives although Rename is Ctrl+R in the
      sheet (B).
    - 2a: free space shown in bytes (KB) as HELLO reports it (A: the plan keeps `free_bytes`; B: the card). The battery line is shown (B); NavLink's HELLO has no battery: it comes from the
      Battery Service of the same device (open question below).
    - 2b: one device for GPS and waypoints, chosen on the existing GPS Device page (A: NavlinkBt takes the remembered address; B). A T114 held by another device: keep trying while the
      page is open, no "Try again" row (A: retry every 3 s, no limit).
    - 3a: a "Places on the map view" row (B); the All row shows only the count, the preview says what does not fit (A: No room). 3b: the button is "Next, n" (B).
    - 4a: the preview lists the cut name as the T114 will get it (A: `SendItem::cut_name`, `name_bytes` for "was 63 bytes"); Skipped is only "the same place twice in the selection" (A: no other
      reason to skip).
    - 4b: a send puts what fits and lists the rest as No room, no all-or-nothing (A: `plan_send`, first places in list order).
    - 4c: the old-firmware notice is amber text above the list, not a dialog (B; A: `ConfirmedSend::wp2()` and `HelloResult::wp2` tell the page).
    - 5a: Cancel without a confirm (A: `Client::cancel()` acts between requests, the places already sent stay). 5b: Stopping... then a result dialog (B).
    - 5c: the result is a dialog, not a notice (B). 5d: "Send again" goes back to the preview, never resends blindly (A: a retry builds a new plan against a new listing; the ones that arrived are
      "already there", the others keep their ids).
    - 6b: marks and new places are ticked by default (A: `RecvItem::ticked`); the places get the T114's name and symbol and keep the time as the created time (A: `plan_receive`).
    - 7a: the backup file is `t114-<date>.gpx` (B). 8a, 8b: "Go to" and its Stop row are not built (D6).
    - 9a: firmware older than 0.10.0 cannot take waypoints: say so and stop (A: `firmware_too_old`, `Outcome::FirmwareOld`, `LinkState::FirmwareOld`).

### What Phase A built (all in `apps/deck-atlas`, nothing in the launcher, nothing in the registry or `packages/`)

- `src/core/navlink_codec.*`: the NavLink v1 / v1.1 frames, stream reassembly, the waypoint records and the five messages Atlas speaks: HELLO, WP_PUT, WP_LIST, WP_PUT2,
  WP_LIST2. `encode_request` refuses every other type, so no delete, route, navigation, configuration, track or stream message can be built. HELLO's device identity is checked for
  length and dropped (no field holds it). A port, for this app, of `tools/navlink/navlink.py` and `lib/navlink/navlink.cpp` of the T114 firmware repository (MIT, OSRdesign, firmware 0.11.0;
  the two are one author's MIT code: this is a drift note like the one for Mesh Hop's BLE core; there is no entry in `docs/THIRD-PARTY.md`, which lists libraries).
- `src/core/navlink_plan.*`: the send preview (New, Name cut, Already there, No room, Skipped) and receive preview (New, Marks, Already here, No position), the mapping and the id rule.
- `src/core/navlink_client.*`: the session over an abstract `Transport`: `hello()`, `list_all()`, `send()`, timeouts and retries, cancel between requests, link-lost accounting.
- `src/core/navlink_bt.*` and `src/ui/atlas_navlink_bt.*`: the BlueZ transport (a state machine on `IBleGps`, and the factory that builds the real one), with the new `open_navlink`,
  `navlink_put`, `close_navlink` of `IBleGps` and their sd-bus implementation in `bluez_backend.cpp`.
- Tests: `tests/test_navlink_*.cpp`, `tests/fake_t114.hpp` (a scripted T114 and BlueZ), `tests/fixtures/navlink` (the firmware's byte vectors), and `tests/ble/run_mock.sh` (the real backend,
  transport and client against a mock BlueZ with a NavLink server written again in Python from the spec).

### Rules in the code (what the tests pin)

- **Writes only after a confirmed preview.** `Client::send()` takes a `ConfirmedSend`, which only `confirm()` can make, and `confirm()` is called when the user presses the preview's last button.
  The client has one place that writes bytes (`write_frame`), which refuses a put unless a send is running; `hello()` and `list_all()` write only HELLO and list requests (a test reads the types
  the T114 received). `tests/test_package.cpp` pins: the five type constants and no others in the codec, no delete / route / navigation names anywhere in the NavLink files, one `t.write(` in the
  client, one `"WriteValue"` in the backend (to the RX characteristic, with the NavPut operation), none in the Places sources.
- **Never delete, never pair.** Nothing in the code can delete a waypoint on the device. `IBleGps` has no pair, trust, remove, scan, adapter or agent call; the Bluetooth sources stay on the existing
  banned-token test (WriteValue is allowed in `bluez_backend.*` only, once).
- **The id rule** (documented in `navlink_plan.hpp`): `id = crc32("atlas:" + name cut to 24 bytes + ":" + round(lat * 1e5) + ":" + round(lon * 1e5)) & 0x7FFFFFFF`, 0 becomes 1; while the id is one the T114
  lists or one already given in this plan, add 1 (31-bit wrap, skipping 0). Bit 31 stays clear (device marks use it); NMEA-made ids (`crc32("nmea:" + name)`, also bit 31 clear) are another range that
  the rule only meets by chance and then avoids. A put on a listed id would overwrite that waypoint, so a plan is valid only against a complete listing (`list_complete`; `confirm()` refuses
  otherwise).
- **Same place** (D2): the name cut to 24 bytes, ASCII case ignored (as import does), within 5 m. Skipped (a duplicate inside the selection) is tested before "already there", whatever group the
  earlier one fell in. Known weak spot, as the canvas said: a place moved by more than 5 m, or renamed, is sent again as a new one.
- **Room:** the T114's `max_wp` (128, or 128 when HELLO says 0) minus what it holds, and its `free_bytes` against 1 + 19 + name + 4 bytes per waypoint (the longest form, so the estimate is safe; the
  device answers FULL if it still disagrees). Once one place does not fit, none after it is sent.
- **Batch size:** one waypoint per request by default (exact progress, the canvas' wording), up to 4 of the longest names (48 bytes each) in a frame of 240; `ClientConfig::send_batch` raises it and the
  client cuts a batch to what fits `max_frame`.
- **Link lost:** `SendResult::stored` is what the device confirmed; `unconfirmed` is the size of the request that was in flight when the link went (0 when the write itself failed). It may or may not have
  arrived: "7 of 12 sent" never over-reports, and sending again is safe (the plan is rebuilt, the same ids, the arrived ones are "already there").
- **One link, shared** (`navlink_bt.hpp`): NavlinkBt runs on its own `IBleGps` (a second sd-bus connection to the same bluetoothd), so it never takes the Bluetooth GPS's events. If the device is already
  connected (the GPS holds it, or the launcher's auto-connect) it uses that link and never disconnects it; if it connected the device itself it lets it go at the end, unless `keep_link` (the page sets it when
  the GPS is on for the same device). Notifications on the NavLink TX characteristic are switched off at the end.
- **States for the page:** Connected, Connecting, NotConnected, InUse, BluetoothOff, NoDevice, NotPaired, FirmwareOld. NotPaired also when BlueZ refuses the subscription or a write for authentication; FirmwareOld
  when the NavLink service is missing or HELLO says before 0.10.0 or without the waypoint feature.
- **Privacy:** no address, name, position or frame byte in any log line of the NavLink files (pinned by a test); HELLO's identity is not kept.

### Found, and not guessed

- **InUse is a guess.** A T114 held by another central stops advertising, so BlueZ's Connect fails like it does for a T114 that is off or far away. InUse is shown only when Connect's error text says "refused" or "busy";
  otherwise the state is NotConnected. The real error text is unknown until a board test with a phone holding the T114.
- **"No position"** (receive): a waypoint with a latitude or longitude out of range, or exactly 0, 0, is "No position". The 0.11 firmware refuses a mark without a fix, so the case should not occur; the canvas drew it.
- **Battery:** HELLO has no battery field. The canvas' battery line needs the Battery Service (0x180F) of the same device, which only the GPS session reads today.
- **MTU:** from the NavLink characteristics' `MTU` property (BlueZ 5.62 and later), 23 when missing (writes of 20 bytes, which the tests cover); the frame is cut and written in order with a response each, so
  a stack that does not support prepared writes is not needed.

### Not in Phase A

The pages and scenes (Phase B), the on-screen texts of the canvas (Phase B adds them to a strings header the way `places_text.hpp` does), the board tests (the T114 on seveninch: a NavLink pairing
and a real send), Go to on the T114 (D6), delete (D5), routes (D8), STORE_DIGEST (feature bit 9 is read and ignored).

## T114 waypoints, P2, phase B: the pages (0.5.0~draft.2, 2026-12-08)

Phase B puts the pages on the reviewed phase A. Nothing is published (draft, no `packages/` file, no registry entry). Built exactly as drawn in the canvas and as decided above, with the owner's ruling "I agree with all your recommendations"
applied to every per-screen question marked "B" in the entry above; the departures from the drawing are listed here with their reasons.

### The owner's review of phase A, applied now (the owner, 2026-12-07)

1. **Battery line** on the T114 page only when the Bluetooth GPS session of the same device gives the battery (`t114_battery()`: the GPS is on, its address is the chosen T114's, its link is live, it has read the Battery Service); otherwise there is no Battery line (no NavLink request carries a battery).
2. **Batch size** stays at one waypoint per request (`ClientConfig::send_batch = 1`), so the progress is exact and "sent" never over-reports.
3. **No position** is a waypoint whose latitude or longitude is out of range or exactly 0, 0 (`plan_receive`; Back up leaves such a waypoint out of the file the same way).
4. **Same place** ignores ASCII case, as import does (`navlink_plan.cpp`, folded names).
5. **In use by another device** is shown only when Connect's error says "refused" or "busy" (a guess until a board test with a phone holding the T114; `tests/BOARD-TESTS.md` T11 step 3 asks for the real error text).

### What the pages are

- **Entry points (D1, 1a, 1b, 1c):** Map menu row **T114 waypoints** second, after Places, with key T (on the map too); **Send to T114** on the place page after Edit position (Ctrl+S) and in a Places row's options after Export this place (Ctrl+S on the highlighted row; Ctrl+R stays Rename there and is Receive on the T114 page). The sheet scrolls by a row or two where six rows do not fit (the toolkit's sheet does it).
- **The T114 page (2a, 2b, 2c):** the link card (name, state in its tone, and when connected firmware, "n of 128", free space in bytes (KB) as HELLO says it, the battery when the GPS session gives it), three rows with chevrons (Send places to T114 with the number of places, Receive from T114 with the number on the T114, Back up the T114 to a file), dimmed unless
  connected (half opacity); a press on a dimmed row says why: a **notice** with the state's one line for Not connected and Connecting (2b), a **dialog** for Bluetooth is off, No T114 chosen / Not paired, In use by another device (with Try again) and Firmware too old (the edge dialogs of 9a and 9b). One device for the GPS and the waypoints (2b: chosen on the existing GPS Device page);
  a T114 held by another device is tried again every 3 s while the page is open, no Try again row (the Try again of the dialog restarts the attempt at once). Ctrl+S / Ctrl+R / Ctrl+B open the three actions.
- **Send (3a, 3b, 4a to 4d, 5a to 5d):** choose (All places, Places on the map view, Pick places, with the line "<name>: connected, 8 of 128" and the key at the bottom), the pick list with boxes (a tap or Space ticks, Ctrl+A all or none, Cancel / All or None / Next, n, Next dimmed at 0), then **always the preview**: Atlas reads the T114's whole list first ("Reading the T114", Cancel), then
  the card with the five counts of `navlink_plan` (the numbers on the screen are the plan's, pinned by `tests/test_t114_model.cpp` on the canvas' own examples), the amber notices (room: "Room for 2 only. The first 2 are sent, in list order. Delete waypoints on the T114 to make room."; firmware 0.10.0: "T114 firmware 0.10.0 keeps no time. Places are sent without it. Update to 0.11 to keep it."), the groups (a cut name shown as the T114 will get it with
  "was 63 bytes", No room in red, Skipped "twice"), Cancel and **Send n** (dimmed when nothing is to be sent; focus on Send, on Cancel when it is dimmed). Sending shows the bar, "7 of 12", the name now, Cancel (Esc): cancel is between two places, without a confirm; "Stopping..." then the result **dialog**: Sent ("12 sent, 2 already there, 1 skipped."), Cancelled, **Link lost** ("7 of 12 sent; the rest was
  not sent. Sending again is safe.", Close | Send again: Send again waits for the link, reads again and shows a new preview, never resends blindly), No room on the T114 (the T114 answered FULL), Send stopped (any other end). After OK the T114 page counts again.
- **Receive (6a to 6c):** reading, then the preview with ticks: New and Marks made on the T114 ticked (a mark keeps "Mark n" and its date, shown; "no date" on 0.10.0 with the amber note), Already here and No position greyed without a box; None / All, **Add n to Places** (one atomic save of the store, the T114's name and symbol, the time as the created time), the result dialog "5 added to Places. 2 already here, 1 without position."; Places full: the button is dimmed and an amber note says so; an empty T114: "Nothing to receive".
- **Back up (7a, 7b):** What / Where / File / Save file, the Where choice is Export's (`prepare_export_target`, the same folder chooser), `t114-<date>.gpx` (a name that exists gets -2), reads the whole list, writes the GPX of every waypoint with a position, Places is not touched; the result and the failure dialogs are Export's words ("Cannot save the file ... Nothing was written.").
- **Rules kept:** preview before every write (the one `Client::send()` call is in `t114_do_send`, with the `ConfirmedSend` that `confirm()` makes there; a test pins it); never delete, pair, trust, remove, scan or power; keys do everything; 7 mm hit areas; the blue focus ring; plain short words.

### Departures from the canvas, and why

- **Check boxes** are the characters U+2611 / U+2610 in front of the name (the toolkit's list has no box widget; the glyphs come from the DejaVu face behind the toolkit's). The drawn blue box with a white tick and the symbol icon of each row (flag, pin...) are not built (Places draws no symbols either).
- **The card** puts the line under the headline ("of 15 places", the state) beneath it, not at its right; it uses two columns only when every line fits half the card and one column otherwise (320 px wide, or a big text size), and, on the T114 page, joins the name and the state in one line when the three rows would not otherwise be in view.
- **Shorter row words** where the full ones would be cut with dots when the row is selected (bold) at a big text size or a narrow screen: "Send places" (480x480), "Back up to a file" (480x480, 480x640, 320x480), "Map view", "Pick"; chosen by measuring the row (`t114_label`), so the full words show wherever they fit.
- **Tight screens (480x480, 480x320):** the previews keep the counts and the amber notes whole; when a group's name and one item would not otherwise be in view the card gives up its zero counts and puts its headline and its second line on one row, and when even that leaves no room the list stays hidden (the counts are the preview); lists with two row heights (a group's name is shorter than an item) are as high as the whole rows that fit at the first view; a list that scrolls still shows a row partly at one edge, as every scrolling list of the toolkit does.
- **The note "Pair the T114 in Settings > Bluetooth..."** under the three rows is drawn only when the list leaves room for it (it is also the card's help while the T114 is not reachable, and in the user guide).
- **The bottom line of the choose page** is drawn as the canvas; its key hint "Ctrl+S send" shows only with a physical keyboard (like every key hint of Atlas), and the pick page's "Space picks" the same.
- **The buttons' first press.** A click on a button of a T114 page in the first 400 ms after the page was built is ignored: it is the release of the Enter that opened the page (the toolkit's keypad releases Enter on the object that has the focus by then), and a Send, a Cancel or a Close must never be pressed by that.
- **Ctrl+R and the keypad's echo.** The toolkit's keypad also sends a letter's raw code as an LVGL key (R is Right, T Left, W Up, E Down: the launcher's decision of 2026-10-05, Vinyl's `key_echo`): on the T114 page Ctrl+R highlights the Receive row first, so the Right it echoes opens the same row. T on the map is read from the keyboard event by the map (evdev codes), so the map does not move.
- **Strings the canvas did not draw (added, marked in `t114_text.hpp`):** the card states Not paired and Firmware too old (the canvas showed them as dialogs only); "Send stopped" and "Cannot read the T114" for the ends the canvas did not list; "No places yet. Add one first." and "No places in the map view." (a Send with nothing to choose); the result line also counts Skipped when there are some.
- **After a result dialog the T114 page** is shown whatever the page the send started from (the canvas: "After OK the T114 page shows the new waypoint count"); Esc on the one-place preview goes back to the place page or the list row it came from.
- **Receive's headline** counts what will be added now (the ticked ones that fit in Places), not what the T114 holds ticked.

### Not built (as decided)

Go to on the T114 and its confirm (D6, 8a, 8b); any delete on the T114 (D5); routes (D8); a "Try again" row on the page (2b); a second "Waypoint device" choice (2b); STORE_DIGEST.

### Risks (for the board test, T11)

The NavLink link to a real T114 is untested (authenticated pairing, MTU, the real answers); the "In use" text is a guess; one waypoint per request may take noticeable time for 100+ places; the check-box glyphs depend on the DejaVu face being installed (the launcher ships it; without it the row shows a blank box).

### Design QA of 0.5.0~draft.2 (0.5.0~draft.3, 2026-12-08)

Design QA returned BLOCKED on draft.2; the fixes and the owner's rulings:
- **D-18, the choose page's bottom line.** The count is always whole (owner: wrap or shorten, always show the count): the line is tried as "<name>: connected, 8 of 128" with the key hint, then without the name, and the key hint is dropped before the count is cut; at the narrowest the line is "8 of 128" alone. Scenes check it with `expect wholeif` at every size.
- **D-01 / D-55, CJK.** Scenes `qa-t114-cjk`, `qa-small-t114-cjk`, `qa-narrow-t114-cjk`: a CJK device name on the card and the choose line, CJK place names in the pick list, the preview, the progress ("Now"), the result dialog and the Receive list (the scripted T114's `cjk` token); the PNGs were looked at for missing-glyph boxes.
- **D-45, check boxes.** The owner, 2026-12-08: **"Accept as is"** for the T114 pick-list and Receive rows having the check box in the label and no row marker.
- **Header titles** are short: **T114** (the page) and **Receive**; the Map menu row keeps "T114 waypoints"; the Send and Back up titles are unchanged.
- **Leaving Atlas (owner ruling, 2026-12-08):** a send in progress is cancelled cleanly when the user leaves (the launcher hides the app, or tells it to quit): `t114_tick` cancels at once when `cdk::hidden()` or `cdk::quit_requested()`, and ending the T114 session waits (at most 1.5 s) for the request in flight, so what the T114 confirmed stays and nothing is half-written; shown again, the result says Cancelled. Test: `test_t114_model.cpp` `leave_cancels_cleanly` (a cancel with a request in flight, then every record on the T114 whole and the count equal to the confirmed one), the source pins in `test_package.cpp`, and the scenes `lifecycle-cancel` (hide, show, "Cancelled"). Atlas still declares no X-Background, so how the launcher treats a switch away is its own; both ways end in a Cancelled send.
- **D-78 / D-80:** the README and the Store gain T114 renders (14 to 17, demo data only).
- The wording "never a sliver" is corrected above.

### Board test of draft.3: the stick that was not one (0.5.0~draft.4, 2026-12-08)

- **Bug (seveninch):** `/mnt/cyberdeck` exists there as an empty root-owned folder with no stick mounted; the file browser's start places (`browser_roots`) took every folder under /media, /run/media and /mnt for a stick, so Where defaulted to "USB stick" and Save said "The stick is full or read-only".
- **Owner ruling:** only a stick that is really mounted is offered; else Where is the Home folder; a failed write says "No USB stick found. Choose another place." when no stick is mounted there.
- **Fix, one helper for everything:** `Lister::is_mount` (`PosixLister`: `/proc/self/mountinfo`, or a device id different from the parent's) and `browser_roots` leaves out a folder with nothing mounted on it. **Export of places (0.4.x) had the same flaw** (and the GPX import browser, and the map import browser): all four use `browser_roots`, so all are fixed together. `stick_gone()` decides the message of a failed save (Export and Back up the T114). Tests: `test_browser.cpp` (an empty /mnt folder is not a mount, a mounted stick is; the mountinfo parser with an escaped blank; the real lister), scenes `export-nostick`, `export-gone` (Places) and `backup-nostick`, `backup-gone` (T114), each in the three groups.
- Docs: "Receive again" offers only the places you unticked (board: 1 to add after unticking one); the README says "Multitasking: none (no X-Background); a send in progress is cancelled when you leave Atlas" (design QA D-66).

### 0.5.0 publish (2026-12-08)

Board round 2 on draft.4 passed and design QA was READY; the owner asked for the publish. The Back up page's header title is **T114 backup** (design QA D-11 WARN; the menu row and the T114 page's row keep "Back up the T114 to a file"). 0.5.0 drops the draft flag; the drafts' notes are merged in the CHANGELOG. Owner to-dos left in `tests/BOARD-TESTS.md` T11: a real power-off during a send, leaving Atlas mid-send, the real "In use by another device" error text.

## GPX tracks, P4, phase A: the core (0.6.0~draft.1, 2026-12-08)

Record a track from the GPS, keep it as a GPX file, draw it on the map, import and export tracks (launcher report 063, phase P4; design canvas "Deck Atlas P4 'GPX tracks'", drawn and sent to
the owner). **Phase A is the core and its tests only: no page, no scene, no map drawing, nothing visible.** Phase B is the UI. The T114 is not involved and the NavLink write path is untouched.

### Owner rulings (2026-12-08), quoted

- **"go with your recommendations"** (the owner, 2026-12-08, answering the canvas, which gave a recommended option first for every question). It means, for the eight questions:
  - **Q1, elevation chart:** none in P4; numbers only (climb, descent, lowest, highest).
  - **Q2, name:** the auto name **"Track YYYY-MM-DD HH:MM"** (`auto_track_name`, in the clock the app shows times in: UTC today, as Places' "Created"); rename later.
  - **Q3, Stop:** asks every time (Keep recording / Save / Discard). The core gives `stop(Save | Discard)` and the numbers for the dialog (`stats()`: points, distance).
  - **Q4, after a power loss:** the next start offers "Recovered a track from <date>, keep it?" (Keep / Discard). `TracksStore::recoverable()`, `keep_recovered()`, `discard_recovered()`.
  - **Q5, limits:** 200 tracks, 100,000 points per track (`kTracksMax`, `kTrackPointsMax`).
  - **Q6, colours:** blue 3 px and red 5 px, both with a white edge (Phase B).
  - **Q7, hide all:** a "Hide all tracks" row in the Tracks options, key H (Phase B).
  - **Q8, Atlas in the back but not closed:** the recording is paused with a gap and asked on return (`Recorder::leave_front()`, pause reason Away; Phase B asks).
- **Earlier decisions (D1 to D5 of the canvas), applied:** record from the GPS (USB or Bluetooth) only while Atlas is open and in front; a point every 5 s or 10 m moved, whichever comes first; none while standing still;
  a fix gap pauses the track (a new `<trkseg>`, never a straight line across); one GPX file per track in a Tracks folder next to Places; saved every 30 s while recording; the GPX files are the canonical store.
- **Assumptions of the canvas, kept (D5):** speed and distance follow the Units setting (a Phase B matter: the core is in metres and seconds); the time is the recorded time, without pauses; the climb counts changes above
  3 m (`kClimbFilterM`); "Already here" on import is the same name and the same start time; delete keeps one backup, `last-deleted.gpx.bak`; Export of all tracks is one GPX with many `<trk>`.
- **Write safety kept:** nothing here writes to a T114 or to the NavLink path; `tests/test_package.cpp` still pins the one write.

### What Phase A decided (mine, to be reviewed with the pages)

| Subject | Decision | Why |
| --- | --- | --- |
| **Fix gap** | No new valid fix for **10 s** (`kFixGapMs`) ends the segment; the state is WaitingForFix; the next fix opens a new segment. A loss under 10 s is only a longer step inside the segment. | It is the age at which Start refuses ("Position is old", the canvas' 10 s), twice the 5 s after which a fix is stale (`kStaleMs`), and ten missed fixes of a 1 Hz receiver. A shorter limit would cut the line at every tunnel mouth; a longer one would draw a straight line across a real loss. |
| **Standing still** | The 5 s rule needs at least **3 m** (`kRecStillM`) from the last recorded point; the 10 m rule needs 10 m. So a deck at rest (a metre or two of jitter) writes nothing, and the first step after a rest is recorded at once. | "None while standing still" needs a number; a receiver's jitter at rest is 1 to 3 m. The canvas gave none. |
| **Time of a point** | The receiver's UTC (RMC date and time) when it has one, else the system clock less the fix's age. | A receiver without a date still gives times; the track's times are never invented from nothing. |
| **Recorded time** | Per segment, last time minus first time, summed: pauses and gaps are out, a rest inside a segment is in. The live clock of the page (`elapsed_ms`) runs only while Recording and ends with the last fix of a gap. | "Time = recorded time without pauses" (D5). |
| **Name and file name** | The display name is the GPX `<name>`; the file is `track-YYYYMMDD-HHMMSS.gpx` (UTC start, `-2`, `-3` when taken). A rename rewrites the file (atomically). | Any script is a name; no file system trouble; the id is stable. |
| **Autosave file** | `<id>.gpx.rec` in the Tracks folder: a GPX text that is a valid prefix (header, `<trk>`, `<name>`, `<trkseg>`, points; segments closed when they end; the last one and the file never closed). The first save, and the first after any failure, writes it whole and atomically (temp file, fsync, rename); the others **append** only the new points (every 30 s, and at once for the first point). | An append is cheap (a 100,000 point track would be 10 MB to rewrite every 30 s) and a power loss can cut it anywhere; the reader's salvage mode takes every point whose `</trkpt>` is complete. A failed append may have written half: the next save is a whole write. |
| **Stop(Save)** | Writes `<id>.gpx` atomically, then removes the `.rec`. If the power goes between, the next start finds both and drops the `.rec` silently. A failed Stop(Save) changes nothing: the recording goes on, the data stays in memory. | No window with the points only in a file nobody lists; the user chooses what to do with a refusing disk. |
| **Recovery rules** | At the next start `recoverable()` salvages every `*.gpx.rec`: no point in it (a cut in the header, or before the first point), or its track file exists: removed silently. A file that cannot be read is left alone. The others are offered newest first (name, date, distance, time, points): Keep makes a real track (Full when there are 200: the `.rec` stays), Discard writes the one backup and removes it. | Q4. Nothing is saved without asking and nothing the user could want is deleted without a backup. |
| **Save failure** | The points stay in memory; one event per streak (`SaveFailed` with CannotWrite, DiskFull or NoStick, from the system's error), a retry every 30 s, `SaveRecovered` when it works, then a whole write of the autosave file. | The canvas' "Cannot save the track ... tries again every 30 s". |
| **Start refused** | GpsOff, WaitingForFix (no fix yet), OldFix (the fix is more than 10 s old), TracksFull (200), NoFolder, AlreadyRecording. | The canvas' three reasons plus the limits. |
| **100,000 points** | The track is saved and the recording ends (`PointsFull`, saved = true); if the disk refuses, it waits in memory and retries every 30 s (saved = false). | The canvas' "Track is full ... was saved". |
| **List without points** | The list reads every file once, with a reader that keeps the numbers and not the points (`keep_points = false`); the list is kept in step by the store's own changes. | 200 files of 10 MB must not be in memory; the Zero 2 W has 512 MB. |
| **Foreign files in the folder** | A file that is not GPX is renamed `<file>.gpx.damaged` and a notice names it (the canvas' 11c, the same rule as `places.gpx`); one that is too big, or cannot be opened, is left alone; a GPX file without a track (a copy of `places.gpx`) is left alone and not listed; a file with several `<trk>` is listed as its first track and says how many more it holds (a rename keeps them all). | Never destroy a file the user put there. |
| **Import** | `plan_import` gives the counts of the canvas' preview: New, Already here, No points, Too long (over 100,000 points), plus Over the limit (200, or beyond the 1000 `<trk>` one read keeps), and the ignored waypoints and routes. A file that cannot be read, is over 16 MB, or has no track at all (routes only) comes back as its own answer. Applying writes one file per track; a failure half way leaves the written ones and says how many. Without a start time "already here" is the same name and the same number of points. | D5. The source file is only read. |
| **Export** | One track: `<name>.gpx` (`export_name_one`, any script); all: `tracks-YYYY-MM-DD.gpx` with one `<trk>` each. Where comes from the caller (the Places Export's Where choice, a folder path), not from this module. Answers: Nothing, NoStick (the folder is not there), NoSpace (needed and free bytes, nothing written), CannotWrite, ReadFailed. | The canvas' dialogs. |
| **Map overlay** | `overlay_track()`: projection to screen pixels, radial decimation (half a pixel), Douglas-Peucker (1 px), culling of pieces outside the view plus 64 px; one polyline per segment run. | 100,000 points become a few hundred vertices. |
| **Version** | `0.6.0~draft.1` in `app.json` (`"draft": true`), `kVersion`, the package test and the changelog. | The drafts' rule. |

### Departures from the brief, and why

- **Export of all tracks is one GPX unless it would pass 15 MB;** then it is several files (`tracks-<date>.gpx`, `tracks-<date>-part2.gpx`, ...), because one file over 16 MB could not be read back by Atlas itself (the import limit). Two 100,000 point tracks are the example.
- **A second XML reader.** The track reader (`tracks_gpx.*`) is a second tokenizer next to the Places one: it shares the number, entity and name helpers (`gpx_xml.hpp`, thin exports from `places_gpx.cpp`, which is otherwise unchanged) and the time functions, but not the walk through the tree, so the Places reader keeps ignoring tracks exactly as before (a test reads every track fixture with both readers).
- **Local time.** The app shows UTC today (`created_label`); `auto_track_name(t, tz_offset_s)` takes an offset so a later local-time setting changes one argument.

### Tests (all unit tests, no board, no scene)

`tests/test_tracks_model.cpp` (distance, recorded time, average speed, the 3 m climb filter, lowest and highest, the box; hand-worked in `tests/fixtures/tracks/README.md`), `test_tracks_gpx.cpp` (the fixtures, file-level answers,
limits at exactly 100,000 and 100,001 points, 1000 tracks, every truncation of a file in strict and in salvage mode, hostile text, 3000 mutations, the golden text of the writer, a round trip, the Places reader still ignoring tracks),
`test_tracks_store.cpp` (save, list, ids, 200 limit, damaged and foreign files, rename, delete with the backup, failures that change nothing, export one, all, no stick, no space, in parts, import preview and duplicates and limits,
recovery rules, a real folder, a load on a thread), `test_tracks_recorder.cpp` (refusals, walking, driving, standing still, the gap, pause, resume, the back, the autosave rhythm, a failing disk, Stop, 100,000 points, a power loss
cut at every byte of the autosave file, a restart), `test_tracks_overlay.cpp`. `tests/fake_track_io.hpp` is the disk in memory with the failures of a card or a stick.

### Not tested, and what Phase B must know

- Nothing ran on a board; the real `PosixTrackIo` is tested on a PC folder only (no stick, no full disk: the error mapping of errno is read from the code).
- Whether the receivers on the owner's boards report altitude and a date on every fix (the canvas' open question): a fix without them gives points without `<ele>` or `<time>`, which the core handles.
- The reading speed of 200 files on a Zero 2 W card is unmeasured; the list is read on a worker thread like Places (the store is not thread safe: load into a store of its own, hand it over).
- Phase B calls, in order: at start `TracksStore::load()` (damaged notices) then `recoverable()`; every UI tick `Recorder::feed(sample_from_status(...))`, then `take_events()`; `leave_front()` when Atlas is hidden; `overlay_track()` for each
  shown track on every view change.

## GPX tracks, P4, phase B: the pages, the map lines, the scenes (0.6.0~draft.2, 2026-12-09)

Phase B puts the core of phase A on the screen: the Tracks list, the track page, recording (the start question, the REC chip, the Recording page, Stop, leaving and returning), the lines on the map, import and export of tracks, and every dialog the
design canvas drew. The T114 is not involved and the NavLink write path is untouched (`tests/test_package.cpp` still pins the one write). Nothing in the launcher; `cp0_lvgl` is unchanged (the map engine cannot draw a polyline, so the app layer does: see "Map lines").

### Owner rulings, quoted

- **"go with your recommendations"** (the owner, 2026-12-09), answering the canvas' eight questions, which gave a recommended option first. All eight recommendations are accepted and built as drawn: **Q1** no elevation chart (numbers only: climb, descent, lowest, highest); **Q2** the auto name "Track YYYY-MM-DD HH:MM";
  **Q3** Stop always asks (Keep recording / Save / Discard, Discard asks again); **Q4** a recording a power loss cut is offered at the next start, "Recovered a track from <date>: keep it?" (Keep / Discard); **Q5** 200 tracks, 100,000 points; **Q6** the map line blue 3 px (saved) and red 5 px (recording), both with a white edge;
  **Q7** "Hide all tracks" in the options sheet, key H; **Q8** Atlas in the back but not closed: the recording pauses with a gap and asks on return.
- **Kept from before (D1 to D5 of the canvas and phase A):** Tracks row in the Map menu (K), Record track (R), the REC chip on the map while recording, show or hide per track (off by default except the newest), the blue keyboard focus ring (`pal::kFocus`), the row rule (a chevron, a dot or grey information on every row),
  Esc one level back, every function by key and by tap, the title of every new page short enough to fit before the Esc.

### What was built (all in `apps/deck-atlas`)

| Piece | Files | What |
| --- | --- | --- |
| Words and numbers | `src/core/tracks_text.hpp`, `tracks_page.*` | every fixed string; distance, time, speed and height in both units; the list rows and their detail line; the track page's card; the Recording page's tiles and status; the chip; the start rules against the recorder's own order; the Stop, Leave, Return, recovery and trouble texts; the import preview counts and the notice; the export names and failures; the dialog ring's step. Pure, unit tested (`tests/test_tracks_page.cpp`) |
| Settings | `src/core/settings.*` | `tracks_on` and `tracks_off`: the user's show and hide choices (a track is shown by default only when it is the newest); forgotten with the track |
| List, options, keys, dialogs | `src/ui/atlas_tracks.cpp` | the folder's start (the read on the worker, then the recordings a power loss left), the list page, the row options (Ctrl+O, hold 3 s), show and hide, Hide all, the keys, `choice_dialog` (two or three buttons with a blue ring that Tab, arrows and Enter walk) |
| Track page | `src/ui/atlas_track_page.cpp` | the page as the place page is built, Rename (the old name selected, as in Places), Delete (what goes, one backup, focus on Cancel), Zoom to track |
| Recording | `src/ui/atlas_rec.cpp` | the recorder's tick (a sample of the position source every 100 ms), its events, the start question and refusals, Pause, Stop, Discard, Leave Atlas, "Recording was paused", Cannot save, GPS receiver lost, Track is full, the recoveries, the REC chip, the Recording page |
| Map lines | `src/ui/atlas_tracks_map.cpp` | the points of the shown tracks read on the worker; `overlay_track()` for the view, drawn in the GPS layer (white edge pass, then the colour pass) |
| Import, export | `src/ui/atlas_tracks_io.cpp`, `atlas_places_io.cpp` | the Places Import page reads a file's tracks too: the preview of both, the Import row's choice, the tracks of the file with their state, the import (places on the LVGL thread, tracks on the worker); the Export page of one track or all |
| Scenes (harness only) | `src/ui/atlas_tracks_demo.*`, `tests/tools/gen_tracks_scenes.py` | made-up tracks, a scripted walk on a clock that runs ahead of the real one (41:07 at the start), a disk that fails when told to; `qa-tracks-*` at eight sizes |

### Decisions of this phase (mine, for the owner's review)

| Subject | Decision | Why |
| --- | --- | --- |
| **Map lines** | Drawn in the app's GPS layer with `lv_draw_line` (round caps): a white edge pass 3 px wider than the line (1.5 px each side), then the colour pass, so a joint of the edge never covers the line; the edge is opaque white (the canvas' 85 % would show every joint of a polyline as a dot); a green dot with a white ring at the start. The widths are pixels (3 and 5), not millimetres. | The engine (`cp0_map.h`) has markers, the position dot and its controls, no polyline layer; the places' bubble and the dot are drawn the same way. No change of `cp0_lvgl`. A 3 px line is 0.27 mm on the deck's 11 px/mm panel: judged on the board (T12 step 12) |
| **Cache of the lines** | The polylines of a track are kept for one view (centre, zoom, scale, size) and made again only when the view or the points change; the recording's key includes its point count. A shown saved track's points are read on the worker and held (at most about 600,000 points together; past that the newest is not drawn and a notice says so); a hidden track's points are let go. | 100,000 points through the overlay on every frame of a drag would cost too much on a Zero 2 W; memory is 512 MB |
| **Marks** | The list row is the toolkit's one-line row: a mark (a filled circle: shown on the map; an open one: hidden), the name, the distance, a chevron. The mark is text, so it has the label's colour (the canvas drew a blue line sample, a grey dashed one and a red one). A tap on the mark (the first 7 mm of the row, or the width of its glyph) shows or hides; Space does the same on the highlighted row; the rest of the row opens the page. | The toolkit's list has one line and one colour per row; a list of our own would lose the ring, the keys, the scroll and the touch rules of every other list |
| **The second line** | The canvas' second line (date, distance, time, climb) is a line under the list for the highlighted row, in the longest words that fit. | Same reason; the numbers stay one key press away |
| **Recording row** | The first row while recording: the red-ish value REC, Paused or No fix (short, so the name keeps its room), the long words and the live numbers in the detail line. | "Recording" as the value cut the name at 640x480 |
| **Keys** | Zoom to track is **G** (the canvas said Z: Z is the deck's Left alias and would go back); Rename is Ctrl+R in the list, on the track page and in the sheet (the canvas gave Ctrl+R to Record too); **Record in the list is Ctrl+N** (the Add key of the Places list). R on the map echoes as Right on the map widget (the launcher's evdev code of R, as T echoes for the T114 key): the map pans an eighth to the right when R is pressed; an existing behaviour of every letter W E R T. | The keys of the canvas were proposals; the aliases decide |
| **Stop dialog** | Keep recording (Esc), Save (Enter), Discard (red): the ring (Tab, Right, Down / Left, Up, Shift+Tab, Enter) reaches Discard, which asks once more with the focus on Cancel. The toolkit's dialog has only Enter and Esc, so `choice_dialog` adds the ring: whichever button runs first closes the dialog and the later press of the toolkit's own Enter is ignored. | A key path to every button, no key that discards in one press |
| **Questions that must be answered** | "Recording was paused" and "Recovered a track" ignore Esc (a gap or a file that is not yours to drop); Enter takes the safe button (Resume, Keep). | A dismissed question would leave the recording in a state nobody chose |
| **Leave** | Esc on any tab while recording asks first (Stay has the focus). The launcher closing Atlas saves the track up to then (the destructor stops the recorder). The launcher hiding it (a launcher that keeps Atlas alive) calls `leave_front`; on return "Recording was paused" asks. Atlas sets no `X-Background`, so a launcher that closes it is the likely case: T12 step 7 finds out. | Q3 and Q8 |
| **GPS lost** | The dialog shows when the recorder says WaitingForFix and the USB receiver is gone (no device or no receiver on a USB source). A lost fix with the receiver there is the amber chip and the page only. | The canvas drew one dialog for an unplugged receiver; a tunnel is not an event to ask about |
| **Cannot save** | Shown once per streak; "Stop recording" opens the Stop question (its Save fails again while the disk refuses, so Discard is the way out, or free space); "Keep trying" says Atlas tries in 30 s; the page's right side says "Cannot save" in red; "Saving works again" when the recorder recovers. | The canvas' two buttons |
| **Import** | The preview's first rows are the buttons ("Import 6 + 3", Cancel) so Enter is Import at once; the Import row (Places and tracks / Places only / Tracks only) is shown only when the file holds both; the tracks of the file are listed under it (at most 40). A file without tracks is the 0.5.0 page, unchanged. Tracks are written on the worker (one atomic write each; 200 on an SD card are seconds), places on the LVGL thread. | The canvas had the Import row first and a toolbar last; a list's Enter should do the main thing |
| **Export** | The Places Export page, with What "<name>" or "All tracks (n)", the stick rule unchanged (only a mounted stick is offered), the track's file name `<name>.gpx` or `tracks-<date>.gpx`; the files are written on the worker. A stick that is gone or an empty folder says "No USB stick found: Plug in the stick, or choose Where > Home folder."; no room: "Not enough space" with the free and the needed sizes. | The canvas' texts |
| **Rename text** | "Up to 100 characters. The file name stays." (the canvas said the file name follows the name; the file is `track-<UTC start>.gpx` and a rename rewrites the name inside it, never the file's name). No word of the T114's 24 bytes in this dialog. | The id of a track is its file name and must not change |
| **File row** | The track page's last information row shows the real file name (`track-20261208-081412.gpx`); the canvas drew a name-derived one. | Same |
| **Times** | UTC, as every time of Atlas ("Created", the export file's date); the auto name and the page's "started 08:14" are UTC. | One clock; a local-time setting changes one argument (`auto_track_name`) |
| **Shown by default** | A track is shown when the user said so, hidden when the user said so, else when it is the newest. A new recording that is saved is set to shown, so the one before it (shown only by default) goes away from the map unless it was chosen. | "Off by default except the last saved" |
| **Version** | `0.6.0~draft.2` in `app.json` (`"draft": true`), `kVersion`, the package test. | The drafts' rule |

### Departures from the design canvas, and why

1. **One-line list rows, the mark as a glyph, the detail line under the list** (above): the canvas' two-line row with a coloured line sample is not what the toolkit's list can draw.
2. **The track page is the place page's build** (name, grey information rows, action rows with their dots and chevrons) instead of a grey card with two columns at the wide sizes; the numbers and their order are the canvas'. The amber "No elevation in this track." line sits under the date.
3. **Recording page:** the six tiles, the status line and the note as drawn; the tiles' second lines are left out at screen heights under 400 px (480x320), as the canvas did for its small size; the Time tile's note is shortened by width ("paused time not counted", "pauses not counted", "no pauses", or none).
4. **Keys:** G, Ctrl+N, Ctrl+R (above).
5. **Import preview:** the buttons first, the Import row second (above).
6. **The Stop dialog's three buttons** use the toolkit's three-button dialog: where the screen is narrow it lays them out as it does for every dialog (the canvas drew them stacked at 480x320 and 320x480; see the renders).
7. **Opaque white edge** on the lines (above).
8. **Away dialog:** the buttons are "Stop and save" (left) and "Resume" (right, Enter); the times in the text are UTC, like the app's others.

### Tests

Unit tests: `tests/test_tracks_page.cpp` (numbers in both units, the list texts, the track page, the Recording tiles and status and the chip, the start check against `Recorder::start` for every refusal, the dialog texts, the import card and the list of a file's tracks, the export names and failures, the show / hide choices in the settings and
their round trip), the new pins of `tests/test_package.cpp` (no Bluetooth, NavLink, socket or process in the Tracks pages; no log line with a name, a path or a position; the scripted walk and its environment variables only inside `#ifdef CDK_APP_DIR`; no `X-Background`; the page titles), 111,357 unit checks in all (56,981 of them the Tracks tests), 0 failed.
Scenes: `python3 -I tests/tools/gen_tracks_scenes.py` writes `qa-tracks-*` (six QA sizes), `qa-small-tracks-*` (480x320, ppmm 630) and `qa-narrow-tracks-*` (320x480, ppmm 630): 252 files, 672 renders, all PASS (with every other scene of the app: 716 files, 1,902 renders, 0 failed). The scene environment (harness only): `DECKATLAS_TRACKS` (tokens joined by +: sample, many, cjk, long, full, one,
noele, notime, near, import, damaged, recover, recover2, none; rec, rec-paused, rec-nofix, rec-gap, rec-short, rec-limit, walkon, late-fail, lost), `DECKATLAS_TRACKS_FAIL` (diskfull, readonly, nospace), `DECKATLAS_TRACKS_DELAY_MS` (a slow card), `DECKATLAS_EXPORT` (as for Places).

### Not tested without a board, and the risks

- A real walk: the real fixes' times, altitude and speed (a receiver that gives no date or no altitude gives points without them: handled, not seen); the 5 s / 10 m / 3 m rules on a real receiver's jitter.
- The widths and the colours of the lines on the glass; the REC chip's size; the 5 px red line on a 480x320 panel.
- A real power cut (the autosave file cut at every byte is a unit test; the recovery dialog is a scene), a really full disk (the fake disk and the demo disk), a pulled stick.
- What the launcher does on Alt+Tab: closes Atlas (the track is saved by the destructor, or the autosave file is recovered at the next start) or keeps it (`hidden()` then pauses the recording and asks): `hide` and `show` are scenes (`away`, `away-stop`), `close` is a scene (`lifecycle-close`); the real launcher is not.
- The speed of a long list on a Zero 2 W card (the folder is read on the worker, 200 files, numbers only) and of a long track on the map (decimated).
- The marks' tap area (7 mm of the row's left): the harness taps a label's centre, so the scenes use the options, the track page and Space; the tap on the mark itself was not run.
- Touch: every scene has a touch path except the mark's tap; the 3 s hold is run as `hold`.

## Wording: BLE GPS, not T114 (0.6.0~draft.2, 2026-12-09)

The owner's decision: the Bluetooth GPS can be any capable device, the T114 is just one, so the screens name the device and the feature **BLE GPS**. Changed (all in `src/core/t114_text.hpp`, `places_text.hpp`, `places_model.cpp`, `t114_model.cpp`, `src/ui/atlas_t114.cpp`): the Map menu row **BLE GPS waypoints** (key T stays), the header titles **BLE GPS**, **Send places** and **GPS backup** (the shortest honest words: "Send to BLE GPS" and "BLE GPS backup" do not fit before the Esc at 640x480 and 480x480; "Receive" is unchanged), the rows Send places to BLE GPS, Receive from BLE GPS, Back up the BLE GPS to a file, Send to BLE GPS, the link card's states and help ("No BLE GPS chosen", "Pair the BLE GPS in Settings > Bluetooth..."), the dialogs ("BLE GPS in use", "No room on the BLE GPS", "Cannot read the BLE GPS"), the preview and receive words ("of 8 on the BLE GPS", "Marks made on the BLE GPS"), the 24-byte note and the delete text, and the device-name fallback. The longer words take more room: the BLE GPS page's rows fall back to their shorter words ("Send places", "Back up to a file", and the new "Receive" for "Receive from BLE GPS", which was cut with dots at 480x480) at more sizes than before, by the same rule (`t114_label`: the longest words that fit with the row's value). Kept as **T114**, because they mean the Heltec T114 and its firmware: "This T114 has firmware 0.9.2. Atlas needs 0.10.0 or newer to send places.", "T114 firmware 0.10.0 keeps no time..." (send and receive), "Update the T114." (the versions are the T114 firmware's). Kept unchanged: the code names (files, namespaces, `t114_*`, `kRowT114`, `Sub::T114`), the NavLink protocol names, the setting keys, the demo device name "T114-GPS" (what the real one advertises), and the history above and in the older CHANGELOG entries. The backup file name changed: `gps-<date>.gpx`, was `t114-<date>.gpx` (owner's decision, 2026-12-09: "change prefix to gps"; the name collision rule, -2 for a name that exists, is unchanged).

## Routes, P5a, phase A: the core (0.7.0~draft.1, 2026-12-10)

Make a route in Atlas, keep it as a GPX file, and send it to the BLE GPS (P5a). **Phase A is the core and its tests only: no page, no scene, no map drawing, nothing visible.** Phase B is the UI.
Nothing in the launcher, `cp0_lvgl` unchanged, nothing in the registry or `packages/` (`app.json` keeps `"draft": true`).

### Owner decisions for P5a (given with the brief), applied

- **A route** is an ordered list of points taken from saved Places or from taps on the map, joined by great-circle legs (`leg_length_m`, the haversine of `places_geo`).
- **Upload only through a previewed, confirmed Send:** `Client::send_route()` takes a `ConfirmedRouteSend`, which only `navlink::confirm(const RoutePlan &)` makes (its constructor is private). One write path, as for waypoints.
- **No delete on the device and no navigation start:** the route delete (0x24), NAV_GOTO and every other navigation, configuration, track and stream message are not in the codec; `encode_request()` refuses them; `tests/test_package.cpp` pins the type list.
- **RT_LIST and RT_GET are read-only in the core** and no page calls them (pinned: no file of `src/ui` names a route operation, the route plan or a routes header).
- **Wording: "BLE GPS", never "T114"** in every new text (`src/core/routes_text.hpp`, pinned).
- **Atlas holds 100 routes** (`kRoutesMax`).
- **Every limit in one place,** with its source: the block at the top of `src/core/routes_model.hpp` (the wire sizes stay in `navlink_codec.hpp` and are tied to that block by `static_assert`).

### The limits and why (all in `routes_model.hpp`)

The spec is `docs/NAVLINK.md` of the T114 firmware repository (firmware 0.11.0); the quotes are verbatim.

| Limit | Value | Source |
| --- | --- | --- |
| Routes in Atlas | 100 | the owner's decision |
| Points of one route in Atlas | 5000 | NAVLINK.md 6.3, table "Storage": "Points per route" 1000 on the T114, 5000 on the ESP32 plan; the largest per-route number the spec names, so an Atlas route fits every device the spec describes once the fit cuts it to that device's HELLO `max_pts` |
| Points of a route, at least | 2 | the firmware answers BAD_PARAM to an RT_BEGIN of fewer (`lib/navlink/navlink.cpp` rtBegin); 6.5 says "a route needs at least two points" of its NMEA routes |
| Route name on the device | 24 bytes | 5.4: "name `str` at most 24 bytes" (cut at a character boundary, trailing blanks dropped, a notice in the plan) |
| Point label on the device | 12 bytes | 5.4: "label \| str \| at most 12 bytes" (the same cut) |
| Device routes, points, when HELLO says 0 | 16, 1000 | 6.3 (the T114 column) |
| Longest leg | 200 km | 5.5: "refuses a route with a leg over 200 km (`BAD_PARAM`)", 6.1: "Legs longer than 200 km are rejected at upload"; measured as the device does (haversine, atan2 form, R = 6 371 008.8 m, 6.1) |
| Device bytes of a route | 21 per point + 40 | 6.3: "routes are fixed 21 byte point records"; the 40 is the firmware's worst-case route header in its free-space check (`routeFits`); the spec only says "Free-space checks before `RT_BEGIN`" (6.4) |
| Points per RT_POINTS | 24, and what fits 236 bytes | the firmware answers MALFORMED above 24 (`rtPoints`; the reference tool's chunk is 24; 5.3 only says `count:u8`) and the frame (`kMaxPayload`): 23 points without labels, fewer with |
| Undo steps of the editor | 50 | mine: an undo step is one inverse edit (a few dozen bytes), 50 covers a long editing session; no spec |
| Fit floor | 1 m | mine: once every dropped point is within 1 m of the kept line no more points are kept (a GPS fix is good to a few metres) |
| Routes read from one GPX file | 1000 | as the tracks reader (`kRoutesParseKeep`); the rest are counted as "over the limit" |

### What Phase A built (all in `apps/deck-atlas`)

- `src/core/routes_model.*`: `RoutePoint`, `Route`, the limits, lengths (Atlas' great circle and the device's own leg formula), the box, `check_route`, the auto name "Route YYYY-MM-DD HH:MM" (as tracks), the device cuts (`device_route_name`, `device_point_label`), the edits (add, insert, remove, move up and down) and `RouteEditor` with its undo.
- `src/core/routes_text.hpp`: the core's words. Proposed only; no page shows them yet, and Phase B's design may change them.
- `src/core/routes_gpx.*`: a third tokenizer next to the Places and Tracks ones (the same helpers of `gpx_xml.hpp`; the Places reader is not touched and still ignores routes, tested on every fixture): top-level `rte` / `rtept` with `name`, `ele`, `time`; waypoints, tracks and `extensions` are counted or skipped; the writer writes `name`, `ele`, `time` only.
- `src/core/routes_store.*`: the Routes folder (`~/.local/share/cyberdeckzero/routes`, `DECKATLAS_ROUTES_DIR` for tests), one GPX file per route (`route-YYYYMMDD-HHMMSS.gpx`), the tracks store's rules (atomic writes, damaged files renamed, one delete backup, export of one or all in parts under 15 MB, import with the preview counts). It reuses `TrackFileIo`.
- `src/core/routes_fit.*`: the fit to a device's points (below).
- `src/core/navlink_codec.*`: the route records and messages (RT_BEGIN 0x20, RT_POINTS 0x21, RT_END 0x22, RT_ABORT 0x23, RT_LIST 0x25, RT_GET 0x26), `kFeatRoutes`, the zlib CRC-32 (moved here from `navlink_plan.cpp`, which used it for the waypoint ids; the same function, the same results). 0x24 is missing on purpose.
- `src/core/navlink_route_plan.*`: `plan_route_send()`, `RoutePlan`, `ConfirmedRouteSend`, `confirm()`, the id rule.
- `src/core/navlink_client.*`: `send_route()`, `list_routes()`, `get_route()`, the outcomes NotFound and CrcMismatch.

### Decisions of this phase (mine, for the owner's review)

| Subject | Decision | Why |
| --- | --- | --- |
| **Route id on the device** | `crc32("atlas-route:" + device name + ":" + points + ":" + round(lat0 * 1e5) + ":" + round(lon0 * 1e5)) & 0x7FFFFFFF` (0 becomes 1), then, while the device lists that id, + 1 (31 bits, skipping 0). A plan needs a complete RT_LIST; `confirm()` refuses any other. | An RT_END on an id the device holds REPLACES that route (5.5, and the firmware), which would delete the old one: the owner allows no delete. **Conflict with the spec:** 8.1 says "Ids must be stable so a re-upload replaces instead of duplicating". Atlas follows the owner: sending a route twice makes a second copy (`RoutePlan::same_on_device` lets the preview say so). |
| **Repeats** | Consecutive points at the same position at the wire's precision (1e-7 degree) are merged before anything else; a name moves to the point kept. | 8.1: "consecutive duplicate points removed"; a zero-length leg helps nobody. |
| **Fit** | Ramer-Douglas-Peucker on the local plane of the reference `tools/navlink/gpx.py` (x = lon cos(lat0) R, y = lat R), in its "most important point first" form: the first, last and named points always kept; then the farthest dropped point, until the device's `max_pts` or the 1 m floor; a kept segment over 200 km is split first, at the point nearest its middle. More named points than `max_pts` is an error ("Too many named points"), never a silent drop. | 8.1 simplifies GPX tracks with RDP and "the first and last point are always kept"; a named point is one the user chose. The progressive form gives the best route of at most N points in one pass instead of trying tolerances. |
| **Point flags** | Announce (bit 0) on a named point between the first and the last; never "must reach" (bit 1). Route flags 0 (no loop), corridor 0 (the device's default), `length_m` 0 (the device computes it, 5.4). | As the reference tool (`tools/navlink/navlink_cli.py`, `route_records`). |
| **Room** | Free routes = HELLO `max_rt` minus the larger of HELLO `rt_count` and the routes listed; bytes = 21 x points + 40 against HELLO `free_bytes`. The device answers FULL if it still disagrees. | The spec says to refuse "an upload that cannot fit (and says so) instead of discovering it half way" (8.1). |
| **Chunks** | As many whole point records as fit the frame, at most 24 (`ClientConfig::route_chunk`). RT_POINTS must answer `next_expected` = start + count; any other value (or BAD_STATE with a body) sends the client from there, at most 4 times an upload. | 5.5: "the response still carries `next_expected`, so the host resumes from there". |
| **A lost answer** | The same bytes go again (the device acknowledges a chunk it holds, 5.5). A resent RT_END that finds nothing staged (the first one was committed, its answer lost) is checked with RT_LIST: the id with the same points and name means stored (`verified_by_list`). | Never report a stored route as failed, nor the other way round. |
| **RT_ABORT** (justified as asked) | Sent once when an upload that RT_BEGIN opened ends without a commit (cancel, an error status, no answer) and the link is still up; never when nothing is staged, never on a reading. The result keeps the reason (`abort_sent`, `abort_ok`). | RT_ABORT clears this channel's staging and nothing else (`lib/navlink/navlink.cpp`: it touches no stored route; BUSY when another client stages). It is not a delete: the route was never visible (5.5: "Nothing is visible until `RT_END` succeeds"). Without it a cancelled upload keeps the staging until the link drops, and the staging blocks every other client's RT_BEGIN with BUSY; Atlas often keeps the link (the GPS shares it). A cancel after RT_END went out is too late and the route is stored whole (the commit is atomic). |
| **The write gate** | The client writes a route request (RT_BEGIN, RT_POINTS, RT_END, RT_ABORT) only while `send_route()` runs, and a waypoint put only while `send()` runs; a firmware without the route feature gets nothing (FirmwareOld). | One write path per kind (pinned). |
| **Store list order** | By name (case folded), then id. | A route list is looked up by name; tracks are by date because they are records of a time. |
| **Import "already here"** | The same name (case folded), the same number of points and the same shape (a hash of the positions at 1e-6 degree). A route without a name gets the auto name of the import's time. | A route has no start time to compare, unlike a track. |
| **Version** | `0.7.0~draft.1` in `app.json` (`"draft": true`), `kVersion`, the package test, the changelog. | The drafts' rule. |

### Tests (all unit tests, no board, no new scene)

`tests/test_routes_model.cpp` (numbers, checks, names cut at every prefix of a UTF-8 text, edits, undo), `test_routes_gpx.cpp` (`tests/fixtures/routes`, file answers, limits, every truncation of both fixtures and of the writer's text, hostile text, 3000 mutations, the golden text, the Places reader still ignoring routes),
`test_routes_store.cpp` (add, list, the 100 limit, foreign and damaged files, edit, rename, delete, export, import counts, a real folder and a load on a thread), `test_routes_fit.cpp` (whole routes, 10,000 points on a line and in a random walk, a corner, a loop, too many named points, long legs, the antimeridian),
`test_navlink_routes.cpp` (the codec, every truncation of the answers, the firmware's route vectors rebuilt byte for byte and answered by the scripted device with the vectors' own bytes, the plan and `confirm()`, the client against `tests/fake_t114.hpp`: an upload, small frames, FULL, BUSY, NOT_PERMITTED, a wrong CRC, every RT_END error, lost requests and answers of every step, a lying `next_expected`, no answer, a link lost, cancel at three moments, the readings, NOT_FOUND, firmware without routes, the write discipline, the whole stack through BLE notifications of 20 bytes (MTU 23) to 244, and once behind the real BLE worker thread). The scripted device (`fake_t114.hpp`) now has the firmware's route store and staging.
Plain, ASan + UBSan and TSan: 0 failed. No scene is new and no screen changed; the scene scripts `c-import` and `d-import-progress` take one more Down key in the fixtures folder (`c-import` at both of its visits), because the fixtures folder they browse now holds `routes` before `tiles`.

### Not verified, and open questions for the owner

- **Nothing ran on a board** or against a real BLE GPS; the route behaviour of the scripted device is read from `lib/navlink/navlink.cpp` and the vectors (the vectors were made by the firmware's simulator).
- **The spec 8.1 conflict** above: is a second copy on the device the right answer to "send it again", or should Phase B's preview refuse (or warn) when `same_on_device`? The device holds 16 routes and Atlas cannot delete one.
- **Free bytes:** whether HELLO's `free_bytes` is the same budget the firmware's `routeFits` checks is not stated by the spec; Atlas checks both HELLO's numbers and the device answers FULL in the end.
- **The announce flag** raises an event on the device at each named point; whether the owner wants that for every named point (the reference tool's rule) is a Phase B question.
- **The proposed words** in `routes_text.hpp` ("Too many named points", "No free route on the BLE GPS", ...) are not shown anywhere yet; Phase B's design decides them.
- **Phase B calls, in order:** `RoutesStore::load()`; for a send: HELLO, `list_routes()` to its end, `plan_route_send(route, items, route_device_info(hello), complete)` for the preview, and only on the preview's last button `confirm(plan)` and `send_route(*confirmed, progress, done)`.

## Routes, P5a, phase B: the pages, the line on the map, the send (0.7.0~draft.1, 2026-12-10)

The UI on top of phase A (which is kept as reviewed). The design is the accepted canvas "Deck Atlas P5a 'Routes'" (seven artboards at 640x480: the Map menu, the Routes list, the empty list, the editor on the map, the points with their options, the route page, the Send preview). Nothing in the launcher, `cp0_lvgl` unchanged, nothing in the registry or `packages/`; `app.json` keeps `0.7.0~draft.1` and `"draft": true`.

### Owner rulings, applied

- **Same name on the device:** allowed. The preview reads RT_LIST first; when the device lists a route of the same name (as the device will store it, 24 bytes), the amber notice says so and "Added as" says **a second copy**; nothing on the device is changed or removed (`rsend::name_on_device`, `rsend::preview`).
- **RT_ABORT** of Atlas's own unfinished upload is accepted: Cancel, Esc, leaving the page and the app being hidden or closed cancel through the client, which aborts only its own staging (phase A).
- **Announce flag:** kept as phase A sets it (named points between the first and the last).
- **One write:** only the Send preview's last button calls `route_do_send()`, which makes the `ConfirmedRouteSend` with `confirm(plan)` and hands it to `Client::send_route()`; pinned in `tests/test_package.cpp` (one confirm, one `send_route(`, one `list_routes(`, all in `src/ui/atlas_route_send.cpp`; `route_do_send();` called once; the preview's focus starts on Cancel).
- **Not built:** receiving or backing up the device's routes, a delete on the device, navigation start, configuration messages.

### What was built (all in `apps/deck-atlas`)

- `src/core/routes_page.*` (pure, unit tested): the words of the list rows and their detail line, the route page's card, the editor's plate, the points' labels and distances so far, the delete dialog, import and export words.
- `src/core/route_send_model.*` (pure, unit tested): the Send preview (rows, the amber notes, the blocking problem and its words) from the plan, HELLO and RT_LIST, and the words of every send outcome.
- `src/core/settings.*`: `routes_on` (the routes shown on the map) and `routes_sent` (a local record of the last send of a route: id, day and the route's shape, for "On BLE GPS: sent 2026-12-10" and "changed since").
- `src/ui/atlas_routes.cpp` (the list, the empty state, the options, the route page, rename, delete, the keys), `atlas_route_edit.cpp` (the editor, Points, Add place), `atlas_routes_map.cpp` (the lines and the editor's pins and crosshair), `atlas_route_send.cpp` (the only file that lists, plans and sends), `atlas_routes_io.cpp` (Import GPX and Export, the Tracks pattern), `atlas_routes_demo.*` (the scenes' made-up routes, harness build only).
- Hooks: Map menu **Routes (n)** (key U, under Record track), U on the map, the titles, Esc, the 3 s hold, the GPS layer (the routes under the tracks, the editor over them), the BLE GPS session pages (the preview is one of them), the scripted BLE GPS's route scenarios (`rtsame`, `rtfull`, `rtnone`, `rtspace`, `rtlost`, `rtbusy`).
- `tests/tools/gen_routes_scenes.py`: 35 scenes in each of the three groups (105 files). `gen_places_scenes.py` (Add here, Import GPX, Export places) and `gen_tracks_scenes.py` (`import-menu`) take one more Down in the Map menu for the new row; `gen_tracks_scenes.py` also has the new words of a routes-only file.

### Decisions of this phase (mine, for the owner's review)

| Subject | Decision | Why |
| --- | --- | --- |
| **Send goes through the BLE GPS page** | Send to BLE GPS opens the BLE GPS link card (its session, its states); when the link is up and HELLO answered, the device's routes are listed and the preview opens; Esc there returns to the route page. | The same session and words as Send places; a page that waits for the link says why (not connected, not paired, firmware). |
| **Editor keys** | Enter on the map: Add here; P: Add place; L: Points; Backspace or Ctrl+Z: Undo; Esc: Done (asks when fewer than two points). Arrow keys pan the map. Tab walks the map and the buttons. | Esc on every other page saves nothing or goes back; here Done is what "back" means and fewer than two points asks (Keep editing has the focus). |
| **List keys** | Space shows or hides, H hides all, Ctrl+N New route, Ctrl+R Rename, Ctrl+S Send, Ctrl+O the options; route page: Space, G (zoom), Ctrl+R, Ctrl+E, Ctrl+S. | The Tracks list's keys; G because Z is the deck's Left key. |
| **On BLE GPS** | From a record on this deck of the last send (day and the route's shape): "not sent", "sent 2026-12-10", "sent 2026-12-10, changed since". | Atlas cannot ask the device which route is which (it does not read the device's routes back). |
| **A new route is shown** | A route made in the editor is shown on the map; an imported one is hidden. | As tracks: what you made you see; a file of many routes would fill the map. |
| **Line** | Magenta `#D946EF`, 5 px, with a white edge (9 px under it), under the tracks; the editor's route over them with numbered pins (r = target/5, 15 px at 640x480), only the first and the last when more than 60 are in view. | The canvas; magenta differs from the blue tracks and the red recording. |

### Departures from the design canvas, and why

- **The primary buttons are not filled blue** (New route, Add here, Done, Send 1 route): Atlas's buttons are the toolkit's `make_button` everywhere (the Tracks and BLE GPS pages too); the focus ring is the blue. The Send preview's focus starts on Cancel, as the canvas shows.
- **The editor's buttons sit in the strip under the map** (where the tabs are on the main screen), not over the map's bottom edge: the map's credit, scale bar and zoom buttons stay visible. Where the five do not fit one row (narrow screens) they take two (Add here, Add place / Points, Undo, Done) and the view gives up the second row's height.
- **"Show on map" has the action dot** (it toggles), not the chevron of the canvas: the row affordance rule (chevron = opens).
- **The footer text goes above the buttons** when the count or "Nothing is written before Send" and the buttons do not fit one line (the canvas has them side by side at 640x480 with smaller type).
- **The detail line uses a shorter form** ("12 points · 4.2 km · not sent") when the long one does not fit whole; it is left out when even that does not fit.
- **List order is by name** (the store's rule from phase A), so the canvas's order (Harbour loop first) is not the scenes' order.
- **The plate** is where the Menu button is (hidden while editing); the GPS chip is hidden while editing (its row would be under the plate).
- **The empty state's text** says "spots you pick on the map" (the canvas said "tap"): a point is added with **Add here** at the crosshair, and a tap on the map pans it, as everywhere in Atlas (fix round).
- **Routes only file in the Tracks import**: "It has routes only. Import it from the Routes list." (was "Atlas reads places and tracks").
- **Big type (480x480):** the names in the list are cut with an ellipsis, the route page's fourth row (Send to BLE GPS) is below the edge until the list is scrolled (the list shows half of it: the cue, fix round), and the editor's two rows of buttons leave a short view; the follow button keeps above the map credit's row (`gps_layout`: one `std::min`, only when the credit would be covered). The zoom-out button that was cut there is whole since the fix round.

### Tests

The final run (`build.sh host`, plain): 132,628 unit checks, 0 failed (Routes 20,213, NavLink 19,850, Tracks 56,981, T114 model 310, the rest of the core 35,274 with the new package pins; plus the 144 of the shared test-common); 821 scene files, 2,184 renders, all PASS (Routes 105 files and 280 renders: 35 scenes at the six QA sizes, at 480x320 and at 320x480). New unit file `tests/test_routes_page.cpp` (the words, the settings round trip, the preview with the same name, the cuts, the fit, every blocking problem, every outcome). The package pins of phase A ("the UI does not name a route operation") are replaced by the pins above.

### Not tested without a board, and the open questions

- **Nothing ran on a board** or against a real BLE GPS (BOARD-TESTS.md T13).
- ~~**Tap to add a point**~~: settled in the fix round: a tap pans; the empty-state text says "pick".
- **Esc in the editor = Done** (saves when there are two points or more). Should Esc ask instead when there are changes?
- **Filled primary buttons:** a toolkit question for every app, not a Routes one.

### Fix round after the review and the design QA (2026-12-11, the same draft)

| Item | What changed |
| --- | --- |
| Empty list | "spots you pick on the map" (a tap pans the map). |
| Route page title | Owner's design decision: the header says **Route** at every size; the route's name is the card's head in the app's fonts (every script, one line, dots when long). The header's font has no CJK glyphs, and the portrait header has no title. |
| Shown / Hidden | The state stays on "Show on map" at every size. Where the long words and the wider state do not fit (480x480) the row says **On map** (my choice, as "Map point" below: a shorter label where the long one does not fit, the same in both states). |
| Below the fold | The Send preview's notes are shorter (the same-name note, the cut name, the note under the card) and the preview has the list's scrollbar (always shown while it scrolls; Up / Down scroll). The route page's list ends in half a row, cut through its words, when Send to BLE GPS is below (with the list's scrollbar flash). |
| Clipping | The text dialog's line under the field wraps (Rename: the 24-byte note is read whole; Places keeps its green and its words); the card rows give a long value the room left and end it with dots (Route in the preview); "Map point" where "Point on the map" and its distance do not fit; "Only .gpx files" where the long line does not fit (the import browser); the editor's zoom-out button is whole on short views (the map widget reaches above the view, clipped, so the engine's centred buttons sit higher; `cp0_lvgl` unchanged); the editor's fit keeps the route inside the free part (under the plate, a pin's radius from the edges, left of the buttons, above the credit). |
| Routes list hint | The Tracks list's line: "Space: show or hide  Ctrl+O: options" with a keyboard, "Tap the mark: show or hide  Hold 3 s: options" without (shorter forms where it does not fit). |
| Edits saved on leave | A route in the editor with two points or more is written when the launcher hides Atlas or tells it to close (`route_edit_autosave`, once per leave; a new route takes its automatic name) and when Atlas ends (the destructor, as an active recording); Done afterwards adds no second copy. Scenes `editor-away`, `editor-close`. |
| Colours | Plain counts and distances in the new route rows are grey (the list's lengths, Edit points, the points' distances); the rename note is amber. The import preview's counts stay green (the Tracks convention). |
| Docs | README Keys and touch: the Routes rows; README, USER-GUIDE: routes are in the 0.7.0 draft, not released. |
| Scenes | `cjk-sheet`, `cjk-delete`, `cjk-editor`, `cjk-send` (preview, progress, result), `page-rename-osk`, `editor-save-fail` (a read-only routes folder: `DECKATLAS_ROUTES=sample+rofail`), `unreadable` (a listed route file spoiled: `+unreadable`), `editor-away`, `editor-close`. The touch scenes drag the list once before they tap Old town (on big type the hint line leaves room for two rows). |

Left as they are (the coordinator's ruling): Esc in the editor saves like Done; short notices over buttons. At 480x480 the scenes' fixture map stops at zoom 13, so the long sample route cannot be fitted whole there (its zoom-out button is dimmed): the fit itself is right where the zoom allows it.

Tests of the round (`build.sh host`, plain): 132,641 unit checks, 0 failed; 848 scene files, 2,254 renders, all PASS (Routes 132 files and 352 renders). After the hold fix: 852 scene files, 2,258 renders, all PASS (the four hold scenes zh1 to zh4 added).

## Follow route, phase A: navigation messages, the follow plan, the controls (0.8.0~draft.1, 2026-12-12)

Phase A of "Follow a route on the BLE GPS": the core and its tests only. No page, no scene, nothing on the screen changes; one line of a page changed (the send record keeps the device id, below). The design canvas "Deck Atlas: Follow a route on the BLE GPS" (artboards B to F) gave the words; phase B draws the pages.

### Owner rulings, applied

- **Scope:** follow a route the BLE GPS already holds, plus the controls **Pause, Resume, Next point, Previous point, Reverse and Stop**. Sending a route stays Send to BLE GPS (0.7.0); following never uploads.
- **No live status screen and no stream:** STREAM_SET is not built. The device's own state frame (0x40) and its events (0x41) are ignored as before.
- **No Go to a Place:** NAV_GOTO (0x30) is not built.
- **Always previewed and confirmed:** nothing starts before the final **Follow** button. `confirm(const FollowPlan &)` is the only maker of a `ConfirmedFollow`, and `follow()` takes nothing else (private constructor and friend, as `ConfirmedRouteSend`). A control needs a `ConfirmedControl`, which only `press_control()` makes, called from the press of that control.
- **Options:** Direction Forward or Reverse (NAV_ROUTE's reverse byte); Start at **Nearest leg** (start mode 1, the default) or **First point** (start mode 0). Start mode 2 (an explicit leg) is not offered and cannot be built (its start index is always 0).
- **Nothing stored on the device is ever changed or deleted:** WP_DEL, RT_DEL, CFG_*, TRK_* stay out of the codec. NAV_ROUTE and NAV_CTRL change what the device does, not what it keeps (`lib/navlink/navlink.cpp` navRoute and navCtrl touch the engine only; the firmware saves the navigation state so it survives a reboot, paused).

### The limits of what Atlas sends

| Message | What Atlas builds | Never built |
| --- | --- | --- |
| NAV_ROUTE 0x31 | `id` (a route the device lists, from the plan's match), `reverse` 0 or 1, `start_mode` 0 or 1, `start_index` 0: 8 bytes | start mode 2, any other byte value |
| NAV_CTRL 0x32 | `op` 0 stop, 1 pause, 2 resume, 3 next, 4 previous, 6 reverse: 1 byte | 5 (restart a lap), 7 and above |
| NAV_STATE_GET 0x33 | empty | |

The codec's allowlist has 14 types (11 plus these 3, pinned in order); 0x30, 0x40 and 0x41 stay refused. The answer of NAV_ROUTE is the start leg (`leg:u16`); the nav state record is the 40 bytes of NAVLINK.md 5.4, and a longer record is read (5.7: fields may be appended).

### No navigation write is sent twice blindly (the rule, and why)

Every other request is resent after 2 s without an answer (a put of the same record, a list, an RT_POINTS chunk are all safe to repeat). A navigation write is not: a second NAV_ROUTE restarts the route from its start leg (the user may have walked on), a second "next point" skips two points, a second "previous point" goes back two, a second "reverse" undoes the first, a second "pause" or "stop" is harmless but the client does not tell them apart. And a write without an answer may have been done: the request may have arrived and only the answer been lost, or the link may have dropped after the device acted. So:

- a NAV_ROUTE or NAV_CTRL that went out and got no answer within 2 s is **not resent**: the operation ends at once with **No answer**; a link that drops while it waits ends it with **Link lost**. Both say **unknown** in the result (`NavWriteResult::unknown`): "unknown whether it was done: check the BLE GPS". The user reads the device (the controls sheet reads its state when it opens) and decides.
- the write function refuses a navigation write while the last one is unanswered (a second line of defence, pinned).
- **BUSY** is an answer: the device refused, nothing was done. The same request goes out again after the wait, as for the other requests (3 times, then Busy); Cancel during that wait stops it before it goes out again (Cancelled, nothing done). The firmware never answers BUSY to these messages (navRoute and navCtrl have no BUSY path), so this is the shared transport rule, kept for a later firmware.
- **Cancel** cannot stop a request in flight (`write_unanswered()` tells the page): its answer is waited for and tells what happened.
- a request that could not be written at all (the link was down) is Link lost with unknown false: nothing went out.
- NAV_STATE_GET is read only and is resent like the lists.

### Which route on the device

NAV_ROUTE names a device route by its id, and a device can hold several copies of one Atlas route (0.7.0 sends a second copy rather than replace, and other hosts send routes too). The plan matches:

1. **the id saved when this deck sent the route** (new in 0.8.0, below), when the device lists it. If the route was changed in Atlas since, the match stands and `copy_differs` says so.
2. else **every listed route with the name, the point count and the length** of the copy Atlas would send now (`plan_route_send` against no listed route: the same name cut, merge and fit), the length within **max(10 m, 1 %)** (the device's length is rounded to the metre; the spheres are the same). One: that one. Several: the plan lists them and **the user picks** ("Which route?"); `FollowOptions::chosen` carries the choice. They are ordered: the one sent from this deck, then those whose id follows Atlas's id rule (the base id or a few above it: sent by Atlas, earlier or from another deck), then the device's order. None: "not found".

The route list must be complete (RT_LIST to its total): a partial list could miss the copy meant.

**Blocking problems,** in this order: firmware without routes (HELLO bit 1), firmware without navigation (bit 2), the device busy (another app is connected: a read answered BUSY to the end), the route list incomplete, the route not on the device. **Warnings, not blocking:** the device navigates now (a route, named when it lists it, or a go-to), and Follow replaces that; it follows this very copy now; no GPS fix (the device joins the route at its first fix; with Nearest leg it takes the first leg until then). The fix comes from Atlas's position stream of the BLE GPS when the page has one, else from the nav state, whose fix bit the firmware sets only while it navigates.

**The controls** offered from the state read when the sheet opens: Pause while navigating and not paused, Resume while paused, Next point while following a route and not at its last point, Previous point when not at its first, Reverse while following a route; **Stop always**, even when the state is unknown (an idle device answers it OK). The device still answers BAD_STATE when its state changed in between (DeviceError with status 9: nothing done).

### The device id of a sent route (settings)

`RouteSent::gps_id`, written on its own line `routes_sent_gps=<id>:<hex>,...` and read back after every line (any key order), only for a route with a `routes_sent` record. **Not a fourth field of `routes_sent`:** 0.7.0 keeps a record only when it has exactly three fields, so a fourth would make 0.7.0 drop every record. Checked with 0.7.0's own `settings.cpp` (published commit 4fedc55) on a file in 0.8.0's format: both records kept, units, routes_on and terms kept; on its next save 0.7.0 writes the file without the new line (the ids are lost, Follow then matches by name and size; nothing else is lost). `sent_route_gps_id(settings, route id)` resolves it (0 unknown). A new send replaces it; a send whose id is not known clears it; pruning a route forgets it.

### What was built (all in `apps/deck-atlas`)

- `src/core/navlink_codec.*`: `kNavRoute`, `kNavCtrl`, `kNavStateGet`, `kFeatNav`, `NavStart`, `NavRouteRequest` and `nav_route_payload()`, `parse_nav_route()`, `NavOp`, `nav_op_valid()`, `nav_op_route_only()`, `nav_ctrl_payload()`, `NavState` and `parse_nav_state()`.
- `src/core/navlink_follow_plan.*` (new): `plan_follow()`, `FollowPlan`, `FollowProblem`, `FollowCandidate`, `FollowWarnings`, `FollowOptions`, `DeviceRouteList`, `NavStateRead`, `GpsFix`, `firmware_has_nav()`, `follow_length_matches()`, `ConfirmedFollow` and `confirm()`, `control_available()`, `ConfirmedControl` and `press_control()`.
- `src/core/navlink_client.*`: `follow()`, `control()`, `nav_state()`, `write_unanswered()`, `NavWriteResult` (done, unknown, sent, busy_waits, leg), `NavStateResult`; the gates and the no-retry rule above.
- `src/core/settings.*`: `RouteSent::gps_id`, the `routes_sent_gps` line, `note_route_sent(..., gps_id)`, `sent_route_gps_id()`.
- `src/ui/atlas_route_send.cpp`: one line, the record of a committed send passes `RouteSendResult::id`.
- `src/core/nav_text.hpp` (new): the canvas's words; the ones it did not draw are marked "added".
- `tests/test_navlink_follow.cpp` (new), `tests/fake_t114.hpp` (navigation), `tests/fixtures/navlink/nav-vectors.json` (new), the package pins.

### Decisions of this phase (mine, for the owner's review)

| Subject | Decision | Why |
| --- | --- | --- |
| **Outcomes** | No new `Outcome` value: BAD_STATE, BAD_PARAM and INTERNAL are DeviceError with the status byte; NOT_FOUND is NotFound; "unknown" is a flag of the result. | The pages switch over `Outcome` already; the flag is the new fact. |
| **Firmware check** | `follow()` needs HELLO bits 1 and 2; `control()` and `nav_state()` bit 2 (a go-to started on the device can be paused or stopped). | NAVLINK.md 5.1. |
| **Stop** | Offered and sendable with the state unknown or idle. | The owner: Stop must always be possible; the firmware answers it OK when idle. |
| **Length tolerance** | max(10 m, 1 %) | The device rounds to the metre and uses the same sphere; the margin allows a later firmware's rounding without matching another route. |
| **The vectors** | 25 frames made with the firmware's own server and engine (`lib/navlink`, `lib/navcore` at 0.11.0, through `tools/test/navlink_sim.cpp`, built with g++ in WSL instead of zig) by a script of this work, outside the T114 repository (that repository was not changed); the simulator reproduced the committed `navlink-vectors.json` (31 vectors) before. | The T114 vectors have no NAV_ROUTE or NAV_CTRL entry. |
| **Version** | `0.8.0~draft.1`, `"draft": true` | The drafts' rule. |

### Tests

`tests/test_navlink_follow.cpp`: the codec (the spec's NAV_ROUTE example `c0 05 31 07 34 12 01 01 02 01 01 03 55 bb 00`, both options, the starts and ops that cannot be built, every truncation of the record, a longer record, the 0x40 frame that is no answer at any seq), the firmware's vectors (rebuilt byte for byte, parsed, and the scripted device giving the same statuses and fields, byte for byte where the record has no measured value), the plan (every problem and its order, the match by saved id and by name, points and length, the tolerance, the candidates and the choice, each warning, `confirm()` against tampered plans), the controls, the client against the scripted device (each message OK, BUSY then OK, BUSY to the end, NOT_FOUND, INTERNAL, NOT_PERMITTED, UNKNOWN_TYPE, BAD_STATE, a lost answer, a lost request, the link lost after the device acted, the link down before, a cancel in a BUSY wait and one during the flight, no HELLO, an operation running, firmware without navigation or routes, the state read and its retry, a short record, the 0x40 and 0x41 frames, a callback that starts the next operation), and the settings line (round trip, a 0.7.0 file, the key order, bad values, 0.7.0's reading rule). Every no-answer case asserts one write and one execution on the device.
135,202 unit checks, 0 failed (Follow 1,016), the unit binary alone (no scene run: nothing on the screen changed). Every page object compiled. Not tested on a board; sanitizer builds not run.

### Open questions for the owner and for phase B

- **Leg numbers:** the artboards say "leg 3 of 9"; the device's own screen says "point N of M" with N = leg + 1 and M = legs (the leg field is the index of the target point, 0 based; legs is the point count). Phase B must pick the numbers it shows (probably leg + 1 of legs) and the word.
- **NAV_CTRL has no route id:** a control acts on whatever the device navigates at that moment. If another app or the device's own buttons changed it after the sheet read the state, the control applies to the new navigation (or is refused BAD_STATE). The sheet should read the state again after each result.
- **0.7.0 and the ids:** if the owner downgrades to 0.7.0 and it saves settings, the saved device ids are gone; Follow then matches by name and size (and may ask which copy).
- **"sent from this deck" in "Which route?"** marks only the copy whose id was saved; copies that follow Atlas's id rule but were not saved here (sent by 0.7.0 before this version, or from another deck) can only be called Atlas copies. The wording of that case is phase B's.
- **Added words** in `nav_text.hpp` (a go-to being replaced, another route not listed, no fix, the state unknown, the list incomplete, the first-point start, idle, reading, a refused control) are proposals.

## Follow route, phase B: the pages, the sheet, the scenes (0.8.0~draft.1, 2026-12-12)

The UI on top of phase A (kept as reviewed). The design is the accepted canvas "Deck Atlas: Follow a route on the BLE GPS" (artboards A route page, B Follow preview, C Which copy, D Following result, E Navigation controls, F Follow blocked, at 640x480). Nothing in the launcher, `cp0_lvgl` unchanged, nothing in the registry or `packages/`; `app.json` keeps `0.8.0~draft.1` and `"draft": true`.

### Owner decisions, applied

- **Route page:** a new row **Follow on BLE GPS** (chevron) under Send to BLE GPS; where the rows do not all fit, the list ends in half a row (the cue) and the highlighted row is scrolled into view. The page's options get **Navigation controls** above Rename (and the hidden actions' line names it).
- **Reading:** Follow goes through the BLE GPS link card, then "Reading the BLE GPS" with the bar and **Cancel** (the Send pattern): the device's routes (to the end) and its navigation state, both read only.
- **Preview** (B): Direction **Forward** / Reverse and Start at **Nearest leg** / First point, the defaults first; the amber box when Follow replaces what the device does; the neutral line "Nothing stored on the device is changed or removed." when no amber box says it; "Nothing starts before Follow"; **Cancel** has the focus.
- **Which route?** (C) when the device holds several copies; **blocked** (F): not on the device, firmware too old, busy, link lost, list incomplete; Follow dimmed, **Back** has the focus. **No fix is not blocking:** an amber line from Atlas's own position stream of the BLE GPS.
- **One start:** only the Follow button's action calls `confirm()` and then `Client::follow()`. Result (D): **Following** with OK and **Controls**; no answer: "No answer", "Unknown whether it was done: check the BLE GPS.", OK and Controls, never again.
- **Controls sheet** (E): reads NAV_STATE_GET when it opens; the line "Following <name> · point N of M · <distance> to go" (the device's numbering: leg + 1 of legs); rows Pause or Resume, Next point, Previous point, Reverse, Stop navigation. Each row calls `press_control()` then `Client::control()` (one place); after the answer the state is read again and shown, or the error. Not navigating: the message and Back only. State unknown: Stop navigation still offered. Esc leaves; Stop asks nothing.
- **Not built:** a live status, a go-to, a stream. The screens say "BLE GPS", never the board's name.

### What was built (all in `apps/deck-atlas`)

- `src/core/route_follow_model.*` (new, pure, unit tested): the preview's card rows, the blocked texts, the warnings and the neutral line (`rfollow::preview`), "Which route?" (`rfollow::which`), the result's title and text (`rfollow::started`), the sheet's line and rows (`rfollow::sheet`, `status_line`), a control's answer (`control_said`), the fix from Atlas's position stream (`gps_fix`).
- `src/ui/atlas_route_follow.cpp` (new): **the only file that plans a follow, starts one, reads the device's navigation and sends a control**: the reading, the preview, Which route?, the start page, the result, the controls sheet and their keys.
- `src/core/nav_text.hpp`: the numbering ("point N of M") and the added words (marked "added").
- Hooks: `atlas_routes.cpp` (the row, the options' first row), `atlas_t114.cpp` (the session pages, the goal Follow, the tick), `atlas_app.cpp` (titles, Esc), `atlas_places.cpp` (the sheet's close, the keys), `routes_text.hpp` (the hidden actions' line).
- Scenes: `tests/tools/gen_follow_scenes.py` (new: 24 scenes in each of the three groups); `gen_routes_scenes.py`: Delete is one row lower in the route page's options (`page-sheet`, `cjk-delete`) and Rename is no longer its first row (`page-rename-osk` taps it twice: a tap highlights, the second opens). The scripted BLE GPS (`src/ui/atlas_t114_demo.cpp`, harness only) has the copies (`flhere`, `fltwo`, `flcjk`), what it navigates (`navother`, `navhere`, `navpaused`, `navlast`, `navcjk`, `navgoto`), `navold` (no navigation), and the faults `rtlbusy`, `rtlfail`, `flunknown`, `stunknown`, `ctlrefuse`, `nofix`; `tests/fake_t114.hpp` the helpers they use.

### Decisions of this phase (mine, for the owner's review)

| Subject | Decision | Why |
| --- | --- | --- |
| **Numbering** | "point N of M" (N = leg + 1, M = legs) everywhere: the amber box, the result, the sheet. | The device's own NAVIGATE page says "point N of M"; the canvas's "leg 3 of 9" would differ from it by one and in its word. |
| **"sent from this deck"** | Not shown in Which route?: a copy with the id saved here is matched at once (never a choice). Copies whose id follows Atlas's rule say "sent by Atlas, earlier or from another deck"; others "copy, sent earlier or by another host". | The plan never lists the saved copy among several. |
| **Which route? rows** | One line a row (the name, the points); the highlighted copy's line ("0.4 km · ...") under the list. | The toolkit's list has one line a row (the Routes list's detail line pattern). |
| **Starting page** | "Starting on the BLE GPS", the name and how, no button; Esc cancels only while the device answered BUSY and the request waits (never a request in flight). | The answer takes well under a second; a Cancel that cannot cancel would mislead. |
| **Not started** | A dialog "Not started" with the reason (the device refused, the route is gone, the link was down before it went out), OK only. | The canvas drew Following and the unknown case only. |
| **The sheet's name** | The sheet reads the device's route list once a session (read only) to name the route it follows; a route it does not list is "another route", a list not read "a route". | NAV_STATE names the route by id only. |
| **Rows that do not apply** | Dimmed, not hidden (Resume while not paused, Next point at the last point); Stop navigation always on; with the state unknown the focus starts on Stop navigation, the only control on (fix round 1: on Back). | The rows keep their places between reads; the device would answer BAD_STATE. |
| **A refused control** | The reason in amber under the state line, then the state read again. | NAV_CTRL names no route: what it acted on is read back. |
| **Preview card** | The canvas's two rows (Route, On the BLE GPS "n points, x km"); "not found" amber, "not read" grey when the list was not read. | |

### Departures from the design canvas, and why

- **Footer buttons are not filled blue** (Follow): Atlas's buttons are the toolkit's `make_button` everywhere (the Send preview too, `decisions.md` "Routes, P5a, phase B"); the focus ring is the blue.
- **Segments** are buttons of the app with the canvas's colours (chosen `#4C8DFF`, other `#2A2A2A`); the focus ring is drawn outside them with a gap so it shows on the blue one. Where a label and its pair do not fit one line (big type, narrow screens) the label goes above its pair, which fills the width.
- **The result** is a dialog over the route page (the session stays while it is open), not over the map; Controls opens the sheet there.
- **The sheet** is the app's sheet at the top (the options' sheet) with the header "Navigation" in the title path; its line is two lines where it does not fit one.
- **The preview scrolls** where it does not fit (big type, 480x320, 320x480): the page has the lists' scrollbar (the Send preview's).
- **Which route?** keeps the header **Follow route**: the canvas's "Which route?" is cut with dots in the header at 640x480 (the Esc button's room); the question is the page's first line. Its rows' counts are grey (plain values, the Routes rule), not green; where a count does not fit beside the name it goes to the line under the list.
- **The sheet's five rows** are the toolkit's rows (a finger's height, 79 px at 640x480; the canvas drew 70 px): on 640x480, 800x480 and 480x480 Stop navigation is below the half-row cue and comes into view with Down or a drag (480x320 and 320x480, with their smaller rows, show all five). (Fix round 1: six rows with Back, the list opens at its end.)
- **The blocked preview** shows the reason in the amber box in amber, and a grey detail line under it where one helps (the firmware's version).

### Tests

`tests/test_route_follow.cpp` (the preview's rows, every warning and blocked text, Which route?, the result texts, the sheet's rows and their on flags, the status line, a control's answer, the fix); the package pins of phase A replaced by the strict ones (`DEVELOPMENT.md`, "Follow route (phase B)"). 136,214 unit checks, 0 failed (Follow 1,146, NavLink 19,852, Routes 20,223, Tracks 56,981, T114 model 310; plus the 144 of the shared test-common), the plain host build (`build.sh host`, run once after the last code change; no sanitizer build); 924 scene files, 2,450 renders: 2,449 PASS and 1 FAIL in that run, `qa-narrow-routes-page-rename-osk` (its script tapped Rename once, as when Rename was the options' first row; fixed during the run in `gen_routes_scenes.py` with a second tap: the qa and qa-small forms passed in the same run, the narrow one passed re-run alone on the same binary). Follow: 72 scene files, 192 renders, all PASS.

### Not tested without a board, and the open questions

- **Nothing ran on a board** (BOARD-TESTS.md T14; its steps 3 and 4 make the device navigate: owner's approval).
- The added words in `nav_text.hpp` are proposals ("Not started", "No answer", the go-to line, "another route", "a route", the refused control).
- With the state unknown the sheet's focus starts on **Stop navigation** (the only control on): Enter there stops. Should the focus start on Back instead? (Answered by the design QA: Back; see fix round 1.)

## Follow route, fix round 1: after the design QA (0.8.0~draft.1, 2026-12-12)

The design QA of phase B asked for eight changes; all are in, nothing else changed. Still a draft: `app.json` keeps `0.8.0~draft.1` and `"draft": true`; nothing on a board, in the registry or in `packages/`.

### Accepted as they are (recorded at the QA's request)

- **A blocked preview dims Follow** (artboard F, design checklist D-81: a control drawn but without an action now): the button stays in its place, dimmed, does nothing, and the reason is in the amber box.
- **The sheet's rows that do not apply now are dimmed** (D-81), not hidden: Next point at the last point, Previous point at the first, the route rows during a go-to; a dimmed row takes the highlight and Enter there sends nothing (scene `controls-dimmed`).
- **The chosen segment is filled `#4C8DFF`** (Forward / Reverse, Nearest leg / First point), the blue of the rest of the app.

### The changes

| QA item | Change |
| --- | --- |
| 1. The sheet's focus | The highlight starts on **Back**, also when the state is known (never on Pause, never on Stop when the state could not be read). An answer never moves it: the sheet is built again after each answer and puts the highlight back on the row the user moved it to (by its place: Pause and Resume share one), or on Back when the user has not moved it or that row is gone (`rfollow::sheet_focus()`). While the state is read again after a control the control rows stay in their places, dimmed. No control is pressed in the 400 ms after the sheet was built (`FollowUi::built_ms`, the preview's and footer's `bar_ms` guard): a key pressed as an answer arrives cannot land on a control. Back itself is not guarded. |
| 1. (follows from it) **Back under the controls** | To start on Back while the device navigates, the sheet has a sixth row **Back** after Stop navigation (the canvas drew five rows and no Back there). The rows keep their order; Back is the last row in every state. |
| 2. The state line | Built from parts ("Following Harbour loop", "point 4 of 12", "2.7 km to go") joined by " · "; where the line does not fit, the page breaks it **between parts only**, the break standing for the "·" (`fit_parts()`): "2.7 km", "to go" and "point 4 of 12" are never split, no line starts with "·" (320x480 too). A no-break space was not used: LVGL also breaks at the "." of "2.7", and the scenes match the label's text. Paused is shorter: "Paused on Harbour loop · point 4 of 12 · 2.7 km to go" (was "Paused · Following Harbour loop · ..."), one line at 640x480 and 800x480 like the moving line. A name longer than the line is wrapped inside its own part. |
| 3. Stop reachable | The sheet's list keeps its bar at the right also at rest (`rest_scrollbar_cb`: LVGL's own bar geometry, drawn while the toolkit's list has hidden its bar). With the highlight on Back the list shows its end, so **Stop navigation is in view right above Back at every size** when the sheet opens; at 640x480 (rows of 79 px) Pause is then above the fold, behind the half-row cue and the bar. Rows not reordered. |
| 3. New scenes | `controls-twoline` (paused on a route with a long name: two lines, then Reverse refused: the answer line; the highlight stays on Reverse with Stop navigation under it), `controls-dimmed` (the last point: Next point dimmed, Enter on it sends nothing), `long` (a Latin name of 44 characters: the preview's card, the amber line with the device's 24-byte name, the sheet's line). |
| 4. The way forward | "Check the BLE GPS is on and connected, then try again." after **Link lost: nothing was started.** (preview and result), **Link lost: nothing was done.** (a control), **Could not read what the BLE GPS is doing now.** (the sheet) and **Could not read every route on the BLE GPS.** (the preview; it said "Try again."). The preview's non-blocking "Could not read what the BLE GPS is doing now. Following this route replaces any navigation in progress." keeps its words: Follow is the way forward there. |
| 5. README | The keys table has rows for the Follow preview, Which route? and Navigation controls. |
| 6. Which copy | After "Which route?" the preview's card has a third line **Copy** "2 of 2" (the chosen copy's place in that list; the device keeps no date for a route). |
| 7. The replaces warning | Shorter: "The BLE GPS follows Ridge walk now (point 3 of 7). Follow replaces it. Nothing stored on the device is changed or removed." (was "is following" and "Following this route replaces it"; the go-to, other-route and same-copy forms alike). The page's bar shows at the right when the warning is below the fold; the scenes check that Down on Cancel brings the whole text into view (`expect whole`) at every size, 480x320, 480x480 and 640x480 among them. |
| 8. This record | The three acceptances above. |

### Tests

136,257 unit checks, 0 failed (Follow 1,189, NavLink 19,852, Routes 20,223, Tracks 56,981, T114 model 310). Scenes: the Follow scenes only, as the QA asked (not the full `build.sh host` run): 81 scene files (27 in each of the three groups), 216 renders. In the first run 78 files passed; `qa-follow-long`, `qa-follow-preview-replaces` and `qa-follow-which` failed at 480x480 on their own scripts (words checked before the page was scrolled: the Copy line and the long name push the Start at pair and the amber box below the fold there); corrected in `gen_follow_scenes.py`, the nine files of those three scenes re-run: all PASS. No Routes scene changed. Not tested on a board.
