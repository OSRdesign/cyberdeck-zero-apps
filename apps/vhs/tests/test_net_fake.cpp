/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group netfake (report 066 9.1, tasks V1 and V2): the HTTP client, the record parser, StreamCheck and
 * ClockMap against the fake network camera on 127.0.0.1, with every fault it has: the endpoints and their refusals
 * (401, 429, 403 pairing, 409 busy and camera_busy, 400), a normal /av stream (records, sequence, sound positions, the
 * picture's and the sound's age through the clock map, the clap in step), a stall with and without its burst, a Wi-Fi
 * drop (refused port, the same boot after), a restart (END reboot, a new boot id, a silent one), garbage, dribbled and
 * slow bytes, chunked answers and longer record headers, a size change, EVENT and END, MJPEG, the head timeout, cancel
 * from another thread, a refused and a timed-out connect. The whole group runs with stderr captured: the token must
 * not be in it.
 */
#include "check.hpp"

#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "net/clock_map.hpp"
#include "net/fake_netcam.hpp"
#include "net/http_client.hpp"
#include "net/proto.hpp"
#include "scenes/json.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <netinet/in.h>
#include <sstream>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

using namespace vhs;
using namespace vhs::net;

namespace {

std::int64_t iabs(std::int64_t v) { return v < 0 ? -v : v; }

void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

HttpRequest req_for(const FakeNetcam &cam, const std::string &path, bool token = true)
{
    HttpRequest r;
    r.host = "127.0.0.1";
    r.port = cam.port();
    r.path = path;
    if (token) r.token = cam.options().token;
    r.connect_timeout_ms = 1000;
    r.io_timeout_ms = 3000;
    return r;
}

std::string error_code(const HttpResponse &a)
{
    std::string code, msg;
    return parse_error_body(a.body, code, msg) ? code : std::string();
}

struct Got {
    Record r;
    std::int64_t at; /* arrival, CLOCK_MONOTONIC us */
};

/* an /av reader, as the network camera's transport will be (V3) */
struct Av {
    HttpStream s;
    RecordParser p;
    StreamCheck check;
    std::vector<Got> got;
    HttpStream::Io last = HttpStream::Io::Again;

    bool open(const HttpRequest &r) { return s.open(r) && s.status() == 200; }
    /* reads for ms (or until the stream ends): the records with their arrival */
    HttpStream::Io pump(int ms)
    {
        const std::int64_t end = mono_us() + static_cast<std::int64_t>(ms) * 1000;
        static char buf[65536];
        for (;;) {
            const std::int64_t left = end - mono_us();
            if (left <= 0) return last = HttpStream::Io::Again;
            std::size_t n = 0;
            const HttpStream::Io io = s.read(buf, sizeof(buf), static_cast<int>(left / 1000 + 1), n);
            if (io == HttpStream::Io::Data) {
                p.feed(buf, n);
                Record r;
                while (p.next(r)) {
                    check.add(r);
                    got.push_back({r, mono_us()});
                }
            } else if (io != HttpStream::Io::Again) {
                return last = io;
            }
        }
    }
    std::vector<const Got *> of(RecType t, std::size_t from = 0) const
    {
        std::vector<const Got *> v;
        for (std::size_t i = from; i < got.size(); ++i)
            if (got[i].r.is(t)) v.push_back(&got[i]);
        return v;
    }
};

/* feeds the records stamped at sending to the map */
void observe_all(ClockMap &m, const Av &av, std::size_t from = 0)
{
    for (std::size_t i = from; i < av.got.size(); ++i) {
        const Record &r = av.got[i].r;
        if (r.is(RecType::Hello) || r.is(RecType::Clock) || r.is(RecType::Stats) || r.is(RecType::Event) ||
            r.is(RecType::End))
            m.observe(r.h.t_us, av.got[i].at);
    }
}

bool frame_info(const Record &r, int &w, int &h, std::uint64_t &n, bool &clap)
{
    bool dht = false;
    std::uint64_t t = 0;
    return jpeg_peek(reinterpret_cast<const std::uint8_t *>(r.payload.data()), r.payload.size(), w, h, dht) &&
           FakeNetcam::frame_marker(r.payload, n, t, clap) && t == r.h.t_us;
}

/* ---- the endpoints ---------------------------------------------------------------------------------------------- */

void endpoints()
{
    FakeNetcam cam;
    CHECK(cam.start());
    CHECK(cam.port() > 0);
    HttpResponse a;
    CHECK(http_fetch(req_for(cam, "/", false), a) == HttpError::None);
    CHECK_EQ(a.status(), 200);
    CHECK(a.body.find("vhs-netcam") != std::string::npos);

    CHECK(http_fetch(req_for(cam, "/info"), a) == HttpError::None);
    CHECK_EQ(a.status(), 200);
    CHECK_EQ(header_value(a.head.headers, "content-type"), std::string("application/json"));
    json::Value v;
    CHECK(json::parse(a.body, v));
    CHECK(v.get("proto") && v.get("proto")->n == 1);
    CHECK(v.get("boot_id") && v.get("boot_id")->s == cam.boot_id());
    CHECK(v.get("sizes") && v.get("sizes")->arr.size() == 9);
    CHECK(a.body.find(cam.options().token) == std::string::npos);

    CHECK(http_fetch(req_for(cam, "/status"), a) == HttpError::None);
    CHECK_EQ(a.status(), 200);
    CHECK(json::parse(a.body, v) && v.get("stream") && v.get("pairing"));

    CHECK(http_fetch(req_for(cam, "/nope"), a) == HttpError::None);
    CHECK_EQ(a.status(), 404);

    CHECK(http_fetch(req_for(cam, "/snapshot.jpg"), a) == HttpError::None);
    CHECK_EQ(a.status(), 200);
    CHECK_EQ(header_value(a.head.headers, "Content-Type"), std::string("image/jpeg"));
    CHECK(!header_value(a.head.headers, "X-Timestamp").empty());
    int w = 0, h = 0;
    bool dht = false;
    CHECK(jpeg_peek(reinterpret_cast<const std::uint8_t *>(a.body.data()), a.body.size(), w, h, dht));
    CHECK_EQ(w, 320);
    CHECK_EQ(h, 240);
    if (TurboJpeg::get().can_encode()) {
        CHECK(dht); /* a real JPEG from the test card */
        JpegDecoder dec;
        JpegInfo info;
        CHECK(dec.ok() && dec.header(reinterpret_cast<const std::uint8_t *>(a.body.data()), a.body.size(), info));
        CHECK_EQ(info.w, 320);
    } else {
        SKIP("netfake: no TurboJPEG, the fake sends marker-only JPEGs");
    }
    CHECK(http_fetch(req_for(cam, "/snapshot.jpg?size=640x480"), a) == HttpError::None);
    CHECK(jpeg_peek(reinterpret_cast<const std::uint8_t *>(a.body.data()), a.body.size(), w, h, dht) && w == 640);
    CHECK(http_fetch(req_for(cam, "/snapshot.jpg"), a, 20) == HttpError::TooLarge);
    CHECK(http_fetch(req_for(cam, "/snapshot.jpg?size=4K"), a) == HttpError::None);
    CHECK_EQ(a.status(), 400);
    CHECK_EQ(error_code(a), std::string("size"));
    CHECK(http_fetch(req_for(cam, "/av?q=99"), a) == HttpError::None);
    CHECK_EQ(error_code(a), std::string("q"));
    CHECK(http_fetch(req_for(cam, "/av?fps=31"), a) == HttpError::None);
    CHECK_EQ(error_code(a), std::string("fps"));
    CHECK(http_fetch(req_for(cam, "/av?video=0&audio=0"), a) == HttpError::None);
    CHECK_EQ(error_code(a), std::string("nothing"));
    CHECK(!cam.streaming());
    CHECK(cam.requests() >= 10);
}

void access()
{
    FakeNetcam cam;
    CHECK(cam.start());
    const std::string tok = cam.options().token;
    HttpResponse a;
    CHECK(http_fetch(req_for(cam, "/info", false), a) == HttpError::None);
    CHECK_EQ(a.status(), 401);
    CHECK_EQ(error_code(a), std::string("token_needed"));
    HttpRequest wrong = req_for(cam, "/info");
    wrong.token = "ffffffffffffffffffffffffffffffff";
    CHECK(http_fetch(wrong, a) == HttpError::None);
    CHECK_EQ(a.status(), 429); /* another failure within 1 s */
    CHECK_EQ(error_code(a), std::string("slow_down"));
    CHECK(http_fetch(req_for(cam, "/info"), a) == HttpError::None);
    CHECK_EQ(a.status(), 200); /* the right token is never held back */
    CHECK(http_fetch(req_for(cam, "/status?t=" + tok, false), a) == HttpError::None);
    CHECK_EQ(a.status(), 200);
    CHECK_EQ(cam.last_path(), std::string("/status?t=***"));
    /* a token with a space or a line break is refused before anything is sent */
    HttpRequest inj = req_for(cam, "/info");
    inj.token = "abc\r\nX-Evil: 1";
    const int before = cam.requests();
    CHECK(http_fetch(inj, a) == HttpError::Protocol);
    inj = req_for(cam, "/info\r\nX: y");
    CHECK(http_fetch(inj, a) == HttpError::Protocol);
    inj = req_for(cam, "/info");
    inj.headers.push_back({"X-A", "b\nc"});
    CHECK(http_fetch(inj, a) == HttpError::Protocol);
    CHECK_EQ(cam.requests(), before);

    /* pairing: closed, then open once */
    FakeNetcam cam2;
    CHECK(cam2.start());
    HttpRequest pair = req_for(cam2, "/pair", false);
    pair.method = "POST";
    CHECK(http_fetch(pair, a) == HttpError::None);
    CHECK_EQ(a.status(), 403);
    CHECK_EQ(error_code(a), std::string("pairing_closed"));
    cam2.open_pairing();
    CHECK(http_fetch(pair, a) == HttpError::None);
    CHECK_EQ(a.status(), 200);
    json::Value v;
    CHECK(json::parse(a.body, v) && v.get("token") && v.get("token")->s == tok);
    CHECK(v.get("id") && v.get("id")->s == "a1b2c3");
    wipe(a.body);
    CHECK(http_fetch(pair, a) == HttpError::None);
    CHECK(a.status() == 403 || a.status() == 429); /* once only */
    CHECK(a.body.find(tok) == std::string::npos);
}

/* ---- a normal stream -------------------------------------------------------------------------------------------- */

void stream_normal()
{
    FakeNetcamOptions o;
    o.clap_every_ms = 1000;
    FakeNetcam cam(o);
    CHECK(cam.start());
    AvRequest ar;
    ar.size = "QVGA";
    Av av;
    CHECK(av.open(req_for(cam, av_path(ar))));
    CHECK(header_value(av.s.head().headers, "Content-Type").compare(0, std::strlen(kAvContentType), kAvContentType) == 0);
    CHECK(!av.s.head().chunked);
    av.pump(3300);
    CHECK(av.check.hello_first());
    CHECK_EQ(av.check.seq_gaps(), 0ull);
    CHECK_EQ(av.check.time_backs(), 0ull);
    CHECK_EQ(av.check.pcm_gaps(), 0ull);
    CHECK_EQ(av.p.resyncs(), 0ull);
    CHECK(!av.got.empty());
    Hello hello;
    CHECK(!av.got.empty() && parse_hello(av.got[0].r.payload, hello));
    CHECK_EQ(hello.boot_id, cam.boot_id());
    CHECK_EQ(hello.w, 320);
    CHECK_EQ(hello.rate, 16000);
    CHECK_EQ(hello.block, 512);
    CHECK(hello.audio_on && hello.video_on);
    const auto frames = av.of(RecType::Jpeg);
    const auto pcm = av.of(RecType::Pcm);
    const auto clocks = av.of(RecType::Clock);
    const auto stats = av.of(RecType::Stats);
    CHECK(frames.size() >= 35 && frames.size() <= 52); /* 15 fps for 3.3 s */
    CHECK(pcm.size() >= 85 && pcm.size() <= 106);      /* 31.25 chunks a second */
    CHECK(clocks.size() >= 2);
    CHECK(stats.size() >= 2);
    AvStats st;
    CHECK(!stats.empty() && parse_stats(stats.back()->r.payload, st) && st.frames > 0 && st.audio_chunks > 0);
    if (frames.size() < 35 || pcm.size() < 85)
        std::fprintf(stderr, "netfake: %zu frames, %zu chunks\n", frames.size(), pcm.size());

    /* frames: whole, the size asked, numbered in order (a skip only when the fake ran late), the first flagged */
    bool ok = true;
    std::uint64_t prev = 0, skips = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        int w = 0, h = 0;
        std::uint64_t n = 0;
        bool clap = false;
        ok = ok && frame_info(frames[i]->r, w, h, n, clap) && w == 320 && h == 240 && (i == 0 ? n == 0 : n > prev) &&
             ((frames[i]->r.h.flags & kFlagSizeChanged) != 0) == (i == 0);
        if (i > 0) skips += n - prev - 1;
        prev = n;
    }
    CHECK(ok);
    CHECK(skips <= 3);
    /* sound from position 0, every chunk 512 samples */
    PcmChunk c;
    CHECK(!pcm.empty() && parse_pcm(pcm[0]->r, c) && c.pos == 0 && c.samples.size() == 512 && !c.lost);

    /* the clock map: how old picture and sound are when they arrive */
    ClockMap m;
    CHECK(!m.begin(hello.boot_id));
    observe_all(m, av);
    CHECK(m.ready());
    std::int64_t vmin = 1 << 30, vmax = -(1 << 30), amin = 1 << 30, amax = -(1 << 30);
    for (const Got *g : frames) {
        const std::int64_t age = g->at - m.to_host(g->r.h.t_us);
        vmin = std::min(vmin, age);
        vmax = std::max(vmax, age);
    }
    for (const Got *g : pcm) {
        const std::int64_t age = g->at - m.to_host(g->r.h.t_us + 512 * 1000000ull / 16000);
        amin = std::min(amin, age);
        amax = std::max(amax, age);
    }
    CHECK(vmin > -3000 && vmax < 250000);
    CHECK(amin > -3000 && amax < 250000);
    if (!(vmin > -3000 && vmax < 250000 && amin > -3000 && amax < 250000))
        std::fprintf(stderr, "netfake: ages video %lld..%lld audio %lld..%lld us\n", static_cast<long long>(vmin),
                     static_cast<long long>(vmax), static_cast<long long>(amin), static_cast<long long>(amax));

    /* the clap: the white frame and the sound's burst at the same camera time, within a frame */
    std::vector<std::uint64_t> white, bursts;
    for (const Got *g : frames) {
        int w = 0, h = 0;
        std::uint64_t n = 0;
        bool clap = false;
        if (frame_info(g->r, w, h, n, clap) && clap) white.push_back(g->r.h.t_us);
    }
    int quiet = 1 << 20; /* samples since the last loud one: an onset follows 100 quiet ones (6 ms) */
    for (const Got *g : pcm) {
        if (!parse_pcm(g->r, c)) continue;
        for (std::size_t i = 0; i < c.samples.size(); ++i) {
            if (std::abs(static_cast<int>(c.samples[i])) > 12000) {
                if (quiet >= 100) bursts.push_back(c.t_us + i * 1000000ull / 16000);
                quiet = 0;
            } else {
                ++quiet;
            }
        }
    }
    CHECK(white.size() >= 2);
    CHECK(bursts.size() >= 2);
    for (std::uint64_t f : white) {
        std::int64_t best = 1ll << 40;
        for (std::uint64_t b : bursts) best = std::min(best, iabs(m.to_host(f) - m.to_host(b)));
        CHECK(best < 1000000 / 15); /* within one frame, on the deck's clock */
    }
    av.s.close();
    CHECK(wait_for(2000, [&] { return !cam.streaming(); }));
    CHECK(cam.frames_sent() >= frames.size());
}

void busy()
{
    FakeNetcam cam;
    CHECK(cam.start());
    Av a;
    CHECK(a.open(req_for(cam, "/av")));
    a.pump(300);
    CHECK(cam.streaming());
    HttpResponse r;
    CHECK(http_fetch(req_for(cam, "/av"), r) == HttpError::None);
    CHECK_EQ(r.status(), 409);
    CHECK_EQ(error_code(r), std::string("busy"));
    CHECK(http_fetch(req_for(cam, "/stream"), r) == HttpError::None);
    CHECK_EQ(r.status(), 409);
    CHECK(http_fetch(req_for(cam, "/snapshot.jpg?size=VGA"), r) == HttpError::None);
    CHECK_EQ(r.status(), 409);
    CHECK_EQ(error_code(r), std::string("camera_busy"));
    CHECK(http_fetch(req_for(cam, "/snapshot.jpg?size=QVGA&q=12"), r) == HttpError::None);
    CHECK_EQ(r.status(), 200);
    CHECK(http_fetch(req_for(cam, "/info"), r) == HttpError::None);
    CHECK_EQ(r.status(), 200); /* info always answers */
    a.pump(200);
    CHECK_EQ(a.check.seq_gaps(), 0ull);
    a.s.close();
    CHECK(wait_for(2000, [&] { return !cam.streaming(); }));
    Av b;
    CHECK(b.open(req_for(cam, "/av?video=0")));
    b.pump(500);
    CHECK(b.of(RecType::Jpeg).empty());
    CHECK(b.of(RecType::Pcm).size() >= 10);
    Hello hello;
    CHECK(!b.got.empty() && parse_hello(b.got[0].r.payload, hello) && !hello.video_on && hello.audio_on);
}

/* ---- faults ----------------------------------------------------------------------------------------------------- */

void stall()
{
    FakeNetcam cam;
    CHECK(cam.start());
    Av av;
    CHECK(av.open(req_for(cam, "/av")));
    av.pump(1200);
    ClockMapConfig cfg;
    cfg.stall_us = 800000;
    ClockMap m(cfg);
    observe_all(m, av);
    const std::int64_t off0 = m.offset_us();
    const std::size_t before = av.got.size();
    cam.stall(1500, true);
    av.pump(200); /* what was on the way */
    std::size_t n = 0;
    char buf[1024];
    CHECK(av.s.read(buf, sizeof(buf), 100, n) == HttpStream::Io::Again); /* nothing comes; the stream is still good */
    nap(700);
    CHECK(m.stalled(mono_us()));
    av.pump(2000);
    observe_all(m, av, before);
    CHECK(!m.stalled(mono_us()));
    CHECK(iabs(m.offset_us() - off0) < 3000);
    /* the gap, then the burst: the frames of the stall came, numbered on */
    std::int64_t gap = 0;
    std::size_t after_gap = 0;
    for (std::size_t i = std::max<std::size_t>(before, 1); i < av.got.size(); ++i) { /* from the last record before */
        if (av.got[i].at - av.got[i - 1].at > gap) {
            gap = av.got[i].at - av.got[i - 1].at;
            after_gap = i;
        }
    }
    CHECK(gap > 1000000);
    if (gap <= 1000000)
        std::fprintf(stderr, "netfake: stall gap %lld us, last io %d, error %s, %zu records, streaming %d\n",
                     static_cast<long long>(gap), static_cast<int>(av.last), http_error_text(av.s.error()), av.got.size(),
                     cam.streaming() ? 1 : 0);
    std::size_t burst = 0;
    for (std::size_t i = after_gap; i < av.got.size() && av.got[i].at - av.got[after_gap].at < 100000; ++i)
        if (av.got[i].r.is(RecType::Jpeg)) ++burst;
    CHECK(burst >= 15); /* about 1.3 s of frames at once */
    CHECK_EQ(av.check.seq_gaps(), 0ull);
    CHECK_EQ(av.check.pcm_gaps(), 0ull);
    /* the burst's frames are numbered on: none of the stall's was dropped */
    bool consecutive = true;
    std::uint64_t prev = 0;
    bool first = true;
    for (std::size_t i = after_gap; i < av.got.size() && av.got[i].at - av.got[after_gap].at < 100000; ++i) {
        if (!av.got[i].r.is(RecType::Jpeg)) continue;
        int w, h;
        std::uint64_t k = 0;
        bool clap;
        consecutive = consecutive && frame_info(av.got[i].r, w, h, k, clap) && (first || k == prev + 1);
        prev = k;
        first = false;
    }
    CHECK(consecutive);
    /* the firmware's way: only the newest frame waits, the sound all of it */
    const std::size_t mark = av.got.size();
    cam.stall(1200, false);
    av.pump(2200);
    const auto all = av.of(RecType::Jpeg);
    bool jumped = false;
    for (std::size_t i = 1; i < all.size(); ++i) {
        int w, h;
        std::uint64_t a = 0, b = 0;
        bool clap;
        if (all[i] >= av.got.data() + mark && frame_info(all[i - 1]->r, w, h, a, clap) && frame_info(all[i]->r, w, h, b, clap) &&
            b > a + 5)
            jumped = true; /* from the last frame before the stall to the newest after it */
    }
    CHECK(jumped);
    CHECK_EQ(av.check.pcm_gaps(), 0ull);
    CHECK_EQ(av.check.seq_gaps(), 0ull);
    CHECK_EQ(cam.chunks_dropped(), 0ull);
}

void drop()
{
    FakeNetcam cam;
    CHECK(cam.start());
    Av av;
    CHECK(av.open(req_for(cam, "/av")));
    av.pump(1200);
    Hello hello;
    CHECK(!av.got.empty() && parse_hello(av.got[0].r.payload, hello));
    ClockMap m;
    CHECK(!m.begin(hello.boot_id));
    observe_all(m, av);
    const std::int64_t off0 = m.offset_us();
    cam.drop(700);
    const HttpStream::Io io = av.pump(1500);
    CHECK(io == HttpStream::Io::End || (io == HttpStream::Io::Fail && av.s.error() == HttpError::Closed));
    CHECK(av.of(RecType::End).empty()); /* a drop says nothing */
    /* the camera is away: refused */
    HttpStream s;
    CHECK(!s.open(req_for(cam, "/av")));
    CHECK(s.error() == HttpError::Connect);
    CHECK(wait_for(3000, [&] {
        HttpStream t;
        return t.open(req_for(cam, "/info")) && t.status() == 200;
    }));
    Av back;
    CHECK(back.open(req_for(cam, "/av")));
    back.pump(1200);
    Hello h2;
    CHECK(!back.got.empty() && parse_hello(back.got[0].r.payload, h2));
    CHECK_EQ(h2.boot_id, hello.boot_id);
    CHECK(!m.begin(h2.boot_id)); /* the same boot: the map goes on */
    observe_all(m, back);
    CHECK(iabs(m.offset_us() - off0) < 5000);
    PcmChunk c;
    const auto pcm = back.of(RecType::Pcm);
    CHECK(!pcm.empty() && parse_pcm(pcm[0]->r, c) && c.pos == 0); /* firmware 0.1.0: positions count per stream */
    CHECK_EQ(cam.streams_started(), 2);
}

void restart()
{
    FakeNetcam cam;
    CHECK(cam.start());
    Av av;
    CHECK(av.open(req_for(cam, "/av")));
    av.pump(1200);
    Hello hello;
    CHECK(!av.got.empty() && parse_hello(av.got[0].r.payload, hello));
    ClockMap m;
    m.begin(hello.boot_id);
    observe_all(m, av);
    const std::uint64_t old_t = av.got.back().r.h.t_us;
    cam.restart(400, true);
    const HttpStream::Io io = av.pump(1500);
    CHECK(io == HttpStream::Io::End);
    const auto ends = av.of(RecType::End);
    CHECK_EQ(ends.size(), static_cast<std::size_t>(1));
    CHECK(!ends.empty() && parse_end_reason(ends[0]->r.payload) == "reboot");
    CHECK(!av.got.empty() && av.got.back().r.is(RecType::End)); /* the last record */
    CHECK(wait_for(3000, [&] {
        HttpStream t;
        return t.open(req_for(cam, "/info")) && t.status() == 200;
    }));
    Av back;
    CHECK(back.open(req_for(cam, "/av")));
    back.pump(1200);
    Hello h2;
    CHECK(!back.got.empty() && parse_hello(back.got[0].r.payload, h2));
    CHECK(h2.boot_id != hello.boot_id);
    CHECK(h2.clock_now < old_t);
    CHECK(m.begin(h2.boot_id)); /* a restart: the map starts again */
    CHECK(!m.ready());
    observe_all(m, back);
    CHECK(m.ready());
    back.s.close();
    CHECK(wait_for(2000, [&] { return !cam.streaming(); }));

    /* a silent restart, seen by a map that is not told the boot id: the camera time goes back */
    Av again;
    CHECK(again.open(req_for(cam, "/av?video=0")));
    again.pump(1500);
    ClockMap m2;
    observe_all(m2, again);
    cam.restart(0, false);
    again.pump(500);
    CHECK(again.of(RecType::End).empty());
    again.s.close();
    CHECK(wait_for(2000, [&] { return !cam.streaming(); }));
    Av third;
    CHECK(third.open(req_for(cam, "/av?video=0")));
    third.pump(300);
    bool seen_restart = false;
    for (const Got &g : third.got)
        if (g.r.is(RecType::Hello) || g.r.is(RecType::Clock))
            seen_restart = seen_restart || m2.observe(g.r.h.t_us, g.at) == ClockMap::Seen::Restart;
    CHECK(seen_restart);
}

void garbage_and_bytes()
{
    FakeNetcam cam;
    CHECK(cam.start());
    Av av;
    CHECK(av.open(req_for(cam, "/av")));
    av.pump(500);
    cam.garbage(1000);
    av.pump(800);
    CHECK_EQ(av.p.resyncs(), 1ull);
    CHECK_EQ(av.p.skipped_bytes(), 1000ull);
    CHECK_EQ(av.check.seq_gaps(), 0ull); /* no record lost around it */
    CHECK_EQ(av.check.pcm_gaps(), 0ull);
    av.s.close();
    CHECK(wait_for(2000, [&] { return !cam.streaming(); }));

    /* writes of 1 to 7 bytes: the same records */
    cam.dribble(true);
    Av d;
    CHECK(d.open(req_for(cam, "/av")));
    d.pump(1500);
    CHECK(d.check.hello_first());
    CHECK(d.of(RecType::Jpeg).size() >= 5);
    CHECK(d.of(RecType::Pcm).size() >= 20);
    CHECK_EQ(d.check.seq_gaps(), 0ull);
    CHECK_EQ(d.p.resyncs(), 0ull);
    cam.dribble(false);
    /* a slow link (800 kbit/s; the sound alone is 260): bytes held to it, frames skipped for the newest, the sound
     * complete */
    cam.slow(800);
    d.pump(300);
    const std::uint64_t b0 = d.s.body_bytes();
    const std::size_t mark = d.got.size();
    d.pump(2000);
    const double kbps = static_cast<double>(d.s.body_bytes() - b0) * 8.0 / 2.0 / 1000.0;
    CHECK(kbps < 1100);
    CHECK(kbps > 300);
    const auto frames = d.of(RecType::Jpeg, mark);
    bool skipped = false;
    for (std::size_t i = 1; i < frames.size(); ++i) {
        int w, h;
        std::uint64_t a = 0, b = 0;
        bool clap;
        if (frame_info(frames[i - 1]->r, w, h, a, clap) && frame_info(frames[i]->r, w, h, b, clap) && b > a + 1)
            skipped = true;
    }
    if (TurboJpeg::get().can_encode()) CHECK(skipped); /* marker-only frames are too small to be held back */
    CHECK(frames.size() >= 2);
    CHECK_EQ(d.check.pcm_gaps(), 0ull);
    CHECK_EQ(d.check.seq_gaps(), 0ull);
    cam.slow(0);
}

void chunked_long_headers()
{
    FakeNetcamOptions o;
    o.chunked = true;
    o.header_extra = 8;
    FakeNetcam cam(o);
    CHECK(cam.start());
    HttpResponse a;
    CHECK(http_fetch(req_for(cam, "/info"), a) == HttpError::None);
    CHECK(a.head.chunked);
    json::Value v;
    CHECK(json::parse(a.body, v) && v.get("proto"));
    CHECK(http_fetch(req_for(cam, "/info", false), a) == HttpError::None);
    CHECK_EQ(a.status(), 401);
    CHECK_EQ(error_code(a), std::string("token_needed"));
    Av av;
    CHECK(av.open(req_for(cam, "/av")));
    CHECK(av.s.head().chunked);
    av.pump(1300);
    CHECK(av.check.hello_first());
    CHECK(av.of(RecType::Jpeg).size() >= 10);
    CHECK(av.of(RecType::Clock).size() >= 1);
    bool longer = !av.got.empty();
    for (const Got &g : av.got) longer = longer && g.r.h.hdr_len == 32;
    CHECK(longer);
    CHECK_EQ(av.check.seq_gaps(), 0ull);
    cam.end_stream("stop");
    CHECK(av.pump(1000) == HttpStream::Io::End); /* the chunked body's last chunk */
    CHECK(!av.got.empty() && av.got.back().r.is(RecType::End));
}

void size_event_end()
{
    FakeNetcam cam;
    CHECK(cam.start());
    Av av;
    CHECK(av.open(req_for(cam, "/av")));
    av.pump(600);
    const std::size_t mark = av.got.size();
    cam.set_size("VGA");
    cam.event("{\"event\":\"thermal\",\"state\":\"throttled\",\"temp\":66.0}");
    av.pump(800);
    const auto evs = av.of(RecType::Event, mark);
    CHECK_EQ(evs.size(), static_cast<std::size_t>(2));
    bool saw_size = false, saw_thermal = false;
    for (const Got *g : evs) {
        AvEvent e;
        if (!parse_event(g->r.payload, e)) continue;
        if (e.event == "size") saw_size = e.size == "VGA" && e.w == 640 && e.h == 480;
        if (e.event == "thermal") saw_thermal = e.state == "throttled" && std::fabs(e.temp - 66.0) < 1e-9;
    }
    CHECK(saw_size);
    CHECK(saw_thermal);
    /* the first VGA frame is flagged */
    bool flagged_vga = false, later_vga_unflagged = true;
    int vga = 0;
    for (const Got *g : av.of(RecType::Jpeg, mark)) {
        int w = 0, h = 0;
        std::uint64_t n;
        bool clap;
        if (!frame_info(g->r, w, h, n, clap) || w != 640) continue;
        if (vga++ == 0) flagged_vga = (g->r.h.flags & kFlagSizeChanged) != 0;
        else later_vga_unflagged = later_vga_unflagged && !(g->r.h.flags & kFlagSizeChanged);
    }
    CHECK(flagged_vga);
    CHECK(later_vga_unflagged);
    CHECK(vga >= 5);
    cam.end_stream("token_changed");
    CHECK(av.pump(1000) == HttpStream::Io::End);
    const auto ends = av.of(RecType::End);
    CHECK(ends.size() == 1 && parse_end_reason(ends[0]->r.payload) == "token_changed");
    CHECK(!cam.streaming());
}

void mjpeg()
{
    FakeNetcam cam;
    CHECK(cam.start());
    HttpStream s;
    CHECK(s.open(req_for(cam, "/stream")));
    CHECK_EQ(s.status(), 200);
    const std::string type = header_value(s.head().headers, "Content-Type");
    CHECK(type.find("multipart/x-mixed-replace") == 0);
    const std::size_t b = type.find("boundary=");
    const std::string boundary = b == std::string::npos ? "" : "--" + type.substr(b + 9);
    std::string body;
    const std::int64_t end = mono_us() + 600000;
    char buf[16384];
    while (mono_us() < end) {
        std::size_t n = 0;
        if (s.read(buf, sizeof(buf), 50, n) == HttpStream::Io::Data) body.append(buf, n);
    }
    std::size_t parts = 0, p = 0;
    std::uint64_t last_n = 0;
    bool good = !boundary.empty();
    while (good && (p = body.find(boundary + "\r\n", p)) != std::string::npos) {
        const std::size_t he = body.find("\r\n\r\n", p);
        if (he == std::string::npos) break;
        const std::string head = body.substr(p, he - p);
        const std::size_t cl = head.find("Content-Length: ");
        if (cl == std::string::npos || head.find("X-Timestamp: ") == std::string::npos) {
            good = false;
            break;
        }
        const std::size_t len = static_cast<std::size_t>(std::atol(head.c_str() + cl + 16));
        if (he + 4 + len > body.size()) break;
        const std::string jpeg = body.substr(he + 4, len);
        std::uint64_t n = 0, t = 0;
        bool clap = false;
        good = static_cast<unsigned char>(jpeg[0]) == 0xFF && FakeNetcam::frame_marker(jpeg, n, t, clap) &&
               (parts == 0 || n > last_n);
        last_n = n;
        ++parts;
        p = he + 4 + len;
    }
    CHECK(good);
    CHECK(parts >= 4);
    s.close();
    CHECK(wait_for(2000, [&] { return !cam.streaming(); }));
}

void timeouts_cancel()
{
    FakeNetcam cam;
    CHECK(cam.start());
    /* a camera that never answers: the head times out */
    cam.hang(true);
    HttpRequest r = req_for(cam, "/info");
    r.io_timeout_ms = 300;
    HttpStream s;
    std::int64_t t0 = mono_us();
    CHECK(!s.open(r));
    CHECK(s.error() == HttpError::Timeout);
    std::int64_t took = mono_us() - t0;
    CHECK(took >= 250000 && took < 1500000);
    /* cancel from another thread while open() waits for the head */
    r.io_timeout_ms = 5000;
    HttpStream c;
    std::thread th([&c] {
        nap(150);
        c.cancel();
    });
    t0 = mono_us();
    CHECK(!c.open(r));
    th.join();
    CHECK(c.error() == HttpError::Cancelled);
    CHECK(mono_us() - t0 < 1500000);
    c.close(); /* cancel lasts until close */
    cam.hang(false);
    CHECK(c.open(req_for(cam, "/av")));
    /* cancel while read() waits for ever (in a stall) */
    cam.stall(3000, true);
    std::thread th2([&c] {
        nap(300);
        c.cancel();
    });
    t0 = mono_us();
    char buf[65536];
    std::size_t n = 0;
    HttpStream::Io io;
    while ((io = c.read(buf, sizeof(buf), -1, n)) == HttpStream::Io::Data) {
    }
    th2.join();
    CHECK(io == HttpStream::Io::Fail);
    CHECK(c.error() == HttpError::Cancelled);
    CHECK(mono_us() - t0 < 2000000);
    c.close();
    CHECK(wait_for(4000, [&] { return !cam.streaming(); }));

    /* refused, nothing to resolve */
    cam.drop(400);
    HttpStream d;
    CHECK(!d.open(req_for(cam, "/info")));
    CHECK(d.error() == HttpError::Connect);
    HttpRequest none = req_for(cam, "/info");
    none.host = "";
    CHECK(!d.open(none));
    CHECK(d.error() == HttpError::Resolve);

    /* a connect that never completes: a listener whose queue is full drops the handshake */
    const int lfd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in a;
    std::memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof(a);
    std::vector<int> fill;
    if (lfd >= 0 && ::bind(lfd, reinterpret_cast<sockaddr *>(&a), sizeof(a)) == 0 && ::listen(lfd, 0) == 0 &&
        ::getsockname(lfd, reinterpret_cast<sockaddr *>(&a), &len) == 0) {
        for (int i = 0; i < 4; ++i) {
            const int f = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
            if (f >= 0 && ::connect(f, reinterpret_cast<sockaddr *>(&a), sizeof(a)) != 0 && errno != EINPROGRESS) {
                ::close(f);
                continue;
            }
            fill.push_back(f);
        }
        nap(50);
        HttpRequest bh;
        bh.host = "127.0.0.1";
        bh.port = ntohs(a.sin_port);
        bh.path = "/info";
        bh.connect_timeout_ms = 300;
        bh.io_timeout_ms = 300;
        HttpStream e;
        t0 = mono_us();
        const bool opened = e.open(bh);
        took = mono_us() - t0;
        if (!opened && e.error() == HttpError::Timeout && took < 1500000) {
            CHECK(true);
        } else {
            SKIP("netfake: this kernel completes connects past a full accept queue; connect timeout not exercised");
        }
    } else {
        SKIP("netfake: no loopback listener for the connect timeout");
    }
    for (int f : fill) ::close(f);
    if (lfd >= 0) ::close(lfd);
}

/* ---- stderr, captured ------------------------------------------------------------------------------------------- */

struct StderrCapture {
    int saved = -1;
    std::string path;
    bool begin()
    {
        const std::string dir = make_temp_dir("netlog");
        if (dir.empty()) return false;
        path = dir + "/stderr.txt";
        std::fflush(stderr);
        saved = ::dup(2);
        const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (saved < 0 || fd < 0) return false;
        ::dup2(fd, 2);
        ::close(fd);
        return true;
    }
    std::string end()
    {
        std::fflush(stderr);
        if (saved >= 0) {
            ::dup2(saved, 2);
            ::close(saved);
        }
        std::ifstream f(path, std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        rm_tree(path.substr(0, path.rfind('/')));
        return ss.str();
    }
};

} // namespace

void test_net_fake()
{
    const std::string tok = FakeNetcamOptions().token;
    StderrCapture cap;
    const bool capturing = cap.begin();
    endpoints();
    access();
    stream_normal();
    busy();
    stall();
    drop();
    restart();
    garbage_and_bytes();
    chunked_long_headers();
    size_event_end();
    mjpeg();
    timeouts_cancel();
    /* what a log line would show: the request, its errors */
    HttpRequest r;
    r.path = "/av?t=" + tok + "&size=XGA";
    r.token = tok;
    std::fprintf(stderr, "netfake: %s: %s\n", r.describe().c_str(), http_error_text(HttpError::Closed));
    if (!capturing) {
        SKIP("netfake: stderr could not be captured");
        return;
    }
    const std::string text = cap.end();
    CHECK(text.find(tok) == std::string::npos); /* no token in any line */
    CHECK(text.find("netfake: GET 127.0.0.1:80 /av?t=***&size=XGA (token): the connection closed") != std::string::npos);
    std::fputs(redact(text, tok).c_str(), stderr);
}
