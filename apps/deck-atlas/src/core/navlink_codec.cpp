/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A) and Routes (0.7.0, P5a phase A): the NavLink codec. A port, for this app, of
 * tools/navlink/navlink.py and lib/navlink/navlink.cpp of the T114 firmware repository (MIT, OSRdesign). See navlink_codec.hpp.
 */
#include "navlink_codec.hpp"

#include <array>
#include <cstring>

namespace atlas {
namespace navlink {

const char *status_name(std::uint8_t s)
{
    static const char *const names[] = {"ok", "unknown type", "malformed", "bad parameter", "not found", "exists", "full", "busy",
                                        "not permitted", "bad state", "crc mismatch", "internal error"};
    return s < sizeof names / sizeof names[0] ? names[s] : "unknown status";
}

/* ------------------------------------------------------------------------------------------------ frames */

std::uint16_t crc16(const std::uint8_t *d, std::size_t n, std::uint16_t crc)
{
    for (std::size_t i = 0; i < n; ++i) {
        crc = static_cast<std::uint16_t>(crc ^ (static_cast<std::uint16_t>(d[i]) << 8));
        for (int k = 0; k < 8; ++k) crc = (crc & 0x8000) ? static_cast<std::uint16_t>((crc << 1) ^ 0x1021) : static_cast<std::uint16_t>(crc << 1);
    }
    return crc;
}

Bytes cobs_encode(const std::uint8_t *d, std::size_t n)
{
    Bytes out, block;
    out.reserve(n + n / 254 + 2);
    unsigned code = 1;
    for (std::size_t i = 0; i < n; ++i) {
        if (d[i] == 0) {
            out.push_back(static_cast<std::uint8_t>(code));
            out.insert(out.end(), block.begin(), block.end());
            block.clear();
            code = 1;
        } else {
            block.push_back(d[i]);
            ++code;
            if (code == 0xFF) {
                out.push_back(static_cast<std::uint8_t>(code));
                out.insert(out.end(), block.begin(), block.end());
                block.clear();
                code = 1;
            }
        }
    }
    out.push_back(static_cast<std::uint8_t>(code));
    out.insert(out.end(), block.begin(), block.end());
    return out;
}

bool cobs_decode(const std::uint8_t *d, std::size_t n, Bytes &out)
{
    out.clear();
    std::size_t i = 0;
    while (i < n) {
        const std::size_t code = d[i];
        if (code == 0 || i + code > n) return false;
        out.insert(out.end(), d + i + 1, d + i + code);
        i += code;
        if (code != 0xFF && i < n) out.push_back(0);
    }
    return true;
}

std::uint32_t crc32(const std::uint8_t *d, std::size_t n, std::uint32_t crc)
{
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = ~crc;
    for (std::size_t i = 0; i < n; ++i) c = table[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}

Bytes encode_frame(std::uint8_t type, std::uint8_t seq, const Bytes &payload)
{
    if (payload.size() > kMaxPayload) return Bytes();
    Bytes body;
    body.reserve(payload.size() + 4);
    body.push_back(type);
    body.push_back(seq);
    body.insert(body.end(), payload.begin(), payload.end());
    const std::uint16_t c = crc16(body.data(), body.size());
    body.push_back(static_cast<std::uint8_t>(c & 0xFF));
    body.push_back(static_cast<std::uint8_t>(c >> 8));
    const Bytes enc = cobs_encode(body.data(), body.size());
    Bytes out;
    out.reserve(enc.size() + 2);
    out.push_back(kSof);
    out.insert(out.end(), enc.begin(), enc.end());
    out.push_back(0);
    return out;
}

bool request_allowed(std::uint8_t type)
{
    switch (type) {
    case kHello:
    case kWpPut:
    case kWpList:
    case kWpPut2:
    case kWpList2:
    case kRtBegin:
    case kRtPoints:
    case kRtEnd:
    case kRtAbort:
    case kRtList:
    case kRtGet:
    case kNavRoute:
    case kNavCtrl:
    case kNavStateGet: return true;
    default: return false;   /* the deletes, the go-to, configuration, track, stream: never built */
    }
}

Bytes encode_request(std::uint8_t type, std::uint8_t seq, const Bytes &payload)
{
    if (!request_allowed(type)) return Bytes();
    return encode_frame(type, seq, payload);
}

void StreamParser::reset()
{
    in_frame_ = skipping_ = false;
    buf_.clear();
}

void StreamParser::feed(const std::uint8_t *d, std::size_t n, std::vector<Frame> &out)
{
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint8_t b = d[i];
        if (!in_frame_) {
            if (b == kSof) {
                in_frame_ = true;
                skipping_ = false;
                buf_.clear();
            }
            continue;   /* anything else between frames is ignored */
        }
        if (b != 0) {
            if (skipping_) continue;
            buf_.push_back(b);
            if (buf_.size() > kMaxCobs) {   /* too long: wait for the end marker */
                skipping_ = true;
                buf_.clear();
            }
            continue;
        }
        in_frame_ = false;
        if (skipping_) {
            skipping_ = false;
            ++dropped_;
            continue;
        }
        Bytes body;
        if (!cobs_decode(buf_.data(), buf_.size(), body) || body.size() < 4 || body.size() > kMaxBody) {
            ++dropped_;
            continue;
        }
        const std::size_t m = body.size();
        const std::uint16_t want = static_cast<std::uint16_t>(body[m - 2] | (body[m - 1] << 8));
        if (crc16(body.data(), m - 2) != want) {
            ++dropped_;
            continue;
        }
        Frame f;
        f.type = body[0];
        f.seq = body[1];
        f.payload.assign(body.begin() + 2, body.end() - 2);
        out.push_back(std::move(f));
    }
}

/* ------------------------------------------------------------------------------------------------ records */

namespace {

void put_u16(Bytes &o, std::uint32_t v)
{
    o.push_back(static_cast<std::uint8_t>(v & 0xFF));
    o.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
}
void put_u32(Bytes &o, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) o.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
}

std::uint32_t get_u16(const std::uint8_t *p) { return static_cast<std::uint32_t>(p[0] | (p[1] << 8)); }
std::uint32_t get_u32(const std::uint8_t *p)
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

/* well formed UTF-8: no overlong form, no surrogate, nothing above U+10FFFF */
bool utf8_ok(const std::string &s)
{
    const std::size_t n = s.size();
    std::size_t i = 0;
    while (i < n) {
        const unsigned c = static_cast<unsigned char>(s[i]);
        std::size_t len;
        unsigned cp;
        if (c < 0x80) { len = 1; cp = c; }
        else if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1F; }
        else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0F; }
        else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
        else return false;
        if (i + len > n) return false;
        for (std::size_t k = 1; k < len; ++k) {
            const unsigned cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80) return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        if ((len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        i += len;
    }
    return true;
}

bool text_ok(const std::string &s, std::size_t min, std::size_t max)
{
    if (s.size() < min || s.size() > max) return false;
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c < 0x20 || c == 0x7F) return false;
    }
    return utf8_ok(s);
}

bool name_ok(const std::string &s) { return text_ok(s, 1, kWpNameMax); }

bool coords_ok(std::int32_t lat, std::int32_t lon) { return lat >= -900000000 && lat <= 900000000 && lon >= -1800000000 && lon <= 1800000000; }

} // namespace

bool waypoint_valid(const Waypoint &w) { return coords_ok(w.lat, w.lon) && name_ok(w.name); }

std::size_t waypoint_size(const Waypoint &w, bool v2)
{
    const std::size_t v1 = kWpFixed + w.name.size();
    return v2 ? 1 + v1 + 4 : v1;
}

bool encode_waypoint(const Waypoint &w, bool v2, Bytes &out)
{
    if (!waypoint_valid(w)) return false;
    Bytes body;
    put_u32(body, w.id);
    put_u32(body, static_cast<std::uint32_t>(w.lat));
    put_u32(body, static_cast<std::uint32_t>(w.lon));
    put_u16(body, static_cast<std::uint16_t>(w.alt));
    put_u16(body, w.radius);
    body.push_back(w.symbol);
    body.push_back(w.flags);
    body.push_back(static_cast<std::uint8_t>(w.name.size()));
    body.insert(body.end(), w.name.begin(), w.name.end());
    if (v2) {
        put_u32(body, w.time);
        out.push_back(static_cast<std::uint8_t>(body.size()));
    }
    out.insert(out.end(), body.begin(), body.end());
    return true;
}

std::size_t fit_count(const std::vector<Waypoint> &wps, std::size_t first, bool v2, std::size_t max_payload, std::size_t limit)
{
    if (limit > 255) limit = 255;
    std::size_t used = 1, n = 0;   /* the count byte */
    for (std::size_t i = first; i < wps.size() && n < limit; ++i) {
        const std::size_t s = waypoint_size(wps[i], v2);
        if (used + s > max_payload) break;
        used += s;
        ++n;
    }
    return n;
}

/* ---- routes ---- */

bool route_point_rec_valid(const RoutePointRec &p) { return coords_ok(p.lat, p.lon) && text_ok(p.label, 0, kRtLabelMax); }

std::size_t route_point_size(const RoutePointRec &p) { return kRtPointFixed + p.label.size(); }

bool encode_route_point(const RoutePointRec &p, Bytes &out)
{
    if (!route_point_rec_valid(p)) return false;
    put_u32(out, static_cast<std::uint32_t>(p.lat));
    put_u32(out, static_cast<std::uint32_t>(p.lon));
    out.push_back(p.flags);
    out.push_back(static_cast<std::uint8_t>(p.label.size()));
    out.insert(out.end(), p.label.begin(), p.label.end());
    return true;
}

std::uint32_t route_points_crc(const std::vector<RoutePointRec> &pts)
{
    std::uint32_t c = 0;
    Bytes rec;
    for (const RoutePointRec &p : pts) {
        rec.clear();
        if (!encode_route_point(p, rec)) return 0;
        c = crc32(rec.data(), rec.size(), c);
    }
    return c;
}

bool route_header_valid(const RouteHeader &h)
{
    return text_ok(h.name, 1, kRtNameMax) && (h.flags & ~kRtRouteLoop) == 0 && (h.corridor == 0 || (h.corridor >= 5 && h.corridor <= 5000)) &&
           h.npoints >= 2;
}

std::size_t rt_points_fit(const std::vector<RoutePointRec> &pts, std::size_t first, std::size_t max_payload, std::size_t limit)
{
    if (limit > kRtChunkMax) limit = kRtChunkMax;
    std::size_t used = 3, n = 0;   /* start u16, count u8 */
    for (std::size_t i = first; i < pts.size() && n < limit; ++i) {
        const std::size_t s = route_point_size(pts[i]);
        if (used + s > max_payload) break;
        used += s;
        ++n;
    }
    return n;
}

/* ------------------------------------------------------------------------------------------------ requests */

Bytes hello_payload(const std::string &client)
{
    Bytes p;
    p.push_back(static_cast<std::uint8_t>(kProtoVersion));
    const std::string c = client.size() > 24 ? client.substr(0, 24) : client;
    p.push_back(static_cast<std::uint8_t>(c.size()));
    p.insert(p.end(), c.begin(), c.end());
    return p;
}

bool put_payload(const std::vector<Waypoint> &wps, std::size_t first, std::size_t count, bool v2, Bytes &out)
{
    out.clear();
    if (count == 0 || count > 255 || first > wps.size() || count > wps.size() - first) return false;
    out.push_back(static_cast<std::uint8_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        if (!encode_waypoint(wps[first + i], v2, out)) {
            out.clear();
            return false;
        }
    }
    if (out.size() > kMaxPayload) {
        out.clear();
        return false;
    }
    return true;
}

Bytes list_payload(std::uint16_t start, std::uint8_t max)
{
    Bytes p;
    put_u16(p, start);
    p.push_back(max);
    return p;
}

bool rt_begin_payload(const RouteHeader &h, Bytes &out)
{
    out.clear();
    if (!route_header_valid(h)) return false;
    put_u32(out, h.id);
    out.push_back(h.flags);
    put_u16(out, h.corridor);
    put_u16(out, h.npoints);
    put_u32(out, h.length_m);
    out.push_back(static_cast<std::uint8_t>(h.name.size()));
    out.insert(out.end(), h.name.begin(), h.name.end());
    return true;
}

bool rt_points_payload(const std::vector<RoutePointRec> &pts, std::size_t first, std::size_t count, Bytes &out)
{
    out.clear();
    if (count == 0 || count > kRtChunkMax || first > pts.size() || count > pts.size() - first || first > 0xFFFF) return false;
    put_u16(out, static_cast<std::uint32_t>(first));
    out.push_back(static_cast<std::uint8_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        if (!encode_route_point(pts[first + i], out)) {
            out.clear();
            return false;
        }
    }
    if (out.size() > kMaxPayload) {
        out.clear();
        return false;
    }
    return true;
}

Bytes rt_end_payload(std::uint32_t crc)
{
    Bytes p;
    put_u32(p, crc);
    return p;
}

Bytes rt_list_payload(std::uint16_t start, std::uint8_t max) { return list_payload(start, max); }

Bytes rt_get_payload(std::uint32_t id, std::uint16_t start, std::uint8_t max)
{
    Bytes p;
    put_u32(p, id);
    put_u16(p, start);
    p.push_back(max);
    return p;
}

/* ------------------------------------------------------------------------------------------------ responses */

bool is_reply_to(const Frame &f, std::uint8_t type, std::uint8_t seq)
{
    return f.type == static_cast<std::uint8_t>(type | kReplyBit) && f.seq == seq && !f.payload.empty();
}

bool parse_hello(const std::uint8_t *b, std::size_t n, Hello &out)
{
    /* ver u8, max_frame u16, features u32, max_wp, max_rt, max_pts, wp_count, rt_count u16 each, store_rev u32, free_bytes u32,
     * the 8 byte identity (dropped), model str, fw str: 1 + 2 + 4 + 10 + 4 + 4 + 8 = 33 bytes, then the two strings */
    if (n < 33 + 2) return false;
    Hello h;
    h.ver = b[0];
    h.max_frame = static_cast<std::uint16_t>(get_u16(b + 1));
    h.features = get_u32(b + 3);
    h.max_wp = static_cast<std::uint16_t>(get_u16(b + 7));
    h.max_rt = static_cast<std::uint16_t>(get_u16(b + 9));
    h.max_pts = static_cast<std::uint16_t>(get_u16(b + 11));
    h.wp_count = static_cast<std::uint16_t>(get_u16(b + 13));
    h.rt_count = static_cast<std::uint16_t>(get_u16(b + 15));
    h.store_rev = get_u32(b + 17);
    h.free_bytes = get_u32(b + 21);
    std::size_t i = 25 + 8;   /* the device's identity (b + 25 .. 32) is skipped, not read */
    const std::size_t ml = b[i++];
    if (i + ml + 1 > n) return false;
    h.model.assign(reinterpret_cast<const char *>(b + i), ml);
    i += ml;
    const std::size_t fl = b[i++];
    if (i + fl > n) return false;
    h.fw.assign(reinterpret_cast<const char *>(b + i), fl);
    out = std::move(h);
    return true;
}

bool parse_put(const std::uint8_t *b, std::size_t n, std::uint8_t &stored)
{
    if (n < 1) return false;
    stored = b[0];
    return true;
}

bool parse_list(const std::uint8_t *b, std::size_t n, bool v2, std::uint16_t &total, std::vector<Waypoint> &out)
{
    if (n < 3) return false;
    const std::uint16_t tot = static_cast<std::uint16_t>(get_u16(b));
    const std::size_t count = b[2];
    std::size_t i = 3;
    const std::size_t before = out.size();
    for (std::size_t k = 0; k < count; ++k) {
        std::size_t end = n;     /* the end of this record */
        if (v2) {
            if (i >= n) { out.resize(before); return false; }
            const std::size_t len = b[i++];
            if (len > n - i) { out.resize(before); return false; }
            end = i + len;
        }
        if (end - i < 18 + 1) { out.resize(before); return false; }
        Waypoint w;
        w.id = get_u32(b + i);
        w.lat = static_cast<std::int32_t>(get_u32(b + i + 4));
        w.lon = static_cast<std::int32_t>(get_u32(b + i + 8));
        w.alt = static_cast<std::int16_t>(get_u16(b + i + 12));
        w.radius = static_cast<std::uint16_t>(get_u16(b + i + 14));
        w.symbol = b[i + 16];
        w.flags = b[i + 17];
        const std::size_t nl = b[i + 18];
        std::size_t p = i + 19;
        if (nl > end - p) { out.resize(before); return false; }
        w.name.assign(reinterpret_cast<const char *>(b + p), nl);
        p += nl;
        if (v2) {
            if (end - p < 4) { out.resize(before); return false; }   /* too short for the time field */
            w.time = get_u32(b + p);
            w.has_time_field = true;
            i = end;                                                 /* fields after the time (a later version) are skipped */
        } else {
            i = p;
        }
        out.push_back(std::move(w));
    }
    total = tot;
    return true;
}

bool parse_rt_points(const std::uint8_t *b, std::size_t n, std::uint16_t &next_expected)
{
    if (n < 2) return false;
    next_expected = static_cast<std::uint16_t>(get_u16(b));
    return true;
}

bool parse_rt_end(const std::uint8_t *b, std::size_t n, std::uint32_t &length_m, std::uint32_t &store_rev)
{
    if (n < 8) return false;
    length_m = get_u32(b);
    store_rev = get_u32(b + 4);
    return true;
}

bool parse_rt_list(const std::uint8_t *b, std::size_t n, std::uint16_t &total, std::vector<RouteEntry> &out)
{
    if (n < 3) return false;
    const std::uint16_t tot = static_cast<std::uint16_t>(get_u16(b));
    const std::size_t count = b[2];
    std::size_t i = 3;
    const std::size_t before = out.size();
    for (std::size_t k = 0; k < count; ++k) {
        /* id u32, flags u8, corridor u16, npoints u16, length_m u32, name str: 13 bytes and the name's length */
        if (n - i < 14) { out.resize(before); return false; }
        RouteEntry e;
        e.id = get_u32(b + i);
        e.flags = b[i + 4];
        e.corridor = static_cast<std::uint16_t>(get_u16(b + i + 5));
        e.npoints = static_cast<std::uint16_t>(get_u16(b + i + 7));
        e.length_m = get_u32(b + i + 9);
        const std::size_t nl = b[i + 13];
        i += 14;
        if (nl > n - i) { out.resize(before); return false; }
        e.name.assign(reinterpret_cast<const char *>(b + i), nl);
        i += nl;
        out.push_back(std::move(e));
    }
    total = tot;
    return true;
}

bool parse_rt_get(const std::uint8_t *b, std::size_t n, std::uint16_t &npoints, std::uint16_t &start, std::vector<RoutePointRec> &out)
{
    if (n < 5) return false;
    const std::uint16_t np = static_cast<std::uint16_t>(get_u16(b));
    const std::uint16_t st = static_cast<std::uint16_t>(get_u16(b + 2));
    const std::size_t count = b[4];
    std::size_t i = 5;
    const std::size_t before = out.size();
    for (std::size_t k = 0; k < count; ++k) {
        if (n - i < kRtPointFixed) { out.resize(before); return false; }
        RoutePointRec p;
        p.lat = static_cast<std::int32_t>(get_u32(b + i));
        p.lon = static_cast<std::int32_t>(get_u32(b + i + 4));
        p.flags = b[i + 8];
        const std::size_t nl = b[i + 9];
        i += kRtPointFixed;
        if (nl > n - i) { out.resize(before); return false; }
        p.label.assign(reinterpret_cast<const char *>(b + i), nl);
        i += nl;
        out.push_back(std::move(p));
    }
    npoints = np;
    start = st;
    return true;
}

bool parse_fw(const std::string &fw, int &major, int &minor, int &patch)
{
    int v[3] = {0, 0, 0};
    std::size_t i = 0;
    for (int part = 0; part < 3; ++part) {
        if (i >= fw.size() || fw[i] < '0' || fw[i] > '9') {
            if (part == 0) return false;
            break;
        }
        long x = 0;
        while (i < fw.size() && fw[i] >= '0' && fw[i] <= '9') {
            x = x * 10 + (fw[i] - '0');
            if (x > 100000) x = 100000;
            ++i;
        }
        v[part] = static_cast<int>(x);
        if (i < fw.size() && fw[i] == '.') ++i;
        else break;
    }
    major = v[0];
    minor = v[1];
    patch = v[2];
    return true;
}

/* ------------------------------------------------------------------------------------------------ navigation (0.8.0) */

Bytes nav_route_payload(const NavRouteRequest &r)
{
    const auto start = static_cast<std::uint8_t>(r.start);
    if (start != static_cast<std::uint8_t>(NavStart::FirstPoint) && start != static_cast<std::uint8_t>(NavStart::NearestLeg)) return Bytes();
    Bytes o;
    o.reserve(kNavRoutePayload);
    put_u32(o, r.id);
    o.push_back(r.reverse ? 1 : 0);
    o.push_back(start);
    put_u16(o, 0);   /* start_index: only start mode 2 (not offered) reads it */
    return o;
}

bool parse_nav_route(const std::uint8_t *b, std::size_t n, std::uint16_t &leg)
{
    if (n < 2) return false;
    leg = static_cast<std::uint16_t>(get_u16(b));
    return true;
}

bool nav_op_valid(std::uint8_t op) { return op <= 4 || op == 6; }

bool nav_op_route_only(NavOp op) { return op == NavOp::Next || op == NavOp::Previous || op == NavOp::Reverse; }

bool nav_ctrl_payload(NavOp op, Bytes &out)
{
    out.clear();
    const auto v = static_cast<std::uint8_t>(op);
    if (!nav_op_valid(v)) return false;
    out.push_back(v);
    return true;
}

bool parse_nav_state(const std::uint8_t *b, std::size_t n, NavState &out)
{
    if (n < kNavStateLen) return false;
    NavState s;
    s.flags = b[0];
    s.mode = b[1];
    s.route_id = get_u32(b + 2);
    s.leg = static_cast<std::uint16_t>(get_u16(b + 6));
    s.legs = static_cast<std::uint16_t>(get_u16(b + 8));
    s.target_lat = static_cast<std::int32_t>(get_u32(b + 10));
    s.target_lon = static_cast<std::int32_t>(get_u32(b + 14));
    s.bearing = static_cast<std::uint16_t>(get_u16(b + 18));
    s.heading = static_cast<std::uint16_t>(get_u16(b + 20));
    s.distance_dm = get_u32(b + 22);
    s.xte_cm = static_cast<std::int32_t>(get_u32(b + 26));
    s.remaining_m = get_u32(b + 30);
    s.eta_s = get_u32(b + 34);
    s.speed_cms = static_cast<std::uint16_t>(get_u16(b + 38));
    out = s;
    return true;
}

} // namespace navlink
} // namespace atlas
