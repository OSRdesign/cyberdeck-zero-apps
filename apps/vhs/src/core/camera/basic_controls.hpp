/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the camera's basic controls, read from the camera. Exactly four things are offered (owner, 2026-12-03,
 * canvas CC9A4LBJQ4cg8HmTc5kxjq): Exposure (the stops of exposure.hpp, which has its own machinery), White balance, Zoom and
 * Power line. This file reads the three that are plain V4L2 controls: white_balance_temperature (with its
 * white_balance_automatic switch), zoom_absolute and power_line_frequency, by control ID (never by name), through
 * QUERYCTRL / QUERYMENU / G_CTRL on the V4l2Api seam (the fake camera answers in the tests). A control the camera does not
 * have is not present and is never shown or written (the page hides it). LVGL-free.
 * 0.6.0 (P3c, owner 2026-12-13): every other control the camera reports is read too (BasicControls::extra, enumerated with
 * V4L2_CTRL_FLAG_NEXT_CTRL), with plain names for the known V4L2 ids and the pairs of an automatic switch and the value it governs.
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
/* 0.6.0 (P3c): the other controls the page names */
constexpr std::uint32_t kCidBrightness = 0x00980900;              /* V4L2_CID_BRIGHTNESS */
constexpr std::uint32_t kCidContrast = 0x00980901;                /* V4L2_CID_CONTRAST */
constexpr std::uint32_t kCidSaturation = 0x00980902;              /* V4L2_CID_SATURATION */
constexpr std::uint32_t kCidHue = 0x00980903;                     /* V4L2_CID_HUE */
constexpr std::uint32_t kCidAutoGain = 0x00980912;                /* V4L2_CID_AUTOGAIN */
constexpr std::uint32_t kCidHflip = 0x00980914;                   /* V4L2_CID_HFLIP */
constexpr std::uint32_t kCidHueAuto = 0x00980919;                 /* V4L2_CID_HUE_AUTO */
constexpr std::uint32_t kCidSharpness = 0x0098091b;               /* V4L2_CID_SHARPNESS */
constexpr std::uint32_t kCidBacklight = 0x0098091c;               /* V4L2_CID_BACKLIGHT_COMPENSATION */
constexpr std::uint32_t kCidColorFx = 0x0098091f;                 /* V4L2_CID_COLORFX */
constexpr std::uint32_t kCidAutoBrightness = 0x00980920;          /* V4L2_CID_AUTOBRIGHTNESS */
constexpr std::uint32_t kCidFocusAbsolute = 0x009a090a;           /* V4L2_CID_FOCUS_ABSOLUTE */
constexpr std::uint32_t kCidFocusAutoCont = 0x009a090c;           /* V4L2_CID_FOCUS_AUTO (focus_automatic_continuous) */
constexpr std::uint32_t kCidGainCtl = 0x00980913;                 /* V4L2_CID_GAIN (exposure.hpp's kCidGain) */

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

/* 0.6.0 (P3c): one of the camera's other controls, found by enumerating QUERYCTRL (V4L2_CTRL_FLAG_NEXT_CTRL). Only a user- or
 * camera-class control of type integer, boolean, menu or integer menu that is neither disabled, read-only nor write-only, is not one
 * VHS handles itself (the four of the page, the exposure machinery, exposure_auto_priority) and is not a motion or button control
 * (relative, speed, reset, start / stop) is kept; an integer needs a range, a menu at least two entries. */
enum class ExtraKind { Number, Switch, Menu };

struct ExtraCtl {
    std::uint32_t cid = 0;
    ExtraKind kind = ExtraKind::Number;
    std::string name;             /* the driver's name, trimmed (the page uses extra_label()) */
    CtlQuery q;                   /* range, step, default, value, inactive */
    std::vector<MenuEntry> menu;  /* Menu: the entries QUERYMENU lists (names trimmed; an integer menu's names are its numbers) */
    bool operator==(const ExtraCtl &o) const { return cid == o.cid && kind == o.kind && name == o.name && q == o.q && menu == o.menu; }
};

/* The plain words and the cameras.json keys of the V4L2 controls VHS knows (a control it does not know keeps the driver's name and
 * is saved as "cid_0098xxxx"). */
std::string extra_label(const ExtraCtl &c);   /* "Focus", "Brightness", ... or the driver's name trimmed */
std::string extra_key(std::uint32_t cid);     /* "brightness", "focus_absolute", ... or "cid_00981901" */
std::uint32_t extra_cid_of_key(const std::string &key); /* the reverse; 0 for a word that is neither */
/* The automatic switch a manual control follows (focus_absolute: focus_automatic_continuous; gain: gain_automatic; hue: hue_automatic;
 * brightness: brightness_auto); 0 for none. */
std::uint32_t extra_auto_of(std::uint32_t manual_cid);
bool extra_is_auto(std::uint32_t cid);       /* the switch of a pair above */
/* The page's order: the controls of the owner's board I first (Focus, Brightness, Contrast, Saturation, Sharpness, Gain, Backlight
 * compensation), then the other known ones, then the unknown ones by id. */
int extra_rank(std::uint32_t cid);
/* A driver's name trimmed: the spaces at both ends and runs of spaces inside go. */
std::string trim_name(const std::string &s);

struct BasicControls {
    CtlQuery wb_temp;  /* white_balance_temperature (Kelvin) */
    CtlQuery wb_auto;  /* white_balance_automatic (a boolean; 1 = automatic) */
    CtlQuery zoom;     /* zoom_absolute */
    CtlQuery power;    /* power_line_frequency (a menu) */
    std::vector<MenuEntry> power_menu; /* the entries QUERYMENU lists */
    std::vector<ExtraCtl> extra;       /* 0.6.0 (P3c): every other control the page may offer, in id order */
    const ExtraCtl *find_extra(std::uint32_t cid) const
    {
        for (const ExtraCtl &e : extra)
            if (e.cid == cid) return &e;
        return nullptr;
    }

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
        return wb_temp == o.wb_temp && wb_auto == o.wb_auto && zoom == o.zoom && power == o.power && power_menu == o.power_menu &&
               extra == o.extra;
    }
};

/* QUERYCTRL / QUERYMENU / G_CTRL of the three controls (a camera with none gives an empty result), and (0.6.0) the enumeration of
 * the others into `extra`. */
BasicControls query_basic_controls(V4l2Api &api, int fd);
/* "controls: more: focus (auto), brightness 0..255, colour effect (menu)" / "controls: more: none" */
std::string extra_controls_log(const BasicControls &c);
/* S_CTRL; false with errno set when the camera refuses. */
bool write_control(V4l2Api &api, int fd, std::uint32_t cid, int value);
/* "controls: white balance 2300..6500 (auto), zoom 100..400, power line 50 Hz" / "controls: none of white balance, zoom, power line" */
std::string basic_controls_log(const BasicControls &c);

} // namespace vhs
