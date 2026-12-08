# Deck Atlas: user guide

Back to the [app page](../README.md).

## Install

Settings > Apps > Available > Deck Atlas (category Tools), or by hand:
`sudo dpkg -i deck-atlas_0.4.1_arm64.deb` (`_amd64` on an x86-64 PC), then `sudo apt-get -f install` if a dependency is
missing. Remove with `sudo dpkg -r deck-atlas` (your maps and settings stay).

## What it does

Three tabs, switched by the strip at the bottom (or Tab / Shift+Tab); the Map tab also has the Menu button (Places: see [Places](#places-040)):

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
they can come in from and go out to GPX files. They stay on this device until you send them to a T114 yourself (see [T114 waypoints](#t114-waypoints-050)); there is no network.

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
**Options of a row** (Ctrl+O, or a hold of 3 s on the row): Show on map, Rename (Ctrl+R), Edit position, Export this place, Send to T114 (Ctrl+S), Delete (it asks), then Import GPX and Export all
places. Ctrl+O on an empty list offers the last two. The list can hold **2000** places; at 2000 Add is dimmed and the map menu's Add rows say "Places are full".

**The place page.** The name (two lines at most), the distance and direction, the note when there is one, and, for a name over 24 bytes, a grey line "The T114 keeps 24 bytes. It shows: ... Atlas keeps the full name." (the
T114 cuts a name when you send it; the name stored in Places is never cut). Rows: Latitude, Longitude, Elevation, Created (UTC, grey information), then
**Show on map** (centres the place at zoom 16 or closer, selects it, switches Follow off), **Rename**, **Edit position**, **Send to T114** (Ctrl+S), **Delete**.
**Delete** asks with the focus on Cancel (Enter alone cancels; Tab, Right or Down moves the ring to Delete and Enter confirms; Left, Up or Shift+Tab go back; a tap works too) and cannot be undone; Atlas keeps one backup, `places.gpx.bak`.
**Edit position:** one field, "latitude, longitude": `12.3456, 65.4321`, `N 12.3456 E 65.4321`, `12.3456 S, 65.4321 W` (signs or N S E W); Use map centre and Use my position fill it;
a wrong text is explained in one line and the field stays. By keys: Tab / Shift+Tab or Down / Up walk a blue ring over Use map centre, Use my position, the field, Cancel and Save; Left / Right move between the two buttons of a row; Enter acts (in the field it saves). Typing a new position or Use map centre clears the place's elevation (it shows "unknown"); Use my position sets it from a 3D fix (else clears it).
**Rename and Add use the toolkit's text field:** with a physical keyboard you type and press Enter; without one the on-screen keyboard shows by itself (no button summons it). Rename opens with the old name selected, like Add place: typing replaces it; press Left, Right, Home or End to keep the name and edit it.

**Import GPX.** Menu > Import GPX: the file browser (your home folder and every USB stick or card; folders and `.gpx` files only). Choosing a file reads it and shows a **preview**
before anything is written: "38 places", "9 skipped", and the reasons: **New**, **Already here**, **No position**, **Over the limit** (when the list would pass 2000). Import 38 adds the
new ones in one save; Cancel (or Esc) adds nothing. A place is "Already here" when a stored place has the same name (ignoring case) within 5 m; so importing the same file twice adds nothing the second time.
Only places (waypoints) are read, with name, position, elevation, time, symbol and note; tracks, routes and every other tag are left out, and the file you chose is never changed.
A file that is not GPX, is cut or damaged, or is over 16 MB says so and changes nothing; a file with tracks only says "No places in this file".

**Export.** Menu > Export places (or "Export this place" in a row's options): a GPX 1.1 file with name, position, elevation, time, symbol and note of each place. **What**: all places or the one;
**Where**: the first USB stick or card that is really mounted (an empty folder under /mnt, /media or /run/media with nothing mounted on it is not a stick), else your home folder (the row opens a folder chooser to change it); **File**: `places-2026-12-06.gpx`, or `<name>.gpx` for one place (a name that exists gets -2, -3...). Save file
writes it through a temporary file and tells you where it went. If the stick is full or read-only it says so, and nothing is left behind.

**Where the places are kept.** `~/.local/share/cyberdeckzero/places/places.gpx` is the whole store (any GPX viewer opens it); `places.gpx.bak` is the file as it was before your last change. Every change
is written whole through a temporary file and a rename, so a power cut leaves the old file. A damaged `places.gpx` is kept next to the new one as `places.gpx.damaged`. Atlas has no setting for Places.

## T114 waypoints (0.5.0)

A **T114** is the small GPS and mesh device ("T114-GPS") that Atlas can already use as a Bluetooth GPS. With firmware 0.10.0 or newer it also keeps **waypoints**: named spots, up to 128. Atlas can **send** your places to it,
**receive** the waypoints it holds (the marks you made on the T114 included) and **back them up to a file**. It does this over the same Bluetooth link, and it follows the same rule as everything else in Atlas that touches a device:
**you see what would happen before anything is written**, and Atlas never deletes a waypoint on the T114, never pairs it, never switches Bluetooth on.

**What was tried on a board.** Tried on seveninch (Pi 4B, 800x480) with a real T114-GPS on firmware 0.11.0. **Not tested on hardware:** the T114 switched off in the middle of a send (Link lost), leaving Atlas in the middle of a send, the real error text when another device holds the T114, and firmware 0.10.0 (a scripted T114 only). The steps are in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md), T11.

**Before you start.** Pair the T114 in the launcher's Settings > Bluetooth, then choose it in Atlas: Settings > GPS receiver > Device. One device does both jobs (the GPS and the waypoints). The T114 talks to one device at a time: close the phone app that may hold it.

**The T114 page.** Map menu > **T114 waypoints** (key **T** on the map). The card at the top is the link: the name, how it is (Connected, Connecting..., Not connected, In use by another device, Bluetooth is off, No T114 chosen,
Not paired, Firmware too old; the page's title is just "T114", and "Receive" on the receive page) and, when it is connected, the firmware, the waypoints it holds ("8 of 128"), its free space and, when the Bluetooth GPS is on for the same T114, its battery. Atlas connects when the page opens and tries again every few seconds while
it is open. The three rows are dimmed until the T114 is connected; a press on a dimmed row says why (a line, or a short dialog). Keys: **Ctrl+S** Send, **Ctrl+R** Receive, **Ctrl+B** Back up, Esc back. When you leave the pages the link is let go
(a link the GPS holds stays).

**Send places to T114.** Step 1, which places: **All places**, **Places on the map view** (the ones the Map tab shows now) or **Pick places** (a list with a box in front of each: a tap or **Space** ticks, **Ctrl+A** ticks all or none, the buttons are
Cancel, All / None and Next with the count; Tab and the arrow keys reach the buttons). Step 2 is the **preview**, always: Atlas reads the T114's waypoints first, then counts what would happen, one group per place:
**New** (will be sent), **Name cut to 24 bytes** (the T114 keeps 24 bytes of a name; the row shows the name as it will get it and "was 63 bytes"; Atlas keeps the full name), **Already there** (the T114 holds the same place: the same name, ignoring case,
within 5 m), **No room (128 limit)** (the T114 is full: the first places that fit are sent, in list order, the rest are listed in red and the amber note says how to make room: delete waypoints on the T114 itself) and **Skipped** (the same place
twice in your selection). The button says **Send 12**; it is dimmed when there is nothing to send. With firmware 0.10.0 an amber line says the T114 keeps no time: the places go without it. Only the button starts the sending. Progress shows a bar, "7 of 12" and the name
of the place being sent; **Cancel** (or Esc) stops after the place in flight, no question asked: what was sent stays and sending again is safe. The result is a dialog: "12 sent, 2 already there, 1 skipped.", or "Cancelled", or "Link lost":
"7 of 12 sent; the rest was not sent. Sending again is safe." with **Send again**, which goes back to the preview (the places that arrived now count as Already there). Atlas sends one place at a time and counts only what the T114 confirmed.

**Send to T114 on one place.** On the place page, and in a Places row's options (Ctrl+S on the row): the T114 page connects, reads the T114 and shows the preview of that one place.

**Receive from T114.** Atlas reads all the waypoints ("Reading the T114", a bar, Cancel), then shows a preview: **New** and **Marks made on the T114** (the points you made with "mark here": they keep their name "Mark 3" and their date and time, shown in the list; with firmware 0.10.0 they
have no date) are ticked and can be unticked; **Already here** (the same name within 5 m of a place you have) and **No position** are greyed and cannot be added. **Add 5 to Places** adds the ticked ones in one save; the places get the T114's name and symbol. If Places is full (2000) the button is dimmed and an amber
note says so. Receiving again offers only the places you unticked the first time (everything you added is Already here). A T114 with no waypoints says "Nothing to receive".

**Back up the T114 to a file.** Reads everything on the T114 and saves it as a GPX file, `t114-2026-12-07.gpx` (the page is titled "T114 backup"), to the first USB stick or else the home folder (the **Where** row opens the same folder chooser as Export). Places is not changed. A waypoint without a position is left out. If the stick is full or read-only it says so, and if no stick is mounted there any more it says "No USB stick found. Choose another place."; nothing is written. The Where row works as in Export: a stick only when one is really mounted, else the home folder.

**If you leave Atlas while a send is going (Alt+Tab, or the launcher closes it), the send is cancelled cleanly: what the T114 confirmed stays, nothing is half-written, and the result says Cancelled when you come back.

**What Atlas does not do.** It does not delete a waypoint on the T114 (a full T114 is emptied with its own buttons), does not send routes, has no "Go to on the T114", does not pair, does not switch Bluetooth on, and does not scan. If the link is lost while sending or reading it stops and says so; nothing is half-written on your side, and what the T114 already has stays there.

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
| `~/.local/share/cyberdeckzero/maps/` | the shared map store of the engine (any app may read it; Mesh Hop will): `archives/` (imported files and their records), `tiles/` (the saved online tiles, one MBTiles per source, within the cache cap), `sources/` (your switches and keys), `state/` (daily counts and pauses) |

Reset: delete `~/.config/deck-atlas` (settings) and `~/.local/share/cyberdeckzero/maps` (every map, key and saved tile). Your places are in `~/.local/share/cyberdeckzero/places`: keep a copy of `places.gpx` before you delete the folder.

## Multitasking

None (no `X-Background`): this version does not answer the launcher's lifecycle protocol, so it owns the panel until it
exits. So the GPS reader and `position.state` work only while Deck Atlas is in front; `X-Background=run` (report 054 7.4)
comes with the recording of tracks.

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
- No tracks yet; no area download (the engine's phase 0.2, Geoapify only). **Places:** GPX waypoints only (tracks, routes and every other tag are left out of an import and not kept), at most 2000, a file of at most 16 MB; every place is a pin (the GPX symbol text is kept and exported, not drawn); no undo for a delete (the one backup is the file before the last change); names compare ignoring ASCII case only; the 3 s hold needs a still finger (a trembling one cancels it: the Menu button does the same); search only with a physical keyboard. **T114 (0.5.0):** Atlas sends, receives and backs up waypoints and nothing else: it never deletes a waypoint on the T114, never pairs it, has no Go to and no routes; it talks to one T114, the one chosen for the GPS, and the T114 talks to one device at a time.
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
