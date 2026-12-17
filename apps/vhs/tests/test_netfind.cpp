/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group netfind (report 066 9.1, tasks V4 and V7): finding network cameras. The mDNS query and the answer
 * parser on built packets shaped as the camera's responder (ESP-IDF mdns) sends them (compressed names, PTR / SRV /
 * TXT / A in the answer and additional sections), merging across packets, the sender's address when there is no A
 * record, other services, and damaged packets (every truncation and flipped bytes: never a crash); the socket against a
 * fake responder on 127.0.0.1. Then the saved cameras' row states against the fake camera (Wi-Fi with its bars, a
 * refused token, not reachable, found again by mDNS at a new address, Picture quality and Frame rate sent again), the
 * composite finder (the remembered network camera, the fallback to a USB camera, no USB camera), Forget (the router's
 * copy of the token gone), and the Controller end to end: a photo from a network camera with its EXIF Make and Model,
 * the pick list's rows, Forget of the camera in use. 0.9.1: a pick of the network camera after a fallback to the USB camera
 * says nothing of the fallback; a camera on its own network (no bars, no Weak Wi-Fi toast, "camera network" in the journal,
 * the microphone's row and the Format note). The group runs with stderr captured: no token in it.
 */
#include "check.hpp"
#include "stderr_capture.hpp"

#include "app/controller.hpp"
#include "app/net_view.hpp"
#include "camera/capture.hpp"
#include "jpeg/exif.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "net/fake_netcam.hpp"
#include "net/mdns.hpp"
#include "net/net_cams.hpp"
#include "net/net_camera.hpp"
#include "net/v4l2_router.hpp"
#include "scenes/fileops.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <thread>

using namespace vhs;
using namespace vhs::net;

namespace {

const char *const kTok = "vhs-netfind-TOKEN-9d2e4a10";

/* ---- packets as the camera's responder builds them ------------------------------------------------------------------ */

struct Pkt {
    std::vector<std::uint8_t> b;
    std::map<std::string, std::uint16_t> seen; /* name suffix -> offset (compression) */
    void u8(unsigned v) { b.push_back(static_cast<std::uint8_t>(v)); }
    void u16(unsigned v)
    {
        u8(v >> 8);
        u8(v & 0xff);
    }
    void u32(std::uint32_t v)
    {
        u16(v >> 16);
        u16(v & 0xffff);
    }
    void name(const std::vector<std::string> &labels)
    {
        for (std::size_t i = 0; i < labels.size(); ++i) {
            std::string suffix;
            for (std::size_t k = i; k < labels.size(); ++k) suffix += labels[k] + ".";
            auto it = seen.find(suffix);
            if (it != seen.end()) {
                u16(0xc000 | it->second);
                return;
            }
            if (b.size() < 0x3fff) seen[suffix] = static_cast<std::uint16_t>(b.size());
            u8(labels[i].size());
            b.insert(b.end(), labels[i].begin(), labels[i].end());
        }
        u8(0);
    }
    /* a record whose rdata `fill` writes (its length filled in after) */
    void rr(const std::vector<std::string> &owner, unsigned type, const std::function<void()> &fill, unsigned cls = 0x8001)
    {
        name(owner);
        u16(type);
        u16(cls);
        u32(4500);
        const std::size_t at = b.size();
        u16(0);
        fill();
        const std::size_t len = b.size() - at - 2;
        b[at] = static_cast<std::uint8_t>(len >> 8);
        b[at + 1] = static_cast<std::uint8_t>(len & 0xff);
    }
};

const std::vector<std::string> kSvc = {"_vhs-cam", "_tcp", "local"};

std::vector<std::string> inst(const std::string &n)
{
    return {n, "_vhs-cam", "_tcp", "local"};
}

struct Answer {
    std::string instance = "Garden cam", host = "vhs-cam-b2c3", id = "a1b2c3", mode = "wifi";
    std::uint32_t ip = 0xc0a80132; /* 192.168.1.50 */
    int port = 80;
    bool ptr = true, srv = true, txt = true, a = true, question = true;
};

std::vector<std::uint8_t> answer_packet(const Answer &o)
{
    Pkt p;
    p.u16(0);
    p.u16(0x8400); /* response, authoritative */
    p.u16(o.question ? 1 : 0);
    p.u16(o.ptr ? 1 : 0);
    p.u16(0);
    p.u16((o.srv ? 1 : 0) + (o.txt ? 1 : 0) + (o.a ? 1 : 0) + 1); /* and an AAAA, skipped */
    if (o.question) { /* a one-shot query's question, echoed */
        p.name(kSvc);
        p.u16(kDnsPtr);
        p.u16(1);
    }
    const std::vector<std::string> host = {o.host, "local"};
    if (o.ptr) p.rr(kSvc, kDnsPtr, [&] { p.name(inst(o.instance)); }, 1);
    if (o.srv)
        p.rr(inst(o.instance), kDnsSrv, [&] {
            p.u16(0);
            p.u16(0);
            p.u16(o.port);
            p.name(host);
        });
    if (o.txt)
        p.rr(inst(o.instance), kDnsTxt, [&] {
            for (const std::string &t : {"id=" + o.id, "name=" + o.instance, std::string("fw=0.1.0"), std::string("sensor=OV3660"),
                                         "mode=" + o.mode, std::string("proto=1"), std::string("flag")}) {
                p.u8(t.size());
                p.b.insert(p.b.end(), t.begin(), t.end());
            }
        });
    if (o.a) p.rr(host, kDnsA, [&] { p.u32(o.ip); });
    p.rr(host, kDnsAaaa, [&] {
        for (int i = 0; i < 16; ++i) p.u8(i == 15 ? 1 : 0);
    });
    return p.b;
}

std::vector<MdnsService> services_of(const std::vector<std::uint8_t> &pkt, std::uint32_t from = 0)
{
    std::vector<DnsRecord> recs;
    parse_mdns_answer(pkt.data(), pkt.size(), recs);
    std::vector<MdnsService> out;
    collect_services(recs, kVhsCamService, from, out);
    return out;
}

void parser()
{
    /* the query: one PTR question with the QU bit */
    const std::vector<std::uint8_t> q = mdns_query(kVhsCamService, true, 0);
    const std::string want = std::string("\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00", 12) + "\x08_vhs-cam\x04_tcp\x05local" +
                             std::string("\x00\x00\x0c\x80\x01", 5);
    CHECK_EQ(std::string(q.begin(), q.end()), want);
    std::vector<DnsRecord> recs;
    CHECK(!parse_mdns_answer(q.data(), q.size(), recs)); /* a query is not an answer */

    /* the whole answer */
    const std::vector<std::uint8_t> pkt = answer_packet(Answer());
    recs.clear();
    CHECK(parse_mdns_answer(pkt.data(), pkt.size(), recs));
    CHECK_EQ(recs.size(), std::size_t(5));
    std::vector<MdnsService> s = services_of(pkt);
    CHECK_EQ(s.size(), std::size_t(1));
    if (s.size() == 1) {
        CHECK_EQ(s[0].instance, std::string("Garden cam"));
        CHECK_EQ(s[0].host, std::string("vhs-cam-b2c3"));
        CHECK_EQ(s[0].port, 80);
        CHECK_EQ(s[0].address, std::string("192.168.1.50"));
        CHECK_EQ(s[0].txt_value("id"), std::string("a1b2c3"));
        CHECK_EQ(s[0].txt_value("ID"), std::string("a1b2c3"));
        CHECK_EQ(s[0].txt_value("mode"), std::string("wifi"));
        CHECK_EQ(s[0].txt_value("flag"), std::string());
        CHECK_EQ(s[0].txt_value("none"), std::string());
    }
    /* no A record: the sender's address */
    Answer na;
    na.a = false;
    s = services_of(answer_packet(na), 0x0a2c0001);
    CHECK(s.size() == 1 && s[0].address == "10.44.0.1");
    /* PTR and TXT in one packet, SRV and A in the next: merged (the A record wins over the sender) */
    Answer p1;
    p1.srv = p1.a = false;
    Answer p2;
    p2.ptr = p2.txt = false;
    p2.ip = 0xc0a80133;
    std::vector<DnsRecord> r1, r2;
    const std::vector<std::uint8_t> b1 = answer_packet(p1), b2 = answer_packet(p2);
    CHECK(parse_mdns_answer(b1.data(), b1.size(), r1));
    CHECK(parse_mdns_answer(b2.data(), b2.size(), r2));
    std::vector<MdnsService> m;
    collect_services(r1, kVhsCamService, 0x0a000005, m);
    CHECK(m.size() == 1 && m[0].port == 80 && m[0].address == "10.0.0.5"); /* TXT only: port 80, the sender */
    collect_services(r2, kVhsCamService, 0x0a000005, m);
    CHECK(m.size() == 1 && m[0].address == "192.168.1.51" && m[0].host == "vhs-cam-b2c3" && m[0].txt_value("id") == "a1b2c3");
    /* two cameras in one search, another service ignored, the name's case ignored */
    Answer two;
    two.instance = "Porch";
    two.id = "0a0b0c";
    two.mode = "ap";
    two.ip = 0x0a2c0001;
    std::vector<MdnsService> all = services_of(pkt);
    std::vector<DnsRecord> rr;
    const std::vector<std::uint8_t> bt = answer_packet(two);
    parse_mdns_answer(bt.data(), bt.size(), rr);
    collect_services(rr, "_VHS-CAM._TCP.LOCAL", 0, all);
    CHECK_EQ(all.size(), std::size_t(2));
    std::vector<MdnsService> http;
    collect_services(rr, "_http._tcp.local", 0, http);
    CHECK(http.empty());
    /* only a PTR: nothing to connect to */
    Answer bare;
    bare.srv = bare.txt = bare.a = false;
    CHECK(services_of(answer_packet(bare)).empty());

    /* damaged packets: every truncation, flipped bytes, a pointer loop, a forward pointer: never a crash */
    int bad = 0;
    for (std::size_t n = 0; n < pkt.size(); ++n) {
        std::vector<DnsRecord> out;
        if (!parse_mdns_answer(pkt.data(), n, out)) ++bad;
        std::vector<MdnsService> sv;
        collect_services(out, kVhsCamService, 0, sv);
    }
    CHECK(bad >= static_cast<int>(pkt.size()) - 1);
    std::uint32_t seed = 12345;
    for (int round = 0; round < 2000; ++round) {
        std::vector<std::uint8_t> x = pkt;
        for (int k = 0; k < 3; ++k) {
            seed = seed * 1103515245u + 12345u;
            x[(seed >> 8) % x.size()] = static_cast<std::uint8_t>(seed >> 24);
        }
        std::vector<DnsRecord> out;
        parse_mdns_answer(x.data(), x.size(), out);
        std::vector<MdnsService> sv;
        collect_services(out, kVhsCamService, 0, sv);
    }
    std::vector<std::uint8_t> loop = {0, 0, 0x84, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0xc0, 12, 0, 12, 0, 1, 0, 0, 0, 1, 0, 0};
    recs.clear();
    CHECK(!parse_mdns_answer(loop.data(), loop.size(), recs));
    std::vector<std::uint8_t> fwd = {0, 0, 0x84, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0xc0, 40, 0, 12, 0, 1, 0, 0, 0, 1, 0, 0};
    CHECK(!parse_mdns_answer(fwd.data(), fwd.size(), recs));
    CHECK(!parse_mdns_answer(nullptr, 0, recs));
    std::uint32_t a = 0;
    CHECK(parse_ipv4("10.44.0.1", a) && a == 0x0a2c0001);
    CHECK(!parse_ipv4("10.44.0", a));
    CHECK_EQ(ipv4_text(0xc0a80132), std::string("192.168.1.50"));
}

/* a responder on 127.0.0.1 that answers our query by unicast, as the camera does a one-shot query */
struct FakeResponder {
    int fd = -1, port = 0;
    std::atomic<bool> stop{false};
    std::atomic<int> queries{0};
    std::thread th;
    Answer ans;
    bool start()
    {
        fd = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        struct sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (fd < 0 || ::bind(fd, reinterpret_cast<struct sockaddr *>(&a), sizeof(a)) != 0) return false;
        socklen_t l = sizeof(a);
        ::getsockname(fd, reinterpret_cast<struct sockaddr *>(&a), &l);
        port = ntohs(a.sin_port);
        th = std::thread([this] {
            std::vector<std::uint8_t> buf(2048);
            while (!stop.load()) {
                struct pollfd p = {fd, POLLIN, 0};
                if (::poll(&p, 1, 50) <= 0) continue;
                struct sockaddr_in from{};
                socklen_t fl = sizeof(from);
                const ssize_t n = ::recvfrom(fd, buf.data(), buf.size(), 0, reinterpret_cast<struct sockaddr *>(&from), &fl);
                if (n < 12 || (buf[2] & 0x80)) continue;
                ++queries;
                const std::vector<std::uint8_t> out = answer_packet(ans);
                ::sendto(fd, out.data(), out.size(), 0, reinterpret_cast<struct sockaddr *>(&from), fl);
                ::sendto(fd, "\x01\x02", 2, 0, reinterpret_cast<struct sockaddr *>(&from), fl); /* noise */
            }
        });
        return true;
    }
    ~FakeResponder()
    {
        stop = true;
        if (th.joinable()) th.join();
        if (fd >= 0) ::close(fd);
    }
};

void browse_socket()
{
    FakeResponder r;
    CHECK(r.start());
    MdnsBrowseOptions o;
    o.targets = {{"127.0.0.1", r.port}};
    o.wait_ms = 400;
    o.resend_ms = 150;
    const auto t0 = std::chrono::steady_clock::now();
    const MdnsBrowseResult res = mdns_browse(o);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK(ms >= 390 && ms < 1500);
    CHECK(res.error.empty());
    CHECK_EQ(res.sent, 2); /* the query, and once more */
    CHECK_EQ(r.queries.load(), 2);
    CHECK(res.packets >= 2);
    CHECK(res.bad >= 1); /* the noise */
    CHECK_EQ(res.services.size(), std::size_t(1)); /* the same camera twice: one row */
    if (!res.services.empty()) CHECK_EQ(res.services[0].address, std::string("192.168.1.50"));
    /* nobody answers: nothing, after the wait */
    MdnsBrowseOptions none;
    none.targets = {{"127.0.0.1", 9}};
    none.wait_ms = 200;
    none.resend_ms = 0;
    const MdnsBrowseResult e = mdns_browse(none);
    CHECK(e.services.empty());
    CHECK_EQ(e.sent, 1);
    MdnsBrowseOptions bad;
    bad.targets = {{"not an address", 1}};
    bad.wait_ms = 50;
    CHECK_EQ(mdns_browse(bad).error, std::string("not sent"));
}

/* ---- the row states, against the fake camera ------------------------------------------------------------------- */

FakeNetcamOptions fake_opts()
{
    FakeNetcamOptions o;
    o.token = kTok;
    o.name = "Fake cam";
    return o;
}

SavedNetCam saved_of(const FakeNetcam &f, const std::string &address = "127.0.0.1")
{
    SavedNetCam c;
    c.id = f.options().id;
    c.name = "Garden cam";
    c.address = address;
    c.port = f.port();
    c.token = kTok;
    c.sensor = "OV3660";
    c.mode = "wifi";
    return c;
}

struct FakeMdns {
    std::mutex m;
    std::vector<MdnsService> s;
    std::atomic<int> calls{0};
};

NetCamsOptions quick_opts(std::shared_ptr<FakeMdns> found)
{
    NetCamsOptions o;
    o.browse = [found](const MdnsBrowseOptions &) {
        ++found->calls;
        MdnsBrowseResult r;
        std::lock_guard<std::mutex> lk(found->m);
        r.services = found->s;
        return r;
    };
    o.find_every_ms = 50;
    o.probe_watch_ms = 200;
    o.probe_idle_ms = 200;
    o.probe_timeout_ms = 500;
    o.mdns_fallback_ms = 0;
    return o;
}

bool net_until(NetCams &n, int ms, const std::function<bool()> &pred)
{
    return wait_for(ms, [&] {
        n.step(mono_ms());
        return pred();
    });
}

MdnsService service_at(const FakeNetcam &f, const std::string &address)
{
    MdnsService s;
    s.instance = "Fake cam";
    s.host = "vhs-cam-b2c3";
    s.port = f.port();
    s.address = address;
    s.txt = {{"id", f.options().id}, {"name", "Fake cam"}, {"mode", "wifi"}};
    return s;
}

void row_states()
{
    const std::string dir = make_temp_dir("netfind");
    FakeNetcam f(fake_opts());
    CHECK(f.start());
    auto mdns = std::make_shared<FakeMdns>();
    NetCams n(posix_file_ops(), quick_opts(mdns));
    n.load(dir + "/network-cameras.json");
    CHECK_EQ(n.store().put(saved_of(f)), 0);
    CHECK(n.state_of("net:a1b2c3") == NetRowState::Checking);
    CHECK(n.state_of("net:ffffff") == NetRowState::None);
    CHECK(net_until(n, 3000, [&] { return n.state_of("net:a1b2c3") == NetRowState::WiFi; }));
    std::vector<CameraEntry> e = n.entries();
    CHECK(e.size() == 1 && e[0].network && e[0].net == NetRowState::WiFi && e[0].bars == 4 && e[0].usable());
    CHECK(e.size() == 1 && e[0].path == "net:127.0.0.1:" + std::to_string(f.port()));
    NetCamPage p = n.page("net:a1b2c3");
    CHECK(p.found);
    CHECK_EQ(p.mode, std::string("wifi"));
    CHECK_EQ(p.rssi, -48);
    CHECK_EQ(p.bars, 4);
    CHECK_NEAR(p.temp, 45.5, 0.01);
    CHECK(!p.streaming);
    CHECK(p.quality == NetQuality::Normal && !p.quality_chosen); /* the camera's own 12 */
    CHECK(p.rate == NetRate::Fps15 && !p.rate_chosen);           /* the camera's own cap 15 */
    CHECK(!n.page("net:ffffff").found);
    const int gen = n.rows_gen();
    /* the token refused (the camera's token was made new): Refused */
    SavedNetCam c = saved_of(f);
    c.token = "an-old-token";
    CHECK_EQ(n.store().put(c), 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100)); /* past the camera's rate limit */
    CHECK(net_until(n, 3000, [&] { return n.state_of("net:a1b2c3") == NetRowState::Refused; }));
    CHECK(n.rows_gen() > gen);
    /* the user's quality and rate: the camera runs others, the next check sends them again */
    c = saved_of(f);
    c.have_quality = true;
    c.quality = NetQuality::Low;
    c.have_rate = true;
    c.rate = NetRate::Fps5;
    CHECK_EQ(n.store().put(c), 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    CHECK(net_until(n, 3000, [&] { return f.setting_quality() == 15 && f.setting_fps_cap() == 5; }));
    CHECK(net_until(n, 3000, [&] { return n.state_of("net:a1b2c3") == NetRowState::WiFi; }));
    /* away: nothing at its address, and mDNS does not know it */
    c = saved_of(f, "127.0.0.2"); /* loopback too, nobody listens there */
    CHECK_EQ(n.store().put(c), 0);
    CHECK(net_until(n, 5000, [&] { return n.state_of("net:a1b2c3") == NetRowState::NotReachable; }));
    CHECK(!n.entries().empty() && !n.entries()[0].usable());
    /* mDNS finds it elsewhere: reached there, the new address saved */
    const int calls = mdns->calls.load();
    {
        std::lock_guard<std::mutex> lk(mdns->m);
        mdns->s = {service_at(f, "127.0.0.1")};
    }
    CHECK(net_until(n, 5000, [&] { return n.state_of("net:a1b2c3") == NetRowState::WiFi; }));
    CHECK(mdns->calls.load() > calls);
    SavedNetCam got;
    CHECK(n.store().get("a1b2c3", got) && got.address == "127.0.0.1");
    /* the camera off: NotReachable */
    {
        std::lock_guard<std::mutex> lk(mdns->m);
        mdns->s.clear();
    }
    f.stop();
    CHECK(net_until(n, 5000, [&] { return n.state_of("net:a1b2c3") == NetRowState::NotReachable; }));
    CHECK(n.probe_now("net:a1b2c3", 300) == NetRowState::NotReachable);
    CHECK(net_until(n, 5000, [&] { return n.idle(); }));
    rm_tree(dir);
}

/* a USB finder stand-in */
class StubUsb final : public CameraFinder {
public:
    bool present = true;
    std::string pref;
    bool find(CameraRef &out) override
    {
        if (!present) return false;
        out = CameraRef();
        out.path = "/dev/video0";
        out.id.vid = "a108";
        out.id.pid = "2240";
        out.id.serial = "S";
        out.id.product = "UGREEN FineCam";
        return true;
    }
    void prefer(const std::string &k) override { pref = k; }
    std::vector<CameraEntry> list() override
    {
        std::vector<CameraEntry> l;
        if (!present) return l;
        CameraEntry e;
        e.key = "a108:2240:S";
        e.name = e.label = "UGREEN FineCam";
        e.path = "/dev/video0";
        l.push_back(e);
        return l;
    }
};

void composite()
{
    const std::string dir = make_temp_dir("netfind");
    FakeNetcam f(fake_opts());
    CHECK(f.start());
    auto mdns = std::make_shared<FakeMdns>();
    NetCamsOptions o = quick_opts(mdns);
    o.probe_idle_ms = 600000; /* no background checks: the finder's own */
    NetCams n(posix_file_ops(), o);
    n.load(dir + "/network-cameras.json");
    NetRouter router;
    n.set_router(&router);
    CHECK_EQ(n.store().put(saved_of(f)), 0);
    StubUsb *usb = new StubUsb();
    std::unique_ptr<CameraFinder> finder = make_composite_finder(std::unique_ptr<CameraFinder>(usb), n, 800);
    /* no preference: the USB camera */
    CameraRef r;
    CHECK(finder->find(r) && r.path == "/dev/video0" && !r.fallback);
    /* the list: USB first, then the network camera */
    std::vector<CameraEntry> l = finder->list();
    CHECK(l.size() == 2 && !l[0].network && l[1].network && l[1].key == "net:a1b2c3");
    /* remembered and answering: the network camera, registered with the router (with its token) */
    finder->prefer("net:a1b2c3");
    CHECK_EQ(usb->pref, std::string("net:a1b2c3"));
    CHECK(finder->find(r));
    CHECK_EQ(r.path, "net:127.0.0.1:" + std::to_string(f.port()));
    CHECK(!r.fallback);
    CHECK_EQ(r.id.model, std::string("XIAO ESP32S3 Sense OV3660"));
    NetCamera *cam = router.camera(r.path);
    CHECK(cam != nullptr);
    if (cam) {
        const int fd = router.open(r.path.c_str());
        CHECK(fd >= 0); /* the token works */
        if (fd >= 0) router.close(fd);
        CHECK_EQ(cam->identity().stable, std::string("net:a1b2c3"));
    }
    /* remembered, away, a USB camera there: the USB camera, marked as a fallback */
    f.stop();
    n.step(mono_ms());
    CHECK(net_until(n, 3000, [&] { return n.idle(); }));
    const auto t0 = std::chrono::steady_clock::now();
    CHECK(finder->find(r));
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK_EQ(r.path, std::string("/dev/video0"));
    CHECK(r.fallback);
    CHECK_EQ(r.wanted, std::string("net:a1b2c3"));
    CHECK(ms < 2500); /* the 1.5 s rule (0.8 s here), per address */
    /* remembered, away, no USB camera: the network camera all the same (its open says not reachable) */
    usb->present = false;
    CHECK(finder->find(r) && r.path.compare(0, 4, "net:") == 0);
    /* nothing remembered, no USB camera: a network camera last reached, else none */
    finder->prefer("");
    CHECK(!finder->find(r)); /* the only one is not reachable now */
    FakeNetcam g(fake_opts());
    CHECK(g.start());
    CHECK_EQ(n.store().put(saved_of(g)), 0);
    CHECK(n.probe_now("net:a1b2c3", 500) == NetRowState::WiFi);
    CHECK(finder->find(r) && r.path == "net:127.0.0.1:" + std::to_string(g.port()));
    /* Forget: the file and the router's copy of the token go (the camera answers the router 401: EACCES) */
    CHECK(n.forget("net:a1b2c3") == NetResult::Ok);
    CHECK(n.forget("net:a1b2c3") == NetResult::Unknown);
    CHECK(!n.is_saved("net:a1b2c3"));
    CHECK(n.entries().empty());
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    const int fd = router.open(r.path.c_str());
    CHECK(fd < 0 && errno == EACCES);
    CHECK(!finder->find(r));
    g.stop();
    rm_tree(dir);
}

/* ---- the Controller end to end ------------------------------------------------------------------------------------ */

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
    auto none = std::make_shared<FakeMdns>();
    c.net_opt = quick_opts(none);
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

std::vector<std::uint8_t> read_bytes(const std::string &p)
{
    std::ifstream in(p, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void controller()
{
    if (!TurboJpeg::get().can_encode()) {
        SKIP("netfind controller: no libturbojpeg.so.0 (the fake camera's pictures)");
        return;
    }
    const std::string dir = make_temp_dir("netfind");
    FakeNetcamOptions fo = fake_opts();
    fo.fps_cap = 30; /* the small sizes at 30 fps: mode selection still asks for them (report 066 7.6, task V6) */
    FakeNetcam f(fo);
    CHECK(f.start());
    /* a saved network camera, remembered (settings.json camera_id) */
    CHECK(write_file(dir + "/settings.json", "{\"camera_id\":\"net:a1b2c3\",\"camera_name\":\"Garden cam\"}"));
    {
        NetCamStore s(posix_file_ops());
        s.load(dir + "/network-cameras.json");
        CHECK_EQ(s.put(saved_of(f)), 0);
    }
    {
        Controller ctl(ctl_config(dir));
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
        CHECK_EQ(s.camera_key, std::string("net:a1b2c3"));
        CHECK_EQ(s.camera, std::string("Garden cam"));
        CHECK(f.streaming());
        /* the pick list: the USB rows (the lone fake camera lists none), then the network camera with its state */
        ctl.refresh_cameras();
        std::vector<CameraEntry> cams = ctl.cameras();
        std::size_t usb_rows = 0;
        for (const CameraEntry &c : cams) usb_rows += c.network ? 0 : 1;
        CHECK_EQ(cams.size(), usb_rows + 1);
        CHECK(!cams.empty() && cams.back().network && cams.back().key == "net:a1b2c3");
        CHECK(step_until(ctl, 5000, [&](const Snapshot &) {
            const std::vector<CameraEntry> c = ctl.cameras();
            return !c.empty() && c.back().net == NetRowState::WiFi;
        }));
        const int usable = static_cast<int>(usb_rows) + 1;
        CHECK(step_until(ctl, 3000, [&](const Snapshot &x) { return x.cameras == usable; }));
        /* the page: live while it streams */
        CHECK(step_until(ctl, 4000, [&](const Snapshot &) { return ctl.net_page("net:a1b2c3").fps > 0; }));
        const NetCamPage pg = ctl.net_page("net:a1b2c3");
        CHECK(pg.streaming);
        CHECK(pg.mbps > 0);
        /* a photo: EXIF Make and Model are the maker's and the board's, not the name */
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        ctl.shutter(mono_ms());
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.photos_saved == 1; }, &s));
        const std::vector<std::uint8_t> jpg = read_bytes(dir + "/VHS/" + s.last_photo);
        ExifFields e;
        CHECK(exif_parse(jpg.data(), jpg.size(), e));
        CHECK_EQ(e.make, std::string("Seeed Studio"));
        CHECK_EQ(e.model, std::string("XIAO ESP32S3 Sense OV3660"));
        /* rename: the list, the remembered name */
        CHECK(ctl.net_rename("net:a1b2c3", "Back yard") == NetResult::Ok);
        cams = ctl.cameras();
        CHECK(!cams.empty() && cams.back().label == "Back yard");
        CHECK_EQ(ctl.settings().camera_name, std::string("Back yard"));
        /* Forget the camera in use while recording: refused; then forgotten, the USB camera takes over */
        CHECK(ctl.net_forget("net:ffffff") == NetResult::Unknown);
        ctl.record(mono_ms());
        CHECK(step_until(ctl, 3000, [&](const Snapshot &) { return ctl.recording(); }));
        if (ctl.recording()) {
            CHECK(ctl.net_forget("net:a1b2c3") == NetResult::Busy);
            ctl.record(mono_ms());
            CHECK(step_until(ctl, 8000, [&](const Snapshot &x) { return !ctl.recording() && !x.recording; }));
        }
        CHECK(ctl.net_forget("net:a1b2c3") == NetResult::Ok);
        CHECK(ctl.settings().camera_id != "net:a1b2c3");
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) {
            return x.state == CamState::Streaming && !x.camera_key.empty() && x.camera_key.compare(0, 4, "net:") != 0;
        }, &s));
        CHECK_EQ(ctl.cameras().size(), usb_rows);
        CHECK(step_until(ctl, 3000, [&](const Snapshot &x) { return x.cameras == usable - 1; }));
        ctl.stop();
    }
    {
        /* the Controller here is read-only (persist false): Forget acted in memory, the file is as it was (the store's
         * own test covers the token leaving the file) */
        NetCamStore s(posix_file_ops());
        s.load(dir + "/network-cameras.json");
        CHECK(s.has("a1b2c3")); /* persist = false */
    }
    f.stop();
    rm_tree(dir);
}

/* step_until, and every toast seen on the way */
bool step_toasts(Controller &ctl, int ms, const std::function<bool(const Snapshot &)> &pred, std::vector<std::string> &toasts,
                 Snapshot *last = nullptr)
{
    return step_until(ctl, ms, [&](const Snapshot &x) {
        if (!x.notice.text.empty() && (toasts.empty() || toasts.back() != x.notice.text)) toasts.push_back(x.notice.text);
        return pred(x);
    }, last);
}

bool any_has(const std::vector<std::string> &v, const std::string &part)
{
    for (const std::string &t : v)
        if (t.find(part) != std::string::npos) return true;
    return false;
}

/* 0.9.1 (the routerless board test, e10): the remembered network camera away at the start, VHS falls back to the USB camera
 * ("Garden cam is not reachable: using ..."); the camera comes back and is picked in the Camera list: its picture is live and
 * no toast says it is not reachable (the old camera's status, its fallback flag included, is not this switch's outcome) */
void pick_after_fallback()
{
    if (!TurboJpeg::get().can_encode()) {
        SKIP("netfind pick after fallback: no libturbojpeg.so.0 (the fake camera's pictures)");
        return;
    }
    const std::string dir = make_temp_dir("netfind");
    FakeNetcam f(fake_opts());
    CHECK(f.start());
    CHECK(write_file(dir + "/settings.json", "{\"camera_id\":\"net:a1b2c3\",\"camera_name\":\"Garden cam\"}"));
    {
        NetCamStore s(posix_file_ops());
        s.load(dir + "/network-cameras.json");
        CHECK_EQ(s.put(saved_of(f)), 0);
    }
    f.drop(3600000); /* away: its port refuses until back() */
    {
        Controller ctl(ctl_config(dir));
        ctl.start();
        Snapshot s;
        std::vector<std::string> toasts;
        CHECK(step_toasts(ctl, 8000, [](const Snapshot &x) {
            return x.state == CamState::Streaming && !x.camera_key.empty() && x.camera_key.compare(0, 4, "net:") != 0;
        }, toasts, &s));
        CHECK(step_toasts(ctl, 4000, [&](const Snapshot &) { return any_has(toasts, "Garden cam is not reachable: using "); }, toasts));
        CHECK(!f.streaming());
        /* the camera is back: its row says Wi-Fi again */
        f.back();
        ctl.refresh_cameras();
        CHECK(step_toasts(ctl, 8000, [&](const Snapshot &) {
            for (const CameraEntry &c : ctl.cameras())
                if (c.key == "net:a1b2c3") return c.net == NetRowState::WiFi;
            return false;
        }, toasts));
        /* the fallback's toast is over before the pick */
        CHECK(step_until(ctl, 15000, [](const Snapshot &x) { return x.notice.text.empty(); }));
        toasts.clear();
        CHECK(ctl.select_camera("net:a1b2c3"));
        CHECK(step_toasts(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.camera_key == "net:a1b2c3"; },
                          toasts, &s));
        const std::int64_t t0 = mono_ms();
        step_toasts(ctl, 3000, [&](const Snapshot &) { return mono_ms() - t0 > 1500; }, toasts, &s);
        CHECK(f.streaming());
        CHECK_EQ(s.camera_key, std::string("net:a1b2c3"));
        CHECK(!any_has(toasts, "not reachable"));
        CHECK(!any_has(toasts, "not plugged in"));
        CHECK_EQ(ctl.settings().camera_id, std::string("net:a1b2c3"));
        ctl.stop();
    }
    f.stop();
    rm_tree(dir);
}

/* 0.9.1: a camera on its own network (the routerless setup: /info active_mode "ap", rssi 0): no bars, the frames it skips never
 * make the Weak Wi-Fi toast, the journal says "camera network" without dBm; its microphone and the Format note say the camera
 * network */
void camera_network()
{
    if (!TurboJpeg::get().can_encode()) {
        SKIP("netfind camera network: no libturbojpeg.so.0 (the fake camera's pictures)");
        return;
    }
    const std::string dir = make_temp_dir("netfind");
    FakeNetcamOptions fo = fake_opts();
    fo.ap = true;
    FakeNetcam f(fo);
    CHECK(f.start());
    CHECK(write_file(dir + "/settings.json", "{\"camera_id\":\"net:a1b2c3\",\"camera_name\":\"Garden cam\"}"));
    {
        NetCamStore s(posix_file_ops());
        s.load(dir + "/network-cameras.json");
        SavedNetCam c = saved_of(f);
        c.mode = "ap";
        CHECK_EQ(s.put(c), 0);
    }
    {
        Controller ctl(ctl_config(dir));
        ctl.start();
        Snapshot s;
        std::vector<std::string> toasts;
        CHECK(step_toasts(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.camera_key == "net:a1b2c3"; },
                          toasts, &s));
        const std::int64_t t0 = mono_ms();
        CHECK(step_toasts(ctl, 4000, [](const Snapshot &x) { return x.net_ap; }, toasts, &s));
        CHECK(s.net);
        CHECK_EQ(s.net_bars, 0);
        /* past the stream's warm-up, the camera skips frames (the network slower than it) */
        step_toasts(ctl, 8000, [&](const Snapshot &) { return mono_ms() - t0 > 6000; }, toasts, &s);
        f.stall(1500, false); /* under the link's 3 s stall rule: the frames are skipped, the link stays */
        step_toasts(ctl, 8000, [&](const Snapshot &) { return mono_ms() - t0 > 10000; }, toasts, &s);
        CHECK(!any_has(toasts, "Weak Wi-Fi"));
        CHECK(s.net_ap);
        const std::vector<SoundChoice> rows = ctl.sound_choices();
        CHECK(!rows.empty() && rows[0].trail == "16 kHz - camera network");
        std::string name;
        NetInfo info;
        CHECK(ctl.net_format_info(name, info));
        CHECK_EQ(info.mode, std::string("ap"));
        CHECK(!info.sizes.empty());
        if (!info.sizes.empty())
            CHECK(net_rate_note(info, info.sizes[0].w, info.sizes[0].h).find("over the camera network") != std::string::npos);
        ctl.stop();
    }
    f.stop();
    rm_tree(dir);
}

} // namespace

void test_netfind()
{
    StderrToFile log;
    const bool capturing = log.begin("netfindlog");
    parser();
    browse_socket();
    row_states();
    composite();
    controller();
    pick_after_fallback();
    camera_network();
    const std::string text = capturing ? log.end() : std::string();
    if (capturing) std::fputs(text.c_str(), stderr);
    CHECK(capturing);
    /* 0.9.1: the camera network's skipped frames in the journal, without dBm, never "weak Wi-Fi" */
    if (TurboJpeg::get().can_encode()) CHECK(text.find("): camera network") != std::string::npos);
    CHECK(text.find("weak Wi-Fi") == std::string::npos);
    CHECK(text.find(kTok) == std::string::npos);
    CHECK(text.find("9d2e4a10") == std::string::npos);
}
