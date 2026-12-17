/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0: the one helper that gives every list row of the app its text sizes (rule and table: core/layout/list_text.hpp and
 * docs/decisions.md, "One text size per kind of row"). The sizes are the toolkit's comfortable list layout (cp0_ui_list_layout,
 * CP0_UI_LIST_COMFORTABLE) and the CAPTION token; the fit is LVGL's own text measure. LVGL thread only.
 */
#pragma once

#include "core/layout/list_text.hpp"

#include "cp0_ui_list.h"
#include "cp0_ui_metrics_lvgl.h"

#include "lvgl/lvgl.h"

#include <string>

namespace vhs {
namespace ui {

/* the sizes of this screen's comfortable list: the same on every page (a list's own area only limits the row's height) */
inline ListText list_text_now()
{
    const cp0_ui_metrics_t *m = cp0_ui_metrics_get();
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(m, CP0_UI_LIST_COMFORTABLE, 0, 0, 4096, 4096, &lay);
    return make_list_text(lay.text_px, lay.value_px, lay.section_px, m->text_px[CP0_TEXT_CAPTION]);
}

inline int text_width_px(const std::string &t, int px)
{
    lv_point_t sz{0, 0};
    lv_text_get_size(&sz, t.c_str(), cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

/* the largest size from px down to floor_px at which `t` fits `room` (the label is cut with dots when none does) */
inline int fit_text_px(const std::string &t, int px, int floor_px, int room)
{
    return fit_px([](const std::string &s, int p) { return text_width_px(s, p); }, t, px, floor_px, room);
}

/* A text that does not fit its room at the floor wraps onto more lines (at most three) at the largest size that needs two, instead of being
 * cut with dots: the largest size from px down to floor_px at which it fits one line (lines 1), else the largest at which two lines hold
 * it, else three lines at the floor. */
struct WrapFit {
    int px = 0;
    int lines = 1;
    std::string wrapped; /* lines > 1: the text with a newline at each break, to be set as the label's text (breaks at spaces only) */
};

inline WrapFit fit_wrap(const std::string &text, int px, int floor_px, int room)
{
    WrapFit f;
    f.px = fit_text_px(text, px, floor_px, room);
    if (text_width_px(text, f.px) + 2 <= room) return f;
    const int lo = std::min(px, floor_px);
    auto width = [](const std::string &s, int p) { return text_width_px(s, p); };
    auto lines_at = [&](int p) { return wrap_at_spaces(width, text, p, std::max(8, room - 2)); };
    /* 0.9.1: two lines hold it only when each fits (a word wider than the room has a line of its own in wrap_at_spaces, and LVGL
     * then lost its last letters: "microphon" beside "16 kHz - link" at 320x480) */
    auto all_fit = [&](const std::vector<std::string> &l, int p) {
        for (const std::string &s : l)
            if (width(s, p) + 2 > room) return false;
        return true;
    };
    f.px = lo;
    f.lines = 2;
    for (int p = px; p >= lo; --p) {
        const std::vector<std::string> l = lines_at(p);
        if (l.size() <= 2 && all_fit(l, p)) {
            f.px = p;
            f.lines = std::max(2, static_cast<int>(l.size()));
            f.wrapped = join_lines(l);
            return f;
        }
    }
    const std::vector<std::string> l = lines_at(lo);
    f.lines = std::min(3, static_cast<int>(l.size()));
    f.wrapped = join_lines(l);
    return f;
}

/* How a radio row's name is set (Format page, Power line, Sound input): the same label size as every row, made smaller only on
 * overflow, down to the value size; the Default mark beside the name when both fit, else under it (on the second line); a name that
 * does not fit even alone at the value size wraps (fit_wrap). `room_with_mark`: the name's room beside the mark, `room_alone`: without. */
struct NameFit {
    int px = 0;
    int lines = 1;
    bool mark_below = false;
    std::string wrapped; /* lines > 1: the name with a newline at each break (see WrapFit) */
};

inline NameFit fit_name(const std::string &name, const ListText &t, int room_with_mark, int room_alone, bool has_mark)
{
    NameFit f;
    const int floor_px = t.label_floor();
    if (has_mark) {
        const WrapFit w = fit_wrap(name, t.text_px, floor_px, room_with_mark);
        if (w.lines == 1) {
            f.px = w.px;
            return f;
        }
        f.mark_below = true;
    }
    const WrapFit w = fit_wrap(name, t.text_px, floor_px, room_alone);
    f.px = w.px;
    f.lines = w.lines;
    f.wrapped = w.wrapped;
    return f;
}

} // namespace ui
} // namespace vhs
