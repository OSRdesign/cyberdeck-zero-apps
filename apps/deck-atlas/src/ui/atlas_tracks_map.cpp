/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the lines on the map (0.6.0, phase B). The engine's map widget has no polyline layer (cp0_map.h has markers, the position dot and the
 * controls only), so the lines are drawn here, in the app's own layer over the map (the GPS layer, as the places' bubble and the position dot are): the shown saved
 * tracks in blue, 3 px with a white edge, and the recording in red, 5 px with the same edge (owner's ruling Q6). The polylines come from core/tracks_overlay.hpp
 * (projection, decimation, Douglas-Peucker, culling) and are kept for one view: they are made again only when the view or the points change. The points of a shown
 * saved track are read on the worker (a file of 100,000 points is 10 MB) and let go when the track is hidden.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "cp0_map_widget.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace atlasui {

namespace {

constexpr std::uint32_t kBlue = 0x1D4FD0;
constexpr std::uint32_t kRed = 0xE8302A;
constexpr std::uint32_t kStartGreen = 0x2F9E5A;
constexpr int kBluePx = 3, kRedPx = 5, kEdgePx = 3;   /* the edge adds 1.5 px on each side */
constexpr int kPointsKeptMax = 600000;                /* the points of every shown saved track together (memory of a 512 MB board) */

lv_color_t rgb(std::uint32_t c) { return lv_color_hex(c); }

void seg(lv_layer_t *layer, float x0, float y0, float x1, float y1, std::uint32_t c, int width)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = static_cast<lv_value_precise_t>(x0);
    d.p1.y = static_cast<lv_value_precise_t>(y0);
    d.p2.x = static_cast<lv_value_precise_t>(x1);
    d.p2.y = static_cast<lv_value_precise_t>(y1);
    d.color = rgb(c);
    d.opa = LV_OPA_COVER;
    d.width = width;
    d.round_start = d.round_end = 1;
    lv_draw_line(layer, &d);
}

void dot(lv_layer_t *layer, float cx, float cy, int r, std::uint32_t c)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = rgb(c);
    d.bg_opa = LV_OPA_COVER;
    d.radius = LV_RADIUS_CIRCLE;
    const int x = static_cast<int>(std::lround(cx)), y = static_cast<int>(std::lround(cy));
    const lv_area_t a = {x - r, y - r, x + r, y + r};
    lv_draw_rect(layer, &d, &a);
}

/* one pass of every polyline of a result: the edge pass in white under, the colour pass over (so a joint of the edge never covers the line) */
void polylines(lv_layer_t *layer, const atlas::OverlayResult &ov, int ox, int oy, std::uint32_t colour, int px, bool edge)
{
    const int w = edge ? px + kEdgePx : px;
    const std::uint32_t c = edge ? 0xFFFFFFu : colour;
    for (const atlas::OverlayLine &l : ov.lines) {
        if (l.pts.empty()) continue;
        if (l.pts.size() == 1) {
            dot(layer, static_cast<float>(ox) + l.pts[0].x, static_cast<float>(oy) + l.pts[0].y, std::max(1, w / 2), c);
            continue;
        }
        for (std::size_t i = 0; i + 1 < l.pts.size(); ++i) seg(layer, ox + l.pts[i].x, oy + l.pts[i].y, ox + l.pts[i + 1].x, oy + l.pts[i + 1].y, c, w);
    }
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the points of the shown tracks */

void AtlasApp::sync_shown_tracks()
{
    if (!trk_.store || !trk_.ready) return;
    std::set<std::string> want;
    for (const atlas::TrackInfo &i : trk_.store->list())
        if (i.points > 0 && track_is_shown(i.id)) want.insert(i.id);
    for (auto it = trk_.shown.begin(); it != trk_.shown.end();) {
        if (want.count(it->first)) ++it;
        else it = trk_.shown.erase(it);
    }
    for (const std::string &id : want)
        if (!trk_.shown.count(id)) load_shown_track(id);
}

void AtlasApp::load_shown_track(const std::string &id)
{
    if (!worker_) return;
    trk_.shown[id].loading = true;
    const std::string dir = trk_.dir;
    worker_->submit([this, id, dir]() -> Worker::Done {
        atlas::PosixTrackIo io;   /* the worker's own: the store is not thread safe, a read of one file needs nothing of it */
        atlas::TracksStore reader(dir, io);
        auto t = std::make_shared<atlas::Track>();
        const atlas::TrackResult r = reader.load_track(id, *t);
        return [this, id, t, r] {
            auto it = trk_.shown.find(id);
            if (it == trk_.shown.end()) return;   /* hidden or deleted meanwhile */
            it->second.loading = false;
            int total = t->point_count();
            for (const auto &kv : trk_.shown)
                if (kv.second.pts) total += kv.second.pts->point_count();
            if (r != atlas::TrackResult::Ok) {
                it->second.failed = true;
                notice(atlas::txt::kNoticeCannotShow, true);
            } else if (total > kPointsKeptMax) {
                it->second.failed = true;
                notice(atlas::txt::kNoticeBigShown, true);
            } else {
                it->second.pts = t;
                it->second.key.clear();
            }
            if (gps_layer_) lv_obj_invalidate(gps_layer_);
        };
    });
}

void AtlasApp::tracks_invalidate()
{
    for (auto &kv : trk_.shown) kv.second.key.clear();
    trk_.rec_key.clear();
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

/* ------------------------------------------------------------------------------------------------ drawing */

void AtlasApp::draw_tracks(lv_layer_t *layer, const lv_area_t &o)
{
    if (!map_) return;
    const bool rec = trk_.rec && trk_.rec->active() && trk_.rec->track().point_count() > 0;
    if (trk_.shown.empty() && !rec) return;
    double clat = 0, clon = 0;
    cp0_map_get_center(map_, &clat, &clon);
    atlas::OverlayView v;
    v.lat = clat;
    v.lon = clon;
    v.zoom = cp0_map_get_zoom(map_);
    v.scale = cp0_map_get_scale(map_) > 0 ? cp0_map_get_scale(map_) : 1.0f;
    v.w_px = w_;
    v.h_px = map_h_;
    char vk[96];
    std::snprintf(vk, sizeof vk, "%.6f,%.6f,%d,%.2f,%d,%d", clat, clon, v.zoom, static_cast<double>(v.scale), v.w_px, v.h_px);
    const int ox = o.x1, oy = o.y1;   /* the layer and the widget share their top left */
    const int sr = std::max(3, (kBluePx + kEdgePx) * 3 / 2);
    /* saved tracks, blue (newest drawn last) */
    for (auto &kv : trk_.shown) {
        ShownTrack &st = kv.second;
        if (!st.pts) continue;
        if (st.key != vk) {
            st.ov = atlas::overlay_track(*st.pts, v);
            st.key = vk;
        }
        polylines(layer, st.ov, ox, oy, kBlue, kBluePx, true);
        polylines(layer, st.ov, ox, oy, kBlue, kBluePx, false);
        if (st.ov.has_start && st.ov.start.x > -sr && st.ov.start.y > -sr && st.ov.start.x < w_ + sr && st.ov.start.y < map_h_ + sr) {
            dot(layer, static_cast<float>(ox) + st.ov.start.x, static_cast<float>(oy) + st.ov.start.y, sr, 0xFFFFFF);
            dot(layer, static_cast<float>(ox) + st.ov.start.x, static_cast<float>(oy) + st.ov.start.y, std::max(2, sr - 2), kStartGreen);
        }
    }
    /* the recording, red, over them */
    if (rec) {
        char rk[160];
        std::snprintf(rk, sizeof rk, "%s|%d", vk, trk_.rec->track().point_count());
        if (trk_.rec_key != rk) {
            trk_.rec_ov = atlas::overlay_track(trk_.rec->track(), v);
            trk_.rec_key = rk;
        }
        polylines(layer, trk_.rec_ov, ox, oy, kRed, kRedPx, true);
        polylines(layer, trk_.rec_ov, ox, oy, kRed, kRedPx, false);
        if (trk_.rec_ov.has_start && trk_.rec_ov.start.x > -sr && trk_.rec_ov.start.y > -sr && trk_.rec_ov.start.x < w_ + sr && trk_.rec_ov.start.y < map_h_ + sr) {
            dot(layer, static_cast<float>(ox) + trk_.rec_ov.start.x, static_cast<float>(oy) + trk_.rec_ov.start.y, sr + 1, 0xFFFFFF);
            dot(layer, static_cast<float>(ox) + trk_.rec_ov.start.x, static_cast<float>(oy) + trk_.rec_ov.start.y, std::max(2, sr - 1), kStartGreen);
        }
    }
}

} // namespace atlasui
