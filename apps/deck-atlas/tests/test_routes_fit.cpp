/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, Routes: fitting a route to a device's point limit (src/core/routes_fit.*). A route that fits comes back whole; a straight
 * line keeps its ends (and its named points) only; an L keeps its corner; a loop keeps its shape; 10,000 points come down to the limit
 * exactly, the same way twice; named points are never dropped and more of them than the limit is an error; the 200 km leg limit of
 * the device is never made by the fit; a route across 180 degrees is one piece.
 */
#include "check.hpp"
#include "routes_fit.hpp"

#include <cmath>

using namespace atlas;

namespace {

const double kPi = 3.14159265358979323846;

RoutePoint P(double lat, double lon, const std::string &name = std::string())
{
    RoutePoint p;
    p.lat = lat;
    p.lon = lon;
    p.name = name;
    return p;
}

bool all_legs_fit(const Route &r)
{
    for (std::size_t i = 1; i < r.pts.size(); ++i)
        if (device_leg_m(r.pts[i - 1], r.pts[i]) > kDevLegMaxM) return false;
    return true;
}

/* every kept point is the input's own, in order; first, last and named are among them */
void check_shape(const Route &in, const FitResult &f)
{
    CHECK(f.ok());
    CHECK_EQ(f.kept, static_cast<int>(f.kept_index.size()));
    CHECK_EQ(f.kept, f.route.size());
    CHECK_EQ(f.kept + f.dropped, in.size());
    CHECK_EQ(f.input, in.size());
    if (f.kept_index.empty()) return;
    CHECK_EQ(f.kept_index.front(), 0);
    CHECK_EQ(f.kept_index.back(), in.size() - 1);
    for (std::size_t k = 0; k < f.kept_index.size(); ++k) {
        if (k > 0) CHECK(f.kept_index[k] > f.kept_index[k - 1]);
        const RoutePoint &a = f.route.pts[k], &b = in.pts[static_cast<std::size_t>(f.kept_index[k])];
        CHECK(a.lat == b.lat && a.lon == b.lon && a.name == b.name);
    }
    int named_kept = 0;
    for (const RoutePoint &p : f.route.pts)
        if (p.named()) ++named_kept;
    CHECK_EQ(named_kept, named_points(in));
    CHECK_EQ(f.route.name, in.name);
    CHECK_NEAR(f.max_dev_m, fit_max_deviation_m(in, f.kept_index), 1e-9);
}

void fits_whole()
{
    Route r;
    r.name = "Short";
    for (int i = 0; i < 10; ++i) r.pts.push_back(P(12.3 + 0.001 * i, 65.4 + 0.0005 * (i % 3)));
    FitResult f = fit_route(r, 10);
    check_shape(r, f);
    CHECK_EQ(f.kept, 10);
    CHECK_EQ(f.dropped, 0);
    CHECK(!f.changed());
    CHECK_EQ(f.max_dev_m, 0.0);
    CHECK_EQ(f.worst_index, -1);
    CHECK_EQ(fit_route(r, 1000).kept, 10);
    /* the errors */
    Route one;
    one.pts.push_back(P(1, 1));
    CHECK(fit_route(one, 10).error == FitError::TooFewPoints);
    CHECK(fit_route(Route(), 10).error == FitError::TooFewPoints);
    CHECK(fit_route(r, 1).error == FitError::LimitTooSmall);
    CHECK(fit_route(r, 0).error == FitError::LimitTooSmall);
    CHECK(fit_route(r, -5).error == FitError::LimitTooSmall);
    /* two points always fit two */
    Route two;
    two.pts = {P(1, 1), P(1, 1.001)};
    CHECK_EQ(fit_route(two, 2).kept, 2);
}

void straight_line()
{
    /* 10,000 points on a meridian, 0.00005 degree apart (5.56 m, 55.6 km in all): the ends are enough */
    Route r;
    r.name = "Straight";
    for (int i = 0; i < 10000; ++i) r.pts.push_back(P(12.0 + 0.00005 * i, 65.4));
    FitResult f = fit_route(r, 1000);
    check_shape(r, f);
    CHECK_EQ(f.kept, 2);
    CHECK_EQ(f.dropped, 9998);
    CHECK(f.max_dev_m < 1e-6);
    /* with named points: those and the ends */
    r.pts[1234].name = "Bench";
    r.pts[5000].name = "Fountain";
    r.pts[9998].name = "Gate";
    f = fit_route(r, 1000);
    check_shape(r, f);
    CHECK_EQ(f.kept, 5);
    CHECK_EQ(f.required, 5);
    CHECK_EQ(f.named, 3);
    CHECK(f.kept_index[1] == 1234 && f.kept_index[2] == 5000 && f.kept_index[3] == 9998);
    /* a slanted line is straight on the plane too; noise under the floor (1 m) is not kept */
    Route s;
    for (int i = 0; i < 3000; ++i) s.pts.push_back(P(12.0 + 0.00002 * i, 65.4 + 0.00003 * i + (i % 2 ? 0.000004 : 0)));   /* about 0.43 m east */
    f = fit_route(s, 100);
    check_shape(s, f);
    CHECK_EQ(f.kept, 2);
    CHECK(f.max_dev_m <= kRouteFitFloorM);
    CHECK(f.max_dev_m > 0.1);
}

void corner()
{
    /* an L: 10 steps north, then 10 east; three points are the ends and the corner */
    Route r;
    for (int i = 0; i <= 10; ++i) r.pts.push_back(P(12.3 + 0.001 * i, 65.4));
    for (int i = 1; i <= 10; ++i) r.pts.push_back(P(12.31, 65.4 + 0.001 * i));
    FitResult f = fit_route(r, 3);
    check_shape(r, f);
    CHECK_EQ(f.kept, 3);
    CHECK_EQ(f.kept_index[1], 10);
    CHECK(f.max_dev_m < 1e-6);
    /* two points only: the corner is the farthest point from the line between the ends (about 777 m from it) */
    FitResult g = fit_route(r, 2);
    check_shape(r, g);
    CHECK_EQ(g.kept, 2);
    CHECK_EQ(g.worst_index, 10);
    const double side = 111.19 * 10;                                         /* 0.01 degree north, metres */
    const double east = side * std::cos(12.3 * kPi / 180.0);                 /* 0.01 degree east on the plane of lat0 */
    CHECK_NEAR(g.max_dev_m, side * east / std::sqrt(side * side + east * east), 2.0);
}

void loop()
{
    /* a circle of 400 points, 500 m across, back to its start (first == last) */
    Route r;
    r.name = "Loop";
    const double lat0 = 12.3, lon0 = 65.4, rad_m = 500;
    const double mlat = 6371008.8 * kPi / 180.0, mlon = mlat * std::cos(lat0 * kPi / 180.0);
    for (int i = 0; i <= 400; ++i) {
        const double a = 2 * kPi * i / 400.0;
        r.pts.push_back(P(lat0 + rad_m * std::sin(a) / mlat, lon0 + rad_m * (1 - std::cos(a)) / mlon));
    }
    CHECK_EQ(r.pts.front().lat, r.pts.back().lat);
    FitResult f = fit_route(r, 20);
    check_shape(r, f);
    CHECK_EQ(f.kept, 20);
    /* 19 chords round a circle: the sagitta is r (1 - cos(pi / 19)) = 6.8 m; the greedy cut stays within twice that */
    CHECK(f.max_dev_m > 3.0);
    CHECK(f.max_dev_m < 14.0);
    /* the far side of the loop is kept (the point opposite the start, 1000 m away, is the first one chosen) */
    bool far = false;
    for (int i : f.kept_index) far = far || i == 200;
    CHECK(far);
    /* more points, a smaller error */
    FitResult g = fit_route(r, 60);
    CHECK_EQ(g.kept, 60);
    CHECK(g.max_dev_m < f.max_dev_m);
}

void ten_thousand()
{
    /* a random walk of 10,000 points (fixed seed): every step 5 to 15 m in a wandering direction */
    Route r;
    r.name = "Wander";
    std::uint32_t seed = 7;
    auto rnd = [&]() {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) / 16777216.0;
    };
    double lat = 12.3, lon = 65.4, dir = 0;
    for (int i = 0; i < 10000; ++i) {
        r.pts.push_back(P(lat, lon, i % 997 == 500 ? "N" + std::to_string(i) : std::string()));
        dir += (rnd() - 0.5) * 1.2;
        const double step = 5 + 10 * rnd();
        lat += step * std::cos(dir) / 111195.0;
        lon += step * std::sin(dir) / (111195.0 * std::cos(lat * kPi / 180.0));
    }
    const int named = named_points(r);
    CHECK_EQ(named, 10);
    FitResult f = fit_route(r, kDevRoutePointsDefault);
    check_shape(r, f);
    CHECK_EQ(f.kept, kDevRoutePointsDefault);
    CHECK_EQ(f.dropped, 10000 - kDevRoutePointsDefault);
    CHECK(f.max_dev_m > kRouteFitFloorM);
    CHECK(f.worst_index > 0 && f.worst_index < 9999);
    /* the same input gives the same output */
    FitResult g = fit_route(r, kDevRoutePointsDefault);
    CHECK(g.kept_index == f.kept_index);
    CHECK_EQ(g.max_dev_m, f.max_dev_m);
    /* a smaller budget, a larger error; the 64-point limit of a route typed on the device's NMEA side for scale */
    FitResult h = fit_route(r, 64);
    check_shape(r, h);
    CHECK_EQ(h.kept, 64);
    CHECK(h.max_dev_m > f.max_dev_m);
    /* named points over the limit: the error, nothing kept */
    FitResult e = fit_route(r, 11);
    CHECK(e.error == FitError::TooManyNamed);
    CHECK_EQ(e.required, 12);
    CHECK_EQ(e.named, 10);
    CHECK(e.kept_index.empty() && e.route.pts.empty());
    CHECK_EQ(fit_route(r, 12).kept, 12);
}

void too_many_named()
{
    /* 10 points, 5 named in the middle: first + last + 5 = 7 required */
    Route r;
    for (int i = 0; i < 10; ++i) r.pts.push_back(P(12.3 + 0.001 * i, 65.4 + (i % 2) * 0.001, i >= 2 && i <= 6 ? "S" + std::to_string(i) : std::string()));
    CHECK(fit_route(r, 6).error == FitError::TooManyNamed);
    CHECK_EQ(fit_route(r, 6).required, 7);
    FitResult f = fit_route(r, 7);
    check_shape(r, f);
    CHECK_EQ(f.kept, 7);
    /* a named first or last point counts once */
    r.pts[0].name = "Start";
    r.pts[9].name = "End";
    CHECK_EQ(fit_route(r, 7).required, 7);
    CHECK_EQ(fit_route(r, 7).named, 7);
    /* all named: only a limit of all of them fits */
    for (RoutePoint &p : r.pts) p.name = "x";
    CHECK(fit_route(r, 9).error == FitError::TooManyNamed);
    CHECK_EQ(fit_route(r, 10).kept, 10);
}

void long_legs()
{
    /* 3000 points due north over 3 degrees (333.6 km): straight, but two points would make a leg the device refuses */
    Route r;
    for (int i = 0; i < 3000; ++i) r.pts.push_back(P(10.0 + 0.001 * i, 65.4));
    CHECK(device_leg_m(r.pts.front(), r.pts.back()) > kDevLegMaxM);
    FitResult f = fit_route(r, 100);
    check_shape(r, f);
    CHECK_EQ(f.kept, 3);
    CHECK(all_legs_fit(f.route));
    CHECK(f.kept_index[1] > 1300 && f.kept_index[1] < 1700);                 /* near the middle */
    /* over 9 degrees (1000 km): 6 legs of under 200 km */
    Route l;
    for (int i = 0; i < 9001; ++i) l.pts.push_back(P(0.0 + 0.001 * i, 30.0));
    FitResult g = fit_route(l, 100);
    check_shape(l, g);
    CHECK(all_legs_fit(g.route));
    CHECK(g.kept >= 6 && g.kept <= 9);
    /* a budget too small for the legs: the fit keeps what it may; the plan reports the long leg */
    FitResult h = fit_route(l, 3);
    CHECK(h.ok());
    CHECK_EQ(h.kept, 3);
    CHECK(!all_legs_fit(h.route));
    /* a leg already longer in the route cannot be split */
    Route jump;
    jump.pts = {P(0, 0), P(3, 0), P(3, 0.001)};
    FitResult j = fit_route(jump, 2);
    CHECK(!all_legs_fit(j.route));
    /* device_leg_m: the firmware's sphere, a little longer than the app's 6371 km one */
    const RoutePoint a = P(0, 0), b = P(1, 0);
    CHECK_NEAR(device_leg_m(a, b), 6371008.8 * kPi / 180.0, 1e-6);
    CHECK(device_leg_m(a, b) > leg_length_m(a, b));
}

void antimeridian()
{
    /* a straight line across 180 degrees east-west at the equator: one piece, the ends only */
    Route r;
    for (int i = 0; i <= 200; ++i) {
        double lon = 179.9 + 0.001 * i;
        if (lon > 180.0) lon -= 360.0;
        r.pts.push_back(P(0.0, lon));
    }
    FitResult f = fit_route(r, 50);
    check_shape(r, f);
    CHECK_EQ(f.kept, 2);
    CHECK(f.max_dev_m < 1e-3);
    /* a bend across it is kept */
    r.pts[100].lat = 0.01;
    f = fit_route(r, 50);
    check_shape(r, f);
    bool bend = false;
    for (int i : f.kept_index) bend = bend || i == 100;
    CHECK(bend);
}

} // namespace

void test_routes_fit()
{
    fits_whole();
    straight_line();
    corner();
    loop();
    ten_thousand();
    too_many_named();
    long_legs();
    antimeridian();
}
