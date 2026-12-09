/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas tests, GPX tracks: the overlay's polylines. Tracks are built from screen pixels of a known view, so the expected
 * output is the input: a straight run of 100,000 points is two vertices, a corner stays, a gap makes two lines, what is far outside
 * is not drawn, and every original point stays within the tolerance of the drawn line.
 */
#include "check.hpp"
#include "geo.hpp"
#include "tracks_overlay.hpp"

#include <cmath>

using namespace atlas;

namespace {

OverlayView view(float scale = 1.0f)
{
    OverlayView v;
    v.lat = 12.3;
    v.lon = 65.4;
    v.zoom = 15;
    v.scale = scale;
    v.w_px = 480;
    v.h_px = 320;
    return v;
}

/* the point at screen pixel (x, y) of the view */
TrackPoint at_px(const OverlayView &v, double x, double y)
{
    double cx, cy;
    to_world_px(v.lat, v.lon, v.zoom, cx, cy);
    const double s = v.scale;
    const double wx = cx - v.w_px / s / 2.0 + x / s, wy = cy - v.h_px / s / 2.0 + y / s;
    TrackPoint p;
    from_world_px(wx, wy, v.zoom, p.lat, p.lon);
    return p;
}

Track track_px(const OverlayView &v, std::vector<std::vector<std::pair<double, double>>> segs)
{
    Track t;
    for (auto &s : segs) {
        TrackSegment g;
        for (auto &q : s) g.pts.push_back(at_px(v, q.first, q.second));
        t.segs.push_back(g);
    }
    t.recompute();
    return t;
}

double dist_to_line(const OverlayPt &p, const std::vector<OverlayPt> &l)
{
    double best = 1e18;
    for (std::size_t i = 0; i + 1 < l.size(); ++i) {
        const double ax = l[i].x, ay = l[i].y, bx = l[i + 1].x, by = l[i + 1].y;
        const double dx = bx - ax, dy = by - ay;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 0 ? ((p.x - ax) * dx + (p.y - ay) * dy) / len2 : 0;
        t = std::fmax(0, std::fmin(1, t));
        const double qx = ax + t * dx - p.x, qy = ay + t * dy - p.y;
        best = std::fmin(best, std::sqrt(qx * qx + qy * qy));
    }
    return best;
}

void straight_and_corner()
{
    const OverlayView v = view();
    /* 100,000 points on a straight horizontal run: two vertices */
    std::vector<std::pair<double, double>> run;
    for (int i = 0; i <= 99999; ++i) run.push_back({20.0 + 400.0 * i / 99999.0, 100.0});
    Track t = track_px(v, {run});
    OverlayResult r = overlay_track(t, v);
    CHECK_EQ(r.source_points, 100000);
    CHECK_EQ(static_cast<int>(r.lines.size()), 1);
    CHECK_EQ(static_cast<int>(r.lines[0].pts.size()), 2);
    CHECK_NEAR(r.lines[0].pts[0].x, 20, 0.01);
    CHECK_NEAR(r.lines[0].pts[1].x, 420, 0.01);
    CHECK_NEAR(r.lines[0].pts[1].y, 100, 0.01);
    CHECK(r.has_start && r.has_end);
    CHECK_NEAR(r.start.x, 20, 0.01);
    CHECK_NEAR(r.end.x, 420, 0.01);
    CHECK_EQ(r.kept_points, 2);
    /* a corner stays */
    Track c = track_px(v, {{{50, 50}, {250, 50}, {250, 250}}});
    r = overlay_track(c, v);
    CHECK_EQ(static_cast<int>(r.lines.size()), 1);
    CHECK_EQ(static_cast<int>(r.lines[0].pts.size()), 3);
    CHECK_NEAR(r.lines[0].pts[1].x, 250, 0.01);
    CHECK_NEAR(r.lines[0].pts[1].y, 50, 0.01);
    /* the same at the display scale 2: the same track in the same pixels */
    const OverlayView v2 = view(2.0f);
    Track c2 = track_px(v2, {{{50, 50}, {250, 50}, {250, 250}}});
    r = overlay_track(c2, v2);
    CHECK_EQ(static_cast<int>(r.lines[0].pts.size()), 3);
    CHECK_NEAR(r.lines[0].pts[2].y, 250, 0.01);
}

void gaps_and_outside()
{
    const OverlayView v = view();
    /* two segments: two lines, nothing across the gap */
    Track t = track_px(v, {{{10, 10}, {100, 10}, {100, 100}}, {{300, 200}, {400, 200}, {400, 300}}});
    OverlayResult r = overlay_track(t, v);
    CHECK_EQ(static_cast<int>(r.lines.size()), 2);
    CHECK_EQ(r.kept_points, 6);
    CHECK_NEAR(r.lines[1].pts[0].x, 300, 0.01);
    /* a track elsewhere (its box misses the view): no line, but the start and end marks are still there */
    OverlayView far = v;
    far.lat = 40.0;
    OverlayResult o = overlay_track(t, far);
    CHECK_EQ(static_cast<int>(o.lines.size()), 0);
    CHECK(o.has_start && o.has_end);
    /* the middle of a run that leaves the view and comes back: the pieces wholly outside (beyond the margin) are not drawn */
    Track w = track_px(v, {{{100, 100}, {2000, 150}, {2100, 5000}, {300, 200}}});
    r = overlay_track(w, v);
    CHECK_EQ(static_cast<int>(r.lines.size()), 2);
    CHECK_EQ(static_cast<int>(r.lines[0].pts.size()), 2);   /* the piece that leaves */
    CHECK_EQ(static_cast<int>(r.lines[1].pts.size()), 2);   /* the piece that comes back */
    CHECK_NEAR(r.lines[1].pts[1].x, 300, 0.01);
    /* an empty track, a track of empty segments */
    Track e;
    CHECK_EQ(static_cast<int>(overlay_track(e, v).lines.size()), 0);
    CHECK(!overlay_track(e, v).has_start);
    e.segs.resize(2);
    CHECK_EQ(static_cast<int>(overlay_track(e, v).lines.size()), 0);
}

void dot_and_one_point()
{
    const OverlayView v = view();
    /* a track smaller than a pixel is a dot: one or two vertices at the same place */
    Track t = track_px(v, {{{200, 100}, {200.2, 100.1}, {200.1, 100.2}}});
    OverlayResult r = overlay_track(t, v);
    CHECK_EQ(static_cast<int>(r.lines.size()), 1);
    CHECK(r.lines[0].pts.size() >= 1 && r.lines[0].pts.size() <= 2);
    CHECK_NEAR(r.lines[0].pts[0].x, 200, 0.5);
    /* one point */
    Track one = track_px(v, {{{200, 100}}});
    r = overlay_track(one, v);
    CHECK_EQ(static_cast<int>(r.lines.size()), 1);
    CHECK_EQ(static_cast<int>(r.lines[0].pts.size()), 1);
    /* one point outside */
    Track out = track_px(v, {{{5000, 100}}});
    CHECK_EQ(static_cast<int>(overlay_track(out, v).lines.size()), 0);
}

void tolerance()
{
    const OverlayView v = view();
    /* a wavy track of 20,000 points: few vertices, and every original point within the tolerance (1 px plus the half pixel of the radial step) */
    std::vector<std::pair<double, double>> w;
    for (int i = 0; i < 20000; ++i) {
        const double x = 10.0 + 460.0 * i / 19999.0;
        w.push_back({x, 160.0 + 100.0 * std::sin(x / 25.0) + 0.3 * std::sin(i * 1.7)});
    }
    Track t = track_px(v, {w});
    OverlayResult r = overlay_track(t, v, 1.0);
    CHECK_EQ(static_cast<int>(r.lines.size()), 1);
    CHECK(r.kept_points > 30 && r.kept_points < 1500);
    double worst = 0;
    for (const TrackPoint &p : t.segs[0].pts) {
        double x, y, cx, cy;
        to_world_px(p.lat, p.lon, v.zoom, x, y);
        to_world_px(v.lat, v.lon, v.zoom, cx, cy);
        OverlayPt q;
        q.x = static_cast<float>(x - (cx - v.w_px / 2.0));
        q.y = static_cast<float>(y - (cy - v.h_px / 2.0));
        worst = std::fmax(worst, dist_to_line(q, r.lines[0].pts));
    }
    CHECK(worst <= 1.0 + 0.5 + 0.05);
    /* a looser tolerance keeps fewer vertices */
    OverlayResult r5 = overlay_track(t, v, 5.0);
    CHECK(r5.kept_points < r.kept_points);
    /* the first and last points are always kept */
    CHECK_NEAR(r.lines[0].pts.front().x, 10, 0.05);
    CHECK_NEAR(r.lines[0].pts.back().x, 470, 0.05);
    /* simplify_indexes on its own: the corner of an L stays, the middle of a line goes */
    std::vector<OverlayPt> l = {{0, 0}, {5, 0}, {10, 0}, {10, 10}};
    const std::vector<int> k = simplify_indexes(l, 0.5);
    CHECK_EQ(static_cast<int>(k.size()), 3);
    CHECK_EQ(k[1], 2);
    CHECK_EQ(static_cast<int>(simplify_indexes({}, 1).size()), 0);
    CHECK_EQ(static_cast<int>(simplify_indexes({{1, 1}}, 1).size()), 1);
}

} // namespace

void test_tracks_overlay()
{
    straight_and_corner();
    gaps_and_outside();
    dot_and_one_point();
    tolerance();
}
