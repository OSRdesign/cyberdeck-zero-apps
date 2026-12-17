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
    avail_ = std::max(1, geo_.panel.h - pad);
    tw_ = std::max(8, geo_.panel.w - 2 * pad);
    lv_obj_set_flex_flow(col_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col_, std::max(4, geo_.gap * 6 / 10), 0);

    /* the mockup's sizes; fit() scales them down where the column would be taller than the panel */
    design_.d = std::max(40, std::min(static_cast<int>(120 * geo_.u), geo_.panel.h / 3));
    design_.sd = std::max(24, static_cast<int>(44 * geo_.u));
    design_.warn_px = std::max(geo_.txt.text_px + 6, static_cast<int>(40 * geo_.u));
    design_.line_px = geo_.txt.text_px;
    design_.small_px = geo_.txt.value_px;
    design_.gap = std::max(4, geo_.gap * 6 / 10);
    design_.margin = std::max(4, geo_.gap);
    design_.bh = target_;
    now_ = design_;

    /* the countdown ring: 120 px with an 8 px amber border at 800x480 (the mockup), never more than a third of the panel's height */
    const int d = design_.d;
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
    const int sd = design_.sd;
    spin_ = lv_spinner_create(col_);
    lv_obj_remove_flag(spin_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(spin_, sd, sd);
    lv_obj_set_style_arc_width(spin_, std::max(3, sd / 9), LV_PART_MAIN);
    lv_obj_set_style_arc_color(spin_, lv_color_hex(col::kNetSpinTrack), LV_PART_MAIN);
    lv_obj_set_style_arc_width(spin_, std::max(3, sd / 9), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(spin_, lv_color_hex(col::kNetAmber), LV_PART_INDICATOR);
    /* the failures' "!" (40 px, amber at 800x480) */
    warn_ = label(col_, design_.warn_px, col::kNetWarn);
    lv_label_set_text(warn_, "!");

    const int tw = geo_.panel.w - 2 * pad;
    line_ = label(col_, design_.line_px, col::kWhite);
    lv_obj_set_width(line_, tw);
    lv_label_set_long_mode(line_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(line_, LV_TEXT_ALIGN_CENTER, 0);
    small_ = label(col_, design_.small_px, col::kMuted);
    lv_obj_set_width(small_, tw);
    lv_label_set_long_mode(small_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(small_, LV_TEXT_ALIGN_CENTER, 0);

    buttons_ = lv_obj_create(col_);
    plain(buttons_);
    lv_obj_set_size(buttons_, LV_SIZE_CONTENT, target_);
    lv_obj_set_flex_flow(buttons_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(buttons_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(buttons_, std::max(8, geo_.gap), 0);
    lv_obj_set_style_margin_top(buttons_, design_.margin, 0);
    retry_ = make_button("Try again", true);
    cancel_ = make_button("Cancel", false);
    design_.rw = now_.rw = button_w("Try again");
    design_.cw = now_.cw = button_w("Cancel");
    toast_ = std::make_unique<Toast>(root_, geo_.toast, geo_.toast_px, nullptr);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

NetPairPage::~NetPairPage()
{
    group(false);
}

int NetPairPage::button_w(const char *text) const
{
    return std::max(target_ * 2, text_width_px(text, geo_.txt.text_px) + 2 * std::max(12, static_cast<int>(22 * geo_.u)));
}

lv_obj_t *NetPairPage::make_button(const char *text, bool primary)
{
    lv_obj_t *b = lv_button_create(buttons_);
    lv_obj_remove_style_all(b);
    const int px = geo_.txt.text_px;
    lv_obj_set_size(b, button_w(text), target_);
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

int NetPairPage::needed(const Sizes &z, Look look, bool line, bool small, bool buttons) const
{
    auto text_h = [this](lv_obj_t *l, int px) {
        lv_point_t sz{0, 0};
        lv_text_get_size(&sz, lv_label_get_text(l), cp0_ui_font_px(px), 0, 0, tw_, LV_TEXT_FLAG_NONE);
        return static_cast<int>(sz.y);
    };
    int h = 0, n = 0;
    auto add = [&](int x) {
        h += x + (n ? z.gap : 0);
        ++n;
    };
    if (look == Look::Ring) add(z.d);
    else if (look == Look::Spin) add(z.sd);
    else if (look == Look::Warn) add(lv_font_get_line_height(cp0_ui_font_px(z.warn_px)));
    if (line) add(text_h(line_, z.line_px));
    if (small) add(text_h(small_, z.small_px));
    if (buttons) add(z.bh + z.margin);
    return h;
}

/* The mockup's sizes where they fit; else, in this order, until the column fits the panel: the ring (spinner, "!") and the gaps down to
 * half, the two lines of text a pixel at a time down to the list's floors (label, detail), the ring down to its least (40 px), the
 * buttons under the TARGET height (down to 60 %). */
void NetPairPage::fit(Look look, bool line, bool small, bool buttons, bool retry)
{
    Sizes z = design_;
    auto over = [&] { return needed(z, look, line, small, buttons) > avail_; };
    for (int s = 95; s >= 50 && over(); s -= 5) {
        z.d = std::max(40, design_.d * s / 100);
        z.sd = std::max(16, design_.sd * s / 100);
        z.warn_px = std::max(geo_.txt.label_floor(), design_.warn_px * s / 100);
        z.gap = std::max(2, design_.gap * s / 100);
        z.margin = std::max(2, design_.margin * s / 100);
    }
    const int line_floor = std::min(design_.line_px, geo_.txt.label_floor());
    const int small_floor = std::min(design_.small_px, geo_.txt.detail_floor());
    while (over() && (z.line_px > line_floor || z.small_px > small_floor)) {
        z.line_px = std::max(line_floor, z.line_px - 1);
        z.small_px = std::max(small_floor, z.small_px - 1);
    }
    while (over() && z.d > 40) z.d = std::max(40, z.d - 2);
    const int bh_floor = std::max(16, target_ * 6 / 10);
    while (over() && z.bh > bh_floor) z.bh = std::max(bh_floor, z.bh - 2);
    /* the buttons' row no wider than the column (Try again and Cancel at 320x480): each gives way to an equal share, its label whole */
    const int cg = std::max(8, geo_.gap);
    if (buttons && (retry ? design_.rw + cg : 0) + design_.cw > tw_) {
        const int share = (tw_ - (retry ? cg : 0)) / (retry ? 2 : 1);
        const int lpad = 2 * std::max(6, static_cast<int>(8 * geo_.u));
        z.rw = std::min(design_.rw, std::max(text_width_px("Try again", geo_.txt.text_px) + lpad, share));
        z.cw = std::min(design_.cw, std::max(text_width_px("Cancel", geo_.txt.text_px) + lpad, share));
    }
    apply(z);
}

void NetPairPage::apply(const Sizes &z)
{
    const Sizes &o = now_;
    if (z.d != o.d || z.line_px != o.line_px) {
        lv_obj_set_size(ring_, z.d, z.d);
        lv_obj_set_style_border_width(ring_, std::max(3, z.d / 15), 0);
        /* the seconds: as the mockup's where the ring is, within the ring where it is smaller */
        const int px = z.d == design_.d ? std::max(geo_.txt.text_px, z.d / 3) : std::min(std::max(z.line_px, z.d / 3), std::max(8, z.d * 45 / 100));
        lv_obj_set_style_text_font(ring_num_, cp0_ui_font_px(px), 0);
        lv_obj_center(ring_num_);
    }
    if (z.sd != o.sd) {
        lv_obj_set_size(spin_, z.sd, z.sd);
        lv_obj_set_style_arc_width(spin_, std::max(3, z.sd / 9), LV_PART_MAIN);
        lv_obj_set_style_arc_width(spin_, std::max(3, z.sd / 9), LV_PART_INDICATOR);
    }
    if (z.warn_px != o.warn_px) lv_obj_set_style_text_font(warn_, cp0_ui_font_px(z.warn_px), 0);
    if (z.line_px != o.line_px) lv_obj_set_style_text_font(line_, cp0_ui_font_px(z.line_px), 0);
    if (z.small_px != o.small_px) lv_obj_set_style_text_font(small_, cp0_ui_font_px(z.small_px), 0);
    if (z.gap != o.gap) lv_obj_set_style_pad_row(col_, z.gap, 0);
    if (z.margin != o.margin) lv_obj_set_style_margin_top(buttons_, z.margin, 0);
    if (z.bh != o.bh) {
        lv_obj_set_height(buttons_, z.bh);
        for (lv_obj_t *b : {retry_, cancel_}) lv_obj_set_height(b, z.bh);
    }
    if (z.rw != o.rw) lv_obj_set_width(retry_, z.rw);
    if (z.cw != o.cw) lv_obj_set_width(cancel_, z.cw);
    now_ = z;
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
    fit(waiting ? Look::Ring : checking ? Look::Spin : failed ? Look::Warn : Look::None, !t.line.empty(), !t.small.empty(), !paired, failed && t.retry);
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
