/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 UI (E9): the Edit page's save box and progress dialog (the owner's canvas F and H of 2026-12-13), built on BehindDialog's
 * Edit look (its title, buttons, keys, the stacking rule; the choices and the bar in its extra part). The confirmation of Replace
 * original (canvas G) and the leave question (canvas I) are plain BehindDialogs of that look (vhs_app_editor.cpp).
 *   SaveBox       "Save": two choices with a radio, Save as new files (the default) with the summary "3 new scenes, 2:29, about 820 MB.
 *                 The original stays." and Replace original with "The original is replaced by the first piece; the others are new
 *                 scenes." (dimmed with "The scene is locked." on a locked scene, D-81); a short disk's line "1.2 GB free, 3.6 GB
 *                 needed." with Save dimmed. Cancel | Save (blue). Up / Down choose, Enter saves, Esc goes back.
 *                 E10 (canvas K): the same box for Merge: "Merge 2 scenes", the summary ("New scene: scene_022", "Length 1:57, about 62
 *                 MB.", the parts note) over Keep originals ("Both scenes stay. (default)") and Delete originals ("Asks once more.
 *                 Locked scenes always stay."; dimmed when every scene is locked), Cancel | Merge. The kind follows SaveView::kind.
 *   SaveProgress  "Saving": "You can leave VHS; the save goes on.", "Saving 2 of 3", the blue bar, "630 MB of 1.4 GB, about 40 s left",
 *                 Cancel (focused). It shows while the save runs; VHS hidden, the save goes on (the Controller's thread).
 * Each choice is a row ROW high at least (a tap chooses). LVGL thread only.
 */
#pragma once

#include "behind_dialog.hpp"
#include "core/app/edit_flow.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>

namespace vhs {
namespace ui {

class SaveBox {
public:
    SaveBox(lv_obj_t *root, int w, int h, double u, int target, int row, int caption, lv_group_t *group, std::function<void(bool replace)> choose,
            std::function<void()> cancel, std::function<void()> save);
    void update(const SaveView &v);
    void show(bool on);
    void hide_later() { dlg_->hide_later(); }
    bool shown() const { return dlg_->shown() && !dlg_->hiding(); }
    bool any_shown() const { return dlg_->shown(); }

private:
    static void opt_cb(lv_event_t *e);
    std::unique_ptr<BehindDialog> dlg_;
    std::function<void(bool)> choose_;
    lv_obj_t *opt_[2] = {nullptr, nullptr}, *dot_[2] = {nullptr, nullptr}, *name_[2] = {nullptr, nullptr}, *sub_[2] = {nullptr, nullptr};
    lv_obj_t *space_ = nullptr;
    lv_obj_t *summary_ = nullptr; /* E10: the merge box's lines over the choices */
    bool merge_ = false;
    std::string title_, summary_text_;
    int ring_ = 3;
    bool replace_ = false, replace_ok_ = true;
    std::string sub_text_[2], space_text_;
};

class SaveProgress {
public:
    SaveProgress(lv_obj_t *root, int w, int h, double u, int target, int caption, lv_group_t *group, std::function<void()> cancel);
    void update(const SaveView &v);
    void show(bool on);
    void hide_later() { dlg_->hide_later(); }
    bool shown() const { return dlg_->shown() && !dlg_->hiding(); }
    bool any_shown() const { return dlg_->shown(); }

private:
    std::unique_ptr<BehindDialog> dlg_;
    lv_obj_t *status_ = nullptr, *track_ = nullptr, *fill_ = nullptr, *line_ = nullptr;
    int track_w_ = 0;
    std::string title_;
};

} // namespace ui
} // namespace vhs
