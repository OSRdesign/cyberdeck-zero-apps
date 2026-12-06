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
