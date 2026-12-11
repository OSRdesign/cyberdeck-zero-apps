/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase A): the reader and the writer of <rte>, <rtept> (with <name>, <ele> and <time>) and the route
 * <name>. A third reader next to the Places one (places_gpx.hpp, which keeps ignoring routes exactly as before: it only notes them)
 * and the tracks one (tracks_gpx.hpp, which only counts them); the XML helpers (numbers, entities, names) are shared through
 * gpx_xml.hpp and the same safety rules apply: nothing is expanded, depth and field sizes are limited, an unclosed or mismatched tag is
 * an error, never a throw, never a read outside the text.
 *
 * Read: the top-level <rte> elements of <gpx> (an <rte> deeper in the tree, e.g. inside <extensions>, is not a route); lat and lon of an
 * <rtept> are required (a number within +-90 and +-180, else the point is "bad" and skipped); its <name> (the place name rules), <ele>
 * and <time> are kept when valid, every other tag (desc, sym, extensions...) is dropped; waypoints and tracks are only counted. A route
 * with fewer than two points is kept as such (the import preview's "No points"); a route over kRoutePointsMax valid points is flagged
 * too_long and its points are dropped. File-level answers (as tracks): CannotRead (not GPX, damaged, cut short), TooBig (over 16 MB),
 * NoRoutes (no <rte> at all, e.g. waypoints or tracks only). The source text is never changed.
 *
 * Write: GPX 1.1, creator "Deck Atlas", one <rte> per route with its <name> and one <rtept> line per point (ele, time and name in the
 * schema's order when the point has them); no <desc>, no <extensions> (owner, 2026-12-10).
 */
#pragma once

#include "places_gpx.hpp"
#include "routes_model.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

constexpr int kRoutesParseKeep = 1000;       /* <rte> elements held at most when reading one file; the rest are only counted */

enum class RoutesFileError { None, CannotRead, TooBig, NoRoutes };

/* The numbers of a route, computed while reading (also when the points are not kept). */
struct RouteStats {
    int points = 0;
    int named = 0;
    double length_m = 0;
    bool has_box = false;
    Box box;
    double first_lat = 0, first_lon = 0, last_lat = 0, last_lon = 0;   /* valid when points > 0 */
    std::uint64_t shape = 0;                 /* FNV-1a of the positions at 1e-6 degree (what a file keeps): the import's "Already here" */
};
RouteStats route_stats(const Route &r);

struct ParsedRoute {
    Route route;                             /* name cleaned ("" when the file gave none); pts empty when points are not kept */
    RouteStats stats;
    int points_total = 0;                    /* valid points seen (also past the limit) */
    int bad_points = 0;                      /* <rtept> without a usable position */
    bool too_long = false;                   /* more than kRoutePointsMax valid points: the points were dropped */
    bool too_few() const { return points_total < kRoutePointsMin; }   /* "No points": not a route (0 or 1 point) */
};

struct RoutesGpxResult {
    RoutesFileError error = RoutesFileError::None;
    GpxError detail = GpxError::None;        /* the XML reason behind CannotRead / TooBig */
    std::vector<ParsedRoute> routes;         /* in file order, at most kRoutesParseKeep */
    int rte_total = 0;                       /* every top-level <rte> */
    int not_kept = 0;                        /* of those: beyond kRoutesParseKeep (counted, not held) */
    int wpt_count = 0;                       /* top-level <wpt> (ignored here) */
    int trk_count = 0;                       /* top-level <trk> (ignored) */
    bool ok() const { return error == RoutesFileError::None; }
};

struct RoutesParseOptions {
    bool keep_points = true;                 /* false: only the numbers (the list reads every file this way) */
    std::size_t max_bytes = kGpxMaxBytes;
    std::atomic<int> *progress = nullptr;    /* valid points read so far */
};

RoutesGpxResult parse_routes_gpx(const std::string &text, const RoutesParseOptions &opt = RoutesParseOptions());

/* ---------------------------------------------------------------------------------------------- the writer */

std::string routes_gpx_head();
std::string routes_gpx_tail();
/* one whole <rte> (a route without points is written with its name only) */
std::string route_xml(const Route &r);
/* one <rtept> line (indented as inside an <rte>) */
std::string rtept_xml(const RoutePoint &p);
std::string write_route_gpx(const Route &r);
std::string write_routes_gpx(const std::vector<Route> &routes);

} // namespace atlas
