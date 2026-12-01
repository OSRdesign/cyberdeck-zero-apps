# Serial Console: screenshots

Back to the [app page](../README.md).

## Screenshots

The ports, port, result and Find the speed pages are rendered by the app's headless harness (`build.sh host`, the
demonstration world's simulated boards) with fixture data at the deck's size and at other screen sizes, **not
photographs of the panel**. The five pictures 01 to 04 and 06 were rendered again at 0.6.2 on 2026-11-30 (rows now show
what can be tapped). The terminal shot at 640x480 is a PC render kept in `docs/screenshots/`. The Store
pictures 05 and 07 (landscape terminal captures from boards) are not shown here: the text of the connected board names
a third-party brand. The two portrait
shots (0.5.0) and the two with the handwriting band (0.6.0) are renders of the harness in the demonstration world.

| | |
|---|---|
| ![Ports](../screenshots/01-ports-640x480.png) 640x480 render, deck size. The ports list: each board named from its USB descriptor, its tty on the right, the recommended speed in the status band | ![Port page](../screenshots/02-port-800x480.png) 800x480 render, Pi 3A+ size. The port page's *What is connected* rows: the exact chip, maker, USB product string, id, speed, driver and what it typically is |
| ![Behind it](../screenshots/03-behind-it-720x720.png) 720x720 render, HackBerry size (square). The result card after Ask the device: an ESP32-S3 behind a CH340 adapter, its firmware, MAC and confidence | ![Find the speed](../screenshots/04-find-speed-1024x600.png) 1024x600 render, larger screen. Find the speed found 57600 on an FT232R cable and set it |
| ![Terminal](../../../docs/screenshots/serial-console-terminal-640x480.png) 640x480 render (PC harness), the terminal page | ![GPS card](../screenshots/06-gps-card-1280x720.png) 1280x720 render, larger screen. A u-blox GPS receiver found by Listen behind a PL2303 cable, recommended 9600 |
| | ![Portrait terminal with the on-screen keyboard](../screenshots/08-portrait-terminal-keyboard-480x800.png) 480x800 render, PDA mode (portrait, 4.3" DSI). Touch only: the on-screen keyboard across the bottom, the board's text and its prompt above the line field |
| ![Portrait terminal, tablet](../screenshots/09-portrait-terminal-800x1280.png) 800x1280 render, PDA mode on the 7-inch tablet, a keyboard connected: the text takes the whole height above the key bar | ![Handwriting band](../screenshots/10-portrait-band-480x800.png) 480x800 render, PDA mode with Handwriting + keyboard (launcher v0.8.11): the handwriting band where the keyboard would be (Tab, Ctrl, Alt, arrows, Enter strip over the writing boxes), *help* written into the line field |
| ![Handwriting band, tablet](../screenshots/11-portrait-band-800x1280.png) 800x1280 render, the same on the 7-inch tablet: the band is taller, the text keeps about 26 rows above the field | |

The screens above come from several screen sizes: the app adapts to the screen it runs on.
