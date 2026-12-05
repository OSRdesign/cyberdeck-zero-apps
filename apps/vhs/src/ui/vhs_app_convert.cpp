/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.5.0 (P3a): the app's side of the convert queue (see vhs_app.hpp, convert_page.hpp): the Convert page opened from a scene's options sheet
 * (key C) or the Scenes list, the one confirmation of Replace original, the Queue page behind the pinned "Convert queue" row of Scenes, the job's
 * sheet (Pause or Resume, Cancel conversion) and the question that comes before a running job is cancelled. The rules are the owner's of
 * 2026-12-05 (docs/decisions.md, "P3a: the convert queue"); the words are the canvas's (the table there says where each comes from).
 */
#include "vhs_app.hpp"

#include "app.hpp"
#include "list_text.hpp"
#include "core/live/clock.hpp"

#include "cp0_ui_widgets.hpp"
#include "keyboard_input.h"

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace vhs {
namespace ui {
namespace {

std::int64_t now_ms_()
{
    return mono_us() / 1000;
}

constexpr const char *kReplaceTitle = "Delete the original scene?";
constexpr const char *kReplaceText = "It is deleted only after the new file is written and synced.";
constexpr const char *kReplaceKeys = "Y = Delete, Enter or Esc = Cancel";
constexpr const char *kCancelTitle = "Cancel this conversion?";
constexpr const char *kCancelText = "The unfinished file is deleted.";
constexpr const char *kCancelKeys = "Y = Cancel conversion, Enter or Esc = Keep";


/* The toolkit gives every dialog button the same width, so a label that is longer than that ("Cancel conversion" at 320 px) is cut. Each
 * button gets the width its text needs, the others give up their slack; only when the labels do not fit even so, the longer ones get a
 * smaller size (down to 10 px). The strings stay as they are. Call after relayout(). */
void fit_dialog_buttons(cp0::ui::Dialog &d)
{
    lv_obj_t *box = d.focus_object();
    if (!box) return;
    const cp0_ui_dialog_t &g = d.geometry();
    std::vector<lv_obj_t *> btn;
    for (std::uint32_t i = 0; i < lv_obj_get_child_count(box); ++i) {
        lv_obj_t *c = lv_obj_get_child(box, static_cast<std::int32_t>(i));
        if (lv_obj_check_type(c, &lv_button_class) && !lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN)) btn.push_back(c);
    }
    const int n = static_cast<int>(btn.size());
    if (n < 1) return;
    const int pad = std::max(6, g.button_gap);
    const int bw = g.button_w;
    std::vector<int> need(static_cast<std::size_t>(n)), w(static_cast<std::size_t>(n), bw);
    int deficit = 0, slack = 0;
    for (int i = 0; i < n; ++i) {
        lv_obj_t *l = lv_obj_get_child(btn[static_cast<std::size_t>(i)], 0);
        if (!l) continue;
        lv_point_t sz{0, 0};
        lv_text_get_size(&sz, lv_label_get_text(l), lv_obj_get_style_text_font(l, LV_PART_MAIN), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        need[static_cast<std::size_t>(i)] = sz.x + 2 + 2 * pad;
        if (need[static_cast<std::size_t>(i)] > bw) deficit += need[static_cast<std::size_t>(i)] - bw;
        else slack += bw - need[static_cast<std::size_t>(i)];
    }
    if (deficit == 0) return;
    if (deficit <= slack) {
        for (int i = 0; i < n; ++i) {
            const int nd = need[static_cast<std::size_t>(i)];
            w[static_cast<std::size_t>(i)] = nd > bw ? nd : bw - ((bw - nd) * deficit + slack - 1) / slack;
        }
    } else {
        for (int i = 0; i < n; ++i) {
            if (need[static_cast<std::size_t>(i)] <= bw) continue;
            lv_obj_t *l = lv_obj_get_child(btn[static_cast<std::size_t>(i)], 0);
            const std::string text = lv_label_get_text(l);
            int px = g.button_px;
            while (px > 10 && text_width_px(text, px) + 2 + 2 * pad > bw) --px;
            lv_obj_set_style_text_font(l, cp0_ui_font_px(px), 0);
        }
    }
    int x = g.pad;
    for (int i = 0; i < n; ++i) {
        lv_obj_set_size(btn[static_cast<std::size_t>(i)], w[static_cast<std::size_t>(i)], g.button_h);
        lv_obj_set_pos(btn[static_cast<std::size_t>(i)], x, g.button_y);
        x += w[static_cast<std::size_t>(i)] + g.button_gap;
    }
}

} // namespace

/* ------------------------------------------------------------------------------------------------ the Convert page */

void VhsApp::open_convert(const std::string &scene_name)
{
    if (view_ != View::Scenes) return;
    sheet_->close();
    if (!ctl_->convert_available(scene_name)) { /* a scene that is already small, or no picture facts: nothing to convert to */
        ctl_->push_notice(Notice{kNothingSmaller, false});
        on_status_timer();
        return;
    }
    pick_scene_ = scene_name;
    pick_target_ = -1;
    pick_speed_ = Speed::Background;
    pick_replace_ = false; /* Keep both is always the default and never remembered (ruling 4) */
    pick_note_ = closes_with_esc_ && !ctl_->settings().convert_note_seen;
    scenes_->show(false);
    view_ = View::Convert;
    page_->set_title({"Convert"});
    pick_->show(true);
    convert_refresh();
    if (pick_note_) ctl_->convert_note_seen(); /* the line was shown: once */
    std::fprintf(stderr, "[vhs] convert: page opened for %s\n", scene_name.c_str());
}

void VhsApp::close_convert()
{
    if (view_ != View::Convert) return;
    pick_->show(false);
    view_ = View::Scenes;
    scenes_->show(true);
    page_->set_title({"Scenes"});
    on_status_timer();
}

void VhsApp::convert_refresh()
{
    PickerModel m = ctl_->convert_picker(pick_scene_, pick_target_, pick_speed_, pick_replace_, false);
    if (pick_note_) m.note = kBackgroundNote;
    pick_->set_picker(m);
}

void VhsApp::convert_act(const ConvertAct &a)
{
    if (view_ != View::Convert) return;
    switch (a.kind) {
    case ConvertAct::Target: pick_target_ = a.index; break;
    case ConvertAct::Speed: pick_speed_ = a.value ? Speed::Fast : Speed::Background; break;
    case ConvertAct::Original: pick_replace_ = a.value; break;
    case ConvertAct::Convert: convert_go(); return;
    default: return;
    }
    convert_refresh();
}

void VhsApp::convert_go()
{
    const PickerModel m = ctl_->convert_picker(pick_scene_, pick_target_, pick_speed_, pick_replace_, false);
    if (!m.can_convert) { /* dimmed: it says why */
        if (!m.blocked.empty()) ctl_->push_notice(Notice{m.blocked, false});
        on_status_timer();
        return;
    }
    if (m.replace) { /* the one confirmation, asked when Convert is pressed (ruling 5) */
        ask_replace();
        return;
    }
    ctl_->convert_start(pick_scene_, pick_target_, pick_speed_, false);
    later([this] { close_convert(); });
}

void VhsApp::ask_replace()
{
    if (dlg_ || text_dlg_) return;
    on_dialog_ = [this](bool yes) {
        if (!yes || view_ != View::Convert) return;
        ctl_->convert_start(pick_scene_, pick_target_, pick_speed_, true);
        later([this] { close_convert(); });
    };
    /* Cassette's words ("Delete the original take?" ...), VHS's own dialog: Cancel holds the focus, Enter and Esc cancel, Y deletes */
    cp0::ui::DialogSpec spec;
    spec.title = kReplaceTitle;
    spec.buttons.push_back({"Cancel", cp0::ui::ButtonRole::Primary, [this] { lv_async_call(dialog_cancel_cb, this); }});
    spec.buttons.push_back({"Delete", cp0::ui::ButtonRole::Destructive, [this] { lv_async_call(dialog_yes_cb, this); }});
    spec.page = page_.get();
    dlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    dlg_->add_text(kReplaceText);
    dlg_->add_text(kReplaceKeys);
    dlg_->relayout();
    fit_dialog_buttons(*dlg_);
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, dlg_->focus_object());
        lv_group_focus_obj(dlg_->focus_object());
    }
}

void VhsApp::convert_key(std::uint32_t code)
{
    if (guard_) return;
    if (code == KEY_UP) pick_->move(-1);
    else if (code == KEY_DOWN) pick_->move(1);
    else if (code == KEY_LEFT) pick_->chips(-1);
    else if (code == KEY_RIGHT) pick_->chips(1);
    else if (code == KEY_ENTER || code == KEY_KPENTER) pick_->act_selected();
}

/* ------------------------------------------------------------------------------------------------ the Queue page */

void VhsApp::open_queue()
{
    if (view_ != View::Scenes) return;
    sheet_->close();
    scenes_->show(false);
    view_ = View::Queue;
    page_->set_title({"Queue"});
    queue_->show(true);
    queue_refresh();
    std::fprintf(stderr, "[vhs] convert: queue page opened\n");
}

void VhsApp::close_queue()
{
    if (view_ != View::Queue) return;
    sheet_->close();
    queue_->show(false);
    view_ = View::Scenes;
    scenes_->show(true);
    page_->set_title({"Scenes"});
    on_status_timer();
}

void VhsApp::queue_refresh()
{
    const ConvertView v = ctl_->convert_view();
    std::vector<std::pair<std::string, std::shared_ptr<Picture>>> thumbs;
    for (const ConvertRow &r : v.rows)
        for (const SceneRow &s : ctl_->scenes().rows)
            if (!s.queue && s.e.name == r.source && s.thumb) {
                thumbs.emplace_back(r.source, s.thumb);
                break;
            }
    queue_->set_queue(v, thumbs);
    if (v.rows.empty() && view_ == View::Queue && !sheet_->shown()) later([this] { close_queue(); }); /* the queue is empty: back to the scenes */
}

void VhsApp::queue_act(const ConvertAct &a)
{
    if (view_ != View::Queue) return;
    if (a.kind == ConvertAct::PauseAll) {
        if (ctl_->convert_view().any_active) ctl_->convert_pause_all();
        else ctl_->convert_resume_all();
        queue_refresh();
    } else if (a.kind == ConvertAct::Job) {
        open_job_sheet(static_cast<std::uint32_t>(a.index));
    }
}

void VhsApp::open_job_sheet(std::uint32_t id)
{
    for (const ConvertRow &r : ctl_->convert_view().rows) {
        if (r.id != id) continue;
        job_id_ = id;
        const bool paused = r.user_paused || r.failed;
        sheet_->open_job(r.name, r.head, paused);
        return;
    }
}

void VhsApp::job_sheet_act(SheetAction a)
{
    const std::uint32_t id = job_id_;
    ConvertRow row;
    bool found = false;
    for (const ConvertRow &r : ctl_->convert_view().rows)
        if (r.id == id) {
            row = r;
            found = true;
        }
    sheet_->close();
    if (!found) return;
    if (a == SheetAction::JobToggle) {
        if (row.user_paused || row.failed) ctl_->convert_resume(id);
        else ctl_->convert_pause(id);
    } else if (a == SheetAction::JobCancel) {
        if (row.started) ask_cancel_job(id, row.name); /* a running job asks first, a waiting one goes at once (ruling 13) */
        else ctl_->convert_cancel(id);
    }
    queue_refresh();
}

void VhsApp::ask_cancel_job(std::uint32_t id, const std::string &)
{
    if (dlg_ || text_dlg_) return;
    on_dialog_ = [this, id](bool yes) {
        if (yes) ctl_->convert_cancel(id);
        if (view_ == View::Queue) queue_refresh();
    };
    cp0::ui::DialogSpec spec;
    spec.title = kCancelTitle;
    spec.buttons.push_back({"Keep", cp0::ui::ButtonRole::Primary, [this] { lv_async_call(dialog_cancel_cb, this); }});
    spec.buttons.push_back({"Cancel conversion", cp0::ui::ButtonRole::Destructive, [this] { lv_async_call(dialog_yes_cb, this); }});
    spec.page = page_.get();
    dlg_ = std::make_unique<cp0::ui::Dialog>(page_->root(), layout_, std::move(spec));
    dlg_->add_text(kCancelText);
    dlg_->add_text(kCancelKeys);
    dlg_->relayout();
    fit_dialog_buttons(*dlg_);
    if (lv_group_t *g = cdk::input_group()) {
        lv_group_add_obj(g, dlg_->focus_object());
        lv_group_focus_obj(dlg_->focus_object());
    }
}

void VhsApp::queue_key(std::uint32_t code, char ch)
{
    if (guard_) return;
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    if (sheet_->shown()) {
        if (code == KEY_UP) sheet_->move(-1);
        else if (code == KEY_DOWN) sheet_->move(1);
        else if (code == KEY_ENTER || code == KEY_KPENTER) sheet_->choose();
        else if (is(KEY_P, 'p') || is(KEY_R, 'r')) job_sheet_act(SheetAction::JobToggle);
        else if (code == KEY_DELETE) job_sheet_act(SheetAction::JobCancel);
        return;
    }
    const int id = queue_->selected_job();
    if (code == KEY_UP) queue_->move(-1);
    else if (code == KEY_DOWN) queue_->move(1);
    else if (code == KEY_ENTER || code == KEY_KPENTER) queue_->act_selected();
    else if (id > 0 && (is(KEY_P, 'p') || is(KEY_R, 'r'))) {
        job_id_ = static_cast<std::uint32_t>(id);
        job_sheet_act(SheetAction::JobToggle);
    } else if (id > 0 && code == KEY_DELETE) {
        job_id_ = static_cast<std::uint32_t>(id);
        job_sheet_act(SheetAction::JobCancel);
    }
}

} // namespace ui
} // namespace vhs
