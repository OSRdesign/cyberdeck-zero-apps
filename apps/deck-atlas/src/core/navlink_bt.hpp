/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas, T114 waypoints (0.5.0, phase A): the NavLink transport over BlueZ, as a state machine on an IBleGps (ble_types.hpp).
 * NavlinkBt is a navlink::Transport: the NavLink client writes frames into it and gets the T114's notifications out of it. It is the
 * Bluetooth side of "T114 waypoints" and nothing else; the pure logic lives here so the tests run it against a scripted peer
 * (tests/fake_t114.hpp), and src/ui/atlas_navlink_bt.* builds the real one (BlueZ on a thread of its own).
 *
 * What it does, and what it never does (owner rulings 2026-12-05 and 2026-12-07, docs/decisions.md):
 *   - connects by the remembered address to a T114 the launcher paired. It never pairs, trusts, removes, scans, or powers the adapter
 *     on (IBleGps has no such call). Not paired / not known to BlueZ: NotPaired. The adapter off or no system bus: BluetoothOff.
 *   - THE ONE LINK. A T114 talks to one central at a time, and that central is this deck's BlueZ: the Bluetooth GPS (BleGpsSource, LNS)
 *     and NavLink are two clients of the same bluetoothd, so they share one connection. NavlinkBt finds the device already
 *     connected (the GPS holds it, or the launcher's auto-connect) and uses it as it is, or connects it itself (Device1.Connect) and then
 *     remembers that it did (opened_by_us). On close() it switches the NavLink notifications off and, only for a link it opened
 *     itself and only when keep_link is false, disconnects; a link the GPS or the launcher holds stays. The page that uses NavLink
 *     sets keep_link when the Bluetooth GPS is on for the same device, so a waypoint session never drops the position.
 *     It needs an IBleGps of its own (not the GPS source's): events are consumed by whoever polls them.
 *   - the NavLink characteristics need an encrypted, authenticated link (docs/NAVLINK.md 4.1). If BlueZ refuses the subscription or a
 *     write for that reason the state is NotPaired. A device without the NavLink service (firmware before 0.4) is FirmwareOld.
 *   - another central holding the T114 (a phone with the app) is seen as a connection that does not come up: BlueZ cannot say why
 *     (the T114 stops advertising), so InUse is a guess made only from a "refused" or "busy" error text of Connect. Otherwise
 *     the state is NotConnected, and it tries again every retry_ms (3 s) while the page is open.
 *   - writes go through navlink_put only (no other write exists); notifications are switched off when it ends.
 *
 * Driven by tick(now_ms) from the UI's timer; every call is non-blocking. Not thread safe: one thread (the one that ticks).
 */
#pragma once

#include "ble_types.hpp"
#include "navlink_client.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace atlas {

enum class LinkState {
    NoDevice,        /* no T114 chosen (no address) */
    BluetoothOff,    /* the adapter is off, BlueZ is not running, or there is no system bus */
    NotConnected,    /* the T114 does not answer (off, far, between tries) */
    Connecting,      /* a try is running */
    Connected,       /* the NavLink characteristics are open: ready to send and receive */
    InUse,           /* the T114 refuses another central: another device holds it (a guess, see above) */
    NotPaired,       /* the T114 is not paired (or the link is not authenticated): pair it in Settings > Bluetooth */
    FirmwareOld,     /* the T114 has no NavLink service, or its HELLO says firmware before 0.10.0 */
};
const char *link_state_name(LinkState s);   /* English words for logs and tests (no name, no address) */

struct NavlinkBtTiming {
    std::int64_t first_try_ms = 300;         /* the first try after open() */
    std::int64_t connect_ms = 45000;         /* Device1.Connect has this long */
    std::int64_t resolve_ms = 20000;         /* the services of a connected device */
    std::int64_t open_ms = 15000;            /* open_navlink */
    std::int64_t retry_ms = 3000;            /* between tries */
};

class NavlinkBt : public navlink::Transport {
public:
    explicit NavlinkBt(ble::IBleGps &ble, NavlinkBtTiming timing = NavlinkBtTiming());
    ~NavlinkBt() override;
    NavlinkBt(const NavlinkBt &) = delete;
    NavlinkBt &operator=(const NavlinkBt &) = delete;

    /* Starts connecting to this address (a T114 the launcher paired). "" is NoDevice. keep_link: never disconnect at close(). */
    void open(const std::string &address, bool keep_link, std::int64_t now_ms);
    /* Notifications off; a link opened here is let go (unless keep_link). The state reads NotConnected (NoDevice without an address). */
    void close();
    void tick(std::int64_t now_ms);
    /* The client's HELLO said the firmware is too old: the state becomes FirmwareOld and no more tries are made. */
    void note_firmware_old();

    LinkState state() const { return state_; }
    bool opened_by_us() const { return opened_by_us_; }
    /* The name BlueZ gives the device ("" unknown); the address itself is never shown. */
    std::string device_name() const;

    /* navlink::Transport */
    bool connected() const override { return state_ == LinkState::Connected; }
    int mtu() const override { return mtu_; }
    bool write(const std::uint8_t *d, std::size_t n) override;
    void set_on_data(std::function<void(const std::uint8_t *, std::size_t)> fn) override { on_data_ = std::move(fn); }

    void set_log(std::function<void(const std::string &)> log) { log_ = std::move(log); }

private:
    enum class Phase { Idle, Waiting, Connecting, Resolving, Opening, Live, Done };
    enum class Block { None, Starting, BluetoothOff, NotPaired };

    void handle(const ble::BleEvent &e, std::int64_t now);
    Block blocker(const ble::BleSnapshot &snap) const;
    void begin_try(const ble::BleSnapshot &snap, std::int64_t now);
    void fail(LinkState s, const char *why, std::int64_t now);
    void say(const std::string &s) const { if (log_) log_("navlink: " + s); }
    void set_state(LinkState s);

    ble::IBleGps &ble_;
    NavlinkBtTiming timing_;
    std::string address_;
    bool keep_link_ = false, opened_by_us_ = false, started_ = false, start_failed_ = false;
    Phase phase_ = Phase::Idle;
    LinkState state_ = LinkState::NoDevice;
    std::int64_t phase_since_ = 0, next_try_ = 0;
    bool inuse_guess_ = false;
    bool was_blocked_ = false;   /* the last tick found Bluetooth off or the device not paired: when that clears, try at once */
    int mtu_ = 23;
    std::string name_;
    std::function<void(const std::uint8_t *, std::size_t)> on_data_;
    std::function<void(const std::string &)> log_;
};

} // namespace atlas
