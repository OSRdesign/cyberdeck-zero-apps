# Net Toolbox: development notes

Back to the [app page](../README.md).

## Background

Net Toolbox gathers the tools you reach for when a network misbehaves: a step-by-step **diagnosis** ("why is my
internet broken?") in plain words, **ping** with loss and jitter, a **DNS lookup** with a resolver you choose, a TCP
**port check**, the **interfaces** of the board and, from 0.2, a **traceroute** drawn as a chain of hops, an **HTTP check**
with a timing waterfall and the certificate's days left, your **public IP** and **whois**. It is a full-screen touch app made for the deck's small screen
(Pi Zero 2 W, 640x480) and meant to work the same on the Pi 3A+, the Pi 5 and the CM5. From 0.4 it also **replaces
[LAN Scan](../../lanscan/README.md) and [Wi-Fi Survey](../../wifi-survey/README.md)**: **Local devices** (the devices on your network
and the open ports of one of them), **Wi-Fi networks** (the networks around, their channels and the least crowded one) and a
**Wi-Fi walk test** (the signal against time while you walk with the board). LAN Scan and Wi-Fi Survey were unpublished
from the Store on 2026-11-02 (marked draft in the registry). Nothing leaves the board until you start a test (the Wi-Fi list is read by NetworkManager's own scan as soon as its
page opens, as the diagnosis and the public address start when you open them).

Kind: a native `cp0_lvgl` app (kind A of the [guidelines](../../../docs/APP-GUIDELINES.md)), because it has its own
pages, live results and must be complete by touch and by keys; the usual command-line tools (`dig`, `traceroute`)
are not installed on the boards, and their output does not fit the small screen.

The plan and the measured facts behind it are in the launcher's report 027 (`docs/dev/reports/027-net-toolbox.md`).

## Tools in 0.1

* **Diagnosis**: six steps in order, stopping at the first failure (the steps after it are *skipped*):
  * *Link up*: an interface other than `lo` is up with a link (the default route's first);
  * *Address*: it has an IPv4 address that is not self-assigned (169.254.x.x);
  * *Gateway*: the default gateway answers ping (three tries). A router that ignores ping but answers on TCP 53, 80
    or 443 (even with a refusal) passes too, with a note;
  * *DNS*: `example.com` resolves through the resolver in use: the system's servers in the order of
    `/etc/resolv.conf` (the next one is asked when one is silent, as the C library does), or the one you chose. The
    result names the resolver that answered (`resolv.conf` may list a server other than the gateway first). When no server answers, one ping to 1.1.1.1 tells "DNS down" from "internet down";
  * *Internet*: 1.1.1.1, then 8.8.8.8 answer ping; when ping is not allowed or is blocked, a TCP connection to their
    port 443 counts (with a note);
  * *Captive portal*: a plain HTTP request for `http://connectivitycheck.gstatic.com/generate_204`; the answer 204
    means no portal, anything else means the network shows its own page (a sign-in page is suspected).

  Each step has a state (pending, running, pass, fail, skipped) and a short detail (*192.168.68.1, 3 ms*); the failed
  one comes with an explanation and what to do (*The gateway answers but DNS does not (192.168.1.1 timed out). Try
  another resolver, for example 1.1.1.1, in DNS lookup.*).
* **Ping**: to a name or an address (a name is resolved by the app's own DNS client, IPv4 first; an address is used
  as typed). Interval, timeout and count (0 = until stopped). Each packet is *ok*, *slow* (longer than 100 ms and
  than 3 times the average of the replies before it) or *lost* (no reply within the timeout; a send error counts as
  lost); the last 120 packets are kept for the strip and the graph. Sent, received, loss (lost / (received + lost):
  a packet still waiting is not lost yet), min / avg / max and the jitter (the mean difference between successive
  round trips). No root: an unprivileged ICMP socket (IPv4 and IPv6).
* **DNS lookup**: A, AAAA, MX, TXT, NS, PTR (from an address: type `1.1.1.1`) and CNAME, through the system's
  resolver (the first of `resolv.conf`), a typed address, or 1.1.1.1 (Cloudflare), 8.8.8.8 (Google), 9.9.9.9
  (Quad9). The answer rows (name, type, TTL, data), the CNAME chain, the time, the resolver and its response code
  in words (*NXDOMAIN, no such name*). A compare mode asks several resolvers one after the other and times each.
* **Port check**: one port or a preset (Web 80 443, Mail 25 465 587 993, SSH 22, DNS 53, Remote desktop 3389, VNC
  5900, File sharing 445, MQTT 1883, Printer 631 9100, HTTP alt 8080 8443) of a host: *open*, *closed* (the host
  refused: it is there, nothing listens), *filtered* (no answer within the timeout), *unreachable* (the network says
  so), with the connect time. Nothing is sent on an open port: the connection is closed at once.
* **Interfaces**: each adapter with its state, IPv4 and IPv6 addresses, MAC, MTU, speed (wired), the Wi-Fi signal
  (`/proc/net/wireless`) and, from `iw`, the network name and bit rate; the default gateway, the DNS servers and the
  search domains.
* **Save**: every result can be written as text to `~/net-logs/<tool>-<YYYYmmdd-HHMMSS>.txt`.

## How it works

* Each running tool has **one worker thread** (256 kB stack) that waits with `poll()` in slices of at most 50 ms, so
  a cancel (Esc, a new start) ends it within that time; no thread pool, no detached threads. The thread publishes
  immutable snapshots under a mutex; the screen looks at a sequence number on a timer and never waits for the
  network (as System Monitor's sampler).
* **Ping** uses `socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP)` (and ICMPv6), which Linux allows to the groups in
  `net.ipv4.ping_group_range` (Raspberry Pi OS: everyone). The app checks at start whether the socket opens and,
  when not, says why and how to fix it.
* **DNS** is the app's own client (UDP with EDNS0, the query sent again after each try's timeout, TCP when the
  answer is truncated, once more without EDNS for an old server), not `getaddrinfo`, which cannot be cancelled,
  hides which server answered and cannot be pointed at another resolver. The parser bounds every read: compression
  pointers must point backwards (at most 32), names are at most 255 bytes, record counts must fit the packet, and a
  record whose data does not match its type is kept as *(malformed, N bytes)*. Names for ping and port check look in
  `/etc/hosts` first (`localhost`, the board's own name), then ask A, then AAAA.
* **Port check** and the captive-portal request are non-blocking TCP connections with a timeout; the HTTP request is
  hand-written (one `GET` with `Connection: close`; only the status line and the headers are read).
* **Interfaces**: `/sys/class/net/<if>/` (flags, operstate, carrier, address, MTU, speed), `getifaddrs` for the
  addresses, `/proc/net/route`, `/etc/resolv.conf`, `/proc/net/wireless`; `/usr/sbin/iw dev <if> link` (full path:
  `/usr/sbin` is not in every PATH) through the shared `async_run` with a 1.5 s timeout, optional.

## 0.2.0: the new tools' core

The core (`src/core/`, no LVGL) of four more tools; their pages are described above (the screen code is in `src/ui/`:
`rich_list.*` the list of rows of any height and the action cells, `chain.*` the hop rows, the badge, the waterfall and
the certificate block, `flow_runner.*` the curl tools on the shared `async_run`, `view_model_02.cpp` the words). Same rules as 0.1: one worker thread per
running tool (256 kB stack), every wait a `poll()` slice of at most 50 ms (a stop ends a tool within that time),
immutable snapshots under a mutex that the screen polls, nothing on the network until you start a tool.

* **Traceroute / MTR** (`traceroute`): the app's own, no root, no `traceroute` or `mtr` program (neither is installed).
  One socket for the whole run: an unprivileged ICMP echo socket (`SOCK_DGRAM`, `IPPROTO_ICMP`, allowed by
  `net.ipv4.ping_group_range` as for ping) and, when that socket is not allowed, UDP datagrams to ports 33434 and up
  (the snapshot says which, and why). Each probe leaves with its own TTL (`IP_TTL`, `IPV6_UNICAST_HOPS`); the answers
  come back on the socket's error queue (`IP_RECVERR` / `IPV6_RECVERR`, `MSG_ERRQUEUE`): *time exceeded* names the
  router of that hop, an echo reply (ICMP) or *port unreachable* from the destination (UDP) ends the path, an
  *unreachable* from a router ends it there with its words (*host unreachable*, *communication prohibited*, ...).
  It runs in **rounds** like mtr: a round probes every hop up to the destination (every hop up to the maximum while
  the destination is not known), a few ms apart, all in flight together and waited for in one `poll()` loop, so a
  round lasts about one probe timeout. Per hop and across the rounds: sent, received, lost (no answer within the
  timeout), loss %, last, average, best, worst, jitter (as ping: the mean difference of successive round trips), the
  addresses that answered (most frequent first, four kept; *several addresses* when the path is balanced) and their
  reverse names. A hop that never answers is a **silent hop**, not an error. **Rate limiting**: a hop with loss when
  every later hop that answers has none is flagged `loss_only_here` (*likely ICMP rate limiting, not a real problem*).
  The list stops at the destination; when it never answers, every hop up to the maximum is probed and a summary
  stops at the last hop that answered. Settings: maximum hops (30), round interval (1 s), rounds (0 = until
  stopped), probe timeout (1.5 s). The destination: an address, `/etc/hosts`, or the app's DNS client (IPv4 first,
  IPv6 when the name has only AAAA records or for an IPv6 address). **Reverse names** use the DNS client's packet code
  in a non-blocking form on the same thread: one UDP socket to the resolver, a PTR query when an address first
  answers, at most 4 waiting, 1.5 s each (one try), at most 64 addresses (the cache): the probing never waits for a
  name.
* **HTTP check** (`httpcheck`): the system's `curl` (8.14.1 on the boards), as an argv, never through a shell:
  `curl -sS -v -o /dev/null -g --proto =http,https --proto-redir =http,https -m 15 --connect-timeout 8
  --max-redirs 5 [-L] [-I] [-k] -w '%{json}\n' --url <address>`. `-k` (ignore certificate errors) only when you turn
  it on; `-I` asks with HEAD instead of GET; `--proto` keeps curl, and every redirect, to http and https; `-g` turns
  off curl's `{}` / `[]` URL patterns; `-v` only serves to tell a refused connection from no route (curl 8.14 says
  *Could not connect to server* for both). The address: a host, `host:port`, `http://...` or `https://...` (https when
  no scheme is typed); refused: blanks, control characters, quotes, `;`, `` ` ``, `$`, `\`, `<`, `>`, a leading `-`,
  another scheme, a user name or password, a bad host or port, more than 2048 characters. curl's `%{json}` report
  gives the status (with its reason: *404 Not Found*), the final address and the redirect count, the HTTP version, the
  server's address, the size, and the timings, shown as stages: DNS (namelookup), connect (connect - namelookup), TLS
  (appconnect - connect), wait / first byte (starttransfer - pretransfer), transfer (total - starttransfer); with
  redirects curl adds the requests together. **The certificate**: for a connection curl verified, its report carries
  the chain (`certs`: subject, issuer, start and expire dates of the server's certificate). When curl refuses the
  certificate (exit 60: expired, self-signed, unknown issuer, not yet valid) its report has none; the app then runs
  `openssl s_client -connect <host>:<port> -servername <host>` (stdin empty, so it ends after the handshake; no
  `-servername` for an address) and reads the server's certificate from its *Certificate chain* lines (`s:`, `i:`,
  `v:NotBefore: ...; NotAfter: ...`), without judging it. Checked on the deck on 2026-10-15 (curl 8.14.1 with
  OpenSSL 3.5.7; also OpenSSL 3.0.13 on the build PC): curl alone gives the dates of a good certificate but not of a
  refused one, and `openssl s_client` alone gives them without a pipe to `openssl x509`. The days left use the board's
  clock (a wrong clock shows as *not yet valid* or *expired*). Errors in plain words from curl's exit code and
  message: the name cannot be found, refused, no route, timed out (no answer to the connection, or too slow),
  certificate expired / not yet valid / name mismatch / self-signed / untrusted issuer, TLS failed, too many
  redirects, empty reply, connection cut, not HTTP, curl not installed. With `-k` the page is shown and a note says
  what was ignored. The core builds the commands and reads their output; who runs them is injectable (`cmdrun`): the
  pages will use the shared `async_run` (as `iw`), the sessions and the tests the core's own runner (posix_spawn,
  stdout and stderr in one pipe, stdin `/dev/null`, `LC_ALL=C`, its own process group: a timeout or a stop ends the
  whole group, SIGTERM then SIGKILL after 0.5 s).
* **Public address** (`publicip`): `curl -4 -sS -m 8 --proto =https https://www.cloudflare.com/cdn-cgi/trace`, then
  the same with `-6`. Cloudflare answers `key=value` lines: the address (`ip`), the country (`loc`, two letters) and
  the Cloudflare site that answered (`colo`, an airport code). An IPv6 request that fails is reported as *no IPv6*,
  the usual case at home, not as an error. `ip_class()` tells public, private, carrier-grade NAT (100.64.0.0/10),
  loopback, link-local or reserved; `nat_kind()` compares the board's address with the public one: the same (the
  board has the public address), behind a router (NAT), or behind carrier-grade NAT (the board's address is in
  100.64.0.0/10: the provider shares one public address).
* **Whois** (`whois`): the app's own TCP port 43 client. The query (a domain, an IPv4 or an IPv6 address) goes to
  `whois.iana.org`, whose `refer:` (or `whois:`) line names the registry: the TLD's server for a domain, the regional
  registry for an address (ARIN, RIPE NCC, APNIC, LACNIC, AFRINIC); that answer may name another server
  (`Registrar WHOIS Server:`, ARIN's `ReferralServer:`), asked in turn: at most 3 referrals, never the same server
  twice for the same query, 64 kB per answer, 10 s in all. `whois.arin.net` gets `n + <address>`, the others the
  query as typed; a registry that finds no `www.example.com` is asked for `example.com` (at most twice). The result
  keeps the raw answers (control characters dropped, bytes that are not UTF-8 shown as `?`, 300 bytes per line, 400
  lines in all) and a summary of the most specific answer (IANA's own only when no other came): for a domain the
  registrar, created, updated, expires, status codes and name servers; for an address the network name, holder,
  country, range, AS number and abuse contact. A field the answers do not give stays empty.
* **Saved results** (`netlog`): `format_trace`, `format_httpcheck`, `format_publicip`, `format_whois`, same text style
  as 0.1. **Settings**: `trace_target`, `http_url`, `http_insecure` (0 by default), `whois_query` in the same file;
  a 0.1 file reads with their defaults.

Limits of the 0.2 core: the real ICMP trace, routers that limit their ICMP answers, and the whois servers were
exercised from the build PC (WSL, UDP probes through its NAT; whois over the internet) but not yet on a board; curl's
`certs` of a redirect chain describe the last server only; a hop that answers from more than four addresses keeps
the others as a count; reverse names come from the resolver in `resolv.conf` (or the one chosen), over UDP only.

## 0.3.0: the new tools' core

The core (`src/core/`, no LVGL) of three more tools; their pages are not written yet. Same rules as before: one worker
thread per running tool (256 kB stack), every wait a `poll()` slice of at most 50 ms, immutable snapshots under a mutex
that the screen polls, nothing leaves the board until you start a tool. The methods were chosen on the deck and the Pi
3A+ on 2026-10-15 (the measures are below).

* **The stream runner** (`cmdrun`: `StreamRunner`, `DirectStreamRunner`): the speed test and the BLE scan run a program
  whose output is a stream, which the shared `async_run` cannot carry (it hands lines to the screen's thread). The
  runner (posix_spawn, no shell, its own process group, `LC_ALL=C`, as the 0.2 runner) counts and drops curl's body on
  stdout (it is never kept: the memory stays flat), reads stderr (or stdout and stderr together) as lines, and feeds
  stdin with zero bytes (an upload) or text (bluetoothctl's commands). The tool sees each line and a tick after each
  wake-up and can send more text, close stdin or stop the program. A stop, a cancel or the timeout first writes a
  farewell to stdin (bluetoothctl: `scan off`, `quit`) and waits its grace, then SIGTERM, then SIGKILL, to the whole
  group. Writing to a program that is gone gives EPIPE, never SIGPIPE.
* **Speed test** (`speedtest`): Cloudflare's open speed endpoints, no account, through `curl` (8.14.1 on the boards):
  * *Latency*: one curl, 11 requests of `https://speed.cloudflare.com/__down?bytes=0` on one kept-alive connection. The
    first sets the connection up (its DNS, TCP and TLS time is shown as *connection setup*), the 10 others give round
    trips: first byte minus request sent, less the server's own time from its `Server-Timing` header (Cloudflare's
    worker takes 20 to 35 ms). Median and jitter (as ping). Beside it, 10 pings of the ping target (the idle latency).
  * *Download*: one curl asks for `__down?bytes=N` several times on the same connection (50 MB each; the server refuses
    100 000 000 bytes and more), the sizes adding up to the cap (150 MB): the body is counted and dropped. It stops 8 s
    after the first byte, or when every byte came (*capped*).
  * *Upload*: one curl, `-X POST -T -` (chunked) with `Expect:` off: the runner writes zero bytes on its stdin, at most
    the cap; 8 s after curl took the first byte, stdin is closed, curl ends the body and reads the answer, whose
    `cf-meta-upload-bytes` header says what the server received. If the answer does not come within 6 s, curl is
    stopped and the speed is what it sent (with a note).
  * *Figures*: a sample every 0.5 s (the live figure and the chart, Mbit/s = bytes x 8 / seconds / 10^6); the result
    leaves out the first second (TCP's slow start): (bytes at the end - bytes at 1 s) / (time between); a phase shorter
    than 2 s is taken whole. An upload is measured as the bytes handed to curl at both ends, so what waits in the
    buffers drops out of the difference.
  * *Latency under load and bufferbloat*: the ping module pings the target (1.1.1.1, or your gateway, or none:
    setting `speed_ping`) every 0.2 s from the first byte of each direction to its end. The increase is the loaded
    median minus the idle median: **A** under 30 ms, **B** under 60 ms, **C** under 200 ms, **D** under 400 ms, **F**
    from 400 ms (the steps of the Waveform bufferbloat test, without its A+); every ping lost under load is an F with
    that said. The grade shown is the worse direction. Without ping (not allowed, no target) the speeds are measured,
    the grade is not.
  * *Server*: the Cloudflare site that answered (an airport code, `colo`).
  * *Errors in plain words*: no curl, no DNS, no connection, TLS failed, the certificate refused (*is the board's clock
    right?*), HTTP 403 / 429 (*too many tests: wait a minute*) / 5xx, the connection broke (measured over what came when
    it lasted at least 1 s), too slow. curl's own message is kept for the log.
  * *Why this way*: on the deck one connection gave 22 to 27 Mbit/s down and two at once 24 Mbit/s together; on the Pi
    3A+ (5 GHz) one gave 110 to 113 Mbit/s and two 107: one connection fills the link. The CPUs have no AES
    instructions (openssl speed: AES-256-GCM 22.6 MB/s on the deck, 30 MB/s on the 3A+; ChaCha20-Poly1305 162 and 233
    MB/s), and curl at full speed took 21 % of a core with AES-256-GCM against 11 % with ChaCha20 on the deck, so
    ChaCha20-Poly1305 is asked first (`--tls13-ciphers`, AES kept as a fallback); HTTP/1.1 (`--http1.1`). Upload: 32
    to 36 Mbit/s on the deck, about 106 Mbit/s on the 3A+; curl's own memory while uploading from stdin stayed at 15
    MB (a separate process), the app's does not grow.
* **Wake-on-LAN** (`wol`): the magic packet (6 bytes 0xFF, then the MAC address 16 times: 102 bytes) in a UDP datagram
  with `SO_BROADCAST`, no root. MAC addresses as `aa:bb:cc:dd:ee:ff`, `aa-bb-cc-dd-ee-ff` or `aabbccddeeff`; refused
  with words: other forms, a character that is not hex, the all-zero, the broadcast and multicast addresses. Where it
  goes: on each interface that is up with an IPv4 address (or the one chosen, setting `wol_iface`), to
  255.255.255.255 and to the subnet's directed broadcast (192.168.3.255 for 192.168.0.10/22), on port 9 and also
  7 (or the machine's own port); the socket is bound to the interface's address, which makes Linux send the broadcast
  out of that interface. A machine with a saved broadcast address (another subnet's) gets its packets there instead,
  routed by the system. The result: packets sent and errors, each in words. **Wake watch** (setting `wol_watch`):
  when the machine has a host to watch, it is pinged once a second for up to 120 s: *answers after 23 s*, *no answer
  yet (41 s)*, *no answer after 120 s*; an answer to the very first ping means it was probably awake already. Up to
  20 saved machines (name, MAC, host to watch, broadcast address, port).
  **Wake-on-LAN works only when the machine is set up for it** (in its BIOS or UEFI and in its network card's
  settings), usually over **wired Ethernet**; machines on **Wi-Fi rarely wake up**. A machine that is fully off (not
  asleep) may need its power supply on (some lose Wake-on-LAN after a power cut).
* **BLE scan** (`ble`), the data of the radar: BlueZ's `bluetoothctl` (5.82 on the boards), run by the stream runner
  with `menu scan`, `duplicate-data on`, `transport le`, `back`, `scan on` written on its stdin. With duplicate data on,
  BlueZ reports every advertisement it hears: one `[CHG] Device <addr> RSSI: 0xffffffb8 (-72)` line each time (busy
  devices several a second, others about once a second or less, as often as they advertise). On the Pi 3A+, 8 s gave
  about 200 RSSI lines from about 20 devices. Each new device gets one `info <addr>`, whose answer gives its address
  type (public or random). Why not another way: a plain `bluetoothctl --timeout 10 scan on` gave no RSSI line at all;
  a discovery started with `busctl call` ends with the call (BlueZ ties a discovery to the D-Bus client that started
  it: `Discovering: no` one second later); a D-Bus client inside the app (sd-bus) would need libsystemd in the shared
  build. The table: address, address type, name (or an alias that is not just the address), RSSI raw and smoothed
  (exponential, 0.3), the time of the last reading, TX power, the company of the manufacturer data (a short table of
  common Bluetooth SIG ids: Apple, Microsoft, Samsung, Google, Espressif, Nordic ...; else *company 0x1234*; the app
  ships no OUI table and random addresses have none), first and last seen. A device unheard for 20 s leaves the live
  list; *seen* counts every device heard in the run. **Distance**: near from -60 dBm, medium from -80 dBm, far below,
  from the smoothed RSSI only: a rough guess, not metres. Before scanning, plain words instead of a failure: no
  adapter, Bluetooth blocked by rfkill (soft or hard), BlueZ missing (no `bluetoothctl`), bluetoothd not running,
  the adapter powered off. A scan lasts 60 s at most (setting `ble_seconds`, 5 to 60); run it again to go on. **It
  always turns discovery off**: at the end of the time (`scan off`, `quit`), on Stop, when the page or the app goes,
  when BlueZ refuses, on the runner's timeout (the farewell, then SIGTERM and SIGKILL); BlueZ also ends the discovery
  of a client that goes away (on the Pi 3A+, `Discovering: no` 0.5 s after a SIGKILL of bluetoothctl in the middle of
  a scan). **Wi-Fi and Bluetooth share one radio chip**: a Bluetooth keyboard or mouse may hiccup while the scan runs
  (the snapshot carries that warning for the page).
* **Saved results** (`netlog`): `format_speedtest`, `format_wol`, `format_ble`, same text style. **Settings**: `wol=`
  lines (the saved machines), `wol_iface`, `wol_watch`, `speed_ping`, `ble_seconds`; a 0.2 file reads with their
  defaults and 0.2 ignores them.

Limits of the 0.3 core: the speed test measures one connection to the nearest Cloudflare site, not your line's
contract; on a link faster than about 150 Mbit/s the 150 MB cap ends a direction before 8 s (the Pi 5 on gigabit:
about 1.2 s; the result is then the whole transfer); the speed itself costs data (up to 300 MB a run). Phones and
watches change their random Bluetooth address every few minutes (privacy), so one phone can show as several devices
over a long session; devices that do not advertise (a connected keyboard) are not seen. bluetoothctl's output format
is BlueZ 5.82's (5.6x lines such as `RSSI: -72` are read too). Measured on the boards with the shell (curl,
bluetoothctl); the app's own sessions were exercised on the build PC (the real speed test against Cloudflare, a fake
bluetoothctl) but not yet on a board.

## Local devices (0.4): the core

The core (`src/core/`, no LVGL) of a LAN scanner, folding in what [LAN Scan](../../lanscan/README.md) did, written in Net
Toolbox's style: one worker thread per running tool (256 kB stack), every wait a `poll()` slice of at most 50 ms (a
stop ends it within that time), immutable snapshots under a mutex that the screen polls, nothing on the network until
you start it, no root. Its pages ([The 0.4 pages](USER-GUIDE.md#the-04-pages)) are made from the snapshots below.

* **The network** (`subnet`): the subnet to scan is the chosen interface's own IPv4 address and mask (the 0.3
  interface chooser, `scope.hpp`; `scan_range_of(NetState, iface)`). `ScanRange` is the first and last usable host of
  that range in host byte order. The range is **capped at a /24** (254 hosts): a wider mask (a /16, a /22) is narrowed
  to the /24 around the address; a /25 to /30 keeps its own hosts; **/31 and /32** have none and refuse. The scan is
  **refused with plain words** (`ScanRange::problem`, shown as a `Failed` state like the other tools) when the address
  is not private (RFC 1918: 10/8, 172.16/12, 192.168/16, or link-local 169.254/16) — a public address is never swept —
  or when the interface has **no IPv4 address** ("No network").
* **Discovery** (`devices`, `DevicesSession`, `run_devices`): the subnet is swept with unprivileged **ICMP echo** (the
  same datagram socket as ping, no root) and a few **non-blocking TCP connect probes** (ports 80, 443, 22, 445, 62078,
  8080), which makes the kernel **ARP-resolve** every live host; `/proc/net/arp` then gives the MAC of the hosts that
  are there (**complete entries only**, flag `0x2`; incomplete entries, other interfaces and the all-zero MAC are
  dropped — `arp_neighbours`). The ICMP round trip is recorded when a host answers a ping. Bounded: the probe sockets
  are capped (about 64 TCP in flight), every wait is a poll slice, and the whole run has a total budget (a /24 in about
  10 s on the Zero 2 W). Everything is bound to the chosen interface (`SO_BINDTODEVICE`). This device and the default
  gateway (`ip route` / `/proc/net/route` as the other tools) are marked. Devices **appear in the snapshot as they are
  found** (a live list). **Rescan** keeps the devices already known and refreshes them.
* **Names** (`lannames`), best first, per device: **mDNS** (a reverse PTR query to the host over UDP 5353 with the QU
  bit, the DNS wire format of `dns.hpp`), **NetBIOS** (an NBSTAT node-status request over UDP 137), then **reverse
  DNS** (the resolver, reusing `rdns.hpp`). `best_name()` picks the first non-empty, and a trailing `.local` / `.lan`
  and the like are dropped. All of it is bounded and cancellable and never blocks the discovery.
* **Vendor** (`oui`): the IEEE OUI registry ships with the app as `net-toolbox-oui.tsv`
  (`root/usr/share/APPLaunch/share/`, built by `tools/make_oui.py`); `lookup_vendor()` maps a MAC's first three bytes
  to a company. A MAC whose first byte has the **locally-administered bit** (`0x02`) set — the random addresses phones
  and watches use for privacy — is shown as a **private (random) address** with no vendor guess.
* **Port scan of one device** (`devices`, `PortScanSession`, `run_port_scan`): a TCP **connect** scan of one private
  address on the chosen interface, two modes: the **common ports** (a curated list with service names, `local_common_ports`)
  or **1-1024**. Non-blocking, bounded concurrency (~64), a per-connect timeout of about 700 ms for the LAN, progress
  counters (scanned / total / open) and the open list with its service name; cancellable. Only ever the one device you
  pick: **the engine itself** refuses (state Failed, *Only devices on your own network can be scanned.*) any target that
  is not a private or link-local IPv4 host inside the scanned subnet — a public address, 0.0.0.0, loopback, multicast,
  255.255.255.255, the subnet's own network and broadcast addresses, another subnet (`scan_target_problem`) — before
  any socket is made.
* **Where the probes go**: the `Prober` and `NameLookup` base classes hold the guard, so every implementation obeys
  it: a poke or a name question reaches only an address inside the scan range, never this device, and nothing at all
  before the range is set (fail closed). The mDNS and NetBIOS questions go unicast to that host only; no multicast is
  sent. The reverse-DNS question goes to your resolver, as in the other tools.
* **The snapshot API** (for the pages worker). `DevicesSnapshot`: `state` (Idle, Scanning, Done, Cancelled, Failed),
  `error`, `interface`, `subnet` (`192.168.68.0/24`), `gateway`, `range` (the `ScanRange` scanned, to hand to the port
  scan), the counts `total` / `probed` / `found`, a `naming` flag, and `vector<Device>` **sorted by IP numeric**, each `Device` with `ip`, `ip_order`, `mac`, `vendor`,
  `vendor_private`, `name`, `name_source` (mDNS / NetBIOS / reverse DNS), `has_rtt` + `rtt_ms`, `is_gateway`,
  `is_self`. `PortScanSnapshot`: `state`, `error`, `address`, `full_range`, the counts `total` / `scanned` /
  `open_count`, and `vector<OpenPort>{port, service, connect_ms}` sorted by port. The sessions follow the house
  pattern: `start(...)`, `stop()`, `running()`, `seq()`, `latest()`. `DevicesSession::start(net, iface, resolver,
  rescan)` picks the subnet, reads the MAC and gateway and runs the scan; a rescan keeps the known devices.
  `PortScanSession::start(address, full_range, range)` needs the `DevicesSnapshot`'s `range` (without one it refuses
  with *No network*) and refuses any address outside it. The sockets follow the chosen network through
  `set_active_interface` as every other tool. The probing is injectable (`Prober`, `NeighbourReader`, `NameLookup`) so the tests drive the engine
  on loopback fakes.
* **Saved results** (`netlog`): `format_devices` and `format_portscan`, same text style as the other tools. No new
  settings key is needed.

Limits of the 0.4 core: the discovery and the port scan were unit-tested on fixtures and on loopback fakes and loopback
listeners; the real ICMP / ARP sweep and the mDNS / NetBIOS answers were not yet run on a board (`tests/BOARD-TESTS.md`).
A host that answers neither ICMP, a TCP SYN nor ARP (fully firewalled, or off) is not seen. mDNS names end in `.local`
and are shown without that suffix; a device that changes its random MAC between scans shows as a new device.

## Wi-Fi networks and walk test (0.4): the cores

The core (`src/core/`, no LVGL) of two tools that 0.4 brings in: **Wi-Fi networks** (the networks around, their
channels and the least crowded one; a port of [Wi-Fi Survey](../../wifi-survey/README.md)'s scanner, MIT, our own code) and
the **Wi-Fi walk test** (the signal against time while you walk with the board). Their pages are described in
[The 0.4 pages](USER-GUIDE.md#the-04-pages). Same rules as the other tools: one worker thread per running tool, every wait a slice of at most 50 ms, immutable snapshots
the screen polls (`latest()`, `seq()`), commands through the shared command runner (`cmdrun`: no shell, its own process
group, `LC_ALL=C`, a timeout, ended by Stop), no root.

**What they read and send.** Neither connects to anything or sends traffic of its own:

* *Wi-Fi networks* asks NetworkManager for its scan results:
  `nmcli -t -e yes -f IN-USE,BSSID,SSID,MODE,CHAN,FREQ,RATE,SIGNAL,SECURITY device wifi list ifname <if> --rescan <m>`.
  The scan itself is NetworkManager's: the adapter sends probe requests on each channel, as any phone's scan does. The
  first list of a run asks `--rescan yes` (a fresh scan, which nmcli waits for), the next ones every 5 s (setting
  `wifi_rescan_ms`, 2 to 60 s) ask `--rescan auto` (nmcli scans again only when NetworkManager's list is older than about
  30 s, else reads it at once: 63 ms on the Pi 3A+); a manual rescan asks `yes` again. When NetworkManager refuses a
  fresh scan (one ran a moment ago, the adapter is busy), its last results are read with `--rescan no` and the snapshot
  says so (`cached`). An empty list is checked with `nmcli -t -f WIFI-HW,WIFI radio` (Wi-Fi switched off).
* *The walk test* reads `/proc/net/wireless` once a second (any user, no command; a fresh value at each read: -62, -64,
  -65, -65, -66 dBm on the Pi 3A+ standing still) and runs `/usr/sbin/iw dev <if> link` each second when `iw` is
  installed (1.5 s timeout): its BSSID shows when the board moves to another access point, and its `signal:` line is the
  level when the proc file lacks the interface.

**Wi-Fi networks** (`wifiscan.hpp`): per network the SSID (`(hidden)` for a hidden one; bytes that are not UTF-8 and
control characters shown as `?`), the BSSID (and whether it is locally administered: a virtual or random address, never
looked up), the signal in % and an estimate in dBm, the channel, the band (2.4, 5 or 6 GHz, from the frequency), the
frequency, the bit rate, the security in plain words (Open, Enhanced Open, WEP, WPA, WPA2, WPA3, Enterprise; transition
modes as `WPA/WPA2`, `WPA2/WPA3`; Open and WEP are flagged weak), ad-hoc, and the network the interface is connected to
(`in_use`). Sorted strongest first (equal signals: in use, then by name, hidden last). The vendor comes from an injected
lookup (`VendorLookup`, the pages wire the OUI table of Local devices), asked once per OUI and run. The dBm estimate
inverts NetworkManager's own conversion (`pct = 100 - 100 x |dBm + 40| / 60`, -40 dBm and stronger is 100 %): dBm = -40 -
0.6 x (100 - pct). On the Pi 3A+ nmcli said 57 % for the network `iw` read at -65 dBm: -66 by this formula (Wi-Fi Survey's
`pct / 2 - 100` gave -72, now corrected). **Channels summary**: networks per channel on each band and the least crowded
channel, Wi-Fi Survey's rule kept: on 2.4 GHz a network weighs 5 on its channel and 4, 3, 2, 1 on the channels 1 to 4
away (they overlap); the lowest weight among 1 to 13 wins, ties going to 1, 6 or 11, then the lowest. On 5 GHz the
channels seen plus 36, 40, 44, 48, 149, 153, 157, 161, 165, on 6 GHz the channels seen plus the preferred scanning
channels (5, 21, ... 229): the fewest networks wins (ties: the lowest). A 5 or 6 GHz band where nothing was seen gets no
recommendation (the adapter may lack it: the Pi Zero 2 W is 2.4 GHz only). **The detail** (`WifiFollower`) follows one
network by its BSSID: each new list refreshes it wherever it moved in the list; a list without it marks it *gone* with
its last values; a failed scan changes nothing. **The interface**: the network chooser's (`interface=`;
`wifi_scan_iface()`: for Automatic the main interface when it is Wi-Fi, else the first Wi-Fi one). An interface that is
not a Wi-Fi adapter, or is not there, is a failure in plain words, `No Wi-Fi adapter on wlan1` (the run tries again every
interval: an adapter plugged in again is used again). Other failures in words: nmcli missing (package `network-manager`),
NetworkManager not running, Wi-Fi switched off, no answer in time (the last list stays, with the reason).

**Walk test** (`walktest.hpp`): Start begins a walk, Stop ends it and keeps everything, Reset forgets it. A sample a second
on a fixed schedule (a late one does not make the next ones bunch up). The chart keeps the last 10 minutes (a ring of 600
samples); the summary covers the whole walk: duration, samples, weakest dBm and when (seconds from the start), average
(mean of the dBm readings), strongest and when, the time in the **weak zone** (below -75 dBm, setting `walk_weak_dbm`, -95
to -40; a sample without link counts as weak and is also counted apart) in seconds and in %, the **dips** (a dip starts at
the first weak sample and ends once the signal has been back at or above the threshold for 2 s, so a signal hovering at
the threshold makes one dip, not ten; each with its start, end and lowest level, at most 64 listed, all counted), and the
**access point changes** (roaming: when and from which BSSID to which; unknown without `iw`).

**The API** (for the pages):

| Tool | Session | Snapshot | Pure helpers |
|---|---|---|---|
| Wi-Fi networks | `WifiScanSession`: `start(WifiScanConfig{iface, interval_ms, vendor})`, `stop()` (the list stays), `rescan()`, `latest()`, `seq()`, `running()` | `WifiSnapshot{state (Idle, Scanning, Ready, Failed, Stopped), iface, error, busy, cached, rescan, networks, channels {g24, g5, g6: networks, channels, recommended}, lists, list_at_ms, interval_ms}` | `wifi_scan_iface`, `parse_nmcli_wifi_list`, `summarize_channels`, `WifiFollower`, `band_words`, `security_weak` |
| Walk test | `WalkSession`: `start(WalkConfig{iface, weak_dbm, interval_ms, hysteresis_ms})`, `stop()`, `reset()`, `latest()`, `seq()`, `running()` | `WalkSnapshot{state (Idle, Running, Stopped, Failed), iface, error, weak_dbm, samples (t_ms, linked, dbm, weak), dropped, summary, dips, roams, in_dip, linked, dbm, bssid, ssid, source, iw_missing, elapsed_s}` | `WalkRecorder`, `proc_wireless_dbm`, `read_walk_signal` |

Saved results (`netlog_wifi`): `format_wifi_networks`, `format_wifi_network` (the detail, gone or not), `format_walktest`
(the settings, the summary, the dips, the access point changes and every sample kept), same style as the others.
**Settings**: `wifi_rescan_ms` (5000), `walk_weak_dbm` (-75); a 0.3 file reads with their defaults. From 0.4 `depends`
also has `network-manager` (its `nmcli`, GPL-2.0-or-later, runs as a separate program, not shipped or modified;
installed on Raspberry Pi OS). Tests: `tests/test_wifiscan.cpp`, `tests/test_walktest.cpp`
on nmcli, iw and `/proc/net/wireless` output recorded on the Pi 3A+ (`tests/fixtures/wifi`, sanitized: see its README),
made-up lines for the rare cases, a fake clock and a fake runner, and a fake nmcli program run by the real runner.

Limits of the 0.4 cores: the dBm of a network is NetworkManager's percentage turned back into dBm (whole dB, -40 dBm and
stronger all read as 100 %), and its value is as old as NetworkManager's last scan (up to about 30 s with `auto`); the
walk test's level is the link's (the access point it is connected to), not the other networks'; nmcli does not give a
network's channel width, so a 40 or 80 MHz network counts on its main channel only; the 5 GHz candidates include 149 to
165, which some countries do not allow for Wi-Fi; a hidden network appears without a name; the cores ran on the build PC
(fixtures, fakes) and the commands were run by hand on the Pi 3A+, but the sessions have not run on a board yet.

## Build and test

In WSL (the launcher build tree `~/zero7/launcher` with its SDK; see `../_common/build_app.sh -h`):

```sh
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/net-toolbox/build.sh host           # tests + scenes
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/net-toolbox/build.sh all --strict   # + aarch64 binary
python3 tools/make_registry.py --only net-toolbox --out <a folder outside packages/>      # a local .deb
```

* `src/core/`: no LVGL. `interfaces` (the readers and parsers), `source` (the system, or a fixture folder),
  `netaddr` (addresses, reverse names, host names), `worker` (the tool thread, the cancel token, the snapshot
  channel), `sock` (non-blocking socket steps), `dns` (the wire format), `dns_client` (queries, compare,
  `resolve_host`, the lookup session), `ping` (statistics, the packet ring, the ICMP socket, the engine, the
  session), `portcheck`, `http`, `diagnosis` (the steps, the probe interface, the session), `netlog` (saved results
  and their text), `settings`, `text`. From 0.2: `traceroute` (the probe socket, the rounds, the hop statistics, the
  session), `rdns` (reverse names without blocking), `cmdrun` (the command runner interface, the direct runner, the
  step flows), `httpcheck` (the address rules, the curl and openssl command lines and parsers, the flow, the session),
  `minijson` (curl's report), `publicip`, `whois`. From 0.3: `cmdrun` also has the stream runner, `speedtest` (the
  command lines, curl's report, the meter, the grades, the engine with the ping beside it, the session), `wol` (MAC
  addresses, the packet, the plan, the sender, the wake watch, the session), `ble` (bluetoothctl's lines, `show`,
  `/sys`, the device table, the scan, the session). From 0.4: `subnet` (the scan range with the /24 cap and the
  private checks, the `/proc/net/arp` reader), `oui` (the IEEE OUI table parse and the vendor lookup with the
  random-MAC rule), `lannames` (the mDNS and NetBIOS packets, the reverse-name priority, the non-blocking resolver),
  `devices` (the discovery engine, the real prober / ARP reader / name lookup, the sessions) and `devscan` (the
  one-device TCP connect port scan).
* `src/ui/` from 0.4: `tool_pages_04` (the five pages), `view_model_04` (their words, tones and layouts), `widgets_04` (the device
  row, the network row, the channel bars, the walk's reading and chart), `demo_data_04` (the scripted answers), `oui_vendor` (the
  OUI lookup of the Wi-Fi pages, apart because `oui.hpp` and `wifiscan.hpp` both name a `VendorLookup`).
* `src/ui/`: `toolbox_app` + `tool_pages` (the frame: navigation, the band, the Choice and Typed pages, saving; the five
  tool pages), `view_model` (every text, tone and number a page shows, from the core's snapshots: no LVGL, unit-tested),
  `charts` (the health ladder, the ping graph and strip, the result badge: drawn with LVGL's draw API), `backend`
  (the runners the pages use: the core's sessions, or the scripted ones of the scenes), `style` (palette and helpers),
  `wifi_link` (`iw` through `async_run`).
* `tests/`: unit tests (`test-net-toolbox`, about 500 checks): the readers on `tests/fixtures/<board>/` (the deck,
  the deck with Wi-Fi not associated, a Pi 3A+ on 5 GHz with IPv6, a Pi 5 on Ethernet with Wi-Fi off); DNS packets
  built and parsed, crafted bad packets and a 40 000-case mutation fuzz; the DNS client against a fake server on
  loopback (UDP, TCP fallback, retries, silence, a closed port, FORMERR, compare, cancel); the ping statistics and
  engine on a scripted socket; port check and HTTP against loopback listeners (open, closed, filtered through a
  full accept queue); the diagnosis on a fake network, one test per failure point; the log files, the settings, the
  worker. The real ping of 127.0.0.1 and ::1 runs when the host allows ICMP sockets and is skipped with the reason
  otherwise. Headless scenes in `tests/scenes` (about 40, each at 640x480, 800x480, 720x720, 1024x600 and 1280x720, with the layout
  checks of `_common/headless`): Home, Interfaces on the four recorded boards, the Diagnosis in six states (healthy, a gateway
  that ignores ping, no link, DNS down, a captive portal, in progress), Ping (ok / slow / lost packets, everything lost,
  an unknown name, no ICMP socket, the target Roller, a typed host with the on-screen keyboard), DNS lookup (answer,
  NXDOMAIN, timeout, compare, MX, PTR, the choices, the typed name), Port check (open, closed, no answer, unreachable,
  a preset with several ports, an unknown host, the choices), `nav` (Up / Down, Esc and Left at every level, Esc at Home
  quits), `touch` (every action by tap), `save-empty`, `leak` and the notice under 640x480. The scenes run on a
  scripted backend (`NET_TOOLBOX_DEMO`, see `src/ui/backend.hpp`) and the recorded boards of `tests/fixtures`
  (`NET_TOOLBOX_FIXTURE`): no network, the same picture every time. `tests/test_ui_model.cpp` checks `view_model`.
* `tests/` from 0.2 (about 1100 checks in all): the traceroute engine on a fake hop network injected at the socket
  layer (latency per hop, loss, a silent hop, a hop answering from two addresses, rate limiting at one hop, real loss
  further on, the destination at hop N, a destination that never answers, a router saying *unreachable*, the ICMP to
  UDP fallback, a long path in one round, cancel, the statistics), the reverse names through the fake DNS server, and a
  real UDP trace of 127.0.0.1 and ::1 (ICMP too when the host allows it); curl's reports recorded on the deck
  (`tests/fixtures/curl`: a healthy HTTPS page, HEAD, a redirect followed and not followed, too many redirects, an
  expired, a self-signed, an untrusted-root and a wrong-name certificate, `-k` on an expired one, a DNS failure, a
  refused connection, a connect timeout, a TLS reset) and `openssl s_client`'s (`tests/fixtures/openssl`), the days
  left on an injected clock (expiring soon, expired, not yet valid), the address rules against about 35 hostile
  inputs, the flow on a fake runner and on fake `curl` / `openssl` programs run by the real runner, the runner itself
  (timeout, cancel, the process group ended, the output cap); the public address on Cloudflare's recorded trace (its
  address replaced by 203.0.113.7) and the address classes; whois answers recorded from IANA, Verisign, MarkMonitor,
  ARIN, RIPE NCC and APNIC (`tests/fixtures/whois`), and the client against fake whois servers on 127.0.0.2 and up
  (referral chains, ARIN's `n +`, the parent-domain retry, a referral loop, the referral limit, an oversized answer,
  garbage bytes, a silent server, a refused connection, cancel); the 0.2 log texts and settings.
* `tests/` from 0.3 (about 1900 checks in all; `stream_fakes.*` holds a scripted stream runner on a fake clock, a
  scripted command runner and a scripted ping): `test_stream.cpp` the stream runner on real `sh` commands (the body
  counted and never kept, zero bytes on stdin whole or ended early, text in and out, the farewell on a cancel, the
  group ended on a stop, SIGKILL after the grace, the timeout, a missing program, no SIGPIPE, long lines);
  `test_speedtest.cpp` curl's report lines recorded on the deck (`tests/fixtures/speedtest`), Server-Timing, the
  command lines (the cap never exceeded, no request the server refuses), the meter (Mbit/s, the ramp left out, short
  phases), the grade table, the error words, the whole test on the scripted runner (phases, live figures, the cap, the
  time target, an unconfirmed upload, DNS / 429 / TLS / no curl / 403 / a broken connection, no ping, every ping lost,
  cancel), the real ping module beside a scripted load (a fake echo socket that answers slower under load), the session
  on fake `curl` programs run by the real runner (the uploaded zero bytes counted by the fake server, Stop ends curl's
  process group); `test_wol.cpp` the MAC parser (about 25 hostile inputs), the packet's bytes, directed broadcasts, the
  packets planned on the recorded boards, the saved form, a fake sender and a real UDP send on loopback, the wake watch
  on a fake echo socket (answers, at once, never, cancel, ping not allowed, a name that cannot be found);
  `test_ble.cpp` bluetoothctl's output recorded on the Pi 3A+ (`tests/fixtures/ble`, sanitized: see its README), the
  line cleaner and parser (every RSSI line of the recording), hostile lines, `show` and `/sys` in plain words, the
  device table on a fake clock (smoothing, expiry, seen, names, the `info` answer, companies, distance, the 256 bound),
  the scan replayed with discovery turned off on every exit path, and a fake bluetoothctl program run by the real
  runner (the time up, Stop, the session destroyed); `test_netlog03.cpp` the 0.3 texts and settings.

* `tests/` from 0.4 (5493 checks in all): `test_ui_model_04.cpp` the pages' words and numbers (the device rows and tags, the
  status lines, the port scan words, the machine saved for Wake-on-LAN, the network rows, the problems and their fixes, the
  detail rows, the channels view and layouts, the walk's reading, window, scale, summary and weak-zone cycle) on the scripted
  snapshots of `demo_data_04.cpp`; the headless scenes (193 in all, each at five sizes) add `devices-*` (idle, scanning, done,
  stopped, empty, no network, refused, a chosen network, a device's page, its port scans running, done, empty and refused,
  Save for Wake-on-LAN, Ping and Check a port from it, touch, Esc), `wifi-*` (the list, a long list, empty, off, no
  NetworkManager, no Wi-Fi adapter, a network's page, an open network, a random BSSID, a network that disappeared, Rescan,
  Channels, a 2.4 GHz-only board, touch) and `walk-*` (idle, walking, the summary, a long walk, no link, no iw, no adapter, the
  weak-zone setting, Reset, touch).
* `tests/` from 0.5 (5695 checks in all): the portrait forms and layouts (`resolver_label_forms` in `test_ui_model.cpp`, the
  speed layout in `test_ui_model_03.cpp`, the channels and walk layouts and the device row's short form in
  `test_ui_model_04.cpp`, `X-Portrait` against the app's minimum in `test_core.cpp`); the headless scenes (200 in all) add
  `portrait.scene` (Home, the Network choice, Interfaces, Diagnosis, Ping, DNS lookup, Port check), `portrait-02.scene`
  (Traceroute, HTTP check, Public IP, Whois), `portrait-03.scene` (Speed test, Wake-on-LAN and a machine, Bluetooth radar),
  `portrait-04.scene` (Local devices and a device, Wi-Fi networks, a network, the channels, the walk test),
  `portrait-speed.scene` (the result card of a gigabit line), `portrait-keyboard.scene` (the typed pages with the on-screen
  keyboard, a keyboard connecting) and `portrait-band.scene` (the handwriting band, 640x480 for comparison), each at 480x800,
  480x640 and 800x1280, by touch and by keys; `notice.scene` adds 480x560 (a portrait canvas under 480x640). The
  landscape scenes keep their five sizes (they tap by position, and their texts are the landscape ones).
* 0.5.2 adds two scenes (202 in all): `x1-typed-select.scene` (a double tap, typing over the selection, Backspace, in the
  DNS name and the custom port, at eight sizes) and `x2-typed-select-band.scene` (Ctrl+A in the handwriting band). The
  harness has no clipboard: Copy, Cut and Paste are a board test.
