/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.9.0 (report 066 4.4, 7.7 and 7.8, task V5): a network camera's microphone as a sound input. The same shape as
 * BtInputCapture (bt_capture.hpp) and AudioCapture: a thread, a FrameSink, CaptureOptions (on_period for the meter, on_gap,
 * on_clock), CaptureStats. It reads the camera's sound chunks (net/net_camera.hpp NetAudioChunk) from a NetAudioQueue:
 *
 *   recording        NetCamera::audio(): the camera's own /av, the picture's connection (one connection for both)
 *   Microphone page  a NetMicLink's queue (net/net_mic.hpp: /av?video=0, the camera is released while Settings shows)
 *
 * The stream of samples it gives starts at position 0 with the first chunk after start() (what was queued before is
 * dropped); every chunk then goes to the sink in order, and a hole before one is told with on_gap(n) first, n samples of
 * silence (the recorder writes them), so the positions keep the camera's own count:
 *   - the same track (one /av session; reconnects of the same boot keep it, net_camera.hpp): the hole is the difference of
 *     the chunk's place on the track and where the last one ended: the camera's lost samples (PCM's lost flag), chunks the
 *     queue dropped when nobody read it in time, and the time a Wi-Fi drop took (the camera clock's own count);
 *   - another track (a new STREAMON: the size switch for the scene, a wake; a new connection of the link): the hole is the
 *     deck time between the end of the last chunk and the start of this one (both through the same ClockMap), at most
 *     kNetMaxGapS (a longer one is counted and not filled);
 *   - each hole counts as an overrun (stats().overruns, frames_lost_xrun the samples).
 * on_clock(deck ns, position) comes with the first chunk and then every clock_every_s of the chunks' deck times: a chunk's
 * first sample at its deck time (the camera's capture time through the ClockMap, the same mapping as the pictures', so a
 * mapping error moves both alike: AvSync's line holds the sync). A chunk at another rate than the format's is dropped
 * (counted). With a link (the Microphone page): the link refused (a token the camera no longer takes) ends the thread, as
 * an unplugged card does (stop_reason Unplugged). LVGL-free.
 */
#pragma once

#include "alsa/audio_capture.hpp"
#include "net/net_camera.hpp"
#include "net/net_mic.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <thread>

namespace vhs {

constexpr int kNetMicRate = 16000;      /* the camera's default (PROTOCOL.md: mic_rate 16000 or 32000) */
constexpr std::int64_t kNetMaxGapS = 30; /* a hole between two tracks longer than this is not filled */

struct NetCaptureCounters {
    std::uint64_t chunks = 0;        /* taken from the queue */
    std::uint64_t gaps = 0;          /* holes told with on_gap */
    std::uint64_t gap_samples = 0;   /* their samples */
    std::uint64_t tracks = 0;        /* tracks seen (1 + the switches) */
    std::uint64_t wrong_rate = 0;    /* chunks dropped for their rate */
    std::uint64_t unfilled = 0;      /* holes over kNetMaxGapS, not filled */
    std::uint64_t clocks = 0;        /* on_clock pairs given */
    std::uint64_t queue_dropped = 0; /* chunks the queue dropped while this ran (in the holes above) */
};

class NetAudioCapture {
public:
    /* `queue` and `sink` (and `link` when given) must outlive the capture. rate: the format's (the camera's HELLO). */
    NetAudioCapture(net::NetAudioQueue &queue, FrameSink &sink, CaptureOptions opt = CaptureOptions(), int rate = kNetMicRate,
                    net::NetMicLink *link = nullptr);
    ~NetAudioCapture();
    NetAudioCapture(const NetAudioCapture &) = delete;
    NetAudioCapture &operator=(const NetAudioCapture &) = delete;

    bool start(); /* drops what is queued, starts the thread; false when it runs */
    void stop();  /* joins; safe twice */
    bool running() const { return running_.load(); }
    CaptureStats stats() const;
    NetCaptureCounters counters() const;
    const AudioFormat &format() const { return fmt_; }

private:
    void run();
    net::NetAudioQueue &q_;
    FrameSink &sink_;
    CaptureOptions opt_;
    AudioFormat fmt_;
    net::NetMicLink *link_;
    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false};
    mutable std::mutex m_;
    CaptureStats st_;         /* m_ */
    NetCaptureCounters cnt_;  /* m_ */
};

} // namespace vhs
