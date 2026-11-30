# viz1090 (`viz1090`)

The real [viz1090](https://github.com/nmatsuda/viz1090) ADS-B display (by Nathan Matsuda), full screen, with its own
RTL-SDR decoder, an intro screen and a world map. Version **0.3.3** (published 2026-11-30), category Radio, arm64 and
amd64. Needs an RTL-SDR dongle with a 1090 MHz antenna and a screen of at least 640x480 (upright in PDA mode from
480x640). The board test of 0.3.3 was OK on the `ee524a5` build (owner, 2026-11-29); the published `a19b03ee` packages
have no recorded board test. Part of [cyberdeck-zero-apps](../../README.md).

## Screenshots

PC renders of the headless harness and of the map bridge's test framebuffer, **not photographs of a panel**. The
aircraft on the map are synthetic traffic from a test feeder.

| | |
| --- | --- |
| ![viz1090, intro screen](../../docs/screenshots/viz1090-intro.png) | ![viz1090, map](../../docs/screenshots/viz1090-map.png) |
| Intro screen with the dongle and a GPS fix, 640x480 | Map under the app header, 640x480 |
| ![viz1090, Position page with the on-screen keyboard](../../docs/screenshots/viz1090-position.png) | ![viz1090, Position page with the Recent places](../../docs/screenshots/viz1090-recent.png) |
| Position with the on-screen keyboard | Position with Latitude, Longitude and Recent |
| ![viz1090, portrait intro screen](../../docs/screenshots/viz1090-portrait-intro.png) | ![viz1090, portrait map](../../docs/screenshots/viz1090-portrait-map.png) |
| Portrait intro, 480x800 | Portrait map without traffic, 480x800 |

## Key features

- The intro screen shows whether the SDR dongle and a USB GPS receiver are found.
- Set your position by airport code, GPS, latitude and longitude, or a recent place, by touch or keyboard.
- The map fills the screen under the launcher's header, in landscape and in PDA-mode portrait; one finger pans, two
  zoom.

## Install

On the deck: **Settings > Apps > Sources > + Add a GitHub source**, enter `OSRdesign/cyberdeck-zero-apps`, go to the
**Apps** tab, pick **viz1090** and press Enter. Installing asks for the deck user's sudo password; an older version is
offered as an update there. By hand: `sudo dpkg -i viz1090_0.3.3_arm64.deb` (amd64: `viz1090_0.3.3_amd64.deb`), then
`sudo apt-get -f install` for missing libraries. A GPS receiver needs the `dialout` group. See the
[repository README](../../README.md) and the [requirements](docs/USER-GUIDE.md#requirements).

## How to use

Check the **SDR receiver** row, set **Position**, then **Start**.

| Do | Keys | Touch |
| --- | --- | --- |
| Move between Start and the rows | Down / Up, Tab | |
| Activate a row | Enter | tap it, tap it again |
| Back one page; on the first page, leave | Esc | the header's Esc |
| Zoom the map | `=` / `-`, Up / Down, PageUp / PageDown | pinch |
| Pan the map | | drag one finger |
| Leave the map | Esc | the header's Esc |
| End a stuck app | hold Esc 3 s | |

[All keys, rows and fields](docs/USER-GUIDE.md).

## Known limits

- On the map the keyboard is read from `/dev/input/bt-keyboard` (or `VIZ_KEYBOARD`) only; touch and the header's Esc
  still work with other keyboards.
- 4-letter ICAO codes answer "not in the list".
- Not yet tested on a board with an SDR dongle and a GPS receiver plugged in; the amd64 build has not been tried on the
  tablet with a dongle.
- The portrait board tests have no recorded result.
- [Full list](docs/USER-GUIDE.md#known-limits).

## Links

- [User guide](docs/USER-GUIDE.md), [changes](docs/CHANGELOG.md)
- [Development](docs/DEVELOPMENT.md), [package sources](build/README.md), [decisions](docs/decisions.md),
  [board tests](tests/BOARD-TESTS.md)

## Credits and licence

The package bundles several programs and data sets, each under its own licence (the full notices are in the
package's `copyright` file, [`root/usr/share/doc/viz1090/copyright`](root/usr/share/doc/viz1090/copyright)):

* **viz1090**: BSD licence. Source <https://github.com/nmatsuda/viz1090>, commit
  `fb7bf016d5d95ddca5b27f260e871484864b5c96`; built with one change (three constants in `AircraftLabel.h`, see
  `build/build_on_pi.sh`). Copyright Nathan Matsuda, Malcolm Robb and Salvatore Sanfilippo.
* **readsb** (the decoder): GNU General Public License 3 or later. Source <https://github.com/wiedehopf/readsb>,
  commit `094720939c01943de82b14df6f42f67fff1cd514`, built unmodified with `make RTLSDR=yes`. To get the source
  from the packager as well, open an issue at <https://github.com/OSRdesign/cyberdeck-zero-apps>.
* **Display bridge, intro screen and scripts** (`libviz_fb.so`, `vizsetup`, `run_viz1090.sh`, `extract_map.py`): MIT,
  2026 OSRdesign, sources in [`build`](build) and [`src`](src). `cp0_statusbar.[ch]`, `cp0_fb_output.[ch]`,
  `cp0_ui_metrics.[ch]`, `cp0_ui_roller.[ch]`, `cp0_ui_status_strip.[ch]`, `cp0_power_supply.[ch]` and `cp0_app_contract.[ch]` come from
  [cyberdeck-zero-launcher](https://github.com/OSRdesign/cyberdeck-zero-launcher) (MIT). The intro screen links
  the launcher's `cp0_lvgl` runtime and LVGL (both MIT) through [`apps/_common`](../_common/README.md), and draws
  with the launcher's fonts at run time (none bundled for it).
* **Fonts** of the map and the bridge: Terminus TTF, Montserrat and the Font Awesome 5 Free font files are under the
  SIL Open Font License 1.1; Font Awesome Free icons are under CC BY 4.0.
* **Map data**: Natural Earth and OurAirports (public domain), converted by `build/make_world.py`. The RTL-SDR USB
  ids of the intro come from librtlsdr's list of known devices.
