/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a) UI: the Convert page and the Queue page (see convert_page.hpp).
 */
#include "convert_page.hpp"

#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_list.h"
#include "cp0_ui_metrics_lvgl.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace vhs {
namespace ui {
namespace {

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

int line_h(int px)
{
    return line_of(px);
}

std::string hex6(std::uint32_t rgb)
{
    char b[8];
    std::snprintf(b, sizeof b, "%06X", static_cast<unsigned>(rgb & 0xFFFFFF));
    return b;
}

std::uint32_t tone_rgb(Advisory a)
{
    return a == Advisory::Huge ? col::kHot : a == Advisory::Long ? col::kWarn : col::kMuted;
}

} // namespace

ConvertPage::ConvertPage(lv_obj_t *root, const FormatLayout &geo, std::function<void(const ConvertAct &)> act) : geo_(geo), act_(std::move(act))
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
    bar_ = lv_obj_create(root_);
    plain(bar_);
    bar_rule_ = lv_obj_create(root_);
    plain(bar_rule_);
    lv_obj_set_style_bg_color(bar_rule_, lv_color_hex(col::kDivider), 0);
    lv_obj_set_style_bg_opa(bar_rule_, LV_OPA_COVER, 0);
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
    one_h_ = std::max(geo_.row_min, lay.row_h);
    sec_h_ = lay.section_h;
    two_h_ = std::max(geo_.row_h, geo_.name_line + geo_.detail_line + 2 * std::max(2, static_cast<int>(7 * geo_.u)));
    toast_ = std::make_unique<Toast>(root_, geo_.toast, geo_.toast_px, nullptr);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

ConvertPage::~ConvertPage()
{
    lv_async_call_cancel(async_cb, this);
    for (std::unique_ptr<lv_image_dsc_t> &d : dscs_) lv_image_cache_drop(d.get());
}

void ConvertPage::show(bool on)
{
    shown_ = on;
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void ConvertPage::set_notice(const Notice &n)
{
    if (toast_) toast_->set(n);
}

lv_obj_t *ConvertPage::label(lv_obj_t *parent, int px, std::uint32_t rgb)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
    lv_label_set_text(l, "");
    return l;
}

void ConvertPage::clear()
{
    for (Item &it : items_)
        if (it.row && lv_obj_is_valid(it.row)) lv_obj_delete(it.row);
    items_.clear();
    for (std::unique_ptr<lv_image_dsc_t> &d : dscs_) lv_image_cache_drop(d.get());
    dscs_.clear();
    pics_.clear();
    if (bar_) lv_obj_clean(bar_);
    if (info_ && lv_obj_is_valid(info_)) lv_obj_delete(info_);
    info_ = nullptr;
}

ConvertPage::Item &ConvertPage::add_row(Item::Kind kind, int h, bool actable)
{
    Item it;
    it.kind = kind;
    it.h = h;
    it.y = items_.empty() ? 0 : items_.back().y + items_.back().h;
    it.actable = actable;
    it.row = lv_obj_create(list_);
    plain(it.row);
    lv_obj_set_pos(it.row, 0, it.y);
    lv_obj_set_size(it.row, geo_.list.w, h);
    lv_obj_set_style_bg_color(it.row, lv_color_hex(col::kBand), 0);
    lv_obj_set_style_bg_opa(it.row, LV_OPA_TRANSP, 0);
    if (actable) {
        lv_obj_add_flag(it.row, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_add_flag(it.row, LV_OBJ_FLAG_EVENT_BUBBLE); /* a drag scrolls the list */
        lv_obj_set_user_data(it.row, reinterpret_cast<void *>(static_cast<std::intptr_t>(items_.size())));
        lv_obj_add_event_cb(it.row, row_cb, LV_EVENT_CLICKED, this);
    }
    items_.push_back(it);
    return items_.back();
}

void ConvertPage::rule(Item &it)
{
    lv_obj_t *r = lv_obj_create(it.row);
    plain(r);
    lv_obj_set_size(r, geo_.list.w, geo_.divider);
    lv_obj_set_pos(r, 0, it.h - geo_.divider);
    lv_obj_set_style_bg_color(r, lv_color_hex(col::kDivider), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
}

void ConvertPage::chevron(Item &it, int pad)
{
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
    const lv_font_t *cf = cp0_ui_font_px(cp0_ui_list_chevron_px(&lay));
    const char *ctext = CP0_UI_LIST_CHEVRON_TEXT;
    lv_font_glyph_dsc_t gd{};
    const int cline = lv_font_get_line_height(cf);
    if (!lv_font_get_glyph_dsc(cf, &gd, CP0_UI_LIST_CHEVRON_CODEPOINT, 0)) {
        ctext = CP0_UI_LIST_CHEVRON_FALLBACK;
        lv_font_get_glyph_dsc(cf, &gd, static_cast<std::uint32_t>(CP0_UI_LIST_CHEVRON_FALLBACK[0]), 0);
    }
    const int ink_top = (cline - cf->base_line) - gd.box_h - gd.ofs_y;
    lv_obj_t *c = label(it.row, cp0_ui_list_chevron_px(&lay), CP0_UI_LIST_CHEVRON_RGB);
    lv_label_set_text(c, ctext);
    const int cw = cp0_ui_list_chevron_w(&lay);
    lv_obj_set_size(c, cw, cline);
    lv_label_set_long_mode(c, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(c, geo_.list.w - pad - cw, cp0_ui_list_chevron_y(it.h, ink_top, gd.box_h));
}

void ConvertPage::layout_area(int bar_h, int top_h)
{
    bar_h_ = bar_h;
    top_h_ = top_h;
    list_h_ = std::max(1, geo_.list.h - top_h - bar_h);
    lv_obj_set_pos(list_, geo_.list.x, geo_.list.y + top_h);
    lv_obj_set_size(list_, geo_.list.w, list_h_);
    lv_obj_set_pos(bar_, geo_.list.x, geo_.list.y + geo_.list.h - bar_h);
    lv_obj_set_size(bar_, geo_.list.w, std::max(1, bar_h));
    if (bar_h > 0) {
        lv_obj_set_pos(bar_rule_, geo_.list.x, geo_.list.y + geo_.list.h - bar_h);
        lv_obj_set_size(bar_rule_, geo_.list.w, geo_.divider);
        lv_obj_remove_flag(bar_rule_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(bar_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(bar_rule_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(bar_, LV_OBJ_FLAG_HIDDEN);
    }
}

/* ------------------------------------------------------------------------------------------------ the Convert page */

void ConvertPage::set_picker(const PickerModel &m)
{
    std::string sig = "P|" + m.info + "|" + m.advice + "|" + m.pc_line + "|" + m.bar_a + "|" + m.bar_b + "|" + m.blocked + "|" + m.note + "|" + m.fast_note;
    sig += "|" + std::to_string(m.chosen) + std::to_string(static_cast<int>(m.speed)) + std::to_string(m.replace) + std::to_string(m.fast_shown) +
           std::to_string(m.fast_dimmed) + std::to_string(m.replace_dimmed) + std::to_string(m.can_convert);
    for (const PickerRow &r : m.rows) sig += "|" + r.target.id + r.detail + r.time + std::to_string(static_cast<int>(r.advisory)) + std::to_string(r.is_default);
    if (picker_ && sig == sig_ && !items_.empty()) return;
    const bool first = !picker_ || items_.empty();
    const int keep_sel = selected_;
    const int y = static_cast<int>(lv_obj_get_scroll_y(list_));
    picker_ = true;
    sig_ = sig;
    model_ = m;
    clear();
    build_picker();
    if (first) {
        selected_ = 0;
        for (std::size_t i = 0; i < items_.size(); ++i)
            if (items_[i].kind == Item::Target && items_[i].index == model_.chosen) selected_ = static_cast<int>(i);
        lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
    } else {
        selected_ = std::max(0, std::min(keep_sel, static_cast<int>(items_.size()) - 1));
        lv_obj_scroll_to_y(list_, y, LV_ANIM_OFF);
    }
    restyle();
    scroll_into_view(selected_);
}

void ConvertPage::build_picker()
{
    const ListText &t = geo_.txt;
    const int list_w = geo_.list.w;
    const int pad = geo_.pad_l;
    const int pad_r = geo_.pad_r;
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);

    /* the bar under the list: the estimate, what happens to the original, the Convert button */
    {
        const int btn_h = std::max(one_h_, geo_.row_min);
        const std::string btn_text = "Convert";
        const int btn_w = text_width_px(btn_text, t.text_px) + 2 * pad;
        const int text_w = std::max(40, list_w - btn_w - 3 * geo_.gap);
        const std::string &a = model_.bar_a;
        const std::string b = !model_.can_convert && !model_.blocked.empty() ? model_.blocked : model_.bar_b;
        /* the two lines are detail lines: the value size, made smaller only to fit one line (down to CAPTION), else they wrap */
        const WrapFit fa = fit_wrap(a, t.value_px, t.detail_floor(), text_w), fb = fit_wrap(b, t.value_px, t.detail_floor(), text_w);
        const int pa = fa.px, pb = fb.px;
        const int la = a.empty() ? 0 : fa.lines * line_h(pa);
        const int lb = b.empty() ? 0 : fb.lines * line_h(pb);
        const int body = std::max(btn_h, la + lb);
        const int bar_h = body + 2 * std::max(4, geo_.gap / 2) + geo_.divider;
        const int vpad = std::max(2, (bar_h - geo_.divider - body) / 2);
        layout_area(bar_h, std::max(line_h(t.value_px) + 4, sec_h_)); /* the scene's line sits above the list */
        lv_obj_t *ta = label(bar_, pa, model_.advisory == Advisory::Huge ? col::kHot : model_.advisory == Advisory::Long ? col::kWarn : col::kWhite);
        lv_label_set_text(ta, (fa.lines > 1 && !fa.wrapped.empty() ? fa.wrapped : a).c_str());
        lv_obj_set_size(ta, text_w, std::max(1, la));
        lv_label_set_long_mode(ta, fa.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(ta, geo_.gap, geo_.divider + vpad + (body - la - lb) / 2);
        lv_obj_t *tb = label(bar_, pb, !model_.can_convert && !model_.blocked.empty() ? col::kWarn : col::kMuted);
        lv_label_set_text(tb, (fb.lines > 1 && !fb.wrapped.empty() ? fb.wrapped : b).c_str());
        lv_obj_set_size(tb, text_w, std::max(1, lb));
        lv_label_set_long_mode(tb, fb.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(tb, geo_.gap, geo_.divider + vpad + (body - la - lb) / 2 + la);
        lv_obj_t *btn = lv_obj_create(bar_);
        plain(btn);
        lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_size(btn, btn_w, btn_h);
        lv_obj_set_pos(btn, list_w - btn_w - geo_.gap, geo_.divider + vpad + (body - btn_h) / 2);
        lv_obj_set_style_radius(btn, std::max(4, btn_h / 5), 0);
        lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(btn, lv_color_hex(col::kGold), 0);
        lv_obj_t *bl = label(btn, t.text_px, col::kGoldInk);
        lv_label_set_text(bl, btn_text.c_str());
        lv_obj_center(bl);
        lv_obj_add_event_cb(btn, button_cb, LV_EVENT_CLICKED, this);
        std::fprintf(stderr, "[vhs] convert controls: button Convert %dx%d\n", btn_w, btn_h);
        if (!model_.can_convert) lv_obj_set_style_opa(btn, 115, 0); /* dimmed: it takes the highlight and does nothing */
    }
    /* the scene's line (above the list, not scrolled; the page's own label, deleted with the rows) */
    {
        const int info_h = std::max(line_h(t.value_px) + 4, sec_h_);
        lv_obj_t *il = label(root_, t.value_px, col::kMuted);
        lv_label_set_text(il, model_.info.c_str());
        lv_obj_set_size(il, std::max(8, list_w - pad - pad_r), line_h(t.value_px));
        lv_label_set_long_mode(il, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(il, geo_.list.x + pad, geo_.list.y + (info_h - line_h(t.value_px)) / 2);
        info_ = il;
    }
    if (model_.none_offered) {
        Item &it = add_row(Item::Note, std::max(one_h_, 2 * line_h(t.value_px) + 8), false);
        lv_obj_t *n = label(it.row, t.value_px, col::kMuted);
        lv_label_set_text(n, model_.blocked.c_str());
        lv_obj_set_size(n, list_w - pad - pad_r, std::max(line_h(t.value_px), it.h - 8));
        lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(n, pad, 4);
        return;
    }
    {
        Item &it = add_row(Item::Section, sec_h_, false);
        lv_obj_t *s = label(it.row, t.section_px, col::kMuted);
        lv_obj_set_style_text_letter_space(s, std::max(1, t.section_px / 10), 0);
        lv_label_set_text(s, "CONVERT TO");
        lv_obj_set_pos(s, pad, std::max(0, it.h - line_h(t.section_px) - 2));
    }
    for (std::size_t i = 0; i < model_.rows.size(); ++i) {
        const PickerRow &f = model_.rows[i];
        const int rx0 = pad + geo_.radio_d + geo_.gap;
        const int time_w = text_width_px(f.time, t.badge_px()) + 2;
        const int time_h = line_h(t.badge_px());
        const int mark_w = f.is_default ? text_width_px("Default", t.badge_px()) + 2 * geo_.mark_pad + 2 * geo_.mark_border : 0;
        const int space = mark_w ? mark_w + geo_.mark_gap : 0;
        /* the time at the right of the name; where that leaves the name too narrow (it would wrap onto more lines, 480x480) the time goes under
         * the name and the name has the whole row */
        const int side_avail = std::max(8, list_w - pad_r - time_w - geo_.gap - rx0);
        const int full_avail = std::max(8, list_w - pad_r - rx0);
        const NameFit nf_side = fit_name(f.target.label(), t, std::max(8, side_avail - space), side_avail, mark_w != 0);
        NameFit nf = nf_side;
        int avail = side_avail;
        bool stack = false;
        if (nf_side.lines > 1) {
            const NameFit nf_full = fit_name(f.target.label(), t, std::max(8, full_avail - space), full_avail, mark_w != 0);
            if (nf_full.lines < nf_side.lines) {
                nf = nf_full;
                avail = full_avail;
                stack = true;
            }
        }
        const bool mark_below = mark_w != 0 && nf.mark_below;
        const int detail_room = std::max(8, list_w - pad_r - rx0 - (mark_below ? mark_w + geo_.mark_gap : 0));
        const WrapFit df = fit_wrap(f.detail, t.value_px, t.detail_floor(), detail_room);
        const bool mark_own = mark_below && (df.lines > 1 || df.px < t.value_px);
        const int extra_name = std::max(0, nf.lines * line_h(nf.px) - geo_.name_line);
        const int extra_detail = std::max(0, df.lines * line_h(df.px) - geo_.detail_line);
        const int h = two_h_ + extra_name + extra_detail + (mark_own ? geo_.mark_h + 2 : 0) + (stack ? time_h : 0);
        Item &it = add_row(Item::Target, h, true);
        it.index = static_cast<int>(i);
        lv_obj_t *ring = lv_obj_create(it.row);
        plain(ring);
        lv_obj_set_size(ring, geo_.radio_d, geo_.radio_d);
        lv_obj_set_pos(ring, pad, (h - geo_.radio_d) / 2);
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
        const int name_h = std::max(geo_.name_line, nf.lines * line_h(nf.px));
        const int time_row = stack ? time_h : 0; /* the line of the time under the name */
        const int detail_h = std::max(geo_.detail_line, df.lines * line_h(df.px));
        const int lines = name_h + time_row + detail_h + (mark_own ? geo_.mark_h + 2 : 0);
        const int vpad = std::max(0, (h - lines) / 2);
        lv_obj_t *tm = label(it.row, t.badge_px(), tone_rgb(f.advisory));
        lv_label_set_text(tm, f.time.c_str());
        lv_obj_set_size(tm, time_w, time_h);
        lv_label_set_long_mode(tm, LV_LABEL_LONG_MODE_CLIP);
        if (stack) lv_obj_set_pos(tm, rx0, vpad + name_h);
        else lv_obj_set_pos(tm, list_w - pad_r - time_w, vpad + (geo_.name_line - time_h) / 2);
        const int name_room = std::max(8, avail - (mark_w && !mark_below ? mark_w + geo_.mark_gap : 0));
        lv_obj_t *n = label(it.row, nf.px, col::kWhite);
        lv_label_set_text(n, (nf.lines > 1 && !nf.wrapped.empty() ? nf.wrapped : f.target.label()).c_str());
        const int nw = nf.lines > 1 ? name_room : std::min(text_width_px(f.target.label(), nf.px) + 2, name_room);
        lv_obj_set_size(n, nw, name_h);
        lv_label_set_long_mode(n, nf.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(n, rx0, vpad);
        lv_obj_t *mk = nullptr;
        if (mark_w) {
            mk = lv_obj_create(it.row);
            plain(mk);
            lv_obj_set_size(mk, mark_w, geo_.mark_h);
            lv_obj_set_pos(mk, rx0 + nw + geo_.mark_gap, vpad + (geo_.name_line - geo_.mark_h) / 2);
            lv_obj_set_style_radius(mk, geo_.mark_h / 2, 0);
            lv_obj_set_style_bg_opa(mk, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(mk, geo_.mark_border, 0);
            lv_obj_set_style_border_color(mk, lv_color_hex(col::kGold), 0);
            lv_obj_t *mt = label(mk, t.badge_px(), col::kGold);
            lv_label_set_text(mt, "Default");
            lv_obj_center(mt);
        }
        lv_obj_t *dl = label(it.row, df.px, col::kMuted);
        lv_label_set_text(dl, (df.lines > 1 && !df.wrapped.empty() ? df.wrapped : f.detail).c_str());
        const int detail_w = df.lines > 1 ? detail_room : std::min(text_width_px(f.detail, df.px) + 2, detail_room);
        lv_obj_set_size(dl, mark_below && !mark_own ? detail_w : detail_room, detail_h);
        lv_label_set_long_mode(dl, df.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(dl, rx0, vpad + name_h + time_row);
        if (mk && mark_below) {
            if (mark_own) lv_obj_set_pos(mk, rx0, vpad + name_h + time_row + detail_h + 1);
            else lv_obj_set_pos(mk, rx0 + detail_w + geo_.mark_gap, vpad + name_h + time_row + (geo_.detail_line - geo_.mark_h) / 2);
        }
        rule(it);
    }
    /* over an hour: the amber suggestion; over four hours: the plain message and the PC line (canvas 3d, 3e) */
    if (!model_.advice.empty()) {
        const int px = t.value_px;
        const int room = list_w - 2 * pad - 2 * geo_.gap;
        auto lines_of = [&](const std::string &s, int p) { return std::max(1, static_cast<int>(wrap_at_spaces([](const std::string &x, int q) { return text_width_px(x, q); }, s, p, room).size())); };
        const int la = lines_of(model_.advice, px) * line_h(px);
        const int lc = model_.pc_line.empty() ? 0 : lines_of(model_.pc_line, t.small_px) * line_h(t.small_px) + 8;
        const int h = la + lc + 2 * std::max(4, geo_.gap / 2) + 2;
        Item &it = add_row(Item::Note, h + std::max(4, geo_.gap / 2), true); /* selectable (it does nothing): Up / Down bring a long text into view */
        lv_obj_t *box = lv_obj_create(it.row);
        plain(box);
        lv_obj_set_pos(box, pad / 2, std::max(2, geo_.gap / 4));
        lv_obj_set_size(box, list_w - pad, h);
        lv_obj_set_style_radius(box, std::max(4, geo_.gap), 0);
        lv_obj_set_style_border_width(box, 1, 0);
        lv_obj_set_style_border_color(box, lv_color_hex(model_.advisory == Advisory::Huge ? col::kHot : col::kWarn), 0);
        lv_obj_set_style_border_opa(box, 160, 0);
        lv_obj_t *n = label(box, px, model_.advisory == Advisory::Huge ? col::kWhite : col::kWarn);
        lv_label_set_text(n, join_lines(wrap_at_spaces([](const std::string &x, int q) { return text_width_px(x, q); }, model_.advice, px, room)).c_str());
        lv_obj_set_size(n, room, la);
        lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(n, geo_.gap, std::max(4, geo_.gap / 2));
        if (!model_.pc_line.empty()) {
            lv_obj_t *c = lv_obj_create(box);
            plain(c);
            lv_obj_set_pos(c, geo_.gap, std::max(4, geo_.gap / 2) + la + 4);
            lv_obj_set_size(c, room, lc - 8);
            lv_obj_set_style_radius(c, 4, 0);
            lv_obj_set_style_bg_color(c, lv_color_hex(0x101213), 0);
            lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
            lv_obj_t *cl = label(c, t.small_px, col::kText);
            lv_label_set_text(cl, join_lines(wrap_at_spaces([](const std::string &x, int q) { return text_width_px(x, q); }, model_.pc_line, t.small_px, room - 8)).c_str());
            lv_obj_set_size(cl, room - 8, lc - 8);
            lv_label_set_long_mode(cl, LV_LABEL_LONG_MODE_WRAP);
            lv_obj_set_pos(cl, 4, 2);
        }
    }
    /* the two-choice rows: Speed, Original */
    auto chips_row = [&](int which, const std::string &name, const std::string &c0, const std::string &c1, int chosen, bool dim1, const std::string &note) {
        const int px = t.value_px;
        const int chip_h = std::max(one_h_, line_h(px) + 8); /* ROW high at least: a finger must hit it */
        const int chip_pad = std::max(8, geo_.gap);
        const int w0 = text_width_px(c0, px) + 2 * chip_pad, w1 = text_width_px(c1, px) + 2 * chip_pad;
        const int name_w = text_width_px(name, t.text_px) + 2;
        const int cgap = std::max(4, geo_.gap / 2);
        const bool one_line = pad + name_w + geo_.gap + w0 + cgap + w1 + pad_r <= list_w;
        const bool wide = pad + w0 + cgap + w1 + pad_r <= list_w; /* both chips side by side under the name */
        const int note_h = note.empty() ? 0 : line_h(t.small_px) + 2;
        const int row1 = chip_h + std::max(4, geo_.gap / 2);
        int h = row1;
        if (!one_line) h = std::max(one_h_, line_h(t.text_px) + std::max(4, one_h_ / 6)) + (wide ? chip_h + 4 : 2 * chip_h + 6);
        h += note_h;
        std::fprintf(stderr, "[vhs] convert controls: chips %s %dx%d %dx%d\n", name.c_str(), w0, chip_h, w1, chip_h);
        Item &it = add_row(Item::Chips, h, true);
        it.index = which;
        it.choice = chosen;
        lv_obj_t *nl = label(it.row, t.text_px, col::kWhite);
        lv_label_set_text(nl, name.c_str());
        lv_obj_set_size(nl, name_w, line_h(t.text_px));
        const int top_h = one_line ? row1 : std::max(one_h_, line_h(t.text_px) + std::max(4, one_h_ / 6));
        lv_obj_set_pos(nl, pad, (top_h - line_h(t.text_px)) / 2);
        const int cy1 = one_line ? (row1 - chip_h) / 2 : top_h + 2;
        int x1 = one_line ? list_w - pad_r - w1 : pad;
        int x0 = one_line ? x1 - cgap - w0 : pad;
        int y0 = cy1, y1b = cy1;
        if (!one_line && wide) {
            x1 = x0 + w0 + cgap;
        } else if (!one_line) {
            x1 = pad;
            y1b = cy1 + chip_h + 2;
        }
        const std::string *txt[2] = {&c0, &c1};
        const int xs[2] = {x0, x1}, ys[2] = {y0, y1b}, ws[2] = {w0, w1};
        for (int c = 0; c < 2; ++c) {
            lv_obj_t *chip = lv_obj_create(it.row);
            plain(chip);
            lv_obj_add_flag(chip, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_set_size(chip, ws[c], chip_h);
            lv_obj_set_pos(chip, xs[c], ys[c]);
            lv_obj_set_style_radius(chip, chip_h / 2, 0);
            lv_obj_set_style_bg_opa(chip, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(chip, lv_color_hex(col::kButton), 0);
            const bool on = c == chosen;
            lv_obj_set_style_border_width(chip, on ? std::max(2, geo_.radio_ring) : 1, 0);
            lv_obj_set_style_border_color(chip, lv_color_hex(on ? col::kGold : col::kRadio), 0);
            lv_obj_set_style_border_opa(chip, on ? LV_OPA_COVER : 90, 0);
            lv_obj_t *cl = label(chip, px, on ? col::kWhite : col::kText);
            lv_label_set_text(cl, txt[c]->c_str());
            lv_obj_center(cl);
            lv_obj_set_user_data(chip, reinterpret_cast<void *>(static_cast<std::intptr_t>(which * 2 + c)));
            lv_obj_add_event_cb(chip, chip_cb, LV_EVENT_CLICKED, this);
            if (c == 1 && dim1) lv_obj_set_style_opa(chip, 115, 0);
            it.chip[c] = chip;
        }
        if (!note.empty()) {
            lv_obj_t *nt = label(it.row, t.small_px, col::kWarn);
            lv_label_set_text(nt, note.c_str());
            lv_obj_set_size(nt, list_w - pad - pad_r, line_h(t.small_px));
            lv_label_set_long_mode(nt, LV_LABEL_LONG_MODE_DOTS);
            lv_obj_set_pos(nt, pad, h - note_h);
        }
        rule(it);
    };
    if (model_.fast_shown)
        chips_row(0, "Speed", "Background", "Fast", model_.speed == Speed::Fast ? 1 : 0, model_.fast_dimmed, model_.fast_dimmed ? model_.fast_note : std::string());
    chips_row(1, "Original", "Keep both", "Replace original", model_.replace ? 1 : 0, model_.replace_dimmed, std::string());
    if (!model_.note.empty()) {
        const int px = t.small_px;
        const int room = list_w - pad - pad_r;
        const int h = (text_width_px(model_.note, px) + 2 > room ? 2 : 1) * line_h(px) + 2 * std::max(3, geo_.gap / 3);
        Item &it = add_row(Item::Note, h, false);
        lv_obj_t *n = label(it.row, px, col::kMuted);
        lv_label_set_text(n, model_.note.c_str());
        lv_obj_set_size(n, room, h - 2 * std::max(3, geo_.gap / 3));
        lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_pos(n, pad, std::max(3, geo_.gap / 3));
    }
    /* the Convert button is the last stop of Up / Down */
    {
        Item &it = add_row(Item::Convert, 1, true);
        lv_obj_add_flag(it.row, LV_OBJ_FLAG_HIDDEN); /* no row: the bar's button is the control; this entry only holds the focus */
        it.dimmed = !model_.can_convert;
    }
    lv_obj_set_size(list_, geo_.list.w, list_h_);
}

/* ------------------------------------------------------------------------------------------------ the Queue page */

void ConvertPage::set_queue(const ConvertView &v, const std::vector<std::pair<std::string, std::shared_ptr<Picture>>> &thumbs)
{
    std::string sig = "Q|" + v.speed_note + "|" + std::to_string(v.any_active);
    for (const ConvertRow &r : v.rows)
        sig += "|" + std::to_string(r.id) + r.name + r.head + r.tail + r.target + std::to_string(r.permille / 10) + std::to_string(r.held) + std::to_string(r.running);
    for (const auto &p : thumbs) sig += "|t" + p.first + (p.second ? "1" : "0");
    if (!picker_ && sig == sig_ && !items_.empty()) return;
    const bool first = picker_ || items_.empty();
    std::uint32_t keep_id = 0;
    const int y = static_cast<int>(lv_obj_get_scroll_y(list_));
    if (!first) keep_id = static_cast<std::uint32_t>(selected_job());
    const int keep_sel = selected_;
    picker_ = false;
    sig_ = sig;
    qview_ = v;
    thumbs_ = thumbs;
    clear();
    build_queue();
    if (first) {
        selected_ = items_.size() > 1 ? 1 : 0; /* the first job, as in the canvas; "Pause all" above it */
        lv_obj_scroll_to_y(list_, 0, LV_ANIM_OFF);
    } else {
        selected_ = std::max(0, std::min(keep_sel, static_cast<int>(items_.size()) - 1));
        if (keep_id) select_job(keep_id);
        lv_obj_scroll_to_y(list_, y, LV_ANIM_OFF);
    }
    restyle();
    if (!first) scroll_into_view(selected_); /* opened: from the top ("Pause all" and the first job in view) */
}

void ConvertPage::build_queue()
{
    const ListText &t = geo_.txt;
    const int list_w = geo_.list.w;
    const int pad = geo_.pad_l;
    const int pad_r = geo_.pad_r;
    cp0_ui_list_layout_t lay;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo_.list.x, geo_.list.y, geo_.list.w, geo_.list.h, &lay);
    /* the footer: what a tap does, and Fast. Both on one line when they fit; else the hint has the whole width (wrapped onto two lines at
     * most) and "Fast: ..." goes under it, at the right. Nothing is cut with dots. */
    const int foot_px = t.small_px;
    const int foot_vpad = std::max(3, geo_.gap / 3);
    {
        const std::string left = "Tap to select, tap again to open";
        const int rw = qview_.speed_note.empty() ? 0 : text_width_px(qview_.speed_note, foot_px) + 2;
        const int lw = text_width_px(left, foot_px) + 2;
        const int full_w = std::max(8, list_w - 2 * geo_.gap);
        const bool inline_note = rw == 0 || lw + rw + 3 * geo_.gap <= list_w;
        const int left_w = inline_note ? std::max(8, list_w - (rw ? rw + 3 * geo_.gap : 2 * geo_.gap)) : full_w;
        const int left_lines = lw <= left_w ? 1 : std::max(1, static_cast<int>(wrap_at_spaces([](const std::string &x, int q) { return text_width_px(x, q); }, left, foot_px, left_w - 2).size()));
        const int rows = left_lines + (inline_note ? 0 : 1);
        const int foot_h = rows * line_h(foot_px) + 2 * foot_vpad + geo_.divider;
        layout_area(foot_h, 0);
        lv_obj_t *l = label(bar_, foot_px, col::kMuted);
        lv_label_set_text(l, left.c_str());
        lv_obj_set_size(l, left_w, left_lines * line_h(foot_px));
        lv_label_set_long_mode(l, left_lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_pos(l, geo_.gap, geo_.divider + foot_vpad);
        if (rw) {
            lv_obj_t *r = label(bar_, foot_px, col::kMuted);
            lv_label_set_text(r, qview_.speed_note.c_str());
            lv_obj_set_size(r, rw, line_h(foot_px));
            lv_obj_set_pos(r, list_w - geo_.gap - rw, geo_.divider + foot_vpad + (inline_note ? 0 : left_lines * line_h(foot_px)));
        }
    }
    /* "Pause all" / "Resume all": the white dot */
    {
        Item &it = add_row(Item::PauseAll, one_h_, true);
        lv_obj_t *l = label(it.row, t.text_px, col::kWhite);
        const std::string text = qview_.any_active ? "Pause all" : "Resume all";
        lv_label_set_text(l, text.c_str());
        lv_obj_set_size(l, std::min(text_width_px(text, t.text_px) + 2, list_w - pad - pad_r - 2 * geo_.radio_d), line_h(t.text_px));
        lv_obj_set_pos(l, pad, (one_h_ - line_h(t.text_px)) / 2);
        const int dot_d = std::max(4, cp0_ui_list_dot_px(&lay));
        lv_obj_t *d = lv_obj_create(it.row);
        plain(d);
        lv_obj_set_size(d, dot_d, dot_d);
        lv_obj_set_pos(d, cp0_ui_list_dot_x(&lay, list_w), (one_h_ - dot_d) / 2);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(cp0_ui_list_dot_rgb(CP0_UI_LIST_AFFORDANCE_ACTION)), 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        rule(it);
    }
    /* the state lines of all jobs are one kind of row: one size, the smallest at which the longest of them fits (D-53); a line that does not
     * fit at that size wraps */
    auto job_room = [&](const ConvertRow &r) {
        const int vpad = std::max(3, geo_.gap / 3);
        const int th = std::max(one_h_ - 2 * vpad, two_h_ - 2 * vpad);
        const int tw = std::min(th * 16 / 9, list_w / 4);
        const int x0 = pad + tw + geo_.gap;
        const int slot = std::max(cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_OPEN), cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_ACTION));
        const int right_edge = list_w - pad_r - slot;
        const int tgt_w = text_width_px(r.target, t.value_px) + 2;
        const bool show = right_edge - x0 - tgt_w - geo_.gap >= 11 * t.value_px;
        return std::max(8, (show ? right_edge - tgt_w - geo_.gap : right_edge) - x0);
    };
    int status_px = t.value_px;
    for (const ConvertRow &r : qview_.rows) status_px = std::min(status_px, fit_wrap(r.head + r.tail, t.value_px, t.detail_floor(), job_room(r)).px);
    for (const ConvertRow &r : qview_.rows) {
        const int vpad = std::max(3, geo_.gap / 3);
        const int th = std::max(one_h_ - 2 * vpad, two_h_ - 2 * vpad);
        const int tw = std::min(th * 16 / 9, list_w / 4);
        const int tx = pad;
        const int x0 = tx + tw + geo_.gap;
        const int slot = std::max(cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_OPEN), cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_ACTION));
        const int right_edge = list_w - pad_r - slot;
        const int tgt_w = text_width_px(r.target, t.value_px) + 2;
        const bool show_tgt = right_edge - x0 - tgt_w - geo_.gap >= 11 * t.value_px;
        const int room = std::max(8, (show_tgt ? right_edge - tgt_w - geo_.gap : right_edge) - x0);
        const int name_px = fit_text_px(r.name, t.text_px, t.label_floor(), room);
        /* the state line: the value size, made smaller only to fit on one line (down to CAPTION), else it wraps (three lines at most) */
        const std::string status = r.head + r.tail;
        WrapFit sf;
        sf.px = status_px;
        if (text_width_px(status, status_px) + 2 > room) {
            const std::vector<std::string> wl = wrap_at_spaces([](const std::string &x, int q) { return text_width_px(x, q); }, status, status_px, std::max(8, room - 2));
            sf.lines = std::max(1, std::min(3, static_cast<int>(wl.size())));
            sf.wrapped = join_lines(wl);
        }
        const int status_h = std::max(geo_.detail_line, sf.lines * line_h(sf.px));
        const int bar_gap = std::max(3, geo_.gap / 3), bar_h = std::max(3, static_cast<int>(3 * geo_.u));
        const int content = line_h(name_px) + status_h + bar_gap + bar_h;
        const int h = std::max(two_h_ + (sf.lines - 1) * line_h(sf.px), content + 2 * vpad);
        Item &it = add_row(Item::Job, h, true);
        it.index = static_cast<int>(r.id);
        const int top = std::max(vpad, (h - content) / 2);
        /* the thumbnail */
        lv_obj_t *tb = lv_obj_create(it.row);
        plain(tb);
        lv_obj_set_pos(tb, tx, std::max(vpad, (h - th) / 2));
        lv_obj_set_size(tb, tw, th);
        lv_obj_set_style_bg_color(tb, lv_color_hex(col::kThumb), 0);
        lv_obj_set_style_bg_opa(tb, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(tb, std::max(1, static_cast<int>(3 * geo_.u)), 0);
        for (const auto &p : thumbs_) {
            if (p.first != r.source || !p.second || p.second->w <= 0) continue;
            auto dsc = std::make_unique<lv_image_dsc_t>();
            std::memset(dsc.get(), 0, sizeof(lv_image_dsc_t));
            const Picture &pic = *p.second;
            dsc->header.magic = LV_IMAGE_HEADER_MAGIC;
            dsc->header.cf = pic.fmt == PixFmt::RGB565 ? LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_XRGB8888;
            dsc->header.w = static_cast<std::uint32_t>(pic.w);
            dsc->header.h = static_cast<std::uint32_t>(pic.h);
            dsc->header.stride = static_cast<std::uint32_t>(pic.stride);
            dsc->data = pic.px.data();
            dsc->data_size = static_cast<std::uint32_t>(pic.px.size());
            lv_image_cache_drop(dsc.get());
            lv_obj_t *img = lv_image_create(tb);
            lv_obj_remove_flag(img, LV_OBJ_FLAG_CLICKABLE);
            lv_image_set_src(img, dsc.get());
            lv_obj_set_pos(img, std::max(0, (tw - pic.w) / 2), std::max(0, (th - pic.h) / 2));
            pics_.push_back(p.second);
            dscs_.push_back(std::move(dsc));
            break;
        }
        lv_obj_t *nl = label(it.row, name_px, col::kWhite);
        lv_label_set_text(nl, r.name.c_str());
        lv_obj_set_size(nl, std::min(text_width_px(r.name, name_px) + 2, room), line_h(name_px));
        lv_label_set_long_mode(nl, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(nl, x0, top);
        const std::uint32_t head_rgb = r.failed ? col::kHot : r.running ? col::kGold : r.held || r.user_paused ? col::kWarn : col::kMuted;
        lv_obj_t *sl = label(it.row, sf.px, col::kMuted);
        lv_label_set_recolor(sl, true);
        std::string body = sf.lines > 1 && !sf.wrapped.empty() ? sf.wrapped : status;
        const bool plain_head = !(r.failed || r.running || r.held || r.user_paused); /* a waiting job's head is grey like its tail: no colour span */
        /* the head word coloured, the reason grey (a recolor span cannot cross a newline: the head is the first words, the wrap keeps it on one line) */
        const std::size_t cut = std::min(r.head.size(), body.size());
        const bool head_whole = body.compare(0, cut, r.head.substr(0, cut)) == 0 && body.find('\n') >= cut;
        if (head_whole && cut > 0 && !plain_head) body = "#" + hex6(head_rgb) + " " + body.substr(0, cut) + "#" + body.substr(cut);
        lv_label_set_text(sl, body.c_str());
        lv_obj_set_size(sl, room, status_h);
        lv_label_set_long_mode(sl, sf.lines > 1 ? LV_LABEL_LONG_MODE_WRAP : LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_pos(sl, x0, top + line_h(name_px));
        /* the thin bar: gold while it runs, grey while it is held; none for a job that has not started */
        {
            lv_obj_t *track = lv_obj_create(it.row);
            plain(track);
            lv_obj_set_pos(track, x0, top + line_h(name_px) + status_h + bar_gap);
            lv_obj_set_size(track, std::max(8, room), bar_h);
            lv_obj_set_style_radius(track, bar_h / 2, 0);
            lv_obj_set_style_bg_color(track, lv_color_hex(0x33383A), 0);
            lv_obj_set_style_bg_opa(track, (r.permille > 0 || r.running) ? LV_OPA_COVER : 90, 0);
            const int fill = std::max(0, std::min(room, room * r.permille / 1000));
            if (fill > 0) {
                lv_obj_t *f = lv_obj_create(track);
                plain(f);
                lv_obj_set_size(f, std::max(bar_h, fill), bar_h);
                lv_obj_set_style_radius(f, bar_h / 2, 0);
                lv_obj_set_style_bg_color(f, lv_color_hex(r.running ? col::kGold : col::kRadio), 0);
                lv_obj_set_style_bg_opa(f, LV_OPA_COVER, 0);
            }
        }
        if (show_tgt) {
            lv_obj_t *tl = label(it.row, t.value_px, col::kMuted);
            lv_label_set_text(tl, r.target.c_str());
            lv_obj_set_size(tl, tgt_w, line_h(t.value_px));
            lv_label_set_long_mode(tl, LV_LABEL_LONG_MODE_CLIP);
            lv_obj_set_pos(tl, right_edge - tgt_w, (h - line_h(t.value_px)) / 2);
        }
        chevron(it, pad_r);
        rule(it);
    }
    if (qview_.rows.empty()) {
        Item &it = add_row(Item::Note, one_h_, false);
        lv_obj_t *n = label(it.row, t.value_px, col::kMuted);
        lv_label_set_text(n, "No conversions.");
        lv_obj_set_size(n, list_w - pad - pad_r, line_h(t.value_px));
        lv_obj_set_pos(n, pad, (one_h_ - line_h(t.value_px)) / 2);
    }
    lv_obj_set_size(list_, geo_.list.w, list_h_);
}

/* ------------------------------------------------------------------------------------------------ the selection */

void ConvertPage::restyle()
{
    for (std::size_t i = 0; i < items_.size(); ++i) {
        Item &it = items_[i];
        if (!it.row) continue;
        const bool sel = static_cast<int>(i) == selected_ && it.actable && it.kind != Item::Convert;
        lv_obj_set_style_bg_opa(it.row, sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    }
    /* the Convert button: a white ring while it has the focus */
    if (bar_ && picker_) {
        const bool on_btn = selected_ >= 0 && selected_ < static_cast<int>(items_.size()) && items_[static_cast<std::size_t>(selected_)].kind == Item::Convert;
        const std::uint32_t n = lv_obj_get_child_count(bar_);
        for (std::uint32_t i = 0; i < n; ++i) {
            lv_obj_t *c = lv_obj_get_child(bar_, static_cast<int32_t>(i));
            if (lv_obj_has_flag(c, LV_OBJ_FLAG_CLICKABLE)) {
                lv_obj_set_style_border_width(c, on_btn ? std::max(2, geo_.radio_ring) : 0, 0);
                lv_obj_set_style_border_color(c, lv_color_hex(col::kWhite), 0);
            }
        }
    }
}

void ConvertPage::scroll_into_view(int index)
{
    if (index < 0 || index >= static_cast<int>(items_.size())) return;
    const Item &r = items_[static_cast<std::size_t>(index)];
    if (r.kind == Item::Convert) { /* the end of the list: the Convert button is pinned, nothing to scroll */
        return;
    }
    const int top = static_cast<int>(lv_obj_get_scroll_y(list_));
    int want_top = r.y;
    if (index > 0 && items_[static_cast<std::size_t>(index) - 1].kind == Item::Section) want_top = items_[static_cast<std::size_t>(index) - 1].y;
    if (r.h >= list_h_) want_top = r.y; /* a row as high as the list: its top, never its bottom */
    if (want_top < top || r.h >= list_h_) lv_obj_scroll_to_y(list_, want_top, LV_ANIM_OFF);
    else if (r.y + r.h > top + list_h_) lv_obj_scroll_to_y(list_, r.y + r.h - list_h_, LV_ANIM_OFF);
}

void ConvertPage::move(int delta)
{
    const int n = static_cast<int>(items_.size());
    for (int i = selected_ + delta; i >= 0 && i < n; i += delta) {
        if (!items_[static_cast<std::size_t>(i)].actable) continue;
        selected_ = i;
        restyle();
        scroll_into_view(i);
        return;
    }
}

int ConvertPage::selected_job() const
{
    if (picker_ || selected_ < 0 || selected_ >= static_cast<int>(items_.size())) return 0;
    const Item &it = items_[static_cast<std::size_t>(selected_)];
    return it.kind == Item::Job ? it.index : 0;
}

void ConvertPage::select_job(std::uint32_t id)
{
    for (std::size_t i = 0; i < items_.size(); ++i)
        if (items_[i].kind == Item::Job && items_[i].index == static_cast<int>(id)) {
            selected_ = static_cast<int>(i);
            restyle();
            scroll_into_view(selected_);
            return;
        }
}

void ConvertPage::fire(const ConvertAct &a)
{
    pending_.push_back(a); /* on the next cycle: the answer replaces the rows, and a row must not be deleted in its own event */
    if (!async_pending_) {
        async_pending_ = true;
        lv_async_call(async_cb, this);
    }
}

void ConvertPage::async_cb(void *p)
{
    auto *self = static_cast<ConvertPage *>(p);
    self->async_pending_ = false;
    std::vector<ConvertAct> acts;
    acts.swap(self->pending_);
    for (const ConvertAct &a : acts)
        if (self->act_) self->act_(a);
}

void ConvertPage::act_selected()
{
    if (selected_ < 0 || selected_ >= static_cast<int>(items_.size())) return;
    const Item &it = items_[static_cast<std::size_t>(selected_)];
    ConvertAct a;
    switch (it.kind) {
    case Item::Target:
        a.kind = ConvertAct::Target;
        a.index = it.index;
        break;
    case Item::Chips: { /* Enter on a two-choice row: the other choice (a dimmed one stays) */
        const int next = 1 - it.choice;
        if (next == 1 && model_.fast_dimmed && it.index == 0) return;
        if (next == 1 && model_.replace_dimmed && it.index == 1) return;
        a.kind = it.index == 0 ? ConvertAct::Speed : ConvertAct::Original;
        a.value = next == 1;
        break;
    }
    case Item::Convert:
        if (it.dimmed) return; /* dimmed: it takes the highlight and does nothing */
        a.kind = ConvertAct::Convert;
        break;
    case Item::Job:
        a.kind = ConvertAct::Job;
        a.index = it.index;
        break;
    case Item::PauseAll:
        a.kind = ConvertAct::PauseAll;
        break;
    default: return;
    }
    fire(a);
}

void ConvertPage::chips(int dir)
{
    if (selected_ < 0 || selected_ >= static_cast<int>(items_.size())) return;
    const Item &it = items_[static_cast<std::size_t>(selected_)];
    if (it.kind != Item::Chips) return;
    const int want = dir > 0 ? 1 : 0;
    if (want == it.choice) return;
    if (want == 1 && it.index == 0 && model_.fast_dimmed) return;
    if (want == 1 && it.index == 1 && model_.replace_dimmed) return;
    ConvertAct a;
    a.kind = it.index == 0 ? ConvertAct::Speed : ConvertAct::Original;
    a.value = want == 1;
    fire(a);
}

void ConvertPage::row_cb(lv_event_t *e)
{
    auto *self = static_cast<ConvertPage *>(lv_event_get_user_data(e));
    lv_obj_t *row = static_cast<lv_obj_t *>(lv_event_get_current_target(e));
    const int index = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(row)));
    if (index < 0 || index >= static_cast<int>(self->items_.size())) return;
    self->selected_ = index;
    self->restyle();
    if (self->items_[static_cast<std::size_t>(index)].kind == Item::Chips) return; /* its chips act, the row only takes the highlight */
    self->act_selected();
}

void ConvertPage::chip_cb(lv_event_t *e)
{
    auto *self = static_cast<ConvertPage *>(lv_event_get_user_data(e));
    const int v = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    const int which = v / 2, choice = v % 2;
    for (std::size_t i = 0; i < self->items_.size(); ++i)
        if (self->items_[i].kind == Item::Chips && self->items_[i].index == which) {
            self->selected_ = static_cast<int>(i);
            self->restyle();
            self->chips(choice == 1 ? 1 : -1);
            return;
        }
}

void ConvertPage::button_cb(lv_event_t *e)
{
    auto *self = static_cast<ConvertPage *>(lv_event_get_user_data(e));
    for (std::size_t i = 0; i < self->items_.size(); ++i)
        if (self->items_[i].kind == Item::Convert) {
            self->selected_ = static_cast<int>(i);
            self->restyle();
            if (!self->model_.can_convert) return; /* dimmed: it takes the highlight and does nothing */
            ConvertAct a;
            a.kind = ConvertAct::Convert;
            self->fire(a);
            return;
        }
}

} // namespace ui
} // namespace vhs
