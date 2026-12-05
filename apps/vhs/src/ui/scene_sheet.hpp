/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the options sheet of a scene (canvas SceneOptions-480x320; brief 9.2): the cream sheet over the dimmed list,
 * its header (the file's name, upper case), five rows with their keys (Play Enter, Rename N, Lock L, Copy to a USB drive
 * U, Delete Del; the canvas's Send to Notes is hidden until it is built: owner, G6) and the note "Hold a row for 1.5 s,
 * or press Ctrl+O, to open this sheet.".
 * The highlighted row has the canvas's darker band; Up / Down move it, Enter or a tap acts, a tap outside or Esc closes.
 * Lock reads "Unlock" on a locked file (provisional). LVGL thread only.
 */
#pragma once

#include "core/layout/scenes_layout.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

enum class SheetAction { Play = 0, Rename, Lock, Copy, Notes, Delete, Convert, JobToggle, JobCancel };
constexpr int kSheetActions = 9;

class SceneSheet {
public:
    SceneSheet(lv_obj_t *root, const ScenesLayout &geo, std::function<void(SheetAction)> act, std::function<void()> close);
    ~SceneSheet() = default;
    SceneSheet(const SceneSheet &) = delete;
    SceneSheet &operator=(const SceneSheet &) = delete;

    /* detail: the Square class's header line right of the name (duration and size; ignored in the other classes) */
    void open(const std::string &name, bool photo, bool locked, const std::string &detail = std::string(), bool can_convert = true);
    /* 0.5.0 (the queue page's sheet, canvas 4e): the job's name over its state; Pause (P) or Resume (R), Cancel conversion (Del) */
    void open_job(const std::string &name, const std::string &state, bool paused);
    void close();
    bool shown() const { return shown_; }
    bool job_mode() const { return job_; }
    void move(int delta);
    void choose(); /* the highlighted row */
    bool enabled(SheetAction a) const;

private:
    void style_rows();
    int slot_of(int action) const;
    static void row_cb(lv_event_t *e);
    static void dim_cb(lv_event_t *e);

    ScenesLayout geo_;
    std::function<void(SheetAction)> act_;
    std::function<void()> close_;
    lv_obj_t *dim_ = nullptr, *sheet_ = nullptr, *head_ = nullptr, *note_ = nullptr, *detail_ = nullptr;
    lv_obj_t *rows_[kSheetActions] = {}, *labels_[kSheetActions] = {}, *keys_[kSheetActions] = {}, *box_ = nullptr;
    std::vector<int> shown_rows_;   /* the actions shown now, in order */
    int sel_ = 0;
    bool photo_ = false, shown_ = false, job_ = false, can_convert_ = true;
    int full_h_ = 0, rows_h_ = 0;
};

} // namespace ui
} // namespace vhs
