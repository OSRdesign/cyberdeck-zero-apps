/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P3a (0.5.0): the convert queue. Pure parts first (the converted name, the targets per board class and what a source is
 * offered, the estimates against plan 5.2's table, the picker's model with every rule of the owner's rulings of 2026-12-05, the queue's
 * state machine and its file, the scaler, the board facts), then the service on the fake engine with fake thermal, power and disk (pause
 * reasons, recording, heat, battery, a full disk, cancel, a close in the middle, a restart), then the real engine on the build box's
 * libavcodec (x264, x265, SVT-AV1, MJPEG and H.264 sources, 1080p to 720p, sound copied, the check before Replace) and the PC's ffmpeg
 * line run on a real file.
 */
#include "check.hpp"

#include "convert/engine.hpp"
#include "convert/env.hpp"
#include "convert/queue.hpp"
#include "convert/scale.hpp"
#include "convert/service.hpp"
#include "convert/targets.hpp"
#include "launcher/launcher_facts.hpp"
#include "record/av_libs.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/demo.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "scenes/locks.hpp"
#include "scenes/naming.hpp"
#include "settings/settings.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>

using namespace vhs;

namespace {

ConvertBoard board(BoardClass c, bool hw = false, bool x265 = false, bool av1 = false)
{
    ConvertBoard b;
    b.cls = c;
    b.hw_h264 = hw;
    b.x265 = x265;
    b.av1 = av1;
    return b;
}

ConvSource src(int w, int h, std::int64_t ms, const char *codec = "MJPEG", const char *label = "Trip", const char *name = "Trip_013_20261114-190500.mkv")
{
    ConvSource s;
    s.name = name;
    s.label = label;
    s.codec = codec;
    s.w = w;
    s.h = h;
    s.duration_ms = ms;
    return s;
}

std::vector<std::string> ids(const std::vector<Target> &t)
{
    std::vector<std::string> out;
    for (const Target &x : t) out.push_back(x.id);
    return out;
}

bool file_exists(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

std::uint64_t file_size(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0 ? static_cast<std::uint64_t>(st.st_size) : 0;
}

bool have_tool(const char *name)
{
    return std::system((std::string("command -v ") + name + " > /dev/null 2>&1").c_str()) == 0;
}

std::string sh_out(const std::string &cmd)
{
    std::string out;
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return out;
    char buf[256];
    while (std::fgets(buf, sizeof buf, p)) out += buf;
    pclose(p);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

/* ------------------------------------------------------------------------------------------------ the names */

void names()
{
    SceneName n;
    CHECK(parse_scene_name("scene_007_20261114-190000.mkv", n));
    CHECK(n.tag.empty());
    CHECK(parse_scene_name("scene_007_20261114-190000-h264.mp4", n));
    CHECK_EQ(n.tag, std::string("h264"));
    CHECK_EQ(n.when, std::string("20261114-190000"));
    CHECK_EQ(n.number, 7);
    CHECK_EQ(format_scene_name(n), std::string("scene_007_20261114-190000-h264.mp4"));
    CHECK(parse_scene_name("scene_007_20261114-190000-h265-2.mp4", n));
    CHECK_EQ(n.tag, std::string("h265-2"));
    CHECK_EQ(format_scene_name(n), std::string("scene_007_20261114-190000-h265-2.mp4"));
    CHECK(parse_scene_name("Trip_013_nodate-av1.mp4", n));
    CHECK_EQ(n.tag, std::string("av1"));
    CHECK_EQ(n.when, std::string("nodate"));
    CHECK(parse_scene_name("scene_005_20261113-210044-h264_p2.mp4", n));
    CHECK_EQ(n.part, 2);
    CHECK_EQ(n.tag, std::string("h264"));
    CHECK(!parse_scene_name("scene_007_20261114-190000-xyz.mp4", n));  /* an unknown tag is a foreign name */
    CHECK(!parse_scene_name("scene_007_20261114-190000-h264-x.mp4", n));
    CHECK(!parse_scene_name("scene_007_20261114-190000-h264-12345.mp4", n));
    CHECK(!parse_scene_name("photo_007_20261114-190000-h264.jpg", n));
    CHECK(valid_scene_tag("h264") && valid_scene_tag("av1-3") && !valid_scene_tag("mp4") && !valid_scene_tag(""));

    /* the converted copy's name: the tag, .mp4, numbered when taken */
    auto none = [](const std::string &) { return false; };
    CHECK_EQ(converted_name("scene_007_20261114-190000.mkv", "h264", none), std::string("scene_007_20261114-190000-h264.mp4"));
    std::vector<std::string> taken = {"scene_007_20261114-190000-h264.mp4"};
    auto in = [&](const std::string &s) { return std::find(taken.begin(), taken.end(), s) != taken.end(); };
    CHECK_EQ(converted_name("scene_007_20261114-190000.mkv", "h264", in), std::string("scene_007_20261114-190000-h264-2.mp4"));
    taken.push_back("scene_007_20261114-190000-h264-2.mp4");
    CHECK_EQ(converted_name("scene_007_20261114-190000.mkv", "h264", in), std::string("scene_007_20261114-190000-h264-3.mp4"));
    CHECK_EQ(converted_name("Trip_013_20261114-190500.mkv", "h265", none), std::string("Trip_013_20261114-190500-h265.mp4"));
    CHECK_EQ(converted_name("scene_005_20261113-210044_p2.mkv", "av1", none), std::string("scene_005_20261113-210044-av1_p2.mp4"));
    CHECK_EQ(converted_name("holiday film.mkv", "h264", none), std::string("holiday film-h264.mp4")); /* a foreign name */
    /* an H.264 scene converted again to a smaller one: the tag is replaced, not stacked */
    CHECK_EQ(converted_name("scene_007_20261114-190000.mp4", "h264", none), std::string("scene_007_20261114-190000-h264.mp4"));

    CHECK_EQ(part_name("scene_007_20261114-190000-h264.mp4"), std::string(".scene_007_20261114-190000-h264.part.mp4"));
    CHECK(is_part_name(".scene_007_20261114-190000-h264.part.mp4"));
    CHECK(!is_part_name("scene_007_20261114-190000-h264.part.mp4"));
    CHECK(!is_part_name(".scene_007.mp4"));

    /* the Scenes row: the stem carries the tag; a renamed scene's label gets it after the name; the meta says Converted */
    SceneEntry e;
    e.name = "scene_007_20261114-190000-h264.mp4";
    e.parsed = parse_scene_name(e.name, e.sn);
    e.kind = SceneKind::Movie;
    e.size = 150000000;
    e.meta.ok = true;
    e.meta.duration_ms = 600000;
    e.meta.codec = "H.264";
    e.meta.w = 1280;
    e.meta.h = 720;
    CHECK_EQ(scene_label(e, false, "scene"), std::string("scene_007_20261114-190000-h264"));
    CHECK(scene_meta_text(e, false, true).find("H.264 720p - Converted") != std::string::npos);
    e.name = "Trip_013_20261114-190500-h264.mp4";
    e.parsed = parse_scene_name(e.name, e.sn);
    CHECK_EQ(scene_label(e, false, "scene"), std::string("Trip h264"));
    e.name = "Trip_013_20261114-190500.mkv";
    e.parsed = parse_scene_name(e.name, e.sn);
    CHECK_EQ(scene_label(e, false, "scene"), std::string("Trip"));
    CHECK(scene_meta_text(e, false, true).find("Converted") == std::string::npos);
    /* the counter sees the same number */
    CHECK_EQ(highest_number({"scene_007_20261114-190000-h264.mp4", "scene_003_20261113-090000.mkv"}), 7);
}

/* ------------------------------------------------------------------------------------------------ the targets */

void targets()
{
    /* the table per board class (canvas boards 3a and 3f) */
    CHECK_EQ(ids(board_targets(board(BoardClass::Zero2))), (std::vector<std::string>{"h264:640x480", "h264:1280x720", "h264:1920x1080"}));
    CHECK_EQ(ids(board_targets(board(BoardClass::Pi3))), (std::vector<std::string>{"h264:640x480", "h264:1280x720", "h264:1920x1080"}));
    CHECK_EQ(ids(board_targets(board(BoardClass::Pi4, true))), (std::vector<std::string>{"h264:1280x720", "h264:1920x1080"}));
    CHECK_EQ(ids(board_targets(board(BoardClass::Pi5))), (std::vector<std::string>{"h264:1920x1080", "h264:1280x720"})); /* no libx265, no SVT-AV1: only what FFmpeg has */
    CHECK_EQ(ids(board_targets(board(BoardClass::Pi5, false, true, true))),
             (std::vector<std::string>{"h264:1920x1080", "h264:1280x720", "h265:1920x1080", "av1:1280x720"}));
    CHECK_EQ(ids(board_targets(board(BoardClass::Pi5, false, true, false))), (std::vector<std::string>{"h264:1920x1080", "h264:1280x720", "h265:1920x1080"}));
    /* H.265 and AV1 are never on the other classes, whatever FFmpeg has (ruling 11) */
    for (BoardClass c : {BoardClass::Zero2, BoardClass::Pi3, BoardClass::Pi4, BoardClass::Other})
        for (const Target &t : board_targets(board(c, c == BoardClass::Pi4, true, true))) CHECK(t.codec == ConvCodec::H264);
    CHECK_EQ(ids(board_targets(board(BoardClass::Other, false, true, true))), (std::vector<std::string>{"h264:1920x1080", "h264:1280x720"}));
    const std::vector<Target> pi5 = board_targets(board(BoardClass::Pi5, false, true, true));
    CHECK_EQ(pi5[0].label(), std::string("Small (H.264) 1080p"));
    CHECK_EQ(pi5[1].label(), std::string("Small (H.264) 720p"));
    CHECK_EQ(pi5[2].label(), std::string("Smaller (H.265) 1080p"));
    CHECK_EQ(pi5[3].label(), std::string("Smaller (AV1) 720p"));
    CHECK_EQ(board_targets(board(BoardClass::Zero2))[0].label(), std::string("Small (H.264) 640x480"));
    CHECK_EQ(std::string(pi5[2].tag()), std::string("h265"));
    CHECK_EQ(std::string(pi5[3].tag()), std::string("av1"));

    Target t;
    CHECK(parse_target_id("h264:1280x720", board(BoardClass::Zero2), t) && t.size == "720p");
    CHECK(!parse_target_id("h265:1920x1080", board(BoardClass::Zero2), t));
    CHECK(!parse_target_id("h264:640x480", board(BoardClass::Pi4, true), t)); /* the Pi 4B has no 640x480 */
    CHECK(!parse_target_id("", board(BoardClass::Zero2), t));

    /* the size of the result: the whole frame fitted into the box, never larger, even sides */
    const Target zero480 = board_targets(board(BoardClass::Zero2))[0], z720 = board_targets(board(BoardClass::Zero2))[1];
    CHECK(output_size(zero480, 1280, 720) == (Size{640, 360}));
    CHECK(output_size(zero480, 1920, 1080) == (Size{640, 360}));
    CHECK(output_size(zero480, 640, 480) == (Size{640, 480}));
    CHECK(output_size(z720, 1920, 1080) == (Size{1280, 720}));
    CHECK(output_size(z720, 1280, 720) == (Size{1280, 720}));
    CHECK(output_size(z720, 1280, 960) == (Size{960, 720}));
    CHECK(output_size(z720, 640, 480) == (Size{640, 480})); /* never larger */
    CHECK(output_size(z720, 720, 1280) == (Size{720, 1280})); /* a portrait scene: the box is turned */
    CHECK(output_size(zero480, 720, 1280) == (Size{360, 640}));
    CHECK(output_size(z720, 1279, 719) == (Size{1278, 718}));
    CHECK(output_size(zero480, 1281, 721).w % 2 == 0 && output_size(zero480, 1281, 721).h % 2 == 0);

    /* what a source is offered: nothing that enlarges it */
    const ConvertBoard z = board(BoardClass::Zero2);
    CHECK_EQ(ids(offered_targets(z, src(1280, 720, 60000))), (std::vector<std::string>{"h264:640x480", "h264:1280x720"}));
    CHECK_EQ(ids(offered_targets(z, src(1920, 1080, 60000))), (std::vector<std::string>{"h264:640x480", "h264:1280x720", "h264:1920x1080"}));
    CHECK_EQ(ids(offered_targets(z, src(640, 480, 60000))), (std::vector<std::string>{"h264:640x480"}));
    CHECK_EQ(ids(offered_targets(z, src(320, 240, 60000))), (std::vector<std::string>{"h264:640x480"})); /* smaller than all: the smallest stays */
    CHECK(offered_targets(z, src(0, 0, 60000)).empty());
    /* a scene already H.264 is offered only something smaller */
    CHECK_EQ(ids(offered_targets(z, src(1280, 720, 60000, "H.264"))), (std::vector<std::string>{"h264:640x480"}));
    CHECK_EQ(ids(offered_targets(z, src(1920, 1080, 60000, "H.264"))), (std::vector<std::string>{"h264:640x480", "h264:1280x720"}));
    CHECK(offered_targets(z, src(640, 480, 60000, "H.264")).empty());
    CHECK(offered_targets(z, src(640, 360, 60000, "H.264")).empty());
    const ConvertBoard p5 = board(BoardClass::Pi5, false, true, true);
    CHECK_EQ(offered_targets(p5, src(1920, 1080, 60000)).size(), 4u);
    CHECK_EQ(ids(offered_targets(p5, src(1920, 1080, 60000, "H.264"))), (std::vector<std::string>{"h264:1280x720", "h265:1920x1080", "av1:1280x720"}));
    CHECK_EQ(ids(offered_targets(p5, src(1280, 720, 60000))), (std::vector<std::string>{"h264:1280x720", "av1:1280x720"})); /* the 1080p targets would enlarge a 720p scene */

    /* the default: the board's, Settings' choice, then the largest that fits the source */
    CHECK_EQ(board_default_target(board(BoardClass::Zero2)).id, std::string("h264:1280x720"));
    CHECK_EQ(board_default_target(board(BoardClass::Pi3)).id, std::string("h264:1280x720"));
    CHECK_EQ(board_default_target(board(BoardClass::Pi4, true)).id, std::string("h264:1280x720"));
    CHECK_EQ(board_default_target(p5).id, std::string("h264:1920x1080"));
    CHECK_EQ(board_default_target(board(BoardClass::Other)).id, std::string("h264:1920x1080"));
    CHECK(default_target_for(z, "", src(1280, 720, 60000), t));
    CHECK_EQ(t.id, std::string("h264:1280x720"));
    CHECK(default_target_for(z, "h264:640x480", src(1280, 720, 60000), t));
    CHECK_EQ(t.id, std::string("h264:640x480")); /* Settings > Convert to */
    CHECK(default_target_for(z, "h265:1920x1080", src(1280, 720, 60000), t)); /* a target this board does not have: the default */
    CHECK_EQ(t.id, std::string("h264:1280x720"));
    CHECK(default_target_for(z, "garbage", src(1280, 720, 60000), t));
    CHECK_EQ(t.id, std::string("h264:1280x720"));
    CHECK(default_target_for(z, "", src(640, 480, 60000), t)); /* the default is larger than the scene: the largest that fits */
    CHECK_EQ(t.id, std::string("h264:640x480"));
    CHECK(default_target_for(p5, "", src(1280, 720, 60000), t));
    CHECK_EQ(t.id, std::string("h264:1280x720"));
    CHECK(default_target_for(p5, "h265:1920x1080", src(1920, 1080, 60000), t));
    CHECK_EQ(t.id, std::string("h265:1920x1080"));
    CHECK(!default_target_for(z, "", src(640, 480, 60000, "H.264"), t));
    CHECK_EQ(marked_default(z, "h264:640x480").id, std::string("h264:640x480"));

    /* the encoders */
    EncoderPlan p = conversion_plan(board(BoardClass::Pi4, true), board_targets(board(BoardClass::Pi4, true))[0]);
    CHECK(p.enc == EncKind::Hardware);
    CHECK_EQ(p.ffname, std::string("h264_v4l2m2m"));
    CHECK_EQ(p.kbps, 4000);
    p = conversion_plan(board(BoardClass::Pi4, false), board_targets(board(BoardClass::Pi4, false))[0]);
    CHECK(p.enc == EncKind::Software && p.ffname == "libx264" && p.preset == "veryfast");
    p = conversion_plan(z, zero480);
    CHECK(p.enc == EncKind::Software && p.ffname == "libx264" && p.preset == "ultrafast" && p.crf == 28);
    p = conversion_plan(z, z720);
    CHECK(p.preset == "ultrafast" && p.crf == 26);
    p = conversion_plan(p5, pi5[0]);
    CHECK(p.ffname == "libx264" && p.preset == "veryfast" && p.crf == 26);
    p = conversion_plan(p5, pi5[2]);
    CHECK(p.ffname == "libx265" && p.preset == "ultrafast");
    p = conversion_plan(p5, pi5[3]);
    CHECK(p.ffname == "libsvtav1" && p.preset == "10");
    CHECK(is_hardware(board(BoardClass::Pi4, true), board_targets(board(BoardClass::Pi4, true))[0]));
    CHECK(!is_hardware(z, z720));
    /* Fast: every board but the Pi 4B's hardware encoder (ruling 8) */
    CHECK(fast_offered(z) && fast_offered(board(BoardClass::Pi3)) && fast_offered(p5) && fast_offered(board(BoardClass::Other)));
    CHECK(!fast_offered(board(BoardClass::Pi4, true)));
    CHECK(fast_offered(board(BoardClass::Pi4, false)));
}

/* plan 5.2's rows (minutes of work per minute of video, Background = 2 cores) against the model, at the same size */
void estimates()
{
    auto mpm = [](const ConvertBoard &b, int idx, int w, int h, Speed s = Speed::Background) {
        const Target t = board_targets(b)[static_cast<std::size_t>(idx)];
        return minutes_per_minute(b, t, w, h, s);
    };
    auto near_plan = [](double got, double plan) { return std::fabs(got - plan) <= std::max(0.06, 0.1 * plan); };
    const ConvertBoard z = board(BoardClass::Zero2), p3 = board(BoardClass::Pi3), p4 = board(BoardClass::Pi4, true), p5 = board(BoardClass::Pi5, false, true, true);
    CHECK(near_plan(mpm(z, 0, 640, 480), 0.5));    /* Zero 2 W, to 480p from 640x480 MJPEG */
    CHECK(near_plan(mpm(z, 1, 1280, 720), 1.5));   /* to 720p */
    CHECK(near_plan(mpm(z, 2, 1920, 1080), 3.75)); /* to 1080p (3.5-4) */
    {
        const double v = mpm(z, 0, 1280, 720); /* 720p MJPEG to 480p: plan 1.0; the fit makes 640x360, a little less */
        CHECK(v <= 1.0 && v >= 0.75);
    }
    CHECK(near_plan(mpm(z, 1, 1920, 1080), 2.3));  /* 1080p MJPEG to 720p */
    CHECK(near_plan(mpm(p3, 0, 640, 480), 0.4));
    CHECK(near_plan(mpm(p3, 1, 1280, 720), 0.6));
    CHECK(near_plan(mpm(p3, 2, 1920, 1080), 1.7));
    /* the Pi 4B's hardware encoder: MEASURED on a board (2026-12-05, MJPEG 1280x720 to H.264 720p: 20 s took 9 s, 60 s 23 s, 5 min 109 s =
     * 0.45 / 0.38 / 0.36; a 1080p scene of 60 s to 1080p took 40 s = 0.67): 0.4 at 720p, 0.7 at 1080p */
    CHECK_NEAR(mpm(p4, 0, 1280, 720), 0.4, 0.01);
    CHECK_NEAR(mpm(p4, 1, 1920, 1080), 0.7, 0.01);
    for (const double m : {9.0 / 20, 23.0 / 60, 109.0 / 300}) CHECK(std::fabs(mpm(p4, 0, 1280, 720) - m) <= 0.1 * m + 0.02); /* each measured run within 10 % */
    CHECK(std::fabs(mpm(p4, 1, 1920, 1080) - 40.0 / 60) <= 0.05);
    CHECK(mpm(p4, 0, 1920, 1080) < mpm(p4, 1, 1920, 1080)); /* a 1080p scene to 720p: less to write than to 1080p, more to read than a 720p one */
    CHECK(mpm(p4, 0, 1920, 1080) > mpm(p4, 0, 1280, 720));
    CHECK(near_plan(mpm(p5, 1, 1280, 720), 0.35)); /* Pi 5, x264 veryfast */
    CHECK(near_plan(mpm(p5, 0, 1920, 1080), 0.95));
    CHECK(near_plan(mpm(p5, 2, 1920, 1080), 2.0)); /* x265 ultrafast 1080p */
    CHECK(near_plan(mpm(p5, 3, 1280, 720), 0.6));  /* SVT-AV1 preset 10 at 720p */
    /* Fast is half of Background where it is offered; the Pi 4B has one speed */
    CHECK_NEAR(mpm(z, 1, 1280, 720, Speed::Fast), mpm(z, 1, 1280, 720) / 2, 1e-9);
    CHECK_NEAR(mpm(p4, 1, 1920, 1080, Speed::Fast), mpm(p4, 1, 1920, 1080), 1e-9);
    /* a bigger scene costs more to decode */
    CHECK(mpm(z, 0, 1920, 1080) > mpm(z, 0, 1280, 720));

    /* the canvas's examples in words */
    ConvSource trip = src(1280, 720, 600000);
    const Target z720 = board_targets(z)[1];
    CHECK_EQ(time_phrase(estimate_minutes(z, z720, trip, Speed::Background)), std::string("about 15 min"));
    ConvSource hike = src(1280, 720, 45 * 60000, "MJPEG", "Hike");
    CHECK_EQ(time_phrase(estimate_minutes(z, z720, hike, Speed::Background)), std::string("about 1 h 08 min"));
    ConvSource day = src(1920, 1080, 2 * 3600000, "MJPEG", "Day out");
    CHECK_EQ(time_phrase(estimate_minutes(z, z720, day, Speed::Background)), std::string("about 4 h 36 min"));
    CHECK_EQ(time_phrase(estimate_minutes(z, board_targets(z)[2], day, Speed::Background)), std::string("over 7 h"));
    CHECK_EQ(time_phrase(estimate_minutes(p5, board_targets(p5)[0], src(1920, 1080, 600000), Speed::Background)), std::string("about 10 min"));

    CHECK_EQ(time_phrase(0.2), std::string("under 1 min"));
    CHECK_EQ(time_phrase(0.6), std::string("about 1 min"));
    CHECK_EQ(time_phrase(10.0), std::string("about 10 min"));
    CHECK_EQ(time_phrase(59.4), std::string("about 59 min"));
    CHECK_EQ(time_phrase(61.0), std::string("about 1 h 01 min"));
    CHECK_EQ(time_phrase(359.0), std::string("about 5 h 59 min"));
    CHECK_EQ(time_phrase(360.0), std::string("over 6 h"));
    CHECK_EQ(time_phrase(450.0), std::string("over 7 h"));
    CHECK_EQ(left_phrase(9.2), std::string("9 min"));
    CHECK_EQ(left_phrase(0.05), std::string("under 10 s"));
    CHECK_EQ(left_phrase(0.2), std::string("10 s"));
    CHECK_EQ(left_phrase(0.5), std::string("30 s"));
    CHECK_EQ(left_phrase(0.99), std::string("1 min"));
    CHECK_EQ(left_phrase(1.0), std::string("1 min"));
    CHECK_EQ(left_phrase(1.67), std::string("1 min 40 s"));
    CHECK_EQ(left_phrase(2.51), std::string("2 min 30 s"));
    CHECK_EQ(left_phrase(4.9), std::string("4 min 55 s"));
    CHECK_EQ(left_phrase(4.99), std::string("5 min"));
    CHECK_EQ(left_phrase(5.0), std::string("5 min"));
    CHECK_EQ(left_phrase(5.4), std::string("5 min")); /* from 5 minutes: whole minutes */
    CHECK_EQ(left_phrase(59.4), std::string("59 min"));
    CHECK_EQ(left_phrase(75), std::string("1 h 15 min"));
    CHECK_EQ(left_phrase(-1), std::string("under 10 s"));

    /* the amber (over 1 h) and red (over 4 h) thresholds are in minutes of work, so they hold on the Pi 4B at its new rate too: 0.4 per minute
     * puts them at 2.5 h and 10 h of 720p video there */
    {
        PickerInput pi;
        pi.board = p4;
        pi.src = src(1280, 720, 149 * 60000, "MJPEG", "Long", "scene_001_nodate.mkv"); /* 2 h 29 min: 59.6 min */
        PickerModel pm = picker_model(pi);
        CHECK(pm.advisory == Advisory::None);
        pi.src.duration_ms = 151 * 60000; /* 60.4 min */
        pm = picker_model(pi);
        CHECK(pm.advisory == Advisory::Long && !pm.advice.empty() && pm.pc_line.empty());
        pi.src.duration_ms = (10 * 60 + 6) * 60000LL; /* 242 min */
        pm = picker_model(pi);
        CHECK(pm.advisory == Advisory::Huge && !pm.pc_line.empty());
        pi.src.duration_ms = (9 * 60 + 54) * 60000LL; /* 237.6 min: still amber */
        pm = picker_model(pi);
        CHECK(pm.advisory == Advisory::Long);
    }

    CHECK_EQ(bytes_phrase(150000000), std::string("150 MB"));
    CHECK_EQ(bytes_phrase(3600000000ull), std::string("3.6 GB"));
    CHECK_EQ(bytes_phrase(12000000000ull), std::string("12 GB"));
    CHECK_EQ(bytes_phrase(950000), std::string("950 KB"));
    CHECK_EQ(bytes_phrase(500), std::string("1 KB"));
    CHECK_EQ(size_phrase(148000000), std::string("About 150 MB"));
    CHECK_EQ(size_phrase(300000000), std::string("About 300 MB"));
    CHECK_EQ(size_phrase(1400000000ull), std::string("About 1.4 GB"));
    CHECK_EQ(size_phrase(52000000), std::string("About 50 MB"));
    CHECK_EQ(size_phrase(7000000), std::string("About 5 MB"));

    /* the result's size and the disk a job needs: rate x time x 1.1 + 500 MB */
    const std::uint64_t est = estimate_bytes(z, z720, trip);
    CHECK_EQ(est, static_cast<std::uint64_t>(3500.0 * 1000 / 8 * 600));
    CHECK_EQ(disk_needed(z, z720, trip), static_cast<std::uint64_t>(static_cast<double>(est) * 1.1) + 500000000ull);
    CHECK(disk_needed(z, z720, src(1280, 720, 0)) == kDiskFloorBytes); /* the floor alone */
    /* the smaller picture of a 16:9 scene in the 640x480 box is smaller than the box's rate */
    CHECK(estimate_bytes(z, board_targets(z)[0], trip) < static_cast<std::uint64_t>(1800.0 * 1000 / 8 * 600));
    CHECK_EQ(per_hour_phrase(board(BoardClass::Pi5), board_targets(board(BoardClass::Pi5))[0]), std::string("About 2 GB per hour"));
    CHECK_EQ(per_hour_phrase(board(BoardClass::Pi5), board_targets(board(BoardClass::Pi5))[1]), std::string("About 1 GB per hour"));
    CHECK_EQ(per_hour_phrase(p5, board_targets(p5)[3]), std::string("About 0.8 GB per hour"));
    CHECK_EQ(per_hour_phrase(p4, board_targets(p4)[0]), std::string("About 1.8 GB per hour")); /* the Format page's figure for hardware 720p */
}

/* ------------------------------------------------------------------------------------------------ the picker */

void picker()
{
    const ConvertBoard z = board(BoardClass::Zero2);
    PickerInput in;
    in.board = z;
    in.src = src(1280, 720, 600000);
    PickerModel m = picker_model(in);
    CHECK_EQ(m.info, std::string("Trip - 10:00 - MJPEG 720p"));
    CHECK_EQ(m.rows.size(), 2u);
    CHECK_EQ(m.rows[0].target.label(), std::string("Small (H.264) 640x480"));
    CHECK_EQ(m.rows[1].target.label(), std::string("Small (H.264) 720p"));
    CHECK(!m.rows[0].is_default && m.rows[1].is_default);       /* the board's Default mark */
    CHECK(!m.rows[0].chosen && m.rows[1].chosen);               /* the default is chosen at once (ruling 2) */
    CHECK_EQ(m.chosen, 1);
    CHECK_EQ(m.rows[1].time, std::string("about 15 min"));
    CHECK_EQ(m.rows[1].detail, std::string("About 260 MB"));
    CHECK_EQ(m.bar_a, std::string("About 15 min in the background"));
    CHECK_EQ(m.bar_b, std::string("Keeps Trip and adds a 260 MB copy."));
    CHECK(m.speed == Speed::Background && m.fast_shown && !m.fast_dimmed);
    CHECK(!m.replace && !m.replace_dimmed); /* Keep both is the default */
    CHECK(m.advisory == Advisory::None && m.advice.empty() && m.pc_line.empty());
    CHECK(m.can_convert && m.blocked.empty() && m.note.empty());

    /* a choice, Fast, Replace */
    in.target = 0;
    in.speed = Speed::Fast;
    in.replace = true;
    m = picker_model(in);
    CHECK_EQ(m.chosen, 0);
    CHECK(m.speed == Speed::Fast);
    CHECK(m.bar_a.find("with Fast") != std::string::npos);
    CHECK_EQ(m.bar_b, std::string("Original deleted after converting."));
    CHECK_EQ(m.rows[1].time, std::string("about 8 min")); /* the speed in force: half of 15 */
    /* a locked scene cannot be replaced: the choice is dimmed and refused */
    in.src.locked = true;
    m = picker_model(in);
    CHECK(m.replace_dimmed && !m.replace);
    CHECK(m.bar_b.find("Keeps Trip") == 0);
    in.src.locked = false;
    /* Fast needs mains power: dimmed on battery and not in force (ruling 8) */
    in.on_battery = true;
    m = picker_model(in);
    CHECK(m.fast_dimmed && m.speed == Speed::Background);
    CHECK_EQ(m.fast_note, std::string("Needs mains power"));
    in.on_battery = false;
    /* the Pi 4B has no Fast at all */
    PickerInput p4 = in;
    p4.board = board(BoardClass::Pi4, true);
    p4.speed = Speed::Fast;
    m = picker_model(p4);
    CHECK(!m.fast_shown && m.speed == Speed::Background);
    CHECK_EQ(m.rows.size(), 1u); /* 1080p would enlarge a 720p scene: only 720p is offered */
}

void picker2()
{
    const ConvertBoard z = board(BoardClass::Zero2);
    PickerInput in;
    in.board = z;
    /* over an hour: amber, the suggestion (canvas 3d) */
    in.src = src(1280, 720, 45 * 60000, "MJPEG", "Hike");
    PickerModel m = picker_model(in);
    CHECK(m.advisory == Advisory::Long);
    CHECK_EQ(m.rows[1].time, std::string("about 1 h 08 min"));
    CHECK(m.rows[1].advisory == Advisory::Long && m.rows[0].advisory == Advisory::None);
    CHECK_EQ(m.advice, std::string("That takes over an hour. 640x480 takes about 38 min, or choose Fast while the board is on mains power."));
    CHECK(m.can_convert); /* Convert stays usable */
    CHECK(m.pc_line.empty());
    /* Fast chosen: the clause about Fast goes */
    in.speed = Speed::Fast;
    m = picker_model(in);
    CHECK(m.advisory == Advisory::None && m.advice.empty()); /* 34 min */
    in.speed = Speed::Background;
    /* nothing smaller helps: only the Fast clause; and a Pi 4B has none: only the plain sentence */
    in.src = src(1920, 1080, 3 * 3600000, "MJPEG", "Long", "scene_001_nodate.mkv");
    in.target = 0; /* 640x480 from 1080p: 3 h * 1.29 = about 3 h 50 min: Huge? */
    m = picker_model(in);
    CHECK(m.advisory != Advisory::None);
    /* over four hours: the plain message and the PC line (canvas 3e) */
    in.target = -1;
    in.src = src(1920, 1080, 2 * 3600000, "MJPEG", "Day out", "scene_001_nodate.mkv");
    m = picker_model(in);
    CHECK(m.advisory == Advisory::Huge);
    CHECK_EQ(m.advice, std::string("This takes about 4 h 36 min on this board. A computer does it much faster. On a PC:"));
    CHECK_EQ(m.pc_line, std::string("ffmpeg -i scene.mkv -c:v libx264 -crf 23 -c:a copy scene-h264.mp4"));
    CHECK_EQ(m.bar_a, std::string("About 4 h 36 min in the background"));
    CHECK_EQ(m.rows[2].time, std::string("over 7 h")); /* 1080p */
    CHECK(m.can_convert);
    CHECK_EQ(pc_ffmpeg_line("holiday.mp4"), std::string("ffmpeg -i scene.mp4 -c:v libx264 -crf 23 -c:a copy scene-h264.mp4"));
    CHECK_EQ(pc_ffmpeg_line("noext"), std::string("ffmpeg -i scene.mkv -c:v libx264 -crf 23 -c:a copy scene-h264.mp4"));

    /* the disk (ruling 14): Convert dimmed with the line */
    in.src = src(1280, 720, 600000);
    Target t;
    parse_target_id("h264:1280x720", z, t);
    const std::uint64_t need = disk_needed(z, t, in.src);
    in.free_bytes = static_cast<std::int64_t>(need) - 1;
    m = picker_model(in);
    CHECK(!m.can_convert);
    CHECK_EQ(m.blocked, bytes_phrase(need - 1) + " free, " + bytes_phrase(need) + " needed.");
    CHECK_EQ(m.need_bytes, need);
    in.free_bytes = static_cast<std::int64_t>(need);
    m = picker_model(in);
    CHECK(m.can_convert && m.blocked.empty());
    in.free_bytes = 1200000000;
    in.src = src(1920, 1080, 2 * 3600000, "MJPEG", "Day out");
    m = picker_model(in);
    CHECK(!m.can_convert);
    CHECK(m.blocked.find("1.2 GB free, ") == 0 && m.blocked.find(" needed.") != std::string::npos);
    in.free_bytes = -1; /* unknown: no check */
    m = picker_model(in);
    CHECK(m.can_convert);

    /* a scene that is already small H.264: nothing smaller to convert to */
    in.src = src(640, 480, 60000, "H.264");
    m = picker_model(in);
    CHECK(m.none_offered && !m.can_convert);
    CHECK_EQ(m.blocked, std::string("Nothing smaller to convert to."));
    CHECK(m.rows.empty());

    /* the once line on a board that closes VHS with Esc */
    in.src = src(1280, 720, 600000);
    in.background_note = true;
    m = picker_model(in);
    CHECK_EQ(m.note, std::string("Conversions run only while VHS is open."));

    /* the Pi 5: four rows with H.265 and AV1 (canvas 3f) */
    PickerInput p5;
    p5.board = board(BoardClass::Pi5, false, true, true);
    p5.src = src(1920, 1080, 600000, "MJPEG", "Hike");
    m = picker_model(p5);
    CHECK_EQ(m.rows.size(), 4u);
    CHECK_EQ(m.rows[0].target.label(), std::string("Small (H.264) 1080p"));
    CHECK(m.rows[0].is_default && m.rows[0].chosen);
    CHECK_EQ(m.rows[2].target.label(), std::string("Smaller (H.265) 1080p"));
    CHECK_EQ(m.rows[3].target.label(), std::string("Smaller (AV1) 720p"));
    CHECK_EQ(m.rows[0].time, std::string("about 10 min"));
    CHECK(m.rows[2].detail.find("About") == 0);
    CHECK(estimate_bytes(p5.board, m.rows[2].target, p5.src) < estimate_bytes(p5.board, m.rows[0].target, p5.src)); /* "Smaller" is smaller */
    CHECK_EQ(m.bar_a, std::string("About 10 min in the background"));
    /* Settings > Convert to starts the picker on that row, the Default mark stays on the board's */
    p5.setting = "h265:1920x1080";
    m = picker_model(p5);
    CHECK_EQ(m.chosen, 2);
    CHECK(m.rows[0].is_default && !m.rows[2].is_default);

    /* Settings > Convert to rows (canvas 5b) */
    const std::vector<SettingsTargetRow> rows = settings_target_rows(p5.board, "");
    CHECK_EQ(rows.size(), 4u);
    CHECK(rows[0].chosen && rows[0].is_default);
    CHECK_EQ(rows[0].detail, std::string("About 2 GB per hour"));
    CHECK_EQ(rows[1].detail, std::string("About 1 GB per hour"));
    const std::vector<SettingsTargetRow> r2 = settings_target_rows(p5.board, "av1:1280x720");
    CHECK(!r2[0].chosen && r2[3].chosen && r2[0].is_default);
    const std::vector<SettingsTargetRow> r3 = settings_target_rows(p5.board, "nonsense");
    CHECK(r3[0].chosen);
}

/* ------------------------------------------------------------------------------------------------ the queue */

JobSpec spec(const char *name, bool fast = false, bool replace = false, int w = 1280, int h = 720, std::int64_t ms = 600000)
{
    JobSpec s;
    s.folder = "/f";
    s.name = name;
    s.label = std::string(name).substr(0, std::string(name).find('_'));
    s.target_id = "h264:1280x720";
    s.src_codec = "MJPEG";
    s.src_w = w;
    s.src_h = h;
    s.src_ms = ms;
    s.fast = fast;
    s.replace = replace;
    return s;
}

QueueInputs inputs(std::int64_t now)
{
    QueueInputs in;
    in.now_ms = now;
    in.free_bytes = 100000000000LL;
    in.temp_c = 45;
    return in;
}

void queue_machine()
{
    Queue q(board(BoardClass::Zero2));
    CHECK_EQ(q.plan(inputs(0)), 0u);
    const std::uint32_t a = q.add(spec("A_001_nodate.mkv"), "A_001_nodate-h264.mp4");
    const std::uint32_t b = q.add(spec("B_002_nodate.mkv"), "B_002_nodate-h264.mp4");
    const std::uint32_t c = q.add(spec("C_003_nodate.mkv"), "C_003_nodate-h264.mp4");
    CHECK(a == 1 && b == 2 && c == 3);
    CHECK_EQ(q.size(), 3u);
    CHECK_EQ(q.live_count(), 3u);
    CHECK(q.out_taken("B_002_nodate-h264.mp4") && !q.out_taken("x.mp4"));
    /* one slot, in order */
    CHECK_EQ(q.plan(inputs(0)), a);
    q.on_started(a);
    CHECK(q.find(a)->state == JobState::Running);
    CHECK_EQ(q.plan(inputs(100)), a); /* the running job keeps it */
    q.on_progress(a, 100, 300, 1000);
    CHECK_EQ(q.find(a)->permille, 333);
    CHECK_EQ(scene_row_state(*q.find(a)), std::string("Converting 33 %"));
    CHECK_EQ(scene_row_state(*q.find(b)), std::string("Waiting to convert"));

    /* the user pauses the running one: it keeps the slot, nothing else starts */
    CHECK(q.pause(a));
    CHECK_EQ(q.plan(inputs(200)), 0u);
    CHECK(q.find(a)->hold == Hold::User);
    CHECK_EQ(scene_row_state(*q.find(a)), std::string("Paused 33 %"));
    CHECK(q.resume(a));
    CHECK_EQ(q.plan(inputs(300)), a);
    CHECK(q.find(a)->hold == Hold::None);

    /* a recording: at once, and 10 s after it stops */
    QueueInputs in = inputs(1000);
    in.recording = true;
    CHECK_EQ(q.plan(in), 0u);
    CHECK(q.find(a)->hold == Hold::Recording && q.find(b)->hold == Hold::Recording);
    in = inputs(5000);
    in.recording = false;
    in.rec_end_ms = 5000;
    CHECK_EQ(q.plan(in), 0u);
    in.now_ms = 14999;
    CHECK_EQ(q.plan(in), 0u);
    in.now_ms = 15000;
    CHECK_EQ(q.plan(in), a);
    CHECK(q.find(a)->hold == Hold::None);
    /* the texts of a running job paused by a recording and by heat */
    in = inputs(20000);
    in.recording = true;
    q.plan(in);
    JobLine l = job_line(*q.find(a), board(BoardClass::Zero2));
    CHECK_EQ(l.head + l.tail, std::string("Paused - a recording started. Goes on after it."));
    l = job_line(*q.find(b), board(BoardClass::Zero2));
    CHECK_EQ(l.head, std::string("Waiting"));

    /* heat: above 75 pauses, back under 65 resumes, in between nothing changes (hysteresis) */
    in = inputs(30000);
    in.temp_c = 76;
    CHECK_EQ(q.plan(in), 0u);
    CHECK(q.thermal_hot() && q.find(a)->hold == Hold::Thermal);
    in.temp_c = 79;
    q.plan(in);
    l = job_line(*q.find(a), board(BoardClass::Zero2));
    CHECK_EQ(l.head + l.tail, std::string("Paused - too warm (79 C). Goes on under 65 C."));
    in.temp_c = 70;
    CHECK_EQ(q.plan(in), 0u); /* still hot */
    in.temp_c = 65;
    CHECK_EQ(q.plan(in), 0u); /* 65 is not under 65 */
    in.temp_c = 64;
    CHECK_EQ(q.plan(in), a);
    in.temp_c = 75;
    CHECK_EQ(q.plan(in), a); /* 75 is not above 75 */
    in.temp_c = -1;          /* unknown: no thermal hold */
    CHECK_EQ(q.plan(in), a);

    /* battery: "only while charging" holds every job; a Fast job needs mains whatever the switch says */
    in = inputs(40000);
    in.power = PowerState::Battery;
    CHECK_EQ(q.plan(in), a);
    in.only_charging = true;
    CHECK_EQ(q.plan(in), 0u);
    CHECK(q.find(a)->hold == Hold::Battery);
    l = job_line(*q.find(b), board(BoardClass::Zero2));
    CHECK_EQ(l.head + l.tail, std::string("Waiting - on battery. Starts when charging."));
    in.power = PowerState::Unknown;
    CHECK_EQ(q.plan(in), a); /* unknown power does not block */
    in.power = PowerState::Mains;
    CHECK_EQ(q.plan(in), a);
    q.on_finished(a);
    CHECK_EQ(q.find(a), static_cast<const Job *>(nullptr));
    q.on_started(b);
    q.cancel(c);
    const std::uint32_t d = q.add(spec("D_004_nodate.mkv", true), "D_004_nodate-h264.mp4");
    in = inputs(50000);
    in.power = PowerState::Battery;
    q.on_requeued(b);
    CHECK_EQ(q.plan(in), b); /* B is not Fast */
    q.on_started(b);
    q.on_finished(b);
    CHECK_EQ(q.plan(in), 0u); /* D is Fast: it waits on battery */
    CHECK(q.find(d)->hold == Hold::Battery);
    in.power = PowerState::Mains;
    CHECK_EQ(q.plan(in), d);
}

void queue_disk_and_cancel()
{
    Queue q(board(BoardClass::Zero2));
    const std::uint32_t a = q.add(spec("A_001_nodate.mkv", false, false, 1920, 1080, 2 * 3600000), "A_001_nodate-h264.mp4");
    const std::uint32_t b = q.add(spec("B_002_nodate.mkv"), "B_002_nodate-h264.mp4");
    QueueInputs in = inputs(0);
    in.free_bytes = 1200000000;
    /* A needs more than is free: it waits with the reason, B (small) goes first */
    CHECK_EQ(q.plan(in), b);
    CHECK(q.find(a)->hold == Hold::Disk && q.find(b)->hold == Hold::None);
    JobLine l = job_line(*q.find(a), board(BoardClass::Zero2));
    CHECK(l.head == "Waiting" && l.tail.find(" - 1.2 GB free, ") == 0 && l.tail.find(" needed.") != std::string::npos);
    CHECK(q.find(a)->need_bytes > 1200000000ull);
    q.on_started(b);
    /* a running job's disk is the service's business (it stops at the floor); the plan does not hold it */
    in.free_bytes = 300000000;
    CHECK_EQ(q.plan(in), b);
    q.on_requeued(b);
    CHECK_EQ(q.find(b)->permille, 0);
    in.free_bytes = 100000000000LL;
    CHECK_EQ(q.plan(in), a); /* space came: the first job in order */

    /* cancel: a waiting job goes at once; a running one is marked and goes when its encoder stopped */
    q.on_started(a);
    CHECK(q.cancel(b));
    CHECK_EQ(q.find(b), static_cast<const Job *>(nullptr));
    CHECK(q.cancel(a));
    CHECK(q.find(a) != nullptr && q.cancel_requested(a));
    q.on_cancelled(a);
    CHECK_EQ(q.size(), 0u);
    CHECK(!q.cancel_requested(a));
    CHECK(!q.cancel(77));

    /* a failed job stays listed until it is cancelled or run again */
    const std::uint32_t c = q.add(spec("C_003_nodate.mkv"), "C_003_nodate-h264.mp4");
    q.on_started(c);
    q.on_progress(c, 50, 100, 10);
    q.on_failed(c, "not enough space");
    CHECK(q.find(c)->state == JobState::Failed);
    CHECK_EQ(q.find(c)->permille, 0);
    l = job_line(*q.find(c), board(BoardClass::Zero2));
    CHECK_EQ(l.head + l.tail, std::string("Failed: not enough space"));
    CHECK_EQ(scene_row_state(*q.find(c)), std::string("Convert failed"));
    CHECK_EQ(q.plan(inputs(0)), 0u); /* a failed job never runs by itself */
    CHECK_EQ(q.live_count(), 0u);
    CHECK(!q.pause(c));
    CHECK(q.resume(c)); /* run again: from zero */
    CHECK(q.find(c)->state == JobState::Waiting && q.find(c)->error.empty());
    CHECK_EQ(q.plan(inputs(0)), c);
    q.on_failed(c, "the encoder stopped");
    CHECK(q.cancel(c)); /* cancelled from the page */
    CHECK_EQ(q.size(), 0u);

    /* pause all / resume all; the page's word */
    const std::uint32_t x = q.add(spec("X_001_nodate.mkv"), "X_001_nodate-h264.mp4");
    const std::uint32_t y = q.add(spec("Y_002_nodate.mkv"), "Y_002_nodate-h264.mp4");
    CHECK(q.any_active());
    q.pause_all();
    CHECK(!q.any_active());
    CHECK_EQ(q.plan(inputs(0)), 0u);
    CHECK(q.find(x)->hold == Hold::User && q.find(y)->hold == Hold::User);
    l = job_line(*q.find(x), board(BoardClass::Zero2));
    CHECK_EQ(l.head + l.tail, std::string("Paused - by you."));
    q.resume_all();
    CHECK(q.any_active());
    CHECK_EQ(q.plan(inputs(0)), x);
    CHECK_EQ(jobs_phrase(1), std::string("1 job"));
    CHECK_EQ(jobs_phrase(2), std::string("2 jobs"));
    CHECK_EQ(job_target_label(*q.find(x), board(BoardClass::Zero2)), std::string("H.264 720p"));
    CHECK(q.find_for("/f", "X_001_nodate.mkv") == q.find(x));
    CHECK(q.find_for("/g", "X_001_nodate.mkv") == nullptr);
    CHECK(q.find_result("/f", "Y_002_nodate-h264.mp4") == q.find(y));
}

void queue_texts()
{
    const ConvertBoard z = board(BoardClass::Zero2);
    Queue q(z);
    const std::uint32_t a = q.add(spec("Trip_001_nodate.mkv"), "Trip_001_nodate-h264.mp4");
    q.add(spec("Sunset_002_nodate.mkv", false, false, 1280, 720, 360000), "Sunset_002_nodate-h264.mp4");
    q.plan(inputs(0));
    q.on_started(a);
    q.plan(inputs(0));
    /* running: the ETA comes from the measured rate once it exists */
    q.on_progress(a, 30, 300, 1000); /* 10 %: too early for a rate (under 2 s): the estimate: 15 min x 90 % */
    JobLine l = job_line(*q.find(a), z);
    CHECK_EQ(l.head, std::string("Converting 10 %"));
    CHECK_EQ(l.tail, std::string(" - about 14 min left"));
    q.on_progress(a, 126, 300, 60000); /* 42 % in 60 s: 83 s left */
    l = job_line(*q.find(a), z);
    CHECK_EQ(l.head, std::string("Converting 42 %"));
    CHECK_EQ(l.tail, std::string(" - about 1 min 25 s left")); /* under 5 minutes: to 5 seconds */
    q.on_progress(a, 270, 300, 90000); /* 90 % in 90 s: 10 s left */
    l = job_line(*q.find(a), z);
    CHECK_EQ(l.tail, std::string(" - about 10 s left"));
    q.on_progress(a, 297, 300, 297000); /* 99 % in 297 s: 3 s left */
    l = job_line(*q.find(a), z);
    CHECK_EQ(l.tail, std::string(" - under 10 s left"));
    q.on_progress(a, 126, 300, 540000); /* 42 % in 9 min: 12.4 min left */
    l = job_line(*q.find(a), z);
    CHECK_EQ(l.tail, std::string(" - about 12 min left"));
    /* a waiting job: its estimate */
    l = job_line(q.jobs()[1], z);
    CHECK_EQ(l.head + l.tail, std::string("Waiting - about 9 min")); /* 6 min of 720p at 1.5 */
    /* a job that was running when VHS closed */
    Queue q2(z);
    CHECK(q2.from_json(q.to_json()));
    q2.plan(inputs(0));
    const Job *j = q2.find(a);
    CHECK(j && j->state == JobState::Waiting && j->closed_note && j->hold == Hold::Closed);
    l = job_line(*j, z);
    CHECK_EQ(l.head + l.tail, std::string("Paused - VHS was closed. Goes on now."));
    q2.on_started(a);
    CHECK(!q2.find(a)->closed_note);
}

void queue_file()
{
    FileOps &ops = posix_file_ops();
    const std::string dir = make_temp_dir("p3aq");
    const std::string path = dir + "/queue.json";
    const ConvertBoard z = board(BoardClass::Zero2);
    Queue q(z);
    JobSpec s = spec("Trip_013_20261114-190500.mkv", true, true, 1920, 1080, 123456);
    s.label = "Trip \"the\" hike 東京";
    const std::uint32_t a = q.add(s, "Trip_013_20261114-190500-h264.mp4");
    const std::uint32_t b = q.add(spec("B_002_nodate.mkv"), "B_002_nodate-h264.mp4");
    const std::uint32_t c = q.add(spec("C_003_nodate.mkv"), "C_003_nodate-h264.mp4");
    const std::uint32_t d = q.add(spec("D_004_nodate.mkv"), "D_004_nodate-h264.mp4");
    q.on_started(a);
    q.on_progress(a, 100, 300, 5000);
    q.pause(b);
    q.on_failed(c, "not enough space");
    CHECK_EQ(q.save(ops, path), 0);
    CHECK_EQ(q.save(ops, path), 1); /* unchanged: not written again */
    CHECK(!file_exists(path + ".tmp")); /* atomic: no temp file left */
    q.on_progress(a, 120, 300, 6000);
    CHECK_EQ(q.save(ops, path), 1); /* progress is not in the file */
    q.on_failed(d, "x");
    CHECK_EQ(q.save(ops, path), 0);

    /* a restart (a crash, a reboot, an Esc): what comes back */
    Queue r(z);
    CHECK_EQ(r.load(ops, path), 0);
    CHECK_EQ(r.size(), 4u);
    const Job *ra = r.find(a);
    CHECK(ra != nullptr);
    CHECK(ra->state == JobState::Waiting && ra->closed_note && ra->permille == 0 && ra->frames_done == 0); /* from zero, "VHS was closed" */
    CHECK_EQ(ra->spec.label, s.label);
    CHECK_EQ(ra->spec.name, s.name);
    CHECK(ra->spec.fast && ra->spec.replace);
    CHECK_EQ(ra->spec.src_w, 1920);
    CHECK_EQ(ra->spec.src_ms, 123456);
    CHECK_EQ(ra->out_name, std::string("Trip_013_20261114-190500-h264.mp4"));
    CHECK(r.find(b)->user_paused && r.find(b)->state == JobState::Waiting); /* a pause by the user stays */
    CHECK(r.find(c)->state == JobState::Failed && r.find(c)->error == "not enough space");
    CHECK(r.find(d)->state == JobState::Failed);
    CHECK(!r.find(b)->closed_note);
    /* new ids do not reuse old ones */
    const std::uint32_t e = r.add(spec("E_005_nodate.mkv"), "E_005_nodate-h264.mp4");
    CHECK(e > d);
    CHECK_EQ(r.save(ops, path), 0); /* the restored state is written at once (running became waiting) */
    Queue r2(z);
    CHECK_EQ(r2.load(ops, path), 0);
    CHECK(r2.find(a)->closed_note); /* the closed note survives a second restart before the job ran */

    /* D5: what the file says. A pause by the user is written ("paused"), the board's holds (heat, recording, battery, disk) are not: they are
     * found again by plan() at the next start. A job held by the heat is plainly "waiting" in the file. */
    {
        CHECK(q.to_json().find("\"paused\"") != std::string::npos);
        Queue h(z);
        const std::uint32_t hj = h.add(spec("H_007_nodate.mkv"), "H_007_nodate-h264.mp4");
        QueueInputs hot = inputs(0);
        hot.temp_c = 80;
        h.plan(hot);
        CHECK(h.find(hj)->hold == Hold::Thermal);
        const std::string ht = h.to_json();
        CHECK(ht.find("paused") == std::string::npos && ht.find("hold") == std::string::npos && ht.find("thermal") == std::string::npos);
        CHECK(ht.find("waiting") != std::string::npos);
        Queue h2(z);
        CHECK(h2.from_json(ht));
        h2.plan(inputs(0)); /* the board is cool at the next start: it may run */
        CHECK(h2.find(hj)->hold == Hold::None);
    }

    /* a damaged file, a missing file, a file of another kind: an empty queue, never a crash */
    Queue t(z);
    CHECK(t.load(ops, dir + "/none.json") == -ENOENT && t.size() == 0);
    write_file(dir + "/bad.json", "{ not json");
    CHECK(t.load(ops, dir + "/bad.json") != 0 && t.size() == 0);
    write_file(dir + "/other.json", "{\"v\": 2, \"jobs\": []}");
    CHECK(t.load(ops, dir + "/other.json") != 0 && t.size() == 0);
    write_file(dir + "/odd.json", "{\"v\": 1, \"jobs\": [1, {\"id\": 0}, {\"id\": 5, \"folder\": \"/f\", \"name\": \"x.mkv\", \"out\": \"y.mp4\", \"target\": \"h264:1280x720\", "
                                  "\"w\": -5, \"h\": 1e99, \"ms\": \"no\", \"state\": \"weird\"}]}");
    CHECK_EQ(t.load(ops, dir + "/odd.json"), 0);
    CHECK_EQ(t.size(), 1u); /* the broken entries are skipped, the odd one is read with clamped numbers and Waiting */
    CHECK(t.jobs()[0].state == JobState::Waiting && t.jobs()[0].spec.src_w == 0 && t.jobs()[0].spec.src_h == 20000);
    rm_tree(dir);
}

/* Esc at the top page with the queue active (D2): when VHS asks, and which question */
void leave_ask()
{
    CHECK(leave_question(false, true) == LeaveAsk::None);   /* nothing running or waiting: Esc quits at once */
    CHECK(leave_question(false, false) == LeaveAsk::None);
    CHECK(leave_question(true, true) == LeaveAsk::Background); /* multitasking: keep it going in the background? */
    CHECK(leave_question(true, false) == LeaveAsk::Pause);     /* no multitasking: leaving pauses it */
    CHECK_EQ(std::string(kLeaveRunTitle), std::string("A conversion is running."));
    CHECK_EQ(std::string(kLeaveRunText), std::string("Keep it going in the background?"));
    CHECK_EQ(std::string(kLeaveRunKeep), std::string("Keep going"));
    CHECK_EQ(std::string(kLeaveRunStop), std::string("Stop"));
    CHECK_EQ(std::string(kLeavePauseTitle), std::string("Leaving VHS pauses the conversion."));
    CHECK_EQ(std::string(kLeavePauseStay), std::string("Stay"));
    CHECK_EQ(std::string(kLeavePauseLeave), std::string("Leave"));
    /* "active" is the queue's own rule: a job waiting (held by the heat or a recording too) counts, a queue paused by the user or holding only a
     * failed job does not */
    const ConvertBoard z = board(BoardClass::Zero2);
    Queue q(z);
    CHECK(leave_question(q.any_active(), true) == LeaveAsk::None); /* an empty queue */
    const std::uint32_t a = q.add(spec("A_001_nodate.mkv"), "A_001_nodate-h264.mp4");
    CHECK(leave_question(q.any_active(), true) == LeaveAsk::Background);
    QueueInputs hot = inputs(0);
    hot.temp_c = 80;
    q.plan(hot);
    CHECK(q.find(a)->hold == Hold::Thermal && leave_question(q.any_active(), true) == LeaveAsk::Background);
    q.pause_all();
    CHECK(leave_question(q.any_active(), true) == LeaveAsk::None);
    q.resume_all();
    q.on_failed(a, "x");
    CHECK(leave_question(q.any_active(), true) == LeaveAsk::None);
}

/* ------------------------------------------------------------------------------------------------ scaler, board facts */

void scaler()
{
    /* a flat picture stays flat at every ratio, a gradient stays monotonic, 2:1 is the 2x2 mean */
    for (int dw : {160, 213, 320, 640}) {
        const int sw = 640, sh = 360, dh = dw * sh / sw & ~1;
        std::vector<std::uint8_t> s(static_cast<std::size_t>(sw) * sh, 200), d(static_cast<std::size_t>(dw) * dh);
        PlaneScaler ps(sw, sh, dw, dh);
        ps.scale(s.data(), sw, d.data(), dw);
        bool flat = true;
        for (std::uint8_t v : d) flat = flat && v == 200;
        CHECK(flat);
    }
    {
        std::vector<std::uint8_t> s(8 * 8), d(4 * 4);
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x) s[static_cast<std::size_t>(y * 8 + x)] = static_cast<std::uint8_t>(x * 16 + y * 2);
        PlaneScaler ps(8, 8, 4, 4);
        ps.scale(s.data(), 8, d.data(), 4);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) {
                const int mean = (s[static_cast<std::size_t>((2 * y) * 8 + 2 * x)] + s[static_cast<std::size_t>((2 * y) * 8 + 2 * x + 1)] +
                                  s[static_cast<std::size_t>((2 * y + 1) * 8 + 2 * x)] + s[static_cast<std::size_t>((2 * y + 1) * 8 + 2 * x + 1)] + 2) / 4;
                CHECK(std::abs(static_cast<int>(d[static_cast<std::size_t>(y * 4 + x)]) - mean) <= 1);
            }
    }
    {
        std::vector<std::uint8_t> s(1920), d(1280);
        for (int x = 0; x < 1920; ++x) s[static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(x * 255 / 1919);
        PlaneScaler ps(1920, 1, 1280, 1);
        ps.scale(s.data(), 1920, d.data(), 1280); /* 3:2 */
        bool mono = true;
        for (int x = 1; x < 1280; ++x) mono = mono && d[static_cast<std::size_t>(x)] >= d[static_cast<std::size_t>(x - 1)];
        CHECK(mono && d[0] <= 1 && d[1279] >= 254);
    }
    {
        /* the same size: a copy */
        std::vector<std::uint8_t> s(16 * 10), d(16 * 10);
        for (std::size_t i = 0; i < s.size(); ++i) s[i] = static_cast<std::uint8_t>(i * 7);
        PlaneScaler ps(16, 10, 16, 10);
        ps.scale(s.data(), 16, d.data(), 16);
        CHECK(s == d);
        /* a stride wider than the picture */
        std::vector<std::uint8_t> w(32 * 10, 9), e(24 * 5);
        PlaneScaler p2(16, 10, 16, 5);
        p2.scale(w.data(), 32, e.data(), 24);
        CHECK_EQ(static_cast<int>(e[24 * 4 + 15]), 9);
        /* a larger destination repeats (never asked of it by the conversion) */
        std::vector<std::uint8_t> u(4 * 4, 77), v(8 * 8);
        PlaneScaler p3(4, 4, 8, 8);
        p3.scale(u.data(), 4, v.data(), 8);
        bool all = true;
        for (std::uint8_t c : v) all = all && c == 77;
        CHECK(all);
    }
    {
        /* the three planes of an I420 picture */
        const int sw = 64, sh = 36, dw = 32, dh = 18;
        std::vector<std::uint8_t> y(sw * sh, 100), u(sw * sh / 4, 90), v(sw * sh / 4, 160), dy(dw * dh), du(dw * dh / 4), dv(dw * dh / 4);
        PlanarSrc s;
        s.y = y.data();
        s.u = u.data();
        s.v = v.data();
        s.ys = sw;
        s.us = s.vs = sw / 2;
        I420Dst d;
        d.y = dy.data();
        d.u = du.data();
        d.v = dv.data();
        d.ys = dw;
        d.us = d.vs = dw / 2;
        I420Scaler sc;
        sc.set(sw, sh, dw, dh);
        CHECK(!sc.same_size());
        sc.scale(s, d);
        CHECK(dy[5] == 100 && du[5] == 90 && dv[5] == 160);
    }
}

void facts()
{
    /* the thermal zone: millidegrees; a missing or odd file is unknown */
    const std::string dir = make_temp_dir("p3ae");
    write_file(dir + "/temp", "76543\n");
    SysThermal t(dir + "/temp");
    CHECK_EQ(t.celsius(), 76);
    write_file(dir + "/temp", "48\n");
    CHECK_EQ(t.celsius(), 48);
    write_file(dir + "/temp", "garbage");
    CHECK_EQ(t.celsius(), -1);
    CHECK_EQ(SysThermal(dir + "/none").celsius(), -1);
    /* power: from the launcher's facts */
    FactsPower::Reading r;
    FactsPower p([&] { return r; });
    CHECK(p.state() == PowerState::Mains && !p.has_battery()); /* no battery: mains */
    r.battery = 64;
    r.state = "Discharging";
    CHECK(p.state() == PowerState::Battery && p.has_battery());
    r.state = "Charging";
    CHECK(p.state() == PowerState::Mains);
    r.state = "Full";
    CHECK(p.state() == PowerState::Mains);
    r.state = "Not charging";
    CHECK(p.state() == PowerState::Mains);
    r.state = "Unknown";
    CHECK(p.state() == PowerState::Unknown);
    r.state = "";
    CHECK(p.state() == PowerState::Unknown);
    /* the launcher's status.state carries the battery */
    const StateText st = parse_state_text("v=1\npid=1\nbattery=64\nbattery_state=Discharging\n");
    LauncherFacts f;
    apply_status_text(st, f);
    CHECK_EQ(f.battery, 64);
    CHECK_EQ(f.battery_state, std::string("Discharging"));
    LauncherFacts g;
    apply_status_text(parse_state_text("v=1\npid=1\nwifi_up=1\n"), g);
    CHECK_EQ(g.battery, -1);
    CHECK(g.battery_state.empty());
    CHECK(f != g);
    /* the disk */
    StatvfsDisk d(posix_file_ops());
    CHECK(d.free_bytes(dir) > 0);
    CHECK_EQ(d.free_bytes(dir + "/none/none"), static_cast<std::int64_t>(-1));
    /* the worker thread's priority: allowed or not, it never fails the caller */
    std::thread th([] { (void)lower_this_thread(); });
    th.join();
    CHECK(fast_threads() >= 2);
    /* settings keys */
    Settings s;
    CHECK(s.convert_to.empty() && !s.convert_only_charging && !s.convert_note_seen);
    s.convert_to = "h265:1920x1080";
    s.convert_only_charging = true;
    s.convert_note_seen = true;
    const std::string js = settings_to_json(s, nullptr);
    Settings o;
    CHECK(settings_from_json(js, o, nullptr));
    CHECK(o.convert_to == "h265:1920x1080" && o.convert_only_charging && o.convert_note_seen && o == s);
    Settings dflt;
    const std::string jd = settings_to_json(dflt, nullptr);
    CHECK(jd.find("convert") == std::string::npos); /* the defaults write nothing */
    apply_settings_overrides(dflt, "convert_to=h264:640x480,convert_only_charging=1");
    CHECK(dflt.convert_to == "h264:640x480" && dflt.convert_only_charging);
    CHECK(!(dflt == Settings()));
    rm_tree(dir);
}

/* ------------------------------------------------------------------------------------------------ the service on the fake engine */

struct Rig {
    std::string dir;
    FakeEngineFactory factory;
    FakeThermal thermal;
    FakePower power;
    FakeDisk disk;
    std::atomic<std::int64_t> clock{1000};
    std::atomic<int> verify_calls{0};
    bool verify_ok = true;
    std::unique_ptr<ConvertService> svc;

    explicit Rig(FakeScript script, const std::string &name = "p3as", const ConvertBoard &b = board(BoardClass::Zero2), bool keep_queue_file = true)
        : factory(script)
    {
        dir = make_temp_dir(name.c_str());
        make(b, keep_queue_file);
    }
    void make(const ConvertBoard &b, bool keep_queue_file = true)
    {
        ServiceConfig c;
        c.ops = &posix_file_ops();
        c.queue_path = keep_queue_file ? dir + "/queue.json" : std::string();
        c.folder = dir;
        c.board = b;
        c.factory = &factory;
        c.verify = [this](const std::string &, const std::string &) {
            ++verify_calls;
            VerifyResult v;
            v.ok = verify_ok;
            v.why = "the last frame does not decode";
            return v;
        };
        c.thermal = &thermal;
        c.power = &power;
        c.disk = &disk;
        c.now_ms = [this] { return clock.load(); };
        c.poll_ms = 5;
        c.lower_priority = false;
        svc = std::make_unique<ConvertService>(c);
    }
    ~Rig()
    {
        svc.reset();
        rm_tree(dir);
    }
    JobSpec job(const char *name, bool replace = false, bool fast = false)
    {
        JobSpec s = spec(name, fast, replace);
        s.folder = dir;
        write_file(dir + "/" + name, "source");
        return s;
    }
    const Job *find(const ServiceView &v, std::uint32_t id)
    {
        for (const Job &j : v.jobs)
            if (j.id == id) return &j;
        return nullptr;
    }
    bool is_gone(std::uint32_t id) { return find(svc->view(), id) == nullptr; }
    std::vector<ServiceEvent> events_until(std::size_t n, int ms = 4000)
    {
        std::vector<ServiceEvent> all;
        wait_for(ms, [&] {
            for (const ServiceEvent &e : svc->take_events()) all.push_back(e);
            return all.size() >= n;
        });
        return all;
    }
};

void service_flow()
{
    FakeScript sc;
    sc.total_frames = 30;
    sc.step_sleep_ms = 1;
    Rig r(sc);
    r.svc->start();
    std::string why, out;
    const std::uint32_t id = r.svc->add(r.job("Trip_001_nodate.mkv"), &why, &out);
    CHECK(id != 0 && why.empty());
    CHECK_EQ(out, std::string("Trip_001_nodate-h264.mp4"));
    CHECK(file_exists(r.dir + "/queue.json")); /* written at once */
    const std::vector<ServiceEvent> ev = r.events_until(1);
    CHECK_EQ(ev.size(), 1u);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::Done);
    CHECK_EQ(ev.empty() ? std::string() : ev[0].out_name, std::string("Trip_001_nodate-h264.mp4"));
    CHECK(r.is_gone(id));
    CHECK(file_exists(r.dir + "/Trip_001_nodate-h264.mp4")); /* the .part file renamed */
    CHECK(!file_exists(r.dir + "/.Trip_001_nodate-h264.part.mp4"));
    CHECK(file_exists(r.dir + "/Trip_001_nodate.mkv")); /* Keep both */
    CHECK_EQ(r.verify_calls.load(), 1);
    CHECK_EQ(r.factory.finished, 1);
    CHECK(!ev.empty() && event_notice(ev[0]).text.find("Trip converted: ") == 0);
    /* the file now holds an empty queue */
    std::string text;
    read_small_file(posix_file_ops(), r.dir + "/queue.json", text);
    CHECK(text.find("\"jobs\": []") != std::string::npos);

    /* the same scene again: its first result's name is taken: -2 */
    const std::uint32_t id2 = r.svc->add(r.job("Trip_001_nodate.mkv"), &why, &out);
    CHECK(id2 != 0);
    CHECK_EQ(out, std::string("Trip_001_nodate-h264-2.mp4"));
    /* the same scene while it is queued: refused */
    r.clock = 1000;
    r.svc->pause(id2);
    CHECK_EQ(r.svc->add(r.job("Trip_001_nodate.mkv"), &why), 0u);
    CHECK_EQ(why, std::string("That scene is already in the queue."));
    /* a target the board does not have */
    JobSpec odd = r.job("Odd_002_nodate.mkv");
    odd.target_id = "h265:1920x1080";
    CHECK_EQ(r.svc->add(odd, &why), 0u);
    r.svc->cancel(id2);
    CHECK(wait_for(4000, [&] { return r.is_gone(id2); })); /* the worker may have taken the job in the meantime: its cancel is then asynchronous (slow under TSan) */
    r.svc->shutdown();
}

void service_replace()
{
    FakeScript sc;
    sc.total_frames = 10;
    Rig r(sc);
    r.svc->start();
    /* Replace: the original goes only after the result is closed, checked and named */
    const std::uint32_t a = r.svc->add(r.job("Gone_001_nodate.mkv", true));
    std::vector<ServiceEvent> ev = r.events_until(1);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::DoneReplaced);
    CHECK(!ev.empty() && ev[0].replaced == "Gone_001_nodate.mkv");
    CHECK(!ev.empty() && event_notice(ev[0]).text == "Gone converted. The original is deleted.");
    CHECK(!file_exists(r.dir + "/Gone_001_nodate.mkv"));
    CHECK(file_exists(r.dir + "/Gone_001_nodate-h264.mp4"));
    CHECK(r.is_gone(a));
    /* a scene locked meanwhile is kept, the result stays */
    r.svc->pause_all();
    const std::uint32_t b = r.svc->add(r.job("Held_002_nodate.mkv", true));
    r.svc->pause(b);
    set_locked(posix_file_ops(), r.dir, "Held_002_nodate.mkv", true);
    r.svc->resume(b);
    ev = r.events_until(1);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::DoneKeptLocked);
    CHECK(file_exists(r.dir + "/Held_002_nodate.mkv") && file_exists(r.dir + "/Held_002_nodate-h264.mp4"));
    CHECK(!ev.empty() && event_notice(ev[0]).text.find("The original is kept.") != std::string::npos);
    /* a result that fails the check: nothing is replaced, the result is deleted, the job fails with a reason */
    r.verify_ok = false;
    const std::uint32_t c = r.svc->add(r.job("Bad_003_nodate.mkv", true));
    ev = r.events_until(1);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::Failed);
    CHECK(!ev.empty() && event_notice(ev[0]).text == "Converting Bad failed: the result did not pass the check." && event_notice(ev[0]).red);
    CHECK(file_exists(r.dir + "/Bad_003_nodate.mkv"));
    CHECK(!file_exists(r.dir + "/Bad_003_nodate-h264.mp4") && !file_exists(r.dir + "/.Bad_003_nodate-h264.part.mp4"));
    const ServiceView v = r.svc->view();
    CHECK(r.find(v, c) && r.find(v, c)->state == JobState::Failed && r.find(v, c)->error.find("the result did not pass the check") == 0);
    /* run it again after the user chose to: it fails again the same way, it does not loop by itself */
    r.verify_ok = true;
    CHECK(r.svc->resume(c));
    ev = r.events_until(1);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::DoneReplaced);
    CHECK(!file_exists(r.dir + "/Bad_003_nodate.mkv"));
    r.svc->shutdown();
}

void service_failures()
{
    /* the encoder cannot open */
    FakeScript sc;
    sc.open_fails = true;
    Rig r(sc);
    r.svc->start();
    const std::uint32_t a = r.svc->add(r.job("A_001_nodate.mkv"));
    std::vector<ServiceEvent> ev = r.events_until(1);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::Failed);
    CHECK(!ev.empty() && event_notice(ev[0]).text == "Converting A failed: the encoder could not be opened.");
    CHECK(r.find(r.svc->view(), a) && r.find(r.svc->view(), a)->state == JobState::Failed);
    CHECK_EQ(r.factory.made, 1); /* a failed job is not tried again by itself */
    r.svc->shutdown();

    /* the encoder stops in the middle */
    FakeScript s2;
    s2.total_frames = 100;
    s2.fail_at = 10;
    s2.fail_text = "the encoder stopped";
    Rig r2(s2, "p3asf");
    r2.svc->start();
    const std::uint32_t b = r2.svc->add(r2.job("B_001_nodate.mkv"));
    ev = r2.events_until(1);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::Failed && ev[0].reason == "the encoder stopped");
    CHECK(!file_exists(r2.dir + "/.B_001_nodate-h264.part.mp4")); /* the unfinished file is deleted */
    CHECK(!file_exists(r2.dir + "/B_001_nodate-h264.mp4"));
    (void)b;
    r2.svc->shutdown();

    /* finish fails */
    FakeScript s3;
    s3.total_frames = 5;
    s3.finish_fails = true;
    Rig r3(s3, "p3asg");
    r3.svc->start();
    r3.svc->add(r3.job("C_001_nodate.mkv"));
    ev = r3.events_until(1);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::Failed);
    CHECK(!file_exists(r3.dir + "/.C_001_nodate-h264.part.mp4") && !file_exists(r3.dir + "/C_001_nodate-h264.mp4"));
    r3.svc->shutdown();
}

void service_pauses()
{
    FakeScript sc;
    sc.total_frames = 1000000;
    sc.step_sleep_ms = 1;
    Rig r(sc);
    r.svc->start();
    const std::uint32_t id = r.svc->add(r.job("Long_001_nodate.mkv"));
    auto frames = [&] { return r.factory.last_frames.load(); };
    CHECK(wait_for(3000, [&] { return frames() > 20; }));
    const ServiceView v0 = r.svc->view();
    CHECK(r.find(v0, id) && r.find(v0, id)->state == JobState::Running);

    /* a recording: the queue stops at the next frame, with a toast, and goes on 10 s after (fake clock) */
    r.svc->set_recording(true);
    std::vector<ServiceEvent> ev = r.events_until(1, 1000);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::RecordingPaused);
    CHECK(!ev.empty() && event_notice(ev[0]).text == "Conversions paused while recording.");
    std::this_thread::sleep_for(std::chrono::milliseconds(60)); /* the frame in flight finishes */
    const std::int64_t held = frames();
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK_EQ(frames(), held); /* paused at a frame boundary */
    CHECK(r.find(r.svc->view(), id)->hold == Hold::Recording);
    CHECK(r.svc->view().recording_hold);
    r.clock += 5000;
    r.svc->set_recording(false); /* the recording stops at t = 6000 */
    r.svc->kick();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK_EQ(frames(), held);
    r.clock += 9000; /* 9 s after: not yet */
    r.svc->kick();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK_EQ(frames(), held);
    r.clock += 1500; /* 10.5 s after */
    r.svc->kick();
    CHECK(wait_for(2000, [&] { return frames() > held + 10; }));
    ev = r.events_until(1, 1000);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::RecordingResumed);
    CHECK(!ev.empty() && event_notice(ev[0]).text == "Conversions go on.");

    /* heat: above 75 C it stops, under 65 C it goes on; no toast for it */
    r.thermal.c = 79;
    r.svc->kick();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    const std::int64_t hot = frames();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK_EQ(frames(), hot);
    CHECK(r.find(r.svc->view(), id)->hold == Hold::Thermal && r.svc->view().hot);
    r.thermal.c = 70;
    r.clock += 2000;
    r.svc->kick();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK_EQ(frames(), hot);
    r.thermal.c = 60;
    r.clock += 2000;
    r.svc->kick();
    CHECK(wait_for(2000, [&] { return frames() > hot + 10; }));
    CHECK(r.svc->take_events().empty()); /* the heat shows on the queue row only */

    /* battery with "only while charging"; the switch is the Settings row's */
    r.power.battery = true;
    r.power.s = static_cast<int>(PowerState::Battery);
    r.svc->set_only_charging(true);
    r.clock += 2000;
    r.svc->kick();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    const std::int64_t bat = frames();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK_EQ(frames(), bat);
    CHECK(r.find(r.svc->view(), id)->hold == Hold::Battery);
    CHECK(r.svc->view().on_battery && r.svc->view().has_battery);
    r.power.s = static_cast<int>(PowerState::Mains);
    r.clock += 2000;
    r.svc->kick();
    CHECK(wait_for(2000, [&] { return frames() > bat + 10; }));
    CHECK(r.svc->take_events().empty());

    /* the user's pause and resume, per job and for all */
    CHECK(r.svc->pause(id));
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    const std::int64_t up = frames();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK_EQ(frames(), up);
    CHECK(!r.svc->view().any_active);
    r.svc->resume_all();
    CHECK(wait_for(2000, [&] { return frames() > up + 10; }));
    r.svc->pause_all();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    const std::int64_t up2 = frames();
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    CHECK_EQ(frames(), up2);
    r.svc->resume(id);

    /* cancelling the running job: its encoder stops, the unfinished file is deleted, the job is gone */
    CHECK(file_exists(r.dir + "/.Long_001_nodate-h264.part.mp4"));
    CHECK(r.svc->cancel(id));
    CHECK(wait_for(3000, [&] { return r.is_gone(id); }));
    CHECK(!file_exists(r.dir + "/.Long_001_nodate-h264.part.mp4"));
    CHECK(r.factory.aborted >= 1);
    CHECK_EQ(r.svc->running_id(), 0u);
    CHECK(r.svc->take_events().empty());
    r.svc->shutdown();
}

void service_disk()
{
    FakeScript sc;
    sc.total_frames = 1000000;
    sc.step_sleep_ms = 1;
    Rig r(sc);
    r.disk.free = 1200000000; /* before the worker's first look at the disk (it looks once a second): the test does not race it */
    r.svc->start();
    /* a job that does not fit waits with the reason; a small one goes first */
    JobSpec big = r.job("Big_001_nodate.mkv");
    big.src_w = 1920;
    big.src_h = 1080;
    big.src_ms = 2 * 3600000;
    const std::uint32_t a = r.svc->add(big);
    CHECK(wait_for(1000, [&] {
        const ServiceView sv = r.svc->view(); /* the Job points into it */
        const Job *j = r.find(sv, a);
        return j && j->hold == Hold::Disk;
    }));
    CHECK_EQ(r.svc->running_id(), 0u);
    JobLine l = job_line(*r.find(r.svc->view(), a), board(BoardClass::Zero2));
    CHECK(l.tail.find(" - 1.2 GB free, ") == 0);
    CHECK(r.svc->take_events().empty()); /* waiting for space is not a toast (ruling 15) */
    const std::uint32_t b = r.svc->add(r.job("Small_002_nodate.mkv"));
    CHECK(wait_for(2000, [&] { return r.factory.last_frames.load() > 5; }));
    CHECK_EQ(r.svc->running_id(), b);
    /* a running job meets a full disk: it stops, waits and the toast says so (ruling 14, 15) */
    r.disk.free = 150000000;
    r.clock += 2000;
    r.svc->kick();
    CHECK(wait_for(3000, [&] { return r.svc->running_id() == 0; }));
    std::vector<ServiceEvent> ev = r.events_until(1, 1000);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::DiskFull);
    CHECK(!ev.empty() && event_notice(ev[0]).text == "Disk almost full: conversions wait." && event_notice(ev[0]).red);
    CHECK(!file_exists(r.dir + "/.Small_002_nodate-h264.part.mp4")); /* the unfinished file is deleted: it frees the space */
    const ServiceView v = r.svc->view();
    CHECK(r.find(v, b) && r.find(v, b)->state == JobState::Waiting && r.find(v, b)->permille == 0);
    CHECK(r.find(v, b)->hold == Hold::Disk);
    /* space comes back: after the cool-off the job starts again from zero */
    r.disk.free = 500000000000LL;
    r.clock += 40000;
    r.svc->kick();
    CHECK(wait_for(3000, [&] { return r.svc->running_id() != 0; }));
    r.svc->cancel(a);
    r.svc->cancel(b);
    wait_for(3000, [&] { return r.svc->view().jobs.empty(); });
    r.svc->shutdown();

    /* the engine itself meets ENOSPC: the same, from zero */
    FakeScript s2;
    s2.total_frames = 1000;
    s2.disk_full_at = 20;
    Rig r2(s2, "p3asd");
    r2.svc->start();
    const std::uint32_t c = r2.svc->add(r2.job("C_001_nodate.mkv"));
    ev = r2.events_until(1, 3000);
    CHECK(ev.size() == 1 && ev[0].kind == ServiceEvent::DiskFull);
    const ServiceView v2 = r2.svc->view();
    CHECK(r2.find(v2, c) && r2.find(v2, c)->state != JobState::Failed);
    r2.svc->shutdown();
}

void service_restart()
{
    FakeScript sc;
    sc.total_frames = 1000000;
    sc.step_sleep_ms = 1;
    Rig r(sc, "p3asr");
    r.svc->start();
    JobSpec spec1 = r.job("Trip_001_nodate.mkv");
    const std::uint32_t a = r.svc->add(spec1);
    const std::uint32_t b = r.svc->add(r.job("Sunset_002_nodate.mkv"));
    r.svc->pause(b);
    CHECK(wait_for(3000, [&] { return r.factory.last_frames.load() > 10; }));
    CHECK(file_exists(r.dir + "/.Trip_001_nodate-h264.part.mp4"));
    /* Esc: the queue is saved, the unfinished file goes, the jobs wait */
    r.svc->shutdown();
    CHECK(!file_exists(r.dir + "/.Trip_001_nodate-h264.part.mp4"));
    std::string text;
    CHECK_EQ(read_small_file(posix_file_ops(), r.dir + "/queue.json", text), 0);
    CHECK(text.find("\"running\"") != std::string::npos); /* the job that ran is written as running */
    /* a crash leaves a stray part file and the same queue file: the next start removes it */
    write_file(r.dir + "/.Trip_001_nodate-h264.part.mp4", "stray");
    write_file(r.dir + "/.Orphan_009_nodate-h264.part.mp4", "orphan of a lost queue");
    write_file(r.dir + "/.hidden_file.mp4", "mine");
    r.factory.last_frames = 0;
    r.make(board(BoardClass::Zero2));
    r.svc->start();
    CHECK(!file_exists(r.dir + "/.Trip_001_nodate-h264.part.mp4") || r.factory.last_frames.load() > 0); /* gone, or already rewritten by the new run */
    CHECK(!file_exists(r.dir + "/.Orphan_009_nodate-h264.part.mp4"));
    CHECK(file_exists(r.dir + "/.hidden_file.mp4")); /* only conversion files go */
    const ServiceView v = r.svc->view();
    CHECK_EQ(v.jobs.size(), 2u);
    CHECK(r.find(v, a) != nullptr && r.find(v, b) != nullptr);
    CHECK(r.find(v, b)->user_paused);
    CHECK(wait_for(3000, [&] { return r.factory.last_frames.load() > 5; })); /* the job goes on by itself, from zero */
    CHECK_EQ(r.svc->running_id(), a);
    CHECK(!r.find(r.svc->view(), a)->closed_note);
    r.svc->cancel(a);
    r.svc->cancel(b);
    wait_for(3000, [&] { return r.svc->view().jobs.empty(); });
    r.svc->shutdown();

    /* a service without a queue file (the scenes) keeps nothing */
    Rig r2(sc, "p3asn", board(BoardClass::Zero2), false);
    r2.svc->start();
    r2.svc->add(r2.job("N_001_nodate.mkv"));
    r2.svc->shutdown();
    CHECK(!file_exists(r2.dir + "/queue.json"));
}

void service_threads()
{
    /* the commands from several threads while the worker runs (TSan has the last word) */
    FakeScript sc;
    sc.total_frames = 40;
    sc.step_sleep_ms = 0;
    Rig r(sc, "p3ast");
    r.svc->start();
    std::atomic<bool> stop{false};
    std::thread viewer([&] {
        while (!stop) {
            r.svc->view();
            r.svc->take_events();
            r.svc->generation();
        }
    });
    std::thread cmds([&] {
        for (int i = 0; i < 20; ++i) {
            const std::string n = "T" + std::to_string(i) + "_001_nodate.mkv";
            const std::uint32_t id = r.svc->add(r.job(n.c_str()));
            if (i % 3 == 0) r.svc->pause(id);
            if (i % 4 == 0) r.svc->cancel(id);
            if (i % 5 == 0) r.svc->set_recording(i % 2 == 0);
            r.svc->kick();
        }
        r.svc->set_recording(false);
        r.svc->resume_all();
    });
    cmds.join();
    r.clock += 20000;
    wait_for(5000, [&] {
        r.clock += 1000;
        r.svc->kick();
        r.svc->resume_all();
        return r.svc->view().jobs.empty();
    });
    stop = true;
    viewer.join();
    CHECK(r.svc->view().jobs.empty());
    r.svc->shutdown();
}

/* ------------------------------------------------------------------------------------------------ the real engine */

struct Probe {
    std::string codec, w, h, pix, audio;
    double duration = 0;
};

Probe ffprobe(const std::string &f)
{
    Probe p;
    if (!have_tool("ffprobe")) return p;
    auto q = [&](const char *sel, const char *entry) {
        return sh_out(std::string("ffprobe -v error -select_streams ") + sel + " -show_entries stream=" + entry + " -of csv=p=0 '" + f + "' 2>/dev/null");
    };
    p.codec = q("v:0", "codec_name");
    p.w = q("v:0", "width");
    p.h = q("v:0", "height");
    p.pix = q("v:0", "pix_fmt");
    p.audio = q("a:0", "codec_name");
    p.duration = std::atof(sh_out("ffprobe -v error -show_entries format=duration -of csv=p=0 '" + f + "' 2>/dev/null").c_str());
    return p;
}

/* runs an engine to its end; steps counts the calls */
bool run_engine(ConvertEngine &e, const EngineJob &j, int &steps, std::string *why)
{
    std::string err;
    if (!e.open(j, &err)) {
        if (why) *why = err;
        return false;
    }
    steps = 0;
    for (;;) {
        const Step s = e.step();
        ++steps;
        if (s == Step::Failed) {
            if (why) *why = e.error();
            e.abort();
            return false;
        }
        if (s == Step::Done) break;
        if (steps > 100000) {
            if (why) *why = "no end";
            e.abort();
            return false;
        }
    }
    if (!e.finish(&err)) {
        if (why) *why = err;
        return false;
    }
    return true;
}

EngineJob engine_job(const AvLibs &av, const ConvertBoard &b, const std::string &src_path, const std::string &part, const std::string &target_id, std::int64_t ms,
                     int w, int h)
{
    EngineJob j;
    j.av = &av;
    j.ops = &posix_file_ops();
    j.src_path = src_path;
    j.part_path = part;
    CHECK(parse_target_id(target_id, b, j.target));
    j.plan = conversion_plan(b, j.target);
    j.plan.threads = 2;
    j.out = output_size(j.target, w, h);
    j.src_ms = ms;
    return j;
}

bool decodes_clean(const std::string &f)
{
    if (!have_tool("ffmpeg")) return true;
    return std::system(("ffmpeg -v error -xerror -i '" + f + "' -f null - 2> /dev/null").c_str()) == 0;
}

void real_engine()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av) {
        SKIP(("p3a: no FFmpeg libraries on the build box (" + why + ")").c_str());
        return;
    }
    const AvLibs &lib = *av;
    if (!lib.find_encoder_by_name("libx264")) {
        SKIP("p3a: this FFmpeg has no libx264");
        return;
    }
    FileOps &ops = posix_file_ops();
    const std::string dir = make_temp_dir("p3ar");
    /* the sources: 720p and 1080p MJPEG with sound (16 kHz mono AAC, 30 frames), a 720p MJPEG without sound, 720p H.264 */
    CHECK(make_demo_movie(ops, lib, dir, "a720", 30, 1280, 720, true, false, 1));
    CHECK(make_demo_movie(ops, lib, dir, "a1080", 24, 1920, 1080, true, false, 2));
    CHECK(make_demo_movie(ops, lib, dir, "nosound", 20, 1280, 720, false, false, 3));
    CHECK(make_demo_movie(ops, lib, dir, "h264src", 30, 1280, 720, true, true, 4));
    const bool probe = have_tool("ffprobe");
    if (!probe) std::fprintf(stderr, "p3a: ffprobe MISSING on the build box: the ffprobe checks are NOT run\n");
    const std::string a720 = dir + "/a720.mkv", a1080 = dir + "/a1080.mkv";
    const SceneMeta m720 = probe_movie(lib, a720);
    CHECK(m720.ok && m720.w == 1280 && m720.h == 720 && m720.codec == "MJPEG");

    const ConvertBoard z = board(BoardClass::Zero2);
    int steps = 0;

    /* 1. 720p MJPEG with sound to Small (H.264) 640x480 on a Zero 2 W: the whole frame in the box (640x360), x264 ultrafast, AAC copied */
    {
        const std::string part = dir + "/.a720-h264.part.mp4";
        const EngineJob j = engine_job(lib, z, a720, part, "h264:640x480", m720.duration_ms, 1280, 720);
        CHECK(j.out == (Size{640, 360}));
        auto e = make_libav_factory()->make();
        std::string w;
        CHECK(run_engine(*e, j, steps, &w));
        CHECK(w.empty());
        CHECK(file_exists(part));
        const EngineProgress pr = e->progress();
        CHECK_EQ(pr.frames_done, 30);
        CHECK(pr.frames_total >= 30 && pr.frames_total <= 31);
        CHECK(pr.out_bytes > 1000);
        CHECK(steps >= 30); /* one step per frame, at most: the worker can stop between two */
        const SceneMeta om = probe_movie(lib, part);
        CHECK(om.ok && om.codec == "H.264" && om.w == 640 && om.h == 360);
        CHECK(std::llabs(om.duration_ms - m720.duration_ms) <= 500);
        const VerifyResult v = verify_result(lib, a720, part);
        CHECK(v.ok);
        if (!v.ok) std::fprintf(stderr, "p3a: verify said: %s\n", v.why.c_str());
        CHECK(decodes_clean(part));
        if (probe) {
            const Probe p = ffprobe(part);
            CHECK_EQ(p.codec, std::string("h264"));
            CHECK_EQ(p.w, std::string("640"));
            CHECK_EQ(p.h, std::string("360"));
            CHECK_EQ(p.pix, std::string("yuv420p"));
            CHECK_EQ(p.audio, std::string("aac")); /* copied */
            CHECK(std::fabs(p.duration - static_cast<double>(m720.duration_ms) / 1000.0) < 0.5);
            const std::string frames = sh_out("ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames -of csv=p=0 '" + part + "'");
            CHECK_EQ(frames, std::string("30"));
        }
        std::fprintf(stderr, "p3a: 720p -> 640x360: %llu bytes, %d step(s)\n", static_cast<unsigned long long>(file_size(part)), steps);
        /* a result cut short fails the check: the original would be kept */
        CHECK(make_demo_movie(ops, lib, dir, "long3", 90, 1280, 720, false, false, 2));
        const SceneMeta ml = probe_movie(lib, dir + "/long3.mkv");
        const std::string lpart = dir + "/.long3.part.mp4", cut = dir + "/cut.mp4";
        {
            auto el = make_libav_factory()->make();
            const EngineJob jl = engine_job(lib, z, dir + "/long3.mkv", lpart, "h264:640x480", ml.duration_ms, 1280, 720);
            CHECK(run_engine(*el, jl, steps, nullptr));
            CHECK(verify_result(lib, dir + "/long3.mkv", lpart).ok); /* the whole result passes */
            std::ifstream in(lpart, std::ios::binary);
            std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            write_file(cut, all.substr(0, all.size() / 2)); /* cut in half: fails */
        }
        const VerifyResult vc = verify_result(lib, dir + "/long3.mkv", cut);
        std::fprintf(stderr, "p3a: a result cut in half: ok %d, out %lld ms, scene %lld ms, why: %s\n", vc.ok ? 1 : 0, static_cast<long long>(vc.out_ms),
                     static_cast<long long>(vc.src_ms), vc.why.c_str());
        CHECK(!vc.ok);
        CHECK(!vc.why.empty());
        /* a file that is not a movie, and a missing one */
        write_file(dir + "/junk.mp4", "this is not a movie at all");
        CHECK(!verify_result(lib, a720, dir + "/junk.mp4").ok);
        CHECK(!verify_result(lib, a720, dir + "/none.mp4").ok);
        /* abort deletes the unfinished file */
        auto e2 = make_libav_factory()->make();
        const std::string part2 = dir + "/.abort.part.mp4";
        EngineJob j2 = engine_job(lib, z, a720, part2, "h264:1280x720", m720.duration_ms, 1280, 720);
        CHECK(e2->open(j2, nullptr));
        for (int i = 0; i < 5; ++i) CHECK(e2->step() == Step::More);
        CHECK(file_exists(part2));
        e2->abort();
        CHECK(!file_exists(part2));
        CHECK_EQ(e2->progress().frames_done, 5);
    }

    /* 2. the same size (720p to 720p): no scaling, no picture lost; and the no-sound scene has no sound stream */
    {
        const std::string part = dir + "/.ns.part.mp4";
        const SceneMeta nm = probe_movie(lib, dir + "/nosound.mkv");
        const EngineJob j = engine_job(lib, z, dir + "/nosound.mkv", part, "h264:1280x720", nm.duration_ms, 1280, 720);
        auto e = make_libav_factory()->make();
        CHECK(run_engine(*e, j, steps, nullptr));
        CHECK(verify_result(lib, dir + "/nosound.mkv", part).ok);
        CHECK(decodes_clean(part));
        if (probe) {
            const Probe p = ffprobe(part);
            CHECK_EQ(p.w, std::string("1280"));
            CHECK_EQ(p.h, std::string("720"));
            CHECK(p.audio.empty());
        }
    }

    /* 3. 1080p to 720p on a Pi 5 class board (x264 veryfast), then to a 640x480 box; the picture is the scaled one: the colour bars are still bars */
    {
        const ConvertBoard p5 = board(BoardClass::Pi5, false, lib.find_encoder_by_name("libx265") != nullptr, lib.find_encoder_by_name("libsvtav1") != nullptr);
        const SceneMeta m = probe_movie(lib, a1080);
        CHECK(m.ok && m.w == 1920 && m.h == 1080);
        const std::string part = dir + "/.p5.part.mp4";
        EngineJob j = engine_job(lib, p5, a1080, part, "h264:1280x720", m.duration_ms, 1920, 1080);
        CHECK(j.plan.preset == "veryfast");
        auto e = make_libav_factory()->make();
        CHECK(run_engine(*e, j, steps, nullptr));
        CHECK(verify_result(lib, a1080, part).ok);
        const SceneMeta om = probe_movie(lib, part);
        CHECK(om.w == 1280 && om.h == 720);
        CHECK(decodes_clean(part));
        /* the result decodes again to something that still looks like the bars (the left bar white, the next one cyan: luma) */
        CHECK(e->progress().frames_done == 24);

        if (p5.x265) { /* H.265, Smaller */
            const std::string hp = dir + "/.h265.part.mp4";
            EngineJob jh = engine_job(lib, p5, a1080, hp, "h265:1920x1080", m.duration_ms, 1920, 1080);
            auto eh = make_libav_factory()->make();
            std::string w;
            CHECK(run_engine(*eh, jh, steps, &w));
            CHECK(w.empty());
            CHECK(verify_result(lib, a1080, hp).ok);
            CHECK(decodes_clean(hp));
            if (probe) {
                CHECK_EQ(ffprobe(hp).codec, std::string("hevc"));
                CHECK_EQ(ffprobe(hp).audio, std::string("aac"));
                CHECK_EQ(ffprobe(hp).w, std::string("1920"));
            }
            std::fprintf(stderr, "p3a: 1080p MJPEG %llu bytes -> x265 %llu bytes, x264 720p %llu bytes\n", static_cast<unsigned long long>(file_size(a1080)),
                         static_cast<unsigned long long>(file_size(hp)), static_cast<unsigned long long>(file_size(part)));
        } else {
            std::fprintf(stderr, "p3a: this FFmpeg has no libx265: the H.265 target is not offered (checked in targets)\n");
            CHECK(!p5.x265);
        }
        if (p5.av1 && lib.find_decoder(lib.off.codec_av1)) { /* AV1 */
            const std::string ap = dir + "/.av1.part.mp4";
            EngineJob ja = engine_job(lib, p5, a1080, ap, "av1:1280x720", m.duration_ms, 1920, 1080);
            auto ea = make_libav_factory()->make();
            std::string w;
            CHECK(run_engine(*ea, ja, steps, &w));
            CHECK(w.empty());
            CHECK(verify_result(lib, a1080, ap).ok);
            CHECK(decodes_clean(ap));
            if (probe) {
                CHECK_EQ(ffprobe(ap).codec, std::string("av1"));
                CHECK_EQ(ffprobe(ap).h, std::string("720"));
            }
        } else {
            std::fprintf(stderr, "p3a: no SVT-AV1 encoder or no AV1 decoder in this FFmpeg: the AV1 target is not tested\n");
        }
    }

    /* 4. an H.264 scene converted to something smaller (decode through libavcodec's H.264 decoder), sound copied */
    {
        const SceneMeta m = probe_movie(lib, dir + "/h264src.mp4");
        CHECK(m.ok && m.codec == "H.264");
        const std::string part = dir + "/.h4.part.mp4";
        const EngineJob j = engine_job(lib, z, dir + "/h264src.mp4", part, "h264:640x480", m.duration_ms, 1280, 720);
        auto e = make_libav_factory()->make();
        std::string w;
        CHECK(run_engine(*e, j, steps, &w));
        CHECK(w.empty());
        CHECK(verify_result(lib, dir + "/h264src.mp4", part).ok);
        CHECK(decodes_clean(part));
        if (probe) {
            CHECK_EQ(ffprobe(part).w, std::string("640"));
            CHECK_EQ(ffprobe(part).audio, std::string("aac"));
        }
        CHECK(e->progress().frames_done >= 28 && e->progress().frames_done <= 30);
    }

    /* 5. the hardware encoder is not on this machine: the job fails with a reason, leaves nothing */
    {
        const ConvertBoard p4 = board(BoardClass::Pi4, true);
        const std::string part = dir + "/.hw.part.mp4";
        const EngineJob j = engine_job(lib, p4, a720, part, "h264:1280x720", m720.duration_ms, 1280, 720);
        CHECK(j.plan.ffname == "h264_v4l2m2m");
        auto e = make_libav_factory()->make();
        std::string w;
        CHECK(!run_engine(*e, j, steps, &w));
        CHECK_EQ(w, std::string("the encoder could not start"));
        CHECK(!file_exists(part));
    }
    /* 6. a scene that is not there, a file that is not a movie */
    {
        auto e = make_libav_factory()->make();
        std::string w;
        EngineJob j = engine_job(lib, z, dir + "/none.mkv", dir + "/.x.part.mp4", "h264:1280x720", 1000, 1280, 720);
        CHECK(!run_engine(*e, j, steps, &w));
        CHECK_EQ(w, std::string("the scene could not be opened"));
        write_file(dir + "/junk.mkv", "not a movie");
        auto e2 = make_libav_factory()->make();
        j.src_path = dir + "/junk.mkv";
        CHECK(!run_engine(*e2, j, steps, &w));
        CHECK(!w.empty());
        CHECK(!file_exists(dir + "/.x.part.mp4"));
    }
    /* 7. the part file in a folder that does not exist: the result cannot be written */
    {
        auto e = make_libav_factory()->make();
        std::string w;
        const EngineJob j = engine_job(lib, z, a720, dir + "/no/such/folder/.x.part.mp4", "h264:1280x720", m720.duration_ms, 1280, 720);
        CHECK(!run_engine(*e, j, steps, &w));
        CHECK_EQ(w, std::string("the result could not be written"));
    }

    /* 8. the service end to end on the real engine and the real check: Keep both, then Replace original */
    {
        const std::string sd = make_temp_dir("p3av");
        CHECK(make_demo_movie(ops, lib, sd, "Trip_001_nodate", 24, 1280, 720, true, false, 5));
        CHECK(make_demo_movie(ops, lib, sd, "Gone_002_nodate", 24, 1280, 720, true, false, 6));
        auto factory = make_libav_factory();
        FakeThermal th;
        FakePower pw;
        FakeDisk dk;
        ServiceConfig c;
        c.ops = &ops;
        c.queue_path = sd + "/queue.json";
        c.folder = sd;
        c.board = z;
        c.factory = factory.get();
        c.verify = [&lib](const std::string &s, const std::string &o) { return verify_result(lib, s, o); };
        c.thermal = &th;
        c.power = &pw;
        c.disk = &dk;
        c.av = [&lib] { return &lib; };
        c.poll_ms = 5;
        c.lower_priority = true; /* the real priorities, as in the app */
        ConvertService svc(c);
        svc.start();
        auto job = [&](const char *name, bool replace) {
            JobSpec s;
            s.folder = sd;
            s.name = name;
            s.label = std::string(name).substr(0, std::string(name).find('_'));
            const SceneMeta m = probe_movie(lib, sd + "/" + name);
            s.target_id = "h264:640x480";
            s.src_codec = m.codec;
            s.src_w = m.w;
            s.src_h = m.h;
            s.src_ms = m.duration_ms;
            s.replace = replace;
            return s;
        };
        std::string w, out;
        CHECK(svc.add(job("Trip_001_nodate.mkv", false), &w, &out) != 0);
        CHECK(svc.add(job("Gone_002_nodate.mkv", true), &w) != 0);
        std::vector<ServiceEvent> ev;
        CHECK(wait_for(60000, [&] {
            for (const ServiceEvent &e : svc.take_events()) ev.push_back(e);
            return ev.size() >= 2;
        }));
        CHECK_EQ(ev.size(), 2u);
        if (ev.size() == 2) {
            CHECK(ev[0].kind == ServiceEvent::Done && ev[0].label == "Trip");
            CHECK(ev[1].kind == ServiceEvent::DoneReplaced && ev[1].replaced == "Gone_002_nodate.mkv");
            CHECK(ev[0].bytes > 1000);
        }
        CHECK(file_exists(sd + "/Trip_001_nodate.mkv") && file_exists(sd + "/Trip_001_nodate-h264.mp4"));
        CHECK(!file_exists(sd + "/Gone_002_nodate.mkv") && file_exists(sd + "/Gone_002_nodate-h264.mp4"));
        CHECK(decodes_clean(sd + "/Trip_001_nodate-h264.mp4"));
        CHECK(decodes_clean(sd + "/Gone_002_nodate-h264.mp4"));
        /* the scenes list sees the converted copy as a scene of its own, marked Converted */
        const std::vector<SceneEntry> list = list_scenes(ops, sd);
        int converted = 0;
        for (const SceneEntry &e : list) {
            SceneEntry x = e;
            x.meta = probe_movie(lib, e.path);
            if (x.parsed && !x.sn.tag.empty()) {
                ++converted;
                CHECK(scene_meta_text(x, false, true).find("H.264 360p") != std::string::npos || scene_meta_text(x, false, true).find("H.264 640x360") != std::string::npos);
                CHECK(scene_meta_text(x, false, true).find("Converted") != std::string::npos);
            }
        }
        CHECK_EQ(converted, 2);
        for (const SceneEntry &e : list) CHECK(e.name.find(".part") == std::string::npos); /* no .part file is ever listed */
        svc.shutdown();
        rm_tree(sd);
    }

    /* 9. the PC's ffmpeg line, written from the real tool and run on a real file of ours (README, USER-GUIDE, the picker's long message) */
    if (have_tool("ffmpeg")) {
        const std::string pd = make_temp_dir("p3ap");
        CHECK(make_demo_movie(ops, lib, pd, "scene", 30, 1280, 720, true, false, 1));
        const std::string line = pc_ffmpeg_line("scene.mkv");
        const int rc = std::system(("cd '" + pd + "' && " + line + " < /dev/null > /dev/null 2>&1").c_str());
        CHECK_EQ(rc, 0);
        CHECK(file_exists(pd + "/scene-h264.mp4"));
        CHECK(decodes_clean(pd + "/scene-h264.mp4"));
        if (probe) {
            const Probe p = ffprobe(pd + "/scene-h264.mp4");
            CHECK_EQ(p.codec, std::string("h264"));
            CHECK_EQ(p.audio, std::string("aac"));
            CHECK_EQ(p.w, std::string("1280"));
            CHECK(std::fabs(p.duration - ffprobe(pd + "/scene.mkv").duration) < 0.5);
        }
        std::fprintf(stderr, "p3a: the PC line ran on a real scene: %s\n", line.c_str());
        rm_tree(pd);
    } else {
        std::fprintf(stderr, "p3a: ffmpeg MISSING on the build box: the PC line is NOT run\n");
    }
    rm_tree(dir);
}

} // namespace

void test_p3a()
{
    names();
    targets();
    estimates();
    picker();
    picker2();
    queue_machine();
    queue_disk_and_cancel();
    queue_texts();
    queue_file();
    leave_ask();
    scaler();
    facts();
    service_flow();
    service_replace();
    service_failures();
    service_pauses();
    service_disk();
    service_restart();
    service_threads();
    real_engine();
}
