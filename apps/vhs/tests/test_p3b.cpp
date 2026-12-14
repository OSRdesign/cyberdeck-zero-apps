/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P3b (0.6.0): the time-lapse. The pure parts first (the intervals and the stop rules with their words, the schedule on a
 * simulated clock: 10 min at 5 s is 120 frames, a late shot is not made up, "Shot now" does not move the schedule; the camera's sleep
 * and wake; the space it needs; the texts of boards A, B, D, E, F; the pictures' names and a JPEG's size), the settings keys (an old
 * file without them, the round trip, defaults not written, unknown values, unknown keys kept), the journal's new fields (the repair of
 * recordings leaves a time-lapse alone), then the series on files with the build box's FFmpeg (the movie made by copying and checked,
 * the pictures deleted or kept, nothing taken, the 4 GiB rule's split, a broken picture), and the controller with the fake camera (a
 * run by hand, "Shot now", the camera asleep and awake, unplugged in the middle, the disk guard, the lock, stop() as the hide, a kill's
 * leftovers finished at the next start, a camera without MJPEG).
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "camera/basic_controls.hpp"
#include "camera/exposure.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "record/av_libs.hpp"
#include "record/disk_guard.hpp"
#include "record/journal.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "settings/settings.hpp"
#include "timelapse/series.hpp"
#include "timelapse/timelapse.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

using namespace vhs;

namespace {

bool exists(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

/* ------------------------------------------------------------------------------------------------ the choices */

void choices()
{
    const std::vector<int> want = {1, 2, 5, 10, 30, 60, 300, 600, 1800};
    CHECK(tl_intervals() == want);
    CHECK_EQ(tl_interval_text(5), std::string("5 s"));
    CHECK_EQ(tl_interval_text(30), std::string("30 s"));
    CHECK_EQ(tl_interval_text(60), std::string("1 min"));
    CHECK_EQ(tl_interval_text(1800), std::string("30 min"));
    CHECK_EQ(tl_interval_nearest(5), 5);
    CHECK_EQ(tl_interval_nearest(7), 5);
    CHECK_EQ(tl_interval_nearest(0), 1);
    CHECK_EQ(tl_interval_nearest(-3), 1);
    CHECK_EQ(tl_interval_nearest(100000), 1800);
    CHECK_EQ(tl_interval_nearest(250), 300);
    CHECK(!tl_sleeps(10) && tl_sleeps(30) && tl_sleeps(1800));

    std::vector<std::string> ids, texts;
    for (const TlStop &s : tl_stops()) {
        ids.push_back(s.id);
        texts.push_back(tl_stop_text(s));
    }
    CHECK((ids == std::vector<std::string>{"hand", "10min", "30min", "60min", "120min", "100frames", "500frames", "1000frames"}));
    CHECK((texts == std::vector<std::string>{"By hand", "10 min", "30 min", "1 h", "2 h", "100 frames", "500 frames", "1000 frames"}));
    CHECK(tl_stop_of("nonsense").kind == TlStopKind::Hand);
    CHECK(tl_stop_of("").kind == TlStopKind::Hand);
    CHECK(tl_stop_valid("500frames") && !tl_stop_valid("7frames"));

    CHECK_EQ(tl_planned_frames(5, tl_stop_of("10min")), 120);   /* the board test B: 5 s for 10 min */
    CHECK_EQ(tl_planned_frames(5, tl_stop_of("hand")), 0);
    CHECK_EQ(tl_planned_frames(1, tl_stop_of("60min")), 3600);
    CHECK_EQ(tl_planned_frames(1800, tl_stop_of("10min")), 1);  /* a duration shorter than the interval: the first picture */
    CHECK_EQ(tl_planned_frames(600, tl_stop_of("30min")), 3);
    CHECK_EQ(tl_planned_frames(7, tl_stop_of("10min")), 86);    /* 600 / 7 rounded up */
    CHECK_EQ(tl_planned_frames(30, tl_stop_of("500frames")), 500);
}

/* ------------------------------------------------------------------------------------------------ the schedule */

/* A run on a simulated clock (100 ms ticks): a picture is asked for when due, taken `lag` ms later; returns the pictures. */
int simulate(int interval_s, const std::string &stop, std::int64_t until_ms, std::int64_t lag, std::vector<std::int64_t> *asked = nullptr,
             std::int64_t *ended = nullptr)
{
    TlSchedule s;
    s.interval_s = interval_s;
    s.stop = tl_stop_of(stop);
    std::int64_t pending_at = -1;
    for (std::int64_t t = 0; t <= until_ms; t += 100) {
        if (pending_at >= 0 && t >= pending_at + lag) {
            ++s.frames;
            pending_at = -1;
        }
        if (pending_at < 0 && s.finished(t)) {
            if (ended) *ended = t;
            return s.frames;
        }
        if (pending_at < 0 && s.due(t)) {
            if (asked) asked->push_back(t);
            s.taken(t);
            pending_at = t;
        }
    }
    if (ended) *ended = -1;
    return s.frames;
}

void schedule()
{
    /* 10 min at 5 s: shots at 0, 5, ... 595 s, the run ends after the last one */
    std::vector<std::int64_t> asked;
    std::int64_t ended = 0;
    CHECK_EQ(simulate(5, "10min", 3600000, 200, &asked, &ended), 120);
    CHECK_EQ(asked.size(), 120u);
    CHECK_EQ(asked.front(), 0ll);
    CHECK_EQ(asked.back(), 595000ll);
    CHECK(ended >= 595000 && ended <= 600000);
    /* by hand: it never ends by itself */
    CHECK_EQ(simulate(5, "hand", 60000, 100, nullptr, &ended), 12); /* the 13th (at 60 s) is on its way */
    CHECK_EQ(ended, -1ll);
    /* a count: exactly that many */
    CHECK_EQ(simulate(1, "100frames", 3600000, 300, nullptr, &ended), 100);
    CHECK(ended >= 99000 && ended <= 100500);
    /* 1 h at 30 min: two pictures (0 and 30 min) */
    CHECK_EQ(simulate(1800, "60min", 7200000, 100), 2);
    /* a picture that takes longer than the interval: the shots it missed are not made up, the next one due after it is taken */
    asked.clear();
    simulate(1, "10min", 10000, 2500, &asked);
    CHECK(asked.size() >= 3 && asked.size() <= 5);
    CHECK_EQ(asked[0], 0ll);
    if (asked.size() >= 3) {
        CHECK_EQ(asked[1], 2500ll); /* the shot due at 1 s is taken once the first is in; 2 s is not made up */
        CHECK_EQ(asked[2], 5000ll);
    }
    TlSchedule s;
    s.interval_s = 5;
    s.taken(0);
    CHECK_EQ(s.next_due_ms(), 5000ll);
    s.taken(12300); /* late: 5 and 10 s are gone */
    CHECK_EQ(s.next_due_ms(), 15000ll);
    /* "Shot now" counts as a frame and does not move the schedule (the controller counts it without taken()) */
    TlSchedule f;
    f.interval_s = 10;
    f.stop = tl_stop_of("100frames");
    f.taken(0);
    f.frames = 99;
    CHECK(!f.finished(1000));
    ++f.frames; /* the extra picture */
    CHECK(f.finished(1000));
    CHECK_EQ(f.next_due_ms(), 10000ll);
}

void sleep_wake()
{
    /* under 30 s the camera never sleeps */
    CHECK(!tl_should_sleep(10, 9000));
    CHECK(!tl_should_sleep(5, 100000));
    /* from 30 s: it sleeps when the next shot is more than 3 s away, wakes 1.5 s before it */
    CHECK(tl_should_sleep(30, 29000));
    CHECK(!tl_should_sleep(30, 3000));
    CHECK(tl_should_sleep(30, 3001));
    CHECK(!tl_should_wake(1501));
    CHECK(tl_should_wake(1500));
    CHECK(tl_should_wake(-200)); /* late */
    /* a run at 30 s on the simulated clock: asleep from just after each picture to 1.5 s before the next */
    TlSchedule s;
    s.interval_s = 30;
    s.taken(0);
    bool asleep = false;
    std::int64_t slept = -1, woke = -1;
    for (std::int64_t t = 200; t < 30000; t += 100) {
        const std::int64_t gap = s.next_due_ms() - t;
        if (!asleep && tl_should_sleep(s.interval_s, gap)) {
            asleep = true;
            if (slept < 0) slept = t;
        } else if (asleep && tl_should_wake(gap)) {
            asleep = false;
            woke = t;
        }
    }
    CHECK_EQ(slept, 200ll);
    CHECK_EQ(woke, 28500ll);
}

/* ------------------------------------------------------------------------------------------------ the space */

void space()
{
    const std::uint64_t MB = 1000000, floor = 500ull << 20, fb = 100000;
    /* 120 frames of 100 KB: 12 MB of pictures and as much again for the movie */
    CHECK_EQ(tl_need_bytes(120, fb), 24000000ull);
    CHECK_EQ(tl_need_bytes(0, fb), 0ull);
    CHECK(tl_space(floor + 24 * MB, floor, 120, fb) == TlSpace::Ok);
    CHECK(tl_space(floor + 23 * MB, floor, 120, fb) == TlSpace::Refuse);
    CHECK(tl_space(floor - 1, floor, 120, fb) == TlSpace::Refuse);
    /* 1000 frames at a measured 300 KB: 600 MB */
    CHECK(tl_space(floor + 599 * MB, floor, 1000, 300000) == TlSpace::Refuse);
    CHECK(tl_space(floor + 600 * MB, floor, 1000, 300000) == TlSpace::Ok);
    /* by hand: refused under the floor (as REC), a warning under 100 MB above it */
    CHECK(tl_space(floor - 1, floor, 0, fb) == TlSpace::Refuse);
    CHECK(tl_space(floor + 99 * MB, floor, 0, fb) == TlSpace::Low);
    CHECK(tl_space(floor + 100 * MB, floor, 0, fb) == TlSpace::Ok);
    CHECK(tl_space(UINT64_MAX, floor, 1000, fb) == TlSpace::Ok); /* unknown: not refused */
    CHECK_EQ(tl_frames_fit(floor + 200 * MB, floor, fb), 1000ull);
    CHECK_EQ(tl_frames_fit(floor / 2, floor, fb), 0ull);
    /* during a run: the movie must still fit */
    CHECK(!tl_disk_stop(floor + 50 * MB, floor, 40 * MB));
    CHECK(tl_disk_stop(floor + 50 * MB, floor, 51 * MB));
    CHECK(!tl_disk_stop(UINT64_MAX, floor, 51 * MB));
    CHECK_EQ(tl_refuse_text(24 * MB),
             std::string("Not enough space for this time-lapse: it needs about 24 MB. Free some space, or choose a shorter Stop after."));
    /* the estimate before a run (0.6.0 release, the board test of 2026-12-13: frames of 80 to 157 KB at 1280x720 and 1280x960): 160 KB
     * at 1280x960 scaled by the pixels, never under 1 KB */
    CHECK_EQ(tl_frame_estimate(1280, 960), 160000ull);
    CHECK_EQ(tl_frame_estimate(1280, 720), 120000ull);
    CHECK_EQ(tl_frame_estimate(0, 0), 120000ull); /* no size yet: 1280x720 */
    CHECK_EQ(tl_frame_estimate(1920, 1080), 270000ull);
    CHECK_EQ(tl_frame_estimate(640, 480), 40000ull);
    CHECK_EQ(tl_frame_estimate(1, 1), 1000ull);
    /* the board's run: 120 frames in a movie of 9 MB at 1280x720 (75 KB a frame); the next run's estimate is that rate */
    const std::uint64_t rate = tl_bytes_per_mpx(9000000, 120, 1280, 720);
    CHECK_EQ(rate, 81380ull);
    CHECK_EQ(bytes_text(tl_frame_estimate(1280, 720, rate)), std::string("75 KB"));
    CHECK_EQ(bytes_text(120ull * tl_frame_estimate(1280, 720, rate)), std::string("9 MB"));
    CHECK_EQ(bytes_text(tl_frame_estimate(1280, 960, rate)), std::string("100 KB")); /* the same rate at the larger size */
    CHECK_EQ(tl_bytes_per_mpx(9000000, 0, 1280, 720), 0ull);
    CHECK_EQ(tl_bytes_per_mpx(9000000, 120, 0, 720), 0ull);
    /* before any run the board's 10 min at 5 s (120 frames) is over-estimated a little, never under: 14 MB for the 9 MB made */
    CHECK(120ull * tl_frame_estimate(1280, 720) >= 9000000ull);
}

/* ------------------------------------------------------------------------------------------------ the words */

void words()
{
    const std::uint64_t fb = 100000; /* the wording with 100 KB a frame; the estimate itself is in space() */
    CHECK_EQ(tl_movie_text(240), std::string("8 s"));
    CHECK_EQ(tl_movie_text(720), std::string("24 s"));
    CHECK_EQ(tl_movie_text(1920), std::string("1 min 4 s"));
    CHECK_EQ(tl_movie_text(1800), std::string("1 min"));
    CHECK_EQ(tl_movie_text(2), std::string("under 1 s"));
    CHECK_EQ(tl_about_text(40 * 60), std::string("about 40 minutes"));
    CHECK_EQ(tl_about_text(30), std::string("about 1 minute"));
    CHECK_EQ(tl_about_text(22 * 3600 + 1800), std::string("about 22 hours"));
    CHECK_EQ(tl_about_text(3 * 86400 + 5), std::string("about 3 days"));
    CHECK_EQ(tl_wait_text(2100), std::string("3 s"));
    CHECK_EQ(tl_wait_text(0), std::string("1 s"));
    CHECK_EQ(tl_wait_text(250000), std::string("4 min 10 s"));
    CHECK_EQ(tl_frames_text(1), std::string("1 frame"));
    CHECK_EQ(tl_frames_text(150), std::string("150 frames"));
    /* board B */
    CHECK_EQ(tl_setup_note(5, fb), std::string("720 frames an hour. One hour is a movie of 24 s and about 72 MB. Under 30 s the "
                                                          "camera keeps streaming; from 30 s it sleeps between shots."));
    CHECK_EQ(tl_setup_note(300, fb), std::string("288 frames a day. One day is a movie of 10 s and about 29 MB. Under 30 s the "
                                                            "camera keeps streaming; from 30 s it sleeps between shots."));
    /* board A: 8 GB free, the floor of 500 MB, 100 KB a frame at 5 s */
    const std::string a = tl_ready_note(5, tl_stop_of("hand"), 8000000000ull, 500ull << 20, fb);
    CHECK_EQ(a, std::string("Every 5 s until you stop. About 100 KB a frame: 8.0 GB free is about 2 days. Space starts, Tab changes the "
                            "mode, S sets up."));
    CHECK_EQ(tl_ready_note(5, tl_stop_of("hand"), UINT64_MAX, 0, fb),
             std::string("Every 5 s until you stop. About 100 KB a frame. Space starts, Tab changes the mode, S sets up."));
    CHECK_EQ(tl_ready_note(5, tl_stop_of("10min"), 8000000000ull, 0, fb),
             std::string("Every 5 s for 10 min: 120 frames, a movie of 4 s, about 12 MB. Space starts, Tab changes the mode, S sets up."));
    CHECK_EQ(tl_ready_note(2, tl_stop_of("100frames"), 8000000000ull, 0, fb),
             std::string("Every 2 s until 100 frames: a movie of 3 s, about 10 MB. Space starts, Tab changes the mode, S sets up."));
    /* the estimate at 1280x720 (120 KB a frame): the set-up note and the ready lines a run shows before it has measured one */
    const std::uint64_t e = tl_frame_estimate(1280, 720);
    CHECK_EQ(tl_setup_note(5, e), std::string("720 frames an hour. One hour is a movie of 24 s and about 86 MB. Under 30 s the "
                                              "camera keeps streaming; from 30 s it sleeps between shots."));
    CHECK_EQ(tl_ready_note(5, tl_stop_of("hand"), 8000000000ull, 500ull << 20, e),
             std::string("Every 5 s until you stop. About 120 KB a frame: 8.0 GB free is about 43 hours. Space starts, Tab changes the "
                         "mode, S sets up."));
    CHECK_EQ(tl_ready_note(5, tl_stop_of("10min"), 8000000000ull, 0, e),
             std::string("Every 5 s for 10 min: 120 frames, a movie of 4 s, about 14 MB. Space starts, Tab changes the mode, S sets up."));
    /* boards D and E */
    CHECK_EQ(tl_running_note(5, tl_stop_of("hand"), 15000000, 7900000000ull, false),
             std::string("5 s interval, until you stop. 15 MB so far, 7.9 GB left. Stop with R, Space or the red button; it saves the movie."));
    CHECK_EQ(tl_running_note(30, tl_stop_of("hand"), 32000000, 7900000000ull, true),
             std::string("30 s interval, until you stop. 32 MB so far. The last picture is not shown while the camera sleeps."));
    CHECK_EQ(tl_running_note(1, tl_stop_of("60min"), 1000000, UINT64_MAX, false),
             std::string("1 s interval, for 1 h. 1 MB so far. Stop with R, Space or the red button; it saves the movie."));
    /* board F */
    CHECK_EQ(tl_saved_text(240, 24000000), std::string("240 frames in a movie of 8 s, 24 MB. It is in Scenes."));
}

void pictures()
{
    CHECK_EQ(tl_picture_name(1), std::string("frame_00001.jpg"));
    CHECK_EQ(tl_picture_name(123456), std::string("frame_123456.jpg"));
    CHECK(tl_is_picture_name("frame_00001.jpg") && tl_is_picture_name("frame_123456.jpg"));
    CHECK(!tl_is_picture_name("frame_.jpg") && !tl_is_picture_name(".frame_00001.jpg.tmp") && !tl_is_picture_name("frame_0001a.jpg"));
    /* a JPEG's size from its frame header (APP0 and DQT before it) */
    const std::uint8_t j[] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 0x4A, 0x46, 0xFF, 0xDB, 0x00, 0x03, 0x00,
                              0xFF, 0xC0, 0x00, 0x0B, 0x08, 0x02, 0xD0, 0x05, 0x00, 0x01, 0x01, 0x11, 0x00};
    int w = 0, h = 0;
    CHECK(tl_jpeg_size(j, sizeof j, w, h));
    CHECK_EQ(w, 1280);
    CHECK_EQ(h, 720);
    CHECK(!tl_jpeg_size(j, 12, w, h));
    const std::uint8_t png[] = {0x89, 'P', 'N', 'G'};
    CHECK(!tl_jpeg_size(png, sizeof png, w, h));
}

/* ------------------------------------------------------------------------------------------------ the settings */

void settings_keys()
{
    Settings s;
    /* a file of 0.5.0 (no time-lapse keys): the defaults */
    CHECK(settings_from_json("{\"folder\":\"~/VHS\",\"prefix\":\"Trip\",\"convert_to\":\"h264:1280x720\"}", s, nullptr));
    CHECK_EQ(s.timelapse_interval_s, 5);
    CHECK_EQ(s.timelapse_stop, std::string("hand"));
    CHECK(!s.timelapse_lock && !s.timelapse_keep);
    /* the defaults are not written */
    std::string out = settings_to_json(s, nullptr);
    CHECK(out.find("timelapse") == std::string::npos);
    /* the round trip */
    s.timelapse_interval_s = 30;
    s.timelapse_stop = "500frames";
    s.timelapse_lock = true;
    s.timelapse_keep = true;
    out = settings_to_json(s, nullptr);
    Settings b;
    CHECK(settings_from_json(out, b, nullptr));
    CHECK(b == s);
    CHECK_EQ(b.timelapse_interval_s, 30);
    CHECK_EQ(b.timelapse_stop, std::string("500frames"));
    CHECK(b.timelapse_lock && b.timelapse_keep);
    Settings c = b;
    c.timelapse_keep = false;
    CHECK(!(c == b)); /* operator== sees every key */
    /* a value off the list: the nearest; an unknown stop: By hand; a wrong type: the default */
    CHECK(settings_from_json("{\"timelapse_interval_s\":7,\"timelapse_stop\":\"7frames\",\"timelapse_lock\":\"yes\"}", s, nullptr));
    CHECK_EQ(s.timelapse_interval_s, 5);
    CHECK_EQ(s.timelapse_stop, std::string("hand"));
    CHECK(!s.timelapse_lock);
    CHECK(settings_from_json("{\"timelapse_interval_s\":250}", s, nullptr));
    CHECK_EQ(s.timelapse_interval_s, 300);
    CHECK(settings_from_json("{\"timelapse_interval_s\":\"10\"}", s, nullptr));
    CHECK_EQ(s.timelapse_interval_s, 5);
    /* unknown keys of a newer VHS are kept */
    json::Value raw;
    CHECK(settings_from_json("{\"timelapse_interval_s\":60,\"timelapse_future\":42}", s, &raw));
    out = settings_to_json(s, &raw);
    CHECK(out.find("\"timelapse_future\"") != std::string::npos);
    CHECK(out.find("\"timelapse_interval_s\"") != std::string::npos);
    /* the scenes' VHS_SET */
    Settings o;
    apply_settings_overrides(o, "timelapse_interval_s=1800,timelapse_stop=10min,timelapse_lock=1,timelapse_keep=true");
    CHECK_EQ(o.timelapse_interval_s, 1800);
    CHECK_EQ(o.timelapse_stop, std::string("10min"));
    CHECK(o.timelapse_lock && o.timelapse_keep);
    apply_settings_overrides(o, "timelapse_stop=bogus,timelapse_interval_s=3");
    CHECK_EQ(o.timelapse_stop, std::string("hand"));
    CHECK_EQ(o.timelapse_interval_s, 2);
}

/* ------------------------------------------------------------------------------------------------ the journal */

void journal_fields()
{
    Journal j;
    j.kind = "timelapse";
    j.series = "scene_004_nodate";
    j.interval_s = 30;
    j.keep = true;
    j.frames = 240;
    j.state = "closed";
    j.file = "scene_004_nodate.mkv";
    j.parts = {j.file};
    Journal b;
    CHECK(journal_from_json(journal_to_json(j), b));
    CHECK(b.timelapse());
    CHECK_EQ(b.series, std::string("scene_004_nodate"));
    CHECK_EQ(b.interval_s, 30);
    CHECK_EQ(b.frames, 240);
    CHECK(b.keep);
    /* a recording's journal is as before: no kind */
    Journal r;
    r.file = "scene_001_nodate.mkv";
    CHECK(journal_to_json(r).find("kind") == std::string::npos);
    CHECK(journal_from_json(journal_to_json(r), b) && !b.timelapse());
    /* the recordings' repair leaves an open time-lapse alone, and does not count it */
    const std::string d = make_temp_dir("tlj");
    FileOps &ops = posix_file_ops();
    Journal open;
    open.kind = "timelapse";
    open.series = "scene_002_nodate";
    CHECK_EQ(journal_write(ops, d, "scene_002_nodate", open), 0);
    CHECK_EQ(open_journal_count(ops, d), 0);
    std::string why;
    if (const AvLibs *av = real_av_libs(&why)) {
        CHECK(repair_open_journals(ops, *av, d).empty());
        Journal again;
        CHECK(journal_read(ops, journal_path(d, "scene_002_nodate"), again));
        CHECK_EQ(again.state, std::string("open"));
    }
    CHECK((tl_open_series(ops, d) == std::vector<std::string>{"scene_002_nodate"}));
    rm_tree(d);
}

/* ------------------------------------------------------------------------------------------------ the series on files */

std::vector<std::uint8_t> jpeg_of(int w, int h, int k)
{
    static JpegEncoder enc;
    std::vector<std::uint8_t> bgrx(static_cast<std::size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            std::uint8_t *p = &bgrx[(static_cast<std::size_t>(y) * w + x) * 4];
            p[0] = static_cast<std::uint8_t>((x * 7 + k * 13) & 255);
            p[1] = static_cast<std::uint8_t>((y * 5 + k * 29) & 255);
            p[2] = static_cast<std::uint8_t>((x ^ y ^ (k * 3)) & 255);
            p[3] = 255;
        }
    std::vector<std::uint8_t> out;
    enc.encode_bgrx(bgrx.data(), w, h, 85, out);
    return out;
}

/* a series as a run leaves it: the pictures and the open journal */
void make_series(const std::string &folder, const std::string &stem, int n, bool keep, int w = 320, int h = 180)
{
    FileOps &ops = posix_file_ops();
    for (int i = 1; i <= n; ++i) {
        const std::vector<std::uint8_t> j = jpeg_of(w, h, i);
        CHECK_EQ(tl_write_picture(ops, folder + "/" + stem, i, j.data(), j.size()), 0);
    }
    if (n == 0) make_dirs(folder + "/" + stem);
    Journal jr;
    jr.kind = "timelapse";
    jr.series = stem;
    jr.interval_s = 5;
    jr.keep = keep;
    CHECK_EQ(journal_write(ops, folder, stem, jr), 0);
}

void series_files()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP(("the time-lapse's movie: needs FFmpeg's libraries and libturbojpeg (" + why + ")").c_str());
        return;
    }
    FileOps &ops = posix_file_ops();
    const std::string d = make_temp_dir("tls");
    /* 1. 24 pictures: a movie of 24 frames at 30 fps, checked, the pictures and their folder gone, the journal closed */
    make_series(d, "scene_001_nodate", 24, false);
    CHECK_EQ(tl_list_pictures(ops, d + "/scene_001_nodate").size(), 24u);
    TlBuild b = tl_finish(ops, *av, d, "scene_001_nodate", 4096ull << 20);
    CHECK(b.ok);
    CHECK_EQ(b.frames, 24);
    CHECK((b.files == std::vector<std::string>{"scene_001_nodate.mkv"}));
    CHECK_EQ(b.duration_ms, 800ll);
    CHECK(!b.pictures_kept);
    CHECK_EQ(tl_count_video_packets(*av, d + "/scene_001_nodate.mkv"), 24ll);
    CHECK(!exists(d + "/scene_001_nodate"));
    CHECK(!exists(d + "/.scene_001_nodate.build.mkv"));
    Journal j;
    CHECK(journal_read(ops, journal_path(d, "scene_001_nodate"), j));
    CHECK_EQ(j.state, std::string("closed"));
    CHECK_EQ(j.frames, 24);
    CHECK_EQ(j.file, std::string("scene_001_nodate.mkv"));
    {
        /* the movie plays: its stream is MJPEG at the pictures' size, 30 fps */
        const SceneMeta m = probe_movie(*av, d + "/scene_001_nodate.mkv");
        CHECK(m.ok);
        CHECK_EQ(m.w, 320);
        CHECK_EQ(m.h, 180);
        CHECK(m.duration_ms >= 760 && m.duration_ms <= 840);
    }
    /* the Scenes list: TIME-LAPSE with its frames first (board G) */
    const std::vector<SceneEntry> list = list_scenes(ops, d);
    CHECK_EQ(list.size(), 1u);
    if (!list.empty()) {
        CHECK_EQ(list[0].tl_frames, 24);
        SceneEntry e = list[0];
        e.meta = probe_movie(*av, e.path);
        CHECK_EQ(scene_meta_text(e, false, true).substr(0, 23), std::string("TIME-LAPSE - 24 frames "));
    }
    CHECK(tl_open_series(ops, d).empty());
    /* 2. Keep the single pictures On: the pictures stay */
    make_series(d, "scene_002_nodate", 5, true);
    b = tl_finish(ops, *av, d, "scene_002_nodate", 0);
    CHECK(b.ok && b.pictures_kept);
    CHECK_EQ(tl_list_pictures(ops, d + "/scene_002_nodate").size(), 5u);
    CHECK_EQ(tl_count_video_packets(*av, d + "/scene_002_nodate.mkv"), 5ll);
    /* 3. nothing taken: no movie, the folder and the journal gone */
    make_series(d, "scene_003_nodate", 0, false);
    b = tl_finish(ops, *av, d, "scene_003_nodate", 0);
    CHECK(!b.ok && b.empty);
    CHECK(!exists(d + "/scene_003_nodate"));
    CHECK(!exists(journal_path(d, "scene_003_nodate")));
    CHECK(!exists(d + "/scene_003_nodate.mkv"));
    /* 4. the split rule (D32): a split size just over the margin makes parts; every part checked, the sum is the pictures */
    make_series(d, "scene_004_nodate", 30, false);
    b = tl_finish(ops, *av, d, "scene_004_nodate", (16ull << 20) + 60000);
    CHECK(b.ok);
    CHECK(b.files.size() >= 2);
    long long sum = 0;
    for (const std::string &f : b.files) sum += tl_count_video_packets(*av, d + "/" + f);
    CHECK_EQ(sum, 30ll);
    if (b.files.size() >= 2) CHECK_EQ(b.files[1], std::string("scene_004_nodate_p2.mkv"));
    CHECK(journal_read(ops, journal_path(d, "scene_004_nodate"), j));
    CHECK_EQ(j.parts.size(), b.files.size());
    /* 5. the first picture is not a JPEG: no movie, the pictures stay, the journal says damaged */
    make_series(d, "scene_005_nodate", 3, false);
    write_file(d + "/scene_005_nodate/frame_00001.jpg", "not a picture");
    b = tl_finish(ops, *av, d, "scene_005_nodate", 0);
    CHECK(!b.ok && !b.empty && b.pictures_kept);
    CHECK(!b.error.empty());
    CHECK(!exists(d + "/scene_005_nodate.mkv"));
    CHECK_EQ(tl_list_pictures(ops, d + "/scene_005_nodate").size(), 3u);
    CHECK(journal_read(ops, journal_path(d, "scene_005_nodate"), j));
    CHECK_EQ(j.state, std::string("damaged"));
    CHECK(tl_open_series(ops, d).empty()); /* not finished again at every start */
    /* 6. a build a kill interrupted: its hidden file is replaced */
    make_series(d, "scene_006_nodate", 4, false);
    write_file(d + "/.scene_006_nodate.build.mkv", "half a movie");
    b = tl_finish(ops, *av, d, "scene_006_nodate", 0);
    CHECK(b.ok);
    CHECK(!exists(d + "/.scene_006_nodate.build.mkv"));
    CHECK_EQ(tl_count_video_packets(*av, d + "/scene_006_nodate.mkv"), 4ll);
    rm_tree(d);
}

/* ------------------------------------------------------------------------------------------------ the controller */

ControllerConfig tl_config(const std::string &folder, const std::string &set, int speed)
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = folder;
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.fake_mic = "tone";
    c.fake_free_mb = 100000;
    c.fake_tl_speed = speed;
    c.settings_overrides = "format=mjpeg:1280x720" + (set.empty() ? std::string() : "," + set);
    return c;
}

bool step_until(Controller &ctl, int ms, const std::function<bool(const Snapshot &)> &pred, Snapshot *last = nullptr)
{
    Snapshot s;
    const bool ok = wait_for(ms, [&] {
        s = ctl.step(mono_ms());
        return pred(s);
    });
    if (last) *last = s;
    return ok;
}

/* the camera streaming in Time-lapse mode (Photo, Video, Time-lapse) and the start's look for leftovers done */
bool ready(Controller &ctl)
{
    if (!step_until(ctl, 4000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.scene_count >= 0; })) return false;
    ctl.toggle_capture_mode();
    ctl.toggle_capture_mode();
    if (ctl.capture_mode() != CaptureMode::Timelapse) return false;
    if (!step_until(ctl, 4000, [](const Snapshot &x) { return x.mode.w == 1280 && x.mode.fourcc == kMJPG; })) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(600)); /* warmed up */
    return true;
}

bool saw_notice(Controller &ctl, const std::string &text, int ms)
{
    return step_until(ctl, ms, [&](const Snapshot &x) { return x.notice.text == text; });
}

void controller_runs()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP(("the controller's time-lapse: needs FFmpeg's libraries and libturbojpeg (" + why + ")").c_str());
        return;
    }
    FileOps &ops = posix_file_ops();
    const std::string dir = make_temp_dir("tlc");

    /* 1. by hand at 1 s on a clock 10 times faster: pictures every 100 ms; stopped by hand; the movie has every picture, checked;
     *    the pictures gone; the dialog's facts; Photo, Video, Time-lapse, Photo */
    {
        Controller ctl(tl_config(dir + "/a", "timelapse_interval_s=1", 10));
        ctl.start();
        CHECK(ready(ctl));
        Snapshot s = ctl.step(mono_ms());
        CHECK_EQ(s.tl_interval_s, 1);
        CHECK_EQ(s.tl_stop, std::string("hand"));
        CHECK(s.tl_free != UINT64_MAX);
        const std::uint64_t estimated = s.tl_frame_bytes;
        CHECK_EQ(estimated, tl_frame_estimate(1280, 720)); /* no run yet: the estimate at the pictures' size */
        ctl.shutter(mono_ms()); /* Space: starts */
        CHECK(ctl.timelapse_running());
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.tl_frames >= 8; }, &s));
        CHECK(s.tl_running && !s.tl_asleep);
        CHECK(s.tl_bytes > 0);
        CHECK(s.tl_run_ms >= 700);
        ctl.toggle_capture_mode(); /* refused while it runs */
        CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
        ctl.record(mono_ms()); /* R: stops (it asks nothing) */
        CHECK(!ctl.timelapse_running());
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }, &s));
        CHECK(s.tl_saved_frames >= 8);
        CHECK(s.tl_saved_bytes > 0);
        CHECK_EQ(s.tl_saved_file, std::string("scene_001_nodate.mkv"));
        CHECK_EQ(tl_count_video_packets(*av, dir + "/a/scene_001_nodate.mkv"), static_cast<long long>(s.tl_saved_frames));
        CHECK(!exists(dir + "/a/scene_001_nodate"));
        Journal j;
        CHECK(journal_read(ops, journal_path(dir + "/a", "scene_001_nodate"), j));
        CHECK(j.timelapse() && j.state == "closed");
        CHECK_EQ(j.frames, s.tl_saved_frames);
        CHECK(s.tl_frame_bytes > 0 && s.tl_frame_bytes != estimated); /* measured now */
        CHECK_EQ(s.tl_frame_bytes, tl_frame_estimate(1280, 720, tl_bytes_per_mpx(s.tl_saved_bytes, s.tl_saved_frames, 1280, 720)));
        ctl.toggle_capture_mode();
        CHECK(ctl.capture_mode() == CaptureMode::Photo);
        ctl.stop();
    }

    /* 2. "Shot now" counts as a frame without moving the schedule (30 s: the next scheduled shot is far) */
    {
        Controller ctl(tl_config(dir + "/b", "timelapse_interval_s=30", 1));
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.tl_frames == 1; }, &s));
        const std::int64_t next = s.tl_next_ms;
        CHECK(next > 25000);
        ctl.timelapse_shot_now(mono_ms());
        CHECK(step_until(ctl, 5000, [](const Snapshot &x) { return x.tl_frames == 2; }, &s));
        CHECK(s.tl_next_ms > 20000 && s.tl_next_ms <= next); /* the schedule did not move */
        /* 3. stop() (the hide, the close): the run ends, its movie is made on the scenes worker */
        ctl.stop();
        CHECK(!ctl.timelapse_running());
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }));
        CHECK_EQ(tl_count_video_packets(*av, dir + "/b/scene_001_nodate.mkv"), 2ll);
    }

    /* 4. 30 s on a clock 5 times faster (6 s): the camera sleeps after the first picture, wakes 1.5 s before the next one */
    {
        Controller ctl(tl_config(dir + "/c", "timelapse_interval_s=30", 5));
        ctl.start();
        CHECK(ready(ctl));
        const int ons = ctl.fake()->streamon_count();
        const std::int64_t t0 = mono_ms();
        ctl.shutter(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 3000, [&](const Snapshot &x) { return x.tl_asleep && ctl.pipeline().camera().asleep; }, &s));
        CHECK_EQ(s.tl_frames, 1);
        CHECK(s.state == CamState::Streaming); /* not a lost camera */
        const std::int64_t slept = mono_ms() - t0;
        CHECK(step_until(ctl, 7000, [&](const Snapshot &x) { return !x.tl_asleep && !ctl.pipeline().camera().asleep; }));
        const std::int64_t woke = mono_ms() - t0;
        CHECK(woke >= 4000 && woke <= 5200); /* 6 s - 1.5 s */
        CHECK(ctl.fake()->streamon_count() > ons);
        CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return x.tl_frames == 2; }));
        std::fprintf(stderr, "time-lapse: asleep %lld ms after the start, awake at %lld ms, the second picture at %lld ms\n",
                     static_cast<long long>(slept), static_cast<long long>(woke), static_cast<long long>(mono_ms() - t0));
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.tl_asleep; })); /* asleep again */
        ctl.timelapse_stop();
        CHECK(step_until(ctl, 5000, [](const Snapshot &x) { return x.tl_saved_seq == 1; }));
        CHECK(!ctl.pipeline().camera().asleep); /* awake after the run */
        ctl.stop();
    }

    /* 5. the camera unplugged in the middle: the run ends, the movie holds what was taken */
    {
        Controller ctl(tl_config(dir + "/d", "timelapse_interval_s=1", 10));
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 5000, [](const Snapshot &x) { return x.tl_frames >= 3; }));
        ctl.fake()->unplug();
        CHECK(step_until(ctl, 5000, [](const Snapshot &x) { return !x.tl_running; }));
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }, &s));
        CHECK(s.tl_saved_frames >= 3);
        CHECK_EQ(tl_count_video_packets(*av, dir + "/d/scene_001_nodate.mkv"), static_cast<long long>(s.tl_saved_frames));
        ctl.fake()->replug();
        ctl.stop();
    }

    /* 6. the space: a run with a stop is refused without twice its pictures above the floor; by hand under the floor too; a warning
     *    under 100 MB above it (the run starts); a run that fills the disk stops and saves */
    {
        ControllerConfig c = tl_config(dir + "/e", "timelapse_interval_s=1,timelapse_stop=1000frames,min_free_mb=100", 1);
        c.fake_free_mb = 250; /* 150 MB above the floor: 1000 frames of 120 KB (the estimate at 1280x720) need 240 MB */
        Controller ctl(c);
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        CHECK(!ctl.timelapse_running());
        const Snapshot s = ctl.step(mono_ms());
        CHECK_EQ(s.notice.text, tl_refuse_text(tl_need_bytes(1000, tl_frame_estimate(1280, 720))));
        CHECK(s.notice.red);
        CHECK(!exists(dir + "/e/.journal"));
        ctl.stop();
    }
    {
        ControllerConfig c = tl_config(dir + "/f", "timelapse_interval_s=1,min_free_mb=100", 1);
        c.fake_free_mb = 50; /* under the floor */
        Controller ctl(c);
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        CHECK(!ctl.timelapse_running());
        CHECK_EQ(ctl.step(mono_ms()).notice.text, std::string(kNoticeTlNoSpace));
        ctl.stop();
    }
    {
        ControllerConfig c = tl_config(dir + "/g", "timelapse_interval_s=1,min_free_mb=100", 10);
        c.fake_free_mb = 101; /* 1 MB above the floor: a warning, then the guard stops the run once its pictures pass 1 MB */
        Controller ctl(c);
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        CHECK(ctl.timelapse_running());
        CHECK(saw_notice(ctl, kNoticeTlLowSpace, 1000));
        Snapshot s;
        CHECK(step_until(ctl, 20000, [](const Snapshot &x) { return x.notice.text == kNoticeTlDiskFull; }, &s));
        CHECK(s.notice.red);
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1; }, &s));
        CHECK(s.tl_saved_bytes > (1ull << 20) / 2);
        ctl.stop();
    }

    /* 7. Lock exposure and colour: switched off after the first picture, on again at the end */
    {
        ControllerConfig c = tl_config(dir + "/h", "timelapse_interval_s=1,timelapse_lock=1,timelapse_keep=1", 10);
        CHECK(parse_fake_ctls("exposure,wb", c.fake_opt));
        Controller ctl(c);
        ctl.start();
        CHECK(ready(ctl));
        CHECK_EQ(ctl.fake()->exp_auto(), 3);
        CHECK_EQ(ctl.fake()->wb_auto(), 1);
        ctl.shutter(mono_ms());
        CHECK(step_until(ctl, 4000, [&](const Snapshot &) { return ctl.fake()->exp_auto() == 1 && ctl.fake()->wb_auto() == 0; }));
        /* the capture thread publishes the flag just after its writes: read it once it is there (it was a race) */
        CHECK(step_until(ctl, 2000, [&](const Snapshot &) { return ctl.pipeline().camera().locked; }));
        Snapshot s;
        CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return x.tl_frames >= 3; }));
        ctl.timelapse_stop();
        CHECK(step_until(ctl, 6000, [&](const Snapshot &x) {
            return x.tl_saved_seq == 1 && ctl.fake()->exp_auto() == 3 && ctl.fake()->wb_auto() == 1;
        }, &s));
        CHECK(step_until(ctl, 2000, [&](const Snapshot &) { return !ctl.pipeline().camera().locked; }));
        /* Keep the single pictures On */
        CHECK_EQ(tl_list_pictures(ops, dir + "/h/scene_001_nodate").size(), static_cast<std::size_t>(s.tl_saved_frames));
        ctl.stop();
    }

    /* 8. a kill in the middle of a run (pictures and an open journal left): the next start makes the movie, with a toast */
    {
        make_series(dir + "/i", "scene_007_nodate", 6, false, 1280, 720);
        Controller ctl(tl_config(dir + "/i", "", 1));
        ctl.start();
        CHECK(saw_notice(ctl, kNoticeTlRecovered, 8000));
        CHECK_EQ(tl_count_video_packets(*av, dir + "/i/scene_007_nodate.mkv"), 6ll);
        CHECK(!exists(dir + "/i/scene_007_nodate"));
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.scene_count == 1; }));
        Journal j;
        CHECK(journal_read(ops, journal_path(dir + "/i", "scene_007_nodate"), j));
        CHECK_EQ(j.state, std::string("closed"));
        CHECK_EQ(ctl.step(mono_ms()).tl_saved_seq, 0ull); /* no dialog for it: the toast says it */
        ctl.stop();
    }

    /* 9. a camera without MJPEG: refused, with the toast */
    {
        ControllerConfig c = tl_config(dir + "/j", "", 1);
        c.fake_opt.profile = FakeProfile::YuyvOnly;
        Controller ctl(c);
        ctl.start();
        CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.scene_count >= 0; }));
        ctl.toggle_capture_mode();
        ctl.toggle_capture_mode();
        ctl.shutter(mono_ms());
        CHECK(!ctl.timelapse_running());
        CHECK_EQ(ctl.step(mono_ms()).notice.text, std::string(kNoticeNoMjpegTimelapse));
        ctl.stop();
    }
    rm_tree(dir);
}

/* 0.7.0: a run in a restored Time-lapse mode: it starts only by hand, the stored mode stays Time-lapse through the run and its saving
 * (the mode cannot change meanwhile), and Time-lapse is what the file holds at quit */
void mode_kept_through_run()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP(("the remembered mode through a run: needs FFmpeg's libraries and libturbojpeg (" + why + ")").c_str());
        return;
    }
    FileOps &ops = posix_file_ops();
    const std::string dir = make_temp_dir("tlm");
    const std::string sp = dir + "/settings.json";
    write_file(sp, R"({"format":"mjpeg:1280x720","capture_mode":"timelapse","timelapse_interval_s":1})");
    auto stored = [&] {
        std::string t;
        read_small_file(ops, sp, t, 1u << 16);
        Settings s;
        settings_from_json(t, s, nullptr);
        return s.capture_mode;
    };
    {
        ControllerConfig c = tl_config(dir + "/f", "", 10);
        c.settings_overrides.clear(); /* a real (writable) settings file */
        c.settings_path = sp;
        c.persist = true;
        Controller ctl(c);
        CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.mode.w == 1280 && x.scene_count >= 0; }, &s));
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        for (int i = 0; i < 4; ++i) s = ctl.step(mono_ms());
        CHECK(!ctl.timelapse_running() && !s.tl_running); /* restored, not started */
        ctl.shutter(mono_ms());
        CHECK(ctl.timelapse_running());
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.tl_frames >= 3; }));
        ctl.toggle_capture_mode(); /* refused while it runs */
        CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
        CHECK_EQ(stored(), std::string("timelapse"));
        ctl.timelapse_stop();
        ctl.toggle_capture_mode(); /* refused while its movie is made */
        CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
        CHECK_EQ(stored(), std::string("timelapse"));
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }));
        ctl.stop();
    }
    CHECK_EQ(stored(), std::string("timelapse")); /* the mode at quit */
    rm_tree(dir);
}

} // namespace

void test_p3b()
{
    choices();
    schedule();
    sleep_wake();
    space();
    words();
    pictures();
    settings_keys();
    journal_fields();
    series_files();
    controller_runs();
    mode_kept_through_run();
}
