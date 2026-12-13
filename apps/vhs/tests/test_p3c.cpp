/*
 * SPDX-License-Identifier: MIT
 *
 * VHS tests, P3c (0.6.0): the camera's other controls. Discovery by QUERYCTRL's enumeration and what it leaves out (disabled,
 * read-only, write-only, buttons, strings, no range, a one-entry menu, what VHS handles itself), the plain names and the cameras.json
 * keys, the pairs of an automatic switch and its value (greyed while the switch is on), Gain greyed while an Exposure stop drives it,
 * the step and the clamp, switches and menus, the row order and the cap of 24 rows, what is saved (only the user's changes off the
 * camera default), the writes of every open (switches first), a 0.4.0 file and unknown keys, the capture thread (written at open,
 * again after a re-enumeration, given back at the stop), the Controller (rows, apply and save at once, Reset), and the edit page's
 * geometry with the long range line.
 */
#include "check.hpp"

#include "app/controller.hpp"
#include "camera/basic_controls.hpp"
#include "camera/camera_store.hpp"
#include "camera/capture.hpp"
#include "camera/controls_model.hpp"
#include "camera/exposure.hpp"
#include "camera/fake_camera.hpp"
#include "layout/edit_layout.hpp"
#include "live/clock.hpp"
#include "scenes/fileops.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <thread>

std::string make_temp_dir(const char *tag);
void rm_tree(const std::string &dir);
bool wait_for(int ms, const std::function<bool()> &pred);

using namespace vhs;

namespace {

BasicControls caps_of(const std::string &list)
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

std::vector<std::uint32_t> cids(const BasicControls &b)
{
    std::vector<std::uint32_t> v;
    for (const ExtraCtl &e : b.extra) v.push_back(e.cid);
    return v;
}

bool has(const std::vector<std::uint32_t> &v, std::uint32_t c)
{
    return std::find(v.begin(), v.end(), c) != v.end();
}

std::vector<std::string> labels(const ControlsModel &m)
{
    std::vector<std::string> out;
    for (const ControlsModel::ExtraRow &r : m.extra_rows()) out.push_back(r.label);
    return out;
}

ControlsModel model_of(const std::string &list, const SavedControls *saved = nullptr, bool exposure = false)
{
    ControlsModel m;
    m.configure(caps_of(list), exposure, saved);
    return m;
}

std::string slurp(const std::string &p)
{
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

void discovery()
{
    /* a camera with none of them: nothing more, and the four of 0.4.0 are not listed twice */
    const BasicControls four = caps_of("exposure,wb,zoom,power");
    CHECK(four.extra.empty()); /* exposure_auto / _absolute, the white balance pair, zoom, power line: VHS's own */
    CHECK_EQ(extra_controls_log(four), std::string("controls: more: none"));
    /* a C270 profile's exposure_auto_priority is VHS's own too */
    {
        FakeOptions o;
        o.realtime = false;
        o.frames = 2;
        CHECK(parse_fake_profile("c270", o));
        CHECK(parse_fake_ctls("brightness", o));
        FakeCamera cam(o);
        const int fd = cam.open(FakeCamera::kPath);
        const BasicControls b = query_basic_controls(cam, fd);
        cam.close(fd);
        CHECK((cids(b) == std::vector<std::uint32_t>{kCidBrightness}));
    }
    /* board I's set and the other kinds */
    const BasicControls all = caps_of("wb,zoom,power,extras,mirror,effects,hue,unknown,junk");
    const std::vector<std::uint32_t> ids = cids(all);
    for (std::uint32_t c : {kCidFocusAbsolute, kCidFocusAutoCont, kCidBrightness, kCidContrast, kCidSaturation, kCidSharpness, kCidGainCtl,
                            kCidBacklight, kCidHflip, kCidColorFx, kCidHue, std::uint32_t(0x00981901)})
        CHECK(has(ids, c));
    /* left out: button, read-only, disabled, write-only, string, no range, one-entry menu; and the four */
    for (std::uint32_t c : {std::uint32_t(0x009a0906), std::uint32_t(0x00981902), std::uint32_t(0x00981903), std::uint32_t(0x009a090e),
                            std::uint32_t(0x00981904), std::uint32_t(0x00981905), std::uint32_t(0x00981906), kCidAutoWhiteBalance,
                            kCidWhiteBalanceTemperature, kCidZoomAbsolute, kCidPowerLineFrequency})
        CHECK(!has(ids, c));
    CHECK(std::is_sorted(ids.begin(), ids.end()));
    const ExtraCtl *b = all.find_extra(kCidBrightness);
    CHECK(b && b->kind == ExtraKind::Number && b->q.min == 0 && b->q.max == 255 && b->q.def == 128 && b->q.value == 128);
    const ExtraCtl *f = all.find_extra(kCidFocusAbsolute);
    CHECK(f && f->q.step == 5 && f->q.inactive); /* its automatic focus is on */
    const ExtraCtl *fx = all.find_extra(kCidColorFx);
    CHECK(fx && fx->kind == ExtraKind::Menu && fx->menu.size() == 4 && fx->menu[1].name == "Black & White");
    const ExtraCtl *mi = all.find_extra(kCidHflip);
    CHECK(mi && mi->kind == ExtraKind::Switch && mi->q.value == 0);
    const ExtraCtl *u = all.find_extra(0x00981901);
    CHECK(u && u->name == "LED1 Frequency"); /* the driver's name trimmed */
    const ExtraCtl *h = all.find_extra(kCidHue);
    CHECK(h && h->q.min == -180 && h->q.max == 180);
    CHECK(extra_controls_log(all).find("brightness 0..255") != std::string::npos);
    CHECK(extra_controls_log(all).find("color_effects (menu of 4)") != std::string::npos);
    CHECK(extra_controls_log(all).find("focus_absolute 0..250 inactive") != std::string::npos);
    /* the enumeration answers the same while another program has the camera (a probe open: QUERYCTRL, QUERYMENU, G_CTRL) */
    {
        FakeOptions o;
        o.realtime = false;
        o.frames = 2;
        o.probe_ok = true;
        CHECK(parse_fake_ctls("brightness,effects", o));
        FakeCamera cam(o);
        const int fd = cam.open(FakeCamera::kPath);
        const int fd2 = cam.open(FakeCamera::kPath);
        CHECK(fd2 >= 0);
        if (fd2 >= 0) {
            const BasicControls p = query_basic_controls(cam, fd2);
            CHECK_EQ(static_cast<int>(p.extra.size()), 2);
            CHECK(!write_control(cam, fd2, kCidBrightness, 10)); /* a probe writes nothing */
            cam.close(fd2);
        }
        cam.close(fd);
    }
    /* the fake's tokens */
    FakeOptions o;
    CHECK(parse_fake_ctls("extras", o));
    CHECK(o.focus && o.autofocus && o.brightness && o.contrast && o.saturation && o.sharpness && o.gain_listed && o.backlight);
    CHECK(parse_fake_ctls("none", o));
    CHECK(!o.focus && !o.brightness && !o.gain_listed && o.many == 0);
    CHECK(parse_fake_ctls("many,autogain,unknown,junk,effects,mirror,hue", o));
    CHECK(o.many == 30 && o.autogain && o.gain_listed);
    CHECK(!parse_fake_ctls("brightness,nonsense", o));
}

void naming()
{
    CHECK_EQ(trim_name("  LED1   Frequency "), std::string("LED1 Frequency"));
    CHECK_EQ(trim_name("Brightness"), std::string("Brightness"));
    CHECK_EQ(trim_name("   "), std::string());
    ExtraCtl e;
    e.cid = kCidBrightness;
    e.name = "Brightness, Fancy";
    CHECK_EQ(extra_label(e), std::string("Brightness")); /* the page's word, never the driver's */
    e.cid = kCidFocusAbsolute;
    CHECK_EQ(extra_label(e), std::string("Focus"));
    e.cid = kCidBacklight;
    CHECK_EQ(extra_label(e), std::string("Backlight"));
    e.cid = kCidColorFx;
    CHECK_EQ(extra_label(e), std::string("Colour effect"));
    e.cid = kCidHflip;
    CHECK_EQ(extra_label(e), std::string("Mirror"));
    e.cid = 0x00981901;
    e.name = "LED1 Frequency";
    CHECK_EQ(extra_label(e), std::string("LED1 Frequency"));
    e.name.clear();
    CHECK_EQ(extra_label(e), std::string("Control 00981901"));
    /* the keys of cameras.json: v4l2-ctl's names, else cid_<hex>; and back */
    CHECK_EQ(extra_key(kCidBrightness), std::string("brightness"));
    CHECK_EQ(extra_key(kCidFocusAutoCont), std::string("focus_automatic_continuous"));
    CHECK_EQ(extra_key(0x00981901), std::string("cid_00981901"));
    for (std::uint32_t c : {kCidBrightness, kCidFocusAbsolute, kCidFocusAutoCont, kCidGainCtl, kCidColorFx, std::uint32_t(0x00981901)})
        CHECK_EQ(extra_cid_of_key(extra_key(c)), c);
    CHECK_EQ(extra_cid_of_key("cid_009a0901"), 0u);  /* auto_exposure: the Exposure row's own */
    CHECK_EQ(extra_cid_of_key("cid_0098090C"), 0u);  /* upper case is not the key's form */
    CHECK_EQ(extra_cid_of_key("cid_00990001"), 0u);  /* another class */
    CHECK_EQ(extra_cid_of_key("wb_k"), 0u);
    CHECK_EQ(extra_cid_of_key("cid_0098xyz1"), 0u);
    /* the pairs */
    CHECK_EQ(extra_auto_of(kCidFocusAbsolute), kCidFocusAutoCont);
    CHECK_EQ(extra_auto_of(kCidGainCtl), kCidAutoGain);
    CHECK_EQ(extra_auto_of(kCidHue), kCidHueAuto);
    CHECK_EQ(extra_auto_of(kCidBrightness), kCidAutoBrightness);
    CHECK_EQ(extra_auto_of(kCidContrast), 0u);
    CHECK(extra_is_auto(kCidFocusAutoCont) && !extra_is_auto(kCidFocusAbsolute));
    /* the order: board I's first, an alone switch in its value's place, the unknown ones last */
    CHECK(extra_rank(kCidFocusAbsolute) < extra_rank(kCidBrightness));
    CHECK(extra_rank(kCidFocusAutoCont) == extra_rank(kCidFocusAbsolute));
    CHECK(extra_rank(kCidSharpness) < extra_rank(kCidGainCtl) && extra_rank(kCidGainCtl) < extra_rank(kCidBacklight));
    CHECK(extra_rank(kCidBacklight) < extra_rank(kCidHue));
    CHECK(extra_rank(kCidHflip) < extra_rank(0x00981901));
}

void rows_and_pairs()
{
    ControlsModel m = model_of("extras,mirror,effects,unknown");
    CHECK((labels(m) == std::vector<std::string>{"Focus", "Brightness", "Contrast", "Saturation", "Sharpness", "Gain", "Backlight",
                                                 "Colour effect", "Mirror", "LED1 Frequency"}));
    CHECK(m.any());
    CHECK(!m.changed());
    /* Focus: its Auto is the camera's automatic focus; no Autofocus row of its own */
    CHECK(!m.extra_row(kCidFocusAutoCont));
    CHECK(m.extra_has_auto(kCidFocusAbsolute) && m.extra_auto_on(kCidFocusAbsolute));
    CHECK_EQ(m.extra_value_text(kCidFocusAbsolute), std::string("Auto"));
    CHECK(m.extra_inactive(kCidFocusAbsolute));       /* the page greys the number */
    CHECK(!m.extra_row_dimmed(kCidFocusAbsolute));    /* the row opens its page (the Auto switch is there) */
    CHECK(m.extra_step(kCidFocusAbsolute, 5).empty());
    CHECK_EQ(m.extra_range_text(kCidFocusAbsolute), std::string("0 to 250, camera default 0"));
    /* the switch off: the value the camera had goes back in (the picture does not jump), then it steps */
    std::vector<CtlWrite> w = m.extra_set_auto(kCidFocusAbsolute, false);
    CHECK_EQ(static_cast<int>(w.size()), 2);
    if (w.size() == 2) {
        CHECK_EQ(w[0].cid, kCidFocusAutoCont);
        CHECK_EQ(w[0].value, 0);
        CHECK_EQ(w[1].cid, kCidFocusAbsolute);
        CHECK_EQ(w[1].value, 0);
    }
    CHECK(!m.extra_inactive(kCidFocusAbsolute));
    CHECK(m.extra_set_auto(kCidFocusAbsolute, false).empty()); /* already manual */
    CHECK_EQ(m.extra_step(kCidFocusAbsolute, 5).front().value, 5);
    CHECK_EQ(m.extra_value_text(kCidFocusAbsolute), std::string("5"));
    SavedControls s = m.saved();
    CHECK_EQ(s.extra.size(), std::size_t(2));
    CHECK_EQ(s.extra[kCidFocusAutoCont], 0);
    CHECK_EQ(s.extra[kCidFocusAbsolute], 5);
    /* Auto back on: nothing left to save (the switch is the default, the value is the camera's) */
    w = m.extra_set_auto(kCidFocusAbsolute, true);
    CHECK_EQ(static_cast<int>(w.size()), 1);
    CHECK(m.saved().extra.empty());
    /* an Autofocus switch alone (the camera has no focus value): a switch row */
    ControlsModel af;
    {
        FakeOptions o;
        o.realtime = false;
        o.frames = 2;
        o.autofocus = true;
        FakeCamera cam(o);
        const int fd = cam.open(FakeCamera::kPath);
        af.configure(query_basic_controls(cam, fd), false, nullptr);
        cam.close(fd);
    }
    CHECK((labels(af) == std::vector<std::string>{"Autofocus"}));
    CHECK(af.extra_rows().size() == 1 && af.extra_rows()[0].kind == ExtraKind::Switch);
    CHECK_EQ(af.extra_value_text(kCidFocusAutoCont), std::string("On"));
    /* Gain and its automatic switch */
    ControlsModel g = model_of("autogain");
    CHECK((labels(g) == std::vector<std::string>{"Gain"}));
    CHECK(g.extra_has_auto(kCidGainCtl) && g.extra_auto_on(kCidGainCtl));
    CHECK_EQ(g.extra_value_text(kCidGainCtl), std::string("Auto"));
    /* Gain greyed while an Exposure stop drives the gain (exposure.hpp), live again at Auto */
    ControlsModel gs = model_of("gain", nullptr, true);
    CHECK(!gs.extra_inactive(kCidGainCtl));
    gs.exposure_changed(1);
    CHECK(gs.extra_inactive(kCidGainCtl) && gs.extra_row_dimmed(kCidGainCtl));
    CHECK(gs.extra_step(kCidGainCtl, 5).empty());
    gs.exposure_changed(0);
    CHECK(!gs.extra_inactive(kCidGainCtl));
    CHECK_EQ(gs.extra_step(kCidGainCtl, 5).front().value, 5);
    /* 0.6.0 release (board test: "Gain 0" while the camera was at 255): the greyed Gain shows what the camera holds, the stored number
     * comes back when it is live again */
    SavedControls gsv;
    gsv.extra[kCidGainCtl] = 40;
    ControlsModel gz = model_of("gain", &gsv, true);
    CHECK_EQ(gz.extra_value_text(kCidGainCtl), std::string("40"));
    gz.exposure_changed(2);
    BasicControls driven = caps_of("gain");
    for (ExtraCtl &e : driven.extra)
        if (e.cid == kCidGainCtl) e.q.value = 255;
    gz.refresh(driven);
    CHECK(gz.extra_row_dimmed(kCidGainCtl));
    CHECK_EQ(gz.extra_value_text(kCidGainCtl), std::string("255"));
    CHECK_EQ(gz.extra_value(kCidGainCtl), 255);
    CHECK_EQ(gz.saved().extra[kCidGainCtl], 40); /* the user's own number is kept */
    gz.exposure_changed(0);
    CHECK_EQ(gz.extra_value_text(kCidGainCtl), std::string("40"));
    /* a value the camera marks inactive with no switch VHS knows (red balance under the white balance's Auto): a dimmed row */
    BasicControls hand;
    ExtraCtl red;
    red.cid = 0x0098090e;
    red.kind = ExtraKind::Number;
    red.name = "Red Balance";
    red.q.present = true;
    red.q.inactive = true;
    red.q.min = 0;
    red.q.max = 255;
    red.q.def = 128;
    red.q.value = 128;
    hand.extra.push_back(red);
    ControlsModel hm;
    hm.configure(hand, false, nullptr);
    CHECK((labels(hm) == std::vector<std::string>{"Red balance"}));
    CHECK(hm.extra_inactive(red.cid) && hm.extra_row_dimmed(red.cid));
    CHECK(hm.extra_step(red.cid, 5).empty());
    CHECK(hm.extra_reset(red.cid).empty()); /* a greyed control refuses writes */
    /* the camera says it is active again (a refresh after the white balance went manual) */
    hand.extra[0].q.inactive = false;
    hm.refresh(hand);
    CHECK(!hm.extra_row_dimmed(red.cid));
    CHECK_EQ(hm.extra_step(red.cid, 5).front().value, 133);
}

void step_and_clamp()
{
    CtlQuery q;
    auto st = [&q](int lo, int hi, int step) {
        q.min = lo;
        q.max = hi;
        q.step = step;
        return extra_small_step(q);
    };
    CHECK_EQ(st(0, 255, 1), 5);
    CHECK_EQ(st(0, 250, 5), 5);
    CHECK_EQ(st(-180, 180, 1), 10);
    CHECK_EQ(st(0, 1, 1), 1);
    CHECK_EQ(st(0, 64, 1), 1);
    CHECK_EQ(st(0, 65, 1), 2);
    CHECK_EQ(st(0, 10000, 1), 200);
    CHECK_EQ(st(0, 100, 3), 3);   /* 2 is not on the camera's grid of 3 */
    CHECK_EQ(st(0, 1000, 7), 21); /* 20 rounded up to the grid */
    CHECK_EQ(st(-2147483647, 2147483647, 1), 100000000);
    ControlsModel m = model_of("brightness,backlight,hue");
    CHECK((m.extra_deltas(kCidBrightness) == std::vector<int>{-5, 5}));
    CHECK_EQ(m.extra_big_step(kCidBrightness), 25);
    CHECK((m.extra_deltas(kCidBacklight) == std::vector<int>{-1, 1}));
    CHECK((m.extra_deltas(kCidHue) == std::vector<int>{-10, 10}));
    CHECK_EQ(m.extra_range_text(kCidBrightness), std::string("0 to 255, camera default 128"));
    CHECK_EQ(m.extra_range_text(kCidHue), std::string("-180 to 180, camera default 0"));
    CHECK_EQ(m.extra_value_text(kCidBrightness), std::string("128"));
    CHECK_EQ(m.extra_step(kCidBrightness, 5).front().value, 133);
    CHECK_EQ(m.extra_step(kCidBrightness, 25).front().value, 158);
    for (int i = 0; i < 20; ++i) m.extra_step(kCidBrightness, 25);
    CHECK_EQ(m.extra_value(kCidBrightness), 255);
    CHECK(m.extra_at_max(kCidBrightness) && !m.extra_at_min(kCidBrightness));
    CHECK(m.extra_step(kCidBrightness, 5).empty()); /* the end: nothing to write */
    for (int i = 0; i < 20; ++i) m.extra_step(kCidBrightness, -25);
    CHECK_EQ(m.extra_value(kCidBrightness), 0);
    CHECK(m.extra_at_min(kCidBrightness));
    CHECK_EQ(m.extra_step(kCidHue, -1000).front().value, -180);
    CHECK(m.extra_step(kCidBacklight, 0).empty());
    CHECK(m.extra_step(0x12345678, 5).empty()); /* not a row */
    /* Default of one: the camera default, and the change forgotten */
    std::vector<CtlWrite> w = m.extra_reset(kCidBrightness);
    CHECK(w.size() == 1 && w[0].value == 128);
    CHECK(m.saved().extra.count(kCidBrightness) == 0);
    CHECK_EQ(m.saved().extra[kCidHue], -180);
    /* a step on a camera grid: focus 0..250 step 5 */
    ControlsModel f = model_of("focus");
    f.extra_set_auto(kCidFocusAbsolute, false);
    CHECK_EQ(f.extra_step(kCidFocusAbsolute, 7).front().value, 5); /* snapped to the grid */
}

void switch_and_menu()
{
    ControlsModel m = model_of("mirror,effects");
    CHECK_EQ(m.extra_value_text(kCidHflip), std::string("Off"));
    CHECK_EQ(m.extra_value_text(kCidColorFx), std::string("None"));
    CHECK(m.extra_deltas(kCidHflip).empty() && m.extra_deltas(kCidColorFx).empty());
    CHECK(m.extra_step(kCidHflip, 1).empty()); /* a switch does not step */
    std::vector<CtlWrite> w = m.extra_set(kCidHflip, 1);
    CHECK(w.size() == 1 && w[0].cid == kCidHflip && w[0].value == 1);
    CHECK_EQ(m.extra_value_text(kCidHflip), std::string("On"));
    CHECK(m.extra_set(kCidHflip, 7).empty()); /* 7 is "on": already */
    CHECK_EQ(m.extra_menu(kCidColorFx).size(), std::size_t(4));
    CHECK_EQ(m.extra_set(kCidColorFx, 2).front().value, 2);
    CHECK_EQ(m.extra_value_text(kCidColorFx), std::string("Sepia"));
    CHECK(m.extra_set(kCidColorFx, 9).empty()); /* not an entry */
    CHECK(m.extra_set(kCidColorFx, 2).empty()); /* already */
    SavedControls s = m.saved();
    CHECK_EQ(s.extra[kCidHflip], 1);
    CHECK_EQ(s.extra[kCidColorFx], 2);
    m.extra_set(kCidColorFx, 0);
    CHECK(m.saved().extra.count(kCidColorFx) == 0); /* back on the camera default: not saved */
    /* Reset of all: the four and the others */
    w = m.reset_all();
    CHECK(!w.empty());
    CHECK(m.saved().empty());
    CHECK_EQ(m.extra_value_text(kCidHflip), std::string("Off"));
}

void cap()
{
    /* the four and 30 driver controls: 24 rows in all, the driver's last ones left out */
    ControlsModel m = model_of("wb,zoom,power,many", nullptr, true);
    CHECK_EQ(static_cast<int>(m.rows().size()), 4);
    CHECK_EQ(static_cast<int>(m.extra_rows().size()), kMaxControlRows - 4);
    CHECK_EQ(m.extra_left_out(), 30 - (kMaxControlRows - 4));
    CHECK_EQ(m.extra_rows().front().label, std::string("Extra 1"));
    CHECK_EQ(m.extra_rows().back().label, std::string("Extra 20"));
    /* the known ones come first, so a cap leaves out a driver's own last ones, never Focus or Brightness */
    ControlsModel k = model_of("many,brightness,focus");
    CHECK_EQ(static_cast<int>(k.extra_rows().size()), kMaxControlRows);
    CHECK_EQ(k.extra_rows()[0].label, std::string("Focus"));
    CHECK_EQ(k.extra_rows()[1].label, std::string("Brightness"));
    CHECK_EQ(k.extra_left_out(), 8);
    /* a saved change of a control the cap left out goes with Reset */
    SavedControls sv;
    sv.extra[0x00981910u + 29] = 7; /* Extra 30 */
    ControlsModel c = model_of("many", &sv);
    CHECK(c.changed());
    c.reset_all();
    CHECK(!c.changed());
}

void saving()
{
    /* writes_for: the switches first, a value whose switch stays on is skipped, numbers clamped, menus listed only */
    const BasicControls caps = caps_of("extras,autogain,effects,mirror,hue");
    SavedControls s;
    s.extra[kCidFocusAbsolute] = 33;   /* off the grid of 5 */
    s.extra[kCidFocusAutoCont] = 0;
    s.extra[kCidBrightness] = 999;     /* over the range */
    s.extra[kCidColorFx] = 9;          /* not an entry */
    s.extra[kCidHflip] = 1;
    s.extra[kCidHue] = -500;
    s.extra[0x00981901] = 5;           /* a control this camera does not have */
    const std::vector<CtlWrite> w = writes_for(s, caps);
    CHECK(!w.empty());
    CHECK_EQ(w.front().cid, kCidFocusAutoCont);
    bool focus = false, bright = false, fx = false, hue = false, mirror = false, other = false;
    for (const CtlWrite &x : w) {
        if (x.cid == kCidFocusAbsolute) focus = x.value == 35;
        if (x.cid == kCidBrightness) bright = x.value == 255;
        if (x.cid == kCidColorFx) fx = true;
        if (x.cid == kCidHue) hue = x.value == -180;
        if (x.cid == kCidHflip) mirror = x.value == 1;
        if (x.cid == 0x00981901) other = true;
    }
    CHECK(focus && bright && !fx && hue && mirror && !other);
    /* the gain under its automatic switch (on, not saved off): not written */
    SavedControls g;
    g.extra[kCidGainCtl] = 100;
    CHECK(writes_for(g, caps).empty());
    g.extra[kCidAutoGain] = 0;
    const std::vector<CtlWrite> gw = writes_for(g, caps);
    CHECK(gw.size() == 2 && gw[0].cid == kCidAutoGain && gw[1].cid == kCidGainCtl && gw[1].value == 100);
    /* the saved values are the values shown */
    ControlsModel m;
    m.configure(caps, false, &s);
    CHECK_EQ(m.extra_value_text(kCidFocusAbsolute), std::string("35"));
    CHECK_EQ(m.extra_value_text(kCidBrightness), std::string("255"));
    CHECK_EQ(m.extra_value_text(kCidColorFx), std::string("None"));
    CHECK_EQ(m.extra_value_text(kCidHflip), std::string("On"));
    CHECK(m.changed());
    /* the scenes' shorthand takes the keys */
    SavedControls p;
    CHECK(parse_saved_controls("zoom=150,brightness=140,focus_automatic_continuous=0,focus_absolute=30,cid_00981901=7", p));
    CHECK(*p.zoom == 150 && p.extra[kCidBrightness] == 140 && p.extra[kCidFocusAutoCont] == 0 && p.extra[kCidFocusAbsolute] == 30 &&
          p.extra[0x00981901] == 7);
    CHECK(!parse_saved_controls("cid_009a0901=1", p)); /* the Exposure row's own control is not a key */
    /* SavedControls: the others count */
    SavedControls e1, e2;
    CHECK(e1.empty() && e1 == e2);
    e2.extra[kCidBrightness] = 1;
    CHECK(!e2.empty() && e1 != e2);
}

void store_compat()
{
    const std::string dir = make_temp_dir("p3c-store");
    const std::string path = dir + "/cameras.json";
    const std::vector<std::string> keys = {"a108:2240:S1"};
    /* a 0.4.0 file: its entry reads as before, nothing more */
    write_file(path, "{\"version\": 1, \"cameras\": {\"a108:2240:S1\": {\"name\": \"FineCam\", \"zoom\": 150, \"power\": 2}}}");
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        SavedControls g;
        CHECK(st.get(keys, g));
        CHECK(*g.zoom == 150 && *g.power == 2 && g.extra.empty());
        g.extra[kCidBrightness] = 140;
        g.extra[0x00981901] = 7;
        CHECK_EQ(st.set(keys, "FineCam", g), 0);
        const std::string t = slurp(path);
        CHECK(t.find("\"extra\"") != std::string::npos);
        CHECK(t.find("\"brightness\": 140") != std::string::npos);
        CHECK(t.find("\"cid_00981901\": 7") != std::string::npos);
        CHECK(t.find("\"zoom\": 150") != std::string::npos);
        CHECK_EQ(st.set(keys, "FineCam", g), 1); /* unchanged */
    }
    {
        CameraControlsStore st(posix_file_ops()); /* a new run reads them */
        st.load(path);
        SavedControls g;
        CHECK(st.get(keys, g));
        CHECK_EQ(g.extra.size(), std::size_t(2));
        CHECK_EQ(g.extra[kCidBrightness], 140);
        /* only the others: the entry stays; none: "extra" goes */
        SavedControls only;
        only.extra[kCidContrast] = 40;
        CHECK_EQ(st.set(keys, "FineCam", only), 0);
        CHECK(slurp(path).find("\"zoom\"") == std::string::npos);
        CHECK(slurp(path).find("\"contrast\": 40") != std::string::npos);
        CHECK(slurp(path).find("brightness") == std::string::npos);
        CHECK_EQ(st.set(keys, "FineCam", SavedControls()), 0);
        CHECK(slurp(path).find("a108:2240:S1") == std::string::npos);
    }
    /* a later version's keys inside "extra" and bad values: kept in the file, not used */
    write_file(path, "{\"version\": 1, \"cameras\": {\"a108:2240:S1\": {\"extra\": {\"brightness\": \"x\", \"future_thing\": 3, "
                     "\"contrast\": 50, \"cid_009a0901\": 1}}}}");
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        SavedControls g;
        CHECK(st.get(keys, g));
        CHECK(g.extra.size() == 1 && g.extra[kCidContrast] == 50);
        g.extra[kCidContrast] = 60;
        CHECK_EQ(st.set(keys, "FineCam", g), 0);
        const std::string t = slurp(path);
        CHECK(t.find("\"future_thing\": 3") != std::string::npos);
        CHECK(t.find("\"cid_009a0901\": 1") != std::string::npos);
        CHECK(t.find("\"contrast\": 60") != std::string::npos);
        CHECK(t.find("\"brightness\"") == std::string::npos); /* VHS's own key with a bad value is VHS's: replaced (dropped here) */
    }
    /* an entry with only unknown "extra" keys is no entry for VHS */
    write_file(path, "{\"cameras\": {\"a108:2240:S1\": {\"extra\": {\"future_thing\": 3}}}}");
    {
        CameraControlsStore st(posix_file_ops());
        st.load(path);
        SavedControls g;
        CHECK(!st.get(keys, g));
    }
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

void capture_thread()
{
    /* written at every open (the switches first), again after a re-enumeration, given back as found at the stop */
    Rig r("extras,mirror,effects");
    SavedControls sv;
    sv.extra[kCidFocusAutoCont] = 0;
    sv.extra[kCidFocusAbsolute] = 30;
    sv.extra[kCidBrightness] = 140;
    sv.extra[kCidHflip] = 1;
    sv.extra[kCidColorFx] = 2;
    int calls = 0;
    CaptureConfig c = r.config();
    c.saved_controls = [&](const CameraRef &, SavedControls &out) {
        ++calls;
        out = sv;
        return true;
    };
    LatestMailbox<Frame> box;
    Capture cap(c, box);
    cap.start();
    CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
    CHECK_EQ(r.cam.extra_value(kCidFocusAutoCont), 0);
    CHECK_EQ(r.cam.extra_value(kCidFocusAbsolute), 30);
    CHECK_EQ(r.cam.extra_value(kCidBrightness), 140);
    CHECK_EQ(r.cam.extra_value(kCidHflip), 1);
    CHECK_EQ(r.cam.extra_value(kCidColorFx), 2);
    const CaptureStatus st = cap.status(); /* a copy: find_extra points into it */
    const ExtraCtl *fe = st.basic.find_extra(kCidFocusAbsolute);
    CHECK(fe && !fe->q.inactive && fe->q.value == 30); /* read again after the writes: the automatic focus is off */
    CHECK_EQ(cap.status().ctl_failed, std::uint64_t(0));
    /* a step of the page */
    cap.set_controls({{kCidContrast, 50}});
    CHECK(wait_for(3000, [&] { return r.cam.extra_value(kCidContrast) == 50; }));
    /* the camera re-enumerates: back to its defaults, the open writes them again */
    r.cam.unplug();
    CHECK(wait_for(3000, [&] { return cap.status().state != CamState::Streaming; }));
    r.cam.replug();
    CHECK_EQ(r.cam.extra_value(kCidBrightness), 128);
    CHECK_EQ(r.cam.extra_value(kCidFocusAutoCont), 1);
    CHECK(wait_for(6000, [&] { return cap.status().state == CamState::Streaming && calls >= 2; }));
    CHECK(wait_for(2000, [&] { return r.cam.extra_value(kCidBrightness) == 140 && r.cam.extra_value(kCidFocusAbsolute) == 30; }));
    /* the stop: as found at the first open of this start (the re-enumerated camera's defaults) */
    cap.stop();
    CHECK_EQ(r.cam.extra_value(kCidBrightness), 128);
    CHECK_EQ(r.cam.extra_value(kCidFocusAutoCont), 1);
    CHECK_EQ(r.cam.extra_value(kCidHflip), 0);
    CHECK_EQ(r.cam.extra_value(kCidColorFx), 0);
    CHECK_EQ(r.cam.extra_value(kCidContrast), 32);
    /* untouched: nothing written at the stop */
    Rig u("extras,mirror");
    LatestMailbox<Frame> box2;
    Capture cap2(u.config(), box2);
    cap2.start();
    CHECK(wait_for(4000, [&] { return cap2.status().state == CamState::Streaming; }));
    cap2.stop();
    CHECK(u.cam.ctl_history().empty());
}

/* The user's gain comes back when an Exposure stop goes back to Auto (exposure.hpp puts back the gain read at open: 0.6.0 updates it) */
void gain_and_stops()
{
    Rig r("exposure,gain");
    SavedControls sv;
    sv.extra[kCidGainCtl] = 90;
    CaptureConfig c = r.config();
    c.saved_controls = [&](const CameraRef &, SavedControls &out) {
        out = sv;
        return true;
    };
    LatestMailbox<Frame> box;
    Capture cap(c, box);
    cap.start();
    CHECK(wait_for(4000, [&] { return cap.status().state == CamState::Streaming; }));
    /* the fake's gain is inactive in automatic exposure (refused): the saved value is counted as refused, the gain read at open stays */
    CHECK_EQ(cap.status().exp_caps.gain_was, 64);
    /* 0.6.0 release (board test): a stop's gain is read back into the status, so the list's greyed Gain shows the camera's number */
    cap.set_exposure(true, 300, 128);
    CHECK(wait_for(3000, [&] {
        const CaptureStatus st = cap.status();
        const ExtraCtl *g = st.basic.find_extra(kCidGainCtl);
        return st.exp_value == 300 && g && g->q.value == 128;
    }));
    cap.set_exposure(false, 0); /* Auto: the gain read at open comes back, and is read back too */
    CHECK(wait_for(3000, [&] {
        const CaptureStatus st = cap.status();
        const ExtraCtl *g = st.basic.find_extra(kCidGainCtl);
        return st.exp_value == -1 && g && g->q.value == 64;
    }));
    cap.stop();
    /* a camera whose gain is always writable (no exposure option): the user's gain is what Auto gives back */
    Rig g("gain");
    CaptureConfig cg = g.config();
    cg.saved_controls = [&](const CameraRef &, SavedControls &out) {
        out = sv;
        return true;
    };
    LatestMailbox<Frame> box2;
    Capture cap2(cg, box2);
    cap2.start();
    CHECK(wait_for(4000, [&] { return cap2.status().state == CamState::Streaming; }));
    CHECK_EQ(g.cam.extra_value(kCidGainCtl), 90);
    CHECK_EQ(cap2.status().exp_caps.gain_was, 90);
    cap2.set_controls({{kCidGainCtl, 70}});
    CHECK(wait_for(3000, [&] { return cap2.status().exp_caps.gain_was == 70; }));
    cap2.stop();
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
    const std::string dir = make_temp_dir("p3c");
    const std::string settings = dir + "/settings.json";
    const std::string cams = dir + "/cameras.json";
    {
        Controller ctl(ccfg(dir + "/f", settings, "exposure,wb,zoom,power,extras,mirror,effects", true));
        ctl.start();
        CHECK(streaming(ctl));
        CHECK(ctl.controls_available());
        std::vector<Controller::ControlRow> rows = ctl.control_rows();
        std::vector<std::string> names;
        for (const Controller::ControlRow &r : rows) names.push_back(r.label);
        /* board I: Exposure, White balance, Zoom, the others, Power line last */
        CHECK((names == std::vector<std::string>{"Exposure", "White balance", "Zoom", "Focus", "Brightness", "Contrast", "Saturation", "Sharpness",
                                                 "Gain", "Backlight", "Colour effect", "Mirror", "Power line"}));
        if (rows.size() == 13) {
            CHECK(rows[0].cid == 0 && rows[12].cid == 0 && rows[12].id == CtlId::PowerLine);
            CHECK(rows[3].cid == kCidFocusAbsolute && rows[3].value == "Auto" && !rows[3].dimmed);
            CHECK(rows[8].cid == kCidGainCtl && rows[8].dimmed); /* the exposure camera's gain: inactive in automatic exposure */
            CHECK(rows[11].kind == ExtraKind::Switch && !rows[11].on);
            CHECK(rows[10].kind == ExtraKind::Menu && rows[10].value == "None");
        }
        CHECK(!ctl.controls_changed());
        ctl.controls_extra_step(kCidBrightness, 5);
        ctl.controls_extra_set(kCidHflip, 1);
        ctl.controls_extra_set(kCidColorFx, 3);
        ctl.controls_extra_auto(kCidFocusAbsolute, false);
        ctl.controls_extra_step(kCidFocusAbsolute, 25);
        FakeCamera *fc = ctl.fake();
        CHECK(fc && wait_for(3000, [&] {
                  return fc->extra_value(kCidBrightness) == 133 && fc->extra_value(kCidHflip) == 1 && fc->extra_value(kCidColorFx) == 3 &&
                         fc->extra_value(kCidFocusAutoCont) == 0 && fc->extra_value(kCidFocusAbsolute) == 25;
              }));
        CHECK(ctl.controls_changed());
        /* saved at once, per camera, only the changes */
        const std::string t = slurp(cams);
        CHECK(t.find("\"brightness\": 133") != std::string::npos);
        CHECK(t.find("\"horizontal_flip\": 1") != std::string::npos);
        CHECK(t.find("\"color_effects\": 3") != std::string::npos);
        CHECK(t.find("\"focus_automatic_continuous\": 0") != std::string::npos);
        CHECK(t.find("\"focus_absolute\": 25") != std::string::npos);
        CHECK(t.find("\"contrast\"") == std::string::npos);
        /* Default of one */
        ctl.controls_extra_reset(kCidBrightness);
        CHECK(wait_for(3000, [&] { return fc->extra_value(kCidBrightness) == 128; }));
        CHECK(slurp(cams).find("\"brightness\"") == std::string::npos);
        ctl.stop();
    }
    {
        /* the next run: a new camera (its defaults), the saved values written when it opens */
        Controller ctl(ccfg(dir + "/f", settings, "exposure,wb,zoom,power,extras,mirror,effects", true));
        ctl.start();
        CHECK(streaming(ctl));
        FakeCamera *fc = ctl.fake();
        CHECK(wait_for(3000, [&] { return fc->extra_value(kCidHflip) == 1 && fc->extra_value(kCidFocusAbsolute) == 25; }));
        CHECK(ctl.controls_changed());
        bool shown = false;
        for (const Controller::ControlRow &r : ctl.control_rows())
            if (r.cid == kCidFocusAbsolute) shown = r.value == "25";
        CHECK(shown);
        /* Reset on the list: the others too */
        ctl.controls_reset_all();
        CHECK(wait_for(3000, [&] { return fc->extra_value(kCidHflip) == 0 && fc->extra_value(kCidFocusAutoCont) == 1 && fc->extra_value(kCidColorFx) == 0; }));
        CHECK(!ctl.controls_changed());
        CHECK(slurp(cams).find("a108") == std::string::npos);
        ctl.stop();
    }
    {
        /* a camera with only other controls: the Settings row shows (its facts stay known once it is released) */
        Controller ctl(ccfg(dir + "/f", settings, "none,mirror", true));
        ctl.start();
        CHECK(streaming(ctl));
        ctl.stop();
        CHECK(ctl.controls_available());
        CHECK_EQ(static_cast<int>(ctl.control_rows().size()), 1);
    }
    rm_tree(dir);
}

void edit_geometry_long()
{
    struct Size {
        int w, h, target;
    } sizes[] = {{480, 320, 44}, {640, 480, 71}, {800, 480, 68}, {480, 480, 60}, {720, 720, 67}, {480, 800, 60}, {480, 640, 60}, {320, 480, 44}};
    for (const Size &z : sizes) {
        for (int has_auto = 0; has_auto < 2; ++has_auto) {
            EditIn in;
            in.panel = Rect{8, 46, z.w - 16, z.h - 54};
            in.target = z.target;
            in.row = z.target;
            in.u = z.target / 44.0;
            in.has_auto = has_auto != 0;
            in.buttons = 2;
            in.long_range = true;
            in.txt = make_list_text(std::max(18, z.target * 43 / 100), std::max(16, z.target * 39 / 100), 12, 10);
            const EditLayout l = edit_layout(in);
            auto inside = [&](const Rect &r) {
                return r.w > 0 && r.h > 0 && r.x >= in.panel.x && r.y >= in.panel.y && r.right() <= in.panel.right() && r.bottom() <= in.panel.bottom();
            };
            auto apart = [](const Rect &a, const Rect &b) { return a.right() <= b.x || b.right() <= a.x || a.bottom() <= b.y || b.bottom() <= a.y; };
            /* the range under the name at every size (the name is never cut for it); the name at the list's label size */
            CHECK(!l.range_inline);
            CHECK(inside(l.name) && inside(l.range) && apart(l.name, l.range));
            CHECK_EQ(l.name_px, in.txt.text_px);
            CHECK(l.range.w >= 30 * l.range_px * 6 / 10 || l.two_col); /* "0 to 255, camera default 128" has room on its line */
            CHECK(inside(l.value) && inside(l.def) && apart(l.range, l.value));
            for (int i = 0; i < 2; ++i) {
                CHECK(inside(l.btn[i]) && l.btn[i].h >= z.target && l.btn[i].w >= z.target);
                CHECK(apart(l.btn[i], l.def) && apart(l.btn[i], l.value));
            }
            CHECK(apart(l.btn[0], l.btn[1]));
            if (has_auto) CHECK(inside(l.auto_row) && apart(l.auto_row, l.range) && apart(l.auto_row, l.value));
            if (l.show_bar) CHECK(inside(l.bar) && apart(l.bar, l.def));
            if (l.show_pic) CHECK(inside(l.pic) && apart(l.pic, l.range) && apart(l.pic, l.def));
        }
    }
}

} // namespace

void test_p3c()
{
    discovery();
    naming();
    rows_and_pairs();
    step_and_clamp();
    switch_and_menu();
    cap();
    saving();
    store_compat();
    capture_thread();
    gain_and_stops();
    controller_flow();
    edit_geometry_long();
}
