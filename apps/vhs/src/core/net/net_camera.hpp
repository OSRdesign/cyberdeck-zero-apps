/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a network camera behind the V4l2Api seam (report 066 7.1, 7.4, 7.5 and 7.7, task V3). NetCamera answers the capture
 * thread's calls the way a USB camera does, so recording, photos, time-lapse, Edit and Merge work unchanged:
 *
 *   open        GET /info (the mode list, the identity, the boot id) and GET /controls; errors per the errno map
 *               (errno_map.hpp: unreachable ENOENT, another camera ENXIO, a refused token EACCES ...)
 *   QUERYCAP    driver "vhs-netcam", card = the camera's name, bus "net:<host>:<port>"
 *   ENUM_*      MJPEG only: /info's sizes, largest first, each with its rates (cam_api.hpp)
 *   S_FMT ...   the shared emulation (camera/uvc_emu.hpp): the nearest size, EBUSY while streaming or with buffers
 *   QUERYCTRL   the camera's controls with V4L2 ids (cam_api.hpp), cached at open and refreshed by every write and by
 *   G/S_CTRL    the stream's control EVENTs; S_CTRL is POST /controls (all or nothing on the camera)
 *   REQBUFS ... the shared mmap buffers; a JPEG record fills the oldest queued buffer (none queued: the frame is dropped
 *               and its sequence number skipped, as the driver does); its timestamp is the camera's capture time mapped
 *               to CLOCK_MONOTONIC by the ClockMap (clock_map.hpp); a frame whose size is not the one set is flagged
 *               V4L2_BUF_FLAG_ERROR (the capture thread counts it and drops it)
 *   STREAMON    GET /av?size=<name>&q=..&fps=<rate>&video=1&audio=.. and its HELLO (a size switch, a hold for the Light
 *               photo and the time-lapse's wake are a STREAMOFF and a STREAMON, as on a USB camera)
 *   STREAMOFF   closes /av (the camera stops its sensor: the time-lapse's sleep)
 *   poll_in     a frame ready (POLLIN); not streaming POLLERR; gone POLLERR | POLLHUP (as uvcvideo after an unplug)
 *
 * The hold (7.7). A transport thread reads /av. When the stream goes quiet (no record for stall_ms, the connection
 * closed) it reconnects at once, then every retry_ms; meanwhile poll_in times out (no frame, no errno) and a stream that
 * comes back within hold_ms (3 s; 10 s while recording: set_hold_ms) goes on in the same capture session. Past the hold,
 * or at once for a new boot id, a camera time going back, an END record or a refused token, the device is gone: DQBUF
 * answers ENODEV and the capture thread's loss path takes over (Lost, NotBack; back with the same identity within its
 * window: Streaming again, as a replug).
 *
 * Sound (the seam V5 consumes). Every PCM record goes into audio() as a NetAudioChunk: the samples, their camera time,
 * their deck time through the same ClockMap as the picture, and their place on a deck-side track that runs across
 * reconnects of the same boot (the camera's positions count from 0 at every /av stream, so the gap a reconnect leaves is
 * taken from the camera's clock). A recorder writes `gap` samples of silence, then the samples, and gives AvSync the
 * pair (host_us, track_pos).
 *
 * The token is held in memory only: it goes into the Authorization header of each request (http_client.hpp wipes the
 * request bytes) and is never printed. Nothing here logs more than the host, the port and the event.
 * LVGL-free.
 */
#pragma once

#include "camera/camera.hpp"
#include "camera/uvc_emu.hpp"
#include "camera/v4l2_api.hpp"
#include "net/cam_api.hpp"
#include "net/clock_map.hpp"
#include "net/errno_map.hpp"
#include "net/http_client.hpp"
#include "net/proto.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace vhs {
namespace net {

constexpr int kNetFdBase = 0x4E000000; /* network cameras' descriptors: far above any the kernel gives */
constexpr int kNetFdSpan = 256;        /* descriptors per camera */

/* "net:<host>:<port>" (the port may be left out: 80). */
std::string net_path(const std::string &host, int port);
bool parse_net_path(const std::string &path, std::string &host, int &port);
bool is_net_path(const std::string &path);

/* 4.4 (task V5): the deck's own correction of the picture times, in microseconds subtracted from every JPEG's deck time
 * (a positive value moves the picture earlier against the sound). The camera already stamps the start of read-out and
 * subtracts its own `video_bias_us` setting; what is left is measured once on the board with the clap test (board step
 * B138: film a clap close to the camera, read the offset in the file, set this, repeat until it is under 20 ms). 0 until
 * B138 has been run. The calibration hook: NetCamConfig::video_bias_us / set_video_bias_us(), from the app the
 * environment variable VHS_NET_VIDEO_BIAS_US (controller.cpp), so B138 needs no rebuild. */
constexpr int kNetVideoBiasUs = 0;

struct NetCamConfig {
    std::string host = "127.0.0.1";
    int port = 80;
    std::string token;         /* memory only, never logged */
    std::string expect_id;     /* the camera's id from pairing ("" = any): another id at the address is not this camera */
    std::string name;          /* the saved name, until /info answers */
    int quality = -1;          /* the stream's JPEG quality (-1: the camera's stored one) */
    bool audio = true;         /* ask for the sound */
    int hold_ms = 3000;        /* 7.7: lost this long, the camera is gone (10 s while recording: set_hold_ms) */
    int stall_ms = 3000;       /* no record this long: the connection is given up and made again */
    int retry_ms = 2000;       /* reconnects: at once, then this often */
    int connect_timeout_ms = 2000;
    int hello_timeout_ms = 3000;
    int info_timeout_ms = 3000;   /* /info and /controls, each */
    int control_timeout_ms = 3000; /* POST /controls */
    std::size_t audio_queue_chunks = 256; /* about 8 s at 16 kHz in 512-sample chunks; the oldest go first */
    int video_bias_us = kNetVideoBiasUs;  /* V5: see kNetVideoBiasUs */
};

/* One chunk of the camera's sound (see the file comment). */
struct NetAudioChunk {
    std::uint64_t track = 0;     /* +1 at every STREAMON (a new session; reconnects within the hold keep it) */
    std::uint64_t track_pos = 0; /* the first sample's place on the track (silence for the gaps included) */
    std::uint64_t gap = 0;       /* samples missing just before this chunk (the camera's lost ones, or a reconnect's) */
    std::uint64_t pos = 0;       /* the camera's own position (from 0 in each /av stream) */
    std::uint64_t dev_us = 0;    /* the first sample's camera time */
    std::int64_t host_us = 0;    /* ... on the deck's CLOCK_MONOTONIC (through the ClockMap) */
    int rate = 16000;
    std::vector<std::int16_t> samples; /* mono S16 */
};

/* A bounded queue between the transport thread and a sound reader (V5). Thread-safe. */
class NetAudioQueue {
public:
    explicit NetAudioQueue(std::size_t cap = 256) : cap_(cap ? cap : 1) {}
    void set_capacity(std::size_t cap);
    /* Full: the oldest chunk is dropped (counted) and the next one popped carries its samples as gap. */
    void push(NetAudioChunk c);
    /* The next chunk, waiting up to wait_ms (0: no wait); false when none came. */
    bool pop(NetAudioChunk &out, int wait_ms);
    void clear();
    std::size_t size() const;
    std::uint64_t dropped() const;
    std::uint64_t pushed() const;

private:
    mutable std::mutex m_;
    std::condition_variable cv_;
    std::deque<NetAudioChunk> q_;
    std::size_t cap_;
    std::uint64_t dropped_ = 0, pushed_ = 0, carry_gap_ = 0;
};

/* What the link does (for V6's hold toasts and V8's states). */
enum class NetLink { Closed, Open, Starting, Streaming, Held, Gone };
const char *net_link_name(NetLink l);

struct NetCamStatus {
    NetLink link = NetLink::Closed;
    NetEvent last = NetEvent::Unreachable; /* the last event of the errno map that happened */
    bool any_event = false;
    std::string end_reason;      /* END's reason, when one ended the stream */
    NetInfo info;                /* /info at the last open */
    std::string boot_id;         /* the stream's HELLO */
    int w = 0, h = 0, fps = 0;   /* the stream asked for */
    std::uint64_t streams = 0;   /* /av connections made (STREAMONs and reconnects) */
    std::uint64_t reconnects = 0, holds = 0;
    std::int64_t held_ms = 0;    /* how long the current hold has lasted (0: none) */
    std::int64_t last_hold_ms = 0; /* the length of the last hold that ended in a reconnect */
    std::uint64_t frames = 0, dropped = 0, bad_size = 0; /* frames given, found no buffer, of another size */
    std::uint64_t pcm_chunks = 0;
    AvStats stats;               /* the camera's last STATS (rssi, fps, temp ...) */
    std::int64_t clock_offset_us = 0;
    double drift_ppm = 0;
    std::uint64_t control_writes = 0, control_failed = 0;
};

class NetCamera final : public V4l2Api {
public:
    explicit NetCamera(NetCamConfig cfg, int fd_base = kNetFdBase);
    ~NetCamera() override;
    NetCamera(const NetCamera &) = delete;
    NetCamera &operator=(const NetCamera &) = delete;

    int open(const char *path) override;
    int close(int fd) override;
    int ioctl(int fd, unsigned long req, void *arg) override;
    void *map(std::size_t len, int fd, off_t offset) override;
    int unmap(void *addr, std::size_t len) override;
    int poll_in(int fd, int timeout_ms) override;

    /* Any thread. */
    const std::string &path() const { return path_; }
    int fd_base() const { return fd_base_; }
    bool owns_fd(int fd) const { return fd >= fd_base_ && fd < fd_base_ + kNetFdSpan; }
    bool owns_map(const void *addr) const;
    void set_hold_ms(int ms);     /* V6: 10 s while a recording runs, 3 s otherwise */
    int hold_ms() const;
    void set_token(const std::string &token); /* V7: after pairing (the old one is wiped) */
    void set_audio(bool on);      /* asked at the next STREAMON */
    void set_video_bias_us(int us); /* V5: the B138 calibration hook (kNetVideoBiasUs); the next frame on */
    /* V5: a copy of the settings for a connection of its own (the Microphone page's /av?video=0, net_mic.hpp). The token
     * is in it: the caller wipes it and never prints it. */
    NetCamConfig link_config() const;
    /* V5: VHS's own other connection to this camera (the microphone's) closed now: a STREAMON within the next 2 s that
     * meets 409 busy asks again, as after its own stream closed. Any thread. */
    void note_own_close();
    /* V4: the saved camera's id and name (a rename, a new pairing at this address); the id is checked at the next open */
    void set_saved(const std::string &expect_id, const std::string &name);
    NetCamStatus status() const;
    NetAudioQueue &audio() { return audio_; }
    /* The identity the capture thread and the stores key by: stable "net:<id>" (the camera's id from pairing or /info,
     * else the address), product = its name, manufacturer "Seeed Studio" (report 066 7.2). */
    CamIdentity identity() const;
    std::string card() const;

private:
    struct Opened { /* /av up to its HELLO */
        std::unique_ptr<HttpStream> st;
        RecordParser parser; /* holds what came after HELLO */
        Hello hello;
        std::uint64_t hello_t = 0;
        std::int64_t arrival = 0;
    };
    int fail(NetEvent e);
    void note_locked(NetEvent e);
    bool fetch_info(NetEvent &ev, NetInfo &info, std::vector<NetControl> &ctls);
    bool start_stream(NetEvent &ev);
    void stop_stream();
    bool connect_av(Opened &out, NetEvent &ev);
    void run(Opened o);
    enum class Handled { Ok, Gone };
    Handled handle(const Record &r, std::int64_t arrival);
    void deliver_jpeg(const Record &r);
    void deliver_pcm(const Record &r);
    void go_gone(NetEvent e, const std::string &why);
    bool sleep_until(std::int64_t until_us);
    int q_ctl(unsigned long req, void *arg);
    int s_ctl(int fd, void *arg);
    const NetControl *ctl(std::uint32_t cid) const; /* under m_ */
    NetCamConfig snapshot_cfg() const;

    const int fd_base_;
    const std::string path_;
    mutable std::mutex m_;
    std::condition_variable cv_;   /* a frame done, gone, the thread's sleep */
    NetCamConfig cfg_;             /* m_ (the token included) */
    UvcEmu emu_;                   /* m_ */
    std::set<int> fds_;            /* m_: the open descriptors */
    int owner_ = -1;               /* m_: the descriptor that set the format and holds the buffers */
    int next_fd_ = 1;
    bool have_info_ = false;       /* m_ */
    NetInfo info_;                 /* m_ */
    std::vector<NetControl> ctls_; /* m_ */
    bool gone_ = false;            /* m_ */
    NetCamStatus st_;              /* m_ */
    std::uint32_t seq_ = 0;        /* m_: the V4L2 sequence */
    std::int64_t quiet_since_ = 0; /* m_: the last record (the hold counts from it) */
    /* the transport */
    std::thread th_;
    std::atomic<std::int64_t> last_stop_us_{0}; /* when VHS last closed its own /av (the camera may still say busy) */
    std::atomic<bool> stop_{false};
    std::mutex io_m_;
    HttpStream *live_ = nullptr;   /* io_m_: the connection to cancel */
    ClockMap clock_;               /* the transport's (start_stream before the thread, then the thread) */
    std::string boot_;             /* the boot id of the session */
    /* the sound track (the transport's) */
    NetAudioQueue audio_;
    std::uint64_t track_ = 0;
    bool have_pcm_ = false, pcm_new_stream_ = false;
    std::uint64_t track_pos_next_ = 0, pcm_next_pos_ = 0, pcm_end_dev_ = 0;
    int pcm_rate_ = 16000;
};

} // namespace net
} // namespace vhs
