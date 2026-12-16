/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a network camera's microphone on a connection of its own (report 066 7.8, task V5). While Settings shows (the
 * Microphone page's meter) the camera is released, so the sound comes from GET /av?video=0&audio=1: no picture, the
 * camera's PCM records into a NetAudioQueue as NetCamera does while it streams (net_camera.hpp), read by NetAudioCapture
 * (audio/net_capture.hpp) the same way. Recording never uses this: it rides on the camera's own /av (one connection).
 *
 *   start   a thread connects, then reads; a stream that goes quiet for stall_ms or closes is connected again at once,
 *           then every retry_ms, as long as the link runs (each connection is a new track: the reader takes the gap from
 *           the deck times); 409 busy right after VHS's own stream closed (the camera has not seen it go yet) is asked again
 *           for busy_grace_ms, then it is another client (Busy, retried every retry_ms)
 *   refused a token the camera refuses (401, 403, 429) ends the link: state Refused (the token is not asked again)
 *   times   each chunk's camera time on the deck's clock through a ClockMap of its own (HELLO and CLOCK records)
 * The token lives in the config copy only (wiped at the end) and is never printed; the log names the host and the event.
 * LVGL-free.
 */
#pragma once

#include "net/clock_map.hpp"
#include "net/net_camera.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace vhs {
namespace net {

enum class NetMicState { Idle, Connecting, Streaming, Busy, Refused, Stopped };
const char *net_mic_state_name(NetMicState s);

struct NetMicLinkConfig {
    std::string host = "127.0.0.1";
    int port = 80;
    std::string token;          /* memory only, never logged */
    int connect_timeout_ms = 2000;
    int hello_timeout_ms = 3000;
    int stall_ms = 3000;
    int retry_ms = 2000;
    int busy_grace_ms = 2500;   /* 409 within this of the start: VHS's own stream that just closed */
    std::size_t queue_chunks = 256;
};

/* The link's settings from a camera's (its address, token and timeouts). */
NetMicLinkConfig mic_link_config(const NetCamConfig &cam);

class NetMicLink {
public:
    explicit NetMicLink(NetMicLinkConfig cfg);
    ~NetMicLink();
    NetMicLink(const NetMicLink &) = delete;
    NetMicLink &operator=(const NetMicLink &) = delete;

    bool start();  /* false when it runs already */
    void stop();   /* cancels the connection and joins; safe twice */
    NetAudioQueue &queue() { return queue_; }
    NetMicState state() const { return state_.load(); }
    bool refused() const { return state_.load() == NetMicState::Refused; }
    std::uint64_t connections() const { return connections_.load(); }
    std::uint64_t chunks() const { return chunks_.load(); }
    int rate() const { return rate_.load(); }

private:
    void run();
    bool connect_once(std::unique_ptr<HttpStream> &st, RecordParser &parser, NetEvent &ev);
    void deliver(const Record &r);
    bool wait_ms(int ms);

    NetMicLinkConfig cfg_;
    NetAudioQueue queue_;
    std::thread th_;
    std::atomic<bool> stop_{false};
    std::atomic<NetMicState> state_{NetMicState::Idle};
    std::atomic<std::uint64_t> connections_{0}, chunks_{0};
    std::atomic<int> rate_{16000};
    std::mutex io_m_;
    HttpStream *live_ = nullptr; /* io_m_: the connection to cancel */
    std::mutex wait_m_;
    std::condition_variable wait_cv_;
    /* the thread's */
    ClockMap clock_;
    std::uint64_t track_ = 0;
    bool have_pcm_ = false;
    std::uint64_t track_pos_next_ = 0, pcm_next_pos_ = 0;
};

} // namespace net
} // namespace vhs
