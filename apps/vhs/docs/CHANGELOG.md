# VHS: changes

Version history, newest first. [Back to the README](../README.md).

- **0.3.0** (release prepared 2026-12-03; P2b of report 062: full-screen playback; board-tested on one Pi 4B, 800x480, see Known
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
  `docs/decisions.md` with how each of its five conditions is met. A photo's EXIF Software tag reads "VHS 0.3.0". The live view does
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
