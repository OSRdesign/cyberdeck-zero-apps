/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a network camera's microphone on a connection of its own (see net_mic.hpp).
 */
#include "net/net_mic.hpp"

#include "live/clock.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vhs {
namespace net {

const char *net_mic_state_name(NetMicState s)
{
    switch (s) {
    case NetMicState::Idle: return "idle";
    case NetMicState::Connecting: return "connecting";
    case NetMicState::Streaming: return "streaming";
    case NetMicState::Busy: return "busy";
    case NetMicState::Refused: return "refused";
    case NetMicState::Stopped: return "stopped";
    }
    return "?";
}

NetMicLinkConfig mic_link_config(const NetCamConfig &cam)
{
    NetMicLinkConfig c;
    c.host = cam.host;
    c.port = cam.port;
    c.token = cam.token;
    c.connect_timeout_ms = cam.connect_timeout_ms;
    c.hello_timeout_ms = cam.hello_timeout_ms;
    c.stall_ms = cam.stall_ms;
    c.retry_ms = cam.retry_ms;
    c.queue_chunks = cam.audio_queue_chunks;
    return c;
}

NetMicLink::NetMicLink(NetMicLinkConfig cfg) : cfg_(std::move(cfg)), queue_(cfg_.queue_chunks)
{
}

NetMicLink::~NetMicLink()
{
    stop();
    wipe(cfg_.token);
}

bool NetMicLink::start()
{
    if (th_.joinable()) return false;
    stop_ = false;
    state_ = NetMicState::Connecting;
    th_ = std::thread([this] { run(); });
    return true;
}

void NetMicLink::stop()
{
    stop_ = true;
    {
        std::lock_guard<std::mutex> lk(io_m_);
        if (live_) live_->cancel();
    }
    {
        std::lock_guard<std::mutex> lk(wait_m_);
    }
    wait_cv_.notify_all();
    if (th_.joinable()) th_.join();
    if (state_.load() != NetMicState::Refused && state_.load() != NetMicState::Idle) state_ = NetMicState::Stopped;
}

bool NetMicLink::wait_ms(int ms)
{
    std::unique_lock<std::mutex> lk(wait_m_);
    wait_cv_.wait_for(lk, std::chrono::milliseconds(std::max(0, ms)), [this] { return stop_.load(); });
    return !stop_.load();
}

bool NetMicLink::connect_once(std::unique_ptr<HttpStream> &st, RecordParser &parser, NetEvent &ev)
{
    AvRequest a;
    a.video = false;
    a.audio = true;
    HttpRequest r;
    r.host = cfg_.host;
    r.port = cfg_.port;
    r.path = av_path(a);
    r.token = cfg_.token;
    r.connect_timeout_ms = cfg_.connect_timeout_ms;
    r.io_timeout_ms = cfg_.hello_timeout_ms;
    st.reset(new HttpStream());
    {
        std::lock_guard<std::mutex> lk(io_m_);
        if (stop_.load()) {
            wipe(r.token);
            st.reset();
            ev = NetEvent::StartUnreachable;
            return false;
        }
        live_ = st.get();
    }
    auto give_up = [&](NetEvent e) {
        {
            std::lock_guard<std::mutex> lk(io_m_);
            live_ = nullptr;
        }
        st.reset();
        ev = e;
        return false;
    };
    const bool opened = st->open(r);
    wipe(r.token);
    if (!opened) return give_up(http_error_event(st->error(), true));
    if (st->status() != 200) {
        std::string body, code, msg;
        st->read_all(body, 4096, 1000, mono_us() + 1500000);
        parse_error_body(body, code, msg);
        return give_up(refusal_event(st->status(), code));
    }
    if (header_value(st->head().headers, "Content-Type").compare(0, std::strlen(kAvContentType), kAvContentType) != 0)
        return give_up(NetEvent::BadAnswer);
    parser.reset();
    const std::int64_t deadline = mono_us() + static_cast<std::int64_t>(cfg_.hello_timeout_ms) * 1000;
    std::vector<char> buf(16384);
    for (;;) {
        if (stop_.load()) return give_up(NetEvent::StartUnreachable);
        const std::int64_t left = deadline - mono_us();
        if (left <= 0) return give_up(NetEvent::StartTimeout);
        std::size_t got = 0;
        const HttpStream::Io io = st->read(buf.data(), buf.size(), static_cast<int>(std::min<std::int64_t>(50, left / 1000 + 1)), got);
        if (io == HttpStream::Io::Data) {
            parser.feed(buf.data(), got);
            Record rec;
            if (parser.next(rec)) {
                Hello h;
                if (!rec.is(RecType::Hello) || !parse_hello(rec.payload, h)) return give_up(NetEvent::BadAnswer);
                clock_.begin(h.boot_id);
                clock_.observe(rec.h.t_us, mono_us());
                if (h.rate > 0) rate_ = h.rate;
                ++track_; /* every connection: a new track (positions count from 0 again) */
                have_pcm_ = false;
                track_pos_next_ = pcm_next_pos_ = 0;
                return true;
            }
        } else if (io != HttpStream::Io::Again) {
            return give_up(st->error() == HttpError::Cancelled ? NetEvent::StartUnreachable : http_error_event(st->error(), true));
        }
    }
}

void NetMicLink::deliver(const Record &r)
{
    if (r.is(RecType::Pcm)) {
        PcmChunk p;
        if (!parse_pcm(r, p)) return;
        NetAudioChunk c;
        c.track = track_;
        c.pos = p.pos;
        c.dev_us = p.t_us;
        c.host_us = clock_.to_host(p.t_us);
        c.rate = rate_.load();
        const std::uint64_t n = p.samples.size();
        const std::uint64_t gap = have_pcm_ && p.pos > pcm_next_pos_ ? p.pos - pcm_next_pos_ : 0;
        c.gap = gap;
        c.track_pos = have_pcm_ ? track_pos_next_ + gap : 0;
        have_pcm_ = true;
        track_pos_next_ = c.track_pos + n;
        pcm_next_pos_ = p.pos + n;
        c.samples = std::move(p.samples);
        queue_.push(std::move(c));
        chunks_.fetch_add(1);
        return;
    }
    if (r.is(RecType::Clock) || r.is(RecType::Stats) || r.is(RecType::Event)) clock_.observe(r.h.t_us, mono_us());
}

void NetMicLink::run()
{
    const std::int64_t t0 = mono_us();
    std::unique_ptr<HttpStream> st;
    RecordParser parser;
    std::vector<char> buf(32768);
    bool said_busy = false;
    while (!stop_.load()) {
        NetEvent ev = NetEvent::StartUnreachable;
        if (!connect_once(st, parser, ev)) {
            if (stop_.load()) break;
            if (ev == NetEvent::Refused) {
                state_ = NetMicState::Refused;
                std::fprintf(stderr, "[vhs] netmic %s:%d: refused (pair the camera again)\n", cfg_.host.c_str(), cfg_.port);
                break;
            }
            const bool own_busy = ev == NetEvent::Busy && mono_us() - t0 < static_cast<std::int64_t>(cfg_.busy_grace_ms) * 1000;
            if (ev == NetEvent::Busy && !own_busy) {
                state_ = NetMicState::Busy;
                if (!said_busy) std::fprintf(stderr, "[vhs] netmic %s:%d: the camera streams to another client\n", cfg_.host.c_str(), cfg_.port);
                said_busy = true;
            } else if (!own_busy) {
                state_ = NetMicState::Connecting;
            }
            if (!wait_ms(own_busy ? 100 : cfg_.retry_ms)) break;
            continue;
        }
        said_busy = false;
        connections_.fetch_add(1);
        state_ = NetMicState::Streaming;
        std::fprintf(stderr, "[vhs] netmic %s:%d: sound only, streaming\n", cfg_.host.c_str(), cfg_.port);
        std::int64_t last = mono_us();
        {
            Record rec;
            while (parser.next(rec)) deliver(rec);
        }
        const char *why = nullptr;
        while (!stop_.load() && !why) {
            std::size_t got = 0;
            const HttpStream::Io io = st->read(buf.data(), buf.size(), 50, got);
            const std::int64_t now = mono_us();
            if (io == HttpStream::Io::Data) {
                parser.feed(buf.data(), got);
                Record rec;
                while (parser.next(rec)) {
                    last = now;
                    if (rec.is(RecType::End)) {
                        why = "END";
                        break;
                    }
                    deliver(rec);
                }
                if (parser.resyncs() > 1000) why = "not a stream";
            } else if (io == HttpStream::Io::Again) {
                if (now - last > static_cast<std::int64_t>(cfg_.stall_ms) * 1000) why = "stall";
            } else {
                why = io == HttpStream::Io::End ? "closed" : http_error_text(st->error());
            }
        }
        {
            std::lock_guard<std::mutex> lk(io_m_);
            live_ = nullptr;
        }
        st.reset();
        if (stop_.load()) break;
        state_ = NetMicState::Connecting;
        std::fprintf(stderr, "[vhs] netmic %s:%d: lost (%s), connecting again\n", cfg_.host.c_str(), cfg_.port, why);
    }
    {
        std::lock_guard<std::mutex> lk(io_m_);
        live_ = nullptr;
    }
    st.reset();
}

} // namespace net
} // namespace vhs
