/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c / P2d) UI: one list page in the look of the Settings and Format pages (the dark panel under the header, rows
 * of the toolkit's comfortable list: ROW high, the label left, the value grey at the right, the chevron / white dot / switch in
 * the slot at the right edge, the selected row in the band colour). It serves four boards of the canvas CC9A4LBJQ4cg8HmTc5kxjq:
 *   - the Camera controls list (sections, items with a value and a chevron, "Reset" with the white dot),
 *   - the Power line pick list and the Sound input chooser (radio rows in the Format page's form: ring, name, the gold Default
 *     mark, a grey detail line, a trailing value such as "16 kHz", a dimmed row that does nothing; a two-line note under the
 *     list),
 *   - the Microphone page (a block at the top for the meter, items, switch rows).
 * A Stepper row (Input level, Soft gain) has a minus and a plus button at its right (TARGET high, touch and keys: Left and Right
 * on the selected row); they call act(id + "-") and act(id + "+"), a tap on the row itself only selects it.
 * One tap on a row acts (a tap flips a switch, opens an item, picks a radio row); Up / Down move, Enter / Right / Space act,
 * Esc / Left go back (the app handles the keys and calls move() / act_selected()). A row that is dimmed takes the highlight but
 * does nothing. The list scrolls where the rows do not fit; a thin bar at the right edge says so. LVGL thread only.
 */
#pragma once

#include "core/layout/format_layout.hpp"
#include "notices.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

struct PageRow {
    /* 0.9.0 (066 V8): Note, a centred line and a grey one under it (the Add camera page's "No network camera found."): not actable */
    enum Kind { Section, Item, Radio, Switch, Stepper, Note };
    enum Mark { Chevron, Dot, None };
    Kind kind = Item;
    std::string id;       /* the app's own key, given back to act() */
    std::string label;    /* a Section's title is drawn upper case and grey */
    std::string value;    /* Item: grey, right, before the mark; Radio: the trailing text ("16 kHz"); Stepper: between its two buttons */
    std::string detail;   /* Radio: the grey line under the name; 0.7.0: Switch too (under the label) */
    Mark mark = Chevron;  /* Item */
    bool chosen = false;  /* Radio: the gold dot */
    bool is_default = false; /* Radio: the gold "Default" mark after the name */
    bool on = false;      /* Switch */
    bool dimmed = false;  /* 45 %: it takes the highlight and does nothing */
    /* 0.9.0 (066 V8, the owner's mockups): the network camera's rows */
    bool open = false;    /* Radio: a chevron at the right edge with a touch area of its own: it (and open_selected()) calls
                             act(id + "#open"); the row itself picks. A dimmed row's chevron still opens. */
    int bars = -1;        /* Radio: the Wi-Fi bars glyph after the value; Item: before it (the Signal row). 0-4 lit, -1 none */
    bool bars_hi = false; /* the lit bars white (the Signal row) */
    std::string lead;     /* Item: a glyph in the radio column before the label ("+": Add network camera) */
    std::string tag;      /* Item: a pill after the value ("New", "Saved") */
    bool tag_new = false; /* the green New pill (else the grey Saved one) */
    bool danger = false;  /* Item: the label in red ("Forget this camera") */
};

class RowsPage {
public:
    /* act(id): a row taken (a tap, Enter). `header_h` px at the top of the list area are kept free for the app's own block (the
     * meter); `footer_lines` of text under the list (0: none) are set with set_footer(). */
    RowsPage(lv_obj_t *root, const FormatLayout &geo, std::function<void(const std::string &id)> act);
    ~RowsPage();
    RowsPage(const RowsPage &) = delete;
    RowsPage &operator=(const RowsPage &) = delete;

    void show(bool on);
    bool shown() const { return shown_; }
    /* The scrollbar also at rest while the rows do not fit (a long list: the Camera controls list, the time-lapse's set-up page);
     * by default it shows only while the list scrolls. */
    void set_scrollbar_at_rest(bool on);
    /* The Camera controls list (fix round 1, 2026-12-13): an item row's value stays whole on the label's line and a name that does
     * not fit (a driver's own) is made smaller, then cut with dots. Off (every other list): such a label stays whole and the value
     * goes under it (owner, 2026-12-04, "Stack buttons under label"). Set before set_rows(). */
    void set_cut_names(bool on) { cut_names_ = on; }
    /* New rows (scrolled to the top, the first actable row selected, else the chosen radio row). header_h: the block above the
     * rows. */
    void set_rows(const std::vector<PageRow> &rows, int header_h = 0);
    /* The rows in place (texts, switches, dimming): the selection and the scroll stay. Same number and kinds as set_rows(). */
    void update_rows(const std::vector<PageRow> &rows);
    const std::vector<PageRow> &rows() const { return rows_; }
    void set_footer(const std::vector<std::string> &lines);
    int selected() const { return selected_; }
    void select_id(const std::string &id);
    void move(int delta);
    bool act_selected();
    /* 0.9.0: the selected row's chevron (PageRow::open): act(id + "#open"); false when it has none */
    bool open_selected();
    /* The block the app fills (the meter): the area at the top of the list, in screen coordinates. */
    Rect header_rect() const { return header_; }
    lv_obj_t *root() const { return root_; }
    /* The toast line (the Settings page's place); Notice with an empty text hides it. */
    void set_notice(const Notice &n);
    /* While the toast shows, the list ends above it and scrolls the selected row into view: the toast never covers the row you pressed (design QA D-18). */
    /* Row heights, for the tests and the scenes */
    int one_line_h() const { return one_h_; }
    int two_line_h() const { return two_h_; }

private:
    struct RowW {
        lv_obj_t *row = nullptr;
        int y = 0, h = 0;
    };
    void clear();
    void build();
    void scroll_into_view(int index);
    int next_actable(int from, int dir) const;
    static void row_cb(lv_event_t *e);
    static void async_cb(void *p);
    static void step_cb(lv_event_t *e);
    static void step_async_cb(void *p);
    static void open_cb(lv_event_t *e); /* 0.9.0: a Radio row's chevron */
    static void open_async_cb(void *p);
    std::string pending_open_;          /* the chevron's id, acted on the next cycle */

    lv_obj_t *root_ = nullptr, *panel_ = nullptr, *list_ = nullptr, *footer_rule_ = nullptr;
    std::vector<lv_obj_t *> footer_;  /* one label per line of the note */
    FormatLayout geo_;
    std::function<void(const std::string &)> act_;
    std::vector<std::string> step_ids_; /* the ids the buttons of the stepper rows send: kept alive for their callbacks */
    std::vector<PageRow> rows_;
    std::vector<RowW> w_;
    Rect header_{};
    int selected_ = 0;
    int one_h_ = 42, two_h_ = 58, sec_h_ = 30;
    int footer_h_ = 0;
    int label_px_ = 18, value_px_ = 16, section_px_ = 13;
    bool shown_ = false;
    bool cut_names_ = false;
    bool async_pending_ = false, step_pending_ = false;
    std::vector<std::string> pending_steps_;
    std::vector<std::string> footer_lines_;
    std::unique_ptr<Toast> toast_;
};

} // namespace ui
} // namespace vhs
