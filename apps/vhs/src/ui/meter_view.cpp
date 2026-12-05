/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: Cassette's level meter (see meter_view.hpp).
 */
#include "meter_view.hpp"

#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace vhs {
namespace ui {
namespace {

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

int text_w(const char *t, int px)
{
    lv_point_t sz{0, 0};
    lv_text_get_size(&sz, t, cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

std::uint32_t bar_color(int i)
{
    return i >= 14 ? col::kHot : (i >= 12 ? col::kWarn : col::kOk);
}

} // namespace

MeterView::MeterView(lv_obj_t *parent) : parent_(parent)
{
    for (int i = 0; i < kSteps; ++i) {
        bars_[i] = lv_obj_create(parent);
        plain(bars_[i]);
        lv_obj_set_style_bg_color(bars_[i], lv_color_hex(bar_color(i)), 0);
        lv_obj_set_style_bg_opa(bars_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_opa(bars_[i], 56, 0); /* an unlit step: 22 % */
        lv_obj_add_flag(bars_[i], LV_OBJ_FLAG_HIDDEN);
    }
    tick_ = lv_obj_create(parent);
    plain(tick_);
    lv_obj_set_style_bg_color(tick_, lv_color_hex(col::kWhite), 0);
    lv_obj_set_style_bg_opa(tick_, LV_OPA_COVER, 0);
    lv_obj_add_flag(tick_, LV_OBJ_FLAG_HIDDEN);
    bracket_ = lv_obj_create(parent);
    plain(bracket_);
    lv_obj_set_style_bg_opa(bracket_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(bracket_, lv_color_hex(col::kMuted), 0);
    lv_obj_set_style_border_width(bracket_, 2, 0);
    lv_obj_set_style_border_side(bracket_, static_cast<lv_border_side_t>(LV_BORDER_SIDE_BOTTOM | LV_BORDER_SIDE_LEFT | LV_BORDER_SIDE_RIGHT), 0);
    lv_obj_add_flag(bracket_, LV_OBJ_FLAG_HIDDEN);
    target_ = lv_label_create(parent);
    lv_obj_remove_flag(target_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_color(target_, lv_color_hex(col::kMuted), 0);
    lv_label_set_text(target_, "TARGET");
    lv_obj_add_flag(target_, LV_OBJ_FLAG_HIDDEN);
    peak_dot_ = lv_obj_create(parent);
    plain(peak_dot_);
    lv_obj_set_style_radius(peak_dot_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(peak_dot_, lv_color_hex(col::kHot), 0);
    lv_obj_set_style_bg_opa(peak_dot_, LV_OPA_COVER, 0);
    lv_obj_set_style_opa(peak_dot_, 56, 0);
    lv_obj_add_flag(peak_dot_, LV_OBJ_FLAG_HIDDEN);
    if (std::getenv("VHS_FAKE") && std::getenv("VHS_DEBUG_METER")) {
        dbg_ = lv_label_create(parent);
        lv_obj_remove_flag(dbg_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_color(dbg_, lv_color_hex(0x808080), 0);
        lv_obj_set_style_text_font(dbg_, cp0_ui_font_px(10), 0);
        lv_label_set_text(dbg_, "");
        lv_obj_add_flag(dbg_, LV_OBJ_FLAG_HIDDEN);
    }
    peak_txt_ = lv_label_create(parent);
    lv_obj_remove_flag(peak_txt_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_color(peak_txt_, lv_color_hex(col::kMuted), 0);
    lv_label_set_text(peak_txt_, "PEAK");
    lv_obj_add_flag(peak_txt_, LV_OBJ_FLAG_HIDDEN);
}

MeterView::~MeterView() = default;

int MeterView::needed_height(int bar_h, int label_px, bool with_label)
{
    const int gap = std::max(2, bar_h / 6);
    return bar_h + gap + std::max(4, bar_h / 4) + (with_label ? label_px * 5 / 4 + 1 : 0);
}

void MeterView::place(const Rect &area, int bar_h, int label_px, bool with_label)
{
    area_ = area;
    bar_h_ = bar_h;
    const int dot_d = std::max(6, label_px * 7 / 10);
    const int peak_w = text_w("PEAK", label_px) + dot_d + std::max(3, label_px / 3);
    const int pad = std::max(4, bar_h / 3);
    const int bars_w = std::max(15 * 3, area.w - peak_w - pad);
    gap_ = std::max(2, bar_h / 6);
    tick_w_ = std::max(2, gap_ - 1);
    led_w_ = std::max(3, (bars_w - gap_ * (kSteps - 1) - gap_) / kSteps);
    x0_ = area.x;
    const int pitch = led_w_ + gap_;
    for (int i = 0; i < kSteps; ++i) {
        lv_obj_set_pos(bars_[i], x0_ + i * pitch, area.y);
        lv_obj_set_size(bars_[i], led_w_, bar_h);
        lv_obj_set_style_radius(bars_[i], std::max(1, led_w_ / 6), 0);
    }
    lv_obj_set_size(tick_, tick_w_, bar_h);
    const int bh = std::max(4, bar_h / 4);
    /* the TARGET bracket: the steps from -18 to -6 dBFS (the 9th to the 12th) */
    lv_obj_set_pos(bracket_, x0_ + 8 * pitch, area.y + bar_h + gap_);
    lv_obj_set_size(bracket_, 4 * pitch - gap_, bh);
    lv_obj_set_style_radius(bracket_, 2, 0);
    lv_obj_set_style_text_font(target_, cp0_ui_font_px(label_px), 0);
    lv_obj_set_style_text_letter_space(target_, std::max(1, label_px / 10), 0);
    if (with_label) {
        lv_obj_update_layout(target_);
        const int tw = lv_obj_get_width(target_);
        lv_obj_set_pos(target_, x0_ + 8 * pitch + (4 * pitch - gap_ - tw) / 2, area.y + bar_h + gap_ + bh + 1);
    }
    lv_obj_set_style_text_font(peak_txt_, cp0_ui_font_px(label_px), 0);
    lv_obj_set_size(peak_dot_, dot_d, dot_d);
    const int px = area.right() - peak_w;
    lv_obj_set_pos(peak_dot_, px, area.y + (bar_h - dot_d) / 2);
    lv_obj_set_pos(peak_txt_, px + dot_d + std::max(3, label_px / 3), area.y + (bar_h - label_px * 5 / 4) / 2);
    with_label_ = with_label;
    if (dbg_) lv_obj_set_pos(dbg_, area.x, std::max(0, area.y - 12));
    lit_ = hold_ = -1;
    show(shown_);
}

void MeterView::show(bool on)
{
    shown_ = on;
    auto vis = [on](lv_obj_t *o) {
        if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    };
    for (lv_obj_t *b : bars_) vis(b);
    vis(bracket_);
    vis(peak_dot_);
    vis(peak_txt_);
    if (!on) lv_obj_add_flag(tick_, LV_OBJ_FLAG_HIDDEN);
    if (dbg_) {
        if (on) lv_obj_remove_flag(dbg_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(dbg_, LV_OBJ_FLAG_HIDDEN);
    }
    if (on && with_label_) lv_obj_remove_flag(target_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(target_, LV_OBJ_FLAG_HIDDEN);
}

void MeterView::set(const MeterSnapshot &m, bool muted)
{
    int lit = 0, hold = 0;
    bool peak = false;
    if (!muted && m.channels > 0) {
        lit = std::min<int>(kSteps, m.ch[0].bar);
        hold = std::min<int>(kSteps, m.ch[0].hold_bar);
        peak = m.ch[0].peak_lamp;
        if (m.channels > 1) { /* stereo: the louder side */
            lit = std::max<int>(lit, std::min<int>(kSteps, m.ch[1].bar));
            hold = std::max<int>(hold, std::min<int>(kSteps, m.ch[1].hold_bar));
            peak = peak || m.ch[1].peak_lamp;
        }
    }
    if (lit != lit_) {
        for (int i = 0; i < kSteps; ++i) lv_obj_set_style_opa(bars_[i], i < lit ? LV_OPA_COVER : 56, 0);
        lit_ = lit;
    }
    if (hold != hold_) {
        if (hold > 0) {
            const int pitch = led_w_ + gap_;
            lv_obj_set_pos(tick_, x0_ + hold * pitch - (gap_ + tick_w_) / 2, area_.y);
            if (shown_) lv_obj_remove_flag(tick_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(tick_, LV_OBJ_FLAG_HIDDEN);
        }
        hold_ = hold;
    }
    if (peak != peak_on_) {
        lv_obj_set_style_opa(peak_dot_, peak ? LV_OPA_COVER : 56, 0);
        peak_on_ = peak;
    }
    muted_ = muted;
    if (dbg_) {
        const std::string t = "meter " + std::to_string(lit) + " peak " + (peak ? "1" : "0") + " muted " + (muted ? "1" : "0");
        if (t != dbg_text_) {
            dbg_text_ = t;
            lv_label_set_text(dbg_, t.c_str());
        }
    }
}

} // namespace ui
} // namespace vhs
