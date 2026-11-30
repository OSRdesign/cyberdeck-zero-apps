# Klondike Solitaire: changes

Version history, newest first. [Back to the README](../README.md).

- 0.1.2 (published 2026-11-30): built at the launcher pin `ee524a5` (the shared text field's selection and clipboard).
  The Deal number field gets selection (Shift+arrows, Home, End, double tap), Ctrl+A, Copy, Cut and Paste (keys, or a
  handle and bubble after a tap with a finger in the field). No change in the app's own code; the package test no longer
  expects `"draft": true` in `app.json`. Copy, Cut and Paste need a launcher with the clipboard (0.10.12 or later). Board
  test OK (owner, 2026-11-29).
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the published `a19b03ee` packages have no recorded board test.
- 0.1.1: Rebuilt for the new launcher strip (SSH indicator slot); no other change.
- 0.1.0 (first release): the game engine and the screen: touch (drag, tap, double tap) and keys, menu, Settings,
  Statistics, Help, landscape and portrait layouts, left-handed, four-colour deck, felts and backs, hints, auto-finish,
  dead-end banner, winnable deals by a helper process, autosave and resume; the classic win cascade (skippable, reduced
  and off modes); an own icon (`tools/make_icon.py`); the covered cards of the longest column show their whole index.
