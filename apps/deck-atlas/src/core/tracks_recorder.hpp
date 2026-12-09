/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the recorder, a state machine that turns the GPS fixes into a track. No clock of its own and no thread: the app
 * calls feed() with a RecSample every UI tick (about 20 to 50 ms; fixes arrive once a second), so every sequence is a test.
 *
 * States: Idle, Recording, Paused (by the user, or because Atlas went to the back), WaitingForFix (a gap: no new valid fix for
 * kFixGapMs). Only fixes are recorded; there is no recording while Atlas is not in front (the app calls leave_front()).
 *
 * The point policy (owner, 2026-12-08): a point every 5 s or 10 m moved, whichever comes first, measured from the last recorded
 * point; none while standing still: the 5 s rule needs at least kStillM (3 m) of movement (a receiver's jitter at rest is a metre or
 * two), so a still deck writes nothing and the first step after a rest is recorded at once. The first fix of a segment is always a point.
 *
 * The gap (my proposal, documented in decisions.md): no new valid fix for kFixGapMs = 10 s ends the segment and the state is
 * WaitingForFix; the next fix opens a new segment (a new <trkseg>: the line has a gap, never a straight line across it). Ten seconds
 * is the same age at which Start refuses ("Position is old"), twice the 5 s a fix is called stale, and ten missed fixes of a 1 Hz
 * receiver. A shorter loss is only a longer step between two points of the same segment.
 *
 * Saving: the autosave file <id>.gpx.rec in the Tracks folder, every kAutosaveMs (30 s) while there is something new, and at once for
 * the first point. It is a valid-prefix GPX text: the header, <trk>, <name>, then <trkseg> and the points, never closed. The first save
 * (and the first after any failure) writes the whole text atomically; the others append only what is new (a power loss can cut an
 * append anywhere: the reader's salvage mode takes every point that was completed). Stop(Save) writes the final <id>.gpx atomically and
 * removes the .rec; if the power goes between the two, the next start finds both and drops the .rec silently.
 *
 * A save that fails keeps every point in memory, reports once (an event, SaveError CannotWrite / DiskFull / NoStick), tries again after
 * the next 30 s, and reports again when it works. Stop(Save) that fails changes nothing (the recording goes on; Stop(Discard) or a later
 * Stop(Save) are the user's choices).
 */
#pragma once

#include "gps_fix.hpp"
#include "tracks_store.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

constexpr std::int64_t kRecIntervalMs = 5000;     /* a point at least this often (while moving) */
constexpr double kRecDistanceM = 10.0;            /* ... or after this many metres */
constexpr double kRecStillM = 3.0;                /* the time rule needs this much movement: less is standing still */
constexpr std::int64_t kFixGapMs = 10000;         /* no new fix for this long: a gap, a new segment */
constexpr std::int64_t kStartMaxAgeMs = 10000;    /* Start needs a fix younger than this ("Position is old") */
constexpr std::int64_t kAutosaveMs = 30000;

/* What the recorder reads of the position source on every tick. */
struct RecSample {
    std::int64_t mono_ms = 0;        /* now, the monotonic clock in ms (the clock of fix_ms) */
    bool gps_on = false;             /* the GPS is switched on (Settings) */
    bool has_fix = false;            /* the source has a 2D or 3D fix (it may be old) */
    std::int64_t fix_ms = 0;         /* when that fix arrived (monotonic); a new value is a new fix */
    double lat = 0, lon = 0;
    bool has_alt = false;
    double alt = 0;
    bool has_utc = false;
    std::int64_t utc = 0;            /* the fix's time, seconds since the epoch (UTC) */
};
/* From the position source's status; wall_utc is the system clock (seconds since the epoch), used when the receiver gave no date and time
 * (the fix's time is then wall_utc less the fix's age). */
RecSample sample_from_status(const GpsStatus &s, std::int64_t now_ms, std::int64_t wall_utc);

enum class RecState { Idle, Recording, Paused, WaitingForFix };
enum class PauseReason { None, User, Away };

/* the canvas' reasons: "waiting for fix", "GPS off", "old fix" */
enum class StartRefusal { None, AlreadyRecording, GpsOff, WaitingForFix, OldFix, TracksFull, NoFolder };

enum class RecEventKind {
    Started, WaitingForFix, FixBack, Paused, Resumed, AwayPaused,
    SaveFailed,      /* `error` says why; the points are in memory; a retry follows */
    SaveRecovered,   /* the save works again */
    PointsFull,      /* 100,000 points: the track was saved and the recording ended (saved = true), or it could not be saved yet */
    Stopped
};
struct RecEvent {
    RecEventKind kind = RecEventKind::Started;
    SaveError error = SaveError::None;
    bool saved = false;
};

enum class StopAction { Save, Discard };
struct StopResult {
    bool ok = false;
    SaveError error = SaveError::None;    /* when !ok */
    TrackResult store_result = TrackResult::Ok;
    std::string id;                       /* the saved track (Save) */
    Track track;                          /* what was recorded (Save and Discard; moved out) */
};

class Recorder {
public:
    explicit Recorder(TracksStore &store) : store_(store) {}

    /* Starts a recording at this sample (which must hold a young fix) and records its first point. */
    StartRefusal start(const RecSample &s);
    /* One tick: gap detection, the point policy, the autosave. Safe to call in every state (Idle does nothing). */
    void feed(const RecSample &s);
    bool pause(std::int64_t mono_ms);            /* Recording or WaitingForFix -> Paused (User); false otherwise */
    bool resume(std::int64_t mono_ms);           /* Paused -> Recording, the next fix opens a new segment */
    void leave_front(std::int64_t mono_ms);      /* Atlas is no longer in front: Paused (Away) with a gap, nothing is recorded meanwhile */
    StopResult stop(StopAction action, std::int64_t mono_ms);

    RecState state() const { return state_; }
    PauseReason pause_reason() const { return reason_; }
    bool active() const { return state_ != RecState::Idle; }
    const Track &track() const { return track_; }          /* the points so far (stats are those of stats()) */
    TrackStats stats() const { return acc_.finish(); }
    const std::string &id() const { return id_; }
    /* the recorded time in ms: running time only (not paused, not waiting for a fix) */
    std::int64_t elapsed_ms(std::int64_t mono_ms) const;
    /* ms since the last fix the recorder took (the "no fix for 14 s" of the page); 0 when idle */
    std::int64_t since_fix_ms(std::int64_t mono_ms) const;
    /* ms since the last successful save, -1 when nothing has been saved yet */
    std::int64_t since_save_ms(std::int64_t mono_ms) const;
    SaveError save_error() const { return save_error_; }    /* the last save failed: why (None when it works) */
    int unsaved_points() const;
    bool full() const { return full_; }                      /* kTrackPointsMax reached */
    std::vector<RecEvent> take_events();

private:
    void add_point(const RecSample &s);
    void close_segment();
    void maybe_save(std::int64_t mono_ms);
    bool save_rec();
    void run_start(std::int64_t mono_ms);
    void run_stop(std::int64_t mono_ms);
    void event(RecEventKind k, SaveError e = SaveError::None, bool saved = false);
    void finish_after_full(std::int64_t mono_ms);
    std::string rec_text() const;

    TracksStore &store_;
    RecState state_ = RecState::Idle;
    PauseReason reason_ = PauseReason::None;
    Track track_;
    StatsAccumulator acc_;
    std::string id_;
    bool seg_open_ = false;
    std::int64_t last_fix_ms_ = 0;          /* arrival of the last fix taken */
    std::int64_t last_pt_ms_ = 0;           /* arrival of the fix that made the last point */
    double last_lat_ = 0, last_lon_ = 0;
    bool have_last_ = false;
    std::int64_t run_acc_ms_ = 0, run_since_ = 0;
    /* the autosave */
    std::string pending_;                   /* text not yet in the .rec file */
    bool need_rewrite_ = true;
    std::int64_t last_try_ms_ = 0;
    bool tried_ = false;
    std::int64_t last_ok_ms_ = 0;
    bool saved_once_ = false;
    bool dirty_ = false;
    int saved_points_ = 0;                  /* points the .rec file holds */
    bool full_failed_ = false;
    SaveError save_error_ = SaveError::None;
    bool full_ = false;
    std::vector<RecEvent> events_;
};

} // namespace atlas
