/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.2.0 (P2a) UI: the Format page (the owner's boards 2a to 2d), reached from Settings > Format. In the dark panel under
 * the header (title "Format"): the formats this board offers, one row each (core/modes/formats.hpp format_rows()):
 *   - a radio circle: a filled gold one is the format in use, an empty one a choice, a dim ring one that cannot be chosen
 *   - the name with its size ("Small (H.264) 720p") and, on the board's default, the gold outlined word "Default"
 *   - a grey line (the disk per hour; "Too slow for this board" on a row that cannot be chosen) and, on a Borderline row, an
 *     amber line "May drop frames on this board"
 *   - the badge at the right: OK (green), Borderline (amber), Too slow (red): never colour alone
 * One tap on a row sets the format and goes back (owner, 2026-12-02); Up / Down move, Enter or Right choose, Esc or Left go
 * back (the app handles the keys). A selectable row also shows the toolkit's white action dot at the right edge. A row that is
 * Too slow is highlighted like any but does nothing (owner-approved design). The list scrolls where the rows do not fit (480x320: the
 * Borderline and Too slow rows sit below the first screen). Geometry from core/layout/format_layout.hpp. LVGL thread only.
 */
#pragma once

#include "core/layout/format_layout.hpp"
#include "core/modes/formats.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

class FormatPage {
public:
    /* choose(index): a selectable row taken (a tap on the selected row, Enter); the app saves it and closes the page. */
    FormatPage(lv_obj_t *root, const FormatLayout &geo, std::function<void(int index)> choose);
    ~FormatPage();
    FormatPage(const FormatPage &) = delete;
    FormatPage &operator=(const FormatPage &) = delete;

    void show(bool on);
    bool shown() const { return shown_; }
    /* The rows (the Default on top): the row marked current is selected, else the first. */
    void set_rows(const std::vector<FormatRow> &rows);
    const std::vector<FormatRow> &rows() const { return rows_; }
    int selected() const { return selected_; }
    void select(int index);
    void move(int delta);
    /* The selected row taken: true when it was selectable (choose() ran). */
    bool choose_selected();
    /* 0.9.0 (066 V8, mockup screen 9): a network camera's page: the section head over the rows ("FORMAT (GARDEN CAM)", drawn upper
     * case) and the note lines under them. Empty: the page as before. Set before set_rows(). */
    void set_head(const std::string &head, const std::vector<std::string> &footer);

private:
    struct RowW {
        lv_obj_t *row = nullptr, *ring = nullptr, *dot = nullptr, *name = nullptr, *mark = nullptr, *mark_text = nullptr,
                 *detail = nullptr, *warn = nullptr, *badge = nullptr, *rule = nullptr, *act = nullptr;
        int y = 0, h = 0;
    };
    void clear();
    void scroll_into_view(int index);
    static void row_cb(lv_event_t *e);

    lv_obj_t *root_ = nullptr, *panel_ = nullptr, *list_ = nullptr;
    lv_obj_t *head_ = nullptr, *footer_rule_ = nullptr; /* 0.9.0 */
    std::vector<lv_obj_t *> footer_;
    int view_h_ = 0;
    FormatLayout geo_;
    std::function<void(int)> choose_;
    std::vector<FormatRow> rows_;
    std::vector<RowW> w_;
    int selected_ = 0;
    bool shown_ = false;
};

} // namespace ui
} // namespace vhs
