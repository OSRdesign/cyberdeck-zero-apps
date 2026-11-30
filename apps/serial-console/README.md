# Serial Console

Version 0.6.2, category Tools, package `serial-console` (arm64, amd64). Talk to a USB-serial adapter or a
microcontroller board: it lists the ports, says what is plugged in and what is behind it, recommends the settings, then
opens a terminal. It needs a screen of at least **640x480** (in PDA mode a portrait canvas of 480x640), a launcher with
full-screen app support and your user in the `dialout` group. Board test OK on the `ee524a5` build (owner,
2026-11-29); the published `a19b03ee` packages have no recorded board test. No board test on an x86-64 PC.

## Screenshots

Renders of the PC harness with test data, not photographs of a panel.

| | |
|---|---|
| ![Ports](screenshots/01-ports-640x480.png) Serial ports, 640x480 | ![Port page](screenshots/02-port-800x480.png) What is connected, 800x480 |
| ![Find the speed](screenshots/04-find-speed-1024x600.png) Find the speed, 1024x600 | ![Terminal](../../docs/screenshots/serial-console-terminal-640x480.png) Terminal, 640x480 |
| ![Portrait terminal](screenshots/08-portrait-terminal-keyboard-480x800.png) Portrait with the on-screen keyboard, 480x800 | ![Handwriting band](screenshots/10-portrait-band-480x800.png) Portrait with the handwriting band, 480x800 |

## Key features

* Hot-plugged ports named by device and chip, with recommended speed and frame, kept per port.
* **Find the speed** by listening only.
* **What is on the other end?** Listen (sends nothing), Reset and listen, or Ask the device (read-only probes, each
  confirmed): MicroPython, ESP32 / ESP8266, Arduino boot loader, Marlin, GRBL, GPS and more.
* Terminal with a key bar (Ctrl-C, Ctrl-D, Tab, Esc, Pause, Log, Reset board), scrollback, raw logs in `~/serial-logs`,
  automatic reconnection.

## Install

**Settings > Apps**, from this repository's source ([how](../../README.md#install-apps-from-this-repository-on-a-deck)).
Serial access: `sudo usermod -aG dialout $USER`, then reboot.

## How to use

Pick a port, then **Connect**.

## Keys and touch

| Where | Keyboard | Touch |
| --- | --- | --- |
| Lists | Up / Down move (a heading is skipped; on the ports, port and Ask pages the first and last rows are joined), Enter or Right opens or switches, Esc or Left goes back | a tap highlights a row, a second tap opens it; a drag scrolls |
| A probe or Find the speed running | Esc stops it (the page stays) | a tap on its row (value *Stop*) stops it |
| Confirmations | Enter is the action (*Reset and listen*, *Send*), Esc is Cancel | both buttons |
| Boot output, Evidence | Up / Down, Page Up / Down, Home / End scroll; Esc or Left goes back | a drag scrolls; the header's Esc |
| Terminal, keyboard connected | every key goes to the board: Enter sends the line ending, Backspace DEL or BS, Ctrl+letter its control code, arrows / Home / End / Page Up / Down / F1-F12 their ANSI sequences | toolbar keys |
| Terminal, app keys | **Esc** leaves the page (the connection closes; a real ESC is the toolbar's Send Esc), Shift+Page Up / Down scroll, Alt+P pause, Alt+X clear, Alt+L log, Alt+R reset the board, Alt+E send ESC | |
| Terminal, no keyboard | | a tap on the line field brings the on-screen keyboard; its Enter (or Send) sends the line; its one-shot Ctrl + a letter sends the control code. In PDA mode with Handwriting + keyboard (launcher with PDA S4): the handwriting band instead, its strip's keys are the keyboard's (Enter sends the line, Ctrl then a written letter the control code) |

A short Esc on the ports page (or the header's Esc) ends the app; holding Esc 3 s is the launcher's watchdog. The
on-screen keyboard only shows when no physical keyboard is connected (the launcher's rule).

## Known limits

* Not a terminal emulator: no cursor addressing or colours, so vi, top or menuconfig do not work. One port at a time.
* A bare adapter cannot be identified from its USB id; opening a port raises DTR and RTS (an Arduino-style board restarts).
* The identification patterns are tested on samples, not yet on every real board.
* The full list: [known limits](docs/USER-GUIDE.md#known-limits).

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licence

The identification speaks or recognises these protocols and formats, written from their public documentation (no
code copied): the Espressif ROM serial protocol as documented for esptool (Espressif Systems; esptool is GPL-2.0, only
its documented packet format, chip-detect values and eFuse addresses are used), STK500 v1 and v2 (Atmel application
notes AVR061 / AVR068), SLIP (RFC 1055), NMEA 0183, u-blox UBX, RTCM 3 (CRC-24Q), MAVLink (HEARTBEAT, CRC-16/MCRF4XX),
Klipper's MCU framing, Meshtastic's serial API framing, and the boot / log formats of the firmwares listed above.

<!-- branding-allow-begin: credit of the cp0_lvgl runtime linked into the binary (MIT) -->
MIT. The binary contains the launcher's `cp0_lvgl` runtime (M5Stack Technology CO LTD, MIT) and LVGL (LVGL Kft, MIT);
see `root/usr/share/doc/serial-console/copyright`. The fonts (Montserrat, JetBrains Mono) are the launcher's, read at
run time; none is shipped.
<!-- branding-allow-end -->
