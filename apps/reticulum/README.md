# Reticulum

Version 0.3.7, category Network (arm64, amd64), package `reticulum`. Published: Settings > Apps offers it. Contacts, direct messages and connections for the [Reticulum](https://reticulum.network) network, plus the
background service it needs. It needs Raspberry Pi OS (Debian 13) with a systemd user session and Python 3.10 or later;
no minimum screen (portrait from 480x640); Copy and Paste need launcher **0.10.12 or later**. Board tested on 2026-12-02 on a deck (800x480, keyboard
only), an Orange Pi Zero 2 W (480x320) and a HackBerry (720x720): all passed ([decisions](docs/decisions.md)).

## Screenshots

PC renders with invented contacts, up to date with 0.3.7, not photographs of a panel.

| | |
|---|---|
| ![Home](screenshots/01-home-640x480.png) Home | ![Messages](screenshots/47-messages-640x480.png) Messages |
| ![Conversation](screenshots/48-conversation-640x480.png) A conversation | ![Contacts](screenshots/45-contacts-640x480.png) Contacts |
| ![Connections](screenshots/02-connections-640x480.png) Connections | ![Allow sending](screenshots/06-allow-sending-640x480.png) Allow sending asks first |

## Key features

* Contacts and direct messages with delivery state and Retry.
* Connections: Wi-Fi / LAN, internet, LoRa radio (RNode) and more.
* **Every connection starts off and nothing is sent until you switch one on and allow it to send, and then only what you
  send yourself.** Wi-Fi / LAN has no listen-only state: while on, it announces itself to the network.
* Heard, My address, Announce myself (confirmed), optional new-message alerts.
* **Keep running** keeps the service receiving after you leave the app.
* **Background:** the app itself is paused while it is hidden (`X-Background=freeze`): the service is a process of its own
  and goes on receiving, so the app has nothing to do out of sight.
* Names and messages in Chinese, Japanese and Korean show (the launcher's fonts; the package ships none).

## Install

Install it from Settings > Apps (Network). By hand: `sudo dpkg -i reticulum_0.3.7_arm64.deb` (or `_amd64.deb`). The
app starts the service itself. A USB radio needs the `dialout` group. Radio settings and their legality are yours.

## How to use

### Keys and touch

| Function | Keys | Touch |
|---|---|---|
| Move | Up / Down, Home / End, Page Up / Down | drag; a tap on a row selects it |
| Open or do the selected row | Enter or Right | a tap on the selected row |
| Back | Esc or Left | the header's Esc button |
| Leave the app | a short Esc on Home | the header's Esc button on Home |
| Edit a value | Enter on its row, type, Enter | tap the row twice, type (on-screen keyboard), Enter |
| Answer a question | the focus starts on **Cancel**: Enter or Esc says no; Right (or Tab) moves to the main button, Enter says yes; Left goes back | tap a button |
| Write a message | open the conversation: with a physical keyboard the field is ready, just type; Enter sends; Esc stops typing, a second Esc goes back | tap the field (the on-screen keyboard comes), type, tap **Send** |
| Move in a conversation | Up / Down / Page Up / Page Down / Home / End scroll the bubbles; Down at the end moves on to the field, Send, a Retry button, the three-dots button; Up / Down in the field move along the same chain, and Tab goes forward along it on every control (field, Send, each Retry, the three dots; Up goes back) | drag the bubbles; tap Retry |
| A conversation's options | **Ctrl+O**; Right in the bubbles; or Enter on the three-dots button | tap the three-dots button left of the field |
| After a send | the focus is back on the field (Enter in the field, Enter on Send or a tap on Send): keep typing | the keyboard stays as it was |
| Send again | Enter on a **Retry** button (reach it with Down from the field), or **options > Send the failed messages again** | tap **Retry** |

The on-screen keyboard appears only by the shared rule (no physical keyboard connected, or the launcher's setting forces
it); there is no button that summons it, and **Settings** shows the rule's state. Without a physical keyboard a conversation opens
with the history in view and the keyboard comes when you tap the field (or press Enter). With the keyboard up there is little
room: the bubbles give way to **one line with the latest message** and where it stands, above the compose row.

The pages: [user guide](docs/USER-GUIDE.md#what-it-does-and-how-to-use-it).

## Known limits

* Direct messages only: no groups, relay servers, read receipts, pictures or files.
* Messages arrive only while the app is open, unless Keep running is on.
* A conversation shows its last 60 messages.
* A LoRa radio (RNode) is not tested over the air.
* Not measured on a Pi Zero 2 W.
* The first message after a connection was switched off and on again can arrive late or need Retry.
* A change the service cannot make while it runs (another program runs the connections, or a kind that cannot be stopped) is
  refused or makes the service restart itself; the restart path was tested only with a stand-in for it.
* A connection stored as on whose error cannot be known beforehand (the service's start-up check does not cover it) is
  left off at the next start.
* Touch was not tested on the 800x480 deck (it was keyboard only); it was on the Orange Pi.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [The background service (bridge)](../../docs/dev/reticulum-bridge.md) and [its tests](tests/README.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

- Our code (the app, the service called the bridge, and their tests): MIT, 2026 OSRdesign. The bridge was written with AI
  assistance from the public Python API of RNS and LXMF; it is not a Reticulum implementation and is not part of the
  upstream projects.
- [Reticulum (RNS)](https://github.com/markqvist/Reticulum) 1.6.1 and [LXMF](https://github.com/markqvist/LXMF) 1.3.1 by
  Mark Qvist, under the Reticulum License (the MIT text plus two use conditions: no use in a system that can purposefully
  harm people, no use for AI or language-model training datasets). They are pinned with their sha256 in
  [`bridge/requirements.txt`](bridge/requirements.txt) and bundled unmodified, with their licence texts
  (`/usr/share/doc/reticulum/LICENSE.rns`, `LICENSE.lxmf`). The package licence field is
  `MIT AND BSD-3-Clause AND Apache-2.0 AND Zlib AND OFL-1.1 AND PSF-2.0 AND LicenseRef-Reticulum`. Read the two added
  conditions before you redistribute it. Every part below has its licence text as `/usr/share/doc/reticulum/LICENSE.<part>`.
- Inside the Reticulum wheel (it comes from [Reticulum](https://github.com/markqvist/Reticulum); CRNS is Mark Qvist's, a
  part of it):

  | Part | Author | Licence | Source |
  |---|---|---|---|
  | ConfigObj (reads and checks the configuration file) and `validate` | Michael Foord, Nicola Larosa, Rob Dennis, Eli Courtwright; Mark Andrews (`validate`) | BSD-3-Clause | <https://github.com/DiffSK/configobj> |
  | u-msgpack-python | Ivan A. Sergeev | MIT | <https://github.com/vsergeev/u-msgpack-python> |
  | i2plib | Viktor Villainov | MIT | <https://github.com/l-n-s/i2plib> |
  | rnsh (the base of RNS's own) | Aaron Heise | MIT; included under the Reticulum License | <https://github.com/acehoss/rnsh> |
  | pure25519 | Brian Warner and other contributors | MIT | as vendored in Reticulum |
  | AES-128 and AES-256 | Or Gur Arie; BoppreH | MIT | as vendored in Reticulum |
  | SHA-256 / SHA-512 | Thomas Dixon | MIT | as vendored in Reticulum |
  | netinfo | Stefan C. Mueller, Mark Qvist | MIT | as vendored in Reticulum |
  | X25519 | Nicko van Someren; changes by Mark Qvist | public domain | as vendored in Reticulum |
  | HMAC (from Python 3.10.4) | the Python Software Foundation | PSF-2.0 (Python's; the wheel names the origin only) | <https://www.python.org> |

- Linked into the app's binary:

  | Part | Author | Licence | Source |
  |---|---|---|---|
<!-- branding-allow-begin: credit of the cp0_lvgl runtime linked into the binary (MIT) -->
  | `cp0_lvgl` runtime of the CyberdeckZero Launcher | M5Stack Technology CO LTD and the launcher's authors | MIT | <https://github.com/OSRdesign/cyberdeck-zero-launcher> |
<!-- branding-allow-end -->
  | LVGL | LVGL Kft | MIT | <https://github.com/lvgl/lvgl> |
  | ThorVG, RapidJSON (inside LVGL) | the ThorVG Project; Tencent, Milo Yip | MIT | <https://github.com/thorvg/thorvg> |
  | LodePNG (inside LVGL) | Lode Vandevenne | Zlib | <https://github.com/lvandeve/lodepng> |
  | eventpp | Wang Qi (wqking) | Apache-2.0 | <https://github.com/wqking/eventpp> |
  | Montserrat and Font Awesome glyphs of LVGL's built-in faces | the Montserrat Project Authors; Fonticons, Inc. | OFL-1.1 | <https://github.com/JulietaUla/Montserrat>, <https://fontawesome.com> |

- The font files the app opens (Montserrat, DejaVu Sans, Noto Sans CJK) are the launcher's, read at run time. FreeType,
  libinput, libxkbcommon, python3-cryptography, python3-serial and (optional) python3-bleak are Debian's packages.
- The tile icon is our own drawing ([`tools/make_icon.py`](tools/make_icon.py)).
