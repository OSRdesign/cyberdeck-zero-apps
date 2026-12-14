/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests (group `mergeui`, 0.8.0 task E10): merge mode's geometry (core/layout/merge_layout.hpp) at the sizes of the brief (800x480,
 * 640x480, 480x480, 480x320, 320x480, 720x720) and the portrait ones (480x800, 480x640): every row and button at least TARGET high, the
 * list, the strip and the toast inside the panel and not overlapping, the badge and the lines inside a row, the strip's line beside the
 * buttons where it fits (800x480 as canvas J) and over them where it does not (320x480), the grey line two lines in portrait; the rows
 * (merge_items: the Movies rows with their badge or their reason, the queue row and photos left out), the reason line, the box's
 * words (merge_box_words) and the options sheet's eight movie rows (ScenesLayout).
 */
#include "check.hpp"

#include "app/edit_flow.hpp"
#include "edit/texts.hpp"
#include "layout/merge_layout.hpp"
#include "layout/scenes_layout.hpp"

#include <string>
#include <vector>

using namespace vhs;

/* CHECK with the size it failed at */
#define CHECK_MSG(c, at)                                                                                               \
    do {                                                                                                               \
        if (c) ++g_pass;                                                                                               \
        else {                                                                                                         \
            ++g_fail;                                                                                                  \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed at %s\n", __FILE__, __LINE__, #c, at);                        \
        }                                                                                                              \
    } while (0)

namespace {

int fake_width(const std::string &s, int px)
{
    double w = 0;
    for (char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c == ' ' || c == '.' || c == ',' || c == ':') w += 0.28 * px;
        else if (c == '-') w += 0.4 * px;
        else if (c >= 'A' && c <= 'Z') w += 0.68 * px;
        else if (c == 'm' || c == 'w') w += 0.85 * px;
        else w += 0.56 * px;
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
    bool stacked; /* the strip's line over the buttons */
};

const Size kSizes[] = {
    {800, 480, 56, 64, 64, false, 18, false}, {640, 480, 56, 79, 79, false, 18, true}, {480, 480, 64, 80, 80, true, 20, false},
    {480, 320, 40, 44, 44, false, 14, false}, {320, 480, 40, 47, 47, false, 14, true}, {720, 720, 64, 70, 70, true, 20, false},
    {480, 800, 56, 60, 60, false, 18, true},  {480, 640, 56, 63, 63, false, 18, true},
};

MergeIn input(const Size &z)
{
    MergeIn in;
    in.base.w = z.w;
    in.base.h = z.h;
    in.base.body_y = z.body_y;
    in.base.target = z.target;
    in.base.square = z.square;
    in.base.caption = z.caption;
    in.row = z.row;
    return in;
}

SceneRow row(const std::string &name, const std::string &label, SceneKind kind = SceneKind::Movie, bool queue = false)
{
    SceneRow r;
    r.e.name = name;
    r.e.kind = kind;
    r.label = label;
    r.meta = "00:10 - 9 MB - MJPEG 720p";
    r.queue = queue;
    return r;
}

void geometry()
{
    for (const Size &z : kSizes) {
        const MergeLayout l = merge_layout(input(z), fake_width);
        const std::string at = std::to_string(z.w) + "x" + std::to_string(z.h);
        CHECK_MSG(l.square == z.square, at.c_str());
        CHECK_MSG(l.panel.y >= z.body_y, at.c_str());
        CHECK_MSG(inside(l.list, l.panel), at.c_str());
        CHECK_MSG(inside(l.strip, l.panel), at.c_str());
        CHECK_MSG(!overlap(l.list, l.strip), at.c_str());
        CHECK_MSG(inside(l.cancel, l.strip) && inside(l.merge, l.strip), at.c_str());
        CHECK_MSG(inside(l.strip_text, l.strip), at.c_str());
        CHECK_MSG(!overlap(l.cancel, l.merge) && !overlap(l.strip_text, l.cancel) && !overlap(l.strip_text, l.merge), at.c_str());
        CHECK_MSG(l.cancel.h >= z.target && l.merge.h >= z.target, at.c_str());
        CHECK_MSG(l.cancel.w >= z.target && l.merge.w >= z.target, at.c_str());
        /* the buttons' words fit them */
        CHECK_MSG(fake_width(kMergeCancel, l.btn_px) <= l.cancel.w - 4 && fake_width(kMergeTitle, l.btn_px) <= l.merge.w - 4, at.c_str());
        CHECK_MSG(l.strip_stacked == z.stacked, at.c_str());
        if (!l.strip_stacked) CHECK_MSG(fake_width(kMergeStripSample, l.strip_px) <= l.strip_text.w, at.c_str());
        /* rows: TARGET high, at least two in view, the badge and the lines inside */
        CHECK_MSG(l.row_h >= z.target, at.c_str());
        CHECK_MSG(l.list.h >= 2 * l.row_h, at.c_str());
        CHECK_MSG(l.badge.x >= 0 && l.badge.y >= 0 && l.badge.bottom() <= l.row_h && l.badge.right() < l.text_x, at.c_str());
        CHECK_MSG(l.name_y >= 0 && l.meta_y + l.meta_lines * l.meta_line <= l.row_h, at.c_str());
        CHECK_MSG(l.text_x + l.text_w <= l.list.w, at.c_str());
        CHECK_MSG(l.meta_lines == (fake_width(kMergeReasonSample, l.meta_px) > l.text_w ? 2 : 1), at.c_str());
        if (z.w == 320 || (z.w == 800 && z.h == 480) || z.w == 640 || z.w == 720) CHECK_MSG(l.meta_lines == (z.w == 320 ? 2 : 1), at.c_str());
        /* the type: CAPTION at least (the Square class: its own scale, 12 px at least) */
        const int cap = z.square ? 12 : z.caption;
        CHECK_MSG(l.meta_px >= cap && l.strip_px >= cap && l.badge_px >= cap && l.name_px >= l.meta_px, at.c_str());
        /* the toast lies over the list, clear of the strip */
        CHECK_MSG(inside(l.toast, l.panel) && !overlap(l.toast, l.strip), at.c_str());
    }
    /* canvas J (800x480): the 66 px rows, the 24 px names, 16 px lines (in u = 64 / 44) */
    const MergeLayout l = merge_layout(input(kSizes[0]), fake_width);
    CHECK(l.row_h >= 64 && l.row_h <= 70); /* 66 on the canvas */
    CHECK_EQ(l.name_px, 24);
    CHECK_EQ(l.meta_px, 18); /* 16 px on the canvas; CAPTION is 18 there */
    CHECK_EQ(l.badge.w, 36);
    CHECK(l.cancel.h == 64 && l.merge.h == 64); /* canvas 52 px: TARGET */
}

void rows_and_words()
{
    MergeView v;
    v.open = true;
    v.chosen = {"b.mkv", "a.mkv"};
    MergeRowState s;
    s.name = "a.mkv";
    s.number = 2;
    s.available = true;
    v.rows.push_back(s);
    s = MergeRowState();
    s.name = "b.mkv";
    s.number = 1;
    s.available = true;
    v.rows.push_back(s);
    s = MergeRowState();
    s.name = "c.mp4";
    s.reason = std::string(kMergeNotAvailable) + kMergeFormat + "H.264 720p";
    v.rows.push_back(s);
    s = MergeRowState();
    s.name = "d.mkv";
    s.pending = true;
    s.reason = std::string(kMergeNotAvailable) + kMergeUnknown;
    v.rows.push_back(s);
    s = MergeRowState();
    s.name = "e.mkv";
    s.available = true;
    v.rows.push_back(s);
    const std::vector<SceneRow> rows = {row("queue", "Convert queue", SceneKind::Movie, true), row("a.mkv", "A"), row("p.jpg", "P", SceneKind::Photo),
                                        row("b.mkv", "B"), row("c.mp4", "C"), row("d.mkv", "D"), row("e.mkv", "E"), row("f.mkv", "F")};
    const std::vector<MergeItem> it = merge_items(rows, v);
    CHECK_EQ(static_cast<int>(it.size()), 6); /* the queue row and the photo left out */
    CHECK_EQ(it[0].name, std::string("a.mkv"));
    CHECK_EQ(it[0].number, 2);
    CHECK_EQ(it[1].number, 1);
    CHECK(it[0].available && it[0].line == "00:10 - 9 MB - MJPEG 720p");
    CHECK(!it[2].available);
    CHECK_EQ(it[2].line, std::string("Not available: different format: H.264 720p"));
    CHECK_EQ(it[3].line, std::string("Not checked yet"));
    CHECK(it[4].available && it[4].number == 0);
    CHECK(!it[5].available && it[5].line == "Not checked yet"); /* not in the view (a scan in between) */
    CHECK_EQ(merge_index_of(it, "e.mkv"), 4);
    CHECK_EQ(merge_index_of(it, "zz"), -1);

    /* the reason line: the word lowered, not a codec */
    MergeRowState r;
    r.reason = std::string(kMergeNotAvailable) + kMergeSize + "1920x1080";
    CHECK_EQ(merge_row_line(r), std::string("Not available: different size: 1920x1080"));
    r.reason = std::string(kMergeNotAvailable) + "H.264 scenes";
    CHECK_EQ(merge_row_line(r), std::string("Not available: H.264 scenes"));
    r.reason = kMergeDamaged; /* without the prefix */
    CHECK_EQ(merge_row_line(r), std::string("Not available: damaged scene"));
    r.available = true;
    CHECK_EQ(merge_row_line(r), std::string(""));

    /* the box (canvas K) */
    SaveView sv;
    sv.kind = SaveView::Kind::Merge;
    sv.scenes = 2;
    sv.name = "scene_022";
    sv.length = "1:57";
    sv.size = "62 MB";
    MergeBoxWords w = merge_box_words(sv);
    CHECK_EQ(w.title, std::string("Merge 2 scenes"));
    CHECK_EQ(w.summary, std::string("New scene: scene_022\nLength 1:57, about 62 MB."));
    CHECK_EQ(w.keep_text, std::string("Both scenes stay. (default)"));
    CHECK_EQ(w.delete_text, std::string("Asks once more. Locked scenes always stay."));
    CHECK(w.delete_ok);
    sv.scenes = 3;
    sv.locked = 1;
    sv.parts_note = "Written in 2 parts of 4 GiB.";
    w = merge_box_words(sv);
    CHECK_EQ(w.keep_text, std::string("The 3 scenes stay. (default)"));
    CHECK_EQ(w.delete_text, std::string("Asks once more. 1 locked scene stays."));
    CHECK_EQ(w.summary, std::string("New scene: scene_022\nLength 1:57, about 62 MB.\nWritten in 2 parts of 4 GiB."));
    sv.locked = 3;
    w = merge_box_words(sv);
    CHECK(!w.delete_ok);
    CHECK_EQ(w.delete_text, std::string(kMergeAllLocked));
    /* the confirmation (canvas L) */
    CHECK_EQ(merge_delete_title(2), std::string("Delete the 2 original scenes?"));
    CHECK_EQ(std::string(kMergeDeleteText), std::string("They are deleted only after the new scene is written and checked. A locked scene stays."));
}

void sheet()
{
    /* the options sheet's movie form has eight rows (Play, Edit, Merge, Rename, Lock, Convert, Copy, Delete): all, or as many as fit
     * with the note showing (it scrolls) */
    CHECK_EQ(kSheetRowsMovie, 8);
    for (const Size &z : kSizes) {
        ScenesLayoutIn in;
        in.base.w = z.w;
        in.base.h = z.h;
        in.base.body_y = z.body_y;
        in.base.target = z.target;
        in.base.square = z.square;
        in.base.caption = z.caption;
        in.row = z.row;
        in.list_row = z.row;
        const ScenesLayout s = scenes_layout(in);
        const std::string at = std::to_string(z.w) + "x" + std::to_string(z.h);
        CHECK_MSG(s.sheet_movie_rows_h >= s.sheet_row_h, at.c_str());
        CHECK_MSG(s.sheet_movie_rows_h <= kSheetRowsMovie * s.sheet_row_h, at.c_str());
        CHECK_MSG(s.sheet_movie.bottom() <= s.panel.bottom() && s.sheet_movie.y >= s.panel.y, at.c_str());
        CHECK_MSG(s.sheet_row_h >= z.row, at.c_str());
    }
}

} // namespace

void test_merge_layout()
{
    geometry();
    rows_and_words();
    sheet();
}
