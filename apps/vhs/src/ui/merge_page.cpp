/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: merge mode on the Scenes list (see merge_page.hpp).
 */
#include "merge_page.hpp"

#include "core/edit/texts.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace vhs {
namespace ui {
namespace {

constexpr std::uint32_t kRingFree = 0x777777; /* canvas J: the empty ring of a row that can join */
constexpr std::uint32_t kRingDim = 0x444444;  /* ... and of a dimmed row */
constexpr std::uint32_t kDimButton = 0x1F2224; /* a dimmed button (as the dialogs' Edit look) */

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

void vis(lv_obj_t *o, bool on)
{
    if (!o) return;
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

} // namespace

MergePage::MergePage(lv_obj_t *root, const MergeLayout &geo, MergeActions act) : geo_(geo), act_(std::move(act))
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
    lv_obj_set_style_radius(panel_, static_cast<int>(10 * geo_.u), 0);

    list_ = lv_obj_create(root_);
    plain(list_);
    lv_obj_set_pos(list_, geo_.list.x, geo_.list.y);
    lv_obj_set_size(list_, geo_.list.w, geo_.list.h);
    lv_obj_add_flag(list_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_add_event_cb(list_, scroll_cb, LV_EVENT_SCROLL, this);
    spacer_ = lv_obj_create(list_);
    plain(spacer_);
    lv_obj_set_size(spacer_, 1, 1);
    const int visible = geo_.list.h / std::max(1, geo_.row_h) + 2;
    for (int i = 0; i < visible; ++i) pool_.push_back(make_row());

    /* the strip: a 1 px line over it (canvas J), the line of words, Cancel and Merge */
    strip_ = lv_obj_create(root_);
    plain(strip_);
    lv_obj_set_pos(strip_, geo_.strip.x, geo_.strip.y);
    lv_obj_set_size(strip_, geo_.strip.w, 1);
    lv_obj_set_style_bg_color(strip_, lv_color_hex(col::kDivider), 0);
    lv_obj_set_style_bg_opa(strip_, LV_OPA_COVER, 0);
    strip_text_ = label(root_, geo_.strip_px, col::kWhite);
    lv_obj_set_pos(strip_text_, geo_.strip_text.x, geo_.strip_text.y);
    lv_obj_set_size(strip_text_, geo_.strip_text.w, geo_.strip_text.h);
    lv_label_set_long_mode(strip_text_, LV_LABEL_LONG_MODE_DOTS);
    const Rect *br[2] = {&geo_.cancel, &geo_.merge};
    const char *names[2] = {kMergeCancel, kMergeTitle};
    for (int i = 0; i < 2; ++i) {
        btn_[i] = lv_obj_create(root_);
        plain(btn_[i]);
        lv_obj_add_flag(btn_[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(btn_[i], br[i]->x, br[i]->y);
        lv_obj_set_size(btn_[i], br[i]->w, br[i]->h);
        lv_obj_set_style_radius(btn_[i], geo_.btn_radius, 0);
        lv_obj_set_style_bg_opa(btn_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(btn_[i], lv_color_hex(i == 0 ? col::kEditTrack : col::kEditBlue), 0);
        lv_obj_set_style_outline_color(btn_[i], lv_color_hex(col::kEditBlue), 0);
        lv_obj_set_style_outline_pad(btn_[i], std::max(1, geo_.ring / 2 + 1), 0);
        lv_obj_set_user_data(btn_[i], reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
        lv_obj_add_event_cb(btn_[i], button_cb, LV_EVENT_CLICKED, this);
        btn_label_[i] = label(btn_[i], geo_.btn_px, col::kWhite);
        lv_label_set_text(btn_label_[i], names[i]);
        lv_obj_center(btn_label_[i]);
    }
    toast_ = std::make_unique<Toast>(root_, geo_.toast, geo_.toast_px, nullptr);
    vis(root_, false);
}

MergePage::RowW MergePage::make_row()
{
    RowW w;
    w.row = lv_obj_create(list_);
    plain(w.row);
    lv_obj_add_flag(w.row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(w.row, LV_OBJ_FLAG_EVENT_BUBBLE); /* a drag scrolls the list */
    lv_obj_set_size(w.row, geo_.list.w, geo_.row_h);
    lv_obj_set_style_radius(w.row, geo_.row_radius, 0);
    lv_obj_set_style_bg_color(w.row, lv_color_hex(col::kEditTrack), 0);
    lv_obj_set_style_bg_opa(w.row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(w.row, lv_color_hex(col::kEditBlue), 0);
    lv_obj_set_style_border_width(w.row, 0, 0);
    lv_obj_add_event_cb(w.row, row_cb, LV_EVENT_CLICKED, this);
    w.badge = lv_obj_create(w.row);
    plain(w.badge);
    lv_obj_set_pos(w.badge, geo_.badge.x, geo_.badge.y);
    lv_obj_set_size(w.badge, geo_.badge.w, geo_.badge.h);
    lv_obj_set_style_radius(w.badge, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(w.badge, lv_color_hex(col::kEditBlue), 0);
    w.num = label(w.badge, geo_.badge_px, col::kWhite);
    lv_obj_center(w.num);
    w.name = label(w.row, geo_.name_px, col::kWhite);
    lv_obj_set_pos(w.name, geo_.text_x, geo_.name_y);
    lv_obj_set_size(w.name, geo_.text_w, geo_.name_line);
    lv_label_set_long_mode(w.name, LV_LABEL_LONG_MODE_DOTS);
    w.line = label(w.row, geo_.meta_px, col::kMuted);
    lv_obj_set_pos(w.line, geo_.text_x, geo_.meta_y);
    lv_obj_set_size(w.line, geo_.text_w, geo_.meta_lines * geo_.meta_line);
    lv_label_set_long_mode(w.line, geo_.meta_lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
    vis(w.row, false);
    return w;
}

void MergePage::fill(RowW &w, int index)
{
    const MergeItem &it = items_[static_cast<std::size_t>(index)];
    w.index = index;
    lv_obj_set_user_data(w.row, reinterpret_cast<void *>(static_cast<std::intptr_t>(index)));
    lv_obj_set_pos(w.row, 0, index * geo_.row_h);
    vis(w.row, true);
    const bool focus = index == focus_;
    lv_obj_set_style_bg_opa(w.row, focus ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(w.row, focus && zone_ == 0 ? geo_.ring : 0, 0);
    const bool picked = it.number > 0;
    lv_obj_set_style_bg_opa(w.badge, picked ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(w.badge, picked ? 0 : geo_.badge_ring, 0);
    lv_obj_set_style_border_color(w.badge, lv_color_hex(it.available ? kRingFree : kRingDim), 0);
    set_text(w.num, picked ? std::to_string(it.number) : std::string());
    lv_obj_center(w.num);
    set_text(w.name, it.label);
    lv_obj_set_style_text_color(w.name, lv_color_hex(it.available ? col::kWhite : col::kEditDimText), 0);
    /* the grey line: the meta, or why it cannot join (the brief: readable grey, not the dimmed name's colour) */
    set_text(w.line, it.line);
}

void MergePage::layout_rows(bool force)
{
    const int n = static_cast<int>(items_.size());
    lv_obj_set_size(spacer_, 1, std::max(1, n * geo_.row_h));
    const int first = std::max(0, static_cast<int>(lv_obj_get_scroll_y(list_)) / std::max(1, geo_.row_h));
    std::vector<bool> used(pool_.size(), false);
    for (std::size_t k = 0; k < pool_.size(); ++k) {
        RowW &w = pool_[k];
        if (w.index >= first && w.index < first + static_cast<int>(pool_.size()) && w.index < n) used[k] = true;
        else w.index = -1;
    }
    for (int i = first; i < std::min(n, first + static_cast<int>(pool_.size())); ++i) {
        int slot = -1;
        for (std::size_t k = 0; k < pool_.size(); ++k)
            if (pool_[k].index == i) slot = static_cast<int>(k);
        if (slot < 0) {
            for (std::size_t k = 0; k < pool_.size() && slot < 0; ++k)
                if (!used[k]) slot = static_cast<int>(k);
            if (slot < 0) break;
            used[static_cast<std::size_t>(slot)] = true;
            fill(pool_[static_cast<std::size_t>(slot)], i);
        } else if (force) {
            fill(pool_[static_cast<std::size_t>(slot)], i);
        }
    }
    for (RowW &w : pool_)
        if (w.index < 0) vis(w.row, false);
}

void MergePage::show(bool on)
{
    shown_ = on;
    vis(root_, on);
    if (on) {
        zone_ = 0;
        focus_ = 0;
        items_.clear();
        lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
        layout_rows(true);
        paint_focus();
    }
}

void MergePage::update(const std::vector<MergeItem> &items, const MergeView &v, const Notice &notice)
{
    bool changed = items.size() != items_.size();
    for (std::size_t i = 0; !changed && i < items.size(); ++i) {
        const MergeItem &a = items[i], &b = items_[i];
        changed = a.name != b.name || a.label != b.label || a.line != b.line || a.number != b.number || a.available != b.available;
    }
    if (changed) {
        std::string keep = focus_ >= 0 && focus_ < static_cast<int>(items_.size()) ? items_[static_cast<std::size_t>(focus_)].name : std::string();
        items_ = items;
        if (!focus_wish_.empty()) {
            const int i = merge_index_of(items_, focus_wish_);
            if (i >= 0) {
                keep = focus_wish_;
                focus_wish_.clear();
            }
        }
        const int i = merge_index_of(items_, keep);
        focus_ = i >= 0 ? i : std::max(0, std::min(focus_, static_cast<int>(items_.size()) - 1));
        layout_rows(true);
        if (i >= 0 && keep == items_[static_cast<std::size_t>(focus_)].name) scroll_into_view(focus_);
    }
    set_text(strip_text_, v.strip);
    if (v.can_merge != can_merge_ || changed) {
        can_merge_ = v.can_merge;
        /* D-81: Merge dimmed under two scenes (it takes the tap; the toast says why) */
        lv_obj_set_style_bg_color(btn_[1], lv_color_hex(can_merge_ ? col::kEditBlue : kDimButton), 0);
        lv_obj_set_style_text_color(btn_label_[1], lv_color_hex(can_merge_ ? col::kWhite : col::kEditDimText), 0);
    }
    toast_->set(notice);
}

void MergePage::focus_name(const std::string &name)
{
    const int i = merge_index_of(items_, name);
    if (i < 0) {
        focus_wish_ = name;
        return;
    }
    focus_ = i;
    zone_ = 0;
    paint_focus();
    scroll_into_view(i);
}

void MergePage::paint_focus()
{
    for (RowW &w : pool_)
        if (w.index >= 0) {
            lv_obj_set_style_bg_opa(w.row, w.index == focus_ ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(w.row, w.index == focus_ && zone_ == 0 ? geo_.ring : 0, 0);
        }
    for (int i = 0; i < 2; ++i) lv_obj_set_style_outline_width(btn_[i], zone_ == i + 1 ? geo_.ring : 0, 0);
}

void MergePage::move(int delta)
{
    if (zone_ == 0) {
        if (items_.empty()) return;
        focus_ = std::max(0, std::min(focus_ + delta, static_cast<int>(items_.size()) - 1));
        paint_focus();
        scroll_into_view(focus_);
    } else {
        zone_ = zone_ == 1 ? 2 : 1;
        paint_focus();
    }
}

void MergePage::tab(int dir)
{
    zone_ = (zone_ + (dir < 0 ? 2 : 1)) % 3;
    paint_focus();
    if (zone_ == 0) scroll_into_view(focus_);
}

void MergePage::press()
{
    if (zone_ == 1) {
        if (act_.cancel) act_.cancel();
    } else if (zone_ == 2) {
        if (act_.merge) act_.merge();
    } else if (focus_ >= 0 && focus_ < static_cast<int>(items_.size())) {
        if (act_.toggle) act_.toggle(items_[static_cast<std::size_t>(focus_)].name);
    }
}

void MergePage::scroll_into_view(int index)
{
    const int y = index * geo_.row_h, top = static_cast<int>(lv_obj_get_scroll_y(list_));
    if (y < top) lv_obj_scroll_to_y(list_, y, LV_ANIM_OFF);
    else if (y + geo_.row_h > top + geo_.list.h) lv_obj_scroll_to_y(list_, y + geo_.row_h - geo_.list.h, LV_ANIM_OFF);
    layout_rows(false);
}

void MergePage::scroll_cb(lv_event_t *e)
{
    static_cast<MergePage *>(lv_event_get_user_data(e))->layout_rows(false);
}

void MergePage::row_cb(lv_event_t *e)
{
    auto *self = static_cast<MergePage *>(lv_event_get_user_data(e));
    const int index = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    if (index < 0 || index >= static_cast<int>(self->items_.size())) return;
    /* one tap picks or drops (O10); the focus follows the finger */
    self->focus_ = index;
    self->zone_ = 0;
    self->paint_focus();
    const std::string name = self->items_[static_cast<std::size_t>(index)].name;
    if (self->act_.toggle) self->act_.toggle(name);
}

void MergePage::button_cb(lv_event_t *e)
{
    auto *self = static_cast<MergePage *>(lv_event_get_user_data(e));
    const int i = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    if (i == 0) {
        if (self->act_.cancel) self->act_.cancel();
    } else if (self->act_.merge) {
        self->act_.merge();
    }
}

} // namespace ui
} // namespace vhs
