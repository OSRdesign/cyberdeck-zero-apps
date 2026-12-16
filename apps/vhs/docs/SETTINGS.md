# VHS: settings and the files it keeps

## `~/.config/vhs/settings.json`

`$XDG_CONFIG_HOME/vhs/settings.json` when `XDG_CONFIG_HOME` is set; `VHS_SETTINGS` names another file (tests).
Written atomically (temporary file, fsync, rename) and only when a value changed. Read tolerantly: a missing or
damaged file means the defaults, a bad value means that key's default, numbers are clamped, and keys VHS does not know
are kept when it writes the file again.

| Key | Settings row | Values | Default |
|---|---|---|---|
| `folder` | Folder | the current folder or `~/VHS` (Cassette's rule: other folders by editing this file) | `~/VHS` |
| `prefix` | Name prefix | 1-24 of `A-Z a-z 0-9`, space, `_`, `-`; no space first or last; not starting with `.` | `scene` |
| `photo_mode` | Photo | `instant` (the next frame of the photo stream) or `light` (the stream switches for the photo); absent: by the board's SoC (Instant on BCM2712 / BCM2711 / BCM2837, Light elsewhere) | per SoC |
| `photo_size` | Photo size | `WxH` of a listed MJPEG size of the camera, at any rate (0.1.2: the 15 fps sizes such as 3264x2448 too; the row shows "3264x2448 (8 MP)" from 3 MP up, the file keeps `WxH`); absent: the largest at 30 fps | largest at 30 fps |
| `video_size` | (0.1.3: Video size; no row in 0.2.0: the Format row replaces it) | `WxH`; kept in the file; read once, at the first start of 0.2.0, to make a user of 0.1.3's format (`mjpeg:<video_size>`) | `1280x720` |
| `format` | Format (0.2.0) | `h264:1280x720`, `mjpeg:1920x1080`...: the codec and a landscape size (`modes/formats.hpp`); the camera's mode and the encoder follow from it. Absent in a file of 0.1.3: the first start of 0.2.0 writes it (a file that existed: `mjpeg:<video_size>`; no file: the board default). A stored format the board or the camera does not offer (a settings file copied to another board) is replaced in force by the default, the file keeps it | the board default: Zero 2 W `h264:640x480`, Pi 3A+ and Pi 4B `h264:1280x720`, Pi 5 and HackBerry `h264:1920x1080`, others `mjpeg:1280x720` |
| `format_hint` | hidden | `pending` (the row "Smaller files available" shows in Settings), `done` (opening the Format page or picking a format sets it); a new install starts at `done` | `done` |
| `convert_to` | Convert to (0.5.0) | a target id the board offers: `h264:640x480`, `h264:1280x720`, `h264:1920x1080`, `h265:1920x1080`, `av1:1280x720` (`core/convert/targets.hpp`); the Convert page starts with it (Replace original is never remembered) | the board's default (720p; 1080p on a Pi 5 class board), not written |
| `convert_only_charging` | Only while charging (0.5.0; battery boards only) | `true`: conversions wait while the board runs on its battery | `false`, not written |
| `convert_note_seen` | hidden | `true`: the one line "Conversions run only while VHS is open." of the Convert page was shown | not written |
| `timelapse_interval_s` | Time-lapse > Interval (0.6.0) | `1`, `2`, `5`, `10`, `30`, `60`, `300`, `600`, `1800` seconds; another number moves to the nearest | `5`, not written |
| `timelapse_stop` | Time-lapse > Stop after (0.6.0) | `hand` (By hand), `10min`, `30min`, `60min`, `120min`, `100frames`, `500frames`, `1000frames`; anything else is By hand | `hand`, not written |
| `timelapse_lock` | Time-lapse > Lock exposure and colour (0.6.0) | `true`: after the first picture of a run the camera's automatic exposure and white balance are turned off until the run ends | `false`, not written |
| `timelapse_keep` | Time-lapse > Keep the single pictures (0.6.0) | `true`: the pictures' folder stays beside the movie | `false`, not written |
| `timelapse_screen_off` | Time-lapse > Screen off during the run (0.8.0; the row only where the launcher offers `screen`) | `true`: a run every 30 s or more asks the launcher to switch the screen off 10 s after the last touch or key; a touch or a key lights it, the run's end lights it | `false`, not written |
| `capture_mode` | none: state, not a setting (0.8.0) | the capture mode last used: `video` or `timelapse`; absent for Photo. Written silently when you change the mode (Tab, the mode button; Square class: the three mode buttons write once); read at start (a file of 0.6.0 has none: Photo; an unknown value: Photo). Time-lapse only selects the mode, a run never starts by itself. No camera at start, or a camera that cannot record in the mode (YUYV only), opens in Photo without a toast and the file keeps the stored mode (as `format` does) until you change the mode | absent (Photo), not written |
| `self_timer_s` | Self-timer | `0` (Off), `3`, `5`, `10`; other numbers move to the nearest | `0` |
| `split` | Split long scenes | `true` (cut at `split_mib`), `false` (one file) | `true` |
| `output` | Playback output | Vinyl's output target: `""` Automatic, `bt:<MAC>`, `pulse:<sink>`, `alsa:<device>` | `""` |
| `split_mib` | hidden | 64..4096 (board test B26) | `4096` |
| `min_free_mb` | hidden | 100..100000: the disk floor (board test B30) | `500` |
| `camera_id` | Camera (0.1.2) | the camera remembered, by its stable id: `vid:pid:serial`, else `vid:pid@usb-path`, for a node that is not USB `sys:<sysfs device path>`, for a network camera (0.9.0) `net:<camera id>`; written by Settings > Camera, by the quick switch (chip, C) and, for a lone camera, as it is plugged in. A remembered camera that is not plugged in is not overwritten while two or more cameras are present (the first one is used and a toast says so) | none |
| `camera_name` | hidden | the remembered camera's name, for the "not plugged in" toast | none |
| `camera_sizes` | hidden | per camera id: `{"<id>": {"photo": "WxH", "video": "WxH"}}`, at most 16 (the oldest goes first). `photo_size` and `video_size` above are the sizes of the camera in use; a file of 0.1.1 (the one pair, no `camera_sizes`) keeps working: the pair belongs to the camera in use until a second camera is chosen, then it is stored for the camera that is left. A camera with no entry takes its best mode | none |
| `sound_input` | Sound input (0.1.2; the chooser page in 0.4.0) | `""` the Default (the camera's own microphone, else the first capture card, else none), `none` for No sound, `bt:AA:BB:CC:DD:EE:FF` for a Bluetooth headset (0.4.0: by its address), else Cassette's card descriptor `name|usb by-id|vid:pid` (the card's number is never stored; `0000:0000` is left out). A stored card or headset that is not there falls back to the Default with the toast "Sound input X is not here: using Default." | `""` |
| `mic_gain_db` | Microphone > Soft gain (0.4.0) | `0`..`24` dB in whole dB (Cassette's SOFT, applied before the encoder; clamped) | `0` (not written) |
| `mic_mute` | Microphone > Mic mute; M and the tag while recording | `true`: the microphone is muted (a muted scene starts muted); not written when false | `false` |
| `mic_low_cut` | Microphone > Low cut 80 Hz | `true`: 80 Hz high-pass | `false` |
| `mic_limiter` | Microphone > Limiter | `true`: peak limiter at -1 dBFS | `false` |
| `mic_levels` | Microphone > Input level | `{"<card key>": 80}`: the percent (0..100; a press moves 5 % or one step of the card, whichever is more) of that card's own capture control, written only for a card whose level you changed (at most 16), and written to the card again when it opens; a card never touched keeps the level it has. A headset has none | none |

Settings rows (0.1.2): **Camera** first, **Sound input** before Playback output. Camera opens a pick list (a tap selects, a second
tap chooses), scanned when Settings opens (the camera is released then); 0.9.0: a page of its own with the network cameras and Add
network camera, where one tap uses a camera. 0.4.0 adds **Camera controls** under Camera (only on a camera
that has a control; Default or Changed), and **Microphone** under Sound input (Default or Changed); **Sound input** is a page of its
own (the Format page's look: one tap picks a row and goes back).

The preview follows the mode (the owner's decision of 2026-11-15): Video mode streams the Video size, Photo mode the
Photo size (Instant) or the Light stream. Rows that change the stream apply when the camera opens again (the Settings
page releases the camera; leaving it reopens). Nothing can change while recording (the Settings button is dimmed).

## `~/.config/vhs/cameras.json` (0.4.0)

`cameras.json` next to `settings.json` (`VHS_CAMERAS` names another file, tests). The controls of each camera, saved at once when you
change one, only what you changed (a value equal to the camera's own default is not written, an untouched camera has no entry).
Written atomically, read tolerantly (a damaged file means no entries; a bad value drops that key; keys VHS does not know are kept,
at the top and in an entry). The saved values are written to the camera at every open, because a UVC camera forgets them when it
re-enumerates.

```json
{ "version": 1,
  "cameras": { "a108:2240:SERIAL": { "name": "UGREEN FineCam 1080P CM969", "wb_auto": false, "wb_k": 4600,
                                      "zoom": 150, "power": 2, "exposure": 1 } } }
```

| Key of an entry | Values | Control |
|---|---|---|
| `wb_auto` | `false` (only false is written: automatic is the camera's default) | White balance, the Auto switch |
| `wb_k` | Kelvin, in the camera's range | White balance (the number; written when Auto is off) |
| `zoom` | percent, 100..1000 | Zoom |
| `power` | the camera's menu value: `0` Off, `1` 50 Hz, `2` 60 Hz, `3` Auto | Power line |
| `exposure` | `-2`, `-1`, `1`, `2` stops (never 0: Auto) | Exposure (applied once the picture has a brightness to measure from) |
| `extra` (0.6.0) | an object: `{"brightness": 140, "focus_automatic_continuous": 0, "focus_absolute": 30}` | The other controls: the key is v4l2-ctl's name of the control (`brightness`, `contrast`, `saturation`, `sharpness`, `gain`, `gain_automatic`, `backlight_compensation`, `focus_absolute`, `focus_automatic_continuous`, `hue`, `horizontal_flip`, `color_effects`, ...), or `cid_` and the control's id in 8 lower-case hex digits for one VHS has no name for (`cid_00981901`); the value is the camera's own (a number, `0` / `1` for a switch, the menu value for a choice). Only changed values are written; the switches are written before the values; a value whose automatic switch stays on is not written; a value is clamped to the camera's range at every open (a menu value the camera does not list is skipped); a key for a control this camera does not report is skipped (and dropped at the next save of this camera, like the four). Keys inside `extra` that VHS does not know are kept. |

The key of the camera: `vendor:product:serial`; a camera without a serial is keyed by its by-id name (`by-id:usb-...`, the
`/dev/v4l/by-id` link without `-video-indexN`), else by its stable id (`vid:pid@usb-path`, `sys:...`). A camera is looked up under all
its keys; an entry found under another key is moved to the first one at the next save (the migration of an entry written before the
camera showed its serial). An entry without `version` is read as version 1. Delete the file (or one entry) to forget the changes:
**Reset** on the Controls page does the same for the camera in use.

## `~/.config/vhs/network-cameras.json` (0.9.0, not published)

The paired network cameras, next to `settings.json` (`$XDG_CONFIG_HOME/vhs/` when set; `VHS_NET_CAMERAS` names another file, tests).
**The token of each camera is kept here and nowhere else**: never in `settings.json`, never in a log line (the unit tests grep the
captured stderr for it). Written atomically with mode **0600**, and only when something changed. Read tolerantly: a missing or damaged
file means no cameras; an entry without an id or an address is left out of the list but kept in the file untouched; a bad value means
that field's default; keys VHS does not know are kept, at the top and in an entry. At most 16 cameras.

```json
{ "version": 1,
  "cameras": { "a1b2c3": { "name": "Garden cam", "host": "vhs-cam-b2c3", "address": "192.168.1.50", "port": 80,
                           "ap_address": "10.44.0.1", "token": "<32 hex digits>", "model": "XIAO ESP32S3 Sense",
                           "sensor": "OV3660", "fw": "0.1.0", "mode": "wifi", "added": 1765000000,
                           "quality": "normal", "frame_rate": 0 } } }
```

| Key of an entry | Values |
|---|---|
| (the entry's key) | the camera's own id (from `/info`, `POST /pair`, the mDNS TXT `id`); VHS knows the camera as `net:<id>`, the key `camera_id`, `camera_sizes` and `cameras.json` use, so its sizes and controls follow the camera whatever its address |
| `name` | the name given at pairing or on the camera's page (1 to 32 characters) |
| `host`, `address`, `port` | the camera's mDNS host name, its last address (updated when mDNS finds it elsewhere), the HTTP port (80) |
| `ap_address` | the address of the camera's own network (default 10.44.0.1), tried when the last address does not answer |
| `token` | the pairing token (128 bits as 32 hex digits); sent only in the `Authorization` header |
| `model`, `sensor`, `fw`, `mode` | facts from `/info`: the board, the sensor, the firmware version, `wifi` or `ap` (the row's state) |
| `added` | the time of the pairing (seconds since 1970) |
| `quality` | Picture quality: `high`, `normal`, `low` (absent: the camera's own value, else Normal) |
| `frame_rate` | Frame rate: `0` Fastest, `15`, `10`, `5` (absent: Fastest) |

Forget this camera removes the entry and its token; the camera's controls in `cameras.json` stay. Delete the file to forget every
network camera (each must then be paired again).

In `settings.json`, `camera_id` is `net:<id>` while a network camera is the remembered one; `camera_name` keeps its name for the "is
not reachable: using ..." toast.

**Permission:** `app.json` declares `"network": true` since 0.9.0 (with camera, microphone and additional hardware). VHS uses the
network only for the network cameras: HTTP to the saved cameras on the local network and one-shot mDNS queries while Add camera is
open. Nothing else.

**Calibration hook (board test B138, not a setting):** the environment variable `VHS_NET_VIDEO_BIAS_US` (microseconds) moves every
network-camera picture time earlier against the sound by that amount; the start-up line `[vhs] network cameras: picture times moved
N us earlier (VHS_NET_VIDEO_BIAS_US)` confirms it. Unset: 0.

## `~/.config/vhs/output-levels`

`$XDG_CONFIG_HOME/vhs/output-levels` when set; `VHS_OUTPUT_LEVELS` names another file (tests). Vinyl's per-output
volume state, kept in a file of its own (VHS has no queue or resume file):

```
v1
<percent>	<m|u>	<output key>
```

One line per output after `v1`, keyed by the output (`<percent>`, then `m` when VHS muted it itself, `u` otherwise):
- an output without a playback mixer (an ALSA card without a volume control): its software level, the one VHS plays at;
- an output with a mixer (a card's volume control, a sound server's sink): the level VHS last saw or set there. The
  mixer itself keeps the level in force; the line marks the output as known. At an output's first use (no line yet) a
  mixer or sink found at 0 % or muted starts at the level nearest 50 % and the volume line reads "Volume 50% (was
  off)"; a level above 0 is kept as found. Once the line exists VHS leaves a silent output alone.

Written atomically and only when a level or a mute changed (a press of "-" / "+", a first use); read tolerantly (a
missing or damaged file is a fresh start: no output known, the software levels at 100 %, nothing muted). At most 32
outputs are kept (the oldest goes first).

## Other files

| Path | What | Written |
|---|---|---|
| `<folder>/.counter` | the last scene number handed out (one counter for movies and photos) | atomically, at every new name |
| `<folder>/.locked` | the locked file names, one per line | atomically, by Lock / Unlock |
| `<folder>/.journal/<stem>.json` | a recording's journal (`open` while recording, `closed` after the trailer, `damaged` / `repaired` after the repair at start); 0.6.0: a time-lapse's journal has `"kind": "timelapse"`, `series` (the pictures' folder), `interval_s`, `keep` and, once the movie is made, `frames`; an open one is finished at the next start (the movie made from the pictures), a `damaged` one keeps its pictures | at every part, at the end; a time-lapse at its start and at its movie |
| `<folder>/<stem>/frame_NNNNN.jpg` | 0.6.0: a time-lapse's pictures (the camera's JPEGs, the Huffman tables added when missing); the movie `<stem>.mkv` is written as `<folder>/.<stem>.build.mkv` first, checked, then renamed | at every shot; deleted after the movie unless `timelapse_keep` |
| `~/.config/vhs/queue.json` | the convert queue: the jobs in order (the scene, its folder, the target, Fast, Replace original, the state waiting / running / failed, a pause by the user, the reason of a failure); written atomically when a job is added, started, paused, cancelled, failed or done, not for progress; a job that was running comes back waiting from zero | atomically |
| `<folder>/.<result>.part.mp4` | the result of a running conversion; deleted at the next start, at a cancel and at a stop; renamed to the result's name when complete, checked and synced | while a job runs |
| `<folder>/.<stem>.edit.mkv` or `.mp4`, `<folder>/.<stem>.merge.mkv` or `.mp4` (parts `.<stem>_p2.merge.mkv` ...) | 0.8.0: a piece of an edit or the result of a merge while it is written and checked; deleted at a failure or a cancel, renamed to its name by the commit; one left by a crash is deleted (or renamed, when the record lists it) at the next start | while an edit or a merge is saved |
| `<folder>/.edit-commit.json` | 0.8.0: the record of an edit's or a merge's commit (the renames, the originals to delete, the journals and the cache entries); removed when the commit is done; one left by a crash or a power loss is finished at the next start | atomically, before the renames |
| `~/.cache/vhs/index.json` | the scenes' metadata cache (duration, codec, size by name + size + mtime) | when the Scenes page found new files |
| `~/.cache/vhs/thumbs/<name>-<size>-<mtime>.raw` | a row's thumbnail in the display's format | once per file and size; deleted with the file |

`XDG_CACHE_HOME` moves the cache. The fake camera of the headless scenes (`VHS_FAKE`) never touches these: it uses a
folder and a cache next to the harness's state directory.
