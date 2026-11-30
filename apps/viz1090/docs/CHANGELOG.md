# viz1090: changes

Version history, newest first. [Back to the README](../README.md).

* **0.3.3** (published 2026-11-30): the airport code, Latitude and Longitude fields get selection, Ctrl+A / C / X / V and the
  touch selection bubble from the shared text field (launcher `a19b03ee`; copy and paste need launcher 0.10.12 or later).
  No app source change; only the intro screen is rebuilt (arm64 and amd64): viz1090, readsb, the display bridge
  `libviz_fb.so` and the map data are those of 0.3.2.
  Rebuilt before publishing at the pin `a19b03ee` (#217: a selection or caret handle lets a tap through to a
  widget under it, and a bubble button no longer runs when the finger is lifted off it); the board test was on the
  `ee524a5` build, the published `a19b03ee` packages have no recorded board test.
* **0.3.2**: adds an amd64 build for the x86 tablet; no change on arm64 (the same viz1090, readsb and `libviz_fb.so` as 0.3.1; the intro screen is only rebuilt for the new version stamp).
* **0.3.1**: rebuilt for the new launcher strip (SSH indicator slot): the intro screen and the map header (the display bridge `libviz_fb.so`, rebuilt on a Pi) show the SSH glyph slot, built against launcher `3f6579f`; the viz1090 and readsb binaries are unchanged.
* **0.3.0**: portrait (PDA mode, `X-Portrait=480x640`): the intro screen is one column with a two-line status line, the
  handwriting band and the on-screen keyboard keep the field above them, and the map is upright under the narrow header
  ([Portrait (PDA mode)](USER-GUIDE.md#portrait-pda-mode)). The display bridge `libviz_fb.so` is rebuilt from the launcher's copies at
  v0.8.11 (`5f54d15`); `UISCALE` caps on the short side of the screen; a portrait canvas under 480x640 gets a notice. The
  viz1090 and readsb binaries are unchanged, and the landscape screens draw as in 0.2.3.
* **0.2.3**: rebuilt against launcher v0.8.5: battery in the header, Wi-Fi interface lookup, status feed; the map's header (the display bridge) has the launcher's status strip too, so it shows the battery and finds the Wi-Fi interface (the bridge `libviz_fb.so` is rebuilt from the refreshed copies on a Pi, see `build/build_on_pi.sh`); the viz1090 and readsb binaries are unchanged.
* **0.2.2**: built on the newer toolkit (launcher f35c2d6). Buttons and rows of the intro screen use the shared 7 mm
  minimum tap target (was 9 mm for buttons), and the header's Esc keeps its 9 mm on the intro screen and on the map.
  Pointer navigation (a trackpoint or mouse as arrows, a click as Enter, a held click as Ctrl+O) works on the intro
  screen when Settings > System > Pointer navigation is on (off by default). The map does not use it: the display
  bridge reads only the touch screen and the keyboard, so pointer movement does nothing on the map (use touch, the
  arrow keys or the Esc button).
* **0.2.1**: rows show what can be tapped: a chevron opens a page or changes a value, grey text is information, a dot
  runs something (looks at the receiver again, uses the GPS fix or a recent place). Rebuilt on launcher 9912361.
* **0.2.0**: runs on every screen from 640x480 up instead of only 640x480, and the intro screen is new.
  * The intro screen is now a native app of the launcher's `cp0_lvgl` (it was an SDL program drawn through the
    bridge): the launcher's header with the on-screen Esc and the status strip, its lists and rows (every touch
    target at least the launcher's row and button heights), the on-screen keyboard by the launcher's rule instead of
    an always-visible digit keypad, the airport code typed by touch too, Latitude and Longitude pages, the last five
    places as a Recent list, the GPS position taken from its row, Esc to go back, every keyboard read (not only the
    Bluetooth one). It keeps the same settings file and the same contract with `run_viz1090.sh` (exit 0 = start).
  * The screen size, rotation, depth and density come from the launcher's app contract (or `screen.state`, or the
    framebuffer); viz1090 gets `--screensize` and a `--uiscale` chosen from the density (a `UISCALE=` line in the
    config still wins); the map sits under the launcher's app header (title, the on-screen Esc, the status strip, as
    on the intro screen and every native page) instead of a status bar and an X drawn over it, and the Esc button,
    the Esc key, SIGTERM, SIGINT and SIGHUP end it; rotated panels (90/180/270) and 16 bpp
    framebuffers are drawn through the launcher's own output stage (`cp0_fb_output.c`), and buffer-oriented touch
    (`APPLAUNCH_TOUCH_ORIENT=buffer`) is mapped through the rotation. The touch device named by the launcher
    (`APPLAUNCH_SCREEN_TOUCH`) is tried before the scan. Below 640x480 the tile is hidden (`X-MinSize=640x480`) and
    the intro shows a notice when started anyway.
* **0.1.1**: touch works again when the Bluetooth keyboard is connected. 0.1.0 opened a fixed
  `/dev/input/event1`, which on the deck is sometimes the infrared node of the RTL-SDR dongle and not the screen.
  The display layer now looks through `/dev/input/event*` for the touch screen (a device that reports multitouch
  positions and is not a keyboard, the Goodix panel first) and tries again every second if it is absent or goes away.
  `VIZ_TOUCH=/dev/input/eventN` still forces a device. On the deck the right device was opened at every launch,
  the keyboard, Esc and the close button kept working, and touch recovered by itself after an interruption.
