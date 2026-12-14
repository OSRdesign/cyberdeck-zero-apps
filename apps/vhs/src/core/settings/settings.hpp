/*
 * SPDX-License-Identifier: MIT
 *
 * VHS settings (brief section 11): ~/.config/vhs/settings.json (XDG_CONFIG_HOME when set; VHS_SETTINGS names another
 * file for tests), written atomically and only when something changed, read tolerantly (a missing or damaged file means
 * the defaults; a bad value means that key's default; numbers are clamped); keys VHS does not know are kept.
 *
 *   folder        "~/VHS"
 *   prefix        "scene" (1-24 of [A-Za-z0-9 _-], no space first or last, not starting with ".")
 *   photo_mode    "instant" | "light"; absent = the SoC default (select.hpp)
 *   photo_size    "WxH" of a listed MJPEG size; absent = the largest
 *   video_size    "WxH"; absent = 1280x720
 *   self_timer_s  0, 3, 5, 10 (others move to the nearest)
 *   split         true (at 4 GiB) | false
 *   output        Vinyl's output target string, "" = Automatic
 *   split_mib     hidden, 64..4096 (4096)
 *   min_free_mb   hidden, 100..100000 (500)
 *   camera_id     the camera remembered: its stable id (identity.hpp stable_key()); the Settings > Camera choice and the
 *                 quick switch write it, a lone camera is remembered as it is plugged in
 *   camera_name   hidden, the remembered camera's name (the "not found" toast)
 *   camera_sizes  hidden (0.1.2): per camera id, {"photo": "WxH", "video": "WxH"}; photo_size / video_size above mirror the
 *                 camera in use; with no entries they are the one pair of 0.1.1 (it becomes the entry of the camera the app
 *                 leaves at the first switch)
 *   sound_input   Settings > Sound input (0.1.2): "" Automatic, "none" No sound, else Cassette's card descriptor
 *                 "name|usb by-id|vid:pid"
 *   format        Settings > Format (0.2.0): "h264:1280x720" | "mjpeg:1920x1080" (modes/formats.hpp, a landscape size); absent
 *                 = a file of 0.1.3 or a new install: the controller migrates it at the first start (a file that existed:
 *                 MJPEG copy at video_size; no file: the board default) and writes it
 *   format_hint   0.2.0: "pending" (a user of 0.1.3: the Settings page shows the hint row "Smaller files available" until
 *                 the Format page is opened or a format picked) | "done" | absent
 *   convert_to    0.5.0 (P3a): Settings > Convert to: the target the Convert picker starts with ("h264:1280x720", "h264:1920x1080",
 *                 "h265:1920x1080", "av1:1280x720"; convert/targets.hpp); absent = the board's default
 *   convert_only_charging  0.5.0: Settings > Only while charging (battery boards only): conversions wait while on battery; absent = false
 *   convert_note_seen      0.5.0 (hidden): the picker's one-time line was shown
 *   timelapse_interval_s   0.6.0 (P3b): Time-lapse > Interval in seconds (1, 2, 5, 10, 30, 60, 300, 600, 1800; another value: the
 *                          nearest); absent = 5
 *   timelapse_stop         0.6.0: Time-lapse > Stop after: "hand" | "10min" | "30min" | "60min" | "120min" | "100frames" |
 *                          "500frames" | "1000frames"; absent or unknown = "hand"
 *   timelapse_lock         0.6.0: Time-lapse > Lock exposure and colour (after the first frame); absent = false
 *   timelapse_keep         0.6.0: Time-lapse > Keep the single pictures; absent = false
 *   (the 0.6.0 keys are written only when they differ from their default, as the 0.4.0 and 0.5.0 ones)
 *   capture_mode           0.7.0 (state, no Settings row): the capture mode last chosen, "video" | "timelapse"; written when the user
 *                          changes the mode, absent for Photo; absent or unknown = Photo
 *   timelapse_screen_off   0.7.0: Time-lapse > Screen off during the run (core/screen/screen_off.hpp); written only when true;
 *                          absent = false
 *
 * M1 reads every key and writes camera_id; the Settings page (M6) writes the others. LVGL-free.
 */
#pragma once

#include "modes/select.hpp"
#include "scenes/json.hpp"

#include <string>
#include <vector>

namespace vhs {

class FileOps;

struct Settings {
    std::string folder = "~/VHS";
    std::string prefix = "scene";
    bool have_photo_mode = false;
    PhotoMode photo_mode = PhotoMode::Instant;
    Size photo_size;
    Size video_size;
    int self_timer_s = 0;
    bool split = true;
    std::string output;
    int split_mib = 4096;
    int min_free_mb = 500;
    std::string camera_id;
    std::string camera_name;
    struct CameraSizes {
        std::string key;
        Size photo, video;
        bool operator==(const CameraSizes &o) const { return key == o.key && photo == o.photo && video == o.video; }
    };
    std::vector<CameraSizes> camera_sizes;
    std::string sound_input;
    std::string format;      /* 0.2.0: the recording format's id ("" = not migrated yet) */
    std::string format_hint; /* 0.2.0: "", "pending", "done" */
    std::string convert_to;           /* 0.5.0 (P3a): Settings > Convert to, a target id ("h264:1280x720", "h265:1920x1080"); "" = the board's default */
    bool convert_only_charging = false; /* 0.5.0: Settings > Only while charging (boards with a battery) */
    bool convert_note_seen = false;   /* 0.5.0: the one-time line of the picker ("Conversions run only while VHS is open.") was shown */
    int timelapse_interval_s = 5;     /* 0.6.0 (P3b): Time-lapse > Interval, seconds (timelapse/timelapse.hpp's list) */
    std::string timelapse_stop = "hand"; /* 0.6.0: Time-lapse > Stop after ("hand", "10min" ... "1000frames") */
    bool timelapse_lock = false;      /* 0.6.0: Time-lapse > Lock exposure and colour */
    bool timelapse_keep = false;      /* 0.6.0: Time-lapse > Keep the single pictures */
    std::string capture_mode;         /* 0.7.0: the mode last chosen, "" (Photo), "video", "timelapse" (capture_mode_valid) */
    bool timelapse_screen_off = false; /* 0.7.0: Time-lapse > Screen off during the run */
    int mic_gain_db = 0;      /* 0.4.0 */
    bool mic_mute = false;
    bool mic_low_cut = false;
    bool mic_limiter = false;
    struct MicLevel {
        std::string input; /* the card descriptor (sound_descriptor()) */
        int percent = 0;
        bool operator==(const MicLevel &o) const { return input == o.input && percent == o.percent; }
    };
    std::vector<MicLevel> mic_levels;
    const MicLevel *level_of(const std::string &input) const;
    void set_level(const std::string &input, int percent); /* percent < 0 forgets it */
    const CameraSizes *sizes_of(const std::string &key) const;
    /* The sizes of `key` set (replacing its entry; dropped when both are invalid). */
    void set_sizes(const std::string &key, const Size &photo, const Size &video);
    bool operator==(const Settings &o) const;
    bool operator!=(const Settings &o) const { return !(*this == o); }
};

/* 0.7.0: the stored capture mode's words ("video", "timelapse"); anything else (Photo's "", "photo", unknown) is Photo, stored as "". */
constexpr const char *kCaptureModeVideo = "video";
constexpr const char *kCaptureModeTimelapse = "timelapse";
std::string capture_mode_valid(const std::string &v);

/* The prefix rule (brief 8, Cassette's). */
bool valid_prefix(const std::string &p);
/* 0, 3, 5, 10: the nearest (a tie goes to the shorter). */
int clamp_self_timer(int s);

/* "photo_mode=light,photo_size=1280x960,self_timer_s=3,prefix=take" over s (the fake camera's scenes, VHS_SET; also
 * video_size, split, split_mib and min_free_mb, clamped as the file's values); unknown keys and bad values are ignored. */
void apply_settings_overrides(Settings &s, const std::string &list);

/* $VHS_SETTINGS, else $XDG_CONFIG_HOME/vhs/settings.json, else ~/.config/vhs/settings.json. */
std::string settings_path();

/* The file's text for s; `keep` (may be null): the object last read, whose unknown keys are written back. */
std::string settings_to_json(const Settings &s, const json::Value *keep);
/* false when the text is not a settings object (out is then the defaults); raw (may be null) receives the object. */
bool settings_from_json(const std::string &text, Settings &out, json::Value *raw);

/* The settings and their file: set() writes only when something changed. */
class SettingsStore {
public:
    explicit SettingsStore(FileOps &ops);
    void load(const std::string &path);
    const Settings &get() const { return s_; }
    /* New values: written at once when they differ (0), unchanged (1), or -errno. read_only: never written (the fake
     * camera's runs). */
    int set(const Settings &s);
    void set_read_only(bool on) { read_only_ = on; }
    int writes() const { return writes_; }
    const std::string &path() const { return path_; }
    /* load() found a settings object (the 0.2.0 migration: a file that existed is a user of 0.1.3) */
    bool existed() const { return existed_; }

private:
    bool existed_ = false;
    FileOps &ops_;
    std::string path_;
    Settings s_;
    json::Value raw_;
    int writes_ = 0;
    bool read_only_ = false;
};

} // namespace vhs
