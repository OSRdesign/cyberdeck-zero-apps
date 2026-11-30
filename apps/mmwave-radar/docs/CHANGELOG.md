# mmWave Radar: changes and status history

Back to the [app page](../README.md).

## Changes

- 0.1.1: on the "No radar found" page, Connection Auto names Bluetooth: the hint "Plug the sensor in or switch on its
  Bluetooth: it is found by itself." and a Bluetooth line under TRIED (no module in range, module seen and retrying,
  not available, no radar chosen yet); USB keeps its texts. The 320x480 header follows the launcher's narrow portrait shell: a 40 px bar and the Esc 44x30 at the left
  edge with its tap area over the whole bar. 0.1.0 was built at a toolkit before that shell and drew a round Esc
  and a 56 px bar there (480x320 and the larger sizes are unchanged); the app's own copy of the rule is gone and the
  build stops on such a toolkit. A vertical drag that starts anywhere on the "No radar found" page or on the Sensor
  page scrolls it (the status block, a label, the page background, the Rescan button); before, only a drag that began
  on a button or a row did, because the page itself was not clickable and a press on its labels went to the screen.
  A tap on Rescan or a row still acts.
- 0.1.0: first version: Radar, Table, Graph and Sensor pages, listen-only detection, units, orientation,
  range and trails settings, 480x320 and 320x480 minimum layouts; the tall Radar page (plot, target list, distance
  strip), ring labels on the wedge's edge, the diagnostic log's marker file and its frame counters (empty, non-empty,
  identical; the latest target frame every 10 s); held (stale) targets of the LD2452 marked after 3 s, with the
  setting Hide held targets; the sensor driver seam (the LD2450 family is one driver, the LD2410 a stub) and the
  Sensor type setting (Auto, default, or a fixed driver); the diagnostic line gains `driver=<id>`; the HLK-LD2451
  driver (115200 baud, polar targets, per-driver quiet time and release time, Auto range up to 100 m); the Sensor type value of the LD2450 family reads `LD2452 / LD2450`;
  the Bluetooth LE transport for the HLK-LD2451 (listen-only: the 0xfff1 notifications only; discovery windows, the
  remembered radar, retries, clean disconnection) and the Connection setting (USB, default / Bluetooth / Auto); the
  package recommends `bluez`.
