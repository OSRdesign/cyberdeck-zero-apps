# Net Toolbox: user guide

Back to the [app page](../README.md).

## Install

From **Settings > Apps**. By hand:

```sh
python3 tools/make_registry.py --only net-toolbox --out <a folder outside packages/>
sudo dpkg -i net-toolbox_0.5.2_arm64.deb      # remove: sudo dpkg -r net-toolbox
```

## Pages and keys

Every page is a column under the shared header (title, the on-screen Esc, the status strip), laid out by the launcher's
layout service. **Up / Down** move the highlight, **Enter** (or a tap on the highlighted row) acts, **Esc / Left** (or the
header's Esc) go one level up and stop the tool in use; at Home they end the app. A tap on a row selects it, a second tap
on the selected row acts (the launcher's CompactList rule); every action is a row, so every action is reachable by tap
and by keys.

| Page | What it shows | Actions (rows) |
|---|---|---|
| **Home** | a line with the effective interface and its address (or **No network**, amber; or the `wlan1 not found: using Automatic` note), refreshed every 2 s | **Network** (value `Automatic (wlan0)` or `wlan1`: opens the choice page), Diagnose my connection (the page starts on this row), Ping, Traceroute, DNS lookup, Port check, HTTP check, Speed test, Public IP, Whois, Wake-on-LAN, Bluetooth radar, **Local devices**, **Wi-Fi networks**, **Wi-Fi walk test**, Interfaces (sixteen rows: the list scrolls) |
| **Interfaces** | read-only, refreshed every 2 s: a heading per interface with State, IPv4, IPv6, MAC, Speed (Wi-Fi: Network, Signal `-58 dBm, Good`, Bit rate), then Network: Gateway and the DNS servers in `resolv.conf` order, the first marked | one row scrolls per key press |
| **Diagnosis** | starts by itself: the **health ladder**, six rungs (Link up, Address, Gateway, DNS, Internet, Captive portal), each a mark and a word: hollow circle *waiting*, spinning amber arc *checking...*, green disc with a check (the detail: `3 ms`, the address, the resolver), red disc with a cross, a dash *skipped*; under it the first failure in plain words or **Everything works** with the core's notes | Run again, Save log |
| **Ping** | the latency **line graph** of the last 120 packets (time on x, ms on y with an automatic scale, the **jitter band** (average plus and minus the jitter) shaded behind the line, a lost packet a red tick on the baseline and a gap, a slow one an amber dot), the **packet strip** (one cell per packet: short green *ok*, medium amber *slow*, tall red *lost*, small grey *waiting*) with its legend, and the statistics (sent, lost and loss %, min / avg / max, jitter). When ICMP sockets are not allowed a notice says why and how to fix it | Start / Stop, Target (Roller: Gateway, 1.1.1.1, 8.8.8.8, the saved targets, Type a host...), Save log, Save target |
| **DNS lookup** | the status line (response code in words, time, resolver used) and the answer rows (data, record type and TTL; the CNAME chain); Compare resolvers lists the system's, 1.1.1.1, 8.8.8.8 and 9.9.9.9 with their time and answer count, one after the other | Look up, Compare resolvers, Name (typed), Type (A, AAAA, MX, TXT, NS, PTR), Resolver (System default, Cloudflare, Google, Quad9, Type an address...), Save log |
| **Port check** | a large mark and word (**Open** green check, **Closed** red cross, **No answer** amber dash, **Unreachable** red mark, **Mixed**), the host with its address and what it means with the connect time | Run, Host (typed), Port (Roller of the presets Web 80 443, Mail, SSH, DNS, Remote desktop ... or Custom port...), Save log |
| **Traceroute** | the status line (`to example.com 93.184.215.14, round 14, 9 hops`; stopped: the verdict, `Reached in 9 hops, 43 ms` or `Did not reach the destination: no answer after hop 6`) and **the chain**: a line down the left with one node per hop, then the hop number, the name (reverse name when known, else the address; the address smaller beside it), a latency **bar** (one linear scale: the largest average on screen; a stub for a tiny one; the best-to-worst range as a lighter extension), the average in ms and a loss tag (`30 %`). The node is a shape and a colour: filled **green** circle ok; **amber** circle with a notch (1 to 20 % loss, or an average over 150 ms); **red** circle with an X (more than 20 % loss that later hops share: real loss); hollow **dotted** circle and the words `no reply` (a silent hop is normal, never red); **grey ring** and `probably rate limiting` (loss at that hop only, the later ones are clean); the destination gets a double ring and the word `reached`. Hops appear as the first round fills them and the numbers move once a second without the layout jumping. Enter or a tap on the selected hop opens its details in place (all addresses seen, last / avg / best / worst, jitter, sent / received, loss, a plain reading of the node) | a row of three large cells above the chain: Start / Stop, Target (Gateway, 1.1.1.1, 8.8.8.8, the last host typed, Type a host...), Save log; Tab, Left / Right move between the cells, Down goes into the chain, Up from the first hop comes back |
| **HTTP check** | Run, then right under it: the status **badge** (`200 OK` green check, `301 moved` amber arrow, `404 Not Found` / `500 ...` red cross, an error in plain words with the same red cross), the final URL when it differs, the **waterfall** (one bar split into DNS, Connect, TLS, Waiting, Transfer on one scale, each segment in its own tone and named below with its milliseconds, a segment above 0 ms at least 2 px wide, the total), the **certificate badge** (`expires in 83 days` green from 30 days, amber under 30, red under 7 or `expired 12 days ago`) with Subject, Issuer, Valid until, then Remote IP, HTTP version, Size, Redirects | Run / Stop (curl is ended), URL (typed), Method (GET, HEAD), Ignore certificate errors (On / Off; On shows a warning), Save log |
| **Public IP** | asks by itself on entry: Public IPv4, Public IPv6 (`none` is normal and neutral), Country, Cloudflare data centre, Local address; behind carrier-grade NAT (a local address in 100.64.0.0/10) a note says `Your provider shares one public address between customers (carrier-grade NAT): you cannot receive inbound connections` | Run again, Whois of this address (opens Whois with it and runs it), Save log |
| **Whois** | a summary of the answer (domain: Registrar, Created, Updated, Expires with the days left in words, Status, Name servers; address: Net name, Organisation, Country, Range, AS number, Abuse contact; an empty field is not shown, a value is never cut: it wraps) and under the heading Raw answer the raw lines as compact rows (cut with dots, the first 200 lines; Save log has them all) | Query (typed), Run / Stop, Save log (placed under Run so that it stays in reach) |

The three 0.3 pages are described under [The 0.3 pages](#the-03-pages), the three 0.4 pages under [The 0.4 pages](#the-04-pages).

Typed values (a host, a name, a resolver address, a port number) open a text field page: a physical keyboard types at
once; with none connected the launcher's on-screen keyboard shows (the rule of `input.state`, never summoned by hand);
Enter keeps the value, a bad one says why under the field, Esc goes back ([selection and
paste](#typed-fields-selection-and-clipboard)). The choices (target, type, resolver, port)
are Roller pages with a check on the current value. **Save log** writes the page's result (see *Files the app keeps*)
and the line at the top says where. Ping has **Stop**, not Pause: a stopped ping keeps its graph and numbers on screen.
The Traceroute, HTTP check, Public IP and Whois pages keep their rows in a list of their own (rows of any height: wrapped
values, paragraphs, the chain's hops, the badges) with the same keys and the same tap rule; Tab goes from the cells of
Traceroute to the chain and back.

Leaving a page, and leaving the app, stops its worker thread and ends its curl (Stop does the same): nothing runs in the
background (a cancel ends a probe within 50 ms). The page changes were checked for leaks (`tests/scenes/leak.scene`).

### Typed fields: selection and clipboard

From 0.5.2 every typed page has the toolkit's selection and clipboard. The fields: Ping, Port check and Traceroute
**Host**; DNS lookup **Name** and resolver **Address**; Port check custom **Port**; HTTP check **URL**; Whois **Query**;
Wake-on-LAN **Name**, **MAC** and watch **Address**. None is a password field.

| Do | With |
| --- | --- |
| Keep the value | Enter |
| Select | Shift + Left / Right / Home / End; by touch: a double tap on a word |
| Select all | Ctrl+A (a keyboard, the on-screen keyboard's Ctrl, or Ctrl then a written A in the handwriting band; the Port field's number pad has no letters); by touch: the bubble |
| Copy, Cut | Ctrl+C or Ctrl+Insert, Ctrl+X or Shift+Delete; by touch: the bubble (Copy with nothing selected takes the whole field) |
| Paste | Ctrl+V or Shift+Insert; by touch: tap in the field, tap the small handle under the caret, **Paste** |

Typing, Backspace, Delete or Paste replace the selection. A field opens with the value in use and the caret at its end:
without a selection a paste is **added to it**, so select all first to replace it. A double tap selects one word
only (`com` in `example.com`). A paste is cleaned before the field takes it, then Enter checks it as typed text:

* line breaks are dropped (two copied lines run together: `nas` and `local` become `naslocal`), a tab becomes a space;
* what does not fit is cut off without a word (Port 5 characters, MAC 40, resolver Address 64, machine Name 96,
  hosts, names, queries and the watch Address 253, URL 512);
* **Port keeps the digits only**: `host:8080` pastes as 8080, but `10.0.0.2:80` pastes as 10002, which is a valid port,
  so read the field before Enter;
* a Host field takes a name or an address only: a pasted URL is refused with the reason under the field.

Copy, Cut and Paste use the launcher's clipboard (launcher 0.10.12 or later; on an older one they do nothing), which
forgets its text after 10 minutes. Outside a typed page the app has no copy and paste.

## Portrait (PDA mode)

From 0.5.0 (`X-Portrait=480x640`) a launcher in PDA mode runs the app upright on its portrait canvas: 480x800 (the 4.3"
DSI panels of the Pi 3A+ and the Pi 4 B), 480x640 (a 3.5" panel), 800x1280 (the FZ-M1 tablet). The app decides by the
canvas shape (`h > w`, `ToolboxApp::portrait()` and `ui::portrait()`), never by a named size; the landscape sizes do not
look at it and draw as in 0.4.3. Under 480x640 in portrait the app shows the "needs 480x640" notice.

Rules for every page:

* **One column**, the landscape one: the screen's width less a side margin (up to 40 px), at most 960 px (720 px wide at
  800x1280). The header is the toolkit's: on the 480 px wide screens the narrow header (the last part of the path as the
  title), at 800x1280 the whole path. No page has two columns: at 800x1280 a second column would not show more of any page
  (the pages are lists and one chart each), and the side-by-side blocks of landscape (the speed dial beside its chart,
  the radar beside its list, the walk reading beside its chart, the two Wi-Fi bands) are one over the other in portrait,
  which gives each chart the full width.
* **The status line** under the header has **two lines**, wrapped (one in landscape): no status, saved path or error is
  cut with dots at 480 px. The scenes' check for a cut status line (`Message cut off`) measures the two lines.
* **Setting rows** of the CompactList pages (Home, Ping, DNS lookup, Port check, Interfaces) keep their label whole: a
  value that would push the label into dots is said shorter (Home's `Automatic (wlan0)` is `Automatic`; Ping's
  `Gateway 192.168.68.1` is `Gateway`, the status line has the address; DNS's `System default 192.168.1.1` is
  `System 192.168.1.1`, then the address alone) or cut with dots itself. A row whose label is the point (a DNS answer, a
  record) keeps the toolkit's rule: the label is cut, the short value stays.
* **Rows stay at least 7 mm**, every list row keeps its marker (chevron, grey information, action dot), the header's Esc
  is the toolkit's 9 mm button; text sizes are the layout service's (CAPTION 18 px at 8.5 px/mm, the traceroute's
  small face 14 px = 1.6 mm, never under the deck's caption).
* **Typed pages** (a host, a name, a query, a MAC address): the toolkit's field under the header, the on-screen keyboard
  (or the handwriting band of launcher v0.8.11 with Settings > On-screen keyboard = Handwriting + keyboard) across the
  bottom, the reason a value is refused under the field on **two lines** (one in landscape).

Page by page (480x800 and 480x640 are the same layout in a shorter screen; 800x1280 is the same layout wider unless said):

| Page | Portrait layout |
|---|---|
| **Home** | the sixteen rows (the list scrolls); the Network row says `Automatic` when `Automatic (wlan0)` would cut its label (480x640) |
| **Network** (choice) | the toolkit's Roller, as in landscape |
| **Interfaces** | the landscape list (compact rows); a value too long for the row is cut with dots, the label stays |
| **Diagnosis** | each rung is **two lines**: the name, then its detail (the address, `192.168.68.1, 3.0 ms`, `via 192.168.1.1, 12 ms`) under it over the whole width, never cut (landscape: the detail right of the name, cut with dots at 480 px); the names in the body face when the screen has the room (480x800, 800x1280), in the caption face at 480x640; the explanation has six lines when there is room (else four, then a smaller face, as in landscape) |
| **Ping** | the graph over the width, as tall as the four rows leave (about 280 px at 480x800, 110 at 480x640); the scale line says `0-300 ms` without `last 120 packets` when the half line is too narrow; the Target row says `Gateway` for the gateway when its address would cut the label |
| **DNS lookup** | the landscape list; the Resolver row says `System 192.168.1.1`, then the address alone, when the long label would cut `Resolver`; a Compare row drops the resolver's address (`System`, `Cloudflare`) when its time and answer count would not fit beside it (480x800); a long record (TXT) is cut with dots as in landscape (Save log has it) |
| **Port check** | the result badge over the rows; a long word steps down from the title size to the body size before it would be cut |
| **Traceroute** | the three cells over the chain; each hop is **stacked**: line 1 the number, the name over the width (`gw-wlan.cablecom.example`), the average in ms and the loss tag at the right; line 2 the address in the small face and the latency bar, which gets the rest of the width (about 250 px at 480 px; the bars share one scale); the note (`probably rate limiting`) on a third line, or in the address's place for a hop named by its address (`reached`); `no reply` on line 2 in the bar's place. The demonstration's nine hops are all in view at each portrait size (the scenes require seven); a hop's details open in place under it, as in landscape |
| **HTTP check** | the landscape list of rows of any height (badge, waterfall over the width, certificate); the status word (`500 Internal Server Error`) steps down from the title size to the body size before it would be cut |
| **Public IP** | the landscape list; the carrier-grade NAT note wraps; at 480x640 a row whose value does not fit beside its label puts the value under it (the list's rule) |
| **Whois** | the landscape list: the summary wraps, never cut; the raw answer's lines are cut with dots as in landscape (Save log has them all) |
| **Speed test** | always **stacked**: the dial over the throughput chart over the progress line; the chart keeps at least 30 % of the block (480x640: about 120 px under a smaller dial; landscape 720x720 keeps three lines); a dial as wide as the tablet keeps the round ends of its arc inside its box; the result card as in landscape (a gigabit result, `1180 Mbit/s  940 Mbit/s`, fits at 480 px) |
| **Wake-on-LAN** | the list of machines; a machine whose MAC and address do not fit beside its status puts the status beside the name and gives the second line the whole width |
| **A machine** | the landscape page: the wake watch (ring, word, strip of 120 seconds over the width), the rows, the note |
| **Bluetooth radar** | stacked by the landscape rule for a tall area: the radar over the device list (four devices in view at 480x800, two and a half at 480x640, seven at 800x1280; the list scrolls); the details open in place |
| **Local devices** | the two-line device rows; line 2 shows the vendor alone when the vendor and the MAC do not fit beside the tag and the round trip (the device's page has the MAC; 800x1280 shows both) |
| **A device** | the landscape page: the rows, the actions, the open ports as found |
| **Wi-Fi networks** | the network rows; the network in use puts its check and `connected` at the right of line 2, so that its name keeps line 1. **Channels**: the 2.4 and 5 GHz bands **one over the other** over the whole width with taller bars (eight lines of the small face instead of six), also at 800x1280 where landscape's rule (680 px and wider) would put them side by side |
| **A network** | the landscape list |
| **Wi-Fi walk test** | the reading **always over the chart** (the chart over the width, -40 / threshold / -90 on the y axis, the start and `now` on the x axis), also in the shorter block of a stopped walk with its summary, where landscape's ratio rule would put them side by side at 480 px |
| **Choice** and **Typed** pages | the toolkit's Roller and text field (see above) |

No page falls back to the landscape layout or runs turned: every page above has its portrait form at 480x640, 480x800 and
800x1280 (`tests/scenes/portrait*.scene`).

## What each tool sends, and to whom

| Tool | Sends | To |
|---|---|---|
| Traceroute | ICMP echo (or UDP to ports 33434 and up) with growing TTLs, one probe per hop per second; PTR questions for the names of the hops | the host you chose (Gateway, 1.1.1.1, 8.8.8.8, or the host you typed), the routers on the way, your DNS server |
| HTTP check | one `GET` or `HEAD` request through `curl` (never a shell); a TLS handshake read by `openssl s_client` only when curl refused the certificate | the address you typed, nothing else |
| Public IP | two `curl` requests (IPv4, IPv6) to `https://www.cloudflare.com/cdn-cgi/trace` | Cloudflare |
| Whois | the query over TCP 43 | `whois.iana.org`, then the registry or regional registry it names (ARIN, RIPE NCC, APNIC, LACNIC, AFRINIC, a TLD registry) and a registrar server when the registry names one, at most three referrals |
| Speed test (0.3) | HTTPS requests through `curl`: 11 small ones (latency), then about 8 s of download and 8 s of upload, **at most 150 MB each way** per run (on a 25 Mbit/s link about 25 MB each way); pings beside it, one every 0.2 s | `speed.cloudflare.com` (Cloudflare); the pings to 1.1.1.1 (Cloudflare) or to your gateway |
| Wake-on-LAN (0.3) | one 102-byte UDP datagram per destination (4 on one interface: 255.255.255.255 and the subnet's broadcast, ports 9 and 7); then, when the machine has a host to watch, one ping a second for up to 120 s | your local network (broadcast), or the broadcast address you saved; the machine's address |
| BLE scan (0.3) | nothing: the adapter listens (an active LE scan sends scan requests to the devices it hears, as any phone does) | the Bluetooth devices around |
| Local devices (0.4) | an ICMP echo and a few one-packet TCP connect probes (ports 80, 443, 22, 445, 62078, 8080) to each address of your subnet, to make the kernel learn its MAC; then a name query per device (mDNS on UDP 5353, NetBIOS on UDP 137, reverse DNS to your resolver); a port scan sends TCP connects to one device you pick | the addresses of your own private subnet (the chosen interface's /24 at most); the device you pick for the port scan |
| Wi-Fi networks (0.4) | nothing of its own: it asks NetworkManager for its scan results (`nmcli device wifi list`, every 5 s; the adapter's probe requests are NetworkManager's own scan, as any phone's) | the networks around; it never connects |
| Wi-Fi walk test (0.4) | nothing: it reads `/proc/net/wireless` and runs `iw dev <if> link` once a second | the board's own adapter |

Everything starts when you press Run or Start, except the diagnosis (0.1) and the public address, which asks when you
open its page.

## The 0.3 pages

Same frame as the others (status line, large cells or rows, Esc / Left back, a tap selects and a second tap acts), same
rule: nothing starts until you press Start, Wake now or Start on the radar, and leaving the page (Esc, Left, the header's
Esc) or the app stops the tool and its worker thread or child process first. The speed test and Wake-on-LAN pages say `(via
wlan1)` in the status line when a network other than Automatic is chosen; the radar does not use the network and says nothing.

| Page | What it shows | Actions |
|---|---|---|
| **Speed test** | the cells **Start / Stop** and **Save log**, then a note that is always there, before and after a run: `Uses up to about 150 MB each way. Start it yourself; on a phone hotspot that is mobile data.` (the number is the core's byte cap). Then **the gauge**: a 220 degree dial with ticks and six numbers, an arc in the accent blue filled up to the value, a tapered needle with a hub that eases to each new value in about 180 ms, the phase (Latency, Download, Upload) and the big value with its unit under the hub. The scale steps 10, 25, 50, 100, 250, 500, 1000 Mbit/s with the highest value seen and never comes back down during a run; the numbers cross-fade when it steps. Beside it (at 640x480, 800x480, 1024x600, 1280x720) or under it (720x720) the **throughput chart** of the phase in progress on the same scale, and a thin **progress bar** with `4 s of 8 s`. When the run ends the gauge gives way to the **result card**: Download and Upload as large values with the unit, Latency (idle) and Jitter, Latency while downloading and while uploading with the difference (`138 ms (+120 ms)`), the **bufferbloat grade** as a badge (a disc for A and B, a triangle for C, a square for D and F, with the letter) and one plain line (`A: latency stays flat under load` ... `F: latency explodes under load: heavy buffering in the router`), the server (`Cloudflare, CDG`), and the notes (no ping target, a direction that broke). Errors in plain words (no connection, the TLS connection failed, Cloudflare refused the request). Stopping ends the test within about a second and keeps what was measured | Start / Stop, Save log |
| **Wake-on-LAN** | a list: **Add a machine**, then each saved machine (name, MAC and the address to watch, and its last wake in this run: `Sent 14:02`, `Awake after 22 s`, `No answer yet`, `Not sent`, `Not woken yet`), and the note `The target must have Wake-on-LAN switched on; it usually works over Ethernet, rarely over Wi-Fi.` At most 20 machines (the row says `list full`) | Add a machine (typed pages: Name, MAC address, Watch address, the address optional), a machine opens its page |
| **A machine** | the **wake watch**: a ring with a shape and a word (hollow ring `Not sent yet`, arrow disc `Sent`, spinning arc `Waking... 37 s`, green check `Awake after 22 s`, amber dash `No answer yet`, red cross `Not sent`), the line under it (`Packet sent on wlan0, wlan1`), and a strip of 120 one-second cells (grey while waiting, green from the first answer, dark for the seconds to come; only when the machine has an address to watch) | Wake now / Stop (sends through the chosen network: every interface that is up, or the one chosen; then pings the address once a second for up to 120 s, cancellable), Name, MAC address, Watch address (each opens its typed page: a bad MAC or a name already saved is refused in plain words under the field; `aa:bb:cc:dd:ee:ff`, `aa-bb-...` and `aabbcc...` are accepted), Watch after waking (On / Off), Save log, **Delete** (the row asks `Press again to delete`; any other action disarms it) |
| **Bluetooth radar** | the status line (`Scanning, 14 devices, 37 s left`, `Stopped, 23 devices seen`, `Finished, 29 devices seen`, or the reason: `Bluetooth is switched off`, `Bluetooth is blocked by rfkill`, `No Bluetooth adapter`, `Bluetooth is not installed`, with the one-line fix such as `Turn Bluetooth on in Settings > Bluetooth`), the cells Start / Stop and Save log, the permanent line `Wi-Fi and Bluetooth share one radio: a Bluetooth keyboard may stutter while scanning.`, then **the radar** and the list of devices side by side (stacked on a tall screen like 720x720). The radar: three rings (near, medium, far: signal strength, not distance), a crosshair, a sweep line that turns once in 3 s with a faint trailing wedge (only while scanning; stopped, the radar is still), the devices as blips (the angle is a stable hash of the address, so a device keeps its place; the ring comes from the smoothed signal; the blip pulses when the sweep passes it and fades with the time since it was heard, and is gone after 20 s), the highlighted device ringed and named. The list: name or address, smoothed dBm and the class word (`-54 dBm, near`), strongest first, the highlight following the list | Start / Stop (scans at most 60 s, stops by itself), Save log, Enter or a second tap on a device opens its **details** in place (name, address and type, vendor, signal raw and smoothed, TX power, last seen, times heard); Esc or Enter closes them, the next Esc leaves the page |

What was chosen at 640x480 (the deck): the speed test puts the dial (radius about 150 px) beside the chart, the Start
cell and the note above them without scrolling; the radar is a 250 px circle with the list (four rows) at its right. At
720x720 the dial sits over a wide chart and the radar (300 px) over the list. The BLE list is a `RichList` (the same look
and keys as CompactList's compact density, with rows of two lines and a way up to the cells), the highlight is polled every
100 ms.

What the speed test sends, to whom and how much is in the table above (Cloudflare's `speed.cloudflare.com`, one HTTPS
connection at a time, at most 150 MB each way: on a 25 Mbit/s line about 25 MB each way, and on a phone hotspot that is
mobile data). The latency under load pings 1.1.1.1 (`speed_ping` in the settings: a host, `gateway` or `off`).

## The 0.4 pages

Same frame as the others (a status line, large cells or rows, Esc / Left back, a tap selects and a second tap acts), and the
same rule: leaving a page (Esc, Left, the header's Esc) or the app stops its scan and its worker thread first. The pages say
`(via wlan1)` in the status line of Local devices when a network other than Automatic is chosen; the Wi-Fi pages name the
interface they read (`on wlan0`). Nothing starts until you press **Scan** (Local devices), **Start** (the walk test) or one of the
port scan's rows; the Wi-Fi list starts when its page opens (it only asks NetworkManager for its own scan). The Local devices
scan and the port scan bind their sockets to the chosen interface (`scope.effective()`), as every other tool does.

| Page | What it shows | Actions |
|---|---|---|
| **Local devices** | the status line (`Press Scan to look for devices on your network`; `Scanning 192.168.68.0/24: 112 of 254, 9 found`; `Done: 14 devices on 192.168.68.0/24`; `Stopped: ...`; the core's refusal in plain words: `No network` with `Connect to a network first, or choose another one under Network.`), the cells **Scan / Rescan / Stop** and **Save log**, the hint `Scans only your own network. Use it on networks you own or are allowed to test.` before the first scan, then **a row per device, found as it is found and sorted by address**: line 1 the name (the address when there is none) with the address at the right, line 2 the vendor (`Private (random) address` for a random MAC, `Vendor unknown`), the MAC and the round trip (`2 ms`); the router carries a diamond and the word `router`, this device a disc and `this device` (a shape and a word). The highlight follows the device, not the row, while the list grows | Scan / Rescan (keeps the devices already known) / Stop, Save log, Enter or a tap on a device |
| **A device** | IP address, Name (and where it came from: mDNS, NetBIOS, reverse DNS), MAC address, Vendor (`Private (random) address: the vendor cannot be known`), Round trip, Role (`Router: the gateway of this network`, `This device`, `Another device`); the status line `192.168.68.1, router`; under the actions the **open ports as the scan finds them**: `Port 22  ssh  open` (open ports only), with the status `Scanning 24 of 81: 2 open`, `Done: 4 open ports among 1024`, `No open port found among the common ones`, or `Only devices on your own network can be scanned.` | **Ping this device** (opens Ping with the address as its target and starts it), **Check a port** (opens Port check with the address as Host, not started), **Scan common ports** (81 usual LAN services), **Scan ports 1-1024**, **Stop the port scan** while it runs (Esc stops it too), **Save for Wake-on-LAN** (only for a device with a MAC: adds a saved machine with the name, the MAC and the address to watch; a name already saved gets ` 2`, a MAC already saved says `Already saved as <name>`, twenty machines say `You can save up to 20 machines: delete one first.`), Save log (the devices and the port scan) |
| **Wi-Fi networks** | the status line (`11 networks on wlan0, scanned 3 s ago`; `Scanning wlan0`; `Wi-Fi is switched off`; `No Wi-Fi adapter on end0: choose wlan0 under Network`; `nmcli is missing: the scan needs NetworkManager` with the package to install), the cells **View** (Networks or Channels), **Rescan** and **Save log**. **Networks view**: a row per network sorted by signal: the name (`(hidden)` for a hidden one), the signal bars (1 to 4 bars for Weak, Fair, Good, Excellent) and `-48 dBm`, a check and `connected` on the one in use, and `ch 36, 5 GHz, WPA2` under it (amber for Open and WEP). **Channels view**: the sentence `Least crowded: channel 11 (2.4 GHz), channel 44 (5 GHz)`, the bars of the 2.4 GHz channels 1 to 13 (the height counts the neighbouring channels too, the number over a bar the networks on that channel) and of the 5 GHz channels seen plus the usual ones, the channel numbers under the bars, the busiest named (`Busiest: channel 6, 2 networks`); the two bands side by side on a wide screen (800 px and over) or one over the other; a board with no 5 GHz says so (`No 5 GHz network seen: this adapter may be 2.4 GHz only`); one small note says channels 149 to 165 are not allowed in every country | View, Rescan (a fresh scan now), Save log, Enter or a tap on a network |
| **A network** | followed by its BSSID across the scans: Status (`Connected`, `In range`, `Gone: not in the last scan`, the last values stay), Network name, BSSID, Vendor (from the OUI table; a virtual or random BSSID says it has none), Signal (`-48 dBm, Excellent`), Channel, Frequency, Band, Bit rate, Security with a one-line meaning under it (`Open: anyone near can read your traffic.`, `WPA2: encrypted, a password is needed.`) | Scan now, Save log |
| **Wi-Fi walk test** | the status line (`Press Start, then walk around`, `Walking: 01:23, weakest -78 dBm`, `... in a weak spot ...`, `Stopped: 01:23, weakest -78 dBm`), the cells **Start / Stop**, **Reset**, **Save log**, the caption `Walk slowly and keep the deck in your hand; stop at the dead spot to read the numbers.`, then **the live block**: the big reading (`-64 dBm`) with its word (Excellent, Good, Fair, Weak) and a shape (check, exclamation mark, cross), the line `Below -75 dBm: the weak zone` when it is, the network and the interface, the elapsed time; and **the chart of the last 2.5 minutes** (time on x, dBm on y; the weak threshold as a dashed amber line; the readings under it drawn amber and thicker **and** marked with small squares; a red tick at the bottom for a second without link; a tick with a diamond at the top for each access point change) with its legend. The row **Weak below -75 dBm**. When it is stopped the chart shows the whole walk and a **summary card** follows: Duration, Readings, Weakest (and when), Average, Strongest (and when), Time in the weak zone (`12 s (14 %)`), Dips under the line, Without link, Access point changes with the time and the new BSSID of each (`not known: iw is missing` without iw) | Start / Stop, Reset (forgets the walk), Save log, Weak below (Enter cycles -70, -75, -80 dBm; kept in the settings, applied at the next Start) |

What was chosen at 640x480 (the deck): the Local devices rows are two lines of the list's text size (four devices in view),
the tag sits on the second line left of the round trip so that a long name keeps its room; the Channels bars are drawn with
the count of networks over each bar and the channel numbers under it (every second number when the 5 GHz bars are narrow, the
least crowded one always); the walk page puts the reading at the left and the chart at the right (the reading over the chart on
a tall screen such as 720x720), with the caption, the legend and the `Weak below` row all in view. The long lists
are rows of the same `RichList` as the 0.3 pages (a tap selects, a second tap acts; the keys move the highlight; every action
is a row or a cell, so touch alone does it all).

Wi-Fi vendors and device vendors come from `net-toolbox-oui.tsv`, read once on first use (about 1 MB in memory), the same table
for both. Saved texts: `devices-...txt` (the devices, and on a device's page the port scan too), `wifi-...txt`,
`wifi-network-...txt`, `walktest-...txt`. The walk's threshold is the only value of these pages kept in the settings
(`walk_weak_dbm`); `wifi_rescan_ms` sets the list's interval.

## The network chooser (0.3)

A board can have several ways out: its Wi-Fi, a second Wi-Fi adapter (a USB dongle on a phone hotspot), an Ethernet
adapter on a hub. Before 0.3 every tool followed the system's default route. Home's first row, **Network**, picks the
interface the tools use; the choice page lists **Automatic (wlan0)** (the system's route, as before; the brackets
name the main interface now) and every interface but the loopback as `name  address`, or `name  not connected` for a
Wi-Fi adapter and `name  no link` for a cable that is out (listed and selectable, not hidden); the one in use is
checked. The choice is the setting `interface=` (absent = Automatic; a file of an older version reads as Automatic).

What the choice does, `scope.hpp` (`NetScope`, resolved against the interfaces every time they are read):

* **Chosen interface found**: the tools go out of it. **Not found** (adapter unplugged): the scope falls back to
  Automatic, Home says `wlan1 not found: using Automatic (wlan0: ...)` in amber, the setting is kept, and the adapter
  plugged in again is used again. Never an error.
* **Sockets**: `SO_BINDTODEVICE` with the interface name, one helper in `sock.hpp` (`bind_to_device`), no root on a
  kernel 5.7 or later (the boards run 6.18; on a Pi 3A+ an ICMP datagram socket and a TCP connect bound to `wlan0` go
  out of `wlan0`, and a name that does not exist fails with `ENODEV`, shown as "network interface not found"). It
  covers the ICMP echo (ping, the speed test's latency, the wake watch), the traceroute probes and their reverse-name
  socket, DNS over UDP and over TCP, the TCP port check, whois and the captive-portal HTTP of the diagnosis. The choice
  is process-wide state (`set_active_interface`), set by the UI, so no tool needs a parameter.
* **curl**: `--interface <name>` is added in the one place that starts a command (`spawn_child`, and the UI's flow
  driver), to `curl` only, with the name checked (`[A-Za-z0-9_.:-]`, 1 to 15 bytes, no leading `-`, not an address); the
  argv stays an array. It covers the HTTP check, the public address and the speed test.
* **DNS**: the system's resolver may not be reachable over the chosen interface (resolv.conf holds the servers of the
  main network). With a chosen interface the "System default" resolver is that interface's own: first the servers
  NetworkManager knows (`nmcli -g IP4.DNS,IP6.DNS device show <if>`, through the command runner, read again after 20 s),
  else the interface's gateway, else (nothing known) the system's list. The resolver label says which: `wlan1's DNS
  172.20.10.1`, `wlan1's gateway 172.20.10.1`, `System default (not wlan1's) 192.168.1.1`. A resolver you type or pick
  (Cloudflare ...) is used as it is, over the chosen interface.
* **Gateway**: the default route through that interface (`/proc/net/route` has one per interface; the metric picks the
  system's), used by the diagnosis and by the "Gateway" targets of ping, traceroute and the rest.
* **Diagnosis**: the six steps check that interface: Link up (a Wi-Fi adapter that is not connected, a cable that is out,
  an adapter that is gone), its address, its gateway, DNS through its servers, the internet and the portal through
  bound sockets; the explanations name it ("wlan1 is not connected ...", "The gateway of wlan1 (172.20.10.1) does not
  answer ..."). Automatic is the 0.2 behaviour, word for word.
* **Wake-on-LAN** is per interface by nature: each magic packet is planned for one interface and now also bound to it
  (`SO_BINDTODEVICE`; an older kernel's refusal is ignored, the source address still steers it).
* **Pages**: the status line of every tool that sends traffic ends with `(via wlan1)` when a network is chosen (the
  words of the page give way to it on a narrow screen, cut at a space with `...`); the Interfaces page marks the heading
  `WLAN1 (IN USE)` and the main one `(DEFAULT ROUTE)` (only when there is more than one interface); the Wi-Fi
  details (Network, Signal, Bit rate) come for **every** connected wireless interface, asked from `iw` one at a time
  (all of them when the page opens, then one per 2 s refresh in turn, 1.5 s timeout, never two at once); a Wi-Fi
  interface that is not connected says so and has none of those rows.
* **The next pages** (speed gauge, Wake-on-LAN, BLE radar) ask `ToolboxApp::scope()` (`iface`, `effective()`,
  `note()`) and `dns_servers()`; the sockets and curl follow by themselves.

Limits: `openssl s_client` (the certificate read when curl refuses a certificate) has no interface option and is not
bound; curl's own name lookup uses the system resolver (the connection itself goes out of the chosen interface); the
nmcli answer needs NetworkManager (the boards have it); an Ethernet adapter's name is any (`eth0`, `end0`, `enx<mac>`)
and the long ones are cut with dots in the choice list on the smallest screen; Bluetooth is not an interface and is
not affected; a fixture board (`NET_TOOLBOX_FIXTURE`) never binds anything.

## Requirements

* A screen of at least **640x480** (`X-MinSize=640x480`; under it the app says so and closes on any key) and a
  CyberdeckZero Launcher with full-screen app support (contract 1). In PDA mode (portrait) a canvas of at least
  **480x640** (`X-Portrait=480x640`; tested in the harness at 480x800, 480x640 and 800x1280); a launcher before v0.8.8
  never gives a portrait canvas, and the handwriting band in the typed pages needs launcher v0.8.11.
* Built against launcher `a19b03ee`; Copy, Cut and Paste in the typed pages need a launcher with the clipboard
  (0.10.12 or later).
* Ping needs unprivileged ICMP sockets (`net.ipv4.ping_group_range` covering the user's group; the default on
  Raspberry Pi OS). Without them ping says so with the fix, and the diagnosis uses TCP connections instead.
* `iw` (package `iw`) for the Wi-Fi network name and bit rate; optional.
* `depends` = the template's `libfreetype6, libinput10, libxkbcommon0`, from 0.2 `curl, ca-certificates` (the
  HTTP check and the public address) and, from 0.4, `network-manager` (Wi-Fi networks and the walk test read its scan
  results with `nmcli`); all are installed with the app; no root. The `openssl` program (installed on both boards) reads the dates of a
  certificate curl refused; without it that certificate shows no dates.
* From 0.3: the speed test uses `curl` too (already in `depends`); the BLE scan needs BlueZ's `bluetoothctl` (package
  `bluez`, installed on Raspberry Pi OS) and a running `bluetoothd`; it stays optional (not in `depends`): without it
  the scan says so. Wake-on-LAN needs nothing more (its wake watch uses the ping socket, as ping).
* Network: the tests talk to the hosts you name; the diagnosis contacts your gateway, your DNS servers, 1.1.1.1
  (Cloudflare), 8.8.8.8 (Google) and `connectivitycheck.gstatic.com` (Google), only when you start it. From 0.2: the
  public address asks `www.cloudflare.com` (Cloudflare), whois asks `whois.iana.org` and the servers it names, only
  when you start them. From 0.3: the speed test talks to `speed.cloudflare.com` (Cloudflare) and pings 1.1.1.1 or
  your gateway, only when you start it.
* **x86-64 PCs:** an amd64 package, `net-toolbox_0.5.2_amd64.deb`, is in the amd64 registry
  ([amd64](../../../docs/HOSTING.md#amd64-x86-64-pcs)) for a PC running the launcher. It has had no board test on a PC yet.

## Files the app keeps

| Path | What |
|---|---|
| `${XDG_CONFIG_HOME:-~/.config}/cyberdeckzero/net-toolbox.conf` | saved ping targets, the saved Wake-on-LAN machines (0.3, at most 20) and the last values of each tool (`key=value`); written through a temporary file and a rename. Delete it to reset. `NET_TOOLBOX_CONFIG` names another file |
| `~/net-logs/<tool>-<YYYYmmdd-HHMMSS>.txt` | a result you saved (only when you ask). `NET_TOOLBOX_LOG_DIR` names another folder |

Logs go to stderr with the tag `[net-toolbox]` (the launcher's journal).

## Known limits

* **Board tests**: the tools are unit-tested on fixtures and on loopback and the pages on headless scenes; the pages of
  0.1 and 0.2 ran on the deck and the Pi 3A+ (those captures are no longer in `screenshots/`: they showed a private network), those of 0.3 as below; the full board protocol
  (`tests/BOARD-TESTS.md`) is still to be run.
* 0.4: the Local devices, Wi-Fi networks and Wi-Fi walk test pages have only run in the headless scenes; the board steps
  B16 to B19 are still to be run. A host that answers neither ICMP, a TCP SYN nor ARP is not listed; the Wi-Fi list is
  NetworkManager's (its signal is a percentage turned back into dBm, up to about 30 s old); the walk test needs a Wi-Fi link
  and, for the access point changes, `iw`. Leaving a device's page stops its port scan; leaving Local devices or Wi-Fi networks
  stops their scans (the results are not kept).
* 0.3: the network chooser is unit-tested and shown in headless scenes; the dongle (wlan1) and an Ethernet
  adapter on a hub are still to be tried on a board (`tests/BOARD-TESTS.md`, B11 and B12).
* 0.3: the speed test and the Bluetooth radar pages ran on the deck and the Pi 3A+ (speed test about 19 to 115 Mbit/s
  down on the two boards' Wi-Fi, grade B; the radar heard 17 to 23 devices); the Wake-on-LAN page ran in the headless scenes
  only (B14 is still to be run). The last wake status of a machine is kept while the app runs, not in the settings file. A
  BLE scan is never started on the deck during tests without the owner's say (the Bluetooth keyboard shares the radio).
* 0.5.0, portrait (PDA mode): the layouts ran in the headless harness only (`portrait*.scene`); touch under rotation, the
  tablet and the handwriting band on a board are the steps of section P of `tests/BOARD-TESTS.md`. The raw whois lines and
  a long DNS record are cut with dots there as in landscape (Save log has them whole).
* Ping has Start and Stop, no Pause: Start begins a new series.
* IPv4 first: the gateway is the IPv4 default route; an IPv6-only network is not diagnosed yet.
* Names ending in `.local` (mDNS) are not resolved; use the address.
* The real ICMP path was tested on the build PC only inside a network namespace that allows ping (the PC itself
  does not); on the boards it is still to be run.
