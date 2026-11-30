# Serial Console: changes and status history

Back to the [app page](../README.md).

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
  Two renders of the harness show it ([screenshots](SCREENSHOTS.md#screenshots) 10 and 11). On an older launcher the app behaves as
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

* **Multitasking** (`X-Background=run`; APP-CONTRACT section 13 of the launcher; [guidelines](../../../docs/APP-GUIDELINES.md#multitasking-hidden-and-shown-again-x-background)): under a launcher with multitasking on, Super, Alt+Tab or three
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
