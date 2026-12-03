/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a) UI: the "Recording is falling behind" dialog (the owner's boards 3e and 3f). It dims the whole page
 * (62 % black, the header too) and shows a dark box with the title "Recording is falling behind", the text "Finish this
 * scene and keep recording in full quality?" and two buttons: Cancel (opens with the focus: a white ring) and Switch (the
 * primary, gold). The recording keeps running behind it. Cancel keeps recording in the same format; Switch finishes the
 * scene and goes on in MJPEG copy as a new one; the dialog never answers by itself. A question that changes what is being
 * recorded opens with the focus on the safe button (APP-GUIDELINES "Dialogs": Enter alone cancels); Left / Right / Tab
 * move the ring, Enter presses the focused button, Esc is Cancel, both are buttons for a finger. The app routes the keys
 * (move / press). Sizes in canvas units u = TARGET / 44: the 480x320 board is the unit (the box 400u wide at most, the
 * buttons 46u high, at least TARGET). LVGL thread only.
 */
#pragma once

#include "lvgl/lvgl.h"

#include <functional>

namespace vhs {
namespace ui {

constexpr const char *kBehindTitle = "Recording is falling behind";
constexpr const char *kBehindText = "Finish this scene and keep recording in full quality?";
constexpr const char *kBehindCancel = "Cancel";
constexpr const char *kBehindSwitch = "Switch";

class BehindDialog {
public:
    /* root: the page's full-screen root; w, h its size; u the canvas unit; target the touch target (px, the buttons' height);
     * group: the app's input group (null: none): while the question shows it holds the focus, so the key that answers it
     * (Enter) does not also press the shutter under it */
    BehindDialog(lv_obj_t *root, int w, int h, double u, int target, lv_group_t *group, std::function<void()> cancel,
                 std::function<void()> do_switch);
    ~BehindDialog();
    BehindDialog(const BehindDialog &) = delete;
    BehindDialog &operator=(const BehindDialog &) = delete;

    void show(bool on); /* on: in front, the focus on Cancel */
    /* Off after 150 ms: the key that answered (Enter) reaches the focus a little after the app saw it (the keyboard queue and
     * the input device read are two steps), and it must find the question there, not the shutter that the focus goes back
     * to. Idempotent. */
    void hide_later();
    bool hiding() const { return hiding_; }
    bool shown() const { return shown_; }
    void move(int dir); /* Left / Right / Tab: the other button */
    void press();       /* Enter: the focused button */
    int focus() const { return focus_; } /* 0 Cancel, 1 Switch */

private:
    void paint();
    static void button_cb(lv_event_t *e);

    lv_obj_t *dim_ = nullptr, *box_ = nullptr, *btn_[2] = {nullptr, nullptr}, *prev_focus_ = nullptr;
    lv_group_t *group_ = nullptr;
    std::function<void()> cancel_, switch_;
    int focus_ = 0;
    lv_timer_t *hide_timer_ = nullptr;
    bool shown_ = false, hiding_ = false;
    int ring_ = 3;
};

} // namespace ui
} // namespace vhs
