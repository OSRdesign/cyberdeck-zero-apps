# Cassette: keyboard map

The deck is driven from a Bluetooth or USB keyboard; every key below also has its control on the screen. The same map
is in the comment block of `src/ui/cassette_ui.hpp` and is handled in `CassetteUi` (`src/ui/cassette_ui.cpp`).

Esc is "back" everywhere, as in every app: a box, a picker or a text field closes first; on the recorder Esc ends the
app (during the record countdown it cancels the countdown). The header's Esc button does the same as the key.

## Recorder

| Key | Does |
|---|---|
| R | REC |
| Space | PLAY / PAUSE |
| X | STOP |
| , (comma) | REW: held, it scans backwards at 5x (the press and the release both reach the deck) |
| . (period) | FWD: held, it scans forwards at 5x |
| L | the recordings list |
| S | the settings |
| Esc | ends the app (cancels a running countdown) |

A held deck key is drawn pressed until it is released.

## Every page: the playback VOLUME

| Key | Does |
|---|---|
| - (minus; keypad -) | VOLUME down one level ("-" at the lowest level mutes; muted it does nothing) |
| = (equals; keypad +) | VOLUME up one level (muted: the sound comes back at the level it had) |

They act only while a take plays, scans, is paused in playback or previews from the list (also the Edit page's PLAY):
then the recorder shows VOLUME in SOFT's place and the keys and its - / + buttons set the playback output's own volume.
Held, the key repeats (the keyboard's own repeat). Otherwise they do nothing: they never change SOFT or CARD (which have
no keys; their buttons are on the screen). The launcher's volume keys stay the launcher's (the board's default output);
the VOLUME stepper follows them when the take plays on that output. Not while a box, a picker or a text field is open.

The PLAY / PAUSE key shows the current state, latched (drawn pressed down) like REC while recording; what a press does
does not change (it plays, pauses and resumes). The same at every screen size:

| State | The key shows | Latched |
|---|---|---|
| Stopped, nothing playing or recording (also the record countdown) | PLAY | no |
| A take playing (normal speed, or while REW / FWD is held) | PLAY | yes |
| A take paused | PAUSE | yes |
| Recording (REC latched) | PAUSE (what a press does) | no |
| A recording paused | PAUSE | yes |

## The text box (RENAME, File prefix)

| Key | Does |
|---|---|
| Enter | Save |
| Esc | Cancel |
| Shift + Left / Right / Home / End | select |
| Ctrl+A | select all |
| Ctrl+C / Ctrl+X / Ctrl+V | copy / cut / paste (launcher 0.10.12 or later; Ctrl+C with nothing selected copies the whole name) |

## Recordings list

| Key | Does |
|---|---|
| Up / Down | move the selection |
| Enter | PREVIEW the selected take; Enter again on the take that previews stops it and rewinds it to the start |
| L | LOAD the selected take into the deck (the recorder shows, the take ready at 00:00, nothing playing) |
| N | RENAME (the text box) |
| T | EDIT (the Edit page: trim and split) |
| M | MERGE: merge mode with the selected take chosen first (dimmed with fewer than two takes: a press says `Merging needs two takes`) |
| Delete | DELETE (asks in the confirm box) |
| S | the settings |
| Esc | back to the recorder (a running preview stops) |

A double tap on a row is Enter: it previews that take. A single tap only selects. A second double tap on the row that is
previewing stops the preview and rewinds it (it does not restart); a double tap on another row switches the preview to
it. The preview also stops when the list is closed (Esc, or S for the settings) and when LOAD is used. A preview never
changes which take is loaded.

LOAD (the LOAD key on screen, or L) is dimmed while a take records, a recording is paused or the record countdown runs.
It stops a playback or preview, closes the list and puts the take into the deck with the cassette animation (the old
cassette drops out, the new one falls in, the name is written on the label; 0.9 s). PLAY then plays the loaded take. The
loaded take also changes when a recording stops (the new take, no animation) and at launch (the last take, no
animation); renaming it or replacing it by a trim or split keeps it loaded, deleting it empties the deck (the window shows
a blank cassette, with no name on the label, at once; PLAY is dimmed). LOAD over the blank cassette is the same 0.9 s swap as
between two named cassettes. Keys and touches are ignored during the animation, except Esc, which ends the animation at once
and then acts as usual.

## Merge mode (the recordings list after MERGE)

| Key | Does |
|---|---|
| Up / Down | move the highlight |
| Enter | choose the highlighted take (it gets the next number) or drop it (the later ones move up); a dimmed take says why (`Not available: Different rate`) |
| M | MERGE: the merge box, from two takes on (with fewer: `Merging needs two takes`) |
| Esc | CANCEL: back to the list's five keys, the choice forgotten |

A tap on a row does what Enter does (and moves the highlight there). L, N, T, Delete and S do nothing in merge mode.
The CANCEL and MERGE keys on the screen do what Esc and M do. Leaving the list (Esc twice, the header's Esc) ends merge
mode.

## Edit page (trim and split)

| Key | Does |
|---|---|
| Left / Right | move the marker 0.1 s (with Shift 1 s) |
| Up | zoom in |
| Down | zoom out |
| I | SET IN |
| O | SET OUT |
| Enter | SPLIT at the marker; REMOVE while a split flag is selected |
| Tab | select the next split flag (the marker moves to it) |
| Space | PLAY |
| S | SAVE (the save box) |
| F | waveform scale: TRUE (real level) / FIT (the take's loudest peak fills the panel); the chip at the waveform's top right shows which |
| Esc | back to the list, nothing saved |

## Save box, merge box and confirm box

| Key | Does |
|---|---|
| Left / Right, Tab | move between the buttons (a white outline shows the one chosen) |
| Enter | choose; without a move: SAVE AS NEW FILES in the save box, KEEP ORIGINALS in the merge box, CANCEL in the confirm box |
| Esc | cancel |

## Progress box (a merge running)

| Key | Does |
|---|---|
| Esc | CANCEL: the merge stops, nothing is kept, the takes stay as they were |
| Left / Right, Tab | outline CANCEL |
| Enter | CANCEL, but only once a move has outlined it (a stray Enter does not stop the merge) |

## Settings

| Key | Does |
|---|---|
| Up / Down | move |
| Enter, Right | change or open the row (a switch flips, a choice opens its list, a text row its box); on a slider row Left / Right step it |
| Esc | back (a choice list first, then the recorder) |
| L | the recordings list |
