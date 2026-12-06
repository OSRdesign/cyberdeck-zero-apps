/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: a Bluetooth GPS that is not one (demonstration mode only: the scenes and screenshots, never on a board). A
 * FakeBle played by a script on the wall clock: DECKATLAS_BLE names the scenario (the position is invented, never a recording):
 *   fix        T114-GPS is paired, connects and sends a 3D fix once a second (a slow walk), battery 95 %
 *   weak       the same with a 2D fix
 *   search     connected, the GPS has no fix yet (status "none")
 *   lastknown  connected, the GPS sends its last known position (status "last known")
 *   connecting the link never comes up (connecting, then "does not answer")
 *   lost       a fix for 3 s, then the GPS goes away for good (reconnecting)
 *   back       a fix, lost at 5 s, back at 11 s
 *   unpaired   the pairing is gone (connect is refused for authentication)
 *   btoff      the adapter is off          nobt   no adapter
 *   lowbat     a fix, battery 18 %         nobat  a fix, the device has no battery
 *   two        a fix, and a second paired GPS "GPS-Puck 7" on the list    cjk  the same with CJK names
 *   empty      nothing paired that sends a position
 *   held       the link is already held (the launcher's auto-connect), a fix
 * Names with a trailing "-late" are the same scenario with the first connect after 1.5 s (used by notices).
 */
#pragma once

#include "fake_ble.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace atlas {
namespace ble {

constexpr const char *kDemoAddress = "AA:BB:CC:00:11:22";

class DemoBle : public IBleGps {
public:
    explicit DemoBle(const std::string &scenario);

    bool start(std::string &why) override;
    void stop() override { fake_.stop(); }
    BleSnapshot snapshot() const override { return fake_.snapshot(); }
    void poll(std::vector<BleEvent> &out) override;
    void connect(const std::string &a) override { fake_.connect(a); }
    void disconnect(const std::string &a) override { fake_.disconnect(a); }
    void open_gatt(const std::string &a) override { fake_.open_gatt(a); }
    void close_gatt() override { fake_.close_gatt(); }

    /* The name the scenario's device has (what the scenes choose in the settings). */
    const std::string &device_name() const { return name_; }
    /* One Location and Speed frame of the invented walk: status 0 none, 1 ok, 3 last known. */
    static Bytes location_frame(int step, int status, bool fix3d, int utc_second);

private:
    std::int64_t ms() const;
    void feed(std::int64_t now);

    FakeBle fake_;
    std::string scenario_, name_;
    std::chrono::steady_clock::time_point t0_;
    bool started_ = false, dropped_ = false, returned_ = false;
    std::int64_t next_feed_ = 0;
    int step_ = 0;
};

} // namespace ble
} // namespace atlas
