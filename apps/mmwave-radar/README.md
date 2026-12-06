# mmWave Radar (`mmwave-radar`)

Version 0.1.2, category Tools (arm64, amd64). A listen-only viewer for the Hi-Link 24 GHz radars **HLK-LD2450 /
LD2452** and **HLK-LD2451** on a USB-serial adapter, or the LD2451 over Bluetooth LE: up to three targets seen from
above, with trails, speed arrows, raw numbers and a 30 s graph. It needs a screen of at least **480x320** (portrait
320x480), the `dialout` group, a launcher with full-screen app support, and BlueZ for Bluetooth.

## Screenshots

PC renders with scripted radar data and sample names (version 0.1.x), not photographs of a panel.

| | |
|---|---|
| ![Radar](screenshots/01-radar-640x480.png) Radar, 640x480 | ![Portrait radar](screenshots/03-radar-320x480.png) Radar, 320x480 |
| ![Table](screenshots/04-table-480x320.png) Table, 480x320 | ![Graph](screenshots/05-graph-640x480.png) Graph, 640x480 |
| ![Sensor](screenshots/06-sensor-320x480.png) Sensor page, 320x480 | ![No radar](screenshots/07-notfound-480x320.png) No radar found, 480x320 |

## Key features

* Four pages: **Radar**, **Table**, **Graph**, **Sensor**.
* The sensor is found by itself by listening; a port another app holds is skipped. Nothing is ever written to a port.
* Units, orientation, range, trails, hide held targets, sensor type, connection (USB, Bluetooth, Auto).

## Install

**Settings > Apps** (category Tools), from this repository's source
([how](../../README.md#install-apps-from-this-repository-on-a-deck)).

## How to use

### Keys and touch

| Function | Key | Touch |
|---|---|---|
| Next / previous page | Right / Left | the tabs at the bottom |
| A page | 1 Radar, 2 Table, 3 Graph, 4 Sensor | the tabs |
| Pause / resume (the display and the graph freeze, the link keeps reading) | Space | the pause cell at the right end of the tab strip |
| Rescan the ports now | R | Rescan (Sensor page, the "no radar" page) |
| Bigger / smaller range | + (or =) / - | Range row (Sensor page) |
| Pick a setting, change it | Up / Down, Enter (Sensor page) | tap the row |
| Connect a Bluetooth radar of the list | Up / Down, Enter (Radar page, Connection Bluetooth) | tap the row |
| End the app | Esc | Esc in the header |

### Wiring

| Sensor (J1) | USB-serial adapter (CH340, CP2102, FTDI) |
|---|---|
| 5V (VCC) | 5V |
| GND | GND |
| TX | RX |
| RX | TX |

The sensor needs 5 V (about 130 mA); its UART uses 3.3 V logic (LD2450 manual; assumed for the LD2452): use a
USB-serial adapter set to 3.3 V, never a 5 V signal. The radar sees motion: mount it still (on the deck: everything
moves when the deck moves).

### Bluetooth: the CYD radar in full resolution

A homemade bridge that advertises as `HLK-LD2451_xxxx` and also offers the characteristic 0xfff3 (raw LD2452 / LD2450
frames, millimetres and cm/s, about 19 a second) is read at full resolution automatically: no setting (Sensor type
Auto or LD2452 / LD2450; **use Auto with a CYD**, a fixed LD2451 finds nothing in 0xfff3). A real HLK-LD2451 has only
0xfff1 (whole metres) and works as before. A CYD serves one client at a time. Board-tested on a Pi 4B with a real CYD
(see the [user guide](docs/USER-GUIDE.md)); the fallback to a real LD2451, touch and other boards are not.

## Known limits

* Listen only: no sensor setting can be read or changed. The LD2410 presence radar is recognised but not shown.
* Bluetooth was tested on scripted radios; the CYD full-resolution mode on one board (Pi 4B), a real LD2451 not yet on a board; the frame rate on a Pi Zero 2 W is not measured.
* A frozen (hidden) app keeps the port and the Bluetooth link.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Test recordings](tests/data/README.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

Our code, MIT. Written from Hi-Link's published documents (HLK-LD2450 serial protocol V1.03, HLK-LD2452 user manual
V1.3: the facts of the data frame) and our own recordings; no code of other radar libraries (ESPHome's GPL components
were not used). Hi-Link is named only to say which sensor the app reads; the project is not made, endorsed or sponsored
by Hi-Link. Linked: `cp0_lvgl` of the CyberdeckZero launcher (MIT) and LVGL (MIT); see the package's `copyright` file.
Bluetooth: BlueZ's D-Bus API (the `org.bluez` documents of BlueZ 5) through systemd's sd-bus, `libsystemd.so.0`
(LGPL-2.1-or-later) opened at run time from the system, neither linked nor shipped; the backend follows the approach
of Mesh Hop's (`apps/mesh-hop/src/core/ble`, our own code, MIT). The module's facts are from our own captures.
