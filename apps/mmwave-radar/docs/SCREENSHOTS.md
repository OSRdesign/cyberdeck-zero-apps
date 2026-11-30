# mmWave Radar: screenshots

Back to the [app page](../README.md).

## Screenshots

All ten were rendered on a PC by the headless harness (`build.sh host`, version 0.1.1) over the scripted ports and
radios (`MMWAVE_DEMO`, synthetic targets, no sensor); real-hardware captures will replace them. Each comes from a scene
in `tests/scenes` (named below): the build writes its PNGs to `<CDK_BUILD>/host/out/<scene>/<size>/`. The Store shows
the same ten pictures, in this order. The last one, the Bluetooth list (2026-11-30), uses placeholder module names and
signal levels from a temporary copy of the scripted radios.

| | |
| --- | --- |
| ![Radar, 640x480](../screenshots/01-radar-640x480.png) | ![Radar, 480x320](../screenshots/02-radar-480x320.png) |
| Radar page, three targets with trails and speed arrows, 640x480, rendered on a PC (`b-radar-three`) | Radar page, 480x320 at the small panel's 6.1 px/mm, rendered on a PC (`o-board-density`) |
| ![Radar, 320x480](../screenshots/03-radar-320x480.png) | ![Table, 480x320](../screenshots/04-table-480x320.png) |
| Tall Radar page with the T1-T3 list, 320x480 at 6.1 px/mm, rendered on a PC (`s-tall-three`) | Table page, the sensor's own units, 480x320 at 6.1 px/mm, rendered on a PC (`o-board-density`) |
| ![Graph, 640x480](../screenshots/05-graph-640x480.png) | ![Sensor, 320x480](../screenshots/06-sensor-320x480.png) |
| Graph page, distance and speed over 30 s, 640x480, rendered on a PC (`e-graph`) | Sensor page, link status and frame counts, 320x480 at 6.1 px/mm, rendered on a PC (`o-board-density`) |
| ![No radar found, 480x320](../screenshots/07-notfound-480x320.png) | ![Held target, 640x480](../screenshots/08-held-radar-640x480.png) |
| No radar found with Connection Auto: the hint names Bluetooth, 480x320, rendered on a PC (`z5-auto-nomodule`) | A held target: T2 dimmed with the `held` label, 640x480, rendered on a PC (`t-held`) |
| ![LD2451 table, 480x320](../screenshots/09-ld2451-table-480x320.png) | ![Bluetooth list, 640x480](../screenshots/11-ble-list-640x480.png) |
| LD2451 Table: an approaching target, its speed signed (`-111` cm/s), 480x320, rendered on a PC (`w-ld2451-approach`) | The Bluetooth list: the radars in range, a tap connects one, 640x480, rendered on a PC (`z1-ble-list`) |
