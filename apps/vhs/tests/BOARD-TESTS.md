# VHS: board tests (0.3.0; about 25 minutes per board; B39-B44 are the 0.1.2 choosers, B49-B51 the 0.1.3 text boxes, B13-B16 and B52-B54 the 0.2.0 H.264 recording, B18 and B55-B60 the 0.3.0 full-screen playback)

Controller-led: the Controller installs the draft `.deb` and reads the launcher's journal (the `[vhs]` lines); the owner
runs the steps and says what was seen. What the PC cannot tell: the real camera, the real microphone, the sound outputs,
the USB bus, the SD card, the supply and how the keys and the touch feel. The core (the camera states, the modes, the
recorder, the journal and repair, the scenes, the copy job, the presenter and the clock) and every page run on the PC with
a fake camera (`wsl -e sh apps/vhs/build.sh host`, the scenes of `tests/scenes`).

Numbers: B1-B12 keep the plan's P1 numbers (report 062, section 13), adjusted to the P0 probes and the spike. B13-B24 are
reserved for P2 and P3 (plan 13.4 and 13.5): P2a (0.2.0, H.264 recording and the Format page) uses B13-B16 as the plan
words them, B18 (full-screen playback, 0.3.0) is used and B17 and B19 stay for the later P2 parts (sound input, camera controls). The tests new in P1
start at B25; the P2a tests that are not in the plan are B52-B54.

## Boards

| Short | Board | Screen and sound | What it is for |
|---|---|---|---|
| **R5** | RPI52 (Pi 5) | 800x480, PipeWire, no wired out | the fast board; a USB or Bluetooth output for playback |
| **4F** | Pi 4B with the FineCam | 800x480, ALSA only | the supported camera on a mid board |
| **4C** | Pi 4B with the Logitech C270 | as 4F | the second camera: no 1080p (largest mode 1280x960), its microphone is a separate card |
| **PP** | palmpi (Pi 3A+) | 800x480, good supply | a slow board; dwc_otg USB; it needs the good supply (a weak one gave under-voltage and a reboot with the camera) |
| **HB** | HackBerry | 720x720 square, 6.68 px/mm, touch and keyboard | the Square class: the type 20 px at the smallest, the 688x440 picture, the 56 px buttons (tests B33-B38) |
| **FZ** | Panasonic FZ-M1 (amd64, Armbian / Ubuntu 26.04, desktop launcher) | 1280x800, PipeWire; two built-in USB cameras with no microphone ("USB FHD Webcam", "USB2.0 Camera"), one capture card "HDA Intel PCH" | the 0.1.2 choosers (B39-B44) |
| **Z8** | zero8 (Zero 2 W) | 320x480 PDA | the slowest board; dwc_otg USB; the touch controller is sometimes dead after boot, so power-cycle it 10-15 s before the tests (keys work everywhere) |

## Preparation (Controller)

1. `sudo apt install ./vhs_0.1.3_arm64.deb` (`_amd64.deb` on the FZ) (the package; apt adds `libturbojpeg0`, which was absent on the Pi 4B,
   and the FFmpeg libraries). `/usr/share/APPLaunch/bin/vhs --list` prints the cameras, the chosen one's modes, the board's
   selection and the codec nodes; `--selftest` and `--bench` are the other headless commands.
2. The camera in the named board. The FineCam's switch in position B (landscape) unless a test says otherwise. A phone
   with a stopwatch for B12 and a clap and some talking for B6: the repository holds no real recordings of people, so
   film a stopwatch, a clap or a test card.
3. Logs: the launcher's journal (`journalctl --user -u <launcher service> -f`); VHS's lines start with `[vhs]`. The stats
   line comes every 10 s; started with `VHS_STATS=1` it comes every second. "The journal" in the table below means this
   log; a recording's own journal is `~/VHS/.journal/<stem>.json`.
4. R5 has no wired output: a USB or Bluetooth output for B9. For B27 a FAT32 USB stick. For B26 and B30 the hidden keys
   `split_mib` and `min_free_mb` in `~/.config/vhs/settings.json` (see `docs/SETTINGS.md`). For B32 an ssh login. On a PC:
   `ffprobe` for the frame counts, mpv or VLC for playing the scenes.

## Budgets the stats lines are read against (brief 14)

Measured with the spike's page statistics (MJPEG, 30 fps); the Pi 4B's numbers were not read there.

| Item | Pass |
|---|---|
| Preview, zero8, Instant (1080p, 1/4) | <= 0.75 core, >= 26 fps shown |
| Preview, zero8, 720p (while recording) | <= 0.45 core, >= 26 fps |
| Preview, palmpi, 1080p 1/2 | <= 0.80 core, >= 29 fps |
| Preview, RPI52 | <= 0.35 core, >= 29 fps |
| Camera to screen (zero8, 1080p) | mean <= 60 ms, p95 <= 90 ms |
| Recorder extra CPU (writer, microphone, AAC), zero8, 720p | <= 0.25 core |
| Whole process while recording, zero8 | <= 0.9 core of 4 |
| REC to the first written frame | <= 1.5 s with a mode switch, <= 0.3 s without |
| Photo | Instant <= 0.3 s, Light <= 2 s |
| VmRSS, zero8, recording | <= 100 MB |
| Playback, MJPEG 720p, zero8 | >= 28 fps, <= 0.5 core |
| Playback, MJPEG 1080p, zero8 | >= 25 fps, <= 0.8 core |
| Thermal | no throttling in 10 minutes of recording (palmpi, zero8) |

## Steps (owner)

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B1 | Open VHS with the camera plugged | live picture within 2 s, upright, the whole frame (no crop), smooth; stats line within the budgets above | all | not run |
| B2 | Unplug, wait 10 s, replug (not recording) | "Camera unplugged.", the NoCamera page, the picture back within 3 s of the replug | R5, 4F, Z8 | not run |
| B3 | Flip the camera's switch while live | xhci: the Turned overlay, portrait picture within about 3 s, Settings sizes now portrait. dwc_otg: **optional, owner's word, may need a reboot**: the NoCamera page with the replug/restart hint | R5, 4F; PP or Z8 optional | not run |
| B4 | Photo by Space and by the on-screen shutter | in Scenes; opens on a PC at 1920x1080 (C270: 1280x960); EXIF date right with the clock set | all | not run |
| B5 | Settings > Photo = Light, take a photo | under 2 s; preview resumes; then back to Instant | PP, Z8 | not run |
| B6 | Record 1 min (MJPEG 720p, camera mic), clap at the start, talk | plays in VHS and on a PC (mpv or VLC), clap in sync, Sound-on lamp lit while talking | all (4C: the mic on its separate card) | not run |
| B7 | Unplug the camera while recording | the scene ends at the unplug, plays to the cut; toast | 4F, Z8 | not run |
| B8 | Scenes: newest first, filter, rename, lock, try to delete the locked one, delete another (asks first) | as described; a locked scene cannot be deleted | PP, Z8 (portrait layout) | not run |
| B9 | Windowed playback: play, pause, seek by tap, drag and Left/Right; volume -/+ and volume keys | works; level shows; R5 plays on a USB or Bluetooth output, or shows the no-output notice | R5, 4F, Z8 | not run (re-test, see Findings) |
| B10 | Super, then three fingers, during playback and during a recording | playback paused; recording finished and playable; on return the camera reopens | R5, 4F, PP | not run |
| B11 | Every page at 800x480 and at 320x480 | nothing off-screen; header per the band rules | PP, Z8 | not run |
| B12 | Film a phone stopwatch next to the screen | delay under 0.3 s | Z8, R5 | not run |
| B25 | Self-timer 3 s photo, 10 s video; cancel once by tap, once by Esc | photo flashes at zero; video starts at zero; a cancel takes nothing | PP | not run |
| B26 | Controller sets hidden `split_mib` = 200; record 2 min at 1080p | parts `_p2`... in Scenes; each plays in VHS and on a PC; across a cut at most a frame or two missing | R5 | not run |
| B27 | USB stick (FAT32): copy a scene and a photo; start another copy and cancel it | progress shown; the cancelled file is absent on the stick; copied files play on a PC. No udisks2: the notice | R5, Z8 | not run |
| B28 | C270: Settings sizes; record 1 min of 720p in indoor light | no 1080p offered, Photo size 1280x960; the journal says `exposure_auto_priority ... set 0`; ffprobe frame count about 1800 (30 fps) | 4C | not run |
| B29 | FineCam in dim light, record 1 min of 720p | about 1800 frames; journal shows the control state (C14 probe on the FineCam) | 4F | not run |
| B30 | Optional: Controller sets `min_free_mb` to free space minus 200, record | stops with the red toast after about 200 MB; the scene plays | R5 | not run |
| B31 | Optional, owner's word: power pull during a recording | at the next start "repaired"; plays to within about 2 s of the cut | 4F | not run |
| B32 | Optional: `arecord -D hw:CARD=CM969 ...` running over ssh, then record | video-only scene, mic-busy toast | 4F | not run |
| B33 | HB: live view in Photo and in Video mode, from arm's length | the status line, the size chip, the buttons and the hint text read without leaning in (smallest text 3 mm); the picture fills the panel's width; no empty band under the status line; the chosen mode (Photo or Video) has the amber ring; "Scenes" shows the count of the scenes beside it | HB | passed on HB, 2026-11-17 |
| B34 | HB: tap each of Photo, Video, the shutter, Scenes and Settings with a thumb, then with a finger | every tap lands on the right button on the first try (each is at least 56 px, 8.4 mm); Video switches the mode and the chip, Photo switches back; the key hints in the status line match the keys (Space, Tab, R) | HB | passed on HB, 2026-11-17 |
| B35 | HB: record 20 s in each mode | the REC tag with the time (large, at the picture's top left), "Sound on" at the top right, "Photo now" in the left column, the red Stop in the middle, Scenes and Settings dimmed; the status line shows the size and written bytes at the left, the time left on the disk at the right; nothing overlaps the picture's corners | HB | passed on HB, 2026-11-17 |
| B36 | HB: Scenes with 7 or more scenes, hold a row 1.5 s, Play / Rename / Lock / Copy / Delete from the sheet, then playback (seek by tap and drag, Pause, volume - and +) and a photo review | no text under 3 mm or cut off; the chips, the count, the hint line and the sheet's key letters (dark on cream) read; rows scroll; the seek bar is easy to hit (56 px); every page keeps the header clear; nothing overlaps on any of these pages | HB | passed on HB, 2026-11-17 |
| B37 | HB: Settings (open a pick list, choose), the copy dialog with a USB stick, the self-timer countdown (3 s), a toast (unplug the camera), the NoCamera page | text 20 px or more everywhere; the countdown ring sits in the picture's middle; Cancel is a full button; the toast is readable over the picture and does not cover the control row; the NoCamera block is centred with its Scenes button | HB | passed on HB, 2026-11-17 |
| B38 | A 480x480 or 640x640 panel when one is at hand (or the host harness sheets in `tests/scenes/*-square.scene`: `build.sh host`) | the same pages, scaled: text proportional (13 px at 480 is the floor of the type), buttons never under TARGET, nothing cut or overlapping | any Square board | passed on HB, 2026-11-17 |

### 0.1.2: the camera and sound input choosers (owner)

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B39 | FZ: open VHS; a camera chip with a name shows at the picture's top right ("USB FHD Webcam" or "USB2.0 Camera"); tap it, then press C | the picture switches to the other camera within about 2 s, the chip shows its name, the status text says "C changes the camera."; tapping or C again returns; no freeze, no crash; in the journal the `[vhs] camera: switch to ...` and `streaming` lines | FZ | passed on FZ, 2026-11-21 |
| B40 | FZ: Settings > Camera (tap a row, tap again); choose the other camera; Esc | the list names both cameras with "USB 9.3" / "USB 9.4" beside them, the one in use marked; the live view opens on the chosen camera; close VHS (Esc) and open it again: the same camera is in use | FZ | passed on FZ, 2026-11-21 |
| B41 | FZ: Settings > Sound input; then record 20 s of speaking with Automatic, play it back in VHS and on a PC | the list has Automatic ("HDA Intel PCH" beside it), "HDA Intel PCH" ("Built-in"), "No sound"; the Sound on lamp lights while speaking; the scene has sound at a normal level, in sync; the journal line `recording: REC ..., sound PCH ...` shows the rate and channel count the card gave (also try the card chosen by name, and with another program recording from the microphone) | FZ | passed on FZ, 2026-11-21 |
| B42 | FZ: Sound input = No sound, record 10 s; then a scene started while recording: press C | silent scene, no toast; Automatic again: sound again; C while recording: "Stop the recording to change the camera." and the camera stays (the chip is not drawn) | FZ | passed on FZ, 2026-11-21 |
| B43 | Pi 4B or RPI52 with the one FineCam: open VHS, take a photo, record 20 s, Settings | no camera chip, no "C changes the camera." text, the camera's own microphone records as in 0.1.1 (the lamp lights, the sound is there), Settings shows Camera = the FineCam and Sound input = Automatic | 4F or R5 | PASS (2026-11-22, the owner's run on a Pi 5 and on the 7-inch Pi 4B) |
| B44 | Pi 4B with the FineCam and the C270 both plugged in (two USB cameras on one board) | the chip shows from two cameras; each switch opens the other with its own best mode and microphone (the FineCam's CM969, the C270's own "USB Audio" card); the Photo and Video sizes set for one are not applied to the other; unplug the one that was chosen and reopen VHS: the first camera opens and the toast says the chosen one is not plugged in | 4F + 4C | PASS (2026-11-22, the owner's run on a Pi 5 and on the 7-inch Pi 4B) |

### 0.1.2 draft 2 and 3: exposure, the 8 MP photo and the focus wait (owner, FZ)

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B45 | FZ: open VHS on the back camera ("USB2.0 Camera"; C or the chip switches to it), Photo mode; look for the Exposure row; tap **+** once, wait 2 s, tap **+** again, then **-** three times; then press 0; point the camera at a window and at a dark corner in between; take a photo at **-1** and one at **+1**; switch to the front camera ("USB FHD Webcam") with C | the row "[-] Exposure Auto [+]" shows over the picture's bottom on the back camera only (not on the front one); the label reads Auto, +1, +2, +1, Auto, -1, ... and the format chip adds "EV +1" etc.; the picture follows within about 1-2 s after each tap (brighter at +, darker at -, about one stop each; at +2 in a bright scene it clips, that is fine); the buttons are at least 9 mm and the row does not hide the subject badly; tapping the label returns to Auto at once; the photos at -1 and +1 are about as dark and as bright as the preview was, and +1 is clearly brighter than -1; the UI never freezes at the slow shutters (the frame rate may drop); the front camera shows no row and its picture is unchanged; coming back to the back camera shows Auto; Tab (Video) hides the row but the EV chip stays; after quitting VHS another app (or `v4l2-ctl -d /dev/video2 -C auto_exposure`) finds auto_exposure 3 | FZ | passed on FZ, 2026-11-21 |
| B46 | FZ: back camera, Settings > Photo size: look at the list; choose **3264x2448 (8 MP)** with Photo = Light (the FZ default), take a photo; then with Photo = Instant take one; open the photo in the review and on a PC; then plug nothing else but try the same with the front camera streaming in another window if you can (to starve the USB bandwidth) | the list offers every MJPEG size the camera lists (3264x2448 (8 MP), 2592x1944 (5 MP), 2048x1536 (3 MP), 1920x1080, 1600x1200 ...), the front camera its own; the photo file is 3264x2448, its EXIF has the size, and with an exposure stop set it is as bright as the preview; Light: the preview stays 1280x720 and the shutter takes 1.5-3 s (the switch to 15 fps, 15 warm-up frames), then the preview is back and the stop is still on; Instant: the preview runs at 3264x2448 15 fps (heavy but alive); if the camera refuses the size (the journal shows `refused ... trying a smaller size`) the toast says "3264x2448 not available now: photo taken at 2592x1944." (or the next size), the photo is saved at that size and the preview returns, never frozen | FZ | passed on FZ, 2026-11-21 |
| B47 | A camera with continuous autofocus (a phone-sensor UVC camera; the FineCam is fixed-focus, so any other camera with `v4l2-ctl --list-ctrls` showing `focus_automatic_continuous`): Photo mode, aim at something near, then at something far, and press Space at once; also hold a hand in front of the lens, take it away and press Space | the photo is sharp (not the hunting frame): the journal line `[vhs] photo: ... frame N taken ... ms after the press, focus settled after M ms` (M up to about 1500; `focus still moving after the wait` only when the autofocus never settled, the photo is taken anyway); with the focus already steady (Instant) M is near 0; on the FineCam and the FZ's two cameras (fixed focus) the line has no focus text and there is no wait; there is no focus control in the UI | any AF camera | not run |
| B48 | FZ: back camera in a dim room, Photo mode; leave Auto with **+** once, then again; watch the picture's smoothness (move your hand in front of the lens) and `v4l2-ctl -d /dev/video2 -C exposure_time_absolute,gain,auto_exposure` while it runs; take a photo at +2; compare it with the preview; then **-** to Auto | the preview stays smooth (about 15 frames a second, never the 2-5 of a 200-400 ms shutter), its shutter never over 660 and the gain goes above 64 (the journal: `exposure: luma L of T at 660 gain G ...; photo shutter V (gain calibrated)`); it gets brighter with each + but may stay dimmer than the photo will be at +2 (`at the end of the shutter cap and the gain`); the photo takes 1-2 s longer than at Auto, its brightness is about the target (a little darker than the target is the known limit), `exposure_time_absolute` shows the long value only around the shot and 660 or less again after it; at Auto the gain is back to its own value (64) and auto_exposure 3 | FZ | passed on FZ, 2026-11-21 |

### 0.2.0 (P2a): H.264 recording and the Format page (owner, a Pi 4B with the camera plugged in)

The hardware encoder cannot run on the PC: nothing below has run on a board yet. A Pi 4B (4F: the FineCam, 800x480) uses
the VideoCore encoder at 720p, 4 Mbit/s; the file is a fragmented MP4 (`scene_NNN_<date>.mp4`), the old scenes stay MKV.
On a PC play the result with mpv or VLC and read the frames with `ffprobe`. The camera mode follows from the format: H.264
720p streams the camera's MJPEG 1280x720 and VHS decodes it; the Zero 2 W's 640x480 streams YUYV and VHS never decodes.

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B13 | (first run 2026-12-03 on a Pi 4B: FAIL, the MP4 had no SPS and PPS; the fix is in the next draft: repeat it, and read `encoder: h264_v4l2m2m: SPS and PPS ...` in the journal) Settings: look at the Format row (a new install: **H.264 720p**; a user of 0.1.3: **MJPEG 720p** and the hint row **Smaller files available**). Record 1 minute with the default, clap at the start | plays in VHS and on a PC; the clap in sync (video and sound within about a frame); the chip beside the timer says **H.264 720p**; the file is `.mp4` and about 30 MB (1.8 GB per hour at the set 4 Mbit/s, a still room less) | 4F; then R5 (x264 1080p) and Z8 (640x480) | not run |
| B14 | Record 30 minutes in the default format, a clap at the start and another at the end; note the temperature (`vcgencmd measure_temp`) before and after | no "falling behind" question; no `the camera delivers N fps` line; the claps in sync at both ends; no throttling (`vcgencmd get_throttled` 0x0 or the idle value); the file about 0.9 GB (Pi 4B), plays to the end | 4F (hardware), R5 (x264), Z8 (MJPEG copy for 30 min as the plan says) | not run |
| B15 | Owner's word only: pull the power during a recording (not during a 4 minute test: let it run 2 minutes first). Boot, start VHS | the log has `repair: scene_NNN...mp4: N fragment(s), N bytes cut off the end` then `repaired`; the scene is in Scenes (marked "repaired") and plays to within about 5 s of the cut | 4F | not run |
| B16 | Settings > Format on a board that shows more than the OK rows: Pi 3A+ (1080p Borderline) or Zero 2 W (720p Borderline, 1080p Too slow). Tap the Too slow row; tap the Borderline row | the Too slow row (dim circle, the line "Too slow for this board", the word **Too slow**) cannot be chosen: the page stays and the format is unchanged; the Borderline row shows "May drop frames on this board" and can be chosen (one tap sets it and goes back; Enter does the same). Every row you can choose has a white action dot at the right edge, the Too slow row none. A Pi 4B shows neither: only OK rows, one row per codec and size (no Hardware or Software word) | PP, Z8 (4F: only the OK rows) | not run |

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B52 | A board that has VHS 0.1.3's settings file (upgrade in place): open VHS, Settings | the Format row says **MJPEG 720p** (their size), no Default mark on it; the first row is **Smaller files available** (value H.264) with a chevron; tap it twice: the Format page opens with the default on top; Esc and Esc: the hint row is gone and stays gone after a restart; the next recording is still MJPEG (`.mkv`) | any board with an old file | not run |
| B53 | Pick the Borderline format (Z8: H.264 720p, PP: 1080p) and record 5 minutes of a busy scene (move the camera). If **Recording is falling behind** comes up: Cancel (Enter alone cancels) and keep going; if it comes back about a minute later, press **Switch** | the scene keeps recording behind the dialog; Cancel changes nothing and the format chip stays; Switch ends the scene (it plays) and a new one starts in MJPEG, chip **MJPEG 720p**, with the notice **Fell behind: new scene now in full quality** for 5 s; the Format setting is still H.264. If it never comes up the board keeps up: say so | Z8, PP | not run |
| B54 | A touch-only board (PP): Settings > Format by touch only; the Esc button; the dialog's buttons if it shows | every row and button takes a finger (a row 7 mm high at least, the buttons 7 mm); the page scrolls where the rows do not fit; nothing is cut (the longest name **Full quality (MJPEG) 1080p** is whole or a little smaller, never cut with dots) | PP | not run |

### 0.3.0 (P2b): full-screen playback (owner, a Pi 4B first; the touch steps by hand)

Nothing below has run on a board yet; the PC ran the unit tests and the headless scenes `fullscreen*` (a fake camera, a fake sound
output). A Pi 4B (4F: 800x480, ALSA or PipeWire) with one MJPEG scene (MKV) and one H.264 scene (MP4) of 2 minutes or more, with a
clap and a voice in them, recorded by 0.2.0 or this build. Full screen is entered from the windowed player by **F**, the **Full
screen** button or a **double tap on the picture**; **Esc** or **Close** (the cross) or **Window** or **F** go back to the windowed
player; a second Esc goes to Scenes. The overlay shows on any tap or key, hides after 3 s while playing, stays while paused.
Read `[vhs] playback:` lines in the journal (`full screen WxH`, `picture box`, one stats line a second: shown, not shown, dropped
late, decode ms, the clock's mode and rate).

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B18 | Scenes > the MJPEG scene: play it, press **F**. Do not touch anything for 4 s; tap the picture; press Space; press Esc; press **F**, then **Esc** twice. Then the H.264 scene: the same | the picture fills the screen (800x480: 800x450 with a thin black bar above and below), nothing else is drawn when the overlay is hidden; the overlay shows on the tap and hides 3 s after; paused it stays; **Esc leaves to the windowed player (its header and Esc are back, the picture goes on from the same place)**, the second Esc goes to Scenes; the sound never stops or jumps at any of these; `[vhs] playback: full screen 800x480` then `windowed again` in the journal | 4F, R5, PP, Z8 | not run |
| B55 | Full screen on a 2 minute scene, playing: **scrub test, 30 s**: drag the knob of the seek bar from the start to the end and back several times for 30 s, then tap three places on the bar; then Left / Right and Shift+Left / Shift+Right | the picture follows the finger only as the knob moves (no seek until the finger lifts: one seek per drag or tap); no crash, no stuck overlay, no picture of the wrong size; the position after each tap is where the finger was; no "frames late" notice after the last seek; the sound is at the picture's place after every seek | 4F, PP | not run |
| B56 | (first run 2026-12-03, seveninch: all passed but an MJPEG scene paused or ended in the windowed player and then F kept the windowed picture; fixed, repeat it: pause, F; play to the end, F; Shift+Right past the end, F; also Esc back in each case) Play an MJPEG scene full screen for 2 minutes with the output you use (the jack, a USB card, a Bluetooth headset); every 20 s enter and leave full screen (F, then Esc) and once with the Full screen button and Close; pause in full screen and leave, play in windowed and enter | the sound goes on without a gap or a repeat at every switch; the picture's position is the sound's (clap in sync before and after); the output name under the level is the output you use; the level shows the same % in both forms; a paused movie shows its frame again at the new size at once; **no `dropped late` jump** in the stats line at a switch (a few frames at most) | 4F, PP | not run |
| B57 | **The hold-Esc watchdog is unchanged**: in full screen with the overlay hidden, hold Esc for 3 s; then in the windowed player; then with a short Esc in between | a short Esc leaves full screen (the windowed player); holding Esc 3 s ends VHS in both forms (the launcher's watchdog, nothing of VHS's); the screen returns to the launcher | 4F | not run |
| B58 | Touch only (no keyboard): the windowed player: tap the picture once (nothing), **double-tap** it (full screen); the overlay's buttons: -5 s, Pause, +5 s, "-", "+", the seek bar by a tap and by a drag, Window, Close (the cross at the top right: the tap area reaches 7 mm, the drawn button is the header's height); tap the picture while it is hidden (the overlay comes, no button runs) | every control takes a finger; a tap while the overlay is hidden only shows it; the cross and Window both go back to the windowed player; the double tap does not leave full screen; nothing is cut or overlapped at 800x480 | 4F, PP | not run |
| B59 | In full screen with the overlay hidden, press the launcher's volume keys (the keyboard's, or the volume strip of Quick controls if the board has it) | the overlay appears at once (a key), and the level reads the launcher's % for 2 s (from `status.state`, up to a second late), then the output's again; VHS does not change the volume itself on those keys | 4F, R5 | not run |
| B60 | Play a 720p scene full screen on the slowest boards: PP (MJPEG 720p and H.264 720p hardware or x264), Z8 (320x480: the picture is 320x180 letterboxed, the portrait upright, no turning) and watch `top` / the stats line for a minute | no frame dropped for a minute on PP; on Z8 either no drops or the notice "This board drops frames at this size." and a core share you can read in the stats line (one core of four is fine: write it down); the CPU at full screen is not more than about 1.5 times the windowed player's | PP, Z8 | not run |

### 0.4.0 (P2c and P2d): camera and microphone controls (owner; a Pi 4B with the Logitech C270, then the UGREEN FineCam)

Run on one board (a Pi 4B with a C270, "seveninch": PASS, final re-check on the board-seveninch3 build; the published package has that build's source apart from the version strings); not run on any other board or camera. The PC ran the unit tests (groups `p2c` and `p2d`) and the headless scenes (a fake camera with
fake controls, a fake sound system and a fake sound server). **First board: a Pi 4B with the Logitech C270** (it has exposure, white
balance and power line, no zoom; its microphone is the separate card "WEBCAM"), the display of the board and a keyboard. **Then the UGREEN
FineCam** (CM969: it has zoom; its microphone is on the camera; the build leaves its capture level as found). Install the package with
`sudo apt install ./vhs_0.4.0_arm64.deb`. The journal lines: `[vhs] controls:` (what the camera offers, the saved values written at
open, a write refused), `[vhs] microphone page:`, `[vhs] bluetooth:`, `[vhs] recording: ... sound ...`. Test with the camera's own Cheese or
`v4l2-ctl -d /dev/videoN --list-ctrls` open on the side to see what the camera really holds.

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B61 | C270: Settings. Look for **Camera controls** under Camera (value Default). Open it | the page "Controls" lists **Exposure, White balance, Power line** and **Reset**, no Zoom; the camera's picture is live behind nothing but the page's header (the camera stays open on these pages); `v4l2-ctl --list-ctrls` agrees about which controls exist | PP + C270 | |
| B62 | White balance: open it. Auto is on: the number and the four buttons are greyed and do nothing. Switch **Auto** off (tap, or A): -500 -100 +100 +500 and `-` `+` Up Down change the number in 100 K / 500 K steps; look at the live picture warm and cool | the picture's colour follows each step at once (within a frame or two); the range line says the camera's own range (2800 to 6500 K on a C270, perhaps); at the ends a button does nothing; **Default** (D) brings Auto back and the camera's own temperature | PP + C270 | |
| B63 | Exposure and Power line: Exposure -1 / +1 on the page, then on the live view (Photo mode) the same row says the same value; Power line: 50 Hz, 60 Hz, Off (no Auto unless the camera lists it) | the two Exposure places agree; the picture's flicker under a mains light changes with 50 / 60 Hz as the camera's firmware does | PP + C270 | |
| B64 | Leave the page, quit VHS, unplug and replug the camera (a UVC camera forgets its controls), start VHS, open the live view, Settings > Camera controls | the Settings row says **Changed**; the values are the ones you set; `v4l2-ctl --list-ctrls` shows them written at open (`[vhs] controls: saved ones written (n), refused (0)`); `~/.config/vhs/cameras.json` has an entry keyed by the camera's vendor:product (and serial, or `by-id:` without one) with only what you changed | PP + C270 | |
| B65 | **Reset** (a tap or Enter on its row) | everything of this camera goes back at once, the toast "Camera controls: Default.", no question; the row reads Default; `cameras.json` has no entry for the camera | PP + C270 | |
| B66 | FineCam: Settings > Camera controls > **Zoom**: 100 % to 400 % with +10 / +50; look at the live picture and record a scene at 150 % | the picture zooms (digital, the camera's own); the scene shows the zoom; the Zoom row is absent on the C270 | PP + FineCam | |
| B67 | Settings > **Sound input**: the page lists Camera microphone (Default) on the FineCam, the cards by name ("WEBCAM" on the C270 setup), No sound; pick one by touch and by key; a card that is unplugged and replugged is still found by its name | a choice goes back at once; the Settings row says it; a stored card that is gone falls back to the Default with "Sound input X is not here: using Default." | PP + C270, FineCam | |
| B68 | Settings > **Microphone** with a USB card chosen: the meter at the top moves with your voice and a clap (Cassette's 15 bars; TARGET -18 to -6 dBFS; PEAK on a loud clap); **Input level** with `-` / `+` and Left / Right; **Soft gain** 0 to +24 dB; **Mic mute**, **Low cut 80 Hz**, **Limiter** | the meter responds at once; the bars rise with Soft gain and the Input level (if the card has one, else the row says "Not applicable"); Mic mute darkens the meter; the PEAK lamp lights on a clap; leaving the page closes the microphone (the Sound on lamp of other apps; `fuser /dev/snd/*`) | PP + C270 + WEBCAM | |
| B69 | Record 30 s with a voice, a clap and a tone, Soft gain +12 dB, Low cut and Limiter on; play it in VHS and on a PC | the voice is louder, the low rumble is gone, the loud clap does not clip; the A/V sync is as in B13 | PP + C270 | |
| B70 | While recording: watch the meter on the picture's bottom strip and the Sound on lamp; press **M**; tap the lamp or the strip; press **M** again; stop | M and the tap mute and unmute; the tag reads **Mic muted**, the meter is dark, the note says "Microphone muted"; the file has silence of the right length (no gap, the video and sound stay in step); a scene started while muted shows the tag at once | PP + C270 | |
| B71 | Choose a USB card that gives only silence (a muted headset, the input unplugged at its jack) and record 5 s | "No sound from <the card's name>." once after 3 s; with Mic muted on, no notice however long | PP | |
| B72 | A Bluetooth headset paired and connected (PipeWire or PulseAudio on the board, the launcher's Bluetooth settings): Settings > Sound input | the headset is listed with "Bluetooth headset - speech quality" and 16 kHz (8 kHz on a narrow-band one); a paired one that is off is dimmed with "The headset microphone is off" and does nothing; the note "Bluetooth headsets record speech quality (16 kHz)" and the call-mode line show under the list | PP + a headset | |
| B73 | Choose the headset; Settings > Microphone; then record 30 s and speak | the page's meter moves with your voice; Input level says "Not applicable"; the recording starts within about a second of REC (the call mode switches in about 0.7 s); the file has your voice at 16 kHz mono (`ffprobe`); leaving the page or stopping returns the headset to music mode within a few seconds; the headset turned off during a scene ends the sound (video goes on) with a line in the journal | PP + a headset | |
| B74 | Touch only: Controls (rows, the edit page's buttons, the Auto row, Default), Power line, Sound input, Microphone (the minus and plus buttons, the switches), the mute on the recording screen | every target is easy to hit; nothing needs a drag; no label is cut at the board's screen | PP, the 7-inch Pi 4B, the Zero 2 W | |
| B75 | Retest of the seveninch run, 2026-12-04 (fix I1): Settings > Microphone on a card with 16 raw steps (the seveninch's USB card, the card's Capture Volume 0..16 on the C270 setup): press **-** from the top down to 0 and **+** from 0 to the top, by touch and by Left / Right | every press moves the level by at least one raw step in the pressed direction (6 or 7 % a press on a 16-step card), never stuck at 90 % or near 60 %, 100 % and 0 % are both reached, then a press at the end does nothing; `amixer -c N cget name='Mic Capture Volume'` agrees with the % shown | PP + C270 | |
| B76 | Retest (fix 2): a card that tells nothing about itself (the C270's microphone: no name, no by-id, no vid:pid in the descriptor): set its Input level, then `cat ~/.config/vhs/settings.json` | `mic_levels` has a key like `\|\|#<card id>` (never the bare `\|\|`), written for that card only; a second nameless card keeps its own level | PP + C270 | |
| B77 | Retest (fix 3): C270, Settings > Camera controls > White balance | the range line reads **2300 to 6500 K** (not 0 to 10000 K); Auto off then +500 up and -500 down stop at 6500 and 2300; a camera whose own range is smaller keeps its own ends (an FZ-M1 camera, a camera with 2800 to 6500 K); a value the camera held outside the range (set with `v4l2-ctl -c white_balance_temperature=9000`) shows as 6500 K on open | PP + C270 | |
| B78 | Retest (fix 4): note `v4l2-ctl -d <camera> --list-ctrls` (white_balance_automatic, white_balance_temperature, power_line_frequency), open Camera controls, switch White balance Auto off, set 3000 K, Power line to the other value; quit VHS (Esc to the launcher, or the hold), list the controls again; also open Settings (the camera is released) and close it | after quit the camera holds what it held before VHS (`white_balance_automatic=1`, the same power line); after the Settings round trip too; hiding the app with the camera kept open changes nothing; `[vhs] controls: given back as found` is in the journal | PP + C270 | |
| B79 | Retest (fix 5, not changed): Exposure -2 / +2 steps on the C270 and count the exposure writes (`[vhs] exposure` lines in the journal) | still a few writes per step (the feedback loop, up to 6); the picture settles; reported as not fixed | PP + C270 | |
| B80 | One text size per kind of row (owner ruling of 2026-12-04, before the 0.4.0 publish): walk Settings, Camera controls, Power line, Format, Sound input, Microphone and a control's edit page; on the deck (640x480) and, when at hand, a 480x320 or 320x480 board. The journal line `[vhs] list text: label L, value V, section S, badge B, small C px` gives the sizes | the labels of every list row look the same size on every page (Settings, Controls, Format names, Sound input names, Microphone rows), the grey values and lines one step smaller, the section heads smaller still, the Default mark and the OK / Borderline badge no smaller than the grey lines; nothing under 14 px; a long name wraps onto a second line (the row grows) instead of ending in dots; "Camera controls" is whole in Settings; the Format list scrolls by row (two or three in view at 640x480) and Enter / a tap still picks; the edit page's range line is not tiny | PP + any small board | |
| B81 | Opening writes nothing (fix of 2026-12-04): a camera whose white balance was left manual at a value outside 2300 to 6500 K (set it with `v4l2-ctl -d <camera> -c white_balance_automatic=0,white_balance_temperature=9000` before the start) and an exposure saved earlier; `md5sum ~/.config/vhs/cameras.json`, start VHS, wait for the picture and the exposure to settle, `md5sum` again, then quit | the two sums are the same and the file has no `wb_auto` line the user did not set; Settings > Camera controls > White balance shows 6500 K (clamped) | PP + C270 | |

### 0.5.0 draft (P3a): the convert queue (owner; a Pi 4B first for the hardware encoder, then a Zero 2 W or Pi 3A+, then a Pi 5)

Draft.1 ran once on a Pi 4B (2026-12-05); every other board is untested. Record the times next to the estimates the Convert page gave. Use a 5 minute 720p MJPEG scene made by VHS (and a 1080p one for B88).

| # | Step | Pass |
|---|---|---|
| B82 | **Pi 4B (hardware encoder).** Convert the 5 minute 720p scene to Small (H.264) 720p, Background; watch `top`, the live view is not needed | the page showed no Fast; the job ran with `h264_v4l2m2m` (`[vhs] convert: ... h264_v4l2m2m`); "Converting N %" and the ETA came within about 25 % of the real time; the result plays in VHS and on a PC with the sound; the original is kept; the result is a "Converted" row named `..-h264.mp4` |
| B83 | Pi 4B: the same with 1080p (a 1080p scene) | the hardware encoder takes the scaled picture; the result is 1920x1080; the time is near 0.7 min per minute (measured 0.67 on a Pi 4B) |
| B84 | Replace original (any board): choose it, press Convert | one question "Delete the original scene?" with Cancel focused; Cancel keeps the page; Delete queues; after the result is done the original is gone, the toast says so; a locked scene has the choice dimmed |
| B85 | Reboot or power-pull during a running job; start VHS again | the `.part` file is gone from the folder, the job is back as "Paused - VHS was closed. Goes on now." and runs from zero; `queue.json` is intact |
| B86 | Start a recording while a job runs, stop it after 20 s | the job stops at once with the toast "Conversions paused while recording."; "Converting" goes on about 10 s after the stop with "Conversions go on."; the recording's frame rate was not hurt by the job |
| B87 | Heat: a long job on a Zero 2 W in a warm case (or lower the limit with a test build) | above 75 C the row says "Paused - too warm (N C). Goes on under 65 C." with no toast; it goes on under 65 C |
| B88 | **Zero 2 W and Pi 3A+ (x264 ultrafast).** Convert 5 minutes of 720p to 720p, Background, then Fast on mains power; then 1080p to 720p | the real times against the page's (the P3 probe: plan 5.2 and 16.2 C3 say the hardware encoder is twice as fast: note it); Fast is about twice as fast; the live view stays usable while a Background job runs (note the frame rate) |
| B89 | Fast on battery (a battery board) and "Only while charging" | Fast is dimmed with "Needs mains power"; with the Settings row On and on battery the job waits "on battery. Starts when charging." and starts when the charger is plugged |
| B90 | Disk: fill the card until less than the estimate plus 500 MB is free; open Convert | Convert is dimmed with "<free> free, <need> needed."; a job that meets a full disk stops, deletes its `.part`, toasts "Disk almost full: conversions wait." |
| B91 | **Pi 5 class.** Convert the 1080p scene to Smaller (H.265) 1080p and Smaller (AV1) 720p | both rows are offered only when FFmpeg has the encoders; the results play in VHS (and note which other players play them); the sizes against the estimates |
| B92 | Cancel: a waiting job, then a running one (Queue > a job > Cancel conversion) | the waiting one goes at once; the running one asks "Cancel this conversion?" (Enter keeps it); Y deletes the unfinished file; the queue empties and the page goes back to Scenes |
| B93 | A multitasking launcher: start a job, press Super (VHS hides), wait for it to finish | the job keeps running while hidden; the launcher's toast "Trip converted: N MB." shows when you come back |
| B94 | Touch only: the sheet's Convert, the targets, the chips, Convert; the pinned row, a job, its sheet, Pause all | every control answers a finger; nothing needs a key |
| B95 | A 3 hour scene on a Zero 2 W: open Convert | the time is amber over an hour, red over four hours (the message in red) with the PC line, Convert still works; run the line on a PC and compare the result |
| B96 | **Draft.2, Pi 4B.** Convert the 5 minute 720p scene to 720p, then a 20 s one and a 1080p one | the picker says about 2 min (5 min scene, real 109 s), under 1 min (20 s, real 9 s) and about 42 s for a 1 minute 1080p scene (real 40 s); the running line counts down finely under 5 minutes ("about 1 min 40 s left") and its first value is within about 25 % |
| B97 | **Draft.2.** With a job running (or waiting) go to the live view and press Esc, on a multitasking launcher | the question "A conversion is running." / "Keep it going in the background?" with Keep going focused; Enter (or Esc, or a tap) hides VHS to the home grid, the job goes on and its toast comes (see B93); Esc again, Right, Enter (Stop) quits VHS, the job is back "VHS was closed" at the next start |
| B98 | **Draft.2.** The same on a board without multitasking (480x320 or 320x480) | "Leaving VHS pauses the conversion." with Stay focused; Esc or Enter stays; Leave quits and the job restarts at the next start; with no job, or only paused jobs, Esc quits at once |

### 0.6.0 (P3b): time-lapse (owner; a Pi 4B with the UGREEN FineCam or the C270, by key first, then touch)

Draft.1 has run on the PC only (fake camera). Keep it short: B99, B100 and B103 are the main path. Tab twice gives Time-lapse mode.

| # | Step | Pass |
|---|---|---|
| B99 | Set up: Interval 5 s, Stop after 10 min. Space, then leave the deck alone for 10 minutes | the line counts frames and "Next shot in N s"; after 10 min the run ends by itself with "Time-lapse saved": 120 frames, a movie of 4 s; Play plays it (a smooth 4 s, the camera's colours); Scenes shows "TIME-LAPSE - 120 frames"; the folder `~/VHS/scene_NNN_.../` is gone; the journal says `"frames": 120` |
| B100 | Interval 30 s, by hand; watch for 2 minutes, then Space | after each picture the picture dims under "Camera asleep / Wakes 1.5 s before the shot", the camera's LED (if any) goes off; it wakes about 1.5 s before each shot and every shot is taken (frames go up by one every 30 s); `[vhs] time-lapse: the camera wakes` lines; Space makes the movie |
| B101 | Interval 1 s, by hand; after 30 s kill VHS (`pkill -9 vhs`, or pull the power); start VHS again | the toast "The last time-lapse was saved from its pictures."; the movie in Scenes has the frames that were on disk; the pictures' folder is gone |
| B102 | Disk guard: fill the card to about 600 MB free; Stop after 1000 frames; Space | the red toast "Not enough space for this time-lapse: it needs about 240 MB. ..." (1000 frames at 1280x720, 120 KB a frame estimated; 320 MB at 1280x960) and nothing starts; By hand starts with "Little space left: ..." and stops itself with the red "Disk almost full: time-lapse stopped and saved." before the floor |
| B103 | A run at 2 s: press **Shot now** three times between shots, then R | each tap adds a frame at once (the count goes up), the scheduled shots keep their pace; R ends the run and the movie has every frame |
| B104 | A run at 5 s: press Super (VHS hidden) on a multitasking launcher, or unplug the camera in a second run | the run ends at once and its movie is made (VHS shown again: "Time-lapse saved"); unplugged: "Camera unplugged." and the movie of the frames taken |
| B105 | Lock exposure and colour On, Keep the single pictures On (two switches: one tap each); a 2 minute run at 5 s while you move a lamp | the light does not pump after the first frame (note whether the camera jumped to another exposure when it locked); after the run the camera's automatic exposure works again (Photo mode); the pictures' folder stays beside the movie |
| B112 | **Fix round 1.** A run at 5 s: press Esc; then Enter; then Esc, Right, Enter | the question "Stop the time-lapse and save it?" with Keep going focused; Enter (or Esc) closes it and the run goes on (frames keep coming); Stop and save ends the run and VHS quits; at the next start the movie is in Scenes with every frame |

### 0.6.0 (P3c): the other camera controls (owner; a Pi 4B, the C270 and the UGREEN FineCam in turn, by key first, then touch)

PC only so far (fake camera). The two cameras differ: compare the list with `v4l2-ctl -d /dev/videoN -l` first (run it while VHS is
closed) and note what each shows. Expected: the **C270** adds Brightness, Contrast, Saturation, Sharpness, Gain and Backlight
(backlight compensation; no focus, no zoom); the **FineCam** adds Focus (with Auto) and whatever else its firmware lists (zoom stays in its own
row). B106 and B107 are the main path.

| # | Step | Pass |
|---|---|---|
| B106 | Each camera: Settings > Camera controls; walk the list down to Reset and back | Exposure, White balance, Zoom (FineCam), the others, Power line, Reset; every control `v4l2-ctl -l` lists that is not inactive-only or read-only has a row with a plain name; no row for a control the camera lacks; the list scrolls; `[vhs] controls: more: ...` in the journal names the same controls |
| B107 | C270: Brightness: `+5` three times, Right, Up, Default; then Contrast up 25 and Esc twice; quit VHS, replug the camera, start VHS and open the list | the picture brightens with each press and comes back at Default ("camera default 128" or the camera's own); after the replug Contrast still shows your value and the picture shows it; `cameras.json` has `"extra": {"contrast": ...}` and no brightness |
| B108 | FineCam: Focus: the page opens with Auto on and the number greyed; tap Auto off, step `+` until a near object is sharp; Esc; aim the camera at a far object | the focus moves with each step and stays put (no hunting) while Auto is off; Auto on again: the camera refocuses by itself; the row says Auto |
| B109 | Exposure `+1` in Photo mode, then Settings > Camera controls > Gain | Gain is greyed (dimmed row, does nothing) while the stop is on; back to Auto in Photo mode, Gain opens and steps; a gain you set comes back after a stop is cleared (`v4l2-ctl -C gain`) |
| B110 | A choice and a switch, where the camera has them (FineCam firmwares may list a colour effect or a mirror; skip if none): pick another entry; flip the switch | one tap on the entry sets it and goes back, the picture changes; a tap on the switch row flips it at once |
| B111 | Reset, then quit VHS | every control back to the camera default (`v4l2-ctl -l` values = default), the Settings row says Default; after quit the camera has the values it had when VHS opened it |

### 0.9.0: the network camera (owner; seveninch and the XIAO ESP32S3 Sense; about 90 minutes)

**Result (2026-12-16 and 2026-12-17, seveninch with the owner's camera, run by the Controller without the owner by the camera; the
test packages 0.9.0~net1, ~net2 and ~net3): PASS** for B132 (check_cam 34 of 34; about 19.6 fps at XGA, 16.5 at HD), B133 (the
pairing window opened by the console's `pair`, not by the BOOT button), B134, B135,
B137 (plays; the sync not checked: no clap), B140 to B142 (B142: the camera woke in about 0.65 s, so the 4 s lead stays), B143 by key,
B144 to B146 (B146: no disconnect in 30 min, the camera at 65.3 C at most, VHS's memory flat) and B150 (the RTL8192EU stick is
driven by `rtl8xxxu`). The defects found on ~net1 and ~net2 were fixed and retested on ~net3 (CHANGELOG 0.9.0, "Fixed after the
board tests"). **Still open (the owner's):** the clap sync of B136, B137 and B139 and the calibration B138 (`kNetVideoBiasUs` stays
0), B143 by touch, B148, B149, B151 and B152 (the routerless set-up), and B153 (added after the run). B147 is not applicable. Plan: report 066 of the launcher repo, sections 9.3 and 9.4, updated here to the build of branch `vhs-net`
(V1 to V8). PC coverage: unit groups `net`, `netfake`, `netcam`, `netstore`, `netfind`, `netpair`, `netaudio`, `nethold`, `netui`
and the `netcam-*` scenes (docs/DEVELOPMENT.md). Every network text below is from the build (`src/core/app/net_view.cpp`,
`src/ui/vhs_app_net.cpp`); note any word on screen that differs.

**Hardware.** seveninch (Pi 4B, 800x480 DSI, touch) with the VHS draft package; the owner's **XIAO ESP32S3 Sense (OV3660)** with
`vhs-netcam` 0.1.0, **its U.FL antenna and the heat sink fitted**; a USB-C data cable; a USB charger or power bank to place the
camera; the home **2.4 GHz** Wi-Fi without client isolation. For B149 the C270 (or the FineCam) on seveninch; for B139 a USB sound
card or a headset; for B145 a PC browser; for B150 to B152 the USB Wi-Fi stick 2357:0109 (TP-Link TL-WN823N v2/v3, RTL8192EU, driver
`rtl8xxxu`) on seveninch; optional: a LiPo cell (B148).

**The camera-side steps the owner does by hand (before B132):**

1. Flash `vhs-netcam` 0.1.0 from the PC (`pio run -t upload --upload-port COMx` in the firmware repository; if it does not connect:
   hold B, tap R, release B). An agent can run the upload once the board is plugged in.
2. Open the console (`pio device monitor -p COMx`, or the deck's Serial Console app) and type **`wifi add`**: the network name and the
   password, typed by the owner, never shown, never in a chat, file or report. Wait for `NC wifi state=connected ip=...`.
3. `name Garden cam` (or any name), `info` for the address. Unplug from the PC and power the camera from the charger near seveninch.
4. For B132 only: a token file for the firmware's tools. Either `token show` on the console and the owner writes it to a file on the
   PC himself (`%USERPROFILE%\vhs-cam.token`, never in a repository), or let VHS pair first (B133) and copy the token from
   `~/.config/vhs/network-cameras.json` on seveninch to a file without printing it.

**Order.** The set-up above; B150 (read-only, any time); B132; B133 (pairing); B134 to B137; **B138 (calibration)**, then B136 and B137
again if the constant changed; B139 to B141, B143 to B146, B148, B149, B153; **B142 (calibration)**; B151 and B152 last (they change the
deck's and the camera's network set-up). B147 is not applicable (below).

**What an agent can do (deck-verifier) and what only the owner can:**

| Owner, by hand | Agent |
|---|---|
| Plug the camera into the PC (and seveninch for B150 to B152); fit antenna and heat sink | Build and install the VHS draft on seveninch; read the journal (`[vhs] network camera`, `[vhs] netcam`, `[vhs] netmic`, `[vhs] recording:` lines) |
| Type every Wi-Fi password and the camera network's passphrase himself (`wifi add`, `nmcli` on seveninch) | The firmware upload from the PC once plugged in; `tools/check_cam.py` and `tools/av_client.py` (firmware repository) with a token file |
| Hold BOOT for pairing; claps, walking out of range, unplugging the camera's power, watching the LED; touch on the deck | `ffprobe` of the recordings for the picture-sound offsets; screenshots; `stat` of `network-cameras.json`; the token grep of the journal (count only) |
| `sudo apt install firmware-realtek` if B150 finds the firmware missing; the `nmcli` profile of B151 | B150 (read-only commands); the route checks of B151 |

| # | Step | Pass |
|---|---|---|
| B132 | **The camera alone, from the PC.** In the firmware repository: `python tools/check_cam.py --host <address> --token-file <file> --mdns`; then `python tools/av_client.py --host <address> --token-file <file> --secs 30 --size XGA` and the same with `--size HD` (and `--q 10`, `--q 15` if time allows) | `check_cam.py` passes every check (401 without the token, then 429; `/info` lists OV3660 and the sizes; `/pair` outside the window 403; snapshot, `/stream`, `/av` HELLO first, a second stream 409; the mDNS answer) and exits 0. `av_client.py` exits 0: about 18-19 fps at XGA, 16-17 at HD (firmware README, F1 measurements), Mbit/s, no sequence gaps, the sound continuous, CLOCK every second, times rising. Keep the JSON summaries for the docs |
| B133 | **Add and pair in VHS.** Settings > Camera > **Add network camera** (the last row); wait for the found list; tap the camera (**New**). On the Pairing page hold BOOT 3 s. Type a name in **Paired.**, Save. Then on seveninch: `stat -c %a ~/.config/vhs/network-cameras.json`; the agent greps the journal for the stored token and prints only the count | The camera is found by mDNS ("FOUND ON THIS NETWORK", the model "XIAO ESP32S3", tag New); else **Enter an address** works with its address. The Pairing page shows the 60 s ring, "Hold the BOOT button on <name> for 3 seconds." / "It is the small button next to the USB socket."; the camera's LED blinks fast while the window is open; **Paired.** with the Name field; back on the Camera page the camera is a row with **Wi-Fi**, the bars and a chevron. `stat` prints `600`; the grep count is 0. Journal: `[vhs] network camera: paired net:<id> (new)`. Also once: let the countdown run out without BOOT: "The button was not pressed in time." with **Try again** |
| B134 | **Live view.** Tap the camera's row (it is used; Settings stays open: Esc goes back to the picture); live view for 1 min each at Format MJPEG 720p, H.264 720p and a Photo size of 1600x1200 (Photo mode, Instant) | "Connecting to <name>..." then the picture; the chip shows the bars and the name; the picture smooth; the stats line's fps close to B132's; latency by eye (film a phone stopwatch next to the screen): about 150-300 ms expected |
| B135 | **Photos**, Settings > Photo Instant, then Light | Each photo in Scenes; Light gives the Photo size (2048x1536 at most) with EXIF Make "Seeed Studio" and Model "XIAO ESP32S3 Sense OV3660"; the preview is back within 3 s |
| B136 | **2 min MJPEG copy 720p** with Sound input Default (the first row "<name> microphone", 16 kHz); clap close to the camera at 0:05 and at 1:55 | Plays in VHS and on a PC; the clap in sync at both ends within 40 ms (`ffprobe -show_frames` frame and sound times, or by eye frame by frame); the Scenes row normal |
| B137 | **2 min H.264 720p** (seveninch's hardware encoder), the same claps | Plays; the same sync |
| B138 | **Calibration: the picture-sound offset** (`kNetVideoBiasUs`, plan 066 4.4). Film a clap close to the camera, read the offset in the file (the white of the hands against the sound onset), set it with `VHS_NET_VIDEO_BIAS_US=<us>` in VHS's environment (positive: the picture earlier), record again; repeat | The offset is under 20 ms after calibration; the journal shows `[vhs] network cameras: picture times moved N us earlier (VHS_NET_VIDEO_BIAS_US)`. **Write down the value**: it becomes `kNetVideoBiasUs` in `net_camera.hpp` (a code change after this test) |
| B139 | The network camera's picture with seveninch's USB sound card (or a headset) as Sound input; 1 min with a clap | Sync within 40 ms |
| B140 | (a) Recording: carry the camera out of range (or switch the router's 2.4 GHz off) for 5 s, then back. (b) Recording: unplug the camera's power for 5 s and plug it back. (c) Recording: keep it away 15 s | (a) The REC tag turns amber: "REC 00:01:23 - Waiting for <name>", the picture dimmed, "Recording. The scene keeps going; the gap is silent.", no beep; back: the toast "<name> is back."; the scene goes on with silence of the right length; the clap after the gap in sync. Journal: `[vhs] recording: <name> is back after N ms: the scene goes on`. (b) "<name> restarted. The scene is saved."; the file plays. (c) after 10 s "<name> was away for 10 seconds. The scene is saved."; the file plays |
| B141 | Settings > **Camera controls** with the network camera: each row; the Exposure stops; Mirror and the vertical flip | Each change shows in the picture; values kept after quitting and reopening VHS (stored per camera, `cameras.json` under `net:<id>`) |
| B142 | **Calibration: the time-lapse wake lead** (`kTlWakeEarlyNetMs`, 4 s). Time-lapse at 30 s, 5 shots; then at 1 s, 20 shots. Read the journal's `time-lapse: the camera wakes, the next shot in N ms` and the first frame after each wake | Sleep and wake between the 30 s shots (the camera's LED off between them); every shot in the movie; **write down the time from the wake to the first frame**: the lead must exceed it with margin (else change `kTlWakeEarlyNetMs`, a code change after this test). At 1 s the camera keeps streaming |
| B143 | Edit a network scene across the gap of B140 (a); Merge two network scenes | As for USB scenes (B122, B127): the pieces play, the merge plays across the join |
| B144 | Settings > **Microphone** with the network camera | The meter moves (the camera's sound alone while the page shows: `[vhs] netmic ...: sound only, streaming`); Soft gain, Low cut and Mic mute act |
| B145 | **Plain viewer:** `http://<address>/stream?t=<token>` in a PC browser while VHS is closed (the owner types the token); then open VHS; then close the browser tab | The browser shows the stream; VHS shows "<name> is in use by another device." / "VHS connects when the other viewer closes."; after the tab closes VHS shows the picture. Afterwards clear the URL from the browser history |
| B146 | 30 min stream at 720p (the owner by the camera) | The camera's page shows the temperature; no disconnect; at 65 C the firmware halves the rate (frame rate drops, no error), at 70 C the picture pauses (sound goes on); note the highest temperature |
| B147 | **Not applicable in 0.9.0:** plan 066's OTA step; firmware 0.1.0 has no update endpoint (flash over USB) | - |
| B148 | (Optional) the camera on a LiPo cell for a recording | It runs; note the time |
| B149 | VHS with the C270 (or FineCam) also plugged in | Both in Settings > Camera (USB row with "USB <port>", the network row with its state); **C** and the chip switch between them; each keeps its own controls and sizes |
| B150 | **Dongle check (seveninch, read-only):** `lsusb \| grep 2357:0109`; `lsusb -t` (Driver=rtl8xxxu); `dmesg \| grep -i -E 'rtl8xxxu\|8192eu'`; `ls /lib/firmware/rtlwifi/rtl8192eu_nic.bin*`; `dpkg -S rtl8192eu_nic.bin`; `uname -r`; `iw dev`; `iw phy <phyN> info`; `nmcli device status`; `ip route` | Driver and firmware present (else the owner runs `sudo apt install firmware-realtek`), two Wi-Fi devices, wlan1 not used yet, one default route |
| B151 | **Camera network** (the routerless set-up of docs/USER-GUIDE.md, "Without a router"): on the camera's console `mode ap`, restart, `ap show`; on seveninch the two `nmcli` steps (the owner types the passphrase); then `ip route get 10.44.0.1`; `ping -c3 10.44.0.1`; `curl -s -o /dev/null -w '%{http_code}' http://10.44.0.1/info` (401 without the token); `ping -c3 1.1.1.1`. In VHS: the saved camera's row, or Enter an address `10.44.0.1` and pair; record 2 min with a clap | The route to 10.44.0.1 goes through wlan1, the default route is unchanged and the internet works through wlan0 or Ethernet; the row says **Camera network**; VHS records with sound in sync; note which adapter the launcher's Wi-Fi indicator shows. **Until this passes, the USER-GUIDE's routerless steps are untested** |
| B152 | **Auto-fallback:** `mode wifi` on the console; switch the home 2.4 GHz off (or carry the camera out of range) and restart the camera | After 30 s the camera's own network comes up; seveninch's wlan1 joins it by itself; VHS finds the camera at its own network's address (the row changes to Camera network) |
| B153 | **Chip with the camera alone** (owner ruling 2026-12-17). Only the network camera (no USB camera plugged in): live view; tap the chip; Esc; tap the chip again and tap the camera's row. Then plug in the C270 and unplug it again | The chip (bars and name) shows with the network camera alone; a tap opens the Camera page (the camera, "Add network camera" last); Esc and the row both come back to the live view with the picture; journal `[vhs] camera: pick list opened from the chip (a lone network camera)`. With the C270 too the chip switches cameras (B149); with the C270 alone after the network camera is forgotten or off, no chip (B43) |
| B154 | **0.9.1: the toast after a USB fallback** (the routerless board test, e10). The network camera remembered, the C270 plugged in: switch the camera off (or keep the deck off its network) and start VHS; wait for the toast; switch the camera on, wait until Settings > Camera shows its row reachable (Wi-Fi or Camera network); tap that row | At the start "<name> is not reachable: using C270 HD WEBCAM." once, with the C270's picture; after the pick the network camera's picture and **no** "not reachable" toast (journal: `camera: switch to <name>`, no `is not plugged in, using` line after it). Pick the C270 and the network camera again: no toast either |
| B155 | **0.9.1: the camera network display.** The camera on its own network (B151's set-up): live view; Settings > Sound input; Settings > Format; record 2 min | The chip shows the camera's name with **no bars**; Sound input's first row says "16 kHz - link"; each Format row "About N fps over the camera network" and the note "Rates are measured with this camera and depend on the camera network."; no "Weak Wi-Fi" toast; the journal says `frames skipped (N): camera network` (no dBm) if it skips frames, never `0 dBm): weak Wi-Fi`. On the home Wi-Fi (`mode wifi`) the bars, "16 kHz - Wi-Fi", "over Wi-Fi" and "depend on the Wi-Fi." are back |

After the tests: `mode wifi` on the camera if it should go back to the home network; on seveninch keep or delete the `vhs-cam` profile
(`nmcli con delete vhs-cam`); delete any token file on the PC.

### 0.8.0~draft.1: Edit and Merge (owner; seveninch, about 30 minutes)

**Result: PASS on seveninch (the 7-inch Pi 4B, C270), 2026-12-14, with the 0.8.0~draft.1 package:** B122 to B131. Not tested
there: the clap's sound sync (B122), the refusal of a 1080p scene in merge mode (B129) and a disk that fills during a save (B131).
Observations (not failures): after Replace original the selection stays at the row's old index in the list, not on the replaced scene;
merge mode shows no lock mark on a locked scene (as designed, the box says it stays); the progress dialog reads "Checking 2 of 3" in
its check phase; new files take the next free `-cutN`.

Report 065 of the launcher repo, section 6.2; PC coverage: unit groups `edit` and `merge`, the scenes `edit-*`,
`merge-*` and `sheet-edit-merge`. Board: seveninch (Pi 4B, 800x480 DSI, touch) with the **Logitech C270** (MJPEG and its own
microphone). Preparation: record, with sound, **A** an MJPEG 720p scene of about 1 minute with a hand clap at about 0:05 and talking
after it; **B** a second MJPEG 720p scene of about 30 s, same camera and Sound input; **C** an H.264 720p scene of about 30 s (Settings >
Format > Small (H.264), the hardware encoder); **D** a time-lapse at 5 s for about 2 minutes. Lock nothing unless a step says so. Take
screenshots with the launcher's screenshot tool (or `grim` / the Controller's `shot.py`) and name them `B1xx-<what>.png`. Note any word
on screen that differs from the Pass column: every Edit and Merge text is proposed (`src/core/edit/texts.hpp`), not an owner ruling.

| # | Step | Pass | Screenshots |
|---|---|---|---|
| B122 | **MJPEG cut, 3 pieces, new files.** Scenes, select A, **T** (keyboard). Right (a frame at a time) and Shift+Right to the clap; **I** (Start); Shift+Right 10 times; Enter (Split); Shift+Right 10 times; Enter (Split); Shift+Right 10 times; **O** (End). **S**, Save as new files (focused), Enter. Then play each result | the page opens paused on the first frame with "MJPEG scene: cuts are frame-exact."; the bar shows the gold kept range and two black ticks; the readout says "3 pieces, 0:30 kept"; the pieces list (inline at 800x480) has three rows; the box says "3 new scenes, 0:30, about N MB. The original stays."; the progress dialog "Saving 1 of 3" ... with the bar and "You can leave VHS; the save goes on."; the toast "Saved 3 new scenes."; Scenes shows `<A's name>-cut1`, `-cut2`, `-cut3` (rows "scene_NNN cut1" ...) with the first selected; each is about 10 s, plays, the clap is in sync in cut1 (within a frame), the sound runs to the end; A is unchanged (same size and length). Journal: `[vhs] edit: saving ...: 3 piece(s), new, ...` | the Edit page with the three marks; the save box; the progress dialog; Scenes with the three `-cutN` rows |
| B123 | **H.264 cut at key frames.** Select C, T. Right three times; Shift+Right; I at an odd time (for example 0:03.40 by the readout); O near the end; S, Save as new files | the note "H.264 scenes are cut at key frames, about every second." (with " The picture shows the key frame a mark will use." where it fits) is on the page; Right steps a key frame at a time (about 1 s on the Pi 4B's encoder: write down the step); the Start mark and the picture jump to the key frame used; the result plays from that frame with sound in sync; `ffprobe -show_frames -select_streams v -skip_frame nokey` on C confirms the key frames about 1 s apart | the Edit page of C with the note and the Start mark |
| B124 | **Replace original.** Select the `-cut2` of B122, T; I at about 0:02, O at about 0:08; S; Down (Replace original); Enter; at the question Enter on Cancel; again Replace original, Enter, Right to the other button, Enter. Then lock `-cut3` (L) and open Edit and Save on it | the box says "The original is replaced by the edited scene."; the second ask "Replace the original?" with "Scene <name> will be replaced by the edited scene. This cannot be undone. ..." opens with Cancel focused; Cancel goes back to the box; the confirmed save gives "The original scene was replaced."; the row keeps its name, is about 6 s long, its thumbnail is the new first frame; on the locked `-cut3`, Replace original is dimmed and Up / Down does not reach it | the Replace question; the row after the replace; the box with Replace dimmed |
| B125 | **Progress: hide and Cancel.** On A (about 1 minute), I at 0:01, O at the end, S, Save as new files; at once press **Super** (or G1), wait 10 s, open VHS again. Then the same save again and press Cancel (or Esc) in the progress dialog. Then `ls -a ~/VHS` | hidden, the save goes on (the journal goes on with the save lines); back in VHS the done toast shows (or the dialog, if still running), and the new scene is there; after Cancel: no new row, Edit page back with its marks, no file named `.*.edit.*` or `.edit-commit.json` left in `ls -a ~/VHS` | the progress dialog; the Edit page after Cancel; the `ls -a` output |
| B126 | **Esc with marks.** On B, T; I at 0:02; Esc; Enter (Keep editing); Esc; Right to Leave, Enter. Then T again and Esc at once (no marks) | "Leave without saving?" / "The marks are lost." with Keep editing focused; Keep editing keeps the Start mark; Leave goes back to Scenes with B selected and B unchanged; without marks Esc goes straight back with no question | the leave question |
| B127 | **Merge two scenes, Keep originals.** Scenes, select A, **M**; tap B (it gets the badge 2); Merge in the strip (or M); Enter on Keep originals (default) | the header says Merge, only movies listed, A badge 1, B badge 2; the strip "2 scenes - <sum> - <size>"; the box "Merge 2 scenes", "New scene: scene_NNN", "Length <sum>, about N MB.", "Keep originals" with "Both scenes stay. (default)"; the progress "Merging 1 of 2" ...; the toast "Merged 2 scenes into scene_NNN."; the new scene is selected, its length is A + B (within a frame), it plays across the join with no freeze and the sound goes on (a blip of at most one AAC frame is accepted); A and B still there | merge mode with two picks; the merge box; Scenes with the new scene selected |
| B128 | **Merge with Delete originals.** Merge `-cut1` and `-cut3` of B122 (unlock `-cut3` first if B124 locked it, then lock `-cut1`). Box: Down to Delete originals, Enter; at the question Cancel, then again and **Merge and delete** | the box says "Asks once more. Locked scenes always stay."; the question "Delete the 2 original scenes?" / "They are deleted only after the new scene is written and checked. A locked scene stays." with Cancel focused; after Merge and delete the new scene is there, `-cut3` is gone, the locked `-cut1` stays, and the toast ends with " 1 locked scene stays." | the Delete question; the toast |
| B129 | **Merge refusals.** M on A; look at C (H.264), D (time-lapse), and a 1080p MJPEG scene if there is one (record 10 s at 1080p); also a scene recorded with Sound input No sound. Tap each dimmed row | each is dimmed with "Not available: <reason>": C "Different format: H.264 720p", the 1080p "Different size: 1920x1080", the silent one "No sound", D a format or rate reason; a tap repeats the reason as a toast without "Not available: " and picks nothing; Merge stays dimmed with one scene | merge mode with the dimmed rows (several if the list scrolls) |
| B130 | **Time-lapse edit keeps its mark.** Select D (row "TIME-LAPSE - N frames - ..."), T; I after a few frames, O before the end; S, Save as new files | the steps go a frame at a time (a frame is one shot); the result `-cut1` row still reads "TIME-LAPSE - M frames" with M = the frames kept; it plays; D unchanged | the Edit page of D; the two rows |
| B131 | **Crash safety, disk, keys, touch.** (a) On A, Save as new files a 50 s piece; during the progress `pkill -9 vhs` over ssh; start VHS. (b) Quit VHS; in `settings.json` raise `min_free_mb` to the free space minus about 100 MB (`df -m ~/VHS`); start; Edit A with a 50 s range, S; then M on A, pick B, Merge; quit and put `min_free_mb` back. (c) Keys: T and M on a movie row, on a photo row and while a movie plays; T and M in the options sheet (hold a row 1.5 s). (d) Touch only, no keyboard: run B122's steps and B127's with a finger | (a) after the restart: A intact and plays, no half file (`ls -a ~/VHS`: no `.*.edit.*`, no `.edit-commit.json`), no new row; when the kill came after the commit record the toast "The last edit was finished." and the results are whole, otherwise "The last edit was cancelled." or no notice; the journal says `[vhs] edit: recovery at start: ...`. (b) the save box and the merge box say "<free> free, <need> needed." and Save / Merge are dimmed; if the disk fills during a save: "Disk almost full: nothing was saved." and no file kept. (c) T opens Edit and M merge mode from a movie row and from the sheet's Edit (T) and Merge (M) rows; on a photo row they do nothing and the rows are not offered; T while playing opens Edit at the frame shown. (d) every button, the bar, the pieces rows, the strip's Cancel and Merge and the dialog buttons take one tap with no miss or neighbour press (7 mm targets: about 64 px at 800x480) | (a) Scenes after the restart with the notice; (b) both boxes with the space line; (d) none unless a target misses |

### 0.7.0~draft.1: the remembered mode (owner; any board with the FineCam or the C270, about 2 minutes)

**Result: PASS on seveninch (the 7-inch Pi 4B), 2026-12-13, with the 0.6.1~draft.1 package** (the same remembered-mode code as 0.7.0~draft.1): Photo, Video and Time-lapse each came back after quit and reopen, nothing started by itself, and `capture_mode` was removed from `settings.json` on Photo. The mode was changed with the mode button; the Tab key was not tested. The no-camera fallback could not be tested on the board (covered by the unit tests).

| # | Step | Pass |
|---|---|---|
| B113 | Tab to Time-lapse, quit VHS (Esc), start it again; then Tab to Photo, quit and start again; last, Tab to Video, quit, unplug the camera, start VHS, plug the camera in | the second start opens in Time-lapse (the mode button, the TIME-LAPSE chip, the ready line) and nothing runs until Space; the third opens in Photo; without the camera VHS opens in Photo with no toast about the mode, and stays in Photo once the camera is in. The journal says `[vhs] mode: Time-lapse, as last used`; without the camera `... but no camera: Photo (the settings file keeps it)` |

### 0.7.0~draft.1: Screen off during the run (owner; a board whose launcher offers `screen`, plus one that does not; about 10 minutes)

Board-tested on seveninch, 2026-12-13: passed except the race of B121 (fixed after it, PC-tested only). Unit tests of group `screen`, the
scenes `timelapse-screen-*`. Needs launcher 0.10.4 or later: `grep requests
$XDG_RUNTIME_DIR/applaunch/board.state` lists `screen` on the first board (the 7-inch Pi 4B, a Pi 5 with the DSI panel) and not on the
second (the HackBerry, an HDMI monitor). The FineCam or the C270 in Time-lapse mode; Set up > Interval 30 s, Screen off during the run On.

| # | Step | Pass |
|---|---|---|
| B114 | Set up at 5 s, then at 30 s: look at the fifth row; tap it twice; Enter on it | at 5 s the row "Screen off during the run" is dimmed with "Works from 30 s intervals." and a tap does nothing; at 30 s it is live, one tap flips it, Enter flips it; after quit and start it is as you left it (`settings.json` has `"timelapse_screen_off": true` only while On) |
| B115 | Space at 30 s; touch nothing for 15 s | "Screen off in N s. A touch or a key wakes it." counts down under the picture; 10 s after the start the screen goes dark (the backlight off, not only black); the shots go on (the frames count up when you wake it); no light at a shot |
| B116 | While dark, touch the screen where **Shot now** is, hold 1 s, lift | the light comes back at the touch; the page shows only once the finger lifts and no extra frame was taken; 10 s later it goes dark again |
| B117 | While dark, press Enter; then R; then volume up (a keyboard with media keys, or the deck's volume key) | Enter and R only light the screen (the run goes on; R pressed again stops it); volume up lights it and the launcher's volume changes too |
| B118 | While dark: press Space (lights), Space again; next run, while dark: Esc (lights), Esc, Stop and save; next run, while dark: the launcher's close or `pkill vhs`; next run, while dark: unplug the camera | each end lights the screen at once (the saved dialog shows on a lit screen; after the kill or the close the launcher lights it within about 1 s, Esc held or Super works); the unplug is noticed when the camera wakes, 1.5 s before the next shot (up to 28.5 s later at 30 s), then the light comes back |
| B119 | While dark: Super (or G1, three fingers) | the launcher's page on a lit screen; the run was stopped and saved ("Time-lapse saved" when VHS comes back) |
| B120 | The second board (no `screen`): Set up; a run at 30 s with the setting On in `settings.json` | no fifth row on the set-up page; the run keeps the screen lit and the note keeps "The last picture is not shown while the camera sleeps."; on both boards the camera's live picture is as before between runs and after a wake (no freeze, no lost frames in the movie) |
| B121 | **The race (fix after the board test of 2026-12-13).** At 30 s with the setting On, watch the brightness (`cat /sys/class/backlight/*/brightness`) and press a key (R, then another run: volume up; then a touch) as soon as it reads 0, five times each | every time the light comes back and the page shows; the journal says `screen: on: ok` (or `on: ok after N tries`), never a dark screen with the page under it; R only woke the screen (the run goes on). If the launcher refuses for 2 s: `the light could not be confirmed back on`, the page shows, and the next touch or key brings the light back |

### 0.1.3 (published 2026-11-30): the text boxes and the clipboard (owner, about 4 minutes)

**Result: OK, reported by the owner on 2026-11-29 (board not named per test); steps not reported one by one.**

The result above was obtained on the build at the pin `ee524a5`. The current build is at `a19b03ee` (#217: handles
let taps through to widgets under them, a bubble button no longer runs after a slide off it) and is not board tested.

A board with launcher 0.10.12 or later (an older one: Copy, Cut and Paste do nothing). The PC scene `x1-typed-select`
covers selection by double tap and Ctrl+A on the on-screen keyboard; the harness has no clipboard and no physical
keyboard, so Copy, Cut, Paste and a real keyboard's Ctrl are checked here. No camera is needed beyond opening VHS. Note
your Name prefix first and put it back after.

| # | Do | Pass | Boards | Result |
|---|---|---|---|---|
| B49 | Over ssh: `cyberdeckzero-ctl clipboard set "holiday"`. No keyboard: Settings > Name prefix, tap in the box, tap the handle, **Select all**, **Paste**, Enter. Open it again, double tap the name, **Cut**, tap the handle, **Paste**, Enter | the row shows `holiday` both times; the bubble offers Cut / Copy / Paste / All on a selection | any touch board | OK, owner 2026-11-29 |
| B50 | Keyboard: Scenes, select a movie, N: **Ctrl+A**, **Ctrl+C** (`cyberdeckzero-ctl clipboard get` prints the name), Ctrl+X, Ctrl+V, Shift+Left twice, type `zz`, Enter. Then set the clipboard to `a.b`, N, Ctrl+A, Ctrl+V, Enter | renamed with the last two characters replaced; the second try says "Not renamed: use letters, digits, space, - and _." and the name stays; Esc, the arrows and the letter keys work as before after the box closes | any board with a keyboard | OK, owner 2026-11-29 |
| B51 | Watch during B49 and B50, on 800x480 and on 320x480 | bubble and handles clear of the header and of the on-screen keyboard (the bubble may cover the box's label or title); the header Esc and Save (where shown) take one tap with handles showing; **Cancel** with a short name selected: tap its middle: at the pin `a19b03ee` it cancels (only the handle's drawn stem and dot still belong to the handle; the recorded result is from `ee524a5`, where the handle could take that tap); no bubble or handle left after Enter, Save, Cancel or Esc, or on any other page. Then `cyberdeckzero-ctl clipboard clear` | R5, Z8 | OK, owner 2026-11-29 |

## What to read in the journal

The lines VHS writes, by test. A frame count, a duration or a sync check on the PC is `ffprobe` or the player, not the log.

| # | Lines |
|---|---|
| B1, B11 | `[vhs] page WxH (...), target N, picture box WxH, ..., refresh N ms, camera ..., TurboJPEG ...` once at the start; `[vhs] camera: <device> (... id ..., bus ...) streaming <mode>, N buffers` at each open; `[vhs] stats state=... mode="..." scale="..." fmt=... cap=.. dec=.. shown=.. drop=dec:N,ui:N,cam:N ... decode_ms= convert_ms= ui_ms= render_ms= lat_ms= cpu= threads=cap:,dec:,ui: rss_mb= temp_c= throttled=0x.. uv=` every 10 s |
| B2, B3, B7 | `[vhs] camera: gone (<where>: <reason>)` at the loss; `[vhs] camera: <state>` lines (not-back, turned ...); then the `streaming` line with the mode the camera now offers (portrait after a turn) |
| B4, B5, B25 | `[vhs] photo: <mode> frame N taken M ms after the press` (Instant under 0.3 s, Light under 2 s) and `[vhs] photo: saved <path> (N bytes ...)`; `[vhs] self-timer:` lines |
| B6, B29, B32 | `[vhs] recording: REC <mode>, ...`; the start breakdown `[vhs] rec-start: N ms from REC to the first written frame; switch WxH -> WxH in place or by reopening: stream close, reopen, mode set, controls, buffers + STREAMON, first camera frame, warm-up 15 frames; mic open ... and writer open ...; first frame written N ms` (or `no switch (the Video size was streaming and warm)`); `[vhs] recorder: part N <path> (...)`; the microphone lines (`the camera microphone <device>: <reason>: video only`, `no sound card on the camera's USB device: video only`, `the microphone stopped (<reason>): video goes on`); `[vhs] recording: finished <name>: N frames, S s, P part(s), N bytes, N frames dropped (ring) ...` |
| B39, B40, B44 | `[vhs] camera: switch to <label> (<id>)`; the `streaming` line with the new device and id; `[vhs] camera: <id> is not plugged in, using <id>` for the fallback |
| B45 | `[vhs] controls: manual exposure 50..10000 step 1 (default 166, auto_exposure was 3), fixed focus` (or `no manual exposure, fixed focus` on the front camera); `[vhs] exposure: +1 (base luma L0, target T), first try V`, then `exposure: luma L of T at V -> V2` ... `, done`; `[vhs] exposure: Auto`; `[vhs] exposure: another camera opened, back to Auto`; `exposure: writing V failed (...)` and the toast "The camera did not take that exposure." when the camera refuses |
| B46 | `[vhs] camera: switched in place to MJPG 3264x2448 15 fps`; `[vhs] camera: MJPG 3264x2448 15 fps refused (<reason>): trying a smaller size`; `[vhs] photo: MJPG 3264x2448 15 fps frame N taken ... ms after the press`; `[vhs] photo: ... was refused, taken at ...` |
| B47 | `[vhs] photo: ... taken N ms after the press, focus settled after M ms` / `focus still moving after the wait`; the `controls:` line ends with `continuous autofocus` or `fixed focus` |
| B48 | `[vhs] exposure: +2 (base luma L0, target T), first try V, preview shutter cap 660`; `exposure: luma L of T at 660 gain G -> 660 gain G2` ...; `, done; photo shutter V (gain calibrated)` or `, at the end of the shutter cap and the gain: the preview is dimmer than the photo will be; photo shutter V` |
| B41, B42 | `[vhs] recording: REC <mode>, sound <card> [via the sound server ]<rate> Hz <n> ch (<device>), ...` or `no sound`; `the sound input <device>: <reason>: not recording` (a chosen card) or `video only` (Automatic); `sound input is No sound (chosen): video only` |
| B13, B14 | `[vhs] board: soc ... (class pi4), ...; codecs: h264 encode /dev/video11 ...` (no hardware node on a board that should have one: `(no hardware H.264 encoder: x264 in its place)` and `format: the hardware H.264 encoder is missing on this ... board: ... falls back to x264 ...`); `[vhs] format: H.264 720p (hardware, h264_v4l2m2m) records from MJPG 1280x720 30 fps` (Z8: `from YUYV 640x480 30 fps`); `[vhs] recording: REC H.264 720p from ..., encoder h264_v4l2m2m, ...`; `[vhs] recorder: part 1 ....mp4 (H.264 1280x720, h264_v4l2m2m, AAC)`; at the end `recording: encoder h264_v4l2m2m, N frame(s) skipped (no decode or another size), queue N of M at the end` (skipped must be 0 or a handful) |
| B15 | `[vhs] repair: <name>.mp4: N fragment(s), N bytes cut off the end` and `repaired`; `[vhs] repair at start: N open journal(s): N part(s) repaired, N damaged` |
| B16 | `[vhs] format: page opened (N rows)`, `format: chosen H.264 720p` |
| B53 | `[vhs] recording: falling behind: the encoder's queue holds N of M frames, N dropped: asking`, then `falling behind: Cancel, the scene goes on in H.264 720p` or `Switch, H.264 720p finished and a new scene in MJPEG copy`; if the encoder dies: `the H.264 encoder failed (...): a new scene in MJPEG copy` |
| B7 | `[vhs] camera: gone`, `[vhs] recording: stop (<reason>)`, `[vhs] recording: finished ...` |
| B8 | `[vhs] scenes: N file(s) listed (N in the metadata cache)`; `[vhs] scenes: rename ...`, `lock` / `unlock`, `delete <name>: done`; the toast "Not deleted: the file is locked." |
| B9 | `[vhs] playback: opened <name>`; `<name>: <codec> WxH, <duration>, N fps`; `sound on <output>` or `no sound (<reason>): the picture keeps the monotonic clock`; once a second `[vhs] playback: clock N ms (sound N, delay N ms; <mode>, rate R), shown pts N; last second: N shown, N not shown, N dropped late (before decoding); decode X ms, queue N`; `frames late for 2 s at ...` when the drops toast fires; `[vhs] playback: closed after S s: N frames decoded (X ms each), N shown, N dropped late, N not shown, C core; clock <mode>, N jump(s)`; the volume lines `[vhs] volume: ...` (the output found, `first use of <output>: it was ...; set to N % (step i/N)`, every set with its read-back) |
| B10 | `[vhs] recording: finished ...` at the hide; `[vhs] playback: closed after ...`; `[vhs] camera opened` on return; `[vhs] launcher: dim deny` / `dim allow` where the launcher takes them |
| B12 | none: read the delay on the phone's film |
| B26 | `[vhs] recorder: part 2 <path> ...`; `[vhs] recording: finished ...: P part(s) ...` |
| B27 | `[vhs] copy: <name> (<size>), N drive(s)`; `copy: to <mount> on <label> (<fstype>)`; `copy: <name> to <label> started`; `... done: <size> in N s` or `... cancelled` and `copy: cancelled, nothing on the drive`; `copy: ... not copied: <reason>`; `[vhs] drives: unmount <device> at exit: ok` |
| B28, B29 | `controls: exposure_auto_priority absent`, `was N, set 0`, `read-only (N)`, `inactive (was N)` or `was N, set failed`; `[vhs] recorder: the camera delivers N fps (under 27 for 5 s)` when the rate drops |
| B30 | `[vhs] recording: refused, N MB free (the floor is N MB)` before REC; `[vhs] recorder: disk guard: ..., stopping`; the red toast "Disk almost full: recording stopped." |
| B31 | `[vhs] repair at start: N open journal(s): N part(s) repaired, N damaged` |
| B106 to B111 | `[vhs] controls: more: brightness 0..255, ... focus_absolute 0..250 inactive, focus_automatic_continuous (on)` at every open (and "N left out: the list holds 24 rows" past the cap); `[vhs] controls: saved ones written (N), refused (M)`; `[vhs] controls: given back as found (written N, refused M)` at the stop |
| B99 to B105, B112 | `[vhs] Esc during a time-lapse: asking (stop and save?)`, `... Keep going` or `... Stop and save, the movie is made, then VHS quits`; `[vhs] time-lapse: start <stem>, every N s, stop ...`; `time-lapse: the camera wakes, the next shot in N ms`; `time-lapse: end of <stem> (<why>): N picture(s) saved ...`; `time-lapse: <stem>: N frames, P part(s), N bytes, N ms at 30 fps, checked; pictures deleted` (or `kept`); `time-lapse: refused, N MB free ...` |
| B114 to B121 | `[vhs] screen: off asked (no input for a while)`, `[vhs] screen: off: ok`; `[vhs] screen: woken by a touch (the cover stays until the light is back and the finger lifts)` or `woken by key N (it does nothing else)` / `(it goes on)`; `[vhs] screen: on asked (<why>)`; `[vhs] screen: the black cover is up` / `down`; at exit `[vhs] screen: on at exit: ok`; a refusal: `[vhs] screen: it could not be switched off: it stays on for the rest of the run`; B121: `[vhs] screen: on: ok after N tries`, or `on: refused after 5 tries` and `[vhs] screen: the light could not be confirmed back on: the page is shown anyway ...` |
| B132 to B153 | `[vhs] network cameras: N saved (...)` at start; `[vhs] network camera: Add camera opened (searching)`, `... pair a found camera: ok`, `... paired net:<id> (new)` or `(saved before)`; `[vhs] network camera net:<id>: found by mDNS at <address>`; `[vhs] netcam <host>: lost (<why>), holding`, `... back`, `... gone (...)`; `[vhs] recording: <name> is back after N ms: the scene goes on`; `[vhs] network camera net:<id>: frames skipped (N): weak Wi-Fi`; `[vhs] netmic <host>:80: sound only, streaming`; B138: `[vhs] network cameras: picture times moved N us earlier (VHS_NET_VIDEO_BIAS_US)`. No line ever holds the token |

## Findings so far

Only what was measured or seen on a board; the numbers are from the builds named.

- **REC to the first written frame** (budget: 1.5 s with a mode switch, 0.3 s without). G3 build, the mode switched by
  closing and reopening the camera: 2456 ms on 4F and 2583 ms on PP. G4 build, the mode switched in place: `rec-start`
  1066 ms and 1081 ms on PP. Since the owner's rule of 2026-11-15 (Video mode previews the Video size), REC in Video mode
  needs no switch: on the build box's fake camera 130 ms, and 644 ms from Photo mode; not yet measured on a board.
- **Playback skipped visibly** on R5 and 4C (G5 build). R5, a FineCam scene, MJPEG 1280x720, 24.3 s: "393 frames decoded
  (8.4 ms each), 337 dropped late, 192 not shown, 0.15 core", the sound on "Dummy Output". The cause was found at G6 (the
  picture's clock was read every 250 ms) and fixed; see `docs/decisions.md`, 2026-11-16. To re-test with B9 on the G7
  build, on R5 and 4C (4C is not in B9's board column).
- **A silent output** (G5 build, 4C): the card's 'PCM Playback Volume' was found at 0 % (muted, -102.39 dB) and VHS left
  it there. G6 adds the first-use rule (the output starts near 50 %, the volume line reads "Volume 50% (was off)"). To
  re-test with B9.
- **The Square layout** (0.1.1 build, HB): B33-B38 passed on the HackBerry, 2026-11-17 (the owner's run).
- **The 0.1.2 choosers, exposure and photo size** (0.1.2~draft.3 build, FZ, two built-in USB cameras): B39-B42, B45,
  B46 and B48 passed on the FZ-M1, 2026-11-21 (the owner's run). B43 and B44 passed on a Pi 5 and on the 7-inch Pi 4B, 2026-11-22 (the owner's run); B47 (an autofocus camera) not
  run yet.
- **0.2.0 (P2a)**: unit tests on the build box's libavcodec with x264, the scenes of `tests/scenes/format-*`, `rec-h264`,
  `rec-behind*`, `scenes-h264`; on the 7-inch Pi 4B ("seveninch", 2026-12-03, two runs; the first failed on the missing SPS and
  PPS and was fixed): hardware H.264 720p recorded, played in VHS and on a PC, a 30 minute recording without throttling, and a
  scene cut by a power pull repaired. The Controller recorded this as the board test passed. **Not run on any board:** B16 (the
  Borderline and Too slow rows on a Pi 3A+ and a Zero 2 W), B53 (the falling-behind dialog), B54 (touch on the Format page), the
  clap and sound sync of B13, the x264 path on a Pi 5 and a HackBerry, the YUYV path (Zero 2 W), FFmpeg 7.x headers.
- **0.3.0 (P2b)**: unit tests (overlay timer, form state machine, double tap, seek maths, the overlay's layout in 16 screen
  sizes, the controller's switch of the picture box through MJPEG and H.264 at paused, ended and past-the-end positions, the
  launcher's volume) and the scenes `fullscreen*` on the PC with a fake camera and a fake output. On the 7-inch Pi 4B (800x480,
  "seveninch", 2026-12-03, by key): all steps passed but B56's paused frame (MJPEG paused or ended, then F, kept the windowed picture);
  fixed and retested, passed (paused and ended with F for MJPEG and H.264, the scrub test, the Esc hold, Alt+Tab, the CPU). **Not run
  on any board:** B58 and every touch step (the owner's), a 2 minute sound run across switches, the overlay's output-name line, the
  Pi 3A+, Zero 2 W, Pi 5, HackBerry; ASan / TSan after the final seek fix.
- **0.4.0 (P2c and P2d)**: unit tests (groups `p2c`, `p2d`) and the headless scenes only (fake V4L2 controls, fake sound system, fake sound
  server). B61 to B74 are the protocol. One run on the 7-inch Pi 4B with a C270 ("seveninch", 2026-12-04) found five defects (Input level
  stuck on a 16-step card, the "||" level key, White balance range 0 to 10000 K, white balance and power line left on the camera after
  quit, exposure hunting); the fixes went into 0.4.0 and **B75 to B79 are their retest**; the Pi 4B / C270 re-check of the final build passed (B79's exposure hunting is a known limit). **Not run on any board:** touch on all the new pages (Controls, the edit page, Microphone, Sound input, the recording meter, the Mic muted tag and the Sound on lamp), zoom and the FineCam, a Bluetooth headset (call mode, 16 and 8 kHz), real CJK glyphs in a card's name, the Pi 3A+ and Zero 2 W, the small panels (480x320, 320x480) on hardware, the Pi 5 and HackBerry paths.
- **0.5.0 draft (P3a)**: unit tests (group `p3a`) and the scenes `convert-*`; **B82 to B95** are the protocol of draft.1 (run once on a Pi 4B, 2026-12-05: B82 and B83 gave the measured times), **B96 to B98** are draft.2's.
- **0.6.0 (P3b)**: unit tests (group `p3b`) and the scenes `timelapse-*`; **B99 to B105** and **B112** (fix round 1: the Esc question) are the protocol. The board test
  of the 0.6.0~draft.1 package passed on one Pi 4B (seveninch, 2026-12-13). Found there and fixed for 0.6.0 (PC-tested only): the space estimate before a first run
  (100 KB a frame at every size; the board's frames were 80 to 157 KB at 1280x720 and 1280x960; now 160 KB at 1280x960 in proportion to the pixels). Not fixed: the mode
  is not remembered when VHS starts again (a follow-up).
- **0.6.0 (P3c)**: unit tests (group `p3c`) and the scenes `camera-controls-more*`; **B106 to B111** are the protocol; covered by the same board test of draft.1
  (seveninch, 2026-12-13, PASS). Found there and fixed for 0.6.0 (PC-tested only): a greyed Gain showed the stored 0 while an Exposure stop had set the camera's gain
  to 255; it shows the camera's number now.
- **0.7.0~draft.1**: unit tests (groups `controller`, `settings`, `p3b` for the remembered mode; group `screen` for Screen off during the run) and the scenes
  `timelapse-restored` and `timelapse-screen-*`; **B113** (the remembered mode) and **B114 to B121** (Screen off; B121 the race fixed after the board test) are the protocol. B113 passed on seveninch,
  2026-12-13, with the 0.6.1~draft.1 package (by the mode button; Tab not tested; the no-camera fallback not testable there, covered by the unit tests).
  The board test of the Screen off draft on seveninch (2026-12-13, as reported by the Controller; the steps run are not listed one by one)
  passed except one defect: a key or a touch within about 100 ms of `off` left the screen dark. Fixed and PC-tested only; B121 is its
  re-test. B120 needs a board without `screen`.
- **0.8.0~draft.1 (Edit and Merge):** B122 to B131 passed on seveninch with the C270, 2026-12-14 (the 0.8.0~draft.1 package; the clap
  sync, the 1080p merge refusal and a disk full during a save not tested; observations in the section above). The 0.8.0 release
  (2026-12-14) carries Edit and Merge, Screen off and the remembered mode with these board results; its own packages are not board-tested.
- **0.9.0 (the network camera):** unit groups `net` to `netui` and the `netcam-*` scenes on the PC; **B132 to B153** are the
  protocol. B132 to B152 passed on seveninch with the 0.9.0~net1 to ~net3 test packages (2026-12-16 and 2026-12-17), except the
  owner's steps still open: the clap sync (B136, B137, B139) and the calibration B138, B143 by touch, B148, B149, B151, B152, and B153
  (B147 is not applicable with firmware 0.1.0). The 0.9.0 release (2026-12-17) carries these results; its own packages are not
  board-tested.
- **0.9.1 (the routerless board test):** B151 and B152 passed on seveninch with builds based on 0.9.0~net3 (2026-12-17); B154 and
  B155 added; B153 to B155 are the owner's, with a 0.9.1 test build. The 0.9.1 release (2026-12-18) carries these results; its own
  packages are not board-tested.
- Everything else: not run yet.

## Cleanup

Delete the test scenes and photos the Controller does not want kept (`~/VHS`, `~/.cache/vhs`); put back `split_mib` and
`min_free_mb` (remove the two keys from `~/.config/vhs/settings.json`); `sudo dpkg -r vhs` removes the package;
`rm -r ~/.config/vhs ~/.cache/vhs` starts fresh.
