/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the routing V4l2Api (see v4l2_router.hpp).
 */
#include "net/v4l2_router.hpp"

#include <cerrno>

namespace vhs {
namespace net {
namespace {

class NetFinder final : public CameraFinder {
public:
    explicit NetFinder(NetCamera &cam) : cam_(cam) {}
    bool find(CameraRef &out) override
    {
        out = CameraRef();
        out.path = cam_.path();
        out.id = cam_.identity();
        out.name = out.id.stable;
        out.card = cam_.card();
        out.orientation = 2; /* external */
        return true;
    }

private:
    NetCamera &cam_;
};

} // namespace

NetRouter::~NetRouter()
{
    std::lock_guard<std::mutex> lk(m_);
    cams_.clear(); /* each camera stops its stream and wipes its token */
}

NetCamera *NetRouter::add(const NetCamConfig &cfg)
{
    std::lock_guard<std::mutex> lk(m_);
    const std::string p = net_path(cfg.host, cfg.port);
    for (auto &c : cams_)
        if (c->path() == p) {
            c->set_token(cfg.token);
            c->set_hold_ms(cfg.hold_ms);
            if (!cfg.expect_id.empty()) c->set_saved(cfg.expect_id, cfg.name); /* V4: a rename or another camera here */
            return c.get();
        }
    if (static_cast<int>(cams_.size()) >= kMaxCameras) return nullptr;
    const int base = kNetFdBase + static_cast<int>(cams_.size()) * kNetFdSpan;
    cams_.push_back(std::unique_ptr<NetCamera>(new NetCamera(cfg, base)));
    return cams_.back().get();
}

NetCamera *NetRouter::camera(const std::string &path) const
{
    std::lock_guard<std::mutex> lk(m_);
    for (const auto &c : cams_)
        if (c->path() == path) return c.get();
    return nullptr;
}

std::vector<std::string> NetRouter::paths() const
{
    std::lock_guard<std::mutex> lk(m_);
    std::vector<std::string> out;
    for (const auto &c : cams_) out.push_back(c->path());
    return out;
}

NetCamera *NetRouter::by_fd(int fd) const
{
    if (fd < kNetFdBase) return nullptr;
    std::lock_guard<std::mutex> lk(m_);
    const std::size_t i = static_cast<std::size_t>((fd - kNetFdBase) / kNetFdSpan);
    return i < cams_.size() ? cams_[i].get() : nullptr;
}

int NetRouter::open(const char *path)
{
    const std::string p = path ? path : "";
    if (!is_net_path(p)) {
        if (base_) return base_->open(path);
        errno = ENOENT;
        return -1;
    }
    std::string host;
    int port = 80;
    if (!parse_net_path(p, host, port)) {
        errno = ENOENT;
        return -1;
    }
    NetCamera *cam = camera(net_path(host, port));
    if (!cam) {
        NetCamConfig cfg; /* nobody registered it: no token (the camera answers 401, EACCES) */
        cfg.host = host;
        cfg.port = port;
        cam = add(cfg);
    }
    if (!cam) {
        errno = ENFILE;
        return -1;
    }
    return cam->open(cam->path().c_str());
}

int NetRouter::close(int fd)
{
    if (NetCamera *c = by_fd(fd)) return c->close(fd);
    if (fd >= kNetFdBase || !base_) {
        errno = EBADF;
        return -1;
    }
    return base_->close(fd);
}

int NetRouter::ioctl(int fd, unsigned long req, void *arg)
{
    if (NetCamera *c = by_fd(fd)) return c->ioctl(fd, req, arg);
    if (fd >= kNetFdBase || !base_) {
        errno = EBADF;
        return -1;
    }
    return base_->ioctl(fd, req, arg);
}

void *NetRouter::map(std::size_t len, int fd, off_t offset)
{
    if (NetCamera *c = by_fd(fd)) {
        void *p = c->map(len, fd, offset);
        if (p) {
            std::lock_guard<std::mutex> lk(m_);
            maps_.insert(p);
        }
        return p;
    }
    if (fd >= kNetFdBase || !base_) {
        errno = EBADF;
        return nullptr;
    }
    return base_->map(len, fd, offset);
}

int NetRouter::unmap(void *addr, std::size_t len)
{
    {
        std::lock_guard<std::mutex> lk(m_);
        auto it = maps_.find(addr);
        if (it != maps_.end()) { /* a network camera's buffer: its memory is the camera's own, never munmap()ed */
            maps_.erase(it);
            return 0;
        }
    }
    if (!base_) {
        errno = EINVAL;
        return -1;
    }
    return base_->unmap(addr, len);
}

int NetRouter::poll_in(int fd, int timeout_ms)
{
    if (NetCamera *c = by_fd(fd)) return c->poll_in(fd, timeout_ms);
    if (fd >= kNetFdBase || !base_) {
        errno = EBADF;
        return -1;
    }
    return base_->poll_in(fd, timeout_ms);
}

std::unique_ptr<CameraFinder> make_net_finder(NetCamera &cam)
{
    return std::unique_ptr<CameraFinder>(new NetFinder(cam));
}

} // namespace net
} // namespace vhs
