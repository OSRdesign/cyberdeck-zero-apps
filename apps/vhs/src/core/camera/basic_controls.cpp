/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the camera's basic controls (see basic_controls.hpp).
 */
#include "basic_controls.hpp"

#include <linux/videodev2.h>

#include <algorithm>
#include <cstring>

namespace vhs {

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
    return b;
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
