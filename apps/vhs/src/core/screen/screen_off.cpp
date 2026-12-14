/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.7.0: Screen off during the run (see screen_off.hpp).
 */
#include "screen_off.hpp"

#include "launcher/launcher_link.hpp"
#include "timelapse/timelapse.hpp"

#include <algorithm>
#include <chrono>

namespace vhs {

/* ------------------------------------------------------------------------------------------------ the words */

std::string screen_off_note(std::int64_t off_in_ms)
{
    return "Screen off in " + tl_wait_text(off_in_ms) + ". A touch or a key wakes it.";
}

std::string screen_off_short(std::int64_t off_in_ms)
{
    return "Screen off in " + tl_wait_text(off_in_ms);
}

/* ------------------------------------------------------------------------------------------------ the keys */

ScreenKey screen_key_kind(std::uint32_t evdev)
{
    switch (evdev) {
    case 113: /* KEY_MUTE */
    case 114: /* KEY_VOLUMEDOWN */
    case 115: /* KEY_VOLUMEUP */
    case 163: /* KEY_NEXTSONG */
    case 164: /* KEY_PLAYPAUSE */
    case 165: /* KEY_PREVIOUSSONG */
    case 166: /* KEY_STOPCD */
    case 200: /* KEY_PLAYCD */
    case 201: /* KEY_PAUSECD */
        return ScreenKey::PassThrough;
    default: return ScreenKey::Wake; /* KEY_BRIGHTNESSDOWN (224) and KEY_BRIGHTNESSUP (225) too: the user wants light */
    }
}

/* ------------------------------------------------------------------------------------------------ the model */

bool screen_off_applies(const ScreenContext &c)
{
    return c.offered && c.enabled && c.running && c.interval_s >= kScreenFromIntervalS;
}

ScreenOff::Out ScreenOff::ask_on()
{
    Out o;
    o.send_on = true;
    o.tag = on_tag_ = ++tag_;
    return o;
}

ScreenOff::Out ScreenOff::wake()
{
    if (!dark()) return Out{}; /* lit, or `on` already asked (Waking) */
    st_ = State::Waking;       /* the cover stays until the launcher confirms */
    waking_since_ = now_;
    return ask_on();
}

ScreenOff::Out ScreenOff::update(const ScreenContext &c, std::int64_t now_ms)
{
    Out o;
    now_ = now_ms;
    if (st_ == State::Waking && now_ms - waking_since_ >= kScreenWakeGiveUpMs) {
        /* no answer to `on` in time: the cover goes all the same (the page shows), the next touch or key tries again */
        st_ = State::Lit;
        unsure_ = true;
        quiet_from_ = now_ms;
        o.on_failed = true;
    }
    if (c.running && !running_) { /* a new run: a failure of the last one is forgotten, the idle time starts now */
        failed_ = false;
        quiet_from_ = now_ms;
    }
    if (!c.running) failed_ = false;
    running_ = c.running;
    const bool eligible = screen_off_applies(c) && c.front;
    armed_ = eligible && !failed_;
    if (!eligible) {
        /* the run ended, the setting went Off, VHS is not in front, a dialog or a toast shows: the light back at once; the idle time
         * starts again when it applies once more */
        const Out w = wake();
        if (w.send_on) {
            o.send_on = true;
            o.tag = w.tag;
        }
        quiet_from_ = now_ms;
        return o;
    }
    if (st_ == State::Lit && !holding_ && !down_ && !failed_ && now_ms - quiet_from_ >= idle_ms_) {
        st_ = State::PendingOff;
        o.send_off = true;
        o.tag = off_tag_ = ++tag_;
    }
    return o;
}

ScreenOff::Out ScreenOff::touch_press(std::int64_t now_ms)
{
    now_ = now_ms;
    quiet_from_ = now_ms;
    down_ = true;
    if (!blocked()) return unsure_ ? ask_on() : Out{}; /* the last `on` failed: this touch tries again (the page is shown) */
    holding_ = true; /* the cover stays until the finger lifts (and the light is confirmed): the waking touch presses nothing */
    return wake();
}

void ScreenOff::touch_release(std::int64_t now_ms)
{
    now_ = now_ms;
    quiet_from_ = now_ms;
    down_ = false;
    holding_ = false;
}

ScreenOff::KeyOut ScreenOff::key(std::uint32_t evdev, int state, std::int64_t now_ms)
{
    KeyOut k;
    now_ = now_ms;
    quiet_from_ = now_ms;
    if (wake_key_ != 0 && evdev == wake_key_) {
        if (state == 1) {
            wake_key_ = 0; /* a fresh press of it: its release was lost (a hide): it counts as any key below */
        } else {
            k.swallow = true; /* the waking key's repeats and its release */
            if (state == 0) wake_key_ = 0;
            return k;
        }
    }
    if (!blocked()) {
        if (unsure_ && state == 1) k.out = ask_on(); /* the last `on` failed: this key tries again, and acts as always */
        return k;
    }
    if (state == 0) return k; /* the release of a key pressed before the screen went off: the keypad must see it; it wakes nothing */
    k.out = wake(); /* nothing more while Waking: `on` is on its way, the key only goes no further */
    if (screen_key_kind(evdev) == ScreenKey::PassThrough) return k; /* volume, mute, media: the launcher and VHS act as always */
    k.swallow = true;
    if (state == 1) wake_key_ = evdev;
    return k;
}

ScreenOff::Out ScreenOff::result(bool on, int code, std::uint64_t tag)
{
    Out o;
    if (on) {
        if (tag != on_tag_) return o; /* an older `on`: a newer one is on its way */
        if (code == 0) {
            unsure_ = false;
            if (st_ == State::Waking) st_ = State::Lit; /* the light is back: the cover goes */
            return o;
        }
        /* the worker's tries all failed: never a black cover with nothing left to bring the light back. The page shows (even if the
         * backlight stays off) and the next touch or key sends `on` again */
        unsure_ = true;
        o.on_failed = true;
        if (st_ == State::Waking) {
            st_ = State::Lit;
            quiet_from_ = now_;
        }
        return o;
    }
    if (st_ != State::PendingOff || tag != off_tag_) return o; /* a late answer (woken meanwhile: Waking, its `on` follows) */
    if (code == 0) {
        st_ = State::Off;
        unsure_ = false;
        return o;
    }
    /* refused, busy or no answer: the screen stayed on; the input comes back, and `on` in case the `off` did get through */
    st_ = State::Lit;
    failed_ = true;
    armed_ = false;
    o = ask_on();
    unsure_ = true;
    o.failed = true;
    return o;
}

ScreenOff::Out ScreenOff::restore()
{
    Out o = wake();
    holding_ = false;
    armed_ = false;
    return o;
}

std::int64_t ScreenOff::off_in_ms(std::int64_t now_ms) const
{
    if (!armed_ || blocked() || holding_) return 0;
    if (down_) return idle_ms_;
    return std::max<std::int64_t>(0, idle_ms_ - (now_ms - quiet_from_));
}

/* ------------------------------------------------------------------------------------------------ the black cover (Vinyl) */

BlankCover::Step BlankCover::update(bool covered, bool hidden)
{
    Step s;
    if (covered) {
        if (!shown_) {
            shown_ = true;
            s.show = true;
        } else if (!frozen_ && !hidden) {
            frozen_ = true;
            s.freeze = true;
        }
        return s;
    }
    if (shown_) {
        shown_ = false;
        s.hide = true;
        if (frozen_) {
            frozen_ = false;
            s.thaw = true;
        }
        s.repaint = !hidden;
    }
    return s;
}

/* ------------------------------------------------------------------------------------------------ the request (Vinyl) */

const std::vector<int> &screen_on_retry_ms()
{
    static const std::vector<int> k = {100, 200, 400, 800};
    return k;
}

int screen_call(const std::string &socket_path, bool on, int timeout_ms)
{
    return launcher_call(socket_path, on ? "screen on" : "screen off", nullptr, timeout_ms);
}

int launcher_screen_call(bool on)
{
    return screen_call(launcher_socket_path(), on);
}

/* ------------------------------------------------------------------------------------------------ the worker (Vinyl) */

ScreenWorker::ScreenWorker(Call call, std::vector<int> on_retry_ms, std::int64_t on_retry_total_ms)
    : call_(std::move(call)), retry_ms_(std::move(on_retry_ms)), retry_total_ms_(on_retry_total_ms)
{
    th_ = std::thread([this] { run(); });
}

ScreenWorker::~ScreenWorker()
{
    stop();
}

void ScreenWorker::request(bool on, std::uint64_t tag)
{
    {
        std::lock_guard<std::mutex> g(mu_);
        if (quit_) return;
        want_on_ = on; /* only the newest wish counts: one still waiting is replaced; one on its way is followed by this one */
        want_tag_ = tag;
        ++gen_;
    }
    cv_.notify_all();
}

bool ScreenWorker::take(Result &out)
{
    std::lock_guard<std::mutex> g(mu_);
    if (done_.empty()) return false;
    out = done_.front();
    done_.pop_front();
    return true;
}

int ScreenWorker::calls() const
{
    std::lock_guard<std::mutex> g(mu_);
    return calls_;
}

bool ScreenWorker::idle() const
{
    std::lock_guard<std::mutex> g(mu_);
    return gen_ == handled_ && !busy_;
}

void ScreenWorker::stop()
{
    {
        std::lock_guard<std::mutex> g(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
}

void ScreenWorker::run()
{
    using clock = std::chrono::steady_clock;
    for (;;) {
        bool on = false;
        std::uint64_t tag = 0, gen = 0;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [&] { return quit_ || gen_ != handled_; });
            if (quit_) return;
            on = want_on_;
            tag = want_tag_;
            gen = gen_;
            busy_ = true;
        }
        const clock::time_point t0 = clock::now();
        int code = -1, tries = 0;
        for (std::size_t i = 0;; ++i) {
            code = call_ ? call_(on) : -1;
            ++tries;
            {
                std::lock_guard<std::mutex> g(mu_);
                ++calls_;
            }
            if (!on || code == 0 || i >= retry_ms_.size()) break;
            const std::int64_t spent = std::chrono::duration_cast<std::chrono::milliseconds>(clock::now() - t0).count();
            if (spent + retry_ms_[i] > retry_total_ms_) break;
            std::unique_lock<std::mutex> lk(mu_);
            /* a newer wish (or the stop) ends the tries: it is handled next */
            if (cv_.wait_for(lk, std::chrono::milliseconds(retry_ms_[i]), [&] { return quit_ || gen_ != gen; })) break;
        }
        {
            std::lock_guard<std::mutex> g(mu_);
            busy_ = false;
            handled_ = gen; /* a wish that came meanwhile (gen_ moved on) is sent at the next turn, right after this reply */
            done_.push_back(Result{on, code, tag, tries});
        }
    }
}

} // namespace vhs
