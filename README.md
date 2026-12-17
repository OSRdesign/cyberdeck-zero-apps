# cyberdeck-zero-apps

Apps for the [CyberdeckZero Launcher](https://github.com/OSRdesign/cyberdeck-zero-launcher) (a touch launcher for
Raspberry Pi cyberdecks), installable from the deck's **Settings > Apps** menu. This repository holds the apps' source, their packages and the
catalogues the deck reads; it also works as a template for your own app source.

<!-- branding-allow-begin: disclaimer -->
An independent hobby project, not affiliated with M5Stack (see the
[launcher's disclaimer](https://github.com/OSRdesign/cyberdeck-zero-launcher#readme)).
<!-- branding-allow-end -->

## Apps

All published apps have `arm64` packages (the Raspberry Pi decks) and `amd64` packages (x86-64 PCs running the
launcher). Each app page gives its screen size, features, keys, limits and test status.

| | App | Version | Category | What it does |
| --- | --- | --- | --- | --- |
| <img src="apps/cassette/icon.png" width="32" alt=""> | [**Cassette**](apps/cassette/README.md) | 0.4.3 | Tools | Tape-deck sound recorder and player (WAV, FLAC, Opus) |
| <img src="apps/deck-atlas/icon.png" width="32" alt=""> | [**Deck Atlas**](apps/deck-atlas/README.md) | 0.8.0 | Tools | Offline map viewer, with Places (GPX, send to a BLE GPS), GPX tracks, routes (send to a BLE GPS), optional online sources and a USB or Bluetooth GPS |
| <img src="apps/home-assistant/icon.png" width="32" alt=""> | [**Home Assistant**](apps/home-assistant/README.md) | 0.3.1 | Home | Client of your own Home Assistant server |
| <img src="apps/klondike-solitaire/icon.png" width="32" alt=""> | [**Klondike Solitaire**](apps/klondike-solitaire/README.md) | 0.1.2 | Games | The classic patience game |
| <img src="apps/markdown-notes/icon.png" width="32" alt=""> | [**Markdown Notes**](apps/markdown-notes/README.md) | 0.2.1 | Productivity | Plain Markdown notes in a folder you can sync |
| <img src="apps/mesh-hop/icon.png" width="32" alt=""> | [**Mesh Hop**](apps/mesh-hop/README.md) | 0.8.3 | Radio | MeshCore LoRa mesh client |
| <img src="apps/mine-field/icon.png" width="32" alt=""> | [**Mine Field**](apps/mine-field/README.md) | 0.1.1 | Games | Mine-clearing puzzle with boards that fit the screen |
| <img src="apps/mmwave-radar/icon.png" width="32" alt=""> | [**mmWave Radar**](apps/mmwave-radar/README.md) | 0.1.2 | Tools | Listen-only viewer for 24 GHz radar sensors |
| <img src="apps/net-toolbox/icon.png" width="32" alt=""> | [**Net Toolbox**](apps/net-toolbox/README.md) | 0.5.2 | Tools | Network diagnosis and tools |
| <img src="apps/net-walk/icon.png" width="32" alt=""> | [**Net Walk**](apps/net-walk/README.md) | 0.1.0 | Games | Network-wiring puzzle |
| <img src="apps/reticulum/icon.png" width="32" alt=""> | [**Reticulum**](apps/reticulum/README.md) | 0.3.7 | Network | Contacts, messages and connections for the Reticulum network |
| <img src="apps/rss-reader/icon.png" width="32" alt=""> | [**RSS Reader**](apps/rss-reader/README.md) | 0.2.1 | Internet | RSS and Atom text-feed reader |
| <img src="apps/serial-console/icon.png" width="32" alt=""> | [**Serial Console**](apps/serial-console/README.md) | 0.6.2 | Tools | Identify and talk to serial devices |
| <img src="apps/system-monitor/icon.png" width="32" alt=""> | [**System Monitor**](apps/system-monitor/README.md) | 0.3.1 | Tools | CPU, memory, storage, network and power at a glance |
| <img src="apps/vhs/icon.png" width="32" alt=""> | [**VHS**](apps/vhs/README.md) | 0.9.0 | Tools | Camcorder for USB cameras and a Wi-Fi network camera (XIAO ESP32S3 Sense): H.264 or MJPEG movies, time-lapse, edit and merge, camera and microphone controls, a convert queue |
| <img src="apps/vinyl/icon.png" width="32" alt=""> | [**Vinyl**](apps/vinyl/README.md) | 0.8.3 | Tools | Music player, wired and Bluetooth |
| <img src="apps/viz1090/icon.png" width="32" alt=""> | [**viz1090**](apps/viz1090/README.md) | 0.3.3 | Radio | ADS-B aircraft display with an RTL-SDR dongle |

Not published: the
[app template](apps/cyberdeck-app-template/README.md) (0.1.2, draft), and
[LAN Scan](apps/lanscan/README.md) and [Wi-Fi Survey](apps/wifi-survey/README.md) (unpublished on 2026-11-02, replaced
by Net Toolbox).

## Install apps from this repository on a deck

On the deck: **Settings > Apps > Sources > + Add a GitHub source**, enter `OSRdesign/cyberdeck-zero-apps`, then
go to the **Apps** tab, pick an app and press Enter to install. Installing asks for the deck user's sudo password
(a `.deb` package is installed as root, so only add sources you trust). Remove an app from the same menu. An upgrade
through the Apps menu keeps the app's tile where it was on the launcher grid (launcher v0.4.0 and later), as long as
the `.desktop` file name does not change.

(The Store app can use the same repository: add the registry URL
`https://raw.githubusercontent.com/OSRdesign/cyberdeck-zero-apps/main/registry.json` in its settings.)

On an x86-64 PC (amd64) running the launcher, the apps built for it are in a registry of their own,
`https://raw.githubusercontent.com/OSRdesign/cyberdeck-zero-apps/main/registry-amd64.json` (see [amd64](docs/HOSTING.md#amd64-x86-64-pcs)).

## Documentation

| For | Read |
| --- | --- |
| Hosting your own apps (also amd64) | [docs/HOSTING.md](docs/HOSTING.md) |
| Writing an app | [app guidelines](docs/APP-GUIDELINES.md), with [row kinds](docs/APP-GUIDELINES.md#row-kinds-what-can-be-tapped) and [the launcher contract](docs/APP-GUIDELINES.md#3-the-launcher-contract) (normative text: the launcher's [APP-CONTRACT.md](https://github.com/OSRdesign/cyberdeck-zero-launcher/blob/main/docs/APP-CONTRACT.md)) |
| Shared code of the native apps, the launcher pin and its history | [apps/_common](apps/_common/README.md) |
| Publishing a version | [docs/PUBLISHING.md](docs/PUBLISHING.md) |
| Every `app.json` field | [docs/APP-JSON.md](docs/APP-JSON.md) |
| Scripts | [tools/README.md](tools/README.md) |
| Tile icons | [docs/ICON-PALETTE.md](docs/ICON-PALETTE.md) |
| Third-party libraries, licences and credits | [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md) |

## Licence

The repository is MIT. Third-party material and its credits: [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md) and each app page.
