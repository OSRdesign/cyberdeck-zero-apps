/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase A): the route model. A route is a name and an ordered list of points, each taken from a saved
 * place or from a tap on the map (a position, an optional name, an optional link to the place it came from); between two points is a
 * straight great-circle leg (places_geo.hpp, a sphere of 6371 km, the same numbers as tracks and places). Pure: no LVGL, no engine, no
 * disk, no Bluetooth.
 *
 * Here: the limits (every number of the Routes core in one place, each with the source it comes from), the lengths, the legs and the
 * box, the checks a route must pass, the name rules (Atlas keeps the whole name; what the BLE GPS gets is cut at a character boundary,
 * with a flag so the preview can say so; an empty name becomes "Route YYYY-MM-DD HH:MM"), and the edits the editor will need (add at the
 * end or at an index, remove, move up or down) with an undo of kRouteUndoDepth steps.
 */
#pragma once

#include "geo.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace atlas {

/* ------------------------------------------------------------------------------------------------ limits (one place) */

/* Atlas side */
constexpr int kRoutesMax = 100;                  /* routes in the Routes folder (owner decision for P5a: Atlas holds 100 routes) */
/* points of one route in Atlas: the largest per-route limit the NavLink spec names (docs/NAVLINK.md of the T114 firmware repository,
 * section 6.3, table "Storage": 5000 points per route on the ESP32 plan, 1000 on the T114). A route Atlas holds therefore fits every
 * device the spec describes after routes_fit cuts it to that device's own limit (HELLO max_pts). */
constexpr int kRoutePointsMax = 5000;
constexpr int kRoutePointsMin = 2;               /* a route needs two points: the firmware answers BAD_PARAM to an RT_BEGIN of fewer
                                                  * (lib/navlink/navlink.cpp rtBegin); NAVLINK.md 6.5 says the same of its NMEA
                                                  * routes ("a route needs at least two points") */
constexpr int kRouteUndoDepth = 50;              /* edits the editor can undo (decisions.md, "Routes, P5a, phase A"; an undo step is one
                                                  * inverse edit, a few dozen bytes, not a copy of the route) */
constexpr double kRouteFitFloorM = 1.0;          /* routes_fit: once every dropped point is within this of the kept line, no more points
                                                  * are kept (a GPS fix is good to a few metres; decisions.md "Routes, P5a, phase A") */
/* names in Atlas: the place name rules (place.hpp kNameMaxChars, 100 characters); a point's name is optional */

/* the device side (what NavLink lets a route carry; the BLE GPS may report smaller numbers in HELLO and then those count) */
constexpr std::size_t kDevRouteNameBytes = 24;   /* NAVLINK.md 5.4, route header: "name `str` at most 24 bytes" */
constexpr std::size_t kDevPointLabelBytes = 12;  /* NAVLINK.md 5.4, route point: "label | str | at most 12 bytes" */
constexpr int kDevRoutePointsDefault = 1000;     /* NAVLINK.md 6.3 "Points per route 1000" (T114), when HELLO's max_pts says 0 */
constexpr int kDevRoutesDefault = 16;            /* NAVLINK.md 6.3 "Routes 16" (T114), when HELLO's max_rt says 0 */
constexpr double kDevLegMaxM = 200000.0;         /* NAVLINK.md 5.5 and 6.1: "refuses a route with a leg over 200 km" (5.5) */
constexpr double kDevEarthM = 6371008.8;         /* NAVLINK.md 6.1: "earth (R = 6 371 008.8 m)", the device's sphere */
constexpr std::size_t kDevPointBytes = 21;       /* NAVLINK.md 6.3: "routes are fixed 21 byte point records" */
constexpr std::size_t kDevRouteOverheadBytes = 40; /* the firmware's worst-case header of a stored route in its free-space check
                                                  * (lib/navlink/navlink.cpp routeFits); the spec only says "Free-space checks
                                                  * before `RT_BEGIN`" (6.4) */
/* the wire format's own sizes (chunk of 24 points, record layout) are NavLink's and stay in navlink_codec.hpp; the route plan
 * (navlink_route_plan.cpp) ties its name and label sizes to the two above with static_assert */

/* ------------------------------------------------------------------------------------------------ the model */

struct RoutePoint {
    double lat = 0, lon = 0;                     /* degrees, within +-90 and +-180 */
    std::string name;                            /* optional ("" none); the place name rules */
    bool has_ele = false;
    double ele = 0;                              /* metres, from a GPX file (kept for its round trip; Atlas does not use it) */
    bool has_time = false;
    std::int64_t time = 0;                       /* UTC seconds, from a GPX file (kept for its round trip) */
    std::uint32_t place_id = 0;                  /* the place it was taken from, for this run only (Place::id is run-local); not
                                                  * written to a file: the file keeps the point's name and position */
    bool named() const { return !name.empty(); }
};

struct Route {
    std::string name;
    std::vector<RoutePoint> pts;
    int size() const { return static_cast<int>(pts.size()); }
};

/* metres along the great circle (places_geo.hpp) */
double leg_length_m(const RoutePoint &a, const RoutePoint &b);
/* the same on the device's sphere (kDevEarthM, haversine as NAVLINK.md 6.1): what its 200 km leg check measures */
double device_leg_m(const RoutePoint &a, const RoutePoint &b);
/* one entry per leg (size - 1 of them; none for fewer than 2 points) */
std::vector<double> route_legs_m(const Route &r);
double route_length_m(const Route &r);
/* west, south, east, north of the points; false for an empty route */
bool route_bbox(const Route &r, Box &out);
int named_points(const Route &r);

/* ------------------------------------------------------------------------------------------------ checks */

enum class RouteProblem { None, TooFewPoints, TooManyPoints, BadPosition, NoName };
struct RouteCheck {
    RouteProblem problem = RouteProblem::None;
    int index = -1;                              /* BadPosition: the first bad point */
    bool ok() const { return problem == RouteProblem::None; }
};
bool route_point_valid(const RoutePoint &p);     /* finite, lat within +-90, lon within +-180 */
/* What a stored route must be: kRoutePointsMin..kRoutePointsMax valid points and a name (after the name rules). */
RouteCheck check_route(const Route &r);

/* ------------------------------------------------------------------------------------------------ names */

/* the text rules of a route or point name: the place name rules (controls out, 1 to 100 characters), "" stays "" */
std::string clean_route_name(const std::string &s);
/* "Route 2026-12-10 14:32": the auto name of a route without a name. t is UTC; tz_offset_s is added first (UTC today, as tracks). */
std::string auto_route_name(std::int64_t t, int tz_offset_s = 0);
/* the cleaned name, or the auto name when nothing is left of it */
std::string route_name_or_auto(const std::string &name, std::int64_t t, int tz_offset_s = 0);

/* What a device keeps of a text: the first characters that fit max_bytes (cut at a character, never inside a UTF-8 sequence, trailing
 * blanks of the cut dropped), and whether anything was cut (the preview's notice). */
struct DeviceText {
    std::string text;
    bool cut = false;
    std::size_t bytes = 0;                       /* the whole text's size (the preview says "was 31 bytes") */
};
DeviceText device_text(const std::string &s, std::size_t max_bytes);
DeviceText device_route_name(const std::string &name);   /* kDevRouteNameBytes */
DeviceText device_point_label(const std::string &name);  /* kDevPointLabelBytes */

/* ------------------------------------------------------------------------------------------------ edits */

enum class EditResult { Ok, Full, BadIndex, BadPosition, Nothing };

/* The edits as plain functions on a route the caller owns (no state, no disk): */
EditResult route_add(Route &r, const RoutePoint &p);                       /* at the end; Full at kRoutePointsMax */
EditResult route_insert(Route &r, std::size_t at, const RoutePoint &p);    /* before index at (at == size: the end) */
EditResult route_remove(Route &r, std::size_t at);
EditResult route_move_up(Route &r, std::size_t at);                        /* swaps with the point before it; BadIndex for the first */
EditResult route_move_down(Route &r, std::size_t at);                      /* swaps with the point after it; BadIndex for the last */

/* The editor: a route and the undo of its last kRouteUndoDepth edits. An undo step is the inverse edit (insert for a remove, remove for
 * an add, the same swap for a move), so memory does not grow with the route's size. A refused edit leaves no step. */
class RouteEditor {
public:
    explicit RouteEditor(Route r = Route());
    const Route &route() const { return r_; }
    Route take() { return std::move(r_); }

    EditResult add(const RoutePoint &p);
    EditResult insert(std::size_t at, const RoutePoint &p);
    EditResult remove(std::size_t at);
    EditResult move_up(std::size_t at);
    EditResult move_down(std::size_t at);

    bool can_undo() const { return !undo_.empty(); }
    std::size_t undo_steps() const { return undo_.size(); }
    bool undo();                                 /* false: nothing to undo */
    bool changed() const { return edits_ != 0; } /* since it was made or mark_saved() */
    void mark_saved() { edits_ = 0; }

private:
    enum class Kind { Insert, Remove, Swap };    /* what the undo does */
    struct Step {
        Kind kind;
        std::size_t at;
        RoutePoint p;                            /* Insert: the point to put back */
    };
    void push(Step s);
    Route r_;
    std::deque<Step> undo_;
    long edits_ = 0;                             /* edits minus undos since the last save */
};

} // namespace atlas
