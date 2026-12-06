/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the Location and Navigation Service values as bytes (see lns.hpp).
 */
#include "lns.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>

namespace atlas {
namespace lns {

namespace {

std::uint16_t u16(const std::uint8_t *p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t u32(const std::uint8_t *p)
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}
std::int32_t s32(const std::uint8_t *p) { return static_cast<std::int32_t>(u32(p)); }
std::int32_t s24(const std::uint8_t *p)
{
    std::int32_t v = p[0] | (p[1] << 8) | (p[2] << 16);
    if (v & 0x800000) v -= 0x1000000;
    return v;
}

std::string lower(std::string s)
{
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

/* year 2000..2199, a real calendar day and time of day; false otherwise (the GPS has no date yet: zeros) */
bool valid_utc(int y, int mo, int d, int h, int mi, int s)
{
    if (y < 2000 || y > 2199 || mo < 1 || mo > 12 || d < 1 || h > 23 || mi > 59 || s > 60) return false;
    static const int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const int dim = kDays[mo - 1] + (mo == 2 && leap(y) ? 1 : 0);
    return d <= dim;
}

} // namespace

std::string uuid128(std::uint16_t short_uuid)
{
    char buf[40];
    std::snprintf(buf, sizeof buf, "0000%04x-0000-1000-8000-00805f9b34fb", short_uuid);
    return buf;
}

bool uuid_is(const std::string &uuid, std::uint16_t short_uuid)
{
    const std::string u = lower(uuid);
    char s4[8];
    std::snprintf(s4, sizeof s4, "%04x", short_uuid);
    return u == uuid128(short_uuid) || u == s4;
}

Decoded decode_location_speed(const std::uint8_t *data, std::size_t len, LocationSpeed &out)
{
    if (!data || len < 2) return Decoded::TooShort;
    const std::uint16_t fl = u16(data);
    std::size_t need = 2;
    if (fl & 0x0001) need += 2;
    if (fl & 0x0002) need += 3;
    if (fl & 0x0004) need += 8;
    if (fl & 0x0008) need += 3;
    if (fl & 0x0010) need += 2;
    if (fl & 0x0020) need += 1;
    if (fl & 0x0040) need += 7;
    if (len < need) return Decoded::TooShort;

    LocationSpeed r;
    r.flags = fl;
    r.status = (fl >> 7) & 3;
    r.fix3d = (fl & 0x0200) != 0;
    std::size_t o = 2;
    if (fl & 0x0001) {
        const std::uint16_t v = u16(data + o);
        o += 2;
        if (v != 0xFFFF) { /* 655.35 m/s: the "not known" value */
            r.has_speed = true;
            r.speed_mps = v * 0.01;
        }
    }
    if (fl & 0x0002) o += 3;
    if (fl & 0x0004) {
        const std::int32_t la = s32(data + o), lo = s32(data + o + 4);
        o += 8;
        const bool unknown = la == 0x7FFFFFFF || lo == 0x7FFFFFFF || la == INT32_MIN || lo == INT32_MIN;
        if (!unknown && la >= -900000000 && la <= 900000000 && lo >= -1800000000 && lo <= 1800000000) {
            r.has_location = true;
            r.lat = la * 1e-7;
            r.lon = lo * 1e-7;
        }
    }
    if (fl & 0x0008) {
        const std::int32_t v = s24(data + o);
        o += 3;
        if (v != 0x7FFFFF && v != -0x800000) {
            r.has_elevation = true;
            r.elevation_m = v * 0.01;
        }
    }
    if (fl & 0x0010) {
        const std::uint16_t v = u16(data + o);
        o += 2;
        if (v < 36000) {
            r.has_heading = true;
            r.heading_deg = v * 0.01;
        }
    }
    if (fl & 0x0020) o += 1;
    if (fl & 0x0040) {
        const int y = u16(data + o), mo = data[o + 2], d = data[o + 3], h = data[o + 4], mi = data[o + 5], s = data[o + 6];
        if (valid_utc(y, mo, d, h, mi, s)) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", y, mo, d, h, mi, s > 59 ? 59 : s);
            r.has_utc = true;
            r.utc = buf;
        }
    }
    out = r;
    return Decoded::Ok;
}

Decoded decode_position_quality(const std::uint8_t *data, std::size_t len, PositionQuality &out)
{
    if (!data || len < 2) return Decoded::TooShort;
    const std::uint16_t fl = u16(data);
    std::size_t need = 2;
    if (fl & 0x0001) need += 1;
    if (fl & 0x0002) need += 1;
    if (fl & 0x0004) need += 2;
    if (fl & 0x0008) need += 4;
    if (fl & 0x0010) need += 4;
    if (fl & 0x0020) need += 1;
    if (fl & 0x0040) need += 1;
    if (len < need) return Decoded::TooShort;
    PositionQuality q;
    q.flags = fl;
    q.status = (fl >> 7) & 3;
    std::size_t o = 2;
    if (fl & 0x0001) {
        if (data[o] != 0xFF) q.sats_used = data[o];
        o += 1;
    }
    if (fl & 0x0002) {
        if (data[o] != 0xFF) q.sats_view = data[o];
        o += 1;
    }
    if (fl & 0x0004) o += 2;
    if (fl & 0x0008) o += 4;
    if (fl & 0x0010) o += 4;
    if (fl & 0x0020) {
        if (data[o] != 0xFF && data[o] != 0) q.hdop = data[o] * 0.2;   /* 0 is "no value yet" of a receiver with no fix */
        o += 1;
    }
    out = q;
    return Decoded::Ok;
}

bool decode_feature(const std::uint8_t *data, std::size_t len, std::uint32_t &bits)
{
    if (!data || len == 0) return false;
    std::uint32_t v = 0;
    for (std::size_t i = 0; i < len && i < 4; ++i) v |= static_cast<std::uint32_t>(data[i]) << (8 * i);
    bits = v;
    return true;
}

bool decode_battery(const std::uint8_t *data, std::size_t len, int &percent)
{
    if (!data || len < 1 || data[0] > 100) return false;
    percent = data[0];
    return true;
}

std::string decode_text(const std::uint8_t *data, std::size_t len)
{
    std::string s;
    for (std::size_t i = 0; data && i < len && s.size() < 24; ++i) {
        if (data[i] == 0) break;
        if (data[i] < 0x20 || data[i] > 0x7E) return std::string();
        s += static_cast<char>(data[i]);
    }
    return s;
}

/* ------------------------------------------------------------------------------------------------ tracker */

void LnsTracker::reset()
{
    *this = LnsTracker();
}

void LnsTracker::on_position_quality(const std::uint8_t *data, std::size_t len, std::int64_t)
{
    PositionQuality q;
    if (decode_position_quality(data, len, q) != Decoded::Ok) {
        ++decode_errors_;
        return;
    }
    quality_ = q;
    have_quality_ = true;
    if (q.sats_used >= 0) fix_.sats_used = q.sats_used;
    if (q.sats_view >= 0) fix_.sats_view = q.sats_view;
    if (q.hdop >= 0) fix_.hdop = q.hdop;
}

void LnsTracker::on_location_speed(const std::uint8_t *data, std::size_t len, std::int64_t now_ms)
{
    LocationSpeed ls;
    if (decode_location_speed(data, len, ls) != Decoded::Ok) {
        ++decode_errors_;
        return;
    }
    ++notifications_;
    last_notify_ms_ = now_ms;
    last_status_ = ls.status;
    arrivals_[arrival_next_] = now_ms;
    arrival_next_ = (arrival_next_ + 1) % 8;

    const bool fixed = ls.status == kStatusOk && ls.has_location;
    if (!fixed) {
        /* no fix, a last known position or an estimate: the fix ends; what the quality said stays for the page */
        const int used = fix_.sats_used, view = fix_.sats_view;
        const double hdop = fix_.hdop;
        fix_ = Fix();
        fix_.sats_used = used;
        fix_.sats_view = view;
        fix_.hdop = hdop;
        return;
    }
    fix_.kind = ls.fix3d ? 3 : 2;
    fix_.lat = ls.lat;
    fix_.lon = ls.lon;
    fix_.has_alt = ls.fix3d && ls.has_elevation;
    fix_.alt_m = fix_.has_alt ? ls.elevation_m : 0;
    fix_.speed_mps = ls.has_speed ? ls.speed_mps : -1;
    fix_.course_deg = ls.has_heading ? ls.heading_deg : -1;
    if (ls.has_utc) fix_.utc = ls.utc;
    fix_.fix_ms = now_ms;
}

double LnsTracker::rate(std::int64_t now_ms) const
{
    int n = 0;
    std::int64_t oldest = now_ms, newest = 0;
    for (std::int64_t t : arrivals_)
        if (t > 0 && now_ms - t <= 5000) {
            ++n;
            if (t < oldest) oldest = t;
            if (t > newest) newest = t;
        }
    if (n < 2) return 0.0;
    const double span = static_cast<double>(newest - oldest) / 1000.0;   /* n arrivals span n - 1 intervals */
    return span > 0.5 ? (n - 1) / span : 0.0;
}

} // namespace lns
} // namespace atlas
