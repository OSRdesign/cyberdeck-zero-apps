/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests: the controller (core/app/controller.hpp) on the fake camera: the board's selection at open (an Instant
 * board streams the Photo size; Light elsewhere), the notices of section 5 ("Camera unplugged." once per loss; busy and
 * no access standing while they last; the power notice once a minute while the camera is open), the replug hint on a
 * dwc_otg bus when the camera is not back, the fake script, the camera remembered by identity in the settings file,
 * the Photo / Video mode, and stop / start releasing and reopening the camera.
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "live/clock.hpp"
#include "scenes/fileops.hpp"
#include "settings/settings.hpp"

#include <fstream>
#include <iterator>

using namespace vhs;

namespace {

ControllerConfig fake_config()
{
    ControllerConfig c;
    c.fake = true;
    c.fake_opt.frames = 2;
    c.persist = false;
    c.log_every = 1000;
    c.ui_tid = current_tid();
    return c;
}

/* steps the controller (as the page's timer) until pred(snapshot) or ms pass */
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

void selection_and_toggle()
{
    ControllerConfig c = fake_config();
    c.soc_override = "bcm2837";
    Controller ctl(c);
    CHECK(ctl.soc() == SocClass::Bcm2837);
    ctl.start();
    Snapshot s;
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
    CHECK_EQ(mode_arg(s.mode), std::string("MJPG:1920x1080:30")); /* Instant: the Photo size */
    CHECK_EQ(s.camera, std::string("UGREEN FineCam 1080P CM969"));
    CHECK(!s.yuyv);
    CHECK(s.notice.text.empty());
    CHECK(ctl.selection().ok);
    CHECK(ctl.capture_mode() == CaptureMode::Photo);
    ctl.toggle_capture_mode();
    CHECK(ctl.step(mono_ms()).capture_mode == CaptureMode::Video);
    /* the owner's decision: Video mode streams the Video size (1280x720), switched in place */
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return mode_arg(x.mode) == "MJPG:1280x720:30"; }, &s));
    CHECK_EQ(ctl.fake()->open_count(), 1);
    ctl.toggle_capture_mode(); /* 0.6.0: Tab cycles Photo, Video, Time-lapse */
    CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
    ctl.toggle_capture_mode();
    CHECK(ctl.capture_mode() == CaptureMode::Photo);
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return mode_arg(x.mode) == "MJPG:1920x1080:30"; }, &s));
    /* stop releases the camera, start opens it again */
    ctl.stop();
    CHECK(!ctl.running());
    CHECK(!ctl.fake()->is_open());
    ctl.start();
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.gen >= 2; }));
    ctl.stop();

    ControllerConfig l = fake_config();
    l.soc_override = "other";
    Controller light(l);
    light.start();
    CHECK(step_until(light, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
    CHECK_EQ(mode_arg(s.mode), std::string("MJPG:1280x720:30")); /* Light: the preview at 720p */
    light.stop();
}

void notices_and_script()
{
    ControllerConfig c = fake_config();
    c.fake_opt.hc_driver = "dwc_otg";
    c.fake_script = "unplug@600,replug@99999";
    Controller ctl(c);
    ctl.start();
    Snapshot s;
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }));
    /* the script unplugs it: "Camera unplugged." once, the Lost state, then NotBack with the dwc_otg hint */
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Lost; }, &s));
    CHECK_EQ(s.notice.text, std::string(kNoticeUnplugged));
    CHECK(!s.replug_hint);
    CHECK(step_until(ctl, 8000, [](const Snapshot &x) { return x.state == CamState::NotBack; }, &s));
    CHECK(s.replug_hint);
    ctl.fake()->replug();
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
    CHECK(!s.replug_hint);
    ctl.stop();
}

void standing_and_power()
{
    ControllerConfig c = fake_config();
    c.fake_script = "busy@0,free@1500";
    Controller ctl(c);
    ctl.start();
    Snapshot s;
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Busy; }, &s));
    CHECK_EQ(s.notice.text, std::string(kNoticeBusy));
    CHECK(step_until(ctl, 4000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
    CHECK(s.notice.text.empty()); /* gone with its cause */
    ctl.stop();

    ControllerConfig n = fake_config();
    n.fake_script = "noaccess@0";
    Controller na(n);
    na.start();
    CHECK(step_until(na, 3000, [](const Snapshot &x) { return x.notice.text == kNoticeNoAccess; }, &s));
    CHECK(s.state == CamState::NoAccess);
    na.stop();

    ControllerConfig p = fake_config();
    p.force_undervolt = true; /* as the firmware's bit 0 would say */
    Controller pw(p);
    pw.start();
    CHECK(step_until(pw, 4000, [](const Snapshot &x) { return x.notice.text == kNoticePower; }, &s));
    pw.stop();
}

void remembers_camera()
{
    const std::string dir = make_temp_dir("ctl");
    ControllerConfig c = fake_config();
    c.persist = true;
    c.settings_path = dir + "/settings.json";
    {
        Controller ctl(c);
        ctl.start();
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }));
        ctl.step(mono_ms());
        ctl.stop();
        CHECK_EQ(ctl.settings().camera_id, std::string("a108:2240:FAKE0001"));
    }
    std::ifstream f(dir + "/settings.json");
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    CHECK(text.find("a108:2240:FAKE0001") != std::string::npos);
    /* a stored Photo size the camera lists: streamed on an Instant board */
    write_file(dir + "/settings.json", R"({"photo_size":"1280x960","photo_mode":"instant"})");
    c.soc_override = "other";
    Controller ctl2(c);
    ctl2.start();
    Snapshot s;
    CHECK(step_until(ctl2, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
    CHECK_EQ(mode_arg(s.mode), std::string("MJPG:1280x960:30"));
    ctl2.stop();
    rm_tree(dir);
}

void yuyv_camera()
{
    ControllerConfig c = fake_config();
    c.fake_opt.profile = FakeProfile::YuyvOnly;
    Controller ctl(c);
    ctl.start();
    Snapshot s;
    CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
    CHECK(s.yuyv);
    CHECK_EQ(mode_arg(s.mode), std::string("YUYV:640x480:30"));
    CHECK(wait_for(3000, [&] { return ctl.pipeline().pictures().take(); }));
    ctl.stop();
}

std::string read_text(const std::string &path)
{
    std::ifstream f(path);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

/* 0.7.0: the capture mode last used is stored (settings.json "capture_mode") when the user changes it and restored at the next start;
 * Time-lapse only selects the mode; an unknown value is Photo; no camera, or a camera that cannot record in the mode, gives Photo
 * without a toast and without touching the file */
void remembers_mode()
{
    const std::string dir = make_temp_dir("mode");
    const std::string sp = dir + "/settings.json";
    ControllerConfig c = fake_config();
    c.persist = true;
    c.settings_path = sp;
    c.soc_override = "bcm2837";
    c.folder = dir + "/folder";
    write_file(sp, R"({"format":"mjpeg:1280x720"})"); /* a file of 0.6.0: no capture_mode */
    {
        Controller ctl(c); /* Photo */
        CHECK(ctl.capture_mode() == CaptureMode::Photo);
        ctl.start();
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }));
        ctl.toggle_capture_mode();
        CHECK(read_text(sp).find("\"video\"") != std::string::npos);
        ctl.toggle_capture_mode();
        CHECK(read_text(sp).find("\"timelapse\"") != std::string::npos);
        ctl.stop();
    }
    {
        Controller ctl(c); /* restored: Time-lapse, the Time-lapse stream, nothing started, no toast */
        CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming && x.mode.w == 1280; }, &s));
        for (int i = 0; i < 4; ++i) s = ctl.step(mono_ms());
        CHECK(s.capture_mode == CaptureMode::Timelapse);
        CHECK(!s.tl_running && !ctl.timelapse_running());
        CHECK(s.notice.text.empty());
        CHECK_EQ(mode_arg(s.mode), std::string("MJPG:1280x720:30"));
        ctl.toggle_capture_mode(); /* back to Photo: the key goes */
        CHECK(ctl.capture_mode() == CaptureMode::Photo);
        CHECK(read_text(sp).find("capture_mode") == std::string::npos);
        ctl.stop();
    }
    {
        write_file(sp, R"({"format":"mjpeg:1280x720","capture_mode":"video"})");
        Controller ctl(c);
        CHECK(ctl.capture_mode() == CaptureMode::Video);
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return mode_arg(x.mode) == "MJPG:1280x720:30"; }, &s)); /* the Video size */
        CHECK(ctl.capture_mode() == CaptureMode::Video);
        ctl.stop();
    }
    for (const char *bad : {R"({"capture_mode":"panorama"})", R"({"capture_mode":7})", "not json"}) {
        write_file(sp, bad);
        Controller ctl(c);
        CHECK(ctl.capture_mode() == CaptureMode::Photo);
    }
    {
        /* no camera: Photo, quietly; the file keeps Time-lapse for the next start */
        write_file(sp, R"({"format":"mjpeg:1280x720","capture_mode":"timelapse","camera_id":"a108:2240:FAKE0001"})");
        ControllerConfig n = c;
        n.fake_script = "unplug@0";
        Controller ctl(n);
        CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::NoCamera; }, &s));
        s = ctl.step(mono_ms());
        CHECK(s.capture_mode == CaptureMode::Photo);
        CHECK(ctl.capture_mode() == CaptureMode::Photo);
        CHECK(s.notice.text.empty());
        CHECK(read_text(sp).find("\"timelapse\"") != std::string::npos);
        /* the camera comes: Photo stays (the user's next change is stored as usual) */
        ctl.fake()->replug();
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
        CHECK(ctl.capture_mode() == CaptureMode::Photo);
        ctl.stop();
    }
    for (const char *m : {"video", "timelapse"}) {
        /* a camera without MJPEG cannot record or shoot a time-lapse: Photo, quietly, the file unchanged */
        write_file(sp, std::string(R"({"format":"mjpeg:1280x720","capture_mode":")") + m + "\"}");
        ControllerConfig y = c;
        y.fake_opt.profile = FakeProfile::YuyvOnly;
        Controller ctl(y);
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::Streaming; }, &s));
        s = ctl.step(mono_ms());
        CHECK(ctl.capture_mode() == CaptureMode::Photo);
        CHECK(s.notice.text.empty());
        CHECK(read_text(sp).find(m) != std::string::npos);
        ctl.stop();
    }
    {
        /* the user changes the mode before the camera answers: the choice stands and is stored */
        write_file(sp, R"({"format":"mjpeg:1280x720","capture_mode":"timelapse"})");
        ControllerConfig n = c;
        n.fake_script = "unplug@0";
        Controller ctl(n);
        ctl.toggle_capture_mode(); /* Time-lapse -> Photo */
        ctl.toggle_capture_mode(); /* Photo -> Video */
        ctl.start();
        Snapshot s;
        CHECK(step_until(ctl, 3000, [](const Snapshot &x) { return x.state == CamState::NoCamera; }, &s));
        s = ctl.step(mono_ms());
        CHECK(ctl.capture_mode() == CaptureMode::Video);
        CHECK(read_text(sp).find("\"video\"") != std::string::npos);
        ctl.stop();
    }
    {
        /* the scenes' read-only store (VHS_SET): restored from the overrides, never written */
        ControllerConfig o = fake_config();
        o.settings_overrides = "capture_mode=timelapse";
        Controller ctl(o);
        CHECK(ctl.capture_mode() == CaptureMode::Timelapse);
    }
    rm_tree(dir);
}

} // namespace

void test_controller()
{
    selection_and_toggle();
    notices_and_script();
    standing_and_power();
    remembers_camera();
    yuyv_camera();
    remembers_mode();
}
