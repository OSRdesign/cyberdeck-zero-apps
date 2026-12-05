/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the Camera controls pages of VhsApp (canvas CC9A4LBJQ4cg8HmTc5kxjq, boards 2, 3a, 3b): the list (Settings > Camera
 * controls), the numeric edit page of Exposure, White balance and Zoom, and the Power line pick list. The camera stays open on these
 * pages only (the Settings page releases it), so a change is seen at once; every step is applied and saved at once.
 *
 * Keys. List and pick list: Up / Down move, Enter / Right / Space act, Left / Esc back. Edit page: - and Left a step down, + (=) and
 * Right a step up, Down and Up a big step, A the Auto switch (white balance), D Default, Esc back. A control that is greyed
 * (Auto on) takes no step. Touch: the rows, the buttons, the Auto row and Default are TARGET high at least.
 */
#include "vhs_app.hpp"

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
    std::fprintf(stderr, "[vhs] controls: page opened (%zu rows)\n", controls_->rows().size());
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

void VhsApp::open_control_edit(CtlId id)
{
    if (view_ != View::Controls || !ctl_->control_model()) return;
    edit_id_ = id;
    controls_->show(false);
    view_ = View::ControlEdit;
    edit_->set(edit_view());
    edit_->show(true);
    const Rect pr = edit_->picture_rect();
    if (pr.w > 0) ctl_->set_box(pr.w, pr.h); /* the picture is decoded for its small box */
    later([] {});
    std::fprintf(stderr, "[vhs] controls: edit page of %s (picture %s)\n", ControlsModel::label(id), pr.w > 0 ? "shown" : "no room");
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

void VhsApp::open_power_pick()
{
    const ControlsModel *m = ctl_->control_model();
    if (view_ != View::Controls || !m) return;
    std::vector<PageRow> rows;
    for (int v : m->power_choices()) {
        PageRow r;
        r.kind = PageRow::Radio;
        r.id = "p" + std::to_string(v);
        r.label = ControlsModel::power_text(v);
        r.chosen = m->value(CtlId::PowerLine) == v;
        rows.push_back(r);
    }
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
    if (id.size() < 2 || id[0] != 'c') return;
    const CtlId cid = static_cast<CtlId>(std::atoi(id.c_str() + 1));
    if (cid == CtlId::PowerLine) open_power_pick();
    else open_control_edit(cid);
}

void VhsApp::power_choose(const std::string &id)
{
    if (guard_ || view_ != View::PowerPick || id.size() < 2) return;
    ctl_->controls_set_power(std::atoi(id.c_str() + 1)); /* one tap sets it and goes back, as the Format page does */
    close_power_pick();
    on_status_timer();
}

void VhsApp::edit_step_button(int index)
{
    const ControlsModel *m = ctl_->control_model();
    if (guard_ || !m || view_ != View::ControlEdit) return;
    const std::vector<int> d = m->deltas(edit_id_);
    if (index < 0 || index >= static_cast<int>(d.size())) return;
    ctl_->controls_step(edit_id_, d[static_cast<std::size_t>(index)]);
    on_status_timer();
}

void VhsApp::edit_key(std::uint32_t code, char ch)
{
    const ControlsModel *m = ctl_->control_model();
    if (guard_ || !m) return;
    const std::vector<int> d = m->deltas(edit_id_);
    if (d.empty()) return;
    /* the small step is the inner pair of buttons (the only pair for a stop), the big step the outer pair */
    const int small_dn = d.size() == 2 ? d[0] : d[1], small_up = d.size() == 2 ? d[1] : d[2];
    const int big_dn = d.front(), big_up = d.back();
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    int step = 0;
    if (code == KEY_LEFT || code == KEY_MINUS || code == KEY_KPMINUS || (code == 0 && ch == '-')) step = small_dn;
    else if (code == KEY_RIGHT || code == KEY_EQUAL || code == KEY_KPPLUS || (code == 0 && (ch == '+' || ch == '='))) step = small_up;
    else if (code == KEY_DOWN) step = big_dn;
    else if (code == KEY_UP) step = big_up;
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
