/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the network camera's glyphs (see net_glyphs.hpp).
 */
#include "net_glyphs.hpp"

#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cstdint>

namespace vhs {
namespace ui {
namespace {

int bar_w(int h)
{
    return std::max(2, (h * 4 + 8) / 16);
}

int bar_gap(int h)
{
    return std::max(1, (h * 2 + 8) / 16);
}

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

} // namespace

int wifi_bars_w(int h)
{
    return 4 * bar_w(h) + 3 * bar_gap(h);
}

lv_obj_t *make_wifi_bars(lv_obj_t *parent, int h, int lit, bool hi)
{
    h = std::max(6, h);
    lv_obj_t *g = lv_obj_create(parent);
    plain(g);
    lv_obj_set_size(g, wifi_bars_w(h), h);
    const int w = bar_w(h), gap = bar_gap(h);
    static const int kH[4] = {5, 9, 13, 16};
    for (int i = 0; i < 4; ++i) {
        lv_obj_t *b = lv_obj_create(g);
        plain(b);
        const int bh = std::max(2, (h * kH[i] + 8) / 16);
        lv_obj_set_size(b, w, bh);
        lv_obj_set_pos(b, i * (w + gap), h - bh);
        lv_obj_set_style_radius(b, std::max(1, w / 4), 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    }
    set_wifi_bars(g, lit, hi);
    return g;
}

void set_wifi_bars(lv_obj_t *glyph, int lit, bool hi)
{
    if (!glyph) return;
    const std::uint32_t on = hi ? col::kNetBarsHi : col::kNetBars;
    for (int i = 0; i < 4 && i < static_cast<int>(lv_obj_get_child_count(glyph)); ++i)
        lv_obj_set_style_bg_color(lv_obj_get_child(glyph, i), lv_color_hex(i < lit ? on : col::kNetBarsOff), 0);
}

int net_tag_h(int px)
{
    return line_of(px) + 2 * std::max(1, px / 8);
}

int net_tag_w(const std::string &text, int px)
{
    return text_width_px(text, px) + 2 * std::max(4, px / 2) + 2;
}

lv_obj_t *make_net_tag(lv_obj_t *parent, const std::string &text, int px, bool fresh)
{
    lv_obj_t *t = lv_obj_create(parent);
    plain(t);
    lv_obj_set_size(t, net_tag_w(text, px), net_tag_h(px));
    lv_obj_set_style_radius(t, std::max(2, px / 3), 0);
    lv_obj_set_style_bg_color(t, lv_color_hex(fresh ? col::kNetTagNew : col::kNetTagSaved), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_t *l = lv_label_create(t);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(fresh ? col::kNetTagNewText : col::kNetTagSavedText), 0);
    lv_label_set_text(l, text.c_str());
    lv_obj_center(l);
    return t;
}

} // namespace ui
} // namespace vhs
