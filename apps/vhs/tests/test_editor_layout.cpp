/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests (group `editui`, 0.8.0 task E8): the Edit page's geometry (core/layout/editor_layout.hpp) at the sizes of the brief
 * (800x480, 640x480, 480x480, 480x320, 320x480, 720x720) and the portrait ones (480x800, 480x640), MJPEG and H.264: the form
 * of each size, every button at least TARGET high, nothing outside the panel or under the header, no buttons overlapping, the
 * seek bar's touch box ROW high touching no button, the step words fitting their buttons, the inline list (800x480, 480x800)
 * or the Pieces (n) button, the pieces sheet; and the pure helpers (the readout's forms, a pieces row's cells, the piece on
 * show, the step sets).
 */
#include "check.hpp"

#include "app/edit_flow.hpp"
#include "edit/texts.hpp"
#include "layout/editor_layout.hpp"
#include "layout/scenes_layout.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace vhs;

namespace {

/* a Montserrat-like measure: about 0.56 em a letter, the arrows a whole em */
int fake_width(const std::string &s, int px)
{
    double w = 0;
    for (std::size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c >= 0xE0) { /* the chevrons (LV_SYMBOL_LEFT / RIGHT) */
            w += px;
            i += 3;
            continue;
        }
        if (c == ' ') w += 0.28 * px;
        else if (c == '.' || c == ',' || c == ':') w += 0.28 * px;
        else if (c == '-' || c == '(' || c == ')') w += 0.4 * px;
        else if (c >= 'A' && c <= 'Z') w += 0.68 * px;
        else if (c == 'm' || c == 'w') w += 0.85 * px;
        else w += 0.56 * px;
        ++i;
    }
    return static_cast<int>(w + 0.5);
}

bool inside(const Rect &in, const Rect &out)
{
    return in.x >= out.x && in.y >= out.y && in.right() <= out.right() && in.bottom() <= out.bottom();
}

bool overlap(const Rect &a, const Rect &b)
{
    return a.w > 0 && b.w > 0 && a.h > 0 && b.h > 0 && a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

struct Size {
    int w, h, body_y, target, row;
    bool square;
    int caption;
    EditorForm form;
    bool inline_list;
};

const Size kSizes[] = {
    {800, 480, 56, 64, 64, false, 18, EditorForm::Wide, true},
    {640, 480, 56, 79, 79, false, 18, EditorForm::Rows, false},
    {480, 480, 64, 80, 80, true, 20, EditorForm::Square, false},
    {480, 320, 40, 44, 44, false, 14, EditorForm::Compact, false},
    {320, 480, 40, 47, 47, false, 14, EditorForm::Rows, false},
    {720, 720, 64, 70, 70, true, 20, EditorForm::Square, false},
    {480, 800, 56, 60, 60, false, 18, EditorForm::Rows, true},
    {480, 640, 56, 63, 63, false, 18, EditorForm::Rows, false},
};

EditorIn input(const Size &z, bool key)
{
    EditorIn in;
    in.w = z.w;
    in.h = z.h;
    in.body_y = z.body_y;
    in.target = z.target;
    in.row = z.row;
    in.square = z.square;
    in.caption = z.caption;
    in.keyframes = key;
    return in;
}

void one_size(const Size &z, bool key)
{
    const EditorIn in = input(z, key);
    const EditorLayout l = editor_layout(in, fake_width);
    const Rect screen{0, z.body_y, z.w, z.h - z.body_y};
    const std::string tag = std::to_string(z.w) + "x" + std::to_string(z.h) + (key ? " h264" : " mjpeg");
    if (l.form != z.form) std::fprintf(stderr, "editui %s: form %d\n", tag.c_str(), static_cast<int>(l.form));
    CHECK(l.form == z.form);
    CHECK_EQ(l.list_inline, z.inline_list);
    CHECK(inside(l.panel, screen));
    /* the picture: 16:9, its width a multiple of 16, in the panel */
    CHECK(inside(l.picture, l.panel));
    CHECK_EQ(l.picture.w % 16, 0);
    CHECK_EQ(l.picture.h, l.picture.w * 9 / 16);
    CHECK(l.picture.w >= z.w / 3);
    if (l.picture.w < z.w / 3) std::fprintf(stderr, "editui %s: picture %dx%d\n", tag.c_str(), l.picture.w, l.picture.h);
    /* the buttons */
    std::vector<Rect> b = {l.back_s, l.back_f, l.play, l.fwd_f, l.fwd_s, l.start, l.split, l.end, l.save};
    if (!l.list_inline) b.push_back(l.pieces);
    CHECK_EQ(l.pieces.w == 0, l.list_inline);
    for (const Rect &r : b) {
        CHECK(r.h >= z.target);
        CHECK(r.w > 0);
        CHECK(inside(r, l.panel));
        if (!inside(r, l.panel) || r.h < z.target)
            std::fprintf(stderr, "editui %s: button %d,%d %dx%d\n", tag.c_str(), r.x, r.y, r.w, r.h);
    }
    for (std::size_t i = 0; i < b.size(); ++i)
        for (std::size_t j = i + 1; j < b.size(); ++j) CHECK(!overlap(b[i], b[j]));
    for (const Rect &r : b) CHECK(!overlap(r, l.picture));
    /* the seek bar: in the panel, its touch box ROW high and touching no button */
    CHECK(inside(l.bar, l.panel));
    CHECK(l.bar.w >= l.picture.w);
    CHECK(l.bar_hit.h >= z.row);
    CHECK(l.bar_hit.y <= l.bar.y && l.bar_hit.bottom() >= l.bar.bottom());
    CHECK(inside(l.bar_hit, screen));
    for (const Rect &r : b) {
        CHECK(!overlap(r, l.bar_hit));
        if (overlap(r, l.bar_hit)) std::fprintf(stderr, "editui %s: the bar's touch box %d..%d meets a button at %d,%d\n", tag.c_str(), l.bar_hit.y, l.bar_hit.bottom(), r.x, r.y);
    }
    /* the readout and the note */
    CHECK(inside(l.readout, l.panel));
    CHECK(l.readout.h >= l.time_px);
    if (l.note_lines > 0) {
        CHECK(inside(l.note, l.panel));
        for (const Rect &r : b) CHECK(!overlap(r, l.note));
    }
    /* CAPTION at least (the Square class: 14 px, its type scales with the panel, D-53) */
    const int floor_px = z.square ? 14 : z.caption;
    CHECK(l.time_px >= floor_px && l.readout_px >= floor_px && l.step_px >= floor_px && l.act_px >= floor_px && l.play_px >= floor_px);
    /* the step words fit their buttons */
    const std::vector<std::string> steps = {l.labels.back_s, l.labels.back_f, l.labels.fwd_f, l.labels.fwd_s};
    const std::vector<Rect> sb = {l.back_s, l.back_f, l.fwd_f, l.fwd_s};
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(!steps[i].empty());
        CHECK(fake_width(steps[i], l.step_px) + 2 <= sb[i].w);
    }
    /* the action words fit */
    for (const char *w : {"Start", "Remove", "End", "Save"}) CHECK(fake_width(w, l.act_px) + 2 <= l.start.w);
    if (!l.list_inline) CHECK(fake_width(l.pieces_short ? std::string(kPiecesShort) : editor_pieces_label(9), l.act_px) + 2 <= l.pieces.w);
    /* the inline list: two rows at least, under the head, in the panel */
    if (l.list_inline) {
        CHECK(inside(l.list, l.panel));
        CHECK(l.list.h >= 2 * z.row);
        CHECK(l.list_head.bottom() <= l.list.y);
        for (const Rect &r : b) CHECK(!overlap(r, l.list));
    }
    /* the chip and the toast lie on the picture */
    if (l.chip.w > 0) CHECK(inside(l.chip, l.picture));
    CHECK(inside(l.toast, l.picture));
    /* the pieces sheet: 3 pieces show whole; 40 scroll; the buttons TARGET high; under the header */
    for (int n : {1, 3, 40}) {
        const EditorSheet s = editor_sheet(l, in, n);
        CHECK(inside(s.box, screen));
        CHECK(inside(s.list, s.box) && inside(s.remove, s.box) && inside(s.close, s.box) && inside(s.head, s.box));
        CHECK(s.remove.h >= z.target && s.close.h >= z.target);
        CHECK(s.row >= z.row);
        CHECK(s.rows_shown >= 1 && s.rows_shown <= std::max(1, n));
        CHECK(!overlap(s.remove, s.close) && !overlap(s.list, s.remove));
        if (n == 3 && !l.list_inline) CHECK_EQ(s.rows_shown, 3);
        CHECK(fake_width("Remove mark", s.btn_px) + 2 <= s.remove.w);
    }
}

void sizes()
{
    for (const Size &z : kSizes) {
        one_size(z, false);
        one_size(z, true);
        /* an H.264 scene's page has the MJPEG page's picture (its words take what fits) */
        const EditorLayout m = editor_layout(input(z, false), fake_width), k = editor_layout(input(z, true), fake_width);
        CHECK(m.picture == k.picture);
        CHECK(m.form == k.form);
    }
}

void canvas_numbers()
{
    /* 480x320 (canvas C): the picture and its column at the panel's top, the bar across, the action row of five at the bottom */
    const EditorLayout c = editor_layout(input(kSizes[3], false), fake_width);
    CHECK_EQ(c.picture.w, 256);
    CHECK_EQ(c.picture.h, 144);
    CHECK_EQ(c.play.h, 44);
    CHECK(c.play.x > c.picture.right() && c.play.y == c.picture.y);
    CHECK(c.back_f.y == c.play.bottom() + c.gap && c.back_s.y == c.back_f.bottom() + c.gap);
    CHECK_EQ(c.bar.w, c.panel.w - 2 * 8);
    CHECK(c.start.y == c.split.y && c.split.y == c.pieces.y && c.pieces.y == c.save.y);
    CHECK(c.start.x < c.split.x && c.split.x < c.end.x && c.end.x < c.pieces.x && c.pieces.x < c.save.x);
    CHECK_EQ(c.note_lines, 0); /* the H.264 note is a toast there */
    /* 800x480 (canvas A): picture | column; Save in the action row; PIECES under it */
    const EditorLayout a = editor_layout(input(kSizes[0], false), fake_width);
    CHECK(a.back_s.y == a.picture.y && a.play.y == a.back_s.bottom() + a.gap && a.start.y == a.play.bottom() + a.gap);
    CHECK(a.save.y == a.start.y && a.save.x > a.end.x);
    CHECK(a.list_head.y > a.save.bottom());
    CHECK(a.labels == (StepLabels{"-1 s", "-frame", "+frame", "+1 s"}));
    CHECK(a.note_lines >= 1);
    CHECK(a.chip.w > 0);
    /* 320x480 (canvas D): the row of five, Start | Split | End, Pieces (n) | Save */
    const EditorLayout d = editor_layout(input(kSizes[4], false), fake_width);
    CHECK(d.back_s.y == d.play.y && d.play.y == d.fwd_s.y);
    CHECK(d.back_s.x < d.back_f.x && d.back_f.x < d.play.x && d.play.x < d.fwd_f.x && d.fwd_f.x < d.fwd_s.x);
    CHECK(d.start.y == d.end.y && d.pieces.y == d.save.y && d.pieces.y > d.start.y);
    CHECK_EQ(d.picture.w, 288);
    CHECK(d.labels == (StepLabels{"-1s", "-f", "+f", "+1s"}));
    /* 640x480: canvas B's words fit the row of five; the readout and the note beside the picture */
    const EditorLayout b = editor_layout(input(kSizes[1], true), fake_width);
    CHECK(b.readout.x > b.picture.right() && b.note.x > b.picture.right());
    CHECK(b.note_lines >= 2);
    CHECK(b.labels.back_f.find("key") != std::string::npos);
    /* the squares: the picture across (centred), the chip */
    const EditorLayout q = editor_layout(input(kSizes[5], false), fake_width);
    CHECK(q.picture.w >= 448 && q.chip.w > 0);
    CHECK(q.start.y == q.pieces.y && q.pieces.y == q.save.y); /* one action row of five */
    CHECK(q.play.h >= 80 * 720 / 720 && q.start.h == q.play.h);
    /* 480x800: the inline list under Start | Split | End | Save */
    const EditorLayout p = editor_layout(input(kSizes[6], false), fake_width);
    CHECK(p.list_inline && p.save.y == p.start.y && p.list.h >= 2 * 60);
}

void step_sets()
{
    const std::vector<StepLabels> c = editor_step_sets(EditorForm::Compact, false);
    CHECK(c.size() >= 2);
    CHECK_EQ(c.back().back_f, std::string("\xEF\x81\x93" "f")); /* canvas C: "◀f" */
    const std::vector<StepLabels> ck = editor_step_sets(EditorForm::Compact, true);
    CHECK_EQ(ck.front().back_f, std::string("\xEF\x81\x93 key frame")); /* canvas B */
    CHECK_EQ(ck.front().fwd_f, std::string("key frame \xEF\x81\x94"));
    const std::vector<StepLabels> w = editor_step_sets(EditorForm::Wide, false);
    CHECK(w.front() == (StepLabels{"-1 s", "-frame", "+frame", "+1 s"})); /* canvas A */
    /* the pick: the first set that fits, else the last */
    CHECK(editor_pick_steps(w, fake_width, 16, 200) == w.front());
    CHECK(editor_pick_steps(w, fake_width, 16, 30) == w.back());
    CHECK(editor_pick_steps(w, fake_width, 16, 1) == w.back());
}

void readout_forms()
{
    const std::vector<ReadoutForm> f = editor_readout_forms("00:41.40", "03:20.00", "3 pieces, 2:29 kept");
    CHECK(f.size() >= 4);
    CHECK_EQ(f[0].left, std::string("00:41.40 / 03:20.00"));
    CHECK_EQ(f[0].right, std::string("3 pieces, 2:29 kept"));
    CHECK_EQ(f[1].right, std::string("3 pieces, 2:29"));
    CHECK_EQ(f[2].left, std::string("00:41.40 / 03:20")); /* canvas D */
    CHECK_EQ(f[2].right, std::string("3 pieces"));
    CHECK_EQ(f.back().left, std::string("00:41.40"));
    /* one piece, an hour */
    const std::vector<ReadoutForm> g = editor_readout_forms("1:02:03.04", "1:10:00.00", "1 piece, 1:10:00 kept");
    CHECK_EQ(g[2].right, std::string("1 piece"));
    CHECK_EQ(g[2].left, std::string("1:02:03.04 / 1:10:00"));
}

void pieces()
{
    Piece a;
    a.index = 2;
    a.start_ms = 41400;
    a.end_ms = 80000;
    const PieceCells c = editor_piece_cells(a);
    CHECK_EQ(c.num, std::string("2"));
    CHECK_EQ(c.length, std::string("38.6 s"));
    CHECK(c.range.find(" - ") != std::string::npos);
    CHECK_EQ(c.range, mark_time_text(41400) + " - " + mark_time_text(80000));
    Piece b;
    b.index = 3;
    b.start_ms = 80000;
    b.end_ms = 161000;
    CHECK_EQ(editor_piece_cells(b).length, kept_time_text(81000)); /* a minute and over: "1:21" */
    Piece z;
    z.index = 1;
    z.start_ms = 12000;
    z.end_ms = 41400;
    const std::vector<Piece> ps = {z, a, b};
    CHECK_EQ(editor_piece_at(ps, 0), -1);   /* before the start */
    CHECK_EQ(editor_piece_at(ps, 12000), 0);
    CHECK_EQ(editor_piece_at(ps, 41399), 0);
    CHECK_EQ(editor_piece_at(ps, 41400), 1); /* on the split: the piece it starts */
    CHECK_EQ(editor_piece_at(ps, 160999), 2);
    CHECK_EQ(editor_piece_at(ps, 161000), -1);
    CHECK_EQ(editor_piece_at({}, 5), -1);
    CHECK_EQ(editor_pieces_label(3), std::string("Pieces (3)"));
}

/* E8: a movie's options sheet has one row more (Edit after Play): its box holds the seven rows where they fit, else as many as fit (it
 * scrolls), in the panel, the note under the rows; a photo's sheet keeps its six */
void movie_sheet()
{
    for (const Size &z : kSizes) {
        ScenesLayoutIn sin;
        sin.base.w = z.w;
        sin.base.h = z.h;
        sin.base.body_y = z.body_y;
        sin.base.target = z.target;
        sin.base.square = z.square;
        sin.base.caption = z.caption;
        sin.row = z.row;
        sin.list_row = z.row * 5 / 7;
        const ScenesLayout l = scenes_layout(sin);
        CHECK(l.sheet_movie.h >= l.sheet.h);
        CHECK(l.sheet_movie_rows_h >= l.sheet_rows_h);
        CHECK(l.sheet_movie_rows_h <= kSheetRowsMovie * l.sheet_row_h);
        CHECK(l.sheet_movie.x >= l.panel.x && l.sheet_movie.y >= l.panel.y && l.sheet_movie.bottom() <= l.panel.bottom());
        CHECK(l.sheet_movie.right() <= l.panel.right());
        if (l.sheet_movie_note.h > 0) CHECK(l.sheet_row_y + l.sheet_movie_rows_h <= l.sheet_movie_note.y && l.sheet_movie_note.bottom() <= l.sheet_movie.h);
        /* the photo's sheet is the one it always was */
        CHECK(l.sheet_rows_h <= kSheetRows * l.sheet_row_h);
    }
}

/* E9: the dialogs' words of the owner's canvas F / G / I */
void texts()
{
    CHECK_EQ(edit_box_new_text(3, 149000, 820ull * 1000 * 1000), std::string("3 new scenes, 2:29, about 820 MB. The original stays."));
    CHECK_EQ(edit_replace_note(3), std::string("The original is replaced by the first piece; the others are new scenes."));
    CHECK_EQ(edit_replace_note(1), std::string("The original is replaced by the edited scene."));
    CHECK_EQ(edit_replace_text("Scene 2026-12-13 14-02"),
             std::string("Scene 2026-12-13 14-02 will be replaced by the edited scene. This cannot be undone. The original is deleted only "
                         "after the new files are written and checked."));
    CHECK_EQ(edit_leave_text(3), std::string("The marks are lost. 3 pieces were not saved."));
    CHECK_EQ(edit_leave_text(1), std::string("The marks are lost. 1 piece was not saved."));
    CHECK_EQ(std::string(kEditReplaceTitle), std::string("Replace the original?"));
}

} // namespace

void test_editor_layout()
{
    sizes();
    canvas_numbers();
    step_sets();
    readout_forms();
    pieces();
    movie_sheet();
    texts();
}
