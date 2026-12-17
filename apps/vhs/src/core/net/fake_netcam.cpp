/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: a fake network camera in the process (see fake_netcam.hpp). Nothing here prints.
 */
#include "net/fake_netcam.hpp"

#include "camera/fake_camera.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "net/http_client.hpp"
#include "net/proto.hpp"
#include "scenes/json.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

namespace vhs {
namespace net {

namespace {

constexpr const char *kBoundary = "vhsnetcamframe";
constexpr int kCards = 8; /* test card frames per size, cycled */

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

std::string esc(const std::string &s)
{
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += c;
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char b[8];
            std::snprintf(b, sizeof(b), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
            o += b;
        } else {
            o += c;
        }
    }
    return o;
}

const char *status_text(int code)
{
    switch (code) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 403: return "403 Forbidden";
    case 404: return "404 Not Found";
    case 409: return "409 Conflict";
    case 429: return "429 Too Many Requests";
    case 503: return "503 Service Unavailable";
    default: return "500 Internal Server Error";
    }
}

/* the firmware's size names; "WxH" is taken when it is one of them */
bool size_name(const std::string &v, std::string &out)
{
    int w = 0, h = 0;
    if (av_size_dims(v, w, h)) {
        out = v;
        return true;
    }
    static const char *const names[] = {"QVGA", "VGA", "SVGA", "XGA", "HD", "SXGA", "UXGA", "FHD", "QXGA"};
    for (const char *n : names) {
        av_size_dims(n, w, h);
        if (v == std::to_string(w) + "x" + std::to_string(h)) {
            out = n;
            return true;
        }
    }
    return false;
}

bool int_in(const std::string &v, int lo, int hi, int &out)
{
    if (v.empty() || v.size() > 6) return false;
    int n = 0;
    for (char c : v) {
        if (c < '0' || c > '9') return false;
        n = n * 10 + (c - '0');
    }
    if (n < lo || n > hi) return false;
    out = n;
    return true;
}

bool flag(const std::map<std::string, std::string> &q, const char *key, bool def)
{
    const auto it = q.find(key);
    if (it == q.end()) return def;
    return it->second != "0" && it->second != "false" && it->second != "no";
}

/* A JPEG without picture data: SOI, SOF0 with the size, EOI (jpeg_peek reads the size). */
std::vector<std::uint8_t> marker_jpeg(int w, int h)
{
    return {0xFF, 0xD8, 0xFF, 0xC0, 0x00, 0x11, 0x08, static_cast<std::uint8_t>(h >> 8), static_cast<std::uint8_t>(h),
            static_cast<std::uint8_t>(w >> 8), static_cast<std::uint8_t>(w), 0x03, 0x01, 0x21, 0x00, 0x02, 0x11, 0x01,
            0x03, 0x11, 0x01, 0xFF, 0xD9};
}

struct Lcg {
    std::uint32_t s;
    std::uint32_t next()
    {
        s = s * 1664525u + 1013904223u;
        return s >> 8;
    }
};

} // namespace

struct FakeNetcam::Conn {
    std::thread th;
    int fd = -1;
    std::atomic<bool> done{false};
};

struct FakeNetcam::Request {
    std::string method, path;
    std::map<std::string, std::string> query, headers; /* header names in lower case */
    std::string body;
};

FakeNetcam::FakeNetcam(FakeNetcamOptions o) : o_(std::move(o))
{
    stored_size_ = o_.size;
    boot_id_ = "boot-0001";
    boot_dev_ = o_.boot_dev_us;
    boot_host_ = mono_us();
    name_ = o_.name;
    quality_ = o_.quality;
    fps_cap_ = o_.fps_cap;
    mic_rate_ = o_.mic_rate;
    /* the firmware's OV3660 descriptor (vhs-netcam src/core/controls.c), every control present */
    auto add = [this](const char *id, const char *name, const char *kind, int lo, int hi, int def,
                      std::vector<std::string> menu = {}) {
        FakeNetControl c;
        c.id = id;
        c.name = name;
        c.kind = kind;
        c.min = lo;
        c.max = hi;
        c.def = c.value = def;
        c.menu = std::move(menu);
        ctls_.push_back(c);
    };
    add("brightness", "Brightness", "number", -3, 3, 0);
    add("contrast", "Contrast", "number", -3, 3, 0);
    add("saturation", "Saturation", "number", -4, 4, 0);
    add("sharpness", "Sharpness", "number", -3, 3, 0);
    add("denoise", "Noise reduction", "number", 0, 8, 0);
    add("ae_level", "Exposure level", "number", -5, 5, 0);
    add("aec", "Auto exposure", "switch", 0, 1, 1);
    add("aec2", "Auto exposure (DSP)", "switch", 0, 1, 0);
    add("aec_value", "Exposure", "number", 0, 1200, 300);
    add("agc", "Auto gain", "switch", 0, 1, 1);
    add("agc_gain", "Gain", "number", 0, 64, 0);
    add("awb", "Auto white balance", "switch", 0, 1, 1);
    add("awb_gain", "White balance gain", "switch", 0, 1, 1);
    add("wb_mode", "White balance", "menu", 0, 4, 0, {"Auto", "Sunny", "Cloudy", "Office", "Home"});
    add("special_effect", "Effect", "menu", 0, 6, 0,
        {"None", "Negative", "Grayscale", "Red tint", "Green tint", "Blue tint", "Sepia"});
    add("hmirror", "Mirror", "switch", 0, 1, 0);
    add("vflip", "Flip", "switch", 0, 1, 0);
    add("lenc", "Lens correction", "switch", 0, 1, 1);
    add("bpc", "Black pixel correction", "switch", 0, 1, 0);
    add("wpc", "White pixel correction", "switch", 0, 1, 1);
    add("raw_gma", "Gamma", "switch", 0, 1, 1);
    add("dcw", "Downsize", "switch", 0, 1, 1);
    add("colorbar", "Test pattern", "switch", 0, 1, 0);
}

void FakeNetcam::refuse_av(int status, const std::string &code, int times)
{
    std::lock_guard<std::mutex> lk(m_);
    refuse_status_ = status;
    refuse_code_ = code;
    refuse_times_ = times;
}

void FakeNetcam::set_control(const std::string &id, int value)
{
    std::lock_guard<std::mutex> lk(m_);
    for (FakeNetControl &c : ctls_)
        if (c.id == id) {
            c.value = value;
            if (stream_busy_.load())
                events_.push_back("{\"event\":\"control\",\"id\":\"" + esc(id) + "\",\"value\":" + std::to_string(value) + "}");
        }
}

int FakeNetcam::control_value(const std::string &id) const
{
    std::lock_guard<std::mutex> lk(m_);
    for (const FakeNetControl &c : ctls_)
        if (c.id == id) return c.value;
    return -1000000;
}

std::string FakeNetcam::setting_name() const
{
    std::lock_guard<std::mutex> lk(m_);
    return name_;
}

int FakeNetcam::setting_quality() const
{
    std::lock_guard<std::mutex> lk(m_);
    return quality_;
}

int FakeNetcam::setting_fps_cap() const
{
    std::lock_guard<std::mutex> lk(m_);
    return fps_cap_;
}

std::string FakeNetcam::controls_json()
{
    std::string j = "{\"sensor\":\"" + esc(o_.sensor) + "\",\"controls\":[";
    for (std::size_t i = 0; i < ctls_.size(); ++i) {
        const FakeNetControl &c = ctls_[i];
        j += std::string(i ? "," : "") + "{\"id\":\"" + c.id + "\",\"name\":\"" + esc(c.name) + "\",\"kind\":\"" + c.kind +
             "\",\"min\":" + std::to_string(c.min) + ",\"max\":" + std::to_string(c.max) + ",\"step\":" +
             std::to_string(c.step) + ",\"default\":" + std::to_string(c.def) + ",\"value\":" + std::to_string(c.value);
        if (c.kind == "menu") {
            j += ",\"menu\":[";
            for (std::size_t k = 0; k < c.menu.size(); ++k) j += std::string(k ? "," : "") + "\"" + esc(c.menu[k]) + "\"";
            j += "]";
        }
        j += "}";
    }
    return j + "]}";
}

std::string FakeNetcam::settings_json(bool restart_needed)
{
    return "{\"name\":\"" + esc(name_) + "\",\"mode\":\"wifi\",\"ap_address\":\"10.44.0.1\",\"ap_ssid\":\"VHS-cam-b2c3\","
           "\"size\":\"" + stored_size_ + "\",\"quality\":" + std::to_string(quality_) + ",\"fps_cap\":" +
           std::to_string(fps_cap_) + ",\"mic_rate\":" + std::to_string(mic_rate_) + ",\"video_bias_us\":" +
           std::to_string(bias_us_) + ",\"networks_stored\":1,\"restart_needed\":" + (restart_needed ? "true" : "false") +
           "}";
}

void FakeNetcam::post_controls(int fd, const Request &rq)
{
    ++control_posts_;
    json::Value v;
    if (!json::parse(rq.body, v) || !v.is_obj()) {
        error(fd, 400, "json", "Not a flat JSON object.");
        return;
    }
    std::string body;
    {
        std::lock_guard<std::mutex> lk(m_);
        /* all checked first: all or nothing */
        for (const auto &kv : v.obj) {
            const FakeNetControl *c = nullptr;
            for (const FakeNetControl &x : ctls_)
                if (x.id == kv.first) c = &x;
            if (!c) {
                body = "unknown_control";
                break;
            }
            const json::Value &n = kv.second;
            const bool num = n.type == json::Value::Num || n.type == json::Value::Bool;
            const double d = n.type == json::Value::Bool ? (n.b ? 1 : 0) : n.n;
            if (!num || d != std::floor(d) || d < c->min || d > c->max) {
                body = "bad_value";
                break;
            }
        }
        if (body.empty()) {
            for (const auto &kv : v.obj) {
                const int val = static_cast<int>(kv.second.type == json::Value::Bool ? (kv.second.b ? 1 : 0) : kv.second.n);
                for (FakeNetControl &x : ctls_)
                    if (x.id == kv.first) x.value = val;
                if (stream_busy_.load())
                    events_.push_back("{\"event\":\"control\",\"id\":\"" + esc(kv.first) + "\",\"value\":" +
                                      std::to_string(val) + "}");
            }
            body = controls_json();
        }
    }
    if (body == "unknown_control") error(fd, 400, "unknown_control", "Unknown control.");
    else if (body == "bad_value") error(fd, 400, "bad_value", "A whole number within the control's range.");
    else answer(fd, 200, "application/json", body);
}

void FakeNetcam::post_settings(int fd, const Request &rq)
{
    json::Value v;
    if (!json::parse(rq.body, v) || !v.is_obj()) {
        error(fd, 400, "json", "Not a flat JSON object.");
        return;
    }
    std::unique_lock<std::mutex> lk(m_);
    std::string name = name_, size = stored_size_;
    int quality = quality_, fps_cap = fps_cap_, mic = mic_rate_, bias = bias_us_;
    bool restart = false;
    const char *bad = nullptr;
    for (const auto &kv : v.obj) {
        const std::string &k = kv.first;
        const json::Value &n = kv.second;
        const bool num = n.type == json::Value::Num && n.n == std::floor(n.n);
        if (k == "name") {
            if (n.type != json::Value::Str || n.s.empty() || n.s.size() > 32) bad = "name";
            else name = n.s;
        } else if (k == "mode") {
            if (n.type != json::Value::Str || (n.s != "wifi" && n.s != "ap")) bad = "mode";
            else restart = restart || n.s != "wifi";
        } else if (k == "ap_address") {
            if (n.type != json::Value::Str) bad = "ap_address";
            else restart = restart || n.s != "10.44.0.1";
        } else if (k == "size") {
            std::string s;
            if (n.type != json::Value::Str || !size_name(n.s, s)) bad = "size";
            else size = s;
        } else if (k == "quality") {
            if (!num || n.n < 4 || n.n > 63) bad = "quality";
            else quality = static_cast<int>(n.n);
        } else if (k == "fps_cap") {
            if (!num || n.n < 0 || n.n > 30) bad = "fps_cap";
            else fps_cap = static_cast<int>(n.n);
        } else if (k == "mic_rate") {
            if (!num || (n.n != 16000 && n.n != 32000)) bad = "mic_rate";
            else mic = static_cast<int>(n.n);
        } else if (k == "video_bias_us") {
            if (!num || n.n < -200000 || n.n > 200000) bad = "video_bias_us";
            else bias = static_cast<int>(n.n);
        } else if (k == "ssid" || k == "password" || k == "networks") {
            bad = "usb_only";
        } else {
            bad = "unknown_setting";
        }
        if (bad) break;
    }
    if (bad) {
        lk.unlock();
        error(fd, 400, bad, "Not a setting this camera takes.");
        return;
    }
    if (mic != mic_rate_ && stream_busy_.load()) {
        lk.unlock();
        error(fd, 409, "mic_busy", "The sound rate changes only while no stream or recording runs.");
        return;
    }
    name_ = name;
    stored_size_ = size;
    quality_ = quality;
    fps_cap_ = fps_cap;
    mic_rate_ = mic;
    bias_us_ = bias;
    const std::string body = settings_json(restart);
    lk.unlock();
    answer(fd, 200, "application/json", body);
}

FakeNetcam::~FakeNetcam() { stop(); }

std::uint64_t FakeNetcam::dev_at(std::int64_t host_us) const
{
    const double dt = static_cast<double>(host_us - boot_host_) * (1.0 + o_.drift_ppm * 1e-6);
    return dt <= 0 ? boot_dev_ : boot_dev_ + static_cast<std::uint64_t>(std::llround(dt));
}

std::uint64_t FakeNetcam::dev_now() const
{
    std::lock_guard<std::mutex> lk(m_);
    return dev_at(mono_us());
}

std::string FakeNetcam::boot_id() const
{
    std::lock_guard<std::mutex> lk(m_);
    return boot_id_;
}

std::string FakeNetcam::last_path() const
{
    std::lock_guard<std::mutex> lk(m_);
    return last_path_;
}

/* ---- the listener ----------------------------------------------------------------------------------------------- */

bool FakeNetcam::reopen_listener()
{
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    const int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in a;
    std::memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons(static_cast<std::uint16_t>(port_));
    if (::bind(fd, reinterpret_cast<sockaddr *>(&a), sizeof(a)) != 0 || ::listen(fd, 16) != 0) {
        ::close(fd);
        return false;
    }
    socklen_t len = sizeof(a);
    if (::getsockname(fd, reinterpret_cast<sockaddr *>(&a), &len) != 0) {
        ::close(fd);
        return false;
    }
    port_ = ntohs(a.sin_port);
    listen_fd_ = fd;
    return true;
}

bool FakeNetcam::start()
{
    if (acceptor_.joinable()) return true;
    if (::pipe2(wake_, O_CLOEXEC | O_NONBLOCK) != 0) return false;
    {
        std::lock_guard<std::mutex> lk(m_);
        port_ = 0;
        if (!reopen_listener()) return false;
        boot_host_ = mono_us();
    }
    stop_ = false;
    acceptor_ = std::thread([this] { accept_loop(); });
    return true;
}

void FakeNetcam::reap(bool all)
{
    std::list<std::unique_ptr<Conn>> gone;
    {
        std::lock_guard<std::mutex> lk(m_);
        for (auto it = conns_.begin(); it != conns_.end();) {
            if (all || (*it)->done.load()) {
                gone.push_back(std::move(*it));
                it = conns_.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto &c : gone)
        if (c->th.joinable()) c->th.join();
}

void FakeNetcam::accept_loop()
{
    while (!stop_.load()) {
        int lfd;
        {
            std::lock_guard<std::mutex> lk(m_);
            const std::int64_t now = mono_us();
            if (now < down_until_ && listen_fd_ >= 0) {
                ::close(listen_fd_);
                listen_fd_ = -1;
                cv_.notify_all();
            } else if (now >= down_until_ && listen_fd_ < 0) {
                reopen_listener();
            }
            lfd = listen_fd_;
        }
        pollfd p[2] = {{wake_[0], POLLIN, 0}, {lfd, POLLIN, 0}};
        const int r = ::poll(p, lfd >= 0 ? 2 : 1, 10);
        if (r > 0 && (p[0].revents & POLLIN)) {
            char b[64];
            while (::read(wake_[0], b, sizeof(b)) > 0) {
            }
        }
        if (r > 0 && lfd >= 0 && (p[1].revents & POLLIN)) {
            const int fd = ::accept4(lfd, nullptr, nullptr, SOCK_CLOEXEC);
            if (fd >= 0) {
                auto c = std::unique_ptr<Conn>(new Conn());
                c->fd = fd;
                Conn *raw = c.get();
                {
                    std::lock_guard<std::mutex> lk(m_);
                    conns_.push_back(std::move(c));
                }
                raw->th = std::thread([this, raw] { serve(raw); });
            }
        }
        reap(false);
    }
}

void FakeNetcam::stop()
{
    if (!acceptor_.joinable()) return;
    stop_ = true;
    if (wake_[1] >= 0) {
        const char b = 1;
        if (::write(wake_[1], &b, 1) < 0) {
        }
    }
    acceptor_.join();
    {
        std::lock_guard<std::mutex> lk(m_);
        for (auto &c : conns_)
            if (c->fd >= 0) ::shutdown(c->fd, SHUT_RDWR);
        cv_.notify_all();
    }
    reap(true);
    std::lock_guard<std::mutex> lk(m_);
    if (listen_fd_ >= 0) ::close(listen_fd_);
    listen_fd_ = -1;
    for (int &f : wake_) {
        if (f >= 0) ::close(f);
        f = -1;
    }
}

void FakeNetcam::wake_acceptor()
{
    if (wake_[1] >= 0) {
        const char b = 1;
        if (::write(wake_[1], &b, 1) < 0) {
        }
    }
}

/* ---- faults ----------------------------------------------------------------------------------------------------- */

void FakeNetcam::go_down(std::unique_lock<std::mutex> &lk, int ms)
{
    if (ms <= 0) return;
    down_until_ = mono_us() + static_cast<std::int64_t>(ms) * 1000;
    wake_acceptor();
    cv_.wait_for(lk, std::chrono::seconds(2), [this] { return listen_fd_ < 0 || stop_.load(); });
}

void FakeNetcam::end_and_wait(std::unique_lock<std::mutex> &lk, int kill, bool cut)
{
    if (!stream_busy_.load()) return;
    kill_ = kill;
    if (cut && stream_fd_ >= 0) ::shutdown(stream_fd_, SHUT_RDWR);
    cv_.wait_for(lk, std::chrono::seconds(5), [this] { return !stream_busy_.load() || stop_.load(); });
}

void FakeNetcam::skip_frames(int every)
{
    std::lock_guard<std::mutex> lk(m_);
    skip_every_ = std::max(0, every);
}

void FakeNetcam::stall(int ms, bool burst)
{
    std::lock_guard<std::mutex> lk(m_);
    stall_until_ = mono_us() + static_cast<std::int64_t>(ms) * 1000;
    stall_burst_ = burst;
}

void FakeNetcam::drop(int unreachable_ms)
{
    std::unique_lock<std::mutex> lk(m_);
    go_down(lk, unreachable_ms);
    end_and_wait(lk, 1, true);
}

void FakeNetcam::back()
{
    {
        std::lock_guard<std::mutex> lk(m_);
        down_until_ = 0;
    }
    wake_acceptor(); /* the acceptor opens the listener again on the same port */
}

void FakeNetcam::restart(int down_ms, bool say_end)
{
    std::unique_lock<std::mutex> lk(m_);
    go_down(lk, down_ms);
    end_and_wait(lk, say_end ? 2 : 3, !say_end);
    ++boots_;
    char b[32];
    std::snprintf(b, sizeof(b), "boot-%04d", boots_ + 1);
    boot_id_ = b;
    boot_dev_ = 300000; /* the new boot's clock: 0.3 s after its start */
    boot_host_ = mono_us();
}

void FakeNetcam::end_stream(const std::string &reason)
{
    std::unique_lock<std::mutex> lk(m_);
    end_reason_ = reason;
    end_and_wait(lk, 4, false);
}

void FakeNetcam::garbage(std::size_t bytes)
{
    std::lock_guard<std::mutex> lk(m_);
    garbage_ += bytes;
}

void FakeNetcam::slow(int kbps)
{
    std::lock_guard<std::mutex> lk(m_);
    slow_kbps_ = std::max(0, kbps);
}

void FakeNetcam::dribble(bool on)
{
    std::lock_guard<std::mutex> lk(m_);
    dribble_ = on;
}

void FakeNetcam::hang(bool on)
{
    std::lock_guard<std::mutex> lk(m_);
    hang_ = on;
}

void FakeNetcam::set_size(const std::string &size)
{
    std::lock_guard<std::mutex> lk(m_);
    stored_size_ = size;
    if (stream_busy_.load()) new_size_ = size;
}

void FakeNetcam::event(const std::string &json)
{
    std::lock_guard<std::mutex> lk(m_);
    events_.push_back(json);
}

void FakeNetcam::open_pairing()
{
    std::lock_guard<std::mutex> lk(m_);
    pair_until_ = mono_us() + static_cast<std::int64_t>(o_.pair_window_ms) * 1000;
}

void FakeNetcam::close_pairing()
{
    std::lock_guard<std::mutex> lk(m_);
    pair_until_ = 0;
}

/* ---- frames ----------------------------------------------------------------------------------------------------- */

std::vector<std::uint8_t> FakeNetcam::make_frame(int w, int h, std::uint64_t n, std::uint64_t t_us, bool clap)
{
    std::vector<std::uint8_t> base;
    {
        std::lock_guard<std::mutex> lk(m_);
        const std::string key = std::to_string(w) + "x" + std::to_string(h);
        TurboJpeg &tj = TurboJpeg::get();
        if (o_.real_jpeg && tj.can_encode()) {
            JpegEncoder enc(tj);
            std::vector<std::uint8_t> bgrx;
            if (clap) {
                if (white_size_ != key || white_.empty()) {
                    bgrx.assign(static_cast<std::size_t>(w) * h * 4, 0xFF);
                    white_.clear();
                    if (enc.ok()) enc.encode_bgrx(bgrx.data(), w, h, 80, white_);
                    white_size_ = key;
                }
                base = white_;
            } else {
                auto &cards = cards_[key];
                if (cards.empty()) {
                    for (int k = 0; k < kCards; ++k) {
                        std::vector<std::uint8_t> out;
                        fake_test_card(w, h, k, kCards, bgrx);
                        if (enc.ok()) enc.encode_bgrx(bgrx.data(), w, h, 80, out);
                        cards.push_back(std::move(out));
                    }
                }
                base = cards[n % kCards];
            }
        }
    }
    if (base.size() < 4) base = marker_jpeg(w, h);
    char text[96];
    const int tl = std::snprintf(text, sizeof(text), "VHSNET n=%llu t=%llu clap=%d", static_cast<unsigned long long>(n),
                                 static_cast<unsigned long long>(t_us), clap ? 1 : 0);
    std::vector<std::uint8_t> out;
    out.reserve(base.size() + 4 + static_cast<std::size_t>(tl));
    out.push_back(0xFF);
    out.push_back(0xD8);
    out.push_back(0xFF);
    out.push_back(0xFE); /* COM */
    out.push_back(static_cast<std::uint8_t>((tl + 2) >> 8));
    out.push_back(static_cast<std::uint8_t>(tl + 2));
    out.insert(out.end(), text, text + tl);
    out.insert(out.end(), base.begin() + 2, base.end());
    return out;
}

bool FakeNetcam::frame_marker(const std::string &jpeg, std::uint64_t &n, std::uint64_t &t_us, bool &clap)
{
    const std::size_t p = jpeg.find("VHSNET n=");
    if (p == std::string::npos || p > 64) return false;
    unsigned long long a = 0, b = 0;
    int c = 0;
    const std::string s = jpeg.substr(p, 80);
    if (std::sscanf(s.c_str(), "VHSNET n=%llu t=%llu clap=%d", &a, &b, &c) != 3) return false;
    n = a;
    t_us = b;
    clap = c != 0;
    return true;
}

/* ---- one connection --------------------------------------------------------------------------------------------- */

void FakeNetcam::serve(Conn *c)
{
    const int fd = c->fd;
    const timeval tv = {3, 0};
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    /* the request's head (2 s), then a POST body */
    std::string in;
    const std::int64_t deadline = mono_us() + 2000000;
    std::size_t end = std::string::npos;
    while (end == std::string::npos && in.size() < 8192 && !stop_.load()) {
        pollfd p = {fd, POLLIN, 0};
        const std::int64_t left = deadline - mono_us();
        if (left <= 0 || ::poll(&p, 1, static_cast<int>(std::min<std::int64_t>(left / 1000 + 1, 50))) < 0) break;
        if (!(p.revents & (POLLIN | POLLHUP | POLLERR))) continue;
        char b[2048];
        const ssize_t n = ::recv(fd, b, sizeof(b), 0);
        if (n <= 0) break;
        in.append(b, static_cast<std::size_t>(n));
        end = in.find("\r\n\r\n");
    }
    Request rq;
    bool ok = end != std::string::npos;
    if (ok) {
        const std::string head = in.substr(0, end);
        rq.body = in.substr(end + 4);
        std::size_t pos = 0, nl = head.find("\r\n");
        const std::string first = head.substr(0, nl);
        const std::size_t s1 = first.find(' '), s2 = first.rfind(' ');
        ok = s1 != std::string::npos && s2 > s1;
        if (ok) {
            rq.method = first.substr(0, s1);
            std::string target = first.substr(s1 + 1, s2 - s1 - 1);
            const std::size_t qm = target.find('?');
            rq.path = target.substr(0, qm);
            if (qm != std::string::npos) {
                std::string q = target.substr(qm + 1);
                std::size_t a = 0;
                while (a <= q.size()) {
                    std::size_t e = q.find('&', a);
                    if (e == std::string::npos) e = q.size();
                    const std::string kv = q.substr(a, e - a);
                    const std::size_t eq = kv.find('=');
                    if (!kv.empty()) rq.query[kv.substr(0, eq)] = eq == std::string::npos ? "" : kv.substr(eq + 1);
                    a = e + 1;
                }
            }
            pos = nl == std::string::npos ? head.size() : nl + 2;
            while (pos < head.size()) {
                std::size_t e = head.find("\r\n", pos);
                if (e == std::string::npos) e = head.size();
                const std::string line = head.substr(pos, e - pos);
                const std::size_t colon = line.find(':');
                if (colon != std::string::npos) {
                    std::string k = line.substr(0, colon), v = line.substr(colon + 1);
                    for (char &ch : k) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                    while (!v.empty() && v[0] == ' ') v.erase(0, 1);
                    rq.headers[k] = v;
                }
                pos = e + 2;
            }
            const auto cl = rq.headers.find("content-length");
            int want = 0;
            if (cl != rq.headers.end() && int_in(cl->second, 0, 65536, want)) {
                while (static_cast<int>(rq.body.size()) < want && !stop_.load()) {
                    pollfd p = {fd, POLLIN, 0};
                    if (::poll(&p, 1, 1000) <= 0) break;
                    char b[2048];
                    const ssize_t n = ::recv(fd, b, sizeof(b), 0);
                    if (n <= 0) break;
                    rq.body.append(b, static_cast<std::size_t>(n));
                }
            }
        }
    }
    wipe(in);
    if (ok) {
        ++requests_;
        bool hang;
        {
            std::lock_guard<std::mutex> lk(m_);
            std::string shown = rq.path;
            bool first = true;
            for (const auto &kv : rq.query) {
                shown += (first ? "?" : "&") + kv.first + "=" + (kv.first == "t" ? "***" : kv.second);
                first = false;
            }
            last_path_ = shown;
            hang = hang_;
        }
        if (hang) {
            /* read, never answer: until the client goes or the fake stops */
            while (!stop_.load()) {
                pollfd p = {fd, POLLIN, 0};
                if (::poll(&p, 1, 20) > 0) {
                    char b[256];
                    if (::recv(fd, b, sizeof(b), 0) <= 0) break;
                }
            }
        } else {
            route(fd, rq);
        }
    }
    {
        std::lock_guard<std::mutex> lk(m_);
        ::shutdown(fd, SHUT_RDWR);
        ::close(fd);
        c->fd = -1;
    }
    c->done = true;
}

bool FakeNetcam::send_raw(int fd, const char *p, std::size_t n)
{
    while (n > 0) {
        const ssize_t w = ::send(fd, p, n, MSG_NOSIGNAL);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        p += w;
        n -= static_cast<std::size_t>(w);
    }
    return true;
}

void FakeNetcam::answer(int fd, int status, const std::string &type, const std::string &body, const std::string &extra,
                        bool may_chunk)
{
    const bool chunked = may_chunk && o_.chunked;
    std::string h = std::string("HTTP/1.1 ") + status_text(status) + "\r\nContent-Type: " + type +
                    "\r\nCache-Control: no-store\r\nConnection: close\r\n" + extra;
    if (chunked) {
        h += "Transfer-Encoding: chunked\r\n\r\n";
        /* small chunks, one with an extension, and a trailer: the decoder's every path */
        for (std::size_t i = 0; i < body.size(); i += 7) {
            const std::size_t k = std::min<std::size_t>(7, body.size() - i);
            char sz[32];
            std::snprintf(sz, sizeof(sz), i == 7 ? "%zx;ext=1\r\n" : "%zx\r\n", k);
            h += sz;
            h.append(body, i, k);
            h += "\r\n";
        }
        h += "0\r\nX-Trailer: done\r\n\r\n";
    } else {
        h += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    }
    send_raw(fd, h.data(), h.size());
    wipe(h);
}

void FakeNetcam::error(int fd, int status, const char *code, const char *message)
{
    answer(fd, status, "application/json",
           std::string("{\"error\":\"") + code + "\",\"message\":\"" + esc(message) + "\"}");
}

bool FakeNetcam::allowed(int fd, const Request &rq)
{
    std::string given;
    const auto t = rq.query.find("t");
    if (t != rq.query.end()) {
        given = t->second;
    } else {
        const auto a = rq.headers.find("authorization");
        if (a != rq.headers.end() && a->second.compare(0, 7, "Bearer ") == 0) given = a->second.substr(7);
    }
    const bool ok = !o_.token.empty() && given == o_.token;
    wipe(given);
    if (ok) return true;
    bool slow_down;
    {
        std::lock_guard<std::mutex> lk(m_);
        const std::int64_t now = mono_us();
        slow_down = now - last_auth_fail_ < 1000000;
        last_auth_fail_ = now;
    }
    if (slow_down) error(fd, 429, "slow_down", "One failed attempt a second.");
    else
        error(fd, 401, "token_needed",
              "A token is needed: pair with the BOOT button, or read it from the USB console.");
    return false;
}

std::string FakeNetcam::info_json()
{
    std::lock_guard<std::mutex> lk(m_);
    std::string j = "{\"id\":\"" + esc(o_.id) + "\",\"name\":\"" + esc(name_) + "\",\"fw\":\"" + esc(o_.fw) +
                    "\",\"proto\":1,\"boot_id\":\"" + boot_id_ + "\",\"sensor\":\"" + esc(o_.sensor) +
                    "\",\"xclk_mhz\":20,\"sizes\":[";
    static const char *const names[] = {"QVGA", "VGA", "SVGA", "XGA", "HD", "SXGA", "UXGA", "FHD", "QXGA"};
    static const double fps[] = {30, 30, 30, 27.8, 17.4, 15, 12, 8, 6};
    for (int i = 0; i < 9; ++i) {
        int w = 0, h = 0;
        av_size_dims(names[i], w, h);
        char b[128];
        std::snprintf(b, sizeof(b), "%s{\"name\":\"%s\",\"w\":%d,\"h\":%d,\"fps_max\":%.1f}", i ? "," : "",
                      names[i], w, h, fps[i]);
        j += b;
        if (o_.max_size == names[i]) break;
    }
    j += "],\"defaults\":{\"size\":\"" + stored_size_ + "\",\"quality\":" + std::to_string(quality_) +
         ",\"fps_cap\":" + std::to_string(fps_cap_) + ",\"video_bias_us\":" + std::to_string(bias_us_) +
         "},\"audio\":{\"present\":" + (o_.mic ? "true" : "false") + ",\"rate\":" + std::to_string(mic_rate_) +
         ",\"channels\":1,\"format\":\"S16LE\",\"rates\":[16000,32000]}," +
         (o_.ap ? "\"mode\":\"ap\",\"active_mode\":\"ap\"," : "\"mode\":\"wifi\",\"active_mode\":\"wifi\",") +
         "\"fallback\":false,\"ip\":\"127.0.0.1\",\"host\":\"vhs-cam-b2c3\",\"rssi\":" + (o_.ap ? "0" : "-48") + ",\"uptime\":" +
         std::to_string(dev_at(mono_us()) / 1000000) +
         ",\"temp\":45.5,\"features\":[\"av\",\"stream\",\"snapshot\",\"sd\"]}";
    return j;
}

std::string FakeNetcam::status_json()
{
    std::lock_guard<std::mutex> lk(m_);
    const bool busy = stream_busy_.load();
    const std::int64_t now = mono_us();
    std::string j = "{\"uptime\":" + std::to_string(dev_at(now) / 1000000) + ",\"boot_id\":\"" + boot_id_ +
                    "\",\"reset\":\"poweron\",\"temp\":45.5,\"temp_max\":47.0,\"thermal\":\"ok\","
                    "\"thermal_limits\":{\"throttle\":65,\"pause\":70,\"resume\":62},"
                    "\"wifi\":{" +
                    std::string(o_.ap ? "\"state\":\"ap\",\"mode\":\"ap\",\"active_mode\":\"ap\","
                                      : "\"state\":\"connected\",\"mode\":\"wifi\",\"active_mode\":\"wifi\",") +
                    "\"fallback\":false,\"ip\":\"127.0.0.1\",\"rssi\":" + (o_.ap ? "0" : "-48") + ",\"channel\":6,\"power_save\":\"" +
                    std::string(busy ? "none" : "min_modem") +
                    "\",\"ap_clients\":0,\"networks_stored\":1},"
                    "\"camera\":{\"state\":\"" +
                    std::string(busy ? "running" : "idle") + "\",\"sensor\":\"" + esc(o_.sensor) + "\",\"size\":\"" +
                    (busy ? stream_size_ : stored_size_) + "\",\"quality\":" +
                    std::to_string(busy ? stream_quality_ : quality_) + ",\"fps_cap\":" + std::to_string(fps_cap_) +
                    "},\"audio\":{\"present\":" + (o_.mic ? "true" : "false") + ",\"running\":" +
                    (busy ? "true" : "false") + ",\"rate\":" + std::to_string(mic_rate_) +
                    "},\"stream\":{\"active\":" + (busy ? "true" : "false") + "},\"sd\":{\"mounted\":false},"
                    "\"memory\":{\"heap_int\":120000,\"psram\":4000000},\"pairing\":{\"open\":" +
                    (now < pair_until_ ? "true" : "false") + ",\"remaining_s\":" +
                    std::to_string(now < pair_until_ ? (pair_until_ - now) / 1000000 : 0) + "},\"led\":\"" +
                    (busy ? "on" : "off") + "\"}";
    return j;
}

void FakeNetcam::route(int fd, const Request &rq)
{
    if (rq.method == "GET" && rq.path == "/") {
        answer(fd, 200, "text/plain", "vhs-netcam (fake): a network camera for VHS.\n", "", false);
        return;
    }
    if (rq.method == "POST" && rq.path == "/pair") {
        bool open, slow_down = false;
        {
            std::lock_guard<std::mutex> lk(m_);
            const std::int64_t now = mono_us();
            open = now < pair_until_;
            if (open) {
                pair_until_ = 0; /* once */
            } else {
                slow_down = now - last_auth_fail_ < 1000000;
                last_auth_fail_ = now;
            }
        }
        if (open) {
            std::string body = "{\"token\":\"" + o_.token + "\",\"id\":\"" + esc(o_.id) + "\",\"name\":\"" +
                               esc(setting_name()) + "\"}";
            answer(fd, 200, "application/json", body);
            wipe(body);
        } else if (slow_down) {
            error(fd, 429, "slow_down", "One failed attempt a second.");
        } else {
            error(fd, 403, "pairing_closed", "Hold the camera's BOOT button for 3 seconds, then ask again within 60 "
                                             "seconds.");
        }
        return;
    }
    if ((rq.method == "GET" || rq.method == "POST") && (rq.path == "/controls" || rq.path == "/settings")) {
        if (!allowed(fd, rq)) return;
        const bool ctl = rq.path == "/controls";
        if (rq.method == "POST") {
            if (ctl) post_controls(fd, rq);
            else post_settings(fd, rq);
            return;
        }
        std::string body;
        {
            std::lock_guard<std::mutex> lk(m_);
            body = ctl ? controls_json() : settings_json(false);
        }
        answer(fd, 200, "application/json", body);
        return;
    }
    const bool get = rq.method == "GET";
    const bool known = rq.path == "/info" || rq.path == "/status" || rq.path == "/snapshot.jpg" ||
                       rq.path == "/stream" || rq.path == "/av";
    if (!get || !known) {
        error(fd, 404, "not_found", "No such endpoint.");
        return;
    }
    if (!allowed(fd, rq)) return;
    if (rq.path == "/info") {
        answer(fd, 200, "application/json", info_json());
        return;
    }
    if (rq.path == "/status") {
        answer(fd, 200, "application/json", status_json());
        return;
    }
    /* the picture options */
    std::string size;
    int q = -1, fps = 0;
    auto it = rq.query.find("size");
    if (it != rq.query.end() && !size_name(it->second, size)) {
        error(fd, 400, "size", "size: QVGA VGA SVGA XGA HD SXGA UXGA FHD QXGA or WxH.");
        return;
    }
    it = rq.query.find("q");
    if (it != rq.query.end() && !int_in(it->second, 4, 63, q)) {
        error(fd, 400, "q", "q: JPEG quality from 4 to 63 (lower is better).");
        return;
    }
    it = rq.query.find("fps");
    if (rq.path != "/snapshot.jpg" && it != rq.query.end() && !int_in(it->second, 0, 30, fps)) {
        error(fd, 400, "fps", "fps: 0 to 30 (0: the camera's cap).");
        return;
    }
    if (rq.path == "/snapshot.jpg") {
        std::string use;
        int w = 0, h = 0;
        std::uint64_t t = 0;
        {
            std::lock_guard<std::mutex> lk(m_);
            if (stream_busy_.load() && ((!size.empty() && size != stream_size_) || (q >= 0 && q != stream_quality_))) {
                use.clear();
            } else {
                use = !size.empty() ? size : stream_busy_.load() ? stream_size_ : stored_size_;
            }
            t = dev_at(mono_us());
        }
        if (use.empty()) {
            error(fd, 409, "camera_busy",
                  "The camera runs at another size or quality for a stream or a recording: ask without size and q.");
            return;
        }
        av_size_dims(use, w, h);
        const std::vector<std::uint8_t> f = make_frame(w, h, 0, t, false);
        char ts[48];
        std::snprintf(ts, sizeof(ts), "X-Timestamp: %llu.%06llu\r\n", static_cast<unsigned long long>(t / 1000000),
                      static_cast<unsigned long long>(t % 1000000));
        answer(fd, 200, "image/jpeg", std::string(f.begin(), f.end()), ts, false);
        return;
    }
    const bool mjpeg = rq.path == "/stream";
    const bool video = mjpeg || flag(rq.query, "video", true);
    const bool audio = !mjpeg && flag(rq.query, "audio", true) && o_.mic;
    if (!video && !audio) {
        error(fd, 400, "nothing", "Ask for video, audio or both.");
        return;
    }
    if (!mjpeg && !size.empty()) { /* a size above the sensor's largest */
        static const char *const order[] = {"QVGA", "VGA", "SVGA", "XGA", "HD", "SXGA", "UXGA", "FHD", "QXGA"};
        int at = -1, top = 8;
        for (int i = 0; i < 9; ++i) {
            if (size == order[i]) at = i;
            if (o_.max_size == order[i]) top = i;
        }
        if (at > top) {
            error(fd, 400, "size_unsupported", "This sensor does not make that size.");
            return;
        }
    }
    {
        std::unique_lock<std::mutex> lk(m_);
        if (!mjpeg && refuse_times_ != 0) {
            const int status = refuse_status_;
            const std::string code = refuse_code_;
            if (refuse_times_ > 0) --refuse_times_;
            lk.unlock();
            error(fd, status, code.c_str(), "Refused (a fault of the fake camera).");
            return;
        }
    }
    bool was = false;
    if (!stream_busy_.compare_exchange_strong(was, true)) {
        error(fd, 409, "busy", "Another stream runs (one at a time).");
        return;
    }
    run_av(fd, mjpeg, size, q, fps, video, audio);
}

/* ---- the stream ------------------------------------------------------------------------------------------------- */

void FakeNetcam::run_av(int fd, bool mjpeg, const std::string &size_req, int q_req, int fps_req, bool video,
                        bool audio)
{
    ++streams_;
    std::uint64_t sb_dev;
    std::int64_t sb_host;
    std::string boot, size, cam_name;
    int fps_cap = 15, rate = 16000;
    {
        std::lock_guard<std::mutex> lk(m_);
        stream_fd_ = fd;
        kill_ = 0;
        events_.clear();
        new_size_.clear();
        sb_dev = boot_dev_;
        sb_host = boot_host_;
        boot = boot_id_;
        size = size_req.empty() ? stored_size_ : size_req;
        stream_size_ = size;
        stream_quality_ = q_req >= 0 ? q_req : quality_;
        fps_cap = fps_cap_;
        rate = mic_rate_;
        cam_name = name_;
    }
    const double rate_k = 1.0 + o_.drift_ppm * 1e-6;
    auto dev = [&](std::int64_t h) {
        const double dt = static_cast<double>(h - sb_host) * rate_k;
        return dt <= 0 ? sb_dev : sb_dev + static_cast<std::uint64_t>(std::llround(dt));
    };
    int w = 0, h = 0;
    av_size_dims(size, w, h);
    const int fps = fps_req > 0 ? std::min(fps_req, fps_cap) : fps_cap;
    const std::uint64_t period = o_.frame_period_us > 0 ? static_cast<std::uint64_t>(o_.frame_period_us)
                                                         : static_cast<std::uint64_t>(1000000 / std::max(1, fps));
    const std::uint64_t start = dev(mono_us());
    const std::uint64_t clap_us = static_cast<std::uint64_t>(std::max(0, o_.clap_every_ms)) * 1000;
    const int block = std::max(1, o_.block);

    std::uint32_t seq[kRecTypeMax + 1] = {};
    Lcg rng{12345u};
    bool alive = true;
    std::uint64_t sent_bytes = 0;
    std::int64_t slow_t0 = 0;
    int slow_kbps = 0;
    bool dribble = false;

    /* the bytes of one record (or part), with the link's faults */
    auto write = [&](const std::string &bytes) {
        std::string wire;
        if (o_.chunked && !mjpeg) {
            char sz[24];
            std::snprintf(sz, sizeof(sz), "%zx\r\n", bytes.size());
            wire = sz + bytes + "\r\n";
        }
        const std::string &out = wire.empty() ? bytes : wire;
        std::size_t off = 0;
        while (off < out.size() && alive) {
            std::size_t k = out.size() - off;
            if (dribble) k = std::min<std::size_t>(k, 1 + rng.next() % 7);
            else if (slow_kbps > 0) k = std::min<std::size_t>(k, 1024);
            if (!send_raw(fd, out.data() + off, k)) {
                alive = false;
                break;
            }
            off += k;
            sent_bytes += k;
            if (slow_kbps > 0) {
                const std::int64_t due = slow_t0 + static_cast<std::int64_t>(sent_bytes * 8000 / slow_kbps);
                while (mono_us() < due && !stop_.load()) {
                    {
                        std::lock_guard<std::mutex> lk(m_);
                        if (kill_ == 1 || kill_ == 3) {
                            alive = false;
                            break;
                        }
                    }
                    sleep_ms(1);
                }
            }
            if (stop_.load()) alive = false;
        }
        return alive;
    };
    auto record = [&](RecType t, std::uint8_t flags, std::uint64_t t_us, const std::string &payload) {
        const auto ti = static_cast<std::uint8_t>(t);
        return write(encode_record(ti, flags, seq[ti]++, t_us, payload, o_.header_extra));
    };

    /* the answer's head and HELLO */
    std::string head;
    if (mjpeg) {
        head = std::string("HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace;boundary=") + kBoundary +
               "\r\nCache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n\r\n";
    } else {
        head = std::string("HTTP/1.1 200 OK\r\nContent-Type: ") + kAvContentType +
               "; version=1\r\nCache-Control: no-store\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n" +
               (o_.chunked ? "Transfer-Encoding: chunked\r\n" : "") + "\r\n";
    }
    alive = send_raw(fd, head.data(), head.size());
    if (alive && !mjpeg) {
        char b[640];
        std::snprintf(b, sizeof(b),
                      "{\"proto\":1,\"id\":\"%s\",\"name\":\"%s\",\"fw\":\"%s\",\"sensor\":\"%s\",\"boot_id\":\"%s\","
                      "\"video\":{\"on\":%s,\"size\":\"%s\",\"w\":%d,\"h\":%d,\"quality\":%d,\"fps_cap\":%d,"
                      "\"fps_max\":27.8,\"video_bias_us\":0},"
                      "\"audio\":{\"on\":%s,\"rate\":%d,\"channels\":1,\"format\":\"S16LE\",\"block\":%d},"
                      "\"clock\":{\"unit\":\"us\",\"source\":\"esp_timer\",\"now\":%llu}}",
                      esc(o_.id).c_str(), esc(cam_name).c_str(), esc(o_.fw).c_str(), esc(o_.sensor).c_str(),
                      boot.c_str(), video ? "true" : "false", size.c_str(), w, h, stream_quality_, fps_cap,
                      audio ? "true" : "false", rate, block, static_cast<unsigned long long>(dev(mono_us())));
        const std::uint64_t now = dev(mono_us());
        record(RecType::Hello, 0, now, b);
    }

    struct Pending {
        std::uint64_t t;
        std::uint8_t flags;
        std::string payload; /* PCM payload, or the JPEG */
        bool pcm;
    };
    std::deque<Pending> aq, vq;
    std::uint64_t next_frame = start, frame_n = 0, pos = 0, skipped = 0;
    bool lost_pending = false, first_frame = true, vq_burst = false;
    std::uint64_t next_tick = start + 1000000;
    std::uint64_t frames = 0, chunks = 0, dropped = 0;
    int kill = 0;
    std::string end_reason;
    std::vector<std::int16_t> pcm(static_cast<std::size_t>(block));

    while (alive && !stop_.load()) {
        bool stalled, burst;
        int skip_every;
        std::size_t garb;
        std::deque<std::string> evs;
        std::string resize;
        {
            std::lock_guard<std::mutex> lk(m_);
            kill = kill_;
            end_reason = end_reason_;
            const std::int64_t now = mono_us();
            stalled = now < stall_until_;
            burst = stall_burst_;
            skip_every = skip_every_;
            garb = garbage_;
            garbage_ = 0;
            evs.swap(events_);
            resize.swap(new_size_);
            if (slow_kbps_ != slow_kbps) {
                slow_kbps = slow_kbps_;
                slow_t0 = now;
                sent_bytes = 0;
            }
            dribble = dribble_;
        }
        if (kill) break;
        /* the client went away? */
        {
            pollfd p = {fd, POLLIN, 0};
            if (::poll(&p, 1, 0) > 0) {
                char b[256];
                const ssize_t n = ::recv(fd, b, sizeof(b), MSG_DONTWAIT);
                if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) break;
            }
        }
        const std::uint64_t now_d = dev(mono_us());
        /* sound captured until now */
        auto sample_time = [&](std::uint64_t p) {
            return start + static_cast<std::uint64_t>(std::llround(static_cast<double>(p) * 1e6 / rate));
        };
        while (audio && sample_time(pos + static_cast<std::uint64_t>(block)) <= now_d) {
            const std::uint64_t t = sample_time(pos);
            if (static_cast<int>(aq.size()) >= o_.audio_ring_chunks) {
                ++dropped;
                ++chunks_dropped_;
                lost_pending = true;
            } else {
                for (int i = 0; i < block; ++i) {
                    const double ts = (static_cast<double>(pos) + i) / rate; /* seconds since the stream's start */
                    const std::uint64_t us = static_cast<std::uint64_t>(ts * 1e6);
                    double v = 6000.0 * std::sin(2 * M_PI * 440.0 * ts);
                    if (clap_us && us >= clap_us && us % clap_us < 20000) /* the clap: 20 ms at 1 kHz */
                        v = 24000.0 * std::sin(2 * M_PI * 1000.0 * ts);
                    pcm[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(std::lround(v));
                }
                aq.push_back({t, static_cast<std::uint8_t>(lost_pending ? kFlagLost : 0),
                              pcm_payload(pos, pcm.data(), pcm.size()), true});
                lost_pending = false;
            }
            pos += static_cast<std::uint64_t>(block);
        }
        /* frames captured until now: all of them in a stall's burst, else the newest only */
        if (!resize.empty() && av_size_dims(resize, w, h)) {
            size = resize;
            first_frame = true;
            char b[160];
            std::snprintf(b, sizeof(b), "{\"event\":\"size\",\"size\":\"%s\",\"w\":%d,\"h\":%d,\"quality\":%d}",
                          size.c_str(), w, h, stream_quality_);
            evs.push_back(b);
            std::lock_guard<std::mutex> lk(m_);
            stream_size_ = size;
        }
        while (video && next_frame <= now_d) {
            if (skip_every > 0 && frame_n % static_cast<std::uint64_t>(skip_every) == static_cast<std::uint64_t>(skip_every - 1)) {
                ++frame_n; /* the sensor missed this one */
                next_frame += period;
                continue;
            }
            const std::uint64_t rel = next_frame - start;
            const bool clap = clap_us && rel >= clap_us && rel % clap_us < period;
            if (stalled && burst) {
                vq_burst = true;
            } else if (!vq_burst && !vq.empty()) {
                vq.clear();
                ++skipped;
            }
            const std::vector<std::uint8_t> f = make_frame(w, h, frame_n, next_frame, clap);
            vq.push_back({next_frame, static_cast<std::uint8_t>(first_frame ? kFlagSizeChanged : 0),
                          std::string(f.begin(), f.end()), false});
            first_frame = false;
            ++frame_n;
            next_frame += period;
        }
        if (stalled) {
            sleep_ms(2);
            continue;
        }
        if (garb) {
            std::string g(garb, '\0');
            for (char &ch : g) {
                ch = static_cast<char>(rng.next() & 0xFF);
                if (ch == 'V') ch = 'v'; /* no "VHS1" inside */
            }
            if (!write(g)) break;
        }
        for (const std::string &e : evs)
            if (!mjpeg && !record(RecType::Event, 0, dev(mono_us()), e)) break;
        /* in camera order (sound first at the same time) */
        while (alive && (!aq.empty() || !vq.empty())) {
            const bool take_a = !aq.empty() && (vq.empty() || aq.front().t <= vq.front().t);
            Pending p = std::move(take_a ? aq.front() : vq.front());
            if (take_a) aq.pop_front();
            else vq.pop_front();
            if (p.pcm) {
                if (record(RecType::Pcm, p.flags, p.t, p.payload)) {
                    ++chunks;
                    ++chunks_sent_;
                }
            } else if (mjpeg) {
                char part[200];
                std::snprintf(part, sizeof(part),
                              "--%s\r\nContent-Type: image/jpeg\r\nContent-Length: %zu\r\n"
                              "X-Timestamp: %llu.%06llu\r\n\r\n",
                              kBoundary, p.payload.size(), static_cast<unsigned long long>(p.t / 1000000),
                              static_cast<unsigned long long>(p.t % 1000000));
                if (write(part) && write(p.payload) && write("\r\n")) {
                    ++frames;
                    ++frames_sent_;
                }
            } else if (record(RecType::Jpeg, p.flags, p.t, p.payload)) {
                ++frames;
                ++frames_sent_;
            }
        }
        vq_burst = false;
        const std::uint64_t now2 = dev(mono_us());
        if (alive && !mjpeg && now2 >= next_tick) {
            next_tick += 1000000;
            if (next_tick < now2) next_tick = now2 + 1000000;
            record(RecType::Clock, 0, dev(mono_us()), std::string());
            char b[640];
            std::snprintf(b, sizeof(b),
                          "{\"up\":%llu,\"rssi\":%d,\"frames\":%llu,\"skipped\":%llu,\"fps\":%d.00,\"mbps\":1.00,"
                          "\"camera\":\"running\",\"cam_fps\":%d.00,\"cam_dropped\":0,\"audio_chunks\":%llu,"
                          "\"audio_dropped\":%llu,\"audio_lost_samples\":0,\"queue\":%zu,\"heap_int\":100000,"
                          "\"heap_int_low\":95000,\"psram\":4000000,\"temp\":45.5,\"thermal\":\"ok\","
                          "\"recording\":false}",
                          static_cast<unsigned long long>(now2 / 1000000), o_.ap ? 0 : -48, static_cast<unsigned long long>(frames),
                          static_cast<unsigned long long>(skipped), fps, fps, static_cast<unsigned long long>(chunks),
                          static_cast<unsigned long long>(dropped), aq.size());
            record(RecType::Stats, 0, dev(mono_us()), b);
        }
        sleep_ms(2);
    }
    if (alive && !stop_.load() && !mjpeg && (kill == 2 || kill == 4)) {
        const std::string reason = kill == 2 ? "reboot" : end_reason.empty() ? "stop" : end_reason;
        record(RecType::End, 0, dev(mono_us()), "{\"reason\":\"" + esc(reason) + "\"}");
    }
    if (alive && o_.chunked && !mjpeg) send_raw(fd, "0\r\n\r\n", 5);
    std::lock_guard<std::mutex> lk(m_);
    stream_fd_ = -1;
    kill_ = 0;
    end_reason_.clear();
    stall_until_ = 0;
    stream_busy_ = false;
    cv_.notify_all();
}

} // namespace net
} // namespace vhs
