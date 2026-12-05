/*
 * SPDX-License-Identifier: MIT
 *
 * VHS UI: the Settings page (see settings_page.hpp).
 */
#include "settings_page.hpp"

#include "app.hpp"
#include "list_text.hpp"
#include "theme.hpp"

#include "cp0_ui_list.h"
#include "cp0_ui_metrics_lvgl.h"

#include "cp0_font_service.hpp"

#include <algorithm>

namespace vhs {
namespace ui {
namespace {

/* The toolkit list draws in its own faces (cp0_ui_list_widget.cpp: Montserrat Medium, the selected row's label Bold), wider than the builtin
 * Montserrat the other pages use; the fits of this page measure with them. */
int list_text_w(const std::string &t, int px, bool bold)
{
    const lv_font_t *f = cp0_fonts().get(bold ? "Montserrat-Bold.ttf" : "Montserrat-Medium.ttf", static_cast<uint16_t>(px));
    lv_point_t sz{0, 0};
    if (f && !t.empty()) lv_text_get_size(&sz, t.c_str(), f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

/* the label's width in the face the list draws it in: Medium unselected, Bold selected; the wider */
int label_w(const std::string &t, int px)
{
    return std::max(list_text_w(t, px, false), list_text_w(t, px, true));
}

/* the least a value is allowed (dots included) before its label gives way: six of its em (a short value, "Changed", "Automatic", is
 * kept whole; a long one is cut to this much) */
int min_value_w(int value_px)
{
    return value_px * 6;
}

} // namespace

SettingsPage::SettingsPage(lv_obj_t *root, const CaptureLayout &geo, const Rect &toast, int toast_px,
                           std::function<void(const std::string &)> activate, std::function<void()> back)
    : activate_(std::move(activate)), back_(std::move(back)), square_(geo.square)
{
    root_ = lv_obj_create(root);
    lv_obj_remove_style_all(root_);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(root_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(root_, 0, 0);
    lv_obj_set_size(root_, LV_PCT(100), LV_PCT(100));
    panel_ = lv_obj_create(root_);
    lv_obj_remove_style_all(panel_);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(panel_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(panel_, geo.panel.x, geo.panel.y);
    lv_obj_set_size(panel_, geo.panel.w, geo.panel.h);
    lv_obj_set_style_bg_color(panel_, lv_color_hex(col::kPanel), 0);
    lv_obj_set_style_bg_opa(panel_, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(panel_, geo.panel_radius, 0);
    /* the toolkit's list inside the panel, in its comfortable density like every list row of the app (owner, 2026-12-04, "Comfortable
     * everywhere": ROW high rows, the label text_px, the value value_px, the head section_px, the same px as the Format, Camera
     * controls, Power line, Sound input and Microphone pages; the list scrolls where the rows do not fit); its tap rule: a tap
     * selects a row, a tap on the selected row opens it */
    cp0_ui_list_layout_t lay;
    const ListText txt = list_text_now();
    const int inset = geo.square ? std::max(1, static_cast<int>(geo.k * 8 + 0.5)) : static_cast<int>(4 * geo.u);
    int hint_h = 0;
    if (geo.square) hint_h = std::max(static_cast<int>(geo.k * 36 + 0.5), line_of(txt.small_px) + 4);
    cp0_ui_list_layout(cp0_ui_metrics_get(), CP0_UI_LIST_COMFORTABLE, geo.panel.x + inset, geo.panel.y + inset,
                       geo.panel.w - 2 * inset, geo.panel.h - 2 * inset - hint_h, &lay);
    {
        /* The toolkit's list draws every label at one size (layout.text_px) and never cuts a value, only the label (dots). D-18: a label
         * is never cut while a value is shown, so the value gives way first (to_rows cuts it) and only when the label would not be
         * whole beside a value of a minimal width (six times the value size, or the whole value when it is shorter) is the label
         * made smaller, once for the whole page and never below the value size. Every label is measured in the face the list draws it
         * in, the unselected one (Medium) and the selected one (Bold), the wider counts. The labels and typical values of settings_rows(). */
        struct Probe {
            const char *label, *value;
        };
        static const Probe probes[] = {{"Smaller files available", "H.264"}, {"Camera", "UGREEN FineCam 1080P CM969"}, {"Camera controls", "Changed"},
                                       {"Folder", "~/VHS"}, {"Name prefix", "scene"}, {"Photo", "Instant"}, {"Photo size", "1920x1080"},
                                       {"Format", "MJPEG 720p"}, {"Self-timer", "10 s"}, {"Split long scenes", "at 4 GiB"},
                                       {"Sound input", "Camera microphone"}, {"Microphone", "Changed"}, {"Playback output", "Automatic"},
                                       {"Convert to", "Small (H.264) 720p"}, {"Only while charging", "Off"}};
        auto fits = [&](int px) {
            const int inner = lay.w - 2 * lay.inset - cp0_ui_list_trail_w(&lay, CP0_UI_LIST_AFFORDANCE_EDIT);
            for (const Probe &p : probes) {
                const int vw = std::min(list_text_w(p.value, lay.value_px, false), min_value_w(lay.value_px));
                if (label_w(p.label, px) + (vw > 0 ? lay.gap + vw : 0) > inner) return false;
            }
            return true;
        };
        int px = lay.text_px;
        while (px > txt.label_floor() && !fits(px)) --px;
        lay.text_px = px;
        if (!fits(px)) { /* still too wide at the value size (a large type on a narrow panel): the insets and the gap give way */
            lay.inset = std::min(lay.inset, std::max(6, lay.inset / 3));
            lay.gap = std::min(lay.gap, std::max(6, lay.gap / 2));
        }
    }
    cp0::ui::CompactListEvents ev;
    ev.activate = [this](int index, std::intptr_t) {
        const std::vector<SettingsItem> &items = picker_ ? choices_ : rows_;
        const int i = index - 1; /* row 0 is the head */
        if (i < 0 || i >= static_cast<int>(items.size())) return;
        if (!picker_) main_selected_ = index;
        if (activate_) activate_(items[static_cast<std::size_t>(i)].id);
    };
    ev.back = [this] {
        if (picker_) close_picker();
        else if (back_) back_();
    };
    list_ = std::make_unique<cp0::ui::CompactList>(root_, lay, ev);
    if (geo.square) {
        /* the hint line at the panel's bottom: the CAPTION size, 14 px at least */
        lv_obj_t *h = lv_label_create(root_);
        lv_obj_remove_flag(h, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_font(h, cp0_ui_font_px(txt.small_px), 0);
        lv_obj_set_style_text_color(h, lv_color_hex(col::kStatus), 0);
        lv_label_set_text(h, "Tap a row to select it, tap again to change it");
        lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_width(h, geo.panel.w - 2 * inset - 2 * static_cast<int>(geo.k * 6 + 0.5));
        lv_obj_set_pos(h, geo.panel.x + inset + static_cast<int>(geo.k * 6 + 0.5),
                       geo.panel.bottom() - inset - hint_h + (hint_h - line_of(txt.small_px)) / 2);
    }
    toast_ = std::make_unique<Toast>(root_, toast, toast_px, nullptr);
    lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
}

SettingsPage::~SettingsPage() = default;

std::vector<cp0::ui::ListRow> SettingsPage::to_rows(const std::string &head, const std::vector<SettingsItem> &items, bool picker) const
{
    std::vector<cp0::ui::ListRow> out;
    out.push_back(cp0::ui::ListRow::section(square_ && !picker ? std::string("Settings") : head));
    for (const SettingsItem &it : items) {
        /* the canvas: a row's value grey, then the chevron (Edit: changed through a pick list or the text box); the
         * Playback output row without one (Info's look); a pick list's choices: Vinyl's dots (the chosen one blue) */
        cp0::ui::RowAffordance a = it.chevron ? cp0::ui::RowAffordance::Edit : cp0::ui::RowAffordance::Info;
        cp0::ui::ValueTone tone = it.warn ? cp0::ui::ValueTone::Warn : cp0::ui::ValueTone::Muted;
        if (picker) {
            a = it.chosen ? cp0::ui::RowAffordance::ActionRunning : cp0::ui::RowAffordance::Action;
            tone = it.dimmed ? cp0::ui::ValueTone::Muted : cp0::ui::ValueTone::Normal;
        }
        std::string value = it.value;
        {
            /* the toolkit never cuts a value, so a long one (the camera's "UGREEN FineCam 1080P CM969") took the whole row and
             * cut its label to "C...": the value is cut with dots to leave the label whole (D-18) */
            const cp0_ui_list_layout_t &lay = list_->layout();
            auto width = [](int px, const std::string &t, bool bold) { return list_text_w(t, px, bold); };
            const int trail = cp0_ui_list_trail_w(&lay, static_cast<cp0_ui_list_affordance_t>(a));
            const int lw = label_w(it.label, lay.text_px); /* the wider of the selected (bold) and the unselected face */
            const int inner = lay.w - 2 * lay.inset - trail;
            const int room = inner - lay.gap - lw; /* what the label leaves the value: the value is cut to it, never the label */
            if (it.warn && !value.empty() && width(lay.value_px, value, false) > room) {
                value.clear(); /* the hint row's "H.264" gives way to its own label on a narrow panel (320x480) */
            }
            if (!value.empty() && width(lay.value_px, value, false) > room) {
                while (value.size() > 1 && width(lay.value_px, value + "...", false) > room) {
                    std::size_t cut = value.size() - 1;
                    while (cut > 0 && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80) --cut; /* a whole UTF-8 character */
                    value.resize(cut);
                }
                value += "...";
                if (width(lay.value_px, value, false) > room) value.clear(); /* not even a character and the dots: no value, the label whole */
            }
        }
        out.push_back(cp0::ui::ListRow::item(it.label, value, tone, 0, a));
    }
    return out;
}

void SettingsPage::show(bool on)
{
    if (on) lv_obj_remove_flag(root_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(root_, LV_OBJ_FLAG_HIDDEN);
    list_->set_hidden(!on);
    lv_group_t *g = cdk::input_group();
    if (g) {
        if (on) {
            lv_group_add_obj(g, list_->focus_object());
            lv_group_focus_obj(list_->focus_object());
        } else {
            lv_group_remove_obj(list_->focus_object());
        }
    }
}

void SettingsPage::set_rows(const std::vector<SettingsItem> &rows)
{
    rows_ = rows;
    if (!picker_) list_->set_rows(to_rows(kSettingsHead, rows_, false));
}

void SettingsPage::open_picker(const std::string &head, const std::vector<SettingsItem> &choices)
{
    choices_ = choices;
    picker_ = true;
    int sel = 1;
    for (std::size_t i = 0; i < choices_.size(); ++i)
        if (choices_[i].chosen) sel = static_cast<int>(i) + 1;
    list_->reset_rows(to_rows(head, choices_, true), sel);
}

void SettingsPage::close_picker()
{
    if (!picker_) return;
    picker_ = false;
    list_->reset_rows(to_rows(kSettingsHead, rows_, false), main_selected_);
}

void SettingsPage::set_notice(const Notice &n)
{
    toast_->set(n);
}

lv_obj_t *SettingsPage::focus_object() const
{
    return list_->focus_object();
}

} // namespace ui
} // namespace vhs
