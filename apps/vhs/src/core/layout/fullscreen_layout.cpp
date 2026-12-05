/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the full-screen playback overlay's geometry (see fullscreen_layout.hpp).
 */
#include "fullscreen_layout.hpp"

#include <algorithm>
#include <cmath>

namespace vhs {

FullscreenLayout fullscreen_layout(const FullscreenIn &in)
{
    FullscreenLayout o;
    const int T = std::max(1, in.target), W = std::max(1, in.w), H = std::max(1, in.h);
    o.u = in.u > 0 ? in.u : T / 44.0;
    auto R = [&o](double v) { return static_cast<int>(std::floor(v * o.u + 1e-9)); };
    const int cap = std::max(kMinCaptionPx, in.caption);
    auto Px = [&R, cap](double v) { return std::max(cap, R(v)); };
    o.picture = Rect{0, 0, W, H};
    o.radius = std::max(2, R(8));
    o.name_px = Px(13);
    o.btn_px = Px(12);
    o.play_px = Px(14);
    o.pm_px = Px(18);
    o.level_px = Px(12);
    o.sub_px = Px(10);
    o.time_px = Px(11);
    o.toast_px = Px(12);
    const int m = std::max(2, R(14));
    const int g = std::max(2, R(4));
    const int gap_g = std::max(g, R(12));
    const int gap_v = std::max(g, R(6));
    const int b = std::max(2, R(6));
    const int bh = std::max(T, R(38));
    const int avail = std::max(1, W - 2 * m);

    /* the controls */
    const int w_small = std::max(T, R(44)), w_play = std::max(T, R(70)), w_pm = std::max(T, R(40));
    const int w_lev = std::max(1, R(80));
    int w_win = std::max({T, R(62), o.btn_px * 11 / 2}); /* "Window" whole at the button's type size, with its margins */
    const int w_tr = 2 * w_small + w_play + 2 * g;
    const int w_vol = 2 * w_pm + w_lev + 2 * g;
    o.two_rows = w_tr + gap_g + w_vol + gap_g + w_win > avail;
    if (w_tr + gap_g + w_win > avail) w_win = std::max(1, avail - w_tr - gap_g); /* a panel too narrow even for the transport */
    const int row_b = H - b - bh;                         /* the last row of controls */
    const int row_a = o.two_rows ? row_b - gap_v - bh : row_b; /* the transport row */
    o.back = Rect{m, row_a, w_small, bh};
    o.play = Rect{o.back.right() + g, row_a, w_play, bh};
    o.fwd = Rect{o.play.right() + g, row_a, w_small, bh};
    o.window = Rect{W - m - w_win, row_a, w_win, bh};
    int vx;
    if (o.two_rows) vx = (W - w_vol) / 2;
    else vx = o.fwd.right() + gap_g + std::max(0, (o.window.x - gap_g - (o.fwd.right() + gap_g) - w_vol) / 2);
    o.minus = Rect{vx, row_b, w_pm, bh};
    o.level = Rect{o.minus.right() + g, row_b, w_lev, bh};
    o.plus = Rect{o.level.right() + g, row_b, w_pm, bh};
    const int main_h = o.level_px * 5 / 4 + 1, sub_h = o.sub_px * 5 / 4 + 1;
    const int ly = row_b + std::max(0, (bh - main_h - sub_h) / 2);
    o.level_main = Rect{o.level.x, ly, o.level.w, main_h};
    o.level_sub = Rect{o.level.x, ly + main_h, o.level.w, sub_h};

    /* the seek bar: the touch box above the first row of controls, the times at its ends inside it */
    o.knob = std::max(8, R(14));
    const int bar_h = std::max(3, R(6));
    const int time_h = std::max(R(16), o.time_px * 5 / 4 + 1);
    const int need = o.knob + 1 + std::max(2, R(2)) + time_h;
    const int hit_h = std::max({in.row, R(24), need});
    const int hit_y = row_a - g - hit_h;
    /* the bar's centre: about a third down the box, never so low that the knob reaches the times under it */
    const int off = std::max(o.knob / 2 + 1, std::min(hit_h * 35 / 100, hit_h - time_h - o.knob / 2 - 2));
    o.bar = Rect{m, hit_y + off - bar_h / 2, W - 2 * m, bar_h};
    o.bar_hit = Rect{o.bar.x - o.knob / 2, hit_y, o.bar.w + o.knob, hit_h};
    o.time_left = Rect{o.bar.x, hit_y + hit_h - time_h, o.bar.w / 2, time_h};
    o.time_right = Rect{o.bar.x + o.bar.w / 2, hit_y + hit_h - time_h, o.bar.w - o.bar.w / 2, time_h};

    /* the shades */
    const int band_y = std::max(0, hit_y - std::max(2, R(12)));
    o.bottom_band = Rect{0, band_y, W, H - band_y};
    const int tb = std::min(H, std::max(in.header_h, R(44)));
    o.top_band = Rect{0, 0, W, tb};

    /* Close: the header band's place for the Esc, mirrored to the right edge; the tap area reaches TARGET */
    const int ch = std::max(1, in.header_h - 2 * in.status_top);
    const int cw = std::max(in.key_w, ch);
    const int rm = std::max(in.status_top, std::max(2, R(8)));
    o.close = Rect{W - rm - cw, in.status_top, cw, ch};
    o.close_ext = std::max(0, (T - std::min(ch, cw) + 1) / 2);
    o.close_px = std::max(cap, std::min(R(20), ch));
    const int nh = o.name_px * 5 / 4 + 1;
    o.name = Rect{m, std::max(0, (o.top_band.h - nh) / 2), std::max(1, o.close.x - m - std::max(2, R(8))), nh};

    /* a notice: over the picture's bottom, above the bottom shade */
    const int toast_h = std::max(R(30), o.toast_px * 5 / 4 + 2 * std::max(2, R(4)));
    o.toast = Rect{m, std::max(o.top_band.bottom(), band_y - toast_h - std::max(2, R(8))), avail, toast_h};
    return o;
}

} // namespace vhs
