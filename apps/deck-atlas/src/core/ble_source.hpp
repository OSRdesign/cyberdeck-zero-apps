/*
 * SPDX-License-Identifier: MIT
 *
 * Deck Atlas: the Bluetooth GPS as a position source. BleGpsSource is the state machine over an IBleGps (ble_types.hpp) and
 * the LNS decoder (lns.hpp). Driven by tick(now_ms) from the app's 100 ms LVGL timer: every call is non-blocking and does
 * nothing at all while the GPS is off or no device is chosen.
 *
 * What it does (owner rulings of 2026-12-05, docs/decisions.md):
 *  - connects by the remembered address to a device the launcher paired; it never pairs, trusts, removes, scans or powers
 *    the adapter on. A link bluetoothd already holds (the launcher's auto-connect) is shared as it is.
 *  - one try after the first screen (first_try_ms), then 2, 4, 8, 15, 30 s apart, then every 30 s; after 60 s without an
 *    answer the state reads "does not answer" (one notice), the tries go on.
 *  - subscribes to the position (and quality, battery) notifications; no position for 5 s: the fix is stale; none for 10 s
 *    with the link up: the link is treated as lost and opened again.
 *  - lets go (Device1.Disconnect) of a link it opened itself only; a link that was already held stays.
 *
 * States of link(): None (off, or no device chosen), Starting, Connecting, Subscribing, Live, Lost (reconnecting), NotPaired,
 * BtOff, NoBt, NoAnswer, NoService.
 */
#pragma once

#include "ble_types.hpp"
#include "gps_fix.hpp"
#include "lns.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace atlas {

struct BleConfig {
    bool on = false;
    std::string address;     /* the remembered device ("" none) */
    std::string name;        /* its name as chosen, for the words */
    bool operator==(const BleConfig &o) const { return on == o.on && address == o.address && name == o.name; }
    bool operator!=(const BleConfig &o) const { return !(*this == o); }
};

struct BleTiming {
    std::int64_t first_try_ms = 800;       /* the one try after the first screen */
    std::int64_t connect_ms = 45000;       /* Device1.Connect has this long */
    std::int64_t resolve_ms = 20000;       /* the services of a connected device */
    std::int64_t gatt_ms = 15000;          /* open_gatt */
    std::int64_t lost_ms = 10000;          /* no position for this long with the link up: lost */
    std::int64_t no_answer_ms = 60000;     /* tries this long without an answer: "does not answer" */
};

enum class NoticeKind { Connected, Connecting, Lost, Back, NotPaired, BtOff, NoAnswer, BatteryLow, UsingUsb, UsingBluetooth };

/* A small in-app notice (4 s, no sound). The words are the canvas' (docs/decisions.md). */
struct Notice {
    NoticeKind kind = NoticeKind::Connected;
    std::string text;
    bool error = false;      /* drawn in the amber/red tone */
};
Notice make_notice(NoticeKind k, const std::string &name, int battery = -1);

constexpr int kBatteryLowPercent = 20;

class BleGpsSource {
public:
    explicit BleGpsSource(ble::IBleGps &ble, BleTiming timing = BleTiming()) : ble_(ble), timing_(timing) {}
    ~BleGpsSource();
    BleGpsSource(const BleGpsSource &) = delete;
    BleGpsSource &operator=(const BleGpsSource &) = delete;

    /* A new setting (no change: nothing happens). A device change or Off lets go of the old link (if Atlas opened it) at once. */
    void configure(const BleConfig &cfg);
    const BleConfig &config() const { return cfg_; }
    void tick(std::int64_t now_ms);
    /* Lets go of what Atlas opened and stops the backend (the app leaves). */
    void shutdown();

    /* Opens the bus without a device chosen (the choose page lists the paired devices). */
    void ensure_started();
    ble::BleSnapshot snapshot() const { return ble_.snapshot(); }

    BleLink link() const;
    GpsStatus status(std::int64_t now_ms) const;
    std::vector<Notice> take_notices();
    bool opened_by_us() const { return opened_by_us_; }
    const lns::LnsTracker &tracker() const { return tracker_; }
    const std::string &firmware() const { return firmware_; }

    /* The pause after the n-th failure in a row (0-based): 2, 4, 8, 15, 30, 30... s. */
    static std::int64_t backoff_ms(int failures);

    void set_log(void (*fn)(void *, const std::string &), void *user) { log_ = fn; log_user_ = user; }

private:
    enum class Phase { Idle, WaitFirst, Backoff, Connecting, Resolving, Opening, Live };
    enum class Block { None, Starting, NoBt, BtOff, NotPaired, NoService };

    void handle(const ble::BleEvent &e, std::int64_t now);
    Block blocker(const ble::BleSnapshot &snap) const;
    void begin_try(const ble::BleSnapshot &snap, std::int64_t now);
    void fail(const char *why, std::int64_t now);
    void drop(const char *why, std::int64_t now);
    void release();
    void enter_live(std::int64_t now);
    void say(const std::string &s) const { if (log_) log_(log_user_, s); }
    void notice(NoticeKind k, int battery = -1);

    ble::IBleGps &ble_;
    BleTiming timing_;
    BleConfig cfg_;
    bool started_ = false, start_failed_ = false, ready_event_ = false, ready_ok_ = false;
    std::string ready_error_;
    Phase phase_ = Phase::Idle;
    Block block_ = Block::None;
    Block block_noticed_ = Block::None;
    std::int64_t phase_since_ = 0, first_at_ = 0, next_try_ = 0, attempt_since_ = 0, live_since_ = 0;
    int fails_ = 0;
    bool opened_by_us_ = false;
    bool bond_lost_ = false;        /* a connect was refused for authentication: the key no longer fits */
    bool no_answer_ = false, no_answer_noticed_ = false;
    bool had_link_ = false;         /* the link was up in this run (the first time: "connected", later: "is back") */
    bool battery_noticed_ = false;
    int battery_ = -1;
    std::string firmware_;
    lns::LnsTracker tracker_;
    std::vector<Notice> notices_;
    void (*log_)(void *, const std::string &) = nullptr;
    void *log_user_ = nullptr;
};

} // namespace atlas
