/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the Camera controls pages of VhsApp (canvas CC9A4LBJQ4cg8HmTc5kxjq, boards 2, 3a, 3b): the list (Settings > Camera
 * controls), the numeric edit page of Exposure, White balance and Zoom, and the Power line pick list. The camera stays open on these
 * pages only (the Settings page releases it), so a change is seen at once; every step is applied and saved at once.
 * 0.6.0 (P3c, boards I and J of "VHS 0.6.0: time-lapse and camera controls"): every other control the camera has, between Zoom and
 * Power line: a number opens the same edit page (a minus and a plus of its step, the range with the camera default, Auto when the
 * camera has the switch that governs it, Default), a menu the same pick list as Power line, a switch flips in the list.
 *
 * Keys. List and pick list: Up / Down move, Enter / Right / Space act, Left / Esc back. Edit page: - and Left a step down, + (=) and
 * Right a step up, Down and Up a big step, A the Auto switch (white balance), D Default, Esc back; Tab / Shift+Tab move a key focus
 * over the step buttons, the number, Auto and Default (off the number the arrows move it, Enter / Space press). A control that is greyed
 * (Auto on) takes no step. Touch: the rows, the buttons, the Auto row and Default are TARGET high at least.
 */
#include "vhs_app.hpp"

#include "cp0_ui_metrics_lvgl.h"
#include "cp0_ui_roller.h"
#include "input_keys.h"
#include "keyboard_input.h"

#include <cstdio>
#include <cstdlib>

namespace vhs {
namespace ui {

bool VhsApp::camera_view() const
{
    return view_ == View::Controls || view_ == View::ControlEdit || view_ == View::PowerPick;
}

void VhsApp::later(std::function<void()> fn)
{
    struct Job {
        std::function<void()> fn;
    };
    auto *j = new Job{std::move(fn)};
    guard_ = true;
    lv_timer_create(
        [](lv_timer_t *t) {
            auto *job = static_cast<Job *>(lv_timer_get_user_data(t));
            lv_timer_delete(t);
            job->fn();
            delete job;
        },
        120, j);
    lv_timer_create(
        [](lv_timer_t *t) {
            static_cast<VhsApp *>(lv_timer_get_user_data(t))->guard_ = false;
            lv_timer_delete(t);
        },
        240, this);
}

std::vector<PageRow> VhsApp::controls_rows() const
{
    std::vector<PageRow> rows;
    PageRow sec;
    sec.kind = PageRow::Section;
    sec.id = "sec";
    sec.label = "Saved for this camera";
    rows.push_back(sec);
    for (const Controller::ControlRow &r : ctl_->control_rows()) {
        PageRow it;
        it.kind = PageRow::Item;
        it.id = "c" + std::to_string(static_cast<int>(r.id));
        it.label = r.label;
        it.value = r.value;
        it.mark = PageRow::Chevron;
        it.dimmed = false;
        if (r.cid) { /* 0.6.0: the other controls: a number or a menu opens its page (value and chevron), a switch flips in the list */
            char hex[16];
            std::snprintf(hex, sizeof hex, "x%08x", static_cast<unsigned>(r.cid));
            it.id = hex;
            it.dimmed = r.dimmed;
            if (r.kind == ExtraKind::Switch) {
                it.kind = PageRow::Switch;
                it.value.clear();
                it.on = r.on;
            }
        }
        rows.push_back(it);
    }
    PageRow reset;
    reset.kind = PageRow::Item;
    reset.id = "reset";
    reset.label = "Reset";
    reset.mark = PageRow::Dot; /* it acts at once: the white dot (owner's row rule) */
    rows.push_back(reset);
    return rows;
}

void VhsApp::open_controls()
{
    if (view_ != View::Settings || !ctl_->controls_available()) return;
    settings_->show(false);
    view_ = View::Controls;
    ctl_->start(); /* the camera is open on the controls pages only: the effect is seen at once */
    controls_->set_rows(controls_rows());
    controls_->show(true);
    page_->set_title({"Controls"});
    guard_ = true;
    later([] {}); /* the key that opened the page does nothing on it */
    controls_debug();
    std::fprintf(stderr, "[vhs] controls: page opened (%zu rows)\n", controls_->rows().size());
}

void VhsApp::controls_debug()
{
    if (!std::getenv("VHS_FAKE") || !std::getenv("VHS_DEBUG_EDIT")) return;
    bool any = ctl_dbg_ != nullptr;
    for (const PageRow &r : controls_->rows()) any = any || r.kind == PageRow::Switch || r.dimmed;
    if (!any) return; /* the 0.4.0 lists (the four controls) stay as they were */
    if (!ctl_dbg_) {
        /* one pixel in the panel's last corner: the harness finds its text, nothing on the page is covered */
        ctl_dbg_ = lv_label_create(controls_->root());
        lv_obj_remove_flag(ctl_dbg_, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_style_text_color(ctl_dbg_, lv_color_hex(0x808080), 0);
        lv_obj_set_style_text_font(ctl_dbg_, cp0_ui_font_px(10), 0);
        lv_label_set_long_mode(ctl_dbg_, LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_size(ctl_dbg_, 1, 1);
        lv_obj_set_pos(ctl_dbg_, fgeo_.panel.x + fgeo_.panel.w - 1, fgeo_.panel.y + fgeo_.panel.h - 1);
    }
    /* what the harness cannot read from pixels: each switch row's state and the dimmed rows */
    std::string t = "switches";
    for (const PageRow &r : controls_->rows())
        if (r.kind == PageRow::Switch) t += " " + r.label + (r.on ? " on" : " off");
    t += " - dimmed";
    for (const PageRow &r : controls_->rows())
        if (r.dimmed) t += " " + r.label;
    if (t != ctl_dbg_text_) {
        ctl_dbg_text_ = t;
        lv_label_set_text(ctl_dbg_, t.c_str());
    }
}

void VhsApp::close_controls()
{
    if (view_ != View::Controls) return;
    controls_->show(false);
    ctl_->stop(); /* Settings releases the camera again */
    view_ = View::Settings;
    settings_->set_rows(settings_rows());
    settings_->show(true);
    page_->set_title({"Settings"});
}

void VhsApp::controls_update(const Snapshot &s)
{
    if (view_ == View::Controls) {
        controls_->update_rows(controls_rows());
        controls_->set_notice(s.notice);
        controls_debug();
    } else if (view_ == View::ControlEdit) {
        edit_->set(edit_view());
    } else if (view_ == View::PowerPick) {
        power_->set_notice(s.notice);
    }
}

EditView VhsApp::edit_view() const
{
    EditView v;
    const ControlsModel *m = ctl_->control_model();
    if (!m) return v;
    if (edit_cid_) { /* 0.6.0: one of the other controls: the same page, a minus and a plus of its step, its range and camera default */
        const std::uint32_t c = edit_cid_;
        const ControlsModel::ExtraRow *row = m->extra_row(c);
        v.title = row ? row->label : std::string();
        v.range = m->extra_range_text(c);
        v.long_range = true;
        v.value = std::to_string(m->extra_value(c));
        v.has_auto = m->extra_has_auto(c);
        v.auto_on = m->extra_auto_on(c);
        v.enabled = !m->extra_inactive(c);
        const ControlsModel::Range r = m->extra_range(c);
        const int val = m->extra_value(c);
        v.frac = r.hi > r.lo ? static_cast<double>(val - r.lo) / (r.hi - r.lo) : 0;
        v.min_text = std::to_string(r.lo);
        v.max_text = std::to_string(r.hi);
        for (int d : m->extra_deltas(c)) {
            v.buttons.push_back(ControlsModel::delta_text(CtlId::Zoom, d));
            v.button_on.push_back(d < 0 ? !m->extra_at_min(c) : !m->extra_at_max(c));
        }
        return v;
    }
    const CtlId id = edit_id_;
    v.title = ControlsModel::label(id);
    v.range = m->range_text(id);
    v.value = m->edit_value_text(id);
    v.has_auto = m->has_auto_switch(id);
    v.auto_on = m->auto_on(id);
    v.enabled = !m->inactive(id);
    const ControlsModel::Range r = m->range(id);
    const int val = m->value(id);
    v.frac = r.hi > r.lo ? static_cast<double>(val - r.lo) / (r.hi - r.lo) : 0;
    v.min_text = id == CtlId::Exposure ? std::string("-2") : std::to_string(r.lo);
    v.max_text = id == CtlId::Exposure ? std::string("+2") : std::to_string(r.hi);
    for (int d : m->deltas(id)) {
        v.buttons.push_back(ControlsModel::delta_text(id, d));
        v.button_on.push_back(d < 0 ? !m->at_min(id) : !m->at_max(id));
    }
    return v;
}

void VhsApp::open_control_edit(CtlId id, std::uint32_t cid)
{
    if (view_ != View::Controls || !ctl_->control_model()) return;
    if (cid && !ctl_->control_model()->extra_row(cid)) return;
    edit_id_ = id;
    edit_cid_ = cid;
    controls_->show(false);
    view_ = View::ControlEdit;
    edit_->set(edit_view());
    edit_->reset_focus(); /* on the number, not drawn */
    edit_->show(true);
    const Rect pr = edit_->picture_rect();
    if (pr.w > 0) ctl_->set_box(pr.w, pr.h); /* the picture is decoded for its small box */
    later([] {});
    std::fprintf(stderr, "[vhs] controls: edit page of %s (picture %s)\n",
                 cid ? ctl_->control_model()->extra_row(cid)->label.c_str() : ControlsModel::label(id), pr.w > 0 ? "shown" : "no room");
}

void VhsApp::close_control_edit()
{
    if (view_ != View::ControlEdit) return;
    edit_->show(false);
    ctl_->set_box(geo_.picture.w, geo_.picture.h);
    view_ = View::Controls;
    controls_->update_rows(controls_rows());
    controls_->show(true);
}

void VhsApp::open_power_pick(std::uint32_t cid)
{
    const ControlsModel *m = ctl_->control_model();
    if (view_ != View::Controls || !m) return;
    std::vector<PageRow> rows;
    if (cid) { /* 0.6.0: a menu control: the camera's own entries, the current one chosen (as Power line) */
        for (const MenuEntry &e : m->extra_menu(cid)) {
            PageRow r;
            r.kind = PageRow::Radio;
            r.id = "p" + std::to_string(e.value);
            r.label = e.name;
            r.chosen = m->extra_value(cid) == e.value;
            rows.push_back(r);
        }
        if (rows.empty()) return;
    } else {
        for (int v : m->power_choices()) {
            PageRow r;
            r.kind = PageRow::Radio;
            r.id = "p" + std::to_string(v);
            r.label = ControlsModel::power_text(v);
            r.chosen = m->value(CtlId::PowerLine) == v;
            rows.push_back(r);
        }
    }
    pick_cid_ = cid;
    controls_->show(false);
    view_ = View::PowerPick;
    power_->set_rows(rows);
    power_->show(true);
    later([] {});
}

void VhsApp::close_power_pick()
{
    if (view_ != View::PowerPick) return;
    power_->show(false);
    view_ = View::Controls;
    controls_->update_rows(controls_rows());
    controls_->show(true);
}

void VhsApp::controls_activate(const std::string &id)
{
    if (guard_ || view_ != View::Controls) return;
    if (id == "reset") {
        ctl_->controls_reset_all(); /* all of this camera's controls to its defaults at once, a notice, no question */
        on_status_timer();
        return;
    }
    if (id.size() == 9 && id[0] == 'x') { /* 0.6.0: one of the other controls */
        const std::uint32_t cid = static_cast<std::uint32_t>(std::strtoul(id.c_str() + 1, nullptr, 16));
        for (const Controller::ControlRow &r : ctl_->control_rows()) {
            if (r.cid != cid) continue;
            if (r.dimmed) return;
            if (r.kind == ExtraKind::Switch) { /* one tap flips it, in the list (as the Microphone page's switches) */
                ctl_->controls_extra_set(cid, r.on ? 0 : 1);
                on_status_timer();
            } else if (r.kind == ExtraKind::Menu) {
                open_power_pick(cid);
            } else {
                open_control_edit(CtlId::Exposure, cid);
            }
            return;
        }
        return;
    }
    if (id.size() < 2 || id[0] != 'c') return;
    const CtlId cid = static_cast<CtlId>(std::atoi(id.c_str() + 1));
    if (cid == CtlId::PowerLine) open_power_pick();
    else open_control_edit(cid);
}

void VhsApp::power_choose(const std::string &id)
{
    if (guard_ || view_ != View::PowerPick || id.size() < 2) return;
    /* one tap sets it and goes back, as the Format page does */
    if (pick_cid_) ctl_->controls_extra_set(pick_cid_, std::atoi(id.c_str() + 1));
    else ctl_->controls_set_power(std::atoi(id.c_str() + 1));
    close_power_pick();
    on_status_timer();
}

void VhsApp::edit_step_button(int index)
{
    const ControlsModel *m = ctl_->control_model();
    if (guard_ || !m || view_ != View::ControlEdit) return;
    const std::vector<int> d = edit_cid_ ? m->extra_deltas(edit_cid_) : m->deltas(edit_id_);
    if (index < 0 || index >= static_cast<int>(d.size())) return;
    if (edit_cid_) ctl_->controls_extra_step(edit_cid_, d[static_cast<std::size_t>(index)]);
    else ctl_->controls_step(edit_id_, d[static_cast<std::size_t>(index)]);
    on_status_timer();
}

void VhsApp::edit_key(std::uint32_t code, char ch, bool shift)
{
    const ControlsModel *m = ctl_->control_model();
    if (guard_ || !m) return;
    /* fix round 1 (owner decision of 2026-12-13): the key focus over the step buttons, the number, Auto and Default. Tab / Shift+Tab
     * move it; off the number the arrows move it too and Enter / Space press the focused control; on the number the arrows step. */
    if (code == KEY_TAB) {
        edit_->focus_move(shift ? -1 : 1);
        return;
    }
    if (!edit_->focus_on_number()) {
        if (code == KEY_LEFT || code == KEY_UP) {
            edit_->focus_move(-1);
            return;
        }
        if (code == KEY_RIGHT || code == KEY_DOWN) {
            edit_->focus_move(1);
            return;
        }
        if (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_SPACE || (code == 0 && ch == ' ')) {
            edit_->focus_press();
            on_status_timer();
            return;
        }
    }
    const std::vector<int> d = edit_cid_ ? m->extra_deltas(edit_cid_) : m->deltas(edit_id_);
    if (d.empty()) return;
    /* the small step is the inner pair of buttons (the only pair for a stop and for the other controls), the big step the outer pair
     * (the other controls: five small steps) */
    const int small_dn = d.size() == 2 ? d[0] : d[1], small_up = d.size() == 2 ? d[1] : d[2];
    int big_dn = d.front(), big_up = d.back();
    if (edit_cid_) {
        big_up = m->extra_big_step(edit_cid_);
        big_dn = -big_up;
    }
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    int step = 0;
    if (code == KEY_LEFT || code == KEY_MINUS || code == KEY_KPMINUS || (code == 0 && ch == '-')) step = small_dn;
    else if (code == KEY_RIGHT || code == KEY_EQUAL || code == KEY_KPPLUS || (code == 0 && (ch == '+' || ch == '='))) step = small_up;
    else if (code == KEY_DOWN) step = big_dn;
    else if (code == KEY_UP) step = big_up;
    if (edit_cid_) {
        if (step != 0) ctl_->controls_extra_step(edit_cid_, step);
        else if (is(KEY_A, 'a')) {
            if (m->extra_has_auto(edit_cid_)) ctl_->controls_extra_auto(edit_cid_, !m->extra_auto_on(edit_cid_));
        } else if (is(KEY_D, 'd')) {
            if (!m->extra_inactive(edit_cid_)) ctl_->controls_extra_reset(edit_cid_);
        } else {
            return;
        }
        on_status_timer();
        return;
    }
    if (step != 0) {
        ctl_->controls_step(edit_id_, step);
    } else if (is(KEY_A, 'a')) {
        if (m->has_auto_switch(edit_id_)) ctl_->controls_set_auto(!m->auto_on(edit_id_));
    } else if (is(KEY_D, 'd')) {
        if (!m->inactive(edit_id_)) ctl_->controls_reset(edit_id_);
    } else {
        return;
    }
    on_status_timer();
}

/* The keys of a list page: Up / Down move, Enter / Right / Space act, Left goes back (Esc is on_back's). */
void VhsApp::rows_key(RowsPage &page, std::uint32_t code, std::function<void()> back)
{
    if (guard_) return;
    if (code == KEY_UP) page.move(-1);
    else if (code == KEY_DOWN) page.move(1);
    else if (code == KEY_ENTER || code == KEY_KPENTER || code == KEY_RIGHT || code == KEY_SPACE) page.act_selected();
    else if (code == KEY_LEFT && back) back();
}

} // namespace ui
} // namespace vhs
