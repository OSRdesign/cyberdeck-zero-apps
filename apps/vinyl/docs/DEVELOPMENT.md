# Vinyl: development

Code, design, build and test notes. [Back to the README](../README.md). Rules for every app: [APP-GUIDELINES](../../../docs/APP-GUIDELINES.md).

## Design

Kind: a native `cp0_lvgl` app (kind A of the guidelines): its own screens, touch and keys. The design is the owner-approved
drafts in [`docs/design`](design) (the `.dc.html` files; the boards of 0.2.0 and the Equalizer's of 0.7.0, from the full-UX canvas, in
[`docs/design/full-ux`](design/full-ux)): a cream panel in Cassette's family with its own teal accent, the record
sliding out of its square sleeve and turning while it plays.

### Texts for the owner to confirm

Written for 0.2.0 where the canvas has none (`docs/decisions.md`, "Design QA of 0.2.0, run 1"): the notice "Sleep timer
ended. Paused."; the Sleep timer page's status lines "Stops at the end of this track. The music fades out for its last 10
seconds." and "Stops at the end of this album or queue. The music fades out for its last 10 seconds." (the minute modes'
"Stops in 29:12. ..." is the canvas's); the Menu values "This track" and "This album"; the ReplayGain pick list's strip
"Track: every track as loud as the others. Album: an album keeps its own loudness steps. Files without ReplayGain tags
play as they are."; the Keys page's actions after the canvas's eight rows. Written for 0.7.0 (`docs/decisions.md`, "P2d" and "The Transition setting"): the Transition list's strip "Normal leaves a
short pause between tracks; Gapless none. Crossfade overlaps the end of a track and the start of the next." (the choices'
words are the owner's); the Preset list's strip "Moving a band makes the
curve Custom. Reset sets every band to 0 dB; Custom keeps your own."; the presets' values; the Equalizer's "Off" button.

## Build and test

```sh
wsl -e sh apps/vinyl/tests/run.sh               # the unit tests (-Werror) and the real-library fixtures
wsl -e sh apps/vinyl/build.sh host              # harness, unit tests, the scenes (qa* for the design QA, knock* for Knock-knock, qa-shares* for 0.8.0), sheets
wsl -e sh apps/vinyl/build.sh cross             # the arm64 binary; --arch amd64 for PCs
wsl -e sh apps/vinyl/tests/abi/run.sh [root]    # the hand-written FFmpeg / mpg123 / vorbisfile ABI against headers
python3 tools/make_registry.py --only vinyl --out <folder>    # a local .deb (not published)
python apps/vinyl/tools/make_icon.py            # the icon
wsl -e sh apps/vinyl/tools/mixer-probe/build.sh # vinyl-mixer-probe (arm64, amd64): a card's mixer as Vinyl sees and sets it
```

`vinyl-mixer-probe hw:CARD=<id> [--set PCT] [--selem-raw PCT] [--selem-db PCT] [--loop N] [--keep]` (on a board, Vinyl
stopped) lists the card's controls as Vinyl reads them and as alsa-lib's simple mixer (amixer) reports them, Vinyl's
choice and level, and with `--set` writes a level the way Vinyl does and reads the control back; the value from before
is put back at the end unless `--keep`. It is a board-probe tool, not part of the package.

The network-share tests (`tests/test_shares.cpp`) run a **fake helper**: a shell script the test writes into a temporary
folder and passes as the helper's path (`shares::ShareConfig::helper`; the app always runs
`/usr/libexec/cyberdeckzero/cyberdeckzero-share`, and no environment variable changes that). It speaks the helper's grammar,
answers what `FAKE_SHARE_REPLY` says after a line of sudo noise, and logs its arguments and what it found in a credentials
file (mode, line counts: never the password) to `FAKE_SHARE_LOG`. The scenes use `VINYL_DEMO_SHARES` (`1`, `queue`,
`missing`), `VINYL_DEMO_SHARE_REPLY` and `VINYL_DEMO_SHARE_FORM`: data, no helper, no prompt.

The scenes `qa-folders-line*` walk Music folders at 480x320, `qa-folders-reveal*` at every size with a drive whose long
name wraps the buttons, with drags in between; after `build.sh host`, `python3
tests/check_folders_line.py ~/cdk-build/vinyl/host/out` checks in their shots that the 480x320 buttons are on one line and
that the selected row is whole (the `browse` shots, taken after a drag, excepted).

Board protocol: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md).

## Screenshots

`screenshots/` holds the pictures the Store lists, rendered by the headless harness. 52 to 57 were rendered on
2026-11-30 at 0.8.2 (network folders, Add a network folder, About, Track actions, the Mount button) from a temporary copy
of the source with placeholder addresses (192.0.2.x) and a generic headset name; they replace 17, 23, 28, 42, 43 and 45. 57 (the Mount button) was rendered again on 2026-12-01 at 0.8.3, the same way.
