/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the place model's text rules (see place.hpp).
 */
#include "place.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace atlas {

namespace {

/* Decodes the sequence at s[i]: its length and code point, or 0 when it is not well formed UTF-8. */
std::size_t decode(const std::string &s, std::size_t i, std::uint32_t &cp)
{
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        cp = c;
        return 1;
    }
    std::size_t n = 0;
    std::uint32_t v = 0, min = 0;
    if ((c >> 5) == 6) { n = 2; v = c & 0x1F; min = 0x80; }
    else if ((c >> 4) == 14) { n = 3; v = c & 0x0F; min = 0x800; }
    else if ((c >> 3) == 30) { n = 4; v = c & 0x07; min = 0x10000; }
    else return 0;
    if (i + n > s.size()) return 0;
    for (std::size_t k = 1; k < n; ++k) {
        const unsigned char d = static_cast<unsigned char>(s[i + k]);
        if ((d & 0xC0) != 0x80) return 0;
        v = (v << 6) | (d & 0x3F);
    }
    if (v < min || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return 0;
    cp = v;
    return n;
}

void append(std::string &out, std::uint32_t cp)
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

bool is_control(std::uint32_t cp)
{
    return cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp <= 0x9F) || cp == 0x2028 || cp == 0x2029 || (cp >= 0x202A && cp <= 0x202E) ||
           (cp >= 0x2066 && cp <= 0x2069) || cp == 0x200E || cp == 0x200F || cp == 0xFEFF;
}

/* a blank, for the cleaners: a space or any control that stands for one (tab, line breaks) */
bool is_blank_like(std::uint32_t cp) { return cp == ' ' || cp == '\t' || cp == '\n' || cp == '\r' || cp == 0x0B || cp == 0x0C || cp == 0x85; }

std::string trim(const std::string &s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && s[a] == ' ') ++a;
    while (b > a && s[b - 1] == ' ') --b;
    return s.substr(a, b - a);
}

/* the byte offset after at most max characters */
std::size_t cut_chars(const std::string &s, int max_chars)
{
    std::size_t i = 0;
    int n = 0;
    while (i < s.size() && n < max_chars) {
        std::uint32_t cp;
        const std::size_t len = decode(s, i, cp);
        i += len ? len : 1;
        ++n;
    }
    return i;
}

} // namespace

bool valid_lat(double v) { return std::isfinite(v) && v >= -90.0 && v <= 90.0; }
bool valid_lon(double v) { return std::isfinite(v) && v >= -180.0 && v <= 180.0; }

std::string utf8_sanitize(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        std::uint32_t cp;
        const std::size_t n = decode(s, i, cp);
        if (n == 0) {
            ++i;
            continue;
        }
        out.append(s, i, n);
        i += n;
    }
    return out;
}

std::string clean_name(const std::string &s, int max_chars)
{
    std::string out;
    out.reserve(s.size());
    bool blank = false;
    std::size_t i = 0;
    while (i < s.size()) {
        std::uint32_t cp;
        const std::size_t n = decode(s, i, cp);
        if (n == 0) {
            ++i;
            continue;
        }
        i += n;
        if (is_blank_like(cp)) {
            blank = true;
            continue;
        }
        if (is_control(cp)) continue;
        if (blank && !out.empty()) out += ' ';
        blank = false;
        append(out, cp);
    }
    out = trim(out);
    out.resize(cut_chars(out, max_chars));
    return trim(out);
}

std::string clean_note(const std::string &s, std::size_t max_bytes)
{
    std::string out;
    out.reserve(s.size());
    std::size_t i = 0;
    while (i < s.size()) {
        std::uint32_t cp;
        const std::size_t n = decode(s, i, cp);
        if (n == 0) {
            ++i;
            continue;
        }
        i += n;
        if (cp == '\r') {
            if (i < s.size() && s[i] == '\n') ++i;
            cp = '\n';
        }
        if (cp == '\t') cp = ' ';
        if (cp != '\n' && is_control(cp)) continue;
        append(out, cp);
    }
    /* the ends: blanks and line feeds */
    std::size_t a = 0, b = out.size();
    while (a < b && (out[a] == ' ' || out[a] == '\n')) ++a;
    while (b > a && (out[b - 1] == ' ' || out[b - 1] == '\n')) --b;
    out = out.substr(a, b - a);
    if (out.size() > max_bytes) {
        std::size_t k = max_bytes;
        while (k > 0 && (static_cast<unsigned char>(out[k]) & 0xC0) == 0x80) --k;
        out.resize(k);
    }
    return out;
}

std::string clean_sym(const std::string &s)
{
    std::string t = clean_name(s, 1000);
    if (t.size() > kSymMaxBytes) {
        std::size_t k = kSymMaxBytes;
        while (k > 0 && (static_cast<unsigned char>(t[k]) & 0xC0) == 0x80) --k;
        t.resize(k);
    }
    return trim(t);
}

std::string cut_dots(const std::string &s, std::size_t max_bytes)
{
    if (s.size() <= max_bytes) return s;
    if (max_bytes <= 3) return std::string("...").substr(0, max_bytes);
    std::size_t k = max_bytes - 3;
    while (k > 0 && (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80) --k;
    return s.substr(0, k) + "...";
}

std::string t114_name(const std::string &name)
{
    if (name.size() <= kT114NameBytes) return name;
    std::size_t k = kT114NameBytes;
    while (k > 0 && (static_cast<unsigned char>(name[k]) & 0xC0) == 0x80) --k;
    return name.substr(0, k);
}

bool exceeds_t114(const std::string &name) { return name.size() > kT114NameBytes; }

int default_name_number(const std::string &n)
{
    if (n.size() < 7 || n.size() > 15 || n.compare(0, 6, "Place ") != 0 || n[6] == '0') return 0;
    for (std::size_t i = 6; i < n.size(); ++i)
        if (n[i] < '0' || n[i] > '9') return 0;
    return static_cast<int>(std::strtol(n.c_str() + 6, nullptr, 10));
}

int next_default_number(const std::vector<Place> &places)
{
    long best = 0;
    for (const Place &p : places) {
        const int v = default_name_number(p.name);
        if (v > best) best = v;
    }
    return static_cast<int>(best + 1 > 999999999 ? 999999999 : best + 1);
}

std::string default_name(int n)
{
    char buf[32];
    std::snprintf(buf, sizeof buf, "Place %d", n);
    return buf;
}

std::string fold_case(const std::string &s)
{
    std::string o = s;
    for (char &c : o)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return o;
}

} // namespace atlas
