/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the convert queue's state machine, its file and its texts, pure (no threads, no FFmpeg: the tests drive it with a
 * fake clock and the fakes of env.hpp). The service (service.hpp) runs one job at a time on a worker thread and tells the queue what
 * happened; the queue decides what may run. The rules are the owner's of 2026-12-05 (canvas "VHS P3a Convert queue", questions 1-15)
 * and plan 5.3:
 *
 *   one slot       one job runs at a time, in the order they were queued; a paused job keeps the slot (pause is a frame boundary: the
 *                  worker stops feeding the encoder, nothing is closed)
 *   holds          why a job does not run (shown on its row, never a toast except where the canvas says so): User (Pause), Recording
 *                  (the queue pauses at once when a recording starts and goes on 10 s after it stops), Thermal (above 75 C, back
 *                  under 65 C), Battery ("only while charging", or a Fast job: it needs mains power), Disk (a waiting job whose
 *                  estimate plus 500 MB is not free: it waits while others may run), Closed ("VHS was closed", until the job starts)
 *   a file         ~/.config/vhs/queue.json, written atomically at every change; a job that was running comes back Waiting from zero
 *                  with "VHS was closed" (its .part file is deleted by the service at start); a job paused by the user stays paused
 *                  ("paused": true). The other holds (a recording, heat, the battery, the disk) are NOT written: they are a fact about
 *                  the board at this moment, plan() finds them again within 100 ms of the next start, and a stored one could only be
 *                  stale (a job "too warm" in a file would wait for a temperature nobody reads). So a state "waiting" in the file means
 *                  waiting or held by the board, "running" means it was running when VHS closed, "failed" carries its reason ("error")
 *   failures       a failed job stays listed as "Failed: reason" until it is cancelled or run again
 */
#pragma once

#include "env.hpp"
#include "targets.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vhs {

class FileOps;

enum class JobState { Waiting, Running, Failed };
enum class Hold { None, User, Recording, Thermal, Disk, Battery, Closed };

struct JobSpec {
    std::string folder, name;   /* the source scene */
    std::string label;          /* its row's name ("Trip") */
    std::string target_id;      /* "h264:1280x720" */
    std::string src_codec;      /* "MJPEG", "H.264" */
    int src_w = 0, src_h = 0;
    std::int64_t src_ms = 0;
    bool fast = false;
    bool replace = false;
};

struct Job {
    std::uint32_t id = 0;
    JobSpec spec;
    std::string out_name;       /* the result's file name ("scene_007_...-h264.mp4") */
    JobState state = JobState::Waiting;
    bool user_paused = false;
    bool closed_note = false;   /* it was running when VHS closed: "VHS was closed. Goes on now." until it starts */
    std::int64_t frames_done = 0, frames_total = 0;
    std::int64_t elapsed_ms = 0; /* running time so far (this run) */
    int permille = 0;           /* 0..1000 */
    std::string error;          /* Failed: the reason ("not enough space") */
    /* what the last plan() found (not stored) */
    Hold hold = Hold::None;
    std::int64_t free_bytes = -1;
    std::uint64_t need_bytes = 0;
    int temp_c = -1;
};

/* What plan() looks at. */
struct QueueInputs {
    std::int64_t now_ms = 0;
    bool recording = false;
    std::int64_t rec_end_ms = -1;     /* when the last recording stopped (-1: none yet) */
    int temp_c = -1;                  /* -1: unknown */
    PowerState power = PowerState::Mains;
    bool only_charging = false;
    std::int64_t free_bytes = -1;     /* the folder's free space (-1: unknown: no disk check) */
};

constexpr int kThermalPauseC = 75, kThermalResumeC = 65;
constexpr std::int64_t kRecordingResumeMs = 10000;
constexpr std::int64_t kDiskStopBytes = 200ll * 1000 * 1000; /* a running job that finds less free than this stops and waits */

class Queue {
public:
    explicit Queue(ConvertBoard board = ConvertBoard()) : board_(board) {}
    void set_board(const ConvertBoard &b) { board_ = b; }
    const ConvertBoard &board() const { return board_; }

    /* ---- the user's commands ---- */
    std::uint32_t add(const JobSpec &spec, const std::string &out_name);
    /* A waiting, paused or failed job goes at once; a running one is only marked: the service stops its encoder and calls finish_cancel() */
    bool cancel(std::uint32_t id);
    bool pause(std::uint32_t id);
    bool resume(std::uint32_t id);   /* also "run again" for a Failed job (from zero) */
    void pause_all();
    void resume_all();
    bool any_active() const;         /* a job that is not paused by the user and not failed: the page reads "Pause all", else "Resume all" */

    /* ---- the decision ---- */
    /* Sets every job's hold and returns the id that may run now (0: none). The running job is returned while no hold applies to it. */
    std::uint32_t plan(const QueueInputs &in);
    bool thermal_hot() const { return hot_; }

    /* ---- what the worker reports ---- */
    void on_started(std::uint32_t id);
    void on_progress(std::uint32_t id, std::int64_t done, std::int64_t total, std::int64_t elapsed_ms);
    void on_finished(std::uint32_t id);                                   /* the job is done and removed */
    void on_failed(std::uint32_t id, const std::string &why);
    void on_requeued(std::uint32_t id);                                   /* aborted (disk, close): Waiting from zero */
    void on_cancelled(std::uint32_t id);                                  /* a running job's encoder stopped after cancel() */
    bool cancel_requested(std::uint32_t id) const;

    const std::vector<Job> &jobs() const { return jobs_; }
    const Job *find(std::uint32_t id) const;
    const Job *find_for(const std::string &folder, const std::string &name) const; /* the job whose source is this scene (any state) */
    const Job *find_result(const std::string &folder, const std::string &out_name) const;
    bool out_taken(const std::string &out_name) const;
    std::size_t size() const { return jobs_.size(); }
    std::size_t live_count() const; /* waiting, running or paused: the pinned row's "2 jobs" */
    std::uint64_t generation() const { return gen_; } /* +1 at every change the UI shows */

    /* ---- the file ---- */
    std::string to_json() const;
    /* false for text that is not a queue file (the queue is then empty); a job that was running comes back Waiting from zero with closed_note */
    bool from_json(const std::string &text);
    int save(FileOps &ops, const std::string &path); /* atomic, only when something changed: 0, 1 unchanged, -errno */
    int load(FileOps &ops, const std::string &path); /* 0, or -errno / -ENOENT (an empty queue) */

private:
    Job *mut(std::uint32_t id);
    ConvertBoard board_;
    std::vector<Job> jobs_;
    std::uint32_t next_id_ = 1;
    std::vector<std::uint32_t> cancel_;
    bool hot_ = false;
    std::uint64_t gen_ = 1;
    std::string saved_;
};

/* ---- texts (every string of the queue; the canvas notes board lists the sources) ---- */

/* "Converting 42 %" / "Paused 42 %" / "Waiting to convert" / "Convert failed": the Scenes row's state line */
std::string scene_row_state(const Job &j);
/* the queue page's status line, after the name: "Converting 42 %" + " - about 9 min left"; "Waiting - about 6 min"; "Paused - too warm (79 C). Goes on under 65 C."; "Failed: not enough space" */
struct JobLine {
    std::string head;   /* "Converting 42 %", "Waiting", "Paused", "Failed" (coloured) */
    std::string tail;   /* " - about 9 min left" / " - a recording started. Goes on after it." */
};
JobLine job_line(const Job &j, const ConvertBoard &board);
/* the row's right-hand label ("H.264 720p") */
std::string job_target_label(const Job &j, const ConvertBoard &board);
std::string jobs_phrase(std::size_t n); /* "1 job", "2 jobs" */
double job_estimate_minutes(const Job &j, const ConvertBoard &board);

/* Esc at the top page with the queue active (owner ruling of 2026-12-05, "Ask first"; the strings are PROPOSALS, decisions.md): VHS asks
 * before it quits. any_active: some job is not failed and not paused by the user (Queue::any_active). can_stay_hidden: the launcher
 * gives VHS a control socket (X-Background=run), so "Keep going" can hide it like Super does; else the question is only the warning that
 * leaving pauses the work (it goes on at the next start, from zero). Nothing is asked with no active job. */
enum class LeaveAsk { None, Background, Pause };
LeaveAsk leave_question(bool any_active, bool can_stay_hidden);
constexpr const char *kLeaveRunTitle = "A conversion is running.";
constexpr const char *kLeaveRunText = "Keep it going in the background?";
constexpr const char *kLeaveRunKeep = "Keep going"; /* the focused button; Esc is this one */
constexpr const char *kLeaveRunStop = "Stop";       /* quits VHS and saves the queue as it always did */
constexpr const char *kLeavePauseTitle = "Leaving VHS pauses the conversion.";
constexpr const char *kLeavePauseText = "It starts again, from the beginning, the next time VHS opens.";
constexpr const char *kLeavePauseStay = "Stay"; /* the focused button; Esc is this one */
constexpr const char *kLeavePauseLeave = "Leave";

} // namespace vhs
