/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P2c (0.4.0): the camera controls. The four controls read from the camera by QUERYCTRL / QUERYMENU (a control the camera
 * lacks is absent), the model behind the page (ranges, steps, the inactive switch, Default, only what changed is saved), the
 * per-camera file (keys, load, save, migration, by-id fallback, unknown keys kept, a damaged file), the saved values written at
 * every open (a re-enumerated camera forgets them), every step applied and saved at once, and the edit page's geometry in
 * many screens.
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "camera/basic_controls.hpp"
#include "camera/camera_store.hpp"
#include "camera/capture.hpp"
#include "camera/controls_model.hpp"
#include "camera/fake_camera.hpp"
#include "layout/edit_layout.hpp"
#include "live/clock.hpp"
#include "scenes/fileops.hpp"

#include <chrono>
#include <fstream>
#include <iterator>
#include <thread>

std::string make_temp_dir(const char *tag);
void rm_tree(const std::string &dir);
bool wait_for(int ms, const std::function<bool()> &pred);

using namespace vhs;

namespace {

BasicControls read_caps(const std::string &list)
{
    FakeOptions o;
    o.realtime = false;
    o.frames = 2;
    CHECK(parse_fake_ctls(list, o));
    FakeCamera cam(o);
    const int fd = cam.open(FakeCamera::kPath);
    const BasicControls b = query_basic_controls(cam, fd);
    cam.close(fd);
    return b;
}

void query()
{
    const BasicControls none = read_caps("none");
    CHECK(!none.any() && !none.has_wb() && !none.has_zoom() && !none.has_power());
    CHECK_EQ(basic_controls_log(none), std::string("controls: none of white balance, zoom, power line"));
    const BasicControls all = read_caps("wb,zoom,power");
    CHECK(all.has_wb() && all.has_wb_auto() && all.has_zoom() && all.has_power());
    CHECK_EQ(all.wb_temp.min, 2300);
    CHECK_EQ(all.wb_temp.max, 6500);
    CHECK_EQ(all.wb_temp.step, 100);
    CHECK_EQ(all.wb_temp.def, 4600);
    CHECK(all.wb_temp.inactive); /* the temperature is inactive while the camera's automatic switch is on */
    CHECK_EQ(all.wb_auto.value, 1);
    CHECK_EQ(all.zoom.min, 100);
    CHECK_EQ(all.zoom.max, 400);
    CHECK_EQ(all.power.value, kPower50);
    CHECK_EQ(static_cast<int>(all.power_menu.size()), 3);
    CHECK((all.power_choices() == std::vector<int>{kPower50, kPower60, kPowerOff}));
    CHECK_EQ(basic_controls_log(all), std::string("controls: white balance 2300..6500 (auto on), zoom 100..400, power line 1"));
    /* the camera's own Auto entry is offered last when it lists it */
    CHECK((read_caps("power_auto").power_choices() == std::vector<int>{kPower50, kPower60, kPowerOff, kPowerAuto}));
    /* each control alone: the others are absent */
    CHECK(read_caps("wb").any() && !read_caps("wb").has_zoom() && !read_caps("wb").has_power());
    CHECK(read_caps("zoom").has_zoom() && !read_caps("zoom").has_wb());
    CHECK(read_caps("power").has_power() && !read_caps("power").has_wb());
    /* a temperature without the switch */
    const BasicControls na = read_caps("wb_no_auto");
    CHECK(na.has_wb() && !na.has_wb_auto() && !na.wb_temp.inactive);
}

void write_and_read()
{
    FakeOptions o;
    o.realtime = false;
    o.frames = 2;
    parse_fake_ctls("wb,zoom,power", o);
    FakeCamera cam(o);
    const int fd = cam.open(FakeCamera::kPath);
    CHECK(!write_control(cam, fd, kCidWhiteBalanceTemperature, 5000)); /* inactive while automatic */
    CHECK(write_control(cam, fd, kCidAutoWhiteBalance, 0));
    CHECK(write_control(cam, fd, kCidWhiteBalanceTemperature, 5000));
    CHECK(write_control(cam, fd, kCidZoomAbsolute, 250));
    CHECK(write_control(cam, fd, kCidPowerLineFrequency, kPower60));
    CHECK(!write_control(cam, fd, kCidZoomAbsolute, 500)); /* out of range */
    const BasicControls b = query_basic_controls(cam, fd);
    CHECK_EQ(b.wb_temp.value, 5000);
    CHECK(!b.wb_temp.inactive);
    CHECK_EQ(b.zoom.value, 250);
    CHECK_EQ(b.power.value, kPower60);
    CHECK_EQ(static_cast<int>(cam.ctl_history().size()), 4);
    cam.forget_controls();
    CHECK_EQ(cam.wb_temp(), 4600);
    CHECK_EQ(cam.wb_auto(), 1);
    cam.close(fd);
}

ControlsModel model_for(const std::string &list, const SavedControls *saved = nullptr, bool exposure = false)
{
    ControlsModel m;
    m.configure(read_caps(list), exposure, saved);
    return m;
}

void model()
{
    /* hide-absent: only what the camera has is a row, in page order */
    {
        const ControlsModel none = model_for("none");
        CHECK(!none.any() && none.rows().empty());
        const ControlsModel c270 = model_for("wb,power", nullptr, true);
        CHECK((c270.rows() == std::vector<CtlId>{CtlId::Exposure, CtlId::WhiteBalance, CtlId::PowerLine}));
        CHECK(!c270.available(CtlId::Zoom));
        const ControlsModel fine = model_for("wb,zoom,power", nullptr, true);
        CHECK_EQ(static_cast<int>(fine.rows().size()), 4);
        CHECK(!fine.changed());
    }
    ControlsModel m = model_for("wb,zoom,power", nullptr, true);
    /* the words of the page */
    CHECK_EQ(std::string(ControlsModel::label(CtlId::WhiteBalance)), std::string("White balance"));
    CHECK_EQ(m.value_text(CtlId::Exposure), std::string("Auto"));
    CHECK_EQ(m.value_text(CtlId::WhiteBalance), std::string("Auto")); /* the switch is on */
    CHECK_EQ(m.edit_value_text(CtlId::WhiteBalance), std::string("4600 K"));
    CHECK_EQ(m.value_text(CtlId::Zoom), std::string("100 %"));
    CHECK_EQ(m.value_text(CtlId::PowerLine), std::string("50 Hz"));
    CHECK_EQ(m.range_text(CtlId::WhiteBalance), std::string("2300 to 6500 K"));
    CHECK_EQ(m.range_text(CtlId::Zoom), std::string("100 to 400 %"));
    CHECK_EQ(m.range_text(CtlId::Exposure), std::string("-2 to +2"));
    CHECK((m.deltas(CtlId::WhiteBalance) == std::vector<int>{-500, -100, 100, 500}));
    CHECK((m.deltas(CtlId::Zoom) == std::vector<int>{-50, -10, 10, 50}));
    CHECK((m.deltas(CtlId::Exposure) == std::vector<int>{-1, 1}));
    CHECK_EQ(ControlsModel::delta_text(CtlId::WhiteBalance, -500), std::string("-500"));
    CHECK_EQ(ControlsModel::delta_text(CtlId::WhiteBalance, 100), std::string("+100"));
    /* dependent controls: the temperature is greyed while Auto is on, and takes no step */
    CHECK(m.inactive(CtlId::WhiteBalance));
    CHECK(m.step(CtlId::WhiteBalance, 100).empty());
    CHECK(!m.changed());
    /* the switch off: the temperature stays what it was (the picture does not jump), and steps work */
    std::vector<CtlWrite> w = m.set_auto(false);
    CHECK_EQ(static_cast<int>(w.size()), 2);
    CHECK_EQ(w[0].cid, kCidAutoWhiteBalance);
    CHECK_EQ(w[0].value, 0);
    CHECK_EQ(w[1].cid, kCidWhiteBalanceTemperature);
    CHECK_EQ(w[1].value, 4600);
    CHECK(!m.inactive(CtlId::WhiteBalance));
    CHECK_EQ(m.value_text(CtlId::WhiteBalance), std::string("4600 K"));
    w = m.step(CtlId::WhiteBalance, 500);
    CHECK_EQ(static_cast<int>(w.size()), 1);
    CHECK_EQ(w[0].value, 5100);
    CHECK(m.changed());
    /* the end of the range: clamped, then nothing to write */
    CHECK_EQ(m.step(CtlId::WhiteBalance, 500).front().value, 5600);
    m.step(CtlId::WhiteBalance, 500);
    CHECK_EQ(m.step(CtlId::WhiteBalance, 500).front().value, 6500);
    CHECK(m.at_max(CtlId::WhiteBalance));
    CHECK(m.step(CtlId::WhiteBalance, 100).empty());
    CHECK_EQ(m.step(CtlId::WhiteBalance, -500).front().value, 6000);
    /* zoom: the percent, 10 and 50 a step, clamped at 100 and 400 */
    CHECK(m.step(CtlId::Zoom, -10).empty());
    CHECK(m.at_min(CtlId::Zoom));
    CHECK_EQ(m.step(CtlId::Zoom, 50).front().value, 150);
    CHECK_EQ(m.step(CtlId::Zoom, 10).front().value, 160);
    CHECK_EQ(m.value_text(CtlId::Zoom), std::string("160 %"));
    for (int i = 0; i < 10; ++i) m.step(CtlId::Zoom, 50);
    CHECK_EQ(m.value(CtlId::Zoom), 400);
    /* power line: a pick, an offered value only */
    CHECK(m.set_power(kPowerAuto).empty()); /* the camera does not list Auto */
    CHECK_EQ(m.set_power(kPower60).front().value, kPower60);
    CHECK(m.set_power(kPower60).empty());
    CHECK_EQ(m.value_text(CtlId::PowerLine), std::string("60 Hz"));
    CHECK_EQ(ControlsModel::power_text(kPowerOff), std::string("Off"));
    /* what is saved: the user's changes only */
    m.exposure_changed(1);
    SavedControls s = m.saved();
    CHECK(s.wb_auto && !*s.wb_auto);
    CHECK_EQ(*s.wb_k, 6000);
    CHECK_EQ(*s.zoom, 400);
    CHECK_EQ(*s.power, kPower60);
    CHECK_EQ(*s.exposure, 1);
    /* Default of one control forgets that change only */
    w = m.reset(CtlId::Zoom);
    CHECK_EQ(w.front().value, 100);
    CHECK(!m.saved().zoom && m.saved().power);
    /* Reset: every control to the camera's defaults, nothing left to save */
    w = m.reset_all();
    CHECK(!w.empty());
    CHECK(m.saved().empty());
    CHECK(!m.changed());
    CHECK_EQ(m.value_text(CtlId::WhiteBalance), std::string("Auto"));
    CHECK_EQ(m.value_text(CtlId::PowerLine), std::string("50 Hz"));
    CHECK_EQ(m.value_text(CtlId::Exposure), std::string("Auto"));
    /* a value equal to the camera's default is not saved: Auto back on drops the temperature too */
    m.set_auto(false);
    m.step(CtlId::WhiteBalance, 100);
    CHECK(m.changed());
    m.set_auto(true);
    CHECK(m.saved().empty());
    m.set_power(kPower60);
    m.set_power(kPower50);
    CHECK(m.saved().empty());
    /* a camera with no switch: the temperature is the control, saved when off its default */
    ControlsModel n = model_for("wb_no_auto");
    CHECK(!n.has_auto_switch(CtlId::WhiteBalance) && !n.inactive(CtlId::WhiteBalance));
    CHECK_EQ(n.value_text(CtlId::WhiteBalance), std::string("4600 K"));
    CHECK_EQ(n.step(CtlId::WhiteBalance, -100).front().value, 4500);
    CHECK_EQ(*n.saved().wb_k, 4500);
    CHECK(!n.saved().wb_auto);
    /* saved values come back as the values shown, and as the writes of every open */
    SavedControls sv;
    sv.wb_auto = false;
    sv.wb_k = 3333; /* off the camera's step: it snaps */
    sv.zoom = 175;
    sv.power = kPower60;
    sv.exposure = -1;
    const BasicControls caps = read_caps("wb,zoom,power");
    ControlsModel k;
    k.configure(caps, true, &sv);
    CHECK_EQ(k.value_text(CtlId::WhiteBalance), std::string("3300 K"));
    CHECK_EQ(k.value_text(CtlId::Zoom), std::string("175 %"));
    CHECK_EQ(k.value_text(CtlId::PowerLine), std::string("60 Hz"));
    CHECK_EQ(k.value_text(CtlId::Exposure), std::string("-1"));
    CHECK(k.changed());
    const std::vector<CtlWrite> ow = writes_for(sv, caps);
    CHECK_EQ(static_cast<int>(ow.size()), 4); /* auto off, the temperature, zoom, power line (never the exposure) */
    CHECK_EQ(ow[0].cid, kCidAutoWhiteBalance);
    CHECK_EQ(ow[1].value, 3300);
    /* writes_for skips what the camera lacks and an offered-only power value */
    CHECK(writes_for(sv, read_caps("none")).empty());
    SavedControls bad;
    bad.power = kPowerAuto;
    CHECK(writes_for(bad, caps).empty());
    SavedControls autoon;
    autoon.wb_k = 3000; /* a temperature while Auto is on is never written (the camera ignores it) */
    CHECK(writes_for(autoon, caps).empty());
    /* the scenes' shorthand */
    SavedControls ps;
    CHECK(parse_saved_controls("wb_auto=0,wb_k=3200,zoom=150,power=2,exposure=1", ps));
    CHECK(ps.wb_auto && !*ps.wb_auto && *ps.wb_k == 3200 && *ps.zoom == 150 && *ps.power == 2 && *ps.exposure == 1);
    CHECK(!parse_saved_controls("nonsense", ps));
}

std::string slurp(const std::string &p)
{
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void store()
{
    /* the keys: vendor:product plus serial, else the by-id name, else the stable id; the primary one first */
    CamIdentity ser;
    ser.vid = "a108";
    ser.pid = "2240";
    ser.serial = "S1";
    ser.devpath = "1-1.2";
    CamIdentity nos = ser;
    nos.serial.clear();
    const std::vector<std::string> k1 = camera_control_keys(ser, "usb-UGREEN_FineCam_S1-video-index0");
    CHECK_EQ(k1.front(), std::string("a108:2240:S1"));
    CHECK_EQ(k1.size(), std::size_t(2));
    CHECK_EQ(k1[1], std::string("by-id:usb-UGREEN_FineCam_S1"));
    const std::vector<std::string> k2 = camera_control_keys(nos, "usb-Logitech_C270-video-index0");
    CHECK_EQ(k2.front(), std::string("by-id:usb-Logitech_C270"));
    CHECK_EQ(k2.back(), std::string("a108:2240@1-1.2"));
    CHECK_EQ(camera_control_keys(nos, "video3").front(), std::string("a108:2240@1-1.2")); /* no by-id link */
    CHECK_EQ(by_id_key("video3"), std::string());
    CHECK_EQ(by_id_key("usb-X-video-index0"), std::string("by-id:usb-X"));
    /* the chooser's entries give the same keys */
    CHECK((camera_control_keys_of("a108:2240:S1", "/dev/v4l/by-id/usb-UGREEN_FineCam_S1-video-index0") == k1));
    CHECK((camera_control_keys_of("a108:2240@1-1.2", "/dev/v4l/by-id/usb-Logitech_C270-video-index0") == k2));

    const std::string dir = make_temp_dir("camstore");
    const std::string path = dir + "/sub/cameras.json";
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        CHECK(!st.existed());
        SavedControls g;
        CHECK(!st.get(k1, g));
        CHECK_EQ(st.set(k1, "FineCam", SavedControls()), 1); /* nothing to save: nothing written */
        CHECK_EQ(st.writes(), 0);
        SavedControls s;
        s.wb_auto = false;
        s.wb_k = 4200;
        s.zoom = 150;
        s.power = 2;
        s.exposure = -1;
        CHECK_EQ(st.set(k1, "FineCam", s), 0); /* written at once (the folder is made) */
        CHECK_EQ(st.set(k1, "FineCam", s), 1); /* unchanged: not written again */
        CHECK_EQ(st.writes(), 1);
        const std::string text = slurp(path);
        CHECK(text.find("\"version\": 1") != std::string::npos);
        CHECK(text.find("\"a108:2240:S1\"") != std::string::npos);
        CHECK(text.find("\"wb_k\": 4200") != std::string::npos);
        CHECK(st.get(k1, g) && g == s);
    }
    {
        CameraControlsStore st(posix_file_ops()); /* a new run reads it */
        st.load(path);
        SavedControls g;
        CHECK(st.existed() && st.get(k1, g));
        CHECK_EQ(*g.wb_k, 4200);
        CHECK_EQ(*g.exposure, -1);
        CHECK_EQ(st.migrations(), 0);
        /* by-id fallback: a camera keyed by its serial is found by its by-id key too (and the reverse) */
        CHECK(st.get({"by-id:usb-UGREEN_FineCam_S1"}, g) == false); /* only the entry's own key matches */
        CHECK(st.get({"a108:2240:S1"}, g));
        CHECK(!st.get({"a108:2240:OTHER", "x"}, g));
        /* an emptied entry is removed */
        CHECK_EQ(st.set(k1, "FineCam", SavedControls()), 0);
        CHECK(!st.get(k1, g));
        CHECK(slurp(path).find("a108:2240:S1") == std::string::npos);
    }
    /* migration: an entry under the by-id key of a camera that now has a serial moves to the primary key; unknown keys are kept */
    write_file(path,
               "{\"version\": 1, \"future\": 7, \"cameras\": {\"by-id:usb-UGREEN_FineCam_S1\": {\"zoom\": 200, \"mystery\": true}}}");
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        SavedControls g;
        CHECK(st.get(k1, g)); /* found through the by-id alias */
        CHECK_EQ(*g.zoom, 200);
        g.zoom = 210;
        CHECK_EQ(st.set(k1, "FineCam", g), 0);
        CHECK_EQ(st.migrations(), 1);
        const std::string t = slurp(path);
        CHECK(t.find("\"a108:2240:S1\"") != std::string::npos);
        CHECK(t.find("by-id:usb-UGREEN_FineCam_S1") == std::string::npos);
        CHECK(t.find("\"mystery\": true") != std::string::npos);
        CHECK(t.find("\"future\": 7") != std::string::npos);
        CHECK(t.find("\"zoom\": 210") != std::string::npos);
    }
    /* a file without "version" is read as version 1; a damaged file is no entries; bad values are dropped; the next save replaces it */
    write_file(path, "{\"cameras\": {\"k\": {\"zoom\": 5000, \"power\": 2, \"wb_k\": \"x\"}}}");
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        CHECK_EQ(st.migrations(), 1);
        SavedControls g;
        CHECK(st.get({"k"}, g));
        CHECK(!g.zoom && !g.wb_k && *g.power == 2);
    }
    write_file(path, "{not json");
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        SavedControls g, s;
        CHECK(!st.existed() && !st.get(k1, g));
        s.power = 1;
        CHECK_EQ(st.set(k1, "x", s), 0);
        CHECK(st.get(k1, g));
        CHECK(slurp(path).find("\"power\": 1") != std::string::npos);
    }
    /* read-only: kept in memory, never written */
    rm_tree(dir);
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        st.set_read_only(true);
        SavedControls s, g;
        s.zoom = 130;
        CHECK_EQ(st.set(k1, "x", s), 0);
        CHECK(st.get(k1, g));
        CHECK_EQ(st.writes(), 0);
        CHECK(slurp(path).empty());
    }
    CHECK_EQ(cameras_path("/a/b/settings.json"), std::string("/a/b/cameras.json"));
    rm_tree(dir);
}

struct Rig {
    explicit Rig(const std::string &ctls) : cam(opts(ctls)), finder(make_fake_finder(cam)) {}
    static FakeOptions opts(const std::string &ctls)
    {
        FakeOptions o;
        o.frames = 2;
        parse_fake_ctls(ctls, o);
        return o;
    }
    CaptureConfig config()
    {
        CaptureConfig c;
        c.api = &cam;
        c.finder = finder.get();
        c.poll_ms = 50;
        c.retry_ms = 100;
        c.lost_retry_ms = 50;
        c.lost_hold_ms = 400;
        c.back_window_ms = 2000;
        return c;
    }
    FakeCamera cam;
    std::unique_ptr<CameraFinder> finder;
};

void at_open()
{
    /* the saved values are written at every open, and a camera that forgot them (re-enumerated) gets them again */
    Rig r("wb,zoom,power");
    SavedControls sv;
    sv.wb_auto = false;
    sv.wb_k = 3000;
    sv.zoom = 220;
    sv.power = kPower60;
    int calls = 0;
    CaptureConfig c = r.config();
    c.saved_controls = [&](const CameraRef &ref, SavedControls &out) {
        ++calls;
        CHECK(!ref.path.empty());
        out = sv;
        return true;
    };
    LatestMailbox<Frame> box;
    Capture cap(c, box);
    cap.start();
    CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
    CHECK_EQ(r.cam.wb_auto(), 0);
    CHECK_EQ(r.cam.wb_temp(), 3000);
    CHECK_EQ(r.cam.zoom_value(), 220);
    CHECK_EQ(r.cam.power_value(), kPower60);
    CHECK(cap.status().basic.has_wb());
    CHECK_EQ(cap.status().basic.wb_temp.value, 3000);
    CHECK(!cap.status().basic.wb_temp.inactive);
    CHECK_EQ(calls, 1);
    const std::uint64_t gen0 = cap.status().basic_gen;
    CHECK(gen0 >= 1);
    /* a step from the page: written by the capture thread, the camera's flags are read again */
    cap.set_controls({{kCidWhiteBalanceTemperature, 3500}, {kCidZoomAbsolute, 300}});
    CHECK(wait_for(3000, [&] { return r.cam.wb_temp() == 3500 && r.cam.zoom_value() == 300; }));
    CHECK(wait_for(3000, [&] { return cap.status().basic_gen > gen0; }));
    CHECK_EQ(cap.status().basic.zoom.value, 300);
    CHECK_EQ(cap.status().ctl_failed, std::uint64_t(0));
    /* a refused write is counted (the temperature is inactive again once Auto is on) */
    cap.set_controls({{kCidAutoWhiteBalance, 1}, {kCidWhiteBalanceTemperature, 4000}});
    CHECK(wait_for(3000, [&] { return cap.status().ctl_failed >= 1; }));
    CHECK(cap.status().basic.wb_temp.inactive);
    /* unplugged and plugged in again: the camera forgot, the open writes them again */
    r.cam.unplug();
    CHECK(wait_for(3000, [&] { return cap.status().state != CamState::Streaming; }));
    r.cam.replug();
    CHECK_EQ(r.cam.wb_auto(), 1);
    CHECK_EQ(r.cam.zoom_value(), 100);
    CHECK(wait_for(6000, [&] { return cap.status().state == CamState::Streaming && calls >= 2; }));
    CHECK(wait_for(2000, [&] { return r.cam.zoom_value() == 220 && r.cam.wb_temp() == 3000 && r.cam.power_value() == kPower60; }));
    CHECK_EQ(r.cam.wb_auto(), 0);
    cap.stop();
    /* a camera without the controls: nothing is written whatever is saved */
    Rig none("none");
    CaptureConfig cn = none.config();
    cn.saved_controls = [&](const CameraRef &, SavedControls &out) {
        out = sv;
        return true;
    };
    LatestMailbox<Frame> box2;
    Capture cap2(cn, box2);
    cap2.start();
    CHECK(wait_for(4000, [&] { return cap2.status().state == CamState::Streaming; }));
    CHECK(none.cam.ctl_history().empty());
    CHECK(!cap2.status().basic.any());
    cap2.stop();
}

/* Board test seveninch 2026-12-04: a C270 reports 0..10000 K; the page offers the plan's 2300..6500 K within the camera's range */
void wb_range()
{
    struct Case {
        int cmin, cmax, lo, hi;
        const char *text;
    };
    const Case cases[] = {{0, 10000, 2300, 6500, "2300 to 6500 K"},
                          {2800, 6500, 2800, 6500, "2800 to 6500 K"},
                          {2300, 6500, 2300, 6500, "2300 to 6500 K"},
                          {3000, 5000, 3000, 5000, "3000 to 5000 K"},
                          {7000, 9000, 7000, 9000, "7000 to 9000 K"}}; /* no meeting: the camera's own */
    for (const Case &k : cases) {
        FakeOptions o;
        o.realtime = false;
        o.frames = 2;
        o.wb_min = k.cmin;
        o.wb_max = k.cmax;
        CHECK(parse_fake_ctls("wb", o));
        FakeCamera cam(o);
        const int fd = cam.open(FakeCamera::kPath);
        BasicControls caps = query_basic_controls(cam, fd);
        CHECK(caps.has_wb() && caps.wb_temp.min == k.cmin && caps.wb_temp.max == k.cmax);
        ControlsModel m;
        m.configure(caps, false, nullptr);
        CHECK_EQ(m.range(CtlId::WhiteBalance).lo, k.lo);
        CHECK_EQ(m.range(CtlId::WhiteBalance).hi, k.hi);
        CHECK_EQ(m.range_text(CtlId::WhiteBalance), std::string(k.text));
        const std::vector<CtlWrite> off = m.set_auto(false);
        CHECK(!off.empty());
        for (const CtlWrite &w : off) CHECK(write_control(cam, fd, w.cid, w.value));
        /* up and down by 500 K: never outside, both ends reached, a refused end writes nothing */
        for (int i = 0; i < 40; ++i) {
            for (const CtlWrite &w : m.step(CtlId::WhiteBalance, 500)) CHECK(write_control(cam, fd, w.cid, w.value));
            CHECK(m.value(CtlId::WhiteBalance) <= k.hi && m.value(CtlId::WhiteBalance) >= k.lo);
        }
        CHECK(m.at_max(CtlId::WhiteBalance));
        CHECK_EQ(m.value(CtlId::WhiteBalance), k.hi);
        CHECK(m.step(CtlId::WhiteBalance, 100).empty());
        for (int i = 0; i < 40; ++i) {
            for (const CtlWrite &w : m.step(CtlId::WhiteBalance, -500)) CHECK(write_control(cam, fd, w.cid, w.value));
            CHECK(m.value(CtlId::WhiteBalance) <= k.hi && m.value(CtlId::WhiteBalance) >= k.lo);
        }
        CHECK(m.at_min(CtlId::WhiteBalance));
        CHECK_EQ(m.value(CtlId::WhiteBalance), k.lo);
        CHECK_EQ(cam.wb_temp(), k.lo);
        /* a saved value outside is brought inside */
        SavedControls sv;
        sv.wb_auto = false;
        sv.wb_k = 9500;
        for (const CtlWrite &w : writes_for(sv, caps)) CHECK(w.cid != kCidWhiteBalanceTemperature || (w.value >= k.lo && w.value <= k.hi));
        cam.close(fd);
    }
    /* a value outside the range on open: shown clamped (nothing is written by opening) */
    FakeOptions o;
    o.realtime = false;
    o.frames = 2;
    o.wb_min = 0;
    o.wb_max = 10000;
    CHECK(parse_fake_ctls("wb", o));
    FakeCamera cam(o);
    const int fd = cam.open(FakeCamera::kPath);
    CHECK(write_control(cam, fd, kCidAutoWhiteBalance, 0));
    CHECK(write_control(cam, fd, kCidWhiteBalanceTemperature, 9000));
    ControlsModel m;
    m.configure(query_basic_controls(cam, fd), false, nullptr);
    CHECK_EQ(m.value(CtlId::WhiteBalance), 6500);
    CHECK_EQ(m.value_text(CtlId::WhiteBalance), std::string("6500 K"));
    CHECK(write_control(cam, fd, kCidWhiteBalanceTemperature, 300));
    m.configure(query_basic_controls(cam, fd), false, nullptr);
    CHECK_EQ(m.value(CtlId::WhiteBalance), 2300);
    CHECK_EQ(static_cast<int>(cam.ctl_history().size()), 3);
    cam.close(fd);
}

/* Board test: VHS gives white balance, power line (and zoom) back as the camera held them when the camera closes */
void given_back()
{
    {
        /* found: automatic, 50 Hz. VHS writes manual 3000 K, 60 Hz, zoom 220; at the stop they are as found */
        Rig r("wb,zoom,power");
        SavedControls sv;
        sv.wb_auto = false;
        sv.wb_k = 3000;
        sv.zoom = 220;
        sv.power = kPower60;
        CaptureConfig c = r.config();
        c.saved_controls = [&](const CameraRef &, SavedControls &out) {
            out = sv;
            return true;
        };
        LatestMailbox<Frame> box;
        Capture cap(c, box);
        cap.start();
        CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
        CHECK_EQ(r.cam.wb_auto(), 0);
        CHECK_EQ(r.cam.power_value(), kPower60);
        cap.set_controls({{kCidWhiteBalanceTemperature, 3500}});
        CHECK(wait_for(3000, [&] { return r.cam.wb_temp() == 3500; }));
        cap.stop();
        CHECK_EQ(r.cam.wb_auto(), 1);
        CHECK_EQ(r.cam.power_value(), kPower50);
        CHECK_EQ(r.cam.zoom_value(), 100);
    }
    {
        /* found: manual 3300 K, 60 Hz. VHS sets automatic and 50 Hz (and the user changes things); the stop restores */
        Rig r("wb,zoom,power");
        const int fd = r.cam.open(FakeCamera::kPath);
        CHECK(write_control(r.cam, fd, kCidAutoWhiteBalance, 0));
        CHECK(write_control(r.cam, fd, kCidWhiteBalanceTemperature, 3300));
        CHECK(write_control(r.cam, fd, kCidPowerLineFrequency, kPower60));
        r.cam.close(fd);
        LatestMailbox<Frame> box;
        Capture cap(r.config(), box);
        cap.start();
        CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
        cap.set_controls({{kCidPowerLineFrequency, kPower50}, {kCidWhiteBalanceTemperature, 5000}, {kCidAutoWhiteBalance, 1}});
        CHECK(wait_for(3000, [&] { return r.cam.wb_auto() == 1 && r.cam.power_value() == kPower50; }));
        cap.stop();
        CHECK_EQ(r.cam.wb_auto(), 0);
        CHECK_EQ(r.cam.wb_temp(), 3300);
        CHECK_EQ(r.cam.power_value(), kPower60);
        /* started again: what it holds now is found again */
        cap.start();
        CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
        CHECK(wait_for(3000, [&] { /* the state may still be the old Streaming while the thread opens: ask until it is written */
            cap.set_controls({{kCidAutoWhiteBalance, 1}});
            return r.cam.wb_auto() == 1;
        }));
        cap.stop();
        CHECK_EQ(r.cam.wb_auto(), 0);
        CHECK_EQ(r.cam.wb_temp(), 3300);
    }
    {
        /* untouched while it runs (the camera kept open, the page hidden): nothing is written at the stop either */
        Rig r("wb,zoom,power");
        LatestMailbox<Frame> box;
        Capture cap(r.config(), box);
        cap.start();
        CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
        CHECK(r.cam.ctl_history().empty());
        cap.stop();
        CHECK(r.cam.ctl_history().empty());
    }
    {
        /* a camera without the controls: nothing */
        Rig r("none");
        LatestMailbox<Frame> box;
        Capture cap(r.config(), box);
        cap.start();
        CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
        cap.stop();
        CHECK(r.cam.ctl_history().empty());
    }
}

ControllerConfig ccfg(const std::string &folder, const std::string &settings, const std::string &ctls, bool persist)
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    parse_fake_ctls(ctls, c.fake_opt);
    c.persist = persist;
    c.settings_path = settings;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    c.folder = folder;
    c.soc_override = "bcm2837";
    c.clock_synced = 0;
    c.utc = true;
    c.fake_mic = "tone";
    return c;
}

bool streaming(Controller &ctl)
{
    return wait_for(5000, [&] { return ctl.step(mono_ms()).state == CamState::Streaming; });
}

void controller_flow()
{
    const std::string dir = make_temp_dir("p2c");
    const std::string settings = dir + "/settings.json";
    const std::string cams = dir + "/cameras.json";
    {
        Controller ctl(ccfg(dir + "/f", settings, "exposure,wb,zoom,power", true));
        ctl.start();
        CHECK(streaming(ctl));
        CHECK(ctl.controls_available());
        CHECK(!ctl.controls_changed());
        CHECK_EQ(static_cast<int>(ctl.control_rows().size()), 4);
        CHECK_EQ(ctl.control_rows()[1].label, std::string("White balance"));
        CHECK_EQ(ctl.control_rows()[1].value, std::string("Auto"));
        ctl.controls_set_auto(false);
        ctl.controls_step(CtlId::WhiteBalance, -500);
        ctl.controls_step(CtlId::Zoom, 50);
        ctl.controls_set_power(kPower60);
        FakeCamera *fc = ctl.fake();
        CHECK(fc && wait_for(3000, [&] { return fc->wb_temp() == 4100 && fc->zoom_value() == 150 && fc->power_value() == kPower60; }));
        CHECK(ctl.controls_changed());
        CHECK_EQ(ctl.control_rows()[1].value, std::string("4100 K"));
        /* saved at once, per camera */
        const std::string t = slurp(cams);
        CHECK(t.find("\"wb_auto\": false") != std::string::npos);
        CHECK(t.find("\"wb_k\": 4100") != std::string::npos);
        CHECK(t.find("\"zoom\": 150") != std::string::npos);
        CHECK(t.find("\"power\": 2") != std::string::npos);
        /* Default of one control */
        ctl.controls_reset(CtlId::Zoom);
        CHECK(wait_for(3000, [&] { return fc->zoom_value() == 100; }));
        CHECK(slurp(cams).find("\"zoom\"") == std::string::npos);
        ctl.stop();
    }
    {
        /* the next run: the camera is new (its own defaults), the saved values are written when it opens */
        Controller ctl(ccfg(dir + "/f", settings, "exposure,wb,zoom,power", true));
        ctl.start();
        CHECK(streaming(ctl));
        FakeCamera *fc = ctl.fake();
        CHECK(wait_for(3000, [&] { return fc->wb_temp() == 4100 && fc->wb_auto() == 0 && fc->power_value() == kPower60; }));
        CHECK(ctl.controls_changed());
        CHECK_EQ(ctl.control_rows()[1].value, std::string("4100 K"));
        /* Reset on the list: everything to the camera's defaults, a notice, nothing left saved */
        ctl.controls_reset_all();
        CHECK(wait_for(3000, [&] { return fc->wb_auto() == 1 && fc->power_value() == kPower50; }));
        CHECK(!ctl.controls_changed());
        Snapshot s;
        CHECK(wait_for(2000, [&] {
            s = ctl.step(mono_ms());
            return !s.notice.text.empty();
        }));
        CHECK_EQ(s.notice.text, std::string("Camera controls: Default."));
        CHECK(slurp(cams).find("a108") == std::string::npos);
        ctl.stop();
    }
    {
        /* the facts of the camera stay known when it is released (the Settings row: Camera controls, Default or Changed) */
        Controller ctl(ccfg(dir + "/f", settings, "wb", true));
        ctl.start();
        CHECK(streaming(ctl));
        ctl.stop();
        CHECK(ctl.controls_available());
        CHECK_EQ(static_cast<int>(ctl.control_rows().size()), 1);
    }
    {
        Controller ctl(ccfg(dir + "/f", settings, "none", true));
        ctl.start();
        CHECK(streaming(ctl));
        ctl.stop();
        CHECK(!ctl.controls_available()); /* none of the four: no row */
    }
    {
        /* two cameras, none streaming: the page's row follows the camera Settings shows, read by opening the node */
        ControllerConfig c = ccfg(dir + "/f", settings, "none", false);
        FakeOptions second;
        second.frames = 2;
        parse_fake_profile("usbfhd", second);
        parse_fake_ctls("wb,zoom", second);
        second.path = std::string(FakeCamera::kPath) + "1";
        second.index = 1;
        c.fake_more.push_back(second);
        Controller ctl(c);
        ctl.refresh_cameras();
        CHECK_EQ(static_cast<int>(ctl.cameras().size()), 2);
        ctl.controls_probe();
        std::string key1, key2;
        for (const CameraEntry &e : ctl.cameras()) (e.key.find("FAKE") != std::string::npos ? key1 : key2) = e.key;
        CHECK(!key1.empty() && !key2.empty());
        CHECK(ctl.select_camera(key2));
        CHECK(ctl.controls_available());
        CHECK_EQ(static_cast<int>(ctl.control_rows().size()), 2); /* white balance and zoom */
        CHECK(ctl.select_camera(key1));
        CHECK(!ctl.controls_available());
    }
    rm_tree(dir);
}

/* Board test 2026-12-04: opening with the camera left manual at 9000 K (outside the plan's range) and a saved exposure wrote a stray
 * "wb_auto": false (no wb_k) to cameras.json. Opening writes nothing: neither the exposure restore nor the model's saved() may. */
void open_writes_nothing()
{
    FakeOptions o;
    o.realtime = false;
    o.frames = 2;
    o.wb_min = 0;
    o.wb_max = 10000;
    o.wb_auto0 = 0;
    o.wb_temp0 = 9000;
    CHECK(parse_fake_ctls("exposure,wb", o));
    {
        FakeCamera cam(o);
        const int fd = cam.open(FakeCamera::kPath);
        CHECK_EQ(cam.wb_auto(), 0);
        CHECK_EQ(cam.wb_temp(), 9000);
        ControlsModel m;
        m.configure(query_basic_controls(cam, fd), true, nullptr);
        CHECK_EQ(m.value(CtlId::WhiteBalance), 6500); /* shown clamped */
        CHECK(m.saved().empty()); /* a camera found manual saves nothing by itself */
        m.exposure_changed(-1);
        const SavedControls sv = m.saved();
        CHECK(sv.exposure && *sv.exposure == -1);
        CHECK(!sv.wb_auto && !sv.wb_k);
        /* the user's own change of the temperature on a manual camera is saved with the switch (else it would never be written back) */
        const std::vector<CtlWrite> w = m.step(CtlId::WhiteBalance, -500);
        CHECK(!w.empty());
        CHECK(m.saved().wb_auto && !*m.saved().wb_auto);
        CHECK(m.saved().wb_k && *m.saved().wb_k == 6000);
        cam.close(fd);
    }
    const std::string dir = make_temp_dir("p2c-open");
    const std::string settings = dir + "/settings.json";
    const std::string cams = dir + "/cameras.json";
    {
        /* a first run saves an exposure of -1 stop for the camera (the plain fake: automatic white balance) */
        Controller ctl(ccfg(dir + "/f", settings, "exposure,wb", true));
        ctl.start();
        CHECK(streaming(ctl));
        ctl.exposure_step(-1);
        CHECK_EQ(ctl.exposure_stop(), -1);
        ctl.stop();
    }
    const std::string before = slurp(cams);
    CHECK(before.find("\"exposure\": -1") != std::string::npos);
    CHECK(before.find("wb_auto") == std::string::npos);
    {
        ControllerConfig c = ccfg(dir + "/f", settings, "exposure,wb", true);
        c.fake_opt.wb_min = 0;
        c.fake_opt.wb_max = 10000;
        c.fake_opt.wb_auto0 = 0;
        c.fake_opt.wb_temp0 = 9000;
        Controller ctl(c);
        ctl.start();
        CHECK(streaming(ctl));
        /* the saved stop comes back once the picture has a luma; the file stays as it was */
        CHECK(wait_for(8000, [&] {
            ctl.step(mono_ms());
            return ctl.exposure_stop() == -1;
        }));
        CHECK(ctl.control_model() != nullptr);
        if (ctl.control_model()) CHECK_EQ(ctl.control_model()->value(CtlId::WhiteBalance), 6500);
        for (int i = 0; i < 5; ++i) {
            ctl.step(mono_ms());
            std::this_thread::sleep_for(std::chrono::milliseconds(60));
        }
        CHECK_EQ(slurp(cams), before);
        CHECK(slurp(cams).find("wb_auto") == std::string::npos);
        ctl.stop();
        CHECK_EQ(slurp(cams), before); /* nor does leaving */
    }
    rm_tree(dir);
}

void edit_geometry()
{
    struct Size {
        int w, h, target;
    } sizes[] = {{480, 320, 44}, {640, 480, 71}, {800, 480, 68}, {480, 480, 60}, {720, 720, 67}, {480, 800, 60}, {480, 640, 60}, {320, 480, 44}};
    for (const Size &z : sizes) {
        for (int has_auto = 0; has_auto < 2; ++has_auto) {
            for (int nb : {2, 4}) {
                EditIn in;
                in.panel = Rect{8, 46, z.w - 16, z.h - 54};
                in.target = z.target;
                in.row = z.target;
                in.u = z.target / 44.0;
                in.has_auto = has_auto != 0;
                in.buttons = nb;
                in.txt = make_list_text(std::max(18, z.target * 43 / 100), std::max(16, z.target * 39 / 100), 12, 10);
                const EditLayout l = edit_layout(in);
                /* the list's sizes: the name and the Auto label at text_px, the range and the small text at CAPTION (14 px at least) */
                CHECK(l.range_px == in.txt.small_px && l.small_px == in.txt.small_px && l.small_px >= 14 && l.hint_px >= 14);
                CHECK_EQ(l.auto_px, in.txt.text_px);
                CHECK(l.name_px <= in.txt.text_px && l.name_px >= in.txt.label_floor());
                auto inside = [&](const Rect &r) {
                    return r.w > 0 && r.h > 0 && r.x >= in.panel.x && r.y >= in.panel.y && r.right() <= in.panel.right() && r.bottom() <= in.panel.bottom();
                };
                auto apart = [](const Rect &a, const Rect &b) { return a.right() <= b.x || b.right() <= a.x || a.bottom() <= b.y || b.bottom() <= a.y; };
                CHECK(inside(l.name) && inside(l.value) && inside(l.def));
                if (has_auto) CHECK(inside(l.auto_row) && l.auto_row.h >= z.target);
                for (int i = 0; i < nb; ++i) {
                    CHECK(inside(l.btn[i]));
                    CHECK(l.btn[i].h >= z.target && l.btn[i].w >= z.target);
                    for (int j = i + 1; j < nb; ++j) CHECK(apart(l.btn[i], l.btn[j]));
                    CHECK(apart(l.btn[i], l.def));
                    CHECK(apart(l.btn[i], l.value));
                }
                CHECK(l.def.h >= z.target);
                CHECK(apart(l.value, l.def));
                if (has_auto) CHECK(apart(l.auto_row, l.value) && apart(l.auto_row, l.name));
                if (l.show_bar) CHECK(inside(l.bar) && apart(l.bar, l.def));
                if (l.show_pic) {
                    CHECK(inside(l.pic) && inside(l.caption));
                    CHECK(apart(l.pic, l.def) && apart(l.pic, l.name));
                    for (int i = 0; i < nb; ++i) CHECK(apart(l.pic, l.btn[i]));
                    CHECK(apart(l.pic, l.caption));
                    if (has_auto) CHECK(apart(l.pic, l.auto_row));
                    if (l.show_hints) CHECK(inside(l.hints) && apart(l.hints, l.caption));
                }
            }
        }
    }
    /* the canvas: the picture beside the stack at 640x480 and 800x480, none at 480x320 (board 3b) */
    EditIn a;
    a.panel = Rect{12, 62, 616, 406};
    a.target = 71;
    a.row = 71;
    a.u = 71 / 44.0;
    a.has_auto = true;
    a.txt = make_list_text(34, 30, 24, 14);
    CHECK(edit_layout(a).show_pic && edit_layout(a).two_col);
    EditIn b;
    b.panel = Rect{8, 46, 464, 266};
    b.target = 44;
    b.row = 42;
    b.u = 1;
    b.has_auto = true;
    b.txt = make_list_text(18, 16, 12, 10);
    CHECK(!edit_layout(b).show_pic);
}

} // namespace

void test_p2c()
{
    query();
    write_and_read();
    model();
    store();
    at_open();
    wb_range();
    given_back();
    controller_flow();
    open_writes_nothing();
    edit_geometry();
}
