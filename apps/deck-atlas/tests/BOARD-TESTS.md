# Deck Atlas: board tests (the main path, about 15 minutes)

For the owner (controller-led testing: Claude deploys and reads the logs, you do the physical steps). The models
(settings, labels, the import progress, the online sources' flow, the file browser, the map geometry, the package files)
are tested on the PC (`build.sh host`: 9,987 checks), and the scenes (the old ones at 640x480, 480x320, 320x480 and 480x800, the Bluetooth ones
of 0.3.0 at 640x480, 800x480, 480x480, 720x720, 480x640, 480x800, 480x320 and 320x480) draw every page. What the PC cannot tell: **whether the map is readable on the glass**, how a real
import feels on a Zero 2 W's SD card, the memory use, and the network path. Keep it short: the main path must work.

Boards: the deck (640x480, 11.3 px/mm), zero8 (480x320 3.5", 6.3 px/mm; 320x480 with PDA mode on), and the FZ-M1 tablet
for the amd64 package. The published 0.2.1 installs from Settings > Apps (or `sudo dpkg -i deck-atlas_0.2.1_arm64.deb`); it pulls
`libsqlite3-0`, `libcurl4t64` and `ca-certificates`. The T8 build, when it is not yet in the registry, is installed by the Controller: copy
`deck-atlas_0.3.0_arm64.deb` (amd64 for the tablet) to the board with `tools/boards/board.py` (upload, then install; `--dry-run` prints the
commands) or by hand (`scp`, then `sudo dpkg -i`); `bluez` is only recommended, the deck has it. The older tests below were written for 0.2.x:
their wording of the Settings rows ("Auto", "Position source") is the old one.

Before: copy the tile folder (MapTileDl's `tiles`, about 276 MB) to the board, e.g. `scp -r tiles deck@zero7.local:Maps/`,
or put it on a USB stick.

## T0. Start, the look (every board, 1 min)

1. Open Deck Atlas from the home grid. The launcher's header (Esc, title "Deck Atlas", status strip), the tab strip at
   the bottom (Map, Sources, Settings, Map underlined in blue). With an empty store: a grey world grid and the plate
   "No map yet. Import a map file in Sources."
2. Log: `journalctl --user -u <launcher service> | grep deck-atlas` shows `[deck-atlas] 0.2.1 640x480 scale Auto (2x),
   store /home/<user>/.local/share/cyberdeckzero/maps, 0 map files, network on`.

## T1. Import the tile folder (3 min, the deck first, then zero8)

1. Sources > Import a map > Home folder > Maps > tiles. The folder shows one row "Import this tile folder z1-17".
2. Enter (or tap it twice): the dialog says the folder is converted into one MBTiles file in
   `~/.local/share/cyberdeckzero/maps` and that you are responsible for the terms of the maps you import. Import.
3. The import page: "Checking free space", "Counting tiles", then "Converting tiles" with the bar, "N of 10,326 tiles",
   the rate and the time left, then "Imported: 10,326 tiles, 260 MB, ... tiles/s". **Note the rate** (report 055: 784
   tiles/s on the deck for small tiles; these are about 26 KB) and whether the deck stays responsive (the clock in the
   strip keeps going, the Bluetooth keyboard keeps typing).
   If this folder was imported on the deck with an earlier build of the engine, remove it in Sources first and import it
   again: only a fresh import keeps every zoom's coverage (the Sources page of the file then shows the union as Area).
4. Show on map: the map over the imported area at the file's deepest level. Pan by dragging and by the arrow keys, zoom with the + / -
   buttons on the right, the + and - keys, Page Up / Down, a double tap.
5. Cancel once on a second try (import the same folder again from a USB stick: Cancel, then import it again; it goes on
   where it stopped, "N from before").

## T2. Legibility (the legibility check of report 054; 3 min, the deck and zero8 in both orientations)

At arm's length, at zoom 15 and zoom 17:

- Can you read the street names, the road numbers, the place names and the scale bar's figure?
- The credit at the very bottom edge (scale bar left, credit right, one line, the smallest font): can you read it at
  arm's length, with the default map and with OpenTopoMap (the long credit; two lines on a narrow screen)? Is the full
  text there, not cut? Does it touch the zoom or follow buttons? If the 8 px text is too small on a board, say which.
- Settings > Display scale: Auto shows "Auto (2x)" on the deck and "Auto (1.5x)" on zero8. Try 1x, 1.5x and 2x on each
  board and tell which you prefer. The PC check's verdict is in the README (Known limits: legibility); confirm or correct it.

## T3. Online source (2 min, a board with Wi-Fi; optional)

1. Sources > OpenTopoMap: the terms dialog (what the source is and its rules in plain words, "Daily limit in
   this app: 2,000 requests", the "check the provider's current terms" line with the address, the map data credit). I agree, enable. The row says "On", the map shows OpenTopoMap and
   fills as you look; the attribution is in the bottom right corner.
2. Settings > Offline mode On: the map's top strip says "Offline: saved tiles only"; the tiles you saw stay.
3. Switch OpenTopoMap off and on again: no dialog the second time.
4. A keyed source (Thunderforest, a free Hobby key): the key page first, then the terms; the key row says "Key saved" and
   the key is never shown again. `ls -l ~/.local/share/cyberdeckzero/maps/sources/` shows the key file `-rw-------`.

## T4. Memory, exit, files (2 min, the deck)

1. With the map moving: `grep VmRSS /proc/$(pgrep -x deck-atlas)/status` (guidelines: under 25 MB; report 055 expected
   about 22-24 MB with the 8 MiB tile cache).
2. Esc at a tab ends the app; hold Esc 3 s also ends it. Open it again: the same view (centre, zoom) comes back.
3. `cat ~/.config/deck-atlas/settings.conf` shows the view and the settings, no key.
4. Started over ssh without the launcher (`/usr/share/APPLaunch/bin/deck-atlas` on the console of the deck): the app
   comes up and logs one line about the missing contract.

## T5. GPS (0.2.0; 15 minutes, outdoors or at a window, the u-blox puck on the deck and then on zero8)

The PC tests cover the parser, the fix logic, the baud sniff on a fake port and on a pseudo-terminal, follow mode and the
`position.state` writer, and the scenes draw every state, and the GPS status page in each of them, at 640x480, 480x320 and 320x480. What only a board can tell: the
real puck, the cold start, power, memory.

1. **Off is quiet.** GPS Off (the default): the Map tab has no chip (no dish) and no follow button; `ls -l /proc/$(pgrep -x deck-atlas)/fd`
   shows no `/dev/tty*`. Settings > GPS receiver shows GPS Off, Port Auto, Speed Auto.
2. **Plug the puck, GPS Auto** (Settings > GPS receiver > GPS). `lsusb` and `ls /dev/ttyACM* /dev/ttyUSB*`: note which node it
   is and the USB id (u-blox 1546:01a7/01a8/01a9). If the chip stays the crossed-out dish with the puck plugged in: `groups` must list `dialout`
   (`sudo usermod -aG dialout $USER`, log in again). The log (`[deck-atlas] gps: ...`) says which port and speed it locked at.
3. **Cold start: the chip's colours.** Put the puck where it sees the sky and watch the chip (dish and three bars) from
   plugging in. Expect, in this order: the crossed-out dish with three grey outlines (no receiver), **one red bar** within
   about 3 s of the puck talking (it says the puck sends valid sentences, not that it has a fix), then **two orange bars**
   (a 2D fix, or a 3D fix with few satellites or a high HDOP) and finally **three green bars** (a good 3D fix: HDOP 5 or
   less, 5 satellites or more). Note the time of each change (a cold start takes minutes). No dot appears before a fix.
   Are the bars and the colours readable at arm's length (red against orange especially)? Tap the chip, or press S: the GPS
   status page opens (T5a).
4. **The dot.** With the fix: the blue dot with its white outline and the accuracy ring at the right place; walk or drive: the
   heading wedge (the speed is not on the map any more; it comes back on the status page). Cover the puck or unplug its antenna
   side: after 5 s the dot is hollow, the bars are dimmed and a small "!" shows next to them.
5. **Follow.** Tap the crosshair button under the zoom buttons (or press G): the map recentres at once and keeps the dot in the
   middle while you move; zoom with the buttons: follow stays; drag the map: follow goes off (the button loses its highlight);
   tap it again: it recentres. Home does the same. Check on the deck and on zero8 that the button is below the zoom buttons, the
   same size, and clear of the map credit and the scale bar (also at 320x480 with PDA mode on).
6. **Unplug and replug** while the app runs: the crossed-out dish within a few seconds (10 s of silence at the latest), no dot, no crash; plug it back: it finds the
   receiver again within about 2 s (same node or another number) and the fix returns. Repeat three times quickly.
7. **Wrong speed.** Settings > Speed 4800 with the puck at 9600: the crossed-out dish for ever (nothing locks, no garbage position);
   back to Auto: it locks at 9600. The log shows the speeds tried.
8. **Another app on the port.** Open Serial Console or Mesh Hop on the same node first: the chip stays the crossed-out dish (the port is
   held; no error, no crash) and takes it when the other app lets go (within the 30 s backoff).
9. **position.state.** While there is a fix: `cat $APPLAUNCH_STATE_DIR/position.state` (else
   `cat $XDG_RUNTIME_DIR/applaunch/position.state`): `fix=3`, `lat`, `lon`, `alt_m`, `utc` (the receiver's time), `mono_ms`, `pid`
   equal to `pgrep -x deck-atlas`. `watch -n1 cat ...` changes about once a second, never twice a second. Unplug: `fix=0` and no
   position. GPS Off or leaving the app: the file is gone (`ls`).
10. **Memory and power.** `grep VmRSS /proc/$(pgrep -x deck-atlas)/status` with a fix and the map moving (no more than a few
    MB above T4); with Wi-Fi tile fetching on, the deck does not reset (a powered hub if it does; note the board).
11. **Privacy.** `ss -tnp | grep deck-atlas` shows only the tile source's connections (none with Offline mode on), never anything
    about the position.

12. **Other serial devices are never opened in Auto** (the owner's rule: a mmWave radar's CH340, ESP32 / LoRa boards). With
    the CH340 radar (1a86:7523) on a `ttyUSB*` and **no GPS puck**, GPS Auto: the chip is the crossed-out dish;
    `ls -l /proc/$(pgrep -x deck-atlas)/fd | grep tty` shows nothing, the radar keeps streaming in mmWave Radar / Serial Console
    without a reset, and `journalctl` shows no `gps: opened` line. Settings > GPS receiver > Port lists `/dev/ttyUSB0`
    (tap to pick it: only then is it opened, and the crossed-out dish stays since it sends no NMEA; back to Auto closes it). Then plug
    the u-blox puck too: Auto finds the puck (u-blox 1546:*) and still never touches the radar. Repeat with an ESP32 / LoRa
    board on a `ttyACM*` (303a:*) or a CP210x / FTDI adapter.

## T5a. The GPS status page (10 minutes, with the puck and a phone showing its own GPS data)

Open it three ways and leave it with Esc each time: the chip's tap, the S key (both from the map), Settings > GPS receiver >
Status (also with GPS Off: the page then says only that GPS is off, and `ls -l /proc/$(pgrep -x deck-atlas)/fd | grep tty` shows
no port). Esc must return to where you came from (the map, or Settings with the Status row selected).

1. **Values against a phone.** With a 3D fix, put a phone's GPS app (GPS Test or similar) beside the deck: latitude and longitude
   agree to about 4 decimals (about 10 m) and the altitude within a few tens of metres (MSL, from the GGA); the UTC time is the
   phone's UTC to the second; the satellite counts are close (the phone may count more systems: the puck may track only GPS and
   SBAS, or GPS and GLONASS). Walk: the speed and the course (compass word) follow, the course goes to a hyphen at a standstill.
   Units km / mi switches km/h and mph.
2. **Satellite counts against the chip.** Cold start with the page open: In view grows first, In the fix follows; the headline and
   the chip go Searching (1 red bar), then 2D fix or weak 3D (2 orange), then 3D fix (3 green) at the same moment. A good fix needs
   HDOP 5 or less and 5 used: the page's HDOP and Used show why the chip is orange when it is.
3. **Sky and bars.** The sky plot matches the phone's (N at the top, a dot per satellite, filled = used); the bars are tall for the
   satellites high in the sky; a satellite with no signal figure shows a short stub; the letters match the legend. Readable at arm's
   length on the deck (640x480, two columns) and on zero8 (480x320 and the portrait 320x480): nothing cut at either side, the bars
   of 20 or more satellites wrap into rows. Scroll with Up / Down and with a finger.
4. **Receiver facts.** Device is the puck's product string (u-blox 7 or similar), Port ttyACM0, Speed 9600 baud ("(auto)" in
   Auto), Sentences a few per second, Last data stays at 0 to 1 s. Bad checksums stays 0 (a few after plugging in are fine).
5. **Unplug and replug with the page open:** within about 3 s Last data climbs, the headline becomes "Receiver connected, no data"
   or "No GPS receiver found", the chip is crossed out, the position goes to hyphens; plug back: the page recovers by itself. A
   fix lost while the receiver still talks: the headline keeps the mode, the second line says "signal lost, last fix N s ago".
6. **Wrong speed and denied port:** Speed 4800 with a 9600 puck: "Receiver connected, no data" or "No GPS receiver found", never
   garbage values. Without the dialout group: "No access to the port (dialout group?)".
7. **Cost.** With the page open and a fix, `top` shows the app well under the map-moving load (the page redraws a part only when
   its data changed); VmRSS no more than a few MB above T5.10.

## T7. Pasting an API key (0.2.1, published 2026-11-30; 3 minutes, a board with launcher 0.10.12 or later)

**Result: OK, reported by the owner on 2026-11-29 (seveninch and Orange Pi); steps not reported one by one.**

The result above was obtained on the build at the pin `ee524a5`. The current build is at `a19b03ee` (#217: handles
let taps through to widgets under them, a bubble button no longer runs after a slide off it) and is not board tested.

The PC scene `zt1-key-select` covers select all and typing over it. The PC has no clipboard in the app's harness, so
Paste and the bubble are only checked here. Use a made-up key (`testkey-12345678`) unless you want to save a real one.

1. Over ssh: `cyberdeckzero-ctl clipboard set testkey-12345678`. Then, within 10 minutes, Sources > Thunderforest key (or
   Geoapify key).
2. No keyboard (touch): tap in the field: a small handle under the caret. Tap it: **Select all** / **Paste** (Select all
   only when there is text; no Cut, no Copy). Paste: bullets appear; the eye shows `testkey-12345678`. Double tap the
   text: a piece of it is selected (up to the hyphen); **All**, then Paste: the same text once, not twice as long.
3. Keyboard: Ctrl+A, Ctrl+V: the same text once; Ctrl+C then does nothing to the clipboard
   (`cyberdeckzero-ctl clipboard get` is unchanged after a `clipboard set other`). Enter saves; the row says "Key saved".
4. Watch: the bubble and the handles stay clear of the header and of the on-screen keyboard (on 480x320 and 320x480 the
   bubble may cover the text above the field or the label); **Save key** still takes one tap with a handle showing; after
   Esc or leaving the page no bubble or handle is left on the map or the lists.
5. Cleanup: key page > **Remove key**; `cyberdeckzero-ctl clipboard clear`.

## T8. Bluetooth GPS (0.3.0; 30 minutes, the real T114-GPS, the deck first, then one 800x480 board and one portrait board)

For the owner (Claude deploys the `.deb` and reads the logs). The PC tests (`build.sh host`, the mock BlueZ test
`tests/ble/run_mock.sh`) cover the decoder, the state machine, the backend against a mock BlueZ and every page at the QA sizes.
What only the real device and radio can tell: the real BlueZ, the real T114's no-fix and last-known statuses, a reconnect after
it restarted, the radio next to the Bluetooth keyboard and Wi-Fi on a Zero 2 W. **Before you start:** the T114 is paired in the
launcher (Settings > Bluetooth; passkey typed there). Atlas never pairs. **The outdoor steps are the owner's** (step 4, the walk, and the times of steps 2 and 5 in the open: Claude and the Controller cannot walk with the T114); the rest the Controller can deploy, drive and read from the log. Log: `journalctl --user -u <launcher service> | grep
deck-atlas` (the lines `ble: ...`, `bluez: ...`, `notice: ...`).

1. **Choose the device.** Settings > GPS receiver: GPS On, Source **Bluetooth** (or Auto; the page is titled "GPS source" and every choice has a
   white dot, the chosen one says "In use"; move the highlight with Up / Down or a touch: the line under the list describes the highlighted row, Auto, USB or Bluetooth), then Device > the device page opens; the first time a dialog explains how it works (OK). The
   section "Paired devices" lists **T114-GPS** (Connected or Not connected) and **None**. No scan: nothing in the log says `Discover`. Tap
   T114-GPS: a notice "Connecting to T114-GPS." (4 s) and its row says "Chosen" until the link is up, then "In use".
   If the T114 is missing from the list, note it (the list is BlueZ's own cache: a paired device that never connected may lack its
   service list).
2. **Connect.** Esc to the map. The chip shows outlined bars and a grey Bluetooth sign while connecting, then (the notice
   "Bluetooth GPS connected: T114-GPS") the sign turns blue and the bars show the fix: 1 red (no fix yet), 2 orange, 3 green.
   Time it from choosing to the first fix indoors and at a window.
3. **Fix and the status page.** Chip tap or S: Source Bluetooth GPS, Device T114-GPS, Link Connected, Battery (a percentage, the
   T114's), Updates about 1.0 per s, Last data 0 or 1 s ago; Position (altitude without "(MSL)"), HDOP, Fix, Used, In view; no sky plot
   ("Sky and signal: Not sent by a Bluetooth GPS ..."); footer "Atlas only listens to the Bluetooth GPS." Compare latitude and
   longitude with the T114's own screen or a phone.
4. **Walk (10 minutes outdoors).** Follow (G): the dot follows, the course arrow appears above about 3 km/h (the T114 sends no course
   below that), no gaps in the dot. Note any dropout and the Link row.
5. **Restart the T114** (reset or power it off and on): within about 10 s the chip dims with "!" and the sign goes grey, the notice
   "Bluetooth GPS lost. Trying again."; when the T114 is back (bluetoothd may reconnect it by itself, else Atlas tries after 2, 4,
   8, 15, 30 s) "Bluetooth GPS is back." and the fix returns. Note the time to come back. Then switch the T114 off for 70 s: the page
   says "T114-GPS does not answer." (one notice) and the hint about the phone; switch it on: it recovers within 30 s.
6. **Bond lost.** In the T114's menu use "Forget paired" (it erases its keys; BlueZ keeps its own). Expect "T114-GPS is not paired any more."
   (amber), the chip crossed out, the Choose device page with the row "Not paired" in amber and the text to pair again in the launcher. Remove the old entry
   in Settings > Bluetooth, pair again there: Atlas reconnects by itself within 30 s (no restart of Atlas).
7. **Bluetooth off.** In the launcher Settings > Bluetooth switch Bluetooth off: the notice "Bluetooth is off.", the page "Bluetooth is off";
   Atlas does **not** switch it on. The Device page still lists T114-GPS and **None** (clear the device with it, then choose it again). Switch it on in the launcher: Atlas connects again at once.
8. **USB against Bluetooth.** With the T114 connected and Source Auto, plug in the u-blox puck: after it talks (a few seconds), the
   notice "Using USB GPS.", the chip loses its Bluetooth sign, the status page shows the Source row **"USB GPS (Auto)"** and, at the bottom of
   the Receiver card, the row **Also found** with the value **"T114-GPS, not used"**. Unplug the puck: "Using Bluetooth GPS.", the sign is
   back and the Source row reads "Bluetooth GPS (Auto)". Source **USB**: no Bluetooth at all (the T114 stays as the launcher left it). Source
   **Bluetooth**: the puck is not opened.
9. **A link the launcher already holds.** If the launcher's auto-connect had the T114 before Atlas started, Atlas uses it; leave Atlas (Esc at
   a tab): the T114 stays connected (`bluetoothctl info` or the launcher's Bluetooth page). If Atlas opened the link itself, it lets go on exit.
10. **A phone holding the T114** (connect a phone app first): after 60 s "T114-GPS does not answer." and the hint about the phone.
11. **Radio sharing (Zero 2 W / 3A+).** While connected, type on the Bluetooth keyboard and play audio (Cassette) for a minute: note any
    lag or dropout of the dot. The deck's Wi-Fi stays up.
12. **Other apps.** `cat $XDG_RUNTIME_DIR/applaunch/position.state` while connected: `source=ble`, no address, `fix=3` with a fix.
13. **The strings.** Read the words on every page once on the deck and on the portrait board; note anything cut or unclear.

Report: what failed, the log lines around it, and the times of steps 2 and 5.

## T9. The GPS chip (0.3.1)

Checked on seveninch (Pi 4B, 800x480, scale 1.5x) with real screenshots by the verifier: the dish reads (29 px high plate content), the Bluetooth sign is in proportion, the plate is one even fill
(no darker rectangle), the status page has a gap between the chip and "3D fix", the accuracy reads with the plus-minus sign. Look again on a small panel (480x320 / 320x480) and the deck when one is at hand.

## T10. Places (0.4.0; 10 minutes, the deck first, then one touch board and the 480x320 or 320x480 board)

The PC tests cover the logic (the GPX reader on broken and hostile files, the store, the duplicate rule, sorting, the typed position, the 3 s hold) and the
scenes draw every page at eight sizes. What the PC cannot tell: **the 3 s hold on a real finger, the feel of the markers on the glass, a real USB stick, and a
real fix** for Add here. Steps marked (touch) are the owner's; the Controller does the others and reads the log (`[deck-atlas] places: ...`, `place added`,
`import: ...`, `export: ...`).

Before: put the sample file on the board, `scp apps/deck-atlas/tests/fixtures/places/sample.gpx deck@zero7.local:` (14 made-up waypoints in the open sea:
12.34 N, 65.43 E; 11 have a position, 3 do not, one is a duplicate of "Cafe"). The GPS is on and has a fix for steps 2 and 5. Optional: a USB stick.

1. **Menu.** On the map there is a plate with three lines at the top left (the GPS chip is right of it). (touch) Tap it: the Map menu lists Places (0), Add here, Add at map
   centre, Import GPX, GPS status, Follow me and "Esc closes" (no Export row while there is nothing to export). With a keyboard: Ctrl+O does the same, the rows show P, N, Shift+N, S, G. Esc closes it.
2. **Add here.** Menu > Add here (or N): "Add place", the field says "Place 1" selected, "Your position: ..." and the elevation line (3D fix). Enter: the notice "Place 1 added",
   a pin with a bubble (name, "0 m, ..." ). Without the GPS (or without a fix): Add here says why ("GPS is off" / "No position yet") and offers "Add at centre".
3. **Add at map centre** (Shift+N, or the Menu): a red crosshair marks the centre; Add; a second pin. Rename the first one right away: Places > its row > Rename (the old name is selected: typing replaces it; Left or End keeps it and edits it).
4. **Import.** Menu > Import GPX > Home folder > sample.gpx (tap the row twice, or Enter). The preview: "10 places", "4 skipped", New 10, Already here 1, No position 3;
   "Only places are read..." Import 10: the notice "10 places added, 4 skipped". Import it again: "0 places", "14 skipped", Import is dimmed; Esc.
5. **List.** Menu > Places (or P): "12 of 2000 places". The Sort row cycles Nearest, Name, Newest (Nearest only with a fix). With a keyboard: just type "ca" (the letters go to the search field even with the highlight on the Sort row; Sort does not change): with the sample file
   the names that hold "ca" are Cafe, Car park, "Camp & fire <site>" and the long "Car park behind the old railway station..." (a place you added with "ca" in its name counts too): "4 of 12 match" (Esc clears; Enter in the
   search field moves the focus to the list, a second Enter opens the highlighted place). Without a keyboard there is no search field. Open "Cafe": Latitude 12.345600 N, Elevation 412 m, Created, the note "Meet here at six.".
   Show on map: the map centres there at zoom 16 (the fixture or your own map may say "No map here": the places are in the open sea; that is expected) and the pin is selected.
6. **Delete.** On a place's page: Delete. The dialog's focus (a blue ring) is on Cancel: Enter alone cancels. By key: Tab (or Right, Down) moves the ring to Delete, Enter deletes ("<name> deleted"); Left, Up or
   Shift+Tab move it back to Cancel. (touch) Tap Delete: the same; the count drops by one.
   Edit position afterwards (page > Edit position): typing a new position clears the elevation ("unknown" on the page); Use map centre clears it; Use my position (a 3D fix) sets it from the fix.
7. **Long and CJK names.** Rename a place to a 100 character name, and another to a CJK name: the list row, the page and the bubble end in dots where they must; the pin's label is cut
   at 31 bytes; nothing overflows. The T114 note ("The T114 keeps 24 bytes. It shows: ...") shows on the page and while typing; the stored name is never cut.
8. **Export.** Menu > Export places: What "All places (n)", Where "USB stick" (with a stick) or "Home folder", File "places-<today>.gpx". Save file: "Saved", the result names the file.
   Check it on the board: `head -12 <file>` is GPX 1.1, `creator="Deck Atlas"`. Where > pick a folder > Use this folder. Pull the stick and save again: "Cannot save the file ... Nothing was written." (and no `.tmp` file is left).
   One place: the list's options (Ctrl+O or hold 3 s on a row) > Export this place: `<name>.gpx`.
9. **Hold (touch).** On the map, hold one finger on a point 3 s without moving: a ring fills from half a second, then the sheet "This point: <lat>, <lon>" with Add place here, Add at my position,
   Places. Moving the finger or lifting it cancels. On a list row: the row's options sheet after 3 s.
10. **Persistence.** Leave the app (Esc) and open it again: the places and the selected view are there. `ls ~/.local/share/cyberdeckzero/places/` holds `places.gpx` and `places.gpx.bak`.
    `places.gpx` is the whole store: copy it to the PC and open it in any GPX viewer.
11. **No Bluetooth writes.** With a Bluetooth GPS connected, nothing in Places sends to it (Send to T114 comes later): the log has no write.

Not tested without a board: the touch hold on a finger, a stick pulled out during a save, a Zero 2 W reading 2000 places from the SD card (about 400 KB: expected under a second).

## T11. T114 waypoints (0.5.0; 30 minutes, the deck or seveninch first, with the real T114-GPS on firmware 0.11.0; owner and Controller)

The PC tests cover the logic (the NavLink frames against the firmware's byte vectors, the plans and their counts, the client's timeouts, retries, cancel and lost link, the transport on a scripted BlueZ, the pages' words) and the scenes draw every
page and state at eight sizes against a **scripted T114**; the real backend runs against a mock BlueZ with a NavLink T114 written again in Python (`tests/ble/run_mock.sh`). What the PC cannot tell, and this test is for: **the real NavLink link to a real T114** (pairing and
authentication, the MTU, the real answers), **the real error text when another device holds the T114**, how long a send of a dozen places takes, and the radio sharing with the GPS. **Firmware 0.10.0 (the v1 messages, no time) is not available to try: that
path is exercised by the mock only.** Nothing here may delete anything on the T114; if a step makes the T114 lose a waypoint, stop and report it.

Before: the T114 is **paired in the launcher first** (Settings > Bluetooth; Atlas never pairs) and chosen in Atlas (Settings > GPS receiver > Device). Make 3 places in Atlas with names that are easy to tell apart ("T11 one", "T11 two", "T11 three": the sample file
`tests/fixtures/places/sample.gpx` also gives a few; one name over 24 bytes, e.g. "T11 three has a name longer than the T114 keeps"). On the T114 make 2 marks with its "mark here" button outdoors or at a window (it refuses a mark without a fix) and note how many waypoints it holds. The Controller reads
the log (`[deck-atlas] t114: ...`; it holds no name, position, address or frame byte).

1. **The page and the link.** Map menu > T114 waypoints (or T). The card says Connecting..., then Connected, with firmware 0.11.0, "<n> of 128", free space and (with the Bluetooth GPS on for this T114) the battery; with the GPS off or on USB there is no Battery line. The three rows are live.
   Esc: back on the map. Open it again with the GPS on for the T114 too: both work, neither drops the other (the GPS keeps its fix).
2. **Not connected.** Switch the T114 off: within a few seconds the card says Not connected (amber), the rows dim, and pressing one shows "Switch the T114 on and keep it close..." as a notice. Switch it on: the card comes back to Connected by itself (about every 3 s it tries).
3. **In use by another device (the guess).** Connect a phone's app to the T114 and open the page: the card should say **In use by another device**. This is a **guess**: BlueZ cannot say why the T114 does not answer, so Atlas shows it only when the connect error says "refused" or "busy". If the card
   says Not connected instead, that is the finding: write down the exact error (the log line `navlink:` of the failed connect has no address, the Controller reads the journal) so the words can be matched to the real text. Disconnect the phone: Connected again.
4. **Send 3 places.** T114 waypoints > Send places to T114 > Pick places: tick the 3 test places (Space or a tap), Next, 3. The **preview** says "3 to send" with New 2, Name cut to 24 bytes 1 (the row shows the cut name and "was 47 bytes"), Already there 0. Nothing is on the T114 yet (check with its own list if it has one). Send 3: the progress counts 1 of 3, 2 of 3, 3 of 3 and
   the result says "3 sent." The T114 page shows the new count and the T114's own screen lists the three (the long name cut to 24 bytes, no time on 0.10, a time on 0.11). **Send the same 3 again:** the preview says Already there 3 and "Nothing to send"; Send 0 is dimmed.
5. **Send to T114 on one place** (place page or a row's options, or Ctrl+S): connects, reads, preview "1 to send" or "Nothing to send".
6. **Receive.** T114 waypoints > Receive from T114: the preview says "n to add": New (the ones not in Places), Marks made on the T114 with their dates, Already here (the 3 you sent), No position (none expected). Untick one, Add: the result names the counts and Places grows by that many; the marks keep "Mark n" and
   their time (Created on the place page). Receive again: everything you added is Already here, so it offers only the places you unticked (1 to add if you unticked one; "0 to add" if you added them all).
7. **Back up to a file.** Back up the T114 to a file > Save file: "Saved", "<n> waypoints in the Home folder (or on the USB stick) as t114-<date>.gpx" (since 0.6.0 the file is gps-<date>.gpx). Open the file on the PC in any GPX viewer: the waypoints, with times on 0.11. Places is unchanged. Where > another folder, Save file again: `t114-<date>-2.gpx` is not overwritten.
8. **Link lost while sending.** Send 12 places (import the sample file twice? or use "Pick places" with all) and switch the T114 off after the third: the dialog says "Link lost" with the count the T114 confirmed; "Send again" waits for the link, reads again and shows a preview in which those places are Already there. The T114 holds no duplicate and no half-written waypoint.
9. **Cancel.** Start a send of many places, press Esc: "Stopping...", then "Cancelled" with the count; what was sent stays.
10. **Full T114** (only if you can fill it to 126 or more without deleting anything you need; else skip): the preview says No room and sends only what fits; the T114 answering FULL ends the send with "No room on the T114".
11. **Firmware.** Not testable (no 0.10.0 or 0.9.x device here): the v1 path, "Firmware too old" and the amber "keeps no time" notices were seen in scenes only.
12. **Never.** At no step may Atlas delete a waypoint, pair, trust, remove or scan: `journalctl --user` and `bluetoothctl` show no such call; the Settings > Bluetooth list of the launcher is unchanged.

**Result (owner, seveninch, a real T114-GPS on firmware 0.11.0, draft.3 then draft.4):** the steps passed; the stick default found in round 1 is fixed (a stick is offered only when really mounted; Where defaults to the Home folder). **Owner to-dos, not tested on hardware:** (a) a real power-off of the T114 in the middle of a send (step 8: Link lost), (b) leaving Atlas in the middle of a send (Alt+Tab: the send is cancelled, nothing half-written), (c) the real error text when a phone holds the T114 (step 3: "In use by another device" is a guess; if the card says Not connected, write down the exact connect error).

Not tested without a board: everything above, and the touch steps on a finger (the harness taps the same widgets), a send of 128 places (about a minute: one place per request is the default), two T114s.

## T12. GPX tracks (0.6.0~draft.2; 45 minutes with a walk outdoors, the deck or seveninch first, then one touch board and the 480x320 or 320x480 board; owner and Controller)

The PC tests cover the recorder's rules (the point policy, the gap, pause, resume, the autosave file cut at every byte, a failing disk), the GPX reader and writer (hostile and broken files, every truncation), the store, the import preview and the pages' words; the scenes draw every page and
dialog at eight sizes with a **scripted walk** whose clock runs ahead of the real one. What the PC cannot tell, and this test is for: **a real walk with a real fix** (the points, the time, the altitude, the speed), **how the lines read on the glass** (3 px blue and 5 px red with a white edge; the owner chose the widths without seeing them
on a panel), **a real power cut**, **the launcher's Alt+Tab and close during a recording**, **a really full disk**, **a pulled stick**, and **how fast a long list opens on a slow card**. Nothing here writes to the T114: with a Bluetooth GPS the log has no write (`journalctl --user`, `[deck-atlas] ...`
holds no name, path or position, only counts). Before: the GPS is on (Settings > GPS receiver) with the USB receiver, or the Bluetooth GPS (T114-GPS). Copy `tests/fixtures/tracks/preview.gpx` and `walk-basic.gpx` to a stick or the home folder (made-up points in the open sea).

1. **Menu.** Map menu (Ctrl+O or the Menu button): Places, **Tracks (0)**, **Record track**, BLE GPS waypoints, ... (keys K and R with a keyboard). K opens the empty list: "No tracks yet", the Record button, "0 of 200 tracks". Esc back to the map.
2. **Refusals.** With the GPS off: Record says "GPS is off". With the GPS on and no fix yet (indoors): "Cannot start yet". Unplug the USB receiver for 15 s with a fix before: "Position is old" (or "Cannot start yet" when the fix is gone). No file is created: `ls ~/.local/share/cyberdeckzero/tracks/` is empty or absent.
3. **A short walk (about 10 minutes outdoors; carry the deck or a keyboard and the receiver).** Record: the question shows "Name: Track <date> <time>" (UTC, so it may differ from your clock), the source with the receiver's name, "Fix: 3D, accuracy n m" and the rule; **Start** has the focus. Start: the REC chip appears under the Menu button, the red line grows behind your dot at
   a point every 5 s or 10 m (nothing while you stand still: stand for 30 s and watch the point count of the Recording page not move). The Recording page: the time counts, the speed is yours, the points and the climb change. **Check against the receiver or a phone:** the distance is near what the other device says, the altitude is near its altitude.
4. **Autosave.** While recording: `ls -l ~/.local/share/cyberdeckzero/tracks/` shows `track-<date>-<time>.gpx.rec` growing every 30 s; `head` of it is a GPX header, `<trk>`, `<name>`, `<trkseg>` and `<trkpt>` lines. The page's top right says "Saved n s ago".
5. **Pause, gap.** Pause (Space): the chip goes amber with two bars, the time stops; Resume: the line starts a **new segment** (no straight line from where you paused to where you are). Walk through a place with a bad fix (an underpass, indoors) for more than 10 s: "Waiting for fix", amber NO FIX, and a gap in the line when the fix is back.
6. **Stop.** Stop (S): the question shows the numbers; **Keep recording** (Esc) returns; **Save** writes `track-<date>-<time>.gpx`, the `.rec` file is gone, the list shows the track first with its mark filled (shown on the map). Open it: the numbers, "started hh:mm", Zoom to track (G) fits the line. Record 20 s more and stop: Discard (Tab, Enter): asks once more; Cancel keeps; Discard
   leaves `last-deleted.gpx.bak` and no file.
7. **Leave while recording (Alt+Tab or close).** Record. Press Alt+Tab to another app and back: the launcher may close Atlas (no `X-Background`) and the next start offers **Recovered a track ... Keep it?** (the autosave file) or, if the launcher kept it alive, **Recording was paused** with the gap. Write down which of the two happens: that decides the text. Esc on the map while recording asks **Leave Atlas?**; Stay keeps going,
   Save and leave saves and exits (`ls` shows the track). Close Atlas from the launcher while recording: the track is saved up to then.
8. **Power cut.** Record 2 minutes, then pull the power (or `sudo reboot -f` over ssh), start Atlas: **Recovered a track from <date>: n km, n min, n points ... Keep it?**. Keep: a real track with the points up to the last autosave (at most 30 s lost). Do it again and Discard: it asks once more, then `last-deleted.gpx.bak` holds the points.
9. **Disk full.** Fill the card as far as it goes (`fallocate -l <free minus 1 MB> /tmp/fill` on the card's partition, only if you can undo it), Record: when a save fails the dialog **Cannot save the track** shows once; the page says "Cannot save"; free the space: "Saving works again" and the file catches up. Stop (Save) with the disk full: "Cannot save the track" and the recording goes on.
10. **Import.** Import GPX > walk-basic.gpx: the preview "1 track", New 1; Import 1. Import it again: "Already here 1", Import is dimmed. preview.gpx has 4 tracks (one without points, one with a bad point, one without time): the preview counts New, No points, and the list names each; Tracks only / Places only in the Import row. A file with routes only says "Nothing to import".
11. **Export.** Track page > Export (Where "USB stick" with a stick, else "Home folder") > Save file: `<name>.gpx`; open it on the PC in a GPX viewer: the line, the time, the elevation. "Export all tracks": one file. Pull the stick and save: "No USB stick found". A nearly full stick: "Not enough space" with the sizes.
12. **Lines on the glass.** With 2 or 3 tracks shown at several zooms and on a bright and a dark map: is the blue line (3 px) readable on the deck's 11 px/mm panel and on the 480x320 panel; is the red line (5 px) clearly the recording; does the white edge help on dark tiles. **Write down what you would change** (the widths are the owner's, chosen without seeing the glass).
13. **A long list on a slow card.** Copy 150 to 200 track files (any: export "all tracks" twice and rename, or import `preview.gpx` repeatedly) into the tracks folder, restart Atlas, open the list: "Reading tracks..." while it loads, then the rows. Note the time on the Zero 2 W (the Controller reads the log timestamps). A long track (an hour or more) opened on the Track page and zoomed on the map: does the line follow a drag smoothly.
14. **Touch.** On the touch board: the Menu button > Tracks (tap twice), a tap on the mark in front of a name shows or hides the track, a hold of 3 s on a row opens its options, Record, Start, Pause, Stop, Save by finger; the REC chip opens the Recording page.
15. **Small screens.** On 480x320 and 320x480: the lists, the Recording page (the tiles lose their second lines), the Stop and Leave dialogs (the buttons are two or three in a row or stacked), the title "Tracks" / "Recording" before the Esc, CJK names (a recorded name renamed to a CJK one).
16. **Units.** Settings > Units = mi: distances in mi/ft, speeds in mph, heights in ft on every Tracks page; a file exported is unchanged (metres in GPX).
17. **Never.** The log has no name, path or position; `journalctl --user` shows no Bluetooth write from Atlas; the T114 is unchanged.

**Owner to-dos, not tested without a board:** all of the above; the figures to bring back: the real distance against another device, the time to open 200 tracks on the Zero 2 W, which of the two things the launcher does at Alt+Tab, the line widths.

## T13. Routes (0.7.0; 20 minutes, the deck or seveninch first with the real T114-GPS on a firmware with routes, then one touch board; owner and Controller)

The PC tests cover the route model, the GPX files, the store, the fit, the NavLink upload against a scripted device (faults, cancel, link lost) and the pages at eight sizes. What the PC cannot tell, and this test is for: **the upload to a real device**, **how the magenta line and the pins read on the glass**, and **touch on a real panel**. The upload only adds a route; nothing on the device is changed or removed. Before: copy `tests/fixtures/routes/coast-walk.gpx` to a stick or the home folder (made-up points in the open sea); a few places saved.

1. **Make one.** Map menu > **Routes (0)** (key U): "No routes yet". New route: the map with a crosshair, the plate, Add here / Add place / Points / Undo / Done. Pan, Add here three times, Add place once (nearest place first), Undo once, Done: the route page opens (header "Route", its name "Route <date> <time>" at the top of the card), shown on the map in magenta with a white edge. `ls ~/.local/share/cyberdeckzero/routes/` has one `route-*.gpx`.
2. **Edit.** Edit points: Points (L): the numbers and the distance so far; hold (or Ctrl+O) on a point: Move up, Move down, Remove point; Done; Done: the page shows the new numbers. Rename (Ctrl+R) to a name of more than 24 bytes (the amber note under the field is read whole). Edit points again, add a point and leave Atlas (Alt+Tab) before Done; back in Atlas, Done: the page has the new point and the list no second copy.
3. **Send.** With the BLE GPS connected: Send to BLE GPS (Ctrl+S): the link card, then the preview with the real numbers (points sent, free routes "n of m" as the device says, the amber note, and the note that the BLE GPS keeps 24 bytes of the long name). Cancel has the focus; Send 1 route: the progress, then **Sent**. On the device: the route is there with its points; the waypoints and the other routes are unchanged. The route page says On BLE GPS "sent <date>".
4. **Same name, cancel, link.** Send it again: the amber notice says the device has a route of that name already, Added as "a second copy"; send: the device keeps both. Send a third time and press Esc during the progress: **Cancelled**, the device has no half route. Switch the device off during a send: **Link lost**, Send again works when it is back.
5. **Import, export, delete.** Import GPX > coast-walk.gpx: the preview, Import; Export GPX of a route to the stick; Delete asks (Cancel has the focus), leaves `last-deleted.gpx.bak`, and the copy on the device stays.
6. **Glass and touch.** On the deck and the touch board: is the magenta line readable over the blue tracks and on light and dark tiles; are the numbered pins readable; a tap on a row's mark shows or hides a route; a 3 s hold opens the options; the editor's buttons by finger. **Write down what you would change.**

**Owner to-dos, not tested without a board:** all of the above; the figures to bring back: what the device shows after the send (name, points, length), and how long a send of a route of 500 points takes.

## T14. Follow a route on the BLE GPS (0.8.0; 15 minutes, the deck or seveninch with the real T114-GPS on a firmware with navigation; owner and Controller)

The PC tests cover the messages, the plan, the no-retry rule and the pages at eight sizes against a scripted device. What the PC cannot tell: **what the real device does** with a start and a control, and whether the words match its NAVIGATE page. **Steps 1 and 2 only read the device.** Steps 3 and 4 make it navigate (nothing stored on it is changed or removed): **run them only with the owner's approval.** Before: a route on the device sent from Atlas (T13), the BLE GPS connected.

1. **Preview (read only).** Route page of the sent route: the row **Follow on BLE GPS** under Send to BLE GPS (Down brings it into view). Enter: the link card, "Reading the BLE GPS", then the preview: the route, On the BLE GPS "n points, x km" as the device lists it, Direction **Forward** and Start at **Nearest leg** chosen, the line "Nothing stored on the device is changed or removed.", **Cancel** has the focus. Esc: back to the route page; nothing on the device changed.
2. **Blocked (read only).** Follow on a route that was never sent: "not found" and the amber reason, Follow dimmed. Options of the route page (Ctrl+O) > **Navigation controls** while the device does not navigate: "The BLE GPS is not navigating." and Back only.
3. **Start (owner's approval).** Follow on the sent route, Follow: **Following**, the text names the point the device starts at ("point N of M"); compare with the device's NAVIGATE page. Controls: the sheet's line names the route, the point and the distance to go; the highlight is on **Back** (the last row, Stop navigation in view above it) and does not move when the state arrives.
4. **Controls (owner's approval).** In the sheet: Pause (the device pauses; the row becomes Resume), Resume, Next point and Previous point (the device's point number moves by one each, never two), Reverse, **Stop navigation** (no second question; the sheet says it is not navigating). Esc closes the sheet.

**Owner to-dos, not tested without a board:** all of the above; the figures to bring back: the device's point number after a start from the nearest leg, and whether a switched-off device during a control gives "No answer" (it must never send the control again).

## T14 record (0.8.0~draft.1, the code of 0.8.0)

seveninch (Pi 4B, 800x480), 2026-12-12, with the real BLE GPS: **PASS**. Step 1, the preview, PASS; steps 3 and 4, with the owner's approval: Follow, then Pause, Resume, Next point, Previous point, Reverse and Stop navigation PASS. The frames seen on the link: HELLO, RT_LIST, NAV_STATE_GET, one NAV_ROUTE for the start and one NAV_CTRL for each press; nothing was sent a second time (no retries). The device was left idle (not navigating).
**Not run:** the blocked states of step 2 and the no-fix line on the board, Follow replacing a navigation that runs, a real finger's hold, the BLE GPS switched off during a control (No answer).

## T13 record (0.7.0~draft.1, the code of 0.7.0)

seveninch (Pi 4B, 800x480), 2026-12-12: Routes make, edit, Rename, Export and Delete PASS; the 3 s hold on every surface (the map, the Routes list, the route page, Points, Places, Tracks) PASS with injected touches (the owner confirmed a real finger hold on 0.6.1, the same hold code); one real
route send to the BLE GPS PASS: 3 points, 0.4 km, about 1 s; the device's routes went from 3 to 4, its free routes from 13 to 12 of 16; a second preview showed the same-name notice; the waypoints unchanged (7 of 128). **Not tested:** the BLE GPS switched off during a send (step 4, Link lost), Esc to cancel in the middle of a send (step 4),
the portrait boards, a real finger's long press on the route rows.

## T8 record (0.3.0~draft.2 and the owner's outdoor tests; the 0.3.0 package is a rebuild of the draft.3 code)

seveninch, Pi 4B 800x480, T114-GPS firmware 0.10.0: installed OK; step 1 (choose) PASS; step 2/3 link, battery, updates PASS (no fix indoors in
4 min; the owner's own outdoor tests (steps 2-4): reported "all good", no details recorded); step 9 (a link the launcher holds) PASS; step 13 (words) PASS at 800x480;
position.state `source=ble`, no address. **Not run:** touch, step 5 (T114 restart / off 70 s), 6 (bond lost), 7 (Bluetooth off), 8 (USB against
Bluetooth, no puck), 10 (phone holds the T114), 11 (radio sharing, not a Zero 2 W), the portrait board. Finding fixed in draft.3: the line under the
GPS source list described Auto whatever was highlighted. Record: `pkg-out-atlas-p1/board-seveninch/REPORT.md` (outside the repository).

## T6. What to tell me

- The import rate and the time for the 10,326 tiles on the deck; anything slow while it ran.
- The legibility answers (T2) per board and scale.
- VmRSS on the deck, with and without a GPS fix (T5.10).
- The GPS status page (T5a): values against the phone, system counts, anything cut or unclear at arm's length.
- The GPS: time to a cold fix, the puck's node and USB id, whether it locked at 9600, anything odd on unplug / replug.
- Anything cut, overlapping or hard to hit: the zoom buttons, the tab strip, the rows; the scale bar and the credit
  on the bottom edge of the map (can you read them? is the credit whole? does it touch a button?).
- Cleanup: `sudo dpkg -r deck-atlas` (the maps stay in `~/.local/share/cyberdeckzero/maps`; delete that folder to reset).
