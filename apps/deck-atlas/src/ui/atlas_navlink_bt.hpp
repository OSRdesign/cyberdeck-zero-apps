/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the Bluetooth side of NavLink as the pages will use it. NavlinkSession owns what a
 * session needs: a BlueZ backend on a worker thread of its own (never the Bluetooth GPS's: two sd-bus connections to the same
 * bluetoothd, so they share the T114's one link and never take each other's events) and the NavlinkBt transport on it. Phase B's
 * pages tick bt() from the UI timer and hand it to a navlink::Client. All the logic is in src/core/navlink_bt.*, unit tested.
 * No LVGL here: the same file compiles for the host harness, arm64 and amd64.
 */
#pragma once

#include "navlink_bt.hpp"

#include <memory>

namespace atlasui {

class NavlinkSession {
public:
    /* The real BlueZ (sd-bus loaded at run time, as the GPS does). Nothing starts until bt().open(). */
    NavlinkSession();
    /* Any backend: the scenes' and the tests' scripted peer. */
    explicit NavlinkSession(std::unique_ptr<atlas::ble::IBleGps> backend);
    ~NavlinkSession();
    NavlinkSession(const NavlinkSession &) = delete;
    NavlinkSession &operator=(const NavlinkSession &) = delete;

    atlas::NavlinkBt &bt() { return *bt_; }

private:
    std::unique_ptr<atlas::ble::IBleGps> backend_;   /* declared first: destroyed last, after bt_ let go of the link */
    std::unique_ptr<atlas::NavlinkBt> bt_;
};

} // namespace atlasui
