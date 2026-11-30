# VHS: development

Code, design, build and test notes. [Back to the README](../README.md). Rules for every app: [APP-GUIDELINES](../../../docs/APP-GUIDELINES.md).

## Design

Phase P1 of the launcher repo's report 062. Kind: a native `cp0_lvgl` app (kind A of the guidelines): its own screens,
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

`docs/img/` holds frames cut out of the headless harness's contact sheets (fake camera): the capture, recording and
settings frames from the 0.1.2 camera chooser sheets; the Scenes, options and playback frames from the 0.1.1 square
layout sheets. The app has no `screenshots/` folder, so the Store lists none.
