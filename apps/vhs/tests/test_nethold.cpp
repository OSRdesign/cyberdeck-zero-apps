/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group nethold (report 066 task V6): the generic fixes of 7.6 and the recording hold (owner ruling D5).
 *   - the rate rule: a camera with no 30 fps size offers and streams its sizes at its highest rate (a 15 fps network
 *     camera records); a camera with 30 fps sizes is unchanged;
 *   - the warm-up per camera (3 frames for a network camera, 15 for USB) and the time-lapse's wake lead (4 s for a
 *     network camera); a time-lapse of 10 pictures with the camera asleep between them;
 *   - the Controller recording from the fake network camera (fps 15, a clap every 2 s, its microphone through NetAudioCapture):
 *     a replayed stall (the scene goes on, no hold); a 2 s drop (the scene goes on, "Waiting for", the toast "is back", the
 *     gap silent for its right length, the clap in sync after it); a camera restart (the scene ends at once and plays, its
 *     toast); away past the 10 s hold (the scene ends and is saved, its toast); Edit (a cut across the gap) and Merge of
 *     two network scenes; the Microphone page on the camera's own sound connection, the chooser's row.
 * stderr is captured: the token must not be in it.
 */
#include "check.hpp"
#include "stderr_capture.hpp"

#include "app/controller.hpp"
#include "camera/capture.hpp"
#include "edit/cut.hpp"
#include "edit/join.hpp"
#include "edit/plan.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "modes/formats.hpp"
#include "movie/video_decoder.hpp"
#include "modes/select.hpp"
#include "net/fake_netcam.hpp"
#include "net/mdns.hpp"
#include "net/net_cams.hpp"
#include "net/net_camera.hpp"
#include "net/net_store.hpp"
#include "net/v4l2_router.hpp"
#include "record/av_libs.hpp"
#include "scenes/fileops.hpp"
#include "scenes/index.hpp"
#include "timelapse/timelapse.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <set>
#include <sstream>
#include <thread>

using namespace vhs;
using namespace vhs::net;

namespace {

const char *const kTok = "vhs-nethold-TOKEN-b5e19a7d";

CamMode mj(int w, int h, std::vector<int> fps)
{
    CamMode m;
    m.fourcc = kMJPG;
    m.w = w;
    m.h = h;
    m.fps = std::move(fps);
    return m;
}

/* ---- 7.6: the rate rule ------------------------------------------------------------------------------------------- */

void rate_rule()
{
    /* a USB camera with 30 fps sizes: as before */
    const std::vector<CamMode> usb = {mj(1920, 1080, {30, 15}), mj(1280, 720, {30}), mj(640, 480, {30}), mj(2592, 1944, {15})};
    CHECK_EQ(mjpeg_video_rate(usb), 30);
    CHECK(mjpeg30_sizes(usb) == (std::vector<Size>{{1920, 1080}, {1280, 720}, {640, 480}}));
    SelectInput in;
    in.listed = usb;
    Selection s = select_modes(in);
    CHECK(s.ok && s.video.fps == 30 && s.video.w == 1280 && s.light.fps == 30);
    /* a camera that tops out at 15 (the network camera's list, 066 7.6): its sizes at 15, streamed at 15 */
    const std::vector<CamMode> net = {mj(2048, 1536, {6, 5}), mj(1280, 720, {15, 10, 5}), mj(640, 480, {15, 10, 5}),
                                      mj(320, 240, {15, 10, 5})};
    CHECK_EQ(mjpeg_video_rate(net), 15);
    CHECK(mjpeg30_sizes(net) == (std::vector<Size>{{1280, 720}, {640, 480}, {320, 240}}));
    in.listed = net;
    s = select_modes(in);
    CHECK(s.ok && !s.yuyv_only);
    CHECK(s.video.w == 1280 && s.video.fps == 15);
    CHECK(s.light.fps == 15);
    CHECK(s.photo.w == 2048 || s.photo.w == 1280);
    RecFormat f;
    f.codec = VideoCodec::Mjpeg;
    f.size = Size{640, 480};
    const ModeReq m = format_mode(f, EncKind::Copy, net);
    CHECK(m.valid() && m.w == 640 && m.fps == 15);
    /* without MJPEG: no rate */
    CamMode y;
    y.fourcc = kYUYV;
    y.w = 640;
    y.h = 480;
    y.fps = {30};
    CHECK_EQ(mjpeg_video_rate({y}), 0);
    CHECK(mjpeg30_sizes({y}).empty());
    /* MJPEG only at 15 with a YUYV live view: as before 0.9.0 (the live view only); without it: MJPEG at 15 */
    const std::vector<CamMode> slow = {mj(1920, 1080, {15}), y};
    CHECK_EQ(mjpeg_video_rate(slow), 30);
    in.listed = slow;
    CHECK(select_modes(in).yuyv_only);
    CHECK_EQ(mjpeg_video_rate({mj(1920, 1080, {15})}), 15);
}

/* ---- 7.6: the warm-up, the wake lead, a time-lapse with sleep ----------------------------------------------------- */

FakeNetcamOptions fake_opts()
{
    FakeNetcamOptions o;
    o.token = kTok;
    o.name = "Fake cam";
    return o;
}

NetCamConfig cfg_for(const FakeNetcam &f)
{
    NetCamConfig c;
    c.port = f.port();
    c.token = kTok;
    c.expect_id = f.options().id;
    c.stall_ms = 1000;
    c.retry_ms = 150;
    c.connect_timeout_ms = 500;
    return c;
}

void warmup_and_lead()
{
    CaptureConfig cc;
    CameraRef usb, net;
    usb.path = "/dev/video0";
    net.path = "net:192.168.4.1:80";
    CHECK_EQ(cc.warmup_for(usb), kWarmupFrames);
    CHECK_EQ(cc.warmup_for(net), kNetWarmupFrames);
    CHECK_EQ(kWarmupFrames, 15);
    CHECK_EQ(kNetWarmupFrames, 3);
    /* the wake lead: 1.5 s for a USB camera as before, 4 s for a network camera; it sleeps only past lead + 1.5 s */
    CHECK_EQ(tl_wake_lead_ms(false), kTlWakeEarlyMs);
    CHECK_EQ(tl_wake_lead_ms(true), kTlWakeEarlyNetMs);
    CHECK(tl_should_wake(1500) && !tl_should_wake(1600));
    CHECK(tl_should_wake(3900, kTlWakeEarlyNetMs) && !tl_should_wake(4100, kTlWakeEarlyNetMs));
    CHECK(tl_should_sleep(30, 3100) && !tl_should_sleep(30, 2900));
    CHECK(!tl_should_sleep(30, 5400, kTlWakeEarlyNetMs) && tl_should_sleep(30, 5600, kTlWakeEarlyNetMs));
    CHECK(!tl_should_sleep(10, 9000, kTlWakeEarlyNetMs)); /* under 30 s it never sleeps */
}

void timelapse_sleep()
{
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    FakeNetcam f(o);
    CHECK(f.start());
    NetRouter router;
    NetCamera *cam = router.add(cfg_for(f));
    std::unique_ptr<CameraFinder> finder = make_net_finder(*cam);
    CaptureConfig c;
    c.api = &router;
    c.finder = finder.get();
    c.poll_ms = 50;
    c.retry_ms = 100;
    parse_mode("MJPG:640x480:15", c.want);
    LatestMailbox<Frame> box;
    Capture cap(c, box);
    cap.start();
    CHECK(wait_for(5000, [&] { return cap.status().state == CamState::Streaming && cap.frames() > 3; }));
    CHECK_EQ(cap.stream_timing().warmup, kNetWarmupFrames);
    ModeReq m;
    parse_mode("MJPG:640x480:15", m);
    const int s0 = f.streams_started();
    int shots = 0;
    std::int64_t worst = 0;
    for (int i = 0; i < 10; ++i) {
        const std::int64_t t0 = mono_ms();
        if (i > 0) cap.set_asleep(false); /* the wake, as tl_step does it kTlWakeEarlyNetMs before the shot */
        cap.request_photo(m, static_cast<std::uint64_t>(100 + i), false);
        PhotoShot shot;
        const bool got = wait_for(6000, [&] { return cap.take_photo(shot); });
        CHECK(got && shot.ok && shot.id == static_cast<std::uint64_t>(100 + i));
        shots += got && shot.ok ? 1 : 0;
        worst = std::max(worst, mono_ms() - t0);
        cap.set_asleep(true);
        CHECK(wait_for(3000, [&] { return cap.status().asleep && !f.streaming(); }));
        CHECK(cam->status().link == NetLink::Open); /* asleep: the camera is open, nothing streams */
    }
    std::fprintf(stderr, "nethold time-lapse: 10 pictures, the slowest wake to picture %lld ms\n", static_cast<long long>(worst));
    CHECK_EQ(shots, 10);
    CHECK(f.streams_started() - s0 >= 9); /* a new /av at every wake */
    CHECK(worst < kTlWakeEarlyNetMs);     /* the wake lead covers the wake on a local link */
    cap.stop();
    f.stop();
}

/* ---- the Controller with the fake network camera ------------------------------------------------------------------ */

SavedNetCam saved_of(const FakeNetcam &f)
{
    SavedNetCam c;
    c.id = f.options().id;
    c.name = "Garden cam";
    c.address = "127.0.0.1";
    c.port = f.port();
    c.token = kTok;
    c.sensor = "OV3660";
    c.mode = "wifi";
    return c;
}

ControllerConfig ctl_config(const std::string &dir)
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = dir + "/VHS";
    c.settings_path = dir + "/settings.json";
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    NetCamsOptions o;
    o.browse = [](const MdnsBrowseOptions &) { return MdnsBrowseResult(); };
    o.find_every_ms = 50;
    o.probe_watch_ms = 200;
    o.probe_idle_ms = 200;
    o.probe_timeout_ms = 500;
    o.mdns_fallback_ms = 0;
    c.net_opt = o;
    return c;
}

/* Steps the controller until pred, gathering the toasts it showed meanwhile */
struct Driver {
    Controller &ctl;
    Snapshot s;
    std::vector<Notice> toasts;
    bool away_seen = false;
    std::int64_t away_ms = 0;
    bool until(int ms, const std::function<bool(const Snapshot &)> &pred)
    {
        return wait_for(ms, [&] {
            s = ctl.step(mono_ms());
            if (!s.notice.text.empty() && (toasts.empty() || toasts.back().text != s.notice.text)) toasts.push_back(s.notice);
            if (s.rec_net_away) {
                away_seen = true;
                away_ms = std::max(away_ms, s.rec_net_away_ms);
            }
            return pred(s);
        });
    }
    void run(int ms)
    {
        until(ms, [](const Snapshot &) { return false; });
    }
    const Notice *toast(const char *id) const
    {
        for (const Notice &n : toasts)
            if (n.id == id) return &n;
        return nullptr;
    }
};

/* The camera went away: VHS takes the fake USB camera meanwhile (as for an unplugged one); back, the user picks it again */
bool back_to_net(Driver &d)
{
    d.run(1500); /* the camera answers again */
    std::int64_t asked = 0;
    const bool ok = d.until(20000, [&](const Snapshot &x) {
        if (x.state == CamState::Streaming && x.camera_key == "net:a1b2c3") return true;
        if (x.state == CamState::Streaming && mono_ms() - asked > 3000) { /* the pick, again if the camera was not there yet */
            asked = mono_ms();
            const bool picked = d.ctl.select_camera("net:a1b2c3");
            std::fprintf(stderr, "nethold: the network camera picked again: %s\n", picked ? "switching" : "refused");
        }
        return false;
    });
    std::fprintf(stderr, "nethold: back on the network camera: %s (%s)\n", ok ? "yes" : "no", d.s.camera_key.c_str());
    return ok;
}

bool have_tool(const char *t) { return std::system(("command -v " + std::string(t) + " > /dev/null 2>&1").c_str()) == 0; }

std::string run_cmd(const std::string &cmd)
{
    std::string out;
    FILE *p = popen(cmd.c_str(), "r");
    if (!p) return out;
    char buf[65536];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
    pclose(p);
    return out;
}

std::vector<double> numbers(const std::string &text)
{
    std::vector<double> v;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        if (!line.empty() && line != "N/A") v.push_back(std::atof(line.c_str()));
    return v;
}

std::string probe_field(const std::string &f, const char *sel, const char *field)
{
    std::string r = run_cmd(std::string("ffprobe -v error -select_streams ") + sel + " -show_entries stream=" + field +
                            " -of default=nw=1:nk=1 '" + f + "'");
    while (!r.empty() && (r.back() == '\n' || r.back() == '\r')) r.pop_back();
    return r;
}

double duration_of(const std::string &f)
{
    return std::atof(run_cmd("ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 '" + f + "'").c_str());
}

/* decodes the whole file: FFmpeg says nothing. (Not counted: the null muxer's own "non monotonically increasing dts",
 * when two frames of a variable-rate scene round to one tick of the nominal 1/15 s; after a reconnect the camera's frame
 * grid starts again half a tick off. The file's own timestamps are rising: checked by the caller.) */
bool plays(const std::string &f)
{
    const std::string err = run_cmd("ffmpeg -v error -i '" + f + "' -f null - 2>&1 | grep -v 'non monotonically increasing dts'");
    if (!err.empty()) std::fprintf(stderr, "nethold: %s: %s\n", f.c_str(), err.c_str());
    return err.empty();
}

std::string scene_path(const std::string &dir, const std::string &name)
{
    return name.find('/') == 0 ? name : dir + "/VHS/" + name;
}

/* The scene with the drop: the video's gap is silent for its length, the clap after it in sync */
struct GapFacts {
    double gap_from = 0, gap_to = 0; /* the video's gap (file seconds) */
    double v0 = 0;
};

GapFacts check_gap_scene(const std::string &f)
{
    GapFacts g;
    CHECK_EQ(probe_field(f, "v:0", "codec_name"), std::string("mjpeg"));
    CHECK_EQ(probe_field(f, "a:0", "codec_name"), std::string("aac"));
    CHECK_EQ(probe_field(f, "a:0", "sample_rate"), std::string("16000"));
    CHECK(plays(f));
    const std::vector<double> vp = numbers(run_cmd("ffprobe -v error -select_streams v -show_entries packet=pts_time -of csv=p=0 '" + f + "'"));
    const std::vector<double> af =
        numbers(run_cmd("ffprobe -v error -select_streams a -show_entries frame=pts_time -of csv=p=0 '" + f + "' | head -1"));
    const std::string raw = run_cmd("ffmpeg -v error -i '" + f + "' -map 0:a -f s16le -ac 1 -");
    std::vector<std::int16_t> pcm(raw.size() / 2);
    if (!pcm.empty()) std::memcpy(pcm.data(), raw.data(), pcm.size() * 2);
    CHECK(vp.size() > 100 && !af.empty() && !pcm.empty());
    CHECK(std::adjacent_find(vp.begin(), vp.end(), [](double x, double y) { return y <= x; }) == vp.end()); /* rising */
    if (vp.size() < 2 || af.empty() || pcm.empty()) return g;
    g.v0 = vp.front();
    for (std::size_t i = 1; i < vp.size(); ++i)
        if (vp[i] - vp[i - 1] > g.gap_to - g.gap_from) {
            g.gap_from = vp[i - 1];
            g.gap_to = vp[i];
        }
    const double vgap = g.gap_to - g.gap_from;
    /* the sound's silent run around the gap */
    auto idx = [&](double t) { return static_cast<long>((t - af.front()) * 16000); };
    const long mid = idx((g.gap_from + g.gap_to) / 2);
    long a = mid, b = mid;
    auto quiet = [&](long i) { return i >= 0 && i < static_cast<long>(pcm.size()) && std::abs(static_cast<int>(pcm[static_cast<std::size_t>(i)])) < 200; };
    /* the tone crosses zero: a sample is "in the silence" while the 4 ms around it are all quiet */
    auto run_quiet = [&](long i) {
        for (long k = i - 32; k <= i + 32; ++k)
            if (!quiet(k)) return false;
        return true;
    };
    const bool silent_mid = run_quiet(mid);
    while (a > 0 && run_quiet(a - 1)) --a;
    while (b + 1 < static_cast<long>(pcm.size()) && run_quiet(b + 1)) ++b;
    const double agap = silent_mid ? static_cast<double>(b - a + 64) / 16000.0 : 0;
    std::fprintf(stderr, "nethold gap: video %.3f s (%.3f to %.3f), silence %.3f s\n", vgap, g.gap_from, g.gap_to, agap);
    CHECK(vgap > 1.5 && vgap < 6.0); /* the 2 s drop and the reconnect */
    CHECK(silent_mid);
    CHECK(std::fabs(agap - vgap) < 0.25); /* the silence fills the gap, its right length */
    /* the claps: the white frames (the fake's marker in the copied JPEGs) against the sound's bursts */
    const std::string jpegs = run_cmd("ffmpeg -v error -i '" + f + "' -map 0:v -c copy -f mjpeg -");
    /* the fake's frames fall on its own grid (1000000 / fps us from the stream's start): the white frame is the first at or
     * after the clap, `late` after the sound's burst (66.6 ms at most at 15 fps); VHS must keep exactly that */
    std::vector<std::pair<double, double>> claps; /* the frame's file time, its lateness */
    std::size_t at = 0, frame = 0;
    const std::uint64_t period = 1000000 / 15, clap_us = 2000000;
    while ((at = jpegs.find("VHSNET n=", at)) != std::string::npos) {
        const std::size_t e = jpegs.find('\0', at);
        const std::string mk = jpegs.substr(at, std::min<std::size_t>(64, (e == std::string::npos ? jpegs.size() : e) - at));
        unsigned long long n = 0, t = 0;
        int c = 0;
        if (std::sscanf(mk.c_str(), "VHSNET n=%llu t=%llu clap=%d", &n, &t, &c) == 3 && c && frame < vp.size())
            claps.emplace_back(vp[frame], static_cast<double>((n * period) % clap_us) / 1e6);
        ++frame;
        at += 9;
    }
    CHECK_EQ(frame, vp.size()); /* one marker a frame: the packets in order */
    int matched = 0, after = 0;
    double worst = 0;
    for (const auto &cl : claps) {
        const double vt = cl.first, late = cl.second;
        const long from = idx(vt - 0.3);
        long hit = -1;
        for (long i = std::max(0L, from); i < static_cast<long>(pcm.size()) && i < from + 16000 * 6 / 10; ++i)
            if (std::abs(static_cast<int>(pcm[static_cast<std::size_t>(i)])) > 15000) {
                hit = i;
                break;
            }
        if (hit < 0) continue;
        const double off = af.front() + static_cast<double>(hit) / 16000.0 - vt + late; /* 0: in sync */
        worst = std::max(worst, std::fabs(off));
        ++matched;
        after += vt > g.gap_to ? 1 : 0;
        std::fprintf(stderr, "nethold clap at %.3f s%s (the frame %.1f ms after it): out of sync %+.1f ms\n", vt,
                     vt > g.gap_to ? " (after the gap)" : "", late * 1000, off * 1000);
    }
    CHECK(matched >= 3);
    CHECK(after >= 1);
    CHECK(worst < 0.064); /* within an AAC frame (1024 samples at 16 kHz) */
    return g;
}

SourceFacts facts_of(const AvLibs &av, const std::string &path)
{
    SourceFacts f;
    f.name = path.substr(path.find_last_of('/') + 1);
    f.kind = SourceKind::MjpegMkv;
    f.codec = "MJPEG";
    f.ext = "mkv";
    std::string why;
    CHECK(probe_join_facts(av, path, f, &why));
    f.kind = SourceKind::MjpegMkv;
    const SceneMeta m = probe_movie(av, path);
    f.w = m.w;
    f.h = m.h;
    f.duration_ms = m.duration_ms;
    StatInfo st;
    posix_file_ops().stat(path, st);
    f.size = st.size;
    return f;
}

void edit_and_merge(const AvLibs &av, const std::string &a, const GapFacts &g, const std::string &b)
{
    /* Edit: one piece across the gap, a second on each side */
    const SourceFacts fa = facts_of(av, a);
    CutRequest cq;
    cq.src_path = a;
    cq.facts = fa;
    StatInfo st;
    posix_file_ops().stat(a, st);
    cq.src_mtime = st.mtime;
    Piece p;
    p.start_ms = static_cast<std::int64_t>((g.gap_from - g.v0 - 1.0) * 1000);
    p.end_ms = static_cast<std::int64_t>((g.gap_to - g.v0 + 1.0) * 1000);
    cq.pieces = {p};
    cq.names = {"scene_090_20261216-120000-cut1.mkv"};
    cq.floor_bytes = 0;
    const CutResult cr = run_cut(CutEnv{&av, nullptr, nullptr, nullptr}, cq);
    CHECK(cr.ok);
    if (!cr.ok) std::fprintf(stderr, "nethold cut: %s %s\n", cr.text.c_str(), cr.detail.c_str());
    if (cr.ok && cr.pieces.size() == 1u) {
        const CutPiece &c = cr.pieces[0];
        std::fprintf(stderr, "nethold cut across the gap: %lld ms, %d frames, sound %lld..%lld ms\n", static_cast<long long>(c.duration_ms),
                     c.frames, static_cast<long long>(c.sound_head_ms), static_cast<long long>(c.sound_end_ms));
        CHECK(c.has_sound);
        CHECK(std::llabs(c.duration_ms - p.length_ms()) < 250);
        CHECK(std::llabs(c.sound_end_ms - c.duration_ms) < 250); /* the gap's silence is in the piece */
        CHECK(plays(c.temp_path));
        posix_file_ops().unlink(c.temp_path);
    }
    /* Merge: the two network scenes */
    const SourceFacts fb = facts_of(av, b);
    CHECK(join_reason(fa, fb).ok());
    JoinRequest jq;
    JoinSource sa, sb;
    sa.path = a;
    sa.facts = fa;
    sa.mtime = st.mtime;
    StatInfo stb;
    posix_file_ops().stat(b, stb);
    sb.path = b;
    sb.facts = fb;
    sb.mtime = stb.mtime;
    jq.scenes = {sa, sb};
    jq.name = "scene_091_20261216-120100.mkv";
    jq.floor_bytes = 0;
    const JoinResult jr = run_join(JoinEnv{&av, nullptr, nullptr, nullptr}, jq);
    CHECK(jr.ok);
    if (!jr.ok) std::fprintf(stderr, "nethold merge: %s %s\n", jr.text.c_str(), jr.detail.c_str());
    if (jr.ok && jr.parts.size() == 1u) {
        const JoinPart &jp = jr.parts[0];
        std::fprintf(stderr, "nethold merge: %d frames, %lld ms, sound to %lld ms, %d silent packets\n", jp.frames,
                     static_cast<long long>(jp.duration_ms), static_cast<long long>(jp.sound_end_ms), jp.silent_packets);
        CHECK(jp.has_sound);
        CHECK(std::llabs(jp.duration_ms - (fa.duration_ms + fb.duration_ms)) < 600);
        CHECK(plays(jp.temp_path));
        const std::vector<double> mp =
            numbers(run_cmd("ffprobe -v error -select_streams v -show_entries packet=pts_time -of csv=p=0 '" + jp.temp_path + "'"));
        CHECK(mp.size() == static_cast<std::size_t>(jp.frames));
        CHECK(std::adjacent_find(mp.begin(), mp.end(), [](double x, double y) { return y <= x; }) == mp.end());
        for (const JoinPart &x : jr.parts) posix_file_ops().unlink(x.temp_path);
    }
}

void controller()
{
    if (!TurboJpeg::get().can_encode()) {
        SKIP("nethold controller: no libturbojpeg.so.0 (the fake camera's pictures)");
        return;
    }
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av) {
        SKIP(("nethold controller: no FFmpeg libraries (" + why + ")").c_str());
        return;
    }
    const bool probe_ok = have_tool("ffprobe") && have_tool("ffmpeg");
    if (!probe_ok) std::fprintf(stderr, "nethold: ffprobe / ffmpeg MISSING: the file checks are NOT run\n");
    const std::string dir = make_temp_dir("nethold");
    FakeNetcamOptions fo = fake_opts();
    fo.fps_cap = 15;          /* 7.6: no size at 30 fps */
    fo.clap_every_ms = 2000;
    FakeNetcam f(fo);
    CHECK(f.start());
    CHECK(write_file(dir + "/settings.json",
                     "{\"camera_id\":\"net:a1b2c3\",\"camera_name\":\"Garden cam\",\"format\":\"mjpeg:640x480\",\"format_hint\":\"done\"}"));
    {
        NetCamStore s(posix_file_ops());
        s.load(dir + "/network-cameras.json");
        CHECK_EQ(s.put(saved_of(f)), 0);
    }
    std::string scene_a, scene_b;
    GapFacts gap;
    {
        Controller ctl(ctl_config(dir));
        ctl.start();
        Driver d{ctl, Snapshot(), {}, false, 0};
        CHECK(d.until(8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.camera_key == "net:a1b2c3"; }));
        const std::string path = "net:127.0.0.1:" + std::to_string(f.port());
        NetCamera *cam = ctl.net_router().camera(path);
        CHECK(cam != nullptr);
        if (!cam) {
            ctl.stop();
            f.stop();
            rm_tree(dir);
            return;
        }
        CHECK_EQ(cam->hold_ms(), 3000);
        /* the chooser: the camera's microphone first, the Default */
        CHECK(d.until(3000, [&](const Snapshot &) { return cam->status().info.audio; }));
        std::vector<SoundChoice> rows;
        const bool row_ok = d.until(3000, [&](const Snapshot &) {
            rows = ctl.sound_choices();
            return !rows.empty() && rows[0].label == "Garden cam microphone" && rows[0].trail == "16 kHz - Wi-Fi" && rows[0].chosen;
        });
        CHECK(row_ok);
        if (!row_ok)
            for (const SoundChoice &r : rows)
                std::fprintf(stderr, "nethold chooser: %s | %s | %s%s (camera %s, %s)\n", r.id.c_str(), r.label.c_str(), r.trail.c_str(),
                             r.chosen ? " chosen" : "", d.s.camera_key.c_str(), state_name(d.s.state));
        d.run(1000);

        /* ---- scene A: a replayed stall, then a 2 s drop ---- */
        ctl.record(mono_ms());
        CHECK(d.until(6000, [](const Snapshot &x) { return x.recording && x.rec_started; }));
        CHECK(d.s.rec_net && d.s.rec_audio && d.s.rec_net_name == "Garden cam" && d.s.rec_net_hold_s == 10);
        CHECK_EQ(cam->hold_ms(), 10000);
        CHECK(d.s.rec_mode.fps == 15 && d.s.rec_mode.w == 640); /* 7.6: the 15 fps camera records at 15 */
        d.run(3000);
        const std::uint64_t holds0 = cam->status().holds, rc0 = cam->status().reconnects;
        f.stall(2000, true); /* under stall_ms: the backlog comes in a burst, no reconnect */
        d.run(4000);
        CHECK_EQ(cam->status().holds, holds0);
        CHECK_EQ(cam->status().reconnects, rc0);
        CHECK(!d.away_seen && ctl.recording());
        f.drop(2000);
        CHECK(d.until(3000, [](const Snapshot &x) { return x.rec_net_away; }));
        CHECK(d.until(9000, [&](const Snapshot &) { return d.toast(kNoticeIdNetBack) != nullptr; }));
        CHECK(ctl.recording() && d.s.recording && !d.s.rec_net_away);
        const Notice *back = d.toast(kNoticeIdNetBack);
        CHECK(back && back->text == "Garden cam is back." && back->name == "Garden cam");
        CHECK(d.away_ms > 0);
        d.run(5000);
        ctl.record(mono_ms());
        CHECK(d.until(8000, [&](const Snapshot &x) { return !ctl.recording() && !x.recording; }));
        scene_a = scene_path(dir, d.s.last_scene);
        CHECK_EQ(cam->hold_ms(), 3000); /* given back */
        CHECK(d.toast(kNoticeIdNetRestart) == nullptr && d.toast(kNoticeIdNetAway) == nullptr);
        if (probe_ok) gap = check_gap_scene(scene_a);
        CHECK(d.until(8000, [](const Snapshot &x) { return x.state == CamState::Streaming; }));

        /* ---- scene B: the camera restarts: the scene ends at once, saved ---- */
        d.toasts.clear();
        d.run(1500);
        ctl.record(mono_ms());
        CHECK(d.until(6000, [](const Snapshot &x) { return x.recording && x.rec_started; }));
        d.run(4000);
        const std::int64_t t_restart = mono_ms();
        f.restart(500, true);
        CHECK(d.until(5000, [&](const Snapshot &x) { return !ctl.recording() && !x.recording; }));
        std::fprintf(stderr, "nethold restart: the scene ended %lld ms after END reboot\n", static_cast<long long>(mono_ms() - t_restart));
        CHECK(mono_ms() - t_restart < 3000);
        CHECK(d.until(2000, [&](const Snapshot &) { return d.toast(kNoticeIdNetRestart) != nullptr; }));
        const Notice *rs = d.toast(kNoticeIdNetRestart);
        CHECK(rs && rs->text == "Garden cam restarted. The scene is saved.");
        scene_b = scene_path(dir, d.s.last_scene);
        if (probe_ok) {
            CHECK(plays(scene_b));
            const double dur = duration_of(scene_b);
            CHECK(dur > 3.0 && dur < 6.0);
            CHECK_EQ(probe_field(scene_b, "a:0", "codec_name"), std::string("aac"));
        }
        CHECK(back_to_net(d));

        /* ---- scene C: away past the 10 s hold: the scene ends, saved ---- */
        d.toasts.clear();
        d.away_seen = false;
        d.run(1500);
        ctl.record(mono_ms());
        CHECK(d.until(6000, [](const Snapshot &x) { return x.recording && x.rec_started; }));
        d.run(2000);
        const std::int64_t t_drop = mono_ms();
        f.drop(13000);
        CHECK(d.until(3000, [](const Snapshot &x) { return x.rec_net_away; }));
        d.until(8000, [](const Snapshot &) { return false; });
        CHECK(ctl.recording()); /* 8 s away: still recording */
        CHECK(d.until(5000, [&](const Snapshot &x) { return !ctl.recording() && !x.recording; }));
        const std::int64_t away = mono_ms() - t_drop;
        std::fprintf(stderr, "nethold away: the scene ended %lld ms after the drop\n", static_cast<long long>(away));
        CHECK(away >= 9500 && away < 12500);
        CHECK(d.until(2000, [&](const Snapshot &) { return d.toast(kNoticeIdNetAway) != nullptr; }));
        const Notice *aw = d.toast(kNoticeIdNetAway);
        CHECK(aw && aw->text == "Garden cam was away for 10 seconds. The scene is saved.");
        CHECK(d.toast(kNoticeIdNetBack) == nullptr);
        const std::string scene_c = scene_path(dir, d.s.last_scene);
        if (probe_ok) CHECK(plays(scene_c));
        CHECK_EQ(cam->hold_ms(), 3000);
        CHECK(back_to_net(d));

        /* ---- the Microphone page: the camera released, its sound on a connection of its own ---- */
        ctl.stop();
        CHECK(wait_for(3000, [&] { return !f.streaming(); }));
        ctl.mic_open();
        CHECK(ctl.mic_is_open());
        CHECK(wait_for(6000, [&] {
            const MicView v = ctl.mic_view();
            return v.open && v.network && !v.waiting && v.meter.frames > 16000;
        }));
        const MicView v = ctl.mic_view();
        CHECK(!v.problem && !v.bt && v.input == "Garden cam microphone");
        CHECK(f.last_path().find("video=0") != std::string::npos);
        ctl.mic_close();
        ctl.start();
        CHECK(d.until(8000, [](const Snapshot &x) { return x.state == CamState::Streaming; }));
        ctl.stop();
    }
    if (probe_ok && !scene_a.empty() && !scene_b.empty() && gap.gap_to > 0) edit_and_merge(*av, scene_a, gap, scene_b);
    f.stop();
    rm_tree(dir);
}

/* ---- 0.9.0 (the board test): a network camera's sizes on the Format page, each recorded at its own size --------------- */

std::vector<FormatRow>::const_iterator find_row(const std::vector<FormatRow> &rows, const std::string &id)
{
    return std::find_if(rows.begin(), rows.end(), [&](const FormatRow &r) { return r.fmt.id() == id; });
}

/* The fake camera's /info (HD 17.4 fps, XGA 27.8, UXGA 12, FHD 8) at the firmware's cap of 20, as NetCamera lists it */
std::vector<CamMode> listed_at_20()
{
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    o.fps_cap = 20;
    FakeNetcam f(o);
    CHECK(f.start());
    NetRouter router;
    NetCamera *cam = router.add(cfg_for(f));
    std::unique_ptr<CameraFinder> finder = make_net_finder(*cam);
    CaptureConfig c;
    c.api = &router;
    c.finder = finder.get();
    c.poll_ms = 50;
    c.retry_ms = 100;
    parse_mode("MJPG:640x480:20", c.want);
    LatestMailbox<Frame> box;
    Capture cap(c, box);
    cap.start();
    CHECK(wait_for(5000, [&] { return cap.status().state == CamState::Streaming; }));
    const std::vector<CamMode> listed = cap.status().listed;
    cap.stop();
    f.stop();
    return listed;
}

void net_formats()
{
    const std::vector<CamMode> listed = listed_at_20();
    const CamMode *hd = nullptr;
    for (const CamMode &m : listed)
        if (m.fourcc == kMJPG && m.w == 1280 && m.h == 720) hd = &m;
    CHECK(hd && hd->fps.front() == 17); /* 17.4 fps: 17 */
    /* before: only the sizes at the camera's top rate (20): no 720p */
    CHECK(mjpeg30_sizes(listed) == (std::vector<Size>{{1024, 768}, {800, 600}, {640, 480}, {320, 240}}));
    /* now: every size from 640x480 to 1080p */
    CHECK(net_video_sizes(listed) ==
          (std::vector<Size>{{1920, 1080}, {1600, 1200}, {1280, 1024}, {1280, 720}, {1024, 768}, {800, 600}, {640, 480}}));
    CameraSizes cam;
    cam.known = true;
    cam.net = true;
    cam.mjpeg = net_video_sizes(listed);
    /* a Pi 4 with the hardware encoder: H.264 720p (the Default) and 1080p, and MJPEG at every size the camera has */
    const BoardProfile pi4{BoardClass::Pi4, true};
    const std::vector<FormatRow> rows = format_rows(pi4, cam, nullptr);
    for (const char *id : {"h264:1280x720", "h264:1920x1080", "mjpeg:640x480", "mjpeg:800x600", "mjpeg:1024x768", "mjpeg:1280x720",
                           "mjpeg:1280x1024", "mjpeg:1600x1200", "mjpeg:1920x1080"}) {
        const auto r = find_row(rows, id);
        CHECK(r != rows.end() && r->selectable);
        if (r == rows.end()) std::fprintf(stderr, "nethold formats: %s missing\n", id);
    }
    CHECK(find_row(rows, "mjpeg:320x240") == rows.end() && find_row(rows, "mjpeg:2048x1536") == rows.end());
    CHECK(rows.front().fmt.id() == "h264:1280x720" && rows.front().is_default);
    CHECK_EQ(find_row(rows, "mjpeg:1024x768")->detail, std::string("Up to 10.2 GB per hour"));
    CHECK_EQ(effective_format("h264:1280x720", rows, pi4).id(), std::string("h264:1280x720"));
    CHECK_EQ(effective_format("mjpeg:1280x720", rows, pi4).id(), std::string("mjpeg:1280x720"));
    /* a chosen row records exactly its size, at the rate the camera lists for it */
    struct Want {
        const char *id;
        EncKind enc;
        int w, h, fps;
    } wants[] = {{"h264:1280x720", EncKind::Hardware, 1280, 720, 17}, {"mjpeg:1280x720", EncKind::Copy, 1280, 720, 17},
                 {"mjpeg:1024x768", EncKind::Copy, 1024, 768, 20},    {"mjpeg:640x480", EncKind::Copy, 640, 480, 20},
                 {"h264:1920x1080", EncKind::Hardware, 1920, 1080, 8},  {"mjpeg:1600x1200", EncKind::Copy, 1600, 1200, 12}};
    for (const Want &w : wants) {
        RecFormat f;
        CHECK(parse_format_id(w.id, f));
        const ModeReq m = format_mode(f, w.enc, listed, true);
        CHECK(m.valid() && m.fourcc == kMJPG && m.w == w.w && m.h == w.h && m.fps == w.fps);
        if (!(m.w == w.w && m.h == w.h && m.fps == w.fps))
            std::fprintf(stderr, "nethold formats: %s streams %dx%d at %d\n", w.id, m.w, m.h, m.fps);
    }
    /* a USB camera's rule is as before: the 30 fps sizes, and the same list without the flag remaps 720p onto 1024x768 */
    RecFormat hd720;
    CHECK(parse_format_id("mjpeg:1280x720", hd720));
    const ModeReq old = format_mode(hd720, EncKind::Copy, listed);
    CHECK(old.w == 1024 && old.h == 768 && old.fps == 20);
    CameraSizes usb = cam;
    usb.net = false;
    usb.mjpeg = mjpeg30_sizes(listed);
    for (const FormatRow &r : format_rows(pi4, usb, nullptr)) CHECK(r.fmt.size != (Size{1280, 720}));
}

/* the Controller: the stored H.264 720p is in force on a network camera (it was replaced by MJPEG 720p from 1024x768 on the
 * board), streams 1280x720 at 17 and records it; MJPEG 1024x768 records 1024x768 */
void net_format_controller()
{
    if (!TurboJpeg::get().can_encode()) {
        SKIP("nethold formats: no libturbojpeg.so.0 (the fake camera's pictures)");
        return;
    }
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av) {
        SKIP(("nethold formats: no FFmpeg libraries (" + why + ")").c_str());
        return;
    }
    const bool probe_ok = have_tool("ffprobe");
    const std::string dir = make_temp_dir("netfmt");
    FakeNetcamOptions fo = fake_opts();
    fo.fps_cap = 20;
    FakeNetcam f(fo);
    CHECK(f.start());
    CHECK(write_file(dir + "/settings.json",
                     "{\"camera_id\":\"net:a1b2c3\",\"camera_name\":\"Garden cam\",\"format\":\"h264:1280x720\",\"format_hint\":\"done\"}"));
    {
        NetCamStore s(posix_file_ops());
        s.load(dir + "/network-cameras.json");
        CHECK_EQ(s.put(saved_of(f)), 0);
    }
    {
        ControllerConfig cc = ctl_config(dir);
        cc.soc_override = "pi4"; /* no hardware encoder here: H.264 720p through x264, as the table says for a Pi 4 without it */
        Controller ctl(cc);
        ctl.start();
        Driver d{ctl, Snapshot(), {}, false, 0};
        /* (the preview streams the Photo size, Instant here: the recording switches to the Format's mode) */
        CHECK(d.until(8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.camera_key == "net:a1b2c3"; }));
        CHECK_EQ(ctl.format_in_force().id(), std::string("h264:1280x720"));
        const Controller::FormatPlan fp = ctl.format_plan();
        CHECK(fp.mode.w == 1280 && fp.mode.h == 720 && fp.mode.fps == 17 && fp.note.empty());
        const std::vector<FormatRow> rows = ctl.format_rows();
        for (const char *id : {"h264:1280x720", "mjpeg:640x480", "mjpeg:1024x768", "mjpeg:1280x720"})
            CHECK(find_row(rows, id) != rows.end());
        auto record = [&](int w, int h, const char *codec) {
            d.run(1000);
            ctl.record(mono_ms());
            CHECK(d.until(6000, [](const Snapshot &x) { return x.recording && x.rec_started; }));
            CHECK(d.s.rec_mode.w == w && d.s.rec_mode.h == h);
            if (d.s.rec_mode.w != w) std::fprintf(stderr, "nethold formats: REC from %dx%d\n", d.s.rec_mode.w, d.s.rec_mode.h);
            d.run(3000);
            ctl.record(mono_ms());
            CHECK(d.until(8000, [&](const Snapshot &x) { return !ctl.recording() && !x.recording; }));
            const std::string file = scene_path(dir, d.s.last_scene);
            if (!probe_ok) return;
            CHECK_EQ(probe_field(file, "v:0", "codec_name"), std::string(codec));
            CHECK_EQ(probe_field(file, "v:0", "width"), std::to_string(w));
            CHECK_EQ(probe_field(file, "v:0", "height"), std::to_string(h));
        };
        record(1280, 720, "h264");
        /* a row chosen on the Format page (Settings has the camera released; it opens again when Settings closes) */
        auto choose = [&](const char *id, int w, int h, int fps) {
            ctl.stop();
            CHECK(ctl.set_format(id));
            ctl.start();
            const bool ok = d.until(8000, [&](const Snapshot &x) {
                const ModeReq m = ctl.format_plan().mode;
                return x.state == CamState::Streaming && x.camera_key == "net:a1b2c3" && m.w == w && m.h == h && m.fps == fps;
            });
            CHECK(ok);
            if (!ok) {
                const ModeReq m = ctl.format_plan().mode;
                std::fprintf(stderr, "nethold formats: %s plans %dx%d at %d\n", id, m.w, m.h, m.fps);
            }
        };
        choose("mjpeg:1024x768", 1024, 768, 20);
        record(1024, 768, "mjpeg");
        choose("mjpeg:640x480", 640, 480, 20);
        choose("mjpeg:1280x720", 1280, 720, 17);
        record(1280, 720, "mjpeg");
        ctl.stop();
    }
    f.stop();
    rm_tree(dir);
}

/* ---- 0.9.0 (the board test, phase C): a 17.4 fps camera's scenes, cut and merged; the REC timer and the time left through
 * a hold ------------------------------------------------------------------------------------------------------------- */

void rate_cut_merge_timer()
{
    if (!TurboJpeg::get().can_encode()) {
        SKIP("nethold rate: no libturbojpeg.so.0 (the fake camera's pictures)");
        return;
    }
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av) {
        SKIP(("nethold rate: no FFmpeg libraries (" + why + ")").c_str());
        return;
    }
    const bool probe_ok = have_tool("ffprobe") && have_tool("ffmpeg");
    const std::string dir = make_temp_dir("netrate");
    FakeNetcamOptions fo = fake_opts();
    fo.fps_cap = 20;
    fo.frame_period_us = 57416; /* the OV3660's HD: 209/12 = 17.4 fps */
    FakeNetcam f(fo);
    CHECK(f.start());
    CHECK(write_file(dir + "/settings.json",
                     "{\"camera_id\":\"net:a1b2c3\",\"camera_name\":\"Garden cam\",\"format\":\"mjpeg:640x480\",\"format_hint\":\"done\"}"));
    {
        NetCamStore s(posix_file_ops());
        s.load(dir + "/network-cameras.json");
        CHECK_EQ(s.put(saved_of(f)), 0);
    }
    std::string scene_a, scene_b;
    {
        Controller ctl(ctl_config(dir));
        ctl.start();
        Driver d{ctl, Snapshot(), {}, false, 0};
        CHECK(d.until(8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.camera_key == "net:a1b2c3"; }));
        d.run(1000);

        /* scene A: every third frame skipped in its first seconds (the board's recording), then none; a 4 s drop */
        f.skip_frames(3);
        ctl.record(mono_ms());
        CHECK(d.until(6000, [](const Snapshot &x) { return x.recording && x.rec_started; }));
        d.run(2500);
        f.skip_frames(0);
        d.run(3500);
        const std::int64_t left_before = d.s.rec_left_s;
        std::int64_t last = d.s.rec_ms, max_jump = 0, left_max = left_before;
        std::int64_t away_t0 = 0, away_t1 = 0, away_rec0 = -1, away_rec1 = -1;
        int backwards = 0;
        f.drop(4000);
        const bool back = d.until(15000, [&](const Snapshot &x) {
            if (x.recording) {
                if (x.rec_ms < last) ++backwards;
                max_jump = std::max(max_jump, x.rec_ms - last);
                last = std::max(last, x.rec_ms);
                if (x.rec_left_s > 0) left_max = std::max(left_max, x.rec_left_s);
                if (x.rec_net_away) {
                    if (away_rec0 < 0) {
                        away_t0 = mono_ms();
                        away_rec0 = x.rec_ms;
                    }
                    away_t1 = mono_ms();
                    away_rec1 = x.rec_ms;
                }
            }
            return d.toast(kNoticeIdNetBack) != nullptr;
        });
        CHECK(back);
        d.run(3000); /* the rate's window has the hold in it */
        if (d.s.rec_left_s > 0) left_max = std::max(left_max, d.s.rec_left_s);
        std::fprintf(stderr, "nethold timer: away %lld ms, the timer moved %lld ms meanwhile; largest step %lld ms, %d back; time left %lld s "
                             "before, at most %lld s after\n",
                     static_cast<long long>(away_t1 - away_t0), static_cast<long long>(away_rec1 - away_rec0), static_cast<long long>(max_jump),
                     backwards, static_cast<long long>(left_before), static_cast<long long>(left_max));
        CHECK(away_rec0 >= 0);
        CHECK_EQ(backwards, 0);
        CHECK(max_jump < 1000);                                         /* 0.9.0 beta: stood still, then jumped the gap */
        CHECK(away_rec1 - away_rec0 >= (away_t1 - away_t0) - 400);      /* the timer runs while the camera is away */
        CHECK(left_before > 0 && left_max < left_before + left_before / 4); /* 0.9.0 beta: about twice as much */
        ctl.record(mono_ms());
        CHECK(d.until(8000, [&](const Snapshot &x) { return !ctl.recording() && !x.recording; }));
        scene_a = scene_path(dir, d.s.last_scene);
        CHECK(d.until(8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.camera_key == "net:a1b2c3"; }));

        /* scene B: a sibling with no frame skipped */
        d.run(1500);
        ctl.record(mono_ms());
        CHECK(d.until(6000, [](const Snapshot &x) { return x.recording && x.rec_started; }));
        d.run(5000);
        ctl.record(mono_ms());
        CHECK(d.until(8000, [&](const Snapshot &x) { return !ctl.recording() && !x.recording; }));
        scene_b = scene_path(dir, d.s.last_scene);
        ctl.stop();
    }
    if (probe_ok && !scene_a.empty() && !scene_b.empty()) {
        CHECK(plays(scene_a));
        CHECK(plays(scene_b));
        /* the rates Merge reads: 17 for both (the median rule: 12 for A, 18 for B) */
        const SourceFacts fa = facts_of(*av, scene_a), fb = facts_of(*av, scene_b);
        std::fprintf(stderr, "nethold rate: A %d fps, B %d fps\n", fa.fps, fb.fps);
        CHECK_EQ(fa.fps, 17);
        CHECK_EQ(fb.fps, 17);
        CHECK(join_reason(fa, fb).ok());
        /* the playback's rate: 17.4 (it said 30) */
        VideoDecoder vd;
        CHECK(vd.open(*av, scene_a, 160, 120, PixFmt::RGB565, &why) && vd.measure_rate(scene_a));
        CHECK(std::fabs(vd.frame_ms() - 57.4) < 0.4);
        vd.close();
        /* Edit: A from 4 s on (past its skipped frames), as on the board */
        CutRequest cq;
        cq.src_path = scene_a;
        cq.facts = fa;
        cq.facts.period_ms = 57;
        StatInfo st;
        posix_file_ops().stat(scene_a, st);
        cq.src_mtime = st.mtime;
        Piece p;
        p.start_ms = 4000;
        p.end_ms = fa.duration_ms;
        cq.pieces = {p};
        cq.names = {"scene_095_20261216-120000-cut1.mkv"};
        cq.floor_bytes = 0;
        const CutResult cr = run_cut(CutEnv{av, nullptr, nullptr, nullptr}, cq);
        CHECK(cr.ok && cr.pieces.size() == 1u);
        if (!cr.ok) std::fprintf(stderr, "nethold rate cut: %s %s\n", cr.text.c_str(), cr.detail.c_str());
        if (cr.ok && cr.pieces.size() == 1u) {
            const std::string cut = cr.pieces[0].temp_path;
            CHECK(plays(cut));
            const SourceFacts fc = facts_of(*av, cut);
            std::fprintf(stderr, "nethold rate: the cut %d fps\n", fc.fps);
            CHECK_EQ(fc.fps, 17);
            /* Merge: the cut with its sibling, and with its source */
            CHECK(join_reason(fc, fb).ok());
            CHECK(join_reason(fb, fc).ok());
            CHECK(join_reason(fa, fc).ok());
            JoinRequest jq;
            JoinSource sc, sb;
            sc.path = cut;
            sc.facts = fc;
            StatInfo stc, stb;
            posix_file_ops().stat(cut, stc);
            sc.mtime = stc.mtime;
            posix_file_ops().stat(scene_b, stb);
            sb.path = scene_b;
            sb.facts = fb;
            sb.mtime = stb.mtime;
            jq.scenes = {sc, sb};
            jq.name = "scene_096_20261216-120100.mkv";
            jq.floor_bytes = 0;
            const JoinResult jr = run_join(JoinEnv{av, nullptr, nullptr, nullptr}, jq);
            CHECK(jr.ok);
            if (!jr.ok) std::fprintf(stderr, "nethold rate merge: %s %s\n", jr.text.c_str(), jr.detail.c_str());
            if (jr.ok && jr.parts.size() == 1u) {
                CHECK(plays(jr.parts[0].temp_path));
                CHECK(std::llabs(jr.parts[0].duration_ms - (fc.duration_ms + fb.duration_ms)) < 600);
            }
            for (const JoinPart &x : jr.parts) posix_file_ops().unlink(x.temp_path);
            posix_file_ops().unlink(cut);
            /* a really different rate is still refused: B at 15 fps */
            SourceFacts f15 = fb;
            f15.fps = 15;
            const JoinCheck jc = join_reason(fc, f15);
            CHECK(jc.reason == JoinReason::FrameRate && jc.text == "Different frame rate: 15 fps");
        }
    }
    f.stop();
    rm_tree(dir);
}

} // namespace

void test_nethold()
{
    StderrToFile log;
    const bool capturing = log.begin("netholdlog");
    rate_rule();
    warmup_and_lead();
    timelapse_sleep();
    net_formats();
    net_format_controller();
    controller();
    rate_cut_merge_timer();
    const std::string text = capturing ? log.end() : std::string();
    if (capturing) std::fputs(text.c_str(), stderr);
    CHECK(capturing);
    CHECK(text.find(kTok) == std::string::npos);
    CHECK(text.find("b5e19a7d") == std::string::npos);
}
