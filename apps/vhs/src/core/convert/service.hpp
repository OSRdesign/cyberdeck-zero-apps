/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the convert service. It owns the Queue (queue.hpp), the queue file and one worker thread that converts one job at a time
 * through a ConvertEngine (engine.hpp): the real one through libavcodec, or the fake of the tests. The worker runs at nice 10 with the idle
 * I/O class (its encoder threads inherit both), asks the queue what may run about every 100 ms (the board's temperature and the free disk
 * once a second), and between two frames of a running job it looks again, so a pause (a recording, the heat, the user) takes effect at the
 * next frame boundary and costs nothing to resume.
 *
 * A finished job: engine finish (trailer, the file synced), the check (verify_result: duration, first and last frame), the .part file
 * renamed to the result's name and the folder synced; then, only when the user chose Replace original and the scene is not locked, the
 * original is deleted. A result that fails the check is deleted and the job fails: nothing is replaced on a doubt.
 *
 * Every public method is thread-safe (one mutex; the engine is touched by the worker alone). LVGL-free.
 */
#pragma once

#include "engine.hpp"
#include "env.hpp"
#include "queue.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vhs {

class FileOps;

struct ServiceConfig {
    FileOps *ops = nullptr;
    std::string queue_path;          /* "" = the queue is not kept in a file (the scenes) */
    std::string folder;              /* the scenes folder (jobs carry their own) */
    ConvertBoard board;
    EngineFactory *factory = nullptr; /* not owned */
    Verifier verify;                 /* null: no check (tests of the queue's flow) */
    ThermalSource *thermal = nullptr; /* not owned; null: no thermal pause */
    PowerSource *power = nullptr;
    DiskSource *disk = nullptr;
    std::function<const AvLibs *()> av;  /* the FFmpeg libraries (opened when a job needs them); null for the fake engine */
    std::function<std::int64_t()> now_ms; /* null: the steady clock */
    int poll_ms = 100;               /* the idle loop's period */
    bool lower_priority = true;      /* nice 10 and the idle I/O class for the worker thread */
};

struct ServiceEvent {
    enum Kind { Done, DoneReplaced, DoneKeptLocked, Failed, DiskFull, RecordingPaused, RecordingResumed };
    Kind kind = Done;
    std::string label;      /* the scene's name on its row */
    std::string reason;     /* Failed */
    std::string out_name;   /* the result (Done...) */
    std::string replaced;   /* DoneReplaced: the deleted original's file name (the thumbnail and the cache entry go) */
    std::uint64_t bytes = 0; /* the result's size */
};

struct ServiceView {
    std::vector<Job> jobs;
    std::uint64_t gen = 0;
    bool recording_hold = false;
    bool hot = false;
    bool on_battery = false;
    bool has_battery = false;
    bool any_active = false;
};

class ConvertService {
public:
    explicit ConvertService(ServiceConfig cfg);
    ~ConvertService();
    ConvertService(const ConvertService &) = delete;
    ConvertService &operator=(const ConvertService &) = delete;

    /* Loads the queue file, deletes every .part file (a job that was running restarts from zero), starts the worker. */
    void start();
    /* Saves the queue (a running job stays "running" in the file: it comes back "VHS was closed"), stops the worker, deletes the unfinished file. */
    void shutdown();
    bool started() const { return started_; }
    /* before start(): the queue from a text (the scenes' seeded jobs) instead of the file */
    bool load_text(const std::string &json);

    /* The user's commands. add() returns the job's id, or 0 with `why` ("That scene is already in the queue."). */
    std::uint32_t add(const JobSpec &spec, std::string *why = nullptr, std::string *out_name = nullptr);
    bool cancel(std::uint32_t id);
    bool pause(std::uint32_t id);
    bool resume(std::uint32_t id);
    void pause_all();
    void resume_all();
    /* Recording: the queue pauses at once and goes on 10 s after it stops (Controller::start_recording / end_recording). */
    void set_recording(bool on);
    void set_only_charging(bool on);

    ServiceView view() const;
    std::uint64_t generation() const;
    std::vector<ServiceEvent> take_events();
    /* the job that has this scene as its source (by name), for the Scenes row; false when none */
    bool job_for(const std::string &folder, const std::string &name, Job &out) const;
    /* a result that is being written: its file name (hidden .part files are not listed, but the result's name is reserved) */
    bool result_pending(const std::string &folder, const std::string &name) const;
    ConvertBoard board() const;
    /* the board's encoders became known (FFmpeg was opened): H.265 and AV1 appear in the targets */
    void set_board(const ConvertBoard &b);
    /* tests: wake the worker now */
    void kick();
    /* tests: the worker's current job id (0: none) */
    std::uint32_t running_id() const { return running_id_.load(); }
    std::int64_t now() const;

private:
    void run();
    void save_locked();
    void push_event(const ServiceEvent &e);
    void sweep_parts();
    struct Current;
    bool start_job(std::uint32_t id, Current &cur);
    void finish_job(Current &cur);
    void stop_job(Current &cur, bool requeue);

    ServiceConfig cfg_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    Queue queue_;
    std::vector<ServiceEvent> events_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<std::uint32_t> running_id_{0};
    bool started_ = false;
    bool preloaded_ = false;
    bool recording_ = false;
    std::int64_t rec_end_ms_ = -1;
    bool only_charging_ = false;
    bool rec_block_seen_ = false;
    bool kick_ = false;
    std::int64_t full_until_ = 0; /* the worker's: no job starts before this time (after a full disk) */
    bool shutting_down_ = false;
    /* cached board reads (the worker, once a second) */
    std::int64_t last_env_ms_ = -1000000;
    int temp_c_ = -1;
    std::int64_t free_bytes_ = -1;
    PowerState power_ = PowerState::Mains;
    bool has_battery_ = false;
    std::string free_folder_;
};

/* the toast of an event (the canvas's board 6; red for a failure and a full disk) */
struct EventNotice {
    std::string text;
    bool red = false;
};
EventNotice event_notice(const ServiceEvent &e);

} // namespace vhs
