/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Follow route (0.8.0, phase B): Follow on BLE GPS and the navigation controls. The only file of the app that plans a follow, starts one, reads
 * what the device navigates and sends a control (docs/decisions.md "Follow route, phase B").
 *
 * Follow: the route page's Follow on BLE GPS opens the BLE GPS page (its link card, the session of the T114 pages); when the link is up and HELLO answered,
 * the device's routes are listed (read only, to their end) and its navigation state is read, the follow is planned (core/navlink_follow_plan.hpp) and the
 * Follow preview shows it (core/route_follow_model.hpp): the route, the copy on the BLE GPS, Direction and Start at, what Follow replaces, and "Nothing
 * starts before Follow" with Cancel (the focus) and Follow. Several device routes that are this one: "Which route?" first. A route the device does not
 * hold, a firmware without navigation, a busy device, a list not read to its end or a lost link: the preview says why and Follow is dimmed. Only the Follow
 * button's action (follow_do) makes the ConfirmedFollow (confirm(), the one call) and hands it to Client::follow (the one call); its answer is said in a
 * dialog over the route page (OK, Controls). An answer that did not come says it is unknown whether it was done: nothing is ever sent again by Atlas.
 *
 * The controls: a sheet over the route page (its options, or Controls in that dialog). It reads the device's state first; its rows are Pause or Resume,
 * Next point, Previous point, Reverse and Stop navigation (a row the device would refuse now is dimmed; Stop is always there, also when the state is
 * unknown). A row's press makes the ConfirmedControl (press_control(), the one call, in nav_press) and hands it to Client::control (the one call); the
 * state is read again after every answer (a control names no route). Esc, Back or a tap outside closes the sheet, never while a control waits for its
 * answer. Nothing stored on the device is changed or removed by any of this.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "app.hpp"
#include "nav_text.hpp"
#include "navlink_follow_plan.hpp"
#include "places_text.hpp"
#include "route_follow_model.hpp"
#include "routes_page.hpp"
#include "routes_text.hpp"
#include "t114_model.hpp"
#include "t114_text.hpp"

#include "cp0_ui_metrics_lvgl.h"
#include "keyboard_input.h"

#include <linux/input-event-codes.h>

#include <algorithm>

namespace atlasui {

using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

/* What Follow and the controls keep. The plan, the confirmed follow and the confirmed control exist in this file only. */
struct FollowUi {
    /* the follow */
    std::string id;                                       /* the Atlas route */
    atlas::Route route;
    std::uint32_t sent_id = 0;                            /* the id its last send from this deck got (settings.conf) */
    atlas::navlink::DeviceRouteList list;
    atlas::navlink::NavStateRead nav;
    atlas::rfollow::Reading reading;
    atlas::navlink::FollowOptions options;
    atlas::navlink::FollowPlan plan;
    std::optional<atlas::navlink::ConfirmedFollow> conf;
    std::string dev_name;                                 /* the copy followed, as the device lists it */
    unsigned dev_points = 0;                              /* its legs in the device's numbering (one more for a loop) */
    atlas::navlink::NavStart start = atlas::navlink::NavStart::NearestLeg;
    std::vector<std::uint32_t> which_ids;
    std::vector<std::string> which_detail;
    lv_obj_t *which_line = nullptr;
    std::vector<lv_obj_t *> seg;                          /* the preview's segments: Forward, Reverse, Nearest leg, First point */
    bool result = false;                                  /* the dialog Follow ended with is open over the route page */
    /* the client's answers, handed over by post() */
    atlas::navlink::RouteListResult list_res;
    atlas::navlink::NavStateResult state_res;
    atlas::navlink::NavWriteResult write_res;
    /* the controls sheet */
    lv_obj_t *sheet = nullptr;                            /* the sheet's overlay (sheet_ while it is open) */
    atlas::rfollow::Phase phase = atlas::rfollow::Phase::Link;
    atlas::navlink::NavStateRead sheet_nav;               /* what the sheet shows: the device's state as last read */
    std::vector<atlas::rfollow::SheetRow> rows;
    std::vector<atlas::navlink::RouteEntry> names;        /* the device's routes, for the name of the one it follows */
    bool names_read = false, names_tried = false;
    bool fw_old = false;                                  /* the device answered that it has no navigation */
    std::string said;                                     /* what the last control's answer said ("" done) */
    atlas::t114::Tone said_tone = atlas::t114::Tone::Normal;
    std::string link_sig;
    bool op = false;                                      /* a read of the sheet is on its way */
    bool sending = false;                                 /* a control went out and its answer has not come */
    int pick = -1;                                        /* the row the user moved the highlight to (rfollow::row_slot), -1 none: Back */
    std::int64_t built_ms = 0;                            /* when the sheet was last built: no control is pressed in the 400 ms after */
};

namespace {

constexpr std::uint32_t kAmberBox = 0x2A2210;   /* the canvas's notice box */
constexpr std::uint32_t kSegOn = 0x4C8DFF;      /* the canvas's chosen segment */
constexpr std::uint32_t kSegOff = 0x2A2A2A;     /* the canvas's other segment */

FollowUi &state_of(std::shared_ptr<FollowUi> &p)
{
    if (!p) p = std::make_shared<FollowUi>();
    return *p;
}

int text_w(const lv_font_t *f, const std::string &s)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, s.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return static_cast<int>(p.x);
}

int text_h(const lv_font_t *f, const std::string &s, int width)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, s.c_str(), f, 0, 0, std::max(1, width), LV_TEXT_FLAG_NONE);
    return static_cast<int>(p.y);
}

/* The sheet's state line: its parts on as few lines as fit `width`, a line break in place of a " · " (never inside a part, so "2.7 km to go" and
 * "point 4 of 12" stay whole and no line starts with the dot); a part wider than the line alone (a long name) is wrapped by the label. */
std::string fit_parts(const lv_font_t *f, const std::vector<std::string> &parts, int width)
{
    std::string out, line;
    for (const std::string &p : parts) {
        if (line.empty()) {
            line = p;
            continue;
        }
        const std::string joined = line + " \xC2\xB7 " + p;
        if (text_w(f, joined) <= width) {
            line = joined;
        } else {
            out += line + "\n";
            line = p;
        }
    }
    return out + line;
}

/* The list's thin bar at its right edge also at rest (the toolkit's list shows its own only while it moves, then hides it): the sheet's cue that its rows
 * scroll, as the preview's page shows it. The same place and size as LVGL's own bar (lv_obj_get_scrollbar_area), drawn while that one is off. */
void rest_scrollbar_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_current_target_obj(e);
    if (!o || lv_obj_get_scrollbar_mode(o) != LV_SCROLLBAR_MODE_OFF) return;
    const int32_t st = lv_obj_get_scroll_top(o), sb = lv_obj_get_scroll_bottom(o);
    if (st <= 0 && sb <= 0) return;
    const int32_t h = lv_obj_get_height(o);
    const int32_t top = lv_obj_get_style_pad_top(o, LV_PART_SCROLLBAR), bottom = lv_obj_get_style_pad_bottom(o, LV_PART_SCROLLBAR);
    const int32_t right = lv_obj_get_style_pad_right(o, LV_PART_SCROLLBAR), thick = lv_obj_get_style_width(o, LV_PART_SCROLLBAR);
    const int32_t content = h + st + sb, track = h - top - bottom, min_h = LV_DPX(10);
    if (content <= 0 || track <= 0 || thick <= 0) return;
    const int32_t bar = std::max(track * h / content, min_h);
    const int32_t rem = track - bar, scroll = content - h;
    const int32_t y = scroll > 0 ? rem - rem * sb / scroll : 0;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int32_t y_top = a.y1 + top, y_end = a.y2 - bottom;
    a.x2 -= right;
    a.x1 = a.x2 - thick + 1;
    a.y1 = std::max(y_top, y_top + y);
    a.y2 = std::min(y_end, a.y1 + bar - 1);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    lv_obj_init_draw_rect_dsc(o, LV_PART_SCROLLBAR, &d);
    lv_draw_rect(lv_event_get_layer(e), &d, &a);
}

std::uint32_t tone_rgb(atlas::t114::Tone t)
{
    switch (t) {
    case atlas::t114::Tone::Ok: return pal::kOk;
    case atlas::t114::Tone::Warn: return pal::kWarn;
    case atlas::t114::Tone::Bad: return pal::kBad;
    case atlas::t114::Tone::Muted: return pal::kMuted;
    case atlas::t114::Tone::Normal: break;
    }
    return pal::kText;
}

/* the plan with the choices made: the one place a follow is planned */
void replan(FollowUi &f, const atlas::navlink::Hello &hello)
{
    f.plan = atlas::navlink::plan_follow(atlas::navlink::FollowRoute{f.route, f.sent_id}, f.list, f.nav, hello, f.options);
}

std::string day_of(const std::string &yyyymmdd)
{
    if (yyyymmdd.size() != 8) return std::string();
    return yyyymmdd.substr(0, 4) + "-" + yyyymmdd.substr(4, 2) + "-" + yyyymmdd.substr(6, 2);
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the follow */

void AtlasApp::route_follow(const std::string &id)
{
    const atlas::RouteInfo *i = rte_.store ? rte_.store->find(id) : nullptr;
    if (!i || dialog_ || tdlg_ || rte_.busy) return;
    if (i->too_long) {
        notice(atlas::txt::kNoticeRtTooLong, true);
        return;
    }
    close_sheet();
    FollowUi &f = state_of(fol_);
    f = FollowUi();
    f.id = id;
    rte_.page_id = id;
    t114_.origin = Origin::RoutePage;
    t114_.back = T114Back::Origin;
    t114_.goal = T114Goal::Follow;
    t114_open_page();
    t114_.pending = true;   /* after the page: the link and HELLO come, then the device's routes and its state, then the preview */
}

void AtlasApp::follow_read()
{
    if (!fol_) return;
    if (t114_ready() && t114_.client->busy()) return;   /* a HELLO is on its way: the next tick is the one */
    if (!t114_ready()) {
        t114_ask_state();
        return;
    }
    FollowUi &f = *fol_;
    atlas::Route r;
    if (!rte_.store || rte_.store->load_route(f.id, r) != atlas::RouteResult::Ok) {
        t114_say(atlas::txt::kNoticeRtCannotShow, std::string(), {{atlas::txt::kOk, [this] { t114_leave(); }}});
        return;
    }
    f.route = std::move(r);
    f.sent_id = atlas::sent_route_gps_id(settings_, f.id);
    f.list = atlas::navlink::DeviceRouteList();
    f.nav = atlas::navlink::NavStateRead();
    f.reading = atlas::rfollow::Reading();
    f.reading.fw = t114_.hello.hello.fw.empty() ? t114_.fw : t114_.hello.hello.fw;
    f.options = atlas::navlink::FollowOptions();
    f.conf.reset();
    t114_.goal = T114Goal::Follow;
    t114_.writing = false;
    if (!atlas::navlink::firmware_has_nav(t114_.hello.hello)) {   /* the firmware cannot navigate: the preview says so, nothing is read */
        follow_plan_now();
        return;
    }
    t114_.running = true;
    t114_.stopping = false;
    t114_.done = 0;
    t114_.total = static_cast<std::size_t>(std::max(0, atlas::navlink::route_device_info(t114_.hello.hello).rt_count));
    t114_.current.clear();
    show_t114_run(atlas::txt::kReadingHead, std::string(), true);
    follow_read_routes(false);
}

void AtlasApp::follow_read_routes(bool for_sheet)
{
    if (fol_) fol_->op = for_sheet;
    const bool started = t114_.client->list_routes(
        [this, for_sheet](const atlas::navlink::Progress &p) {
            if (!for_sheet) t114_progress(p);
        },
        [this, for_sheet](const atlas::navlink::RouteListResult &res) {
            auto copy = std::make_shared<atlas::navlink::RouteListResult>(res);
            post([this, copy, for_sheet] {   /* never inside the client's own call */
                if (!fol_) return;
                fol_->op = false;
                fol_->list_res = *copy;
                if (for_sheet) nav_sheet_names_done();
                else follow_list_done();
            });
        });
    if (!started && fol_) {   /* another operation runs: said as an incomplete list */
        fol_->op = false;
        fol_->list_res = atlas::navlink::RouteListResult();
        fol_->list_res.outcome = atlas::navlink::Outcome::Busy;
        post([this, for_sheet] {
            if (for_sheet) nav_sheet_names_done();
            else follow_list_done();
        });
    }
}

void AtlasApp::follow_nav_state(bool for_sheet)
{
    if (fol_) fol_->op = for_sheet;
    const bool started = t114_.client->nav_state([this, for_sheet](const atlas::navlink::NavStateResult &res) {
        auto copy = std::make_shared<atlas::navlink::NavStateResult>(res);
        post([this, copy, for_sheet] {
            if (!fol_) return;
            fol_->op = false;
            fol_->state_res = *copy;
            if (for_sheet) nav_sheet_state_done();
            else follow_state_done();
        });
    });
    if (!started && fol_) {   /* not read: the state is unknown (not blocking) */
        fol_->op = false;
        fol_->state_res = atlas::navlink::NavStateResult();
        fol_->state_res.outcome = atlas::navlink::Outcome::NoAnswer;
        post([this, for_sheet] {
            if (for_sheet) nav_sheet_state_done();
            else follow_state_done();
        });
    }
}

void AtlasApp::follow_list_done()
{
    using atlas::navlink::Outcome;
    if (!t114_.session || !t114_.client || !fol_) return;
    const bool stop = t114_.stopping;   /* Cancel pressed while the last page was on its way: the reading still ends there */
    t114_.running = false;
    t114_.stopping = false;
    if (sub_ != Sub::T114Run) return;
    FollowUi &f = *fol_;
    const atlas::navlink::RouteListResult &r = f.list_res;
    if (r.outcome == Outcome::Cancelled || stop) {
        t114_open_page();
        return;
    }
    if (r.outcome == Outcome::FirmwareOld) t114_.session->bt().note_firmware_old();
    f.list.items = r.items;
    f.list.complete = r.complete();
    f.list.busy = r.outcome == Outcome::Busy;
    f.reading.link_lost = r.outcome == Outcome::LinkLost;
    log_line("follow: the BLE GPS lists %d route(s)%s", static_cast<int>(r.items.size()), f.list.complete ? "" : " (not to the end)");
    if (!f.list.complete || f.reading.link_lost) {   /* the preview says why; what it navigates is not read */
        follow_plan_now();
        return;
    }
    t114_.running = true;   /* Cancel still stops it (between two requests) */
    follow_nav_state(false);
}

void AtlasApp::follow_state_done()
{
    using atlas::navlink::Outcome;
    if (!t114_.session || !t114_.client || !fol_) return;
    const bool stop = t114_.stopping;   /* as above: a Cancel while the answer was on its way */
    t114_.running = false;
    t114_.stopping = false;
    if (sub_ != Sub::T114Run) return;
    FollowUi &f = *fol_;
    const atlas::navlink::NavStateResult &r = f.state_res;
    if (r.outcome == Outcome::Cancelled || stop) {
        t114_open_page();
        return;
    }
    f.nav = atlas::navlink::NavStateRead();
    if (r.outcome == Outcome::Ok) {
        f.nav.known = true;
        f.nav.state = r.state;
    } else if (r.outcome == Outcome::LinkLost) {
        f.reading.link_lost = true;
    }
    /* the fix: Atlas's own position stream, when it comes from this very BLE GPS (the state's bit says it only while the device navigates) */
    const bool stream = ble_ && !settings_.gps_ble.empty() && ble_->config().on && ble_->config().address == settings_.gps_ble && ble_->link() == atlas::BleLink::Live;
    f.nav.fix = atlas::rfollow::gps_fix(stream, stream ? ble_->status(mono_ms()) : atlas::GpsStatus());
    log_line("follow: navigation state %s", f.nav.known ? (f.nav.state.active() ? "navigating" : "idle") : "not read");
    follow_plan_now();
}

void AtlasApp::follow_plan_now()
{
    if (!fol_) return;
    FollowUi &f = *fol_;
    replan(f, t114_.hello.hello);
    if (f.plan.needs_choice() && !f.reading.link_lost) {
        show_follow_which();
        return;
    }
    show_follow_preview();
}

/* "Which route?" (artboard C): the device holds several routes that are this one. A row's detail is the line under the list (the list has one line a row). */
void AtlasApp::show_follow_which()
{
    using namespace atlas;
    if (!fol_) return;
    FollowUi &f = *fol_;
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::FollowWhich;
    show_tabs(false);
    set_title();
    const RouteSent *rs = route_sent(settings_, f.id);
    const rfollow::Which w = rfollow::which(f.plan, rs ? day_of(rs->date) : std::string(), settings_.units);
    log_line("follow: which route (%d copies)", static_cast<int>(w.rows.size()));
    const int tw = layout_.roller_w - 2 * space_m_;
    const lv_font_t *cf = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_ / 2, 0);
    lv_obj_set_style_pad_hor(page_box_, space_m_, 0);
    lv_obj_t *t = make_label(page_box_, caption_px_ + 1, pal::kMuted, true);
    lv_obj_set_width(t, tw);
    lv_label_set_text(t, w.text.c_str());
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    /* below the list: the highlighted copy's line, then the note, then Cancel */
    f.which_detail.clear();
    f.which_ids.clear();
    int detail_h = 0;
    for (const rfollow::WhichRow &r : w.rows) {
        f.which_detail.push_back(r.detail);
        f.which_ids.push_back(r.id);
        detail_h = std::max(detail_h, text_h(cf, r.value + " \xC2\xB7 " + r.detail, tw));   /* the longer form: a dropped count goes there */
    }
    const int note_h = text_h(cf, w.footer, tw);
    const int foot_h = target_ + 2 * space_s_;
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int index, std::intptr_t) {
        post([this, index] {
            if (!fol_ || sub_ != Sub::FollowWhich || dialog_ || index < 0 || index >= static_cast<int>(fol_->which_ids.size())) return;
            fol_->options.chosen = fol_->which_ids[static_cast<std::size_t>(index)];
            replan(*fol_, t114_.hello.hello);
            show_follow_preview();
        });
    };
    ev.selected = [this](int) { post([this] { follow_which_detail(); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev), detail_h + note_h + foot_h + 2 * space_s_);
    std::vector<ListRow> rows;
    for (std::size_t i = 0; i < w.rows.size(); ++i)
        rows.push_back(ListRow::item(w.rows[i].label, w.rows[i].value, ValueTone::Muted, static_cast<std::intptr_t>(i + 1), RowAffordance::Open));
    drop_cut_values(list_->layout(), rows);   /* the name stays whole: the count goes first, to the line under the list */
    for (std::size_t i = 0; i < rows.size() && i < f.which_detail.size(); ++i)
        if (rows[i].value.empty() && !w.rows[i].value.empty()) f.which_detail[i] = w.rows[i].value + " \xC2\xB7 " + f.which_detail[i];
    list_->reset_rows(rows, 0);
    const cp0_ui_list_layout_t &ll = list_->layout();
    f.which_line = make_label(page_->root(), caption_px_ + 1, pal::kMuted, true);   /* grey: the Routes list's detail line */
    lv_obj_set_width(f.which_line, tw);
    lv_obj_set_pos(f.which_line, layout_.roller_x + space_m_, ll.y + ll.h + space_s_ / 2);
    t114_.line = f.which_line;   /* outside the bar: clear_page_objects deletes it */
    follow_which_detail();
    rte_.detail = make_label(page_->root(), caption_px_ + 1, pal::kMuted, true);   /* the note above Cancel (clear_page_objects deletes it) */
    lv_obj_set_width(rte_.detail, tw);
    lv_label_set_text(rte_.detail, w.footer.c_str());
    lv_obj_set_pos(rte_.detail, layout_.roller_x + space_m_, h_ - foot_h - note_h - space_s_ / 2);
    route_footer(std::string(), {txt::kCancel}, 0, {[this] { back(); }});
    focus(list_->focus_object());
}

void AtlasApp::follow_which_detail()
{
    if (!fol_ || sub_ != Sub::FollowWhich || !list_ || !fol_->which_line) return;
    const int sel = list_->selected();
    const std::string d = sel >= 0 && sel < static_cast<int>(fol_->which_detail.size()) ? fol_->which_detail[static_cast<std::size_t>(sel)] : std::string();
    lv_label_set_text(fol_->which_line, d.c_str());
}

/* The Follow preview (artboard B) or the blocked preview (F): the card, Direction and Start at, the amber box, the neutral line, and at the bottom "Nothing starts
 * before Follow" with Cancel (the focus) and Follow. */
void AtlasApp::show_follow_preview()
{
    using namespace atlas;
    if (!fol_) return;
    FollowUi &f = *fol_;
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::FollowPreview;
    show_tabs(false);
    set_title();
    const rfollow::Preview v = rfollow::preview(f.plan, f.route.name, f.reading, settings_.units);
    log_line("follow: preview (%s)", v.blocked ? "blocked" : v.can_follow ? "can follow" : "no copy chosen");
    const std::vector<std::string> labels = {v.left, txt::kBtnFollow};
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
    {   /* the cue that more is below: the lists' thin bar at the right edge, shown for as long as the page is taller than its room (the Send preview's) */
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
    const lv_font_t *bf = fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_);
    const lv_font_t *nf = fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_);
    const int inner = layout_.roller_w - 2 * space_s_ - 2 * space_s_;   /* the page box's padding and the card's */
    {   /* the card: its head, then a line per row (name grey at the left, value at the right; a value too long for that goes under its name, whole) */
        lv_obj_t *c = lv_obj_create(page_box_);
        plain(c);
        lv_obj_set_size(c, lv_pct(100), LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(c, lv_color_hex(pal::kPanel), 0);
        lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(c, cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S], 0);
        lv_obj_set_style_pad_all(c, space_s_, 0);
        lv_obj_set_style_pad_row(c, 2, 0);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
        lv_obj_t *head = make_label(c, body_px_ + 2, pal::kText, true);
        lv_obj_set_width(head, lv_pct(100));
        lv_label_set_text(head, v.head.c_str());
        for (const rfollow::Row &r : v.rows) {
            const bool beside = text_w(nf, r.name) + space_m_ + text_w(bf, r.value) <= inner;
            lv_obj_t *row = lv_obj_create(c);
            plain(row);
            lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_flex_flow(row, beside ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, beside ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);   /* stacked: the name at the left */
            lv_obj_set_style_pad_column(row, space_m_, 0);
            lv_obj_t *n = make_label(row, caption_px_, pal::kMuted, false);
            lv_label_set_text(n, r.name.c_str());
            if (beside) {
                lv_obj_set_flex_grow(n, 1);
                lv_obj_set_width(n, 0);
            }
            lv_obj_t *val = make_label(row, body_px_, tone_rgb(r.tone), !beside);
            if (!beside) lv_obj_set_width(val, lv_pct(100));
            lv_label_set_text(val, r.value.c_str());
        }
    }
    f.seg.clear();
    if (v.choices) {   /* Direction and Start at: two segments each, the chosen one filled (the canvas's blue); one row each, or the label above its pair */
        const char *names[2] = {txt::kFollowRowDirection, txt::kFollowRowStart};
        const char *opts[4] = {txt::kFollowForward, txt::kFollowReverse, txt::kFollowNearestLeg, txt::kFollowFirstPoint};
        const lv_font_t *lf = fonts_ ? fonts_->label(body_px_) : cp0_ui_font_px(body_px_);
        lv_group_t *g = cdk::input_group();
        for (int k = 0; k < 2; ++k) {
            const int seg_w = text_w(bf, opts[2 * k]) + text_w(bf, opts[2 * k + 1]) + 4 * space_m_ + space_s_;
            const bool beside = text_w(lf, names[k]) + space_m_ + seg_w <= inner;
            lv_obj_t *row = lv_obj_create(page_box_);
            plain(row);
            lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);   /* the ring is drawn round the button, outside it */
            lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
            lv_obj_set_style_pad_hor(row, space_s_, 0);
            lv_obj_set_style_pad_ver(row, 2, 0);
            lv_obj_set_flex_flow(row, beside ? LV_FLEX_FLOW_ROW : LV_FLEX_FLOW_COLUMN);
            lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, beside ? LV_FLEX_ALIGN_CENTER : LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);   /* stacked: the label at the left */
            lv_obj_set_style_pad_column(row, space_s_, 0);
            lv_obj_set_style_pad_row(row, space_s_ / 2, 0);
            lv_obj_t *l = make_label(row, body_px_, pal::kMuted, false);
            lv_label_set_text(l, names[k]);
            if (beside) {
                lv_obj_set_flex_grow(l, 1);
                lv_obj_set_width(l, 0);
            }
            lv_obj_t *pair = row;
            if (!beside) {
                pair = lv_obj_create(row);
                plain(pair);
                lv_obj_add_flag(pair, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
                lv_obj_set_size(pair, lv_pct(100), LV_SIZE_CONTENT);
                lv_obj_set_flex_flow(pair, LV_FLEX_FLOW_ROW);
                lv_obj_set_style_pad_column(pair, space_s_, 0);
            }
            for (int j = 0; j < 2; ++j) {
                const int index = 2 * k + j;
                lv_obj_t *b = make_button(pair, opts[index], nullptr);
                lv_obj_set_style_min_width(b, 0, 0);
                lv_obj_set_style_pad_hor(b, space_m_, 0);
                if (!beside) {
                    lv_obj_set_width(b, 0);
                    lv_obj_set_flex_grow(b, 1);
                }
                lv_obj_set_style_outline_width(b, pal::kRingPx, LV_STATE_FOCUS_KEY);
                lv_obj_set_style_outline_pad(b, 2, LV_STATE_FOCUS_KEY);   /* outside, with a gap: visible round the chosen (blue) segment too */
                lv_obj_set_style_outline_color(b, lv_color_hex(pal::kFocus), LV_STATE_FOCUS_KEY);
                lv_obj_set_style_outline_opa(b, LV_OPA_COVER, LV_STATE_FOCUS_KEY);
                lv_obj_set_user_data(b, reinterpret_cast<void *>(static_cast<intptr_t>(index)));
                lv_obj_add_event_cb(b, [](lv_event_t *e) {
                    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
                    const int at = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(lv_event_get_current_target_obj(e))));
                    if (mono_ms() - self->t114_.bar_ms < 400) return;   /* the release of the key that opened the page */
                    self->post([self, at] { self->follow_choose(at / 2, at % 2); });
                }, LV_EVENT_CLICKED, this);
                if (g) lv_group_add_obj(g, b);
                f.seg.push_back(b);
            }
        }
        follow_style_segments();
    }
    const int tw = layout_.roller_w - 2 * space_s_;
    if (v.blocked || !v.warnings.empty()) {   /* the amber box: the reason Follow is off, or what Follow replaces and what to know */
        lv_obj_t *box = lv_obj_create(page_box_);
        plain(box);
        lv_obj_set_size(box, tw, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(box, lv_color_hex(kAmberBox), 0);
        lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(box, cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S], 0);
        lv_obj_set_style_pad_all(box, space_s_, 0);
        lv_obj_set_style_pad_row(box, space_s_ / 2, 0);
        lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
        std::vector<std::pair<std::string, std::uint32_t>> lines;
        if (v.blocked) {
            lines.emplace_back(v.problem, pal::kWarn);
            if (!v.problem_detail.empty()) lines.emplace_back(v.problem_detail, pal::kText);
        } else {
            for (const std::string &w : v.warnings) lines.emplace_back(w, pal::kWarn);
        }
        for (const auto &ln : lines) {
            lv_obj_t *l = make_label(box, caption_px_ + 1, ln.second, true);
            lv_obj_set_width(l, lv_pct(100));
            lv_label_set_text(l, ln.first.c_str());
        }
    }
    if (!v.neutral.empty()) {
        lv_obj_t *n = make_label(page_box_, caption_px_ + 1, pal::kMuted, true);
        lv_obj_set_width(n, tw);
        lv_obj_set_style_pad_hor(n, space_s_ / 2, 0);
        lv_label_set_text(n, v.neutral.c_str());
    }
    std::vector<std::function<void()>> acts = {[this] { back(); }, nullptr};
    if (v.can_follow) acts[1] = [this] { follow_do(); };   /* the only way to a start */
    route_footer(v.footer, labels, 0, std::move(acts));
    if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[0]);   /* the focus starts on Cancel (the canvas): Enter alone never starts */
}

void AtlasApp::follow_choose(int what, int value)
{
    if (!fol_ || sub_ != Sub::FollowPreview || dialog_) return;
    FollowUi &f = *fol_;
    if (what == 0) f.options.reverse = value == 1;
    else f.options.start = value == 1 ? atlas::navlink::NavStart::FirstPoint : atlas::navlink::NavStart::NearestLeg;
    replan(f, t114_.hello.hello);
    follow_style_segments();
    const std::size_t at = static_cast<std::size_t>(2 * what + value);
    if (at < f.seg.size()) t114_focus_button(f.seg[at]);
}

void AtlasApp::follow_style_segments()
{
    if (!fol_ || fol_->seg.size() != 4) return;
    const FollowUi &f = *fol_;
    const bool on[4] = {!f.options.reverse, f.options.reverse, f.options.start == atlas::navlink::NavStart::NearestLeg,
                        f.options.start == atlas::navlink::NavStart::FirstPoint};
    for (int i = 0; i < 4; ++i) {
        lv_obj_set_style_bg_color(f.seg[static_cast<std::size_t>(i)], lv_color_hex(on[i] ? kSegOn : kSegOff), 0);
        lv_obj_set_style_border_color(f.seg[static_cast<std::size_t>(i)], lv_color_hex(on[i] ? kSegOn : kSegOff), 0);   /* no edge of its own (the canvas) */
    }
}

void AtlasApp::follow_do()
{
    if (sub_ != Sub::FollowPreview || !fol_ || !fol_->plan.ok()) return;
    if (!t114_ready() || t114_.client->busy()) {
        t114_ask_state();
        return;
    }
    FollowUi &f = *fol_;
    /* the only way to a start: the plan the user just looked at, confirmed by the button that was pressed */
    f.conf = atlas::navlink::confirm(f.plan);
    if (!f.conf) return;
    const atlas::navlink::RouteEntry *m = f.plan.matched();
    f.dev_name = m ? m->name : f.route.name;
    f.dev_points = m ? static_cast<unsigned>(m->npoints) + ((m->flags & 1) ? 1u : 0u) : 0u;
    f.start = f.plan.request.start;
    t114_.running = true;
    t114_.stopping = false;
    t114_.writing = true;
    /* the page while the answer comes: what goes, no button (the request in flight cannot be taken back) */
    if (dialog_) close_dialog();
    clear_page_objects();
    sub_ = Sub::FollowRun;
    show_tabs(false);
    set_title();
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, layout_.roller_x, body_y_);
    lv_obj_set_size(page_box_, layout_.roller_w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(page_box_, space_m_, 0);
    lv_obj_set_style_pad_row(page_box_, space_s_, 0);
    const int tw = layout_.roller_w - 2 * space_m_;
    lv_obj_t *head = make_label(page_box_, body_px_ + 2, pal::kText, true);
    lv_obj_set_width(head, tw);
    lv_label_set_text(head, atlas::txt::kFollowStartingHead);
    lv_obj_t *name = make_label(page_box_, body_px_, pal::kText, true);
    lv_obj_set_width(name, tw);
    lv_label_set_text(name, f.dev_name.c_str());
    lv_obj_t *how = make_label(page_box_, caption_px_ + 1, pal::kMuted, true);
    lv_obj_set_width(how, tw);
    const std::string how_text = std::string(f.options.reverse ? atlas::txt::kFollowReverse : atlas::txt::kFollowForward) + " \xC2\xB7 " +
                                 (f.start == atlas::navlink::NavStart::FirstPoint ? atlas::txt::kFollowFirstPoint : atlas::txt::kFollowNearestLeg);
    lv_label_set_text(how, how_text.c_str());
    log_line("follow: starting (%s, %s)", f.options.reverse ? "reverse" : "forward", f.start == atlas::navlink::NavStart::FirstPoint ? "first point" : "nearest leg");
    t114_.client->follow(*f.conf, [this](const atlas::navlink::NavWriteResult &res) {
        auto copy = std::make_shared<atlas::navlink::NavWriteResult>(res);
        post([this, copy] {
            if (!fol_) return;
            fol_->write_res = *copy;
            follow_done();
        });
    });
}

void AtlasApp::follow_cancel()
{
    if (!t114_.client || !fol_) return;
    /* the request went out and its answer has not come: nothing can take it back now; its answer tells what happened */
    if (t114_.client->write_unanswered()) return;
    if (t114_.client->busy() && !t114_.stopping) {   /* the device answered BUSY and the request waits to go out again: that is cancelled */
        t114_.stopping = true;
        t114_.client->cancel();
    }
}

void AtlasApp::follow_done()
{
    if (!t114_.session || !t114_.client || !fol_) return;
    t114_.running = false;
    t114_.stopping = false;
    t114_.writing = false;
    FollowUi &f = *fol_;
    f.conf.reset();
    const atlas::navlink::NavWriteResult r = f.write_res;
    log_line("follow: %s", r.done ? "started" : r.unknown ? "no answer, unknown whether it started" : "not started");
    if (r.outcome == atlas::navlink::Outcome::FirmwareOld) t114_.session->bt().note_firmware_old();
    if (f.list.complete) {   /* the device's list of this session: the controls name the route it follows */
        f.names = f.list.items;
        f.names_read = true;
    }
    const atlas::rfollow::Started s = atlas::rfollow::started(r, f.dev_name, f.dev_points, f.start);
    /* the dialog over the route page (the canvas's D); the session stays while it is open: its Controls read the device. Never an "again". */
    const std::string id = f.id;
    open_route(id);
    f.result = true;
    std::vector<std::pair<std::string, std::function<void()>>> b;
    b.emplace_back(atlas::txt::kOk, [this] {
        if (fol_) fol_->result = false;
    });
    if (s.controls)
        b.emplace_back(atlas::txt::kBtnControls, [this, id] {
            if (fol_) fol_->result = false;
            open_nav_sheet(id);
        });
    t114_say(s.title, s.text, std::move(b));
}

/* ------------------------------------------------------------------------------------------------ the controls sheet */

bool AtlasApp::nav_sheet_open() const { return fol_ && fol_->sheet && sheet_ == fol_->sheet; }

bool AtlasApp::nav_sheet_busy() const { return nav_sheet_open() && fol_->sending; }

bool AtlasApp::follow_holds_session() const
{
    return sub_ == Sub::Route && fol_ && (nav_sheet_open() || (fol_->result && dialog_));
}

void AtlasApp::follow_sheet_closed()
{
    if (fol_) fol_->sheet = nullptr;
}

void AtlasApp::open_nav_sheet(const std::string &id)
{
    if (dialog_ || tdlg_ || sub_ != Sub::Route) return;
    close_sheet();
    FollowUi &f = state_of(fol_);
    if (!t114_.session) {   /* a new session: the device's names are read again */
        f.names.clear();
        f.names_read = f.names_tried = false;
    }
    f.id = id;
    f.said.clear();
    f.sending = f.op = f.fw_old = false;
    f.pick = -1;   /* the highlight starts on Back */
    f.sheet_nav = atlas::navlink::NavStateRead();
    f.link_sig.clear();
    rte_.page_id = id;
    t114_.origin = Origin::RoutePage;
    t114_.back = T114Back::Origin;
    t114_.goal = T114Goal::Follow;
    t114_.pending = false;
    t114_begin();
    f.phase = atlas::rfollow::Phase::Link;
    nav_sheet_build();
    log_line("follow: navigation controls opened");
    if (t114_ready() && !t114_.client->busy()) nav_sheet_read();
}

/* The sheet (artboard E), built again whenever what it shows changes: at the top the line of what the device does (and what the last control's answer said),
 * then the rows, Back the last. Over the route page, at the top of the body; the list is cut through a row when not all fit, and its bar stays at the right
 * (the cues that it scrolls). The highlight starts on Back and stays where the user moved it (an answer never moves it); no control is pressed in the
 * 400 ms after a build (a key pressed as an answer arrives). */
void AtlasApp::nav_sheet_build()
{
    using namespace atlas;
    if (!fol_) return;
    FollowUi &f = *fol_;
    if (nav_sheet_open()) {   /* the old sheet away without closing it */
        sheet_list_.reset();
        lv_obj_delete(sheet_);
        sheet_ = nullptr;
        f.sheet = nullptr;
    } else {
        close_sheet(false);
    }
    std::string link_text;
    if (f.fw_old) {
        link_text = txt::kFollowFirmwareOld;
    } else {
        const t114::LinkWords lw = t114::link_words(t114_shown());
        link_text = t114_shown() == LinkState::FirmwareOld ? std::string(txt::kFollowFirmwareOld)
                                                            : std::string(lw.label) + (lw.help[0] ? std::string(". ") + lw.help : std::string());
    }
    f.link_sig = link_text;
    std::string name;
    if (f.sheet_nav.known && f.sheet_nav.state.following_route()) {
        for (const navlink::RouteEntry &e : f.names)
            if (e.id == f.sheet_nav.state.route_id) name = e.name;
        if (name.empty() && f.names_read) name = txt::kNavOtherRoute;
    }
    const rfollow::Sheet sh = rfollow::sheet(f.phase, f.sheet_nav, name, settings_.units, link_text);
    f.rows = sh.rows;

    const int body_h = h_ - body_y_;
    sheet_ = lv_obj_create(page_->root());
    plain(sheet_);
    lv_obj_add_flag(sheet_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(sheet_, 0, body_y_);
    lv_obj_set_size(sheet_, w_, body_h);
    lv_obj_set_style_bg_color(sheet_, lv_color_hex(0x000000), 0);
    lv_obj_set_style_bg_opa(sheet_, LV_OPA_50, 0);
    lv_obj_add_event_cb(sheet_, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        if (lv_event_get_target(e) == self->sheet_) self->post([self] { self->nav_sheet_esc(); });   /* a tap outside the panel */
    }, LV_EVENT_CLICKED, this);
    f.sheet = sheet_;

    const int pw = std::min(w_ - 2 * space_s_, std::max(layout_.roller_w, std::min(w_ - 2 * space_s_, 360)));
    const int pad = space_m_;
    const int tw = pw - 2 * pad;
    const lv_font_t *cf = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
    const std::string status = sh.parts.empty() ? sh.status : fit_parts(cf, sh.parts, tw);
    const int status_h = text_h(cf, status, tw);
    const int said_h = f.said.empty() ? 0 : text_h(cf, f.said, tw) + space_s_ / 2;
    cp0_ui_list_layout_t probe{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, 0, 0, pw, 1000, &probe);
    const int n = static_cast<int>(f.rows.size());
    const int chrome = pad + status_h + said_h + space_s_ + space_s_;
    const int max_h = body_h - 2 * space_s_;
    int list_h = n * probe.row_h;
    if (chrome + list_h > max_h && probe.row_h > 0) {   /* not all fit: whole rows and half of the next one (the cue that the list scrolls) */
        const int avail = std::max(probe.row_h, max_h - chrome), half = probe.row_h / 2;
        list_h = (avail - half) / probe.row_h >= 1 ? (avail - half) / probe.row_h * probe.row_h + half : avail;
    }
    const int ph = chrome + list_h;
    lv_obj_t *panel = lv_obj_create(sheet_);
    plain(panel);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_CLICKABLE);   /* a tap on the panel's chrome does nothing, and is not "outside" */
    lv_obj_set_size(panel, pw, ph);
    lv_obj_set_pos(panel, (w_ - pw) / 2, space_s_);
    lv_obj_set_style_bg_color(panel, lv_color_hex(0x1C1C1C), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel, layout_.esc_radius, 0);
    lv_obj_set_style_border_width(panel, 2, 0);
    lv_obj_set_style_border_color(panel, lv_color_hex(pal::kBar), 0);
    lv_obj_t *st = make_label(panel, caption_px_ + 1, tone_rgb(sh.tone), true);
    lv_obj_set_width(st, tw);
    lv_obj_set_pos(st, pad, pad);
    lv_label_set_text(st, status.c_str());
    if (!f.said.empty()) {
        lv_obj_t *sd = make_label(panel, caption_px_ + 1, tone_rgb(f.said_tone), true);
        lv_obj_set_width(sd, tw);
        lv_obj_set_pos(sd, pad, pad + status_h + space_s_ / 2);
        lv_label_set_text(sd, f.said.c_str());
    }
    cp0_ui_list_layout_t ll{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, 0, pad + status_h + said_h + space_s_, pw, std::max(1, list_h), &ll);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int index, std::intptr_t) {
        if (!fol_ || index < 0 || index >= static_cast<int>(fol_->rows.size())) return;
        if (!fol_->rows[static_cast<std::size_t>(index)].back && mono_ms() - fol_->built_ms < 400) return;   /* the sheet just changed under the key */
        post([this, index] {
            if (!fol_ || !nav_sheet_open() || index < 0 || index >= static_cast<int>(fol_->rows.size())) return;
            const atlas::rfollow::SheetRow r = fol_->rows[static_cast<std::size_t>(index)];
            if (r.back) nav_sheet_esc();
            else if (r.on) nav_press(r.op);
        });
    };
    ev.selected = [this](int index) {   /* the user moved the highlight (keys, a tap): it stays there when the sheet is built again */
        if (fol_ && index >= 0 && index < static_cast<int>(fol_->rows.size())) fol_->pick = rfollow::row_slot(fol_->rows[static_cast<std::size_t>(index)]);
    };
    ev.back = [this] { post([this] { nav_sheet_esc(); }); };
    sheet_list_ = std::make_unique<cp0::ui::CompactList>(panel, ll, std::move(ev));
    std::vector<ListRow> rows;
    for (int i = 0; i < n; ++i) rows.push_back(ListRow::item(f.rows[static_cast<std::size_t>(i)].label, "", ValueTone::Normal, i + 1, RowAffordance::Action));
    sheet_list_->reset_rows(rows, rfollow::sheet_focus(sh, f.pick));
    {   /* a row the device would refuse now is dimmed (no press) */
        lv_obj_t *lo = sheet_list_->focus_object();
        const int first = std::max(0, static_cast<int>(lv_obj_get_child_count(lo)) - sheet_list_->count());
        for (int i = 0; i < sheet_list_->count(); ++i)
            lv_obj_set_style_opa(lv_obj_get_child(lo, first + i), f.rows[static_cast<std::size_t>(i)].on ? LV_OPA_COVER : LV_OPA_50, 0);
        lv_obj_add_event_cb(lo, rest_scrollbar_cb, LV_EVENT_DRAW_POST, nullptr);
    }
    f.built_ms = mono_ms();
    set_title();
    focus(sheet_list_->focus_object());
}

void AtlasApp::nav_sheet_read()
{
    if (!fol_ || !nav_sheet_open() || fol_->op || fol_->sending) return;
    FollowUi &f = *fol_;
    if (!t114_ready()) {
        f.phase = atlas::rfollow::Phase::Link;
        nav_sheet_build();
        return;
    }
    if (t114_.client->busy()) return;   /* a HELLO is on its way: the tick comes back */
    f.phase = atlas::rfollow::Phase::Reading;
    nav_sheet_build();
    follow_nav_state(true);
}

void AtlasApp::nav_sheet_state_done()
{
    using atlas::navlink::Outcome;
    if (!t114_.session || !t114_.client || !nav_sheet_open()) return;
    FollowUi &f = *fol_;
    const atlas::navlink::NavStateResult &r = f.state_res;
    f.sheet_nav = atlas::navlink::NavStateRead();
    if (r.outcome == Outcome::Ok) {
        f.sheet_nav.known = true;
        f.sheet_nav.state = r.state;
        f.phase = atlas::rfollow::Phase::Ready;
    } else if (r.outcome == Outcome::LinkLost) {
        f.phase = atlas::rfollow::Phase::Link;
    } else if (r.outcome == Outcome::FirmwareOld || r.outcome == Outcome::Unsupported) {
        f.fw_old = true;
        f.phase = atlas::rfollow::Phase::Link;
    } else {
        f.phase = atlas::rfollow::Phase::Unknown;   /* not read: Stop is still offered */
    }
    log_line("follow: navigation state %s", f.sheet_nav.known ? (f.sheet_nav.state.active() ? "navigating" : "idle") : "not read");
    /* the name of the route it follows: the device's list, read once in a session (read only) */
    if (f.phase == atlas::rfollow::Phase::Ready && f.sheet_nav.state.following_route() && !f.names_read && !f.names_tried && !t114_.client->busy()) {
        f.names_tried = true;
        f.phase = atlas::rfollow::Phase::Reading;
        nav_sheet_build();
        follow_read_routes(true);
        return;
    }
    nav_sheet_build();
}

void AtlasApp::nav_sheet_names_done()
{
    if (!t114_.session || !t114_.client || !nav_sheet_open()) return;
    FollowUi &f = *fol_;
    const atlas::navlink::RouteListResult &r = f.list_res;
    if (r.complete()) {
        f.names = r.items;
        f.names_read = true;
    }
    f.phase = r.outcome == atlas::navlink::Outcome::LinkLost ? atlas::rfollow::Phase::Link : atlas::rfollow::Phase::Ready;
    nav_sheet_build();
}

void AtlasApp::nav_press(atlas::navlink::NavOp op)
{
    if (!fol_ || !nav_sheet_open() || fol_->sending || fol_->op) return;
    if (!t114_ready() || t114_.client->busy()) return;
    FollowUi &f = *fol_;
    /* the only way to a control: the state the sheet shows and the row the user pressed */
    const std::optional<atlas::navlink::ConfirmedControl> ctl = atlas::navlink::press_control(op, f.sheet_nav);
    if (!ctl) return;
    f.sending = true;
    f.said.clear();
    f.phase = atlas::rfollow::Phase::Sending;
    nav_sheet_build();
    log_line("follow: control %d", static_cast<int>(op));
    const bool started = t114_.client->control(*ctl, [this](const atlas::navlink::NavWriteResult &res) {
        auto copy = std::make_shared<atlas::navlink::NavWriteResult>(res);
        post([this, copy] {
            if (!fol_) return;
            fol_->write_res = *copy;
            nav_press_done();
        });
    });
    if (!started) {   /* nothing went out */
        f.sending = false;
        f.phase = atlas::rfollow::Phase::Ready;
        nav_sheet_build();
    }
}

void AtlasApp::nav_press_done()
{
    if (!fol_) return;
    FollowUi &f = *fol_;
    f.sending = false;
    if (!t114_.session || !t114_.client || !nav_sheet_open()) return;
    const atlas::navlink::NavWriteResult &r = f.write_res;
    const atlas::rfollow::Said said = atlas::rfollow::control_said(r);
    f.said = said.text;
    f.said_tone = said.tone;
    log_line("follow: control %s", r.done ? "done" : r.unknown ? "no answer, unknown whether it was done" : "not done");
    if (r.outcome == atlas::navlink::Outcome::FirmwareOld) f.fw_old = true;
    /* what it does now: a control names no route, so the state is read again after every answer (also after a refusal: it changed on the device) */
    if (t114_ready() && !t114_.client->busy() && !f.fw_old) {
        f.phase = atlas::rfollow::Phase::Reading;
        nav_sheet_build();
        follow_nav_state(true);
        return;
    }
    f.phase = atlas::rfollow::Phase::Link;
    nav_sheet_build();
}

void AtlasApp::nav_sheet_esc()
{
    if (!nav_sheet_open() || fol_->sending) return;   /* a control waits for its answer: the sheet stays until it comes */
    close_sheet();
    set_title();
}

/* The session's timer: the sheet follows the link while it waits for it, and reads the state once the link and HELLO are there. */
void AtlasApp::follow_tick()
{
    if (!nav_sheet_open() || dialog_) return;
    FollowUi &f = *fol_;
    if (f.op || f.sending) return;
    if (f.phase == atlas::rfollow::Phase::Link && !f.fw_old) {
        if (t114_ready() && !t114_.client->busy()) {
            nav_sheet_read();
            return;
        }
        const atlas::t114::LinkWords lw = atlas::t114::link_words(t114_shown());
        const std::string sig = t114_shown() == atlas::LinkState::FirmwareOld ? std::string(atlas::txt::kFollowFirmwareOld)
                                                                                : std::string(lw.label) + (lw.help[0] ? std::string(". ") + lw.help : std::string());
        if (sig != f.link_sig) nav_sheet_build();
        return;
    }
    if (f.phase != atlas::rfollow::Phase::Link && !t114_ready()) {   /* the link went while the sheet was idle */
        f.phase = atlas::rfollow::Phase::Link;
        nav_sheet_build();
    }
}

/* ------------------------------------------------------------------------------------------------ keys */

bool AtlasApp::follow_key(const key_item &item)
{
    if (sub_ != Sub::FollowPreview && sub_ != Sub::FollowWhich && sub_ != Sub::FollowRun) return false;
    const bool ctrl = (item.mods & KBD_MOD_CTRL) != 0, shift = (item.mods & KBD_MOD_SHIFT) != 0, alt = (item.mods & (KBD_MOD_ALT | KBD_MOD_LOGO)) != 0;
    if (alt || ctrl) return false;
    const unsigned k = item.key_code;
    if (sub_ == Sub::FollowRun) {   /* no button: Esc cancels only before the request went out */
        if (k == KEY_ESC) {
            post([this] { follow_cancel(); });
            return true;
        }
        return false;
    }
    lv_group_t *g = cdk::input_group();
    lv_obj_t *cur = g ? lv_group_get_focused(g) : nullptr;
    std::vector<lv_obj_t *> stops;
    std::vector<bool> off;
    if (sub_ == Sub::FollowWhich && list_) {
        stops.push_back(list_->focus_object());
        off.push_back(false);
    }
    const int nseg = sub_ == Sub::FollowPreview && fol_ ? static_cast<int>(fol_->seg.size()) : 0;
    for (int i = 0; i < nseg; ++i) {
        stops.push_back(fol_->seg[static_cast<std::size_t>(i)]);
        off.push_back(false);
    }
    for (lv_obj_t *b : t114_.buttons) {
        stops.push_back(b);
        off.push_back(lv_obj_has_state(b, LV_STATE_DISABLED));
    }
    int at = -1;
    for (std::size_t i = 0; i < stops.size(); ++i)
        if (stops[i] == cur) at = static_cast<int>(i);
    auto go = [this](lv_obj_t *o) {
        focus(o);
        if (physical_keyboard() && lv_obj_check_type(o, &lv_button_class)) lv_obj_add_state(o, LV_STATE_FOCUS_KEY);
        if (fol_ && std::find(fol_->seg.begin(), fol_->seg.end(), o) != fol_->seg.end()) lv_obj_scroll_to_view_recursive(o, LV_ANIM_OFF);   /* a segment scrolled out */
    };
    if (k == KEY_TAB) {
        const int to = atlas::t114::ring_step(at, static_cast<int>(stops.size()), !shift, off);
        if (to >= 0 && stops[static_cast<std::size_t>(to)] != cur) go(stops[static_cast<std::size_t>(to)]);
        return true;
    }
    if (at < 0) return false;
    if (sub_ == Sub::FollowWhich && list_ && cur == list_->focus_object()) return false;   /* the list's own keys */
    if (k == KEY_ESC) {
        post([this] { back(); });
        return true;
    }
    const int seg = sub_ == Sub::FollowWhich ? -1 : at < nseg ? at : -1;
    if (seg >= 0) {
        if (k == KEY_LEFT || k == KEY_RIGHT) {   /* the other segment of the pair: chosen as the focus moves */
            const int to = k == KEY_RIGHT ? (seg | 1) : (seg & ~1);
            post([this, to] { follow_choose(to / 2, to % 2); });
            return true;
        }
        if (k == KEY_UP || k == KEY_DOWN) {   /* the other pair (its chosen segment), or the buttons below */
            if (k == KEY_UP && seg >= 2) go(fol_->seg[fol_->options.reverse ? 1 : 0]);
            else if (k == KEY_DOWN && seg < 2) go(fol_->seg[fol_->options.start == atlas::navlink::NavStart::FirstPoint ? 3 : 2]);
            else if (k == KEY_DOWN && !t114_.buttons.empty()) go(t114_.buttons[0]);
            return true;
        }
        return false;
    }
    const int on_btn = at - static_cast<int>(stops.size() - t114_.buttons.size());
    if (on_btn < 0) return false;
    if (k == KEY_LEFT || k == KEY_RIGHT) {
        std::vector<bool> boff;
        for (lv_obj_t *b : t114_.buttons) boff.push_back(lv_obj_has_state(b, LV_STATE_DISABLED));
        const int to = atlas::t114::ring_step(on_btn, static_cast<int>(t114_.buttons.size()), k == KEY_RIGHT, boff);
        if (to >= 0 && to != on_btn) go(t114_.buttons[static_cast<std::size_t>(to)]);
        return true;
    }
    if (k == KEY_UP || k == KEY_DOWN) {
        if (sub_ == Sub::FollowWhich) {
            if (k == KEY_UP && list_) focus(list_->focus_object());
        } else if (k == KEY_UP && nseg == 4 && lv_obj_get_scroll_bottom(page_box_) <= 0) {   /* the choices above, once the page is at its end */
            go(fol_->seg[fol_->options.start == atlas::navlink::NavStart::FirstPoint ? 3 : 2]);
        } else if (page_box_) {   /* a long notice: the arrows scroll it */
            lv_obj_scroll_by_bounded(page_box_, 0, k == KEY_UP ? row_ : -row_, LV_ANIM_OFF);
        }
        return true;
    }
    return false;
}

} // namespace atlasui
