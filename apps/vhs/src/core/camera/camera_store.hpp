/*
 * SPDX-License-Identifier: MIT
 *
 * VHS 0.4.0 (P2c): the controls each camera keeps, ~/.config/vhs/cameras.json (next to settings.json; VHS_CAMERAS names another
 * file for tests), written atomically and only when something changed, read tolerantly (a missing or damaged file means no
 * entries; a bad value means that key is dropped). Controls are saved per camera and only when the user changed them; they are
 * written to the camera again at every open, because a UVC camera forgets them when it re-enumerates.
 *
 *   { "version": 1,
 *     "cameras": { "a108:2240:SERIAL": { "name": "UGREEN FineCam 1080P CM969",
 *                                        "wb_auto": false, "wb_k": 4600, "zoom": 150, "power": 2, "exposure": 1 } } }
 *
 * The camera's key is its vendor:product plus serial; a camera without a serial is keyed by its by-id name ("by-id:usb-...",
 * the /dev/v4l/by-id link without "-video-indexN"), else by its stable id (identity.hpp). A camera is looked up under all its
 * keys (primary first); an entry found under another key is moved to the primary one at the next save (migration: the entry of
 * a camera that has a serial now, or of the stable id of 0.1.2). Keys VHS does not know are kept, at the top and in an entry.
 * Thread-safe (the capture thread reads at every open). LVGL-free.
 */
#pragma once

#include "camera/controls_model.hpp"
#include "camera/identity.hpp"
#include "scenes/fileops.hpp"
#include "scenes/json.hpp"

#include <mutex>
#include <string>
#include <vector>

namespace vhs {

/* The keys of a camera, the one it is saved under first. by_id_name: the by-id link's name ("usb-UGREEN_...-video-index0"),
 * "" or "video3" when it has none. */
std::vector<std::string> camera_control_keys(const CamIdentity &id, const std::string &by_id_name);
/* The keys of a camera as the chooser lists it (CameraEntry key and path, no full identity): the same list as above for the same camera. */
std::vector<std::string> camera_control_keys_of(const std::string &entry_key, const std::string &entry_path);
/* "usb-X-video-index0" -> "by-id:usb-X"; "" for a name that is not a by-id link. */
std::string by_id_key(const std::string &name);

/* $VHS_CAMERAS, else cameras.json next to the settings file. */
std::string cameras_path(const std::string &settings_file);

class CameraControlsStore {
public:
    explicit CameraControlsStore(FileOps &ops);
    void load(const std::string &path);
    void set_read_only(bool on);
    /* The saved changes of the camera with these keys (any of them); false when it has none. */
    bool get(const std::vector<std::string> &keys, SavedControls &out) const;
    /* The camera's changes; empty = its entry is removed. Written at once when something differs: 1 unchanged, 0 saved (or
     * kept in memory when read-only), -errno. `name` is the camera's name (informational). */
    int set(const std::vector<std::string> &keys, const std::string &name, const SavedControls &s);
    int writes() const;
    bool existed() const;
    /* a load that found a file without "version" or an entry under an alternate key, or a set that moved one */
    int migrations() const;
    std::string path() const;

private:
    void render_locked(std::string &out) const;
    FileOps &ops_;
    mutable std::mutex m_;
    std::string path_;
    json::Value raw_;       /* the whole object as read (unknown keys are written back) */
    bool existed_ = false, read_only_ = false;
    int writes_ = 0, migrations_ = 0;
};

} // namespace vhs
