# VHS (`vhs`)

A camcorder for CyberdeckZero Launcher boards and USB cameras: live view of the whole frame, photos, movies with sound,
playback and copy to a USB drive. Version **0.9.1** (fixes for the network camera on its own network,
[CHANGELOG](docs/CHANGELOG.md); 0.9.0 was the network camera: a XIAO ESP32S3 Sense with its own firmware, over Wi-Fi; 0.8.0 was
Edit and Merge, Screen off during a time-lapse, the capture mode remembered; there is no 0.7.0; 0.6.0 was time-lapse and more camera
controls, 0.5.0 the convert queue, 0.4.0 camera and microphone controls), category Tools, MIT, arm64 and amd64. Any
screen size (portrait layout from 320x480); needs a UVC camera that sends MJPEG, or the network camera. Made for the UGREEN FineCam; the
Logitech C270 is tested too. The board test of 0.1.3 was OK on the `ee524a5` build (owner, 2026-11-29); the published
`a19b03ee` packages have no recorded board test.

**New in 0.9.0:** a **network camera**, a Seeed XIAO ESP32S3 Sense running the
[`vhs-netcam`](https://github.com/OSRdesign/vhs-netcam) firmware, as a camera source beside the USB cameras
([below](#network-camera-090)).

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
| ![Convert page, 720x720](docs/img/convert-720x720.png) | ![Queue page, 640x480](docs/img/queue-640x480.png) |
| 0.5.0: the Convert page (targets, Speed, Original, the bar with Convert), 720x720 | 0.5.0: the Queue page with a converting and a waiting job, 640x480 |

![Settings, portrait 480x640](docs/img/settings-480x640.png)

Settings, portrait 480x640.

![Sound input, 320x480](docs/img/sound-input-320x480.png)

0.4.0: Settings > Sound input on a 320x480 screen (the 480x320 panel turned upright).

**Network camera (0.9.0).** The same headless harness, with a fake network camera and made-up names and
addresses (Garden cam, Porch cam, 192.168.1.50); not board screenshots.

| | |
|---|---|
| ![Camera page, 800x480](docs/img/camera-picklist-800x480.png) | ![Add camera, 800x480](docs/img/netcam-add-800x480.png) |
| Settings > Camera: USB cameras, saved network cameras with their state, 800x480 | Add camera: cameras found on the network, 800x480 |
| ![Pairing, 800x480](docs/img/netcam-pairing-800x480.png) | ![Network camera page, 800x480](docs/img/netcam-page-800x480.png) |
| Pairing: the 60 s countdown while you hold BOOT, 800x480 | A network camera's own page, 800x480 |
| ![The chip with the Wi-Fi bars](docs/img/netcam-chip-800x480.png) | ![Recording while the camera is away](docs/img/netcam-rec-waiting-800x480.png) |
| The camera chip of a network camera, 800x480 | Recording while the camera is away: the amber tag, 800x480 |

![Format page for a network camera, 640x480](docs/img/format-network-640x480.png)

Settings > Format with a network camera: the rate note on each row, 640x480.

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
  camera has, applied live and kept per camera; 0.6.0 adds every other control the camera reports (Focus, Brightness, Contrast,
  Saturation, Sharpness, Gain, Backlight and the rest, 24 rows at most). **Microphone (0.4.0)**: level meter, input level, soft gain, mute, low cut and
  limiter, and a meter and a mute on the recording screen.
- **Scenes**: list, play, review, edit, merge, rename, lock, convert, delete, copy to a USB drive.
- **Edit and Merge (0.8.0)**: Edit cuts a movie into pieces and trims its start and end; Merge joins movies recorded the same way (format,
  size, frame rate, sound) into one new scene, in the order you pick them. Both copy the frames without re-encoding, keep the originals
  unless you choose Replace original or Delete originals (each asks once more; a locked scene always stays), go on while VHS is hidden, and
  an edit or a merge cut short by a crash or a power loss is finished or undone at the next start.
- **Convert queue (0.5.0)**: a movie scene becomes a smaller H.264 file (H.265 or AV1 on a Pi 5 class board) in the background, one job at a time, paused by a
  recording, by heat and, if you ask, by the battery; the original stays unless you choose Replace original. The Pi 4B offers 720p and 1080p (hardware encoder, about 0.4 and 0.7 minutes of work
  per minute of video, measured), the Zero 2 W and Pi 3A+ also 640x480, the Pi 5 class 1080p and 720p plus H.265 and AV1 when FFmpeg has them; never larger than the scene. **Esc at the top page while a conversion goes asks first**
  ("A conversion is running. Keep it going in the background?": Keep going hides VHS like Super, Stop ends it; without multitasking "Leaving VHS pauses the conversion.": Stay / Leave). **To convert on a PC instead**, run
  `ffmpeg -i scene.mkv -c:v libx264 -crf 23 -c:a copy scene-h264.mp4` (tested on a scene of VHS; use the name and extension of your file).
- **Time-lapse (0.6.0)**: a third mode beside Photo and Video. One camera JPEG every 1 s to 30 min, by hand or for a time
  or a number of frames, copied into a 30 fps MJPEG movie (nothing decoded) that Scenes marks TIME-LAPSE; from a 30 s interval
  the camera sleeps between shots. Needs a camera that sends MJPEG; VHS must stay in front. 0.8.0: **Screen off during the run** (a
  set-up switch, where the launcher can switch the screen off) darkens the screen during a run every 30 s or more; a touch or a key lights it.
- **The mode is remembered (0.8.0)**: VHS opens in the mode you used last (Photo, Video or Time-lapse); a time-lapse never starts by itself.
- **Network camera (0.9.0)**: a Seeed XIAO ESP32S3 Sense with the `vhs-netcam` firmware sends picture and
  sound over Wi-Fi; VHS lists it beside the USB cameras, and photos, recording, time-lapse, Scenes, Edit and Merge work as with
  a USB camera. Paired by holding the camera's BOOT button; the Wi-Fi password is typed into the camera over USB, never into VHS.
  [Set-up and limits](docs/USER-GUIDE.md#network-camera-090).
- **Private**: VHS talks only to the network cameras you paired, on your local network, and sends nothing anywhere else.
  The camera and microphone are open only while needed.

## Network camera (0.9.0)

The camera is a **Seeed XIAO ESP32S3 Sense** (OV3660 sensor, PDM microphone) running **`vhs-netcam`**, a firmware of the same
author (MIT, a separate repository: https://github.com/OSRdesign/vhs-netcam). It streams JPEG frames, 16 kHz mono sound and its own clock on one
connection, so a recording keeps picture and sound in step.

1. **Wi-Fi, once, on the camera:** plug it into a PC (or the deck's Serial Console app), open its USB serial console and type
   `wifi add`; the network name and password are asked there and never shown. VHS never asks for a Wi-Fi password.
2. **Add it in VHS:** Settings > Camera > **Add network camera**. Pick the camera from the list found on the network, or
   **Enter an address**.
3. **Pair:** VHS shows a 60 s countdown; hold the camera's **BOOT** button for 3 seconds. VHS stores the camera's token and
   asks for a name.

Then the camera is a row of Settings > Camera (with its state: Wi-Fi, Camera network or Not reachable) and has its own page
(name, address, signal, speed, temperature, **Picture quality**, **Frame rate**, **Forget this camera**). If the camera drops off
the network during a recording, VHS waits up to 10 s ("Waiting for <name>"), fills the gap with silence and goes on; longer, or a
restart of the camera, ends the scene, which is saved.

**Limits:** one viewer at a time (a browser or another deck makes VHS wait: "<name> is in use by another device."); measured
with firmware 0.1.0, about 18-19 frames a second at XGA (1024x768) and 16-17 at HD (1280x720), less on a weak network; the
camera's own microSD recording is not used by VHS yet. A camera named in Chinese, Japanese or Korean shows boxes (VHS has no CJK
fallback font yet). **Privacy:** a remote camera with a microphone records other people: tell them. The camera's LED is lit while
it streams. **Security:** LAN-grade. The token is 128 random bits, sent on every request without TLS, so anyone on the same
Wi-Fi who can read the traffic can read it; a viewer URL with `?t=<token>` lands in browser history and logs.
Without a router, a deck with a second USB Wi-Fi adapter can join the camera's own network (two `nmcli` steps; board tests
B151 and B152 passed). If the camera restarts while the deck is on its network, the deck can stay "connected" without traffic for
minutes: `nmcli con up vhs-cam` (or the Wi-Fi stick out and in again) reconnects in seconds. A camera that streams for a while in a
warm room reaches 65 C and halves its frame rate by design (the firmware's thermal guard).
[Full guide](docs/USER-GUIDE.md#network-camera-090).

## Install

Settings > Apps > Available > VHS, or by hand: `sudo apt install ./vhs_0.9.1_arm64.deb` (amd64: `vhs_0.9.1_amd64.deb`;
apt installs the dependencies), `sudo dpkg -r vhs` to remove it. Your user needs the `video` group. Copy and paste need
launcher 0.10.12 or later. [All requirements](docs/USER-GUIDE.md#requirements).

## How to use

| Do | Key | Touch |
|---|---|---|
| Photo, or start / stop in Video mode | Space | the shutter |
| Start / stop a recording | R | the red button |
| Photo / Video / Time-lapse (0.6.0) | Tab | the mode button (Square screens: Photo, Video, Time-lapse) |
| Time-lapse: start / stop (0.6.0) | Space; R stops too (it asks nothing) | the shutter, the red button |
| Time-lapse: an extra picture while it runs (it counts as a frame) | | Shot now |
| Time-lapse: Interval, Stop after, Lock exposure and colour, Keep the single pictures, Screen off during the run (0.8.0) | S in Time-lapse mode; Up / Down, Enter (flips a switch), Esc | Set up, or Settings > Time-lapse |
| Time-lapse: leave during a run | Esc asks "Stop the time-lapse and save it?": Enter or Esc = Keep going, Right then Enter = Stop and save (VHS quits) | Keep going / Stop and save |
| "Time-lapse saved": close, or play the movie | Enter or Esc = OK, Left / Right / Tab move the ring | OK / Play |
| Next camera | C | the camera chip |
| A lone network camera's Camera page (0.9.0) | S, then Camera | the camera chip (Esc comes back to the live view) |
| Settings > Camera (0.9.0): use a camera, open a network camera's page | Up / Down, Enter or Space use the camera and go back; Right opens the page (on Add network camera: opens it); Left or Esc back | one tap on a row uses it (one tap, no longer two); the chevron of a network row opens its page |
| Pairing a network camera | Left / Right / Tab move between the buttons, Enter presses (Cancel, Try again); Esc cancels | Cancel, Try again |
| Exposure darker / brighter / Auto | `-` / `+` / 0 | the Exposure row |
| Mute the microphone while recording (0.4.0) | M | a tap on the Sound on lamp or the meter |
| Settings | S | Settings |
| Camera controls (Settings > Camera controls): edit a control | Enter; `-` `+` a step, Up / Down a big step, A Auto, D Default | the row, the step buttons, **Default**, **Reset** |
| Camera controls, the other controls (0.6.0) | Enter opens a number's page or a choice's list, flips a switch; on the page Left / Right a step, Up / Down five steps, A Auto, D Default | a tap on the row (a switch flips), the minus and plus buttons, **Auto**, **Default** |
| Microphone (Settings > Microphone): level, gain, switches | Left / Right step, Enter flips a switch | the minus and plus buttons, the switch rows |
| Scenes: options of a row | Ctrl+O | hold the row 1.5 s |
| Scenes: convert the selected movie (0.5.0; Capture's C is the next camera) | C (or Convert in the options sheet) | Convert in the options sheet |
| Scenes and Playback: edit the movie (0.8.0) | T (or Edit in the options sheet); on the Edit page Left / Right a frame, I / O Start / End, Enter Split, S Save, Esc back ([all keys](docs/USER-GUIDE.md#edit-the-options-sheets-edit-key-t-080)) | Edit in the options sheet |
| Scenes: merge movies (0.8.0) | M (or Merge in the options sheet); Enter or Space picks or drops a movie, M Merge, Esc Cancel ([all keys](docs/USER-GUIDE.md#merge-the-options-sheets-merge-key-m-080)) | one tap picks or drops a movie; Cancel / Merge in the strip |
| Convert page: pick a target, Speed, Original, start | Up / Down move (the last stop is the Convert button), Left / Right change a Speed or Original chip, Enter picks a row, presses a chip or Convert, Esc back | a tap on a row, a chip or Convert |
| Queue page (the pinned "Convert queue" row of Scenes): open a job, pause or resume it, cancel it | Up / Down, Enter (opens the job's sheet; on Pause all it pauses or resumes every job), P or R pause / resume the selected job, Del cancels it (a running job asks first: Y cancels, Enter or Esc keeps) | tap selects, a second tap opens the job's sheet |
| Playback: pause, seek | Space, Left / Right (Shift: 30 s) | Pause / Play, the seek bar |
| Playback: volume | Up / Down or `+` / `-` | "-" and "+" |
| Playback: full screen (0.3.0) | F | Full screen, or a double tap on the picture |
| Full screen: back to the windowed player | Esc, or F | Close (the cross) or Window |
| Full screen: show the overlay (it hides 3 s after the last input while playing, stays while paused) | any key | any tap |
| Full screen: play / pause, seek 5 s, volume | Space or Enter, Left / Right, Up / Down | Pause / Play, -5 s / +5 s, the seek bar, "-" / "+" |
| Format page (Settings > Format): move, set the format and go back | Up / Down, Enter or Right (a Too slow row does nothing) | one tap on a row |
| "Recording is falling behind" (H.264 scenes): Cancel keeps the format, Switch goes on in MJPEG | Left / Right / Tab move the ring, Enter presses the focused button (Cancel is focused first), Esc = Cancel | Cancel / Switch |
| Back; at the root, quit (with a conversion running or waiting: the question "A conversion is running." Keep going / Stop, or "Leaving VHS pauses the conversion." Stay / Leave: Left / Right / Tab move the ring, Enter presses the focused button, Esc = Keep going / Stay) | Esc | the header's Esc |

[All keys, pages and settings](docs/USER-GUIDE.md).

## Known limits

- **H.264 recording (0.2.0) was tested on a board on one Pi 4B only** (hardware encoder, 720p; the 30 minute run and the
  repair of a scene cut by a power pull). **Not tested on a board:** touch on the Format page, the "Recording is falling
  behind" dialog, the Borderline and Too slow rows (B16: Pi 3A+, Zero 2 W), the clap and sound sync, the x264 path on a
  Pi 5 or a HackBerry, the YUYV path (the Zero 2 W's 640x480 default), and builds against FFmpeg 7.x headers. MJPEG copy is large (720p measured at about 5.7 to 12.6 GB per hour). **Full-screen playback (0.3.0) was tested on a board on one Pi 4B (800x480) only, by key. Not tested on a board:** all touch (double tap, seek drag, the Close cross, the Full screen button), a 2 minute sound run across many switches, the overlay's output-name line, any other board (Pi 3A+, Zero 2 W, Pi 5, HackBerry), and the sanitizers after the last seek fix; the owner's touch tests are pending. No software zoom (0.4.0: the camera's own digital zoom
  only). Full screen is for movies only: the live view does not go full screen.
- **0.4.0 board test, and what it did not cover.** Tested on a board: one Pi 4B (seveninch, 800x480) with a Logitech C270, by key and by
  the Controller (PASS, final check on the board-seveninch3 build); the source of the published package is that build apart from the version
  strings. **Not tested on a board:** touch on all the new pages (Camera controls, the edit page, Microphone, Sound input, and the recording
  meter, the Mic muted tag and the Sound on lamp), zoom and the UGREEN FineCam, a Bluetooth headset (call mode, 16 and 8 kHz), real CJK
  glyphs in a card's name, the Pi 3A+ and Zero 2 W, the small panels (480x320, 320x480) on hardware, and the Pi 5 and HackBerry paths.
  Known limits: **exposure hunting** (a step runs a feedback loop of up to 6 writes on the measured picture; B79), and the Settings
  row "Camera controls" beside "Changed" is cut with dots at narrow sizes (accepted). Follow-ups that belong to the launcher's toolkit, not
  to this app: a two-line row, a label size per row, a trailing width on Info rows. [Board protocol](tests/BOARD-TESTS.md).
- **The convert queue (0.5.0)**: board-tested on one Pi 4B (seveninch, 2026-12-05, hardware encoder, 720p and 1080p, by key: the times above are measured there). **Not tested on a board:** touch on the Convert and Queue pages; the Zero 2 W and Pi 3A+ (x264 and Fast, and their times, which are plan 5.2's estimates); the battery row "Only while charging"; H.265 and AV1 on a Pi 5 class board; real CJK glyphs in a scene name; the heat of a long conversion on a Zero 2 W; the disk floor. Toasts while VHS is hidden: VHS sends them, but the launcher shows nothing over its idle clock (a follow-up request for the launcher, "show a pending toast over the idle clock"; not in 0.5.0).
- **Time-lapse and the other camera controls (0.6.0)**: the board test of the draft.1 package passed on one Pi 4B (seveninch, 2026-12-13;
  protocol B99 to B112 in [BOARD-TESTS](tests/BOARD-TESTS.md)); the two fixes made after it (the number of a greyed Gain, the space estimate)
  are tested on the PC. Lock exposure and colour turns the camera's automatics off after the first picture (a camera may jump to an older
  value). A run goes on only while VHS is in front: hiding or closing VHS ends the run and makes the movie.
- **0.8.0: the remembered mode, Screen off, Edit and Merge.** The remembered mode passed its board test B113 on seveninch (2026-12-13,
  with the 0.6.1~draft.1 package; by the mode button, Tab not tested). Screen off during the run was board-tested on seveninch (B114 to
  B121) with one defect, a key right after the screen went off could leave it dark; fixed, PC-tested only; B120 needs a board
  without `screen`. **Edit and Merge** passed their board tests B122 to B131 on seveninch with the C270 (2026-12-14, the 0.8.0~draft.1 package); not
  tested there: the clap's sound sync, the refusal of a 1080p scene and a disk that fills during a save. Limits: an H.264
  scene is cut at its key frames (about every second); H.265, AV1 and `.mov` scenes cannot be edited or merged; a middle piece cannot be
  dropped in one save (split around it, save, delete that piece); only scenes of the same format, size, frame rate and sound merge; with
  Split long scenes Off, a merge over 4 GiB on a FAT card or drive is not refused beforehand (it fails at 4 GiB and keeps nothing).
- **The network camera (0.9.0)** passed its board tests B132 to B152 ([BOARD-TESTS](tests/BOARD-TESTS.md)) on seveninch with
  the owner's XIAO ESP32S3 Sense (2026-12-16 and 2026-12-17, the 0.9.0~net1 to ~net3 test packages, run without the owner by the
  camera), except the steps that need someone there: the clap sync (B136, B137, B139) and the picture-to-sound calibration (B138), Edit
  and Merge by touch (B143), a LiPo cell (B148), a USB camera beside it (B149), the routerless set-up with a second Wi-Fi adapter
  (B151, B152) and the chip of a lone network camera (B153). The published packages are not board-tested. 0.9.1: the routerless
  set-up passed B151 and B152 on seveninch (2026-12-17, builds based on 0.9.0~net3); B153 to B155 are the owner's, with a 0.9.1
  test build.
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
0.3.0, the naming, journal, repair, ALSA capture and file helpers from Cassette (same author, MIT); since 0.4.0 also Cassette's audio processing (gain, high-pass, limiter, level meter). The network
camera code (0.9.0: the stream reader, the HTTP client, mDNS, pairing, the fake camera of the tests) is the app's own, written to
the `/av` protocol and HTTP API of the `vhs-netcam` firmware (`PROTOCOL.md` and README of https://github.com/OSRdesign/vhs-netcam;
same author, MIT); no code of the firmware is copied or shipped and no new library is linked. Full text:
`root/usr/share/doc/vhs/copyright`.
