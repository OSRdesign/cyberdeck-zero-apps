# Mesh Hop: development notes

Back to the [app page](../README.md).

## Background

A full-screen client for [MeshCore](https://github.com/meshcore-dev/MeshCore) LoRa mesh networks. The radio is a separate
**companion radio board** (a *node*) reached over the deck's USB port, over **Bluetooth LE** or over **Wi-Fi** (MeshCore's
companion firmware for USB, BLE or Wi-Fi); the deck is its screen and keyboard. Everything works **by touch or by keyboard**, on any screen from **640x480** up. Mesh Hop replaces the 320x170 UI of
[MeshZero](https://github.com/OSRdesign/cyberdeck-zero-apps/tree/462b51bfa2c58b32d28d0bb16f9a111cc89e81d1/apps/meshzero) (removed from this repository on 2026-11-02) and keeps its core: the serial transport, the protocol, the client, the model and the history
store (`src/core/`, with unit tests).

## For developers

```
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/mesh-hop/build.sh cross        # aarch64, into root/usr/share/APPLaunch/bin/mesh-hop
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/mesh-hop/build.sh host         # PC: shared harness + scenes, mesh-hop-script, unit tests
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/mesh-hop/build.sh all --strict # both, warnings as errors
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/mesh-hop/build.sh flows [WxH]  # the 23 simulator flows (tests/flows), about 17 minutes
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/mesh-hop/build.sh flows sizes  # shell, pages and chats at the five sizes and at the HackBerry's density
```

Mesh Hop is a native full-screen app on the shared app platform (`apps/_common`, see `apps/_common/build_app.sh -h`): it links the
launcher's `cp0_lvgl` (pinned by `apps/_common/LAUNCHER_REF`) for the display, touch, keyboards, status strip, the page header, the
dialogs and the on-screen keyboard (with the shared rule of `apps/_common/osk_policy`), and lays every page out from the layout
service's tokens (`mesh_app.cpp` `layout_body()`, `layout_chats()`).

* **Simulator**: `tools/meshcore_sim.py` simulates a board on a pseudo-terminal (`--contacts N`, `--manual-add`, `--new-nodes N`,
  `--fw-level N`, `--old-firmware`, `--no-gps-var`, `--heard-back N`, `--identity A|B`, `--reset-format-delay SEC` and more: see its
  header; stdin commands `newnode`, `reboot`, `swap`); `--tcp PORT` serves a TCP client instead (a node on Wi-Fi). Its remote
  repeaters and rooms answer logins like the firmware (report 036): an empty guest password by default (`--guest-password`,
  `--admin-password`, or `$MESHHOP_SIM_GUEST_PASSWORD` / `$MESHHOP_SIM_ADMIN_PASSWORD`), no answer to a wrong password, one
  pending login at a time, `--remote-delay SEC`, `--remote-drop N|all` (stdin `drop N|all|0`), stdin `remote-reboot [all]`, and
  `--remote-cases` for a duplicate name, a hex-looking name and names with spaces. They also answer the read-only requests (slice
  S2): status, neighbours (`--neighbours N`, paged like the firmware) and owner info (`--owner-info`, `--remote-fw`) to a logged-in
  board, the anonymous owner request only on a direct route and 4 per 180 s, and `--old-repeater` (no owner info, no anonymous
  answers, neighbours for admins only); 0.8.1: `--learn-path` (an answer to a login or request sent by flood brings a route back:
  the contact is 1 hop away and the board pushes PATH_UPDATED, 0x81). Its names (Alice, Bob, Zed...) are invented. `MESHHOP_DEMO=<scenario>` plays the start page with pretend USB ports and Bluetooth
  (`src/core/node_demo.hpp`).
* **Flows**: the scripts in `tests/flows/` drive `mesh-hop-script` (`--script f --shot-dir d [--size WxH] [--ppmm N]`: the shared
  headless harness at any size and density). Commands: `key`, `type`, `tap "label"`, `tapfield n`, `tapkey "label"` (a key of the
  on-screen keyboard), `hold`, `keyboard on|off`, `shot`, `dump`, `bench`, `sim <line>`, `@panes1` / `@panes2`, `fill`, `check` (the
  shared layout checks and the size rules of every control; any finding fails) and `expect`. The first line of each script names
  its simulator options; `run_flows.sh` runs all of them. The seed scripts write test histories: `seed_chats.py` (`chats_run.sh`),
  `seed_history.py` (`history_run.sh`, `p2_run.sh`); `presets_run.sh` puts a local web server in place of `api.meshcore.nz`.
  0.7.0: `repeater_run.sh` (`repeater.script` with a keyboard, `repeater-touch.script` by touch only; the simulator's
  `--remote-cases --contacts 6`) runs the Repeater page, the Search of Contacts, Tools and MY CONTACT at 640x480 and 800x480;
  `cli_run.sh` (with `MESHHOP_MESHCLI`, the mccli of `build.sh cli`) adds `cli-repeater.script`: an admin login on the page, More >
  Open in CLI, `ver` with no `login` typed, then (0.7.2) Open in CLI from the pages of two of the same name, a name with spaces and a
  hex-looking name (each sends its own full key). 0.7.2: `repeater.script` and `repeater-touch.script` also show the route in the
  login box and Reset path from the box (Ctrl+R, a tap) and from More. 0.8.1: `repeater_s2_run.sh` runs the read-only view (the hub and
  its three screens) at 640x480 and 800x480: `repeater-s2.script` (a keyboard: the status by itself after a login, the hub's
  summaries, each screen with its Refresh and Cancel, Neighbours and Owner reading themselves once, More neighbours, Refresh all
  from the hub and its stop, More, the owner without a login, a flood contact whose guest login brings a route back, the answers
  lost on the air; `--neighbours 24 --owner-info ... --learn-path`), `repeater-s2-old.script` (`--old-repeater`) and
  `repeater-s2-touch.script` (touch only).
* **Scenes** of the shared harness (`tests/scenes/`) and the **unit tests** (`tests/unit/`) run with `build.sh host`.
* **Package**: `python3 tools/make_registry.py --only mesh-hop --out <a folder outside packages/>` (arm64), then the
  same with `--arch amd64`; add `--owner OSRdesign --repo cyberdeck-zero-apps` when the checkout has no `origin` remote. Run it with
  Windows Python from the checkout so the files get modes 644 / 755.
* **Building the amd64 package** (the binary in `root.amd64/`, for PCs; `make_registry.py` lays it over `root/`): rebuild it with
  every release, the arm64 build does not touch it. It is a native build in the launcher's amd64 tree
  (`LAUNCHER_TREE_AMD64`, default `~/zero7/<launcher folder>-amd64`, made by the launcher's `tools/dev/wsl-build.sh --arch amd64`)
  with the -dev packages of libinput, xkbcommon, libudev, dbus-1, gio-2.0 and freetype2. Without `sudo apt install` on the build
  box, unpack those -dev .debs and their libraries into a private root (`dpkg-deb -x <deb> <root>`, here
  `~/zero7/xb-amd64-devroot/root`) and point the build at it:

  ```
  R=$HOME/zero7/xb-amd64-devroot/root; L=$R/usr/lib/x86_64-linux-gnu; PC=$HOME/cdk-build/mesh-hop/amd64-pc
  mkdir -p $PC; for f in $L/pkgconfig/*.pc; do        # the .pc files with their prefix moved into the root
      sed "s|^prefix=/usr|prefix=$R/usr|; s|^libdir=/usr/lib/x86_64-linux-gnu|libdir=$L|; s|^libdir=\${prefix}/lib/x86_64-linux-gnu|libdir=$L|" "$f" > $PC/$(basename "$f"); done
  export PKG_CONFIG_PATH=$PC PKG_CONFIG_SYSTEM_LIBRARY_PATH=$L
  export CONFIG_TOOLCHAIN_FLAGS="-isystem $R/usr/include -isystem $R/usr/include/x86_64-linux-gnu -L$L -Wl,-rpath-link,$L"
  export LAUNCHER_SRC=<the launcher checkout at the pinned commit> CDK_BUILD=$HOME/cdk-build/mesh-hop-amd64   # a fresh build folder
  sh apps/mesh-hop/build.sh cross --arch amd64 --sync
  ```

  It prints the binary's size and NEEDED libraries (libinput, xkbcommon, freetype, libstdc++, libc...) and writes
  `root.amd64/usr/share/doc/mesh-hop/build-info`. Use a build folder (`CDK_BUILD`, and `LVBUILD` for the host LVGL objects) of its
  own: one shared between builds once mixed objects and the binary crashed. Check `file root.amd64/usr/share/APPLaunch/bin/mesh-hop`
  (x86-64) and that build-info names the new version before packaging.

| Path | What |
| --- | --- |
| `src/core/` | transport, protocol, client, model, store, clock policy, presets (`radio_presets.inc` is the dated data file), preset feed, channel keys, firmware features, contact groups, message search, log, the radio log parser and echo tracker, the packet log, the remote login queue of the client (log in / out of a repeater or room, one request at a time, the session table: report 036) and the password store shared with meshcore-cli (`passwords.*`: `<data>/cli/.config/meshcore/<key>.pass`); the read-only requests on that queue (report 036 slice S2: `request_status`, `request_neighbours`, `request_owner`: BINARY_REQ 50 and ANON_REQ 57, the push 0x8C matched by its tag; the parsers of the status, the neighbour pages and the owner info in `protocol.*`; `neighbour_name()` in `model.*`; 0.8.1: PATH_UPDATED reads the contact back, the role of an old node's login, the 25 s floor of a later neighbours page) (no LVGL; unit tested: `tests/unit/test_remote.inc`, `test_remote_s2.inc`, `sim_remote_check.py`) |
| `src/core/ble/` | the Bluetooth LE link to a BLE companion board: BlueZ over sd-bus loaded at run time, the link state machine, an `ITransport`, a fake for the tests; see [`docs/BLE.md`](BLE.md) |
| `src/core/tcp_transport.*`, `nodes.*`, `node_demo.*` | the TCP transport (and the "no node chosen" one), what the deck remembers about the nodes (`nodes.txt`), the start page's demo worlds; see [`docs/CONNECT.md`](CONNECT.md) |
| `src/ui/ui_nodes.*` | the rows of the start page "Choose a node" (no LVGL; unit tested) |
| `tools/ble_probe.cpp`, `tests/ble/` | the BLE probe to run on the deck (`tools/build_ble_probe.sh`) and its test against a mock BlueZ on a private D-Bus (`tests/ble/run_mock.sh`) |
| `src/ui/ui_logic.*`, `ui_phase2.cpp`, `ui_pages.*` | keys, editor filters, formatting, chat and contact rows, filters and sort, selection, groups, details, Nearby, search, statistics, popups, the Settings layout, the Back rule (no LVGL; unit tested) |
| `src/ui/key_bridge.*` | the platform's keys to the app's key events, with the US / FR tables (no LVGL; unit tested) |
| `src/ui/stage.*`, `session.hpp`, `app_spec.cpp` | the keyboard bridge, the tick timer, the app's spec for the shared runners |
| `src/ui/ui_repeater.*` | 0.7.0: Home's rows and the page loop, the Tools rows, what a tap on a contact opens and its Options, MY CONTACT's key text, the Repeater page's rows, More's order and the login box's texts (errors, the wait, the route line, Reset path's answers), the CLI's `to` line; 0.8.1: the read-only view (the hub's rows and summaries, each screen's rows and line, their states and error texts, every value's format, `RepeaterReads`: what the page read, the one-at-a-time queue of Refresh, the automatic first read of a screen) (no LVGL; unit tested: `tests/unit/test_repeater_ui.inc`) |
| `src/ui/mesh_app.*` | the shell (Home, header, status line, hint line, dialogs), the pages (0.7.0: Tools, the Search of Contacts), Chats in one or two panes, the text fields and the on-screen keyboard, the virtual row list |
| `src/ui/repeater_page.cpp` | 0.7.0: the Repeater page of a repeater or room and its login box (report 036 slice S1); 0.8.1: its read-only view, the hub and a screen per section, Refresh / Cancel, Refresh all (slice S2) |
| `src/ui/cli_page.*`, `cli_logic.*` | the CLI page (meshcore-cli on a pty through the relay, the line console, Help; 0.7.0: Open in CLI; 0.7.2: no To… picker); its logic unit tested (`tests/unit/test_cli_ui.inc`) |
| `src/main.cpp` | `cdk::run` (apps/_common: display, touch, keyboards, signals, the "needs 640x480" notice) |
| `tests/flows/`, `tests/scenes/`, `tests/unit/` | the simulator flows and `mesh-hop-script`, the shared harness's scenes, the unit tests |
