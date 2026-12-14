/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the Edit page's save box and progress dialog (see editor_dialogs.hpp).
 */
#include "editor_dialogs.hpp"

#include "core/edit/texts.hpp"
#include "core/layout/list_text.hpp"
#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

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

void set_text(lv_obj_t *l, const std::string &t)
{
    if (std::strcmp(lv_label_get_text(l), t.c_str()) != 0) lv_label_set_text(l, t.c_str());
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the save box (canvas F) */

SaveBox::SaveBox(lv_obj_t *root, int w, int h, double u, int target, int row, int caption, lv_group_t *group, std::function<void(bool)> choose,
                 std::function<void()> cancel, std::function<void()> save)
    : choose_(std::move(choose))
{
    auto R = [u](double v) { return std::max(1, static_cast<int>(std::floor(v * u + 0.5))); };
    const int cap = std::max(kMinCaptionPx, caption);
    dlg_ = std::make_unique<BehindDialog>(root, w, h, u, target, group, std::move(cancel), std::move(save),
                                          DialogTexts{kSaveBoxTitle, "", kSaveCancel, kEditSave}, DialogLook::Edit);
    ring_ = std::max(2, R(2));
    lv_obj_t *x = dlg_->extra();
    lv_obj_set_style_pad_row(x, R(4), 0);
    const int inner = dlg_->inner_width();
    const int pad = R(8), d = std::max(12, R(15)), gap = R(10);
    const int name_px = std::max(cap, R(16.5)), sub_px = std::max(cap, R(11));
    /* E10 (canvas K): the merge box's summary, over the choices (hidden in the Edit box) */
    summary_ = label(x, std::max(cap, R(13.5)), col::kMuted);
    lv_obj_set_width(summary_, inner);
    lv_label_set_long_mode(summary_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_pad_bottom(summary_, R(4), 0);
    lv_obj_add_flag(summary_, LV_OBJ_FLAG_HIDDEN);
    title_ = kSaveBoxTitle;
    const char *names[2] = {kSaveAsNew, kSaveReplace};
    for (int i = 0; i < 2; ++i) {
        lv_obj_t *o = lv_obj_create(x);
        plain(o);
        lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_width(o, inner);
        lv_obj_set_height(o, LV_SIZE_CONTENT);
        lv_obj_set_style_min_height(o, row, 0);
        lv_obj_set_style_pad_hor(o, pad, 0);
        lv_obj_set_style_pad_ver(o, R(6), 0);
        lv_obj_set_style_radius(o, R(7), 0);
        lv_obj_set_style_bg_color(o, lv_color_hex(col::kEditTrack), 0);
        lv_obj_set_style_border_color(o, lv_color_hex(col::kEditBlue), 0);
        lv_obj_set_flex_flow(o, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(o, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(o, gap, 0);
        lv_obj_set_user_data(o, reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
        lv_obj_add_event_cb(o, opt_cb, LV_EVENT_CLICKED, this);
        lv_obj_t *dot = lv_obj_create(o);
        plain(dot);
        lv_obj_set_size(dot, d, d);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(dot, lv_color_hex(0x777777), 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(col::kEditBlue), 0);
        lv_obj_t *colm = lv_obj_create(o);
        plain(colm);
        lv_obj_set_width(colm, inner - 2 * pad - d - gap);
        lv_obj_set_height(colm, LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(colm, LV_FLEX_FLOW_COLUMN);
        lv_obj_t *n = label(colm, name_px, col::kWhite);
        lv_label_set_text(n, names[i]);
        lv_obj_t *sub = label(colm, sub_px, col::kMuted);
        lv_obj_set_width(sub, inner - 2 * pad - d - gap);
        lv_label_set_long_mode(sub, LV_LABEL_LONG_MODE_WRAP);
        opt_[i] = o;
        dot_[i] = dot;
        name_[i] = n;
        sub_[i] = sub;
    }
    space_ = label(x, std::max(cap, R(12)), col::kEditDialogText);
    lv_obj_set_width(space_, inner);
    lv_label_set_long_mode(space_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_pad_top(space_, R(4), 0);
    lv_obj_add_flag(space_, LV_OBJ_FLAG_HIDDEN);
}

void SaveBox::opt_cb(lv_event_t *e)
{
    auto *self = static_cast<SaveBox *>(lv_event_get_user_data(e));
    const int i = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    if (self->choose_) self->choose_(i == 1);
}

void SaveBox::update(const SaveView &v)
{
    bool relay = false;
    const bool merge = v.kind == SaveView::Kind::Merge;
    std::string title = kSaveBoxTitle, summary;
    std::string subs[2] = {v.new_text, v.replace_text};
    bool second_on = v.replace, second_ok = v.replace_ok;
    if (merge) { /* E10, canvas K */
        const MergeBoxWords w = merge_box_words(v);
        title = w.title;
        summary = w.summary;
        subs[0] = w.keep_text;
        subs[1] = w.delete_text;
        second_on = v.delete_originals;
        second_ok = w.delete_ok;
    }
    if (merge != merge_ || title != title_) {
        merge_ = merge;
        title_ = title;
        dlg_->set_texts(DialogTexts{title_.c_str(), "", kSaveCancel, merge ? kMergeTitle : kEditSave});
        set_text(name_[0], merge ? kMergeKeep : kSaveAsNew);
        set_text(name_[1], merge ? kMergeDeleteOriginals : kSaveReplace);
        relay = true;
    }
    if (summary != summary_text_) {
        summary_text_ = summary;
        set_text(summary_, summary);
        if (summary.empty()) lv_obj_add_flag(summary_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(summary_, LV_OBJ_FLAG_HIDDEN);
        relay = true;
    }
    for (int i = 0; i < 2; ++i) {
        if (subs[i] != sub_text_[i]) {
            sub_text_[i] = subs[i];
            set_text(sub_[i], subs[i]);
            relay = true;
        }
        const bool on = (i == 1) == second_on;
        lv_obj_set_style_bg_opa(opt_[i], on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(opt_[i], on ? ring_ : 0, 0); /* canvas F: the chosen row's blue ring */
        lv_obj_set_style_bg_opa(dot_[i], on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(dot_[i], on ? 0 : std::max(2, ring_), 0);
    }
    /* D-81: Replace original dimmed on a locked scene (Merge: Delete originals when every scene is locked), its reason on its line */
    lv_obj_set_style_text_color(name_[1], lv_color_hex(second_ok ? col::kWhite : col::kEditDimText), 0);
    if (v.space_short != space_text_) {
        space_text_ = v.space_short;
        set_text(space_, v.space_short);
        if (v.space_short.empty()) lv_obj_add_flag(space_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(space_, LV_OBJ_FLAG_HIDDEN);
        relay = true;
    }
    dlg_->set_second_dimmed(!v.can_go); /* the disk is short: Save dimmed, the line says why */
    if (relay) dlg_->relayout();
}

void SaveBox::show(bool on)
{
    dlg_->show(on);
    if (on) {
        dlg_->set_focus(-1); /* canvas F: the ring is on the chosen row; Enter saves */
        dlg_->relayout();
    }
}

/* ------------------------------------------------------------------------------------------------ the progress (canvas H) */

SaveProgress::SaveProgress(lv_obj_t *root, int w, int h, double u, int target, int caption, lv_group_t *group, std::function<void()> cancel)
{
    auto R = [u](double v) { return std::max(1, static_cast<int>(std::floor(v * u + 0.5))); };
    const int cap = std::max(kMinCaptionPx, caption);
    dlg_ = std::make_unique<BehindDialog>(root, w, h, u, target, group, cancel, cancel, DialogTexts{kSaveSaving, kSaveGoesOn, kSaveCancel, ""},
                                          DialogLook::Edit);
    dlg_->set_single(true);
    lv_obj_t *x = dlg_->extra();
    const int inner = dlg_->inner_width();
    status_ = label(x, std::max(cap, R(14)), col::kMuted);
    lv_obj_set_width(status_, inner);
    lv_obj_set_style_pad_bottom(status_, R(5), 0);
    const int bar_h = std::max(6, R(10));
    track_ = lv_obj_create(x);
    plain(track_);
    lv_obj_set_size(track_, inner, bar_h);
    lv_obj_set_style_radius(track_, bar_h / 2, 0);
    lv_obj_set_style_bg_color(track_, lv_color_hex(col::kEditBorder), 0);
    lv_obj_set_style_bg_opa(track_, LV_OPA_COVER, 0);
    fill_ = lv_obj_create(track_);
    plain(fill_);
    lv_obj_set_size(fill_, 0, bar_h);
    lv_obj_set_style_radius(fill_, bar_h / 2, 0);
    lv_obj_set_style_bg_color(fill_, lv_color_hex(col::kEditBlue), 0);
    lv_obj_set_style_bg_opa(fill_, LV_OPA_COVER, 0);
    track_w_ = inner;
    line_ = label(x, std::max(cap, R(12.5)), col::kMuted);
    lv_obj_set_width(line_, inner);
    lv_label_set_long_mode(line_, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_pad_top(line_, R(5), 0);
}

void SaveProgress::update(const SaveView &v)
{
    const std::string head = v.kind == SaveView::Kind::Merge ? kSaveMerging : kSaveSaving;
    if (head != title_) {
        title_ = head;
        dlg_->set_texts(DialogTexts{title_.c_str(), v.kind == SaveView::Kind::Merge ? kMergeGoesOn : kSaveGoesOn, kSaveCancel, ""});
    }
    /* "Saving 2 of 3" under the text; not when it says only what the title says ("Saving", one piece) */
    set_text(status_, v.title);
    if (v.title.empty() || v.title == head) lv_obj_add_flag(status_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(status_, LV_OBJ_FLAG_HIDDEN);
    const double f = std::max(0.0, std::min(1.0, v.fraction));
    lv_obj_set_width(fill_, static_cast<int>(f * track_w_ + 0.5));
    set_text(line_, v.progress);
    dlg_->relayout();
}

void SaveProgress::show(bool on)
{
    dlg_->show(on); /* Cancel focused (canvas H) */
}

} // namespace ui
} // namespace vhs
