/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.6.0 (P3b): the time-lapse's pages of VhsApp (owner's canvas "VHS 0.6.0: time-lapse and camera controls", boards B, C, F, H).
 *
 * The set-up page (title "Time-lapse"): opened by the Capture page's Set up button and S in Time-lapse mode (the camera is released, as
 * on every page but Capture) and by the Settings row "Time-lapse" (it goes back where it came from). Its rows, in the Camera controls
 * list's look: Interval and Stop after with their value and the chevron, Lock exposure and colour and Keep the single pictures as
 * switches (one tap or Enter flips them, as Mirror in the Camera controls list: owner decision of 2026-12-13, fix round 1); under them
 * the note of board B (frames an hour, the movie's length and size, when the camera sleeps).
 * Interval and Stop after open their pick list (radio rows in the Format page's form; one tap or Enter sets it and goes back):
 * Interval (board C, the grey line says whether the camera stays on or sleeps), Stop after (board H).
 * The saved dialog (board F): "Time-lapse saved", the frames, the movie's length and size, OK (focused: Enter, Esc) and Play (the movie
 * in the Scenes' playback). It shows on the Capture page when a run's movie is made (after a hide too, when VHS is back).
 * The Esc question during a run (fix round 1): "Stop the time-lapse and save it?" Keep going (focused; Esc, Enter) / Stop and save
 * (the run ends, its movie is made, VHS quits). The launcher's close cannot ask: it stops and saves (Controller::stop()).
 */
#include "vhs_app.hpp"

#include "app.hpp"

#include "core/timelapse/timelapse.hpp"

#include "input_keys.h"

#include <cstdio>
#include <cstdlib>

namespace vhs {
namespace ui {

std::vector<PageRow> VhsApp::tl_setup_rows() const
{
    const Settings &s = ctl_->settings();
    std::vector<PageRow> rows;
    PageRow sec;
    sec.kind = PageRow::Section;
    sec.id = "sec";
    sec.label = kTlModeName;
    rows.push_back(sec);
    auto item = [&rows](const char *id, const char *label, const std::string &value) {
        PageRow r;
        r.kind = PageRow::Item;
        r.id = id;
        r.label = label;
        r.value = value;
        r.mark = PageRow::Chevron; /* it opens a pick list (owner's row rule) */
        rows.push_back(r);
    };
    item("interval", kTlRowInterval, tl_interval_text(tl_interval_nearest(s.timelapse_interval_s)));
    item("stop", kTlRowStop, tl_stop_text(tl_stop_of(s.timelapse_stop)));
    auto sw = [&rows](const char *id, const char *label, bool on) {
        PageRow r;
        r.kind = PageRow::Switch; /* one tap flips it (owner decision of 2026-12-13) */
        r.id = id;
        r.label = label;
        r.on = on;
        rows.push_back(r);
    };
    sw("lock", kTlRowLock, s.timelapse_lock);
    sw("keep", kTlRowKeep, s.timelapse_keep);
    return rows;
}

void VhsApp::open_tl_setup(bool from_settings)
{
    if (from_settings) {
        if (view_ != View::Settings) return;
        settings_->show(false);
    } else {
        if (view_ != View::Capture || ctl_->timelapse_running() || ctl_->recording()) return;
        ctl_->stop(); /* the camera is open only while the Capture page shows */
        capture_->show_page(false);
    }
    tl_from_settings_ = from_settings;
    view_ = View::TlSetup;
    const Settings &s = ctl_->settings();
    tl_setup_->set_footer(tl_setup_lines(tl_interval_nearest(s.timelapse_interval_s), ctl_->timelapse_frame_bytes()));
    tl_setup_->set_rows(tl_setup_rows());
    tl_setup_->show(true);
    page_->set_title({kTlModeName});
    later([] {}); /* the key that opened the page does nothing on it */
    std::fprintf(stderr, "[vhs] time-lapse: set-up page opened (from %s)\n", from_settings ? "Settings" : "the Capture page");
}

void VhsApp::close_tl_setup()
{
    if (view_ != View::TlSetup) return;
    tl_setup_->show(false);
    if (tl_from_settings_) {
        view_ = View::Settings;
        settings_->set_rows(settings_rows());
        settings_->show(true);
        page_->set_title({"Settings"});
        return;
    }
    view_ = View::Capture;
    capture_->show_page(true);
    page_->set_title({"VHS"});
    on_status_timer(); /* the camera opens again, with the new settings */
    capture_->focus_first();
}

void VhsApp::tl_setup_activate(const std::string &id)
{
    if (guard_ || view_ != View::TlSetup) return;
    if (id == "interval") open_tl_pick(TlPickKind::Interval);
    else if (id == "stop") open_tl_pick(TlPickKind::Stop);
    else if (id == "lock" || id == "keep") {
        Settings s = ctl_->settings();
        if (id == "lock") s.timelapse_lock = !s.timelapse_lock;
        else s.timelapse_keep = !s.timelapse_keep;
        ctl_->settings_apply(s);
        tl_setup_->update_rows(tl_setup_rows());
        std::fprintf(stderr, "[vhs] time-lapse: %s %s\n", id.c_str(), (id == "lock" ? s.timelapse_lock : s.timelapse_keep) ? "on" : "off");
    }
}

void VhsApp::open_tl_pick(TlPickKind kind)
{
    if (view_ != View::TlSetup) return;
    const Settings &s = ctl_->settings();
    std::vector<PageRow> rows;
    auto radio = [&rows](const std::string &id, const std::string &label, const std::string &detail, bool chosen) {
        PageRow r;
        r.kind = PageRow::Radio;
        r.id = id;
        r.label = label;
        r.detail = detail;
        r.chosen = chosen;
        rows.push_back(r);
    };
    const char *title = kTlRowInterval;
    if (kind == TlPickKind::Interval) {
        const int now = tl_interval_nearest(s.timelapse_interval_s);
        for (int v : tl_intervals()) radio("i" + std::to_string(v), tl_interval_text(v), tl_sleeps(v) ? kTlSleepDetail : kTlAwakeDetail, v == now);
    } else if (kind == TlPickKind::Stop) {
        title = kTlRowStop;
        const std::string now = tl_stop_of(s.timelapse_stop).id;
        for (const TlStop &t : tl_stops()) radio("s" + t.id, tl_stop_text(t), std::string(), t.id == now);
    }
    tl_pick_kind_ = kind;
    tl_setup_->show(false);
    view_ = View::TlPick;
    tl_pick_->set_rows(rows);
    tl_pick_->show(true);
    page_->set_title({title});
    later([] {});
}

void VhsApp::close_tl_pick()
{
    if (view_ != View::TlPick) return;
    tl_pick_->show(false);
    view_ = View::TlSetup;
    const Settings &s = ctl_->settings();
    tl_setup_->set_footer(tl_setup_lines(tl_interval_nearest(s.timelapse_interval_s), ctl_->timelapse_frame_bytes()));
    tl_setup_->update_rows(tl_setup_rows());
    tl_setup_->show(true);
    page_->set_title({kTlModeName});
}

void VhsApp::tl_pick_choose(const std::string &id)
{
    if (guard_ || view_ != View::TlPick || id.empty()) return;
    Settings s = ctl_->settings();
    if (tl_pick_kind_ == TlPickKind::Interval && id[0] == 'i') s.timelapse_interval_s = tl_interval_nearest(std::atoi(id.c_str() + 1));
    else if (tl_pick_kind_ == TlPickKind::Stop && id[0] == 's') s.timelapse_stop = tl_stop_of(id.substr(1)).id;
    ctl_->settings_apply(s); /* one tap sets it and goes back, as the Format page does */
    close_tl_pick();
}

void VhsApp::tl_set_mode(CaptureMode want)
{
    for (int i = 0; i < 3 && ctl_->capture_mode() != want; ++i) {
        const CaptureMode before = ctl_->capture_mode();
        ctl_->toggle_capture_mode();
        if (ctl_->capture_mode() == before) break; /* refused (a countdown, a recording, a run) */
    }
    on_status_timer();
}

void VhsApp::ask_tl_leave()
{
    if (tl_leave_->shown()) return;
    tl_leave_->set_texts(DialogTexts{kTlLeaveTitle, "", kTlLeaveKeep, kTlLeaveStop});
    tl_leave_->show(true);
    std::fprintf(stderr, "[vhs] Esc during a time-lapse: asking (stop and save?)\n");
}

void VhsApp::tl_leave_answer(bool stop)
{
    tl_leave_->hide_later();
    if (!stop) {
        std::fprintf(stderr, "[vhs] Esc during a time-lapse: Keep going\n");
        return;
    }
    /* the run ends and its movie is made on the scenes worker; the teardown joins the worker after its last job, so VHS quits once
     * the movie is written */
    std::fprintf(stderr, "[vhs] Esc during a time-lapse: Stop and save, the movie is made, then VHS quits\n");
    ctl_->timelapse_stop();
    cdk::request_quit(0);
}

void VhsApp::update_tl_saved(const Snapshot &s)
{
    if (tl_leave_->shown() && !tl_leave_->hiding() && !s.tl_running) tl_leave_->hide_later(); /* the run ended by itself: nothing to ask */
    if (s.tl_saved_seq <= tl_saved_seen_ || view_ != View::Capture || tl_saved_->shown() || tl_leave_->shown() || behind_->shown() ||
        leave_->shown() || dlg_)
        return;
    tl_saved_seen_ = s.tl_saved_seq;
    tl_saved_text_ = tl_saved_text(s.tl_saved_frames, s.tl_saved_bytes);
    tl_saved_file_ = s.tl_saved_file;
    tl_saved_->set_texts(DialogTexts{kTlSavedTitle, tl_saved_text_.c_str(), kTlOk, kTlPlay});
    tl_saved_->show(true);
    std::fprintf(stderr, "[vhs] time-lapse: saved dialog (%s)\n", tl_saved_file_.c_str());
}

void VhsApp::tl_saved_answer(bool play)
{
    tl_saved_->hide_later();
    if (!play || tl_saved_file_.empty()) return;
    const std::string file = tl_saved_file_;
    open_scenes();
    later([this, file] {
        if (view_ == View::Scenes) open_playback(file);
    });
}

} // namespace ui
} // namespace vhs
