/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the targets of a conversion and everything the Convert picker says about them, as pure functions
 * (unit-tested, LVGL-free). The owner's canvas "VHS P3a Convert queue" and his rulings of 2026-12-05 (questions 1 to 15) are
 * the rules; the plan is report 062, sections 4.2, 5.2 and 5.3.
 *
 *   targets      per board class, in the picker's order (the rows of targets.cpp):
 *                  Zero 2 W, Pi 3A+   Small (H.264) 640x480, 720p, 1080p (x264 ultrafast; the hardware encoder there is a later probe)
 *                  Pi 4B              Small (H.264) 720p, 1080p (the hardware encoder h264_v4l2m2m; x264 veryfast without the codec node);
 *                                     no 640x480 row, no H.265, no AV1
 *                  Pi 5, CM5          Small (H.264) 1080p, 720p (x264 veryfast), and only when FFmpeg has the encoders (ruling 11)
 *                                     Smaller (H.265) 1080p (libx265) and Smaller (AV1) 720p (libsvtav1)
 *                  other boards       Small (H.264) 1080p, 720p (nothing measured)
 *                A target is a landscape box: the result is the whole frame scaled to fit it (a 16:9 scene in the 640x480 box becomes
 *                640x360), never larger than the source.
 *   offered      a target is offered for a source when it does not enlarge it (a 1280x720 scene is offered 720p and nothing above; an MJPEG
 *                scene to the same size still gains: H.264 is smaller); a scene already H.264 also needs a smaller picture or another codec
 *                (a 720p H.264 scene on a Pi 4B is offered nothing: "Nothing smaller to convert to."); the board's smallest H.264 target
 *                always stays for a source smaller than all of them (ruling 12)
 *   default      the Zero 2 W, Pi 3A+ and Pi 4B 720p, the Pi 5 class 1080p (ruling 3); Settings > Convert to overrides it; Replace
 *                original is never a default (ruling 4)
 *   estimate     minutes of work per minute of video = cost / cores: cost c is CPU seconds per video second (plan 5.2's table, split
 *                into the MJPEG decode, which grows with the source, and the encode, which grows with the result); Background is 2
 *                cores, Fast 4 (ruling 8: every board except the Pi 4B's hardware encoder). The Pi 4B hardware rows are MEASURED
 *                (2026-12-05: 0.4 at 720p, 0.7 at 1080p); every other row is plan 5.2's estimate (docs/decisions.md says which is which)
 *   disk         the estimate of the result times 1.1 plus 500 MB must be free (plan 5.3, ruling 14)
 */
#pragma once

#include "modes/formats.hpp"
#include "modes/select.hpp"
#include "modes/soc.hpp"
#include "record/video_encoder.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vhs {

enum class ConvCodec { H264, H265, Av1 };

/* What the board and the FFmpeg on it can do. */
struct ConvertBoard {
    BoardClass cls = BoardClass::Other;
    bool hw_h264 = false; /* the codec node exists (codec_caps): the hardware encoder is used on the Pi 4B only */
    bool x265 = false;    /* FFmpeg has libx265 */
    bool av1 = false;     /* FFmpeg has libsvtav1 */
};

/* One target of the table. */
struct Target {
    std::string id;      /* "h264:1280x720", "h265:1920x1080", "av1:1280x720" (Settings > Convert to) */
    ConvCodec codec = ConvCodec::H264;
    Size box;            /* the landscape box the picture is fitted to */
    std::string name;    /* "Small (H.264)", "Smaller (H.265)", "Smaller (AV1)" */
    std::string size;    /* "640x480", "720p", "1080p" */
    std::string label() const { return name + " " + size; }
    const char *tag() const;        /* "h264", "h265", "av1": the result's name suffix */
    const char *codec_name() const; /* "H.264", "H.265", "AV1" */
};

/* The source scene as the picker needs it. */
struct ConvSource {
    std::string name;       /* the file's name */
    std::string label;      /* what the row calls it ("Trip") */
    std::string codec;      /* "MJPEG", "H.264", "HEVC" ... (the scenes' label) */
    int w = 0, h = 0;
    std::int64_t duration_ms = 0;
    std::uint64_t bytes = 0;
    bool locked = false;
};

enum class Speed { Background, Fast };

/* The targets the board has, in the order the picker lists them (canvas boards 3a, 3f), whatever the source. */
std::vector<Target> board_targets(const ConvertBoard &b);
bool parse_target_id(const std::string &id, const ConvertBoard &b, Target &out);
/* The size of the result: the source fitted into the target's box (the box turned for a portrait source), even sides, never larger. */
Size output_size(const Target &t, int src_w, int src_h);
/* The targets offered for this source, in the board's order. */
std::vector<Target> offered_targets(const ConvertBoard &b, const ConvSource &src);
/* The board's own default (the Zero 2 W, Pi 3A+ and Pi 4B: 720p; the Pi 5 class and others: 1080p). */
Target board_default_target(const ConvertBoard &b);
/* The target the picker starts with: Settings > Convert to when it is a target of this board, else the board's default, then, when
 * that is not offered for this source, the largest offered one of the same codec (else the first offered). false: none offered. */
bool default_target_for(const ConvertBoard &b, const std::string &setting, const ConvSource &src, Target &out);
/* The board's Default mark: the target the picker marks "Default" (the setting's, else the board's). */
Target marked_default(const ConvertBoard &b, const std::string &setting);

/* The encoder of a target on a board (FFmpeg names, presets, rate): Pi 4B hardware, else x264 / x265 / SVT-AV1 in software. threads 0 =
 * the codec's own choice; the service sets 2 (Background) or the cores (Fast). */
EncoderPlan conversion_plan(const ConvertBoard &b, const Target &t);
bool is_hardware(const ConvertBoard &b, const Target &t);
/* Fast is offered on every board except where the encoder is hardware (ruling 8). */
bool fast_offered(const ConvertBoard &b);

/* ---- estimates ---- */

/* CPU seconds per video second of one conversion (the Background figure is cost / 2, Fast cost / 4). */
double conversion_cost(const ConvertBoard &b, const Target &t, int src_w, int src_h);
/* Minutes of work per minute of video. */
double minutes_per_minute(const ConvertBoard &b, const Target &t, int src_w, int src_h, Speed s);
/* The estimated time in minutes for the source (>= 0). */
double estimate_minutes(const ConvertBoard &b, const Target &t, const ConvSource &src, Speed s);
/* The estimated size of the result (video at the target's rate for the fitted picture) and the disk the job needs. */
int target_kbps(const ConvertBoard &b, const Target &t); /* for the target's whole box */
std::uint64_t estimate_bytes(const ConvertBoard &b, const Target &t, const ConvSource &src);
std::uint64_t disk_needed(const ConvertBoard &b, const Target &t, const ConvSource &src); /* the estimate x 1.1 + 500 MB */
constexpr std::uint64_t kDiskFloorBytes = 500ull * 1000 * 1000;
/* "About 150 MB", "About 3.6 GB" (a size under 1 GB is rounded to 5 or 10 MB: it is an estimate) and the same without "About" */
std::string size_phrase(std::uint64_t bytes);
std::string rounded_phrase(std::uint64_t bytes);
/* "150 MB", "3.6 GB", "950 KB" (decimal) */
std::string bytes_phrase(std::uint64_t bytes);
/* "About 2 GB per hour" for a Settings > Convert to row (the rate of the whole box) */
std::string per_hour_phrase(const ConvertBoard &b, const Target &t);
/* "about 10 min", "under 1 min", "about 1 h 08 min", "over 7 h" (6 hours and more) */
std::string time_phrase(double minutes);
/* The queue's "left": under 5 minutes to 5 seconds ("1 min 40 s", "40 s", "under 10 s"), up to an hour whole minutes ("9 min"), then
 * "1 h 08 min". The row adds "about". */
std::string left_phrase(double minutes);

/* ---- the picker ---- */

enum class Advisory { None, Long, Huge }; /* over 60 minutes (amber, a suggestion); over 4 hours (red, the message and the PC line) */
constexpr double kLongMinutes = 60.0, kHugeMinutes = 240.0;

struct PickerInput {
    ConvertBoard board;
    ConvSource src;
    std::string setting;       /* Settings > Convert to ("" = the board's default) */
    int target = -1;           /* the chosen row (an index of offered), -1: the default */
    Speed speed = Speed::Background;
    bool replace = false;      /* never remembered: the picker starts with Keep both */
    bool on_battery = false;
    std::int64_t free_bytes = -1; /* the folder's free space (-1: not known: no disk check) */
    bool background_note = false; /* the board closes VHS with Esc and the line has not been shown yet */
};

struct PickerRow {
    Target target;
    bool chosen = false, is_default = false;
    std::string detail; /* "About 300 MB" */
    std::string time;   /* "about 15 min" (the speed in force) */
    Advisory advisory = Advisory::None;
};

struct PickerModel {
    ConvSource src;
    std::string info;          /* "Trip - 10:00 - MJPEG 720p" */
    std::vector<PickerRow> rows;
    int chosen = -1;
    Speed speed = Speed::Background;
    bool fast_shown = true;    /* false on the Pi 4B */
    bool fast_dimmed = false;  /* on battery */
    std::string fast_note;     /* "Needs mains power" */
    bool replace = false;
    bool replace_dimmed = false; /* a locked scene */
    std::string bar_a;         /* "About 15 min in the background" */
    std::string bar_b;         /* "Keeps Trip and adds a 300 MB copy." */
    Advisory advisory = Advisory::None;
    std::string advice;        /* the amber suggestion, or the plain message (Huge) */
    std::string pc_line;       /* Huge: the ffmpeg line, tested (README); empty otherwise */
    bool can_convert = false;
    std::string blocked;       /* "1.2 GB free, 3.6 GB needed." (Convert dimmed) or "Nothing smaller to convert to." */
    std::string note;          /* "Conversions run only while VHS is open." (once, on boards that close VHS) */
    std::uint64_t need_bytes = 0;
    double minutes = 0;
    bool none_offered = false;
};

constexpr const char *kBackgroundNote = "Conversions run only while VHS is open.";
constexpr const char *kNothingSmaller = "Nothing smaller to convert to.";
constexpr const char *kMainsOnly = "Needs mains power";

PickerModel picker_model(const PickerInput &in);
/* The one ffmpeg line for a PC (README, USER-GUIDE, the picker's Huge message): "ffmpeg -i scene.mkv -c:v libx264 -crf 23 -c:a copy
 * scene-h264.mp4" with the source's extension; tested against a real file (tests/test_convert.cpp, the WSL ffmpeg). */
std::string pc_ffmpeg_line(const std::string &src_name);

/* The Settings > Convert to rows: the board's targets with "About N GB per hour". */
struct SettingsTargetRow {
    Target target;
    bool chosen = false, is_default = false;
    std::string detail;
};
std::vector<SettingsTargetRow> settings_target_rows(const ConvertBoard &b, const std::string &setting);

} // namespace vhs
