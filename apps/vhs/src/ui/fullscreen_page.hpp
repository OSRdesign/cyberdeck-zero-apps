/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI 0.3.0 (P2b): full-screen playback (canvas PlaybackFullscreen-480x320; plan 8.1, ruling R-7). One layer over the whole
 * screen (the toolkit's page, header band and strip are hidden while it shows): the picture across the panel, aspect kept,
 * letterboxed in black, and nothing else while the overlay is hidden. The overlay (two shaded bands over the picture, geometry
 * from core/layout/fullscreen_layout.hpp): the scene's name and Close at the top; the seek bar (a tap or a drag, one seek on the
 * release: Vinyl's SeekScrub), the elapsed and total time, "-5 s", Pause / Play, "+5 s", "-", the level with the output's name,
 * "+" and "Window" at the bottom. Which objects show is the owner's call (VhsApp: OverlayTimer); a touch anywhere on the layer
 * is an input for it. The controls are touch objects only: their keys are VhsApp's (Space, Left / Right, Up / Down, F, Esc).
 * LVGL thread only.
 */
#pragma once

#include "core/app/controller.hpp"
#include "core/layout/fullscreen_layout.hpp"
#include "core/layout/playback_layout.hpp"
#include "core/play/seek/seek_scrub.hpp"
#include "notices.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>

namespace vhs {
namespace ui {

struct FullscreenActions {
    std::function<void()> toggle, back, fwd, minus, plus, close;
    std::function<void(std::int64_t ms)> seek; /* the release of a tap or a drag on the bar */
    std::function<void()> input;               /* any touch on the layer (the overlay's timer) */
};

class FullscreenPage {
public:
    FullscreenPage(lv_obj_t *screen, const FullscreenLayout &geo, FullscreenActions act);
    ~FullscreenPage();
    FullscreenPage(const FullscreenPage &) = delete;
    FullscreenPage &operator=(const FullscreenPage &) = delete;

    void show(bool on);
    bool shown() const;
    /* the overlay's objects show / hide (the layer and its picture stay) */
    void set_overlay(bool on);
    bool overlay() const { return overlay_on_; }
    /* flash: the launcher's level (status.state) shows in the level for a moment */
    void update(const PlaybackView &v, const Notice &notice, bool flash);
    void show_picture(const Picture &p);
    void clear_picture();
    bool scrubbing() const { return scrub_.active(); }

private:
    lv_obj_t *button(lv_obj_t *parent, const Rect &r, const char *text, int px, bool primary, int id);
    lv_obj_t *label(lv_obj_t *parent, int px, std::uint32_t rgb);
    void place_knob(std::int64_t ms, std::int64_t total);
    static void button_cb(lv_event_t *e);
    static void bar_cb(lv_event_t *e);
    static void layer_cb(lv_event_t *e);

    FullscreenLayout geo_;
    FullscreenActions act_;
    lv_obj_t *root_ = nullptr, *img_ = nullptr, *ov_ = nullptr;
    lv_obj_t *top_shade_ = nullptr, *bottom_shade_ = nullptr, *name_ = nullptr;
    lv_obj_t *close_ = nullptr, *back_ = nullptr, *play_ = nullptr, *play_text_ = nullptr, *fwd_ = nullptr, *minus_ = nullptr,
             *plus_ = nullptr, *window_ = nullptr;
    lv_obj_t *track_ = nullptr, *fill_ = nullptr, *knob_ = nullptr, *hit_ = nullptr, *t_left_ = nullptr, *t_right_ = nullptr;
    lv_obj_t *dbg_ = nullptr; /* the scenes only (VHS_FAKE and VHS_DEBUG_PICTURE): the size of the picture drawn, "pic WxH" */
    lv_obj_t *level_main_ = nullptr, *level_sub_ = nullptr;
    std::unique_ptr<Toast> toast_;
    lv_point_precise_t cross_a_[2], cross_b_[2];
    lv_image_dsc_t dsc_{};
    bool have_picture_ = false, overlay_on_ = false;
    SeekScrub scrub_;
    std::int64_t total_ = 0;
};

} // namespace ui
} // namespace vhs
