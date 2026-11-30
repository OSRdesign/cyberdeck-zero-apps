# Markdown Notes: user guide

Back to the [app page](../README.md).

## Install

Settings > Apps > Available > Markdown Notes, or by hand: `sudo dpkg -i markdown-notes_0.2.1_arm64.deb` (amd64 on a
PC). Removing it (`sudo dpkg -r markdown-notes`) leaves the vault and the settings.

## Pages

- **Home**: *Open or create...*, *All notes*, *Recent* (the 20 notes edited last), *Today's note* (`YYYY-MM-DD.md` at
  the vault root, made when missing, opens in the editor; a clock that looks unset asks first), *New note* (asks a name,
  opens the note in the editor), *Settings*. A short Esc (or the header's Esc) quits.
- **A folder** (*All notes* is the vault's root): *New note here*, then FOLDERS and NOTES (newest first). A note's options
  (Delete, Note info): hold its row 3 s, or Ctrl+O.
- **Open or create**: type part of a name; matches are ranked (whole name, start, word starts, letters in order). When no
  note has exactly that name, the first row creates it (at the vault root, or in the folders written: `Trips/Alps`); Enter
  takes the selected row. Nothing typed: the recent notes.
- **Preview** (how an existing note opens; Settings can say Editor): the note drawn from its Markdown. A tap on a task box
  ticks it (the file changes by one character, saved at once); a tap on a `[[link]]` opens that note, or creates it and
  opens it in the editor when it does not exist; a web address shows in a box (there is no browser). The note takes the
  whole page; **hold a finger on it 3 s** (or Ctrl+O) for its options: Edit, Note info, Markdown help, Delete note. At most 400 blocks
  are drawn (a grey line says when a note is cut; the editor has all
  of it).
- **Editor**: the note's text in a monospace box, word-wrapped, no colours. The title gets a dot while there are unsaved
  changes; the note is saved 1.5 s after the last key, on Esc, on leaving and when the app closes. The text takes the
  whole page (about 14 lines on the deck); a tap places the cursor, a drag scrolls, **a 3 s hold** (or Ctrl+O) opens the
  options: Preview, Tick task on this line, Insert date and time, Note info, Markdown help, Delete note (a hold never
  moves the cursor;
  it works with the on-screen keyboard up too). The line under the title says "Hold 3 s: options" while no keyboard is
  connected, "Ctrl+O: options" with one. (0.1.0 had bars of 9 mm keys here; the owner chose the hold, 2026-10-24.)
  When the file changed on disk meanwhile (a sync), the save asks **Keep mine** / **Keep theirs**: the version not
  kept is written beside the note as `Name (deck 2026-10-24 1403).md`, never lost.
- **Markdown help** (Ctrl+H, or the options of a note): a cheat sheet drawn by the preview, read only: for each syntax
  what you type and how it looks (headings, emphasis, code, lists, tasks, links and wikilinks, quotes, rules,
  properties), what is not supported yet (tables, images, embeds), the keys. Esc comes back to the note exactly where it
  was (the editor's cursor, scroll and unsaved text as they were).
- **Settings**: the vault folder, Text size (Small, Medium, Large: the preview and the editor), Open notes in (Preview,
  Editor), the version, and **On-screen keyboard**: whether the launcher's rule allows it now and why not ("a keyboard is
  connected", "Bluetooth keyboard asleep 8 min more": a Bluetooth keyboard that went away still counts for 10 minutes,
  in every app; then the keyboard shows by itself in the field you were typing into).
- **New note**: a name (spaces and any script are fine; `/ \ : * ? " < > | # ^ [ ]`, a leading dot, a trailing space or
  dot and Windows device names are refused, with the reason), Enter or Create.

## Requirements

A screen of at least 640x480 (`X-MinSize=640x480`), a launcher with full-screen app support. No network, no group, no
hardware. arm64 (the boards) and amd64 (PCs). The fonts are the launcher's (Montserrat, JetBrains Mono, DejaVu, Noto Sans
CJK), read at run time.

## Portrait (PDA mode)

`X-Portrait=480x640`: on a launcher in PDA mode (v0.8.8 and later; Settings > Screen > PDA mode from v0.8.9) the app runs
**upright** on the portrait screen (480x800, 480x640, 800x1280) instead of turned by a quarter; every other screen
(landscape, an older launcher, a portrait panel under 480x640) is exactly as before. The app has one pane at every
size, so the portrait layout is the same pages in one column at the screen's width under the toolkit's narrow header
(18 px title, the last part of the path, a 72 % status strip); nothing scrolls sideways.

- **Lists** (Home, folders, Recent, Open or create): rows keep their chevron or grey dot; on the 480 px wide screens a
  long note name ends with dots (the whole name is in Note info), and Home's key hint is the shorter "Enter: open
  Ctrl+D: today Esc: quit" where the whole one does not fit.
- **Preview and Markdown help**: the text wraps at the width of the screen (no sideways scroll); the page scrolls.
- **Editor with the keyboard**: the page ends above the on-screen keyboard (about 40 % of the height at 480x800, 45 %
  at 480x640, a quarter at 800x1280): about 13 lines of text at 480x800, 8 at 480x640, 27 at 800x1280 stay above it, the cursor
  line in view. Open or create keeps its matches under the field (landscape hides them behind the keyboard), so there
  Enter opens the selected match at once.
- **The handwriting band** (PDA mode with Settings > On-screen keyboard = Handwriting + keyboard, launcher v0.8.11 and
  later): the band takes the keyboard's place on the same rule (a field asks, no physical keyboard) and its rows are left
  free through the same inset; written letters and digits, the strip's Tab, Ctrl, arrows and Enter reach the editor and the
  fields as the keyboard's keys do. The strip has no Esc: the header Esc leaves the page (the editor saves first) and
  Keyb brings the keyboard, with its Esc.
