/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0, Edit and Merge (owner rulings D34 / D35 and those of 2026-12-13; report 065 of the launcher repo, section 2.6,
 * task E5): the commit of the verified temporaries the cut (E3) and join (E4) engines leave, and its recovery at start.
 * Pure core on the FileOps seam (no FFmpeg, no LVGL): the tests inject a failure or a "kill" at every file operation.
 *
 *   modes     NewFiles (the default: every piece a new file, the source untouched), ReplaceOriginal (piece 1 renamed OVER the
 *             source's name, atomically, after the commit record; later pieces new names; refused for a locked source),
 *             MergeKeep (the default of Merge), MergeDelete (the originals deleted after the result; a locked one stays)
 *   names     NewFiles: the engine's `-cutN` names, the next free one (cut_names) when a name was taken meanwhile;
 *             ReplaceOriginal: piece 1 the source's name, pieces 2.. the next free `-cutN` names; a merge: its parts' names,
 *             a new number from the counter (next_scene_number) for every part when one was taken meanwhile
 *   order     (0) an earlier record left by this run is finished first; (1) checks: the request, the sources' size and mtime as
 *             the engines read them ("The scene changed while it was being saved."), the lock of a Replace's source; any refusal
 *             removes the temporaries; (2) <folder>/.edit-commit.json written atomically (temp, fsync, rename, folder fsync):
 *             the temporaries and their final names, the originals to remove, the journals to write, the names whose
 *             thumbnails and cache entries go, the stale lock entries; (3) the renames, the folder synced; (4) the journals
 *             (a time-lapse result: a closed "timelapse" journal with its own frame count; Replace: the original's journal
 *             with the new count), the lock list, the thumbnails and the MetaCache entries (best effort: they are keyed by
 *             size and mtime); (5) only then the originals (delete_scene: never a locked one; the report says which stayed);
 *             (6) the record removed, the folder synced. Steps 3-6 are idempotent; a failure there is tried once more at
 *             once, then left to the next start (pending)
 *   recovery  recover_edits() at start (after the recordings' repair and the time-lapse leftovers): no complete record =
 *             roll back (the temporaries deleted; the originals were never touched); a complete record = roll forward
 *             (steps 3-6). The originals are deleted only when every result is under its final name. Temporaries that no
 *             record lists and that are older than this run are deleted too (an edit of this run is left alone)
 *   invariant at any crash point, after recover_edits: the original intact and no result, or every result complete under its
 *             final name (and the original gone only when asked and not locked); never a half file under a final name; no
 *             temporary left
 */
#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace vhs {

class FileOps;
class Clock;
struct CutResult;
struct JoinResult;

enum class CommitMode { NewFiles, ReplaceOriginal, MergeKeep, MergeDelete };
const char *commit_mode_name(CommitMode m); /* "new", "replace", "merge-keep", "merge-delete" (the record's words) */

/* One verified temporary and the name it was written for. */
struct CommitItem {
    std::string temp;   /* the hidden file's name in the folder (".<stem>.edit.<ext>", ".<stem>.merge.<ext>") */
    std::string name;   /* the engine's final name (the commit may pick another free one) */
    int tl_frames = 0;  /* a time-lapse's piece or part: its frames (its journal's count); 0 otherwise */
};

/* A source (the scene cut, or each scene merged, in order). */
struct CommitSource {
    std::string name;
    std::uint64_t size = 0;      /* as the engine read it; 0 with mtime 0: not checked */
    std::int64_t mtime = 0;
    bool locked = false;         /* the row's lock (the lock file is read again too) */
    int own_tl_frames = 0;       /* Replace of a part of a time-lapse whose journal lists several parts: this part's own
                                  * frames, so the total can be corrected (0: unknown, the total is left as it was) */
};

struct CommitRequest {
    std::string folder;               /* the scenes folder */
    std::string cache_dir;            /* thumbnails (<cache>/thumbs) and the MetaCache (<cache>/index.json); "" = none */
    CommitMode mode = CommitMode::NewFiles;
    std::vector<CommitItem> items;    /* in order: the pieces, or the merge's parts */
    std::vector<CommitSource> sources;
};

struct CommitEnv {
    FileOps *ops = nullptr; /* null: posix_file_ops() */
    Clock *clock = nullptr; /* null: system_clock() (a journal's "started" when no source journal gives one) */
};

enum class CommitError {
    None,
    BadRequest,    /* no item, a temporary that is not an edit's, a mode without its sources */
    Locked,        /* Replace on a locked source */
    SourceChanged, /* a source's size or mtime is not the engine's, or it is gone */
    DiskFull,      /* ENOSPC / EDQUOT before the record was complete: nothing kept */
    ReadOnly,      /* EROFS / EACCES / EPERM before the record was complete: nothing kept */
    WriteFailed,   /* any other error before the record was complete: nothing kept */
    Pending,       /* the record is complete but a step failed twice: the results are safe, the next start finishes */
};

struct CommitOutcome {
    bool ok = false;
    CommitError error = CommitError::None;
    std::string text;                      /* the toast's words ("" when ok) */
    std::string detail;                    /* the log's */
    std::vector<std::string> names;        /* the final names, in the items' order (ok or Pending) */
    std::vector<std::string> kept_locked;  /* originals that stayed because they are locked (MergeDelete) */
    std::vector<std::string> not_deleted;  /* originals another error kept (Pending) */
};

/* The record's path: <folder>/.edit-commit.json */
std::string edit_commit_path(const std::string &folder);
/* An edit's or a merge's temporary ("." ... ".edit.<ext>" / ".merge.<ext>", or ".edit" / ".merge" at the end), or the record's
 * own temporary (".edit-commit.json.tmp"). */
bool is_edit_temp_name(const std::string &name);

/* The items of an engine's result (ok results only), in order. */
std::vector<CommitItem> commit_items(const CutResult &r);
std::vector<CommitItem> commit_items(const JoinResult &r);

/* Runs the commit (blocking, milliseconds). On a refusal or an error before the record is complete every temporary of the request
 * is removed and the originals are untouched. Must run on the scenes worker (the Controller's worker_), like recover_edits(): it
 * loads, edits and saves the MetaCache and deletes thumbnails, which only that one thread may do (else a scan's save and this one
 * lose each other's entries). */
CommitOutcome run_commit(const CommitEnv &env, const CommitRequest &req);

enum class RecoverKind { Nothing, Finished, Cancelled };

struct RecoverReport {
    RecoverKind kind = RecoverKind::Nothing;
    std::vector<std::string> names;       /* Finished: the results under their final names */
    std::vector<std::string> kept_locked; /* Finished: originals that stayed (locked) */
    int temps_removed = 0;                /* the temporaries deleted (a roll back, orphans) */
    bool pending = false;                 /* a record is still there (a step failed again: tried at the next start) */
    std::string detail;                   /* the log's */
};

/* At start, on the scenes worker: finishes or rolls back what an edit left (see the header). run_start_s: the wall second this
 * run started; a record or a temporary with an mtime at or after it belongs to an edit of this run and is left alone. */
RecoverReport recover_edits(FileOps &ops, const std::string &folder,
                            std::int64_t run_start_s = std::numeric_limits<std::int64_t>::max());
/* The notice for the report: "The last edit was finished." / "The last edit was cancelled." / "" (nothing to say). */
const char *recover_notice(const RecoverReport &r);

} // namespace vhs
