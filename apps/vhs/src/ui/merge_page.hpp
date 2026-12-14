/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 UI (E10): merge mode on the Scenes list (the owner's canvas J), in the Scenes panel while the header says "Merge".
 *   rows   the movie rows (merge_items), each: the badge (a blue circle with its number in the pick order, or an empty ring: grey #777
 *          where the scene can join, #444 where it cannot), the name (white; #666 on a dimmed row) and one grey line (the meta, or
 *          "Not available: <reason>" on a dimmed row: D-81, it takes the tap and the toast repeats the reason). One tap picks or drops
 *          (owner ruling O10: not the list's tap-to-select rule). The focused row has the canvas's band and blue ring. Built only for
 *          the rows in view (a folder can hold thousands), as the Scenes page.
 *   strip  "2 scenes - 1:57 - 62 MB" (merge_strip_text), Cancel and Merge (blue; dimmed under two scenes: it takes the tap, the toast
 *          says "Merging needs two scenes.").
 * Keys (the app routes them): Up / Down move the focus in the list, Tab / Shift + Tab go list -> Cancel -> Merge, Left / Right between
 * the two buttons, Enter or Space press what has the focus (a row: pick or drop). Geometry from core/layout/merge_layout.hpp. LVGL
 * thread only.
 */
#pragma once

#include "core/app/controller.hpp"
#include "core/layout/merge_layout.hpp"
#include "notices.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

struct MergeActions {
    std::function<void(const std::string &name)> toggle; /* a row: pick or drop */
    std::function<void()> cancel;
    std::function<void()> merge;
};

class MergePage {
public:
    MergePage(lv_obj_t *root, const MergeLayout &geo, MergeActions act);
    ~MergePage() = default;
    MergePage(const MergePage &) = delete;
    MergePage &operator=(const MergePage &) = delete;

    void show(bool on);
    bool shown() const { return shown_; }
    void update(const std::vector<MergeItem> &items, const MergeView &v, const Notice &notice);
    /* the focus: a row (by name: the one merge mode opened from) */
    void focus_name(const std::string &name);
    void move(int delta);  /* Up / Down in the list; Left / Right between the buttons */
    void tab(int dir);     /* list -> Cancel -> Merge -> list */
    void press();          /* Enter / Space */
    int zone() const { return zone_; } /* 0 the list, 1 Cancel, 2 Merge */
    const MergeLayout &geo() const { return geo_; }

private:
    struct RowW {
        lv_obj_t *row = nullptr, *badge = nullptr, *num = nullptr, *name = nullptr, *line = nullptr;
        int index = -1;
    };
    RowW make_row();
    void fill(RowW &w, int index);
    void layout_rows(bool force);
    void scroll_into_view(int index);
    void paint_focus();
    static void scroll_cb(lv_event_t *e);
    static void row_cb(lv_event_t *e);
    static void button_cb(lv_event_t *e);

    lv_obj_t *root_ = nullptr;
    MergeLayout geo_;
    MergeActions act_;
    lv_obj_t *panel_ = nullptr, *list_ = nullptr, *spacer_ = nullptr, *strip_ = nullptr, *strip_text_ = nullptr;
    lv_obj_t *btn_[2] = {nullptr, nullptr}, *btn_label_[2] = {nullptr, nullptr};
    std::unique_ptr<Toast> toast_;
    std::vector<RowW> pool_;
    std::vector<MergeItem> items_;
    std::string focus_wish_;   /* a row to focus once it is listed */
    int focus_ = 0;            /* the focused row */
    int zone_ = 0;
    bool can_merge_ = false;
    bool shown_ = false;
};

} // namespace ui
} // namespace vhs
