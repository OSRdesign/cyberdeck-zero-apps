/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network cameras of the headless scenes (see scene_net.hpp).
 */
#include "net/scene_net.hpp"

#include "net/http_client.hpp"
#include "net/net_camera.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>

namespace vhs {
namespace net {
namespace {

std::vector<std::string> split(const std::string &s, char sep)
{
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i <= s.size()) {
        std::size_t j = s.find(sep, i);
        if (j == std::string::npos) j = s.size();
        out.push_back(s.substr(i, j - i));
        i = j + 1;
    }
    return out;
}

std::string trim(const std::string &s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
    return s.substr(a, b - a);
}

std::int64_t mono_ms_now()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

const SceneCam *find_by_address(const SceneNetSpec &s, const std::string &address)
{
    for (const SceneCam &c : s.saved)
        if (c.address == address) return &c;
    for (const SceneCam &c : s.found)
        if (c.address == address) return &c;
    return nullptr;
}

const SceneCam *find_by_name(const std::vector<SceneCam> &v, const std::string &name)
{
    for (const SceneCam &c : v)
        if (c.name == name) return &c;
    return nullptr;
}

/* The first request of a pairing session at each address (a request 3 s after the last one starts a new session). */
struct PairClock {
    std::mutex m;
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> at; /* host -> first, last */
    std::int64_t since_first(const std::string &host)
    {
        std::lock_guard<std::mutex> lk(m);
        const std::int64_t now = mono_ms_now();
        auto it = at.find(host);
        if (it == at.end() || now - it->second.second > 3000) {
            at[host] = {now, now};
            return 0;
        }
        it->second.second = now;
        return now - it->second.first;
    }
};

} // namespace

std::string scene_cam_id(const std::string &name)
{
    std::uint32_t h = 2166136261u; /* FNV-1a */
    for (unsigned char c : name) {
        h ^= c;
        h *= 16777619u;
    }
    char b[16];
    std::snprintf(b, sizeof(b), "%06x", static_cast<unsigned>(h & 0xffffffu));
    return b;
}

void parse_scene_net(const std::string &saved, const std::string &mdns, const std::string &pair, const std::string &netcam,
                     SceneNetSpec &out, std::string *warn)
{
    auto note = [warn](const std::string &w) {
        if (warn) *warn += (warn->empty() ? "" : "; ") + w;
    };
    out = SceneNetSpec();
    int n = 0;
    if (!trim(saved).empty())
        for (const std::string &item : split(saved, ',')) {
            const std::vector<std::string> f = split(item, ':');
            SceneCam c;
            c.name = trim(f[0]);
            if (c.name.empty()) continue;
            if (f.size() > 1 && !trim(f[1]).empty()) c.state = trim(f[1]);
            if (c.state != "wifi" && c.state != "ap" && c.state != "off" && c.state != "refused") {
                note("VHS_FAKE_NET: " + c.state + ": wifi");
                c.state = "wifi";
            }
            if (f.size() > 2 && !trim(f[2]).empty()) c.rssi = std::atoi(trim(f[2]).c_str());
            else if (c.state == "ap") c.rssi = 0;
            if (f.size() > 3 && !trim(f[3]).empty()) c.temp = std::atof(trim(f[3]).c_str());
            c.id = scene_cam_id(c.name);
            c.host = "vhs-cam-" + c.id.substr(2);
            c.address = c.state == "ap" ? "10.44.0.1" : "192.168.1." + std::to_string(50 + n);
            c.saved = true;
            out.saved.push_back(c);
            ++n;
        }
    if (trim(mdns) != "none" && !trim(mdns).empty())
        for (const std::string &item : split(mdns, ',')) {
            const std::string name = trim(item);
            if (name.empty()) continue;
            if (const SceneCam *s = find_by_name(out.saved, name)) {
                out.found.push_back(*s);
                continue;
            }
            SceneCam c;
            c.name = name;
            c.id = scene_cam_id(name);
            c.host = name.compare(0, 8, "vhs-cam-") == 0 ? name : "vhs-cam-" + c.id.substr(2);
            c.address = "192.168.1." + std::to_string(50 + n);
            out.found.push_back(c);
            ++n;
        }
    if (!trim(pair).empty()) {
        const std::string p = trim(pair);
        const std::size_t at = p.find('@');
        out.pair = p.substr(0, at);
        if (at != std::string::npos) out.pair_ms = std::max(500, std::atoi(p.substr(at + 1).c_str()));
        if (out.pair != "wait" && out.pair != "paired" && out.pair != "notpressed" && out.pair != "noanswer" && out.pair != "refused" &&
            out.pair != "slowdown") {
            note("VHS_FAKE_PAIR: " + out.pair + ": wait");
            out.pair = "wait";
        }
    }
    out.netcam = trim(netcam);
    if (!out.netcam.empty() && !find_by_name(out.saved, out.netcam)) {
        note("VHS_FAKE_NETCAM: " + out.netcam + " is not in VHS_FAKE_NET");
        out.netcam.clear();
    }
}

NetInfo scene_cam_info(const SceneCam &c)
{
    NetInfo i;
    i.id = c.id;
    i.name = c.name;
    i.fw = "0.1.0";
    i.sensor = "OV3660";
    i.boot_id = "scene";
    i.mode = c.state == "ap" ? "ap" : "wifi";
    i.ip = c.address;
    i.host = c.host + ".local";
    i.proto = 1;
    /* the firmware's k_ov3660_fps (vhs-netcam src/cam.c): what the sensor makes at each size */
    i.sizes = {{"QXGA", 2048, 1536, 11.1}, {"FHD", 1920, 1080, 17.4}, {"UXGA", 1600, 1200, 13.9}, {"SXGA", 1280, 1024, 14.7},
               {"HD", 1280, 720, 17.4},    {"XGA", 1024, 768, 27.8},  {"SVGA", 800, 600, 25.6},   {"VGA", 640, 480, 25.2},
               {"QVGA", 320, 240, 27.8}};
    i.def_size = "XGA";
    i.def_quality = 12;
    i.fps_cap = 20;
    i.audio = true;
    i.audio_rate = 16000;
    i.rssi = c.state == "ap" ? 0 : c.rssi;
    i.temp = c.temp;
    return i;
}

void scene_net_options(const SceneNetSpec &spec, NetCamsOptions &o)
{
    auto s = std::make_shared<SceneNetSpec>(spec);
    o.info = [s](const std::string &host, int, NetInfo &info, std::string &code) {
        const SceneCam *c = find_by_address(*s, host);
        if (!c || c->state == "off") return 0;
        if (c->state == "refused") {
            code = "unauthorized";
            return 401;
        }
        info = scene_cam_info(*c);
        return 200;
    };
    o.post = [s](const std::string &host, int, const std::string &) {
        const SceneCam *c = find_by_address(*s, host);
        return c && c->state != "off";
    };
    o.browse = [s](const MdnsBrowseOptions &) {
        MdnsBrowseResult r;
        for (const SceneCam &c : s->found) {
            MdnsService m;
            m.instance = c.name;
            m.host = c.host;
            m.port = 80;
            m.address = c.address;
            m.txt = {{"id", c.id}, {"name", c.name}, {"sensor", "OV3660"}, {"fw", "0.1.0"}, {"mode", c.state == "ap" ? "ap" : "wifi"}};
            r.services.push_back(m);
        }
        return r;
    };
    auto clock = std::make_shared<PairClock>();
    o.pair = [s, clock](const PairTarget &t, const std::string &token) {
        PairAnswer a;
        const std::int64_t since = clock->since_first(t.host);
        const std::string &how = s->pair;
        if (how == "noanswer") return a; /* NoReply */
        if (how == "refused") {
            a.kind = PairAnswer::Kind::LanOnly;
            a.status = 403;
            return a;
        }
        if (how == "slowdown") {
            a.kind = PairAnswer::Kind::SlowDown;
            a.status = 429;
            return a;
        }
        const SceneCam *c = find_by_address(*s, t.host);
        if (how == "paired" && since >= s->pair_ms && c) {
            a.kind = token.empty() ? PairAnswer::Kind::Token : PairAnswer::Kind::Info;
            a.status = 200;
            if (token.empty()) a.token = "scene-token-" + c->id; /* the scenes' stand-in: never a real token */
            a.id = c->id;
            a.name = c->name;
            a.have_info = true;
            a.info = scene_cam_info(*c);
            return a;
        }
        if (!token.empty()) { /* a typed token that is not taken */
            a.kind = PairAnswer::Kind::Unauthorized;
            a.status = 401;
            return a;
        }
        a.kind = PairAnswer::Kind::Closed; /* BOOT not held (yet) */
        a.status = 403;
        return a;
    };
    if (spec.pair == "notpressed") o.pair_window_ms = spec.pair_ms;
    if (spec.pair == "noanswer") o.pair_no_answer_ms = spec.pair_ms;
    o.find_every_ms = 3000;
}

void scene_net_seed(const SceneNetSpec &s, NetCamStore &store)
{
    store.set_read_only(true);
    for (const SceneCam &c : s.saved) {
        SavedNetCam n;
        n.id = c.id;
        n.name = c.name;
        n.host = c.host;
        n.address = c.address;
        if (c.state == "ap") n.ap_address = c.address;
        n.token = "scene-token-" + c.id;
        n.sensor = "OV3660";
        n.fw = "0.1.0";
        n.mode = c.state == "ap" ? "ap" : "wifi";
        n.added = 1765000000;
        store.put(n);
        wipe(n.token);
    }
}

std::string scene_net_key(const SceneNetSpec &s, const std::string &name)
{
    const SceneCam *c = find_by_name(s.saved, name);
    return c ? "net:" + c->id : std::string();
}

const SceneCam *scene_cam_of_key(const SceneNetSpec &s, const std::string &key)
{
    const std::string id = net_id_of_key(key);
    for (const SceneCam &c : s.saved)
        if (c.id == id) return &c;
    for (const SceneCam &c : s.found)
        if (c.id == id) return &c;
    return nullptr;
}

namespace {

class SceneNetFinder final : public CameraFinder {
public:
    SceneNetFinder(std::unique_ptr<CameraFinder> inner, CameraFinder *usb, const SceneNetSpec &spec, NetCams &net)
        : inner_(std::move(inner)), usb_(usb), spec_(spec), net_(net)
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
            const SceneCam *sc = scene_cam_of_key(spec_, pref);
            if (sc && sc->state == "off") return false; /* not reachable: nothing to open */
            CameraRef u;
            if (!usb_ || !usb_->find(u)) return false;
            SavedNetCam c;
            if (!net_.store().get(net_id_of_key(pref), c)) return false;
            out = u;
            out.id = CamIdentity();
            out.id.stable = pref;
            out.id.product = c.name;
            out.id.manufacturer = kNetMake;
            out.id.model = net_exif_model(c.sensor);
            out.name = pref;
            out.card = c.name.substr(0, 31);
            out.orientation = 2;
            out.fallback = false;
            out.wanted.clear();
            wipe(c.token);
            return true;
        }
        if (!inner_->find(out)) return false;
        return !is_net_path(out.path); /* a scene never opens a network path */
    }

    void prefer(const std::string &key) override
    {
        {
            std::lock_guard<std::mutex> lk(m_);
            pref_ = key;
        }
        inner_->prefer(key);
    }

    std::vector<CameraEntry> list() override { return inner_->list(); }

private:
    std::unique_ptr<CameraFinder> inner_;
    CameraFinder *usb_;
    SceneNetSpec spec_;
    NetCams &net_;
    std::mutex m_;
    std::string pref_;
};

} // namespace

std::unique_ptr<CameraFinder> make_scene_net_finder(std::unique_ptr<CameraFinder> inner, CameraFinder *usb, const SceneNetSpec &spec,
                                                    NetCams &net)
{
    return std::make_unique<SceneNetFinder>(std::move(inner), usb, spec, net);
}

} // namespace net
} // namespace vhs
