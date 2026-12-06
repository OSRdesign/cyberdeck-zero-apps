/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the choice between the USB receiver and the Bluetooth GPS (see position_source.hpp).
 */
#include "position_source.hpp"

#include <cstdio>

namespace atlas {

void PositionManager::configure(const Settings &s)
{
    on_ = s.gps;
    mode_ = s.gps_source;
    GpsConfig u;
    u.on = s.gps && s.gps_source != GpsSourceMode::Ble;
    u.port = s.gps_port;
    u.baud = s.gps_baud;
    usb_.configure(u);
    BleConfig b;
    b.on = s.gps && s.gps_source != GpsSourceMode::Usb;
    b.address = s.gps_ble;
    b.name = s.gps_ble_name;
    ble_.configure(b);
    ble_name_or_addr_ = s.gps_ble;
    if (!s.gps) {
        decided_ = false;
        active_ = SourceKind::Usb;
        return;
    }
    if (mode_ == GpsSourceMode::Usb) active_ = SourceKind::Usb;
    else if (mode_ == GpsSourceMode::Ble) active_ = SourceKind::Ble;
    else if (!ble_chosen()) active_ = SourceKind::Usb;
    else if (!decided_) active_ = usb_.state() == GpsLinkState::Locked ? SourceKind::Usb : SourceKind::Ble;
    decided_ = true;
}

void PositionManager::tick(std::int64_t now_ms)
{
    if (!on_) return;
    usb_.tick(now_ms);
    ble_.tick(now_ms);
    for (const Notice &n : ble_.take_notices()) notices_.push_back(n);
    if (mode_ != GpsSourceMode::Auto || !ble_chosen()) return;
    const SourceKind want = usb_.state() == GpsLinkState::Locked ? SourceKind::Usb : SourceKind::Ble;
    if (want != active_) {
        active_ = want;
        notices_.push_back(make_notice(want == SourceKind::Usb ? NoticeKind::UsingUsb : NoticeKind::UsingBluetooth, ""));
    }
}

GpsStatus PositionManager::status(std::int64_t now_ms) const
{
    GpsStatus s = active_ == SourceKind::Ble ? ble_.status(now_ms) : usb_.status(now_ms);
    s.source = active_;
    s.via_auto = mode_ == GpsSourceMode::Auto;
    s.ble_chosen = ble_chosen();
    if (!on_) {
        s.kind = GpsStatus::Kind::Off;
        return s;
    }
    if (active_ == SourceKind::Usb) {
        s.ble.name = ble_.config().name;
        if (mode_ == GpsSourceMode::Auto && ble_chosen() && ble_.link() == BleLink::Live)
            s.also_found = ble_.config().name.empty() ? std::string("Bluetooth GPS") : ble_.config().name;
    }
    return s;
}

std::string PositionManager::source_tag() const
{
    if (active_ == SourceKind::Ble) return "ble";
    if (usb_.port().path.empty()) return "";
    char buf[48];
    if (usb_.port().vid) std::snprintf(buf, sizeof buf, "usb:%04x:%04x", usb_.port().vid, usb_.port().pid);
    else std::snprintf(buf, sizeof buf, "serial:%s", usb_.port().tty.c_str());
    return buf;
}

std::vector<Notice> PositionManager::take_notices()
{
    std::vector<Notice> v;
    v.swap(notices_);
    return v;
}

} // namespace atlas
