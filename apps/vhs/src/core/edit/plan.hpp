/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0, Edit and Merge (owner rulings D34 / D35 and those of 2026-12-13; report 065 of the launcher repo, task E1): the
 * pure plan. No FFmpeg, no LVGL, no files: the engines (E3, E4) and the pages (E8, E10) feed it facts and positions.
 *
 *   SourceFacts   what a scene is for Edit and Merge: its kind (MJPEG in MKV, H.264 in MP4, a converted MP4, a time-lapse's
 *                 MKV), size, nominal fps, sound, key-frame step, duration, bytes, and the marks of the list (damaged, in the
 *                 convert queue, locked); source_facts() builds it from a Scenes row
 *   EditModel     the marks of the Edit page: Start, End and Splits, nothing dragged; Split reads Remove on a mark. Times are
 *                 ms on the source's video timeline, a mark is the frame shown (MJPEG: frame-exact; key-frame kinds: the key
 *                 frame at or before it, report 065 2.4 A). Start keeps its frame as the first, End as the last, a Split
 *                 starts a new piece at its frame. Shortest piece: one frame (key-frame kinds: one key-frame interval).
 *                 pieces() lists [start, s1) [s1, s2) ... [sN, out) with their lengths (a time-lapse's with its frames);
 *                 readout() says "3 pieces, 2:29 kept"; every refusal has its toast (edit/texts.hpp)
 *   join_reason   whether `candidate` can follow `first` in a merge, the reasons in report 065 4.2's order: damaged, in the
 *                 convert queue, format, size, frame rate, sound (the owner: different sound is refused), extradata;
 *                 merge_check() adds the count and the space
 *   space         the bytes kept (size x kept time / duration + 10 %) plus the disk floor (500 MB); a merge: the sizes + 5 %
 *                 plus the floor; "<free> free, <need> needed." when short
 *   helpers       nominal_fps (the regular intervals' mean, snapped to 15 / 24 / 25 / 30 / 50 / 60), extradata_hash, the time texts
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vhs {

struct SceneEntry;

enum class SourceKind {
    MjpegMkv,     /* a recording in MJPEG copy (every frame a key frame) */
    H264Mp4,      /* a recording in H.264, fragmented MP4 (a key frame a second, no B-frames) */
    ConvertedMp4, /* a converted copy (0.5.0): H.264 (x264 or hardware); H.265 / AV1 are Unsupported until their reorder is tested */
    TimelapseMkv, /* a time-lapse's movie (0.6.0): MJPEG at 30 fps, no sound */
    Unsupported,  /* anything else (a photo, another codec, a foreign odd file) */
};
const char *source_kind_name(SourceKind k); /* "mjpeg-mkv", "h264-mp4", "converted-mp4", "timelapse-mkv", "unsupported" */

struct SoundFacts {
    std::string codec; /* "AAC"; "" = no sound */
    int rate = 0, channels = 0;
    bool present() const { return !codec.empty(); }
    bool operator==(const SoundFacts &o) const { return codec == o.codec && rate == o.rate && channels == o.channels; }
};

struct SourceFacts {
    std::string name;
    SourceKind kind = SourceKind::Unsupported;
    std::string codec;       /* "MJPEG", "H.264" ... (the Scenes row's) */
    std::string ext;         /* "mkv", "mp4", lower case */
    int w = 0, h = 0;
    int fps = 0;             /* nominal; 0 unknown */
    SoundFacts sound;
    std::string extradata_hash;
    std::int64_t keyframe_ms = 0; /* the key-frame step: 0 = every frame is a key frame (MJPEG) */
    std::vector<std::int64_t> keyframes; /* optional: the real key frames (ms, rising), when the engine read them */
    std::int64_t duration_ms = 0;
    std::uint64_t size = 0;
    int tl_frames = 0;       /* a time-lapse's frames (its journal) */
    bool joinable_known = false; /* the join facts (sound, fps, extradata) were probed */
    bool damaged = false, in_queue = false, locked = false;
    /* 0.9.0: one frame measured from the file's timestamps (the Edit page: the player's measure of a file that declares no
     * rate, 57 ms for a network camera's 17.4 fps, where 1000 / 17 = 58 would take the frame after the End mark in); 0: from
     * fps */
    std::int64_t period_ms = 0;

    bool keyframe_cuts() const { return keyframe_ms > 0; }
    /* one frame at the nominal rate (33 ms at 30 fps; 33 when unknown); the measured period when there is one */
    std::int64_t frame_ms() const { return period_ms > 0 ? period_ms : fps > 0 ? 1000 / fps : 33; }
    /* the shortest piece: one frame, or one key-frame interval */
    std::int64_t min_piece_ms() const { return keyframe_cuts() ? keyframe_ms : frame_ms(); }
};

/* From a Scenes row (its probed meta and journal marks); in_queue: the convert queue holds it. */
SourceFacts source_facts(const SceneEntry &e, bool in_queue);
SourceKind classify_source(const std::string &codec, const std::string &ext, bool converted_tag, int tl_frames);

/* ------------------------------------------------------------------------------------------------ Edit */

enum class EditRefusal {
    None,
    TooClose,       /* closer than one frame (key-frame kinds: on the same key frame as another cut) */
    StartAfterEnd,
    EndBeforeStart,
    StartPastSplit,
    EndBeforeSplit,
    SplitOutside,   /* a split at or before the start, or after the end */
    TooMany,        /* more than kMaxPieces pieces */
    NothingToSave,  /* the whole scene, unchanged */
    Damaged, InQueue, Unsupported, Locked,
};
const char *edit_refusal_text(EditRefusal r, bool keyframe_cuts = false);

constexpr int kMaxPieces = 99;

/* Why a scene cannot be edited (None, Damaged, InQueue or Unsupported) and why Replace original is dimmed (Locked). */
EditRefusal edit_refusal(const SourceFacts &f);
EditRefusal replace_refusal(const SourceFacts &f);

enum class MarkKind { None, Start, End, Split };

struct Piece {
    int index = 1;              /* 1-based */
    std::int64_t start_ms = 0;  /* the first frame kept */
    std::int64_t end_ms = 0;    /* exclusive */
    int frames = 0;             /* a time-lapse: its frames exactly; others: an estimate at the nominal rate (0 unknown) */
    std::int64_t length_ms() const { return end_ms - start_ms; }
};

class EditModel {
public:
    explicit EditModel(SourceFacts f);
    const SourceFacts &facts() const { return f_; }

    /* The frame a mark at `t` really uses: t within the scene; key-frame kinds: the key frame at or before it (the real
     * ones when facts().keyframes is set, else the nominal grid from 0). */
    std::int64_t snap(std::int64_t t) const;
    /* Key-frame kinds: the previous / next key frame from t (for the steps); t itself for MJPEG. */
    std::int64_t key_before(std::int64_t t) const;
    std::int64_t key_after(std::int64_t t) const;

    EditRefusal set_start(std::int64_t t);
    EditRefusal set_end(std::int64_t t);
    /* Split at t; on a mark it removes that mark (Remove) instead. */
    EditRefusal split(std::int64_t t);
    /* The mark at t (after snapping) and the action the Split button offers there. */
    MarkKind mark_at(std::int64_t t) const;
    const char *split_label(std::int64_t t) const;
    bool remove(std::int64_t t); /* removes the mark at t: false when none */
    void clear();

    /* Tab / Shift+Tab: the next / previous mark after / before t (-1 when none). */
    std::int64_t next_mark(std::int64_t t) const;
    std::int64_t prev_mark(std::int64_t t) const;

    bool has_start() const { return has_start_; }
    bool has_end() const { return has_end_; }
    std::int64_t start_ms() const { return has_start_ ? start_ : 0; } /* the first frame kept */
    std::int64_t end_mark_ms() const;  /* the End mark's frame (the last kept); without End the scene's last frame */
    std::int64_t out_ms() const;       /* the end of the kept part (exclusive) */
    const std::vector<std::int64_t> &splits() const { return splits_; }

    std::vector<Piece> pieces() const;
    std::int64_t kept_ms() const;
    /* Something to save: a start after the scene's first frame, an end before its last, or a split. */
    bool changed() const;
    EditRefusal can_save() const;
    /* "3 pieces, 2:29 kept", "1 piece, 0:10 kept" */
    std::string readout() const;
    /* "H.264 scenes are cut at key frames, about every second." for key-frame kinds; "" for MJPEG */
    std::string keyframe_note() const;

private:
    bool same(std::int64_t a, std::int64_t b) const;
    bool too_close(std::int64_t a, std::int64_t b) const;
    SourceFacts f_;
    bool has_start_ = false, has_end_ = false;
    std::int64_t start_ = 0, end_ = 0; /* the frames of the marks (end_: the last kept frame) */
    std::vector<std::int64_t> splits_; /* rising */
};

/* A time-lapse's frames in [a, b) (pts = i x 1000 / fps, i from 0), at most `total` when it is known. */
int timelapse_frames_in(std::int64_t a, std::int64_t b, int fps, int total);

/* ------------------------------------------------------------------------------------------------ Merge */

enum class JoinReason { None, Damaged, InQueue, Format, Size, FrameRate, Sound, Settings, Unknown, Space, TooFew };

struct JoinCheck {
    JoinReason reason = JoinReason::None;
    std::string text; /* the reason's words ("Different size: 1920x1080"); "" when it can join */
    bool ok() const { return reason == JoinReason::None; }
};

/* Whether `candidate` can follow `first` (report 065 4.2, in that order). The first scene itself is checked against
 * itself (damaged, in the queue). Facts not probed yet give Unknown (a dimmed row, "Not checked yet"). */
JoinCheck join_reason(const SourceFacts &first, const SourceFacts &candidate);
/* The format chip of a scene ("MJPEG 720p", "H.264 1080p") */
std::string format_chip(const SourceFacts &f);
/* "48 kHz stereo", "16 kHz mono", "44.1 kHz 6 channels"; a codec other than AAC first ("Opus 48 kHz stereo") */
std::string sound_text(const SoundFacts &s);

/* The whole merge: two scenes at least, each joins the first, then the space (free_bytes < 0: unknown, not checked). */
JoinCheck merge_check(const std::vector<SourceFacts> &scenes, std::int64_t free_bytes, std::uint64_t floor_bytes = 500ull << 20);

struct MergeSummary {
    std::int64_t duration_ms = 0;
    std::uint64_t bytes = 0;
    int tl_frames = 0; /* every scene a time-lapse: their frames added; else 0 */
};
MergeSummary merge_summary(const std::vector<SourceFacts> &scenes);
/* The strip: "3 scenes - 12:40 - 1.6 GB" */
std::string merge_strip_text(const std::vector<SourceFacts> &scenes);

/* ------------------------------------------------------------------------------------------------ space */

/* The bytes an edit keeps: size x kept / duration + 10 % (MJPEG bytes follow the content). */
std::uint64_t edit_kept_bytes(const SourceFacts &f, std::int64_t kept_ms);
/* What must be free: the kept bytes plus the floor (Settings' min_free_mb, 500 MB). Replace needs the same (the
 * original goes last). */
std::uint64_t edit_space_need(const SourceFacts &f, std::int64_t kept_ms, std::uint64_t floor_bytes = 500ull << 20);
/* A merge: the sizes + 5 % plus the floor. */
std::uint64_t merge_space_need(const std::vector<SourceFacts> &scenes, std::uint64_t floor_bytes = 500ull << 20);
/* "1.2 GB free, 3.6 GB needed." (Convert's words); "" when enough (free_bytes < 0: unknown, "") */
std::string space_short_text(std::int64_t free_bytes, std::uint64_t need_bytes);

/* ------------------------------------------------------------------------------------------------ helpers */

/* The nominal rate from the video's packet intervals (ms) of the first 2 s: 15, 24, 25, 30, 50 or 60 when within 8 % of
 * one, else the rate as measured; 0 when no interval. 0.9.0 (the board test of the network camera, phase C: a cut scene
 * said "18 fps", its source and its siblings 17): the mean of the regular intervals, not their median. Timestamps in ms
 * make a 17.4 fps camera's intervals 57 and 58 ms, so the median was 57 (17.5, rounded 18) or 58 (17.2, rounded 17) by
 * where the 2 s began, and its skipped frames (115 ms) moved it too; the mean of the intervals within half and one and a
 * half times the lower quartile (a skipped frame's double interval is not one) is 57.4 wherever they begin. */
double nominal_rate(std::vector<std::int64_t> intervals_ms);
/* nominal_rate() rounded to whole frames per second (17.4: 17); 0 when no interval. */
int nominal_fps(std::vector<std::int64_t> intervals_ms);
/* A rate (frames per second) as nominal_rate() gives it: snapped to 15, 24, 25, 30, 50 or 60 within 8 %, else unchanged;
 * fps_of_rate() rounds it (0 for none). */
double snap_rate(double fps);
int fps_of_rate(double fps);
/* 15, 24, 25, 30, 50 or 60 (a rate nominal_fps() snaps to: the same by the rule of 0.8.0 and of 0.9.0) */
bool standard_fps(int fps);
/* FNV-1a 64 of the bytes as 16 hex digits; "" for none. */
std::string extradata_hash(const std::uint8_t *data, std::size_t n);
/* "00:12.40" (minutes:seconds.hundredths), "1:02:03.40" past an hour */
std::string mark_time_text(std::int64_t ms);
/* "2:29", "0:10", "1:02:03" (rounded to the second) */
std::string kept_time_text(std::int64_t ms);
/* A pieces-list row: "1  00:00.00 - 00:12.40  12.4 s" (a minute and over: "2:29") */
std::string piece_row_text(const Piece &p);

} // namespace vhs
