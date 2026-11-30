# Serial Console: user guide

Back to the [app page](../README.md).

## About

Serial Console talks to a USB-serial adapter or a microcontroller board (Arduino, ESP32, Raspberry Pi Pico, a GPS, a
router console...) from the deck. It is a full-screen touch app made for the small screen: instead of dropping you into
a raw terminal it first shows the serial ports it finds, says what is plugged into each one and recommends the settings,
can find the speed by itself, can find out **what is on the other end** (the board or firmware behind a USB-serial
adapter), then opens a terminal page.

## What it does

* **Ports page.** Every USB serial port (`ttyUSB*`, `ttyACM*`) as soon as it is plugged in, refreshed every second
  (plug and unplug a board: the list follows, only the texts that changed are redrawn; the scroll and the highlight
  stay). Each row names the device
  (for example *CP210x USB-serial*, *Arduino Uno*, *FT232R USB-serial*, or the USB product string of a device the app
  does not know) with its tty at the right; the status band under the title says `ttyUSB0 - 115200 recommended` for
  the highlighted one. **Show on-board UARTs** (value *On* / *Off*) adds the board's own UARTs: the one on GPIO 14/15 (`/dev/serial0`) shows
  as *On-board UART - GPIO 14/15*. Empty 8250 slots (`ttyS*` with no UART behind) and the Raspberry Pi's Bluetooth UART
  (`/dev/serial1`) are never listed. With no port at all, a card under the rows says what to do. A board in its USB boot loader is a
  USB drive, not a serial port: an RP2040 / RP2350 in BOOTSEL mode (`2e8a:0003`, `2e8a:000f`) or a board in a UF2 boot
  loader gets a row (*RP2040 in BOOTSEL mode*; the status line: *A USB drive, not a serial port: replug it without
  BOOT*; Enter: *RP2040 in BOOTSEL mode (a USB drive, not a serial port): unplug and replug without the BOOT button*).
* **Port page** (Enter on a port). The section *What is connected*: device name, the exact chip where the USB descriptor tells it
  reliably (FTDI FT232R / FT232H / FT2232C/D / FT2232H / FT4232H / FT-X from bcdDevice and the interface count, as
  Linux's `ftdi_sio` decides; WCH CH340 / CH341 / CH9102 / CH343 / CH342 from the product id; Silicon Labs CP2102 /
  CP2102N / CP2104... only when the product string names it), with its release (bcdDevice), maker, the USB product
  string, USB id, USB speed and interface count, driver, serial number, what it typically is (*ESP32, Meshtastic*;
  *Arduino sketches*; *GPS: NMEA sentences*...), the recommended settings and the `/dev` node; a value too long for
  its row ends with dots and the status band says the whole of it when the row is highlighted; the status band
  explains the recommendation (*ESP32 boards use 115200; ESP8266 ROM: 74880*). Then the section **Identify what is
  connected** (next section). Then the section *Settings*, kept per port (by its `/dev/serial/by-id` name, else USB id and serial number): **Speed** 1200 to 921600
  (74880 included, the recommended one marked), **Frame** (8N1, 7E1, 8E1, 8O1, 7O1, 8N2), **Local echo**
  (*On* / *Off*), **Enter sends** (CR, LF, CR LF), **Backspace sends** (DEL 0x7F or BS 0x08), **Log to file** (*On* /
  *Off*), **Find the speed**, **Send Enter while finding** (*On* / *Off*), and **Connect** (highlighted when the page
  opens). Speed, Frame, Enter sends and Backspace sends open a short pick-one list (a check on the current value).
* **The lists.** The ports, port, Ask and result pages are the launcher's `CompactList`: top-aligned rows in the
  deck's full-width column, a label on the left and its value on the right, scrolling only when the highlight reaches
  the bottom, a thin scrollbar at the right edge that hides itself, headings in grey capitals that are never selected
  (*WHAT IS CONNECTED*, *IDENTIFY WHAT IS CONNECTED*, *SETTINGS*; a long note such as *The adapter cannot tell what is
  behind it; the probes below ask* is a heading too, on as many rows as it needs). The ports and Ask pages, which have
  a few rows that act, use the roomy row height; the port page and the result card, long tables, the compact one. The
  status band over the list (two lines) says what the highlighted row means. The speed and the other values are
  picked on the launcher's roller list, the Settings look with a check mark on the current value.
* **Find the speed.** Listens about 0.7 s at each speed (the recommended one first, then 115200, 9600, 57600, 38400,
  19200, 230400, 460800, 921600, 4800, 2400), shows *Trying 9600... (2 of 10)* and scores what comes: clean
  text wins (*Found 57600 - text looks clean*, the speed is set), noise (NUL, 0xFF, bytes that are not text) loses. It
  sends nothing, unless **Send Enter while finding** is on: then a silent board gets a second pass with one Enter at
  each speed (a router's login prompt answers it). Nothing readable: *No readable text at any speed; the board may be
  silent: try Connect and press its reset button*; the speed is left as it was. Esc (or a tap on the row) stops it.
  It never tries 1200: opening a port at 1200 baud is the "touch" that reboots an Arduino Leonardo / Zero or a Pico
  into its boot loader; 1200 stays in the Speed list to choose by hand.
* **What is on the other end?** A USB-serial adapter (CH340, CP210x, FTDI, PL2303) says nothing about what is wired
  to it: the port page says so (*The adapter cannot tell what is behind it; the probes below ask*) and
  offers three probes, each its own row; while one runs its row says the progress with the value *Stop*; Esc (or a tap
  on the row) stops it at once:
  * **Listen** (level 1, safe: nothing is sent, the DTR / RTS lines are not touched). It listens at the port's speed,
    then 115200, 9600, 74880, 57600, 38400, 19200, 230400, 250000, 460800, 921600, 4800 (about 1 s each, 2 s for the
    first: opening a port restarts an Arduino-style board), and stops at the first speed where something is clearly
    recognised or the text is clean. Never 1200 (the speed whose "touch" reboots some USB boards into their boot
    loader); on a microcontroller's own USB (Pico, ESP32-S3 USB, Leonardo, Teensy...) only one speed, the speed does
    not matter there. Nothing in 3 s at three speeds: *Nothing heard* (it may print only when it starts); the card then says
    *Many boards stay silent until asked: try the rows below* (MicroPython and CircuitPython boards print only when
    asked) and offers **Try Ask the device** (the Ask page, every probe confirmed) and **Reset and listen**.
  * **Reset and listen** (level 2, after a confirmation: *This resets the board (DTR/RTS pulse); a running program
    restarts...*). Nothing is sent. The lines: RTS asserted with DTR released for 100 ms (the ESP auto-reset circuit
    pulls EN low with IO0 high), both released 150 ms (the ESP boots its program, IO0 is never low, so never the
    download mode), both asserted (DTR's edge is the Arduino reset), then as they were. Then 3 s of boot output at the
    port's speed. A garbled start on an ESP-style adapter (an ESP8266's ROM prints at 74880) gets a second reset and
    1 s at 74880. A board whose own USB has no reset line (RP2040, CircuitPython boards, Leonardo...) or a port without
    modem lines: nothing is pulsed, it says so and listens while you press the board's reset button.
  * **Ask the device** (level 3): a page of probes, each asks a confirmation that lists exactly what it sends; none
    runs by itself:

    | Probe | Sends | Resets the board |
    | --- | --- | --- |
    | MicroPython | Ctrl-C (`03`, stops the running program), Ctrl-B (`02`, prints the banner); no code runs; the board stays at `>>>` | no |
    | AT modem | `AT` CR, then `ATI` CR | no |
    | Marlin printer | `M115` LF (firmware name, version, machine) | no |
    | GRBL controller | `$I` LF (version, build options) | no |
    | Arduino boot loader | after a DTR reset, STK500 v1: get sync `30 20`, read signature `75 20`, version `41 81 20` / `41 82 20`, leave `51 20` (115200 then 57600); a Mega: STK500 v2 sign-on and signature | yes (DTR), it runs its sketch again after |
    | ESP boot loader | the esptool boot loader entry (DTR / RTS), then SLIP: SYNC, GET_SECURITY_INFO (the chip id of the newer chips), READ_REG of `0x40001000` (the chip's magic value) and of the eFuse MAC words; then the esptool hard reset into its program | yes, and back into its program (said on the card) |

    Read-only, enforced in code: the STK500 and esptool builders refuse every command that is not on their read-only
    list (no flash write, no erase, no register write; the tests check it), and a board taken into its boot loader is
    always reset back into its program, also when the probe is stopped. The lines are always put back as they were.
  * **The card** (it opens when a probe ends): *Device* (the adapter), *Behind it* (the chip or what it is: *ESP32-S3*,
    *RP2040*, *ATmega328P*, *GPS receiver*, *Marlin printer*...), *Chip*, *Firmware* (name and version: *ESP-IDF
    v5.1.2*, *MicroPython v1.22.2*, *Optiboot 8.0*, *NMEA SPG 3.01*), *Board*, *Details* (the ESP-IDF project, the MAC,
    the reset reason...), *Confidence* (*Sure*, *Likely*, *A guess*, and how: listened, after a reset, asked), *Found*
    (the date), **Boot output** and **Evidence** (the lines it printed, the lines that matched: a scrolling page in the
    monospace face), *Recommended* settings, **Apply settings** (sets that speed and 8N1 for the port), **Run again**,
    **Copy summary** (to a text file in `~/serial-logs`). A note row says what the probe has to say (*No DTR/RTS lines:
    you pressed the board's reset button*, *The board was reset into its program*).
  * **What it recognises** (a table of patterns in `src/core/identify.cpp`, plus NMEA checksums and binary framing):
    ESP-IDF programs (boot loader, `I (123) tag:` logs, project name, app and IDF versions, chip from the boot loader's
    tag), the ESP32 family's ROM banner (`ets Jun  8 2016`, `ESP-ROM:esp32s3-...`, reset reason, download mode), the
    ESP8266 ROM (74880), Arduino-ESP32's debug report, Meshtastic (banner, `S:B:` version line, log format, API frames
    `94 C3`), MicroPython and CircuitPython banners (version, board, MCU), Marlin and Prusa firmware (`M115`), Klipper
    (MCU frames with their CRC), GRBL / grblHAL / FluidNC, U-Boot, a Linux console (kernel, systemd, login prompt),
    OpenWrt, MikroTik RouterOS, Cisco IOS, AT modems (SIMCom, Quectel, ESP-AT), GNSS receivers (NMEA with valid
    checksums; u-blox, MediaTek, SiRF, CASIC, Quectel from their proprietary sentences; UBX `B5 62` and RTCM 3 frames),
    MAVLink heartbeats, SLIP frames, protobuf-like streams, plain text (an Arduino sketch when the USB id is an
    Arduino's), noise and silence.
  * **Remembered** per port in the settings file (the result, its evidence, its first output lines and the date): the
    port page shows it as **Behind it** (Enter: its card), and its speed becomes the port's recommended speed (the ports
    page says `ttyUSB1 - 9600 recommended` for a GPS found at 9600). A later probe that finds nothing keeps it.
* **Terminal page** (Connect). The header shows `ttyUSB0 115200 8N1` (the frame moves to the status line on a 640x480
  screen, where the header has no room for it; in portrait the whole title fits, except on a 480 px wide screen whose
  status strip shows a battery: there `ttyUSB0`, and the speed and frame start the status line), the status line a
  pill (*Connected*, *Port lost: waiting*) and the RX / TX byte counts, *Paused*, the log file. The text is the board's output in a monospace face: colour codes and other
  escape sequences are removed, CR, LF, Backspace, Tab and the line-editing codes of a shell prompt are handled, bytes
  that are not UTF-8 show as `.`; a long line wraps; the last 2000 lines are kept. A drag scrolls back (it pauses the
  view; scrolling to the bottom follows again). The toolbar (it scrolls sideways where the screen is narrow): Ctrl-C,
  Ctrl-D, Ctrl-Z, Tab, Send Esc, Enter, Pause / Resume, Clear, Start / Stop log, Reset board.
* **Unplugged during a session**: the text stays, the pill turns to *Port lost: waiting*, and the app reconnects by
  itself, with the same settings, when the same board comes back (even on another ttyUSB number).
* **No permission**: when the user is not in the `dialout` group, the ports page has a *Serial port access - How to
  fix* row, and a refused open shows a dialog with the exact fix (`sudo usermod -aG dialout $USER`, then reboot).

## Devices it knows

USB-serial chips: FTDI FT232R, FT2232, FT4232H, FT232H, FT231X (`0403`); Prolific PL2303 (`067b:2303`, `23a3`);
Silicon Labs CP210x, CP2105, CP2108 (`10c4:ea60`, `ea70`, `ea71`); WCH CH340, CH341, CH9102, CH343 (`1a86:7523`,
`5523`, `55d4`, `55d3`). Boards and probes: Arduino (`2341`, `2a03`: Uno, Mega 2560, Nano Every, Leonardo, Due, Uno
R4), Espressif native USB (`303a:1001` USB-Serial/JTAG, `303a:4001`), Raspberry Pi Pico and Debug Probe (`2e8a`),
Adafruit, SparkFun and Seeed boards, the RAK4631 / Feather nRF52840 (`239a:8029`), Teensy (`16c0:0483`), ST-LINK and
STLINK-V3 virtual COM ports (`0483:374b`, `3752`, `374e`), STM32 virtual COM and Flipper Zero (`0483:5740`, told apart
by the product string), DAPLink, J-Link, u-blox GPS receivers (`1546:01a7`, `01a8`, `01a9`, 9600 NMEA), the Cisco USB
console (`05a6:0009`, 9600). Recommendations: ESP32 / ESP8266 boards and most adapters 115200 (the ESP8266 boot ROM
prints at 74880), Arduino sketches 9600, GPS 9600, switch consoles 9600, native USB ports any speed. An unknown device
works too: named from its USB product string, 115200 8N1 suggested. The table is `src/core/devices.cpp`.

## Files

| File | What |
| --- | --- |
| `~/.config/cardputerzero/serial-console.conf` | the settings: on-board UARTs shown, the last port, one `[port <id>]` section per port (the file of version 0.1.0 is read once and kept: its settings become those of its last port) |
| `~/serial-logs/<tty>-<date>-<time>.log` | the logs: every byte received, raw (nothing is dropped, even when the screen cannot keep up); a new file each time logging is switched on |
| `~/serial-logs/<tty>-identify-<date>-<time>.txt` | a card's summary (Copy summary) |

The identification is kept in the port's section of the settings file as `id_*` keys (`id_kind`, `id_chip`,
`id_firmware`, `id_version`, `id_board`, `id_detail`, `id_framing`, `id_conf`, `id_baud`, `id_level`, `id_probe`,
`id_when`, and repeated `id_ev` / `id_boot` lines); version 0.2.0 ignores them. Delete the file to forget everything.

## Requirements

* A screen of at least 640x480 (`X-MinSize=640x480`: the tile is hidden on smaller screens; started there anyway, the
  app says it needs 640x480) and a launcher with full-screen app support. In PDA mode (portrait) a canvas of at least
  **480x640** (`X-Portrait=480x640`); a launcher before v0.8.8 never gives a portrait canvas.
* The user in the `dialout` group: `sudo usermod -aG dialout $USER`, then reboot.
* Packages: `libfreetype6`, `libinput10`, `libxkbcommon0` (picocom is no longer used).
* x86-64 PCs: an amd64 package, `serial-console_0.6.2_amd64.deb`, is in the amd64 registry
  ([amd64](../../../docs/HOSTING.md#amd64-x86-64-pcs)) for a PC running the launcher. It has had no board test on a PC yet.

## Known limits

* Not a terminal emulator: no cursor addressing, no colours, no alternate screen. Line-oriented consoles (boot logs,
  shells, REPLs, AT commands, U-Boot, a router CLI) work; full-screen programs (vi, top, menuconfig) do not.
* At 640x480 without a keyboard, the on-screen keyboard leaves room for the line field only: the text shows again when
  it goes (Esc). In portrait the text keeps its rows above it.
* The on-screen keyboard's own Tab and arrows work on the line field (Left / Right move in it, Tab and Up / Down send
  nothing); its Ctrl + a letter goes to the board. A Tab for the board is the key bar's (Esc closes the keyboard
  first); arrows for the board need a physical keyboard.
* In PDA mode the handwriting band needs a launcher with PDA S4 and this build (see [the changes](CHANGELOG.md)); with an older launcher
  (v0.8.9, v0.8.10) the on-screen keyboard is the way to type without a keyboard. The band's strip has no Esc: the
  header's Esc, or Keyb's keyboard Esc, ends the editing.
* One port at a time. Typed bytes are not logged (only what the board sends).
* Reset board pulses DTR off and RTS on for 100 ms: it resets ESP32 / ESP8266 boards with the usual auto-reset circuit
  and Arduino boards (DTR); a board wired differently may not react; a port without modem lines says so.
* **A bare adapter cannot be identified from its USB id**: a CH340 or a CP2102 looks the same with an ESP32, a GPS or
  nothing behind it. Only what the device prints (Listen, Reset and listen) or answers (Ask) tells; a silent device
  that answers none of the probes stays unknown.
* **Opening a port raises DTR and RTS** (Linux does it for every program): an Arduino-style board restarts when Listen
  opens its port, as with any serial terminal. Listen sends nothing and changes no line itself.
* Reset and listen assumes the common wiring (the ESP two-transistor auto-reset circuit, the Arduino DTR capacitor). A
  board with RTS wired straight to its reset, or a USB-Serial/JTAG port that re-enumerates at its reset (the app waits
  2.5 s for it to come back), may behave differently; the card shows what came.
* The ESP chip query uses GET_SECURITY_INFO and the magic value at `0x40001000`, as esptool does; it does not read the
  flash id or size (that needs SPI register writes) and not `0x500007FC`. The MAC is read for the ESP8266, ESP32, -S2,
  -S3, -C2, -C3, -C6 and -H2 (esptool's eFuse addresses).
* The Arduino probe speaks STK500 v1 (optiboot, ATmegaBOOT) and v2's sign-on and signature only (Mega 2560); boards
  without a DTR reset (Leonardo, Nano Every, Uno R4) need their reset button. A Klipper MCU is silent until its host
  talks to it; a Meshtastic node sends API frames only to a client that asked: Listen reports them silent.
* The patterns are written from each firmware's documented format; they have been tested on representative samples
  (`tests/fixtures`), not yet on every real board (see `tests/BOARD-TESTS.md`).
* The settings file keeps the launcher's config folder name (see the launcher's NAMING.md).
