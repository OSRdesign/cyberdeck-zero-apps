# System Monitor

Version 0.3.1, category Tools, package `system-monitor` (arm64, amd64; tile name "Monitor"). A live, read-only look at
the board or PC it runs on, including the power supply or battery. It needs a screen of at least **640x480** (portrait
480x640 in PDA mode) and a launcher with full-screen app support; no network, no root. On a Raspberry Pi the power flags
need `vcgencmd` and the `video` group. Tested with fixtures in the PC harness; the board protocol is still to run.

## Screenshots

PC renders with fixture data (0.3.x), not photographs of a panel.

| | |
|---|---|
| ![Overview](screenshots/01-overview-640x480.png) Overview, 640x480 | ![Under-voltage](screenshots/05-power-warning-640x480.png) Under-voltage warning |
| ![CPU](screenshots/02-cpu-800x480.png) CPU, 800x480 | ![Processes](screenshots/07-processes-800x480.png) Processes, 800x480 |
| ![x86 overview](screenshots/09-x86-overview-640x480.png) On an x86-64 PC (fixture) | ![Portrait](screenshots/11-portrait-overview-480x800.png) Portrait, 480x800 |

## Key features

* Overview tiles: Power, CPU, Temperature, Memory, Storage, Network.
* Pages with 2-minute charts, the top processes, system facts, and the Raspberry Pi under-voltage and throttling flags
  in plain words (a battery tile on a PC).
* Sampling every 1, 2 or 5 s. It changes nothing on the system.

## Install

**Settings > Apps**, from this repository's source ([how](../../README.md#install-apps-from-this-repository-on-a-deck)).

## Keys and touch

| Function | Keys | Touch |
|---|---|---|
| Overview: move the blue ring between the tiles and the footer items | the arrows, by position (Left / Right in a row, Up / Down across rows and down to the footer; in the one-column portrait overview Up / Down card by card) | |
| Overview: open a tile's page or a footer item | Enter | **one tap** on the tile or the item (a tile is a large target: no first tap to highlight) |
| A page: move the highlight (CPU, Memory, Processes) | Up / Down | a tap on a row highlights it; swipe to scroll |
| A read-only page (Temp & power, Storage, Network, System): scroll | Up / Down, one row per press | swipe |
| A page: open *All processes*, switch *Sort by*, choose a period | Enter or Right | a tap on the highlighted row |
| Back one page (the ring comes back to the tile you opened) | Esc (or Left on a page) | the header's Esc |
| Quit (at the overview) | a short Esc | the header's Esc |
| Stop a stuck app | hold Esc 3 s (the launcher's watchdog) | |

On the overview Left / Right move the ring, so going back is Esc only. Read-only pages have no highlight and Enter
does nothing there; on the other pages Enter on a plain value row does nothing either. The charts and history lines
are not touch targets: every function is a tile, a footer item or a row.

On the home grid the tile is named **Monitor** (`Name=` of the `.desktop` file): the launcher's tile label has one line
of 176 px at 24 px on the deck, and "System Monitor" (about 192 px) wraps onto the icon. The app's title, the page
header and Settings > Apps keep "System Monitor".

## Known limits

* Fixture-tested only so far.
* Only the Pi 5 and CM5 measure their supply voltage; on a PC the temperature marks are the Pi's.
* No process actions and no history across restarts.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

<!-- branding-allow-begin: credit of the cp0_lvgl runtime linked into the binary (MIT) -->
MIT, 2026 OSRdesign. The binary contains the launcher's `cp0_lvgl` runtime (M5Stack Technology CO LTD, MIT) and
LVGL (LVGL Kft, MIT); see `root/usr/share/doc/system-monitor/copyright`. The fonts are the launcher's, read at run
time; none is shipped.
<!-- branding-allow-end -->
At run time the app reads the Linux kernel's `/proc` and `/sys` interfaces and, when installed, runs `vcgencmd`
(Raspberry Pi firmware tools, `raspi-utils`, BSD-3-Clause) and `iw` (ISC); neither is shipped or modified. The
temperature thresholds follow the Raspberry Pi documentation (soft throttling from 80 °C, hard limit at 85 °C); the
meaning of the `get_throttled` bits is the firmware's (Raspberry Pi documentation, *vcgencmd*).
