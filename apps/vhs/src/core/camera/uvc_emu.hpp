/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the shared core of an emulated UVC camera behind the V4l2Api seam (report 066 7.1, task V3). The fake camera
 * (fake_camera.hpp) and the network camera (net/net_camera.hpp) both answer the capture thread's calls the way uvcvideo
 * does; what they share is here, taken out of the fake camera:
 *   - the mode list's enumeration (ENUM_FMT, ENUM_FRAMESIZES, ENUM_FRAMEINTERVALS: discrete sizes and rates);
 *   - the format (G_FMT, S_FMT, TRY_FMT: the nearest listed size of the format, EBUSY while streaming or while buffers
 *     exist, as uvcvideo refuses) and the rate (S_PARM, G_PARM);
 *   - the mmap buffers (REQBUFS up to 8, QUERYBUF with offsets index x 16 MiB, map, QBUF, DQBUF with the monotonic
 *     timestamp flag, STREAMON's precondition, STREAMOFF's reset) and the producer side: the oldest queued buffer is
 *     filled, a frame finding none queued is the device's to drop.
 * Not thread-safe: the owner holds its own lock around every call. Each call keeps libc's convention (-1 with errno).
 * LVGL-free.
 */
#pragma once

#include "camera.hpp"

#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

struct v4l2_capability;
struct v4l2_fmtdesc;
struct v4l2_frmsizeenum;
struct v4l2_frmivalenum;
struct v4l2_format;
struct v4l2_streamparm;
struct v4l2_requestbuffers;
struct v4l2_buffer;

namespace vhs {

/* Writes s into a fixed V4L2 name field of n bytes, always terminated, the rest zero. */
void uvc_copy_name(std::uint8_t *dst, std::size_t n, const char *s);
/* QUERYCAP's answer: a video capture device with streaming I/O. */
void uvc_fill_cap(v4l2_capability *c, const char *driver, const char *card, const char *bus, std::uint32_t version);

class UvcEmu {
public:
    static constexpr off_t kOffsetStep = 0x1000000; /* QUERYBUF offsets: index x step */
    static constexpr int kMaxBufs = 8;
    /* A buffer's size for a mode (the driver's sizeimage). The default is uvcvideo's worst case, w x h x 2 + 4096. */
    using SizeRule = std::size_t (*)(std::uint32_t fourcc, int w, int h);
    static std::size_t uvc_size(std::uint32_t fourcc, int w, int h);

    explicit UvcEmu(SizeRule rule = uvc_size) : rule_(rule ? rule : uvc_size) {}

    void set_modes(std::vector<CamMode> modes) { modes_ = std::move(modes); }
    const std::vector<CamMode> &modes() const { return modes_; }

    /* ---- the lists and the format ---- */
    int enum_fmt(v4l2_fmtdesc *f) const;
    int enum_framesizes(v4l2_frmsizeenum *s) const;
    int enum_frameintervals(v4l2_frmivalenum *iv) const;
    /* G_FMT (EINVAL before any S_FMT), S_FMT (EBUSY when `busy`, streaming or buffers exist), TRY_FMT. S_FMT's rate: 30
     * when the size lists it, else its last (lowest) listed rate. */
    int format(unsigned long req, v4l2_format *f, bool busy);
    /* S_PARM takes a listed rate of the mode set (others leave it); both answer the rate in force. */
    int parm(unsigned long req, v4l2_streamparm *p);

    /* ---- the buffers ---- */
    int reqbufs(v4l2_requestbuffers *r, bool busy);
    int querybuf(v4l2_buffer *b) const;
    int qbuf(v4l2_buffer *b, std::int64_t now_us);
    /* EINVAL when not streaming, EAGAIN when no buffer is done */
    int dqbuf(v4l2_buffer *b);
    void *map(std::size_t len, off_t offset);
    bool owns(const void *addr) const;
    /* STREAMON's precondition: buffers and a format */
    bool can_stream() const { return !bufs_.empty() && pf_ != 0; }
    void stream_on() { streaming_ = true; }
    /* STREAMOFF: every buffer back to the application, none queued or done */
    void stream_off();
    /* close: the buffers freed, streaming off (the format stays, as the driver keeps it) */
    void reset();
    bool streaming() const { return streaming_; }

    /* ---- the producer (the device side) ---- */
    /* The oldest buffer queued at or before `at` (us): its index, -1 when none. */
    int next_queued(std::int64_t at) const;
    bool any_queued() const { return !queued_.empty(); }
    bool any_done() const { return !done_.empty(); }
    std::size_t done_count() const { return done_.size(); }
    /* Takes the oldest queued buffer off the queue: its index (-1: none). */
    int pop_queued();
    std::uint8_t *mem(int i) { return bufs_[static_cast<std::size_t>(i)].mem.data(); }
    std::size_t mem_size(int i) const { return bufs_[static_cast<std::size_t>(i)].mem.size(); }
    /* A popped buffer is filled: done, waiting for DQBUF. */
    void complete(int i, std::size_t bytes, std::uint32_t seq, std::int64_t ts_us, std::uint32_t flags);

    std::uint32_t pf() const { return pf_; }
    int w() const { return w_; }
    int h() const { return h_; }
    int fps() const { return fps_; }
    std::size_t buf_size() const { return rule_(pf_, w_, h_); }

private:
    struct Buf {
        std::vector<std::uint8_t> mem;
        bool queued = false;
        bool done = false;
        std::uint32_t bytes = 0, seq = 0, flags = 0;
        std::int64_t ts_us = 0;
    };
    SizeRule rule_;
    std::vector<CamMode> modes_;
    std::uint32_t pf_ = 0;
    int w_ = 0, h_ = 0, fps_ = 30;
    bool streaming_ = false;
    std::vector<Buf> bufs_;
    std::deque<std::pair<int, std::int64_t>> queued_; /* buffers given to the "driver" and when, in order */
    std::deque<int> done_;                            /* filled, waiting for DQBUF */
};

} // namespace vhs
