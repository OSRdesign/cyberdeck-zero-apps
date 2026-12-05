/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a): the Format page's geometry, pure (unit-tested), in canvas units like the Scenes page (the owner's
 * boards 2a to 2d, drawn at 640x480, 800x480 and 480x320; the small board is the unit: u = TARGET / 44). A row is a radio
 * circle, the name with its size and the "Default" mark, a grey detail line, an amber warning line on a Borderline row, and
 * the badge (OK, Borderline, Too slow) at the right:
 *   type    0.4.0 (owner, 2026-12-04, "Comfortable everywhere"): not the canvas's pixels any more but the app's one list text
 *           (list_text.hpp, the toolkit's comfortable list): the name text_px, the detail and the warning value_px, the badge and
 *           the Default mark value_px at CAPTION at least; the same px as every other list row of the app
 *   rows    as high as the two lines need (name line + detail line + 2 x 7u), at least ROW (the touch rule), with the warning
 *           line added where there is one; the circle 16u; 16u in at the left, 14u at the right
 *   Square  the circle, the pads and the gaps take the canvas's 720x720 sizes times k as the Scenes page does
 * Coordinates are the screen's; the list area is the panel under the header. LVGL-free.
 */
#pragma once

#include "list_text.hpp"
#include "scenes_layout.hpp"

namespace vhs {

struct FormatLayout {
    double u = 1;
    bool square = false;
    Rect panel, list;
    int row_h = 50, row_h_warn = 66;
    int pad_l = 16, pad_r = 14, gap = 10;
    int radio_d = 16, radio_ring = 2;
    ListText txt;              /* the sizes of the type: name txt.text_px, detail and warning txt.value_px, badge and mark txt.badge_px() */
    int name_line = 20, detail_line = 16, warn_line = 16;
    int mark_h = 14, mark_pad = 6, mark_gap = 6, mark_border = 2;
    int badge_w = 80;          /* the room the badge column keeps free (the widest word at the badge's size) */
    int divider = 1;
    int row_min = 42;          /* 0.4.0: the ROW token: a one-line row of the pages that share this look is never lower */
    int toast_px = 12;
    Rect toast;
};

FormatLayout format_layout(const ScenesLayoutIn &in, const ListText &txt);

} // namespace vhs
