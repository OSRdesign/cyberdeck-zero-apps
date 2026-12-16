/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the Format page (see format_page.hpp).
 */
#include "format_page.hpp"

#include "list_text.hpp"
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
    return text_width_px(t, px);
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
    view_h_ = geo_.list.h;
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void FormatPage::set_head(const std::string &head, const std::vector<std::string> &footer)
{
    if (head_ && lv_obj_is_valid(head_)) lv_obj_delete(head_);
    head_ = nullptr;
    for (lv_obj_t *l : footer_)
        if (l && lv_obj_is_valid(l)) lv_obj_delete(l);
    footer_.clear();
    if (footer_rule_ && lv_obj_is_valid(footer_rule_)) lv_obj_delete(footer_rule_);
    footer_rule_ = nullptr;
    int top = 0, bottom = 0;
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
    const int pad = std::max(geo_.pad_l / 2, lay.inset);
    if (!head.empty()) { /* the list pages' section head (rows_page.cpp) */
        top = lay.section_h;
        std::string up = head;
        for (char &c : up)
            if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        head_ = label(root_, geo_.txt.section_px, col::kMuted);
        lv_obj_set_style_text_letter_space(head_, std::max(1, geo_.txt.section_px / 10), 0);
        lv_label_set_text(head_, up.c_str());
        lv_obj_set_width(head_, geo_.list.w - 2 * pad);
        lv_label_set_long_mode(head_, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(head_, geo_.list.x + pad, geo_.list.y + std::max(0, top - line_of(geo_.txt.section_px) - 2));
    }
    if (!footer.empty()) { /* the list pages' note (RowsPage::set_footer): the value size, smaller only to keep each line one line */
        int px = geo_.txt.value_px;
        for (; px > geo_.txt.detail_floor(); --px) {
            bool fits = true;
            for (const std::string &l : footer) fits = fits && text_w(l.c_str(), px) + 2 * geo_.gap <= geo_.list.w;
            if (fits) break;
        }
        std::vector<int> hs;
        int total = 0;
        for (const std::string &l : footer) {
            int n = text_w(l.c_str(), px) + 2 * geo_.gap > geo_.list.w ? 2 : 1;
            if (n > 1) { /* the lines it needs */
                lv_point_t sz{0, 0};
                lv_text_get_size(&sz, l.c_str(), cp0_ui_font_px(px), 0, 0, geo_.list.w - 2 * geo_.gap, LV_TEXT_FLAG_NONE);
                n = std::max(n, static_cast<int>((sz.y + line_of(px) / 2) / std::max(1, line_of(px))));
            }
            hs.push_back(n * line_of(px));
            total += n * line_of(px);
        }
        bottom = total + std::max(4, geo_.gap);
        int y = geo_.list.y + geo_.list.h - bottom + std::max(2, geo_.gap / 2);
        for (std::size_t i = 0; i < footer.size(); ++i) {
            lv_obj_t *l = label(root_, px, col::kMuted);
            lv_label_set_text(l, footer[i].c_str());
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_size(l, geo_.list.w - 2 * geo_.gap, hs[i]);
            lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_pos(l, geo_.list.x + geo_.gap, y);
            y += hs[i];
            footer_.push_back(l);
        }
        footer_rule_ = lv_obj_create(root_);
        plain(footer_rule_);
        lv_obj_set_style_bg_color(footer_rule_, lv_color_hex(col::kDivider), 0);
        lv_obj_set_style_bg_opa(footer_rule_, LV_OPA_COVER, 0);
        lv_obj_set_pos(footer_rule_, geo_.list.x, geo_.list.y + geo_.list.h - bottom);
        lv_obj_set_size(footer_rule_, geo_.list.w, geo_.divider);
    }
    view_h_ = std::max(1, geo_.list.h - top - bottom);
    lv_obj_set_pos(list_, geo_.list.x, geo_.list.y + top);
    lv_obj_set_size(list_, geo_.list.w, view_h_);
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
            const int avail0 = geo_.list.w - geo_.pad_r - slot0 - (slot0 > 0 ? geo_.gap / 2 : 0) - text_w(badge_name(f.badge), geo_.txt.badge_px()) -
                               geo_.gap - x00;
            if (text_w(f.detail.c_str(), geo_.txt.value_px) > avail0 || (!f.warn.empty() && text_w(f.warn.c_str(), geo_.txt.value_px) > avail0))
                compact = true;
        }
    }
    /* the toolkit's white action dot of a row that does something (D-45, owner 2026-12-02), in the slot at the right edge
     * (the helpers of cp0_ui_list size it and its slot); a Too slow row does nothing and has none */
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
    const cp0_ui_list_affordance_t aff = CP0_UI_LIST_AFFORDANCE_ACTION;
    const int slot = cp0_ui_list_trail_w(&lay, aff);
    const int dot_d = std::max(4, cp0_ui_list_dot_px(&lay));
    const int right_edge = geo_.list.w - geo_.pad_r - slot;
    const int x0 = geo_.pad_l + geo_.radio_d + geo_.gap;
    const int badge_px = geo_.txt.badge_px(); /* the value size, CAPTION at least */
    const int line_b = line_of(badge_px);
    int y = 0;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const FormatRow &f = rows_[i];
        RowW r;
        const bool warn = !f.warn.empty();
        const bool dim = !f.selectable;

        /* the badge, right-aligned before the slot; the name with its size, then the Default mark: the name is made smaller only when it
         * does not fit (the shared fit, down to the value size); the mark goes under it, after the grey line, when both do not fit; a name
         * that does not fit alone wraps onto two or three lines (the row grows) rather than being cut with dots */
        const int bw = text_w(badge_name(f.badge), badge_px);
        const int bx = right_edge - (slot > 0 ? geo_.gap / 2 : 0) - bw;
        const int avail = std::max(8, bx - geo_.gap - x0);
        const std::string name = f.name + " " + f.size_text;
        const int mark_w = f.is_default ? text_w(kDefaultMark, badge_px) + 2 * geo_.mark_pad + 2 * geo_.mark_border : 0;
        const int mark_space = mark_w ? mark_w + geo_.mark_gap : 0;
        /* compact page: the name has the line's room to itself, the Default mark follows the grey line instead */
        const NameFit nf = fit_name(name, geo_.txt, std::max(8, avail - mark_space), avail, mark_w != 0 && !compact);
        const bool mark_below = mark_w != 0 && (compact || nf.mark_below);
        const int npx = nf.px;
        const int name_h = std::max(geo_.name_line, nf.lines * line_of(npx));
        /* the grey line and the amber warning: the value size, made smaller only to fit (down to CAPTION), else wrapped; a mark that has
         * no room beside a wrapped grey line takes a line of its own */
        const int avail2 = compact ? std::max(8, right_edge - x0) : avail;
        /* the mark follows the grey line only when that keeps the grey line at the value size on one line; else it has a line of its own */
        WrapFit df = fit_wrap(f.detail, geo_.txt.value_px, geo_.txt.detail_floor(), std::max(8, mark_below ? avail2 - mark_space : avail2));
        const bool mark_own_line = mark_below && (df.lines > 1 || df.px < geo_.txt.value_px);
        const int droom = std::max(8, mark_below && !mark_own_line ? avail2 - mark_space : avail2);
        if (mark_own_line) df = fit_wrap(f.detail, geo_.txt.value_px, geo_.txt.detail_floor(), droom);
        const WrapFit wf = warn ? fit_wrap(f.warn, geo_.txt.value_px, geo_.txt.detail_floor(), avail2) : WrapFit();
        const int detail_h = std::max(geo_.detail_line, df.lines * line_of(df.px));
        const int warn_h = warn ? std::max(geo_.warn_line, wf.lines * line_of(wf.px)) : 0;
        const int mark_extra = mark_own_line ? geo_.mark_h + 2 : 0;
        r.y = y;
        r.h = (warn ? geo_.row_h_warn : geo_.row_h) + (name_h - geo_.name_line) + (detail_h - geo_.detail_line) +
              (warn ? warn_h - geo_.warn_line : 0) + mark_extra;
        y += r.h;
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

        const int lines = name_h + detail_h + mark_extra + warn_h;
        const int vpad = std::max(0, (r.h - lines) / 2);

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

        if (f.selectable) {
            r.act = lv_obj_create(r.row);
            plain(r.act);
            lv_obj_set_size(r.act, dot_d, dot_d);
            lv_obj_set_pos(r.act, geo_.list.w - geo_.pad_r - slot + std::max(0, (slot - dot_d) / 2), (r.h - dot_d) / 2);
            lv_obj_set_style_radius(r.act, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(r.act, lv_color_hex(cp0_ui_list_dot_rgb(aff)), 0);
            lv_obj_set_style_bg_opa(r.act, LV_OPA_COVER, 0);
        }

        r.badge = label(r.row, badge_px, badge_color(f.badge));
        lv_label_set_text(r.badge, badge_name(f.badge));
        lv_obj_set_size(r.badge, bw + 2, line_b);
        lv_label_set_long_mode(r.badge, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_pos(r.badge, bx, compact ? vpad + (geo_.name_line - line_b) / 2 : (r.h - line_b) / 2);

        r.name = label(r.row, npx, col::kWhite);
        lv_label_set_text(r.name, (nf.lines > 1 && !nf.wrapped.empty() ? nf.wrapped : name).c_str());
        const int name_room = std::max(8, avail - (mark_w && !mark_below ? mark_space : 0));
        const int nw = nf.lines > 1 ? name_room : std::min(text_w(name.c_str(), npx) + 2, name_room);
        lv_obj_set_size(r.name, nw, name_h);
        lv_label_set_long_mode(r.name, nf.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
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
            r.mark_text = label(r.mark, badge_px, col::kGold);
            lv_label_set_text(r.mark_text, kDefaultMark);
            lv_obj_center(r.mark_text);
        }

        /* the grey line (and the amber warning under it) */
        r.detail = label(r.row, df.px, col::kMuted);
        lv_label_set_text(r.detail, (df.lines > 1 && !df.wrapped.empty() ? df.wrapped : f.detail).c_str());
        const int dw = df.lines > 1 ? droom : std::min(text_w(f.detail.c_str(), df.px) + 2, droom);
        lv_obj_set_size(r.detail, mark_below && !mark_own_line ? dw : droom, detail_h);
        lv_label_set_long_mode(r.detail, df.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(r.detail, x0, vpad + name_h);
        if (r.mark && mark_below) {
            if (mark_own_line) lv_obj_set_pos(r.mark, x0, vpad + name_h + detail_h + 1);
            else lv_obj_set_pos(r.mark, x0 + dw + geo_.mark_gap, vpad + name_h + (geo_.detail_line - geo_.mark_h) / 2);
        }
        if (dim) lv_obj_set_style_text_opa(r.detail, LV_OPA_50, 0);
        if (warn) {
            r.warn = label(r.row, wf.px, col::kWarn);
            lv_label_set_text(r.warn, (wf.lines > 1 && !wf.wrapped.empty() ? wf.wrapped : f.warn).c_str());
            lv_obj_set_size(r.warn, avail2, warn_h);
            lv_label_set_long_mode(r.warn, wf.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_pos(r.warn, x0, vpad + name_h + detail_h + mark_extra);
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
    else if (r.y + r.h > top + view_h_) lv_obj_scroll_to_y(list_, r.y + r.h - view_h_, LV_ANIM_OFF);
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
