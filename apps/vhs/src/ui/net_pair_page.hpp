/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.9.0 (report 066, task V8): the pairing page (the owner's mockup screen 3), title "Pair <name>" (the app's header). In the dark
 * panel, centred:
 *   Waiting    the 60 s countdown: an amber ring with the seconds in it, "Hold the BOOT button on <name> for 3 seconds.", the grey
 *              "It is the small button next to the USB socket.", Cancel
 *   Checking   the spinner (a grey ring, an amber arc) and "Connecting to <name>...", Cancel
 *   Paired     "Paired." (the app's name dialog lies over it)
 *   a failure  the amber "!", the line, the grey line, Try again (the primary button) and Cancel
 * The words are net_pair_text()'s (core/app/net_view.hpp). The buttons join the keypad group while the page shows; Enter presses the
 * focused one (Try again first, else Cancel), Left / Right / Tab move (the app's keys), Esc is Cancel (the app's back). LVGL thread only.
 */
#pragma once

#include "core/app/net_view.hpp"
#include "core/layout/format_layout.hpp"
#include "notices.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>

namespace vhs {
namespace ui {

class NetPairPage {
public:
    NetPairPage(lv_obj_t *root, const FormatLayout &geo, int target, std::function<void()> cancel, std::function<void()> retry);
    ~NetPairPage();
    NetPairPage(const NetPairPage &) = delete;
    NetPairPage &operator=(const NetPairPage &) = delete;

    void show(bool on);
    bool shown() const { return shown_; }
    /* The state drawn: what net_pair_text() says for it, the countdown */
    void set(net::PairState state, const NetPairText &t, int remaining_s);
    void move_focus(int dir);
    void set_notice(const Notice &n);

private:
    enum class Look { None, Ring, Spin, Warn, Plain };
    lv_obj_t *make_button(const char *text, bool primary);
    void group(bool on);
    static void button_cb(lv_event_t *e);

    lv_obj_t *root_ = nullptr, *panel_ = nullptr, *col_ = nullptr;
    lv_obj_t *ring_ = nullptr, *ring_num_ = nullptr, *spin_ = nullptr, *warn_ = nullptr;
    lv_obj_t *line_ = nullptr, *small_ = nullptr, *buttons_ = nullptr, *retry_ = nullptr, *cancel_ = nullptr;
    FormatLayout geo_;
    int target_ = 44;
    std::function<void()> on_cancel_, on_retry_;
    bool shown_ = false;
    std::string key_;
    std::unique_ptr<Toast> toast_;
};

} // namespace ui
} // namespace vhs
