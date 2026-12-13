/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the edit page geometry (see edit_layout.hpp).
 */
#include "edit_layout.hpp"

#include <algorithm>
#include <cmath>

namespace vhs {

EditLayout edit_layout(const EditIn &in)
{
    EditLayout o;
    const double u = in.u > 0 ? in.u : 1;
    auto R = [u](double v) { return std::max(1, static_cast<int>(std::floor(v * u + 0.5))); };
    const Rect p = in.panel;
    const int T = std::max(1, in.target);
    /* Sizes in TARGET (the canvas's 54 px rows at 640x480, 42 to 46 at 480x320: the proportions are kept, the touch parts are TARGET) */
    const int pad = std::max(6, T * 22 / 100);
    const int gap_btn = std::max(4, T * 15 / 100);
    o.two_col = p.w >= 560;
    o.range_inline = !o.two_col;
    auto TP = [T](int pct, int lo) { return std::max(lo, T * pct / 100); };
    o.name_px = in.txt.text_px; /* the list's label size (was 45 to 48 % of TARGET) */
    o.range_px = in.txt.small_px; /* CAPTION, 14 px at least (was 30 % of TARGET: 12 px at 480x320) */
    o.value_px = TP(o.two_col ? 90 : 82, 20);
    o.btn_px = TP(o.two_col ? 44 : 43, 12);
    o.def_px = TP(o.two_col ? 41 : 41, 12);
    o.auto_px = in.txt.text_px; /* the list's label size */
    o.small_px = in.txt.small_px;
    o.hint_px = std::max(in.txt.small_px, T * 28 / 100);
    o.bar_h = std::max(3, T * (o.two_col ? 15 : 14) / 100);
    o.marker_w = std::max(4, T * (o.two_col ? 11 : 11) / 100);
    o.marker_h = std::max(o.bar_h + 4, T * (o.two_col ? 48 : 45) / 100);
    const int pic_w_want = o.two_col ? std::max(120, std::min(std::max(R(192), T * 3), p.w * 32 / 100)) : 0;
    int colw = p.w - 2 * pad;
    if (o.two_col) colw = p.w - 3 * pad - pic_w_want;
    auto line = [](int px) { return px * 5 / 4; };

    int gap = std::max(3, T * 11 / 100);
    int name_h = line(o.name_px);
    if (in.long_range) o.range_inline = false; /* 0.6.0: under the name at every size */
    int range_h = !o.range_inline ? line(o.range_px) : 0;
    const int auto_row_h = std::max(T, in.row);
    int auto_h = in.has_auto ? auto_row_h : 0;
    int value_h = line(o.value_px);
    int btn_h = T; /* the canvas's 60 and 46 px buttons are TARGET here */
    int bar_block = o.marker_h + (o.two_col ? line(o.small_px) + gap : 0);
    int def_h = std::max(T, T * 100 / 100);
    auto total = [&]() {
        int n = 0, sum = 0;
        auto add = [&](int h) {
            if (h > 0) {
                sum += h;
                ++n;
            }
        };
        add(name_h + range_h);
        add(auto_h);
        add(value_h);
        add(btn_h);
        if (o.show_bar) add(bar_block);
        add(def_h);
        return sum + (n - 1) * gap;
    };
    const int avail = p.h - pad - gap;
    /* the stack gives way: the range beside the name, the number, the bar, the gaps, the name. The name is the list's label size and
     * the range stays at CAPTION: where the longest name and range ("White balance", "2300 to 6500 K", estimated at 0.6 em a
     * character) would not share the line, the range stays under the name and the number, the bar and the gaps give way first. */
    const int est_name = 13 * in.txt.label_floor() * 6 / 10;
    const int est_range = 14 * o.range_px * 6 / 10 + std::max(6, o.range_px);
    const bool inline_fits = est_name + est_range <= colw && !in.long_range;
    if (total() > avail && !o.range_inline && inline_fits) {
        o.range_inline = true;
        range_h = 0;
    }
    while (total() > avail && o.value_px > std::max(20, T * 30 / 100)) {
        --o.value_px;
        value_h = line(o.value_px);
    }
    if (total() > avail) o.show_bar = false;
    while (total() > avail && gap > 2) --gap;
    if (total() > avail && !o.range_inline && !in.long_range) { /* last resort: the range beside the name */
        o.range_inline = true;
        range_h = 0;
    }
    while (total() > avail && o.name_px > in.txt.label_floor()) {
        --o.name_px;
        name_h = line(o.name_px);
    }
    o.show_minmax = o.two_col && o.show_bar;

    const int x0 = p.x + pad;
    int y = p.y + std::max(2, pad / 2);
    o.name = Rect{x0, y, colw, name_h};
    if (o.range_inline) {
        o.range = Rect{x0, y + std::max(0, (name_h - line(o.range_px)) / 2), colw, line(o.range_px)}; /* right-aligned in it */
    } else {
        o.range = Rect{x0, y + name_h, colw, range_h};
    }
    y += name_h + range_h + gap;
    if (in.has_auto) {
        o.auto_row = Rect{x0, y, colw, auto_h};
        y += auto_h + gap;
    }
    o.value = Rect{x0, y, colw, value_h};
    y += value_h + gap;
    const int nb = std::max(1, std::min(4, in.buttons));
    const int bw = std::max(T, (colw - (nb - 1) * gap_btn) / nb);
    const int used = nb * bw + (nb - 1) * gap_btn;
    const int bx = x0 + std::max(0, (colw - used) / 2);
    for (int i = 0; i < nb; ++i) o.btn[i] = Rect{bx + i * (bw + gap_btn), y, bw, btn_h};
    y += btn_h + gap;
    if (o.show_bar) {
        o.bar = Rect{x0, y + (o.marker_h - o.bar_h) / 2, colw, o.bar_h};
        o.marker_hint = Rect{x0, y, colw, o.marker_h};
        if (o.show_minmax) {
            o.minlab = Rect{x0, y + o.marker_h + gap / 2, colw / 2, line(o.small_px)};
            o.maxlab = Rect{x0 + colw / 2, y + o.marker_h + gap / 2, colw - colw / 2, line(o.small_px)}; /* right-aligned in it */
        }
        y += bar_block + gap;
    }
    o.def = Rect{x0, y, colw, def_h};
    const int stack_bottom = y + def_h;

    const int pic_h_want = pic_w_want * 9 / 16;
    if (o.two_col) {
        const int rx = p.x + p.w - pad - pic_w_want;
        o.pic = Rect{rx, p.y + std::max(2, pad / 2), pic_w_want, pic_h_want};
        o.caption = Rect{rx, o.pic.y + pic_h_want + gap, pic_w_want, line(o.small_px)};
        o.show_pic = true;
        const int hy = o.caption.y + o.caption.h + 3 * gap;
        const int hint_h = 3 * (o.hint_px * 3 / 2);
        if (hy + hint_h <= p.y + p.h - pad) {
            o.hints = Rect{rx, hy, pic_w_want, hint_h};
            o.show_hints = true;
        }
    } else {
        /* a tall panel: the picture under the stack, centred, when it and its caption fit */
        const int room = p.y + p.h - pad - stack_bottom - gap;
        const int pw = std::min(colw, std::max(120, p.w * 55 / 100));
        const int ph = pw * 9 / 16;
        if (room >= ph + gap + line(o.small_px)) {
            o.pic = Rect{p.x + (p.w - pw) / 2, stack_bottom + gap, pw, ph};
            o.caption = Rect{o.pic.x, o.pic.y + ph + gap / 2, pw, line(o.small_px)};
            o.show_pic = true;
        }
    }
    return o;
}

} // namespace vhs
