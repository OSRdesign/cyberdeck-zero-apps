/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a network camera's microphone as a sound input (see net_capture.hpp).
 */
#include "net_capture.hpp"

#include <cmath>
#include <cstdio>

namespace vhs {

NetAudioCapture::NetAudioCapture(net::NetAudioQueue &queue, FrameSink &sink, CaptureOptions opt, int rate, net::NetMicLink *link)
    : q_(queue), sink_(sink), opt_(std::move(opt)), link_(link)
{
    fmt_.rate = static_cast<std::uint32_t>(rate > 0 ? rate : kNetMicRate);
    fmt_.channels = 1;
    fmt_.bits = 16;
}

NetAudioCapture::~NetAudioCapture()
{
    stop();
}

bool NetAudioCapture::start()
{
    if (running_.load()) return false;
    if (th_.joinable()) th_.join(); /* ended by itself before */
    stop_ = false;
    q_.clear(); /* what came before the start is not this input's */
    {
        std::lock_guard<std::mutex> lock(m_);
        st_ = CaptureStats();
        st_.running = true;
        cnt_ = NetCaptureCounters();
    }
    running_ = true;
    th_ = std::thread([this] { run(); });
    return true;
}

void NetAudioCapture::stop()
{
    stop_ = true;
    if (th_.joinable()) th_.join();
    running_ = false;
}

CaptureStats NetAudioCapture::stats() const
{
    std::lock_guard<std::mutex> lock(m_);
    return st_;
}

NetCaptureCounters NetAudioCapture::counters() const
{
    std::lock_guard<std::mutex> lock(m_);
    return cnt_;
}

void NetAudioCapture::run()
{
    const int rate = static_cast<int>(fmt_.rate);
    const std::uint64_t dropped0 = q_.dropped();
    const std::int64_t clock_every_us = static_cast<std::int64_t>(opt_.clock_every_s * 1e6);
    bool first = true;
    std::uint64_t track = 0, next_track_pos = 0;
    std::int64_t next_host_us = 0, last_clock_host = 0;
    std::uint64_t pos = 0, read_frames = 0, dropped = 0, lost = 0;
    std::uint32_t overruns = 0;
    NetCaptureCounters cnt;
    CaptureError why = CaptureError::None;
    std::string msg;
    net::NetAudioChunk c;
    while (!stop_.load()) {
        if (link_ && link_->refused()) {
            why = CaptureError::Unplugged;
            msg = "the camera refused VHS";
            break;
        }
        if (!q_.pop(c, 50)) continue;
        ++cnt.chunks;
        const std::uint64_t n = c.samples.size();
        if (c.rate != rate || n == 0) {
            if (c.rate != rate) ++cnt.wrong_rate;
            continue;
        }
        std::uint64_t gap = 0;
        if (first) {
            ++cnt.tracks;
        } else if (c.track == track) {
            gap = c.track_pos > next_track_pos ? c.track_pos - next_track_pos : 0;
        } else { /* another track: the hole from the deck times */
            ++cnt.tracks;
            const std::int64_t d = c.host_us - next_host_us;
            if (d > 0) {
                if (d > kNetMaxGapS * 1000000) {
                    ++cnt.unfilled;
                } else {
                    gap = static_cast<std::uint64_t>(std::llround(static_cast<double>(d) * rate / 1e6));
                }
            }
        }
        if (gap > 0) {
            if (opt_.on_gap) opt_.on_gap(gap);
            pos += gap;
            lost += gap;
            ++overruns;
            ++cnt.gaps;
            cnt.gap_samples += gap;
        }
        if (opt_.on_clock && c.host_us > 0 && (first || c.host_us - last_clock_host >= clock_every_us)) {
            opt_.on_clock(c.host_us * 1000, pos);
            last_clock_host = c.host_us;
            ++cnt.clocks;
        }
        first = false;
        const std::size_t got = sink_.write(c.samples.data(), static_cast<std::size_t>(n));
        if (got < n) dropped += n - got;
        if (opt_.on_period) opt_.on_period(c.samples.data(), static_cast<std::size_t>(n), fmt_);
        read_frames += n;
        pos += n;
        track = c.track;
        next_track_pos = c.track_pos + n;
        next_host_us = c.host_us + static_cast<std::int64_t>(std::llround(static_cast<double>(n) * 1e6 / rate));
        cnt.queue_dropped = q_.dropped() - dropped0;
        std::lock_guard<std::mutex> lock(m_);
        st_.frames_captured = read_frames;
        st_.frames_dropped = dropped;
        st_.frames_lost_xrun = lost;
        st_.overruns = overruns;
        if (gap > 0) st_.last_error = CaptureError::Overrun;
        cnt_ = cnt;
    }
    std::lock_guard<std::mutex> lock(m_);
    st_.frames_captured = read_frames;
    st_.frames_dropped = dropped;
    st_.frames_lost_xrun = lost;
    st_.overruns = overruns;
    cnt.queue_dropped = q_.dropped() - dropped0;
    cnt_ = cnt;
    st_.running = false;
    if (why != CaptureError::None && !stop_.load()) {
        st_.stop_reason = why;
        st_.last_error = why;
        st_.message = msg;
    }
    running_ = false;
}

} // namespace vhs
