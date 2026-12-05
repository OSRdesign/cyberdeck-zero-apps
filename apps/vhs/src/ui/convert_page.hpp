/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a) UI: the two pages of the convert queue, one class (the owner's canvas "VHS P3a Convert queue", boards 3a-3g and 4a-4e), in the
 * look of the Format page and the other list pages (the dark panel under the header, the app's one list text: label text_px, value value_px,
 * CAPTION at least for the marks, ROW high rows, the toolkit's chevron and white dot):
 *
 *   Convert page   the scene's line ("Trip - 10:00 - MJPEG 720p"), the head "CONVERT TO", one radio row per target the board offers this scene (the
 *                  name, the gold "Default" mark, "About 300 MB" under it, the time at the right: amber over an hour, red over four), the amber
 *                  suggestion or the plain message with the PC line, the Speed row (Background / Fast; Fast dimmed with "Needs mains power" on
 *                  battery, absent on the Pi 4B), the Original row (Keep both / Replace original; Replace dimmed on a locked scene), the once line,
 *                  and a bar pinned under the list: the estimate, what happens to the original, and the Convert button (dimmed with the reason
 *                  when the disk is too full)
 *   Queue page     "Pause all" / "Resume all" (the white dot: it acts at once), one row per job in the order they run: the scene's thumbnail and
 *                  name, its state in colour (Converting 42 % gold, Paused / Waiting amber, Failed red) and the reason after it, a thin progress
 *                  bar under it (grey while held), the target at the right and the chevron (a job opens its sheet: Pause / Resume, Cancel
 *                  conversion); the footer says what a tap does and whether Fast is on
 * Up / Down move, Enter or a tap acts, Left / Right change a two-choice row, Esc goes back (the app handles the keys). Every control is at least
 * ROW high (a chip is TARGET high); nothing is drag-only. LVGL thread only.
 */
#pragma once

#include "core/app/controller.hpp"
#include "core/convert/targets.hpp"
#include "core/layout/format_layout.hpp"
#include "notices.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

struct ConvertAct {
    enum Kind { Target, Speed, Original, Convert, Job, PauseAll } kind = Target;
    int index = 0;     /* Target: the row; Job: the job's id */
    bool value = false; /* Speed: Fast; Original: Replace */
};

class ConvertPage {
public:
    ConvertPage(lv_obj_t *root, const FormatLayout &geo, std::function<void(const ConvertAct &)> act);
    ~ConvertPage();
    ConvertPage(const ConvertPage &) = delete;
    ConvertPage &operator=(const ConvertPage &) = delete;

    void show(bool on);
    bool shown() const { return shown_; }
    /* The Convert page: rebuilt when the model changed (the selection and the scroll are kept). */
    void set_picker(const PickerModel &m);
    /* The Queue page: the jobs; `thumbs` (may be empty) by the source's file name. */
    void set_queue(const ConvertView &v, const std::vector<std::pair<std::string, std::shared_ptr<Picture>>> &thumbs);
    bool picker_mode() const { return picker_; }
    void move(int delta);
    void act_selected();           /* Enter */
    void chips(int dir);           /* Left / Right on a two-choice row: -1 the first choice, +1 the second */
    int selected() const { return selected_; }
    int selected_job() const;      /* the Queue page: the selected job's id, 0 on "Pause all" */
    void select_job(std::uint32_t id);
    void set_notice(const Notice &n);
    /* tests and scenes: how many rows the page holds */
    int rows() const { return static_cast<int>(items_.size()); }

private:
    struct Item {
        enum Kind { Info, Section, Target, Chips, Note, Convert, Job, PauseAll, Hint } kind = Info;
        lv_obj_t *row = nullptr;
        int y = 0, h = 0;
        bool actable = false;
        bool dimmed = false;
        int index = 0;         /* Target: the row; Job: its id; Chips: 0 speed, 1 original */
        int choice = 0;        /* Chips: the chosen one (0 or 1) */
        lv_obj_t *chip[2] = {nullptr, nullptr};
        lv_obj_t *button = nullptr;
    };
    void clear();
    void build_picker();
    void build_queue();
    Item &add_row(Item::Kind kind, int h, bool actable);
    lv_obj_t *label(lv_obj_t *parent, int px, std::uint32_t rgb);
    void rule(Item &it);
    void restyle();
    void scroll_into_view(int index);
    void layout_area(int bar_h, int top_h);
    void chevron(Item &it, int pad);
    static void row_cb(lv_event_t *e);
    static void chip_cb(lv_event_t *e);
    static void button_cb(lv_event_t *e);
    static void async_cb(void *p);
    void fire(const ConvertAct &a);

    lv_obj_t *root_ = nullptr, *panel_ = nullptr, *list_ = nullptr, *bar_ = nullptr, *bar_rule_ = nullptr, *info_ = nullptr;
    FormatLayout geo_;
    std::function<void(const ConvertAct &)> act_;
    std::unique_ptr<Toast> toast_;
    PickerModel model_;
    ConvertView qview_;
    std::vector<std::pair<std::string, std::shared_ptr<Picture>>> thumbs_;
    std::string sig_;
    std::vector<Item> items_;
    std::vector<std::unique_ptr<lv_image_dsc_t>> dscs_;
    std::vector<std::shared_ptr<Picture>> pics_;
    std::vector<ConvertAct> pending_;
    int selected_ = 0;
    int list_h_ = 0, bar_h_ = 0, top_h_ = 0;
    int one_h_ = 42, two_h_ = 58, sec_h_ = 30;
    bool picker_ = true, shown_ = false, async_pending_ = false;
};

} // namespace ui
} // namespace vhs
