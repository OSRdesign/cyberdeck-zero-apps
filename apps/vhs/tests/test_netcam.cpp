/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group netcam (report 066 9.1, task V3): the network camera behind the V4l2Api seam against the fake camera
 * on 127.0.0.1. The errno map row by row (the table, then every row provoked through a real call), /info and /controls
 * into V4L2's lists, every V4L2 call NetCamera answers, the controls' round trip (and a change by someone else), the
 * hold (a stall, a drop: frames stop, then go on; the sound's gap), the faults (a drop past the hold, a restart, END,
 * a refused token, 409 within the hold, 400 / 503 refusals, a hang), the sound queue, the router and the finder, the
 * capture thread on a network camera (states, the size switch, the photo hold, sleep and wake, a loss and its return,
 * NoAccess and Busy), and 20 s recordings through the real recorder (MJPEG copy and x264) probed with ffprobe, the clap
 * in step. The whole group runs with stderr captured: the token must not be in it.
 */
#include "check.hpp"

#include "camera/capture.hpp"
#include "camera/fake_camera.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "net/cam_api.hpp"
#include "net/errno_map.hpp"
#include "net/fake_netcam.hpp"
#include "net/http_client.hpp"
#include "net/net_camera.hpp"
#include "net/v4l2_router.hpp"
#include "record/av_libs.hpp"
#include "record/recorder.hpp"
#include "scenes/fileops.hpp"

#include <linux/videodev2.h>
#include <poll.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <unistd.h>

using namespace vhs;
using namespace vhs::net;

namespace {

const char *const kTok = "vhs-netcam-TOKEN-7f3a9c21";

void nap(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

FakeNetcamOptions fake_opts()
{
    FakeNetcamOptions o;
    o.token = kTok;
    return o;
}

NetCamConfig cfg_for(const FakeNetcam &f, const std::string &token = kTok)
{
    NetCamConfig c;
    c.host = "127.0.0.1";
    c.port = f.port();
    c.token = token;
    c.expect_id = f.options().id;
    c.hold_ms = 1500;
    c.stall_ms = 500;
    c.retry_ms = 150;
    c.connect_timeout_ms = 500;
    c.hello_timeout_ms = 1500;
    c.info_timeout_ms = 1500;
    c.control_timeout_ms = 1500;
    return c;
}

/* the V4L2 calls of a capture loop, by hand */
struct Dev {
    V4l2Api &api;
    int fd = -1;
    std::vector<std::pair<void *, std::size_t>> maps;
    explicit Dev(V4l2Api &a) : api(a) {}

    int open(const std::string &p)
    {
        fd = api.open(p.c_str());
        return fd >= 0 ? 0 : errno;
    }
    int io(unsigned long req, void *arg) { return api.ioctl(fd, req, arg) == 0 ? 0 : errno; }
    int fmt(int w, int h)
    {
        v4l2_format f{};
        f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        f.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
        f.fmt.pix.width = static_cast<std::uint32_t>(w);
        f.fmt.pix.height = static_cast<std::uint32_t>(h);
        f.fmt.pix.field = V4L2_FIELD_ANY;
        return io(VIDIOC_S_FMT, &f);
    }
    int rate(int fps)
    {
        v4l2_streamparm p{};
        p.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        p.parm.capture.timeperframe.numerator = 1;
        p.parm.capture.timeperframe.denominator = static_cast<std::uint32_t>(fps);
        return io(VIDIOC_S_PARM, &p);
    }
    int bufs(int n)
    {
        v4l2_requestbuffers r{};
        r.count = static_cast<std::uint32_t>(n);
        r.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        r.memory = V4L2_MEMORY_MMAP;
        if (const int e = io(VIDIOC_REQBUFS, &r)) return e;
        for (std::uint32_t i = 0; i < r.count; ++i) {
            v4l2_buffer b{};
            b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            b.memory = V4L2_MEMORY_MMAP;
            b.index = i;
            if (const int e = io(VIDIOC_QUERYBUF, &b)) return e;
            void *p = api.map(b.length, fd, static_cast<off_t>(b.m.offset));
            if (!p) return errno;
            maps.emplace_back(p, b.length);
            if (const int e = io(VIDIOC_QBUF, &b)) return e;
        }
        return 0;
    }
    int on()
    {
        int t = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        return io(VIDIOC_STREAMON, &t);
    }
    int off()
    {
        int t = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        return io(VIDIOC_STREAMOFF, &t);
    }
    /* the next frame within ms: 0, or the errno (EAGAIN: none came) */
    int dq(v4l2_buffer &b, int ms, int *poll_flags = nullptr)
    {
        const std::int64_t end = mono_us() + static_cast<std::int64_t>(ms) * 1000;
        while (mono_us() < end) {
            const int pr = api.poll_in(fd, 50);
            if (poll_flags) *poll_flags = pr;
            if (pr < 0) return errno;
            if (pr == 0) continue;
            b = v4l2_buffer{};
            b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            b.memory = V4L2_MEMORY_MMAP;
            const int e = io(VIDIOC_DQBUF, &b);
            if (e != EAGAIN) return e;
            if (pr & POLLERR) return EAGAIN;
        }
        return EAGAIN;
    }
    int qbuf(v4l2_buffer &b) { return io(VIDIOC_QBUF, &b); }
    std::string data(const v4l2_buffer &b) const
    {
        return std::string(static_cast<const char *>(maps[b.index].first), b.bytesused);
    }
    void release()
    {
        for (auto &m : maps) api.unmap(m.first, m.second);
        maps.clear();
        v4l2_requestbuffers r{};
        r.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        r.memory = V4L2_MEMORY_MMAP;
        io(VIDIOC_REQBUFS, &r);
    }
    void close()
    {
        if (fd < 0) return;
        off();
        release();
        api.close(fd);
        fd = -1;
    }
    /* open, MJPEG w x h at fps, 4 buffers, STREAMON: 0 or the first errno */
    int stream(const std::string &path, int w, int h, int fps)
    {
        if (const int e = open(path)) return e;
        if (const int e = fmt(w, h)) return e;
        if (const int e = rate(fps)) return e;
        if (const int e = bufs(4)) return e;
        return on();
    }
};

bool jpeg_dims(const std::string &j, int &w, int &h)
{
    bool dht = false;
    return jpeg_peek(reinterpret_cast<const std::uint8_t *>(j.data()), j.size(), w, h, dht);
}

/* drains the sound queue */
std::vector<NetAudioChunk> drain(NetCamera &cam)
{
    std::vector<NetAudioChunk> v;
    NetAudioChunk c;
    while (cam.audio().pop(c, 0)) v.push_back(std::move(c));
    return v;
}

/* ---- the table -------------------------------------------------------------------------------------------------- */

void table()
{
    const NetErrnoRow *rows = net_errno_rows();
    std::set<std::string> names;
    for (std::size_t i = 0; i < kNetEventCount; ++i) {
        const NetErrnoRow &r = rows[i];
        CHECK_EQ(static_cast<int>(r.event), static_cast<int>(i));
        CHECK_EQ(net_errno(r.event), r.err);
        CHECK(&net_errno_row(r.event) == &r);
        CHECK(r.name && *r.name && r.calls && *r.calls && r.state && *r.state && r.meaning && *r.meaning);
        CHECK_EQ(std::string(net_event_name(r.event)), std::string(r.name));
        names.insert(r.name);
    }
    CHECK_EQ(names.size(), kNetEventCount);
    /* the errnos the capture thread acts on (capture.cpp) */
    CHECK_EQ(net_errno(NetEvent::Unreachable), ENOENT);     /* open: absent() */
    CHECK_EQ(net_errno(NetEvent::NotThisCamera), ENXIO);    /* open: absent() */
    CHECK_EQ(net_errno(NetEvent::Refused), EACCES);         /* open: NoAccess */
    CHECK_EQ(net_errno(NetEvent::Busy), EBUSY);             /* STREAMON: Busy */
    CHECK_EQ(net_errno(NetEvent::Held), 0);                 /* poll 0: a timeout, not a loss */
    for (NetEvent e : {NetEvent::Gone, NetEvent::Restarted, NetEvent::Ended, NetEvent::RefusedLater})
        CHECK_EQ(net_errno(e), ENODEV); /* DQBUF: lost() */
    /* the refusals */
    CHECK(refusal_event(401, "token_needed") == NetEvent::Refused);
    CHECK(refusal_event(403, "pairing_closed") == NetEvent::Refused);
    CHECK(refusal_event(429, "slow_down") == NetEvent::Refused);
    CHECK(refusal_event(409, "busy") == NetEvent::Busy);
    CHECK(refusal_event(409, "camera_busy") == NetEvent::Busy);
    CHECK(refusal_event(409, "recording_too_large") == NetEvent::Busy);
    CHECK(refusal_event(400, "size_unsupported") == NetEvent::BadOption);
    CHECK(refusal_event(400, "q") == NetEvent::BadOption);
    CHECK(refusal_event(503, "low_memory") == NetEvent::LowMemory);
    CHECK(refusal_event(503, "no_camera") == NetEvent::NoSensor);
    CHECK(refusal_event(500, "") == NetEvent::BadAnswer);
    CHECK(refusal_event(503, "other") == NetEvent::BadAnswer);
    CHECK(http_error_event(HttpError::Connect, false) == NetEvent::Unreachable);
    CHECK(http_error_event(HttpError::Timeout, false) == NetEvent::Unreachable);
    CHECK(http_error_event(HttpError::Resolve, false) == NetEvent::Unreachable);
    CHECK(http_error_event(HttpError::Connect, true) == NetEvent::StartUnreachable);
    CHECK(http_error_event(HttpError::Closed, true) == NetEvent::StartUnreachable);
    CHECK(http_error_event(HttpError::Timeout, true) == NetEvent::StartTimeout);
    CHECK(http_error_event(HttpError::Protocol, true) == NetEvent::BadAnswer);
}

/* ---- paths, /info, /controls ------------------------------------------------------------------------------------ */

void paths_and_lists()
{
    std::string host;
    int port = 0;
    CHECK_EQ(net_path("192.168.4.20", 80), std::string("net:192.168.4.20:80"));
    CHECK_EQ(net_path("fe80::1", 8080), std::string("net:[fe80::1]:8080"));
    CHECK(parse_net_path("net:192.168.4.20:8080", host, port) && host == "192.168.4.20" && port == 8080);
    CHECK(parse_net_path("net:vhs-cam.local", host, port) && host == "vhs-cam.local" && port == 80);
    CHECK(parse_net_path("net:[fe80::1]:81", host, port) && host == "fe80::1" && port == 81);
    CHECK(!parse_net_path("net:", host, port));
    CHECK(!parse_net_path("net:host:0", host, port));
    CHECK(!parse_net_path("net:host:99999", host, port));
    CHECK(!parse_net_path("net:host:8x", host, port));
    CHECK(!parse_net_path("net:user@host", host, port));
    CHECK(!parse_net_path("/dev/video0", host, port));
    CHECK(is_net_path("net:x") && !is_net_path("/dev/video0"));

    FakeNetcam fake(fake_opts());
    CHECK(fake.start());
    HttpRequest r;
    r.host = "127.0.0.1";
    r.port = fake.port();
    r.token = kTok;
    r.path = "/info";
    HttpResponse a;
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 200);
    NetInfo info;
    CHECK(parse_info(a.body, info));
    CHECK_EQ(info.id, std::string("a1b2c3"));
    CHECK_EQ(info.sizes.size(), static_cast<std::size_t>(9));
    CHECK_EQ(info.fps_cap, 15);
    CHECK(info.audio);
    const std::vector<CamMode> modes = info_modes(info);
    CHECK_EQ(modes.size(), static_cast<std::size_t>(9));
    CHECK(!modes.empty() && modes.front().w == 2048 && modes.back().w == 320); /* the largest first */
    for (const CamMode &m : modes) CHECK_EQ(m.fourcc, static_cast<std::uint32_t>(V4L2_PIX_FMT_MJPEG));
    CHECK_EQ(size_name_of(info, 1024, 768), std::string("XGA"));
    CHECK_EQ(size_name_of(info, 1000, 768), std::string());
    NetSize s{"XGA", 1024, 768, 27.8};
    CHECK(size_rates(s, 20) == (std::vector<int>{20, 15, 10, 5}));
    CHECK(size_rates(s, 0) == (std::vector<int>{27, 25, 20, 15, 10, 5}));
    NetSize q{"QXGA", 2048, 1536, 6.0};
    CHECK(size_rates(q, 20) == (std::vector<int>{6, 5}));
    NetSize n{"WXH", 800, 600, 0}; /* not measured */
    CHECK(size_rates(n, 0) == (std::vector<int>{30, 25, 20, 15, 10, 5}));
    CHECK(!parse_info("{}", info));
    CHECK(!parse_info("not json", info));

    r.path = "/controls";
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 200);
    std::vector<NetControl> ctls;
    CHECK(parse_controls(a.body, ctls));
    CHECK_EQ(ctls.size(), static_cast<std::size_t>(14)); /* 23 on the OV3660, the 9 VHS does not list left out */
    bool sorted = true;
    for (std::size_t i = 1; i < ctls.size(); ++i) sorted = sorted && ctls[i - 1].cid < ctls[i].cid;
    CHECK(sorted);
    auto find = [&](const char *k) -> const NetControl * {
        for (const NetControl &c : ctls)
            if (c.key == k) return &c;
        return nullptr;
    };
    const NetControl *b = find("brightness");
    CHECK(b && b->cid == V4L2_CID_BRIGHTNESS && b->min == -3 && b->max == 3 && b->type == V4L2_CTRL_TYPE_INTEGER);
    const NetControl *aec = find("aec");
    CHECK(aec && aec->cid == V4L2_CID_EXPOSURE_AUTO && aec->type == V4L2_CTRL_TYPE_MENU && aec->value == 3);
    const NetControl *ev = find("aec_value");
    CHECK(ev && ev->cid == V4L2_CID_EXPOSURE_ABSOLUTE && control_inactive(*ev, ctls)); /* automatic exposure on */
    const NetControl *gain = find("agc_gain");
    CHECK(gain && gain->cid == V4L2_CID_GAIN && control_inactive(*gain, ctls));
    const NetControl *wb = find("wb_mode");
    CHECK(wb && wb->type == V4L2_CTRL_TYPE_MENU && wb->menu.size() == 5 && wb->menu[2] == "Cloudy");
    CHECK(find("hmirror") && find("hmirror")->cid == V4L2_CID_HFLIP);
    CHECK(find("vflip") && find("vflip")->cid == V4L2_CID_VFLIP);
    CHECK(find("special_effect") && find("special_effect")->cid == V4L2_CID_COLORFX);
    CHECK(!find("colorbar") && !find("denoise"));
    int fw = 0;
    bool range = false;
    CHECK(aec && to_firmware_value(*aec, 1, fw, range) && fw == 0);
    CHECK(aec && to_firmware_value(*aec, 3, fw, range) && fw == 1);
    CHECK(aec && !to_firmware_value(*aec, 2, fw, range) && !range); /* not one of its menu's entries: EINVAL, as V4L2 */
    CHECK(b && !to_firmware_value(*b, 4, fw, range) && range);
    CHECK(b && to_firmware_value(*b, -3, fw, range) && fw == -3);
    CHECK_EQ(controls_body("brightness", -2), std::string("{\"brightness\":-2}"));
    /* an id a later firmware adds gets a private id, the same at every parse */
    const std::string extra =
        "{\"sensor\":\"X\",\"controls\":[{\"id\":\"new_thing\",\"name\":\"New\",\"kind\":\"number\",\"min\":0,\"max\":9,"
        "\"step\":1,\"default\":1,\"value\":2}]}";
    std::vector<NetControl> e1, e2;
    CHECK(parse_controls(extra, e1) && parse_controls(extra, e2) && e1.size() == 1 && e2.size() == 1);
    CHECK(!e1.empty() && e1[0].cid >= 0x00981a00u && e1[0].cid <= 0x00981affu && e1[0].cid == e2[0].cid);
    CHECK(!parse_controls("[]", e1));
}

/* ---- every V4L2 call -------------------------------------------------------------------------------------------- */

void v4l2_calls()
{
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    FakeNetcam fake(o);
    CHECK(fake.start());
    NetCamera cam(cfg_for(fake));
    CHECK_EQ(cam.path(), "net:127.0.0.1:" + std::to_string(fake.port()));
    CHECK(cam.status().link == NetLink::Closed);
    Dev d(cam);
    CHECK_EQ(d.open("/dev/video0"), ENOENT); /* not its path */
    CHECK_EQ(d.open(cam.path()), 0);
    CHECK(cam.owns_fd(d.fd));
    CHECK(cam.status().link == NetLink::Open);
    CHECK_EQ(cam.card(), std::string("Fake cam"));
    CHECK_EQ(cam.identity().stable, std::string("net:a1b2c3"));

    v4l2_capability cap{};
    CHECK_EQ(d.io(VIDIOC_QUERYCAP, &cap), 0);
    CHECK_EQ(std::string(reinterpret_cast<const char *>(cap.driver)), std::string("vhs-netcam"));
    CHECK_EQ(std::string(reinterpret_cast<const char *>(cap.card)), std::string("Fake cam"));
    CHECK((cap.device_caps & V4L2_CAP_VIDEO_CAPTURE) && (cap.device_caps & V4L2_CAP_STREAMING));
    v4l2_fmtdesc fd{};
    fd.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    CHECK_EQ(d.io(VIDIOC_ENUM_FMT, &fd), 0);
    CHECK_EQ(fd.pixelformat, static_cast<std::uint32_t>(V4L2_PIX_FMT_MJPEG));
    fd.index = 1;
    CHECK_EQ(d.io(VIDIOC_ENUM_FMT, &fd), EINVAL);
    int sizes = 0;
    for (std::uint32_t i = 0;; ++i) {
        v4l2_frmsizeenum s{};
        s.index = i;
        s.pixel_format = V4L2_PIX_FMT_MJPEG;
        if (d.io(VIDIOC_ENUM_FRAMESIZES, &s)) break;
        CHECK_EQ(s.type, static_cast<std::uint32_t>(V4L2_FRMSIZE_TYPE_DISCRETE));
        ++sizes;
    }
    CHECK_EQ(sizes, 9);
    std::vector<int> rates;
    for (std::uint32_t i = 0;; ++i) {
        v4l2_frmivalenum iv{};
        iv.index = i;
        iv.pixel_format = V4L2_PIX_FMT_MJPEG;
        iv.width = 320;
        iv.height = 240;
        if (d.io(VIDIOC_ENUM_FRAMEINTERVALS, &iv)) break;
        rates.push_back(static_cast<int>(iv.discrete.denominator / std::max(1u, iv.discrete.numerator)));
    }
    CHECK(rates == (std::vector<int>{15, 10, 5})); /* the camera's fps_cap 15 */
    v4l2_format f{};
    f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    f.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
    f.fmt.pix.width = 333;
    f.fmt.pix.height = 250;
    CHECK_EQ(d.io(VIDIOC_TRY_FMT, &f), 0);
    CHECK(f.fmt.pix.width == 320 && f.fmt.pix.height == 240); /* the nearest listed */
    CHECK_EQ(d.fmt(320, 240), 0);
    f = v4l2_format{};
    f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    CHECK_EQ(d.io(VIDIOC_G_FMT, &f), 0);
    CHECK(f.fmt.pix.width == 320 && f.fmt.pix.pixelformat == V4L2_PIX_FMT_MJPEG && f.fmt.pix.sizeimage > 320 * 240);
    CHECK_EQ(d.rate(10), 0);
    v4l2_streamparm p{};
    p.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    CHECK_EQ(d.io(VIDIOC_G_PARM, &p), 0);
    CHECK_EQ(p.parm.capture.timeperframe.denominator, 10u);
    /* another descriptor: it may ask, not take the stream */
    Dev d2(cam);
    CHECK_EQ(d2.open(cam.path()), 0);
    CHECK(d2.fd != d.fd && cam.owns_fd(d2.fd));
    CHECK_EQ(d2.io(VIDIOC_QUERYCAP, &cap), 0);
    CHECK_EQ(d2.fmt(320, 240), EBUSY);
    CHECK_EQ(d2.bufs(2), EBUSY);
    CHECK_EQ(d2.on(), EBUSY);
    CHECK_EQ(d.io(0xdead, &p), ENOTTY);
    CHECK_EQ(cam.ioctl(12345, VIDIOC_QUERYCAP, &cap), -1);
    CHECK_EQ(errno, EBADF);
    CHECK_EQ(d.on(), EINVAL); /* no buffers yet */
    CHECK_EQ(d.bufs(4), 0);
    CHECK_EQ(d.maps.size(), static_cast<std::size_t>(4));
    CHECK(cam.owns_map(d.maps[0].first));
    v4l2_buffer b{};
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    b.memory = V4L2_MEMORY_MMAP;
    CHECK_EQ(d.io(VIDIOC_DQBUF, &b), EINVAL); /* not streaming */
    CHECK_EQ(cam.poll_in(d.fd, 10), POLLERR);
    CHECK_EQ(d.fmt(640, 480), EBUSY); /* buffers exist */

    const int streams0 = fake.streams_started();
    const std::int64_t t_on = mono_us();
    CHECK_EQ(d.on(), 0);
    CHECK_EQ(fake.streams_started(), streams0 + 1);
    const std::string av = fake.last_path();
    CHECK(av.find("/av?") == 0 && av.find("size=QVGA") != std::string::npos && av.find("fps=10") != std::string::npos);
    CHECK(av.find("video=1") != std::string::npos && av.find("audio=1") != std::string::npos);
    CHECK(cam.status().link == NetLink::Streaming);
    CHECK_EQ(d.on(), 0); /* again: nothing */
    std::uint32_t last_seq = 0;
    std::int64_t last_ts = 0;
    bool good = true;
    for (int i = 0; i < 8; ++i) {
        int pf = 0;
        const int e = d.dq(b, 2000, &pf);
        CHECK_EQ(e, 0);
        if (e) break;
        CHECK(pf & POLLIN);
        const std::string j = d.data(b);
        int w = 0, h = 0;
        good = good && jpeg_dims(j, w, h) && w == 320 && h == 240 && !(b.flags & V4L2_BUF_FLAG_ERROR);
        std::uint64_t n = 0, t = 0;
        bool clap = false;
        good = good && FakeNetcam::frame_marker(j, n, t, clap);
        const std::int64_t ts = static_cast<std::int64_t>(b.timestamp.tv_sec) * 1000000 + b.timestamp.tv_usec;
        good = good && ts > t_on - 200000 && ts <= mono_us() + 1000; /* the camera's time on the deck's clock */
        if (i) good = good && b.sequence > last_seq && ts > last_ts;
        last_seq = b.sequence;
        last_ts = ts;
        CHECK_EQ(d.qbuf(b), 0);
    }
    CHECK(good);
    /* the size the camera sends is checked against S_FMT's: another one is flagged */
    fake.set_size("VGA");
    bool flagged = false;
    for (int i = 0; i < 10 && !flagged; ++i) {
        if (d.dq(b, 2000)) break;
        flagged = (b.flags & V4L2_BUF_FLAG_ERROR) != 0;
        d.qbuf(b);
    }
    CHECK(flagged);
    CHECK(cam.status().bad_size > 0);
    /* STREAMOFF: the stream closes, every buffer back */
    CHECK_EQ(d.off(), 0);
    CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    CHECK(cam.status().link == NetLink::Open);
    CHECK_EQ(cam.poll_in(d.fd, 10), POLLERR);
    /* a second STREAMON: a new /av, a new sound track */
    drain(cam);
    CHECK_EQ(d.fmt(320, 240), EBUSY); /* buffers still there */
    d.release();
    CHECK_EQ(d.fmt(320, 240), 0);
    CHECK_EQ(d.rate(15), 0);
    CHECK_EQ(d.bufs(4), 0);
    CHECK_EQ(d.on(), 0);
    CHECK_EQ(d.dq(b, 2000), 0);
    CHECK(wait_for(2000, [&] { return cam.audio().size() > 2; }));
    const std::vector<NetAudioChunk> ch = drain(cam);
    CHECK(!ch.empty() && ch.front().track == 2 && ch.front().track_pos == 0 && ch.front().rate == 16000);
    CHECK(cam.status().pcm_chunks > 0);
    CHECK_EQ(cam.status().streams, 2ull);
    /* close: the owner's stream ends with it */
    d2.close();
    d.close();
    CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    CHECK(cam.status().link == NetLink::Closed);
    CHECK_EQ(cam.close(d.fd), -1);
}

/* ---- the controls ----------------------------------------------------------------------------------------------- */

void controls()
{
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    FakeNetcam fake(o);
    CHECK(fake.start());
    NetCamera cam(cfg_for(fake));
    Dev d(cam);
    CHECK_EQ(d.open(cam.path()), 0);
    /* the list, as uvcvideo's: NEXT_CTRL walks it */
    std::vector<std::uint32_t> ids;
    v4l2_queryctrl q{};
    q.id = V4L2_CTRL_FLAG_NEXT_CTRL;
    while (d.io(VIDIOC_QUERYCTRL, &q) == 0) {
        ids.push_back(q.id);
        q.id |= V4L2_CTRL_FLAG_NEXT_CTRL;
    }
    CHECK_EQ(ids.size(), static_cast<std::size_t>(14));
    q = v4l2_queryctrl{};
    q.id = V4L2_CID_BRIGHTNESS;
    CHECK_EQ(d.io(VIDIOC_QUERYCTRL, &q), 0);
    CHECK(q.minimum == -3 && q.maximum == 3 && q.default_value == 0 && q.type == V4L2_CTRL_TYPE_INTEGER);
    CHECK_EQ(std::string(reinterpret_cast<const char *>(q.name)), std::string("Brightness"));
    q.id = V4L2_CID_EXPOSURE_ABSOLUTE;
    CHECK_EQ(d.io(VIDIOC_QUERYCTRL, &q), 0);
    CHECK(q.flags & V4L2_CTRL_FLAG_INACTIVE); /* while the exposure is automatic */
    q.id = V4L2_CID_ZOOM_ABSOLUTE;
    CHECK_EQ(d.io(VIDIOC_QUERYCTRL, &q), EINVAL);
    v4l2_querymenu m{};
    m.id = V4L2_CID_EXPOSURE_AUTO;
    m.index = 1;
    CHECK_EQ(d.io(VIDIOC_QUERYMENU, &m), 0);
    m.index = 2;
    CHECK_EQ(d.io(VIDIOC_QUERYMENU, &m), EINVAL); /* Shutter Priority: not this camera's */
    m.index = 3;
    CHECK_EQ(d.io(VIDIOC_QUERYMENU, &m), 0);
    m.id = 0x009a0914; /* white balance preset */
    m.index = 2;
    CHECK_EQ(d.io(VIDIOC_QUERYMENU, &m), 0);
    CHECK_EQ(std::string(reinterpret_cast<const char *>(m.name)), std::string("Cloudy"));
    v4l2_control c{};
    c.id = V4L2_CID_BRIGHTNESS;
    CHECK_EQ(d.io(VIDIOC_G_CTRL, &c), 0);
    CHECK_EQ(c.value, 0);
    /* the round trip: S_CTRL is a POST /controls, the camera's value follows, G_CTRL reads it back */
    const int posts = fake.control_posts();
    c.value = 2;
    CHECK_EQ(d.io(VIDIOC_S_CTRL, &c), 0);
    CHECK_EQ(fake.control_value("brightness"), 2);
    CHECK_EQ(fake.control_posts(), posts + 1);
    c.value = 0;
    CHECK_EQ(d.io(VIDIOC_G_CTRL, &c), 0);
    CHECK_EQ(c.value, 2);
    c.value = 7;
    CHECK_EQ(d.io(VIDIOC_S_CTRL, &c), ERANGE); /* checked here: no POST */
    CHECK_EQ(fake.control_posts(), posts + 1);
    CHECK(cam.status().last == NetEvent::ControlRange);
    c.id = V4L2_CID_EXPOSURE_AUTO;
    c.value = 1; /* manual */
    CHECK_EQ(d.io(VIDIOC_S_CTRL, &c), 0);
    CHECK_EQ(fake.control_value("aec"), 0);
    q = v4l2_queryctrl{};
    q.id = V4L2_CID_EXPOSURE_ABSOLUTE;
    CHECK_EQ(d.io(VIDIOC_QUERYCTRL, &q), 0);
    CHECK(!(q.flags & V4L2_CTRL_FLAG_INACTIVE)); /* now the exposure time is the user's */
    c.id = V4L2_CID_EXPOSURE_ABSOLUTE;
    c.value = 800;
    CHECK_EQ(d.io(VIDIOC_S_CTRL, &c), 0);
    CHECK_EQ(fake.control_value("aec_value"), 800);
    c.id = V4L2_CID_EXPOSURE_AUTO;
    c.value = 2; /* Shutter Priority: not in its menu */
    CHECK_EQ(d.io(VIDIOC_S_CTRL, &c), EINVAL);
    c.value = 3;
    CHECK_EQ(d.io(VIDIOC_S_CTRL, &c), 0);
    CHECK_EQ(fake.control_value("aec"), 1);
    c.id = V4L2_CID_HFLIP;
    c.value = 1;
    CHECK_EQ(d.io(VIDIOC_S_CTRL, &c), 0);
    CHECK_EQ(fake.control_value("hmirror"), 1);
    CHECK(cam.status().control_writes >= 5);
    /* someone else (the console, a browser) changes one while the stream runs: the EVENT updates the cache */
    CHECK(d.fmt(320, 240) == 0 && d.rate(15) == 0 && d.bufs(4) == 0 && d.on() == 0);
    CHECK(cam.status().link == NetLink::Streaming);
    fake.set_control("contrast", -2);
    CHECK(wait_for(3000, [&] {
        v4l2_control g{};
        g.id = V4L2_CID_CONTRAST;
        return d.io(VIDIOC_G_CTRL, &g) == 0 && g.value == -2;
    }));
    /* the camera's own refusal of a value: 400 bad_value is ERANGE too (the firmware's range may be narrower) */
    d.close();
    /* settings: the fake answers them as PROTOCOL.md says (V4's page uses them; NetCamera does not) */
    HttpRequest r;
    r.host = "127.0.0.1";
    r.port = fake.port();
    r.token = kTok;
    r.path = "/settings";
    HttpResponse a;
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 200);
    CHECK(a.body.find("\"fps_cap\":15") != std::string::npos);
    r.method = "POST";
    r.body = "{\"name\":\"Porch\",\"quality\":10,\"fps_cap\":20}";
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 200);
    CHECK_EQ(fake.setting_name(), std::string("Porch"));
    CHECK_EQ(fake.setting_quality(), 10);
    CHECK_EQ(fake.setting_fps_cap(), 20);
    r.body = "{\"ssid\":\"x\"}";
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 400 && a.body.find("usb_only") != std::string::npos);
    r.body = "{\"quality\":2}";
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 400);
    r.body = "{\"what\":1}";
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 400 && a.body.find("unknown_setting") != std::string::npos);
    r.path = "/controls";
    r.body = "{\"brightness\":1,\"nope\":1}";
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 400 && a.body.find("unknown_control") != std::string::npos);
    CHECK_EQ(fake.control_value("brightness"), 2); /* all or nothing */
    r.body = "{\"brightness\":9}";
    CHECK(http_fetch(r, a) == HttpError::None && a.status() == 400 && a.body.find("bad_value") != std::string::npos);
    r.token.clear();
    r.body = "{\"brightness\":1}";
    CHECK(http_fetch(r, a) == HttpError::None && (a.status() == 401 || a.status() == 429));
    /* the renamed camera: the next open reads it */
    Dev d3(cam);
    CHECK_EQ(d3.open(cam.path()), 0);
    CHECK_EQ(cam.card(), std::string("Porch"));
    d3.close();
}

/* ---- every row of the map, provoked ----------------------------------------------------------------------------- */

void rows_live()
{
    std::map<int, int> seen; /* event -> errno observed */
    auto note = [&](NetEvent e, int err, NetCamera &cam) {
        seen[static_cast<int>(e)] = err;
        CHECK_EQ(err, net_errno(e));
        const NetCamStatus s = cam.status();
        CHECK(s.any_event);
        if (s.last != e)
            std::fprintf(stderr, "netcam rows: %s observed, status says %s\n", net_event_name(e), net_event_name(s.last));
        CHECK(s.last == e);
    };
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    /* Unreachable: nothing listens */
    int dead_port = 0;
    {
        FakeNetcam gone(o);
        CHECK(gone.start());
        dead_port = gone.port();
        gone.stop();
        NetCamConfig c = cfg_for(gone);
        c.port = dead_port;
        NetCamera cam(c);
        Dev d(cam);
        note(NetEvent::Unreachable, d.open(cam.path()), cam);
    }
    FakeNetcam fake(o);
    CHECK(fake.start());
    { /* NotThisCamera */
        NetCamConfig c = cfg_for(fake);
        c.expect_id = "ffffff";
        NetCamera cam(c);
        Dev d(cam);
        note(NetEvent::NotThisCamera, d.open(cam.path()), cam);
    }
    { /* Refused at the open: another token */
        NetCamera cam(cfg_for(fake, "not-the-token"));
        Dev d(cam);
        note(NetEvent::Refused, d.open(cam.path()), cam);
    }
    nap(1100); /* past the camera's one-failure-a-second */
    auto started = [&](NetCamera &cam, Dev &d) {
        return d.open(cam.path()) == 0 && d.fmt(320, 240) == 0 && d.rate(15) == 0 && d.bufs(4) == 0;
    };
    struct Refusal {
        NetEvent e;
        int status;
        const char *code;
    };
    for (const Refusal &rf : {Refusal{NetEvent::Busy, 409, "camera_busy"}, Refusal{NetEvent::BadOption, 400, "size_unsupported"},
                              Refusal{NetEvent::LowMemory, 503, "low_memory"}, Refusal{NetEvent::NoSensor, 503, "no_camera"},
                              Refusal{NetEvent::BadAnswer, 500, "oops"}, Refusal{NetEvent::Refused, 401, "token_needed"}}) {
        NetCamera cam(cfg_for(fake));
        Dev d(cam);
        CHECK(started(cam, d));
        fake.refuse_av(rf.status, rf.code, 1);
        note(rf.e, d.on(), cam);
        CHECK_EQ(d.on(), 0); /* the next one goes */
        d.close();
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    { /* Busy: another client streams */
        HttpStream other;
        HttpRequest r;
        r.host = "127.0.0.1";
        r.port = fake.port();
        r.token = kTok;
        r.path = "/av?size=QVGA&video=1&audio=0";
        CHECK(other.open(r) && other.status() == 200);
        NetCamera cam(cfg_for(fake));
        Dev d(cam);
        CHECK(started(cam, d));
        note(NetEvent::Busy, d.on(), cam);
        other.close();
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    { /* a size the sensor does not make (an OV2640 lists up to UXGA) */
        FakeNetcamOptions o2 = o;
        o2.max_size = "UXGA";
        FakeNetcam small(o2);
        CHECK(small.start());
        NetCamera cam(cfg_for(small));
        Dev d(cam);
        CHECK_EQ(d.open(cam.path()), 0);
        v4l2_format f{};
        f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        f.fmt.pix.pixelformat = V4L2_PIX_FMT_MJPEG;
        f.fmt.pix.width = 2048;
        f.fmt.pix.height = 1536;
        CHECK_EQ(d.io(VIDIOC_TRY_FMT, &f), 0);
        CHECK_EQ(f.fmt.pix.width, 1600u); /* not listed: the largest it has */
    }
    { /* StartTimeout: the camera takes the connection and never answers */
        NetCamConfig c = cfg_for(fake);
        c.hello_timeout_ms = 500;
        NetCamera cam(c);
        Dev d(cam);
        CHECK(started(cam, d));
        fake.hang(true);
        const std::int64_t t0 = mono_us();
        note(NetEvent::StartTimeout, d.on(), cam);
        CHECK(mono_us() - t0 < 2000000);
        fake.hang(false);
        d.close();
    }
    { /* StartUnreachable and ControlFailed: it answered at the open, now nothing listens */
        FakeNetcam brief(o);
        CHECK(brief.start());
        NetCamera cam(cfg_for(brief));
        Dev d(cam);
        CHECK(started(cam, d));
        brief.stop();
        note(NetEvent::StartUnreachable, d.on(), cam);
        v4l2_control c{};
        c.id = V4L2_CID_BRIGHTNESS;
        c.value = 1;
        note(NetEvent::ControlFailed, d.io(VIDIOC_S_CTRL, &c), cam);
        c.value = 5;
        note(NetEvent::ControlRange, d.io(VIDIOC_S_CTRL, &c), cam);
        c.id = V4L2_CID_FOCUS_ABSOLUTE;
        note(NetEvent::ControlUnknown, d.io(VIDIOC_G_CTRL, &c), cam);
        d.close();
    }
    /* while streaming */
    auto streaming = [&](NetCamera &cam, Dev &d) {
        v4l2_buffer b{};
        return started(cam, d) && d.on() == 0 && d.dq(b, 2000) == 0 && d.qbuf(b) == 0;
    };
    { /* Held: the frames stop (Wi-Fi gone 1.5 s), DQBUF says "nothing yet", poll times out; then they go on */
        NetCamConfig c = cfg_for(fake);
        c.hold_ms = 4000;
        NetCamera cam(c);
        Dev d(cam);
        CHECK(streaming(cam, d));
        fake.drop(1500);
        CHECK(wait_for(1000, [&] { return cam.status().link == NetLink::Held; }));
        v4l2_buffer b{};
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        b.memory = V4L2_MEMORY_MMAP;
        int e = 0;
        for (int i = 0; i < 4 && e == 0; ++i) { /* buffers filled before the stall may still be there */
            e = d.io(VIDIOC_DQBUF, &b);
            if (e == 0) d.qbuf(b);
        }
        CHECK_EQ(e, EAGAIN);
        CHECK_EQ(cam.poll_in(d.fd, 50), 0);
        seen[static_cast<int>(NetEvent::Held)] = 0;
        CHECK(cam.status().last == NetEvent::Held);
        CHECK(cam.status().held_ms > 0);
        CHECK_EQ(cam.status().holds, 1ull);
        CHECK_EQ(d.dq(b, 5000), 0); /* back */
        d.qbuf(b);
        CHECK(cam.status().link == NetLink::Streaming);
        CHECK_EQ(cam.status().reconnects, 1ull);
        CHECK(cam.status().last_hold_ms >= 1300);
        /* a stall: nothing for 1.2 s on an open connection; given up after stall_ms, made again (the camera may answer
         * 409 busy until it notices: tried again within the hold) */
        fake.stall(1200);
        CHECK(wait_for(3000, [&] { return cam.status().holds == 2; }));
        CHECK(wait_for(4000, [&] { return cam.status().link == NetLink::Streaming && cam.status().reconnects == 2; }));
        CHECK_EQ(d.dq(b, 3000), 0);
        d.close();
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    auto lost = [&](NetEvent e, NetCamera &cam, Dev &d) {
        int pf = 0;
        v4l2_buffer b{};
        int err = 0;
        for (int i = 0; i < 100 && err == 0; ++i) {
            err = d.dq(b, 200, &pf);
            if (err == 0) d.qbuf(b);
            else if (err == EAGAIN) err = 0;
        }
        CHECK_EQ(pf & (POLLERR | POLLHUP), POLLERR | POLLHUP);
        note(e, err, cam);
        CHECK(cam.status().link == NetLink::Gone);
        CHECK_EQ(d.on(), ENODEV); /* every call, as an unplugged camera */
    };
    { /* Gone: still away after the hold */
        NetCamConfig c = cfg_for(fake);
        c.hold_ms = 600;
        NetCamera cam(c);
        Dev d(cam);
        CHECK(streaming(cam, d));
        const std::int64_t t0 = mono_us();
        fake.drop(2500);
        lost(NetEvent::Gone, cam, d);
        CHECK(mono_us() - t0 >= 500000 && mono_us() - t0 < 2400000);
        d.close();
        nap(2000);
        /* back again: the open reads /info, the stream starts */
        CHECK(streaming(cam, d));
        CHECK(cam.status().link == NetLink::Streaming);
        d.close();
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    { /* Restarted: a new boot id at the reconnect */
        NetCamera cam(cfg_for(fake));
        Dev d(cam);
        CHECK(streaming(cam, d));
        const std::string boot = cam.status().boot_id;
        fake.restart(300, false);
        lost(NetEvent::Restarted, cam, d);
        CHECK(fake.boot_id() != boot);
        d.close();
        nap(500); /* the restart's 0.3 s down */
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    { /* Ended: END (reboot) */
        NetCamera cam(cfg_for(fake));
        Dev d(cam);
        CHECK(streaming(cam, d));
        fake.restart(300, true);
        lost(NetEvent::Ended, cam, d);
        CHECK_EQ(cam.status().end_reason, std::string("reboot"));
        d.close();
        nap(500);
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    { /* Ended: END stop */
        NetCamera cam(cfg_for(fake));
        Dev d(cam);
        CHECK(streaming(cam, d));
        fake.end_stream("token_changed");
        lost(NetEvent::Ended, cam, d);
        CHECK_EQ(cam.status().end_reason, std::string("token_changed"));
        d.close();
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    { /* RefusedLater: the reconnect's token is refused (the camera was paired again) */
        NetCamera cam(cfg_for(fake));
        Dev d(cam);
        CHECK(streaming(cam, d));
        nap(1100);
        cam.set_token("an-old-token");
        fake.drop(0);
        lost(NetEvent::RefusedLater, cam, d);
        d.close();
        /* the next open: NoAccess (EACCES) */
        nap(1100);
        CHECK_EQ(d.open(cam.path()), EACCES);
        cam.set_token(kTok);
        CHECK_EQ(d.open(cam.path()), 0);
        d.close();
        CHECK(wait_for(3000, [&] { return !fake.streaming(); }));
    }
    for (std::size_t i = 0; i < kNetEventCount; ++i) {
        const bool hit = seen.count(static_cast<int>(i)) != 0;
        if (!hit) std::fprintf(stderr, "netcam rows: %s never provoked\n", net_errno_rows()[i].name);
        CHECK(hit);
    }
}

/* ---- the hold: a stall and a drop within it, the sound across it ------------------------------------------------ */

void hold_and_sound()
{
    /* the queue alone */
    NetAudioQueue q(3);
    auto chunk = [](std::uint64_t track, std::uint64_t pos, std::size_t n) {
        NetAudioChunk c;
        c.track = track;
        c.track_pos = pos;
        c.samples.assign(n, 1);
        return c;
    };
    for (int i = 0; i < 5; ++i) q.push(chunk(1, static_cast<std::uint64_t>(i) * 512, 512));
    CHECK_EQ(q.size(), static_cast<std::size_t>(3));
    CHECK_EQ(q.dropped(), 2ull);
    CHECK_EQ(q.pushed(), 5ull);
    NetAudioChunk c;
    CHECK(q.pop(c, 0));
    CHECK_EQ(c.track_pos, 1024ull);
    CHECK_EQ(c.gap, 1024ull); /* the two dropped ones, as a gap before it */
    CHECK(q.pop(c, 0) && c.gap == 0);
    CHECK(q.pop(c, 0) && !q.pop(c, 0));
    const std::int64_t t0 = mono_us();
    CHECK(!q.pop(c, 60));
    CHECK(mono_us() - t0 >= 50000);
    std::thread later([&] {
        nap(30);
        q.push(chunk(2, 0, 10));
    });
    CHECK(q.pop(c, 2000) && c.track == 2);
    later.join();
    q.push(chunk(2, 10, 10));
    q.clear();
    CHECK_EQ(q.size(), static_cast<std::size_t>(0));

    /* the live stream: a drop within the hold keeps the track, the outage is a gap, the positions go on */
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    FakeNetcam fake(o);
    CHECK(fake.start());
    NetCamConfig cfg = cfg_for(fake);
    cfg.hold_ms = 3000;
    NetCamera cam(cfg);
    Dev d(cam);
    CHECK_EQ(d.stream(cam.path(), 320, 240, 15), 0);
    v4l2_buffer b{};
    CHECK_EQ(d.dq(b, 2000), 0);
    d.qbuf(b);
    nap(500);
    std::vector<NetAudioChunk> before = drain(cam);
    CHECK(!before.empty());
    bool steady = !before.empty();
    for (std::size_t i = 1; i < before.size(); ++i)
        steady = steady && before[i].track_pos == before[i - 1].track_pos + before[i - 1].samples.size() &&
                 before[i].host_us > before[i - 1].host_us;
    CHECK(steady);
    const std::int64_t now = mono_us();
    CHECK(!before.empty() && before.back().host_us < now + 1000 && before.back().host_us > now - 1000000);
    std::uint32_t seq0 = b.sequence;
    fake.drop(400); /* Wi-Fi gone 0.4 s */
    CHECK(wait_for(2000, [&] { return cam.status().reconnects >= 1; }));
    CHECK_EQ(d.dq(b, 2000), 0);
    CHECK(b.sequence > seq0);
    d.qbuf(b);
    nap(400);
    std::vector<NetAudioChunk> after = drain(cam);
    std::vector<NetAudioChunk> all = before;
    all.insert(all.end(), after.begin(), after.end());
    std::uint64_t gaps = 0;
    bool cont = true;
    for (std::size_t i = 1; i < all.size(); ++i) {
        cont = cont && all[i].track == all[0].track &&
               all[i].track_pos == all[i - 1].track_pos + all[i - 1].samples.size() + all[i].gap;
        gaps += all[i].gap;
    }
    CHECK(cont);
    CHECK(gaps >= 16000 * 3 / 10 && gaps <= 16000 * 3); /* about the outage */
    std::fprintf(stderr, "netcam hold: drop of 0.4 s: a gap of %.3f s in the sound, held %lld ms\n",
                 static_cast<double>(gaps) / 16000.0, static_cast<long long>(cam.status().last_hold_ms));
    CHECK(cam.status().link == NetLink::Streaming);
    CHECK_EQ(cam.status().holds, 1ull);
    /* the hold the recorder asks for (7.7) */
    cam.set_hold_ms(10000);
    CHECK_EQ(cam.hold_ms(), 10000);
    d.close();
}

/* ---- the router and the finder ---------------------------------------------------------------------------------- */

void router()
{
    FakeOptions fo;
    fo.path = "/dev/video0";
    FakeCamera usb(fo);
    NetRouter rt(&usb);
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    FakeNetcam fake(o);
    CHECK(fake.start());
    NetCamera *cam = rt.add(cfg_for(fake));
    CHECK(cam != nullptr);
    CHECK(rt.add(cfg_for(fake)) == cam); /* the same address: the same camera */
    CHECK_EQ(rt.paths().size(), static_cast<std::size_t>(1));
    CHECK(rt.camera(cam->path()) == cam);
    /* a USB camera through the base, the network one by its path */
    Dev u(rt);
    CHECK_EQ(u.stream("/dev/video0", 1280, 720, 30), 0);
    Dev n(rt);
    CHECK_EQ(n.stream(cam->path(), 320, 240, 15), 0);
    CHECK(n.fd >= kNetFdBase && u.fd < kNetFdBase);
    v4l2_buffer b{};
    CHECK_EQ(u.dq(b, 2000), 0);
    u.qbuf(b);
    CHECK_EQ(n.dq(b, 2000), 0);
    int w = 0, h = 0;
    CHECK(jpeg_dims(n.data(b), w, h) && w == 320);
    n.qbuf(b);
    v4l2_capability cap{};
    CHECK_EQ(n.io(VIDIOC_QUERYCAP, &cap), 0);
    CHECK_EQ(std::string(reinterpret_cast<const char *>(cap.driver)), std::string("vhs-netcam"));
    CHECK_EQ(u.io(VIDIOC_QUERYCAP, &cap), 0);
    CHECK_EQ(std::string(reinterpret_cast<const char *>(cap.driver)), std::string("uvcvideo"));
    n.close(); /* its unmap is the camera's: never munmap() */
    u.close();
    CHECK_EQ(rt.ioctl(kNetFdBase + 999 * kNetFdSpan, VIDIOC_QUERYCAP, &cap), -1);
    CHECK_EQ(errno, EBADF);
    /* a path nobody registered opens without a token: EACCES */
    nap(1100);
    Dev x(rt);
    CHECK_EQ(x.open("net:127.0.0.1:" + std::to_string(fake.port())), 0); /* the registered one */
    x.close();
    Dev y(rt);
    CHECK_EQ(y.open("net:localhost:" + std::to_string(fake.port())), EACCES);
    CHECK_EQ(rt.paths().size(), static_cast<std::size_t>(2));
    CHECK_EQ(y.open("net:"), ENOENT);
    NetRouter bare;
    CHECK_EQ(bare.open("/dev/video0"), -1);
    CHECK_EQ(errno, ENOENT);
    /* the finder */
    std::unique_ptr<CameraFinder> f = make_net_finder(*cam);
    CameraRef ref;
    CHECK(f->find(ref));
    CHECK_EQ(ref.path, cam->path());
    CHECK_EQ(ref.id.stable_key(), std::string("net:a1b2c3"));
    CHECK(ref.id.known() && !ref.id.valid());
}

/* ---- the capture thread on a network camera --------------------------------------------------------------------- */

struct NetRig {
    explicit NetRig(FakeNetcamOptions o, const std::string &token = kTok) : fake(o)
    {
        CHECK(fake.start());
        cam = router.add(cfg_for(fake, token));
        finder = make_net_finder(*cam);
    }
    CaptureConfig config(const char *mode)
    {
        CaptureConfig c;
        c.api = &router;
        c.finder = finder.get();
        c.poll_ms = 50;
        c.retry_ms = 100;
        c.lost_retry_ms = 50;
        c.lost_hold_ms = 3000;
        c.back_window_ms = 6000;
        parse_mode(mode, c.want);
        return c;
    }
    FakeNetcam fake;
    NetRouter router;
    NetCamera *cam = nullptr;
    std::unique_ptr<CameraFinder> finder;
};

bool frame_w(LatestMailbox<Frame> &box, int want)
{
    if (!box.wait_take(100)) return false;
    const Frame &f = box.front();
    int w = 0, h = 0;
    bool dht = false;
    return jpeg_peek(f.data.data(), f.size, w, h, dht) && w == want;
}

void capture()
{
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    NetRig r(o);
    LatestMailbox<Frame> box;
    Capture cap(r.config("MJPG:320x240:15"), box);
    cap.start();
    CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
    CHECK(wait_for(4000, [&] { return cap.frames() >= 5; }));
    CaptureStatus st = cap.status();
    CHECK_EQ(mode_arg(st.mode), std::string("MJPG:320x240:15"));
    CHECK_EQ(st.card, std::string("Fake cam"));
    CHECK_EQ(st.key, std::string("net:a1b2c3"));
    CHECK_EQ(st.listed.size(), static_cast<std::size_t>(9));
    CHECK(st.listed.size() == 9 && st.listed[0].w == 2048 && st.listed[0].fps == (std::vector<int>{6, 5}));
    CHECK(r.fake.last_path().find("size=QVGA") != std::string::npos);
    CHECK(wait_for(2000, [&] { return frame_w(box, 320); }));
    /* the size switch: STREAMOFF, S_FMT, STREAMON: a new /av at the new size */
    const int s0 = r.fake.streams_started();
    ModeReq vga;
    parse_mode("MJPG:640x480:15", vga);
    cap.request_mode(vga);
    CHECK(wait_for(4000, [&] { return cap.status().mode.w == 640 && cap.status().state == CamState::Streaming; }));
    CHECK(wait_for(3000, [&] { return frame_w(box, 640); }));
    CHECK(r.fake.streams_started() > s0);
    CHECK(r.fake.last_path().find("size=VGA") != std::string::npos);
    CHECK_EQ(cap.status().gen, 2ull);
    /* the photo hold: a still at a larger size (UXGA, 12 fps here), then back */
    ModeReq big;
    parse_mode("MJPG:1600x1200:12", big);
    cap.hold_mode(big);
    cap.request_photo(big, 41);
    PhotoShot shot;
    CHECK(wait_for(6000, [&] { return cap.take_photo(shot); }));
    CHECK(shot.ok);
    CHECK_EQ(shot.id, 41ull);
    int w = 0, h = 0;
    bool dht = false;
    CHECK(jpeg_peek(shot.data.data(), shot.data.size(), w, h, dht) && w == 1600 && h == 1200);
    CHECK(r.fake.last_path().find("size=UXGA") != std::string::npos);
    cap.release_hold();
    CHECK(wait_for(4000, [&] { return cap.status().mode.w == 640 && cap.status().state == CamState::Streaming; }));
    /* sleep and wake (the time-lapse between shots): the stream stops, the camera stays open */
    const std::uint64_t g0 = cap.status().gen;
    cap.set_asleep(true);
    CHECK(wait_for(3000, [&] { return cap.status().asleep; }));
    CHECK(wait_for(3000, [&] { return !r.fake.streaming(); }));
    const std::uint64_t f0 = cap.frames();
    nap(400);
    CHECK(cap.frames() <= f0 + 1);
    CHECK(r.cam->status().link == NetLink::Open);
    cap.set_asleep(false);
    CHECK(wait_for(4000, [&] { return !cap.status().asleep && cap.frames() > f0 + 3; }));
    CHECK(cap.status().gen > g0);
    CHECK(r.fake.streaming());
    /* a drop within the hold: the capture thread sees a pause, not a loss */
    const std::uint64_t losses = cap.status().losses;
    const std::uint64_t f1 = cap.frames();
    r.fake.drop(300);
    CHECK(wait_for(4000, [&] { return r.cam->status().reconnects >= 1 && cap.frames() > f1 + 5; }));
    CHECK_EQ(cap.status().losses, losses);
    CHECK(cap.status().state == CamState::Streaming);
    /* past the hold: lost, then back when the camera answers again (a replug) */
    r.cam->set_hold_ms(300);
    r.fake.drop(1500);
    CHECK(wait_for(3000, [&] { return cap.status().losses == losses + 1; }));
    CHECK(wait_for(6000, [&] { return cap.status().state == CamState::Streaming; }));
    CHECK(wait_for(3000, [&] { return frame_w(box, 640); }));
    r.cam->set_hold_ms(1500);
    /* the camera restarts: lost, then back */
    r.fake.restart(200, true);
    CHECK(wait_for(3000, [&] { return cap.status().losses == losses + 2; }));
    CHECK(wait_for(6000, [&] { return cap.status().state == CamState::Streaming; }));
    cap.stop();
    CHECK(wait_for(3000, [&] { return !r.fake.streaming(); }));

    { /* NoAccess: the token is not taken */
        NetRig bad(o, "wrong-token");
        LatestMailbox<Frame> b2;
        Capture c2(bad.config("MJPG:320x240:15"), b2);
        c2.start();
        CHECK(wait_for(4000, [&] { return c2.status().state == CamState::NoAccess; }));
        c2.stop();
    }
    { /* Busy: the camera streams to someone else */
        NetRig busy(o);
        busy.fake.refuse_av(409, "camera_busy", -1);
        LatestMailbox<Frame> b3;
        Capture c3(busy.config("MJPG:320x240:15"), b3);
        c3.start();
        CHECK(wait_for(4000, [&] { return c3.status().state == CamState::Busy; }));
        busy.fake.refuse_av(0, "", 0);
        CHECK(wait_for(6000, [&] { return c3.status().state == CamState::Streaming; }));
        c3.stop();
    }
    { /* NoCamera: nothing answers */
        NetRig none(o);
        none.fake.stop();
        LatestMailbox<Frame> b4;
        Capture c4(none.config("MJPG:320x240:15"), b4);
        c4.start();
        CHECK(wait_for(4000, [&] { return c4.status().state == CamState::NoCamera; }));
        c4.stop();
    }
}

/* 0.9.0 (the board test: "Upside down" and Sharpness lost after a restart): the camera starts with its own vflip 1 and
 * sharpness 1; the user sets both to the default (0, which VHS does not save); VHS lets the camera go and opens it again: the
 * camera still has 0 (nothing was given back "as found"), and the next open reads 0 */
void controls_kept()
{
    FakeNetcamOptions o = fake_opts();
    o.real_jpeg = false;
    NetRig r(o);
    r.fake.set_control("vflip", 1);
    r.fake.set_control("sharpness", 1);
    auto extra = [](const CaptureStatus &st, std::uint32_t cid) {
        const ExtraCtl *e = st.basic.find_extra(cid);
        return e ? e->q.value : -1000;
    };
    {
        LatestMailbox<Frame> box;
        Capture cap(r.config("MJPG:320x240:15"), box);
        cap.start();
        CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming && cap.frames() >= 3; }));
        CHECK(wait_for(2000, [&] { return extra(cap.status(), V4L2_CID_VFLIP) == 1; }));
        cap.set_controls({{V4L2_CID_VFLIP, 0}, {kCidSharpness, 0}});
        CHECK(wait_for(3000, [&] { return r.fake.control_value("vflip") == 0 && r.fake.control_value("sharpness") == 0; }));
        cap.stop();
    }
    CHECK_EQ(r.fake.control_value("vflip"), 0);
    CHECK_EQ(r.fake.control_value("sharpness"), 0);
    {
        LatestMailbox<Frame> box;
        Capture cap(r.config("MJPG:320x240:15"), box);
        cap.start();
        CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming && cap.frames() >= 3; }));
        CHECK(wait_for(2000, [&] { return extra(cap.status(), V4L2_CID_VFLIP) == 0 && extra(cap.status(), kCidSharpness) == 0; }));
        cap.stop();
    }
    CHECK_EQ(r.fake.control_value("vflip"), 0);
    CHECK_EQ(r.fake.control_value("sharpness"), 0);
}

/* ---- 20 s through the real recorder ----------------------------------------------------------------------------- */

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

std::map<std::string, std::string> probe(const std::string &file, const char *sel)
{
    std::map<std::string, std::string> m;
    std::istringstream in(run_cmd(std::string("ffprobe -v error -select_streams ") + sel +
                                  " -count_packets -show_entries stream=codec_name,nb_read_packets,sample_rate,channels,"
                                  "width,height -of default=nw=1 '" + file + "' 2>&1"));
    std::string line;
    while (std::getline(in, line)) {
        const std::size_t eq = line.find('=');
        if (eq != std::string::npos) m[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return m;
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

struct RecTap final : FrameTap {
    Recorder *rec = nullptr;
    std::mutex m;
    std::int64_t first_ts = -1;
    std::vector<std::int64_t> claps;
    std::uint64_t n = 0;
    void tap_frame(const std::uint8_t *data, std::size_t len, std::int64_t ts_us, const ModeReq &) override
    {
        std::uint64_t fn = 0, t = 0;
        bool clap = false;
        const bool marked = FakeNetcam::frame_marker(std::string(reinterpret_cast<const char *>(data), len), fn, t, clap);
        {
            std::lock_guard<std::mutex> lk(m);
            if (first_ts < 0) first_ts = ts_us;
            if (marked && clap) claps.push_back(ts_us);
            ++n;
        }
        rec->push_video(data, len, ts_us);
    }
};

void record_run(const AvLibs &av, bool h264, bool probe_ok)
{
    FakeNetcamOptions o = fake_opts();
    o.fps_cap = 20;
    o.clap_every_ms = 2000;
    NetRig r(o);
    LatestMailbox<Frame> box;
    const char *mode = "MJPG:1024x768:20"; /* XGA, the firmware's default */
    Capture cap(r.config(mode), box);
    cap.start();
    CHECK(wait_for(5000, [&] { return cap.status().state == CamState::Streaming && cap.frames() >= 10; }));
    const std::string dir = make_temp_dir("netrec");
    RecorderConfig rc;
    rc.av = &av;
    rc.ops = &posix_file_ops();
    rc.folder = dir;
    rc.stem = h264 ? "net_h264" : "net_mjpeg";
    rc.video.codec = h264 ? VideoCodec::H264 : VideoCodec::Mjpeg;
    rc.video.w = 1024;
    rc.video.h = 768;
    rc.video.fps = 20;
    if (h264) {
        rc.enc.enc = EncKind::Software;
        rc.enc.ffname = "libx264";
        rc.enc.preset = "ultrafast";
        rc.enc.crf = 28;
    }
    rc.src = FrameSrc::Mjpeg;
    rc.audio_rate = 16000;
    rc.audio_channels = 1;
    rc.min_free_bytes = 0;
    rc.free_space = [] { return UINT64_MAX / 2; };
    rc.started_unix = 1765800000;
    Recorder rec(rc);
    rec.start();
    /* the sound: what V5 will do with the queue (clock pairs from the camera's time on the deck's clock) */
    std::atomic<bool> done{false};
    r.cam->audio().clear();
    std::thread snd([&] {
        NetAudioChunk c;
        bool first = true;
        std::uint64_t track = 0, base = 0;
        while (!done.load()) {
            if (!r.cam->audio().pop(c, 50)) continue;
            if (first) {
                track = c.track;
                base = c.track_pos;
                first = false;
            } else if (c.track != track) {
                continue;
            } else if (c.gap) {
                rec.audio_gap(c.gap);
            }
            rec.audio_clock(c.host_us * 1000, c.track_pos - base);
            rec.write(c.samples.data(), c.samples.size());
        }
    });
    RecTap tap;
    tap.rec = &rec;
    ModeReq m;
    parse_mode(mode, m);
    cap.set_tap(&tap, m);
    nap(20000);
    cap.clear_tap();
    nap(300);
    done = true;
    snd.join();
    rec.request_stop(RecStop::User);
    rec.join();
    cap.stop();
    const RecorderStatus st = rec.status();
    const char *tag = h264 ? "x264" : "MJPEG copy";
    std::fprintf(stderr, "netcam rec %s: %llu frames, %llu ring drops, %llu skipped, %llu gap samples, %lld ms\n", tag,
                 static_cast<unsigned long long>(st.frames), static_cast<unsigned long long>(st.ring_drops),
                 static_cast<unsigned long long>(st.skipped), static_cast<unsigned long long>(st.gap_frames),
                 static_cast<long long>(st.written_ms));
    CHECK(st.error.empty());
    CHECK(st.audio);
    CHECK(st.frames >= 360); /* 20 s at 20 fps, a little lost at most */
    CHECK_EQ(st.skipped, 0ull);
    CHECK(st.written_ms > 19000 && st.written_ms < 21500);
    CHECK_EQ(st.parts, 1);
    CHECK(!st.files.empty());
    if (st.files.empty() || !probe_ok) {
        rm_tree(dir);
        return;
    }
    const std::string f = st.files[0].find('/') == 0 ? st.files[0] : dir + "/" + st.files[0];
    auto v = probe(f, "v:0");
    auto a = probe(f, "a:0");
    CHECK_EQ(v["codec_name"], std::string(h264 ? "h264" : "mjpeg"));
    CHECK_EQ(v["width"], std::string("1024"));
    CHECK_EQ(v["height"], std::string("768"));
    CHECK(std::atoi(v["nb_read_packets"].c_str()) >= 360);
    CHECK_EQ(a["codec_name"], std::string("aac"));
    CHECK_EQ(a["sample_rate"], std::string("16000"));
    CHECK_EQ(a["channels"], std::string("1"));
    const double dur = std::atof(run_cmd("ffprobe -v error -show_entries format=duration -of default=nw=1:nk=1 '" + f + "'").c_str());
    CHECK(dur > 19.0 && dur < 21.5);
    /* the clap: the white frame's place in the file against the sound's burst */
    const std::vector<double> vp =
        numbers(run_cmd("ffprobe -v error -select_streams v -show_entries packet=pts_time -of csv=p=0 '" + f + "'"));
    const std::vector<double> af = numbers(run_cmd(
        "ffprobe -v error -select_streams a -show_entries frame=pts_time -of csv=p=0 '" + f + "' | head -1"));
    /* (the first decoded frame: an MP4's priming packet decodes to none, so not -read_intervals %+#1) */
    const std::string raw = run_cmd("ffmpeg -v error -i '" + f + "' -map 0:a -f s16le -ac 1 -");
    std::vector<std::int16_t> pcm(raw.size() / 2);
    if (!pcm.empty()) std::memcpy(pcm.data(), raw.data(), pcm.size() * 2);
    CHECK(!vp.empty() && !af.empty() && !pcm.empty());
    if (vp.empty() || af.empty() || pcm.empty()) {
        std::fprintf(stderr, "netcam rec %s: %zu video pts, %zu audio frames, %zu samples: %s kept\n", tag, vp.size(),
                     af.size(), pcm.size(), f.c_str());
        return;
    }
    const double v0 = *std::min_element(vp.begin(), vp.end());
    int matched = 0;
    double worst = 0;
    for (std::int64_t ts : tap.claps) {
        const double vt = v0 + static_cast<double>(ts - tap.first_ts) / 1e6;
        if (vt < 0.5 || vt > dur - 0.5) continue;
        const long from = static_cast<long>((vt - 0.3 - af.front()) * 16000);
        long at = -1;
        for (long i = std::max(0L, from); i < static_cast<long>(pcm.size()) && i < from + 16000 * 6 / 10; ++i)
            if (std::abs(static_cast<int>(pcm[static_cast<std::size_t>(i)])) > 15000) {
                at = i;
                break;
            }
        if (at < 0) continue;
        const double off = af.front() + static_cast<double>(at) / 16000.0 - vt;
        worst = std::max(worst, std::fabs(off));
        ++matched;
        std::fprintf(stderr, "netcam rec %s: clap at %.3f s: sound %+.1f ms\n", tag, vt, off * 1000);
    }
    CHECK(matched >= 7);
    CHECK(worst < 0.12); /* within a frame (50 ms) and an AAC frame (64 ms) */
    rm_tree(dir);
}

void recordings()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av) {
        SKIP(("netcam rec: no FFmpeg libraries on the build box (" + why + ")").c_str());
        return;
    }
    const bool probe_ok = have_tool("ffprobe") && have_tool("ffmpeg");
    if (!probe_ok) std::fprintf(stderr, "netcam rec: ffprobe / ffmpeg MISSING: the file checks are NOT run\n");
    record_run(*av, false, probe_ok);
    if (!TurboJpeg::get().can_encode()) {
        SKIP("netcam rec x264: no TurboJPEG (the fake's frames would not decode)");
        return;
    }
    record_run(*av, true, probe_ok);
}

struct StderrCapture {
    int saved = -1;
    std::string path;
    bool begin()
    {
        const std::string dir = make_temp_dir("netcamlog");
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

void test_netcam()
{
    StderrCapture log;
    const bool capturing = log.begin();
    table();
    paths_and_lists();
    v4l2_calls();
    controls();
    rows_live();
    hold_and_sound();
    router();
    capture();
    controls_kept();
    recordings();
    const std::string text = capturing ? log.end() : std::string();
    if (capturing) std::fputs(text.c_str(), stderr); /* what the group said, now that it is checked */
    CHECK(capturing);
    CHECK(text.find(kTok) == std::string::npos); /* the token: never in a log line */
    CHECK(text.find("7f3a9c21") == std::string::npos);
}
