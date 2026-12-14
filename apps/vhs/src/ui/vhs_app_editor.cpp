/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 (Edit and Merge, report 065 of the launcher repo, tasks E8 and E9): the Edit page of VhsApp and its dialogs (the owner's
 * canvas of 2026-12-13, boards A to I).
 *
 * Edit opens from the Scenes list (T on a movie row, the options sheet's Edit) and from the Playback page (T: at the frame shown,
 * full screen left first); the Controller refuses with a toast where it cannot (controller_edit.cpp). The page (title "Edit") is
 * built for the scene: an H.264 scene's step words say "key frame". Its picture is the windowed player's (the movie box is the
 * page's picture); the frame timer shows it and moves the playhead.
 * Keys (report 065 3.2): Left / Right a frame (H.264 a key frame), Shift + Left / Right a second, Up / Down ten seconds, Space Play /
 * Pause, I Start, O End, Enter Split (Remove on a mark), Tab / Shift + Tab the next / previous mark, P the pieces sheet (where the
 * page has Pieces (n)), S Save, - / + the volume, Esc: the leave question when marks are set ("Leave without saving?", Keep editing
 * focused), else back to where Edit came from. The sheet: Up / Down the previous / next piece (the picture goes to its start), Del
 * Remove mark, Enter, P or Esc close it.
 * The dialogs follow the Controller's SaveView (E7): the save box (Up / Down choose, Enter saves, Esc back), the confirmation of
 * Replace original (Cancel focused: Left / Right / Tab move, Enter presses, Esc back to the box), the progress (Cancel focused:
 * Enter or Esc cancels; VHS hidden, the save goes on and its toast comes when VHS is back). When the save is done the Controller
 * closes Edit and the Scenes list selects the result.
 */
#include "vhs_app.hpp"

#include "app.hpp"
#include "core/edit/texts.hpp"
#include "list_text.hpp"

#include "input_keys.h"

#include <cstdio>

namespace vhs {
namespace ui {
namespace {

const char *form_name(EditorForm f)
{
    switch (f) {
    case EditorForm::Wide: return "wide (picture | column, the list in the column)";
    case EditorForm::Compact: return "compact (picture | column, one action row, the pieces sheet)";
    case EditorForm::Rows: return "rows (the row of five, the action rows)";
    case EditorForm::Square: return "square (the picture across, two rows)";
    }
    return "?";
}

} // namespace

EditorIn VhsApp::editor_in(bool keyframes) const
{
    EditorIn in = editor_in_;
    in.keyframes = keyframes;
    return in;
}

void VhsApp::editor_build(bool keyframes)
{
    if (editor_ && editor_keyframes_ == keyframes) return;
    editor_.reset();
    editor_keyframes_ = keyframes;
    const EditorIn in = editor_in(keyframes);
    const EditorLayout l = editor_layout(in, [](const std::string &t, int px) { return text_width_px(t, px); });
    EditorActions a;
    a.step_frame = [this](int d) {
        ctl_->edit_step_frame(d);
        on_status_timer();
    };
    a.step_seconds = [this](int s) {
        ctl_->edit_step_seconds(s);
        on_status_timer();
    };
    a.play = [this] {
        ctl_->edit_toggle_play();
        on_status_timer();
    };
    a.start = [this] {
        ctl_->edit_set_start();
        on_status_timer();
    };
    a.split = [this] {
        ctl_->edit_split();
        on_status_timer();
    };
    a.end = [this] {
        ctl_->edit_set_end();
        on_status_timer();
    };
    a.save = [this] {
        if (editor_) editor_->open_sheet(false);
        ctl_->edit_save();
        on_status_timer();
    };
    a.pieces = [this] {
        if (editor_) editor_->open_sheet(true);
        on_status_timer();
    };
    a.seek = [this](std::int64_t ms) {
        ctl_->edit_seek(ms);
        on_status_timer();
    };
    a.sheet_remove = [this] { /* the mark at the highlighted piece's start: there, then Split (which removes a mark) */
        const std::int64_t t = editor_ ? editor_->sheet_mark_ms() : -1;
        if (t < 0) return; /* dimmed (D-81): no mark there */
        ctl_->edit_seek(t);
        ctl_->edit_split();
        on_status_timer();
    };
    a.sheet_close = [this] {
        if (editor_) editor_->open_sheet(false);
    };
    editor_ = std::make_unique<EditorPage>(page_->root(), l, in, a);
    std::fprintf(stderr, "[vhs] edit page: %s, picture %dx%d, buttons %d px, steps \"%s\" \"%s\" at %d px, %s%s\n", form_name(l.form), l.picture.w,
                 l.picture.h, l.play.h, l.labels.back_f.c_str(), l.labels.fwd_f.c_str(), l.step_px,
                 l.list_inline ? "the pieces list in the page" : "Pieces (n) and the sheet", l.note_lines > 0 ? "" : ", no note line");
}

/* From the Scenes list: the movie opens paused on its first frame (the Controller), the page in place of the list. */
void VhsApp::open_editor(const std::string &name)
{
    if (view_ != View::Scenes) return;
    sheet_->close();
    const EditorLayout probe = editor_layout(editor_in(editor_keyframes_), [](const std::string &t, int px) { return text_width_px(t, px); });
    if (!ctl_->edit_open(name, probe.picture.w, probe.picture.h)) { /* refused: the toast says why */
        on_status_timer();
        return;
    }
    scenes_->show(false);
    editor_from_ = View::Scenes;
    editor_enter();
}

/* T on the Playback page: Edit at the frame shown; the movie stays open when Edit is left (the Controller). */
void VhsApp::open_editor_from_playback()
{
    if (view_ != View::Playback) return;
    if (form_.full()) leave_fullscreen();
    if (!ctl_->edit_from_playback()) {
        on_status_timer();
        return;
    }
    playback_->show(false);
    editor_from_ = View::Playback;
    editor_enter();
}

void VhsApp::editor_enter()
{
    const vhs::EditView v = ctl_->edit_view();
    editor_build(v.keyframe_cuts);
    const Rect &pic = editor_->geo().picture;
    ctl_->playback_set_box(pic.w, pic.h); /* the movie's pictures fit the page's box */
    view_ = View::Edit;
    editor_->show(true);
    page_->set_title({kEditTitle});
    if (auto last = ctl_->playback_last_picture())
        if (last->w <= pic.w && last->h <= pic.h) editor_->show_picture(*last);
    editor_notice_ = Notice();
    editor_->update(v, editor_notice_);
    /* the key-frame note where the page has no line for it (report 065 3.1: the user must know before marking) */
    if (v.keyframe_cuts && !editor_->note_fits(v) && !v.keyframe_note.empty()) ctl_->push_notice(Notice{v.keyframe_note, false});
    std::fprintf(stderr, "[vhs] edit: page opened on %s (%s)\n", v.name.c_str(), editor_from_ == View::Playback ? "from the Playback page" : "from Scenes");
    on_status_timer();
}

/* The Controller closed Edit (Leave, Esc without marks, a save done): back to where it came from. */
void VhsApp::editor_closed()
{
    if (view_ != View::Edit) return;
    if (editor_) editor_->show(false);
    for (BehindDialog *d : {replace_q_.get(), edit_leave_q_.get()})
        if (d->shown()) d->hide_later();
    if (save_box_->any_shown()) save_box_->hide_later();
    if (save_prog_->any_shown()) save_prog_->hide_later();
    if (editor_from_ == View::Playback && ctl_->playback().open) {
        view_ = View::Playback;
        ctl_->playback_set_box(pgeo_.picture.w, pgeo_.picture.h);
        playback_->show(true);
        page_->set_title({"Scene"});
        playback_->focus_first();
        if (auto last = ctl_->playback_last_picture())
            if (last->w <= pgeo_.picture.w && last->h <= pgeo_.picture.h) playback_->show_picture(*last);
        std::fprintf(stderr, "[vhs] edit: closed, back to the Playback page\n");
    } else {
        view_ = View::Scenes;
        scenes_->show(true);
        page_->set_title({"Scenes"});
        std::fprintf(stderr, "[vhs] edit: closed, back to Scenes\n");
    }
}

void VhsApp::editor_frame()
{
    if (!editor_) return;
    if (auto pic = ctl_->playback_picture()) { /* a new picture: the page follows it (the playhead, the time) */
        editor_->show_picture(*pic);
        const vhs::EditView v = ctl_->edit_view();
        if (v.open) editor_->update(v, editor_notice_);
    }
}

void VhsApp::editor_update(const Snapshot &s)
{
    const vhs::EditView v = ctl_->edit_view();
    if (!v.open || !editor_) { /* the page it goes back to shows this step's state at once */
        editor_closed();
        if (view_ == View::Scenes) {
            scenes_->update(ctl_->scenes(), s.notice);
            update_copy();
        } else if (view_ == View::Playback) {
            playback_->update(ctl_->playback(), s.notice);
        }
        return;
    }
    editor_notice_ = s.notice;
    editor_->update(v, s.notice);
    editor_dialogs(v);
}

/* The dialogs follow the Controller's steps (SaveView, the leave question): each shows while its step is on. */
void VhsApp::editor_dialogs(const vhs::EditView &v)
{
    const SaveView &sv = ctl_->save_view();
    const bool box = sv.stage == SaveView::Stage::Box, confirm = sv.stage == SaveView::Stage::Confirm, prog = sv.stage == SaveView::Stage::Progress;
    if (box || confirm || prog || v.leave_asking) editor_->open_sheet(false);
    if (box) {
        save_box_->update(sv);
        if (!save_box_->shown()) save_box_->show(true);
    } else if (save_box_->shown()) {
        save_box_->hide_later();
    }
    if (confirm) {
        if (sv.confirm_title != replace_title_ || sv.confirm_text != replace_text_ || replace_second_ != kSaveReplace) {
            replace_title_ = sv.confirm_title;
            replace_text_ = sv.confirm_text;
            replace_second_ = kSaveReplace; /* the same dialog asks Merge's Delete originals (E10) */
            replace_q_->set_texts(DialogTexts{replace_title_.c_str(), replace_text_.c_str(), kSaveCancel, kSaveReplace});
        }
        if (!replace_q_->shown() || replace_q_->hiding()) replace_q_->show(true); /* Cancel focused (canvas G) */
    } else if (replace_q_->shown() && !replace_q_->hiding()) {
        replace_q_->hide_later();
    }
    if (prog) {
        save_prog_->update(sv);
        if (!save_prog_->shown()) save_prog_->show(true);
    } else if (save_prog_->shown()) {
        save_prog_->hide_later();
    }
    if (v.leave_asking) {
        if (v.leave_title != leave_title_ || v.leave_text != leave_text_) {
            leave_title_ = v.leave_title;
            leave_text_ = v.leave_text;
            edit_leave_q_->set_texts(DialogTexts{leave_title_.c_str(), leave_text_.c_str(), kEditKeepEditing, kEditLeave});
        }
        if (!edit_leave_q_->shown() || edit_leave_q_->hiding()) edit_leave_q_->show(true); /* Keep editing focused (canvas I) */
    } else if (edit_leave_q_->shown() && !edit_leave_q_->hiding()) {
        edit_leave_q_->hide_later();
    }
}

void VhsApp::editor_key(std::uint32_t code, char ch, bool shift)
{
    if (!editor_ || guard_) return;
    auto is = [code, ch](std::uint32_t k, char c) { return code == k || (code == 0 && ch == c); };
    const bool enter = code == KEY_ENTER || code == KEY_KPENTER;
    const SaveView &sv = ctl_->save_view();
    if (sv.stage == SaveView::Stage::Progress) { /* Cancel is the one button */
        if (enter || code == KEY_ESC) ctl_->save_cancel();
        on_status_timer();
        return;
    }
    if (sv.stage == SaveView::Stage::Confirm) {
        if (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_TAB) replace_q_->move(1);
        else if (enter) replace_q_->press();
        else if (code == KEY_ESC) ctl_->edit_escape(); /* back to the box */
        on_status_timer();
        return;
    }
    if (sv.stage == SaveView::Stage::Box) {
        if (code == KEY_UP) ctl_->save_set_replace(false);
        else if (code == KEY_DOWN) ctl_->save_set_replace(true);
        else if (enter) ctl_->save_go();
        else if (code == KEY_ESC) ctl_->edit_escape(); /* the box closes */
        on_status_timer();
        return;
    }
    if (ctl_->edit_view().leave_asking) {
        if (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_TAB) edit_leave_q_->move(1);
        else if (enter) edit_leave_q_->press();
        else if (code == KEY_ESC) ctl_->edit_escape(); /* Keep editing */
        on_status_timer();
        return;
    }
    if (editor_->sheet_shown()) {
        if (code == KEY_UP || code == KEY_DOWN) {
            const std::int64_t t = editor_->sheet_step(code == KEY_DOWN ? 1 : -1);
            if (t >= 0) ctl_->edit_seek(t);
        } else if (code == KEY_DELETE) {
            const std::int64_t t = editor_->sheet_mark_ms();
            if (t >= 0) {
                ctl_->edit_seek(t);
                ctl_->edit_split();
            }
        } else if (enter || code == KEY_ESC || is(KEY_P, 'p')) {
            editor_->open_sheet(false);
        }
        on_status_timer();
        return;
    }
    if (code == KEY_LEFT || code == KEY_RIGHT) {
        const int d = code == KEY_RIGHT ? 1 : -1;
        if (shift) ctl_->edit_step_seconds(d);
        else ctl_->edit_step_frame(d);
    } else if (code == KEY_UP || code == KEY_DOWN) {
        ctl_->edit_step_seconds(code == KEY_UP ? 10 : -10); /* report 065 3.2 (O7): - / + keep the volume */
    } else if (is(KEY_SPACE, ' ') || code == KEY_PLAYPAUSE) {
        ctl_->edit_toggle_play();
    } else if (is(KEY_I, 'i')) {
        ctl_->edit_set_start();
    } else if (is(KEY_O, 'o')) {
        ctl_->edit_set_end();
    } else if (enter) {
        ctl_->edit_split();
    } else if (is(KEY_TAB, '\t')) {
        ctl_->edit_jump_mark(shift ? -1 : 1);
    } else if (is(KEY_P, 'p')) {
        if (editor_->geo().pieces.w > 0) editor_->open_sheet(true);
    } else if (is(KEY_S, 's')) {
        ctl_->edit_save();
    } else if (code == KEY_KPPLUS || code == KEY_EQUAL || (code == 0 && (ch == '+' || ch == '='))) {
        ctl_->playback_volume(1);
    } else if (code == KEY_KPMINUS || code == KEY_MINUS || (code == 0 && ch == '-')) {
        ctl_->playback_volume(-1);
    } else if (code == KEY_ESC) {
        const Controller::EditEsc r = ctl_->edit_escape(); /* marks set: the question; else Edit closes */
        std::fprintf(stderr, "[vhs] edit: Esc: %s\n", r == Controller::EditEsc::Asked ? "asking" : r == Controller::EditEsc::Closed ? "closed" : "back");
    }
    on_status_timer();
}

} // namespace ui
} // namespace vhs
