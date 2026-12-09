/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, GPX tracks: the track page (0.6.0, phase B), as the place page is built: a head (the name, up to two lines, and the date), the card of numbers as
 * information rows (grey, no marker of action), then the actions: Show on map, Zoom to track, Rename, Export, Delete (asks first). Rename selects the old name
 * (ask_text_dialog with select_all, as in Places); Delete shows what goes and keeps one backup (last-deleted.gpx.bak). The numbers are core/tracks_page.*.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "format.hpp"
#include "places_text.hpp"

#include "cp0_map_widget.h"
#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>

namespace atlasui {

namespace {

using cp0::ui::ButtonRole;
using cp0::ui::ListRow;
using cp0::ui::RowAffordance;
using cp0::ui::ValueTone;

constexpr std::intptr_t kInfoRow = -3;
enum : std::intptr_t { kTpShow = 1, kTpZoom, kTpRename, kTpExport, kTpDelete };

} // namespace

void AtlasApp::open_track(const std::string &id)
{
    if (!tracks_ok() || !trk_.store->find(id)) return;
    if (tdlg_) close_text_dialog();
    if (dialog_) close_dialog();
    close_sheet();
    clear_page_objects();
    lv_obj_add_flag(map_box_, LV_OBJ_FLAG_HIDDEN);
    sub_ = Sub::Track;
    trk_.page_id = id;
    trk_.list_sel_id = id;
    show_tabs(false);
    set_title();
    nav_ms_ = mono_ms();
    build_track_page();
}

void AtlasApp::build_track_page()
{
    using namespace atlas;
    const TrackInfo *t = trk_.store ? trk_.store->find(trk_.page_id) : nullptr;
    if (!t) return;
    const int x = layout_.roller_x, w = layout_.roller_w, inset = space_m_;
    const lv_font_t *name_font = fonts_ ? fonts_->label(body_px_ + 2) : cp0_ui_font_px(body_px_ + 2);
    const int name_lh = lv_font_get_line_height(name_font);
    const bool shown = track_is_shown(t->id);

    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, x, body_y_);
    lv_obj_set_size(page_box_, w, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(page_box_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page_box_, 2, 0);
    lv_obj_set_style_pad_top(page_box_, space_s_, 0);
    lv_obj_set_style_pad_bottom(page_box_, space_s_, 0);
    lv_obj_set_style_pad_hor(page_box_, inset, 0);
    const int tw = w - 2 * inset;

    const std::string head = std::string(shown ? txt::kMarkOn : txt::kMarkOff) + t->name;
    lv_obj_t *name = lv_label_create(page_box_);
    lv_obj_set_style_text_font(name, name_font, 0);
    lv_obj_set_style_text_color(name, lv_color_hex(pal::kText), 0);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(name, tw, 2 * name_lh);   /* at most two lines, then dots */
    lv_obj_remove_flag(name, LV_OBJ_FLAG_SCROLLABLE);
    lv_label_set_text(name, head.c_str());
    {
        lv_point_t sz{0, 0};
        lv_text_get_size(&sz, head.c_str(), name_font, 0, 0, tw, LV_TEXT_FLAG_NONE);
        lv_obj_set_height(name, std::min<int>(2 * name_lh, std::max<int>(name_lh, sz.y)));
    }
    const std::string sub = trk_sub_line(*t);
    if (!sub.empty()) {
        lv_obj_t *s = make_label(page_box_, caption_px_ + 2, pal::kMuted, false);
        lv_label_set_long_mode(s, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(s, tw);
        lv_label_set_text(s, sub.c_str());
    }
    if (!t->has_ele) {
        lv_obj_t *n = make_label(page_box_, caption_px_, pal::kWarn, true);
        lv_obj_set_width(n, tw);
        lv_label_set_text(n, txt::kNoEleNote);
    }
    lv_obj_update_layout(page_box_);
    list_top_ = body_y_ + lv_obj_get_height(page_box_);

    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { track_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    make_list_below(std::move(ev));
    const cp0_ui_list_layout_t ll = list_->layout();
    std::vector<ListRow> rows;
    for (const StatRow &r : trk_stat_rows(*t, settings_.units)) rows.push_back(ListRow::item(r.name, fit_value(ll, r.name, r.value), ValueTone::Muted, kInfoRow, RowAffordance::Info));
    rows.push_back(ListRow::item(txt::kStatFile, fit_value(ll, txt::kStatFile, trk_file_name(t->id)), ValueTone::Muted, kInfoRow, RowAffordance::Info));
    const int first_action = static_cast<int>(rows.size());
    rows.push_back(ListRow::item(shown ? txt::kActHideMap : txt::kActShowMap, shown ? txt::kShown : txt::kHidden, ValueTone::Muted, kTpShow, RowAffordance::Action));
    rows.push_back(ListRow::item(txt::kActZoom, "", ValueTone::Normal, kTpZoom, RowAffordance::Action));
    rows.push_back(ListRow::item(txt::kActRename, "", ValueTone::Normal, kTpRename, RowAffordance::Open));
    rows.push_back(ListRow::item(txt::kActExport, "GPX", ValueTone::Muted, kTpExport, RowAffordance::Open));
    rows.push_back(ListRow::item(txt::kActDelete, txt::kActAsks, ValueTone::Bad, kTpDelete, RowAffordance::Action));
    drop_cut_values(ll, rows);
    list_->reset_rows(rows, first_action);   /* the highlight starts on the first action: Up reaches the numbers */
    focus(list_->focus_object());
}

void AtlasApp::track_activate(std::intptr_t id)
{
    if (dialog_ || tdlg_ || sheet_) return;
    switch (id) {
    case kTpShow: {
        const int sel = list_ ? list_->selected() : 0;
        toggle_track_shown(trk_.page_id);
        clear_page_objects();
        build_track_page();
        if (list_) list_->select(sel, false);
        break;
    }
    case kTpZoom: zoom_to_track(trk_.page_id); break;
    case kTpRename: ask_track_rename(trk_.page_id); break;
    case kTpExport: open_export_tracks(Origin::TrackPage, trk_.page_id, false); break;
    case kTpDelete: confirm_track_delete(trk_.page_id); break;
    default: break;
    }
}

void AtlasApp::track_page_back()
{
    open_tracks(true);
}

void AtlasApp::zoom_to_track(const std::string &id)
{
    const atlas::TrackInfo *t = trk_.store ? trk_.store->find(id) : nullptr;
    if (!t) return;
    if (!t->has_box) {
        notice(atlas::txt::kNoticeCannotShow, true);
        return;
    }
    atlas::Box b = t->box;
    const double dlat = std::max(0.0005, (b.north - b.south) * 0.12), dlon = std::max(0.0005, (b.east - b.west) * 0.12);   /* a margin: the line is not on the edge */
    b.north = std::min(atlas::kMaxLat, b.north + dlat);
    b.south = std::max(-atlas::kMaxLat, b.south - dlat);
    b.east += dlon;
    b.west -= dlon;
    if (follow_.on()) set_follow(false);
    if (!track_is_shown(id)) set_track_shown(id, true);
    set_tab(Tab::Map);
    if (!map_) return;
    int zmin = 0, zmax = 18;
    cp0_map_get_zoom_range(map_, &zmin, &zmax);
    const atlas::Fit f = atlas::fit_box(b, w_, view_h_, cp0_map_get_scale(map_), zmin, std::min(zmax, 18));
    cp0_map_set_zoom(map_, f.zoom);
    set_visible_center(f.lat, f.lon);
    if (gps_layer_) lv_obj_invalidate(gps_layer_);
}

void AtlasApp::ask_track_rename(const std::string &id)
{
    const atlas::TrackInfo *t = trk_.store ? trk_.store->find(id) : nullptr;
    if (!t || dialog_ || tdlg_ || trk_.busy) return;
    tdlg_plain_ = true;   /* a track's name has nothing to do with the T114's 24 bytes */
    ask_text_dialog(atlas::txt::kTrkRenameTitle, {}, t->name, true, atlas::txt::kTrkRenameHint, atlas::txt::kSave, [this, id](const std::string &text) -> std::string {
        if (atlas::clean_name(text).empty()) return atlas::txt::kNameNeeded;
        const atlas::TrackResult r = trk_.store->rename(id, text);
        if (r != atlas::TrackResult::Ok) return atlas::txt::kNoticeReadOnly;
        notice(atlas::txt::kNoticeRenamed);
        trk_.list_sel_id = id;
        tracks_changed();
        if (sub_ == Sub::Track) {
            const int sel = list_ ? list_->selected() : 0;
            clear_page_objects();
            build_track_page();
            if (list_) list_->select(sel, false);
        }
        return "";
    });
}

void AtlasApp::confirm_track_delete(const std::string &id)
{
    const atlas::TrackInfo *t = trk_.store ? trk_.store->find(id) : nullptr;
    if (!t || dialog_ || tdlg_ || trk_.busy) return;
    const std::string title = atlas::utf8_chars(t->name) > 22 ? std::string("Delete this track?") : "Delete " + t->name + "?";
    std::vector<std::string> lines;
    lines.push_back(t->name);
    lines.push_back(atlas::trk_summary(*t, settings_.units, h_ >= 400) + ".");
    lines.push_back(atlas::txt::kTrkDeleteText2);
    choice_dialog(title, lines,
                  {{atlas::txt::kCancel, ButtonRole::Primary},
                   {demo_ ? std::string(atlas::txt::kActDelete) + " " : std::string(atlas::txt::kActDelete), ButtonRole::Destructive}},
                  {nullptr, [this, id] { delete_track(id); }}, 0, 0);
}

void AtlasApp::delete_track(const std::string &id)
{
    const atlas::TrackInfo *t = trk_.store ? trk_.store->find(id) : nullptr;
    if (!t || trk_.busy) return;
    const std::string name = t->name;
    const atlas::TrackResult r = trk_.store->remove(id);
    if (r != atlas::TrackResult::Ok) {
        notice(atlas::txt::kNoticeReadOnly, true);
        return;
    }
    log_line("track deleted (%d left)", trk_.store->size());
    notice(atlas::name_notice(name, atlas::txt::kNoticeTrkDeleted, 22));
    trk_.shown.erase(id);
    if (trk_.list_sel_id == id) trk_.list_sel_id.clear();
    tracks_changed();
    if (sub_ == Sub::Track) track_page_back();
}

} // namespace atlasui
