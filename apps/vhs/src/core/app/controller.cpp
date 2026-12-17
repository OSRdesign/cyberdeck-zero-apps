/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the app model (see controller.hpp).
 */
#include "controller.hpp"
#include "controller_rec.hpp"

#include "audio/alsa/audio_capture.hpp"
#include "audio/alsa/open_policy.hpp"
#include "audio/fake_alsa.hpp"
#include "drives/demo_drives.hpp"
#include "edit/commit.hpp"
#include "edit/texts.hpp"
#include "audio/mic_match.hpp"
#include "play/fake_output.hpp"
#include "play/overlay/overlay.hpp"
#include "camera/identity.hpp"
#include "live/clock.hpp"
#include "modes/codec_caps.hpp"
#include "record/av_libs.hpp"
#include "record/disk_guard.hpp"
#include "record/journal.hpp"
#include "scenes/demo.hpp"
#include "scenes/locks.hpp"
#include "scenes/thumbs.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/naming.hpp"

#include <sys/resource.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>

namespace vhs {

/* the process's CPU time (user + system), ms: the playback's core share in the log */
static std::int64_t process_cpu_ms()
{
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) != 0) return 0;
    return (static_cast<std::int64_t>(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000) + (ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1000;
}

/* 0.3.0: the scenes' stand-in for the launcher's status.state (VHS_FAKE_SYSVOL "50@0,70@3000": the level at each time since the
 * movie opened; before the first step there is no file) */
namespace {
class FakeSysvolIo : public FactsIo {
public:
    explicit FakeSysvolIo(std::function<int()> vol) : vol_(std::move(vol)) {}
    bool stat(const std::string &path, std::string &stamp) override
    {
        if (path.find("status.state") == std::string::npos) return false;
        const int v = vol_();
        if (v < 0) return false;
        stamp = std::to_string(v);
        return true;
    }
    bool read(const std::string &path, std::string &text, size_t) override
    {
        if (path.find("status.state") == std::string::npos) return false;
        text = "v=1\npid=" + std::to_string(static_cast<long>(getpid())) + "\nvolume=" + std::to_string(vol_()) + "\nmute=0\n";
        return true;
    }
    bool pid_alive(long) override { return true; }

private:
    std::function<int()> vol_;
};
} // namespace

int ram_mb(const std::string &root)
{
    std::ifstream f(root + "/proc/meminfo");
    std::string line;
    while (std::getline(f, line)) {
        if (line.compare(0, 9, "MemTotal:") != 0) continue;
        const long kb = std::strtol(line.c_str() + 9, nullptr, 10);
        return kb > 0 ? static_cast<int>(kb / 1024) : -1;
    }
    return -1;
}

Controller::Controller(ControllerConfig cfg) : cfg_(std::move(cfg)), cstore_(posix_file_ops()), store_(posix_file_ops())
{
    screen_ = ScreenOff(cfg_.screen_idle_ms); /* 0.7.0 */
    soc_ = detect_soc(cfg_.sys_root);
    for (SocClass c : {SocClass::Bcm2712, SocClass::Bcm2711, SocClass::Bcm2837, SocClass::Other})
        if (cfg_.soc_override == soc_name(c)) soc_ = c;
    /* P2a: the board class of the badge table (device tree data), and the hardware H.264 encoder by its node */
    profile_.cls = detect_board_class(cfg_.sys_root);
    {
        BoardClass forced;
        if (!cfg_.soc_override.empty() && parse_board_class(cfg_.soc_override, forced)) {
            profile_.cls = forced;
            switch (forced) {
            case BoardClass::Zero2:
            case BoardClass::Pi3: soc_ = SocClass::Bcm2837; break;
            case BoardClass::Pi4: soc_ = SocClass::Bcm2711; break;
            case BoardClass::Pi5: soc_ = SocClass::Bcm2712; break;
            case BoardClass::Other: soc_ = SocClass::Other; break;
            }
        }
    }
    profile_.hw_h264 = cfg_.fake ? cfg_.fake_hw_h264 : !detect_codec_caps(cfg_.sys_root, cfg_.dev_root).h264_encode.empty();
    /* the fake camera reads a settings file only when one is named (VHS_SETTINGS): never the user's */
    const bool no_file = cfg_.fake && cfg_.settings_path.empty() && !std::getenv("VHS_SETTINGS");
    if (!no_file) store_.load(cfg_.settings_path.empty() ? settings_path() : cfg_.settings_path);
    store_.set_read_only(!cfg_.persist);
    if (cfg_.fake && !cfg_.settings_overrides.empty()) {
        /* the scenes' settings (VHS_SET), never written: the fake camera's store is read-only */
        Settings s = store_.get();
        apply_settings_overrides(s, cfg_.settings_overrides);
        store_.set_read_only(true);
        store_.set(s);
    }
    {
        /* 0.2.0: the recording format. A user of 0.1.3 (a settings file without "format") keeps MJPEG copy and gets the hint
         * row; a new install starts on the board default (modes/formats.hpp migrate_format) */
        const Settings cur = store_.get();
        const FormatState fs = migrate_format(cur.format, cur.format_hint, store_.existed(), cur.video_size, profile_);
        if (fs.format != cur.format || fs.hint != cur.format_hint) {
            Settings n = cur;
            n.format = fs.format;
            n.format_hint = fs.hint;
            store_.set(n);
            std::fprintf(stderr, "[vhs] format: %s: %s%s\n", store_.existed() ? "a settings file of 0.1.3: MJPEG copy kept" : "a new install: the board default",
                         fs.format.c_str(), fs.hint == "pending" ? " (the hint row comes up in Settings)" : "");
        }
    }
    sel_settings_ = store_.get();
    {
        /* 0.7.0: the capture mode last chosen; Time-lapse only selects the mode, nothing starts. Checked against the camera in step() */
        const std::string &m = store_.get().capture_mode;
        if (m == kCaptureModeVideo || m == kCaptureModeTimelapse) {
            set_capture_mode(m == kCaptureModeVideo ? CaptureMode::Video : CaptureMode::Timelapse);
            mode_check_ = true;
            std::fprintf(stderr, "[vhs] mode: %s, as last used\n", m == kCaptureModeVideo ? "Video" : "Time-lapse");
        }
    }
    if (!cfg_.folder.empty()) {
        folder_ = cfg_.folder;
    } else if (cfg_.fake) {
        /* the fake camera never writes into the user's folder: the harness's run folder, else a temporary one */
        const char *sd = std::getenv("APPLAUNCH_STATE_DIR");
        std::string base = sd && sd[0] ? std::string(sd) : std::string();
        if (!base.empty()) {
            const std::size_t s = base.find_last_of('/');
            folder_ = (s == std::string::npos ? base : base.substr(0, s)) + "/vhs-folder";
        } else {
            const char *tmp = std::getenv("TMPDIR");
            folder_ = std::string(tmp && tmp[0] ? tmp : "/tmp") + "/vhs-fake-" + std::to_string(::getpid());
        }
    } else {
        folder_ = expand_home(store_.get().folder);
    }
    box_w_ = cfg_.box_w;
    box_h_ = cfg_.box_h;
    V4l2Api *api = nullptr;
    if (cfg_.fake) {
        FakeOptions fo = cfg_.fake_opt;
        fo.probe_ok = !cfg_.fake_more.empty();
        fake_ = std::make_unique<FakeCamera>(fo);
        if (!fake_->canned_error().empty()) std::fprintf(stderr, "[vhs] fake camera: %s\n", fake_->canned_error().c_str());
        if (cfg_.fake_more.empty()) {
            finder_ = make_fake_finder(*fake_);
            api = fake_.get();
        } else { /* 0.1.2: several cameras behind one V4l2Api; each answers a second open for the chooser's scan */
            std::vector<FakeCamera *> all;
            all.push_back(fake_.get());
            for (FakeOptions o : cfg_.fake_more) {
                o.probe_ok = true;
                fake_more_.push_back(std::make_unique<FakeCamera>(o));
                all.push_back(fake_more_.back().get());
            }
            bus_ = std::make_unique<FakeCameraBus>(all);
            finder_ = make_fake_bus_finder(all);
            api = bus_.get();
        }
    } else {
        real_api_ = make_real_v4l2();
        api = real_api_.get();
        finder_ = cfg_.device.empty() ? make_system_finder(*api, cfg_.dev_root, cfg_.sys_root)
                                      : make_fixed_finder(cfg_.device, cfg_.sys_root);
    }
    {
        /* 0.9.0 (066 V4): the saved network cameras (network-cameras.json next to settings.json; with the fake camera only when a
         * settings file is named, as cameras.json). The router sends "net:" paths to them and every other one to the camera API;
         * the finder lists and picks USB and network cameras as one */
        net::NetCamsOptions no = cfg_.net_opt;
        /* 0.9.0 (066 V8): the scenes' network cameras: answered in memory, no socket (net/scene_net.hpp) */
        if (cfg_.fake && (!cfg_.fake_net.empty() || !cfg_.fake_mdns.empty() || !cfg_.fake_pair.empty() || !cfg_.fake_netcam.empty())) {
            std::string warn;
            net::parse_scene_net(cfg_.fake_net, cfg_.fake_mdns, cfg_.fake_pair, cfg_.fake_netcam, scene_net_, &warn);
            if (!warn.empty()) std::fprintf(stderr, "[vhs] fake network cameras: %s\n", warn.c_str());
            scene_net_on_ = true;
            net::scene_net_options(scene_net_, no);
        }
        if (cfg_.fake && !no.browse) no.browse = [](const net::MdnsBrowseOptions &) { return net::MdnsBrowseResult(); };
        if (const char *b = std::getenv("VHS_NET_VIDEO_BIAS_US")) { /* 066 V5: the B138 calibration hook (net_camera.hpp) */
            char *end = nullptr;
            const long v = std::strtol(b, &end, 10);
            if (end != b && v > -1000000 && v < 1000000) {
                no.video_bias_us = static_cast<int>(v);
                std::fprintf(stderr, "[vhs] network cameras: picture times moved %ld us earlier (VHS_NET_VIDEO_BIAS_US)\n", v);
            }
        }
        net_ = std::make_unique<net::NetCams>(posix_file_ops(), no);
        const bool no_nfile = cfg_.fake && cfg_.settings_path.empty() && !std::getenv("VHS_SETTINGS") && !std::getenv("VHS_NET_CAMERAS");
        if (!no_nfile) net_->load(net::net_cameras_path(cfg_.settings_path.empty() ? settings_path() : cfg_.settings_path));
        net_->set_read_only(!cfg_.persist);
        if (scene_net_on_) net::scene_net_seed(scene_net_, net_->store());
        router_ = std::make_unique<net::NetRouter>(api);
        net_->set_router(router_.get());
        CameraFinder *usb = finder_.get();
        finder_ = net::make_composite_finder(std::move(finder_), *net_);
        if (scene_net_on_) finder_ = net::make_scene_net_finder(std::move(finder_), usb, scene_net_, *net_);
        api = router_.get();
        if (scene_net_on_ && !scene_net_.netcam.empty()) { /* the camera the fake camera plays is the one in use (in memory) */
            Settings st = store_.get();
            st.camera_id = net::scene_net_key(scene_net_, scene_net_.netcam);
            st.camera_name = scene_net_.netcam;
            store_.set_read_only(true);
            store_.set(st);
        }
    }
    finder_->prefer(store_.get().camera_id);
    api_ = api;
    /* 0.4.0 (P2c): the controls each camera keeps (cameras.json next to settings.json); the fake camera reads one only when named */
    {
        const bool no_cfile = cfg_.fake && cfg_.settings_path.empty() && !std::getenv("VHS_SETTINGS") && !std::getenv("VHS_CAMERAS");
        if (!no_cfile) cstore_.load(cameras_path(cfg_.settings_path.empty() ? settings_path() : cfg_.settings_path));
        cstore_.set_read_only(!cfg_.persist);
        if (cfg_.fake && !cfg_.fake_camctl.empty() && fake_) { /* the scenes' saved controls (VHS_FAKE_CAMCTL), kept in memory only */
            SavedControls sv;
            parse_saved_controls(cfg_.fake_camctl, sv);
            cstore_.set_read_only(true);
            cstore_.set(camera_control_keys(fake_->identity(), FakeCamera::kPath), "fake", sv);
        }
    }
    const int ram = ram_mb(cfg_.sys_root);
    ram_mb_ = ram;
    alsa_ = cfg_.alsa;
    if (!alsa_) {
        if (cfg_.fake) alsa_ = std::make_unique<FakeAlsa>(fake_mic_options(cfg_.fake_mic));
        else alsa_ = make_real_alsa();
    }
    PipelineConfig pc;
    pc.api = api;
    pc.finder = finder_.get();
    pc.choose = [this](const std::vector<CamMode> &listed, const CamIdentity &id) { return choose(listed, id); };
    pc.saved_controls = [this](const CameraRef &ref, SavedControls &out) {
        return cstore_.get(camera_control_keys(ref.id, ref.name), out);
    };
    pc.mode = cfg_.mode;
    pc.denom = cfg_.denom;
    pc.fmt = cfg_.fmt;
    pc.box_w = cfg_.box_w;
    pc.box_h = cfg_.box_h;
    pc.fastdct = cfg_.fastdct;
    pc.ui_tid = cfg_.ui_tid;
    pc.log_every = cfg_.log_every;
    pc.buffers = (ram > 0 && ram <= 512) ? 3 : 4; /* brief 5.1 step 4 */
    pipe_ = std::make_unique<Pipeline>(pc);
    std::fprintf(stderr, "[vhs] board: soc %s (class %s), ram %d MB, %d capture buffers, photo default %s; %s%s\n", soc_name(soc_),
                 board_class_name(profile_.cls), ram, pc.buffers, photo_mode_name(default_photo_mode(soc_)),
                 cfg_.fake ? (profile_.hw_h264 ? "fake codecs: h264 encode present" : "fake codecs: none")
                           : codec_caps_text(detect_codec_caps(cfg_.sys_root, cfg_.dev_root)).c_str(),
                 profile_.hw_h264 ? "" : (profile_.cls == BoardClass::Zero2 || profile_.cls == BoardClass::Pi3 || profile_.cls == BoardClass::Pi4)
                                             ? " (no hardware H.264 encoder: x264 in its place)" : "");
    std::fprintf(stderr, "[vhs] folder %s, self-timer %d s, clock %s\n", folder_.c_str(), store_.get().self_timer_s,
                 synced() ? "synchronised" : "not synchronised (names say nodate, no EXIF date)");
    worker_.start();
    if (cfg_.fake) {
        const std::size_t s = folder_.find_last_of('/');
        cache_dir_ = (s == std::string::npos ? folder_ : folder_.substr(0, s)) + "/vhs-cache"; /* never the user's */
    } else {
        cache_dir_ = cache_dir();
    }
    if (cfg_.fake && !cfg_.demo_scenes.empty()) { /* the headless scenes' demo folder (never the user's) */
        const std::string folder = folder_, set = cfg_.demo_scenes;
        const AvLibs *forced = cfg_.av;
        worker_.post([folder, set, forced]() -> std::function<void()> {
            std::string why;
            const AvLibs *av = forced ? forced : real_av_libs(&why);
            const int n = make_demo_scenes(posix_file_ops(), folder, av, set);
            std::fprintf(stderr, "[vhs] demo scenes (%s): %d file(s) in %s\n", set.c_str(), n, folder.c_str());
            return nullptr;
        });
    }
    startup_repair();
    convert_init(); /* 0.5.0: the convert queue: its file is read and the jobs go on by themselves */
    std::stringstream ss(cfg_.fake_script);
    std::string item;
    while (std::getline(ss, item, ',')) {
        const std::size_t at = item.find('@');
        if (at == std::string::npos) continue;
        ScriptStep s{std::strtoll(item.c_str() + at + 1, nullptr, 10), item.substr(0, at), false};
        script_.push_back(s);
    }
}

Controller::~Controller()
{
    screen_exit(); /* 0.7.0: the light back first (the worker stopped, `on` at once if VHS ever asked for `off`) */
    /* 0.8.0: a save still writing is cancelled (its temporaries go); a commit already handed to the scenes worker finishes there */
    if (job_) job_->cancel = true;
    if (job_thread_.joinable()) job_thread_.join();
    copy_.reset(); /* a running copy cancelled (its .part removed), then the drives VHS mounted unmounted */
    mic_close(); /* the Microphone page's input (a capture thread) goes before the sound system and the fake server it reads */
    convert_.reset(); /* 0.5.0: the queue is saved (a running job as running), the worker stops, the unfinished file goes */
    settings_close();
    playback_close();
    stop();
    worker_.stop(); /* a save in progress finishes first */
    bt_feeder_.reset();
    pulse_.reset();
}

bool Controller::synced() const
{
    if (cfg_.clock_synced >= 0) return cfg_.clock_synced != 0;
    return clock_synchronized();
}

void Controller::start()
{
    if (pipe_->running()) return;
    if (!switch_to_.empty()) switch_at_ms_ = mono_ms();
    if (started_ms_ == 0) {
        started_ms_ = mono_ms();
        run_script(started_ms_); /* the steps at 0 ms happen before the camera is first opened */
    }
    pipe_->start();
}

void Controller::stop()
{
    cancel_countdown(); /* brief 13: a countdown ends when the camera is released */
    finish_recording(RecStop::Released); /* hide, close, the review, SIGTERM's teardown: the file is finished first */
    tl_end(TlEnd::Released);             /* 0.6.0: a time-lapse too (foreground only): its movie is made on the scenes worker */
    pipe_->stop();
}

bool Controller::running() const
{
    return pipe_->running();
}

void Controller::set_box(int w, int h)
{
    {
        std::lock_guard<std::mutex> lock(sel_m_);
        box_w_ = w;
        box_h_ = h;
    }
    pipe_->set_box(w, h);
}

Selection Controller::selection() const
{
    std::lock_guard<std::mutex> lock(sel_m_);
    return sel_;
}

ModeReq Controller::choose(const std::vector<CamMode> &listed, const CamIdentity &id)
{
    SelectInput in;
    in.listed = listed;
    in.soc = soc_;
    Selection s;
    {
        std::lock_guard<std::mutex> lock(sel_m_);
        in.have_photo_mode = sel_settings_.have_photo_mode;
        in.photo_mode = sel_settings_.photo_mode;
        in.photo_size = sel_settings_.photo_size;
        in.video_size = sel_settings_.video_size;
        /* 0.1.2: the sizes are per camera; one with no entry takes the best mode (nothing stored), as long as some camera has
         * entries (a file of 0.1.1 and the scenes' VHS_SET keep the one global pair) */
        const std::string key = id.stable_key();
        if (!key.empty() && !sel_settings_.camera_sizes.empty()) {
            const Settings::CameraSizes *c = sel_settings_.sizes_of(key);
            in.photo_size = c ? c->photo : Size();
            in.video_size = c ? c->video : Size();
        }
        in.box_w = box_w_;
        in.box_h = box_h_;
    }
    s = select_modes(in);
    std::fprintf(stderr, "[vhs] %s\n", selection_text(s, soc_).c_str());
    /* P2a: the format decides the Video size stream (the camera mode follows from it) */
    std::string stored_format;
    {
        std::lock_guard<std::mutex> lock(sel_m_);
        stored_format = sel_settings_.format;
    }
    std::vector<std::string> flog;
    /* 0.9.0 (the network camera's board test): a network camera offers and records the sizes it lists, each at its own rate */
    const bool net = !net::net_id_of_key(id.stable_key()).empty();
    const FormatPlan fp = plan_format(listed, stored_format, &flog, net);
    if (s.ok && !s.yuyv_only && fp.mode.valid()) s.video = fp.mode;
    /* 0.6.0 (P3b): Time-lapse mode streams (and shoots) the Format's size as the camera's MJPEG (the pictures are its JPEGs) */
    ModeReq tl;
    if (s.ok && !s.yuyv_only && fp.fmt.valid()) {
        RecFormat f = fp.fmt;
        f.codec = VideoCodec::Mjpeg;
        tl = format_mode(f, EncKind::Copy, listed, net);
        if (tl.fourcc != kMJPG) tl = ModeReq();
    }
    for (const std::string &l : flog) std::fprintf(stderr, "[vhs] format: %s\n", l.c_str());
    std::fprintf(stderr, "[vhs] format: %s (%s%s%s) records from %s%s%s\n", fp.fmt.label().c_str(), enc_kind_name(fp.enc),
                 fp.plan.ffname.empty() ? "" : ", ", fp.plan.ffname.c_str(), fp.mode.valid() ? mode_text(fp.mode).c_str() : "nothing",
                 fp.note.empty() ? "" : "; ", fp.note.c_str());
    std::lock_guard<std::mutex> lock(sel_m_);
    sel_ = s;
    fplan_ = fp;
    cam_sizes_.known = !listed.empty();
    cam_sizes_.net = net;
    cam_sizes_.mjpeg = net ? net_video_sizes(listed) : mjpeg30_sizes(listed);
    cam_sizes_.yuyv.clear();
    for (const CamMode &m : listed)
        if (m.fourcc == kYUYV && m.has_fps(30)) cam_sizes_.yuyv.push_back(Size{m.w, m.h});
    listed_ = listed;
    listed_net_ = net;
    tl_mode_ = tl;
    if (s.ok && tl_preview_.load() && tl.valid()) return tl;
    /* the owner's decision (2026-11-15): Video mode previews the Video size stream, Photo mode the Photo size (Instant)
     * or the Light stream; a camera without an MJPEG Video size keeps the preview */
    if (s.ok && video_preview_.load() && s.video.valid()) return s.video;
    return s.ok ? s.preview : ModeReq();
}

void Controller::run_script(std::int64_t now_ms)
{
    if (!fake_ || started_ms_ == 0) return;
    for (ScriptStep &s : script_) {
        if (s.done || now_ms - started_ms_ < s.at_ms) continue;
        s.done = true;
        std::fprintf(stderr, "[vhs] fake camera: %s\n", s.action.c_str());
        if (s.action == "unplug") fake_->unplug();
        else if (s.action == "replug") fake_->replug();
        else if (s.action == "turn") fake_->set_portrait(!fake_->modes().empty() && !camera_portrait(fake_->modes()));
        else if (s.action == "busy") fake_->set_busy(true);
        else if (s.action == "free") fake_->set_busy(false);
        else if (s.action == "noaccess") fake_->set_no_access(true);
        else if (s.action == "access") fake_->set_no_access(false);
        else if (s.action == "dwc") {
            CamIdentity id = fake_->identity();
            id.hc_driver = "dwc_otg";
            fake_->set_identity(id);
        } else if (s.action.compare(0, 3, "net") == 0 && scene_net_on_) {
            /* 0.9.0 (066 V8): the link of the network camera the fake camera plays (the errno map's events, net_camera.hpp) */
            SceneLink &l = scene_link_;
            if (s.action == "nethold") { /* lost, held: no frames, no error */
                l.link = net::NetLink::Held;
                l.held_since = now_ms;
                fake_->set_stalled(true);
            } else if (s.action == "netback") { /* back within the hold */
                if (l.link == net::NetLink::Held) {
                    l.last_hold_ms = now_ms - l.held_since;
                    ++l.holds;
                }
                l.link = net::NetLink::Streaming;
                fake_->set_stalled(false);
            } else if (s.action == "netweak") { /* the camera skips frames: the network is slower than it */
                l.skipped += 20;
            } else {
                l.any_event = true;
                l.end_reason.clear();
                if (s.action == "netaway") l.last = net::NetEvent::Gone; /* past the hold */
                else if (s.action == "netrestart") l.last = net::NetEvent::Restarted;
                else if (s.action == "netstop") {
                    l.last = net::NetEvent::Ended;
                    l.end_reason = "stop";
                } else if (s.action == "nettoken") {
                    l.last = net::NetEvent::Ended;
                    l.end_reason = "token_changed";
                } else if (s.action == "netrefused") {
                    l.last = net::NetEvent::RefusedLater;
                    fake_->set_no_access(true); /* the next open is refused (401) */
                } else {
                    std::fprintf(stderr, "[vhs] fake camera: %s unknown\n", s.action.c_str());
                    continue;
                }
                l.link = net::NetLink::Gone;
                fake_->set_stalled(false);
                fake_->unplug(); /* ENODEV at the next DQBUF, as NetCamera answers these */
            }
        }
    }
}

Snapshot Controller::step(std::int64_t now_ms)
{
    run_script(now_ms);
    worker_.drain(); /* the scenes worker's completions (photo saved, review list and picture) */
    if (copy_) copy_->step();
    const CaptureStatus cam = pipe_->camera();
    scene_link_step(cam, now_ms);
    if (timer_.active() && timer_.kind() == TimerKind::Video) { /* the video's self-timer */
        if (cam.state != CamState::Streaming && cam.state != CamState::Turned) cancel_countdown();
        else if (timer_.fire(now_ms)) start_recording(now_ms);
    }
    photo_step(now_ms, cam);
    controls_sync(cam);
    exposure_step_loop(now_ms, cam);
    mode_restore_step(cam); /* 0.7.0 */
    Snapshot s;
    s.state = cam.state;
    s.mode = cam.mode;
    s.yuyv = cam.mode.fourcc == kYUYV;
    s.camera = !cam.id.product.empty() ? cam.id.product : cam.card;
    s.detail = cam.detail;
    s.replug_hint = cam.state == CamState::NotBack && bus_needs_replug(cam.bus_driver);
    s.capture_mode = capture_mode_;
    s.gen = cam.gen;
    s.exposure_ok = cam.state == CamState::Streaming && cam.exp_caps.manual;
    s.exposure_stop = exp_meter_.stop();
    s.exposure_seeking = exp_meter_.seeking();

    /* the camera remembered by its stable id (D-15). 0.1.2: a camera opened because the remembered one is not plugged in
     * (two or more present) is not remembered, and the toast says so once; a lone camera is remembered as it is plugged in */
    const bool cam_open = (cam.state == CamState::Streaming || cam.state == CamState::Turned) && pipe_->running();
    s.camera_key = cam.key;
    /* a switch asked for stays pending until that camera opens (the status of the camera that was open stays readable until
     * then, also right after start()); it gives up 10 s after the camera has been running. 0.9.1 (the routerless board test: after
     * a fallback to the USB camera, picking the network camera that was back showed "<name> is not reachable: using <USB>" over
     * its live picture): the old camera's status, its fallback flag included, is never the outcome of a switch; only a streaming
     * session newer than the one at the switch (its gen) is, the camera picked or a fallback from it */
    const bool after_switch = cam.gen != switch_gen_;
    if (!switch_to_.empty() && pipe_->running() &&
        ((after_switch && (cam.key == switch_to_ || cam.fallback)) || mono_ms() - switch_at_ms_ > 10000))
        switch_to_.clear();
    if (cam_open && !cam.key.empty() && after_switch) {
        if (cur_key_ != cam.key && switch_to_.empty()) adopt_camera_sizes(cam.key);
        if (cam.fallback) {
            /* 0.9.1: a switch still pending (this session opened before the last pick reached the camera) is not announced */
            if (switch_to_.empty() && told_wanted_ != cam.wanted) {
                told_wanted_ = cam.wanted;
                const std::string &was = store_.get().camera_name;
                const std::string now = camera_label_of(cam.key);
                /* 0.9.0 (066 7.2): a network camera "is not reachable" */
                notices_.push(Notice{(was.empty() ? std::string("The remembered camera") : was) +
                                         (net::net_id_of_key(cam.wanted).empty() ? " is not plugged in: using " : " is not reachable: using ") +
                                         (now.empty() ? s.camera : now) + ".",
                                     false});
                std::fprintf(stderr, "[vhs] camera: %s is not plugged in, using %s\n", cam.wanted.c_str(), cam.key.c_str());
            }
        } else if (switch_to_.empty() && cam.key != store_.get().camera_id) {
            Settings st = store_.get();
            st.camera_id = cam.key;
            const std::string label = camera_label_of(cam.key);
            st.camera_name = label.empty() ? s.camera : label;
            const int r = store_.set(st);
            if (r < 0) std::fprintf(stderr, "[vhs] settings: could not write %s (%d)\n", store_.path().c_str(), r);
            finder_->prefer(st.camera_id);
        }
    }
    scan_cameras_step(now_ms, cam_open && !rec_ && !timer_.active() && !tl_);
    net_->step(now_ms); /* 0.9.0: the network cameras' checks, searches and pairing */
    net_rows_sync(false);
    s.cameras = static_cast<int>(std::count_if(cams_.begin(), cams_.end(), [](const CameraEntry &e) { return e.usable(); }));
    s.camera_label = cam.key.empty() ? std::string() : camera_label_of(cam.key);
    /* 0.9.0 (066 V8): a network camera in use or being opened (its state is the picture area's message) */
    const NetFacts facts = net_facts_of(cam);
    s.net = facts.net;
    s.net_name = facts.name;
    s.net_key = facts.key;
    s.net_bars = facts.bars;
    s.net_ap = facts.camera_network;
    /* notices */
    if (cam.losses > losses_seen_) {
        losses_seen_ = cam.losses;
        /* 0.9.0 (066 V6, D5): a network scene ended by its camera's absence or restart says so */
        Notice nn = rec_ && !rec_->stopping && cam.losses > rec_->losses ? net_rec_end_notice() : Notice();
        if (!nn.text.empty()) std::fprintf(stderr, "[vhs] recording: %s (%s)\n", nn.id.c_str(), nn.text.c_str());
        /* 0.9.0 (066 V8): a network camera's loss in its own words (END stop, token_changed, a refusal); a plain loss says nothing
         * here (the picture area says Reconnecting, then not reachable): never "Camera unplugged." */
        if (nn.text.empty() && facts.net) nn = net_loss_notice(facts);
        if (!nn.text.empty()) notices_.push(nn);
        else if (!facts.net) notices_.push(Notice{kNoticeUnplugged, false});
    }
    /* a network camera's Busy and refusal are the picture area's messages (066 V8), not the standing toast */
    if (cam.state == CamState::Busy && !facts.net) notices_.set_standing(Notice{kNoticeBusy, false});
    else if (cam.state == CamState::NoAccess && !facts.net) notices_.set_standing(Notice{kNoticeNoAccess, false});
    else notices_.set_standing(Notice());
    if (facts.net && facts.have_link && facts.link == net::NetLink::Streaming && cam.state == CamState::Streaming && facts.stats.fps > 0)
        net_speed_[facts.key] = {facts.stats.fps, facts.stats.mbps};
    /* 0.9.0 (066 V8): Weak Wi-Fi (net_view.hpp) */
    if (facts.net && facts.have_link && facts.link == net::NetLink::Streaming && cam.state == CamState::Streaming) {
        if (cam.gen != weak_gen_) {
            weak_gen_ = cam.gen;
            weak_.reset();
        }
        /* 0.9.1: on the camera network (its STATS rssi is 0, no station signal) the rule still counts, for the journal, but
         * never makes the toast */
        if (weak_.feed(now_ms, facts.stats.skipped, facts.camera_network ? -1 : facts.stats.rssi)) {
            std::fprintf(stderr, "[vhs] network camera %s: %s\n", facts.key.c_str(), net_skip_note(facts).c_str());
            if (!facts.camera_network) notices_.push(Notice{net_weak_text(facts.name), false});
        }
    } else {
        weak_.reset(); /* 0.9.0: not streaming (a reconnect, a hold): the next stream starts with its warm-up again */
    }
    const bool open = cam.state == CamState::Streaming || cam.state == CamState::Turned;
    if (pipe_->has_interval()) {
        const Interval iv = pipe_->last_interval();
        if (iv.index != interval_seen_) {
            interval_seen_ = iv.index;
            if (open && undervolt_.step(iv.under_voltage() || cfg_.force_undervolt, now_ms))
                notices_.push(Notice{kNoticePower, false});
        }
    }
    rec_step(now_ms, cam, s);
    {
        const StreamTiming tm = pipe_->capture().stream_timing();
        s.net_state = net_capture_state(cam.state, facts, tm.gen == cam.gen && tm.first_ms >= 0, rec_ != nullptr);
    }
    tl_step(now_ms, cam, s); /* 0.6.0 */
    play_step();
    edit_sync_step(); /* 0.8.0: a step of the Edit page landed */
    job_poll();       /* 0.8.0: the save's progress and its end */
    convert_pump(false); /* 0.5.0: the queue's toasts, and the scenes list's marks */
    s.notice = notices_.current(now_ms);
    screen_step(now_ms, s); /* 0.7.0: after the notice (a toast brings the screen back) */
    s.countdown = timer_.active() ? std::max(1, timer_.shown(now_ms)) : 0;
    s.countdown_video = timer_.active() && timer_.kind() == TimerKind::Video;
    s.timer_total = timer_.active() ? timer_.total() : 0;
    s.flash = flash_;
    s.photo_busy = photo_ != PhotoStep::Idle;
    s.photos_saved = photos_saved_;
    s.last_photo = last_photo_;
    s.scene_count = scene_count_;
    return s;
}

void Controller::set_capture_mode(CaptureMode m)
{
    capture_mode_ = m;
    video_preview_ = m == CaptureMode::Video;
    tl_preview_ = m == CaptureMode::Timelapse;
}

void Controller::toggle_capture_mode(bool save)
{
    if (timer_.active() || rec_ || timelapse_busy()) return; /* dimmed during the countdown; "Photo now" / "Shot now" while recording */
    /* 0.6.0: Photo, Video, Time-lapse, Photo ... */
    set_capture_mode(capture_mode_ == CaptureMode::Photo ? CaptureMode::Video
                     : capture_mode_ == CaptureMode::Video ? CaptureMode::Timelapse : CaptureMode::Photo);
    mode_check_ = false; /* 0.7.0: the user's own choice */
    pipe_->capture().rechoose(); /* the stream follows the mode (switched in place; the last picture stays meanwhile) */
    std::fprintf(stderr, "[vhs] mode: %s, the %s streams\n",
                 capture_mode_ == CaptureMode::Video ? "Video" : capture_mode_ == CaptureMode::Timelapse ? "Time-lapse" : "Photo",
                 capture_mode_ == CaptureMode::Photo ? "Photo preview" : "Video size");
    if (save) save_capture_mode();
}

void Controller::save_capture_mode()
{
    /* 0.7.0: silently, only when it changed (SettingsStore::set); the fake camera's store is read-only */
    Settings st = store_.get();
    st.capture_mode = capture_mode_ == CaptureMode::Video ? kCaptureModeVideo
                      : capture_mode_ == CaptureMode::Timelapse ? kCaptureModeTimelapse : "";
    const int r = store_.set(st);
    if (r < 0) std::fprintf(stderr, "[vhs] settings: could not write %s (%d)\n", store_.path().c_str(), r);
    std::lock_guard<std::mutex> lock(sel_m_);
    sel_settings_ = store_.get();
}

void Controller::mode_restore_step(const CaptureStatus &cam)
{
    if (!mode_check_) return;
    bool usable = true;
    const char *why = "";
    if (cam.state == CamState::NoCamera || cam.state == CamState::Failed) {
        usable = false;
        why = "no camera";
    } else if (cam.state == CamState::Streaming || cam.state == CamState::Turned) {
        const Selection sel = selection();
        if (capture_mode_ == CaptureMode::Video)
            usable = cfg_.mode.valid() ? cam.mode.fourcc == kMJPG : (sel.ok && !sel.yuyv_only && format_plan().mode.valid());
        else
            usable = sel.ok && !sel.yuyv_only && tl_mode().valid();
        why = "the camera cannot record in it";
    } else {
        return; /* still searching, busy, no access: wait for an answer */
    }
    mode_check_ = false;
    if (usable) return;
    std::fprintf(stderr, "[vhs] mode: %s as last used, but %s: Photo (the settings file keeps it)\n",
                 capture_mode_ == CaptureMode::Video ? "Video" : "Time-lapse", why);
    set_capture_mode(CaptureMode::Photo);
    pipe_->capture().rechoose();
}

/* ------------------------------------------------------------------------------------------------ the photo */

bool Controller::photo_needs_switch(const Selection &s) const
{
    /* Light: the preview streams the Light mode; a photo switches to the Photo size (brief 4.1 rule 3). An explicit
     * --mode (bench, tests) takes the frame it streams. */
    return s.ok && !s.yuyv_only && s.mode == PhotoMode::Light && !s.light_is_instant && !cfg_.mode.valid();
}

void Controller::release_hold()
{
    if (!held_) return;
    held_ = false;
    pipe_->capture().release_hold();
}

void Controller::shutter(std::int64_t now_ms)
{
    if (tl_ || (capture_mode_ == CaptureMode::Timelapse && !rec_)) { /* 0.6.0: the red button starts and stops a run */
        if (tl_) timelapse_stop();
        else timelapse_start(now_ms);
        return;
    }
    if (rec_ || capture_mode_ == CaptureMode::Video) { /* the red button: start or stop a scene (brief 6.8, 12.3) */
        record(now_ms);
        return;
    }
    if (photo_ != PhotoStep::Idle) return;
    const CaptureStatus cam = pipe_->camera();
    if (cam.state != CamState::Streaming) return;
    if (cam.mode.fourcc != kMJPG) {
        notices_.push(Notice{kNoticeNoMjpegPhoto, false}); /* section 20: YUYV photos are refused */
        return;
    }
    const int secs = store_.get().self_timer_s;
    if (secs > 0) {
        timer_.start(secs, now_ms, TimerKind::Photo);
        photo_ = PhotoStep::Countdown;
        const Selection s = selection();
        if (photo_needs_switch(s)) { /* the stream switches now, so zero acts at once (brief 6.7) */
            pipe_->capture().hold_mode(s.photo);
            held_ = true;
        }
        std::fprintf(stderr, "[vhs] self-timer: %d s%s\n", secs, held_ ? ", the Photo size streams meanwhile" : "");
        return;
    }
    fire(now_ms);
}

bool Controller::cancel_countdown()
{
    if (!timer_.active()) return false;
    timer_.cancel();
    release_hold();
    photo_ = PhotoStep::Idle;
    std::fprintf(stderr, "[vhs] self-timer: cancelled, nothing taken\n");
    return true;
}

void Controller::fire(std::int64_t now_ms)
{
    const Selection s = selection();
    ModeReq expect; /* Instant: the next good frame of whatever streams */
    if (!rec_ && photo_needs_switch(s)) { /* during a recording: the recording's current frame (brief 7 step 1) */
        expect = s.photo;
        photo_want_ = s.photo;
        if (!held_) {
            pipe_->capture().hold_mode(s.photo);
            held_ = true;
        }
    }
    if (!expect.valid()) photo_want_ = ModeReq();
    pipe_->capture().request_photo(expect, ++photo_id_);
    photo_ = PhotoStep::Waiting;
    photo_t0_ms_ = now_ms;
}

void Controller::photo_step(std::int64_t now_ms, const CaptureStatus &cam)
{
    if (photo_ == PhotoStep::Countdown) {
        if (cam.state != CamState::Streaming && cam.state != CamState::Turned) {
            cancel_countdown(); /* the camera went away: nothing is taken */
        } else if (timer_.fire(now_ms)) {
            fire(now_ms);
        }
        return;
    }
    if (photo_ != PhotoStep::Waiting) return;
    PhotoShot shot;
    if (!pipe_->capture().take_photo(shot)) {
        if (now_ms - photo_t0_ms_ > 8000) { /* the camera never delivered one */
            pipe_->capture().cancel_photo();
            release_hold();
            photo_ = PhotoStep::Idle;
            notices_.push(Notice{std::string(kNoticePhotoFailed) + "the camera sent no frame.", false});
        }
        return;
    }
    release_hold();
    if (!shot.ok || shot.id != photo_id_) {
        photo_ = PhotoStep::Idle;
        notices_.push(Notice{std::string(kNoticePhotoFailed) + (shot.error.empty() ? "no frame." : shot.error + "."), false});
        return;
    }
    ++flash_; /* one flash: the photo is taken (brief 6.7, 12.4 item 2) */
    photo_ = PhotoStep::Saving;
    std::string focus_note;
    if (cam.exp_caps.autofocus)
        focus_note = shot.focus_capped ? ", focus still moving after the wait"
                                       : ", focus settled" + (shot.focus_wait_ms > 0 ? " after " + std::to_string(shot.focus_wait_ms) + " ms" : std::string());
    std::fprintf(stderr, "[vhs] photo: %s frame %u taken %lld ms after the press%s\n", mode_text(shot.mode).c_str(),
                 shot.seq, static_cast<long long>(now_ms - photo_t0_ms_), focus_note.c_str());
    if (photo_want_.valid() && (shot.mode.w != photo_want_.w || shot.mode.h != photo_want_.h)) {
        /* the camera refused the Photo size (USB bandwidth, memory): the capture thread fell back to a smaller one */
        notices_.push(Notice{size_text(Size{photo_want_.w, photo_want_.h}) + " not available now: photo taken at " +
                                 size_text(Size{shot.mode.w, shot.mode.h}) + ".",
                             false});
        std::fprintf(stderr, "[vhs] photo: %s was refused, taken at %s\n", mode_text(photo_want_).c_str(),
                     mode_text(shot.mode).c_str());
    }
    photo_want_ = ModeReq();
    ExifFields f;
    f.make = cam.id.manufacturer;
    /* 0.9.0: a network camera's model is its board and sensor ("XIAO ESP32S3 Sense OV3660"), not the name it was given */
    f.model = !cam.id.model.empty() ? cam.id.model : !cam.id.product.empty() ? cam.id.product : cam.card;
    f.software = kSoftware;
    const std::string folder = folder_;
    const bool sync = synced();
    const bool utc = cfg_.utc;
    auto data = std::make_shared<std::vector<std::uint8_t>>(std::move(shot.data));
    const std::int64_t wall = static_cast<std::int64_t>(std::time(nullptr));
    worker_.post([this, folder, f, sync, utc, data, wall]() -> std::function<void()> {
        const PhotoSave r = save_photo(posix_file_ops(), folder, data->data(), data->size(), f, wall, sync, utc);
        if (r.ok)
            std::fprintf(stderr, "[vhs] photo: saved %s (%zu bytes%s)\n", r.path.c_str(), r.bytes,
                         r.facts.dht_inserted ? ", Annex K tables added" : "");
        else std::fprintf(stderr, "[vhs] photo: not saved: %s\n", r.error.c_str());
        return [this, r] {
            photo_ = PhotoStep::Idle;
            if (r.ok) {
                ++photos_saved_;
                last_photo_ = r.name;
                recount();
            } else {
                notices_.push(Notice{std::string(kNoticePhotoFailed) + r.error + ".", false});
            }
        };
    });
}

/* ------------------------------------------------------------------------------------------------ exposure */

void Controller::exposure_apply(const ExposureMeter::Action &a)
{
    if (a.kind == ExposureMeter::Kind::None) return;
    const CaptureStatus cam = pipe_->camera();
    if (a.kind == ExposureMeter::Kind::Auto) {
        pipe_->capture().set_exposure(false, 0);
        exp_wait_ = false;
        std::fprintf(stderr, "[vhs] exposure: Auto\n");
        return;
    }
    pipe_->capture().set_exposure(true, a.value, a.gain, a.photo);
    exp_wait_ = true;
    exp_wait_n_ = cam.exp_apply_n;
    if (!exp_t0_ms_) exp_t0_ms_ = mono_ms();
}

void Controller::exposure_set(int stop, bool persist)
{
    if (rec_ || timer_.active()) return;
    const CaptureStatus cam = pipe_->camera();
    if (cam.state != CamState::Streaming || !cam.exp_caps.manual) return;
    stop = clamp_stop(stop);
    if (stop == exp_meter_.stop()) return;
    const LumaSample ls = pipe_->luma();
    const double l0 = (ls.valid && ls.gen == cam.gen) ? ls.luma : 0; /* the live picture's luma as the user leaves Auto */
    exp_t0_ms_ = 0;
    const ExposureMeter::Action a = exp_meter_.select(stop, l0);
    std::fprintf(stderr, "[vhs] exposure: %s (base luma %.1f, target %.1f)%s, preview shutter cap %d\n", stop_text(stop).c_str(),
                 exp_meter_.base(), exp_meter_.target(),
                 a.kind == ExposureMeter::Kind::Manual ? (", first try " + std::to_string(a.value)).c_str() : "", exp_meter_.preview_cap());
    exposure_apply(a);
    if (persist) controls_note_exposure(); /* the restore at open writes nothing: the file already says it */
    else if (CamCtl *c = ctl_live()) c->model.exposure_changed(exp_meter_.stop());
}

void Controller::exposure_step(int delta)
{
    exposure_set(exp_meter_.stop() + delta);
}

void Controller::exposure_step_loop(std::int64_t now_ms, const CaptureStatus &cam)
{
    (void)now_ms;
    if (cam.state != CamState::Streaming && cam.state != CamState::Turned) return;
    const std::string ident = cam.key.empty() ? cam.device : cam.key;
    if (ident != exp_ident_) { /* another camera: Auto (the capture thread dropped the request when it opened) */
        exp_ident_ = ident;
        exp_meter_.configure(cam.exp_caps);
        exp_wait_ = false;
        exp_t0_ms_ = 0;
        exp_failed_seen_ = cam.exp_failed;
        pipe_->capture().set_exposure(false, 0);
        /* 0.4.0 (P2c): the stop saved for this camera comes back (once the picture has a luma to measure from) */
        exp_restore_ = 0;
        SavedControls sv;
        if (cam.exp_caps.manual && cstore_.get(camera_control_keys(cam.id, cam.by_id_name), sv) && sv.exposure) exp_restore_ = *sv.exposure;
        return;
    }
    if (exp_restore_ != 0) {
        const LumaSample rl = pipe_->luma();
        if (!cam.exp_caps.manual) exp_restore_ = 0;
        else if (rl.valid && rl.gen == cam.gen) {
            const int stop = exp_restore_;
            exp_restore_ = 0;
            exposure_set(stop, false);
        }
    }
    if (cam.exp_failed > exp_failed_seen_) { /* a write failed: back to Auto, once */
        exp_failed_seen_ = cam.exp_failed;
        if (exp_meter_.stop() != 0) {
            exp_meter_.configure(cam.exp_caps);
            exp_wait_ = false;
            pipe_->capture().set_exposure(false, 0);
            notices_.push(Notice{"The camera did not take that exposure.", false});
        }
        return;
    }
    if (!exp_meter_.seeking() || !exp_wait_) return;
    if (exp_t0_ms_ && mono_ms() - exp_t0_ms_ > 10000) { /* no end to it: what is written stays */
        exp_meter_.stop_seeking();
        exp_wait_ = false;
        exp_t0_ms_ = 0;
        std::fprintf(stderr, "[vhs] exposure: gave up after 10 s at %d\n", exp_meter_.value());
        return;
    }
    if (cam.exp_apply_n <= exp_wait_n_ || cam.exp_value != exp_meter_.value()) return; /* not written yet */
    const LumaSample ls = pipe_->luma();
    if (!ls.valid || ls.n == exp_last_n_ || ls.gen != cam.exp_apply_gen ||
        ls.seq < cam.exp_apply_seq + static_cast<std::uint32_t>(kExposureSettleFrames))
        return; /* a picture from before the write took effect */
    exp_last_n_ = ls.n;
    const ExposureMeter::Action a = exp_meter_.sample(ls.luma);
    std::fprintf(stderr, "[vhs] exposure: luma %.1f of %.1f at %d gain %d%s; photo shutter %d%s\n", ls.luma, exp_meter_.target(),
                 cam.exp_value, exp_meter_.gain(),
                 a.kind == ExposureMeter::Kind::Manual && exp_meter_.seeking() ? (" -> " + std::to_string(a.value) + " gain " + std::to_string(a.gain)).c_str()
                 : exp_meter_.at_limit()               ? ", at the end of the shutter cap and the gain: the preview is dimmer than the photo will be"
                                                       : ", done",
                 a.kind == ExposureMeter::Kind::Manual ? a.photo : exp_meter_.photo_value(), "");
    if (!exp_meter_.seeking()) { /* done: the photo's shutter may still be new */
        exp_wait_ = false;
        exp_t0_ms_ = 0;
        if (a.kind == ExposureMeter::Kind::Manual) pipe_->capture().set_exposure(true, a.value, a.gain, a.photo);
        return;
    }
    exposure_apply(a);
}

/* ------------------------------------------------------------------------------------------------ recording */

ModeReq Controller::video_mode(const CaptureStatus &cam) const
{
    if (cfg_.mode.valid()) return cam.mode; /* an explicit --mode: what streams */
    const FormatPlan fp = format_plan();
    return fp.mode.valid() ? fp.mode : cam.mode;
}

/* ------------------------------------------------------------------------------------------------ the formats (0.2.0) */

CameraSizes Controller::camera_sizes_now() const
{
    std::lock_guard<std::mutex> lock(sel_m_);
    return cam_sizes_;
}

Controller::FormatPlan Controller::plan_format(const std::vector<CamMode> &listed, const std::string &stored,
                                               std::vector<std::string> *log, bool net) const
{
    FormatPlan p;
    CameraSizes cam;
    cam.known = !listed.empty();
    cam.net = net;
    cam.mjpeg = net ? net_video_sizes(listed) : mjpeg30_sizes(listed);
    for (const CamMode &m : listed)
        if (m.fourcc == kYUYV && m.has_fps(30)) cam.yuyv.push_back(Size{m.w, m.h});
    RecFormat cur;
    const bool have = parse_format_id(stored, cur);
    const std::vector<FormatRow> rows = vhs::format_rows(profile_, cam, have ? &cur : nullptr, log);
    p.fmt = effective_format(stored, rows, profile_, &p.note);
    const FormatCandidate *c = pick_candidate(profile_, p.fmt);
    p.enc = c ? c->enc : EncKind::Copy;
    p.plan = encoder_plan(profile_, p.fmt);
    p.mode = format_mode(p.fmt, p.enc, listed, net);
    p.known = cam.known;
    return p;
}

Controller::FormatPlan Controller::format_plan() const
{
    FormatPlan p;
    std::vector<CamMode> listed;
    bool net = false;
    {
        std::lock_guard<std::mutex> lock(sel_m_);
        p = fplan_;
        listed = listed_;
        net = listed_net_;
    }
    if (!p.fmt.valid()) { /* no camera opened yet: what the stored format says */
        const Settings &s = store_.get();
        RecFormat cur;
        p.fmt = parse_format_id(s.format, cur) ? cur : board_default(profile_);
    }
    if (copy_override_) { /* a switch from H.264: this scene is the camera's MJPEG, copied, at the same size */
        p.fmt.codec = VideoCodec::Mjpeg;
        p.enc = EncKind::Copy;
        p.plan = EncoderPlan();
        p.mode = format_mode(p.fmt, EncKind::Copy, listed, net);
    }
    return p;
}

std::vector<FormatRow> Controller::format_rows() const
{
    const Settings &s = store_.get();
    const CameraSizes cam = camera_sizes_now();
    RecFormat cur;
    const bool have = parse_format_id(s.format, cur);
    const std::vector<FormatRow> first = vhs::format_rows(profile_, cam, have ? &cur : nullptr);
    const RecFormat eff = effective_format(s.format, first, profile_);
    std::vector<std::string> log;
    return vhs::format_rows(profile_, cam, &eff, &log);
}

RecFormat Controller::format_in_force() const
{
    const Settings &s = store_.get();
    RecFormat cur;
    const bool have = parse_format_id(s.format, cur);
    return effective_format(s.format, vhs::format_rows(profile_, camera_sizes_now(), have ? &cur : nullptr), profile_);
}

bool Controller::set_format(const std::string &id)
{
    RecFormat f;
    if (!parse_format_id(id, f)) return false;
    bool ok = false;
    for (const FormatRow &r : format_rows())
        if (r.fmt == f && r.selectable) ok = true;
    if (!ok) return false; /* not offered, or Too slow: never selectable for recording */
    Settings s = store_.get();
    s.format = f.id();
    s.format_hint = "done"; /* picking a format also takes the hint away */
    settings_apply(s);
    std::fprintf(stderr, "[vhs] format: chosen %s\n", f.label().c_str());
    return true;
}

bool Controller::format_hint_shown() const
{
    return hint_row_shown(store_.get().format_hint, format_rows());
}

void Controller::format_hint_seen()
{
    if (store_.get().format_hint == "done") return;
    Settings s = store_.get();
    s.format_hint = "done"; /* opening the Format page is enough: no separate dismiss */
    settings_apply(s);
}

void Controller::behind_cancel(std::int64_t now_ms)
{
    behind_.cancelled(now_ms);
    behind_open_ = false;
    std::fprintf(stderr, "[vhs] recording: falling behind: Cancel, the scene goes on in %s\n", rec_ ? rec_->label.c_str() : "its format");
}

void Controller::behind_switch(std::int64_t now_ms)
{
    behind_open_ = false;
    switch_to_copy(now_ms, true);
}

void Controller::switch_to_copy(std::int64_t now_ms, bool notify)
{
    if (!rec_ || rec_->stopping || !rec_->h264) return;
    std::fprintf(stderr, "[vhs] recording: falling behind: Switch, %s finished and a new scene in MJPEG copy\n", rec_->label.c_str());
    copy_override_ = true;
    keep_hold_ = true; /* the stream stays held: a release and a new hold in a row race the capture thread's mode change */
    stop_recording(RecStop::Switched, true); /* the file is finished; rec_ is gone */
    keep_hold_ = false;
    held_ = false; /* start_recording asks for its own mode (the same, or the MJPEG one of a YUYV scene) */
    start_recording(now_ms);
    copy_override_ = false;                  /* the next scene is the format's again */
    if (rec_ && notify) notices_.push(Notice{kNoticeFellBehind, false, kNoticeFellBehindMs});
}

std::uint64_t Controller::free_bytes(const std::string &folder) const
{
    if (cfg_.fake && cfg_.fake_free_mb >= 0) return static_cast<std::uint64_t>(cfg_.fake_free_mb) << 20;
    std::uint64_t b = 0;
    if (posix_file_ops().free_space(folder, b) != 0) return UINT64_MAX; /* unknown: not refused */
    return b;
}

void Controller::record(std::int64_t now_ms)
{
    if (tl_) { /* 0.6.0: R stops a time-lapse (it asks nothing) */
        timelapse_stop();
        return;
    }
    if (tl_saving_) return;
    if (rec_) {
        if (!rec_->stopping) stop_recording(RecStop::User, false); /* it asks nothing (canvas) */
        return;
    }
    if (timer_.active() || photo_ != PhotoStep::Idle) return;
    const CaptureStatus cam = pipe_->camera();
    if (cam.state != CamState::Streaming) return;
    {
        /* a camera that sends MJPEG, and a format to record in it (0.2.0: the Video size stream may be YUYV for the hardware
         * H.264 640x480; a camera with no MJPEG gives a live view only, section 20) */
        const Selection sel = selection();
        if (!cfg_.mode.valid() && (!sel.ok || sel.yuyv_only || !format_plan().mode.valid())) {
            notices_.push(Notice{kNoticeNoMjpegVideo, false});
            return;
        }
        if (cfg_.mode.valid() && cam.mode.fourcc != kMJPG) {
            notices_.push(Notice{kNoticeNoMjpegVideo, false});
            return;
        }
    }
    const int secs = store_.get().self_timer_s;
    if (secs > 0) {
        /* the Video size streams from the countdown's start, so zero acts at once (brief 6.7) */
        timer_.start(secs, now_ms, TimerKind::Video);
        const ModeReq m = video_mode(cam);
        pipe_->capture().hold_mode(m);
        held_ = true;
        std::fprintf(stderr, "[vhs] self-timer: %d s, then a video (%s streams meanwhile)\n", secs, mode_text(m).c_str());
        return;
    }
    start_recording(now_ms);
}

void Controller::photo_now(std::int64_t now_ms)
{
    if (!rec_ || rec_->stopping || photo_ != PhotoStep::Idle) return;
    if (!rec_->rec->status().started) return; /* dimmed while the scene starts */
    if (!rec_->photo_ok) return;              /* a YUYV scene has no JPEG to keep: dimmed */
    fire(now_ms);
}

void Controller::start_recording(std::int64_t now_ms)
{
    const CaptureStatus cam = pipe_->camera();
    auto refuse = [this](const Notice &n) {
        release_hold(); /* the countdown's hold */
        if (!n.text.empty()) notices_.push(n);
    };
    if (cam.state != CamState::Streaming) return refuse(Notice());
    FormatPlan fp = format_plan();
    if (cfg_.mode.valid()) { /* an explicit --mode: the camera's MJPEG as it streams, copied */
        fp.fmt.codec = VideoCodec::Mjpeg;
        fp.enc = EncKind::Copy;
        fp.plan = EncoderPlan();
        fp.mode = cam.mode;
    }
    if (!fp.mode.valid() || (fp.mode.fourcc != kMJPG && fp.mode.fourcc != kYUYV) ||
        (fp.fmt.codec == VideoCodec::Mjpeg && fp.mode.fourcc != kMJPG))
        return refuse(Notice{kNoticeNoMjpegVideo, false});
    std::string why;
    const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
    if (!av) {
        std::fprintf(stderr, "[vhs] recording: no FFmpeg: %s\n", why.c_str());
        return refuse(Notice{kNoticeNoFfmpeg, false});
    }
    const Settings st = store_.get();
    const std::uint64_t min_free = static_cast<std::uint64_t>(st.min_free_mb) << 20;
    if (ensure_folder(posix_file_ops(), folder_) != 0) {
        std::fprintf(stderr, "[vhs] recording: the folder %s cannot be made\n", folder_.c_str());
        return refuse(Notice{std::string(kNoticeRecFailed) + "the folder cannot be written.", false});
    }
    const std::uint64_t free_b = free_bytes(folder_);
    if (DiskGuard::refuse_at_rec(free_b, min_free)) { /* brief 6.4: refused under the floor, the same red toast */
        std::fprintf(stderr, "[vhs] recording: refused, %llu MB free (the floor is %d MB)\n",
                     static_cast<unsigned long long>(free_b >> 20), st.min_free_mb);
        return refuse(Notice{kNoticeDiskFull, true});
    }
    auto rs = std::make_unique<RecSession>();
    rs->mode = fp.mode;
    rs->fmt = fp.fmt;
    rs->h264 = fp.fmt.codec == VideoCodec::H264;
    rs->photo_ok = rs->mode.fourcc == kMJPG;
    rs->label = std::string(video_codec_name(fp.fmt.codec)) + " " + size_word(Size{rs->mode.w, rs->mode.h});
    if (!held_) pipe_->capture().hold_mode(rs->mode); /* the countdown's hold is taken over */
    held_ = false;
    rs->held = true;

    /* the camera microphone (brief 5.4): matched by USB ancestry, hw: only; opened while the stream switches */
    const std::int64_t mic_t0 = mono_ms();
    OpenResult mic;
    BtOpenResult btmic;
    bool have_mic = false;
    std::uint32_t a_rate = 0;
    unsigned a_ch = 0;
    /* 0.1.2: Settings > Sound input. The Default is 0.1.1's rule (the camera's own card; else, new, the first capture card); a stored
     * card that is there must open (a failure is shown and nothing is recorded); No sound opens nothing. 0.4.0: a Bluetooth headset
     * ("bt:AA:BB:..") is opened through the sound server at its call rate */
    const MicCard mc = camera_mic_card(cam);
    if (!bt_mac_of_id(st.sound_input).empty()) bt_list_ = bt_scan(); /* the headset's source as the server lists it now */
    const NetMic nm = net_mic_of(cam); /* 0.9.0: a network camera's microphone (its /av) */
    const SoundPlan plan = plan_sound_input(*alsa_, st.sound_input, mc, &bt_list_, &nm);
    rs->sound_name = plan.name.empty() ? plan.label : plan.name;
    if (!plan.note.empty()) notices_.push(Notice{plan.note, false});
    net::NetAudioQueue *netq = nullptr;
    if (net::NetCamera *nc = net_camera_of(cam)) { /* 0.9.0 (066 V6): a scene from a network camera (its hold: below) */
        rs->net_cam = nc;
        rs->net = true;
        rs->net_name = nm.name;
    } else if (scene_net_on_) { /* 0.9.0 (066 V8): the scenes' network camera (the fake camera under its identity) */
        const NetFacts f = net_facts_of(cam);
        if (f.net && f.have_link) {
            rs->net = true;
            rs->net_name = f.name;
            rs->net_holds = f.holds;
        }
    }
    if (plan.chose_none) {
        std::fprintf(stderr, "[vhs] recording: sound input is No sound (chosen): video only\n");
    } else if (plan.source == SoundSource::Network) {
        if (rs->net_cam) {
            have_mic = true;
            a_rate = static_cast<std::uint32_t>(plan.net.rate);
            a_ch = 1;
            netq = &rs->net_cam->audio();
            rs->mic = plan.net.name + " microphone over the network " + std::to_string(a_rate) + " Hz 1 ch (" + plan.net.path + ")";
        } else {
            std::fprintf(stderr, "[vhs] recording: the network camera's microphone is not there: video only\n");
            notices_.push(Notice{kNoticeMicFailed, false});
        }
    } else if (plan.source == SoundSource::None) {
        std::fprintf(stderr, "[vhs] recording: no sound card: video only\n");
        notices_.push(Notice{kNoticeNoMic, false});
    } else if (plan.source == SoundSource::Bluetooth) {
        PulseApi *pa = pulse_api();
        if (pa && plan.bt.usable) btmic = open_bt_input(*pa, plan.bt);
        else btmic.why = plan.bt.usable ? "the sound server is not running" : plan.bt.reason;
        if (btmic.ok) {
            have_mic = true;
            rs->other_sound = true;
            a_rate = btmic.rate;
            a_ch = btmic.channels;
            rs->mic = plan.bt.id + " via the sound server " + std::to_string(a_rate) + " Hz " + std::to_string(a_ch) + " ch (" + btmic.device + ")";
        } else { /* the user chose this headset: say why it does not work, record nothing */
            std::fprintf(stderr, "[vhs] recording: the headset %s: %s: not recording\n", plan.bt.id.c_str(), btmic.why.c_str());
            pipe_->capture().release_hold();
            std::string why = btmic.why;
            if (!why.empty() && why.back() == '.') why.pop_back();
            notices_.push(Notice{"Sound input " + plan.name + " failed: " + (why.empty() ? std::string("it cannot be opened") : why) + ".", false});
            return;
        }
    } else {
        if (plan.source == SoundSource::Card || plan.source == SoundSource::CameraMic) { /* the card's own level, only where the user set one */
            MicLevel lv(*alsa_, mixer_device(plan.card));
            if (const Settings::MicLevel *ml = level_key(plan.card).empty() ? nullptr : st.level_of(level_key(plan.card)))
                if (lv.discover()) lv.set_percent(ml->percent);
        }
        mic = open_sound(*alsa_, plan);
        if (mic.ok() && mic.format.bits == 16) {
            have_mic = true;
            a_rate = mic.format.rate;
            a_ch = mic.format.channels;
            rs->other_sound = plan.source == SoundSource::Card;
            rs->mic = plan.card.id + (mic.via_server ? " via the sound server " : " ") + std::to_string(mic.format.rate) + " Hz " +
                      std::to_string(mic.format.channels) + " ch (" + mic.device + ")";
        } else {
            const bool camera_mic = plan.source == SoundSource::CameraMic;
            std::fprintf(stderr, "[vhs] recording: the %s %s: %s%s\n", camera_mic ? "camera microphone" : "sound input",
                         pcm_device(plan.card).c_str(), mic.ok() ? "not 16-bit" : mic.message.c_str(),
                         plan.chose_card ? ": not recording" : ": video only");
            if (plan.chose_card) { /* the user chose this card: say why it does not work, record nothing */
                pipe_->capture().release_hold();
                notices_.push(Notice{sound_failure_text(plan, mic), false});
                return;
            }
            notices_.push(Notice{mic.status == OpenStatus::Busy ? (camera_mic ? kNoticeMicBusy : kNoticeInputBusy)
                                                          : (camera_mic ? kNoticeMicFailed : kNoticeInputFailed),
                                  false});
            mic = OpenResult();
        }
    }

    rs->mic_ms = static_cast<int>(mono_ms() - mic_t0);
    RecorderConfig rc;
    rc.av = av;
    rc.ops = &posix_file_ops();
    rc.folder = folder_;
    rc.prefix = st.prefix;
    rc.when = when_text(static_cast<std::int64_t>(std::time(nullptr)), synced(), cfg_.utc);
    rc.video.codec = fp.fmt.codec; /* MJPEG: the camera's frames copied into MKV; H.264: through the encoder into a fragmented MP4 */
    rc.enc = fp.plan;
    rc.src = rs->mode.fourcc == kYUYV ? FrameSrc::Yuyv : FrameSrc::Mjpeg;
    rc.video.w = rs->mode.w;
    rc.video.h = rs->mode.h;
    rc.video.fps = rs->mode.fps;
    if (have_mic) {
        rc.audio_rate = static_cast<int>(a_rate);
        rc.audio_channels = static_cast<int>(a_ch);
    }
    rc.split_bytes = st.split ? static_cast<std::uint64_t>(st.split_mib) << 20 : 0;
    rc.min_free_bytes = min_free;
    rc.ring_seconds = (ram_mb_ > 0 && ram_mb_ <= 512) ? 2 : 4; /* brief 6.1 */
    if (cfg_.fake && cfg_.fake_free_mb >= 0) {
        const std::uint64_t fb = static_cast<std::uint64_t>(cfg_.fake_free_mb) << 20;
        rc.free_space = [fb] { return fb; };
    }
    rc.started_unix = static_cast<std::int64_t>(std::time(nullptr));
    rc.hold_gaps = rs->net; /* 0.9.0: the camera's hold does not count in the time left */
    rs->rec = std::make_unique<Recorder>(rc);
    rs->rec->start();
    if (have_mic) {
        rs->level.reset(rc.audio_rate, rc.audio_channels);
        AudioFormat af;
        af.rate = a_rate;
        af.channels = static_cast<std::uint16_t>(a_ch);
        af.bits = 16;
        rs->proc = std::make_unique<ProcessingSink>(af, rs->rec.get()); /* 0.4.0: gain, low cut, limiter and mute before the encoder */
        apply_mic_settings(*rs->proc, rs->level, st);
        RecSession *p = rs.get();
        CaptureOptions co;
        co.on_period = [p](const void *f, size_t n, const AudioFormat &) { p->level.feed(static_cast<const std::int16_t *>(f), n); };
        co.on_gap = [p](std::uint64_t lost) { p->rec->audio_gap(lost); };
        co.on_clock = [p](std::int64_t ns, std::uint64_t pos) { p->rec->audio_clock(ns, pos); };
        bool started = false;
        if (netq) { /* 0.9.0: the samples come with the pictures; the clock pairs from the same ClockMap */
            rs->net_audio = std::make_unique<NetAudioCapture>(*netq, *rs->proc, co, static_cast<int>(a_rate));
            started = rs->net_audio->start();
        } else if (btmic.ok) {
            rs->bt_audio = std::make_unique<BtInputCapture>(std::move(btmic.cap), *rs->proc, co);
            started = rs->bt_audio->start();
        } else {
            rs->audio = std::make_unique<AudioCapture>(std::move(mic), *rs->proc, co);
            started = rs->audio->start();
        }
        if (!started) {
            std::fprintf(stderr, "[vhs] recording: the microphone did not start: video only\n");
            rs->reset_audio();
            rs->rec->audio_end();
            rs->audio_ended = true;
            notices_.push(Notice{kNoticeMicFailed, false});
        }
    }
    if (rs->net_cam) { /* 0.9.0 (066 V6, D5): lost while the scene records, the camera is held 10 s (given back at its end) */
        rs->net_hold_before = rs->net_cam->hold_ms();
        rs->net_cam->set_hold_ms(cfg_.net_rec_hold_ms);
        rs->net_holds = rs->net_cam->status().holds;
    }
    rs->losses = cam.losses;
    rs->gen = cam.gen;
    rs->from = cam.mode;
    rs->pressed_ms = now_ms;
    const std::string split = rc.split_bytes ? std::to_string(st.split_mib) + " MiB" : std::string("off");
    std::fprintf(stderr, "[vhs] recording: REC %s from %s%s%s, %s, folder %s, split %s, floor %d MB, ring %d s\n", rs->label.c_str(),
                 mode_text(rs->mode).c_str(), fp.plan.ffname.empty() ? "" : ", encoder ", fp.plan.ffname.c_str(),
                 rs->mic.empty() ? "no sound" : ("sound " + rs->mic).c_str(), folder_.c_str(), split.c_str(), st.min_free_mb,
                 rc.ring_seconds);
    behind_.reset(); /* a new scene: the watchdog starts again */
    behind_open_ = false;
    behind_forced_ = false;
    pipe_->capture().set_tap(rs.get(), rs->mode); /* frames after the warm-up of the Video size */
    rec_ = std::move(rs);
    if (convert_) convert_->set_recording(true); /* 0.5.0: the queue pauses at once; it goes on 10 s after the scene ends */
    send_dim(true); /* brief 10: the screen stays on while recording or playing */
}

void Controller::stop_recording(RecStop why, bool wait)
{
    if (!rec_) return;
    if (!rec_->stopping) {
        rec_->stopping = true;
        pipe_->capture().clear_tap(); /* no frame after this */
        rec_->audio_ended = true;     /* our stop, not a lost microphone: nothing to log about it */
        rec_->stop_audio();
        rec_->rec->request_stop(why);
        std::fprintf(stderr, "[vhs] recording: stop (%s)\n", rec_stop_name(why));
    }
    if (wait) end_recording();
}

void Controller::end_recording()
{
    if (!rec_) return;
    rec_->rec->join();
    const RecorderStatus st = rec_->rec->status();
    CaptureStats as = rec_->audio_stats();
    if (rec_->net_audio) {
        const NetCaptureCounters nc = rec_->net_audio->counters();
        std::fprintf(stderr, "[vhs] recording: network sound: %llu chunks, %llu gap(s) of %llu samples filled with silence, %llu track(s), "
                             "%llu dropped by the queue\n",
                     static_cast<unsigned long long>(nc.chunks), static_cast<unsigned long long>(nc.gaps),
                     static_cast<unsigned long long>(nc.gap_samples), static_cast<unsigned long long>(nc.tracks),
                     static_cast<unsigned long long>(nc.queue_dropped));
    }
    /* 0.9.0 (the board test, B140a): a network camera's sound counts its gaps (filled with silence) where a sound card counts
     * overruns (net_capture.hpp): the line below says which */
    const bool net_sound = rec_->net_audio != nullptr;
    rec_->reset_audio();
    if (rec_->net_cam && rec_->net_hold_before >= 0) rec_->net_cam->set_hold_ms(rec_->net_hold_before); /* 0.9.0: 3 s again */
    if (rec_->held && !keep_hold_) pipe_->capture().release_hold(); /* back to the preview's mode */
    last_rec_ = st;
    behind_open_ = false;
    if (st.frames > 0) {
        ++scenes_recorded_;
        last_scene_ = st.files.empty() ? std::string() : st.files.front();
    }
    recount();
    std::fprintf(stderr,
                 "[vhs] recording: finished %s: %llu frames, %.1f s, %d part(s), %llu bytes, %llu frames dropped (ring), "
                 "%llu audio frames dropped, %llu %s, stop %s\n",
                 st.stem.c_str(), static_cast<unsigned long long>(st.frames), static_cast<double>(st.written_ms) / 1000.0, st.parts,
                 static_cast<unsigned long long>(st.bytes), static_cast<unsigned long long>(st.ring_drops),
                 static_cast<unsigned long long>(st.audio_drops), static_cast<unsigned long long>(as.frames_lost_xrun),
                 net_sound ? "samples of gaps filled with silence" : "lost in overruns", rec_stop_name(st.stop));
    if (!st.encoder.empty())
        std::fprintf(stderr, "[vhs] recording: encoder %s, %llu frame(s) skipped (no decode or another size), queue %d of %d at the end\n",
                     st.encoder.c_str(), static_cast<unsigned long long>(st.skipped), st.queue_depth, st.queue_cap);
    if (st.stop == RecStop::DiskFull) notices_.push(Notice{kNoticeDiskFull, true});
    else if (st.stop == RecStop::Error)
        notices_.push(Notice{std::string(kNoticeRecFailed) + (st.error.empty() ? "an error" : st.error) + ".", false});
    rec_.reset();
    if (convert_) convert_->set_recording(false);
    send_dim(false);
}

void Controller::log_rec_start(std::int64_t now_ms, const RecorderStatus &st)
{
    /* one line per REC: where the time from the press to the first written frame went (M4 item 2) */
    auto ms = [](int v) { return v < 0 ? std::string("-") : std::to_string(v) + " ms"; };
    const StreamTiming t = pipe_->capture().stream_timing();
    std::string sw;
    if (t.gen > rec_->gen) {
        sw = "switch " + std::to_string(rec_->from.w) + "x" + std::to_string(rec_->from.h) + " -> " +
             std::to_string(rec_->mode.w) + "x" + std::to_string(rec_->mode.h) + (t.in_place ? " in place" : " by reopening") +
             ": stream close " + ms(t.close_ms) + ", reopen " + ms(t.open_ms) + ", mode set " + ms(t.set_ms) +
             ", controls " + ms(t.controls_ms) + ", buffers + STREAMON " + ms(t.bufs_ms) + ", first camera frame " +
             ms(t.first_ms) + ", warm-up " + std::to_string(t.warmup) + " frames " + ms(t.warm_ms);
    } else {
        sw = "no switch (the Video size was streaming and warm)";
    }
    std::fprintf(stderr, "[vhs] rec-start: %lld ms from REC to the first written frame; %s; mic open %s and writer open %s "
                         "(both while the stream starts); first frame written %lld ms\n",
                 static_cast<long long>(now_ms - rec_->pressed_ms), sw.c_str(), ms(rec_->mic_ms).c_str(), ms(st.open_ms).c_str(),
                 static_cast<long long>(now_ms - rec_->pressed_ms));
}

void Controller::finish_recording(RecStop why)
{
    if (rec_) stop_recording(why, true);
}

void Controller::rec_step(std::int64_t now_ms, const CaptureStatus &cam, Snapshot &s)
{
    if (watch_until_ != 0) { /* a loss stopped the scene: the camera came back turned (brief 5.5) */
        if (cam.turns > watch_turns_) {
            notices_.push(Notice{kNoticeRecTurned, false});
            watch_until_ = 0;
        } else if (now_ms > watch_until_) {
            watch_until_ = 0;
        }
    }
    if (rec_) {
        const RecorderStatus st = rec_->rec->status();
        if (!rec_->stopping) {
            if (cam.losses > rec_->losses) { /* finished at the last frame; "Camera unplugged." comes with the loss */
                watch_turns_ = cam.turns;
                watch_until_ = now_ms + 15000;
                stop_recording(RecStop::CameraLost, false);
            } else if (st.finished) { /* the writer ended by itself: the disk guard or an error */
                stop_recording(st.stop, false);
            }
        }
        if (rec_->has_audio() && !rec_->audio_ended && !rec_->audio_running()) {
            /* the microphone went away (unplugged with the camera, or failed): video goes on alone (brief 5.4) */
            rec_->audio_ended = true;
            rec_->rec->audio_end();
            const CaptureStats as = rec_->audio_stats();
            std::fprintf(stderr, "[vhs] recording: the microphone stopped (%s): video goes on\n",
                         as.message.empty() ? capture_error_name(as.stop_reason) : as.message.c_str());
        }
        if (rec_->net && !rec_->stopping) { /* 0.9.0 (066 V6, D5): held, the scene goes on; back: the toast */
            const NetFacts ns = net_facts_of(cam);
            rec_->net_away = ns.have_link && ns.link == net::NetLink::Held;
            rec_->net_away_ms = rec_->net_away ? ns.held_ms : 0;
            if (ns.have_link && ns.link == net::NetLink::Streaming && ns.holds > rec_->net_holds) {
                rec_->net_holds = ns.holds;
                std::fprintf(stderr, "[vhs] recording: %s is back after %lld ms: the scene goes on\n", rec_->net_name.c_str(),
                             static_cast<long long>(ns.last_hold_ms));
                notices_.push(net_rec_notice(NetRecToast::Back, rec_->net_name));
            }
        }
        if (rec_->level.silence_event()) /* once per scene (D38); 0.4.0: with the input's name; never while muted (level.hpp) */
            notices_.push(Notice{std::string("No sound from ") + (rec_->sound_name.empty() ? "the sound input" : rec_->sound_name) + ".", false});
        if (st.started && !rec_->first_logged) {
            rec_->first_logged = true;
            log_rec_start(now_ms, st);
        }
        /* the live encoder watchdog: the input queue keeps growing (or the ring drops frames): the question, once, and once
         * more a minute after Cancel; the scene keeps recording in its format until the user answers (never by itself) */
        if (rec_->h264 && !rec_->stopping && st.started) {
            behind_.feed(now_ms, st.queue_depth, st.queue_cap, st.ring_drops);
            if (!behind_open_ && behind_.should_ask(now_ms)) {
                behind_open_ = true;
                std::fprintf(stderr, "[vhs] recording: falling behind: the encoder's queue holds %d of %d frames, %llu dropped: asking\n",
                             st.queue_depth, st.queue_cap, static_cast<unsigned long long>(st.ring_drops));
            }
        }
        if (cfg_.fake && cfg_.fake_behind_ms >= 0 && rec_->h264 && !rec_->stopping && st.started && !behind_open_ && !behind_forced_ &&
            now_ms - rec_->pressed_ms >= cfg_.fake_behind_ms) {
            behind_forced_ = true; /* the scenes' stand-in for a slow encoder */
            behind_open_ = true;
        }
        if (rec_->stopping && rec_->rec->status().finished) {
            const bool encoder_failed = st.stop == RecStop::Encoder && rec_->h264;
            const bool had_frames = st.frames > 0;
            const std::string why_failed = st.error;
            keep_hold_ = encoder_failed; /* see switch_to_copy */
            end_recording();
            keep_hold_ = false;
            if (encoder_failed) held_ = false;
            if (encoder_failed) {
                /* the encoder did not start, or died: the scene goes on as the camera's MJPEG, copied (the app's own fall-back;
                 * the user's setting is untouched) */
                std::fprintf(stderr, "[vhs] recording: the H.264 encoder failed (%s): a new scene in MJPEG copy\n", why_failed.c_str());
                copy_override_ = true;
                start_recording(now_ms);
                copy_override_ = false;
                if (rec_ && had_frames) notices_.push(Notice{kNoticeFellBehind, false, kNoticeFellBehindMs});
            }
        } else {
            s.recording = true;
            s.rec_started = st.started;
            s.rec_starting = !st.started && !rec_->stopping;
            s.rec_since_ms = rec_->pressed_ms;
            if (rec_->net) { /* 0.9.0: the scene's own duration, its camera's hold included (net_view.hpp) */
                rec_->net_timer_ms =
                    net_rec_timer_ms(st.written_ms, st.latest_pts_ms, rec_->stopping ? 0 : st.latest_at_ms, now_ms, rec_->net_timer_ms);
                s.rec_ms = rec_->net_timer_ms;
            } else {
                s.rec_ms = st.written_ms;
            }
            s.rec_bytes = st.bytes;
            s.rec_left_s = st.seconds_left;
            s.rec_audio = rec_->has_audio() && !rec_->audio_ended;
            s.rec_sound_other = s.rec_audio && rec_->other_sound;
            s.lamp = s.rec_audio && rec_->level.lamp();
            s.rec_muted = s.rec_audio && rec_->proc && rec_->proc->mute();
            s.rec_meter = s.rec_audio && rec_->proc;
            if (s.rec_meter) s.meter = rec_->proc->levels();
            s.rec_sound_name = rec_->sound_name;
            s.rec_mode = rec_->mode;
            s.rec_format = rec_->label;
            s.rec_h264 = rec_->h264;
            s.rec_behind = behind_open_ && !rec_->stopping;
            s.rec_photo_ok = rec_->photo_ok;
            s.rec_net = rec_->net;
            s.rec_net_away = rec_->net_away && !rec_->stopping;
            s.rec_net_away_ms = s.rec_net_away ? rec_->net_away_ms : 0;
            s.rec_net_hold_s = std::max(1, (cfg_.net_rec_hold_ms + 500) / 1000);
            s.rec_net_name = rec_->net_name;
        }
    }
    s.scenes_recorded = scenes_recorded_;
    s.last_scene = last_scene_;
}

/* ------------------------------------------------------------------------------------------------ the scenes */

void Controller::startup_repair()
{
    /* brief 6.3: every open journal repaired on the scenes worker at start; FFmpeg is loaded only when one is open
     * (brief 3.3 rule 4) */
    const std::string folder = folder_;
    const std::uint64_t split = store_.get().split ? static_cast<std::uint64_t>(store_.get().split_mib) << 20 : 0;
    const std::int64_t run_start = system_clock().wall_s(); /* 0.8.0 (E5): an edit's files from this run are not touched */
    worker_.post([this, folder, split, run_start]() -> std::function<void()> {
        const int open = open_journal_count(posix_file_ops(), folder);
        int repaired = 0, damaged = 0;
        if (open > 0) {
            std::string why;
            const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
            if (!av) {
                std::fprintf(stderr, "[vhs] repair: %d open journal(s), no FFmpeg: %s\n", open, why.c_str());
            } else {
                for (const RepairItem &it : repair_open_journals(posix_file_ops(), *av, folder)) {
                    repaired += it.repaired;
                    damaged += it.damaged;
                }
                std::fprintf(stderr, "[vhs] repair at start: %d open journal(s): %d part(s) repaired, %d damaged\n", open,
                             repaired, damaged);
            }
        }
        /* 0.6.0 (P3b): a time-lapse VHS did not end (a kill, a power cut): its movie is made from the pictures now */
        std::vector<TlBuild> tl_done;
        const std::vector<std::string> series = tl_open_series(posix_file_ops(), folder);
        if (!series.empty()) {
            std::string why;
            const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
            if (!av) std::fprintf(stderr, "[vhs] time-lapse: %zu left open, no FFmpeg: %s\n", series.size(), why.c_str());
            else
                for (const std::string &stem : series) tl_done.push_back(tl_finish(posix_file_ops(), *av, folder, stem, split));
        }
        /* 0.8.0 (E5, report 065 2.6): an edit or a merge VHS did not finish: rolled forward from its commit record, or its
         * temporaries removed (no FFmpeg needed) */
        const std::string edit_notice = recover_notice(recover_edits(posix_file_ops(), folder, run_start));
        int movies = 0, photos = 0;
        count_scenes(posix_file_ops(), folder, movies, photos);
        return [this, movies, photos, tl_done, edit_notice] {
            scene_count_ = movies + photos;
            tl_ready_ = true;
            for (const TlBuild &b : tl_done) {
                if (b.ok) notices_.push(Notice{kNoticeTlRecovered, false});
                else if (!b.empty) notices_.push(Notice{std::string(kNoticeTlFailed) + b.error + ".", false});
            }
            if (!edit_notice.empty()) notices_.push(Notice{edit_notice, false});
        };
    });
}

void Controller::recount()
{
    const std::string folder = folder_;
    worker_.post([this, folder]() -> std::function<void()> {
        int movies = 0, photos = 0;
        count_scenes(posix_file_ops(), folder, movies, photos);
        return [this, movies, photos] { scene_count_ = movies + photos; };
    });
}

void Controller::scenes_open(int thumb_w, int thumb_h, bool short_form)
{
    scenes_.open = true;
    thumb_w_ = std::max(8, thumb_w);
    thumb_h_ = std::max(8, thumb_h);
    short_form_ = short_form;
    if (all_rows_.empty()) scenes_.loading = true;
    scenes_scan();
}

void Controller::scenes_close()
{
    scenes_.open = false;
    scan_id_->fetch_add(1); /* thumbnails still queued are skipped */
}

void Controller::scenes_set_filter(SceneFilter f)
{
    if (scenes_.filter == f) return;
    scenes_.filter = f;
    scenes_filter_rows();
}

void Controller::scenes_filter_rows()
{
    scenes_.rows.clear();
    scenes_.movies = scenes_.photos = 0;
    for (const SceneRow &r : all_rows_) {
        const bool photo = r.e.kind == SceneKind::Photo;
        (photo ? scenes_.photos : scenes_.movies) += 1;
        if (scenes_.filter == SceneFilter::All || (scenes_.filter == SceneFilter::Photos) == photo) scenes_.rows.push_back(r);
    }
    /* 0.5.0: the scenes in the convert queue show their state; a pinned row "Convert queue" while a job exists (not on the Photos filter) */
    int queue_jobs = 0;
    convert_overlay(scenes_.rows, queue_jobs);
    if (queue_jobs > 0 && scenes_.filter != SceneFilter::Photos) {
        SceneRow q;
        q.queue = true;
        q.label = "Convert queue";
        q.meta = jobs_phrase(static_cast<std::size_t>(queue_jobs));
        scenes_.rows.insert(scenes_.rows.begin(), q);
    }
    ++scenes_.gen;
}

void Controller::scenes_scan()
{
    const std::uint64_t id = scan_id_->fetch_add(1) + 1;
    const std::string folder = folder_, cache = cache_dir_, prefix = store_.get().prefix;
    const bool short_form = short_form_, utc = cfg_.utc;
    const AvLibs *forced = cfg_.av;
    worker_.post([this, id, folder, cache, prefix, short_form, utc, forced]() -> std::function<void()> {
        FileOps &ops = posix_file_ops();
        auto rows = std::make_shared<std::vector<SceneRow>>();
        MetaCache mc;
        mc.load(ops, cache + "/index.json");
        const AvLibs *av = nullptr;
        bool av_tried = false;
        for (SceneEntry &e : list_scenes(ops, folder)) {
            if (!mc.get(e, e.meta)) {
                if (e.kind == SceneKind::Photo) {
                    e.meta = probe_photo(ops, e.path);
                } else {
                    if (!av_tried) { /* FFmpeg at the first scan that needs it (brief 3.3 rule 4) */
                        av_tried = true;
                        std::string why;
                        av = forced ? forced : real_av_libs(&why);
                        if (!av) std::fprintf(stderr, "[vhs] scenes: no FFmpeg (%s): movies listed without their details\n", why.c_str());
                    }
                    if (av) e.meta = probe_movie(*av, e.path);
                }
                mc.put(e, e.meta);
            }
            SceneRow r;
            r.label = scene_label(e, short_form, prefix);
            r.meta = scene_meta_text(e, short_form, utc);
            r.date = short_form ? std::string() : scene_date_text(e.mtime, utc);
            r.e = std::move(e);
            rows->push_back(std::move(r));
        }
        mc.save(ops);
        std::fprintf(stderr, "[vhs] scenes: %zu file(s) listed (%zu in the metadata cache)\n", rows->size(), mc.size());
        return [this, id, rows] {
            if (id != scan_id_->load()) return;
            /* thumbnails already made stay with their rows */
            std::map<std::string, std::shared_ptr<Picture>> had;
            for (const SceneRow &r : all_rows_)
                if (r.thumb) had[r.e.name + "|" + std::to_string(r.e.size) + "|" + std::to_string(r.e.mtime)] = r.thumb;
            all_rows_ = *rows;
            for (SceneRow &r : all_rows_) {
                const auto it = had.find(r.e.name + "|" + std::to_string(r.e.size) + "|" + std::to_string(r.e.mtime));
                if (it != had.end()) r.thumb = it->second;
            }
            scenes_.loading = false;
            scene_count_ = static_cast<int>(all_rows_.size());
            scenes_filter_rows();
            scenes_thumbs(id);
        };
    });
}

void Controller::scenes_thumbs(std::uint64_t id)
{
    /* one job per missing thumbnail, newest first: the rows fill in as they arrive (brief 9.1) */
    const std::string cache = cache_dir_;
    const int tw = thumb_w_, th = thumb_h_;
    const PixFmt fmt = cfg_.fmt;
    const AvLibs *forced = cfg_.av;
    auto ids = scan_id_;
    for (const SceneRow &r : all_rows_) {
        if (r.thumb) continue;
        const SceneEntry e = r.e;
        worker_.post([this, id, ids, e, cache, tw, th, fmt, forced]() -> std::function<void()> {
            if (id != ids->load()) return nullptr; /* a newer listing, or the page closed */
            auto pic = std::make_shared<Picture>();
            const std::string path = thumb_path(cache, e);
            bool ok = thumb_load(path, tw, th, fmt, *pic);
            if (!ok) {
                const AvLibs *av = nullptr;
                if (e.kind == SceneKind::Movie) {
                    std::string why;
                    av = forced ? forced : real_av_libs(&why);
                }
                std::string why;
                ok = make_thumb(posix_file_ops(), av, e, tw, th, fmt, *pic, &why);
                if (ok) thumb_save(posix_file_ops(), path, *pic);
                else std::fprintf(stderr, "[vhs] scenes: %s: no thumbnail (%s)\n", e.name.c_str(), why.c_str());
            }
            if (!ok) return nullptr;
            return [this, id, e, pic] {
                if (id != scan_id_->load()) return;
                for (SceneRow &r : all_rows_)
                    if (r.e.name == e.name && r.e.mtime == e.mtime) r.thumb = pic;
                scenes_filter_rows();
            };
        });
    }
}

void Controller::scene_rename(const std::string &name, const std::string &prefix)
{
    if (convert_) { /* 0.5.0: a scene in the convert queue is not renamed under it */
        Job j;
        if (convert_->job_for(folder_, name, j)) {
            notices_.push(Notice{"That scene is in the convert queue.", false});
            return;
        }
    }
    const std::string folder = folder_, cache = cache_dir_;
    worker_.post([this, folder, cache, name, prefix]() -> std::function<void()> {
        std::string to, why;
        const int r = rename_scene(posix_file_ops(), folder, name, prefix, to, why);
        std::fprintf(stderr, "[vhs] scenes: rename %s -> %s: %s\n", name.c_str(), r == 0 ? to.c_str() : prefix.c_str(),
                     r == 0 ? "done" : why.c_str());
        if (r == 0 && to != name) thumb_remove(posix_file_ops(), cache, name);
        return [this, r, why] {
            if (r != 0) notices_.push(Notice{std::string(kNoticeNotRenamed) + why + ".", false});
            if (scenes_.open) scenes_scan();
        };
    });
}

void Controller::scene_toggle_lock(const std::string &name)
{
    const std::string folder = folder_;
    worker_.post([this, folder, name]() -> std::function<void()> {
        const bool now = read_locks(posix_file_ops(), folder).count(name) == 0;
        const int r = set_locked(posix_file_ops(), folder, name, now);
        std::fprintf(stderr, "[vhs] scenes: %s %s: %s\n", now ? "lock" : "unlock", name.c_str(), r == 0 ? "done" : std::strerror(-r));
        return [this] {
            if (scenes_.open) scenes_scan();
        };
    });
}

void Controller::scene_delete(const std::string &name)
{
    if (convert_) { /* 0.5.0: nor deleted */
        Job j;
        if (convert_->job_for(folder_, name, j)) {
            notices_.push(Notice{"That scene is in the convert queue.", false});
            return;
        }
    }
    const std::string folder = folder_, cache = cache_dir_;
    worker_.post([this, folder, cache, name]() -> std::function<void()> {
        std::string why;
        const int r = delete_scene(posix_file_ops(), folder, name, why);
        if (r == 0) {
            thumb_remove(posix_file_ops(), cache, name);
            MetaCache mc;
            mc.load(posix_file_ops(), cache + "/index.json");
            mc.erase(name);
            mc.save(posix_file_ops());
        }
        std::fprintf(stderr, "[vhs] scenes: delete %s: %s\n", name.c_str(), r == 0 ? "done" : why.c_str());
        return [this, r, why] {
            if (r != 0) notices_.push(Notice{std::string(kNoticeNotDeleted) + why + ".", false});
            if (scenes_.open) scenes_scan();
            else recount();
        };
    });
}

/* ------------------------------------------------------------------------------------------------ playback */

std::int64_t Controller::play_clock_ms() const
{
    /* the engine's heard position while it plays the sound; else the monotonic clock (no sound, or the output failed) */
    /* G6: computed at every call: the monotonic clock, steered toward the sound by play_step(). Before, it returned the
     * sound's position as play_step() last read it (the 250 ms status timer): it stood still, then jumped 250 ms */
    std::lock_guard<std::mutex> lock(play_m_);
    return mono_clock_.at(mono_ms());
}

bool Controller::play_running() const
{
    std::lock_guard<std::mutex> lock(play_m_);
    return playing_;
}

void Controller::send_dim(bool deny)
{
    if (dim_denied_ == deny) return;
    dim_denied_ = deny;
    if (cfg_.fake) { /* the harness has no launcher: the request is logged only */
        std::fprintf(stderr, "[vhs] launcher: dim %s (fake: not sent)\n", deny ? "deny" : "allow");
        return;
    }
    launcher_dim(deny);
}

std::unique_ptr<AudioPlayer> Controller::make_audio_player(const std::string &output)
{
    if (cfg_.audio_factory) return cfg_.audio_factory(output);
    if (cfg_.fake) { /* the headless scenes: Vinyl's fake output (VHS_FAKE_OUTPUT: ok | lost | none | instant), never a device */
        const char *m = std::getenv("VHS_FAKE_OUTPUT");
        return std::make_unique<AudioPlayer>(output, fake_audio_deps(fake_output_options(m && m[0] ? m : "ok")));
    }
    return std::make_unique<AudioPlayer>(output);
}

LauncherStatusReader &Controller::status_reader()
{
    if (!launcher_status_) {
        std::unique_ptr<FactsIo> io;
        if (cfg_.facts_io) {
            io = cfg_.facts_io();
        } else if (cfg_.fake && !cfg_.fake_bt.empty()) { /* the scenes' paired headsets (VHS_FAKE_BT) */
            io = make_fake_bt_facts(cfg_.fake_bt);
        } else if (cfg_.fake && !cfg_.fake_sysvol.empty()) {
            /* "70@3000,40@6000": the level now is the last step whose time (ms after the movie opened) has come */
            std::vector<std::pair<std::int64_t, int>> steps;
            std::stringstream ss(cfg_.fake_sysvol);
            std::string item;
            while (std::getline(ss, item, ',')) {
                const std::size_t at = item.find('@');
                if (at == std::string::npos) continue;
                steps.emplace_back(std::atol(item.c_str() + at + 1), std::atoi(item.c_str()));
            }
            io = std::make_unique<FakeSysvolIo>([this, steps] {
                const std::int64_t t = (mono_us() - play_t0_us_) / 1000;
                int v = -1;
                for (const auto &st : steps)
                    if (t >= st.first) v = st.second;
                return v;
            });
        }
        launcher_status_ = std::make_unique<LauncherStatusReader>(std::move(io));
    }
    return *launcher_status_;
}

void Controller::launcher_dim(bool deny)
{
    /* brief 10: "dim deny" while playing or recording, "dim allow" on stop, only where board.state's requests lists dim
     * (Vinyl's launcher link: the requests go out on its own thread) */
    LauncherStatusReader &rd = status_reader();
    rd.poll(static_cast<std::uint64_t>(mono_ms()));
    if (!rd.status().has_request("dim")) {
        std::fprintf(stderr, "[vhs] launcher: dim %s not sent (this board's launcher does not take dim)\n", deny ? "deny" : "allow");
        return;
    }
    if (!launcher_req_) launcher_req_ = std::make_unique<LauncherRequests>();
    launcher_req_->send(deny ? "dim deny" : "dim allow");
    std::fprintf(stderr, "[vhs] launcher: dim %s\n", deny ? "deny" : "allow");
}

void Controller::playback_open(const std::string &name, int box_w, int box_h)
{
    playback_close();
    play_view_ = PlaybackView();
    play_view_.open = true;
    play_view_.playing = true; /* it plays at once */
    play_view_.name = name;
    const std::size_t dot = name.find_last_of('.');
    play_view_.title = dot == std::string::npos ? name : name.substr(0, dot);
    std::string why;
    const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
    if (!av) {
        play_view_.error = kNoticeCannotPlay;
        notices_.push(Notice{kNoticeCannotPlay, false});
        std::fprintf(stderr, "[vhs] playback: no FFmpeg: %s\n", why.c_str());
        return;
    }
    const std::string path = folder_ + "/" + name;
    play_box_w_ = box_w;
    play_box_h_ = box_h;
    sys_vol_seen_ = false;
    movie_ = std::make_unique<Movie>(*av, [this] { return play_clock_ms(); }, [this] { return play_running(); });
    if (!movie_->open(path, box_w, box_h, cfg_.fmt, &why)) {
        play_view_.error = why;
        notices_.push(Notice{kNoticeCannotPlay, false});
        std::fprintf(stderr, "[vhs] playback: %s: %s\n", name.c_str(), why.c_str());
        movie_.reset();
        return;
    }
    audio_ = make_audio_player(store_.get().output);
    /* the engine opens the file on its own thread (FFmpeg, the output): the picture starts on the monotonic clock and
     * follows the heard position from the moment the sound plays (play_step) */
    audio_ready_ = false;
    if (audio_) {
        AudioPlayer *ap = audio_.get();
        audio_open_ = std::async(std::launch::async, [ap, path] { return ap->open(path, 0, false); });
    }
    {
        std::lock_guard<std::mutex> lock(play_m_);
        audio_clock_ = AudioClock();
        mono_clock_ = PlayClock();
        mono_clock_.set(0, mono_ms()); /* held at 0 until the first picture is decoded (G6: no frame is late at the start) */
        clock_held_ = true;
        wait_gen_ = 0;
        playing_ = true;
    }
    clock_mode_ = "monotonic (the sound not open yet)";
    sound_trusted_ = sound_distrust_ = rate_ok_ = steered_once_ = false;
    rate_bad_ = clock_jumps_ = 0;
    rw_audio0_ = -1;
    stats_at_ = mono_ms();
    shown_pts_ = -1;
    shown_n_ = stats_shown0_ = stats_late0_ = stats_unshown0_ = 0;
    const MovieStatus ms = movie_->status();
    /* 0.9.0: the rate the player uses (a file without a declared one: measured from its frames, 17.4 for a network camera) */
    char rate[32] = "?";
    if (ms.frame_ms > 0) {
        const double r = 1000.0 / ms.frame_ms;
        if (std::fabs(r - std::round(r)) < 0.05) std::snprintf(rate, sizeof rate, "%.0f fps", r);
        else std::snprintf(rate, sizeof rate, "%.1f fps", r);
    }
    std::fprintf(stderr, "[vhs] playback: %s: %s %dx%d, %s, %s\n", name.c_str(), ms.codec.c_str(), ms.w, ms.h,
                 duration_text(ms.duration_ms).c_str(), rate);
    play_t0_us_ = mono_us();
    play_cpu0_ = process_cpu_ms();
    send_dim(true);
}

void Controller::playback_close()
{
    if (movie_) {
        const MovieStatus ms = movie_->status();
        const double wall = static_cast<double>(mono_us() - play_t0_us_) / 1e6;
        const double cpu = static_cast<double>(process_cpu_ms() - play_cpu0_) / 1000.0;
        std::fprintf(stderr, "[vhs] playback: closed after %.1f s: %llu frames decoded (%.1f ms each), %llu shown, %llu dropped late, %llu not shown, %.2f core; clock %s, %d jump(s)\n",
                     wall, static_cast<unsigned long long>(ms.decoded), ms.decode_ms, static_cast<unsigned long long>(shown_n_),
                     static_cast<unsigned long long>(ms.dropped), static_cast<unsigned long long>(ms.shown_dropped), wall > 0 ? cpu / wall : 0.0,
                     clock_mode_.c_str(), clock_jumps_);
        last_play_ = ms;
    }
    movie_.reset();
    if (audio_open_.valid()) audio_open_.wait(); /* the engine's open returns within its timeout */
    audio_ready_ = false;
    if (audio_) audio_->shutdown();
    audio_.reset();
    {
        std::lock_guard<std::mutex> lock(play_m_);
        playing_ = false;
        audio_clock_ = AudioClock();
    }
    play_pic_.reset();
    play_view_ = PlaybackView();
    if (edit_.open) edit_ = EditState(); /* 0.8.0: the Edit page's movie is gone */
    send_dim(false);
}

void Controller::playback_toggle()
{
    if (!movie_) return;
    const std::int64_t cur = play_clock_ms();
    const std::int64_t now = mono_ms();
    bool play;
    {
        std::lock_guard<std::mutex> lock(play_m_);
        play = !playing_;
        /* the monotonic clock takes the position heard now (pausing), or starts from it (playing); at the end Play
         * starts again from the beginning */
        mono_clock_.set(play && play_view_.ended ? 0 : cur, now);
        playing_ = play;
        if (play && !clock_held_) mono_clock_.resume(now);
        else mono_clock_.pause(now);
    }
    rw_audio0_ = -1; /* the sound's rate is checked again before it steers */
    rate_ok_ = false;
    if (play && play_view_.ended) {
        play_view_.ended = false;
        play_hold(movie_->seek(0));
        if (audio_ && audio_ready_.load()) audio_->seek_ms(0);
    }
    if (audio_ && audio_ready_.load()) {
        if (play) audio_->play();
        else audio_->pause();
    }
    send_dim(play);
}

bool Controller::playback_pause()
{
    if (!movie_ || !play_running()) return false;
    playback_toggle();
    play_view_.playing = play_running(); /* the view at once: no step() runs while hidden */
    return true;
}

void Controller::playback_seek_to(std::int64_t ms)
{
    if (!movie_) return;
    const std::int64_t dur = std::max<std::int64_t>(0, movie_->status().duration_ms);
    ms = seek_clamped(ms, 0, dur);
    {
        std::lock_guard<std::mutex> lock(play_m_);
        mono_clock_.set(ms, mono_ms());
        audio_clock_.heard_ms = ms; /* until the engine reports again */
    }
    play_view_.ended = false;
    if (edit_.open) { /* 0.8.0: a seek overtakes the Edit page's steps */
        edit_.step_wait = false;
        edit_.pending = Pending::None;
        edit_.chain = false;
    }
    play_hold(movie_seek(ms));
    if (audio_ && audio_ready_.load()) audio_->seek_ms(ms);
    seek_shown_ms_ = ms;
}

void Controller::playback_seek_by(std::int64_t delta_ms)
{
    playback_seek_to(play_clock_ms() + delta_ms);
}

void Controller::playback_volume(int dir)
{
    if (audio_) audio_->volume_step(dir);
}

/* The movie thread skips the frames before the seek's target and shows the first one after it. A position is hardly ever on a frame (a
 * pause, a tap on the bar, the end), so the frame at or before it was skipped and the next one was not yet due: with the clock stopped
 * no picture ever came (the board test of 0.3.0~draft.1: a paused or ended MJPEG scene kept its windowed picture in full screen; a seek
 * while paused showed nothing new). The movie starts one frame period earlier: the frame at or before the position is among the first
 * pictures, due at once, and the presenter shows the newest due one last. */
std::uint64_t Controller::movie_seek(std::int64_t ms)
{
    const double fm = movie_ ? movie_->status().frame_ms : 33.4;
    return movie_->seek(std::max<std::int64_t>(0, ms - static_cast<std::int64_t>(fm + 0.5)));
}

void Controller::playback_set_box(int box_w, int box_h)
{
    if (box_w <= 0 || box_h <= 0) return;
    if (!movie_ || (box_w == play_box_w_ && box_h == play_box_h_)) {
        play_box_w_ = box_w;
        play_box_h_ = box_h;
        return;
    }
    play_box_w_ = box_w;
    play_box_h_ = box_h;
    movie_->set_box(box_w, box_h);
    const bool paused = !play_running();
    if (paused) {
        /* a paused movie decodes nothing more: its frame on show is made again at the new size (the picture, not the
         * sound or the clock: the clock stays at its position, the first picture releases the hold as after a seek) */
        const std::int64_t dur = std::max<std::int64_t>(0, movie_->status().duration_ms);
        play_hold(movie_seek(seek_clamped(play_clock_ms(), 0, dur)));
    }
    std::fprintf(stderr, "[vhs] playback: picture box %dx%d%s\n", box_w, box_h, paused ? " (the paused frame is decoded again)" : "");
}

std::shared_ptr<Picture> Controller::playback_picture()
{
    if (!movie_) return nullptr;
    play_release_hold();
    edit_sync_step(); /* 0.8.0: the clock goes to a step's frame before the pick */
    std::int64_t pts = -1;
    auto pic = movie_->presenter().pick(play_clock_ms(), &pts);
    /* made for the other box (queued before a change of form): not shown; the picture on the screen stays until one of the
     * new size comes (at most the few that were queued) */
    if (pic && (pic->box_w != play_box_w_ || pic->box_h != play_box_h_)) return nullptr;
    if (pic) {
        play_pic_ = pic;
        shown_pts_ = pts;
        ++shown_n_;
    }
    return pic;
}

void Controller::play_hold(std::uint64_t gen)
{
    std::lock_guard<std::mutex> lock(play_m_);
    mono_clock_.pause(mono_ms()); /* stands at the seek's target until its first picture is there */
    clock_held_ = true;
    wait_gen_ = gen;
    rw_audio0_ = -1;
    rate_ok_ = false;
}

void Controller::play_release_hold()
{
    if (!movie_) return;
    std::lock_guard<std::mutex> lock(play_m_);
    if (!clock_held_ || !movie_->picture_ready(wait_gen_)) return;
    clock_held_ = false;
    if (playing_) mono_clock_.resume(mono_ms());
}

/* G6: the picture's clock follows the sound only when the sound is really heard and its position moves at real time:
 * not on the sound server's null sink (Dummy Output), not while a seek is pending, and only after a 1 s window found
 * it within 15 % of the monotonic clock (three bad windows in a row: never again for this movie) */
void Controller::play_steer(const AudioClock &c, std::int64_t now)
{
    const bool usable = c.open && c.has_audio && c.error.empty() && !c.output_lost;
    std::string mode;
    if (!usable) mode = "monotonic (no sound)";
    else if (c.dummy) mode = "monotonic (" + c.output_label + ": nothing is heard)";
    else if (sound_distrust_) mode = clock_mode_;
    else if (steered_once_) mode = "steered to the sound";
    else mode = "monotonic (the sound's clock is checked first)";
    if (mode != clock_mode_) {
        clock_mode_ = mode;
        std::fprintf(stderr, "[vhs] playback: the picture's clock: %s\n", mode.c_str());
    }
    sound_trusted_ = usable && !c.dummy && !sound_distrust_;
    bool held, playing;
    {
        std::lock_guard<std::mutex> lock(play_m_);
        held = clock_held_;
        playing = playing_;
    }
    if (!sound_trusted_ || held || !playing || !c.playing || c.seeking) {
        rw_audio0_ = -1;
        return;
    }
    if (rw_audio0_ < 0) {
        rw_audio0_ = c.heard_ms;
        rw_mono0_ = now;
    } else if (now - rw_mono0_ >= 1000) {
        const double r = static_cast<double>(c.heard_ms - rw_audio0_) / static_cast<double>(now - rw_mono0_);
        rate_ok_ = r >= 0.85 && r <= 1.15;
        if (rate_ok_ && !steered_once_) {
            steered_once_ = true;
            clock_mode_ = "steered to the sound";
            std::fprintf(stderr, "[vhs] playback: the picture's clock: steered to the sound (its position moves at %.3fx)\n", r);
        }
        rate_bad_ = rate_ok_ ? 0 : rate_bad_ + 1;
        if (rate_bad_ >= 3) {
            sound_distrust_ = true;
            sound_trusted_ = false;
            char buf[96];
            std::snprintf(buf, sizeof buf, "monotonic (the sound's position moves at %.2fx real time)", r);
            clock_mode_ = buf;
            std::fprintf(stderr, "[vhs] playback: the picture's clock: %s\n", buf);
            return;
        }
        rw_audio0_ = c.heard_ms;
        rw_mono0_ = now;
    }
    if (!rate_ok_) return;
    std::lock_guard<std::mutex> lock(play_m_);
    if (mono_clock_.steer(c.heard_ms, now)) ++clock_jumps_;
}

/* G6: one line a second while playing, for the board runs */
void Controller::play_stats(const MovieStatus &ms, std::int64_t now)
{
    if (now - stats_at_ < 1000) return;
    stats_at_ = now;
    if (!play_running()) return;
    std::int64_t clock;
    double rate;
    {
        std::lock_guard<std::mutex> lock(play_m_);
        clock = mono_clock_.at(now);
        rate = mono_clock_.rate();
    }
    AudioClock c;
    {
        std::lock_guard<std::mutex> lock(play_m_);
        c = audio_clock_;
    }
    char snd[96] = "no sound";
    if (audio_ready_.load() && c.has_audio)
        std::snprintf(snd, sizeof snd, "sound %lld, delay %lld ms", static_cast<long long>(c.heard_ms), static_cast<long long>(c.delay_ms));
    std::fprintf(stderr, "[vhs] playback: clock %lld ms (%s; %s, rate %.3f), shown pts %lld; last second: %llu shown, %llu not shown, %llu dropped late (before decoding); decode %.1f ms, queue %zu\n",
                 static_cast<long long>(clock), snd, clock_mode_.c_str(), rate, static_cast<long long>(shown_pts_),
                 static_cast<unsigned long long>(shown_n_ - stats_shown0_), static_cast<unsigned long long>(ms.shown_dropped - stats_unshown0_),
                 static_cast<unsigned long long>(ms.dropped - stats_late0_), ms.decode_ms, movie_->presenter().size());
    stats_shown0_ = shown_n_;
    stats_unshown0_ = ms.shown_dropped;
    stats_late0_ = ms.dropped;
}

void Controller::play_step()
{
    if (!movie_) return;
    if (audio_ && !audio_ready_.load() && audio_open_.valid() &&
        audio_open_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const bool ok = audio_open_.get();
        const AudioClock c0 = audio_->clock();
        if (ok && c0.has_audio && c0.error.empty()) {
            /* the sound joins where the picture is */
            audio_->seek_ms(play_clock_ms());
            if (play_running()) audio_->play();
            audio_ready_ = true;
            std::fprintf(stderr, "[vhs] playback: sound on %s\n", c0.output_label.c_str());
        } else {
            clock_mode_ = "monotonic (no sound)";
            std::fprintf(stderr, "[vhs] playback: no sound (%s): the picture keeps the monotonic clock\n",
                         !ok ? (c0.error.empty() ? "the engine did not open it" : c0.error.c_str()) : (c0.has_audio ? c0.error.c_str() : "no audio stream"));
        }
    }
    if (audio_ && audio_ready_.load()) {
        const AudioClock c = audio_->clock();
        {
            std::lock_guard<std::mutex> lock(play_m_);
            audio_clock_ = c;
        }
        play_steer(c, mono_ms());
        for (AudioPlayer::Key k = audio_->poll_key(); k != AudioPlayer::Key::None; k = audio_->poll_key()) {
            if (k == AudioPlayer::Key::PlayPause) playback_toggle();
            else if (k == AudioPlayer::Key::Play && !play_running()) playback_toggle();
            else if ((k == AudioPlayer::Key::Pause || k == AudioPlayer::Key::Stop) && play_running()) playback_toggle();
        }
    }
    play_release_hold();
    const MovieStatus ms = movie_->status();
    const std::int64_t pos = play_clock_ms();
    play_stats(ms, mono_ms());
    if (movie_->take_drops_notice()) { /* brief 10: after 2 s of drops (again only after the toast's 4 s: DropWindow) */
        notices_.push(Notice{kNoticeDrops, false});
        std::int64_t mono_pos;
        {
            std::lock_guard<std::mutex> lock(play_m_);
            mono_pos = mono_clock_.at(mono_ms());
        }
        std::fprintf(stderr, "[vhs] playback: frames late for 2 s at %.1f s (clock %s, monotonic %.1f s): %llu dropped late, %llu decoded (%.1f ms each), %llu not shown\n",
                     static_cast<double>(pos) / 1000.0, clock_mode_.c_str(),
                     static_cast<double>(mono_pos) / 1000.0, static_cast<unsigned long long>(ms.dropped),
                     static_cast<unsigned long long>(ms.decoded), ms.decode_ms, static_cast<unsigned long long>(ms.shown_dropped));
    }
    if (!ms.error.empty() && play_view_.error.empty()) {
        play_view_.error = ms.error;
        notices_.push(Notice{kNoticeCannotPlay, false});
    }
    /* the end: the last frame decoded and the clock past it: paused there */
    bool sound_ended;
    {
        std::lock_guard<std::mutex> lock(play_m_);
        sound_ended = audio_ready_.load() && audio_clock_.ended;
    }
    if (ms.ended && play_running() && ms.duration_ms > 0 &&
        (pos >= ms.duration_ms - static_cast<std::int64_t>(ms.frame_ms) || sound_ended)) {
        std::lock_guard<std::mutex> lock(play_m_);
        playing_ = false;
        mono_clock_.pause(mono_ms());
        play_view_.ended = true;
    }
    if (play_view_.ended && audio_ && audio_ready_.load()) audio_->pause();
    play_view_.playing = play_running();
    play_view_.duration_ms = ms.duration_ms;
    play_view_.pos_ms = std::max<std::int64_t>(0, ms.duration_ms > 0 ? std::min(pos, ms.duration_ms) : pos);
    play_view_.codec = ms.codec;
    play_view_.volume = audio_ ? audio_->volume_percent() : -1;
    play_view_.output = audio_ ? audio_->volume_label() : std::string();
    play_view_.volume_note = audio_ ? audio_->volume_note() : std::string();
    /* 0.3.0: the launcher's own level (status.state, looked at once a second): a change since the last look shows the overlay of the
     * full-screen page for 2 s (D-70 / D-71: the launcher acts on the volume keys, the app only shows what status.state says) */
    {
        LauncherStatusReader &rd = status_reader();
        rd.poll(static_cast<std::uint64_t>(mono_ms()));
        const LauncherStatus &st = rd.status();
        if (st.have_status) {
            if (sys_vol_seen_ && (st.volume != sys_vol_ || st.mute != sys_mute_)) {
                ++sys_vol_seq_;
                std::fprintf(stderr, "[vhs] playback: the launcher's volume is now %d%s\n", st.volume, st.mute ? " (muted)" : "");
            }
            sys_vol_seen_ = true;
            sys_vol_ = st.volume;
            sys_mute_ = st.mute;
        } else {
            sys_vol_seen_ = false;
            sys_vol_ = -1;
            sys_mute_ = false;
        }
        play_view_.sys_volume = sys_vol_;
        play_view_.sys_mute = sys_mute_;
        play_view_.sys_volume_seq = sys_vol_seq_;
    }
    {
        std::lock_guard<std::mutex> lock(play_m_);
        play_view_.has_audio = audio_clock_.has_audio && audio_clock_.error.empty();
    }
    if (!play_view_.playing) send_dim(false);
}

/* ------------------------------------------------------------------------------------------------ copy to a drive */

void Controller::copy_request(const std::string &name)
{
    if (job_) { /* 0.8.0: an edit or a merge is being saved (the dialogs are modal: only a stray key gets here) */
        notices_.push(Notice{kEditBusy, false});
        return;
    }
    if (!copy_) {
        /* the scenes: the demo drives (VHS_FAKE_DRIVES) in a folder beside the fake camera's, and a slow copy
         * (VHS_FAKE_COPY_KBPS) so its dialog shows for a few seconds */
        FileOps *ops = &posix_file_ops();
        if (cfg_.fake) {
            const char *kbps = std::getenv("VHS_FAKE_COPY_KBPS");
            if (kbps && std::atol(kbps) > 0) {
                copy_ops_ = throttled_file_ops(posix_file_ops(), static_cast<std::uint64_t>(std::atol(kbps)) * 1000);
                ops = copy_ops_.get();
            }
        }
        const std::string demo_root = cfg_.fake ? dir_name(folder_) + "/vhs-drives" : std::string();
        copy_ = std::make_unique<CopyFlow>([demo_root] { return make_drive_backend(demo_root); },
                                           [this](const Notice &n) { notices_.push(n); }, *ops);
    }
    copy_->request(folder_ + "/" + name);
}

void Controller::copy_choose(int index)
{
    if (copy_) copy_->choose(index);
}

void Controller::copy_dismiss()
{
    if (copy_) copy_->dismiss();
}

void Controller::copy_cancel()
{
    if (copy_) copy_->cancel();
}

const CopyView &Controller::copy_view() const
{
    static const CopyView kIdle;
    return copy_ ? copy_->view() : kIdle;
}

/* ------------------------------------------------------------------------------------------------ settings */

int Controller::settings_apply(const Settings &next)
{
    Settings s = next;
    if (!valid_prefix(s.prefix)) s.prefix = store_.get().prefix;
    s.self_timer_s = clamp_self_timer(s.self_timer_s);
    const bool folder_changed = s.folder != store_.get().folder;
    /* 0.1.2: the sizes of the camera in use are kept per camera */
    if (!cur_key_.empty() && (s.photo_size != store_.get().photo_size || s.video_size != store_.get().video_size))
        s.set_sizes(cur_key_, s.photo_size, s.video_size);
    const int r = store_.set(s);
    {
        std::lock_guard<std::mutex> lock(sel_m_);
        sel_settings_ = store_.get(); /* the chooser's copy: the stream rows apply at the next open */
    }
    if (folder_changed && !cfg_.fake) {
        folder_ = expand_home(store_.get().folder);
        ensure_folder(posix_file_ops(), folder_);
        all_rows_.clear();
        recount();
    }
    std::fprintf(stderr, "[vhs] settings: %s (folder %s, prefix %s, photo %s, photo size %s, video size %s, timer %d s, split %s, output \"%s\")\n",
                 r == 0 ? "saved" : (r == 1 ? "unchanged" : "not saved"), store_.get().folder.c_str(), store_.get().prefix.c_str(),
                 store_.get().have_photo_mode ? photo_mode_name(store_.get().photo_mode) : "(SoC default)",
                 store_.get().photo_size.valid() ? size_text(store_.get().photo_size).c_str() : "(largest)",
                 store_.get().video_size.valid() ? size_text(store_.get().video_size).c_str() : "(1280x720)", store_.get().self_timer_s,
                 store_.get().split ? "on" : "off", store_.get().output.c_str());
    return r;
}

void Controller::settings_open()
{
    if (!settings_audio_) settings_audio_ = make_audio_player(store_.get().output); /* lists the outputs (Vinyl's chooser) */
}

void Controller::settings_close()
{
    if (settings_audio_) settings_audio_->shutdown();
    settings_audio_.reset();
}

std::vector<AudioOutputRow> Controller::output_rows() const
{
    return settings_audio_ ? settings_audio_->output_rows() : std::vector<AudioOutputRow>();
}

void Controller::set_output(const std::string &key)
{
    if (settings_audio_) settings_audio_->set_output(key);
    Settings s = store_.get();
    s.output = key == "auto" ? std::string() : key; /* "" = Automatic */
    settings_apply(s);
}

/* ------------------------------------------------------------------------------------------------ the choosers (0.1.2) */

net::NetCamera *Controller::net_camera_of(const CaptureStatus &cam) const
{
    if (!router_ || !net::is_net_path(cam.device)) return nullptr;
    return router_->camera(cam.device);
}

NetMic Controller::net_mic_of(const CaptureStatus &cam) const
{
    NetMic m;
    net::NetCamera *nc = net_camera_of(cam);
    if (!nc && scene_net_on_ && !net::net_id_of_key(cam.key).empty() && !net::is_net_path(cam.device)) {
        /* 0.9.0 (066 V8): the scenes' network camera has its microphone too (listed; nothing opens it) */
        m.found = true;
        m.path = cam.device;
        m.name = camera_label_of(cam.key);
        if (m.name.empty())
            for (const CameraEntry &e : net_->entries())
                if (e.key == cam.key) m.name = e.label;
        m.rate = 16000;
        if (const net::SceneCam *sc = net::scene_cam_of_key(scene_net_, cam.key)) m.camera_network = net_on_camera_network(net::scene_cam_info(*sc).mode);
        return m;
    }
    if (!nc) return m;
    const net::NetCamStatus ns = nc->status();
    m.found = ns.info.audio;
    m.camera_network = net_on_camera_network(ns.info.mode); /* 0.9.1 */
    m.path = cam.device;
    m.name = cam.key.empty() ? std::string() : camera_label_of(cam.key);
    if (m.name.empty() && net_ && !cam.key.empty()) /* the pick list not read yet: the saved camera's name */
        for (const CameraEntry &e : net_->entries())
            if (e.key == cam.key) m.name = e.label;
    if (m.name.empty()) m.name = ns.info.name;
    if (ns.info.audio_rate > 0) m.rate = ns.info.audio_rate;
    return m;
}

Notice Controller::net_rec_end_notice() const
{
    if (!rec_ || !rec_->net) return Notice();
    NetFacts ns = net_facts_of(pipe_->camera());
    if (!rec_->net_name.empty()) ns.name = rec_->net_name;
    if (ns.last == net::NetEvent::Restarted || (ns.last == net::NetEvent::Ended && ns.end_reason == "reboot"))
        return net_rec_notice(NetRecToast::Restarted, rec_->net_name);
    if (ns.last == net::NetEvent::Gone)
        return net_rec_notice(NetRecToast::Away, rec_->net_name, std::max(1, (cfg_.net_rec_hold_ms + 500) / 1000));
    return net_loss_notice(ns); /* 066 V8: END stop, token_changed, a refusal in their own words */
}

NetFacts Controller::net_facts_of(const CaptureStatus &cam) const
{
    NetFacts f;
    std::string key = cam.key;
    const bool live = cam.state == CamState::Streaming || cam.state == CamState::Turned || cam.state == CamState::Lost;
    if (net::net_id_of_key(key).empty() && !live) key = store_.get().camera_id; /* the camera being opened */
    if (net::net_id_of_key(key).empty()) return f;
    if (!live && !net_->is_saved(key)) return f;
    f.net = true;
    f.key = key;
    f.name = camera_label_of(key);
    int bars = 0;
    bool row_ap = false; /* 0.9.1: its row says Camera network (the last check's /info) */
    for (const CameraEntry &e : net_->entries())
        if (e.key == key) {
            if (f.name.empty()) f.name = e.label;
            bars = e.bars;
            row_ap = e.net == NetRowState::CameraNetwork;
        }
    if (net::NetCamera *nc = net_camera_of(cam)) {
        const net::NetCamStatus st = nc->status();
        f.have_link = true;
        f.link = st.link;
        f.last = st.last;
        f.any_event = st.any_event;
        f.end_reason = st.end_reason;
        f.held_ms = st.held_ms;
        f.last_hold_ms = st.last_hold_ms;
        f.holds = st.holds;
        f.stats = st.stats;
        f.info = st.info;
        f.have_info = !st.info.id.empty();
        if (f.name.empty()) f.name = st.info.name;
    } else if (scene_net_on_ && !net::net_id_of_key(cam.key).empty() && !net::is_net_path(cam.device)) {
        /* the scenes' stand-in: the fake camera played it (also while Settings has released it) */
        const SceneLink &l = scene_link_;
        f.have_link = true;
        f.link = l.link;
        f.last = l.last;
        f.any_event = l.any_event;
        f.end_reason = l.end_reason;
        f.held_ms = l.link == net::NetLink::Held ? std::max<std::int64_t>(0, mono_ms() - l.held_since) : 0;
        f.last_hold_ms = l.last_hold_ms;
        f.holds = l.holds;
        f.stats.skipped = l.skipped;
        if (const net::SceneCam *sc = net::scene_cam_of_key(scene_net_, key)) {
            f.info = net::scene_cam_info(*sc);
            f.have_info = true;
            f.stats.rssi = sc->state == "ap" ? -1 : sc->rssi;
            f.stats.temp = sc->temp;
            /* the rate a camera makes at this size over Wi-Fi, and the firmware's measured stream (README F1: XGA 4.5 Mbit/s) */
            for (const net::NetSize &z : f.info.sizes)
                if (z.w == cam.mode.w && z.h == cam.mode.h) f.stats.fps = net_rate_estimate(z.fps_max, f.info.fps_cap);
            f.stats.mbps = f.stats.fps > 0 ? 4.5 : -1;
        }
    }
    /* 0.9.1: the camera network by the explicit mode (net_on_camera_network): the stream's /info, else the pick list's state */
    f.camera_network = f.have_info ? net_on_camera_network(f.info.mode) : row_ap;
    if (f.stats.rssi < -1 && f.stats.rssi > -127) bars = net::rssi_bars(static_cast<int>(f.stats.rssi)); /* -1: absent */
    f.bars = f.camera_network ? 0 : bars;
    if (f.name.empty()) f.name = "Network camera";
    return f;
}

void Controller::scene_link_step(const CaptureStatus &cam, std::int64_t now_ms)
{
    (void)now_ms;
    if (!scene_net_on_) return;
    /* the camera came back after an end (a replug in the script): its link streams again */
    if (scene_link_.link == net::NetLink::Gone && cam.state == CamState::Streaming) scene_link_.link = net::NetLink::Streaming;
}

MicCard Controller::camera_mic_card(const CaptureStatus &cam) const
{
    if (net::is_net_path(cam.device)) return MicCard(); /* 0.9.0: a network camera's microphone is net_mic_of()'s */
    return fake_ ? camera_mic_by_port(*alsa_, cam.id.devpath)
                 : camera_mic(cfg_.sys_root, usb_device_dir(cfg_.sys_root, video_name_of(cam.device)));
}

std::vector<SoundRow> Controller::sound_rows() const
{
    return vhs::sound_rows(*alsa_, store_.get().sound_input, camera_mic_card(pipe_->camera()));
}

std::string Controller::current_camera_key() const
{
    return pipe_->camera().key;
}

std::string Controller::camera_label_of(const std::string &key) const
{
    for (const CameraEntry &e : cams_)
        if (e.key == key) return e.label;
    return std::string();
}

void Controller::adopt_camera_sizes(const std::string &key)
{
    /* photo_size / video_size mirror the camera in use (Settings rows, the file): the entry of that camera, else (some camera
     * has entries) nothing stored = the best mode, else the one global pair of 0.1.1 stays */
    const std::string left = cur_key_;
    cur_key_ = key;
    Settings s = store_.get();
    if (s.camera_sizes.empty() && !left.empty() && left != key) s.set_sizes(left, s.photo_size, s.video_size); /* 0.1.1's pair */
    if (!s.camera_sizes.empty()) {
        const Settings::CameraSizes *c = s.sizes_of(key);
        s.photo_size = c ? c->photo : Size();
        s.video_size = c ? c->video : Size();
    }
    if (s != store_.get()) store_.set(s);
    std::lock_guard<std::mutex> lock(sel_m_);
    sel_settings_ = store_.get();
}

void Controller::refresh_cameras()
{
    std::vector<CameraEntry> now = finder_->list();
    const CaptureStatus cam = pipe_->camera();
    if (!cam.key.empty() && (cam.state == CamState::Streaming || cam.state == CamState::Turned || (fake_ && !bus_))) {
        bool have = false;
        for (const CameraEntry &e : now) have = have || e.key == cam.key;
        if (!have) { /* the open camera could not be asked while it streams: keep it in the list */
            CameraEntry e;
            e.key = cam.key;
            e.name = e.label = readable_camera_name(!cam.id.product.empty() ? cam.id.product : cam.card);
            e.path = cam.device;
            now.push_back(e);
        }
    }
    cams_ = now;
    cams_at_ms_ = mono_ms();
}

void Controller::scan_cameras_step(std::int64_t now_ms, bool want)
{
    (void)now_ms;
    if (cams_job_.valid()) {
        if (cams_job_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        std::vector<CameraEntry> now = cams_job_.get();
        const CaptureStatus cam = pipe_->camera();
        if (!cam.key.empty() && (cam.state == CamState::Streaming || cam.state == CamState::Turned)) {
            bool have = false;
            for (const CameraEntry &e : now) have = have || e.key == cam.key;
            if (!have) {
                CameraEntry e;
                e.key = cam.key;
                e.name = e.label = readable_camera_name(!cam.id.product.empty() ? cam.id.product : cam.card);
                e.path = cam.device;
                now.push_back(e);
            }
        }
        cams_ = now;
        cams_at_ms_ = mono_ms();
        return;
    }
    if (!want) return;
    const std::int64_t t = mono_ms();
    if (cams_at_ms_ != 0 && t - cams_at_ms_ < 3000) return;
    cams_at_ms_ = t; /* the next scan not before 3 s from now, whatever this one takes */
    CameraFinder *f = finder_.get();
    cams_job_ = std::async(std::launch::async, [f] { return f->list(); });
}

bool Controller::select_camera(const std::string &key)
{
    if (rec_ || timer_.active()) {
        notices_.push(Notice{rec_ ? "Stop the recording to change the camera." : "Cancel the self-timer to change the camera.", false});
        return false;
    }
    if (timelapse_busy()) { /* 0.6.0 */
        notices_.push(Notice{kNoticeTlCamera, false});
        return false;
    }
    if (cams_.empty()) refresh_cameras();
    std::string label;
    bool found = false;
    for (const CameraEntry &e : cams_) {
        if (e.key != key) continue;
        found = true;
        label = e.label;
    }
    if (!found) return false;
    if (key == store_.get().camera_id && key == pipe_->camera().key) return true;
    Settings s = store_.get();
    s.camera_id = key;
    s.camera_name = label;
    store_.set(s);
    told_wanted_.clear();
    switch_to_ = key; /* the old camera streams until the reopen: it must not become the remembered one again */
    switch_at_ms_ = mono_ms();
    switch_gen_ = pipe_->camera().gen; /* 0.9.1: the outcome is a later streaming session's */
    finder_->prefer(key);
    adopt_camera_sizes(key);
    std::fprintf(stderr, "[vhs] camera: switch to %s (%s)\n", label.c_str(), key.c_str());
    if (pipe_->running()) pipe_->capture().reopen(); /* closed cleanly, opened again on the finder's pick */
    return true;
}

bool Controller::next_camera()
{
    refresh_cameras();
    /* 0.9.0: the cameras that are there (USB, and network cameras last reached) */
    std::vector<CameraEntry> there;
    for (const CameraEntry &e : cams_)
        if (e.usable() || e.key == pipe_->camera().key) there.push_back(e);
    if (there.size() < 2) return false;
    const std::string cur = pipe_->camera().key;
    std::size_t i = 0;
    for (std::size_t k = 0; k < there.size(); ++k)
        if (there[k].key == cur) i = k;
    return select_camera(there[(i + 1) % there.size()].key);
}

/* ------------------------------------------------------------------------------------------------ the review */

void Controller::review_open(int box_w, int box_h, const std::string &start)
{
    review_start_ = start;
    review_ = ReviewView();
    review_.open = true;
    review_box_w_ = box_w;
    review_box_h_ = box_h;
    review_pic_.reset();
    review_list_.clear();
    review_list();
}

void Controller::review_list()
{
    review_.loading = true;
    const std::string folder = folder_;
    const std::uint64_t req = ++review_req_;
    worker_.post([this, folder, req]() -> std::function<void()> {
        auto list = std::make_shared<std::vector<PhotoEntry>>(list_photos(posix_file_ops(), folder));
        return [this, list, req] {
            if (req != review_req_ || !review_.open) return;
            review_list_ = *list;
            review_.count = static_cast<int>(review_list_.size());
            if (!review_start_.empty()) { /* opened from the Scenes page: at that photo */
                for (std::size_t i = 0; i < review_list_.size(); ++i)
                    if (review_list_[i].name == review_start_) review_.index = static_cast<int>(i);
                review_start_.clear();
            }
            review_.index = std::min(review_.index, std::max(0, review_.count - 1));
            review_.loading = false;
            review_decode();
        };
    });
}

void Controller::review_decode()
{
    if (review_list_.empty()) {
        review_.name.clear();
        review_.meta.clear();
        review_pic_.reset();
        ++review_.picture_gen;
        return;
    }
    const PhotoEntry e = review_list_[static_cast<std::size_t>(review_.index)];
    review_.name = e.name;
    review_.loading = true;
    const std::uint64_t req = ++review_req_;
    const int bw = review_box_w_, bh = review_box_h_;
    const PixFmt fmt = cfg_.fmt;
    const bool utc = cfg_.utc;
    worker_.post([this, e, req, bw, bh, fmt, utc]() -> std::function<void()> {
        std::string bytes;
        auto pic = std::make_shared<Picture>();
        std::string err;
        bool ok = read_small_file(posix_file_ops(), e.path, bytes, 64u << 20) == 0 &&
                  decode_jpeg_fit(reinterpret_cast<const std::uint8_t *>(bytes.data()), bytes.size(), bw, bh, fmt, *pic, &err);
        const std::string meta = ok ? photo_meta(pic->mode.w, pic->mode.h, e.size, e.mtime, utc) : std::string();
        if (!ok) std::fprintf(stderr, "[vhs] review: %s: %s\n", e.path.c_str(), err.empty() ? "cannot read" : err.c_str());
        return [this, pic, ok, meta, req] {
            if (req != review_req_ || !review_.open) return;
            review_.loading = false;
            review_pic_ = ok ? pic : nullptr;
            review_.meta = meta;
            ++review_.picture_gen;
        };
    });
}

void Controller::review_move(int delta)
{
    if (!review_.open || review_list_.empty()) return;
    const int n = static_cast<int>(review_list_.size());
    const int i = std::max(0, std::min(n - 1, review_.index + delta));
    if (i == review_.index) return;
    review_.index = i;
    review_decode();
}

void Controller::review_delete()
{
    if (!review_.open || review_list_.empty()) return;
    const std::string name = review_list_[static_cast<std::size_t>(review_.index)].name;
    const std::string folder = folder_, cache = cache_dir_;
    const std::uint64_t req = ++review_req_;
    review_.loading = true;
    worker_.post([this, folder, cache, name, req]() -> std::function<void()> {
        std::string why;
        const int r = delete_scene(posix_file_ops(), folder, name, why); /* a locked photo is refused */
        if (r == 0) thumb_remove(posix_file_ops(), cache, name);
        std::fprintf(stderr, "[vhs] review: delete %s: %s\n", name.c_str(), r == 0 ? "done" : why.c_str());
        return [this, req, r, why] {
            if (r != 0) notices_.push(Notice{std::string(kNoticeNotDeleted) + why + ".", false});
            recount();
            if (req != review_req_ || !review_.open) return;
            review_list(); /* the list again; the index stays (the next older photo), clamped */
        };
    });
}

void Controller::review_close()
{
    review_ = ReviewView();
    review_list_.clear();
    review_pic_.reset();
    ++review_req_;
}

ReviewView Controller::review() const
{
    return review_;
}

void Controller::dismiss_notice(std::int64_t now_ms)
{
    notices_.dismiss(now_ms);
}

void Controller::push_notice(const Notice &n)
{
    notices_.push(n);
}

} // namespace vhs
