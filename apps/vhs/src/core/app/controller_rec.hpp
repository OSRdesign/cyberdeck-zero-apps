/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the Controller's recording session (shared by controller.cpp and controller_mic.cpp). Private to the app model.
 */
#pragma once

#include "controller.hpp"
#include "live/clock.hpp"
#include "play/pulse/fake_pulse.hpp"

#include <cmath>
#include <thread>

namespace vhs {

/* One recording: the recorder, the microphone's capture and its lamp, and the capture thread's tap into the recorder.
 * Declared so that the audio capture goes first, then the recorder (its sink), then the lamp (its period callback). */
struct Controller::RecSession : FrameTap {
    SoundLevel level;
    std::unique_ptr<Recorder> rec;
    std::unique_ptr<ProcessingSink> proc;      /* 0.4.0 (P2d): gain, low cut, limiter, mute, the meter: between the capture and the recorder */
    std::unique_ptr<AudioCapture> audio;       /* an ALSA card */
    std::unique_ptr<BtInputCapture> bt_audio;  /* a Bluetooth headset through the sound server */
    std::unique_ptr<NetAudioCapture> net_audio; /* 0.9.0: the network camera's microphone (its /av) */
    std::string sound_name;                    /* the input's name for the toast ("USB Audio Device") */
    bool has_audio() const { return audio || bt_audio || net_audio; }
    bool audio_running() const
    {
        return audio ? audio->running() : bt_audio ? bt_audio->running() : (net_audio && net_audio->running());
    }
    CaptureStats audio_stats() const
    {
        return audio ? audio->stats() : bt_audio ? bt_audio->stats() : net_audio ? net_audio->stats() : CaptureStats();
    }
    void stop_audio()
    {
        if (audio) audio->stop();
        if (bt_audio) bt_audio->stop();
        if (net_audio) net_audio->stop();
    }
    void reset_audio()
    {
        audio.reset();
        bt_audio.reset();
        net_audio.reset();
    }
    /* 0.9.0 (066 V6): a scene from a network camera (the router's: it outlives the scene) and its hold */
    net::NetCamera *net_cam = nullptr;
    bool net = false;           /* 0.9.0 (066 V8): from a network camera (the router's, or the scenes' stand-in: net_cam null) */
    std::string net_name;       /* "Garden cam" */
    int net_hold_before = -1;   /* the camera's hold before the scene (given back at its end) */
    bool net_away = false;      /* held now */
    std::int64_t net_away_ms = 0; /* for this long */
    std::uint64_t net_holds = 0; /* the camera's holds counted so far (a new one that ended in a reconnect: "is back") */
    std::int64_t net_timer_ms = 0; /* 0.9.0: the REC timer shown last (it never goes back: rec_timer_ms) */
    ModeReq mode;
    std::string mic;            /* "CM969 16000 Hz 2 ch" for the log */
    bool held = false;          /* the Video size is held on the capture thread */
    bool audio_ended = false;
    bool other_sound = false;   /* 0.1.2: the input is a card that is not the camera's */
    bool stopping = false;
    bool first_logged = false;
    std::uint64_t losses = 0;   /* the camera's losses at REC */
    std::uint64_t gen = 0;      /* the stream session at REC (a later one: the stream switched for the scene) */
    ModeReq from;               /* the mode streaming at REC */
    int mic_ms = -1;            /* matching and opening the microphone */
    std::int64_t pressed_ms = 0;
    RecFormat fmt;              /* P2a: the format of this scene */
    std::string label;          /* "H.264 720p": the chip beside the timer */
    bool h264 = false;
    bool photo_ok = true;       /* the scene's frames are JPEGs (a YUYV scene has none to keep) */
    void tap_frame(const std::uint8_t *data, std::size_t n, std::int64_t ts_us, const ModeReq &m) override
    {
        (void)m;
        rec->push_video(data, n, ts_us);
    }
};

/* the Microphone page's open input and the scenes' fake Bluetooth tone (controller_mic.cpp) */
struct MicNullSink : FrameSink {
    size_t write(const void *, size_t n) override { return n; }
};

/* The fake sound server's streams get a 440 Hz tone at -20 dBFS at the real-time pace (the scenes' Bluetooth microphone). */
struct Controller::BtFeeder {
    std::shared_ptr<FakePulse> pulse;
    std::thread th;
    std::atomic<bool> stop{false};
    explicit BtFeeder(std::shared_ptr<FakePulse> p) : pulse(std::move(p)) { th = std::thread([this] { run(); }); }
    ~BtFeeder()
    {
        stop = true;
        if (th.joinable()) th.join();
    }
    void run()
    {
        std::vector<std::uint64_t> sent;
        const std::int64_t t0 = mono_ms();
        std::vector<std::int16_t> buf;
        while (!stop.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            const std::int64_t el = mono_ms() - t0;
            std::lock_guard<std::recursive_mutex> lock(pulse->lock());
            if (sent.size() < pulse->streams.size()) sent.resize(pulse->streams.size(), 0);
            for (std::size_t i = 0; i < pulse->streams.size(); ++i) {
                FakeStream &s = pulse->streams[i];
                if (!s.capture || !s.open || !s.cap || s.rate == 0) continue;
                const std::uint64_t due = static_cast<std::uint64_t>(el) * s.rate / 1000;
                if (due <= sent[i]) continue;
                const std::size_t n = static_cast<std::size_t>(due - sent[i]);
                buf.resize(n * (s.channels ? s.channels : 1));
                for (std::size_t k = 0; k < n; ++k) {
                    const double v = 3276.0 * std::sin(2.0 * M_PI * 440.0 * static_cast<double>(sent[i] + k) / s.rate);
                    for (unsigned c = 0; c < (s.channels ? s.channels : 1); ++c) buf[k * (s.channels ? s.channels : 1) + c] = static_cast<std::int16_t>(v);
                }
                pulse->deliver(i, buf.data(), n);
                sent[i] = due;
            }
        }
    }
};

struct Controller::MicProbe {
    SoundPlan plan;
    MicNullSink sink;
    SoundLevel level;
    std::unique_ptr<ProcessingSink> proc;
    std::unique_ptr<AudioCapture> audio;
    std::unique_ptr<BtInputCapture> bt;
    std::unique_ptr<net::NetMicLink> link;  /* 0.9.0: a network camera's sound-only /av (declared before its reader) */
    std::unique_ptr<NetAudioCapture> net;
    net::NetCamera *net_cam = nullptr;      /* the camera the link belongs to (told when it closes) */
    std::unique_ptr<MicLevel> lvl;
    std::string desc;  /* the card's descriptor: the key of its saved level */
    int pct = -1;
    bool problem = false;
    bool none = false;
};

} // namespace vhs
