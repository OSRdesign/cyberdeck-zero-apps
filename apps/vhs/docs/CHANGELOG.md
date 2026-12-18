# VHS: changes

Version history, newest first. [Back to the README](../README.md).

- **0.9.1** (2026-12-18; the routerless board test of 2026-12-17 on seveninch: B151 and B152 passed with builds based on
  0.9.0~net3. Board tests B154 and B155 added; B153 to B155 are the owner's, with a 0.9.1 test build. The published packages are not
  board-tested): **Fixed:** after
  VHS fell back to the USB camera because the network camera was not reachable, picking the network camera once it was back showed its
  picture with the old toast "<name> is not reachable: using <USB camera>." (the switch took the old camera's status for its outcome);
  the toast now speaks of that switch only. A fix in the sound queue found by the new tests (the network camera's queue read a dropped
  chunk after freeing it when it overflowed). **The camera's own network** (its `/info` says `active_mode` "ap"): the chip shows the
  camera's name without bars, the Weak Wi-Fi toast never comes and the journal says "frames skipped (N): camera network" (it said "(N,
  0 dBm): weak Wi-Fi"), Sound input says "16 kHz - link", the Format rows "About N fps over the camera network" and its note "...
  depend on the camera network.". A list row's name that wraps onto two lines now needs each line to fit: a word wider than the row
  lost its last letters ("Porch cam microphone" beside "16 kHz - link" at 320x480). **Guide:** "Without a router" says how to reconnect when the deck stays "connected" without traffic
  after a camera restart (`nmcli con up vhs-cam`), and that a camera in a warm room reaches 65 C and halves its frame rate by design.
  Decisions: docs/decisions.md "Network camera after the routerless board test".

- **0.9.0** (2026-12-17; report 066 of the launcher repo, tasks V1 to V9. Board tests B132 to B152 on seveninch with the owner's
  XIAO ESP32S3 Sense, 2026-12-16 and 2026-12-17, the 0.9.0~net1 to ~net3 test packages: passed, except the steps that need the owner
  by the camera, still open: the clap sync of B136 and B137, B138 (calibration) and B139, B143 by touch, B148, B149, B151, B152, and
  B153 for the chip of a lone network camera, added after them; details in tests/BOARD-TESTS.md. The published packages are not
  board-tested):
  **Network camera.** A Seeed XIAO ESP32S3 Sense with the `vhs-netcam` firmware 0.1.0 (same author, MIT, a separate repository,
  https://github.com/OSRdesign/vhs-netcam) is a camera source beside the USB cameras: live view, photos, recording (H.264 or MJPEG copy) with the camera's
  microphone in step, time-lapse (the camera sleeps between shots and wakes 4 s early), Camera controls, the Microphone page, Scenes,
  Edit and Merge. It sits behind the existing V4L2 seam (`NetCamera` answers the capture thread as a UVC camera would; one errno table
  carries the network's meaning), the sound is a third kind of sound input, and the camera's clock is mapped onto the deck's.
  **Set-up and pairing:** the Wi-Fi password is typed into the camera over its USB serial console, never into VHS; Settings > Camera >
  **Add network camera** lists the cameras found by mDNS (New, Saved) or takes an address (and a token); pairing by holding the camera's
  BOOT button 3 s within a 60 s countdown; the token is kept in `~/.config/vhs/network-cameras.json` (mode 0600) and never logged.
  **Screens** (the owner's mockups with D1 to D5, 2026-12-15): Settings > Camera is a page of its own (USB cameras, network cameras
  with Wi-Fi / Camera network / Not reachable, the bars and a chevron, Add network camera; one tap uses a camera); Add camera;
  Pairing; the network camera's page (name, address, mode, signal, speed, temperature, Picture quality, Frame rate, Forget this camera);
  the capture page's states (Connecting, Reconnecting, not reachable, refused with Pair again, in use by another device), the chip with
  the Wi-Fi bars (shown for a network camera that is the only camera too, its tap opening the Camera page: owner 2026-12-17), the
  weak-signal toast; the camera's microphone in Sound input; the Format page's rate note ("About 16 fps over Wi-Fi").
  **Recording hold:** when the camera goes away during a recording VHS waits up to 10 s with the amber tag "Waiting for <name>", fills
  the gap with silence and goes on ("<name> is back."); longer, or a camera restart, ends the scene and saves it.
  **Generic fixes** (plan 066 7.6): a camera without 30 fps sizes records at its highest rate; the warm-up is per camera.
  **Fixed after the board tests:** a network camera offers and records the sizes it lists, each at its own rate (H.264 720p at about
  17 fps); its controls stay as set (a value put back to its default, Upside down or Sharpness, is kept after a restart); the first 5 s
  of a stream and a signal of -65 dBm or better no longer give the weak Wi-Fi toast; the photo's EXIF Software names the app's version
  (0.8.0 wrote 0.4.0); a typed address that is incomplete or out of range is refused ("Check the address.", gone at the next edit); with
  no camera found Settings stays in its place (the way to Add network camera by touch); Merge took a cut network scene for 18 fps beside
  its 17 fps siblings (the rate is now the mean of the regular frame intervals); playback measured such a scene's rate instead of
  logging 30 fps; the REC timer runs on while "Waiting for <name>" instead of jumping the gap afterwards.
  **Permission:** `app.json` declares `network` (local network only, for the paired cameras).
  **Limits:** one viewer at a time; LAN-grade security (no TLS; `?t=` viewer URLs land in history); CJK camera names show boxes
  (waived for 0.9.0, D-55); the picture-sound offset (B138) is still to be calibrated on the board (the wake lead of B142 held: the
  camera woke in about 0.65 s against the 4 s lead); the routerless
  set-up with a second Wi-Fi adapter is untested until B151. Decisions: docs/decisions.md "Network camera (0.9.0)"; also there the owner's
  ruling of 2026-12-16 on five Edit and Merge design-QA points of 0.8.0 (no change in the build).

- **0.8.0** (2026-12-14; Edit and Merge (report 065 of the launcher repo), Screen off during the run and the remembered capture mode. There
  is no separate 0.7.0: the unpublished 0.7.0~draft.1 (the mode drafted as 0.6.1~draft.1) is part of this release, below. The board-test
  status of each part is in its paragraph. The cross build now maps the build paths out itself (`build.sh`): the 0.8.0~draft.1 binary held
  six header paths of the build box):
  **Edit and Merge**: the pure plan (marks, pieces, the join rule, `-cutN` names) and the muxer's copy mode (no re-encoding), the cut and join
  engines, the commit and its recovery at start (an edit or a merge cut short by a crash or a power loss is finished or undone at the next
  start), unit-tested on a PC. **The Edit page and its dialogs** (E8 / E9): T on a movie row or Playback, or the options
  sheet's new Edit row, opens Edit (picture, seek bar with the kept range and the splits, steps, Start / Split / End, the pieces, Save);
  the save box (new files or Replace original), the Replace confirmation, the save's progress (it goes on while VHS is hidden) and the
  leave question. The Edit section of the user guide has the keys. **Merge mode** (E10): M on a movie row or the
  options sheet's new Merge row opens merge mode on the Scenes list (movies only): one tap picks or drops a scene, numbered in the order
  picked; a scene that cannot join is dimmed with "Not available: <reason>" (a tap repeats it); the strip shows the total with Cancel and
  Merge (dimmed under two scenes). Merge opens a box with the new scene's name, length and size and Keep originals / Delete originals
  (asks once more; locked scenes always stay); the merge's progress and its toast; the new scene is selected after it. The movie's options
  sheet now has eight rows (Play, Edit, Merge, Rename, Lock, Convert, Copy, Delete; it scrolls where they do not fit). The Merge section of
  the user guide has the keys. Limits: H.264 cuts snap to key frames; H.265, AV1 and `.mov` are refused; no dropping of a middle piece; a
  merge over 4 GiB with Split long scenes Off on a FAT folder is not refused beforehand (it fails and keeps nothing). Board tests B122 to B131
  passed on seveninch with the C270, 2026-12-14, with the 0.8.0~draft.1 package (not tested there: the clap's sound sync, the 1080p merge
  refusal, a disk that fills during a save; observations in tests/BOARD-TESTS.md).
  **From 0.7.0~draft.1** (Screen off board-tested on seveninch with one defect, fixed after it and PC-tested only; the
  remembered mode's board test B113 passed on seveninch with the 0.6.1~draft.1 package): **Screen off during the run** and **the mode is remembered.**
  **Screen off during the run** (the owner's decisions of 2026-12-13; the Controller's rules in docs/decisions.md "Screen off during the run (0.7.0)"):
  the time-lapse set-up page has a fifth row, a switch (Off first, one tap flips it), stored as `timelapse_screen_off` in `settings.json` (written
  only when On). When it is On, a run every 30 s or more in front asks the launcher to switch the screen off (`screen off`, APP-CONTRACT 14) 10 s
  after the last touch or key; the running note says "Screen off in N s. A touch or a key wakes it." meanwhile (the Square class: "Screen off in
  N s" on the status line). While it is off a black cover lies over the page, nothing is drawn and the preview is not decoded (the camera and the
  shots go on as before; no light for a shot). A touch lights it and presses nothing (the cover stays until the finger lifts); a key lights it
  and does nothing else, except the volume, mute and media keys, which also go on to the launcher. The light comes back at once when the run
  ends (any end), when a notice or a dialog must show, and when VHS leaves the front; the launcher lights it on a hide, an exit or a crash. Under
  30 s the row is dimmed with "Works from 30 s intervals."; on a board whose launcher does not offer `screen` the row is not there. A refused
  request shows "Screen off is not available." and the screen stays on for the rest of that run. Scenes' hook `VHS_FAKE_SCREEN` (docs/DEVELOPMENT.md).
  **Fixed after the board test** (seveninch, 2026-12-13; PC-tested only): a key or a touch within about 100 ms of the `off` request left the
  screen dark (`on` refused). The requests are now strictly one at a time with the newest wish sent after the reply in flight, a refused `on`
  is tried again for about 2 s, the cover stays until the light is confirmed, and if it never is the page shows anyway and the next touch or
  key asks again.
  **The mode is remembered** (drafted as 0.6.1~draft.1): VHS opens in the capture mode you used last
  (Photo, Video or Time-lapse; 0.6.0's known limit). The mode is stored silently when you change it (Tab, the mode button) in `settings.json` as
  `capture_mode` (state, no Settings row; a file of 0.6.0 or an unknown value is Photo). Opening in Time-lapse only selects the mode, nothing starts.
  No camera at start, or a camera that cannot record in the mode (YUYV only), opens in Photo without a toast, and the file keeps the stored mode.
  A time-lapse run and its saving leave the stored mode alone (the mode cannot change meanwhile). Board test B113 passed on seveninch, 2026-12-13
  (0.6.1~draft.1: the three modes restored after quit and reopen, nothing started, `capture_mode` removed on Photo; by the mode button, Tab not tested;
  the no-camera fallback not testable there, covered by the unit tests). Decisions: docs/decisions.md "Remembered capture mode (0.7.0)".

- **0.6.0** (2026-12-13; P3b and P3c of report 062: time-lapse and more camera controls; design from the owner's canvas "VHS 0.6.0: time-lapse and camera controls",
  boards A to J, and the owner's decisions of 2026-12-13; the board test of the draft.1 package passed on one Pi 4B, seveninch, 2026-12-13; see docs/decisions.md "P3b"):
  **Time-lapse** is a third mode (Tab: Photo, Video, Time-lapse).
  **Set up** (the button, S, or Settings > Time-lapse): Interval 1 s to 30 min (5 s), Stop after By hand, 10 min to 2 h, 100 to 1000 frames, Lock exposure and colour, Keep
  the single pictures (the last two are switches: one tap). Space starts a run: the camera's JPEG every interval into a folder named like the movie (nothing decoded), the red button, "TIME-LAPSE 00:12:30" with
  the frames, "Next shot in 3 s", **Shot now** for an extra frame; from 30 s the camera sleeps between shots ("Camera asleep", it wakes 1.5 s early). Any end (Space, R, the
  stop, an unplug, the disk guard, VHS hidden or closed) copies the pictures into a 30 fps MJPEG MKV (split at 4 GiB), checks it, deletes the pictures (unless kept) and shows
  "Time-lapse saved" (OK / Play); Esc during a run asks first ("Stop the time-lapse and save it?" Keep going / Stop and save; Stop and save quits VHS); Scenes marks it "TIME-LAPSE - N frames". A run killed in the middle is made into its movie at the next start. A run with a stop needs twice its
  pictures free above the disk floor (else a red toast says what to do); by hand it warns under 100 MB. A YUYV-only camera cannot (needs MJPEG). Settings keys
  `timelapse_interval_s`, `timelapse_stop`, `timelapse_lock`, `timelapse_keep` (written only when changed). The Square class's mode buttons are now Photo | Video over
  Time-lapse.
  **More camera controls** (P3c, boards I and J of the same canvas): Settings > Camera controls lists every other control the camera reports, between Zoom and
  Power line, each only when the camera has it: Focus (its Auto is the camera's automatic focus), Brightness, Contrast, Saturation, Sharpness, Gain, Backlight
  (backlight compensation), then the rest by a short name (Hue, Mirror, Colour effect and others; a control VHS has no word for shows the camera's own name), 24 rows at most.
  A number opens the same page as Zoom (a minus and a plus of its step, Left / Right a step, Up / Down five, the range with the camera default, Auto where the
  camera has the switch, Default); a menu opens a pick list like Power line; an on/off control is a switch in the list. The list shows its scrollbar at rest; every name
  stays on one line beside its value (a long camera name is cut with dots, the value never); the stepper page has a key focus (Tab / Shift+Tab over the step buttons,
  the number, Auto and Default; off the number the arrows move it, Enter or Space presses). A value the camera marks inactive is greyed
  (Focus while automatic focus is on; Gain while an Exposure stop is on, because the stops set the gain). Saved per camera in `cameras.json` under `"extra"`
  (only what you changed) and written at every open, like the four; a 0.4.0 file reads as before.
  **Fixed after the board test** (tested on the PC): a greyed Gain shows the number the camera holds (it showed the stored 0 while an Exposure stop had set the
  camera's gain to 255); the space a run needs is estimated at 160 KB a frame at 1280x960, scaled by the picture's pixels (120 KB at 1280x720), until a run has
  measured its own rate (it was 100 KB at every size; the board's frames were 80 to 157 KB). **Known:** the mode (Photo, Video, Time-lapse) is not remembered
  when VHS starts again (a follow-up).

- **0.5.0** (2026-12-05; P3a of report 062: the convert queue; the packages are the draft.2 build, source unchanged apart from the version; board-tested on one Pi 4B, seveninch, by key):
  **Convert queue.** A movie's options sheet (and key **C** in Scenes) opens the **Convert** page: the targets the board offers (never larger than the scene), the size and time of each, **Speed**
  (Background or Fast) and **Original** (Keep both, or Replace original after a question); jobs run one at a time in the background, **Queue** page, pause, resume, cancel, pauses for a recording and for heat, saved in
  `~/.config/vhs/queue.json`; Settings has **Convert to** and, on a battery board, **Only while charging**. **Esc at the top page with a conversion running or waiting asks first** (Keep going / Stop on a multitasking
  launcher; Stay / Leave without). **Measured on a Pi 4B** (hardware encoder, MJPEG source): 20 s of video took 9 s, 60 s took 23 s, 5 min took 109 s, a 1080p scene of 60 s took 40 s (0.4 minutes of work per minute of
  video at 720p, 0.7 at 1080p); the other boards' times are estimates. The owner accepted all the new strings as written, key C included (2026-12-05). **Not tested on a board:** touch on the Convert and Queue pages;
  the Zero 2 W and Pi 3A+ (x264 and Fast); the battery row "Only while charging"; H.265 and AV1 on a Pi 5; real CJK glyphs; a toast that arrives while the launcher shows its idle clock is not shown until the launcher
  is in front (launcher side, a follow-up request). The entries below are the drafts that led to it.
- **0.5.0~draft.2** (the first board test of draft.1, a Pi 4B, 2026-12-05; draft, not published): **The Pi 4B's times are measured** (hardware encoder, MJPEG 720p to H.264 720p: 20 s of video took 9 s, 60 s
  took 23 s, 5 min took 109 s; a 1080p scene of 60 s took 40 s): the page now says 0.4 minutes of work per minute of video at 720p and 0.7 at 1080p (it had said "under 1 min" for a 5 minute scene that took 1.8 min); the
  other boards' times stay estimates. **The "left" of a running job is finer:** from its own speed, to 5 seconds under 5 minutes ("about 1 min 40 s left"), whole minutes above. **Esc at the top page with a
  conversion running or waiting asks first:** "A conversion is running. Keep it going in the background?" (Keep going hides VHS like Super; Stop ends it) on a multitasking launcher, "Leaving VHS pauses the
  conversion." (Stay / Leave) without (strings proposed). Documents: the targets each board class offers are stated as the code has them (Pi 4B: 720p and 1080p, never above the scene); over four hours the time and
  message are red; `queue.json` keeps the user's pauses and not the board's holds (written down).
- **0.5.0~draft.1** (P3a of report 062: the convert queue; draft, not published; design from the owner's canvas "VHS P3a Convert queue" with
  "Accept all recommendations (Recommended)", 2026-12-05; built and tested on the PC only, see docs/decisions.md "P3a" and the README's Known limits):
  **Convert.** A movie's options sheet has a new row **Convert** (key **C**, also from the Scenes list) that always opens the **Convert** page: the
  targets the board offers this scene (Small (H.264) 640x480 / 720p / 1080p on a Zero 2 W and a Pi 3A+, 720p / 1080p on a Pi 4B, 1080p / 720p on a Pi 5 class board with
  Smaller (H.265) 1080p and Smaller (AV1) 720p when FFmpeg has libx265 and SVT-AV1; never a target larger than the scene, and a scene that is already H.264 only something smaller), each with the
  size of the result and the time it will take on this board; the board's default chosen (720p; 1080p on a Pi 5), **Speed** (Background: 2 cores at nice 10 and
  the idle I/O class; Fast: all cores, only on mains power, not on a Pi 4B whose hardware encoder is used) and **Original** (Keep both, the default every time;
  Replace original, refused on a locked scene and confirmed once: "Delete the original scene?"). Over an hour the time is amber with a suggestion; over four
  hours the page says so in red and shows the ffmpeg line to run on a PC; a disk that cannot hold the result dims Convert with "<free> free, <need> needed.".
  **The queue.** One job runs at a time inside VHS (a worker thread, libavcodec, no daemon). A scene being converted shows "Converting 42 %" with a thin bar in
  Scenes, and a pinned first row **Convert queue** ("2 jobs") opens the **Queue** page: **Pause all** / **Resume all**, one row per job with its state and
  reason (a recording started, too warm, VHS was closed, not enough disk, on battery), a job's sheet (Pause or Resume, Cancel conversion; a running job asks
  first). A recording pauses the queue at once and it goes on 10 s after; above 75 C it pauses and goes on under 65 C; a closed VHS saves the queue and the jobs go
  on by themselves at the next start (on a multitasking board a hidden VHS keeps converting). The queue is `~/.config/vhs/queue.json`. The result is written to
  `.<name>.part.mp4`, checked (duration within 0.5 s, first and last frame decode), synced and renamed to `<scene>-h264.mp4` (`-h265`, `-av1`), a scene of its own marked
  "Converted"; only then, if chosen, the original goes. Toasts: done, failed, disk, recording pause; the rest shows on the queue row. **Settings** has **Convert to**
  (the picker's starting target) and, on a board with a battery, **Only while charging**.
  **Design QA fixes (2026-12-05).** The question "Cancel this conversion?" sizes its buttons to their text (no more "Cancel conversior" at 320 px); a
  target row whose name would wrap beside the time puts the time under the name (480x480); the Queue footer wraps instead of being cut at 320 px; the
  state lines of all jobs share one text size; a conversion that finishes while VHS is hidden shows its new scene when VHS is shown again.

- **0.4.0** (2026-12-04; P2c and P2d of report 062: camera controls and microphone controls; design from the owner's canvas
  CC9A4LBJQ4cg8HmTc5kxjq with "Accept all recommendations", 2026-12-03; board-tested on one Pi 4B with a C270 only, see the README's Known limits for what was not tested on a board):
  **Camera controls.** Settings has a new row **Camera controls** (value Default, or Changed) under Camera, for the camera Settings
  shows; it is absent on a camera that has none of the four controls. The page (header title **Controls**, a section "Saved for this
  camera") lists only the controls the camera really has, read by QUERYCTRL and QUERYMENU: **Exposure** (the stops of the Photo-mode
  row, Auto in the middle: the two places are one setting), **White balance** (Auto, or the camera's Kelvin range), **Zoom** (a percent,
  100 and up, only where the camera has a 100-based digital zoom) and **Power line** (50 Hz, 60 Hz, Off, and Auto where the camera lists
  it); **Reset** puts every control of this camera back at once, with the notice "Camera controls: Default.", asking nothing. A control
  opens a numeric edit page (the name and range, the **Auto** switch for white balance, the number, the step buttons -500 -100 +100
  +500 / -50 -10 +10 +50 / -1 +1, a bar, **Default**; a live picture beside it where the panel has room, none at 480x320); a greyed
  control (Auto on) takes no step. Keys: - and + a step, Up and Down a big step, A the Auto switch, D Default, Esc back. Every step
  applies live and is saved at once, per camera (`~/.config/vhs/cameras.json`, keyed by vendor:product and serial, else by the by-id
  name), only what you changed, and is written to the camera again at every open (a UVC camera forgets its controls when it
  re-enumerates). The camera stays open on these pages only. No software zoom.
  **Microphone controls.** **Settings > Sound input** is a page in the Format page's look: **Camera microphone** first (the Default;
  absent on a camera with no microphone, then the first capture card is the Default), the other capture cards by name, Bluetooth
  headsets where a sound server runs ("Bluetooth headset - speech quality", 16 kHz; a paired headset that is off is dimmed and says
  "The headset microphone is off"), **No sound**, and Cassette's note under the list. A Bluetooth headset records mono at its call rate
  (16 kHz, 8 kHz on a narrow-band one), AAC at that rate. **Settings > Microphone** (value Default, or Changed) opens the microphone
  while it shows: Cassette's level meter (15 bars, TARGET, PEAK), **Input level** 0 to 100 % (5 % a press, or one step of the card when that is more; the card's own capture
  control; "Not applicable" on a headset or a card without one; a level is written to the card only after you change it), **Soft gain** 0
  to +24 dB, **Mic mute**, **Low cut 80 Hz** and **Limiter**, applied in the audio path before the encoder (Cassette's processing).
  While recording, the meter sits on a dark strip at the picture's bottom with the Sound on lamp above it; **M**, or a tap on the lamp
  or the strip, mutes (the tag reads **Mic muted**, the meter goes dark, the note says "Microphone muted"; muting is saved and a
  muted scene starts muted); a mute is silence of the right length, no gap. The notice for a silent input now names it ("No sound from
  USB Audio Device.") and never comes while muted. The recording note says "With sound" for every input.
  **Design QA fixes of the draft (2026-12-04).** A control's name on the edit page is never cut with dots where the range can shrink instead ("White balance" stays whole at 640x480 and 480x480); the Sound input detail line ("Bluetooth headset - speech quality") shrinks to fit at 320x480; after Reset the notice no longer covers the Reset row (a list ends above the notice and scrolls the pressed row into view); with the Microphone page open, hiding the app (X-Background=run) releases the microphone and showing it opens it again; the meter's TARGET and PEAK labels and the chooser's Default mark are the CAPTION size at least.
  **Design QA rulings on the new text size (2026-12-04).** At 480x480 a Stepper row (Input level, Soft gain) that does not fit beside its buttons puts the
  minus and plus under its whole label; a greyed item row ("Input level" / "Not applicable" on a headset) puts the value under the label; Format names
  wrap at spaces only ("Small (H.264)" / "720p", never inside "H.264"); the countdown number, the camera chip and the Exposure label of the landscape and
  portrait Capture page and the Full screen overlay take the CAPTION size as their smallest type (the Square class's own floors stay, see decisions.md). The Settings row "Camera controls" beside "Changed" is still cut at 480x480 (the toolkit's list has no second line; follow-up for the launcher).
  **Fixes after the board test on a Pi 4B with a C270 (2026-12-04).** (1) **Input level** could not be stepped down from 90 % on a card of 16
  raw steps: the 5 % step rounded to the same raw value and the percent was read back from the card, so Left did nothing. A press now
  moves by 5 % or by one raw step of the card, whichever is more, and the percent shown is the card's own position (a 16-step card reads 0,
  7, 13, 20 ... 93, 100 %); both ends are always reached and a press at an end does nothing. (2) The saved Input level of a card without a name,
  a by-id path or a vendor:product (the C270's microphone) was stored under the key `||`, shared by every such card; the key now ends in the
  ALSA card id (`||#<id>`), and a card with no identity at all neither saves nor restores a level. (3) **White balance** shows and steps the
  plan's 2300 to 6500 K inside the camera's own range (the C270 says 0 to 10000 K); a value outside shows clamped on open and nothing is written
  by opening. (4) When VHS stops with the camera open (quit, Settings, the camera released) it gives white balance (the automatic switch and, for
  a camera that was manual, its temperature), the power line and zoom back as the camera held them when VHS first opened it; nothing is written
  when the controls were never touched, and a hide that keeps the camera open writes nothing. (5) **Not changed:** Exposure steps still run the
  feedback loop of up to 6 writes (a loop on the measured picture, not one write); see the board test B79.
  **One text size per kind of row (owner ruling of 2026-12-04, "Comfortable everywhere", "Into 0.4.0 before publish").** Every list row of the app now
  takes its sizes from the toolkit's comfortable list through one helper: the label (and the edit page's name and Auto label) at the list's label size,
  the value, the detail line and the warning at the value size, the section head at the section size, the badge and the Default mark at the value size
  and never under the CAPTION size (14 px at least), the edit page's range and small texts at CAPTION. The Settings page is comfortable too (ROW high
  rows, the same px as the other pages; it was compact, so at 640x480 its labels were 30 px against 34 on the Camera controls page, and 16 against 34 at
  480x480). A label shrinks only when it does not fit, down to the value size (it was three quarters and 12 px); a radio row's name or grey line that does not fit even then wraps onto a second line (the row grows, the Default mark goes under the name) and an item row's label is cut with dots only then; the
  Format page's mark was 10 px, its detail 12 px and the edit page's range 12 px at 480x320: all 14 px or more now, the table of the sizes is in
  `docs/decisions.md`. The Format page's rows are higher (two lines of the list's text) and its list scrolls sooner at the small screens. **Fixed:**
  opening a camera whose saved exposure is restored and whose white balance was left manual outside the range (a clamped 9000 K) wrote a stray
  `"wb_auto": false` with no `wb_k` to cameras.json; opening writes nothing now (the exposure restore no longer saves, and the model saves the switch
  only after you touched it or the temperature; test `open_writes_nothing`).
- **0.3.0** (published 2026-12-03, PR #193; P2b of report 062: full-screen playback; board-tested on one Pi 4B, 800x480, see Known
  limitations below): **full-screen playback** of any scene, MJPEG (MKV) or H.264 (MP4), from the windowed player by the **F** key,
  the new **Full screen** button, or a **double tap on the picture**. The picture fills the panel (aspect kept, black bars; a
  portrait panel letterboxes, nothing is turned) and nothing else is drawn until a tap or a key shows the **overlay**: the scene's
  name and a **Close** cross at the top, the seek bar (tap or drag, one seek on release) with the elapsed and total time, **-5 s**,
  **Pause / Play**, **+5 s**, **"-"**, the level with the output's name, **"+"** and **Window** at the bottom, each button with a
  faint outline. It hides 3 s after the last input while playing and stays while paused. **Esc, Close, Window or F** go back to the
  windowed player (never straight to Scenes); a second Esc goes to Scenes; holding Esc 3 s still ends the app (the launcher's
  watchdog). Keys: Space or Enter plays / pauses, Left / Right seek 5 s (Shift 30 s), **Up / Down and `+` / `-` set the volume in the
  windowed player as well as in full screen** (the owner accepted this), F toggles. A change of the launcher's own volume
  (`status.state`, after a volume key) shows the overlay and reads the launcher's level for 2 s. The movie, its clock and the sound
  are not touched by the switch; the picture is fitted to the panel at decode (the JPEG scale or the YUV conversion, never LVGL),
  pictures queued for the old size are skipped (a few frames at most). **Fixed after the first board test:** an MJPEG scene paused
  or ended in the windowed player and then F kept the windowed-size picture on the full screen, because a seek to a position between
  two frames showed no picture while the clock stood still (the same hole made a tap on the seek bar between two frames show
  nothing new); the movie now starts one frame period before the position and a seek past the last frame shows the last frame
  (decisions.md has the cause). Ruling R-7 (the header band's rules do not apply to full-screen playback) is recorded in
  `docs/decisions.md` with how each of its five conditions is met. A photo's EXIF Software tag reads "VHS 0.3.0" (0.4.0: "VHS 0.4.0"). The live view does
  not go full screen. The Playback page's Full screen button is new in the windowed player too.

  **Known limitations of 0.3.0 (not tested on a board).** Tested on a **Pi 4B (800x480) only**, by key, in the Controller-led run of
  2026-12-03 (the full-screen steps passed after the fix above; one B56 failure was found and fixed). Not run on any board: **all
  touch** (the double tap, the seek-bar drag and tap, the Close cross, the Full screen button, B58), a 2 minute run of sound across
  many switches (the scenes ran 21 to 30 s), the overlay's output-name line (the second line under the level), the Pi 3A+, Zero 2 W,
  Pi 5, HackBerry and every other board and screen, and the sanitizers (ASan and TSan) after the final seek fix. The owner's touch
  tests are pending. The 0.2.0 limits below still stand.
- **0.2.0** (published 2026-12-03; P2a of report 062: H.264 recording and the recording-format picker; board-tested on one
  Pi 4B, see Known limitations below): **H.264 recording** in a fragmented MP4 with AAC (MJPEG copy stays MKV with AAC): the
  hardware encoder by capability (the V4L2 codec node of the Zero 2 W, the Pi 3A+ and the Pi 4B, through libavcodec's
  `h264_v4l2m2m`) and x264 through libavcodec elsewhere, one keyframe a second, fragments of about 2 s; a scene cut by a power
  pull is trimmed to its last complete fragment at the next start. **Settings > Format** replaces Video size: one row for the
  codec and the size (the camera's mode follows), a page with the board's formats (Default and smallest files first, the one in
  use marked, OK / Borderline / Too slow badges from a table of measured numbers per board class, Too slow not selectable,
  Borderline with "May drop frames on this board", unmeasured formats hidden; no Hardware / Software words, no third
  "Smallest" level), a tap on the selected row sets it and goes back. New installs start on the board default (Zero 2 W hardware
  H.264 640x480 from YUYV, Pi 3A+ and Pi 4B hardware 720p at 4 Mbit/s, Pi 5 and HackBerry x264 veryfast 1080p); a user of 0.1.3
  **keeps MJPEG copy** as their format, with no Default mark, and gets the one-time row **Smaller files available**, which goes
  once the Format page is opened or a format is picked. The recording screen has a **format chip** beside the timer; the live
  watchdog asks **Recording is falling behind** (Cancel keeps the format and may ask once more a minute later; Switch finishes
  the scene and continues in MJPEG copy as a new one, with the notice "Fell behind: new scene now in full quality" for 5 s);
  it never switches by itself. The Scenes rows show time, size and format (old MJPEG scenes too, the portrait rows as well).
  The first board run (Pi 4B, 2026-12-03) found that the encoder's MP4 had no SPS and PPS (no avcC); fixed before this release
  (the encoder's headers are read from its context or its first keyframe; with none the scene goes on as MJPEG copy; a finished
  MP4 without avcC is flagged "damaged"). The second run on the same Pi 4B (hardware H.264 720p at 4 Mbit/s): the scene plays in
  VHS and on a PC, a 30 minute recording ran without throttling, and a scene cut by pulling the power was repaired at the next
  start. A photo's EXIF Software tag now reads "VHS 0.2.0" (it had stayed "VHS 0.1.3" in the draft). Unchanged: the camera, photos, sound input, playback, copy.

  **Known limitations of 0.2.0 (not tested on a board).** Hardware H.264 was verified on a **Pi 4B only**. Not run on any board:
  touch on the Format page; the "Recording is falling behind" dialog; the Borderline and Too slow rows (B16: Pi 3A+, Zero 2 W);
  the clap and sound sync (video and sound within a frame); the x264 path on a Pi 5 or a HackBerry; the YUYV path (the
  Zero 2 W's 640x480 default); builds against FFmpeg 7.x headers. Their badges and defaults are the measured numbers of
  the plan (16.3), not a board run of this build.
- **0.1.3** (published 2026-11-30; board test OK on the `ee524a5` build (owner, 2026-11-29)): built at the launcher pin `ee524a5` (the shared text field's
  selection and clipboard). Rename and Settings > Name prefix get selection (Shift+arrows, Home, End, double tap), Ctrl+A,
  Copy, Cut and Paste (keys, or a handle and bubble after a tap with a finger in the box;
  [the rules](USER-GUIDE.md#text-boxes-selection-and-clipboard)). No change in the app's own code but the version in a photo's EXIF
  Software tag. Copy, Cut and Paste need a launcher with the clipboard (0.10.12 or later).
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the published `a19b03ee` packages have no recorded board test.
- **0.1.2** (published 2026-11-21): the **camera chooser** (Settings > Camera, a camera chip on the live view with two or more
  cameras, the C key, the choice remembered by a stable id, a toast when the remembered camera is not plugged in, the
  photo and video sizes kept per camera) and the **sound input chooser** (Settings > Sound input: Automatic, any ALSA
  capture card including built-in ones, No sound; a built-in microphone at 44.1 or 48 kHz, mono or stereo, 16 or 32 bit,
  `plughw:` and the sound server's route; the camera's own microphone is still the Automatic choice). Made for the
  Panasonic FZ-M1, whose two built-in cameras have no microphone. In Photo mode an **Exposure row** (-2, -1, Auto, +1, +2
  stops, software metering, only on cameras with manual exposure; the preview's shutter is capped at 66 ms with the gain
  making up the rest so it stays smooth, the photo gets the true shutter), the **8 MP Photo size** (every MJPEG size in
  Settings > Photo size, with a fallback to a smaller one when the camera refuses a size) and the **focus wait** before a
  photo on autofocus cameras. One camera and the camera's own microphone behave as in 0.1.1. Board tests B39-B42, B45,
  B46 and B48 passed on the FZ-M1.

- **0.1.1** (2026-11-17): the Square layout for large square screens (the HackBerry's 720x720, and 480x480, 640x640
  and the like): the picture across the panel, one control row of 56 px buttons and a status line, type 20 px at the
  smallest at 720, and Scenes, the options sheet, playback, the photo review, the dialogs and Settings at the same scale
  (board tests B33-B38 passed on the HackBerry). Nothing changes on the other screens.
- **0.1.0** (2026-11-16): the first release, phase P1 of report 062. The live view of the whole frame, photos
  (Instant and Light, EXIF), the self-timer, MJPEG movies with the camera's microphone in MKV (auto-split, journal and
  repair, the disk guard, the Sound-on lamp), the Scenes list with its options sheet, copy to a USB drive, photo review,
  windowed playback on Vinyl's output stack, Settings, and the hide that finishes and saves a recording
  (`X-Background=run`).
