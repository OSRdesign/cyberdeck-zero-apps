# Vinyl (`vinyl`)

A music player for CyberdeckZero Launcher boards: it plays the music in `~/Music`, on USB drives and on network shares,
by folder, from a library or from M3U playlists. Version **0.8.2** (published 2026-11-30), category Tools, MIT, arm64 and
amd64. Needs a screen of 480x320 or more (portrait 320x480 and taller). The board test of 0.8.2 was OK on the `ee524a5`
build (owner, 2026-11-29); the published `a19b03ee` packages have no recorded board test.

## Screenshots

Rendered on a PC by the headless harness with the demonstration music (`VINYL_DEMO=1`), not photographs of a board.

| | |
|---|---|
| ![Now playing, 480x320](screenshots/01-now-playing-480x320.png) | ![Now playing, 640x480](screenshots/09-now-playing-640x480.png) |
| Now playing, 480x320 | Now playing, 640x480 (the deck's size) |
| ![The Library hub](screenshots/20-library-hub-480x320.png) | ![The queue](screenshots/03-queue-480x320.png) |
| The Library | The queue |
| ![A playlist](screenshots/31-playlist-view-480x320.png) | ![The Equalizer](screenshots/46-equalizer-480x320.png) |
| A playlist | The Equalizer, Bass boost |
| ![Now playing in portrait](screenshots/05-now-playing-320x480.png) | ![Add a network folder](screenshots/51-add-share-spaces-800x480.png) |
| Portrait, 320x480 | Add a network folder, 800x480 |
| ![Network folders](screenshots/52-network-folders-480x320.png) | ![Track actions](screenshots/56-track-actions-480x320.png) |
| Music folders with network shares | The actions of a track |

More in [`docs/SCREENSHOTS.md`](docs/SCREENSHOTS.md).

## Key features

- **Library** (artists, albums, songs, genres, search, track info), folders and M3U8 [playlists](docs/USER-GUIDE.md#what-it-does).
- Gapless playback or a 5, 10 or 20 s crossfade, shuffle, repeat, embedded cover art, ReplayGain, a sleep timer, and
  resume where you stopped (a long mix or audiobook keeps its own place).
- A 10-band [Equalizer](docs/USER-GUIDE.md#equalizer-and-crossfade-070), software
  [Gain boost and finer Volume steps](docs/USER-GUIDE.md#gain-boost-and-volume-steps-050).
- [Wired and Bluetooth outputs](docs/USER-GUIDE.md#outputs-bluetooth-and-volume) (Bluetooth needs a sound server);
  headset, speaker and keyboard play keys. Vinyl never switches output by itself.
- USB drives mounted on request; [SMB network shares](docs/USER-GUIDE.md#music-on-a-network-share) added from the app.
- [Background playback](docs/USER-GUIDE.md#background-playback) on boards with multitasking, and
  [Knock-knock](docs/USER-GUIDE.md#knock-knock-the-screen-off-while-the-music-plays-060): three taps on the cover switch
  the screen off.
- MP3, FLAC, Ogg Vorbis, Opus, WAV, AIFF, and through FFmpeg AAC / ALAC / M4A, WMA and
  [more](docs/USER-GUIDE.md#formats).

## Install

Settings > Apps > Available > Vinyl, or by hand: `sudo apt install ./vinyl_0.8.2_arm64.deb` (amd64:
`vinyl_0.8.2_amd64.deb`; apt installs the dependencies), `sudo dpkg -r vinyl` to remove it. Knock-knock needs launcher
0.10.4 or later, network shares 0.10.8 or later (names with spaces 0.10.10), copy and paste 0.10.12.
[All requirements](docs/USER-GUIDE.md#requirements).

## How to use

| Do | Key | Touch |
|---|---|---|
| Play / pause | Space | the teal key |
| Previous / next; hold to scan | Left / Right on Now playing, `,` / `.` on every page, media keys | the keys beside play |
| Seek | Shift+Left / Shift+Right (10 s) | tap or drag the seek bar |
| Queue, Output, Browser, Menu | Q, O, B, M | their keys on Now playing, or the Menu |
| Shuffle, repeat, sleep timer, Equalizer | S, R, T, E | their keys, or the Menu |
| Volume of the output in use | `-` / `=` | "-" and "+" |
| Actions of a row | Ctrl+O | hold the row 1.5 s |
| Search the library | `/` or Ctrl+F (Library pages) | the Search chip |
| Back; at the browser, quit | Esc | the header's Esc |

[All keys and touch actions](docs/USER-GUIDE.md#keys-and-touch).

## Known limits

- Network shares added from the app are SMB only, and you type the share name. A hard NFS mount that lost its server can
  stall playback.
- One Equalizer curve for every output; no ReplayGain pre-amp, no folder art, no track data sent to headsets or cars.
- Mounting USB drives needs `udisks2` and a session allowed to mount.
- CJK characters typed in the search field draw as boxes.
- The amd64 package's FFmpeg 62 structure offsets were checked against headers, not yet played on the tablet.
- [Full list](docs/USER-GUIDE.md#known-limits-082).

## Links

- [User guide](docs/USER-GUIDE.md), [screenshots](docs/SCREENSHOTS.md), [changes](docs/CHANGELOG.md)
- [Development](docs/DEVELOPMENT.md), [decisions](docs/decisions.md), [board tests](tests/BOARD-TESTS.md)

## Credits and licences

Vinyl is MIT (`2026 OSRdesign`). Linked into the binary: cp0_lvgl and LVGL (MIT), stb_image 2.30 (Sean Barrett and the
stb contributors, public domain / MIT; `third_party/stb`). Loaded at run time from the system, not shipped: libmpg123
(LGPL-2.1), libvorbisfile / libvorbis / libogg, libFLAC and libopus (BSD-3-Clause), libasound and libpulse
(LGPL-2.1-or-later), SQLite (libsqlite3, public domain), FFmpeg (libavformat, libavcodec, libavutil, libswresample: GPL-2.0-or-later as Debian and Raspberry
Pi OS build it; source https://ffmpeg.org/ and the Debian source package `ffmpeg`). Fonts: the launcher's Montserrat,
JetBrains Mono and Noto Sans CJK (SIL OFL 1.1) and DejaVu Sans, read at run time. The sound-server and ALSA layers and
the FLAC / Opus readers come from this repository's Cassette (same author, MIT). Full text:
`root/usr/share/doc/vinyl/copyright`.
