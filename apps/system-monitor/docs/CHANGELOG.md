# System Monitor: changes and status history

Back to the [app page](../README.md).

## Changes

* 0.3.1: Rebuilt for the new launcher strip (SSH indicator slot); no other change.
* 0.3.0: portrait (PDA mode, `X-Portrait=480x640`): one column of cards at 480x800, Power and Network across at
  480x640 and 800x1280 (there with the history lines under the values); landscape unchanged; built at the launcher
  v0.8.9 toolkit (see [What changed in 0.3.0](#what-changed-in-030)).
* 0.2.7: rebuilt against launcher v0.8.5: battery in the header, Wi-Fi interface lookup, status feed; no other change.
* 0.2.6: x86 PCs and tablets: the model from DMI, the CPU temperature from `x86_pkg_temp` (else coretemp, acpitz, the
  hottest sane zone), a battery tile and rows (percent, state, power, time left) when there is a battery, no `vcgencmd`
  and no Pi firmware rows or wording on a PC; the Pi is unchanged (see [What changed in 0.2.6](#what-changed-in-026)).
* 0.2.5: rebuilt on launcher v0.8.1 (2b1a070), no behaviour change intended; the toolkit changed under it: upstream decoupling, time zone/Settings work, x86 port; nothing the app uses was removed
  (see [What changed in 0.2.5](#what-changed-in-025)).
* 0.2.4: multitasking, `X-Background=freeze` (stopped while hidden; see
  [What changed in 0.2.4](#what-changed-in-024)).
* 0.2.3: rebuilt on launcher f35c2d6 (7 mm tap target, header Esc 9 mm, pointer navigation; see
  [What changed in 0.2.3](#what-changed-in-023)).
* 0.2.2: rows show what can be tapped: chevron opens or changes, grey information, a dot for actions; rebuilt on launcher 9912361.
  Here: *All processes* opens (chevron), *Sort by* changes in place (value and chevron), every other row is information
  (grey). No row of this app runs an action, so no dot. The overview tiles are not a list and are unchanged.
* 0.2.1: rebuilt on launcher 9ad4215 (shared toolkit: Muted tone, Wi-Fi status line); no layout change.
* 0.2.0: the pages' lists move to the launcher's `cp0::ui::CompactList` (top-aligned dense rows, scrolling
  only at the bottom edge, a thin auto-hiding scrollbar, headings in capitals that are not selectable; read-only pages
  scroll one row per key press). On Temp & power the Power row says *Under-voltage now* and the row *Check the power
  supply* follows it. Built against the launcher main after #47. The detail pages' chart and list fill the screen
  width (40 px side margins as on the deck, capped at 960 px centred on 1280x720) instead of the roller's 560 px column.
* 0.1.0 (draft): first version. After the first board look: the overview became a tile grid with a prominent Power
  tile, the home tile is named *Monitor*, the sampler and the screen redraw less (and the System page shows the app's
  own cost).

## What changed in 0.3.0

* **Portrait (PDA mode).** The app declares `X-Portrait=480x640`: on a launcher in PDA mode (v0.8.8 and later;
  Settings > Screen > PDA mode from v0.8.9) it runs **upright** on the portrait screen instead of turned by a quarter.
  * **480x800** (the Pi 3A+ and Pi 4 B 4.3"/5" DSI panels): the six tiles stacked as **cards across the whole width**,
    Power first, each with its history line (or fill bar) beside the value; the footer (Processes, System, Sampling)
    at the bottom.
  * **480x640** (3.5 to 4 inch panels): six cards in a column would be too low, so Power and Network go across and the
    four others sit in 2 x 2 between them (the square screen's layout).
  * **800x1280** (the 7-inch tablet): two columns, Power and Network across; each card's history line (or bar) goes
    **under** its value, across the card.
  * The pages (charts, lists, Processes, System, Sampling) are the landscape ones at the screen's width. On the 480 px
    wide screens the header is the toolkit's narrow one: an 18 px title and the last part of the path (*CPU*, *Temp &
    power*).
  * Keys and touch as in landscape; in the one-column overview Up / Down go card by card and on to the footer, Left /
    Right move only along the footer.
* **Landscape unchanged**: every landscape shot of the scenes is the same picture as 0.2.7's (only the version and the
  measured CPU on the System page differ).
* Built at the launcher **v0.8.9** toolkit (`25927c3`, the new pin of the apps; 0.2.7 was built at v0.8.5).

<!-- branding-allow-begin: a PC processor model string -->
## What changed in 0.2.6

* **x86 PCs and tablets** (the amd64 package; checked on fixtures of a Panasonic FZ-M1, Ubuntu 26.04, no board test yet):
  * **Model**: with no device-tree model, the System page shows the DMI name (`/sys/class/dmi/id/product_name`, with
    `sys_vendor` in front when it is short: *Panasonic FZ-M1CDEAAVJ*; "To Be Filled By O.E.M." and the like are
    ignored). The CPU line uses the cpuinfo model name (*4 x Intel Core m5-6Y57*).
  * **Temperature**: the CPU's thermal zone `x86_pkg_temp`, else a zone with "cpu" in its type, else the hwmon `coretemp`
    / `k10temp` (`temp1_input`), else `acpitz`, else the hottest zone that reads between 0 and 130 degrees. On a Pi
    the choice is the old one (`cpu-thermal`, else the first zone). The 70 / 80 degree marks are unchanged, and the hot
    state says *the CPU slows down*, not *the Pi*.
  * **Battery** (any machine with a `/sys/class/power_supply` entry of type Battery, not a device's own such as a
    mouse; none of the Pi boards has one, so nothing changes there): the Power tile shows *Battery 76%* with the state,
    the power and the time left (*Discharging, 8.2 W, 2:26 left*; green, amber under 20 %, red under 10 % when not
    charging). On Temp & power the rows *Battery*, *Power draw* (*Charging power*) and *Time left* (*Time to full*) come
    first. A PC with no battery says *No battery* (grey) in the tile and has no battery row. The battery is looked
    for again every 10 s while there is none.
  * **No Pi tools on a PC**: `vcgencmd` is not run at all (no error line, no *Unknown* power flags), and the firmware
    rows of Temp & power (*Under-voltage*, *Firmware flags* ...) and the System page's *Firmware* and *Serial* rows are
    left out. A Pi is recognised by its device-tree model (*Raspberry Pi*, *Compute Module*).
* Tests: a fixture folder `tests/fixtures/x86-fz-m1` (DMI, three thermal zones and a coretemp hwmon, an AC adapter,
  the machine's battery and a mouse's battery that must be skipped, a charging flip) and the scene `x86.scene`.

<!-- branding-allow-end -->

## What changed in 0.2.5

* Rebuilt on launcher v0.8.1 (`2b1a070`), no behaviour change intended. The toolkit changed under it: upstream
  decoupling, time zone and Settings work, the x86 port; nothing the app uses was removed.

## What changed in 0.2.4

* **Multitasking** (`X-Background=freeze`; APP-CONTRACT section 13 of the launcher; [guidelines](../../../docs/APP-GUIDELINES.md#multitasking-hidden-and-shown-again-x-background)): under a launcher with multitasking on, Super, Alt+Tab or three
  fingers held leave System Monitor open in the background, stopped (no CPU), and its card in the switcher brings it
  back as it was; sampling simply goes on from there (the first rates after a long pause are averages over it). An
  older launcher, or multitasking off: as before. Built on the launcher's `cp0_lvgl` with the app-side helper.

## What changed in 0.2.3

* Built on the launcher's newer `cp0_lvgl` (commit `f35c2d6`): its buttons and rows use the shared 7 mm minimum tap
  target; the header Esc keeps its 9 mm size.
* **Pointer navigation**: with Settings > System > Pointer navigation on (off by default), a trackpoint, trackball or
  mouse moves through the System Monitor like the arrow keys, a click is Enter and a held click is Ctrl+O (the System Monitor has no Ctrl+O action, so it does nothing here).
