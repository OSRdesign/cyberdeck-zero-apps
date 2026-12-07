/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: the places on the map (see atlas_app.hpp, core/places_model.hpp). The engine's marker layer
 * (cp0_map_add_markers: 2000 markers, 31 byte labels, the pin kind WAYPOINT, a grown pin for the selected one) draws the markers;
 * what the engine cannot do is done here, in the app's own layer over the map (the GPS layer): the bubble of the selected
 * place (name, distance and direction; a tap on it opens the place), the hold ring, the crosshair of "Add at map centre". The
 * engine has no zoom rule of this kind, no tap on a marker and no bubble, so: below zoom 14 the markers become the engine's
 * small dots (the kind is swapped), the names are switched off with the engine's label zoom when more than 30 places are in
 * view, and a tap is found by projecting the places with the same Web Mercator numbers the position dot uses. The Menu button
 * is the third plate of the map's controls, drawn like the follow button.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "format.hpp"

#include "cp0_map_widget.h"
#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace atlasui {

namespace {

constexpr std::uint32_t kPlateRgb = 0x2B2B2B;
constexpr std::uint32_t kCrossRgb = 0xC0392B;

lv_color_t rgb(std::uint32_t c) { return lv_color_hex(c); }

void fill_r(lv_layer_t *layer, const lv_area_t &a, std::uint32_t c, lv_opa_t opa, int radius)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = rgb(c);
    d.bg_opa = opa;
    d.radius = radius;
    lv_draw_rect(layer, &d, &a);
}

void ring_r(lv_layer_t *layer, const lv_area_t &a, std::uint32_t c, lv_opa_t opa, int width, int radius)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_TRANSP;
    d.border_color = rgb(c);
    d.border_opa = opa;
    d.border_width = width;
    d.radius = radius;
    lv_draw_rect(layer, &d, &a);
}

void line_r(lv_layer_t *layer, double x0, double y0, double x1, double y1, std::uint32_t c, int width)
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

lv_area_t square_r(double cx, double cy, int r)
{
    const int x = static_cast<int>(std::lround(cx)), y = static_cast<int>(std::lround(cy));
    return lv_area_t{x - r, y - r, x + r, y + r};
}

int text_width(const lv_font_t *font, const std::string &s)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, s.c_str(), font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

/* the text cut with dots so that it is at most max_w px wide */
std::string fit_width(const lv_font_t *font, const std::string &s, int max_w)
{
    if (text_width(font, s) <= max_w) return s;
    std::size_t bytes = s.size();
    while (bytes > 4) {
        bytes = bytes > 8 ? bytes - 2 : bytes - 1;
        const std::string t = atlas::cut_dots(s, bytes);
        if (text_width(font, t) <= max_w) return t;
    }
    return "...";
}

void label_at(lv_layer_t *layer, const lv_font_t *font, const std::string &s, int x, int y, std::uint32_t c)
{
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = s.c_str();
    d.text_local = 1;
    d.font = font;
    d.color = rgb(c);
    const lv_area_t a = {x, y, x + text_width(font, s) + 2, y + lv_font_get_line_height(font) - 1};
    lv_draw_label(layer, &d, &a);
}

} // namespace

/* ------------------------------------------------------------------------------------------------ projection */

bool AtlasApp::marker_screen(const atlas::Place &p, double &sx, double &sy) const
{
    if (!map_) return false;
    double clat = 0, clon = 0;
    cp0_map_get_center(map_, &clat, &clon);
    const int zoom = cp0_map_get_zoom(map_);
    const double scale = cp0_map_get_scale(map_) > 0 ? cp0_map_get_scale(map_) : 1.0;
    double cx = 0, cy = 0, px = 0, py = 0;
    atlas::to_world_px(clat, clon, zoom, cx, cy);
    atlas::to_world_px(p.lat, p.lon, zoom, px, py);
    lv_area_t o;
    lv_obj_get_coords(map_, &o);
    sx = o.x1 + w_ / 2.0 + (px - cx) * scale;
    sy = o.y1 + map_h_ / 2.0 + (py - cy) * scale;
    return true;
}

bool AtlasApp::screen_to_latlon(double sx, double sy, double &lat, double &lon) const
{
    if (!map_) return false;
    double clat = 0, clon = 0;
    cp0_map_get_center(map_, &clat, &clon);
    const int zoom = cp0_map_get_zoom(map_);
    const double scale = cp0_map_get_scale(map_) > 0 ? cp0_map_get_scale(map_) : 1.0;
    double cx = 0, cy = 0;
    atlas::to_world_px(clat, clon, zoom, cx, cy);
    lv_area_t o;
    lv_obj_get_coords(map_, &o);
    atlas::from_world_px(cx + (sx - (o.x1 + w_ / 2.0)) / scale, cy + (sy - (o.y1 + map_h_ / 2.0)) / scale, zoom, lat, lon);
    return true;
}

/* ------------------------------------------------------------------------------------------------ the marker layer */

void AtlasApp::build_markers()
{
    if (!map_) return;
    markers_ = cp0_map_add_markers(map_, "places");
    if (markers_) cp0_map_markers_label_zoom(markers_, CP0_MAP_LABEL_ZOOM);
}

void AtlasApp::sync_markers(bool force)
{
    if (!markers_ || !places_ || !places_ready_) return;
    (void)force;
    const std::vector<atlas::Place> &ps = places_->places();
    const std::size_t n = std::min<std::size_t>(ps.size(), CP0_MAP_MARKERS_MAX);
    marker_buf_.assign(n, cp0_map_marker_t{});
    marker_ids_.assign(n, 0);
    /* the zoom rule: dots below zoom 14, names while at most 30 places are in view */
    if (!marker_style_set_) {
        marker_style_ = atlas::MarkerStyle{};
        marker_style_set_ = true;
        double lat = 0, lon = 0;
        visible_center(lat, lon);
        const int zoom = cp0_map_get_zoom(map_);
        const atlas::Box box = atlas::view_box(lat, lon, zoom, w_, view_h_, cp0_map_get_scale(map_));
        marker_style_ = atlas::marker_style(zoom, atlas::count_in_box(ps, box));
    }
    int sel = -1;
    for (std::size_t i = 0; i < n; ++i) {
        cp0_map_marker_t &m = marker_buf_[i];
        m.lat = ps[i].lat;
        m.lon = ps[i].lon;
        m.kind = marker_style_.dots ? CP0_MAP_MARKER_GENERIC : CP0_MAP_MARKER_WAYPOINT;
        marker_ids_[i] = ps[i].id;
        if (ps[i].id == sel_id_) {
            sel = static_cast<int>(i);
            m.label[0] = '\0';   /* the bubble says the name */
        } else {
            const std::string l = atlas::marker_label(ps[i].name);
            std::strncpy(m.label, l.c_str(), sizeof m.label - 1);
            m.label[sizeof m.label - 1] = '\0';
        }
    }
    cp0_map_markers_set(markers_, marker_buf_.data(), static_cast<int>(n));
    cp0_map_markers_select(markers_, sel);
    cp0_map_markers_label_zoom(markers_, marker_style_.labels ? CP0_MAP_LABEL_ZOOM : 99);
    if (map_) lv_obj_invalidate(map_);
}

void AtlasApp::update_marker_style(bool force)
{
    if (!markers_ || !map_ || !places_ || !places_ready_) return;
    double lat = 0, lon = 0;
    visible_center(lat, lon);
    const int zoom = cp0_map_get_zoom(map_);
    const atlas::Box box = atlas::view_box(lat, lon, zoom, w_, view_h_, cp0_map_get_scale(map_));
    const atlas::MarkerStyle st = atlas::marker_style(zoom, atlas::count_in_box(places_->places(), box));
    if (!force && marker_style_set_ && st.dots == marker_style_.dots && st.labels == marker_style_.labels) return;
    marker_style_ = st;
    marker_style_set_ = true;
    sync_markers(true);
}

void AtlasApp::select_marker(std::uint32_t id, bool centre)
{
    sel_id_ = id;
    if (id == 0 || !centre) stepping_ = false;
    if (centre && id) {
        if (const atlas::Place *p = places_->find(id)) set_visible_center(p->lat, p->lon);
    }
    sync_markers(true);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

void AtlasApp::step_selection(int dir)
{
    if (!places_ready_ || places_->size() == 0) return;
    /* "around the map centre": the places by distance from where the stepping began (selecting recentres the map, so the origin is kept until the selection is cleared) */
    if (!stepping_ || sel_id_ == 0) {
        visible_center(step_lat_, step_lon_);
        stepping_ = true;
    }
    const std::vector<int> order = atlas::sort_order(places_->places(), atlas::SortMode::Nearest, true, step_lat_, step_lon_);
    int pos = -1;
    for (std::size_t i = 0; i < order.size(); ++i)
        if (places_->places()[static_cast<std::size_t>(order[i])].id == sel_id_) pos = static_cast<int>(i);
    const int n = static_cast<int>(order.size());
    const int next = pos < 0 ? (dir > 0 ? 0 : n - 1) : ((pos + dir) % n + n) % n;
    select_marker(places_->places()[static_cast<std::size_t>(order[static_cast<std::size_t>(next)])].id, true);
}

/* ------------------------------------------------------------------------------------------------ the bubble, the ring, the crosshair */

void AtlasApp::draw_marker_extras(lv_layer_t *layer, const lv_area_t &o)
{
    bubble_area_ = lv_area_t{0, 0, -1, -1};
    if (!map_ || !places_ || !places_ready_) return;
    const int r = std::max(4, target_ / 9);
    /* the crosshair of "Add at map centre" while its dialog is open */
    if (cross_on_) {
        atlas::Place c;
        c.lat = cross_lat_;
        c.lon = cross_lon_;
        double sx = 0, sy = 0;
        if (marker_screen(c, sx, sy)) {
            const int cr = std::max(8, target_ / 4), w = std::max(2, target_ / 14);
            ring_r(layer, square_r(sx, sy, cr), kCrossRgb, LV_OPA_COVER, w, LV_RADIUS_CIRCLE);
            line_r(layer, sx, sy - cr * 2, sx, sy - cr, kCrossRgb, w);
            line_r(layer, sx, sy + cr, sx, sy + cr * 2, kCrossRgb, w);
            line_r(layer, sx - cr * 2, sy, sx - cr, sy, kCrossRgb, w);
            line_r(layer, sx + cr, sy, sx + cr * 2, sy, kCrossRgb, w);
        }
    }
    if (const atlas::Place *p = sel_id_ ? places_->find(sel_id_) : nullptr) {
        double sx = 0, sy = 0;
        if (marker_screen(*p, sx, sy) && sx >= o.x1 - r && sx <= o.x2 + r && sy >= o.y1 - 2 * r && sy <= o.y2 + 2 * r) {
            double plat = 0, plon = 0;
            const bool has_pos = have_position(plat, plon);
            const atlas::BubbleText bt = atlas::bubble_text(*p, has_pos, plat, plon, settings_.units);
            const lv_font_t *nf = fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_);
            const lv_font_t *cf = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
            const int pad = std::max(space_s_, 6);
            const int max_w = std::min(w_ - 2 * space_s_, std::max(target_ * 4, w_ * 7 / 10)) - 2 * pad;
            const std::string name = fit_width(nf, bt.name, max_w);
            const int w = std::max(text_width(nf, name), bt.line2.empty() ? 0 : text_width(cf, bt.line2)) + 2 * pad;
            const int nlh = lv_font_get_line_height(nf), clh = lv_font_get_line_height(cf);
            const int h = 2 * pad + nlh + (bt.line2.empty() ? 0 : clh + 2);
            const int rr = r + r / 2;                      /* the engine's selected pin */
            int left = static_cast<int>(sx) - w / 2;
            left = std::max(o.x1 + space_s_, std::min(left, o.x2 - w - space_s_));
            /* the controls the bubble must not hide: the Menu button, the chip, the follow button, the zoom buttons */
            std::vector<lv_area_t> avoid;
            for (lv_obj_t *c : {menu_btn_, gps_chip_, follow_btn_})
                if (c && !lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) {
                    lv_area_t ca;
                    lv_obj_get_coords(c, &ca);
                    avoid.push_back(ca);
                }
            for (cp0_map_control_t k : {CP0_MAP_CONTROL_ZOOM_IN, CP0_MAP_CONTROL_ZOOM_OUT}) {
                lv_area_t ca;
                if (cp0_map_control_area(map_, k, &ca) == CP0_MAP_OK) avoid.push_back(ca);
            }
            auto clear = [&](int t) {
                for (const lv_area_t &c : avoid)
                    if (left <= c.x2 && left + w - 1 >= c.x1 && t <= c.y2 && t + h - 1 >= c.y1) return false;
                return true;
            };
            const int above = static_cast<int>(sy) - 2 * rr - space_s_ / 2 - h, below = static_cast<int>(sy) + space_s_;
            int top = above;
            if (above < o.y1 + space_s_ || !clear(above)) top = (below + h <= o.y2 && clear(below)) ? below : (above < o.y1 + space_s_ ? below : above);
            const lv_area_t a = {left, top, left + w - 1, top + h - 1};
            fill_r(layer, a, 0x1C1C1C, LV_OPA_COVER, layout_.esc_radius);
            ring_r(layer, a, pal::kText, LV_OPA_40, 1, layout_.esc_radius);
            label_at(layer, nf, name, a.x1 + pad, a.y1 + pad, pal::kText);
            if (!bt.line2.empty()) label_at(layer, cf, bt.line2, a.x1 + pad, a.y1 + pad + nlh + 2, pal::kOk);
            /* the touch area is at least TARGET high */
            const int extra = std::max(0, (target_ - h) / 2);
            bubble_area_ = lv_area_t{a.x1, a.y1 - extra, a.x2, a.y2 + extra};
        }
    }
    /* the 3 s hold: a ring that fills after half a second */
    if (hold_.active() && sub_ == Sub::None) {
        const double prog = hold_.progress(mono_ms());
        if (prog > 0) {
            const int rad = std::max(12, target_ * 55 / 100), w = std::max(3, target_ / 10);
            const int cx = hold_.x(), cy = hold_.y();
            ring_r(layer, square_r(cx, cy, rad), pal::kText, LV_OPA_40, w, LV_RADIUS_CIRCLE);
            lv_draw_arc_dsc_t a;
            lv_draw_arc_dsc_init(&a);
            a.color = rgb(pal::kWarn);
            a.width = w;
            a.center.x = cx;
            a.center.y = cy;
            a.radius = static_cast<uint16_t>(rad);
            a.start_angle = 270;
            a.end_angle = static_cast<lv_value_precise_t>(std::fmod(270.0 + 360.0 * prog, 360.0));
            a.rounded = 1;
            if (prog >= 0.999) ring_r(layer, square_r(cx, cy, rad), pal::kWarn, LV_OPA_COVER, w, LV_RADIUS_CIRCLE);
            else lv_draw_arc(layer, &a);
            fill_r(layer, square_r(cx, cy, std::max(2, w)), pal::kText, LV_OPA_COVER, LV_RADIUS_CIRCLE);
        }
    }
}

void AtlasApp::request_markers_redraw()
{
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

/* ------------------------------------------------------------------------------------------------ the Menu button */

void AtlasApp::build_menu_button()
{
    menu_btn_ = lv_obj_create(map_box_);
    plain(menu_btn_);
    lv_obj_add_flag(menu_btn_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(menu_btn_, target_, target_);
    lv_obj_add_event_cb(menu_btn_, menu_draw_cb, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_event_cb(menu_btn_, menu_draw_cb, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(menu_btn_, menu_draw_cb, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(menu_btn_, menu_draw_cb, LV_EVENT_PRESS_LOST, this);
    lv_obj_add_event_cb(menu_btn_, menu_click_cb, LV_EVENT_CLICKED, this);
    /* the button is an icon: its name is a label with no ink (the scenes tap it by that name; nothing is drawn) */
    if (demo_) {
        menu_name_ = make_label(menu_btn_, caption_px_, pal::kText, false);
        lv_label_set_text(menu_name_, "Menu");
        lv_obj_set_style_text_opa(menu_name_, LV_OPA_TRANSP, 0);
        lv_obj_center(menu_name_);
    }
    layout_menu_button();
}

/* In the row of the GPS chip, at the left: a plate of the zoom buttons' size in a touch square (TARGET); the chip moves right of it. */
void AtlasApp::layout_menu_button()
{
    if (!menu_btn_) return;
    const atlas::MapMetrics mm = atlas::map_metrics(overlay_input());
    menu_plate_ = mm.plate;
    const int vx = mm.margin, vy = mm.margin + mm.row_h + mm.margin / 2;
    const int touch = target_;
    const int ox = std::max(0, vx + menu_plate_ / 2 - touch / 2), oy = std::max(0, vy + menu_plate_ / 2 - touch / 2);
    menu_dx_ = vx - ox;
    menu_dy_ = vy - oy;
    menu_w_ = menu_plate_ + mm.margin;
    lv_obj_set_size(menu_btn_, touch, touch);
    lv_obj_set_pos(menu_btn_, ox, oy);
    static int last_p = 0, last_t = 0;
    if (last_p != menu_plate_ || last_t != touch) {
        last_p = menu_plate_, last_t = touch;
        log_line("controls: menu-button drawn %dx%d hit %dx%d", menu_plate_, menu_plate_, touch, touch);
    }
    lv_obj_invalidate(menu_btn_);
}

void AtlasApp::menu_draw_cb(lv_event_t *e)
{
    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) == LV_EVENT_DRAW_MAIN) {
        lv_area_t a;
        lv_obj_get_coords(self->menu_btn_, &a);
        self->draw_menu_button(lv_event_get_layer(e), a);
    } else {
        lv_obj_invalidate(self->menu_btn_);
    }
}

void AtlasApp::menu_click_cb(lv_event_t *e)
{
    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
    self->post([self] { self->open_map_menu(); });
}

void AtlasApp::draw_menu_button(lv_layer_t *layer, const lv_area_t &o)
{
    const int p = menu_plate_ > 0 ? menu_plate_ : atlas::map_metrics(overlay_input()).plate;
    const int radius = cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S];
    const lv_area_t a = {o.x1 + menu_dx_, o.y1 + menu_dy_, o.x1 + menu_dx_ + p - 1, o.y1 + menu_dy_ + p - 1};
    const bool pressed = lv_obj_has_state(menu_btn_, LV_STATE_PRESSED);
    fill_r(layer, a, pressed ? pal::kAccent : kPlateRgb, LV_OPA_80, radius);
    ring_r(layer, a, pal::kText, LV_OPA_30, 1, radius);
    /* three lines */
    const int cx = a.x1 + p / 2, cy = a.y1 + p / 2, stroke = std::max(p / 12, 2), len = p * 2 / 5, gap = p / 5;
    for (int i = -1; i <= 1; ++i) line_r(layer, cx - len / 2, cy + i * gap, cx + len / 2, cy + i * gap, pal::kText, stroke);
}

/* ------------------------------------------------------------------------------------------------ taps on the map */

void AtlasApp::map_input_cb(lv_event_t *e)
{
    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
    self->on_map_input(lv_event_get_code(e));
}

void AtlasApp::on_map_input(lv_event_code_t code)
{
    if (sub_ != Sub::None || tab_ != Tab::Map || dialog_ || tdlg_ || sheet_ || !places_ready_) {
        tap_ok_ = false;
        return;
    }
    lv_point_t p{0, 0};
    /* a finger or a mouse only: Enter on the focused map is a "press" of the keypad at no point, never a tap on the map */
    lv_indev_t *ind = lv_indev_active();
    if (!ind || lv_indev_get_type(ind) != LV_INDEV_TYPE_POINTER) return;
    lv_indev_get_point(ind, &p);
    const int slop = std::max(8, target_ / 4);
    if (code == LV_EVENT_PRESSED) {
        press_pt_ = p;
        tap_ok_ = true;
        return;
    }
    if (code == LV_EVENT_PRESSING) {
        if (tap_ok_ && (std::abs(p.x - press_pt_.x) > slop || std::abs(p.y - press_pt_.y) > slop)) tap_ok_ = false;
        return;
    }
    if (code == LV_EVENT_PRESS_LOST) {
        tap_ok_ = false;
        return;
    }
    if (code != LV_EVENT_RELEASED || !tap_ok_) return;
    tap_ok_ = false;
    if (hold_latched_) return;   /* the hold already did its work */
    /* a tap on one of the engine's own buttons is theirs */
    lv_area_t c;
    for (cp0_map_control_t k : {CP0_MAP_CONTROL_ZOOM_IN, CP0_MAP_CONTROL_ZOOM_OUT})
        if (cp0_map_control_area(map_, k, &c) == CP0_MAP_OK && p.x >= c.x1 && p.x <= c.x2 && p.y >= c.y1 && p.y <= c.y2) return;
    /* the bubble opens its place */
    if (sel_id_ && p.x >= bubble_area_.x1 && p.x <= bubble_area_.x2 && p.y >= bubble_area_.y1 && p.y <= bubble_area_.y2) {
        const std::uint32_t id = sel_id_;
        post([this, id] { open_place(id, true); });
        return;
    }
    /* a marker: the nearest one whose touch circle (TARGET wide) holds the finger */
    const int r = std::max(4, target_ / 9);
    double best = static_cast<double>(target_) * target_ / 4.0;
    std::uint32_t hit = 0;
    for (const atlas::Place &pl : places_->places()) {
        double sx = 0, sy = 0;
        if (!marker_screen(pl, sx, sy)) continue;
        const double cy = sy - (marker_style_.dots ? 0 : r);   /* a pin's body is above its point */
        const double d2 = (p.x - sx) * (p.x - sx) + (p.y - cy) * (p.y - cy);
        if (d2 <= best) {
            best = d2;
            hit = pl.id;
        }
    }
    if (hit) {
        post([this, hit] { select_marker(hit, false); });
    } else if (sel_id_) {
        post([this] { select_marker(0, false); });
    }
}

} // namespace atlasui
