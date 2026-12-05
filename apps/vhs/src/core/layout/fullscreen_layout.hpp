/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.3.0 (P2b): the full-screen playback overlay's geometry, pure and unit-tested (canvas PlaybackFullscreen-480x320, the
 * P1 board; plan 8.1, ruling R-7). The picture fills the whole panel (aspect kept, letterboxed); the overlay is two bands over
 * it:
 *   top      the scene's name at the left, Close at the right in the place the toolkit's Esc has in the header (its height is
 *            the bar's minus the margins; the tap area reaches TARGET: ext_click, as the Esc's does);
 *   bottom   the seek bar (its touch box ROW high at least, the times at its ends inside the box), then the controls, every
 *            one TARGET high at least: "-5 s", Pause / Play, "+5 s"; "-", the level (with the output's name under it), "+";
 *            "Window". On a panel too narrow for one row (320x480, 480x800, the Square class) the controls take two: the
 *            transport and "Window", then the volume group.
 * The sizes are the canvas's (at 480x320: bar 14 from the edges, buttons 44 / 70 / 44, 40 / 80 / 40, 62) in canvas units
 * u = TARGET / 44 (the Square class: the capture layout's u = 2k), a button never under TARGET high. No two interactive
 * boxes overlap. LVGL-free.
 */
#pragma once

#include "layout/capture_layout.hpp"

namespace vhs {

struct FullscreenIn {
    int w = 0, h = 0;      /* the panel */
    int target = 44;       /* TARGET */
    int row = 44;          /* ROW */
    int header_h = 40;     /* the toolkit's header band (hidden in full screen; Close takes its place) */
    int status_top = 4;    /* the band's margin around the Esc and the strip */
    int key_w = 60;        /* the toolbar key's width (the Esc's) */
    double u = 1;          /* canvas units: the capture layout's u */
    int caption = 14;      /* the CAPTION token (14 px at least): the smallest type */
};

struct FullscreenLayout {
    double u = 1;
    Rect picture;                 /* the whole panel */
    Rect top_band, bottom_band;   /* the shades behind the overlay's two groups */
    Rect name;
    int name_px = 13;
    Rect close;                   /* the drawn button */
    int close_ext = 0;            /* the tap area reaches this far beyond it on every side (TARGET) */
    int close_px = 20;
    Rect bar, bar_hit;            /* the seek bar's track and its touch box */
    int knob = 14;
    Rect time_left, time_right;
    int time_px = 11;
    Rect back, play, fwd, minus, level, plus, window;
    Rect level_main, level_sub;   /* the two lines of the level: "72%" and the output's name */
    int btn_px = 12, play_px = 14, pm_px = 18, level_px = 12, sub_px = 10;
    int radius = 8;
    bool two_rows = false;
    Rect toast;
    int toast_px = 12;
};

FullscreenLayout fullscreen_layout(const FullscreenIn &in);

} // namespace vhs
