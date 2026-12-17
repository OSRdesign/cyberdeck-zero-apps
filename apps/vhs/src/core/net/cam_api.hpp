/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network camera's answers that NetCamera turns into V4L2 facts (report 066 4.3, 7.1 and 7.4, task V3): GET /info
 * (the sizes and their rates become the MJPEG mode list) and GET / POST /controls (the picture controls become V4L2
 * controls). Pure and LVGL-free; the firmware's JSON is vhs-netcam's http.c and core/controls.c (firmware 0.1.0).
 *
 * Sizes. /info lists {"name","w","h","fps_max"} (fps_max null: not measured). A size's rates, whole frames a second,
 * highest first: its top rate (fps_max rounded, at most the camera's fps_cap when it has one; fps_cap when fps_max is
 * null; at least 1), then those of 30, 25, 20, 15, 10, 5 below it. The list is largest size first, as a UVC camera lists.
 *
 * Controls (7.4). The firmware publishes each control as {"id","name","kind","min","max","step","default","value",
 * "menu"?}; kinds number, switch, menu. Each known id has its V4L2 id; the OV3660's lesser ones are not listed (firmware
 * defaults); an id the firmware adds later gets a private id 0x00981a00..0x00981aff (from its name, the first free one
 * in name order) and keeps its own name. The automatic exposure switch is V4L2's auto_exposure menu (Manual Mode 1,
 * Aperture Priority 3), so the Exposure row's stops work; the value a switch governs is inactive while it is on.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "camera/camera.hpp"

namespace vhs {
namespace net {

struct NetSize {
    std::string name; /* "XGA" */
    int w = 0, h = 0;
    double fps_max = 0; /* 0: not measured */
};

struct NetInfo {
    std::string id, name, fw, sensor, boot_id, mode, ip, host;
    int proto = 0;
    std::vector<NetSize> sizes;
    std::string def_size;
    int def_quality = -1, fps_cap = -1, video_bias_us = 0;
    bool audio = false;
    int audio_rate = 0;
    int rssi = 0;         /* V4: dBm (negative); 0 = none (the camera's own network has no station signal) */
    double temp = -1000;  /* V4: the chip's temperature, C; -1000 = none */
};
/* False when the text is not an object with an id and at least one usable size. */
bool parse_info(const std::string &json, NetInfo &out);

/* A size's rates (see above), highest first. */
std::vector<int> size_rates(const NetSize &s, int fps_cap);
/* The MJPEG modes of /info, largest first. */
std::vector<CamMode> info_modes(const NetInfo &info);
/* The firmware's name of a listed size ("" when it lists no such size). */
std::string size_name_of(const NetInfo &info, int w, int h);

/* ---- controls ----------------------------------------------------------------------------------------------- */

constexpr std::uint32_t kNetPrivateCidBase = 0x00981a00;

struct NetControl {
    std::string key;           /* the firmware's id, "brightness" */
    std::string name;          /* its label, "Brightness" */
    std::string kind;          /* "number", "switch", "menu" */
    std::uint32_t cid = 0;     /* the V4L2 id */
    std::uint32_t type = 0;    /* V4L2_CTRL_TYPE_INTEGER, BOOLEAN or MENU */
    int min = 0, max = 0, step = 1, def = 0, value = 0; /* in V4L2 values */
    std::vector<std::string> menu; /* MENU: the entry of each value from min (auto_exposure: index 1 and 3 only) */
    std::uint32_t auto_cid = 0;    /* inactive while that control is on */
    int auto_on = 0;               /* ... holds this value */
};

/* The V4L2 id of a firmware control id: 0 for the ones VHS does not list, kNetPrivateCidBase for an unknown one (the
 * caller assigns the private id). */
std::uint32_t known_control_cid(const std::string &key);
/* Parses GET /controls' answer ({"sensor":..,"controls":[...]}) into V4L2 controls, ascending by V4L2 id. False when it
 * is not that object. */
bool parse_controls(const std::string &json, std::vector<NetControl> &out);
/* The firmware value of a V4L2 value (auto_exposure 1 -> 0, 3 -> 1); false when the camera cannot take it (EINVAL / ERANGE
 * for the caller: `range` true when it is only out of range). */
bool to_firmware_value(const NetControl &c, int v4l2_value, int &fw, bool &range);
/* The POST /controls body for one control: {"brightness":2}. */
std::string controls_body(const std::string &key, int fw_value);
/* True when the control is greyed now (its switch on), given the list. */
bool control_inactive(const NetControl &c, const std::vector<NetControl> &all);

} // namespace net
} // namespace vhs
