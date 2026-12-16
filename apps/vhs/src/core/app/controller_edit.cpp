/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.8.0 (Edit and Merge; owner rulings D34 / D35 and those of 2026-12-13; report 065 of the launcher repo, task E7): the
 * Controller's two flows (see controller.hpp and app/edit_flow.hpp).
 *
 *   Edit    the Playback page's movie (playback_open: picture, clock and sound as for playback) plus an EditModel. Steps go to the
 *           movie thread (Movie::step); when the step's picture is ready the clock is set to its frame (step_pts_ms), so the
 *           picture is shown and Play goes on from there. The first step after playback or a seek starts from the frame on
 *           show (shown_pts_), later ones chain (-1). H.264: every step lands on a key frame; a mark asked on another frame
 *           (after playback) first steps to the key frame at or before it and is set there. The model is given the key frames
 *           really read (the movie's index plus every key frame a step showed) and rebuilt when that list grows, so a mark on a
 *           real key frame never moves to the 1 s grid.
 *   Merge   rows picked in order from the Scenes list; join_reason over the rows' cached facts (the join facts read lazily on
 *           the scenes worker with probe_join_facts when merge mode opens; "Not checked yet" meanwhile).
 *   Save    one save at a time: run_cut / run_join on a thread of its own (normal I/O class, as Copy), its progress handed over
 *           through SaveJob; when the engine is done the thread posts run_commit to the scenes worker (it edits the MetaCache
 *           and the thumbnails, which only that thread may do); step() picks the outcome up: the done toast, the rescan with
 *           the result selected. A hide changes nothing (the toast waits for the next step()); the destructor cancels a save
 *           still writing (its temporaries go) and lets a commit already posted finish.
 */
#include "controller.hpp"

#include "drives/copy.hpp"
#include "edit/cut.hpp"
#include "edit/join.hpp"
#include "edit/texts.hpp"
#include "record/av_libs.hpp"
#include "record/disk_guard.hpp"
#include "scenes/atomic_file.hpp"
#include "scenes/fileops.hpp"
#include "scenes/naming.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

namespace vhs {

namespace {

std::string row_key(const SceneEntry &e)
{
    return e.name + "|" + std::to_string(e.size) + "|" + std::to_string(e.mtime);
}

/* The write hook of a save: the tests' fault and the scenes' pace (kB a second, per piece or part). */
std::function<int(int, std::uint64_t)> save_hook(const std::function<int(int, std::uint64_t)> &fault, long kbps)
{
    if (kbps <= 0) return fault;
    struct Pace {
        int index = -1;
        std::int64_t t0 = 0;
    };
    auto p = std::make_shared<Pace>();
    const std::uint64_t rate = static_cast<std::uint64_t>(kbps) * 1000;
    return [fault, p, rate](int index, std::uint64_t bytes) {
        if (index != p->index) {
            p->index = index;
            p->t0 = mono_ms();
        }
        const std::int64_t due = p->t0 + static_cast<std::int64_t>(bytes * 1000 / rate), now = mono_ms();
        if (due > now) std::this_thread::sleep_for(std::chrono::milliseconds(std::min<std::int64_t>(due - now, 500)));
        return fault ? fault(index, bytes) : 0;
    };
}

/* The number the next scene would get (next_scene_number's rule without writing the counter): the merge box's name. */
int peek_scene_number(const std::string &folder)
{
    FileOps &ops = posix_file_ops();
    std::string text;
    int counter = 0;
    if (read_small_file(ops, folder + "/.counter", text, 64) == 0) counter = std::max(0, std::atoi(text.c_str()));
    std::vector<std::string> names, journal;
    ops.list_dir(folder, names);
    ops.list_dir(folder + "/.journal", journal);
    names.insert(names.end(), journal.begin(), journal.end());
    return std::max(counter, highest_number(names)) + 1;
}

std::int64_t free_signed(std::uint64_t b)
{
    return b == UINT64_MAX ? -1 : static_cast<std::int64_t>(std::min<std::uint64_t>(b, static_cast<std::uint64_t>(INT64_MAX)));
}

} // namespace

/* ------------------------------------------------------------------------------------------------ shared */

std::uint64_t Controller::floor_bytes() const
{
    return static_cast<std::uint64_t>(std::max(0, store_.get().min_free_mb)) << 20;
}

bool Controller::in_queue(const std::string &name) const
{
    if (!convert_) return false;
    Job j;
    return convert_->job_for(folder_, name, j);
}

const SceneRow *Controller::row_of(const std::string &name) const
{
    for (const SceneRow &r : all_rows_)
        if (!r.queue && r.e.name == name) return &r;
    return nullptr;
}

SourceFacts Controller::facts_of(const SceneRow &r) const
{
    return source_facts(r.e, in_queue(r.e.name));
}

/* The refusals both flows share (owner, 2026-12-13): a recording, a time-lapse, another save or a copy. */
bool Controller::edit_refused(bool merge)
{
    const char *why = nullptr;
    if (rec_) why = kEditRecording;
    else if (timelapse_busy()) why = kEditTimelapse;
    else if (job_ || (copy_ && copy_->busy())) why = kEditBusy;
    if (!why) return false;
    notices_.push(Notice{why, false});
    std::fprintf(stderr, "[vhs] %s: refused: %s\n", merge ? "merge" : "edit", why);
    return true;
}

/* ------------------------------------------------------------------------------------------------ Edit: open, close */

bool Controller::edit_open(const std::string &name, int box_w, int box_h)
{
    if (edit_refused(false)) return false;
    const SceneRow *rp = row_of(name);
    if (!rp || rp->e.kind != SceneKind::Movie) {
        notices_.push(Notice{kEditUnsupported, false});
        return false;
    }
    const SceneRow row = *rp;
    const EditRefusal why = edit_refusal(facts_of(row));
    if (why != EditRefusal::None) {
        notices_.push(Notice{edit_refusal_text(why), false});
        std::fprintf(stderr, "[vhs] edit: %s refused: %s\n", name.c_str(), edit_refusal_text(why));
        return false;
    }
    merge_close();
    playback_open(name, box_w, box_h);
    if (!movie_) return false; /* playback_open said why */
    if (play_running()) playback_toggle(); /* Edit starts paused on the first frame */
    return edit_begin(row, false);
}

bool Controller::edit_from_playback()
{
    if (!play_view_.open || !movie_) return false;
    if (edit_refused(false)) return false;
    const SceneRow *rp = row_of(play_view_.name);
    if (!rp) {
        notices_.push(Notice{kEditUnsupported, false});
        return false;
    }
    const SceneRow row = *rp;
    const EditRefusal why = edit_refusal(facts_of(row));
    if (why != EditRefusal::None) {
        notices_.push(Notice{edit_refusal_text(why), false});
        return false;
    }
    merge_close();
    edit_pause();
    return edit_begin(row, true);
}

bool Controller::edit_begin(const SceneRow &row, bool from_playback)
{
    edit_ = EditState();
    edit_.open = true;
    edit_.name = row.e.name;
    edit_.from_playback = from_playback;
    edit_.src_mtime = row.e.mtime;
    SourceFacts f = facts_of(row);
    const MovieStatus ms = movie_->status();
    if (f.duration_ms <= 0 && ms.duration_ms > 0) f.duration_ms = ms.duration_ms;
    if (f.fps <= 0 && ms.frame_ms > 0) f.fps = fps_of_rate(1000.0 / ms.frame_ms);
    /* 0.9.0: a file without a declared rate (the player measured it): one frame is its measured period, whole ms down (57 at
     * 17.4 fps; 1000 / 17 = 58 would keep the frame 57 ms after the End mark); a USB camera's 30 fps gives 33 as before */
    if (ms.frame_measured && ms.frame_ms >= 1 && !f.keyframe_cuts()) f.period_ms = static_cast<std::int64_t>(ms.frame_ms);
    edit_.facts = f;
    edit_.model = std::make_unique<EditModel>(f);
    edit_refresh_keys();
    save_ = SaveView();
    std::fprintf(stderr, "[vhs] edit: %s (%s, %s, %d fps%s)%s\n", row.e.name.c_str(), source_kind_name(f.kind), duration_text(f.duration_ms).c_str(),
                 f.fps, f.keyframe_cuts() ? ", cuts at key frames" : "", from_playback ? " from the Playback page" : "");
    return true;
}

void Controller::edit_close()
{
    if (!edit_.open) return;
    if (job_ && job_kind_ == SaveView::Kind::Edit) return; /* the save's dialog is modal */
    const bool keep = edit_.from_playback;
    std::fprintf(stderr, "[vhs] edit: %s closed\n", edit_.name.c_str());
    edit_ = EditState();
    if (save_.kind == SaveView::Kind::Edit) save_ = SaveView();
    if (!keep) playback_close(); /* from the Playback page: its movie stays, paused at the frame shown */
}

Controller::EditEsc Controller::edit_escape()
{
    if (save_.stage == SaveView::Stage::Progress) {
        save_cancel();
        return EditEsc::Cancelling;
    }
    if (save_.stage == SaveView::Stage::Box || save_.stage == SaveView::Stage::Confirm) {
        save_back();
        return EditEsc::Back;
    }
    if (!edit_.open) return EditEsc::Closed;
    if (edit_.leave_asking) {
        edit_.leave_asking = false;
        return EditEsc::Stayed;
    }
    const EditModel &m = *edit_.model;
    if (m.has_start() || m.has_end() || !m.splits().empty()) { /* the owner: with marks it asks first */
        edit_.leave_asking = true;
        return EditEsc::Asked;
    }
    edit_close();
    return EditEsc::Closed;
}

void Controller::edit_leave(bool leave)
{
    if (!edit_.leave_asking) return;
    edit_.leave_asking = false;
    if (leave) edit_close();
}

/* ------------------------------------------------------------------------------------------------ Edit: the frame on show, steps */

std::int64_t Controller::edit_pos() const
{
    if (edit_.chain && edit_.shown_ms >= 0) return edit_.shown_ms;
    if (!play_running() && shown_pts_ >= 0) return shown_pts_;
    return play_clock_ms();
}

void Controller::edit_pause()
{
    if (!movie_ || !play_running()) return;
    playback_toggle();
    edit_.chain = false; /* the next step starts from the frame on show */
}

void Controller::edit_issue(VideoDecoder::Step kind, std::int64_t arg_ms)
{
    if (!edit_.open || !movie_) return;
    edit_pause();
    const std::int64_t from = edit_.chain ? -1 : edit_pos();
    edit_.step_n = movie_->step(kind, arg_ms, from);
    edit_.step_wait = true;
    edit_.chain = true;
    edit_.at_first = edit_.at_last = false;
}

void Controller::edit_step_frame(int dir)
{
    if (!edit_.open || dir == 0) return;
    using S = VideoDecoder::Step;
    const bool key = edit_.facts.keyframe_cuts();
    edit_issue(dir > 0 ? (key ? S::NextKey : S::NextFrame) : (key ? S::PrevKey : S::PrevFrame), 0);
}

void Controller::edit_step_seconds(int seconds)
{
    if (!edit_.open || seconds == 0) return;
    edit_issue(seconds > 0 ? VideoDecoder::Step::Forward : VideoDecoder::Step::Back, static_cast<std::int64_t>(std::abs(seconds)) * 1000);
}

void Controller::edit_seek(std::int64_t ms)
{
    if (!edit_.open) return;
    edit_issue(edit_.facts.keyframe_cuts() ? VideoDecoder::Step::AtKey : VideoDecoder::Step::At, std::max<std::int64_t>(0, ms));
}

void Controller::edit_jump_mark(int dir)
{
    if (!edit_.open || dir == 0) return;
    const std::int64_t pos = edit_pos();
    const std::int64_t m = dir > 0 ? edit_.model->next_mark(pos) : edit_.model->prev_mark(pos);
    if (m < 0) return;
    edit_issue(edit_.facts.keyframe_cuts() ? VideoDecoder::Step::AtKey : VideoDecoder::Step::At, m);
}

void Controller::edit_toggle_play()
{
    if (!edit_.open || !movie_) return;
    if (!play_running()) {
        /* the sound goes where the steps took the picture */
        if (edit_.audio_stale && audio_ && audio_ready_.load()) audio_->seek_ms(play_clock_ms());
        edit_.audio_stale = false;
        edit_.chain = false;
    }
    playback_toggle();
}

void Controller::edit_sync_step()
{
    if (!edit_.open || !edit_.step_wait || !movie_ || !movie_->picture_ready(edit_.step_n)) return;
    const MovieStatus st = movie_->status();
    if (st.step_done < edit_.step_n) return;
    edit_.step_wait = false;
    const std::int64_t pts = st.step_pts_ms;
    if (pts >= 0) {
        /* the clock to the step's frame: the picture is due now, Play goes on from it */
        const std::int64_t now = mono_ms();
        std::lock_guard<std::mutex> lock(play_m_);
        mono_clock_.set(pts, now);
        mono_clock_.pause(now);
        clock_held_ = false;
        audio_clock_.heard_ms = pts;
        edit_.shown_ms = pts;
    }
    play_view_.ended = false;
    edit_.audio_stale = true;
    edit_.at_first = st.step_first;
    edit_.at_last = st.step_last;
    if (st.step_result == VideoDecoder::Failed)
        std::fprintf(stderr, "[vhs] edit: a step failed: %s\n", st.step_error.c_str());
    if (edit_.facts.keyframe_cuts() && st.step_key && pts >= 0) {
        auto it = std::lower_bound(edit_.keys.begin(), edit_.keys.end(), pts);
        if (it == edit_.keys.end() || *it != pts) {
            edit_.keys.insert(it, pts);
            edit_rebuild_model();
        }
    }
    edit_refresh_keys();
    if (edit_.pending != Pending::None) {
        const Pending k = edit_.pending;
        edit_.pending = Pending::None;
        if (pts >= 0 && (!edit_.facts.keyframe_cuts() || st.step_key)) edit_apply(k, pts);
        else std::fprintf(stderr, "[vhs] edit: a mark was not set (the step landed on %lld, %s)\n", static_cast<long long>(pts), st.step_key ? "key" : "no key frame");
    }
}

/* ------------------------------------------------------------------------------------------------ Edit: the key frames, the marks */

void Controller::edit_refresh_keys()
{
    if (!edit_.open || !edit_.facts.keyframe_cuts() || !movie_) return;
    const std::vector<std::int64_t> mk = movie_->keyframes();
    std::vector<std::int64_t> u;
    u.reserve(edit_.keys.size() + mk.size());
    std::set_union(edit_.keys.begin(), edit_.keys.end(), mk.begin(), mk.end(), std::back_inserter(u));
    u.erase(std::unique(u.begin(), u.end()), u.end());
    if (u.size() == edit_.keys.size()) return;
    edit_.keys = std::move(u);
    edit_rebuild_model();
}

void Controller::edit_rebuild_model()
{
    /* the same marks on the longer key-frame list: each is a real key frame (in the list), so none moves */
    SourceFacts f = edit_.facts;
    f.keyframes = edit_.keys;
    auto m = std::make_unique<EditModel>(f);
    if (edit_.model) {
        const EditModel &o = *edit_.model;
        if (o.has_start() && m->set_start(o.start_ms()) != EditRefusal::None) std::fprintf(stderr, "[vhs] edit: the start mark was lost\n");
        for (std::int64_t s : o.splits())
            if (m->split(s) != EditRefusal::None) std::fprintf(stderr, "[vhs] edit: a split was lost\n");
        if (o.has_end() && m->set_end(o.end_mark_ms()) != EditRefusal::None) std::fprintf(stderr, "[vhs] edit: the end mark was lost\n");
    }
    edit_.facts.keyframes = edit_.keys;
    edit_.model = std::move(m);
}

bool Controller::edit_is_key(std::int64_t t) const
{
    return std::binary_search(edit_.keys.begin(), edit_.keys.end(), t);
}

void Controller::edit_set_start() { edit_mark(Pending::Start); }
void Controller::edit_set_end() { edit_mark(Pending::End); }
void Controller::edit_split() { edit_mark(Pending::Split); }

void Controller::edit_mark(Pending kind)
{
    if (!edit_.open || !movie_ || save_.stage != SaveView::Stage::Idle) return;
    edit_pause();
    if (edit_.step_wait) { /* set on the frame the step shows */
        edit_.pending = kind;
        return;
    }
    const std::int64_t t = edit_pos();
    if (edit_.facts.keyframe_cuts()) {
        edit_refresh_keys();
        if (!edit_is_key(t)) { /* report 065 3.1: the picture first jumps to the key frame the mark really uses */
            edit_issue(VideoDecoder::Step::AtKey, t);
            edit_.pending = kind;
            return;
        }
    }
    edit_apply(kind, t);
}

void Controller::edit_apply(Pending kind, std::int64_t t)
{
    EditModel &m = *edit_.model;
    EditRefusal r = EditRefusal::None;
    const char *what = "split";
    switch (kind) {
    case Pending::Start: r = m.set_start(t); what = "start"; break;
    case Pending::End: r = m.set_end(t); what = "end"; break;
    case Pending::Split:
        if (m.mark_at(t) != MarkKind::None) what = "remove";
        r = m.split(t);
        break;
    case Pending::None: return;
    }
    if (r != EditRefusal::None) notices_.push(Notice{edit_refusal_text(r, edit_.facts.keyframe_cuts()), false});
    std::fprintf(stderr, "[vhs] edit: %s at %s: %s; %s\n", what, mark_time_text(t).c_str(), r == EditRefusal::None ? "set" : edit_refusal_text(r),
                 m.readout().c_str());
}

EditView Controller::edit_view() const
{
    EditView v;
    if (!edit_.open || !edit_.model) return v;
    const EditModel &m = *edit_.model;
    v.open = true;
    v.name = edit_.name;
    const std::size_t dot = edit_.name.find_last_of('.');
    v.title = dot == std::string::npos ? edit_.name : edit_.name.substr(0, dot);
    v.from_playback = edit_.from_playback;
    v.keyframe_cuts = edit_.facts.keyframe_cuts();
    v.keyframe_note = m.keyframe_note();
    v.pos_ms = edit_pos();
    v.duration_ms = edit_.facts.duration_ms;
    v.pos_text = mark_time_text(v.pos_ms);
    v.duration_text = mark_time_text(v.duration_ms);
    v.playing = play_running();
    v.stepping = edit_.step_wait;
    v.at_first = edit_.at_first;
    v.at_last = edit_.at_last;
    v.has_start = m.has_start();
    v.has_end = m.has_end();
    v.start_ms = m.start_ms();
    v.end_ms = m.end_mark_ms();
    v.out_ms = m.out_ms();
    if (m.has_start()) v.marks.push_back(EditMark{m.start_ms(), MarkKind::Start});
    for (std::int64_t s : m.splits()) v.marks.push_back(EditMark{s, MarkKind::Split});
    if (m.has_end()) v.marks.push_back(EditMark{m.end_mark_ms(), MarkKind::End});
    std::stable_sort(v.marks.begin(), v.marks.end(), [](const EditMark &a, const EditMark &b) { return a.ms < b.ms; });
    v.pieces = m.pieces();
    for (const Piece &p : v.pieces) v.piece_rows.push_back(piece_row_text(p));
    v.readout = m.readout();
    v.mark_here = m.mark_at(v.pos_ms);
    v.split_label = m.split_label(v.pos_ms);
    const EditRefusal r = m.can_save();
    v.can_save = r == EditRefusal::None;
    if (!v.can_save) v.save_why = edit_refusal_text(r);
    v.leave_asking = edit_.leave_asking;
    if (v.leave_asking) {
        v.leave_title = kEditLeaveTitle;
        v.leave_text = edit_leave_text(static_cast<int>(v.pieces.size())); /* canvas I */
    }
    return v;
}

/* ------------------------------------------------------------------------------------------------ the save box (both flows) */

void Controller::edit_save()
{
    if (!edit_.open || job_ || save_.stage != SaveView::Stage::Idle) return;
    edit_pause();
    if (edit_.step_wait) edit_sync_step();
    const EditRefusal r = edit_.model->can_save();
    if (r != EditRefusal::None) {
        notices_.push(Notice{edit_refusal_text(r), false});
        return;
    }
    edit_.leave_asking = false;
    save_ = SaveView();
    save_.stage = SaveView::Stage::Box;
    save_.kind = SaveView::Kind::Edit;
    edit_box_refresh();
}

void Controller::edit_box_refresh()
{
    const EditModel &m = *edit_.model;
    const std::int64_t kept = m.kept_ms();
    const std::uint64_t bytes = edit_kept_bytes(edit_.facts, kept);
    const EditRefusal rr = replace_refusal(edit_.facts);
    save_.replace_ok = rr == EditRefusal::None;
    save_.replace_why = save_.replace_ok ? std::string() : std::string(edit_refusal_text(rr));
    if (!save_.replace_ok) save_.replace = false;
    save_.summary = edit_save_summary(static_cast<int>(m.pieces().size()), kept, bytes, save_.replace);
    save_.new_text = edit_box_new_text(static_cast<int>(m.pieces().size()), kept, bytes); /* E9: the box's lines (canvas F) */
    save_.replace_text = save_.replace_ok ? edit_replace_note(static_cast<int>(m.pieces().size())) : save_.replace_why;
    save_.space_short = space_short_text(free_signed(free_bytes(folder_)), edit_space_need(edit_.facts, kept, floor_bytes()));
    save_.can_go = save_.space_short.empty();
}

void Controller::save_set_replace(bool on)
{
    if (save_.stage != SaveView::Stage::Box || save_.kind != SaveView::Kind::Edit) return;
    if (on && !save_.replace_ok) {
        notices_.push(Notice{save_.replace_why, false});
        return;
    }
    save_.replace = on;
    edit_box_refresh();
}

void Controller::save_set_delete(bool on)
{
    if (save_.stage != SaveView::Stage::Box || save_.kind != SaveView::Kind::Merge) return;
    if (on && save_.scenes > 0 && save_.locked >= save_.scenes) { /* E10: every scene locked: Delete originals is dimmed (D-81) */
        notices_.push(Notice{kMergeAllLocked, false});
        return;
    }
    save_.delete_originals = on;
}

void Controller::save_go()
{
    if (job_) return;
    if (save_.stage == SaveView::Stage::Box) {
        if (save_.kind == SaveView::Kind::Edit) edit_box_refresh();
        else merge_box_refresh();
        if (!save_.can_go) {
            if (!save_.space_short.empty()) notices_.push(Notice{save_.space_short, false});
            return;
        }
        /* the owner: Replace original and Delete originals ask once more */
        if (save_.kind == SaveView::Kind::Edit && save_.replace) {
            save_.stage = SaveView::Stage::Confirm;
            save_.confirm_title = kEditReplaceTitle;
            const std::size_t dot = edit_.name.find_last_of('.');
            save_.confirm_text = edit_replace_text(dot == std::string::npos ? edit_.name : edit_.name.substr(0, dot)); /* canvas G */
            return;
        }
        if (save_.kind == SaveView::Kind::Merge && save_.delete_originals) {
            save_.stage = SaveView::Stage::Confirm;
            save_.confirm_title = merge_delete_title(static_cast<int>(merge_.chosen.size()));
            save_.confirm_text = kMergeDeleteText;
            return;
        }
    } else if (save_.stage != SaveView::Stage::Confirm) {
        return;
    }
    if (save_.kind == SaveView::Kind::Edit) job_start_edit();
    else job_start_merge();
}

void Controller::save_back()
{
    if (save_.stage == SaveView::Stage::Confirm) {
        save_.stage = SaveView::Stage::Box;
        save_.confirm_title.clear();
        save_.confirm_text.clear();
    } else if (save_.stage == SaveView::Stage::Box) {
        save_ = SaveView();
    }
}

void Controller::save_cancel()
{
    if (save_.stage != SaveView::Stage::Progress || !job_) return;
    {
        std::lock_guard<std::mutex> lock(job_->m);
        if (job_->committing) return; /* not offered: milliseconds */
    }
    job_->cancel = true;
    save_.cancelling = true;
    save_.cancel_offered = false;
    std::fprintf(stderr, "[vhs] %s: cancel\n", job_kind_ == SaveView::Kind::Edit ? "edit" : "merge");
}

/* ------------------------------------------------------------------------------------------------ the save's thread */

void Controller::job_start_edit()
{
    std::string why;
    const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
    if (!av || !edit_.open) {
        notices_.push(Notice{kCutReadFailed, false});
        save_ = SaveView();
        return;
    }
    const EditModel &m = *edit_.model;
    CutRequest q;
    q.src_path = folder_ + "/" + edit_.name;
    q.facts = edit_.facts;
    q.facts.keyframes = edit_.keys;
    q.src_mtime = edit_.src_mtime;
    q.pieces = m.pieces();
    q.floor_bytes = floor_bytes();
    CommitRequest c;
    c.folder = folder_;
    c.cache_dir = cache_dir_;
    c.mode = save_.replace ? CommitMode::ReplaceOriginal : CommitMode::NewFiles;
    CommitSource cs;
    cs.name = edit_.name;
    cs.size = edit_.facts.size;
    cs.mtime = edit_.src_mtime;
    cs.locked = edit_.facts.locked;
    c.sources.push_back(cs);
    auto st = std::make_shared<SaveJob>();
    st->of = static_cast<int>(q.pieces.size());
    st->total = edit_kept_bytes(edit_.facts, m.kept_ms());
    job_ = st;
    job_kind_ = SaveView::Kind::Edit;
    job_mode_ = c.mode;
    job_scenes_ = 1;
    save_.stage = SaveView::Stage::Progress;
    save_.title = save_progress_title(false, false, 1, st->of);
    save_.text = edit_.name;
    save_.progress = save_progress_line(0, st->total, -1);
    save_.fraction = 0;
    save_.cancel_offered = true;
    long kbps = cfg_.edit_kbps;
    if (kbps <= 0 && cfg_.fake)
        if (const char *e = std::getenv("VHS_FAKE_EDIT_KBPS")) kbps = std::atol(e);
    const auto hook = save_hook(cfg_.edit_write_fault, kbps);
    Worker *w = &worker_;
    std::fprintf(stderr, "[vhs] edit: saving %s: %zu piece(s), %s, %s\n", edit_.name.c_str(), q.pieces.size(), commit_mode_name(c.mode), m.readout().c_str());
    job_thread_ = std::thread([st, q, c, av, hook, w]() mutable {
        CutEnv env;
        env.av = av;
        env.write_fault = hook;
        CutResult r = run_cut(env, q, [st](const CutProgress &p) {
            std::lock_guard<std::mutex> lock(st->m);
            st->n = p.piece;
            st->of = p.pieces;
            st->checking = p.phase == CutPhase::Checking;
            st->done = p.bytes_done;
            st->total = p.bytes_total;
            st->eta_s = p.eta_s;
        }, &st->cancel);
        if (r.ok && st->cancel.load()) { /* cancelled after the last check: nothing is kept */
            for (const CutPiece &p : r.pieces) posix_file_ops().unlink(p.temp_path);
            r.ok = false;
            r.error = CutError::Cancelled;
            r.pieces.clear();
        }
        {
            std::lock_guard<std::mutex> lock(st->m);
            st->engine_done = true;
            st->engine_ok = r.ok;
            st->cancelled = r.error == CutError::Cancelled;
            st->disk_full = r.error == CutError::DiskFull;
            st->text = r.text;
            st->detail = r.detail;
            st->committing = r.ok;
        }
        if (!r.ok) return;
        c.items = commit_items(r);
        /* E5: the commit on the scenes worker (the MetaCache and the thumbnails are that thread's) */
        w->post([st, c]() -> std::function<void()> {
            const CommitOutcome o = run_commit(CommitEnv{}, c);
            std::lock_guard<std::mutex> lock(st->m);
            st->outcome = o;
            st->commit_done = true;
            return nullptr;
        });
    });
}

void Controller::job_start_merge()
{
    std::string why;
    const AvLibs *av = cfg_.av ? cfg_.av : real_av_libs(&why);
    if (!av) {
        notices_.push(Notice{kCutReadFailed, false});
        save_ = SaveView();
        return;
    }
    JoinRequest q;
    CommitRequest c;
    c.folder = folder_;
    c.cache_dir = cache_dir_;
    c.mode = save_.delete_originals ? CommitMode::MergeDelete : CommitMode::MergeKeep;
    std::uint64_t total = 0;
    for (const std::string &name : merge_.chosen) {
        const SceneRow *r = row_of(name);
        if (!r) {
            notices_.push(Notice{kCutSourceChanged, false});
            save_ = SaveView();
            return;
        }
        JoinSource js;
        js.path = folder_ + "/" + name;
        js.facts = facts_of(*r);
        js.mtime = r->e.mtime;
        q.scenes.push_back(js);
        CommitSource cs;
        cs.name = name;
        cs.size = r->e.size;
        cs.mtime = r->e.mtime;
        cs.locked = r->e.locked;
        c.sources.push_back(cs);
        total += r->e.size;
    }
    const Settings &set = store_.get();
    q.split_bytes = set.split ? static_cast<std::uint64_t>(set.split_mib) << 20 : 0;
    q.floor_bytes = floor_bytes();
    const std::string folder = folder_, first = merge_.chosen.front(), prefix = set.prefix;
    const std::string when = when_text(system_clock().wall_s(), synced(), cfg_.utc);
    auto st = std::make_shared<SaveJob>();
    st->of = static_cast<int>(q.scenes.size());
    st->total = total;
    job_ = st;
    job_kind_ = SaveView::Kind::Merge;
    job_mode_ = c.mode;
    job_scenes_ = static_cast<int>(q.scenes.size());
    save_.stage = SaveView::Stage::Progress;
    save_.title = save_progress_title(true, false, 1, st->of);
    save_.text = save_.name;
    save_.progress = save_progress_line(0, total, -1);
    save_.fraction = 0;
    save_.cancel_offered = true;
    long kbps = cfg_.edit_kbps;
    if (kbps <= 0 && cfg_.fake)
        if (const char *e = std::getenv("VHS_FAKE_EDIT_KBPS")) kbps = std::atol(e);
    const auto hook = save_hook(cfg_.edit_write_fault, kbps);
    Worker *w = &worker_;
    std::fprintf(stderr, "[vhs] merge: %zu scenes, %s\n", q.scenes.size(), commit_mode_name(c.mode));
    job_thread_ = std::thread([st, q, c, av, hook, w, folder, first, prefix, when]() mutable {
        int number = 0;
        const int rc = next_scene_number(posix_file_ops(), folder, number); /* the counter first: numbers never repeat */
        if (rc != 0) {
            std::lock_guard<std::mutex> lock(st->m);
            st->engine_done = true;
            st->text = kCommitReadOnly;
            st->detail = "the counter could not be written";
            return;
        }
        q.name = merge_scene_name(first, number, when, prefix);
        {
            std::lock_guard<std::mutex> lock(st->m);
            st->result_name = q.name;
        }
        JoinEnv env;
        env.av = av;
        if (hook) env.write_fault = [hook](int, int part, std::uint64_t bytes) { return hook(part, bytes); };
        JoinResult r = run_join(env, q, [st](const JoinProgress &p) {
            std::lock_guard<std::mutex> lock(st->m);
            st->n = p.scene;
            st->of = p.scenes;
            st->checking = p.phase == JoinPhase::Checking;
            st->done = p.bytes_done;
            st->total = p.bytes_total;
            st->eta_s = p.eta_s;
        }, &st->cancel);
        if (r.ok && st->cancel.load()) {
            for (const JoinPart &p : r.parts) posix_file_ops().unlink(p.temp_path);
            r.ok = false;
            r.error = JoinError::Cancelled;
            r.parts.clear();
        }
        {
            std::lock_guard<std::mutex> lock(st->m);
            st->engine_done = true;
            st->engine_ok = r.ok;
            st->cancelled = r.error == JoinError::Cancelled;
            st->disk_full = r.error == JoinError::DiskFull;
            st->text = r.text;
            st->detail = r.detail;
            st->committing = r.ok;
        }
        if (!r.ok) return;
        c.items = commit_items(r);
        w->post([st, c]() -> std::function<void()> {
            const CommitOutcome o = run_commit(CommitEnv{}, c);
            std::lock_guard<std::mutex> lock(st->m);
            st->outcome = o;
            st->commit_done = true;
            return nullptr;
        });
    });
}

void Controller::job_poll()
{
    if (!job_) return;
    bool finish;
    {
        SaveJob &st = *job_;
        std::lock_guard<std::mutex> lock(st.m);
        if (save_.stage == SaveView::Stage::Progress) {
            save_.title = save_progress_title(job_kind_ == SaveView::Kind::Merge, st.checking, st.n, st.of);
            save_.progress = st.committing ? std::string() : save_progress_line(st.done, st.total, st.eta_s);
            save_.fraction = st.committing ? 1.0 : st.total ? std::min(1.0, static_cast<double>(st.done) / static_cast<double>(st.total)) : 0.0;
            save_.cancel_offered = !st.committing && !st.cancel.load();
        }
        finish = (st.engine_done && !st.engine_ok) || st.commit_done;
    }
    if (finish) job_finish();
}

void Controller::job_finish()
{
    if (job_thread_.joinable()) job_thread_.join();
    const std::shared_ptr<SaveJob> st = job_;
    job_.reset();
    const bool edit = job_kind_ == SaveView::Kind::Edit;
    const char *tag = edit ? "edit" : "merge";
    bool engine_ok, cancelled, disk_full;
    std::string text, detail, result_name;
    CommitOutcome o;
    {
        std::lock_guard<std::mutex> lock(st->m);
        engine_ok = st->engine_ok;
        cancelled = st->cancelled;
        disk_full = st->disk_full;
        text = st->text;
        detail = st->detail;
        result_name = st->result_name;
        o = st->outcome;
    }
    save_ = SaveView();
    if (!engine_ok) { /* back to the Edit page (its marks kept) or to merge mode */
        std::fprintf(stderr, "[vhs] %s: %s%s%s\n", tag, cancelled ? "cancelled, nothing saved" : "not saved: ", cancelled ? "" : text.c_str(),
                     detail.empty() ? "" : (" (" + detail + ")").c_str());
        if (!cancelled && !text.empty()) notices_.push(Notice{text, disk_full});
        return;
    }
    if (!o.ok && o.error != CommitError::Pending) {
        std::fprintf(stderr, "[vhs] %s: the commit failed: %s (%s)\n", tag, o.text.c_str(), o.detail.c_str());
        notices_.push(Notice{o.text, o.error == CommitError::DiskFull});
        return;
    }
    const std::string done = edit ? edit_done_text(job_mode_, static_cast<int>(o.names.size()))
                                  : merge_done_text(job_scenes_, o.names.empty() ? result_name : o.names.front(), static_cast<int>(o.kept_locked.size()));
    std::fprintf(stderr, "[vhs] %s: done: %s%s\n", tag, done.c_str(), o.ok ? "" : " (the rest at the next start)");
    notices_.push(Notice{done, false});
    if (!o.ok) notices_.push(Notice{o.text.empty() ? std::string(kCommitPending) : o.text, false});
    if (edit) {
        edit_.from_playback = false; /* the movie shown was the source: the page goes back to the list */
        edit_close();
    } else {
        merge_close();
    }
    if (!o.names.empty()) {
        scenes_.select = o.names.front();
        ++scenes_.select_seq;
    }
    if (scenes_.open) scenes_scan();
    else recount();
}

/* ------------------------------------------------------------------------------------------------ Merge */

bool Controller::merge_open(const std::string &name)
{
    if (edit_refused(true)) return false;
    const SceneRow *r = row_of(name);
    if (!r || r->e.kind != SceneKind::Movie) {
        notices_.push(Notice{kMergeUnsupported, false});
        return false;
    }
    const SourceFacts f = facts_of(*r);
    const char *why = f.damaged ? kEditDamaged : f.in_queue ? kEditInQueue : f.kind == SourceKind::Unsupported ? kMergeUnsupported : nullptr;
    if (why) {
        notices_.push(Notice{why, false});
        std::fprintf(stderr, "[vhs] merge: %s refused: %s\n", name.c_str(), why);
        return false;
    }
    merge_ = MergeState();
    merge_.open = true;
    merge_.chosen.push_back(name);
    merge_.gen = 1;
    save_ = SaveView();
    std::fprintf(stderr, "[vhs] merge: mode from %s\n", name.c_str());
    merge_probe();
    return true;
}

void Controller::merge_close()
{
    if (!merge_.open) return;
    if (job_ && job_kind_ == SaveView::Kind::Merge) return;
    merge_.open = false;
    merge_.chosen.clear();
    ++merge_.gen;
    if (save_.kind == SaveView::Kind::Merge) save_ = SaveView();
}

void Controller::merge_probe()
{
    std::vector<SceneEntry> todo;
    for (const SceneRow &r : all_rows_) {
        if (r.queue || r.e.kind != SceneKind::Movie || !r.e.meta.ok || r.e.meta.join_facts) continue;
        const SourceFacts f = facts_of(r);
        if (f.kind == SourceKind::Unsupported || f.joinable_known) continue; /* a time-lapse's are known */
        const std::string k = row_key(r.e);
        if (merge_.tried.count(k)) continue;
        merge_.tried[k] = true;
        todo.push_back(r.e);
    }
    if (todo.empty()) return;
    merge_.probing = true;
    ++merge_.gen;
    std::vector<SourceFacts> facts;
    for (const SceneEntry &e : todo) facts.push_back(source_facts(e, false));
    const std::string cache = cache_dir_;
    const AvLibs *forced = cfg_.av;
    worker_.post([this, todo, facts, cache, forced]() -> std::function<void()> {
        std::string why;
        const AvLibs *av = forced ? forced : real_av_libs(&why);
        auto got = std::make_shared<std::vector<SceneEntry>>();
        if (av) {
            MetaCache mc;
            mc.load(posix_file_ops(), cache + "/index.json");
            for (std::size_t i = 0; i < todo.size(); ++i) {
                SceneEntry e = todo[i];
                SourceFacts f = facts[i];
                std::string w;
                if (!probe_join_facts(*av, e.path, f, &w)) {
                    std::fprintf(stderr, "[vhs] merge: %s: its facts could not be read (%s)\n", e.name.c_str(), w.c_str());
                    continue;
                }
                SceneMeta m = e.meta;
                m.sound_codec = f.sound.codec;
                m.sound_rate = f.sound.rate;
                m.sound_channels = f.sound.channels;
                m.extradata_hash = f.extradata_hash;
                if (f.fps > 0) m.fps = f.fps;
                m.join_facts = m.fps > 0; /* a one-frame scene without a rate stays "Not checked yet" (accepted, 2026-12-13) */
                e.meta = m;
                if (m.join_facts) mc.put(e, m);
                got->push_back(e);
            }
            mc.save(posix_file_ops());
        } else {
            std::fprintf(stderr, "[vhs] merge: no FFmpeg (%s): the rows stay \"Not checked yet\"\n", why.c_str());
        }
        return [this, got] {
            for (const SceneEntry &e : *got)
                for (SceneRow &r : all_rows_)
                    if (r.e.name == e.name && r.e.size == e.size && r.e.mtime == e.mtime) r.e.meta = e.meta;
            merge_.probing = false;
            ++merge_.gen;
            if (scenes_.open) scenes_filter_rows();
        };
    });
}

MergeView Controller::merge_view() const
{
    MergeView v;
    v.open = merge_.open;
    v.probing = merge_.probing;
    v.gen = merge_.gen;
    if (!merge_.open) return v;
    v.chosen = merge_.chosen;
    std::vector<SourceFacts> cf;
    for (const std::string &n : merge_.chosen)
        if (const SceneRow *r = row_of(n)) cf.push_back(facts_of(*r));
    for (const SceneRow &r : all_rows_) {
        if (r.queue || r.e.kind != SceneKind::Movie) continue;
        MergeRowState s;
        s.name = r.e.name;
        const auto it = std::find(merge_.chosen.begin(), merge_.chosen.end(), r.e.name);
        if (it != merge_.chosen.end()) {
            s.number = static_cast<int>(it - merge_.chosen.begin()) + 1;
            s.available = true;
        } else {
            const SourceFacts f = facts_of(r);
            const JoinCheck c = join_reason(cf.empty() ? f : cf.front(), f);
            s.available = c.ok();
            s.pending = c.reason == JoinReason::Unknown;
            if (!s.available) s.reason = std::string(kMergeNotAvailable) + c.text;
        }
        v.rows.push_back(s);
    }
    v.strip = merge_strip_text(cf);
    const JoinCheck mc = merge_check(cf, -1, floor_bytes()); /* the space is checked in the box */
    v.can_merge = mc.ok();
    v.merge_why = mc.text;
    return v;
}

void Controller::merge_toggle(const std::string &name)
{
    if (!merge_.open || job_ || save_.stage != SaveView::Stage::Idle) return;
    const auto it = std::find(merge_.chosen.begin(), merge_.chosen.end(), name);
    if (it != merge_.chosen.end()) { /* dropped: the later ones renumber */
        merge_.chosen.erase(it);
        ++merge_.gen;
        return;
    }
    const MergeView v = merge_view();
    for (const MergeRowState &s : v.rows) {
        if (s.name != name) continue;
        if (!s.available) { /* a tap on a dimmed row repeats its reason */
            notices_.push(Notice{s.reason.substr(std::string(kMergeNotAvailable).size()), false});
            return;
        }
        merge_.chosen.push_back(name);
        ++merge_.gen;
        return;
    }
}

void Controller::merge_request()
{
    if (!merge_.open || job_ || save_.stage != SaveView::Stage::Idle) return;
    const MergeView v = merge_view();
    if (!v.can_merge) {
        notices_.push(Notice{v.merge_why, false});
        return;
    }
    save_ = SaveView();
    save_.stage = SaveView::Stage::Box;
    save_.kind = SaveView::Kind::Merge;
    merge_box_refresh();
}

void Controller::merge_box_refresh()
{
    std::vector<SourceFacts> cf;
    int locked = 0;
    for (const std::string &n : merge_.chosen)
        if (const SceneRow *r = row_of(n)) {
            cf.push_back(facts_of(*r));
            locked += r->e.locked ? 1 : 0;
        }
    const MergeSummary ms = merge_summary(cf);
    const Settings &set = store_.get();
    save_.name = merge_.chosen.empty() ? std::string()
                                       : scene_short_name(merge_scene_name(merge_.chosen.front(), peek_scene_number(folder_), "nodate", set.prefix));
    save_.length = duration_text(ms.duration_ms);
    save_.size = bytes_text(ms.bytes);
    save_.parts_note = merge_parts_note(ms.bytes, set.split ? static_cast<std::uint64_t>(set.split_mib) << 20 : 0);
    save_.locked = locked;
    save_.scenes = static_cast<int>(cf.size());
    const JoinCheck mc = merge_check(cf, free_signed(free_bytes(folder_)), floor_bytes());
    save_.space_short = mc.reason == JoinReason::Space ? mc.text : std::string();
    save_.can_go = mc.ok();
}

} // namespace vhs
