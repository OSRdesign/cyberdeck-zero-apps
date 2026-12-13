# Deck Atlas: user guide

Back to the [app page](../README.md).

## Install

Settings > Apps > Available > Deck Atlas (category Tools), or by hand:
`sudo dpkg -i deck-atlas_0.8.0_arm64.deb` (`_amd64` on an x86-64 PC), then `sudo apt-get -f install` if a dependency is
missing. Remove with `sudo dpkg -r deck-atlas` (your maps and settings stay).

## What it does

Three tabs, switched by the strip at the bottom (or Tab / Shift+Tab); the Map tab also has the Menu button (Places: see [Places](#places-040); tracks: [GPX tracks](#gpx-tracks-060); routes: [Routes](#routes-070), [Follow a route on the BLE GPS](#follow-a-route-on-the-ble-gps-080)):

- **Map.** The engine's map widget over the whole area. Drag to pan (or the arrow keys: an eighth of the view, a half
  with Shift); zoom with the + / - buttons at the right edge, the + and - keys, Page Up / Page Down, or a double tap.
  The scale bar is at the bottom left (km or miles), the credit of the map in view at the bottom right, both on the
  very bottom edge of the view, on one line, in the smallest font the toolkit has. The zoom
  goes one level deeper than the map's last level ("overzoom": the deepest tiles magnified). When no imported file
  covers the view, a plate says **No map here**; on the first run with nothing imported it says **No map yet. Import a
  map file in Sources.** An online source that cannot fetch says why in the engine's strip at the top ("Offline: saved
  tiles only", "This source needs an API key", "Daily tile limit reached: saved tiles only"...). The view (centre and
  zoom) is remembered; the first run centres on the first imported file, or shows the world.
- **Sources.**
  - *Map shows*: every map file (each tile from the first file, in id order, that has it), one file, or an online
    source that is switched on.
  - *Map files*: each imported file with its size and zoom levels. Its page: Show on map (fits the file in the view),
    Remove (asks first; a copied or converted file is deleted, a file read in place on a stick is only forgotten), and
    the facts: name, file, size, zooms, tiles, area, how it is kept, what was imported, the date, its attribution.
  - *Import a map*: the file browser (the home folder and every USB stick or card mounted under `/media`,
    `/run/media` or `/mnt`; folders, `.mbtiles` and `.pmtiles` files, nothing else). A tile folder (zoom folders of
    column folders of tiles, MapTileDl's layout, or a TMS folder with `tilemapresource.xml`) shows one row, *Import this
    tile folder*, with its zoom levels. An archive offers **Copy** (recommended: it stays when the stick is out) or **In
    place** (read on the stick; listed as missing while the stick is out). Before it starts, the free space is checked
    (the folder's size plus 5 % and 16 MB, or the file's size). The import page shows the phase, a bar, "N of M tiles",
    the rate and the time left, and **Cancel** (a cancelled folder import goes on where it stopped next time). The
    result: tiles, size and rate, then Show on map. The import runs on a worker thread (the screen keeps
    responding; Esc on the page cancels it).
  - *Online sources*: OpenTopoMap, Thunderforest Outdoors and Geoapify OSM Bright, each with its state in a word (Off,
    On, Needs key, Offline, Paused by server, Daily cap reached with the counts, Server busy, No connection, No libcurl,
    Another app, Cache full) and, for the keyed ones, a key row (*Key saved* / *No key*). A tap on a source's row
    switches it: a source that needs a key and has none opens its **key page** first; the first time a source is
    switched on, the **terms dialog** shows its name, the app's own plain-language text for that source (what it is and its rules in a
    sentence or two), a privacy line (the tile provider can see your IP address when tiles are fetched; tiles already
    saved on the SD card are not fetched again), "Daily limit in this app: N requests", "Check the provider's current terms before relying on
    this." with the provider's address as plain text, and the map data credit; **Cancel** or
    **I agree, enable**. The acceptance is remembered per source; switching it off and on again does not ask again.
    Switching a source on shows it on the map. The area download is not offered (the engine's phase 0.2).
- **Settings.** Units (km / mi), Display scale (Auto / 1x / 1.5x / 2x; Auto shows what it chose), Offline mode (no
  tile request at all), Cache size (Auto / 128 MB / 256 MB / 512 MB / 1 GB: the cap of the saved online tiles; Auto is
  the smaller of 512 MB and 10 % of the free space), Clear saved tiles (asks first; imported files are never touched),
  the saved tiles now, the GPS receiver group (GPS, Port, Speed: see GPS below), and About: the version, the attribution of the map shown and of every source, the credits.

## The API key field

The key page's field is the toolkit's password field (masked, with its show / hide toggle):

| Do | With |
| --- | --- |
| Save | Enter, or **Save key** |
| Select | Shift + Left / Right / Home / End; a double tap on a word |
| Select all | Ctrl+A (a keyboard, or Ctrl then A on the on-screen keyboard) |
| Paste | Ctrl+V or Shift+Insert; by touch: tap in the field, tap the small handle under the caret, **Paste** |
| Copy, Cut | not offered: a password never leaves the field |

Typing, Backspace, Delete or Paste replace the selection. Paste reads the launcher's clipboard (launcher 0.10.12 or
later; on an older one nothing happens): copy the key in another app, or from a shell with `cyberdeckzero-ctl clipboard
set <key>` (the shell may keep it in its history). The clipboard forgets its text after 10 minutes. A paste drops line breaks and is cut at 127
characters.

## GPS (0.2.0)

Settings > **GPS receiver** has these rows: **GPS** (Off, the default; On: since 0.3.0 the saved value is the same as the old "Auto"),
**Source** (Auto, USB, Bluetooth: see [Bluetooth GPS](#bluetooth-gps-030) below), **Device** (the Bluetooth GPS), **Port** (Auto, or one of the serial ports
present, `/dev/ttyACM*` and `/dev/ttyUSB*`, known receiver or not, one tap for the next) and **Speed** (Auto, 9600, 4800, 38400, 115200). With
GPS Off the app opens no port at all and the Map tab is exactly what 0.1.0 drew.

- **Listen-only.** The reader only reads NMEA 0183 sentences (`$GP`, `$GN`, `$GL`, `$GA`... `RMC`, `GGA`, `GSA`, `GSV`). It
  opens the device read-only and never sends anything (no UBX or NMEA command, nothing to switch on or configure); the
  package test checks that no source of the reader contains a send call. Every sentence needs a valid `*HH` checksum.
  (The kernel raises DTR when any program opens a serial port, and some boards reset on that. That is why **Port = Auto
  opens only known GPS receivers**, below, and never anything else.)
- **Finding the receiver.** Port = Auto opens only a serial port whose USB identity (idVendor:idProduct in sysfs) is on
  a short built-in list of GPS receivers (`src/core/gps_ids.cpp`): **u-blox 1546:\*** (all), **Prolific 067b:2303** and
  **067b:23a3** (the PL2303 bridges of the common GPS pucks). Every other serial port is **never opened in Auto**: a CH340
  (1a86:\*, the mmWave radar), a CP210x (10c4:\*), an FTDI (0403:\*), an ESP32 or LoRa board (303a:\*, ...), a port with
  no USB id. With only such ports present the chip shows the crossed-out dish. Other serial ports are listed in
  Settings > GPS receiver > Port: pick one there if your receiver is not found by itself, and it is opened as chosen
  (that is your decision, and it is the only way such a port is ever opened). Several known receivers: the u-blox
  first, then the others in port order; the first one that talks is used. Auto looks at the ports every 2 s.
  A port is the receiver when two valid sentences arrive; Auto speed listens 2.5 s each at the
  speed that worked last, 9600, 4800, 38400 and 115200. A port that is busy (another app has it), denied or silent is left
  alone for 2, 4, 8, 15, then 30 s. Plugging in or pulling out is noticed while the app runs; a receiver that goes silent for
  10 s is found again when it talks. Nothing blocks the screen: the reader runs inside the app's 100 ms timer.
- **On the map.** With a fix: a filled blue dot with a white outline, a translucent accuracy ring (HDOP x 5 m, 3 to 100 m,
  drawn when wider than the dot) and, above 1 m/s with a known course, a heading wedge. No valid fix sentence for 5 s: a
  **hollow** dot, no ring. No fix yet: no dot. The **GPS chip** under the map's top edge (left, below the "overzoom" badge) is a
  satellite dish with three reception bars, drawn with LVGL primitives; the number of lit bars carries the level, the
  colour backs it up:

  | Chip | Meaning |
  | --- | --- |
  | dish crossed out, three outlined grey bars | no receiver: no device, no access to the port (`dialout`), only other serial ports in Auto, or a port that sends no valid sentence |
  | 1 red bar | the receiver is connected (valid checksummed sentences in the last 3 s, not just an open port) and has no fix |
  | 2 orange bars | a 2D fix, or a 3D fix with weak geometry (HDOP above 5, fewer than 5 satellites used, or either unknown) |
  | 3 green bars | a good 3D fix: HDOP 5 or less and at least 5 satellites used |
  | the bars of the level dimmed to 40 %, a small "!" | the fix is stale: no valid fix sentence for 5 s |

  A tap on the chip, or the **S** key, opens the **GPS status page** (below). GPS off: no chip.
- **GPS status page.** Three ways in: a tap on the chip, the **S** key, and Settings > GPS receiver > **Status** (its value
  is the receiver's state in two words, and it is there with GPS Off too). Esc, or the header's Esc, goes back to where it
  came from (the map or Settings). One scrolling page of cards (two columns on 640x480, one on the narrower canvases;
  scroll with Up / Down, Home / End or a drag), updated while it is open (a part is drawn again only when its data changed):
  - **Receiver:** the dish chip drawn at the same state as on the map, beside the state in words (Searching for satellites,
    2D fix, 3D fix, No GPS receiver found, No access to the port (dialout group?), Receiver connected, no data) and a second
    line (Good 3D fix, Fix with weak geometry, signal lost and how long ago); the device (the USB product string, else the USB
    id), the port, the speed (9600 baud, "(auto)" when found by listening), sentences per second, the last data (N s ago), the
    count of sentences with a bad checksum, and how the port was chosen (Auto: known receiver, or Chosen by hand).
  - **Position:** latitude and longitude (6 decimals, N S E W), altitude (MSL), the accuracy (± m, the HDOP value the ring on the map
    uses; written +- m when the font has no plus-minus sign), speed (km/h or mph by the Units setting, m/s small), course (degrees and a compass word), the UTC date and time of the
    fix. A hyphen where a value is unknown.
  - **Dilution of precision:** HDOP, VDOP, PDOP (from the receiver's GSA), the fix mode and the satellites used.
  - **Satellites:** in view and in the fix; a legend with a count per system (G GPS, R GLONASS, E Galileo, C BeiDou, J QZSS, S SBAS);
    the **sky plot** (N up, rings at 30 and 60 degrees, a dot per satellite by azimuth and elevation: filled = used in the
    fix, a ring = in view only, the system's letter inside, the PRN beside it where there is room); the **signal bars** (one
    per satellite in view, by system then PRN, height = signal on a 0 to 50 dB-Hz scale with lines at 25 and 50, solid = used in
    the fix, outlined = in view only, a short stub = not tracked yet; the letter and the PRN under the bar; more satellites than
    fit in a row wrap into further rows). The six system colours (sky blue, purple, yellow, violet, light grey, teal) are a
    colour-blind-safe set; the letters carry the information too, and red, orange and green are used only for the chip.
  - The footer repeats the promise: the app never transmits to the receiver, and the position never leaves the device.

  GPS Off: the page (from Settings) says "GPS is off. Switch it on in Settings > GPS receiver." and nothing else; no port is
  opened. The page only reads what the reader already keeps; it adds no I/O.
- **Follow.** The crosshair button below the zoom buttons (or **G**; **Home** turns it on and recentres): the map keeps the
  position at its centre on every fix, at the zoom it has. A pan (drag, arrow key, double tap away from the centre) turns
  it off; zooming does not. The button is highlighted while follow is on. Off by default.
- **position.state.** While the GPS is on, the app writes the deck's position for other apps to the launcher's state folder
  (`$APPLAUNCH_STATE_DIR`, else `$XDG_RUNTIME_DIR/applaunch/`, next to `status.state`; report 054 section 6.3), atomically
  (temporary file, rename), at most once a second, only when it changed. Keys (key=value, unknown keys are ignored, an absent
  key means unknown): `v=1`, `gen`, `pid` (believe the file only while it is alive), `writer=deck-atlas`, `fix` (0 none, 2 2D,
  3 3D), `lat`, `lon`, `alt_m`, `speed_mps`, `course_deg`, `acc_m`, `hdop`, `sats_used`, `sats_view`, `utc` (the receiver's
  time of the fix), `mono_ms` (CLOCK_MONOTONIC at the fix: the age without trusting the wall clock), `source` (`usb:1546:01a8`
  or `serial:ttyUSB0`). No fix, a lost receiver or a stale fix writes `fix=0` with no position; switching the GPS off or
  leaving the app removes the file.
- **Privacy.** The position is never sent anywhere by the app: it is drawn on the screen and written to `position.state` on
  this deck. The GPS adds no network use; the online sources keep the rules above.
- **Not in this version:** setting the system clock from the receiver (later, as an offer with a sudo prompt), tracks, a GPS
  page with the satellites, recording while the app is hidden.

## Bluetooth GPS (0.3.0)

A GPS that talks Bluetooth LE and offers the standard **Location and Navigation** service (the T114-GPS, for one) can feed the map
instead of a USB receiver. Atlas only **listens** to it.

**1. Pair it in the launcher, not in Atlas.** Atlas never pairs, trusts or removes a device and never switches Bluetooth on. In the
launcher open **Settings > Bluetooth**, switch the GPS on, keep it close, find it in the list and pair it (type the passkey the GPS
shows, if it asks). When it shows up as paired there, you are done in the launcher.

**2. Choose it in Atlas.** Settings > GPS receiver:

1. **GPS**: On.
2. **Source**: **Auto** (a USB GPS when one is plugged in, otherwise the Bluetooth GPS you chose), **USB** (never touches
   Bluetooth) or **Bluetooth** (never opens a serial port). Port and Speed belong to a USB receiver, so they are hidden when the
   source is Bluetooth; the Device row is hidden when the source is USB.
3. **Device**: the page (titled "Device") lists the devices **already paired in the launcher that send a position**. Tap yours: its row says "In use" (or "Chosen" until it is connected) and
   Atlas connects. Every row of the choice pages has a white dot, like the rows that act elsewhere. On the GPS source page the line under the list describes the row that is highlighted. **None** only stops Atlas from using the device: it stays paired. The first time you open the page a short dialog
   says how it works. There is no scan: the list is what Bluetooth already knows. If your device is not listed, pair it in the
   launcher first (switch the GPS on and keep it close while you pair), then come back.

**What you see.** The map's GPS chip (a dish as high as the chip, three bars, on one opaque plate; since 0.3.1 the same measures at every screen density) gets a Bluetooth sign next to the bars, in proportion: **blue** while the link is up, **grey** while it
is not; a USB GPS has no sign. While Atlas is connecting the dish is shown with outlined bars, not crossed out; crossed out
means there is nothing to connect to (no device chosen, not paired any more, Bluetooth off or missing, no answer). A tap on the chip
opens the status page; it says why in words (see below). Small notices (4 seconds, no sound) tell what happens: "Bluetooth GPS
connected: T114-GPS", "Bluetooth GPS lost. Trying again.", "Bluetooth GPS is back.", "T114-GPS is not paired any more.",
"Bluetooth is off.", "T114-GPS does not answer.", "T114-GPS battery low: 18 %." and, with Auto, "Using USB GPS." or "Using Bluetooth GPS.".

**Connecting.** When the GPS is On and a device is chosen, Atlas tries once a moment after the first screen, then again after
2, 4, 8, 15 and 30 seconds, and every 30 seconds after that while Atlas is in front. No pop-up for a failed try. After 60
seconds with no answer the page says "T114-GPS does not answer" with a hint. **A Bluetooth GPS talks to one device at a time**: if your
phone holds it, Atlas cannot reach it (it cannot tell who holds it; disconnect it from the phone). If the launcher already
connected the GPS (a paired device may reconnect by itself) Atlas simply shares that link and leaves it as it was when it quits; a
link Atlas opened itself it lets go of.

**The status page for a Bluetooth GPS.** Receiver: Source, Device (the name), Link (Connected, Connecting, Reconnecting, Not
answering), Battery (only if the device has one; amber with "(low)" at 20 % or less), Updates (about 1 per second), Last data;
Position (latitude, longitude, altitude, accuracy, speed, course: the T114 sends a course only from about 3 km/h, so it shows a
hyphen when you stand still); Precision (HDOP, Fix, Used, In view). **There is no sky plot and no signal bars**: a Bluetooth GPS does
not send the satellite table ("Sky and signal: Not sent by a Bluetooth GPS. Plug in a USB GPS to see the sky plot and the signal
bars."). With Auto and a USB GPS plugged in too, the USB GPS is used and the page lists the other one as "Also found: T114-GPS, not used".
The footer says "Atlas only listens to the Bluetooth GPS. Your position never leaves this device."

**Forget or unpair** only in the launcher (Settings > Bluetooth). If the pairing is gone (you removed it, or the GPS forgot it), Atlas
says "<name> is not paired any more": remove the old entry in the launcher and pair it again, no need to restart Atlas.

**position.state** says `source=ble` for a Bluetooth GPS (never its address). The address of your device is kept in
`~/.config/deck-atlas/settings.conf` (keys `gps_source`, `gps_ble`, `gps_ble_name`, `ble_hint`) and the log, nowhere else.

**Needs:** the `bluez` package (the deck has it; the package only recommends it) and Bluetooth switched on. Without Bluetooth Atlas keeps
working with a USB GPS. The radio of a Zero 2 W / 3A+ is shared between Wi-Fi, the Bluetooth keyboard and this link: if typing
lags while the GPS is connected, tell us.

**What was tried on a board.** The Bluetooth GPS was tried with a T114-GPS on a Pi 4B (800x480): choosing the device, connecting, the
status page, a link the launcher already holds, and a walk outdoors. **Not tested on a board:** touch, a USB receiver together with the
Bluetooth GPS, a lost pairing, Bluetooth switched off, a phone holding the GPS, the radio sharing of a Zero 2 W, and the portrait
boards. If one of these misbehaves, the status page and the log (`journalctl`, lines `ble:`) say what Atlas saw.

## Places (0.4.0, Rename 0.4.1)

Places are spots you name and keep: a car park, a camp, a view. They show on the map as pins, they are listed on a page of their own, and
they can come in from and go out to GPX files. They stay on this device until you send them to a BLE GPS yourself (see [BLE GPS waypoints](#ble-gps-waypoints-050)); there is no network.

**What was tried on a board.** Places was tried on seveninch (Pi 4B, 800x480) with a keyboard. **Not tested on a board:** the touch steps (the 3 s hold, the Menu button, the taps), a real export to a USB stick, 2000 places at once, a damaged `places.gpx`, Alt+Tab, the keyboard focus ring (checked only in headless scenes), and the portrait boards.

**The Menu button.** On the map there is a plate with three lines at the top left (the GPS chip, when it shows, is right of it). A tap on it
(or Ctrl+O, or a hold of 3 s on a point of the map) opens the **Map menu**: Places (with how many), Add here, Add at map centre, Import GPX, Export
places (when there is something to export), and, with the GPS on, GPS status and Follow me. With a keyboard the rows show their keys (P, N,
Shift+N, S, G). Esc, or a tap outside the sheet, closes it.

**On the map.** Each place is a pin with its name from zoom 14. Below zoom 14 the pins become small dots without names. When more than about 30
places are in view the names are left off (the pins stay), so a crowded map stays readable. A tap on a pin (the touch area is 7 mm wide) selects
it: a bubble shows its name and, with a GPS fix, the distance and direction ("120 m, west"; miles when Settings says so). A tap on the bubble, or
Enter, opens the place; a tap elsewhere on the map, or Esc, deselects. With a keyboard, ] and [ select the next and the previous place around the centre of the map.

**Hold 3 s on the map.** Keep one finger still on a point for 3 seconds (a ring fills from half a second; moving or lifting cancels): the sheet
"This point: <latitude>, <longitude>" offers **Add place here**, **Add at my position** and **Places**. Everything the hold does is also in the
Menu button, so a finger without patience is never stuck.

**Add.** Add here (N) puts a place at your position: it needs a live fix (a 2D or 3D fix that is not stale and not older than 10 s; a last-known
position is never used). The name is the next free "Place 7" (selected: typing replaces it, Enter keeps it), the dialog shows your position and, from a
3D fix, the elevation. Without a position it says why ("GPS is off", "No position yet", "Position is old") and offers **Add at centre**. Add at map
centre (Shift+N) works without a GPS: a red crosshair marks the centre while the dialog is open, there is no elevation. A name is 1 to 100 characters;
control characters are removed.

**The list.** Places > Places. The bar has **Add**; beside it "47 of 2000 places" (amber at 2000); under it the hint ("Hold 3 s: options", or "Ctrl+O:
options" with a keyboard). The first row is **Sort**: Nearest (needs a position), Name, Newest; Enter or a tap on it gives the next value. Without a
position the list is sorted by newest and says so in amber. With a physical keyboard there is a **Search** field: just type (it matches names and notes,
ignoring case, at once; Esc clears the text, a second Esc goes back). Without a keyboard there is no search field: use Sort by Name. Each row is the name (cut
with dots), the distance in green, and a chevron. The order is computed when the page opens and when Sort or the search changes, never under your finger; the
distances refresh every 10 s.
**Options of a row** (Ctrl+O, or a hold of 3 s on the row): Show on map, Rename (Ctrl+R), Edit position, Export this place, Send to BLE GPS (Ctrl+S), Delete (it asks), then Import GPX and Export all
places. Ctrl+O on an empty list offers the last two. The list can hold **2000** places; at 2000 Add is dimmed and the map menu's Add rows say "Places are full".

**The place page.** The name (two lines at most), the distance and direction, the note when there is one, and, for a name over 24 bytes, a grey line "The BLE GPS keeps 24 bytes. It shows: ... Atlas keeps the full name." (the
device cuts a name when you send it; the name stored in Places is never cut). Rows: Latitude, Longitude, Elevation, Created (UTC, grey information), then
**Show on map** (centres the place at zoom 16 or closer, selects it, switches Follow off), **Rename**, **Edit position**, **Send to BLE GPS** (Ctrl+S), **Delete**.
**Delete** asks with the focus on Cancel (Enter alone cancels; Tab, Right or Down moves the ring to Delete and Enter confirms; Left, Up or Shift+Tab go back; a tap works too) and cannot be undone; Atlas keeps one backup, `places.gpx.bak`.
**Edit position:** one field, "latitude, longitude": `12.3456, 65.4321`, `N 12.3456 E 65.4321`, `12.3456 S, 65.4321 W` (signs or N S E W); Use map centre and Use my position fill it;
a wrong text is explained in one line and the field stays. By keys: Tab / Shift+Tab or Down / Up walk a blue ring over Use map centre, Use my position, the field, Cancel and Save; Left / Right move between the two buttons of a row; Enter acts (in the field it saves). Typing a new position or Use map centre clears the place's elevation (it shows "unknown"); Use my position sets it from a 3D fix (else clears it).
**Rename and Add use the toolkit's text field:** with a physical keyboard you type and press Enter; without one the on-screen keyboard shows by itself (no button summons it). Rename opens with the old name selected, like Add place: typing replaces it; press Left, Right, Home or End to keep the name and edit it.

**Import GPX.** Menu > Import GPX: the file browser (your home folder and every USB stick or card; folders and `.gpx` files only). Choosing a file reads it and shows a **preview**
before anything is written: "38 places", "9 skipped", and the reasons: **New**, **Already here**, **No position**, **Over the limit** (when the list would pass 2000). Import 38 adds the
new ones in one save; Cancel (or Esc) adds nothing. A place is "Already here" when a stored place has the same name (ignoring case) within 5 m; so importing the same file twice adds nothing the second time.
A file that also holds **tracks** shows the preview of places and tracks together (see [GPX tracks](#gpx-tracks-060)); a file without tracks is read as described here: places (waypoints) with name, position, elevation, time, symbol and note; routes and every other tag are left out, and the file you chose is never changed.
A file that is not GPX, is cut or damaged, or is over 16 MB says so and changes nothing; a file with routes only says "Nothing to import".

**Export.** Menu > Export places (or "Export this place" in a row's options): a GPX 1.1 file with name, position, elevation, time, symbol and note of each place. **What**: all places or the one;
**Where**: the first USB stick or card that is really mounted (an empty folder under /mnt, /media or /run/media with nothing mounted on it is not a stick), else your home folder (the row opens a folder chooser to change it); **File**: `places-2026-12-06.gpx`, or `<name>.gpx` for one place (a name that exists gets -2, -3...). Save file
writes it through a temporary file and tells you where it went. If the stick is full or read-only it says so, and nothing is left behind.

**Where the places are kept.** `~/.local/share/cyberdeckzero/places/places.gpx` is the whole store (any GPX viewer opens it); `places.gpx.bak` is the file as it was before your last change. Every change
is written whole through a temporary file and a rename, so a power cut leaves the old file. A damaged `places.gpx` is kept next to the new one as `places.gpx.damaged`. Atlas has no setting for Places.

## BLE GPS waypoints (0.5.0)

Up to 0.5.0 this was called **T114 waypoints**; from 0.6.0 the screens say **BLE GPS**, because the device can be any capable Bluetooth GPS. The one
tried so far is the **T114-GPS** (a small GPS and mesh device that Atlas can already use as a Bluetooth GPS): with firmware 0.10.0 or newer it also keeps **waypoints**, named spots, up to 128. Atlas can **send** your places to the device,
**receive** the waypoints it holds (the marks you made on the device included) and **back them up to a file**. It does this over the same Bluetooth link, and it follows the same rule as everything else in Atlas that touches a device:
**you see what would happen before anything is written**, and Atlas never deletes a waypoint on the device, never pairs it, never switches Bluetooth on.

**What was tried on a board.** Tried on seveninch (Pi 4B, 800x480) with a real T114-GPS on firmware 0.11.0. **Not tested on hardware:** the T114 switched off in the middle of a send (Link lost), leaving Atlas in the middle of a send, the real error text when another device holds the T114, firmware 0.10.0 (a scripted T114 only), and any other Bluetooth GPS. The steps are in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md), T11.

**Before you start.** Pair the BLE GPS in the launcher's Settings > Bluetooth, then choose it in Atlas: Settings > GPS receiver > Device. One device does both jobs (the GPS and the waypoints). The device talks to one device at a time: close the phone app that may hold it.

**The BLE GPS page.** Map menu > **BLE GPS waypoints** (key **T** on the map). The card at the top is the link: the name, how it is (Connected, Connecting..., Not connected, In use by another device, Bluetooth is off, No BLE GPS chosen,
Not paired, Firmware too old; the page's title is just "BLE GPS", and "Receive" on the receive page) and, when it is connected, the firmware, the waypoints it holds ("8 of 128"), its free space and, when the Bluetooth GPS is on for the same device, its battery. Atlas connects when the page opens and tries again every few seconds while
it is open. The three rows are dimmed until the device is connected; a press on a dimmed row says why (a line, or a short dialog). Keys: **Ctrl+S** Send, **Ctrl+R** Receive, **Ctrl+B** Back up, Esc back. When you leave the pages the link is let go
(a link the GPS holds stays).

**Send places to BLE GPS.** Step 1, which places (the page is titled "Send places"): **All places**, **Places on the map view** (the ones the Map tab shows now) or **Pick places** (a list with a box in front of each: a tap or **Space** ticks, **Ctrl+A** ticks all or none, the buttons are
Cancel, All / None and Next with the count; Tab and the arrow keys reach the buttons). Step 2 is the **preview**, always: Atlas reads the device's waypoints first, then counts what would happen, one group per place:
**New** (will be sent), **Name cut to 24 bytes** (the device keeps 24 bytes of a name; the row shows the name as it will get it and "was 63 bytes"; Atlas keeps the full name), **Already there** (the device holds the same place: the same name, ignoring case,
within 5 m), **No room (128 limit)** (the device is full: the first places that fit are sent, in list order, the rest are listed in red and the amber note says how to make room: delete waypoints on the device itself) and **Skipped** (the same place
twice in your selection). The button says **Send 12**; it is dimmed when there is nothing to send. With T114 firmware 0.10.0 an amber line says the T114 keeps no time: the places go without it. Only the button starts the sending. Progress shows a bar, "7 of 12" and the name
of the place being sent; **Cancel** (or Esc) stops after the place in flight, no question asked: what was sent stays and sending again is safe. The result is a dialog: "12 sent, 2 already there, 1 skipped.", or "Cancelled", or "Link lost":
"7 of 12 sent; the rest was not sent. Sending again is safe." with **Send again**, which goes back to the preview (the places that arrived now count as Already there). Atlas sends one place at a time and counts only what the device confirmed.

**Send to BLE GPS on one place.** On the place page, and in a Places row's options (Ctrl+S on the row): the BLE GPS page connects, reads the device and shows the preview of that one place.

**Receive from BLE GPS.** Atlas reads all the waypoints ("Reading the BLE GPS", a bar, Cancel), then shows a preview: **New** and **Marks made on the BLE GPS** (the points you made with "mark here": they keep their name "Mark 3" and their date and time, shown in the list; with T114 firmware 0.10.0 they
have no date) are ticked and can be unticked; **Already here** (the same name within 5 m of a place you have) and **No position** are greyed and cannot be added. **Add 5 to Places** adds the ticked ones in one save; the places get the device's name and symbol. If Places is full (2000) the button is dimmed and an amber
note says so. Receiving again offers only the places you unticked the first time (everything you added is Already here). A device with no waypoints says "Nothing to receive".

**Back up the BLE GPS to a file.** Reads everything on the device and saves it as a GPX file, `gps-2026-12-07.gpx` (until 0.5.0 it was `t114-<date>.gpx`; the page is titled "GPS backup"), to the first USB stick or else the home folder (the **Where** row opens the same folder chooser as Export). Places is not changed. A waypoint without a position is left out. If the stick is full or read-only it says so, and if no stick is mounted there any more it says "No USB stick found. Choose another place."; nothing is written. The Where row works as in Export: a stick only when one is really mounted, else the home folder.

**If you leave Atlas while a send is going (Alt+Tab, or the launcher closes it), the send is cancelled cleanly: what the device confirmed stays, nothing is half-written, and the result says Cancelled when you come back.

**What Atlas does not do.** It does not delete a waypoint on the device (a full device is emptied with its own buttons), has no "Go to" on the device, does not pair, does not switch Bluetooth on, and does not scan. If the link is lost while sending or reading it stops and says so; nothing is half-written on your side, and what the device already has stays there. Sending a route to the BLE GPS is on the route page (0.7.0, see [Routes](#routes-070)).

## GPX tracks (0.6.0)

A **track** is the line of a walk: the points the GPS reported, with their time and height, kept as one GPX file. Atlas records a track while it is open and in front, shows tracks on the map, lists them with distance, time and climb,
and reads and writes GPX tracks. The BLE GPS waypoints are not involved (no Bluetooth write, no NavLink): tracks stay on this device until you export them.

**What was tried on a board.** Nothing yet: the pages, the recorder and the map lines are tested on the PC (unit tests, scripted fixes, headless scenes at eight sizes). **Not tested on a board:** a real walk, a real USB receiver or BLE GPS as the source, a power cut during a recording,
the launcher's Alt+Tab and close during a recording, a full disk, a pulled stick, the line widths on the glass, the speed of a long list on a slow card. The steps are in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md), T12.

**Recording only runs while Atlas is open and in front.** Atlas has no background mode (no `X-Background`), and the screens say so wherever it matters: in the start question, on the Recording page, when you leave and when you come back. A recording needs a **fix**: the GPS must be on
(Settings > GPS receiver) with a 2D or 3D fix younger than 10 s. The source is whatever the GPS settings say (a USB receiver, or the Bluetooth GPS; Atlas never pairs and never writes to the BLE GPS).

**The Map menu** has two new rows after Places: **Tracks (6)** (key **K**) and **Record track** (key **R**); while a recording runs the second row is **Recording 41:07** and opens the Recording page. On the map a **REC chip** sits under the Menu button and the GPS chip while a recording
runs: a red ring and dot and the recorded time ("REC 41:07"); amber with two bars when paused ("PAUSED 41:07"); amber "NO FIX" while the fix is lost. A tap on it (or R) opens the Recording page.

**Lines on the map.** The saved tracks that are shown are drawn in blue, 3 px with a white edge; the recording is red, 5 px with the same edge, with a green dot at its start. A hole in the fix (a gap) leaves the line open: Atlas never draws a straight line across it. A saved track is shown
only when you say so, except the newest, which is shown by default (**Space** in the list, the Track page's Show on map, the options sheet, or a tap on the mark in front of the name); **Hide all tracks** (key **H**, or in the options) hides every saved track at once. Your choices are kept in `settings.conf`.
A track far from the view costs nothing; a very long one is simplified for drawing (100,000 points become a few hundred vertices at the zoom you look at); the file keeps every point. The points of the tracks that are shown are held in memory (at most about 600,000 together).

**Start.** **Record** (the red button in the Tracks list, **Ctrl+N** there, **R** on the map, or Menu > Record track). If it cannot start it says why in one plain dialog and nothing is created: **Cannot start yet** (no fix yet), **GPS is off**, **Position is old** (the last fix is more than 10 s old),
**Tracks are full** (200). With a fix the start question shows the name ("Track 2026-12-08 14:32", the date and time of the first fix, UTC like every time in Atlas; you can rename it later), the source ("USB receiver (u-blox, ttyACM0)" or "Bluetooth GPS (name)"), the fix quality and the rule:
**a point every 5 s or 10 m moved, nothing while you stand still** (the 5 s rule needs 3 m of movement: a receiver's jitter at rest writes nothing). **Start** has the focus (Enter); Esc cancels.

**The Recording page.** Status line (a red dot and **Recording**, amber **Paused** or **Waiting for fix**) and, at the right, when the track was last saved ("Saved 12 s ago"; red **Cannot save** when a save fails). Six tiles: **Distance**, **Time** (the recorded time: pauses and fix gaps are not counted), **Speed** (now, and the average), **Points** (and the segments),
**Climb** (with the total descent) and **Altitude** (with the lowest and highest of the track); distance and speed follow Settings > Units (km and km/h, or mi and mph). Buttons: **Pause** / **Resume** (Space), **Stop** (S), **Map** (M). **Esc** goes back to the Tracks list; the recording goes on, and a notice says so.
While the fix is lost the status says so with the age of the last fix, the speed is blank, and a new segment starts when the fix is back (a gap, no straight line). On the small screens the tiles' second lines are left out.

**Stop** always asks: it shows what will be saved, then **Keep recording** (Esc), **Save** (focus, Enter) and **Discard** (red: Tab or Right moves the ring to it, Enter presses it, or a tap). A very short track (under 10 points or 50 m) says so ("Only 3 points, 12 m. That is probably not a walk."). **Discard** asks once more with the focus on Cancel
and keeps one backup copy, `last-deleted.gpx.bak`, until the next delete. Save writes the final file and the track is listed first (shown on the map).

**Leaving.** Esc on the map (the way out of Atlas) while a recording runs asks **Leave Atlas?**: **Stay** (focus) or **Save and leave**, which saves the track up to now and exits. If the launcher closes Atlas, the track is saved up to then. If the launcher keeps Atlas alive while another app is in front, nothing is recorded meanwhile; on return the recording is paused
with a gap and **Recording was paused** asks **Resume** (focus) or **Stop and save**. If the power goes, the next start offers **Recovered a track from 2026-12-08 14:32: 3.42 km, 41 min, 412 points. Atlas was closed before it was saved. Keep it?** (Keep, or Discard, which asks once more).

**If something goes wrong while recording.** **Cannot save the track**: the disk is full or read-only; the new points stay in memory, Atlas tries again every 30 s, the page says "Cannot save", and the dialog offers **Stop recording** (the Stop question) or **Keep trying**. **GPS receiver lost**: a USB receiver was unplugged; recording is paused with a gap; **Wait** (plug it in again) or **Stop and save**.
**Track is full**: at 100,000 points the track is saved and the recording ends.

**The Tracks list.** Tracks > **Tracks (n)** (K). The bar has **Record** (dimmed while a recording runs and at 200 tracks; then **Open recording** is beside it). Under it "6 of 200 tracks, 1 on the map" (whole, in the longest words that fit) and the hint ("Space: show or hide   Ctrl+O: options", or "Hold 3 s: options" without a keyboard). Each row is a mark, the name (cut with dots),
the distance and a chevron; the mark is a filled circle for a track that is shown on the map and an open one for a hidden track (a tap on the mark shows or hides it; so does Space on the row). The first row is the recording while one runs (a red value: REC, Paused or No fix). The line under the list tells the highlighted row's date, distance, time and climb. Newest first. Enter, or a tap on the row, opens the **track page**.
**Options of a row** (Ctrl+O, or a hold of 3 s): Show on map / Hide from map (Space), Rename (Ctrl+R), Export this track, Hide all tracks (H), Import GPX, Export all tracks, Delete (it asks). With no track: Import GPX only.

**The track page.** The name (two lines at most) and "2026-12-08, started 08:14"; the numbers as grey rows: **Distance**, **Time**, **Average speed**, **Points** ("312, 1 segment"), **Climb**, **Descent**, **Lowest**, **Highest** and the **File**; a track without elevation shows dashes and one amber line ("No elevation in this track."); a track without time shows dashes for the time and the speed.
Then the actions: **Show on map** (value Shown / Hidden; Space), **Zoom to track** (key **G**: the map fits the track; Z is the deck's Left key), **Rename** (Ctrl+R; the old name is selected: typing replaces it, Left or End keeps it), **Export** (Ctrl+E), **Delete** (it shows what goes and keeps one backup; the focus is on Cancel: Enter cancels, Tab then Enter deletes).
Climb is counted with a 3 m noise filter. There is no elevation chart: the numbers answer the usual question.

**Import.** Import GPX (the Map menu, the Places options, or the Tracks options) now reads a file's **tracks** as well as its places. The preview, shown before anything is written, counts both ("38 places, 4 tracks"; **New**, **Already here**, **No position**; **New**, **Already here**, **No points**, **Too long**) and lists the tracks of the file
with their state ("4.2 km, new"). A track is **Already here** when a stored track has the same name and the same start time (without a start time: the same name and number of points). With both kinds in the file the **Import** row chooses **Places and tracks**, **Places only** or **Tracks only**. The first row, **Import 38 + 4**, writes; Cancel or Esc writes nothing; the file is never changed.
Routes and extra tags are left out. A file with routes only says "Nothing to import"; a damaged file or one over 16 MB says so. A track over 100,000 points is not imported (**Too long**). A file without tracks is the Places import as before.

**Export.** **Export** on the track page (or "Export this track") and "Export all tracks" in the options: the same Export page as Places: **What**, **Where** (the first USB stick or card that is really mounted, else the home folder; the row opens the folder chooser), **File** (`morning-walk.gpx` for one track, `tracks-2026-12-08.gpx` for all, one `trk` each; a name that exists gets -2, -3), **Save file**. A GPX 1.1 file with
the points, time and elevation: other GPX programs open it. If no stick is there it says "No USB stick found" ("Plug in the stick, or choose Where > Home folder."); if there is no room, "Not enough space" with the sizes; nothing is left half written. An export of all tracks that would pass 15 MB is split into `tracks-<date>.gpx`, `tracks-<date>-part2.gpx`... so that Atlas can read every part back.

**Where the tracks are kept.** `~/.local/share/cyberdeckzero/tracks/` (next to `places/`): one GPX file per track, `track-20261208-143207.gpx` (the UTC start; the display name is inside, so any script works as a name and a rename rewrites the file). **These files are the store**: copy them by USB stick like any GPX. `last-deleted.gpx.bak` is the one backup; `<file>.gpx.damaged`
is a file that could not be read at the start (a notice names it; Atlas never deletes a file you put there); `<id>.gpx.rec` is the autosave of a recording that is going (written at once and then every 30 s); it is removed when the track is saved. At most **200 tracks** and **100,000 points** each.

**Limits.** No route following (no "follow this track", no off-track alert), no editing of points, no elevation chart, no recording in the background, no recording interval setting (5 s or 10 m), no totals across tracks, no tracks on the BLE GPS. Times are UTC. A fix without altitude gives points without height (no climb); a receiver without a date uses the deck's clock.

## Routes (0.7.0)

A **route** is a plan: an ordered list of points, each taken from one of your saved places or from the map's crosshair, joined by great-circle legs. Atlas makes and edits routes on the map, shows them, lists them with their length, reads and writes GPX routes (`rte`), and **sends one route to a BLE GPS** that keeps routes.
Atlas itself does not navigate: no turn instructions, no off-route alert on the deck. From 0.8.0 it can have the BLE GPS follow a route it holds ([below](#follow-a-route-on-the-ble-gps-080)).

**What was tried on a board.** seveninch (Pi 4B, 800x480): making a route, editing it, Rename, Export, Delete; the 3 s hold on every surface (injected touches); one real send to the BLE GPS: Sent, the device's free routes went from 13 to 12 of 16; the notice for a route of the same name. **Not tested on a board:** the BLE GPS switched off during a send (Link lost), Esc to cancel in the middle of a send, a real finger on the route rows, the portrait boards. The steps are in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md), T13.

**The Routes list.** Map menu > **Routes (n)** (key **U**, under Record track). Each row is a mark, the name, the length and a chevron; the mark shows or hides the route on the map (a tap on it, or **Space**). The line under the list tells the highlighted route's details; the count says "3 of 100 routes". The buttons are **New route** (Ctrl+N) and **Import GPX**; an empty list says "No routes yet".
**Options of a row** (Ctrl+O, or a hold of 3 s): Show or Hide, Rename (Ctrl+R), Export this route, Hide all routes (H), Import GPX, Export all routes, Delete (it asks; one backup, `last-deleted.gpx.bak`). Enter, or a tap on the row, opens the **route page**.

**The route page.** The header says Route and the card shows the name, **Length**, **Points**, **Legs** and **On BLE GPS** (Atlas's record of the last send from this deck: "sent <date>", "changed since" after an edit). Then **Show on map** (Space), **Zoom to route** (G), **Edit points** and **Send to BLE GPS** (Ctrl+S); Rename, Export GPX and Delete are in its options (Ctrl+O, or a hold of 3 s).

**The editor.** New route, or Edit points: the map with a **crosshair** at the centre and a plate with the name, the points and the length. **Add here** (Enter) adds the point under the crosshair; **Add place** (P) offers your saved places, the nearest to the crosshair first; **Points** (L) lists the points with the distance so far (Move up, Move down, Remove point: Ctrl+O or a hold of 3 s on a point); **Undo** (Backspace or Ctrl+Z); **Done** (Esc). Drag or the arrows pan. A route needs two points: with fewer, Done asks Keep editing or Discard. The name is "Route YYYY-MM-DD HH:MM" until you rename it. A route being edited is written when Atlas is hidden or closed.

**On the map.** The routes you show are drawn in **magenta, 5 px with a white edge**, under the tracks; the route in the editor is drawn over them with numbered pins.

**Send to BLE GPS.** Before you start: the BLE GPS paired in the launcher and chosen in Settings > GPS receiver > Device, as for the [waypoints](#ble-gps-waypoints-050); the device's firmware must keep routes. Send to BLE GPS opens the BLE GPS link card; when the device is connected, Atlas **reads the device's routes** (read only) and shows the **preview**: the route, **Points sent** ("n of m"), the **free routes** on the device, **Added as** "a new route" or "a second copy", and amber notes (nothing on the device is changed or removed; the name cut to the 24 bytes the device keeps; the fit of a long route to the points the device keeps, the first, last and named points always kept; point labels cut to 12 bytes), or the reason it cannot be sent. **Cancel** has the focus; only **Send 1 route** writes.
The progress has Cancel ("after this part"); the result is **Sent**, **Cancelled**, **Link lost**, **No room on the BLE GPS**, **BLE GPS in use**, **Firmware too old for routes** or **Send stopped**, with Send again where it helps. A route whose name the device already has is sent as a second copy, with an amber notice. A send that is cancelled or fails drops only its own unfinished upload on the device; leaving Atlas cancels a send.

**What Atlas does not do with the device.** It never replaces or deletes a route on the device, starts navigation only by Follow on BLE GPS ([below](#follow-a-route-on-the-ble-gps-080)) and changes no setting; it sends one route at a time.

**Import and export.** **Import GPX** in the Routes list opens the file browser; the preview counts **New**, **Already here**, **No points**, **Too long** and **Over the limit** and lists the routes of the file; **Import** writes the new ones (they are not shown on the map until you say so); the file is never changed. A file of more than 16 MB is refused. The Places and Tracks imports leave routes out (a routes-only file there says to import it from the Routes list).
**Export** (one route, or all) is the Export page of Places and Tracks: What, Where (a USB stick that is really mounted, else the home folder), File, Save file.

**Where the routes are kept.** `~/.local/share/cyberdeckzero/routes/`: one GPX file per route, `route-20261210-143207.gpx` (the UTC time it was made; the display name is inside the file). `last-deleted.gpx.bak` is the one backup; `<file>.gpx.damaged` a file that could not be read. At most **100 routes** of 2 to **5000 points**.

## Follow a route on the BLE GPS (0.8.0)

The BLE GPS (a firmware with navigation) follows a route it already holds: one you sent with Send to BLE GPS. Atlas starts it and offers the device's controls; the device does the navigating (its NAVIGATE page). Nothing stored on the device is changed or removed, nothing is sent to it but the start and the controls, and nothing starts before you press **Follow**.

**What was tried on a board.** seveninch (Pi 4B, 800x480) with the real BLE GPS: the preview, Follow, then Pause, Resume, Next point, Previous point, Reverse and Stop navigation; one start and one control message for each press, none sent again; the device was left idle. **Not tested on a board:** the blocked previews and the no-fix line, replacing a navigation that runs, a real finger's hold, the BLE GPS switched off during a control. The steps are in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md), T14.

**Follow on BLE GPS** (the route page's row under Send to BLE GPS). The BLE GPS page connects, then Atlas reads the device's routes and what it navigates now (read only; Cancel stops the reading) and shows the **preview**: the route, its copy on the BLE GPS ("n points, x km"), **Direction** (Forward or Reverse) and **Start at** (Nearest leg or First point; the first of each is chosen). An amber box says when Follow replaces what the device does now ("The BLE GPS follows ... now (point N of M). Follow replaces it."), when it has no GPS fix yet (it joins the route at its first fix) or when its state could not be read; where the page does not fit, its bar shows at the right and Down (or a drag) brings the rest into view. **Cancel** has the focus; **Follow** starts. Keys: Tab walks the choices and the buttons, Left and Right choose, Up and Down scroll, Esc goes back.
When the device holds several copies of the route, **Which route?** lists them (the line under the list tells the highlighted one's length and where it came from); the preview of the copy you chose says which it is (**Copy** "2 of 2", its place in that list). Atlas never deletes a copy. When it cannot follow, the preview says why and Follow is dimmed: the route is not on the BLE GPS (send it first), the firmware is too old for navigation, the BLE GPS is busy (another app is connected), the link was lost, or not every route could be read (the last two: "Check the BLE GPS is on and connected, then try again.").

**The result.** **Following**: the point the device starts at ("point N of M", as its NAVIGATE page counts), OK and **Controls**. If the answer does not come: **No answer**, "Unknown whether it was done: check the BLE GPS." Atlas never sends a start or a control a second time on its own.

**Navigation controls** (the route page's options: Ctrl+O or a 3 s hold, the first row; or Controls after a start). The sheet reads what the device does ("Following <name> · point N of M · x km to go", "Paused on <name> · ...", going to a point, or "The BLE GPS is not navigating." with Back only; a line too long for the sheet breaks between its parts) and offers **Pause** or **Resume**, **Next point**, **Previous point**, **Reverse**, **Stop navigation** and **Back** (rows that do not apply now are dimmed; Stop asks nothing and is offered even when the state could not be read). The highlight starts on **Back** and stays where you move it while the device answers; where the rows do not all fit, the list shows its end (Stop navigation above Back) and its bar at the right. Each press sends one control, then the sheet reads the device again. Esc, Back or a tap outside closes it.

## Map files: where they come from

- **MBTiles** (SQLite, raster PNG or JPEG tiles, 256 or 512 px): QGIS (*Generate XYZ tiles (MBTiles)*), `gdal_translate`
  / `gdaladdo`, MOBAC, TileMill, `mb-util`. Vector tiles (pbf) and WebP are refused for now (raster first, owner decision).
- **PMTiles** v3 with raster tiles (`pmtiles convert` from an MBTiles file).
- **A tile folder** `<zoom>/<x>/<y>.png` (or `.jpg`, `.jpeg`, `.png.tile`, extensionless), from MapTileDl or any tile
  downloader, or `gdal2tiles` (TMS: flipped by the engine). Converted into one MBTiles in the store (one SQLite file
  instead of thousands of small ones: SD wear). Other files in the folder (MapTileDl's `inventory.json`) are ignored.

**You are responsible for the terms of the maps you import**: a tile set downloaded from a public tile server may only
be used as its terms allow (many servers, the OpenStreetMap Foundation's among them, forbid bulk downloads). The
import page and the record of each file say so. Deck Atlas never downloads areas.

## Online sources: the rules

- The OpenStreetMap Foundation's tile servers are **never** used: there is no OSM source, and the engine refuses any
  `openstreetmap.org` / `osm.org` address, in a record or a redirect.
- All three sources are off by default. Only the tiles you look at are requested, never the tiles around the view.
- A request carries the tile's z/x/y and the app's User-Agent `deck-atlas/0.2.1 (+https://github.com/OSRdesign/cyberdeck-zero-apps)`,
  plus your key for a keyed source; nothing else. The provider sees your IP address.
- Keys are kept by the engine in `~/.local/share/cyberdeckzero/maps/sources/<id>.key`, mode 0600, never logged and
  never shown again (the page says *Key saved*); never in `settings.conf`.
- Each provider has a daily cap (OpenTopoMap 2,000, Thunderforest 5,000, Geoapify 12,000 requests), counted across
  restarts; at the cap it shows saved tiles only until midnight. A server's "blocked" picture pauses the source for an
  hour; missing tiles are not asked again for 24 h.
- Offline mode (Settings) stops every request at once; saved tiles keep showing.
- Without libcurl (`libcurl4t64`), the sources say *No libcurl* and the engine's strip "Network library missing";
  imports and offline viewing work. Without SQLite (`libsqlite3-0`), MBTiles files cannot be read (PMTiles still can).

## Requirements

- A screen of at least **480x320** (`X-MinSize=480x320`); in PDA mode an upright canvas of at least **320x480**
  (`X-Portrait=320x480`, the launcher's narrow portrait shell). Every board of the project fits.
- Packages (pulled by the `.deb`): `libsqlite3-0` (MBTiles), `libcurl4t64` and `ca-certificates` (online sources),
  plus the base `libfreetype6, libinput10, libxkbcommon0`.
- A launcher with fullscreen app support (contract 1); built against launcher `a19b03ee`. Pasting a key needs a launcher with the clipboard
  (0.10.12 or later); on an older one Paste does nothing.
- Network only for the online sources, and only when you switch one on.
- For the GPS (optional): a USB receiver that sends NMEA 0183 (a u-blox puck, a SiRF or any "GPS mouse"), and your user in
  the `dialout` group (`sudo usermod -aG dialout $USER`, then log in again) to open `/dev/ttyACM*` / `/dev/ttyUSB*`.

## Files the app keeps

| Path | What |
| --- | --- |
| `~/.config/deck-atlas/settings.conf` | units, display scale, cache size, offline mode, what the map shows, the last view, the sources whose terms you accepted, the GPS rows (only when changed from Off / Auto / Auto) (key=value lines, written atomically, mode 0600) |
| `$APPLAUNCH_STATE_DIR/position.state` | the deck's position for other apps, while the GPS is on (above); removed at exit |
| `~/.local/share/cyberdeckzero/places/places.gpx` | your places, a GPX 1.1 file (the whole store); `places.gpx.bak` is the file before your last change, `places.gpx.damaged` a copy of an unreadable one; written atomically, only by a change you make |
| `~/.local/share/cyberdeckzero/tracks/` | your tracks: one GPX file per track (`track-20261208-143207.gpx`, the whole store; any GPX viewer opens it); `last-deleted.gpx.bak` the one backup of a delete or a discard; `<file>.gpx.damaged` a copy of a file that could not be read; `<id>.gpx.rec` the autosave of a recording that is going (removed when it is saved); written atomically, only by a recording, a rename, a delete or an import you make |
| `~/.local/share/cyberdeckzero/routes/` | your routes: one GPX file per route (`route-20261210-143207.gpx`); `last-deleted.gpx.bak` the one backup of a delete; `<file>.gpx.damaged` a copy of a file that could not be read; written atomically, only by a change you make |
| `~/.local/share/cyberdeckzero/maps/` | the shared map store of the engine (any app may read it; Mesh Hop will): `archives/` (imported files and their records), `tiles/` (the saved online tiles, one MBTiles per source, within the cache cap), `sources/` (your switches and keys), `state/` (daily counts and pauses) |

Reset: delete `~/.config/deck-atlas` (settings) and `~/.local/share/cyberdeckzero/maps` (every map, key and saved tile). Your places are in `~/.local/share/cyberdeckzero/places` and your tracks in `~/.local/share/cyberdeckzero/tracks`: keep a copy of `places.gpx` and of the track files before you delete those folders.

## Multitasking

None (no `X-Background`): this version does not answer the launcher's lifecycle protocol, so it owns the panel until it
exits. So the GPS reader and `position.state` work only while Deck Atlas is in front, and **a track is recorded only while it is in front**: if the launcher hides it (a launcher that keeps it alive), the recorder pauses with a gap and asks on return;
if the launcher closes it, the track is saved up to then (see [GPX tracks](#gpx-tracks-060)). `X-Background` (report 054 7.4) is not set: a recording in the background is not offered.

## Known limits

- **Legibility** (the legibility check of report 054, judged on the PC from the harness's pictures of a real
  raster tile set of standard-style 256 px tiles; to be confirmed on the glass): street and place labels are
  about 7 px high (capitals) in a tile. **zero8, 480x320 and 320x480 (6.3 px/mm), Auto = 1.5x:** capitals about
  10 px = 1.6 mm (letters about 2.3 mm, a little above the launcher's own smallest text there, 2.2 mm): street names
  (from zoom 15), house numbers and the names of places (zoom 17) read well; **1x** makes them 1.1 mm, too small;
  **2x** gives 2.2 mm capitals but shows half the area and looks blockier. **The deck, 640x480 (11.3 px/mm), Auto =
  2x:** capitals about 14 px = 1.2 mm, the size of the launcher's smallest caption: readable close up, small at arm's
  length, and 2x is the engine's largest scale (the one over-zoom level magnifies further, blurred). Keep Auto; zoom
  15 is the first level with street names, 16-17 for house numbers. Sharper text on the deck needs 512 px ("@2x")
  tiles in the imported file (the engine draws them 1:1 at 2x) or the vector rendering of a later phase.
- No area download (the engine's phase 0.2, Geoapify only). **Tracks (0.6.0):** recorded only while Atlas is in front; at most 200 tracks of 100,000 points; no route following, no point editing, no elevation chart, no interval setting, UTC times; the lines on the map are 3 px (saved) and 5 px (recording) whatever the screen; a file of more than 16 MB is refused. **Places:** GPX waypoints only (routes and every other tag are left out of an import and not kept), at most 2000, a file of at most 16 MB; every place is a pin (the GPX symbol text is kept and exported, not drawn); no undo for a delete (the one backup is the file before the last change); names compare ignoring ASCII case only; the 3 s hold needs a still finger (a trembling one cancels it: the Menu button does the same); search only with a physical keyboard. **BLE GPS waypoints (0.5.0):** Atlas sends, receives and backs up waypoints and nothing else: it never deletes a waypoint on the device, never pairs it, has no Go to (a route is sent from the route page, see Routes below); it talks to one BLE GPS, the one chosen for the GPS, and the device talks to one device at a time. **Routes (0.7.0):** at most 100 routes of 5000 points; Atlas itself does not navigate (from 0.8.0 the BLE GPS follows a route it holds: [Follow](#follow-a-route-on-the-ble-gps-080)); one route sent at a time; Atlas never deletes or replaces a route on the device; the device keeps 24 bytes of a route name and 12 of a point label.
- One source on the map at a time (all files, one file, or one online source); no overlay of an online source over a
  file.
- Vector tiles (pbf), WebP and brotli / zstd PMTiles directories are refused (raster first).
- "No map here" is decided from each file's bounds and zooms, not from its actual tiles. A tile folder converted with
  this pin keeps the tile rectangle of every zoom (the file's Area is the union of all levels), so it is found at every
  level on "All map files" and by itself. A folder converted **before** (an earlier pin) kept the extent of its deepest
  level only: on "All map files" its wider shallow levels are skipped outside that extent; remove it in Sources and
  import the folder again to get all levels. A file made elsewhere (MBTiles / PMTiles) is only as wide as it declares;
  shown by itself it is read at every level whatever it declares, so there the plate shows only at its deepest level
  (and the over-zoom one), and at the shallower levels a view outside it shows the grey grid without the plate.
- The engine draws its own scale bar and map credit in the toolkit's caption font and cuts a long credit with "...";
  the app cannot change that. So the app gives the engine's widget a box taller than the view (by the height of the
  engine's two bottom rows, `src/core/attribution.cpp engine_reserve`) and the view clips it: the engine's rows lie
  below the edge. The app draws its own bottom row there (`src/ui/atlas_credit.cpp`), in the smallest font (8 px
  Montserrat): the scale bar at the left, the credit at the right, flush with the bottom edge, one baseline. The credit
  is shown whole on one line when it fits beside the scale bar, else with "OpenStreetMap" written "OSM", else wrapped
  to two lines (more only when two do not hold it); it is never cut and never dropped. It stops left of the zoom
  buttons when they come down to its rows (a short view with a long credit). The copyright sign is written "(C)": the
  builtin fonts have no (c) glyph. Side effect: the widget's centre is half the extra height below the view's middle,
  so the zoom buttons sit a little lower and, as their size is a share of the widget's shorter side, a little larger
  than in 0.1.0; the app converts between the widget's centre and the view's middle wherever it matters (first view,
  saved view, follow, the dot, "No map here"). The full text is also in Settings > About and in each file's facts in
  Sources.
- The engine draws a grey grid while a tile loads (the parent tile magnified when it is cached); there is no separate
  "loading" indicator.
- Board-only checks are listed in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md): the import rate on the Zero 2 W,
  VmRSS (expected 22-24 MB with the engine's 8 MiB tile cache), the legibility on the glass, the network path.
