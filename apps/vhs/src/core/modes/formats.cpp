/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the recording formats and the badge table (see formats.hpp).
 */
#include "formats.hpp"

#include <algorithm>
#include <cstdlib>

namespace vhs {
namespace {

/* the cells: measured and offered; measured OK but not offered on that class; not measured (not listed) */
constexpr Cell OK{Badge::Ok, true};
constexpr Cell BL{Badge::Borderline, true};
constexpr Cell TS{Badge::TooSlow, true};
constexpr Cell UN{Badge::Unknown, true};
constexpr Cell OKX{Badge::Ok, false};

constexpr VideoCodec MJ = VideoCodec::Mjpeg;
constexpr VideoCodec H4 = VideoCodec::H264;

/* The badge table, plan 062 16.3 (accepted by the owner on 2026-12-02), as data. Columns: Zero 2 W, Pi 3A+, Pi 4B, Pi 5 and
 * the HackBerry (CM5), other boards. Rows of one (codec, size) are the candidates a board picks from: the hardware row
 * first, then the software rows (veryfast before ultrafast: the better file at a tie). "Per hour" is plan 3.4 rounded. */
const std::vector<FormatCandidate> kTable = {
    /* MJPEG copy: no encoder, the camera's frames written as they are; the tablet and other boards copy as well (nothing
     * to measure: a copy needs no CPU), so they keep recording as 0.1.3 did */
    {EncKind::Copy, MJ, 1280, 720, "", 0, 0, 120, "16.3: OK on every measured class (0.26 core on the Zero 2 W); plan 3.4: 4.3-12 GB per hour",
     {OK, OK, OK, OK, OK}},
    {EncKind::Copy, MJ, 1920, 1080, "", 0, 0, 130, "16.3: OK (3 % CPU on the Zero 2 W, 2 % on the Pi 3A+); plan 3.4: 8.6-13.3 GB per hour",
     {OK, OK, OK, OK, OK}},
    /* hardware H.264 (bcm2835-codec-encode): Zero 2 W, Pi 3A+, Pi 4B */
    {EncKind::Hardware, H4, 640, 480, "", 0, 2000, 9, "16.3: from YUYV 0.07 core (Zero 2 W), 0.06 (Pi 3A+); not measured on the Pi 4B",
     {OK, OK, UN, UN, UN}},
    {EncKind::Hardware, H4, 1280, 720, "", 0, 4000, 18, "16.3: Zero 2 W Borderline (1.54 cores, 0.994x), Pi 3A+ OK (1.09), Pi 4B OK (0.44)",
     {BL, OK, OK, UN, UN}},
    {EncKind::Hardware, H4, 1920, 1080, "", 0, 8000, 36, "16.3: Zero 2 W Too slow (3.4 cores, 0.88x), Pi 3A+ Borderline (2.7, 0.99x), Pi 4B OK (0.91)",
     {TS, BL, OK, UN, UN}},
    /* x264 through libavcodec */
    {EncKind::Software, H4, 1280, 720, "veryfast", 26, 0, 10, "16.3: Pi 4B Borderline (1.9 cores, 0.98x), Pi 5 OK (0.46-0.7), CM5 OK (0.62)",
     {TS, TS, BL, OK, UN}},
    {EncKind::Software, H4, 1280, 720, "ultrafast", 26, 0, 10, "16.3: Zero 2 W Too slow (3.0 cores), Pi 3A+ Borderline (1.22, 0.996x), Pi 4B OK (0.93), Pi 5 OK (0.30-0.43)",
     {TS, BL, OK, OK, UN}},
    {EncKind::Software, H4, 1920, 1080, "veryfast", 26, 0, 20, "16.3: Pi 4B Too slow (0.74x), Pi 5 OK (1.16-1.73 cores), CM5 OK (1.42)",
     {TS, TS, TS, OK, UN}},
    {EncKind::Software, H4, 1920, 1080, "ultrafast", 26, 0, 20, "16.3: Zero 2 W Too slow (0.474x), Pi 3A+ Too slow (0.90x), Pi 4B Borderline (2.0 cores), Pi 5 OK (0.64-0.8)",
     {TS, TS, BL, OK, UN}},
    /* 480p in software: measured OK everywhere, offered only where the hardware row is (the approved screens list 640x480
     * on the Zero 2 W and the Pi 3A+: the fall-back when the codec node is missing) */
    {EncKind::Software, H4, 640, 480, "ultrafast", 28, 0, 5, "16.3: x264 ultrafast 480p OK (0.95 core, 1x) on the Zero 2 W, OK on the others",
     {OK, OK, OKX, OKX, UN}},
};

int rank(Badge b)
{
    switch (b) {
    case Badge::Ok: return 0;
    case Badge::Borderline: return 1;
    case Badge::TooSlow: return 2;
    case Badge::Unknown: break;
    }
    return 3;
}

bool offered_cell(const Cell &c)
{
    return c.listed && c.badge != Badge::Unknown;
}

bool has_size(const std::vector<Size> &v, const Size &want)
{
    for (const Size &s : v)
        if (landscape(s) == want) return true;
    return false;
}

std::string pad_name(VideoCodec c)
{
    return c == VideoCodec::H264 ? "Small (H.264)" : "Full quality (MJPEG)";
}

} // namespace

const std::vector<FormatCandidate> &candidate_table()
{
    return kTable;
}

const char *badge_name(Badge b)
{
    switch (b) {
    case Badge::Ok: return "OK";
    case Badge::Borderline: return "Borderline";
    case Badge::TooSlow: return "Too slow";
    case Badge::Unknown: return "Unknown";
    }
    return "Unknown";
}

const char *enc_kind_name(EncKind e)
{
    switch (e) {
    case EncKind::Copy: return "copy";
    case EncKind::Hardware: return "hardware";
    case EncKind::Software: return "software";
    }
    return "copy";
}

Size landscape(const Size &s)
{
    return s.h > s.w ? Size{s.h, s.w} : s;
}

std::string size_word(const Size &sz)
{
    const Size s = landscape(sz);
    if (s.h > 0 && s.w * 9 == s.h * 16 && (s.h == 360 || s.h == 720 || s.h == 1080 || s.h == 2160)) return std::to_string(s.h) + "p";
    return size_text(s);
}

std::string RecFormat::id() const
{
    return std::string(codec == VideoCodec::H264 ? "h264" : "mjpeg") + ":" + size_text(size);
}

std::string RecFormat::label() const
{
    return std::string(video_codec_name(codec)) + " " + size_word(size);
}

bool parse_format_id(const std::string &id, RecFormat &out)
{
    const std::size_t colon = id.find(':');
    if (colon == std::string::npos) return false;
    const std::string c = id.substr(0, colon);
    RecFormat f;
    if (c == "h264") f.codec = VideoCodec::H264;
    else if (c == "mjpeg") f.codec = VideoCodec::Mjpeg;
    else return false;
    Size s;
    if (!parse_size(id.substr(colon + 1), s)) return false;
    f.size = landscape(s);
    out = f;
    return true;
}

std::string gb_text(int tenths)
{
    if (tenths % 10 == 0) return std::to_string(tenths / 10);
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10);
}

RecFormat board_default(const BoardProfile &p)
{
    RecFormat f;
    switch (p.cls) {
    case BoardClass::Zero2:
        f.codec = VideoCodec::H264;
        f.size = Size{640, 480};
        break;
    case BoardClass::Pi3:
    case BoardClass::Pi4:
        f.codec = VideoCodec::H264;
        f.size = Size{1280, 720};
        break;
    case BoardClass::Pi5:
        f.codec = VideoCodec::H264;
        f.size = Size{1920, 1080};
        break;
    case BoardClass::Other:
        f.codec = VideoCodec::Mjpeg;
        f.size = Size{1280, 720};
        break;
    }
    return f;
}

const FormatCandidate *pick_candidate(const BoardProfile &p, const RecFormat &f, std::vector<std::string> *log)
{
    const FormatCandidate *hw = nullptr, *best_sw = nullptr, *copy = nullptr;
    for (const FormatCandidate &c : kTable) {
        if (c.codec != f.codec || (Size{c.w, c.h}) != f.size) continue;
        const Cell &cell = cell_of(c, p.cls);
        if (!offered_cell(cell)) continue;
        if (c.enc == EncKind::Copy) copy = &c;
        else if (c.enc == EncKind::Hardware) hw = &c;
        else if (!best_sw || rank(cell.badge) < rank(cell_of(*best_sw, p.cls).badge)) best_sw = &c;
    }
    if (copy) return copy;
    if (hw && p.hw_h264) return hw;
    if (hw && !p.hw_h264 && log)
        log->push_back("the hardware H.264 encoder is missing on this " + std::string(board_class_name(p.cls)) + " board: " +
                       f.label() + " falls back to " + (best_sw ? std::string("x264 ") + best_sw->preset : std::string("no encoder")));
    return best_sw;
}

std::vector<FormatRow> format_rows(const BoardProfile &p, const CameraSizes &cam, const RecFormat *current,
                                   std::vector<std::string> *log)
{
    std::vector<FormatRow> rows;
    const RecFormat def = board_default(p);
    for (const FormatCandidate &c : kTable) {
        RecFormat f;
        f.codec = c.codec;
        f.size = Size{c.w, c.h};
        bool seen = false;
        for (const FormatRow &r : rows) seen = seen || r.fmt == f;
        if (seen) continue;
        const FormatCandidate *pick = pick_candidate(p, f, log);
        if (!pick) continue;
        FormatRow r;
        r.fmt = f;
        r.cand = pick;
        r.enc = pick->enc;
        r.badge = cell_of(*pick, p.cls).badge;
        if (cam.known) {
            const bool mj = has_size(cam.mjpeg, f.size);
            const bool yu = r.enc == EncKind::Hardware && f.size == Size{640, 480} && has_size(cam.yuyv, f.size);
            if (!mj && !yu) continue;
        }
        rows.push_back(r);
    }
    if (cam.known && cam.net) { /* 0.9.0: a network camera's own sizes, copied as they come (a copy needs no CPU) */
        for (const Size &z : cam.mjpeg) {
            RecFormat f;
            f.codec = VideoCodec::Mjpeg;
            f.size = landscape(z);
            bool seen = false;
            for (const FormatRow &r : rows) seen = seen || r.fmt == f;
            if (seen) continue;
            FormatRow r;
            r.fmt = f;
            r.enc = EncKind::Copy;
            r.badge = Badge::Ok;
            rows.push_back(r);
        }
    }
    if (current && current->valid()) {
        bool found = false;
        for (const FormatRow &r : rows) found = found || r.fmt == *current;
        if (!found && current->codec == VideoCodec::Mjpeg) { /* a size of 0.1.3 outside the table: MJPEG copies any */
            FormatRow r;
            r.fmt = *current;
            r.enc = EncKind::Copy;
            r.badge = Badge::Ok;
            rows.push_back(r);
        }
    }
    for (FormatRow &r : rows) {
        r.selectable = r.badge == Badge::Ok || r.badge == Badge::Borderline;
        r.is_default = r.fmt == def;
        r.current = current && r.fmt == *current;
        r.name = pad_name(r.fmt.codec);
        r.size_text = size_word(r.fmt.size);
        int tenths = r.cand ? r.cand->gb_tenths : static_cast<int>(std::min<long>(300, std::max<long>(10, r.fmt.size.area() * 120 / (1280L * 720))));
        if (r.badge == Badge::TooSlow) r.detail = kTooSlowLine;
        else r.detail = std::string(r.enc == EncKind::Copy ? "Up to " : "About ") + gb_text(tenths) + " GB per hour";
        if (r.badge == Badge::Borderline) r.warn = kBorderlineLine;
    }
    auto size_key = [](const FormatRow &r) { return r.cand ? r.cand->gb_tenths : static_cast<int>(r.fmt.size.area() / 8000); };
    std::stable_sort(rows.begin(), rows.end(), [&](const FormatRow &a, const FormatRow &b) {
        if (a.is_default != b.is_default) return a.is_default;
        if (rank(a.badge) != rank(b.badge)) return rank(a.badge) < rank(b.badge);
        if (size_key(a) != size_key(b)) return size_key(a) < size_key(b);
        return a.fmt.size.area() < b.fmt.size.area();
    });
    return rows;
}

RecFormat effective_format(const std::string &stored_id, const std::vector<FormatRow> &rows, const BoardProfile &p, std::string *note)
{
    RecFormat stored;
    const bool have = parse_format_id(stored_id, stored);
    if (have)
        for (const FormatRow &r : rows)
            if (r.fmt == stored && r.selectable) return stored;
    const RecFormat def = board_default(p);
    RecFormat out;
    for (const FormatRow &r : rows)
        if (r.fmt == def && r.selectable) out = def;
    if (!out.valid())
        for (const FormatRow &r : rows)
            if (r.selectable) {
                out = r.fmt;
                break;
            }
    if (!out.valid()) {
        out.codec = VideoCodec::Mjpeg;
        out.size = have ? stored.size : Size{1280, 720};
    }
    if (note && have) *note = "the stored format " + stored.label() + " is not available here: using " + out.label();
    return out;
}

ModeReq format_mode(const RecFormat &f, EncKind enc, const std::vector<CamMode> &listed, bool net)
{
    ModeReq none;
    if (enc == EncKind::Hardware && f.size == Size{640, 480}) {
        for (const CamMode &m : listed)
            if (m.fourcc == kYUYV && m.has_fps(30) && landscape(Size{m.w, m.h}) == f.size) {
                ModeReq r;
                r.fourcc = kYUYV;
                r.w = m.w;
                r.h = m.h;
                r.fps = 30;
                return r;
            }
    }
    const std::vector<Size> sizes = net ? net_video_sizes(listed) : mjpeg30_sizes(listed);
    if (sizes.empty()) return none;
    const Size s = remap_size(sizes, f.size, camera_portrait(listed));
    if (!s.valid()) return none;
    return mjpeg_mode_for(listed, s);
}

EncoderPlan encoder_plan(const BoardProfile &p, const RecFormat &f)
{
    EncoderPlan e;
    if (f.codec != VideoCodec::H264) return e;
    const FormatCandidate *c = pick_candidate(p, f);
    if (!c) return e;
    e.enc = c->enc;
    if (c->enc == EncKind::Hardware) {
        e.ffname = "h264_v4l2m2m";
        e.kbps = c->kbps;
    } else if (c->enc == EncKind::Software) {
        e.ffname = "libx264";
        e.preset = c->preset;
        e.crf = c->crf;
    }
    return e;
}

FormatState migrate_format(const std::string &format, const std::string &hint, bool file_existed, const Size &video_size,
                           const BoardProfile &p)
{
    FormatState s;
    s.format = format;
    s.hint = hint;
    RecFormat f;
    if (!format.empty() && parse_format_id(format, f)) return s; /* already chosen (or migrated) */
    if (file_existed) {
        RecFormat legacy;
        legacy.codec = VideoCodec::Mjpeg;
        legacy.size = video_size.valid() ? landscape(video_size) : Size{1280, 720};
        s.format = legacy.id();
        s.hint = "pending";
    } else {
        s.format = board_default(p).id();
        s.hint = "done";
    }
    return s;
}

bool hint_row_shown(const std::string &hint, const std::vector<FormatRow> &rows)
{
    if (hint != "pending") return false;
    for (const FormatRow &r : rows)
        if (r.fmt.codec == VideoCodec::H264 && r.selectable) return true;
    return false;
}

} // namespace vhs
