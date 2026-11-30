# Net Toolbox: changes and status history

Back to the [app page](../README.md).

## Status notes by version

**0.2.0:** the core and the pages of all nine tools (Home, Diagnosis, Ping, Traceroute,
DNS lookup, Port check, HTTP check, Public IP, Whois, Interfaces) are written; the unit tests and the headless scenes
pass; the pages ran on the deck (Zero 2 W); the board tests (`tests/BOARD-TESTS.md`) are still to be run on the Pi 3A+. The core of the four new
tools is described in [0.2.0: the new tools' core](DEVELOPMENT.md#020-the-new-tools-core).

**0.3.0:** three more tools with their pages: a **speed test** (a needle gauge, the live
throughput chart, download, upload, latency and the latency under load graded A to F for bufferbloat), **Wake-on-LAN**
with saved machines and a wake watch, and a **Bluetooth radar** (the devices around as blips on three rings: near, medium,
far). The core is described in [0.3.0: the new tools' core](DEVELOPMENT.md#030-the-new-tools-core), the pages in
[The 0.3 pages](USER-GUIDE.md#the-03-pages). Also 0.3: the **interface chooser** for boards with several ways out (a second Wi-Fi
adapter, Ethernet): see [The network chooser](USER-GUIDE.md#the-network-chooser-03). The speed test and the Bluetooth radar
have run on the deck (Zero 2 W) and the Pi 3A+; Wake-on-LAN and the interface chooser with a second adapter are still to be
tried on a board (`tests/BOARD-TESTS.md`, B11 to B15).

**0.4.0** (published 2026-10-16): three more tools with their pages, folding in LAN Scan and Wi-Fi Survey. **Local devices** discovers the
devices on your network (their address, MAC, vendor and name), marks this device and the router, and scans the open TCP ports
of one device you pick (its page also pings it, checks a port, saves it for Wake-on-LAN). **Wi-Fi networks** lists the networks
around (signal bars, channel, band, security), a Channels view with the least crowded channel, and a page per network that
follows it by its BSSID. The **Wi-Fi walk test** draws the signal against time with a weak-zone line and ends with a summary
card. The cores are described in [Local devices (0.4): the core](DEVELOPMENT.md#local-devices-04-the-core) and [Wi-Fi networks and walk
test (0.4): the cores](DEVELOPMENT.md#wi-fi-networks-and-walk-test-04-the-cores), the pages in [The 0.4 pages](USER-GUIDE.md#the-04-pages). The pages ran
in the headless scenes only; the board steps B16 to B19 (`tests/BOARD-TESTS.md`) are still to be run. Local devices scans only
the chosen interface's own private network (never a public address), without root.

## Changes

* 0.5.2 (published 2026-11-30): built at the launcher pin `ee524a5` (the shared text field's selection and clipboard).
  The typed pages get selection (Shift+arrows, Home, End, double tap), Ctrl+A, Copy, Cut and Paste (keys, or a handle
  and bubble after a tap with a finger in the field). No change in the app's own code. Copy, Cut and Paste need a
  launcher with the clipboard (0.10.12 or later). Board test OK (owner, 2026-11-29).
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the published `a19b03ee` packages have no recorded board test.
* 0.5.1: Rebuilt for the new launcher strip (SSH indicator slot); no other change.
* 0.5.0: portrait (PDA mode, `X-Portrait=480x640`): upright on 480x800, 480x640 and 800x1280 ([the rules](USER-GUIDE.md#portrait-pda-mode));
  a two-line status line, stacked traceroute hops and diagnosis rungs, the speed test and the walk test stacked, the Wi-Fi
  channels one over the other, setting rows that keep their label whole, a two-line reason under a typed field; the
  handwriting band of launcher v0.8.11 in the typed pages; landscape unchanged. Built at the launcher pin v0.8.11
  (`5f54d15`). The scenes `portrait*.scene` (every page at 480x800, 480x640 and 800x1280, the on-screen keyboard and the
  band) and the unit tests of the portrait forms and layouts.
* 0.4.3: rebuilt against launcher v0.8.5: battery in the header, Wi-Fi interface lookup, status feed; no other change.
* 0.4.2: rebuilt on launcher f35c2d6: the toolkit's 7 mm minimum tap target for buttons and rows (the header Esc
  keeps 9 mm) and pointer navigation (Settings > System > Pointer navigation); no change in Net Toolbox's own code.
* 0.4.1: rows show what can be tapped, by the launcher's row rule: a chevron opens a page or changes a value, read-outs are
  grey information (a status colour is kept), and a row that does something right there (Run, Stop, Save log, Scan) carries
  a dot that is white when idle and blue while it runs; the values line up in one column. Net Toolbox's own two-line rows
  (devices, Wi-Fi networks, Bluetooth devices, saved machines) draw the same markers. Rebuilt on launcher 9912361.
* 0.4.0 (draft): the **pages** of Local devices (the list that grows as devices are found, two-line rows with the router and
  this-device tags, the Device page with ping, port check, a live TCP port scan and Save for Wake-on-LAN), Wi-Fi networks (the
  list with signal bars, the Channels view with the least crowded channel, a page per network followed by its BSSID) and the
  Wi-Fi walk test (the big reading, the 2.5-minute chart with the weak-zone line, the summary card, the weak-zone setting);
  Home has sixteen rows; the OUI table feeds both vendor lookups; the scripted demonstration backend (`devices=`, `ports=`,
  `wifi=`, `walk=`), the unit tests of the new wording (`test_ui_model_04.cpp`) and the headless scenes. The app now replaces
  LAN Scan and Wi-Fi Survey, which remained installable until 2026-11-02 (then unpublished from the Store). Only headless scenes so far: the board steps B16 to B19 are
  still to be run.
* 0.4.0 (draft): the core of **Local devices**, a LAN scanner folded in from LAN Scan. Discovery
  without root (ICMP echo and TCP connect probes to prime ARP, `/proc/net/arp` for the MAC, the chosen interface's
  own private /24 only), names best-first (mDNS, NetBIOS, reverse DNS), OUI vendor lookup with the shipped
  `net-toolbox-oui.tsv` (a locally-administered MAC shown as a private address), this device and the gateway marked, a
  live list and a rescan that keeps the known devices; a TCP connect port scan of one device (common ports or 1-1024,
  bounded concurrency, progress); the `DevicesSnapshot` / `PortScanSnapshot` API for the pages, saved texts through
  `netlog` and the unit tests (subnet maths, ARP parser, OUI, mDNS / NetBIOS packets, the scan state machine on
  loopback fakes, the port scan on loopback listeners).
* 0.3.0: the **network chooser** (Home row Network, `interface=` setting): sockets bound with SO_BINDTODEVICE, curl
  with --interface, the interface's own gateway and DNS, the diagnosis of a chosen interface, `(via wlan1)` in the status
  lines, Wi-Fi details for every wireless interface on the Interfaces page, Ethernet as a normal interface. Home has ten
  rows and starts on Diagnose my connection.
* 0.3.0: the **pages** of the speed test (needle gauge with a scale that steps up, live throughput chart, progress
  bar, result card with the bufferbloat grade), Wake-on-LAN (the list of saved machines, the typed Add / Edit pages, the
  wake watch with its ring and one-second strip, Delete with a second press) and the Bluetooth radar (rings, sweep, blips,
  the device list and its details); Home has thirteen rows; the scripted demonstration backend (`speed=`, `wol=`, `ble=`) and
  the scenes for every state; the unit tests of the new wording and maths (`test_ui_model_03.cpp`).
* 0.3.0: the core of the speed test (Cloudflare through curl, one connection, ChaCha20
  first, 8 s and at most 150 MB each way, the latency under load and a bufferbloat grade), Wake-on-LAN (saved machines,
  the packets on every interface or one, the wake watch) and the BLE scan (bluetoothctl with duplicate data on, the
  device table, distance classes, discovery always turned off), the stream runner they share, their saved texts and
  settings, the unit tests.
* 0.2.0, the pages: Home has nine rows; **Traceroute** with the chain of hops (node shapes and colours, latency
  bars on one scale, loss tags, details in place), **HTTP check** (status badge, waterfall, certificate badge, rows;
  curl runs on the shared `async_run` and Stop ends it), **Public IP** (asks on entry, the carrier-grade NAT note, Whois
  of this address) and **Whois** (a summary that is never cut, the raw answer as compact rows); the scripted demonstration
  backend and the headless scenes for each state, the unit tests of the new wording (verdicts, days left, loss tags, node
  classes, waterfall scaling), the board steps.

* 0.2.0: the core of traceroute / MTR (in-app, unprivileged, in rounds), the HTTP check (curl, certificate
  dates through curl or openssl), the public address (Cloudflare's trace) and whois (TCP 43 with referrals), their
  saved texts and settings, the unit tests; `depends` gains `curl, ca-certificates`.
* 0.1.0: first version: interfaces, diagnosis with the health ladder, ping with the latency graph, jitter band
  and packet strip, DNS lookup and compare, port check, saved results and settings; the pages for touch and keys, the unit
  tests and the headless scenes. Board tests still to run.

## What changed in 0.5.0

* **Portrait (PDA mode).** The app declares `X-Portrait=480x640`: on a launcher in PDA mode (v0.8.8 and later; Settings >
  Screen > PDA mode from v0.8.9) it runs **upright** on the portrait screen (480x800, 480x640, the 800x1280 tablet) instead
  of turned by a quarter. The layout is chosen from the canvas shape (taller than wide), never from a named size; every
  landscape size renders as in 0.4.3. Page by page: [Portrait (PDA mode)](USER-GUIDE.md#portrait-pda-mode).
  * Every page is the landscape column in the screen's width; the status line under the header has two lines (never cut
    with dots); a setting row keeps its label whole (a value that would push it out is said shorter or cut instead).
  * The **traceroute** hops are two lines (the name over the width, the address and the latency bar under it), the
    **diagnosis** rungs too (the detail under the name); the **speed test** puts the dial over the chart, the Wi-Fi
    **channels** one band over the other, the **walk test** the reading over the chart, at every portrait size.
  * The on-screen keyboard, and with launcher v0.8.11 the handwriting band (touch only), work as in landscape: the typed
    pages keep their field above them.
* A portrait canvas smaller than 480x640 gets the notice "Net Toolbox needs a screen of at least 480x640" (a landscape one
  under 640x480 keeps its notice); `--version` says `needs a screen of at least 640x480, in portrait 480x640`.
* Built at the launcher pin v0.8.11 (`5f54d15`, the shared `LAUNCHER_REF`); the demonstration backend gains `speed=done-fast`
  (a gigabit result) for the portrait scenes.

## What changed in 0.4.2

* Built on the launcher's newer `cp0_lvgl` (commit `f35c2d6`): its buttons and rows use the shared 7 mm minimum tap target.
  The header Esc keeps its 9 mm size (it is not on the 7 mm target).
* **Pointer navigation**: with Settings > System > Pointer navigation on (off by default), a trackpoint, trackball or mouse moves
  through Net Toolbox like the arrow keys, a click is Enter and a held click is Ctrl+O.
