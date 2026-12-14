/*
 * SPDX-License-Identifier: MIT
 *
 * VHS settings (see settings.hpp).
 */
#include "settings.hpp"

#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "timelapse/timelapse.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace vhs {

bool Settings::operator==(const Settings &o) const
{
    return folder == o.folder && prefix == o.prefix && have_photo_mode == o.have_photo_mode &&
           (!have_photo_mode || photo_mode == o.photo_mode) && photo_size == o.photo_size && video_size == o.video_size &&
           self_timer_s == o.self_timer_s && split == o.split && output == o.output && split_mib == o.split_mib &&
           min_free_mb == o.min_free_mb && camera_id == o.camera_id && camera_name == o.camera_name &&
           camera_sizes == o.camera_sizes && sound_input == o.sound_input && format == o.format && format_hint == o.format_hint &&
           mic_gain_db == o.mic_gain_db && mic_mute == o.mic_mute && mic_low_cut == o.mic_low_cut && mic_limiter == o.mic_limiter &&
           mic_levels == o.mic_levels && convert_to == o.convert_to && convert_only_charging == o.convert_only_charging &&
           convert_note_seen == o.convert_note_seen && timelapse_interval_s == o.timelapse_interval_s &&
           timelapse_stop == o.timelapse_stop && timelapse_lock == o.timelapse_lock && timelapse_keep == o.timelapse_keep &&
           capture_mode == o.capture_mode && timelapse_screen_off == o.timelapse_screen_off;
}

std::string capture_mode_valid(const std::string &v)
{
    if (v == kCaptureModeVideo || v == kCaptureModeTimelapse) return v;
    return std::string();
}

const Settings::CameraSizes *Settings::sizes_of(const std::string &key) const
{
    for (const CameraSizes &c : camera_sizes)
        if (c.key == key) return &c;
    return nullptr;
}

const Settings::MicLevel *Settings::level_of(const std::string &input) const
{
    for (const MicLevel &m : mic_levels)
        if (m.input == input) return &m;
    return nullptr;
}

void Settings::set_level(const std::string &input, int percent)
{
    if (input.empty()) return;
    for (std::size_t i = 0; i < mic_levels.size(); ++i) {
        if (mic_levels[i].input != input) continue;
        if (percent < 0) mic_levels.erase(mic_levels.begin() + static_cast<std::ptrdiff_t>(i));
        else mic_levels[i].percent = percent;
        return;
    }
    if (percent < 0) return;
    mic_levels.push_back(MicLevel{input, percent});
    if (mic_levels.size() > 16) mic_levels.erase(mic_levels.begin());
}

void Settings::set_sizes(const std::string &key, const Size &photo, const Size &video)
{
    if (key.empty()) return;
    for (std::size_t i = 0; i < camera_sizes.size(); ++i) {
        if (camera_sizes[i].key != key) continue;
        if (!photo.valid() && !video.valid()) camera_sizes.erase(camera_sizes.begin() + static_cast<std::ptrdiff_t>(i));
        else {
            camera_sizes[i].photo = photo;
            camera_sizes[i].video = video;
        }
        return;
    }
    if (!photo.valid() && !video.valid()) return;
    CameraSizes c;
    c.key = key;
    c.photo = photo;
    c.video = video;
    camera_sizes.push_back(c);
    if (camera_sizes.size() > 16) camera_sizes.erase(camera_sizes.begin()); /* the oldest goes first */
}

bool valid_prefix(const std::string &p)
{
    if (p.empty() || p.size() > 24 || p[0] == '.' || p.front() == ' ' || p.back() == ' ') return false;
    for (char c : p) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' ||
                        c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

int clamp_self_timer(int s)
{
    static const int kSteps[] = {0, 3, 5, 10};
    int best = 0;
    for (int v : kSteps)
        if (std::abs(v - s) < std::abs(best - s)) best = v;
    return best;
}

void apply_settings_overrides(Settings &s, const std::string &list)
{
    std::size_t i = 0;
    while (i <= list.size()) {
        std::size_t j = list.find(',', i);
        if (j == std::string::npos) j = list.size();
        const std::string item = list.substr(i, j - i);
        const std::size_t eq = item.find('=');
        if (eq != std::string::npos) {
            const std::string k = item.substr(0, eq), v = item.substr(eq + 1);
            if (k == "photo_mode") s.have_photo_mode = parse_photo_mode(v, s.photo_mode);
            else if (k == "photo_size") parse_size(v, s.photo_size);
            else if (k == "video_size") parse_size(v, s.video_size);
            else if (k == "self_timer_s") s.self_timer_s = clamp_self_timer(std::atoi(v.c_str()));
            else if (k == "prefix" && valid_prefix(v)) s.prefix = v;
            else if (k == "split") s.split = v == "true" || v == "1";
            else if (k == "split_mib") s.split_mib = std::max(64, std::min(4096, std::atoi(v.c_str())));       /* hidden */
            else if (k == "min_free_mb") s.min_free_mb = std::max(100, std::min(100000, std::atoi(v.c_str()))); /* hidden */
            else if (k == "sound_input") s.sound_input = v;   /* 0.1.2 */
            else if (k == "format") s.format = v;             /* 0.2.0: "h264:1280x720" (the scenes) */
            else if (k == "format_hint") s.format_hint = (v == "pending" || v == "done") ? v : std::string();
            else if (k == "mic_gain_db") s.mic_gain_db = std::max(0, std::min(24, std::atoi(v.c_str()))); /* 0.4.0 */
            else if (k == "mic_mute") s.mic_mute = v == "true" || v == "1";
            else if (k == "mic_low_cut") s.mic_low_cut = v == "true" || v == "1";
            else if (k == "mic_limiter") s.mic_limiter = v == "true" || v == "1";
            else if (k == "convert_to") s.convert_to = v;       /* 0.5.0: "h264:1280x720" (the scenes) */
            else if (k == "convert_only_charging") s.convert_only_charging = v == "true" || v == "1";
            else if (k == "convert_note_seen") s.convert_note_seen = v == "true" || v == "1";
            else if (k == "timelapse_interval_s") s.timelapse_interval_s = tl_interval_nearest(std::atoi(v.c_str())); /* 0.6.0 */
            else if (k == "timelapse_stop") s.timelapse_stop = tl_stop_valid(v) ? v : std::string(kTlStopHand);
            else if (k == "timelapse_lock") s.timelapse_lock = v == "true" || v == "1";
            else if (k == "timelapse_keep") s.timelapse_keep = v == "true" || v == "1";
            else if (k == "capture_mode") s.capture_mode = capture_mode_valid(v); /* 0.7.0: a start in that mode (the scenes) */
            else if (k == "timelapse_screen_off") s.timelapse_screen_off = v == "true" || v == "1"; /* 0.7.0 */
            else if (k == "camera_id") s.camera_id = v;       /* 0.1.2 (the scenes: a camera that is not plugged in) */
            else if (k == "camera_name") s.camera_name = v;
        }
        i = j + 1;
    }
}

std::string settings_path()
{
    if (const char *p = std::getenv("VHS_SETTINGS"))
        if (p[0]) return p;
    if (const char *x = std::getenv("XDG_CONFIG_HOME"))
        if (x[0]) return std::string(x) + "/vhs/settings.json";
    const char *home = std::getenv("HOME");
    return std::string(home && home[0] ? home : ".") + "/.config/vhs/settings.json";
}

std::string settings_to_json(const Settings &s, const json::Value *keep)
{
    json::Value v = (keep && keep->is_obj()) ? *keep : json::Value::object();
    v.set("folder", json::Value::string(s.folder));
    v.set("prefix", json::Value::string(s.prefix));
    if (s.have_photo_mode) v.set("photo_mode", json::Value::string(photo_mode_name(s.photo_mode)));
    else v.erase("photo_mode");
    if (s.photo_size.valid()) v.set("photo_size", json::Value::string(size_text(s.photo_size)));
    else v.erase("photo_size");
    if (s.video_size.valid()) v.set("video_size", json::Value::string(size_text(s.video_size)));
    else v.erase("video_size");
    v.set("self_timer_s", json::Value::number(s.self_timer_s));
    v.set("split", json::Value::boolean(s.split));
    v.set("output", json::Value::string(s.output));
    v.set("split_mib", json::Value::number(s.split_mib));
    v.set("min_free_mb", json::Value::number(s.min_free_mb));
    if (!s.camera_id.empty()) v.set("camera_id", json::Value::string(s.camera_id));
    else v.erase("camera_id");
    if (!s.camera_name.empty()) v.set("camera_name", json::Value::string(s.camera_name));
    else v.erase("camera_name");
    if (!s.sound_input.empty()) v.set("sound_input", json::Value::string(s.sound_input));
    else v.erase("sound_input");
    if (!s.format.empty()) v.set("format", json::Value::string(s.format));
    else v.erase("format");
    if (!s.format_hint.empty()) v.set("format_hint", json::Value::string(s.format_hint));
    else v.erase("format_hint");
    if (!s.convert_to.empty()) v.set("convert_to", json::Value::string(s.convert_to));
    else v.erase("convert_to");
    if (s.convert_only_charging) v.set("convert_only_charging", json::Value::boolean(true));
    else v.erase("convert_only_charging");
    if (s.convert_note_seen) v.set("convert_note_seen", json::Value::boolean(true));
    else v.erase("convert_note_seen");
    /* 0.6.0: the time-lapse keys, only when they differ from their default */
    if (s.timelapse_interval_s != kTlDefaultIntervalS) v.set("timelapse_interval_s", json::Value::number(s.timelapse_interval_s));
    else v.erase("timelapse_interval_s");
    if (s.timelapse_stop != kTlStopHand) v.set("timelapse_stop", json::Value::string(s.timelapse_stop));
    else v.erase("timelapse_stop");
    if (s.timelapse_lock) v.set("timelapse_lock", json::Value::boolean(true));
    else v.erase("timelapse_lock");
    if (s.timelapse_keep) v.set("timelapse_keep", json::Value::boolean(true));
    else v.erase("timelapse_keep");
    /* 0.7.0: Screen off during the run, only when On */
    if (s.timelapse_screen_off) v.set("timelapse_screen_off", json::Value::boolean(true));
    else v.erase("timelapse_screen_off");
    /* 0.7.0: the capture mode last chosen (state, no row): only Video and Time-lapse are written */
    if (!capture_mode_valid(s.capture_mode).empty()) v.set("capture_mode", json::Value::string(s.capture_mode));
    else v.erase("capture_mode");
    if (s.mic_gain_db != 0) v.set("mic_gain_db", json::Value::number(s.mic_gain_db));
    else v.erase("mic_gain_db");
    if (s.mic_mute) v.set("mic_mute", json::Value::boolean(true));
    else v.erase("mic_mute");
    if (s.mic_low_cut) v.set("mic_low_cut", json::Value::boolean(true));
    else v.erase("mic_low_cut");
    if (s.mic_limiter) v.set("mic_limiter", json::Value::boolean(true));
    else v.erase("mic_limiter");
    if (!s.mic_levels.empty()) {
        json::Value o = json::Value::object();
        for (const Settings::MicLevel &m : s.mic_levels) o.set(m.input, json::Value::number(m.percent));
        v.set("mic_levels", o);
    } else {
        v.erase("mic_levels");
    }
    if (!s.camera_sizes.empty()) {
        json::Value o = json::Value::object();
        for (const Settings::CameraSizes &c : s.camera_sizes) {
            json::Value e = json::Value::object();
            if (c.photo.valid()) e.set("photo", json::Value::string(size_text(c.photo)));
            if (c.video.valid()) e.set("video", json::Value::string(size_text(c.video)));
            o.set(c.key, e);
        }
        v.set("camera_sizes", o);
    } else {
        v.erase("camera_sizes");
    }
    return json::write(v);
}

bool settings_from_json(const std::string &text, Settings &out, json::Value *raw)
{
    out = Settings();
    json::Value v;
    if (!json::parse(text, v) || !v.is_obj()) {
        if (raw) *raw = json::Value::object();
        return false;
    }
    auto str = [&v](const char *k, std::string &to) {
        const json::Value *x = v.get(k);
        if (x && x->type == json::Value::Str) {
            to = x->s;
            return true;
        }
        return false;
    };
    auto num = [&v](const char *k, int lo, int hi, int &to) {
        const json::Value *x = v.get(k);
        if (x && x->type == json::Value::Num && std::isfinite(x->n))
            to = static_cast<int>(std::lround(std::min<double>(hi, std::max<double>(lo, x->n))));
    };
    std::string s;
    if (str("folder", s) && !s.empty()) out.folder = s;
    if (str("prefix", s) && valid_prefix(s)) out.prefix = s;
    if (str("photo_mode", s)) out.have_photo_mode = parse_photo_mode(s, out.photo_mode);
    if (str("photo_size", s)) parse_size(s, out.photo_size);
    if (str("video_size", s)) parse_size(s, out.video_size);
    int t = 0;
    const json::Value *st = v.get("self_timer_s");
    if (st && st->type == json::Value::Num && std::isfinite(st->n)) {
        t = static_cast<int>(std::lround(std::min(100.0, std::max(0.0, st->n))));
        out.self_timer_s = clamp_self_timer(t);
    }
    const json::Value *sp = v.get("split");
    if (sp && sp->type == json::Value::Bool) out.split = sp->b;
    str("output", out.output);
    num("split_mib", 64, 4096, out.split_mib);
    num("min_free_mb", 100, 100000, out.min_free_mb);
    str("camera_id", out.camera_id);
    str("camera_name", out.camera_name);
    if (str("sound_input", s)) out.sound_input = s;
    if (str("format", s)) out.format = s; /* validated where it is used (modes/formats.hpp) */
    if (str("format_hint", s) && (s == "pending" || s == "done")) out.format_hint = s;
    if (str("convert_to", s)) out.convert_to = s; /* validated where it is used (convert/targets.hpp) */
    if (const json::Value *x = v.get("convert_only_charging"); x && x->type == json::Value::Bool) out.convert_only_charging = x->b;
    if (const json::Value *x = v.get("convert_note_seen"); x && x->type == json::Value::Bool) out.convert_note_seen = x->b;
    /* 0.6.0: the time-lapse (a value off the list: the nearest interval; an unknown stop: By hand) */
    if (const json::Value *x = v.get("timelapse_interval_s"); x && x->type == json::Value::Num && std::isfinite(x->n))
        out.timelapse_interval_s = tl_interval_nearest(static_cast<int>(std::lround(std::min(1e6, std::max(0.0, x->n)))));
    if (str("timelapse_stop", s)) out.timelapse_stop = tl_stop_valid(s) ? s : std::string(kTlStopHand);
    if (const json::Value *x = v.get("timelapse_lock"); x && x->type == json::Value::Bool) out.timelapse_lock = x->b;
    if (const json::Value *x = v.get("timelapse_keep"); x && x->type == json::Value::Bool) out.timelapse_keep = x->b;
    if (str("capture_mode", s)) out.capture_mode = capture_mode_valid(s); /* 0.7.0: unknown = Photo */
    if (const json::Value *x = v.get("timelapse_screen_off"); x && x->type == json::Value::Bool) out.timelapse_screen_off = x->b; /* 0.7.0 */
    num("mic_gain_db", 0, 24, out.mic_gain_db);
    if (const json::Value *x = v.get("mic_mute"); x && x->type == json::Value::Bool) out.mic_mute = x->b;
    if (const json::Value *x = v.get("mic_low_cut"); x && x->type == json::Value::Bool) out.mic_low_cut = x->b;
    if (const json::Value *x = v.get("mic_limiter"); x && x->type == json::Value::Bool) out.mic_limiter = x->b;
    if (const json::Value *ml = v.get("mic_levels"); ml && ml->is_obj()) {
        for (const auto &kv : ml->obj) {
            if (kv.first.empty() || kv.second.type != json::Value::Num || !std::isfinite(kv.second.n) || out.mic_levels.size() >= 16) continue;
            out.mic_levels.push_back({kv.first, static_cast<int>(std::lround(std::min(100.0, std::max(0.0, kv.second.n))))});
        }
    }
    if (const json::Value *cs = v.get("camera_sizes"); cs && cs->is_obj()) {
        for (const auto &kv : cs->obj) {
            if (!kv.second.is_obj() || kv.first.empty() || out.camera_sizes.size() >= 16) continue;
            Settings::CameraSizes c;
            c.key = kv.first;
            if (const json::Value *x = kv.second.get("photo"); x && x->type == json::Value::Str) parse_size(x->s, c.photo);
            if (const json::Value *x = kv.second.get("video"); x && x->type == json::Value::Str) parse_size(x->s, c.video);
            if (c.photo.valid() || c.video.valid()) out.camera_sizes.push_back(c);
        }
    }
    if (raw) *raw = v;
    return true;
}

SettingsStore::SettingsStore(FileOps &ops) : ops_(ops) {}

void SettingsStore::load(const std::string &path)
{
    path_ = path;
    std::string text;
    existed_ = true;
    if (read_small_file(ops_, path, text, 1u << 16) != 0 || !settings_from_json(text, s_, &raw_)) {
        s_ = Settings();
        raw_ = json::Value::object();
        existed_ = false;
    }
}

int SettingsStore::set(const Settings &s)
{
    if (s == s_) return 1;
    s_ = s;
    if (read_only_ || path_.empty()) return 0;
    int r = make_dirs(ops_, dir_name(path_));
    if (r == 0) r = atomic_write_file(ops_, path_, settings_to_json(s_, &raw_));
    if (r == 0) {
        ++writes_;
        settings_from_json(settings_to_json(s_, &raw_), s_, &raw_);
    }
    return r;
}

} // namespace vhs
