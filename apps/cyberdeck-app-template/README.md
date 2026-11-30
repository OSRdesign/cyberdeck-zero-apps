# App Template (`cyberdeck-app-template`, draft)

The starting point of a native full-screen app for the deck, and the proof that the shared code in
[`apps/_common`](../_common/README.md) works. It is a **draft** (`"draft": true` in `app.json`): `tools/make_registry.py`
never publishes it.

It is a native `X-Fullscreen=true` app linking the launcher's `cp0_lvgl` (report 024, platform (a)): the launcher's
own display backend, keyboard reader, widgets and on-screen keyboard run inside the app's process, so the app looks and
behaves like the launcher's Settings on every screen: it declares no minimum screen (`AppSpec` min 0, no `X-MinSize`).

Rules and good practice (with a checklist to tick before publishing): [`docs/APP-GUIDELINES.md`](../../docs/APP-GUIDELINES.md).

**Descriptor.** The `summary` and `description` of `app.json` are the only text the launcher shows (Settings > Apps):
a summary line of at most 80 characters, then what the app is, its main features and what it needs (keyboard, USB
dongle, network, a minimum screen when the app declares one), nothing more. Summary + description together: at most 500 characters (the launcher
cuts a longer text at 500 with dots). The long documentation lives in the app's README, like this one, for reading on
a computer. The template's own `app.json` is an example; `python3 tools/check_descriptors.py` checks the rule.

## What it shows

| Piece | Where |
|---|---|
| Page with the title, the shared status strip and the on-screen Esc (`cp0::ui::Page`, `cp0::ui::StatusStrip`, `cp0::ui::add_title`, all from cp0_lvgl) | every page |
| Roller with Nav, Toggle, Info and Busy rows (`cp0::ui::Roller`) | root |
| InfoTable: what the app learnt from the launcher contract and the layout service | Device info |
| TextField with the app-side on-screen keyboard (shown only when no physical keyboard is connected, the launcher's rule; `_common/osk_policy`) | Name |
| Dialog with Cancel (Esc) and a primary button (Enter) | Reset |
| A background command whose lines arrive live in a Busy row, with a timeout (`_common/async_run`) | Run a command |
| Under a declared minimum, the "needs WxH" notice (the template declares none, so it never shows; it appears once you add `X-MinSize`) | at start (only with a minimum) |

Keys: Up / Down move, Enter or Right opens, Esc or Left goes back; at the root a short Esc (or the header's Esc) ends
the app. Holding Esc 3 s is the launcher's watchdog. Touch: a tap on a row moves the highlight, a tap on the
highlighted row opens it, a drag scrolls.

Everything is laid out from the launcher's tokens (`cp0_ui_metrics_get()`, `cp0_ui_roller_page()`): no pixel constant
in `src/`.

## Layout

```
app.json                      "draft": true, version, depends (libfreetype6, libinput10, libxkbcommon0)
build.sh                      calls ../_common/build_app.sh (cross | host | all)
src/main.cpp                  cdk::run(cdk::app_spec(), argc, argv): the device runner
src/ui/app_spec.cpp           id, title, minimum screen (none; = X-MinSize if you declare one), the UI builder
src/ui/template_app.*         the pages (LVGL)
src/core/template_core.*      the logic without LVGL: navigation, the name rule, the command state, the info rows
tests/test_core.cpp           unit tests of core/ and of the package files (.desktop keys, app.json)
tests/scenes/*.scene          headless scenes: every widget at 5 sizes, a start without
                              the launcher
root/                         the package tree (the binary is written by build.sh cross)
```

## Build

In WSL (the launcher build tree `~/zero7/launcher` with its SDK; see `_common/build_app.sh -h`):

```sh
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/cyberdeck-app-template/build.sh host    # tests + contact sheets
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/cyberdeck-app-template/build.sh cross   # aarch64 binary into root/
python3 tools/make_registry.py --only cyberdeck-app-template --out C:/somewhere/outside/packages   # the .deb (draft)
```

`--version` of the binary prints the app version, the launcher commit it was built against and whether that matches
`apps/_common/LAUNCHER_REF`.

## Multitasking

The template declares `X-Background=freeze` (0.1.1), the cheap default: under a launcher with multitasking on it can be
left open in the background, stopped, and brought back as it was; `_common` does the rest (APP-CONTRACT section 13 of the launcher; [guidelines](../../docs/APP-GUIDELINES.md#multitasking-hidden-and-shown-again-x-background)).
`tests/scenes/lifecycle.scene` plays the launcher. Choose `run` only for work that must go on while hidden, and none
for an app a pause would falsify.

## Text fields and the clipboard

Every `cp0::ui::TextField` built at the current pin (the template since 0.1.2) has these with no code in the app. The
details are in the launcher's `docs/dev/clipboard.md`.

| Topic | What to know |
|---|---|
| Keys (on by default) | Shift+Left / Right / Home / End select; Ctrl+A all, Ctrl+C copy (nothing selected: the whole field), Ctrl+X cut, Ctrl+V paste; also Ctrl+Insert, Shift+Insert (paste) and Shift+Delete (cut) |
| Touch (on by default) | a tap places the caret and shows a handle; a tap on the handle opens the Cut / Copy / Paste / Select all bubble; a double tap selects a word. Nothing shows until a finger taps in the field |
| Opting out | in the `TextFieldSpec`: `clipboard_keys = false` leaves the Ctrl, Insert and Delete shortcuts above to the app (Shift+arrows still select); `clipboard_touch = false` removes the bubble, the handles and the double tap (a tap still places the caret). Opt out only when the app needs them itself, as a terminal line field that sends Ctrl codes to a port does (Serial Console sets both) |
| Password fields | no Copy and no Cut, by key or in the bubble; Paste works |
| Paste | cut silently at `max_bytes` (UTF-8 bytes, not characters); a single-line field drops line breaks, a Number field keeps only digits. Check the text on submit as for typed text (the template's name rule) |
| Layout | a shown handle has a touch area of one touch target (about 7 mm) below the text line. Its drawn stem and dot always belong to the handle; elsewhere in that area a button, a row or another field under the finger takes the tap (a low touch on a button presses the button; launcher pin `a19b03ee` or later). Where nothing tappable lies underneath, the whole area is the handle's. Keep tappable things clear of the drawn dot |
| Launcher | the clipboard needs launcher **0.10.12 or later**. On an older one selection and handles still work, but Copy, Cut and Paste do nothing and show no error (Cut keeps the text; the bubble offers no Paste) |

An app with Copy or Paste controls of its own calls `cp0_app_clipboard_set` / `_get` (`cp0_app_client.h`), only on an
action of the user, and never logs the text.

## What the launcher gives the app

The status strip comes from `cp0_lvgl` at the pin (`apps/_common/LAUNCHER_REF`) with Wi-Fi, Bluetooth and the battery,
read from the launcher's `status.state` feed (the template sets no source; its header keeps its controls left of
`status_strip_left()`). The template uses nothing else of what launcher v0.8.6 added (`board.state`, the level keys of
`status.state`, beeps and toasts over `launcher.sock`); an app that wants them reads
[guidelines, section 3](../../docs/APP-GUIDELINES.md#3-the-launcher-contract) (the launcher's APP-CONTRACT.md is the
normative text) and needs a pin at the v0.8.6 commit or later for the `cp0_lvgl` readers and client.

## Making a new app from it

1. Copy the folder to `apps/<id>`, rename the `.desktop` file, the icon and the doc folder after `<id>`, delete the
   copied binary (`root/usr/share/APPLaunch/bin/cyberdeck-app-template`), set `Name`, `Exec` and `Icon` in the
   `.desktop` file, put the new names in the doc folder's `copyright`, and set `share_code`, `package`, `title`,
   `version`, the descriptor and `source_repo` in `app.json` (keep `"draft": true` until it is reviewed).
2. Change `--name` in `build.sh` (a scons project name: letters and digits), `id` / `title` in `src/ui/app_spec.cpp`
   and the template's id in the package test of `tests/test_core.cpp` (`test_package`).
3. Replace `src/ui` and `src/core` with the app; keep the logic in `core/` with its tests.
4. Write scenes for its pages; `build.sh host` must pass at every size before a board test.

## Credits and licences

<!-- branding-allow-begin: credit of the cp0_lvgl runtime linked into the binary (MIT) -->
MIT. The binary contains the launcher's `cp0_lvgl` runtime (M5Stack Technology CO LTD, MIT) and LVGL (LVGL Kft, MIT);
see `root/usr/share/doc/cyberdeck-app-template/copyright`. The fonts are the launcher's, read at run time; none is
shipped. The icon is a placeholder.
<!-- branding-allow-end -->
