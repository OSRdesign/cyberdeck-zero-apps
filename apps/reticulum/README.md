# Reticulum (draft, not published)

Version 0.3.6, category Network (arm64, amd64), package `reticulum`. **A draft: not published**, so Settings > Apps does
not offer it. Contacts, direct messages and connections for the [Reticulum](https://reticulum.network) network, plus the
background service it needs. It needs Raspberry Pi OS (Debian 13) with a systemd user session and Python 3.10 or later;
no minimum screen (portrait from 480x640); Copy and Paste need launcher **0.10.12 or later**. This build is not board
tested.

## Screenshots

PC renders with invented contacts, made at 0.3.4 (before the clipboard of 0.3.6), not photographs of a panel.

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
* Heard recently, My address, Announce myself (confirmed), optional new-message alerts.
* **Keep running** keeps the service receiving after you leave the app.

## Install

Not in Settings > Apps while it is a draft. By hand: `sudo dpkg -i reticulum_0.3.6_arm64.deb` (or `_amd64.deb`). The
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
| Move in a conversation | Up / Down / Page Up / Page Down / Home / End scroll the bubbles; Down at the end moves on to the field, Send, a Retry button, More; Right opens More; Up / Down in the field move along the same chain | drag the bubbles; tap Retry or More |
| Send again | Enter on a **Retry** button (reach it with Down from the field), or **More > Send the failed messages again** | tap **Retry** |

The on-screen keyboard appears only by the shared rule (no physical keyboard connected, or the launcher's setting forces
it); there is no button that summons it, and **Settings** shows the rule's state. Without a physical keyboard a conversation opens
with the history in view and the keyboard comes when you tap the field (or press Enter). With the keyboard up there is little
room: the bubbles give way to **one line with the latest message** and where it stands, above the compose row.

The pages: [user guide](docs/USER-GUIDE.md#what-it-does-and-how-to-use-it).

## Known limits

* Direct messages only: no groups, relay servers, read receipts, pictures or files.
* Messages arrive only while the app is open, unless Keep running is on.
* A conversation shows its last 60 messages.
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
  `MIT AND BSD-3-Clause AND LicenseRef-Reticulum`. Read the two added conditions before you redistribute it.
- The configuration file is read and checked with the ConfigObj parser that RNS ships (BSD-3-Clause).
- The app is linked against the LVGL based `cp0_lvgl` runtime of the CyberdeckZero Launcher and LVGL (both MIT); the fonts
  are the launcher's, read at run time.
- The tile icon is our own drawing ([`tools/make_icon.py`](tools/make_icon.py)).
