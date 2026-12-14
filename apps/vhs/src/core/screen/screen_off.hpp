/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.7.0: "Screen off during the run" (the owner's decisions of 2026-12-13; the launcher repo's report 064). While a time-lapse
 * runs in front with an interval of 30 s or more (the intervals where the camera sleeps) and the set-up page's switch is On, the
 * screen goes off (launcher.sock `screen off`, APP-CONTRACT 14; launcher 0.10.4 and later) after 10 s without a touch or a key, and
 * comes back at the first touch or key. Offered only where board.state's `requests` lists `screen` (not on a board without a
 * backlight to switch: HackBerry, an HDMI monitor, an older launcher). LVGL-free, tested in tests/test_screen_off.cpp.
 *
 * Adapted from Vinyl's Knock-knock (apps/vinyl/src/core/screen/knock.*, 0.8.x): BlankCover, ScreenWorker (Vinyl's
 * BacklightWorker) and screen_call are copies (marked "Vinyl" below); ScreenOff is VHS's own model in place of Vinyl's ScreenGate
 * and its three-tap runs. Vinyl's crash guard is not copied: the launcher restores the light about 1 s after VHS dies (contract 14).
 *
 *   ScreenOff        the state: Lit, PendingOff (`screen off` asked: the black cover is up, input wakes), Off, Waking (`screen on`
 *                    asked: the cover stays up and input only wakes until the launcher confirms; board fix of 2026-12-13). Fed every step with
 *                    the context (offered, the setting, the run, its interval, VHS in front with nothing to read: no dialog, no
 *                    toast) and with every touch and key. Its outputs say which request to send. Rules (the Controller's decisions
 *                    of 2026-12-13, docs/decisions.md):
 *                      - off only while screen_off_applies() and in front, after kScreenIdleMs without input (from the run's start,
 *                        the last touch or key, or the moment VHS was last not in front);
 *                      - a touch wakes (the light back at the press) and the cover stays until the finger lifts, so the waking
 *                        touch never presses what is under it;
 *                      - any key wakes; it is swallowed (with its repeats and its release) unless it is a volume, mute or media key:
 *                        those reach the launcher and VHS as always and wake too; brightness keys wake (swallowed);
 *                      - the run ends, VHS is hidden or quits, a dialog or a toast must show: the light back at once;
 *                      - no wake for the shots;
 *                      - a refused `off` (or no answer) keeps the screen on for the rest of the run, with one notice;
 *                      - the cover goes only when `on` is confirmed; when the worker's tries all fail (or nothing answers within
 *                        kScreenWakeGiveUpMs) the cover goes anyway, so the page shows even if the backlight stays off, and the next
 *                        touch or key sends `on` again (never a black screen with nothing left to bring the light back).
 *   BlankCover       when the UI shows, freezes, hides and thaws the black cover (Vinyl).
 *   ScreenWorker     the requests on a thread of their own, strictly one at a time: the newest wish (on or off) replaces one still
 *                    waiting and is sent right after the reply of the call in flight; a refused `on` is tried again (kScreenOnRetryMs,
 *                    within kScreenOnRetryTotalMs) until a newer wish comes. Vinyl's BacklightWorker made state-driven after the
 *                    board test of 2026-12-13 (a key within about 100 ms of `off`: `on` refused once, the screen left dark).
 */
#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace vhs {

constexpr std::int64_t kScreenIdleMs = 10000; /* the screen goes off this long after the last touch or key */
constexpr int kScreenFromIntervalS = 30;      /* only from this interval (the camera sleeps there: timelapse.hpp kTlSleepFromS) */
/* the set-up page's row and its grey line while the interval is under 30 s (the row is dimmed then) */
constexpr const char *kTlRowScreen = "Screen off during the run";
constexpr const char *kTlScreenFrom30 = "Works from 30 s intervals.";
/* the notice when the launcher would not switch the screen off (refused, busy, no answer): it stays on for the rest of the run */
constexpr const char *kNoticeScreenUnavailable = "Screen off is not available.";

/* The running note's sentence while the screen is about to go off (capture_page.cpp): "Screen off in 8 s. A touch or a key wakes it." */
std::string screen_off_note(std::int64_t off_in_ms);
/* The Square class's status line: "Screen off in 8 s" */
std::string screen_off_short(std::int64_t off_in_ms);

/* What a key does while the screen is off or going off (by its evdev code). PassThrough: the volume keys (KEY_VOLUMEUP,
 * KEY_VOLUMEDOWN, KEY_MUTE: the launcher acts on them) and the media keys (KEY_PLAYPAUSE, KEY_PLAYCD, KEY_PAUSECD, KEY_NEXTSONG,
 * KEY_PREVIOUSSONG, KEY_STOPCD): they reach the launcher and VHS as always, and wake. Wake: every other key, the brightness keys
 * included: it wakes and does nothing else. */
enum class ScreenKey { Wake, PassThrough };
ScreenKey screen_key_kind(std::uint32_t evdev);

/* What the model is told every step. */
struct ScreenContext {
    bool offered = false;  /* board.state's requests lists `screen` */
    bool enabled = false;  /* the set-up page's switch (settings.json timelapse_screen_off) */
    bool running = false;  /* a time-lapse run is on */
    int interval_s = 0;    /* its interval */
    bool front = false;    /* VHS shown, the Capture page with no dialog and no toast */
};
/* The run would switch the screen off (all but `front`): offered, On, running, an interval of 30 s or more. */
bool screen_off_applies(const ScreenContext &c);

/* Waking: the longest the cover waits for the answer to `on` (the worker's tries take about 2 s at most, a call 1.5 s): then the page
 * shows whatever the answer, and the next touch or key sends `on` again. */
constexpr std::int64_t kScreenWakeGiveUpMs = 4000;

class ScreenOff {
public:
    enum class State { Lit, PendingOff, Off, Waking };
    struct Out {
        bool send_off = false;  /* `screen off` (on the worker, with `tag`: its answer is matched by it) */
        bool send_on = false;   /* `screen on` (with `tag` too) */
        bool failed = false;    /* the light could not be switched off: the notice (once a run) */
        bool on_failed = false; /* `on` was not confirmed after the worker's tries (or in time): the page shows anyway; logged */
        std::uint64_t tag = 0;
        bool any() const { return send_off || send_on || failed || on_failed; }
    };
    struct KeyOut {
        bool swallow = false; /* the key goes no further (no LV_EVENT_KEYBOARD, no keypad, no shortcut) */
        Out out;
    };

    explicit ScreenOff(std::int64_t idle_ms = kScreenIdleMs) : idle_ms_(idle_ms) {}

    /* Every step: the context now. Switches off after the idle time, back on when it no longer applies or VHS is not in front. */
    Out update(const ScreenContext &c, std::int64_t now_ms);
    /* A finger down anywhere: the idle time starts again (and waits while it is down); while off (or going off) it wakes and the cover
     * stays until the finger is up (touch_release). */
    Out touch_press(std::int64_t now_ms);
    void touch_release(std::int64_t now_ms);
    /* A key event (state 0 released, 1 pressed, 2 repeat; the toolkit's key_item). */
    KeyOut key(std::uint32_t evdev, int state, std::int64_t now_ms);
    /* The worker's answer (code: 0 done, 1 refused, -1 no service; for `on` after its tries). An `off` refused or unanswered: Lit for
     * the rest of the run, `on` in case it got through after all, and the notice. Late answers (the screen was woken meanwhile) change
     * nothing. `on` confirmed: Waking -> Lit (the cover goes); `on` failed: Lit all the same (the cover goes, the page shows), and the
     * next touch or key sends `on` again. */
    Out result(bool on, int code, std::uint64_t tag);
    /* Every way out (the run's end, hidden, quit): the light back if VHS may have switched it off; nothing left swallowed. */
    Out restore();

    State state() const { return st_; }
    bool blocked() const { return st_ != State::Lit; }        /* off, going off or waking: input only wakes */
    bool waking() const { return st_ == State::Waking; }      /* `on` asked, not confirmed yet: the cover stays */
    bool dark() const { return st_ == State::Off || st_ == State::PendingOff; } /* off or going off: the next input wakes */
    bool light_unsure() const { return unsure_; }             /* an `on` not confirmed: the next touch or key sends it again */
    bool covered() const { return blocked() || holding_; }   /* the black cover is up */
    bool armed() const { return armed_; }                    /* the screen will go off: the running note counts down */
    std::int64_t off_in_ms(std::int64_t now_ms) const;       /* while armed and lit: the time left (0 when due) */
    bool failed_this_run() const { return failed_; }
    std::int64_t idle_ms() const { return idle_ms_; }

private:
    Out wake();   /* Off or PendingOff -> Waking, `on` */
    Out ask_on(); /* `on` with a new tag */
    std::int64_t idle_ms_;
    std::int64_t now_ = 0;          /* the last clock given (restore() and result() have none of their own) */
    std::int64_t waking_since_ = 0; /* Waking since */
    bool unsure_ = false;           /* the last `on` is not confirmed (sent outside Waking, or failed) */
    State st_ = State::Lit;
    bool armed_ = false;
    bool running_ = false;      /* the last context's run: a new run clears the failure */
    bool failed_ = false;       /* this run's `off` was refused: no more tries until the next run */
    bool holding_ = false;      /* the waking finger is still down */
    bool down_ = false;         /* a finger is down (the screen never goes off under it) */
    std::uint32_t wake_key_ = 0; /* the key that woke it: its repeats and release are swallowed too */
    std::int64_t quiet_from_ = 0; /* the idle time counts from here */
    std::uint64_t tag_ = 0, off_tag_ = 0, on_tag_ = 0; /* every request's tag; the last `off`'s and the last `on`'s */
};

/* The black cover (Vinyl's BlankCover, unchanged): shown at once, the drawing frozen at the next update (the black frame flushed
 * first), thawed and repainted on the way back; every freeze is matched by exactly one thaw (LVGL counts them, and the lifecycle
 * helper nests its own pair while VHS is hidden). */
class BlankCover {
public:
    struct Step {
        bool show = false, hide = false, freeze = false, thaw = false, repaint = false;
        bool any() const { return show || hide || freeze || thaw || repaint; }
    };
    Step update(bool covered, bool hidden);
    bool shown() const { return shown_; }
    bool frozen() const { return frozen_; }

private:
    bool shown_ = false, frozen_ = false;
};

/* The request (Vinyl): `screen off|on` to launcher.sock, 0 done, 1 refused, -1 no service, with time for the launcher's answer
 * (i915 panels hold a backlight write of 0 for the panel's off delay: Vinyl's board finding of 2026-11-20). */
constexpr int kScreenCallMs = 1500;
int screen_call(const std::string &socket_path, bool on, int timeout_ms = kScreenCallMs);
int launcher_screen_call(bool on); /* on launcher_socket_path() */

/* A refused (or unanswered) `on` is tried again after these pauses, while no newer wish has come, within kScreenOnRetryTotalMs from
 * the first try (board fix of 2026-12-13). */
const std::vector<int> &screen_on_retry_ms(); /* 100, 200, 400, 800 */
constexpr std::int64_t kScreenOnRetryTotalMs = 2000;

/* The requests on a worker thread, strictly one at a time (Vinyl's BacklightWorker, made state-driven): the worker holds the wished
 * state (on or off, with its tag); a wish that comes while a call is on its way is sent right after that call's reply (the newest wish
 * only: on then off, or off then on, in that order); `on` is tried again as above. One Result per call sequence: the final code and the
 * number of tries. */
class ScreenWorker {
public:
    using Call = std::function<int(bool on)>;
    struct Result {
        bool on = false;
        int code = -1;
        std::uint64_t tag = 0;
        int tries = 0;
    };
    explicit ScreenWorker(Call call, std::vector<int> on_retry_ms = screen_on_retry_ms(),
                          std::int64_t on_retry_total_ms = kScreenOnRetryTotalMs);
    ~ScreenWorker(); /* stop() */
    ScreenWorker(const ScreenWorker &) = delete;
    ScreenWorker &operator=(const ScreenWorker &) = delete;
    void request(bool on, std::uint64_t tag = 0);
    bool take(Result &out);
    /* the thread ends after the call it is in (what still waits is dropped); then call_now() is the only way */
    void stop();
    int call_now(bool on) { return call_ ? call_(on) : -1; } /* the exit path, after stop() */
    int calls() const;
    bool idle() const; /* nothing waits and no call is on its way */

private:
    void run();
    Call call_;
    std::vector<int> retry_ms_;
    std::int64_t retry_total_ms_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    bool want_on_ = true;          /* the newest wish */
    std::uint64_t want_tag_ = 0;
    std::uint64_t gen_ = 0;        /* +1 at every request() */
    std::uint64_t handled_ = 0;    /* the wish last sent (its call sequence finished) */
    std::deque<Result> done_;
    bool quit_ = false, busy_ = false;
    int calls_ = 0;
    std::thread th_;
};

} // namespace vhs
