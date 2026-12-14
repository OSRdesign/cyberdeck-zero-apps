/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the "Recording is falling behind" dialog (see behind_dialog.hpp).
 */
#include "behind_dialog.hpp"

#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vhs {
namespace ui {
namespace {

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *label(lv_obj_t *parent, int px, std::uint32_t rgb)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
    return l;
}

/* The buttons share the row by their words: "Keep going" beside "Stop" needs more than half (equal widths cut it at 320 px); two words of one
 * length (Cancel, Switch) still get equal buttons. */
int grow_of(const char *text)
{
    int n = 0;
    for (const unsigned char *c = reinterpret_cast<const unsigned char *>(text); *c; ++c)
        if ((*c & 0xC0) != 0x80) ++n;
    return n + 6;
}

} // namespace

BehindDialog::BehindDialog(lv_obj_t *root, int w, int h, double u, int target, lv_group_t *group, std::function<void()> cancel,
                           std::function<void()> do_switch, const DialogTexts &texts, DialogLook look)
    : w_(w), h_(h), group_(group), cancel_(std::move(cancel)), switch_(std::move(do_switch)), look_(look)
{
    const bool ed = look_ == DialogLook::Edit;
    auto R = [u](double v) { return std::max(1, static_cast<int>(std::floor(v * u + 0.5))); };
    const int title_px = R(20), text_px = R(15), btn_px = R(17);
    const int pad_x = R(20), pad_y = R(18), gap = R(12), radius = R(14);
    const int btn_h = target; /* the canvas draws 46 at 44: exactly the touch target (the harness checks "exactly TARGET") */
    ring_ = std::max(2, R(2));
    const int bw = std::max(R(200), std::min(w - 2 * R(24), R(400)));
    const int inner = bw - 2 * pad_x;

    dim_ = lv_obj_create(root);
    plain(dim_);
    lv_obj_add_flag(dim_, LV_OBJ_FLAG_CLICKABLE); /* the page under it gets no tap */
    lv_obj_set_pos(dim_, 0, 0);
    lv_obj_set_size(dim_, w, h);
    lv_obj_set_style_bg_color(dim_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(dim_, 158, 0); /* rgba(0,0,0,.62) */

    box_ = lv_obj_create(dim_);
    plain(box_);
    lv_obj_set_style_bg_color(box_, lv_color_hex(ed ? col::kEditSheet : col::kDialog), 0);
    lv_obj_set_style_bg_opa(box_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box_, ed ? R(10) : radius, 0);
    if (ed) { /* canvas F to I: a 1 px #333 border */
        lv_obj_set_style_border_width(box_, 1, 0);
        lv_obj_set_style_border_color(box_, lv_color_hex(col::kEditBorder), 0);
    }
    lv_obj_set_width(box_, bw);
    lv_obj_set_height(box_, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_left(box_, pad_x, 0);
    lv_obj_set_style_pad_right(box_, pad_x, 0);
    lv_obj_set_style_pad_top(box_, pad_y, 0);
    lv_obj_set_style_pad_bottom(box_, pad_y, 0);
    lv_obj_set_flex_flow(box_, LV_FLEX_FLOW_COLUMN);

    lv_obj_t *title = label(box_, title_px, ed ? col::kEditTitle : col::kWhite);
    lv_obj_set_width(title, inner);
    lv_label_set_long_mode(title, LV_LABEL_LONG_MODE_WRAP);
    lv_label_set_text(title, texts.title);
    title_ = title;
    lv_obj_t *text = label(box_, text_px, ed ? col::kEditDialogText : col::kDialogText);
    lv_obj_set_width(text, inner);
    lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_pad_top(text, R(6), 0);
    lv_label_set_text(text, texts.text);
    if (!texts.text || !*texts.text) lv_obj_add_flag(text, LV_OBJ_FLAG_HIDDEN); /* a question with a title only (the time-lapse's Esc question) */
    text_ = text;

    /* 0.8.0 (E9): the caller's part (the save box's choices, the progress), hidden until asked for */
    extra_ = lv_obj_create(box_);
    plain(extra_);
    lv_obj_set_width(extra_, inner);
    lv_obj_set_height(extra_, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_top(extra_, R(10), 0);
    lv_obj_set_flex_flow(extra_, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(extra_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t *row = lv_obj_create(box_);
    plain(row);
    lv_obj_set_width(row, inner);
    lv_obj_set_height(row, btn_h);
    lv_obj_set_style_margin_top(row, R(16), 0);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, gap, 0);
    lv_obj_set_style_pad_row(row, gap, 0);
    row_ = row;
    btn_h_ = btn_h;
    btn_px_ = btn_px;
    btn_pad_ = R(18);
    if (ed) {
        /* the focus ring lies outside the button (its width and its pad): the row keeps that much room around the buttons, so it
         * does not cut the ring (the row clips its children) */
        ring_room_ = ring_ + std::max(1, R(1.5));
        lv_obj_set_style_pad_all(row, ring_room_, 0);
        lv_obj_set_style_margin_top(row, std::max(0, R(14) - ring_room_), 0);
    }
    inner_ = inner;
    gap_ = gap;
    const char *names[2] = {texts.first, texts.second};
    for (int i = 0; i < 2; ++i) {
        btn_[i] = lv_obj_create(row);
        plain(btn_[i]);
        lv_obj_add_flag(btn_[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_flex_grow(btn_[i], grow_of(names[i]));
        lv_obj_set_height(btn_[i], btn_h);
        lv_obj_set_style_radius(btn_[i], ed ? R(8) : btn_h / 2, 0);
        lv_obj_set_style_bg_opa(btn_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(btn_[i], lv_color_hex(base(i)), 0);
        if (ed) { /* the canvas's ring: a blue outline 2u off the button (paint) */
            lv_obj_set_style_outline_color(btn_[i], lv_color_hex(col::kEditBlue), 0);
            lv_obj_set_style_outline_pad(btn_[i], std::max(1, R(1.5)), 0);
        } else {
            lv_obj_set_style_border_width(btn_[i], ring_, 0);
        }
        lv_obj_set_user_data(btn_[i], reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
        lv_obj_add_event_cb(btn_[i], button_cb, LV_EVENT_CLICKED, this);
        lv_obj_t *t = label(btn_[i], btn_px, i == 0 || ed ? col::kWhite : col::kGoldInk);
        lv_label_set_text(t, names[i]);
        lv_obj_center(t);
        btn_label_[i] = t;
    }
    lay_buttons(texts.first, texts.second);
    lv_obj_add_flag(dim_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_update_layout(box_);
    lv_obj_set_pos(box_, (w - lv_obj_get_width(box_)) / 2, std::max(0, (h - lv_obj_get_height(box_)) / 2));
}

/* Side by side, each by its words; where the two words do not fit side by side (320 px: "Keep going" / "Stop and save") the buttons go one
 * under the other, the box's width each, the first (Cancel) on top: the words stay whole at their size (fix round 1, 2026-12-13). */
void BehindDialog::lay_buttons(const char *first, const char *second)
{
    const char *names[2] = {first ? first : "", second ? second : ""};
    if (look_ == DialogLook::Edit) {
        /* canvas F to I: each button as wide as its words (TARGET at least), at the box's right; one under the other (the box's width
         * each, the first on top) where the two do not fit side by side */
        int bw[2];
        for (int i = 0; i < 2; ++i) bw[i] = std::max(btn_h_, text_width_px(names[i], btn_px_) + 2 * btn_pad_);
        const int room = inner_ - 2 * ring_room_;
        const int need = single_ ? bw[0] : bw[0] + bw[1] + gap_;
        stacked_ = !single_ && need > room;
        lv_obj_set_flex_flow(row_, stacked_ ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(row_, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_height(row_, (stacked_ ? 2 * btn_h_ + gap_ : btn_h_) + 2 * ring_room_);
        for (int i = 0; i < 2; ++i) {
            lv_obj_set_flex_grow(btn_[i], 0);
            lv_obj_set_width(btn_[i], stacked_ ? room : std::min(room, bw[i]));
        }
        if (single_) lv_obj_add_flag(btn_[1], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(btn_[1], LV_OBJ_FLAG_HIDDEN);
        return;
    }
    /* Side by side, each by its words; where the two words do not fit side by side (320 px: "Keep going" / "Stop and save") the buttons go
     * one under the other, the box's width each, the first (Cancel) on top: the words stay whole at their size (fix round 1, 2026-12-13). */
    const int side = std::max(btn_h_ / 3, 8); /* the words keep off the pill's round ends */
    const int need = text_width_px(names[0], btn_px_) + text_width_px(names[1], btn_px_) + 4 * side + gap_;
    stacked_ = need > inner_;
    lv_obj_set_flex_flow(row_, stacked_ ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW);
    lv_obj_set_height(row_, stacked_ ? 2 * btn_h_ + gap_ : btn_h_);
    for (int i = 0; i < 2; ++i) {
        if (stacked_) {
            lv_obj_set_flex_grow(btn_[i], 0);
            lv_obj_set_width(btn_[i], inner_);
        } else {
            lv_obj_set_flex_grow(btn_[i], grow_of(names[i]));
        }
    }
}

std::uint32_t BehindDialog::base(int i) const
{
    if (look_ == DialogLook::Edit) {
        if (i == 0) return col::kEditTrack;
        return dimmed_ ? 0x1F2224 : col::kEditBlue; /* canvas: a dimmed button #1f2224 with #666 words */
    }
    return i == 0 ? col::kCancelBg : col::kGold;
}

lv_obj_t *BehindDialog::extra()
{
    lv_obj_remove_flag(extra_, LV_OBJ_FLAG_HIDDEN);
    return extra_;
}

void BehindDialog::relayout()
{
    lv_obj_update_layout(box_);
    lv_obj_set_pos(box_, (w_ - lv_obj_get_width(box_)) / 2, std::max(0, (h_ - lv_obj_get_height(box_)) / 2));
}

void BehindDialog::set_single(bool one)
{
    if (single_ == one) return;
    single_ = one;
    if (single_) focus_ = 0;
    lay_buttons(lv_label_get_text(btn_label_[0]), lv_label_get_text(btn_label_[1]));
    paint();
    relayout();
}

void BehindDialog::set_focus(int i)
{
    focus_ = i;
    paint();
}

void BehindDialog::set_second_dimmed(bool dim)
{
    if (dimmed_ == dim) return;
    dimmed_ = dim;
    lv_obj_set_style_bg_color(btn_[1], lv_color_hex(base(1)), 0);
    lv_obj_set_style_text_color(btn_label_[1], lv_color_hex(dim ? col::kEditDimText : (look_ == DialogLook::Edit ? col::kWhite : col::kGoldInk)), 0);
    paint();
}

BehindDialog::~BehindDialog()
{
    if (hide_timer_) lv_timer_delete(hide_timer_);
    if (group_ && box_ && lv_obj_is_valid(box_) && lv_obj_get_group(box_)) lv_group_remove_obj(box_);
    if (dim_ && lv_obj_is_valid(dim_)) lv_obj_delete(dim_);
}

void BehindDialog::set_texts(const DialogTexts &t)
{
    lv_label_set_text(title_, t.title);
    lv_label_set_text(text_, t.text);
    if (!t.text || !*t.text) lv_obj_add_flag(text_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(text_, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(btn_label_[0], t.first);
    lv_label_set_text(btn_label_[1], t.second);
    lay_buttons(t.first, t.second);
    lv_obj_center(btn_label_[0]);
    lv_obj_center(btn_label_[1]);
    relayout();
}

void BehindDialog::paint()
{
    for (int i = 0; i < 2; ++i) {
        const bool on = i == focus_;
        if (look_ == DialogLook::Edit) {
            lv_obj_set_style_outline_width(btn_[i], on ? ring_ : 0, 0); /* the focus ring: blue, outside the button */
            continue;
        }
        lv_obj_set_style_border_color(btn_[i], lv_color_hex(on ? col::kWhite : base(i)), 0); /* the focus ring */
    }
}

void BehindDialog::hide_later()
{
    if (!shown_ || hiding_) return;
    hiding_ = true;
    hide_timer_ = lv_timer_create(
        [](lv_timer_t *t) {
            auto *self = static_cast<BehindDialog *>(lv_timer_get_user_data(t));
            self->hide_timer_ = nullptr;
            lv_timer_delete(t);
            self->show(false);
        },
        150, this);
}

void BehindDialog::show(bool on)
{
    shown_ = on;
    hiding_ = false;
    if (on) {
        focus_ = 0; /* Cancel: Enter alone cancels */
        paint();
        lv_obj_remove_flag(dim_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(dim_);
        if (group_ && !lv_obj_get_group(box_)) { /* the question takes the keys' focus (the shutter keeps none of them) */
            prev_focus_ = lv_group_get_focused(group_);
            lv_group_add_obj(group_, box_);
            lv_group_focus_obj(box_);
        }
    } else {
        lv_obj_add_flag(dim_, LV_OBJ_FLAG_HIDDEN);
        if (group_ && lv_obj_get_group(box_)) {
            lv_group_remove_obj(box_);
            if (prev_focus_ && lv_obj_is_valid(prev_focus_)) lv_group_focus_obj(prev_focus_);
            prev_focus_ = nullptr;
        }
    }
}

void BehindDialog::move(int)
{
    if (single_) return;
    focus_ = focus_ == 0 ? 1 : 0;
    paint();
}

void BehindDialog::press()
{
    if (focus_ == 0 || single_) {
        if (cancel_) cancel_();
    } else if (switch_) {
        switch_();
    }
}

void BehindDialog::button_cb(lv_event_t *e)
{
    auto *self = static_cast<BehindDialog *>(lv_event_get_user_data(e));
    const int i = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    if (i == 0) {
        if (self->cancel_) self->cancel_();
    } else if (self->switch_) {
        self->switch_();
    }
}

} // namespace ui
} // namespace vhs
