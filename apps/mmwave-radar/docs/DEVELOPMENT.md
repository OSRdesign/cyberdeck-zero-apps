# mmWave Radar: development notes

Back to the [app page](../README.md).

## The code

- `src/core/` (no LVGL, unit tested): `frame` (the common frame model and the decoder interface), `driver` (the sensor
  driver seam and registry), `ld2450` (the LD2450-family driver and decoder), `ld2451` (the LD2451 driver and decoder),
  `ld2410` (the stub driver: recognised, not read), `sniff` (what else talks on a port), `detect` (the
  listen-only scan), `port_sys` / `posix_sys` / `posix_tty` (the port layer: sysfs, /proc, flock, termios2, no write),
  `link` (the poll loop: Searching / Found / Lost / Busy / Error, hot-plug), `tracker` (trails, smoothed speed, the
  30 s history, the jump rule), `units`, `csv`, `settings` (the settings file), `view` (range, orientation, arrow, label placement),
  `demo_sys` (the scripted ports of the scenes and of `MMWAVE_DEMO`), `ble_sys` (the Bluetooth radar as a listen-only
  port: discovery windows, the remembered radar, connect, subscribe, retries; a state machine over a `BleBackend`),
  `bluez_backend` (BlueZ over sd-bus, the notification subscription chooses 0xfff3 or 0xfff1 with `ble_plan_notify` of `ble_sys`, `libsystemd.so.0` loaded at run time, asynchronous calls polled from the UI
  timer: Mesh Hop's approach cut down to discovery, connect / disconnect and the notification subscription),
  `mux_sys` (the port layer by the Connection setting, and the Auto rule), `demo_ble` (the scripted radios of the
  scenes and of `MMWAVE_DEMO=ble...`).
- `src/ui/`: `radar_app` (pages, timer, input), `radar_draw` (the plot, the table, the graph), `palette`.

### Adding a driver

A sensor model is one `SensorDriver` (`core/driver.hpp`): a const struct of names, speeds, a stateless `sniff`, a
decoder factory and capability flags. The detector, the link, the settings and the Sensor type row read only that
struct and the registry. To add a model:

1. Write `core/<model>.hpp/.cpp`: a `FrameDecoder` (bytes in any chunking in, `Frame`s out, with `DecoderStats`, no
   allocation per frame), a `sniff(bytes)` that answers Match / Maybe / No, and a `const SensorDriver kDriver<Model>` with
   its `id`, `name` (short: it must fit at 320x480), `model`, `found_text`, speeds, `caps` and `view`, and the sensor's
   timing: `quiet_ms` (no frame for this long = lost), `drop_ms` (the tracker releases a slot unseen for this long),
   `listen_ms` / `silent_ms` (longer detector windows for a slow sensor) and `max_range_m` (how far the Auto range may
   grow); see `ld2450.cpp` (the numbers of a fast sensor) and `ld2451.cpp` (a slow one, the numbers justified from its
   recordings). A polar sensor (distance and angle on the wire) fills `distance_mm` and `angle_deg` from the wire,
   derives x and y, and sets `caps.polar`. Its sniff must not match another
   model's frames: the LD2410 shares the `F4 F3 F2 F1` framing with the LD2451, so each checks the layout inside it.
2. Add it to the array in `driver.cpp` (real drivers before stubs). The Sensor type row, the settings file value
   (`sensor=<id>`), the scan and the diagnostic line's `driver=<id>` pick it up from there.
3. Add the model's fixtures and a contract test like `tests/test_driver.cpp` (the decoded frames equal a golden file).

A stub (no `make_decoder`) is only recognised and named in the scan, as the LD2410 is.

`MMWAVE_DEMO=walk|one|three|lost|none|busy|denied|ld2451|ld2451-away|ld2451-two` runs the app on scripted ports instead of the real ones (`walk`
replays the recorded walk from `tests/data`, or `$MMWAVE_DEMO_FILE`; the `ld2451*` ones are generated LD2451 streams at
115200 baud: an approaching target, a receding one, or both). `MMWAVE_DEMO=ble|ble-off|ble-noadapter|ble-nobluez|ble-empty|ble-refuse` (nothing in range; a module that refuses to connect; with `MMWAVE_DEMO_CONNECTION=auto|bluetooth` and `MMWAVE_DEMO_REMEMBERED="AA:BB:CC:DD:EE:FF Name"` as scene fixtures, never saved)
starts in Connection Bluetooth (not saved) on scripted radios: two HLK-LD2451 nearby among three other devices, the
connected one sending the `ld2451-two` stream one frame per notification; or the adapter off, no adapter, no BlueZ. Any
demonstration uses the scripted radios (never BlueZ) when Bluetooth is chosen.

## Build and test

```sh
wsl -e sh <repo>/apps/mmwave-radar/tests/run.sh        # the core tests alone (no LVGL)
wsl -e sh <repo>/apps/mmwave-radar/build.sh host       # unit tests + headless scenes (scripted ports, no serial)
wsl -e sh <repo>/apps/mmwave-radar/build.sh cross      # arm64 binary into root/
wsl -e sh <repo>/apps/mmwave-radar/build.sh cross --arch amd64   # amd64 binary into root.amd64/
python3 tools/make_registry.py --only mmwave-radar --out <dir outside the repo>   # a local package, no registry
python apps/mmwave-radar/tools/make_icon.py            # the icon (--sheet PNG for the check picture)
```

Build from a WSL native-filesystem LF copy with fresh build dirs (`CDK_BUILD`, `LVBUILD`). Board protocol:
[`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md).
