/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the numeric edit page (see edit_page.hpp).
 */
#include "edit_page.hpp"

#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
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

lv_obj_t *label(lv_obj_t *parent, std::uint32_t rgb)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
    lv_label_set_text(l, "");
    return l;
}

void font(lv_obj_t *l, int px)
{
    lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
}

void box(lv_obj_t *o, const Rect &r)
{
    lv_obj_set_pos(o, r.x, r.y);
    lv_obj_set_size(o, r.w, r.h);
}

void opa(lv_obj_t *o, bool dim)
{
    lv_obj_set_style_opa(o, dim ? 115 : LV_OPA_COVER, 0); /* 45 % */
}

} // namespace

EditPage::EditPage(lv_obj_t *root, const Rect &panel, int target, int row, double u, const ListText &txt, EditActions act)
    : panel_(panel), target_(target), row_(row), u_(u), txt_(txt), act_(std::move(act))
{
    root_ = lv_obj_create(root);
    plain(root_);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
    panel_obj_ = lv_obj_create(root_);
    plain(panel_obj_);
    box(panel_obj_, panel_);
    lv_obj_set_style_bg_color(panel_obj_, lv_color_hex(col::kPanel), 0);
    lv_obj_set_style_bg_opa(panel_obj_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel_obj_, std::max(2, static_cast<int>(10 * u_)), 0);

    name_ = label(root_, col::kWhite);
    range_ = label(root_, col::kMuted);
    lv_obj_set_style_text_align(range_, LV_TEXT_ALIGN_RIGHT, 0);

    auto_row_ = lv_obj_create(root_);
    plain(auto_row_);
    lv_obj_add_flag(auto_row_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(auto_row_, lv_color_hex(0x202425), 0);
    lv_obj_set_style_bg_opa(auto_row_, LV_OPA_COVER, 0);
    lv_obj_add_event_cb(auto_row_, auto_cb, LV_EVENT_CLICKED, this);
    auto_label_ = label(auto_row_, col::kWhite);
    sw_ = lv_obj_create(auto_row_);
    plain(sw_);
    lv_obj_set_style_radius(sw_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(sw_, LV_OPA_COVER, 0);
    knob_ = lv_obj_create(sw_);
    plain(knob_);
    lv_obj_set_style_radius(knob_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(knob_, LV_OPA_COVER, 0);

    value_ = label(root_, col::kWhite);
    lv_obj_set_style_text_align(value_, LV_TEXT_ALIGN_CENTER, 0);
    for (int i = 0; i < 4; ++i) {
        btn_[i] = lv_obj_create(root_);
        plain(btn_[i]);
        lv_obj_add_flag(btn_[i], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(btn_[i], lv_color_hex(0x26292A), 0);
        lv_obj_set_style_bg_opa(btn_[i], LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(btn_[i], 1, 0);
        lv_obj_set_style_border_color(btn_[i], lv_color_hex(0xFFFFFF), 0);
        lv_obj_set_style_border_opa(btn_[i], 70, 0); /* the faint light outline of the other buttons (design QA, 2026-12-03) */
        lv_obj_set_user_data(btn_[i], reinterpret_cast<void *>(static_cast<std::intptr_t>(i)));
        lv_obj_add_event_cb(btn_[i], btn_cb, LV_EVENT_CLICKED, this);
        btn_lbl_[i] = label(btn_[i], col::kWhite);
    }
    track_ = lv_obj_create(root_);
    plain(track_);
    lv_obj_set_style_bg_color(track_, lv_color_hex(0x3A3F40), 0);
    lv_obj_set_style_bg_opa(track_, LV_OPA_COVER, 0);
    fill_ = lv_obj_create(root_);
    plain(fill_);
    lv_obj_set_style_bg_color(fill_, lv_color_hex(0x8C5C2B), 0);
    lv_obj_set_style_bg_opa(fill_, LV_OPA_COVER, 0);
    marker_ = lv_obj_create(root_);
    plain(marker_);
    lv_obj_set_style_bg_color(marker_, lv_color_hex(col::kGold), 0);
    lv_obj_set_style_bg_opa(marker_, LV_OPA_COVER, 0);
    minl_ = label(root_, col::kMuted);
    maxl_ = label(root_, col::kMuted);
    lv_obj_set_style_text_align(maxl_, LV_TEXT_ALIGN_RIGHT, 0);
    def_ = lv_obj_create(root_);
    plain(def_);
    lv_obj_add_flag(def_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(def_, lv_color_hex(col::kButton), 0);
    lv_obj_set_style_bg_opa(def_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(def_, 1, 0);
    lv_obj_set_style_border_color(def_, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_border_opa(def_, 70, 0);
    lv_obj_add_event_cb(def_, def_cb, LV_EVENT_CLICKED, this);
    def_lbl_ = label(def_, col::kText);
    pic_box_ = lv_obj_create(root_);
    plain(pic_box_);
    lv_obj_set_style_bg_color(pic_box_, lv_color_hex(col::kPicture), 0);
    lv_obj_set_style_bg_opa(pic_box_, LV_OPA_COVER, 0);
    lv_obj_set_style_clip_corner(pic_box_, true, 0);
    img_ = lv_image_create(pic_box_);
    lv_obj_remove_flag(img_, LV_OBJ_FLAG_CLICKABLE);
    caption_ = label(root_, col::kMuted);
    lv_obj_set_style_text_align(caption_, LV_TEXT_ALIGN_CENTER, 0);
    hints_ = label(root_, col::kMuted);
    if (std::getenv("VHS_FAKE") && std::getenv("VHS_DEBUG_EDIT")) {
        dbg_ = label(root_, 0x808080);
        font(dbg_, 10);
        lv_obj_set_pos(dbg_, panel_.x + 4, panel_.bottom() - 14);
    }
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

EditPage::~EditPage() = default;

void EditPage::show(bool on)
{
    shown_ = on;
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void EditPage::relayout()
{
    EditIn in;
    in.panel = panel_;
    in.target = target_;
    in.row = row_;
    in.u = u_;
    in.txt = txt_;
    in.has_auto = view_.has_auto;
    in.buttons = static_cast<int>(view_.buttons.size());
    in.long_range = view_.long_range;
    lay_ = edit_layout(in);
    const EditLayout &l = lay_;
    font(name_, l.name_px);
    box(name_, l.name);
    lv_obj_set_width(name_, l.name.w);
    lv_label_set_long_mode(name_, LV_LABEL_LONG_MODE_DOTS);
    font(range_, l.range_px);
    box(range_, l.range);
    lv_obj_set_style_text_align(range_, l.range_inline ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT, 0);
    if (view_.long_range) lv_label_set_long_mode(range_, LV_LABEL_LONG_MODE_DOTS); /* 0.6.0: one line, never wrapped under the number */
    font(auto_label_, l.auto_px);
    if (view_.has_auto) {
        box(auto_row_, l.auto_row);
        lv_obj_set_style_radius(auto_row_, std::max(4, static_cast<int>(8 * u_)), 0);
        const int sh = std::max(16, l.auto_row.h * 48 / 100), sw = sh * 185 / 100, kd = sh - std::max(4, sh * 24 / 100), m = (sh - kd) / 2;
        const int pad = std::max(8, static_cast<int>(16 * u_));
        lv_obj_set_size(sw_, sw, sh);
        lv_obj_set_pos(sw_, l.auto_row.w - pad - sw, (l.auto_row.h - sh) / 2);
        lv_obj_set_size(knob_, kd, kd);
        lv_obj_set_pos(knob_, view_.auto_on ? sw - kd - m : m, m);
        lv_obj_set_pos(auto_label_, pad, (l.auto_row.h - l.auto_px * 5 / 4) / 2);
        lv_obj_remove_flag(auto_row_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(auto_row_, LV_OBJ_FLAG_HIDDEN);
    }
    font(value_, l.value_px);
    box(value_, l.value);
    const int nb = static_cast<int>(view_.buttons.size());
    for (int i = 0; i < 4; ++i) {
        if (i < nb) {
            box(btn_[i], l.btn[i]);
            lv_obj_set_style_radius(btn_[i], std::max(6, static_cast<int>(10 * u_)), 0);
            {
                /* the label's size: the largest that fits the button (a 79 px button holds "-500" at 30 px, not at 43), by the shared
                 * fit down to the small text's size */
                std::string widest;
                for (const std::string &t : view_.buttons)
                    if (t.size() > widest.size()) widest = t;
                font(btn_lbl_[i], fit_text_px(widest, l.btn_px, txt_.small_px, l.btn[i].w - 2 * std::max(2, l.btn[i].w / 10) + 2));
            }
            lv_obj_remove_flag(btn_[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(btn_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    const bool bar = l.show_bar;
    for (lv_obj_t *o : {track_, fill_, marker_}) {
        if (bar) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_style_radius(track_, l.bar_h / 2, 0);
    lv_obj_set_style_radius(fill_, l.bar_h / 2, 0);
    lv_obj_set_style_radius(marker_, l.marker_w / 2, 0);
    if (bar) box(track_, l.bar);
    font(minl_, l.small_px);
    font(maxl_, l.small_px);
    for (lv_obj_t *o : {minl_, maxl_}) {
        if (l.show_minmax) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    if (l.show_minmax) {
        box(minl_, l.minlab);
        box(maxl_, l.maxlab);
    }
    box(def_, l.def);
    lv_obj_set_style_radius(def_, std::max(6, static_cast<int>(10 * u_)), 0);
    font(def_lbl_, l.def_px);
    lv_label_set_text(def_lbl_, "Default");
    lv_obj_center(def_lbl_);
    if (l.show_pic) {
        box(pic_box_, l.pic);
        lv_obj_set_style_radius(pic_box_, std::max(3, static_cast<int>(6 * u_)), 0);
        lv_obj_remove_flag(pic_box_, LV_OBJ_FLAG_HIDDEN);
        font(caption_, l.small_px);
        box(caption_, l.caption);
        lv_label_set_text(caption_, "Live picture");
        lv_obj_remove_flag(caption_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(pic_box_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(caption_, LV_OBJ_FLAG_HIDDEN);
    }
    if (l.show_hints) {
        font(hints_, l.hint_px);
        box(hints_, l.hints);
        lv_label_set_text(hints_, "- / + : a step\nUp / Down: a big step\nEsc: back");
        lv_obj_remove_flag(hints_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(hints_, LV_OBJ_FLAG_HIDDEN);
    }
    shape_auto_ = view_.has_auto ? 1 : 0;
    shape_btn_ = nb;
    shape_long_ = view_.long_range ? 1 : 0;
    laid_ = true;
    {
        /* fix round 1 (design QA, 2026-12-13): the small texts against the CAPTION token, in the log of every size */
        std::string widest;
        for (const std::string &t : view_.buttons)
            if (t.size() > widest.size()) widest = t;
        const int bpx = nb > 0 ? fit_text_px(widest, l.btn_px, txt_.small_px, l.btn[0].w - 2 * std::max(2, l.btn[0].w / 10) + 2) : 0;
        std::fprintf(stderr, "[vhs] edit page: panel %dx%d, name %d px, range %d px, min / max and caption %d px, hints %d px%s, step labels %d px, "
                             "Default %d px, Auto %d px; CAPTION %d px\n",
                     panel_.w, panel_.h, l.name_px, l.range_px, l.small_px, l.hint_px, l.show_hints ? "" : " (not shown)", bpx, l.def_px,
                     l.auto_px, txt_.small_px);
    }
    focus_ = std::max(0, std::min(focus_, static_cast<int>(focus_items().size()) - 1)); /* another shape: the focus stays in range */
    paint_focus();
}

void EditPage::set(const EditView &v)
{
    view_ = v;
    const int nb = static_cast<int>(v.buttons.size());
    if (!laid_ || shape_auto_ != (v.has_auto ? 1 : 0) || shape_btn_ != nb || shape_long_ != (v.long_range ? 1 : 0)) relayout();
    const EditLayout &l = lay_;
    lv_label_set_text(name_, v.title.c_str());
    lv_label_set_text(range_, v.range.c_str());
    if (l.range_inline) {
        /* The name keeps priority (design QA D-18: "White b..."): the range stays at its CAPTION size and the name gives way, by the
         * shared fit, down to the list's value size; the name is cut with dots only when even that is not enough. */
        const int rpx = l.range_px;
        const int rw = text_width_px(v.range, rpx);
        const int room = std::max(8, l.name.w - rw - std::max(6, rpx));
        const int npx = fit_text_px(v.title, l.name_px, txt_.label_floor(), room);
        font(name_, npx);
        font(range_, rpx);
        lv_obj_set_width(name_, room);
        lv_obj_set_pos(range_, l.range.x + l.range.w - rw - 2, l.name.y + std::max(0, (l.name.h - rpx * 5 / 4) / 2)); /* the label is as wide as its text: boxes never overlap */
        lv_obj_set_size(range_, rw + 2, rpx * 5 / 4);
    } else {
        font(name_, fit_text_px(v.title, l.name_px, txt_.label_floor(), l.name.w));
    }
    lv_label_set_text(auto_label_, "Auto");
    lv_obj_set_style_bg_color(sw_, lv_color_hex(v.auto_on ? col::kGold : 0x3A3F40), 0);
    lv_obj_set_style_bg_color(knob_, lv_color_hex(v.auto_on ? col::kGoldInk : col::kMuted), 0);
    if (v.has_auto) {
        const int sw = lv_obj_get_width(sw_), kd = lv_obj_get_width(knob_), m = (lv_obj_get_height(sw_) - kd) / 2;
        lv_obj_set_pos(knob_, v.auto_on ? sw - kd - m : m, m);
    }
    lv_label_set_text(value_, v.value.c_str());
    lv_obj_set_width(value_, l.value.w);
    lv_obj_set_pos(value_, l.value.x, l.value.y + std::max(0, (l.value.h - l.value_px * 5 / 4) / 2));
    for (int i = 0; i < nb; ++i) {
        lv_label_set_text(btn_lbl_[i], v.buttons[static_cast<std::size_t>(i)].c_str());
        lv_obj_center(btn_lbl_[i]);
    }
    lv_label_set_text(minl_, v.min_text.c_str());
    lv_label_set_text(maxl_, v.max_text.c_str());
    if (l.show_bar) {
        const double f = std::max(0.0, std::min(1.0, v.frac));
        const int fw = static_cast<int>(f * l.bar.w);
        lv_obj_set_pos(fill_, l.bar.x, l.bar.y);
        lv_obj_set_size(fill_, std::max(l.bar_h, fw), l.bar.h);
        lv_obj_set_pos(marker_, l.bar.x + std::max(0, std::min(l.bar.w - l.marker_w, fw - l.marker_w / 2)), l.marker_hint.y);
        lv_obj_set_size(marker_, l.marker_w, l.marker_h);
    }
    style_dim();
}

std::vector<EditPage::FItem> EditPage::focus_items() const
{
    std::vector<FItem> v;
    const int nb = std::min(4, static_cast<int>(view_.buttons.size()));
    for (int i = 0; i < nb; ++i) v.push_back(FItem{FKind::Step, i, btn_[i]});
    v.push_back(FItem{FKind::Number, 0, value_});
    if (view_.has_auto) v.push_back(FItem{FKind::Auto, 0, auto_row_});
    v.push_back(FItem{FKind::Default, 0, def_});
    return v;
}

void EditPage::paint_focus()
{
    const std::vector<FItem> items = focus_items();
    for (lv_obj_t *o : {btn_[0], btn_[1], btn_[2], btn_[3], value_, auto_row_, def_}) lv_obj_set_style_outline_width(o, 0, 0);
    if (!focus_shown_ || focus_ < 0 || focus_ >= static_cast<int>(items.size())) return;
    lv_obj_t *o = items[static_cast<std::size_t>(focus_)].obj;
    /* the app's focus ring (the Capture page's buttons): 2 px in the text colour */
    lv_obj_set_style_outline_color(o, lv_color_hex(col::kText), 0);
    lv_obj_set_style_outline_width(o, 2, 0);
    lv_obj_set_style_outline_pad(o, items[static_cast<std::size_t>(focus_)].kind == FKind::Number ? 2 : 0, 0);
}

void EditPage::reset_focus()
{
    const std::vector<FItem> items = focus_items();
    focus_ = 0;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].kind == FKind::Number) focus_ = static_cast<int>(i);
    focus_shown_ = false;
    paint_focus();
}

void EditPage::focus_move(int dir)
{
    const int n = static_cast<int>(focus_items().size());
    if (n <= 0) return;
    focus_ = ((std::max(0, std::min(n - 1, focus_)) + dir) % n + n) % n; /* the first Tab leaves the number for Auto / Default */
    focus_shown_ = true;
    paint_focus();
}

bool EditPage::focus_on_number() const
{
    const std::vector<FItem> items = focus_items();
    return focus_ >= 0 && focus_ < static_cast<int>(items.size()) && items[static_cast<std::size_t>(focus_)].kind == FKind::Number;
}

bool EditPage::focus_press()
{
    const std::vector<FItem> items = focus_items();
    if (focus_ < 0 || focus_ >= static_cast<int>(items.size())) return false;
    const FItem &it = items[static_cast<std::size_t>(focus_)];
    switch (it.kind) {
    case FKind::Step: { /* the same rule as a tap: greyed, or at the end of the range, it does nothing */
        const std::size_t i = static_cast<std::size_t>(it.index);
        if (view_.enabled && act_.step && (i >= view_.button_on.size() || view_.button_on[i])) act_.step(it.index);
        return true;
    }
    case FKind::Auto:
        if (act_.toggle_auto) act_.toggle_auto();
        return true;
    case FKind::Default:
        if (view_.enabled && act_.reset) act_.reset();
        return true;
    case FKind::Number:
        break;
    }
    return false;
}

void EditPage::hide_focus()
{
    if (!focus_shown_) return;
    focus_shown_ = false;
    paint_focus();
}

void EditPage::style_dim()
{
    const bool dim = !view_.enabled;
    if (dbg_) {
        std::string bits;
        for (std::size_t i = 0; i < view_.buttons.size(); ++i) bits += (!dim && (i >= view_.button_on.size() || view_.button_on[i])) ? '1' : '0';
        const std::string t = std::string("edit ") + (dim ? "greyed" : "live") + " buttons " + bits;
        if (t != dbg_text_) {
            dbg_text_ = t;
            lv_label_set_text(dbg_, t.c_str());
        }
    }
    opa(value_, dim);
    for (lv_obj_t *o : {track_, fill_, marker_, minl_, maxl_, def_}) opa(o, dim);
    for (std::size_t i = 0; i < view_.buttons.size() && i < 4; ++i)
        opa(btn_[i], dim || (i < view_.button_on.size() && !view_.button_on[i]));
}

void EditPage::show_picture(const Picture &p)
{
    if (!lay_.show_pic || p.w <= 0 || p.h <= 0) return;
    const Rect at = place_in_box(p.w, p.h, lay_.pic.w, lay_.pic.h);
    std::memset(&dsc_, 0, sizeof dsc_);
    dsc_.header.magic = LV_IMAGE_HEADER_MAGIC;
    dsc_.header.cf = p.fmt == PixFmt::RGB565 ? LV_COLOR_FORMAT_RGB565 : LV_COLOR_FORMAT_XRGB8888;
    dsc_.header.w = static_cast<std::uint32_t>(p.w);
    dsc_.header.h = static_cast<std::uint32_t>(p.h);
    dsc_.header.stride = static_cast<std::uint32_t>(p.stride);
    dsc_.data = p.px.data();
    dsc_.data_size = static_cast<std::uint32_t>(p.px.size());
    lv_image_cache_drop(&dsc_);
    lv_image_set_src(img_, &dsc_);
    if (lv_obj_get_x(img_) != at.x || lv_obj_get_y(img_) != at.y) lv_obj_set_pos(img_, at.x, at.y);
}

void EditPage::btn_cb(lv_event_t *e)
{
    auto *self = static_cast<EditPage *>(lv_event_get_user_data(e));
    const int i = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    self->hide_focus(); /* a tap: the key ring goes */
    if (self->view_.enabled && self->act_.step && (i >= static_cast<int>(self->view_.button_on.size()) || self->view_.button_on[static_cast<std::size_t>(i)]))
        self->act_.step(i);
}

void EditPage::auto_cb(lv_event_t *e)
{
    auto *self = static_cast<EditPage *>(lv_event_get_user_data(e));
    self->hide_focus();
    if (self->act_.toggle_auto) self->act_.toggle_auto();
}

void EditPage::def_cb(lv_event_t *e)
{
    auto *self = static_cast<EditPage *>(lv_event_get_user_data(e));
    self->hide_focus();
    if (self->view_.enabled && self->act_.reset) self->act_.reset(); /* dimmed (Auto on): it is already the default */
}

} // namespace ui
} // namespace vhs
