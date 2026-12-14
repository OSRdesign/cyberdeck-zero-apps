/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0, Edit and Merge (owner rulings D34 / D35 and those of 2026-12-13; report 065 of the launcher repo, task E7): what the
 * Controller's two flows show (controller_edit.cpp) and the pure pieces they share. LVGL-free; the pages and dialogs (E8-E10)
 * read these views and call the Controller's edit_* / save_* / merge_* commands.
 *
 *   EditView      the Edit page: the scene, the frame on show (pos_ms: the frame the marks use), the marks (Start, End, the
 *                 Splits), the pieces, the readout "3 pieces, 2:29 kept", what Split reads there (Split / Remove), the key-frame
 *                 note of an H.264 scene, whether Save can go, the leave question ("Leave without saving?")
 *   MergeView     merge mode on the Scenes list: one entry per movie row (its badge number, or why it cannot join: "Not
 *                 available: Different size: 1920x1080", "Not checked yet" while its facts are read), the strip ("3 scenes -
 *                 12:40 - 1.6 GB") and whether Merge can go
 *   SaveView      the modal steps of both flows: the save box (Edit: Save as new files / Replace original, the summary "3 new
 *                 scenes, 2:29, about 820 MB", the space; Merge: the new name, length, size, the parts note, Keep / Delete
 *                 originals), the one confirmation (Replace; Delete originals), the progress dialog (title, line, bar, Cancel)
 *   SaveJob      the save's thread and the scenes worker hand their results over through it (mutex; the UI thread polls)
 */
#pragma once

#include "edit/commit.hpp"
#include "edit/plan.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace vhs {

struct EditMark {
    std::int64_t ms = 0;
    MarkKind kind = MarkKind::None;
};

struct EditView {
    bool open = false;
    std::string name, title;      /* the file and its stem */
    bool from_playback = false;   /* opened with T on the Playback page (the movie stays open when Edit is left) */
    bool keyframe_cuts = false;   /* H.264: marks and steps on key frames */
    std::string keyframe_note;    /* "H.264 scenes are cut at key frames, about every second." ("" for MJPEG) */
    std::int64_t pos_ms = 0;      /* the frame on show: Start, End and Split use it */
    std::int64_t duration_ms = 0;
    std::string pos_text, duration_text; /* "00:12.40", "03:20.00" */
    bool playing = false;
    bool stepping = false;        /* a step is on its way */
    bool at_first = false, at_last = false; /* a step stayed at the file's first / last frame */
    std::vector<EditMark> marks;  /* rising */
    bool has_start = false, has_end = false;
    std::int64_t start_ms = 0, end_ms = 0, out_ms = 0; /* the first frame kept, the End mark's frame, the kept part's end */
    std::vector<Piece> pieces;
    std::vector<std::string> piece_rows; /* "1  00:00.00 - 00:12.40  12.4 s" */
    std::string readout;          /* "3 pieces, 2:29 kept" */
    MarkKind mark_here = MarkKind::None; /* a mark on the frame shown */
    std::string split_label;      /* "Split", or "Remove" on a mark */
    bool can_save = false;
    std::string save_why;         /* "Nothing to save: ..." when it cannot */
    bool leave_asking = false;    /* the question is open */
    std::string leave_title, leave_text;
};

struct MergeRowState {
    std::string name;
    int number = 0;               /* its badge (1, 2, 3 ...); 0 not chosen */
    bool available = false;       /* can be added (or is chosen) */
    bool pending = false;         /* its facts are still being read ("Not checked yet") */
    std::string reason;           /* "Not available: <why>" when not available */
};

struct MergeView {
    bool open = false;
    std::vector<std::string> chosen; /* in order (number 1 first) */
    std::vector<MergeRowState> rows; /* the movie rows of the list, in its order */
    std::string strip;               /* "3 scenes - 12:40 - 1.6 GB" */
    bool can_merge = false;
    std::string merge_why;           /* "Merging needs two scenes." ... when it cannot */
    bool probing = false;            /* the join facts are being read */
    std::uint64_t gen = 0;           /* +1 at every change */
};

struct SaveView {
    enum class Stage { Idle, Box, Confirm, Progress };
    enum class Kind { Edit, Merge };
    Stage stage = Stage::Idle;
    Kind kind = Kind::Edit;
    /* the Edit box */
    bool replace = false;         /* Replace original chosen (Save as new files is the default) */
    bool replace_ok = false;      /* offered (not on a locked scene) */
    std::string replace_why;      /* "The scene is locked." */
    std::string summary;          /* "3 new scenes, 2:29, about 820 MB" */
    /* E9 (canvas F): the two choices' second lines: "3 new scenes, 2:29, about 820 MB. The original stays." and "The original is
     * replaced by the first piece; the others are new scenes." (a locked scene: replace_why) */
    std::string new_text, replace_text;
    /* the Merge box */
    std::string name;             /* "scene_022" (the number the merge will get, unless another scene takes it first) */
    std::string length, size;     /* "12:40", "1.6 GB" */
    std::string parts_note;       /* "Written in 2 parts of 4 GiB." ("" when one file) */
    bool delete_originals = false; /* Keep originals is the default */
    int locked = 0;               /* chosen scenes that are locked (they stay) */
    int scenes = 0;               /* E10: the scenes chosen (the box's title "Merge 2 scenes") */
    /* both boxes */
    std::string space_short;      /* "1.2 GB free, 3.6 GB needed." (Save / Merge dimmed) */
    bool can_go = false;
    /* the confirmation */
    std::string confirm_title, confirm_text;
    /* the progress dialog */
    std::string title;            /* "Saving 2 of 3", "Merging 1 of 3" */
    std::string text;             /* the scene ("scene_014 ... .mkv") */
    std::string progress;         /* "630 MB of 1.4 GB, about 40 s left" */
    double fraction = 0;
    bool cancel_offered = false;  /* not while the commit runs (milliseconds) */
    bool cancelling = false;
};

/* ---- the pure texts (unit-tested) */
/* "3 new scenes, 2:29, about 820 MB"; Replace: "Replaces the original: 3 scenes, 2:29, about 820 MB" */
std::string edit_save_summary(int pieces, std::int64_t kept_ms, std::uint64_t bytes, bool replace);
/* "Saving", "Saving 2 of 3", "Merging 1 of 3", "Checking 2 of 3" */
std::string save_progress_title(bool merge, bool checking, int n, int of);
/* Copy's line: "Preparing", "630 MB of 1.4 GB, about 40 s left" */
std::string save_progress_line(std::uint64_t done, std::uint64_t total, std::int64_t eta_s);
/* "Written in 2 parts of 4 GiB." when the merge's bytes pass the split limit (split_bytes 0 = Split Off: ""); the recorder's
 * split rule keeps 16 MiB under the limit */
std::string merge_parts_note(std::uint64_t bytes, std::uint64_t split_bytes);
/* "Delete the 3 original scenes?" */
std::string merge_delete_title(int n);
/* "scene_022" of "scene_022_20261213-153000.mkv" (the stem without the time, the tag and the part); a foreign name: its stem */
std::string scene_short_name(const std::string &name);
/* The done toasts: "Saved 3 new scenes.", "The original scene was replaced.", "The original scene was replaced by 3 scenes." */
std::string edit_done_text(CommitMode mode, int results);
/* "Merged 3 scenes into scene_022." + " 1 locked scene stays." */
std::string merge_done_text(int scenes, const std::string &result_name, int kept_locked);
/* E9, the owner's canvas F / G / I: the save box's "3 new scenes, 2:29, about 820 MB. The original stays."; Replace original's line
 * ("The original is replaced by the first piece; the others are new scenes.", one piece: "... by the edited scene."); the confirmation's
 * "<name> will be replaced by the edited scene. This cannot be undone. ..."; the leave question's "The marks are lost. 3 pieces were not
 * saved." */
std::string edit_box_new_text(int pieces, std::int64_t kept_ms, std::uint64_t bytes);
std::string edit_replace_note(int pieces);
std::string edit_replace_text(const std::string &title);
std::string edit_leave_text(int pieces);

/* E10, the owner's canvas J / K: the merge box's words from its SaveView: the title "Merge 2 scenes"; the summary "New scene: scene_022",
 * "Length 1:57, about 62 MB." (+ the parts note, each on its own line); Keep originals' line "Both scenes stay. (default)" ("The 3
 * scenes stay. (default)"); Delete originals' line "Asks once more. Locked scenes always stay." ("Asks once more. 1 locked scene
 * stays." when some are locked); every scene locked: Delete originals is dimmed (delete_ok false) with kMergeAllLocked. */
struct MergeBoxWords {
    std::string title, summary, keep_text, delete_text;
    bool delete_ok = true;
};
MergeBoxWords merge_box_words(const SaveView &v);
/* A merge mode row's second line (canvas J): the reason as "Not available: different size: 1920x1080" (the reason's first word in lower
 * case after the prefix, as the canvas writes it; a toast keeps the capital), "Not checked yet" while the facts are read, "" for a row
 * that can join (its meta line shows). */
std::string merge_row_line(const MergeRowState &s);

/* ---- the save's hand-over (the save's thread -> the scenes worker -> the UI thread) */
struct SaveJob {
    std::atomic<bool> cancel{false};
    std::mutex m;
    /* progress (m) */
    int n = 1, of = 1;
    bool checking = false;
    std::uint64_t done = 0, total = 0;
    std::int64_t eta_s = -1;
    bool committing = false;
    /* the engine's end (m) */
    bool engine_done = false, engine_ok = false, cancelled = false, disk_full = false;
    std::string text, detail;
    std::string result_name;      /* Merge: the name the job took (its number from the counter) */
    /* the commit's end (m) */
    bool commit_done = false;
    CommitOutcome outcome;
};

} // namespace vhs
