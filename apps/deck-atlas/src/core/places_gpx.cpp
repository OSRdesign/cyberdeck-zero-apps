/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the GPX reader and writer (see places_gpx.hpp).
 */
#include "places_gpx.hpp"

#include "gpx_xml.hpp"

#include <algorithm>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <locale.h>

namespace atlas {

namespace {

constexpr std::size_t kFieldMax = 8192; /* bytes gathered for one field; the rest of a longer text is dropped */

/* a number as written in a GPX file: digits, a sign, a point and an exponent only, C locale, finite */
bool parse_number(const std::string &raw, double &out)
{
    std::size_t a = 0, b = raw.size();
    while (a < b && (raw[a] == ' ' || raw[a] == '\t' || raw[a] == '\n' || raw[a] == '\r')) ++a;
    while (b > a && (raw[b - 1] == ' ' || raw[b - 1] == '\t' || raw[b - 1] == '\n' || raw[b - 1] == '\r')) --b;
    if (a == b || b - a > 40) return false;
    const std::string t = raw.substr(a, b - a);
    bool digit = false;
    for (char c : t) {
        if (c >= '0' && c <= '9') digit = true;
        else if (c != '+' && c != '-' && c != '.' && c != 'e' && c != 'E') return false;
    }
    if (!digit) return false;
    static locale_t c_locale = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(nullptr));
    char *end = nullptr;
    const double v = c_locale ? strtod_l(t.c_str(), &end, c_locale) : std::strtod(t.c_str(), &end);
    if (!end || *end != '\0' || !std::isfinite(v)) return false;
    out = v;
    return true;
}

void append_utf8(std::string &out, std::uint32_t cp)
{
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

/* text with its entities read: the five predefined and numeric references; any other &name; stays as written */
void decode_entities(const char *p, std::size_t n, std::string &out, std::size_t limit)
{
    std::size_t i = 0;
    while (i < n && out.size() < limit) {
        if (p[i] != '&') {
            out += p[i++];
            continue;
        }
        std::size_t j = i + 1;
        while (j < n && j - i <= 12 && p[j] != ';' && p[j] != '&' && p[j] != '<') ++j;
        if (j >= n || p[j] != ';') {
            out += p[i++];
            continue;
        }
        const std::string name(p + i + 1, j - i - 1);
        std::uint32_t cp = 0;
        bool known = true;
        if (name == "amp") cp = '&';
        else if (name == "lt") cp = '<';
        else if (name == "gt") cp = '>';
        else if (name == "quot") cp = '"';
        else if (name == "apos") cp = '\'';
        else if (name.size() >= 2 && name[0] == '#') {
            const bool hex = name[1] == 'x' || name[1] == 'X';
            const std::size_t from = hex ? 2 : 1;
            known = name.size() > from && name.size() - from <= 8;
            for (std::size_t k = from; known && k < name.size(); ++k) {
                const char c = name[k];
                const int d = c >= '0' && c <= '9' ? c - '0' : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10 : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                if (d < 0) known = false;
                else cp = cp * (hex ? 16 : 10) + static_cast<std::uint32_t>(d);
            }
            if (known && (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))) {
                i = j + 1; /* a reference to nothing a text can hold: dropped */
                continue;
            }
        } else known = false;
        if (!known) {
            out += p[i++];
            continue;
        }
        append_utf8(out, cp);
        i = j + 1;
    }
}

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

std::string local_name(const std::string &q)
{
    const std::size_t c = q.rfind(':');
    return c == std::string::npos ? q : q.substr(c + 1);
}

enum class Field { None, Name, Ele, Time, Sym, Desc, Cmt };

struct Attr {
    std::string name, value;
};

/* One waypoint while it is read. */
struct Wpt {
    bool has_lat = false, has_lon = false;
    double lat = 0, lon = 0;
    std::string name, ele, time, sym, desc, cmt;
    bool got[7] = {false, false, false, false, false, false, false};
};

struct Parser {
    const std::string &s;
    std::size_t i = 0;
    GpxResult res;
    std::vector<std::string> stack; /* the open elements' local names */
    bool root_seen = false, root_closed = false;
    bool in_wpt = false;
    Wpt wpt;
    Field field = Field::None;
    std::string text;
    std::atomic<int> *progress;

    Parser(const std::string &t, std::atomic<int> *p) : s(t), progress(p) {}

    bool fail(GpxError e)
    {
        res.error = e;
        res.places.clear();
        return false;
    }

    /* the text up to the next markup, gathered when a kept field is open */
    void take_text(std::size_t from, std::size_t to)
    {
        if (field == Field::None || to <= from || text.size() >= kFieldMax) return;
        decode_entities(s.data() + from, to - from, text, kFieldMax);
    }

    bool read_name(std::string &out)
    {
        const std::size_t a = i;
        while (i < s.size() && !is_space(s[i]) && s[i] != '>' && s[i] != '/' && s[i] != '=' && s[i] != '<') ++i;
        if (i == a || i - a > 200) return false;
        out.assign(s, a, i - a);
        return true;
    }

    void skip_space()
    {
        while (i < s.size() && is_space(s[i])) ++i;
    }

    /* after "<name": attributes up to ">" or "/>" */
    bool read_attrs(std::vector<Attr> &attrs, bool &self_close)
    {
        self_close = false;
        for (;;) {
            skip_space();
            if (i >= s.size()) return false;
            if (s[i] == '>') {
                ++i;
                return true;
            }
            if (s[i] == '/') {
                if (i + 1 < s.size() && s[i + 1] == '>') {
                    i += 2;
                    self_close = true;
                    return true;
                }
                return false;
            }
            Attr a;
            if (!read_name(a.name)) return false;
            skip_space();
            if (i >= s.size() || s[i] != '=') return false;
            ++i;
            skip_space();
            if (i >= s.size() || (s[i] != '"' && s[i] != '\'')) return false;
            const char q = s[i++];
            const std::size_t from = i;
            while (i < s.size() && s[i] != q) ++i;
            if (i >= s.size()) return false;
            if (attrs.size() < 64) {
                a.value.clear();
                decode_entities(s.data() + from, i - from, a.value, 256);
                attrs.push_back(std::move(a));
            }
            ++i;
        }
    }

    void finish_wpt()
    {
        in_wpt = false;
        ++res.wpt_total;
        if (progress) progress->store(res.wpt_total, std::memory_order_relaxed);
        if (!wpt.has_lat || !wpt.has_lon || !valid_lat(wpt.lat) || !valid_lon(wpt.lon)) {
            ++res.no_position;
            return;
        }
        if (static_cast<int>(res.places.size()) >= kGpxKeepMax) {
            ++res.not_kept;
            return;
        }
        Place p;
        p.lat = wpt.lat;
        p.lon = wpt.lon;
        p.name = clean_name(wpt.name);
        double e = 0;
        if (parse_number(wpt.ele, e) && std::fabs(e) < 100000.0) {
            p.has_ele = true;
            p.ele = e;
        }
        std::int64_t t = 0;
        if (parse_gpx_time(wpt.time, t)) {
            p.has_time = true;
            p.time = t;
        }
        p.sym = clean_sym(wpt.sym);
        p.note = clean_note(!wpt.desc.empty() ? wpt.desc : wpt.cmt);
        res.places.push_back(std::move(p));
    }

    void begin_wpt(const std::vector<Attr> &attrs)
    {
        wpt = Wpt();
        in_wpt = true;
        for (const Attr &a : attrs) {
            const std::string n = local_name(a.name);
            if (n == "lat" && !wpt.has_lat) wpt.has_lat = parse_number(a.value, wpt.lat);
            else if (n == "lon" && !wpt.has_lon) wpt.has_lon = parse_number(a.value, wpt.lon);
        }
    }

    void begin_field(const std::string &local)
    {
        field = Field::None;
        text.clear();
        const struct { const char *n; Field f; } map[] = {{"name", Field::Name}, {"ele", Field::Ele}, {"time", Field::Time}, {"sym", Field::Sym}, {"desc", Field::Desc}, {"cmt", Field::Cmt}};
        for (const auto &m : map)
            if (local == m.n && !wpt.got[static_cast<int>(m.f)]) field = m.f;
    }

    void end_field()
    {
        if (field == Field::None) return;
        wpt.got[static_cast<int>(field)] = true;
        switch (field) {
        case Field::Name: wpt.name = text; break;
        case Field::Ele: wpt.ele = text; break;
        case Field::Time: wpt.time = text; break;
        case Field::Sym: wpt.sym = text; break;
        case Field::Desc: wpt.desc = text; break;
        case Field::Cmt: wpt.cmt = text; break;
        case Field::None: break;
        }
        field = Field::None;
        text.clear();
    }

    bool start_tag(const std::string &q, const std::vector<Attr> &attrs, bool self_close)
    {
        if (root_closed) return fail(GpxError::Damaged);
        const std::string local = local_name(q);
        if (stack.empty()) {
            if (local != "gpx") return fail(GpxError::NotGpx);
            root_seen = true;
        }
        if (static_cast<int>(stack.size()) >= kGpxMaxDepth) return fail(GpxError::Damaged);
        const std::size_t depth = stack.size() + 1;
        if (depth == 2) {
            if (local == "wpt") begin_wpt(attrs);
            else if (local == "trk" || local == "rte") res.has_tracks = true;
        } else if (depth == 3 && in_wpt) {
            begin_field(local);
        }
        if (self_close) {
            if (depth == 3 && in_wpt) end_field();
            else if (depth == 2 && in_wpt) finish_wpt();
            else if (depth == 1) root_closed = true;
            return true;
        }
        stack.push_back(q);
        return true;
    }

    bool end_tag(const std::string &q)
    {
        if (stack.empty() || stack.back() != q) return fail(GpxError::Damaged);
        const std::size_t depth = stack.size();
        stack.pop_back();
        if (depth == 3 && in_wpt) end_field();
        else if (depth == 2 && in_wpt) finish_wpt();
        else if (depth == 1) root_closed = true;
        return true;
    }

    /* "<!DOCTYPE ...>": skipped whole, nothing in it is read or expanded */
    bool skip_doctype()
    {
        int brackets = 0;
        char quote = 0;
        while (i < s.size()) {
            const char c = s[i++];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '"' || c == '\'') quote = c;
            else if (c == '[') ++brackets;
            else if (c == ']') --brackets;
            else if (c == '>' && brackets <= 0) return true;
        }
        return false;
    }

    bool run()
    {
        if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEF && static_cast<unsigned char>(s[1]) == 0xBB && static_cast<unsigned char>(s[2]) == 0xBF) i = 3;
        bool any_markup = false;
        while (i < s.size()) {
            const std::size_t lt = s.find('<', i);
            const std::size_t stop = lt == std::string::npos ? s.size() : lt;
            if (!stack.empty()) take_text(i, stop);
            if (lt == std::string::npos) {
                i = s.size();
                break;
            }
            i = lt + 1;
            any_markup = true;
            if (s.compare(i, 3, "!--") == 0) {
                const std::size_t e = s.find("-->", i + 3);
                if (e == std::string::npos) return fail(GpxError::Damaged);
                i = e + 3;
            } else if (s.compare(i, 8, "![CDATA[") == 0) {
                const std::size_t e = s.find("]]>", i + 8);
                if (e == std::string::npos) return fail(GpxError::Damaged);
                if (field != Field::None && !stack.empty() && text.size() < kFieldMax) text.append(s, i + 8, std::min(e - (i + 8), kFieldMax - text.size()));
                i = e + 3;
            } else if (i < s.size() && s[i] == '?') {
                const std::size_t e = s.find("?>", i + 1);
                if (e == std::string::npos) return fail(GpxError::Damaged);
                i = e + 2;
            } else if (i < s.size() && s[i] == '!') {
                if (!skip_doctype()) return fail(GpxError::Damaged);
            } else if (i < s.size() && s[i] == '/') {
                ++i;
                std::string q;
                if (!read_name(q)) return fail(GpxError::Damaged);
                skip_space();
                if (i >= s.size() || s[i] != '>') return fail(GpxError::Damaged);
                ++i;
                if (!end_tag(q)) return false;
            } else {
                std::string q;
                if (!read_name(q)) return fail(root_seen ? GpxError::Damaged : GpxError::NotXml);
                std::vector<Attr> attrs;
                bool self_close = false;
                if (!read_attrs(attrs, self_close)) return fail(root_seen || stack.size() > 0 ? GpxError::Damaged : GpxError::NotXml);
                if (!start_tag(q, attrs, self_close)) return false;
            }
        }
        if (!any_markup || !root_seen) return fail(any_markup ? GpxError::NotGpx : GpxError::NotXml);
        if (!stack.empty()) return fail(GpxError::Damaged); /* cut short */
        return true;
    }
};

bool days_ok(int y, int m, int d)
{
    static const int dm[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return m >= 1 && m <= 12 && d >= 1 && d <= dm[m - 1] + (m == 2 && leap ? 1 : 0);
}

/* days since 1970-01-01 of a civil date (proleptic Gregorian) */
std::int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = static_cast<unsigned>((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

bool digits(const std::string &t, std::size_t at, std::size_t n, int &out)
{
    if (at + n > t.size()) return false;
    int v = 0;
    for (std::size_t k = 0; k < n; ++k) {
        const char c = t[at + k];
        if (c < '0' || c > '9') return false;
        v = v * 10 + (c - '0');
    }
    out = v;
    return true;
}

} // namespace

bool parse_gpx_time(const std::string &raw, std::int64_t &out)
{
    std::size_t a = 0, b = raw.size();
    while (a < b && is_space(raw[a])) ++a;
    while (b > a && is_space(raw[b - 1])) --b;
    const std::string t = raw.substr(a, b - a);
    int y, mo, d, h, mi, sec;
    if (t.size() < 19 || !digits(t, 0, 4, y) || t[4] != '-' || !digits(t, 5, 2, mo) || t[7] != '-' || !digits(t, 8, 2, d) || (t[10] != 'T' && t[10] != 't') ||
        !digits(t, 11, 2, h) || t[13] != ':' || !digits(t, 14, 2, mi) || t[16] != ':' || !digits(t, 17, 2, sec))
        return false;
    if (y < 1970 || !days_ok(y, mo, d) || h > 23 || mi > 59 || sec > 59) return false;
    std::size_t k = 19;
    if (k < t.size() && t[k] == '.') {
        ++k;
        const std::size_t f = k;
        while (k < t.size() && t[k] >= '0' && t[k] <= '9') ++k;
        if (k == f) return false;
    }
    long offset = 0;
    if (k < t.size()) {
        if (t[k] == 'Z' || t[k] == 'z') {
            ++k;
        } else if (t[k] == '+' || t[k] == '-') {
            const int sign = t[k] == '-' ? -1 : 1;
            int oh, om = 0;
            if (!digits(t, k + 1, 2, oh)) return false;
            k += 3;
            if (k < t.size() && t[k] == ':') ++k;
            if (k < t.size() && !digits(t, k, 2, om)) return false;
            if (k < t.size()) k += 2;
            if (oh > 14 || om > 59) return false;
            offset = sign * (oh * 3600L + om * 60L);
        } else {
            return false;
        }
    }
    if (k != t.size()) return false;
    out = days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60 + sec - offset;
    return out >= 0;
}

std::string format_gpx_time(std::int64_t t)
{
    if (t < 0 || t > 253402300799LL) return std::string();
    const std::time_t tt = static_cast<std::time_t>(t);
    std::tm tm{};
    if (!gmtime_r(&tt, &tm)) return std::string();
    char buf[96];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    return buf;
}

GpxResult parse_gpx(const std::string &text, std::atomic<int> *progress, std::size_t max_bytes)
{
    if (progress) progress->store(0, std::memory_order_relaxed);
    if (text.size() > max_bytes) {
        GpxResult r;
        r.error = GpxError::TooBig;
        return r;
    }
    Parser p(text, progress);
    p.run();
    return std::move(p.res);
}

std::string xml_escape(const std::string &s)
{
    std::string out;
    out.reserve(s.size() + 16);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        case '\n': out += '\n'; break;
        default:
            if (c < 0x20 || c == 0x7F) break; /* XML 1.0 cannot hold these */
            out += static_cast<char>(c);
        }
    }
    return out;
}

std::string write_gpx(const std::vector<Place> &places)
{
    std::string out;
    out.reserve(256 + places.size() * 220);
    out += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out += "<gpx version=\"1.1\" creator=\"Deck Atlas\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n";
    char buf[96];
    for (const Place &p : places) {
        std::snprintf(buf, sizeof buf, "  <wpt lat=\"%.6f\" lon=\"%.6f\">\n", p.lat, p.lon);
        out += buf;
        if (p.has_ele) {
            std::snprintf(buf, sizeof buf, "    <ele>%.1f</ele>\n", p.ele);
            out += buf;
        }
        if (p.has_time) {
            const std::string t = format_gpx_time(p.time);
            if (!t.empty()) out += "    <time>" + t + "</time>\n";
        }
        out += "    <name>" + xml_escape(p.name) + "</name>\n";
        if (!p.note.empty()) out += "    <desc>" + xml_escape(p.note) + "</desc>\n";
        if (!p.sym.empty()) out += "    <sym>" + xml_escape(p.sym) + "</sym>\n";
        out += "  </wpt>\n";
    }
    out += "</gpx>\n";
    return out;
}

} // namespace atlas

/* ------------------------------------------------------------------------------------------------ shared with the track reader */

namespace atlas {
namespace gpxx {

bool parse_number(const std::string &raw, double &out) { return ::atlas::parse_number(raw, out); }
void decode_entities(const char *p, std::size_t n, std::string &out, std::size_t limit) { ::atlas::decode_entities(p, n, out, limit); }
bool is_space(char c) { return ::atlas::is_space(c); }
std::string local_name(const std::string &q) { return ::atlas::local_name(q); }

} // namespace gpxx
} // namespace atlas
