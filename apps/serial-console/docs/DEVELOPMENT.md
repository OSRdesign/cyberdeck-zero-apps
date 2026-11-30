# Serial Console: development notes

Back to the [app page](../README.md).

## Build and test

Built like the other native apps (see [`apps/_common`](../../_common/README.md) and the
[template](../../cyberdeck-app-template/README.md)), in WSL with the launcher's build tree:

```sh
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/serial-console/build.sh host --strict   # tests + scenes
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/serial-console/build.sh cross --strict  # aarch64 binary
python3 tools/make_registry.py --only serial-console --out C:/somewhere/outside/the/repo       # the .deb
```

* `tests/` holds the unit tests of `src/core` (device table, identification on a fake sysfs tree, the byte filter and
  the ring of lines, the speed scorer, the settings file and its migration, the keys) and the I/O tests on
  pseudo-terminals: a "board" thread on the master side sends text only at its own speed and noise at any other, as a
  UART does; the tests open, configure (74880 too), receive, send, log, flood the port faster than the screen drains it
  (the log keeps every byte), unplug and plug it again, and run Find the speed (found, silent, stopped).
* The identification: `test_identify.cpp` runs the classifier on `tests/fixtures/*.txt` (one representative sample
  per firmware family, written in its real format: each file says so in its header; NMEA checksums are real) and on
  binary frames built with their real checksums (UBX, RTCM 3, MAVLink, Klipper, Meshtastic, SLIP), and checks the
  settings-file round trip; `test_bootproto.cpp` checks the STK500 v1 / v2 and esptool SLIP framing, checksums, chip
  and MAC tables, the read-only whitelists and the DTR / RTS sequences on the recording fake (order, the ESP circuit
  never put in download mode by Reset and listen, the lines put back after a cancel); `test_probe_pty.cpp` runs every
  probe against the simulated boards of `src/core/sim.cpp` on pseudo-terminals (ESP32, ESP32-S3, ESP8266 in a reboot
  loop, Arduino Uno with optiboot, MicroPython and CircuitPython Picos, a u-blox GPS, GRBL, Marlin, a SIM800 modem, a
  silent board): what was sent (nothing for Listen; exactly the listed bytes for Ask), the boot loader commands seen
  (read-only only), the line trace and its restore, the confirmation rule, Esc.
* `tests/scenes/*.scene` play every page at 640x480, 800x480, 720x720, 1280x720 and 1024x600 in the **demonstration
  world**: `SERIAL_CONSOLE_DEMO=<empty|boards|lost|noaccess|identify|longname> serial-console` makes the app scan a fake `/sys` and
  `/dev` tree in a temporary folder whose boards are pseudo-terminals (an ESP32 on a CP2102 with a colour boot log, an
  Arduino Uno at 9600, an FT232R cable at 57600, the on-board UART; `lost` unplugs the ESP32 board for 3 s, `noaccess`
  refuses it; `identify` has the simulated boards of `src/core/sim.cpp` with their DTR / RTS: an ESP32-S3 on a CH340, a
  u-blox GPS on a PL2303 cable, a MicroPython Pico, an Arduino Uno, and an RP2040 in BOOTSEL mode). It also works on
  the deck, to try the app without a board. `portrait.scene` and `portrait-identify.scene` play the pages at 480x800,
  480x640 and 800x1280 (PDA mode: by touch, the terminal with the line field, the on-screen keyboard and a keyboard;
  the identification's notice, card, boot output and confirmations); `portrait-band.scene` the terminal with the
  handwriting band (written letters and digits, the strip's Enter, Ctrl and Keyb, hide and show, Settings Auto, a
  keyboard), and 640x480 with no band. Contact sheets:
  `~/cdk-build/serial-console/host/out/sheets`.
* `tests/BOARD-TESTS.md`: the physical tests on the deck and the Pi 3A+.

Sources: `src/main.cpp` (the device runner), `src/ui/` (the pages: `serial_app.*`, `identify_pages.cpp`,
`terminal_view.*`, `app_spec.cpp`), `src/core/` (no LVGL: `devices`, `ports`, `fake_sys`, `settings`, `term`, `baud`,
`keymap`, `serial_io`, `identify` (the classifier), `probe` (the probes), `linectl` (DTR / RTS and the reset
sequences), `bootproto` (STK500, SLIP, esptool), `sim` (the simulated boards), `demo`, `console_core`, `fsutil`).
