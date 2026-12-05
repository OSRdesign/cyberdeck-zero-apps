/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the Bluetooth microphone as a sound input (see bt_capture.hpp).
 */
#include "bt_capture.hpp"

#include <chrono>
#include <ctime>
#include <vector>

namespace vhs {

BtOpenResult open_bt_input(PulseApi &api, const BtInput &in)
{
    BtOpenResult r;
    if (in.source.empty()) {
        r.why = in.reason.empty() ? "the headset microphone is off" : in.reason;
        return r;
    }
    if (!api.connected()) {
        const int c = api.connect("vhs", 2000);
        if (c != 0) {
            r.why = pulse_error_text(c);
            return r;
        }
    }
    PulseCaptureRequest req;
    req.source = in.source;
    req.rate = in.rate ? in.rate : kBtRateWide;
    req.channels = 1;
    req.silence_seconds = 0; /* VHS's own silence detector (level.hpp) decides */
    req.first_frame_timeout_ms = 3000; /* the switch to call mode takes about 0.7 s */
    std::string why;
    const int e = api.open_capture(req, r.cap, &why);
    if (e != 0 || !r.cap) {
        r.cap.reset();
        r.why = why.empty() ? pulse_error_text(e) : why;
        return r;
    }
    const PulseStreamFormat f = r.cap->format();
    r.rate = f.rate ? f.rate : req.rate;
    r.channels = f.channels ? f.channels : 1;
    r.device = f.device.empty() ? in.source : f.device;
    r.ok = true;
    return r;
}

BtInputCapture::BtInputCapture(std::unique_ptr<PulseCapture> cap, FrameSink &sink, CaptureOptions opt)
    : cap_(std::move(cap)), sink_(sink), opt_(std::move(opt))
{
    const PulseStreamFormat f = cap_->format();
    fmt_.rate = f.rate;
    fmt_.channels = static_cast<std::uint16_t>(f.channels ? f.channels : 1);
    fmt_.bits = 16;
}

BtInputCapture::~BtInputCapture()
{
    stop();
}

bool BtInputCapture::start()
{
    if (running_.load()) return false;
    stop_ = false;
    {
        std::lock_guard<std::mutex> lock(m_);
        st_ = CaptureStats();
        st_.running = true;
    }
    running_ = true;
    th_ = std::thread([this] { run(); });
    return true;
}

void BtInputCapture::stop()
{
    stop_ = true;
    if (th_.joinable()) th_.join();
    cap_->close();
    running_ = false;
}

CaptureStats BtInputCapture::stats() const
{
    std::lock_guard<std::mutex> lock(m_);
    return st_;
}

namespace {
std::int64_t mono_ns()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<std::int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}
} // namespace

void BtInputCapture::run()
{
    std::vector<std::int16_t> buf(4096);
    std::uint64_t read_frames = 0, dropped = 0;
    std::int64_t last_clock = mono_ns(), last_guard = mono_ns();
    const std::int64_t clock_every = static_cast<std::int64_t>(opt_.clock_every_s * 1e9);
    CaptureError why = CaptureError::None;
    std::string msg;
    while (!stop_.load()) {
        const long n = cap_->read(buf.data(), buf.size() / fmt_.channels, 50);
        if (n < 0) { /* the stream ended: the server killed it (the headset left or changed profile) or moved it */
            why = CaptureError::Unplugged;
            msg = pulse_error_text(static_cast<int>(n));
            break;
        }
        if (n > 0) {
            const size_t got = sink_.write(buf.data(), static_cast<size_t>(n));
            read_frames += static_cast<std::uint64_t>(n);
            if (got < static_cast<size_t>(n)) dropped += static_cast<std::uint64_t>(n) - got;
            if (opt_.on_period) opt_.on_period(buf.data(), static_cast<size_t>(n), fmt_);
            const std::int64_t now = mono_ns();
            if (opt_.on_clock && now - last_clock >= clock_every) {
                PulseLatency lat;
                const std::int64_t age = cap_->latency(lat) == 0 ? static_cast<std::int64_t>(lat.total_ms * 1e6) : 0;
                opt_.on_clock(now - age, read_frames);
                last_clock = now;
            }
        }
        const std::int64_t now = mono_ns();
        if (now - last_guard >= 1000000000LL) { /* the identity guard: still the source asked for? */
            last_guard = now;
            if (read_frames > 0 && !cap_->source_identity_ok()) {
                why = CaptureError::Unplugged;
                msg = "the sound server moved the stream to another input";
                break;
            }
        }
        {
            std::lock_guard<std::mutex> lock(m_);
            st_.frames_captured = read_frames;
            st_.frames_dropped = dropped;
        }
    }
    std::lock_guard<std::mutex> lock(m_);
    st_.frames_captured = read_frames;
    st_.frames_dropped = dropped;
    st_.running = false;
    if (why != CaptureError::None && !stop_.load()) {
        st_.stop_reason = why;
        st_.last_error = why;
        st_.message = msg;
    }
    running_ = false;
}

} // namespace vhs
