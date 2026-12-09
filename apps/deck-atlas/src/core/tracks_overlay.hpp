/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the map overlay's data. overlay_track() turns a track into the polylines to draw for one view of the map:
 * screen pixels relative to the view's top left, one polyline per run of the track that can be seen (a segment break or a stretch far
 * outside the view starts a new polyline: never a line across a gap), simplified so that 100,000 points cost a few hundred drawn
 * vertices.
 *
 * Steps: the track's box against the view's box first (a track elsewhere costs nothing); every point of a segment to screen pixels
 * (Web Mercator, the display scale of geo.hpp); radial decimation (a point within tolerance of the last kept one is dropped: one linear
 * pass that also bounds the next step); Douglas-Peucker (iterative, no recursion) at `tolerance_px` (1 px: the line looks the same);
 * then the culling of the pieces that lie wholly outside the view plus a margin (a piece's bounding box against the view).
 * The first and last point of a segment are always kept. Drawing (colours, widths, the white edge) is the app's.
 */
#pragma once

#include "geo.hpp"
#include "tracks_model.hpp"

#include <vector>

namespace atlas {

struct OverlayView {
    double lat = 0, lon = 0;     /* the view's centre */
    int zoom = 0;
    float scale = 1.0f;          /* display scale: 1, 1.5, 2 */
    int w_px = 480, h_px = 320;  /* the map widget's size */
};

struct OverlayPt {
    float x = 0, y = 0;          /* pixels from the view's top left */
};

struct OverlayLine {
    std::vector<OverlayPt> pts;  /* at least one point; one point is a track that is a dot at this zoom */
};

struct OverlayResult {
    std::vector<OverlayLine> lines;
    bool has_start = false, has_end = false;   /* the track's first and last point, in pixels (even outside the view) */
    OverlayPt start, end;
    int source_points = 0;       /* points of the track looked at */
    int kept_points = 0;         /* vertices in `lines` */
};

constexpr double kOverlayMarginPx = 64.0;      /* pieces within this many pixels of the view are kept (a thick line with an edge reaches in) */

OverlayResult overlay_track(const Track &t, const OverlayView &v, double tolerance_px = 1.0);

/* Douglas-Peucker on a polyline of pixels; the indexes of the kept points, ascending (first and last always). Exposed for the tests. */
std::vector<int> simplify_indexes(const std::vector<OverlayPt> &p, double tolerance_px);

} // namespace atlas
