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
  `/build`, `/mnt/c/CLAUDE/zero7` to `/src`) as 0.2.0 and 0.3.0 did, and `strings -a` of the binary is checked for `osrde` and `/home/`. Since 0.8.0
  `build.sh cross` adds these maps itself (the home folder, which holds the launcher trees and `LAUNCHER_SRC`, and the folder of the checkouts),
  after any flags the caller sets: the 0.8.0~draft.1 build had none and its binary held six `thorvg/rapidjson` header paths of the launcher tree.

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

## Screen off during the run (0.7.0)

- `src/core/screen/screen_off.*` (LVGL-free; adapted from Vinyl's knock-knock: `BlankCover`, the worker and the request are Vinyl's, the gate is new):
  `ScreenOff`, the model on a clock the caller gives (`Lit` / `PendingOff` / `Off`): `update(ScreenContext)` (offered = board.state's `requests=` has `screen`,
  enabled = `timelapse_screen_off`, running, the interval from `kScreenFromIntervalS` = 30 s, front) asks for `off` after `kScreenIdleMs` (10 s) without input, `on` at
  once when the context stops applying; `touch_press` / `touch_release` (the waking press keeps `covered()` until the release), `key(evdev, state)` (`screen_key_kind`:
  volume, mute and media keys pass through, every other key wakes and is swallowed with its repeats and release; a release of a key pressed before goes on), `result`
  (a refusal or no answer: `failed`, `on`, no new try until the next run), `restore`. A wake goes to `Waking` (the cover stays, input only wakes) until `on` is
  confirmed; a failed `on` (`on_failed`) or `kScreenWakeGiveUpMs` without an answer drops the cover and sets `light_unsure()`: the next touch or key sends `on`
  again. `ScreenWorker` sends `screen off|on` (APP-CONTRACT 14, 1.5 s timeout) off the UI thread, strictly one at a time: it holds the newest wish (state and
  tag) and sends it right after the reply in flight; a refused `on` is tried again (`screen_on_retry_ms()`: 100, 200, 400, 800 ms, within
  `kScreenOnRetryTotalMs`) until a newer wish; one `Result` per wish with its `tries`. `call_now` is the exit's own `on`. The UI's frame timer calls
  `Controller::screen_poll()` while the cover is up, so it goes as soon as the light is confirmed. The words: `screen_off_note`, `screen_off_short`, `kTlRowScreen`, `kTlScreenFrom30`, `kNoticeScreenUnavailable`.
- Controller (`app/controller_screen.cpp`): `screen_step` in `step()` after the notice (a toast counts as not in front), `screen_front(bool)` from the UI before each
  step, `screen_touch` / `screen_key`, `screen_apply` (the worker, `Pipeline::set_preview_paused` while the screen is off or going off: the decode thread drops the
  frames, the camera and the shots are not touched), `tl_end` restores at once (every end), the destructor's `screen_exit` sends `on` on its own thread when VHS ever
  asked for `off`. Snapshot: `screen_cover`, `screen_armed`, `screen_off_in_ms`.
- UI (`ui/vhs_app_screen.cpp`): the black cover on the display's top layer (clickable, no handler: the waking press reaches nothing), shown and frozen through
  `BlankCover` (`lv_refr_now`, then invalidation off; thawed with a full repaint; LVGL counts the disables, so a hide meanwhile is safe); a key filter chained before
  the lifecycle's (`cp0_keyboard_set_key_filter`) and PRESSED / RELEASED on the pointer indevs; `screen_in_front()` is the Capture page with no dialog, sheet or
  question. The frame timer takes nothing while the cover is up. The set-up page's fifth row (`ui/vhs_app_timelapse.cpp`, `PageRow::Switch` with the new `detail`
  line in `ui/rows_page.cpp` for the dimmed state) only when `screen_offered()`; the running note's last sentence (`tl_running_note(..., last)`) and the Square
  class's status line while armed (`ui/capture_page.cpp`).
- **Test hook**: `VHS_FAKE_SCREEN=ok|refused|none` (with `VHS_FAKE`; `ControllerConfig::fake_screen`): `ok` and `refused` stand in for a launcher that offers
  `screen` (its `off` answered ok, or refused), `none` for one that does not; the requests are logged, never sent. With it, a one-pixel label says
  "screen switch on|off, dimmed|live" or "screen switch absent" on the set-up page, and "screen off" lies on the cover while it is up. Unit tests use
  `ControllerConfig::screen_call` (a recording fake) and `screen_idle_ms`.
- Tests: `tests/test_screen_off.cpp` (group `screen`: the idle time, the interval gate, front and toasts, the touch wake, the keys, the answers, restore and the
  cover's steps, the board's race (Waking, a failed `on`, the give-up), the words, the worker and its races (on after an `off` in flight, off after an `on`,
  refused `on` tried again, a newer wish or the stop ending the tries), the setting in `settings.json`, the Controller with the fake camera on a board with and without `screen`, every end, the
  exit). Scenes `timelapse-screen-setup` (also `-small`, `-narrow`), `timelapse-screen-run` (also `-small`, `-narrow`), `timelapse-screen-none`,
  `timelapse-screen-hide` (800x480 with the harness's launcher).

## Edit: the cut engine (0.8.0, task E3 of report 065)

- `src/core/edit/cut.*` (LVGL-free): `run_cut(CutEnv, CutRequest, progress, cancel)`, one blocking call on the caller's worker thread (EditFlow's, E7).
  The request is the source path, its `SourceFacts`, the mtime the facts were read with, `EditModel::pieces()`, the final names (`cut_names()` when
  empty, skipping names and temporaries already there) and the floor (Settings' `min_free_mb`). Each piece is written to `<folder>/.<result stem>.edit.<ext>`
  (`edit_temp_name`) by a packet copy through `MkvMuxer`'s copy mode (MKV for MJPEG and time-lapse, fragmented MP4 for H.264), rebased so its first frame is
  at 0; the result lists the verified temporaries with their facts (`CutPiece`: source start and end, frames, `tl_frames` for a time-lapse, the sound's
  head and end, bytes). No rename, no commit, no original touched: that is E5.
- Video: packets with `start <= pts < end` (ms as `VideoDecoder` reports them: the stream pts rounded). Key-frame kinds: before the copy each piece start is
  moved to the key frame at or before it (a seek and a short read per start), and the piece before ends there; two pieces on one key frame are refused
  (`kEditTooCloseKey`). The first piece from 0 and the last to the scene's duration are open-ended (the sound before the first frame and after the last
  stays, as in the source).
- Sound: the overlap rule (packets with `pts + dur > start` and `pts < end`), rebased by the same amount; a packet across a split goes to both pieces.
  Sound read before a piece's first frame waits in memory (at most 32 MiB). A piece stays open 2.5 s past its end for sound read late (an fMP4 fragment
  holds 2 s of video, then its sound); one reader for all pieces (one seek to 2 s before the first piece; a gap over 5 s is skipped by a seek).
- Refused before any write: `edit_refusal`, a file that is not one video stream of the facts' codec with at most one sound stream, the source's size or
  mtime not the facts', too little space (`edit_space_need`: "<free> free, <need> needed."). While writing: the cancel flag at every packet, the free
  space every second (under the floor: `DiskFull`), a write error (ENOSPC / EDQUOT: `DiskFull`, else `WriteFailed`). Each piece ends with the trailer,
  `fdatasync` (FileOps) and a read-back: `probe_movie` (codec, size, duration within 250 ms of the planned span), the first frame a key frame and decodable
  (MJPEG: its SOF parses; others: FFmpeg's decoder), the first sound packet where it was written (within 70 ms), a seek to the middle (over 4 s), the last
  frame at its planned time (2 ms) and decodable (others: every picture from the seek decoded). After the last piece the source's size and mtime are read
  again. Any failure or a cancel removes every temporary written, the finished ones too.
- Progress (`CutProgress`, about every 200 ms and at each piece's start): the phase (Copying, Checking), piece n of m, packet bytes written of
  `edit_kept_bytes` (never under the bytes written; equal at the end), the seconds left at the rate so far (-1 the first second).
- Words (`edit/texts.hpp`, proposed): `kCutSourceChanged`, `kCutDiskFull` (report 065 2.6 / 2.7), `kCutNoFrame`, `kCutReadFailed`, `kCutWriteFailed`,
  `kCutCheckFailed`; `CutResult::detail` carries the technical reason for the log.
- Seam: `CutEnv` (FileOps for stat, unlink, free space and fdatasync; Clock; `write_fault`, asked before each packet with the piece and its bytes, returns
  `-ENOSPC` / `-EIO` in the tests). No new FFmpeg symbol: the ABI test is unchanged.
- Tests: `tests/test_edit_cut.cpp` (group `editcut`; files made with the build box's FFmpeg: MJPEG MKV with 16 kHz mono and 48 kHz stereo AAC and a clap,
  dropped frames, a time-lapse, H.264 fMP4 with AAC from libx264): trims, three pieces from the EditModel, a one-frame and a zero-length piece, open start
  and end, given and taken names, a worker thread; the clap's sound against its frame (the same offset as the source's); H.264 starts on the key frame
  before, the model's real key frames, the engine's own snap, two pieces on one key frame; cancel (in piece 2, and from another thread), ENOSPC and EIO,
  the floor reached, too little space, the source changed before and during, the refusals; the source byte-identical at the end.

## Merge: the join engine (0.8.0, task E4 of report 065)

- `src/core/edit/join.*` (LVGL-free): `run_join(JoinEnv, JoinRequest, progress, cancel)`, one blocking call on the caller's worker thread (MergeFlow's,
  E7), with the cut engine's seams. The request is the scenes in the order picked (path, `SourceFacts`, the mtime the facts were read with), the
  result's final name (`merge_scene_name()`), Settings' split limit (`split_mib`; 0 = Split Off) and the floor. The result is written to
  `<folder>/.<stem>.merge.<ext>` (`merge_temp_name`), parts 2, 3 ... to `.<stem>_p2.merge.<ext>` (`merge_part_name`), by a packet copy through
  `MkvMuxer`'s copy mode with the first scene's codec parameters and time bases; `JoinResult` lists the verified temporaries (`JoinPart`: frames, sound
  and silent packets, `tl_frames` when every scene is a time-lapse, duration, the sound's head and end, bytes) and where each scene landed
  (`JoinPlaced`: part, start, frames, sound packets dropped, silent frames added, its sync error). No rename, no original touched: that is E5.
- Video: scene k + 1 is rebased so its first frame starts where the result's video so far ends (the last frame's pts + its duration; a packet without
  one gets a frame at the nominal rate). A scene in another time base is converted to the first scene's.
- Sound (report 065 2.5): each scene's packets keep their place against its own video. At a join, the next scene's packets that start before the end
  of the sound already written are dropped (its priming); then, when its first kept packet starts more than half an AAC frame after the
  back-to-back clock (the part's first sound packet + 1024 samples for every packet written since), `round(gap / frame)` silent frames go in at the
  clock's positions. A player that plays the packets back to back is then off by at most half a frame at any join, and the error does not add up (each
  join corrects against the clock, not against the timestamps); a player that follows the timestamps is exact. A scene's sound after its own last
  frame is dropped (not the last scene's). The silent frame comes from `AacEncoder` fed zeros at the scenes' rate and channels; its
  AudioSpecificConfig must equal the scenes' bytes, else the merge is refused before any write.
- Split: `split_due()` (the recorder's rule, `JoinEnv::split_margin` 16 MiB) at a key frame with the part's packet bytes; the new part's timestamps
  start at 0. The sound before the split point goes to the part before, which stays open 2.5 s of video longer for the sound an MP4 fragment carries
  after its video; then it is closed and checked.
- Refused before any write: fewer than two scenes; the join rule (`join_reason`) on the row's facts (a "not checked yet" is left to the files), then
  each source's size and mtime against its facts, then each file opened and read at both ends (the first 2 s, which also give the nominal fps, and
  the last 3 s; a file that does not: "Damaged scene"), one video and at most one AAC sound stream (else "These scenes cannot be merged."), and the
  join rule again on the facts read from the files (`probe_join_facts`: codec, size, fps, sound from the AudioSpecificConfig, extradata hash),
  refused with its words; the sound's and (H.264) the video's extradata compared byte for byte; the space (`merge_space_need` on the real sizes).
  A one-frame scene has no interval: its packet duration gives the fps, then the stream's average rate, else the row's (VHS's own MKV gives
  neither, so a one-frame scene merges only with a row fps). `JoinResult` carries the reason and the scene (1-based).
- While writing: the cancel flag at every packet, the free space every second (under the floor: `DiskFull`), a write error (ENOSPC / EDQUOT:
  `DiskFull`, else `WriteFailed`), each source's size and mtime after it was read and again at the end. Each part: the trailer, `fdatasync`, the
  cut engine's read-back (codec, size, duration within 250 ms, first frame key and decodable, the first sound packet where it was written, a seek to
  the middle, the last frame at its time and decodable); the writer's frame count must equal the frames read. Any failure or a cancel removes
  every temporary, the finished parts too.
- Progress (`JoinProgress`, about every 200 ms and at each scene's and part's start): the phase, scene n of m, the part, packet bytes written of
  the sources' sizes (equal at the end), the seconds left.
- Words: the join rule's reasons, the cut engine's failure words, and `kJoinUnsupported` "These scenes cannot be merged." (proposed).
- Not done here: the vfat refusal of a merge over 4 GiB with Split Off (report 065 2.5) needs the folder's file system, which `FileOps` does not
  read yet. No new FFmpeg symbol or offset: the AAC rate and channels come from the AudioSpecificConfig (the extradata offset is already read).
- Tests: `tests/test_edit_join.cpp` (group `editjoin`; MJPEG MKV with and without sound, 16 kHz mono and 48 kHz stereo, scenes with a late or an
  early sound, one-frame scenes, time-lapses, H.264 fMP4 from libx264): joins of 2, 3 and 4 scenes, the frames' bytes and order, durations adding
  up, timestamps rising, the claps by the timestamps (2 ms) and back to back (half a frame at each of 3 joins), the silent fill, the split at a small
  limit (MKV and MP4), Split Off, every refusal on the files and on the rows, cancel (in scene 2 and from another thread), ENOSPC and EIO, the floor,
  too little space, a source changed before and during, an unreadable file; the sources byte-identical at the end.

## Edit and Merge: the commit and its recovery (0.8.0, task E5 of report 065)

- `src/core/edit/commit.*` (LVGL-free, no FFmpeg; FileOps and Clock seams): `run_commit(CommitEnv, CommitRequest)` turns the verified temporaries of
  `run_cut` / `run_join` (`commit_items()`) into scenes, in milliseconds. **E7 must run `run_commit` on the scenes
  worker** (`Controller::worker_`, a posted job), not on EditFlow's or MergeFlow's own thread: the commit loads, edits and saves the MetaCache
  (`index.json`) and deletes thumbnails, as the worker's scans, deletes and renames do, and only the worker's one thread keeps those
  read-modify-writes from losing each other's entries; `recover_edits` already runs there (`startup_repair`). The engines (`run_cut`, `run_join`)
  stay on the flow's thread; the flow posts the commit when the engine returns ok and takes its outcome from the completion. The request: the folder, the cache
  folder (thumbnails, `index.json`; "" = none), the mode, the items (temporary, engine's name, `tl_frames`) and the sources (name, the size and mtime the
  engine read, the row's lock, `own_tl_frames` for a part of a several-part time-lapse).
- Modes: `NewFiles` (the default), `ReplaceOriginal` (piece 1 renamed over the source's name, atomically, after the record; pieces 2 .. the next free
  `-cutN` names; refused with `kEditLocked` on a locked source), `MergeKeep` (the default of Merge), `MergeDelete` (each unlocked original through
  `delete_scene` after the result; a locked one stays and is listed in `CommitOutcome::kept_locked`).
- Names: a name taken since the engine picked it gets the next free `-cutN` (`cut_names`), a merge a new number from `next_scene_number` for every part.
- Order: (0) a record this run left (a commit that failed twice) is finished first, never overwritten; (1) the sources' size and mtime against the
  request (`kCutSourceChanged`), Replace's lock (the row's and `.locked`; an unreadable lock file counts as locked); any refusal removes the request's
  temporaries; (2) `<folder>/.edit-commit.json` by `atomic_write_file` (version, mode, results temp -> name, remove, locked, journals as JSON text,
  forget, unlock, cache): everything later steps need, decided before it is written; (3) the renames, the folder fsynced; (4) the journals (a time-lapse
  result: a closed `kind: "timelapse"` journal of its own with its frames, a merge one for its parts with the sum; Replace: the original's journal with
  the new count, a recording's journal untouched so "repaired" stays), the stale lock entries of the results' names, the thumbnails (`thumb_remove`) and
  `MetaCache` entries of the replaced, deleted and result names (best effort; the scan makes the new thumbnail from the first frame); (5) the
  originals, only when every result is under its final name, and a journal that still lists a deleted original counts as a failure; (6) the record
  removed, the folder fsynced. Steps 3-6 are idempotent; a failure there is tried once more at once, then the record stays (`Pending`,
  `kCommitPending`) for the next start. An error before the record is complete: `DiskFull` (ENOSPC, EDQUOT: `kCutDiskFull`), `ReadOnly` (EROFS,
  EACCES, EPERM: `kCommitReadOnly`) or `WriteFailed`, and nothing kept. If the record's own write fails after its rename (the folder's fsync), the
  record is complete and the commit goes on.
- Recovery: `recover_edits(ops, folder, run_start_s)` in `Controller::startup_repair` on the scenes worker, after the recordings' repair and the
  time-lapse leftovers, before the count (no FFmpeg). A readable record older than the run: rolled forward (steps 3-6); an unreadable one (only a
  damaged disk: it is renamed into place): nothing deleted, each temporary not newer than it renamed to the name it stands for when free. Then every
  `is_edit_temp_name` file (`.*.edit.<mkv|mp4>`, `.*.merge.<mkv|mp4>`, `.edit-commit.json.tmp`) no record lists and older than the run is deleted (a
  roll back: the originals were never touched). A record or temporary at or after `run_start_s` (the wall second `startup_repair` was called) belongs to
  an edit of this run and is left alone; a clock set forward by NTP after the start only delays a clean-up to the next start. `recover_notice()` gives
  the toast: "The last edit was finished." or "The last edit was cancelled." (`kEditRecovered`, `kEditRolledBack`), pushed with the time-lapse's.
- Tests: `tests/test_edit_commit.cpp` (group `editcommit`; `VHS_COMMIT_SWEEP_STEP=N` runs every Nth fault point only, for the sanitizer runs;
  the plain run does every one). The sweep: seven saves (new files with one piece, three of a time-lapse; Replace with one
  piece and with three of a time-lapse; Merge keeping; Merge deleting with a locked original and a two-part recording; Merge deleting two time-lapses)
  with a `FaultOps` failing every disk-changing operation in turn (EIO once, ENOSPC once, a kill: that call and every later one do nothing), then
  `recover_edits`: either every original byte-identical and no result, or every result byte-identical under its final name and the originals as asked;
  no other visible file, no temporary or record, every journal listing only files there, the TIME-LAPSE counts, the locks. A kill at every step of the
  recovery after a kill at every step of the commit (two saves). Cases: ENOSPC at rename time once and always, names taken meanwhile (cut, Replace,
  merge and the counter), a source changed or gone, locked sources, a read-only folder (fake EROFS, and a real `chmod 0555` unless root), thumbnails,
  the cache, a stale lock entry, the record's contents, the run-start guard, an unreadable record, a pending record finished by the next commit, bad
  requests. End to end with tiny files from the build box's FFmpeg: cut -> commit (new files, Replace, a time-lapse's marks), join -> commit (Delete with
  a locked original, two time-lapses), and a Replace left pending then finished by the recovery.

## Edit: the decoder's exact steps (0.8.0, task E6 of report 065)

- `src/core/movie/video_decoder.*` (LVGL-free): `VideoDecoder::step(kind, from_ms, arg_ms, out, shown)` on the movie thread, for the Edit page
  (E7 / E8). Kinds: `NextFrame` / `PrevFrame` (exact for every codec), `NextKey` / `PrevKey` (the next key frame after, the last before the
  frame on show; MJPEG: frame steps), `Forward` / `Back` (arg ms, normally 1000: MJPEG the frame at or before the target, at least one frame;
  others the key frame at or after (on) / at or before (back) it; past an end the last / first one), `At` / `AtKey` (the seek bar's tap: the
  frame, or the key frame, at or before arg ms; before the first frame the first). `from_ms` is the frame on show; -1 chains on the last
  frame the decoder gave (a step's, or playback's). Result `Moved` (the picture and `Shown`: pts in ms exactly as `next()` reports it, the
  frame's number in the file when known, else -1, the key flag, first / last), `Stayed` (nothing that way: `out` untouched, `Shown` says the
  frame it stayed on and first / last when that is why), `Failed`.
- How: the next frame decodes on from where the reader and the decoder are when they stand right after the frame on show (no seek), else
  from a seek. MJPEG positions and the frame before: one seek, the cluster read to the target with the frame at or before it kept, decoded
  straight from its packet, the packet after it put back (so the following step costs one packet). Others: the target's time is found by
  reading packets without decoding (the run's last 128 packets, the key-frame index, else a short read from a seek), then a seek to the key
  frame at or before it and a decode forward to it. After each step one packet is read ahead and put back: it tells whether the frame on
  show is the file's last. `next()` reads the put-back packet first, so playback goes on from the step's frame. Steps assume frames in
  decoding order (MJPEG; H.264 without B-frames, VHS's own files).
- `KeyIndex` (`movie/key_index.*`, pure): every video packet the decoder reads (playback, seeks, steps) adds its time and key flag. Spans
  read without a seek are kept; a span from the file's first packet reaches back to the start, one that hit the end reaches to the end, and
  spans that meet merge. A query is Found, None or Unknown (then the decoder reads the file). No scan of the file: at most `kMaxKeys` (65536)
  key frames and 1024 spans, then it starts again (a key frame a second is 18 hours: a 4 GiB part is far below). Reordered frames switch
  it off. MJPEG keeps none (every frame is a key frame).
- Damage: a damaged MJPEG frame is passed over in the step's direction (`kDamagedTries` = 32 in a row, then `Failed`); a damaged H.264
  packet is passed over the same way; every step reads at most `kStepGuard` packets. The file's first video packet is read at `open()`
  and put back (playback reads the same packets as before), so the first frame is known before any seek.
- `Movie` (`movie/movie.*`): `step(kind, arg_ms, from_ms)` queues a step (at most 32 waiting, done in order) and returns its number for
  `picture_ready(n)`, as a seek does. Each step empties the presenter and pushes only its picture (none when it stayed), then the thread
  holds: nothing is decoded ahead until the playing function says it plays (playback goes on from the step's frame) or a seek comes; a
  seek drops the steps not done yet. `status()` carries `step_done`, `step_result`, `step_pts_ms`, `step_index`, `step_key`, `step_first`,
  `step_last`, `step_error`; `keyframes(&complete)` the key frames read so far. **For E7:** pass the frame on show (`shown_pts_`) as
  `from_ms` for the first step after playback or a seek, -1 after a step; set the clock to `step_pts_ms` once `picture_ready(n)`.
  EditModel snaps to `SourceFacts::keyframes` when given, else to a 1 s grid: a key frame the decoder shows is the real one, so give the
  model the real key frames (`keyframes()`, complete only once the file was read through) or keep the mark at the shown key frame's pts.
- Cost on the build box: on a 30 s MJPEG scene no step read more than 4 video packets (the MKV cues point at every frame). An H.264
  step back decodes up to one key-frame interval (1 s); key-frame steps read packets without decoding and decode one key frame.
- Tests: `tests/test_decoder_step.cpp` (group `decstep`): the KeyIndex (spans, merging, start and end, the bound, reordering); files from the
  build box's FFmpeg whose frames carry their number drawn as 16 blocks, read back from the decoded picture: MJPEG MKV with AAC, a gap and a
  damaged frame (walks forward and back over the whole file against its packets, the numbers in the file, steps at the first and last frame,
  the caller's frame, positions every 7 ms, second steps, a seek then steps, playback on from a step, a late drop), an all-damaged file and a
  damaged first frame (no hang), a 30 s scene (packets read per step); H.264 fMP4 from libx264 with a key frame every 1 s and every 2 s (walks,
  key steps from every other frame and `AtKey` against EditModel's `key_after` / `key_before` / `snap` with the file's key frames, the
  index complete and equal to the file's key frames after a walk, positions, second steps, a seek then steps, the ends, a fresh decoder's
  partial index); the Movie thread (a step's single picture, the hold while paused, chained steps, the caller's frame, the first frame's
  no-op, playing on, a seek dropping steps, H.264 key steps and `keyframes()`).

## Edit and Merge: the Controller's flows (0.8.0, task E7 of report 065)

- `src/core/app/controller_edit.cpp` (the Controller's part) and `src/core/app/edit_flow.*` (the views the pages read and their pure
  texts), LVGL-free. The UI (E8-E10) reads `edit_view()`, `merge_view()` and `save_view()` and calls the commands; the pictures of the Edit
  page come from `playback_picture()` as on the Playback page.
- Entry: `edit_open(name, box)` (the sheet's Edit, T in Scenes), `edit_from_playback()` (T on the Playback page: the frame shown),
  `merge_open(name)` (the sheet's Merge, M). Refused with a toast: a recording, a time-lapse (`timelapse_busy()`), a save or a copy running,
  a scene in the convert queue (the existing toast), damaged, or not MJPEG MKV / H.264 MP4 / a time-lapse (`edit_refusal`).
- Edit: the movie of `playback_open` opened paused, an `EditModel` from `source_facts` (its fps from the movie when the row has none).
  Steps (`edit_step_frame`, `edit_step_seconds`, `edit_seek`, `edit_jump_mark`) go to `Movie::step`: the first after playback or a seek
  from the frame on show (`shown_pts_`), later ones chained (-1). `edit_sync_step()` (in `step()` and before every `playback_picture()` pick)
  sets the clock to `step_pts_ms` once the step's picture is ready, so its frame is shown and Play goes on from it (the sound seeks there
  first). H.264: frame steps are key-frame steps and the tap is `AtKey`; the model gets the key frames really read (the movie's
  `keyframes()` plus every key frame a step showed) and is rebuilt with the same marks when the list grows; a mark asked on another
  frame (after playback) first steps to the key frame at or before it. `edit_set_start/end`, `edit_split` (Remove on a mark): a mark asked
  while a step is on its way is set on the step's frame; a refusal is a toast (`edit_refusal_text`). `edit_escape()`: back from the box or
  the confirmation, Cancel during the progress, the leave question with marks, else close.
- The save (`SaveView`, one at a time for both flows): `edit_save()` / `merge_request()` open the box (Edit: new files by default,
  `save_set_replace`, the summary, Replace dimmed on a locked scene; Merge: the name the counter would give, length, size, the parts note,
  `save_set_delete`; both: the space with Convert's words), `save_go()` (Replace and Delete originals: the confirmation first), `save_back()`,
  `save_cancel()`. The engine (`run_cut` / `run_join`, Merge's number from `next_scene_number` first) runs on its own thread, its progress
  handed over through `SaveJob`; when it is done the thread posts `run_commit` to the scenes worker (E5); `job_poll()` in `step()` makes the
  progress view and picks the end up: the done toast ("Saved 3 new scenes.", "The original scene was replaced.", "Merged 3 scenes into
  scene_022. 1 locked scene stays."), the failure's toast (red for a full disk; nothing for a cancel; the marks stay), the rescan with
  the first result selected (`ScenesView::select`, `select_seq`). Hidden, nothing is shown until the next `step()`; the destructor cancels
  a save still writing and lets a posted commit finish (`worker_.stop()`).
- Merge mode: `merge_view()` lists the movie rows with their badge or "Not available: <reason>" (`join_reason` against number 1 on the
  rows' facts), the strip and whether Merge can go. The join facts are read on the scenes worker when merge mode opens (`merge_probe`:
  `probe_join_facts`, written to the MetaCache); rows wait as "Not checked yet" meanwhile. `merge_toggle` adds or drops (the later ones
  renumber; a dimmed row repeats its reason).
- Seams: `ControllerConfig::edit_write_fault` (the tests' ENOSPC / EIO, through the engines' write hook) and `edit_kbps` (also
  `VHS_FAKE_EDIT_KBPS` with the fake camera) slowing the save for the scenes. Not done: the FAT refusal of a merge over 4 GiB with Split Off
  (`FileOps` has no `statfs`; decisions.md).
- Tests: `tests/test_edit_flow.cpp` (group `editflow`; MJPEG MKV with 16 kHz mono, 48 kHz stereo and another size, H.264 fMP4 from
  libx264, a photo, a scene in a seeded convert queue): the texts; refusals (a photo, a missing row, the convert queue, a save running for
  Edit, Merge and Copy, a recording, Replace on a locked scene, the space); T on the Playback page; MJPEG steps, marks and a refused mark,
  Tab, the leave question, Save as new files, Replace with its confirmation; H.264 marks on key frames; Cancel (by Esc), ENOSPC, the source
  changed; a hide during the save; a close during the save; merge mode (pending facts, the reasons, renumbering, Delete originals with a
  locked scene, Keep originals); the restart's "The last edit was cancelled.".

## Edit: the page and its dialogs (0.8.0, tasks E8 and E9 of report 065)

- Design: the owner's canvas of 2026-12-13, boards A to I (the page at 800x480, 640x480 and 480x320, the H.264 variant, the pieces sheet,
  the save box, the Replace confirmation, the progress, the leave question).
- `src/core/layout/editor_layout.*` (LVGL-free, group `editui`): `editor_layout(EditorIn, width)` places the page in one of four forms:
  - **Wide** (800x480): the picture at the left, a column with the steps, Play, Start | Split | End | Save and the inline PIECES list.
  - **Compact** (480x320): the 256x144 picture with a column of Play and the steps, the bar across, one action row with Pieces (n).
  - **Rows** (640x480 and the portrait sizes): the picture, the bar, the row of five steps, the action rows; the inline list where two
    ROW rows fit under the actions (480x800).
  - **Square**: the picture across, a row of five steps, one action row with Pieces.

  Every button is TARGET high at least. The words are fitted to the width given; `editor_step_sets` holds the MJPEG and H.264 ("key
  frame") step words, from long to short. The picture is sized by the MJPEG words, so an H.264 scene's page has the same picture. The
  arrows are LVGL's chevrons (U+F053 / U+F054): the built-in Montserrat has no triangles. Also in the file: `editor_sheet` (the pieces sheet), `editor_readout_forms` (the readout from
  "00:41.40 / 03:20.00" plus "3 pieces, 2:29 kept" down to the position alone), `editor_piece_cells`, `editor_piece_at` and
  `editor_pieces_label`.
- `src/ui/editor_page.*`: the page. Its picture is the windowed player's (`playback_picture()`, the box set with `playback_set_box`).
  - The bar: a tap seeks (`seek_ms_at`), nothing is dragged.
  - Split reads Remove on a mark; Save is dimmed (D-81) while there is nothing to save.
  - The pieces sheet dims the body only; Remove mark is dimmed when no mark is at the highlighted piece's start.
  - The buttons are not in the keyboard group, because Enter is Split.
- `src/ui/editor_dialogs.*`: `SaveBox` (the two choices as rows ROW high, the radio, the summary lines; Replace dimmed on a locked scene;
  the space line with Save dimmed) and `SaveProgress` ("Saving n of m", the bar, the line, one Cancel). Both are built on `BehindDialog`'s
  new `DialogLook::Edit`:
  - the canvas look: a #141414 box with a 1 px border, the title amber, buttons as wide as their words at the right with the second one
    blue, a blue focus ring;
  - `extra()` is the caller's part, `set_single`, `set_second_dimmed`, `set_focus(-1)`;
  - the buttons stack when they do not fit side by side.

  The Replace confirmation and the leave question are plain `BehindDialog`s of that look.
- `src/ui/vhs_app_editor.cpp`: the glue.
  - Entry points: T on a movie row and the options sheet's Edit (the sheet's movie form now has 7 rows: Play, Edit, Rename, Lock, Convert,
    Copy, Delete; `ScenesLayout::sheet_movie`); T on the Playback page (full screen is left first).
  - The keys of plan 3.2, plus `-` / `+` for the volume.
  - The dialogs follow `save_view().stage` and `edit_view().leave_asking` at every status step.
  - When `edit_view().open` turns false, the page goes back to Playback (opened from there and the movie still open) or to Scenes.
  - Hidden, the movie pauses; the save goes on (E7).
- Where the H.264 note has no line on the page (Compact, the small squares), it is a toast when the page opens.
- Scenes: `tests/scenes/edit-*.scene`. Each comes in three files: the main sizes (800x480, 640x480, 480x480, 720x720), `-small`
  (480x320 at 6.3 px/mm) and `-narrow` (320x480 at 6.67 px/mm). The scenes and their hooks:

  | Scene | Shows | Hook |
  |---|---|---|
  | `edit-mjpeg` | the MJPEG page | demo `1` |
  | `edit-h264` | the H.264 page | demo `h264` |
  | `edit-pieces` | the pieces | demo `1` |
  | `edit-save-box` | the save box | demo `1` |
  | `edit-save-short` | the save box with the disk short | `VHS_FAKE_FREE_MB 1` |
  | `edit-save-locked` | the save box of a locked scene | "Stopwatch test" |
  | `edit-replace` | the Replace confirmation | demo `1` |
  | `edit-progress` | the progress | `VHS_FAKE_EDIT_KBPS 40` |
  | `edit-leave` | the leave question | demo `1` |

  No new hook was needed.

## Merge: the merge mode and its dialogs (0.8.0, task E10 of report 065)

- Design: the owner's canvas of 2026-12-13, boards J (Scenes in merge mode), K (the merge box), L (Delete originals) and M (the options
  sheet with Edit and Merge). The departures (the 7 mm rule, the grey reason line, the sheet's order) are in `docs/decisions.md`, "Merge:
  the merge mode and its dialogs".
- `src/core/layout/merge_layout.*` (LVGL-free, group `mergeui`, `tests/test_merge_layout.cpp`): `merge_layout(MergeIn, width)` places
  merge mode in the Scenes panel: the rows (TARGET high at least; the badge, the name, one grey line, two where a long reason does not fit one, as at 320x480), the
  strip (its line beside Cancel and Merge where `kMergeStripSample` fits, else over them, half the width each) and the toast. Canvas J's
  800x480 pixels in u = TARGET / 44; the Square class in k. `merge_items` joins the list's Movies rows to `MergeView` by name (the queue row
  and photos left out, a row the view lacks "Not checked yet"); `merge_row_line` (`app/edit_flow.*`) gives the grey line "Not available:
  different size: 1920x1080" (the reason's first word lowered, as the canvas writes it; the toast keeps the capital); `merge_box_words`
  the box's title, summary and the two choices' lines (Delete originals dimmed when every scene is locked).
- `src/ui/merge_page.*`: the page (pooled rows as the Scenes page, one tap picks or drops, the focused row's band and blue ring, the
  strip; Merge dimmed under two scenes, D-81). `src/ui/vhs_app_merge.cpp`: the glue (`View::Merge`): M on a movie row and the sheet's
  Merge open it (`merge_open`; the list goes to Movies and back), the keys (Up / Down, Enter / Space, Tab / Shift+Tab, Left / Right, M,
  Esc), the dialogs from `save_view()` as the Edit page's: `SaveBox` takes the merge kind (`editor_dialogs.*`: the summary over the
  choices, Keep / Delete originals, Cancel | Merge), the confirmation is the Edit page's `replace_q_` worded "Delete the 2 original
  scenes?" / "Merge and delete", the progress is `SaveProgress`. `scenes_follow_select()` selects `ScenesView::select` (an edit's or a
  merge's result) once the rescanned list has it (5 s at most).
- The Controller (E7) gained `SaveView::scenes` (the box's "Merge 2 scenes") and refuses Delete originals when every chosen scene is
  locked (`kMergeAllLocked`). `kMergeDeleteText` now ends with canvas L's "A locked scene stays.".
- The options sheet's movie form has eight rows (`kSheetRowsMovie`): Play, Edit (T), Merge (M), Rename, Lock, Convert, Copy, Delete; where
  they do not fit the rows' box scrolls (the note stays).
- Scenes (each also `-small` at 480x320 and `-narrow` at 320x480; the main file at 800x480, 640x480, 480x480, 720x720):

  | Scene | Shows | Hook |
  |---|---|---|
  | `merge-pick` | merge mode, two picked, Esc back | demo `1` |
  | `merge-unavailable` | the dimmed rows and their toast (Enter on one) | demo `h264` (20 s to encode) |
  | `merge-strip` | Merge dimmed, tap to pick and drop, Tab | demo `1` |
  | `merge-box` | the merge box, Delete originals chosen | demo `1` |
  | `merge-box-locked` | the box with a locked scene | demo `1` ("Stopwatch test") |
  | `merge-box-short` | the box with the disk short | `VHS_FAKE_FREE_MB 1` |
  | `merge-delete-confirm` | the Delete originals confirmation | demo `1` |
  | `merge-progress` | the progress, then Cancel | `VHS_FAKE_EDIT_KBPS 40` |
  | `merge-done` | the done toast, the new scene selected | demo `1` |
  | `sheet-with-merge` | the sheet's eight rows, M from the sheet | demo `1` |

## The network camera: `core/net` (0.9.0, tasks V1 to V7 of report 066)

The plan is the launcher repo's `docs/dev/reports/066-vhs-network-camera.md` (decisions N1-N22, section 12.2). The camera is the
`vhs-netcam` firmware 0.1.0 (a separate repository of the same author, MIT, https://github.com/OSRdesign/vhs-netcam); its `PROTOCOL.md` (the `/av` stream,
version 1) and README (the HTTP API) are what this code is written against. No code of the firmware is copied and no new library is
linked: POSIX sockets, the app's own JSON helpers.

**The seam (plan 7.1).** A network camera sits behind the existing `V4l2Api`: the capture thread opens `net:<host>:<port>` as it opens
`/dev/videoN`, and `NetCamera` answers the V4L2 calls as a UVC camera would (MJPEG only). So the capture thread, the photo slot, the
recording tap, the time-lapse sleep, exposure and the controls pages are unchanged, and Scenes, Edit and Merge see ordinary files. The
sound is a third kind of sound input (`SoundSource::Network`) beside ALSA and Bluetooth, fed into the same processing and recorder.
Everything in `core/net` is LVGL-free; requests never run on the LVGL thread.

| File | What |
|---|---|
| `net/proto.*` | the `/av` record parser (24-byte little-endian header, types HELLO, JPEG, PCM, CLOCK, STATS, EVENT, END; any split of the body; resync to the next `VHS1` on garbage, counted) and `StreamCheck` (HELLO first, sequence gaps, rising times, PCM positions into gaps) |
| `net/clock_map.*` | the camera's microsecond clock on the deck's `CLOCK_MONOTONIC`: the offset from the least-delayed sent-time record of a 30 s window, drift from 10 s buckets (clamped to +-500 ppm), slew of at most 1 ms per second after a 2 s settle, a stall after 3 s; a new `boot_id` forgets everything, the same one after a reconnect keeps offset and drift |
| `net/http_client.*` | HTTP/1.1 over POSIX sockets: `HttpStream` (one request per connection, chunked or to the close, cancellable from any thread) and `http_fetch` (a whole answer with a body limit and a deadline); the token only in the `Authorization: Bearer` header, the request bytes wiped after the send, `redact()` for anything that must be printed |
| `net/cam_api.*` | `/info` sizes into the MJPEG mode list (rates from `fps_max`, capped by `fps_cap`) and `/controls` into V4L2 controls (known ids mapped, unknown ones on private ids `0x00981a00..`) |
| `net/errno_map.*` | the one table that turns network events into errnos (below) |
| `net/net_camera.*` | `NetCamera`: open (`/info`, `/controls`), the emulation (`camera/uvc_emu.*`, shared with the fake camera), STREAMON as `GET /av`, a transport thread, the hold, the sound queue (`NetAudioChunk` with camera and deck times and a track position) |
| `net/v4l2_router.*` | the routing `V4l2Api`: `net:` paths to their `NetCamera`, every other path to the kernel (or the fake camera bus); descriptors from `kNetFdBase` (`0x4E000000`) up, 256 per camera |
| `net/net_store.*` | `network-cameras.json` (docs/SETTINGS.md): 0600, atomic, tolerant read, unknown keys kept, 16 cameras at most |
| `net/mdns.*` | one-shot mDNS queries for `_vhs-cam._tcp.local` from an ephemeral port (no socket on 5353, no avahi or nss-mdns) on every up IPv4 multicast interface, sent again after 0.5 s; the packet parser (compression, PTR, SRV, TXT, A) tested with built packets |
| `net/pairing.*` | `PairMachine` (pure: the 60 s window, polls every 1.5 s past the camera's 1 s rate limit, the outcomes) and `PairingSession` (the polls on short-lived threads; a typed token checked with `/info` instead) |
| `net/net_cams.*` | the app's model of the network cameras: the saved ones and their row states (checked every 10 s while a page shows them, 60 s otherwise), the found list, the pairing, rename, Picture quality, Frame rate, Forget |
| `net/net_mic.*` | the camera's microphone on its own `/av?video=0&audio=1` connection while Settings shows (the Microphone page's meter); recording never uses it |
| `audio/net_capture.*` | `NetAudioCapture`: the sound input that reads a `NetAudioQueue` (recording: the camera's own `/av`; the Microphone page: `NetMicLink`) and tells holes with `on_gap(n)` so the recorder writes n samples of silence |
| `net/fake_netcam.*` | `FakeNetcam`, a camera in the process on 127.0.0.1 (below) |
| `net/scene_net.*` | the headless scenes' network cameras, with no socket (the `VHS_FAKE_*` hooks of the next section) |

**The errno map** (`net/errno_map.hpp`; every failing V4L2 call in `net_camera.cpp` takes its errno from it, and the unit tests provoke
each row against the fake camera):

| Event | Call | errno | Capture state | What happened |
|---|---|---|---|---|
| Unreachable | open | ENOENT | NoCamera / Lost / NotBack | `/info`: no answer |
| NotThisCamera | open | ENXIO | NoCamera / Lost / NotBack | `/info` answers another camera's id |
| Refused | open, STREAMON | EACCES | NoAccess (open) / Failed | 401, 403, 429 |
| Busy | STREAMON | EBUSY | Busy | 409 `busy`, `camera_busy`, `recording_too_large` |
| BadOption | STREAMON | EINVAL | Failed (a held size: the next one) | 400 `size`, `q`, `fps`, `size_unsupported` |
| LowMemory | STREAMON | ENOMEM | Failed (a held size: the next one) | 503 `low_memory` |
| NoSensor | STREAMON | EIO | Failed | 503 `no_camera` |
| BadAnswer | open, STREAMON | EPROTO | Failed | another status, a bad HELLO |
| StartTimeout | STREAMON | ETIMEDOUT | Failed | no HELLO in time |
| StartUnreachable | STREAMON | ENODEV | Failed (asleep: Lost) | `/av`: no connection after `/info` answered |
| Held | poll, DQBUF | 0 | Streaming, no frames | lost within the hold: reconnecting |
| Gone | poll, DQBUF | ENODEV | Lost, then NotBack | still lost after the hold |
| Restarted | poll, DQBUF | ENODEV | Lost (back: Streaming, as a replug) | a new boot id, or the camera time went back |
| Ended | poll, DQBUF | ENODEV | Lost | END record (`stop`, `reboot`, `token_changed`) |
| RefusedLater | poll, DQBUF | ENODEV | Lost, then NoAccess at the open | a reconnect answered 401, 403 or 429 |
| ControlRange | S_CTRL | ERANGE | (the write counted as failed) | 400 `bad_value`, or out of range |
| ControlUnknown | QUERYCTRL ... | EINVAL | (the control is absent) | an id the camera does not list |
| ControlFailed | S_CTRL | EIO | (the write counted as failed) | `POST /controls`: no answer or another one |

**The hold (plan 7.7, task V6).** When `/av` goes quiet (no record for `stall_ms`, 3 s, or the connection closed) the transport thread
reconnects at once, then every `retry_ms`; meanwhile `poll_in` times out without an errno. A stream back within `hold_ms` (3 s; 10 s
while recording, `set_hold_ms`) goes on in the same capture session; a 409 `busy` within the hold is tried again (the camera may not
have seen the old connection go). Past the hold, or at once for a new boot id, a camera time going back, an END record or a refused
token, DQBUF answers ENODEV and the capture thread's loss path takes over. While recording the Controller shows the amber "Waiting for
<name>" tag and the toasts `net-back`, `net-away-saved`, `net-restart`. The sound across a hold: the deck-side track runs on through
reconnects of the same boot, so `NetAudioCapture` sees the hole as missing track positions and writes silence of that length; the
picture keeps its mapped camera times, so the two stay in step after the gap.

**Calibration constants (board tests).** `kNetVideoBiasUs` (`net_camera.hpp`, 0) is the deck's correction of the picture times
against the sound; B138 sets it from a clap test, through the environment variable `VHS_NET_VIDEO_BIAS_US` without a rebuild. The
time-lapse's wake lead for a network camera is `kTlWakeEarlyNetMs` (`timelapse/timelapse.hpp`, 4000 ms; a camera sleeps only when the
next shot is more than 5.5 s away); B142 measured about 0.65 s from the wake to the first frame on the board, so 4 s stays. The 7.6 fixes: the warm-up after STREAMON is per camera (3 frames for a network
camera, 15 for USB: 15 frames would be 3 s at a network camera's 5 fps photo size), and a camera with no 30 fps size offers and
streams its sizes at its highest rate (a 15 fps network camera records).

**The fake camera** (`net/fake_netcam.*`, task V2) speaks firmware 0.1.0's HTTP API and `/av` on 127.0.0.1 at a free port: `/`,
`/info`, `/status`, `/snapshot.jpg`, `/stream`, `/av`, `/controls`, `/settings`, `POST /pair` (a window opened by the test), the token
rule (401, then 429 within 1 s), one stream at a time (409). Frames are the fake camera's test card as JPEG, each with a COM segment
`VHSNET n=<frame> t=<camera us> clap=<0|1>`; sound is a 440 Hz tone with an optional clap (a 1 kHz burst and a white frame at the
same camera time) for the sync checks. Faults: stall, drop (the port refused for a while), restart (new boot id), garbage, slow link,
dribbled writes, a size change, any EVENT, END, chunked answers, longer headers, a hang, and refusals of `/av` (`refuse_av`). The
unit groups (`tests/test_main.cpp`):

| Group | File | Covers |
|---|---|---|
| `net` | `test_net.cpp` | the pure parts: the parser (split reads at every byte, garbage, long headers, the 4 MiB limit), the payloads, `StreamCheck`, `ClockMap` (jitter, drift, stall, restart, settle, slew), the HTTP head, chunked bodies, `redact` |
| `netfake` | `test_net_fake.cpp` | the client, parser and clock map against the fake camera with every fault: refusals, a normal stream with the clap in step, stalls, a Wi-Fi drop, restarts, garbage, slow bytes, chunked answers, cancel |
| `netcam` | `test_netcam.cpp` | `NetCamera`, the router and the finder: every row of the errno map through a real call, every V4L2 call, controls, the hold, the capture thread on a network camera (size switch, photo hold, sleep and wake), 20 s recordings through the real recorder (MJPEG copy and x264) probed with ffprobe, the clap in step |
| `netstore` | `test_netstore.cpp` | `network-cameras.json`: 0600, atomic, the token there only, the tolerant read, 16 at most, Forget, per-camera settings by `net:<id>` |
| `netfind` | `test_netfind.cpp` | the mDNS query and parser on built and damaged packets, a fake responder, the row states, the composite finder, a photo's EXIF from a network camera |
| `netpair` | `test_netpair.cpp` | the pairing machine (every outcome, a fake clock), the session against the fake camera's window, the app's flows (save, name, pair again, a typed address, Try again) |
| `netaudio` | `test_netaudio.cpp` | `NetAudioCapture` (holes as silence, tracks, clock pairs), `NetMicLink` (refused, busy), the sound chooser with a network camera, `video_bias_us` |
| `nethold` | `test_nethold.cpp` | the 7.6 fixes (rates, warm-up, wake lead, a 10-picture time-lapse asleep between shots) and the recording hold through the Controller: a stall, a 2 s drop (silence of the right length, the clap in sync after it), a restart, past the hold |
| `netui` | `test_netui.cpp` | `app/net_view.*` (the screens' words and states), the scenes' network cameras (`scene_net.hpp`), the controller with them |

Every group but `net` runs with stderr captured and fails if the token appears in it.

Run only these (WSL):

```sh
wsl -e env VHS_GROUPS="net netfake netcam netstore netfind netpair netaudio nethold netui" sh apps/vhs/tests/run.sh
```

On a board without the real camera, the deck-verifier can stand the firmware repository's tools against a real camera
(`tools/check_cam.py --host <camera> --token-file <file>`, `tools/av_client.py --host <camera> --token-file <file> --secs 60`); both
read the token from a file or `VHSNETCAM_TOKEN` and never print it.

## The network camera's screens (0.9.0, task V8 of report 066)

- Design: the owner's mockups of 2026-12-15 (screens 1 to 9, D1 to D5). `src/core/app/net_view.*` (LVGL-free, group `netui`,
  `tests/test_netui.cpp`) holds the words and the states: `net_capture_state` / `net_capture_text` (Connecting, Reconnecting, Not
  reachable, Refused, Busy), the loss toasts, `net_rate_note` ("About 16 fps over Wi-Fi": the size's `fps_max` from `/info`, capped by
  `fps_cap`, times 0.92), the pairing lines, `NetWeakWatch`, the away tag. Two facts on one line are joined with `kNetSep` (" - "): the
  toolkit's built-in Montserrat has no middle dot.
- `src/ui/vhs_app_net.cpp`: Settings > Camera is its own page (`View::CamPick`: the USB cameras, the saved network cameras with their
  state, the bars and a chevron, "Add network camera"), Add camera (`NetAdd`), the pairing page (`NetPair`, `src/ui/net_pair_page.*`),
  the camera's page (`NetCam`) and its two pick lists (`NetCamPick`); Enter an address and Paired are the toolkit's dialogs.
  `RowsPage` gained the Radio row's own chevron (`#open`), the bars, a tag pill, a lead glyph, a red row and a centred note row; a
  network row's state gives way to its name. `CapturePage` draws the states in the picture area, the bars in the chip, and the amber
  REC tag while the camera is away. `FormatPage::set_head` names the camera over the rows and puts the note under them.
- The scenes play a network camera without a socket (`src/core/net/scene_net.hpp`): `VHS_FAKE_NET` (the saved cameras),
  `VHS_FAKE_MDNS` (found ones), `VHS_FAKE_PAIR` (how a pairing goes), `VHS_FAKE_NETCAM` (the saved camera the fake camera plays), and
  the fake script's `nethold`, `netback`, `netweak`, `netaway`, `netrestart`, `netstop`, `nettoken`, `netrefused`.
- Scenes (each also `-small` at 480x320, `-narrow` at 320x480 and `-square` at 720x720, 640x640, 480x480; the main file at 800x480,
  640x480, 480x480, 720x720, 480x800, 480x640):

  | Scene | Shows | Hook |
  |---|---|---|
  | `netcam-picklist` | the Camera page: USB, Wi-Fi, Camera network, Not reachable, Add | `VHS_FAKE_NET` three cameras |
  | `netcam-add`, `netcam-add-empty` | Add camera: found (New, Saved), and none found | `VHS_FAKE_MDNS` |
  | `netcam-address` | Enter an address, Connect | `keyboards 1`, `VHS_FAKE_PAIR wait` |
  | `netcam-address-bad` | an incomplete address: "Check the address.", no pairing | `keyboards 1` |
  | `netcam-address-edit` | the message goes at the first edit of either field; Connect checks the address again | `keyboards 1` |
  | `netcam-pair`, `netcam-pair-fail` | the ring, Paired with the name; not pressed in time, Try again | `VHS_FAKE_PAIR paired@6000`, `notpressed@3000` |
  | `netcam-page`, `netcam-forget` | the camera's page and Frame rate; Forget's question | `VHS_FAKE_NETCAM` |
  | `netcam-connecting`, `-reconnecting`, `-unreachable`, `-refused`, `-busy` | the capture page's states; Pair again | `VHS_FAKE_START_MS`, `nethold`, `off`, `netrefused`, `busy` |
  | `netcam-weak`, `netcam-chip` | the Weak Wi-Fi toast; the chip with the bars | `netweak`; `VHS_FAKE_CAMERAS` |
  | `netcam-chip-lone` | a lone network camera keeps the chip (owner 2026-12-17); its tap opens the Camera page, Esc back to the live view | `VHS_FAKE_NETCAM`, no `VHS_FAKE_CAMERAS` |
  | `netcam-rec-hold` | Waiting for, back, away too long | `nethold`, `netback`, `netaway` |
  | `netcam-sound-input`, `netcam-format` | the camera's microphone and its note; the camera's own sizes and their rate notes | `VHS_FAKE_NETCAM`; `VHS_FAKE netcam` (the network camera's list) |
  | `netcam-cjk` | a camera named in Chinese (the built-in font draws boxes; the layout is checked) | `VHS_FAKE_NET` |
  | `netcam-chip-ap`, `netcam-sound-input-ap`, `netcam-format-ap` | 0.9.1: the camera on its own network: the chip without bars, "16 kHz - direct", "over the camera network" and the note "depend on the camera network." | `VHS_FAKE_NET "Porch cam:ap"` |

  84 files: 21 scenes in four size classes, 462 shots. `camera-two`, `-small` and `-square` take the other camera with one tap now
  (the Camera page is a list of radio rows; the old choice page took a second tap).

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
are the 0.3.0 scenes `playback-square` (720x720 at 6.68 px/mm, shot 02) and `fullscreen` (720x720 at 10.0 px/mm, shot 02). The network
camera's frames (0.9.0, the V8 scenes, fake names and addresses only) are `camera-picklist-800x480.png` (`netcam-picklist` shot 01),
`netcam-add-800x480.png` (`netcam-add` 01), `netcam-pairing-800x480.png` (`netcam-pair` 01), `netcam-page-800x480.png` (`netcam-page`
01), `netcam-chip-800x480.png` (`netcam-chip` 01), `netcam-rec-waiting-800x480.png` (`netcam-rec-hold` 01) and
`format-network-640x480.png` (`netcam-format` 01). The USB frames did not change with 0.9.0 (the USB chip and the USB Format page look
as before) and were not retaken. The app has no `screenshots/` folder, so the Store lists none.
