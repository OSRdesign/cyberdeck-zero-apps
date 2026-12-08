/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the NavLink transport over BlueZ. See navlink_bt.hpp.
 */
#include "navlink_bt.hpp"

#include <algorithm>
#include <cctype>

namespace atlas {

const char *link_state_name(LinkState s)
{
    switch (s) {
    case LinkState::NoDevice: return "no device";
    case LinkState::BluetoothOff: return "bluetooth off";
    case LinkState::NotConnected: return "not connected";
    case LinkState::Connecting: return "connecting";
    case LinkState::Connected: return "connected";
    case LinkState::InUse: return "in use";
    case LinkState::NotPaired: return "not paired";
    case LinkState::FirmwareOld: return "firmware too old";
    }
    return "?";
}

namespace {

bool looks_in_use(const std::string &err)
{
    std::string e = err;
    for (char &c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e.find("refused") != std::string::npos || e.find("busy") != std::string::npos;
}

} // namespace

NavlinkBt::NavlinkBt(ble::IBleGps &ble, NavlinkBtTiming timing) : ble_(ble), timing_(timing) {}

NavlinkBt::~NavlinkBt() { close(); }

void NavlinkBt::set_state(LinkState s)
{
    if (s == state_) return;
    state_ = s;
    say(std::string("state ") + link_state_name(s));
}

void NavlinkBt::open(const std::string &address, bool keep_link, std::int64_t now)
{
    close();
    address_ = address;
    keep_link_ = keep_link;
    opened_by_us_ = false;
    inuse_guess_ = false;
    was_blocked_ = false;
    mtu_ = 23;
    name_.clear();
    if (address_.empty()) {
        phase_ = Phase::Idle;
        set_state(LinkState::NoDevice);
        return;
    }
    if (!started_ && !start_failed_) {
        std::string why;
        if (ble_.start(why)) started_ = true;
        else {
            start_failed_ = true;
            say("no Bluetooth: " + why);
        }
    }
    phase_ = Phase::Waiting;
    next_try_ = now + timing_.first_try_ms;
    phase_since_ = now;
    set_state(start_failed_ ? LinkState::BluetoothOff : LinkState::Connecting);
}

void NavlinkBt::close()
{
    if (phase_ == Phase::Idle && address_.empty()) return;
    ble_.close_navlink();
    if (opened_by_us_ && !keep_link_ && !address_.empty()) ble_.disconnect(address_);
    opened_by_us_ = false;
    phase_ = Phase::Idle;
    set_state(address_.empty() ? LinkState::NoDevice : LinkState::NotConnected);
    address_.clear();   /* nothing to tick any more; open() sets it again */
}

std::string NavlinkBt::device_name() const { return name_; }

bool NavlinkBt::write(const std::uint8_t *d, std::size_t n)
{
    if (state_ != LinkState::Connected || n == 0) return false;
    ble_.navlink_put(ble::Bytes(d, d + n));
    return true;
}

void NavlinkBt::note_firmware_old()
{
    if (phase_ == Phase::Idle) return;
    ble_.close_navlink();
    phase_ = Phase::Done;
    set_state(LinkState::FirmwareOld);
}

NavlinkBt::Block NavlinkBt::blocker(const ble::BleSnapshot &snap) const
{
    if (start_failed_) return Block::BluetoothOff;
    if (!snap.started) return snap.error.empty() ? Block::Starting : Block::BluetoothOff;   /* a worker thread has not looked yet, or it could not start */
    if (!snap.ready) return snap.error.empty() ? Block::Starting : Block::BluetoothOff;
    if (!snap.powered) return Block::BluetoothOff;
    const ble::BleDevice *d = snap.find(address_);
    if (!d || !d->paired) return Block::NotPaired;
    return Block::None;
}

void NavlinkBt::fail(LinkState s, const char *why, std::int64_t now)
{
    say(std::string("try failed (") + why + ")");
    ble_.close_navlink();
    set_state(s);
    phase_ = Phase::Waiting;
    next_try_ = now + timing_.retry_ms;
    phase_since_ = now;
}

void NavlinkBt::begin_try(const ble::BleSnapshot &snap, std::int64_t now)
{
    const ble::BleDevice *d = snap.find(address_);
    if (!d) return;
    inuse_guess_ = false;
    phase_since_ = now;
    set_state(LinkState::Connecting);
    if (!d->connected) {
        opened_by_us_ = true;   /* the link is ours to let go of */
        ble_.connect(address_);
        phase_ = Phase::Connecting;
    } else if (d->services_resolved) {
        ble_.open_navlink(address_);
        phase_ = Phase::Opening;
    } else {
        phase_ = Phase::Resolving;
    }
}

void NavlinkBt::handle(const ble::BleEvent &e, std::int64_t now)
{
    using K = ble::BleEvent::Kind;
    switch (e.kind) {
    case K::ConnectResult:
        if (e.address != address_ || phase_ != Phase::Connecting) break;
        if (!e.ok) {
            inuse_guess_ = looks_in_use(e.error);
            fail(inuse_guess_ ? LinkState::InUse : LinkState::NotConnected, "connect failed", now);
        } else {
            phase_ = Phase::Resolving;
            phase_since_ = now;
        }
        break;
    case K::ConnectionChanged:
        if (e.address != address_ || e.ok) break;
        if (phase_ == Phase::Resolving || phase_ == Phase::Opening || phase_ == Phase::Live) fail(LinkState::NotConnected, "link lost", now);
        break;
    case K::NavlinkOpen:
        if (phase_ != Phase::Opening) break;
        if (e.ok) {
            phase_ = Phase::Live;
            phase_since_ = now;
            mtu_ = e.mtu >= 23 ? e.mtu : 23;
            set_state(LinkState::Connected);
        } else if (e.missing) {
            phase_ = Phase::Done;
            set_state(LinkState::FirmwareOld);
        } else if (e.denied) {
            fail(LinkState::NotPaired, "not authenticated", now);
        } else {
            fail(LinkState::NotConnected, "open failed", now);
        }
        break;
    case K::NavlinkData:
        if (phase_ == Phase::Live && on_data_ && !e.data.empty()) on_data_(e.data.data(), e.data.size());
        break;
    case K::NavlinkWritten:
        if (!e.ok && phase_ == Phase::Live) fail(e.denied ? LinkState::NotPaired : LinkState::NotConnected, "write failed", now);
        break;
    case K::NavlinkClosed:
        if (phase_ == Phase::Live || phase_ == Phase::Opening) fail(LinkState::NotConnected, "notifications stopped", now);
        break;
    default: break;
    }
}

void NavlinkBt::tick(std::int64_t now)
{
    if (phase_ == Phase::Idle || address_.empty()) return;
    std::vector<ble::BleEvent> events;
    ble_.poll(events);
    for (const ble::BleEvent &e : events) {
        if (phase_ == Phase::Idle) break;
        handle(e, now);
    }
    if (phase_ == Phase::Idle || phase_ == Phase::Done) return;

    const ble::BleSnapshot snap = ble_.snapshot();
    const ble::BleDevice *dev = snap.find(address_);
    if (dev && !dev->name.empty()) name_ = dev->name;

    const Block b = blocker(snap);
    if (b != Block::None) {
        if (phase_ != Phase::Waiting) {
            ble_.close_navlink();
            phase_ = Phase::Waiting;
        }
        if (b == Block::Starting) {
            set_state(LinkState::Connecting);
            next_try_ = std::max(next_try_, now);
        } else {
            set_state(b == Block::BluetoothOff ? LinkState::BluetoothOff : LinkState::NotPaired);
            was_blocked_ = true;   /* when the way clears, try at once, not a retry period later */
        }
        return;
    }
    if (was_blocked_) {
        was_blocked_ = false;
        if (phase_ == Phase::Waiting) next_try_ = now;
    }

    switch (phase_) {
    case Phase::Waiting:
        if (now >= next_try_) begin_try(snap, now);
        break;
    case Phase::Connecting:
        if (dev && dev->connected && dev->services_resolved) {
            ble_.open_navlink(address_);
            phase_ = Phase::Opening;
            phase_since_ = now;
        } else if (now - phase_since_ >= timing_.connect_ms) {
            fail(LinkState::NotConnected, "connect timed out", now);
        }
        break;
    case Phase::Resolving:
        if (!dev || !dev->connected) {
            fail(LinkState::NotConnected, "link lost", now);
        } else if (dev->services_resolved) {
            ble_.open_navlink(address_);
            phase_ = Phase::Opening;
            phase_since_ = now;
        } else if (now - phase_since_ >= timing_.resolve_ms) {
            fail(LinkState::NotConnected, "services not resolved", now);
        }
        break;
    case Phase::Opening:
        if (now - phase_since_ >= timing_.open_ms) fail(LinkState::NotConnected, "open timed out", now);
        break;
    case Phase::Live:
        if (!dev || !dev->connected) fail(LinkState::NotConnected, "link lost", now);
        break;
    case Phase::Idle:
    case Phase::Done: break;
    }
}

} // namespace atlas
