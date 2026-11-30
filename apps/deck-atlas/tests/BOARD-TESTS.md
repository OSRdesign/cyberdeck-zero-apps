# Deck Atlas: board tests (the main path, about 15 minutes)

For the owner (controller-led testing: Claude deploys and reads the logs, you do the physical steps). The models
(settings, labels, the import progress, the online sources' flow, the file browser, the map geometry, the package files)
are tested on the PC (`build.sh host`: 8,344 checks), and 30 scenes draw every page at 640x480, 480x320, 320x480 and
480x800 (plus the zero8 density). What the PC cannot tell: **whether the map is readable on the glass**, how a real
import feels on a Zero 2 W's SD card, the memory use, and the network path. Keep it short: the main path must work.

Boards: the deck (640x480, 11.3 px/mm), zero8 (480x320 3.5", 6.3 px/mm; 320x480 with PDA mode on), and the FZ-M1 tablet
for the amd64 package. Install the `.deb` from the bundle (`sudo dpkg -i deck-atlas_0.2.1_arm64.deb`); it pulls
`libsqlite3-0`, `libcurl4t64` and `ca-certificates`.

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

## T6. What to tell me

- The import rate and the time for the 10,326 tiles on the deck; anything slow while it ran.
- The legibility answers (T2) per board and scale.
- VmRSS on the deck, with and without a GPS fix (T5.10).
- The GPS status page (T5a): values against the phone, system counts, anything cut or unclear at arm's length.
- The GPS: time to a cold fix, the puck's node and USB id, whether it locked at 9600, anything odd on unplug / replug.
- Anything cut, overlapping or hard to hit: the zoom buttons, the tab strip, the rows; the scale bar and the credit
  on the bottom edge of the map (can you read them? is the credit whole? does it touch a button?).
- Cleanup: `sudo dpkg -r deck-atlas` (the maps stay in `~/.local/share/cyberdeckzero/maps`; delete that folder to reset).
