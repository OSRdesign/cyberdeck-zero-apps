/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P2b (0.3.0): full-screen playback (ruling R-7).
 *   pure      the overlay's timer (3 s while playing, always while paused or held, the volume flash of 2 s), the windowed / full
 *             state machine and what Esc does in each, the double tap, the seek maths (the bar's pixels, the key seeks, a tap and a
 *             drag on SeekScrub), the decode scale for a panel;
 *   layout    the overlay's geometry in every screen class and five densities: inside the panel, every control TARGET high at
 *             least, no two touch boxes overlapping, Close inside the header band's place with its tap area at TARGET, the
 *             windowed page's "Full screen" button in every class;
 *   movie     the controller's playback through a change of the picture box (windowed -> full screen -> windowed), MJPEG and
 *             H.264 (a fixture made by the build box's x264, a skip if it has none): the position and the clock go on, the
 *             pictures that come have the new box, no gap, a paused movie is decoded again at the new size, nothing restarts;
 *             the launcher's volume (status.state through an injected file reader) and the decode cost at the panel's size.
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "jpeg/turbojpeg.hpp"
#include "layout/capture_layout.hpp"
#include "layout/fullscreen_layout.hpp"
#include "layout/playback_layout.hpp"
#include "live/clock.hpp"
#include "movie/video_decoder.hpp"
#include "play/overlay/overlay.hpp"
#include "play/seek/seek_scrub.hpp"
#include "record/av_libs.hpp"
#include "scenes/fileops.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

using namespace vhs;

namespace {

/* ---------------------------------------------------------------------------------------------------------- pure */

void overlay_timer()
{
    OverlayTimer t;
    CHECK(!t.visible(0)); /* nothing has asked for it */
    t.reset(1000);        /* full screen entered: shown */
    CHECK(t.visible(1000));
    CHECK(t.visible(3999));
    CHECK(!t.visible(4000)); /* 3 s after the last input, playing */
    CHECK_EQ(t.hides_at(), static_cast<std::int64_t>(4000));
    t.input(3500); /* a tap or a key starts the 3 s again */
    CHECK(t.visible(6499));
    CHECK(!t.visible(6500));
    /* paused: always shown, however long */
    t.set_hold(true, 7000);
    CHECK(t.visible(7000));
    CHECK(t.visible(1000000));
    CHECK_EQ(t.hides_at(), static_cast<std::int64_t>(-1));
    /* playing again: the 3 s start at that moment, not at the old input */
    t.set_hold(false, 20000);
    CHECK(t.visible(20000));
    CHECK(t.visible(22999));
    CHECK(!t.visible(23000));
    /* a hold set twice, released once */
    t.set_hold(true, 30000);
    t.set_hold(true, 31000);
    t.set_hold(false, 32000);
    CHECK(t.visible(34999));
    CHECK(!t.visible(35000));
    /* the launcher's volume (status.state): an input, and the level shows for 2 s */
    OverlayTimer v;
    CHECK(!v.volume_flash(0));
    v.volume_event(5000);
    CHECK(v.visible(5000));
    CHECK(v.volume_flash(5000));
    CHECK(v.volume_flash(6999));
    CHECK(!v.volume_flash(7000));
    CHECK(v.visible(7500)); /* the overlay's 3 s outlast the 2 s level */
    CHECK(!v.visible(8000));
    /* a second change within the 2 s starts them over */
    v.volume_event(6500);
    CHECK(v.volume_flash(8499));
    CHECK(!v.volume_flash(8500));
    /* a clock that stood still is not an input */
    OverlayTimer never;
    CHECK(!never.visible(1 << 30));
}

void form_state()
{
    FormState f;
    CHECK(!f.full());
    CHECK(f.esc() == EscAction::ClosePlayback); /* windowed: Esc closes the movie (the scenes list) */
    CHECK(!f.leave());                          /* nothing to leave */
    CHECK(!f.enter(false));                     /* no picture (a movie that did not open): no full screen */
    CHECK(!f.full());
    CHECK(f.enter(true));
    CHECK(f.full());
    CHECK(!f.enter(true)); /* once */
    CHECK(f.esc() == EscAction::LeaveFull); /* full screen: Esc (or Close) leaves it, never to the scenes list */
    CHECK(f.leave());
    CHECK(!f.full());
    CHECK(f.esc() == EscAction::ClosePlayback); /* the second Esc */
    CHECK(f.toggle(true) && f.full());          /* F */
    CHECK(f.toggle(true) && !f.full());
    f.toggle(true);
    f.reset(); /* a new movie opens windowed */
    CHECK(!f.full());
}

void double_tap()
{
    DoubleTap d(30);
    CHECK(!d.tap(1000, 100, 100)); /* the first */
    CHECK(d.tap(1200, 105, 98));   /* the second, 200 ms later, a few px off: a double tap */
    CHECK(!d.tap(1300, 100, 100)); /* the pair is used up: this one is a first again */
    CHECK(!d.tap(1700, 100, 100)); /* 400 ms later: too slow, a first again */
    CHECK(d.tap(1900, 110, 100));
    CHECK(!d.tap(2000, 10, 10));
    CHECK(!d.tap(2100, 200, 10)); /* far away: a first */
    CHECK(d.tap(2300, 190, 20));
    DoubleTap e(30);
    e.tap(0, 0, 0);
    e.reset();
    CHECK(!e.tap(100, 0, 0)); /* a reset forgets the first */
}

void seek_maths()
{
    const Rect bar{14, 250, 452, 6};
    CHECK_EQ(seek_ms_at(bar, 14, 12 * 60000), static_cast<std::int64_t>(0));
    CHECK_EQ(seek_ms_at(bar, 466, 12 * 60000), static_cast<std::int64_t>(12 * 60000));
    CHECK_EQ(seek_ms_at(bar, 0, 10000), static_cast<std::int64_t>(0));     /* left of the bar: the start */
    CHECK_EQ(seek_ms_at(bar, 900, 10000), static_cast<std::int64_t>(10000)); /* right of it: the end */
    CHECK_EQ(seek_ms_at(bar, 240, 10000), static_cast<std::int64_t>(5000)); /* the middle */
    CHECK_EQ(seek_ms_at(bar, 240, 0), static_cast<std::int64_t>(0));       /* no duration: nothing to seek */
    CHECK_EQ(seek_x_of(bar, 0, 10000), 14);
    CHECK_EQ(seek_x_of(bar, 5000, 10000), 240);
    CHECK_EQ(seek_x_of(bar, 20000, 10000), 466); /* past the end: clamped */
    for (std::int64_t ms : {0LL, 1234LL, 5000LL, 9999LL}) { /* the knob's x gives the time back, within a pixel's share */
        const int x = seek_x_of(bar, ms, 10000);
        CHECK(std::llabs(seek_ms_at(bar, x, 10000) - ms) <= 10000 / bar.w + 1);
    }
    /* the key seeks: 5 s, Shift 30 s, inside the movie */
    CHECK_EQ(seek_clamped(2000, -5000, 10000), static_cast<std::int64_t>(0));
    CHECK_EQ(seek_clamped(2000, 5000, 10000), static_cast<std::int64_t>(7000));
    CHECK_EQ(seek_clamped(8000, 30000, 10000), static_cast<std::int64_t>(9999)); /* the last frame, not past it */
    CHECK_EQ(seek_clamped(8000, -30000, 10000), static_cast<std::int64_t>(0));
    CHECK_EQ(seek_clamped(2000, 5000, -1), static_cast<std::int64_t>(7000)); /* no duration known */
    CHECK_EQ(seek_clamped(2000, -5000, 0), static_cast<std::int64_t>(0));
    /* a tap and a drag on the bar (Vinyl's SeekScrub, as the overlay uses it): one seek on the release, at the finger */
    SeekScrub s;
    s.set_bar(bar.x, bar.w);
    double f = -1;
    CHECK(!s.release(240, f)); /* no press: no seek */
    s.press(240);              /* a tap: press and release where it started */
    CHECK(s.active());
    CHECK(s.release(240, f));
    CHECK_NEAR(f, 0.5, 0.01);
    CHECK(!s.active());
    s.press(100); /* a drag: the target follows, nothing applies until the release */
    s.move(300);
    s.move(400);
    CHECK(s.dragged());
    CHECK_EQ(static_cast<std::int64_t>(s.target_ms(10000)), seek_ms_at(bar, 400, 10000));
    CHECK(s.release(400, f));
    CHECK_NEAR(f, (400.0 - bar.x) / bar.w, 0.01);
    s.press(30);
    s.cancel(); /* the finger lost (the overlay hid): no seek */
    CHECK(!s.release(30, f));
}

void decode_scale()
{
    /* the picture is decoded at the largest 1/d that still covers the panel's fit: 720p on a 480x320 panel, 1080p on 800x480 */
    int fw, fh;
    fit_size(1280, 720, 480, 320, fw, fh);
    CHECK(fw == 480 && fh == 270);
    CHECK_EQ(fit_denom(1280, 720, fw, fh), 2);
    fit_size(1280, 720, 800, 480, fw, fh);
    CHECK(fw == 800 && fh == 450);
    CHECK_EQ(fit_denom(1280, 720, fw, fh), 1); /* 1/2 of 720p is 640 wide: under 800 */
    fit_size(1920, 1080, 800, 480, fw, fh);
    CHECK_EQ(fit_denom(1920, 1080, fw, fh), 2);
    fit_size(1920, 1080, 480, 320, fw, fh);
    CHECK_EQ(fit_denom(1920, 1080, fw, fh), 4);
    fit_size(1280, 720, 480, 800, fw, fh); /* a portrait panel: letterboxed, 480 wide */
    CHECK(fw == 480 && fh == 270);
    CHECK_EQ(fit_denom(1280, 720, fw, fh), 2);
    fit_size(1280, 720, 320, 480, fw, fh);
    CHECK(fw == 320 && fh == 180);
    const Rect at = place_in_box(fw, fh, 320, 480); /* centred, black above and below */
    CHECK(at.x == 0 && at.y == (480 - 180) / 2);
}

/* ---------------------------------------------------------------------------------------------------------- layout */

bool inside(const Rect &in, const Rect &out)
{
    return in.x >= out.x && in.y >= out.y && in.right() <= out.right() && in.bottom() <= out.bottom();
}

bool overlap(const Rect &a, const Rect &b)
{
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

struct Panel {
    int w, h;
    double ppmm; /* px per mm */
};

void layout_in(const Panel &p, int header_h, const char *what)
{
    const int T = static_cast<int>(std::lround(7 * p.ppmm)); /* TARGET = ROW = 7 mm */
    CaptureLayoutIn ci;
    ci.w = p.w;
    ci.h = p.h;
    ci.body_y = header_h;
    ci.target = T;
    ci.square = 5 * p.w >= 4 * p.h && 4 * p.w <= 5 * p.h && p.h >= 400;
    const CaptureLayout cl = capture_layout(ci);
    FullscreenIn in;
    in.w = p.w;
    in.h = p.h;
    in.target = T;
    in.row = T;
    in.header_h = header_h;
    in.status_top = 4;
    in.key_w = static_cast<int>(std::lround(9 * p.ppmm));
    in.u = cl.u;
    const FullscreenLayout l = fullscreen_layout(in);
    const Rect screen{0, 0, p.w, p.h};
    std::fprintf(stderr, "fullscreen layout %s %dx%d T=%d: %s, bar %dx%d@(%d,%d) hit h %d, controls h %d, close %dx%d ext %d\n", what, p.w, p.h, T,
                 l.two_rows ? "two rows" : "one row", l.bar.w, l.bar.h, l.bar.x, l.bar.y, l.bar_hit.h, l.play.h, l.close.w, l.close.h, l.close_ext);
    CHECK(l.picture == screen); /* the picture fills the panel */
    const Rect *btns[] = {&l.back, &l.play, &l.fwd, &l.minus, &l.plus, &l.window};
    for (const Rect *b : btns) {
        CHECK(inside(*b, screen));
        CHECK(b->h >= T); /* every control TARGET high at least (R-7 keeps the checklist's size rules) */
        CHECK(b->w >= T);
    }
    CHECK(inside(l.close, screen));
    CHECK(l.close.bottom() <= header_h);  /* inside the header band's place: the harness's header rule */
    CHECK(l.close.h >= std::min(T, header_h - 2 * in.status_top));
    CHECK(l.close.h + 2 * l.close_ext >= T && l.close.w + 2 * l.close_ext >= T); /* the tap area reaches TARGET */
    CHECK(inside(l.bar_hit, screen));
    CHECK(l.bar_hit.h >= T); /* ROW */
    CHECK(inside(l.bar, l.bar_hit));
    const int bar_cy = l.bar.y + l.bar.h / 2; /* the knob (centred on the track) stays inside the touch box */
    CHECK(bar_cy - l.knob / 2 >= l.bar_hit.y && bar_cy + (l.knob + 1) / 2 <= l.bar_hit.bottom());
    CHECK(inside(l.time_left, l.bar_hit) && inside(l.time_right, l.bar_hit));
    CHECK(!overlap(l.time_left, l.time_right));
    CHECK(l.time_left.y >= bar_cy + (l.knob + 1) / 2 - 1); /* the times under the bar and its knob */
    CHECK(inside(l.name, screen) && inside(l.level, screen) && inside(l.toast, screen));
    CHECK(inside(l.level_main, l.level) && inside(l.level_sub, l.level));
    CHECK(!overlap(l.level_main, l.level_sub));
    CHECK(l.name.right() <= l.close.x);
    /* no two touch boxes overlap: the controls, the bar's box and Close (with its extension) */
    const Rect boxes[] = {l.back, l.play, l.fwd, l.minus, l.plus, l.window, l.bar_hit, l.close};
    const int n = static_cast<int>(sizeof boxes / sizeof boxes[0]);
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) CHECK(!overlap(boxes[i], boxes[j]));
    const Rect close_ext{l.close.x - l.close_ext, l.close.y - l.close_ext, l.close.w + 2 * l.close_ext, l.close.h + 2 * l.close_ext};
    for (int i = 0; i < n - 1; ++i) CHECK(!overlap(boxes[i], close_ext));
    /* the order along a row: back, play, forward, then "-", the level, "+", then Window (one row), or the volume group alone */
    CHECK(l.back.right() <= l.play.x && l.play.right() <= l.fwd.x);
    CHECK(l.minus.right() <= l.level.x && l.level.right() <= l.plus.x);
    if (l.two_rows) {
        CHECK(l.minus.y >= l.back.bottom());
        CHECK(l.fwd.right() <= l.window.x);
    } else {
        CHECK_EQ(l.minus.y, l.back.y);
        CHECK(l.fwd.right() <= l.minus.x && l.plus.right() <= l.window.x);
    }
    CHECK(l.bottom_band.bottom() == p.h && l.bottom_band.y <= l.bar_hit.y);
    CHECK(l.top_band.y == 0 && l.top_band.bottom() <= p.h);
    CHECK(l.toast.bottom() <= l.bottom_band.y + 1 || l.toast.y >= l.top_band.bottom());

    /* the windowed page's button (the same classes): inside the panel, TARGET high, clear of the other controls */
    const PlaybackLayout pl = playback_layout(ci, T);
    CHECK(inside(pl.full, screen));
    CHECK(pl.full.h >= T);
    CHECK(pl.full.y >= header_h);
    CHECK(!overlap(pl.full, pl.pause) && !overlap(pl.full, pl.minus) && !overlap(pl.full, pl.plus) && !overlap(pl.full, pl.bar_hit));
    CHECK(!overlap(pl.full, pl.volume));
    CHECK(pl.full.bottom() <= pl.panel.bottom());
    if (pl.square) CHECK(overlap(pl.full, pl.picture) && inside(pl.full, pl.picture)); /* the chip lies over the picture */
    else CHECK(!overlap(pl.full, pl.picture));
}

void layouts()
{
    const Panel panels[] = {{480, 320, 6.3},  {480, 320, 6.08}, {320, 480, 6.67}, {640, 480, 11.3}, {800, 480, 9.2},
                            {480, 480, 6.67}, {720, 720, 6.68}, {720, 720, 10.0}, {480, 800, 8.5},  {480, 640, 9.0},
                            {1280, 720, 11.6}, {1024, 600, 11.3}, {800, 1280, 8.6}, {640, 640, 6.68}};
    for (const Panel &p : panels) layout_in(p, 40, "header 40");
    layout_in(Panel{720, 720, 6.68}, 56, "header 56");
    layout_in(Panel{640, 480, 11.3}, 56, "header 56");
}

/* ---------------------------------------------------------------------------------------------------------- movie */

bool have_tool(const char *t)
{
    return std::system((std::string("command -v ") + t + " > /dev/null 2>&1").c_str()) == 0;
}

struct Watch {
    int pictures = 0;
    std::int64_t last_at = 0, max_gap = 0;
    int boxes_seen_w = 0, boxes_seen_h = 0;
    int other_box = 0; /* pictures whose box is not the current one: never */
};

/* runs the app's cadence for `ms`: a picture every 33 ms, the status step every 250 ms; `want` is the box now */
void pump(Controller &ctl, int ms, int want_w, int want_h, Watch &w, const std::function<void()> &each = nullptr)
{
    const std::int64_t t0 = mono_ms();
    std::int64_t next_step = t0;
    if (w.last_at == 0) w.last_at = t0;
    while (mono_ms() - t0 < ms) {
        if (auto pic = ctl.playback_picture()) {
            ++w.pictures;
            const std::int64_t now = mono_ms();
            w.max_gap = std::max(w.max_gap, now - w.last_at);
            w.last_at = now;
            w.boxes_seen_w = pic->box_w;
            w.boxes_seen_h = pic->box_h;
            if (pic->box_w != want_w || pic->box_h != want_h) ++w.other_box;
        }
        if (mono_ms() >= next_step) {
            ctl.step(mono_ms());
            next_step += 250;
        }
        if (each) each();
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
}

void switch_through(const char *set, const char *trip, const char *what)
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP("full-screen playback: needs FFmpeg's libraries and libturbojpeg");
        return;
    }
    const std::string d = make_temp_dir("fsw");
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = d + "/VHS";
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.demo_scenes = set;
    Controller ctl(c);
    if (!wait_for(30000, [&] { return ctl.step(mono_ms()).scene_count == 14; })) {
        SKIP("full-screen playback: the demo scenes were not made (no x264 on the build box?)");
        ctl.stop();
        rm_tree(d);
        return;
    }
    const int ww = 352, wh = 198, fw = 480, fh = 320;
    ctl.playback_open(trip, ww, wh);
    CHECK(ctl.playback().open && ctl.playback().playing && ctl.playback().error.empty());

    /* windowed for 1.5 s */
    Watch a;
    pump(ctl, 2500, ww, wh, a); /* long enough for the clock to be steered to the sound (its 1 s window) */
    CHECK(a.pictures >= 40 && a.other_box == 0);
    const std::int64_t pos0 = ctl.playback().pos_ms;
    const std::string mode0 = ctl.playback_clock_mode();
    const std::int64_t t_switch = mono_ms();

    /* full screen: the box changes while it plays; no restart: the position goes on, the clock keeps its mode, nothing is paused */
    ctl.playback_set_box(fw, fh);
    Watch b;
    b.last_at = t_switch;
    pump(ctl, 1500, fw, fh, b);
    CHECK(ctl.playback().playing);
    CHECK_EQ(b.other_box, 0);                         /* a picture of the other box is never handed to the page */
    CHECK(b.boxes_seen_w == fw && b.boxes_seen_h == fh); /* the new size comes */
    CHECK(b.pictures >= 25);
    CHECK(b.max_gap <= 300);                          /* the switch costs a few frames at most, no hitch */
    const std::int64_t pos1 = ctl.playback().pos_ms;
    const std::int64_t spent = mono_ms() - t_switch + 1500; /* pos0 was read 0 ms after the first pump: both windows */
    (void)spent;
    CHECK(pos1 - pos0 >= 1200 && pos1 - pos0 <= 1900); /* about the 1.5 s that passed (the status steps are 250 ms) */
    if (mode0 == "steered to the sound") CHECK_EQ(ctl.playback_clock_mode(), mode0); /* the switch does not unsteer the clock */
    std::fprintf(stderr, "full-screen switch (%s): windowed %d pictures, then %d at %dx%d, longest gap after the switch %lld ms, position %lld -> %lld ms\n",
                 what, a.pictures, b.pictures, fw, fh, static_cast<long long>(b.max_gap), static_cast<long long>(pos0), static_cast<long long>(pos1));

    /* paused: the frame on show is decoded again at the new size (nothing else runs); the position stays */
    ctl.playback_toggle();
    ctl.step(mono_ms());
    CHECK(!ctl.playback().playing);
    const std::int64_t pp = ctl.playback().pos_ms;
    ctl.playback_set_box(800, 480);
    Watch p;
    bool got = false;
    pump(ctl, 1200, 800, 480, p, [&] { got = got || p.boxes_seen_w == 800; });
    CHECK(got); /* the paused frame came again, at 800x480 */
    CHECK_EQ(p.other_box, 0);
    CHECK(!ctl.playback().playing);
    CHECK(std::llabs(ctl.playback().pos_ms - pp) <= 60); /* the same frame (the decode lands on the exact one for MJPEG; H.264 within a frame) */
    /* and back to the windowed page, paused, then play: it goes on from there */
    ctl.playback_set_box(ww, wh);
    Watch q;
    pump(ctl, 800, ww, wh, q);
    CHECK(q.boxes_seen_w == ww && q.other_box == 0);
    ctl.playback_toggle();
    Watch r;
    pump(ctl, 1000, ww, wh, r);
    CHECK(ctl.playback().playing);
    CHECK(r.pictures >= 20 && r.other_box == 0);
    CHECK(ctl.playback().pos_ms >= pp + 600);
    /* and a change of box to the same box does nothing */
    ctl.playback_set_box(ww, wh);
    ctl.playback_close();
    const MovieStatus st = ctl.last_playback();
    CHECK_EQ(st.error, std::string());
    std::fprintf(stderr, "full-screen switch (%s): %llu decoded (%.1f ms each), %llu dropped late, %llu not shown\n", what,
                 static_cast<unsigned long long>(st.decoded), st.decode_ms, static_cast<unsigned long long>(st.dropped),
                 static_cast<unsigned long long>(st.shown_dropped));
    CHECK(st.dropped <= 6);
    ctl.stop();
    rm_tree(d);
}

/* The bug of the first board test (seveninch, Pi 4B): an MJPEG scene paused (or ended) in the windowed player and F pressed kept the
 * windowed picture on the full screen. The movie's seek to the paused position skips frames before it (MJPEG: exactly), and a position
 * between two frames (a pause is never on a frame) has the frame before it skipped and the one after it not yet due: nothing was due,
 * so the re-decoded picture never came. Every paused or ended position, in both directions, must bring a picture of the new box. */
void paused_resize(const char *set, const char *trip, const char *what)
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP("paused full screen: needs FFmpeg's libraries and libturbojpeg");
        return;
    }
    const std::string d = make_temp_dir("fsp");
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = d + "/VHS";
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.demo_scenes = set;
    Controller ctl(c);
    if (!wait_for(30000, [&] { return ctl.step(mono_ms()).scene_count == 14; })) {
        SKIP("paused full screen: the demo scenes were not made");
        ctl.stop();
        rm_tree(d);
        return;
    }
    const int ww = 352, wh = 198, fw = 800, fh = 480;
    ctl.playback_open(trip, ww, wh);
    Watch w0;
    pump(ctl, 700, ww, wh, w0);
    auto got_box = [&](int bw, int bh) {
        Watch x;
        bool ok = false;
        pump(ctl, 1200, bw, bh, x, [&] { ok = ok || (x.boxes_seen_w == bw && x.boxes_seen_h == bh); });
        if (!ok || x.other_box) std::fprintf(stderr, "paused full screen (%s): no picture of %dx%d: %d pictures, last box %dx%d, other %d, pos %lld ms, ended %d, playing %d\n", what, bw, bh, x.pictures, x.boxes_seen_w, x.boxes_seen_h, x.other_box, static_cast<long long>(ctl.playback().pos_ms), ctl.playback().ended ? 1 : 0, ctl.playback().playing ? 1 : 0);
        return ok && x.other_box == 0;
    };
    /* paused at positions that are not on a frame, and at the end by a key seek past it: windowed -> full -> windowed */
    ctl.playback_toggle();
    ctl.step(mono_ms());
    CHECK(!ctl.playback().playing);
    for (std::int64_t at : {3017LL, 4505LL, 7417LL, 9999LL, 100000LL}) {
        ctl.playback_seek_to(at);
        CHECK(got_box(ww, wh)); /* the picture of that position, windowed */
        const std::int64_t pos = ctl.playback().pos_ms;
        ctl.playback_set_box(fw, fh);
        const bool full = got_box(fw, fh);
        CHECK(full);
        if (!full) std::fprintf(stderr, "paused full screen (%s): no picture of %dx%d at %lld ms\n", what, fw, fh, static_cast<long long>(at));
        ctl.step(mono_ms());
        CHECK(!ctl.playback().playing);
        CHECK(std::llabs(ctl.playback().pos_ms - pos) <= 60); /* the same place */
        ctl.playback_set_box(ww, wh);
        CHECK(got_box(ww, wh)); /* and back */
    }
    /* played to the end (paused there by the end): full screen and back */
    ctl.playback_seek_to(8800);
    ctl.playback_toggle();
    CHECK(wait_for(6000, [&] {
        ctl.playback_picture();
        ctl.step(mono_ms());
        return ctl.playback().ended;
    }));
    CHECK(!ctl.playback().playing);
    ctl.playback_set_box(fw, fh);
    CHECK(got_box(fw, fh));
    CHECK(ctl.playback().ended && !ctl.playback().playing);
    ctl.playback_set_box(ww, wh);
    CHECK(got_box(ww, wh));
    ctl.playback_close();
    ctl.stop();
    rm_tree(d);
}

/* the launcher's volume, as status.state says it: the file read through an injected reader; a change after the first look shows
 * (the sequence goes up), the first look and an unchanged level do not */
class FakeStatusIo : public FactsIo {
public:
    int volume = 40;
    bool mute = false;
    bool stat(const std::string &path, std::string &stamp) override
    {
        if (path.find("status.state") == std::string::npos) return false;
        stamp = std::to_string(volume) + (mute ? "m" : "u");
        return true;
    }
    bool read(const std::string &path, std::string &text, size_t) override
    {
        if (path.find("status.state") == std::string::npos) return false;
        text = "v=1\npid=" + std::to_string(static_cast<long>(::getpid())) + "\nvolume=" + std::to_string(volume) + "\nmute=" + (mute ? "1" : "0") + "\n";
        return true;
    }
    bool pid_alive(long) override { return true; }
};

/* a FactsIo the test keeps hold of while the controller owns a wrapper around it */
class SharedIo : public FactsIo {
public:
    explicit SharedIo(std::shared_ptr<FakeStatusIo> io) : io_(std::move(io)) {}
    bool stat(const std::string &p, std::string &s) override { return io_->stat(p, s); }
    bool read(const std::string &p, std::string &t, size_t m) override { return io_->read(p, t, m); }
    bool pid_alive(long pid) override { return io_->pid_alive(pid); }

private:
    std::shared_ptr<FakeStatusIo> io_;
};

void launcher_volume()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    if (!av || !TurboJpeg::get().can_encode()) {
        SKIP("full-screen playback volume: needs FFmpeg's libraries and libturbojpeg");
        return;
    }
    const std::string d = make_temp_dir("fsv");
    auto io = std::make_shared<FakeStatusIo>();
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = d + "/VHS";
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.demo_scenes = "1";
    c.facts_io = [io] { return std::unique_ptr<FactsIo>(new SharedIo(io)); };
    Controller ctl(c);
    if (!wait_for(30000, [&] { return ctl.step(mono_ms()).scene_count == 14; })) {
        SKIP("full-screen playback volume: the demo scenes were not made");
        ctl.stop();
        rm_tree(d);
        return;
    }
    ctl.playback_open("Trip_013_20261114-190500.mkv", 352, 198);
    CHECK(wait_for(3000, [&] {
        ctl.step(mono_ms());
        return ctl.playback().sys_volume == 40;
    }));
    const std::uint64_t seq0 = ctl.playback().sys_volume_seq;
    CHECK_EQ(seq0, static_cast<std::uint64_t>(0)); /* the first look is the baseline, not an event */
    CHECK(!ctl.playback().sys_mute);
    io->volume = 55; /* the launcher acted on a volume key */
    CHECK(wait_for(3500, [&] {
        ctl.step(mono_ms());
        return ctl.playback().sys_volume_seq > seq0;
    }));
    CHECK_EQ(ctl.playback().sys_volume, 55);
    const std::uint64_t seq1 = ctl.playback().sys_volume_seq;
    std::this_thread::sleep_for(std::chrono::milliseconds(1300));
    ctl.step(mono_ms());
    CHECK_EQ(ctl.playback().sys_volume_seq, seq1); /* unchanged: no event */
    io->mute = true; /* the mute key */
    CHECK(wait_for(3500, [&] {
        ctl.step(mono_ms());
        return ctl.playback().sys_volume_seq > seq1;
    }));
    CHECK(ctl.playback().sys_mute);
    ctl.playback_close();
    ctl.stop();
    rm_tree(d);
}

/* what a frame costs at the panel's size on the build box (NOT a board): the decode scale is chosen at decode, the YUV or the
 * JPEG goes to the panel's fit in one pass, so the cost follows the output pixels, not the picture's */
void decode_cost()
{
    std::string why;
    const AvLibs *av = real_av_libs(&why);
    const std::string mjpg = fixture("testsrc-720.mjpg");
    if (!av || !TurboJpeg::get().can_encode() || mjpg.empty() || !have_tool("ffmpeg")) {
        SKIP("full-screen decode cost: needs FFmpeg, libturbojpeg and the ffmpeg fixture");
        return;
    }
    const std::string d = make_temp_dir("fsc");
    const std::string mkv = d + "/mj.mkv", mp4 = d + "/h.mp4";
    const std::string cm = "ffmpeg -v error -y -f lavfi -i testsrc2=size=1920x1080:rate=30 -t 3 -c:v mjpeg -q:v 5 '" + mkv + "' > /dev/null 2>&1";
    const std::string ch = "ffmpeg -v error -y -f lavfi -i testsrc2=size=1280x720:rate=30 -t 3 -c:v libx264 -preset ultrafast -pix_fmt yuv420p -g 30 '" + mp4 +
                           "' > /dev/null 2>&1";
    if (std::system(cm.c_str()) != 0) {
        SKIP("full-screen decode cost: the build box's ffmpeg cannot make the MJPEG fixture");
        rm_tree(d);
        return;
    }
    const bool have_h264 = std::system(ch.c_str()) == 0;
    struct Box {
        int w, h;
    } boxes[] = {{352, 198}, {480, 320}, {800, 480}, {640, 480}, {320, 480}, {1280, 720}};
    for (const char *file : {mkv.c_str(), mp4.c_str()}) {
        if (file == mp4.c_str() && !have_h264) {
            SKIP("full-screen decode cost: no libx264 on the build box (H.264 not measured)");
            continue;
        }
        for (const Box &b : boxes) {
            VideoDecoder dec;
            CHECK(dec.open(*av, file, b.w, b.h, PixFmt::RGB565, &why));
            Picture p;
            std::int64_t pts = 0;
            int n = 0, got_w = 0, got_h = 0, denom = 0;
            const std::int64_t t0 = mono_us();
            while (n < 60 && dec.next(p, pts, false) == VideoDecoder::Picture_) {
                ++n;
                got_w = p.w;
                got_h = p.h;
                denom = p.denom;
            }
            const double ms = static_cast<double>(mono_us() - t0) / 1000.0 / std::max(1, n);
            std::fprintf(stderr, "full-screen decode cost (build box, NOT a board): %s %dx%d source, panel %dx%d -> picture %dx%d, decode scale 1/%d: %.2f ms a frame (%d frames)\n",
                         dec.mjpeg() ? "MJPEG" : "H.264", dec.width(), dec.height(), b.w, b.h, got_w, got_h, denom, ms, n);
            CHECK(n >= 50);
            CHECK(got_w <= b.w && got_h <= b.h); /* the whole frame inside the panel: letterboxed, never cropped */
            CHECK(got_w == b.w || got_h == b.h);  /* and as large as the panel allows */
            if (dec.mjpeg() && b.w == 480 && b.h == 320) CHECK_EQ(denom, 4); /* 1080p MJPEG decodes at 1/4 for a 480x320 panel */
            if (dec.mjpeg() && b.w == 800 && b.h == 480) CHECK_EQ(denom, 2);
        }
    }
    rm_tree(d);
}

} // namespace

void test_fullscreen()
{
    overlay_timer();
    form_state();
    double_tap();
    seek_maths();
    decode_scale();
    layouts();
    decode_cost();
    switch_through("1", "Trip_013_20261114-190500.mkv", "MJPEG 720p");
    switch_through("h264", "Trip_013_20261114-190500.mp4", "H.264 720p");
    paused_resize("1", "Trip_013_20261114-190500.mkv", "MJPEG 720p");
    paused_resize("h264", "Trip_013_20261114-190500.mp4", "H.264 720p");
    launcher_volume();
}
