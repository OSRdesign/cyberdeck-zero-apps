/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Routes: import and export (0.7.0, P5a phase B), the Tracks pages' pattern. Import GPX of the Routes list opens the Places' file browser; a file's routes
 * are read on the worker (core/routes_store.hpp read_file), the preview counts New, Already here, No points, Too long and Over the limit and lists the routes with
 * their state; Import writes the new ones on the worker, one file each (they are not shown on the map until the user says so). Export writes one route or all of
 * them as GPX files (the Where choice and the stick rule are the Places' own). Nothing is written before the last button; the source file is never touched.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "browser.hpp"
#include "format.hpp"
#include "places_gpx.hpp"
#include "places_model.hpp"
#include "places_text.hpp"
#include "routes_page.hpp"
#include "tracks_page.hpp"
#include "tracks_text.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace atlasui {

namespace {

using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

enum : std::intptr_t { kPrevImport = 5, kPrevCancel = 6, kExpWhatRow = 1, kExpWhereRow, kExpFileRow, kExpSaveRow };

std::int64_t clock_now(bool demo) { return demo ? 1796507763 : static_cast<std::int64_t>(std::time(nullptr)); }

} // namespace

/* ------------------------------------------------------------------------------------------------ import */

void AtlasApp::open_routes_import()
{
    if (!routes_ok() || rte_.busy) {
        notice(atlas::txt::kRtLoading);
        return;
    }
    io_origin_ = sub_ == Sub::Route ? Origin::RoutePage : Origin::Routes;
    trk_.exporting = false;
    rte_.exporting = false;
    rte_.importing = true;   /* the file browser's file goes to start_routes_read */
    import_dir_.clear();
    open_gpx_browser("");
}

void AtlasApp::start_routes_read(const std::string &path)
{
    close_dialog();
    clear_page_objects();
    sub_ = Sub::ImportReading;
    import_path_ = path;
    show_tabs(false);
    set_title();
    lv_obj_t *col = page_->body();
    lv_obj_t *head = make_label(col, body_px_, pal::kText, true);
    lv_obj_set_width(head, layout_.roller_w);
    lv_label_set_text(head, atlas::txt::kReadingFile);
    lv_obj_t *name = make_label(col, caption_px_ + 1, pal::kMuted, false);
    lv_obj_set_width(name, layout_.roller_w);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(name, atlas::path_name(path).c_str());
    lv_obj_t *esc = make_label(col, caption_px_ + 1, pal::kMuted, false);
    lv_obj_set_width(esc, layout_.roller_w);
    lv_label_set_text(esc, atlas::txt::kEscCancels);
    cp0::ui::CompactListEvents ev;   /* the keyboard's Esc goes to the page: a plain focus object takes it */
    ev.back = [this] { post([this] { back(); }); };
    cp0_ui_list_layout_t ll{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, h_ - 2, layout_.roller_w, 1, &ll);
    list_ = std::make_unique<cp0::ui::CompactList>(page_->root(), ll, std::move(ev), cp0::ui::CompactListOptions{true, false, ""});
    focus(list_->focus_object());
    if (!worker_) return;
    const int req = ++read_req_;
    worker_->submit([this, req, path]() -> Worker::Done {
        atlas::PosixTrackIo io;
        auto file = std::make_shared<atlas::RoutesGpxResult>(atlas::RoutesStore::read_file(io, path));
        return [this, req, file] {
            if (req != read_req_ || sub_ != Sub::ImportReading) return;
            rte_.file = std::move(*file);
            if (!rte_.file.ok()) {
                const bool bad = rte_.file.error != atlas::RoutesFileError::NoRoutes;
                log_line("import: no route read from the file (%s)", bad ? "not readable" : "no route in it");
                open_gpx_browser(import_dir_);
                message(bad ? atlas::txt::kBadFileTitle : atlas::txt::kNothingTitle, atlas::route_file_problem(rte_.file));
                return;
            }
            rte_.iplan = rte_.store->plan_import(rte_.file, clock_now(demo_));
            show_routes_import_preview();
        };
    });
}

void AtlasApp::show_routes_import_preview()
{
    using namespace atlas;
    clear_page_objects();
    sub_ = Sub::ImportPreview;
    show_tabs(false);
    set_title();
    const RouteImportText c = route_import_text(rte_.iplan, rte_.file, path_name(import_path_), rte_.store->full());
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
    lv_label_set_text(note, txt::kPrevRoutesNote);
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) {
        post([this, id] {
            if (dialog_ || sheet_) return;
            if (id == kPrevImport) do_import_routes();
            else if (id == kPrevCancel) back();
        });
    };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(c.button, "", c.can_import ? ValueTone::Normal : ValueTone::Muted, kPrevImport, c.can_import ? RowAffordance::Action : RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kCancel, "", ValueTone::Normal, kPrevCancel, RowAffordance::Unspecified));
    for (const auto &r : c.rows) rows.push_back(ListRow::item(r.first, r.second, ValueTone::Ok, -1, RowAffordance::Info));
    rows.push_back(ListRow::section(txt::kPrevRoutesList));
    for (const auto &r : route_import_list(rte_.file, rte_.iplan, settings_.units, 40))
        rows.push_back(ListRow::item(r.first, fit_value(ll, r.first, r.second), ValueTone::Muted, -1, RowAffordance::Info));
    drop_cut_values(ll, rows);
    list_->reset_rows(rows, c.can_import ? 0 : 1);
    focus(list_->focus_object());
}

void AtlasApp::do_import_routes()
{
    using namespace atlas;
    if (rte_.busy || rte_.iplan.add.empty()) return;
    const int n = static_cast<int>(rte_.iplan.add.size()), skipped = rte_.iplan.skipped();
    log_line("import: %d routes to add, %d skipped", n, skipped);
    rte_.busy = true;
    if (list_ && list_->count() > 0) list_->update_row(0, ListRow::item(txt::kImportingRoutes, "", ValueTone::Muted, kPrevCancel + 100, RowAffordance::Info));
    auto plan = std::make_shared<RoutesImportPlan>(std::move(rte_.iplan));
    rte_.iplan = RoutesImportPlan();
    RoutesStore *store = rte_.store.get();
    const std::int64_t now = clock_now(demo_);
    worker_->submit([this, store, plan, n, skipped, now]() -> Worker::Done {
        int written = 0;
        const RouteResult r = store->apply_import(*plan, now, &written);
        return [this, r, written, n, skipped] {
            rte_.busy = false;
            routes_changed();
            if (r != RouteResult::Ok) {
                log_line("import: %d of %d routes written", written, n);
                message(txt::kSaveFailTitle, written > 0 ? std::to_string(written) + " of " + std::to_string(n) + " routes were saved. The card is full or read-only."
                                                         : std::string(txt::kSaveFailText));
                return;
            }
            notice(route_import_notice(written, skipped));
            rte_.file = RoutesGpxResult();
            io_back();
        };
    });
}

/* ------------------------------------------------------------------------------------------------ export */

void AtlasApp::open_export_routes(Origin from, const std::string &id, bool all)
{
    if (!routes_ok() || rte_.busy) {
        notice(atlas::txt::kRtLoading);
        return;
    }
    if (!all && !rte_.store->find(id)) return;
    if (all && rte_.store->size() == 0) return;
    io_origin_ = from;
    rte_.exporting = true;
    rte_.importing = false;
    rte_.export_all = all;
    rte_.export_id = id;
    trk_.exporting = false;
    export_for_t114_ = false;
    prepare_export_target();
    build_export_page();
}

void AtlasApp::build_export_routes_page()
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
        char buf[200];
        std::snprintf(buf, sizeof buf, txt::kExpRoutesNote, rte_.export_all ? "every route" : "the route", rte_.export_all ? "their" : "its");
        lv_label_set_text(note, buf);
    }
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { export_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    const RouteInfo *one = rte_.export_all ? nullptr : rte_.store->find(rte_.export_id);
    const std::string what = one ? one->name : std::string(txt::kExpAllRoutes) + " (" + std::to_string(rte_.store->size()) + ")";
    std::string date = format_gpx_time(clock_now(demo_)).substr(0, 10);
    if (date.size() < 10) date = "1970-01-01";
    const std::string base_name = one ? export_name_one(one->name) : "routes-" + date + ".gpx";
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

void AtlasApp::export_routes_save()
{
    using namespace atlas;
    if (rte_.busy || !rte_.ready) return;
    if (export_dir_.empty() || export_file_.empty()) {
        message(txt::kSaveFailTitle, txt::kSaveFailText);
        return;
    }
    std::vector<std::string> ids;
    if (rte_.export_all) {
        for (const RouteInfo &i : rte_.store->list()) ids.push_back(i.id);
    } else {
        ids.push_back(rte_.export_id);
    }
    const std::string dest = export_dir_;
    const std::int64_t now = clock_now(demo_);
    const bool all = rte_.export_all;
    const std::string home = demo_ ? (export_roots_.empty() ? std::string() : export_roots_.front().path) : home_;
    const std::string where = where_phrase(dest, export_default_, home);
    const bool stick = export_default_.stick && dest == export_default_.dir;
    const bool demo = demo_;
    rte_.busy = true;
    RoutesStore *store = rte_.store.get();
    worker_->submit([this, store, ids, dest, now, all, where, stick, demo]() -> Worker::Done {
        auto out = std::make_shared<RouteExportOutcome>(store->export_routes(ids, dest, now, all));
        bool gone = false;
        if (!out->ok() && out->error == ExportError::CannotWrite && !demo) {
            PosixLister lister;
            gone = stick_gone(lister, dest);
        }
        return [this, out, where, stick, gone] {
            rte_.busy = false;
            if (!out->ok()) {
                log_line("export: routes not written");
                ExportOutcome o;
                o.error = gone ? ExportError::NoStick : out->error;
                o.save_error = out->save_error;
                o.needed = out->needed;
                o.free = out->free;
                const Words w = export_failed_words(o, stick);
                message(w.title, w.text);
                return;
            }
            log_line("export: %d route(s) written", out->routes);
            const std::string text = export_routes_done(out->routes, where, out->files);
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
