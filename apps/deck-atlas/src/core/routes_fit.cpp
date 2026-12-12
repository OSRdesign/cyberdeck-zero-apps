/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: fitting a route to a device's point limit (see routes_fit.hpp).
 */
#include "routes_fit.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace atlas {

namespace {

constexpr double kRad = 3.14159265358979323846 / 180.0;

struct XY {
    double x, y;
};

/* the plane of tools/navlink/gpx.py: lat0 = the first point; longitudes unwrapped so a route across 180 degrees stays in one piece */
std::vector<XY> project(const Route &r)
{
    std::vector<XY> out;
    out.reserve(r.pts.size());
    const double c = std::cos(r.pts[0].lat * kRad);
    double prev = r.pts[0].lon, lon = prev;
    for (const RoutePoint &p : r.pts) {
        double d = p.lon - prev;
        while (d > 180.0) d -= 360.0;
        while (d < -180.0) d += 360.0;
        lon += d;
        prev = p.lon;
        out.push_back(XY{lon * kRad * c * kDevEarthM, p.lat * kRad * kDevEarthM});
    }
    return out;
}

/* distance from p to the segment a-b (to a when a and b are one point: a loop's first and last) */
double seg_dist(const XY &p, const XY &a, const XY &b)
{
    const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    double t = 0;
    if (l2 > 0) t = std::max(0.0, std::min(1.0, ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2));
    const double ex = a.x + t * dx - p.x, ey = a.y + t * dy - p.y;
    return std::sqrt(ex * ex + ey * ey);
}

struct Seg {
    int a, b;          /* kept ends */
    int best;          /* the point to keep next */
    bool forced;       /* longer than the device's leg limit */
    double dev;        /* best's distance from a-b */
};

struct Lower {         /* priority_queue: forced first, then the larger distance, then the lower index */
    bool operator()(const Seg &l, const Seg &r) const
    {
        if (l.forced != r.forced) return !l.forced;
        if (l.dev != r.dev) return l.dev < r.dev;
        if (l.a != r.a) return l.a > r.a;
        return l.best > r.best;
    }
};

bool evaluate(const Route &r, const std::vector<XY> &xy, int a, int b, Seg &out)
{
    if (b - a < 2) return false;
    out.a = a;
    out.b = b;
    out.forced = device_leg_m(r.pts[static_cast<std::size_t>(a)], r.pts[static_cast<std::size_t>(b)]) > kDevLegMaxM;
    out.best = -1;
    out.dev = -1;
    if (out.forced) {
        /* the point nearest the middle: the longer of its two legs is the shortest */
        double best = 0;
        for (int i = a + 1; i < b; ++i) {
            const double m = std::max(device_leg_m(r.pts[static_cast<std::size_t>(a)], r.pts[static_cast<std::size_t>(i)]),
                                      device_leg_m(r.pts[static_cast<std::size_t>(i)], r.pts[static_cast<std::size_t>(b)]));
            if (out.best < 0 || m < best) {
                best = m;
                out.best = i;
            }
        }
        out.dev = seg_dist(xy[static_cast<std::size_t>(out.best)], xy[static_cast<std::size_t>(a)], xy[static_cast<std::size_t>(b)]);
        return true;
    }
    for (int i = a + 1; i < b; ++i) {
        const double d = seg_dist(xy[static_cast<std::size_t>(i)], xy[static_cast<std::size_t>(a)], xy[static_cast<std::size_t>(b)]);
        if (d > out.dev) {
            out.dev = d;
            out.best = i;
        }
    }
    return true;
}

} // namespace

double fit_max_deviation_m(const Route &r, const std::vector<int> &kept_index, int *worst)
{
    if (worst) *worst = -1;
    if (r.pts.size() < 2 || kept_index.size() < 2) return 0;
    const std::vector<XY> xy = project(r);
    double max_dev = -1;
    int w = -1;
    for (std::size_t k = 1; k < kept_index.size(); ++k) {
        const int a = kept_index[k - 1], b = kept_index[k];
        if (a < 0 || b <= a || b >= r.size()) return 0;
        for (int i = a + 1; i < b; ++i) {
            const double d = seg_dist(xy[static_cast<std::size_t>(i)], xy[static_cast<std::size_t>(a)], xy[static_cast<std::size_t>(b)]);
            if (d > max_dev) {
                max_dev = d;
                w = i;
            }
        }
    }
    if (worst) *worst = w;
    return max_dev < 0 ? 0 : max_dev;
}

FitResult fit_route(const Route &r, int max_points)
{
    FitResult res;
    const int n = r.size();
    res.input = n;
    res.route.name = r.name;
    res.named = named_points(r);
    if (n < 2) {
        res.error = FitError::TooFewPoints;
        return res;
    }
    std::vector<char> keep(static_cast<std::size_t>(n), 0);
    keep[0] = keep[static_cast<std::size_t>(n - 1)] = 1;
    for (int i = 0; i < n; ++i)
        if (r.pts[static_cast<std::size_t>(i)].named()) keep[static_cast<std::size_t>(i)] = 1;
    int count = 0;
    for (char k : keep) count += k;
    res.required = count;
    if (max_points < 2) {
        res.error = FitError::LimitTooSmall;
        return res;
    }
    if (count > max_points) {
        res.error = FitError::TooManyNamed;
        return res;
    }
    if (n <= max_points) {
        std::fill(keep.begin(), keep.end(), 1);
    } else {
        const std::vector<XY> xy = project(r);
        std::priority_queue<Seg, std::vector<Seg>, Lower> q;
        int prev = 0;
        for (int i = 1; i < n; ++i) {
            if (!keep[static_cast<std::size_t>(i)]) continue;
            Seg s;
            if (evaluate(r, xy, prev, i, s)) q.push(s);
            prev = i;
        }
        while (count < max_points && !q.empty()) {
            const Seg s = q.top();
            if (!s.forced && s.dev <= kRouteFitFloorM) break;   /* everything left is within the floor of the kept line */
            q.pop();
            keep[static_cast<std::size_t>(s.best)] = 1;
            ++count;
            Seg t;
            if (evaluate(r, xy, s.a, s.best, t)) q.push(t);
            if (evaluate(r, xy, s.best, s.b, t)) q.push(t);
        }
    }
    for (int i = 0; i < n; ++i)
        if (keep[static_cast<std::size_t>(i)]) {
            res.kept_index.push_back(i);
            res.route.pts.push_back(r.pts[static_cast<std::size_t>(i)]);
        }
    res.kept = static_cast<int>(res.kept_index.size());
    res.dropped = n - res.kept;
    res.max_dev_m = fit_max_deviation_m(r, res.kept_index, &res.worst_index);
    return res;
}

} // namespace atlas
