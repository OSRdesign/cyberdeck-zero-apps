/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 (Edit and Merge, report 065 of the launcher repo, task E10): merge mode on the Scenes list, its geometry and its rows,
 * pure (unit-tested, group `mergeui`). The owner's canvas J (800x480): the header "Merge"; in the Scenes panel the movie rows, each a
 * numbered badge (blue, the pick order) or an empty ring, the name and one grey line (the meta, or "Not available: <reason>" on a
 * dimmed row); at the bottom a strip "2 scenes - 1:57 - 62 MB" with Cancel and Merge (blue).
 * Sizes are canvas J's pixels at 800x480 in canvas units u = TARGET / 44 (800x480 has u = 64 / 44): row 66 px = 45u, badge 36 px =
 * 25u, name 24 px = 16.5u, line 16 px = 11u, strip 76 px = 52u, buttons 52 px = 36u with 24 px words = 16.5u; every touch target at
 * least TARGET high (the 7 mm rule: canvas J's 52 px buttons are under 800x480's 64 px TARGET, so they grow), type at least CAPTION.
 * The grey line gets two lines where kMergeReasonSample does not fit one (320x480: a reason must stay readable). The strip goes
 * to two rows (the line over the two buttons, half the width each) where the line does not fit beside the buttons.
 * The Square class (k = side / 720): the Scenes list's square sizes (rows 96, name 26, line 20, the strip's words 22, buttons 26).
 * LVGL-free; `width` measures a text at a size (LVGL's own in the app).
 */
#pragma once

#include "app/controller.hpp"
#include "capture_layout.hpp"
#include "editor_layout.hpp"

#include <string>
#include <vector>

namespace vhs {

struct MergeIn {
    CaptureLayoutIn base; /* the page (w, h, body_y, TARGET, square, CAPTION) */
    int row = 44;         /* the ROW token */
};

struct MergeLayout {
    double u = 1, k = 1;
    bool square = false;
    bool portrait = false;
    Rect panel;            /* the Scenes panel (the same place and colour) */
    Rect list;             /* the rows' scrolling area */
    int row_h = 66;        /* at least TARGET */
    int row_radius = 10, ring = 3;
    /* in a row (x, y from the row's top left) */
    Rect badge;            /* the circle */
    int badge_px = 21, badge_ring = 3;
    int text_x = 64, text_w = 200;
    int name_y = 8, name_px = 24, name_line = 32;
    int meta_y = 40, meta_px = 16, meta_line = 22, meta_lines = 1;
    /* the strip */
    Rect strip;
    bool strip_stacked = false; /* the line over the two buttons */
    Rect strip_text;
    int strip_px = 22;
    Rect cancel, merge;
    int btn_px = 24, btn_radius = 12;
    /* the toast over the list's bottom */
    Rect toast;
    int toast_px = 12;
};

MergeLayout merge_layout(const MergeIn &in, const TextWidth &width);

/* The strip's longest usual line, for the fit (the real one is cut with dots past its room). */
constexpr const char *kMergeStripSample = "3 scenes - 12:40 - 1.6 GB";
/* A long reason line, for the fit of the grey line (one line or two) */
constexpr const char *kMergeReasonSample = "Not available: different format: H.264 1080p";

/* One row of merge mode: the Scenes list's row (Movies) with the merge state of its scene (MergeView, matched by name). */
struct MergeItem {
    std::string name, label, meta; /* the file, its row name, its meta line ("1:12 - H.264 720p - 38 MB") */
    int number = 0;                 /* the badge; 0 not chosen */
    bool available = false;         /* can be picked (or is) */
    std::string line;               /* the grey line: the meta, or merge_row_line() on a dimmed row */
};
/* The movie rows of `rows` (the list's, Movies filter: the pinned queue row and photos left out), in their order, each with its
 * MergeView state; a row MergeView does not list (a scan in between) is dimmed with "Not checked yet". */
std::vector<MergeItem> merge_items(const std::vector<SceneRow> &rows, const MergeView &v);
/* The index of `name` in items (-1 when not there). */
int merge_index_of(const std::vector<MergeItem> &items, const std::string &name);

} // namespace vhs
