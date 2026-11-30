# Launcher pin history

Back to [apps/_common](../README.md#the-launcher-pin), which describes the current pin.

## Published builds and their pins (2026-11-30)

The published builds at that pin (their `build-info`) are Cassette 0.4.3, Deck Atlas 0.2.1, Home Assistant 0.3.1, Klondike Solitaire 0.1.2, Net Toolbox 0.5.2, Serial Console 0.6.2, VHS 0.1.3, Vinyl 0.8.2 and viz1090 0.3.3 (its intro screen; the map's display bridge is the one of 0.3.2), all published on 2026-11-30; none of these `a19b03e` packages has a recorded board test. The builds of Reticulum 0.3.6 and the app template 0.1.2, drafts that are not published, are at that pin too. The other published packages are older: Mesh Hop 0.8.3 and mmWave Radar 0.1.1 at `28817a5`; Markdown Notes, Mine Field, Net Walk, RSS Reader and System Monitor at `3f6579f`, the SSH indicator commit of launcher v0.8.12.

## Earlier pins

Before it, `LAUNCHER_REF` was `ee524a5`, launcher main after #216 (the clipboard, also part of v0.10.12): the `clipboard` verb of `launcher.sock` with `cp0_app_clipboard_set/_get/_clear` in `cp0_app_client.h` (an older launcher answers `err unknown`: `CP0_APP_CLIPBOARD_UNSUPPORTED`), `clipboard` in `board.state` `requests=`, and in the shared `cp0::ui::TextField` the selection (Shift+arrows, Ctrl+A/C/X/V, double tap for a word) and the touch bubble that appears only after a finger selection (nothing changes on a screen where nothing is selected; a terminal-style field opts out, see `docs/dev/clipboard.md` of the launcher). An app gets this with no code of its own once rebuilt at this pin; Copy and Paste buttons of its own use the client calls, only on an action of the user, never logging the text. The diff of `ext_components/cp0_lvgl` and `projects/APPLaunch/main/lvgl` from `28817a5` also holds Bluetooth device facts, status/board state fields and roller helpers (readers an app calls only if it wants them). The apps built at `28817a5` or older keep their packages and move at their next rebuild; the pin check of `build_app.sh` prints `differs` for an app until its checkout of the launcher is at this commit (`LAUNCHER_SRC` was at `ee524a5f8559c6d721960b04cc3efcb070bd98b5`; build with `--sync`). First app at that pin: Reticulum 0.3.6.

Before it, `LAUNCHER_REF` was `28817a5`: launcher main after #146 and #147 (in a release since v0.10.0): the **map engine** of `e3a2899` with its first fixes, all inside `cp0_lvgl/src/map`, `include/cp0_map*.h` and the harness's map scene, so still compiled only with `CONFIG_CP0_LVGL_MAP=y` (default n). #146 adds `cp0_map_on_view_change()` (a callback when the widget's view changes), per-zoom coverage for converted folders, the `*` cache invalidation, and the `cp0_map_source_info_t` fields `tiles`, `imported`, `source_path` and `has_zoom_extents`; #147 is documentation only. Nothing else the apps compile changed between the two pins (the diff of `ext_components/cp0_lvgl`, `projects/APPLaunch/main/lvgl` and the render harness configuration touches only the map files), neither `scons/cross_config_defaults.mk` nor `headless/Makefile` compiles `src/map`, so the existing apps behave as at `e3a2899`: rebuilt at each pin they differ only by the commit hash `build_app.sh` stamps into them (checked with mmwave-radar and Klondike Solitaire). The apps published then kept their builds until their next rebuild. `build_app.sh` needs a checkout
of the commit `28817a50cfbc52e8b394390ef49dcbbab7586deb` as `LAUNCHER_SRC` (`git fetch origin main`). From this pin the
launcher's `sync_tree` (#140, which `build_app.sh --sync` runs) writes LF line ends: a WSL checkout with LF line ends
(`core.autocrlf` unset) equals the synced tree; a Windows checkout (CRLF) does not, so build from it with `--sync` every
time.

Before it, `LAUNCHER_REF` was **`e3a2899`**, launcher main after v0.9.4 (#145, in a release since v0.10.0): the **offline map engine** in
`cp0_lvgl` (`include/cp0_map.h`: Web Mercator, MBTiles / PMTiles readers, the shared tile store, the RAM tile cache,
online sources with a viewing cache, the LVGL map widget), which Deck Atlas needs and Mesh Hop's map tab will use. It is
compiled only with `CONFIG_CP0_LVGL_MAP=y` (Kconfig, default n), which neither `scons/cross_config_defaults.mk` nor
`headless/Makefile` sets: an app that does not ask for it builds without a line of it; a map app sets it in its own
`cp0_config.mk` ([above](../README.md#toolkit-switches-of-one-app-cp0_configmk); Deck Atlas does). The pin also brings the toolkit changes of v0.9.1 to v0.9.4: `cp0_display_repaint_all()` (v0.9.1,
the launcher's own repaint after a system suspend; no app calls it), the **narrow portrait shell** of v0.9.4 (#137: on a
portrait canvas under 480 px wide, 320x480 on a 480x320 panel turned, the Compact tokens with 16 px body text, a 40 px
bar with the Esc at the left edge, 44x30 with its tap area over the whole bar height, no page title, no writing band, the
overlays sized for it), and the render harness configuration without an LVGL draw thread (#132,
`projects/APPLaunch/tests/render/config/lvgl_config.h`, which `headless/` compiles LVGL with: `LV_OS_NONE`, so
`lv_lock()` does nothing in the PC harness and the unit tests; the device build keeps `LV_OS_PTHREAD`). No published app
declares an `X-Portrait` under 480 px wide (Deck Atlas is the first: 320x480), so the existing apps draw the same pictures as
at `3f6579f`; they keep their `3f6579f` builds and move to this pin at their next rebuild. viz1090's copies of the layout
service (`apps/viz1090/build/cp0_ui_metrics.[ch]`, `cp0_ui_roller.[ch]`) stay at `3f6579f`: they differ from this pin
only by the narrow portrait additions, which its 480x640 portrait minimum never reaches.

Before it, `LAUNCHER_REF` was **`3f6579f`**, launcher main after v0.8.11 (#113, part of the release v0.8.12): the **SSH indicator** in the
status strip. The strip reads `status.state` `ssh=` / `ssh_act=` and draws a terminal glyph in its leftmost slot while
someone is connected over SSH (blue, blinking white on traffic; with a battery it takes the percentage's place, so the
strip keeps its width), and `cp0::ui::status_strip_left()` always keeps that slot free: the header's Esc and title move
left on every screen without a battery (49 px at 640x480 and 1280x720, 35 px at 480x800), whether or not a session is
open; with a battery the header does not move ("100%" was already as wide). The title has that much less room: a
breadcrumb falls back to its last part sooner ("Klondike > Settings" is "Settings" at 720x720), a long title ends in
dots ("Markdown ..." at 640x480), and Serial Console leaves the speed out of its title at 640x480 (it moves to the line
under it). Nothing else of the toolkit changed
(`cp0_ssh_watch.c`, the launcher's detector, is new in `cp0_lvgl` but no app calls it). An app shows the glyph and the
new header only once rebuilt at this pin; until then it keeps its old header and shows no glyph. `build_app.sh` needs a
checkout of the commit `3f6579fe34b264e6f976830aba435010fb41df5c` as `LAUNCHER_SRC` (`git fetch origin main`)
whose files equal the WSL build tree's byte for byte (a tree synced from a Windows checkout has its line ends: give a WSL
checkout `core.autocrlf true` and compare with `diff -rq` before building). viz1090's display bridge carries copies of
the strip files (`apps/viz1090/build`, refreshed at this pin, with `viz_fb_shim.c`'s own copy of the slot rule and the
feed) and is built on a Pi (`build_on_pi.sh --bridge-only`).

Before it, `LAUNCHER_REF` was **`5f54d15`**, the launcher release **v0.8.11** (tag `v0.8.11`; PDA S4 phase 1, report 044: the
writing zone's band in an app run upright, `cp0::ui::zone_host`, `input.state` `hand=`). It was the test pin `6f37057`
(branch `pda-s4-plan`) until the release: the code under `ext_components`, `projects`, `SDK` and `tools` is identical, only docs differ. From v0.8.9 it changes no
pixel where the band is not shown: Serial Console's 352 earlier shots (292 landscape) and System Monitor's 259 are the
same pictures as the v0.8.9 builds' with the clock frozen (byte-identical, or in another run where the demonstration
world's text or the sampler's timing moved; System Monitor's About page shows the build stamp). Serial Console is built
at it (the band in its line field), and so are the portrait layouts of RSS Reader 0.2.0, Markdown Notes 0.2.0, Klondike Solitaire 0.1.0, Mine Field 0.1.0, Net Toolbox 0.5.0 and viz1090 0.3.0; the
other apps keep their builds.

Before it, `LAUNCHER_REF` was the **v0.8.9** commit `25927c3`, moved from v0.8.5 (`d0cb456`) for System Monitor 0.3.0, the first
app with a portrait layout: on the 480 px wide portrait canvases the v0.8.8 toolkit draws the narrow page header (an
18 px title, the last part of a breadcrumb, the status strip at 72 %), which a v0.8.5 build lacks ("Syste..." in the
header). At 640x480 and every other landscape size the toolkit draws the same pixels as at v0.8.5 (System Monitor's
landscape shots are byte-identical). The pin also brings the v0.8.6 readers and the socket client of `cp0_lvgl`
(`cp0_app_board_read()`, `cp0_app_client.h`). System Monitor 0.3.0 and Serial Console 0.5.0 are built at it (Serial
Console's landscape shots are the same pictures as at v0.8.5 too); every other app still carries a v0.8.5 build and
moves to this pin at its next rebuild (both architectures). `_common` has no launcher-request
wrapper yet.

Launcher **v0.8.7** (media keys of non-keyboard devices, the Windows key opening the app switcher, the sound-player
crash fix) lives in the launcher process: it needs no re-pin and no rebuild. So do **v0.8.13 to v0.9.3** (Settings >
Updates, Settings > Apps filtered by the registry's `min_size`, one-line tile names): their only toolkit change,
`cp0_display_repaint_all()` (v0.9.1), is the launcher's own repaint after a system suspend.
What needs a re-pin is a change to the drawing of the shared widgets (the status strip), not a change to the data or the
keys the launcher publishes ([guidelines, launcher versions](../../../docs/APP-GUIDELINES.md#launcher-versions-and-what-each-added-for-apps)).
