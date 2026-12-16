/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the saved network cameras (see net_store.hpp). Log lines name the file, an id and an error code, never a token.
 */
#include "net/net_store.hpp"

#include "scenes/atomic_file.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace vhs {
namespace net {

std::string net_exif_model(const std::string &sensor)
{
    return sensor.empty() ? std::string(kNetBoard) : std::string(kNetBoard) + " " + sensor;
}

int net_quality_value(NetQuality q)
{
    switch (q) {
    case NetQuality::High: return 10;
    case NetQuality::Normal: return 12;
    case NetQuality::Low: return 15;
    }
    return 12;
}

const char *net_quality_word(NetQuality q)
{
    switch (q) {
    case NetQuality::High: return "high";
    case NetQuality::Normal: return "normal";
    case NetQuality::Low: return "low";
    }
    return "normal";
}

bool parse_net_quality(const std::string &word, NetQuality &out)
{
    for (NetQuality q : {NetQuality::High, NetQuality::Normal, NetQuality::Low})
        if (word == net_quality_word(q)) {
            out = q;
            return true;
        }
    return false;
}

NetQuality net_quality_of(int jpeg_quality)
{
    /* lower is better: up to 11 High, 12-13 Normal, 14 and above Low */
    if (jpeg_quality <= 11) return NetQuality::High;
    if (jpeg_quality <= 13) return NetQuality::Normal;
    return NetQuality::Low;
}

int net_rate_cap(NetRate r)
{
    switch (r) {
    case NetRate::Fastest: return 20;
    case NetRate::Fps15: return 15;
    case NetRate::Fps10: return 10;
    case NetRate::Fps5: return 5;
    }
    return 20;
}

int net_rate_file_value(NetRate r)
{
    return r == NetRate::Fastest ? 0 : net_rate_cap(r);
}

bool parse_net_rate(int fps_cap, NetRate &out)
{
    switch (fps_cap) {
    case 0:
    case 20: out = NetRate::Fastest; return true;
    case 15: out = NetRate::Fps15; return true;
    case 10: out = NetRate::Fps10; return true;
    case 5: out = NetRate::Fps5; return true;
    default: return false;
    }
}

NetRate net_rate_of(int fps_cap)
{
    if (fps_cap <= 0 || fps_cap >= 18) return NetRate::Fastest;
    if (fps_cap >= 13) return NetRate::Fps15;
    if (fps_cap >= 8) return NetRate::Fps10;
    return NetRate::Fps5;
}

bool SavedNetCam::operator==(const SavedNetCam &o) const
{
    return id == o.id && name == o.name && host == o.host && address == o.address && port == o.port &&
           ap_address == o.ap_address && token == o.token && model == o.model && sensor == o.sensor && fw == o.fw &&
           mode == o.mode && added == o.added && have_quality == o.have_quality &&
           (!have_quality || quality == o.quality) && have_rate == o.have_rate && (!have_rate || rate == o.rate);
}

std::string net_id_of_key(const std::string &key)
{
    if (key.compare(0, 4, "net:") != 0) return std::string();
    const std::string id = key.substr(4);
    return valid_net_id(id) ? id : std::string();
}

bool valid_net_id(const std::string &id)
{
    if (id.empty() || id.size() > 32) return false;
    for (unsigned char c : id)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-'))
            return false;
    return true;
}

namespace {

std::string trim(const std::string &s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

/* well-formed UTF-8 without control characters */
bool good_text(const std::string &s)
{
    std::size_t i = 0;
    const std::size_t n = s.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x20 || c == 0x7f) return false;
        int more = 0;
        if (c < 0x80) more = 0;
        else if (c >= 0xc2 && c <= 0xdf) more = 1;
        else if (c >= 0xe0 && c <= 0xef) more = 2;
        else if (c >= 0xf0 && c <= 0xf4) more = 3;
        else return false;
        if (i + static_cast<std::size_t>(more) >= n) return false;
        for (int k = 1; k <= more; ++k)
            if ((static_cast<unsigned char>(s[i + static_cast<std::size_t>(k)]) & 0xc0) != 0x80) return false;
        /* C1 controls (U+0080..U+009F) */
        if (more == 1 && c == 0xc2 && static_cast<unsigned char>(s[i + 1]) < 0xa0) return false;
        i += static_cast<std::size_t>(more) + 1;
    }
    return true;
}

bool host_char(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '.';
}

const json::Value *member(const json::Value &o, const char *k)
{
    return o.is_obj() ? o.get(k) : nullptr;
}

std::string str_field(const json::Value &o, const char *k, std::size_t max = 256)
{
    const json::Value *v = member(o, k);
    if (!v || v->type != json::Value::Str || v->s.size() > max) return std::string();
    return v->s;
}

bool int_field(const json::Value &o, const char *k, long long lo, long long hi, long long &out)
{
    const json::Value *v = member(o, k);
    if (!v || v->type != json::Value::Num || !std::isfinite(v->n)) return false;
    const double r = std::floor(v->n + 0.5);
    if (r < static_cast<double>(lo) || r > static_cast<double>(hi)) return false;
    out = static_cast<long long>(r);
    return true;
}

bool valid_host(const std::string &h)
{
    if (h.empty() || h.size() > 253 || h.front() == '.' || h.front() == '-' || h.back() == '-') return false;
    return std::all_of(h.begin(), h.end(), host_char);
}

/* 0.9.0 (the board test: "192.168.68" started a pairing): a typed host is a whole IPv4 address (four numbers 0-255) or a host
 * name (labels of 1-63 letters, digits and hyphens, no hyphen at either end, no empty label); a name of numbers and dots alone
 * is an address, so "192.168.68" and "192.168.1.256" are not names */
bool typed_host(const std::string &h)
{
    if (!valid_host(h)) return false;
    std::vector<std::string> labels;
    std::size_t from = 0;
    for (;;) {
        const std::size_t dot = h.find('.', from);
        labels.push_back(h.substr(from, dot == std::string::npos ? std::string::npos : dot - from));
        if (dot == std::string::npos) break;
        from = dot + 1;
    }
    auto digits = [](const std::string &l) { return !l.empty() && std::all_of(l.begin(), l.end(), [](char c) { return c >= '0' && c <= '9'; }); };
    if (std::all_of(labels.begin(), labels.end(), digits)) {
        if (labels.size() != 4) return false;
        for (const std::string &l : labels)
            if (l.size() > 3 || std::atoi(l.c_str()) > 255) return false;
        return true;
    }
    for (const std::string &l : labels)
        if (l.empty() || l.size() > 63 || l.front() == '-' || l.back() == '-') return false;
    return !digits(labels.back()); /* "10.0.0.x1" is a name; "cam.5" is half an address */
}

/* an entry as read; false when it cannot be used (no address at all) */
bool parse_cam(const std::string &id, const json::Value &e, SavedNetCam &c)
{
    if (!valid_net_id(id) || !e.is_obj()) return false;
    c = SavedNetCam();
    c.id = id;
    c.address = str_field(e, "address");
    if (!c.address.empty() && !valid_host(c.address)) c.address.clear();
    c.host = str_field(e, "host");
    if (!c.host.empty() && !valid_host(c.host)) c.host.clear();
    c.ap_address = str_field(e, "ap_address");
    if (!c.ap_address.empty() && !valid_host(c.ap_address)) c.ap_address.clear();
    if (c.address.empty() && c.ap_address.empty() && c.host.empty()) return false;
    long long n = 0;
    if (int_field(e, "port", 1, 65535, n)) c.port = static_cast<int>(n);
    std::string name;
    if (clean_net_name(str_field(e, "name", 256), name)) c.name = name;
    else c.name = "Network camera " + id.substr(id.size() > 4 ? id.size() - 4 : 0);
    std::string tok;
    if (clean_net_token(str_field(e, "token", 128), tok)) c.token = tok;
    const std::string model = str_field(e, "model", 64);
    if (!model.empty() && good_text(model)) c.model = model;
    c.sensor = str_field(e, "sensor", 32);
    if (!good_text(c.sensor)) c.sensor.clear();
    c.fw = str_field(e, "fw", 32);
    if (!good_text(c.fw)) c.fw.clear();
    c.mode = str_field(e, "mode", 8);
    if (c.mode != "wifi" && c.mode != "ap") c.mode.clear();
    if (int_field(e, "added", 0, 4102444800LL, n)) c.added = n;
    NetQuality q;
    if (parse_net_quality(str_field(e, "quality", 16), q)) {
        c.have_quality = true;
        c.quality = q;
    }
    NetRate r;
    if (int_field(e, "frame_rate", 0, 60, n) && parse_net_rate(static_cast<int>(n), r)) {
        c.have_rate = true;
        c.rate = r;
    }
    return true;
}

void set_or_erase(json::Value &e, const char *k, const std::string &v)
{
    if (v.empty()) e.erase(k);
    else e.set(k, json::Value::string(v));
}

void write_cam(json::Value &e, const SavedNetCam &c)
{
    if (!e.is_obj()) e = json::Value::object();
    e.set("name", json::Value::string(c.name));
    set_or_erase(e, "host", c.host);
    set_or_erase(e, "address", c.address);
    e.set("port", json::Value::number(c.port));
    set_or_erase(e, "ap_address", c.ap_address);
    set_or_erase(e, "token", c.token);
    set_or_erase(e, "model", c.model);
    set_or_erase(e, "sensor", c.sensor);
    set_or_erase(e, "fw", c.fw);
    set_or_erase(e, "mode", c.mode);
    if (c.added > 0) e.set("added", json::Value::number(static_cast<double>(c.added)));
    else e.erase("added");
    if (c.have_quality) e.set("quality", json::Value::string(net_quality_word(c.quality)));
    else e.erase("quality");
    if (c.have_rate) e.set("frame_rate", json::Value::number(net_rate_file_value(c.rate)));
    else e.erase("frame_rate");
}

} // namespace

bool clean_net_name(const std::string &text, std::string &out)
{
    const std::string t = trim(text);
    if (t.empty() || t.size() > static_cast<std::size_t>(kNetNameMax) || !good_text(t)) return false;
    out = t;
    return true;
}

bool parse_net_address(const std::string &text, std::string &host, int &port)
{
    std::string t = trim(text);
    for (const char *scheme : {"http://", "HTTP://"})
        if (t.compare(0, std::char_traits<char>::length(scheme), scheme) == 0) t = t.substr(std::char_traits<char>::length(scheme));
    if (!t.empty() && t.back() == '/') t.pop_back();
    if (t.empty() || t.find('/') != std::string::npos) return false;
    int p = 80;
    const std::size_t colon = t.find(':');
    if (colon != std::string::npos) {
        const std::string ps = t.substr(colon + 1);
        if (ps.empty() || ps.size() > 5 || !std::all_of(ps.begin(), ps.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return false;
        p = std::atoi(ps.c_str());
        if (p < 1 || p > 65535) return false;
        t = t.substr(0, colon);
    }
    if (!typed_host(t)) return false;
    host = t;
    port = p;
    return true;
}

bool clean_net_token(const std::string &text, std::string &out)
{
    const std::string t = trim(text);
    if (t.empty() || t.size() > 64) return false;
    for (unsigned char c : t)
        if (c <= 0x20 || c >= 0x7f) return false;
    out = t;
    return true;
}

std::string net_cameras_path(const std::string &settings_file)
{
    if (const char *p = std::getenv("VHS_NET_CAMERAS"))
        if (p[0]) return p;
    return dir_name(settings_file) + "/network-cameras.json";
}

NetCamStore::NetCamStore(FileOps &ops) : ops_(ops), raw_(json::Value::object()) {}

void NetCamStore::load(const std::string &path)
{
    std::lock_guard<std::mutex> lk(m_);
    path_ = path;
    raw_ = json::Value::object();
    cams_.clear();
    existed_ = false;
    dropped_ = 0;
    std::string text;
    if (read_small_file(ops_, path, text, 1u << 18) != 0) return;
    json::Value v;
    const bool ok = json::parse(text, v) && v.is_obj();
    for (char &ch : text) ch = 0; /* the tokens' copy */
    if (!ok) {
        std::fprintf(stderr, "[vhs] network cameras: %s is damaged: no cameras (the next save replaces it)\n", path.c_str());
        return;
    }
    existed_ = true;
    raw_ = v;
    json::Value *cams = raw_.get("cameras");
    if (!cams || !cams->is_obj()) {
        raw_.set("cameras", json::Value::object());
        return;
    }
    for (const auto &kv : cams->obj) {
        SavedNetCam c;
        if (static_cast<int>(cams_.size()) < kMaxNetCameras && parse_cam(kv.first, kv.second, c)) {
            cams_.push_back(c);
        } else {
            ++dropped_;
            std::fprintf(stderr, "[vhs] network cameras: an entry left out (%s)\n",
                         valid_net_id(kv.first) ? kv.first.c_str() : "a bad id");
        }
    }
}

void NetCamStore::set_read_only(bool on)
{
    std::lock_guard<std::mutex> lk(m_);
    read_only_ = on;
}

std::vector<SavedNetCam> NetCamStore::list() const
{
    std::lock_guard<std::mutex> lk(m_);
    return cams_;
}

bool NetCamStore::get(const std::string &id, SavedNetCam &out) const
{
    std::lock_guard<std::mutex> lk(m_);
    for (const SavedNetCam &c : cams_)
        if (c.id == id) {
            out = c;
            return true;
        }
    return false;
}

bool NetCamStore::has(const std::string &id) const
{
    SavedNetCam c;
    return get(id, c);
}

std::size_t NetCamStore::size() const
{
    std::lock_guard<std::mutex> lk(m_);
    return cams_.size();
}

int NetCamStore::put(const SavedNetCam &in)
{
    if (!valid_net_id(in.id) || (in.address.empty() && in.ap_address.empty() && in.host.empty())) return -EINVAL;
    SavedNetCam c = in;
    std::string name;
    if (!clean_net_name(c.name, name)) name = "Network camera " + c.id.substr(c.id.size() > 4 ? c.id.size() - 4 : 0);
    c.name = name;
    std::lock_guard<std::mutex> lk(m_);
    auto it = std::find_if(cams_.begin(), cams_.end(), [&](const SavedNetCam &x) { return x.id == c.id; });
    if (it != cams_.end()) {
        if (*it == c) return 1;
        *it = c;
    } else {
        if (static_cast<int>(cams_.size()) >= kMaxNetCameras) return -ENOSPC;
        cams_.push_back(c);
    }
    json::Value *cams = raw_.get("cameras");
    if (!cams || !cams->is_obj()) cams = &raw_.set("cameras", json::Value::object());
    json::Value *e = cams->get(c.id);
    if (!e) e = &cams->set(c.id, json::Value::object());
    write_cam(*e, c);
    return save_locked();
}

int NetCamStore::remove(const std::string &id)
{
    std::lock_guard<std::mutex> lk(m_);
    auto it = std::find_if(cams_.begin(), cams_.end(), [&](const SavedNetCam &x) { return x.id == id; });
    json::Value *cams = raw_.get("cameras");
    const bool in_raw = cams && cams->is_obj() && cams->get(id);
    if (it == cams_.end() && !in_raw) return 1;
    if (it != cams_.end()) {
        for (char &ch : it->token) ch = 0;
        cams_.erase(it);
    }
    if (in_raw) {
        if (json::Value *e = cams->get(id))
            if (json::Value *t = e->get("token"))
                for (char &ch : t->s) ch = 0;
        cams->erase(id);
    }
    return save_locked();
}

int NetCamStore::save_locked()
{
    if (read_only_ || path_.empty()) return 0;
    /* "version" first in a new file; an existing one keeps its key order */
    if (!raw_.get("version")) {
        json::Value top = json::Value::object();
        top.set("version", json::Value::number(1));
        for (auto &kv : raw_.obj) top.set(kv.first, kv.second);
        raw_ = top;
    } else {
        raw_.set("version", json::Value::number(1));
    }
    if (!raw_.get("cameras")) raw_.set("cameras", json::Value::object());
    std::string body = json::write(raw_);
    int r = make_dirs(ops_, dir_name(path_));
    if (r == 0) r = atomic_write_file(ops_, path_, body, kNetFileMode);
    for (char &ch : body) ch = 0;
    if (r < 0) {
        std::fprintf(stderr, "[vhs] network cameras: could not write %s (%d)\n", path_.c_str(), r);
        return r;
    }
    ++writes_;
    return 0;
}

int NetCamStore::writes() const
{
    std::lock_guard<std::mutex> lk(m_);
    return writes_;
}

bool NetCamStore::existed() const
{
    std::lock_guard<std::mutex> lk(m_);
    return existed_;
}

int NetCamStore::dropped() const
{
    std::lock_guard<std::mutex> lk(m_);
    return dropped_;
}

std::string NetCamStore::path() const
{
    std::lock_guard<std::mutex> lk(m_);
    return path_;
}

} // namespace net
} // namespace vhs
