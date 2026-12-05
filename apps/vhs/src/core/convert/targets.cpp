/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the conversion targets, estimates and the picker's model (see targets.hpp).
 */
#include "targets.hpp"

#include "scenes/index.hpp"
#include "scenes/naming.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace vhs {
namespace {

/* One row of the cost table. enc_c is the CPU seconds per video second of the encode of the whole box (plan 5.2's "c" less the MJPEG
 * decode, split by the sizes of the plan's rows: see tests/test_convert.cpp "cost_matches_plan"). rate is the estimate of the bit rate
 * written, kbit/s, for the whole box (plan 3.4 and the canvas's sizes; the software ones are estimates until the P3 probe). */
struct Row {
    ConvCodec codec;
    int w, h;
    double enc_c;
    int rate_kbps;
};

struct ClassCosts {
    double dec_k;           /* seconds of MJPEG decode per source pixel per video second */
    std::vector<Row> rows;  /* in the picker's order */
    int default_index;
};

constexpr ConvCodec H4 = ConvCodec::H264;

/* Zero 2 W and Pi 3A+: x264 ultrafast (plan 5.2: 0.95 / 3.0 / about 7.5 and 0.76 / 1.22 / about 3.3 at the same size) */
const ClassCosts kZero2 = {1.39e-6, {{H4, 640, 480, 0.52, 1800}, {H4, 1280, 720, 1.72, 3500}, {H4, 1920, 1080, 4.6, 7000}}, 1};
const ClassCosts kPi3 = {0.57e-6, {{H4, 640, 480, 0.58, 1800}, {H4, 1280, 720, 0.69, 3500}, {H4, 1920, 1080, 2.11, 7000}}, 1};
/* Pi 4B: the hardware encoder h264_v4l2m2m, MEASURED on a board (seveninch, 2026-12-05, MJPEG 1280x720 to H.264 720p, Background): 20 s of
 * video took 9 s, 60 s took 23 s, 5 min took 109 s: 0.36 to 0.45, about 0.4 minutes of work per minute of video; a 1080p MJPEG scene of 60 s
 * to 1080p took 40 s: 0.67, about 0.7. cost = 2 x those (the model divides by the 2 cores of Background; the hardware encoder does not use
 * them, the figure is the wall time all the same). The split: the decode 0.3e-6 per source pixel (0.28 at 720p, 0.62 at 1080p) plus the
 * encode of the box, which grows with the pixels written: 0.52 at 720p and 0.78 at 1080p (0.80 and 1.40 together). The rates (4 and 8
 * Mbit/s) are the encoder's request: the board wrote 3.7 Mbit/s at 720p (9 / 28 / 139 MB for 20 s / 1 min / 5 min against 10 / 30 / 150), within 10 %. */
const ClassCosts kPi4Hw = {0.3e-6, {{H4, 1280, 720, 0.52, 4000}, {H4, 1920, 1080, 0.78, 8000}}, 0};
/* Pi 4B without the codec node: x264 veryfast (plan 5.2: 1.9 / about 4.7) */
const ClassCosts kPi4Sw = {0.5e-6, {{H4, 1280, 720, 1.5, 2300}, {H4, 1920, 1080, 3.6, 4400}}, 0};
/* Pi 5 and CM5: x264 veryfast (0.7 / 1.9), x265 ultrafast 1080p (about 4.1), SVT-AV1 preset 10 at 720p (1.2): the canvas's order */
const ClassCosts kPi5 = {0.35e-6,
                         {{H4, 1920, 1080, 1.18, 4400},
                          {H4, 1280, 720, 0.38, 2300},
                          {ConvCodec::H265, 1920, 1080, 3.38, 2300},
                          {ConvCodec::Av1, 1280, 720, 0.88, 1730}},
                         0};
/* other boards (the tablet): the Pi 5's H.264 rows, in the canvas's order, nothing measured */
const ClassCosts kOther = {0.35e-6, {{H4, 1920, 1080, 1.18, 4400}, {H4, 1280, 720, 0.38, 2300}}, 0};

const ClassCosts &costs_of(const ConvertBoard &b)
{
    switch (b.cls) {
    case BoardClass::Zero2: return kZero2;
    case BoardClass::Pi3: return kPi3;
    case BoardClass::Pi4: return b.hw_h264 ? kPi4Hw : kPi4Sw;
    case BoardClass::Pi5: return kPi5;
    case BoardClass::Other: break;
    }
    return kOther;
}

const char *codec_key(ConvCodec c)
{
    switch (c) {
    case ConvCodec::H264: return "h264";
    case ConvCodec::H265: return "h265";
    case ConvCodec::Av1: return "av1";
    }
    return "h264";
}

Target make_target(const Row &r)
{
    Target t;
    t.codec = r.codec;
    t.box = Size{r.w, r.h};
    t.id = std::string(codec_key(r.codec)) + ":" + std::to_string(r.w) + "x" + std::to_string(r.h);
    t.name = r.codec == ConvCodec::H264 ? "Small (H.264)" : r.codec == ConvCodec::H265 ? "Smaller (H.265)" : "Smaller (AV1)";
    t.size = size_word(t.box);
    return t;
}

const Row *row_of(const ConvertBoard &b, const Target &t)
{
    for (const Row &r : costs_of(b).rows)
        if (r.codec == t.codec && r.w == t.box.w && r.h == t.box.h) return &r;
    return nullptr;
}

bool has_encoder(const ConvertBoard &b, ConvCodec c)
{
    return c == ConvCodec::H264 || (c == ConvCodec::H265 && b.x265) || (c == ConvCodec::Av1 && b.av1);
}

int even_down(double v)
{
    int n = static_cast<int>(std::floor(v));
    n &= ~1;
    return std::max(2, n);
}

} // namespace

const char *Target::tag() const
{
    return codec_key(codec);
}

const char *Target::codec_name() const
{
    return codec == ConvCodec::H264 ? "H.264" : codec == ConvCodec::H265 ? "H.265" : "AV1";
}

std::vector<Target> board_targets(const ConvertBoard &b)
{
    std::vector<Target> out;
    for (const Row &r : costs_of(b).rows) {
        if (!has_encoder(b, r.codec)) continue; /* H.265 and AV1 only where FFmpeg has them (ruling 11) */
        out.push_back(make_target(r));
    }
    return out;
}

bool parse_target_id(const std::string &id, const ConvertBoard &b, Target &out)
{
    for (const Target &t : board_targets(b))
        if (t.id == id) {
            out = t;
            return true;
        }
    return false;
}

Size output_size(const Target &t, int sw, int sh)
{
    if (sw <= 0 || sh <= 0) return t.box;
    const bool portrait = sh > sw;
    const double bw = portrait ? t.box.h : t.box.w, bh = portrait ? t.box.w : t.box.h;
    double scale = std::min(bw / sw, bh / sh);
    if (scale >= 1.0) return Size{sw & ~1, sh & ~1}; /* never larger than the source */
    return Size{even_down(sw * scale + 0.5), even_down(sh * scale + 0.5)};
}

namespace {

double fit_scale(const Target &t, int sw, int sh)
{
    const bool portrait = sh > sw;
    const double bw = portrait ? t.box.h : t.box.w, bh = portrait ? t.box.w : t.box.h;
    return std::min(bw / sw, bh / sh);
}

} // namespace

std::vector<Target> offered_targets(const ConvertBoard &b, const ConvSource &src)
{
    std::vector<Target> all = board_targets(b), out;
    if (all.empty() || src.w <= 0 || src.h <= 0) return out;
    const bool src_h264 = src.codec == "H.264";
    long smallest = -1;
    for (const Target &t : all)
        if (t.codec == ConvCodec::H264 && (smallest < 0 || t.box.area() < smallest)) smallest = t.box.area();
    for (const Target &t : all) {
        const double scale = fit_scale(t, src.w, src.h);
        bool ok = scale <= 1.0 + 1e-9;
        if (!ok && t.codec == ConvCodec::H264 && t.box.area() == smallest) ok = true; /* a source smaller than every target keeps the smallest one */
        if (ok && src_h264 && t.codec == ConvCodec::H264) {
            const Size o = output_size(t, src.w, src.h);
            ok = static_cast<long>(o.w) * o.h < static_cast<long>(src.w) * src.h; /* H.264 to H.264 only to something smaller */
        }
        if (ok) out.push_back(t);
    }
    return out;
}

Target board_default_target(const ConvertBoard &b)
{
    const ClassCosts &c = costs_of(b);
    return make_target(c.rows[static_cast<std::size_t>(c.default_index)]);
}

Target marked_default(const ConvertBoard &b, const std::string &setting)
{
    Target t;
    if (!setting.empty() && parse_target_id(setting, b, t)) return t;
    return board_default_target(b);
}

bool default_target_for(const ConvertBoard &b, const std::string &setting, const ConvSource &src, Target &out)
{
    const std::vector<Target> off = offered_targets(b, src);
    if (off.empty()) return false;
    const Target want = marked_default(b, setting);
    for (const Target &t : off)
        if (t.id == want.id) {
            out = t;
            return true;
        }
    /* not offered for this source: the largest offered one of the same codec that is smaller than the wish, else the first offered */
    const Target *best = nullptr;
    for (const Target &t : off)
        if (t.codec == want.codec && t.box.area() <= want.box.area() && (!best || t.box.area() > best->box.area())) best = &t;
    if (!best)
        for (const Target &t : off)
            if (t.codec == ConvCodec::H264 && (!best || t.box.area() > best->box.area())) best = &t;
    out = best ? *best : off.front();
    return true;
}

bool is_hardware(const ConvertBoard &b, const Target &t)
{
    return b.cls == BoardClass::Pi4 && b.hw_h264 && t.codec == ConvCodec::H264;
}

bool fast_offered(const ConvertBoard &b)
{
    return !(b.cls == BoardClass::Pi4 && b.hw_h264);
}

EncoderPlan conversion_plan(const ConvertBoard &b, const Target &t)
{
    EncoderPlan e;
    e.gop_seconds = 1;
    const Row *r = row_of(b, t);
    if (is_hardware(b, t)) {
        e.enc = EncKind::Hardware;
        e.ffname = "h264_v4l2m2m";
        e.kbps = r ? r->rate_kbps : 4000;
        return e;
    }
    e.enc = EncKind::Software;
    switch (t.codec) {
    case ConvCodec::H264:
        e.ffname = "libx264";
        if (b.cls == BoardClass::Zero2 || b.cls == BoardClass::Pi3) {
            e.preset = "ultrafast";
            e.crf = t.box.w <= 640 ? 28 : 26;
        } else {
            e.preset = "veryfast";
            e.crf = 26;
        }
        break;
    case ConvCodec::H265:
        e.ffname = "libx265";
        e.preset = "ultrafast";
        e.crf = 28;
        break;
    case ConvCodec::Av1:
        e.ffname = "libsvtav1";
        e.preset = "10";
        e.crf = 35;
        break;
    }
    return e;
}

double conversion_cost(const ConvertBoard &b, const Target &t, int sw, int sh)
{
    const Row *r = row_of(b, t);
    if (!r || sw <= 0 || sh <= 0) return 0;
    const Size o = output_size(t, sw, sh);
    const double box_px = static_cast<double>(t.box.w) * t.box.h;
    const double enc = r->enc_c * static_cast<double>(o.w) * o.h / box_px;
    const double dec = costs_of(b).dec_k * static_cast<double>(sw) * sh;
    return enc + dec;
}

double minutes_per_minute(const ConvertBoard &b, const Target &t, int sw, int sh, Speed s)
{
    return conversion_cost(b, t, sw, sh) / (s == Speed::Fast && fast_offered(b) ? 4.0 : 2.0);
}

double estimate_minutes(const ConvertBoard &b, const Target &t, const ConvSource &src, Speed s)
{
    return minutes_per_minute(b, t, src.w, src.h, s) * static_cast<double>(std::max<std::int64_t>(0, src.duration_ms)) / 60000.0;
}

int target_kbps(const ConvertBoard &b, const Target &t)
{
    const Row *r = row_of(b, t);
    return r ? r->rate_kbps : 4000;
}

std::uint64_t estimate_bytes(const ConvertBoard &b, const Target &t, const ConvSource &src)
{
    const Size o = output_size(t, src.w, src.h);
    const double ratio = static_cast<double>(o.w) * o.h / (static_cast<double>(t.box.w) * t.box.h);
    const double kbps = target_kbps(b, t) * std::min(1.0, ratio);
    return static_cast<std::uint64_t>(kbps * 1000.0 / 8.0 * static_cast<double>(std::max<std::int64_t>(0, src.duration_ms)) / 1000.0);
}

std::uint64_t disk_needed(const ConvertBoard &b, const Target &t, const ConvSource &src)
{
    return static_cast<std::uint64_t>(static_cast<double>(estimate_bytes(b, t, src)) * 1.1) + kDiskFloorBytes;
}

std::string bytes_phrase(std::uint64_t bytes)
{
    char buf[64];
    if (bytes >= 1000ull * 1000 * 1000) {
        const double g = static_cast<double>(bytes) / 1e9;
        if (g >= 10) std::snprintf(buf, sizeof buf, "%.0f GB", g);
        else std::snprintf(buf, sizeof buf, "%.1f GB", g);
    } else if (bytes >= 1000ull * 1000) {
        std::snprintf(buf, sizeof buf, "%.0f MB", static_cast<double>(bytes) / 1e6);
    } else {
        std::snprintf(buf, sizeof buf, "%.0f KB", std::max(1.0, static_cast<double>(bytes) / 1e3));
    }
    return buf;
}

std::string rounded_phrase(std::uint64_t bytes)
{
    /* the estimate is rounded to something that reads as one ("150 MB", not 148) */
    std::uint64_t b = bytes;
    if (b >= 1000ull * 1000 && b < 1000ull * 1000 * 1000) {
        const double mb = static_cast<double>(b) / 1e6;
        const double step = mb >= 100 ? 10 : 5;
        b = static_cast<std::uint64_t>(std::max(step, std::round(mb / step) * step) * 1e6);
    }
    return bytes_phrase(b);
}

std::string size_phrase(std::uint64_t bytes)
{
    return "About " + rounded_phrase(bytes);
}

std::string per_hour_phrase(const ConvertBoard &b, const Target &t)
{
    const int tenths = static_cast<int>(std::lround(target_kbps(b, t) * 3600.0 / 8e6 * 10.0));
    return "About " + gb_text(tenths) + " GB per hour";
}

std::string time_phrase(double minutes)
{
    if (minutes < 0.5) return "under 1 min";
    const long m = std::lround(minutes);
    if (m < 1) return "under 1 min";
    if (m < 60) return "about " + std::to_string(m) + " min";
    if (minutes >= 360.0) return "over " + std::to_string(static_cast<long>(minutes / 60.0)) + " h";
    char buf[64];
    std::snprintf(buf, sizeof buf, "about %ld h %02ld min", m / 60, m % 60);
    return buf;
}

std::string left_phrase(double minutes)
{
    if (minutes < 5.0) { /* under 5 minutes: to the nearest 5 seconds ("1 min 40 s"), the page counts down in steps that move */
        const long s = std::lround(std::max(0.0, minutes) * 12.0) * 5;
        if (s < 10) return "under 10 s";
        if (s < 60) return std::to_string(s) + " s";
        char sb[48];
        if (s % 60 == 0) std::snprintf(sb, sizeof sb, "%ld min", s / 60);
        else std::snprintf(sb, sizeof sb, "%ld min %ld s", s / 60, s % 60);
        return sb;
    }
    const long m = std::lround(minutes);
    if (m < 60) return std::to_string(m) + " min";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%ld h %02ld min", m / 60, m % 60);
    return buf;
}

std::string pc_ffmpeg_line(const std::string &src_name)
{
    std::string ext = "mkv";
    const std::size_t dot = src_name.find_last_of('.');
    if (dot != std::string::npos && dot + 1 < src_name.size() && src_name.size() - dot <= 5) ext = src_name.substr(dot + 1);
    return "ffmpeg -i scene." + ext + " -c:v libx264 -crf 23 -c:a copy scene-h264.mp4";
}

namespace {

Advisory advisory_of(double minutes)
{
    return minutes > kHugeMinutes ? Advisory::Huge : minutes > kLongMinutes ? Advisory::Long : Advisory::None;
}

std::string source_info(const ConvSource &s)
{
    std::string t = s.label.empty() ? s.name : s.label;
    t += " - " + duration_text(s.duration_ms);
    if (s.w > 0) t += " - " + s.codec + " " + video_size_label(s.w, s.h);
    return t;
}

} // namespace

PickerModel picker_model(const PickerInput &in)
{
    PickerModel m;
    m.src = in.src;
    m.info = source_info(in.src);
    const std::vector<Target> off = offered_targets(in.board, in.src);
    m.fast_shown = fast_offered(in.board);
    m.speed = (m.fast_shown && in.speed == Speed::Fast) ? Speed::Fast : Speed::Background;
    m.fast_dimmed = m.fast_shown && in.on_battery;
    if (m.fast_dimmed) {
        m.fast_note = kMainsOnly;
        m.speed = Speed::Background; /* Fast needs mains power */
    }
    m.replace = in.replace && !in.src.locked;
    m.replace_dimmed = in.src.locked;
    if (in.background_note) m.note = kBackgroundNote;
    if (off.empty()) {
        m.none_offered = true;
        m.blocked = kNothingSmaller;
        return m;
    }
    Target def;
    default_target_for(in.board, in.setting, in.src, def);
    const Target mark = board_default_target(in.board); /* the Default mark is the board's, whatever Settings chose */
    int chosen = -1;
    if (in.target >= 0 && in.target < static_cast<int>(off.size())) chosen = in.target;
    for (std::size_t i = 0; chosen < 0 && i < off.size(); ++i)
        if (off[i].id == def.id) chosen = static_cast<int>(i);
    m.chosen = chosen;
    for (std::size_t i = 0; i < off.size(); ++i) {
        PickerRow r;
        r.target = off[i];
        r.chosen = static_cast<int>(i) == chosen;
        r.is_default = off[i].id == mark.id;
        r.detail = size_phrase(estimate_bytes(in.board, off[i], in.src));
        const double mins = estimate_minutes(in.board, off[i], in.src, m.speed);
        r.time = time_phrase(mins);
        r.advisory = advisory_of(mins);
        m.rows.push_back(r);
    }
    const Target &t = off[static_cast<std::size_t>(chosen)];
    m.minutes = estimate_minutes(in.board, t, in.src, m.speed);
    m.advisory = advisory_of(m.minutes);
    const std::string when = time_phrase(m.minutes);
    std::string a = (when.size() > 0 ? std::string(1, static_cast<char>(std::toupper(static_cast<unsigned char>(when[0])))) + when.substr(1) : when);
    m.bar_a = a + (m.speed == Speed::Fast ? " with Fast" : " in the background");
    const std::uint64_t est = estimate_bytes(in.board, t, in.src);
    const std::string lbl = in.src.label.empty() ? in.src.name : in.src.label;
    m.bar_b = m.replace ? std::string("Original deleted after converting.") : "Keeps " + lbl + " and adds a " + rounded_phrase(est) + " copy.";
    m.need_bytes = disk_needed(in.board, t, in.src);
    m.can_convert = true;
    if (in.free_bytes >= 0 && static_cast<std::uint64_t>(in.free_bytes) < m.need_bytes) {
        m.can_convert = false;
        m.blocked = bytes_phrase(static_cast<std::uint64_t>(in.free_bytes)) + " free, " + bytes_phrase(m.need_bytes) + " needed.";
    }
    if (m.advisory == Advisory::Long) {
        /* a smaller target that takes under an hour, and Fast on mains */
        const Target *sug = nullptr;
        double sug_min = 0;
        for (const Target &o : off) {
            if (o.id == t.id) continue;
            const double mins = estimate_minutes(in.board, o, in.src, m.speed);
            if (mins <= kLongMinutes && mins > 0 && (!sug || o.box.area() > sug->box.area())) {
                sug = &o;
                sug_min = mins;
            }
        }
        std::string s = "That takes over an hour.";
        const bool fast_clause = m.fast_shown && m.speed == Speed::Background;
        if (sug) {
            s += " " + (sug->codec == t.codec ? sug->size : sug->label()) + " takes " + time_phrase(sug_min);
            s += fast_clause ? ", or choose Fast while the board is on mains power." : ".";
        } else if (fast_clause) {
            s += " Choose Fast while the board is on mains power.";
        }
        m.advice = s;
    } else if (m.advisory == Advisory::Huge) {
        m.advice = "This takes " + time_phrase(m.minutes) + " on this board. A computer does it much faster. On a PC:";
        m.pc_line = pc_ffmpeg_line(in.src.name);
    }
    return m;
}

std::vector<SettingsTargetRow> settings_target_rows(const ConvertBoard &b, const std::string &setting)
{
    std::vector<SettingsTargetRow> rows;
    Target cur;
    const bool have = !setting.empty() && parse_target_id(setting, b, cur);
    const Target chosen = have ? cur : board_default_target(b);
    for (const Target &t : board_targets(b)) {
        SettingsTargetRow r;
        r.target = t;
        r.chosen = t.id == chosen.id;
        r.is_default = t.id == board_default_target(b).id;
        r.detail = per_hour_phrase(b, t);
        rows.push_back(r);
    }
    return rows;
}

} // namespace vhs
