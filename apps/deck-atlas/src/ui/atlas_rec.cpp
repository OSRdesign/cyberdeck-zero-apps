/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: recording on the screen (0.6.0, phase B). The recorder (core/tracks_recorder.hpp) is a state machine with no clock and no thread; this file
 * feeds it a sample of the position source on every tick of the app's 100 ms timer, shows what it says (the REC chip on the map, the Recording page, the Tracks list's
 * first row) and asks the questions of the canvas: the start question and its refusals, Stop (Keep recording / Save / Discard), Leave Atlas, "Recording was paused"
 * after the app was in the back, a save that fails, a receiver that was unplugged, a track that is full, and the recordings a power loss left behind. Atlas records
 * only while it is in front: when the launcher hides it the recorder is told (leave_front), when it comes back the owner is asked.
 * Never log a name, a path or a position: only counts and states.
 */
#include "atlas_app.hpp"
#include "atlas_tracks_demo.hpp"
#include "atlas_util.hpp"

#include "app.hpp"
#include "format.hpp"
#include "places_text.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cmath>
#include <ctime>

namespace atlasui {

namespace {

using cp0::ui::ButtonRole;
using cp0::ui::ListRow;
using cp0::ui::ValueTone;

constexpr std::uint32_t kRecRed = 0xE8302A;
constexpr std::uint32_t kRecAmber = 0xF0A030;

lv_color_t rgb(std::uint32_t c) { return lv_color_hex(c); }

int text_px(const lv_font_t *f, const std::string &s)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, s.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

std::uint32_t tone_rgb(atlas::RecTone t)
{
    switch (t) {
    case atlas::RecTone::Ok: return pal::kOk;
    case atlas::RecTone::Warn: return pal::kWarn;
    case atlas::RecTone::Bad: return 0xE8604A;
    case atlas::RecTone::Muted: return pal::kMuted;
    default: return pal::kText;
    }
}

} // namespace

/* ------------------------------------------------------------------------------------------------ clocks and samples */

std::int64_t AtlasApp::rec_now() const { return mono_ms() + trk_.skew_ms; }

std::int64_t AtlasApp::wall_utc() const { return static_cast<std::int64_t>(std::time(nullptr)); }

atlas::RecSample AtlasApp::rec_sample() const
{
#ifdef CDK_APP_DIR
    if (demo_ && trk_.demo) {   /* the scenes' scripted walk (harness builds only) */
        atlas::RecSample s;
        if (demo_tracks_sample(*trk_.demo, rec_now(), s)) return s;
    }
#endif
    return atlas::sample_from_status(settings_.gps ? gps_status_ : atlas::GpsStatus(), rec_now(), wall_utc());
}

/* ------------------------------------------------------------------------------------------------ the tick */

void AtlasApp::rec_tick(std::int64_t now)
{
    (void)now;
    if (!trk_.rec) return;
    const bool front = !cdk::hidden();
    if (!front && trk_.was_front) rec_leave_front();
    if (front && !trk_.was_front) rec_back_in_front();
    trk_.was_front = front;
    if (!front) return;
    if (trk_.rec->active()) {
        trk_.rec->feed(rec_sample());
        rec_events();
        const int pts = trk_.rec->track().point_count();
        if (pts != trk_.drawn_points) {   /* a new point: the red line grows */
            trk_.drawn_points = pts;
            if (gps_layer_) lv_obj_invalidate(gps_layer_);
        }
    }
    rec_chip_update();
    if (sub_ == Sub::Recording) update_rec_page(false);
    if (sub_ == Sub::Tracks && trk_.rec->active() && list_ && !sheet_ && !dialog_ && !tdlg_ && mono_ms() - list_refreshed_ >= 1000) {
        const int sel = list_->selected();
        refill_tracks_list(false);
        if (sel >= 0) list_->select(sel, false);
    }
    if (!trk_.recover.empty() && !trk_.recover_busy) ask_recoveries();
}

void AtlasApp::rec_events()
{
    if (!trk_.rec) return;
    for (const atlas::RecEvent &e : trk_.rec->take_events()) trk_.events.push_back(e);
    if (trk_.events.empty() || dialog_ || tdlg_) return;
    while (!trk_.events.empty()) {
        const atlas::RecEvent e = trk_.events.front();
        trk_.events.erase(trk_.events.begin());
        switch (e.kind) {
        case atlas::RecEventKind::Started: log_line("recording: started"); break;
        case atlas::RecEventKind::WaitingForFix: {
            log_line("recording: waiting for a fix");
            bool usb_gone = settings_.gps && gps_status_.source == atlas::SourceKind::Usb &&
                            (gps_status_.kind == atlas::GpsStatus::Kind::NoDevice || gps_status_.kind == atlas::GpsStatus::Kind::NoReceiver);
#ifdef CDK_APP_DIR
            if (demo_ && trk_.demo && trk_.demo->token("lost")) usb_gone = true;   /* the scenes' unplugged receiver */
#endif
            if (!trk_.lost_shown && usb_gone) {
                trk_.lost_shown = true;
                choice_dialog(atlas::txt::kLostTitle, {atlas::txt::kLostText}, {{atlas::txt::kLostStop, ButtonRole::Normal}, {atlas::txt::kLostWait, ButtonRole::Primary}},
                              {[this] { rec_do_stop(atlas::StopAction::Save); }, nullptr}, 1, 1, {"Save", ""});
                return;
            }
            break;
        }
        case atlas::RecEventKind::FixBack:
            log_line("recording: the fix is back");
            trk_.lost_shown = false;
            break;
        case atlas::RecEventKind::Paused:
        case atlas::RecEventKind::Resumed: break;
        case atlas::RecEventKind::AwayPaused: break;
        case atlas::RecEventKind::SaveFailed: {
            log_line("recording: a save failed (%s)", e.error == atlas::SaveError::DiskFull ? "disk full" : e.error == atlas::SaveError::NoStick ? "no stick" : "cannot write");
            if (trk_.write_shown) break;
            trk_.write_shown = true;
            const atlas::Words w = atlas::write_failed_words(e.error);
            choice_dialog(w.title, {w.text}, {{atlas::txt::kWriteStop, ButtonRole::Normal}, {atlas::txt::kWriteKeep, ButtonRole::Primary}},
                          {[this] { rec_ask_stop(); }, [this] { notice(atlas::txt::kNoticeKeepTried); }}, 1, 1, {"Stop", "Retry"});
            return;
        }
        case atlas::RecEventKind::SaveRecovered:
            log_line("recording: saving works again");
            trk_.write_shown = false;
            notice(atlas::txt::kNoticeSaveOk);
            break;
        case atlas::RecEventKind::PointsFull:
            log_line("recording: the track is full (%s)", e.saved ? "saved" : "not saved yet");
            if (e.saved) tracks_changed();
            message(atlas::txt::kPtsFullTitle, e.saved ? atlas::txt::kPtsFullText : atlas::txt::kPtsFullFailText);
            return;
        case atlas::RecEventKind::Stopped:
            log_line("recording: stopped (%s)", e.saved ? "saved" : "not saved");
            if (sub_ == Sub::Recording) {
                open_tracks(true);
            } else if (sub_ == Sub::Tracks) {   /* the toolbar changes: Record is back */
                clear_page_objects();
                build_tracks_list();
            }
            break;
        }
    }
}

/* ------------------------------------------------------------------------------------------------ start */

void AtlasApp::rec_begin()
{
    if (dialog_ || tdlg_ || sheet_ || trk_.busy) return;
    if (!tracks_ok() || !trk_.rec) {
        notice(atlas::txt::kTrkLoading);
        return;
    }
    if (trk_.rec->active()) {
        open_recording();
        return;
    }
    const atlas::RecSample s = rec_sample();
    const atlas::StartRefusal r = atlas::trk_check_start(s, trk_.store->full(), trk_.store->dir().empty());
    if (r != atlas::StartRefusal::None) {
        const atlas::Words w = atlas::start_refusal_words(r);
        message(w.title, w.text);
        return;
    }
    std::string source;
    if (gps_status_.source == atlas::SourceKind::Ble) {
        source = "Bluetooth GPS";
        if (!gps_status_.ble.name.empty()) source += " (" + gps_status_.ble.name + ")";
    } else {
        source = "USB receiver";
        std::string dev = gps_status_.link.device;
        std::string port = gps_status_.link.port;
        if (port.rfind("/dev/", 0) == 0) port = port.substr(5);
        if (!dev.empty() && !port.empty()) source += " (" + dev + ", " + port + ")";
        else if (!dev.empty() || !port.empty()) source += " (" + dev + port + ")";
    }
    const std::string name = s.has_utc ? atlas::auto_track_name(s.utc) : std::string("Track");
    const int kind = gps_status_.kind == atlas::GpsStatus::Kind::Fix3D ? 3 : 2;
    const double acc = gps_status_.fix.hdop > 0 ? atlas::accuracy_from_hdop(gps_status_.fix.hdop) : 0;
    const bool compact = h_ < 400;
    choice_dialog(atlas::txt::kStartTitle, atlas::start_question_lines(name, source, kind, acc, compact),
                  {{atlas::txt::kCancel, ButtonRole::Cancel}, {atlas::txt::kStartButton, ButtonRole::Primary}}, {nullptr, [this] { rec_start_now(); }}, 1, 0);
}

void AtlasApp::rec_start_now()
{
    if (!trk_.rec || trk_.rec->active()) return;
    const atlas::StartRefusal r = trk_.rec->start(rec_sample());
    if (r != atlas::StartRefusal::None) {
        const atlas::Words w = atlas::start_refusal_words(r);
        message(w.title, w.text);
        return;
    }
    log_line("recording: started (%d tracks)", trk_.store->size());
    trk_.write_shown = false;
    trk_.lost_shown = false;
    rec_chip_update();
    rec_events();
    if (sub_ == Sub::Tracks) {
        clear_page_objects();
        build_tracks_list();
    }
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

/* ------------------------------------------------------------------------------------------------ pause, stop, leave */

void AtlasApp::rec_pause_or_resume()
{
    if (!trk_.rec || !trk_.rec->active()) return;
    if (trk_.rec->state() == atlas::RecState::Paused) trk_.rec->resume(rec_now());
    else trk_.rec->pause(rec_now());
    rec_events();
    rec_chip_update();
    if (sub_ == Sub::Recording) {
        clear_page_objects();
        build_rec_page();
    }
}

void AtlasApp::rec_ask_stop()
{
    if (!trk_.rec || !trk_.rec->active() || dialog_ || tdlg_) return;
    const atlas::TrackStats st = trk_.rec->stats();
    const std::int64_t secs = trk_.rec->elapsed_ms(rec_now()) / 1000;
    choice_dialog(atlas::txt::kStopTitle, atlas::stop_lines(trk_.rec->track().name, st, secs, settings_.units, h_ < 400),
                  {{atlas::txt::kStopKeep, ButtonRole::Cancel}, {atlas::txt::kStopSave, ButtonRole::Primary}, {atlas::txt::kStopDiscard, ButtonRole::Destructive}},
                  {nullptr, [this] { rec_do_stop(atlas::StopAction::Save); }, [this] { rec_ask_discard(); }}, 1, 0, {"Keep", "", ""});
}

void AtlasApp::rec_ask_discard()
{
    if (!trk_.rec || !trk_.rec->active()) return;
    const atlas::TrackStats st = trk_.rec->stats();
    const std::int64_t secs = trk_.rec->elapsed_ms(rec_now()) / 1000;
    choice_dialog(atlas::txt::kDiscardTitle, atlas::discard_lines(trk_.rec->track().name, st, secs, settings_.units, h_ < 400),
                  {{atlas::txt::kCancel, ButtonRole::Primary}, {atlas::txt::kDiscardButton, ButtonRole::Destructive}},
                  {nullptr, [this] { rec_do_stop(atlas::StopAction::Discard); }}, 0, 0);
}

void AtlasApp::rec_do_stop(atlas::StopAction action)
{
    if (!trk_.rec || !trk_.rec->active()) return;
    const atlas::StopResult r = trk_.rec->stop(action, rec_now());
    trk_.events.clear();
    (void)trk_.rec->take_events();
    trk_.write_shown = false;
    trk_.lost_shown = false;
    if (!r.ok) {
        /* nothing changed: the recording goes on, its points are in memory */
        const atlas::Words w = atlas::write_failed_words(r.error);
        message(atlas::txt::kStopSaveFailTitle, atlas::txt::kStopSaveFailText);
        (void)w;
        return;
    }
    log_line("recording: ended (%s, %d points)", action == atlas::StopAction::Save ? "saved" : "discarded", r.track.point_count());
    if (action == atlas::StopAction::Save && r.id.empty()) {
        message("Nothing recorded", "The track had no point, so no file was made.");
    } else {
        notice(action == atlas::StopAction::Save ? atlas::txt::kNoticeTrkSaved : atlas::txt::kNoticeTrkDiscarded);
    }
    if (action == atlas::StopAction::Save && !r.id.empty()) {
        trk_.list_sel_id = r.id;
        const atlas::TrackInfo *i = trk_.store->find(r.id);
        if (i) {   /* the track just saved is the newest: it is shown (a choice made before for another track stays) */
            atlas::set_track_shown(settings_, r.id, true);
            save_settings();
        }
    }
    tracks_changed();
    rec_chip_update();
    if (sub_ == Sub::Recording || sub_ == Sub::Tracks) {
        if (sub_ == Sub::Recording) open_tracks(true);
        else {
            clear_page_objects();
            build_tracks_list();
        }
    }
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
    if (trk_.quit_saving) cdk::request_quit(0);
}

void AtlasApp::rec_ask_leave()
{
    if (!trk_.rec || !trk_.rec->active()) {
        cdk::request_quit(0);
        return;
    }
    const atlas::TrackStats st = trk_.rec->stats();
    const std::int64_t secs = trk_.rec->elapsed_ms(rec_now()) / 1000;
    choice_dialog(atlas::txt::kLeaveTitle, atlas::leave_lines(trk_.rec->track().name, st, secs, settings_.units, h_ < 400),
                  {{atlas::txt::kLeaveStay, ButtonRole::Primary}, {atlas::txt::kLeaveSave, ButtonRole::Normal}}, {nullptr, [this] {
                       trk_.quit_saving = true;
                       rec_do_stop(atlas::StopAction::Save);   /* ends the app when the track was saved */
                       trk_.quit_saving = false;
                   }}, 0, 0, {"", "Leave"});
}

void AtlasApp::rec_leave_front()
{
    if (!trk_.rec || !trk_.rec->active()) return;
    const bool was_running = trk_.rec->state() == atlas::RecState::Recording || trk_.rec->state() == atlas::RecState::WaitingForFix;
    trk_.rec->leave_front(rec_now());
    if (!was_running) return;
    trk_.away_pending = true;
    trk_.away_mono = rec_now();
    trk_.away_utc = wall_utc();
    log_line("recording: Atlas left the front, paused");
}

void AtlasApp::rec_back_in_front()
{
    if (!trk_.rec || !trk_.away_pending) return;
    trk_.away_pending = false;
    if (!trk_.rec->active() || trk_.rec->state() != atlas::RecState::Paused || trk_.rec->pause_reason() != atlas::PauseReason::Away) return;
    rec_ask_away();
}

void AtlasApp::rec_ask_away()
{
    if (!trk_.rec || !trk_.rec->active()) return;
    if (dialog_ || tdlg_) close_dialog();
    close_sheet();
    const std::int64_t away_ms = std::max<std::int64_t>(0, rec_now() - trk_.away_mono);
    const std::int64_t to_utc = trk_.away_utc + away_ms / 1000;
    choice_dialog(atlas::txt::kAwayTitle, atlas::away_lines(trk_.away_utc, to_utc, away_ms, h_ < 400),
                  {{atlas::txt::kAwayStop, ButtonRole::Normal}, {atlas::txt::kAwayResume, ButtonRole::Primary}},
                  {[this] { rec_do_stop(atlas::StopAction::Save); }, [this] {
                       if (trk_.rec && trk_.rec->active()) trk_.rec->resume(rec_now());
                       rec_chip_update();
                       if (sub_ == Sub::Recording) {
                           clear_page_objects();
                           build_rec_page();
                       }
                   }}, 1, -1, {"Save", ""});
}

/* ------------------------------------------------------------------------------------------------ the recordings a power loss left behind */

void AtlasApp::ask_recoveries()
{
    if (trk_.recover.empty() || trk_.recover_busy || dialog_ || tdlg_ || sheet_ || sub_ != Sub::None || tab_ != Tab::Map || !trk_.store || mono_ms() - nav_ms_ < 400) return;
    const atlas::RecoverInfo r = trk_.recover.front();
    trk_.recover_busy = true;
    auto next = [this] {
        trk_.recover_busy = false;
        if (!trk_.recover.empty()) trk_.recover.erase(trk_.recover.begin());
    };
    choice_dialog(atlas::txt::kRecoverTitle, atlas::recover_lines(r, settings_.units),
                  {{atlas::txt::kRecoverDiscard, ButtonRole::Normal}, {atlas::txt::kRecoverKeep, ButtonRole::Primary}},
                  {[this, r, next] {
                       /* Discard is a delete: it asks once more, with the focus on Cancel (the one backup is kept) */
                       choice_dialog(atlas::txt::kRecoverDiscardAsk, atlas::recover_discard_lines(r, settings_.units),
                                     {{atlas::txt::kCancel, ButtonRole::Primary}, {atlas::txt::kDiscardButton, ButtonRole::Destructive}},
                                     {[this] { trk_.recover_busy = false; }, [this, r, next] {
                                          (void)trk_.store->discard_recovered(r.id);
                                          log_line("recovered track discarded");
                                          next();
                                      }}, 0, 0);
                   },
                   [this, r, next] {
                       const atlas::TrackResult tr = trk_.store->keep_recovered(r.id);
                       if (tr == atlas::TrackResult::Full) {
                           message(atlas::txt::kRefFullTitle, atlas::txt::kRecoverFull);
                           trk_.recover.clear();
                           trk_.recover_busy = false;
                           return;
                       }
                       log_line("recovered track kept (%s)", tr == atlas::TrackResult::Ok ? "ok" : "not saved");
                       tracks_changed();
                       notice(atlas::txt::kNoticeTrkSaved);
                       next();
                   }},
                  1, -1);
}

/* ------------------------------------------------------------------------------------------------ the REC chip on the map */

void AtlasApp::build_rec_chip()
{
    trk_.chip = lv_obj_create(map_box_);
    plain(trk_.chip);
    lv_obj_add_flag(trk_.chip, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(trk_.chip, target_, target_);
    lv_obj_add_event_cb(trk_.chip, rec_chip_draw_cb, LV_EVENT_DRAW_MAIN, this);
    lv_obj_add_event_cb(trk_.chip, rec_chip_draw_cb, LV_EVENT_PRESSED, this);
    lv_obj_add_event_cb(trk_.chip, rec_chip_draw_cb, LV_EVENT_RELEASED, this);
    lv_obj_add_event_cb(trk_.chip, rec_chip_draw_cb, LV_EVENT_PRESS_LOST, this);
    lv_obj_add_event_cb(trk_.chip, rec_chip_click_cb, LV_EVENT_CLICKED, this);
    lv_obj_add_flag(trk_.chip, LV_OBJ_FLAG_HIDDEN);
}

void AtlasApp::rec_chip_click_cb(lv_event_t *e)
{
    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
    self->post([self] {
        if (self->sub_ == Sub::None && !self->dialog_ && !self->sheet_ && !self->tdlg_) self->open_recording();
    });
}

void AtlasApp::rec_chip_draw_cb(lv_event_t *e)
{
    auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
    if (lv_event_get_code(e) == LV_EVENT_DRAW_MAIN) {
        lv_area_t a;
        lv_obj_get_coords(self->trk_.chip, &a);
        self->draw_rec_chip(lv_event_get_layer(e), a);
    } else {
        lv_obj_invalidate(self->trk_.chip);
    }
}

/* The chip's plate sits under the Menu button and the GPS chip, at the left; the object is the touch square (TARGET) with the plate inside it. */
void AtlasApp::layout_rec_chip()
{
    if (!trk_.chip) return;
    const atlas::MapMetrics mm = atlas::map_metrics(overlay_input());
    const lv_font_t *f = fonts_ ? fonts_->label(caption_px_ + 2) : cp0_ui_font_px(caption_px_ + 2);
    lv_point_t tp{0, 0};
    lv_text_get_size(&tp, trk_.chip_text.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int h = std::max(mm.row_h, std::min(target_ * 3 / 4, 36)), pad = std::max(6, h / 4);
    const int dot = std::max(8, h / 3);
    trk_.chip_h = h;
    trk_.chip_w = pad + dot + pad / 2 + tp.x + pad;
    const int vx = mm.margin, row_top = mm.margin + mm.row_h + mm.margin / 2;
    const int menu_h = menu_plate_ > 0 ? menu_plate_ : mm.plate;
    const int vy = row_top + std::max(menu_h, chip_h_ > 0 ? chip_h_ : h) + mm.margin / 2;
    const int tw = std::max(trk_.chip_w, target_), th = std::max(trk_.chip_h, target_);
    const int ox = std::max(0, vx + trk_.chip_w / 2 - tw / 2), oy = std::max(0, vy + trk_.chip_h / 2 - th / 2);
    trk_.chip_dx = vx - ox;
    trk_.chip_dy = vy - oy;
    lv_obj_set_size(trk_.chip, tw, th);
    lv_obj_set_pos(trk_.chip, ox, oy);
    lv_obj_invalidate(trk_.chip);
}

void AtlasApp::rec_chip_update()
{
    if (!trk_.chip) return;
    const bool on = trk_.rec && trk_.rec->active();
    if (!on) {
        if (!lv_obj_has_flag(trk_.chip, LV_OBJ_FLAG_HIDDEN)) lv_obj_add_flag(trk_.chip, LV_OBJ_FLAG_HIDDEN);
        trk_.chip_text.clear();
        trk_.chip_state = -1;
        return;
    }
    const atlas::RecState st = trk_.rec->state();
    const std::string text = atlas::rec_chip_text(st, trk_.rec->elapsed_ms(rec_now()), narrow_);
    const int state = static_cast<int>(st);
    const bool hidden = lv_obj_has_flag(trk_.chip, LV_OBJ_FLAG_HIDDEN);
    if (text == trk_.chip_text && state == trk_.chip_state && !hidden) return;
    const bool size_changed = text.size() != trk_.chip_text.size() || hidden;
    trk_.chip_text = text;
    trk_.chip_state = state;
    if (hidden) lv_obj_remove_flag(trk_.chip, LV_OBJ_FLAG_HIDDEN);
    if (size_changed) layout_rec_chip();
    else lv_obj_invalidate(trk_.chip);
}

void AtlasApp::draw_rec_chip(lv_layer_t *layer, const lv_area_t &o)
{
    if (trk_.chip_w <= 0 || !trk_.rec || !trk_.rec->active()) return;
    const lv_area_t a = {o.x1 + trk_.chip_dx, o.y1 + trk_.chip_dy, o.x1 + trk_.chip_dx + trk_.chip_w - 1, o.y1 + trk_.chip_dy + trk_.chip_h - 1};
    const bool amber = trk_.rec->state() != atlas::RecState::Recording;
    const bool paused = trk_.rec->state() == atlas::RecState::Paused;
    const bool pressed = lv_obj_has_state(trk_.chip, LV_STATE_PRESSED);
    const std::uint32_t ring = amber ? kRecAmber : kRecRed;
    const int radius = a.y2 - a.y1 + 1;   /* a pill */
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = rgb(pressed ? pal::kBar : 0x191919);
    d.bg_opa = LV_OPA_COVER;
    d.border_color = rgb(ring);
    d.border_opa = LV_OPA_COVER;
    d.border_width = 2;
    d.radius = radius;
    lv_draw_rect(layer, &d, &a);
    const int h = trk_.chip_h, pad = std::max(6, h / 4), dot = std::max(8, h / 3);
    const int cy = (a.y1 + a.y2) / 2;
    if (paused) {   /* two bars */
        const int bw = std::max(3, dot / 3);
        for (int i = 0; i < 2; ++i) {
            lv_draw_rect_dsc_t b;
            lv_draw_rect_dsc_init(&b);
            b.bg_color = rgb(kRecAmber);
            b.bg_opa = LV_OPA_COVER;
            const int x = a.x1 + pad + i * (bw * 2);
            const lv_area_t ba = {x, cy - dot / 2, x + bw - 1, cy + dot / 2};
            lv_draw_rect(layer, &b, &ba);
        }
    } else {
        lv_draw_rect_dsc_t b;
        lv_draw_rect_dsc_init(&b);
        b.bg_color = rgb(ring);
        b.bg_opa = LV_OPA_COVER;
        b.radius = LV_RADIUS_CIRCLE;
        const lv_area_t da = {a.x1 + pad, cy - dot / 2, a.x1 + pad + dot - 1, cy - dot / 2 + dot - 1};
        lv_draw_rect(layer, &b, &da);
    }
    const lv_font_t *f = fonts_ ? fonts_->label(caption_px_ + 2) : cp0_ui_font_px(caption_px_ + 2);
    lv_draw_label_dsc_t ld;
    lv_draw_label_dsc_init(&ld);
    ld.text = trk_.chip_text.c_str();
    ld.text_local = 1;
    ld.font = f;
    ld.color = rgb(pal::kText);
    const int lh = lv_font_get_line_height(f);
    const int tx = a.x1 + pad + dot + pad / 2;
    const lv_area_t la = {tx, cy - lh / 2, a.x2 - pad / 2, cy - lh / 2 + lh - 1};
    lv_draw_label(layer, &ld, &la);
}

/* ------------------------------------------------------------------------------------------------ the Recording page */

void AtlasApp::open_recording()
{
    if (!trk_.rec || !trk_.rec->active()) return;
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::Recording;
    show_tabs(false);
    set_title();
    nav_ms_ = mono_ms();
    build_rec_page();
}

void AtlasApp::build_rec_page()
{
    using namespace atlas;
    if (!trk_.rec) return;
    const int x = layout_.roller_x, w = layout_.roller_w, inset = space_s_;
    const bool compact_h = h_ < 400;
    const RecState st = trk_.rec->state();
    const bool paused = st == RecState::Paused;
    trk_.rp_value.clear();
    trk_.rp_unit.clear();
    trk_.rp_detail.clear();

    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, h_ - body_y_ - target_ - 2 * space_s_);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_ / 2 + 1, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, inset, 0);
    lv_obj_add_flag(page_box_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(page_box_, LV_DIR_VER);
    const int tw = w - 2 * inset;

    /* the status line: the state (a red dot while it records), and when it was saved */
    lv_obj_t *line = lv_obj_create(page_box_);
    plain(line);
    lv_obj_set_size(line, tw, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(line, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(line, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(line, space_s_, 0);
    trk_.rp_dot = lv_obj_create(line);
    plain(trk_.rp_dot);
    const int d = std::max(8, caption_px_ * 2 / 3);
    lv_obj_set_size(trk_.rp_dot, d, d);
    lv_obj_set_style_radius(trk_.rp_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(trk_.rp_dot, lv_color_hex(0xE8302A), 0);
    lv_obj_set_style_bg_opa(trk_.rp_dot, LV_OPA_COVER, 0);
    trk_.rp_status = make_label(line, body_px_, 0xE8604A, false);
    lv_label_set_long_mode(trk_.rp_status, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(trk_.rp_status, LV_SIZE_CONTENT);
    trk_.rp_saved = make_label(line, caption_px_ + 1, pal::kMuted, false);
    lv_label_set_long_mode(trk_.rp_saved, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_flex_grow(trk_.rp_saved, 1);
    lv_obj_set_style_text_align(trk_.rp_saved, LV_TEXT_ALIGN_RIGHT, 0);

    /* the tiles */
    const int cols = narrow_ || w < 400 ? 2 : 3;
    const int gap = space_s_;
    const int cell = (tw - (cols - 1) * gap) / cols;
    trk_.rp_grid = lv_obj_create(page_box_);
    plain(trk_.rp_grid);
    lv_obj_set_size(trk_.rp_grid, tw, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(trk_.rp_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(trk_.rp_grid, gap, 0);
    lv_obj_set_style_pad_column(trk_.rp_grid, gap, 0);
    const lv_font_t *big = fonts_ ? fonts_->label(body_px_ + 6) : cp0_ui_font_px(body_px_ + 4);
    for (int i = 0; i < 6; ++i) {
        lv_obj_t *t = lv_obj_create(trk_.rp_grid);
        plain(t);
        lv_obj_set_size(t, cell, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(t, lv_color_hex(pal::kPanel), 0);
        lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(t, cp0_ui_metrics_get()->tok[CP0_TOK_RADIUS_S], 0);
        lv_obj_set_style_pad_all(t, space_s_ - 2, 0);
        lv_obj_set_style_pad_row(t, 0, 0);
        lv_obj_set_flex_flow(t, LV_FLEX_FLOW_COLUMN);
        lv_obj_t *name = make_label(t, caption_px_ - 1 > 9 ? caption_px_ - 1 : caption_px_, pal::kMuted, false);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(name, cell - 2 * (space_s_ - 2));
        lv_obj_set_style_text_letter_space(name, 1, 0);
        lv_obj_t *vrow = lv_obj_create(t);
        plain(vrow);
        lv_obj_set_size(vrow, cell - 2 * (space_s_ - 2), LV_SIZE_CONTENT);
        lv_obj_set_flex_flow(vrow, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(vrow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
        lv_obj_set_style_pad_column(vrow, 4, 0);
        lv_obj_t *val = lv_label_create(vrow);
        lv_obj_set_style_text_font(val, big, 0);
        lv_obj_set_style_text_color(val, lv_color_hex(pal::kText), 0);
        lv_label_set_long_mode(val, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(val, LV_SIZE_CONTENT);
        lv_obj_remove_flag(val, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_t *unit = make_label(vrow, caption_px_, pal::kMuted, false);
        lv_label_set_long_mode(unit, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(unit, LV_SIZE_CONTENT);
        lv_obj_t *det = make_label(t, caption_px_ - 1 > 9 ? caption_px_ - 1 : caption_px_, pal::kMuted, false);
        lv_label_set_long_mode(det, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_width(det, cell - 2 * (space_s_ - 2));
        if (compact_h) lv_obj_add_flag(det, LV_OBJ_FLAG_HIDDEN);
        trk_.rp_value.push_back(val);
        trk_.rp_unit.push_back(unit);
        trk_.rp_detail.push_back(det);
        lv_label_set_text(name, "");
    }
    trk_.rp_note = make_label(page_box_, caption_px_, pal::kMuted, true);
    lv_obj_set_width(trk_.rp_note, tw);
    trk_.rp_keys = make_label(page_box_, caption_px_, pal::kMuted, false);
    lv_label_set_long_mode(trk_.rp_keys, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(trk_.rp_keys, tw);
    {   /* the keys: the longest line that fits whole */
        const lv_font_t *kf = fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_);
        const bool kb = physical_keyboard();
        std::string k;
        const std::vector<std::string> variants = kb ? std::vector<std::string>{std::string(txt::kRecKeys) + "   " + txt::kRecEsc, std::string(txt::kRecKeys) + "   " + txt::kRecEscShort,
                                                                                  txt::kRecKeys, txt::kRecEscShort}
                                                     : std::vector<std::string>{txt::kRecEsc, txt::kRecEscShort};
        for (const std::string &v : variants)
            if (text_px(kf, v) <= tw) {
                k = v;
                break;
            }
        lv_label_set_text(trk_.rp_keys, k.c_str());
        if (k.empty()) lv_obj_add_flag(trk_.rp_keys, LV_OBJ_FLAG_HIDDEN);
    }
    // the tile names (fixed words, upper case)
    {
        static const char *const kNames[6] = {"DISTANCE", "TIME", "SPEED", "POINTS", "CLIMB", "ALTITUDE"};
        for (int i = 0; i < 6; ++i) {
            lv_obj_t *t = lv_obj_get_parent(lv_obj_get_parent(trk_.rp_value[static_cast<std::size_t>(i)]));
            lv_label_set_text(lv_obj_get_child(t, 0), kNames[i]);
        }
    }
    trk_.rp_sig.clear();
    trk_.rec_state_shown = static_cast<int>(st);
    update_rec_page(true);

    /* the button bar */
    t114_bar({paused ? txt::kRecResume : txt::kRecPause, txt::kRecStop, txt::kRecMap}, {1, 1, 1}, 0, {false, false, false},
             {[this] { rec_pause_or_resume(); }, [this] { rec_ask_stop(); }, [this] { set_tab(Tab::Map); }});
    if (!t114_.buttons.empty()) t114_focus_button(t114_.buttons[0]);
    (void)line;
}

void AtlasApp::update_rec_page(bool force)
{
    using namespace atlas;
    if (sub_ != Sub::Recording || !trk_.rec || !trk_.rp_status) return;
    if (!trk_.rec->active()) return;
    const std::int64_t now = rec_now();
    const RecState st = trk_.rec->state();
    const atlas::TrackStats stats = trk_.rec->stats();
    const std::int64_t el = trk_.rec->elapsed_ms(now);
    double speed = settings_.gps && gps_status_.has_fix() && !gps_status_.stale ? gps_status_.fix.speed_mps : -1;
    bool has_fix = settings_.gps && gps_status_.has_fix() && !gps_status_.stale && st == RecState::Recording;
    bool alt_has = has_fix && gps_status_.fix.has_alt;
    double alt_m = gps_status_.fix.alt_m;
#ifdef CDK_APP_DIR
    if (demo_ && trk_.demo && trk_.demo->script_feed) {   /* the scripted walk's own speed and altitude */
        has_fix = st == RecState::Recording && !trk_.demo->nofix;
        speed = 1.333;
        alt_has = has_fix;
        alt_m = 148;
    }
#endif
    const RecStatus rs = rec_status(st, trk_.rec->pause_reason(), trk_.rec->since_fix_ms(now), trk_.rec->since_save_ms(now), trk_.rec->save_error());
    const std::vector<RecTile> tiles = rec_tiles(stats, el, speed, has_fix, alt_has, alt_m, settings_.units, st == RecState::Paused);
    std::string sig = rs.left + "|" + rs.right + "|" + rec_note(st) + "|";
    for (const RecTile &t : tiles) sig += t.value + t.unit + t.detail + "|";
    if (!force && sig == trk_.rp_sig) return;
    if (static_cast<int>(st) != trk_.rec_state_shown) {   /* Pause becomes Resume: the bar is built again */
        trk_.rec_state_shown = static_cast<int>(st);
        if (!force && trk_.rp_sig.size() > 0) {
            trk_.rp_sig.clear();
            post([this] {
                if (sub_ == Sub::Recording && !dialog_) {
                    clear_page_objects();
                    build_rec_page();
                }
            });
            return;
        }
    }
    trk_.rp_sig = sig;
    lv_label_set_text(trk_.rp_status, rs.left.c_str());
    lv_obj_set_style_text_color(trk_.rp_status, lv_color_hex(tone_rgb(rs.left_tone)), 0);
    if (rs.dot) lv_obj_remove_flag(trk_.rp_dot, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(trk_.rp_dot, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(trk_.rp_saved, rs.right.c_str());
    lv_obj_set_style_text_color(trk_.rp_saved, lv_color_hex(tone_rgb(rs.right_tone)), 0);
    for (std::size_t i = 0; i < tiles.size() && i < trk_.rp_value.size(); ++i) {
        lv_label_set_text(trk_.rp_value[i], tiles[i].value.c_str());
        lv_label_set_text(trk_.rp_unit[i], tiles[i].unit.c_str());
        std::string detail = tiles[i].detail;
        if (detail == txt::kTileTimeNote) {   /* the longest words that fit the tile whole */
            const lv_font_t *df = lv_obj_get_style_text_font(trk_.rp_detail[i], LV_PART_MAIN);
            const int avail = lv_obj_get_width(trk_.rp_detail[i]);
            for (const char *v : {txt::kTileTimeNote, txt::kTileTimeNote2, txt::kTileTimeNote3}) {
                detail = v;
                if (text_px(df, detail) <= avail) break;
            }
            if (text_px(df, detail) > avail) detail.clear();
        }
        lv_label_set_text(trk_.rp_detail[i], detail.c_str());
    }
    lv_label_set_text(trk_.rp_note, rec_note(st));
    lv_obj_set_style_text_color(trk_.rp_note, lv_color_hex(st == RecState::WaitingForFix ? pal::kWarn : 0xC8CCCD), 0);
}

} // namespace atlasui
