/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c) UI: the numeric edit page of a camera control (canvas boards 3a and 3b; geometry core/layout/edit_layout.hpp):
 * the control's name and range, the Auto switch (white balance), the number in large type, the step buttons (-500 -100 +100 +500,
 * -50 -10 +10 +50, -1 +1), a bar with a marker, the Default button, and, where there is room, the live picture with its caption
 * and the key hints. While the control is greyed (Auto on) the number, the buttons, the bar and Default are dimmed and do
 * nothing. The page is touch and keys: the app handles the keys (- + step, Up / Down big step, A the Auto switch, D Default,
 * Esc back). Every step applies at once; there is no Set button. LVGL thread only.
 */
#pragma once

#include "core/layout/edit_layout.hpp"
#include "core/live/pipeline.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

struct EditView {
    std::string title, range, value, min_text, max_text;
    bool has_auto = false, auto_on = false;
    bool enabled = true;                 /* false: greyed (Auto on, or a control the camera marks inactive) */
    std::vector<std::string> buttons;    /* "-500" ... */
    std::vector<bool> button_on;         /* a button at the end of the range does nothing (dimmed) */
    double frac = 0;                     /* the marker's place in the range, 0..1 */
};

struct EditActions {
    std::function<void(int button)> step;   /* a step button (index in EditView::buttons) */
    std::function<void()> toggle_auto;
    std::function<void()> reset;            /* Default */
};

class EditPage {
public:
    EditPage(lv_obj_t *root, const Rect &panel, int target, int row, double u, const ListText &txt, EditActions act);
    ~EditPage();
    EditPage(const EditPage &) = delete;
    EditPage &operator=(const EditPage &) = delete;

    void show(bool on);
    bool shown() const { return shown_; }
    /* The page's content (lays out again when the shape (Auto switch, number of buttons) changes). */
    void set(const EditView &v);
    /* The live picture (where there is room: picture_rect().w > 0). */
    void show_picture(const Picture &p);
    const Rect &picture_rect() const { return lay_.show_pic ? lay_.pic : none_; }
    const EditLayout &layout() const { return lay_; }
    bool auto_on() const { return view_.auto_on; }

private:
    void relayout();
    void style_dim();
    static void btn_cb(lv_event_t *e);
    static void auto_cb(lv_event_t *e);
    static void def_cb(lv_event_t *e);

    lv_obj_t *root_ = nullptr;
    Rect panel_, none_;
    int target_ = 44, row_ = 42;
    double u_ = 1;
    ListText txt_; /* the app's list text (core/layout/list_text.hpp): the name, the Auto label and the small texts */
    EditActions act_;
    EditLayout lay_;
    EditView view_;
    bool shown_ = false, laid_ = false;
    int shape_auto_ = -1, shape_btn_ = -1;
    lv_obj_t *panel_obj_ = nullptr, *name_ = nullptr, *range_ = nullptr, *auto_row_ = nullptr, *auto_label_ = nullptr, *sw_ = nullptr,
             *knob_ = nullptr, *value_ = nullptr, *btn_[4] = {}, *btn_lbl_[4] = {}, *track_ = nullptr, *fill_ = nullptr, *marker_ = nullptr,
             *minl_ = nullptr, *maxl_ = nullptr, *def_ = nullptr, *def_lbl_ = nullptr, *pic_box_ = nullptr, *img_ = nullptr,
             *caption_ = nullptr, *hints_ = nullptr;
    lv_obj_t *dbg_ = nullptr; /* the scenes only (VHS_FAKE and VHS_DEBUG_EDIT): "edit live|greyed buttons 1011": what the dimming says */
    std::string dbg_text_;
    lv_image_dsc_t dsc_{};
};

} // namespace ui
} // namespace vhs
