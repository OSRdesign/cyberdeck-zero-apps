/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: where the position comes from. PositionManager sits above the two sources, the USB receiver (GpsLink) and the
 * Bluetooth GPS (BleGpsSource), and gives the app what it needs from one place: the status for the chip, the status page and
 * position.state (source=usb:... or source=ble, never an address), and the in-app notices.
 *
 * Position source (Settings): Auto, USB GPS, Bluetooth GPS. In Auto a USB receiver that talks NMEA wins, because it is wired,
 * has no battery and gives the sky plot; the Bluetooth GPS is then listed as "Also found". Auto changes the source only when
 * a USB receiver appears or goes away (never because one fix looks better) and says so in a notice, when a Bluetooth GPS is
 * chosen. USB GPS never touches Bluetooth, Bluetooth GPS never opens a serial port.
 */
#pragma once

#include "ble_source.hpp"
#include "gps_link.hpp"
#include "settings.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

class PositionManager {
public:
    PositionManager(GpsLink &usb, BleGpsSource &ble) : usb_(usb), ble_(ble) {}

    /* The Settings changed: GPS On/Off, the source, the port, the speed, the Bluetooth GPS. */
    void configure(const Settings &s);
    void tick(std::int64_t now_ms);

    SourceKind active() const { return active_; }
    GpsStatus status(std::int64_t now_ms) const;
    /* "usb:1546:01a8", "serial:ttyUSB0", "ble"; "" while no USB port is open. */
    std::string source_tag() const;
    std::vector<Notice> take_notices();
    GpsSourceMode mode() const { return mode_; }
    bool on() const { return on_; }
    bool ble_chosen() const { return !ble_name_or_addr_.empty(); }

private:
    GpsLink &usb_;
    BleGpsSource &ble_;
    bool on_ = false;
    GpsSourceMode mode_ = GpsSourceMode::Auto;
    std::string ble_name_or_addr_;
    SourceKind active_ = SourceKind::Usb;
    bool decided_ = false;
    std::vector<Notice> notices_;
};

} // namespace atlas
