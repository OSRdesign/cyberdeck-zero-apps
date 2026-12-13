/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: Send to BLE GPS (0.7.0, P5a phase B). The only file of the app that reads the device's routes and writes one. The route page's Send to BLE GPS
 * opens the BLE GPS page (its link card, the session of the T114 pages); when the link is up and HELLO answered, the device's routes are listed (read only),
 * the route is planned (core/navlink_route_plan.hpp) and the Send preview shows the plan's and the device's real numbers (core/route_send_model.hpp). Nothing is
 * written before the preview's last button: its Send makes the ConfirmedRouteSend (confirm(), the one call) and hands it to Client::send_route (the one call). The
 * run page is the T114 pages' (the bar, the count, Cancel); Cancel, Esc, leaving the page or the app hidden cancel through the client (it aborts its own unfinished
 * upload, the owner's ruling). Nothing on the device is changed or removed; a route of the same name stays and the preview says so in amber.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "app.hpp"
#include "places_text.hpp"
#include "route_send_model.hpp"
#include "routes_page.hpp"
#include "t114_model.hpp"
#include "t114_text.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <ctime>

namespace atlasui {

namespace {

std::int64_t clock_now(bool demo) { return demo ? 1796507763 : static_cast<std::int64_t>(std::time(nullptr)); }

constexpr std::uint32_t kAmberBox = 0x2A2210;   /* the canvas's notice box */

} // namespace

void AtlasApp::route_send(const std::string &id)
{
    const atlas::RouteInfo *i = rte_.store ? rte_.store->find(id) : nullptr;
    if (!i || dialog_ || tdlg_ || rte_.busy) return;
    if (i->too_long) {
        notice(atlas::txt::kNoticeRtTooLong, true);
        return;
    }
    close_sheet();
    rte_.send_id = id;
    rte_.page_id = id;
    rte_.conf.reset();
    rte_.dev.clear();
    t114_.origin = Origin::RoutePage;
    t114_.back = T114Back::Origin;
    t114_.goal = T114Goal::Route;
    t114_open_page();
    t114_.pending = true;   /* after the page: the link and HELLO come, then the device's routes, then the preview */
}

void AtlasApp::route_read()
{
    if (t114_ready() && t114_.client->busy()) return;   /* a HELLO is on its way: the next tick is the one */
    if (!t114_ready()) {
        t114_ask_state();
        return;
    }
    atlas::Route r;
    if (!rte_.store || rte_.store->load_route(rte_.send_id, r) != atlas::RouteResult::Ok) {
        t114_say(atlas::txt::kNoticeRtCannotShow, std::string(), {{atlas::txt::kOk, [this] { t114_leave(); }}});
        return;
    }
    rte_.send_route = std::move(r);
    rte_.dev_info = atlas::navlink::route_device_info(t114_.hello.hello);
    rte_.dev.clear();
    rte_.conf.reset();
    t114_.goal = T114Goal::Route;
    t114_.writing = false;
    if (!rte_.dev_info.routes) {   /* the firmware keeps no routes: the preview says so, nothing is read */
        rte_.plan = atlas::navlink::plan_route_send(rte_.send_route, rte_.dev, rte_.dev_info, false);
        show_route_preview();
        return;
    }
    t114_.running = true;
    t114_.stopping = false;
    t114_.done = 0;
    t114_.total = static_cast<std::size_t>(std::max(0, rte_.dev_info.rt_count));
    t114_.current.clear();
    show_t114_run(atlas::txt::kReadingHead, std::string(), true);
    t114_.client->list_routes([this](const atlas::navlink::Progress &p) { t114_progress(p); }, [this](const atlas::navlink::RouteListResult &res) {
        auto copy = std::make_shared<atlas::navlink::RouteListResult>(res);
        post([this, copy] { route_read_done(*copy); });   /* never inside the client's own call */
    });
}

void AtlasApp::route_read_done(const atlas::navlink::RouteListResult &r)
{
    using atlas::navlink::Outcome;
    if (!t114_.session || !t114_.client) return;
    t114_.running = false;
    t114_.stopping = false;
    if (sub_ != Sub::T114Run) return;
    if (r.outcome == Outcome::Cancelled) {
        t114_open_page();
        return;
    }
    if (r.outcome == Outcome::FirmwareOld) {   /* the firmware answered that it keeps no routes: the preview says so */
        if (t114_.session) t114_.session->bt().note_firmware_old();
        rte_.dev_info.routes = false;
        rte_.plan = atlas::navlink::plan_route_send(rte_.send_route, {}, rte_.dev_info, false);
        show_route_preview();
        return;
    }
    if (!r.complete()) {
        const atlas::t114::Words w = atlas::t114::read_failure(r.outcome == Outcome::Ok ? Outcome::Malformed : r.outcome, t114_.fw);
        t114_say(w.title, w.text, {{atlas::txt::kOk, [this] { t114_open_page(); }}});
        return;
    }
    rte_.dev = r.items;
    log_line("routes: the BLE GPS lists %d route(s)", static_cast<int>(r.items.size()));
    rte_.plan = atlas::navlink::plan_route_send(rte_.send_route, rte_.dev, rte_.dev_info, r.complete());
    show_route_preview();
}

/* The Send preview: the card (what goes, the device's room), the amber box (nothing on the device changes; the same name; the cuts and the fit) or the
 * problem that stops it, and at the bottom "Nothing is written before Send" with Cancel (the focus) and Send 1 route. */
void AtlasApp::show_route_preview()
{
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::RoutePreview;
    show_tabs(false);
    set_title();
    const atlas::rsend::Preview v = atlas::rsend::preview(rte_.plan, rte_.dev_info, rte_.dev, settings_.units);
    log_line("routes: preview (%d of %d points, %s)", rte_.plan.points_sent, rte_.plan.points_in, v.blocked ? "blocked" : "can send");
    const std::vector<std::string> labels = {atlas::txt::kCancel, v.button};
    const int foot_h = route_footer_height(v.footer, labels);
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, h_ - body_y_ - foot_h);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_ / 2, 0);
    lv_obj_set_style_pad_hor(page_box_, space_s_, 0);
    lv_obj_add_flag(page_box_, LV_OBJ_FLAG_SCROLLABLE);   /* a long notice on a small screen scrolls (Up and Down, a drag) */
    lv_obj_set_scroll_dir(page_box_, LV_DIR_VER);
    {   /* the cue that more is below: the lists' thin bar at the right edge, shown for as long as the page is taller than its room (not only while it
         * moves: the buttons are reachable without scrolling, so the bar says the notes go on) */
        cp0_ui_list_layout_t ll{};
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, 0, 0, std::max(1, layout_.roller_w), std::max(1, h_), &ll);
        lv_obj_set_scrollbar_mode(page_box_, LV_SCROLLBAR_MODE_AUTO);
        lv_obj_set_style_width(page_box_, ll.scrollbar_w, LV_PART_SCROLLBAR);
        lv_obj_set_style_pad_right(page_box_, ll.scrollbar_pad, LV_PART_SCROLLBAR);
        lv_obj_set_style_pad_top(page_box_, ll.scrollbar_pad, LV_PART_SCROLLBAR);
        lv_obj_set_style_pad_bottom(page_box_, ll.scrollbar_pad, LV_PART_SCROLLBAR);
        lv_obj_set_style_bg_color(page_box_, lv_color_hex(CP0_UI_LIST_SCROLLBAR_RGB), LV_PART_SCROLLBAR);
        lv_obj_set_style_bg_opa(page_box_, LV_OPA_COVER, LV_PART_SCROLLBAR);
        lv_obj_set_style_radius(page_box_, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
    }
    t114_card(page_box_, v.head, std::string(), pal::kMuted, v.rows, std::string());
    const int tw = layout_.roller_w - 2 * space_s_;
    lv_obj_t *box = lv_obj_create(page_box_);
    plain(box);
    lv_obj_set_size(box, tw, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(box, lv_color_hex(v.blocked ? pal::kPanel : kAmberBox), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S], 0);
    lv_obj_set_style_pad_all(box, space_s_, 0);
    lv_obj_set_style_pad_row(box, space_s_ / 2, 0);
    lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
    if (v.blocked) {
        lv_obj_t *t = make_label(box, body_px_, pal::kBad, true);
        lv_obj_set_width(t, lv_pct(100));
        lv_label_set_text(t, v.problem_title.c_str());
        lv_obj_t *s = make_label(box, caption_px_ + 1, pal::kText, true);
        lv_obj_set_width(s, lv_pct(100));
        lv_label_set_text(s, v.problem_text.c_str());
    } else {
        for (const std::string &n : v.notes) {
            lv_obj_t *l = make_label(box, caption_px_ + 1, pal::kWarn, true);
            lv_obj_set_width(l, lv_pct(100));
            lv_label_set_text(l, n.c_str());
        }
    }
    std::vector<std::function<void()>> acts = {[this] { back(); }, nullptr};
    if (!v.blocked) acts[1] = [this] { route_do_send(); };   /* the only way to a write */
    route_footer(v.footer, labels, 0, std::move(acts));
    if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[0]);   /* the focus starts on Cancel (the canvas): Enter alone never sends */
}

void AtlasApp::route_do_send()
{
    if (sub_ != Sub::RoutePreview || !rte_.plan.ok()) return;
    if (!t114_ready() || t114_.client->busy()) {
        t114_ask_state();
        return;
    }
    /* the only way to a write: the plan the user just looked at, confirmed by the button that was pressed */
    rte_.conf = atlas::navlink::confirm(rte_.plan);
    if (!rte_.conf) return;
    t114_.goal = T114Goal::Route;
    t114_.running = true;
    t114_.stopping = false;
    t114_.writing = true;
    t114_.done = 0;
    t114_.total = rte_.conf->points().size();
    t114_.current = rte_.send_route.name;
    show_t114_run(atlas::txt::kSendingHead, t114_.current, true);
    log_line("routes: sending one route (%d points)", static_cast<int>(t114_.total));
    t114_.client->send_route(*rte_.conf, [this](const atlas::navlink::Progress &p) { t114_progress(p); }, [this](const atlas::navlink::RouteSendResult &res) {
        auto copy = std::make_shared<atlas::navlink::RouteSendResult>(res);
        post([this, copy] { route_send_done(*copy); });
    });
}

void AtlasApp::route_send_done(const atlas::navlink::RouteSendResult &r)
{
    if (!t114_.session || !t114_.client) return;
    t114_.running = false;
    t114_.stopping = false;
    t114_.writing = false;
    rte_.conf.reset();
    log_line("routes: send ended (%d of %d points acknowledged, %s%s)", static_cast<int>(r.acked), static_cast<int>(r.total), r.committed ? "stored" : "not stored",
             r.abort_sent ? ", aborted" : "");
    if (r.outcome == atlas::navlink::Outcome::FirmwareOld) t114_.session->bt().note_firmware_old();
    if (r.committed) {   /* the record of this send: the route page's "On BLE GPS", and the id it got there (0.8.0: Follow route finds it) */
        if (const atlas::RouteInfo *i = rte_.store ? rte_.store->find(rte_.send_id) : nullptr) {
            atlas::note_route_sent(settings_, i->id, atlas::rsend::sent_day(clock_now(demo_)), i->shape, r.id);
            save_settings();
        }
    }
    if (t114_.hello_ok) t114_start_hello();
    const atlas::t114::Words w = atlas::rsend::outcome(r, rte_.send_route.name, rte_.plan.length_m, settings_.units);
    if (w.again) {
        t114_say(w.title, w.text, {{atlas::txt::kBtnClose, [this] { t114_leave(); }}, {atlas::txt::kBtnSendAgain, [this] {
                                                                                     t114_open_page();
                                                                                     t114_.pending = true;   /* the same route: link, listing, a new preview */
                                                                                 }}});
    } else {
        t114_say(w.title, w.text, {{atlas::txt::kOk, [this] { t114_leave(); }}});
    }
}

} // namespace atlasui
