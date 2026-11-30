# VHS: changes

Version history, newest first. [Back to the README](../README.md).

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
