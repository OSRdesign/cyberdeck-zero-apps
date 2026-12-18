/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.9.0 (report 066 V8): what the network screens say, as pure functions the UI binds to and the unit tests check.
 *
 *   Capture page   the state of a network camera in use (or being opened) in the picture area (owner's mockup, screen 5):
 *                    Connecting      the camera is looked for, or opened and its first picture has not come
 *                    Reconnecting    lost, or its link is held while no scene records (the last picture, dimmed)
 *                    NotReachable    no camera found (it does not answer), or not back after its hold
 *                    Refused         its token is no longer taken (401): "Pair again"
 *                    Busy            another viewer has the stream (409)
 *                  A USB camera, and a network camera that streams, are None (the page as before).
 *   Toasts         a lost stream's reason for a network camera (END stop, END token_changed, a later refusal) in the
 *                  owner's words; a plain loss says nothing (the picture area does), and never "Camera unplugged."
 *   Weak Wi-Fi     the camera's STATS counts the frames it skipped because the network was slower: 5 or more within 5 s
 *                  make the toast "Weak Wi-Fi: <name> is dropping frames.", at most once a minute. 0.9.0 (the board test: the
 *                  toast came after every connect at -51 to -64 dBm): the first 5 s of a stream (a start, a reconnect) do not
 *                  count, as every start skips a few frames; and a camera whose signal is Good or Very good (-65 dBm and
 *                  better, the camera page's Signal) is not said to have weak Wi-Fi (its skips at HD are its own rate, B146).
 *                  0.9.1: a camera on its own network (the camera network) never has the toast; the journal says "frames
 *                  skipped (N): camera network".
 *   Words          the pick list's state ("Wi-Fi", "Camera network", "Not reachable", "Refused", "Checking..."), the camera
 *                  page's Mode, Signal, Speed and Temperature values, the Format page's rate note, the pairing page's lines.
 * LVGL-free.
 */
#pragma once

#include "camera/camera.hpp"
#include "camera/capture.hpp"
#include "net/cam_api.hpp"
#include "net/net_camera.hpp"
#include "net/net_cams.hpp"
#include "notice_queue.hpp"

#include <cstdint>
#include <deque>
#include <string>
#include <utility>

namespace vhs {

enum class NetCapState { None, Connecting, Reconnecting, NotReachable, Refused, Busy };
const char *net_cap_state_name(NetCapState s);

/* What the controller knows of the network camera in use: its link (the router's NetCamera, or the scenes' stand-in). */
struct NetFacts {
    bool net = false;          /* the camera in use (or wanted) is a network camera */
    bool have_link = false;    /* a link status below (a camera opened through the router, or a scene's) */
    std::string key, name;     /* "net:a1b2c3", "Garden cam" */
    net::NetLink link = net::NetLink::Closed;
    net::NetEvent last = net::NetEvent::Unreachable;
    bool any_event = false;
    std::string end_reason;    /* END's: "stop", "token_changed", "reboot" */
    std::int64_t held_ms = 0, last_hold_ms = 0;
    std::uint64_t holds = 0;
    net::AvStats stats;
    net::NetInfo info;
    bool have_info = false;
    int bars = 0;              /* 0-4 */
    /* 0.9.1: the link is the camera's own network (its /info active_mode "ap", net_on_camera_network()): no station signal (its
     * STATS rssi is 0), no bars, no Weak Wi-Fi toast */
    bool camera_network = false;
};

/* 0.9.1 (the routerless board test): the camera runs its own network. The firmware says so explicitly: /info and /status
 * wifi.active_mode "ap" (mode "wifi" otherwise; NetInfo::mode reads active_mode, else the stored mode). The mode field is the
 * rule, not an rssi of 0 nor the address 10.44.0.1 (the own network's address can be set, and 0 dBm is also a station's
 * "unknown"). */
bool net_on_camera_network(const std::string &mode);

/* The capture page's state. first_frame: a picture came since this stream started. */
NetCapState net_capture_state(CamState st, const NetFacts &f, bool first_frame, bool recording);

/* The toast of a lost stream of a network camera (empty: none). recording: the scene's own end toasts (Away, Restarted) are
 * net_rec_notice()'s; these are the others. */
Notice net_loss_notice(const NetFacts &f);

/* Words of the pick list's right-hand text. */
std::string net_row_state_text(NetRowState s);
/* The camera page's values. */
std::string net_mode_text(const std::string &mode);       /* "wifi" Home Wi-Fi, "ap" Camera network, else "" */
std::string net_signal_text(int bars);                    /* 4 Very good, 3 Good, 2 Fair, 1 Weak, 0 "" */
/* The separator of two facts on one line (" - ", as VHS writes them: the toolkit's built-in Montserrat has no middle dot) */
constexpr const char *kNetSep = " - ";
std::string net_speed_text(double fps, double mbps);      /* "18 fps - 4.5 Mbit/s" ("" when the rate is unknown) */
std::string net_temp_text(double c);                      /* "55 °C" ("" unknown) */
std::string net_quality_text(net::NetQuality q);          /* High, Normal, Low */
std::string net_rate_text(net::NetRate r);                /* Fastest, 15 fps, 10 fps, 5 fps */

/* The Format page: the rate to expect at a size over Wi-Fi, from the sensor's rate there (/info fps_max, 0 unknown) and the
 * camera's cap (fps_cap, <= 0 none): 92 % of the lower one, rounded down, as the firmware's measurements gave (XGA at the
 * cap of 20: 18.6 fps, HD at 17.4: 16.0 fps). 0: nothing known. */
int net_rate_estimate(double fps_max, int fps_cap);
/* "About 16 fps over Wi-Fi" for the size w x h of the camera's /info ("" when it does not list that size); 0.9.1: "About 16 fps over
 * the camera network" when its /info says it runs its own network (net_on_camera_network). */
std::string net_rate_note(const net::NetInfo &info, int w, int h);
constexpr const char *kNetFormatFooter = "Rates are measured with this camera and depend on the Wi-Fi."; /* the mockup's first sentence */
/* 0.9.1 (orchestrator ruling): on the camera's own network */
constexpr const char *kNetFormatFooterAp = "Rates are measured with this camera and depend on the camera network.";
/* The Format page's note for the camera of that /info (kNetFormatFooterAp when it runs its own network). */
const char *net_format_footer(const net::NetInfo &info);

/* The pairing page's lines (owner's mockup, screen 3). */
struct NetPairText {
    std::string line;   /* the main line */
    std::string small;  /* the grey line under it */
    bool retry = false; /* Try again is offered (a typed token is typed again instead: the address dialog) */
};
NetPairText net_pair_text(const net::NetPairView &v);

/* Weak Wi-Fi (see above). */
class NetWeakWatch {
public:
    static constexpr int kWindowMs = 5000;
    static constexpr int kSkipped = 5;
    static constexpr int kQuietMs = 60000;
    static constexpr int kWarmupMs = 5000; /* a stream's first seconds: not counted */
    static constexpr int kWeakRssi = -65;  /* from this signal up (dBm) it is not weak Wi-Fi */
    /* The camera's skipped counter (-1 unknown) and its signal (dBm; -1 or 0: unknown, the camera's own network) now; true when
     * the toast is due. A new stream (the counter went back, or reset()) starts again with its warm-up. */
    bool feed(std::int64_t now_ms, long long skipped, long long rssi = -1);
    void reset();

private:
    std::deque<std::pair<std::int64_t, long long>> seen_;
    std::int64_t start_ms_ = -1;
    std::int64_t told_ms_ = -1000000000;
};
std::string net_weak_text(const std::string &name);
/* 0.9.1: the journal's words when Weak Wi-Fi's rule is due: "frames skipped (25, -72 dBm): weak Wi-Fi" (the toast follows); on the
 * camera network "frames skipped (25): camera network" (no dBm: it has no station signal; no toast: no Wi-Fi to blame). */
std::string net_skip_note(const NetFacts &f);

/* The capture page's message in the picture area for a network camera (owner's mockup, screen 5): the line, the grey line under it,
 * the spinner (Connecting), the Pair again button (Refused). Reconnecting is the dimmed picture's own line (kNetReconnecting). */
struct NetCapText {
    std::string title, small;
    bool spinner = false, pair = false;
};
NetCapText net_capture_text(NetCapState s, const std::string &name);
constexpr const char *kNetReconnecting = "Reconnecting...";
constexpr const char *kNetPairAgain = "Pair again";
/* D5: the REC tag while the camera is away ("REC 02:14 - Waiting for Garden cam") and the note under the picture */
std::string net_away_tag(const std::string &clock, const std::string &name);
constexpr const char *kNetAwayNote = "Recording. The scene keeps going; the gap is silent.";
/* 0.9.0 (the board test, phase C: while "Waiting for" the camera the REC timer stood at 00:00:16, then jumped to 00:00:24):
 * the REC timer of a network camera's scene is the scene's own duration, its gap included (the gap is in the file, silent):
 * the last frame's end on the scene's timeline (written_ms); once no frame has come for kNetTimerStallMs, where the timeline
 * is now: the newest frame received (latest_pts_ms on the timeline, captured at latest_at_ms, monotonic ms; 0: none yet) plus
 * the time since; never below shown_before (the timer does not go back when the first frame after the gap lands a little
 * before the time counted). A USB scene's timer stays written_ms. */
constexpr std::int64_t kNetTimerStallMs = 250;
std::int64_t net_rec_timer_ms(std::int64_t written_ms, std::int64_t latest_pts_ms, std::int64_t latest_at_ms, std::int64_t now_ms,
                              std::int64_t shown_before);

/* The capture page's camera chip (while the live view runs, not recording, not counting down). 0.1.2: shown with two or more
 * cameras, a tap goes to the next one (Next). 0.9.0 (owner ruling 2026-12-17, "chip always shown for a lone network camera"): a
 * network camera in use that is the only camera has the chip too, and a tap opens the Camera pick list (PickList: the saved
 * camera, "Add network camera" last). A lone USB camera has no chip (Hidden), as before. cameras: the usable cameras now
 * (Snapshot::cameras); net_in_use: the camera in use is a network camera. */
enum class CamChip { Hidden, Next, PickList };
CamChip camera_chip(int cameras, bool net_in_use);

} // namespace vhs
