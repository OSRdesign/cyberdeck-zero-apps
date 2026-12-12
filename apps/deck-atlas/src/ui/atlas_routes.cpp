/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes (0.7.0, P5a phase B): the Routes folder's start (the read on the worker), the list page (one-line rows: the shown mark, the name, the length and a
 * chevron; the highlighted row's details in the line under the list; the count and the Import GPX and New route buttons at the bottom; the empty state), a row's
 * options, show and hide on the map, the route page (the card of numbers, Show on map, Zoom to route, Edit points, Send to BLE GPS; Rename, Export GPX and Delete
 * behind Ctrl+O or a 3 s hold), and the keys. The same patterns as the Tracks pages (atlas_tracks.cpp). The words are core/routes_page.* (unit tested); the editor
 * is atlas_route_edit.cpp, the lines on the map atlas_routes_map.cpp, the send atlas_route_send.cpp, import and export atlas_routes_io.cpp. Nothing here talks to
 * the BLE GPS. Never log a name, a path or a position: only counts.
 */
#include "atlas_app.hpp"
#include "atlas_routes_demo.hpp"
#include "atlas_util.hpp"

#include "app.hpp"
#include "format.hpp"
#include "keyboard_input.h"
#include "nav_text.hpp"
#include "places_text.hpp"
#include "routes_page.hpp"
#include "t114_model.hpp"
#include "tracks_text.hpp"

#include "cp0_map_widget.h"
#include "cp0_ui_metrics_lvgl.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cstdlib>

namespace atlasui {

namespace {

using cp0::ui::ButtonRole;
using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

constexpr std::intptr_t kInfoRow = -3;
enum : std::intptr_t { kShTog = 1, kShRename, kShExportOne, kShHideAll, kShImport, kShExportAll, kShDelete };
enum : std::intptr_t { kRpShow = 1, kRpZoom, kRpEdit, kRpSend, kRpFollow };
enum : std::intptr_t { kPsRename = 1, kPsExport, kPsDelete, kPsNav };

int text_w(const lv_font_t *f, const std::string &s)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, s.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

void ring_style(lv_obj_t *b)
{
    lv_obj_set_style_outline_width(b, pal::kRingPx, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(b, -pal::kRingPx, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_color(b, lv_color_hex(pal::kFocus), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_opa(b, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the store */

void AtlasApp::routes_start()
{
    std::string dir;
    if (demo_) {
        const char *state = std::getenv("APPLAUNCH_STATE_DIR");
        dir = std::string(state && *state ? state : "/tmp") + "/deck-atlas-demo/routes";
    } else {
        dir = atlas::routes_dir();
    }
    rte_.dir = dir;
    rte_.io = std::make_unique<atlas::PosixTrackIo>();
#ifdef CDK_APP_DIR
    if (demo_) {   /* the scenes: made-up routes round the demonstration point (harness builds only) */
        double lat = demo_lat_, lon = demo_lon_;
        if (lat == 0 && lon == 0 && settings_.view.set) {
            lat = settings_.view.lat;
            lon = settings_.view.lon;
        }
        rte_.demo = demo_routes_start(dir, *rte_.io, lat, lon);
        if (auto ro = demo_routes_io(*rte_.demo)) rte_.io = std::move(ro);   /* token rofail: every write fails from now on */
        settings_.routes_on.clear();
        settings_.routes_sent.clear();
        for (const std::string &id : rte_.demo->shown_ids) atlas::set_route_shown(settings_, id, true);
    }
#endif
    rte_.store = std::make_unique<atlas::RoutesStore>(dir, *rte_.io);
    if (!worker_) return;
    auto st = std::make_shared<atlas::RoutesStore>(dir, *rte_.io);
    worker_->submit([this, st]() -> Worker::Done {
        auto rep = std::make_shared<atlas::RoutesLoadReport>(st->load());
        return [this, st, rep] {
            *rte_.store = std::move(*st);
            routes_loaded(*rep);
        };
    });
}

void AtlasApp::routes_loaded(atlas::RoutesLoadReport report)
{
    rte_.ready = true;
    rte_.report = report;
    log_line("routes: %d read (%d damaged, %d not read, %d without a route)", rte_.store->size(), static_cast<int>(report.damaged.size()), report.unreadable,
             report.not_routes);
#ifdef CDK_APP_DIR
    if (demo_ && rte_.demo && !rte_.demo->sent_id.empty())
        if (const atlas::RouteInfo *i = rte_.store->find(rte_.demo->sent_id)) atlas::note_route_sent(settings_, i->id, "20261205", i->shape);
    if (demo_ && rte_.demo) demo_routes_spoil(*rte_.demo, *rte_.store, *rte_.io);   /* token unreadable: a listed file that cannot be read any more */
#endif
    routes_changed();
}

void AtlasApp::routes_changed()
{
    if (!routes_ok()) return;
    std::vector<std::string> ids;
    for (const atlas::RouteInfo &i : rte_.store->list()) ids.push_back(i.id);
    if (atlas::prune_route_choices(settings_, ids)) save_settings();
    sync_shown_routes();
    if (sub_ == Sub::RouteList) {
        if (!dialog_ && !tdlg_ && !sheet_) {   /* the page is built again: the list and the empty state are two layouts */
            clear_page_objects();
            build_routes_list();
        } else {
            refill_routes_list(false);
        }
    }
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

void AtlasApp::routes_tick()
{
    if (sub_ == Sub::RouteEdit && menu_btn_ && !lv_obj_has_flag(menu_btn_, LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(menu_btn_, LV_OBJ_FLAG_HIDDEN);
    /* the launcher hides Atlas or asks it to close while a route is being edited: the route is written now (the destructor writes it too) */
    const bool away = cdk::hidden() || cdk::quit_requested();
    if (away && rte_.editor && !rte_.away_saved) {
        rte_.away_saved = true;
        route_edit_autosave(cdk::quit_requested() ? "closing" : "sent away");
    }
    if (!away) rte_.away_saved = false;
}

bool AtlasApp::route_is_shown(const std::string &id) const { return atlas::route_shown(settings_, id); }

std::string AtlasApp::route_on_gps_text(const std::string &id) const
{
    const atlas::RouteInfo *i = rte_.store ? rte_.store->find(id) : nullptr;
    return atlas::route_on_gps(atlas::route_sent(settings_, id), i ? i->shape : 0);
}

void AtlasApp::set_route_shown(const std::string &id, bool shown)
{
    atlas::set_route_shown(settings_, id, shown);
    save_settings();
    sync_shown_routes();
    if (sub_ == Sub::RouteList) refill_routes_list(false);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

void AtlasApp::toggle_route_shown(const std::string &id)
{
    if (!rte_.store || !rte_.store->find(id)) return;
    set_route_shown(id, !route_is_shown(id));
}

void AtlasApp::hide_all_routes()
{
    if (!rte_.store) return;
    settings_.routes_on.clear();
    save_settings();
    sync_shown_routes();
    if (sub_ == Sub::RouteList) refill_routes_list(false);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
    notice(atlas::txt::kNoticeRtAllHidden);
}

/* ------------------------------------------------------------------------------------------------ the footer (count and buttons) */

int AtlasApp::route_footer_height(const std::string &left, const std::vector<std::string> &labels) const
{
    const lv_font_t *bf = fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_);
    const lv_font_t *cf = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
    int bw = 0;
    for (const std::string &l : labels) bw += std::max(target_ * 3 / 2, text_w(bf, l) + 2 * space_m_) + space_s_;
    const int avail = layout_.roller_w - 2 * space_s_;
    const bool beside = left.empty() || text_w(cf, left) + space_m_ + bw <= avail;
    return target_ + 2 * space_s_ + (beside ? 0 : lv_font_get_line_height(cf) + space_s_ / 2);
}

/* The bottom of a Routes page: the count at the left (above the buttons when they leave no room for it) and the buttons at the right, at their own widths (equal
 * widths when even that does not fit). The buttons are the T114 pages' bar (t114_.buttons, the blue ring, the 400 ms guard against the key that opened the page). */
void AtlasApp::route_footer(const std::string &left, const std::vector<std::string> &labels, int primary, std::vector<std::function<void()>> acts)
{
    const lv_font_t *bf = fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_);
    const lv_font_t *cf = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
    const int pad = space_s_;
    const int avail = layout_.roller_w - 2 * pad;
    int bw = 0;
    for (const std::string &l : labels) bw += std::max(target_ * 3 / 2, text_w(bf, l) + 2 * space_m_) + space_s_;
    const bool beside = left.empty() || text_w(cf, left) + space_m_ + bw <= avail;
    const bool natural = bw - space_s_ <= avail;
    t114_.bar_box = lv_obj_create(page_->root());
    plain(t114_.bar_box);
    lv_obj_set_pos(t114_.bar_box, layout_.roller_x + pad, h_ - target_ - pad);
    lv_obj_set_size(t114_.bar_box, avail, target_);
    lv_obj_set_flex_flow(t114_.bar_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(t114_.bar_box, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(t114_.bar_box, space_s_, 0);
    rte_.count = nullptr;
    if (!left.empty()) {
        lv_obj_t *l = make_label(beside ? t114_.bar_box : page_->root(), caption_px_ + 1, pal::kMuted, false);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_CLIP);
        lv_label_set_text(l, left.c_str());
        if (beside) {
            lv_obj_set_flex_grow(l, 1);
            lv_obj_set_width(l, 0);
            lv_obj_set_style_pad_left(l, space_s_, 0);
        } else {
            lv_obj_set_width(l, avail);
            lv_obj_set_pos(l, layout_.roller_x + pad + space_s_, h_ - target_ - pad - lv_font_get_line_height(cf) - space_s_ / 2);
            t114_.line = l;   /* outside the bar: clear_page_objects deletes it */
        }
        rte_.count = l;
    }
    t114_.buttons.clear();
    t114_.acts = std::move(acts);
    t114_.primary = primary;
    t114_.bar_ms = mono_ms();
    for (std::size_t i = 0; i < labels.size(); ++i) {
        lv_obj_t *b = route_bar_button(t114_.bar_box, labels[i], i, i < t114_.acts.size() && t114_.acts[i], !natural);
        lv_obj_set_style_min_width(b, natural ? target_ * 3 / 2 : 0, 0);
        if (natural) lv_obj_set_style_pad_hor(b, space_m_, 0);
    }
}

lv_obj_t *AtlasApp::route_bar_button(lv_obj_t *parent, const std::string &label, std::size_t index, bool on, bool grow)
{
    lv_obj_t *b = make_button(parent, label.c_str(), nullptr);
    if (grow) {
        lv_obj_set_style_min_width(b, 0, 0);
        lv_obj_set_style_pad_hor(b, space_s_, 0);
        lv_obj_set_width(b, 0);
        lv_obj_set_flex_grow(b, 1);
    }
    lv_obj_set_height(b, target_);
    ring_style(b);
    lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<intptr_t>(index)));
    lv_obj_add_event_cb(b, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        const std::size_t k = static_cast<std::size_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(e))));
        if (mono_ms() - self->t114_.bar_ms < 400) return;   /* the release of the key that opened the page */
        self->post([self, k] {
            if (k >= self->t114_.acts.size() || !self->t114_.acts[k] || self->dialog_ || self->tdlg_ || self->sheet_) return;
            const std::function<void()> fn = self->t114_.acts[k];   /* a copy: the action may build the page again */
            fn();
        });
    }, LV_EVENT_CLICKED, this);
    if (!on) {
        lv_obj_add_state(b, LV_STATE_DISABLED);
        lv_obj_set_style_opa(b, LV_OPA_50, 0);
    } else if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, b);
    }
    t114_.buttons.push_back(b);
    return b;
}

/* Tab and Shift+Tab on a Routes page: the list (or the map in the editor), then the buttons that are on. */
void AtlasApp::route_ring(bool forward)
{
    lv_group_t *g = cdk::input_group();
    if (!g) return;
    std::vector<lv_obj_t *> stops;
    std::vector<bool> off;
    if (list_ && (sub_ == Sub::RouteList || sub_ == Sub::RoutePoints)) {
        stops.push_back(list_->focus_object());
        off.push_back(false);
    } else if (sub_ == Sub::RouteEdit && map_) {
        stops.push_back(map_);
        off.push_back(false);
    }
    for (lv_obj_t *b : t114_.buttons) {
        stops.push_back(b);
        off.push_back(lv_obj_has_state(b, LV_STATE_DISABLED));
    }
    lv_obj_t *cur = lv_group_get_focused(g);
    int at = -1;
    for (std::size_t i = 0; i < stops.size(); ++i)
        if (stops[i] == cur) at = static_cast<int>(i);
    const int to = atlas::t114::ring_step(at, static_cast<int>(stops.size()), forward, off);
    if (to >= 0 && stops[static_cast<std::size_t>(to)] != cur) {
        lv_obj_t *o = stops[static_cast<std::size_t>(to)];
        focus(o);
        if (physical_keyboard() && lv_obj_check_type(o, &lv_button_class)) lv_obj_add_state(o, LV_STATE_FOCUS_KEY);
    }
}

/* ------------------------------------------------------------------------------------------------ the list page */

void AtlasApp::open_routes(bool keep_state)
{
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::RouteList;
    show_tabs(false);
    set_title();
    if (!keep_state) rte_.list_sel_id.clear();
    nav_ms_ = mono_ms();
    build_routes_list();
}

void AtlasApp::build_routes_list()
{
    using namespace atlas;
    const int x = layout_.roller_x, w = layout_.roller_w;
    const bool empty = rte_.ready && rte_.store->size() == 0;
    const bool full = routes_ok() && rte_.store->full();
    const std::string count = rte_.ready ? route_count_text(rte_.store->size()) : std::string(txt::kRtLoading);
    const std::vector<std::string> labels = {txt::kBtnImportGpx, txt::kBtnNewRoute};
    std::vector<std::function<void()>> acts = {[this] { open_routes_import(); }, [this] { route_new(); }};
    if (!rte_.ready || rte_.busy) acts = {nullptr, nullptr};
    if (full) acts[1] = nullptr;   /* 100 routes: New route is dimmed (Ctrl+N says why) */
    const int foot_h = route_footer_height(count, labels);

    if (empty) {
        /* the empty state: a title and a line in the middle of the page */
        page_box_ = lv_obj_create(page_->root());
        plain(page_box_);
        lv_obj_set_pos(page_box_, x, body_y_);
        lv_obj_set_size(page_box_, w, std::max(target_, h_ - body_y_ - foot_h));
        lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(page_box_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(page_box_, space_s_, 0);
        lv_obj_set_style_pad_hor(page_box_, space_m_, 0);
        lv_obj_t *t = make_label(page_box_, body_px_ + 6, pal::kText, true);
        lv_obj_set_width(t, LV_SIZE_CONTENT);
        lv_obj_set_style_max_width(t, w - 2 * space_m_, 0);
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(t, txt::kRtEmptyTitle);
        lv_obj_t *s = make_label(page_box_, caption_px_ + 2, pal::kMuted, true);
        lv_obj_set_width(s, std::min(w - 2 * space_m_, std::max(target_ * 6, w * 2 / 3)));
        lv_obj_set_style_text_align(s, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(s, txt::kRtEmptyText);
        route_footer(count, labels, 1, std::move(acts));
        if (t114_.buttons.size() > 1) t114_focus_button(t114_.buttons[1]);
        return;
    }

    /* the line of hints above the list (the Tracks list's): the longest that fits whole */
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_top(page_box_, space_s_ / 2, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_ / 2, 0);
    {
        const lv_font_t *hf = fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_);
        cp0_ui_list_layout_t ll{};   /* the rows' inset: the hint starts where their text does (and the detail line under the list) */
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, x, 0, w, std::max(1, h_), &ll);
        const int inset = ll.inset;
        std::string pick;
        for (const std::string &v : route_hint_variants(physical_keyboard()))
            if (text_w(hf, v) <= w - 2 * inset) {
                pick = v;
                break;
            }
        if (!pick.empty()) {
            lv_obj_t *hint = make_label(page_box_, caption_px_, pal::kMuted, false);
            lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_CLIP);
            lv_obj_set_width(hint, w - inset);
            lv_obj_set_style_pad_left(hint, inset, 0);
            lv_label_set_text(hint, pick.c_str());
        }
    }
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { routes_activate(id); }); };
    ev.selected = [this](int index) { routes_selected(index); };
    ev.back = [this] { post([this] { back(); }); };
    const lv_font_t *df = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
    const int dh = lv_font_get_line_height(df) + space_s_;
    make_list_below(std::move(ev), dh + foot_h);
    /* the detail line of the highlighted row, under the list */
    rte_.detail = make_label(page_->root(), caption_px_ + 1, pal::kMuted, false);
    lv_label_set_long_mode(rte_.detail, LV_LABEL_LONG_MODE_CLIP);
    {   /* just above the footer (the canvas): the list keeps the room above it */
        const cp0_ui_list_layout_t &dl = list_->layout();
        lv_obj_set_width(rte_.detail, w - 2 * dl.inset);
        lv_obj_set_pos(rte_.detail, x + dl.inset, std::max(dl.y + dl.h + space_s_ / 2, h_ - foot_h - dh + space_s_ / 2));
    }
    route_footer(count, labels, 1, std::move(acts));
    if (rte_.count && full) lv_obj_set_style_text_color(rte_.count, lv_color_hex(pal::kWarn), 0);
    focus(list_->focus_object());
    refill_routes_list(true);
}

void AtlasApp::refill_routes_list(bool reset)
{
    using namespace atlas;
    if (sub_ != Sub::RouteList || !list_) return;
    std::vector<ListRow> rows;
    rte_.row_ids.clear();
    rte_.row_detail.clear();
    rte_.row_detail_short.clear();
    if (!rte_.ready) {
        rows.push_back(ListRow::item(txt::kRtLoading, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
        rte_.row_ids.push_back("");
        rte_.row_detail.push_back("");
        rte_.row_detail_short.push_back("");
    } else {
        for (const RouteInfo &i : rte_.store->list()) {
            const RouteListText t = route_list_text(i, route_is_shown(i.id), route_on_gps_text(i.id), settings_.units);
            rows.push_back(ListRow::item(t.label, t.value, ValueTone::Muted, static_cast<std::intptr_t>(rows.size()) + 1, RowAffordance::Open));   /* grey: the Tracks list's */
            rte_.row_ids.push_back(i.id);
            rte_.row_detail.push_back(t.detail_full);
            rte_.row_detail_short.push_back(t.detail_short);
        }
    }
    drop_cut_values(list_->layout(), rows);
    int sel = 0;
    if (!rte_.list_sel_id.empty())
        for (std::size_t i = 0; i < rte_.row_ids.size(); ++i)
            if (rte_.row_ids[i] == rte_.list_sel_id) sel = static_cast<int>(i);
    if (reset) list_->reset_rows(rows, sel);
    else list_->set_rows(rows);
    routes_bind_taps();
    routes_detail();
    list_refreshed_ = mono_ms();
}

/* The detail line: the highlighted row's points, length, day and what the BLE GPS has, in the longest form that fits whole. */
void AtlasApp::routes_detail()
{
    if (!rte_.detail || !list_) return;
    const int sel = list_->selected();
    std::string text;
    if (sel >= 0 && sel < static_cast<int>(rte_.row_detail.size()) && sel < list_->count() && list_->row(sel).id > 0) {
        const lv_font_t *f = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
        const int avail = lv_obj_get_width(rte_.detail);
        text = rte_.row_detail[static_cast<std::size_t>(sel)];
        if (text_w(f, text) > avail) text = rte_.row_detail_short[static_cast<std::size_t>(sel)];
        if (text_w(f, text) > avail) text.clear();
    }
    lv_label_set_text(rte_.detail, text.c_str());
}

void AtlasApp::routes_selected(int index)
{
    /* a tap on a row's mark (the first tap on a row selects it, and the mark is a target of its own) shows or hides the route */
    const std::int64_t now = mono_ms();
    if (index >= 0 && rte_.press_row == index && now - rte_.press_ms < 900 && rte_.press_x < std::max(target_, list_ ? list_->layout().inset + caption_px_ * 3 : target_) &&
        index < static_cast<int>(rte_.row_ids.size()) && !rte_.row_ids[static_cast<std::size_t>(index)].empty()) {
        const std::string id = rte_.row_ids[static_cast<std::size_t>(index)];
        rte_.press_row = -1;
        post([this, id] {
            if (sub_ == Sub::RouteList && !dialog_ && !sheet_) toggle_route_shown(id);
        });
    }
    routes_detail();
    if (index >= 0 && index < static_cast<int>(rte_.row_ids.size())) rte_.list_sel_id = rte_.row_ids[static_cast<std::size_t>(index)];
}

void AtlasApp::routes_bind_taps()
{
    if (!list_) return;
    lv_obj_t *lo = list_->focus_object();
    for (uint32_t i = 0; i < lv_obj_get_child_count(lo); ++i) {
        lv_obj_t *c = lv_obj_get_child(lo, static_cast<int32_t>(i));
        lv_obj_remove_event_cb_with_user_data(c, nullptr, this);
        lv_obj_add_event_cb(c, [](lv_event_t *e) {
            auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
            lv_obj_t *row = lv_event_get_current_target_obj(e);
            lv_indev_t *ind = lv_indev_active();
            if (!ind || lv_indev_get_type(ind) != LV_INDEV_TYPE_POINTER) return;
            lv_point_t p{0, 0};
            lv_indev_get_point(ind, &p);
            lv_area_t a;
            lv_obj_get_coords(row, &a);
            self->rte_.press_row = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(row)));
            self->rte_.press_x = p.x - a.x1;
            self->rte_.press_ms = mono_ms();
        }, LV_EVENT_PRESSED, this);
    }
}

void AtlasApp::routes_activate(std::intptr_t id)
{
    if (dialog_ || tdlg_ || sheet_) return;
    if (id <= 0 || id > static_cast<std::intptr_t>(rte_.row_ids.size())) return;
    const int index = static_cast<int>(id) - 1;
    const std::string rid = rte_.row_ids[static_cast<std::size_t>(index)];
    if (rid.empty()) return;
    const std::int64_t now = mono_ms();
    if (rte_.press_row == index && now - rte_.press_ms < 900 && rte_.press_x < std::max(target_, list_ ? list_->layout().inset + caption_px_ * 3 : target_)) {
        rte_.press_row = -1;
        toggle_route_shown(rid);   /* the second tap on the mark of the highlighted row */
        return;
    }
    open_route(rid);
}

/* ------------------------------------------------------------------------------------------------ a row's options */

void AtlasApp::open_routes_sheet(const std::string &id)
{
    if (dialog_ || tdlg_ || sheet_ || !rte_.ready) return;
    const atlas::RouteInfo *r = id.empty() ? nullptr : rte_.store->find(id);
    const bool kb = physical_keyboard();
    auto key = [kb](const char *k) { return kb ? std::string(k) : std::string(); };
    std::vector<ListRow> rows;
    if (r) {
        rows.push_back(ListRow::item(route_is_shown(id) ? atlas::txt::kActHideMap : atlas::txt::kActShowMap, key("Space"), ValueTone::Muted, kShTog, RowAffordance::Action));
        rows.push_back(ListRow::item(atlas::txt::kActRename, key("Ctrl+R"), ValueTone::Muted, kShRename, RowAffordance::Open));
        rows.push_back(ListRow::item(atlas::txt::kActExportRoute, "", ValueTone::Muted, kShExportOne, RowAffordance::Open));
    }
    if (rte_.store->size() > 0) rows.push_back(ListRow::item(atlas::txt::kActHideAllRoutes, key("H"), ValueTone::Muted, kShHideAll, RowAffordance::Action));
    rows.push_back(ListRow::item(atlas::txt::kActImportGpx, "", ValueTone::Muted, kShImport, RowAffordance::Open));
    if (rte_.store->size() > 0) rows.push_back(ListRow::item(atlas::txt::kActExportRoutes, "", ValueTone::Muted, kShExportAll, RowAffordance::Open));
    if (r) rows.push_back(ListRow::item(atlas::txt::kActDelete, atlas::txt::kActAsks, ValueTone::Bad, kShDelete, RowAffordance::Action));
    rte_.last_sheet_id = id;
    open_sheet(r ? r->name : std::string(atlas::txt::kTitleRoutes), std::move(rows), [this, id](std::intptr_t row) {
        switch (row) {
        case kShTog: toggle_route_shown(id); break;
        case kShRename: ask_route_rename(id); break;
        case kShExportOne: open_export_routes(Origin::Routes, id, false); break;
        case kShHideAll: hide_all_routes(); break;
        case kShImport: open_routes_import(); break;
        case kShExportAll: open_export_routes(Origin::Routes, "", true); break;
        case kShDelete: confirm_route_delete(id); break;
        default: break;
        }
    });
}

/* ------------------------------------------------------------------------------------------------ the route page */

void AtlasApp::open_route(const std::string &id)
{
    if (!routes_ok() || !rte_.store->find(id)) return;
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::Route;
    rte_.page_id = id;
    rte_.list_sel_id = id;
    show_tabs(false);
    set_title();
    nav_ms_ = mono_ms();
    build_route_page();
}

void AtlasApp::build_route_page()
{
    using namespace atlas;
    const RouteInfo *r = rte_.store ? rte_.store->find(rte_.page_id) : nullptr;
    if (!r) return;
    const int x = layout_.roller_x, w = layout_.roller_w;
    const bool shown = route_is_shown(r->id);
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_ / 2, 0);
    lv_obj_set_style_pad_bottom(page_box_, 2, 0);
    lv_obj_set_style_pad_hor(page_box_, space_s_, 0);
    /* the card: the route's name (its head, in the app's fonts: every script; one line, a long name ends with dots), then Length, Points, Legs and
     * On BLE GPS (two columns when they fit). The header says "Route" at every size: its font has no glyphs for every script */
    std::vector<t114::CardRow> crows;
    for (const RouteCardRow &c : route_card_rows(*r, route_on_gps_text(r->id), settings_.units)) crows.push_back({c.name, c.value, false});
    t114_card(page_box_, r->name, std::string(), pal::kMuted, crows, std::string());
    if (t114_.head) {
        lv_label_set_long_mode(t114_.head, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(t114_.head, lv_font_get_line_height(fonts_ ? fonts_->label(body_px_ + 2) : cp0_ui_font_px(body_px_ + 2)));
    }
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    /* the line of the hidden actions at the bottom: the longest that fits */
    const lv_font_t *mf = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
    std::string more;
    for (const std::string &v : route_more_variants(physical_keyboard()))
        if (text_w(mf, v) <= w - 2 * space_m_) {
            more = v;
            break;
        }
    const int mh = more.empty() ? 0 : lv_font_get_line_height(mf) + space_s_ / 2;
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { route_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(txt::kActShowMap, shown ? txt::kShown : txt::kHidden, ValueTone::Muted, kRpShow, RowAffordance::Action));
    rows.push_back(ListRow::item(txt::kActZoomRoute, "", ValueTone::Normal, kRpZoom, RowAffordance::Action));
    rows.push_back(ListRow::item(txt::kActEditPoints, count_label(static_cast<std::uint64_t>(std::max(0, r->points))), ValueTone::Muted, kRpEdit, RowAffordance::Open));
    rows.push_back(ListRow::item(txt::kActSendRoute, "", ValueTone::Normal, kRpSend, RowAffordance::Open));
    rows.push_back(ListRow::item(txt::kActFollowGps, "", ValueTone::Normal, kRpFollow, RowAffordance::Open));   /* 0.8.0: Follow on BLE GPS (atlas_route_follow.cpp) */
    {   /* the actions: whole rows when all of them fit; else the list's last row is cut in half by its bottom edge, through its words (the cue of a
         * list that scrolls, design checklist D-18, with the list's scrollbar: Send to BLE GPS is below), never a row that looks whole */
        list_.reset();
        const int avail = std::max(1, h_ - list_top_ - mh);
        cp0_ui_list_layout_t ll{};
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, list_top_, layout_.roller_w, avail, &ll);
        int hh = avail;
        if (ll.row_h > 0) {
            const int whole = avail / ll.row_h, n = static_cast<int>(rows.size()), half = ll.row_h / 2;
            if (whole >= n) hh = whole * ll.row_h;
            else if ((avail - half) / ll.row_h >= 1) hh = (avail - half) / ll.row_h * ll.row_h + half;
        }
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, list_top_, layout_.roller_w, hh, &ll);
        list_ = std::make_unique<cp0::ui::CompactList>(page_->root(), ll, std::move(ev), cp0::ui::CompactListOptions{false, false, ""});
    }
    drop_cut_values(list_->layout(), rows);
    rows[0].value = shown ? txt::kShown : txt::kHidden;   /* the row's state stays at every size (the list gives the value its room first) */
    for (const char *v : {txt::kShown, txt::kHidden}) {   /* the long words would be cut beside the wider state: "On map" (either state, no jump) */
        std::vector<ListRow> one = {ListRow::item(txt::kActShowMap, v, ValueTone::Muted, kRpShow, RowAffordance::Action)};
        drop_cut_values(list_->layout(), one);
        if (one[0].value.empty()) rows[0].label = txt::kActShowMapShort;
    }
    list_->reset_rows(rows, 0);
    if (!more.empty()) {
        rte_.more = make_label(page_->root(), caption_px_ + 1, pal::kMuted, false);
        lv_label_set_long_mode(rte_.more, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(rte_.more, w - 2 * space_m_);
        lv_label_set_text(rte_.more, more.c_str());
        const cp0_ui_list_layout_t &ll = list_->layout();
        lv_obj_set_pos(rte_.more, x + space_m_, std::max(ll.y + ll.h + space_s_ / 2, h_ - mh));
    }
    focus(list_->focus_object());
}

void AtlasApp::route_activate(std::intptr_t id)
{
    if (dialog_ || tdlg_ || sheet_) return;
    switch (id) {
    case kRpShow: {
        const int sel = list_ ? list_->selected() : 0;
        toggle_route_shown(rte_.page_id);
        clear_page_objects();
        build_route_page();
        if (list_) list_->select(sel, false);
        break;
    }
    case kRpZoom: zoom_to_route(rte_.page_id); break;
    case kRpEdit: route_edit(rte_.page_id); break;
    case kRpSend: route_send(rte_.page_id); break;
    case kRpFollow: route_follow(rte_.page_id); break;
    default: break;
    }
}

void AtlasApp::open_route_page_sheet()
{
    const atlas::RouteInfo *r = rte_.store ? rte_.store->find(rte_.page_id) : nullptr;
    if (!r || dialog_ || tdlg_ || sheet_) return;
    const bool kb = physical_keyboard();
    auto key = [kb](const char *k) { return kb ? std::string(k) : std::string(); };
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(atlas::txt::kActNavControls, "", ValueTone::Muted, kPsNav, RowAffordance::Open));   /* the controls sheet (atlas_route_follow.cpp) */
    rows.push_back(ListRow::item(atlas::txt::kActRename, key("Ctrl+R"), ValueTone::Muted, kPsRename, RowAffordance::Open));
    rows.push_back(ListRow::item(atlas::txt::kActExportGpx, key("Ctrl+E"), ValueTone::Muted, kPsExport, RowAffordance::Open));
    rows.push_back(ListRow::item(atlas::txt::kActDelete, atlas::txt::kActAsks, ValueTone::Bad, kPsDelete, RowAffordance::Action));
    const std::string id = r->id;
    open_sheet(r->name, std::move(rows), [this, id](std::intptr_t row) {
        switch (row) {
        case kPsRename: ask_route_rename(id); break;
        case kPsExport: open_export_routes(Origin::RoutePage, id, false); break;
        case kPsDelete: confirm_route_delete(id); break;
        case kPsNav: open_nav_sheet(id); break;
        default: break;
        }
    });
}

void AtlasApp::zoom_to_route(const std::string &id)
{
    const atlas::RouteInfo *r = rte_.store ? rte_.store->find(id) : nullptr;
    if (!r) return;
    if (!r->has_box) {
        notice(atlas::txt::kNoticeRtCannotShow, true);
        return;
    }
    atlas::Box b = r->box;
    const double dlat = std::max(0.0005, (b.north - b.south) * 0.12), dlon = std::max(0.0005, (b.east - b.west) * 0.12);   /* a margin: the line is not on the edge */
    b.north = std::min(atlas::kMaxLat, b.north + dlat);
    b.south = std::max(-atlas::kMaxLat, b.south - dlat);
    b.east += dlon;
    b.west -= dlon;
    if (follow_.on()) set_follow(false);
    if (!route_is_shown(id)) set_route_shown(id, true);
    set_tab(Tab::Map);
    if (!map_) return;
    int zmin = 0, zmax = 18;
    cp0_map_get_zoom_range(map_, &zmin, &zmax);
    const atlas::Fit f = atlas::fit_box(b, w_, view_h_, cp0_map_get_scale(map_), zmin, std::min(zmax, 18));
    cp0_map_set_zoom(map_, f.zoom);
    set_visible_center(f.lat, f.lon);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

void AtlasApp::ask_route_rename(const std::string &id)
{
    const atlas::RouteInfo *r = rte_.store ? rte_.store->find(id) : nullptr;
    if (!r || dialog_ || tdlg_ || rte_.busy) return;
    tdlg_plain_ = false;   /* a name over 24 bytes shows the Places' note of what the BLE GPS keeps */
    tdlg_tones_ = true;    /* the hint grey, that note amber (not the toolkit's green) */
    ask_text_dialog(atlas::txt::kRtRenameTitle, {}, r->name, true, atlas::txt::kRtRenameHint, atlas::txt::kSave, [this, id](const std::string &text) -> std::string {
        if (atlas::clean_route_name(text).empty()) return atlas::txt::kNameNeeded;
        const atlas::RouteResult res = rte_.store->rename(id, text);
        if (res != atlas::RouteResult::Ok) return atlas::txt::kNoticeReadOnly;
        notice(atlas::txt::kNoticeRenamed);
        rte_.list_sel_id = id;
        routes_changed();
        if (sub_ == Sub::Route) {
            const int sel = list_ ? list_->selected() : 0;
            clear_page_objects();   /* the new name is the card's head */
            build_route_page();
            if (list_) list_->select(sel, false);
        }
        return "";
    });
}

void AtlasApp::confirm_route_delete(const std::string &id)
{
    const atlas::RouteInfo *r = rte_.store ? rte_.store->find(id) : nullptr;
    if (!r || dialog_ || tdlg_ || rte_.busy) return;
    choice_dialog(atlas::route_delete_title(r->name), atlas::route_delete_lines(*r, settings_.units),
                  {{atlas::txt::kCancel, ButtonRole::Primary},
                   {demo_ ? std::string(atlas::txt::kActDelete) + " " : std::string(atlas::txt::kActDelete), ButtonRole::Destructive}},
                  {nullptr, [this, id] { delete_route(id); }}, 0, 0);
}

void AtlasApp::delete_route(const std::string &id)
{
    const atlas::RouteInfo *r = rte_.store ? rte_.store->find(id) : nullptr;
    if (!r || rte_.busy) return;
    const std::string name = r->name;
    const atlas::RouteResult res = rte_.store->remove(id);
    if (res != atlas::RouteResult::Ok) {
        notice(atlas::txt::kNoticeReadOnly, true);
        return;
    }
    log_line("route deleted (%d left)", rte_.store->size());
    notice(atlas::name_notice(name, atlas::txt::kNoticeRtDeleted, 22));
    rte_.shown.erase(id);
    if (rte_.list_sel_id == id) rte_.list_sel_id.clear();
    routes_changed();
    if (sub_ == Sub::Route) open_routes(true);
}

/* ------------------------------------------------------------------------------------------------ the hold and the keys */

void AtlasApp::routes_hold(int x, int y)
{
    (void)x;
    if (!list_) return;
    lv_area_t a;
    lv_obj_get_coords(list_->focus_object(), &a);
    const int row = (y - a.y1 + static_cast<int>(lv_obj_get_scroll_y(list_->focus_object()))) / std::max(1, list_->layout().row_h);
    const bool on_row = row >= 0 && row < list_->count() && list_->row(row).id > 0;
    if (sub_ == Sub::RouteList) {
        std::string id;
        if (on_row && row < static_cast<int>(rte_.row_ids.size())) {
            id = rte_.row_ids[static_cast<std::size_t>(row)];
            list_->select(row, false);
        }
        open_routes_sheet(id);
    } else if (sub_ == Sub::Route) {
        open_route_page_sheet();
    } else if (sub_ == Sub::RoutePoints && on_row) {
        list_->select(row, false);
        open_route_point_sheet(row);
    }
}

/* The keys of the Routes pages; true when the key was used. The pages with a button bar take Tab (the ring), Left and Right (between the buttons), Up (back to the
 * list) and Esc on a button, as the T114 pages do. */
bool AtlasApp::routes_key(const key_item &item)
{
    const bool ctrl = (item.mods & KBD_MOD_CTRL) != 0, shift = (item.mods & KBD_MOD_SHIFT) != 0, alt = (item.mods & (KBD_MOD_ALT | KBD_MOD_LOGO)) != 0;
    const char ch = item.utf8[0] && !item.utf8[1] ? item.utf8[0] : 0;
    const unsigned k = item.key_code;
    if (alt) return false;
    if (sub_ == Sub::None && tab_ == Tab::Map && map_) {
        if (!ctrl && (k == KEY_U || ch == 'u' || ch == 'U')) {
            post([this] {
                if (sub_ == Sub::None && !dialog_ && !sheet_ && !tdlg_) open_routes(false);
            });
            return true;
        }
        return false;
    }
    const bool mine = sub_ == Sub::RouteList || sub_ == Sub::Route || sub_ == Sub::RouteEdit || sub_ == Sub::RoutePoints || sub_ == Sub::RoutePlace;
    if (!mine) return false;
    rte_.press_row = -1;   /* a key is not a tap on a mark */
    lv_group_t *g = cdk::input_group();
    lv_obj_t *cur = g ? lv_group_get_focused(g) : nullptr;
    int on_btn = -1;
    for (std::size_t i = 0; i < t114_.buttons.size(); ++i)
        if (t114_.buttons[i] == cur) on_btn = static_cast<int>(i);
    if (!t114_.buttons.empty() && !ctrl) {
        if (k == KEY_TAB) {
            route_ring(!shift);
            return true;
        }
        if (on_btn >= 0) {
            if (k == KEY_ESC) {
                post([this] { back(); });
                return true;
            }
            if (k == KEY_LEFT || k == KEY_RIGHT) {
                std::vector<bool> off;
                for (lv_obj_t *b : t114_.buttons) off.push_back(lv_obj_has_state(b, LV_STATE_DISABLED));
                const int to = atlas::t114::ring_step(on_btn, static_cast<int>(t114_.buttons.size()), k == KEY_RIGHT, off);
                if (to >= 0 && to != on_btn) t114_focus_button(t114_.buttons[static_cast<std::size_t>(to)]);
                return true;
            }
            if (k == KEY_UP) {
                if (list_) focus(list_->focus_object());
                else if (sub_ == Sub::RouteEdit && map_) focus(map_);
                return true;
            }
            if (k == KEY_DOWN) return true;
        }
    }
    const int sel = list_ ? list_->selected() : -1;
    if (sub_ == Sub::RouteList) {
        std::string id;
        if (sel >= 0 && sel < static_cast<int>(rte_.row_ids.size())) id = rte_.row_ids[static_cast<std::size_t>(sel)];
        if (ctrl && k == KEY_O) {
            post([this, id] { open_routes_sheet(id); });
            return true;
        }
        if (ctrl && k == KEY_N) {   /* the list's New route button, by key */
            post([this] { route_new(); });
            return true;
        }
        if (ctrl && k == KEY_R) {
            if (!id.empty()) post([this, id] { ask_route_rename(id); });
            return true;
        }
        if (ctrl && k == KEY_S) {
            if (!id.empty()) post([this, id] { route_send(id); });
            return true;
        }
        if (ctrl) return false;
        if (k == KEY_SPACE || ch == ' ') {
            if (!id.empty()) post([this, id] { if (sub_ == Sub::RouteList && !dialog_ && !sheet_) toggle_route_shown(id); });
            return true;
        }
        if (k == KEY_H || ch == 'h' || ch == 'H') {
            post([this] { if (sub_ == Sub::RouteList && !dialog_ && !sheet_ && rte_.ready && rte_.store->size() > 0) hide_all_routes(); });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::Route) {
        if (ctrl && k == KEY_O) {
            post([this] { open_route_page_sheet(); });
            return true;
        }
        if (ctrl && k == KEY_R) {
            post([this] { ask_route_rename(rte_.page_id); });
            return true;
        }
        if (ctrl && k == KEY_E) {
            post([this] { open_export_routes(Origin::RoutePage, rte_.page_id, false); });
            return true;
        }
        if (ctrl && k == KEY_S) {
            post([this] { route_send(rte_.page_id); });
            return true;
        }
        if (ctrl) return false;
        if (k == KEY_SPACE || ch == ' ') {
            post([this] { if (sub_ == Sub::Route && !dialog_ && !sheet_) route_activate(kRpShow); });
            return true;
        }
        if (k == KEY_G || ch == 'g' || ch == 'G') {   /* Z is the deck's Left key: G goes to the route, as on the track page */
            post([this] { zoom_to_route(rte_.page_id); });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::RouteEdit) {
        const bool on_map = cur && cur == map_;
        if ((ctrl && k == KEY_Z) || (!ctrl && k == KEY_BACKSPACE)) {
            post([this] { if (sub_ == Sub::RouteEdit && !dialog_) route_undo(); });
            return true;
        }
        if (ctrl) return false;
        if (k == KEY_ENTER && on_map) {
            post([this] { if (sub_ == Sub::RouteEdit && !dialog_) route_add_here(); });
            return true;
        }
        if (k == KEY_P || ch == 'p' || ch == 'P') {
            post([this] { if (sub_ == Sub::RouteEdit && !dialog_) open_route_place(); });
            return true;
        }
        if (k == KEY_L || ch == 'l' || ch == 'L') {
            post([this] { if (sub_ == Sub::RouteEdit && !dialog_) open_route_points(); });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::RoutePoints) {
        if (ctrl && k == KEY_O) {
            post([this, sel] { if (sub_ == Sub::RoutePoints && sel >= 0) open_route_point_sheet(sel); });
            return true;
        }
        return false;
    }
    return false;
}

} // namespace atlasui
