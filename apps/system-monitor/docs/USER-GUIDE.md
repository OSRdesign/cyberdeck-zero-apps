# System Monitor: user guide

Back to the [app page](../README.md).

## Install

From **Settings > Apps**. By hand:

```sh
python3 tools/make_registry.py --only system-monitor --out <a folder outside packages/>
sudo dpkg -i system-monitor_0.3.1_arm64.deb      # amd64 for PCs: system-monitor_0.3.1_amd64.deb; remove: sudo dpkg -r system-monitor
```

## What it does

* **Overview** (the first page): six tiles that fill the screen under the header, never scrolling (2 x 3 at 640x480;
  3 x 2 on the wide screens 800x480, 1024x600, 1280x720; on the square 720x720 Power and Network across the width;
  in portrait one column of cards at 480x800, Power and Network across at 480x640 and 800x1280).
  Each tile has a title, one big value, a small line and, when the tile has room, a history line of the last 2
  minutes (or a fill bar):
  * **Power** (first, top left): *Power OK* in green with a green frame; *Under-voltage* in red, a red frame and a red
    tint with *Now: check the power supply*; *Under-voltage* in amber with *Happened since boot, last 0:41:12*;
    *Throttled*, *Temp limit*, *Capped* (now: red or amber; since boot: amber); *No access* (the video group is
    missing); *Unknown* in grey when the system gives no power information (see [Requirements](#requirements)).
    On a Pi 5 the small line gives the 5 V input. On a PC (not a Pi): *Battery 76%* with the state, power and time
    left, or *No battery* in grey.
  * **CPU**: total %, the history line, frequency (current / maximum) and the 1-minute load; the core count.
  * **Temperature**: the CPU temperature in green, amber from 70 °C, red from 80 °C (the Pi slows down from 80 to 85 °C),
    the history line in the same colour, the fan speed when there is a fan.
  * **Memory**: used % (as `free`: total minus available), the history line, used / total and swap.
  * **Storage**: % used of `/` (amber from 85 %, red from 95 %) with a fill bar, used / size.
  * **Network**: the address of the main interface (the default route's), the history line of what it receives, in /
    out rates, the interface and its Wi-Fi signal; *Not connected* in amber when it has no address.
  Under the tiles, a footer row: **Processes** (with their number), **System**, **Sampling** (*Every 1 s*).
* **CPU**: a chart of the total load over the last 120 samples (2 minutes at 1 s), each core's %, the frequency,
  the governor, the load average, running / total tasks, the uptime, the top 5 processes by CPU and *All processes*.
* **Memory**: a chart of RAM (green) and swap (blue) use; used (with %), available, cache, buffers, free, shared,
  swap; the top 5 processes by memory and *All processes*. "Used" is counted as `free` counts it: total minus available.
* **Temp & power**: a chart of the CPU temperature with the 70 °C (amber) and 80 °C (red) marks; the power state
  first (*Under-voltage now* in red with the row *Check the power supply* right under it, only in that state); temperature, state (OK / warm / hot), the highest value of the chart; the fan (level of the cooling device and
  speed in rpm) when there is one; then each firmware flag (*Under-voltage*, *Frequency capped*, *Throttled*, *Soft temp
  limit*) with *now*, the time since boot of the last event the app saw (*last 0:41:12 after boot*), *before the app
  started* (the firmware's "has occurred" bit with no event seen) or *never since boot*; the 5 V input on a Pi 5 /
  CM5, the core voltage, the raw flags (`0x50005`).
* **Storage**: a chart of the system disk's read (green) and write (blue) rates; each real filesystem (on a block
  device; network, RAM and loop filesystems are left out) with used / size and %; the disk's rates and the bytes read
  and written since boot.
* **Network**: a chart of the main interface's in (green) and out (blue) rates; per interface its state, IPv4
  address, for Wi-Fi the network name, signal and bit rate (from `iw`, while the page is open) or the signal from
  `/proc/net/wireless`, the rates and the totals since boot; Bluetooth (on, off, connected, no adapter).
* **Processes**: the top 15 by CPU or by memory (*Sort by*, Enter or a tap switches), name, %CPU and memory (RSS);
  the status line under the title gives the highlighted one's pid, state, memory and CPU. %CPU is the share of one
  core, as `top` shows it (a process busy on two cores shows 200 %). Read-only.
* **System**: model, kernel, OS, hostname, the last 8 digits of the serial number, firmware date (from
  `vcgencmd version`), CPU, RAM, uptime, **This app** (its own CPU over the last 10 s, its `vcgencmd` and `iw` runs
  included, and its memory, from `/proc/self`: *1.2% CPU, 14 MB*), the screen as the launcher's layout service sees
  it, the launcher contract, the app version.
* **Sampling**: every second, 2 or 5 seconds; remembered. Changing it starts the charts again (their samples would no
  longer be evenly spaced); at 5 s a chart covers 10 minutes.

The pages' lists are the launcher's `cp0::ui::CompactList`: top-aligned dense rows under the chart, a label on the left
and its value on the right; the list scrolls only when the highlight reaches the bottom of the screen, with a thin
scrollbar at the right edge that hides itself when the list stops. Section headings (*TOP PROCESSES BY CPU*, an
interface's name) are drawn in grey capitals and are not selectable.

Values refresh once per period on a thread of their own; the screen never waits for them, and a refresh changes only
the texts that changed (the scroll and the highlight stay). Rates and percentages need two samples: they appear a
third of a second after the start.

## Requirements

* A screen of at least **640x480** (`X-MinSize=640x480`; under it the app says so and closes on any key) and a
  CyberdeckZero Launcher with full-screen app support (contract 1). In PDA mode (portrait) a canvas of at least
  **480x640** (`X-Portrait=480x640`); a launcher before v0.8.8 never gives a portrait canvas.
* A Raspberry Pi running Linux (tested in the harness with fixtures of a Pi Zero 2 W, a Pi 3A+ and a Pi 5), or an
  x86-64 PC with Linux (the amd64 package; fixture of a Panasonic FZ-M1). Every number comes from `/proc` and `/sys`
  (on a PC: also the DMI name and the battery in `/sys/class/power_supply`) except, on a Pi only:
  * the firmware's power flags, firmware date and voltages: **`vcgencmd`** (package `raspi-utils` on Raspberry Pi OS),
    run with a 1 s timeout on the sampler thread: `get_throttled` at most every 2 s (its answer kept between the
    calls), the 5 V input every 10 s (`pmic_read_adc EXT5V_V`, Pi 5 / CM5), the core voltage every 30 s
    (`measure_volts core`). It needs the **video** group: `sudo usermod -aG video $USER`, then log out and in. Without
    `vcgencmd` the app shows no error: with the `rpi_volt` hwmon alarm (most Pi kernels) the Power tile still shows
    *under-voltage now* / *since the app started*, else *Unknown*. Refused (not in the group): the Power tile says
    *No access*, *Needs the video group*, and Temp & power gives the command.
  * the Wi-Fi network name and bit rate: **`iw`** (optional; without it only the signal level shows).
* No new package dependency (`depends` = the template's `libfreetype6, libinput10, libxkbcommon0`), no network, no
  root, no special hardware.

## Files the app keeps

| Path | What |
|---|---|
| `${XDG_CONFIG_HOME:-~/.config}/cyberdeckzero/system-monitor.conf` | the sampling period (`period=1`); written through a temporary file and a rename. Delete it to reset. `SYSTEM_MONITOR_CONFIG` names another file |

Nothing else is written. Logs go to stderr with the tag `[system-monitor]` (the launcher's journal): the source and
period at start, `vcgencmd` or `iw` missing or refused (once), a settings file that could not be saved.

## Known limits

* **Fixture-tested only so far**: the parsers and the pages ran on recorded `/proc` and `/sys` files of a Pi Zero 2 W,
  a Pi 3A+ and a Pi 5 and on the build PC's own `/proc`; the board protocol (`tests/BOARD-TESTS.md`) is still to run.
* On a PC the temperature marks are the Pi's (amber from 70, red from 80 degrees); a CPU that throttles only near
  100 degrees shows red earlier than it needs. With two batteries (a swappable second one) only the first is shown.
  The time estimate uses the energy counters (`energy_now`, `energy_full`) and the present draw, so it is rough and is
  left out when the battery reports only a percentage.
* The firmware keeps no time for its "has occurred" flags: the time of the last event is the app's own observation
  (the last sample that showed it). An event that happened before the app started shows as *before the app started*.
* The current frequency is the kernel's `scaling_cur_freq`; when the firmware caps the clock (under-voltage, heat) the
  real ARM clock can be lower than shown (`vcgencmd measure_clock arm` tells it). The flags say when that happens.
* Supply voltage: only the Pi 5 / CM5 measure their 5 V input. Older boards only have the under-voltage alarm; the
  *core voltage* shown there is the SoC's, not the supply.
* Bluetooth "on" means an adapter not blocked by rfkill (as the launcher's status strip counts it), not BlueZ's
  *Powered* property.
* Its own cost (the System page's *This app* line tells it on the board): every file is read into one reused buffer
  and parsed in place; the slow-changing things (mounts, addresses, Bluetooth, the process count) are read every 5 or
  10 s; the processes only while the CPU, Memory or Processes page is open, at most every 2 s; the screen redraws a
  label, bar or line only when what it shows changed, and the overview's history lines use a few dozen points.
  `vcgencmd get_throttled` every 2 s still costs a process start (a few ms of CPU on the Zero 2 W); the firmware's
  sysfs node `get_throttled` is read instead when the kernel has it (path searched under `/sys/devices/platform`).
  Sampling every 2 or 5 s divides the rest.
* The tile values take the largest text size the tile has room for (48 px at most), so the sizes differ between
  screens; a value that does not fit takes a shorter wording (*Check the supply* for *Now: check the power supply*).
* No history across restarts; no process actions (read-only by design).
