/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the convert queue (see queue.hpp).
 */
#include "queue.hpp"

#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vhs {

Job *Queue::mut(std::uint32_t id)
{
    for (Job &j : jobs_)
        if (j.id == id) return &j;
    return nullptr;
}

const Job *Queue::find(std::uint32_t id) const
{
    for (const Job &j : jobs_)
        if (j.id == id) return &j;
    return nullptr;
}

const Job *Queue::find_for(const std::string &folder, const std::string &name) const
{
    for (const Job &j : jobs_)
        if (j.spec.folder == folder && j.spec.name == name) return &j;
    return nullptr;
}

const Job *Queue::find_result(const std::string &folder, const std::string &out_name) const
{
    for (const Job &j : jobs_)
        if (j.spec.folder == folder && j.out_name == out_name) return &j;
    return nullptr;
}

bool Queue::out_taken(const std::string &out_name) const
{
    for (const Job &j : jobs_)
        if (j.out_name == out_name) return true;
    return false;
}

std::size_t Queue::live_count() const
{
    std::size_t n = 0;
    for (const Job &j : jobs_)
        if (j.state != JobState::Failed) ++n;
    return n;
}

std::uint32_t Queue::add(const JobSpec &spec, const std::string &out_name)
{
    Job j;
    j.id = next_id_++;
    j.spec = spec;
    j.out_name = out_name;
    jobs_.push_back(j);
    ++gen_;
    return j.id;
}

bool Queue::cancel(std::uint32_t id)
{
    Job *j = mut(id);
    if (!j) return false;
    if (j->state == JobState::Running) {
        if (std::find(cancel_.begin(), cancel_.end(), id) == cancel_.end()) cancel_.push_back(id);
        ++gen_;
        return true;
    }
    jobs_.erase(jobs_.begin() + (j - jobs_.data()));
    ++gen_;
    return true;
}

bool Queue::cancel_requested(std::uint32_t id) const
{
    return std::find(cancel_.begin(), cancel_.end(), id) != cancel_.end();
}

void Queue::on_cancelled(std::uint32_t id)
{
    cancel_.erase(std::remove(cancel_.begin(), cancel_.end(), id), cancel_.end());
    for (std::size_t i = 0; i < jobs_.size(); ++i)
        if (jobs_[i].id == id) {
            jobs_.erase(jobs_.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    ++gen_;
}

bool Queue::pause(std::uint32_t id)
{
    Job *j = mut(id);
    if (!j || j->state == JobState::Failed) return false;
    j->user_paused = true;
    ++gen_;
    return true;
}

bool Queue::resume(std::uint32_t id)
{
    Job *j = mut(id);
    if (!j) return false;
    if (j->state == JobState::Failed) { /* run it again, from zero */
        j->state = JobState::Waiting;
        j->error.clear();
        j->frames_done = j->frames_total = j->elapsed_ms = 0;
        j->permille = 0;
    }
    j->user_paused = false;
    ++gen_;
    return true;
}

void Queue::pause_all()
{
    for (Job &j : jobs_)
        if (j.state != JobState::Failed) j.user_paused = true;
    ++gen_;
}

void Queue::resume_all()
{
    for (Job &j : jobs_)
        if (j.state != JobState::Failed) j.user_paused = false;
    ++gen_;
}

bool Queue::any_active() const
{
    for (const Job &j : jobs_)
        if (j.state != JobState::Failed && !j.user_paused) return true;
    return false;
}

std::uint32_t Queue::plan(const QueueInputs &in)
{
    if (in.temp_c >= 0) {
        if (in.temp_c > kThermalPauseC) hot_ = true;
        else if (in.temp_c < kThermalResumeC) hot_ = false;
    }
    const bool rec_block = in.recording || (in.rec_end_ms >= 0 && in.now_ms - in.rec_end_ms < kRecordingResumeMs);
    const bool batt = in.power == PowerState::Battery;
    for (Job &j : jobs_) {
        const Hold was = j.hold;
        j.hold = Hold::None;
        j.free_bytes = in.free_bytes;
        j.temp_c = in.temp_c;
        j.need_bytes = 0;
        if (j.state == JobState::Failed) continue;
        if (j.user_paused) j.hold = Hold::User;
        else if (rec_block) j.hold = Hold::Recording;
        else if (hot_) j.hold = Hold::Thermal;
        else if (batt && (in.only_charging || j.spec.fast)) j.hold = Hold::Battery;
        else if (j.state == JobState::Waiting && in.free_bytes >= 0) {
            Target t;
            if (parse_target_id(j.spec.target_id, board_, t)) {
                ConvSource s;
                s.w = j.spec.src_w;
                s.h = j.spec.src_h;
                s.duration_ms = j.spec.src_ms;
                j.need_bytes = disk_needed(board_, t, s);
                if (static_cast<std::uint64_t>(in.free_bytes) < j.need_bytes) j.hold = Hold::Disk;
            }
        }
        if (j.hold != was) ++gen_;
    }
    /* the slot: the running job keeps it (paused or not) */
    for (const Job &j : jobs_)
        if (j.state == JobState::Running) return j.hold == Hold::None ? j.id : 0;
    for (Job &j : jobs_) {
        if (j.state != JobState::Waiting || j.hold != Hold::None) continue;
        if (j.closed_note) j.hold = Hold::Closed; /* informational: it starts at once */
        return j.id;
    }
    return 0;
}

void Queue::on_started(std::uint32_t id)
{
    Job *j = mut(id);
    if (!j) return;
    j->state = JobState::Running;
    j->closed_note = false;
    j->hold = Hold::None;
    j->frames_done = j->elapsed_ms = 0;
    j->permille = 0;
    ++gen_;
}

void Queue::on_progress(std::uint32_t id, std::int64_t done, std::int64_t total, std::int64_t elapsed_ms)
{
    Job *j = mut(id);
    if (!j) return;
    j->frames_done = done;
    j->frames_total = total;
    j->elapsed_ms = elapsed_ms;
    const int pm = total > 0 ? static_cast<int>(std::min<std::int64_t>(1000, std::max<std::int64_t>(0, done * 1000 / total))) : 0;
    if (pm / 10 != j->permille / 10) ++gen_; /* the UI shows whole percents */
    j->permille = pm;
}

void Queue::on_finished(std::uint32_t id)
{
    for (std::size_t i = 0; i < jobs_.size(); ++i)
        if (jobs_[i].id == id) {
            jobs_.erase(jobs_.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    cancel_.erase(std::remove(cancel_.begin(), cancel_.end(), id), cancel_.end());
    ++gen_;
}

void Queue::on_failed(std::uint32_t id, const std::string &why)
{
    Job *j = mut(id);
    if (!j) return;
    j->state = JobState::Failed;
    j->error = why;
    j->user_paused = false;
    j->hold = Hold::None;
    j->frames_done = j->frames_total = j->elapsed_ms = 0;
    j->permille = 0;
    cancel_.erase(std::remove(cancel_.begin(), cancel_.end(), id), cancel_.end());
    ++gen_;
}

void Queue::on_requeued(std::uint32_t id)
{
    Job *j = mut(id);
    if (!j) return;
    j->state = JobState::Waiting;
    j->frames_done = j->frames_total = j->elapsed_ms = 0;
    j->permille = 0;
    ++gen_;
}

/* ------------------------------------------------------------------------------------------------ the file */

std::string Queue::to_json() const
{
    json::Value root = json::Value::object();
    root.set("v", json::Value::number(1));
    root.set("next_id", json::Value::number(next_id_));
    json::Value arr;
    arr.type = json::Value::Arr;
    for (const Job &j : jobs_) {
        json::Value o = json::Value::object();
        o.set("id", json::Value::number(j.id));
        o.set("folder", json::Value::string(j.spec.folder));
        o.set("name", json::Value::string(j.spec.name));
        o.set("label", json::Value::string(j.spec.label));
        o.set("out", json::Value::string(j.out_name));
        o.set("target", json::Value::string(j.spec.target_id));
        o.set("codec", json::Value::string(j.spec.src_codec));
        o.set("w", json::Value::number(j.spec.src_w));
        o.set("h", json::Value::number(j.spec.src_h));
        o.set("ms", json::Value::number(static_cast<double>(j.spec.src_ms)));
        o.set("fast", json::Value::boolean(j.spec.fast));
        o.set("replace", json::Value::boolean(j.spec.replace));
        o.set("state", json::Value::string(j.state == JobState::Running ? "running" : j.state == JobState::Failed ? "failed" : "waiting"));
        if (j.user_paused) o.set("paused", json::Value::boolean(true));
        if (j.closed_note) o.set("closed", json::Value::boolean(true));
        if (j.state == JobState::Failed) o.set("error", json::Value::string(j.error));
        arr.arr.push_back(o);
    }
    root.set("jobs", arr);
    return json::write(root);
}

bool Queue::from_json(const std::string &text)
{
    jobs_.clear();
    cancel_.clear();
    json::Value root;
    if (!json::parse(text, root) || !root.is_obj()) return false;
    const json::Value *v = root.get("v");
    if (!v || v->type != json::Value::Num || v->n != 1) return false;
    if (const json::Value *n = root.get("next_id"); n && n->type == json::Value::Num && n->n >= 1 && n->n < 4e9) next_id_ = static_cast<std::uint32_t>(n->n);
    const json::Value *arr = root.get("jobs");
    if (!arr || arr->type != json::Value::Arr) return true;
    auto str = [](const json::Value &o, const char *k, std::string &out) {
        const json::Value *x = o.get(k);
        if (x && x->type == json::Value::Str) out = x->s;
    };
    auto num = [](const json::Value &o, const char *k, double lo, double hi, double def) {
        const json::Value *x = o.get(k);
        return x && x->type == json::Value::Num && std::isfinite(x->n) ? std::min(hi, std::max(lo, x->n)) : def;
    };
    auto flag = [](const json::Value &o, const char *k) {
        const json::Value *x = o.get(k);
        return x && x->type == json::Value::Bool && x->b;
    };
    for (const json::Value &o : arr->arr) {
        if (!o.is_obj() || jobs_.size() >= 200) continue;
        Job j;
        j.id = static_cast<std::uint32_t>(num(o, "id", 1, 4e9, 0));
        str(o, "folder", j.spec.folder);
        str(o, "name", j.spec.name);
        str(o, "label", j.spec.label);
        str(o, "out", j.out_name);
        str(o, "target", j.spec.target_id);
        str(o, "codec", j.spec.src_codec);
        if (j.id == 0 || j.spec.folder.empty() || j.spec.name.empty() || j.out_name.empty() || j.spec.target_id.empty()) continue;
        j.spec.src_w = static_cast<int>(num(o, "w", 0, 20000, 0));
        j.spec.src_h = static_cast<int>(num(o, "h", 0, 20000, 0));
        j.spec.src_ms = static_cast<std::int64_t>(num(o, "ms", 0, 1e12, 0));
        j.spec.fast = flag(o, "fast");
        j.spec.replace = flag(o, "replace");
        j.user_paused = flag(o, "paused");
        std::string st;
        str(o, "state", st);
        if (st == "failed") {
            j.state = JobState::Failed;
            str(o, "error", j.error);
            j.user_paused = false;
        } else {
            j.state = JobState::Waiting; /* a running job restarts from zero (its .part file is deleted at start) */
            j.closed_note = st == "running" || flag(o, "closed");
        }
        next_id_ = std::max(next_id_, j.id + 1);
        jobs_.push_back(j);
    }
    ++gen_;
    return true;
}

int Queue::save(FileOps &ops, const std::string &path)
{
    const std::string text = to_json();
    if (text == saved_) return 1;
    const int r = atomic_write_file(ops, path, text);
    if (r == 0) saved_ = text;
    return r;
}

int Queue::load(FileOps &ops, const std::string &path)
{
    std::string text;
    const int r = read_small_file(ops, path, text, 1u << 20);
    if (r != 0) {
        jobs_.clear();
        return r;
    }
    if (!from_json(text)) return -EINVAL;
    saved_.clear(); /* the first save writes the restored state (running became waiting) */
    return 0;
}

/* ------------------------------------------------------------------------------------------------ texts */

std::string scene_row_state(const Job &j)
{
    if (j.state == JobState::Failed) return "Convert failed";
    if (j.state == JobState::Running) {
        const std::string pct = std::to_string(j.permille / 10) + " %";
        return (j.hold == Hold::None ? "Converting " : "Paused ") + pct;
    }
    return "Waiting to convert";
}

namespace {

ConvSource source_of(const Job &j)
{
    ConvSource s;
    s.name = j.spec.name;
    s.label = j.spec.label;
    s.codec = j.spec.src_codec;
    s.w = j.spec.src_w;
    s.h = j.spec.src_h;
    s.duration_ms = j.spec.src_ms;
    return s;
}

} // namespace

double job_estimate_minutes(const Job &j, const ConvertBoard &board)
{
    Target t;
    if (!parse_target_id(j.spec.target_id, board, t)) return 0;
    return estimate_minutes(board, t, source_of(j), j.spec.fast ? Speed::Fast : Speed::Background);
}

std::string job_target_label(const Job &j, const ConvertBoard &board)
{
    Target t;
    if (!parse_target_id(j.spec.target_id, board, t)) return j.spec.target_id;
    return std::string(t.codec_name()) + " " + t.size;
}

LeaveAsk leave_question(bool any_active, bool can_stay_hidden)
{
    if (!any_active) return LeaveAsk::None;
    return can_stay_hidden ? LeaveAsk::Background : LeaveAsk::Pause;
}

std::string jobs_phrase(std::size_t n)
{
    return std::to_string(n) + (n == 1 ? " job" : " jobs");
}

JobLine job_line(const Job &j, const ConvertBoard &board)
{
    JobLine l;
    if (j.state == JobState::Failed) {
        l.head = "Failed";
        l.tail = ": " + j.error;
        return l;
    }
    const std::string pct = std::to_string(j.permille / 10) + " %";
    auto reason = [&]() -> std::string {
        switch (j.hold) {
        case Hold::User: return "by you.";
        case Hold::Recording: return "a recording started. Goes on after it.";
        case Hold::Thermal: return "too warm (" + std::to_string(j.temp_c) + " C). Goes on under " + std::to_string(kThermalResumeC) + " C.";
        case Hold::Closed: return "VHS was closed. Goes on now.";
        case Hold::Disk:
            return bytes_phrase(static_cast<std::uint64_t>(std::max<std::int64_t>(0, j.free_bytes))) + " free, " + bytes_phrase(j.need_bytes) + " needed.";
        case Hold::Battery: return "on battery. Starts when charging.";
        case Hold::None: break;
        }
        return std::string();
    };
    if (j.state == JobState::Running) {
        if (j.hold == Hold::None) {
            l.head = "Converting " + pct;
            double left = -1;
            /* from the measured rate (the time this run took for the frames done) as soon as 2 % are done and 2 s have passed; before
             * that the model's estimate. Under 5 minutes left it reads to 5 seconds ("about 1 min 40 s left"), above in whole minutes. */
            if (j.permille >= 20 && j.elapsed_ms >= 2000 && j.frames_done > 0 && j.frames_total > j.frames_done)
                left = static_cast<double>(j.elapsed_ms) / 60000.0 * static_cast<double>(j.frames_total - j.frames_done) / static_cast<double>(j.frames_done);
            else if (j.permille >= 20 && j.elapsed_ms >= 2000 && j.permille < 1000) left = static_cast<double>(j.elapsed_ms) / 60000.0 * (1000 - j.permille) / j.permille;
            else if (j.permille < 1000) left = job_estimate_minutes(j, board) * (1000 - j.permille) / 1000.0;
            if (left >= 0) {
                const std::string t = left_phrase(left);
                l.tail = (t.compare(0, 5, "under") == 0 ? " - " : " - about ") + t + " left";
            }
        } else {
            l.head = "Paused";
            l.tail = " - " + reason();
        }
        return l;
    }
    /* waiting */
    switch (j.hold) {
    case Hold::User:
    case Hold::Closed:
        l.head = "Paused";
        l.tail = " - " + reason();
        break;
    case Hold::Disk:
    case Hold::Battery:
    case Hold::Thermal:
    case Hold::Recording:
        l.head = "Waiting";
        l.tail = " - " + reason();
        break;
    default: {
        l.head = "Waiting";
        const double m = job_estimate_minutes(j, board);
        l.tail = m > 0 ? " - " + time_phrase(m) : std::string();
        break;
    }
    }
    return l;
}

} // namespace vhs
