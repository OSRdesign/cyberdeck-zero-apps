/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the Format page (see format_page.hpp).
 */
#include "format_page.hpp"

#include "theme.hpp"

#include "cp0_ui_list.h"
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

int text_w(const char *t, int px)
{
    lv_point_t sz{0, 0};
    lv_text_get_size(&sz, t, cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

/* the largest size from px down to min_px at which `t` fits `room` (min_px when none does: the label is cut with dots then) */
int fit_px(const std::string &t, int px, int room, int min_px)
{
    int p = px;
    while (p > min_px && text_w(t.c_str(), p) + 2 > room) --p;
    return p;
}

std::uint32_t badge_color(Badge b)
{
    switch (b) {
    case Badge::Ok: return col::kOk;
    case Badge::Borderline: return col::kWarn;
    case Badge::TooSlow: return col::kHot;
    case Badge::Unknown: break;
    }
    return col::kMuted;
}

} // namespace

FormatPage::FormatPage(lv_obj_t *root, const FormatLayout &geo, std::function<void(int)> choose)
    : geo_(geo), choose_(std::move(choose))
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
    list_ = lv_obj_create(root_);
    plain(list_);
    lv_obj_add_flag(list_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list_, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list_, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_pos(list_, geo_.list.x, geo_.list.y);
    lv_obj_set_size(list_, geo_.list.w, geo_.list.h);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

FormatPage::~FormatPage() = default;

void FormatPage::show(bool on)
{
    shown_ = on;
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void FormatPage::clear()
{
    for (RowW &r : w_)
        if (r.row && lv_obj_is_valid(r.row)) lv_obj_delete(r.row);
    w_.clear();
}

void FormatPage::set_rows(const std::vector<FormatRow> &rows)
{
    clear();
    rows_ = rows;
    selected_ = 0;
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].current) selected_ = static_cast<int>(i);
    /* a panel too narrow for the grey line and the warning to sit beside the badge (320x480): the badge goes to the name's line
     * and the lines under it run to the dot's slot, on every row of the page */
    bool compact = false;
    {
        cp0_ui_list_layout_t l0;
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &l0);
        const int slot0 = cp0_ui_list_trail_w(&l0, CP0_UI_LIST_AFFORDANCE_ACTION);
        const int x00 = geo_.pad_l + geo_.radio_d + geo_.gap;
        for (const FormatRow &f : rows_) {
            const int avail0 = geo_.list.w - geo_.pad_r - slot0 - (slot0 > 0 ? geo_.gap / 2 : 0) - text_w(badge_name(f.badge), geo_.badge_px) -
                               geo_.gap - x00;
            if (text_w(f.detail.c_str(), geo_.detail_px) > avail0 || (!f.warn.empty() && text_w(f.warn.c_str(), geo_.warn_px) > avail0))
                compact = true;
        }
    }
    int y = 0;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const FormatRow &f = rows_[i];
        RowW r;
        const bool warn = !f.warn.empty();
        r.y = y;
        r.h = warn ? geo_.row_h_warn : geo_.row_h;
        y += r.h;
        const bool dim = !f.selectable;
        r.row = lv_obj_create(list_);
        plain(r.row);
        lv_obj_add_flag(r.row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(r.row, LV_OBJ_FLAG_EVENT_BUBBLE); /* a drag scrolls the list */
        lv_obj_set_pos(r.row, 0, r.y);
        lv_obj_set_size(r.row, geo_.list.w, r.h);
        lv_obj_set_style_bg_color(r.row, lv_color_hex(col::kBand), 0);
        lv_obj_set_style_bg_opa(r.row, LV_OPA_TRANSP, 0);
        lv_obj_set_user_data(r.row, reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
        lv_obj_add_event_cb(r.row, row_cb, LV_EVENT_CLICKED, this);

        const int lines = geo_.name_line + geo_.detail_line + (warn ? geo_.warn_line : 0);
        const int vpad = std::max(0, (r.h - lines) / 2);
        const int x0 = geo_.pad_l + geo_.radio_d + geo_.gap;

        /* the radio circle: a gold ring with a gold dot for the format in use, grey for a choice, a dim one for a row that
         * cannot be chosen (the canvas draws it dashed) */
        r.ring = lv_obj_create(r.row);
        plain(r.ring);
        lv_obj_set_size(r.ring, geo_.radio_d, geo_.radio_d);
        lv_obj_set_pos(r.ring, geo_.pad_l, (r.h - geo_.radio_d) / 2);
        lv_obj_set_style_radius(r.ring, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(r.ring, LV_OPA_TRANSP, 0);
        lv_obj_set_style_border_width(r.ring, geo_.radio_ring, 0);
        lv_obj_set_style_border_color(r.ring, lv_color_hex(f.current ? col::kGold : col::kRadio), 0);
        lv_obj_set_style_border_opa(r.ring, dim ? LV_OPA_40 : LV_OPA_COVER, 0);
        r.dot = lv_obj_create(r.ring);
        plain(r.dot);
        const int dd = std::max(2, geo_.radio_d * 55 / 100); /* the canvas: a 12 px dot in a 22 px circle */
        lv_obj_set_size(r.dot, dd, dd);
        lv_obj_set_style_radius(r.dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(r.dot, lv_color_hex(col::kGold), 0);
        lv_obj_set_style_bg_opa(r.dot, f.current ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_center(r.dot);

        /* the toolkit's white action dot of a row that does something (D-45, owner 2026-12-02), in the slot at the right edge
         * (the helpers of cp0_ui_list size it and its slot); a Too slow row does nothing and has none */
        cp0_ui_list_layout_t lay;
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
        const cp0_ui_list_affordance_t aff = CP0_UI_LIST_AFFORDANCE_ACTION;
        const int slot = cp0_ui_list_trail_w(&lay, aff);
        const int dot_d = std::max(4, cp0_ui_list_dot_px(&lay));
        if (f.selectable) {
            r.act = lv_obj_create(r.row);
            plain(r.act);
            lv_obj_set_size(r.act, dot_d, dot_d);
            lv_obj_set_pos(r.act, geo_.list.w - geo_.pad_r - slot + std::max(0, (slot - dot_d) / 2), (r.h - dot_d) / 2);
            lv_obj_set_style_radius(r.act, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(r.act, lv_color_hex(cp0_ui_list_dot_rgb(aff)), 0);
            lv_obj_set_style_bg_opa(r.act, LV_OPA_COVER, 0);
        }
        const int right_edge = geo_.list.w - geo_.pad_r - slot;

        /* the badge, right-aligned before the slot */
        r.badge = label(r.row, geo_.badge_px, badge_color(f.badge));
        lv_label_set_text(r.badge, badge_name(f.badge));
        const int bw = text_w(badge_name(f.badge), geo_.badge_px);
        const int bx = right_edge - (slot > 0 ? geo_.gap / 2 : 0) - bw;
        lv_obj_set_size(r.badge, bw + 2, geo_.badge_px * 5 / 4);
        lv_label_set_long_mode(r.badge, LV_LABEL_LONG_MODE_CLIP);
        const int line_b = geo_.badge_px * 5 / 4;
        lv_obj_set_pos(r.badge, bx, compact ? vpad + (geo_.name_line - line_b) / 2 : (r.h - line_b) / 2);

        /* the name with its size, then the Default mark (the name is cut with dots when both would not fit) */
        const int avail = std::max(8, bx - geo_.gap - x0);
        const std::string name = f.name + " " + f.size_text;
        const int mark_w = f.is_default ? text_w(kDefaultMark, geo_.mark_px) + 2 * geo_.mark_pad + 2 * geo_.mark_border : 0;
        /* compact page: the name has the line's room to itself, the Default mark follows the grey line instead */
        const int name_room = std::max(8, avail - (mark_w && !compact ? mark_w + geo_.mark_gap : 0));
        /* a long name on a narrow, dense panel is made smaller (down to 3/4 of its size, never under 12 px) before it is cut */
        const int npx = fit_px(name, geo_.name_px, name_room, std::max(12, geo_.name_px * 3 / 4));
        r.name = label(r.row, npx, col::kWhite);
        lv_label_set_text(r.name, name.c_str());
        const int nw = std::min(text_w(name.c_str(), npx) + 2, name_room);
        lv_obj_set_size(r.name, nw, geo_.name_line);
        lv_label_set_long_mode(r.name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(r.name, x0, vpad);
        if (dim) lv_obj_set_style_text_opa(r.name, LV_OPA_50, 0);
        if (f.is_default) {
            r.mark = lv_obj_create(r.row);
            plain(r.mark);
            lv_obj_set_size(r.mark, mark_w, geo_.mark_h);
            lv_obj_set_pos(r.mark, x0 + nw + geo_.mark_gap, vpad + (geo_.name_line - geo_.mark_h) / 2);
            lv_obj_set_style_radius(r.mark, geo_.mark_h / 2, 0);
            lv_obj_set_style_bg_opa(r.mark, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(r.mark, geo_.mark_border, 0);
            lv_obj_set_style_border_color(r.mark, lv_color_hex(col::kGold), 0);
            r.mark_text = label(r.mark, geo_.mark_px, col::kGold);
            lv_label_set_text(r.mark_text, kDefaultMark);
            lv_obj_center(r.mark_text);
        }

        /* the grey line (and the amber warning under it) */
        const int avail2 = compact ? std::max(8, right_edge - x0) : avail;
        const int dpx = fit_px(f.detail, geo_.detail_px, compact && mark_w ? avail2 - mark_w - geo_.mark_gap : avail2, std::max(12, geo_.detail_px * 3 / 4));
        r.detail = label(r.row, dpx, col::kMuted);
        lv_label_set_text(r.detail, f.detail.c_str());
        const int dw = text_w(f.detail.c_str(), dpx) + 2;
        lv_obj_set_size(r.detail, compact && mark_w ? dw : avail2, geo_.detail_line);
        if (r.mark && compact) lv_obj_set_pos(r.mark, x0 + dw + geo_.mark_gap, vpad + geo_.name_line + (geo_.detail_line - geo_.mark_h) / 2);
        lv_label_set_long_mode(r.detail, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(r.detail, x0, vpad + geo_.name_line);
        if (dim) lv_obj_set_style_text_opa(r.detail, LV_OPA_50, 0);
        if (warn) {
            r.warn = label(r.row, fit_px(f.warn, geo_.warn_px, avail2, std::max(12, geo_.warn_px * 3 / 4)), col::kWarn);
            lv_label_set_text(r.warn, f.warn.c_str());
            lv_obj_set_size(r.warn, avail2, geo_.warn_line);
            lv_label_set_long_mode(r.warn, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_pos(r.warn, x0, vpad + geo_.name_line + geo_.detail_line);
        }
        r.rule = lv_obj_create(r.row);
        plain(r.rule);
        lv_obj_set_size(r.rule, geo_.list.w, geo_.divider);
        lv_obj_set_pos(r.rule, 0, r.h - geo_.divider);
        lv_obj_set_style_bg_color(r.rule, lv_color_hex(col::kDivider), 0);
        lv_obj_set_style_bg_opa(r.rule, LV_OPA_COVER, 0);
        w_.push_back(r);
    }
    lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
    select(selected_);
}

void FormatPage::select(int index)
{
    if (rows_.empty()) return;
    selected_ = std::max(0, std::min(index, static_cast<int>(rows_.size()) - 1));
    for (std::size_t i = 0; i < w_.size(); ++i)
        lv_obj_set_style_bg_opa(w_[i].row, static_cast<int>(i) == selected_ ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    scroll_into_view(selected_);
}

void FormatPage::move(int delta)
{
    select(selected_ + delta);
}

void FormatPage::scroll_into_view(int index)
{
    if (index < 0 || index >= static_cast<int>(w_.size())) return;
    const RowW &r = w_[static_cast<std::size_t>(index)];
    const int top = static_cast<int>(lv_obj_get_scroll_y(list_));
    if (r.y < top) lv_obj_scroll_to_y(list_, r.y, LV_ANIM_OFF);
    else if (r.y + r.h > top + geo_.list.h) lv_obj_scroll_to_y(list_, r.y + r.h - geo_.list.h, LV_ANIM_OFF);
}

bool FormatPage::choose_selected()
{
    if (selected_ < 0 || selected_ >= static_cast<int>(rows_.size())) return false;
    if (!rows_[static_cast<std::size_t>(selected_)].selectable) return false; /* Too slow: not for recording */
    if (choose_) choose_(selected_);
    return true;
}

void FormatPage::row_cb(lv_event_t *e)
{
    auto *self = static_cast<FormatPage *>(lv_event_get_user_data(e));
    lv_obj_t *row = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    const int index = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(row)));
    self->select(index); /* one tap sets the format and goes back (owner, 2026-12-02); a Too slow row only takes the highlight */
    self->choose_selected();
}

} // namespace ui
} // namespace vhs
