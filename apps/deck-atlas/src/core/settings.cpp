/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: settings and files (see settings.hpp).
 */
#include "settings.hpp"

#include "ble_types.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>

namespace atlas {

namespace {

std::string trim(const std::string &s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

bool parse_double(const std::string &s, double &out)
{
    if (s.empty()) return false;
    char *end = nullptr;
    errno = 0;
    const double v = std::strtod(s.c_str(), &end);
    if (errno != 0 || end == s.c_str() || *end != '\0' || !std::isfinite(v)) return false;
    out = v;
    return true;
}

bool parse_int(const std::string &s, int &out)
{
    if (s.empty()) return false;
    char *end = nullptr;
    errno = 0;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (errno != 0 || end == s.c_str() || *end != '\0' || v < -1000000 || v > 1000000) return false;
    out = static_cast<int>(v);
    return true;
}

std::vector<std::string> split(const std::string &s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) {
            out.push_back(trim(cur));
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.push_back(trim(cur));
    return out;
}

/* "YYYYMMDD": eight digits */
bool valid_sent_date(const std::string &d)
{
    if (d.size() != 8) return false;
    for (char c : d)
        if (c < '0' || c > '9') return false;
    return true;
}

bool parse_hex64(const std::string &s, std::uint64_t &out)
{
    if (s.empty() || s.size() > 16) return false;
    std::uint64_t v = 0;
    for (char c : s) {
        int d = -1;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        if (d < 0) return false;
        v = (v << 4) | static_cast<std::uint64_t>(d);
    }
    out = v;
    return true;
}

std::string scale_name(float s)
{
    if (s <= 0.0f) return "auto";
    if (s < 1.25f) return "1x";
    if (s < 1.75f) return "1.5x";
    return "2x";
}

} // namespace

float snap_scale(float s)
{
    if (!(s > 0.0f)) return 0.0f;
    if (s < 1.25f) return 1.0f;
    if (s < 1.75f) return 1.5f;
    return 2.0f;
}

bool valid_cache_mb(int mb) { return mb == 0 || mb == 128 || mb == 256 || mb == 512 || mb == 1024; }

bool valid_id(const std::string &id)
{
    if (id.empty() || id.size() > 63) return false;
    for (char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

std::string serialize_settings(const Settings &s)
{
    std::string out = "v=1\n";
    out += std::string("units=") + (s.units == Units::Mi ? "mi" : "km") + "\n";
    out += "scale=" + scale_name(s.scale) + "\n";
    out += "cache=" + (s.cache_mb == 0 ? std::string("auto") : std::to_string(s.cache_mb)) + "\n";
    out += std::string("offline=") + (s.offline ? "on" : "off") + "\n";
    if (!s.source.empty() && valid_id(s.source)) out += "source=" + s.source + "\n";
    if (s.view.set) {
        char buf[96];
        std::snprintf(buf, sizeof buf, "view=%.6f,%.6f,%d\n", s.view.lat, s.view.lon, s.view.zoom);
        out += buf;
    }
    /* only what differs from the defaults: a file of a user who never touched the GPS stays what 0.1.0 wrote */
    if (s.gps) out += "gps=auto\n";
    if (!s.gps_port.empty() && valid_gps_port(s.gps_port)) out += "gps_port=" + s.gps_port + "\n";
    if (s.gps_baud != 0 && valid_gps_baud(s.gps_baud)) out += "gps_speed=" + std::to_string(s.gps_baud) + "\n";
    if (s.gps_source != GpsSourceMode::Auto) out += std::string("gps_source=") + gps_source_key(s.gps_source) + "\n";
    if (!s.gps_ble.empty() && ble::valid_address(s.gps_ble)) {
        out += "gps_ble=" + s.gps_ble + "\n";
        if (valid_ble_name(s.gps_ble_name)) out += "gps_ble_name=" + s.gps_ble_name + "\n";
    }
    if (s.ble_hint) out += "ble_hint=1\n";
    auto id_list = [&out](const char *key, const std::vector<std::string> &ids) {
        std::string v;
        for (const std::string &id : ids)
            if (valid_id(id)) v += (v.empty() ? "" : ",") + id;
        if (!v.empty()) out += std::string(key) + "=" + v + "\n";
    };
    id_list("tracks_on", s.tracks_on);
    id_list("tracks_off", s.tracks_off);
    id_list("routes_on", s.routes_on);
    {
        std::string v;
        for (const RouteSent &r : s.routes_sent) {
            if (!valid_id(r.id) || !valid_sent_date(r.date)) continue;
            char hex[24];
            std::snprintf(hex, sizeof hex, "%llx", static_cast<unsigned long long>(r.shape));
            v += (v.empty() ? "" : ",") + r.id + ":" + r.date + ":" + hex;
        }
        if (!v.empty()) out += "routes_sent=" + v + "\n";
    }
    {   /* 0.8.0: their ids on the BLE GPS, on a line of their own (0.7.0 ignores it: see settings.hpp) */
        std::string v;
        for (const RouteSent &r : s.routes_sent) {
            if (!valid_id(r.id) || !valid_sent_date(r.date) || r.gps_id == 0) continue;
            char hex[12];
            std::snprintf(hex, sizeof hex, "%x", static_cast<unsigned>(r.gps_id));
            v += (v.empty() ? "" : ",") + r.id + ":" + hex;
        }
        if (!v.empty()) out += "routes_sent_gps=" + v + "\n";
    }
    if (!s.terms.empty()) {
        out += "terms=";
        for (std::size_t i = 0; i < s.terms.size(); ++i) out += (i ? "," : "") + s.terms[i];
        out += "\n";
    }
    return out;
}

Settings parse_settings(const std::string &text)
{
    Settings s;
    std::vector<std::pair<std::string, std::uint32_t>> gps_ids;   /* routes_sent_gps: applied after every line is read (any key order) */
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
        if (key == "units") {
            s.units = value == "mi" ? Units::Mi : Units::Km;
        } else if (key == "scale") {
            if (value == "1x" || value == "1") s.scale = 1.0f;
            else if (value == "1.5x" || value == "1.5") s.scale = 1.5f;
            else if (value == "2x" || value == "2") s.scale = 2.0f;
            else s.scale = 0.0f;
        } else if (key == "cache") {
            int mb = 0;
            s.cache_mb = (value != "auto" && parse_int(value, mb) && valid_cache_mb(mb)) ? mb : 0;
        } else if (key == "offline") {
            s.offline = value == "on";
        } else if (key == "source") {
            s.source = valid_id(value) ? value : std::string();
        } else if (key == "view") {
            const std::vector<std::string> p = split(value, ',');
            double lat = 0, lon = 0;
            int z = 0;
            if (p.size() == 3 && parse_double(p[0], lat) && parse_double(p[1], lon) && parse_int(p[2], z) &&
                lat >= -85.06 && lat <= 85.06 && lon >= -180.0 && lon <= 180.0 && z >= 0 && z <= 24) {
                s.view.set = true;
                s.view.lat = lat;
                s.view.lon = lon;
                s.view.zoom = z;
            }
        } else if (key == "gps") {
            s.gps = value == "auto" || value == "on";
        } else if (key == "gps_port") {
            s.gps_port = valid_gps_port(value) ? value : std::string();
        } else if (key == "gps_speed") {
            int b = 0;
            s.gps_baud = (value != "auto" && parse_int(value, b) && valid_gps_baud(b)) ? b : 0;
        } else if (key == "gps_source") {
            s.gps_source = value == "usb" ? GpsSourceMode::Usb : value == "ble" ? GpsSourceMode::Ble : GpsSourceMode::Auto;
        } else if (key == "gps_ble") {
            s.gps_ble = ble::valid_address(value) ? value : std::string();
        } else if (key == "gps_ble_name") {
            s.gps_ble_name = valid_ble_name(value) ? value : std::string();
        } else if (key == "ble_hint") {
            s.ble_hint = value == "1";
        } else if (key == "tracks_on" || key == "tracks_off") {
            std::vector<std::string> &dst = key == "tracks_on" ? s.tracks_on : s.tracks_off;
            dst.clear();
            for (const std::string &id : split(value, ','))
                if (valid_id(id) && dst.size() < kTrackChoicesMax && !std::binary_search(dst.begin(), dst.end(), id)) dst.insert(std::upper_bound(dst.begin(), dst.end(), id), id);
        } else if (key == "routes_on") {
            s.routes_on.clear();
            for (const std::string &id : split(value, ','))
                if (valid_id(id) && s.routes_on.size() < kRouteChoicesMax && !std::binary_search(s.routes_on.begin(), s.routes_on.end(), id))
                    s.routes_on.insert(std::upper_bound(s.routes_on.begin(), s.routes_on.end(), id), id);
        } else if (key == "routes_sent") {
            s.routes_sent.clear();
            for (const std::string &item : split(value, ',')) {
                const std::vector<std::string> p = split(item, ':');
                std::uint64_t shape = 0;
                if (p.size() == 3 && valid_id(p[0]) && valid_sent_date(p[1]) && parse_hex64(p[2], shape) && s.routes_sent.size() < kRouteChoicesMax)
                    note_route_sent(s, p[0], p[1], shape);
            }
        } else if (key == "routes_sent_gps") {
            gps_ids.clear();
            for (const std::string &item : split(value, ',')) {
                const std::vector<std::string> p = split(item, ':');
                std::uint64_t gid = 0;
                if (p.size() == 2 && valid_id(p[0]) && p[1].size() <= 8 && parse_hex64(p[1], gid) && gid != 0 && gps_ids.size() < kRouteChoicesMax)
                    gps_ids.emplace_back(p[0], static_cast<std::uint32_t>(gid));
            }
        } else if (key == "terms") {
            s.terms.clear();
            for (const std::string &id : split(value, ','))
                if (valid_id(id)) accept_terms(s, id);
        }
    }
    {   /* the lists are disjoint: a file that says both keeps the hide */
        std::vector<std::string> on;
        for (const std::string &id : s.tracks_on)
            if (!std::binary_search(s.tracks_off.begin(), s.tracks_off.end(), id)) on.push_back(id);
        s.tracks_on.swap(on);
    }
    for (const auto &g : gps_ids) {   /* only for a route with a send record: an id without one is dropped */
        const auto at = std::lower_bound(s.routes_sent.begin(), s.routes_sent.end(), g.first, [](const RouteSent &r, const std::string &k) { return r.id < k; });
        if (at != s.routes_sent.end() && at->id == g.first) at->gps_id = g.second;
    }
    return s;
}

bool track_shown(const Settings &s, const std::string &id, const std::string &newest_id)
{
    if (std::binary_search(s.tracks_on.begin(), s.tracks_on.end(), id)) return true;
    if (std::binary_search(s.tracks_off.begin(), s.tracks_off.end(), id)) return false;
    return !newest_id.empty() && id == newest_id;
}

void set_track_shown(Settings &s, const std::string &id, bool shown)
{
    if (!valid_id(id)) return;
    std::vector<std::string> &add = shown ? s.tracks_on : s.tracks_off;
    std::vector<std::string> &del = shown ? s.tracks_off : s.tracks_on;
    const auto d = std::lower_bound(del.begin(), del.end(), id);
    if (d != del.end() && *d == id) del.erase(d);
    if (!std::binary_search(add.begin(), add.end(), id) && add.size() < kTrackChoicesMax) add.insert(std::upper_bound(add.begin(), add.end(), id), id);
}

bool prune_track_choices(Settings &s, const std::vector<std::string> &ids)
{
    bool dropped = false;
    for (std::vector<std::string> *v : {&s.tracks_on, &s.tracks_off}) {
        for (std::size_t i = 0; i < v->size();) {
            if (std::find(ids.begin(), ids.end(), (*v)[i]) == ids.end()) {
                v->erase(v->begin() + static_cast<std::ptrdiff_t>(i));
                dropped = true;
            } else {
                ++i;
            }
        }
    }
    return dropped;
}

bool route_shown(const Settings &s, const std::string &id) { return std::binary_search(s.routes_on.begin(), s.routes_on.end(), id); }

void set_route_shown(Settings &s, const std::string &id, bool shown)
{
    if (!valid_id(id)) return;
    const auto at = std::lower_bound(s.routes_on.begin(), s.routes_on.end(), id);
    const bool there = at != s.routes_on.end() && *at == id;
    if (shown && !there && s.routes_on.size() < kRouteChoicesMax) s.routes_on.insert(at, id);
    if (!shown && there) s.routes_on.erase(at);
}

const RouteSent *route_sent(const Settings &s, const std::string &id)
{
    const auto at = std::lower_bound(s.routes_sent.begin(), s.routes_sent.end(), id, [](const RouteSent &r, const std::string &k) { return r.id < k; });
    return at != s.routes_sent.end() && at->id == id ? &*at : nullptr;
}

void note_route_sent(Settings &s, const std::string &id, const std::string &date, std::uint64_t shape, std::uint32_t gps_id)
{
    if (!valid_id(id) || !valid_sent_date(date)) return;
    const auto at = std::lower_bound(s.routes_sent.begin(), s.routes_sent.end(), id, [](const RouteSent &r, const std::string &k) { return r.id < k; });
    if (at != s.routes_sent.end() && at->id == id) {
        at->date = date;
        at->shape = shape;
        at->gps_id = gps_id;   /* this send's copy (0: not known); the earlier copy's id no longer names the last send */
        return;
    }
    if (s.routes_sent.size() >= kRouteChoicesMax) return;
    s.routes_sent.insert(at, RouteSent{id, date, shape, gps_id});
}

std::uint32_t sent_route_gps_id(const Settings &s, const std::string &id)
{
    const RouteSent *r = route_sent(s, id);
    return r ? r->gps_id : 0;
}

bool prune_route_choices(Settings &s, const std::vector<std::string> &ids)
{
    bool dropped = false;
    for (std::size_t i = 0; i < s.routes_on.size();) {
        if (std::find(ids.begin(), ids.end(), s.routes_on[i]) == ids.end()) {
            s.routes_on.erase(s.routes_on.begin() + static_cast<std::ptrdiff_t>(i));
            dropped = true;
        } else {
            ++i;
        }
    }
    for (std::size_t i = 0; i < s.routes_sent.size();) {
        if (std::find(ids.begin(), ids.end(), s.routes_sent[i].id) == ids.end()) {
            s.routes_sent.erase(s.routes_sent.begin() + static_cast<std::ptrdiff_t>(i));
            dropped = true;
        } else {
            ++i;
        }
    }
    return dropped;
}

Units next_units(Units u) { return u == Units::Km ? Units::Mi : Units::Km; }

float next_scale(float s)
{
    const float v = snap_scale(s);
    if (v == 0.0f) return 1.0f;
    if (v == 1.0f) return 1.5f;
    if (v == 1.5f) return 2.0f;
    return 0.0f;
}

int next_cache_mb(int mb)
{
    switch (mb) {
    case 0: return 128;
    case 128: return 256;
    case 256: return 512;
    case 512: return 1024;
    default: return 0;
    }
}

bool valid_gps_port(const std::string &path)
{
    static const std::string kPrefix = "/dev/tty";
    if (path.size() <= kPrefix.size() || path.size() > kPrefix.size() + 24 || path.compare(0, kPrefix.size(), kPrefix) != 0)
        return false;
    for (std::size_t i = kPrefix.size(); i < path.size(); ++i) {
        const char c = path[i];
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
        if (!ok) return false;
    }
    return path.find("..") == std::string::npos;
}

bool valid_gps_baud(int baud) { return baud == 0 || baud == 4800 || baud == 9600 || baud == 38400 || baud == 115200; }

int next_gps_baud(int baud)
{
    switch (baud) {
    case 0: return 9600;
    case 9600: return 4800;
    case 4800: return 38400;
    case 38400: return 115200;
    default: return 0;
    }
}

std::string next_gps_port(const std::string &current, const std::vector<std::string> &present)
{
    if (current.empty()) return present.empty() ? std::string() : present.front();
    for (std::size_t i = 0; i < present.size(); ++i)
        if (present[i] == current) return i + 1 < present.size() ? present[i + 1] : std::string();
    return std::string();
}

bool valid_ble_name(const std::string &name)
{
    if (name.empty() || name.size() > 48) return false;
    for (unsigned char ch : name)
        if (ch < 0x20 || ch == 0x7F) return false;
    /* well formed UTF-8: no stray continuation byte, no cut sequence */
    std::size_t i = 0;
    while (i < name.size()) {
        const unsigned char ch = static_cast<unsigned char>(name[i]);
        const std::size_t n = ch < 0x80 ? 1 : (ch >> 5) == 6 ? 2 : (ch >> 4) == 14 ? 3 : (ch >> 3) == 30 ? 4 : 0;
        if (n == 0 || i + n > name.size()) return false;
        for (std::size_t k = 1; k < n; ++k)
            if ((static_cast<unsigned char>(name[i + k]) & 0xC0) != 0x80) return false;
        i += n;
    }
    return true;
}

GpsSourceMode next_gps_source(GpsSourceMode m)
{
    return m == GpsSourceMode::Auto ? GpsSourceMode::Usb : m == GpsSourceMode::Usb ? GpsSourceMode::Ble : GpsSourceMode::Auto;
}

const char *gps_source_key(GpsSourceMode m) { return m == GpsSourceMode::Usb ? "usb" : m == GpsSourceMode::Ble ? "ble" : "auto"; }

bool terms_accepted(const Settings &s, const std::string &id)
{
    return std::binary_search(s.terms.begin(), s.terms.end(), id);
}

void accept_terms(Settings &s, const std::string &id)
{
    if (!valid_id(id) || terms_accepted(s, id)) return;
    s.terms.insert(std::upper_bound(s.terms.begin(), s.terms.end(), id), id);
}

std::string config_dir()
{
    if (const char *d = std::getenv("DECKATLAS_CONFIG_DIR"); d && *d) return d;
    if (const char *x = std::getenv("XDG_CONFIG_HOME"); x && *x) return std::string(x) + "/deck-atlas";
    if (const char *h = std::getenv("HOME"); h && *h) return std::string(h) + "/.config/deck-atlas";
    return std::string();
}

bool make_dirs(const std::string &path)
{
    if (path.empty()) return false;
    std::size_t pos = 0;
    while (pos <= path.size()) {
        std::size_t next = path.find('/', pos);
        if (next == std::string::npos) next = path.size();
        const std::string cur = path.substr(0, next);
        if (!cur.empty() && ::mkdir(cur.c_str(), 0700) != 0 && errno != EEXIST) return false;
        pos = next + 1;
    }
    struct stat st;
    return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool read_small_file(const std::string &path, std::string &out, std::size_t max_bytes)
{
    out.clear();
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char buf[4096];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof buf);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            out.clear();
            return false;
        }
        if (n == 0) break;
        out.append(buf, static_cast<std::size_t>(n));
        if (out.size() > max_bytes) {
            ::close(fd);
            out.clear();
            return false;
        }
    }
    ::close(fd);
    return true;
}

bool write_file_atomic(const std::string &path, const std::string &data)
{
    const std::string tmp = path + ".tmp";
    const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    std::size_t done = 0;
    while (done < data.size()) {
        const ssize_t n = ::write(fd, data.data() + done, data.size() - done);
        if (n < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            ::unlink(tmp.c_str());
            return false;
        }
        done += static_cast<std::size_t>(n);
    }
    const bool synced = ::fsync(fd) == 0;
    const bool closed = ::close(fd) == 0;
    if (!synced || !closed || ::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    const std::size_t slash = path.find_last_of('/');
    const std::string dir = slash == std::string::npos ? "." : (slash == 0 ? "/" : path.substr(0, slash));
    const int dfd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        (void)::fsync(dfd);
        ::close(dfd);
    }
    return true;
}

} // namespace atlas
