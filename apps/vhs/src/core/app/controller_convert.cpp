/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the Controller's part of the convert queue (see controller.hpp, core/convert/service.hpp). The service has its own
 * thread; this file wires it to the board (the real thermal zone, the launcher's battery facts, statvfs, libavcodec through the engine, or
 * the scenes' fakes), makes the picker's model out of a scene of the list, queues, lays the queue's state over the scenes list and turns
 * the service's events into toasts (through the launcher's own toast while VHS is hidden).
 */
#include "controller.hpp"

#include "convert/env.hpp"
#include "launcher/launcher_link.hpp"
#include "record/av_libs.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/thumbs.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <sstream>

namespace vhs {

namespace {

std::string queue_file_for(const ControllerConfig &cfg)
{
    if (!cfg.persist) return std::string();
    const std::string sp = cfg.settings_path.empty() ? settings_path() : cfg.settings_path;
    const std::size_t s = sp.find_last_of('/');
    return (s == std::string::npos ? std::string(".") : sp.substr(0, s)) + "/queue.json";
}

} // namespace

void Controller::convert_init()
{
    const bool fake = cfg_.fake;
    ServiceConfig sc;
    sc.ops = &posix_file_ops();
    sc.folder = folder_;
    sc.queue_path = queue_file_for(cfg_);
    conv_board_.cls = profile_.cls;
    conv_board_.hw_h264 = profile_.hw_h264;
    if (fake) {
        conv_fakes_ = std::make_unique<ConvertFakes>();
        ConvertFakes &f = *conv_fakes_;
        f.script.total_frames = 1000;
        f.script.step_sleep_ms = 2;
        std::stringstream ss(cfg_.fake_convert);
        std::string item;
        while (std::getline(ss, item, ',')) {
            const std::size_t eq = item.find('=');
            const std::string k = eq == std::string::npos ? item : item.substr(0, eq), v = eq == std::string::npos ? std::string() : item.substr(eq + 1);
            if (k == "total") f.script.total_frames = std::max(1, std::atoi(v.c_str()));
            else if (k == "hold") f.script.hold_at = std::atoi(v.c_str());
            else if (k == "sleep") f.script.step_sleep_ms = std::max(0, std::atoi(v.c_str()));
            else if (k == "fail") f.script.fail_at = std::atoi(v.c_str());
            else if (k == "open_delay") f.script.open_delay_ms = std::max(0, std::atoi(v.c_str()));
            else if (k == "temp") f.thermal.c = std::atoi(v.c_str());
            else if (k == "power") {
                f.power.battery = true;
                f.power.s = static_cast<int>(v == "battery" ? PowerState::Battery : PowerState::Mains);
            } else if (k == "nobattery") {
                f.power.battery = false;
            } else if (k == "disk") f.disk.free = std::atoll(v.c_str());
            else if (k == "full") f.script.disk_full_at = std::atoi(v.c_str());
            else if (k == "size") f.script.result_bytes = static_cast<std::uint64_t>(std::atoll(v.c_str()));
            else if (k == "dur") f.dur_s = std::max(0, std::atoi(v.c_str()));
            else if (k == "src") std::sscanf(v.c_str(), "%dx%d", &f.src_w, &f.src_h);
            else if (k == "caps") {
                f.caps_set = true;
                f.x265 = v.find("x265") != std::string::npos;
                f.av1 = v.find("av1") != std::string::npos;
            } else if (k == "seed") { /* Hike:closed:45:1280x720|Sunset:wait */
                std::stringstream ps(v);
                std::string one;
                while (std::getline(ps, one, '|')) {
                    ConvertFakes::Seed s;
                    std::stringstream fs(one);
                    std::string part;
                    int n = 0;
                    while (std::getline(fs, part, ':')) {
                        if (n == 0) s.name = part;
                        else if (n == 1) s.state = part;
                        else if (n == 2) s.minutes = std::max(1, std::atoi(part.c_str()));
                        else if (n == 3) std::sscanf(part.c_str(), "%dx%d", &s.w, &s.h);
                        ++n;
                    }
                    if (!s.name.empty()) f.seeds.push_back(s);
                }
            }
        }
        conv_factory_ = std::make_unique<FakeEngineFactory>(f.script);
        sc.factory = conv_factory_.get();
        sc.thermal = &f.thermal;
        sc.power = &f.power;
        sc.disk = &f.disk;
        if (f.caps_set) {
            conv_board_.x265 = f.x265;
            conv_board_.av1 = f.av1;
            conv_caps_known_ = true;
        }
    } else {
        conv_factory_ = make_libav_factory();
        conv_thermal_ = std::make_unique<SysThermal>();
        conv_power_ = std::make_unique<FactsPower>([] {
            const LauncherStatus st = shared_launcher_link().status();
            FactsPower::Reading r;
            r.battery = st.facts.battery;
            r.state = st.facts.battery_state;
            return r;
        });
        conv_disk_ = std::make_unique<StatvfsDisk>(posix_file_ops());
        sc.factory = conv_factory_.get();
        sc.thermal = conv_thermal_.get();
        sc.power = conv_power_.get();
        sc.disk = conv_disk_.get();
        const AvLibs *forced = cfg_.av;
        sc.av = [forced]() -> const AvLibs * { return forced ? forced : real_av_libs(nullptr); };
        sc.verify = [forced](const std::string &s, const std::string &o) {
            const AvLibs *av = forced ? forced : real_av_libs(nullptr);
            VerifyResult v;
            if (!av) {
                v.why = "FFmpeg is missing";
                return v;
            }
            return verify_result(*av, s, o);
        };
    }
    if (fake) sc.verify = [](const std::string &, const std::string &) {
        VerifyResult v;
        v.ok = true;
        return v;
    };
    /* a queue that holds a job with H.265 or AV1 needs the encoders known before the service starts (the target is not offered otherwise) */
    if (!fake && !sc.queue_path.empty()) {
        std::string text;
        if (read_small_file(posix_file_ops(), sc.queue_path, text, 1u << 20) == 0 && (text.find("h265:") != std::string::npos || text.find("av1:") != std::string::npos))
            (void)convert_board();
    }
    sc.board = conv_board_;
    convert_ = std::make_unique<ConvertService>(sc);
    /* the scenes' seeded jobs, before the worker starts: "closed" ones were running when VHS closed */
    if (fake && !conv_fakes_->seeds.empty()) {
        Queue q(conv_board_);
        const Target def = board_default_target(conv_board_);
        for (const ConvertFakes::Seed &s : conv_fakes_->seeds) {
            JobSpec js;
            js.folder = folder_;
            js.name = s.name + "_000_nodate.mkv";
            js.label = s.name;
            js.target_id = def.id;
            js.src_codec = "MJPEG";
            js.src_w = s.w;
            js.src_h = s.h;
            js.src_ms = static_cast<std::int64_t>(s.minutes) * 60000;
            const std::uint32_t id = q.add(js, js.name.substr(0, js.name.size() - 4) + "-h264.mp4");
            if (s.state == "failed") q.on_failed(id, "not enough space");
            else if (s.state == "paused") q.pause(id);
            else if (s.state == "closed") q.on_started(id);
        }
        convert_->load_text(q.to_json());
    }
    convert_->set_only_charging(store_.get().convert_only_charging); /* Settings > Only while charging, from the file */
    convert_->start();
}

bool Controller::convert_find(const std::string &scene_name, const SceneRow *&row) const
{
    for (const SceneRow &r : all_rows_)
        if (r.e.name == scene_name) {
            row = &r;
            return true;
        }
    return false;
}

ConvertBoard Controller::convert_board()
{
    if (!conv_caps_known_) {
        conv_caps_known_ = true;
        std::string why;
        const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
        if (av) {
            conv_board_.x265 = av->find_encoder_by_name("libx265") != nullptr;
            conv_board_.av1 = av->find_encoder_by_name("libsvtav1") != nullptr;
        }
        std::fprintf(stderr, "[vhs] convert: encoders in FFmpeg: x264 %s, x265 %s, SVT-AV1 %s%s\n", "yes", conv_board_.x265 ? "yes" : "no",
                     conv_board_.av1 ? "yes" : "no", av ? "" : (" (FFmpeg did not load: " + why + ")").c_str());
        if (convert_) convert_->set_board(conv_board_);
    }
    return conv_board_;
}

ConvSource Controller::conv_source(const SceneRow &r) const
{
    ConvSource s;
    s.name = r.e.name;
    s.label = r.label;
    s.codec = r.e.meta.codec;
    s.w = r.e.meta.w;
    s.h = r.e.meta.h;
    s.duration_ms = r.e.meta.duration_ms > 0 ? r.e.meta.duration_ms : 0;
    s.bytes = r.e.size;
    s.locked = r.e.locked;
    if (conv_fakes_) { /* the scenes' facts: the demo movies are 10 s of 1280x720 */
        if (conv_fakes_->dur_s > 0) s.duration_ms = static_cast<std::int64_t>(conv_fakes_->dur_s) * 1000;
        if (conv_fakes_->src_w > 0) {
            s.w = conv_fakes_->src_w;
            s.h = conv_fakes_->src_h;
        }
    }
    return s;
}

bool Controller::convert_available(const std::string &scene_name)
{
    const SceneRow *r = nullptr;
    if (!convert_find(scene_name, r) || r->e.kind != SceneKind::Movie || !r->e.meta.ok || r->e.meta.w <= 0) return false;
    return !offered_targets(convert_board(), conv_source(*r)).empty();
}

PickerModel Controller::convert_picker(const std::string &scene_name, int target, Speed speed, bool replace, bool closes_with_esc)
{
    PickerInput in;
    in.board = convert_board();
    const SceneRow *r = nullptr;
    if (convert_find(scene_name, r)) in.src = conv_source(*r);
    in.setting = store_.get().convert_to;
    in.target = target;
    in.speed = speed;
    in.replace = replace;
    in.on_battery = convert_on_battery();
    in.free_bytes = conv_fakes_ ? conv_fakes_->disk.free.load() : static_cast<std::int64_t>(free_bytes(folder_));
    in.background_note = closes_with_esc && !store_.get().convert_note_seen;
    return picker_model(in);
}

void Controller::convert_note_seen()
{
    Settings s = store_.get();
    if (s.convert_note_seen) return;
    s.convert_note_seen = true;
    store_.set(s);
}

bool Controller::convert_start(const std::string &scene_name, int target, Speed speed, bool replace)
{
    const SceneRow *r = nullptr;
    if (!convert_find(scene_name, r) || !convert_) return false;
    const PickerModel m = convert_picker(scene_name, target, speed, replace, false);
    if (!m.can_convert || m.chosen < 0) {
        if (!m.blocked.empty()) notices_.push(Notice{m.blocked, false});
        return false;
    }
    JobSpec js;
    js.folder = folder_;
    js.name = scene_name;
    js.label = r->label;
    js.target_id = m.rows[static_cast<std::size_t>(m.chosen)].target.id;
    const ConvSource cs = conv_source(*r);
    js.src_codec = cs.codec;
    js.src_w = cs.w;
    js.src_h = cs.h;
    js.src_ms = cs.duration_ms;
    js.fast = m.speed == Speed::Fast;
    js.replace = m.replace;
    std::string why;
    const std::uint32_t id = convert_->add(js, &why);
    if (id == 0) {
        notices_.push(Notice{why.empty() ? std::string("Not queued.") : why, false});
        return false;
    }
    std::fprintf(stderr, "[vhs] convert: queued %s as %s (%s, %s)\n", scene_name.c_str(), js.target_id.c_str(), js.fast ? "fast" : "background",
                 js.replace ? "replace original" : "keep both");
    conv_gen_ = 0; /* the Scenes list shows it at the next step */
    return true;
}

ConvertView Controller::convert_view()
{
    ConvertView v;
    if (!convert_) return v;
    const ServiceView sv = convert_->view();
    const ConvertBoard b = convert_->board();
    v.any_active = sv.any_active;
    v.gen = sv.gen;
    bool fast = false;
    for (const Job &j : sv.jobs) {
        ConvertRow r;
        r.id = j.id;
        r.name = j.spec.label.empty() ? j.spec.name : j.spec.label;
        const JobLine l = job_line(j, b);
        r.head = l.head;
        r.tail = l.tail;
        r.target = job_target_label(j, b);
        r.permille = j.permille;
        r.running = j.state == JobState::Running && j.hold == Hold::None;
        r.held = j.hold != Hold::None && j.hold != Hold::Closed && j.hold != Hold::User ? true : j.hold == Hold::Closed;
        r.user_paused = j.user_paused;
        r.started = j.state == JobState::Running;
        r.failed = j.state == JobState::Failed;
        r.fast = j.spec.fast;
        r.source = j.spec.name;
        if (j.state == JobState::Running) fast = j.spec.fast;
        v.rows.push_back(r);
    }
    if (fast_offered(b)) v.speed_note = fast ? "Fast: on" : "Fast: off";
    return v;
}

bool Controller::convert_pause(std::uint32_t id) { return convert_ && convert_->pause(id); }
bool Controller::convert_resume(std::uint32_t id) { return convert_ && convert_->resume(id); }
bool Controller::convert_cancel(std::uint32_t id)
{
    const bool r = convert_ && convert_->cancel(id);
    conv_gen_ = 0;
    return r;
}
void Controller::convert_pause_all()
{
    if (convert_) convert_->pause_all();
}
void Controller::convert_resume_all()
{
    if (convert_) convert_->resume_all();
}

bool Controller::convert_battery_board()
{
    if (conv_fakes_) return conv_fakes_->power.has_battery();
    return conv_power_ && conv_power_->has_battery();
}

bool Controller::convert_on_battery()
{
    if (conv_fakes_) return conv_fakes_->power.has_battery() && conv_fakes_->power.state() == PowerState::Battery;
    return conv_power_ && conv_power_->has_battery() && conv_power_->state() == PowerState::Battery;
}

std::vector<SettingsTargetRow> Controller::convert_settings_rows()
{
    return settings_target_rows(convert_board(), store_.get().convert_to);
}

std::string Controller::convert_value_text()
{
    const ConvertBoard b = convert_board();
    Target t;
    if (!store_.get().convert_to.empty() && parse_target_id(store_.get().convert_to, b, t)) return t.label();
    return board_default_target(b).label();
}

void Controller::set_convert_target(const std::string &id)
{
    Settings s = store_.get();
    Target t;
    s.convert_to = (!id.empty() && parse_target_id(id, convert_board(), t) && id != board_default_target(convert_board()).id) ? id : std::string();
    store_.set(s);
}

void Controller::set_convert_only_charging(bool on)
{
    Settings s = store_.get();
    s.convert_only_charging = on;
    store_.set(s);
    if (convert_) convert_->set_only_charging(on);
}

/* ------------------------------------------------------------------------------------------------ the queue over the scenes list */

void Controller::convert_overlay(std::vector<SceneRow> &rows, int &queue_jobs)
{
    queue_jobs = 0;
    if (!convert_) return;
    const ServiceView sv = convert_->view();
    std::map<std::string, const Job *> by_name;
    for (const Job &j : sv.jobs)
        if (j.spec.folder == folder_) by_name[j.spec.name] = &j;
    for (const Job &j : sv.jobs)
        if (j.state != JobState::Failed) ++queue_jobs;
    for (SceneRow &r : rows) {
        const auto it = by_name.find(r.e.name);
        if (it == by_name.end()) continue;
        const Job &j = *it->second;
        r.converting = true;
        r.conv = scene_row_state(j);
        r.conv_permille = j.state == JobState::Running ? j.permille : 0;
        r.conv_running = j.state == JobState::Running && j.hold == Hold::None;
        r.conv_held = j.hold != Hold::None && j.hold != Hold::Closed;
        r.conv_failed = j.state == JobState::Failed;
    }
}

void Controller::convert_pump(bool hidden)
{
    if (!convert_) return;
    bool rescan = false;
    for (const ServiceEvent &e : convert_->take_events()) {
        const EventNotice n = event_notice(e);
        if (hidden) {
            shared_launcher_link().request_async("toast " + n.text);
        } else {
            notices_.push(Notice{n.text, n.red});
        }
        if (e.kind == ServiceEvent::Done || e.kind == ServiceEvent::DoneReplaced || e.kind == ServiceEvent::DoneKeptLocked) rescan = true;
        if (e.kind == ServiceEvent::DoneReplaced && !e.replaced.empty()) {
            const std::string cache = cache_dir_;
            const std::string gone = e.replaced;
            worker_.post([cache, gone]() -> std::function<void()> {
                thumb_remove(posix_file_ops(), cache, gone);
                MetaCache mc;
                mc.load(posix_file_ops(), cache + "/index.json");
                mc.erase(gone);
                mc.save(posix_file_ops());
                return nullptr;
            });
        }
        std::fprintf(stderr, "[vhs] convert: %s\n", n.text.c_str());
    }
    if (rescan) conv_rescan_ = true; /* a result that came while VHS was hidden is picked up when it is shown (design QA D-66) */
    if (hidden) return;
    if (conv_rescan_) {
        conv_rescan_ = false;
        if (scenes_.open) scenes_scan();
        else recount();
    }
    const std::uint64_t g = convert_->generation();
    if (g != conv_gen_) {
        conv_gen_ = g;
        if (scenes_.open) scenes_filter_rows();
    }
}

void Controller::convert_hidden_tick()
{
    convert_pump(true);
}

} // namespace vhs
