# mmWave Radar: changes and status history

Back to the [app page](../README.md).

## Changes

- 0.1.2: full resolution from a Bluetooth bridge that offers it. A module whose data service 0xfff0 also has the
  characteristic 0xfff3 with the Notify flag (a homemade CYD radar: an ESP32 board with an HLK-LD2452 sending the raw
  LD2452 / LD2450 frames `AA FF 03 00 ... 55 CC`, millimetres and cm/s, about 19 a second; from a patch from the CYD
  radar project, reworked here) is subscribed on 0xfff3 and read by the LD2450-family decoder (Sensor type Auto or
  LD2452 / LD2450; **not** LD2451, use Auto with a CYD). 0xfff1 (the LD2451 frame: whole metres, whole km/h) is the
  fallback when 0xfff3 cannot notify or its subscription fails, and a real HLK-LD2451 (no 0xfff3) is unchanged. The
  choice is one tested function (`ble_plan_notify`, by object path, per service: the data service is the first 0xfff0
  service that has a 0xfff1; a 0xfff3 elsewhere is never used); the log and the diagnostic line say `chr=0xfff3` or
  `chr=0xfff1`. Still listen-only: only the notification subscription (AcquireNotify / StartNotify) is sent. Board
  test on the Pi 4B with the real CYD passed (T4d: 19-20 frames/s over 3.5 min, no bad frames); the fallback to a
  real LD2451, touch and other boards are untested. No change to the screens. Tests: two old test bugs fixed (a log
  sink destroyed before the rig, a pointer comparison of two strings).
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
