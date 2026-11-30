# viz1090: development

Code, design, build and test notes. [Back to the README](../README.md). Rules for every app: [APP-GUIDELINES](../../../docs/APP-GUIDELINES.md).

## Kind of app

Kind of app ([guidelines](../../../docs/APP-GUIDELINES.md), section 1): the map is a **wrapped upstream program** (kind C:
viz1090 and readsb unchanged but for three constants, drawn through a small display bridge); the intro screen is a
**native app** on the launcher's `cp0_lvgl` (kind A), so that it has the launcher's header, Esc button, status strip,
lists and on-screen keyboard rule.

## Size and memory

* Memory: the intro screen ends before the map starts (it is a native app like the others of this repository: about
  13-15 MB while it runs, the launcher's report 024; not yet measured on a board for this one). The package is a
  6.7 MB download and 13.4 MB installed: the world map 5.7 MB, the intro 3.0 MB (LVGL and the launcher's widgets
  are linked in), readsb 2.5 MB, viz1090 1.2 MB, fonts 1.5 MB.

## Build and test

The package is built from upstream sources plus the files of [`build`](../build) (the map side, on a Raspberry Pi) and
[`src`](../src) (the intro screen, cross-built in WSL):

```
sh apps/viz1090/build/build_on_pi.sh            # on a Pi (Debian 13): viz1090, readsb, the bridge -> root/opt/viz1090
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/viz1090/build.sh all --strict
                                                # in WSL: the intro (root/opt/viz1090/vizsetup), unit tests, scenes
python3 tools/make_registry.py --only viz1090 --out <a folder outside packages/>
```

`build.sh host` runs the unit tests (`tests/test_core.cpp`: the NMEA sentences of a receiver with and without a fix,
the SDR id table on a fake sysfs, the airport list of the world map file, the settings file with its old keys and
unknown lines, the typed values, the recent list, the page texts, the package files) and the headless scenes of
`tests/scenes` at 640x480, 800x480, 720x720, 1024x600 and 1280x720 (480x320 for the notice) and, in portrait, 480x800,
480x640 and 800x1280, with the layout checks
of [`apps/_common/headless`](../../_common/headless/README.md) and a contact sheet per scene. The board protocol is
[`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md). `build_on_pi.sh --bridge-only` rebuilds only the bridge and the
scripts. `build/make_world.py` builds the world map from open data (it needs a PC). The files of `build/`, `src/`,
`tests/` and the documents are not part of the `.deb`; only `root/` is. The files in `build/` are described in
[build/README.md](../build/README.md), which also explains how to run another SDL2 program full screen the same way.
