# VHS: development

Code, design, build and test notes. [Back to the README](../README.md). Rules for every app: [APP-GUIDELINES](../../../docs/APP-GUIDELINES.md).

## Design

Phase P1 of the launcher repo's report 062 (0.2.0 adds P2a: H.264 recording and the Format page, below). Kind: a native `cp0_lvgl` app (kind A of the guidelines): its own screens,
touch and keys; the owner's words for it: "basically VHS is like cassette for videos (+ it can take photos)", so it
shares Cassette's naming, journal and repair, and Vinyl's drives and sound output.

## Layouts

The top band is the launcher's: the toolkit's header with the title, the Esc and the shared status strip; REC, the lamp and
the countdown live in the body. The canvas draws 480x320 and 320x480; the other screens (640x480, 800x480, taller
portrait) use the same layout rules. The Square class (the HackBerry's 720x720, and 480x480, 640x640 and the like) has its
own layout, drawn at 720x720 and scaled by the panel (k = side / 720): the picture across the panel (688x440 at 720), then
one control row 120 px high (Photo and Video stacked at the left, the chosen mode with an amber ring; the shutter in the
middle; Scenes with its count and Settings stacked at the right; while recording, "Photo now" takes the left column) and a
40 px status line (the camera and its format at the left, the key hints at the right). The type there is 20 px at the
smallest (3 mm at 6.7 px/mm), 24 px for body text, 26 px on buttons and 28 to 34 px for names and the REC time; touch
targets are 56 px at 720 and never under the launcher's TARGET. Below 720 the sizes shrink in proportion (never under
12 px). Scenes, the options sheet, playback, the photo review, the dialogs and Settings follow the same scale; details in
[`docs/decisions.md`](decisions.md) (2026-11-17).

## H.264 recording and the formats (0.2.0, P2a)

- **The badge table is data** (`src/core/modes/formats.cpp`, `candidate_table()`): one row per encoder candidate (hardware,
  x264 veryfast / ultrafast, MJPEG copy) with a badge per board class (Zero 2 W, Pi 3A+, Pi 4B, Pi 5 and CM5, other), seeded with
  plan 16.3's measured numbers and each row's evidence in its `basis`. The class comes from the device tree's `compatible` list
  (`soc.cpp`, a table: no board name in logic); the hardware encoder is found by its node (`codec_caps.cpp`). A format row is the
  one candidate the board uses (hardware when the node is there, else the best software badge); Unknown is not listed, Too slow is
  listed and not selectable.
- **Recording**: `record/video_encoder.*` (libavcodec through the `AvLibs` table: `libx264` or `h264_v4l2m2m`; the input is the
  camera's MJPEG, decoded by libavcodec's own decoder in one thread, or packed YUYV; both go through `record/pixconv.*` to I420 in
  the video range, no libswscale; the encoder's time base is 1 / fps and the frames' slots are strictly increasing, so the
  hardware encoder's rate control sees the real frame rate), `record/mkv_writer.*` (`MkvMuxer` writes MKV or, for H.264,
  `mp4` with `+frag_keyframe+empty_moov+default_base_moof+delay_moov` and fragments of 2 s at least cut at a keyframe, a GOP of
  1 s), `record/recorder.*` (the encoder runs on the writer thread; the writer takes frames from the ring only while its own
  list has room, so a slow encoder fills the ring and the ring drops, counted, never the memory). `delay_moov` makes the moov
  come with the first fragment, which a hardware encoder's missing extradata needs; a cut before it leaves nothing to save.
- **Crash safety**: the journal as for MKV; `record/fmp4_repair.*` walks the top-level boxes with positional reads and trims the
  file to the end of the last complete `moof` + `mdat` (no FFmpeg, no remux; `journal.cpp` dispatches by the extension).
- **The watchdog** (`record/behind_watch.*`, pure, a fake clock in the tests): fed every 250 ms with the recorder's queue depth
  and drops; asks once, once more a minute after Cancel, never by itself. `Controller::behind_cancel / behind_switch`; Switch
  keeps the Video size held across the two scenes (a release and a new hold in a row race the capture thread's mode change).
  The scenes' `VHS_FAKE_BEHIND=ms` opens the question that long after REC (a stand-in for a slow encoder).
- **Settings migration**: `migrate_format()` at the first start (a settings file that existed without `format` is a user of
  0.1.3: MJPEG copy at `video_size`, hint `pending`; no file: the board default). UI: `ui/format_page.*` (rows from
  `format_rows()`, geometry `layout/format_layout.*`), `ui/behind_dialog.*`.
- **Test hooks** (the fake camera only): `VHS_SOC` takes a board class (`zero2`, `pi3`, `pi4`, `pi5`, `other`) as well as the SoC
  names; `VHS_FAKE_HW=1` says the board has the hardware encoder; `VHS_SET format=h264:1280x720,format_hint=pending`;
  `VHS_DEMO_SCENES=h264` makes a demo folder with H.264 scenes. The hardware encoder cannot run on the PC: a board whose node is
  "there" (`VHS_FAKE_HW`) fails to open it, and the scene goes on as MJPEG copy (the app's own fall-back, tested).
- Tests: `tests/test_formats.cpp` (the table, rows per board, defaults, migration, the mode mapping, the watchdog, the layout),
  `tests/test_h264.cpp` (pixel conversion, box files, the recorder on the build box's x264, the repair), `tests/test_p2a_app.cpp`
  (the controller: first start, Format rows, an H.264 scene, the fall-back, Cancel and Switch); scenes `format-*`, `rec-h264`,
  `rec-behind`, `rec-behind-switch`, `scenes-h264` (each also `-small` at 480x320, 6.3 px/mm).

## Full-screen playback (0.3.0, P2b)

- **Pure rules** (`src/core/play/overlay/overlay.*`): `OverlayTimer` (3 s while playing, held while paused or a notice shows, the 2 s
  volume flash), `FormState` (windowed / full, what Esc does), `DoubleTap`, `seek_clamped`. **Geometry**
  (`src/core/layout/fullscreen_layout.*`): the overlay's two bands in canvas units, one or two rows of controls, every control TARGET
  high, no touch boxes overlapping; the windowed page's Full screen button is in `playback_layout.*`.
- **UI**: `src/ui/fullscreen_page.*` is one layer on the screen over the toolkit's page (which `VhsApp` hides while it shows): picture
  on black, an overlay container the app shows and hides, touch only (the keys are `VhsApp::playback_key`). The seek bar is
  `SeekScrub`. The layer listens to `LV_EVENT_PRESSING`, so that the harness does not count the picture as a control under the header.
- **Switch**: `Controller::playback_set_box` (see decisions.md, "Decode path"). Nothing is reopened.
- **Test hooks** (the fake camera only): `VHS_FAKE_SYSVOL=50@0,70@6000` (the launcher's volume at each time, ms after a movie opens);
  `ControllerConfig::facts_io` injects the status file reader in unit tests.
- Tests: `tests/test_fullscreen.cpp` (group `fullscreen`); scenes `fullscreen*` (the walk by touch, `-h264`, `-esc`, `-enter`, `-keys`,
  `-volume`, each in the QA sizes, `-small` at 480x320 and `-narrow` at 320x480). Scenes assert `expect notext "Esc"` in full screen (the
  header is hidden) and `expect esc` in the windowed states around it.

## Camera and microphone controls (0.4.0, P2c and P2d)

- **Camera controls.** `camera/basic_controls.*` reads white_balance_temperature (with its switch), zoom_absolute and power_line_frequency by
  control ID through the V4l2Api (QUERYCTRL, QUERYMENU, G_CTRL); `camera/controls_model.*` is the pure model of the page (what is available,
  the value texts, ranges, steps, the inactive switch, Default and Reset as lists of writes, what is saved: only what the user changed);
  `camera/camera_store.*` is `cameras.json` (keys, atomic write, migration, tolerant read); `core/layout/edit_layout.*` is the edit page's geometry.
  The capture thread (`Capture`) reads the controls at every open, writes the saved ones (`CaptureConfig::saved_controls`), takes the page's steps
  (`set_controls`: written in order, then read again so the inactive flags follow the Auto switch) and publishes `status().basic`. The Controller
  (`controller_controls.cpp`) keeps one `ControlsModel` per camera (read live, or by opening the node while Settings shows and the camera is
  released) and saves at every step; Exposure is the Photo-mode row's own setting (`exposure_set`), restored from the file when the camera opens
  and its picture has a luma. UI: `ui/rows_page.*` (the one list page of the Controls list, the Power line list, the Sound input chooser and the
  Microphone page), `ui/edit_page.*`, `ui/vhs_app_controls.cpp`.
- **Microphone.** `audio/dsp/*` is Cassette's processing (copied, namespace vhs; the one VHS change is `ProcessingSink::set_mute`: zeros of the same
  length before the filters); the recorder's audio goes `AudioCapture` (or `BtInputCapture`, `audio/bt_capture.*`) into the `ProcessingSink` into the
  recorder; `audio/mic_level.*` is the card's level as a percent; `audio/sound_input.*` builds the chooser's rows and the plan (`SoundPlan`:
  camera microphone, card, Bluetooth, none) and `play/pulse/bt_input.*` (Cassette's, through Vinyl) the Bluetooth model; `SoundLevel::set_muted`
  keeps a mute from counting as silence. UI: `ui/meter_view.*` (Cassette's 15 bars), `ui/vhs_app_mic.cpp` (the chooser and the Microphone page),
  the strip, the tag and the touch box in `ui/capture_page.*`; `controller_mic.cpp` (`mic_open`, `mic_set_*`, `rec_mute_toggle`, the Bluetooth scan
  through the launcher's facts and the sound server).
- **Test hooks** (the fake camera only): `VHS_FAKE_CTLS=exposure,wb,zoom,power[,power_auto,wb_no_auto]` (`none` clears) gives the fake camera
  those controls; `VHS_FAKE_CAMCTL=wb_auto=0,wb_k=3200,zoom=150,power=2,exposure=1` stands for its cameras.json entry; `VHS_FAKE_MIC=tone,usbaudio,level`
  adds the card "USB Audio Device" (`usbaudio-silent` gives exact zeros) and a capture level control (`level`) to the fake sound system;
  `VHS_FAKE_BT="Evolve 80,Beats Fit Pro:off"` is a fake sound server with headsets (`:off`: paired, not connected; the facts come from fake
  status files) and a 440 Hz tone for the streams; `VHS_DEBUG_METER=1` and `VHS_DEBUG_EDIT=1` add small labels ("meter N peak P muted M", "edit
  live|greyed buttons 1011") because the harness cannot read pixels.
- Tests: `tests/test_p2c.cpp` (group `p2c`), `tests/test_p2d.cpp` (group `p2d`); scenes `camera-controls*`, `sound-input*`, `mic-page*`,
  `sound-input-cjk*` (a card named in Chinese, Japanese and Korean: the harness font draws boxes, the scene checks the layout), `lifecycle-mic` (hide and show on the Microphone page), `rec-meter*`, `rec-muted-start*`, `rec-silence-named*`, `rec-bt*` (each also `-small` at 480x320 and `-narrow` at 320x480).
- **List text.** `core/layout/list_text.hpp` (pure: the `ListText` struct, `fit_px`) and `ui/list_text.hpp` (fills it from the toolkit's comfortable list
  layout and the CAPTION token, measures with LVGL) are the one source of the text sizes of every list row (Settings, Format, Camera controls,
  Power line, Sound input, Microphone, the edit page): label `text_px`, value / detail / warning `value_px`, section head `section_px`, badge and mark
  `value_px` and CAPTION at least, range and small text CAPTION (14 px at least); a label shrinks only on overflow, down to `value_px`. The
  layouts (`format_layout`, `edit_layout`) take the sizes as inputs and derive the heights from them; the app logs them at start
  (`[vhs] list text: ...`). Rule and table: `docs/decisions.md`, "One text size per kind of row". Scenes `list-text*` assert equal px across the pages
  with the harness commands `pxmark` / `expect samepx`.
- Packages carry no build path: the cross builds pass `-ffile-prefix-map` and `-fdebug-prefix-map` in `CONFIG_TOOLCHAIN_FLAGS` (the home folder to
  `/build`, `/mnt/c/CLAUDE/zero7` to `/src`) as 0.2.0 and 0.3.0 did, and `strings -a` of the binary is checked for `osrde` and `/home/`.

## The convert queue (0.5.0, P3a)

- `src/core/convert/targets.*` (pure): the targets per board class, what a source is offered, the cost table (plan 5.2 split into decode and encode), the time and size
  phrases, the picker's model (`picker_model`: every rule of the owner's rulings of 2026-12-05), the ffmpeg line for a PC. `queue.*` (pure, a fake clock): the job state
  machine, the holds, `plan()`, the file `queue.json`, the row texts. `env.*`: thermal, power, disk and the worker's `nice 10` + idle I/O class, behind interfaces with fakes.
  `service.*`: the worker thread over a `ConvertEngine`; `engine.hpp`: the interface, `fake_engine.cpp`, `libav_engine.cpp` (the real one: decode, `scale.*`, `H264Encoder` with
  `FrameSrc::I420`, `MkvMuxer` with `MuxExtra` for MP4 of other codecs and copied AAC), `verify.cpp` (the check before Replace).
- **The queue file and the holds (D5):** `queue.json` stores a job's folder, name, label, result name, target, source facts, `fast`, `replace`, its state (`waiting`, `running`, `failed` + `error`) and, only for the user's own Pause,
  `"paused": true`. The holds a recording, the heat, the battery and the disk cause are **not persisted**: they describe the board at this moment, `Queue::plan()` finds them again at the next start (100 ms), and a stored one
  could only be stale. A job that was `running` comes back Waiting from zero with `closed` ("VHS was closed").
- **Esc with the queue active (D2):** `on_back` at the top page asks `leave_question(any_active, !closes_with_esc_)` (`core/convert/queue.*`, pure, tested): `Background` opens `leave_` (a second `BehindDialog`, words set by
  `set_texts`): Keep going sends "home" through `cdk::leave_to_home()` (the launcher hides VHS as Super does), Stop and Leave call `request_quit`; `Pause` is the same dialog worded "Leaving VHS pauses the conversion." (Stay / Leave).
  The harness has no `expect` for what the app sent the launcher: the scenes check the dialog, the focus, Esc, Enter, a tap and the quit.
- **Pi 4B rates (D1):** `kPi4Hw` in `core/convert/targets.cpp` holds the measured 0.4 / 0.7 minutes per minute (comment: the runs). `queue.cpp` `job_line` takes the "left" from the job's own elapsed time and frames done once 2 % and 2 s are
  there; `left_phrase` reads to 5 seconds under 5 minutes.
- The Controller (`app/controller_convert.cpp`) wires the service to the board, lays the queue over the scenes list (`SceneRow::conv*`, the pinned `queue` row) and turns events into
  toasts (the launcher's `toast` verb while hidden). UI: `ui/convert_page.*` (the Convert page and the Queue page, one class), `ui/vhs_app_convert.cpp`, `SceneSheet::open_job`.
- **Test hooks** (the fake camera only): `VHS_FAKE_CONVERT` (`ControllerConfig::fake_convert`): `total`, `hold` (stall at a frame: a job "at 42 %"), `sleep`, `fail`, `full`, `size`,
  `temp`, `power=battery|mains`, `nobattery`, `disk`, `caps=none|x265|av1|x265+av1`, `dur` (seconds), `src=WxH`, `open_delay`, `seed=Name:state[:min[:WxH]]|...`; `VHS_SET convert_to=...,convert_only_charging=1`.
- Tests: `tests/test_p3a.cpp` (group `p3a`); scenes `convert-*` (each also `-small`, `-narrow`); `convert-leave*` (the Esc question with a lifecycle) and `convert-leave-pause*` (without).
  Scenes `convert-cjk*` (CJK scene names on the Convert page, the Queue page, the job's sheet and the question) and `convert-hidden` (a conversion that finishes while VHS is
  hidden; lifecycle) were added by the design QA pass. The Convert page logs `[vhs] convert controls:` with the drawn size of each chip and of the Convert button.
  `fit_dialog_buttons` (`ui/vhs_app_convert.cpp`) sizes a toolkit dialog's buttons to their text.

## Build and test

```sh
wsl -e sh apps/vhs/tests/run.sh                         # the unit tests (-Werror, fake camera)
wsl -e sh apps/vhs/tests/run.sh SAN=address,undefined   # the same under the sanitizers
wsl -e sh apps/vhs/tests/run.sh SAN=thread              # the same under the thread sanitizer
wsl -e sh apps/vhs/tests/abi/run.sh [root]              # the hand-written FFmpeg ABI against the 61 and 62 header sets
wsl -e sh apps/vhs/build.sh host                        # harness, unit tests, the headless scenes (VHS_FAKE), sheets
wsl -e sh apps/vhs/build.sh cross                       # the arm64 binary; --arch amd64 for PCs
python tools/make_registry.py --only vhs --out <folder> # a local .deb (not published); --arch amd64 for PCs
```

`vhs --list`, `vhs --selftest` and `vhs --bench` run without a screen (the cameras and their modes, a self-test, a
capture benchmark); `VHS_STATS=1` makes the stats line come every second instead of every 10 s. Board protocol:
[`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md). Decisions and the owner's rulings: [`docs/decisions.md`](decisions.md).

## Screenshots

`docs/img/` holds frames cut out of the headless harness's renders (fake camera); recording, format, scenes and settings are from the 0.2.0 scenes (rec-h264, format-pi4, scenes-h264, settings-qa); the older frames: the capture, recording and
settings frames from the 0.1.2 camera chooser sheets; the Scenes and options frames from the 0.1.1 square
layout sheets; `playback-720x720.png` (the windowed page with its Full screen chip) and `fullscreen-720x720.png` (the overlay shown)
are the 0.3.0 scenes `playback-square` (720x720 at 6.68 px/mm, shot 02) and `fullscreen` (720x720 at 10.0 px/mm, shot 02). The app has no `screenshots/` folder, so the Store lists none.
