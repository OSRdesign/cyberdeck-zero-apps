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

## Build and test

```sh
wsl -e sh apps/vhs/tests/run.sh                         # the unit tests (-Werror, fake camera)
wsl -e sh apps/vhs/tests/run.sh SAN=address,undefined   # the same under the sanitizers
wsl -e sh apps/vhs/tests/run.sh SAN=thread              # the same under the thread sanitizer
wsl -e sh apps/vhs/tests/abi/run.sh [root]              # the hand-written FFmpeg ABI against the 61 and 62 header sets
wsl -e sh apps/vhs/build.sh host                        # harness, unit tests, the headless scenes (VHS_FAKE), sheets
wsl -e sh apps/vhs/build.sh cross                       # the arm64 binary; --arch amd64 for PCs
python tools/make_registry.py --only vhs --out <folder> # a local draft .deb (not published); --arch amd64 for PCs
```

`vhs --list`, `vhs --selftest` and `vhs --bench` run without a screen (the cameras and their modes, a self-test, a
capture benchmark); `VHS_STATS=1` makes the stats line come every second instead of every 10 s. Board protocol:
[`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md). Decisions and the owner's rulings: [`docs/decisions.md`](decisions.md).

## Screenshots

`docs/img/` holds frames cut out of the headless harness's renders (fake camera); recording, format, scenes and settings are from the 0.2.0 scenes (rec-h264, format-pi4, scenes-h264, settings-qa); the older frames: the capture, recording and
settings frames from the 0.1.2 camera chooser sheets; the Scenes and options frames from the 0.1.1 square
layout sheets; `playback-720x720.png` (the windowed page with its Full screen chip) and `fullscreen-720x720.png` (the overlay shown)
are the 0.3.0 scenes `playback-square` (720x720 at 6.68 px/mm, shot 02) and `fullscreen` (720x720 at 10.0 px/mm, shot 02). The app has no `screenshots/` folder, so the Store lists none.
