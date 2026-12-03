/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the Format page geometry (see format_layout.hpp).
 */
#include "format_layout.hpp"

#include <algorithm>
#include <cmath>

namespace vhs {

FormatLayout format_layout(const ScenesLayoutIn &in)
{
    const ScenesLayout s = scenes_layout(in);
    FormatLayout o;
    o.u = s.u;
    o.square = s.square;
    o.panel = s.panel;
    auto R = [&o](double v) { return std::max(1, static_cast<int>(std::floor(v * o.u + 0.5))); };
    const int px = o.panel.x, py = o.panel.y, pw = o.panel.w, ph = o.panel.h;
    const int inset = R(4);
    o.list = Rect{px + inset, py + inset, std::max(1, pw - 2 * inset), std::max(1, ph - 2 * inset)};
    o.toast = s.toast;
    o.toast_px = s.toast_px;
    if (!s.square) {
        o.name_px = R(16);
        o.detail_px = R(12);
        o.warn_px = R(12);
        o.badge_px = R(14);
        o.mark_px = R(10);
        o.radio_d = R(16);
        o.radio_ring = std::max(2, R(2));
        o.pad_l = R(16);
        o.pad_r = R(14);
        o.gap = R(10);
        o.mark_h = R(14);
        o.mark_pad = R(6);
        o.mark_gap = R(6);
        o.mark_border = std::max(1, R(2));
        o.badge_w = R(72);
        o.name_line = o.name_px * 5 / 4;
        o.detail_line = o.detail_px * 5 / 4;
        o.warn_line = o.warn_px * 5 / 4;
        const int vpad = R(7);
        o.row_h = std::max({in.row, R(50), o.name_line + o.detail_line + 2 * vpad}); /* the canvas: 50 and 68 at the small board */
        o.row_h_warn = std::max(o.row_h + o.warn_line + R(2), R(68));
    } else {
        /* the Square class: the canvas's 720x720 sizes times k (type 20 px at least, 12 px never under) */
        const double k = s.u / 2; /* the layout's u is 2k in this class */
        auto S = [k](double v) { return std::max(1, static_cast<int>(std::floor(v * k + 0.5))); };
        auto F = [k](double v) { return std::max(12, static_cast<int>(std::floor(v * k + 0.5))); };
        o.name_px = F(26);
        o.detail_px = F(20);
        o.warn_px = F(20);
        o.badge_px = F(22);
        o.mark_px = F(16);
        o.radio_d = S(30);
        o.radio_ring = std::max(2, S(3));
        o.pad_l = S(24);
        o.pad_r = S(20);
        o.gap = S(18);
        o.mark_h = S(24);
        o.mark_pad = S(10);
        o.mark_gap = S(10);
        o.mark_border = std::max(1, S(2));
        o.badge_w = S(124);
        o.name_line = o.name_px * 5 / 4;
        o.detail_line = o.detail_px * 5 / 4;
        o.warn_line = o.warn_px * 5 / 4;
        const int vpad = S(14);
        o.row_h = std::max(in.row, o.name_line + o.detail_line + 2 * vpad);
        o.row_h_warn = o.row_h + o.warn_line + S(4);
    }
    return o;
}

} // namespace vhs
