/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0, Edit (owner ruling D34; report 065 of the launcher repo, sections 2.2-2.4 and 2.7, task E3): the cut engine.
 * One blocking call, run_cut(), on the caller's worker thread (EditFlow's, E7); it never touches the UI and returns when the
 * pieces are written and checked, or when it failed or was cancelled. LVGL-free.
 *
 *   what      each piece [start, end) of the source (EditModel::pieces(); ms on the source's video timeline, the frame
 *             times the player shows) becomes a hidden temporary next to the result: <folder>/.<result stem>.edit.<ext>,
 *             a packet copy through MkvMuxer's copy mode (MKV for MJPEG and time-lapse scenes, fragmented MP4 for H.264);
 *             nothing is decoded or re-encoded
 *   video     the packets with start <= pts < end, rebased so the piece's first frame is at 0 (same bytes, key flags,
 *             durations, the input time bases). MJPEG: frame-exact. Key-frame kinds (H.264): every piece start is moved to
 *             the key frame at or before it, read from the file (the model snaps the same way when it knows the real key
 *             frames), and the piece before ends there too; the last piece's end may be any frame (no B-frames)
 *   sound     the overlap rule (report 065 2.3): the packets with pts + duration > start and pts < end, rebased by the same
 *             amount as the video, so the edges move by under one AAC frame and sync is kept (the muxer shifts both streams
 *             alike for a negative first sound packet, as for a recording). A piece from the scene's start keeps the sound
 *             before the first frame, the last piece the sound after the last frame
 *   checks    refused before any write: a source the plan refuses (edit_refusal), more than one video or sound stream, the
 *             source changed (size or mtime not as the facts said), not enough space (edit_space_need with the floor);
 *             while writing: the cancel flag between packets, the free space every second (under the floor: stop), a write
 *             error (ENOSPC: "Disk almost full"); at the end of each piece: the trailer, fdatasync, then a read-back
 *             (probe: codec, size, duration; the first and last video packets at their planned times and decodable,
 *             MJPEG by its SOF, others by FFmpeg's decoder; the first sound packet where it was written; a seek to the
 *             middle); after the last piece the source is checked again. Any failure or a cancel removes every temporary
 *             written; the source is only ever read
 *   not here  the commit (renames, Replace original, deleting originals, journals, thumbnails, the cache) is E5's: the
 *             engine returns the verified temporaries and their facts
 *   seam      CutEnv: FileOps (stat, unlink, free space, fdatasync), Clock (progress, the free-space reading) and a write
 *             fault hook (the tests' ENOSPC / EIO), like the other VHS engines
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

struct CutEnv {
    const AvLibs *av = nullptr;
    FileOps *ops = nullptr;     /* null: posix_file_ops() */
    Clock *clock = nullptr;     /* null: system_clock() */
    /* The tests' fault: asked before each packet is written to piece `piece` (0-based) with the bytes written to it so far;
     * a negative errno stands for that write's own error (-ENOSPC, -EIO); 0 lets it be written. */
    std::function<int(int piece, std::uint64_t piece_bytes)> write_fault;
};

struct CutRequest {
    std::string src_path;            /* <folder>/<name> */
    SourceFacts facts;               /* source_facts() of the row (kind, duration, size, the refusal marks) */
    std::int64_t src_mtime = 0;      /* the mtime the facts were read with (seconds); 0 with facts.size 0: read at the start */
    std::vector<Piece> pieces;       /* EditModel::pieces(): rising, not overlapping */
    std::vector<std::string> names;  /* the results' final names (cut_names()); empty: cut_names() with the folder's names */
    std::uint64_t floor_bytes = 500ull << 20; /* Settings' min_free_mb */
};

enum class CutPhase { Copying, Checking };

struct CutProgress {
    CutPhase phase = CutPhase::Copying;
    int piece = 1, pieces = 1;            /* "Saving 2 of 3" */
    std::uint64_t bytes_done = 0;         /* packet bytes written so far, all pieces */
    std::uint64_t bytes_total = 0;        /* the bytes planned (edit_kept_bytes; never under bytes_done) */
    std::int64_t eta_s = -1;              /* the copy's seconds left at the rate so far; -1 unknown (the first second) */
};

enum class CutError {
    None,
    Refused,       /* the plan refuses the scene (damaged, in the convert queue, unsupported) or its streams */
    BadPieces,     /* no piece, overlapping pieces, two key-frame pieces on one key frame, a piece with no frame */
    SourceChanged, /* its size or mtime changed */
    NoSpace,       /* before the first write: "<free> free, <need> needed." */
    DiskFull,      /* while writing: ENOSPC or the floor reached */
    ReadFailed,
    WriteFailed,
    CheckFailed,   /* a result failed its read-back */
    Cancelled,
};

/* One verified temporary and its facts (times in ms). */
struct CutPiece {
    int index = 1;
    std::string name;             /* the final name, for E5 */
    std::string temp_path;        /* <folder>/.<stem>.edit.<ext>, complete, synced and read back */
    std::int64_t src_start_ms = 0; /* the source time of its first frame (a key frame on key-frame kinds) */
    std::int64_t src_end_ms = 0;   /* the source time its frames end at (the last frame's pts + duration) */
    int frames = 0;               /* video packets */
    int audio_packets = 0;
    int tl_frames = 0;            /* a time-lapse's piece: its frames (for its journal); 0 otherwise */
    std::int64_t duration_ms = 0; /* the video's: the last frame's end, from 0 */
    std::int64_t last_frame_ms = 0; /* the last frame's pts, from 0 */
    bool has_sound = false;
    std::int64_t sound_head_ms = 0; /* the first sound packet's start relative to the first frame (<= 0 from the overlap rule) */
    std::int64_t sound_end_ms = 0;  /* the last sound packet's end relative to the first frame */
    std::uint64_t bytes = 0;      /* the file's size */
};

struct CutResult {
    bool ok = false;
    CutError error = CutError::None;
    std::string text;             /* the toast's words ("" when ok or cancelled) */
    std::string detail;           /* the log's (FFmpeg's error, the failed check) */
    std::vector<CutPiece> pieces; /* ok: one per request piece, in order; else empty (every temporary removed) */
};

/* The temporary of a result name: ".scene_014_20261114-185200-cut1.edit.mkv" (report 065 2.6). */
std::string edit_temp_name(const std::string &result_name);

/* Runs the cut (blocking). progress: on the calling thread, about every 200 ms and at each piece's start; cancel: checked
 * between packets (null: never). */
CutResult run_cut(const CutEnv &env, const CutRequest &req, const std::function<void(const CutProgress &)> &progress = nullptr,
                  const std::atomic<bool> *cancel = nullptr);

} // namespace vhs
