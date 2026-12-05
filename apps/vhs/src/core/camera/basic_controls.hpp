/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the camera's basic controls, read from the camera. Exactly four things are offered (owner, 2026-12-03,
 * canvas CC9A4LBJQ4cg8HmTc5kxjq): Exposure (the stops of exposure.hpp, which has its own machinery), White balance, Zoom and
 * Power line. This file reads the three that are plain V4L2 controls: white_balance_temperature (with its
 * white_balance_automatic switch), zoom_absolute and power_line_frequency, by control ID (never by name), through
 * QUERYCTRL / QUERYMENU / G_CTRL on the V4l2Api seam (the fake camera answers in the tests). A control the camera does not
 * have is not present and is never shown or written (the page hides it). LVGL-free.
 */
#pragma once

#include "v4l2_api.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vhs {

constexpr std::uint32_t kCidAutoWhiteBalance = 0x0098090c;        /* V4L2_CID_AUTO_WHITE_BALANCE */
constexpr std::uint32_t kCidWhiteBalanceTemperature = 0x0098091a; /* V4L2_CID_WHITE_BALANCE_TEMPERATURE */
constexpr std::uint32_t kCidPowerLineFrequency = 0x00980918;      /* V4L2_CID_POWER_LINE_FREQUENCY */
constexpr std::uint32_t kCidZoomAbsolute = 0x009a090d;            /* V4L2_CID_ZOOM_ABSOLUTE */

/* The power line menu's values (V4L2_CID_POWER_LINE_FREQUENCY_*). */
constexpr int kPowerOff = 0, kPower50 = 1, kPower60 = 2, kPowerAuto = 3;

/* One control as QUERYCTRL and G_CTRL gave it. */
struct CtlQuery {
    bool present = false;    /* QUERYCTRL knows it and it is not disabled */
    bool inactive = false;   /* V4L2_CTRL_FLAG_INACTIVE: its automatic switch is on, or the camera ignores it now */
    bool read_only = false;  /* V4L2_CTRL_FLAG_READ_ONLY */
    int min = 0, max = 0, step = 1, def = 0;
    int value = 0;           /* G_CTRL at the time (0 when it could not be read) */
    bool operator==(const CtlQuery &o) const
    {
        return present == o.present && inactive == o.inactive && read_only == o.read_only && min == o.min && max == o.max &&
               step == o.step && def == o.def && value == o.value;
    }
};

struct MenuEntry {
    int value = 0;
    std::string name;  /* the camera's own text ("50 Hz"); the page uses its own words */
    bool operator==(const MenuEntry &o) const { return value == o.value && name == o.name; }
};

struct BasicControls {
    CtlQuery wb_temp;  /* white_balance_temperature (Kelvin) */
    CtlQuery wb_auto;  /* white_balance_automatic (a boolean; 1 = automatic) */
    CtlQuery zoom;     /* zoom_absolute */
    CtlQuery power;    /* power_line_frequency (a menu) */
    std::vector<MenuEntry> power_menu; /* the entries QUERYMENU lists */

    /* What the page may offer: a writable control with a range (zoom: a 100-based range, so that the value is a percent;
     * a camera whose zoom starts below 100 has an optical or unitless zoom, which VHS does not offer). */
    bool has_wb() const { return wb_temp.present && !wb_temp.read_only && wb_temp.max > wb_temp.min; }
    bool has_wb_auto() const { return has_wb() && wb_auto.present && !wb_auto.read_only; }
    bool has_zoom() const { return zoom.present && !zoom.read_only && zoom.min >= 100 && zoom.max > zoom.min; }
    bool has_power() const { return power.present && !power.read_only && !power_choices().empty(); }
    bool any() const { return has_wb() || has_zoom() || has_power(); }
    /* The menu values the page offers: of 50 Hz, 60 Hz, Off and Auto those the camera lists, in that order. */
    std::vector<int> power_choices() const;
    bool operator==(const BasicControls &o) const
    {
        return wb_temp == o.wb_temp && wb_auto == o.wb_auto && zoom == o.zoom && power == o.power && power_menu == o.power_menu;
    }
};

/* QUERYCTRL / QUERYMENU / G_CTRL of the three controls (a camera with none gives an empty result). */
BasicControls query_basic_controls(V4l2Api &api, int fd);
/* S_CTRL; false with errno set when the camera refuses. */
bool write_control(V4l2Api &api, int fd, std::uint32_t cid, int value);
/* "controls: white balance 2300..6500 (auto), zoom 100..400, power line 50 Hz" / "controls: none of white balance, zoom, power line" */
std::string basic_controls_log(const BasicControls &c);

} // namespace vhs
