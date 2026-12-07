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
