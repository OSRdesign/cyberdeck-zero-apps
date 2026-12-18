/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.9.0 (report 066 V8): the network screens' words and states (see net_view.hpp).
 */
#include "net_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vhs {

const char *net_cap_state_name(NetCapState s)
{
    switch (s) {
    case NetCapState::None: return "none";
    case NetCapState::Connecting: return "connecting";
    case NetCapState::Reconnecting: return "reconnecting";
    case NetCapState::NotReachable: return "not-reachable";
    case NetCapState::Refused: return "refused";
    case NetCapState::Busy: return "busy";
    }
    return "?";
}

NetCapState net_capture_state(CamState st, const NetFacts &f, bool first_frame, bool recording)
{
    if (!f.net) return NetCapState::None;
    switch (st) {
    case CamState::Searching: return NetCapState::Connecting;
    case CamState::Streaming:
    case CamState::Turned:
        if (f.have_link && f.link == net::NetLink::Held && !recording) return NetCapState::Reconnecting;
        if (!first_frame) return NetCapState::Connecting;
        return NetCapState::None;
    case CamState::Lost: return NetCapState::Reconnecting;
    case CamState::NoCamera:
    case CamState::NotBack: return NetCapState::NotReachable;
    case CamState::NoAccess: return NetCapState::Refused;
    case CamState::Busy: return NetCapState::Busy;
    case CamState::Failed: break;
    }
    return NetCapState::None;
}

Notice net_loss_notice(const NetFacts &f)
{
    if (!f.net || !f.any_event) return Notice();
    const std::string name = f.name.empty() ? std::string("The camera") : f.name;
    if (f.last == net::NetEvent::Ended && f.end_reason == "stop") return Notice{name + " stopped the stream.", false};
    if (f.last == net::NetEvent::Ended && f.end_reason == "token_changed") return Notice{name + " was paired again. Pair VHS again.", false};
    if (f.last == net::NetEvent::RefusedLater || f.last == net::NetEvent::Refused) return Notice{name + " refused VHS. Pair it again.", false};
    return Notice();
}

std::string net_row_state_text(NetRowState s)
{
    switch (s) {
    case NetRowState::WiFi: return "Wi-Fi";
    case NetRowState::CameraNetwork: return "Camera network";
    case NetRowState::NotReachable: return "Not reachable";
    case NetRowState::Refused: return "Refused";
    case NetRowState::Checking: return "Checking...";
    case NetRowState::None: break;
    }
    return std::string();
}

std::string net_mode_text(const std::string &mode)
{
    if (mode == "wifi") return "Home Wi-Fi";
    if (mode == "ap") return "Camera network";
    return std::string();
}

std::string net_signal_text(int bars)
{
    switch (bars) {
    case 4: return "Very good";
    case 3: return "Good";
    case 2: return "Fair";
    case 1: return "Weak";
    default: break;
    }
    return std::string();
}

std::string net_speed_text(double fps, double mbps)
{
    if (fps < 0) return std::string();
    char b[64];
    if (mbps >= 0) std::snprintf(b, sizeof(b), "%.0f fps - %.1f Mbit/s", fps, mbps);
    else std::snprintf(b, sizeof(b), "%.0f fps", fps);
    return b;
}

std::string net_temp_text(double c)
{
    if (c <= -100) return std::string();
    char b[32];
    std::snprintf(b, sizeof(b), "%.0f \xC2\xB0" "C", c);
    return b;
}

std::string net_quality_text(net::NetQuality q)
{
    switch (q) {
    case net::NetQuality::High: return "High";
    case net::NetQuality::Normal: return "Normal";
    case net::NetQuality::Low: return "Low";
    }
    return "Normal";
}

std::string net_rate_text(net::NetRate r)
{
    switch (r) {
    case net::NetRate::Fastest: return "Fastest";
    case net::NetRate::Fps15: return "15 fps";
    case net::NetRate::Fps10: return "10 fps";
    case net::NetRate::Fps5: return "5 fps";
    }
    return "Fastest";
}

int net_rate_estimate(double fps_max, int fps_cap)
{
    double r = fps_max > 0 ? fps_max : 0;
    if (fps_cap > 0) r = r > 0 ? std::min(r, static_cast<double>(fps_cap)) : fps_cap;
    if (r <= 0) return 0;
    return std::max(1, static_cast<int>(std::floor(r * 0.92 + 1e-9)));
}

bool net_on_camera_network(const std::string &mode)
{
    return mode == "ap";
}

std::string net_rate_note(const net::NetInfo &info, int w, int h)
{
    for (const net::NetSize &s : info.sizes)
        if (s.w == w && s.h == h) {
            const int n = net_rate_estimate(s.fps_max, info.fps_cap);
            if (n > 0) return "About " + std::to_string(n) + (net_on_camera_network(info.mode) ? " fps over the camera network" : " fps over Wi-Fi");
        }
    return std::string();
}

const char *net_format_footer(const net::NetInfo &info)
{
    return net_on_camera_network(info.mode) ? kNetFormatFooterAp : kNetFormatFooter;
}

NetPairText net_pair_text(const net::NetPairView &v)
{
    using net::PairState;
    using net::PairWhy;
    NetPairText t;
    const std::string name = !v.name.empty() ? v.name : !v.address.empty() ? v.address : std::string("the camera");
    switch (v.state) {
    case PairState::Waiting:
        t.line = "Hold the BOOT button on " + name + " for 3 seconds.";
        t.small = "It is the small button next to the USB socket.";
        break;
    case PairState::Checking: t.line = "Connecting to " + name + "..."; break;
    case PairState::Paired: t.line = "Paired."; break;
    case PairState::NotPressed:
        t.line = "The button was not pressed in time.";
        t.small = name + " did not answer? Check its power and the Wi-Fi.";
        t.retry = true;
        break;
    case PairState::NoAnswer:
        t.line = name + " did not answer.";
        t.small = "Check its power and the Wi-Fi.";
        t.retry = true;
        break;
    case PairState::Refused:
        t.line = name + " refused VHS.";
        switch (v.why) {
        case PairWhy::SlowDown: t.small = "It asked VHS to wait. Try again in a minute."; break;
        case PairWhy::LanOnly: t.small = "It takes a pairing only from its own network."; break;
        case PairWhy::WrongToken: t.small = "The token is not this camera's."; break;
        case PairWhy::NotACamera: t.small = "It does not answer as a VHS camera."; break;
        case PairWhy::None: break;
        }
        t.retry = true;
        break;
    case PairState::Idle:
    case PairState::Cancelled: break;
    }
    return t;
}

bool NetWeakWatch::feed(std::int64_t now_ms, long long skipped, long long rssi)
{
    if (skipped < 0) return false;
    if (!seen_.empty() && skipped < seen_.back().second) { /* a new stream counts from 0 */
        seen_.clear();
        start_ms_ = -1;
    }
    if (start_ms_ < 0) start_ms_ = now_ms;
    if (now_ms - start_ms_ < kWarmupMs) { /* the warm-up: what it skips is the start's, the count begins after it */
        seen_.clear();
        seen_.push_back({now_ms, skipped});
        return false;
    }
    seen_.push_back({now_ms, skipped});
    while (seen_.size() > 1 && now_ms - seen_.front().first > kWindowMs) seen_.pop_front();
    if (skipped - seen_.front().second < kSkipped || now_ms - told_ms_ < kQuietMs) return false;
    if (rssi < -1 && rssi > -127 && rssi >= kWeakRssi) return false; /* a good signal: not the Wi-Fi's signal */
    told_ms_ = now_ms;
    seen_.clear();
    seen_.push_back({now_ms, skipped});
    return true;
}

void NetWeakWatch::reset()
{
    seen_.clear();
    start_ms_ = -1;
}

std::string net_weak_text(const std::string &name)
{
    return "Weak Wi-Fi: " + (name.empty() ? std::string("the camera") : name) + " is dropping frames.";
}

std::string net_skip_note(const NetFacts &f)
{
    char b[96];
    if (f.camera_network) std::snprintf(b, sizeof(b), "frames skipped (%lld): camera network", f.stats.skipped);
    else std::snprintf(b, sizeof(b), "frames skipped (%lld, %lld dBm): weak Wi-Fi", f.stats.skipped, f.stats.rssi);
    return b;
}

NetCapText net_capture_text(NetCapState s, const std::string &name)
{
    const std::string n = name.empty() ? std::string("The camera") : name;
    NetCapText t;
    switch (s) {
    case NetCapState::Connecting:
        t.title = "Connecting to " + (name.empty() ? std::string("the camera") : name) + "...";
        t.spinner = true;
        break;
    case NetCapState::NotReachable:
        t.title = n + " is not reachable.";
        t.small = "Check that it has power and the same Wi-Fi.";
        break;
    case NetCapState::Refused:
        t.title = n + " refused VHS.";
        t.small = "Pair it again.";
        t.pair = true;
        break;
    case NetCapState::Busy:
        t.title = n + " is in use by another device.";
        t.small = "VHS connects when the other viewer closes.";
        break;
    case NetCapState::Reconnecting: t.title = kNetReconnecting; break;
    case NetCapState::None: break;
    }
    return t;
}

std::string net_away_tag(const std::string &clock, const std::string &name)
{
    return "REC " + clock + kNetSep + "Waiting for " + (name.empty() ? std::string("the camera") : name);
}

CamChip camera_chip(int cameras, bool net_in_use)
{
    if (cameras >= 2) return CamChip::Next;
    return net_in_use ? CamChip::PickList : CamChip::Hidden;
}

std::int64_t net_rec_timer_ms(std::int64_t written_ms, std::int64_t latest_pts_ms, std::int64_t latest_at_ms, std::int64_t now_ms,
                              std::int64_t shown_before)
{
    std::int64_t t = written_ms;
    if (latest_at_ms > 0 && now_ms - latest_at_ms >= kNetTimerStallMs) t = std::max(t, latest_pts_ms + (now_ms - latest_at_ms));
    return std::max(t, shown_before);
}

} // namespace vhs
