/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase B): the pages on top of the NavLink client (core/navlink_*.hpp, phase A). The T114 page with
 * its link card, Send (choose, pick, preview, progress, result), Receive (reading, preview and pick, result) and Back up to a file. The
 * words and every decision are core/t114_model.* (unit tested); this file only draws them and drives the session.
 *
 * The rules (docs/decisions.md "T114 waypoints, P2"): the preview comes before any write, on both sides; the only write to the T114 is
 * Client::send() with the ConfirmedSend that confirm() makes when the preview's last button is pressed (t114_do_send, the one call);
 * nothing here deletes, pairs, trusts, removes, scans or powers anything. Keys do everything (touch too); the focus ring is the blue of
 * the other pages. The session (BlueZ on a thread of its own) lives while a T114 page is open.
 */
#include "atlas_app.hpp"
#include "atlas_t114_demo.hpp"
#include "atlas_util.hpp"

#include "app.hpp"
#include "format.hpp"
#include "keyboard_input.h"
#include "places_gpx.hpp"
#include "places_model.hpp"
#include "routes_text.hpp"
#include "t114_model.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <unistd.h>

namespace atlasui {

namespace {

using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;
namespace t114 = atlas::t114;

enum : std::intptr_t { kRowSend = 1, kRowRecv = 2, kRowBackup = 3 };
enum : std::intptr_t { kChAll = 1, kChView = 2, kChPick = 3 };
enum : std::intptr_t { kBkWhat = 1, kBkWhere = 2, kBkFile = 3, kBkSave = 4 };

ValueTone vt(t114::Tone t)
{
    switch (t) {
    case t114::Tone::Ok: return ValueTone::Ok;
    case t114::Tone::Warn: return ValueTone::Warn;
    case t114::Tone::Bad: return ValueTone::Bad;
    case t114::Tone::Muted: return ValueTone::Muted;
    default: return ValueTone::Normal;
    }
}

std::uint32_t tone_rgb(t114::Tone t)
{
    switch (t) {
    case t114::Tone::Ok: return pal::kOk;
    case t114::Tone::Warn: return pal::kWarn;
    case t114::Tone::Bad: return pal::kBad;
    case t114::Tone::Muted: return pal::kMuted;
    default: return pal::kText;
    }
}

const char *kBoxOn = "\xE2\x98\x91 ";    /* U+2611 */
const char *kBoxOff = "\xE2\x98\x90 ";   /* U+2610 */

std::int64_t clock_now(bool demo) { return demo ? 1796507763 : static_cast<std::int64_t>(std::time(nullptr)); }

void ring_style(lv_obj_t *b)
{
    lv_obj_set_style_outline_width(b, pal::kRingPx, LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_pad(b, -pal::kRingPx, LV_STATE_FOCUS_KEY);   /* inside the button: nothing clips it */
    lv_obj_set_style_outline_color(b, lv_color_hex(pal::kFocus), LV_STATE_FOCUS_KEY);
    lv_obj_set_style_outline_opa(b, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
}

void set_enabled(lv_obj_t *b, bool on)
{
    if (!b) return;
    if (on) lv_obj_remove_state(b, LV_STATE_DISABLED);
    else lv_obj_add_state(b, LV_STATE_DISABLED);
    lv_obj_set_style_opa(b, on ? LV_OPA_COVER : LV_OPA_50, 0);
}

void set_button_text(lv_obj_t *b, const std::string &t)
{
    if (b && lv_obj_get_child_count(b) > 0) lv_label_set_text(lv_obj_get_child(b, 0), t.c_str());
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the session */

bool AtlasApp::t114_family() const
{
    switch (sub_) {
    case Sub::T114:
    case Sub::T114Choose:
    case Sub::T114Pick:
    case Sub::T114Preview:
    case Sub::T114Run:
    case Sub::T114Recv:
    case Sub::T114Backup: return true;
    case Sub::RoutePreview: return true;   /* a route's Send preview: the session stays (atlas_route_send.cpp) */
    case Sub::FollowWhich:
    case Sub::FollowPreview:
    case Sub::FollowRun: return true;      /* Follow on BLE GPS (atlas_route_follow.cpp) */
    case Sub::Route: return follow_holds_session();   /* the controls sheet over the route page, or the dialog Follow ended with */
    case Sub::Recording: return true;   /* the Recording page has a button bar and its ring too (atlas_rec.cpp) */
    case Sub::FolderBrowser: return export_for_t114_;
    default: return false;
    }
}

atlas::LinkState AtlasApp::t114_shown() const
{
    if (!t114_.session) return atlas::LinkState::NoDevice;
    const atlas::LinkState bt = t114_.session->bt().state();
    if (bt == atlas::LinkState::Connected && t114_.not_permitted) return atlas::LinkState::NotPaired;
    return t114::shown_state(bt, t114_.hello_ok);
}

bool AtlasApp::t114_ready() const
{
    return t114_.session && t114_.client && t114_.session->bt().state() == atlas::LinkState::Connected && t114_.hello_ok;
}

int AtlasApp::t114_battery() const
{
    if (!ble_ || settings_.gps_ble.empty()) return -1;
    const atlas::BleConfig &c = ble_->config();
    if (!c.on || c.address != settings_.gps_ble) return -1;
    if (ble_->link() != atlas::BleLink::Live) return -1;
    return ble_->status(mono_ms()).ble.battery;
}

void AtlasApp::t114_begin()
{
    if (t114_.session) return;
#ifdef CDK_APP_DIR
    if (demo_) {   /* the scenes' scripted T114 (harness builds only; the device build has no such code) */
        const char *sc = std::getenv("DECKATLAS_T114");
        t114_.session = std::make_unique<NavlinkSession>(make_demo_t114(sc && *sc ? sc : "none", settings_.gps_ble_name, demo_lat_, demo_lon_));
    }
#endif
    if (!t114_.session) t114_.session = std::make_unique<NavlinkSession>();
    t114_.client = std::make_unique<atlas::navlink::Client>(t114_.session->bt());
    t114_.hello = atlas::navlink::HelloResult();
    t114_.hello_ok = t114_.hello_busy = t114_.not_permitted = false;
    t114_.hello_retry = 0;
    t114_.fw.clear();
    t114_.running = t114_.stopping = false;
    const bool keep = ble_ && ble_->config().on && !settings_.gps_ble.empty() && ble_->config().address == settings_.gps_ble;   /* the GPS is on for this T114: never drop its link */
    t114_.session->bt().open(settings_.gps_ble, keep, mono_ms());
    t114_.timer = lv_timer_create(t114_timer_cb, 30, this);
    log_line("t114: session opened (%s)", settings_.gps_ble.empty() ? "no device chosen" : "device chosen");
}

void AtlasApp::t114_end()
{
    /* leaving with a send going (the pages closed, the app told to quit): it is cancelled cleanly. Cancel acts between two requests, so the one in
     * flight is waited for (at most 1.5 s, the client's own timeout is 2 s): what the T114 confirmed stays, nothing is half-written. */
    if (t114_.session && t114_.client && t114_.client->busy() && t114_.running) {
        t114_.client->cancel();
        for (int waited = 0; waited < 1500 && t114_.client->busy(); waited += 10) {
            t114_.session->bt().tick(mono_ms());
            t114_.client->tick();
            ::usleep(10000);
        }
        log_line("t114: leaving while a run was going: cancelled");
    }
    if (t114_.timer) lv_timer_delete(t114_.timer);
    t114_.timer = nullptr;
    const bool had = static_cast<bool>(t114_.session);
    t114_.conf.reset();
    t114_.client.reset();   /* before the session: it holds the transport */
    t114_.session.reset();
    t114_.hello_ok = t114_.hello_busy = false;
    t114_.running = t114_.stopping = false;
    t114_.writing = false;
    t114_.pending = false;
    t114_.sig.clear();
    if (had) log_line("t114: session closed");
}

void AtlasApp::t114_timer_cb(lv_timer_t *t) { static_cast<AtlasApp *>(lv_timer_get_user_data(t))->t114_tick(); }

void AtlasApp::t114_start_hello()
{
    if (!t114_.client || t114_.client->busy() || t114_.hello_busy) return;
    t114_.hello_busy = true;
    t114_.client->hello([this](const atlas::navlink::HelloResult &r) {
        t114_.hello_busy = false;
        if (r.outcome == atlas::navlink::Outcome::Ok) {
            t114_.hello = r;
            t114_.hello_ok = true;
            t114_.not_permitted = false;
            t114_.fw = r.info.fw;
        } else if (r.outcome == atlas::navlink::Outcome::FirmwareOld) {
            t114_.fw = !r.hello.fw.empty() ? r.hello.fw : r.info.fw;
            if (t114_.session) t114_.session->bt().note_firmware_old();
        } else {
            t114_.not_permitted = r.outcome == atlas::navlink::Outcome::NotPermitted;
            t114_.hello_retry = mono_ms() + 3000;
        }
    });
}

void AtlasApp::t114_reopen()
{
    if (!t114_.session) return;
    t114_.hello_ok = false;
    const bool keep = ble_ && ble_->config().on && !settings_.gps_ble.empty() && ble_->config().address == settings_.gps_ble;
    t114_.session->bt().close();
    t114_.session->bt().open(settings_.gps_ble, keep, mono_ms());
}

void AtlasApp::t114_tick()
{
    if (!t114_.session || !t114_.client) return;
    const std::int64_t now = mono_ms();
    atlas::NavlinkBt &bt = t114_.session->bt();
    bt.tick(now);
    if (bt.state() == atlas::LinkState::Connected) {
        if (!t114_.hello_ok && now >= t114_.hello_retry) t114_start_hello();
    } else {
        t114_.hello_ok = false;
        t114_.hello_busy = false;
    }
    t114_.client->tick();
    if (!t114_.session) return;
    /* the launcher hid the app (Alt+Tab, X-Background) or told it to quit: a send in progress is cancelled; the result shows Cancelled */
    if (t114_.running && !t114_.stopping && (cdk::hidden() || cdk::quit_requested()) && sub_ == Sub::T114Run) t114_cancel();
    if (t114_.pending && sub_ == Sub::T114 && t114_ready() && !t114_.client->busy() && !dialog_) {
        t114_.pending = false;
        post([this] {
            if (!t114_.session || sub_ != Sub::T114 || !t114_ready()) return;
            if (t114_.goal == T114Goal::Route) route_read();   /* a route's send: the device's routes, then its preview (atlas_route_send.cpp) */
            else if (t114_.goal == T114Goal::Follow) follow_read();   /* Follow on BLE GPS: the device's routes and state, then its preview */
            else t114_read(T114Goal::Send);
        });
        return;
    }
    if (sub_ == Sub::T114 && !dialog_ && !sheet_) {   /* the card follows the link: the page is built again when what it shows changed */
        const atlas::LinkState shown = t114_shown();
        std::string sig = std::to_string(static_cast<int>(shown)) + "|" + bt.device_name() + "|" + std::to_string(t114_battery()) + "|" +
                          std::to_string(places_ready_ ? places_->size() : -1);
        if (t114_.hello_ok) sig += "|" + t114_.hello.info.fw + "|" + std::to_string(t114_.hello.info.wp_count) + "|" + std::to_string(t114_.hello.info.free_bytes);
        if (sig != t114_.sig) {
            const int sel = list_ ? list_->selected() : 0;
            clear_page_objects();
            build_t114_page();
            if (list_ && sel > 0) list_->select(sel, false);
        }
    }
    follow_tick();   /* the controls sheet follows the link (atlas_route_follow.cpp) */
}

/* ------------------------------------------------------------------------------------------------ pieces */

lv_obj_t *AtlasApp::t114_card(lv_obj_t *parent, const std::string &head, const std::string &sub, std::uint32_t sub_rgb, const std::vector<t114::CardRow> &rows,
                              const std::string &hint, bool compact)
{
    lv_obj_t *c = lv_obj_create(parent);
    plain(c);
    lv_obj_set_width(c, lv_pct(100));
    lv_obj_set_height(c, LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(c, lv_color_hex(pal::kPanel), 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(c, cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S], 0);
    lv_obj_set_style_pad_all(c, space_s_, 0);
    lv_obj_set_style_pad_row(c, 2, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    /* compact: the headline and the line under it share one row (the T114 page when the three rows would not otherwise fit) */
    lv_obj_t *top = c;
    if (compact) {
        top = lv_obj_create(c);
        plain(top);
        lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(top, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(top, space_s_, 0);
    }
    t114_.head = make_label(top, body_px_ + 2, pal::kText, false);
    lv_label_set_long_mode(t114_.head, LV_LABEL_LONG_MODE_CLIP);
    if (compact) {
        lv_obj_set_flex_grow(t114_.head, 1);
        lv_obj_set_width(t114_.head, 0);
        lv_obj_set_height(t114_.head, lv_font_get_line_height(fonts_ ? fonts_->label(body_px_ + 2) : cp0_ui_font_px(body_px_ + 2)));
    } else {
        lv_obj_set_width(t114_.head, lv_pct(100));
    }
    lv_label_set_text(t114_.head, head.c_str());
    if (head.empty() && !compact) lv_obj_add_flag(t114_.head, LV_OBJ_FLAG_HIDDEN);   /* no headline (the route page: its name is the title) */
    lv_obj_t *s = make_label(top, caption_px_ + 2, sub_rgb, false);
    lv_obj_set_width(s, compact ? LV_SIZE_CONTENT : lv_pct(100));
    lv_label_set_text(s, sub.c_str());
    if (sub.empty() && !compact) lv_obj_add_flag(s, LV_OBJ_FLAG_HIDDEN);   /* no line under the headline (the Routes cards) */
    if (!rows.empty()) {
        /* two columns when every line fits half the card (name and value side by side); else one */
        auto width = [&](const std::string &t, int px) {
            lv_point_t pt{0, 0};
            lv_text_get_size(&pt, t.c_str(), fonts_ ? fonts_->label(px) : cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            return static_cast<int>(pt.x);
        };
        const int inner = layout_.roller_w - 2 * space_s_ - 2 * space_s_;   /* the page box's padding and the card's */
        const int half = (inner - space_m_) / 2;
        bool fits = rows.size() > 1;
        for (const t114::CardRow &r : rows) fits = fits && width(r.name, caption_px_) + width(r.value, body_px_) + space_s_ + 4 <= half;
        const int cols = fits ? 2 : 1;
        lv_obj_t *grid = lv_obj_create(c);
        plain(grid);
        lv_obj_set_size(grid, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_column(grid, space_m_, 0);
        lv_obj_set_style_pad_top(grid, 3, 0);
        std::vector<lv_obj_t *> col;
        for (int k = 0; k < cols; ++k) {
            lv_obj_t *cc = lv_obj_create(grid);
            plain(cc);
            lv_obj_set_height(cc, LV_SIZE_CONTENT);
            lv_obj_set_flex_grow(cc, 1);
            lv_obj_set_width(cc, 0);
            lv_obj_set_flex_flow(cc, LV_FLEX_FLOW_COLUMN);
            lv_obj_set_style_pad_row(cc, 2, 0);
            col.push_back(cc);
        }
        for (std::size_t i = 0; i < rows.size(); ++i) {
            lv_obj_t *row = lv_obj_create(col[i % static_cast<std::size_t>(cols)]);
            plain(row);
            lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_set_style_pad_column(row, space_s_, 0);
            /* a value too long for its row (a route's name on the Send preview) ends with dots; the row's name stays whole */
            const bool long_value = width(rows[i].name, caption_px_) + width(rows[i].value, body_px_) + space_s_ + 4 > (cols == 2 ? half : inner);
            lv_obj_t *n = make_label(row, caption_px_, pal::kMuted, false);
            lv_label_set_long_mode(n, LV_LABEL_LONG_MODE_CLIP);
            if (long_value) {
                lv_obj_set_width(n, LV_SIZE_CONTENT);
            } else {
                lv_obj_set_flex_grow(n, 1);
                lv_obj_set_width(n, 0);
            }
            lv_obj_set_height(n, lv_font_get_line_height(fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_)));
            lv_label_set_text(n, rows[i].name.c_str());
            lv_obj_t *v = make_label(row, body_px_, rows[i].zero ? pal::kMuted : pal::kText, false);
            if (long_value) {
                lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_DOTS);
                lv_obj_set_flex_grow(v, 1);
                lv_obj_set_width(v, 0);
                lv_obj_set_height(v, lv_font_get_line_height(fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_)));
                lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_RIGHT, 0);
            } else {
                lv_label_set_long_mode(v, LV_LABEL_LONG_MODE_CLIP);
                lv_obj_set_width(v, LV_SIZE_CONTENT);
            }
            lv_label_set_text(v, rows[i].value.c_str());
        }
    }
    if (!hint.empty()) {
        lv_obj_t *h = make_label(c, caption_px_ + 1, 0xC8CCCD, true);
        lv_obj_set_width(h, lv_pct(100));
        lv_label_set_text(h, hint.c_str());
    }
    return c;
}

/* The bar of buttons at the bottom of a page: weights give the widths, primary is the one Enter reaches by default (the page focuses it), off
 * are dimmed (no press, no stop of the keyboard's ring). The ring is the blue of the other pages. */
void AtlasApp::t114_bar(const std::vector<std::string> &labels, const std::vector<int> &weights, int primary, const std::vector<bool> &off,
                        std::vector<std::function<void()>> acts)
{
    t114_.bar_box = lv_obj_create(page_->root());
    plain(t114_.bar_box);
    const int pad = space_s_;
    lv_obj_set_pos(t114_.bar_box, layout_.roller_x + pad, h_ - target_ - pad);
    lv_obj_set_size(t114_.bar_box, layout_.roller_w - 2 * pad, target_);
    lv_obj_set_flex_flow(t114_.bar_box, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(t114_.bar_box, space_s_, 0);
    t114_.buttons.clear();
    t114_.acts = std::move(acts);
    t114_.primary = primary;
    t114_.bar_ms = mono_ms();
    lv_group_t *g = cdk::input_group();
    for (std::size_t i = 0; i < labels.size(); ++i) {
        lv_obj_t *b = make_button(t114_.bar_box, labels[i].c_str(), nullptr);
        lv_obj_set_style_min_width(b, 0, 0);
        lv_obj_set_style_pad_hor(b, space_s_, 0);
        lv_obj_set_width(b, 0);
        lv_obj_set_flex_grow(b, static_cast<std::uint8_t>(weights[i]));
        lv_obj_set_height(b, target_);
        ring_style(b);
        lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<intptr_t>(i)));
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
            const std::size_t k = static_cast<std::size_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(e))));
            /* the Enter that opened this page is released on its focused button: that release is not a press (never a Send by accident) */
            if (mono_ms() - self->t114_.bar_ms < 400) return;
            self->post([self, k] {
                if (k >= self->t114_.acts.size() || !self->t114_.acts[k]) return;
                const std::function<void()> fn = self->t114_.acts[k];   /* a copy: the action may build the page again and replace the list it came from */
                fn();
            });
        }, LV_EVENT_CLICKED, this);
        const bool dim = i < off.size() && off[i];
        set_enabled(b, !dim);
        if (g && !dim) lv_group_add_obj(g, b);
        t114_.buttons.push_back(b);
    }
}

/* A focus set outside a key event (a page that was built by a posted call) has no ring: the ring is added by hand, only when a physical keyboard is there. */
void AtlasApp::t114_focus_button(lv_obj_t *b)
{
    if (!b) return;
    focus(b);
    if (physical_keyboard()) lv_obj_add_state(b, LV_STATE_FOCUS_KEY);
}

/* Tab and Shift+Tab: the next stop of the ring (the list when it takes keys, then the buttons that are on). */
void AtlasApp::t114_focus_ring(bool forward)
{
    lv_group_t *g = cdk::input_group();
    if (!g) return;
    std::vector<lv_obj_t *> stops;
    std::vector<bool> off;
    const bool list_stop = list_ && (sub_ == Sub::T114Pick || sub_ == Sub::T114Recv);
    if (list_stop) {
        stops.push_back(list_->focus_object());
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
    const int to = t114::ring_step(at, static_cast<int>(stops.size()), forward, off);
    if (to >= 0 && stops[static_cast<std::size_t>(to)] != cur) {
        lv_group_focus_obj(stops[static_cast<std::size_t>(to)]);
        if (physical_keyboard() && lv_obj_check_type(stops[static_cast<std::size_t>(to)], &lv_button_class)) lv_obj_add_state(stops[static_cast<std::size_t>(to)], LV_STATE_FOCUS_KEY);
    }
}

void AtlasApp::t114_say(const std::string &title, const std::string &text, std::vector<std::pair<std::string, std::function<void()>>> buttons)
{
    close_dialog();
    cp0::ui::DialogSpec spec;
    spec.title = title;
    spec.page = page_.get();
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        const bool last = i + 1 == buttons.size();
        auto act = buttons[i].second;
        spec.buttons.push_back({buttons[i].first, last ? cp0::ui::ButtonRole::Primary : cp0::ui::ButtonRole::Cancel, [this, act] {
                                    post([this, act] {
                                        close_dialog();
                                        if (act) act();
                                    });
                                }});
    }
    dialog_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    if (!text.empty()) dialog_->add_text(text);
    dialog_->relayout();
    focus(dialog_->focus_object());
}

std::string AtlasApp::t114_label(const std::vector<std::string> &variants, const std::string &value) const
{
    if (variants.empty()) return std::string();
    cp0_ui_list_layout_t ll{};   /* the list's own layout does not depend on its height: the label can be chosen before the list is made */
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, 0, layout_.roller_w, 1000, &ll);
    auto width = [&](const std::string &s, int px) {
        lv_point_t p{0, 0};
        lv_text_get_size(&p, s.c_str(), fonts_ ? fonts_->label(px) : cp0_ui_font_px(px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return static_cast<int>(p.x);
    };
    for (const std::string &v : variants) {
        /* the list gives a value its room first and cuts the label: the sum of drop_cut_values (bold label, the insets, the gaps), one gap less because the chevron's slot is the value's gap */
        const int need = width(v, ll.text_px) * 112 / 100 + (value.empty() ? 0 : width(value, ll.value_px)) + 2 * ll.gap + 2 * ll.inset;
        if (need <= ll.w) return v;
    }
    return variants.back();
}

void AtlasApp::t114_dim_rows(const std::vector<int> &rows)
{
    if (!list_) return;
    lv_obj_t *lo = list_->focus_object();
    /* the list's own objects first (the holder of its empty text), the rows last, in order */
    const int first = std::max(0, static_cast<int>(lv_obj_get_child_count(lo)) - list_->count());
    for (int i = 0; i < list_->count(); ++i)
        lv_obj_set_style_opa(lv_obj_get_child(lo, first + i), std::find(rows.begin(), rows.end(), i) != rows.end() ? LV_OPA_50 : LV_OPA_COVER, 0);
}

/* A tap on a row of a list with boxes toggles it at once (the toolkit's rule is select first, act on the second tap): the press is noted here and
 * the list's own select / activate that follows it is taken for the tap. */
void AtlasApp::t114_bind_taps()
{
    if (!list_) return;
    lv_obj_t *lo = list_->focus_object();
    for (uint32_t i = 0; i < lv_obj_get_child_count(lo); ++i) {
        lv_obj_t *c = lv_obj_get_child(lo, static_cast<int32_t>(i));
        lv_obj_remove_event_cb_with_user_data(c, nullptr, this);
        lv_obj_add_event_cb(c, [](lv_event_t *e) {
            auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
            self->t114_.tap = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(e))));
            self->t114_.tap_ms = mono_ms();
        }, LV_EVENT_PRESSED, this);
    }
}

void AtlasApp::t114_tap_row(int row)
{
    if (row < 0 || row >= static_cast<int>(t114_.row_ref.size()) || t114_.row_ref[static_cast<std::size_t>(row)] < 0) return;
    const int ref = t114_.row_ref[static_cast<std::size_t>(row)];
    if (sub_ == Sub::T114Pick) t114_pick_toggle(ref);
    else if (sub_ == Sub::T114Recv) t114_recv_toggle(ref);
}

/* ------------------------------------------------------------------------------------------------ entry points */

void AtlasApp::open_t114(Origin from)
{
    if (dialog_ || tdlg_) return;
    t114_.origin = from;
    t114_.pending = false;
    t114_open_page();
}

void AtlasApp::t114_send_place(std::uint32_t id, Origin from)
{
    if (!places_ready_ || !places_->find(id) || dialog_ || tdlg_) return;
    close_sheet();
    t114_.origin = from;
    t114_.ids = {id};
    t114_.back = T114Back::Origin;
    t114_.goal = T114Goal::Send;
    t114_open_page();
    t114_.pending = true;   /* after the page: the session starts with the page; the link and the listing come, then the preview of this place */
}

void AtlasApp::t114_open_page()
{
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    t114_begin();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::T114;
    show_tabs(false);
    set_title();
    t114_.sig.clear();
    build_t114_page();
}

void AtlasApp::t114_leave()
{
    const Origin o = t114_.origin;
    t114_end();
    switch (o) {
    case Origin::List: open_places(true); break;
    case Origin::Place: open_place(place_id_, place_from_map_); break;
    case Origin::RoutePage: open_route(rte_.page_id); break;
    case Origin::Routes: open_routes(true); break;
    default: set_tab(Tab::Map); break;
    }
}

/* ------------------------------------------------------------------------------------------------ the T114 page */

void AtlasApp::build_t114_page()
{
    using namespace atlas;
    const LinkState shown = t114_shown();
    const t114::LinkWords lw = t114::link_words(shown);
    const bool ready = t114_ready();
    std::string name = t114_.session ? t114_.session->bt().device_name() : std::string();
    if (name.empty()) name = settings_.gps_ble_name;
    if (name.empty()) name = shown == LinkState::NoDevice ? txt::kNoDeviceName : txt::kDeviceFallback;
    t114_.sig = std::to_string(static_cast<int>(shown)) + "|" + (t114_.session ? t114_.session->bt().device_name() : std::string()) + "|" + std::to_string(t114_battery()) + "|" +
                std::to_string(places_ready_ ? places_->size() : -1);
    if (t114_.hello_ok) t114_.sig += "|" + t114_.hello.info.fw + "|" + std::to_string(t114_.hello.info.wp_count) + "|" + std::to_string(t114_.hello.info.free_bytes);

    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, 2, 0);
    lv_obj_set_style_pad_hor(page_box_, space_s_, 0);
    const std::vector<t114::CardRow> crows = ready ? t114::link_rows(t114_.hello, t114_battery()) : std::vector<t114::CardRow>();
    lv_obj_t *card = t114_card(page_box_, name, lw.label, tone_rgb(lw.tone), crows, ready ? std::string() : std::string(lw.help));
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    {   /* three rows must be in view: when they are not, the card gives up a line (name and state share one) */
        cp0_ui_list_layout_t probe{};
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, list_top_, layout_.roller_w, std::max(1, h_ - list_top_), &probe);
        if (probe.row_h > 0 && (h_ - list_top_) / probe.row_h < 3) {
            lv_obj_delete(card);
            t114_card(page_box_, name, lw.label, tone_rgb(lw.tone), crows, ready ? std::string() : std::string(lw.help), true);
            lv_obj_update_layout(page_box_);
            list_top_ = body_y_ + lv_obj_get_height(page_box_);
        }
    }

    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { t114_page_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const bool kb = physical_keyboard();
    std::vector<ListRow> rows;
    const std::string v_send = ready && places_ready_ ? std::to_string(places_->size()) : std::string();
    const std::string v_recv = ready ? std::to_string(t114_.hello.info.wp_count) : std::string();
    rows.push_back(ListRow::item(t114_label({txt::kRowSendPlaces, txt::kRowSendShort}, v_send), v_send, ValueTone::Ok, kRowSend, RowAffordance::Open));
    rows.push_back(ListRow::item(t114_label({txt::kRowReceive, txt::kRowReceiveShort}, v_recv), v_recv, ValueTone::Ok, kRowRecv, RowAffordance::Open));
    rows.push_back(ListRow::item(t114_label({txt::kRowBackup, txt::kRowBackupShort, txt::kRowBackupShort2}, ""), "", ValueTone::Normal, kRowBackup, RowAffordance::Open));
    (void)kb;
    list_->reset_rows(rows, 0);
    if (!ready) t114_dim_rows({0, 1, 2});
    /* the note about pairing, when the list leaves room for it (it is also the card's help when the T114 is not reachable) */
    if (ready) {
        const int row_h = list_->layout().row_h;
        const int room = h_ - list_top_ - 3 * row_h;
        lv_obj_t *n = make_label(page_->root(), caption_px_, pal::kMuted, true);
        lv_obj_set_width(n, layout_.roller_w - 2 * space_m_);
        lv_label_set_text(n, txt::kPairNote);
        lv_obj_update_layout(n);
        if (room >= lv_obj_get_height(n) + space_s_) {
            lv_obj_set_pos(n, layout_.roller_x + space_m_, list_top_ + 3 * row_h + space_s_);
            t114_.line = n;
        } else {
            lv_obj_delete(n);
        }
    }
    focus(list_->focus_object());
}

void AtlasApp::t114_ask_state()
{
    if (!t114_.session) return;
    const atlas::LinkState shown = t114_shown();
    const t114::StateAsk a = t114::state_ask(shown, t114_.fw);
    if (!a.dialog) {
        notice(a.text, shown == atlas::LinkState::NotConnected);
        return;
    }
    std::vector<std::pair<std::string, std::function<void()>>> b;
    b.emplace_back(atlas::txt::kOk, nullptr);
    if (a.try_again) b.emplace_back(atlas::txt::kBtnTryAgain, [this] { t114_reopen(); });
    t114_say(a.title, a.text, std::move(b));
}

void AtlasApp::t114_page_activate(std::intptr_t id)
{
    if (dialog_ || sheet_ || sub_ != Sub::T114) return;
    if (!t114_ready()) {
        t114_ask_state();
        return;
    }
    switch (id) {
    case kRowSend: t114_start(T114Goal::Send); break;
    case kRowRecv: t114_start(T114Goal::Receive); break;
    case kRowBackup: t114_start(T114Goal::Backup); break;
    default: break;
    }
}

void AtlasApp::t114_start(T114Goal goal)
{
    if (!t114_ready()) {
        t114_ask_state();
        return;
    }
    t114_.goal = goal;
    if (goal == T114Goal::Send) {
        if (!places_ready_ || places_->size() == 0) {
            notice(atlas::txt::kNoPlacesNote);
            return;
        }
        t114_.back = T114Back::Choose;
        open_t114_choose();
    } else if (goal == T114Goal::Receive) {
        t114_read(T114Goal::Receive);
    } else {
        open_t114_backup();
    }
}

/* ------------------------------------------------------------------------------------------------ send: choose and pick */

std::vector<std::uint32_t> AtlasApp::t114_places(bool view_only) const
{
    std::vector<std::uint32_t> out;
    if (!places_) return out;
    double plat = 0, plon = 0;
    const bool has_pos = have_position(plat, plon);
    atlas::SortMode sm = sort_chosen_ ? sort_ : atlas::default_sort(has_pos);
    if (sm == atlas::SortMode::Nearest && !has_pos) sm = atlas::SortMode::Newest;
    const std::vector<int> order = atlas::sort_order(places_->places(), sm, has_pos, plat, plon);
    atlas::Box box;
    if (view_only && map_) {
        double lat = 0, lon = 0;
        visible_center(lat, lon);
        box = atlas::view_box(lat, lon, cp0_map_get_zoom(map_), w_, view_h_, cp0_map_get_scale(map_));
    }
    for (const int i : order) {
        const atlas::Place &p = places_->places()[static_cast<std::size_t>(i)];
        if (view_only && !(map_ && p.lat >= box.south && p.lat <= box.north && p.lon >= box.west && p.lon <= box.east)) continue;
        out.push_back(p.id);
    }
    return out;
}

void AtlasApp::open_t114_choose()
{
    using namespace atlas;
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::T114Choose;
    show_tabs(false);
    set_title();
    const bool kb = physical_keyboard();
    const int line_h = lv_font_get_line_height(fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_));
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, space_m_, 0);
    lv_obj_t *note = make_label(page_box_, caption_px_, pal::kMuted, true);
    lv_obj_set_width(note, layout_.roller_w - 2 * space_m_);
    lv_label_set_text(note, txt::kChooseNote);
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    {   /* the section and the three rows must be in view: when they are not, the note gives way (it is in the user guide) */
        cp0_ui_list_layout_t probe{};
        cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, list_top_, layout_.roller_w, 1000, &probe);
        if (h_ - list_top_ - (line_h + 2 * space_s_) < probe.section_h + 3 * probe.row_h) {
            lv_obj_delete(note);
            lv_obj_update_layout(page_box_);
            list_top_ = body_y_ + lv_obj_get_height(page_box_);
        }
    }

    const int n_all = places_ready_ ? places_->size() : 0;
    const int n_view = static_cast<int>(t114_places(true).size());
    std::vector<ListRow> rows;
    rows.push_back(ListRow::section(txt::kSecWhich));
    rows.push_back(ListRow::item(txt::kRowAll, std::to_string(n_all), ValueTone::Ok, kChAll, RowAffordance::Open));
    rows.push_back(ListRow::item(t114_label({txt::kRowMapView, txt::kRowMapViewShort}, std::to_string(n_view)), std::to_string(n_view), ValueTone::Ok, kChView, RowAffordance::Open));
    rows.push_back(ListRow::item(t114_label({txt::kRowPickPlaces, txt::kRowPickShort}, ""), "", ValueTone::Normal, kChPick, RowAffordance::Open));
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { t114_choose_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev), line_h + 2 * space_s_, false, &rows);
    list_->reset_rows(rows, 1);

    /* the line at the bottom: the T114 and its state, the key */
    t114_.line = lv_obj_create(page_->root());
    plain(t114_.line);
    lv_obj_set_pos(t114_.line, layout_.roller_x + space_m_, h_ - line_h - space_s_);
    lv_obj_set_size(t114_.line, layout_.roller_w - 2 * space_m_, line_h);
    std::string name = t114_.session ? t114_.session->bt().device_name() : std::string();
    if (name.empty()) name = settings_.gps_ble_name.empty() ? std::string(txt::kDeviceFallback) : settings_.gps_ble_name;
    /* the count is always whole (owner, design QA D-18): the name goes first when the line is short, the key hint before that */
    auto width = [&](const std::string &t) {
        lv_point_t pt{0, 0};
        lv_text_get_size(&pt, t.c_str(), fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        return static_cast<int>(pt.x);
    };
    const int avail = layout_.roller_w - 2 * space_m_;
    const std::string count = t114::wp_text(t114_.hello.info.wp_count, t114_.hello.info.max_wp);
    const std::string state = "connected, " + count;
    const std::vector<std::string> cands = {name + ": " + state, state, count};
    const std::string hint = kb ? txt::kKeySend : "";
    std::string left = cands.back();
    bool with_hint = false;
    for (const std::string &c : cands) {
        if (!hint.empty() && width(c) + width(hint) + space_m_ <= avail) {
            left = c;
            with_hint = true;
            break;
        }
    }
    if (!with_hint)
        for (const std::string &c : cands)
            if (width(c) <= avail) {
                left = c;
                break;
            }
    lv_obj_t *l = make_label(t114_.line, caption_px_, pal::kMuted, false);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(l, std::min(avail, width(left) + 2));
    lv_label_set_text(l, left.c_str());
    if (with_hint) {
        lv_obj_t *r = make_label(t114_.line, caption_px_, pal::kMuted, false);
        lv_obj_set_width(r, width(hint) + 2);
        lv_obj_align(r, LV_ALIGN_TOP_RIGHT, 0, 0);
        lv_label_set_text(r, hint.c_str());
    }
    focus(list_->focus_object());
}

void AtlasApp::t114_choose_activate(std::intptr_t id)
{
    if (dialog_ || sheet_ || sub_ != Sub::T114Choose) return;
    if (!t114_ready()) {
        t114_ask_state();
        return;
    }
    if (id == kChAll) {
        t114_begin_send(t114_places(false), T114Back::Choose);
    } else if (id == kChView) {
        std::vector<std::uint32_t> ids = t114_places(true);
        if (ids.empty()) {
            notice(atlas::txt::kNoneInView);
            return;
        }
        t114_begin_send(std::move(ids), T114Back::Choose);
    } else if (id == kChPick) {
        t114_.order.clear();
        t114_.picked.clear();
        open_t114_pick();
    }
}

void AtlasApp::open_t114_pick()
{
    using namespace atlas;
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::T114Pick;
    show_tabs(false);
    set_title();
    const bool kb = physical_keyboard();
    if (t114_.order.empty()) {
        t114_.order = t114_places(false);
        t114_.picked.assign(t114_.order.size(), false);
    }
    const int line_h = lv_font_get_line_height(fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1));
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, space_m_, 0);
    t114_.count = make_label(page_box_, caption_px_ + 1, pal::kMuted, false);
    lv_obj_set_flex_grow(t114_.count, 1);
    lv_obj_set_width(t114_.count, 0);
    if (kb) {
        t114_.hint = make_label(page_box_, caption_px_ + 1, pal::kMuted, false);
        lv_label_set_long_mode(t114_.hint, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(t114_.hint, LV_SIZE_CONTENT);
        lv_label_set_text(t114_.hint, txt::kKeySpace);
    }
    (void)line_h;
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);

    cp0::ui::CompactListEvents ev;
    auto fresh = [this](int idx) { return t114_.tap == idx && mono_ms() - t114_.tap_ms < 800; };
    ev.selected = [this, fresh](int idx) {
        if (fresh(idx)) {
            t114_.tap = -1;
            post([this, idx] { t114_tap_row(idx); });
        }
    };
    ev.activate = [this, fresh](int idx, std::intptr_t) {   /* Enter and Right are the page's own keys (t114_key); a tap on the highlighted row toggles it */
        if (fresh(idx)) {
            t114_.tap = -1;
            post([this, idx] { t114_tap_row(idx); });
        }
    };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev), target_ + 2 * space_s_);
    std::vector<ListRow> rows;
    t114_.row_ref.clear();
    const bool has_pos = [&] { double a, b; return have_position(a, b); }();
    double plat = 0, plon = 0;
    have_position(plat, plon);
    for (std::size_t i = 0; i < t114_.order.size(); ++i) {
        const Place *p = places_->find(t114_.order[i]);
        if (!p) continue;
        rows.push_back(ListRow::item(std::string(t114_.picked[i] ? kBoxOn : kBoxOff) + p->name, row_distance(*p, has_pos, plat, plon, settings_.units), ValueTone::Ok,
                                     static_cast<std::intptr_t>(i) + 1, RowAffordance::Unspecified));
        t114_.row_ref.push_back(static_cast<int>(i));
    }
    list_->reset_rows(rows, 0);
    t114_bind_taps();
    t114_bar({txt::kCancel, txt::kBtnAll, "Next"}, {10, 10, 13}, 2, {}, {[this] { back(); }, [this] { t114_pick_all(); }, [this] {
                                                                           int n = 0;
                                                                           for (const bool b : t114_.picked) n += b ? 1 : 0;
                                                                           if (n == 0) return;
                                                                           std::vector<std::uint32_t> ids;
                                                                           for (std::size_t i = 0; i < t114_.order.size(); ++i)
                                                                               if (t114_.picked[i]) ids.push_back(t114_.order[i]);
                                                                           t114_begin_send(std::move(ids), T114Back::Pick);
                                                                       }});
    t114_pick_refresh();
    focus(list_->focus_object());
}

void AtlasApp::t114_pick_refresh()
{
    if (sub_ != Sub::T114Pick) return;
    int n = 0;
    for (const bool b : t114_.picked) n += b ? 1 : 0;
    const int total = static_cast<int>(t114_.order.size());
    if (t114_.count) lv_label_set_text(t114_.count, t114::pick_line(n, total).c_str());
    if (t114_.buttons.size() >= 3) {
        set_button_text(t114_.buttons[1], n == total && total > 0 ? atlas::txt::kBtnNone : atlas::txt::kBtnAll);
        set_button_text(t114_.buttons[2], t114::next_button(n));
        set_enabled(t114_.buttons[2], n > 0);
        if (lv_group_t *g = cdk::input_group()) {
            if (n > 0 && lv_obj_get_group(t114_.buttons[2]) != g) lv_group_add_obj(g, t114_.buttons[2]);
            if (n == 0 && lv_obj_get_group(t114_.buttons[2]) == g) lv_group_remove_obj(t114_.buttons[2]);
        }
    }
}

void AtlasApp::t114_pick_toggle(int index)
{
    if (sub_ != Sub::T114Pick || index < 0 || index >= static_cast<int>(t114_.picked.size())) return;
    t114_.picked[static_cast<std::size_t>(index)] = !t114_.picked[static_cast<std::size_t>(index)];
    if (list_) {
        const atlas::Place *p = places_->find(t114_.order[static_cast<std::size_t>(index)]);
        ListRow r = list_->row(index);
        if (p) r.label = std::string(t114_.picked[static_cast<std::size_t>(index)] ? kBoxOn : kBoxOff) + p->name;
        list_->update_row(index, r);
    }
    t114_pick_refresh();
}

void AtlasApp::t114_pick_all()
{
    if (sub_ != Sub::T114Pick) return;
    bool all = !t114_.picked.empty();
    for (const bool b : t114_.picked) all = all && b;
    for (std::size_t i = 0; i < t114_.picked.size(); ++i) t114_.picked[i] = !all;
    if (list_) {
        for (std::size_t i = 0; i < t114_.order.size(); ++i) {
            const atlas::Place *p = places_->find(t114_.order[i]);
            ListRow r = list_->row(static_cast<int>(i));
            if (p) r.label = std::string(t114_.picked[i] ? kBoxOn : kBoxOff) + p->name;
            list_->update_row(static_cast<int>(i), r);
        }
    }
    t114_pick_refresh();
}

/* ------------------------------------------------------------------------------------------------ reading and the send preview */

void AtlasApp::t114_begin_send(std::vector<std::uint32_t> ids, T114Back back)
{
    t114_.ids = std::move(ids);
    t114_.back = back;
    t114_read(T114Goal::Send);
}

/* The page of a run: a headline, a bar, the count, the name now, and a Cancel button (Esc cancels too). */
void AtlasApp::show_t114_run(const char *head_text, const std::string &first, bool cancel_button)
{
    using namespace atlas;
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::T114Run;
    show_tabs(false);
    set_title();
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, h_ - body_y_ - target_ - 2 * space_s_);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(page_box_, space_m_, 0);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    const int tw = layout_.roller_w - 2 * space_m_;
    t114_.head = make_label(page_box_, body_px_ + 2, pal::kText, false);
    lv_obj_set_width(t114_.head, tw);
    lv_label_set_text(t114_.head, head_text);
    t114_.bar = lv_bar_create(page_box_);
    lv_obj_set_size(t114_.bar, tw, std::max(8, space_s_));
    lv_bar_set_range(t114_.bar, 0, 1000);
    lv_obj_set_style_bg_color(t114_.bar, lv_color_hex(pal::kBar), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(t114_.bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(t114_.bar, lv_color_hex(pal::kAccent), LV_PART_INDICATOR);
    lv_obj_set_style_radius(t114_.bar, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(t114_.bar, 2, LV_PART_INDICATOR);
    lv_obj_t *row = lv_obj_create(page_box_);
    plain(row);
    lv_obj_set_size(row, tw, LV_SIZE_CONTENT);
    t114_.count = make_label(row, body_px_, pal::kText, false);
    lv_obj_align(t114_.count, LV_ALIGN_TOP_LEFT, 0, 0);
    t114_.hint = make_label(row, caption_px_, pal::kMuted, false);
    lv_label_set_long_mode(t114_.hint, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(t114_.hint, LV_SIZE_CONTENT);
    lv_obj_align(t114_.hint, LV_ALIGN_TOP_RIGHT, 0, 4);
    lv_obj_set_height(row, lv_font_get_line_height(fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_)) + 4);
    lv_obj_t *now = make_label(page_box_, caption_px_, pal::kMuted, false);
    lv_obj_set_width(now, tw);
    lv_label_set_text(now, txt::kNow);
    t114_.cur = make_label(page_box_, body_px_, pal::kText, false);
    lv_obj_set_width(t114_.cur, tw);
    lv_label_set_text(t114_.cur, first.c_str());
    t114_.cap = now;
    if (cancel_button) t114_bar({txt::kCancel}, {1}, 0, {}, {[this] { t114_cancel(); }});
    t114_progress(atlas::navlink::Progress{t114_.done, t114_.total, first});
    if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[0]);
}

void AtlasApp::t114_progress(const atlas::navlink::Progress &p)
{
    t114_.done = p.done;
    t114_.total = p.total;
    if (!p.current.empty()) t114_.current = p.current;
    if (sub_ != Sub::T114Run) return;
    if (t114_.bar) lv_bar_set_value(t114_.bar, t114_.total ? static_cast<int32_t>(1000 * t114_.done / t114_.total) : 0, LV_ANIM_OFF);
    if (t114_.count) lv_label_set_text(t114_.count, t114::count_of(t114_.done, t114_.total).c_str());
    if (t114_.hint) lv_label_set_text(t114_.hint, !t114_.stopping ? atlas::txt::kEscCancels
                                                    : t114_.goal == T114Goal::Route || t114_.goal == T114Goal::Follow ? atlas::txt::kRtAfterThis : atlas::txt::kAfterThis);
    if (t114_.cur) lv_label_set_text(t114_.cur, t114_.current.c_str());
    if (t114_.head) lv_label_set_text(t114_.head, t114_.stopping ? atlas::txt::kStopping
                                                  : (t114_.goal == T114Goal::Send && t114_.conf) || t114_.writing ? atlas::txt::kSendingHead : atlas::txt::kReadingHead);
    if (t114_.cap) {
        if (t114_.stopping) {
            lv_obj_add_flag(t114_.cap, LV_OBJ_FLAG_HIDDEN);
            if (t114_.cur) lv_obj_add_flag(t114_.cur, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_remove_flag(t114_.cap, LV_OBJ_FLAG_HIDDEN);
            if (t114_.cur) lv_obj_remove_flag(t114_.cur, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void AtlasApp::t114_cancel()
{
    if (!t114_.running || !t114_.client) {   /* nothing runs: Esc goes back to the T114 page */
        t114_open_page();
        return;
    }
    if (t114_.stopping) return;
    t114_.stopping = true;
    t114_.client->cancel();
    if (!t114_.buttons.empty()) {
        set_enabled(t114_.buttons[0], false);
        if (lv_group_t *g = cdk::input_group(); g && lv_obj_get_group(t114_.buttons[0]) == g) lv_group_remove_obj(t114_.buttons[0]);
    }
    t114_progress(atlas::navlink::Progress{t114_.done, t114_.total, std::string()});
}

void AtlasApp::t114_read(T114Goal goal)
{
    if (t114_ready() && t114_.client->busy()) return;   /* a HELLO is still on its way: the next press is the one */
    if (!t114_ready()) {
        t114_ask_state();
        return;
    }
    t114_.goal = goal;
    t114_.dev.clear();
    t114_.conf.reset();
    t114_.writing = false;
    t114_.running = true;
    t114_.stopping = false;
    t114_.done = 0;
    t114_.total = static_cast<std::size_t>(std::max(0, t114_.hello.info.wp_count));
    t114_.current.clear();
    show_t114_run(atlas::txt::kReadingHead, std::string(), true);
    t114_.client->list_all([this](const atlas::navlink::Progress &p) { t114_progress(p); }, [this](const atlas::navlink::ListResult &r) {
        auto copy = std::make_shared<atlas::navlink::ListResult>(r);
        post([this, copy] { t114_read_done(*copy); });   /* never inside the client's own call */
    });
}

void AtlasApp::t114_read_done(const atlas::navlink::ListResult &r)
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
    if (!r.complete()) {
        const Outcome o = r.outcome == Outcome::Ok ? Outcome::Malformed : r.outcome;
        if (o == Outcome::FirmwareOld && t114_.session) t114_.session->bt().note_firmware_old();
        const t114::Words w = t114::read_failure(o, t114_.fw);
        t114_say(w.title, w.text, {{atlas::txt::kOk, [this] { t114_open_page(); }}});
        return;
    }
    t114_.dev = r.items;
    t114_start_hello();   /* the counts on the T114 page are as of now */
    if (t114_.goal == T114Goal::Send) {
        t114_.selection.clear();
        for (const std::uint32_t id : t114_.ids)
            if (const atlas::Place *p = places_->find(id)) t114_.selection.push_back(*p);
        if (t114_.selection.empty()) {
            t114_open_page();
            return;
        }
        t114_.plan = atlas::navlink::plan_send(t114_.selection, t114_.dev, t114_.hello.info, r.complete());
        show_t114_send_preview();
    } else if (t114_.goal == T114Goal::Receive) {
        if (t114_.dev.empty()) {
            t114_message_page(atlas::txt::kNothingToReceive, atlas::txt::kNoWaypoints);
            return;
        }
        t114_.rplan = atlas::navlink::plan_receive(t114_.dev, places_->places(), t114_.hello.info.wp2);
        show_t114_recv_preview();
    } else {
        if (t114_.dev.empty()) {
            t114_message_page(atlas::txt::kNothingToReceive, atlas::txt::kNoWaypoints);
            return;
        }
        t114_backup_save();
    }
}

/* A page with a few words and Close (an empty T114). */
void AtlasApp::t114_message_page(const std::string &head, const std::string &text)
{
    clear_page_objects();
    sub_ = Sub::T114Recv;
    show_tabs(false);
    set_title();
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, h_ - body_y_ - target_ - 2 * space_s_);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(page_box_, space_m_, 0);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    lv_obj_t *h = make_label(page_box_, body_px_ + 2, pal::kText, true);
    lv_obj_set_width(h, layout_.roller_w - 2 * space_m_);
    lv_label_set_text(h, head.c_str());
    lv_obj_t *t = make_label(page_box_, caption_px_ + 2, pal::kMuted, true);
    lv_obj_set_width(t, layout_.roller_w - 2 * space_m_);
    lv_label_set_text(t, text.c_str());
    t114_bar({atlas::txt::kBtnClose}, {1}, 0, {}, {[this] { t114_open_page(); }});
    if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[0]);
}

namespace {
/* the counts that are not zero (the compact card of a tight screen; the zeros are in the full card) */
std::vector<t114::CardRow> nonzero(std::vector<t114::CardRow> r)
{
    r.erase(std::remove_if(r.begin(), r.end(), [](const t114::CardRow &c) { return c.zero; }), r.end());
    return r;
}
} // namespace

void AtlasApp::show_t114_send_preview()
{
    using namespace atlas;
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::T114Preview;
    show_tabs(false);
    set_title();
    const int max_wp = t114_.hello.info.max_wp;
    const t114::Card card = t114::send_card(t114_.plan, max_wp);
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_ / 2, 0);
    lv_obj_set_style_pad_hor(page_box_, space_s_, 0);
    std::vector<std::string> notes;
    if (!t114_.plan.wp2) notes.push_back(t114::old_send_notice(t114_.hello.info.fw));
    const std::string rn = t114::room_notice(t114_.plan);
    if (!rn.empty()) notes.push_back(rn);
    auto fill = [&](bool compact) {
        t114_card(page_box_, card.head, card.sub, pal::kMuted, compact ? nonzero(card.rows) : card.rows, std::string(), compact);
        for (const std::string &n : notes) {
            lv_obj_t *l = make_label(page_box_, caption_px_, pal::kWarn, true);
            lv_obj_set_width(l, layout_.roller_w - 2 * space_s_);
            lv_label_set_text(l, n.c_str());
        }
        lv_obj_update_layout(page_box_);
        list_top_ = body_y_ + lv_obj_get_height(page_box_);
    };
    cp0_ui_list_layout_t probe{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, 0, layout_.roller_w, 1000, &probe);
    const int bottom = target_ + 2 * space_s_;
    fill(false);
    if (h_ - list_top_ - bottom < probe.section_h + probe.row_h) {   /* a group's name and one item must be in view: the card gives up its zeros and a line */
        lv_obj_clean(page_box_);
        fill(true);
    }
    const bool no_list = h_ - list_top_ - bottom < probe.section_h + probe.row_h;   /* not even a group's name and one item: the list stays hidden (the counts above are the preview) */

    double plat = 0, plon = 0;
    const bool has_pos = have_position(plat, plon);
    const auto groups = t114::send_groups(t114_.plan, t114_.selection, [&](const Place &p) { return row_distance(p, has_pos, plat, plon, settings_.units); });
    std::vector<ListRow> rows;
    for (const t114::Group &g : groups) {
        rows.push_back(ListRow::section(g.title));
        for (const t114::Item &it : g.items) rows.push_back(ListRow::item(it.label, it.value, vt(it.tone), 0, RowAffordance::Info));
    }
    cp0::ui::CompactListEvents ev;
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev), bottom, true, &rows);
    list_->reset_rows(rows, 0);
    lv_obj_scroll_to_y(list_->focus_object(), 0, LV_ANIM_OFF);   /* a read-only list scrolls its first item into view: the first group's name stays in sight */
    if (no_list) list_->set_hidden(true);
    t114_.scroll_row = 0;
    const bool nothing = t114_.plan.nothing_to_send();
    t114_bar({txt::kCancel, t114::send_button(t114_.plan.to_send())}, {10, 13}, nothing ? 0 : 1, {false, nothing}, {[this] { back(); }, [this] { t114_do_send(); }});
    if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[static_cast<std::size_t>(t114_.primary)]);
}

/* ------------------------------------------------------------------------------------------------ send */

void AtlasApp::t114_do_send()
{
    if (sub_ != Sub::T114Preview) return;
    if (!t114_ready() || t114_.client->busy()) {
        t114_ask_state();
        return;
    }
    /* the only way to a write: the plan the user just looked at, confirmed by the button that was pressed */
    t114_.conf = atlas::navlink::confirm(t114_.plan);
    if (!t114_.conf) {
        notice(atlas::txt::kNothingToSend);
        return;
    }
    t114_.goal = T114Goal::Send;
    t114_.running = true;
    t114_.stopping = false;
    t114_.done = 0;
    t114_.total = t114_.conf->waypoints().size();
    t114_.current = t114_.conf->waypoints().front().name;
    show_t114_run(atlas::txt::kSendingHead, t114_.current, true);
    log_line("t114: sending %d place(s)", static_cast<int>(t114_.total));
    t114_.client->send(*t114_.conf, [this](const atlas::navlink::Progress &p) { t114_progress(p); }, [this](const atlas::navlink::SendResult &r) {
        auto copy = std::make_shared<atlas::navlink::SendResult>(r);
        post([this, copy] { t114_send_done(*copy); });
    });
}

void AtlasApp::t114_send_done(const atlas::navlink::SendResult &r)
{
    if (!t114_.session || !t114_.client) return;
    t114_.running = false;
    t114_.stopping = false;
    t114_.conf.reset();
    log_line("t114: send ended (%d of %d stored)", static_cast<int>(r.stored), static_cast<int>(r.total));
    if (r.outcome == atlas::navlink::Outcome::FirmwareOld) t114_.session->bt().note_firmware_old();
    if (t114_.hello_ok) t114_start_hello();   /* the T114 page counts what is there now */
    const t114::Words w = t114::send_outcome(r, t114_.plan.n_there, t114_.plan.n_noroom, t114_.plan.n_skipped + t114_.plan.n_invalid, t114_.hello.info.max_wp, t114_.fw);
    if (w.again) {
        t114_say(w.title, w.text, {{atlas::txt::kBtnClose, [this] { t114_open_page(); }}, {atlas::txt::kBtnSendAgain, [this] {
                                                                                          t114_open_page();
                                                                                          t114_.pending = true;   /* the same places: link, listing, a new preview */
                                                                                      }}});
    } else {
        t114_say(w.title, w.text, {{atlas::txt::kOk, [this] { t114_open_page(); }}});
    }
}

/* ------------------------------------------------------------------------------------------------ receive */

void AtlasApp::show_t114_recv_preview()
{
    using namespace atlas;
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::T114Recv;
    show_tabs(false);
    set_title();
    const t114::Card card = t114::recv_card(t114_.rplan);
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_ / 2, 0);
    lv_obj_set_style_pad_hor(page_box_, space_s_, 0);
    std::vector<std::string> notes;
    if (t114_.rplan.no_time && t114_.rplan.n_mark > 0) notes.push_back(t114::old_recv_notice(t114_.hello.info.fw));
    const std::string rr = t114::recv_room_notice(t114_.rplan);
    if (!rr.empty()) notes.push_back(rr);
    auto fill = [&](bool compact) {
        t114_card(page_box_, card.head, card.sub, pal::kMuted, compact ? nonzero(card.rows) : card.rows, std::string(), compact);
        for (const std::string &n : notes) {
            lv_obj_t *l = make_label(page_box_, caption_px_, pal::kWarn, true);
            lv_obj_set_width(l, layout_.roller_w - 2 * space_s_);
            lv_label_set_text(l, n.c_str());
        }
        lv_obj_update_layout(page_box_);
        list_top_ = body_y_ + lv_obj_get_height(page_box_);
    };
    cp0_ui_list_layout_t probe{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, 0, layout_.roller_w, 1000, &probe);
    const int bottom = target_ + 2 * space_s_;
    fill(false);
    if (h_ - list_top_ - bottom < probe.section_h + probe.row_h) {
        lv_obj_clean(page_box_);
        fill(true);
    }
    const bool no_list = h_ - list_top_ - bottom < probe.section_h + probe.row_h;

    cp0::ui::CompactListEvents ev;
    auto fresh = [this](int idx) { return t114_.tap == idx && mono_ms() - t114_.tap_ms < 800; };
    ev.selected = [this, fresh](int idx) {
        if (fresh(idx)) {
            t114_.tap = -1;
            post([this, idx] { t114_tap_row(idx); });
        }
    };
    ev.activate = [this, fresh](int idx, std::intptr_t) {
        if (fresh(idx)) {
            t114_.tap = -1;
            post([this, idx] { t114_tap_row(idx); });
        }
    };
    ev.back = [this] { post([this] { back(); }); };
    t114_.row_ref.clear();
    std::vector<ListRow> rows;
    std::vector<int> dim;
    for (const t114::Group &g : t114::recv_groups(t114_.rplan)) {
        rows.push_back(ListRow::section(g.title));
        t114_.row_ref.push_back(-1);
        for (const t114::Item &it : g.items) {
            if (it.tick) {
                rows.push_back(ListRow::item(std::string(it.ticked ? kBoxOn : kBoxOff) + it.label, it.value, vt(it.tone), static_cast<std::intptr_t>(it.ref) + 1, RowAffordance::Unspecified));
            } else {
                rows.push_back(ListRow::item(it.label, it.value, vt(it.tone), 0, RowAffordance::Unspecified));
                dim.push_back(static_cast<int>(rows.size()) - 1);
            }
            t114_.row_ref.push_back(it.tick ? it.ref : -1);
        }
    }
    int first = 0;
    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].kind == cp0::ui::ListRowKind::Item && t114_.row_ref[i] >= 0) {
            first = static_cast<int>(i);
            break;
        }
    make_list_below(std::move(ev), bottom, false, &rows);
    list_->reset_rows(rows, first);
    lv_obj_scroll_to_y(list_->focus_object(), 0, LV_ANIM_OFF);   /* the first group's name stays in sight above the first item */
    if (no_list) list_->set_hidden(true);
    t114_dim_rows(dim);
    t114_bind_taps();
    t114_bar({txt::kCancel, txt::kBtnNone, "Add"}, {10, 10, 20}, 2, {}, {[this] { back(); }, [this] { t114_recv_all(); }, [this] { t114_do_receive(); }});
    t114_dim_rows(dim);
    t114_recv_toggle(-1);   /* the card and the buttons say what is ticked */
    focus(list_->focus_object());
}

/* Ticks and unticks one item (index into the plan's items; -1: only refresh what the plan says), then the card and the buttons. */
void AtlasApp::t114_recv_toggle(int index)
{
    if (sub_ != Sub::T114Recv) return;
    auto &items = t114_.rplan.items;
    if (index >= 0 && index < static_cast<int>(items.size())) {
        atlas::navlink::RecvItem &it = items[static_cast<std::size_t>(index)];
        if (it.cls == atlas::navlink::RecvClass::New || it.cls == atlas::navlink::RecvClass::Mark) it.ticked = !it.ticked;
        if (list_) {
            for (int row = 0; row < static_cast<int>(t114_.row_ref.size()); ++row)
                if (t114_.row_ref[static_cast<std::size_t>(row)] == index) {
                    ListRow r = list_->row(row);
                    std::string label = r.label;
                    const std::string on = kBoxOn, off = kBoxOff;
                    if (label.compare(0, on.size(), on) == 0) label = label.substr(on.size());
                    else if (label.compare(0, off.size(), off) == 0) label = label.substr(off.size());
                    r.label = std::string(it.ticked ? kBoxOn : kBoxOff) + label;
                    list_->update_row(row, r);
                }
        }
    }
    const int n = t114_.rplan.ticked();
    const int add = std::min(n, std::max(0, t114_.rplan.room));
    if (t114_.head) lv_label_set_text(t114_.head, (std::to_string(add) + " to add").c_str());
    if (t114_.buttons.size() >= 3) {
        int pickable = 0;
        for (const auto &it : items)
            if (it.cls == atlas::navlink::RecvClass::New || it.cls == atlas::navlink::RecvClass::Mark) ++pickable;
        set_button_text(t114_.buttons[1], n == pickable && pickable > 0 ? atlas::txt::kBtnNone : atlas::txt::kBtnAll);
        set_button_text(t114_.buttons[2], t114::add_button(add));
        const bool on = add > 0;
        set_enabled(t114_.buttons[2], on);
        if (lv_group_t *g = cdk::input_group()) {
            if (on && lv_obj_get_group(t114_.buttons[2]) != g) lv_group_add_obj(g, t114_.buttons[2]);
            if (!on && lv_obj_get_group(t114_.buttons[2]) == g) lv_group_remove_obj(t114_.buttons[2]);
        }
    }
}

void AtlasApp::t114_recv_all()
{
    if (sub_ != Sub::T114Recv) return;
    bool all = true;
    int pickable = 0;
    for (const auto &it : t114_.rplan.items)
        if (it.cls == atlas::navlink::RecvClass::New || it.cls == atlas::navlink::RecvClass::Mark) {
            ++pickable;
            all = all && it.ticked;
        }
    if (pickable == 0) return;
    for (std::size_t i = 0; i < t114_.rplan.items.size(); ++i) {
        atlas::navlink::RecvItem &it = t114_.rplan.items[i];
        if ((it.cls == atlas::navlink::RecvClass::New || it.cls == atlas::navlink::RecvClass::Mark) && it.ticked == all) t114_recv_toggle(static_cast<int>(i));
    }
}

/* Adds the ticked places to Places: one atomic save of the store, the names, symbols and times the T114 gave. The preview is the page this runs from. */
void AtlasApp::t114_do_receive()
{
    if (sub_ != Sub::T114Recv) return;
    atlas::ImportPlan plan;
    plan.add = atlas::navlink::places_to_add(t114_.rplan);
    const int asked = static_cast<int>(plan.add.size());
    const int room = std::max(0, atlas::kPlacesMax - places_->size());
    if (static_cast<int>(plan.add.size()) > room) plan.add.resize(static_cast<std::size_t>(room));
    if (plan.add.empty()) {
        if (asked > 0) message(atlas::txt::kFullTitle, atlas::txt::kFullDialogText);
        return;
    }
    const int added = static_cast<int>(plan.add.size());
    const atlas::StoreResult r = places_->apply_import(plan);
    if (r != atlas::StoreResult::Ok) {
        notice(atlas::txt::kNoticeReadOnly, true);
        return;
    }
    log_line("t114: %d places added from the T114", added);
    places_changed();
    t114_say(atlas::txt::kAddedTitle, t114::added_text(added, t114_.rplan.n_here, t114_.rplan.n_nopos), {{atlas::txt::kOk, [this] { t114_open_page(); }}});
}

/* ------------------------------------------------------------------------------------------------ back up */

void AtlasApp::open_t114_backup()
{
    export_for_t114_ = true;
    prepare_export_target();
    build_t114_backup();
}

void AtlasApp::build_t114_backup()
{
    using namespace atlas;
    if (dialog_) close_dialog();
    export_for_t114_ = true;
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::T114Backup;
    show_tabs(false);
    set_title();
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, space_m_, 0);
    lv_obj_t *note = make_label(page_box_, caption_px_, pal::kMuted, true);
    lv_obj_set_width(note, layout_.roller_w - 2 * space_m_);
    lv_label_set_text(note, t114::backup_note(t114_.hello.info.wp_count).c_str());
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { t114_backup_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const std::string home = demo_ ? (export_roots_.empty() ? std::string() : export_roots_.front().path) : home_;
    const std::string dir = export_dir_;
    const std::string file = unique_file_name(t114::backup_name(clock_now(demo_)), [&](const std::string &n) { return place_io_.exists(dir + "/" + n); });
    export_file_ = file;
    std::vector<ListRow> rows;
    const std::string what_full = std::string("All on the BLE GPS (") + std::to_string(t114_.hello.info.wp_count) + ")";
    const std::string what = fit_value(list_->layout(), txt::kBkWhat, what_full) == what_full ? what_full : "All (" + std::to_string(t114_.hello.info.wp_count) + ")";
    rows.push_back(ListRow::item(txt::kBkWhat, what, ValueTone::Normal, kBkWhat, RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kBkWhere, fit_value(list_->layout(), txt::kBkWhere, where_label(export_dir_, export_default_, home)), ValueTone::Normal, kBkWhere, RowAffordance::Edit));
    rows.push_back(ListRow::item(txt::kBkFile, fit_value(list_->layout(), txt::kBkFile, export_file_), ValueTone::Muted, kBkFile, RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kBkSave, "", ValueTone::Normal, kBkSave, RowAffordance::Action));
    list_->reset_rows(rows, 3);
    focus(list_->focus_object());
}

void AtlasApp::t114_backup_activate(std::intptr_t id)
{
    if (dialog_ || sub_ != Sub::T114Backup) return;
    if (id == kBkWhere) open_folder_browser("");
    else if (id == kBkSave) {
        if (!t114_ready()) {
            t114_ask_state();
            return;
        }
        t114_read(T114Goal::Backup);
    }
}

/* The listing is whole: its waypoints with a position go to a GPX file (the Where choice of Export), Places is not touched. */
void AtlasApp::t114_backup_save()
{
    using namespace atlas;
    int left = 0;
    const std::vector<Place> ps = t114::backup_places(t114_.dev, t114_.hello.info.wp2, &left);
    auto again = [this] { build_t114_backup(); };
    if (ps.empty() || export_dir_.empty() || export_file_.empty()) {
        build_t114_backup();
        t114_say(txt::kSaveFailTitle, txt::kSaveFailText, {{txt::kOk, nullptr}});
        return;
    }
    const std::string path = export_dir_ + "/" + export_file_;
    if (!place_io_.write_atomic(path, write_gpx(ps))) {
        log_line("t114: backup: cannot write the file");
        const std::string why = save_fail_text(export_dir_);
        build_t114_backup();
        t114_say(txt::kSaveFailTitle, why, {{txt::kOk, nullptr}});
        return;
    }
    log_line("t114: backup: %d waypoint(s) written", static_cast<int>(ps.size()));
    const std::string home = demo_ ? (export_roots_.empty() ? std::string() : export_roots_.front().path) : home_;
    const std::string text = t114::backup_done_text(static_cast<int>(ps.size()), where_phrase(export_dir_, export_default_, home), export_file_);
    build_t114_backup();
    t114_say(txt::kSavedTitle, text, {{txt::kOk, [this] { t114_open_page(); }}});
    (void)again;
}

/* ------------------------------------------------------------------------------------------------ keys */

bool AtlasApp::t114_key(const key_item &item)
{
    if (!t114_family()) return false;
    t114_.tap = -1;
    const bool ctrl = (item.mods & KBD_MOD_CTRL) != 0, shift = (item.mods & KBD_MOD_SHIFT) != 0, alt = (item.mods & (KBD_MOD_ALT | KBD_MOD_LOGO)) != 0;
    if (alt || sub_ == Sub::FolderBrowser) return false;
    lv_group_t *g = cdk::input_group();
    lv_obj_t *cur = g ? lv_group_get_focused(g) : nullptr;
    int on_btn = -1;
    for (std::size_t i = 0; i < t114_.buttons.size(); ++i)
        if (t114_.buttons[i] == cur) on_btn = static_cast<int>(i);
    const bool on_list = list_ && cur == list_->focus_object();
    const unsigned k = item.key_code;
    /* the page's keys */
    if (ctrl) {
        if (sub_ == Sub::T114 && (k == KEY_S || k == KEY_R || k == KEY_B)) {
            const T114Goal goal = k == KEY_S ? T114Goal::Send : k == KEY_R ? T114Goal::Receive : T114Goal::Backup;
            /* the toolkit's keypad also sends the letter's raw code as an LVGL key: R (evdev 19) is LV_KEY_RIGHT, which would open the highlighted row after
             * this key (W, E and T are Up, Down and Left; the launcher's decision of 2026-10-05, as Vinyl's key echo). The highlight goes to the row this
             * key means first, so that echo does the same thing (the second start finds the run going and does nothing). */
            if (list_) list_->select(k == KEY_S ? 0 : k == KEY_R ? 1 : 2, false);
            post([this, goal] {
                if (sub_ == Sub::T114 && !dialog_) t114_start(goal);
            });
            return true;
        }
        if (sub_ == Sub::T114Choose && k == KEY_S) {
            post([this] {
                if (sub_ == Sub::T114Choose && !dialog_) t114_choose_activate(kChAll);
            });
            return true;
        }
        if (k == KEY_A && sub_ == Sub::T114Pick) {
            post([this] { t114_pick_all(); });
            return true;
        }
        if (k == KEY_A && sub_ == Sub::T114Recv) {
            post([this] { t114_recv_all(); });
            return true;
        }
        return false;
    }
    if (k == KEY_SPACE && on_list && (sub_ == Sub::T114Pick || sub_ == Sub::T114Recv)) {
        const int sel = list_->selected();
        post([this, sel] { t114_tap_row(sel); });
        return true;
    }
    if (k == KEY_ENTER && on_list && (sub_ == Sub::T114Pick || sub_ == Sub::T114Recv)) {   /* Enter is the page's last button; the list's own Enter does nothing here */
        post([this] {
            if (t114_.buttons.size() < 3 || lv_obj_has_state(t114_.buttons[2], LV_STATE_DISABLED) || t114_.acts.size() < 3 || dialog_) return;
            const std::function<void()> fn = t114_.acts[2];
            fn();
        });
        return true;
    }
    if (t114_.buttons.empty()) return false;
    if (k == KEY_TAB) {
        t114_focus_ring(!shift);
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
            const int to = t114::ring_step(on_btn, static_cast<int>(t114_.buttons.size()), k == KEY_RIGHT, off);
            if (to >= 0 && to != on_btn) t114_focus_button(t114_.buttons[static_cast<std::size_t>(to)]);
            return true;
        }
        if (k == KEY_UP || k == KEY_DOWN) {
            if (sub_ == Sub::T114Preview && list_) {   /* the preview's list is read only: the arrows scroll it */
                lv_obj_scroll_by(list_->focus_object(), 0, k == KEY_UP ? list_->layout().row_h : -list_->layout().row_h, LV_ANIM_OFF);
            } else if (sub_ == Sub::RoutePreview && page_box_) {   /* a route's preview: the arrows scroll a long notice */
                lv_obj_scroll_by_bounded(page_box_, 0, k == KEY_UP ? row_ : -row_, LV_ANIM_OFF);
            } else if (k == KEY_UP && list_ && (sub_ == Sub::T114Pick || sub_ == Sub::T114Recv)) {
                lv_group_focus_obj(list_->focus_object());
            }
            return true;
        }
    }
    return false;
}

} // namespace atlasui
