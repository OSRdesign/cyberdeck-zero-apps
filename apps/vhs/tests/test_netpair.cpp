/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group netpair (report 066 9.1, task V7): pairing. The machine alone with made-up answers and a fake clock
 * (every outcome: Paired, NotPressed, NoAnswer, Refused for lan_only / three 429s / a wrong typed token / not a camera,
 * Cancelled; the countdown; a token that comes in flight past the window), then the session against the fake camera's
 * pairing window on 127.0.0.1 with the same fake clock (Paired with the camera's facts, NotPressed, NoAnswer on a dead
 * port, Refused by the camera's rate limit, a typed token right and wrong, Cancel with a request in flight), then the
 * app's flows (NetCams): pairing a found camera and saving it, the name, pairing a saved camera again, a typed address,
 * the limits, Try again. The group runs with stderr captured: no token in it.
 */
#include "check.hpp"
#include "stderr_capture.hpp"

#include "camera/capture.hpp"
#include "net/fake_netcam.hpp"
#include "net/net_cams.hpp"
#include "net/pairing.hpp"
#include "scenes/fileops.hpp"

#include <chrono>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

using namespace vhs;
using namespace vhs::net;

namespace {

const char *const kTok = "vhs-netpair-TOKEN-c0ffee42";

using K = PairAnswer::Kind;

PairAnswer ans(K k)
{
    PairAnswer a;
    a.kind = k;
    if (k == K::Token) {
        a.token = kTok;
        a.id = "a1b2c3";
        a.name = "Fake cam";
    }
    return a;
}

std::string slurp(const std::string &p)
{
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

/* poll, answer at once, every 1.5 s of fake time from t0 until `until` */
void run_polls(PairMachine &m, std::int64_t t0, std::int64_t until, K k)
{
    for (std::int64_t t = t0; t <= until && (m.state() == PairState::Waiting || m.state() == PairState::Checking); t += 100) {
        m.tick(t);
        if (m.poll_due(t)) {
            m.sent(t);
            m.answer(t, ans(k));
        }
    }
}

void machine()
{
    /* the countdown, and the window passing: NotPressed */
    {
        PairMachine m;
        CHECK(m.state() == PairState::Idle);
        m.start(1000, false);
        CHECK(m.state() == PairState::Waiting);
        CHECK_EQ(m.remaining_s(1000), 60);
        CHECK_EQ(m.remaining_s(1001), 60);
        CHECK_EQ(m.remaining_s(2000), 59);
        CHECK_EQ(m.remaining_s(60001), 1);
        CHECK(m.poll_due(1000));
        m.sent(1000);
        CHECK(!m.poll_due(1000));
        CHECK(!m.poll_due(2400)); /* in flight */
        m.answer(1100, ans(K::Closed));
        CHECK(!m.poll_due(2499)); /* 1.5 s apart: past the camera's 1 s limit */
        CHECK(m.poll_due(2500));
        run_polls(m, 2500, 61000, K::Closed);
        CHECK(m.state() == PairState::NotPressed);
        CHECK_EQ(m.remaining_s(61000), 0);
    }
    /* the token */
    {
        PairMachine m;
        m.start(0, false);
        m.sent(0);
        m.answer(10, ans(K::Closed));
        m.tick(1500);
        CHECK(m.poll_due(1500));
        m.sent(1500);
        m.answer(1600, ans(K::Token));
        CHECK(m.state() == PairState::Paired);
        CHECK(!m.poll_due(9999));
        m.cancel(); /* final: stays */
        CHECK(m.state() == PairState::Paired);
    }
    /* a poll in flight when the window ends: its token still counts; a refusal then ends it NotPressed */
    {
        PairMachine m;
        m.start(0, false);
        m.sent(59000);
        m.tick(60500);
        CHECK(m.state() == PairState::Waiting); /* waiting for the answer in flight */
        CHECK(!m.poll_due(61000));
        m.answer(61200, ans(K::Token));
        CHECK(m.state() == PairState::Paired);
        PairMachine n;
        n.start(0, false);
        n.sent(0);
        n.tick(60000);
        CHECK(n.state() == PairState::Waiting);
        n.answer(60100, ans(K::Closed));
        CHECK(n.state() == PairState::NotPressed);
    }
    /* silence: NoAnswer after 10 s without any answer */
    {
        PairMachine m;
        m.start(0, false);
        run_polls(m, 0, 9000, K::NoReply);
        CHECK(m.state() == PairState::Waiting);
        run_polls(m, 9100, 12000, K::NoReply);
        CHECK(m.state() == PairState::NoAnswer);
        /* an answer now and then keeps it waiting */
        PairMachine w;
        w.start(0, false);
        run_polls(w, 0, 8000, K::NoReply);
        run_polls(w, 8100, 9000, K::Closed);
        run_polls(w, 9100, 17000, K::NoReply);
        CHECK(w.state() == PairState::Waiting);
        run_polls(w, 17100, 20000, K::NoReply);
        CHECK(w.state() == PairState::NoAnswer);
    }
    /* refusals */
    {
        PairMachine m;
        m.start(0, false);
        m.sent(0);
        m.answer(5, ans(K::LanOnly));
        CHECK(m.state() == PairState::Refused);
        CHECK(m.why() == PairWhy::LanOnly);
        PairMachine s;
        s.start(0, false);
        s.sent(0);
        s.answer(5, ans(K::SlowDown));
        CHECK(s.state() == PairState::Waiting);
        CHECK(!s.poll_due(1500)); /* backs off 2.5 s */
        CHECK(s.poll_due(2505));
        s.sent(2505);
        s.answer(2510, ans(K::Closed)); /* a refusal of its own resets the count */
        run_polls(s, 4005, 20000, K::SlowDown);
        CHECK(s.state() == PairState::Refused);
        CHECK(s.why() == PairWhy::SlowDown);
        PairMachine o;
        o.start(0, false);
        o.sent(0);
        o.answer(5, ans(K::Other));
        CHECK(o.state() == PairState::Refused);
        CHECK(o.why() == PairWhy::NotACamera);
        PairMachine u;
        u.start(0, false);
        u.sent(0);
        u.answer(5, ans(K::Unauthorized));
        CHECK(u.why() == PairWhy::NotACamera);
    }
    /* a typed token: Checking, then Paired / WrongToken / NoAnswer */
    {
        PairMachine m;
        m.start(0, true);
        CHECK(m.state() == PairState::Checking);
        CHECK_EQ(m.remaining_s(0), 0); /* no countdown */
        m.sent(0);
        m.answer(5, ans(K::Info));
        CHECK(m.state() == PairState::Paired);
        PairMachine w;
        w.start(0, true);
        w.sent(0);
        w.answer(5, ans(K::Unauthorized));
        CHECK(w.state() == PairState::Refused);
        CHECK(w.why() == PairWhy::WrongToken);
        PairMachine n;
        n.start(0, true);
        run_polls(n, 0, 70000, K::NoReply);
        CHECK(n.state() == PairState::NoAnswer);
        PairMachine x;
        x.start(0, true);
        x.sent(0);
        x.answer(5, ans(K::Token)); /* not the answer of a check: ignored */
        CHECK(x.state() == PairState::Checking);
    }
    /* cancel */
    {
        PairMachine m;
        m.start(0, false);
        m.sent(0);
        m.cancel();
        CHECK(m.state() == PairState::Cancelled);
        m.answer(10, ans(K::Token)); /* late: ignored */
        CHECK(m.state() == PairState::Cancelled);
        CHECK(pair_final(PairState::Cancelled));
        CHECK(!pair_final(PairState::Waiting));
    }
}

/* steps the session at fake time `now` until no request is in flight */
bool settle(PairingSession &s, std::int64_t now)
{
    return wait_for(5000, [&] {
        s.step(now);
        return !s.busy();
    });
}

FakeNetcamOptions fake_opts()
{
    FakeNetcamOptions o;
    o.token = kTok;
    o.name = "Fake cam";
    return o;
}

PairTarget target_of(const FakeNetcam &f)
{
    PairTarget t;
    t.host = "127.0.0.1";
    t.port = f.port();
    t.name = "Fake cam";
    t.connect_timeout_ms = 500;
    t.io_timeout_ms = 1500;
    return t;
}

int dead_port()
{
    FakeNetcam f(fake_opts());
    if (!f.start()) return 1;
    const int p = f.port();
    f.stop();
    return p;
}

void session()
{
    /* Paired: the window is open (BOOT held); the facts come with the token */
    {
        FakeNetcam f(fake_opts());
        CHECK(f.start());
        f.open_pairing();
        PairingSession s;
        s.start(target_of(f), 0);
        CHECK(s.state() == PairState::Waiting);
        CHECK_EQ(s.remaining_s(0), 60);
        CHECK(settle(s, 0));
        CHECK(s.state() == PairState::Paired);
        CHECK_EQ(s.paired_id(), std::string("a1b2c3"));
        PairResult r;
        CHECK(s.take(r));
        CHECK_EQ(r.token, std::string(kTok));
        CHECK_EQ(r.id, std::string("a1b2c3"));
        CHECK_EQ(r.name, std::string("Fake cam"));
        CHECK(r.have_info);
        CHECK_EQ(r.info.sensor, std::string("OV3660"));
        CHECK_EQ(r.info.mode, std::string("wifi"));
        CHECK(!s.take(r)); /* once */
        CHECK_EQ(s.requests(), 1);
        /* the window answers once: a second session waits */
        PairingSession again;
        again.start(target_of(f), 0);
        CHECK(settle(again, 0));
        CHECK(again.state() == PairState::Waiting);
        f.stop();
    }
    /* NotPressed: polls answered 403 for the whole window (1 s of real time between them, past the camera's limit) */
    {
        FakeNetcam f(fake_opts());
        CHECK(f.start());
        PairingSession s;
        s.start(target_of(f), 0);
        CHECK(settle(s, 0));
        CHECK(s.state() == PairState::Waiting);
        std::this_thread::sleep_for(std::chrono::milliseconds(1100));
        CHECK(settle(s, 59000));
        CHECK(s.state() == PairState::Waiting);
        CHECK_EQ(s.remaining_s(59000), 1);
        s.step(60000);
        CHECK(s.state() == PairState::NotPressed);
        CHECK_EQ(s.requests(), 2);
        PairResult r;
        CHECK(!s.take(r));
        f.stop();
    }
    /* NoAnswer: nothing listens there */
    {
        PairTarget t;
        t.host = "127.0.0.1";
        t.port = dead_port();
        t.connect_timeout_ms = 300;
        t.io_timeout_ms = 300;
        PairingSession s;
        s.start(t, 0);
        for (std::int64_t now = 0; now <= 12000 && s.state() == PairState::Waiting; now += 500) CHECK(settle(s, now));
        CHECK(s.state() == PairState::NoAnswer);
        CHECK(s.requests() >= 7);
    }
    /* Refused: polls faster than the camera's rate limit (another client failing at the same time looks the same) */
    {
        FakeNetcam f(fake_opts());
        CHECK(f.start());
        PairingSession s;
        s.start(target_of(f), 0);
        for (std::int64_t now = 0; now <= 30000 && s.state() == PairState::Waiting; now += 500) CHECK(settle(s, now));
        CHECK(s.state() == PairState::Refused);
        CHECK(s.why() == PairWhy::SlowDown);
        f.stop();
    }
    /* a typed token: right, wrong */
    {
        FakeNetcam f(fake_opts());
        CHECK(f.start());
        PairTarget t = target_of(f);
        t.token = kTok;
        PairingSession s;
        s.start(t, 0);
        CHECK(s.typed());
        CHECK(s.target().token.empty()); /* not kept in the target */
        CHECK(s.state() == PairState::Checking);
        CHECK(settle(s, 0));
        CHECK(s.state() == PairState::Paired);
        PairResult r;
        CHECK(s.take(r));
        CHECK_EQ(r.token, std::string(kTok));
        CHECK_EQ(r.id, std::string("a1b2c3"));
        CHECK(r.have_info);
        f.stop();
        FakeNetcam g(fake_opts());
        CHECK(g.start());
        PairTarget w = target_of(g);
        w.token = "not-the-token";
        PairingSession x;
        x.start(w, 0);
        CHECK(settle(x, 0));
        CHECK(x.state() == PairState::Refused);
        CHECK(x.why() == PairWhy::WrongToken);
        g.stop();
    }
    /* Cancel with a request in flight (a camera that never answers): at once */
    {
        FakeNetcam f(fake_opts());
        CHECK(f.start());
        f.hang(true);
        PairTarget t = target_of(f);
        t.io_timeout_ms = 3000;
        PairingSession s;
        s.start(t, 0);
        s.step(0);
        CHECK(s.busy());
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        const auto t0 = std::chrono::steady_clock::now();
        s.cancel();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        CHECK(ms < 1000);
        CHECK(s.state() == PairState::Cancelled);
        CHECK(!s.busy());
        s.step(5000); /* nothing more is sent */
        CHECK_EQ(s.requests(), 1);
        f.hang(false);
        f.stop();
    }
}

MdnsService service_of(const FakeNetcam &f, const std::string &id, const std::string &name)
{
    MdnsService s;
    s.instance = name;
    s.host = "vhs-cam-b2c3";
    s.port = f.port();
    s.address = "127.0.0.1";
    s.txt = {{"id", id}, {"name", name}, {"fw", "0.1.0"}, {"sensor", "OV3660"}, {"mode", "wifi"}, {"proto", "1"}};
    return s;
}

/* what the fake mDNS answers (the searches run on their own thread) */
struct FakeMdns {
    std::mutex m;
    std::vector<MdnsService> s;
    void set(std::vector<MdnsService> v)
    {
        std::lock_guard<std::mutex> lk(m);
        s = std::move(v);
    }
};

NetCamsOptions quick_opts(std::shared_ptr<FakeMdns> found)
{
    NetCamsOptions o;
    o.browse = [found](const MdnsBrowseOptions &) {
        MdnsBrowseResult r;
        std::lock_guard<std::mutex> lk(found->m);
        r.services = found->s;
        r.sent = 1;
        return r;
    };
    o.find_every_ms = 50;
    o.probe_timeout_ms = 500;
    o.pair_connect_ms = 500;
    o.pair_io_ms = 1500;
    o.wall_s = [] { return static_cast<std::int64_t>(1765000000); };
    return o;
}

/* steps the cameras at `now` (real time when 0) until pred */
bool net_until(NetCams &n, int ms, const std::function<bool()> &pred, std::int64_t now = 0)
{
    return wait_for(ms, [&] {
        n.step(now ? now : mono_ms());
        return pred();
    });
}

void flows()
{
    const std::string dir = make_temp_dir("netpair");
    const std::string path = dir + "/network-cameras.json";
    FakeNetcam f(fake_opts());
    CHECK(f.start());
    auto mdns = std::make_shared<FakeMdns>();
    mdns->set({service_of(f, "a1b2c3", "Fake cam")});
    NetCams n(posix_file_ops(), quick_opts(mdns));
    n.load(path);
    n.find_start();
    CHECK(net_until(n, 3000, [&] { return n.found().cameras.size() == 1; }));
    NetFoundView v = n.found();
    CHECK(v.open);
    CHECK(!v.cameras.empty() && !v.cameras[0].saved); /* New */
    CHECK(!v.cameras.empty() && v.cameras[0].model == "XIAO ESP32S3");
    CHECK(!n.pair_found("nobody", mono_ms()));
    /* pair it: Waiting with the countdown until BOOT is held */
    CHECK(n.pair_found("a1b2c3", mono_ms()));
    NetPairView p = n.pair_view(mono_ms());
    CHECK(p.state == PairState::Waiting);
    CHECK(p.remaining_s == 60);
    CHECK_EQ(p.name, std::string("Fake cam"));
    CHECK(!p.typed);
    CHECK(net_until(n, 3000, [&] { return n.idle(); }));
    CHECK(n.pair_view(mono_ms()).state == PairState::Waiting);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100)); /* past the camera's rate limit */
    f.open_pairing();
    CHECK(net_until(n, 5000, [&] { return n.pair_view(mono_ms()).state == PairState::Paired; }));
    p = n.pair_view(mono_ms());
    CHECK_EQ(p.key, std::string("net:a1b2c3"));
    CHECK(!p.known);
    CHECK_EQ(p.save_error, 0);
    CHECK_EQ(p.name, std::string("Fake cam"));
    /* saved at once, with the token (in the file only), the facts from /info */
    SavedNetCam c;
    CHECK(n.store().get("a1b2c3", c));
    CHECK_EQ(c.token, std::string(kTok));
    CHECK_EQ(c.address, std::string("127.0.0.1"));
    CHECK_EQ(c.port, f.port());
    CHECK_EQ(c.sensor, std::string("OV3660"));
    CHECK_EQ(c.mode, std::string("wifi"));
    CHECK_EQ(c.host, std::string("vhs-cam-b2c3"));
    CHECK_EQ(c.added, static_cast<std::int64_t>(1765000000));
    CHECK(slurp(path).find(kTok) != std::string::npos);
    CHECK(net_until(n, 3000, [&] { return !n.found().cameras.empty() && n.found().cameras[0].saved; })); /* Saved now */
    CHECK(n.state_of("net:a1b2c3") == NetRowState::WiFi);
    /* the name field after "Paired." */
    CHECK(n.rename("net:a1b2c3", "  Garden cam ") == NetResult::Ok);
    CHECK(n.rename("net:a1b2c3", "") == NetResult::Invalid);
    CHECK(n.rename("net:ffffff", "X") == NetResult::Unknown);
    CHECK(net_until(n, 3000, [&] { return n.page("net:a1b2c3").apply == NetApply::Done; }));
    CHECK_EQ(f.setting_name(), std::string("Garden cam")); /* the camera's own name too (mDNS, other decks) */
    CHECK_EQ(n.pair_view(mono_ms()).name, std::string("Garden cam"));
    n.pair_close();
    CHECK(n.pair_view(mono_ms()).state == PairState::Idle);
    /* Picture quality kept, then the same camera paired again (Forget elsewhere, `token new`): a new token, its name and
     * quality kept */
    CHECK(n.set_quality("net:a1b2c3", NetQuality::High) == NetResult::Ok);
    CHECK(net_until(n, 3000, [&] { return n.page("net:a1b2c3").apply == NetApply::Done; }));
    CHECK_EQ(f.setting_quality(), 10);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    f.open_pairing();
    CHECK(n.pair_found("a1b2c3", mono_ms()));
    CHECK(net_until(n, 5000, [&] { return n.pair_view(mono_ms()).state == PairState::Paired; }));
    p = n.pair_view(mono_ms());
    CHECK(p.known);
    CHECK(n.store().get("a1b2c3", c));
    CHECK_EQ(c.name, std::string("Garden cam"));
    CHECK(c.have_quality && c.quality == NetQuality::High);
    n.pair_close();
    /* Try again after NotPressed needs a target; a typed token is typed again */
    CHECK(n.pair_retry(mono_ms()));
    n.pair_cancel();
    CHECK(n.pair_view(mono_ms()).state == PairState::Cancelled);
    n.pair_close();
    /* a typed address: bad ones, a token checked, a wrong one */
    CHECK(n.pair_address("not an address", "", mono_ms()) == NetResult::Invalid);
    CHECK(n.pair_address("127.0.0.1", "two words", mono_ms()) == NetResult::Invalid);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    CHECK(n.pair_address("127.0.0.1:" + std::to_string(f.port()), kTok, mono_ms()) == NetResult::Ok);
    p = n.pair_view(mono_ms());
    CHECK(p.state == PairState::Checking);
    CHECK(p.typed);
    CHECK_EQ(p.address, std::string("127.0.0.1"));
    CHECK(net_until(n, 5000, [&] { return n.pair_view(mono_ms()).state == PairState::Paired; }));
    CHECK(n.pair_view(mono_ms()).known);
    CHECK(!n.pair_retry(mono_ms())); /* a typed token is typed again */
    n.pair_close();
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    CHECK(n.pair_address("127.0.0.1:" + std::to_string(f.port()), "wrong-token", mono_ms()) == NetResult::Ok);
    CHECK(net_until(n, 5000, [&] { return pair_final(n.pair_view(mono_ms()).state); }));
    p = n.pair_view(mono_ms());
    CHECK(p.state == PairState::Refused);
    CHECK(p.why == PairWhy::WrongToken);
    n.pair_close();
    /* the limit: 16 saved, a new camera cannot be paired */
    const int dead = dead_port();
    for (int i = 0; i < kMaxNetCameras - 1; ++i) {
        SavedNetCam x;
        x.id = "cam" + std::to_string(i);
        x.name = "Cam " + std::to_string(i);
        x.address = "127.0.0.1"; /* nothing listens: refused at once */
        x.port = dead;
        x.token = "t" + std::to_string(i);
        CHECK_EQ(n.store().put(x), 0);
    }
    mdns->set({service_of(f, "a1b2c3", "Fake cam"), service_of(f, "beef01", "New cam")});
    CHECK(net_until(n, 3000, [&] { return n.found().cameras.size() == 2; }));
    CHECK(!n.pair_found("beef01", mono_ms()));       /* full */
    CHECK(n.pair_found("a1b2c3", mono_ms()));        /* a saved one may pair again */
    n.pair_close();
    CHECK(n.pair_address("10.0.0.9", "", mono_ms()) == NetResult::Full);
    /* the found list: a camera missing from two searches in a row leaves it */
    mdns->set({service_of(f, "a1b2c3", "Fake cam")});
    CHECK(net_until(n, 3000, [&] { return n.found().cameras.size() == 1; }));
    n.find_stop();
    CHECK(!n.found().open);
    CHECK(net_until(n, 10000, [&] { return n.idle(); }));
    f.stop();
    rm_tree(dir);
}

} // namespace

void test_netpair()
{
    StderrToFile log;
    const bool capturing = log.begin("netpairlog");
    machine();
    session();
    flows();
    const std::string text = capturing ? log.end() : std::string();
    if (capturing) std::fputs(text.c_str(), stderr);
    CHECK(capturing);
    CHECK(text.find(kTok) == std::string::npos);
    CHECK(text.find("c0ffee42") == std::string::npos);
}
