/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the Format page geometry (see format_layout.hpp).
 */
#include "format_layout.hpp"

#include <algorithm>
#include <cmath>

namespace vhs {

FormatLayout format_layout(const ScenesLayoutIn &in, const ListText &txt)
{
    const ScenesLayout s = scenes_layout(in);
    FormatLayout o;
    o.u = s.u;
    o.square = s.square;
    o.panel = s.panel;
    o.txt = txt;
    auto R = [&o](double v) { return std::max(1, static_cast<int>(std::floor(v * o.u + 0.5))); };
    const int px = o.panel.x, py = o.panel.y, pw = o.panel.w, ph = o.panel.h;
    const int inset = R(4);
    o.list = Rect{px + inset, py + inset, std::max(1, pw - 2 * inset), std::max(1, ph - 2 * inset)};
    o.row_min = in.row;
    o.toast = s.toast;
    o.toast_px = s.toast_px;
    o.name_line = line_of(txt.text_px);
    o.detail_line = line_of(txt.value_px);
    o.warn_line = line_of(txt.value_px);
    const int badge_px = txt.badge_px();
    if (!s.square) {
        o.radio_d = R(16);
        o.radio_ring = std::max(2, R(2));
        o.pad_l = R(16);
        o.pad_r = R(14);
        o.gap = R(10);
        o.mark_h = std::max(R(14), badge_px + 2 * std::max(1, R(2)) + 2);
        o.mark_pad = R(6);
        o.mark_gap = R(6);
        o.mark_border = std::max(1, R(2));
        o.badge_w = std::max(R(72), badge_px * 9 / 2);
        const int vpad = R(7);
        o.row_h = std::max(in.row, o.name_line + o.detail_line + 2 * vpad);
        o.row_h_warn = o.row_h + o.warn_line + R(2);
    } else {
        /* the Square class: the circle, the pads and the gaps are the canvas's 720x720 sizes times k */
        const double k = s.u / 2; /* the layout's u is 2k in this class */
        auto S = [k](double v) { return std::max(1, static_cast<int>(std::floor(v * k + 0.5))); };
        o.radio_d = S(30);
        o.radio_ring = std::max(2, S(3));
        o.pad_l = S(24);
        o.pad_r = S(20);
        o.gap = S(18);
        o.mark_h = std::max(S(24), badge_px + 2 * std::max(1, S(2)) + 2);
        o.mark_pad = S(10);
        o.mark_gap = S(10);
        o.mark_border = std::max(1, S(2));
        o.badge_w = std::max(S(124), badge_px * 9 / 2);
        const int vpad = S(14);
        o.row_h = std::max(in.row, o.name_line + o.detail_line + 2 * vpad);
        o.row_h_warn = o.row_h + o.warn_line + S(4);
    }
    return o;
}

} // namespace vhs
