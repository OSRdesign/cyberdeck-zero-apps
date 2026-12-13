/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the geometry of the numeric edit page of a camera control (canvas CC9A4LBJQ4cg8HmTc5kxjq, boards 3a and 3b),
 * pure and unit-tested. The page is a stack: the control's name (and its range), the Auto switch (white balance), the number in
 * large type, the step buttons, a bar with a marker, the Default button; where the panel is wide enough the stack takes the left
 * column and the live picture, its caption and the key hints the right one (3a); where the stack leaves room in a tall panel the
 * picture goes under it; otherwise there is no picture (3b: 480x320). Sizes are the canvas's small-board pixels times u (TARGET /
 * 44); every touch part is TARGET high at least and the step buttons TARGET wide at least. When the stack does not fit the panel
 * it gives way in this order: the number's size, the bar, the gaps, the name's size (down to the list's value size); the buttons, the Auto row and Default
 * never shrink under TARGET. LVGL-free.
 */
#pragma once

#include "layout/capture_layout.hpp"
#include "layout/list_text.hpp"

namespace vhs {

struct EditIn {
    Rect panel;
    int target = 44;      /* TARGET */
    int row = 42;         /* ROW */
    double u = 1;         /* TARGET / 44 */
    bool has_auto = false;
    int buttons = 4;      /* the step buttons: 2 (Exposure), 4 */
    ListText txt;         /* 0.4.0 (owner, 2026-12-04): the app's one list text: the control's name and the Auto label text_px, the range
                           * and the small texts small_px (CAPTION, 14 px at least); the big number keeps its own size */
    bool long_range = false; /* 0.6.0 (P3c): the range line carries the camera default ("0 to 255, camera default 128", about 30
                              * characters): it takes its own line under the name at every size (the name is never cut for it) and the
                              * number, the bar and the gaps give way first */
};

struct EditLayout {
    bool two_col = false;
    bool show_bar = true, show_minmax = false, show_pic = false, show_hints = false;
    bool range_inline = true;   /* the range at the right of the name's line (3b); false: under the name (3a) */
    Rect name, range, auto_row, value, bar, marker_hint, minlab, maxlab, def, pic, caption, hints;
    Rect btn[4];
    int name_px = 20, range_px = 14, value_px = 36, btn_px = 19, def_px = 18, small_px = 14, hint_px = 15, auto_px = 18;
    int bar_h = 6, marker_w = 5, marker_h = 20;
};

EditLayout edit_layout(const EditIn &in);

} // namespace vhs
