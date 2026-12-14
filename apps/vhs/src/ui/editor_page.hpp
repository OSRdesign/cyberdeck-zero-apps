/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 UI (Edit and Merge, report 065 of the launcher repo, task E8): the Edit page (the owner's canvas A to E of 2026-12-13).
 * Not the camera-control stepper page (edit_page.hpp, an older name). The picture of the windowed player (the Controller's
 * playback_picture()), the seek bar (the kept range gold, the splits black ticks, the playhead white; a tap seeks, nothing is
 * dragged), the readout ("00:41.40 / 03:20.00", "3 pieces, 2:29 kept"), the note ("MJPEG scene: cuts are frame-exact.", the
 * key-frame note of an H.264 scene), the steps (a frame or a key frame, a second), Play / Pause, Start, Split (Remove on a mark,
 * its button red-brown), End, Save (blue), and the pieces: a list in the page (800x480, the tall portrait sizes) or Pieces (n)
 * and the sheet (canvas E: PIECES, the rows, Remove mark | Close). The ring of the app's blue marks Play (Space) as the canvas
 * draws it; every other control has its key (vhs_app_editor.cpp). Geometry from core/layout/editor_layout.hpp. The page's
 * buttons are not in the keyboard group: Enter is Split (plan 3.2), it must not also press a button. LVGL thread only.
 */
#pragma once

#include "core/app/controller.hpp"
#include "core/layout/editor_layout.hpp"
#include "notices.hpp"

#include "lvgl/lvgl.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vhs {
namespace ui {

struct EditorActions {
    std::function<void(int dir)> step_frame;   /* -1 / +1 */
    std::function<void(int seconds)> step_seconds;
    std::function<void()> play, start, split, end, save, pieces;
    std::function<void(std::int64_t ms)> seek; /* a tap on the bar, a pieces row */
    std::function<void()> sheet_remove, sheet_close;
};

class EditorPage {
public:
    EditorPage(lv_obj_t *root, const EditorLayout &geo, const EditorIn &in, EditorActions act);
    ~EditorPage();
    EditorPage(const EditorPage &) = delete;
    EditorPage &operator=(const EditorPage &) = delete;

    void show(bool on);
    void update(const vhs::EditView &v, const Notice &notice);
    void show_picture(const Picture &p);
    void clear_picture();
    const EditorLayout &geo() const { return geo_; }
    /* the H.264 note has no line here (Compact, the small squares): VHS shows it as a toast when the page opens */
    bool note_fits(const vhs::EditView &v) const;
    /* the pieces sheet (canvas E) */
    void open_sheet(bool on);
    bool sheet_shown() const { return sheet_on_; }
    /* the mark at the highlighted piece's start (Remove mark), -1 none */
    std::int64_t sheet_mark_ms() const;
    /* Up / Down in the sheet: the next / previous piece's start (-1: none) */
    std::int64_t sheet_step(int dir) const;

private:
    struct Row {
        lv_obj_t *obj = nullptr, *num = nullptr, *range = nullptr, *len = nullptr;
    };
    lv_obj_t *button(const Rect &r, const char *text, int px, std::uint32_t bg, int id);
    void set_button(lv_obj_t *b, const std::string &text, int px, std::uint32_t bg, std::uint32_t ink);
    void build_rows(lv_obj_t *box, std::vector<Row> &rows, int w, int row_h, int px, const std::vector<Piece> &pieces, bool card);
    void paint_rows(std::vector<Row> &rows, int sel);
    void place_sheet(int n);
    void paint_bar(const vhs::EditView &v);
    void set_note(const vhs::EditView &v);
    void set_readout(const vhs::EditView &v);
    static void button_cb(lv_event_t *e);
    static void bar_cb(lv_event_t *e);
    static void row_cb(lv_event_t *e);

    lv_obj_t *root_ = nullptr;
    EditorLayout geo_;
    EditorIn in_;
    EditorActions act_;
    lv_obj_t *panel_ = nullptr, *box_ = nullptr, *img_ = nullptr, *chip_ = nullptr;
    lv_obj_t *track_ = nullptr, *range_ = nullptr, *head_ = nullptr, *hit_ = nullptr;
    std::vector<lv_obj_t *> ticks_;
    lv_obj_t *time_ = nullptr, *count_ = nullptr, *note_ = nullptr;
    lv_obj_t *b_back_s_ = nullptr, *b_back_f_ = nullptr, *b_fwd_f_ = nullptr, *b_fwd_s_ = nullptr, *b_play_ = nullptr;
    lv_obj_t *b_start_ = nullptr, *b_split_ = nullptr, *b_end_ = nullptr, *b_pieces_ = nullptr, *b_save_ = nullptr;
    lv_obj_t *list_head_ = nullptr, *list_ = nullptr;
    std::vector<Row> list_rows_;
    /* the sheet */
    lv_obj_t *sdim_ = nullptr, *sbox_ = nullptr, *shead_ = nullptr, *slist_ = nullptr, *sremove_ = nullptr, *sclose_ = nullptr;
    std::vector<Row> sheet_rows_;
    bool sheet_on_ = false;
    std::unique_ptr<Toast> toast_;
    lv_image_dsc_t dsc_{};
    bool have_picture_ = false;
    /* what is shown (only changes are drawn) */
    std::vector<Piece> pieces_;
    std::vector<EditMark> marks_;
    int sel_ = -2;
    std::int64_t total_ = 0, pos_ = -1;
    std::string split_text_, note_key_, title_;
    bool playing_ = false, save_ok_ = true, on_mark_ = false;
    int pieces_n_ = -1;
};

} // namespace ui
} // namespace vhs
