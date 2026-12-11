/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, Places: GPX import and export (see atlas_app.hpp, core/places_gpx.hpp, core/places_store.hpp). Import: the file
 * browser (folders and .gpx files only), the reading of the file on the worker, a preview of what would happen (nothing is written
 * until Import is chosen), the import. Export: all places or one, to the first USB stick or card else the home folder, where the
 * Where row changes it. The source file of an import is never changed; a write is a temporary file renamed over the target.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "atlas_tracks_demo.hpp"
#include "format.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <sys/stat.h>

namespace atlasui {

namespace {

using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

enum : std::intptr_t { kExpWhatRow = 1, kExpWhereRow, kExpFileRow, kExpSaveRow, kPrevImport, kPrevCancel };

ListRow browse_row(const atlas::BrowserRow &r, std::intptr_t id)
{
    switch (r.kind) {
    case atlas::RowKind::Root: return ListRow::item(r.label, r.value, ValueTone::Muted, id, RowAffordance::Open);
    case atlas::RowKind::Up: /* "Back to the start" is plain (owner: no marker on Back); "Up one level" keeps its chevron */
        return ListRow::item(r.label, "", ValueTone::Normal, id, r.path.empty() ? RowAffordance::Unspecified : RowAffordance::Open);
    case atlas::RowKind::Folder: return ListRow::item(r.label, "", ValueTone::Normal, id, RowAffordance::Open);
    case atlas::RowKind::Archive:
    case atlas::RowKind::ImportFolder: return ListRow::item(r.label, r.value, ValueTone::Muted, id, RowAffordance::Action);
    default: return ListRow::item(r.label, r.value, ValueTone::Muted, id, RowAffordance::Info);
    }
}

/* The scenes' mounts (DECKATLAS_EXPORT=nostick): /mnt holds an empty folder "cyberdeck" and nothing is mounted on it, as on a board with no stick */
class DemoMountLister : public atlas::PosixLister {
public:
    bool list(const std::string &path, std::vector<atlas::DirEntry> &out, std::string *why) override
    {
        out.clear();
        if (path == "/mnt") {
            atlas::DirEntry e;
            e.name = "cyberdeck";
            e.dir = true;
            out.push_back(e);
            return true;
        }
        if (why) *why = "No such file or directory";
        return false;
    }
    bool is_mount(const std::string &) override { return false; }
};

std::int64_t export_clock(bool demo) { return demo ? 1796507763 : static_cast<std::int64_t>(std::time(nullptr)); }

} // namespace

/* ------------------------------------------------------------------------------------------------ leaving */

void AtlasApp::io_back()
{
    if (sub_ == Sub::ImportReading) read_req_++;
    switch (io_origin_) {
    case Origin::List: open_places(true); break;
    case Origin::Place: open_place(place_id_, place_from_map_); break;
    case Origin::Tracks: open_tracks(true); break;
    case Origin::TrackPage: open_track(trk_.page_id); break;
    case Origin::Routes: open_routes(true); break;
    case Origin::RoutePage: open_route(rte_.page_id); break;
    default: set_tab(Tab::Map); break;
    }
}

void AtlasApp::show_places_error(const std::string &title, const std::string &text) { message(title, text); }

/* ------------------------------------------------------------------------------------------------ the file browser */

void AtlasApp::open_import(Origin from)
{
    if (!places_ready_ || !trk_.ready) {
        notice(atlas::txt::kLoading);
        return;
    }
    io_origin_ = from;
    trk_.exporting = false;
    rte_.importing = rte_.exporting = false;
    import_dir_.clear();
    open_gpx_browser("");
}

void AtlasApp::open_gpx_browser(const std::string &path)
{
    if (tdlg_) close_text_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::GpxBrowser;
    import_dir_ = path;
    show_tabs(false);
    set_title();
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { gpx_browser_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list(false, std::move(ev));
    list_->reset_rows({ListRow::item("Reading the folder...", "", ValueTone::Muted, -1, RowAffordance::Info)});
    if (!worker_) return;
    const int req = ++gpx_req_;
    const std::string home = home_, user = user_;
    std::vector<std::string> roots = root_paths_;
    std::string demo_root;
    if (demo_) {
        if (const char *b = std::getenv("DECKATLAS_BROWSE"); b && *b) demo_root = b;
#ifdef CDK_APP_DIR
        if (demo_root.empty() && rte_.importing) demo_root = std::string(CDK_APP_DIR) + "/tests/fixtures/routes";   /* the Import scenes of the routes */
        if (demo_root.empty() && trk_.demo && !trk_.demo->import_dir.empty()) demo_root = trk_.demo->import_dir;   /* the Import scenes of the tracks */
        if (demo_root.empty()) demo_root = std::string(CDK_APP_DIR) + "/tests/fixtures/places";
#endif
    }
    worker_->submit([this, req, path, home, user, roots, demo_root]() -> Worker::Done {
        auto rows = std::make_shared<std::vector<atlas::BrowserRow>>();
        auto root_list = std::make_shared<std::vector<std::string>>(roots);
        std::string error;
        atlas::PosixLister lister;
        if (path.empty()) {
            if (!demo_root.empty()) *rows = {{atlas::RowKind::Root, "Sample places", "fixtures", demo_root}};
            else *rows = atlas::browser_roots(lister, home, user);
            root_list->clear();
            for (const atlas::BrowserRow &r : *rows) root_list->push_back(r.path);
        } else {
            const bool at_top = std::find(roots.begin(), roots.end(), path) != roots.end();
            *rows = atlas::gpx_browser_rows(lister, path, at_top, &error);
        }
        return [this, req, path, rows, root_list, error] {
            if (req != gpx_req_ || sub_ != Sub::GpxBrowser) return;
            root_paths_ = *root_list;
            gpx_browser_loaded(path, std::move(*rows), error);
        };
    });
}

void AtlasApp::gpx_browser_loaded(const std::string &path, std::vector<atlas::BrowserRow> rows, const std::string &error)
{
    if (!list_) return;
    gpx_rows_ = std::move(rows);
    std::vector<ListRow> lrows;
    if (path.empty()) {
        lrows.push_back(ListRow::section(atlas::txt::kPickWhere));
    } else {
        const cp0_ui_list_layout_t &ll = list_->layout();
        const int chars = std::max(12, (ll.w - 2 * ll.inset) * 100 / std::max(1, ll.text_px * 58));
        lrows.push_back(ListRow::item(atlas::ellipsize_middle(atlas::path_display(path, home_), chars), "", ValueTone::Muted, -1, RowAffordance::Info));
    }
    if (!error.empty()) lrows.push_back(ListRow::item(error, "", ValueTone::Bad, -1, RowAffordance::Info));
    const int first = static_cast<int>(lrows.size());
    for (std::size_t i = 0; i < gpx_rows_.size(); ++i) lrows.push_back(browse_row(gpx_rows_[i], static_cast<std::intptr_t>(i)));
    {   /* the sentence, or its short form where the row would cut it */
        const cp0_ui_list_layout_t &ll = list_->layout();
        lv_point_t p{0, 0};
        lv_text_get_size(&p, atlas::txt::kOnlyGpx, fonts_ ? fonts_->label(ll.text_px) : cp0_ui_font_px(ll.text_px), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const bool fits = p.x * 112 / 100 <= ll.w - 2 * ll.inset;   /* the bold of a highlighted row */
        lrows.push_back(ListRow::item(fits ? atlas::txt::kOnlyGpx : atlas::txt::kOnlyGpxShort, "", ValueTone::Muted, -1, RowAffordance::Info));
    }
    int sel = first;
    for (std::size_t i = 0; i < gpx_rows_.size(); ++i) {
        const atlas::RowKind k = gpx_rows_[i].kind;
        if (k == atlas::RowKind::Archive || k == atlas::RowKind::Folder || k == atlas::RowKind::Root) {
            sel = first + static_cast<int>(i);
            break;
        }
    }
    drop_cut_values(list_->layout(), lrows);
    list_->reset_rows(lrows, sel);
}

void AtlasApp::gpx_browser_activate(std::intptr_t id)
{
    if (dialog_ || id < 0 || id >= static_cast<std::intptr_t>(gpx_rows_.size())) return;
    const atlas::BrowserRow r = gpx_rows_[static_cast<std::size_t>(id)];
    switch (r.kind) {
    case atlas::RowKind::Root:
    case atlas::RowKind::Folder: open_gpx_browser(r.path); break;
    case atlas::RowKind::Up: gpx_browser_back(); break;
    case atlas::RowKind::Archive: start_gpx_read(r.path); break;
    default: break;
    }
}

void AtlasApp::gpx_browser_back()
{
    if (import_dir_.empty()) {
        io_back();
        return;
    }
    if (std::find(root_paths_.begin(), root_paths_.end(), import_dir_) != root_paths_.end()) {
        open_gpx_browser("");
        return;
    }
    open_gpx_browser(atlas::path_parent(import_dir_));
}

/* ------------------------------------------------------------------------------------------------ reading and the preview */

void AtlasApp::start_gpx_read(const std::string &path)
{
    if (rte_.importing) {   /* Import GPX of the Routes list: the file's routes (atlas_routes_io.cpp) */
        start_routes_read(path);
        return;
    }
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
    read_count_ = make_label(col, caption_px_ + 1, pal::kMuted, false);
    lv_obj_set_width(read_count_, layout_.roller_w);
    lv_label_set_text(read_count_, atlas::txt::kEscCancels);
    /* the keyboard's Esc goes to the page: a plain focus object takes it */
    cp0::ui::CompactListEvents ev;
    ev.back = [this] { post([this] { back(); }); };
    cp0_ui_list_layout_t ll{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, h_ - 2, layout_.roller_w, 1, &ll);
    list_ = std::make_unique<cp0::ui::CompactList>(page_->root(), ll, std::move(ev), cp0::ui::CompactListOptions{true, false, ""});
    focus(list_->focus_object());

    if (!worker_) return;
    const int req = ++read_req_;
    read_progress_.store(0);
    trk_.read_points.store(0);
    worker_->submit([this, req, path]() -> Worker::Done {
        auto result = std::make_shared<atlas::GpxResult>();
        auto tfile = std::make_shared<atlas::TracksGpxResult>();
        std::string text;
        const std::uint64_t size = atlas::file_size(path);
        if (size > atlas::kGpxMaxBytes) {
            result->error = atlas::GpxError::TooBig;
        } else if (!atlas::read_small_file(path, text, atlas::kGpxMaxBytes + 1)) {
            result->error = atlas::GpxError::NotXml;
        } else {
            *result = atlas::parse_gpx(text, &read_progress_);
            if (result->ok()) {   /* the same text, read again for its tracks (the Places reader leaves them out) */
                atlas::TracksParseOptions opt;
                opt.progress = &trk_.read_points;
                *tfile = atlas::parse_tracks_gpx(text, opt);
            }
        }
        return [this, req, result, tfile] {
            if (req != read_req_ || sub_ != Sub::ImportReading) return;
            parsed_ = std::move(*result);
            trk_.file = std::move(*tfile);
            read_count_ = nullptr;
            if (!parsed_.ok()) {
                import_error_ = parsed_.error == atlas::GpxError::TooBig ? atlas::txt::kBigFileText : atlas::txt::kBadFileText;
                open_gpx_browser(import_dir_);
                message(atlas::txt::kBadFileTitle, import_error_);
                return;
            }
            trk_.has_places_in_file = parsed_.wpt_total > 0;
            trk_.has_tracks_in_file = trk_.file.ok() && trk_.file.trk_total > 0;
            if (!trk_.has_places_in_file && !trk_.has_tracks_in_file) {
                const bool routes = parsed_.has_tracks || trk_.file.rte_count > 0;
                open_gpx_browser(import_dir_);
                message(atlas::txt::kNothingTitle, routes ? atlas::txt::kNothingRoutes : atlas::txt::kNothingEmpty);
                return;
            }
            if (trk_.has_places_in_file) plan_ = places_->plan_import(parsed_);
            else plan_ = atlas::ImportPlan();
            if (trk_.has_tracks_in_file) trk_.plan = trk_.store->plan_import(trk_.file);
            else trk_.plan = atlas::TracksImportPlan();
            trk_.what = trk_.has_places_in_file && trk_.has_tracks_in_file ? atlas::ImportWhat::Both
                        : trk_.has_tracks_in_file                           ? atlas::ImportWhat::TracksOnly
                                                                            : atlas::ImportWhat::PlacesOnly;
            show_import_preview();
        };
    });
}

void AtlasApp::show_import_preview()
{
    using namespace atlas;
    if (trk_.has_tracks_in_file) {   /* a file with tracks: the preview of places and tracks (atlas_tracks_io.cpp); a file without them is the page below, as in 0.5.0 */
        show_import_preview_tracks();
        return;
    }
    clear_page_objects();
    sub_ = Sub::ImportPreview;
    show_tabs(false);
    set_title();
    const PreviewText pt = preview_text(plan_, places_->full());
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
    lv_label_set_text(head, pt.headline.c_str());
    lv_obj_t *sub = make_label(page_box_, caption_px_ + 2, pal::kMuted, true);
    lv_obj_set_width(sub, tw);
    lv_label_set_text(sub, pt.sub.c_str());
    for (const auto &r : pt.rows) {
        lv_obj_t *row = lv_obj_create(page_box_);
        plain(row);
        lv_obj_set_size(row, tw, LV_SIZE_CONTENT);
        lv_obj_t *a = make_label(row, caption_px_ + 2, pal::kText, false);
        lv_label_set_text(a, r.first.c_str());
        lv_obj_align(a, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_t *b = make_label(row, caption_px_ + 2, pal::kOk, false);
        lv_label_set_text(b, r.second.c_str());
        lv_obj_align(b, LV_ALIGN_TOP_RIGHT, 0, 0);
        lv_obj_set_height(row, lv_font_get_line_height(fonts_ ? fonts_->label(caption_px_ + 2) : cp0_ui_font_px(caption_px_ + 2)));
    }
    lv_obj_t *note = make_label(page_box_, caption_px_, pal::kMuted, true);
    lv_obj_set_width(note, tw);
    lv_label_set_text(note, txt::kPreviewNote);
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) {
        post([this, id] {
            if (dialog_) return;
            if (id == kPrevImport) do_import();
            else if (id == kPrevCancel) back();
        });
    };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    (void)ll;
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(pt.button, "", pt.can_import ? ValueTone::Normal : ValueTone::Muted, kPrevImport,
                                 pt.can_import ? RowAffordance::Action : RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kCancel, "", ValueTone::Normal, kPrevCancel, RowAffordance::Unspecified));
    list_->reset_rows(rows, pt.can_import ? 0 : 1);
    focus(list_->focus_object());
}

void AtlasApp::do_import()
{
    if (rte_.importing) {
        do_import_routes();
        return;
    }
    if (trk_.has_tracks_in_file) {
        do_import_tracks();
        return;
    }
    if (plan_.add.empty()) return;
    const int added = static_cast<int>(plan_.add.size()), skipped = plan_.skipped();
    const atlas::StoreResult r = places_->apply_import(plan_);
    if (r != atlas::StoreResult::Ok) {
        notice(atlas::txt::kNoticeReadOnly, true);
        return;
    }
    log_line("import: %d places added, %d skipped (%d already here, %d without a position, %d over the limit)", added, skipped, plan_.already_here,
             plan_.no_position, plan_.over_limit);
    notice(atlas::import_notice(added, skipped));
    plan_ = atlas::ImportPlan();
    parsed_ = atlas::GpxResult();
    places_changed();
    io_back();
}

/* ------------------------------------------------------------------------------------------------ export */

void AtlasApp::open_export(Origin from, std::uint32_t one_id)
{
    if (!places_ready_) {
        notice(atlas::txt::kLoading);
        return;
    }
    if (one_id == 0 && places_->size() == 0) return;
    io_origin_ = from;
    export_one_id_ = one_id;
    export_for_t114_ = false;
    trk_.exporting = false;
    rte_.importing = rte_.exporting = false;
    prepare_export_target();
    build_export_page();
}

/* The Where choice: the first USB stick or card, else the home folder (the Export page's, and Back up the T114's). */
void AtlasApp::prepare_export_target()
{
    atlas::PosixLister lister;
    std::string home = home_;
    if (demo_) {
        const char *state = std::getenv("APPLAUNCH_STATE_DIR");
        const std::string base = std::string(state && *state ? state : "/tmp") + "/deck-atlas-demo";
        home = base + "/home";
        atlas::make_dirs(home);
        export_roots_.clear();
        if (!home.empty()) export_roots_.push_back({atlas::RowKind::Root, "Home folder", "~", home});
        const char *e = std::getenv("DECKATLAS_EXPORT");
        if (e && (std::string(e) == "nostick" || std::string(e) == "gone")) {
            /* the real rule on a scripted mount table: an empty /mnt/cyberdeck is not a stick, so Where is the Home folder */
            DemoMountLister dl;
            export_roots_ = atlas::browser_roots(dl, home, user_);
            if (std::string(e) == "gone") export_roots_.push_back({atlas::RowKind::Root, "usb0", "USB stick or card", "/mnt/deck-atlas-gone/usb0"});   /* a stick pulled since */
        } else if (e && std::string(e) == "fail") {   /* a stick that cannot be written (the error dialog's scene) */
            export_roots_.push_back({atlas::RowKind::Root, "usb0", "USB stick or card", "/nonexistent-deck-atlas/usb0"});
        } else if (e && std::string(e) == "stick") {
            const std::string usb = base + "/usb0";
            atlas::make_dirs(usb);
            export_roots_.push_back({atlas::RowKind::Root, "usb0", "USB stick or card", usb});
        }
    } else {
        export_roots_ = atlas::browser_roots(lister, home, user_);
    }
    export_default_ = atlas::default_export_target(export_roots_, home);
    export_dir_ = export_default_.dir;
}

/* The Where browser is done (a folder chosen, or Esc): back to the page it came from. */
void AtlasApp::export_return()
{
    if (export_for_t114_) build_t114_backup();
    else build_export_page();
}

void AtlasApp::build_export_page()
{
    using namespace atlas;
    if (trk_.exporting) {   /* the Export page of a track or of all tracks (atlas_tracks_io.cpp) */
        build_export_tracks_page();
        return;
    }
    if (rte_.exporting) {   /* the Export page of a route or of all routes (atlas_routes_io.cpp) */
        build_export_routes_page();
        return;
    }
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
    lv_label_set_text(note, txt::kExpNote);
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);

    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { export_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    (void)ll;

    const Place *one = export_one_id_ ? places_->find(export_one_id_) : nullptr;
    const std::string what = one ? one->name : std::string(txt::kExpAll) + " (" + std::to_string(places_->size()) + ")";
    const std::string base_name = one ? export_name_one(one->name) : export_name_all(export_clock(demo_));
    const std::string dir = export_dir_;
    export_file_ = unique_file_name(base_name, [&](const std::string &n) { return place_io_.exists(dir + "/" + n); });
    std::vector<ListRow> rows;
    rows.push_back(ListRow::item(txt::kExpWhat, fit_value(list_->layout(), txt::kExpWhat, what), ValueTone::Normal, kExpWhatRow, RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kExpWhere, fit_value(list_->layout(), txt::kExpWhere, where_label(export_dir_, export_default_, home)), ValueTone::Normal,
                                 kExpWhereRow, RowAffordance::Edit));
    rows.push_back(ListRow::item(txt::kExpFile, fit_value(list_->layout(), txt::kExpFile, export_file_), ValueTone::Muted, kExpFileRow, RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kExpSave, "", ValueTone::Normal, kExpSaveRow, RowAffordance::Action));
    list_->reset_rows(rows, 3);
    focus(list_->focus_object());
}

void AtlasApp::export_activate(std::intptr_t id)
{
    if (dialog_) return;
    if (id == kExpWhereRow) open_folder_browser("");
    else if (id == kExpSaveRow) {
        if (trk_.exporting) export_tracks_save();
        else if (rte_.exporting) export_routes_save();
        else export_save();
    }
}

std::string AtlasApp::save_fail_text(const std::string &dir)
{
    if (demo_) {
        const char *e = std::getenv("DECKATLAS_EXPORT");
        return e && std::string(e) == "gone" ? std::string(atlas::txt::kNoStickText) : std::string(atlas::txt::kSaveFailText);
    }
    atlas::PosixLister lister;
    return atlas::stick_gone(lister, dir) ? atlas::txt::kNoStickText : atlas::txt::kSaveFailText;
}

void AtlasApp::export_save()
{
    using namespace atlas;
    if (export_dir_.empty() || export_file_.empty()) {
        show_places_error(txt::kSaveFailTitle, txt::kSaveFailText);
        return;
    }
    const Place *one = export_one_id_ ? places_->find(export_one_id_) : nullptr;
    std::string data;
    int count = 0;
    if (one) {
        data = write_gpx({*one});
        count = 1;
    } else {
        data = places_->gpx_text();
        count = places_->size();
    }
    const std::string path = export_dir_ + "/" + export_file_;
    const bool ok = place_io_.write_atomic(path, data);
    if (!ok) {
        log_line("export: cannot write the file");
        show_places_error(txt::kSaveFailTitle, save_fail_text(export_dir_));
        return;
    }
    log_line("export: %d place(s) written", count);
    const std::string home = demo_ ? (export_roots_.empty() ? std::string() : export_roots_.front().path) : home_;
    const std::string text = export_done_text(count, where_phrase(export_dir_, export_default_, home), export_file_);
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
}

/* ------------------------------------------------------------------------------------------------ the folder chooser (Export > Where) */

void AtlasApp::open_folder_browser(const std::string &path)
{
    clear_page_objects();
    sub_ = Sub::FolderBrowser;
    import_dir_ = path;
    show_tabs(false);
    set_title();
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { folder_browser_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list(false, std::move(ev));
    list_->reset_rows({ListRow::item("Reading the folder...", "", ValueTone::Muted, -1, RowAffordance::Info)});
    if (!worker_) return;
    const int req = ++gpx_req_;
    const std::vector<atlas::BrowserRow> roots = export_roots_;
    worker_->submit([this, req, path, roots]() -> Worker::Done {
        auto rows = std::make_shared<std::vector<atlas::BrowserRow>>();
        std::string error;
        atlas::PosixLister lister;
        if (path.empty()) {
            *rows = roots;
        } else {
            bool at_top = false;
            for (const atlas::BrowserRow &r : roots) at_top = at_top || r.path == path;
            *rows = atlas::folder_browser_rows(lister, path, at_top, &error);
        }
        return [this, req, path, rows, error] {
            if (req != gpx_req_ || sub_ != Sub::FolderBrowser || !list_) return;
            folder_rows_ = std::move(*rows);
            std::vector<ListRow> lrows;
            if (path.empty()) lrows.push_back(ListRow::section(atlas::txt::kExpWhere));
            else {
                const cp0_ui_list_layout_t &ll = list_->layout();
                const int chars = std::max(12, (ll.w - 2 * ll.inset) * 100 / std::max(1, ll.text_px * 58));
                lrows.push_back(ListRow::item(atlas::ellipsize_middle(atlas::path_display(path, home_), chars), "", ValueTone::Muted, -1, RowAffordance::Info));
            }
            if (!error.empty()) lrows.push_back(ListRow::item(error, "", ValueTone::Bad, -1, RowAffordance::Info));
            const int first = static_cast<int>(lrows.size());
            for (std::size_t i = 0; i < folder_rows_.size(); ++i) lrows.push_back(browse_row(folder_rows_[i], static_cast<std::intptr_t>(i)));
            drop_cut_values(list_->layout(), lrows);
            list_->reset_rows(lrows, first);
        };
    });
}

void AtlasApp::folder_browser_activate(std::intptr_t id)
{
    if (dialog_ || id < 0 || id >= static_cast<std::intptr_t>(folder_rows_.size())) return;
    const atlas::BrowserRow r = folder_rows_[static_cast<std::size_t>(id)];
    switch (r.kind) {
    case atlas::RowKind::Root:
    case atlas::RowKind::Folder: open_folder_browser(r.path); break;
    case atlas::RowKind::Up:
        if (r.path.empty()) open_folder_browser("");
        else open_folder_browser(r.path);
        break;
    case atlas::RowKind::ImportFolder:
        export_dir_ = r.path;
        export_return();
        break;
    default: break;
    }
}

} // namespace atlasui
