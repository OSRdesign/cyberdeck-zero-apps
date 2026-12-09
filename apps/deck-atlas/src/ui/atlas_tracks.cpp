/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks (0.6.0, phase B): the Tracks folder's start (the read on the worker, the recordings a power loss left behind), the list page, a row's options,
 * show and hide on the map, the keys, and the dialog with a ring of buttons that the Stop, Leave, Return and trouble dialogs use. The numbers and the words are
 * core/tracks_page.* (unit tested); the Recording page and the recorder's tick are atlas_rec.cpp, the track page atlas_track_page.cpp, the lines on the map
 * atlas_tracks_map.cpp, import and export atlas_tracks_io.cpp. Never log a name, a path or a position: only counts.
 */
#include "atlas_app.hpp"
#include "atlas_tracks_demo.hpp"
#include "atlas_util.hpp"

#include "app.hpp"
#include "format.hpp"
#include "keyboard_input.h"
#include "places_text.hpp"

#include "cp0_map_widget.h"
#include "cp0_ui_metrics_lvgl.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <thread>

namespace atlasui {

namespace {

using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

constexpr std::intptr_t kInfoRow = -3;
enum : std::intptr_t { kShTog = 1, kShRename, kShExportOne, kShHideAll, kShImport, kShExportAll, kShDelete, kShOpenRec, kShZoom };

ValueTone tone_of(atlas::RecTone t)
{
    switch (t) {
    case atlas::RecTone::Ok: return ValueTone::Ok;
    case atlas::RecTone::Warn: return ValueTone::Warn;
    case atlas::RecTone::Bad: return ValueTone::Bad;
    case atlas::RecTone::Muted: return ValueTone::Muted;
    default: return ValueTone::Normal;
    }
}

std::int64_t text_w(const lv_font_t *f, const std::string &s)
{
    lv_point_t p{0, 0};
    lv_text_get_size(&p, s.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the store */

void AtlasApp::tracks_start()
{
    std::string dir;
    if (demo_) {
        const char *state = std::getenv("APPLAUNCH_STATE_DIR");
        dir = std::string(state && *state ? state : "/tmp") + "/deck-atlas-demo/tracks";
    } else {
        dir = atlas::tracks_dir();
    }
    trk_.dir = dir;
    trk_.io = std::make_unique<atlas::PosixTrackIo>();
#ifdef CDK_APP_DIR
    if (demo_) {   /* the scenes: a disk that fails when asked to, made-up tracks, a recording that ran for a while (harness builds only) */
        trk_.io = demo_tracks_io(std::move(trk_.io));
        double lat = demo_lat_, lon = demo_lon_;
        if (lat == 0 && lon == 0 && settings_.view.set) {
            lat = settings_.view.lat;
            lon = settings_.view.lon;
        }
        if (const char *d = std::getenv("DECKATLAS_TRACKS_DELAY_MS"); d && *d) trk_.load_delay_ms = std::atol(d);
        trk_.demo = demo_tracks_start(dir, *trk_.io, lat, lon);
    }
#endif
    trk_.store = std::make_unique<atlas::TracksStore>(dir, *trk_.io);
    if (!worker_) return;
    auto st = std::make_shared<atlas::TracksStore>(dir, *trk_.io);
    const std::int64_t delay = trk_.load_delay_ms;
    worker_->submit([this, st, delay]() -> Worker::Done {
        if (delay > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        auto rep = std::make_shared<atlas::LoadReport>(st->load());
        auto rec = std::make_shared<std::vector<atlas::RecoverInfo>>(st->recoverable());
        return [this, st, rep, rec] {
            *trk_.store = std::move(*st);
            tracks_loaded(*rep, std::move(*rec));
        };
    });
}

void AtlasApp::tracks_loaded(atlas::LoadReport report, std::vector<atlas::RecoverInfo> recover)
{
    trk_.ready = true;
    trk_.report = report;
    trk_.rec = std::make_unique<atlas::Recorder>(*trk_.store);
    log_line("tracks: %d read (%d damaged, %d not read, %d recoverable)", trk_.store->size(), static_cast<int>(report.damaged.size()), report.unreadable,
             static_cast<int>(recover.size()));
    for (const std::string &id : report.damaged) notice(atlas::damaged_track_notice(id), true);   /* a name: not logged */
    trk_.recover = std::move(recover);
    std::vector<std::string> ids;
    for (const atlas::TrackInfo &i : trk_.store->list()) ids.push_back(i.id);
    if (atlas::prune_track_choices(settings_, ids)) save_settings();
    sync_shown_tracks();
    if (sub_ == Sub::Tracks) refill_tracks_list(true);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
#ifdef CDK_APP_DIR
    if (demo_ && trk_.demo) demo_tracks_ready(*trk_.demo, *trk_.rec, mono_ms(), trk_.skew_ms);
#endif
}

void AtlasApp::tracks_changed()
{
    std::vector<std::string> ids;
    for (const atlas::TrackInfo &i : trk_.store->list()) ids.push_back(i.id);
    if (atlas::prune_track_choices(settings_, ids)) save_settings();
    sync_shown_tracks();
    if (sub_ == Sub::Tracks) refill_tracks_list(false);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

bool AtlasApp::track_is_shown(const std::string &id) const
{
    const std::string newest = trk_.store && !trk_.store->list().empty() ? trk_.store->list().front().id : std::string();
    return atlas::track_shown(settings_, id, newest);
}

void AtlasApp::set_track_shown(const std::string &id, bool shown)
{
    atlas::set_track_shown(settings_, id, shown);
    save_settings();
    sync_shown_tracks();
    if (sub_ == Sub::Tracks) refill_tracks_list(false);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

void AtlasApp::toggle_track_shown(const std::string &id)
{
    if (!trk_.store || !trk_.store->find(id)) return;
    set_track_shown(id, !track_is_shown(id));
}

void AtlasApp::hide_all_tracks()
{
    if (!trk_.store) return;
    for (const atlas::TrackInfo &i : trk_.store->list()) atlas::set_track_shown(settings_, i.id, false);
    save_settings();
    sync_shown_tracks();
    if (sub_ == Sub::Tracks) refill_tracks_list(false);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
    notice(atlas::txt::kNoticeAllHidden);
}

/* ------------------------------------------------------------------------------------------------ the list page */

void AtlasApp::open_tracks(bool keep_state)
{
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::Tracks;
    show_tabs(false);
    set_title();
    if (!keep_state) trk_.list_sel_id.clear();
    nav_ms_ = mono_ms();
    build_tracks_list();
}

void AtlasApp::build_tracks_list()
{
    using namespace atlas;
    const int x = layout_.roller_x, w = layout_.roller_w;
    const bool rec = trk_.rec && trk_.rec->active();
    const bool full = tracks_ok() && trk_.store->full();

    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, space_s_ / 2 + 1, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_ / 2, 0);

    /* the toolbar: Record (a red dot), or while recording Record dimmed and Open recording */
    trk_.bar = lv_obj_create(page_box_);
    plain(trk_.bar);
    lv_obj_set_size(trk_.bar, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(trk_.bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(trk_.bar, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(trk_.bar, space_m_, 0);
    trk_.record = make_button(trk_.bar, txt::kButtonRecord, [](lv_event_t *e) {
        auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
        if (mono_ms() - self->nav_ms_ < 400) return;   /* the release of the key that opened the page */
        self->post([self] { self->rec_begin(); });
    });
    {
        lv_obj_t *b = trk_.record;
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_column(b, space_s_, 0);
        const int d = std::max(8, caption_px_ * 2 / 3);
        lv_obj_t *dot = lv_obj_create(b);
        plain(dot);
        lv_obj_set_size(dot, d, d);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(0xE8302A), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_move_to_index(dot, 0);
        const bool off = rec || full || !trk_.ready;
        if (off) {
            lv_obj_add_state(b, LV_STATE_DISABLED);
            lv_obj_set_style_opa(b, LV_OPA_50, 0);
        }
    }
    if (rec) {
        trk_.open_rec = make_button(trk_.bar, txt::kButtonOpenRec, [](lv_event_t *e) {
            auto *self = static_cast<AtlasApp *>(lv_event_get_user_data(e));
            if (mono_ms() - self->nav_ms_ < 400) return;
            self->post([self] { self->open_recording(); });
        });
        lv_obj_set_style_bg_color(trk_.open_rec, lv_color_hex(0x2C3B50), 0);
    } else {
        trk_.open_rec = nullptr;
    }

    trk_.count = make_label(page_box_, caption_px_ + 1, pal::kMuted, false);
    lv_label_set_long_mode(trk_.count, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(trk_.count, w);
    trk_.hint = make_label(page_box_, caption_px_, pal::kMuted, false);
    lv_label_set_long_mode(trk_.hint, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_width(trk_.hint, w);
    trk_.note = make_label(page_box_, caption_px_, pal::kWarn, true);
    lv_obj_set_width(trk_.note, w);
    lv_label_set_text(trk_.note, full ? txt::kTrkFullNote : "");
    if (!full) lv_obj_add_flag(trk_.note, LV_OBJ_FLAG_HIDDEN);

    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);

    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { tracks_activate(id); }); };
    ev.selected = [this](int index) { tracks_selected(index); };
    ev.back = [this] { post([this] { back(); }); };
    const int dh = lv_font_get_line_height(fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1)) + space_s_;
    make_list_below(std::move(ev), dh);
    /* the detail line of the highlighted row, under the list */
    trk_.detail = make_label(page_->root(), caption_px_ + 1, pal::kMuted, false);
    lv_label_set_long_mode(trk_.detail, LV_LABEL_LONG_MODE_CLIP);
    {
        const cp0_ui_list_layout_t &dl = list_->layout();
        lv_obj_set_width(trk_.detail, w - 2 * dl.inset);
        lv_obj_set_pos(trk_.detail, x + dl.inset, dl.y + dl.h + space_s_ / 2);
    }
    focus(list_->focus_object());
    refill_tracks_list(true);
}

std::vector<cp0::ui::ListRow> AtlasApp::tracks_rows()
{
    using namespace atlas;
    std::vector<ListRow> rows;
    trk_.row_ids.clear();
    trk_.row_detail.clear();
    trk_.row_detail_short.clear();
    trk_.rec_row = false;
    if (!trk_.ready) {
        rows.push_back(ListRow::item(txt::kTrkLoading, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
        trk_.row_ids.push_back("");
        trk_.row_detail.push_back("");
        trk_.row_detail_short.push_back("");
        return rows;
    }
    const Units u = settings_.units;
    const std::int64_t now = rec_now();
    if (trk_.rec && trk_.rec->active()) {
        const ListText t = recording_list_text(trk_.rec->track().name, trk_.rec->state(), trk_.rec->stats(), trk_.rec->elapsed_ms(now), u);
        const RecTone tn = trk_.rec->state() == RecState::Recording ? RecTone::Bad : RecTone::Warn;
        rows.push_back(ListRow::item(t.label, t.value, tone_of(tn), static_cast<std::intptr_t>(rows.size()) + 1, RowAffordance::Open));
        trk_.row_ids.push_back("");
        trk_.row_detail.push_back(t.detail_full);
        trk_.row_detail_short.push_back(t.detail_short);
        trk_.rec_row = true;
    }
    for (const TrackInfo &i : trk_.store->list()) {
        const ListText t = track_list_text(i, track_is_shown(i.id), u);
        rows.push_back(ListRow::item(t.label, t.value, ValueTone::Muted, static_cast<std::intptr_t>(rows.size()) + 1, RowAffordance::Open));
        trk_.row_ids.push_back(i.id);
        trk_.row_detail.push_back(t.detail_full);
        trk_.row_detail_short.push_back(t.detail_short);
    }
    return rows;
}

void AtlasApp::refill_tracks_list(bool reset)
{
    using namespace atlas;
    if (sub_ != Sub::Tracks || !list_) return;
    const bool empty = trk_.ready && trk_.store->size() == 0 && !(trk_.rec && trk_.rec->active());
    int shown = trk_.rec && trk_.rec->active() ? 1 : 0;
    if (trk_.ready)
        for (const TrackInfo &i : trk_.store->list())
            if (track_is_shown(i.id)) ++shown;
    if (trk_.count) {
        std::string text;
        if (!trk_.ready) {
            text = txt::kTrkLoading;
            const int n = trk_.progress.load();
            if (n > 0) text += "   " + count_label(static_cast<std::uint64_t>(n));
        } else if (empty) {
            text = "0 of " + std::to_string(kTracksMax) + " tracks";
        } else {
            const int n = trk_.store->size() + (trk_.rec && trk_.rec->active() ? 1 : 0);
            const lv_font_t *cf = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
            for (const std::string &v : trk_count_variants(n, shown)) {
                text = v;
                if (text_w(cf, v) <= layout_.roller_w) break;
            }
        }
        lv_label_set_text(trk_.count, text.c_str());
        const bool full = trk_.ready && trk_.store->full();
        lv_obj_set_style_text_color(trk_.count, lv_color_hex(full ? pal::kWarn : pal::kMuted), 0);
    }
    if (trk_.hint) {   /* the longest hint that fits whole; with no track Space has nothing to do */
        const lv_font_t *hf = fonts_ ? fonts_->label(caption_px_) : cp0_ui_font_px(caption_px_);
        const bool kb = physical_keyboard();
        std::vector<std::string> variants = trk_hint_variants(kb);
        if (empty) variants = {kb ? txt::kHintKeysOpt : txt::kHintTouchShort};
        std::string pick;
        for (const std::string &v : variants)
            if (text_w(hf, v) <= layout_.roller_w) {
                pick = v;
                break;
            }
        lv_label_set_text(trk_.hint, pick.c_str());
        if (pick.empty()) lv_obj_add_flag(trk_.hint, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_remove_flag(trk_.hint, LV_OBJ_FLAG_HIDDEN);
    }
    std::vector<ListRow> rows;
    if (empty) {
        rows.push_back(ListRow::item(txt::kTrkEmptyTitle, "", ValueTone::Muted, kInfoRow, RowAffordance::Info));
        trk_.row_ids = {""};
        trk_.row_detail = {""};
        trk_.row_detail_short = {""};
    } else {
        rows = tracks_rows();
    }
    drop_cut_values(list_->layout(), rows);
    int sel = 0;
    if (!trk_.list_sel_id.empty())
        for (std::size_t i = 0; i < trk_.row_ids.size(); ++i)
            if (trk_.row_ids[i] == trk_.list_sel_id) sel = static_cast<int>(i);
    if (reset) list_->reset_rows(rows, empty ? 0 : sel);
    else list_->set_rows(rows);
    tracks_bind_taps();
    if (empty) {
        if (!empty_note_) {
            empty_note_ = make_label(page_->root(), caption_px_, pal::kMuted, true);
            lv_obj_set_width(empty_note_, layout_.roller_w - 2 * list_->layout().inset);
        }
        lv_label_set_text(empty_note_, txt::kTrkEmptyText);
        lv_obj_set_pos(empty_note_, layout_.roller_x + list_->layout().inset, list_top_ + list_->layout().row_h + space_s_);
        lv_obj_remove_flag(empty_note_, LV_OBJ_FLAG_HIDDEN);
    } else if (empty_note_) {
        lv_obj_add_flag(empty_note_, LV_OBJ_FLAG_HIDDEN);
    }
    tracks_detail();
    list_refreshed_ = mono_ms();
}

/* The detail line: the highlighted row's date, distance, time and climb, in the longest form that fits whole (the list's value is dropped on a narrow screen). */
void AtlasApp::tracks_detail()
{
    if (!trk_.detail || !list_) return;
    const int sel = list_->selected();
    std::string text;
    if (sel >= 0 && sel < static_cast<int>(trk_.row_detail.size()) && sel < list_->count() && list_->row(sel).id > 0) {
        const lv_font_t *f = fonts_ ? fonts_->label(caption_px_ + 1) : cp0_ui_font_px(caption_px_ + 1);
        const int avail = lv_obj_get_width(trk_.detail);
        text = trk_.row_detail[static_cast<std::size_t>(sel)];
        if (text_w(f, text) > avail) text = trk_.row_detail_short[static_cast<std::size_t>(sel)];
    }
    lv_label_set_text(trk_.detail, text.c_str());
}

void AtlasApp::tracks_selected(int index)
{
    /* a tap on a row's mark (the first tap on a row selects it, and the mark is a target of its own) shows or hides the track */
    const std::int64_t now = mono_ms();
    if (index >= 0 && trk_.press_row == index && now - trk_.press_ms < 900 && trk_.press_x < std::max(target_, list_ ? list_->layout().inset + caption_px_ * 3 : target_) &&
        index < static_cast<int>(trk_.row_ids.size()) && !trk_.row_ids[static_cast<std::size_t>(index)].empty()) {
        const std::string id = trk_.row_ids[static_cast<std::size_t>(index)];
        trk_.press_row = -1;
        post([this, id] {
            if (sub_ == Sub::Tracks && !dialog_ && !sheet_) toggle_track_shown(id);
        });
    }
    tracks_detail();
    if (index >= 0 && index < static_cast<int>(trk_.row_ids.size())) trk_.list_sel_id = trk_.row_ids[static_cast<std::size_t>(index)];
}

/* The press of a finger on a row is noted (where along the row it was): the list's own select or activate that follows is the tap. */
void AtlasApp::tracks_bind_taps()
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
            self->trk_.press_row = static_cast<int>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(row)));
            self->trk_.press_x = p.x - a.x1;
            self->trk_.press_w = a.x2 - a.x1 + 1;
            self->trk_.press_ms = mono_ms();
        }, LV_EVENT_PRESSED, this);
    }
}

void AtlasApp::tracks_activate(std::intptr_t id)
{
    if (dialog_ || tdlg_ || sheet_) return;
    if (id <= 0 || id > static_cast<std::intptr_t>(trk_.row_ids.size())) return;
    const int index = static_cast<int>(id) - 1;
    const std::string tid = trk_.row_ids[static_cast<std::size_t>(index)];
    if (tid.empty()) {   /* the recording's row */
        open_recording();
        return;
    }
    const std::int64_t now = mono_ms();
    if (trk_.press_row == index && now - trk_.press_ms < 900 && trk_.press_x < std::max(target_, list_ ? list_->layout().inset + caption_px_ * 3 : target_)) {
        trk_.press_row = -1;
        toggle_track_shown(tid);   /* the second tap on the mark of the highlighted row */
        return;
    }
    open_track(tid);
}

/* ------------------------------------------------------------------------------------------------ a row's options */

void AtlasApp::open_tracks_sheet(const std::string &id)
{
    if (dialog_ || tdlg_ || sheet_ || !trk_.ready) return;
    const atlas::TrackInfo *t = id.empty() ? nullptr : trk_.store->find(id);
    const bool kb = physical_keyboard();
    auto key = [kb](const char *k) { return kb ? std::string(k) : std::string(); };
    std::vector<ListRow> rows;
    if (t) {
        rows.push_back(ListRow::item(track_is_shown(id) ? atlas::txt::kActHideMap : atlas::txt::kActShowMap, key("Space"), ValueTone::Muted, kShTog, RowAffordance::Action));
        rows.push_back(ListRow::item(atlas::txt::kActRename, key("Ctrl+R"), ValueTone::Muted, kShRename, RowAffordance::Open));
        rows.push_back(ListRow::item(atlas::txt::kActExportTrack, "", ValueTone::Muted, kShExportOne, RowAffordance::Open));
    } else if (!id.empty() && trk_.rec && trk_.rec->active()) {
        rows.push_back(ListRow::item(atlas::txt::kActOpenRec, "", ValueTone::Muted, kShOpenRec, RowAffordance::Open));
    }
    if (trk_.store->size() > 0) rows.push_back(ListRow::item(atlas::txt::kActHideAll, key("H"), ValueTone::Muted, kShHideAll, RowAffordance::Action));
    rows.push_back(ListRow::item(atlas::txt::kActImportGpx, "", ValueTone::Muted, kShImport, RowAffordance::Open));
    if (trk_.store->size() > 0) rows.push_back(ListRow::item(atlas::txt::kActExportTracks, "", ValueTone::Muted, kShExportAll, RowAffordance::Open));
    if (t) rows.push_back(ListRow::item(atlas::txt::kActDelete, atlas::txt::kActAsks, ValueTone::Bad, kShDelete, RowAffordance::Action));
    trk_.last_sheet_id = id;
    open_sheet(t ? t->name : std::string(atlas::txt::kTitleTracks), std::move(rows), [this, id](std::intptr_t row) {
        switch (row) {
        case kShTog: toggle_track_shown(id); break;
        case kShRename: ask_track_rename(id); break;
        case kShExportOne: open_export_tracks(Origin::Tracks, id, false); break;
        case kShHideAll: hide_all_tracks(); break;
        case kShImport: open_import(Origin::Tracks); break;
        case kShExportAll: open_export_tracks(Origin::Tracks, "", true); break;
        case kShDelete: confirm_track_delete(id); break;
        case kShOpenRec: open_recording(); break;
        default: break;
        }
    });
}

/* ------------------------------------------------------------------------------------------------ the dialog with a ring */

/* A dialog of two or three buttons whose focus ring the keys move (Tab, Right and Down forward; Left, Up and Shift+Tab back) and Enter presses. The toolkit's Enter and
 * Esc still work: Primary is Enter, Cancel is Esc; whichever button runs first closes the dialog, the other press is ignored. esc_index < 0: Esc does nothing (a question
 * that must be answered). */
void AtlasApp::choice_dialog(const std::string &title, const std::vector<std::string> &lines, const std::vector<std::pair<std::string, cp0::ui::ButtonRole>> &buttons,
                             std::vector<std::function<void()>> acts, int focus_index, int esc_index, std::vector<std::string> shorts)
{
    close_dialog();
    auto done = std::make_shared<bool>(false);
    auto acts_sp = std::make_shared<std::vector<std::function<void()>>>(std::move(acts));
    auto press = [this, done, acts_sp](int i) {
        post([this, done, acts_sp, i] {
            if (*done) return;
            *done = true;
            close_dialog();
            if (i >= 0 && i < static_cast<int>(acts_sp->size()) && (*acts_sp)[static_cast<std::size_t>(i)]) (*acts_sp)[static_cast<std::size_t>(i)]();
        });
    };
    cp0::ui::DialogSpec spec;
    spec.title = title;
    spec.page = page_.get();
    trk_.ring_primary = -1;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        if (buttons[i].second == cp0::ui::ButtonRole::Primary) trk_.ring_primary = static_cast<int>(i);
        const int k = static_cast<int>(i);
        spec.buttons.push_back({buttons[i].first, buttons[i].second, [press, k] { press(k); }});
    }
    dialog_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    for (const std::string &l : lines)
        if (!l.empty()) dialog_->add_text(l);
    dialog_->relayout();
    if (!shorts.empty()) {   /* a button whose words do not fit its width takes the shorter words (the toolkit would cut them) */
        const cp0_ui_dialog_t &g = dialog_->geometry();
        const lv_font_t *bf = fonts_ ? fonts_->label(g.button_px) : cp0_ui_font_px(g.button_px);
        std::size_t k = 0;
        std::vector<lv_obj_t *> stack = {dialog_->root()};
        while (!stack.empty() && k < buttons.size()) {
            lv_obj_t *o = stack.back();
            stack.pop_back();
            for (uint32_t i = 0; i < lv_obj_get_child_count(o) && k < buttons.size(); ++i) {
                lv_obj_t *c = lv_obj_get_child(o, static_cast<int32_t>(i));
                if (lv_obj_check_type(c, &lv_button_class)) {
                    if (k < shorts.size() && !shorts[k].empty() && text_w(bf, buttons[k].first) > g.button_w - 2 * space_s_ && lv_obj_get_child_count(c) > 0)
                        lv_label_set_text(lv_obj_get_child(c, 0), shorts[k].c_str());
                    ++k;
                } else {
                    stack.push_back(c);
                }
            }
        }
    }
    dialog_esc_ = esc_index >= 0 ? std::function<void()>([press, esc_index] { press(esc_index); }) : std::function<void()>([] {});
    trk_.ring_n = static_cast<int>(buttons.size());
    trk_.ring = std::clamp(focus_index, 0, std::max(0, trk_.ring_n - 1));
    trk_.ring_done = done;
    trk_.ring_press = press;
    choice_ring(trk_.ring);
    focus(dialog_->focus_object());
}

void AtlasApp::choice_ring(int to)
{
    if (!dialog_) return;
    trk_.ring = to;
    int n = 0;
    std::vector<lv_obj_t *> stack = {dialog_->root()};
    while (!stack.empty()) {
        lv_obj_t *o = stack.back();
        stack.pop_back();
        for (uint32_t i = 0; i < lv_obj_get_child_count(o); ++i) {
            lv_obj_t *c = lv_obj_get_child(o, static_cast<int32_t>(i));
            if (lv_obj_check_type(c, &lv_button_class)) {
                lv_obj_set_style_outline_width(c, n == to ? pal::kRingPx : 0, 0);
                lv_obj_set_style_outline_pad(c, -pal::kRingPx, 0);
                lv_obj_set_style_outline_color(c, lv_color_hex(pal::kFocus), 0);
                lv_obj_set_style_outline_opa(c, LV_OPA_COVER, 0);
                ++n;
            } else {
                stack.push_back(c);
            }
        }
    }
}

/* ------------------------------------------------------------------------------------------------ keys */

/* The keys of the Tracks pages and of the dialogs with a ring. True when the key was used. */
bool AtlasApp::tracks_key(const key_item &item)
{
    const bool ctrl = (item.mods & KBD_MOD_CTRL) != 0, shift = (item.mods & KBD_MOD_SHIFT) != 0, alt = (item.mods & (KBD_MOD_ALT | KBD_MOD_LOGO)) != 0;
    const char ch = item.utf8[0] && !item.utf8[1] ? item.utf8[0] : 0;
    trk_.press_row = -1;   /* a key is not a tap on a mark */
    /* a dialog with a ring */
    if (dialog_ && trk_.ring_n > 0) {
        const atlas::DlgKey k = atlas::delete_dialog_key_of(item.key_code, shift, ctrl, alt);
        if (k == atlas::DlgKey::Forward || k == atlas::DlgKey::Back) {
            choice_ring(atlas::dialog_ring_step(trk_.ring, trk_.ring_n, k));
            return true;
        }
        if (k == atlas::DlgKey::Enter && trk_.ring != trk_.ring_primary && trk_.ring_press) {
            trk_.ring_press(trk_.ring);   /* the toolkit's own Enter that follows presses the primary button: it finds the dialog answered */
            return false;
        }
        return false;
    }
    if (dialog_ || tdlg_ || sheet_ || alt) return false;
    if (sub_ == Sub::Tracks && !search_field_) {
        const int sel = list_ ? list_->selected() : -1;
        std::string id;
        if (sel >= 0 && sel < static_cast<int>(trk_.row_ids.size())) id = trk_.row_ids[static_cast<std::size_t>(sel)];
        if (id.empty() && sel >= 0 && list_ && list_->row(sel).id > 0) id = "*";   /* the recording's row */
        if (ctrl && item.key_code == KEY_O) {
            post([this, id] { open_tracks_sheet(id); });
            return true;
        }
        if (ctrl && item.key_code == KEY_N) {   /* the list's Record button, by key (Add is Ctrl+N in the Places list) */
            post([this] { rec_begin(); });
            return true;
        }
        if (ctrl && item.key_code == KEY_R) {
            if (!id.empty() && id != "*") post([this, id] { ask_track_rename(id); });
            return true;
        }
        if (!ctrl && (item.key_code == KEY_SPACE || ch == ' ')) {
            if (!id.empty() && id != "*") post([this, id] { if (sub_ == Sub::Tracks && !dialog_ && !sheet_) toggle_track_shown(id); });
            return true;
        }
        if (!ctrl && (item.key_code == KEY_H || ch == 'h' || ch == 'H')) {
            post([this] { if (sub_ == Sub::Tracks && !dialog_ && !sheet_ && trk_.ready) hide_all_tracks(); });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::Track) {
        if (ctrl && item.key_code == KEY_R) {
            post([this] { ask_track_rename(trk_.page_id); });
            return true;
        }
        if (ctrl && item.key_code == KEY_E) {
            post([this] { open_export_tracks(Origin::TrackPage, trk_.page_id, false); });
            return true;
        }
        if (!ctrl && (item.key_code == KEY_SPACE || ch == ' ')) {
            post([this] { if (sub_ == Sub::Track && !dialog_ && !sheet_) { toggle_track_shown(trk_.page_id); clear_page_objects(); build_track_page(); } });
            return true;
        }
        if (!ctrl && (item.key_code == KEY_G || ch == 'g' || ch == 'G')) {   /* Z is the deck's Left key: G goes to the track */
            post([this] { zoom_to_track(trk_.page_id); });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::Recording && trk_.rec) {
        if (ctrl) return false;
        if (item.key_code == KEY_SPACE || ch == ' ') {
            post([this] { if (sub_ == Sub::Recording && !dialog_) rec_pause_or_resume(); });
            return true;
        }
        if (item.key_code == KEY_S || ch == 's' || ch == 'S') {
            post([this] { if (sub_ == Sub::Recording && !dialog_) rec_ask_stop(); });
            return true;
        }
        if (item.key_code == KEY_M || ch == 'm' || ch == 'M') {
            post([this] { if (sub_ == Sub::Recording && !dialog_) set_tab(Tab::Map); });
            return true;
        }
        return false;
    }
    if (sub_ == Sub::None && tab_ == Tab::Map && map_) {
        if (ctrl) return false;
        if (item.key_code == KEY_K || ch == 'k' || ch == 'K') {
            post([this] { if (sub_ == Sub::None && !dialog_ && !sheet_ && !tdlg_) open_tracks(false); });
            return true;
        }
        if (item.key_code == KEY_R || ch == 'r' || ch == 'R') {
            post([this] {
                if (sub_ != Sub::None || dialog_ || sheet_ || tdlg_) return;
                if (trk_.rec && trk_.rec->active()) open_recording();
                else rec_begin();
            });
            return true;
        }
    }
    return false;
}

} // namespace atlasui
