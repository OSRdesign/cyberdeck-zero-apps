/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the words and numbers of the Routes pages (see routes_page.hpp).
 */
#include "routes_page.hpp"

#include "format.hpp"
#include "places_model.hpp"
#include "places_text.hpp"
#include "tracks_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>

namespace atlas {

namespace {

std::string fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt(const char *f, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

const char *kDot = " \xC2\xB7 ";   /* " · " */

} // namespace

std::string route_distance(double m, Units u)
{
    if (!(m >= 0) || !std::isfinite(m)) return std::string();
    const double v = u == Units::Mi ? m / 1609.344 : m / 1000.0;
    const char *unit = u == Units::Mi ? "mi" : "km";
    if (v < 99.95) return fmt("%.1f %s", v, unit);
    return fmt("%.0f %s", v, unit);
}

std::string route_points_word(int n)
{
    n = std::max(0, n);
    return count_label(static_cast<std::uint64_t>(n)) + (n == 1 ? " point" : " points");
}

std::string route_made_date(const std::string &id)
{
    /* route-YYYYMMDD-HHMMSS[-n] */
    if (id.size() < 21 || id.compare(0, 6, "route-") != 0) return std::string();
    const std::string d = id.substr(6, 8);
    for (char c : d)
        if (c < '0' || c > '9') return std::string();
    if (id[14] != '-') return std::string();
    const int mo = std::atoi(d.substr(4, 2).c_str()), da = std::atoi(d.substr(6, 2).c_str());
    if (mo < 1 || mo > 12 || da < 1 || da > 31) return std::string();
    return d.substr(0, 4) + "-" + d.substr(4, 2) + "-" + d.substr(6, 2);
}

std::string route_count_text(int n) { return std::to_string(std::max(0, n)) + " of " + std::to_string(kRoutesMax) + " routes"; }

std::string route_on_gps(const RouteSent *sent, std::uint64_t shape_now)
{
    if (!sent || sent->date.size() != 8) return txt::kOnGpsNotSent;
    const std::string day = sent->date.substr(0, 4) + "-" + sent->date.substr(4, 2) + "-" + sent->date.substr(6, 2);
    std::string s = std::string(txt::kOnGpsSent) + " " + day;
    if (sent->shape != shape_now) s += std::string(", ") + txt::kOnGpsChanged;
    return s;
}

RouteListText route_list_text(const RouteInfo &i, bool shown, const std::string &on_gps, Units u)
{
    RouteListText t;
    t.label = std::string(shown ? txt::kMarkOn : txt::kMarkOff) + i.name;
    t.value = route_distance(i.length_m, u);
    const std::string made = route_made_date(i.id);
    t.detail_full = route_points_word(i.points) + kDot + t.value;
    if (!made.empty()) t.detail_full += kDot + std::string("made ") + made;
    t.detail_full += kDot + std::string("on the BLE GPS: ") + on_gps;
    t.detail_short = route_points_word(i.points) + kDot + t.value + kDot + on_gps;
    return t;
}

std::vector<RouteCardRow> route_card_rows(const RouteInfo &i, const std::string &on_gps, Units u)
{
    std::vector<RouteCardRow> rows;
    rows.push_back({txt::kCardLength, route_distance(i.length_m, u)});
    rows.push_back({txt::kCardPoints, count_label(static_cast<std::uint64_t>(std::max(0, i.points)))});
    rows.push_back({txt::kCardLegs, count_label(static_cast<std::uint64_t>(std::max(0, i.points - 1)))});
    rows.push_back({txt::kCardOnGps, on_gps});
    return rows;
}

std::vector<std::string> route_more_variants(bool keyboard)
{
    if (keyboard) return {txt::kMoreKeys, txt::kMoreKeysShort};
    return {txt::kMoreTouch, txt::kMoreTouchShort};
}

std::vector<std::string> route_hint_variants(bool keyboard)
{
    if (keyboard) return {txt::kHintKeys, txt::kHintKeysOpt};
    return {txt::kHintTouch, txt::kHintTouchShort};
}

std::string route_plate(const std::string &name, const Route &r, Units u)
{
    const std::string n = name.empty() ? std::string(txt::kNewRouteName) : name;
    return n + kDot + route_points_word(r.size()) + kDot + route_distance(route_length_m(r), u);
}

std::string route_point_label(const Route &r, int index, bool short_words)
{
    if (index < 0 || index >= r.size()) return std::string();
    const RoutePoint &p = r.pts[static_cast<std::size_t>(index)];
    return std::to_string(index + 1) + "  " + (p.named() ? p.name : std::string(short_words ? txt::kPointOnMapShort : txt::kPointOnMap));
}

std::vector<double> route_distances_so_far(const Route &r)
{
    std::vector<double> d;
    d.reserve(r.pts.size());
    double sum = 0;
    for (std::size_t i = 0; i < r.pts.size(); ++i) {
        if (i > 0) sum += leg_length_m(r.pts[i - 1], r.pts[i]);
        d.push_back(sum);
    }
    return d;
}

std::vector<std::string> route_points_footer(const Route &r, Units u, bool keyboard)
{
    const std::string base = route_points_word(r.size()) + kDot + route_distance(route_length_m(r), u);
    return {base + kDot + (keyboard ? txt::kHintPointsKeys : txt::kHintPointsTouch), base, route_points_word(r.size())};
}

std::string route_delete_title(const std::string &name)
{
    if (utf8_chars(name) > 22) return txt::kRtDeleteTitle;
    return "Delete " + name + "?";
}

std::string route_summary(const RouteInfo &i, Units u) { return route_points_word(i.points) + ", " + route_distance(i.length_m, u); }

std::vector<std::string> route_delete_lines(const RouteInfo &i, Units u)
{
    return {i.name, route_summary(i, u) + ".", txt::kRtDeleteText};
}

std::string routes_word(int n) { return std::to_string(n) + (n == 1 ? " route" : " routes"); }

std::string export_routes_done(int routes, const std::string &where, const std::vector<std::string> &files)
{
    const std::string f = files.empty() ? std::string() : files.front();
    if (files.size() > 1) return routes_word(routes) + " " + where + " as " + f + " and " + std::to_string(files.size() - 1) + " more.";
    return routes_word(routes) + " " + where + " as " + f + ".";
}

RouteImportText route_import_text(const RoutesImportPlan &plan, const RoutesGpxResult &file, const std::string &file_name, bool store_full)
{
    RouteImportText t;
    const int n = static_cast<int>(plan.add.size());
    t.can_import = n > 0;
    t.headline = n > 0 ? (n == 1 ? std::string("1 new route") : std::to_string(n) + " new routes") : std::string(txt::kNothingTitle);
    t.sub = "of " + routes_word(file.rte_total) + " in " + file_name;
    t.button = n > 0 ? "Import " + std::to_string(n) : std::string("Import 0");
    t.rows.push_back({txt::kPrevTracksNew, std::to_string(n)});
    if (plan.already_here > 0) t.rows.push_back({txt::kPrevTracksHere, std::to_string(plan.already_here)});
    if (plan.no_points > 0) t.rows.push_back({txt::kPrevTracksNoPoints, std::to_string(plan.no_points)});
    if (plan.too_long > 0) t.rows.push_back({txt::kPrevTracksLong, std::to_string(plan.too_long)});
    if (plan.over_limit > 0 || store_full) t.rows.push_back({txt::kPrevTracksOver, std::to_string(plan.over_limit)});
    return t;
}

std::vector<std::pair<std::string, std::string>> route_import_list(const RoutesGpxResult &file, const RoutesImportPlan &plan, Units u, int limit)
{
    /* the state of each route of the file, in the order the plan decided it: what was added is matched by name and point count, in order */
    std::vector<std::pair<std::string, std::string>> out;
    std::size_t next_add = 0;
    int here_left = plan.already_here;   /* an unmatched route before the last added one is "already here" (the room runs out only after the adds) */
    for (const ParsedRoute &p : file.routes) {
        if (static_cast<int>(out.size()) >= limit) break;
        std::string name = p.route.name.empty() ? std::string(txt::kRouteFallbackName) : p.route.name;
        std::string state;
        if (p.too_few()) state = txt::kPrevListEmpty;
        else if (p.too_long) state = txt::kPrevListLong;
        else if (next_add < plan.add.size() && plan.add[next_add].size() == p.points_total &&
                 (p.route.name.empty() || plan.add[next_add].name == p.route.name)) {
            name = plan.add[next_add].name;
            state = std::string(txt::kPrevListNew) + ", " + route_distance(p.stats.length_m, u);
            ++next_add;
        } else if (here_left > 0 && (next_add < plan.add.size() || plan.over_limit == 0)) {
            state = txt::kPrevListHere;
            --here_left;
        } else if (plan.over_limit > 0) {
            state = txt::kPrevListOver;
        } else {
            state = txt::kPrevListHere;
        }
        out.emplace_back(name, state);
    }
    return out;
}

std::string route_import_notice(int added, int skipped)
{
    std::string s = routes_word(added) + " imported";
    if (skipped > 0) s += ", " + std::to_string(skipped) + " skipped";
    return s;
}

std::string route_file_problem(const RoutesGpxResult &file)
{
    if (file.error == RoutesFileError::TooBig) return txt::kBigFileText;
    if (file.error == RoutesFileError::CannotRead) return txt::kBadFileText;
    if (file.wpt_count > 0 || file.trk_count > 0) return "It has no routes. Import its places and tracks from the Places or Tracks list.";
    return "It has no routes. Nothing was changed.";
}

} // namespace atlas
