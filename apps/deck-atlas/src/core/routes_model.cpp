/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the model, its numbers, names and edits (see routes_model.hpp).
 */
#include "routes_model.hpp"

#include "place.hpp"
#include "places_geo.hpp"
#include "places_gpx.hpp"
#include "routes_text.hpp"

#include <algorithm>
#include <cmath>

namespace atlas {

double leg_length_m(const RoutePoint &a, const RoutePoint &b) { return distance_m(a.lat, a.lon, b.lat, b.lon); }

double device_leg_m(const RoutePoint &a, const RoutePoint &b)
{
    constexpr double kRad = 3.14159265358979323846 / 180.0;
    const double p1 = a.lat * kRad, p2 = b.lat * kRad, dp = p2 - p1, dl = (b.lon - a.lon) * kRad;
    const double h = std::sin(dp / 2) * std::sin(dp / 2) + std::cos(p1) * std::cos(p2) * std::sin(dl / 2) * std::sin(dl / 2);
    return 2.0 * kDevEarthM * std::atan2(std::sqrt(h), std::sqrt(std::fmax(0.0, 1.0 - h)));   /* the firmware's own form */
}

std::vector<double> route_legs_m(const Route &r)
{
    std::vector<double> legs;
    if (r.pts.size() < 2) return legs;
    legs.reserve(r.pts.size() - 1);
    for (std::size_t i = 1; i < r.pts.size(); ++i) legs.push_back(leg_length_m(r.pts[i - 1], r.pts[i]));
    return legs;
}

double route_length_m(const Route &r)
{
    double sum = 0;
    for (std::size_t i = 1; i < r.pts.size(); ++i) sum += leg_length_m(r.pts[i - 1], r.pts[i]);
    return sum;
}

bool route_bbox(const Route &r, Box &out)
{
    if (r.pts.empty()) return false;
    Box b;
    b.west = b.east = r.pts[0].lon;
    b.south = b.north = r.pts[0].lat;
    for (const RoutePoint &p : r.pts) {
        b.west = std::min(b.west, p.lon);
        b.east = std::max(b.east, p.lon);
        b.south = std::min(b.south, p.lat);
        b.north = std::max(b.north, p.lat);
    }
    out = b;
    return true;
}

int named_points(const Route &r)
{
    int n = 0;
    for (const RoutePoint &p : r.pts)
        if (p.named()) ++n;
    return n;
}

/* ------------------------------------------------------------------------------------------------ checks */

bool route_point_valid(const RoutePoint &p)
{
    return std::isfinite(p.lat) && std::isfinite(p.lon) && valid_lat(p.lat) && valid_lon(p.lon);
}

RouteCheck check_route(const Route &r)
{
    RouteCheck c;
    if (r.size() < kRoutePointsMin) {
        c.problem = RouteProblem::TooFewPoints;
        return c;
    }
    if (r.size() > kRoutePointsMax) {
        c.problem = RouteProblem::TooManyPoints;
        return c;
    }
    for (std::size_t i = 0; i < r.pts.size(); ++i)
        if (!route_point_valid(r.pts[i])) {
            c.problem = RouteProblem::BadPosition;
            c.index = static_cast<int>(i);
            return c;
        }
    if (clean_route_name(r.name).empty()) c.problem = RouteProblem::NoName;
    return c;
}

/* ------------------------------------------------------------------------------------------------ names */

std::string clean_route_name(const std::string &s) { return clean_name(s); }

std::string auto_route_name(std::int64_t t, int tz_offset_s)
{
    const std::string iso = format_gpx_time(t + tz_offset_s); /* 2026-12-10T14:32:03Z */
    if (iso.size() < 16) return txt::kRouteFallbackName;
    return std::string(txt::kRouteAutoPrefix) + " " + iso.substr(0, 10) + " " + iso.substr(11, 5);
}

std::string route_name_or_auto(const std::string &name, std::int64_t t, int tz_offset_s)
{
    const std::string n = clean_route_name(name);
    return n.empty() ? auto_route_name(t, tz_offset_s) : n;
}

DeviceText device_text(const std::string &s, std::size_t max_bytes)
{
    DeviceText d;
    d.bytes = s.size();
    if (s.size() <= max_bytes) {
        d.text = s;
        return d;
    }
    d.cut = true;
    std::size_t k = max_bytes;
    while (k > 0 && (static_cast<unsigned char>(s[k]) & 0xC0) == 0x80) --k;   /* never inside a UTF-8 sequence */
    while (k > 0 && s[k - 1] == ' ') --k;                                       /* no blank left at the end of the cut */
    d.text = s.substr(0, k);
    return d;
}

DeviceText device_route_name(const std::string &name) { return device_text(name, kDevRouteNameBytes); }
DeviceText device_point_label(const std::string &name) { return device_text(name, kDevPointLabelBytes); }

/* ------------------------------------------------------------------------------------------------ edits */

EditResult route_add(Route &r, const RoutePoint &p) { return route_insert(r, r.pts.size(), p); }

EditResult route_insert(Route &r, std::size_t at, const RoutePoint &p)
{
    if (at > r.pts.size()) return EditResult::BadIndex;
    if (!route_point_valid(p)) return EditResult::BadPosition;
    if (r.size() >= kRoutePointsMax) return EditResult::Full;
    r.pts.insert(r.pts.begin() + static_cast<std::ptrdiff_t>(at), p);
    return EditResult::Ok;
}

EditResult route_remove(Route &r, std::size_t at)
{
    if (at >= r.pts.size()) return EditResult::BadIndex;
    r.pts.erase(r.pts.begin() + static_cast<std::ptrdiff_t>(at));
    return EditResult::Ok;
}

EditResult route_move_up(Route &r, std::size_t at)
{
    if (at == 0 || at >= r.pts.size()) return EditResult::BadIndex;
    std::swap(r.pts[at - 1], r.pts[at]);
    return EditResult::Ok;
}

EditResult route_move_down(Route &r, std::size_t at)
{
    if (at + 1 >= r.pts.size()) return EditResult::BadIndex;
    std::swap(r.pts[at], r.pts[at + 1]);
    return EditResult::Ok;
}

RouteEditor::RouteEditor(Route r) : r_(std::move(r)) {}

void RouteEditor::push(Step s)
{
    undo_.push_back(std::move(s));
    while (undo_.size() > static_cast<std::size_t>(kRouteUndoDepth)) undo_.pop_front();
    ++edits_;
}

EditResult RouteEditor::add(const RoutePoint &p) { return insert(r_.pts.size(), p); }

EditResult RouteEditor::insert(std::size_t at, const RoutePoint &p)
{
    const EditResult e = route_insert(r_, at, p);
    if (e == EditResult::Ok) push(Step{Kind::Remove, at, RoutePoint()});
    return e;
}

EditResult RouteEditor::remove(std::size_t at)
{
    if (at >= r_.pts.size()) return EditResult::BadIndex;
    RoutePoint old = r_.pts[at];
    const EditResult e = route_remove(r_, at);
    if (e == EditResult::Ok) push(Step{Kind::Insert, at, std::move(old)});
    return e;
}

EditResult RouteEditor::move_up(std::size_t at)
{
    const EditResult e = route_move_up(r_, at);
    if (e == EditResult::Ok) push(Step{Kind::Swap, at - 1, RoutePoint()});   /* swapping at - 1 and at again undoes it */
    return e;
}

EditResult RouteEditor::move_down(std::size_t at)
{
    const EditResult e = route_move_down(r_, at);
    if (e == EditResult::Ok) push(Step{Kind::Swap, at, RoutePoint()});
    return e;
}

bool RouteEditor::undo()
{
    if (undo_.empty()) return false;
    Step s = std::move(undo_.back());
    undo_.pop_back();
    switch (s.kind) {
    case Kind::Remove:
        if (s.at < r_.pts.size()) r_.pts.erase(r_.pts.begin() + static_cast<std::ptrdiff_t>(s.at));
        break;
    case Kind::Insert:
        if (s.at <= r_.pts.size()) r_.pts.insert(r_.pts.begin() + static_cast<std::ptrdiff_t>(s.at), std::move(s.p));
        break;
    case Kind::Swap:
        if (s.at + 1 < r_.pts.size()) std::swap(r_.pts[s.at], r_.pts[s.at + 1]);
        break;
    }
    --edits_;
    return true;
}

} // namespace atlas
