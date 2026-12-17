/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group netaudio (report 066 task V5): the network camera's sound as a sound input.
 *   - NetAudioCapture on a queue fed by hand: the positions, a hole on the same track (the camera's lost samples, a drop)
 *     and between two tracks (from the deck times) told as silence of the right length, the overruns counted, the clock
 *     pairs, a chunk at another rate dropped, a hole too long left unfilled; through ProcessingSink (mute, soft gain);
 *   - NetMicLink against the fake camera: /av?video=0, the chunks, a stop; a refused token ends it (the capture says
 *     Unplugged); 409 while another stream runs (Busy after the grace), then the sound when it is free;
 *   - the sound plan and the chooser with a network camera ("Garden cam microphone", 16 kHz, the Default);
 *   - the picture times' calibration (video_bias_us) moves every frame's time by that much.
 * stderr is captured: the token must not be in it.
 */
#include "check.hpp"
#include "stderr_capture.hpp"

#include "audio/dsp/processing_sink.hpp"
#include "audio/fake_alsa.hpp"
#include "audio/net_capture.hpp"
#include "audio/sound_input.hpp"
#include "camera/capture.hpp"
#include "live/clock.hpp"
#include "net/fake_netcam.hpp"
#include "net/net_camera.hpp"
#include "net/net_mic.hpp"
#include "net/v4l2_router.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <thread>
#include <vector>

using namespace vhs;
using namespace vhs::net;

namespace {

const char *const kTok = "vhs-netaudio-TOKEN-4c81e0b7";

void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct Collect final : FrameSink {
    std::mutex m;
    std::vector<std::int16_t> s;
    size_t write(const void *frames, size_t n) override
    {
        std::lock_guard<std::mutex> lk(m);
        const auto *p = static_cast<const std::int16_t *>(frames);
        s.insert(s.end(), p, p + n);
        return n;
    }
    std::size_t size()
    {
        std::lock_guard<std::mutex> lk(m);
        return s.size();
    }
};

NetAudioChunk chunk(std::uint64_t track, std::uint64_t track_pos, std::int64_t host_us, std::int16_t value, int n = 512,
                    int rate = 16000)
{
    NetAudioChunk c;
    c.track = track;
    c.track_pos = track_pos;
    c.host_us = host_us;
    c.rate = rate;
    c.samples.assign(static_cast<std::size_t>(n), value);
    return c;
}

/* ---- NetAudioCapture on a queue fed by hand ----------------------------------------------------------------------- */

void capture_unit()
{
    NetAudioQueue q(64);
    Collect out;
    std::mutex m;
    std::vector<std::uint64_t> gaps;
    std::vector<std::pair<std::int64_t, std::uint64_t>> clocks;
    std::uint64_t periods = 0;
    CaptureOptions co;
    co.on_gap = [&](std::uint64_t n) {
        std::lock_guard<std::mutex> lk(m);
        gaps.push_back(n);
    };
    co.on_clock = [&](std::int64_t ns, std::uint64_t pos) {
        std::lock_guard<std::mutex> lk(m);
        clocks.emplace_back(ns, pos);
    };
    co.on_period = [&](const void *, size_t, const AudioFormat &f) {
        std::lock_guard<std::mutex> lk(m);
        periods += f.rate == 16000 && f.channels == 1 ? 1 : 0;
    };
    q.push(chunk(9, 0, 1, 7)); /* before the start: not this input's */
    NetAudioCapture cap(q, out, co, 16000);
    CHECK(cap.format().rate == 16000 && cap.format().channels == 1 && cap.format().bits == 16);
    CHECK(cap.start());
    CHECK(!cap.start());
    CHECK(cap.running());
    const std::int64_t h0 = 1000000;
    q.push(chunk(1, 0, h0, 100));
    q.push(chunk(1, 512, h0 + 32000, 100));
    q.push(chunk(1, 1024 + 800, h0 + 64000 + 50000, 100));       /* 800 lost on the track (50 ms) */
    q.push(chunk(1, 2336, h0 + 200000, 5, 512, 32000));          /* another rate: dropped */
    const std::int64_t end3 = h0 + 64000 + 50000 + 32000;          /* the end of the third chunk on the deck */
    q.push(chunk(2, 0, end3 + 500000, 200));                     /* a new track 0.5 s later: 8000 silent */
    q.push(chunk(2, 512, end3 + 500000 + 3000000, 200));         /* 3 s on: a clock pair (every 2 s) */
    q.push(chunk(3, 0, end3 + 500000 + 3000000 + 40000000, 300)); /* 40 s later: not filled */
    CHECK(wait_for(3000, [&] { return cap.counters().chunks == 7; }));
    CHECK(wait_for(1000, [&] { return out.size() == 6u * 512; }));
    cap.stop();
    CHECK(!cap.running());
    const CaptureStats st = cap.stats();
    const NetCaptureCounters c = cap.counters();
    CHECK_EQ(st.frames_captured, 6ull * 512);
    CHECK_EQ(st.overruns, 2u);
    CHECK_EQ(st.frames_lost_xrun, 8800ull);
    CHECK(st.stop_reason == CaptureError::None);
    CHECK_EQ(c.wrong_rate, 1ull);
    CHECK_EQ(c.tracks, 3ull);
    CHECK_EQ(c.unfilled, 1ull);
    CHECK_EQ(c.gaps, 2ull);
    CHECK_EQ(c.gap_samples, 8800ull);
    std::lock_guard<std::mutex> lk(m);
    CHECK(gaps == (std::vector<std::uint64_t>{800, 8000}));
    CHECK_EQ(periods, 6ull);
    /* the pairs: the first chunk, then 2 s of deck time on (the 0.5 s track switch is not, 3 s on is, 40 s on is) */
    CHECK_EQ(clocks.size(), 3u);
    if (clocks.size() == 3u) {
        CHECK(clocks[0].first == h0 * 1000 && clocks[0].second == 0);
        CHECK(clocks[1].first == (end3 + 3500000) * 1000);
        CHECK_EQ(clocks[1].second, 512ull * 3 + 800 + 8000 + 512);
        CHECK_EQ(clocks[2].second, 512ull * 5 + 8800);
    }
    { /* the samples in order, nothing of the chunk before the start */
        std::lock_guard<std::mutex> lo(out.m);
        CHECK(out.s.size() == 6u * 512 && out.s.front() == 100 && out.s[3 * 512] == 200 && out.s.back() == 300);
    }
}

double rms(const std::vector<std::int16_t> &v, std::size_t from)
{
    double a = 0;
    std::size_t n = 0;
    for (std::size_t i = from; i < v.size(); ++i, ++n) a += static_cast<double>(v[i]) * v[i];
    return n ? std::sqrt(a / static_cast<double>(n)) : 0;
}

/* through the processing chain: the Microphone page's mute and soft gain apply to a network microphone too */
void processing()
{
    auto run = [](double gain_db, bool mute) {
        NetAudioQueue q(64);
        Collect out;
        AudioFormat af;
        af.rate = 16000;
        af.channels = 1;
        ProcessingSink proc(af, &out);
        proc.set_soft_gain_db(gain_db);
        proc.set_mute(mute);
        NetAudioCapture cap(q, proc, CaptureOptions(), 16000);
        cap.start();
        std::uint64_t pos = 0;
        for (int k = 0; k < 40; ++k) {
            NetAudioChunk c = chunk(1, pos, 1000000 + static_cast<std::int64_t>(pos) * 1000000 / 16000, 0);
            for (std::size_t i = 0; i < c.samples.size(); ++i)
                c.samples[i] = static_cast<std::int16_t>(3000 * std::sin(2 * M_PI * 440 * static_cast<double>(pos + i) / 16000));
            pos += c.samples.size();
            q.push(std::move(c));
        }
        wait_for(3000, [&] { return cap.counters().chunks == 40; });
        cap.stop();
        std::lock_guard<std::mutex> lk(out.m);
        return out.s.size() >= 16000 ? rms(out.s, out.s.size() / 2) : -1.0;
    };
    const double plain = run(0, false), gained = run(6, false), muted = run(0, true);
    CHECK(plain > 1800 && plain < 2400); /* 3000 peak: 2121 RMS */
    CHECK(gained / plain > 1.8 && gained / plain < 2.2);
    CHECK(muted >= 0 && muted < 1);
}

/* ---- the Microphone page's own connection ------------------------------------------------------------------------- */

FakeNetcamOptions fake_opts()
{
    FakeNetcamOptions o;
    o.token = kTok;
    o.real_jpeg = false;
    return o;
}

NetMicLinkConfig link_cfg(const FakeNetcam &f, const std::string &token = kTok)
{
    NetMicLinkConfig c;
    c.port = f.port();
    c.token = token;
    c.connect_timeout_ms = 500;
    c.hello_timeout_ms = 1500;
    c.stall_ms = 600;
    c.retry_ms = 150;
    c.busy_grace_ms = 300;
    return c;
}

void link()
{
    FakeNetcam f(fake_opts());
    CHECK(f.start());
    { /* the sound alone, through the capture, then a stop */
        NetMicLink l(link_cfg(f));
        Collect out;
        NetAudioCapture cap(l.queue(), out, CaptureOptions(), 16000, &l);
        CHECK(cap.start());
        CHECK(l.start());
        CHECK(wait_for(4000, [&] { return l.state() == NetMicState::Streaming && out.size() > 8000; }));
        CHECK(f.last_path().find("video=0") != std::string::npos);
        CHECK(f.last_path().find("audio=1") != std::string::npos);
        CHECK_EQ(f.frames_sent(), 0ull);
        CHECK_EQ(l.rate(), 16000);
        CHECK_EQ(l.connections(), 1ull);
        /* a drop: connected again, a new track, the hole from the deck times */
        f.drop(300);
        CHECK(wait_for(5000, [&] { return l.connections() >= 2 && l.state() == NetMicState::Streaming; }));
        const std::size_t n0 = out.size();
        CHECK(wait_for(3000, [&] { return out.size() > n0 + 4000; }));
        CHECK(cap.counters().tracks >= 2);
        CHECK(cap.counters().gap_samples > 16000 * 2 / 10); /* at least the 300 ms the port refused */
        cap.stop();
        l.stop();
        CHECK(wait_for(3000, [&] { return !f.streaming(); }));
        CHECK(l.state() == NetMicState::Stopped);
    }
    { /* a token the camera refuses: the link ends, the input says so as an unplugged card does */
        NetMicLink l(link_cfg(f, "not-the-token"));
        Collect out;
        NetAudioCapture cap(l.queue(), out, CaptureOptions(), 16000, &l);
        cap.start();
        l.start();
        CHECK(wait_for(4000, [&] { return l.refused(); }));
        CHECK(wait_for(2000, [&] { return !cap.running(); }));
        CHECK(cap.stats().stop_reason == CaptureError::Unplugged);
        nap(1100); /* the fake's rate limit after a refusal */
    }
    { /* the camera streams to VHS's capture: 409, Busy after the grace; free again: the sound */
        NetRouter router;
        NetCamConfig cc;
        cc.port = f.port();
        cc.token = kTok;
        cc.expect_id = f.options().id;
        NetCamera *cam = router.add(cc);
        std::unique_ptr<CameraFinder> finder = make_net_finder(*cam);
        CaptureConfig c;
        c.api = &router;
        c.finder = finder.get();
        c.poll_ms = 50;
        c.retry_ms = 100;
        parse_mode("MJPG:320x240:15", c.want);
        LatestMailbox<Frame> box;
        Capture capt(c, box);
        capt.start();
        CHECK(wait_for(4000, [&] { return capt.status().state == CamState::Streaming && capt.frames() > 3; }));
        /* the link's copy of the camera's settings: the address and the token (never printed) */
        NetCamConfig lc = cam->link_config();
        NetMicLinkConfig mc = mic_link_config(lc);
        wipe(lc.token);
        CHECK(mc.port == f.port() && mc.token == kTok);
        mc.retry_ms = 150;
        mc.busy_grace_ms = 300;
        NetMicLink l(mc);
        wipe(mc.token);
        l.start();
        CHECK(wait_for(3000, [&] { return l.state() == NetMicState::Busy; }));
        capt.stop();
        cam->note_own_close();
        CHECK(wait_for(4000, [&] { return l.state() == NetMicState::Streaming && l.chunks() > 10; }));
        l.stop();
        /* the camera's own stream starts again right after the link (a 409 within 2 s is asked again) */
        capt.start();
        CHECK(wait_for(5000, [&] { return capt.status().state == CamState::Streaming && capt.frames() > 3; }));
        capt.stop();
    }
    f.stop();
}

/* ---- the plan and the chooser ------------------------------------------------------------------------------------- */

void plan()
{
    FakeAlsa alsa(fake_mic_options("none,usbaudio,builtin"));
    const MicCard none = camera_mic_by_port(alsa, "1-1.2");
    NetMic nm;
    nm.found = true;
    nm.name = "Garden cam";
    nm.path = "net:192.168.4.1:80";
    nm.rate = 16000;
    CHECK_EQ(net_mic_label(nm), std::string("Garden cam microphone"));
    CHECK_EQ(net_mic_trail(nm), std::string("16 kHz"));
    NetMic r32 = nm;
    r32.rate = 32000;
    CHECK_EQ(net_mic_trail(r32), std::string("32 kHz"));
    std::vector<SoundChoice> rows = sound_choices(alsa, "", none, {}, &nm);
    CHECK_EQ(rows.size(), std::size_t(4));
    CHECK_EQ(rows[0].id, std::string("auto"));
    CHECK_EQ(rows[0].label, std::string("Garden cam microphone"));
    CHECK_EQ(rows[0].trail, std::string("16 kHz - Wi-Fi")); /* 066 V8 */
    CHECK(rows[0].network);
    CHECK(rows[0].is_default && rows[0].chosen);
    CHECK_EQ(rows[1].label, std::string("USB Audio Device"));
    CHECK(!rows[1].is_default && !rows[1].chosen);
    CHECK_EQ(rows[3].label, std::string("No sound"));
    /* 0.9.1: the camera's own network (the routerless board test said "16 kHz - Wi-Fi" there) */
    NetMic ap = nm;
    ap.camera_network = true;
    CHECK_EQ(sound_choices(alsa, "", none, {}, &ap)[0].trail, std::string("16 kHz - camera network"));
    rows = sound_choices(alsa, rows[1].id, none, {}, &nm);
    CHECK(rows[1].chosen && !rows[0].chosen);
    SoundPlan p = plan_sound_input(alsa, "", none, nullptr, &nm);
    CHECK(p.source == SoundSource::Network && p.automatic);
    CHECK_EQ(p.name, std::string("Garden cam microphone"));
    CHECK(p.net.found && p.net.rate == 16000 && p.net.path == "net:192.168.4.1:80");
    CHECK(open_sound(alsa, p).status == OpenStatus::Failed); /* not ALSA */
    p = plan_sound_input(alsa, "Gone card|usb|1234:5678", none, nullptr, &nm);
    CHECK(p.source == SoundSource::Network && !p.note.empty()); /* a stored card that is gone: the Default */
    p = plan_sound_input(alsa, "none", none, nullptr, &nm);
    CHECK(p.chose_none);
    p = plan_sound_input(alsa, rows[1].id, none, nullptr, &nm);
    CHECK(p.source == SoundSource::Card);
    /* a network camera without a microphone: the plan as before */
    NetMic deaf = nm;
    deaf.found = false;
    p = plan_sound_input(alsa, "", none, nullptr, &deaf);
    CHECK(p.source == SoundSource::Card);
    rows = sound_choices(alsa, "", none, {}, &deaf);
    CHECK(rows.size() == 3u && rows[0].label == "USB Audio Device");
}

/* ---- the picture times' calibration ------------------------------------------------------------------------------- */

void video_bias()
{
    FakeNetcam f(fake_opts());
    CHECK(f.start());
    NetRouter router;
    NetCamConfig cc;
    cc.port = f.port();
    cc.token = kTok;
    cc.expect_id = f.options().id;
    CHECK_EQ(cc.video_bias_us, kNetVideoBiasUs);
    CHECK_EQ(kNetVideoBiasUs, 0);
    NetCamera *cam = router.add(cc);
    std::unique_ptr<CameraFinder> finder = make_net_finder(*cam);
    CaptureConfig c;
    c.api = &router;
    c.finder = finder.get();
    c.poll_ms = 50;
    parse_mode("MJPG:320x240:15", c.want);
    LatestMailbox<Frame> box;
    Capture capt(c, box);
    capt.start();
    CHECK(wait_for(4000, [&] { return capt.status().state == CamState::Streaming && capt.frames() > 5; }));
    /* the deck time of a frame minus its camera time: the clock offset, less the bias */
    auto offsets = [&](int n) {
        std::vector<std::int64_t> v;
        wait_for(5000, [&] {
            if (box.wait_take(100)) {
                const Frame &fr = box.front();
                std::uint64_t k = 0, t = 0;
                bool clap = false;
                if (FakeNetcam::frame_marker(std::string(reinterpret_cast<const char *>(fr.data.data()), fr.size), k, t, clap))
                    v.push_back(fr.ts_us - static_cast<std::int64_t>(t));
            }
            return static_cast<int>(v.size()) >= n;
        });
        std::sort(v.begin(), v.end());
        return v.empty() ? std::int64_t(0) : v[v.size() / 2];
    };
    const std::int64_t a = offsets(8);
    cam->set_video_bias_us(200000);
    nap(300);
    const std::int64_t b = offsets(8);
    std::fprintf(stderr, "netaudio bias: %lld us -> %lld us\n", static_cast<long long>(a), static_cast<long long>(b));
    CHECK(std::llabs((a - b) - 200000) < 10000);
    capt.stop();
    f.stop();
}

} // namespace

void test_netaudio()
{
    StderrToFile log;
    const bool capturing = log.begin("netaudiolog");
    capture_unit();
    processing();
    link();
    plan();
    video_bias();
    const std::string text = capturing ? log.end() : std::string();
    if (capturing) std::fputs(text.c_str(), stderr);
    CHECK(capturing);
    CHECK(text.find(kTok) == std::string::npos);
    CHECK(text.find("4c81e0b7") == std::string::npos);
}
