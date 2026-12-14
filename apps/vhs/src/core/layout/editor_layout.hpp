/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 (Edit and Merge, report 065 of the launcher repo, task E8): the Edit page's geometry, pure (unit-tested, group
 * `editui`). Not the camera-control stepper page (edit_layout.hpp, an older name): this is the scene editor.
 *
 * The owner's canvas (vhs4: A-Edit-800, B-Edit-H264-640, C-Edit-480x320, D-Edit-320x480, E-Pieces-sheet-480x320) draws four
 * forms; every control here is at least TARGET high (the 7 mm rule), where the canvas draws 44 px rows on larger targets the
 * forms below give way as noted. Sizes in canvas units u = TARGET / 44 (the 480x320 canvas is the unit), the Square class in
 * k = side / 720 (S(), F()) with u = 2k.
 *   Wide      (landscape where the column holds its rows and two list rows: 800x480) canvas A: the picture with the scene's chip,
 *             the seek bar, the readout, the note; the column at the right: the four steps, Play, Start | Split | End | Save (canvas
 *             C's action row: with Save in its own row the 64 px rows leave no room for one row of the list), then PIECES and the
 *             list, inline, rows ROW high (it scrolls).
 *   Compact   (landscape where a three-row column beside the picture and one action row fit: 480x320) canvas C: the picture and
 *             the column (Play, the frame pair, the second pair), the bar, the readout, one row Start | Split | End | Pieces (n)
 *             | Save (the brief: the pieces open as a sheet here). No note line: an H.264 scene's note is a toast when it opens.
 *   Rows      (everything else that is not Square: portrait 320x480 / 480x640 / 480x800, and 640x480 where canvas B's column of
 *             five 44 px buttons would be 5 x 79 px) canvas D: one row of five (-1 s, -frame, Play, +frame, +1 s), the action
 *             row(s). Portrait: the picture across, then the bar, the readout and the note; the list inline where two rows fit
 *             (Save in the action row), else Start | Split | End and Pieces (n) | Save (canvas D). Landscape (640x480): the
 *             picture at the left with the scene's chip, the readout and the note beside it, the bar under them, then the two
 *             rows (the action row of five).
 *   Square    (the layout service's Square class, no canvas): the picture across with the chip, the bar, the readout, the note,
 *             the row of five steps and Play, the action row of five with Pieces (n).
 * The step buttons' words are chosen by what fits (editor_step_sets): canvas A "-1 s" "-frame", canvas B / C "◀ 1 s", "◀ key
 * frame" ... (drawn with the font's chevrons, LV_SYMBOL_LEFT / RIGHT: it has no triangles), the short forms of canvas C / D. LVGL-free; `width` measures a text at a size (LVGL's own in the app).
 */
#pragma once

#include "capture_layout.hpp"
#include "edit/plan.hpp"

#include <functional>
#include <string>
#include <vector>

namespace vhs {

using TextWidth = std::function<int(const std::string &, int)>;

struct EditorIn {
    int w = 0, h = 0;
    int body_y = 0;      /* under the header */
    int target = 44;     /* TARGET */
    int row = 44;        /* ROW (the list rows, the bar's touch box) */
    bool square = false; /* the layout service's Square class */
    int caption = 14;    /* CAPTION: the smallest type */
    bool keyframes = false; /* an H.264 scene: the key-frame step words */
};

enum class EditorForm { Wide, Compact, Rows, Square };

/* The four step buttons' words, in time order (a second back, a frame back, a frame on, a second on). */
struct StepLabels {
    std::string back_s, back_f, fwd_f, fwd_s;
    bool operator==(const StepLabels &o) const { return back_s == o.back_s && back_f == o.back_f && fwd_f == o.fwd_f && fwd_s == o.fwd_s; }
};

struct EditorLayout {
    EditorForm form = EditorForm::Compact;
    bool portrait = false;
    double u = 1, k = 1;
    int gap = 6, radius = 8, ring = 3;
    Rect panel, picture;
    /* the scene's chip over the picture's top left (Wide, Square, Rows landscape; canvas A): w 0 = none */
    Rect chip;
    int chip_px = 14;
    /* the seek bar: the track (the kept range gold, the splits black ticks, the white playhead) and its touch box, ROW high at
     * least, touching no button */
    Rect bar, bar_hit;
    int tick_w = 4, head_w = 6, head_over = 2;
    /* the readout: "00:41.40 / 03:20.00" left (white), "3 pieces, 2:29 kept" right (muted) */
    Rect readout;
    int time_px = 14, readout_px = 14;
    /* the note ("MJPEG scene: cuts are frame-exact.", the key-frame note): h 0 = no line (Compact: the H.264 note is a toast) */
    Rect note;
    int note_px = 14, note_lines = 0;
    /* the buttons */
    Rect back_s, back_f, play, fwd_f, fwd_s;
    Rect start, split, end, pieces, save; /* pieces.w 0: the list is inline */
    bool pieces_short = false;            /* "Pieces" where "Pieces (9)" does not fit its button (the count is in the readout) */
    StepLabels labels;
    int step_px = 14, play_px = 14, act_px = 14;
    /* the inline list (Wide; portrait where two rows fit) */
    bool list_inline = false;
    Rect list_head, list;
    int list_head_px = 14, list_px = 14, list_row = 44;
    /* the toast over the picture's bottom (as the Playback page) */
    Rect toast;
    int toast_px = 12;
};

/* The pieces sheet (canvas E): a dark box over the dimmed page, "PIECES", the rows (ROW high; it scrolls past the room), Remove mark
 * | Close. */
struct EditorSheet {
    Rect box, head, list, remove, close;
    int head_px = 14, row_px = 14, btn_px = 14, row = 44, pad = 8, radius = 12;
    int rows_shown = 0;
};

EditorLayout editor_layout(const EditorIn &in, const TextWidth &width);
EditorSheet editor_sheet(const EditorLayout &l, const EditorIn &in, int pieces);

/* The step words a form may use, the longest first (MJPEG or key frames). */
std::vector<StepLabels> editor_step_sets(EditorForm form, bool keyframes);
/* The first set whose words all fit `room` px at `px` (the last set when none does). */
StepLabels editor_pick_steps(const std::vector<StepLabels> &sets, const TextWidth &width, int px, int room);

/* The readout's forms, the longest first: {"00:41.40 / 03:20.00", "3 pieces, 2:29 kept"}, then without " kept", then
 * {"00:41.40 / 03:20", "3 pieces"} (canvas D), then {"00:41.40", "3 pieces"}. */
struct ReadoutForm {
    std::string left, right;
};
std::vector<ReadoutForm> editor_readout_forms(const std::string &pos, const std::string &duration, const std::string &readout);

/* A pieces row's three cells (canvas: the number muted, the range, the length muted right): "2", "00:41.40 - 01:20.00", "38.6 s". */
struct PieceCells {
    std::string num, range, length;
};
PieceCells editor_piece_cells(const Piece &p);
/* The piece the frame on show lies in (the highlighted row); -1 when none (outside the kept part). */
int editor_piece_at(const std::vector<Piece> &pieces, std::int64_t pos_ms);
/* "Pieces (3)"; kPiecesShort where that does not fit */
constexpr const char *kPiecesShort = "Pieces";
std::string editor_pieces_label(int n);

} // namespace vhs
