/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: full-screen playback (see fullscreen_page.hpp).
 */
#include "fullscreen_page.hpp"

#include "app.hpp"
#include "core/scenes/index.hpp"
#include "theme.hpp"

#include "cp0_ui_metrics_lvgl.h"
#include "lvgl/src/misc/cache/instance/lv_image_cache.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace vhs {
namespace ui {
namespace {

constexpr int kIdClose = 0, kIdBack = 1, kIdPlay = 2, kIdFwd = 3, kIdMinus = 4, kIdPlus = 5, kIdWindow = 6;
constexpr lv_opa_t kShade = 205;   /* the bands' strongest side: the canvas's rgba(0,0,0,.8) */
constexpr lv_opa_t kShadeTop = 191; /* rgba(0,0,0,.75) */
constexpr lv_opa_t kBtnOpa = 153;  /* rgba(0,0,0,.6) */

void plain(lv_obj_t *o)
{
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
}

void place(lv_obj_t *o, const Rect &r)
{
    lv_obj_set_pos(o, r.x, r.y);
    lv_obj_set_size(o, r.w, r.h);
}

void set_text(lv_obj_t *l, const std::string &t)
{
    if (std::strcmp(lv_label_get_text(l), t.c_str()) != 0) lv_label_set_text(l, t.c_str());
}

} // namespace

lv_obj_t *FullscreenPage::label(lv_obj_t *parent, int px, std::uint32_t rgb)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_remove_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(rgb), 0);
    lv_label_set_text(l, "");
    return l;
}

lv_obj_t *FullscreenPage::button(lv_obj_t *parent, const Rect &r, const char *text, int px, bool primary, int id)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    place(b, r);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(b, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(b, primary ? lv_color_hex(col::kPrimary) : lv_color_black(), 0);
    lv_obj_set_style_bg_opa(b, primary ? LV_OPA_COVER : kBtnOpa, 0);
    lv_obj_set_style_radius(b, geo_.radius, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(col::kButtonPressed), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_STATE_PRESSED);
    /* a faint light outline (the owner, 2026-12-03): the button keeps its shape over the black letterbox bars, where the 60 % black of
     * its face shows nothing; one width for every button, from the canvas unit */
    lv_obj_set_style_border_width(b, std::max(1, static_cast<int>(geo_.u + 0.5)), 0);
    lv_obj_set_style_border_color(b, lv_color_white(), 0);
    lv_obj_set_style_border_opa(b, 70, 0);
    lv_obj_t *l = label(b, px, col::kWhite);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<std::intptr_t>(id)));
    lv_obj_add_event_cb(b, button_cb, LV_EVENT_CLICKED, this);
    return b;
}

FullscreenPage::FullscreenPage(lv_obj_t *screen, const FullscreenLayout &geo, FullscreenActions act)
    : geo_(geo), act_(std::move(act))
{
    root_ = lv_obj_create(screen);
    plain(root_);
    place(root_, geo_.picture);
    lv_obj_set_style_bg_color(root_, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(root_, LV_OPA_COVER, 0);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_CLICKABLE); /* a touch anywhere shows the overlay (R-7) */
    /* PRESSING: sent at the press and while the finger stays (the overlay stays too); the picture layer is not a control */
    lv_obj_add_event_cb(root_, layer_cb, LV_EVENT_PRESSING, this);
    img_ = lv_image_create(root_);
    lv_obj_remove_flag(img_, LV_OBJ_FLAG_CLICKABLE);
    if (std::getenv("VHS_FAKE") && std::getenv("VHS_DEBUG_PICTURE")) {
        /* a test hook: the harness cannot read pixels, so the size of the picture on the layer is a label it can `expect` */
        dbg_ = label(root_, 10, 0x808080);
        lv_obj_set_pos(dbg_, 2, std::max(0, geo_.picture.h - 16));
    }

    ov_ = lv_obj_create(root_);
    plain(ov_);
    place(ov_, geo_.picture);
    /* the shades: the canvas's gradients (black, from .75 at the top edge / .8 at the bottom edge to clear) */
    top_shade_ = lv_obj_create(ov_);
    plain(top_shade_);
    place(top_shade_, geo_.top_band);
    lv_obj_set_style_bg_opa(top_shade_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(top_shade_, lv_color_black(), 0);
    lv_obj_set_style_bg_grad_color(top_shade_, lv_color_black(), 0);
    lv_obj_set_style_bg_grad_dir(top_shade_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(top_shade_, kShadeTop, 0);
    lv_obj_set_style_bg_grad_opa(top_shade_, LV_OPA_TRANSP, 0);
    bottom_shade_ = lv_obj_create(ov_);
    plain(bottom_shade_);
    place(bottom_shade_, geo_.bottom_band);
    lv_obj_set_style_bg_opa(bottom_shade_, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(bottom_shade_, lv_color_black(), 0);
    lv_obj_set_style_bg_grad_color(bottom_shade_, lv_color_black(), 0);
    lv_obj_set_style_bg_grad_dir(bottom_shade_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_main_opa(bottom_shade_, 70, 0);
    lv_obj_set_style_bg_grad_opa(bottom_shade_, kShade, 0);

    name_ = label(ov_, geo_.name_px, col::kWhite);
    place(name_, geo_.name);
    lv_label_set_long_mode(name_, LV_LABEL_LONG_MODE_DOTS);

    /* the seek bar: the track, the gold fill, the knob, and a touch box (ROW high at least) over it */
    track_ = lv_obj_create(ov_);
    plain(track_);
    place(track_, geo_.bar);
    lv_obj_set_style_radius(track_, geo_.bar.h / 2, 0);
    lv_obj_set_style_bg_color(track_, lv_color_hex(col::kButton), 0);
    lv_obj_set_style_bg_opa(track_, LV_OPA_COVER, 0);
    fill_ = lv_obj_create(track_);
    plain(fill_);
    lv_obj_set_pos(fill_, 0, 0);
    lv_obj_set_size(fill_, 0, geo_.bar.h);
    lv_obj_set_style_radius(fill_, geo_.bar.h / 2, 0);
    lv_obj_set_style_bg_color(fill_, lv_color_hex(col::kAccent), 0);
    lv_obj_set_style_bg_opa(fill_, LV_OPA_COVER, 0);
    knob_ = lv_obj_create(ov_);
    plain(knob_);
    lv_obj_set_size(knob_, geo_.knob, geo_.knob);
    lv_obj_set_style_radius(knob_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(knob_, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(knob_, LV_OPA_COVER, 0);
    hit_ = lv_obj_create(ov_);
    plain(hit_);
    lv_obj_add_flag(hit_, LV_OBJ_FLAG_CLICKABLE);
    place(hit_, geo_.bar_hit);
    lv_obj_add_event_cb(hit_, bar_cb, LV_EVENT_ALL, this);
    scrub_.set_bar(geo_.bar.x, geo_.bar.w);
    /* the times lie inside the touch box and are its children: a touch on them is a touch on the bar */
    auto rel = [this](const Rect &r) { return Rect{r.x - geo_.bar_hit.x, r.y - geo_.bar_hit.y, r.w, r.h}; };
    t_left_ = label(hit_, geo_.time_px, col::kText);
    place(t_left_, rel(geo_.time_left));
    t_right_ = label(hit_, geo_.time_px, col::kText); /* light, not the canvas grey: a bright picture lies under the band */
    place(t_right_, rel(geo_.time_right));
    lv_obj_set_style_text_align(t_right_, LV_TEXT_ALIGN_RIGHT, 0);

    /* the controls */
    close_ = button(ov_, geo_.close, "", geo_.close_px, false, kIdClose);
    /* the canvas's cross, drawn: the font has no multiplication sign */
    {
        const int d = std::max(6, geo_.close_px * 6 / 10), cx = geo_.close.w / 2, cy = geo_.close.h / 2, h = d / 2;
        cross_a_[0] = {static_cast<lv_value_precise_t>(cx - h), static_cast<lv_value_precise_t>(cy - h)};
        cross_a_[1] = {static_cast<lv_value_precise_t>(cx + h), static_cast<lv_value_precise_t>(cy + h)};
        cross_b_[0] = {static_cast<lv_value_precise_t>(cx - h), static_cast<lv_value_precise_t>(cy + h)};
        cross_b_[1] = {static_cast<lv_value_precise_t>(cx + h), static_cast<lv_value_precise_t>(cy - h)};
        lv_obj_t *ls[2] = {lv_line_create(close_), lv_line_create(close_)};
        lv_point_precise_t *pts[2] = {cross_a_, cross_b_};
        for (int i = 0; i < 2; ++i) {
            lv_obj_remove_flag(ls[i], LV_OBJ_FLAG_CLICKABLE);
            lv_line_set_points(ls[i], pts[i], 2);
            lv_obj_set_style_line_width(ls[i], std::max(2, geo_.close_px / 8), 0);
            lv_obj_set_style_line_color(ls[i], lv_color_white(), 0);
            lv_obj_set_style_line_rounded(ls[i], true, 0);
        }
    }
    lv_obj_set_ext_click_area(close_, geo_.close_ext);
    back_ = button(ov_, geo_.back, "-5 s", geo_.btn_px, false, kIdBack);
    play_ = button(ov_, geo_.play, "Pause", geo_.play_px, true, kIdPlay);
    play_text_ = lv_obj_get_child(play_, 0);
    fwd_ = button(ov_, geo_.fwd, "+5 s", geo_.btn_px, false, kIdFwd);
    minus_ = button(ov_, geo_.minus, "-", geo_.pm_px, false, kIdMinus);
    plus_ = button(ov_, geo_.plus, "+", geo_.pm_px, false, kIdPlus);
    window_ = button(ov_, geo_.window, "Window", geo_.btn_px, false, kIdWindow);
    level_main_ = label(ov_, geo_.level_px, col::kWhite);
    place(level_main_, geo_.level_main);
    lv_obj_set_style_text_align(level_main_, LV_TEXT_ALIGN_CENTER, 0);
    level_sub_ = label(ov_, geo_.sub_px, 0xBBBBBB);
    place(level_sub_, geo_.level_sub);
    lv_obj_set_style_text_align(level_sub_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(level_sub_, LV_LABEL_LONG_MODE_DOTS);
    toast_ = std::make_unique<Toast>(ov_, geo_.toast, geo_.toast_px, nullptr);
    place_knob(0, 0);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

FullscreenPage::~FullscreenPage()
{
    if (img_ && lv_obj_is_valid(img_)) lv_image_set_src(img_, nullptr);
}

void FullscreenPage::layer_cb(lv_event_t *e)
{
    auto *self = static_cast<FullscreenPage *>(lv_event_get_user_data(e));
    if (self->act_.input) self->act_.input();
}

void FullscreenPage::button_cb(lv_event_t *e)
{
    auto *self = static_cast<FullscreenPage *>(lv_event_get_user_data(e));
    const int id = static_cast<int>(reinterpret_cast<std::intptr_t>(lv_obj_get_user_data(static_cast<lv_obj_t *>(lv_event_get_current_target(e)))));
    if (self->act_.input) self->act_.input();
    if (id == kIdClose || id == kIdWindow) {
        if (self->act_.close) self->act_.close();
    } else if (id == kIdBack) {
        if (self->act_.back) self->act_.back();
    } else if (id == kIdPlay) {
        if (self->act_.toggle) self->act_.toggle();
    } else if (id == kIdFwd) {
        if (self->act_.fwd) self->act_.fwd();
    } else if (id == kIdMinus) {
        if (self->act_.minus) self->act_.minus();
    } else if (id == kIdPlus) {
        if (self->act_.plus) self->act_.plus();
    }
}

void FullscreenPage::bar_cb(lv_event_t *e)
{
    auto *self = static_cast<FullscreenPage *>(lv_event_get_user_data(e));
    const lv_event_code_t code = lv_event_get_code(e);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    lv_indev_t *in = lv_indev_active();
    lv_point_t p{};
    if (in) lv_indev_get_point(in, &p);
    if (self->act_.input) self->act_.input(); /* the overlay stays while the finger is on the bar */
    if (code == LV_EVENT_PRESSED) {
        self->scrub_.press(p.x);
    } else if (code == LV_EVENT_PRESSING) {
        if (self->scrub_.active()) self->scrub_.move(p.x);
    } else if (code == LV_EVENT_RELEASED) {
        double frac = 0;
        if (self->scrub_.release(p.x, frac) && self->act_.seek && self->total_ > 0)
            self->act_.seek(static_cast<std::int64_t>(frac * static_cast<double>(self->total_) + 0.5));
        return; /* the knob stays at the target until the next update shows where the movie is */
    } else {
        self->scrub_.cancel();
        return;
    }
    /* the knob and the elapsed time follow the finger; nothing seeks until the release (one seek per gesture) */
    const std::int64_t ms = static_cast<std::int64_t>(self->scrub_.target_ms(static_cast<std::uint64_t>(std::max<std::int64_t>(0, self->total_))));
    self->place_knob(ms, self->total_);
    set_text(self->t_left_, duration_text(ms));
}

void FullscreenPage::place_knob(std::int64_t ms, std::int64_t total)
{
    if (ms < 0) ms = 0;
    const int x = seek_x_of(geo_.bar, ms, total);
    lv_obj_set_size(fill_, std::max(0, x - geo_.bar.x), geo_.bar.h);
    lv_obj_set_pos(knob_, x - geo_.knob / 2, geo_.bar.y + geo_.bar.h / 2 - geo_.knob / 2);
}

void FullscreenPage::show(bool on)
{
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    if (!on) {
        scrub_.cancel();
        clear_picture();
    }
}

bool FullscreenPage::shown() const
{
    return !lv_obj_has_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

void FullscreenPage::set_overlay(bool on)
{
    if (on == overlay_on_) return;
    overlay_on_ = on;
    if (on) lv_obj_remove_flag(ov_, LV_OBJ_FLAG_HIDDEN);
    else {
        lv_obj_add_flag(ov_, LV_OBJ_FLAG_HIDDEN);
        scrub_.cancel();
    }
}

void FullscreenPage::update(const PlaybackView &v, const Notice &notice, bool flash)
{
    set_text(play_text_, v.playing ? "Pause" : "Play");
    set_text(name_, v.title);
    std::string main;
    if (flash && v.sys_volume >= 0) main = v.sys_mute ? "Mute" : std::to_string(v.sys_volume) + "%";
    else if (v.volume >= 0) main = std::to_string(v.volume) + "%";
    else main = "Volume";
    set_text(level_main_, main);
    std::string sub = v.output;
    if (v.volume >= 0 && !v.volume_note.empty() && !flash) sub += (sub.empty() ? "" : ", ") + v.volume_note; /* raised at its first use */
    set_text(level_sub_, sub);
    total_ = std::max<std::int64_t>(0, v.duration_ms);
    if (!scrub_.active()) {
        place_knob(v.pos_ms, total_);
        set_text(t_left_, duration_text(v.pos_ms));
    }
    set_text(t_right_, duration_text(v.duration_ms));
    toast_->set(notice);
}

void FullscreenPage::show_picture(const Picture &p)
{
    if (p.w <= 0 || p.h <= 0) return;
    const Rect at = place_in_box(p.w, p.h, geo_.picture.w, geo_.picture.h);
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
    have_picture_ = true;
    if (dbg_) set_text(dbg_, "pic " + std::to_string(p.w) + "x" + std::to_string(p.h));
}

void FullscreenPage::clear_picture()
{
    if (have_picture_) lv_image_set_src(img_, nullptr);
    have_picture_ = false;
    if (dbg_) set_text(dbg_, "");
}

} // namespace ui
} // namespace vhs
