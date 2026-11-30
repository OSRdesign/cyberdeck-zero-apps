# Cassette: changes

Version history, newest first. [Back to the README](../README.md).

- 0.4.3 (published 2026-11-30): the launcher clipboard. Built at the new launcher pin (`ee524a5`, #216): the text box (RENAME
  and Settings > File prefix) gets text selection (Shift+arrows, double tap for a word), Ctrl+A / C / X / V and, after a
  tap with a finger in the field, a handle and a Copy / Paste bubble, from the shared text field; no change in the app's own
  code. Copy and paste need a launcher with the clipboard (0.10.12 or later); on an older one they do nothing. The 24
  character limit and the name rules are unchanged (a paste is cut at 24). Board test OK (owner, 2026-11-29).
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the published `a19b03ee` packages have no recorded board test.
- 0.4.2 (published 2026-11-21): **CARD gain fix**: the card's level (CARD on the recorder, Settings > Input level) no longer
  sticks at the minimum on a card whose mixer reports a control step as wide as its range (the Panasonic FZ-M1's Input level);
  a step is used only when the range holds at least two. The recorder shows the **CARD** stepper with the card's level again on
  every card, as in 0.4.0 (the level alone; the total with the boost is the Input level row's second line); the Mic boost is the
  Settings row only (the 0.4.1 MIC BOOST stepper is removed). The journal shows the control's range and step and the raw value
  asked. Tested on the FZ-M1 (board tests B45, B46); other boards not tested for this version. See [`docs/decisions.md`](decisions.md).
- 0.4.1 (published 2026-11-21): **Mic boost** for cards that have one (the Panasonic FZ-M1's integrated microphone: Off, +10,
  +20, +30 dB, remembered per card, following the input in use): on the recorder a **MIC BOOST** stepper takes CARD's slot for
  such a card, and Settings has a **Mic boost** row; the card's level stays in Settings > Input level. Cards without a boost show
  CARD as before. The card level goes through the sound server's source of the card (pactl) when a server answers, read back from
  the card (a level the server does not land on exactly is written to the card directly); the card's gain controls are read
  again every 1.5 s so a value changed elsewhere shows, and every change is logged (`[cassette] card mixer ...`, with what the
  UI asked and what the server did). On the FZ-M1 the MIC BOOST stepper works (board test B45); the card's level still did not
  respond through that tablet's PulseAudio (cause not found, B46 open), which is why the boost is shown on the recorder. See
  [`docs/decisions.md`](decisions.md).
- 0.4.0: a playback **VOLUME** stepper in SOFT's place while a take plays, scans, is paused or
  previews (CARD hidden, the full width), keys `-` and `=` on every page; it sets the playback output's own volume in levels
  fitted to that output (Vinyl's model): a card's playback control, a sound server's sink (Bluetooth included), or Cassette's
  software volume where the output has none; a silent output is set near 50 % the first time a take plays on it; one
  `playback_volume` entry per output in `settings.json`. See [Playback volume](BEHAVIOUR.md#playback-volume) and
  [`docs/decisions.md`](decisions.md).
- 0.3.1: the package's copyright file names the libraries Cassette uses; no functional change. See
  [`docs/RELEASE-0.3.1.md`](RELEASE-0.3.1.md).
- 0.3.0: Bluetooth audio: record from a Bluetooth headset (16 kHz mSBC or 8 kHz CVSD, mono), play to Bluetooth headsets and speakers, live
  monitor over Bluetooth (Monitor to row, delay shown), headset reconnects handled, paired devices that are not connected listed (launcher
  0.10.1 or later), `cassette-probe --server`; the package now depends on `libpulse0`. Boards without a sound server are unchanged. See
  [`docs/RELEASE-0.3.0.md`](RELEASE-0.3.0.md).
- 0.2.0: MERGE, the recordings list's fifth key (key M), joins takes of one format (WAV, FLAC, Opus) into one new take in the order
  chosen, in merge mode on the list page: WAV is copied sample exact, FLAC is decoded and re-encoded without loss, Opus packets
  are copied into one stream (a seam of 12 to 20 ms at each join; with the music presets it can be heard as a blip). See
  [`docs/RELEASE-0.2.0.md`](RELEASE-0.2.0.md). The HackBerry photo in the user guide is a fresh capture while recording.
- 0.1.0: first version: recorder, recordings list, Edit page (trim and split, with a TRUE / FIT waveform scale), settings,
  save and confirm boxes; WAV / BWF takes with journal and repair; FLAC and Ogg Opus takes (Codec, Sample rate and Bit
  depth / Bit rate pickers, trim and split of all three); live Monitor and the MON, LIM and LOW CUT lamps; take number
  page; format tags in the list; meter with target zone, software gain, record timer, playback with 5x scan; 480x320 and
  320x480 minimum layouts and a square layout for 720x720 and 480x480; `cassette-probe` in the package. Cards that record at other rates than 48000 or 44100 Hz
  (16000 Hz speech headsets) are opened at their own rate. The PLAY / PAUSE key shows the current state (PLAY latched
  while playing, PAUSE latched while paused); both hubs turn the same way (3x for REW / FWD, clockwise for REW); the
  meter shows the played level while a take plays. The recordings list has LOAD (the take goes into the deck with a
  cassette animation, PLAY plays it; the name on the cassette label is handwriting, Caveat SemiBold) and a preview that
  stops on a second double tap; a paused take reads PAUSED in the strip.
