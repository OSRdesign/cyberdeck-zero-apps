/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.7.0: the controller's Screen off during the run (see controller.hpp and core/screen/screen_off.hpp).
 *
 * step() feeds the model the context (the run, its interval, the set-up page's switch, board.state's `screen`, and the UI's word that
 * the Capture page is in front with no dialog, with no toast showing) and applies what it asks: the requests go to the screen worker
 * (launcher.sock, up to 1.5 s each: never this thread), a refused `off` pushes the notice once, and the preview decode is paused while
 * the screen is off. The end of a run (any end: tl_end), stop() and the destructor bring the light back at once. The cover goes when
 * `on` is confirmed (screen_poll() between steps), or after the worker's tries failed (logged; the next touch or key tries again).
 */
#include "controller.hpp"

#include "live/clock.hpp"

#include <cstdio>

namespace vhs {

namespace {

const char *code_word(int code)
{
    return code == 0 ? "ok" : code == 1 ? "refused" : "no answer";
}

} // namespace

bool Controller::screen_offered()
{
    if (cfg_.fake_screen == "ok" || cfg_.fake_screen == "refused") return true; /* the scenes' stand-in (VHS_FAKE_SCREEN) */
    if (cfg_.fake_screen == "none") return false;
    LauncherStatusReader &rd = status_reader(); /* looked at once a second at most */
    rd.poll(static_cast<std::uint64_t>(mono_ms()));
    return rd.status().has_request("screen");
}

void Controller::screen_apply(const ScreenOff::Out &o, const char *why)
{
    if (o.any() && !screen_exited_) {
        if ((o.send_off || o.send_on) && !screen_worker_) {
            ScreenWorker::Call call = cfg_.screen_call;
            if (!call && cfg_.fake && (cfg_.fake_screen == "ok" || cfg_.fake_screen == "refused")) {
                const int off_code = cfg_.fake_screen == "ok" ? 0 : 1; /* the launcher answers `on` with ok in either case */
                call = [off_code](bool on) {
                    std::fprintf(stderr, "[vhs] screen: %s sent (fake launcher: %s)\n", on ? "on" : "off", on || off_code == 0 ? "ok" : "err");
                    return on ? 0 : off_code;
                };
            }
            if (!call) call = [](bool on) { return launcher_screen_call(on); };
            screen_worker_ = std::make_unique<ScreenWorker>(std::move(call));
        }
        if (o.send_off) {
            screen_worker_->request(false, o.tag);
            screen_ever_off_ = true;
            std::fprintf(stderr, "[vhs] screen: off asked (%s)\n", why);
        }
        if (o.send_on) {
            screen_worker_->request(true, o.tag);
            std::fprintf(stderr, "[vhs] screen: on asked (%s)\n", why);
        }
        if (o.on_failed)
            std::fprintf(stderr, "[vhs] screen: the light could not be confirmed back on: the page is shown anyway (the backlight may stay "
                                 "off); the next touch or key asks again\n");
        if (o.failed) {
            notices_.push(Notice{kNoticeScreenUnavailable, false});
            std::fprintf(stderr, "[vhs] screen: it could not be switched off: it stays on for the rest of the run\n");
        }
    }
    pipe_->set_preview_paused(screen_.blocked()); /* the preview decode waits while the screen is off */
}

void Controller::screen_answers()
{
    ScreenWorker::Result r;
    while (screen_worker_ && screen_worker_->take(r)) {
        if (r.tries > 1)
            std::fprintf(stderr, "[vhs] screen: %s: %s after %d tries\n", r.on ? "on" : "off", code_word(r.code), r.tries);
        else
            std::fprintf(stderr, "[vhs] screen: %s: %s\n", r.on ? "on" : "off", code_word(r.code));
        screen_apply(screen_.result(r.on, r.code, r.tag), "the launcher's answer");
    }
}

bool Controller::screen_poll()
{
    const bool was = screen_.covered();
    screen_answers();
    return screen_.covered() != was;
}

void Controller::screen_step(std::int64_t now_ms, Snapshot &s)
{
    screen_answers();
    ScreenContext c;
    c.running = tl_ != nullptr;
    c.interval_s = s.tl_interval_s;
    c.enabled = store_.get().timelapse_screen_off;
    c.offered = c.running && c.enabled && screen_offered(); /* board.state only while it matters */
    c.front = screen_front_ && s.notice.text.empty();
    const char *why = !c.running ? "no run" : !c.front ? (screen_front_ ? "a toast shows" : "VHS not in front or a dialog shows")
                                                       : "no input for a while";
    screen_apply(screen_.update(c, now_ms), why);
    s.screen_cover = screen_.covered();
    s.screen_armed = screen_.armed();
    s.screen_off_in_ms = screen_.off_in_ms(now_ms);
}

void Controller::screen_touch(bool press, std::int64_t now_ms)
{
    if (press) {
        const bool was = screen_.dark();
        screen_apply(screen_.touch_press(now_ms), "a touch");
        if (was) std::fprintf(stderr, "[vhs] screen: woken by a touch (the cover stays until the light is back and the finger lifts)\n");
    } else {
        screen_.touch_release(now_ms);
    }
}

bool Controller::screen_key(std::uint32_t evdev, int state, std::int64_t now_ms)
{
    const bool was = screen_.dark();
    const ScreenOff::KeyOut k = screen_.key(evdev, state, now_ms);
    screen_apply(k.out, "a key");
    if (was && !screen_.dark())
        std::fprintf(stderr, "[vhs] screen: woken by key %u (%s)\n", static_cast<unsigned>(evdev), k.swallow ? "it does nothing else" : "it goes on");
    return k.swallow;
}

void Controller::screen_exit()
{
    const ScreenOff::Out o = screen_.restore();
    pipe_->set_preview_paused(false);
    screen_exited_ = true;
    if (!screen_worker_) return;
    screen_worker_->stop(); /* after the call it is in; what waits is dropped: the `on` below replaces it */
    if (o.send_on || screen_ever_off_) {
        const int r = screen_worker_->call_now(true);
        std::fprintf(stderr, "[vhs] screen: on at exit: %s\n", code_word(r));
    }
    screen_worker_.reset();
}

} // namespace vhs
