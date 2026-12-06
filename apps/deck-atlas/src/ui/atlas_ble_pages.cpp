/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the two pages of the Bluetooth GPS under Settings > GPS receiver (see atlas_app.hpp):
 *   GPS source        Auto, USB, Bluetooth, the chosen one "In use", a line under the list on what Auto does.
 *   Choose device     the devices the launcher paired that send a position (the Location and Navigation service), None as the
 *                     last row, a tick on the chosen one; under the list a text on what to do (pair in the launcher). No scan
 *                     is ever started here: the list is what BlueZ already knows. The first time the page opens, one dialog
 *                     says how it works.
 * Choosing a device only remembers it (settings.conf): Atlas never pairs, trusts or removes a device.
 */
#include "atlas_app.hpp"
#include "atlas_util.hpp"

#include "ble_choose.hpp"
#include "format.hpp"

#include "cp0_ui_metrics_lvgl.h"

#include <algorithm>

namespace atlasui {

namespace {

/* the mark of the chosen row: the list font has no tick glyph, so it is a word */
const char *const kUse = "In use";

} // namespace

/* The wrapped text under a list: a plain container over the page's body (no touch), the heading in the body size and the
 * text in the caption size, amber for a warning, at y below the body's top. */
void AtlasApp::set_page_note(const std::string &head_text, const std::string &text, bool warn, int y)
{
    if (page_box_) lv_obj_delete(page_box_);
    note_ = nullptr;
    page_box_ = lv_obj_create(page_->root());
    plain(page_box_);
    lv_obj_set_pos(page_box_, 0, body_y_);
    lv_obj_set_size(page_box_, w_, h_ - body_y_);
    const int x = layout_.roller_x + (list_ ? list_->layout().inset : space_m_);
    const int w = layout_.roller_w - 2 * (list_ ? list_->layout().inset : space_m_);
    int ty = y;
    if (!head_text.empty()) {
        lv_obj_t *h = make_label(page_box_, body_px_, warn ? pal::kWarn : pal::kText, true);
        lv_label_set_text(h, head_text.c_str());
        lv_obj_set_width(h, w);
        lv_obj_set_pos(h, x, ty);
        lv_obj_update_layout(h);
        ty += lv_obj_get_height(h) + 2;
    }
    lv_obj_t *t = make_label(page_box_, caption_px_, warn ? pal::kWarn : pal::kMuted, true);
    lv_label_set_text(t, text.c_str());
    lv_obj_set_width(t, w);
    lv_obj_set_pos(t, x, ty);
    note_ = t;
}

/* ------------------------------------------------------------------------------------------------ Position source */

namespace {
std::vector<cp0::ui::ListRow> source_rows(atlas::GpsSourceMode current)
{
    std::vector<cp0::ui::ListRow> r;
    const atlas::GpsSourceMode modes[3] = {atlas::GpsSourceMode::Auto, atlas::GpsSourceMode::Usb, atlas::GpsSourceMode::Ble};
    for (int i = 0; i < 3; ++i)
        r.push_back(cp0::ui::ListRow::item(atlas::gps_source_label(modes[i]), current == modes[i] ? kUse : "", cp0::ui::ValueTone::Ok, i, cp0::ui::RowAffordance::Action));
    return r;
}
} // namespace

void AtlasApp::open_position_source()
{
    if (list_) settings_sel_ = list_->selected();
    clear_page_objects();
    sub_ = Sub::PositionSource;
    source_note_row_ = -1;
    show_tabs(false);
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { source_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    /* the line under the list describes the highlighted row: it follows the keys and the touch (the list says when the highlight moved) */
    ev.selected = [this](int index) {
        post([this, index] {
            if (sub_ != Sub::PositionSource || !list_ || index < 0) return;
            update_source_note(index);
        });
    };
    /* the list is as high as its three rows: the line under it comes below */
    cp0_ui_list_layout_t ll{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, body_y_, layout_.roller_w, std::max(1, h_ - body_y_), &ll);
    const int list_h = ll.row_h * 3;
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, body_y_, layout_.roller_w, list_h, &ll);
    list_ = std::make_unique<cp0::ui::CompactList>(page_->root(), ll, std::move(ev));
    focus(list_->focus_object());
    const int sel = settings_.gps_source == atlas::GpsSourceMode::Usb ? 1 : settings_.gps_source == atlas::GpsSourceMode::Ble ? 2 : 0;
    list_->reset_rows(source_rows(settings_.gps_source), sel);
    set_title();
    source_note_y_ = list_h + space_m_;
    update_source_note(sel);
}

/* The description of the row `index` (0 Auto, 1 USB, 2 Bluetooth), drawn again only when it is another one. */
void AtlasApp::update_source_note(int index)
{
    const int row = std::clamp(index, 0, 2);
    if (row == source_note_row_ && note_) return;
    source_note_row_ = row;
    const atlas::SourceDescription d = atlas::gps_source_description(atlas::gps_source_at(row));
    set_page_note(d.head, d.text, false, source_note_y_);
}

void AtlasApp::source_activate(std::intptr_t id)
{
    if (id < 0 || id > 2) return;
    settings_.gps_source = id == 1 ? atlas::GpsSourceMode::Usb : id == 2 ? atlas::GpsSourceMode::Ble : atlas::GpsSourceMode::Auto;
    gps_apply_settings();
    save_settings();
    log_line("position source: %s", atlas::gps_source_key(settings_.gps_source));
    if (list_) list_->set_rows(source_rows(settings_.gps_source));
}

/* ------------------------------------------------------------------------------------------------ Bluetooth GPS */

namespace {

const char *const kHintText =
    "Atlas uses a GPS that is already paired in the launcher (Settings > Bluetooth). It only listens: it never changes the GPS. "
    "A Bluetooth GPS talks to one device at a time, so disconnect it from your phone first.";

} // namespace

void AtlasApp::refresh_ble_choose(bool force)
{
    if (sub_ != Sub::BleChoose || !ble_ || dialog_) return;   /* a dialog is up: the page under it waits (it would be drawn over it) */
    static std::int64_t last = 0;
    const std::int64_t now = mono_ms();
    if (!force && now - last < 400) return;
    last = now;
    ble_->ensure_started();
    const atlas::ChooseModel m = atlas::choose_model(ble_->snapshot(), settings_, ble_->link() == atlas::BleLink::NotPaired);
    std::vector<cp0::ui::ListRow> rows;
    rows.push_back(cp0::ui::ListRow::section(atlas::kChooseSection));
    for (std::size_t i = 0; i < m.rows.size(); ++i) {
        const atlas::ChooseRow &r = m.rows[i];
        const cp0::ui::ValueTone tone = r.tone == atlas::ChooseRow::Tone::Ok     ? cp0::ui::ValueTone::Ok
                                        : r.tone == atlas::ChooseRow::Tone::Warn ? cp0::ui::ValueTone::Warn
                                        : r.tone == atlas::ChooseRow::Tone::Muted ? cp0::ui::ValueTone::Muted
                                                                                  : cp0::ui::ValueTone::Normal;
        /* a choice: the white dot of a row that acts (as "Map shows"), the chosen one says "In use" */
        rows.push_back(cp0::ui::ListRow::item(r.label, r.value, tone, static_cast<std::intptr_t>(i), cp0::ui::RowAffordance::Action));
    }
    const int items = static_cast<int>(m.rows.size());
    if (!force && m.sig == ble_rows_sig_ && list_) return;
    ble_rows_sig_ = m.sig;
    ble_ids_ = m.ids;
    ble_names_ = m.names;
    int sel = list_ ? list_->selected() : -1;
    if (sel < 0) {
        sel = 1;
        for (std::size_t i = 0; i < m.ids.size(); ++i)
            if (!settings_.gps_ble.empty() && m.ids[i] == settings_.gps_ble) sel = static_cast<int>(i) + 1;
    }
    sel = std::min(sel, std::max(1, items));
    /* rebuild: the list is as high as its rows, the text comes under it (what does not fit scrolls) */
    list_.reset();
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int, std::intptr_t id) { post([this, id] { ble_choose_activate(id); }); };
    ev.back = [this] { post([this] { back(); }); };
    cp0_ui_list_layout_t ll{};
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, body_y_, layout_.roller_w, std::max(1, h_ - body_y_), &ll);
    const int content = ll.section_h + items * ll.row_h;
    int note_h = 0;
    if (!m.text.empty()) {
        const lv_font_t *bf = cp0_ui_font_px(body_px_), *cf = cp0_ui_font_px(caption_px_);
        lv_point_t p{0, 0};
        lv_text_get_size(&p, m.text.c_str(), cf, 0, 0, layout_.roller_w - 2 * ll.inset, LV_TEXT_FLAG_NONE);
        note_h = static_cast<int>(p.y) + (m.head.empty() ? 0 : lv_font_get_line_height(bf) + 2) + space_m_;
    }
    const int avail = h_ - body_y_;
    const int list_h = std::max(ll.section_h + ll.row_h, std::min(content, avail - note_h));
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, layout_.roller_x, body_y_, layout_.roller_w, list_h, &ll);
    list_ = std::make_unique<cp0::ui::CompactList>(page_->root(), ll, std::move(ev));
    focus(list_->focus_object());
    list_->reset_rows(rows, items > 0 ? sel : 0);
    if (!m.text.empty()) set_page_note(m.head, m.text, m.warn, (items > 0 ? list_h : ll.section_h) + space_s_);
    else if (page_box_) {
        lv_obj_delete(page_box_);
        page_box_ = nullptr;
        note_ = nullptr;
    }
}

void AtlasApp::open_ble_choose()
{
    if (list_) settings_sel_ = list_->selected();
    clear_page_objects();
    sub_ = Sub::BleChoose;
    show_tabs(false);
    set_title();
    if (ble_) ble_->ensure_started();
    ble_rows_sig_.clear();
    refresh_ble_choose(true);
    first_use_hint();
}

void AtlasApp::first_use_hint()
{
    if (settings_.ble_hint) return;
    settings_.ble_hint = true;
    save_settings();
    message("Bluetooth GPS", kHintText);
    if (page_box_) lv_obj_add_flag(page_box_, LV_OBJ_FLAG_HIDDEN);   /* the text under the list waits behind the dialog */
}

void AtlasApp::ble_choose_activate(std::intptr_t id)
{
    if (sub_ != Sub::BleChoose || id < 0 || id >= static_cast<std::intptr_t>(ble_ids_.size())) return;
    const std::string addr = ble_ids_[static_cast<std::size_t>(id)];
    const std::string name = ble_names_[static_cast<std::size_t>(id)];
    settings_.gps_ble = addr;
    settings_.gps_ble_name = name;
    log_line("bluetooth GPS: %s", addr.empty() ? "none" : "chosen");
    gps_apply_settings();
    save_settings();
    if (!addr.empty() && settings_.gps && settings_.gps_source != atlas::GpsSourceMode::Usb)
        show_notices({atlas::make_notice(atlas::NoticeKind::Connecting, name)});
    refresh_ble_choose(true);
}

} // namespace atlasui
