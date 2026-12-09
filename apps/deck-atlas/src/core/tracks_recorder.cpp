/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the recorder (see tracks_recorder.hpp).
 */
#include "tracks_recorder.hpp"

#include "places_geo.hpp"

#include <algorithm>

namespace atlas {

RecSample sample_from_status(const GpsStatus &s, std::int64_t now_ms, std::int64_t wall_utc)
{
    RecSample r;
    r.mono_ms = now_ms;
    r.gps_on = s.kind != GpsStatus::Kind::Off;
    r.has_fix = s.has_fix();
    if (!r.has_fix) return r;
    r.fix_ms = s.fix.fix_ms;
    r.lat = s.fix.lat;
    r.lon = s.fix.lon;
    r.has_alt = s.fix.has_alt;
    r.alt = s.fix.alt_m;
    std::int64_t t = 0;
    if (!s.fix.utc.empty() && parse_gpx_time(s.fix.utc, t)) {
        r.has_utc = true;
        r.utc = t;
    } else if (wall_utc > 0) {
        const std::int64_t age_s = std::max<std::int64_t>(0, now_ms - s.fix.fix_ms) / 1000;
        r.has_utc = true;
        r.utc = wall_utc - age_s;
    }
    return r;
}

void Recorder::event(RecEventKind k, SaveError e, bool saved)
{
    RecEvent ev;
    ev.kind = k;
    ev.error = e;
    ev.saved = saved;
    events_.push_back(ev);
}

std::vector<RecEvent> Recorder::take_events()
{
    std::vector<RecEvent> out;
    out.swap(events_);
    return out;
}

int Recorder::unsaved_points() const
{
    if (state_ == RecState::Idle) return 0;
    return std::max(0, track_.point_count() - saved_points_);
}

std::int64_t Recorder::elapsed_ms(std::int64_t mono_ms) const
{
    std::int64_t t = run_acc_ms_;
    if (state_ == RecState::Recording) t += std::max<std::int64_t>(0, mono_ms - run_since_);
    return t;
}

std::int64_t Recorder::since_fix_ms(std::int64_t mono_ms) const
{
    if (state_ == RecState::Idle) return 0;
    return std::max<std::int64_t>(0, mono_ms - last_fix_ms_);
}

std::int64_t Recorder::since_save_ms(std::int64_t mono_ms) const
{
    if (!saved_once_) return -1;
    return std::max<std::int64_t>(0, mono_ms - last_ok_ms_);
}

void Recorder::run_start(std::int64_t mono_ms) { run_since_ = mono_ms; }

void Recorder::run_stop(std::int64_t mono_ms)
{
    if (state_ == RecState::Recording) run_acc_ms_ += std::max<std::int64_t>(0, mono_ms - run_since_);
}

void Recorder::close_segment()
{
    if (!seg_open_) return;
    seg_open_ = false;
    pending_ += "    </trkseg>\n";
    dirty_ = true;
}

StartRefusal Recorder::start(const RecSample &s)
{
    if (state_ != RecState::Idle) return StartRefusal::AlreadyRecording;
    if (!s.gps_on) return StartRefusal::GpsOff;
    if (!s.has_fix) return StartRefusal::WaitingForFix;
    if (s.mono_ms - s.fix_ms > kStartMaxAgeMs) return StartRefusal::OldFix;
    if (store_.dir().empty()) return StartRefusal::NoFolder;
    if (store_.full()) return StartRefusal::TracksFull;
    track_ = Track();
    acc_ = StatsAccumulator();
    seg_open_ = false;
    have_last_ = false;
    full_ = false;
    save_error_ = SaveError::None;
    events_.clear();
    pending_.clear();
    need_rewrite_ = true;
    tried_ = false;
    saved_once_ = false;
    saved_points_ = 0;
    full_failed_ = false;
    dirty_ = false;
    run_acc_ms_ = 0;
    id_ = store_.new_id(s.has_utc, s.utc);
    track_.name = s.has_utc ? auto_track_name(s.utc) : std::string("Track");
    state_ = RecState::Recording;
    reason_ = PauseReason::None;
    last_fix_ms_ = s.fix_ms;
    run_start(s.mono_ms);
    event(RecEventKind::Started);
    add_point(s);
    maybe_save(s.mono_ms);
    return StartRefusal::None;
}

void Recorder::add_point(const RecSample &s)
{
    if (full_) return;
    if (!seg_open_) {
        seg_open_ = true;
        track_.segs.emplace_back();
        acc_.begin_segment();
        pending_ += "    <trkseg>\n";
    }
    TrackPoint p;
    p.lat = s.lat;
    p.lon = s.lon;
    p.has_ele = s.has_alt;
    p.ele = s.has_alt ? s.alt : 0;
    p.has_time = s.has_utc;
    p.time = s.has_utc ? s.utc : 0;
    track_.segs.back().pts.push_back(p);
    acc_.add(p);
    pending_ += trkpt_xml(p);
    dirty_ = true;
    have_last_ = true;
    last_lat_ = s.lat;
    last_lon_ = s.lon;
    last_pt_ms_ = s.fix_ms;
}

std::string Recorder::rec_text() const
{
    std::string t = tracks_gpx_head() + track_open_xml(track_.name);
    for (std::size_t i = 0; i < track_.segs.size(); ++i) {
        const TrackSegment &seg = track_.segs[i];
        if (seg.pts.empty()) continue;
        t += "    <trkseg>\n";
        for (const TrackPoint &p : seg.pts) t += trkpt_xml(p);
        const bool open_last = seg_open_ && i + 1 == track_.segs.size();
        if (!open_last) t += "    </trkseg>\n";
    }
    return t;
}

bool Recorder::save_rec()
{
    const std::string path = store_.rec_path_of(id_);
    TrackFileIo &io = store_.io();
    bool ok;
    if (need_rewrite_) {
        ok = io.make_dirs(store_.dir()) && io.write_atomic(path, rec_text());
        if (ok) {
            need_rewrite_ = false;
            pending_.clear();
        }
    } else if (pending_.empty()) {
        ok = true;
    } else {
        ok = io.append(path, pending_);
        if (ok) pending_.clear();
        else need_rewrite_ = true; /* a half written append is possible: the next save writes it all again */
    }
    if (!ok) {
        const SaveError e = save_error_of(io.last_error());
        save_error_ = e == SaveError::None ? SaveError::CannotWrite : e;
    }
    return ok;
}

void Recorder::maybe_save(std::int64_t mono_ms)
{
    if (state_ == RecState::Idle) return;
    if (!dirty_ && save_error_ == SaveError::None) return;
    if (tried_ && mono_ms - last_try_ms_ < kAutosaveMs) return;
    tried_ = true;
    last_try_ms_ = mono_ms;
    const SaveError before = save_error_;
    if (save_rec()) {
        dirty_ = false;
        saved_points_ = track_.point_count();
        saved_once_ = true;
        last_ok_ms_ = mono_ms;
        if (before != SaveError::None) event(RecEventKind::SaveRecovered);
        save_error_ = SaveError::None;
    } else if (before == SaveError::None) {
        event(RecEventKind::SaveFailed, save_error_);
    }
}

void Recorder::feed(const RecSample &s)
{
    if (state_ == RecState::Idle) return;
    if (full_) {
        finish_after_full(s.mono_ms);
        return;
    }
    if (state_ == RecState::Paused) {
        maybe_save(s.mono_ms);
        return;
    }
    const bool fresh = s.gps_on && s.has_fix && s.mono_ms - s.fix_ms <= kFixGapMs;
    const bool new_fix = fresh && s.fix_ms != last_fix_ms_;
    if (new_fix) {
        const bool gap = s.fix_ms - last_fix_ms_ > kFixGapMs;
        if (state_ == RecState::WaitingForFix) {
            state_ = RecState::Recording;
            run_start(s.mono_ms);
            event(RecEventKind::FixBack);
            close_segment();
        } else if (gap) {
            close_segment();
        }
        bool take = false;
        if (!seg_open_ || !have_last_) take = true;
        else {
            const double d = distance_m(last_lat_, last_lon_, s.lat, s.lon);
            const std::int64_t dt = s.fix_ms - last_pt_ms_;
            take = d >= kRecDistanceM || (dt >= kRecIntervalMs && d >= kRecStillM);
        }
        last_fix_ms_ = s.fix_ms;
        if (take) {
            add_point(s);
            if (track_.point_count() >= kTrackPointsMax) {
                full_ = true;
                finish_after_full(s.mono_ms);
                return;
            }
        }
    } else if (state_ == RecState::Recording && s.mono_ms - last_fix_ms_ > kFixGapMs) {
        run_stop(last_fix_ms_);   /* the recorded time ends with the last fix, not ten seconds later */
        state_ = RecState::WaitingForFix;
        close_segment();
        event(RecEventKind::WaitingForFix);
    }
    maybe_save(s.mono_ms);
}

void Recorder::finish_after_full(std::int64_t mono_ms)
{
    /* the track is as long as it may be: save it for good (retried at the autosave rhythm if the disk refuses) */
    if (full_failed_ && mono_ms - last_try_ms_ < kAutosaveMs) return;
    last_try_ms_ = mono_ms;
    tried_ = true;
    const StopResult r = stop(StopAction::Save, mono_ms);
    if (r.ok) {
        full_failed_ = false;
        event(RecEventKind::PointsFull, SaveError::None, true);
    } else if (!full_failed_) {
        full_failed_ = true;
        save_error_ = r.error;
        event(RecEventKind::PointsFull, r.error, false);
    }
}

bool Recorder::pause(std::int64_t mono_ms)
{
    if (state_ != RecState::Recording && state_ != RecState::WaitingForFix) return false;
    run_stop(mono_ms);
    state_ = RecState::Paused;
    reason_ = PauseReason::User;
    close_segment();
    event(RecEventKind::Paused);
    maybe_save(mono_ms);
    return true;
}

bool Recorder::resume(std::int64_t mono_ms)
{
    if (state_ != RecState::Paused) return false;
    state_ = RecState::Recording;
    reason_ = PauseReason::None;
    last_fix_ms_ = mono_ms;       /* a grace of kFixGapMs for the fix to come back */
    run_start(mono_ms);
    event(RecEventKind::Resumed);
    return true;
}

void Recorder::leave_front(std::int64_t mono_ms)
{
    if (state_ != RecState::Recording && state_ != RecState::WaitingForFix) return;
    run_stop(mono_ms);
    state_ = RecState::Paused;
    reason_ = PauseReason::Away;
    close_segment();
    event(RecEventKind::AwayPaused);
    maybe_save(mono_ms);
}

StopResult Recorder::stop(StopAction action, std::int64_t mono_ms)
{
    StopResult r;
    if (state_ == RecState::Idle) return r;
    Track t = track_;
    t.recompute();
    if (action == StopAction::Save) {
        if (t.point_count() == 0) {
            /* nothing to keep: the same as a discard without a backup */
            (void)store_.io().remove(store_.rec_path_of(id_));
            r.ok = true;
            r.store_result = TrackResult::Invalid;
        } else {
            const TrackResult sr = store_.save_track(t, id_, false);
            if (sr != TrackResult::Ok) {
                /* the points stay in memory and the recording goes on */
                r.ok = false;
                r.store_result = sr;
                r.error = store_.last_save_error() == SaveError::None ? SaveError::CannotWrite : store_.last_save_error();
                if (sr == TrackResult::Invalid) r.error = SaveError::CannotWrite;
                return r;
            }
            r.ok = true;
            r.id = id_;
            (void)store_.io().remove(store_.rec_path_of(id_));
        }
    } else {
        if (t.point_count() > 0) (void)store_.backup_text(write_track_gpx(t));
        (void)store_.io().remove(store_.rec_path_of(id_));
        r.ok = true;
    }
    run_stop(mono_ms);
    r.track = std::move(t);
    state_ = RecState::Idle;
    reason_ = PauseReason::None;
    full_ = false;
    track_ = Track();
    acc_ = StatsAccumulator();
    pending_.clear();
    dirty_ = false;
    save_error_ = SaveError::None;
    event(RecEventKind::Stopped, SaveError::None, action == StopAction::Save && r.ok);
    return r;
}

} // namespace atlas
