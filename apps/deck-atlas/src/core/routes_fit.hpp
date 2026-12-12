/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase A): fitting a route to the points a device keeps. A route longer than the BLE GPS's per-route
 * limit (HELLO max_pts) is cut with Ramer-Douglas-Peucker on a local plane, as the T114 tools do (tools/navlink/gpx.py: x = lon * cos(lat0)
 * * R, y = lat * R, radians, lat0 the first point's latitude, R = 6 371 008.8 m), here in its "most important point first" form so the
 * result is the best route of at most N points:
 *
 *  - the first point, the last point and every named point are always kept (a named point is a place the user chose); more of them than
 *    N is an error ("Too many named points"), never a silent drop;
 *  - then the dropped point farthest from the kept line (the distance to the segment between the kept points around it) is kept, again
 *    and again, until N points are kept or every dropped point is within kRouteFitFloorM of the kept line;
 *  - a kept segment longer than the BLE GPS's 200 km leg limit (kDevLegMaxM, on the device's sphere) is split first, at the point nearest
 *    its middle, so the fit never makes a leg the device refuses (a leg already longer in the route stays: the plan reports it);
 *  - deterministic: equal distances go to the lower index; longitudes are unwrapped across 180 degrees.
 *
 * A route of N points or fewer comes back whole. The result says how many points were kept and dropped and the largest distance of a
 * dropped point from the kept line (metres, on the plane). Pure: no LVGL, no disk, no Bluetooth.
 */
#pragma once

#include "routes_model.hpp"

#include <vector>

namespace atlas {

enum class FitError { None, TooFewPoints, LimitTooSmall, TooManyNamed };

struct FitResult {
    FitError error = FitError::None;
    Route route;                     /* the kept points in order (names, positions, ele, time intact); the input's name */
    std::vector<int> kept_index;     /* the input index of each kept point */
    int input = 0;                   /* points in */
    int kept = 0, dropped = 0;
    int required = 0;                /* first + last + named (what cannot be dropped) */
    int named = 0;
    double max_dev_m = 0;            /* the farthest dropped point from the kept line */
    int worst_index = -1;            /* its input index (-1 when nothing was dropped) */
    bool ok() const { return error == FitError::None; }
    bool changed() const { return dropped > 0; }
};

/* At most max_points points of r (see above). TooFewPoints: r has fewer than 2; LimitTooSmall: max_points < 2; TooManyNamed: required >
 * max_points (route, kept_index stay empty; required and named say by how much). */
FitResult fit_route(const Route &r, int max_points);

/* The distance of every dropped point from the kept line, as fit_route measures it (tests and the preview). kept_index ascending, first
 * and last included. */
double fit_max_deviation_m(const Route &r, const std::vector<int> &kept_index, int *worst = nullptr);

} // namespace atlas
