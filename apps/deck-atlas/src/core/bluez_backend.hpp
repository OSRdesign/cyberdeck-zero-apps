/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the real IBleGps, BlueZ over the system D-Bus with sd-bus (libsystemd0), loaded at run time (dlopen), so the
 * app links no new library and needs no change in the shared build; without the library, a system bus or bluetoothd,
 * start() / Ready say why and the app keeps working over USB. Not thread safe: one thread only (BleThread runs it).
 *
 * BlueZ API used (BlueZ 5.82):
 *   ObjectManager.GetManagedObjects, InterfacesAdded / InterfacesRemoved, Properties.PropertiesChanged   (state)
 *   Device1.Connect, Device1.Disconnect                                                                    (the link)
 *   GattCharacteristic1.StartNotify / StopNotify (notifications on and off), ReadValue                    (the data)
 * Nothing else: no agent, no discovery, no pairing, no removal of a device, no adapter setting, no value written to the GPS.
 * One addition (0.5.0, T114 waypoints): GattCharacteristic1.WriteValue, only to the RX characteristic of the NavLink service
 * (navlink_put), after open_navlink found that service and subscribed to its TX characteristic. Nothing else is ever written.
 * The pairing is the launcher's (Settings > Bluetooth). tests/test_package.cpp keeps those D-Bus members out of the sources.
 */
#pragma once

#include "ble_types.hpp"

#include <functional>
#include <memory>

namespace atlas {
namespace ble {

class BluezBackend : public IBleGps {
public:
    BluezBackend();
    ~BluezBackend() override;
    BluezBackend(const BluezBackend &) = delete;
    BluezBackend &operator=(const BluezBackend &) = delete;

    bool start(std::string &why) override;
    void stop() override;
    BleSnapshot snapshot() const override;
    void poll(std::vector<BleEvent> &out) override;
    void connect(const std::string &address) override;
    void disconnect(const std::string &address) override;
    void open_gatt(const std::string &address) override;
    void close_gatt() override;
    void open_navlink(const std::string &address) override;
    void navlink_put(const Bytes &frame) override;
    void close_navlink() override;

    void set_log(std::function<void(const std::string &)> log);

    struct Impl;

private:
    std::unique_ptr<Impl> d_;
};

} // namespace ble
} // namespace atlas
