/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: import and export (0.6.0, phase B). The Import page of the Places (the file browser, the read on the worker) now reads a file's tracks as well
 * as its places; this file is the preview of both (counts of places and of tracks, the Import row that chooses what is taken, the tracks of the file with their state),
 * the import (places on the LVGL thread, tracks on the worker: a file of tracks is one atomic write each) and the Export page of one track or of all tracks (the Where
 * choice and the stick rule are the Places' own: only a mounted stick is offered). Nothing is written before the preview's last button; the source file is never touched.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "format.hpp"
#include "places_text.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>

namespace atlasui {

namespace {

using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

enum : std::intptr_t { kPrevImport = 5, kPrevCancel = 6, kPrevWhat = 7, kPrevChoiceBoth = 11, kPrevChoicePlaces, kPrevChoiceTracks, kExpWhatRow = 1, kExpWhereRow, kExpFileRow, kExpSaveRow };

std::int64_t export_clock(bool demo) { return demo ? 1796507763 : static_cast<std::int64_t>(std::time(nullptr)); }

} // namespace

bool AtlasApp::want_places_part() const { return trk_.has_places_in_file && trk_.what != atlas::ImportWhat::TracksOnly; }
bool AtlasApp::want_tracks_part() const { return trk_.has_tracks_in_file && trk_.what != atlas::ImportWhat::PlacesOnly; }

/* ------------------------------------------------------------------------------------------------ the preview */

void AtlasApp::show_import_preview_tracks()
{
    using namespace atlas;
    clear_page_objects();
    sub_ = Sub::ImportPreview;
    show_tabs(false);
    set_title();
    const bool both = trk_.has_places_in_file && trk_.has_tracks_in_file;
    const ImportCardText c = import_card(want_places_part() ? &plan_ : nullptr, want_tracks_part() ? &trk_.plan : nullptr, places_->full(), trk_.store->full());
    const int x = layout_.roller_x, w = layout_.roller_w, inset = space_m_, tw = w - 2 * inset;
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, 2, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, inset, 0);
    lv_obj_t *head = make_label(page_box_, body_px_ + 4, pal::kText, false);
    lv_obj_set_width(head, tw);
    lv_label_set_long_mode(head, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(head, c.headline.c_str());
    lv_obj_t *sub = make_label(page_box_, caption_px_ + 2, pal::kMuted, true);
    lv_obj_set_width(sub, tw);
    lv_label_set_text(sub, c.sub.c_str());
    lv_obj_t *note = make_label(page_box_, caption_px_, pal::kMuted, true);
    lv_obj_set_width(note, tw);
    lv_label_set_text(note, txt::kPrevTracksNote);
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) {
        post([this, id] {
            if (dialog_ || sheet_) return;
            if (id == kPrevImport) do_import();
            else if (id == kPrevCancel) back();
            else if (id == kPrevWhat) {
                std::vector<ListRow> rows;
                rows.push_back(ListRow::item(atlas::txt::kPrevBoth, "", ValueTone::Muted, kPrevChoiceBoth, RowAffordance::Action));
                rows.push_back(ListRow::item(atlas::txt::kPrevPlacesOnly, "", ValueTone::Muted, kPrevChoicePlaces, RowAffordance::Action));
                rows.push_back(ListRow::item(atlas::txt::kPrevTracksOnly, "", ValueTone::Muted, kPrevChoiceTracks, RowAffordance::Action));
                open_sheet(atlas::txt::kPrevChoiceTitle, std::move(rows), [this](std::intptr_t row) {
                    trk_.what = row == kPrevChoicePlaces ? atlas::ImportWhat::PlacesOnly : row == kPrevChoiceTracks ? atlas::ImportWhat::TracksOnly : atlas::ImportWhat::Both;
                    show_import_preview_tracks();
                });
            }
        });
    };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(c.button, "", c.can_import ? ValueTone::Normal : ValueTone::Muted, kPrevImport, c.can_import ? RowAffordance::Action : RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kCancel, "", ValueTone::Normal, kPrevCancel, RowAffordance::Unspecified));
    if (both) rows.push_back(ListRow::item(txt::kPrevRowImport, fit_value(ll, txt::kPrevRowImport, import_what_label(trk_.what)), ValueTone::Normal, kPrevWhat, RowAffordance::Edit));
    auto counts = [&](const char *caption, const std::vector<std::pair<std::string, std::string>> &cr) {
        if (both) rows.push_back(ListRow::section(caption));
        for (const auto &r : cr) rows.push_back(ListRow::item(r.first, r.second, ValueTone::Ok, -1, RowAffordance::Info));
    };
    if (c.has_places) counts(txt::kPlacesCaption, c.place_rows);
    if (c.has_tracks) counts(txt::kTracksCaption, c.track_rows);
    if (want_tracks_part() && trk_.file.ok()) {
        rows.push_back(ListRow::section(txt::kPrevTracksList));
        for (const auto &r : import_track_list(trk_.file, trk_.plan, settings_.units, 40))
            rows.push_back(ListRow::item(r.first, fit_value(ll, r.first, r.second), ValueTone::Muted, -1, RowAffordance::Info));
    }
    drop_cut_values(ll, rows);
    list_->reset_rows(rows, c.can_import ? 0 : 1);
    focus(list_->focus_object());
}

void AtlasApp::do_import_tracks()
{
    using namespace atlas;
    if (trk_.busy) return;
    const int np = want_places_part() ? static_cast<int>(plan_.add.size()) : 0;
    const int nt = want_tracks_part() ? static_cast<int>(trk_.plan.add.size()) : 0;
    if (np + nt == 0) return;
    const int skipped = (want_places_part() ? plan_.skipped() : 0) + (want_tracks_part() ? trk_.plan.skipped() : 0);
    if (np > 0) {
        const StoreResult r = places_->apply_import(plan_);
        if (r != StoreResult::Ok) {
            notice(txt::kNoticeReadOnly, true);
            return;
        }
        places_changed();
    }
    log_line("import: %d places and %d tracks to add, %d skipped", np, nt, skipped);
    if (nt == 0) {
        notice(import_both_notice(np, 0, skipped));
        plan_ = ImportPlan();
        parsed_ = GpxResult();
        trk_.file = TracksGpxResult();
        trk_.plan = TracksImportPlan();
        io_back();
        return;
    }
    /* the tracks are written on the worker: one atomic write each, 200 of them on an SD card are seconds */
    trk_.busy = true;
    if (list_ && list_->count() > 0) list_->update_row(0, ListRow::item("Importing tracks...", "", ValueTone::Muted, kPrevCancel + 100, RowAffordance::Info));   /* the page stays; its first row says what is going on */
    auto plan = std::make_shared<TracksImportPlan>(std::move(trk_.plan));
    trk_.plan = TracksImportPlan();
    TracksStore *store = trk_.store.get();
    worker_->submit([this, store, plan, np, nt, skipped]() -> Worker::Done {
        int written = 0;
        const TrackResult r = store->apply_import(*plan, &written);
        return [this, r, written, np, nt, skipped] {
            trk_.busy = false;
            tracks_changed();
            if (r != TrackResult::Ok) {
                log_line("import: %d of %d tracks written", written, nt);
                message(txt::kSaveFailTitle, written > 0 ? std::to_string(written) + " of " + std::to_string(nt) + " tracks were saved. The stick or the card is full or read-only."
                                                          : std::string(txt::kSaveFailText));
                return;
            }
            notice(import_both_notice(np, written, skipped));
            plan_ = ImportPlan();
            parsed_ = GpxResult();
            trk_.file = TracksGpxResult();
            io_back();
        };
    });
}

/* ------------------------------------------------------------------------------------------------ export */

void AtlasApp::open_export_tracks(Origin from, const std::string &id, bool all)
{
    if (!trk_.ready || trk_.busy) {
        notice(atlas::txt::kTrkLoading);
        return;
    }
    if (!all && !trk_.store->find(id)) return;
    if (all && trk_.store->size() == 0) return;
    io_origin_ = from;
    trk_.exporting = true;
    rte_.importing = rte_.exporting = false;
    trk_.export_all = all;
    trk_.export_id = id;
    export_for_t114_ = false;
    prepare_export_target();
    build_export_page();
}

void AtlasApp::build_export_tracks_page()
{
    using namespace atlas;
    if (tdlg_) close_text_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::Export;
    show_tabs(false);
    set_title();
    const std::string home = demo_ ? (export_roots_.empty() ? std::string() : export_roots_.front().path) : home_;
    const int x = layout_.roller_x, w = layout_.roller_w, inset = space_m_;
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_style_pad_all(page_box_, 0, 0);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, 2, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, inset, 0);
    lv_obj_t *note = make_label(page_box_, caption_px_, pal::kMuted, true);
    lv_obj_set_width(note, w - 2 * inset);
    {
        char buf[160];
        std::snprintf(buf, sizeof buf, txt::kExpTracksNote, trk_.export_all ? "every track" : "the track's points");
        lv_label_set_text(note, buf);
    }
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { export_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    const TrackInfo *one = trk_.export_all ? nullptr : trk_.store->find(trk_.export_id);
    const std::string what = one ? one->name : std::string(txt::kExpAllTracks) + " (" + std::to_string(trk_.store->size()) + ")";
    const std::string base_name = export_tracks_file(one ? one->name : std::string(), trk_.export_all, export_clock(demo_));
    const std::string dir = export_dir_;
    export_file_ = unique_file_name(base_name, [&](const std::string &n) { return place_io_.exists(dir + "/" + n); });
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(txt::kExpWhat, fit_value(ll, txt::kExpWhat, what), ValueTone::Normal, kExpWhatRow, RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kExpWhere, fit_value(ll, txt::kExpWhere, where_label(export_dir_, export_default_, home)), ValueTone::Normal, kExpWhereRow, RowAffordance::Edit));
    rows.push_back(ListRow::item(txt::kExpFile, fit_value(ll, txt::kExpFile, export_file_), ValueTone::Muted, kExpFileRow, RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kExpSave, "", ValueTone::Normal, kExpSaveRow, RowAffordance::Action));
    list_->reset_rows(rows, 3);
    focus(list_->focus_object());
}

void AtlasApp::export_tracks_save()
{
    using namespace atlas;
    if (trk_.busy || !trk_.ready) return;
    if (export_dir_.empty() || export_file_.empty()) {
        message(txt::kSaveFailTitle, txt::kSaveFailText);
        return;
    }
    std::vector<std::string> ids;
    if (trk_.export_all) {
        for (const TrackInfo &i : trk_.store->list()) ids.push_back(i.id);
    } else {
        ids.push_back(trk_.export_id);
    }
    const std::string dest = export_dir_;
    const std::int64_t now = export_clock(demo_);
    const bool all = trk_.export_all;
    const std::string home = demo_ ? (export_roots_.empty() ? std::string() : export_roots_.front().path) : home_;
    const std::string where = where_phrase(dest, export_default_, home);
    const bool stick = export_default_.stick && dest == export_default_.dir;
    const bool demo = demo_;
    trk_.busy = true;
    TracksStore *store = trk_.store.get();
    worker_->submit([this, store, ids, dest, now, all, where, stick, demo]() -> Worker::Done {
        auto out = std::make_shared<ExportOutcome>(store->export_tracks(ids, dest, now, all));
        bool gone = false;
        if (!out->ok() && out->error == ExportError::CannotWrite && !demo) {
            PosixLister lister;
            gone = stick_gone(lister, dest);
        }
        return [this, out, where, stick, gone] {
            trk_.busy = false;
            if (!out->ok()) {
                log_line("export: tracks not written");
                ExportOutcome o = *out;
                if (gone) o.error = ExportError::NoStick;
                const Words w = export_failed_words(o, stick);
                message(w.title, w.text);
                return;
            }
            log_line("export: %d track(s) written", out->tracks);
            const std::string text = export_tracks_done(out->tracks, where, out->files);
            close_dialog();
            cp0::ui::DialogSpec spec;
            spec.title = txt::kSavedTitle;
            spec.page = page_.get();
            spec.buttons.push_back({txt::kOk, cp0::ui::ButtonRole::Primary, [this] {
                                        post([this] {
                                            close_dialog();
                                            io_back();
                                        });
                                    }});
            dialog_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
            dialog_->add_text(text);
            dialog_->relayout();
            focus(dialog_->focus_object());
        };
    });
}

} // namespace atlasui
