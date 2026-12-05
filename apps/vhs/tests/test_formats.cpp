/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P2a (0.2.0): the recording formats. The badge table as data (the rules of plan 4.1: OK / Borderline / Too slow
 * / Unknown, per board class from the device tree), the rows each board is offered (the hardware encoder by capability,
 * the software row where it is missing, Unknown hidden, Too slow listed but not selectable), the defaults, the existing-user
 * migration and the hint row's rule, the format-to-camera-mode mapping (YUYV 640x480 on the Zero 2 W's position B), the
 * encoder plans, the settings keys, and the watchdog of the live encoder with a fake clock.
 */
#include "check.hpp"

#include "layout/format_layout.hpp"
#include "modes/formats.hpp"
#include "record/behind_watch.hpp"
#include "settings/settings.hpp"

using namespace vhs;

namespace {

CamMode cm(std::uint32_t f, int w, int h, std::vector<int> fps)
{
    CamMode m;
    m.fourcc = f;
    m.w = w;
    m.h = h;
    m.fps = std::move(fps);
    return m;
}

std::vector<CamMode> position_b()
{
    return {cm(kMJPG, 1920, 1080, {60, 30}), cm(kMJPG, 1280, 720, {60, 30}), cm(kMJPG, 640, 480, {60, 30}),
            cm(kYUYV, 640, 480, {30}),       cm(kYUYV, 640, 360, {30})};
}

std::vector<CamMode> position_a()
{
    return {cm(kMJPG, 1080, 1920, {30}), cm(kMJPG, 720, 1280, {30}), cm(kMJPG, 480, 640, {30})};
}

CameraSizes sizes_of(const std::vector<CamMode> &listed)
{
    CameraSizes c;
    c.known = true;
    c.mjpeg = mjpeg30_sizes(listed);
    for (const CamMode &m : listed)
        if (m.fourcc == kYUYV && m.has_fps(30)) c.yuyv.push_back(Size{m.w, m.h});
    return c;
}

template <std::size_t N> std::string lit(const char (&a)[N])
{
    return std::string(a, N - 1); /* with its NULs */
}

const FormatRow *find(const std::vector<FormatRow> &rows, const std::string &id)
{
    for (const FormatRow &r : rows)
        if (r.fmt.id() == id) return &r;
    return nullptr;
}

std::vector<std::string> ids(const std::vector<FormatRow> &rows)
{
    std::vector<std::string> v;
    for (const FormatRow &r : rows) v.push_back(r.fmt.id());
    return v;
}

void text_and_ids()
{
    RecFormat f;
    f.codec = VideoCodec::H264;
    f.size = Size{1280, 720};
    CHECK_EQ(f.id(), std::string("h264:1280x720"));
    CHECK_EQ(f.label(), std::string("H.264 720p"));
    f.codec = VideoCodec::Mjpeg;
    f.size = Size{1920, 1080};
    CHECK_EQ(f.label(), std::string("MJPEG 1080p"));
    f.codec = VideoCodec::H264;
    f.size = Size{640, 480};
    CHECK_EQ(f.label(), std::string("H.264 640x480")); /* the Zero 2 W's default is shown as 640x480, not 480p */
    CHECK_EQ(size_word(Size{480, 640}), std::string("640x480")); /* a portrait camera reads as the landscape size */
    CHECK_EQ(size_word(Size{720, 1280}), std::string("720p"));
    CHECK_EQ(size_word(Size{800, 600}), std::string("800x600"));
    RecFormat p;
    CHECK(parse_format_id("h264:720x1280", p));
    CHECK(p.codec == VideoCodec::H264 && p.size == (Size{1280, 720})); /* normalised to landscape */
    CHECK(parse_format_id("mjpeg:1920x1080", p) && p.codec == VideoCodec::Mjpeg);
    CHECK(!parse_format_id("h265:1280x720", p));
    CHECK(!parse_format_id("h264", p));
    CHECK(!parse_format_id("h264:big", p));
    CHECK(!parse_format_id("", p));
    CHECK_EQ(gb_text(18), std::string("1.8"));
    CHECK_EQ(gb_text(120), std::string("12"));
}

void board_classes()
{
    /* the device tree's own order decides: a Zero 2 W lists its model before the SoC */
    CHECK(board_class_from_compatible(lit("raspberrypi,model-zero-2-w\0brcm,bcm2837")) == BoardClass::Zero2);
    CHECK(board_class_from_compatible(lit("raspberrypi,3-model-a-plus\0brcm,bcm2837")) == BoardClass::Pi3);
    CHECK(board_class_from_compatible(lit("raspberrypi,4-model-b\0brcm,bcm2711")) == BoardClass::Pi4);
    CHECK(board_class_from_compatible(lit("raspberrypi,5-model-b\0brcm,bcm2712")) == BoardClass::Pi5);
    CHECK(board_class_from_compatible(lit("raspberrypi,500\0brcm,bcm2712")) == BoardClass::Pi5);
    CHECK(board_class_from_compatible("xunlong,orangepi-zero2w\nallwinner,sun50i-h618") == BoardClass::Other);
    CHECK(board_class_from_compatible("") == BoardClass::Other);
    BoardClass c;
    CHECK(parse_board_class("pi4", c) && c == BoardClass::Pi4);
    CHECK(parse_board_class("bcm2712", c) && c == BoardClass::Pi5); /* the scenes' older VHS_SOC names */
    CHECK(parse_board_class("bcm2837", c) && c == BoardClass::Pi3);
    CHECK(parse_board_class("zero2", c) && c == BoardClass::Zero2);
    CHECK(!parse_board_class("pi6", c));
}

void table_rules()
{
    /* the table's data: every class has a cell for every row, and no row has all of them Unknown */
    for (const FormatCandidate &c : candidate_table()) {
        bool any = false;
        for (int k = 0; k < 5; ++k) any = any || c.cell[k].badge != Badge::Unknown;
        CHECK(any);
        CHECK(c.basis != nullptr && c.basis[0] != 0);
        CHECK(c.gb_tenths > 0);
    }
    /* the numbers of plan 16.3 (the measured rows) */
    auto cell = [](EncKind e, VideoCodec v, int w, const char *preset, BoardClass b) {
        for (const FormatCandidate &c : candidate_table())
            if (c.enc == e && c.codec == v && c.w == w && std::string(c.preset) == preset) return cell_of(c, b);
        return Cell{Badge::Unknown, false};
    };
    CHECK(cell(EncKind::Hardware, VideoCodec::H264, 1280, "", BoardClass::Zero2).badge == Badge::Borderline);  /* 1.54 cores, 0.994x */
    CHECK(cell(EncKind::Hardware, VideoCodec::H264, 1280, "", BoardClass::Pi3).badge == Badge::Ok);           /* 1.09 cores */
    CHECK(cell(EncKind::Hardware, VideoCodec::H264, 1280, "", BoardClass::Pi4).badge == Badge::Ok);           /* 0.44 core */
    CHECK(cell(EncKind::Hardware, VideoCodec::H264, 1920, "", BoardClass::Zero2).badge == Badge::TooSlow);    /* 0.88x */
    CHECK(cell(EncKind::Hardware, VideoCodec::H264, 1920, "", BoardClass::Pi3).badge == Badge::Borderline);   /* 0.99x */
    CHECK(cell(EncKind::Hardware, VideoCodec::H264, 1920, "", BoardClass::Pi4).badge == Badge::Ok);           /* 0.91 core */
    CHECK(cell(EncKind::Hardware, VideoCodec::H264, 1920, "", BoardClass::Pi5).badge == Badge::Unknown);      /* none */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1920, "veryfast", BoardClass::Pi4).badge == Badge::TooSlow); /* 0.74x */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1920, "veryfast", BoardClass::Pi5).badge == Badge::Ok);   /* 1.16-1.73 cores */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1280, "veryfast", BoardClass::Pi4).badge == Badge::Borderline); /* 0.98x */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1280, "ultrafast", BoardClass::Zero2).badge == Badge::TooSlow); /* 3.0 cores */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1280, "ultrafast", BoardClass::Pi3).badge == Badge::Borderline); /* 0.996x */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1920, "ultrafast", BoardClass::Pi3).badge == Badge::TooSlow); /* 0.90x */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1920, "ultrafast", BoardClass::Pi4).badge == Badge::Borderline); /* 2.0 cores */
    CHECK(cell(EncKind::Software, VideoCodec::H264, 1280, "veryfast", BoardClass::Other).badge == Badge::Unknown);
    CHECK(std::string(badge_name(Badge::TooSlow)) == "Too slow");
}

void rows_per_board()
{
    const CameraSizes cam = sizes_of(position_b());

    /* Pi 4B (the canvas boards 2a, 2c, 2d): hardware 720p (Default) and 1080p, MJPEG 720p and 1080p; no Hardware / Software
     * rows twice, no 480p, nothing Borderline or Too slow (the software 1080p row is the hardware row's twin: not shown) */
    {
        BoardProfile p{BoardClass::Pi4, true};
        const std::vector<FormatRow> rows = format_rows(p, cam, nullptr);
        const std::vector<std::string> want = {"h264:1280x720", "h264:1920x1080", "mjpeg:1280x720", "mjpeg:1920x1080"};
        CHECK(ids(rows) == want);
        CHECK(rows[0].is_default && !rows[1].is_default);
        CHECK(rows[0].enc == EncKind::Hardware && rows[1].enc == EncKind::Hardware);
        CHECK(rows[2].enc == EncKind::Copy);
        for (const FormatRow &r : rows) CHECK(r.badge == Badge::Ok && r.selectable && r.warn.empty());
        CHECK_EQ(rows[0].name, std::string("Small (H.264)"));
        CHECK_EQ(rows[0].size_text, std::string("720p"));
        CHECK_EQ(rows[0].detail, std::string("About 1.8 GB per hour"));      /* no "Hardware," */
        CHECK_EQ(rows[1].detail, std::string("About 3.6 GB per hour"));
        CHECK_EQ(rows[2].name, std::string("Full quality (MJPEG)"));
        CHECK_EQ(rows[2].detail, std::string("Up to 12 GB per hour"));       /* MJPEG: the most per hour */
        CHECK_EQ(rows[3].detail, std::string("Up to 13 GB per hour"));
        for (const FormatRow &r : rows) { /* no Hardware or Software word anywhere in a row */
            CHECK(r.detail.find("Hardware") == std::string::npos && r.detail.find("Software") == std::string::npos);
            CHECK(r.name.find("Hardware") == std::string::npos && r.name.find("Software") == std::string::npos);
            CHECK(r.name.find("Smallest") == std::string::npos);
        }
    }
    /* Pi 5 (canvas 2b): x264 veryfast, 1080p the Default; no hardware rows */
    {
        BoardProfile p{BoardClass::Pi5, false};
        const std::vector<FormatRow> rows = format_rows(p, cam, nullptr);
        const std::vector<std::string> want = {"h264:1920x1080", "h264:1280x720", "mjpeg:1280x720", "mjpeg:1920x1080"};
        CHECK(ids(rows) == want);
        CHECK(rows[0].is_default && rows[0].enc == EncKind::Software && rows[1].enc == EncKind::Software);
        CHECK_EQ(rows[0].detail, std::string("About 2 GB per hour"));
        CHECK_EQ(rows[1].detail, std::string("About 1 GB per hour"));
        const EncoderPlan e = encoder_plan(p, rows[0].fmt);
        CHECK_EQ(e.ffname, std::string("libx264"));
        CHECK_EQ(e.preset, std::string("veryfast"));
        CHECK_EQ(e.crf, 26);
    }
    /* Zero 2 W: 640x480 hardware the Default; 720p Borderline (the line), 1080p Too slow (listed, not selectable) */
    {
        BoardProfile p{BoardClass::Zero2, true};
        const std::vector<FormatRow> rows = format_rows(p, cam, nullptr);
        const std::vector<std::string> want = {"h264:640x480", "mjpeg:1280x720", "mjpeg:1920x1080", "h264:1280x720", "h264:1920x1080"};
        CHECK(ids(rows) == want);
        CHECK(rows[0].is_default && rows[0].selectable && rows[0].badge == Badge::Ok);
    }
    /* Pi 3A+: hardware 720p the Default, 1080p Borderline */
    {
        BoardProfile p{BoardClass::Pi3, true};
        const std::vector<FormatRow> rows = format_rows(p, cam, nullptr);
        CHECK(rows[0].fmt.id() == "h264:1280x720" && rows[0].is_default);
        const FormatRow *r = find(rows, "h264:1920x1080");
        CHECK(r && r->badge == Badge::Borderline && r->selectable);
        CHECK_EQ(r->warn, std::string("May drop frames on this board"));
        CHECK(find(rows, "h264:640x480") != nullptr);
    }
    /* the tablet and other boards: no encoder was measured, MJPEG copy only (the Unknown rows are hidden) */
    {
        BoardProfile p{BoardClass::Other, false};
        const std::vector<FormatRow> rows = format_rows(p, cam, nullptr);
        for (const FormatRow &r : rows) CHECK(r.fmt.codec == VideoCodec::Mjpeg);
        CHECK(rows.size() == 2);
        CHECK(find(rows, "mjpeg:1280x720")->is_default);
    }
}

void borderline_and_too_slow()
{
    const CameraSizes cam = sizes_of(position_b());
    BoardProfile p{BoardClass::Zero2, true};
    const std::vector<FormatRow> rows = format_rows(p, cam, nullptr);
    const FormatRow *b = find(rows, "h264:1280x720");
    const FormatRow *t = find(rows, "h264:1920x1080");
    CHECK(b && t);
    CHECK(b->badge == Badge::Borderline && b->selectable);
    CHECK_EQ(b->warn, std::string(kBorderlineLine));
    CHECK_EQ(b->detail, std::string("About 1.8 GB per hour"));
    CHECK(t->badge == Badge::TooSlow && !t->selectable); /* Too slow: not selectable for recording */
    CHECK_EQ(t->detail, std::string(kTooSlowLine));
    CHECK(t->warn.empty());
    /* the order: OK rows, then Borderline, then Too slow, the Default first of all */
    CHECK(rows.front().is_default && rows.back().fmt.id() == "h264:1920x1080");
    CHECK(rows[rows.size() - 2].fmt.id() == "h264:1280x720");
    /* a stored Too slow format is never in force: the board default is */
    std::string note;
    const RecFormat eff = effective_format("h264:1920x1080", rows, p, &note);
    CHECK_EQ(eff.id(), std::string("h264:640x480"));
    CHECK(!note.empty());
    /* a Borderline one is */
    CHECK_EQ(effective_format("h264:1280x720", rows, p).id(), std::string("h264:1280x720"));
}

void unknown_is_hidden_and_fallbacks()
{
    const CameraSizes cam = sizes_of(position_b());
    /* hardware 480p on a Pi 4B was not measured: not listed; the 480p software row is measured but not offered there */
    {
        const std::vector<FormatRow> rows = format_rows(BoardProfile{BoardClass::Pi4, true}, cam, nullptr);
        CHECK(find(rows, "h264:640x480") == nullptr);
    }
    /* the hardware encoder missing on a board class that has it: the next entry of the table, said in the log */
    {
        std::vector<std::string> log;
        const std::vector<FormatRow> rows = format_rows(BoardProfile{BoardClass::Pi4, false}, cam, nullptr, &log);
        const FormatRow *r = find(rows, "h264:1280x720");
        CHECK(r && r->enc == EncKind::Software);
        CHECK(r && r->badge == Badge::Ok); /* x264 ultrafast 720p: OK on a Pi 4B (0.93) */
        const FormatRow *r1080 = find(rows, "h264:1920x1080");
        CHECK(r1080 && r1080->enc == EncKind::Software && r1080->badge == Badge::Borderline); /* ultrafast, 2.0 cores */
        CHECK(!log.empty());
        bool said = false;
        for (const std::string &l : log) said = said || l.find("hardware H.264 encoder is missing") != std::string::npos;
        CHECK(said);
        CHECK_EQ(encoder_plan(BoardProfile{BoardClass::Pi4, false}, r->fmt).preset, std::string("ultrafast"));
    }
    {
        /* the Zero 2 W without its node: 640x480 in software (OK, 0.95 core) and the default still exists */
        const std::vector<FormatRow> rows = format_rows(BoardProfile{BoardClass::Zero2, false}, cam, nullptr);
        const FormatRow *r = find(rows, "h264:640x480");
        CHECK(r && r->enc == EncKind::Software && r->badge == Badge::Ok && r->is_default);
        CHECK_EQ(encoder_plan(BoardProfile{BoardClass::Zero2, false}, r->fmt).ffname, std::string("libx264"));
    }
    /* a camera without 1080p: the 1080p rows are hidden; with no camera listed (nothing filtered) every row shows */
    {
        std::vector<CamMode> c270 = {cm(kMJPG, 1280, 720, {30}), cm(kMJPG, 640, 480, {30})};
        const std::vector<FormatRow> rows = format_rows(BoardProfile{BoardClass::Pi5, false}, sizes_of(c270), nullptr);
        CHECK(find(rows, "h264:1920x1080") == nullptr && find(rows, "mjpeg:1920x1080") == nullptr);
        CHECK(find(rows, "h264:1280x720") != nullptr);
        CHECK_EQ(effective_format("h264:1920x1080", rows, BoardProfile{BoardClass::Pi5, false}).id(), std::string("h264:1280x720"));
        const std::vector<FormatRow> all = format_rows(BoardProfile{BoardClass::Pi5, false}, CameraSizes(), nullptr);
        CHECK(find(all, "h264:1920x1080") != nullptr);
    }
}

void current_default_marks()
{
    const CameraSizes cam = sizes_of(position_b());
    BoardProfile p{BoardClass::Pi4, true};
    RecFormat cur;
    CHECK(parse_format_id("h264:1920x1080", cur));
    std::vector<FormatRow> rows = format_rows(p, cam, &cur);
    int n_cur = 0, n_def = 0;
    for (const FormatRow &r : rows) {
        n_cur += r.current;
        n_def += r.is_default;
    }
    CHECK_EQ(n_cur, 1);
    CHECK_EQ(n_def, 1);
    CHECK(find(rows, "h264:1920x1080")->current && !find(rows, "h264:1920x1080")->is_default);
    CHECK(rows[0].is_default && !rows[0].current); /* the Default stays on top whatever is in use */
    /* a new install: the format in use is the default: both marks on one row */
    CHECK(parse_format_id(board_default(p).id(), cur));
    rows = format_rows(p, cam, &cur);
    CHECK(rows[0].current && rows[0].is_default);
    /* a size of 0.1.3 outside the table stays visible, as the user's current format (MJPEG copy) */
    CHECK(parse_format_id("mjpeg:1024x576", cur));
    rows = format_rows(p, cam, &cur);
    const FormatRow *legacy = find(rows, "mjpeg:1024x576");
    CHECK(legacy && legacy->current && !legacy->is_default && legacy->selectable);
}

void defaults()
{
    CHECK_EQ(board_default(BoardProfile{BoardClass::Zero2, true}).id(), std::string("h264:640x480"));
    CHECK_EQ(board_default(BoardProfile{BoardClass::Pi3, true}).id(), std::string("h264:1280x720"));
    CHECK_EQ(board_default(BoardProfile{BoardClass::Pi4, true}).id(), std::string("h264:1280x720"));
    CHECK_EQ(board_default(BoardProfile{BoardClass::Pi5, false}).id(), std::string("h264:1920x1080"));
    CHECK_EQ(board_default(BoardProfile{BoardClass::Other, false}).id(), std::string("mjpeg:1280x720"));
    /* the encoder each default uses */
    CHECK(encoder_plan(BoardProfile{BoardClass::Zero2, true}, board_default(BoardProfile{BoardClass::Zero2, true})).ffname == "h264_v4l2m2m");
    EncoderPlan e = encoder_plan(BoardProfile{BoardClass::Pi4, true}, board_default(BoardProfile{BoardClass::Pi4, true}));
    CHECK_EQ(e.ffname, std::string("h264_v4l2m2m"));
    CHECK_EQ(e.kbps, 4000); /* 720p at 4 Mbit/s */
    CHECK_EQ(encoder_plan(BoardProfile{BoardClass::Pi4, true}, RecFormat{VideoCodec::H264, Size{1920, 1080}}).kbps, 8000);
    CHECK(encoder_plan(BoardProfile{BoardClass::Pi5, false}, board_default(BoardProfile{BoardClass::Pi5, false})).preset == "veryfast");
    CHECK(encoder_plan(BoardProfile{BoardClass::Pi4, true}, RecFormat{VideoCodec::Mjpeg, Size{1280, 720}}).ffname.empty());
}

void migration()
{
    const BoardProfile p4{BoardClass::Pi4, true};
    /* a new install (no settings file): the board default, no hint */
    FormatState s = migrate_format("", "", false, Size(), p4);
    CHECK_EQ(s.format, std::string("h264:1280x720"));
    CHECK_EQ(s.hint, std::string("done"));
    /* a user of 0.1.3 (a file without "format"): MJPEG copy at their video size, no Default mark, the hint pending */
    s = migrate_format("", "", true, Size{1280, 720}, p4);
    CHECK_EQ(s.format, std::string("mjpeg:1280x720"));
    CHECK_EQ(s.hint, std::string("pending"));
    s = migrate_format("", "", true, Size{1920, 1080}, p4);
    CHECK_EQ(s.format, std::string("mjpeg:1920x1080"));
    s = migrate_format("", "", true, Size{720, 1280}, p4); /* a turned camera's stored size */
    CHECK_EQ(s.format, std::string("mjpeg:1280x720"));
    s = migrate_format("", "", true, Size(), p4); /* no stored size: 1280x720, as 0.1.3 recorded */
    CHECK_EQ(s.format, std::string("mjpeg:1280x720"));
    /* already chosen: nothing changes (a restart, a second run) */
    s = migrate_format("h264:1920x1080", "done", true, Size{1280, 720}, p4);
    CHECK_EQ(s.format, std::string("h264:1920x1080"));
    CHECK_EQ(s.hint, std::string("done"));
    s = migrate_format("mjpeg:1280x720", "pending", true, Size(), p4);
    CHECK_EQ(s.hint, std::string("pending"));
    /* a damaged id is migrated again */
    s = migrate_format("nonsense", "", true, Size{1280, 720}, p4);
    CHECK_EQ(s.format, std::string("mjpeg:1280x720"));

    /* the migrated user is not on the default: no Default mark on their row, and the default row is still there */
    const CameraSizes cam = sizes_of(position_b());
    RecFormat cur;
    CHECK(parse_format_id("mjpeg:1280x720", cur));
    const std::vector<FormatRow> rows = format_rows(p4, cam, &cur);
    CHECK(find(rows, "mjpeg:1280x720")->current && !find(rows, "mjpeg:1280x720")->is_default);
    CHECK(find(rows, "h264:1280x720")->is_default);
    CHECK_EQ(effective_format("mjpeg:1280x720", rows, p4).id(), std::string("mjpeg:1280x720")); /* they keep MJPEG */

    /* the hint row: pending and an H.264 row to offer; gone when done; not shown on a board that has none */
    CHECK(hint_row_shown("pending", rows));
    CHECK(!hint_row_shown("done", rows));
    CHECK(!hint_row_shown("", rows));
    const std::vector<FormatRow> mj = format_rows(BoardProfile{BoardClass::Other, false}, cam, nullptr);
    CHECK(!hint_row_shown("pending", mj));
}

void settings_keys()
{
    Settings s;
    CHECK(s.format.empty() && s.format_hint.empty());
    s.format = "h264:1280x720";
    s.format_hint = "pending";
    Settings r;
    json::Value raw;
    CHECK(settings_from_json(settings_to_json(s, nullptr), r, &raw));
    CHECK_EQ(r.format, std::string("h264:1280x720"));
    CHECK_EQ(r.format_hint, std::string("pending"));
    CHECK(r == s);
    CHECK(settings_from_json(R"({"format":"mjpeg:1920x1080","format_hint":"sometimes"})", r, nullptr));
    CHECK_EQ(r.format, std::string("mjpeg:1920x1080"));
    CHECK(r.format_hint.empty()); /* a bad hint value is no value */
    /* a file of 0.1.3 has neither key */
    CHECK(settings_from_json(R"({"folder":"~/VHS","video_size":"1280x720"})", r, nullptr));
    CHECK(r.format.empty() && r.format_hint.empty());
    Settings o;
    apply_settings_overrides(o, "format=h264:1920x1080,format_hint=pending");
    CHECK_EQ(o.format, std::string("h264:1920x1080"));
    CHECK_EQ(o.format_hint, std::string("pending"));
}

void format_to_mode()
{
    RecFormat f;
    /* the Zero 2 W's default in position B: hardware H.264 640x480 from YUYV, no MJPEG decode */
    f = RecFormat{VideoCodec::H264, Size{640, 480}};
    ModeReq m = format_mode(f, EncKind::Hardware, position_b());
    CHECK(m.fourcc == kYUYV && m.w == 640 && m.h == 480 && m.fps == 30);
    /* the same format in software (the node is missing): MJPEG 640x480 (x264 reads the decoded frames) */
    m = format_mode(f, EncKind::Software, position_b());
    CHECK(m.fourcc == kMJPG && m.w == 640 && m.h == 480);
    /* position A has no YUYV: hardware from MJPEG 480x640 (the turned size) */
    m = format_mode(f, EncKind::Hardware, position_a());
    CHECK(m.fourcc == kMJPG && m.w == 480 && m.h == 640);
    /* 720p and 1080p: the camera's MJPEG at that size, turned in position A */
    f = RecFormat{VideoCodec::H264, Size{1280, 720}};
    m = format_mode(f, EncKind::Hardware, position_b());
    CHECK(m.fourcc == kMJPG && m.w == 1280 && m.h == 720 && m.fps == 30);
    m = format_mode(f, EncKind::Hardware, position_a());
    CHECK(m.fourcc == kMJPG && m.w == 720 && m.h == 1280);
    f = RecFormat{VideoCodec::Mjpeg, Size{1920, 1080}};
    m = format_mode(f, EncKind::Copy, position_b());
    CHECK(m.fourcc == kMJPG && m.w == 1920 && m.h == 1080);
    /* MJPEG copy at 480p never uses YUYV (a copy needs the camera's JPEG frames) */
    f = RecFormat{VideoCodec::Mjpeg, Size{640, 480}};
    m = format_mode(f, EncKind::Copy, position_b());
    CHECK(m.fourcc == kMJPG);
    /* a camera with no MJPEG at 30 fps: nothing to record from */
    CHECK(!format_mode(RecFormat{VideoCodec::H264, Size{1280, 720}}, EncKind::Software, {cm(kYUYV, 640, 480, {30})}).valid());
    /* the format follows the camera's other sizes: 1080p asked of a camera that stops at 720p maps to its nearest */
    m = format_mode(RecFormat{VideoCodec::Mjpeg, Size{1920, 1080}}, EncKind::Copy, {cm(kMJPG, 1280, 720, {30})});
    CHECK(m.w == 1280 && m.h == 720);
}

void watchdog()
{
    BehindWatch w;
    std::int64_t t = 0;
    const int cap = 100;
    std::uint64_t drops = 0;
    auto step = [&](int depth) {
        w.feed(t, depth, cap, drops);
        t += 250;
    };
    /* a queue that stays small, or that grows then drains, never asks */
    for (int i = 0; i < 80; ++i) step(2 + (i % 3));
    CHECK(!w.falling_behind() && !w.should_ask(t));
    w.reset();
    t = 0;
    for (int i = 0; i < 80; ++i) step(i < 30 ? i : 60 - i); /* up to 30 and down again */
    CHECK(!w.should_ask(t));
    /* the history is too short to say */
    w.reset();
    t = 0;
    for (int i = 0; i < 8; ++i) step(10 + 4 * i);
    CHECK(!w.falling_behind());
    /* a queue that keeps growing: asks once the window has filled and the depth is a third of the capacity */
    w.reset();
    t = 0;
    int asked_at = -1;
    for (int i = 0; i < 120; ++i) {
        step(std::min(cap, 5 + i * 2));
        if (w.should_ask(t) && asked_at < 0) asked_at = i;
    }
    CHECK(asked_at >= 19 && asked_at < 60); /* after the 6 s window, not at once */
    CHECK_EQ(w.asks(), 1);
    CHECK(w.open());
    CHECK(!w.should_ask(t)); /* one question open at a time */
    /* Cancel: no second question for a minute; then once more; then never again in this scene */
    w.cancelled(t);
    CHECK(!w.open());
    const std::int64_t cancel_t = t;
    bool again_early = false;
    while (t < cancel_t + 59000) {
        drops += 1;
        step(60);
        again_early = again_early || w.should_ask(t);
    }
    CHECK(!again_early);
    bool again = false;
    while (t < cancel_t + 90000 && !again) {
        drops += 1;
        step(60);
        again = w.should_ask(t);
    }
    CHECK(again);
    CHECK_EQ(w.asks(), 2);
    w.cancelled(t);
    bool third = false;
    for (int i = 0; i < 2000; ++i) {
        drops += 1;
        step(60);
        third = third || w.should_ask(t);
    }
    CHECK(!third); /* it may come back ONCE */
    /* the ring dropping frames asks too, even with a steady queue */
    w.reset();
    t = 0;
    drops = 0;
    for (int i = 0; i < 40; ++i) {
        drops += (i > 12) ? 1 : 0; /* a drop every step: 8 in the window */
        step(60);
    }
    CHECK(w.falling_behind());
    CHECK(w.should_ask(t));
    /* no queue (MJPEG copy): nothing to watch */
    w.reset();
    t = 0;
    for (int i = 0; i < 100; ++i) {
        w.feed(t, 0, 0, 0);
        t += 250;
    }
    CHECK(!w.falling_behind());
    /* the scene's reset starts again */
    w.reset();
    CHECK_EQ(w.asks(), 0);
}

/* the toolkit's comfortable list sizes at the harness's sizes, as the app logs them ("[vhs] list text: label L, value V, section S ... small C px;
 * row R"): ROW token, label, value, section head, CAPTION (14 px at least). The scene check "expect samepx" compares the real ones in the harness. */
struct TextAt {
    int w, h, row, text, value, section, caption;
};
const TextAt kTextAt[] = {{640, 480, 79, 34, 32, 26, 18}, {800, 480, 64, 28, 26, 22, 18}, {720, 720, 70, 30, 28, 24, 20}, {480, 800, 60, 26, 24, 20, 18},
                          {480, 640, 63, 28, 26, 22, 18}, {480, 480, 80, 34, 32, 26, 20}, {480, 320, 44, 20, 18, 16, 14}, {320, 480, 47, 20, 18, 16, 14}};

void list_text_rules()
{
    /* the rule: badge and mark at the value size, never under CAPTION (14 px at least); the label floor is the value size */
    const ListText a = make_list_text(18, 16, 12, 12);
    CHECK_EQ(a.small_px, 14);
    CHECK_EQ(a.badge_px(), 16);
    CHECK_EQ(a.label_floor(), 16);
    CHECK_EQ(a.detail_floor(), 14);
    const ListText b = make_list_text(18, 12, 12, 9);
    CHECK_EQ(b.badge_px(), 14); /* a value size under CAPTION: the badge takes CAPTION */
    CHECK_EQ(b.detail_floor(), 12);
    const ListText c = make_list_text(30, 26, 22, 20);
    CHECK_EQ(c.small_px, 20);
    CHECK_EQ(c.badge_px(), 26);
    /* the fit: the largest size at which the text fits, never under the floor, never over the start (a fake metric of 0.6 px per px) */
    auto width = [](const std::string &t, int px) { return static_cast<int>(t.size()) * px * 6 / 10; };
    CHECK_EQ(fit_px(width, "abcdefghij", 18, 16, 200), 18); /* fits at once */
    CHECK_EQ(fit_px(width, "abcdefghij", 18, 16, 6 * 17 + 2), 17); /* one px less */
    CHECK_EQ(fit_px(width, "abcdefghij", 18, 16, 10), 16);  /* never under the floor: the label is cut with dots then */
    CHECK_EQ(fit_px(width, "abcdefghij", 14, 16, 10), 14);  /* a start under the floor is kept */
    /* the wrap breaks at spaces only (10 px per character at 16 px: width = chars * 6): "H.264" and "720p" are never split */
    {
        auto w10 = [](const std::string &t, int px) { return static_cast<int>(t.size()) * px * 6 / 10; };
        const int px = 10; /* 6 px a character */
        auto lines = [&](const char *t, int chars) { return wrap_at_spaces(w10, t, px, chars * 6); };
        std::vector<std::string> l = lines("Small (H.264) 720p", 13); /* "Small (H.264)" is 13 characters */
        CHECK_EQ(static_cast<int>(l.size()), 2);
        CHECK(l[0] == "Small (H.264)");
        CHECK(l[1] == "720p");
        l = lines("Small (H.264) 720p", 9); /* "Small" "(H.264)" "720p": never inside the word */
        CHECK_EQ(static_cast<int>(l.size()), 3);
        CHECK(l[0] == "Small");
        CHECK(l[1] == "(H.264)");
        CHECK(l[2] == "720p");
        l = lines("H.264 1080p", 4); /* a word wider than the room stays whole on its own line */
        CHECK_EQ(static_cast<int>(l.size()), 2);
        CHECK(l[0] == "H.264");
        CHECK(l[1] == "1080p");
        l = lines("  two   spaces ", 40); /* runs of spaces count as one, the ends are dropped */
        CHECK_EQ(static_cast<int>(l.size()), 1);
        CHECK(l[0] == "two spaces");
        CHECK(lines("", 10).size() == 1);
        CHECK(join_lines(lines("Small (H.264) 720p", 13)) == std::string("Small (H.264)") + char(10) + "720p");
        for (int chars = 4; chars < 20; ++chars)
            for (const std::string &x : lines("Small (H.264) 720p MJPEG-ish", chars))
                CHECK(x.find("H.") == std::string::npos || x.find("H.264") != std::string::npos); /* the token is never cut */
    }
}

void format_layouts()
{
    /* the Format page's geometry at the QA sizes (tokens as the harness computes them at the densities of the scenes) */
    struct S {
        int w, h, body_y, target, row, list_row;
    };
    const S sizes[] = {{640, 480, 56, 79, 79, 56}, {800, 480, 56, 64, 64, 46}, {720, 720, 60, 70, 70, 50}, {480, 800, 56, 60, 60, 43},
                       {480, 640, 56, 63, 63, 45}, {480, 480, 56, 80, 80, 57}, {480, 320, 40, 44, 44, 31}, {320, 480, 40, 47, 47, 33}};
    for (const S &z : sizes) {
        CaptureLayoutIn in;
        in.w = z.w;
        in.h = z.h;
        in.body_y = z.body_y;
        in.target = z.target;
        in.square = 5 * z.w >= 4 * z.h && 4 * z.w <= 5 * z.h && z.h >= 400;
        ScenesLayoutIn si;
        si.base = in;
        si.row = z.row;
        si.list_row = z.list_row;
        const TextAt *ta = nullptr;
        for (const TextAt &x : kTextAt)
            if (x.w == z.w && x.h == z.h) ta = &x;
        CHECK(ta != nullptr);
        if (!ta) continue;
        CHECK_EQ(ta->row, z.row);
        const ListText t = make_list_text(ta->text, ta->value, ta->section, ta->caption);
        const FormatLayout f = format_layout(si, t);
        const Rect screen{0, 0, z.w, z.h};
        auto inside = [](const Rect &a, const Rect &b) { return a.x >= b.x && a.y >= b.y && a.right() <= b.right() && a.bottom() <= b.bottom(); };
        CHECK(inside(f.panel, screen));
        CHECK(inside(f.list, f.panel));
        CHECK(f.row_h >= z.row);                    /* a row that acts on a tap is at least ROW high */
        CHECK(f.row_h_warn > f.row_h);
        CHECK(f.name_line + f.detail_line <= f.row_h);
        CHECK(f.name_line + f.detail_line + f.warn_line <= f.row_h_warn);
        CHECK(f.radio_d <= f.row_h && f.mark_h <= f.name_line + 2);
        /* the text is the list's: the same px as every other list row, the badge and mark never under CAPTION and never under 14 px */
        CHECK_EQ(f.txt.text_px, t.text_px);
        CHECK_EQ(f.txt.value_px, t.value_px);
        CHECK(f.txt.badge_px() >= t.value_px && f.txt.badge_px() >= 14 && f.txt.badge_px() >= ta->caption);
        CHECK_EQ(f.name_line, t.text_px * 5 / 4);
        CHECK_EQ(f.detail_line, t.value_px * 5 / 4);
        CHECK(f.txt.text_px >= 14 && f.txt.value_px >= 14);
        /* the text column keeps a width worth having beside the radio and the badge */
        CHECK(f.list.w - (f.pad_l + f.radio_d + f.gap + f.badge_w + f.pad_r) >= 5 * f.txt.text_px);
        CHECK(f.square == in.square);
    }
    /* the small board (44 px target, ROW 44): the list's 18 / 16 type, rows of two lines (22 + 20 + 14) */
    CaptureLayoutIn in;
    in.w = 480;
    in.h = 320;
    in.body_y = 40;
    in.target = 44;
    ScenesLayoutIn si;
    si.base = in;
    si.row = 44;
    si.list_row = 31;
    const FormatLayout f = format_layout(si, make_list_text(18, 16, 12, 10));
    CHECK_EQ(f.name_line, 22);
    CHECK_EQ(f.detail_line, 20);
    CHECK_EQ(f.row_h, 56);
    CHECK_EQ(f.row_h_warn, 78); /* 56 + a 20 px line + 2 */
    CHECK_EQ(f.txt.text_px, 18);
    CHECK_EQ(f.txt.value_px, 16);
    CHECK_EQ(f.txt.badge_px(), 16);
    CHECK_EQ(f.radio_d, 16);
}

} // namespace

void test_formats()
{
    text_and_ids();
    board_classes();
    table_rules();
    rows_per_board();
    borderline_and_too_slow();
    unknown_is_hidden_and_fallbacks();
    current_default_marks();
    defaults();
    migration();
    settings_keys();
    format_to_mode();
    watchdog();
    list_text_rules();
    format_layouts();
}
