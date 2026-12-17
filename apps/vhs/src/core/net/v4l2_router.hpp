/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the routing V4l2Api (report 066 7.1, task V3). The capture thread opens "net:<host>:<port>" exactly as it opens
 * /dev/videoN: the router sends a "net:" path to its NetCamera and every other path to the base (the kernel, or the fake
 * camera bus of the scenes), then each later call by descriptor (a network camera's are kNetFdBase + 256 x its index and
 * up, far above the kernel's) and each unmap by the address its map gave.
 *
 * Network cameras are registered with add() (the app's saved cameras, V4: the token comes from network-cameras.json, in
 * memory only); a "net:" path nobody registered still opens, without a token (its camera answers 401: EACCES). A camera
 * stays registered for the router's life, so its hold and its sound queue outlive a close.
 *
 * make_net_finder(): the CameraFinder of one network camera (always "there": whether it answers is the open's ENOENT, so
 * the capture thread's NoCamera / Lost / NotBack states follow). The chooser's list and the composite of USB and network
 * cameras are V4's.
 * LVGL-free.
 */
#pragma once

#include "camera/camera.hpp"
#include "camera/v4l2_api.hpp"
#include "net/net_camera.hpp"

#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace vhs {
namespace net {

class NetRouter final : public V4l2Api {
public:
    static constexpr int kMaxCameras = 64;

    /* base: the calls of every other path (null: those fail with ENOENT / EBADF). Not owned. */
    explicit NetRouter(V4l2Api *base = nullptr) : base_(base) {}
    ~NetRouter() override;

    /* Registers a network camera; a path already registered gets the new token and hold instead (a new pairing).
     * Null when kMaxCameras are registered. */
    NetCamera *add(const NetCamConfig &cfg);
    NetCamera *camera(const std::string &path) const;
    std::vector<std::string> paths() const;

    int open(const char *path) override;
    int close(int fd) override;
    int ioctl(int fd, unsigned long req, void *arg) override;
    void *map(std::size_t len, int fd, off_t offset) override;
    int unmap(void *addr, std::size_t len) override;
    int poll_in(int fd, int timeout_ms) override;

private:
    NetCamera *by_fd(int fd) const;
    V4l2Api *base_;
    mutable std::mutex m_;
    std::vector<std::unique_ptr<NetCamera>> cams_;
    std::set<const void *> maps_; /* addresses a network camera's map gave (never handed to the base's unmap) */
};

/* The finder of one network camera: its path, its identity (stable "net:<id>"), its name. */
std::unique_ptr<CameraFinder> make_net_finder(NetCamera &cam);

} // namespace net
} // namespace vhs
