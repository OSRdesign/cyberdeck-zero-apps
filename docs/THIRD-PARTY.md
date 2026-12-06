# Third-party libraries and credits

Back to the [front page](../README.md).

## Third-party and run-time libraries

The libraries the apps use, none of them part of this repository. **linked** = a shared library the binary needs at
start (named in `depends`); **dlopen** = opened by the app at run time, only when the feature needs it (also named in
`depends`, so Settings > Apps installs it; a library for an optional feature may be in `recommends` instead, which
Settings > Apps does not install from launcher 0.10.2, older launchers did); **built in** = compiled into the app or shipped in its package.
System libraries are not shipped: `apt` installs them.

| Library | Licence | How | Apps |
| --- | --- | --- | --- |
| libfreetype6 | FreeType License or GPL-2.0-or-later | linked | every native app |
| libinput10 | MIT | linked | every native app |
| libxkbcommon0 | MIT | linked | every native app |
| libasound2 (ALSA) | LGPL-2.1-or-later | dlopen | Cassette, Vinyl, VHS |
| libFLAC | BSD-3-Clause | dlopen | Cassette, Vinyl |
| libopus | BSD-3-Clause | dlopen | Cassette, Vinyl |
| libopusenc | BSD-3-Clause | dlopen | Cassette |
| libpulse (PulseAudio and PipeWire client) | LGPL-2.1-or-later | dlopen, only with a sound server (Bluetooth audio) | Cassette, Vinyl, VHS |
| libmpg123 | LGPL-2.1 | dlopen | Vinyl |
| libvorbisfile, libvorbis, libogg | BSD-3-Clause | dlopen | Vinyl |
| FFmpeg (libavformat, libavcodec, libavutil, libswresample) | GPL-2.0-or-later as Debian and Raspberry Pi OS build it (LGPL-2.1-or-later upstream) | dlopen, only when a file needs it (AAC, ALAC, WMA, APE...); VHS 0.2.0 also writes H.264 through it (x264 or the V4L2 codec of the board) | Vinyl, VHS |
| libturbojpeg (libjpeg-turbo, TurboJPEG API) | IJG License and BSD-3-Clause | dlopen | VHS |
| libsqlite3 | public domain | dlopen | Deck Atlas, Vinyl |
| libcurl4t64 | curl license (MIT style) | dlopen | Deck Atlas, Home Assistant |
| libsystemd (sd-bus) | LGPL-2.1-or-later | dlopen, only for Bluetooth | Mesh Hop, mmWave Radar, Deck Atlas |
| libsdl2, libsdl2-ttf, libsdl2-gfx | zlib | linked | viz1090 |
| librtlsdr | GPL-2.0-or-later | linked | viz1090 |
| libusb-1.0 | LGPL-2.1-or-later | linked | viz1090 |
| libncurses6, zlib1g | X11 (MIT style), zlib | linked | viz1090 |
| libzstd | BSD-3-Clause or GPL-2.0 | linked | viz1090 |
| LVGL, the `cp0_lvgl` toolkit | MIT | built in | every native app |
| stb_image 2.30 | public domain or MIT | built in | RSS Reader, Deck Atlas, Vinyl |
| md4c 0.6.0 | MIT | built in | Markdown Notes |
| Nayuki QR Code generator 1.8.0 | MIT | built in | Home Assistant |
| Material Design Icons 7.4.47 | Apache-2.0 | shipped (webfont) | Home Assistant |
| Caveat SemiBold | SIL OFL 1.1 | built in (the cassette label) | Cassette |

Programs an app runs, which are not libraries: `curl` (RSS Reader, Net Toolbox, Mesh Hop), `python3` (Mesh Hop, viz1090),
`network-manager` (Net Toolbox), `bluez` (recommended by Mesh Hop and mmWave Radar), and, only when they are there:
`udisksctl` (udisks2: Vinyl and VHS mount USB drives with it), `pactl` (Cassette: a card's level through a sound server),
`vcgencmd` (System Monitor and VHS: the supply flags on a Raspberry Pi), `iw` (System Monitor, Net Toolbox),
`bluetoothctl` and `openssl` (Net Toolbox) and the launcher's share helper (Vinyl's network shares, launcher v0.10.8 or
later). The launcher's fonts (Montserrat and
JetBrains Mono, SIL OFL 1.1) are read from the launcher at run time and not shipped.

A library an app opens at run time has to be named in that app's `copyright` file and README
([PUBLISHING.md](PUBLISHING.md#1-before-you-start)). Cassette's `copyright` file names its run-time
and system libraries from 0.3.1 on (0.3.0 and older packages name only libasound). The licences of libFLAC, libopus, libopusenc,
libpulse and libasound were checked in the projects' own repositories (their COPYING and LICENSE files); the others are
from general knowledge of the projects and have not been re-checked.

## Licence and credits

The repository is MIT. Each app page has a "Credits and licences" section with its own credits and licences in full. The
list below gives, in short, the apps with third-party material that needs a credit; Klondike Solitaire, Mine Field, Net
Walk, Serial Console and System Monitor have none beyond the libraries of the
[table](#third-party-and-run-time-libraries) above.

* **Deck Atlas** shows map data (&copy; OpenStreetMap contributors, ODbL) and, when you switch the sources on, the styles
  of OpenTopoMap (CC-BY-SA, SRTM elevation), Thunderforest and Geoapify (OpenMapTiles), each credited on the map; imported
  maps are your own, under their own terms. The OpenStreetMap Foundation's tile servers are never used. stb_image (public
  domain or MIT) is inside its map engine; SQLite, libcurl and (for a Bluetooth GPS) `libsystemd` (sd-bus, LGPL-2.1-or-later) come from the system, loaded at run time; the launcher's fonts (Montserrat, DejaVu Sans, Noto Sans CJK) are read at run time, not shipped. See
  [its page](../apps/deck-atlas/README.md).
* **mmWave Radar** is written from Hi-Link's published protocol documents (no code of other radar libraries) and opens
  `libsystemd` (sd-bus, LGPL-2.1-or-later) from the system at run time, only for Bluetooth; see
  [its page](../apps/mmwave-radar/README.md).

* **Home Assistant** ships Material Design Icons 7.4.47 by Pictogrammers (Apache-2.0: the webfont unchanged, its licence
  in `/usr/share/doc/home-assistant/LICENSE.mdi`) and vendors Project Nayuki's QR Code generator library 1.8.0 (MIT,
  unchanged); no code of Home Assistant's frontend is used; see [its page](../apps/home-assistant/README.md).
* **RSS Reader** decodes pictures with stb_image v2.30 (Sean Barrett and the stb contributors, public domain or MIT);
  see [its page](../apps/rss-reader/README.md).
* **Net Toolbox** ships a shortened list of vendor names from the IEEE OUI registry (<https://standards-oui.ieee.org/>);
  see [its page](../apps/net-toolbox/README.md).
* **LAN Scan** and **Wi-Fi Survey** (unpublished on 2026-11-02, kept as drafts) use the IEEE OUI registry (vendor names) published at
  <https://standards-oui.ieee.org/>. Both run on the LVGL based `cp0_lvgl` runtime, from the CardputerZero launcher by M5Stack
  (MIT).
* **viz1090** bundles viz1090 (BSD), readsb (GPL-3 or later), fonts (SIL OFL 1.1, Font Awesome icons CC BY 4.0) and
  map data (Natural Earth, OurAirports, public domain); see [its page](../apps/viz1090/README.md).
* **Cassette** has its own code (MIT) on the LVGL based `cp0_lvgl` runtime (MIT); the handwriting on the cassette label is Caveat SemiBold (SIL OFL 1.1, compiled into the binary, licence in the package's copyright file). It opens libasound, libFLAC, libopus, libopusenc and libpulse from the system at run time and ships none of them; see [its page](../apps/cassette/README.md).
* **Vinyl** has its own code (MIT) on the LVGL based `cp0_lvgl` runtime (MIT), its sound-server and ALSA layers and the FLAC / Opus readers from this repository's Cassette (same author, MIT), and stb_image 2.30 (public domain or MIT) for embedded cover pictures. It opens libmpg123, libvorbisfile, libFLAC, libopus, libasound, libpulse, SQLite and FFmpeg from the system at run time, never ships them; see [its page](../apps/vinyl/README.md).
* **VHS** has its own code (MIT) on the LVGL based `cp0_lvgl` runtime (MIT) and the sound-server and ALSA layers of this repository's Vinyl and, since 0.4.0, the audio processing (gain, high-pass, limiter, level meter) and Bluetooth microphone model of its Cassette (same author, MIT). It opens libturbojpeg, libasound, libpulse and FFmpeg from the system at run time, never ships them; see [its page](../apps/vhs/README.md).
* **Markdown Notes** parses Markdown with md4c v0.6.0 by Martin Mitas (MIT, vendored unchanged with its licence) and runs on
  the LVGL based `cp0_lvgl` runtime (MIT); see [its page](../apps/markdown-notes/README.md).
* **Mesh Hop** speaks the MeshCore protocol (MeshCore firmware and protocol, MIT; meshcore_py, MIT, as the
  reference of the wire format). Other MeshCore clients (two MIT, two GPL) were feature references only, no code was copied from
  the GPL ones. Its CLI page bundles, unmodified, meshcore-cli (MIT) and its libraries meshcore_py (MIT), pycayennelpp (MIT),
  pyserial-asyncio-fast (BSD-3-Clause), pycryptodome (BSD-2-Clause and Unlicense), prompt-toolkit (BSD-3-Clause) and wcwidth
  (MIT), each with its licence file in the package; see [its page](../apps/mesh-hop/README.md).
