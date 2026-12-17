/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network cameras as the app sees them (see net_cams.hpp). Log lines name a camera by its id, its name and its
 * address; a token never appears in one.
 */
#include "net/net_cams.hpp"

#include "net/http_client.hpp"
#include "net/net_camera.hpp"
#include "net/v4l2_router.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>

namespace vhs {
namespace net {

int rssi_bars(int rssi)
{
    if (rssi >= 0) return 0;
    if (rssi >= -55) return 4;
    if (rssi >= -65) return 3;
    if (rssi >= -75) return 2;
    return 1;
}

const char *net_result_name(NetResult r)
{
    switch (r) {
    case NetResult::Ok: return "ok";
    case NetResult::Unknown: return "unknown camera";
    case NetResult::Invalid: return "invalid";
    case NetResult::Busy: return "busy";
    case NetResult::Full: return "full";
    case NetResult::WriteFailed: return "write failed";
    }
    return "?";
}

namespace {

template <typename T> bool ready(const std::future<T> &f)
{
    return f.valid() && f.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

bool reachable(NetRowState s)
{
    return s == NetRowState::WiFi || s == NetRowState::CameraNetwork || s == NetRowState::Refused;
}

NetRowState mode_state(const std::string &mode)
{
    return mode == "ap" ? NetRowState::CameraNetwork : NetRowState::WiFi;
}

std::string json_text(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += static_cast<char>(c);
        } else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else {
            o += static_cast<char>(c);
        }
    }
    return o + "\"";
}

/* GET /info with the token at one address: 200 (info), 401 / 403 / 429 (refusal), else nothing */
struct InfoTry {
    bool answered = false;
    int status = 0;
    NetInfo info;
    bool parsed = false;
    std::string code;
};

InfoTry try_info(const std::string &host, int port, const std::string &token, int timeout_ms)
{
    InfoTry t;
    HttpRequest r;
    r.host = host;
    r.port = port;
    r.path = "/info";
    r.token = token;
    r.connect_timeout_ms = timeout_ms;
    r.io_timeout_ms = timeout_ms;
    r.total_timeout_ms = timeout_ms * 2;
    HttpResponse a;
    const HttpError e = http_fetch(r, a, 256 * 1024);
    wipe(r.token);
    if (e != HttpError::None) return t;
    t.answered = true;
    t.status = a.status();
    if (t.status == 200) t.parsed = parse_info(a.body, t.info);
    else {
        std::string msg;
        parse_error_body(a.body, t.code, msg);
    }
    return t;
}

bool post_settings(const std::string &host, int port, const std::string &token, const std::string &body, int timeout_ms)
{
    HttpRequest r;
    r.method = "POST";
    r.host = host;
    r.port = port;
    r.path = "/settings";
    r.token = token;
    r.body = body;
    r.headers.emplace_back("Content-Type", "application/json");
    r.connect_timeout_ms = timeout_ms;
    r.io_timeout_ms = timeout_ms;
    r.total_timeout_ms = timeout_ms * 2;
    HttpResponse a;
    const HttpError e = http_fetch(r, a, 64 * 1024);
    wipe(r.token);
    return e == HttpError::None && a.status() == 200;
}

bool is_ipv4(const std::string &s)
{
    std::uint32_t a = 0;
    return parse_ipv4(s, a);
}

std::string strip_local(const std::string &h)
{
    const std::string suffix = ".local";
    if (h.size() > suffix.size() && h.compare(h.size() - suffix.size(), suffix.size(), suffix) == 0)
        return h.substr(0, h.size() - suffix.size());
    return h;
}

} // namespace

NetCams::NetCams(FileOps &ops, NetCamsOptions o) : ops_(ops), o_(std::move(o)), store_(ops)
{
    if (o_.pair) pair_.set_requester(o_.pair);
    pair_.set_timing(o_.pair_window_ms, o_.pair_no_answer_ms);
}

NetCams::~NetCams()
{
    pair_.reset();
    if (probe_job_.valid()) probe_job_.wait();
    if (find_job_.valid()) find_job_.wait();
    for (ApplyJob &j : applies_)
        if (j.done.valid()) j.done.wait();
}

void NetCams::load(const std::string &path)
{
    store_.load(path);
    const std::size_t n = store_.size();
    if (n) std::fprintf(stderr, "[vhs] network cameras: %zu saved (%s)\n", n, path.c_str());
}

void NetCams::set_read_only(bool on)
{
    store_.set_read_only(on);
}

std::int64_t NetCams::wall_now() const
{
    return o_.wall_s ? o_.wall_s() : static_cast<std::int64_t>(std::time(nullptr));
}

std::string NetCams::path_of(const SavedNetCam &c) const
{
    std::string addr;
    auto it = reach_.find(c.id);
    if (it != reach_.end() && !it->second.address.empty()) addr = it->second.address;
    if (addr.empty()) addr = !c.address.empty() ? c.address : !c.ap_address.empty() ? c.ap_address : c.host + ".local";
    return net_path(addr, c.port);
}

/* ---- the chooser's rows and the finder ------------------------------------------------------------------------- */

std::vector<CameraEntry> NetCams::entries() const
{
    const std::vector<SavedNetCam> saved = store_.list();
    std::vector<CameraEntry> out;
    std::lock_guard<std::mutex> lk(m_);
    for (const SavedNetCam &c : saved) {
        CameraEntry e;
        e.key = c.key();
        e.name = e.label = c.name;
        e.path = path_of(c);
        e.orientation = 2;
        e.network = true;
        auto it = reach_.find(c.id);
        e.net = it != reach_.end() ? it->second.state : NetRowState::Checking;
        if (e.net == NetRowState::WiFi && it != reach_.end() && it->second.have_info) e.bars = rssi_bars(it->second.info.rssi);
        out.push_back(e);
    }
    return out;
}

NetRowState NetCams::state_of(const std::string &key) const
{
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.has(id)) return NetRowState::None;
    std::lock_guard<std::mutex> lk(m_);
    auto it = reach_.find(id);
    return it != reach_.end() ? it->second.state : NetRowState::Checking;
}

bool NetCams::is_saved(const std::string &key) const
{
    const std::string id = net_id_of_key(key);
    return !id.empty() && store_.has(id);
}

bool NetCams::ref_for(const std::string &key, CameraRef &out)
{
    SavedNetCam c;
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.get(id, c)) return false;
    std::string path;
    {
        std::lock_guard<std::mutex> lk(m_);
        path = path_of(c);
    }
    out = CameraRef();
    out.path = path;
    out.name = key;
    out.id.stable = key;
    out.id.product = c.name;
    out.id.manufacturer = kNetMake;
    out.id.model = net_exif_model(c.sensor);
    out.card = c.name.substr(0, 31);
    out.orientation = 2; /* external */
    if (router_) {
        if (NetCamera *cam = router_->camera(path)) { /* registered before: its hold and sound queue stay */
            cam->set_token(c.token);
            cam->set_saved(c.id, c.name);
        } else {
            NetCamConfig cfg;
            if (!parse_net_path(path, cfg.host, cfg.port)) {
                wipe(c.token);
                return false;
            }
            cfg.token = c.token;
            cfg.expect_id = c.id;
            cfg.name = c.name;
            cfg.video_bias_us = o_.video_bias_us;
            router_->add(cfg);
            wipe(cfg.token);
        }
    }
    wipe(c.token);
    return true;
}

/* ---- checks ----------------------------------------------------------------------------------------------------- */

NetCams::ProbeOut NetCams::probe_one(const SavedNetCam &c, int timeout_ms, const std::vector<MdnsService> *found) const
{
    ProbeOut p;
    p.id = c.id;
    std::vector<std::string> addrs;
    for (const std::string &a : {c.address, c.ap_address})
        if (!a.empty() && std::find(addrs.begin(), addrs.end(), a) == addrs.end()) addrs.push_back(a);
    if (addrs.empty() && !c.host.empty()) addrs.push_back(c.host + ".local");
    if (found) { /* the mDNS fallback: where its id is announced now */
        std::vector<std::string> more;
        for (const MdnsService &s : *found)
            if (s.txt_value("id") == c.id && !s.address.empty() &&
                std::find(addrs.begin(), addrs.end(), s.address) == addrs.end())
                more.push_back(s.address);
        addrs = more;
    }
    for (const std::string &a : addrs) {
        InfoTry t;
        if (o_.info) { /* V8: the scenes' cameras */
            t.status = o_.info(a, c.port, t.info, t.code);
            t.answered = t.status != 0;
            t.parsed = t.status == 200;
        } else {
            t = try_info(a, c.port, c.token, timeout_ms);
        }
        if (!t.answered) continue;
        if (t.status == 200) {
            if (!t.parsed || t.info.id != c.id) continue; /* another camera (or something else) has this address now */
            p.state = mode_state(t.info.mode);
            p.address = a;
            p.by_mdns = found != nullptr;
            p.info = t.info;
            p.have_info = true;
            /* the user's Picture quality and Frame rate, when the camera runs other values (another deck, the console) */
            std::string body;
            if (c.have_quality && t.info.def_quality > 0 && t.info.def_quality != net_quality_value(c.quality))
                body += "\"quality\":" + std::to_string(net_quality_value(c.quality));
            if (c.have_rate && t.info.fps_cap >= 0 && t.info.fps_cap != net_rate_cap(c.rate))
                body += std::string(body.empty() ? "" : ",") + "\"fps_cap\":" + std::to_string(net_rate_cap(c.rate));
            if (!body.empty())
                p.applied = (o_.post ? o_.post(a, c.port, "{" + body + "}") : post_settings(a, c.port, c.token, "{" + body + "}", timeout_ms)) ? 1 : -1;
            return p;
        }
        if (t.status == 401 || (t.status == 403 && t.code == "lan_only")) {
            p.state = NetRowState::Refused;
            p.address = a;
            p.by_mdns = found != nullptr;
            return p;
        }
        if (t.status == 429) { /* answered, the token not checked now: there, as it was last seen */
            p.state = mode_state(c.mode);
            p.address = a;
            p.by_mdns = found != nullptr;
            return p;
        }
    }
    p.state = NetRowState::NotReachable;
    return p;
}

std::vector<MdnsService> NetCams::browse_now(int wait_ms) const
{
    MdnsBrowseOptions mo = o_.mdns;
    mo.wait_ms = wait_ms;
    const MdnsBrowseResult r = o_.browse ? o_.browse(mo) : mdns_browse(mo);
    return r.services;
}

bool NetCams::live_facts(const SavedNetCam &c, Reach &r) const
{
    if (!router_) return false;
    NetCamera *cam = router_->camera(path_of(c));
    if (!cam) return false;
    const NetCamStatus st = cam->status();
    if (st.link == NetLink::Held || st.link == NetLink::Starting) return true; /* reconnecting: its state as it was */
    if (st.link != NetLink::Streaming) return false;
    r.state = mode_state(st.info.mode);
    r.info = st.info;
    r.have_info = true;
    if (st.stats.rssi < 0 && st.stats.rssi > -127) r.info.rssi = static_cast<int>(st.stats.rssi);
    if (st.stats.temp > -100) r.info.temp = st.stats.temp;
    std::string host;
    int port = 0;
    if (parse_net_path(cam->path(), host, port)) r.address = host;
    return true;
}

void NetCams::check_soon()
{
    probe_soon_ = true;
}

void NetCams::watch(bool on)
{
    if (on && !watch_) probe_soon_ = true;
    watch_ = on;
}

void NetCams::start_probe(std::int64_t now_ms)
{
    probe_soon_ = false;
    next_probe_ = now_ms + (watch_ ? o_.probe_watch_ms : o_.probe_idle_ms);
    std::vector<SavedNetCam> todo;
    for (const SavedNetCam &c : store_.list()) {
        std::lock_guard<std::mutex> lk(m_);
        Reach r;
        if (live_facts(c, r)) {
            if (r.have_info) {
                r.at_ms = now_ms;
                Reach &old = reach_[c.id];
                if (old.state != r.state || rssi_bars(old.info.rssi) != rssi_bars(r.info.rssi)) ++rows_gen_;
                old = r;
            }
            continue;
        }
        todo.push_back(c);
    }
    if (todo.empty()) return;
    const bool fallback = now_ms - last_fallback_ >= o_.mdns_fallback_ms;
    if (fallback) last_fallback_ = now_ms;
    const int timeout = o_.probe_timeout_ms;
    probe_job_ = std::async(std::launch::async, [this, todo, timeout, fallback]() mutable {
        std::vector<ProbeOut> out;
        bool missing = false;
        for (const SavedNetCam &c : todo) {
            out.push_back(probe_one(c, timeout, nullptr));
            missing = missing || out.back().state == NetRowState::NotReachable;
        }
        if (missing && fallback) {
            const std::vector<MdnsService> found = browse_now(o_.mdns.wait_ms);
            for (std::size_t i = 0; i < todo.size(); ++i)
                if (out[i].state == NetRowState::NotReachable) {
                    ProbeOut again = probe_one(todo[i], timeout, &found);
                    if (again.state != NetRowState::NotReachable) out[i] = again;
                }
        }
        for (SavedNetCam &c : todo) wipe(c.token);
        return out;
    });
}

void NetCams::apply_probe(const ProbeOut &p)
{
    ++checks_;
    SavedNetCam c;
    if (!store_.get(p.id, c)) return; /* forgotten meanwhile */
    NetRowState before;
    {
        std::lock_guard<std::mutex> lk(m_);
        Reach &r = reach_[p.id];
        before = r.state;
        r.state = p.state;
        r.at_ms = now_;
        if (p.state != NetRowState::NotReachable) r.address = p.address;
        if (p.have_info) {
            r.info = p.info;
            r.have_info = true;
        }
    }
    if (before != p.state) ++rows_gen_;
    if (before != p.state)
        std::fprintf(stderr, "[vhs] network camera %s (%s): %s%s%s\n", c.id.c_str(), c.name.c_str(), net_row_state_name(p.state),
                     p.address.empty() ? "" : " at ", p.address.c_str());
    if (p.applied == 1) std::fprintf(stderr, "[vhs] network camera %s: Picture quality and Frame rate sent again\n", c.id.c_str());
    if (!p.have_info) {
        wipe(c.token);
        return;
    }
    /* what the camera says of itself: the address it answered at (the last one, or its own network's), its mode, ... */
    SavedNetCam n = c;
    if (p.info.mode == "ap") n.ap_address = p.address;
    else n.address = p.address;
    if (n.address.empty()) n.address = p.address;
    if (!p.info.mode.empty()) n.mode = p.info.mode;
    if (!p.info.sensor.empty()) n.sensor = p.info.sensor;
    if (!p.info.fw.empty()) n.fw = p.info.fw;
    if (!p.info.host.empty()) n.host = strip_local(p.info.host);
    if (n != c) {
        const int r = store_.put(n);
        ++rows_gen_;
        if (p.by_mdns) std::fprintf(stderr, "[vhs] network camera %s: found by mDNS at %s%s\n", c.id.c_str(), p.address.c_str(),
                                    r < 0 ? " (not saved)" : "");
    }
    wipe(n.token);
    wipe(c.token);
}

void NetCams::take_probe(std::vector<ProbeOut> out)
{
    for (const ProbeOut &p : out) apply_probe(p);
}

NetRowState NetCams::probe_now(const std::string &key, int timeout_ms)
{
    SavedNetCam c;
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.get(id, c)) return NetRowState::None;
    const ProbeOut p = probe_one(c, timeout_ms, nullptr);
    wipe(c.token);
    std::lock_guard<std::mutex> lk(m_);
    Reach &r = reach_[id];
    if (r.state != p.state) ++rows_gen_;
    r.state = p.state;
    if (p.state != NetRowState::NotReachable) r.address = p.address;
    if (p.have_info) {
        r.info = p.info;
        r.have_info = true;
    }
    return p.state;
}

/* ---- the Add page --------------------------------------------------------------------------------------------- */

void NetCams::find_start()
{
    std::lock_guard<std::mutex> lk(m_);
    find_open_ = true;
    rounds_ = 0;
    found_.clear();
    find_error_.clear();
    next_find_ = 0;
}

void NetCams::find_stop()
{
    std::lock_guard<std::mutex> lk(m_);
    find_open_ = false;
}

void NetCams::find_again()
{
    std::lock_guard<std::mutex> lk(m_);
    next_find_ = 0;
}

void NetCams::start_find()
{
    MdnsBrowseOptions mo = o_.mdns;
    auto browse = o_.browse;
    find_job_ = std::async(std::launch::async, [mo, browse] { return browse ? browse(mo) : mdns_browse(mo); });
}

void NetCams::take_find(MdnsBrowseResult r)
{
    ++searches_;
    std::vector<SavedNetCam> saved = store_.list();
    std::vector<SavedNetCam> moved;
    {
        std::lock_guard<std::mutex> lk(m_);
        ++rounds_;
        find_error_ = r.error;
        for (Seen &s : found_) ++s.missed;
        for (const MdnsService &s : r.services) {
            FoundCamera f;
            f.id = s.txt_value("id");
            if (!valid_net_id(f.id)) f.id.clear();
            f.name = s.txt_value("name");
            if (f.name.empty()) f.name = s.instance;
            f.host = s.host;
            f.address = s.address;
            f.port = s.port > 0 ? s.port : 80;
            f.sensor = s.txt_value("sensor");
            f.fw = s.txt_value("fw");
            f.mode = s.txt_value("mode");
            if (f.address.empty()) continue;
            bool have = false;
            for (Seen &x : found_) {
                if (f.id.empty() ? (x.cam.id.empty() && x.cam.name == f.name) : x.cam.id == f.id) {
                    x.cam = f;
                    x.missed = 0;
                    have = true;
                }
            }
            if (!have) found_.push_back(Seen{f, 0});
            /* "the stored camera is tried at its last address, then by mDNS" (066 5.2): a saved one elsewhere now */
            for (const SavedNetCam &c : saved)
                if (!f.id.empty() && c.id == f.id && f.address != (f.mode == "ap" ? c.ap_address : c.address)) {
                    SavedNetCam n = c;
                    if (f.mode == "ap") n.ap_address = f.address;
                    else n.address = f.address;
                    n.port = f.port;
                    moved.push_back(n);
                }
        }
        found_.erase(std::remove_if(found_.begin(), found_.end(), [](const Seen &s) { return s.missed >= 2; }), found_.end());
    }
    for (SavedNetCam &n : moved) {
        store_.put(n);
        ++rows_gen_;
        std::fprintf(stderr, "[vhs] network camera %s: announced at %s\n", n.id.c_str(), n.address.c_str());
        wipe(n.token);
        probe_soon_ = true;
    }
    for (SavedNetCam &c : saved) wipe(c.token);
}

NetFoundView NetCams::found() const
{
    NetFoundView v;
    std::vector<Seen> seen;
    {
        std::lock_guard<std::mutex> lk(m_);
        v.open = find_open_;
        v.searching = find_job_.valid();
        v.rounds = rounds_;
        v.error = find_error_;
        seen = found_;
    }
    for (const Seen &s : seen) {
        FoundCamera f = s.cam;
        f.saved = !f.id.empty() && store_.has(f.id);
        v.cameras.push_back(f);
    }
    return v;
}

/* ---- pairing ---------------------------------------------------------------------------------------------------- */

bool NetCams::pair_found(const std::string &id_or_name, std::int64_t now_ms)
{
    PairTarget t;
    bool have = false;
    std::string id;
    {
        std::lock_guard<std::mutex> lk(m_);
        for (const Seen &s : found_)
            if ((!s.cam.id.empty() && s.cam.id == id_or_name) || (s.cam.id.empty() && s.cam.name == id_or_name)) {
                t.host = s.cam.address;
                t.port = s.cam.port;
                t.name = s.cam.name;
                id = s.cam.id;
                have = true;
                break;
            }
    }
    if (!have) return false;
    if (static_cast<int>(store_.size()) >= kMaxNetCameras && (id.empty() || !store_.has(id))) {
        std::fprintf(stderr, "[vhs] pairing: %d cameras saved, none more\n", kMaxNetCameras);
        return false;
    }
    t.connect_timeout_ms = o_.pair_connect_ms;
    t.io_timeout_ms = o_.pair_io_ms;
    last_target_ = t;
    last_typed_ = false;
    paired_key_.clear();
    paired_error_ = 0;
    pair_.start(t, now_ms);
    return true;
}

NetResult NetCams::pair_address(const std::string &address, const std::string &token, std::int64_t now_ms)
{
    PairTarget t;
    if (!parse_net_address(address, t.host, t.port)) return NetResult::Invalid;
    std::string tok;
    bool blank = true;
    for (char c : token) blank = blank && (c == ' ' || c == '\t' || c == '\r' || c == '\n');
    if (!blank && !clean_net_token(token, tok)) return NetResult::Invalid;
    if (static_cast<int>(store_.size()) >= kMaxNetCameras) return NetResult::Full;
    t.name = t.host;
    t.connect_timeout_ms = o_.pair_connect_ms;
    t.io_timeout_ms = o_.pair_io_ms;
    last_target_ = t;
    last_typed_ = !tok.empty();
    t.token = tok;
    wipe(tok);
    paired_key_.clear();
    paired_error_ = 0;
    pair_.start(t, now_ms);
    wipe(t.token);
    return NetResult::Ok;
}

NetResult NetCams::pair_saved(const std::string &key, std::int64_t now_ms)
{
    SavedNetCam c;
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.get(id, c)) return NetResult::Unknown;
    PairTarget t;
    {
        std::lock_guard<std::mutex> lk(m_);
        auto it = reach_.find(id);
        t.host = it != reach_.end() && !it->second.address.empty() ? it->second.address : std::string();
    }
    if (t.host.empty()) t.host = !c.address.empty() ? c.address : !c.ap_address.empty() ? c.ap_address : c.host + ".local";
    t.port = c.port;
    t.name = c.name;
    t.connect_timeout_ms = o_.pair_connect_ms;
    t.io_timeout_ms = o_.pair_io_ms;
    wipe(c.token);
    last_target_ = t;
    last_typed_ = false;
    paired_key_.clear();
    paired_error_ = 0;
    pair_.start(t, now_ms);
    return NetResult::Ok;
}

bool NetCams::pair_retry(std::int64_t now_ms)
{
    if (last_target_.host.empty() || last_typed_) return false;
    paired_key_.clear();
    paired_error_ = 0;
    pair_.start(last_target_, now_ms);
    return true;
}

void NetCams::pair_cancel()
{
    pair_.cancel();
}

void NetCams::pair_close()
{
    pair_.reset();
    paired_key_.clear();
    paired_error_ = 0;
}

void NetCams::take_pairing()
{
    if (pair_.state() != PairState::Paired || !paired_key_.empty()) return;
    PairResult res;
    if (!pair_.take(res)) return;
    SavedNetCam c;
    const bool known = store_.get(res.id, c);
    if (!known) {
        c = SavedNetCam();
        c.id = res.id;
        std::string name;
        c.name = clean_net_name(res.name, name) ? name : clean_net_name(res.info.name, name) ? name : last_target_.name;
        c.added = wall_now();
    }
    wipe(c.token);
    c.token = res.token;
    const std::string reached = last_target_.host;
    c.port = last_target_.port;
    std::string addr = reached;
    if (!is_ipv4(addr) && res.have_info && is_ipv4(res.info.ip)) addr = res.info.ip; /* a typed name: its address */
    if (!is_ipv4(reached)) c.host = strip_local(reached);
    if (res.have_info) {
        if (!res.info.mode.empty()) c.mode = res.info.mode;
        if (!res.info.sensor.empty()) c.sensor = res.info.sensor;
        if (!res.info.fw.empty()) c.fw = res.info.fw;
        if (!res.info.host.empty()) c.host = strip_local(res.info.host);
    }
    if (c.mode == "ap") c.ap_address = addr;
    if (c.mode != "ap" || c.address.empty()) c.address = addr;
    const int r = store_.put(c);
    paired_error_ = r < 0 ? r : 0;
    paired_known_ = known;
    paired_key_ = c.key();
    ++rows_gen_;
    {
        std::lock_guard<std::mutex> lk(m_);
        Reach &re = reach_[c.id];
        re.state = mode_state(c.mode);
        re.address = addr;
        re.at_ms = now_;
        if (res.have_info) {
            re.info = res.info;
            re.have_info = true;
        }
    }
    if (router_) { /* a camera already registered at this address takes the new token */
        if (NetCamera *cam = router_->camera(net_path(addr, c.port))) {
            cam->set_token(c.token);
            cam->set_saved(c.id, c.name);
        }
    }
    std::fprintf(stderr, "[vhs] network camera %s (%s): paired at %s:%d%s%s\n", c.id.c_str(), c.name.c_str(), addr.c_str(),
                 c.port, known ? ", a new token for a saved camera" : "", r < 0 ? " (NOT saved: the file could not be written)" : "");
    wipe(c.token);
    wipe(res.token);
}

NetPairView NetCams::pair_view(std::int64_t now_ms) const
{
    NetPairView v;
    v.state = pair_.state();
    v.why = pair_.why();
    v.remaining_s = pair_.remaining_s(now_ms);
    v.typed = last_typed_;
    v.address = last_target_.host;
    v.name = last_target_.name;
    if (v.state == PairState::Paired && !paired_key_.empty()) {
        v.key = paired_key_;
        v.known = paired_known_;
        v.save_error = paired_error_;
        SavedNetCam c;
        if (store_.get(net_id_of_key(paired_key_), c)) v.name = c.name;
        else if (!pair_.paired_name().empty()) v.name = pair_.paired_name();
    }
    return v;
}

/* ---- the camera page -------------------------------------------------------------------------------------------- */

bool NetCams::last_info(const std::string &key, NetInfo &out) const
{
    const std::string id = net_id_of_key(key);
    if (id.empty()) return false;
    std::lock_guard<std::mutex> lk(m_);
    auto it = reach_.find(id);
    if (it == reach_.end() || !it->second.have_info) return false;
    out = it->second.info;
    return true;
}

NetCamPage NetCams::page(const std::string &key) const
{
    NetCamPage p;
    SavedNetCam c;
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.get(id, c)) return p;
    p.found = true;
    p.key = key;
    p.id = c.id;
    p.name = c.name;
    p.host = c.host;
    p.model = c.model;
    p.sensor = c.sensor;
    p.fw = c.fw;
    p.port = c.port;
    p.mode = c.mode;
    p.address = !c.address.empty() ? c.address : c.ap_address;
    p.quality = c.quality;
    p.quality_chosen = c.have_quality;
    p.rate = c.rate;
    p.rate_chosen = c.have_rate;
    Reach r;
    bool have = false, live = false;
    {
        std::lock_guard<std::mutex> lk(m_);
        auto it = reach_.find(id);
        if (it != reach_.end()) {
            r = it->second;
            have = true;
        }
        Reach lr;
        if (live_facts(c, lr) && lr.have_info) {
            r = lr;
            have = live = true;
        }
    }
    if (have) {
        p.state = r.state;
        if (!r.address.empty()) p.address = r.address;
        if (r.have_info) {
            if (!r.info.mode.empty()) p.mode = r.info.mode;
            p.rssi = r.info.rssi;
            p.bars = rssi_bars(r.info.rssi);
            p.temp = r.info.temp;
            if (!c.have_quality && r.info.def_quality > 0) p.quality = net_quality_of(r.info.def_quality);
            if (!c.have_rate && r.info.fps_cap >= 0) p.rate = net_rate_of(r.info.fps_cap);
        }
    }
    if (live && router_) {
        if (NetCamera *cam = router_->camera(path_of(c))) {
            const NetCamStatus st = cam->status();
            p.streaming = st.link == NetLink::Streaming;
            p.fps = st.stats.fps;
            p.mbps = st.stats.mbps;
        }
    }
    auto a = apply_.find(id);
    if (a != apply_.end()) p.apply = a->second;
    wipe(c.token);
    return p;
}

void NetCams::send_settings(const SavedNetCam &c, const std::string &body)
{
    std::string path;
    {
        std::lock_guard<std::mutex> lk(m_);
        path = path_of(c);
    }
    std::string host;
    int port = 80;
    if (!parse_net_path(path, host, port) || c.token.empty()) {
        apply_[c.id] = NetApply::Failed;
        return;
    }
    apply_[c.id] = NetApply::Sending;
    std::string token = c.token;
    const int timeout = o_.pair_connect_ms;
    ApplyJob j;
    j.id = c.id;
    const auto post = o_.post;
    j.done = std::async(std::launch::async, [host, port, token, body, timeout, post]() mutable {
        const bool ok = post ? post(host, port, body) : post_settings(host, port, token, body, timeout);
        wipe(token);
        return ok;
    });
    wipe(token);
    applies_.push_back(std::move(j));
}

NetResult NetCams::rename(const std::string &key, const std::string &name)
{
    std::string clean;
    if (!clean_net_name(name, clean)) return NetResult::Invalid;
    SavedNetCam c;
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.get(id, c)) return NetResult::Unknown;
    const std::string was = c.name;
    c.name = clean;
    const int r = store_.put(c);
    ++rows_gen_;
    if (router_)
        for (const std::string &p : router_->paths())
            if (NetCamera *cam = router_->camera(p))
                if (cam->identity().stable == key) cam->set_saved(id, clean);
    send_settings(c, "{\"name\":" + json_text(clean) + "}");
    std::fprintf(stderr, "[vhs] network camera %s: renamed \"%s\" -> \"%s\"%s\n", id.c_str(), was.c_str(), clean.c_str(),
                 r < 0 ? " (not saved)" : "");
    wipe(c.token);
    return r < 0 ? NetResult::WriteFailed : NetResult::Ok;
}

NetResult NetCams::set_quality(const std::string &key, NetQuality q)
{
    SavedNetCam c;
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.get(id, c)) return NetResult::Unknown;
    c.have_quality = true;
    c.quality = q;
    const int r = store_.put(c);
    send_settings(c, "{\"quality\":" + std::to_string(net_quality_value(q)) + "}");
    std::fprintf(stderr, "[vhs] network camera %s: Picture quality %s (%d)\n", id.c_str(), net_quality_word(q), net_quality_value(q));
    wipe(c.token);
    return r < 0 ? NetResult::WriteFailed : NetResult::Ok;
}

NetResult NetCams::set_rate(const std::string &key, NetRate rt)
{
    SavedNetCam c;
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.get(id, c)) return NetResult::Unknown;
    c.have_rate = true;
    c.rate = rt;
    const int r = store_.put(c);
    send_settings(c, "{\"fps_cap\":" + std::to_string(net_rate_cap(rt)) + "}");
    std::fprintf(stderr, "[vhs] network camera %s: Frame rate at most %d fps\n", id.c_str(), net_rate_cap(rt));
    wipe(c.token);
    return r < 0 ? NetResult::WriteFailed : NetResult::Ok;
}

NetResult NetCams::forget(const std::string &key)
{
    const std::string id = net_id_of_key(key);
    if (id.empty() || !store_.has(id)) return NetResult::Unknown;
    const int r = store_.remove(id);
    if (router_)
        for (const std::string &p : router_->paths())
            if (NetCamera *cam = router_->camera(p))
                if (cam->identity().stable == key) cam->set_token(std::string()); /* the old token wiped from memory */
    {
        std::lock_guard<std::mutex> lk(m_);
        reach_.erase(id);
    }
    apply_.erase(id);
    ++rows_gen_;
    std::fprintf(stderr, "[vhs] network camera %s: forgotten%s\n", id.c_str(), r < 0 ? " (the file could not be written)" : "");
    return r < 0 ? NetResult::WriteFailed : NetResult::Ok;
}

/* ---- the step ----------------------------------------------------------------------------------------------------- */

void NetCams::step(std::int64_t now_ms)
{
    now_ = now_ms;
    if (ready(probe_job_)) take_probe(probe_job_.get());
    if (!probe_job_.valid() && (probe_soon_ || now_ms >= next_probe_) && store_.size() > 0) start_probe(now_ms);
    if (ready(find_job_)) {
        MdnsBrowseResult r = find_job_.get();
        bool open;
        {
            std::lock_guard<std::mutex> lk(m_);
            open = find_open_;
            next_find_ = now_ms + o_.find_every_ms;
        }
        if (open) take_find(r);
    }
    bool want_find;
    {
        std::lock_guard<std::mutex> lk(m_);
        want_find = find_open_ && !find_job_.valid() && now_ms >= next_find_;
    }
    if (want_find) start_find();
    pair_.step(now_ms);
    take_pairing();
    for (auto it = applies_.begin(); it != applies_.end();) {
        if (!ready(it->done)) {
            ++it;
            continue;
        }
        const bool ok = it->done.get();
        if (store_.has(it->id)) apply_[it->id] = ok ? NetApply::Done : NetApply::Failed;
        if (!ok) std::fprintf(stderr, "[vhs] network camera %s: the change did not reach the camera (sent again at its next check)\n",
                              it->id.c_str());
        it = applies_.erase(it);
    }
}

bool NetCams::idle() const
{
    return !probe_job_.valid() && !find_job_.valid() && !pair_.busy() && applies_.empty();
}

/* ---- the composite finder ----------------------------------------------------------------------------------------- */

namespace {

class CompositeFinder final : public CameraFinder {
public:
    CompositeFinder(std::unique_ptr<CameraFinder> usb, NetCams &net, int fallback_ms)
        : usb_(std::move(usb)), net_(net), fallback_ms_(fallback_ms)
    {
    }

    bool find(CameraRef &out) override
    {
        std::string pref;
        {
            std::lock_guard<std::mutex> lk(m_);
            pref = pref_;
        }
        if (net_.is_saved(pref)) {
            CameraRef usb;
            if (!usb_ || !usb_->find(usb)) return net_.ref_for(pref, out); /* its open says whether it answers */
            NetRowState s = net_.state_of(pref);
            if (!reachable(s)) s = net_.probe_now(pref, fallback_ms_);
            if (reachable(s)) return net_.ref_for(pref, out);
            out = usb; /* "Garden cam is not reachable: using ..." (the toast of a camera not plugged in) */
            out.fallback = true;
            out.wanted = pref;
            return true;
        }
        if (usb_ && usb_->find(out)) return true;
        for (const CameraEntry &e : net_.entries())
            if (e.usable()) return net_.ref_for(e.key, out);
        return false;
    }

    void prefer(const std::string &key) override
    {
        {
            std::lock_guard<std::mutex> lk(m_);
            pref_ = key;
        }
        if (usb_) usb_->prefer(key);
    }

    std::vector<CameraEntry> list() override
    {
        std::vector<CameraEntry> all = usb_ ? usb_->list() : std::vector<CameraEntry>();
        merge_net_entries(all, net_.entries());
        return all;
    }

private:
    std::unique_ptr<CameraFinder> usb_;
    NetCams &net_;
    int fallback_ms_;
    std::mutex m_;
    std::string pref_;
};

} // namespace

void merge_net_entries(std::vector<CameraEntry> &all, const std::vector<CameraEntry> &net)
{
    all.erase(std::remove_if(all.begin(), all.end(), [](const CameraEntry &e) { return e.network; }), all.end());
    for (CameraEntry e : net) {
        const std::string base = e.label;
        for (int n = 2;; ++n) { /* every label distinct (a network camera named like a USB one) */
            bool clash = false;
            for (const CameraEntry &x : all) clash = clash || x.label == e.label;
            if (!clash) break;
            e.label = base + " #" + std::to_string(n);
        }
        all.push_back(e);
    }
}

std::unique_ptr<CameraFinder> make_composite_finder(std::unique_ptr<CameraFinder> usb, NetCams &net, int fallback_ms)
{
    return std::unique_ptr<CameraFinder>(new CompositeFinder(std::move(usb), net, fallback_ms));
}

} // namespace net
} // namespace vhs
