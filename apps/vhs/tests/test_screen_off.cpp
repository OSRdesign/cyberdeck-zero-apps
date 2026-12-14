/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, 0.7.0: Screen off during the run (core/screen/screen_off.hpp, core/app/controller_screen.cpp). The model on a simulated
 * clock first (the idle time, the interval gate, VHS not in front and a toast, the wake by touch with the cover until the finger lifts,
 * the keys: swallowed, passed on, repeats and releases; the launcher's answers, late or refused; restore), the words, the black cover's
 * steps and the worker; the setting in settings.json; then the controller with the fake camera and a recording fake of the request (a
 * board that offers `screen` and one that does not, the interval gate, the setting Off, a refusal, every end of the run, the exit).
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "jpeg/turbojpeg.hpp"
#include "live/clock.hpp"
#include "record/av_libs.hpp"
#include "screen/screen_off.hpp"
#include "settings/settings.hpp"
#include "timelapse/timelapse.hpp"

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>

using namespace vhs;

namespace {

using State = ScreenOff::State;

ScreenContext ctx(int interval_s = 30, bool front = true, bool running = true, bool enabled = true, bool offered = true)
{
    ScreenContext c;
    c.offered = offered;
    c.enabled = enabled;
    c.running = running;
    c.interval_s = interval_s;
    c.front = front;
    return c;
}

/* a model switched off at `t` (the run started 10 s before), its `off` answered ok */
void off_at(ScreenOff &m, std::int64_t t)
{
    m.update(ctx(), t - 10000);
    const ScreenOff::Out o = m.update(ctx(), t);
    m.result(false, 0, o.tag);
}

/* the launcher confirms the `on` of o: Waking -> Lit */
void lit(ScreenOff &m, const ScreenOff::Out &o)
{
    CHECK(o.send_on);
    CHECK(!m.result(true, 0, o.tag).any());
    CHECK(m.state() == State::Lit);
}

/* ------------------------------------------------------------------------------------------------ the model */

void idle_timer()
{
    ScreenOff m;
    CHECK_EQ(m.idle_ms(), kScreenIdleMs);
    CHECK_EQ(kScreenIdleMs, static_cast<std::int64_t>(10000));
    const ScreenContext c = ctx();
    CHECK(!m.update(c, 1000).any()); /* the run starts at 1 s */
    CHECK(m.armed());
    CHECK_EQ(m.off_in_ms(1000), static_cast<std::int64_t>(10000));
    CHECK(!m.update(c, 10999).any());
    CHECK_EQ(m.off_in_ms(10999), static_cast<std::int64_t>(1));
    ScreenOff::Out o = m.update(c, 11000); /* 10 s without input */
    CHECK(o.send_off && !o.send_on && !o.failed);
    CHECK_EQ(o.tag, 1ull);
    CHECK(m.state() == State::PendingOff);
    CHECK(m.blocked() && m.covered());
    CHECK_EQ(m.off_in_ms(11000), static_cast<std::int64_t>(0));
    CHECK(!m.result(false, 0, 1).any());
    CHECK(m.state() == State::Off);
    CHECK(!m.update(c, 60000).any()); /* nothing more while off: no wake for the shots */
    CHECK(m.state() == State::Off);

    /* input moves the idle time: a key at 5 s, a touch at 12 s */
    ScreenOff k;
    k.update(c, 0);
    CHECK(!k.key(30, 1, 5000).swallow); /* KEY_A while lit: it goes on as always */
    k.key(30, 0, 5100);
    CHECK(!k.update(c, 15000).any());
    CHECK_EQ(k.off_in_ms(15000), static_cast<std::int64_t>(100));
    k.touch_press(12000 + 3100);
    CHECK(!k.covered()); /* a touch while lit only counts as input */
    CHECK(!k.update(c, 40000).any()); /* never off under a finger */
    CHECK_EQ(k.off_in_ms(40000), static_cast<std::int64_t>(10000));
    k.touch_release(40000);
    CHECK(!k.update(c, 49999).any());
    CHECK(k.update(c, 50000).send_off);

    /* a shorter idle (the tests' and nothing else's) */
    ScreenOff q(300);
    q.update(c, 0);
    CHECK(q.update(c, 300).send_off);
}

void interval_gate()
{
    /* only from 30 s (the intervals where the camera sleeps); every shorter interval of the list never */
    CHECK_EQ(kScreenFromIntervalS, kTlSleepFromS);
    for (int v : tl_intervals()) {
        ScreenOff m;
        m.update(ctx(v), 0);
        const bool off = m.update(ctx(v), 20000).send_off;
        CHECK_EQ(off, v >= 30);
        CHECK_EQ(m.armed(), v >= 30);
        CHECK_EQ(screen_off_applies(ctx(v)), v >= 30);
    }
    /* not offered (a board without `screen`), the setting Off, no run: never */
    for (const ScreenContext &c : {ctx(30, true, true, true, false), ctx(30, true, true, false, true), ctx(30, true, false, true, true)}) {
        ScreenOff m;
        m.update(c, 0);
        CHECK(!m.update(c, 60000).any());
        CHECK(!m.armed());
        CHECK_EQ(m.off_in_ms(60000), static_cast<std::int64_t>(0));
    }
}

void front_and_toasts()
{
    /* VHS not in front (a dialog, a toast): not off; the idle time starts again when it is back */
    ScreenOff m;
    m.update(ctx(), 0);
    CHECK(!m.update(ctx(30, false), 9000).any());
    CHECK(!m.armed());
    CHECK(!m.update(ctx(30, false), 30000).any());
    CHECK(!m.update(ctx(), 30250).any());
    CHECK(!m.update(ctx(), 39999).any()); /* 10 s from the last step it was not in front */
    CHECK(m.update(ctx(), 40000).send_off);
    /* a dialog or a toast while off: the light back at once */
    ScreenOff n;
    off_at(n, 10000);
    ScreenOff::Out o = n.update(ctx(30, false), 11000);
    CHECK(o.send_on && !o.send_off);
    CHECK(n.covered() && n.waking()); /* the cover stays until the light is confirmed */
    lit(n, o);
    CHECK(!n.covered());
    CHECK(n.update(ctx(), 21000).send_off); /* and off again 10 s after it went */
    /* the run ends while off (any end): the light back at once */
    ScreenOff e;
    off_at(e, 10000);
    o = e.update(ctx(30, true, false), 12000);
    CHECK(o.send_on);
    CHECK(!e.armed());
    lit(e, o);
    CHECK(!e.covered());
    /* the setting goes Off while it runs (not possible from the UI during a run; the model holds anyway) */
    ScreenOff s;
    off_at(s, 10000);
    CHECK(s.update(ctx(30, true, true, false), 12000).send_on);
}

void touch_wake()
{
    ScreenOff m;
    off_at(m, 10000);
    ScreenOff::Out o = m.touch_press(12000);
    CHECK(o.send_on && !o.send_off);
    CHECK(m.state() == State::Waking);
    CHECK(m.blocked() && m.covered());
    lit(m, o);
    CHECK(!m.blocked());
    CHECK(m.covered()); /* the cover stays until the finger lifts: the waking touch presses nothing */
    CHECK(!m.update(ctx(), 30000).any()); /* never off while the finger is down */
    m.touch_release(30000);
    CHECK(!m.covered());
    CHECK(!m.update(ctx(), 39999).any());
    CHECK(m.update(ctx(), 40000).send_off);
    /* a touch while going off (the answer not in yet) wakes too; the late `ok` changes nothing */
    ScreenOff p;
    p.update(ctx(), 0);
    o = p.update(ctx(), 10000);
    const std::uint64_t tag = o.tag;
    o = p.touch_press(10100);
    CHECK(o.send_on);
    p.touch_release(10200);
    CHECK(!p.result(false, 0, tag).any());
    CHECK(p.state() == State::Waking && p.covered()); /* the late `ok` to `off`: still waiting for `on` */
    lit(p, o);
    CHECK(!p.covered());
}

void keys()
{
    /* the kinds: volume, mute and media keys go on; every other key (brightness included) only wakes */
    for (std::uint32_t k : {113u, 114u, 115u, 163u, 164u, 165u, 166u, 200u, 201u}) CHECK(screen_key_kind(k) == ScreenKey::PassThrough);
    for (std::uint32_t k : {1u, 28u, 57u, 30u, 19u, 31u, 103u, 108u, 224u, 225u, 15u, 125u}) CHECK(screen_key_kind(k) == ScreenKey::Wake);

    /* Enter while off: it wakes and goes no further, with its repeats and its release; the next press acts */
    ScreenOff m;
    off_at(m, 10000);
    ScreenOff::KeyOut k = m.key(28, 1, 11000);
    CHECK(k.swallow);
    CHECK(k.out.send_on);
    CHECK(m.covered() && m.waking());
    const ScreenOff::Out woke = k.out;
    CHECK(m.key(28, 2, 11300).swallow);
    CHECK(!m.key(28, 2, 11330).out.any());
    CHECK(m.key(28, 0, 11400).swallow);
    /* another key while waiting for the light: it goes no further and asks nothing more */
    k = m.key(30, 1, 11450);
    CHECK(k.swallow && !k.out.any());
    CHECK(m.key(30, 0, 11460).swallow);
    lit(m, woke);
    CHECK(!m.covered());
    k = m.key(28, 1, 12000);
    CHECK(!k.swallow && !k.out.any());
    CHECK(!m.key(28, 0, 12100).swallow);

    /* volume up while off: the launcher acts on it as always (not swallowed), and the screen wakes */
    ScreenOff v;
    off_at(v, 10000);
    k = v.key(115, 1, 11000);
    CHECK(!k.swallow);
    CHECK(k.out.send_on);
    CHECK(!v.key(115, 0, 11100).swallow);
    /* a media key the same */
    ScreenOff md;
    off_at(md, 10000);
    k = md.key(164, 1, 11000);
    CHECK(!k.swallow && k.out.send_on);
    /* brightness up: it wakes (the user wants light) and does nothing else */
    ScreenOff b;
    off_at(b, 10000);
    k = b.key(225, 1, 11000);
    CHECK(k.swallow && k.out.send_on);
    /* Esc while off: it only wakes (the run's question comes with the next Esc) */
    ScreenOff esc;
    off_at(esc, 10000);
    k = esc.key(1, 1, 11000);
    CHECK(k.swallow);
    CHECK(esc.key(1, 0, 11050).swallow);
    lit(esc, k.out);
    CHECK(!esc.key(1, 1, 11500).swallow);

    /* the release of a key pressed before the screen went off goes on (the keypad must see it) and wakes nothing */
    ScreenOff r;
    r.update(ctx(), 0);
    r.key(42, 1, 100); /* Shift down, no repeats */
    const ScreenOff::Out o = r.update(ctx(), 10100);
    r.result(false, 0, o.tag);
    CHECK(r.state() == State::Off);
    k = r.key(42, 0, 11000);
    CHECK(!k.swallow && !k.out.any());
    CHECK(r.state() == State::Off);
    /* a repeat of a key held from before: it wakes, swallowed; its release goes on */
    k = r.key(57, 2, 12000);
    CHECK(k.swallow && k.out.send_on);
    CHECK(!r.key(57, 0, 12100).swallow);

    /* a waking key whose release was lost (VHS hidden meanwhile): its next press counts as any key */
    ScreenOff l;
    off_at(l, 10000);
    k = l.key(30, 1, 11000);
    CHECK(k.swallow);
    lit(l, k.out);
    k = l.key(30, 1, 15000);
    CHECK(!k.swallow && !k.out.any());
}

void answers()
{
    /* refused (or no answer): the screen stays on for the rest of the run, `on` in case it got through, one notice */
    ScreenOff m;
    m.update(ctx(), 0);
    ScreenOff::Out o = m.update(ctx(), 10000);
    o = m.result(false, 1, o.tag);
    CHECK(o.failed && o.send_on && !o.send_off);
    CHECK(m.state() == State::Lit);
    CHECK(!m.armed() && m.failed_this_run());
    CHECK(m.light_unsure()); /* until that `on` is confirmed */
    CHECK(!m.result(true, 0, o.tag).any());
    CHECK(!m.light_unsure());
    CHECK(!m.update(ctx(), 30000).any());
    CHECK(!m.armed());
    CHECK(!m.update(ctx(), 90000).any());
    /* the next run tries again */
    m.update(ctx(30, true, false), 91000);
    CHECK(!m.failed_this_run());
    m.update(ctx(), 92000);
    CHECK(m.armed());
    CHECK(m.update(ctx(), 102000).send_off);
    /* no service (-1) is a failure too; answers to `on` and stale tags change nothing */
    ScreenOff n;
    n.update(ctx(), 0);
    o = n.update(ctx(), 10000);
    CHECK(!n.result(true, 0, 0).any());
    CHECK(!n.result(false, 0, o.tag + 7).any());
    CHECK(n.state() == State::PendingOff);
    CHECK(n.result(false, -1, o.tag).failed);
    /* the tags go up with every `off` */
    ScreenOff t;
    t.update(ctx(), 0);
    const std::uint64_t first = t.update(ctx(), 10000).tag;
    o = t.touch_press(10100);
    t.touch_release(10100);
    lit(t, o);
    const std::uint64_t second = t.update(ctx(), 20100).tag;
    CHECK(o.tag == first + 1 && second == first + 2); /* one counter for `off` and `on` */
}

void restore_and_cover()
{
    ScreenOff m;
    CHECK(!m.restore().any()); /* lit: nothing to send */
    off_at(m, 10000);
    ScreenOff::Out o = m.restore(); /* hidden, quit */
    CHECK(o.send_on);
    CHECK(!m.armed());
    lit(m, o);
    CHECK(!m.covered());
    /* restore while the waking finger is still down: the cover goes too once lit (the press belongs to the cover: nothing under it is
     * clicked) */
    ScreenOff h;
    off_at(h, 10000);
    o = h.touch_press(11000);
    CHECK(h.covered());
    CHECK(!h.restore().any()); /* `on` is already on its way */
    lit(h, o);
    CHECK(!h.covered());

    /* the black cover's steps (Vinyl's BlankCover) */
    BlankCover c;
    BlankCover::Step s = c.update(true, false);
    CHECK(s.show && !s.freeze);
    s = c.update(true, false);
    CHECK(s.freeze && !s.show);
    CHECK(!c.update(true, false).any());
    s = c.update(false, false);
    CHECK(s.hide && s.thaw && s.repaint);
    CHECK(!c.update(false, false).any());
    /* hidden: never frozen, hidden without a repaint (the lifecycle's show repaints) */
    BlankCover d;
    d.update(true, false);
    CHECK(!d.update(true, true).freeze);
    s = d.update(false, true);
    CHECK(s.hide && !s.thaw && !s.repaint);
}

/* The board test of 2026-12-13 (seveninch): a key or a touch within about 100 ms of `off`: `on` was refused and the screen stayed dark
 * with the cover down. Now: the cover stays until `on` is confirmed; a failed `on` drops the cover and the next input asks again. */
void races()
{
    /* 1. `off` on its way, a key (R) at once: Waking; the late `ok` to `off` changes nothing; the confirmed `on` takes the cover away */
    ScreenOff m;
    m.update(ctx(), 0);
    const ScreenOff::Out off = m.update(ctx(), 10000);
    CHECK(off.send_off && m.state() == State::PendingOff);
    ScreenOff::KeyOut k = m.key(19, 1, 10050);
    CHECK(k.swallow && k.out.send_on && k.out.tag == off.tag + 1);
    CHECK(m.waking() && m.covered());
    CHECK(!m.result(false, 0, off.tag).any());
    CHECK(m.waking() && m.covered());
    CHECK(!m.update(ctx(), 10300).any()); /* no new `off` while waiting */
    CHECK(!m.result(true, 0, k.out.tag).any());
    CHECK(m.state() == State::Lit && !m.covered() && !m.light_unsure());

    /* 2. `on` refused after the worker's tries: the cover goes all the same (the page shows), logged; the next touch and the next key ask
     * again (not swallowed, no cover); a stale answer changes nothing; the confirmed one ends it */
    ScreenOff r;
    off_at(r, 10000);
    ScreenOff::Out o = r.touch_press(11000);
    r.touch_release(11100);
    CHECK(r.covered());
    o = r.result(true, 1, o.tag);
    CHECK(o.on_failed && !o.send_on);
    CHECK(r.state() == State::Lit && !r.covered() && r.light_unsure());
    const ScreenOff::Out again = r.touch_press(12000);
    CHECK(again.send_on && !r.covered());
    r.touch_release(12050);
    k = r.key(30, 1, 12100);
    CHECK(!k.swallow && k.out.send_on && k.out.tag == again.tag + 1);
    r.key(30, 0, 12150);
    CHECK(!r.result(true, 0, again.tag).any()); /* the older one */
    CHECK(r.light_unsure());
    CHECK(!r.result(true, 0, k.out.tag).any());
    CHECK(!r.light_unsure());
    CHECK(!r.key(30, 1, 12300).out.any());
    /* the idle time counts from the last input: off again, and the next wake asks `on` as usual */
    CHECK(r.update(ctx(), 22300).send_off);

    /* 3. no answer at all: after kScreenWakeGiveUpMs the cover goes (never a black cover for good) */
    ScreenOff g;
    off_at(g, 10000);
    k = g.key(57, 1, 11000);
    CHECK(g.waking());
    CHECK(!g.update(ctx(), 11000 + kScreenWakeGiveUpMs - 1).any());
    CHECK(g.covered());
    o = g.update(ctx(), 11000 + kScreenWakeGiveUpMs);
    CHECK(o.on_failed && !g.covered() && g.light_unsure());
    CHECK(!g.update(ctx(), 11000 + kScreenWakeGiveUpMs + 9999).any()); /* the page shows for the idle time */
    o = g.update(ctx(), 11000 + kScreenWakeGiveUpMs + 10000);
    CHECK(o.send_off);
    CHECK(!g.result(false, 0, o.tag).any());
    CHECK(g.state() == State::Off && !g.light_unsure());
}

/* the fake request for the worker: the calls in order, each `on` refused while refuse_on > 0, each call taking delay_ms */
struct FakeLauncher {
    std::mutex m;
    std::vector<std::string> log;
    int refuse_on = 0, off_code = 0, delay_ms = 0;
    std::atomic<int> in_call{0};
    ScreenWorker::Call call()
    {
        return [this](bool on) {
            int code = 0, delay = 0;
            {
                std::lock_guard<std::mutex> g(m);
                if (on && refuse_on > 0) {
                    --refuse_on;
                    code = 1;
                } else if (!on) {
                    code = off_code;
                }
                log.push_back(std::string(on ? "on" : "off") + (code ? "!" : ""));
                delay = delay_ms;
            }
            ++in_call;
            if (delay) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
            return code;
        };
    }
    std::vector<std::string> get()
    {
        std::lock_guard<std::mutex> g(m);
        return log;
    }
};

void worker_races()
{
    /* 1. `on` asked while `off` is on its way: sent right after the `off` reply, in that order, one answer each */
    {
        FakeLauncher f;
        f.delay_ms = 150;
        ScreenWorker w(f.call());
        w.request(false, 1);
        CHECK(wait_for(2000, [&] { return f.in_call.load() == 1; }));
        w.request(true, 2);
        CHECK(wait_for(3000, [&] { return w.idle() && w.calls() == 2; }));
        CHECK_EQ(f.get(), std::vector<std::string>({"off", "on"}));
        ScreenWorker::Result r;
        CHECK(w.take(r) && !r.on && r.code == 0 && r.tag == 1ull);
        CHECK(w.take(r) && r.on && r.code == 0 && r.tag == 2ull && r.tries == 1);
    }
    /* 2. the inverse: `off` asked while `on` is on its way */
    {
        FakeLauncher f;
        f.delay_ms = 150;
        ScreenWorker w(f.call());
        w.request(true, 3);
        CHECK(wait_for(2000, [&] { return f.in_call.load() == 1; }));
        w.request(false, 4);
        CHECK(wait_for(3000, [&] { return w.idle() && w.calls() == 2; }));
        CHECK_EQ(f.get(), std::vector<std::string>({"on", "off"}));
        ScreenWorker::Result r;
        CHECK(w.take(r) && r.on && r.tag == 3ull);
        CHECK(w.take(r) && !r.on && r.tag == 4ull);
    }
    /* 3. `on` refused twice, then done: three tries, one answer (ok) */
    {
        FakeLauncher f;
        f.refuse_on = 2;
        ScreenWorker w(f.call());
        w.request(true, 5);
        CHECK(wait_for(3000, [&] { return w.idle() && w.calls() == 3; }));
        CHECK_EQ(f.get(), std::vector<std::string>({"on!", "on!", "on"}));
        ScreenWorker::Result r;
        CHECK(w.take(r) && r.on && r.code == 0 && r.tries == 3 && r.tag == 5ull);
        CHECK(!w.take(r));
    }
    /* 4. `on` refused every time: five tries (100, 200, 400, 800 ms apart) within about 2 s, then the refusal */
    {
        FakeLauncher f;
        f.refuse_on = 100;
        ScreenWorker w(f.call());
        const std::int64_t t0 = mono_ms();
        w.request(true, 6);
        CHECK(wait_for(4000, [&] { return w.idle() && w.calls() == 5; }));
        const std::int64_t spent = mono_ms() - t0;
        CHECK(spent >= 1400 && spent <= kScreenOnRetryTotalMs + 600);
        ScreenWorker::Result r;
        CHECK(w.take(r) && r.on && r.code == 1 && r.tries == 5);
        CHECK_EQ(w.calls(), 5);
    }
    /* 5. a newer wish while `on` waits to be tried again: the tries end, the newer one is sent */
    {
        FakeLauncher f;
        f.refuse_on = 100;
        ScreenWorker w(f.call(), {300, 300, 300});
        w.request(true, 7);
        CHECK(wait_for(2000, [&] { return w.calls() == 1; }));
        w.request(false, 8);
        CHECK(wait_for(2000, [&] { return w.idle() && w.calls() == 2; }));
        CHECK_EQ(f.get(), std::vector<std::string>({"on!", "off"}));
        ScreenWorker::Result r;
        CHECK(w.take(r) && r.on && r.code == 1 && r.tries == 1 && r.tag == 7ull);
        CHECK(w.take(r) && !r.on && r.code == 0 && r.tag == 8ull);
    }
    /* 6. the stop during the pauses: no more tries */
    {
        FakeLauncher f;
        f.refuse_on = 100;
        ScreenWorker w(f.call(), {1000, 1000});
        w.request(true, 9);
        CHECK(wait_for(2000, [&] { return w.calls() == 1; }));
        const std::int64_t t0 = mono_ms();
        w.stop();
        CHECK(mono_ms() - t0 < 500);
        CHECK_EQ(w.calls(), 1);
    }
}

void words()
{
    CHECK_EQ(screen_off_note(10000), std::string("Screen off in 10 s. A touch or a key wakes it."));
    CHECK_EQ(screen_off_note(7200), std::string("Screen off in 8 s. A touch or a key wakes it."));
    CHECK_EQ(screen_off_short(3000), std::string("Screen off in 3 s"));
    CHECK_EQ(std::string(kTlRowScreen), std::string("Screen off during the run"));
    CHECK_EQ(std::string(kTlScreenFrom30), std::string("Works from 30 s intervals."));
    const TlStop hand = tl_stop_of("hand");
    /* the running note: the last sentence replaced while armed, the rest as always */
    CHECK_EQ(tl_running_note(30, hand, 186000, UINT64_MAX, true, screen_off_note(9000)),
             std::string("30 s interval, until you stop. 186 KB so far. Screen off in 9 s. A touch or a key wakes it."));
    CHECK_EQ(tl_running_note(30, hand, 186000, UINT64_MAX, true),
             std::string("30 s interval, until you stop. 186 KB so far. The last picture is not shown while the camera sleeps."));
    const std::string awake = tl_running_note(30, hand, 186000, 7900000000ull, false, screen_off_note(9000));
    CHECK(awake.find(" left. Screen off in 9 s. A touch or a key wakes it.") != std::string::npos);
    CHECK(awake.find("Stop with") == std::string::npos);
}

void worker()
{
    struct Log {
        std::mutex m;
        std::vector<int> calls;
    };
    auto log = std::make_shared<Log>();
    ScreenWorker w([log](bool on) {
        std::lock_guard<std::mutex> g(log->m);
        log->calls.push_back(on ? 1 : 0);
        return on ? 0 : 1;
    });
    w.request(false, 7);
    CHECK(wait_for(2000, [&] { return w.idle() && w.calls() == 1; }));
    ScreenWorker::Result r;
    CHECK(w.take(r));
    CHECK(!r.on && r.code == 1 && r.tag == 7ull);
    CHECK(!w.take(r));
    w.request(true);
    CHECK(wait_for(2000, [&] { return w.idle() && w.calls() == 2; }));
    w.stop();
    w.request(false, 8); /* after stop(): dropped */
    CHECK_EQ(w.calls(), 2);
    CHECK_EQ(w.call_now(true), 0);
    std::lock_guard<std::mutex> g(log->m);
    CHECK_EQ(log->calls.size(), static_cast<std::size_t>(3));
}

/* ------------------------------------------------------------------------------------------------ the setting */

void setting()
{
    Settings s;
    CHECK(!s.timelapse_screen_off);
    std::string j = settings_to_json(s, nullptr);
    CHECK(j.find("timelapse_screen_off") == std::string::npos); /* the default is not written */
    s.timelapse_screen_off = true;
    j = settings_to_json(s, nullptr);
    CHECK(j.find("\"timelapse_screen_off\"") != std::string::npos);
    Settings back;
    CHECK(settings_from_json(j, back, nullptr));
    CHECK(back.timelapse_screen_off);
    CHECK(back == s);
    /* a file of 0.6.x (no key), a badly typed value: Off; other keys kept as they are */
    Settings old;
    CHECK(settings_from_json(R"({"timelapse_interval_s":30,"timelapse_lock":true})", old, nullptr));
    CHECK(!old.timelapse_screen_off);
    CHECK_EQ(old.timelapse_interval_s, 30);
    CHECK(old.timelapse_lock);
    Settings bad;
    CHECK(settings_from_json(R"({"timelapse_screen_off":"yes"})", bad, nullptr));
    CHECK(!bad.timelapse_screen_off);
    /* Off again: the key goes, an unknown key stays */
    json::Value raw;
    Settings r;
    CHECK(settings_from_json(R"({"timelapse_screen_off":true,"future_key":3})", r, &raw));
    CHECK(r.timelapse_screen_off);
    r.timelapse_screen_off = false;
    j = settings_to_json(r, &raw);
    CHECK(j.find("timelapse_screen_off") == std::string::npos);
    CHECK(j.find("future_key") != std::string::npos);
    /* the scenes' override */
    Settings o;
    apply_settings_overrides(o, "timelapse_interval_s=30,timelapse_screen_off=1");
    CHECK(o.timelapse_screen_off);
    CHECK(!(o == Settings()));
}

/* ------------------------------------------------------------------------------------------------ the controller */

/* board.state with the given requests, from a live launcher */
class BoardIo : public FactsIo {
public:
    explicit BoardIo(std::string requests) : req_(std::move(requests)) {}
    bool stat(const std::string &path, std::string &stamp) override
    {
        if (path.find("board.state") == std::string::npos) return false;
        stamp = "1";
        return true;
    }
    bool read(const std::string &path, std::string &text, size_t) override
    {
        if (path.find("board.state") == std::string::npos) return false;
        text = "v=1\npid=" + std::to_string(static_cast<long>(getpid())) + "\nbacklight=levels\nrequests=" + req_ + "\n";
        return true;
    }
    bool pid_alive(long) override { return true; }

private:
    std::string req_;
};

/* the recording fake of `screen off|on` */
struct Calls {
    std::mutex m;
    std::vector<std::string> log; /* "off", "on"; a refused `on`: "on!" */
    int off_code = 0;
    int refuse_on = 0;    /* the next N `on` are refused (the board's race of 2026-12-13) */
    int off_delay_ms = 0; /* `off` takes this long (on its way when the input comes) */
    std::vector<std::string> get()
    {
        std::lock_guard<std::mutex> g(m);
        return log;
    }
    int count(const std::string &what)
    {
        int n = 0;
        for (const std::string &s : get()) n += s == what;
        return n;
    }
    std::string last()
    {
        const std::vector<std::string> l = get();
        return l.empty() ? std::string() : l.back();
    }
};

ControllerConfig screen_config(const std::string &folder, const std::string &set, const std::string &requests, std::shared_ptr<Calls> calls)
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = folder;
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.fake_mic = "tone";
    c.fake_free_mb = 100000;
    c.settings_overrides = "format=mjpeg:1280x720" + (set.empty() ? std::string() : "," + set);
    c.facts_io = [requests] { return std::make_unique<BoardIo>(requests); };
    c.screen_call = [calls](bool on) {
        int code = 0, delay = 0;
        {
            std::lock_guard<std::mutex> g(calls->m);
            if (on && calls->refuse_on > 0) {
                --calls->refuse_on;
                code = 1;
            } else if (!on) {
                code = calls->off_code;
                delay = calls->off_delay_ms;
            }
            calls->log.push_back(std::string(on ? "on" : "off") + (code && on ? "!" : ""));
        }
        if (delay) std::this_thread::sleep_for(std::chrono::milliseconds(delay));
        return code;
    };
    c.screen_idle_ms = 300;
    return c;
}

bool step_until(Controller &ctl, int ms, const std::function<bool(const Snapshot &)> &pred, Snapshot *last = nullptr)
{
    Snapshot s;
    const bool ok = wait_for(ms, [&] {
        s = ctl.step(mono_ms());
        return pred(s);
    });
    if (last) *last = s;
    return ok;
}

/* the camera streaming in Time-lapse mode (Photo, Video, Time-lapse), the start's look for leftovers done; the Capture page in front */
bool ready(Controller &ctl)
{
    ctl.screen_front(true);
    if (!step_until(ctl, 4000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.scene_count >= 0; })) return false;
    ctl.toggle_capture_mode();
    ctl.toggle_capture_mode();
    if (ctl.capture_mode() != CaptureMode::Timelapse) return false;
    if (!step_until(ctl, 4000, [](const Snapshot &x) { return x.mode.w == 1280 && x.mode.fourcc == kMJPG; })) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(600));
    return true;
}

/* off asked and answered */
bool goes_off(Controller &ctl, int ms = 3000)
{
    return step_until(ctl, ms, [&](const Snapshot &x) { return x.screen_cover && ctl.screen_model().state() == ScreenOff::State::Off; });
}

/* the light confirmed: the cover gone (the UI's frame timer polls the worker as here) */
bool lit_again(Controller &ctl, int ms = 3000)
{
    return wait_for(ms, [&] {
        ctl.screen_poll();
        return !ctl.screen_covered();
    });
}

void controller()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP(("screen off with the controller: needs FFmpeg's libraries and libturbojpeg (" + why + ")").c_str());
        return;
    }
    const std::string dir = make_temp_dir("scr");
    const std::string on_board = "hello,caps,toast,beep,volume,brightness,dim,screen";

    /* 1. a board that offers `screen`, the switch On, 30 s: dark 300 ms (the tests' idle) after the start, the wake rules, every end */
    {
        auto calls = std::make_shared<Calls>();
        Controller ctl(screen_config(dir + "/a", "timelapse_interval_s=30,timelapse_screen_off=1", on_board, calls));
        CHECK(ctl.screen_offered());
        ctl.start();
        CHECK(ready(ctl));
        Snapshot s = ctl.step(mono_ms());
        CHECK(!s.screen_cover && !s.screen_armed); /* no run yet */
        ctl.shutter(mono_ms());
        CHECK(ctl.timelapse_running());
        s = ctl.step(mono_ms());
        CHECK(s.screen_armed);
        CHECK(s.screen_off_in_ms > 0 && s.screen_off_in_ms <= 300);
        CHECK(goes_off(ctl));
        CHECK_EQ(calls->get(), std::vector<std::string>({"off"}));
        CHECK(ctl.pipeline().preview_paused()); /* the preview decode waits */
        CHECK(ctl.pipeline().camera().state == CamState::Streaming || ctl.pipeline().camera().asleep); /* the camera is not touched */
        /* a key (A) wakes and is swallowed, with its repeat and release */
        CHECK(ctl.screen_key(30, 1, mono_ms()));
        CHECK(ctl.screen_covered()); /* until the light is confirmed */
        CHECK(ctl.screen_key(30, 2, mono_ms()));
        CHECK(ctl.screen_key(30, 0, mono_ms()));
        CHECK(lit_again(ctl));
        CHECK(wait_for(2000, [&] { return calls->last() == "on" && ctl.screen_idle(); }));
        CHECK(!ctl.pipeline().preview_paused());
        CHECK(ctl.timelapse_running()); /* the run goes on */
        CHECK(!ctl.screen_key(31, 1, mono_ms())); /* lit: keys go on */
        CHECK(!ctl.screen_key(31, 0, mono_ms()));
        /* volume up: it goes on to the launcher, and wakes */
        CHECK(goes_off(ctl));
        CHECK(!ctl.screen_key(115, 1, mono_ms()));
        CHECK(!ctl.screen_key(115, 0, mono_ms()));
        CHECK(lit_again(ctl));
        /* a touch: the light at the press, the cover until the release */
        CHECK(goes_off(ctl));
        ctl.screen_touch(true, mono_ms());
        CHECK(ctl.screen_covered());
        CHECK(step_until(ctl, 2000, [&](const Snapshot &) { return ctl.screen_model().state() == ScreenOff::State::Lit; }, &s));
        CHECK(s.screen_cover); /* lit, the finger still down */
        std::this_thread::sleep_for(std::chrono::milliseconds(500)); /* past the idle time: not off under the finger */
        s = ctl.step(mono_ms());
        CHECK(s.screen_cover && ctl.screen_model().state() == ScreenOff::State::Lit);
        ctl.screen_touch(false, mono_ms());
        CHECK(!ctl.screen_covered());
        /* a toast while off (a notice must be read): the light back */
        CHECK(goes_off(ctl));
        ctl.push_notice(Notice{"A test notice.", false});
        CHECK(step_until(ctl, 2000, [](const Snapshot &x) { return !x.screen_cover; }, &s));
        CHECK(!s.screen_armed);
        CHECK(wait_for(2000, [&] { return calls->last() == "on"; }));
        /* a dialog (VHS not in front) while off: the light back; off again once it is gone */
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.notice.text.empty(); }));
        CHECK(goes_off(ctl));
        ctl.screen_front(false);
        CHECK(step_until(ctl, 2000, [](const Snapshot &x) { return !x.screen_cover; }));
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        s = ctl.step(mono_ms());
        CHECK(!s.screen_cover && !s.screen_armed);
        ctl.screen_front(true);
        /* the run ends while off (Stop and save, R, Space): the light back at once, before the saved dialog */
        CHECK(goes_off(ctl));
        const int ons = calls->count("on");
        ctl.timelapse_stop();
        CHECK(lit_again(ctl));
        CHECK(!ctl.pipeline().preview_paused());
        CHECK(wait_for(2000, [&] { return calls->count("on") == ons + 1; }));
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }, &s));
        CHECK(!s.screen_cover && !s.screen_armed);
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        s = ctl.step(mono_ms());
        CHECK(!s.screen_cover); /* no run: never */
        const int offs = calls->count("off");
        CHECK_EQ(offs, 6);
        /* the next run, ended by stop() (hidden, closed) while off */
        ctl.shutter(mono_ms());
        CHECK(goes_off(ctl));
        ctl.stop();
        CHECK(lit_again(ctl));
        CHECK(wait_for(2000, [&] { return calls->last() == "on" && ctl.screen_idle(); }));
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 2 && !x.tl_saving; }));
    }

    /* 1a. the board's race (seveninch, 2026-12-13): a key while `off` is on its way, and the launcher refuses the first `on`: the worker
     * sends `on` after the `off` reply and tries again; the cover stays until the light is confirmed. Then every `on` refused: the cover
     * goes after the tries (the page shows), and the next touch asks again. */
    {
        auto calls = std::make_shared<Calls>();
        Controller ctl(screen_config(dir + "/r", "timelapse_interval_s=30,timelapse_screen_off=1", on_board, calls));
        ctl.start();
        CHECK(ready(ctl));
        {
            std::lock_guard<std::mutex> g(calls->m);
            calls->off_delay_ms = 150;
            calls->refuse_on = 1;
        }
        ctl.shutter(mono_ms());
        CHECK(step_until(ctl, 3000, [&](const Snapshot &) { return calls->count("off") == 1; })); /* `off` on its way */
        CHECK(ctl.screen_key(19, 1, mono_ms()));                                                  /* R within the call */
        CHECK(ctl.screen_key(19, 0, mono_ms()));
        CHECK(ctl.screen_covered());
        CHECK(lit_again(ctl));
        CHECK_EQ(calls->get(), std::vector<std::string>({"off", "on!", "on"}));
        CHECK(ctl.timelapse_running()); /* R only woke the screen */
        CHECK(!ctl.pipeline().preview_paused());
        CHECK(!ctl.screen_model().light_unsure());
        /* every `on` refused: the cover goes after about 2 s of tries, the page shows; a touch asks again */
        {
            std::lock_guard<std::mutex> g(calls->m);
            calls->off_delay_ms = 0;
            calls->refuse_on = 100;
        }
        CHECK(goes_off(ctl));
        ctl.screen_touch(true, mono_ms());
        ctl.screen_touch(false, mono_ms());
        CHECK(ctl.screen_covered());
        CHECK(lit_again(ctl, 4000));
        CHECK(ctl.screen_model().light_unsure());
        CHECK(calls->count("on!") >= 5);
        {
            std::lock_guard<std::mutex> g(calls->m);
            calls->refuse_on = 0;
        }
        const int ons = calls->count("on");
        ctl.screen_touch(true, mono_ms()); /* the page is shown: the touch acts as always, and asks for the light again */
        CHECK(!ctl.screen_covered());
        ctl.screen_touch(false, mono_ms());
        CHECK(wait_for(2000, [&] {
            ctl.screen_poll();
            return calls->count("on") == ons + 1 && !ctl.screen_model().light_unsure();
        }));
        ctl.timelapse_stop();
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }));
        ctl.stop();
    }

    /* 1b. the camera unplugged during a run while off (the camera sleeps between shots: the loss is found at its wake, 1.5 s before the
     * next shot; the run's clock 10 times faster here): the run ends, the light back */
    {
        auto calls = std::make_shared<Calls>();
        ControllerConfig cfg = screen_config(dir + "/u", "timelapse_interval_s=30,timelapse_screen_off=1", on_board, calls);
        cfg.fake_tl_speed = 10;
        Controller ctl(cfg);
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        CHECK(goes_off(ctl));
        ctl.fake()->unplug();
        Snapshot s;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return !x.tl_running && !x.screen_cover; }, &s));
        CHECK(!ctl.pipeline().preview_paused());
        CHECK(wait_for(2000, [&] { return calls->last() == "on"; }));
        ctl.fake()->replug();
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }));
        ctl.stop();
    }

    /* 2. the exit: the destructor sends `on` at once (on its own thread) when VHS ever asked for `off` */
    {
        auto calls = std::make_shared<Calls>();
        {
            Controller ctl(screen_config(dir + "/b", "timelapse_interval_s=60,timelapse_screen_off=1", on_board, calls));
            ctl.start();
            CHECK(ready(ctl));
            ctl.shutter(mono_ms());
            CHECK(goes_off(ctl));
        } /* the run is stopped and saved by the teardown */
        CHECK_EQ(calls->last(), std::string("on"));
        CHECK(calls->count("off") == 1);
    }

    /* 3. the interval gate: 10 s never (the row is dimmed); 4. the switch Off; 5. a board without `screen` */
    struct Case {
        const char *sub, *set, *requests;
        bool offered;
    } cases[] = {
        {"c", "timelapse_interval_s=10,timelapse_screen_off=1", "hello,caps,toast,dim,screen", true},
        {"d", "timelapse_interval_s=30", "hello,caps,toast,dim,screen", true},
        {"e", "timelapse_interval_s=30,timelapse_screen_off=1", "hello,caps,toast,beep,volume", false},
    };
    for (const Case &cs : cases) {
        auto calls = std::make_shared<Calls>();
        Controller ctl(screen_config(dir + "/" + cs.sub, cs.set, cs.requests, calls));
        CHECK_EQ(ctl.screen_offered(), cs.offered);
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        CHECK(ctl.timelapse_running());
        Snapshot s;
        CHECK(!step_until(ctl, 900, [](const Snapshot &x) { return x.screen_cover || x.screen_armed; }, &s));
        CHECK(!s.screen_cover && !s.screen_armed);
        CHECK(calls->get().empty());
        CHECK(!ctl.screen_key(30, 1, mono_ms())); /* keys go on as always */
        ctl.screen_key(30, 0, mono_ms());
        ctl.timelapse_stop();
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }));
        ctl.stop();
        CHECK(calls->get().empty()); /* nothing was ever sent */
    }

    /* 6. refused (`err busy`, an older launcher): the notice once, the screen stays on for the rest of the run, the next run tries again */
    {
        auto calls = std::make_shared<Calls>();
        calls->off_code = 1;
        Controller ctl(screen_config(dir + "/f", "timelapse_interval_s=30,timelapse_screen_off=1", on_board, calls));
        ctl.start();
        CHECK(ready(ctl));
        ctl.shutter(mono_ms());
        Snapshot s;
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.notice.text == kNoticeScreenUnavailable; }, &s));
        CHECK(!s.screen_cover && !s.screen_armed);
        CHECK(!ctl.pipeline().preview_paused());
        std::this_thread::sleep_for(std::chrono::milliseconds(800));
        CHECK(step_until(ctl, 6000, [](const Snapshot &x) { return x.notice.text.empty(); }, &s));
        std::this_thread::sleep_for(std::chrono::milliseconds(600));
        s = ctl.step(mono_ms());
        CHECK(!s.screen_cover && !s.screen_armed);
        CHECK_EQ(calls->count("off"), 1);
        ctl.timelapse_stop();
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 1 && !x.tl_saving; }));
        ctl.shutter(mono_ms()); /* a new run */
        CHECK(step_until(ctl, 3000, [&](const Snapshot &x) { return calls->count("off") == 2 && x.tl_frames >= 1; }));
        ctl.timelapse_stop();
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.tl_saved_seq == 2 && !x.tl_saving; }));
        ctl.stop();
    }
    rm_tree(dir);
}

} // namespace

void test_screen_off()
{
    idle_timer();
    interval_gate();
    front_and_toasts();
    touch_wake();
    keys();
    answers();
    restore_and_cover();
    races();
    words();
    worker();
    worker_races();
    setting();
    controller();
}
