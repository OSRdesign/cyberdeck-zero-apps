# apps/_common: shared code of the native fullscreen apps

Source shared by every native app of this repository (report 024 of the launcher docs: platform (a), a native
`X-Fullscreen=true` app linking the launcher's `cp0_lvgl`). It is not an app: `tools/make_registry.py` skips it (no
`app.json`). An app compiles these files with its own (`build_app.sh` copies them into the app's scratch project), so
nothing here is a shared library and there is no ABI to keep: the launcher contract (`docs/APP-CONTRACT.md` in the
launcher repo) is the interface.

Rules and good practice for every app: [`docs/APP-GUIDELINES.md`](../../docs/APP-GUIDELINES.md).

The starting point of a new app is `apps/cyberdeck-app-template` (a draft that uses every piece).

| File | What |
|---|---|
| `app.{hpp,cpp}` | `AppSpec` (id, title, minimum screen = `X-MinSize`, default 0 x 0 = none, minimum portrait canvas = `X-Portrait` when the app has a portrait layout, UI builder), `start()` / `stop()` (what both runners do once the display exists), `request_quit()`, the keypad input group, the "needs WxH" notice for a screen under a declared minimum (an older launcher ignores `X-MinSize`; an app without a minimum never shows it), `hidden()` / `leave_to_home()` (multitasking) |
| `platform.{hpp,cpp}` | the device runner `cdk::run()`: cp0_lvgl's display backend switched to the native display, every keyboard read, SIGTERM / SIGINT / SIGHUP end the loop cleanly, `--version`; started by hand it still uses the launcher's backend (`APPLAUNCH_DISPLAY=dpi-scaled`); with the launcher's control socket, the multitasking lifecycle (`cp0_app_lifecycle_device_start()`: hide / show / close, below) |
| `osk_policy.{hpp,cpp}` | the app-side on-screen keyboard rule: `cp0_app_osk_allowed()` on `input.state`, looked at once a second at most and parsed again only when the file changed (a new `gen`); never shown by hand, and off for 600 s after a Bluetooth keyboard went away (tests and the Settings line to show the rule: [guidelines, section 14](../../docs/APP-GUIDELINES.md#14-lessons-learned)); without the file `APPLAUNCH_OSK` and the keyboards of `/proc/bus/input/devices`. It also binds the PDA writing zone's band (`cp0::ui::zone_host`, launcher report 044): with `APPLAUNCH_PDA=1` (an app run upright by a launcher with the zone) and `input.state` `hand=1` the band shows where the keyboard would; a change of `hand=` is passed on at the next LVGL cycle |
| `async_run.{hpp,cpp}` | background commands: fork + exec in their own process group, lines and the end delivered on the LVGL thread in order (`lv_async_call` under `lv_lock()`), timeout, cancel, PDEATHSIG, `shutdown()` at exit |
| `build_info.hpp` | the version stamp (`cdk_build_info.h` from `build_app.sh`) |
| `build_app.sh` | cross (aarch64, stripped, into the app's `root/`; with `--arch amd64` x86-64, native, into `root.amd64/`) and host (headless harness, unit tests, scenes, contact sheets) builds in WSL, the launcher pin check, the stamp; an app's own toolkit switches from its `cp0_config.mk` ([below](#toolkit-switches-of-one-app-cp0_configmk)) |
| `LAUNCHER_REF` | the launcher commit the apps build against ([the launcher pin](#the-launcher-pin)) |
| `scons/` | the scratch project's scons files: the SDK's project `SConstruct`, the component (`main.SConstruct`: cp0_lvgl + LVGL static, the launcher's FreeType glue, `-O2`, `--as-needed`) and the cross configuration (cp0_lvgl with the filesystem service only) |
| `headless/` | the PC harness (see its README): a plain LVGL display at any size, scripted keys and taps, PNG shots, layout checks, contact sheets |
| `tests/test_common.cpp` | unit tests of the keyboard rule, the command runner, the minimum-size rule and the lifecycle (off without a socket) |

## Rules every app follows

- `.desktop`: `X-Fullscreen=true`; `X-MinSize=WxH` only when the app's UI cannot fit a smaller screen (owner decision
  2026-11-12: no global minimum screen), and then the same numbers in `AppSpec` (its default is `min_w = min_h = 0`:
  no minimum, as in the template). An app
  with a portrait layout (PDA mode) also declares `X-Portrait=WxH` and the same numbers in `AppSpec.portrait_w/h`
  ([guidelines, portrait layout](../../docs/APP-GUIDELINES.md#portrait-layout-x-portrait)); without it the launcher
  runs the app turned on a portrait panel.
- Layout from the layout service only (`cp0_ui_metrics_get()`, `cp0_ui_roller_page()`, the widgets): no pixel constant.
- Keyboard first, every action by keys and by touch; a short Esc at the root page ends the app; the 3 s Esc hold is the
  launcher's.
- Commands through `async_run` (never `system()` or a blocking `popen()` on the LVGL thread).
- Multitasking: `X-Background=freeze` (stopped while hidden) or `run` (keeps working, draws nothing) in the `.desktop`
  file, or nothing (the app owns the panel until it exits); the choice and its reason in the README.
- Build: `build.sh` of the app calls `build_app.sh`; the binary links cp0_lvgl and LVGL statically and needs only
  libinput, libxkbcommon, libfreetype, libstdc++ and libc at run time.

## Toolkit switches of one app (`cp0_config.mk`)

Optional parts of `cp0_lvgl` that are off by default (Kconfig switches such as `CONFIG_CP0_LVGL_MAP`, the map engine)
are switched on for one app by a file `apps/<id>/cp0_config.mk` holding Kconfig lines (`CONFIG_CP0_LVGL_MAP=y`, `#`
comments). `build_app.sh cross` appends it to the app's scratch configuration (both architectures; the log line
`== <id>: toolkit switches from cp0_config.mk: ...` says so) and `headless/Makefile` includes it: with
`CONFIG_CP0_LVGL_MAP=y` the harness binary of that app also compiles `cp0_lvgl/src/map` (`-DCONFIG_CP0_LVGL_MAP=1`,
`-ldl`; the unit tests and `test-common` stay without it). An app without the file builds exactly as before, and the
shared `scons/cross_config_defaults.mk` never carries an app's switch. Deck Atlas is the first user
(`apps/deck-atlas/cp0_config.mk`); a map app then lists `libsqlite3-0` (and `libcurl4t64, ca-certificates` for online
sources) in its `depends`, since the engine loads them at run time.

## amd64

The same source builds for x86-64 PCs (report 028 of the launcher docs, X8): `build.sh cross --arch amd64` (or
`build.sh --arch amd64` for the host tests as well).

- **Where.** A native build in the launcher's amd64 WSL tree (`LAUNCHER_TREE_AMD64`, default
  `~/zero7/<launcher folder>-amd64`, which the launcher's `tools/dev/wsl-build.sh --arch amd64` syncs and seeds), with
  the cross configuration minus the toolchain prefix and the NEON lines (written as
  `linux_x86_64_native_cp0_config_defaults.mk` in the scratch project, as the launcher's own native configuration).
- **Needs.** gcc, g++ and the -dev packages found by pkg-config (`sudo apt install libinput-dev libxkbcommon-dev
  libudev-dev libdbus-1-dev libglib2.0-dev libfreetype-dev`). A private root of them works too: `PKG_CONFIG_PATH` and
  `CONFIG_TOOLCHAIN_FLAGS` (`-isystem <root>/usr/include ... -L<root>/usr/lib/x86_64-linux-gnu
  -Wl,-rpath-link,<root>/usr/lib/x86_64-linux-gnu`) in the environment.
- **Output.** The stripped binary in `<app>/root.amd64/usr/share/APPLaunch/bin/<app id>` and
  `<app>/root.amd64/usr/share/doc/<app id>/build-info` (`built <date> x86_64`; `--version` says `x86_64 build`).
  `root/` keeps the arm64 binary. `tools/make_registry.py` lays `root.amd64/` over `root/` for the amd64 package
  when `app.json` lists `"arch": ["arm64", "amd64"]` (the repository README, section amd64).
- **Same pin, same tests.** One `LAUNCHER_REF` for both architectures; the host build (harness, unit tests, scenes)
  is the same whatever `--arch` says (it always uses `LAUNCHER_TREE`). The binary needs glibc 2.38 or newer and the
  same libraries as on arm64.
- **Check before marking an app amd64.** Nothing Pi-only on its main path (vcgencmd, `/proc/device-tree`, GPIO, the
  Pi's UARTs): such a source must be optional, as System Monitor's firmware flags are.

## Status strip and title

Not copied here: apps use the launcher's own `cp0::ui::StatusStrip::add(page->header())`, `cp0::ui::add_title` (the
`Page` title factory) and `cp0::ui::status_strip_left()` (the `strip_left` of `cp0_ui_roller_page()`) from
`cp0_ui_widgets.hpp`, pinned by `LAUNCHER_REF`. The strip reads the battery itself (a `/sys/class/power_supply`
battery, else the fuel gauge named by `$APPLAUNCH_GAUGE`, the HackBerry's MAX17048), then the launcher's `status.state`
feed while the launcher process is alive (from v0.8.5: Wi-Fi, Bluetooth and battery as the home grid shows them; from
the pin `3f6579f` also the SSH indicator), else sysfs / procfs (the Wi-Fi interface whatever its name, not only `wlan0`;
no SSH indicator); fonts come from the launcher's `/usr/share/APPLaunch/share/font`. Header controls stay left of
`status_strip_left()`: the battery widens the strip, and the SSH indicator's slot is always kept free.

The strip's drawing and reading code are compiled into each binary at the pin, so **values the feed carries reach the
apps without a rebuild, a change to the drawing does not**: moving `LAUNCHER_REF` moves the strip; rebuild every app
and compare the header shots with the launcher's. Details, and what else the launcher publishes for apps
(`board.state`, `launcher.sock`, the volume and brightness keys):
[guidelines, section 3](../../docs/APP-GUIDELINES.md#3-the-launcher-contract).

## The launcher pin

`LAUNCHER_REF` is **`a19b03ee`**, launcher main after #217, part of the release **v0.10.12**: in the shared `cp0::ui::TextField` a selection or caret handle keeps its drawn stem and dot but lets a tap on the rest of its touch area through to a widget under the finger that takes taps (a button, a row, another field), and a bubble button no longer runs when the finger is lifted off it (`docs/dev/clipboard.md` of the launcher). No API change and no drawing change; an app gets it by a rebuild. `build_app.sh --strict` needs `LAUNCHER_SRC` at `a19b03ee06febe57162d9a338b4a25c5a9a4da4b`. Published at this pin (2026-11-30): Cassette 0.4.3, Deck Atlas 0.2.1, Home Assistant 0.3.1, Klondike Solitaire 0.1.2, Net Toolbox 0.5.2, Serial Console 0.6.2, VHS 0.1.3, Vinyl 0.8.2 and viz1090 0.3.3 (its intro screen); Mesh Hop 0.8.3 and mmWave Radar 0.1.1 are published at `28817a5`, and Markdown Notes, Mine Field, Net Walk, RSS Reader and System Monitor at `3f6579f`.

Earlier pins, what each added and which apps were built at it: [pin history](docs/PIN-HISTORY.md).

## Multitasking (hidden and shown again)

The launcher's toolkit does the app side of APP-CONTRACT section 13 (`cp0_app_lifecycle_lvgl.h`, pinned by
`LAUNCHER_REF`); `platform.cpp` starts it after the app's UI exists, only when the launcher gave a control socket
(`APPLAUNCH_LIFECYCLE=1`, `APPLAUNCH_CONTROL_FD`). From the run loop, without a thread: **hide** = no framebuffer write
and nothing rendered (LVGL's invalidation off), the press in progress cancelled, the keyboards let go (held keys and Alt
released), the key queue emptied, `ack`; **show** = the keyboards and the touch screen read again from a clean state, what was typed meanwhile
dropped, a full repaint, `ack`; **close** = `request_quit(0)`, the same exit as Esc at the root. Alt+Tab is the
launcher's: Tab with Alt held never reaches the app. A `run` app checks `cdk::hidden()` to skip work that only feeds the
screen. The headless harness plays the launcher in a scene with `lifecycle` (`headless/README.md`).
