/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a network camera behind the V4l2Api seam (see net_camera.hpp). Every failure's errno comes from errno_map.hpp.
 */
#include "net/net_camera.hpp"

#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "net/net_store.hpp"

#include <linux/videodev2.h>
#include <poll.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vhs {
namespace net {
namespace {

constexpr std::size_t kReadChunk = 64 * 1024;
constexpr std::int64_t kOwnBusyUs = 2000000; /* 409 busy right after our own stream closed: asked again this long */

/* A buffer holds a JPEG of w x h with room (the camera's frames at quality 4 stay well under a byte a pixel) */
std::size_t net_buf_size(std::uint32_t, int w, int h)
{
    return std::min<std::size_t>(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) + 65536, kRecMaxPayload);
}

bool digits(const std::string &s)
{
    if (s.empty() || s.size() > 5) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

} // namespace

/* ---- paths ------------------------------------------------------------------------------------------------------ */

std::string net_path(const std::string &host, int port)
{
    const bool v6 = host.find(':') != std::string::npos;
    return "net:" + (v6 ? "[" + host + "]" : host) + ":" + std::to_string(port);
}

bool is_net_path(const std::string &path) { return path.compare(0, 4, "net:") == 0; }

bool parse_net_path(const std::string &path, std::string &host, int &port)
{
    if (!is_net_path(path)) return false;
    std::string rest = path.substr(4);
    std::string p;
    if (!rest.empty() && rest[0] == '[') {
        const std::size_t e = rest.find(']');
        if (e == std::string::npos) return false;
        host = rest.substr(1, e - 1);
        const std::string tail = rest.substr(e + 1);
        if (!tail.empty()) {
            if (tail[0] != ':') return false;
            p = tail.substr(1);
        }
    } else {
        const std::size_t c = rest.rfind(':');
        if (c != std::string::npos) {
            host = rest.substr(0, c);
            p = rest.substr(c + 1);
        } else {
            host = rest;
        }
    }
    if (host.empty()) return false;
    for (char ch : host)
        if (static_cast<unsigned char>(ch) <= ' ' || ch == '/' || ch == '?' || ch == '#' || ch == '@') return false;
    port = 80;
    if (!p.empty()) {
        if (!digits(p)) return false;
        port = std::atoi(p.c_str());
        if (port < 1 || port > 65535) return false;
    }
    return true;
}

/* ---- the sound queue -------------------------------------------------------------------------------------------- */

void NetAudioQueue::set_capacity(std::size_t cap)
{
    std::lock_guard<std::mutex> lk(m_);
    cap_ = cap ? cap : 1;
}

void NetAudioQueue::push(NetAudioChunk c)
{
    {
        std::lock_guard<std::mutex> lk(m_);
        while (q_.size() >= cap_) {
            /* the oldest goes; the reader sees its samples (and its own gap) as a gap before the next one */
            /* 0.9.1: the oldest's facts copied before it goes (the reference was read after pop_front: ASan, netfind) */
            const std::uint64_t lost = q_.front().gap + q_.front().samples.size();
            const auto old_track = q_.front().track;
            q_.pop_front();
            ++dropped_;
            if (!q_.empty() && q_.front().track == old_track) q_.front().gap += lost;
            else if (old_track == c.track) carry_gap_ += lost;
        }
        c.gap += carry_gap_;
        carry_gap_ = 0;
        q_.push_back(std::move(c));
        ++pushed_;
    }
    cv_.notify_all();
}

bool NetAudioQueue::pop(NetAudioChunk &out, int wait_ms)
{
    std::unique_lock<std::mutex> lk(m_);
    if (q_.empty() && wait_ms > 0) cv_.wait_for(lk, std::chrono::milliseconds(wait_ms), [this] { return !q_.empty(); });
    if (q_.empty()) return false;
    out = std::move(q_.front());
    q_.pop_front();
    return true;
}

void NetAudioQueue::clear()
{
    std::lock_guard<std::mutex> lk(m_);
    q_.clear();
    carry_gap_ = 0;
}

std::size_t NetAudioQueue::size() const
{
    std::lock_guard<std::mutex> lk(m_);
    return q_.size();
}

std::uint64_t NetAudioQueue::dropped() const
{
    std::lock_guard<std::mutex> lk(m_);
    return dropped_;
}

std::uint64_t NetAudioQueue::pushed() const
{
    std::lock_guard<std::mutex> lk(m_);
    return pushed_;
}

const char *net_link_name(NetLink l)
{
    switch (l) {
    case NetLink::Closed: return "closed";
    case NetLink::Open: return "open";
    case NetLink::Starting: return "starting";
    case NetLink::Streaming: return "streaming";
    case NetLink::Held: return "held";
    case NetLink::Gone: return "gone";
    }
    return "?";
}

/* ---- the camera ------------------------------------------------------------------------------------------------- */

NetCamera::NetCamera(NetCamConfig cfg, int fd_base)
    : fd_base_(fd_base), path_(net_path(cfg.host, cfg.port)), cfg_(std::move(cfg)), emu_(net_buf_size),
      audio_(cfg_.audio_queue_chunks)
{
}

NetCamera::~NetCamera()
{
    stop_stream();
    std::lock_guard<std::mutex> lk(m_);
    wipe(cfg_.token);
}

NetCamConfig NetCamera::snapshot_cfg() const
{
    std::lock_guard<std::mutex> lk(m_);
    return cfg_;
}

void NetCamera::note_locked(NetEvent e)
{
    st_.last = e;
    st_.any_event = true;
}

int NetCamera::fail(NetEvent e)
{
    {
        std::lock_guard<std::mutex> lk(m_);
        note_locked(e);
    }
    errno = net_errno(e);
    return -1;
}

void NetCamera::set_hold_ms(int ms)
{
    std::lock_guard<std::mutex> lk(m_);
    cfg_.hold_ms = std::max(0, ms);
}

int NetCamera::hold_ms() const
{
    std::lock_guard<std::mutex> lk(m_);
    return cfg_.hold_ms;
}

void NetCamera::set_token(const std::string &token)
{
    std::lock_guard<std::mutex> lk(m_);
    wipe(cfg_.token);
    cfg_.token = token;
}

void NetCamera::set_audio(bool on)
{
    std::lock_guard<std::mutex> lk(m_);
    cfg_.audio = on;
}

void NetCamera::set_video_bias_us(int us)
{
    std::lock_guard<std::mutex> lk(m_);
    cfg_.video_bias_us = us;
}

NetCamConfig NetCamera::link_config() const
{
    return snapshot_cfg();
}

void NetCamera::note_own_close()
{
    last_stop_us_ = mono_us();
}

void NetCamera::set_saved(const std::string &expect_id, const std::string &name)
{
    std::lock_guard<std::mutex> lk(m_);
    cfg_.expect_id = expect_id;
    cfg_.name = name;
}

NetCamStatus NetCamera::status() const
{
    std::lock_guard<std::mutex> lk(m_);
    NetCamStatus s = st_;
    if (s.link == NetLink::Held) s.held_ms = (mono_us() - quiet_since_) / 1000;
    return s;
}

CamIdentity NetCamera::identity() const
{
    std::lock_guard<std::mutex> lk(m_);
    CamIdentity id;
    id.stable = "net:" + (cfg_.expect_id.empty() ? path_.substr(4) : cfg_.expect_id);
    id.product = !cfg_.name.empty() ? cfg_.name : have_info_ ? info_.name : std::string();
    id.manufacturer = kNetMake;
    id.model = net_exif_model(have_info_ ? info_.sensor : std::string());
    return id;
}

std::string NetCamera::card() const
{
    std::lock_guard<std::mutex> lk(m_);
    std::string c = have_info_ && !info_.name.empty() ? info_.name : !cfg_.name.empty() ? cfg_.name : "Network camera";
    return c.substr(0, 31);
}

bool NetCamera::owns_map(const void *addr) const
{
    std::lock_guard<std::mutex> lk(m_);
    return emu_.owns(addr);
}

const NetControl *NetCamera::ctl(std::uint32_t cid) const
{
    for (const NetControl &c : ctls_)
        if (c.cid == cid) return &c;
    return nullptr;
}

bool NetCamera::fetch_info(NetEvent &ev, NetInfo &info, std::vector<NetControl> &ctls)
{
    NetCamConfig cfg = snapshot_cfg();
    HttpRequest r;
    r.host = cfg.host;
    r.port = cfg.port;
    r.path = "/info";
    r.token = cfg.token;
    r.connect_timeout_ms = cfg.connect_timeout_ms;
    r.io_timeout_ms = cfg.info_timeout_ms;
    r.total_timeout_ms = cfg.info_timeout_ms;
    wipe(cfg.token);
    HttpResponse a;
    HttpError e = http_fetch(r, a, 256 * 1024);
    bool ok = false;
    if (e != HttpError::None) {
        ev = http_error_event(e, false);
    } else if (a.status() != 200) {
        std::string code, msg;
        parse_error_body(a.body, code, msg);
        ev = refusal_event(a.status(), code);
        if (ev != NetEvent::Refused) ev = NetEvent::BadAnswer;
    } else if (!parse_info(a.body, info)) {
        ev = NetEvent::BadAnswer;
    } else if (!cfg.expect_id.empty() && info.id != cfg.expect_id) {
        ev = NetEvent::NotThisCamera;
    } else {
        ok = true;
    }
    if (ok) { /* the controls: a camera that does not answer them has none (only a refused token fails the open) */
        r.path = "/controls";
        HttpResponse c;
        e = http_fetch(r, c, 256 * 1024);
        ctls.clear();
        if (e == HttpError::None && c.status() == 200) {
            parse_controls(c.body, ctls);
        } else if (e == HttpError::None && (c.status() == 401 || c.status() == 403 || c.status() == 429)) {
            ev = NetEvent::Refused;
            ok = false;
        }
    }
    wipe(r.token);
    return ok;
}

int NetCamera::open(const char *path)
{
    if (!path || path_ != path) {
        errno = ENOENT;
        return -1;
    }
    bool need;
    {
        std::lock_guard<std::mutex> lk(m_);
        need = fds_.empty() || !have_info_ || gone_;
    }
    if (need) {
        NetEvent ev = NetEvent::Unreachable;
        NetInfo info;
        std::vector<NetControl> ctls;
        if (!fetch_info(ev, info, ctls)) return fail(ev);
        std::lock_guard<std::mutex> lk(m_);
        if (owner_ < 0 || gone_) emu_.set_modes(info_modes(info));
        info_ = info;
        ctls_ = std::move(ctls);
        have_info_ = true;
        gone_ = false;
        st_.info = info;
        if (st_.link == NetLink::Closed || st_.link == NetLink::Gone) st_.link = NetLink::Open;
    }
    std::lock_guard<std::mutex> lk(m_);
    if (fds_.size() >= static_cast<std::size_t>(kNetFdSpan - 1)) {
        errno = EMFILE;
        return -1;
    }
    int fd;
    do {
        fd = fd_base_ + next_fd_;
        next_fd_ = next_fd_ % (kNetFdSpan - 1) + 1;
    } while (fds_.count(fd));
    fds_.insert(fd);
    return fd;
}

int NetCamera::close(int fd)
{
    bool was_owner;
    {
        std::lock_guard<std::mutex> lk(m_);
        if (!fds_.count(fd)) {
            errno = EBADF;
            return -1;
        }
        fds_.erase(fd);
        was_owner = fd == owner_;
    }
    if (was_owner) stop_stream();
    std::lock_guard<std::mutex> lk(m_);
    if (was_owner) {
        owner_ = -1;
        emu_.reset();
    }
    if (fds_.empty()) {
        gone_ = false;
        st_.link = NetLink::Closed;
    }
    return 0;
}

void *NetCamera::map(std::size_t len, int fd, off_t offset)
{
    std::lock_guard<std::mutex> lk(m_);
    if (!fds_.count(fd) || fd != owner_) {
        errno = EINVAL;
        return nullptr;
    }
    return emu_.map(len, offset);
}

int NetCamera::unmap(void *addr, std::size_t len)
{
    (void)len;
    if (addr) return 0;
    errno = EINVAL;
    return -1;
}

int NetCamera::poll_in(int fd, int timeout_ms)
{
    std::unique_lock<std::mutex> lk(m_);
    if (!fds_.count(fd)) {
        errno = EBADF;
        return -1;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(std::max(0, timeout_ms));
    for (;;) {
        if (gone_) return POLLERR | POLLHUP; /* as uvcvideo after an unplug: DQBUF then answers ENODEV */
        if (!emu_.streaming() || fd != owner_) return POLLERR;
        if (emu_.any_done()) return POLLIN;
        if (cv_.wait_until(lk, deadline) == std::cv_status::timeout) {
            if (gone_) return POLLERR | POLLHUP;
            return emu_.streaming() && emu_.any_done() ? POLLIN : 0;
        }
    }
}

int NetCamera::q_ctl(unsigned long req, void *arg)
{
    /* under m_ */
    if (req == VIDIOC_QUERYCTRL) {
        auto *q = static_cast<struct v4l2_queryctrl *>(arg);
        std::uint32_t id = q->id;
        if (id & V4L2_CTRL_FLAG_NEXT_CTRL) {
            const std::uint32_t base = id & ~(V4L2_CTRL_FLAG_NEXT_CTRL | V4L2_CTRL_FLAG_NEXT_COMPOUND);
            id = 0;
            for (const NetControl &c : ctls_)
                if (c.cid > base) {
                    id = c.cid;
                    break;
                }
        }
        const NetControl *c = id ? ctl(id) : nullptr;
        if (!c) {
            note_locked(NetEvent::ControlUnknown);
            errno = net_errno(NetEvent::ControlUnknown);
            return -1;
        }
        std::memset(q, 0, sizeof *q);
        q->id = c->cid;
        q->type = c->type;
        uvc_copy_name(q->name, sizeof q->name, c->name.c_str());
        q->minimum = c->min;
        q->maximum = c->max;
        q->step = static_cast<std::uint32_t>(c->step);
        q->default_value = c->def;
        if (control_inactive(*c, ctls_)) q->flags |= V4L2_CTRL_FLAG_INACTIVE;
        return 0;
    }
    if (req == VIDIOC_QUERYMENU) {
        auto *m = static_cast<struct v4l2_querymenu *>(arg);
        const NetControl *c = ctl(m->id);
        const int i = static_cast<int>(m->index);
        if (!c || c->type != V4L2_CTRL_TYPE_MENU || i < c->min || i > c->max ||
            static_cast<std::size_t>(i - c->min) >= c->menu.size() || c->menu[static_cast<std::size_t>(i - c->min)].empty()) {
            note_locked(NetEvent::ControlUnknown);
            errno = net_errno(NetEvent::ControlUnknown);
            return -1;
        }
        uvc_copy_name(m->name, sizeof m->name, c->menu[static_cast<std::size_t>(i - c->min)].c_str());
        return 0;
    }
    auto *g = static_cast<struct v4l2_control *>(arg); /* G_CTRL */
    const NetControl *c = ctl(g->id);
    if (!c) {
        note_locked(NetEvent::ControlUnknown);
        errno = net_errno(NetEvent::ControlUnknown);
        return -1;
    }
    g->value = c->value;
    return 0;
}

int NetCamera::s_ctl(int fd, void *arg)
{
    (void)fd;
    auto *s = static_cast<struct v4l2_control *>(arg);
    NetControl c;
    {
        std::lock_guard<std::mutex> lk(m_);
        const NetControl *p = ctl(s->id);
        if (!p) {
            note_locked(NetEvent::ControlUnknown);
            errno = net_errno(NetEvent::ControlUnknown);
            return -1;
        }
        c = *p;
    }
    int fw = 0;
    bool range = false;
    if (!to_firmware_value(c, s->value, fw, range)) return fail(range ? NetEvent::ControlRange : NetEvent::ControlUnknown);
    NetCamConfig cfg = snapshot_cfg();
    HttpRequest r;
    r.method = "POST";
    r.host = cfg.host;
    r.port = cfg.port;
    r.path = "/controls";
    r.headers.emplace_back("Content-Type", "application/json");
    r.body = controls_body(c.key, fw);
    r.token = cfg.token;
    r.connect_timeout_ms = cfg.connect_timeout_ms;
    r.io_timeout_ms = cfg.control_timeout_ms;
    r.total_timeout_ms = cfg.control_timeout_ms;
    wipe(cfg.token);
    HttpResponse a;
    const HttpError e = http_fetch(r, a, 256 * 1024);
    wipe(r.token);
    NetEvent ev = NetEvent::ControlFailed;
    bool ok = false;
    if (e == HttpError::None && a.status() == 200) {
        ok = true;
    } else if (e == HttpError::None && a.status() == 400) {
        std::string code, msg;
        parse_error_body(a.body, code, msg);
        ev = code == "unknown_control" ? NetEvent::ControlUnknown : NetEvent::ControlRange;
    }
    std::lock_guard<std::mutex> lk(m_);
    if (!ok) {
        ++st_.control_failed;
        note_locked(ev);
        errno = net_errno(ev);
        return -1;
    }
    ++st_.control_writes;
    std::vector<NetControl> fresh;
    if (parse_controls(a.body, fresh) && !fresh.empty()) {
        ctls_ = std::move(fresh);
    } else {
        for (NetControl &x : ctls_)
            if (x.cid == c.cid) x.value = s->value;
    }
    return 0;
}

int NetCamera::ioctl(int fd, unsigned long req, void *arg)
{
    {
        std::lock_guard<std::mutex> lk(m_);
        if (!fds_.count(fd)) {
            errno = EBADF;
            return -1;
        }
        if (gone_) {
            errno = net_errno(NetEvent::Gone);
            return -1;
        }
        const bool other = owner_ >= 0 && owner_ != fd; /* another descriptor holds the stream */
        switch (req) {
        case VIDIOC_QUERYCAP: {
            const std::string card = (have_info_ && !info_.name.empty() ? info_.name : !cfg_.name.empty() ? cfg_.name : "Network camera");
            uvc_fill_cap(static_cast<struct v4l2_capability *>(arg), "vhs-netcam", card.substr(0, 31).c_str(), path_.c_str(), 0x000100);
            return 0;
        }
        case VIDIOC_ENUM_FMT: return emu_.enum_fmt(static_cast<struct v4l2_fmtdesc *>(arg));
        case VIDIOC_ENUM_FRAMESIZES: return emu_.enum_framesizes(static_cast<struct v4l2_frmsizeenum *>(arg));
        case VIDIOC_ENUM_FRAMEINTERVALS: return emu_.enum_frameintervals(static_cast<struct v4l2_frmivalenum *>(arg));
        case VIDIOC_G_FMT:
        case VIDIOC_S_FMT:
        case VIDIOC_TRY_FMT: {
            const int r = emu_.format(req, static_cast<struct v4l2_format *>(arg), other);
            if (r == 0 && req == VIDIOC_S_FMT) owner_ = fd;
            return r;
        }
        case VIDIOC_S_PARM:
        case VIDIOC_G_PARM:
            if (req == VIDIOC_S_PARM && other) {
                errno = EBUSY;
                return -1;
            }
            return emu_.parm(req, static_cast<struct v4l2_streamparm *>(arg));
        case VIDIOC_QUERYCTRL:
        case VIDIOC_QUERYMENU:
        case VIDIOC_G_CTRL: return q_ctl(req, arg);
        case VIDIOC_S_CTRL: break; /* the network, below */
        case VIDIOC_REQBUFS: {
            const int r = emu_.reqbufs(static_cast<struct v4l2_requestbuffers *>(arg), other);
            if (r == 0) owner_ = fd;
            return r;
        }
        case VIDIOC_QUERYBUF:
            if (other) break;
            return emu_.querybuf(static_cast<struct v4l2_buffer *>(arg));
        case VIDIOC_QBUF:
            if (other) break;
            return emu_.qbuf(static_cast<struct v4l2_buffer *>(arg), mono_us());
        case VIDIOC_DQBUF:
            if (other) break;
            return emu_.dqbuf(static_cast<struct v4l2_buffer *>(arg));
        case VIDIOC_STREAMON:
            if (other) break;
            if (!emu_.can_stream()) {
                errno = EINVAL;
                return -1;
            }
            if (emu_.streaming()) return 0;
            break; /* the network, below */
        case VIDIOC_STREAMOFF: break; /* the network, below */
        default: errno = ENOTTY; return -1;
        }
        if (other && req != VIDIOC_S_CTRL) {
            errno = EBUSY;
            return -1;
        }
    }
    if (req == VIDIOC_S_CTRL) return s_ctl(fd, arg);
    if (req == VIDIOC_STREAMON) {
        NetEvent ev = NetEvent::BadAnswer;
        if (!start_stream(ev)) return fail(ev);
        return 0;
    }
    /* STREAMOFF: /av closes (the camera stops its sensor), every buffer back to the application */
    stop_stream();
    std::lock_guard<std::mutex> lk(m_);
    emu_.stream_off();
    if (!gone_ && !fds_.empty()) st_.link = NetLink::Open;
    return 0;
}

/* ---- the stream ------------------------------------------------------------------------------------------------- */

bool NetCamera::connect_av(Opened &o, NetEvent &ev)
{
    NetCamConfig cfg;
    AvRequest a;
    {
        std::lock_guard<std::mutex> lk(m_);
        cfg = cfg_;
        a.size = size_name_of(info_, emu_.w(), emu_.h());
        if (a.size.empty()) a.size = std::to_string(emu_.w()) + "x" + std::to_string(emu_.h());
        a.quality = cfg_.quality >= 4 && cfg_.quality <= 63 ? cfg_.quality : -1;
        a.fps = std::max(0, std::min(30, emu_.fps()));
        a.video = true;
        a.audio = cfg_.audio && info_.audio;
    }
    HttpRequest r;
    r.host = cfg.host;
    r.port = cfg.port;
    r.path = av_path(a);
    r.token = cfg.token;
    r.connect_timeout_ms = cfg.connect_timeout_ms;
    r.io_timeout_ms = cfg.hello_timeout_ms;
    wipe(cfg.token);
    o.st.reset(new HttpStream());
    {
        std::lock_guard<std::mutex> lk(io_m_);
        if (stop_.load()) {
            wipe(r.token);
            ev = NetEvent::StartUnreachable;
            return false;
        }
        live_ = o.st.get();
    }
    auto give_up = [&](NetEvent e) {
        {
            std::lock_guard<std::mutex> lk(io_m_);
            live_ = nullptr;
        }
        o.st.reset();
        ev = e;
        return false;
    };
    const bool opened = o.st->open(r);
    wipe(r.token);
    if (!opened) return give_up(http_error_event(o.st->error(), true));
    if (o.st->status() != 200) {
        std::string body, code, msg;
        o.st->read_all(body, 4096, 1000, mono_us() + 1500000);
        parse_error_body(body, code, msg);
        return give_up(refusal_event(o.st->status(), code));
    }
    if (header_value(o.st->head().headers, "Content-Type").compare(0, std::strlen(kAvContentType), kAvContentType) != 0)
        return give_up(NetEvent::BadAnswer);
    /* HELLO, the first record */
    const std::int64_t deadline = mono_us() + static_cast<std::int64_t>(cfg.hello_timeout_ms) * 1000;
    std::vector<char> buf(kReadChunk);
    for (;;) {
        if (stop_.load()) return give_up(NetEvent::StartUnreachable);
        const std::int64_t left = deadline - mono_us();
        if (left <= 0) return give_up(NetEvent::StartTimeout);
        std::size_t got = 0;
        const HttpStream::Io io = o.st->read(buf.data(), buf.size(), static_cast<int>(std::min<std::int64_t>(50, left / 1000 + 1)), got);
        if (io == HttpStream::Io::Data) {
            o.parser.feed(buf.data(), got);
            Record rec;
            if (o.parser.next(rec)) {
                if (!rec.is(RecType::Hello) || !parse_hello(rec.payload, o.hello)) return give_up(NetEvent::BadAnswer);
                o.hello_t = rec.h.t_us;
                o.arrival = mono_us();
                return true;
            }
        } else if (io != HttpStream::Io::Again) {
            return give_up(o.st->error() == HttpError::Cancelled ? NetEvent::StartUnreachable
                                                                  : http_error_event(o.st->error(), true));
        }
    }
}

bool NetCamera::start_stream(NetEvent &ev)
{
    stop_stream();
    {
        std::lock_guard<std::mutex> lk(m_);
        st_.link = NetLink::Starting;
    }
    Opened o;
    bool ok = connect_av(o, ev);
    /* our own /av closed a moment ago (a size switch, a wake): the camera notices that at its next send, until then it
     * answers 409 busy; that is no other client, so it is asked again for a little while */
    while (!ok && ev == NetEvent::Busy && mono_us() - last_stop_us_ < kOwnBusyUs) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        ok = connect_av(o, ev);
    }
    if (!ok) {
        std::lock_guard<std::mutex> lk(m_);
        st_.link = NetLink::Open;
        return false;
    }
    /* a new session: the clock map from this HELLO (the same boot keeps its offset), a new sound track */
    clock_.begin(o.hello.boot_id);
    clock_.observe(o.hello_t, o.arrival);
    boot_ = o.hello.boot_id;
    ++track_;
    have_pcm_ = false;
    pcm_new_stream_ = false;
    track_pos_next_ = pcm_next_pos_ = pcm_end_dev_ = 0;
    pcm_rate_ = o.hello.rate > 0 ? o.hello.rate : 16000;
    {
        std::lock_guard<std::mutex> lk(m_);
        emu_.stream_on();
        seq_ = 0;
        quiet_since_ = mono_us();
        st_.link = NetLink::Streaming;
        st_.boot_id = o.hello.boot_id;
        st_.w = emu_.w();
        st_.h = emu_.h();
        st_.fps = emu_.fps();
        ++st_.streams;
        st_.end_reason.clear();
        st_.held_ms = 0;
        st_.clock_offset_us = clock_.offset_us();
    }
    stop_ = false;
    th_ = std::thread([this, op = std::move(o)]() mutable { run(std::move(op)); });
    return true;
}

void NetCamera::stop_stream()
{
    stop_ = true;
    {
        std::lock_guard<std::mutex> lk(io_m_);
        if (live_) live_->cancel();
    }
    {
        std::lock_guard<std::mutex> lk(m_);
        cv_.notify_all();
    }
    if (th_.joinable()) {
        th_.join();
        last_stop_us_ = mono_us();
    }
    {
        std::lock_guard<std::mutex> lk(io_m_);
        live_ = nullptr;
    }
    stop_ = false;
}

bool NetCamera::sleep_until(std::int64_t until_us)
{
    std::unique_lock<std::mutex> lk(m_);
    const std::int64_t left = until_us - mono_us();
    if (left > 0) cv_.wait_for(lk, std::chrono::microseconds(left), [this] { return stop_.load(); });
    return !stop_.load();
}

void NetCamera::go_gone(NetEvent e, const std::string &why)
{
    {
        std::lock_guard<std::mutex> lk(m_);
        gone_ = true;
        st_.link = NetLink::Gone;
        st_.held_ms = 0;
        note_locked(e);
        cv_.notify_all();
    }
    std::fprintf(stderr, "[vhs] netcam %s: gone (%s: %s)\n", path_.c_str() + 4, net_event_name(e), why.c_str());
}

void NetCamera::run(Opened o)
{
    std::unique_ptr<HttpStream> st = std::move(o.st);
    RecordParser parser = std::move(o.parser);
    std::vector<char> buf(kReadChunk);
    std::int64_t last = mono_us();
    std::int64_t next_try = 0;
    auto drop_link = [&]() {
        {
            std::lock_guard<std::mutex> lk(io_m_);
            live_ = nullptr;
        }
        st.reset();
    };
    /* what came after HELLO in its read */
    {
        Record rec;
        while (parser.next(rec))
            if (handle(rec, last) == Handled::Gone) return drop_link();
    }
    while (!stop_.load()) {
        if (st) {
            std::size_t got = 0;
            const HttpStream::Io io = st->read(buf.data(), buf.size(), 50, got);
            const std::int64_t now = mono_us();
            const char *why = nullptr;
            if (io == HttpStream::Io::Data) {
                parser.feed(buf.data(), got);
                Record rec;
                bool any = false;
                while (parser.next(rec)) {
                    any = true;
                    if (handle(rec, now) == Handled::Gone) return drop_link();
                }
                if (any) {
                    last = now;
                    std::lock_guard<std::mutex> lk(m_);
                    quiet_since_ = now;
                }
                if (parser.resyncs() > 1000) why = "not a stream"; /* bytes that are not records, again and again */
            } else if (io == HttpStream::Io::Again) {
                int stall_ms;
                {
                    std::lock_guard<std::mutex> lk(m_);
                    stall_ms = cfg_.stall_ms;
                }
                if (now - last > static_cast<std::int64_t>(stall_ms) * 1000) why = "stall";
            } else {
                if (stop_.load()) break;
                why = io == HttpStream::Io::End ? "closed" : http_error_text(st->error());
            }
            if (why) {
                drop_link();
                next_try = now; /* at once */
                {
                    std::lock_guard<std::mutex> lk(m_);
                    st_.link = NetLink::Held;
                    ++st_.holds;
                    note_locked(NetEvent::Held);
                }
                std::fprintf(stderr, "[vhs] netcam %s: lost (%s), holding\n", path_.c_str() + 4, why);
            }
            continue;
        }
        /* held: reconnect until the hold runs out */
        std::int64_t quiet, hold_us;
        int retry_ms;
        {
            std::lock_guard<std::mutex> lk(m_);
            quiet = quiet_since_;
            hold_us = static_cast<std::int64_t>(cfg_.hold_ms) * 1000;
            retry_ms = cfg_.retry_ms;
        }
        std::int64_t now = mono_us();
        if (now - quiet > hold_us) {
            go_gone(NetEvent::Gone, "not back within the hold");
            return;
        }
        if (now >= next_try) {
            Opened n;
            NetEvent ev = NetEvent::StartUnreachable;
            if (connect_av(n, ev)) {
                const bool other_boot = clock_.begin(n.hello.boot_id) || n.hello.boot_id != boot_;
                if (other_boot || clock_.observe(n.hello_t, n.arrival) == ClockMap::Seen::Restart) {
                    st = std::move(n.st);
                    go_gone(NetEvent::Restarted, other_boot ? "a new boot" : "the camera time went back");
                    return drop_link();
                }
                st = std::move(n.st);
                parser = std::move(n.parser);
                last = mono_us();
                {
                    std::lock_guard<std::mutex> lk(m_);
                    st_.last_hold_ms = (last - quiet_since_) / 1000;
                    quiet_since_ = last;
                    st_.link = NetLink::Streaming;
                    st_.held_ms = 0;
                    ++st_.reconnects;
                    ++st_.streams;
                }
                pcm_new_stream_ = true;
                std::fprintf(stderr, "[vhs] netcam %s: back\n", path_.c_str() + 4);
                Record rec;
                while (parser.next(rec))
                    if (handle(rec, last) == Handled::Gone) return drop_link();
                continue;
            }
            if (stop_.load()) break;
            if (ev == NetEvent::Refused) {
                go_gone(NetEvent::RefusedLater, "the token was refused");
                return;
            }
            /* busy (the camera has not seen the old connection go yet), unreachable, a timeout: again */
            next_try = mono_us() + static_cast<std::int64_t>(retry_ms) * 1000;
        }
        sleep_until(std::min(next_try, quiet + hold_us + 1000));
    }
    drop_link();
}

NetCamera::Handled NetCamera::handle(const Record &r, std::int64_t arrival)
{
    switch (r.type()) {
    case RecType::Jpeg: deliver_jpeg(r); return Handled::Ok;
    case RecType::Pcm: deliver_pcm(r); return Handled::Ok;
    case RecType::Hello: return Handled::Ok; /* only the first one counts */
    case RecType::Clock:
    case RecType::Stats:
    case RecType::Event:
    case RecType::End: break;
    default: return Handled::Ok; /* a type a later firmware sends */
    }
    if (clock_.observe(r.h.t_us, arrival) == ClockMap::Seen::Restart) {
        go_gone(NetEvent::Restarted, "the camera time went back");
        return Handled::Gone;
    }
    {
        std::lock_guard<std::mutex> lk(m_);
        st_.clock_offset_us = clock_.offset_us();
        st_.drift_ppm = clock_.drift_ppm();
    }
    if (r.is(RecType::Stats)) {
        AvStats s;
        if (parse_stats(r.payload, s)) {
            std::lock_guard<std::mutex> lk(m_);
            st_.stats = s;
        }
    } else if (r.is(RecType::Event)) {
        AvEvent e;
        if (parse_event(r.payload, e) && e.event == "control") { /* another client changed a control */
            std::lock_guard<std::mutex> lk(m_);
            for (NetControl &c : ctls_)
                if (c.key == e.id) c.value = c.key == "aec" ? (e.value ? 3 : 1) : static_cast<int>(e.value);
        }
    } else if (r.is(RecType::End)) {
        const std::string reason = parse_end_reason(r.payload);
        {
            std::lock_guard<std::mutex> lk(m_);
            st_.end_reason = reason;
        }
        go_gone(NetEvent::Ended, reason.empty() ? std::string("END") : "END " + reason);
        return Handled::Gone;
    }
    return Handled::Ok;
}

void NetCamera::deliver_jpeg(const Record &r)
{
    const std::int64_t mapped = clock_.to_host(r.h.t_us);
    const auto *data = reinterpret_cast<const std::uint8_t *>(r.payload.data());
    int w = 0, h = 0;
    bool dht = false;
    const bool peek = jpeg_peek(data, r.payload.size(), w, h, dht);
    std::lock_guard<std::mutex> lk(m_);
    if (!emu_.streaming()) return;
    const std::int64_t ts = mapped - cfg_.video_bias_us; /* V5: the B138 calibration (kNetVideoBiasUs) */
    const std::uint32_t seq = seq_++;
    const int i = emu_.pop_queued();
    if (i < 0) { /* no buffer queued: the frame is lost, its sequence number skipped (as the driver does) */
        ++st_.dropped;
        return;
    }
    std::size_t n = r.payload.size();
    std::uint32_t flags = 0;
    if (n > emu_.mem_size(i)) {
        n = emu_.mem_size(i);
        flags = V4L2_BUF_FLAG_ERROR;
    }
    if (!peek || w != emu_.w() || h != emu_.h()) { /* not the size set (7.1: each frame's size is checked) */
        flags = V4L2_BUF_FLAG_ERROR;
        ++st_.bad_size;
    }
    std::memcpy(emu_.mem(i), data, n);
    emu_.complete(i, n, seq, ts > 0 ? ts : mono_us(), flags);
    ++st_.frames;
    cv_.notify_all();
}

void NetCamera::deliver_pcm(const Record &r)
{
    PcmChunk p;
    if (!parse_pcm(r, p)) return;
    NetAudioChunk c;
    c.track = track_;
    c.pos = p.pos;
    c.dev_us = p.t_us;
    c.host_us = clock_.to_host(p.t_us);
    c.rate = pcm_rate_;
    const std::uint64_t n = p.samples.size();
    std::uint64_t gap = 0;
    if (have_pcm_ && pcm_new_stream_) { /* a reconnect: the positions start again at 0, the camera's clock tells the gap */
        const std::int64_t d = static_cast<std::int64_t>(p.t_us) - static_cast<std::int64_t>(pcm_end_dev_);
        gap = d > 0 ? static_cast<std::uint64_t>(std::llround(static_cast<double>(d) * pcm_rate_ / 1e6)) : 0;
    } else if (have_pcm_ && p.pos > pcm_next_pos_) {
        gap = p.pos - pcm_next_pos_;
    }
    c.gap = gap;
    c.track_pos = have_pcm_ ? track_pos_next_ + gap : 0;
    have_pcm_ = true;
    pcm_new_stream_ = false;
    track_pos_next_ = c.track_pos + n;
    pcm_next_pos_ = p.pos + n;
    pcm_end_dev_ = p.t_us + static_cast<std::uint64_t>(std::llround(static_cast<double>(n) * 1e6 / pcm_rate_));
    c.samples = std::move(p.samples);
    audio_.push(std::move(c));
    std::lock_guard<std::mutex> lk(m_);
    ++st_.pcm_chunks;
}

} // namespace net
} // namespace vhs
