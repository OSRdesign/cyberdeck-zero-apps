/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the shared core of an emulated UVC camera (see uvc_emu.hpp). Taken out of fake_camera.cpp unchanged in behaviour.
 */
#include "uvc_emu.hpp"

#include <linux/videodev2.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace vhs {
namespace {

int fail(int err)
{
    errno = err;
    return -1;
}

bool mmap_buf(const v4l2_buffer *b)
{
    return b->type == V4L2_BUF_TYPE_VIDEO_CAPTURE && b->memory == V4L2_MEMORY_MMAP;
}

} // namespace

void uvc_copy_name(std::uint8_t *dst, std::size_t n, const char *s)
{
    std::memset(dst, 0, n);
    std::memcpy(dst, s, std::min(std::strlen(s), n - 1)); /* the rest stays 0: always terminated */
}

void uvc_fill_cap(v4l2_capability *c, const char *driver, const char *card, const char *bus, std::uint32_t version)
{
    std::memset(c, 0, sizeof *c);
    uvc_copy_name(c->driver, sizeof c->driver, driver);
    uvc_copy_name(c->card, sizeof c->card, card);
    uvc_copy_name(c->bus_info, sizeof c->bus_info, bus);
    c->version = version;
    c->device_caps = V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_STREAMING;
    c->capabilities = c->device_caps | V4L2_CAP_DEVICE_CAPS;
}

std::size_t UvcEmu::uvc_size(std::uint32_t, int w, int h)
{
    return static_cast<std::size_t>(w) * h * 2 + 4096; /* uvcvideo: the frame's worst case */
}

int UvcEmu::enum_fmt(v4l2_fmtdesc *f) const
{
    if (f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE) return fail(EINVAL);
    std::vector<std::uint32_t> fmts;
    for (const CamMode &m : modes_)
        if (std::find(fmts.begin(), fmts.end(), m.fourcc) == fmts.end()) fmts.push_back(m.fourcc);
    if (f->index >= fmts.size()) return fail(EINVAL);
    f->pixelformat = fmts[f->index];
    f->flags = f->pixelformat == kMJPG ? V4L2_FMT_FLAG_COMPRESSED : 0;
    uvc_copy_name(f->description, sizeof f->description, f->pixelformat == kMJPG ? "Motion-JPEG" : "YUYV 4:2:2");
    return 0;
}

int UvcEmu::enum_framesizes(v4l2_frmsizeenum *s) const
{
    std::uint32_t n = 0;
    for (const CamMode &m : modes_) {
        if (m.fourcc != s->pixel_format) continue;
        if (n++ == s->index) {
            s->type = V4L2_FRMSIZE_TYPE_DISCRETE;
            s->discrete.width = static_cast<std::uint32_t>(m.w);
            s->discrete.height = static_cast<std::uint32_t>(m.h);
            return 0;
        }
    }
    return fail(EINVAL);
}

int UvcEmu::enum_frameintervals(v4l2_frmivalenum *iv) const
{
    for (const CamMode &m : modes_) {
        if (m.fourcc != iv->pixel_format || m.w != static_cast<int>(iv->width) || m.h != static_cast<int>(iv->height)) continue;
        if (iv->index >= m.fps.size()) return fail(EINVAL);
        iv->type = V4L2_FRMIVAL_TYPE_DISCRETE;
        iv->discrete.numerator = 1;
        iv->discrete.denominator = static_cast<std::uint32_t>(m.fps[iv->index]);
        return 0;
    }
    return fail(EINVAL);
}

int UvcEmu::format(unsigned long req, v4l2_format *f, bool busy)
{
    if (f->type != V4L2_BUF_TYPE_VIDEO_CAPTURE) return fail(EINVAL);
    if (req == VIDIOC_G_FMT) {
        if (!pf_) return fail(EINVAL);
    } else {
        if (req == VIDIOC_S_FMT && (busy || streaming_ || !bufs_.empty())) return fail(EBUSY);
        if (modes_.empty()) return fail(EINVAL);
        /* as uvcvideo: the nearest listed size of that format (the first format when it is not listed) */
        const CamMode *best = nullptr;
        for (const CamMode &m : modes_) {
            if (m.fourcc != f->fmt.pix.pixelformat) continue;
            if (!best || std::abs(m.w - static_cast<int>(f->fmt.pix.width)) + std::abs(m.h - static_cast<int>(f->fmt.pix.height)) <
                             std::abs(best->w - static_cast<int>(f->fmt.pix.width)) + std::abs(best->h - static_cast<int>(f->fmt.pix.height)))
                best = &m;
        }
        if (!best) best = &modes_.front();
        if (req == VIDIOC_TRY_FMT) {
            f->fmt.pix.pixelformat = best->fourcc;
            f->fmt.pix.width = static_cast<std::uint32_t>(best->w);
            f->fmt.pix.height = static_cast<std::uint32_t>(best->h);
            return 0;
        }
        pf_ = best->fourcc;
        w_ = best->w;
        h_ = best->h;
        fps_ = best->fps.empty() ? 30 : best->fps.back();
        for (int f2 : best->fps)
            if (f2 == 30) fps_ = 30;
    }
    f->fmt.pix.pixelformat = pf_;
    f->fmt.pix.width = static_cast<std::uint32_t>(w_);
    f->fmt.pix.height = static_cast<std::uint32_t>(h_);
    f->fmt.pix.field = V4L2_FIELD_NONE;
    f->fmt.pix.bytesperline = pf_ == kYUYV ? static_cast<std::uint32_t>(w_ * 2) : 0;
    f->fmt.pix.sizeimage = static_cast<std::uint32_t>(buf_size());
    f->fmt.pix.colorspace = V4L2_COLORSPACE_SRGB;
    return 0;
}

int UvcEmu::parm(unsigned long req, v4l2_streamparm *p)
{
    if (p->type != V4L2_BUF_TYPE_VIDEO_CAPTURE) return fail(EINVAL);
    if (req == VIDIOC_S_PARM) {
        const int want = interval_fps(p->parm.capture.timeperframe.numerator, p->parm.capture.timeperframe.denominator);
        for (const CamMode &m : modes_)
            if (m.fourcc == pf_ && m.w == w_ && m.h == h_)
                for (int f2 : m.fps)
                    if (f2 == want) fps_ = want;
    }
    p->parm.capture.capability = V4L2_CAP_TIMEPERFRAME;
    p->parm.capture.timeperframe.numerator = 1;
    p->parm.capture.timeperframe.denominator = static_cast<std::uint32_t>(fps_);
    return 0;
}

int UvcEmu::reqbufs(v4l2_requestbuffers *r, bool busy)
{
    if (r->type != V4L2_BUF_TYPE_VIDEO_CAPTURE || r->memory != V4L2_MEMORY_MMAP) return fail(EINVAL);
    if (streaming_ || busy) return fail(EBUSY);
    bufs_.clear();
    queued_.clear();
    done_.clear();
    const std::uint32_t n = std::min<std::uint32_t>(r->count, kMaxBufs);
    for (std::uint32_t i = 0; i < n; ++i) {
        Buf b;
        b.mem.assign(buf_size(), 0);
        bufs_.push_back(std::move(b));
    }
    r->count = n;
    return 0;
}

int UvcEmu::querybuf(v4l2_buffer *b) const
{
    if (!mmap_buf(b) || b->index >= bufs_.size()) return fail(EINVAL);
    const Buf &x = bufs_[b->index];
    b->length = static_cast<std::uint32_t>(x.mem.size());
    b->m.offset = static_cast<std::uint32_t>(b->index * kOffsetStep);
    b->flags = (x.queued ? V4L2_BUF_FLAG_QUEUED : 0) | (x.done ? V4L2_BUF_FLAG_DONE : 0);
    return 0;
}

int UvcEmu::qbuf(v4l2_buffer *b, std::int64_t now_us)
{
    if (!mmap_buf(b) || b->index >= bufs_.size()) return fail(EINVAL);
    Buf &x = bufs_[b->index];
    if (x.queued || x.done) return fail(EINVAL);
    x.queued = true;
    queued_.emplace_back(static_cast<int>(b->index), now_us);
    return 0;
}

int UvcEmu::dqbuf(v4l2_buffer *b)
{
    if (!mmap_buf(b) || !streaming_) return fail(EINVAL);
    if (done_.empty()) return fail(EAGAIN);
    const int i = done_.front();
    done_.pop_front();
    Buf &x = bufs_[static_cast<std::size_t>(i)];
    x.done = false;
    b->index = static_cast<std::uint32_t>(i);
    b->bytesused = x.bytes;
    b->sequence = x.seq;
    b->flags = x.flags | V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC;
    b->field = V4L2_FIELD_NONE;
    b->timestamp.tv_sec = static_cast<time_t>(x.ts_us / 1000000);
    b->timestamp.tv_usec = static_cast<suseconds_t>(x.ts_us % 1000000);
    b->length = static_cast<std::uint32_t>(x.mem.size());
    return 0;
}

void *UvcEmu::map(std::size_t len, off_t offset)
{
    if (offset % kOffsetStep != 0) {
        errno = EINVAL;
        return nullptr;
    }
    const std::size_t i = static_cast<std::size_t>(offset / kOffsetStep);
    if (i >= bufs_.size() || len > bufs_[i].mem.size()) {
        errno = EINVAL;
        return nullptr;
    }
    return bufs_[i].mem.data();
}

bool UvcEmu::owns(const void *addr) const
{
    for (const Buf &b : bufs_)
        if (!b.mem.empty() && addr == b.mem.data()) return true;
    return false;
}

void UvcEmu::stream_off()
{
    streaming_ = false;
    for (Buf &x : bufs_) x.queued = x.done = false;
    queued_.clear();
    done_.clear();
}

void UvcEmu::reset()
{
    streaming_ = false;
    bufs_.clear();
    queued_.clear();
    done_.clear();
}

int UvcEmu::next_queued(std::int64_t at) const
{
    if (queued_.empty() || queued_.front().second > at) return -1;
    return queued_.front().first;
}

int UvcEmu::pop_queued()
{
    if (queued_.empty()) return -1;
    const int i = queued_.front().first;
    queued_.pop_front();
    return i;
}

void UvcEmu::complete(int i, std::size_t bytes, std::uint32_t seq, std::int64_t ts_us, std::uint32_t flags)
{
    Buf &b = bufs_[static_cast<std::size_t>(i)];
    b.bytes = static_cast<std::uint32_t>(std::min(bytes, b.mem.size()));
    b.seq = seq;
    b.ts_us = ts_us;
    b.flags = flags;
    b.queued = false;
    b.done = true;
    done_.push_back(i);
}

} // namespace vhs
