/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: the editor (0.7.0, P5a phase B). The map with a crosshair at the centre of the view, a plate with the route's name, points and length at the
 * top left (where the Menu button is, hidden meanwhile) and a bar of buttons at the bottom: Add here (the crosshair's position), Add place (a saved place, nearest
 * to the crosshair first), Points (the numbered list with the distance so far: Move up, Move down, Remove point behind a hold or Ctrl+O), Undo and Done. The bar sits
 * where the tab strip is (the tabs are hidden on a page); when its five buttons do not fit one row it takes two, and the view gives up the second row's height.
 * Keys: Enter on the map adds here, P adds a place, L opens the points, Backspace or Ctrl+Z undoes, Esc is Done; Tab walks the map and the buttons. The edits and
 * their undo are core/routes_model.hpp (RouteEditor); nothing is written before Done.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "format.hpp"
#include "places_model.hpp"
#include "places_text.hpp"
#include "routes_page.hpp"
#include "tracks_text.hpp"

#include "cp0_map_widget.h"
#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <ctime>

namespace atlasui {

namespace {

using cp0::ui::ButtonRole;
using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

constexpr std::intptr_t kInfoRow = -3;
enum : std::intptr_t { kPtUp = 1, kPtDown, kPtRemove };

int text_w(const lv_font_t *f, const std::string &s)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, s.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

std::int64_t clock_now(bool demo) { return demo ? 1796507763 : static_cast<std::int64_t>(std::time(nullptr)); }

} // namespace

/* ------------------------------------------------------------------------------------------------ entry */

void AtlasApp::route_new()
{
    if (!routes_ok() || rte_.busy || dialog_ || tdlg_) return;
    if (rte_.store->full()) {
        message(atlas::txt::kRtFullTitle, atlas::txt::kRtFullText);
        return;
    }
    rte_.editor = std::make_unique<atlas::RouteEditor>(atlas::Route());
    rte_.edit_id.clear();
    rte_.edit_name.clear();
    log_line("routes: new route");
    open_route_editor();
}

void AtlasApp::route_edit(const std::string &id)
{
    const atlas::RouteInfo *i = rte_.store ? rte_.store->find(id) : nullptr;
    if (!i || rte_.busy || dialog_ || tdlg_) return;
    if (i->too_long) {
        notice(atlas::txt::kNoticeRtTooLong, true);
        return;
    }
    atlas::Route r;
    const atlas::RouteResult res = rte_.store->load_route(id, r);
    if (res != atlas::RouteResult::Ok) {
        notice(res == atlas::RouteResult::TooLong ? atlas::txt::kNoticeRtTooLong : atlas::txt::kNoticeRtCannotShow, true);
        return;
    }
    rte_.editor = std::make_unique<atlas::RouteEditor>(std::move(r));
    rte_.edit_id = id;
    rte_.edit_name = i->name;
    open_route_editor();
    atlas::Box b;
    if (map_ && atlas::route_bbox(rte_.editor->route(), b)) {   /* the whole route in the part of the view nothing covers */
        const double dlat = std::max(0.0005, (b.north - b.south) * 0.04), dlon = std::max(0.0005, (b.east - b.west) * 0.04);
        b.north = std::min(atlas::kMaxLat, b.north + dlat);
        b.south = std::max(-atlas::kMaxLat, b.south - dlat);
        b.east += dlon;
        b.west -= dlon;
        /* the free part: under the name plate (top left), above the scale bar and the credit (bottom), left of the zoom buttons (right), a pin's radius
         * from every edge (a pin at the edge stays whole) */
        const atlas::MapMetrics mm = atlas::map_metrics(overlay_input());
        const int pin = std::max(9, target_ / 5) + 2;   /* the pins' radius (atlas_routes_map.cpp) and their white edge */
        int top = mm.margin + pin, bottom = std::max(mm.margin, credit_h_) + pin, left = mm.margin + pin, right = mm.margin + mm.plate + pin;
        if (rte_.plate) {
            lv_obj_update_layout(rte_.plate);
            top = std::max(top, lv_obj_get_y(rte_.plate) + lv_obj_get_height(rte_.plate) + pin);
        }
        const int fw = std::max(target_, w_ - left - right), fh = std::max(target_, view_h_ - top - bottom);
        int zmin = 0, zmax = 18;
        cp0_map_get_zoom_range(map_, &zmin, &zmax);
        const float scale = cp0_map_get_scale(map_) > 0 ? cp0_map_get_scale(map_) : 1.0f;
        const atlas::Fit f = atlas::fit_box(b, fw, fh, scale, zmin, std::min(zmax, 18));
        cp0_map_set_zoom(map_, f.zoom);
        /* the box's centre at the free part's centre: the view's centre lies (right - left) / 2 and (bottom - top) / 2 screen pixels from it */
        double bx = 0, by = 0, clat = f.lat, clon = f.lon;
        atlas::to_world_px(f.lat, f.lon, f.zoom, bx, by);
        atlas::from_world_px(bx + (right - left) / 2.0 / scale, by + (bottom - top) / 2.0 / scale, f.zoom, clat, clon);
        set_visible_center(clat, clon);
        route_edit_changed();
    }
}

void AtlasApp::open_route_editor()
{
    if (!rte_.editor) return;
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    sub_ = Sub::RouteEdit;
    tab_ = Tab::Map;
    show_tabs(false);
    lv_obj_remove_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    if (follow_.on()) set_follow(false);
    if (sel_id_) select_marker(0, false);
    set_title();
    nav_ms_ = mono_ms();
    if (menu_btn_) lv_obj_add_flag(menu_btn_, LV_OBJ_FLAG_HIDDEN);
    route_edit_layout();
    gps_show_overlays();   /* the GPS chip stays hidden while the plate is in its row */
    route_edit_changed();
    if (map_) focus(map_);
}

/* ------------------------------------------------------------------------------------------------ the layout */

void AtlasApp::route_view_shrink(int px)
{
    if (!map_ || px == rte_.edit_shrink) return;
    double lat = 0, lon = 0;
    visible_center(lat, lon);
    view_h_ += rte_.edit_shrink - px;
    rte_.edit_shrink = px;
    lv_obj_set_height(map_box_, view_h_);
    auto place = [this] {   /* the widget and the overlay layer share their top left: map_top_ above the view */
        map_h_ = view_h_ + reserve_ + map_top_;
        lv_obj_set_pos(map_, 0, -map_top_);
        lv_obj_set_size(map_, w_, map_h_);
        if (gps_layer_) {
            lv_obj_set_pos(gps_layer_, 0, -map_top_);
            lv_obj_set_height(gps_layer_, view_h_ + map_top_);
        }
    };
    map_top_ = 0;
    place();
    set_visible_center(lat, lon);
    attr_key_.clear();
    update_attribution();
    /* the short view of the editor: the engine centres its zoom buttons in the taller widget, so the lower one reaches below the view's edge; the widget
     * then reaches above the view (clipped there) until that button's plate is inside the view, a margin above its bottom edge */
    for (int pass = 0; px > 0 && pass < 4; ++pass) {
        lv_obj_update_layout(map_box_);
        lv_area_t box, zo;
        lv_obj_get_coords(map_box_, &box);
        if (cp0_map_control_area(map_, CP0_MAP_CONTROL_ZOOM_OUT, &zo) != CP0_MAP_OK || zo.y2 <= zo.y1) break;
        const atlas::MapMetrics mm = atlas::map_metrics(overlay_input());
        const int plate_bottom = zo.y1 + (zo.y2 - zo.y1 + 1) / 2 + mm.plate / 2;   /* the plate is centred on its touch square */
        const int over = plate_bottom - (box.y2 + 1 - mm.margin);
        if (over <= 0) break;
        map_top_ += 2 * over + 2;   /* the centre moves up by half of it */
        place();
        set_visible_center(lat, lon);
        attr_key_.clear();
        update_attribution();
    }
    layout_menu_button();
    gps_layout();
    layout_rec_chip();
    update_chip();
}

void AtlasApp::route_edit_layout()
{
    using namespace atlas;
    const std::vector<std::string> labels = {txt::kBtnAddHere, txt::kBtnAddPlace, txt::kBtnPoints, txt::kBtnUndo, txt::kBtnDone};
    const lv_font_t *bf = fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_);
    const int pad = space_s_, gap = space_s_, avail = w_ - 2 * pad, bpad = space_s_;
    std::vector<int> nat;   /* each button at its label's width */
    for (const std::string &l : labels) nat.push_back(text_w(bf, l) + 2 * bpad + 4);
    auto span_w = [&](std::size_t from, std::size_t to) {
        int t = 0;
        for (std::size_t i = from; i < to; ++i) t += nat[i];
        return t + static_cast<int>(to - from - 1) * gap;
    };
    const bool one = span_w(0, labels.size()) <= avail;   /* the canvas: one row; two (Add here, Add place / Points, Undo, Done) when they do not fit */
    const int rows = one ? 1 : 2;
    const int bar_h = rows * target_ + (rows - 1) * gap, pad_v = std::max(2, space_s_ / 2);
    const int strip0 = h_ - body_y_ - (view_h_ + rte_.edit_shrink);   /* the tab strip's height: the bar's place */
    route_view_shrink(std::max(0, bar_h + 2 * pad_v - strip0));
    const int strip_top = body_y_ + view_h_, strip_h = h_ - strip_top;
    t114_.bar_box = lv_obj_create(page_->root());
    plain(t114_.bar_box);
    lv_obj_set_pos(t114_.bar_box, pad, strip_top + std::max(0, (strip_h - bar_h) / 2));
    lv_obj_set_size(t114_.bar_box, avail, bar_h);
    lv_obj_set_flex_flow(t114_.bar_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(t114_.bar_box, gap, 0);
    t114_.buttons.clear();
    t114_.acts = {[this] { route_add_here(); }, [this] { open_route_place(); }, [this] { open_route_points(); }, [this] { route_undo(); },
                  [this] { route_edit_done(); }};
    t114_.primary = 0;
    t114_.bar_ms = mono_ms();
    std::vector<std::pair<std::size_t, std::size_t>> spans = one ? std::vector<std::pair<std::size_t, std::size_t>>{{0, 5}}
                                                                 : std::vector<std::pair<std::size_t, std::size_t>>{{0, 2}, {2, 5}};
    for (const auto &sp : spans) {
        lv_obj_t *row = lv_obj_create(t114_.bar_box);
        plain(row);
        lv_obj_set_size(row, avail, target_);
        lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(row, gap, 0);
        const int n = static_cast<int>(sp.second - sp.first);
        const int fits = span_w(sp.first, sp.second) <= avail;
        const int extra = fits ? (avail - span_w(sp.first, sp.second)) / n : 0;   /* the room left, shared: the row is filled */
        for (std::size_t i = sp.first; i < sp.second; ++i) {
            lv_obj_t *b = route_bar_button(row, labels[i], i, true, !fits);
            if (fits) {
                lv_obj_set_style_min_width(b, 0, 0);
                lv_obj_set_style_pad_hor(b, bpad, 0);
                lv_obj_set_width(b, nat[i] + extra);
            }
        }
    }
}

/* The editor's things on the map go; the view and its controls are as before (the editor's state stays: Points and Add place come back to it). */
void AtlasApp::route_edit_leave()
{
    if (rte_.plate) lv_obj_delete(rte_.plate);
    rte_.plate = nullptr;
    route_view_shrink(0);
    if (menu_btn_) lv_obj_remove_flag(menu_btn_, LV_OBJ_FLAG_HIDDEN);
}

void AtlasApp::route_edit_plate()
{
    if (!rte_.editor || !map_box_ || sub_ != Sub::RouteEdit) return;
    const atlas::MapMetrics mm = atlas::map_metrics(overlay_input());
    const int pad_h = std::max(6, space_s_), pad_v = std::max(4, space_s_ / 2);
    const int max_w = w_ - 2 * mm.margin - 2 * pad_h;
    const lv_font_t *f = fonts_ ? fonts_->label(caption_px_ + 2) : cp0_ui_font_px(caption_px_ + 2);
    const atlas::Route &r = rte_.editor->route();
    const std::string full = atlas::route_plate(rte_.edit_name, r, settings_.units);
    const std::string mid = atlas::route_points_word(r.size()) + " \xC2\xB7 " + atlas::route_distance(atlas::route_length_m(r), settings_.units);
    std::string text = full;
    if (text_w(f, text) > max_w) text = mid;
    if (text_w(f, text) > max_w) text = atlas::route_points_word(r.size());
    if (!rte_.plate) {
        rte_.plate = lv_obj_create(map_box_);
        plain(rte_.plate);
        lv_obj_remove_flag(rte_.plate, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_bg_color(rte_.plate, lv_color_hex(0x000000), 0);
        lv_obj_set_style_bg_opa(rte_.plate, LV_OPA_80, 0);
        lv_obj_set_style_radius(rte_.plate, cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S], 0);
        lv_obj_set_style_pad_hor(rte_.plate, pad_h, 0);
        lv_obj_set_style_pad_ver(rte_.plate, pad_v, 0);
        lv_obj_set_size(rte_.plate, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
        lv_obj_t *l = make_label(rte_.plate, caption_px_ + 2, pal::kText, false);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(l, LV_SIZE_CONTENT);
    }
    lv_obj_t *l = lv_obj_get_child(rte_.plate, 0);
    lv_label_set_text(l, text.c_str());
    lv_obj_set_pos(rte_.plate, mm.margin, mm.margin);   /* where the Menu button is (hidden while editing): the canvas's top left */
}

void AtlasApp::route_edit_changed()
{
    if (!rte_.editor) return;
    ++rte_.edit_ver;
    rte_.edit_key.clear();
    auto t = std::make_shared<atlas::Track>();
    atlas::TrackSegment seg;
    for (const atlas::RoutePoint &p : rte_.editor->route().pts) {
        atlas::TrackPoint tp;
        tp.lat = p.lat;
        tp.lon = p.lon;
        seg.pts.push_back(tp);
    }
    t->segs.push_back(std::move(seg));
    t->recompute();
    rte_.edit_track = t;
    route_edit_plate();
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

/* ------------------------------------------------------------------------------------------------ the edits */

void AtlasApp::route_add_here()
{
    if (!rte_.editor || !map_) return;
    double lat = 0, lon = 0;
    visible_center(lat, lon);
    atlas::RoutePoint p;
    p.lat = lat;
    p.lon = lon;
    const atlas::EditResult r = rte_.editor->add(p);
    if (r == atlas::EditResult::Full) {
        notice(atlas::txt::kNoticeRtPointsFull, true);
        return;
    }
    if (r != atlas::EditResult::Ok) return;
    route_edit_changed();
}

void AtlasApp::route_undo()
{
    if (!rte_.editor) return;
    if (!rte_.editor->undo()) {
        notice(atlas::txt::kNoticeNothingUndo);
        return;
    }
    route_edit_changed();
}

void AtlasApp::route_edit_done()
{
    using namespace atlas;
    if (!rte_.editor || !routes_ok()) {
        open_routes(true);
        return;
    }
    const Route &r = rte_.editor->route();
    if (r.size() < kRoutePointsMin) {
        const bool fresh = rte_.edit_id.empty();
        choice_dialog(txt::kNeed2Title, {fresh ? txt::kNeed2New : txt::kNeed2Edit}, {{txt::kBtnKeepEditing, ButtonRole::Primary}, {txt::kBtnDiscard, ButtonRole::Destructive}},
                      {nullptr, [this] {
                           const std::string id = rte_.edit_id;
                           rte_.editor.reset();
                           route_edit_leave();
                           if (id.empty()) open_routes(true);
                           else open_route(id);
                       }},
                      0, 0);
        return;
    }
    const std::int64_t now = clock_now(demo_);
    if (rte_.edit_id.empty()) {
        Route copy = r;
        copy.name.clear();   /* the auto name: "Route 2026-12-10 14:32" */
        std::string id;
        const RouteResult res = rte_.store->add_route(copy, now, &id);
        if (res != RouteResult::Ok) {
            log_line("routes: a new route not saved (%d)", static_cast<int>(res));
            if (res == RouteResult::Full) message(txt::kRtFullTitle, txt::kRtFullText);
            else message(txt::kRtSaveFailTitle, txt::kRtSaveFailText);
            return;
        }
        log_line("routes: new route saved (%d points, %d routes)", r.size(), rte_.store->size());
        atlas::set_route_shown(settings_, id, true);   /* a route made here is shown on the map */
        save_settings();
        rte_.editor.reset();
        notice(txt::kNoticeRtSaved);
        rte_.list_sel_id = id;
        route_edit_leave();
        routes_changed();
        open_route(id);
        return;
    }
    const std::string id = rte_.edit_id;
    if (rte_.editor->changed()) {
        Route copy = r;
        copy.name = rte_.edit_name;
        const RouteResult res = rte_.store->update_route(id, copy, now);
        if (res != RouteResult::Ok) {
            log_line("routes: the edited route not saved (%d)", static_cast<int>(res));
            message(txt::kRtSaveFailTitle, txt::kRtSaveFailText);
            return;
        }
        log_line("routes: route saved (%d points)", r.size());
        notice(txt::kNoticeRtSaved);
        rte_.shown.erase(id);   /* its line is read again */
    }
    rte_.editor.reset();
    route_edit_leave();
    routes_changed();
    open_route(id);
}

/* The app is closed or sent away while the editor is open (its Points and Add place too): the route is written as Done would write it, and the editor stays
 * (the recording's pattern: what was made is never lost). A new route gets its id and auto name here, so a later Done updates that file instead of adding a
 * second one. Fewer than two points: nothing to write (Done asks). */
bool AtlasApp::route_edit_autosave(const char *why)
{
    using namespace atlas;
    if (!rte_.editor || !routes_ok()) return false;
    const Route &r = rte_.editor->route();
    if (r.size() < kRoutePointsMin) return false;
    if (!rte_.edit_id.empty() && !rte_.editor->changed()) return true;
    const std::int64_t now = clock_now(demo_);
    Route copy = r;
    if (rte_.edit_id.empty()) {
        copy.name.clear();   /* the auto name */
        std::string id;
        const RouteResult res = rte_.store->add_route(copy, now, &id);
        if (res != RouteResult::Ok) {
            log_line("routes: the route in the editor not saved (%s, %d)", why, static_cast<int>(res));
            return false;
        }
        atlas::set_route_shown(settings_, id, true);
        save_settings();
        rte_.edit_id = id;
        if (const RouteInfo *i = rte_.store->find(id)) rte_.edit_name = i->name;
    } else {
        copy.name = rte_.edit_name;
        const RouteResult res = rte_.store->update_route(rte_.edit_id, copy, now);
        if (res != RouteResult::Ok) {
            log_line("routes: the route in the editor not saved (%s, %d)", why, static_cast<int>(res));
            return false;
        }
        rte_.shown.erase(rte_.edit_id);
    }
    rte_.editor->mark_saved();
    log_line("routes: the route in the editor saved (%s, %d points)", why, r.size());
    route_edit_plate();   /* a new route's plate shows its name now */
    return true;
}

/* ------------------------------------------------------------------------------------------------ the points */

void AtlasApp::open_route_points()
{
    using namespace atlas;
    if (!rte_.editor) return;
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::RoutePoints;
    show_tabs(false);
    set_title();
    nav_ms_ = mono_ms();
    const Route &r = rte_.editor->route();
    const std::vector<std::string> labels = {txt::kBtnDone};
    std::string left;
    const std::vector<std::string> variants = route_points_footer(r, settings_.units, physical_keyboard());
    const int one_row = target_ + 2 * space_s_;
    for (const std::string &v : variants) {
        left = v;
        if (route_footer_height(v, labels) == one_row) break;
    }
    const int foot_h = route_footer_height(left, labels);
    list_top_ = body_y_ + space_s_ / 2;
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) {
        post([this, id] {
            if (dialog_ || sheet_ || tdlg_ || id <= 0) return;
            open_route_point_sheet(static_cast<int>(id) - 1);
        });
    };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev), foot_h);
    route_footer(left, labels, 0, {[this] { open_route_editor(); }});
    focus(list_->focus_object());
    refill_route_points(rte_.points_sel);
}

void AtlasApp::refill_route_points(int sel)
{
    using namespace atlas;
    if (!list_ || !rte_.editor) return;
    const Route &r = rte_.editor->route();
    std::vector<ListRow> rows;
    if (r.size() == 0) {
        rows.push_back(ListRow::item(txt::kNoPointsYet, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
    } else {
        const std::vector<double> d = route_distances_so_far(r);
        for (int i = 0; i < r.size(); ++i) {
            ListRow row = ListRow::item(route_point_label(r, i), route_distance(d[static_cast<std::size_t>(i)], settings_.units), ValueTone::Muted,
                                        static_cast<std::intptr_t>(i) + 1, RowAffordance::Open);
            std::vector<ListRow> one = {row};   /* "Point on the map" and its distance do not fit: "Map point" */
            drop_cut_values(list_->layout(), one);
            if (one[0].value.empty()) row.label = route_point_label(r, i, true);
            rows.push_back(std::move(row));
        }
    }
    drop_cut_values(list_->layout(), rows);
    list_->reset_rows(rows, std::clamp(sel, 0, std::max(0, static_cast<int>(rows.size()) - 1)));
}

void AtlasApp::open_route_point_sheet(int index)
{
    using namespace atlas;
    if (!rte_.editor || dialog_ || tdlg_ || sheet_) return;
    const Route &r = rte_.editor->route();
    if (index < 0 || index >= r.size()) return;
    std::vector<ListRow> rows;
    if (index > 0) rows.push_back(ListRow::item(txt::kActMoveUp, "", ValueTone::Muted, kPtUp, RowAffordance::Action));
    if (index + 1 < r.size()) rows.push_back(ListRow::item(txt::kActMoveDown, "", ValueTone::Muted, kPtDown, RowAffordance::Action));
    rows.push_back(ListRow::item(txt::kActRemovePoint, "", ValueTone::Muted, kPtRemove, RowAffordance::Action));
    open_sheet(route_point_label(r, index), std::move(rows), [this, index](std::intptr_t row) {
        if (!rte_.editor) return;
        const std::size_t at = static_cast<std::size_t>(index);
        EditResult res = EditResult::Nothing;
        int next = index;
        if (row == kPtUp) {
            res = rte_.editor->move_up(at);
            next = index - 1;
        } else if (row == kPtDown) {
            res = rte_.editor->move_down(at);
            next = index + 1;
        } else if (row == kPtRemove) {
            res = rte_.editor->remove(at);
            next = std::min(index, rte_.editor->route().size() - 1);
        }
        if (res != EditResult::Ok) return;
        route_edit_changed();
        rte_.points_sel = std::max(0, next);
        open_route_points();
    });
}

/* ------------------------------------------------------------------------------------------------ add place */

void AtlasApp::open_route_place()
{
    using namespace atlas;
    if (!rte_.editor) return;
    double clat = 0, clon = 0;
    visible_center(clat, clon);
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::RoutePlace;
    show_tabs(false);
    set_title();
    nav_ms_ = mono_ms();
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { route_place_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list(false, std::move(ev));
    rte_.pick_ids.clear();
    std::vector<ListRow> rows;
    if (places_ready_ && places_) {
        RoutePoint c;
        c.lat = clat;
        c.lon = clon;
        std::vector<std::pair<double, std::uint32_t>> order;
        for (const Place &p : places_->places()) {
            RoutePoint q;
            q.lat = p.lat;
            q.lon = p.lon;
            order.emplace_back(leg_length_m(c, q), p.id);
        }
        std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
        for (const auto &o : order) {
            const Place *p = places_->find(o.second);
            if (!p) continue;
            rte_.pick_ids.push_back(p->id);
            rows.push_back(ListRow::item(p->name, row_distance(*p, true, clat, clon, settings_.units), ValueTone::Muted, static_cast<std::intptr_t>(rte_.pick_ids.size()),
                                         RowAffordance::Action));
        }
    }
    if (rows.empty()) rows.push_back(ListRow::item(places_ready_ ? txt::kNoPlacesToAdd : txt::kLoading, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
    drop_cut_values(list_->layout(), rows);
    list_->reset_rows(rows, 0);
    focus(list_->focus_object());
}

void AtlasApp::route_place_activate(std::intptr_t id)
{
    if (dialog_ || sheet_ || tdlg_ || !rte_.editor || id <= 0 || id > static_cast<std::intptr_t>(rte_.pick_ids.size())) return;
    const atlas::Place *p = places_ ? places_->find(rte_.pick_ids[static_cast<std::size_t>(id) - 1]) : nullptr;
    if (!p) return;
    atlas::RoutePoint q;
    q.lat = p->lat;
    q.lon = p->lon;
    q.name = p->name;
    q.place_id = p->id;
    const atlas::EditResult r = rte_.editor->add(q);
    if (r == atlas::EditResult::Full) notice(atlas::txt::kNoticeRtPointsFull, true);
    open_route_editor();
    if (r == atlas::EditResult::Ok) set_visible_center(q.lat, q.lon);   /* the new point in the middle of the view */
    route_edit_changed();
}

} // namespace atlasui
