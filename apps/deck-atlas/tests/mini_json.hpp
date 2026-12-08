/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests: a small JSON reader (objects, arrays, strings, numbers, true, false, null), enough for the NavLink vectors
 * file. Header only, tests only.
 */
#pragma once

#include <cstdlib>
#include <map>
#include <string>
#include <vector>

struct Json {
    enum class T { Null, Bool, Num, Str, Arr, Obj } t = T::Null;
    bool b = false;
    double n = 0;
    std::string s;
    std::vector<Json> a;
    std::map<std::string, Json> o;
    const Json &operator[](const std::string &k) const
    {
        static const Json nul;
        const auto it = o.find(k);
        return it == o.end() ? nul : it->second;
    }
    bool has(const std::string &k) const { return o.find(k) != o.end(); }
    long long i() const { return static_cast<long long>(n); }
};

namespace mini_json_detail {

struct P {
    const std::string &s;
    std::size_t i = 0;
    explicit P(const std::string &str) : s(str) {}
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) ++i; }
    static void utf8(std::string &o, unsigned cp)
    {
        if (cp < 0x80) o += static_cast<char>(cp);
        else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        else { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
    }
    bool str(std::string &out)
    {
        if (i >= s.size() || s[i] != '"') return false;
        ++i;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c != '\\') { out += c; continue; }
            if (i >= s.size()) return false;
            c = s[i++];
            switch (c) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                if (i + 4 > s.size()) return false;
                utf8(out, static_cast<unsigned>(std::strtoul(s.substr(i, 4).c_str(), nullptr, 16)));
                i += 4;
                break;
            }
            default: out += c;
            }
        }
        if (i >= s.size()) return false;
        ++i;
        return true;
    }
    bool value(Json &v)
    {
        ws();
        if (i >= s.size()) return false;
        const char c = s[i];
        if (c == '{') {
            v.t = Json::T::Obj;
            ++i;
            ws();
            if (i < s.size() && s[i] == '}') { ++i; return true; }
            for (;;) {
                ws();
                std::string k;
                if (!str(k)) return false;
                ws();
                if (i >= s.size() || s[i] != ':') return false;
                ++i;
                if (!value(v.o[k])) return false;
                ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; return true; }
                return false;
            }
        }
        if (c == '[') {
            v.t = Json::T::Arr;
            ++i;
            ws();
            if (i < s.size() && s[i] == ']') { ++i; return true; }
            for (;;) {
                v.a.emplace_back();
                if (!value(v.a.back())) return false;
                ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; return true; }
                return false;
            }
        }
        if (c == '"') { v.t = Json::T::Str; return str(v.s); }
        if (s.compare(i, 4, "true") == 0) { v.t = Json::T::Bool; v.b = true; i += 4; return true; }
        if (s.compare(i, 5, "false") == 0) { v.t = Json::T::Bool; v.b = false; i += 5; return true; }
        if (s.compare(i, 4, "null") == 0) { v.t = Json::T::Null; i += 4; return true; }
        char *end = nullptr;
        v.n = std::strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i) return false;
        v.t = Json::T::Num;
        i = static_cast<std::size_t>(end - s.c_str());
        return true;
    }
};

} // namespace mini_json_detail

inline bool json_parse(const std::string &text, Json &out)
{
    mini_json_detail::P p(text);
    if (!p.value(out)) return false;
    p.ws();
    return p.i == text.size();
}
