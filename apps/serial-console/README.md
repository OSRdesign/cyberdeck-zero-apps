# Serial Console

Version 0.6.2 (published 2026-11-30; board test OK on the `ee524a5` build (owner, 2026-11-29), the published
`a19b03ee` packages have no recorded board test), package `serial-console`. Part of [cyberdeck-zero-apps](../../README.md).

Serial Console talks to a USB-serial adapter or a microcontroller board (Arduino, ESP32, Raspberry Pi Pico, a GPS, a
router console...) from the deck. It is a full-screen touch app made for the small screen: instead of dropping you into
a raw terminal it first shows the serial ports it finds, says what is plugged into each one and recommends the settings,
can find the speed by itself, can find out **what is on the other end** (the board or firmware behind a USB-serial
adapter), then opens a terminal page.

## What changed in 0.6.0: the handwriting band in PDA mode

* Built at the launcher toolkit of PDA S4 (the launcher v0.8.11 release, `5f54d15`). On a
  launcher with that part (v0.8.11 or later), PDA mode on and Settings > System > On-screen keyboard = **Handwriting + keyboard**, the
  launcher's **handwriting band** comes up in the app where the on-screen keyboard would (touch only, a tap on the line
  field): letters and digits written in its boxes go into the line field, its key strip (Tab, Ctrl, Alt, the arrows,
  Enter) acts as the on-screen keyboard's keys, Keyb gives the standard keyboard until its close cross. The board's
  text keeps its rows above the field, as with the keyboard: 480x800 the same rows (the band is the keyboard's height),
  480x640 two more, the 800x1280 tablet about 26 instead of 34 (the band is taller there). Nothing else
  changed: the key bar, the line field and Raw mode with a keyboard are as in 0.5.0; with Auto or On, or in
  landscape, the standard keyboard as before. Glyphs trained in Strokes training count after the app's next start.
  Two renders of the harness show it ([screenshots](#screenshots) 10 and 11). On an older launcher the app behaves as
  0.5.0 did.

## What changed in 0.5.0

* **Portrait (PDA mode).** The app declares `X-Portrait=480x640`: on a launcher in PDA mode (v0.8.8 and later;
  Settings > Screen > PDA mode from v0.8.9) it runs **upright** on the portrait screen instead of turned by a quarter.
  * The pages (ports, port, the value lists, Ask, the result card, the boot output) are the landscape ones at the
    screen's width. On the 480 px wide screens the header is the toolkit's narrow one: an 18 px title, the last part
    of the path (*ttyUSB0*, *Speed*, *Behind it*). At 480x640 the rows' text is a little larger (9 px/mm), so the
    longest board names end with dots on the ports page (*CP210x USB-ser...*); the tty stays whole and the port
    page names the whole device.
  * **The terminal** takes the whole height: the status line, the text, the key bar and (without a keyboard) the line
    field. On the 480 px wide screens the board's text is drawn at the deck's size in millimetres (14 px, about 56
    columns) instead of 18 px (40 columns); on the 800x1280 tablet it keeps 18 px (about 69 columns). The boot output
    and evidence pages use the same size. Rows of text with a keyboard connected: about 33 at 480x800, 24 at 480x640,
    45 at 800x1280; touch only (the line field under the key bar): 30, 20 and 42.
  * **Without a keyboard** the line field and the toolkit's on-screen keyboard work as in landscape: a tap on the field
    brings the keyboard (its own row of Esc, Tab, Ctrl and the arrows) across the bottom of the screen, about 40 % of
    the height at 480x800 and 45 % at 480x640, a quarter on the tablet; the text keeps its rows above the field, the
    newest (the board's prompt) right above it: about 19 rows at 480x800, 11 at 480x640, 34 at 800x1280 (at 640x480
    the keyboard leaves room for the field only). The launcher's handwriting band is not offered to apps.
  * Keys and touch as in landscape.
* **Landscape unchanged**: every landscape shot of the scenes (292) is the same picture as 0.4.5's (a shot that
  catches the simulated boards' text in real time matched in a second run).
* Built at the launcher **v0.8.9** toolkit (`25927c3`, the apps' pin since System Monitor 0.3.0; 0.4.5 was built at
  v0.8.5).

## What changed in 0.4.4

* Rebuilt on launcher v0.8.1 (`2b1a070`), no behaviour change intended. The toolkit changed under it: upstream
  decoupling, time zone and Settings work, the x86 port; nothing the app uses was removed.

## What changed in 0.4.3

* **Multitasking** (`X-Background=run`; APP-CONTRACT section 13 of the launcher; [guidelines](../../docs/APP-GUIDELINES.md#multitasking-hidden-and-shown-again-x-background)): under a launcher with multitasking on, Super, Alt+Tab or three
  fingers held leave Serial Console open in the background **still connected**: it keeps reading the port and writing
  the log file while hidden (a stopped app would let the kernel's small serial buffer overflow within seconds at
  115200 baud, and it holds the port opened exclusive anyway), draws nothing and ignores keys; its card in the
  switcher brings it back with what came meanwhile. An older launcher, or multitasking off: as before.

## What changed in 0.4.2

* Built on the launcher's newer `cp0_lvgl` (commit `f35c2d6`): its buttons and rows use the shared 7 mm minimum tap
  target (it was 9 mm). The header Esc and the terminal's key bar (Ctrl-C, Ctrl-D, Ctrl-Z, Tab, Send Esc, Enter...)
  keep the 9 mm toolbar key size, as the stock apps' toolbar keys and the on-screen keyboard; the line field's Send is
  on the 7 mm target and the received text takes the rest of the page.
* **Pointer navigation**: with Settings > System > Pointer navigation on (off by default), a trackpoint, trackball or
  mouse moves through Serial Console like the arrow keys, a click is Enter and a held click is Ctrl+O.

## Screenshots

The ports, port, result and Find the speed pages are rendered by the app's headless harness (`build.sh host`, the
demonstration world's simulated boards) with fixture data at the deck's size and at other screen sizes, **not
photographs of the panel**. The two landscape terminal shots are real captures, from the deck (640x480) and from a Pi
3A+ with the Waveshare 4.3" DSI panel (800x480, touch only); the terminal page did not change in 0.4.0. The two portrait
shots (0.5.0) and the two with the handwriting band (0.6.0) are renders of the harness in the demonstration world.

| | |
|---|---|
| ![Ports](screenshots/01-ports-640x480.png) 640x480 render, deck size. The ports list: each board named from its USB descriptor, its tty on the right, the recommended speed in the status band | ![Port page](screenshots/02-port-800x480.png) 800x480 render, Pi 3A+ size. The port page's *What is connected* rows: the exact chip, maker, USB product string, id, speed, driver and what it typically is |
| ![Behind it](screenshots/03-behind-it-720x720.png) 720x720 render, HackBerry size (square). The result card after Ask the device: an ESP32-S3 behind a CH340 adapter, its firmware, MAC and confidence | ![Find the speed](screenshots/04-find-speed-1024x600.png) 1024x600 render, larger screen. Find the speed found 57600 on an FT232R cable and set it |
| ![Terminal](screenshots/05-terminal-deck.png) 640x480, deck (real capture). The terminal on a MicroPython REPL; a keyboard sends keys straight to the board | ![GPS card](screenshots/06-gps-card-1280x720.png) 1280x720 render, larger screen. A u-blox GPS receiver found by Listen behind a PL2303 cable, recommended 9600 |
| ![Terminal with the on-screen keyboard](screenshots/07-terminal-keyboard-pi3a.png) 800x480, Pi 3A+ (real capture). Touch only: a text line and the on-screen keyboard with Esc, Tab, Ctrl and arrows | ![Portrait terminal with the on-screen keyboard](screenshots/08-portrait-terminal-keyboard-480x800.png) 480x800 render, PDA mode (portrait, 4.3" DSI). Touch only: the on-screen keyboard across the bottom, the board's text and its prompt above the line field |
| ![Portrait terminal, tablet](screenshots/09-portrait-terminal-800x1280.png) 800x1280 render, PDA mode on the 7-inch tablet, a keyboard connected: the text takes the whole height above the key bar | ![Handwriting band](screenshots/10-portrait-band-480x800.png) 480x800 render, PDA mode with Handwriting + keyboard (launcher v0.8.11): the handwriting band where the keyboard would be (Tab, Ctrl, Alt, arrows, Enter strip over the writing boxes), *help* written into the line field |
| ![Handwriting band, tablet](screenshots/11-portrait-band-800x1280.png) 800x1280 render, the same on the 7-inch tablet: the band is taller, the text keeps about 26 rows above the field | |

The screens above come from several screen sizes: the app adapts to the screen it runs on.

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
  ([amd64](../../README.md#amd64-x86-64-pcs)) for a PC running the launcher. It has had no board test on a PC yet.

## Known limits

* Not a terminal emulator: no cursor addressing, no colours, no alternate screen. Line-oriented consoles (boot logs,
  shells, REPLs, AT commands, U-Boot, a router CLI) work; full-screen programs (vi, top, menuconfig) do not.
* At 640x480 without a keyboard, the on-screen keyboard leaves room for the line field only: the text shows again when
  it goes (Esc). In portrait the text keeps its rows above it.
* The on-screen keyboard's own Tab and arrows work on the line field (Left / Right move in it, Tab and Up / Down send
  nothing); its Ctrl + a letter goes to the board. A Tab for the board is the key bar's (Esc closes the keyboard
  first); arrows for the board need a physical keyboard.
* In PDA mode the handwriting band needs a launcher with PDA S4 and this build (see the top); with an older launcher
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

## Changes

* 0.6.2 (published 2026-11-30): rebuilt at the launcher pin `a19b03ee` (first at `ee524a5`, the build the owner tested
  on 2026-11-29; the published `a19b03ee` packages have no recorded board test) (the shared text field gained selection, Ctrl+A / C / X / V and a touch
  bubble). **The line field opts out of the clipboard keys and of the touch bubble**
  (`TextFieldSpec::clipboard_keys = false`, `clipboard_touch = false`): it sends keystrokes to a serial device, so Ctrl+C
  stays the interrupt (0x03), Ctrl+A, Ctrl+X and Ctrl+V stay control codes for the board, and no bubble or selection
  handle is drawn over the terminal after a tap or a double tap (a tap still puts the caret in the line). With a keyboard
  connected there is no line field at all and every key, Ctrl and Shift+arrows included, goes to the board as before.
  The app's other pages have no text field. New scene `clipboard`.
* 0.6.1: Rebuilt for the new launcher strip (SSH indicator slot); no other change.
* 0.6.0: the handwriting band in PDA mode (launcher v0.8.11, `5f54d15`) where the on-screen keyboard would show; no other
  change (see [What changed in 0.6.0](#what-changed-in-060-the-handwriting-band-in-pda-mode)).
* 0.5.0: portrait (PDA mode, `X-Portrait=480x640`): the pages at the screen's width, the terminal over the whole
  height with the board's text at the deck's size in millimetres on the 480 px wide screens, the on-screen keyboard
  with the text's rows above it; landscape unchanged; built at the launcher v0.8.9 toolkit (see
  [What changed in 0.5.0](#what-changed-in-050)).
* 0.4.5: rebuilt against launcher v0.8.5: battery in the header, Wi-Fi interface lookup, status feed; no other change.
* 0.4.4: rebuilt on launcher v0.8.1 (2b1a070), no behaviour change intended; the toolkit changed under it: upstream decoupling, time zone/Settings work, x86 port; nothing the app uses was removed
  (see [What changed in 0.4.4](#what-changed-in-044)).
* 0.4.3: multitasking, `X-Background=run` (keeps reading and logging the port while hidden; see
  [What changed in 0.4.3](#what-changed-in-043)).
* 0.4.2: rebuilt on launcher f35c2d6 (7 mm minimum tap target for buttons and rows, header Esc and the terminal's key
  bar stay 9 mm toolbar keys, pointer
  navigation when Settings > System > Pointer navigation is on).
* 0.4.1: rebuilt on launcher 9912361 (shared toolkit: Muted tone, Wi-Fi status line, row affordance, action dot). Rows show what can be tapped: a chevron to open or change, grey information, a dot for actions that runs blue while running.
* **0.4.0**: the ports, port, Ask and result pages move to the launcher's `cp0::ui::CompactList` (top-aligned dense
  rows in the full-width column, scrolling only at the bottom edge, a thin auto-hiding scrollbar, headings that are
  not selectable). Hot-plug and a running probe or speed search change only the texts that changed: the scroll and
  the highlight stay. The status line is a two-line band over the list; a value cut with dots says its whole text
  there. The switches say *On* / *Off*, a running probe or search says *Stop*, long notes are headings. The values of
  Speed, Frame, Enter sends and Backspace sends stay on the roller (a pick-one list with a check mark); the terminal is
  unchanged. Built against the launcher main after #47.
* 0.4.0 (published): a new tile icon, the amber connector badge of the icon system
  (`docs/ICON-PALETTE.md`), 100x100 so the launcher draws it without stretching.
* **0.3.1**: found on the deck at 640x480: a long device name no longer hides behind dots when a shorter one says the
  same (*ESP32 native USB* instead of *ESP32 native USB (CDC)*, *Due (programming)*, *Uno R4 WiFi*, *ST-LINK/V2-1 VCP*...:
  the table's names are 18 characters at most, the detail is in the hint and on the port page), and a name that is
  still too long (a USB product string) ends with dots on its own side, the port name (*ttyACM0*) always whole. The
  card of a Listen that heard nothing says what to do next (*Many boards stay silent until asked*) and offers *Try Ask
  the device* and *Reset and listen*, on any port, not only on a bare adapter.
* **0.3.0**: *What is on the other end?*: Listen, Reset and listen, Ask the device (MicroPython, AT, Marlin, GRBL, the
  Arduino and ESP boot loaders, read-only), the result card with its boot output and evidence, remembered per port and
  used for the recommended speed; the exact USB-serial chip, USB product string, speed and interfaces on the port page;
  the BOOTSEL / UF2 drive row on the ports page.
* 0.2.0: a native full-screen app instead of the numbered menu and picocom of 0.1.0: the ports page with hot-plug
  and device identification, recommended settings, Find the speed, the terminal page with its toolbar, the on-screen
  keyboard line, reconnection after an unplug, settings per port. Needs 640x480 (0.1.0 also ran at 480x320). The 0.1.0
  settings file is migrated.
* 0.1.0: a POSIX sh menu in the launcher's terminal, then picocom (draft, not published).

## Build and test

Built like the other native apps (see [`apps/_common`](../_common/README.md) and the
[template](../cyberdeck-app-template/README.md)), in WSL with the launcher's build tree:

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
