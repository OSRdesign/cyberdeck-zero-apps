# VHS (`vhs`)

A camcorder for CyberdeckZero Launcher boards and USB cameras: live view of the whole frame, photos, movies with sound,
playback and copy to a USB drive. Version **0.4.0** (camera and microphone controls; 0.3.0 was full-screen playback), category
Tools, MIT, arm64 and amd64. Any
screen size (portrait layout from 320x480); needs a UVC camera that sends MJPEG. Made for the UGREEN FineCam; the
Logitech C270 is tested too. The board test of 0.1.3 was OK on the `ee524a5` build (owner, 2026-11-29); the published
`a19b03ee` packages have no recorded board test.

## Screenshots

Rendered on a PC by the headless harness with a fake camera (a synthetic test picture); not board screenshots. The two playback frames are from 0.3.0, the list pages (Format, Settings, controls, microphone, sound input) and the recording with the meter from 0.4.0 (rebuilt on 2026-12-04 with one text size per kind of row, see `docs/decisions.md`), the others from 0.1.1 to 0.2.0 builds.

| | |
|---|---|
| ![Capture, 800x480](docs/img/capture-800x480.png) | ![Recording, 640x480](docs/img/recording-640x480.png) |
| Capture with two cameras, 800x480 | Recording in H.264 with the format chip, 640x480 |
| ![Capture, square layout](docs/img/capture-square-720x720.png) | ![Scenes, square](docs/img/scenes-720x720.png) |
| The square layout, 720x720 | Scenes with H.264 and MJPEG rows, 720x720 |
| ![Options of a scene](docs/img/options-720x720.png) | ![Playback](docs/img/playback-720x720.png) |
| The options of a scene | Windowed playback with its **Full screen** chip (0.3.0), 720x720 |
| ![Format page, 640x480](docs/img/format-640x480.png) | ![Full-screen playback](docs/img/fullscreen-720x720.png) |
| 0.4.0: Settings > Format on a Pi 4B profile, 640x480 | Full-screen playback with the overlay shown (0.3.0), 720x720 |
| ![Camera controls edit page](docs/img/controls-edit-640x480.png) | ![Microphone page](docs/img/microphone-640x480.png) |
| 0.4.0: a control's edit page (white balance), 640x480 | 0.4.0: the Microphone page with the meter, 640x480 |
| ![Sound input page](docs/img/sound-input-640x480.png) | ![Recording with the meter](docs/img/recording-meter-640x480.png) |
| 0.4.0: Settings > Sound input with a Bluetooth headset, 640x480 | 0.4.0: recording with the meter and the Sound on lamp, 640x480 |

![Settings, portrait 480x640](docs/img/settings-480x640.png)

Settings, portrait 480x640.

![Sound input, 320x480](docs/img/sound-input-320x480.png)

0.4.0: Settings > Sound input on a 320x480 screen (the 480x320 panel turned upright).

## Key features

- **Photos** are the camera's own JPEG with an EXIF block (no location), up to every MJPEG size the camera offers.
- **Movies** are **H.264** in a fragmented MP4 (0.2.0: the board's hardware encoder where it has one, else x264;
  about 1 to 4 GB per hour) or the camera's MJPEG frames copied without re-encoding in MKV (large), with AAC sound either way;
  **Settings > Format** picks one of them (one row: codec and size; each board lists what it can do, with OK / Borderline /
  Too slow); split at 4 GiB, with a disk guard, a format chip beside the timer, a "falling behind" question that offers MJPEG
  copy, and repair of a scene cut by a crash or power loss (an MP4 is trimmed to its last complete fragment).
- Self-timer (3, 5 or 10 s), camera chooser, sound input chooser (camera microphone, any capture card, a Bluetooth headset, or none),
  exposure steps on cameras with manual exposure.
- **Camera controls (0.4.0)**: exposure, white balance, zoom (digital, where the camera has it) and power line, only the ones the
  camera has, applied live and kept per camera. **Microphone (0.4.0)**: level meter, input level, soft gain, mute, low cut and
  limiter, and a meter and a mute on the recording screen.
- **Scenes**: list, play, review, rename, lock, delete, copy to a USB drive.
- **Private**: no network code. The camera and microphone are open only while needed.

## Install

Settings > Apps > Available > VHS, or by hand: `sudo apt install ./vhs_0.3.0_arm64.deb` (amd64: `vhs_0.3.0_amd64.deb`;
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
| Mute the microphone while recording (0.4.0) | M | a tap on the Sound on lamp or the meter |
| Settings | S | Settings |
| Camera controls (Settings > Camera controls): edit a control | Enter; `-` `+` a step, Up / Down a big step, A Auto, D Default | the row, the step buttons, **Default**, **Reset** |
| Microphone (Settings > Microphone): level, gain, switches | Left / Right step, Enter flips a switch | the minus and plus buttons, the switch rows |
| Scenes: options of a row | Ctrl+O | hold the row 1.5 s |
| Playback: pause, seek | Space, Left / Right (Shift: 30 s) | Pause / Play, the seek bar |
| Playback: volume | Up / Down or `+` / `-` | "-" and "+" |
| Playback: full screen (0.3.0) | F | Full screen, or a double tap on the picture |
| Full screen: back to the windowed player | Esc, or F | Close (the cross) or Window |
| Full screen: show the overlay (it hides 3 s after the last input while playing, stays while paused) | any key | any tap |
| Full screen: play / pause, seek 5 s, volume | Space or Enter, Left / Right, Up / Down | Pause / Play, -5 s / +5 s, the seek bar, "-" / "+" |
| Format page (Settings > Format): move, set the format and go back | Up / Down, Enter or Right (a Too slow row does nothing) | one tap on a row |
| "Recording is falling behind" (H.264 scenes): Cancel keeps the format, Switch goes on in MJPEG | Left / Right / Tab move the ring, Enter presses the focused button (Cancel is focused first), Esc = Cancel | Cancel / Switch |
| Back; at the root, quit | Esc | the header's Esc |

[All keys, pages and settings](docs/USER-GUIDE.md).

## Known limits

- **H.264 recording (0.2.0) was tested on a board on one Pi 4B only** (hardware encoder, 720p; the 30 minute run and the
  repair of a scene cut by a power pull). **Not tested on a board:** touch on the Format page, the "Recording is falling
  behind" dialog, the Borderline and Too slow rows (B16: Pi 3A+, Zero 2 W), the clap and sound sync, the x264 path on a
  Pi 5 or a HackBerry, the YUYV path (the Zero 2 W's 640x480 default), and builds against FFmpeg 7.x headers. MJPEG copy is large (720p measured at about 5.7 to 12.6 GB per hour). **Full-screen playback (0.3.0) was tested on a board on one Pi 4B (800x480) only, by key. Not tested on a board:** all touch (double tap, seek drag, the Close cross, the Full screen button), a 2 minute sound run across many switches, the overlay's output-name line, any other board (Pi 3A+, Zero 2 W, Pi 5, HackBerry), and the sanitizers after the last seek fix; the owner's touch tests are pending. No software zoom (0.4.0: the camera's own digital zoom
  only), no converting a scene. Full screen is for movies only: the live view does not go full screen.
- **0.4.0 board test, and what it did not cover.** Tested on a board: one Pi 4B (seveninch, 800x480) with a Logitech C270, by key and by
  the Controller (PASS, final check on the board-seveninch3 build); the source of the published package is that build apart from the version
  strings. **Not tested on a board:** touch on all the new pages (Camera controls, the edit page, Microphone, Sound input, and the recording
  meter, the Mic muted tag and the Sound on lamp), zoom and the UGREEN FineCam, a Bluetooth headset (call mode, 16 and 8 kHz), real CJK
  glyphs in a card's name, the Pi 3A+ and Zero 2 W, the small panels (480x320, 320x480) on hardware, and the Pi 5 and HackBerry paths.
  Known limits: **exposure hunting** (a step runs a feedback loop of up to 6 writes on the measured picture; B79), and the Settings
  row "Camera controls" beside "Changed" is cut with dots at narrow sizes (accepted). Follow-ups that belong to the launcher's toolkit, not
  to this app: a two-line row, a label size per row, a trailing width on Info rows. [Board protocol](tests/BOARD-TESTS.md).
- A camera that sends YUYV only gives a live view and nothing else. Raspberry Pi CSI cameras are not listed.
- On the Pi 3A+ and Zero 2 W, moving the FineCam's switch needs a replug or a restart.
- Several board tests have not been run ([status](docs/USER-GUIDE.md#requirements)).
- [Full list](docs/USER-GUIDE.md#known-limits-030).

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
source package `ffmpeg`); since 0.2.0 the H.264 encoder is the system library's own, x264 (GPL-2.0-or-later, inside
libavcodec as Debian builds it) or its V4L2 hardware encoder, and VHS ships no codec code. Programs run when present: `udisksctl` (udisks2) for the drives and `vcgencmd` (Raspberry Pi
firmware tools) for the supply flags. Fonts: the launcher's, read at run time, none shipped. The camera code, the
conversions and the pages are the app's own; the sound output, drive and copy code come from this repository's Vinyl
0.3.0, the naming, journal, repair, ALSA capture and file helpers from Cassette (same author, MIT); since 0.4.0 also Cassette's audio processing (gain, high-pass, limiter, level meter). Full text:
`root/usr/share/doc/vhs/copyright`.
