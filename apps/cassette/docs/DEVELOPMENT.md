# Cassette: development

Code, design, build and test notes. [Back to the README](../README.md). Rules for every app: [APP-GUIDELINES](../../../docs/APP-GUIDELINES.md).

## Plan and study

Native fullscreen app on the launcher's `cp0_lvgl`.
Plan: [launcher `docs/dev/tasks/016-cassette-recorder.md`](https://github.com/OSRdesign/cyberdeck-zero-launcher/blob/main/docs/dev/tasks/016-cassette-recorder.md); study: [launcher report 058](https://github.com/OSRdesign/cyberdeck-zero-launcher/blob/main/docs/dev/reports/058-sound-recorder-study.md).

## Developer notes

- [`docs/PULSE.md`](PULSE.md): the sound-server backend (PipeWire / PulseAudio through libpulse) for Bluetooth devices.
- [`docs/FORMATS.md`](FORMATS.md): the recording formats.
- [`docs/MAKING-SCREENSHOTS.md`](MAKING-SCREENSHOTS.md): how to render the guide's pictures again (`docs/make-doc-images.sh`).

## Store screenshots

The ten pictures of `screenshots/` come from the headless harness (`build.sh host`, version 0.4.0), from the UI's scenes
on their synthetic model (generated levels and takes, no sound hardware, the header clock frozen at 12:00). Each comes
from a scene in `tests/scenes`: the build writes its PNGs to `<CDK_BUILD>/host/out/<scene>/<size>/`. The Store shows the
ten in this order: `a-recording` (640x480, 480x320, 320x480), `c-countdown`, `i-list`, `j-trim` (640x480, 320x480),
`k-save`, `h-settings`, `b-nocard`.

## The probe tool

The package also installs `/usr/share/APPLaunch/bin/cassette-probe`, a listen-only command line tool for the board
tests: it lists the capture cards, what each offers and its mixer controls, then opens each card (or the one given
with `--card NAME_OR_BY-ID_PATH`) for 2 s (`--seconds N`) and counts the frames, including the sound-server fallback.
It writes no file and changes no setting; `--no-open` only lists. `cassette-probe --server` lists the sound server's
sources, sinks and Bluetooth cards instead (rate, Bluetooth address, kind, monitor flag, the card's active profile and
whether music mode is available; `--card bt:<MAC>` for one device); it opens no stream and never starts a server.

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
  Bluetooth input and output models, the summary report of `cassette-probe --server`; [`docs/PULSE.md`](PULSE.md)).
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
[`docs/FORMATS.md`](FORMATS.md)), dsp, takes, edit (trim and split compared
byte for byte, a killed editor, merges of every format with a kill at every step), playback, app (the controller), ui,
bind and pulse (the sound-server backend on a scripted server: device loss, moves, silence, threads; plus the libpulse
ABI check and a real-server smoke test, see [`docs/PULSE.md`](PULSE.md#tests)). `build.sh host` also runs the scenes:
the UI's own on its synthetic model (`tests/scenes`) and the bound app on the scripted sound system
(`tests/bind/scenes`), at 480x320, 320x480, 640x480, 720x720 and 480x480 (`sq720-*`, `sq480-*`, `sqd-*`) and further sizes, with the layout checks; the PNGs land in
`$CDK_BUILD/host/out/<scene>/<size>/`. Builds run from a WSL native-filesystem LF copy with fresh build folders
(`CDK_BUILD`, `LVBUILD`). Board protocol: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md).
