/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.6.0 (P3b): the controller's time-lapse (see controller.hpp, timelapse/timelapse.hpp and timelapse/series.hpp).
 *
 * A run shoots through the photo slot of the capture thread (the next good frame of the Time-lapse stream after the warm-up), one
 * picture at a time: the schedule asks for a picture when it is due, the scenes worker writes it into the series folder (the Annex K
 * tables added, nothing decoded), its completion counts it. From a 30 s interval the camera sleeps after a picture and wakes 1.5 s
 * before the next one. The end (any of them) makes the movie on the scenes worker after the last picture is written (the worker's
 * jobs run in order), and the dialog of board F follows (Snapshot::tl_saved_seq).
 */
#include "controller.hpp"

#include "jpeg/dht.hpp"
#include "record/av_libs.hpp"
#include "record/journal.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/naming.hpp"
#include "scenes/photos.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace vhs {

std::int64_t Controller::tl_speed() const
{
    return cfg_.fake ? std::max(1, cfg_.fake_tl_speed) : 1;
}

ModeReq Controller::tl_mode() const
{
    std::lock_guard<std::mutex> lock(sel_m_);
    return tl_mode_;
}

std::uint64_t Controller::tl_frame_bytes() const
{
    const ModeReq m = tl_mode(); /* the size the pictures are taken at */
    return tl_frame_estimate(m.w, m.h, tl_bytes_per_mpx_);
}

void Controller::timelapse_start(std::int64_t now_ms)
{
    if (tl_ || tl_saving_ || rec_ || timer_.active() || photo_ != PhotoStep::Idle) return;
    if (!tl_ready_) return; /* the start's look for leftovers has not finished (a moment after the app opens) */
    const CaptureStatus cam = pipe_->camera();
    if (cam.state != CamState::Streaming) return;
    const Selection sel = selection();
    const ModeReq mode = tl_mode();
    if (!sel.ok || sel.yuyv_only || !mode.valid()) { /* a camera without MJPEG: a live view only (section 20) */
        notices_.push(Notice{kNoticeNoMjpegTimelapse, false});
        return;
    }
    std::string why;
    const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
    if (!av) {
        std::fprintf(stderr, "[vhs] time-lapse: no FFmpeg: %s\n", why.c_str());
        notices_.push(Notice{kNoticeTlNoFfmpeg, false});
        return;
    }
    const Settings st = store_.get();
    FileOps &ops = posix_file_ops();
    if (ensure_folder(ops, folder_) != 0) {
        notices_.push(Notice{kNoticeTlFolder, false});
        return;
    }
    const int interval = tl_interval_nearest(st.timelapse_interval_s);
    const TlStop stop = tl_stop_of(st.timelapse_stop);
    const int planned = tl_planned_frames(interval, stop);
    const std::uint64_t floor = static_cast<std::uint64_t>(st.min_free_mb) << 20;
    const std::uint64_t free_b = free_bytes(folder_);
    const std::uint64_t fb = tl_frame_bytes();
    switch (tl_space(free_b, floor, planned, fb)) {
    case TlSpace::Refuse:
        std::fprintf(stderr, "[vhs] time-lapse: refused, %llu MB free (floor %d MB, %d frames planned of about %llu bytes)\n",
                     static_cast<unsigned long long>(free_b >> 20), st.min_free_mb, planned, static_cast<unsigned long long>(fb));
        notices_.push(planned > 0 ? Notice{tl_refuse_text(tl_need_bytes(planned, fb)), true} : Notice{kNoticeTlNoSpace, true});
        return;
    case TlSpace::Low: notices_.push(Notice{kNoticeTlLowSpace, false}); break;
    case TlSpace::Ok: break;
    }
    int number = 0;
    if (next_scene_number(ops, folder_, number) != 0) {
        notices_.push(Notice{kNoticeTlFolder, false});
        return;
    }
    SceneName n;
    n.prefix = st.prefix;
    n.number = number;
    n.when = when_text(static_cast<std::int64_t>(std::time(nullptr)), synced(), cfg_.utc);
    n.ext = "mkv";
    std::string stem = format_scene_name(n);
    stem = stem.substr(0, stem.size() - 4);
    auto r = std::make_unique<TlRun>();
    r->stem = stem;
    r->dir = folder_ + "/" + stem;
    if (make_dirs(ops, r->dir) != 0) {
        notices_.push(Notice{kNoticeTlFolder, false});
        return;
    }
    Journal j;
    j.state = "open";
    j.kind = "timelapse";
    j.series = stem;
    j.started = static_cast<std::int64_t>(std::time(nullptr));
    j.interval_s = interval;
    j.keep = st.timelapse_keep;
    journal_write(ops, folder_, stem, j); /* from the start: a kill leaves a series the next start finishes */
    r->sched.interval_s = interval;
    r->sched.stop = stop;
    r->mode = mode;
    r->av = av;
    r->t0_ms = now_ms;
    r->losses = cam.losses;
    r->lock = st.timelapse_lock;
    r->disk_at = now_ms;
    tl_ = std::move(r);
    send_dim(true); /* no idle dim (as while recording); 0.7.0: Screen off during the run switches it off itself (controller_screen.cpp) */
    std::fprintf(stderr, "[vhs] time-lapse: start %s, every %d s, stop %s (%d frames planned), %s, lock %s, keep %s, folder %s%s\n",
                 stem.c_str(), interval, tl_stop_text(stop).c_str(), planned, mode_text(mode).c_str(), st.timelapse_lock ? "on" : "off",
                 st.timelapse_keep ? "on" : "off", tl_->dir.c_str(),
                 tl_speed() > 1 ? (" (the fake clock runs " + std::to_string(tl_speed()) + " times faster)").c_str() : "");
    tl_request(now_ms, false); /* the first picture at once */
}

void Controller::timelapse_stop()
{
    if (tl_) tl_end(TlEnd::User);
}

void Controller::timelapse_shot_now(std::int64_t now_ms)
{
    if (!tl_ || tl_->pending) return; /* one picture at a time: a scheduled one on its way is the picture asked for */
    const TlSchedule &sc = tl_->sched;
    if (sc.stop.kind == TlStopKind::Frames && sc.frames + tl_->saving >= sc.stop.value) return;
    tl_request(now_ms, true);
}

void Controller::tl_request(std::int64_t now_ms, bool extra)
{
    TlRun &r = *tl_;
    if (r.asleep) { /* a late wake (or "Shot now" while asleep): the picture waits for the warm-up */
        pipe_->capture().set_asleep(false);
        r.asleep = false;
    }
    pipe_->capture().request_photo(r.mode, ++photo_id_, true);
    r.photo_id = photo_id_;
    r.pending = true;
    r.pending_extra = extra;
    r.pending_ms = now_ms;
    if (!extra) r.sched.taken((now_ms - r.t0_ms) * tl_speed());
}

void Controller::tl_step(std::int64_t now_ms, const CaptureStatus &cam, Snapshot &s)
{
    const Settings &st = store_.get();
    const std::uint64_t floor = static_cast<std::uint64_t>(st.min_free_mb) << 20;
    if (tl_) {
        TlRun &r = *tl_;
        const std::int64_t speed = tl_speed();
        if (cam.losses > r.losses) { /* unplugged: the movie is made from what was taken ("Camera unplugged." comes with the loss) */
            tl_end(TlEnd::CameraLost);
        } else {
            if (r.pending) {
                PhotoShot shot;
                if (pipe_->capture().take_photo(shot)) {
                    r.pending = false;
                    if (shot.ok && shot.id == r.photo_id) {
                        const int nr = r.next_n++;
                        ++r.saving;
                        const std::string dir = r.dir;
                        auto data = std::make_shared<std::vector<std::uint8_t>>(std::move(shot.data));
                        worker_.post([this, dir, nr, data]() -> std::function<void()> {
                            std::vector<std::uint8_t> fixed;
                            bool inserted = false;
                            const std::uint8_t *p = data->data();
                            std::size_t n = data->size();
                            if (ensure_dht(p, n, fixed, &inserted) && inserted) { /* the camera's JPEG lacks the tables */
                                p = fixed.data();
                                n = fixed.size();
                            }
                            const int w = tl_write_picture(posix_file_ops(), dir, nr, p, n);
                            if (w != 0) std::fprintf(stderr, "[vhs] time-lapse: picture %d not written (%d)\n", nr, w);
                            return [this, w, n] {
                                if (!tl_) return;
                                --tl_->saving;
                                if (w != 0) return;
                                ++tl_->sched.frames;
                                tl_->bytes += n;
                                if (tl_->lock && !tl_->locked) { /* Lock exposure and colour: after the first picture */
                                    pipe_->capture().set_lock(true);
                                    tl_->locked = true;
                                }
                            };
                        });
                    } else {
                        std::fprintf(stderr, "[vhs] time-lapse: a picture failed (%s): skipped\n", shot.error.c_str());
                    }
                } else if (now_ms - r.pending_ms > 8000) { /* the camera never delivered one */
                    pipe_->capture().cancel_photo();
                    r.pending = false;
                    std::fprintf(stderr, "[vhs] time-lapse: no frame for 8 s: the picture is skipped\n");
                }
            }
            const std::int64_t run = (now_ms - r.t0_ms) * speed;
            if (now_ms - r.disk_at >= 2000) { /* the movie must still fit above the floor */
                r.disk_at = now_ms;
                tl_free_ = free_bytes(folder_);
                tl_free_at_ = now_ms;
                if (tl_disk_stop(tl_free_, floor, r.bytes)) {
                    tl_end(TlEnd::DiskFull);
                    return tl_step(now_ms, cam, s);
                }
            }
            const int in_flight = r.saving + (r.pending ? 1 : 0);
            if (!r.pending && r.saving == 0 && r.sched.finished(run)) {
                tl_end(TlEnd::Done);
            } else if (!r.pending) {
                const bool room = r.sched.stop.kind != TlStopKind::Frames || r.sched.frames + in_flight < r.sched.stop.value;
                const std::int64_t gap = (r.sched.next_due_ms() - run) / speed; /* wall ms to the next shot */
                const std::int64_t lead = tl_wake_lead_ms(net::is_net_path(cam.device)); /* 0.9.0: a network camera wakes 4 s early */
                if (room && r.sched.due(run) && !r.sched.finished(run)) {
                    tl_request(now_ms, false);
                } else if (r.asleep && tl_should_wake(gap, lead)) {
                    pipe_->capture().set_asleep(false);
                    r.asleep = false;
                    std::fprintf(stderr, "[vhs] time-lapse: the camera wakes, the next shot in %lld ms\n", static_cast<long long>(gap));
                } else if (!r.asleep && r.saving == 0 && r.sched.frames > 0 && room && tl_should_sleep(r.sched.interval_s, gap, lead)) {
                    pipe_->capture().set_asleep(true);
                    r.asleep = true;
                }
            }
        }
    }
    if (tl_) {
        const TlRun &r = *tl_;
        const std::int64_t run = (now_ms - r.t0_ms) * tl_speed();
        s.tl_running = true;
        s.tl_asleep = r.asleep;
        s.tl_frames = r.sched.frames;
        s.tl_run_ms = run;
        s.tl_next_ms = std::max<std::int64_t>(0, (r.sched.next_due_ms() - run) / tl_speed());
        s.tl_bytes = r.bytes;
        s.tl_interval_s = r.sched.interval_s;
        s.tl_stop = r.sched.stop.id;
    } else {
        s.tl_interval_s = tl_interval_nearest(st.timelapse_interval_s);
        s.tl_stop = tl_stop_valid(st.timelapse_stop) ? st.timelapse_stop : std::string(kTlStopHand);
        if (capture_mode_ == CaptureMode::Timelapse && (tl_free_at_ == 0 || now_ms - tl_free_at_ >= 2000)) { /* the ready line's space */
            tl_free_ = free_bytes(folder_);
            tl_free_at_ = now_ms;
        }
    }
    s.tl_saving = tl_saving_;
    s.tl_free = tl_free_;
    s.tl_floor = floor;
    s.tl_frame_bytes = tl_frame_bytes();
    s.tl_saved_seq = tl_saved_seq_;
    s.tl_saved_frames = tl_saved_frames_;
    s.tl_saved_bytes = tl_saved_bytes_;
    s.tl_saved_file = tl_saved_file_;
}

void Controller::tl_end(TlEnd why)
{
    if (!tl_) return;
    std::unique_ptr<TlRun> r = std::move(tl_);
    if (r->pending) pipe_->capture().cancel_photo();
    pipe_->capture().set_asleep(false);
    if (r->locked) pipe_->capture().set_lock(false);
    screen_apply(screen_.restore(), "the run ended"); /* 0.7.0: the light back at once, before the notice and the saved dialog */
    send_dim(false);
    static const char *const kWhy[] = {"by hand", "its stop reached", "the camera unplugged", "the disk almost full", "VHS hidden or closed"};
    std::fprintf(stderr, "[vhs] time-lapse: end of %s (%s): %d picture(s) saved, %d on the way, %llu bytes\n", r->stem.c_str(),
                 kWhy[static_cast<int>(why)], r->sched.frames, r->saving, static_cast<unsigned long long>(r->bytes));
    if (why == TlEnd::DiskFull) notices_.push(Notice{kNoticeTlDiskFull, true});
    tl_saving_ = true;
    const Settings &st = store_.get();
    const std::uint64_t split = st.split ? static_cast<std::uint64_t>(st.split_mib) << 20 : 0;
    const std::string folder = folder_, stem = r->stem;
    const AvLibs *av = r->av;
    const int w = r->mode.w, h = r->mode.h;
    /* after the last picture's job (they run in order); never waited for here: a hide keeps the UI thread free (the worker goes on while
     * VHS is hidden), and a close joins the worker after its last job (Worker::stop), so the movie is made either way */
    worker_.post([this, folder, stem, split, av, w, h]() -> std::function<void()> {
        const TlBuild b = tl_finish(posix_file_ops(), *av, folder, stem, split);
        return [this, b, w, h] { tl_built(b, w, h); };
    });
}

void Controller::tl_built(const TlBuild &b, int w, int h)
{
    tl_saving_ = false;
    if (b.ok) {
        ++tl_saved_seq_;
        tl_saved_frames_ = b.frames;
        tl_saved_bytes_ = b.bytes;
        tl_saved_file_ = b.files.empty() ? std::string() : b.files.front();
        if (const std::uint64_t r = tl_bytes_per_mpx(b.bytes, b.frames, w, h)) tl_bytes_per_mpx_ = r; /* the movie's own average */
        ++scenes_recorded_;
        last_scene_ = tl_saved_file_;
    } else if (b.empty) {
        notices_.push(Notice{kNoticeTlEmpty, false});
    } else {
        notices_.push(Notice{std::string(kNoticeTlFailed) + b.error + ".", false});
    }
    recount();
}

} // namespace vhs
