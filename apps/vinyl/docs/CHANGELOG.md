# Vinyl: changes

Version history, newest first. [Back to the README](../README.md).

- **0.8.3** (published 2026-12-01; arm64 QA run OK on an 800x480 Pi 4B, 480x320 in PC renders only; board tests
  B114-B118 not run): **Music folders on 480x320** (short landscape screens; owner's draft A):
  one line of equal buttons at the bottom, "Add a folder", "Mount" or "Eject" (without the drive's name) and "Remove";
  without drive support "Add a folder" and "Remove". The explanatory note is not shown at this size, the list takes the
  room above (four two-line rows) and the selected row is always scrolled whole into view. Portrait and larger screens keep
  their layout.
  **All sizes:** the selected row of Music folders is now scrolled whole into view after the list changes height (before,
  selecting a drive with a long name wrapped the buttons onto more lines and could hide its row). A list you dragged stays
  where you left it until the next key or tap. Built at the same launcher pin (`a19b03ee`).
- **0.8.2** (published 2026-11-30; board test OK on the `ee524a5` build (owner, 2026-11-29)): built at the launcher pin `ee524a5` (the shared text field's selection
  and clipboard). Search, the name box and the fields of Add a network folder get selection (Shift+arrows, Home, End,
  double tap), Ctrl+A, Copy, Cut and Paste (keys, or a handle and bubble after a tap with a finger in a field; the password
  fields offer no Copy or Cut; [the rules](USER-GUIDE.md#text-fields-selection-and-clipboard)). No change in the app's own code. Copy,
  Cut and Paste need a launcher with the clipboard (0.10.12 or later).
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the published `a19b03ee` packages have no recorded board test.
- **0.8.1** (published 2026-11-23): **spaces in a share or folder name** when adding a network share (needs launcher v0.10.10 or later; its helper takes single
  inner spaces and writes them `\040` in `list`; Vinyl shows and sends real spaces; a double, leading or trailing space is
  still refused with the message; an older launcher answers "The launcher is too old for names with spaces: update it.").
- **0.8.0** (published 2026-11-22): **add and remove your own network share** (SMB) from Music folders (owner decisions of
  2026-11-22: D1 the sudo password at every Add and Remove, D3 guest by default with an optional user and password, D4/D7
  SMB only, in Vinyl, D9 Remove takes the folder, its library rows and its queued tracks): the form (server, share, an
  optional folder and name, Guest or a user), the checks before the prompt, the launcher's helper through the toolkit's sudo
  prompt (`cp0_config.mk`: `CONFIG_CP0_LVGL_INIT_SUDO=y`), a short line for every answer; the shares' rows (the server
  glyph, "server / share", "Not answering: N tracks kept"), Rescan and Remove; the glyph on Now playing, the queue, the mini
  player and Folders, amber and slashed while the share does not answer (a bounded look on a thread of its own); a track of
  a share that does not answer is not started, never named next, and stops when its share goes away. Needs launcher v0.10.8 or
  later (the release with `cyberdeckzero-share`).
- **0.7.1** (never published on its own, part of 0.8.0): **network shares as ordinary folders** (report 061 5.6): a share the system mounted (cifs, smb3,
  nfs, nfs4, sshfs, an automount point) is no USB drive any more (no "(USB drive)", never "unplugged", its tracks stay in the
  queue), and every look at it is bounded (a hard NFS mount that lost its server no longer holds the scan, the Folders page or
  the checks of the mounts; the scan keeps the rows of a share that does not answer); a section "Music on a network share" has
  the fstab lines.
- **0.7.0** (published 2026-11-20): phase P2d of report 060 (decisions D29, D30 and the owner's drag of 2026-11-13): the
  **Equalizer** (ten bands, presets, Custom, Reset, On / Off; keys and a drag on the bars; one curve for every output; a
  boost raises its band and leaves the others at their level, the limiter takes the peaks: the first draft lowered the
  whole music by the boost) and the crossfade, made one **Transition** setting with Gapless after the owner's board test
  of 2026-11-20 (Normal, Gapless, Crossfade 5 / 10 / 20 sec; a crossfade on every change, inside an album too; same
  format only; Next and Previous at once; an older settings file is carried over); Knock-knock's row gets a grey line of help; `vinyl --bench-dsp` prints the cost of the EQ, the limiter and the crossfade;
  the next track is named after the one being decoded (a track change could have named the playing track as its own next).
  Knock-knock: Vinyl waits up to 1.5 s for the launcher to switch the screen off (the Panasonic FZ-M1 tablet needs more than 200 ms).
- **0.6.0** (published 2026-11-16): **Knock-knock** (owner request and decisions of 2026-11-16): Menu > Tools, directly under the Sleep timer, Off by
  default. Needs **launcher 0.10.4 or later** (the `screen` request) and a board with a backlight and a touch screen; hidden otherwise:
  three quick taps on the cover switch the screen off while the music plays on, three quick taps anywhere bring it back;
  while it is off only the media and volume keys (and `-` / `=`) act; the screen comes back on every way out (exit, hidden, the setting Off, a caught crash).
- **0.5.0** (published 2026-11-16): **Gain boost** (0 to +4 dB per output, a limiter against clipping; a dense master gains
  less than the set value) and **Volume steps** (Normal, 1, 0.5 and 0.1 dB, the dB chip, never finer than the output's own
  step, hold "-" or "+" to repeat) in the Playback settings, with a gain line in the journal; a list (the queue, the
  Browser, the Library pages) no longer jumps back to the selected row after you scrolled it: it stays where you left it
  until a key or a tap on a row, so a long queue can be read while the music changes track.
- **0.4.0** (published 2026-11-15): phase P2c of report 060: playlists (decision D26: M3U8 files in `~/Music/Playlists`, the
  database an index rebuilt from them): the Playlists page, a playlist's page (Move up, Move down, Remove, Add tracks in a
  Library pick mode, Rename, Export M3U), Add to playlist from the song, album and artist actions, Save the queue as a
  playlist, Delete after a question, a `.m3u` / `.m3u8` imported from Folders (Windows paths, Latin-1 and UTF-16 files, file
  URLs), missing entries kept and dimmed. The M3U reader and writer (`core/playlist`) replace P1's reader.
- **0.3.0** (published 2026-11-14): phase P2b of report 060: the Library, a SQLite database (`libsqlite3-0`, loaded at
  run time) scanned at launch and when a folder is opened from the Library: the hub with Folders, Artists, Albums, Songs
  and Genres, Search, the actions of a row (Play, Play next, Add to queue, Track info) behind a 1.5 s hold with its bar
  (or Ctrl+O), Track info, play counts, and Menu > Library (the scan, Rescan now, Music folders). USB drives mounted on
  request through udisks2, with Eject in Music folders and the unmount at exit of what Vinyl mounted (needs the polkit
  rule of launcher 0.10.3 or one added by hand; without it Vinyl shows the denial notice). A drive that is gone is shown
  nowhere and its tracks leave the queue; Vinyl opens on the Library when there is nothing to resume; a page keeps its
  position when you leave it and come back.
- **0.2.0** (published 2026-11-14): phase P2a of report 060 (the owner's decisions of 2026-11-13, D25 and D32): the Menu key
  on every layout (480x320: the seventh transport key; square: the sixth; portrait: the bottom row's first key; 640x480
  and large: a bottom-row key, Output a Menu row on large, the large layout's sleep-timer key acting) and the Menu: the
  sleep timer (15, 30, 60 minutes, this track, this album or queue, a 10 s fade, a notice at its end), Playback (Gapless,
  ReplayGain from tags with its clipping guard, positions in long files), Keys and About; M and T. state.json is written on
  changes and at most once a minute while playing (0.1.0: every 5 s), the MP3 tag reader skips covers it does not need (faster tag reads); shortcut letters no longer echo into
  the page's text field (this also fixes R on Queue and Output).
- **0.1.0** (published 2026-11-13, apps PR #153): the P1 MVP of report 059 (decisions D1-D18), with the design-QA rounds: the transport
  press (owner ruling 2026-11-12), the volume group on every layout with the output button (owner, 2026-11-13), the
  approved 640x480 and 480x320 layouts, the record's label with its spin marks, a muted output shown the same way on
  every path and layout (the dark level box, the speaker-off mark, "Mute" where it fits), Clear all asks,
  the Raspberry Pi headphone jack's volume, Left / Right on the queue and output pages, the output rows' action dot,
  the title as the toolkit places it, the icon inside its margin.
