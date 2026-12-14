/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.7.0: Screen off during the run, the UI side (core/screen/screen_off.hpp; the controller's part is controller_screen.cpp).
 *
 * The black cover: a full-screen, fully opaque black object on the display's top layer, over everything VHS draws (the header and the
 * status strip included), clickable so that a press while it shows lands on it and on nothing under it (the launcher's report 064,
 * section 2.5). It shows when the controller switches the screen off and stays up until the launcher confirms the light is back
 * (the frame timer polls the answer; after the worker's tries fail it goes anyway) and the waking finger lifts; once the black frame
 * is on the panel the drawing is frozen (the display marks nothing), thawed and repainted on the way back (Vinyl's BlankCover). Every
 * press and release of the display's pointers goes to the controller (the idle time, the wake), and every key through the toolkit's key
 * filter: a key that only wakes the screen is swallowed there (no LV_EVENT_KEYBOARD, no keypad group: Enter cannot press a focused
 * button), the volume, mute and media keys go on.
 */
#include "vhs_app.hpp"

#include "app.hpp"
#include "core/live/clock.hpp"

#include "keyboard_input.h"

#include <cstdio>
#include <cstdlib>

namespace vhs {
namespace ui {
namespace {

std::int64_t now_ms()
{
    return mono_us() / 1000;
}

/* the key filter is a plain function: the app it serves, and the filter that was there before it (chained) */
VhsApp *s_screen_app = nullptr;
cp0_keyboard_key_filter_t s_prev_filter = nullptr;

} // namespace

void VhsApp::screen_view_init()
{
    lv_obj_t *top = lv_display_get_layer_top(display_);
    if (top) {
        screen_cover_ = lv_obj_create(top);
        lv_obj_remove_style_all(screen_cover_);
        lv_obj_add_flag(screen_cover_, LV_OBJ_FLAG_CLICKABLE); /* it eats the presses (no handler: nothing acts on them) */
        lv_obj_remove_flag(screen_cover_, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_remove_flag(screen_cover_, LV_OBJ_FLAG_CLICK_FOCUSABLE);
        lv_obj_set_pos(screen_cover_, 0, 0);
        lv_obj_set_size(screen_cover_, lv_pct(100), lv_pct(100));
        lv_obj_set_style_bg_color(screen_cover_, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(screen_cover_, LV_OPA_COVER, 0);
        lv_obj_add_flag(screen_cover_, LV_OBJ_FLAG_HIDDEN);
        if (std::getenv("VHS_FAKE")) {
            /* the scenes: a one-pixel label in the cover's last corner, black on black, that the harness can find ("expect text") */
            lv_obj_t *d = lv_label_create(screen_cover_);
            lv_obj_set_style_text_color(d, lv_color_black(), 0);
            lv_label_set_long_mode(d, LV_LABEL_LONG_MODE_CLIP);
            lv_label_set_text(d, "screen off");
            lv_obj_set_size(d, 1, 1);
            lv_obj_align(d, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
        }
    }
    for (lv_indev_t *in = lv_indev_get_next(nullptr); in; in = lv_indev_get_next(in)) {
        if (lv_indev_get_type(in) != LV_INDEV_TYPE_POINTER) continue;
        lv_display_t *idisp = lv_indev_get_display(in);
        if (idisp && idisp != display_) continue; /* another display's pointer (the compat display, a PDA band) */
        lv_indev_add_event_cb(in, screen_touch_cb, LV_EVENT_PRESSED, this);
        lv_indev_add_event_cb(in, screen_touch_cb, LV_EVENT_RELEASED, this);
        screen_indevs_.push_back(in);
    }
    s_prev_filter = cp0_keyboard_get_key_filter();
    s_screen_app = this;
    cp0_keyboard_set_key_filter(&VhsApp::screen_key_filter);
}

void VhsApp::screen_view_teardown()
{
    for (lv_indev_t *in : screen_indevs_) lv_indev_remove_event_cb_with_user_data(in, screen_touch_cb, this);
    screen_indevs_.clear();
    if (s_screen_app == this) {
        s_screen_app = nullptr; /* a filter chained on top of this one (the lifecycle helper's) still calls it: it then only passes keys on */
        if (cp0_keyboard_get_key_filter() == &VhsApp::screen_key_filter) {
            cp0_keyboard_set_key_filter(s_prev_filter);
            s_prev_filter = nullptr;
        }
    }
    if (screen_blank_.frozen() && display_) lv_display_enable_invalidation(display_, true); /* a freeze is never left behind */
    screen_blank_ = BlankCover();
    if (screen_cover_ && lv_obj_is_valid(screen_cover_)) lv_obj_delete(screen_cover_);
    screen_cover_ = nullptr;
}

int VhsApp::screen_key_filter(const key_item *item)
{
    VhsApp *self = s_screen_app;
    if (item && self && self->ctl_) {
        const bool swallow = self->ctl_->screen_key(item->key_code, item->key_state, now_ms());
        self->screen_sync(true);
        if (swallow) return 1;
    }
    return s_prev_filter ? s_prev_filter(item) : 0;
}

void VhsApp::screen_touch_cb(lv_event_t *e)
{
    auto *self = static_cast<VhsApp *>(lv_event_get_user_data(e));
    if (!self || !self->ctl_) return;
    self->ctl_->screen_touch(lv_event_get_code(e) == LV_EVENT_PRESSED, now_ms());
    self->screen_sync(true);
}

bool VhsApp::screen_in_front() const
{
    if (cdk::hidden() || view_ != View::Capture || dlg_ || text_dlg_) return false;
    for (const BehindDialog *d : {behind_.get(), leave_.get(), tl_saved_.get(), tl_leave_.get()})
        if (d && d->shown()) return false;
    return true;
}

void VhsApp::screen_sync(bool from_input)
{
    if (!screen_cover_ || !ctl_) return;
    const bool covered = ctl_->screen_covered();
    if (from_input && covered) return; /* a touch or a key only ever takes the cover away; it is shown and frozen by the status timer */
    const BlankCover::Step st = screen_blank_.update(covered, cdk::hidden());
    if (st.show) {
        lv_obj_remove_flag(screen_cover_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(screen_cover_);
        std::fprintf(stderr, "[vhs] screen: the black cover is up\n");
    }
    if (st.freeze) { /* the black frame reaches the panel first, then nothing is marked any more */
        lv_refr_now(display_);
        lv_display_enable_invalidation(display_, false);
    }
    if (st.hide) {
        lv_obj_add_flag(screen_cover_, LV_OBJ_FLAG_HIDDEN);
        std::fprintf(stderr, "[vhs] screen: the black cover is down\n");
    }
    if (st.thaw) lv_display_enable_invalidation(display_, true);
    if (st.repaint) /* the whole display at the next refresh (the hidden app is repainted by the lifecycle's show) */
        for (lv_obj_t *o : {lv_display_get_screen_active(display_), lv_display_get_layer_bottom(display_), lv_display_get_layer_top(display_),
                            lv_display_get_layer_sys(display_)})
            if (o) lv_obj_invalidate(o);
}

} // namespace ui
} // namespace vhs
