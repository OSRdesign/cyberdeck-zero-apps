/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the overlay's polylines (see tracks_overlay.hpp).
 */
#include "tracks_overlay.hpp"

#include <algorithm>
#include <cmath>

namespace atlas {

namespace {

struct P {
    double x, y;
};

double seg_dist2(const P &p, const P &a, const P &b)
{
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0;
    t = std::clamp(t, 0.0, 1.0);
    const double qx = a.x + t * dx - p.x, qy = a.y + t * dy - p.y;
    return qx * qx + qy * qy;
}

std::vector<int> dp(const std::vector<P> &p, double tol)
{
    const int n = static_cast<int>(p.size());
    std::vector<int> out;
    if (n == 0) return out;
    if (n <= 2) {
        for (int i = 0; i < n; ++i) out.push_back(i);
        return out;
    }
    std::vector<char> keep(static_cast<std::size_t>(n), 0);
    keep[0] = keep[static_cast<std::size_t>(n - 1)] = 1;
    const double tol2 = tol * tol;
    std::vector<std::pair<int, int>> stack;
    stack.emplace_back(0, n - 1);
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        if (b - a < 2) continue;
        double best = -1;
        int bi = -1;
        for (int i = a + 1; i < b; ++i) {
            const double d = seg_dist2(p[static_cast<std::size_t>(i)], p[static_cast<std::size_t>(a)], p[static_cast<std::size_t>(b)]);
            if (d > best) {
                best = d;
                bi = i;
            }
        }
        if (best > tol2 && bi > 0) {
            keep[static_cast<std::size_t>(bi)] = 1;
            stack.emplace_back(a, bi);
            stack.emplace_back(bi, b);
        }
    }
    for (int i = 0; i < n; ++i)
        if (keep[static_cast<std::size_t>(i)]) out.push_back(i);
    return out;
}

} // namespace

std::vector<int> simplify_indexes(const std::vector<OverlayPt> &pts, double tolerance_px)
{
    std::vector<P> p;
    p.reserve(pts.size());
    for (const OverlayPt &q : pts) p.push_back({q.x, q.y});
    return dp(p, tolerance_px);
}

OverlayResult overlay_track(const Track &t, const OverlayView &v, double tol)
{
    OverlayResult res;
    const double scale = v.scale > 0 ? v.scale : 1.0;
    if (tol < 0.25) tol = 0.25;
    /* the view's centre in world pixels */
    double cx, cy;
    to_world_px(v.lat, v.lon, v.zoom, cx, cy);
    const double ox = cx - v.w_px / scale / 2.0, oy = cy - v.h_px / scale / 2.0;
    auto to_screen = [&](const TrackPoint &p) {
        double x, y;
        to_world_px(p.lat, p.lon, v.zoom, x, y);
        return P{(x - ox) * scale, (y - oy) * scale};
    };
    /* the start and the end marks, whatever the box says */
    const TrackPoint *first = nullptr, *last = nullptr;
    for (const TrackSegment &s : t.segs) {
        if (s.pts.empty()) continue;
        if (!first) first = &s.pts.front();
        last = &s.pts.back();
    }
    if (!first) return res;
    {
        const P a = to_screen(*first), b = to_screen(*last);
        res.has_start = res.has_end = true;
        res.start = {static_cast<float>(a.x), static_cast<float>(a.y)};
        res.end = {static_cast<float>(b.x), static_cast<float>(b.y)};
    }
    res.source_points = t.point_count();
    /* the track's box against the view's (grown by the margin, in degrees at this zoom: cheap and slightly generous) */
    Box vb = view_box(v.lat, v.lon, v.zoom, v.w_px + static_cast<int>(2 * kOverlayMarginPx), v.h_px + static_cast<int>(2 * kOverlayMarginPx), v.scale);
    if (t.stats.has_box && !box_intersects(t.stats.box, vb)) return res;

    const double minx = -kOverlayMarginPx, miny = -kOverlayMarginPx, maxx = v.w_px + kOverlayMarginPx, maxy = v.h_px + kOverlayMarginPx;
    for (const TrackSegment &seg : t.segs) {
        if (seg.pts.empty()) continue;
        /* project, with the radial decimation (the last point of the segment is always kept) */
        std::vector<P> pr;
        pr.reserve(std::min<std::size_t>(seg.pts.size(), 4096));
        const double r2 = (tol * 0.5) * (tol * 0.5);
        for (std::size_t i = 0; i < seg.pts.size(); ++i) {
            const P q = to_screen(seg.pts[i]);
            if (!std::isfinite(q.x) || !std::isfinite(q.y)) continue;
            if (!pr.empty() && i + 1 < seg.pts.size()) {
                const double dx = q.x - pr.back().x, dy = q.y - pr.back().y;
                if (dx * dx + dy * dy < r2) continue;
            }
            pr.push_back(q);
        }
        if (pr.empty()) continue;
        const std::vector<int> keep = dp(pr, tol);
        /* the pieces, culled by their bounding boxes */
        OverlayLine cur;
        auto flush = [&]() {
            if (!cur.pts.empty()) {
                res.kept_points += static_cast<int>(cur.pts.size());
                res.lines.push_back(std::move(cur));
            }
            cur = OverlayLine();
        };
        auto push = [&](const P &q) { cur.pts.push_back({static_cast<float>(std::clamp(q.x, -1e7, 1e7)), static_cast<float>(std::clamp(q.y, -1e7, 1e7))}); };
        if (keep.size() == 1) {
            const P &q = pr[static_cast<std::size_t>(keep[0])];
            if (q.x >= minx && q.x <= maxx && q.y >= miny && q.y <= maxy) {
                push(q);
                flush();
            }
            continue;
        }
        for (std::size_t k = 0; k + 1 < keep.size(); ++k) {
            const P &a = pr[static_cast<std::size_t>(keep[k])], &b = pr[static_cast<std::size_t>(keep[k + 1])];
            const bool outside = std::max(a.x, b.x) < minx || std::min(a.x, b.x) > maxx || std::max(a.y, b.y) < miny || std::min(a.y, b.y) > maxy;
            if (outside) {
                flush();
                continue;
            }
            if (cur.pts.empty()) push(a);
            push(b);
        }
        flush();
    }
    return res;
}

} // namespace atlas
