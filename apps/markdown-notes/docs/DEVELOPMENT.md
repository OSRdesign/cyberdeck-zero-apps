# Markdown Notes: development notes

Back to the [app page](../README.md).

## Background and status

Notes as plain Markdown files in one folder on the deck, the **vault** (`~/Notes` by default): write them, read them
with headings, lists, task boxes and links, open any note by typing part of its name. The files stay plain `.md`, with
sub-folders as you like, so any Markdown editor reads them and the folder can be kept in sync with Syncthing, rsync or
git ([Sync](../README.md#sync)); the app does not sync by itself. A native app (kind A of the [guidelines](../../../docs/APP-GUIDELINES.md)):
its own screens on the launcher's `cp0_lvgl`, every function by touch and by keyboard. Design and decisions: launcher
report 037 (`docs/dev/reports/037-notes-app.md`), slice N1 "write and read notes".

**Status: first release, slice N1** (unit tests, scenes and scripted flows in the headless harness;
board test plan: [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md).

## Build and test

In WSL (the launcher build tree with its SDK; see `apps/_common/build_app.sh -h`):

```sh
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/markdown-notes/build.sh test                # unit tests
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/markdown-notes/build.sh host                # + harness, scenes, runner
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/markdown-notes/build.sh sim both            # the flows, 640x480 + 800x480
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/markdown-notes/build.sh ui                  # the flows at four sizes
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/markdown-notes/build.sh cross               # aarch64 into root/
wsl -e sh /mnt/c/CLAUDE/zero7/cyberdeck-zero-apps/apps/markdown-notes/build.sh cross --arch amd64  # x86-64 into root.amd64/
python3 tools/make_registry.py --only markdown-notes --out <a folder outside packages/>               # the .deb
```

- `tests/unit`: the core (vault walk, names, text codec, atomic save, changed-on-disk check, trash, settings, ranking,
  links, tasks, dates, md4c's block model) and the UI logic (rows, menus, words, text sizes, the preview's layout and
  ring, link plans, the editor's offsets).
- `tests/scenes`: the shared harness's scenes (Home at six sizes with the header title check, the pages and the
  on-screen keyboard at 640x480, 800x480, 720x720 and 1280x800, multitasking, no contract, the "needs 640x480" notice;
  PDA mode at 480x800, 480x640 and 800x1280: `portrait` (the pages), `portrait-keyboard` (Open, New note, the editor, its
  options box and the help with the on-screen keyboard) and `portrait-band` (the same with the handwriting band: written
  letters, the strip's keys, Keyb and its cross, hide and show). `portrait-band` writes into notes, in its own copy of
  the vault (`/tmp/markdown-notes-scene-vault-band`), each size into its own note).
- `tests/flows`: `markdown-notes-script` runs twelve scripts on seeded vaults: create and type, Esc back and reopen, preview
  and tick, links (create, follow, a web address), Today, delete to `.trash`, a conflict on disk, typing with the
  on-screen keyboard (touch only), the keyboard going away while a field is open (the real policy on input.state), the
  Markdown help (from the editor with an unsaved edit, from the preview), the caps, and every screen.
- `tests/board/big-note.sh` writes a 100 KB note into the vault (the lag test); the board protocol is
  [`tests/BOARD-TESTS.md`](../tests/BOARD-TESTS.md).

The icon: `python apps/markdown-notes/tools/make_icon.py` (Pillow; the shared helpers of `tools/icons`).
