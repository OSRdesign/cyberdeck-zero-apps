/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the real NavLink Bluetooth session (see atlas_navlink_bt.hpp).
 */
#include "atlas_navlink_bt.hpp"

#include "atlas_util.hpp"
#include "ble_thread.hpp"
#include "bluez_backend.hpp"

namespace atlasui {

NavlinkSession::NavlinkSession()
{
    auto real = std::make_unique<atlas::ble::BluezBackend>();
    real->set_log([](const std::string &s) { log_line("%s", s.c_str()); });
    backend_ = std::make_unique<atlas::ble::BleThread>(std::move(real));
    bt_ = std::make_unique<atlas::NavlinkBt>(*backend_);
    bt_->set_log([](const std::string &s) { log_line("%s", s.c_str()); });
}

NavlinkSession::NavlinkSession(std::unique_ptr<atlas::ble::IBleGps> backend) : backend_(std::move(backend))
{
    bt_ = std::make_unique<atlas::NavlinkBt>(*backend_);
}

NavlinkSession::~NavlinkSession()
{
    bt_.reset();   /* notifications off, a link opened here let go (unless kept); then the worker drains and stops */
    backend_.reset();
}

} // namespace atlasui
