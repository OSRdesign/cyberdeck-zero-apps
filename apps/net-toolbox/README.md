# Net Toolbox

Version 0.5.2, category Tools, package `net-toolbox` (arm64, amd64). The tools you reach for when a network misbehaves,
as a full-screen app for touch and keyboard. It needs a screen of at least **640x480** (in PDA mode a portrait canvas of
480x640), `curl` and `network-manager` (installed with the package); Copy, Cut and Paste need launcher **0.10.12 or
later**. Board test OK on the `ee524a5` build (owner, 2026-11-29); the published `a19b03ee` packages have no recorded board test. No board test on an x86-64 PC.

## Screenshots

Renders of the PC harness with sample data (documentation addresses), not photographs of a panel.

| | |
|---|---|
| ![Home](screenshots/01-home-640x480.png) Home, 640x480 | ![Diagnosis](screenshots/02-diagnosis-640x480.png) Diagnosis, 640x480 |
| ![Ping](screenshots/03-ping-640x480.png) Ping, 640x480 | ![DNS lookup](screenshots/06-dns-lookup-640x480.png) DNS lookup, 640x480 |
| ![Traceroute](screenshots/13-traceroute-720x720.png) Traceroute, 720x720 | ![HTTP check](screenshots/14-http-check-1280x720.png) HTTP check, 1280x720 |
| ![Portrait traceroute](screenshots/15-portrait-traceroute-480x800.png) Traceroute, portrait 480x800 | ![Portrait speed test](screenshots/16-portrait-speed-800x1280.png) Speed test, portrait 800x1280 |

## Key features

* **Diagnosis** in plain words: link, address, gateway, DNS, internet, captive portal; it stops at the first failure.
* **Ping**, **traceroute** (a chain of hops), **DNS lookup** with a resolver you choose, **port check**.
* **HTTP check** with a timing waterfall and the certificate's days left; **public IP**; **whois**.
* **Speed test** with a bufferbloat grade, **Wake-on-LAN**, **Bluetooth radar**, and a network chooser for boards with
  several interfaces.
* **Local devices** and their open ports, **Wi-Fi networks** with a channel view, **Wi-Fi walk test** (these replace the
  former LAN Scan and Wi-Fi Survey apps).
* Results can be saved to `~/net-logs`. No root. Tests talk only to the hosts listed under
  [what each tool sends](docs/USER-GUIDE.md#what-each-tool-sends-and-to-whom).

## Install

**Settings > Apps**, from this repository's source ([how](../../README.md#install-apps-from-this-repository-on-a-deck)).

## How to use

| Action | Keys | Touch |
|---|---|---|
| Move | Up / Down | drag; a tap selects a row |
| Act on the row | Enter | a tap on the selected row |
| Back (stops the running tool); quit at Home | Esc or Left | the header's Esc |
| Traceroute: cells and hop chain | Tab, Left / Right, Down / Up | taps |
| In a typed field | Ctrl+A / C / X / V, Shift+arrows | double tap a word; tap, then the handle, for Paste |

Everything starts when you press Run or Start, except the diagnosis and the public address, which start when their page
opens (the Wi-Fi list also uses NetworkManager's scan as soon as it opens).

## Known limits

* The full board protocol is still to be run; Wake-on-LAN, a second network adapter, the 0.4 pages and portrait on a
  board are among the untried parts.
* IPv4 first: an IPv6-only network is not diagnosed; `.local` names are not resolved.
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
LVGL (LVGL Kft, MIT); see `root/usr/share/doc/net-toolbox/copyright`. The fonts are the launcher's, read at run
time; none is shipped.
<!-- branding-allow-end -->
At run time the app reads the Linux kernel's `/proc` and `/sys` interfaces and, when installed, runs `iw` (ISC); it
is not shipped or modified. The ping, DNS (RFC 1035, EDNS0 of RFC 6891), TCP and HTTP clients are the app's own code.
The captive-portal check uses Google's `generate_204` address; the internet check uses Cloudflare's 1.1.1.1 and
Google's 8.8.8.8. From 0.2 the app also runs `curl` (curl licence, MIT-style) and, when installed, `openssl`
(Apache 2.0) as separate programs, not shipped or modified; the traceroute, the whois client (RFC 3912) and the JSON
reader are the app's own code; the public address comes from Cloudflare's `/cdn-cgi/trace` page. From 0.3 the speed
test uses Cloudflare's speed endpoints (`speed.cloudflare.com/__down` and `/__up`, the ones behind
speed.cloudflare.com), the BLE scan runs BlueZ's `bluetoothctl` (GPL-2.0) as a separate program, not shipped or
modified; the Wake-on-LAN sender and the speed and Bluetooth readers are the app's own code. The company names of the
BLE scan come from the Bluetooth SIG's assigned numbers (company identifiers); the bufferbloat grade steps follow
Waveform's bufferbloat test. From 0.4 the Local devices tool ships `net-toolbox-oui.tsv`, a shortened, abridged
derivative of the IEEE Registration Authority's public OUI listing (<https://standards-oui.ieee.org/>; the company
names are shortened for the small screen, no formal licence is given with the listing, no endorsement by the IEEE is
implied); see `root/usr/share/doc/net-toolbox/copyright`. The ICMP / TCP discovery, the mDNS and NetBIOS name queries
and the port scanner are the app's own code.
