# VHS: user guide

How the app behaves in detail. [Back to the README](../README.md).

## What it does

| Page | What |
|---|---|
| **Capture** (the root) | the live picture inside its box: the whole frame, letterboxed or pillarboxed where the shapes differ, decoded at a JPEG scale and fitted in one pass. A chip with the size and rate ("WxH 30 fps"); the **Photo / Video** toggle (Tab; 0.6.0: Time-lapse is the third mode, below; 0.8.0: VHS opens in the mode used last), the shutter (Space), **Scenes** (with the number of scenes) and **Settings**. The preview follows the mode: Video mode streams the Video size (default 1280x720), Photo mode the Photo size (the largest mode the camera lists: 1920x1080 on the FineCam, 1280x960 on the C270) with **Instant**, or a lighter stream with **Light** (see Settings). The camera is open only while this page shows. |
| **Camera** (0.1.2) | VHS lists every usable capture camera (a USB camera with a video capture node; the metadata node and the second node of a device are skipped; MJPEG or YUYV). Each is known by a stable id (vendor, product and serial, else the USB port; a node that is not USB by its sysfs device path), never by `/dev/videoN`, and shown by its name; two cameras of one name are told apart by "(front)" / "(back)" when the kernel says where each looks, else the USB port ("(USB 9.3)"), else "#1", "#2". **Settings > Camera** lists them (a tap selects, a second tap chooses). With two or more cameras a chip with the camera's name sits at the picture's top right while the live view runs; a tap, or **C**, switches to the next camera (the old one is closed, the new one opened; nothing switches while recording or counting down: a toast says so). The choice is remembered by id. A remembered camera that is not plugged in gives way to the first one, with two or more present, and a toast says so ("<name> is not plugged in: using <name>."); with one camera that camera is used and remembered silently, as before. The Photo and Video sizes are kept per camera (a camera with none stored takes its best mode). 0.9.0: **Settings > Camera** is a page of its own: the USB cameras, then the saved network cameras, then **Add network camera**; one tap on a row uses that camera ([Network camera](#network-camera-090)). |
| **Exposure** (0.1.2) | In Photo mode, with a camera that can do manual exposure (V4L2 `auto_exposure` with Manual Mode and a writable `exposure_time_absolute`: the tablet's back camera, not its front one), a row **[-] Exposure Auto [+]** sits over the picture's bottom while the live view runs: **-2, -1, Auto, +1, +2** stops around what the camera's automatic exposure picks (0 is Auto: the least confusing set). A UVC camera in automatic mode does not report the exposure it chose, so the stops are made in software: when you leave Auto, the mean luma of the live picture is measured once (L0); the camera goes to Manual and its shutter is driven by a small feedback loop (at most 6 steps, about a second or two) until the picture's luma is within 8 % of L0 x 2^stop (kept in 8..245); the base is not measured again while a stop is on. The preview follows live, a photo uses the same shutter (written again after the stream is switched to the Photo size, so it is as bright as the preview), and the setting stays through Photo / Video, the Photo size switch and a reopen; it is per camera and per run: another camera opening, or closing VHS, brings Auto (the camera is always left on Aperture Priority). In Video mode the row is not shown; the format chip says "EV +1" while a stop is on. A camera without these controls (no row) behaves as before. The preview never uses a shutter longer than 66 ms (about 15 frames a second), whatever the stop: what the stop asks beyond it the preview makes up with the camera's gain control when it has one (else it is as bright as the cap allows), so it stays smooth but is an approximation (about one stop beyond the cap at most); the **photo** uses the true, longer shutter, written when it is taken (a second or two longer at +2), and the preview's setting comes back at once. |
| **Photo** | Space or the shutter. Instant takes the next good frame of the stream; Light switches the stream to the Photo size for the shot and back. The file is the camera's JPEG with an EXIF block (make and model from the camera's USB names, orientation 1, Software "VHS 0.4.0", the pixel size, and the date only when the clock is synchronised) and with the standard Huffman tables added only when a frame has none. Photo size (0.1.2): **Settings > Photo size lists every MJPEG size the camera offers, at any frame rate**, labelled with its megapixels from 3 MP up ("3264x2448 (8 MP)"; the tablet's back camera offers 3264x2448, 2592x1944 and 2048x1536 at 15 fps); the default stays the largest at 30 fps. With Light (the tablet's default) the stream is switched to that size for the shot (in place, controls kept, the exposure written again) and back; with Instant the preview itself runs at that size and rate. A size the camera refuses when asked (a STREAMON error such as ENOSPC, the USB bandwidth shared with the other camera, or EBUSY or no memory) falls back to the next smaller size at once and the toast says so ("3264x2448 not available now: photo taken at 2592x1944."); the photo is never lost and the preview comes back. **Focus** (0.1.2): a camera with continuous autofocus (`focus_automatic_continuous`) gets time to settle: the photo is taken once the frames' sizes (a JPEG's size follows its sharpness) stop changing, at most 1.5 s after the first frame that would do; an already settled stream (Instant) loses no time, a camera with fixed focus never waits, and there is no manual focus. The file is `photo_<number>_<date and time>.jpg` in `~/VHS`. A camera that sends no MJPEG gets "Photos need a camera that sends MJPEG." |
| **Self-timer** | Settings > Self-timer: Off, 3, 5 or 10 s, for photos and for video. A big countdown runs over the live picture ("Photo in 3 s", "Video in 10 s"); a tap on the picture, Cancel, Esc or the Stop key cancels it and nothing is taken; no beep. At zero a video starts recording and a photo flashes once. |
| **Recording** | R (either mode), Space in Video mode or the red button starts a scene; the same stops it and asks nothing. The scene is in the **format** of Settings > Format (below): **H.264** in a fragmented MP4 (the board's hardware encoder where it has one, else x264; the file is `scene_NNN_<date>.mp4`) or **MJPEG copy** in MKV (the camera's frames written as they are, large), plus sound as AAC (**Settings > Sound input**, below), the sound as the clock the picture is matched to. A **format chip** beside the timer ("H.264 720p", "MJPEG 1080p") says what the scene is written in. **Recording is falling behind** (H.264 only): when the encoder's input queue keeps growing, or the camera's frames are being dropped, a question comes up over the picture while the scene keeps recording: **Cancel** (the focus is on it when it opens, so Enter alone cancels) keeps recording in the same format, and the question may come back **once**, about a minute later; **Switch** finishes the scene and goes on in full quality (MJPEG copy, the same size) as a new scene, with the notice "Fell behind: new scene now in full quality" for 5 s and the chip reading MJPEG. VHS never switches by itself when you do not answer. If the encoder cannot start or stops with an error, the scene goes on as MJPEG copy in the same way (the notice only when a scene was cut). **Photo now** is dimmed in a scene recorded from YUYV (the Zero 2 W's 640x480 default: there is no JPEG to keep). From the press until the first frame is written the red dot of the REC tag blinks; then the tag shows the running time, the **Sound on** lamp lights while the microphone delivers a signal above a noise floor (no lamp without a microphone), and a line shows the size written and the time left on the disk. **Photo now** takes the current recording frame. Scenes and Settings are dimmed while recording. **Sound input** (0.1.2): Automatic (the default) uses the camera's own microphone when it has one (found by its USB parent, opened as `hw:`, the level left as found; 0.9.0: a network camera's own microphone), else the first ALSA capture card, else no sound; or choose any capture card (USB, HDA and built-in, as Cassette lists them; remembered by name, by-id and USB id, never by index) or **No sound**. A card is opened as Cassette opens one (`hw:`, its own rate, mono or stereo, 16-bit; a card with only 24 or 32-bit formats is cut to 16 bits); a card that refuses what it lists is opened as `plughw:` at 48 kHz stereo; a card a sound server holds is reached through the server's `default` device. A card you chose that cannot be opened is shown ("Sound input <name> failed: <reason>.") and nothing is recorded; Automatic never blocks a recording. A microphone that is busy or missing records video only, with a notice; 3 s of exact silence says "No sound from the camera microphone." once per scene. A scene is cut into parts at 4 GiB (`_p2`, `_p3`...; Settings > Split long scenes: Off for one file); the disk guard stops it when less than 500 MB is free, or less than 2 minutes at the rate written, with the red notice "Disk almost full: recording stopped.". A journal is kept from the first byte, and a scene cut short by a crash or a power loss is repaired at the next start (the row says "repaired"): an MKV is remuxed up to the cut, an MP4 is trimmed to its last complete fragment (a fragment is about 2 s, so a cut loses up to about 5 s; tested on the PC with truncated files, the power pull on a board is board tests B15 and B31). |
| **Camera states** | no camera: "No camera found" with "Plug the camera into a USB port. VHS shows the picture as soon as it appears." (VHS looks again every second; Scenes stays); unplugged: "Camera unplugged.", the last frame stays dimmed for up to 5 s and then the NoCamera page shows; the camera's switch moved: "Camera turned. Restarting..." and the picture back upright at the sizes the camera now offers; busy: "Camera busy: another program uses it."; no access: "No access to the camera: add your user to the video group."; weak supply on a Raspberry Pi: "Power too weak for the camera." (at most once a minute). A recording ends at an unplug; it never stops for the supply. VHS never resets the USB bus. |
| **Scenes** | one list of movies and photos, newest first, with the filter All / Movies / Photos (Tab): a thumbnail, the name, "12:34 - 1.4 GB - H.264 720p" or "12:34 - 1.4 GB - MJPEG 720p" (time, size, format; the old MJPEG scenes show theirs too; the portrait rows add the day) or "1920x1080 - 98 KB", the date and a "locked" mark; a row of the landscape layouts ends in a chevron. Each auto-split part is a row of its own. Any `.mkv`, `.mp4`, `.mov`, `.jpg` or `.jpeg` in the folder is listed; a name outside VHS's grammar cannot be renamed. A **1.5 s hold** on a row (or Ctrl+O) opens the options sheet. |
| **Options sheet** | **Play** (Enter: a movie opens playback, a photo the review), **Rename** (N: the prefix of a movie, `scene` by default; a photo keeps the name `photo`), **Lock** (L; "Unlock" on a locked file), **Copy to a USB drive** (U), **Delete** (Del: asks first, "Y = Delete, Enter or Esc = Cancel"; refused on a locked file; removes the thumbnail, the journal and the lock entry with it). 0.5.0 adds **Convert** (C); 0.8.0 adds **Edit** (T) and **Merge** (M) after Play, so a movie's sheet has eight rows (Play, Edit, Merge, Rename, Lock, Convert, Copy, Delete; it scrolls where they do not fit). |
| **Copy to a USB drive** | One drive: the copy starts at once; several: a list ("Copy to which drive?"); a drive that is not mounted is mounted on request through udisks2 (see [Requirements](#requirements); unmounted at exit when VHS mounted it, never one the system mounted). The file is written as `.<name>.part` in `<drive>/VHS/`, flushed and renamed, so it appears on the drive only when the copy is complete; the dialog shows the bytes and the time left; Cancel deletes the `.part` and, when the copy made the `VHS/` folder and it is still empty, that folder too. Refused: not enough room, a file of 4 GiB or more to a FAT drive, a name already on the drive ("Not copied: a file of that name is on the drive."). The copy goes on while VHS is hidden. |
| **Photo review** | the photo fitted whole in the box, "n of N" (the photos of the filter), Previous and Next (Left / Right), Delete (asks first), Esc back to Scenes. |
| **Playback** (windowed; since 0.3.0 also full screen, below) | the movie in its box, **Pause / Play**, the seek bar (a tap seeks, a drag scrubs and seeks once on release), the times, "-" and "+" with "Volume N%", and the scene's name. The sound is Vinyl's output stack: Settings > Playback output (Automatic, Bluetooth with a sound server, the wired cards), a volume per output, the first use of an output found silent starting near 50 % ("Volume 50% (was off)"). The picture follows the sound: its clock is steered toward the heard position, and a picture at most two frame periods late is still shown. MJPEG scenes (VHS's own) decode through TurboJPEG at the box scale; other codecs through FFmpeg in software, with the picture's colours converted by VHS's own code. A movie pauses on its last frame. "This video cannot be played." for a file that does not open or has no usable decoder or pixel format. After 2 s of dropped frames: "This board drops frames at this size.". Esc stops playback and goes back to Scenes (in full screen it goes back to this page first). The **Full screen** button (the double tap on the picture and F do the same) opens full screen; in the Square class the button is a chip over the picture's top right. Where the launcher takes `dim`, the screen is kept lit while playing or recording. |
| **Settings** | the toolkit's list: **Camera** (0.1.2), Folder (the current folder or `~/VHS`), Name prefix, **Photo** (Instant / Light), Photo size, **Format** (0.2.0: the codec and the size in one row, "H.264 720p"; it replaces Video size, and the camera's mode follows from it), Self-timer, Split long scenes, **Sound input** (0.1.2), Playback output. A user of 0.1.3 sees one more row at the top, **Smaller files available** (value H.264, a chevron): it goes when the Format page has been opened or a format picked (no separate dismiss). Rows that change the stream apply when the camera opens again: opening Settings releases the camera and leaving it reopens it. Every key is in [`docs/SETTINGS.md`](SETTINGS.md). 0.4.0 adds **Camera controls** (under Camera, only on a camera that has a control: Default, or Changed) and **Microphone** (under Sound input), and **Sound input** is a page of its own. 0.6.0 adds **Time-lapse** (the last row, "Every 5 s": the time-lapse's set-up page, below); 0.8.0 adds its fifth row **Screen off during the run** where the launcher can switch the screen off. |

### Keys and touch

| Function | Key | Touch |
|---|---|---|
| Capture: photo, or start / stop in Video mode | Space | the shutter |
| Capture: start / stop a recording | R | the red button |
| Capture: Photo / Video / Time-lapse (0.6.0) | Tab | the mode button (the Square class: Photo, Video and Time-lapse buttons) |
| Capture: start / stop a time-lapse (0.6.0) | Space in Time-lapse mode; R stops it too | the shutter, the red button |
| Capture: an extra picture while a time-lapse runs | | Shot now |
| Capture: the time-lapse's set-up page | S in Time-lapse mode | Set up, or Settings > Time-lapse |
| Time-lapse set-up page and its lists | Up / Down move, Enter, Right or Space open a row or pick a value (and go back), Left or Esc back | one tap on a row |
| "Time-lapse saved" | Enter or Esc = OK, Left / Right / Tab move the ring | OK / Play |
| Capture: next camera (two or more cameras) | C (0.9.0: USB and network cameras in turn) | the camera chip at the picture's top right |
| Capture: a lone network camera's Camera list (0.9.0) | S, then Camera | the camera chip at the picture's top right (Esc comes back to the live view) |
| Settings > Camera (0.9.0) | Up / Down move; Enter or Space use the camera and go back to Settings; Right opens a network camera's page (on Add network camera it opens Add camera); Left or Esc back | one tap on a row uses that camera (before 0.9.0: a tap selected, a second tap chose); the chevron of a network row opens its page |
| Add camera, a network camera's page and its lists (0.9.0) | Up / Down move, Enter, Right or Space open or pick, Left or Esc back | one tap on a row |
| Pairing (0.9.0) | Left / Up and Right / Down / Tab move between the buttons, Enter presses; Esc cancels | Cancel, Try again |
| Capture: a network camera that refused VHS (0.9.0) | | Pair again |
| Capture: exposure a stop darker / brighter / Auto (Photo mode, a camera with manual exposure) | - / + (or =) / 0 | the Exposure row over the picture's bottom: [-], the label (a tap brings Auto back), [+] |
| Capture: mute while recording (0.4.0) | M | a tap on the Sound on lamp / the Mic muted tag or on the meter strip |
| Capture: Settings | S | Settings |
| Capture: cancel the countdown | Esc, the Stop key | a tap on the picture, Cancel |
| Scenes: move, open | Up / Down, Enter | tap selects a row, tap on the selected row opens it |
| Scenes: filter | Tab (All, Movies, Photos) | the chips |
| Scenes: options sheet | Ctrl+O | hold a row 1.5 s |
| Sheet and rows: act | Enter (Play), N (Rename), L (Lock), U (Copy), Del (Delete); the letters also work on the selected row without the sheet; Up / Down move in the sheet | tap an action |
| Scenes: convert the selected movie (0.5.0) | C, or Convert in the options sheet (Capture's C is the next camera) | Convert in the options sheet |
| Scenes and Playback: edit the movie (0.8.0) | T, or Edit in the options sheet; the Edit page's keys are under "Edit" below | Edit in the options sheet |
| Scenes: merge movies (0.8.0) | M, or Merge in the options sheet; the keys of merge mode are under "Merge" below | Merge in the options sheet |
| Convert page | Up / Down move (the last stop is the Convert button), Left / Right change a Speed or Original chip, Enter picks a target row, presses a chip or Convert, Esc back | a tap on a target row, a chip or Convert |
| Queue page | Up / Down move; Enter opens the job's sheet (on Pause all it pauses or resumes every job); P or R pause / resume the selected job; Del cancels it (a running job asks: Y cancels, Enter or Esc keeps it); Esc back | tap selects a job, a second tap opens its sheet; the sheet's Pause or Resume and Cancel conversion |
| Delete question | Y deletes, Enter or Esc cancels | the dialog's buttons |
| Copy: pick a drive, cancel | Up / Down and Enter pick; Esc closes the list; during the copy Enter or Esc press Cancel | tap a drive; tap outside closes the list; the Cancel button (a tap outside the copy dialog does nothing) |
| Photo review | Left / Right previous / next, Del deletes | the Previous, Next and Delete buttons |
| Playback: pause / play | Space; a headset's, speaker's or keyboard's play, pause and stop keys | Pause / Play |
| Playback: seek | Left / Right 5 s, Shift+Left / Shift+Right 30 s | tap the seek bar, or press and drag |
| Playback: volume | Up / Down or `+` / `-` (the same step as the buttons; the launcher's own volume keys stay the launcher's) | "-" and "+" |
| Playback: full screen (0.3.0) | F | the **Full screen** button, or a double tap on the picture |
| Full screen: back to the windowed player | Esc, or F | the cross at the top right (Close), or **Window** |
| Full screen: show the overlay | any key (the launcher's volume keys too) | any tap (a tap on the hidden overlay only shows it) |
| Full screen: play / pause, seek, volume | Space or Enter; Left / Right 5 s, Shift 30 s; Up / Down or `+` / `-` | Pause / Play; -5 s and +5 s, the seek bar (tap or drag); "-" and "+" |
| Camera controls list, Power line list, Sound input page (0.4.0) | Up / Down move, Enter, Right or Space act (a Power line or Sound input row picks it and goes back), Left or Esc back | one tap on a row |
| Camera control edit page (0.4.0) | `-` and Left a step down, `+` (=) and Right a step up, Down and Up a big step, A the Auto switch (white balance), D Default, Esc back; 0.6.0: Tab / Shift+Tab move a focus over the step buttons, the number, Auto and Default (off the number the arrows move it, Enter or Space presses) | the step buttons, the Auto row, Default |
| The other camera controls (0.6.0) | in the list: Enter opens a number's page or a choice's list, or flips a switch; on a number's page: `-` / Left and `+` / Right a step, Down / Up five steps, A Auto (where the camera has it), D Default, Esc back | a tap on the row (a switch row flips at once), the minus and plus buttons, the Auto row, Default |
| Microphone page (0.4.0) | Up / Down move; Left / Right step Input level and Soft gain; Enter or Space flips a switch; Esc back | the minus and plus buttons; a tap on a switch row |
| Settings | the toolkit's list takes its keys itself; Esc closes a pick list, then the page | a tap selects a row, a tap on the selected row opens it; a choice in a pick list applies and closes it |
| Back; at the root, quit | Esc | the header's Esc |

Esc while recording finishes the scene, then quits (M mutes the microphone). Esc held 3 s ends the app (the launcher's rule); the scene is finished
first. Zoom (Up / Down, F) is not in 0.1.3; + and - move the exposure in Photo mode on a camera that has it (they were reserved for zoom: the
owner decides which wins when zoom comes).

### Text boxes: selection and clipboard

From 0.1.3 VHS's two text boxes have the toolkit's selection and clipboard: **Rename** (a movie's name prefix) and
**Settings > Name prefix**. Both take 1 to 24 characters: letters, digits, space, `-` and `_`, no space first or last.

| Do | With |
|---|---|
| Save | Enter, or the box's **Save** button where it shows |
| Select | Shift + Left / Right / Home / End; by touch: a double tap on a word |
| Select all | Ctrl+A (a keyboard, or Ctrl then A on the on-screen keyboard); by touch: the bubble |
| Copy, Cut | Ctrl+C or Ctrl+Insert, Ctrl+X or Shift+Delete; by touch: the bubble (Copy with nothing selected takes the whole field) |
| Paste | Ctrl+V or Shift+Insert; by touch: tap in the field, tap the small handle under the caret, **Paste** |

Typing, Backspace, Delete or Paste replace the selection. A box opens with the name in use and the caret at its end:
without a selection a paste is **added to it**, so select all first to replace it. A double tap selects one word only (a
`_` belongs to a word, a space or a `-` does not). A paste is cleaned before the box takes it, then Save checks it as typed
text:

* line breaks are dropped (two copied lines run together), a tab becomes a space;
* what does not fit in 24 characters (bytes) is cut off without a word. A pasted file name such as
  `scene_014_20261114-185200.mkv` is cut before its `.mkv` and is then a valid name (`scene_014_20261114-18520`), so read
  the box before Save;
* a name with any other character (`.`, `/`, `:`, an accented letter) or with a space first or last is refused: the box
  closes, a notice says why ("Not renamed: ..." or "Not saved: ...") and the old name stays.

A handle's drawn stem and dot belong to the handle; the rest of its touch area gives way to a button under the finger, so
where the box shows **Cancel** and **Save** under the field a low touch presses the button (launcher pin `a19b03ee`; not
board tested). On a 480x320 screen with the on-screen keyboard up the bubble covers part of the selected name.

Copy, Cut and Paste use the launcher's clipboard (launcher 0.10.12 or later; on an older one they do nothing), which
forgets its text after 10 minutes. VHS has no other copy and paste: "Copy to a USB drive" copies files and does not touch
the clipboard.

## Full-screen playback (0.3.0)

![Full-screen playback, overlay shown](img/fullscreen-720x720.png)

Full-screen playback with the overlay shown, 720x720 (a PC render with the fake camera's colour bars; the windowed player with its Full screen chip is [`img/playback-720x720.png`](img/playback-720x720.png)).

Tested on one Pi 4B (800x480) by key; the touch controls are not yet tested on a board (see the known limits). **Enter**: F, the Full screen button
or a double tap on the windowed player's picture (one tap does nothing). **The picture** fills the panel with its aspect kept and
black bars (a 16:9 movie on a portrait panel is a strip across it; nothing is turned), and nothing else is drawn while the
overlay is hidden. **The overlay** (two shaded bands over the picture) shows on any tap or key, and hides 3 s after the last one
while the movie plays; while it is paused (or ended) it stays. Top: the scene's name and the cross (Close). Bottom: the seek bar
(tap or drag; one seek when the finger lifts) with the elapsed and total time, **-5 s**, **Pause / Play**, **+5 s**, **"-"**, the
level (the output's % and its name), **"+"** and **Window**. **Leave**: Esc, Close, Window or F go back to the windowed player at
the same place; a second Esc goes to Scenes; holding Esc for 3 s ends the app, as everywhere. **Volume**: when the launcher's own
volume changes (a volume key it handled), the overlay shows and the level reads the launcher's for 2 s; VHS never acts on those
keys. **Sound and position** are not touched by entering or leaving; on a pause the frame on show is decoded again at the new size.
A hide (Super, three fingers) pauses the movie as in the windowed player; it comes back paused with the overlay shown. A
notice (for example "This board drops frames at this size.") keeps the overlay up while it shows. On the slow boards a 1080p
H.264 scene still decodes at its own size (the picture is then fitted, never scaled by the display); convert or record at 720p.

## Requirements

- A UVC camera that sends **MJPEG** at 30 fps. VHS lists only the modes the camera reports and never asks for one it does
  not list; a camera with no MJPEG shows its live picture (YUYV) and nothing else (see Known limits). Cameras are found by
  capability, not by name; the FineCam (UGREEN CM969) is the supported one and the Logitech C270 is tested.
- A screen of any size: the `.desktop` has no `X-MinSize`; `X-Portrait=320x480` gives the portrait layout.
- CyberdeckZero Launcher with the app contract; built at the shared pin (`apps/_common/LAUNCHER_REF`, launcher `a19b03ee`; Copy, Cut and
  Paste in the text boxes need a launcher with the clipboard, 0.10.12 or later). Permissions asked
  (`app.json`): camera, microphone, additional hardware, and network (0.9.0: only for the network cameras you pair, on the local
  network; VHS opens no other connection). Your user needs the `video` group for the camera.
- Packages (Debian 13 names, all Depends): libstdc++6, libgcc-s1, libfreetype6, libinput10, libxkbcommon0, libturbojpeg0
  (Ubuntu: libturbojpeg), libasound2t64, libpulse0, libavformat61, libavcodec61, libavutil59, libswresample5 (Ubuntu
  26.04: libavformat62, libavcodec62, libavutil60, libswresample6). TurboJPEG, alsa-lib, libpulse and FFmpeg are opened at
  run time; FFmpeg only at the first recording, playback or scene scan, never at start.
- `udisks2` is a run-time need for USB drives, not a dependency: without it a copy says "Drives need the udisks2
  package."; mounting needs a session allowed to mount (the launcher's polkit rule, as for Vinyl).
- Reading the media keys needs read access to `/dev/input/event*` (the `input` group, as the launcher's user has).
- Boards: RPI52 (Pi 5), a Pi 4B with the FineCam and with the C270, palmpi (Pi 3A+) and zero8 (Zero 2 W, 320x480).
  Builds of 0.1.0 have been tried on some of them; the board round has not been run, except the Square tests B33-B38,
  passed on the HackBerry with 0.1.1 on 2026-11-17, the 0.1.2 tests B39-B42, B45, B46 and B48 passed on the
  Panasonic FZ-M1 (amd64, two built-in USB cameras) on 2026-11-21, and B43 and B44 (one FineCam; the FineCam and the
  C270 together) passed on a Pi 5 and on the 7-inch Pi 4B on 2026-11-22. The 0.1.3
  text box tests B49-B51 were reported OK on 2026-11-29 on the `ee524a5` build, not on the published `a19b03ee` one (see
  [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md), "Findings so far").

## Install

Settings > Apps > Available > VHS, or by hand: `sudo apt install ./vhs_0.9.1_arm64.deb` (amd64: `vhs_0.9.1_amd64.deb`; apt installs
the dependencies), `sudo dpkg -r vhs` to remove it.

## Files the app keeps

| Path | What |
|---|---|
| `~/VHS/` (mode 0700; Settings > Folder) | the scenes and photos: `scene_014_20261114-185200.mkv`, parts `scene_014_20261114-185200_p2.mkv`, photos `photo_013_20261114-184710.jpg`; `nodate` in place of the date when the clock is not synchronised. One counter numbers scenes and photos and never repeats a number after a delete |
| `~/VHS/.counter`, `.locked`, `.journal/<stem>.json` | the last number handed out; the locked names; a recording's journal (open while recording, closed after its trailer, repaired or damaged after a repair); 0.6.0: a time-lapse's journal (`"kind": "timelapse"`, open during the run, closed with its frames when the movie is made) |
| `~/VHS/<scene stem>/frame_00001.jpg` ... | 0.6.0: a time-lapse's pictures during the run (deleted once the movie is checked, unless Keep the single pictures is On) |
| `~/.config/vhs/settings.json` | the Settings rows and the hidden keys (`split_mib`, `min_free_mb`, `camera_id`, `camera_name`, `camera_sizes`); written atomically and only when a value changed, read tolerantly |
| `~/.config/vhs/queue.json` | the convert queue (0.5.0); the unfinished result of a running job is `~/VHS/.<result>.part.mp4` |
| `~/.config/vhs/network-cameras.json` (mode 0600) | 0.9.0: the paired network cameras, each with its token; Forget this camera removes an entry |
| `~/VHS/.<name>.edit.mkv` (`.mp4`), `.<name>.merge.mkv` (`.mp4`), `~/VHS/.edit-commit.json` | 0.8.0: an edit's or a merge's files while it is written, and its record while the new scenes take their names; gone when it ends, finished or undone at the next start after a crash |
| `~/.config/vhs/output-levels` | the volume state per playback output |
| `~/.cache/vhs/index.json`, `~/.cache/vhs/thumbs/` | the scenes' details and the row thumbnails; rebuilt when missing, a thumbnail deleted with its file |

Every key and file is described in [`docs/SETTINGS.md`](SETTINGS.md). Delete the config and the cache to start
fresh; the scenes and photos in `~/VHS` stay until you delete them. The app writes nothing else on the board; a copy
writes to the drive you chose.

## Background

`.desktop` `X-Background=run` (the owner's answer to question 1, 2026-11-15: "finish and save the scene, hide with the camera
released, come back live"). On a launcher with multitasking (canvases 480 px and more on the short side) Super, Alt+Tab or
the three-finger hold hide VHS and:

1. a countdown is cancelled;
2. a recording is stopped and finished (the trailer, the journal closed), so the scene is saved and playable;
3. the camera and the microphone are released;
4. playback is paused;
5. the preview stops; a copy to a USB drive goes on.

When VHS is shown again the camera opens and warms up (about 15 frames, half a second). Nothing records while VHS is
hidden. Why `run`: with `freeze` the writer would be stopped right after the acknowledgement, in the middle of the file's
trailer; with no `X-Background` three fingers would freeze VHS mid-scene. Below 480 px on the short side (zero8) there is
no multitasking: VHS owns the panel and Esc at the root quits. Where the launcher answers `dim`, VHS asks it not to dim
the panel while it plays or records and lets it dim again at the stop.

## Privacy

The recordings are private: VHS sends nothing anywhere and keeps the scenes and photos in the folder you chose (`~/VHS`).
Its only network use (0.9.0) is the network cameras you paired: it asks them for their picture and sound, their
state and their settings, and looks for cameras with mDNS on the local network while the Add camera page is open; it never
contacts anything outside your network. The camera and the microphone are open only while the Capture page shows (and, for the
microphone, while a scene is recorded); Scenes, Settings, playback and a hide release them. The EXIF block of a photo holds
the camera's make and model, the program's name, the pixel size and the date; no location. The test fixtures of the
repository are synthetic (generated frames and tones); no real recording is part of it.

## Camera controls (Settings > Camera controls, 0.4.0)

Four controls at most, each only if the camera has it (the app asks the camera; a missing control is not shown, and a camera with none
has no row): **Exposure** (the stops -2 to +2, Auto in the middle; it is the Exposure row of Photo mode), **White balance** (the Auto
switch, or Kelvin, 2300 to 6500 K or the camera's own range where that is narrower), **Zoom** (100 % to 400 %, digital, only on a camera that has it,
for example the UGREEN FineCam; the Logitech C270 has none) and **Power line** (50 Hz, 60 Hz, Off). **Reset** sets every control of this
camera back to the camera's own defaults at once and says "Camera controls: Default." without asking. A tap on a control opens its page:
the step buttons change the value and the picture follows at once (the live picture is shown where the panel has room: not at
480x320); with **Auto** on, white balance is greyed and its buttons do nothing; **Default** puts that one control back. Everything is
applied and saved at once (no Set button; Esc goes back). The values are kept for each camera in `cameras.json` and written to the camera
every time it opens, so they come back after a replug. The camera is open on these pages only. VHS does no zoom of its own.

**More controls (0.6.0).** Between Zoom and Power line the list shows every other control the camera reports, each only when the
camera has it: **Focus**, **Brightness**, **Contrast**, **Saturation**, **Sharpness**, **Gain**, **Backlight** (backlight compensation), then the
rest (for example Hue, Mirror, Upside down, Colour effect; a control VHS has no word for shows the camera's own name). The list holds
24 rows at most (the four and 20 more); it scrolls. A number opens the same page as Zoom: a minus and a plus of the control's step (Left
/ Right a step, Up / Down five steps), the range with the camera's default ("0 to 255, camera default 128"), **Auto** where the camera
has the switch that governs the value (Focus: the camera's automatic focus; Gain: automatic gain), and **Default**. A choice (Colour
effect) opens a pick list: one tap sets it and goes back. An on/off control (Mirror) is a switch: a tap on the row flips it. A value
the camera has made inactive is greyed: Focus while its Auto is on, Gain while an Exposure stop is on (the stops set the gain
themselves and the row shows the camera's number; back at Auto, your gain returns). Only what you change is saved; **Reset** puts these back too. Cameras differ: the
Logitech C270 has Brightness, Contrast, Saturation, Sharpness, Gain and Backlight and no focus; the UGREEN FineCam adds
Focus and others of its own.

## Sound input and Microphone (0.4.0)

**Settings > Sound input** lists: **Camera microphone** (the Default; not listed on a camera with no microphone, then the first capture
card is the Default), the other capture cards by name, the Bluetooth headsets (only where a sound server runs: "Bluetooth headset -
speech quality" and 16 kHz; a paired headset that is off is dimmed, says "The headset microphone is off" and does nothing), and **No
sound**. A headset records mono at 16 kHz (8 kHz on a narrow-band one) and switches to call mode while VHS records (about 0.7 s in,
2 s back). A choice is kept by the card's name, or the headset's address, never by a number.

**Settings > Microphone** opens the microphone while it shows. The meter at the top is Cassette's: 15 bars from -40 to 0 dBFS, the TARGET
bracket from -18 to -6 dBFS, the PEAK lamp (a sample at -1 dBFS or more, for a second). **Input level** is the card's own capture
control in percent (0 to 100; a press moves 5 % or one step of the card, whichever is more; "Not applicable" on a headset or a card without the control; VHS leaves a card's level as it is
until you change it, and then keeps your level for that card). **Soft gain** adds 0 to 24 dB in software, **Mic mute** records silence
(the scene keeps its length), **Low cut 80 Hz** is a high-pass against handling noise, **Limiter** keeps peaks under -1 dBFS; all of
them are applied before the encoder, live while the page shows, and saved. While a scene records, the meter is on a dark strip at the
picture's bottom with the Sound on lamp above it; M, or a tap on the lamp or the strip, mutes and unmutes (the lamp reads **Mic
muted**, the meter goes dark); a muted scene starts muted. "No sound from <input>." comes once after 3 s of exact zeros from the input
and never while muted.

## Time-lapse (0.6.0)

**Time-lapse** is the third mode of the Capture page: Tab goes Photo, Video, Time-lapse, Photo. In Time-lapse mode the mode button says
**Time-lapse**, a **Set up** button joins Scenes and Settings, a **TIME-LAPSE** chip sits at the picture's bottom left and the line under the
picture says what a run will do: "Every 5 s until you stop. About 120 KB a frame: 8.0 GB free is about 43 hours. Space starts, Tab changes the
mode, S sets up." (with a stop: the frames, the movie's length and its size).

**Set up** (S, the button, or Settings > Time-lapse) has four rows: **Interval** 1, 2, 5, 10, 30 s, 1, 5, 10, 30 min (5 s first);
**Stop after** By hand (first), 10 min, 30 min, 1 h, 2 h, 100, 500 or 1000 frames; **Lock exposure and colour**, a switch (off first): after the
first picture the camera's automatic exposure and white balance are turned off, so the light does not pump; **Keep the single pictures**, a
switch (off first). A tap on Interval or Stop after opens its list, a tap on a value sets it and goes back; a tap (or Enter) on a switch flips it. The note under the rows says how many frames an hour (or
a day) gives, how long and how large that movie is, and when the camera sleeps.

**A run.** Space (or the shutter) starts it: one picture at once, then one every interval. Each picture is the camera's own JPEG (nothing is
decoded), written to a folder named like the movie, `~/VHS/scene_015_<date>/frame_00001.jpg`. The red button, the tag
"TIME-LAPSE 00:12:30" with the frames beside it, "Next shot in 3 s" and the line "5 s interval, until you stop. 15 MB so far, 7.9 GB left."
say it runs; **Shot now** takes an extra picture (it counts as a frame and does not move the schedule); Scenes, Settings and Tab wait. From
a 30 s interval the camera **sleeps** between shots (the stream stops, the last picture is dimmed under "Camera asleep / Wakes 1.5 s before
the shot") and wakes 1.5 s before the next one; under 30 s it keeps streaming. A shot that comes late (a slow camera) is not made up: the
next one due is taken.

**The end.** Space, R or the red button (they ask nothing), Esc after its question ("Stop the time-lapse and save it?": **Keep going** is
focused, Esc or Enter keeps the run going, **Stop and save** ends it and VHS quits once the movie is made), the stop you chose, the camera unplugged, the disk nearly full (red notice
"Disk almost full: time-lapse stopped and saved."), or VHS hidden or closed by the launcher (no question then): the pictures become a movie at 30 frames a second, MJPEG in
MKV, made by copying them, checked frame by frame, then the pictures are deleted (unless Keep the single pictures is On, or a picture could
not be read). The movie follows the 4 GiB split like a recording. "Time-lapse saved" says the frames, the length and the size: **OK** or
**Play**. In Scenes the movie's line starts with "TIME-LAPSE - 240 frames". If VHS is killed or the power goes during a run, the next start
makes the movie from the pictures that were written and says "The last time-lapse was saved from its pictures."

**Space.** A run with a stop starts only when twice its pictures (the pictures and the movie copied from them, estimated at 160 KB a frame
at 1280x960 and in proportion to the pixels at other sizes, 120 KB at 1280x720, until a run has measured its own rate) fit above the disk
floor (500 MB); else, for 1000 frames at 1280x720: "Not enough space for this time-lapse: it needs about 240 MB. Free
some space, or choose a shorter Stop after.". A run by hand starts under the floor never, and with less than 100 MB above it with the
warning "Little space left: the time-lapse stops when the disk is almost full.". During a run VHS stops when the movie would no longer fit.

**Limits.** A camera that sends YUYV only cannot do a time-lapse ("Time-lapse needs a camera that sends MJPEG."). The run lives only while
VHS is in front: it keeps the screen lit as a recording does (unless Screen off during the run is On, below), and a hide, Esc or closing VHS
ends it with its movie. The camera cannot be changed during a run. Board test: see the README's Known limits.

**Screen off during the run (0.8.0).** The set-up page has a fifth row, **Screen off during the run**, a switch (Off first; one tap or Enter
flips it). When it is On, a run every 30 s or more switches the screen off 10 s after your last touch or key: the line under the picture
says "Screen off in 10 s. A touch or a key wakes it." while it counts down (on a square screen the status line says "Screen off in 10 s").
The run goes on in the dark: the pictures are taken as before, the screen does not light for them. **A touch** lights it again and presses
nothing: the screen stays covered until you lift the finger, then the page works as usual. **Any key** lights it and does nothing else
(Space, R and Esc do not stop the run; press again); the volume, mute and media keys light it and still do their job. The screen is lit at
once when the run ends (Space, R, the stop you chose, the disk nearly full, the camera unplugged, Esc and Stop and save, VHS closed; a camera
unplugged while it sleeps between shots is noticed when it wakes, 1.5 s before the next shot), when a message or a dialog must show, and when
VHS leaves the front. Under 30 s the row is dimmed with "Works from 30 s intervals." (at short
intervals you watch the picture). The row is only there when the launcher can switch the screen off (launcher 0.10.4 or later, on a board
whose screen it can switch); elsewhere the set-up page has its four rows. If the launcher refuses ("Screen off is not available."), the
screen stays on for the rest of that run. The three-finger gesture (G1) still works on the dark screen: it hides VHS, and that ends the run
and saves the movie, as a hide always does. The setting is `timelapse_screen_off` in `settings.json`.

**The mode is remembered (0.8.0).** VHS opens in the mode you used last: Photo, Video or Time-lapse. It is kept as you change it (Tab, the
mode button), nothing to set. Opening in Time-lapse only selects the mode: a run starts only when you press Space. With no camera, or a
camera that cannot record in that mode (one that sends YUYV only), VHS opens in Photo without a message and keeps the mode you used for the
next start; the next change you make is kept as usual. A run (and its saving) does not change the mode: Time-lapse is kept.

## Convert (the options sheet's Convert, key C; 0.5.0)

**Convert** turns a movie into a smaller file, in the background. Open a scene's options sheet (hold the row 1.5 s, or Ctrl+O) and press **Convert** (C), or
press C on the selected row. The **Convert** page lists what this board can make of the scene, and what a board can make depends on its class:

| Board | Targets |
|---|---|
| Zero 2 W, Pi 3A+ | **Small (H.264)** 640x480, 720p, 1080p |
| Pi 4B | **Small (H.264)** 720p, 1080p (its hardware encoder; no 640x480, never H.265 or AV1) |
| Pi 5 and CM5 | **Small (H.264)** 1080p, 720p; and, only when FFmpeg has the encoders, **Smaller (H.265) 1080p** and **Smaller (AV1) 720p** |
| other boards (the tablet) | **Small (H.264)** 1080p, 720p |

A target is never larger than the scene: a 1280x720 scene is offered 720p and nothing above it (an MJPEG scene still gains at the same size: the H.264 copy is about a tenth of it), a 1080p scene on a Pi 4B is
offered both. A scene that is already H.264 gets only something smaller (a 720p H.264 scene on a Pi 4B: "Nothing smaller to convert to."), and a scene smaller than every target keeps the board's smallest one.
Each row has the size of the result and the time it will take here (on a Pi 4B about 0.4 minutes of work per minute of video at 720p and 0.7 at 1080p, measured; the other boards' times are estimates
until they are measured); the board's **Default** is chosen (720p; 1080p on a Pi 5; Settings > Convert to changes the starting choice). **Speed**: Background (2 cores, low priority) or **Fast** (all cores; only on mains power: dimmed with "Needs mains power" on battery; not on a Pi 4B,
whose hardware encoder is used). **Original**: **Keep both** (always the start) or **Replace original** (the original is deleted only after the new file is written,
synced and checked; asked once when you press Convert; not for a locked scene). Over an hour the time is amber and the page suggests a smaller target or Fast;
over four hours the time and the message are red and the page shows the line to run on a computer: `ffmpeg -i scene.mkv -c:v libx264 -crf 23 -c:a copy scene-h264.mp4` (use your file's name).
A disk that cannot hold the result dims Convert with "<free> free, <need> needed.".

![The Convert page, 720x720](img/convert-720x720.png)

The Convert page (a PC render with the fake camera's demo scene; not a board screenshot).

The scene's row then says **Converting 42 %** (a thin bar under it) or **Waiting to convert**, and a pinned row **Convert queue** ("2 jobs") appears at the top of the
list. It opens the **Queue** page: **Pause all** / **Resume all**, a row for each job (Converting 42 % - about 9 min left; Waiting - about 6 min; Paused with its reason;
Failed: the reason), a job's sheet (**Pause** P / **Resume** R, **Cancel conversion** Del: a waiting job goes at once, a running one asks first and its unfinished file is
deleted). While a job runs the line says how long is left, from its own speed: "about 12 min left", and under 5 minutes to 5 seconds ("about 1 min 40 s left"). The queue pauses while you
record (and 10 s after), above 75 C (it goes on under 65 C), while the disk is too full, and on battery when Settings > Only while charging is on.
**Esc at the top page while a conversion is running or waiting asks before VHS ends.** On a multitasking launcher: "A conversion is running. Keep it going in the background?" with **Keep going**
(the focus; Enter or Esc do it) which hides VHS exactly as the Super key does while the conversion goes on, and **Stop**, which ends VHS (the jobs wait for the next start and restart from the first frame). On a
board without multitasking (a small screen, an old launcher): "Leaving VHS pauses the conversion." with **Stay** (the focus; Enter or Esc) and **Leave**. With nothing running, or only paused jobs, Esc ends VHS at once.
A hidden VHS keeps converting on a multitasking board. The queue file (`~/.config/vhs/queue.json`) keeps your own pauses; a pause by a recording, the heat, the battery or the disk is not stored: it is looked at again
when VHS starts. The result is a scene of its own, `scene_007_..._-h264.mp4`, marked **Converted**. Toasts: done, failed, disk full, conversions paused or going on.

![The Queue page, 640x480](img/queue-640x480.png)

The Queue page with a running job and a waiting one (a PC render, not a board screenshot).

## Edit (the options sheet's Edit, key T; 0.8.0)

**Edit** cuts a movie into pieces and trims its start and end, without re-encoding: the pieces are copied, so nothing is lost. You can edit
VHS's own MJPEG scenes, H.264 scenes and time-lapse movies. To open the **Edit** page:

- press T on a movie row in Scenes, or press **Edit** in the movie's options sheet;
- or press T while a movie plays: the Edit page opens at the frame shown.

The page has these parts:

- **The picture**, with the seek bar under it. The gold part is what you keep, black ticks are the splits and the white line is the frame
  shown. A tap on the bar goes there; nothing is dragged.
- **The time and the pieces:** "00:41.40 / 03:20.00" and "3 pieces, 2:29 kept".
- **Steps:** a frame back or on, a second back or on, and **Play / Pause**.
- **Marks:** **Start** (the first frame kept), **Split** and **End** (the last frame kept) mark the frame shown. On a split, Split reads
  **Remove** and takes the split away.
- **The pieces:** a list on the page at 800x480; elsewhere **Pieces (n)** opens them as a sheet. A tap on a piece goes to its start, and
  the sheet's **Remove mark** removes the split there.
- **Save:** saves the pieces (dimmed while there is nothing to save).

An **H.264** scene can only be cut at its key frames, about one every second. Its steps go a key frame at a time, a mark goes to the key
frame it uses, and the page says "H.264 scenes are cut at key frames, about every second." (a toast where the page has no room for it).

**What Edit does not do (yet):** H.265 and AV1 copies and `.mov` files are refused ("This scene cannot be edited."), as are a scene in the
convert queue or a damaged one, and Edit and Merge wait while a recording, a time-lapse, another save or a copy runs. A middle piece cannot
be dropped: split around it, save, and delete that piece in Scenes. The new scenes are named after the source with `-cut1`, `-cut2` ... (the
next free numbers); with Replace original the first piece keeps the original's name. If VHS stops during a save (a crash, a power loss),
the next start finishes or undoes it ("The last edit was finished." or "The last edit was cancelled."), so no half file is left. A
time-lapse movie's pieces stay time-lapse movies with their own frame counts.

**Save** opens a box with two choices:

- **Save as new files** (the default): each piece becomes a new scene and the original stays.
- **Replace original:** the first piece replaces the original and the others are new scenes. It is dimmed on a locked scene. It asks once
  more ("Replace the original?", Cancel focused); the original is deleted only after the new files are written and checked.

When the disk is short, the box says how much is free and how much is needed, and Save is dimmed.

While the save runs, a dialog shows "Saving 2 of 3", a bar and "630 MB of 1.4 GB, about 40 s left", with **Cancel**. You can leave VHS:
the save goes on, and its result shows when VHS is back. When the save is done, the Scenes list opens with the result selected.

**Esc** with marks set asks "Leave without saving?": **Keep editing** (focused) or **Leave**. Without marks, Esc goes back to where Edit
came from.

| Key | Does |
|---|---|
| Left / Right | a frame (H.264: a key frame) |
| Shift+Left / Shift+Right | a second |
| Up / Down | ten seconds |
| Space | Play / Pause |
| I / O | Start / End |
| Enter | Split, or Remove on a mark |
| Tab / Shift+Tab | the next / previous mark |
| P | the pieces sheet |
| S | Save |
| `-` / `+` | volume |
| Esc | back; with marks, the leave question |

In the pieces sheet:

- Up / Down go to the previous / next piece.
- Del removes the mark at the piece's start.
- Enter, P or Esc close the sheet.

In the save box, Up / Down choose, Enter saves and Esc goes back. In the questions, Left / Right / Tab move the ring and Enter presses.

## Merge (the options sheet's Merge, key M; 0.8.0)

**Merge** joins movies into one new scene, in the order you pick them, without re-encoding. Only scenes recorded the same way join: the
same format, size, frame rate and sound. To start, press M on a movie row in Scenes, or press **Merge** in the movie's options sheet. That
movie is number 1, and the list shows merge mode:

- The header says **Merge** and the list shows movies only (the filter comes back when merge mode ends).
- **One tap** on a movie picks it: it gets the next number (2, 3 ...). A tap on a picked movie drops it, and the later numbers move up.
  In merge mode there is no "tap to select, tap again to open".
- A movie that cannot join is dimmed, and its grey line says why, for example "Not available: different size: 1920x1080" or "Not
  available: has sound". A tap on it repeats the reason. "Not checked yet" shows for a moment while VHS reads the movies.
- **The strip** at the bottom says what you picked ("2 scenes - 1:57 - 62 MB"). **Cancel** ends merge mode. **Merge** needs two scenes: with
  one it is dimmed and says "Merging needs two scenes.".

**Merge** opens a box: the new scene's name ("New scene: scene_022"), its length and size, and two choices:

- **Keep originals** (the default): the picked scenes stay.
- **Delete originals:** the picked scenes are deleted after the new scene is written and checked. It asks once more ("Delete the 2
  original scenes?", Cancel focused, **Merge and delete**). A locked scene always stays; when every picked scene is locked, Delete originals
  is dimmed.

When the disk is short, the box says how much is free and how much is needed, and Merge is dimmed. A merge over the split size (Settings >
Split long scenes) is written in parts, and the box says so. With Split long scenes Off, a merge over 4 GiB on a FAT (vfat) card or
drive is not refused beforehand: it fails at 4 GiB and nothing is kept. H.265, AV1 and `.mov` scenes cannot be merged. While the merge runs, a dialog shows "Merging", the scene being read, a bar
and **Cancel**, as for Edit; you can leave VHS meanwhile. When it is done, the toast says "Merged 2 scenes into scene_022." and the list
shows the new scene selected. A failure or a cancel leaves merge mode open with your picks.

| Key | Does |
|---|---|
| Up / Down | move in the list |
| Enter or Space | pick or drop the movie (on a button: press it) |
| Tab / Shift+Tab | the list, Cancel, Merge |
| Left / Right | between Cancel and Merge |
| M | Merge (the box) |
| Esc | Cancel: merge mode ends |

In the merge box, Up / Down choose, Enter merges and Esc goes back to merge mode. In the question, Left / Right / Tab move the ring and Enter
presses. During the merge, Enter or Esc cancel.

## Network camera (0.9.0)

**Status:** tested on the PC against a fake camera (unit tests, headless scenes) and on a board, seveninch (Pi 4B) with a real
camera: board tests B132 to B152 in [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md) passed, except the steps that need someone by
the camera (the clap sync and its calibration, touch in Edit and Merge, a LiPo cell, a USB camera beside it,
the chip of a lone network camera), still open; the routerless set-up passed B151 and B152 (0.9.1). The texts below are the ones the app shows.

### What it is

A network camera is a **Seeed XIAO ESP32S3 Sense** (the ESP32-S3 board with its camera board: an OV3660 sensor, up to 2048x1536, and
a PDM microphone) running **`vhs-netcam`**, a firmware of the same author (MIT, a separate repository, https://github.com/OSRdesign/vhs-netcam; version
0.1.0). It sends JPEG frames, 16 kHz mono sound and its own clock on one connection; VHS maps the camera's clock onto the deck's, so
picture and sound of a recording stay in step. In VHS it is a camera like a USB one: the live picture, photos, recording (H.264 or
MJPEG copy), time-lapse, Scenes, Edit and Merge, Camera controls and the Microphone page all work with it. Fit the camera's antenna
and a heat sink: an HD stream warms the chip to about 60 C.

### Set-up on the camera (once, over USB)

The camera learns the Wi-Fi over its USB serial console; **VHS never asks for a Wi-Fi password**.

1. Plug the camera into a PC (a terminal such as `pio device monitor`) or into the deck and open it in the **Serial Console** app.
2. Type `wifi add`: the console asks the network name and the password and shows neither. Up to 3 networks; the camera joins the
   strongest in reach. It needs a **2.4 GHz** network.
3. Optional: `name Garden cam` gives the camera its name (VHS asks for a name at pairing anyway). `info` shows its state and address.

The console's other commands (`mode ap`, `ap show`, `token show`, `token new` ...) are in the firmware's README. When no stored network
is joined within 30 s of a start, the camera opens **its own network** (`VHS-CAM-XXXX`, WPA2, at 10.44.0.1 by default); see
"Without a router" below.

### Adding a camera in VHS

1. Settings > **Camera** > **Add network camera** (the last row). The **Add camera** page lists the cameras **found on this network**
   (by mDNS, searched every 5 s while the page is open): each with its model ("XIAO ESP32S3") and **New** or **Saved**. The note says
   "Searching... - USB set-up: see the camera help". When none is found: "No network camera found." / "Check that the camera is on
   and on the same Wi-Fi.", with **Search again**.
2. A tap on a found camera starts the pairing. Or **Enter an address**: the address (for example `192.168.1.50`) and, if you have
   it, the token ("No token yet? Leave it empty and pair with the BOOT button."); **Connect**. A token typed here (from the console's
   `token show`) is checked at once and no button press is needed. A wrong address or token says "Check the address, for example
   192.168.1.50, and the token.".
3. **Pairing** (the page's title): a 60 s countdown and "Hold the BOOT button on <name> for 3 seconds." / "It is the small button next
   to the USB socket.". Hold BOOT for 3 s: the camera's LED blinks fast and the camera hands VHS its token once. VHS then shows
   **Paired.** with a **Name** field (1 to 32 characters) and **Save**; the camera is on the Camera page. Failures, each with
   **Try again**: "The button was not pressed in time.", "<name> did not answer." / "Check its power and the Wi-Fi.", "<name> refused
   VHS." (with the reason: it asked VHS to wait, it takes a pairing only from its own network, the token is not this camera's, or it
   does not answer as a VHS camera). Cancel (or Esc) stops the pairing.

VHS keeps 16 network cameras at most ("VHS keeps 16 network cameras: forget one first."). Pairing a camera again keeps its name and
its picture settings and stores the new token.

### The Camera page and the network camera's page

**Settings > Camera** lists the USB cameras (with their USB port), then the saved network cameras, then **+ Add network camera**. A
network row shows its state at the right: **Wi-Fi** (on your home network, with the Wi-Fi bars) or **Camera network** (on its own
network: no bars, the camera has no signal to report there), or **Not reachable** (the row is dimmed and does nothing; its chevron still opens the page), and a chevron. The marked row
(the radio ring) is the camera in use. One tap on a row uses that camera and goes back to Settings; the chevron (or Right) opens the
network camera's page. With a network camera saved, the note under the list reads "The marked row is in use. Tap a row to use that
camera, the chevron to open its page.". The states are checked every 10 s while the page is open.

**The network camera's page** (its title is the camera's name):

- CAMERA: **Name** (a chevron: rename it, 1 to 32 characters; the camera's own name changes too), **Address**, **Mode** (Home Wi-Fi or
  Camera network), **Signal** (Very good, Good, Fair, Weak, with the bars), **Speed** ("16 fps - 4.5 Mbit/s", while it streams),
  **Temperature**. Each shows only when known.
- PICTURE: **Picture quality** (High, Normal, Low; the JPEG quality the camera sends) and **Frame rate** (Fastest, 15 fps, 10 fps,
  5 fps). Both are kept per camera in VHS and sent to the camera.
- **Forget this camera** (in red) asks "Forget <name>?" / "VHS deletes its saved token. You can pair it again later. Your scenes
  stay." with **Cancel** and **Forget**. The camera's controls stay stored, in case you pair it again.

### Picture, frame rate and the Format page

The picture size follows **Settings > Format** and the Photo size, as for a USB camera; the camera offers its sizes with the frame
rates it measured. On the **Format** page the section reads "FORMAT (<name>)", each row adds "About N fps over Wi-Fi" ("About N fps
over the camera network" when the camera runs its own network, 0.9.1), and the note
says "Rates are measured with this camera and depend on the Wi-Fi." ("... depend on the camera network." on its own network). Measured with firmware 0.1.0 on a good network: about 18-19
frames a second at XGA (1024x768) and 16-17 at HD (1280x720); larger sizes are slower, a weak network lower still. A photo at the
Photo size works as with a USB camera (Light switches the stream to the Photo size for the shot).

**Camera controls** lists the camera's own controls (exposure, white balance, brightness, contrast, saturation, gain, mirror, flip and
others) on the same pages as a USB camera's; a change goes to the camera and is kept per camera.

### Sound

With a network camera in use, **Settings > Sound input** has its microphone as the first row ("<name> microphone", "16 kHz - Wi-Fi",
or "16 kHz - link" when the camera runs its own network; mono): "The
camera sends its sound with the picture, so they stay in step.". The Microphone page (meter, Soft gain, Low cut, Limiter, Mic mute)
works with it (VHS asks the camera for its sound alone while the page shows). You can also record the network camera's picture with another sound input (a USB sound
card, a headset).

### On the capture page

- The **chip** at the picture's top right shows the Wi-Fi bars before the name (0.9.1: on the camera's own network the name only, as
  the camera has no signal to report there); **C** or a tap goes to the next camera, USB or network.
  A network camera that is the only camera keeps its chip too (a lone USB camera has none): a tap opens the **Camera** list (the
  camera, "Add network camera" last); Esc, or choosing a row, comes back to the live view.
- "Connecting to <name>..." while VHS connects; "Reconnecting..." over the dimmed last picture when the stream stops for a moment (up to
  3 s when not recording); "<name> is not reachable." / "Check that it has power and the same Wi-Fi."; "<name> refused VHS." / "Pair it
  again." with **Pair again**; "<name> is in use by another device." / "VHS connects when the other viewer closes.".
- A saved camera that is not reachable at start gives way to another camera with the toast "<name> is not reachable: using <name>.".
  The toast speaks of that start or that switch only: picking the camera later, once it is back, shows its picture and no such toast
  (0.9.1).
- **Weak Wi-Fi:** when the camera skips many frames because the network is slower than the camera, the toast "Weak Wi-Fi: <name> is
  dropping frames." (5 frames skipped within 5 s; at most once a minute). The live signal and frame rate are on the camera's page only.
  0.9.1: never on the camera's own network (there is no Wi-Fi signal to blame); the journal notes the skipped frames ("camera
  network").
- Other toasts: "<name> stopped the stream.", "<name> was paired again. Pair VHS again.", "<name> refused VHS. Pair it again.".

### When the camera goes away during a recording

- VHS **holds the scene for up to 10 s**: the picture is dimmed, the REC tag turns amber and reads "REC 00:02:14 - Waiting for <name>",
  and the line under the picture says "Recording. The scene keeps going; the gap is silent." No beep.
- Back within 10 s: the toast "<name> is back.", the scene goes on; the gap is **silence of the right length**, so the sound after the gap
  is still in step with the picture.
- Away longer: "<name> was away for 10 seconds. The scene is saved." The scene ends and is saved.
- A **restart** of the camera (power, a reset) ends the scene at once: "<name> restarted. The scene is saved.".

A **time-lapse** with a network camera lets the camera sleep between shots as with a USB camera; it wakes 4 s before a shot (1.5 s for
a USB camera) and sleeps only when the next shot is more than 5.5 s away. On the board the camera woke in about 0.65 s (B142).

### Limits

- **One viewer at a time:** while a browser, VLC or another deck shows the camera's stream, VHS waits ("<name> is in use by another
  device."). The camera's snapshot and state answer anyone with the token.
- The frame rates above; a camera far from the router drops frames rather than queueing them.
- **Heat:** the firmware halves the frame rate at 65 C and pauses the picture at 70 C (the sound goes on; it resumes below 62 C). Fit
  the heat sink. In a warm room a camera that streams for a while does reach 65 C (the routerless board test did): the halved frame
  rate is then the firmware's thermal guard at work, by design, not a fault of the camera or the network.
- The camera can record to its own microSD card (a firmware feature); VHS does not use it yet.
- A camera named in Chinese, Japanese or Korean shows boxes in VHS (VHS has no CJK fallback font; a later fix for all of VHS).
- The picture-to-sound offset of a real camera is still to be calibrated on the board (B138); until then a small constant offset is
  possible.

### Privacy and security

- **Privacy:** a camera you place somewhere else with its microphone on records the people there. Tell them, and follow the rules where
  you use it. The camera's LED is on while it streams or records.
- **Security (LAN-grade):** the token is 128 random bits made on the camera and given only by the BOOT pairing. VHS keeps it in
  `~/.config/vhs/network-cameras.json` (mode 0600) and never writes it to a log. There is **no TLS**: anyone on the same Wi-Fi who can
  read the traffic can read the token and the pictures. The camera serves local (private) addresses only. A viewer URL such as
  `http://<camera>/stream?t=<token>` (for a browser, VLC or Home Assistant) puts the token in browser history and logs: use it only on
  devices you trust. `token new` on the camera's console makes a new token; every deck must pair again then.

### Without a router: the camera's own network and a second Wi-Fi adapter

**Tested on seveninch:** board tests B151 and B152 passed (2026-12-17). A deck with a second Wi-Fi adapter (a USB Wi-Fi stick on wlan1) can join the
camera's own network while its built-in Wi-Fi keeps the home network and the internet. The launcher's Wi-Fi settings handle one adapter
only, so this is a one-time manual step with `nmcli` on the deck. The camera's network name and passphrase come from its console
(`ap show`); **type the passphrase yourself**: it belongs in no file, chat or note.

1. On the camera's console: `mode ap` (always its own network, from the next start), restart it, then `ap show` for the network name
   and passphrase. Its address is 10.44.0.1 unless changed with `ap address`.
2. On the deck, find the two adapters' MAC addresses (`nmcli -g GENERAL.HWADDR device show wlan0`, the same for wlan1) and the name of
   the home profile (`nmcli -t -f NAME,DEVICE connection show --active`).
3. Pin the home profile to the built-in adapter:
   ```
   nmcli con modify '<home profile>' 802-11-wireless.mac-address <wlan0 MAC>
   ```
4. Make the camera's profile for the second adapter, with no default route and no DNS from the camera:
   ```
   nmcli con add type wifi con-name vhs-cam ifname '*' 802-11-wireless.mac-address <wlan1 MAC> \
     ssid <VHS-CAM-XXXX> wifi-sec.key-mgmt wpa-psk wifi-sec.psk '<passphrase>' \
     ipv4.method auto ipv4.never-default yes ipv4.ignore-auto-dns yes ipv6.method disabled \
     connection.autoconnect yes
   ```
   Replace `<passphrase>` with the one `ap show` printed, typed by hand. NetworkManager keeps it readable by root only (under
   `/etc/NetworkManager/system-connections`). The typed line stays in the shell's history: start it with a space (Raspberry Pi OS's
   bash then keeps it out of the history) or clear the history afterwards.
5. In VHS: Add network camera > **Enter an address** > `10.44.0.1`, and pair. A saved camera is also tried at its own network's address
   by itself.

`ip route get 10.44.0.1` should name wlan1, and the default route stays on wlan0 or Ethernet. The camera's network must not overlap the
home network's addresses (change it with `ap address` if it does). The launcher's Wi-Fi indicator may show either adapter. A deck with
one Wi-Fi radio cannot keep its home network meanwhile.

**If the camera restarts while the deck is joined to its network** (power, a reset, a `restart`), the deck's adapter can stay
"connected" with no traffic for several minutes (seen on the board: more than 5 minutes after a camera restart of 2 seconds); VHS says
the camera is not reachable meanwhile. Bring the link up again by hand, which takes seconds:

```
nmcli con up vhs-cam
```

(the profile's name from step 4), or switch the Wi-Fi stick off and on (unplug it and plug it in again).

On the camera's own network the camera has no Wi-Fi signal to report: its chip shows its name without bars, Sound input says
"16 kHz - link", the Format page "over the camera network" and "depend on the camera network", and the Weak Wi-Fi toast never comes (0.9.1).

## Format (Settings > Format, 0.2.0)

One row decides the codec and the size, and the camera's mode follows from it. One tap on a row (or Enter) **sets it and goes back**; Esc leaves the page unchanged. A row you can choose also shows the
toolkit's white action dot at its right edge. The
rows, **the Default and the smallest files first**:

- **Small (H.264)** at 720p or 1080p (the board's own encoder: the VideoCore hardware encoder where there is one, x264 where
  there is not; the page never says which, it shows the one the board will use) and **Full quality (MJPEG)** at 720p or 1080p
  (the camera's own frames, copied: about 8 to 12 GB per hour at 720p, up to 13 at 1080p). The line under the name gives the
  disk per hour ("About 1.8 GB per hour", MJPEG "Up to 12 GB per hour"; rounded, real footage varies by several times).
- The **gold circle** marks the format in use, the gold outlined word **Default** the board's default (a new install has both
  on one row; a user of 0.1.3 keeps MJPEG and has no Default mark on it).
- The badge at the right says how the board copes: **OK**; **Borderline** (selectable, with the line "May drop frames on this
  board"); **Too slow** (listed, a dim circle, "Too slow for this board": it cannot be chosen: a tap or Enter does nothing).
  A format nobody measured on this board class is not listed. The table is data per board class (the device tree): Zero 2 W
  hardware 640x480, Pi 3A+ and Pi 4B hardware 720p at 4 Mbit/s, Pi 5 and the HackBerry x264 veryfast 1080p; other boards (the
  tablet) offer MJPEG copy only until they are measured.
- A format the camera does not offer (1080p on a camera that stops at 720p) is not listed either. The Zero 2 W's default is
  **640x480** (shown so, not as 480p): from the camera's YUYV when it lists it (the FineCam's switch in position B, no JPEG
  decode at all), else from its MJPEG 480x640.
- If the hardware encoder's node is missing on a board that should have it, the page and the recording use the next entry of
  the table (x264) and the journal says so (`format: the hardware H.264 encoder is missing ...`).

## Known limits (0.3.0)
- **The convert queue (0.5.0) was tested on a board on one Pi 4B only (seveninch, 2026-12-05, hardware encoder, by key).** Not tested on a board: touch on the Convert and Queue pages, the Zero 2 W and
  Pi 3A+ (x264 and Fast, and their times, which are estimates), the battery row "Only while charging", H.265 and AV1 on a Pi 5, real CJK glyphs in a scene name. A toast of a finished conversion that arrives while
  VHS is hidden and the launcher shows its idle clock is not shown until the launcher is in front (the launcher's side).
- **Full-screen playback (0.3.0) was tested on a board on one Pi 4B (800x480) only, by key.** Not tested on a board: all touch (the
  double tap on the picture, the seek bar by tap and by drag, the Close cross, the Full screen button), a 2 minute run of sound across
  many switches (the scenes ran 21 to 30 s), the overlay's output-name line under the level, the Pi 3A+, Zero 2 W, Pi 5, HackBerry and
  every other board and screen, and ASan / TSan after the final seek fix. The owner's touch tests are pending.

- Settings rows take two taps: a tap selects a row and a tap on the selected row opens it (the toolkit's list rule; the
  owner's ruling, 2026-11-16).
- **H.264 recording is new in 0.2.0 and was tested on a board on one Pi 4B only** (hardware encoder, 720p, 4 Mbit/s: a
  playable MP4, a 30 minute run, the repair of a scene cut by a power pull); the rest ran on the PC (x264 on the build box's
  FFmpeg, fragmented MP4, the repair of cut files, the watchdog with a fake clock). **Not tested on a board:** touch on the
  Format page, the "Recording is falling behind" dialog, the Borderline and Too slow rows (B16: Pi 3A+, Zero 2 W), the clap and
  sound sync, the x264 path on a Pi 5 or a HackBerry, the YUYV path, and FFmpeg 7.x headers (B16, B52-B54). The hardware rows' badges are the measured ones of the plan (16.3); the file sizes of H.264 are the
  set rates (4 and 8 Mbit/s hardware) or the plan's estimates (x264) and move with the scene.
- **MJPEG copy is large**: 720p comes to about 7.5 GB per hour on RPI52 (a moving indoor
  scene), 12.6 GB on zero8, 7.2 GB on the Pi 3A+ and 5.7 GB on the HackBerry; 1080p about 14.3 GB per hour (RPI52, moving
  scene). A quiet scene is far smaller, real footage varies by several times, and VHS shows the size it writes and the
  time left. A scene is cut at 4 GiB by default (about 17 minutes of 1080p, 20-34 minutes of 720p in a moving scene).
  The live view does not go full screen (only movies do). There are no camera controls but the exposure row (no focus, white balance or gain), no
  microphone controls, no zoom and no Bluetooth microphone (the sound input chooser lists ALSA capture cards only); H.265,
  AV1 recording are later phases (converting a scene is 0.5.0, above; Edit and Merge are 0.8.0, above).
- The **Format page has no separate Hardware / Software choice and no third "Smallest" level** (owner, 2026-12-02): the board
  decides the encoder, and the Pi 4B shows no Borderline or Too slow row (its hardware rows are OK; the software twins are
  not shown). Group labels (Video, Sound) are not in Settings yet: it is one list.
- A camera that sends **YUYV only** gives a live view and nothing else: no photos ("Photos need a camera that sends
  MJPEG.") and no recording ("Recording needs a camera that sends MJPEG.").
- **The dwc_otg limit** (the Pi 3A+ and the Zero 2 W): flipping the FineCam's switch while it is live does not make the
  camera enumerate again on those boards. Replug the camera or restart the board; the NoCamera page says so: "If you moved
  the camera's switch, unplug and replug it, or restart the board." On the xhci boards (RPI52, Pi 4B) the flip is
  expected to show the Turned overlay instead (board test B3, not run yet). VHS never unbinds a driver or resets the USB
  bus.
- **The C270**: the camera lowers its own frame rate to 15 fps in indoor light unless its exposure priority control is
  off. VHS sets `exposure_auto_priority` to 0 whenever a 30 fps mode streams and puts the value back when it closes (best
  effort), so the C270 keeps 30 fps (the journal line `controls: exposure_auto_priority was N, set 0`; board test B28
  checks it). The C270 has no 1080p mode: its Photo size is 1280x960 and its photo setting Light streams 1280x720.
- **Send to Notes** is not in 0.1.3 (the photo action of the plan's D21 is hidden until it is built; a candidate for P2).
- A **foreign H.264 or HEVC file** decodes in software (VHS's own scenes are MJPEG or, since 0.2.0, H.264 that VHS wrote). The Zero class is expected to drop
  frames at 1080p, and after 2 s of drops the notice "This board drops frames at this size." shows; HEVC on the Zero 2 W
  and the Pi 3A+ was not measured. Hardware decode is P2.
- RPI52 has no wired audio output: playback there is silent unless a USB or Bluetooth output exists.
- Mounting a drive needs the `udisks2` package and a session allowed to mount (an ssh login is refused). A copy of 4 GiB or
  more to a FAT drive is refused (it is only possible with Split long scenes off).
- The hidden keys `split_mib`, `min_free_mb`, `camera_id`, `camera_name` and `camera_sizes` are changed by editing `settings.json`.
- **Cameras found**: UVC cameras (the `uvcvideo` driver, video index 0, or a `/dev/v4l/by-id/...-video-index0` link). A platform or ISP camera that is not `uvcvideo` (a Raspberry Pi CSI camera) is not listed: it sends raw formats, and VHS has never opened those nodes. The kernel's front / back hint (`V4L2_CID_CAMERA_ORIENTATION`) is read when a UVC camera exposes it; the FZ-M1's two cameras do not.
