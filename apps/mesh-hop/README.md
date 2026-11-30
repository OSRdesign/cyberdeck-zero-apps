# Mesh Hop

Version 0.8.3, category Radio, package `mesh-hop` (arm64, amd64). A full-screen client for
[MeshCore](https://github.com/meshcore-dev/MeshCore) LoRa mesh networks, by touch or keyboard. The radio is a separate
MeshCore **companion radio board** reached over USB, Bluetooth LE or Wi-Fi. It needs a screen of at least **640x480**
and a launcher with full-screen app support. **Early release:** USB was tested on the deck with real boards by earlier
versions (0.2.2, 0.3.0); Bluetooth, Wi-Fi nodes and the CLI are not yet tested with a real node, and of the Repeater
page only an unpublished first layout (0.8.0) was tried on the deck. No board test on an x86-64 PC.

## Screenshots

PC simulator renders with invented names, not the deck's panel. Most are from 0.4.0, so later additions (for example
the Search button of Contacts, 0.7.0) are not in them. More: [all screenshots](docs/SCREENSHOTS.md).

| | |
|---|---|
| ![Home](../../docs/screenshots/mesh-hop-home.png) Home | ![Chats](../../docs/screenshots/mesh-hop-chats.png) Chats |
| ![Conversation](../../docs/screenshots/mesh-hop-conversation.png) A conversation | ![Contacts](../../docs/screenshots/mesh-hop-contacts.png) Contacts (0.4.0: no Search button yet) |
| ![Compose](../../docs/screenshots/mesh-hop-compose.png) Writing with the on-screen keyboard | ![Two panes](../../docs/screenshots/mesh-hop-chats-800.png) Two panes at 800x480 |

## Key features

* Choose a node over USB, Bluetooth LE or IP address; a serial port in use or ambiguous is never opened without asking.
* Channel and direct chats with search, mute and history kept per board.
* Contacts with filters, groups and Nearby; Statistics and a packet log.
* Repeater page: log in to your repeaters and rooms, read status, neighbours and owner.
* The upstream meshcore-cli as a **CLI** page.
* Radio settings, presets and position.

## Install

**Settings > Apps**, from this repository's source ([how](../../README.md#install-apps-from-this-repository-on-a-deck)).
USB needs the `dialout` group; Bluetooth needs BlueZ ([requirements](docs/USER-GUIDE.md#install-and-requirements)).

## How to use

Choose a node, then Home: **Chats**, **Contacts**, **Tools**, **Settings**, **Node**.

| Action | Keys | Touch |
|---|---|---|
| Move, open | Up / Down, Enter or Right | drag; tap a row (on the start page, tap the selected row) |
| Next page | Tab / Shift+Tab | Home rows |
| Back; quit at Home (asks) | Esc; hold Esc 3 s ends the app | the header's Esc |
| Options of a chat or contact | Ctrl+O (chats), `I` (contacts) | hold the row 3 s |
| Search messages | Ctrl+F | the Search button |

All shortcuts: [keys](docs/USER-GUIDE.md#keys). **Factory reset erases the board's identity**: read
[the warning](docs/USER-GUIDE.md#reboot-and-factory-reset-read-this).

## Known limits

* No map yet; no repeater admin pages (use the CLI).
* A channel message has no delivery acknowledgement.
* Characters the launcher's fonts lack show as boxes; keyboard layouts are US or French only.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Bluetooth LE](docs/BLE.md) and [node connections](docs/CONNECT.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

Mesh Hop is MIT (see the `copyright` file of the package).

* **MeshCore** firmware and protocol: Scott Powell / rippleradios.com, MIT, <https://github.com/meshcore-dev/MeshCore>.
* **meshcore_py** (Florent de Lamotte, MIT, <https://github.com/meshcore-dev/meshcore_py>) was the reference of the wire
  format; the protocol code was written from the protocol documentation and from it. The radio presets come from the public list
  of `api.meshcore.nz`.
* **MeshCore Open** (MIT), **meshcore-gui** (MIT), **wadamesh** (GPL-3.0) and **Meshy** (GPL-3.0-or-later) were looked at as
  feature references only. **No code was copied from the GPL projects.**
* **LVGL** (MIT), **FreeType** (FreeType License or GPL-2, the system `libfreetype6`) and the launcher's `cp0_lvgl` runtime of the
  CardputerZero launcher by M5Stack (MIT). The launcher's fonts are read at run time (Montserrat, Font Awesome Free, DejaVu Sans:
  SIL OFL 1.1, CC BY 4.0 for the icons, Bitstream Vera / DejaVu licence); they are not in the package.

* **meshcore-cli** 1.6.6 (MIT) and its libraries, bundled for the CLI page unmodified (pinned with their sha256 in
  `cli/requirements.txt`): **meshcore** 2.3.17 (MIT), **pycayennelpp** 2.4.0 (MIT), **pyserial-asyncio-fast** 0.16
  (BSD-3-Clause), **pycryptodome** 4.1.0 (BSD-2-Clause and Unlicense, partly MIT), **prompt_toolkit** 3.0.53 (BSD-3-Clause),
  **wcwidth** 0.9.3 (MIT). Their licence texts are in `/usr/share/doc/mesh-hop/LICENSE.*`, the details in the `copyright` file.
