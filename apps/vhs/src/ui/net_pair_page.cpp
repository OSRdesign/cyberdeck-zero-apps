/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the pairing page (see net_pair_page.hpp).
 */
#include "net_pair_page.hpp"

#include "app.hpp"
#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cstdint>

namespace vhs {
namespace ui {
namespace {

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *label(lv_obj_t *parent, int px, std::uint32_t rgb)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
    lv_label_set_text(l, "");
    return l;
}

void vis(lv_obj_t *o, bool on)
{
    if (!o) return;
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

} // namespace

NetPairPage::NetPairPage(lv_obj_t *root, const FormatLayout &geo, int target, std::function<void()> cancel, std::function<void()> retry)
    : geo_(geo), target_(std::max(24, target)), on_cancel_(std::move(cancel)), on_retry_(std::move(retry))
{
    root_ = lv_obj_create(root);
    plain(root_);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
    panel_ = lv_obj_create(root_);
    plain(panel_);
    lv_obj_set_pos(panel_, geo_.panel.x, geo_.panel.y);
    lv_obj_set_size(panel_, geo_.panel.w, geo_.panel.h);
    lv_obj_set_style_bg_color(panel_, lv_color_hex(col::kPanel), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel_, std::max(2, static_cast<int>(10 * geo_.u)), 0);

    /* one centred column in the panel; the gaps the mockup's (14 px under the ring, a blank line before the buttons) */
    const int pad = std::max(8, geo_.gap * 2);
    col_ = lv_obj_create(panel_);
    plain(col_);
    lv_obj_set_pos(col_, pad, pad / 2);
    lv_obj_set_size(col_, geo_.panel.w - 2 * pad, geo_.panel.h - pad);
    lv_obj_set_flex_flow(col_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col_, std::max(4, geo_.gap * 6 / 10), 0);

    /* the countdown ring: 120 px with an 8 px amber border at 800x480 (the mockup), never more than a third of the panel's height */
    const int d = std::max(40, std::min(static_cast<int>(120 * geo_.u), geo_.panel.h / 3));
    ring_ = lv_obj_create(col_);
    plain(ring_);
    lv_obj_set_size(ring_, d, d);
    lv_obj_set_style_radius(ring_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(ring_, lv_color_hex(col::kNetAmber), 0);
    lv_obj_set_style_border_width(ring_, std::max(3, d / 15), 0);
    ring_num_ = label(ring_, std::max(geo_.txt.text_px, d / 3), col::kWhite);
    lv_obj_center(ring_num_);
    /* the spinner (44 px, a 5 px grey ring with an amber arc) */
    const int sd = std::max(24, static_cast<int>(44 * geo_.u));
    spin_ = lv_spinner_create(col_);
    lv_obj_remove_flag(spin_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(spin_, sd, sd);
    lv_obj_set_style_arc_width(spin_, std::max(3, sd / 9), LV_PART_MAIN);
    lv_obj_set_style_arc_color(spin_, lv_color_hex(col::kNetSpinTrack), LV_PART_MAIN);
    lv_obj_set_style_arc_width(spin_, std::max(3, sd / 9), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(spin_, lv_color_hex(col::kNetAmber), LV_PART_INDICATOR);
    /* the failures' "!" (40 px, amber at 800x480) */
    warn_ = label(col_, std::max(geo_.txt.text_px + 6, static_cast<int>(40 * geo_.u)), col::kNetWarn);
    lv_label_set_text(warn_, "!");

    const int tw = geo_.panel.w - 2 * pad;
    line_ = label(col_, geo_.txt.text_px, col::kWhite);
    lv_obj_set_width(line_, tw);
    lv_label_set_long_mode(line_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(line_, LV_TEXT_ALIGN_CENTER, 0);
    small_ = label(col_, geo_.txt.value_px, col::kMuted);
    lv_obj_set_width(small_, tw);
    lv_label_set_long_mode(small_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(small_, LV_TEXT_ALIGN_CENTER, 0);

    buttons_ = lv_obj_create(col_);
    plain(buttons_);
    lv_obj_set_size(buttons_, LV_SIZE_CONTENT, target_);
    lv_obj_set_flex_flow(buttons_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(buttons_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(buttons_, std::max(8, geo_.gap), 0);
    lv_obj_set_style_margin_top(buttons_, std::max(4, geo_.gap), 0);
    retry_ = make_button("Try again", true);
    cancel_ = make_button("Cancel", false);
    toast_ = std::make_unique<Toast>(root_, geo_.toast, geo_.toast_px, nullptr);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

NetPairPage::~NetPairPage()
{
    group(false);
}

lv_obj_t *NetPairPage::make_button(const char *text, bool primary)
{
    lv_obj_t *b = lv_button_create(buttons_);
    lv_obj_remove_style_all(b);
    const int px = geo_.txt.text_px;
    const int w = std::max(target_ * 2, text_width_px(text, px) + 2 * std::max(12, static_cast<int>(22 * geo_.u)));
    lv_obj_set_size(b, w, target_);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(b, std::max(4, static_cast<int>(8 * geo_.u)), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(primary ? col::kNetAmber : col::kButton), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(primary ? col::kGold : col::kButtonPressed), LV_STATE_PRESSED);
    lv_obj_set_style_outline_color(b, lv_color_hex(col::kText), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_width(b, 2, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(b, 2, LV_STATE_FOCUS_KEY);
    lv_obj_t *l = label(b, px, primary ? col::kGoldInk : col::kText);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, button_cb, LV_EVENT_CLICKED, this);
    return b;
}

void NetPairPage::button_cb(lv_event_t *e)
{
    auto *self = static_cast<NetPairPage *>(lv_event_get_user_data(e));
    lv_obj_t *b = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    /* the app changes pages on its next cycle (its later()): nothing is deleted in this event */
    if (b == self->retry_ && self->on_retry_) self->on_retry_();
    else if (b == self->cancel_ && self->on_cancel_) self->on_cancel_();
}

void NetPairPage::group(bool on)
{
    lv_group_t *g = cdk::input_group();
    if (!g) return;
    for (lv_obj_t *b : {retry_, cancel_}) {
        if (!b) continue;
        if (on && !lv_obj_has_flag(b, LV_OBJ_FLAG_HIDDEN)) lv_group_add_obj(g, b);
        else lv_group_remove_obj(b);
    }
}

void NetPairPage::show(bool on)
{
    shown_ = on;
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    group(false);
    if (on) {
        group(true);
        key_.clear();
    }
}

void NetPairPage::move_focus(int dir)
{
    lv_group_t *g = cdk::input_group();
    if (!g) return;
    if (dir < 0) lv_group_focus_prev(g);
    else lv_group_focus_next(g);
}

void NetPairPage::set_notice(const Notice &n)
{
    if (toast_) toast_->set(n);
}

void NetPairPage::set(net::PairState state, const NetPairText &t, int remaining_s)
{
    using net::PairState;
    const bool waiting = state == PairState::Waiting;
    const bool checking = state == PairState::Checking || state == PairState::Idle;
    const bool paired = state == PairState::Paired;
    const bool failed = !waiting && !checking && !paired;
    if (waiting) lv_label_set_text(ring_num_, std::to_string(std::max(0, remaining_s)).c_str());
    const std::string key = std::to_string(static_cast<int>(state)) + "|" + t.line + "|" + t.small + "|" + (t.retry ? "r" : "");
    if (key == key_) return;
    key_ = key;
    vis(ring_, waiting);
    vis(spin_, checking);
    vis(warn_, failed);
    lv_label_set_text(line_, t.line.c_str());
    lv_label_set_text(small_, t.small.c_str());
    vis(small_, !t.small.empty());
    vis(buttons_, !paired);
    vis(retry_, failed && t.retry);
    vis(cancel_, !paired);
    if (shown_) {
        group(false);
        group(true);
        lv_group_t *g = cdk::input_group();
        lv_obj_t *first = !lv_obj_has_flag(retry_, LV_OBJ_FLAG_HIDDEN) ? retry_ : cancel_;
        if (g && !lv_obj_has_flag(first, LV_OBJ_FLAG_HIDDEN)) lv_group_focus_obj(first);
    }
}

} // namespace ui
} // namespace vhs
