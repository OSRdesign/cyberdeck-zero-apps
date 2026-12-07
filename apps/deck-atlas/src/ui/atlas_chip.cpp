/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the GPS chip on the map: a satellite dish and three reception bars on a small plate under the engine's top
 * row, drawn with LVGL primitives (no image). Which dish, which bars and which colour is decided in core/gps_chip.cpp
 * (the five states: no receiver, receiver and no fix, 2D or weak 3D, good 3D, stale); this file only draws it and takes
 * the touch. A tap, or the S key, opens the GPS status page (atlas_gps_page.cpp), which draws the same chip beside its
 * headline (draw_chip below).
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "chip_geom.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace atlasui {

namespace {

constexpr std::uint32_t kPlateRgb = 0x2B2B2B;   /* the engine's plates (pal::kBar) */
constexpr std::uint32_t kRed = 0xFF4D4D;        /* receiver connected, no fix */
constexpr std::uint32_t kOrange = 0xFF9A1F;     /* 2D fix or weak 3D geometry */
constexpr std::uint32_t kGreen = 0x3FD166;      /* good 3D fix */

lv_color_t rgb(std::uint32_t c) { return lv_color_hex(c); }

void fill_rect(lv_layer_t *layer, const lv_area_t &a, std::uint32_t c, lv_opa_t opa, int radius)
{
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = rgb(c);
    d.bg_opa = opa;
    d.radius = radius;
    lv_draw_rect(layer, &d, &a);
}

void outline(lv_layer_t *layer, const lv_area_t &a, std::uint32_t c, lv_opa_t opa, int width, int radius)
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

void stroke(lv_layer_t *layer, double x0, double y0, double x1, double y1, std::uint32_t c, int width)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = static_cast<lv_value_precise_t>(std::lround(x0));
    d.p1.y = static_cast<lv_value_precise_t>(std::lround(y0));
    d.p2.x = static_cast<lv_value_precise_t>(std::lround(x1));
    d.p2.y = static_cast<lv_value_precise_t>(std::lround(y1));
    d.color = rgb(c);
    d.opa = LV_OPA_COVER;
    d.width = width;
    d.round_start = d.round_end = 1;
    lv_draw_line(layer, &d);
}

/* The dish in the s x s square at (sx, sy): a bowl (an arc of the circle's lower left half, opening to the upper right),
 * the feed arm and its horn, a post and a base. */
void draw_dish(lv_layer_t *layer, int sx, int sy, int s, std::uint32_t c, bool crossed)
{
    const int w = std::max(s / 7, 2);
    const double r = s * 0.36, cx = sx + s * 0.50, cy = sy + s * 0.40;
    lv_draw_arc_dsc_t a;
    lv_draw_arc_dsc_init(&a);
    a.color = rgb(c);
    a.opa = LV_OPA_COVER;
    a.width = w;
    a.center.x = static_cast<int32_t>(std::lround(cx));
    a.center.y = static_cast<int32_t>(std::lround(cy));
    a.radius = static_cast<uint16_t>(std::lround(r));
    a.start_angle = 45;   /* clockwise from three o'clock: south-east, south, west, to north-west */
    a.end_angle = 225;
    a.rounded = 1;
    lv_draw_arc(layer, &a);
    const double k = 0.7071;
    const double fx = cx + 0.95 * r * k, fy = cy - 0.95 * r * k; /* the horn, on the bowl's axis */
    const int lw = std::max(s / 10, 1);
    stroke(layer, cx, cy, fx, fy, c, lw);
    const int hr = std::max(s / 11, 1);
    fill_rect(layer, lv_area_t{static_cast<int>(std::lround(fx)) - hr, static_cast<int>(std::lround(fy)) - hr,
                               static_cast<int>(std::lround(fx)) + hr, static_cast<int>(std::lround(fy)) + hr},
              c, LV_OPA_COVER, LV_RADIUS_CIRCLE);
    const double by = sy + s - 1;
    stroke(layer, cx, cy + r, cx, by, c, lw);                     /* the post */
    stroke(layer, cx - s * 0.28, by, cx + s * 0.28, by, c, lw);   /* the base */
    if (crossed) {
        /* a slash with a gap of plate colour on both sides, so it reads over the dish */
        stroke(layer, sx + s * 0.06, sy + s * 0.06, sx + s * 0.94, sy + s * 0.94, kPlateRgb, w + 3);
        stroke(layer, sx + s * 0.06, sy + s * 0.06, sx + s * 0.94, sy + s * 0.94, c, std::max(w - 1, 2));
    }
}

} // namespace

void AtlasApp::build_gps_chip()
{
    gps_chip_ = lv_obj_create(map_box_);
    plain(gps_chip_);
    lv_obj_add_flag(gps_chip_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(gps_chip_, target_, target_);
    lv_obj_add_event_cb(gps_chip_, chip_draw_cb, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_event_cb(gps_chip_, chip_draw_cb, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(gps_chip_, chip_draw_cb, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(gps_chip_, chip_draw_cb, LV_EVENT_PRESS_LOST, this);
    lv_obj_add_event_cb(gps_chip_, chip_click_cb, LV_EVENT_CLICKED, this);
    lv_obj_add_flag(gps_chip_, LV_OBJ_FLAG_HIDDEN);
}

/* The chip's plate: about 1.5 zoom-button squares wide, the old text chip's height, in the row under the engine's top row
 * (the "overzoom" badge's row). The object is the touch square (TARGET, at least as wide as the plate), the plate is
 * drawn inside it. */
void AtlasApp::gps_layout_chip()
{
    if (!gps_chip_) return;
    const atlas::MapMetrics mm = atlas::map_metrics(overlay_input());
    chip_h_ = std::max(mm.row_h, std::min(target_ * 3 / 4, 36));   /* never shorter than 3/4 of a hit square up to 36 px: a dish that reads on a small panel (0.3.0: the text row's height only) */
    chip_w_ = chip_width(chip_h_, mm.pad, gps_chip_state_.bt != atlas::BtMark::None);   /* the sum of its parts (0.3.0: 1.5 zoom plates) */
    const int vx = mm.margin + menu_w_, vy = mm.margin + mm.row_h + mm.margin / 2;   /* right of the Menu button */
    const int tw = std::max(chip_w_, target_), th = std::max(chip_h_, target_);
    const int ox = std::max(0, vx + chip_w_ / 2 - tw / 2), oy = std::max(0, vy + chip_h_ / 2 - th / 2);
    chip_dx_ = vx - ox;
    chip_dy_ = vy - oy;
    lv_obj_set_size(gps_chip_, tw, th);
    lv_obj_set_pos(gps_chip_, ox, oy);
    static int last_w = 0, last_h = 0, last_tw = 0, last_th = 0;
    if (last_w != chip_w_ || last_h != chip_h_ || last_tw != tw || last_th != th) {   /* for the QA hand-off: the drawn plate and the touch square */
        last_w = chip_w_, last_h = chip_h_, last_tw = tw, last_th = th;
        log_line("controls: gps-chip drawn %dx%d hit %dx%d", chip_w_, chip_h_, tw, th);
        const atlas::ChipGeom cg = atlas::chip_geom(chip_h_, mm.pad, gps_chip_state_.bt != atlas::BtMark::None);
        log_line("chip: dish %d, bars %dx%d, rune %dx%d (line %d)", cg.H, cg.bw, cg.H, cg.bt_w, cg.bt_h, cg.stroke);
    }
    lv_obj_invalidate(gps_chip_);
}

void AtlasApp::chip_draw_cb(lv_event_t *e)
{
    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) == LV_EVENT_DRAW_MAIN) {
        lv_area_t a;
        lv_obj_get_coords(self->gps_chip_, &a);
        self->draw_gps_chip(lv_event_get_layer(e), a);
    } else {
        lv_obj_invalidate(self->gps_chip_); /* pressed, released: the plate changes colour */
    }
}

void AtlasApp::chip_click_cb(lv_event_t *e)
{
    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
    self->post([self] { self->open_gps_status(atlas::StatusOrigin::Map); });
}

void AtlasApp::draw_gps_chip(lv_layer_t *layer, const lv_area_t &o)
{
    const atlas::ChipState cs = gps_chip_state_;
    if (cs.level == atlas::ChipLevel::Hidden || chip_w_ <= 0) return;
    const atlas::MapMetrics mm = atlas::map_metrics(overlay_input());
    const int radius = cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S];
    const lv_area_t a = {o.x1 + chip_dx_, o.y1 + chip_dy_, o.x1 + chip_dx_ + chip_w_ - 1, o.y1 + chip_dy_ + chip_h_ - 1};
    draw_chip(layer, a, cs, lv_obj_has_state(gps_chip_, LV_STATE_PRESSED), radius, mm.pad);
}

int chip_width(int chip_h, int pad, bool bluetooth) { return atlas::chip_geom(chip_h, pad, bluetooth).w; }

/* The chip in the plate area a: plate and outline, then the dish (as high as the chip allows), the three bars, the Bluetooth sign
 * and a slot at the right end for the stale "!" (always reserved, so nothing shifts between states). The measures come from the
 * chip's height only (core/chip_geom.hpp). The map's chip and the status page's both come here; the group is centred in the area. */
void draw_chip(lv_layer_t *layer, const lv_area_t &a, const atlas::ChipState &cs, bool pressed, int radius, int pad)
{
    const int chip_w = a.x2 - a.x1 + 1, chip_h = a.y2 - a.y1 + 1;
    /* an opaque plate: at 80 % the map shows through, and a tile edge or a road under the chip reads as a darker rectangle behind a part of it (seveninch, 0.3.1~draft.1) */
    fill_rect(layer, a, pressed ? pal::kAccent : kPlateRgb, LV_OPA_COVER, radius);
    outline(layer, a, pal::kText, LV_OPA_30, 1, radius);

    const bool bt = cs.bt != atlas::BtMark::None;
    const atlas::ChipGeom c = atlas::chip_geom(chip_h, pad, bt);
    const int gx = a.x1 + (chip_w - c.content) / 2, gy = a.y1 + (chip_h - c.H) / 2;
    const bool none = cs.level == atlas::ChipLevel::NoReceiver;
    draw_dish(layer, gx, gy, c.H, none ? pal::kMuted : pal::kText, cs.crossed);

    std::uint32_t colour = pal::kMuted;
    switch (cs.level) {
    case atlas::ChipLevel::Searching: colour = kRed; break;
    case atlas::ChipLevel::Weak: colour = kOrange; break;
    case atlas::ChipLevel::Good: colour = kGreen; break;
    default: break;
    }
    const int bx0 = gx + c.H + c.g;
    for (int i = 0; i < 3; ++i) {
        const int bh = std::max(c.H * (i + 1) / 3, 2), x = bx0 + i * (c.bw + c.bgap), y1 = gy + c.H - 1;
        const lv_area_t bar = {x, y1 - bh + 1, x + c.bw - 1, y1};
        if (i < cs.bars) fill_rect(layer, bar, colour, cs.stale ? LV_OPA_40 : LV_OPA_COVER, 0);
        else outline(layer, bar, pal::kMuted, LV_OPA_80, 1, 0);
    }
    int ex = bx0 + c.bars_w;   /* where the next part starts */
    if (bt) { /* the Bluetooth rune after the bars: blue while the link is up, grey while it is not; one scale on both axes */
        const int x0 = ex + c.g, y0 = gy + (c.H - c.bt_h) / 2;
        const std::uint32_t col = cs.bt == atlas::BtMark::Up ? pal::kAccent : 0x8A8A8A;
        auto px = [&](double u, double v) {
            return std::pair<double, double>(x0 + c.stroke / 2.0 + (u - 3.0) * c.bt_k10 / 10.0, y0 + v * c.bt_k10 / 10.0);
        };
        const double pts[6][2] = {{3, 7}, {13, 17}, {8, 22}, {8, 2}, {13, 7}, {3, 17}};
        for (int i = 0; i < 5; ++i) {
            const auto p = px(pts[i][0], pts[i][1]), q = px(pts[i + 1][0], pts[i + 1][1]);
            stroke(layer, p.first, p.second, q.first, q.second, col, c.stroke);
        }
        ex = x0 + c.bt_w;
    }
    if (cs.stale) { /* the "!": a bar and a dot, in the slot at the right end */
        const int xe = ex + c.g / 2, top = gy + c.H / 8, bottom = gy + c.H - 1 - c.H / 8, dot = std::max(c.ex_w, 2);
        fill_rect(layer, lv_area_t{xe, top, xe + c.ex_w - 1, bottom - dot - 1}, pal::kWarn, LV_OPA_COVER, 0);
        fill_rect(layer, lv_area_t{xe, bottom - dot + 1, xe + c.ex_w - 1, bottom}, pal::kWarn, LV_OPA_COVER, 0);
    }
}

} // namespace atlasui
