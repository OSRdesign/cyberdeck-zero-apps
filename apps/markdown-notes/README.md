# Markdown Notes

Version 0.2.1, category Productivity, package `markdown-notes` (arm64, amd64; tile name "Notes"). Notes as plain
Markdown files in one folder on the deck, the **vault** (`~/Notes` by default): write them, read them formatted, open any
note by part of its name. It needs a screen of at least **640x480** (portrait 480x640 in PDA mode) and a launcher with
full-screen app support; no network. No recorded board test.

## Screenshots

PC renders with test notes, not photographs of a panel.

| | |
|---|---|
| ![Editor](../../docs/screenshots/markdown-notes-editor-640x480.png) Editor, 640x480 | ![Markdown help](../../docs/screenshots/markdown-notes-help-640x480.png) Markdown help, 640x480 |
| ![Portrait editor](screenshots/01-portrait-editor-keyboard-480x800.png) Portrait with the on-screen keyboard | ![Handwriting band](screenshots/02-portrait-editor-band-480x800.png) Portrait with the handwriting band |

## Key features

* Home with Open or create, All notes, Recent, Today's note, New note.
* Preview with headings, lists, task boxes you can tick, and `[[wikilinks]]`; a plain editor that saves by itself.
* Safe with sync tools: atomic saves, and a Keep mine / Keep theirs question that loses neither version.
* Deleted notes go to `.trash`.

## Install

**Settings > Apps > Available > Markdown Notes**, from this repository's source
([how](../../README.md#install-apps-from-this-repository-on-a-deck)). Removing it leaves the vault and the settings.

## Keys and touch

Every function is reachable by touch through the rows and the options boxes (a 3 s hold on a note's row, on the
preview or on the editor's text); every action of a box shows its Ctrl key in grey for keyboard users.

| Function | Keys | Touch |
|---|---|---|
| Move, open, back | Up / Down, Enter (or Right), Esc (or Left) | tap a row to select it, tap it again to open; header Esc |
| Quit (at Home) | Esc | header Esc |
| Open or create | Ctrl+P | Home > Open or create... |
| New note / Today's note | Ctrl+N / Ctrl+D | Home rows; New note here in a folder |
| A note's options (Delete, Note info) | Ctrl+O | hold the note's row 3 s |
| Preview: scroll | Up / Down, Page Up / Down, Space, Home / End | drag |
| Preview: tick a box, follow a link | Tab / Shift+Tab ring one, Enter | tap it |
| Preview <-> Editor | Ctrl+E | hold the note 3 s > Edit / Preview |
| The note's options (preview, editor) | Ctrl+O | hold the note (the preview, the editor's text) 3 s |
| Note info | Ctrl+I (also on a note's row in a list) | options > Note info |
| Markdown help (what to type, how it looks, the keys; Esc comes back where you were) | Ctrl+H | options > Markdown help |
| Delete the note (to `.trash`, asked first) | Ctrl+Del (also on a note's row in a list) | options > Delete note |
| Save now | Ctrl+S (it saves by itself anyway) | |
| Tick the task of the cursor's line, or follow the link under the cursor | Ctrl+Enter | options > Tick task on this line; links in the preview |
| Insert the date and time ("2026-10-24 14:03") | Ctrl+T | options > Insert date and time |
| Indent / outdent the line | Tab (a real tab, shown as ⇥) / Shift+Tab | the on-screen keyboard's Tab |
| Cursor | arrows, Home / End (line), Ctrl+Home / Ctrl+End, Page Up / Down | tap in the text |
| On-screen keyboard | shows only while no keyboard is connected (the launcher's rule; a Bluetooth keyboard that went away counts for 10 min); its Esc puts it away | tap the text or the field to bring it back; Settings > On-screen keyboard says why it is not shown |

## Files the app keeps

| Path | What |
|---|---|
| `~/Notes/` | the vault (created on first start): your notes, `<name>.md`, in any sub-folders. `$NOTES_VAULT` or `vault=` in the settings chooses another folder |
| `~/Notes/.trash/` | deleted notes (moved there after a Yes; a name already there gets " 2", " 3"...). Delete them by hand to free the space; move one back to restore it |
| `~/Notes/**/.<name>.md.~deck` | the temp file of a save, for a fraction of a second (a crash can leave one; the next save replaces it) |
| `<name> (deck 2026-10-24 1403).md` | the version not kept after "Changed on disk" (Keep mine: the other device's; Keep theirs: yours), beside the note |
| `~/.config/markdown-notes/settings.conf` | `vault=`, `text_size=` (small, medium, large), `open_in=` (preview, editor) |

Nothing else is written; a note is written only after an edit or a tick. Folders and files whose names start with a dot
(`.obsidian`, `.git`, `.stversions`) and symbolic links are never read or listed.

## Sync

The app keeps every write safe for a sync tool: a save is atomic (a temp file, fsync, rename), a note is read from disk
each time it opens, and a note changed on disk while you edit it is never overwritten silently (Keep mine / Keep theirs,
both versions kept).

- **Syncthing** (both ways, automatic): `sudo apt install syncthing`, `systemctl --user enable --now syncthing`, then
  share `~/Notes` with your other device from its web page (`ssh -L 8384:localhost:8384 deck`, open
  `http://localhost:8384`). Its own conflict files (`*.sync-conflict-*.md`) show up as notes.
- **rsync** (one way, by hand): from a PC, `rsync -av deck:Notes/ ~/Notes/` (and the other way round when you wrote on
  the deck). `--delete` mirrors deletions; keep `.trash` out with `--exclude .trash`.
- **git**: `cd ~/Notes && git init`, then `git add -A && git commit -m notes && git push` when you like (a remote of
  yours). The `.~deck` temp files never stay; add `.trash/` to `.gitignore` if you do not want deleted notes kept.

## Multitasking

`X-Background=freeze`: hidden, the app is stopped; nothing has to go on. The editor saves 1.5 s after the last key (and
tries once more as it is hidden), so an app closed while hidden (memory pressure) loses at most that much typing; the
launcher's close is the app's normal exit, which saves. Shown again, a note not being edited is read anew if a sync
changed it meanwhile.

## Known limits

- Notes up to 128 KB open in the editor, up to 1 MB in the preview only; larger files are not opened. A file that is not
  UTF-8 opens read-only. The typing speed in a large note on the Zero 2 W is the board test B4.
- The preview draws at most 400 blocks; tables show as plain text (N2); `![[embeds]]` and images show as links.
- At most 5000 notes and folders 12 levels deep are listed.
- No colours in the editor, no search inside notes, backlinks, undo, rename or new folder yet (later slices of report 037;
  a folder is made by naming a note `Folder/Name`).
- No copy and paste: this build is older than the launcher clipboard.
- Italic is FreeType's slanted Montserrat (the launcher has no italic face).
- A file whose line ends are mixed (CRLF and LF) is written back with the line end most of its lines had, after an
  edit only; LF, CRLF, a BOM and tabs are kept byte for byte.

## Links

* [User guide](docs/USER-GUIDE.md): every page and option, requirements, files the app keeps, all known limits.
* [All screenshots](docs/SCREENSHOTS.md).
* [Development](docs/DEVELOPMENT.md): internals, build and test.
* [Changes and status history](docs/CHANGELOG.md).
* [Board test protocol and records](tests/BOARD-TESTS.md).
* [All apps](../../README.md).

## Credits and licences

<!-- branding-allow-begin: credit of the cp0_lvgl runtime linked into the binary (MIT) -->
MIT, 2026 OSRdesign. The binary contains the launcher's `cp0_lvgl` runtime (M5Stack Technology CO LTD, MIT) and LVGL
(LVGL Kft, MIT), and **md4c v0.6.0** by Martin Mitáš (https://github.com/mity/md4c, MIT), the Markdown parser,
vendored unchanged in `third_party/md4c` with its licence (shipped as `/usr/share/doc/markdown-notes/LICENSE.md4c`).
See `root/usr/share/doc/markdown-notes/copyright`. The fonts are the launcher's, read at run time; none is shipped.
<!-- branding-allow-end -->

The notes are plain Markdown files compatible with other Markdown note apps (Obsidian among them: `[[wikilinks]]`,
frontmatter properties, `.trash`, the daily note's name); this app is an independent project and has no link with them.
