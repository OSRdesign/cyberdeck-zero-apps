/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0, Merge (owner ruling D35 and those of 2026-12-13; report 065 of the launcher repo, sections 2.5 and 2.7, task E4):
 * the join engine. One blocking call, run_join(), on the caller's worker thread (MergeFlow's, E7); it never touches the UI and
 * returns when the result is written and checked, or when it failed or was cancelled. LVGL-free. It follows the cut engine's
 * seams (cut.hpp): the same env, progress, cancel, read-back and failure words.
 *
 *   what      the scenes, in the order picked, become one new scene: a packet copy through MkvMuxer's copy mode (MKV for MJPEG
 *             and time-lapse scenes, fragmented MP4 for H.264) into hidden temporaries next to the result,
 *             <folder>/.<result stem>.merge.<ext> (and .<stem>_p2.merge.<ext> ... when the split rule applies); nothing is decoded
 *             or re-encoded but the silent fill
 *   video     each scene's packets are rebased so its first frame starts where the result's video so far ends (the last frame's
 *             pts + its duration): the timestamps rise strictly, a gap of a few ms is fine (variable frame rate)
 *   sound     each scene's sound keeps its place against its own video. At a join (report 065 2.5): the next scene's packets that
 *             would start before the end of the sound already written (its priming, an overlap) are dropped, and when its first
 *             kept packet starts more than half an AAC frame after the sound played back to back so far, silent AAC frames
 *             (AacEncoder at the same rate and channels; its AudioSpecificConfig must equal the scenes') fill the gap. So a
 *             player that plays the sound packets back to back is off by at most half a frame at any join and the error does
 *             not add up; a player that follows the timestamps is exact. A scene's sound after its own last frame is dropped
 *             (but the last scene's), so the next scene's start is not lost under it
 *   split     the recorder's split_due() with Settings' Split long scenes: at a key frame, when the part's packet bytes would pass
 *             the limit, a new part starts (`_p2`, `_p3` ...), its timestamps from 0; the sound before the split point goes to the
 *             part before (kept open 2.5 s for sound read late, as the cut engine does)
 *   checks    before any write: two scenes at least; every scene opens and reads at both ends (else "Damaged scene"); one video
 *             stream of MJPEG or H.264 and at most one AAC sound stream; the join rule (join_reason, report 065 4.2) on the
 *             request's facts AND on the facts read from the files (codec, size, nominal fps, sound, extradata), refused with its
 *             words when either says no; each source's size and mtime as the facts said; the space (merge_space_need: the sizes
 *             + 5 % + the floor). While writing: the cancel flag between packets, the free space every second (under the floor:
 *             stop), a write error (ENOSPC: "Disk almost full"), each source's size and mtime again after it was read. At the end
 *             of each part: the trailer, fdatasync, a read-back (codec, size, duration, first and last frames decodable and at
 *             their planned times, the first sound packet where it was written, a seek to the middle), the frame count the writer
 *             counted against the frames read. Any failure or a cancel removes every temporary written; the sources are only
 *             ever read
 *   not here  the commit (renames, Keep / Delete originals, journals, thumbnails, the cache) is E5's; the vfat refusal of a merge
 *             over 4 GiB with Split Off needs the folder's file system (a statfs), which VHS does not read yet
 *   seam      JoinEnv: FileOps (stat, unlink, free space, fdatasync), Clock, a write fault hook (the tests' ENOSPC / EIO) and the
 *             split margin (the recorder's 16 MiB; the tests lower it with a small split_bytes)
 */
#pragma once

#include "edit/plan.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vhs {

struct AvLibs;
class FileOps;
class Clock;

struct JoinEnv {
    const AvLibs *av = nullptr;
    FileOps *ops = nullptr;     /* null: posix_file_ops() */
    Clock *clock = nullptr;     /* null: system_clock() */
    /* The tests' fault: asked before each packet is written, with the scene being read (0-based), the part written (0-based)
     * and that part's packet bytes so far; a negative errno stands for that write's own error (-ENOSPC, -EIO); 0 lets it be
     * written. */
    std::function<int(int scene, int part, std::uint64_t part_bytes)> write_fault;
    std::uint64_t split_margin = 16ull << 20; /* split_due()'s margin (the recorder's) */
};

struct JoinSource {
    std::string path;          /* <folder>/<name> */
    SourceFacts facts;         /* source_facts() of the row (kind, size, the join facts, damaged, in the queue) */
    std::int64_t mtime = 0;    /* the mtime the facts were read with (seconds); 0: not checked */
};

struct JoinRequest {
    std::vector<JoinSource> scenes; /* in the order picked; the first gives the folder, the format and the extension */
    std::string name;               /* the result's final name (merge_scene_name()); parts 2, 3 ... get _p2, _p3 */
    std::uint64_t split_bytes = 4096ull << 20; /* Settings' Split long scenes (split_mib); 0 = Split Off */
    std::uint64_t floor_bytes = 500ull << 20;  /* Settings' min_free_mb */
};

enum class JoinPhase { Copying, Checking };

struct JoinProgress {
    JoinPhase phase = JoinPhase::Copying;
    int scene = 1, scenes = 1;     /* "Merging 2 of 3" */
    int part = 1;                  /* the part being written */
    std::uint64_t bytes_done = 0;  /* packet bytes written so far */
    std::uint64_t bytes_total = 0; /* the sources' sizes (never under bytes_done; equal at the end) */
    std::int64_t eta_s = -1;       /* the seconds left at the rate so far; -1 unknown (the first second) */
};

enum class JoinError {
    None,
    Refused,       /* the join rule (reason, scene), fewer than two scenes, a damaged or unreadable scene, its streams */
    BadRequest,    /* no result name */
    SourceChanged, /* a source's size or mtime changed */
    NoSpace,       /* before the first write: "<free> free, <need> needed." */
    DiskFull,      /* while writing: ENOSPC or the floor reached */
    ReadFailed,
    WriteFailed,
    CheckFailed,   /* a part failed its read-back */
    Cancelled,
};

/* One verified temporary (a part of the result) and its facts (times in ms from its first frame). */
struct JoinPart {
    int index = 1;                  /* 1, 2 ... (the _pN) */
    std::string name;               /* the final name, for E5 */
    std::string temp_path;          /* <folder>/.<stem>.merge.<ext>, complete, synced and read back */
    int frames = 0;                 /* video packets */
    int audio_packets = 0;          /* the scenes' sound packets written */
    int silent_packets = 0;         /* the silent fill */
    int tl_frames = 0;              /* every scene a time-lapse: its frames (for its journal); 0 otherwise */
    std::int64_t duration_ms = 0;   /* the video's: the last frame's end */
    std::int64_t last_frame_ms = 0; /* the last frame's pts */
    bool has_sound = false;
    std::int64_t sound_head_ms = 0; /* the first sound packet's start (<= 0: the first scene's priming) */
    std::int64_t sound_end_ms = 0;  /* the last sound packet's end */
    std::uint64_t bytes = 0;        /* the file's size */
};

/* Where a scene landed: its first frame's part and time, and what happened to its sound at the join before it. */
struct JoinPlaced {
    int part = 1;
    std::int64_t start_ms = 0;  /* its first frame, on its part's timeline */
    int frames = 0;
    int audio_dropped = 0;      /* sound packets dropped at its join (before the sound written) or after its own last frame */
    int silent_added = 0;       /* silent frames put before its sound */
    double sync_ms = 0;         /* its first sound packet: the back-to-back position minus its timestamp (|x| <= half a frame) */
};

struct JoinResult {
    bool ok = false;
    JoinError error = JoinError::None;
    JoinReason reason = JoinReason::None; /* Refused by the join rule: its reason */
    int scene = 0;                        /* Refused / SourceChanged / ReadFailed: the scene (1-based); 0 for none */
    std::string text;                     /* the toast's words ("" when ok or cancelled) */
    std::string detail;                   /* the log's */
    std::vector<JoinPart> parts;          /* ok: in order; else empty (every temporary removed) */
    std::vector<JoinPlaced> scenes;       /* ok: one per request scene */
    int frames = 0;                       /* ok: every part's frames (= the frames read) */
};

/* The temporary of a result name: ".scene_022_20261213-153000.merge.mkv" (report 065 2.6). */
std::string merge_temp_name(const std::string &result_name);
/* Part n of a result: n 1 is the name itself, n >= 2 "<stem>_p<n>.<ext>" (the recorder's parts). */
std::string merge_part_name(const std::string &result_name, int part);

/* The join facts of a movie read from the file (report 065 4.2): the video's codec, size, nominal fps (the first 2 s) and
 * extradata hash, the sound's codec, rate and channels (AAC: from its AudioSpecificConfig). Fills those fields of `f` (and
 * ext, joinable_known); false with `why` when the file cannot be read. For the scenes worker's lazy probe too. */
bool probe_join_facts(const AvLibs &av, const std::string &path, SourceFacts &f, std::string *why = nullptr);

/* Runs the merge (blocking). progress: on the calling thread, about every 200 ms and at each scene's and part's start; cancel:
 * checked between packets (null: never). */
JoinResult run_join(const JoinEnv &env, const JoinRequest &req, const std::function<void(const JoinProgress &)> &progress = nullptr,
                    const std::atomic<bool> *cancel = nullptr);

} // namespace vhs
