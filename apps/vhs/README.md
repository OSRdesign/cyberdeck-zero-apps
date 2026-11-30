# VHS (`vhs`)

A camcorder for CyberdeckZero Launcher boards and USB cameras: live view of the whole frame, photos, movies with sound,
playback and copy to a USB drive. Version **0.1.3** (published 2026-11-30), category Tools, MIT, arm64 and amd64. Any
screen size (portrait layout from 320x480); needs a UVC camera that sends MJPEG. Made for the UGREEN FineCam; the
Logitech C270 is tested too. The board test of 0.1.3 was OK on the `ee524a5` build (owner, 2026-11-29); the published
`a19b03ee` packages have no recorded board test.

## Screenshots

Rendered on a PC by the headless harness with a fake camera (a synthetic test picture), from 0.1.1 and 0.1.2 builds; not
board screenshots.

| | |
|---|---|
| ![Capture, 800x480](docs/img/capture-800x480.png) | ![Recording, 640x480](docs/img/recording-640x480.png) |
| Capture with two cameras, 800x480 | Recording, 640x480 |
| ![Capture, square layout](docs/img/capture-square-720x720.png) | ![Scenes, square](docs/img/scenes-720x720.png) |
| The square layout, 720x720 | Scenes, 720x720 |
| ![Options of a scene](docs/img/options-720x720.png) | ![Playback](docs/img/playback-720x720.png) |
| The options of a scene | Playback |

![Settings, portrait 480x640](docs/img/settings-480x640.png)

Settings, portrait 480x640.

## Key features

- **Photos** are the camera's own JPEG with an EXIF block (no location), up to every MJPEG size the camera offers.
- **Movies** are the camera's MJPEG frames copied without re-encoding, with AAC sound, in MKV; split at 4 GiB, with a
  disk guard and repair of a scene cut by a crash or power loss.
- Self-timer (3, 5 or 10 s), camera chooser, sound input chooser (camera microphone, any capture card, or none),
  exposure steps on cameras with manual exposure.
- **Scenes**: list, play, review, rename, lock, delete, copy to a USB drive.
- **Private**: no network code. The camera and microphone are open only while needed.

## Install

Settings > Apps > Available > VHS, or by hand: `sudo apt install ./vhs_0.1.3_arm64.deb` (amd64: `vhs_0.1.3_amd64.deb`;
apt installs the dependencies), `sudo dpkg -r vhs` to remove it. Your user needs the `video` group. Copy and paste need
launcher 0.10.12 or later. [All requirements](docs/USER-GUIDE.md#requirements).

## How to use

| Do | Key | Touch |
|---|---|---|
| Photo, or start / stop in Video mode | Space | the shutter |
| Start / stop a recording | R | the red button |
| Photo / Video | Tab | the toggle |
| Next camera | C | the camera chip |
| Exposure darker / brighter / Auto | `-` / `+` / 0 | the Exposure row |
| Settings | S | Settings |
| Scenes: options of a row | Ctrl+O | hold the row 1.5 s |
| Playback: pause, seek | Space, Left / Right (Shift: 30 s) | Pause / Play, the seek bar |
| Back; at the root, quit | Esc | the header's Esc |

[All keys, pages and settings](docs/USER-GUIDE.md).

## Known limits

- Recording is MJPEG copy only, so files are large (720p measured at about 5.7 to 12.6 GB per hour). No H.264
  recording, no full-screen playback, no zoom, no Bluetooth microphone.
- A camera that sends YUYV only gives a live view and nothing else. Raspberry Pi CSI cameras are not listed.
- On the Pi 3A+ and Zero 2 W, moving the FineCam's switch needs a replug or a restart.
- Several board tests have not been run ([status](docs/USER-GUIDE.md#requirements)).
- [Full list](docs/USER-GUIDE.md#known-limits-013).

## Links

- [User guide](docs/USER-GUIDE.md), [settings and files](docs/SETTINGS.md), [changes](docs/CHANGELOG.md)
- [Development](docs/DEVELOPMENT.md), [decisions](docs/decisions.md), [board tests](tests/BOARD-TESTS.md)

## Credits and licences

VHS is MIT (`2026 OSRdesign`). Linked into the binary: the cp0_lvgl runtime of the CardputerZero launcher by M5Stack (MIT)
and LVGL (MIT). Linked from the system, not shipped: libfreetype6 (FreeType License or GPL-2.0-or-later), libinput10 and
libxkbcommon0 (MIT), libstdc++6 and libgcc-s1 (GPL-3.0-or-later with the GCC Runtime Library Exception). Opened at run time
from the system, not shipped (the package depends on them): TurboJPEG, the API of libjpeg-turbo (IJG License, BSD-3-Clause
and zlib License), libasound (alsa-lib) and libpulse (LGPL-2.1-or-later), and FFmpeg's libavformat, libavcodec, libavutil
and libswresample (GPL-2.0-or-later as Debian and Raspberry Pi OS build it; source https://ffmpeg.org/ and the Debian
source package `ffmpeg`). Programs run when present: `udisksctl` (udisks2) for the drives and `vcgencmd` (Raspberry Pi
firmware tools) for the supply flags. Fonts: the launcher's, read at run time, none shipped. The camera code, the
conversions and the pages are the app's own; the sound output, drive and copy code come from this repository's Vinyl
0.3.0, the naming, journal, repair, ALSA capture and file helpers from Cassette (same author, MIT). Full text:
`root/usr/share/doc/vhs/copyright`.
