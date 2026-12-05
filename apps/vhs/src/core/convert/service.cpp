/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the convert service (see service.hpp).
 */
#include "service.hpp"

#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "scenes/naming.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <set>

namespace vhs {

struct ConvertService::Current {
    std::uint32_t id = 0;
    std::unique_ptr<ConvertEngine> engine;
    Job job;
    std::string src_path, part_path, final_path;
    std::int64_t elapsed_ms = 0;
    bool open = false;
};

ConvertService::ConvertService(ServiceConfig cfg) : cfg_(std::move(cfg)), queue_(cfg_.board) {}

ConvertService::~ConvertService()
{
    shutdown();
}

ConvertBoard ConvertService::board() const
{
    std::lock_guard<std::mutex> l(mu_);
    return cfg_.board;
}

void ConvertService::set_board(const ConvertBoard &b)
{
    std::lock_guard<std::mutex> l(mu_);
    cfg_.board = b;
    queue_.set_board(b);
}

std::int64_t ConvertService::now() const
{
    if (cfg_.now_ms) return cfg_.now_ms();
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void ConvertService::sweep_parts()
{
    std::set<std::string> folders;
    if (!cfg_.folder.empty()) folders.insert(cfg_.folder);
    for (const Job &j : queue_.jobs()) folders.insert(j.spec.folder);
    for (const std::string &f : folders) {
        std::vector<std::string> names;
        if (cfg_.ops->list_dir(f, names) < 0) continue;
        for (const std::string &n : names) {
            if (!is_part_name(n)) continue;
            cfg_.ops->unlink(f + "/" + n);
            std::fprintf(stderr, "[vhs] convert: removed the unfinished file %s\n", n.c_str());
        }
    }
}

bool ConvertService::load_text(const std::string &json)
{
    std::lock_guard<std::mutex> l(mu_);
    preloaded_ = true;
    return queue_.from_json(json);
}

void ConvertService::start()
{
    if (started_) return;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (!preloaded_ && !cfg_.queue_path.empty()) {
            const int r = queue_.load(*cfg_.ops, cfg_.queue_path);
            if (r == 0) std::fprintf(stderr, "[vhs] convert: queue restored: %zu job(s)\n", queue_.size());
            else if (r != -ENOENT) std::fprintf(stderr, "[vhs] convert: queue file not read (%d): starting empty\n", r);
        }
        sweep_parts(); /* a job that was running restarts from zero */
        save_locked();
    }
    stop_ = false;
    started_ = true;
    worker_ = std::thread([this] { run(); });
}

void ConvertService::shutdown()
{
    if (!started_) return;
    {
        std::lock_guard<std::mutex> l(mu_);
        shutting_down_ = true;
        save_locked(); /* a running job is written as running: it comes back as "VHS was closed" */
        stop_ = true;
        kick_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
    started_ = false;
}

void ConvertService::kick()
{
    {
        std::lock_guard<std::mutex> l(mu_);
        kick_ = true;
    }
    cv_.notify_all();
}

void ConvertService::save_locked()
{
    if (cfg_.queue_path.empty() || !cfg_.ops) return;
    const int r = queue_.save(*cfg_.ops, cfg_.queue_path);
    if (r < 0) std::fprintf(stderr, "[vhs] convert: queue file not written (%d)\n", r);
}

void ConvertService::push_event(const ServiceEvent &e)
{
    events_.push_back(e); /* the caller holds the lock */
}

std::uint32_t ConvertService::add(const JobSpec &spec, std::string *why, std::string *out_name)
{
    std::uint32_t id = 0;
    {
        std::lock_guard<std::mutex> l(mu_);
        if (queue_.find_for(spec.folder, spec.name)) {
            if (why) *why = "That scene is already in the queue.";
            return 0;
        }
        Target t;
        if (!parse_target_id(spec.target_id, cfg_.board, t)) {
            if (why) *why = "That target is not offered on this board.";
            return 0;
        }
        const std::string folder = spec.folder;
        const std::string out = converted_name(spec.name, t.tag(), [&](const std::string &n) {
            StatInfo st;
            return cfg_.ops->stat(folder + "/" + n, st) == 0 || queue_.out_taken(n);
        });
        id = queue_.add(spec, out);
        if (out_name) *out_name = out;
        save_locked();
    }
    cv_.notify_all();
    return id;
}

bool ConvertService::cancel(std::uint32_t id)
{
    bool r;
    {
        std::lock_guard<std::mutex> l(mu_);
        r = queue_.cancel(id);
        save_locked();
        kick_ = true;
    }
    cv_.notify_all();
    return r;
}

bool ConvertService::pause(std::uint32_t id)
{
    std::lock_guard<std::mutex> l(mu_);
    const bool r = queue_.pause(id);
    save_locked();
    return r;
}

bool ConvertService::resume(std::uint32_t id)
{
    bool r;
    {
        std::lock_guard<std::mutex> l(mu_);
        r = queue_.resume(id);
        save_locked();
        kick_ = true;
    }
    cv_.notify_all();
    return r;
}

void ConvertService::pause_all()
{
    std::lock_guard<std::mutex> l(mu_);
    queue_.pause_all();
    save_locked();
}

void ConvertService::resume_all()
{
    {
        std::lock_guard<std::mutex> l(mu_);
        queue_.resume_all();
        save_locked();
        kick_ = true;
    }
    cv_.notify_all();
}

void ConvertService::set_recording(bool on)
{
    {
        std::lock_guard<std::mutex> l(mu_);
        if (on == recording_) return;
        recording_ = on;
        if (on) {
            if (queue_.live_count() > 0 && !rec_block_seen_) {
                ServiceEvent e;
                e.kind = ServiceEvent::RecordingPaused;
                push_event(e);
            }
            rec_block_seen_ = true;
        } else {
            rec_end_ms_ = now();
        }
        kick_ = true;
    }
    cv_.notify_all();
}

void ConvertService::set_only_charging(bool on)
{
    std::lock_guard<std::mutex> l(mu_);
    only_charging_ = on;
}

ServiceView ConvertService::view() const
{
    std::lock_guard<std::mutex> l(mu_);
    ServiceView v;
    v.jobs = queue_.jobs();
    v.gen = queue_.generation();
    v.recording_hold = recording_ || (rec_end_ms_ >= 0 && now() - rec_end_ms_ < kRecordingResumeMs);
    v.hot = queue_.thermal_hot();
    v.on_battery = power_ == PowerState::Battery;
    v.has_battery = has_battery_;
    v.any_active = queue_.any_active();
    return v;
}

std::uint64_t ConvertService::generation() const
{
    std::lock_guard<std::mutex> l(mu_);
    return queue_.generation();
}

std::vector<ServiceEvent> ConvertService::take_events()
{
    std::lock_guard<std::mutex> l(mu_);
    std::vector<ServiceEvent> out;
    out.swap(events_);
    return out;
}

bool ConvertService::job_for(const std::string &folder, const std::string &name, Job &out) const
{
    std::lock_guard<std::mutex> l(mu_);
    const Job *j = queue_.find_for(folder, name);
    if (!j) return false;
    out = *j;
    return true;
}

bool ConvertService::result_pending(const std::string &folder, const std::string &name) const
{
    std::lock_guard<std::mutex> l(mu_);
    return queue_.find_result(folder, name) != nullptr;
}

/* ------------------------------------------------------------------------------------------------ the worker */

bool ConvertService::start_job(std::uint32_t id, Current &cur)
{
    Job job;
    {
        std::lock_guard<std::mutex> l(mu_);
        const Job *j = queue_.find(id);
        if (!j) return false;
        job = *j;
    }
    cur = Current();
    cur.id = id;
    cur.job = job;
    cur.src_path = job.spec.folder + "/" + job.spec.name;
    cur.final_path = job.spec.folder + "/" + job.out_name;
    cur.part_path = job.spec.folder + "/" + part_name(job.out_name);
    cfg_.ops->unlink(cur.part_path); /* a stale one: the job restarts from zero */
    Target t;
    const ConvertBoard bd = board();
    std::string why;
    auto fail = [&](const std::string &reason) {
        std::lock_guard<std::mutex> l(mu_);
        queue_.on_failed(id, reason);
        ServiceEvent e;
        e.kind = ServiceEvent::Failed;
        e.label = job.spec.label.empty() ? job.spec.name : job.spec.label;
        e.reason = reason;
        push_event(e);
        save_locked();
        return false;
    };
    if (!parse_target_id(job.spec.target_id, bd, t)) return fail("the target is not offered on this board");
    EngineJob ej;
    ej.av = cfg_.av ? cfg_.av() : nullptr;
    ej.ops = cfg_.ops;
    ej.src_path = cur.src_path;
    ej.part_path = cur.part_path;
    ej.target = t;
    ej.plan = conversion_plan(bd, t);
    if (ej.plan.enc == EncKind::Software) ej.plan.threads = job.spec.fast && fast_offered(bd) ? fast_threads() : 2;
    ej.out = output_size(t, job.spec.src_w, job.spec.src_h);
    ej.src_ms = job.spec.src_ms;
    cur.engine = cfg_.factory->make();
    std::string err;
    if (!cur.engine->open(ej, &err)) {
        cur.engine->abort();
        cur.engine.reset();
        return fail(err.empty() ? "the encoder could not start" : err);
    }
    cur.open = true;
    {
        std::lock_guard<std::mutex> l(mu_);
        queue_.on_started(id);
        save_locked();
    }
    running_id_ = id;
    std::fprintf(stderr, "[vhs] convert: %s -> %s (%s, %dx%d, %s, %d thread(s))\n", job.spec.name.c_str(), job.out_name.c_str(), ej.plan.ffname.c_str(),
                 ej.out.w, ej.out.h, job.spec.fast ? "fast" : "background", ej.plan.threads);
    return true;
}

void ConvertService::stop_job(Current &cur, bool requeue)
{
    if (cur.engine) cur.engine->abort(); /* closes and deletes the .part file */
    cur.engine.reset();
    cur.open = false;
    running_id_ = 0;
    if (requeue) {
        std::lock_guard<std::mutex> l(mu_);
        queue_.on_requeued(cur.id);
    }
}

void ConvertService::finish_job(Current &cur)
{
    const std::string label = cur.job.spec.label.empty() ? cur.job.spec.name : cur.job.spec.label;
    auto fail = [&](const std::string &reason) {
        stop_job(cur, false);
        std::lock_guard<std::mutex> l(mu_);
        queue_.on_failed(cur.id, reason);
        ServiceEvent e;
        e.kind = ServiceEvent::Failed;
        e.label = label;
        e.reason = reason;
        push_event(e);
        save_locked();
    };
    std::string err;
    if (!cur.engine->finish(&err)) return fail(err.empty() ? "the result could not be closed" : err);
    cur.engine.reset(); /* closed: the engine's files are done */
    if (cfg_.verify) {
        const VerifyResult v = cfg_.verify(cur.src_path, cur.part_path);
        if (!v.ok) {
            std::fprintf(stderr, "[vhs] convert: %s did not pass the check: %s\n", cur.job.out_name.c_str(), v.why.c_str());
            cfg_.ops->unlink(cur.part_path);
            cur.open = false;
            running_id_ = 0;
            std::lock_guard<std::mutex> l(mu_);
            queue_.on_failed(cur.id, "the result did not pass the check: " + v.why);
            ServiceEvent e;
            e.kind = ServiceEvent::Failed;
            e.label = label;
            e.reason = "the result did not pass the check";
            push_event(e);
            save_locked();
            return;
        }
    }
    int r = cfg_.ops->rename(cur.part_path, cur.final_path);
    if (r == 0) cfg_.ops->fsync_dir(cur.job.spec.folder);
    cur.open = false;
    running_id_ = 0;
    if (r < 0) {
        cfg_.ops->unlink(cur.part_path);
        std::lock_guard<std::mutex> l(mu_);
        queue_.on_failed(cur.id, "the result could not be named");
        ServiceEvent e;
        e.kind = ServiceEvent::Failed;
        e.label = label;
        e.reason = "the result could not be named";
        push_event(e);
        save_locked();
        return;
    }
    StatInfo st;
    cfg_.ops->stat(cur.final_path, st);
    ServiceEvent e;
    e.kind = ServiceEvent::Done;
    e.label = label;
    e.out_name = cur.job.out_name;
    e.bytes = st.size;
    if (cur.job.spec.replace) {
        std::string why;
        const int dr = delete_scene(*cfg_.ops, cur.job.spec.folder, cur.job.spec.name, why);
        if (dr == 0) {
            e.kind = ServiceEvent::DoneReplaced;
            e.replaced = cur.job.spec.name;
        } else {
            e.kind = ServiceEvent::DoneKeptLocked; /* locked meanwhile, or gone: both stay as they are */
            std::fprintf(stderr, "[vhs] convert: the original %s was kept: %s\n", cur.job.spec.name.c_str(), why.c_str());
        }
    }
    std::lock_guard<std::mutex> l(mu_);
    queue_.on_finished(cur.id);
    push_event(e);
    save_locked();
}

void ConvertService::run()
{
    if (cfg_.lower_priority) lower_this_thread();
    Current cur;
    for (;;) {
        QueueInputs in;
        std::uint32_t id = 0;
        bool cancel = false;
        {
            std::unique_lock<std::mutex> l(mu_);
            if (stop_) break;
            const std::int64_t t = now();
            /* the board's temperature, the power and the disk: once a second */
            if (t - last_env_ms_ >= 1000 || kick_) {
                last_env_ms_ = t;
                temp_c_ = cfg_.thermal ? cfg_.thermal->celsius() : -1;
                power_ = cfg_.power ? cfg_.power->state() : PowerState::Mains;
                has_battery_ = cfg_.power && cfg_.power->has_battery();
                free_bytes_ = -1;
                if (cfg_.disk) {
                    const std::string f = cur.open ? cur.job.spec.folder : (!queue_.jobs().empty() ? queue_.jobs().front().spec.folder : cfg_.folder);
                    free_bytes_ = cfg_.disk->free_bytes(f.empty() ? cfg_.folder : f);
                }
            }
            kick_ = false;
            in.now_ms = t;
            in.recording = recording_;
            in.rec_end_ms = rec_end_ms_;
            in.temp_c = temp_c_;
            in.power = power_;
            in.only_charging = only_charging_;
            in.free_bytes = free_bytes_;
            id = queue_.plan(in);
            /* the notice that the queue goes on (the recording's 10 s are over) */
            const bool block = in.recording || (in.rec_end_ms >= 0 && t - in.rec_end_ms < kRecordingResumeMs);
            if (rec_block_seen_ && !block) {
                rec_block_seen_ = false;
                if (queue_.live_count() > 0) {
                    ServiceEvent e;
                    e.kind = ServiceEvent::RecordingResumed;
                    push_event(e);
                }
            }
            if (cur.open && queue_.cancel_requested(cur.id)) cancel = true;
        }
        if (cancel) {
            const std::uint32_t cid = cur.id;
            stop_job(cur, false);
            std::lock_guard<std::mutex> l(mu_);
            queue_.on_cancelled(cid);
            save_locked();
            continue;
        }
        /* a running job's disk: under the floor it stops, waits for space and starts again from zero */
        if (cur.open && in.free_bytes >= 0 && in.free_bytes < kDiskStopBytes) {
            const std::uint32_t cid = cur.id;
            const std::string label = cur.job.spec.label.empty() ? cur.job.spec.name : cur.job.spec.label;
            stop_job(cur, true);
            full_until_ = now() + 30000;
            std::lock_guard<std::mutex> l(mu_);
            ServiceEvent e;
            e.kind = ServiceEvent::DiskFull;
            e.label = label;
            push_event(e);
            (void)cid;
            continue;
        }
        if (!cur.open && id != 0) {
            if (now() < full_until_) { /* a full disk stopped a job a moment ago: not again at once */
                std::unique_lock<std::mutex> l(mu_);
                cv_.wait_for(l, std::chrono::milliseconds(cfg_.poll_ms), [this] { return stop_.load() || kick_; });
                continue;
            }
            if (!start_job(id, cur)) continue;
        }
        if (cur.open && id == cur.id) {
            const auto t0 = std::chrono::steady_clock::now();
            const Step s = cur.engine->step();
            cur.elapsed_ms += std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            const EngineProgress p = cur.engine->progress();
            {
                std::lock_guard<std::mutex> l(mu_);
                queue_.on_progress(cur.id, p.frames_done, p.frames_total, cur.elapsed_ms);
            }
            if (s == Step::Done) {
                finish_job(cur);
            } else if (s == Step::Failed) {
                const bool full = cur.engine->disk_full();
                const std::string why = cur.engine->error().empty() ? "the encoder stopped" : cur.engine->error();
                const std::string label = cur.job.spec.label.empty() ? cur.job.spec.name : cur.job.spec.label;
                const std::uint32_t cid = cur.id;
                stop_job(cur, full);
                if (full) full_until_ = now() + 30000;
                std::lock_guard<std::mutex> l(mu_);
                if (full) { /* a full disk: the job waits for space, from zero */
                    ServiceEvent e;
                    e.kind = ServiceEvent::DiskFull;
                    e.label = label;
                    push_event(e);
                } else {
                    queue_.on_failed(cid, why);
                    ServiceEvent e;
                    e.kind = ServiceEvent::Failed;
                    e.label = label;
                    e.reason = why;
                    push_event(e);
                    save_locked();
                }
            }
            continue; /* the next frame: the plan is asked again first */
        }
        /* nothing to do, or the running job is held: look again soon */
        std::unique_lock<std::mutex> l(mu_);
        if (stop_) break;
        cv_.wait_for(l, std::chrono::milliseconds(cfg_.poll_ms), [this] { return stop_.load() || kick_; });
    }
    if (cur.open) stop_job(cur, true); /* closed: the unfinished file goes, the job stays queued (its file entry says running) */
}

/* ------------------------------------------------------------------------------------------------ the toasts */

EventNotice event_notice(const ServiceEvent &e)
{
    EventNotice n;
    switch (e.kind) {
    case ServiceEvent::Done:
        n.text = e.label + " converted: " + bytes_phrase(e.bytes) + ".";
        break;
    case ServiceEvent::DoneReplaced:
        n.text = e.label + " converted. The original is deleted.";
        break;
    case ServiceEvent::DoneKeptLocked:
        n.text = e.label + " converted: " + bytes_phrase(e.bytes) + ". The original is kept.";
        break;
    case ServiceEvent::Failed:
        n.text = "Converting " + e.label + " failed: " + e.reason + ".";
        n.red = true;
        break;
    case ServiceEvent::DiskFull:
        n.text = "Disk almost full: conversions wait.";
        n.red = true;
        break;
    case ServiceEvent::RecordingPaused:
        n.text = "Conversions paused while recording.";
        break;
    case ServiceEvent::RecordingResumed:
        n.text = "Conversions go on.";
        break;
    }
    return n;
}

} // namespace vhs
