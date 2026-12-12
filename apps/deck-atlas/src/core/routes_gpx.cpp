/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the GPX reader and writer (see routes_gpx.hpp). The walk through the XML text is the one of tracks_gpx.cpp,
 * written again for <rte> (decisions.md, "Routes, P5a, phase A": a third tokenizer, so the Places and the tracks readers stay as they are).
 */
#include "routes_gpx.hpp"

#include "gpx_xml.hpp"
#include "place.hpp"
#include "places_geo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace atlas {

namespace {

constexpr std::size_t kFieldMax = 8192;

struct Attr {
    std::string name, value;
};

enum class Field { None, RouteName, Name, Ele, Time };

/* the numbers of a route, one point at a time */
class StatsAcc {
public:
    void add(const RoutePoint &p)
    {
        if (s_.points == 0) {
            s_.first_lat = p.lat;
            s_.first_lon = p.lon;
            s_.has_box = true;
            s_.box.west = s_.box.east = p.lon;
            s_.box.south = s_.box.north = p.lat;
        } else {
            s_.length_m += distance_m(s_.last_lat, s_.last_lon, p.lat, p.lon);
            s_.box.west = std::min(s_.box.west, p.lon);
            s_.box.east = std::max(s_.box.east, p.lon);
            s_.box.south = std::min(s_.box.south, p.lat);
            s_.box.north = std::max(s_.box.north, p.lat);
        }
        s_.last_lat = p.lat;
        s_.last_lon = p.lon;
        ++s_.points;
        if (p.named()) ++s_.named;
        mix(std::llround(p.lat * 1e6));
        mix(std::llround(p.lon * 1e6));
        s_.shape = h_;
    }
    const RouteStats &stats() const { return s_; }

private:
    void mix(long long v)
    {
        const std::uint64_t u = static_cast<std::uint64_t>(v);
        for (int k = 0; k < 8; ++k) {
            h_ ^= (u >> (8 * k)) & 0xFFu;
            h_ *= 1099511628211ull;
        }
    }
    RouteStats s_;
    std::uint64_t h_ = 1469598103934665603ull;
};

struct Parser {
    const std::string &s;
    const RoutesParseOptions &opt;
    std::size_t i = 0;
    RoutesGpxResult res;
    std::vector<std::string> stack;     /* the open elements' names as written */
    bool root_seen = false, root_closed = false;

    /* the route and the point being read */
    bool in_rte = false, in_pt = false;
    ParsedRoute cur;
    StatsAcc acc;
    bool got_name = false;
    bool frozen = false;                /* too long: nothing more is stored */
    bool pt_has_lat = false, pt_has_lon = false, got_pt_name = false, got_ele = false, got_time = false;
    double pt_lat = 0, pt_lon = 0;
    std::string pt_name, pt_ele, pt_time;
    Field field = Field::None;
    std::string text;

    Parser(const std::string &t, const RoutesParseOptions &o) : s(t), opt(o) {}

    bool fail(GpxError e)
    {
        if (res.error == RoutesFileError::None) {
            res.error = RoutesFileError::CannotRead;
            res.detail = e;
        }
        res.routes.clear();
        return false;
    }

    void take_text(std::size_t from, std::size_t to)
    {
        if (field == Field::None || to <= from || text.size() >= kFieldMax) return;
        gpxx::decode_entities(s.data() + from, to - from, text, kFieldMax);
    }

    bool read_name(std::string &out)
    {
        const std::size_t a = i;
        while (i < s.size() && !gpxx::is_space(s[i]) && s[i] != '>' && s[i] != '/' && s[i] != '=' && s[i] != '<') ++i;
        if (i == a || i - a > 200) return false;
        out.assign(s, a, i - a);
        return true;
    }

    void skip_space()
    {
        while (i < s.size() && gpxx::is_space(s[i])) ++i;
    }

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
                gpxx::decode_entities(s.data() + from, i - from, a.value, 256);
                attrs.push_back(std::move(a));
            }
            ++i;
        }
    }

    /* ---- the route under construction */

    void begin_rte()
    {
        in_rte = true;
        in_pt = false;
        cur = ParsedRoute();
        acc = StatsAcc();
        got_name = false;
        frozen = false;
        ++res.rte_total;
    }

    void begin_pt(const std::vector<Attr> &attrs)
    {
        in_pt = true;
        pt_has_lat = pt_has_lon = got_pt_name = got_ele = got_time = false;
        pt_name.clear();
        pt_ele.clear();
        pt_time.clear();
        for (const Attr &a : attrs) {
            const std::string n = gpxx::local_name(a.name);
            if (n == "lat" && !pt_has_lat) pt_has_lat = gpxx::parse_number(a.value, pt_lat);
            else if (n == "lon" && !pt_has_lon) pt_has_lon = gpxx::parse_number(a.value, pt_lon);
        }
    }

    void finish_pt()
    {
        in_pt = false;
        if (!pt_has_lat || !pt_has_lon || !valid_lat(pt_lat) || !valid_lon(pt_lon)) {
            ++cur.bad_points;
            return;
        }
        ++cur.points_total;
        if (opt.progress) opt.progress->fetch_add(1, std::memory_order_relaxed);
        if (frozen) return;
        if (cur.points_total > kRoutePointsMax) {
            frozen = true;
            cur.too_long = true;
            cur.route.pts.clear();
            cur.route.pts.shrink_to_fit();
            return;
        }
        RoutePoint p;
        p.lat = pt_lat;
        p.lon = pt_lon;
        p.name = clean_name(pt_name);
        double e = 0;
        if (gpxx::parse_number(pt_ele, e) && std::fabs(e) < 100000.0) {
            p.has_ele = true;
            p.ele = e;
        }
        std::int64_t t = 0;
        if (parse_gpx_time(pt_time, t)) {
            p.has_time = true;
            p.time = t;
        }
        acc.add(p);
        if (opt.keep_points) cur.route.pts.push_back(std::move(p));
    }

    void finish_rte()
    {
        in_rte = in_pt = false;
        cur.stats = acc.stats();
        if (cur.too_long) cur.stats.points = cur.points_total;   /* the numbers of a cut route are not the route's: the count only */
        if (static_cast<int>(res.routes.size()) >= kRoutesParseKeep) ++res.not_kept;
        else res.routes.push_back(std::move(cur));
        cur = ParsedRoute();
    }

    void begin_field(Field f, bool got)
    {
        field = Field::None;
        text.clear();
        if (!got) field = f;
    }

    void end_field()
    {
        if (field == Field::None) return;
        switch (field) {
        case Field::RouteName:
            cur.route.name = clean_name(text);
            got_name = true;
            break;
        case Field::Name:
            pt_name = text;
            got_pt_name = true;
            break;
        case Field::Ele:
            pt_ele = text;
            got_ele = true;
            break;
        case Field::Time:
            pt_time = text;
            got_time = true;
            break;
        case Field::None: break;
        }
        field = Field::None;
        text.clear();
    }

    bool on_start(const std::string &local, const std::vector<Attr> &attrs, std::size_t depth)
    {
        if (depth == 1) {
            if (local != "gpx") return fail(GpxError::NotGpx);
            root_seen = true;
            return true;
        }
        if (depth == 2) {
            if (local == "rte") begin_rte();
            else if (local == "wpt") ++res.wpt_count;
            else if (local == "trk") ++res.trk_count;
        } else if (depth == 3 && in_rte) {
            if (local == "name") begin_field(Field::RouteName, got_name);
            else if (local == "rtept") begin_pt(attrs);
        } else if (depth == 4 && in_pt) {
            if (local == "name") begin_field(Field::Name, got_pt_name);
            else if (local == "ele") begin_field(Field::Ele, got_ele);
            else if (local == "time") begin_field(Field::Time, got_time);
        }
        return true;
    }

    void on_end(const std::string &local, std::size_t depth)
    {
        if (depth == 1) {
            root_closed = true;
        } else if (depth == 2) {
            if (in_rte && local == "rte") finish_rte();
        } else if (depth == 3 && in_rte) {
            if (local == "name" && !in_pt) end_field();
            else if (local == "rtept" && in_pt) finish_pt();
        } else if (depth == 4 && in_pt) {
            end_field();
        }
    }

    bool start_tag(const std::string &q, const std::vector<Attr> &attrs, bool self_close)
    {
        if (root_closed) return fail(GpxError::Damaged);
        if (static_cast<int>(stack.size()) >= kGpxMaxDepth) return fail(GpxError::Damaged);
        const std::string local = gpxx::local_name(q);
        const std::size_t depth = stack.size() + 1;
        if (!on_start(local, attrs, depth)) return false;
        if (self_close) on_end(local, depth);
        else stack.push_back(q);
        return true;
    }

    bool end_tag(const std::string &q)
    {
        if (stack.empty() || stack.back() != q) return fail(GpxError::Damaged);
        const std::size_t depth = stack.size();
        stack.pop_back();
        on_end(gpxx::local_name(q), depth);
        return true;
    }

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
                if (!read_attrs(attrs, self_close)) return fail(root_seen || !stack.empty() ? GpxError::Damaged : GpxError::NotXml);
                if (!start_tag(q, attrs, self_close)) return false;
            }
        }
        if (!any_markup || !root_seen) return fail(any_markup ? GpxError::NotGpx : GpxError::NotXml);
        if (!stack.empty()) return fail(GpxError::Damaged); /* cut short */
        return true;
    }
};

} // namespace

RouteStats route_stats(const Route &r)
{
    StatsAcc a;
    for (const RoutePoint &p : r.pts) a.add(p);
    return a.stats();
}

RoutesGpxResult parse_routes_gpx(const std::string &text, const RoutesParseOptions &opt)
{
    if (opt.progress) opt.progress->store(0, std::memory_order_relaxed);
    if (text.size() > opt.max_bytes) {
        RoutesGpxResult r;
        r.error = RoutesFileError::TooBig;
        r.detail = GpxError::TooBig;
        return r;
    }
    Parser p(text, opt);
    p.run();
    if (p.res.ok() && p.res.rte_total == 0) {
        p.res.error = RoutesFileError::NoRoutes;
        p.res.routes.clear();
    }
    return std::move(p.res);
}

/* ------------------------------------------------------------------------------------------------ writer */

std::string routes_gpx_head()
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<gpx version=\"1.1\" creator=\"Deck Atlas\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n";
}

std::string routes_gpx_tail() { return "</gpx>\n"; }

std::string rtept_xml(const RoutePoint &p)
{
    char buf[128];
    std::snprintf(buf, sizeof buf, "    <rtept lat=\"%.6f\" lon=\"%.6f\">", p.lat, p.lon);
    std::string out = buf;
    if (p.has_ele) {
        std::snprintf(buf, sizeof buf, "<ele>%.1f</ele>", p.ele);
        out += buf;
    }
    if (p.has_time) {
        const std::string t = format_gpx_time(p.time);
        if (!t.empty()) out += "<time>" + t + "</time>";
    }
    if (!p.name.empty()) out += "<name>" + xml_escape(p.name) + "</name>";
    out += "</rtept>\n";
    return out;
}

std::string route_xml(const Route &r)
{
    std::string out = "  <rte>\n    <name>" + xml_escape(r.name) + "</name>\n";
    out.reserve(out.size() + r.pts.size() * 80 + 16);
    for (const RoutePoint &p : r.pts) out += rtept_xml(p);
    out += "  </rte>\n";
    return out;
}

std::string write_routes_gpx(const std::vector<Route> &routes)
{
    std::string out = routes_gpx_head();
    for (const Route &r : routes) out += route_xml(r);
    out += routes_gpx_tail();
    return out;
}

std::string write_route_gpx(const Route &r) { return routes_gpx_head() + route_xml(r) + routes_gpx_tail(); }

} // namespace atlas
