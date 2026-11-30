# System Monitor: development notes

Back to the [app page](../README.md).

## Background

System Monitor is a live, read-only look at the board or PC it runs on: CPU load per core, temperature, frequency,
memory, storage, network, processes and the **power supply** (on a Raspberry Pi: under-voltage and throttling from the
firmware's flags, in plain words; on a laptop or tablet: the **battery**). It is a full-screen touch app made for the
deck's small screen (Pi Zero 2 W, 640x480) and works the same on the Pi 3A+ (800x480, touch only), the Pi 5, the
HackBerry CM5 and, from 0.2.6, on x86-64 PCs (amd64 package; tested with fixtures of a Panasonic FZ-M1 tablet). It
changes nothing on the system: no kill, no writes except its own one-line settings file.

Kind: a native `cp0_lvgl` app (kind A of the [guidelines](../../../docs/APP-GUIDELINES.md)), because it has its own
pages, live charts and must be complete by touch and by keys; no existing program fits the small screen.

## Build and test

In WSL (the launcher build tree `~/zero7/launcher` with its SDK; see `../_common/build_app.sh -h`):

```sh
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/system-monitor/build.sh host           # tests + scenes
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/system-monitor/build.sh all --strict   # + aarch64 binary
python3 tools/make_registry.py --only system-monitor --out <a folder outside packages/>       # a local .deb
```

* `src/core/`: no LVGL. `parsers` (stat, meminfo, loadavg, uptime, net/dev, route, wireless, `iw` link, diskstats,
  mounts, thermal, cpufreq, `get_throttled`, voltages, firmware version, `/proc/<pid>/stat`, model, OS, serial,
  cpuinfo; the sampler's ones scan in place, no allocation), `stats` (history ring and its binning, counter rates,
  process table and top-N, chart scales), `power` (temperature state, flag tracker, the wording), `grid` (the
  overview's tile placement and the focus moves, pure geometry), `source` (the system, or a fixture folder),
  `command` (one command with a timeout), `sampler` (the thread), `settings`, `monitor_core` (navigation, the tiles'
  and every page's texts).
* `src/ui/`: `monitor_app` (pages on `cp0::ui::Page`, their lists on `cp0::ui::CompactList`, Sampling on
  `cp0::ui::Roller`), `overview` (the tile grid), `panels` (the detail pages' `lv_chart` history chart and the
  Processes status line).
* `tests/`: unit tests (`test-system-monitor`, 812 checks) on `tests/fixtures/<board>/` (recorded `/proc` and `/sys`
  files of a Pi Zero 2 W, a Pi 3A+ with `throttled=0x50005`, a Pi 5 with a fan, NVMe and 16 kB pages, and an x86 tablet
  (`x86-fz-m1`: DMI, ACPI battery, x86_pkg_temp; its tree is the sysfs-root hook: `SYSTEM_MONITOR_FIXTURE=<folder>` reads
  every `/proc` and `/sys` path from a folder, so a tree recorded like these can be tried); two snapshots
  one second apart; a process table; a missing and a refused `vcgencmd`; the grid at the five sizes and the portrait
  ones, and every focus move); headless scenes in `tests/scenes` on the same fixtures with a scenario that makes the counters move
  (`SYSTEM_MONITOR_FIXTURE=<board>:<scenario>`: the deck at work, without vcgencmd, offline; the Pi 3A+ under-voltage;
  a hot Pi 5) at 640x480, 800x480, 720x720, 1280x720 and 1024x600, the notice under 640x480, a start without the
  launcher, and `portrait.scene` at 480x800, 480x640 and 800x1280 (PDA mode: every page by touch, the ring by keys).
* Board protocol: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md).

The same fixture variable works on a board, for screenshots of a state that is hard to cause:
`SYSTEM_MONITOR_FIXTURE=/path/to/fixtures/pi-3a-plus:undervoltage /usr/share/APPLaunch/bin/system-monitor`.
