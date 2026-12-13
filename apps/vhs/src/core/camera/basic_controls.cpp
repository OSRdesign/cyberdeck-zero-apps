/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the camera's basic controls (see basic_controls.hpp).
 */
#include "basic_controls.hpp"

#include <linux/videodev2.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace vhs {

static_assert(kCidBrightness == V4L2_CID_BRIGHTNESS && kCidContrast == V4L2_CID_CONTRAST && kCidSaturation == V4L2_CID_SATURATION &&
                  kCidHue == V4L2_CID_HUE && kCidAutoGain == V4L2_CID_AUTOGAIN && kCidGainCtl == V4L2_CID_GAIN && kCidHflip == V4L2_CID_HFLIP &&
                  kCidHueAuto == V4L2_CID_HUE_AUTO && kCidSharpness == V4L2_CID_SHARPNESS && kCidBacklight == V4L2_CID_BACKLIGHT_COMPENSATION &&
                  kCidColorFx == V4L2_CID_COLORFX && kCidAutoBrightness == V4L2_CID_AUTOBRIGHTNESS &&
                  kCidFocusAbsolute == V4L2_CID_FOCUS_ABSOLUTE && kCidFocusAutoCont == V4L2_CID_FOCUS_AUTO,
              "control ids");
static_assert(V4L2_CID_GAMMA == 0x00980910 && V4L2_CID_RED_BALANCE == 0x0098090e && V4L2_CID_BLUE_BALANCE == 0x0098090f &&
                  V4L2_CID_CHROMA_GAIN == 0x00980924 && V4L2_CID_VFLIP == 0x00980915 && V4L2_CID_PAN_ABSOLUTE == 0x009a0908 &&
                  V4L2_CID_TILT_ABSOLUTE == 0x009a0909 && V4L2_CID_IRIS_ABSOLUTE == 0x009a0911 && V4L2_CID_PRIVACY == 0x009a0910 &&
                  V4L2_CID_WIDE_DYNAMIC_RANGE == 0x009a0915 && V4L2_CID_IMAGE_STABILIZATION == 0x009a0916 &&
                  V4L2_CID_AUTO_N_PRESET_WHITE_BALANCE == 0x009a0914 && V4L2_CID_ISO_SENSITIVITY == 0x009a0917 &&
                  V4L2_CID_ISO_SENSITIVITY_AUTO == 0x009a0918 && V4L2_CID_EXPOSURE_METERING == 0x009a0919 && V4L2_CID_SCENE_MODE == 0x009a091a &&
                  V4L2_CID_AUTO_FOCUS_RANGE == 0x009a091f && V4L2_CID_DO_WHITE_BALANCE == 0x0098090d && V4L2_CID_EXPOSURE == 0x00980911 &&
                  V4L2_CID_ROTATE == 0x00980922 && V4L2_CID_PAN_RELATIVE == 0x009a0904 && V4L2_CID_TILT_RELATIVE == 0x009a0905 &&
                  V4L2_CID_PAN_RESET == 0x009a0906 && V4L2_CID_TILT_RESET == 0x009a0907 && V4L2_CID_FOCUS_RELATIVE == 0x009a090b &&
                  V4L2_CID_ZOOM_RELATIVE == 0x009a090e && V4L2_CID_ZOOM_CONTINUOUS == 0x009a090f && V4L2_CID_IRIS_RELATIVE == 0x009a0912 &&
                  V4L2_CID_AUTO_EXPOSURE_BIAS == 0x009a0913 && V4L2_CID_3A_LOCK == 0x009a091b && V4L2_CID_AUTO_FOCUS_START == 0x009a091c &&
                  V4L2_CID_AUTO_FOCUS_STOP == 0x009a091d && V4L2_CID_AUTO_FOCUS_STATUS == 0x009a091e && V4L2_CID_PAN_SPEED == 0x009a0920 &&
                  V4L2_CID_TILT_SPEED == 0x009a0921,
              "control ids of the name table and the exclusions");

static_assert(kCidAutoWhiteBalance == V4L2_CID_AUTO_WHITE_BALANCE, "control id");
static_assert(kCidWhiteBalanceTemperature == V4L2_CID_WHITE_BALANCE_TEMPERATURE, "control id");
static_assert(kCidPowerLineFrequency == V4L2_CID_POWER_LINE_FREQUENCY, "control id");
static_assert(kCidZoomAbsolute == V4L2_CID_ZOOM_ABSOLUTE, "control id");

namespace {

CtlQuery read_one(V4l2Api &api, int fd, std::uint32_t cid, std::uint32_t *type)
{
    CtlQuery r;
    struct v4l2_queryctrl q;
    std::memset(&q, 0, sizeof q);
    q.id = cid;
    if (api.ioctl(fd, VIDIOC_QUERYCTRL, &q) != 0 || (q.flags & V4L2_CTRL_FLAG_DISABLED)) return r;
    if (type) *type = q.type;
    if (q.type != V4L2_CTRL_TYPE_INTEGER && q.type != V4L2_CTRL_TYPE_BOOLEAN && q.type != V4L2_CTRL_TYPE_MENU) return r;
    r.present = true;
    r.inactive = (q.flags & V4L2_CTRL_FLAG_INACTIVE) != 0;
    r.read_only = (q.flags & V4L2_CTRL_FLAG_READ_ONLY) != 0;
    r.min = q.minimum;
    r.max = q.maximum;
    r.step = q.step > 0 ? q.step : 1;
    r.def = q.default_value;
    struct v4l2_control c;
    std::memset(&c, 0, sizeof c);
    c.id = cid;
    if (api.ioctl(fd, VIDIOC_G_CTRL, &c) == 0) r.value = c.value;
    return r;
}

} // namespace

std::vector<int> BasicControls::power_choices() const
{
    std::vector<int> out;
    for (int v : {kPower50, kPower60, kPowerOff, kPowerAuto})
        for (const MenuEntry &m : power_menu)
            if (m.value == v) {
                out.push_back(v);
                break;
            }
    return out;
}

namespace {

/* The controls the page knows by name, in the page's order (owner's board I first). */
struct Known {
    std::uint32_t cid;
    const char *key;   /* cameras.json (v4l2-ctl's own names) */
    const char *label; /* the page's word */
};
const Known kKnown[] = {
    {kCidFocusAbsolute, "focus_absolute", "Focus"},
    {kCidFocusAutoCont, "focus_automatic_continuous", "Autofocus"},
    {kCidBrightness, "brightness", "Brightness"},
    {kCidAutoBrightness, "brightness_auto", "Auto brightness"},
    {kCidContrast, "contrast", "Contrast"},
    {kCidSaturation, "saturation", "Saturation"},
    {kCidSharpness, "sharpness", "Sharpness"},
    {kCidGainCtl, "gain", "Gain"},
    {kCidAutoGain, "gain_automatic", "Auto gain"},
    {kCidBacklight, "backlight_compensation", "Backlight"}, /* short names fit one line at 480x480 and 320x480 (fix round 1) */
    {kCidHue, "hue", "Hue"},
    {kCidHueAuto, "hue_automatic", "Auto hue"},
    {0x00980910, "gamma", "Gamma"},
    {0x0098090e, "red_balance", "Red balance"},
    {0x0098090f, "blue_balance", "Blue balance"},
    {kCidColorFx, "color_effects", "Colour effect"},
    {0x00980924, "chroma_gain", "Colour gain"},
    {kCidHflip, "horizontal_flip", "Mirror"},
    {0x00980915, "vertical_flip", "Upside down"},
    {0x009a0908, "pan_absolute", "Pan"},
    {0x009a0909, "tilt_absolute", "Tilt"},
    {0x009a0911, "iris_absolute", "Iris"},
    {0x009a0910, "privacy", "Privacy"},
    {0x009a0915, "wide_dynamic_range", "Dynamic range"},
    {0x009a0916, "image_stabilization", "Stabilisation"},
    {0x009a0914, "white_balance_preset", "Lighting"},
    {0x009a0917, "iso_sensitivity", "Sensitivity"},
    {0x009a0918, "iso_sensitivity_auto", "Auto sensitivity"},
    {0x009a0919, "exposure_metering_mode", "Light metering"},
    {0x009a091a, "scene_mode", "Scene mode"},
    {0x009a091f, "auto_focus_range", "Focus range"},
};

/* A switch and the value it governs (the value is greyed while the switch is on). */
struct Pair {
    std::uint32_t automatic, manual;
};
const Pair kPairs[] = {{kCidFocusAutoCont, kCidFocusAbsolute}, {kCidAutoGain, kCidGainCtl}, {kCidHueAuto, kCidHue}, {kCidAutoBrightness, kCidBrightness}};

/* What VHS handles itself, or what is not a setting (motion, buttons, the sensor's facts). */
bool excluded(std::uint32_t id)
{
    switch (id) {
    case kCidAutoWhiteBalance:
    case kCidWhiteBalanceTemperature:
    case kCidPowerLineFrequency:
    case kCidZoomAbsolute:
    case 0x0098090d: /* do_white_balance (a button) */
    case 0x00980911: /* exposure (the user class's; the stops are the Exposure row's) */
    case 0x00980922: /* rotate (the picture's size would change under the recorder) */
    case 0x009a0901: /* auto_exposure: the Exposure row's */
    case 0x009a0902: /* exposure_time_absolute: the Exposure row's */
    case 0x009a0903: /* exposure_dynamic_framerate: set to 0 at every open (controls.hpp) */
    case 0x009a0904: /* pan_relative */
    case 0x009a0905: /* tilt_relative */
    case 0x009a0906: /* pan_reset */
    case 0x009a0907: /* tilt_reset */
    case 0x009a090b: /* focus_relative */
    case 0x009a090e: /* zoom_relative */
    case 0x009a090f: /* zoom_continuous */
    case 0x009a0912: /* iris_relative */
    case 0x009a0913: /* auto_exposure_bias: the stops are the Exposure row's */
    case 0x009a091b: /* 3a_lock */
    case 0x009a091c: /* auto_focus_start */
    case 0x009a091d: /* auto_focus_stop */
    case 0x009a091e: /* auto_focus_status */
    case 0x009a0920: /* pan_speed */
    case 0x009a0921: /* tilt_speed */
    case 0x009a0922: /* camera_orientation */
    case 0x009a0923: /* camera_sensor_rotation */
        return true;
    }
    return false;
}

void read_extra(V4l2Api &api, int fd, const struct v4l2_queryctrl &q, std::vector<ExtraCtl> &out)
{
    const std::uint32_t cls = q.id & 0x0fff0000u;
    if (cls != 0x00980000u && cls != 0x009a0000u) return; /* the user and camera classes only */
    if (q.flags & (V4L2_CTRL_FLAG_DISABLED | V4L2_CTRL_FLAG_READ_ONLY | V4L2_CTRL_FLAG_WRITE_ONLY)) return;
    if (excluded(q.id)) return;
    ExtraCtl e;
    e.cid = q.id;
    switch (q.type) {
    case V4L2_CTRL_TYPE_INTEGER: e.kind = ExtraKind::Number; break;
    case V4L2_CTRL_TYPE_BOOLEAN: e.kind = ExtraKind::Switch; break;
    case V4L2_CTRL_TYPE_MENU:
    case V4L2_CTRL_TYPE_INTEGER_MENU: e.kind = ExtraKind::Menu; break;
    default: return; /* buttons, strings, bitmasks, 64-bit, class heads */
    }
    e.name = trim_name(std::string(reinterpret_cast<const char *>(q.name), strnlen(reinterpret_cast<const char *>(q.name), sizeof q.name)));
    e.q.present = true;
    e.q.inactive = (q.flags & V4L2_CTRL_FLAG_INACTIVE) != 0;
    e.q.min = q.minimum;
    e.q.max = q.maximum;
    e.q.step = q.step > 0 ? q.step : 1;
    e.q.def = q.default_value;
    if (e.kind == ExtraKind::Number && e.q.max <= e.q.min) return; /* nothing to change */
    if (e.kind == ExtraKind::Switch) {
        e.q.min = 0;
        e.q.max = 1;
        e.q.step = 1;
        e.q.def = e.q.def != 0 ? 1 : 0;
    }
    if (e.kind == ExtraKind::Menu) {
        for (int i = e.q.min; i <= e.q.max && i < e.q.min + 64; ++i) {
            struct v4l2_querymenu m;
            std::memset(&m, 0, sizeof m);
            m.id = q.id;
            m.index = static_cast<std::uint32_t>(i);
            if (api.ioctl(fd, VIDIOC_QUERYMENU, &m) != 0) continue;
            std::string n = q.type == V4L2_CTRL_TYPE_INTEGER_MENU
                                ? std::to_string(static_cast<long long>(m.value))
                                : trim_name(std::string(reinterpret_cast<const char *>(m.name), strnlen(reinterpret_cast<const char *>(m.name), sizeof m.name)));
            if (n.empty()) n = std::to_string(i);
            e.menu.push_back({i, n});
        }
        if (e.menu.size() < 2) return; /* nothing to pick */
    }
    struct v4l2_control c;
    std::memset(&c, 0, sizeof c);
    c.id = q.id;
    e.q.value = api.ioctl(fd, VIDIOC_G_CTRL, &c) == 0 ? c.value : e.q.def;
    if (e.kind == ExtraKind::Switch) e.q.value = e.q.value != 0 ? 1 : 0;
    out.push_back(e);
}

} // namespace

std::string trim_name(const std::string &s)
{
    std::string out;
    bool space = false;
    for (char ch : s) {
        if (ch == '\0') break;
        const bool sp = ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r';
        if (sp) {
            space = !out.empty();
            continue;
        }
        if (space) out += ' ';
        space = false;
        out += ch;
    }
    return out;
}

std::string extra_label(const ExtraCtl &c)
{
    for (const Known &k : kKnown)
        if (k.cid == c.cid) return k.label;
    if (!c.name.empty()) return c.name;
    char buf[24];
    std::snprintf(buf, sizeof buf, "Control %08x", static_cast<unsigned>(c.cid));
    return buf;
}

std::string extra_key(std::uint32_t cid)
{
    for (const Known &k : kKnown)
        if (k.cid == cid) return k.key;
    char buf[16];
    std::snprintf(buf, sizeof buf, "cid_%08x", static_cast<unsigned>(cid));
    return buf;
}

std::uint32_t extra_cid_of_key(const std::string &key)
{
    for (const Known &k : kKnown)
        if (key == k.key) return k.cid;
    if (key.size() == 12 && key.compare(0, 4, "cid_") == 0) {
        std::uint32_t v = 0;
        for (std::size_t i = 4; i < key.size(); ++i) {
            const char h = key[i];
            int d = -1;
            if (h >= '0' && h <= '9') d = h - '0';
            else if (h >= 'a' && h <= 'f') d = h - 'a' + 10;
            if (d < 0) return 0;
            v = v * 16 + static_cast<std::uint32_t>(d);
        }
        const std::uint32_t cls = v & 0x0fff0000u;
        if ((cls == 0x00980000u || cls == 0x009a0000u) && !excluded(v)) return v;
    }
    return 0;
}

std::uint32_t extra_auto_of(std::uint32_t manual_cid)
{
    for (const Pair &p : kPairs)
        if (p.manual == manual_cid) return p.automatic;
    return 0;
}

bool extra_is_auto(std::uint32_t cid)
{
    for (const Pair &p : kPairs)
        if (p.automatic == cid) return true;
    return false;
}

int extra_rank(std::uint32_t cid)
{
    /* a switch alone takes the place of the value it governs (Autofocus where Focus would be) */
    for (const Pair &p : kPairs)
        if (p.automatic == cid) cid = p.manual;
    int i = 0;
    for (const Known &k : kKnown) {
        if (k.cid == cid) return i;
        ++i;
    }
    return 1000;
}

BasicControls query_basic_controls(V4l2Api &api, int fd)
{
    BasicControls b;
    b.wb_temp = read_one(api, fd, kCidWhiteBalanceTemperature, nullptr);
    b.wb_auto = read_one(api, fd, kCidAutoWhiteBalance, nullptr);
    b.zoom = read_one(api, fd, kCidZoomAbsolute, nullptr);
    b.power = read_one(api, fd, kCidPowerLineFrequency, nullptr);
    if (b.power.present) {
        for (int i = b.power.min; i <= b.power.max && i < b.power.min + 16; ++i) {
            struct v4l2_querymenu m;
            std::memset(&m, 0, sizeof m);
            m.id = kCidPowerLineFrequency;
            m.index = static_cast<std::uint32_t>(i);
            if (api.ioctl(fd, VIDIOC_QUERYMENU, &m) != 0) continue;
            b.power_menu.push_back({i, reinterpret_cast<const char *>(m.name)});
        }
    }
    /* 0.6.0 (P3c): every other control, by enumeration (ids strictly increasing; a backend that does not enumerate ends it at once) */
    std::uint32_t last = 0;
    for (int guard = 0; guard < 512; ++guard) {
        struct v4l2_queryctrl q;
        std::memset(&q, 0, sizeof q);
        q.id = last | V4L2_CTRL_FLAG_NEXT_CTRL;
        if (api.ioctl(fd, VIDIOC_QUERYCTRL, &q) != 0) break;
        const std::uint32_t id = q.id & ~(V4L2_CTRL_FLAG_NEXT_CTRL | V4L2_CTRL_FLAG_NEXT_COMPOUND);
        if (id <= last) break;
        last = id;
        q.id = id;
        read_extra(api, fd, q, b.extra);
    }
    return b;
}

std::string extra_controls_log(const BasicControls &c)
{
    std::string t = "controls: more:";
    if (c.extra.empty()) return t + " none";
    bool first = true;
    for (const ExtraCtl &e : c.extra) {
        t += first ? " " : ", ";
        first = false;
        t += extra_key(e.cid);
        if (e.kind == ExtraKind::Number) t += " " + std::to_string(e.q.min) + ".." + std::to_string(e.q.max);
        else if (e.kind == ExtraKind::Menu) t += " (menu of " + std::to_string(e.menu.size()) + ")";
        else t += e.q.value ? " (on)" : " (off)";
        if (e.q.inactive) t += " inactive";
    }
    return t;
}

bool write_control(V4l2Api &api, int fd, std::uint32_t cid, int value)
{
    struct v4l2_control c;
    std::memset(&c, 0, sizeof c);
    c.id = cid;
    c.value = value;
    return api.ioctl(fd, VIDIOC_S_CTRL, &c) == 0;
}

std::string basic_controls_log(const BasicControls &c)
{
    std::string t = "controls:";
    bool any = false;
    auto add = [&](const std::string &s) {
        t += (any ? ", " : " ") + s;
        any = true;
    };
    if (c.has_wb())
        add("white balance " + std::to_string(c.wb_temp.min) + ".." + std::to_string(c.wb_temp.max) +
            (c.has_wb_auto() ? (c.wb_auto.value ? " (auto on)" : " (auto off)") : " (no auto switch)"));
    if (c.has_zoom()) add("zoom " + std::to_string(c.zoom.min) + ".." + std::to_string(c.zoom.max));
    if (c.has_power()) add("power line " + std::to_string(c.power.value));
    if (!any) t += " none of white balance, zoom, power line";
    return t;
}

} // namespace vhs
