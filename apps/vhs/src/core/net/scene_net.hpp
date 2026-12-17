/*
 * SPDX-License-Identifier: MIT
 *
 * VHS: the network cameras of the headless scenes (report 066 V8). Everything a network screen shows comes from here, and
 * no socket is opened: the saved cameras live in memory, /info, POST /settings, mDNS and the pairing are answered by
 * functions (NetCamsOptions' seams), and the camera in use is the fake camera under a saved camera's identity.
 *
 *   VHS_FAKE_NET     the saved cameras: "Garden cam:wifi:-52,Porch cam:ap,Workshop cam:off". A camera is name:state[:rssi
 *                    [:temp]]; state wifi (Home Wi-Fi), ap (its own network), off (no answer: Not reachable), refused (401).
 *                    Each gets an id from its name (6 hex digits), a host vhs-cam-<4 of them> and an address 192.168.1.50 +
 *                    its place (the example range of the mockups).
 *   VHS_FAKE_MDNS    the cameras found on the network: "vhs-cam-7f3a,Garden cam"; a saved camera's name finds that camera
 *                    (Saved), any other name a new one (New); "none": nothing (the empty state). Unset: nothing either.
 *   VHS_FAKE_PAIR    how a pairing goes: wait (BOOT never held: the 60 s window runs), paired@ms (the token after ms),
 *                    notpressed@ms (a window of ms), noanswer@ms (no reply, given up after ms), refused (403 lan_only),
 *                    slowdown (429 three times).
 *   VHS_FAKE_NETCAM  the saved camera the fake camera plays: it is preferred at the start, and the finder hands out the fake
 *                    camera under its identity ("net:<id>", product = its name); the fake script's net* steps play its
 *                    link (controller.cpp run_script).
 * LVGL-free. Nothing here prints a token (the fake one is "scene-token").
 */
#pragma once

#include "camera/camera.hpp"
#include "net/net_cams.hpp"

#include <memory>
#include <string>
#include <vector>

namespace vhs {
namespace net {

struct SceneCam {
    std::string name, id, host, address;
    std::string state = "wifi"; /* wifi | ap | off | refused */
    int rssi = -52;
    double temp = 55;
    bool saved = false;         /* a found one: the saved camera of that name */
};

struct SceneNetSpec {
    std::vector<SceneCam> saved;
    std::vector<SceneCam> found;
    std::string pair = "wait";
    int pair_ms = 4000;
    std::string netcam;         /* the saved camera's name the fake camera plays ("" none) */
    bool any() const { return !saved.empty() || !found.empty() || !netcam.empty(); }
};

/* The scenes' variables (see above) into `out`; warnings for what was left out. */
void parse_scene_net(const std::string &saved, const std::string &mdns, const std::string &pair, const std::string &netcam,
                     SceneNetSpec &out, std::string *warn = nullptr);
/* The id of a name (6 hex digits, the same every run). */
std::string scene_cam_id(const std::string &name);
/* What the camera's /info says: its id, name, mode, signal, temperature, the OV3660's sizes and rates (the firmware's
 * k_ov3660_fps table), fps_cap 20, sound at 16 kHz. */
NetInfo scene_cam_info(const SceneCam &c);
/* NetCamsOptions' seams (info, post, browse, pair and its timing) answered from the spec. */
void scene_net_options(const SceneNetSpec &s, NetCamsOptions &o);
/* The saved cameras into the store (kept in memory: the store is made read-only). */
void scene_net_seed(const SceneNetSpec &s, NetCamStore &store);
/* The saved camera of that name ("" none) as "net:<id>". */
std::string scene_net_key(const SceneNetSpec &s, const std::string &name);
const SceneCam *scene_cam_of_key(const SceneNetSpec &s, const std::string &key);

/* The scenes' finder over the composite one (`usb`: the fake camera's own finder, owned by `inner`): a saved network camera
 * preferred is the fake camera under that camera's identity; any other pick is the inner finder's, except a network path
 * (never opened in a scene). */
std::unique_ptr<CameraFinder> make_scene_net_finder(std::unique_ptr<CameraFinder> inner, CameraFinder *usb, const SceneNetSpec &spec,
                                                    NetCams &net);

} // namespace net
} // namespace vhs
