/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the lines on the map (0.7.0, P5a phase B). The engine's map widget has no polyline layer, so a route is drawn in the app's own layer over the
 * map (the GPS layer, as the tracks are): magenta, 5 px, with a white edge (9 px under it), so it differs from the blue saved tracks and the red recording (the
 * design canvas's decision). Shown routes are read on the worker and drawn under the tracks; in the editor the route being edited is drawn instead of its saved
 * line, with numbered pins (the first and the last only when more than kPinsMax are in view) and the crosshair at the centre of the view. The polylines come from
 * core/tracks_overlay.hpp (projection, Douglas-Peucker, culling: a route is a track of one segment there) and are kept for one view.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "geo.hpp"
#include "routes_text.hpp"

#include "cp0_map_widget.h"
#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace atlasui {

namespace {

constexpr std::uint32_t kMagenta = 0xD946EF;
constexpr int kMagentaPx = 5, kRouteEdgePx = 4;   /* the white edge adds 2 px on each side: 9 px under 5 */
constexpr int kPinsMax = 60;                      /* numbered pins in view at most; beyond, the first and the last */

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

void disc(lv_layer_t *layer, float cx, float cy, int r, std::uint32_t fill, std::uint32_t border, int bw)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = rgb(fill);
    d.bg_opa = LV_OPA_COVER;
    d.radius = LV_RADIUS_CIRCLE;
    d.border_color = rgb(border);
    d.border_width = bw;
    d.border_opa = bw > 0 ? LV_OPA_COVER : LV_OPA_TRANSP;
    const int x = static_cast<int>(std::lround(cx)), y = static_cast<int>(std::lround(cy));
    const lv_area_t a = {x - r, y - r, x + r, y + r};
    lv_draw_rect(layer, &d, &a);
}

void ring(lv_layer_t *layer, float cx, float cy, int r, std::uint32_t c, int w)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.radius = LV_RADIUS_CIRCLE;
    d.border_color = rgb(c);
    d.border_width = w;
    d.border_opa = LV_OPA_COVER;
    const int x = static_cast<int>(std::lround(cx)), y = static_cast<int>(std::lround(cy));
    const lv_area_t a = {x - r, y - r, x + r, y + r};
    lv_draw_rect(layer, &d, &a);
}

void polylines(lv_layer_t *layer, const atlas::OverlayResult &ov, int ox, int oy, bool edge)
{
    const int w = edge ? kMagentaPx + kRouteEdgePx : kMagentaPx;
    const std::uint32_t c = edge ? 0xFFFFFFu : kMagenta;
    for (const atlas::OverlayLine &l : ov.lines) {
        if (l.pts.empty()) continue;
        if (l.pts.size() == 1) {
            disc(layer, static_cast<float>(ox) + l.pts[0].x, static_cast<float>(oy) + l.pts[0].y, std::max(1, w / 2), c, c, 0);
            continue;
        }
        for (std::size_t i = 0; i + 1 < l.pts.size(); ++i) seg(layer, ox + l.pts[i].x, oy + l.pts[i].y, ox + l.pts[i + 1].x, oy + l.pts[i + 1].y, c, w);
    }
}

std::shared_ptr<atlas::Track> as_track(const atlas::Route &r)
{
    auto t = std::make_shared<atlas::Track>();
    atlas::TrackSegment s;
    for (const atlas::RoutePoint &p : r.pts) {
        atlas::TrackPoint tp;
        tp.lat = p.lat;
        tp.lon = p.lon;
        s.pts.push_back(tp);
    }
    t->segs.push_back(std::move(s));
    t->recompute();
    return t;
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the points of the shown routes */

void AtlasApp::sync_shown_routes()
{
    if (!rte_.store || !rte_.ready) return;
    std::set<std::string> want;
    for (const atlas::RouteInfo &i : rte_.store->list())
        if (i.points > 0 && !i.too_long && route_is_shown(i.id)) want.insert(i.id);
    for (auto it = rte_.shown.begin(); it != rte_.shown.end();) {
        if (want.count(it->first)) ++it;
        else it = rte_.shown.erase(it);
    }
    for (const std::string &id : want)
        if (!rte_.shown.count(id)) load_shown_route(id);
}

void AtlasApp::load_shown_route(const std::string &id)
{
    if (!worker_) return;
    rte_.shown[id].loading = true;
    const std::string dir = rte_.dir;
    worker_->submit([this, id, dir]() -> Worker::Done {
        atlas::PosixTrackIo io;   /* the worker's own: the store is not thread safe, a read of one file needs nothing of it */
        atlas::RoutesStore reader(dir, io);
        atlas::Route r;
        const atlas::RouteResult res = reader.load_route(id, r);
        std::shared_ptr<atlas::Track> t = res == atlas::RouteResult::Ok ? as_track(r) : nullptr;
        return [this, id, t] {
            auto it = rte_.shown.find(id);
            if (it == rte_.shown.end()) return;   /* hidden or deleted meanwhile */
            it->second.loading = false;
            if (!t) {
                it->second.failed = true;
                notice(atlas::txt::kNoticeRtCannotShow, true);
            } else {
                it->second.pts = t;
                it->second.key.clear();
            }
            if (gps_layer_) lv_obj_invalidate(gps_layer_);
        };
    });
}

/* ------------------------------------------------------------------------------------------------ drawing */

void AtlasApp::draw_routes(lv_layer_t *layer, const lv_area_t &o)
{
    if (!map_) return;
    const bool editing = sub_ == Sub::RouteEdit && rte_.editor && rte_.edit_track;
    if (rte_.shown.empty() && !editing) return;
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
    for (auto &kv : rte_.shown) {
        if (editing && kv.first == rte_.edit_id) continue;   /* the editor draws its own */
        ShownTrack &st = kv.second;
        if (!st.pts) continue;
        if (st.key != vk) {
            st.ov = atlas::overlay_track(*st.pts, v);
            st.key = vk;
        }
        polylines(layer, st.ov, ox, oy, true);
        polylines(layer, st.ov, ox, oy, false);
    }
}

/* The route being edited, over the tracks: its line, its pins and the crosshair. */
void AtlasApp::draw_route_edit(lv_layer_t *layer, const lv_area_t &o)
{
    if (!map_ || sub_ != Sub::RouteEdit || !rte_.editor || !rte_.edit_track) return;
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
    const int ox = o.x1, oy = o.y1;
    const std::string ek = std::string(vk) + "|" + std::to_string(rte_.edit_ver);
    if (rte_.edit_key != ek) {
        rte_.edit_ov = atlas::overlay_track(*rte_.edit_track, v);
        rte_.edit_key = ek;
    }
    polylines(layer, rte_.edit_ov, ox, oy, true);
    polylines(layer, rte_.edit_ov, ox, oy, false);
    /* the pins: numbered when few are in view */
    const atlas::Route &r = rte_.editor->route();
    double cx = 0, cy = 0;
    atlas::to_world_px(clat, clon, v.zoom, cx, cy);
    const int pr = std::max(9, target_ / 5);   /* the canvas: 15 px at 640x480 */
    std::vector<std::pair<int, lv_point_t>> in_view;
    for (int i = 0; i < r.size(); ++i) {
        double px = 0, py = 0;
        atlas::to_world_px(r.pts[static_cast<std::size_t>(i)].lat, r.pts[static_cast<std::size_t>(i)].lon, v.zoom, px, py);
        const int sx = ox + static_cast<int>(std::lround(w_ / 2.0 + (px - cx) * v.scale));
        const int sy = oy + static_cast<int>(std::lround(map_h_ / 2.0 + (py - cy) * v.scale));
        if (sx < o.x1 - pr || sx > o.x2 + pr || sy < o.y1 - pr || sy > o.y2 + pr) continue;
        in_view.push_back({i, lv_point_t{sx, sy}});
    }
    const bool numbered = static_cast<int>(in_view.size()) <= kPinsMax;
    const lv_font_t *nf = fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_);
    for (const auto &pv : in_view) {
        const int i = pv.first;
        if (!numbered && i != 0 && i + 1 != r.size()) continue;
        disc(layer, static_cast<float>(pv.second.x), static_cast<float>(pv.second.y), pr, kMagenta, 0xFFFFFF, 3);
        const std::string n = std::to_string(i + 1);
        lv_point_t ts{0, 0};
        lv_text_get_size(&ts, n.c_str(), nf, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (ts.x > 2 * pr - 4) continue;   /* a number too wide for its pin is left out */
        lv_draw_label_dsc_t ld;
        lv_draw_label_dsc_init(&ld);
        ld.font = nf;
        ld.color = rgb(0xFFFFFF);
        ld.text = n.c_str();
        ld.text_local = 1;
        const int lx = pv.second.x - ts.x / 2, ly = pv.second.y - ts.y / 2;
        const lv_area_t la = {lx, ly, lx + ts.x + 2, ly + ts.y - 1};
        lv_draw_label(layer, &ld, &la);
    }
    /* the crosshair at the centre of the view: Add here takes this point */
    const float xc = static_cast<float>(ox) + w_ / 2.0f, yc = static_cast<float>(oy + map_top_) + view_h_ / 2.0f;   /* the layer starts map_top_ above the view */
    const int arm = std::max(12, target_ / 2), gap = std::max(5, target_ / 7), lw = 3;
    for (const std::uint32_t c : {0x000000u, 0xFFFFFFu}) {   /* a dark halo under the white, so the cross reads on a light map too */
        const int w = c == 0 ? lw + 2 : lw;
        seg(layer, xc - arm, yc, xc - gap, yc, c, w);
        seg(layer, xc + gap, yc, xc + arm, yc, c, w);
        seg(layer, xc, yc - arm, xc, yc - gap, c, w);
        seg(layer, xc, yc + gap, xc, yc + arm, c, w);
        ring(layer, xc, yc, gap, c, w);
    }
}

} // namespace atlasui
