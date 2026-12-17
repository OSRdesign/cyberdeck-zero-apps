/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a fake network camera in the process (report 066 7.9, task V2), for the unit tests and later the headless scenes.
 * It speaks the firmware 0.1.0's HTTP API and /av stream (vhs-netcam PROTOCOL.md and README) on 127.0.0.1 at a free
 * port: GET / (no token), /info, /status, /snapshot.jpg, /stream (MJPEG), /av, and POST /pair. LVGL-free.
 *
 *   Access   the token as "Authorization: Bearer" or ?t=; a wrong one answers 401, another within 1 s of a failure 429
 *            (the firmware's rate limit). POST /pair answers {"token","id","name"} once while the pairing window is
 *            open (open_pairing), 403 pairing_closed otherwise. Errors are {"error","message"} JSON, as the firmware's.
 *   Streams  one at a time (/av or /stream): a second gets 409 busy; a snapshot at another size or quality than the
 *            running stream's 409 camera_busy. Bad options 400 (size, q, fps, nothing).
 *   Picture  the fake camera's test card (fake_test_card) as JPEG through TurboJPEG when the library is there, else a
 *            marker-only JPEG with the size in its SOF (jpeg_peek reads it). Every frame carries a COM segment
 *            "VHSNET n=<frame> t=<camera us> clap=<0|1>" so a test knows which frame it got.
 *   Sound    16 kHz mono S16LE in 512-sample chunks: a 440 Hz tone; with clap_every_ms a 1 kHz burst (20 ms) and a white
 *            frame at the same camera time (the A/V sync check). Positions count from 0 at each stream (as the firmware
 *            does), the lost flag after dropped chunks (a 64-chunk ring, as the firmware's).
 *   Clock    the camera's microseconds: boot_dev_us at the start, running at (1 + drift_ppm) against CLOCK_MONOTONIC.
 *            CLOCK and STATS every second, stamped at the send; JPEG and PCM at capture.
 *
 * Faults (any thread, while a stream runs or before): stall (nothing sent for N ms, then the backlog in a burst),
 * drop (the socket closed, no END; the port refused for a while: Wi-Fi gone), restart (a new boot id, the clock from
 * the start, END "reboot" when asked), garbage bytes between records, a slow link (kbps), dribbled writes (1-7 bytes),
 * a size change (EVENT and the flagged frame), any EVENT, the stream's END, chunked answers, longer record headers,
 * and a camera that accepts but never answers (hang).
 *
 * V3 (0.9.0): GET / POST /controls (the OV3660's list of the firmware's core/controls.c: {"sensor","controls":[{"id",
 * "name","kind","min","max","step","default","value","menu"?}]}; a POST is a flat object, all checked first, all or nothing:
 * 400 unknown_control / bad_value; every change is an EVENT control on the running stream) and GET / POST /settings (name,
 * size, quality, fps_cap, mic_rate, video_bias_us; mode and ap_address answer restart_needed; Wi-Fi networks are refused
 * usb_only). refuse_av() makes the next /av requests answer a refusal (409 camera_busy, 503 low_memory, 503 no_camera,
 * 400 size_unsupported ...) and max_size lists the sizes up to that one, as a smaller sensor does.
 *
 * Nothing here prints; the token is never written anywhere but the /pair answer.
 */
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vhs {
namespace net {

struct FakeNetcamOptions {
    std::string token = "00112233445566778899aabbccddeeff"; /* 128 bits as 32 hex digits, as the firmware's */
    std::string id = "a1b2c3", name = "Fake cam", fw = "0.1.0", sensor = "OV3660";
    std::string size = "QVGA"; /* the stored size (PROTOCOL.md names) */
    int quality = 12;          /* 4..63 */
    int fps_cap = 15;          /* frames per second made */
    int mic_rate = 16000;
    int block = 512;           /* samples per PCM record */
    bool mic = true;
    std::uint64_t boot_dev_us = 5000000; /* the camera clock when the fake starts */
    double drift_ppm = 0;                /* the camera clock against CLOCK_MONOTONIC */
    int clap_every_ms = 0;               /* 0: none */
    bool real_jpeg = true;               /* TurboJPEG test cards when available */
    bool chunked = false;                /* /av, /info, /status, /pair and errors answer chunked */
    std::size_t header_extra = 0;        /* bytes past the 24 of every record header */
    int audio_ring_chunks = 64;          /* sound waiting to be sent; more is dropped and flagged lost */
    int pair_window_ms = 60000;
    std::string max_size = "QXGA";       /* V3: /info lists the sizes up to this one (an OV2640: UXGA) */
    /* 0.9.0: the sensor's own frame period at any size (57416 us: the OV3660's HD at 17.4 fps); 0: 1 s / the rate asked */
    std::int64_t frame_period_us = 0;
    /* 0.9.1: the camera runs its own network (SoftAP), as in the routerless board test: /info and /status say mode and
     * active_mode "ap" (status wifi.state "ap"), rssi 0 there and in STATS (the firmware has no station signal then). Its ip
     * stays 127.0.0.1, where the fake listens. */
    bool ap = false;
};

/* V3: one of the fake's picture controls (the firmware's OV3660 descriptor). */
struct FakeNetControl {
    std::string id, name, kind; /* kind: number, switch, menu */
    int min = 0, max = 0, step = 1, def = 0, value = 0;
    std::vector<std::string> menu;
};

class FakeNetcam {
public:
    explicit FakeNetcam(FakeNetcamOptions o = FakeNetcamOptions());
    ~FakeNetcam();
    FakeNetcam(const FakeNetcam &) = delete;
    FakeNetcam &operator=(const FakeNetcam &) = delete;

    /* Listens on 127.0.0.1 at a free port. False when no socket could be made. */
    bool start();
    /* Ends every connection and joins every thread. */
    void stop();
    int port() const { return port_; }
    const FakeNetcamOptions &options() const { return o_; }

    /* ---- faults and changes ---- */
    void stall(int ms, bool burst = true);        /* burst false: only the newest frame waits (the firmware's way) */
    void drop(int unreachable_ms = 0);            /* the stream's socket closes; the port refuses for that long */
    void back();                                  /* 0.9.1: the port answers again now (a drop's or restart's time cut short) */
    void restart(int down_ms = 0, bool say_end = false);
    void garbage(std::size_t bytes);              /* before the next record */
    void slow(int kbps);                          /* 0: off */
    void dribble(bool on);
    /* 0.9.0: every `every`-th frame of the sensor's grid is not made (the sensor missed it; 0: off), so the stream has the
     * double intervals of a real camera's first seconds */
    void skip_frames(int every);
    void set_size(const std::string &size);       /* stream and stored size; EVENT size, flagged frame */
    void event(const std::string &json);          /* an EVENT record */
    void end_stream(const std::string &reason = "stop"); /* END {"reason"}, then close */
    void hang(bool on);                           /* new connections are read, never answered */
    void open_pairing();
    void close_pairing();
    /* V3: the next `times` /av requests (-1: until cleared with times 0) answer status {"error":code} */
    void refuse_av(int status, const std::string &code, int times = 1);
    /* V3: a control changed by someone else (the console, a browser): EVENT control on the running stream */
    void set_control(const std::string &id, int value);
    int control_value(const std::string &id) const; /* -1000000 when there is no such control */
    int control_posts() const { return control_posts_.load(); }
    std::string setting_name() const;
    int setting_quality() const;
    int setting_fps_cap() const;

    /* ---- what happened ---- */
    std::string boot_id() const;
    std::uint64_t dev_now() const;               /* the camera clock now */
    bool streaming() const { return stream_busy_.load(); }
    int streams_started() const { return streams_.load(); }
    std::uint64_t frames_sent() const { return frames_sent_.load(); }
    std::uint64_t chunks_sent() const { return chunks_sent_.load(); }
    std::uint64_t chunks_dropped() const { return chunks_dropped_.load(); }
    int requests() const { return requests_.load(); }
    std::string last_path() const;               /* the last request's path (the query without t=) */

    /* The JPEG the fake sends for frame n at camera time t (w x h); white for a clap frame. */
    std::vector<std::uint8_t> make_frame(int w, int h, std::uint64_t n, std::uint64_t t_us, bool clap);
    /* Reads "VHSNET n=... t=... clap=..." from a frame: false when it has none. */
    static bool frame_marker(const std::string &jpeg, std::uint64_t &n, std::uint64_t &t_us, bool &clap);

private:
    struct Conn;
    struct Request;
    struct Stream;
    void accept_loop();
    void serve(Conn *c);
    void route(int fd, const Request &rq);
    void run_av(int fd, bool mjpeg, const std::string &size, int quality, int fps, bool video, bool audio);
    bool allowed(int fd, const Request &rq);
    void answer(int fd, int status, const std::string &type, const std::string &body, const std::string &extra = "",
                bool may_chunk = true);
    void error(int fd, int status, const char *code, const char *message);
    std::string info_json();
    std::string status_json();
    std::string controls_json(); /* under m_ */
    std::string settings_json(bool restart_needed); /* under m_ */
    void post_controls(int fd, const Request &rq);
    void post_settings(int fd, const Request &rq);
    bool reopen_listener();
    void reap(bool all);
    void wake_acceptor();
    /* the port refuses for ms (waits until the listener is closed) */
    void go_down(std::unique_lock<std::mutex> &lk, int ms);
    /* asks the running stream to end (kill_), cuts its socket when asked, waits until it has ended */
    void end_and_wait(std::unique_lock<std::mutex> &lk, int kill, bool cut);
    static bool send_raw(int fd, const char *p, std::size_t n);
    std::uint64_t dev_at(std::int64_t host_us) const; /* under m_ */

    FakeNetcamOptions o_;
    std::atomic<int> port_{0};
    int listen_fd_ = -1;
    int wake_[2] = {-1, -1};
    std::atomic<bool> stop_{false};
    std::thread acceptor_;

    mutable std::mutex m_;
    std::condition_variable cv_; /* the listener closed, a stream ended */
    std::list<std::unique_ptr<Conn>> conns_;
    int stream_fd_ = -1;
    std::string boot_id_;
    std::uint64_t boot_dev_ = 0; /* the camera clock at boot_host_ */
    std::int64_t boot_host_ = 0;
    std::int64_t down_until_ = 0;      /* the port refuses until then */
    std::int64_t last_auth_fail_ = -10000000;
    std::int64_t pair_until_ = 0;
    std::string stored_size_;
    std::string last_path_;
    int boots_ = 0;
    /* the running stream's faults and requests (under m_) */
    std::int64_t stall_until_ = 0;
    bool stall_burst_ = true;
    std::size_t garbage_ = 0;
    int slow_kbps_ = 0;
    bool dribble_ = false, hang_ = false;
    int skip_every_ = 0;
    int kill_ = 0;                    /* 1 drop, 2 restart (END reboot), 3 restart silent, 4 end_stream */
    std::string end_reason_;
    std::string new_size_;
    std::deque<std::string> events_;
    std::string stream_size_;
    int stream_quality_ = 0;
    std::map<std::string, std::vector<std::vector<std::uint8_t>>> cards_; /* "WxH" -> encoded test cards */
    std::vector<std::uint8_t> white_;  /* the clap frame of white_size_ */
    std::string white_size_;
    /* V3: the controls and settings (under m_) */
    std::vector<FakeNetControl> ctls_;
    std::string name_;
    int quality_ = 12, fps_cap_ = 15, mic_rate_ = 16000, bias_us_ = 0;
    int refuse_status_ = 0, refuse_times_ = 0;
    std::string refuse_code_;
    std::atomic<int> control_posts_{0};

    std::atomic<bool> stream_busy_{false};
    std::atomic<int> streams_{0}, requests_{0};
    std::atomic<std::uint64_t> frames_sent_{0}, chunks_sent_{0}, chunks_dropped_{0};
};

} // namespace net
} // namespace vhs
