/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the Bluetooth GPS source's state machine (see ble_source.hpp).
 */
#include "ble_source.hpp"

#include <algorithm>

namespace atlas {

using ble::BleEvent;
using ble::BleSnapshot;

Notice make_notice(NoticeKind k, const std::string &name, int battery)
{
    Notice n;
    n.kind = k;
    switch (k) {
    case NoticeKind::Connected: n.text = "Bluetooth GPS connected: " + name; break;
    case NoticeKind::Connecting: n.text = "Connecting to " + name + "."; break;
    case NoticeKind::Lost: n.text = "Bluetooth GPS lost. Trying again."; break;
    case NoticeKind::Back: n.text = "Bluetooth GPS is back."; break;
    case NoticeKind::NotPaired: n.text = name + " is not paired any more."; n.error = true; break;
    case NoticeKind::BtOff: n.text = "Bluetooth is off."; n.error = true; break;
    case NoticeKind::NoAnswer: n.text = name + " does not answer."; n.error = true; break;
    case NoticeKind::BatteryLow: n.text = name + " battery low: " + std::to_string(battery) + " %."; break;
    case NoticeKind::UsingUsb: n.text = "Using USB GPS."; break;
    case NoticeKind::UsingBluetooth: n.text = "Using Bluetooth GPS."; break;
    }
    return n;
}

BleGpsSource::~BleGpsSource() { shutdown(); }

std::int64_t BleGpsSource::backoff_ms(int failures)
{
    static const std::int64_t kSteps[] = {2000, 4000, 8000, 15000, 30000};
    return kSteps[std::min(std::max(failures, 0), 4)];
}

void BleGpsSource::notice(NoticeKind k, int battery)
{
    notices_.push_back(make_notice(k, cfg_.name.empty() ? "Bluetooth GPS" : cfg_.name, battery));
}

std::vector<Notice> BleGpsSource::take_notices()
{
    std::vector<Notice> v;
    v.swap(notices_);
    return v;
}

void BleGpsSource::ensure_started()
{
    if (started_ || start_failed_) return;
    std::string why;
    if (ble_.start(why)) {
        started_ = true;
    } else {
        start_failed_ = true;
        ready_error_ = why;
        say("bluetooth: not available (" + why + ")");
    }
}

void BleGpsSource::release()
{
    if (!started_) return;
    ble_.close_gatt();
    if (opened_by_us_ && ble::valid_address(cfg_.address)) {
        BleSnapshot s = ble_.snapshot();
        const ble::BleDevice *d = s.find(cfg_.address);
        if (d && d->connected) ble_.disconnect(cfg_.address);   /* only a link Atlas opened itself */
    }
    opened_by_us_ = false;
}

void BleGpsSource::shutdown()
{
    if (started_) {
        release();
        ble_.stop();
        started_ = false;
    }
    phase_ = Phase::Idle;
}

void BleGpsSource::configure(const BleConfig &cfg)
{
    if (cfg == cfg_) return;
    const bool same_device = cfg.address == cfg_.address;
    if (!same_device || !cfg.on) release();
    const bool name_only = same_device && cfg.on == cfg_.on;
    cfg_ = cfg;
    if (name_only) return;
    if (!same_device) {
        tracker_.reset();
        battery_ = -1;
        firmware_.clear();
        had_link_ = false;
    }
    phase_ = Phase::Idle;
    block_ = Block::None;
    block_noticed_ = Block::None;
    fails_ = 0;
    bond_lost_ = no_answer_ = no_answer_noticed_ = false;
    say(cfg_.on ? "ble: " + (cfg_.address.empty() ? std::string("no device chosen") : "device chosen") : std::string("ble: off"));
}

BleGpsSource::Block BleGpsSource::blocker(const BleSnapshot &snap) const
{
    if (start_failed_ || !snap.started) return Block::NoBt;
    if (!snap.ready) return ready_event_ && !ready_ok_ ? Block::NoBt : Block::Starting;
    if (!snap.powered) return Block::BtOff;
    const ble::BleDevice *d = snap.find(cfg_.address);
    if (!d || !d->paired) return Block::NotPaired;
    if (d->connected && d->services_resolved && !d->lns && phase_ != Phase::Live && phase_ != Phase::Opening) return Block::NoService;
    return Block::None;
}

void BleGpsSource::enter_live(std::int64_t now)
{
    phase_ = Phase::Live;
    phase_since_ = live_since_ = now;
    fails_ = 0;
    no_answer_ = no_answer_noticed_ = false;
    battery_noticed_ = false;
    notice(had_link_ ? NoticeKind::Back : NoticeKind::Connected);
    had_link_ = true;
    say("ble: subscribed, position notifications on");
}

void BleGpsSource::fail(const char *why, std::int64_t now)
{
    say(std::string("ble: try failed (") + why + ")");
    ble_.close_gatt();
    next_try_ = now + backoff_ms(fails_);
    ++fails_;
    phase_ = Phase::Backoff;
    phase_since_ = now;
}

void BleGpsSource::drop(const char *why, std::int64_t now)
{
    const bool was_live = phase_ == Phase::Live;
    say(std::string("ble: link lost (") + why + ")");
    ble_.close_gatt();
    if (was_live) {
        notice(NoticeKind::Lost);
        attempt_since_ = now;
        no_answer_ = no_answer_noticed_ = false;
    }
    fails_ = 0;
    next_try_ = now + backoff_ms(0);
    phase_ = Phase::Backoff;
    phase_since_ = now;
}

void BleGpsSource::begin_try(const BleSnapshot &snap, std::int64_t now)
{
    const ble::BleDevice *d = snap.find(cfg_.address);
    if (!d) return;
    phase_since_ = now;
    if (d->connected) {
        phase_ = Phase::Resolving;   /* held already (the launcher's auto-connect): shared, not ours */
        return;
    }
    opened_by_us_ = true;
    ble_.connect(cfg_.address);
    phase_ = Phase::Connecting;
    say("ble: connecting");
}

void BleGpsSource::handle(const BleEvent &e, std::int64_t now)
{
    using K = BleEvent::Kind;
    switch (e.kind) {
    case K::Ready:
        ready_event_ = true;
        ready_ok_ = e.ok;
        if (!e.ok) ready_error_ = e.error;
        break;
    case K::DeviceRemoved:
        if (e.address == cfg_.address) {
            bond_lost_ = true;
            if (phase_ != Phase::Idle && phase_ != Phase::WaitFirst) drop("the device was removed", now);
        }
        break;
    case K::DeviceUpdated:
        if (e.address == cfg_.address && e.dev.paired && bond_lost_ && !e.dev.connected) {
            bond_lost_ = false;       /* paired again in the launcher */
            fails_ = 0;
            next_try_ = now;
            if (phase_ == Phase::Backoff) phase_ = Phase::Backoff;
        }
        if (e.address == cfg_.address && !e.dev.connected && (phase_ == Phase::Live || phase_ == Phase::Opening))
            drop("disconnected", now);
        break;
    case K::ConnectionChanged:
        if (e.address == cfg_.address && !e.ok && (phase_ == Phase::Live || phase_ == Phase::Opening)) drop("disconnected", now);
        break;
    case K::AdapterPowered:
        if (e.ok && phase_ == Phase::Backoff) next_try_ = now;   /* Bluetooth is back: try at once */
        break;
    case K::ConnectResult:
        if (e.address != cfg_.address || phase_ != Phase::Connecting) break;
        if (e.ok || e.error.find("AlreadyConnected") != std::string::npos) {
            phase_ = Phase::Resolving;
            phase_since_ = now;
        } else if (e.error.find("Authentication") != std::string::npos || e.error.find("DoesNotExist") != std::string::npos ||
                   e.error.find("KeyMissing") != std::string::npos) {
            bond_lost_ = true;
            fail("authentication refused: the pairing is gone", now);
            next_try_ = now + backoff_ms(4);   /* every 30 s, until it is paired again */
        } else {
            fail(e.error.c_str(), now);
        }
        break;
    case K::GattResult:
        if (phase_ != Phase::Opening) break;
        if (e.ok) enter_live(now);
        else if (e.missing) {
            ble_.close_gatt();
            phase_ = Phase::Backoff;
            next_try_ = now + backoff_ms(4);
            block_ = Block::NoService;
            say("ble: the device has no Location and Navigation service");
        } else {
            fail(e.error.c_str(), now);
        }
        break;
    case K::Notify:
        if (phase_ != Phase::Live && phase_ != Phase::Opening) break;
        if (e.chr == lns::kCharLocationSpeed) {
            tracker_.on_location_speed(e.data.data(), e.data.size(), now);
            if (phase_ == Phase::Opening) enter_live(now);
        } else if (e.chr == lns::kCharPositionQuality) {
            tracker_.on_position_quality(e.data.data(), e.data.size(), now);
        } else if (e.chr == lns::kCharBatteryLevel) {
            int p = 0;
            if (lns::decode_battery(e.data.data(), e.data.size(), p)) battery_ = p;
        }
        break;
    case K::ReadResult:
        if (!e.ok) break;
        if (e.chr == lns::kCharBatteryLevel) {
            int p = 0;
            if (lns::decode_battery(e.data.data(), e.data.size(), p)) battery_ = p;
        } else if (e.chr == lns::kCharSoftwareRev) {
            firmware_ = lns::decode_text(e.data.data(), e.data.size());
        }
        break;
    case K::ServicesResolved: break;   /* read from the snapshot */
    case K::NotifyClosed:
        if (phase_ == Phase::Live || phase_ == Phase::Opening) drop("notifications closed", now);
        break;
    case K::NavlinkOpen:      /* NavLink (T114 waypoints) runs on a backend of its own: these never reach the GPS */
    case K::NavlinkData:
    case K::NavlinkWritten:
    case K::NavlinkClosed: break;
    }
    if (battery_ >= 0 && battery_ <= kBatteryLowPercent && !battery_noticed_ && phase_ == Phase::Live) {
        battery_noticed_ = true;
        notice(NoticeKind::BatteryLow, battery_);
    }
}

void BleGpsSource::tick(std::int64_t now)
{
    if (!cfg_.on || !ble::valid_address(cfg_.address)) {
        if (phase_ != Phase::Idle) {
            release();
            phase_ = Phase::Idle;
        }
        return;
    }
    ensure_started();
    std::vector<BleEvent> events;
    if (started_) ble_.poll(events);
    for (const BleEvent &e : events) handle(e, now);

    const BleSnapshot snap = started_ ? ble_.snapshot() : BleSnapshot();
    Block b = blocker(snap);
    if (block_ == Block::NoService && b == Block::None) b = Block::NoService;   /* a device without the service: re-checked by the retry */
    if (bond_lost_ && b == Block::None) b = Block::NotPaired;
    const bool was_blocked = block_ != Block::None && block_ != Block::Starting;
    const bool was_starting = block_ == Block::Starting;
    if (b != Block::None && b != Block::Starting && b != block_noticed_) {
        block_noticed_ = b;
        if (b == Block::NotPaired) notice(NoticeKind::NotPaired);
        else if (b == Block::BtOff) notice(NoticeKind::BtOff);
    }
    if (b == Block::None) block_noticed_ = Block::None;
    const bool tries_allowed = b == Block::None || (b == Block::NotPaired && bond_lost_ && snap.ready && snap.powered && snap.find(cfg_.address)) ||
                               (b == Block::NoService && snap.ready && snap.powered);
    block_ = b;
    if (b != Block::None && !tries_allowed) {
        if (phase_ == Phase::Live || phase_ == Phase::Opening || phase_ == Phase::Connecting || phase_ == Phase::Resolving) drop("blocked", now);
        if (phase_ == Phase::Backoff) next_try_ = std::max(next_try_, now);
        if (phase_ == Phase::Idle) {
            phase_ = Phase::WaitFirst;
            first_at_ = now + timing_.first_try_ms;
            attempt_since_ = now;
        }
        return;
    }
    if (was_starting && b == Block::None && phase_ == Phase::WaitFirst) {   /* BlueZ answered: the one try, a moment from now */
        first_at_ = now + timing_.first_try_ms;
        attempt_since_ = now;
    }
    if (was_blocked && b == Block::None) {   /* the way is clear again (Bluetooth on, paired again): try at once */
        fails_ = 0;
        attempt_since_ = now;
        no_answer_ = no_answer_noticed_ = false;
        if (phase_ == Phase::Backoff || phase_ == Phase::WaitFirst) next_try_ = first_at_ = now;
    }

    switch (phase_) {
    case Phase::Idle:
        phase_ = Phase::WaitFirst;
        first_at_ = now + timing_.first_try_ms;
        attempt_since_ = now;
        break;
    case Phase::WaitFirst:
        if (now >= first_at_) {
            if (b == Block::None || tries_allowed) begin_try(snap, now);
        }
        break;
    case Phase::Backoff:
        if (now >= next_try_) {
            if (b == Block::NoService) block_ = Block::None;   /* ask again */
            begin_try(snap, now);
        }
        break;
    case Phase::Connecting:
        if (now - phase_since_ >= timing_.connect_ms) fail("connect timed out", now);
        break;
    case Phase::Resolving: {
        const ble::BleDevice *d = snap.find(cfg_.address);
        if (!d || !d->connected) {
            if (now - phase_since_ >= 1500) fail("the link went away", now);
        } else if (d->services_resolved) {
            ble_.open_gatt(cfg_.address);
            phase_ = Phase::Opening;
            phase_since_ = now;
        } else if (now - phase_since_ >= timing_.resolve_ms) {
            fail("services not resolved", now);
        }
        break;
    }
    case Phase::Opening:
        if (now - phase_since_ >= timing_.gatt_ms) fail("subscribing timed out", now);
        break;
    case Phase::Live: {
        const std::int64_t last = std::max(live_since_, tracker_.last_notify_ms());
        if (now - last >= timing_.lost_ms) drop("no position for 10 s", now);
        break;
    }
    }
    if (phase_ != Phase::Live && !no_answer_ && now - attempt_since_ >= timing_.no_answer_ms && b == Block::None) {
        no_answer_ = true;
        if (!no_answer_noticed_) {
            no_answer_noticed_ = true;
            notice(NoticeKind::NoAnswer);
        }
    }
}

BleLink BleGpsSource::link() const
{
    if (!cfg_.on || !ble::valid_address(cfg_.address)) return BleLink::None;
    switch (block_) {
    case Block::NoBt: return BleLink::NoBt;
    case Block::BtOff: return BleLink::BtOff;
    case Block::NotPaired: return BleLink::NotPaired;
    case Block::NoService: return BleLink::NoService;
    case Block::Starting: return BleLink::Connecting;
    case Block::None: break;
    }
    if (phase_ == Phase::Live) return BleLink::Live;
    if (no_answer_) return BleLink::NoAnswer;
    if (had_link_ && (phase_ == Phase::Backoff || phase_ == Phase::Connecting || phase_ == Phase::Resolving || phase_ == Phase::Opening))
        return BleLink::Lost;
    if (phase_ == Phase::Opening || phase_ == Phase::Resolving) return BleLink::Subscribing;
    return BleLink::Connecting;
}

GpsStatus BleGpsSource::status(std::int64_t now_ms) const
{
    GpsStatus s;
    s.source = SourceKind::Ble;
    s.ble.link = link();
    s.ble.name = cfg_.name;
    s.ble.battery = battery_;
    s.ble.updates_per_s = tracker_.rate(now_ms);
    s.ble.last_data_ms = tracker_.last_notify_ms();
    s.ble.had_link = had_link_;
    if (!cfg_.on) return s;                       /* kind Off */
    const Fix &f = tracker_.fix();
    switch (s.ble.link) {
    case BleLink::Live:
        s.receiver_alive = true;
        if (f.kind == 0) {
            s.kind = GpsStatus::Kind::Searching;
        } else {
            s.kind = f.kind == 3 ? GpsStatus::Kind::Fix3D : GpsStatus::Kind::Fix2D;
            s.fix = f;
            s.age_ms = std::max<std::int64_t>(0, now_ms - f.fix_ms);
            s.stale = s.age_ms > kStaleMs;
        }
        break;
    case BleLink::Lost:
        if (f.kind != 0) {
            s.kind = f.kind == 3 ? GpsStatus::Kind::Fix3D : GpsStatus::Kind::Fix2D;
            s.fix = f;
            s.age_ms = std::max<std::int64_t>(0, now_ms - f.fix_ms);
            s.stale = true;                       /* the link is down: a hollow dot at the last fix */
        } else {
            s.kind = GpsStatus::Kind::Searching;
        }
        break;
    case BleLink::Connecting:
    case BleLink::Subscribing:
        s.kind = GpsStatus::Kind::Searching;
        break;
    default: s.kind = GpsStatus::Kind::NoDevice; break;   /* none chosen, not paired, off, none, no answer: no dot */
    }
    s.dop.hdop = f.hdop;
    return s;
}

} // namespace atlas
