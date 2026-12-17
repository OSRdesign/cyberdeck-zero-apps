/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, group netui (report 066 9.1, task V8): what the network screens bind to. The capture page's state for a network
 * camera (every capture state, the held link, the first picture), the loss toasts in the owner's words (END stop,
 * token_changed, a later refusal; nothing for a plain loss), the pick list's and the camera page's words, the Format page's
 * rate note against the firmware's measurements (XGA at the cap of 20: 18 fps, HD: 16 fps), the camera chip's rule (a lone
 * network camera has it, owner 2026-12-17), the pairing page's lines, Weak
 * Wi-Fi's rule; then the scenes' network cameras (scene_net.hpp): the variables, the seams answered with no socket (checks,
 * the found list, every pairing outcome), the finder that plays a saved camera with the fake camera; and the controller with
 * them: a network camera in use, its loss toasts, Refused and Busy in the picture area without the standing toast, Weak
 * Wi-Fi, the recording hold played by the script. The group runs with stderr captured: no token in it.
 */
#include "check.hpp"
#include "stderr_capture.hpp"

#include "app/controller.hpp"
#include "app/net_view.hpp"
#include "camera/fake_camera.hpp"
#include "jpeg/turbojpeg.hpp"
#include "net/net_cams.hpp"
#include "net/scene_net.hpp"
#include "scenes/fileops.hpp"

#include <chrono>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <thread>

using namespace vhs;
using namespace vhs::net;

namespace {

NetFacts net_facts(NetLink link = NetLink::Streaming)
{
    NetFacts f;
    f.net = true;
    f.have_link = true;
    f.key = "net:a1b2c3";
    f.name = "Garden cam";
    f.link = link;
    return f;
}

void capture_state()
{
    const NetFacts usb;
    CHECK(net_capture_state(CamState::NoCamera, usb, false, false) == NetCapState::None);
    CHECK(net_capture_state(CamState::Busy, usb, false, false) == NetCapState::None);
    NetFacts f = net_facts();
    CHECK(net_capture_state(CamState::Searching, f, false, false) == NetCapState::Connecting);
    CHECK(net_capture_state(CamState::Streaming, f, false, false) == NetCapState::Connecting); /* opened, no picture yet */
    CHECK(net_capture_state(CamState::Streaming, f, true, false) == NetCapState::None);
    CHECK(net_capture_state(CamState::Lost, f, true, false) == NetCapState::Reconnecting);
    CHECK(net_capture_state(CamState::NoCamera, f, false, false) == NetCapState::NotReachable);
    CHECK(net_capture_state(CamState::NotBack, f, true, false) == NetCapState::NotReachable);
    CHECK(net_capture_state(CamState::NoAccess, f, false, false) == NetCapState::Refused);
    CHECK(net_capture_state(CamState::Busy, f, false, false) == NetCapState::Busy);
    CHECK(net_capture_state(CamState::Failed, f, false, false) == NetCapState::None); /* the reason on the No camera page */
    /* a held link: Reconnecting over the last picture, but a scene that records shows its own tag (D5) */
    f.link = NetLink::Held;
    CHECK(net_capture_state(CamState::Streaming, f, true, false) == NetCapState::Reconnecting);
    CHECK(net_capture_state(CamState::Streaming, f, true, true) == NetCapState::None);
    CHECK_EQ(std::string(net_cap_state_name(NetCapState::NotReachable)), std::string("not-reachable"));
}

/* The camera chip's rule (0.1.2: two or more cameras; the owner's ruling of 2026-12-17: a lone network camera too) */
void chip_rule()
{
    CHECK(camera_chip(0, false) == CamChip::Hidden);
    CHECK(camera_chip(1, false) == CamChip::Hidden); /* a lone USB camera: no chip, as before */
    CHECK(camera_chip(1, true) == CamChip::PickList); /* a lone network camera: the chip, a tap opens the Camera pick list */
    CHECK(camera_chip(0, true) == CamChip::PickList); /* in use, not counted usable yet: still the chip */
    CHECK(camera_chip(2, false) == CamChip::Next);
    CHECK(camera_chip(2, true) == CamChip::Next);    /* with two or more the tap is the quick switch, network or not */
    CHECK(camera_chip(3, true) == CamChip::Next);
    Snapshot s;
    s.cameras = 1;
    s.net = true;
    s.net_key = "net:a1b2c3";
    s.camera_key = "net:a1b2c3";
    CHECK(snapshot_net_in_use(s));
    CHECK(snapshot_camera_chip(s) == CamChip::PickList);
    s.camera_key = "0bda:5832:01"; /* a USB camera in use while the network one is wanted */
    CHECK(!snapshot_net_in_use(s));
    CHECK(snapshot_camera_chip(s) == CamChip::Hidden);
    s.camera_key = "net:a1b2c3";
    s.net = false;
    CHECK(snapshot_camera_chip(s) == CamChip::Hidden);
    s.net = true;
    s.net_key.clear();
    CHECK(snapshot_camera_chip(s) == CamChip::Hidden);
    s.cameras = 2;
    CHECK(snapshot_camera_chip(s) == CamChip::Next);
}

void loss_words()
{
    NetFacts f = net_facts(NetLink::Gone);
    CHECK(net_loss_notice(f).text.empty()); /* no event yet */
    f.any_event = true;
    f.last = NetEvent::Ended;
    f.end_reason = "stop";
    CHECK_EQ(net_loss_notice(f).text, std::string("Garden cam stopped the stream."));
    f.end_reason = "token_changed";
    CHECK_EQ(net_loss_notice(f).text, std::string("Garden cam was paired again. Pair VHS again."));
    f.last = NetEvent::RefusedLater;
    CHECK_EQ(net_loss_notice(f).text, std::string("Garden cam refused VHS. Pair it again."));
    f.last = NetEvent::Gone; /* a plain loss: the picture area says it */
    CHECK(net_loss_notice(f).text.empty());
    f.last = NetEvent::Restarted;
    CHECK(net_loss_notice(f).text.empty());
    f.last = NetEvent::Ended;
    f.end_reason = "reboot";
    CHECK(net_loss_notice(f).text.empty());
    NetFacts usb;
    usb.any_event = true;
    usb.last = NetEvent::RefusedLater;
    CHECK(net_loss_notice(usb).text.empty());
    CHECK(net_loss_notice(f).text.find("unplugged") == std::string::npos);
}

void capture_words()
{
    NetCapText t = net_capture_text(NetCapState::Connecting, "Garden cam");
    CHECK_EQ(t.title, std::string("Connecting to Garden cam..."));
    CHECK(t.spinner && !t.pair && t.small.empty());
    t = net_capture_text(NetCapState::NotReachable, "Garden cam");
    CHECK_EQ(t.title, std::string("Garden cam is not reachable."));
    CHECK_EQ(t.small, std::string("Check that it has power and the same Wi-Fi."));
    t = net_capture_text(NetCapState::Refused, "Garden cam");
    CHECK_EQ(t.title, std::string("Garden cam refused VHS."));
    CHECK_EQ(t.small, std::string("Pair it again."));
    CHECK(t.pair && !t.spinner);
    t = net_capture_text(NetCapState::Busy, "Garden cam");
    CHECK_EQ(t.title, std::string("Garden cam is in use by another device."));
    CHECK_EQ(t.small, std::string("VHS connects when the other viewer closes."));
    CHECK_EQ(net_capture_text(NetCapState::Reconnecting, "Garden cam").title, std::string("Reconnecting..."));
    CHECK(net_capture_text(NetCapState::None, "Garden cam").title.empty());
    CHECK_EQ(net_capture_text(NetCapState::NotReachable, "").title, std::string("The camera is not reachable."));
    CHECK_EQ(net_away_tag("02:14", "Garden cam"), std::string("REC 02:14 - Waiting for Garden cam"));
    /* 0.9.0 (the board test, phase C): the REC timer runs on through a hold (the newest frame at 16.2 s on the timeline,
     * captured at t 100000; 16.1 s written) */
    CHECK_EQ(net_rec_timer_ms(0, 0, 0, 100000, 0), 0ll);                        /* nothing yet */
    CHECK_EQ(net_rec_timer_ms(16100, 16200, 100000, 100100, 0), 16100ll);       /* frames come: the last frame's end */
    CHECK_EQ(net_rec_timer_ms(16100, 16200, 100000, 100000 + kNetTimerStallMs, 0), 16200ll + kNetTimerStallMs);
    CHECK_EQ(net_rec_timer_ms(16257, 16200, 100000, 107000, 0), 23200ll);       /* 7 s away: 7 s on, late writes or not */
    CHECK_EQ(net_rec_timer_ms(23100, 23150, 107050, 107100, 23200), 23200ll);   /* the first frame after the gap: never back */
    CHECK_EQ(net_rec_timer_ms(23300, 23350, 107250, 107300, 23200), 23300ll);
    /* a name in CJK is passed through whole */
    CHECK_EQ(net_capture_text(NetCapState::Busy, "\xE5\xBA\xAD\xE5\x9B\xAD").title, std::string("\xE5\xBA\xAD\xE5\x9B\xAD is in use by another device."));
}

void words()
{
    CHECK_EQ(net_row_state_text(NetRowState::WiFi), std::string("Wi-Fi"));
    CHECK_EQ(net_row_state_text(NetRowState::CameraNetwork), std::string("Camera network"));
    CHECK_EQ(net_row_state_text(NetRowState::NotReachable), std::string("Not reachable"));
    CHECK_EQ(net_row_state_text(NetRowState::Checking), std::string("Checking..."));
    CHECK(net_row_state_text(NetRowState::None).empty());
    CHECK_EQ(net_mode_text("wifi"), std::string("Home Wi-Fi"));
    CHECK_EQ(net_mode_text("ap"), std::string("Camera network"));
    CHECK(net_mode_text("").empty());
    CHECK_EQ(net_signal_text(3), std::string("Good"));
    CHECK_EQ(net_signal_text(4), std::string("Very good"));
    CHECK_EQ(net_signal_text(1), std::string("Weak"));
    CHECK(net_signal_text(0).empty());
    CHECK_EQ(net_speed_text(18.4, 4.5), std::string("18 fps - 4.5 Mbit/s"));
    CHECK_EQ(net_speed_text(18, -1), std::string("18 fps"));
    CHECK(net_speed_text(-1, 4.5).empty());
    CHECK_EQ(net_temp_text(55.2), std::string("55 \xC2\xB0" "C"));
    CHECK(net_temp_text(-1000).empty());
    CHECK_EQ(net_quality_text(NetQuality::High), std::string("High"));
    CHECK_EQ(net_rate_text(NetRate::Fastest), std::string("Fastest"));
    CHECK_EQ(net_rate_text(NetRate::Fps10), std::string("10 fps"));
}

void rate_notes()
{
    /* the firmware's measurements (vhs-netcam README F1): XGA at the cap of 20 gave 18.6 fps, HD (17.4 the sensor's) 16.0 */
    CHECK_EQ(net_rate_estimate(27.8, 20), 18);
    CHECK_EQ(net_rate_estimate(17.4, 20), 16);
    CHECK_EQ(net_rate_estimate(11.1, 20), 10);
    CHECK_EQ(net_rate_estimate(25.2, 15), 13); /* Frame rate 15 */
    CHECK_EQ(net_rate_estimate(0, 20), 18);    /* the size's own rate unknown: the cap */
    CHECK_EQ(net_rate_estimate(17.4, -1), 16); /* no cap known */
    CHECK_EQ(net_rate_estimate(0, -1), 0);
    SceneCam c;
    c.name = "Garden cam";
    c.id = scene_cam_id(c.name);
    const NetInfo info = scene_cam_info(c);
    CHECK_EQ(net_rate_note(info, 1024, 768), std::string("About 18 fps over Wi-Fi"));
    CHECK_EQ(net_rate_note(info, 1280, 720), std::string("About 16 fps over Wi-Fi"));
    CHECK_EQ(net_rate_note(info, 1920, 1080), std::string("About 16 fps over Wi-Fi"));
    CHECK_EQ(net_rate_note(info, 640, 480), std::string("About 18 fps over Wi-Fi"));
    CHECK(net_rate_note(info, 640, 360).empty()); /* a size it does not list */
    /* 0.9.1: the camera's own network (its /info active_mode "ap") */
    SceneCam ap = c;
    ap.state = "ap";
    const NetInfo ai = scene_cam_info(ap);
    CHECK_EQ(net_rate_note(ai, 1280, 720), std::string("About 16 fps over the camera network"));
    CHECK(net_on_camera_network("ap"));
    CHECK(!net_on_camera_network("wifi"));
    CHECK(!net_on_camera_network(""));
    CHECK_EQ(std::string(net_format_footer(ai)), std::string("Rates are measured with this camera and depend on the camera network."));
    CHECK_EQ(std::string(net_format_footer(info)), std::string("Rates are measured with this camera and depend on the Wi-Fi."));
}

/* 0.9.1: the journal's words when Weak Wi-Fi's rule is due (the routerless board test said "(25, 0 dBm): weak Wi-Fi") */
void skip_note()
{
    NetFacts f = net_facts();
    f.stats.skipped = 25;
    f.stats.rssi = -72;
    CHECK_EQ(net_skip_note(f), std::string("frames skipped (25, -72 dBm): weak Wi-Fi"));
    f.camera_network = true;
    f.stats.rssi = 0;
    CHECK_EQ(net_skip_note(f), std::string("frames skipped (25): camera network"));
}

void pair_words()
{
    NetPairView v;
    v.name = "Garden cam";
    v.state = PairState::Waiting;
    NetPairText t = net_pair_text(v);
    CHECK_EQ(t.line, std::string("Hold the BOOT button on Garden cam for 3 seconds."));
    CHECK_EQ(t.small, std::string("It is the small button next to the USB socket."));
    CHECK(!t.retry);
    v.state = PairState::NotPressed;
    t = net_pair_text(v);
    CHECK_EQ(t.line, std::string("The button was not pressed in time."));
    CHECK_EQ(t.small, std::string("Garden cam did not answer? Check its power and the Wi-Fi."));
    CHECK(t.retry);
    v.state = PairState::NoAnswer;
    CHECK_EQ(net_pair_text(v).line, std::string("Garden cam did not answer."));
    v.state = PairState::Refused;
    v.why = PairWhy::SlowDown;
    t = net_pair_text(v);
    CHECK_EQ(t.line, std::string("Garden cam refused VHS."));
    CHECK(!t.small.empty() && t.retry);
    v.state = PairState::Paired;
    CHECK_EQ(net_pair_text(v).line, std::string("Paired."));
    v.name.clear();
    v.address = "192.168.1.50";
    v.state = PairState::Checking;
    CHECK_EQ(net_pair_text(v).line, std::string("Connecting to 192.168.1.50..."));
}

void weak_watch()
{
    /* the stream's first 5 s are its warm-up: then 5 or more skipped within 5 s */
    NetWeakWatch w;
    CHECK(!w.feed(0, -1));
    CHECK(!w.feed(0, 0));
    CHECK(!w.feed(5000, 0));
    CHECK(!w.feed(6000, 2));
    CHECK(!w.feed(7000, 4));
    CHECK(w.feed(8000, 6));   /* 6 within 5 s */
    CHECK(!w.feed(9000, 30)); /* told: a minute of quiet */
    CHECK(!w.feed(35000, 80));
    CHECK(!w.feed(68000, 115));
    CHECK(w.feed(69000, 121)); /* the minute is over: 6 more within 5 s */
    /* slow skips spread out never add up to the toast */
    NetWeakWatch s;
    bool told = false;
    for (int i = 0; i < 60; ++i) told = told || s.feed(i * 1000, i / 2);
    CHECK(!told);
    /* the board test: 5 or 6 frames skipped as the stream starts (B146), then none: no toast */
    NetWeakWatch b;
    told = false;
    for (int i = 0; i < 30; ++i) told = told || b.feed(i * 500, std::min(i, 6), -72);
    CHECK(!told);
    /* ... as many within the warm-up's last second: none either; after it they count */
    NetWeakWatch e;
    CHECK(!e.feed(0, 0));
    CHECK(!e.feed(4000, 1));
    CHECK(!e.feed(4900, 9));
    CHECK(!e.feed(5500, 10));
    CHECK(e.feed(6500, 14));
    /* a new stream counts again, with its warm-up; reset() is a new stream too */
    NetWeakWatch r;
    CHECK(!r.feed(0, 100));
    CHECK(!r.feed(1000, 0));
    CHECK(!r.feed(2000, 7));
    CHECK(!r.feed(6000, 7));
    CHECK(r.feed(8000, 12));
    NetWeakWatch q;
    CHECK(!q.feed(0, 0));
    CHECK(!q.feed(6000, 0));
    q.reset();
    CHECK(!q.feed(7000, 0));
    CHECK(!q.feed(9000, 10)); /* the warm-up again */
    CHECK(!q.feed(12000, 10));
    CHECK(q.feed(13000, 16));
    /* the signal: Good or Very good (-65 dBm and up) is not weak Wi-Fi; Fair, Weak and unknown are */
    for (const long long rssi : {-40LL, -52LL, -64LL, -65LL}) {
        NetWeakWatch g;
        g.feed(0, 0, rssi);
        g.feed(6000, 0, rssi);
        CHECK(!g.feed(8000, 20, rssi));
    }
    for (const long long rssi : {-1LL, 0LL, -66LL, -72LL, -90LL}) {
        NetWeakWatch g;
        g.feed(0, 0, rssi);
        g.feed(6000, 0, rssi);
        CHECK(g.feed(8000, 20, rssi));
    }
    CHECK_EQ(NetWeakWatch::kWarmupMs, 5000);
    CHECK_EQ(net_weak_text("Garden cam"), std::string("Weak Wi-Fi: Garden cam is dropping frames."));
}

/* ---- the scenes' network cameras ------------------------------------------------------------------------------------- */

void scene_parse()
{
    SceneNetSpec s;
    std::string warn;
    parse_scene_net("Garden cam:wifi:-52, Porch cam:ap,Workshop cam:off,Shed:wrong", "vhs-cam-7f3a,Garden cam", "paired@1500",
                    "Garden cam", s, &warn);
    CHECK_EQ(s.saved.size(), std::size_t(4));
    CHECK_EQ(s.saved[0].name, std::string("Garden cam"));
    CHECK_EQ(s.saved[0].id, scene_cam_id("Garden cam"));
    CHECK_EQ(s.saved[0].id.size(), std::size_t(6));
    CHECK(valid_net_id(s.saved[0].id));
    CHECK_EQ(s.saved[0].address, std::string("192.168.1.50"));
    CHECK_EQ(s.saved[0].rssi, -52);
    CHECK_EQ(s.saved[1].state, std::string("ap"));
    CHECK_EQ(s.saved[1].address, std::string("10.44.0.1"));
    CHECK_EQ(s.saved[2].state, std::string("off"));
    CHECK_EQ(s.saved[3].state, std::string("wifi")); /* an unknown state: warned, Wi-Fi */
    CHECK(warn.find("wrong") != std::string::npos);
    CHECK_EQ(s.found.size(), std::size_t(2));
    CHECK(!s.found[0].saved);
    CHECK_EQ(s.found[0].host, std::string("vhs-cam-7f3a"));
    CHECK(s.found[1].saved && s.found[1].id == s.saved[0].id);
    CHECK_EQ(s.pair, std::string("paired"));
    CHECK_EQ(s.pair_ms, 1500);
    CHECK_EQ(s.netcam, std::string("Garden cam"));
    CHECK_EQ(scene_net_key(s, "Porch cam"), "net:" + s.saved[1].id);
    CHECK(scene_net_key(s, "Nobody").empty());
    SceneNetSpec e;
    parse_scene_net("", "none", "", "Nobody", e, &warn);
    CHECK(e.found.empty() && e.netcam.empty() && !e.any());
}

bool wait_for(int ms, const std::function<bool()> &pred)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (pred()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return pred();
}

std::int64_t now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void scene_netcams()
{
    SceneNetSpec spec;
    parse_scene_net("Garden cam:wifi:-52,Porch cam:ap,Workshop cam:off,Gate cam:refused", "vhs-cam-7f3a,Garden cam", "paired@300", "",
                    spec);
    NetCamsOptions o;
    scene_net_options(spec, o);
    o.probe_watch_ms = 100;
    o.probe_idle_ms = 100;
    o.mdns_fallback_ms = 0;
    o.find_every_ms = 50;
    NetCams nc(posix_file_ops(), o);
    scene_net_seed(spec, nc.store());
    CHECK_EQ(nc.store().size(), std::size_t(4));
    /* the checks: the states from the seams */
    CHECK(wait_for(3000, [&] {
        nc.step(now_ms());
        return nc.checks_done() >= 4;
    }));
    std::map<std::string, NetRowState> st;
    for (const CameraEntry &e : nc.entries()) st[e.label] = e.net;
    CHECK(st["Garden cam"] == NetRowState::WiFi);
    CHECK(st["Porch cam"] == NetRowState::CameraNetwork);
    CHECK(st["Workshop cam"] == NetRowState::NotReachable);
    CHECK(st["Gate cam"] == NetRowState::Refused);
    for (const CameraEntry &e : nc.entries())
        if (e.label == "Garden cam") CHECK_EQ(e.bars, 4);
    const NetCamPage pg = nc.page(scene_net_key(spec, "Garden cam"));
    CHECK(pg.found);
    CHECK_EQ(pg.address, std::string("192.168.1.50"));
    CHECK_EQ(pg.mode, std::string("wifi"));
    CHECK_EQ(pg.bars, 4);
    CHECK(pg.temp > 50 && pg.temp < 60);
    /* the found list: New and Saved */
    nc.find_start();
    CHECK(wait_for(3000, [&] {
        nc.step(now_ms());
        return nc.found().rounds >= 1;
    }));
    const NetFoundView fv = nc.found();
    CHECK_EQ(fv.cameras.size(), std::size_t(2));
    CHECK(!fv.cameras[0].saved);
    CHECK(fv.cameras[1].saved);
    /* pairing the new one: the token after 300 ms, saved in memory, listed */
    CHECK(nc.pair_found(fv.cameras[0].id, now_ms()));
    CHECK(nc.pair_view(now_ms()).state == PairState::Waiting);
    CHECK(wait_for(5000, [&] {
        nc.step(now_ms());
        return nc.pair_view(now_ms()).state == PairState::Paired && !nc.pair_view(now_ms()).key.empty();
    }));
    const NetPairView pv = nc.pair_view(now_ms());
    CHECK_EQ(pv.name, std::string("vhs-cam-7f3a"));
    CHECK(!pv.known);
    CHECK(nc.is_saved(pv.key));
    nc.pair_close();
    nc.find_stop();
    /* a saved camera paired again at its address (the capture page's Pair again) */
    CHECK(nc.pair_saved(scene_net_key(spec, "Garden cam"), now_ms()) == NetResult::Ok);
    CHECK_EQ(nc.pair_view(now_ms()).name, std::string("Garden cam"));
    CHECK(wait_for(5000, [&] {
        nc.step(now_ms());
        return nc.pair_view(now_ms()).state == PairState::Paired;
    }));
    CHECK(nc.pair_view(now_ms()).known);
    nc.pair_close();
    CHECK(nc.pair_saved("net:nobody", now_ms()) == NetResult::Unknown);
    /* a typed token: refused (the scenes take only the button) */
    CHECK(nc.pair_address("192.168.1.50", "abcdef0123", now_ms()) == NetResult::Ok);
    CHECK(wait_for(5000, [&] {
        nc.step(now_ms());
        return pair_final(nc.pair_view(now_ms()).state);
    }));
    CHECK(nc.pair_view(now_ms()).state == PairState::Paired); /* paired@300: past it, the typed token is taken too */
    nc.pair_close();
    /* the page's changes go through the post seam */
    CHECK(nc.set_quality(scene_net_key(spec, "Garden cam"), NetQuality::High) == NetResult::Ok);
    CHECK(wait_for(3000, [&] {
        nc.step(now_ms());
        return nc.page(scene_net_key(spec, "Garden cam")).apply == NetApply::Done;
    }));
    CHECK(wait_for(3000, [&] {
        nc.step(now_ms());
        return nc.idle();
    }));
}

void scene_pair_outcomes()
{
    struct Case {
        const char *how;
        PairState want;
        PairWhy why;
    } cases[] = {{"notpressed@600", PairState::NotPressed, PairWhy::None},
                 {"noanswer@600", PairState::NoAnswer, PairWhy::None},
                 {"refused", PairState::Refused, PairWhy::LanOnly},
                 {"slowdown", PairState::Refused, PairWhy::SlowDown}};
    for (const Case &c : cases) {
        SceneNetSpec spec;
        parse_scene_net("Garden cam:wifi", "Garden cam", c.how, "", spec);
        NetCamsOptions o;
        scene_net_options(spec, o);
        NetCams nc(posix_file_ops(), o);
        scene_net_seed(spec, nc.store());
        CHECK(nc.pair_saved(scene_net_key(spec, "Garden cam"), now_ms()) == NetResult::Ok);
        CHECK(wait_for(12000, [&] {
            nc.step(now_ms());
            return pair_final(nc.pair_view(now_ms()).state);
        }));
        const NetPairView v = nc.pair_view(now_ms());
        CHECK(v.state == c.want);
        CHECK(v.why == c.why);
        nc.pair_close();
    }
    /* wait: the 60 s window runs (the countdown) */
    SceneNetSpec spec;
    parse_scene_net("Garden cam:wifi", "", "wait", "", spec);
    NetCamsOptions o;
    scene_net_options(spec, o);
    NetCams nc(posix_file_ops(), o);
    scene_net_seed(spec, nc.store());
    CHECK(nc.pair_saved(scene_net_key(spec, "Garden cam"), now_ms()) == NetResult::Ok);
    nc.step(now_ms());
    const NetPairView v = nc.pair_view(now_ms());
    CHECK(v.state == PairState::Waiting);
    CHECK(v.remaining_s >= 59 && v.remaining_s <= 60);
    nc.pair_cancel();
    nc.pair_close();
}

/* A finder that hands out one camera, and records the preference */
struct OneFinder : CameraFinder {
    CameraRef ref;
    bool there = true;
    std::string pref;
    bool find(CameraRef &out) override
    {
        if (!there) return false;
        out = ref;
        return true;
    }
    void prefer(const std::string &k) override { pref = k; }
};

void scene_finder()
{
    SceneNetSpec spec;
    parse_scene_net("Garden cam:wifi,Workshop cam:off", "", "", "Garden cam", spec);
    NetCamsOptions o;
    scene_net_options(spec, o);
    NetCams nc(posix_file_ops(), o);
    scene_net_seed(spec, nc.store());
    auto usb = std::make_unique<OneFinder>();
    usb->ref.path = "fake:camera";
    usb->ref.id.vid = "a108";
    usb->ref.id.pid = "2240";
    usb->ref.id.devpath = "1-1.2";
    usb->ref.id.product = "UGREEN FineCam";
    OneFinder *usb_raw = usb.get();
    auto inner = std::make_unique<OneFinder>();
    inner->ref = usb->ref;
    OneFinder *inner_raw = inner.get();
    /* the inner finder stands for the composite one; usb_raw is the fake camera's own finder */
    std::unique_ptr<CameraFinder> keep_usb(std::move(usb));
    auto f = make_scene_net_finder(std::move(inner), usb_raw, spec, nc);
    CameraRef r;
    /* a USB pick: as it is */
    f->prefer(usb_raw->ref.key());
    CHECK(f->find(r));
    CHECK_EQ(r.key(), usb_raw->ref.key());
    CHECK_EQ(inner_raw->pref, usb_raw->ref.key());
    /* the saved camera: the fake camera under its identity */
    const std::string key = scene_net_key(spec, "Garden cam");
    f->prefer(key);
    CHECK(f->find(r));
    CHECK_EQ(r.path, std::string("fake:camera"));
    CHECK_EQ(r.key(), key);
    CHECK_EQ(r.id.product, std::string("Garden cam"));
    CHECK_EQ(r.id.manufacturer, std::string(kNetMake));
    CHECK(r.id.devpath.empty()); /* no USB microphone found for it */
    /* not reachable: nothing to open */
    f->prefer(scene_net_key(spec, "Workshop cam"));
    CHECK(!f->find(r));
    /* the fake camera unplugged: nothing either */
    f->prefer(key);
    usb_raw->there = false;
    CHECK(!f->find(r));
    /* a network path from the inner finder is never opened in a scene */
    f->prefer("a108:2240@1-1.2");
    inner_raw->ref.path = "net:192.168.1.50:80";
    CHECK(!f->find(r));
}

/* ---- the controller with the scenes' cameras -------------------------------------------------------------------------- */

bool step_until(Controller &ctl, int ms, const std::function<bool(const Snapshot &)> &pred, Snapshot *last = nullptr,
                std::vector<std::string> *toasts = nullptr)
{
    Snapshot s;
    const bool ok = wait_for(ms, [&] {
        s = ctl.step(now_ms());
        if (toasts && !s.notice.text.empty() && (toasts->empty() || toasts->back() != s.notice.text)) toasts->push_back(s.notice.text);
        return pred(s);
    });
    if (last) *last = s;
    return ok;
}

bool has(const std::vector<std::string> &v, const std::string &t)
{
    for (const std::string &x : v)
        if (x == t) return true;
    return false;
}

ControllerConfig scene_config(const std::string &dir, const std::string &script)
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = dir + "/VHS";
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.fake_net = "Garden cam:wifi:-52,Porch cam:ap";
    c.fake_netcam = "Garden cam";
    c.fake_script = script;
    c.net_opt.probe_watch_ms = 200;
    c.net_opt.probe_idle_ms = 200;
    return c;
}

void scene_controller()
{
    if (!TurboJpeg::get().can_encode()) {
        SKIP("netui controller: no libturbojpeg.so.0 (the fake camera's pictures)");
        return;
    }
    const std::string dir = make_temp_dir("netui");
    {
        /* in use: the network camera's name, key and bars; END stop in the owner's words, never "Camera unplugged." The
         * skipped frames count after the stream's 5 s warm-up, at a Fair signal (-72 dBm, 2 bars) */
        ControllerConfig cc = scene_config(dir, "netweak@7500,netstop@8500");
        cc.fake_net = "Garden cam:wifi:-72,Porch cam:ap";
        Controller ctl(cc);
        ctl.start();
        Snapshot s;
        std::vector<std::string> toasts;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.net_state == NetCapState::None; }, &s,
                         &toasts));
        CHECK(s.net);
        CHECK_EQ(s.net_name, std::string("Garden cam"));
        CHECK_EQ(s.camera, std::string("Garden cam"));
        CHECK_EQ(s.camera_key, "net:" + scene_cam_id("Garden cam"));
        CHECK_EQ(s.net_bars, 2);
        CHECK(step_until(ctl, 12000, [](const Snapshot &x) { return x.state == CamState::Lost || x.state == CamState::NotBack; }, &s,
                         &toasts));
        /* the toasts queue: the stop's shows once the weak one is over */
        step_until(ctl, 9000, [&](const Snapshot &) { return has(toasts, "Garden cam stopped the stream."); }, &s, &toasts);
        CHECK(has(toasts, "Weak Wi-Fi: Garden cam is dropping frames."));
        CHECK(has(toasts, "Garden cam stopped the stream."));
        CHECK(!has(toasts, kNoticeUnplugged));
        CHECK(s.net_state == NetCapState::Reconnecting || s.net_state == NetCapState::NotReachable);
        ctl.stop();
    }
    {
        /* 0.9.1 (the routerless board test): a camera on its own network has no station signal (0 dBm): no bars, and the frames it
         * skips never make the Weak Wi-Fi toast (the journal says "frames skipped (N): camera network", checked at the end) */
        ControllerConfig cc = scene_config(dir, "netweak@7500,netweak@8500");
        cc.fake_net = "Porch cam:ap";
        cc.fake_netcam = "Porch cam";
        const std::int64_t t0 = now_ms();
        Controller ctl(cc);
        ctl.start();
        Snapshot s;
        std::vector<std::string> toasts;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.net_state == NetCapState::None; }, &s,
                         &toasts));
        CHECK(s.net);
        CHECK(s.net_ap);
        CHECK_EQ(s.net_bars, 0);
        CHECK_EQ(s.net_name, std::string("Porch cam"));
        step_until(ctl, 15000, [&](const Snapshot &) { return now_ms() - t0 > 10500; }, &s, &toasts);
        CHECK(s.net_ap);
        CHECK(!has(toasts, "Weak Wi-Fi: Porch cam is dropping frames."));
        /* its microphone's row says the camera network; the Format note too */
        const std::vector<SoundChoice> rows = ctl.sound_choices();
        CHECK(!rows.empty() && rows[0].trail == "16 kHz - direct");
        std::string name;
        NetInfo info;
        CHECK(ctl.net_format_info(name, info));
        CHECK_EQ(net_rate_note(info, 1280, 720), std::string("About 16 fps over the camera network"));
        ctl.stop();
    }
    {
        /* a later refusal: its toast, then Refused in the picture area (no standing "no access" toast); "Pair again" pairs it */
        Controller ctl(scene_config(dir, "netrefused@2500,replug@3500"));
        ctl.start();
        Snapshot s;
        std::vector<std::string> toasts;
        CHECK(step_until(ctl, 10000, [](const Snapshot &x) { return x.state == CamState::NoAccess; }, &s, &toasts));
        CHECK(s.net_state == NetCapState::Refused);
        CHECK(has(toasts, "Garden cam refused VHS. Pair it again."));
        CHECK(!has(toasts, kNoticeNoAccess));
        CHECK(s.notice.text != kNoticeNoAccess);
        CHECK(ctl.net_pair_saved(s.net_key) == NetResult::Ok);
        CHECK_EQ(ctl.net_pair().name, std::string("Garden cam"));
        ctl.net_pair_close();
        ctl.stop();
    }
    {
        /* the owner's ruling of 2026-12-17: a lone network camera has the camera chip (a tap: the Camera pick list) */
        ControllerConfig cc = scene_config(dir, "");
        cc.fake_net = "Garden cam:wifi:-52";
        Controller ctl(cc);
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.net_state == NetCapState::None; }, &s));
        CHECK_EQ(s.cameras, 1);
        CHECK(snapshot_net_in_use(s));
        CHECK(snapshot_camera_chip(s) == CamChip::PickList);
        CHECK_EQ(s.camera_label, std::string("Garden cam")); /* the chip's name */
        ctl.stop();
    }
    {
        /* a lone USB camera: no chip, as before */
        ControllerConfig cc = scene_config(dir, "");
        cc.fake_net.clear();
        cc.fake_netcam.clear();
        Controller ctl(cc);
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
        CHECK(s.cameras <= 1); /* the plain fake camera is not listed until a chooser asks (0) */
        CHECK(!s.net);
        CHECK(snapshot_camera_chip(s) == CamChip::Hidden);
        ctl.stop();
    }
    {
        /* busy: the picture area's message, no standing toast */
        Controller ctl(scene_config(dir, "busy@0"));
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Busy; }, &s));
        CHECK(s.net_state == NetCapState::Busy);
        CHECK(s.notice.text != kNoticeBusy);
        ctl.stop();
    }
    {
        /* the recording hold: Waiting for Garden cam, back (its toast), then away past the hold: the scene ends and is saved */
        ControllerConfig c = scene_config(dir, "nethold@3500,netback@5000,nethold@6000,netaway@7000");
        c.settings_overrides = "sound_input=none,format=mjpeg:1280x720";
        Controller ctl(c);
        ctl.start();
        Snapshot s;
        std::vector<std::string> toasts;
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.net_state == NetCapState::None; }, &s));
        ctl.toggle_capture_mode(false);
        ctl.shutter(now_ms());
        CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return x.rec_started; }, &s, &toasts));
        CHECK(s.rec_net);
        CHECK_EQ(s.rec_net_name, std::string("Garden cam"));
        CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return x.rec_net_away; }, &s, &toasts));
        CHECK(s.recording);
        CHECK(s.net_state == NetCapState::None); /* the REC tag says it, not the picture area */
        CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return !x.rec_net_away && x.recording; }, &s, &toasts));
        CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return !x.recording; }, &s, &toasts));
        step_until(ctl, 9000, [&](const Snapshot &) { return has(toasts, "Garden cam was away for 10 seconds. The scene is saved."); }, &s,
                   &toasts);
        CHECK(has(toasts, "Garden cam is back."));
        CHECK(has(toasts, "Garden cam was away for 10 seconds. The scene is saved."));
        CHECK(!has(toasts, kNoticeUnplugged));
        CHECK_EQ(s.scenes_recorded, 1);
        ctl.stop();
    }
}

} // namespace

void test_netui()
{
    StderrToFile log;
    const bool capturing = log.begin("netuilog");
    capture_state();
    capture_words();
    chip_rule();
    loss_words();
    words();
    rate_notes();
    skip_note();
    pair_words();
    weak_watch();
    scene_parse();
    scene_netcams();
    scene_pair_outcomes();
    scene_finder();
    scene_controller();
    const std::string text = capturing ? log.end() : std::string();
    if (capturing) std::fputs(text.c_str(), stderr);
    CHECK(text.find("scene-token") == std::string::npos); /* the scenes' stand-in token is never printed either */
    if (capturing) { /* 0.9.1: the camera network's skips, without dBm; the Wi-Fi one's with them */
        CHECK(text.find("): camera network") != std::string::npos);
        CHECK(text.find(" -1 dBm)") == std::string::npos && text.find(" 0 dBm)") == std::string::npos);
        CHECK(text.find("-72 dBm): weak Wi-Fi") != std::string::npos);
    }
}
