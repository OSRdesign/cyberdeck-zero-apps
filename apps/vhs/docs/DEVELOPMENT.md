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

## Time-lapse (0.6.0, P3b)

- `src/core/timelapse/timelapse.*` (pure, LVGL-free): the intervals and the stop rules with their Settings ids, `TlSchedule` (shot k due at k intervals in "run ms";
  a late shot is not made up; "Shot now" counts without moving the schedule), the sleep and wake rules (`tl_should_sleep`: interval 30 s and more, the next shot more
  than 3 s away; `tl_should_wake`: 1.5 s before it), the space (`tl_space`: a run with a stop needs twice its pictures above the floor, by hand a warning under 100 MB;
  `tl_disk_stop` during a run), every word of boards A to H (`tl_ready_note`, `tl_setup_note` / `tl_setup_lines`, `tl_running_note`, `tl_saved_text`, `tl_refuse_text`, the
  `kTl*` table) and the pictures' names. `series.*`: the files: `tl_write_picture`, `tl_list_pictures`, `tl_finish` (the movie: MJPEG copied into `MkvMuxer` at 30 fps,
  pts = frame x 1000 / 30, a part per `split_due` (D32), written as `.<stem>.build.mkv`, every part's packets counted again with libavformat before it is renamed, then
  the journal closed with its frames, then the pictures deleted unless `keep`; a failure leaves the pictures and marks the journal `damaged`), `tl_open_series`.
- The journal (`record/journal.*`) gains `kind: "timelapse"`, `series`, `frames`, `interval_s`, `keep`; `repair_open_journals` and `open_journal_count` skip a time-lapse;
  `journal_marks` gives the Scenes list its frames (`SceneEntry::tl_frames`, "TIME-LAPSE - N frames - " first in the meta line).
- The capture thread (`camera/capture.*`): `set_asleep(true)` stops the stream between shots (STREAMOFF, buffers released, `CaptureStatus::asleep`; the state stays
  Streaming), `set_asleep(false)` starts it again in place; a loss while asleep counts as a loss. `set_lock(true)` switches the automatic exposure to Manual and the
  automatic white balance off (the camera keeps the values it had), `set_lock(false)` brings both back; `close_device` unlocks.
- The Controller (`app/controller_timelapse.cpp`): Time-lapse is `CaptureMode::Timelapse` (Tab: Photo, Video, Time-lapse); its stream is the Format's size as MJPEG
  (`tl_mode_` in `choose()`, invalid without MJPEG). A picture goes through the photo slot (`request_photo` with the warm-up), the scenes worker writes it; the end
  (`tl_end`: by hand, the stop, `CameraLost`, `DiskFull`, `Released` from `stop()`) posts `tl_finish` after the last picture's job (the worker runs in order); nothing waits
  for it on the UI thread (a hidden VHS keeps building; a close joins the worker after its last job). `startup_repair` finishes an open series with the recordings' repair. Snapshot: `tl_*`.
- UI: `ui/capture_page.*` (the `tl_*` places of `core/layout/capture_layout.*`: four buttons in the column, the shutter, then the gaps giving way; the Settings row split
  in the portrait rows and in the Square class, whose mode buttons are Photo | Video over Time-lapse), `ui/vhs_app_timelapse.cpp` (the set-up page: Interval and Stop after
  open their pick lists, Lock and Keep are `PageRow::Switch` rows; the saved dialog; the Esc question of a run, `tl_leave_`, a `BehindDialog`
  with a title only), Settings' last row "Time-lapse". `stop()` (hidden, the launcher's close) stops and saves without asking.
- **Test hooks** (the fake camera only): `VHS_FAKE_TIMELAPSE_SPEED=N` (`ControllerConfig::fake_tl_speed`): the run's clock goes N times faster (the intervals, the stops,
  "Next shot in"; the camera's 1.5 s wake stays real time). `VHS_SET timelapse_interval_s=30,timelapse_stop=10min,timelapse_lock=1,timelapse_keep=1`; `VHS_FAKE_FREE_MB` for the
  disk rules.
- Tests: `tests/test_p3b.cpp` (group `p3b`: the schedule on a simulated clock, sleep and wake, the space, the words, the settings keys, the journal, `tl_finish` on files
  with the build box's FFmpeg, the Controller on the fake camera: a run by hand, Shot now, asleep and awake at 30 s, unplugged, the disk guard, the lock, `stop()`, a
  kill's leftovers, a YUYV-only camera). Scenes `timelapse-ready`, `timelapse-setup`, `timelapse-run`, `timelapse-asleep`, `timelapse-disk`, `timelapse-leave` (each also `-small`,
  `-narrow`; the main ones carry `allow-small` for the 69 px column buttons at 640x480, accepted by the owner: docs/decisions.md "P3b") and
  `lifecycle-timelapse` (800x480, the harness's launcher: hide, show, close during a run).

## The other camera controls (0.6.0, P3c)

- `src/core/camera/basic_controls.*`: after the four, `query_basic_controls` walks the camera's controls with `V4L2_CTRL_FLAG_NEXT_CTRL` (guarded: ids must grow, 512
  at most) into `BasicControls::extra` (`ExtraCtl`: id, kind Number / Switch / Menu, the driver's name trimmed, `CtlQuery`, the menu's entries). Kept: the user and camera
  classes, INTEGER (max > min), BOOLEAN, MENU and INTEGER_MENU (two entries at least, 64 at most); left out: DISABLED, READ_ONLY, WRITE_ONLY, buttons, strings, the
  compound types, and the controls VHS handles itself or that make no sense on the page (`excluded()`: the white balance pair, power line, zoom, the exposure controls,
  the relative and speed controls, the 3A locks, focus start / stop / status, the orientation). The table `kKnown` gives the page's word (`extra_label`), the
  `cameras.json` key (`extra_key`: v4l2-ctl's name, else `cid_<8 hex>`) and the order (`extra_rank`: board I's Focus, Brightness, Contrast, Saturation, Sharpness,
  Gain, Backlight first, then Hue and the rest, then a driver's own by id). `kPairs` ties a value to its automatic switch (focus, gain, hue, brightness).
  `extra_controls_log` is the log line "controls: more: ...".
- `src/core/camera/controls_model.*` (pure): `extra_rows()` (an automatic switch whose value is present is the value's Auto, not a row; `kMaxControlRows` = 24 rows with
  the four, `extra_left_out()`), the texts, `extra_small_step` (the smallest of 1, 2, 5 x 10^k that gives at most 64 steps, on the camera's grid; the big step is five),
  `extra_step` / `extra_set_auto` / `extra_set` / `extra_reset`, greyed (`extra_inactive`: a pair's value while its switch is on, Gain while an Exposure stop is on,
  else the camera's INACTIVE flag; `extra_row_dimmed` for the latter two). `SavedControls::extra` (id to value); `saved()` holds only what the user set off the camera
  default; `writes_for` writes the switches first, skips a value whose switch stays on, clamps numbers, skips a menu value the camera does not list.
- `camera_store.*`: an entry's `"extra"` object (`extra_key` names; unknown keys and bad values kept). `capture.cpp`: the saved writes at open as before; a written
  gain becomes the gain the Exposure stops give back (`gain_was`); `restore_found_controls` gives the others back as found too (switches first).
- Controller: `ControlRow` gains `cid`, `kind`, `dimmed`, `on`; `control_rows()` is Exposure, White balance, Zoom, the others, Power line (board I);
  `controls_extra_step / _auto / _set / _reset` apply and save at once.
- UI (`ui/vhs_app_controls.cpp`): row ids `x<8 hex>`; a Number opens `EditPage` (`edit_cid_`, two buttons, `EditView::long_range` puts the range line "0 to 255, camera
  default 128" under the name at every size: `EditIn::long_range` in `core/layout/edit_layout.*`), a Menu the Power line pick list (`pick_cid_`), a Switch flips in the
  list (`PageRow::Switch`). With `VHS_FAKE` and `VHS_DEBUG_EDIT` a one-pixel label on the list says "switches Mirror on - dimmed Gain" for the scenes (only when a
  switch or a dimmed row is there).
- **Fake camera** (`VHS_FAKE_CTLS`, `fake_camera.hpp`): `focus` (focus_absolute 0..250 step 5 and continuous autofocus, on), `brightness` (0..255, 128), `contrast`,
  `saturation` (0..255, 32), `sharpness` (0..255, 24), `gain` (lists the gain: with `exposure` it is the exposure's gain, inactive while the exposure is automatic; alone
  0..255), `autogain` (gain_automatic, on, with the gain), `backlight` (0..1), `hue` (-180..180), `mirror` (horizontal_flip), `effects` (color_effects: None, Black &
  White, Sepia, Negative), `unknown` (a driver's own "  LED1   Frequency "), `junk` (a button, read-only, disabled, write-only, string, no-range and one-entry
  controls: all left out), `many` (30 driver controls "Extra 1".."Extra 30": the cap), `extras` (focus, brightness, contrast, saturation, sharpness, gain, backlight),
  `none` (clears every token). Without `gain` the exposure's gain is not enumerated, so the 0.4.0 scenes keep their four rows. Values reset at a replug.
  `VHS_FAKE_CAMCTL` takes the keys (`brightness=140,focus_automatic_continuous=0,focus_absolute=30`).
- Tests: `tests/test_p3c.cpp` (group `p3c`: discovery and what is left out, the names and keys, the pairs and greyed values, Gain under a stop, step and clamp, switches
  and menus, the cap, `writes_for` and `saved`, a 0.4.0 file and unknown keys, the capture thread at open / re-enumeration / stop, the Controller, the edit page's
  geometry with the long range line at every size). Scenes `camera-controls-more` (also `-small`, `-narrow`).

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
