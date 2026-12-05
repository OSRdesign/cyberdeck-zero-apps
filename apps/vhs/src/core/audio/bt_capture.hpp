/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2d): a Bluetooth headset's microphone as the sound input of a scene. The sound server (PipeWire through
 * pipewire-pulse, or PulseAudio) owns the headset: its call-mode source is opened as one PulseCapture stream on the EXACT source
 * (never "default"), at the call rate (16 kHz mSBC, 8 kHz CVSD), mono, with Cassette's guards (PA_STREAM_DONT_MOVE and the
 * PipeWire dont-reconnect / dont-fallback properties set by PulseApi::open_capture; the identity guard below: a stream the server
 * moved or killed ends the sound, no frame of another microphone is ever recorded). BtInputCapture reads the stream on its own
 * thread into a FrameSink, as AudioCapture does for an ALSA card, so the recorder, the processing chain, the meter and the silence
 * detector do not care where the sound comes from; the recorder's clock gets (time, position) pairs from the frames read. The
 * model of which devices are listed and which source to open is play/pulse/bt_input.hpp (Cassette's, through Vinyl). LVGL-free.
 */
#pragma once

#include "alsa/audio_capture.hpp"
#include "play/pulse/bt_input.hpp"
#include "play/pulse/pulse_api.hpp"

#include <atomic>
#include <memory>
#include <string>
#include <thread>

namespace vhs {

struct BtOpenResult {
    bool ok = false;
    std::unique_ptr<PulseCapture> cap;
    std::uint32_t rate = 0;
    unsigned channels = 1;
    std::string device;  /* the source the stream is attached to */
    std::string why;     /* not ok: a sentence for the toast ("the sound server is not running") */
};

/* Connects the server when it is not, opens `in.source` at in.rate, mono. */
BtOpenResult open_bt_input(PulseApi &api, const BtInput &in);

class BtInputCapture {
public:
    BtInputCapture(std::unique_ptr<PulseCapture> cap, FrameSink &sink, CaptureOptions opt = CaptureOptions());
    ~BtInputCapture();
    BtInputCapture(const BtInputCapture &) = delete;
    BtInputCapture &operator=(const BtInputCapture &) = delete;

    bool start();
    void stop(); /* joins; safe twice */
    bool running() const { return running_.load(); }
    /* the same record as AudioCapture's: frames read, and why the thread ended by itself (Unplugged: the server killed the stream,
     * the headset went away or switched profile) */
    CaptureStats stats() const;
    const AudioFormat &format() const { return fmt_; }
    PulseCapture &stream() { return *cap_; }

private:
    void run();
    std::unique_ptr<PulseCapture> cap_;
    FrameSink &sink_;
    CaptureOptions opt_;
    AudioFormat fmt_;
    std::thread th_;
    std::atomic<bool> stop_{false}, running_{false};
    mutable std::mutex m_;
    CaptureStats st_;
};

} // namespace vhs
