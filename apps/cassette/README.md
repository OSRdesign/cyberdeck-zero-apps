# Cassette (`cassette`)

A sound recorder for the cyberdeck with the look of a tape deck: it records from any USB sound card or headset (or a Bluetooth headset, on boards with a sound server) to WAV
(Broadcast Wave), FLAC or Ogg Opus files, shows a level meter with a target zone, adds software gain, starts on a timer,
trims, splits and merges takes, and plays them back with a 5x scan. Native fullscreen app on the launcher's `cp0_lvgl`, MIT, version 0.4.3 (not published yet; 0.4.2 is the published one),
category Tools. Plan: [launcher `docs/dev/tasks/016-cassette-recorder.md`](https://github.com/OSRdesign/cyberdeck-zero-launcher/blob/main/docs/dev/tasks/016-cassette-recorder.md); study: [launcher report 058](https://github.com/OSRdesign/cyberdeck-zero-launcher/blob/main/docs/dev/reports/058-sound-recorder-study.md).

- **Crash-safe.** A take is synced to the card every 10 s (5-30 s, setting) and its header is rewritten after every
  sync, so a power cut loses at most the audio since the last sync; the next start repairs the take (see
  [Crash safety](#crash-safety-and-repair)).
- **Private.** No cloud, no network: nothing leaves the board. The takes stay in `~/Recordings`.
- **Any USB sound card.** The card is found by its name and USB identity, never by its number (the number changes across
  reboots). The card's own level, auto gain and mute are shown when the card has them, and left as found otherwise.
- **Bluetooth headsets and speakers** through the board's sound server (PipeWire with pipewire-pulse, or PulseAudio):
  record from a headset at speech quality (16 kHz mSBC or 8 kHz CVSD, mono), play takes to headsets and speakers, monitor
  live over Bluetooth with the delay shown. Pairing stays in the launcher (Settings > Bluetooth); with launcher 0.10.1 or later the paired devices that are
  not connected are listed dimmed. A take is never
  continued from another microphone: a headset that disconnects ends and keeps the take. See the user guide's
  [Bluetooth](docs/USER-GUIDE.md#bluetooth) chapter.

## Documentation

- [`docs/USER-GUIDE.md`](docs/USER-GUIDE.md): the user guide (what you need, the recorder screen, recording, monitoring,
  playing, the list, the Edit page (trim and split), merging takes, settings, Bluetooth, files, crash safety,
  troubleshooting, limits), with pictures.
- [`docs/KEYS.md`](docs/KEYS.md): the keyboard map.
- [`docs/decisions.md`](docs/decisions.md): the owner's decisions recorded with the code (the playback VOLUME).
- [`docs/MAKING-SCREENSHOTS.md`](docs/MAKING-SCREENSHOTS.md): how to render the guide's pictures again after a change
  (`docs/make-doc-images.sh`).
- [`docs/PULSE.md`](docs/PULSE.md): the sound-server backend (PipeWire / PulseAudio through libpulse) for Bluetooth
  devices: design, events, threading, and what the controller and the UI use (developer note).

## Screenshots

All ten were rendered on a PC by the headless harness (`build.sh host`, version 0.4.0) from the UI's scenes on
their synthetic model (generated levels and takes, no sound hardware, the header clock frozen at 12:00). Real-board
captures (a HackBerry 720x720 and a Pi 3A+ in portrait) are in the user guide's "Screen sizes" section.
Each comes from a scene in `tests/scenes` (named below): the build writes its PNGs to
`<CDK_BUILD>/host/out/<scene>/<size>/`. The Store shows the same ten pictures, in this order.

| | |
| --- | --- |
| ![Recorder, 640x480](screenshots/01-recording-640x480.png) | ![Recorder, 480x320](screenshots/02-recording-480x320.png) |
| Recorder while recording: the meter in the target zone, CARD and SOFT, 640x480, rendered on a PC (`a-recording`) | Recorder while recording, 480x320, rendered on a PC (`a-recording`) |
| ![Recorder, 320x480](screenshots/03-recording-320x480.png) | ![Record countdown, 480x320](screenshots/04-countdown-480x320.png) |
| Recorder in portrait (PDA mode), 320x480, rendered on a PC (`a-recording`) | The record timer's countdown over the cassette window, 480x320, rendered on a PC (`c-countdown`) |
| ![Recordings, 480x320](screenshots/05-list-480x320.png) | ![Edit page, 640x480](screenshots/06-trim-640x480.png) |
| Recordings list with the free space and the five actions, 480x320, rendered on a PC (`i-list`) | The Edit page (trim and split): IN, OUT, two split points (one selected: REMOVE), the overview strip, 640x480, rendered on a PC (`j-trim`) |
| ![Edit page, 320x480](screenshots/07-trim-320x480.png) | ![Save box, 480x320](screenshots/08-save-480x320.png) |
| The Edit page in portrait, 320x480, rendered on a PC (`j-trim`) | The save box: three files from two split points, save as new files or replace the original, 480x320, rendered on a PC (`k-save`) |
| ![Settings, 320x480](screenshots/09-settings-320x480.png) | ![Card without a level control, 480x320](screenshots/10-nocard-480x320.png) |
| Settings in portrait: the card's own rows first, 320x480, rendered on a PC (`h-settings`) | A card without a level control: SOFT takes the full width, 480x320, rendered on a PC (`b-nocard`) |

## What it does

Four pages and four boxes:

- **Recorder** (the first page). The cassette window with two hubs that turn while the deck runs (no tape is drawn),
  the take's name on the label, in handwriting and nothing else (up to two lines for a long name; with no take loaded, at first start or after the last one is deleted, a blank cassette
  sits in the deck with an empty label, so REC only starts the hubs), the counter, the **Recordings** (L) and **Settings** (S) buttons beside it, the LED
  meter (15 steps over -40 to 0 dBFS, one bar per channel, peak hold, the PEAK lamp, the target zone from -18 to
  -6 dBFS marked on the scale), the **CARD** stepper (the card's own level, only when the card has a level control; the Mic boost is a Settings row) and
  the **SOFT** stepper (software gain 0 to +24 dB on top of the card's level, with a clip counter; SOFT takes the full
  width on a card without a level control), and the five deck keys REC, PLAY / PAUSE, STOP, REW and FWD. While a take
  plays, scans, is paused in playback or previews from the list, SOFT's place holds the **VOLUME** stepper instead (the
  playback volume of the output the take plays on, in percent, at the full width; the CARD stepper is hidden; see
  [Playback volume](#playback-volume)); STOP, REC or the end of the take bring CARD and SOFT back as they were. REW and FWD
  scan at 5x while held (or jump 5 s per tap, setting). The PLAY / PAUSE key shows the current state: PLAY latched while
  a take plays (also while REW / FWD is held), PAUSE latched while a take or a recording is paused, PAUSE unlatched while
  recording (what a press does), PLAY unlatched when stopped (the table is in [`docs/KEYS.md`](docs/KEYS.md)). Both hubs
  turn the same way, like a real cassette's: counterclockwise while recording and playing, counterclockwise at 3x for
  FWD, clockwise at 3x for REW (a 5 s jump turns them that way for about 300 ms), still when paused or stopped. The meter
  shows the live input level when idle and while recording; while a take plays or is paused it shows the played level on
  L and R instead (a mono take on both bars, the 5x cue while scanning; paused, the bars fall away; the PEAK lamp is the
  recording's clip warning and stays off). With the **Record timer** set (3, 10 or 20 s; default Off),
  REC starts a countdown over the cassette window instead: the meter stays live, a tap, STOP or Esc cancels it (nothing
  is written), at zero the take starts. Without a card the cassette window reads "No sound input found. Plug in a USB
  sound card or headset." and a card plugged in later is found by itself.
- **Recordings.** The takes in the folder, newest first, with their length and size; LOAD, RENAME, EDIT, MERGE and
  DELETE (which asks first). A take repaired after a power cut is marked as such. LOAD puts the take into the deck with a
  cassette animation (the old cassette, or the blank one, drops out, the new one falls in with a small bounce, the name is written onto the
  label in handwriting; 0.9 s, keys are ignored meanwhile but Esc) and PLAY then plays that take; it is dimmed while a
  take records. A double tap or Enter on a row previews the take, again on the same row stops the preview and rewinds it;
  closing the list stops it. Previewing never changes the loaded take.
- **Edit (trim and split).** The take as a waveform that scrolls under a fixed play marker (drag, a 0.1 s stepper or the keys),
  ZOOM from the whole take down to a 2 s window, a thin overview strip of the whole take, the IN and OUT handles and any
  number of numbered split points (a tap selects one and the SPLIT key becomes REMOVE). A chip at the waveform's top right
  (key F) switches its scale between TRUE (real level) and FIT (the take's loudest peak fills the panel, `FIT x8`: one gain
  per take, at most x64, none for a silent take; kept across launches). SAVE opens the save box.
- **Settings.** Input (the capture card, or a connected Bluetooth headset), Input level, Mic boost (a card with a "Mic Boost"
  control, such as the Panasonic FZ-M1's microphone: Off, +10, +20, +30 dB, for the input in use; the level row then shows the
  total; the recorder's CARD stepper stays the level), Auto gain (card) and Mic mute (card)
  (only when the card has those controls), Codec (WAV, FLAC and Opus, then six quick presets), Sample rate and Bit depth or
  Bit rate (Opus 16 to 128 kbps), each a picker with its estimated size per minute and the hours that fit in the free space (one the card or the
  libraries cannot record stays in the list dimmed with the reason, and a tap on it says "Not available: ..."; the Codec row shows the
  choice in use, "WAV (FLAC unavailable)" when the stored one cannot be used), Record timer, REW / FWD (Fast scan 5x or Jump 5 s), Channels
  (what the card records, read-only), Low cut 80 Hz, Limiter, Monitor and Monitor level (only when the card has a playback side or a
  Bluetooth headset is in play; see Live monitor), Monitor to (where Bluetooth is in play), Sync every (5, 10, 20, 30 s), Folder, File
  prefix, Take number (the number the next take gets; a page with the number large, -1 / +1, -10 / +10 and -100 / +100 steppers, Reset to 1
  and Set; Esc cancels; 1 to 9999), Auto-split (at 4 GiB, or Off: one RF64 file) and Output (the playback device, with Bluetooth
  headsets and speakers listed, when there is more than one). Every key of `settings.json` is listed in
  [`docs/SETTINGS.md`](docs/SETTINGS.md).
- **Live monitor.** Settings > **Monitor** (a switch, off by default) plays the microphone into the earphones of the same
  card while the recorder screen runs (idle with the live meter, the record countdown, recording, recording paused), with
  its own **Monitor level** (0 to 100 % in steps of 5, 50 % by default; dimmed while Monitor is off). Both rows appear
  only when the selected card has a playback side. It is for cards without a hardware sidetone (a cheap USB dongle, the
  UC02 headset): you hear yourself about 50 ms late, so the voice is clear but not instant. What you hear is what is
  recorded (after the DC blocker and SOFT gain, before nothing else), at the monitor level; the level never changes the
  recording. It never runs while a take plays, scans, is paused in playback or previewed from the list, and not while the
  Edit page is open: starting any playback closes the monitor first, stopping it brings it back. Leaving the app, a lost
  card and Esc close it. It cannot cost the take anything: the monitor reads a private copy through a lock-free ring that
  drops when it is full, and a monitor that fails or hangs only switches itself off (the info line says **Monitor
  unavailable**, for instance when another program holds the card's output); the recording goes on untouched.
  The **MON** lamp at the bottom left of the meter panel (under IN; on portrait and square screens the first lamp of the list at the right edge) shows whether the monitor is playing right now: lit
  green while it runs, dark with the switch off, while playback or the Edit page suspends it and after a failure. It is
  drawn only when the card has a playback side (where the Monitor rows exist) and is not a button.
  **Use headphones.** With speakers the microphone hears the monitor and you get an echo or a howl; that is why the
  monitor is off by default and never plays during playback. A headset such as the Jabra Evolve 65 has its own hardware
  sidetone: you hear yourself even with Monitor off, it is not an ALSA control and Cassette cannot change or switch it
  off; Monitor adds a second, delayed copy on top, so leave it off there. Over Bluetooth (setting **Monitor to**: the
  headset itself, a Bluetooth speaker or another output) the delay is larger and shown under the Monitor row (measured on the HackBerry: the same
  headset, call mode, shows about 0.1 s and felt about 0.25 s; a USB microphone to an A2DP speaker shows 0.18 s and felt about 0.2 s,
  "you will hear an echo"; other devices can be later, up to about 0.35 s).
- **Merge takes.** MERGE (key M) turns the list into merge mode on the same page: the takes are chosen in the order they
  should play (a numbered badge each; a tap again drops one and the rest renumber); the first take chosen decides what can
  join, every take that cannot be joined to it without converting it (another codec, rate, channel count or bit depth) is
  dimmed with the reason; a strip shows how many takes, their length and size. MERGE opens the merge box (the new take's
  name: the next take number with the first take's prefix; KEEP ORIGINALS or DELETE ORIGINALS, which asks once more), a
  progress box with CANCEL follows. WAV is copied and FLAC re-encoded, both sample exact; Opus packets are copied without
  re-encoding (each join adds a few ms, see [`docs/FORMATS.md`](docs/FORMATS.md#merging-takes)). The originals are deleted,
  when asked, only after the new take is written, synced and checked; a cancel or a power cut leaves them as they were.
- **Save box.** SAVE AS NEW FILES (the default: the original stays) or REPLACE ORIGINAL (asks once more; the original is
  deleted only after every result is written and synced). **Merge box** (KEEP ORIGINALS, DELETE ORIGINALS, CANCEL) and
  the merge's **progress box**. **Confirm box** for delete, replace and delete originals.

A short notice at the bottom of every page tells what happened (a take saved, the card unplugged, a save that failed
and why, an action refused while recording).

### Playback volume

While a take plays (also scanning with REW / FWD, paused in playback, or previewed from the Recordings list) the recorder
shows **VOLUME** in SOFT's place, at the full width, with the CARD stepper hidden: the same stepper, its - and + buttons,
and the keys `-` and `=` on every page (a level a press; held, the key repeats). It sets the volume of the **output the
take plays on**, the same model as Vinyl (its `docs/decisions.md`, "Volume levels fitted to each output"); it never
touches the input gain, and CARD and SOFT keep their values. STOP, REC or the end of the take bring CARD and SOFT back
exactly as they were; recording and the idle meter are unchanged.

- **A card without a sound server** (the deck, zero8, the Pi 3A+): the card's own playback control (`Master`, `PCM`,
  `Speaker`, `Headphone`, `Headset`, else another `... Playback Volume`; a microphone's loop-back such as the PCM2902's
  `Mic Playback Volume` is never taken), set by raw value; its switch mutes.
- **A Bluetooth speaker or headset, or the default output on a board with a sound server** (PipeWire / PulseAudio): the
  sink's own volume, the one `pactl` / `wpctl` show (so a headset keeps its level across a reconnect); the take's stream
  itself plays at 100 % with its own restore key.
- **An output with no volume control at all** (an HDMI output on a Lite board): Cassette's software volume over -60..0
  dB, applied to the samples it sends; at 100 % the take goes out bit for bit. The stepper reads the same percent.
- **Levels fitted to each output**: the top 60 dB of the output's real range at most, cut in levels about 2 dB apart,
  linear in dB (a USB DAC of -45..0 dB has 23 levels, 52 % is its middle -22.5 dB; an output with no known range, a
  Bluetooth sink, has 30 levels over -60..0 dB). "-" at the first level mutes and the stepper reads **Mute**; muted, "-"
  does nothing and "+" brings the level back. A level that is not known yet reads `--`.
- **The launcher's volume keys** stay the launcher's: they act on the system's default output, and when the take plays
  there the stepper follows them (the card's control is read every 0.3 s, a sink's level comes with the sound server's
  change events).
- **First use of an output**: the first time a take plays on an output and that output is silent (muted, or at the
  bottom of its range), Cassette sets it near 50 % (the owner's rule); after that the output keeps its own level. Each
  output Cassette has played on has an entry in `settings.json` (`playback_volume`, see
  [`docs/SETTINGS.md`](docs/SETTINGS.md)): the software volume and Cassette's own mute live there; an output with its
  own control keeps its level itself.
- Each set is written to the journal of the app (stderr): `[cassette] volume: set <output> step i/N P % target X dB ...`.

### Keys and touch

Every key also has its control on the screen; Esc is "back" everywhere (a box, a picker or a text field closes first;
on the recorder Esc ends the app, during the countdown it cancels the countdown). The header's Esc does the same.
The full map is [`docs/KEYS.md`](docs/KEYS.md).

| Page | Key | Does |
|---|---|---|
| Recorder | R | REC |
| | Space | PLAY / PAUSE |
| | X | STOP |
| | , (comma) / . (period) | REW / FWD: held, scan backwards / forwards at 5x |
| | L / S | the recordings list / the settings |
| | Esc | end the app (cancels a running countdown) |
| Every page | - / = (keypad - / +) | VOLUME down / up while a take plays, scans, is paused or previews (nothing otherwise) |
| Recordings | Up / Down | move the selection |
| | Enter | PREVIEW the selected take (again on it: stop and rewind) |
| | L | LOAD the selected take into the deck |
| | N / T / M / Delete | RENAME / EDIT / MERGE (merge mode) / DELETE (asks first) |
| | S | the settings |
| | Esc | back to the recorder |
| Merge mode | Up / Down, Enter | move; choose the take (the next number) or drop it |
| | M / Esc | MERGE (the merge box) / CANCEL (leave merge mode) |
| Edit page | Left / Right | move the marker 0.1 s (with Shift 1 s) |
| | Up / Down | zoom in / out |
| | I / O | SET IN / SET OUT |
| | Enter | SPLIT at the marker; REMOVE while a split flag is selected |
| | Tab | select the next split flag (the marker moves to it) |
| | F | waveform scale TRUE / FIT |
| | Space | PLAY |
| | S | SAVE (the save box) |
| | Esc | back to the list, nothing saved |
| Save, merge and confirm boxes | Left / Right, Tab | move between the buttons |
| | Enter | choose (without a move: SAVE AS NEW FILES, KEEP ORIGINALS in the merge box, CANCEL in the confirm box) |
| | Esc | cancel (the progress box: stops the merge) |
| Settings | Up / Down | move |
| | Enter, Right | change or open the row; on a slider row Left / Right step it |
| | L | the recordings list |
| | Esc | back (a choice list first, then the recorder) |

Text entry (rename, the file prefix) uses a Bluetooth or USB keyboard; the launcher's fallback keyboard appears only
when none is connected.

Names (the File prefix setting and RENAME): up to 24 characters of letters, digits, spaces, `-` and `_`, no space first
or last (spaces typed around a name are dropped), not starting with a dot. RENAME changes only that prefix; the take
number, date, time, part and edit suffix stay. The box shows `<used>/24` under the entry (grey, amber from 20, red at
24) and refuses more than 24. A refusal says its cause: `up to 24 characters`, `use letters, digits, space, - and _`,
`the name is empty`, or `this file is not a Cassette take and cannot be renamed` (a file that does not follow the take
name pattern).

## Files the app keeps

- `~/Recordings/` (setting Folder): the takes, `<prefix>_<take>_<YYYYMMDD-HHMM>.wav` (prefix `take` by default, for
  example `take_006_20261108-1105.wav`; a prefix may hold spaces: `my band_006_20261108-1105.wav`). The take number counts up and never repeats, even after a delete (Settings > Take number moves the
  next number to any value from 1 to 9999: only the next take changes, existing files are never renamed; a number
  that the same prefix already uses in the folder is skipped, so the next free one is taken and the row shows it). The
  number has at least 3 digits (`007`) and grows past 999 (`1000`); the counter is the file `.take-counter` in the folder. The date reads `nodate`
  until the clock has been set (the boards have no clock that runs while they are off: a wrong date in a name is worse
  than none). A trim or a split is named after its source plus the next free number (`take_006_20261108-1105-1.wav`,
  `-2.wav`, ...; a FLAC or Opus take's results keep `.flac` / `.opus`); a trim saved with REPLACE ORIGINAL keeps the
  original's name. A merged take is named like a new take: the next take number, the first take's prefix, the date and
  time of the merge, the takes' extension.
- `~/Recordings/.journal/<take>.json`: one small journal per take, open while it records (see below).
- `~/Recordings/<take>.wav.peaks` (`.flac.peaks`, `.opus.peaks`): the waveform overview of a take, built once when the
  Edit page first opens it (a FLAC or Opus take is decoded for it, with a progress bar) and checked against the take's
  size and time on every use.
- `~/.config/cassette/settings.json`: the settings, and per card its level, auto gain and mute, re-applied at every
  start (the card's mixer resets at every reboot). Written atomically. Delete it to reset.

## Crash safety and repair

The capture thread fills an 8 s ring buffer and never waits for the card; a writer thread drains it to the file in
large blocks, calls `fdatasync` every sync interval and then rewrites the header sizes, so the file on the card is a
valid WAV up to the last sync at any moment. The take's journal says "open" while it records and "closed" when it
ends. At the next start the app looks for takes whose journal is still open, and for WAV files in the folder whose
header still holds placeholder sizes, and rewrites their header sizes from the real file length (a partial last frame
is cut off). The audio itself is never rewritten. Repair is safe to interrupt: running it again finishes the job. The
take is then marked **repaired** in the list.

Trim, split and replace write each result to a temporary file, sync it and rename it into place: a crash at any point
leaves either the original or the finished result, never half a file. A merge does the same with its new take (and
deletes the originals, when asked, only after it is in place and checked). The writer stops a take cleanly, with a notice,
when the free space falls under 200 MB or the card is unplugged. A take that reaches 4 GiB continues in a new file
(Auto-split, default) or becomes one RF64 file (Auto-split Off).

## Requirements

A screen of at least 480x320 (portrait 320x480 in PDA mode), a USB sound card, a USB headset or a board's own input
(or a Bluetooth headset on a board with a sound server),
and the user in the `audio` group (the images add the first user to it; else `sudo usermod -aG audio $USER`, then log
out and in). CyberdeckZero Launcher with full-screen app support. Packages: `libstdc++6, libgcc-s1, libfreetype6, libinput10, libxkbcommon0`,
`libasound2t64 | libasound2` (the ALSA library: it is opened at run time, never linked) and the codec libraries `libopus0`,
`libopusenc0` and `libflac14 | libflac12t64 | libflac12` (also opened at run time, see Formats) and `libpulse0` (the
sound server's client library, for Bluetooth; opened at run time, only when PipeWire or PulseAudio runs). When a sound
server holds the card, the app falls back to the server's ALSA device. arm64 and amd64.

Bluetooth needs a sound server: PipeWire with pipewire-pulse (the desktop boards, such as the HackBerry) or PulseAudio.
The Lite boards (zero8, Pi 3A+, the deck) have none today: Cassette says "Bluetooth audio is not set up on this board"
and records from USB as before.

The app records at the card's own sample rate: 48000 Hz, else 44100 Hz, else the highest rate the card offers at or below
48000 Hz (a USB headset in its call profile records 16000 Hz only), and only when every offered rate is above 48000 Hz the
lowest one. A card that offers no rate at all is refused. The take, its header, the counter and the lengths all use that
rate; playback on an output that does not play the take's rate goes through ALSA's own conversion (`plughw:`) at the right
speed. Through the sound server the take is S16 at 48000 Hz.

## Install

Settings > Apps (category Tools). By hand: `sudo apt install ./cassette_0.4.2_arm64.deb` (apt fetches the codec libraries; plain `dpkg -i` needs them already installed).

The package also installs `/usr/share/APPLaunch/bin/cassette-probe`, a listen-only command line tool for the board
tests: it lists the capture cards, what each offers and its mixer controls, then opens each card (or the one given
with `--card NAME_OR_BY-ID_PATH`) for 2 s (`--seconds N`) and counts the frames, including the sound-server fallback.
It writes no file and changes no setting; `--no-open` only lists. `cassette-probe --server` lists the sound server's
sources, sinks and Bluetooth cards instead (rate, Bluetooth address, kind, monitor flag, the card's active profile and
whether music mode is available; `--card bt:<MAC>` for one device); it opens no stream and never starts a server.

## Known limits

- FLAC and Ogg Opus takes need their decoder library to play, preview, scan and trim (see Formats below): a take
  whose library is missing is refused with a notice.
- No background recording (plan 016, D10): the app owns the screen while it records, and leaving it stops the take
  safely. `X-Background` is not set; this is revisited when multitasking is switched on.
- Playback plays the app's own takes (WAV, FLAC, Ogg Opus) through the card's playback side when it has one, else the
  default device.
- The record timer makes no sound.
- **Bluetooth:** a headset records speech quality only (16 or 8 kHz mono, its call link); some headsets connect but send
  no microphone audio (the Beats Fit Pro: connects, opens no call-audio link and gives a silent source, observed with a probe on the HackBerry;
  Cassette's notice for it, "The headset is connected but sends no sound.", is covered by the unit tests and was not run on the hardware, B32);
  only one music (A2DP) device at a time on the HackBerry (the second gets call quality only); the Lite boards need a
  sound server first (they have none today); LE Audio is not supported (our radios are Bluetooth 5.0 or older). The monitor
  delay shown is Cassette's own figure without the headset's link: measured B30 (same headset, call mode) about 0.1 s shown, about 0.25 s felt;
  B31 (USB microphone to an A2DP speaker) 0.18 s shown, about 0.2 s felt; other devices are not measured.
- Not yet measured on a board: the animation cost on a Pi Zero 2 W and the behaviour of every card (board tests,
  [`tests/BOARD-TESTS.md`](tests/BOARD-TESTS.md)).

## Formats

WAV (Broadcast Wave) is the default. FLAC (lossless) and Ogg Opus (small) are the other two choices.
The recorder writes them, crash-safe like WAV (a take cut by a power loss is repaired at the next start), when the
choice in Settings (Codec, Sample rate and Bit depth / Bit rate, Bit depth only on a card that records both 16 and 24-bit; stored in `~/.config/cassette/settings.json` as
`"format": "wav"`, `"flac"` or `"opus"`, the optional `"format_preset"` (`speech24`, `speech32`, `music64`, `music128`),
`"rate"` in Hz and `"quality"`: 16 or 24 bits, or 16 to 128 kbps for Opus) is one the card and the libraries allow;
otherwise it records WAV. Takes are named `.flac` / `.opus`, the list shows WAV, FLAC or OPUS in each row, and the take
numbers run on across formats. They load, play, preview, scan at 5x both ways, jump 5 s, show their waveform on the
Edit page and are trimmed and split like WAV takes; the results keep the take's format (FLAC: decoded and encoded
again, lossless and exact to the sample; Opus: the packets are copied, no second round of lossy coding, exact to the
sample). Each of the three rows opens a picker with an estimated size per minute for every entry at the other two choices (the
footer of the page says which: "Sizes for FLAC, 16-bit, this card"; without a sound input there are no sizes), a one-line
description and how many hours fit in the recordings folder's free space; the Codec picker lists WAV, FLAC and Opus, then six quick presets;
Opus is dimmed on a card that cannot record at 8, 12, 16, 24 or 48 kHz; nothing can be changed while a take records. Sizes read like this:

| Format | Size per minute at 48 kHz mono 16-bit | Records with | Plays, trims and merges with |
|---|---|---|---|
| WAV | 5.76 MB (exact) | nothing | nothing |
| FLAC, level 5 | about 1.7 MB (speech; 27-41 % of WAV measured, music about half) | `libflac14` (or `libflac12t64`) | the same |
| Opus 24 / 32 kbps, speech | 0.18 / 0.24 MB | `libopusenc0` (pulls `libopus0`), a card at 8, 12, 16, 24 or 48 kHz | `libopus0` (trim and merge: nothing) |
| Opus 64 / 128 kbps, music | 0.48 / 0.97 MB | `libopusenc0` (pulls `libopus0`), a card at 8, 12, 16, 24 or 48 kHz | `libopus0` (trim and merge: nothing) |

The package depends on these libraries (`libopus0`, `libopusenc0`, `libflac14 | libflac12t64 | libflac12`), so the
Store installs them with Cassette. They are opened at run time: if one is removed the app still records and plays WAV,
the other rows say which package is missing, and a FLAC / Opus take whose library is missing is refused with a notice (`This take cannot be played: FLAC
not installed (libflac14)`). Opus is not offered on a 44.1 kHz-only card (Cassette does not resample). Metadata goes into
Vorbis comments (the take name, the date when the clock is set); trim and split copy them. Design, measurements, the
status and the next steps: [`docs/FORMATS.md`](docs/FORMATS.md).

## Privacy

The recordings are private: the app has no network code, sends nothing anywhere and keeps the takes in the folder you
chose. Its test fixtures are synthetic (generated tones, noise and hand-built truncated files); no real recording is
part of this repository.

## Screen layouts

The recorder page has four layouts, chosen from the screen's shape; the other pages (settings, list, edit, boxes) keep
the landscape board scaled on a square screen.

| Screen (width / height) | Layout |
|---|---|
| portrait (height above width, the narrow PDA shell), 320x480, 480x800 | portrait: counter row with the info box, meter panel, steppers, keys |
| landscape, 480x320, 640x480, 800x480 | landscape: window left, meter panel and buttons right, info strip, steppers, keys |
| **square: width / height from 0.9 to 1.1 (both included), such as the HackBerry's 720x720 and 480x480** | **square: one column, see below** |

The square layout is the 720x720 mockup scaled by screen width / 720 (the toolkit's header takes the top 64 px): the
cassette window 498x260 with the cassette drawn at 2.3x (459x239) and no OPEN word; under it the counter, the
Recordings and Settings buttons and the info box (the codec and rate, for Opus with the bit rate, and the REC lamp over the time left; the take's name is on the cassette label); the LED
meter panel across the full width, thin (24 px bars, the scale on one row, TARGET right of its bracket, PEAK under IN, MON / LIM /
LOW CUT as a list at the right), as tall for one channel as for two (L over R; one channel sits centred in it, so nothing below ever moves); CARD and SOFT side by side (CARD hidden when the card has no level
control, SOFT then takes the full width); the five keys across the full width. Left and right margins are equal
everywhere, all gaps 12 px, what is left over stays under the keys. A control row is never lower than the toolkit's touch
target: where the panel's density asks for more than the mockup's 58 / 72 px (a 10 px/mm panel wants 70), the window
gives the height and the cassette scales to fit. MON, LIM and LOW CUT ("CUT" where the label does not fit) are one list of three lamps at the right edge of the meter panel, as in
portrait (LIM and LOW CUT are lit when the switches in Settings are on, a grey dot with a dimmed label otherwise, like MON while
the monitor is off; all three the same size, the bars kept clear of them: where the screen's rounding would bring the last step
nearer the dots than 6 design px the steps are drawn narrower, the scale and TARGET follow; landscape has them in the info strip), and
PEAK is at the panel's bottom left.

## The code

- `src/core/` (no LVGL, unit tested on a PC, a fake for every system call): `alsa/` (libasound through `dlopen`, card
  enumeration by name and by-id, the open policy with the sound-server fallback, the capture thread, the mixer
  controls; `tools/probe_main.cpp` is `cassette-probe`), `ring`, `wav` (WAV / BWF / RF64 header), `writer`, `journal`,
  `repair`, `dsp/` (meter, gain, DC blocker, low cut, limiter), `takes/` (naming, the take list, settings), `edit/`
  (the peak overview, trim and split), `playback/`, `app/` (the controller: the five-key state machine and the timer),
  `pulse/` (the sound-server backend: libpulse through `dlopen`, capture and playback streams on an exact device, the
  Bluetooth input and output models, the summary report of `cassette-probe --server`; [`docs/PULSE.md`](docs/PULSE.md)).
- `tools/pulse_capture_test.cpp`: `pulse-capture-test`, a board CLI for the sound-server backend (not packaged).
- `src/ui/`: the pages, the cassette window, the meter, the steppers, the boxes, the layout fitting.
- `src/bind/`: the controller bound to the UI (the view mapping, the actions, the worker thread).
- `src/demo/`: the scripted sound system of the bound scenes and of `CASSETTE_DEMO=1` (no sound hardware).

## Build and test

```sh
wsl -e sh <repo>/apps/cassette/tests/run.sh             # the core tests (no LVGL)
wsl -e sh <repo>/apps/cassette/tests/<suite>/run.sh     # alsa, app, bind, codec, dsp, edit, playback, pulse, takes, ui
wsl -e sh <repo>/apps/cassette/build.sh host            # UI and binding tests + the headless scenes
wsl -e sh <repo>/apps/cassette/build.sh cross           # arm64 binary and cassette-probe into root/
wsl -e sh <repo>/apps/cassette/build.sh cross --arch amd64   # amd64 binary and cassette-probe into root.amd64/
python3 tools/make_registry.py --only cassette --out <dir outside the repo>   # a local package, no registry
python apps/cassette/tools/make_icon.py                 # the icon
```

Eleven test suites: the core (ring, WAV header, writer, journal, repair, a writer killed at random points), alsa (a
scripted ALSA: busy fallback, unplug, overruns, two cards, index change), codec (the FLAC and Opus encoders and decoders, see
[`docs/FORMATS.md`](docs/FORMATS.md)), dsp, takes, edit (trim and split compared
byte for byte, a killed editor, merges of every format with a kill at every step), playback, app (the controller), ui,
bind and pulse (the sound-server backend on a scripted server: device loss, moves, silence, threads; plus the libpulse
ABI check and a real-server smoke test, see [`docs/PULSE.md`](docs/PULSE.md#tests)). `build.sh host` also runs the scenes:
the UI's own on its synthetic model (`tests/scenes`) and the bound app on the scripted sound system
(`tests/bind/scenes`), at 480x320, 320x480, 640x480, 720x720 and 480x480 (`sq720-*`, `sq480-*`, `sqd-*`) and further sizes, with the layout checks; the PNGs land in
`$CDK_BUILD/host/out/<scene>/<size>/`. Builds run from a WSL native-filesystem LF copy with fresh build folders
(`CDK_BUILD`, `LVBUILD`). Board protocol: [`tests/BOARD-TESTS.md`](tests/BOARD-TESTS.md).

## Credits and licences

Our code, MIT, written from scratch from the published format documents (EBU Tech 3285 Broadcast Wave, EBU Tech 3306
RF64) and the ALSA library's API documentation. Linked: `cp0_lvgl` of the CyberdeckZero launcher (MIT) and LVGL (MIT);
the fonts Montserrat and JetBrains Mono (SIL OFL 1.1) are the launcher's, read at run time and not shipped in the package. One font is compiled into
the binary: the handwriting of the cassette label is Caveat SemiBold (Copyright 2014 The Caveat Project Authors,
<https://github.com/googlefonts/caveat>, SIL OFL 1.1, no Reserved Font Name; licence text in
[`src/ui/fonts/OFL-Caveat.txt`](src/ui/fonts/OFL-Caveat.txt), regenerated by
[`tools/make_handwriting_font.sh`](tools/make_handwriting_font.sh)). The ALSA library
(alsa-lib, LGPL-2.1-or-later), the codec libraries (libFLAC, libopus and libopusenc, BSD-3-Clause) and libpulse
(LGPL-2.1-or-later) are opened at run time from the system, neither linked nor shipped; the package depends on them. Since 0.3.1 the
package's `copyright` file names them, with the system libraries the binaries link (FreeType, libinput, libxkbcommon, libstdc++, libgcc).

## Changes

- 0.4.3 (not published yet): the launcher clipboard. Built at the new launcher pin (`ee524a5`, #216): the text box (RENAME
  and Settings > File prefix) gets text selection (Shift+arrows, double tap for a word), Ctrl+A / C / X / V and, after a
  tap with a finger in the field, a handle and a Copy / Paste bubble, from the shared text field; no change in the app's own
  code. Copy and paste need a launcher with the clipboard (0.10.12 or later); on an older one they do nothing. The 24
  character limit and the name rules are unchanged (a paste is cut at 24). Board test OK (owner, 2026-11-29).
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the `a19b03ee` build is not board tested.
- 0.4.2 (published 2026-11-21): **CARD gain fix**: the card's level (CARD on the recorder, Settings > Input level) no longer
  sticks at the minimum on a card whose mixer reports a control step as wide as its range (the Panasonic FZ-M1's Input level);
  a step is used only when the range holds at least two. The recorder shows the **CARD** stepper with the card's level again on
  every card, as in 0.4.0 (the level alone; the total with the boost is the Input level row's second line); the Mic boost is the
  Settings row only (the 0.4.1 MIC BOOST stepper is removed). The journal shows the control's range and step and the raw value
  asked. Tested on the FZ-M1 (board tests B45, B46); other boards not tested for this version. See [`docs/decisions.md`](docs/decisions.md).
- 0.4.1 (published 2026-11-21): **Mic boost** for cards that have one (the Panasonic FZ-M1's integrated microphone: Off, +10,
  +20, +30 dB, remembered per card, following the input in use): on the recorder a **MIC BOOST** stepper takes CARD's slot for
  such a card, and Settings has a **Mic boost** row; the card's level stays in Settings > Input level. Cards without a boost show
  CARD as before. The card level goes through the sound server's source of the card (pactl) when a server answers, read back from
  the card (a level the server does not land on exactly is written to the card directly); the card's gain controls are read
  again every 1.5 s so a value changed elsewhere shows, and every change is logged (`[cassette] card mixer ...`, with what the
  UI asked and what the server did). On the FZ-M1 the MIC BOOST stepper works (board test B45); the card's level still did not
  respond through that tablet's PulseAudio (cause not found, B46 open), which is why the boost is shown on the recorder. See
  [`docs/decisions.md`](docs/decisions.md).
- 0.4.0: a playback **VOLUME** stepper in SOFT's place while a take plays, scans, is paused or
  previews (CARD hidden, the full width), keys `-` and `=` on every page; it sets the playback output's own volume in levels
  fitted to that output (Vinyl's model): a card's playback control, a sound server's sink (Bluetooth included), or Cassette's
  software volume where the output has none; a silent output is set near 50 % the first time a take plays on it; one
  `playback_volume` entry per output in `settings.json`. See [Playback volume](#playback-volume) and
  [`docs/decisions.md`](docs/decisions.md).
- 0.3.1: the package's copyright file names the libraries Cassette uses; no functional change. See
  [`docs/RELEASE-0.3.1.md`](docs/RELEASE-0.3.1.md).
- 0.3.0: Bluetooth audio: record from a Bluetooth headset (16 kHz mSBC or 8 kHz CVSD, mono), play to Bluetooth headsets and speakers, live
  monitor over Bluetooth (Monitor to row, delay shown), headset reconnects handled, paired devices that are not connected listed (launcher
  0.10.1 or later), `cassette-probe --server`; the package now depends on `libpulse0`. Boards without a sound server are unchanged. See
  [`docs/RELEASE-0.3.0.md`](docs/RELEASE-0.3.0.md).
- 0.2.0: MERGE, the recordings list's fifth key (key M), joins takes of one format (WAV, FLAC, Opus) into one new take in the order
  chosen, in merge mode on the list page: WAV is copied sample exact, FLAC is decoded and re-encoded without loss, Opus packets
  are copied into one stream (a seam of 12 to 20 ms at each join; with the music presets it can be heard as a blip). See
  [`docs/RELEASE-0.2.0.md`](docs/RELEASE-0.2.0.md). The HackBerry photo in the user guide is a fresh capture while recording.
- 0.1.0: first version: recorder, recordings list, Edit page (trim and split, with a TRUE / FIT waveform scale), settings,
  save and confirm boxes; WAV / BWF takes with journal and repair; FLAC and Ogg Opus takes (Codec, Sample rate and Bit
  depth / Bit rate pickers, trim and split of all three); live Monitor and the MON, LIM and LOW CUT lamps; take number
  page; format tags in the list; meter with target zone, software gain, record timer, playback with 5x scan; 480x320 and
  320x480 minimum layouts and a square layout for 720x720 and 480x480; `cassette-probe` in the package. Cards that record at other rates than 48000 or 44100 Hz
  (16000 Hz speech headsets) are opened at their own rate. The PLAY / PAUSE key shows the current state (PLAY latched
  while playing, PAUSE latched while paused); both hubs turn the same way (3x for REW / FWD, clockwise for REW); the
  meter shows the played level while a take plays. The recordings list has LOAD (the take goes into the deck with a
  cassette animation, PLAY plays it; the name on the cassette label is handwriting, Caveat SemiBold) and a preview that
  stops on a second double tap; a paused take reads PAUSED in the strip.
