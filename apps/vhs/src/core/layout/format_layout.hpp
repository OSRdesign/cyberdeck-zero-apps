/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a): the Format page's geometry, pure (unit-tested), in canvas units like the Scenes page (the owner's
 * boards 2a to 2d, drawn at 640x480, 800x480 and 480x320; the small board is the unit: u = TARGET / 44). A row is a radio
 * circle, the name with its size and the "Default" mark, a grey detail line, an amber warning line on a Borderline row, and
 * the badge (OK, Borderline, Too slow) at the right:
 *   rows    50u high (66u with the warning line), at least ROW (the touch rule); 16u / 12u / 12u / 14u type for the name,
 *           the detail, the warning and the badge; the circle 16u; 16u in at the left, 14u at the right
 *   Square  the Square class takes the canvas's 720x720 sizes times k as the Scenes page does: rows 92 (112 with the
 *           warning), type 26 / 20 / 20 / 22
 * Coordinates are the screen's; the list area is the panel under the header. LVGL-free.
 */
#pragma once

#include "scenes_layout.hpp"

namespace vhs {

struct FormatLayout {
    double u = 1;
    bool square = false;
    Rect panel, list;
    int row_h = 50, row_h_warn = 66;
    int pad_l = 16, pad_r = 14, gap = 10;
    int radio_d = 16, radio_ring = 2;
    int name_px = 16, detail_px = 12, warn_px = 12, badge_px = 14, mark_px = 10;
    int name_line = 20, detail_line = 16, warn_line = 16;
    int mark_h = 14, mark_pad = 6, mark_gap = 6, mark_border = 2;
    int badge_w = 80;          /* the room the badge column keeps free (the widest word at badge_px) */
    int divider = 1;
    int toast_px = 12;
    Rect toast;
};

FormatLayout format_layout(const ScenesLayoutIn &in);

} // namespace vhs
