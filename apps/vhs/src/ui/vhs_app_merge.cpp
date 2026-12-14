/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 (Edit and Merge, report 065 of the launcher repo, task E10): merge mode on the Scenes list of VhsApp and its dialogs (the
 * owner's canvas of 2026-12-13, boards J to M).
 *
 * Merge opens from the Scenes list (M on a movie row, the options sheet's Merge); the Controller refuses with a toast where it cannot
 * (controller_edit.cpp merge_open) and makes that scene number 1. The list goes to Movies (the chips and the pinned queue row are not
 * shown; the filter comes back when merge mode ends), the header says "Merge", the MergePage takes the Scenes page's place.
 * Keys: Up / Down the focused row, Enter or Space picks or drops it (or presses the focused button), Tab / Shift + Tab list -> Cancel
 * -> Merge, Left / Right between the buttons, M Merge (the box), Esc Cancel (merge mode ends). The dialogs follow the Controller's
 * SaveView as the Edit page's do: the merge box (Up / Down Keep / Delete originals, Enter merges, Esc back), the Delete originals
 * confirmation (Cancel focused; Left / Right / Tab move, Enter presses, Esc back to the box), the progress (Enter or Esc cancels).
 * When the merge is done the Controller ends merge mode and the Scenes list selects the new scene; a failure leaves merge mode open
 * with its picks and a toast.
 */
#include "vhs_app.hpp"

#include "app.hpp"
#include "core/edit/texts.hpp"
#include "core/live/clock.hpp"

#include "input_keys.h"

#include <cstdio>

namespace vhs {
namespace ui {

void VhsApp::open_merge(const std::string &name)
{
    if (view_ != View::Scenes) return;
    sheet_->close();
    if (!ctl_->merge_open(name)) { /* refused: the toast says why */
        on_status_timer();
        return;
    }
    merge_prev_filter_ = ctl_->scenes().filter;
    if (merge_prev_filter_ != SceneFilter::Movies) ctl_->scenes_set_filter(SceneFilter::Movies);
    merge_from_ = name;
    scenes_->show(false);
    view_ = View::Merge;
    merge_->show(true);
    merge_->focus_name(name);
    page_->set_title({kMergeTitle});
    std::fprintf(stderr, "[vhs] merge: mode opened from %s\n", name.c_str());
    on_status_timer();
}

/* The Controller ended merge mode (Cancel, Esc, a merge done): back to the list, its filter as it was, the new scene (or the one
 * merge mode came from) selected. */
void VhsApp::merge_closed()
{
    if (view_ != View::Merge) return;
    for (BehindDialog *d : {replace_q_.get()})
        if (d->shown()) d->hide_later();
    if (save_box_->any_shown()) save_box_->hide_later();
    if (save_prog_->any_shown()) save_prog_->hide_later();
    merge_->show(false);
    if (merge_prev_filter_ != SceneFilter::Movies) ctl_->scenes_set_filter(merge_prev_filter_);
    view_ = View::Scenes;
    scenes_->show(true);
    page_->set_title({"Scenes"});
    const ScenesView &sv = ctl_->scenes();
    if (sv.select_seq == select_seen_ && !merge_from_.empty()) { /* not a merge's result: the scene it came from */
        select_wish_ = merge_from_;
        select_wish_until_ = mono_us() / 1000 + 5000;
    }
    merge_from_.clear();
    std::fprintf(stderr, "[vhs] merge: mode closed, back to Scenes\n");
}

/* The Controller's row to select (ScenesView::select, a new select_seq: an edit's first result, a merge's new scene) and a row
 * wished here: selected once the list (rescanned on the worker) has it; given up after 5 s. */
void VhsApp::scenes_follow_select()
{
    const ScenesView &v = ctl_->scenes();
    if (v.select_seq != select_seen_) {
        select_seen_ = v.select_seq;
        if (!v.select.empty()) {
            select_wish_ = v.select;
            select_wish_until_ = mono_us() / 1000 + 5000;
        }
    }
    if (select_wish_.empty()) return;
    for (std::size_t i = 0; i < v.rows.size(); ++i)
        if (!v.rows[i].queue && v.rows[i].e.name == select_wish_) {
            scenes_->select(static_cast<int>(i));
            select_wish_.clear();
            return;
        }
    if (mono_us() / 1000 > select_wish_until_) select_wish_.clear();
}

void VhsApp::merge_update(const Snapshot &s)
{
    const MergeView mv = ctl_->merge_view();
    if (!mv.open) { /* the list shows this step's state at once */
        merge_closed();
        scenes_->update(ctl_->scenes(), s.notice);
        scenes_follow_select();
        update_copy();
        return;
    }
    merge_->update(merge_items(ctl_->scenes().rows, mv), mv, s.notice);
    merge_dialogs();
}

/* The dialogs follow the Controller's steps (SaveView): each shows while its step is on. */
void VhsApp::merge_dialogs()
{
    const SaveView &sv = ctl_->save_view();
    const bool mine = sv.kind == SaveView::Kind::Merge;
    const bool box = mine && sv.stage == SaveView::Stage::Box, confirm = mine && sv.stage == SaveView::Stage::Confirm,
               prog = mine && sv.stage == SaveView::Stage::Progress;
    if (box) {
        save_box_->update(sv);
        if (!save_box_->shown()) save_box_->show(true);
    } else if (save_box_->shown()) {
        save_box_->hide_later();
    }
    if (confirm) { /* canvas L: "Delete the 2 original scenes?", Cancel focused, "Merge and delete" */
        if (sv.confirm_title != replace_title_ || sv.confirm_text != replace_text_ || replace_second_ != kMergeAndDelete) {
            replace_title_ = sv.confirm_title;
            replace_text_ = sv.confirm_text;
            replace_second_ = kMergeAndDelete;
            replace_q_->set_texts(DialogTexts{replace_title_.c_str(), replace_text_.c_str(), kSaveCancel, kMergeAndDelete});
        }
        if (!replace_q_->shown() || replace_q_->hiding()) replace_q_->show(true);
    } else if (replace_q_->shown() && !replace_q_->hiding()) {
        replace_q_->hide_later();
    }
    if (prog) {
        save_prog_->update(sv);
        if (!save_prog_->shown()) save_prog_->show(true);
    } else if (save_prog_->shown()) {
        save_prog_->hide_later();
    }
}

void VhsApp::merge_key(std::uint32_t code, char ch, bool shift)
{
    if (guard_) return;
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    const bool enter = code == KEY_ENTER || code == KEY_KPENTER;
    const SaveView &sv = ctl_->save_view();
    if (sv.kind == SaveView::Kind::Merge && sv.stage == SaveView::Stage::Progress) { /* Cancel is the one button */
        if (enter || code == KEY_ESC) ctl_->save_cancel();
        on_status_timer();
        return;
    }
    if (sv.kind == SaveView::Kind::Merge && sv.stage == SaveView::Stage::Confirm) {
        if (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_TAB) replace_q_->move(1);
        else if (enter) replace_q_->press();
        else if (code == KEY_ESC) ctl_->save_back(); /* back to the box */
        on_status_timer();
        return;
    }
    if (sv.kind == SaveView::Kind::Merge && sv.stage == SaveView::Stage::Box) {
        if (code == KEY_UP) ctl_->save_set_delete(false);
        else if (code == KEY_DOWN) ctl_->save_set_delete(true);
        else if (enter) ctl_->save_go();
        else if (code == KEY_ESC) ctl_->save_back(); /* the box closes: merge mode with its picks */
        on_status_timer();
        return;
    }
    if (code == KEY_UP) merge_->move(-1);
    else if (code == KEY_DOWN) merge_->move(1);
    else if (code == KEY_LEFT || code == KEY_RIGHT) {
        if (merge_->zone() != 0) merge_->move(code == KEY_RIGHT ? 1 : -1);
    } else if (is(KEY_TAB, '\t')) merge_->tab(shift ? -1 : 1);
    else if (enter || is(KEY_SPACE, ' ')) merge_->press();
    else if (is(KEY_M, 'm')) ctl_->merge_request();
    else if (code == KEY_ESC) {
        ctl_->merge_close();
        std::fprintf(stderr, "[vhs] merge: Esc: cancelled\n");
    }
    on_status_timer();
}

} // namespace ui
} // namespace vhs
