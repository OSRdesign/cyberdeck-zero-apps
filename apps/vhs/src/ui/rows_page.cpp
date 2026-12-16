/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the shared list page (see rows_page.hpp).
 */
#include "rows_page.hpp"

#include "list_text.hpp"
#include "net_glyphs.hpp"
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

int text_w(const std::string &t, int px)
{
    return text_width_px(t, px);
}

int line_h(int px)
{
    return line_of(px);
}

std::string upper(std::string s)
{
    for (char &c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

void dim_children(lv_obj_t *row)
{
    const std::uint32_t n = lv_obj_get_child_count(row);
    for (std::uint32_t i = 0; i < n; ++i) lv_obj_set_style_opa(lv_obj_get_child(row, static_cast<int32_t>(i)), 115, 0); /* 45 % */
}

} // namespace

RowsPage::RowsPage(lv_obj_t *root, const FormatLayout &geo, std::function<void(const std::string &)> act)
    : geo_(geo), act_(std::move(act))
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
    footer_rule_ = lv_obj_create(root_);
    plain(footer_rule_);
    lv_obj_set_style_bg_color(footer_rule_, lv_color_hex(col::kDivider), 0);
    lv_obj_set_style_bg_opa(footer_rule_, LV_OPA_COVER, 0);
    lv_obj_add_flag(footer_rule_, LV_OBJ_FLAG_HIDDEN);
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
    one_h_ = std::max(geo_.row_min, lay.row_h);
    sec_h_ = lay.section_h;
    label_px_ = geo_.txt.text_px; /* the app's one list text (list_text.hpp), the toolkit's comfortable sizes */
    value_px_ = geo_.txt.value_px;
    section_px_ = geo_.txt.section_px;
    two_h_ = std::max(geo_.row_h, geo_.name_line + geo_.detail_line + 2 * std::max(2, static_cast<int>(7 * geo_.u)));
    header_ = Rect{geo_.list.x, geo_.list.y, geo_.list.w, 0};
    lv_obj_set_pos(list_, geo_.list.x, geo_.list.y);
    lv_obj_set_size(list_, geo_.list.w, geo_.list.h);
    toast_ = std::make_unique<Toast>(root_, geo_.toast, geo_.toast_px, nullptr);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

RowsPage::~RowsPage()
{
    lv_async_call_cancel(async_cb, this);
    lv_async_call_cancel(step_async_cb, this);
    lv_async_call_cancel(open_async_cb, this);
}

void RowsPage::set_scrollbar_at_rest(bool on)
{
    /* LV_SCROLLBAR_MODE_AUTO and the toolkit's list scrollbar (width, inset, colour): the bar shows whenever the rows do not fit,
     * as on the other apps' long lists (RSS Reader, Net Toolbox) */
    lv_obj_set_scrollbar_mode(list_, on ? LV_SCROLLBAR_MODE_AUTO : LV_SCROLLBAR_MODE_ACTIVE);
    if (!on) return;
    cp0_ui_list_layout_t sl;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, 0, 0, 100, 100, &sl);
    lv_obj_set_style_width(list_, sl.scrollbar_w, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(list_, sl.scrollbar_pad, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_top(list_, sl.scrollbar_pad, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_bottom(list_, sl.scrollbar_pad, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(list_, lv_color_hex(CP0_UI_LIST_SCROLLBAR_RGB), LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(list_, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(list_, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
}

void RowsPage::show(bool on)
{
    shown_ = on;
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void RowsPage::clear()
{
    step_ids_.clear();
    for (RowW &r : w_)
        if (r.row && lv_obj_is_valid(r.row)) lv_obj_delete(r.row);
    w_.clear();
}

void RowsPage::set_notice(const Notice &n)
{
    if (!toast_) return;
    const bool was = toast_->shown();
    const bool now = toast_->set(n);
    if (was == now || !list_) return;
    const int base = std::max(1, geo_.list.h - header_.h - footer_h_);
    int h = base;
    if (now) h = std::max(1, std::min(base, geo_.toast.y - std::max(2, geo_.gap / 2) - (geo_.list.y + header_.h)));
    lv_obj_set_height(list_, h);
    if (now && selected_ >= 0 && selected_ < static_cast<int>(w_.size()) && w_[static_cast<std::size_t>(selected_)].row)
        lv_obj_scroll_to_view(w_[static_cast<std::size_t>(selected_)].row, LV_ANIM_OFF);
}

void RowsPage::set_footer(const std::vector<std::string> &lines)
{
    footer_lines_ = lines;
    for (lv_obj_t *l : footer_)
        if (l && lv_obj_is_valid(l)) lv_obj_delete(l);
    footer_.clear();
    if (lines.empty()) {
        footer_h_ = 0;
        lv_obj_add_flag(footer_rule_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    /* the note's size: the value size, made smaller only so that each line is one line (down to CAPTION), else the lines wrap */
    int px = geo_.txt.value_px;
    for (; px > geo_.txt.detail_floor(); --px) {
        bool fits = true;
        for (const std::string &l : lines) fits = fits && text_w(l, px) + 2 * geo_.gap <= geo_.list.w;
        if (fits) break;
    }
    int total = 0;
    std::vector<int> hs;
    for (const std::string &l : lines) {
        int n = text_w(l, px) + 2 * geo_.gap > geo_.list.w ? 2 : 1;
        if (n > 1) { /* 0.9.0: a long note (the Camera page's, on a narrow screen) takes the lines it needs */
            lv_point_t sz{0, 0};
            lv_text_get_size(&sz, l.c_str(), cp0_ui_font_px(px), 0, 0, geo_.list.w - 2 * geo_.gap, LV_TEXT_FLAG_NONE);
            n = std::max(n, static_cast<int>((sz.y + line_h(px) / 2) / std::max(1, line_h(px))));
        }
        hs.push_back(n * line_h(px));
        total += n * line_h(px);
    }
    footer_h_ = total + std::max(4, geo_.gap);
    int y = geo_.list.y + geo_.list.h - footer_h_ + std::max(2, geo_.gap / 2);
    for (std::size_t i = 0; i < lines.size(); ++i) {
        lv_obj_t *l = label(root_, px, col::kMuted);
        lv_label_set_text(l, lines[i].c_str());
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_width(l, geo_.list.w - 2 * geo_.gap);
        lv_obj_set_height(l, hs[i]);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(l, geo_.list.x + geo_.gap, y);
        y += hs[i];
        footer_.push_back(l);
    }
    lv_obj_set_pos(footer_rule_, geo_.list.x, geo_.list.y + geo_.list.h - footer_h_);
    lv_obj_set_size(footer_rule_, geo_.list.w, geo_.divider);
    lv_obj_remove_flag(footer_rule_, LV_OBJ_FLAG_HIDDEN);
}

int RowsPage::next_actable(int from, int dir) const
{
    const int n = static_cast<int>(rows_.size());
    for (int i = from; i >= 0 && i < n; i += dir)
        if (rows_[static_cast<std::size_t>(i)].kind != PageRow::Section && rows_[static_cast<std::size_t>(i)].kind != PageRow::Note) return i;
    return -1;
}

void RowsPage::set_rows(const std::vector<PageRow> &rows, int header_h)
{
    clear();
    rows_ = rows;
    header_ = Rect{geo_.list.x, geo_.list.y, geo_.list.w, header_h};
    lv_obj_set_pos(list_, geo_.list.x, geo_.list.y + header_h);
    lv_obj_set_size(list_, geo_.list.w, std::max(1, geo_.list.h - header_h - footer_h_));
    selected_ = std::max(0, next_actable(0, 1));
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].chosen) selected_ = static_cast<int>(i);
    build();
    lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
    select_id(selected_ >= 0 && selected_ < static_cast<int>(rows_.size()) ? rows_[static_cast<std::size_t>(selected_)].id : std::string());
}

void RowsPage::build()
{
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
    const int list_w = geo_.list.w;
    const int pad = std::max(geo_.pad_l / 2, lay.inset);
    const int dot_d = std::max(4, cp0_ui_list_dot_px(&lay));
    int y = 0;
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        const PageRow &f = rows_[i];
        RowW r;
        r.y = y;
        /* a radio row: the trailing text, the room of the name, how the name is set (the shared fit; the Default mark under the name when both do not
         * fit; a name that does not fit alone wraps onto more lines and the row grows) */
        const int rx0 = geo_.pad_l + geo_.radio_d + geo_.gap;
        int radio_rx = list_w - pad, radio_avail = 0, radio_mark_w = 0, radio_vw = 0;
        int radio_vpx = geo_.txt.badge_px();
        bool radio_vcut = false;
        NameFit nf;
        bool mark_below = false;
        /* 0.9.0 (066 V8): a Radio row's chevron slot (the Item rows' column) and its Wi-Fi bars glyph after the value */
        const int open_slot = f.kind == PageRow::Radio && f.open
                                  ? std::max(cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_ACTION), cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_OPEN))
                                  : 0;
        const int bars_h = std::max(8, line_h(value_px_) * 70 / 100);
        const int bars_space = f.bars >= 0 && (f.kind == PageRow::Radio || f.kind == PageRow::Item) ? wifi_bars_w(bars_h) + std::max(4, geo_.gap * 6 / 10) : 0;
        const int radio_end = list_w - pad - open_slot - (f.kind == PageRow::Radio ? bars_space : 0); /* where the value ends */
        bool radio_vdrop = false;
        if (f.kind == PageRow::Radio) {
            radio_rx = radio_end - (open_slot || bars_space ? geo_.gap : 0);
            if (!f.value.empty()) {
                radio_vw = text_w(f.value, geo_.txt.badge_px());
                auto longest_word = [&](int px) {
                    int word = 0;
                    for (std::size_t w0 = 0; w0 < f.label.size();) {
                        std::size_t w1 = f.label.find(' ', w0);
                        if (w1 == std::string::npos) w1 = f.label.size();
                        word = std::max(word, text_w(f.label.substr(w0, w1 - w0), px));
                        w0 = w1 + 1;
                    }
                    return word;
                };
                /* V8 design QA: any radio row whose name has a word that would not fit beside the value even at the label floor (it
                 * would break inside the word and run out of the row: "Garden cam microphone" beside "16 kHz - Wi-Fi" at 480x480 and
                 * 320x480) lets the value give way as a network camera's state does */
                const bool word_over = !f.open && longest_word(geo_.txt.label_floor()) + 2 > radio_end - radio_vw - 2 - geo_.gap - rx0;
                if (f.open || word_over) { /* 0.9.0: a network camera's state ("Camera network") gives way to its name (half the room, and
                                            * its longest word whole): smaller, then cut */
                    const int room = radio_end - geo_.gap - rx0;
                    const int word = longest_word(geo_.txt.text_px);
                    const int cap = std::max(8, room - std::max(room / 2, std::min(word + 4, room - 24)));
                    if (radio_vw + 2 > cap) {
                        radio_vpx = fit_text_px(f.value, geo_.txt.badge_px(), geo_.txt.detail_floor(), cap);
                        radio_vw = std::min(text_w(f.value, radio_vpx), cap - 2);
                        radio_vcut = text_w(f.value, radio_vpx) + 2 > cap;
                    }
                }
                /* V8 design QA: a state that would be cut beside the Wi-Fi bars ("Wi..." at 320x480) is left out: the bars say it */
                radio_vdrop = radio_vcut && bars_space > 0;
                if (radio_vdrop) radio_vw = 0;
                radio_rx = radio_vdrop ? radio_end - geo_.gap : radio_end - radio_vw - 2 - geo_.gap;
            }
            radio_avail = std::max(8, radio_rx - rx0);
            radio_mark_w = f.is_default ? text_w("Default", geo_.txt.badge_px()) + 2 * geo_.mark_pad + 2 * geo_.mark_border : 0;
            const int space = radio_mark_w ? radio_mark_w + geo_.mark_gap : 0;
            nf = fit_name(f.label, geo_.txt, std::max(8, radio_avail - space), radio_avail, radio_mark_w != 0);
            mark_below = radio_mark_w != 0 && nf.mark_below;
        }
        const bool two_lines_row = f.kind == PageRow::Radio && (!f.detail.empty() || mark_below);
        const int extra_name = f.kind == PageRow::Radio ? std::max(0, nf.lines * line_h(nf.px) - geo_.name_line) : 0;
        /* the grey line: the value size, made smaller only to fit (down to CAPTION), else wrapped; a mark that has no room beside it
         * takes a line of its own */
        WrapFit df;
        int detail_room = 0, extra_detail = 0;
        bool mark_own_line = false;
        if (f.kind == PageRow::Radio && !f.detail.empty()) {
            detail_room = std::max(8, list_w - pad - rx0 - (mark_below ? radio_mark_w + geo_.mark_gap : 0));
            df = fit_wrap(f.detail, geo_.txt.value_px, geo_.txt.detail_floor(), detail_room);
            mark_own_line = mark_below && (df.lines > 1 || df.px < geo_.txt.value_px); /* the mark follows the grey line only if that keeps it whole at the value size */
            if (mark_own_line) {
                detail_room = std::max(8, list_w - pad - rx0);
                df = fit_wrap(f.detail, geo_.txt.value_px, geo_.txt.detail_floor(), detail_room);
            }
            extra_detail = std::max(0, df.lines * line_h(df.px) - geo_.detail_line);
        }
        const int mark_extra = mark_own_line ? geo_.mark_h + 2 : 0;
        const cp0_ui_list_affordance_t aff = f.kind == PageRow::Item && f.mark == PageRow::Dot ? CP0_UI_LIST_AFFORDANCE_ACTION
                                             : f.kind == PageRow::Item && f.mark == PageRow::Chevron ? CP0_UI_LIST_AFFORDANCE_OPEN
                                                                                                    : CP0_UI_LIST_AFFORDANCE_UNSPECIFIED;
        const int slot = (f.kind == PageRow::Item && f.mark == PageRow::None)
                             ? 0 /* a row with no mark keeps no slot (a greyed "Not applicable") */
                             : std::max(cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_ACTION), cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_OPEN));
        const int right_edge = list_w - pad - slot; /* where values end: one column for chevrons and dots */
        /* a Stepper row: the label, the value and the two buttons (TARGET high) on one line when the label whole at the row's label size
         * fits beside them; else the buttons go under the label (owner, 2026-12-04, "Stack buttons under label") and the row grows by their
         * height. One px for the row kind: the label is never made smaller for it. */
        const int step_side = one_h_;
        const int step_vw = f.kind == PageRow::Stepper ? std::max(text_w(f.value, value_px_), text_w("100 %", value_px_)) + std::max(8, geo_.gap) : 0;
        const int step_trail = pad + 2 * step_side + step_vw + lay.gap;
        const bool stacked = f.kind == PageRow::Stepper && text_w(f.label, label_px_) + 2 > std::max(8, list_w - pad - step_trail);
        const int stack_label_h = line_h(label_px_) + std::max(4, one_h_ / 6);
        /* an Item row whose label does not fit whole beside its value even at the value size (a shrunk label is the shared fit's first
         * answer) puts the value under the label, in the same grey (owner's 2026-12-04 "Stack buttons under label", the same idea).
         * The Camera controls list (set_cut_names) keeps the value whole on the label's line instead and cuts the name with dots (fix
         * round 1, 2026-12-13: a driver's name is cut, never the value; the value never wraps). */
        /* 0.9.0: an Item row's pill (after the value), its Wi-Fi bars (before the value), its lead glyph (the radio column) */
        const int tag_px = std::max(geo_.txt.detail_floor(), value_px_ * 3 / 4);
        const int tag_space = f.kind == PageRow::Item && !f.tag.empty() ? net_tag_w(f.tag, tag_px) + std::max(4, geo_.gap * 6 / 10) : 0;
        const int item_extra = f.kind == PageRow::Item ? tag_space + bars_space : 0;
        const int lead_x = f.kind == PageRow::Item && !f.lead.empty() ? rx0 : pad;
        bool item_stacked = false;
        if (!cut_names_ && f.kind == PageRow::Item && !f.value.empty()) {
            const int item_trail = pad + slot + item_extra + text_w(f.value, value_px_) + 2 + lay.gap;
            const int room = std::max(8, list_w - pad - item_trail);
            item_stacked = text_w(f.label, fit_text_px(f.label, label_px_, geo_.txt.label_floor(), room)) + 2 > room;
        }
        /* a Switch row's label (the app's own words: "Lock exposure and colour") that does not fit beside the switch even at the floor
         * wraps onto a second line and the row grows, as a radio row's name does; it is never cut (fix round 1, 2026-12-13) */
        WrapFit swf;
        const int sw_h = std::max(16, one_h_ * 48 / 100), sw_w = sw_h * 185 / 100;
        if (f.kind == PageRow::Switch) swf = fit_wrap(f.label, label_px_, geo_.txt.label_floor(), std::max(8, list_w - pad - (sw_w + pad)));
        /* 0.7.0: a Switch row's grey line under its label (the time-lapse's "Works from 30 s intervals." while the row is dimmed): the value
         * size, made smaller only to fit (down to CAPTION), else wrapped; the row grows to the two-line height at least */
        WrapFit sdf;
        lv_obj_t *sw_detail_label = nullptr; /* kept readable when the row is dimmed (below) */
        const bool sw_detail = f.kind == PageRow::Switch && !f.detail.empty();
        const int sw_label_h = f.kind == PageRow::Switch ? swf.lines * line_h(swf.px) : 0;
        int sw_detail_h = 0;
        if (sw_detail) {
            sdf = fit_wrap(f.detail, geo_.txt.value_px, geo_.txt.detail_floor(), std::max(8, list_w - pad - (sw_w + pad)));
            sw_detail_h = std::max(geo_.detail_line, sdf.lines * line_h(sdf.px));
        }
        const int sw_extra = sw_detail ? std::max(two_h_, sw_label_h + sw_detail_h + 2 * std::max(4, one_h_ / 6)) - one_h_
                             : f.kind == PageRow::Switch && swf.lines > 1 ? swf.lines * line_h(swf.px) + 2 * std::max(4, one_h_ / 6) - one_h_ : 0;
        const int stack_value_h = line_h(value_px_) + std::max(2, one_h_ / 12);
        /* 0.9.0: the network pages' own rows ("+ Add network camera", "Forget this camera"): a label that does not fit even at the floor
         * wraps and the row grows, as a switch row's does (never cut) */
        WrapFit iwf;
        const bool iwrap = f.kind == PageRow::Item && (!f.lead.empty() || f.danger) && f.value.empty() && f.tag.empty() && f.bars < 0;
        int iwrap_extra = 0;
        if (iwrap) {
            iwf = fit_wrap(f.label, label_px_, geo_.txt.label_floor(), std::max(8, right_edge - lay.gap - lead_x));
            if (iwf.lines > 1) iwrap_extra = std::max(0, iwf.lines * line_h(iwf.px) + 2 * std::max(4, one_h_ / 6) - one_h_);
        }
        /* 0.9.0: a Note: the label at the label size and the grey line under it, centred, wrapped */
        WrapFit ntf, ndf;
        int note_h = 0;
        if (f.kind == PageRow::Note) {
            ntf = fit_wrap(f.label, label_px_, geo_.txt.label_floor(), std::max(8, list_w - 2 * pad));
            if (!f.detail.empty()) ndf = fit_wrap(f.detail, value_px_, geo_.txt.detail_floor(), std::max(8, list_w - 2 * pad));
            note_h = ntf.lines * line_h(ntf.px) + (f.detail.empty() ? 0 : ndf.lines * line_h(ndf.px) + std::max(2, one_h_ / 10)) + 2 * std::max(8, one_h_ / 3);
        }
        r.h = f.kind == PageRow::Section ? sec_h_
              : f.kind == PageRow::Note
                  ? note_h
                  : (stacked ? stack_label_h + one_h_
                             : item_stacked ? stack_label_h + stack_value_h : (two_lines_row ? two_h_ : one_h_)) + extra_name + extra_detail + mark_extra +
                        std::max(0, sw_extra) + iwrap_extra;
        y += r.h;
        r.row = lv_obj_create(list_);
        plain(r.row);
        if (f.kind != PageRow::Section && f.kind != PageRow::Note) {
            lv_obj_add_flag(r.row, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_flag(r.row, LV_OBJ_FLAG_EVENT_BUBBLE); /* a drag scrolls the list */
            lv_obj_set_user_data(r.row, reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
            lv_obj_add_event_cb(r.row, row_cb, LV_EVENT_CLICKED, this);
        }
        lv_obj_set_pos(r.row, 0, r.y);
        lv_obj_set_size(r.row, list_w, r.h);
        lv_obj_set_style_bg_color(r.row, lv_color_hex(col::kBand), 0);
        lv_obj_set_style_bg_opa(r.row, LV_OPA_TRANSP, 0);

        if (f.kind == PageRow::Section) {
            lv_obj_t *t = label(r.row, section_px_, col::kMuted);
            lv_obj_set_style_text_letter_space(t, std::max(1, section_px_ / 10), 0);
            lv_label_set_text(t, upper(f.label).c_str());
            lv_obj_set_pos(t, pad, std::max(0, r.h - line_h(section_px_) - 2));
            w_.push_back(r);
            continue;
        }
        if (f.kind == PageRow::Note) { /* 0.9.0: centred, no rule, no highlight */
            const int vpad = std::max(8, one_h_ / 3);
            lv_obj_t *t = label(r.row, ntf.px, col::kWhite);
            lv_label_set_text(t, (ntf.lines > 1 && !ntf.wrapped.empty() ? ntf.wrapped : f.label).c_str());
            lv_obj_set_size(t, list_w - 2 * pad, ntf.lines * line_h(ntf.px));
            lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_set_pos(t, pad, vpad);
            if (!f.detail.empty()) {
                lv_obj_t *d = label(r.row, ndf.px, col::kMuted);
                lv_label_set_text(d, (ndf.lines > 1 && !ndf.wrapped.empty() ? ndf.wrapped : f.detail).c_str());
                lv_obj_set_size(d, list_w - 2 * pad, ndf.lines * line_h(ndf.px));
                lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_WRAP);
                lv_obj_set_style_text_align(d, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_pos(d, pad, vpad + ntf.lines * line_h(ntf.px) + std::max(2, one_h_ / 10));
            }
            w_.push_back(r);
            continue;
        }

        if (f.kind == PageRow::Radio) {
            const int x0 = rx0;
            lv_obj_t *ring = lv_obj_create(r.row);
            plain(ring);
            lv_obj_set_size(ring, geo_.radio_d, geo_.radio_d);
            lv_obj_set_pos(ring, geo_.pad_l, (r.h - geo_.radio_d) / 2);
            lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(ring, geo_.radio_ring, 0);
            lv_obj_set_style_border_color(ring, lv_color_hex(f.chosen ? col::kGold : col::kRadio), 0);
            lv_obj_t *dot = lv_obj_create(ring);
            plain(dot);
            const int dd = std::max(2, geo_.radio_d * 55 / 100);
            lv_obj_set_size(dot, dd, dd);
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(dot, lv_color_hex(col::kGold), 0);
            lv_obj_set_style_bg_opa(dot, f.chosen ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
            lv_obj_center(dot);
            const bool two = !f.detail.empty();
            const int name_h = std::max(geo_.name_line, nf.lines * line_h(nf.px));
            const int detail_h = two ? std::max(geo_.detail_line, df.lines * line_h(df.px)) : (mark_below ? geo_.detail_line : 0);
            const int lines = name_h + detail_h + mark_extra;
            const int vpad = std::max(0, (r.h - lines) / 2);
            if (!f.value.empty() && !radio_vdrop) { /* the trailing text ("16 kHz"), bold grey in the canvas */
                lv_obj_t *v = label(r.row, radio_vpx, col::kMuted);
                lv_label_set_text(v, f.value.c_str());
                lv_obj_set_size(v, radio_vw + 2, line_h(radio_vpx));
                lv_label_set_long_mode(v, radio_vcut ? LV_LABEL_LONG_MODE_DOTS : LV_LABEL_LONG_MODE_CLIP);
                /* on the name's line when there is a detail line: the detail then has the row's whole width (D-18) */
                lv_obj_set_pos(v, radio_end - radio_vw - 2,
                               two || mark_below ? vpad + (geo_.name_line - line_h(radio_vpx)) / 2 : (r.h - line_h(radio_vpx)) / 2);
            }
            if (bars_space) { /* 0.9.0: the Wi-Fi bars after the state ("Wi-Fi", owner's mockup screen 1) */
                lv_obj_t *g = make_wifi_bars(r.row, bars_h, f.bars, f.bars_hi);
                lv_obj_set_pos(g, radio_end + bars_space - wifi_bars_w(bars_h), (r.h - bars_h) / 2);
            }
            if (open_slot) { /* 0.9.0: the chevron, and its own touch area (TARGET wide at least): the camera's page */
                lv_obj_t *hit = lv_obj_create(r.row);
                plain(hit);
                lv_obj_add_flag(hit, LV_OBJ_FLAG_CLICKABLE);
                const int hw = std::min(list_w / 3, std::max(open_slot + pad, one_h_));
                lv_obj_set_pos(hit, list_w - hw, 0);
                lv_obj_set_size(hit, hw, r.h);
                lv_obj_set_user_data(hit, reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
                lv_obj_add_event_cb(hit, open_cb, LV_EVENT_CLICKED, this);
                const lv_font_t *cf = cp0_ui_font_px(cp0_ui_list_chevron_px(&lay));
                const char *ctext = CP0_UI_LIST_CHEVRON_TEXT;
                lv_font_glyph_dsc_t gd{};
                const int cline = lv_font_get_line_height(cf);
                if (!lv_font_get_glyph_dsc(cf, &gd, CP0_UI_LIST_CHEVRON_CODEPOINT, 0)) {
                    ctext = CP0_UI_LIST_CHEVRON_FALLBACK;
                    lv_font_get_glyph_dsc(cf, &gd, static_cast<std::uint32_t>(CP0_UI_LIST_CHEVRON_FALLBACK[0]), 0);
                }
                const int ink_top = (cline - cf->base_line) - gd.box_h - gd.ofs_y;
                lv_obj_t *c = label(r.row, cp0_ui_list_chevron_px(&lay), CP0_UI_LIST_CHEVRON_RGB);
                lv_label_set_text(c, ctext);
                const int cw = cp0_ui_list_chevron_w(&lay);
                lv_obj_set_size(c, cw, cline);
                lv_label_set_long_mode(c, LV_LABEL_LONG_MODE_CLIP);
                lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_RIGHT, 0);
                lv_obj_set_pos(c, list_w - pad - cw, cp0_ui_list_chevron_y(r.h, ink_top, gd.box_h));
            }
            const int mark_w = radio_mark_w;
            const int name_room = std::max(8, radio_avail - (mark_w && !mark_below ? mark_w + geo_.mark_gap : 0));
            lv_obj_t *n = label(r.row, nf.px, col::kWhite);
            lv_label_set_text(n, (nf.lines > 1 && !nf.wrapped.empty() ? nf.wrapped : f.label).c_str());
            const int nw = nf.lines > 1 ? name_room : std::min(text_w(f.label, nf.px) + 2, name_room);
            lv_obj_set_size(n, nw, name_h);
            lv_label_set_long_mode(n, nf.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_pos(n, x0, vpad);
            lv_obj_t *m = nullptr;
            if (mark_w) {
                m = lv_obj_create(r.row);
                plain(m);
                lv_obj_set_size(m, mark_w, geo_.mark_h);
                lv_obj_set_pos(m, x0 + nw + geo_.mark_gap, vpad + (geo_.name_line - geo_.mark_h) / 2);
                lv_obj_set_style_radius(m, geo_.mark_h / 2, 0);
                lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
                lv_obj_set_style_border_width(m, geo_.mark_border, 0);
                lv_obj_set_style_border_color(m, lv_color_hex(col::kGold), 0);
                lv_obj_t *mt = label(m, geo_.txt.badge_px(), col::kGold);
                lv_label_set_text(mt, "Default");
                lv_obj_center(mt);
            }
            int detail_w = 0;
            if (two) {
                /* the detail line (design QA D-18: "Bluetooth headset - speech qu...") */
                lv_obj_t *dl = label(r.row, df.px, col::kMuted);
                lv_label_set_text(dl, (df.lines > 1 && !df.wrapped.empty() ? df.wrapped : f.detail).c_str());
                detail_w = df.lines > 1 ? detail_room : std::min(text_w(f.detail, df.px) + 2, detail_room);
                lv_obj_set_size(dl, mark_below && !mark_own_line ? detail_w : detail_room, detail_h);
                lv_label_set_long_mode(dl, df.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_pos(dl, x0, vpad + name_h);
            }
            if (m && mark_below) {
                if (mark_own_line) lv_obj_set_pos(m, x0, vpad + name_h + detail_h + 1);
                else lv_obj_set_pos(m, x0 + detail_w + geo_.mark_gap, vpad + name_h + (geo_.detail_line - geo_.mark_h) / 2);
            }
        } else {
            /* Item, Switch and Stepper: label left, value / switch / mark / buttons at the right */
            int trail = 0;
            if (f.kind == PageRow::Stepper) {
                const int side = step_side;
                const int vw = step_vw;
                const int bh = stacked ? one_h_ : r.h; /* the buttons' height: the row's, or the second line's */
                const int by = stacked ? r.h - one_h_ : 0;
                for (int plus = 0; plus < 2; ++plus) {
                    lv_obj_t *b = lv_obj_create(r.row);
                    plain(b);
                    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
                    const int bx = plus ? list_w - pad - side + std::max(0, pad / 2) : list_w - pad - side - vw - side + std::max(0, pad / 2);
                    const int inset = std::max(3, side / 12);
                    lv_obj_set_pos(b, bx, by);
                    lv_obj_set_size(b, side, bh);
                    lv_obj_t *face = lv_obj_create(b);
                    plain(face);
                    lv_obj_set_pos(face, inset, inset);
                    lv_obj_set_size(face, side - 2 * inset, bh - geo_.divider - 2 * inset);
                    lv_obj_set_style_radius(face, std::max(4, side / 5), 0);
                    lv_obj_set_style_bg_color(face, lv_color_hex(col::kButton), 0);
                    lv_obj_set_style_bg_opa(face, LV_OPA_COVER, 0);
                    lv_obj_set_style_border_width(face, 1, 0);
                    lv_obj_set_style_border_color(face, lv_color_hex(0xFFFFFF), 0);
                    lv_obj_set_style_border_opa(face, 70, 0);
                    lv_obj_t *g = label(face, label_px_, col::kWhite);
                    lv_label_set_text(g, plus ? "+" : "-");
                    lv_obj_center(g);
                    step_ids_.push_back(f.id + (plus ? "+" : "-"));
                    lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<std::intptr_t>(step_ids_.size() - 1)));
                    lv_obj_add_event_cb(b, step_cb, LV_EVENT_CLICKED, this);
                }
                lv_obj_t *v = label(r.row, value_px_, col::kText);
                lv_label_set_text(v, f.value.c_str());
                lv_obj_set_size(v, vw, line_h(value_px_));
                lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_pos(v, list_w - pad - side - vw + std::max(0, pad / 2), by + (bh - line_h(value_px_)) / 2);
                trail = stacked ? pad : step_trail; /* stacked: the label has the row's whole width */
            } else if (f.kind == PageRow::Switch) {
                const int sh = std::max(16, one_h_ * 48 / 100);
                const int sw = sh * 185 / 100;
                lv_obj_t *trk = lv_obj_create(r.row);
                plain(trk);
                lv_obj_set_size(trk, sw, sh);
                lv_obj_set_pos(trk, list_w - pad - sw - std::max(0, (slot - sw) > 0 ? 0 : 0), (r.h - sh) / 2);
                lv_obj_set_style_radius(trk, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_bg_opa(trk, LV_OPA_COVER, 0);
                lv_obj_set_style_bg_color(trk, lv_color_hex(f.on ? col::kGold : 0x3A3F40), 0);
                const int kd = sh - std::max(4, sh * 24 / 100);
                lv_obj_t *knob = lv_obj_create(trk);
                plain(knob);
                lv_obj_set_size(knob, kd, kd);
                lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_bg_opa(knob, LV_OPA_COVER, 0);
                lv_obj_set_style_bg_color(knob, lv_color_hex(f.on ? col::kGoldInk : col::kMuted), 0);
                const int m = (sh - kd) / 2;
                lv_obj_set_pos(knob, f.on ? sw - kd - m : m, m);
                trail = sw + pad;
            } else {
                if (aff == CP0_UI_LIST_AFFORDANCE_OPEN) {
                    /* the toolkit's chevron: U+203A, or its fallback in a font without it; the ink centred on the row's middle */
                    const lv_font_t *cf = cp0_ui_font_px(cp0_ui_list_chevron_px(&lay));
                    const char *ctext = CP0_UI_LIST_CHEVRON_TEXT;
                    lv_font_glyph_dsc_t gd{};
                    int cline = lv_font_get_line_height(cf), ink_top = 0, ink_h = cline;
                    if (!lv_font_get_glyph_dsc(cf, &gd, CP0_UI_LIST_CHEVRON_CODEPOINT, 0)) {
                        ctext = CP0_UI_LIST_CHEVRON_FALLBACK;
                        lv_font_get_glyph_dsc(cf, &gd, static_cast<std::uint32_t>(CP0_UI_LIST_CHEVRON_FALLBACK[0]), 0);
                    }
                    ink_top = (cline - cf->base_line) - gd.box_h - gd.ofs_y;
                    ink_h = gd.box_h;
                    lv_obj_t *c = label(r.row, cp0_ui_list_chevron_px(&lay), CP0_UI_LIST_CHEVRON_RGB);
                    lv_label_set_text(c, ctext);
                    const int cw = cp0_ui_list_chevron_w(&lay);
                    lv_obj_set_size(c, cw, cline);
                    lv_label_set_long_mode(c, LV_LABEL_LONG_MODE_CLIP);
                    lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_RIGHT, 0);
                    lv_obj_set_pos(c, list_w - pad - cw, cp0_ui_list_chevron_y(r.h, ink_top, ink_h));
                } else if (aff == CP0_UI_LIST_AFFORDANCE_ACTION) {
                    lv_obj_t *d = lv_obj_create(r.row);
                    plain(d);
                    lv_obj_set_size(d, dot_d, dot_d);
                    lv_obj_set_pos(d, cp0_ui_list_dot_x(&lay, list_w), (r.h - dot_d) / 2);
                    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
                    lv_obj_set_style_bg_color(d, lv_color_hex(cp0_ui_list_dot_rgb(aff)), 0);
                    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
                }
                int vx = right_edge;
                /* 0.9.0: the pill at the right of the value, the Wi-Fi bars at its left (on the value's line, stacked or not) */
                const int v_end = right_edge - tag_space;
                const int v_y = item_stacked ? stack_label_h + (stack_value_h - line_h(value_px_)) / 2 : (r.h - line_h(value_px_)) / 2;
                if (tag_space) {
                    lv_obj_t *tg = make_net_tag(r.row, f.tag, tag_px, f.tag_new);
                    lv_obj_set_pos(tg, right_edge - net_tag_w(f.tag, tag_px), v_y + (line_h(value_px_) - net_tag_h(tag_px)) / 2);
                    vx = v_end;
                }
                if (!f.value.empty()) {
                    const int vw = text_w(f.value, value_px_);
                    lv_obj_t *v = label(r.row, value_px_, col::kMuted);
                    lv_label_set_text(v, f.value.c_str());
                    if (item_stacked) { /* under the label, the row's whole width but the slot */
                        const int x0v = pad + (bars_space ? bars_space : 0);
                        lv_obj_set_size(v, std::min(vw + 2, std::max(8, v_end - x0v)), line_h(value_px_));
                        lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_DOTS);
                        lv_obj_set_pos(v, x0v, v_y);
                        vx = x0v;
                    } else {
                        lv_obj_set_size(v, vw + 2, line_h(value_px_));
                        lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_CLIP);
                        vx = v_end - vw - 2;
                        lv_obj_set_pos(v, vx, v_y);
                    }
                }
                if (bars_space) {
                    lv_obj_t *g = make_wifi_bars(r.row, bars_h, f.bars, f.bars_hi);
                    const int gx = item_stacked && !f.value.empty() ? pad : vx - bars_space;
                    lv_obj_set_pos(g, gx, v_y + (line_h(value_px_) - bars_h) / 2);
                    if (!item_stacked || f.value.empty()) vx = gx;
                }
                trail = item_stacked ? list_w - right_edge + lay.gap : list_w - vx + lay.gap;
            }
            const int lw = std::max(8, list_w - pad - trail);
            if (f.kind == PageRow::Switch && sw_detail) { /* 0.7.0: the label and its grey line under it, the pair centred on the row */
                const int vpad = std::max(0, (r.h - sw_label_h - sw_detail_h) / 2);
                lv_obj_t *l = label(r.row, swf.px, col::kWhite);
                lv_label_set_text(l, (swf.lines > 1 && !swf.wrapped.empty() ? swf.wrapped : f.label).c_str());
                lv_obj_set_size(l, swf.lines > 1 ? lw : std::min(text_w(f.label, swf.px) + 2, lw), sw_label_h);
                lv_label_set_long_mode(l, swf.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_pos(l, pad, vpad);
                lv_obj_t *dl = label(r.row, sdf.px, col::kMuted);
                lv_label_set_text(dl, (sdf.lines > 1 && !sdf.wrapped.empty() ? sdf.wrapped : f.detail).c_str());
                lv_obj_set_size(dl, sdf.lines > 1 ? lw : std::min(text_w(f.detail, sdf.px) + 2, lw), sw_detail_h);
                lv_label_set_long_mode(dl, sdf.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_pos(dl, pad, vpad + sw_label_h);
                sw_detail_label = dl;
            } else if (f.kind == PageRow::Switch && swf.lines > 1) { /* the wrapped switch label (above) */
                lv_obj_t *l = label(r.row, swf.px, col::kWhite);
                lv_label_set_text(l, swf.wrapped.c_str());
                lv_obj_set_size(l, lw, swf.lines * line_h(swf.px));
                lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
                lv_obj_set_pos(l, pad, (r.h - swf.lines * line_h(swf.px)) / 2);
            } else if (iwrap && iwf.lines > 1) { /* 0.9.0: the wrapped label (above), the lead glyph on its first line */
                const int lh = iwf.lines * line_h(iwf.px);
                const int ly = (r.h - lh) / 2;
                lv_obj_t *l = label(r.row, iwf.px, f.danger ? col::kNetDanger : col::kWhite);
                lv_label_set_text(l, iwf.wrapped.c_str());
                lv_obj_set_size(l, std::max(8, right_edge - lay.gap - lead_x), lh);
                lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
                lv_obj_set_pos(l, lead_x, ly);
                if (lead_x != pad) {
                    lv_obj_t *g = label(r.row, label_px_, col::kMuted);
                    lv_label_set_text(g, f.lead.c_str());
                    lv_obj_set_size(g, geo_.radio_d + geo_.gap, line_h(label_px_));
                    lv_obj_set_style_text_align(g, LV_TEXT_ALIGN_CENTER, 0);
                    lv_obj_set_pos(g, geo_.pad_l - geo_.gap / 2, ly + (line_h(iwf.px) - line_h(label_px_)) / 2);
                }
            } else {
            /* a long label on a narrow row is made smaller only then, by the shared fit down to the value size, before it is cut; a stacked
             * Stepper row keeps the row kind's px */
            const int lw2 = std::max(8, lw - (lead_x - pad)); /* 0.9.0: a lead glyph takes the radio column */
            const int lpx = stacked ? label_px_ : fit_text_px(f.label, label_px_, geo_.txt.label_floor(), lw2);
            lv_obj_t *l = label(r.row, lpx, f.danger ? col::kNetDanger : col::kWhite);
            lv_label_set_text(l, f.label.c_str());
            lv_obj_set_size(l, std::min(text_w(f.label, lpx) + 2, lw2), line_h(lpx));
            lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
            const int ly = stacked || item_stacked ? std::max(2, (stack_label_h - line_h(lpx)) / 2) : (r.h - line_h(lpx)) / 2;
            lv_obj_set_pos(l, lead_x, ly);
            if (lead_x != pad) {
                lv_obj_t *g = label(r.row, label_px_, col::kMuted);
                lv_label_set_text(g, f.lead.c_str());
                lv_obj_set_size(g, geo_.radio_d + geo_.gap, line_h(label_px_));
                lv_obj_set_style_text_align(g, LV_TEXT_ALIGN_CENTER, 0);
                lv_obj_set_pos(g, geo_.pad_l - geo_.gap / 2, ly + (line_h(lpx) - line_h(label_px_)) / 2);
            }
            }
        }
        lv_obj_t *rule = lv_obj_create(r.row);
        plain(rule);
        lv_obj_set_size(rule, list_w, geo_.divider);
        lv_obj_set_pos(rule, 0, r.h - geo_.divider);
        lv_obj_set_style_bg_color(rule, lv_color_hex(col::kDivider), 0);
        lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
        if (f.dimmed) {
            dim_children(r.row);
            /* 0.7.0: a dimmed Switch row's grey line says why it is dimmed ("Works from 30 s intervals."): it stays readable, only the
             * label and the switch are dimmed */
            if (sw_detail_label) lv_obj_set_style_opa(sw_detail_label, LV_OPA_COVER, 0);
        }
        w_.push_back(r);
    }
}

void RowsPage::update_rows(const std::vector<PageRow> &rows)
{
    if (rows.size() != rows_.size()) { /* another shape: rebuilt in place, the selection kept by its id */
        std::string id = selected_ >= 0 && selected_ < static_cast<int>(rows_.size()) ? rows_[static_cast<std::size_t>(selected_)].id : "";
        const int y = static_cast<int>(lv_obj_get_scroll_y(list_));
        set_rows(rows, header_.h);
        select_id(id);
        lv_obj_scroll_to_y(list_, y, LV_ANIM_OFF);
        return;
    }
    bool same = true;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const PageRow &a = rows_[i], &b = rows[i];
        same = same && a.id == b.id && a.label == b.label && a.value == b.value && a.detail == b.detail && a.on == b.on &&
               a.chosen == b.chosen && a.dimmed == b.dimmed && a.is_default == b.is_default && a.mark == b.mark && a.kind == b.kind &&
               a.open == b.open && a.bars == b.bars && a.bars_hi == b.bars_hi && a.lead == b.lead && a.tag == b.tag && a.tag_new == b.tag_new &&
               a.danger == b.danger;
    }
    if (same) return;
    const int sel = selected_;
    const int y = static_cast<int>(lv_obj_get_scroll_y(list_));
    clear();
    rows_ = rows;
    build();
    selected_ = std::max(0, std::min(sel, static_cast<int>(rows_.size()) - 1));
    for (std::size_t i = 0; i < w_.size(); ++i)
        lv_obj_set_style_bg_opa(w_[i].row, static_cast<int>(i) == selected_ && rows_[i].kind != PageRow::Section && rows_[i].kind != PageRow::Note ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_scroll_to_y(list_, y, LV_ANIM_OFF);
}

void RowsPage::select_id(const std::string &id)
{
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].id == id && rows_[i].kind != PageRow::Section && rows_[i].kind != PageRow::Note) {
            selected_ = static_cast<int>(i);
            break;
        }
    for (std::size_t i = 0; i < w_.size(); ++i)
        lv_obj_set_style_bg_opa(w_[i].row, static_cast<int>(i) == selected_ && rows_[i].kind != PageRow::Section && rows_[i].kind != PageRow::Note ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    scroll_into_view(selected_);
}

void RowsPage::move(int delta)
{
    if (rows_.empty()) return;
    const int to = next_actable(selected_ + delta, delta < 0 ? -1 : 1);
    if (to < 0) return;
    select_id(rows_[static_cast<std::size_t>(to)].id);
}

void RowsPage::scroll_into_view(int index)
{
    if (index < 0 || index >= static_cast<int>(w_.size())) return;
    const RowW &r = w_[static_cast<std::size_t>(index)];
    const int view_h = std::max(1, geo_.list.h - header_.h - footer_h_);
    const int top = static_cast<int>(lv_obj_get_scroll_y(list_));
    int want_top = r.y;
    /* a section head above the row comes into view with it */
    if (index > 0 && rows_[static_cast<std::size_t>(index) - 1].kind == PageRow::Section) want_top = w_[static_cast<std::size_t>(index) - 1].y;
    if (want_top < top) lv_obj_scroll_to_y(list_, want_top, LV_ANIM_OFF);
    else if (r.y + r.h > top + view_h) lv_obj_scroll_to_y(list_, r.y + r.h - view_h, LV_ANIM_OFF);
}

bool RowsPage::act_selected()
{
    if (selected_ < 0 || selected_ >= static_cast<int>(rows_.size())) return false;
    const PageRow &r = rows_[static_cast<std::size_t>(selected_)];
    if (r.kind == PageRow::Section || r.kind == PageRow::Note || r.dimmed || r.kind == PageRow::Stepper) return false;
    if (act_) act_(r.id);
    return true;
}

bool RowsPage::open_selected()
{
    if (selected_ < 0 || selected_ >= static_cast<int>(rows_.size())) return false;
    const PageRow &r = rows_[static_cast<std::size_t>(selected_)];
    if (!r.open) return false;
    if (act_) act_(r.id + "#open");
    return true;
}

void RowsPage::open_cb(lv_event_t *e)
{
    auto *self = static_cast<RowsPage *>(lv_event_get_user_data(e));
    lv_obj_t *hit = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    const int index = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(hit)));
    if (index < 0 || index >= static_cast<int>(self->rows_.size())) return;
    self->select_id(self->rows_[static_cast<std::size_t>(index)].id);
    /* on the next cycle: the page it opens replaces the rows (the chevron must not be deleted in its own event) */
    const bool armed = !self->pending_open_.empty();
    self->pending_open_ = self->rows_[static_cast<std::size_t>(index)].id + "#open";
    if (!armed) lv_async_call(open_async_cb, self);
}

void RowsPage::open_async_cb(void *p)
{
    auto *self = static_cast<RowsPage *>(p);
    std::string id;
    id.swap(self->pending_open_);
    if (!id.empty() && self->act_) self->act_(id);
}

void RowsPage::row_cb(lv_event_t *e)
{
    auto *self = static_cast<RowsPage *>(lv_event_get_user_data(e));
    lv_obj_t *row = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    const int index = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(row)));
    if (index < 0 || index >= static_cast<int>(self->rows_.size())) return;
    self->select_id(self->rows_[static_cast<std::size_t>(index)].id);
    if (self->rows_[static_cast<std::size_t>(index)].kind == PageRow::Stepper) return; /* its buttons act, the row only takes the highlight */
    /* one tap acts (the Format page's rule), on the next cycle: the action may replace the rows, and a row must not be deleted in
     * its own event */
    if (!self->async_pending_) {
        self->async_pending_ = true;
        lv_async_call(async_cb, self);
    }
}

void RowsPage::step_cb(lv_event_t *e)
{
    auto *self = static_cast<RowsPage *>(lv_event_get_user_data(e));
    const std::size_t i = static_cast<std::size_t>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    if (i < self->step_ids_.size()) {
        self->pending_steps_.push_back(self->step_ids_[i]); /* on the next cycle: the app's answer replaces the rows, and a button must not be deleted in its own event */
        if (!self->step_pending_) {
            self->step_pending_ = true;
            lv_async_call(step_async_cb, self);
        }
    }
}

void RowsPage::step_async_cb(void *p)
{
    auto *self = static_cast<RowsPage *>(p);
    self->step_pending_ = false;
    std::vector<std::string> ids;
    ids.swap(self->pending_steps_);
    for (const std::string &id : ids)
        if (self->act_) self->act_(id);
}

void RowsPage::async_cb(void *p)
{
    auto *self = static_cast<RowsPage *>(p);
    self->async_pending_ = false;
    self->act_selected();
}

} // namespace ui
} // namespace vhs
