/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P2a (0.2.0): the controller with the fake camera. The first start (a new install takes the board default and
 * writes it; a settings file of 0.1.3 keeps MJPEG copy, writes it and sets the hint, which goes when the Format page is
 * opened or a format picked; a second start reads what was written), the Format rows and set_format (a Too slow or hidden
 * row is refused), a scene in H.264 through x264 (fragmented MP4, the chip text, the file plays), the hardware encoder missing
 * on a board that should have it (the scene goes on in MJPEG copy), the watchdog's question answered by Cancel (same
 * format, the scene goes on) and by Switch (the scene is finished, a new one in MJPEG copy, the 5 s notice).
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "record/av_libs.hpp"
#include "record/fmp4_repair.hpp"
#include "scenes/fileops.hpp"

#include <sys/stat.h>

#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>

using namespace vhs;

namespace {

ControllerConfig cfg(const std::string &folder, const char *soc, bool hw, const std::string &set = "")
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = folder;
    c.soc_override = soc;
    c.fake_hw_h264 = hw;
    c.clock_synced = 0;
    c.utc = true;
    c.fake_mic = "tone";
    c.settings_overrides = set;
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

bool streaming(Controller &ctl)
{
    if (!step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; })) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    return true;
}

bool exists(const std::string &p)
{
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

std::string slurp(const std::string &p)
{
    std::ifstream f(p);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

bool seen_row(const std::vector<FormatRow> &rows, const std::string &id)
{
    for (const FormatRow &r : rows)
        if (r.fmt.id() == id) return true;
    return false;
}

void first_start()
{
    const std::string dir = make_temp_dir("p2a");
    /* a new install on a Pi 4B: the board default, written at once, no hint */
    {
        const std::string sp = dir + "/new/settings.json";
        make_dirs(dir + "/new");
        ControllerConfig c = cfg(dir + "/new/f", "pi4", true);
        c.settings_path = sp;
        c.persist = true;
        {
            Controller ctl(c);
            CHECK_EQ(ctl.settings().format, std::string("h264:1280x720"));
            CHECK_EQ(ctl.settings().format_hint, std::string("done"));
            CHECK(!ctl.format_hint_shown());
            CHECK_EQ(ctl.format_in_force().id(), std::string("h264:1280x720"));
            CHECK(ctl.board_profile().cls == BoardClass::Pi4 && ctl.board_profile().hw_h264);
            const std::string saved = slurp(sp);
            CHECK(saved.find("\"format\"") != std::string::npos);
            CHECK(saved.find("h264:1280x720") != std::string::npos);
        }
        /* the second start reads it and changes nothing */
        Controller again(c);
        CHECK_EQ(again.settings().format, std::string("h264:1280x720"));
    }
    /* a user of 0.1.3: a file without "format": MJPEG copy at their video size kept, the hint row pending */
    {
        const std::string sp = dir + "/old/settings.json";
        make_dirs(dir + "/old");
        CHECK(write_file(sp, R"({"folder":"~/VHS","prefix":"scene","video_size":"1920x1080","self_timer_s":3})"));
        ControllerConfig c = cfg(dir + "/old/f", "pi4", true);
        c.settings_path = sp;
        c.persist = true;
        {
            Controller ctl(c);
            CHECK_EQ(ctl.settings().format, std::string("mjpeg:1920x1080"));
            CHECK_EQ(ctl.settings().format_hint, std::string("pending"));
            CHECK_EQ(ctl.settings().self_timer_s, 3); /* the rest of their file is theirs still */
            CHECK(ctl.format_hint_shown());
            CHECK_EQ(ctl.format_in_force().id(), std::string("mjpeg:1920x1080")); /* no jump to H.264 */
            const std::vector<FormatRow> rows = ctl.format_rows();
            int defaults = 0;
            for (const FormatRow &r : rows) {
                defaults += r.is_default;
                if (r.fmt.id() == "mjpeg:1920x1080") CHECK(r.current && !r.is_default); /* no Default mark on theirs */
            }
            CHECK_EQ(defaults, 1);
            CHECK(rows[0].is_default && rows[0].fmt.id() == "h264:1280x720");
            CHECK(slurp(sp).find("mjpeg:1920x1080") != std::string::npos); /* written once */
            /* opening the page takes the hint away; the format is untouched */
            ctl.format_hint_seen();
            CHECK(!ctl.format_hint_shown());
            CHECK_EQ(ctl.settings().format, std::string("mjpeg:1920x1080"));
        }
        Controller again(c); /* it stays gone, the format stays */
        CHECK(!again.format_hint_shown());
        CHECK_EQ(again.settings().format, std::string("mjpeg:1920x1080"));
    }
    /* picking a format takes the hint away too, and a pick that is not selectable is refused */
    {
        const std::string sp = dir + "/pick/settings.json";
        make_dirs(dir + "/pick");
        CHECK(write_file(sp, R"({"prefix":"scene"})"));
        ControllerConfig c = cfg(dir + "/pick/f", "zero2", true);
        c.settings_path = sp;
        c.persist = true;
        Controller ctl(c);
        CHECK(ctl.format_hint_shown());
        CHECK_EQ(ctl.format_in_force().id(), std::string("mjpeg:1280x720"));
        CHECK(!ctl.set_format("h264:1920x1080")); /* Too slow on a Zero 2 W: not selectable for recording */
        CHECK(ctl.format_hint_shown());
        CHECK(!ctl.set_format("h264:2560x1440"));  /* not a row */
        CHECK(!ctl.set_format("nonsense"));
        CHECK(ctl.set_format("h264:1280x720"));    /* Borderline: selectable */
        CHECK_EQ(ctl.settings().format, std::string("h264:1280x720"));
        CHECK(!ctl.format_hint_shown());
        CHECK(ctl.set_format("h264:640x480"));
        CHECK(slurp(sp).find("h264:640x480") != std::string::npos);
        const std::vector<FormatRow> rows = ctl.format_rows();
        CHECK(seen_row(rows, "h264:1920x1080")); /* listed */
        for (const FormatRow &r : rows)
            if (r.fmt.id() == "h264:1920x1080") CHECK(!r.selectable && r.badge == Badge::TooSlow);
    }
    rm_tree(dir);
}

void h264_scene()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !av->find_encoder_by_name("libx264")) {
        SKIP("p2a controller: no FFmpeg with libx264 on the build box");
        return;
    }
    if (!TurboJpeg::get().can_encode()) {
        SKIP("p2a controller: no libturbojpeg.so.0 (the fake camera's MJPEG)");
        return;
    }
    const std::string dir = make_temp_dir("p2ar");

    /* 1. a Pi 5 (x264): a scene in H.264 720p: the chip text, an MP4 with H.264 and AAC, the file plays */
    {
        Controller ctl(cfg(dir + "/a", "pi5", false, "format=h264:1280x720"));
        ctl.start();
        CHECK(streaming(ctl));
        ctl.record(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.rec_started && x.rec_ms > 1500; }, &s));
        CHECK(s.recording && s.rec_h264);
        CHECK_EQ(s.rec_format, std::string("H.264 720p"));
        CHECK_EQ(s.rec_mode.w, 1280);
        CHECK(s.rec_photo_ok);
        CHECK(!s.rec_behind);
        ctl.record(mono_ms());
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return !x.recording; }, &s));
        CHECK_EQ(s.last_scene, std::string("scene_001_nodate.mp4"));
        const std::string f = dir + "/a/scene_001_nodate.mp4";
        CHECK(exists(f));
        CHECK(!exists(dir + "/a/scene_001_nodate.mkv"));
        const Fmp4Scan fs = fmp4_scan(posix_file_ops(), f);
        CHECK(fs.ok && fs.fragments >= 1 && fs.good_end == fs.size);
        const RecorderStatus st = ctl.last_recording();
        CHECK(st.stop == RecStop::User);
        CHECK_EQ(st.encoder, std::string("libx264"));
        CHECK(st.frames >= 40);
        if (std::system("command -v ffprobe > /dev/null 2>&1") == 0) {
            const std::string out = "ffprobe -v error -show_entries stream=codec_name -of csv=p=0 '" + f + "' > '" + dir + "/probe.txt'";
            CHECK(std::system(out.c_str()) == 0);
            const std::string p = slurp(dir + "/probe.txt");
            CHECK(p.find("h264") != std::string::npos && p.find("aac") != std::string::npos);
        }
        ctl.stop();
    }

    /* 2. the same format on a Zero 2 W whose hardware encoder cannot be opened (this box has none): the scene goes on as
     * MJPEG copy at the same size (the app's own fall-back), the setting is untouched, the log says so */
    {
        Controller ctl(cfg(dir + "/b", "zero2", true, "format=h264:640x480"));
        ctl.start();
        CHECK(streaming(ctl));
        CHECK_EQ(ctl.format_plan().mode.fourcc, kYUYV); /* position B: from YUYV, no decode */
        CHECK_EQ(ctl.format_plan().enc == EncKind::Hardware, true);
        ctl.record(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.recording && x.rec_started && x.rec_ms > 600 && x.rec_format == "MJPEG 640x480"; }, &s));
        CHECK(!s.rec_h264);
        CHECK_EQ(ctl.settings().format, std::string("h264:640x480")); /* the setting stays */
        ctl.record(mono_ms());
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return !x.recording; }));
        CHECK(exists(dir + "/b/scene_001_nodate.mkv") || exists(dir + "/b/scene_002_nodate.mkv"));
        CHECK(!exists(dir + "/b/scene_001_nodate.mp4")); /* the failed attempt left nothing */
        ctl.stop();
    }

    /* 3. the question: Cancel keeps the scene in H.264, the notice is not shown */
    {
        ControllerConfig c = cfg(dir + "/c", "pi5", false, "format=h264:1280x720");
        c.fake_behind_ms = 800;
        Controller ctl(c);
        ctl.start();
        CHECK(streaming(ctl));
        ctl.record(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.rec_behind; }, &s));
        CHECK(s.recording && s.rec_h264 && s.rec_format == "H.264 720p"); /* the scene keeps recording behind the question */
        const std::uint64_t at = s.rec_bytes;
        ctl.behind_cancel(mono_ms());
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.recording && !x.rec_behind; }, &s));
        CHECK_EQ(s.rec_format, std::string("H.264 720p")); /* never switched by itself */
        CHECK(step_until(ctl, 4000, [at](const Snapshot &x) { return x.rec_bytes > at; })); /* and it still writes */
        ctl.record(mono_ms());
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return !x.recording; }, &s));
        CHECK(s.notice.text != kNoticeFellBehind);
        CHECK(exists(dir + "/c/scene_001_nodate.mp4"));
        CHECK(!exists(dir + "/c/scene_002_nodate.mkv"));
        ctl.stop();
    }

    /* 4. the question: Switch finishes the scene and goes on in MJPEG copy as a new one, with the 5 s notice */
    {
        ControllerConfig c = cfg(dir + "/d", "pi5", false, "format=h264:1280x720");
        c.fake_behind_ms = 800;
        Controller ctl(c);
        ctl.start();
        CHECK(streaming(ctl));
        ctl.record(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.rec_behind; }, &s));
        ctl.behind_switch(mono_ms());
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.recording && !x.rec_h264 && x.rec_started; }, &s));
        CHECK_EQ(s.rec_format, std::string("MJPEG 720p")); /* the chip reads MJPEG */
        CHECK(!s.rec_behind);
        CHECK_EQ(s.notice.text, std::string(kNoticeFellBehind));
        CHECK_EQ(s.notice.ms, kNoticeFellBehindMs); /* 5 s, the same line whoever switched */
        CHECK_EQ(ctl.settings().format, std::string("h264:1280x720")); /* the next scene is the format's again */
        ctl.record(mono_ms());
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return !x.recording; }));
        CHECK(exists(dir + "/d/scene_001_nodate.mp4")); /* the first scene is finished and plays */
        CHECK(fmp4_scan(posix_file_ops(), dir + "/d/scene_001_nodate.mp4").ok);
        CHECK(exists(dir + "/d/scene_002_nodate.mkv"));
        ctl.stop();
    }
    rm_tree(dir);
}

} // namespace

void test_p2a()
{
    first_start();
    h264_scene();
}
