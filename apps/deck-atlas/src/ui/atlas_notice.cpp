/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the in-app notices (see atlas_app.hpp): a small rounded label for 4 s near the bottom edge, no sound, one at a
 * time (the next waits its turn). Only the events of the Bluetooth GPS and a change of source make one (core/ble_source.hpp,
 * make_notice); the chip and the status page tell the same at any time. The label takes no touch: a finger goes through it.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>

namespace atlasui {

namespace {
constexpr std::int64_t kNoticeMs = 4000;
constexpr std::size_t kNoticeQueueMax = 4;
constexpr std::uint32_t kNoticeRgb = 0x333333;     /* the plate of a notice */
constexpr std::uint32_t kNoticeErrorRgb = 0x6B2A20; /* a warning: the pairing is gone, Bluetooth is off, no answer */
} // namespace

void AtlasApp::build_notice()
{
    if (notice_) return;
    notice_ = lv_obj_create(screen_);
    plain(notice_);
    lv_obj_set_style_radius(notice_, space_m_ * 2, 0);   /* a pill for one line, a rounded plate for two: the text never meets the curve */
    lv_obj_set_style_bg_opa(notice_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(notice_, 1, 0);
    lv_obj_set_style_border_color(notice_, lv_color_hex(pal::kMuted), 0);
    lv_obj_set_style_border_opa(notice_, LV_OPA_50, 0);
    lv_obj_set_style_pad_hor(notice_, space_m_ * 3 / 2, 0);
    lv_obj_set_style_pad_ver(notice_, std::max(space_s_ / 2, 3), 0);
    lv_obj_set_size(notice_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    notice_label_ = make_label(notice_, caption_px_ + 2, pal::kText, true);
    lv_obj_add_flag(notice_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(notice_, LV_OBJ_FLAG_FLOATING);
}

void AtlasApp::place_notice()
{
    if (!notice_) return;
    lv_obj_set_width(notice_label_, LV_SIZE_CONTENT);
    lv_obj_update_layout(notice_);
    const int nw = lv_obj_get_width(notice_), nh = lv_obj_get_height(notice_);
    const bool tabs = tabbar_ && !lv_obj_has_flag(tabbar_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_pos(notice_, (w_ - nw) / 2, h_ - (tabs ? tab_h_ : 0) - nh - space_s_);
}

/* The text broken for a plate of at most `avail` px: on one line when it fits, else at the blank that leaves the longest first line
 * that fits (so a device name such as T114-GPS stays whole and is never broken at its hyphen), more lines when one break is not enough. */
static std::string fit_notice(const std::string &text, const lv_font_t *font, int avail)
{
    auto width = [&](const std::string &s) {
        lv_point_t p{0, 0};
        lv_text_get_size(&p, s.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return static_cast<int>(p.x);
    };
    std::string out, line;
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t j = text.find(' ', i);
        if (j == std::string::npos) j = text.size();
        const std::string word = text.substr(i, j - i);
        const std::string next = line.empty() ? word : line + " " + word;
        if (!line.empty() && width(next) > avail) {
            out += line + "\n";
            line = word;
        } else {
            line = next;
        }
        i = j + 1;
    }
    return out + line;
}

void AtlasApp::show_notices(const std::vector<atlas::Notice> &notices, bool log)
{
    for (const atlas::Notice &n : notices) {
        if (log) log_line("notice: %s", n.text.c_str());
        if (notice_queue_.size() < kNoticeQueueMax) notice_queue_.push_back(n);
    }
    notice_tick(mono_ms());
}

void AtlasApp::notice_tick(std::int64_t now)
{
    if (!notice_) build_notice();
    const bool shown = !lv_obj_has_flag(notice_, LV_OBJ_FLAG_HIDDEN);
    if (shown && now < notice_until_) {
        place_notice();   /* the tab strip may have come or gone */
        return;
    }
    if (shown) lv_obj_add_flag(notice_, LV_OBJ_FLAG_HIDDEN);
    if (notice_queue_.empty()) return;
    const atlas::Notice n = notice_queue_.front();
    notice_queue_.erase(notice_queue_.begin());
    {
        const int pad = space_m_ * 3 / 2 + 2;   /* the plate's side padding and its border */
        const std::string shown = fit_notice(n.text, fonts_ ? fonts_->label(caption_px_ + 2) : cp0_ui_font_px(caption_px_ + 2), w_ - 2 * space_m_ - 2 * pad);
        lv_label_set_text(notice_label_, shown.c_str());
    }
    lv_obj_set_style_bg_color(notice_, lv_color_hex(n.error ? kNoticeErrorRgb : kNoticeRgb), 0);
    lv_obj_remove_flag(notice_, LV_OBJ_FLAG_HIDDEN);
    place_notice();
    lv_obj_move_foreground(notice_);
    notice_until_ = now + kNoticeMs;
}

} // namespace atlasui
